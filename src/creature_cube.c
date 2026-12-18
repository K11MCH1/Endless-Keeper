/** @file creature_cube.c
 *     Endless Keeper: a slab-wide creature which feeds by contact alone.
 */
#include "pre_inc.h"
#include "creature_cube.h"
#include <stdlib.h>
#include <string.h>
#include "bflib_math.h"
#include "bflib_planar.h"
#include "config.h"
#include "config_creature.h"
#include "config_effects.h"
#include "config_magic.h"
#include "config_trapdoor.h"
#include "creature_battle.h"
#include "map_blocks.h"
#include "map_data.h"
#include "creature_control.h"
#include "creature_graphics.h"
#include "creature_senses.h"
#include "creature_states.h"
#include "game_legacy.h"
#include "game_merge.h"
#include "map_columns.h"
#include "net_state.h"
#include "player_data.h"
#include "player_instances.h"
#include "power_hand.h"
#include "thing_creature.h"
#include "thing_data.h"
#include "thing_effects.h"
#include "thing_list.h"
#include "thing_navigate.h"
#include "thing_physics.h"
#include "thing_stats.h"
#include "world_boss.h"
#include "world_stream.h"
#include "world_truce.h"
#include "post_inc.h"

enum { Core = 64, Sight = 4 * COORD_PER_SLB, Pulse = 20 };
/* One turn's contacts. Build before either participant moves, so list order
 * cannot change the depth used to slow a step or pull a captive off centre. */
struct GelContact {
    ThingIndex who, holder, prey;
    int32_t born;
    int drag;
    int pull_x, pull_y;
    TbBool cube;
};
static struct GelContact contacts[CREATURES_COUNT];
static long cube_kind;
static long bubble;

TbBool is_gelatinous_cube(const struct Thing *t)
{
    return thing_is_creature(t) && strcmp(creature_code_name(t->model),"GELATINOUS_CUBE") == 0;
}

TbBool cube_ignores_shot(const struct Thing *t, const struct ShotConfigStats *shot)
{
    if (!is_gelatinous_cube(t)) return false;
    /* A strength-based blow may carry a spell (e.g. Cripple). It is still
     * a weapon hit. Conversely, Drain and Hailstorm lack IsMagical. */
    if (shot->model_flags & ShMF_StrengthBased) return true;
    if (shot->is_magical) return false;
    for (int i=1; i<game.conf.magic_conf.spell_types_count; ++i)
    {
        const ThingModel model = game.conf.magic_conf.spell_config[i].shot_model;
        if (model && get_shot_model_stats(model) == shot) return false;
    }
    return true;
}

static struct GelContact *contact(const struct Thing *t)
{
    if (cube_kind <= 0 || !t->ccontrol_idx || t->ccontrol_idx >= CREATURES_COUNT)
        return NULL;
    struct GelContact *c = &contacts[t->ccontrol_idx];
    return (c->who == t->index && c->born == t->creation_turn) ? c : NULL;
}

static struct GelContact *mark(const struct Thing *t)
{
    struct GelContact *c = &contacts[t->ccontrol_idx];
    c->who = t->index;
    c->born = t->creation_turn;
    return c;
}

static TbBool available(const struct Thing *t)
{
    return thing_exists(t) && thing_is_creature(t) && !thing_is_creature_spectator(t)
        && !creature_control_invalid(creature_control_get_from_thing(t))
        && !creature_is_dying(t) && !creature_is_being_unconscious(t)
        && !thing_is_picked_up(t) && !thing_is_dragged_or_pulled(t)
        && !creature_is_kept_in_custody(t) && !creature_is_being_dropped(t)
        && !(t->state_flags & TF1_FallingIntoAbyss) && !world_boss_thing_paused(t);
}

static int separation(const struct Thing *a, const struct Thing *b)
{
    const int dx = abs(a->mappos.x.val - b->mappos.x.val);
    const int dy = abs(a->mappos.y.val - b->mappos.y.val);
    return dx > dy ? dx : dy;
}

/* A generated map places a one-shot trap, not a creature in the combat
 * lists. Its owner and armed state survive a streamed chunk unloading. */
TbBool is_cube_trap(const struct Thing *t)
{
    return !thing_is_invalid(t) && t->class_id == TCls_Trap
        && strcmp(trap_code_name(t->model),"GELATINOUS_CUBE_TRAP") == 0;
}

static TbBool escaping(const struct Thing *p)
{
    return p->active_state == CrSt_CreatureCombatFlee &&
        creature_control_get_from_thing(p)->flee_start_turn == -1;
}

static TbBool eligible(const struct Thing *cube, const struct Thing *p)
{
    return p->model != cube_kind && players_are_enemies(cube->owner,p->owner)
        && available(p) && !world_truce_area_spares(p,cube->owner)
        && !(creature_control_get_from_thing(p)->stateblock_flags & (CCSpl_Dragged | CCSpl_Submerged))
        && !(escaping(p) && creature_control_get_from_thing(p)->countdown > 0);
}

enum { FallTurns = 10, FallHeight = 5 * COORD_PER_STL, FlightTurns = 12 };

void cube_arm_trap(struct Thing *trap)
{
    /* Neutral scenery has no enemies. Use the map-guard faction for
     * unowned traps so that they can spring on a keeper's creatures. */
    if (trap->owner == game.neutral_player_num) trap->owner = PLAYER_GOOD;
    trap->rendering_flags |= TRF_Invisible;
    trap->trap.num_shots = 1;
    trap->mappos.x.val = subtile_coord_center(slab_subtile_center(subtile_slab(trap->mappos.x.stl.num)));
    trap->mappos.y.val = subtile_coord_center(slab_subtile_center(subtile_slab(trap->mappos.y.stl.num)));
    trap->mappos.z.val = get_floor_height_at(&trap->mappos) + FallHeight;
}

TbBool cube_spring_trap(struct Thing *trap)
{
    if (cube_kind <= 0 || !trap->trap.num_shots || netstate_is_client()) return false; /* mp: server */
    const int x = trap->mappos.x.stl.num, y = trap->mappos.y.stl.num;
    struct Coord3d floor = trap->mappos;
    floor.z.val = get_floor_height_at(&floor);
    struct Thing *trigger = NULL;
    int best = 2 * COORD_PER_SLB;
    /* Centre plus the complete neighbouring ring, including diagonals.
     * Look only in these nine slabs, never across the whole creature list. */
    for (int j = y-4; j <= y+4; ++j)
    for (int i = x-4; i <= x+4; ++i)
    {
        if (i < 0 || j < 0 || i >= game.map_subtiles_x || j >= game.map_subtiles_y) continue;
        ThingIndex idx = get_mapwho_thing_index(get_map_block_at(i,j));
        for (int n=0; idx && n<THINGS_COUNT; ++n)
        {
            struct Thing *p = thing_get(idx);
            if (thing_is_invalid(p)) break;
            idx = p->next_on_mapblk;
            if (!thing_is_creature(p) || !thing_touching_floor(p) || !eligible(trap,p)) continue;
            const int d = separation(trap,p);
            if (d < best && line_of_sight_2d(&floor,&p->mappos))
            {
                best = d;
                trigger = p;
            }
        }
    }
    if (!trigger) return false;
    struct Thing *cube = create_creature(&floor,cube_kind,trap->owner);
    if (!thing_exists(cube)) return false;
    struct CreatureControl *cc = creature_control_get_from_thing(cube);
    /* Negative means the triggering creature, positive a captive. */
    cc->teleport_x = -(int)trigger->index;
    cc->teleport_y = trigger->creation_turn;
    cc->instance_use_turn[0] = get_gameturn();
    struct Coord3d above = floor;
    above.z.val += FallHeight;
    move_thing_in_map(cube,&above);
    cube->previous_mappos = above;
    return true;
}

static TbBool dropping(const struct CreatureControl *cc)
{
    return cc->teleport_x < 0 && get_gameturn() - cc->instance_use_turn[0] <= FallTurns;
}

static TbBool edible(const struct Thing *cube, const struct Thing *p)
{
    return eligible(cube,p)
        && p->mappos.z.val < cube->mappos.z.val + COORD_PER_SLB
        && p->mappos.z.val + p->clipbox_size_z > cube->mappos.z.val;
}

/* At a wall a small victim fits much closer to the rock than the cube.
 * If even the nearest position that could engulf it would overlap rock,
 * pull on that axis. The other axis still uses normal pursuit and drag. */
static int wall_pull(const struct Thing *cube, int gap, TbBool horizontal)
{
    if (abs(gap) <= Core) return 0;
    struct Coord3d pos = cube->mappos;
    const int reach = gap > 0 ? gap-Core : gap+Core;
    if (horizontal) pos.x.val += reach;
    else pos.y.val += reach;
    if (!thing_in_wall_at(cube,&pos)) return 0;
    return gap > 0 ? -16 : 16;
}

/* A cube has no combat instances or teleport. Use its saved teleport slots
 * for the held index and creation turn, and the unused NULL slot for the
 * first turn of digestion. No lasting flags on prey, even if a cube vanishes. */
static void cube_plan(struct Thing *cube, const struct StructureList *list)
{
    struct CreatureControl *cc = creature_control_get_from_thing(cube);
    if (creature_control_invalid(cc))
        return;
    if (dropping(cc)) return;
    if (!available(cube) || (cc->stateblock_flags != 0 && cc->teleport_x <= 0))
    {
        cc->teleport_x = 0;
        return;
    }
    mark(cube)->cube = true;
    struct Thing *meal = NULL, *nearest = NULL, *trigger = NULL;
    int best = Sight + 1;
    ThingIndex idx = list->index;
    for (int n = 0; idx && n < CREATURES_COUNT; ++n)
    {
        struct Thing *p = thing_get(idx);
        if (thing_is_invalid(p)) break;
        idx = p->next_of_class;
        int d = separation(cube,p);
        if (d > Sight || !edible(cube,p)) continue;
        struct GelContact *c = mark(p);
        if (c->holder) continue;
        if (cc->teleport_x == -(int)p->index && cc->teleport_y == p->creation_turn)
            trigger = p;
        const int edge = COORD_PER_SLB / 2 + p->clipbox_size_xy / 2;
        if (d <= edge)
        {
            const int drag = d <= Core ? 255 : 256 - 224 * (d - Core) / (edge - Core);
            if (drag > c->drag) c->drag = drag;
        }
        if (cc->teleport_x == p->index && cc->teleport_y == p->creation_turn && d <= Core)
            meal = p;
        if (d < best && (d <= edge || line_of_sight_2d(&cube->mappos, &p->mappos)))
        {
            best = d;
            nearest = p;
        }
    }
    if (trigger && best > Core)
    {
        nearest = trigger;
        best = separation(cube,trigger);
    }
    if (!meal && nearest && best <= Core)
    {
        meal = nearest;
        cc->instance_use_turn[0] = get_gameturn();
    }
    if (meal || !trigger)
    {
        cc->teleport_x = meal ? meal->index : 0;
        cc->teleport_y = meal ? meal->creation_turn : 0;
    }
    mark(cube)->prey = meal ? meal->index :
        (nearest && best <= COORD_PER_SLB/2 + nearest->clipbox_size_xy/2 ? nearest->index : 0);
    if (meal)
    {
        mark(meal)->holder = cube->index;
        if (creature_control_get_from_thing(meal)->instance_id != 0) clear_creature_instance(meal);
    }
    int dx = 0, dy = 0;
    if (!meal && nearest)
    {
        dx = nearest->mappos.x.val - cube->mappos.x.val;
        dy = nearest->mappos.y.val - cube->mappos.y.val;
        /* No suction outside the membrane, through terrain, or for a second
         * victim. A possessed cube keeps this passive part of absorption. */
        if (best <= COORD_PER_SLB/2 && line_of_sight_2d(&cube->mappos,&nearest->mappos))
        {
            struct GelContact *c = mark(nearest);
            if (!c->pull_x && !c->pull_y)
            {
                c->pull_x = wall_pull(cube,dx,true);
                c->pull_y = wall_pull(cube,dy,false);
                if (c->pull_x) dx = 0;
                if (c->pull_y) dy = 0;
            }
        }
    }
    cube->sprite_size = game.conf.crtr_conf.sprite_size;
    /* Contact is passive. Leave player input and the stock slap recovery
     * alone, including when a captive is already travelling with us. */
    if (!cube_drives(cube) || cc->stateblock_flags != 0) return;
    /* Choose a cardinal lane, staying square to tunnel walls. The stride
     * accelerates just as the drawn-in front of the mesh springs forward. */
    const int phase = (cube->anim_sprite == get_creature_anim(cube, CGI_Ambulate)) ? cube->current_frame % 16 : 0;
    static const int stride[16] = {6,5,4,3,2,2,4,12,24,32,30,22,17,12,10,7};
    int angle = ((cube->move_angle_xy + 256) / 512) & 3;
    if (!meal && nearest)
    {
        if (abs(dx) <= Core && abs(dy) <= Core)
        {
            /* Stay over the trapped creature while the membrane draws it in. */
            cc->move_speed = 0;
            return;
        }
        /* Commit to a lane until aligned. Alternating axes every tick
         * makes a diagonal target flip the mesh between two directions. */
        const int horizontal = dx >= 0 ? 1 : 3;
        const int vertical = dy >= 0 ? 2 : 0;
        if (!((angle == horizontal && abs(dx) > Core) || (angle == vertical && abs(dy) > Core)))
            angle = (abs(dx) >= abs(dy)) ? horizontal : vertical;
    }
    else if ((get_gameturn()+cube->index)%48 == 0)
        angle = THING_RANDOM(cube,4);
    cc->move_speed = 0;
    for (int i = 0; i < 4; ++i)
    {
        const int dir = ((angle+i)&3)*512;
        struct Coord3d pos = cube->mappos;
        pos.x.val += distance_with_angle_to_coord_x(stride[phase],dir);
        pos.y.val += distance_with_angle_to_coord_y(stride[phase],dir);
        if (thing_in_wall_at(cube,&pos)) continue;
        cube->move_angle_xy = dir;
        cc->move_speed = stride[phase];
        break;
    }
}

void cube_contacts(void)
{
    cube_kind = 0;
    /* Ordinary campaigns are untouched. A custom map can opt in by
     * loading the same pair of named models as the Endless generator. */
    if (netstate_is_client() || (!world_mode_active() && get_id(trap_desc,"GELATINOUS_CUBE_TRAP") <= 0)) /* mp: server */
        return;
    cube_kind = get_id(creature_desc,"GELATINOUS_CUBE");
    if (cube_kind <= 0) return;
    bubble = get_id(effectelem_desc,"EFFECTELEMENT_GEL_ACID");
    memset(contacts,0,sizeof(contacts));
    const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
    ThingIndex idx = list->index;
    for (int n=0; idx && n<CREATURES_COUNT; ++n)
    {
        struct Thing *t = thing_get(idx);
        if (thing_is_invalid(t)) break;
        idx = t->next_of_class;
        if (t->model == cube_kind) cube_plan(t,list);
    }
}

/* A fleeing creature owns its flee destination and countdown. The negative
 * start turn distinguishes a forced run home from ordinary timed combat fear.
 * No new save or network fields. */
TbBool cube_bound(const struct Thing *t)
{
    if (!thing_is_creature(t)) return false;
    const struct GelContact *c = contact(t);
    if (!c) return false;
    if (!c->cube) return c->drag > 0;
    return c->prey != 0;
}

static TbBool safe_step(const struct Thing *p, struct Coord3d *pos)
{
    const int x = pos->x.stl.num, y = pos->y.stl.num;
    if (x <= 0 || y <= 0 || x >= game.map_subtiles_x || y >= game.map_subtiles_y ||
        terrain_toxic_for_creature_at_position(p,x,y)) return false;
    const int z = get_floor_height_at(pos);
    if (abs(z-pos->z.val) > COORD_PER_STL) return false;
    pos->z.val = z;
    return !thing_in_wall_at(p,pos);
}

/* Prefer a straight two-slab throw towards home. Check the whole lane
 * in half-subtile steps. In a sealed pocket use the longest clear path. */
static struct Coord3d landing(struct Thing *p, const struct Coord3d *home)
{
    const int dx = home->x.val - p->mappos.x.val;
    const int dy = home->y.val - p->mappos.y.val;
    const int horizontal = dx < 0 ? 3 : 1;
    const int vertical = dy < 0 ? 0 : 2;
    const int first = abs(dx) >= abs(dy) ? horizontal : vertical;
    const int second = first == horizontal ? vertical : horizontal;
    const int dirs[] = {first, second, second ^ 2, first ^ 2};
    int best = 0;
    struct Coord3d target = p->mappos;
    for (int n=0; n<4; ++n)
    {
        struct Coord3d pos = p->mappos;
        pos.z.val = get_floor_height_at(&pos);
        const int angle = 512 * dirs[n];
        const int step = 2 * COORD_PER_SLB / FlightTurns;
        for (int j=1; j<=FlightTurns; ++j)
        {
            pos.x.val += distance_with_angle_to_coord_x(step,angle);
            pos.y.val += distance_with_angle_to_coord_y(step,angle);
            if (!safe_step(p,&pos)) break;
            if (j > best)
            {
                target = pos;
                best = j;
                p->move_angle_xy = angle;
                if (best == FlightTurns) return target;
            }
        }
    }
    return target;
}

void cube_spell_hit(struct Thing *cube, const struct Thing *caster, long damage)
{
    if (damage <= 0 || !is_gelatinous_cube(cube) || !thing_is_creature(caster)
        || caster == cube || netstate_is_client()) return; /* mp: server */
    struct CreatureControl *cc = creature_control_get_from_thing(cube);
    const struct GelContact *gel = contact(cube);
    if (!gel || !gel->prey) return;
    struct Thing *p = thing_get(gel->prey);
    if (!thing_exists(p) || !thing_is_creature(p) || p == caster || !available(p)) return;
    struct GelContact *c = contact(p);
    if (!c || !c->drag || (c->holder && c->holder != cube->index)) return;
    if (separation(cube,p) > COORD_PER_SLB/2 + p->clipbox_size_xy/2) return;
    cc->teleport_x = cc->teleport_y = 0;
    contact(cube)->prey = 0;
    c->holder = c->drag = c->pull_x = c->pull_y = 0;
    stop_creature_sound(p,CrSnd_Torture);
    clear_thing_velocity(p);
    clear_creature_instance(p);
    initialise_thing_state(p,CrSt_CreatureCombatFlee);
    struct CreatureControl *pc = creature_control_get_from_thing(p);
    struct Coord3d home = caster->mappos;
    get_flee_position(p,&home);
    pc->flee_pos = landing(p,&home);
    pc->flee_start_turn = -1;
    pc->countdown = FlightTurns;
    pc->move_speed = 0;
    pc->orthogn_speed = 0;
    play_creature_sound(p,CrSnd_Sad,2,0);
}

TbBool cube_airborne(struct Thing *t)
{
    struct CreatureControl *cc = creature_control_get_from_thing(t);
    struct Coord3d pos = t->mappos;
    if (cc->teleport_x < 0 && is_gelatinous_cube(t) && dropping(cc))
    {
        t->sprite_size = game.conf.crtr_conf.sprite_size;
        const int age = get_gameturn() - cc->instance_use_turn[0];
        const int floor = get_floor_height_at(&pos);
        pos.z.val = floor + FallHeight - FallHeight*age*age/(FallTurns*FallTurns);
        t->floor_height = floor;
    }
    else if (escaping(t) && cc->countdown > 0)
    {
        const int left = cc->countdown;
        pos.x.val += (cc->flee_pos.x.val - pos.x.val)/left;
        pos.y.val += (cc->flee_pos.y.val - pos.y.val)/left;
        pos.z.val = get_floor_height_at(&t->mappos);
        if (!safe_step(t,&pos))
        {
            pos = t->mappos;
            pos.z.val = get_floor_height_at(&pos);
            cc->countdown = 1;
        }
        t->floor_height = pos.z.val;
        const int remaining = --cc->countdown;
        pos.z.val += (4 * COORD_PER_STL * remaining * (FlightTurns-remaining))/(FlightTurns*FlightTurns);
        if (thing_in_wall_at(t,&pos)) pos.z.val = t->floor_height;
    }
    else return false;
    clear_thing_velocity(t);
    move_thing_in_map(t,&pos);
    if (escaping(t) && cc->countdown == 0)
    {
        cc->flee_pos = t->mappos;
        setup_combat_flee_position(t);
    }
    return true;
}

TbBool cube_flee(struct Thing *p)
{
    if (!escaping(p)) return false;
    struct CreatureControl *pc = creature_control_get_from_thing(p);
    /* Ordinary combat fear can turn into another fight two slabs short.
     * A rescued creature keeps running until it actually reaches home. */
    if (get_chessboard_distance(&p->mappos,&pc->flee_pos) > COORD_PER_STL/2 &&
        creature_move_to(p,&pc->flee_pos,pc->max_speed,NavRtF_Default,false) >= 0)
        return true;
    pc->flee_start_turn = get_gameturn();
    set_start_state(p);
    return false;
}

static struct Thing *holder(const struct Thing *p)
{
    const struct GelContact *c = contact(p);
    if (!c || !c->holder) return NULL;
    struct Thing *cube = thing_get(c->holder);
    if (!thing_exists(cube) || !thing_is_creature(cube) || cube->model != cube_kind || !contact(cube) || cube->health < 0)
        return NULL;
    return cube;
}

TbBool cube_drives(const struct Thing *t)
{
    const struct GelContact *c = contact(t);
    if (!c) return false;
    if (!c->cube) return holder(t) != NULL;
    return !(t->alloc_flags & TAlF_IsControlled) && t->active_state != CrSt_CreatureSlapCowers;
}

static void centre(struct Thing *p, const struct Thing *cube)
{
    struct Coord3d pos = cube->mappos;
    pos.z.val += 96;
    clear_thing_velocity(p);
    move_thing_in_map(p,&pos);
}

TbBool cube_digest(struct Thing *p)
{
    struct Thing *cube = holder(p);
    if (!cube) return false;
    centre(p,cube);
    const GameTurn age = get_gameturn() - creature_control_get_from_thing(cube)->instance_use_turn[0];
    /* Scream on capture, then between alternate acid pulses. The rage
     * graphic itself remains silent. Use the victim's voice and pitch. */
    if (age % (2*Pulse) == 0) play_creature_sound(p,CrSnd_Torture,2,0);
    if (age % 8 == 0) p->move_angle_xy = THING_RANDOM(p,8)*256;
    if (bubble > 0 && age % 4 == 0)
    {
        struct Coord3d pos = p->mappos;
        pos.x.val += (int)THING_RANDOM(cube,281)-140;
        pos.y.val += (int)THING_RANDOM(cube,281)-140;
        pos.z.val += THING_RANDOM(cube,120);
        create_effect_element(&pos,bubble,cube->owner);
    }
    if ((age+1)%Pulse != 0) return false;
    if (apply_acid_damage(p,100,cube->owner) <= 0) return false;
    p->creature.health_bar_turns = 8;
    stop_creature_sound(p,CrSnd_Hit);
    if (p->health > 0)
    {
        play_creature_sound(p,CrSnd_Hit,3,0);
        return false;
    }
    /* Killing the victim also deletes its emitter. Let the final hit finish
     * on the same independent emitter used for other departing creatures. */
    play_creature_sound_and_create_sound_thing(p,CrSnd_Hit,3);
    struct Coord3d floor = p->mappos;
    floor.z.val = get_floor_height_at(&floor);
    move_thing_in_map(p,&floor);
    creature_control_get_from_thing(cube)->teleport_x = 0;
    kill_creature(p,cube,cube->owner,CrDed_NoUnconscious | CrDed_NoRebirth);
    return true;
}

void cube_resist_motion(struct Thing *t)
{
    const struct GelContact *c = contact(t);
    if (!c || c->cube || !c->drag) return;
    const int scale = c->holder ? 0 : 256 - c->drag;
    t->velocity.x.val = t->velocity.x.val * scale / 256;
    t->velocity.y.val = t->velocity.y.val * scale / 256;
    if (c->holder) t->velocity.z.val = 0;
    else
    {
        /* Feed the pull through move_creature's normal collision checks. */
        if (c->pull_x) t->velocity.x.val = c->pull_x;
        if (c->pull_y) t->velocity.y.val = c->pull_y;
    }
}

void cube_carry(struct Thing *cube)
{
    const struct GelContact *c = contact(cube);
    if (!c || !c->cube) return;
    const int idx = creature_control_get_from_thing(cube)->teleport_x;
    if (idx <= 0) return;
    struct Thing *p = thing_get(idx);
    if (thing_exists(p) && thing_is_creature(p) && holder(p) == cube)
        centre(p,cube);
}

TbBool cube_struggle(struct Thing *p)
{
    struct Thing *cube = holder(p);
    if (!cube) return false;
    const GameTurn age = get_gameturn() - creature_control_get_from_thing(cube)->instance_use_turn[0];
    /* Only the pictures. Entering CreatureRoar would also play its voice. */
    const TbBool angry = (age % 32) >= 20;
    int pose = CGI_Roar;
    if (get_creature_anim(p,pose) == get_creature_anim(p,CGI_Stand)) pose = CGI_Scream;
    update_creature_anim(p,angry ? 128 : 192,angry ? pose : CGI_Ambulate);
    return true;
}
