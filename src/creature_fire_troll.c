/******************************************************************************/
// Endless Keeper: Fire Troll lava-submerge, rising, rock-throw, and roaming logic.
/******************************************************************************/
#include "pre_inc.h"
#include "creature_fire_troll.h"

#include <stdlib.h>
#include <string.h>
#include "bflib_math.h"
#include "config_creature.h"
#include "engine_camera.h"
#include "creature_control.h"
#include "creature_graphics.h"
#include "creature_instances.h"
#include "creature_senses.h"
#include "creature_states.h"
#include "creature_states_hero.h"
#include "creature_states_lair.h"
#include "custom_sprites.h"
#include "game_legacy.h"
#include "map_data.h"
#include "net_state.h"
#include "player_data.h"
#include "player_instances.h"
#include "power_hand.h"
#include "room_data.h"
#include "room_util.h"
#include "map_blocks.h"
#include "map_utils.h"
#include "slab_data.h"
#include "thing_creature.h"
#include "thing_data.h"
#include "thing_list.h"
#include "thing_navigate.h"
#include "thing_physics.h"
#include "world_wild.h"
#include "post_inc.h"

#define FT_TRANSITION_TURNS 50U   /* 2.5 seconds at 20 turns/sec */
#define FT_GRAB_TURNS       20U   /* 1.0 second rock pickup from lava */
#define FT_RESUBMERGE_TURNS 200U  /* 10.0 seconds roaming on top of lava */
#define FT_RISE_DIST_COORD  1536  /* 2 slabs = 2 * 3 * 256 */
#define FT_SIGHT_DIST_COORD 6144  /* 8 slabs = 24 subtiles */

TbBool fire_troll_is_model(long model)
{
    if (model <= 0)
        return false;
    const char *name = creature_code_name(model);
    return (name != NULL) && (strcmp(name, "FIRE_TROLL") == 0);
}

static const struct CreatureControl *ft_control(const struct Thing *thing)
{
    if (thing_is_invalid(thing) || !fire_troll_is_model(thing->model))
        return NULL;
    const struct CreatureControl *ctrl = creature_control_get_from_thing(thing);
    return creature_control_invalid(ctrl) ? NULL : ctrl;
}

static TbBool ft_on_lava(const struct Thing *thing)
{
    const struct SlabMap *slb = get_slabmap_thing_is_on(thing);
    return (!slabmap_block_invalid(slb)) && (slb->kind == SlbT_LAVA);
}

TbBool fire_troll_is_submerged(const struct Thing *thing)
{
    const struct CreatureControl *ctrl = ft_control(thing);
    return ctrl && ctrl->fire_troll_mode == FTMode_Submerged;
}

TbBool fire_troll_is_hidden(const struct Thing *thing)
{
    return fire_troll_is_submerged(thing);
}

static void ft_set_mode(struct CreatureControl *ctrl, enum FireTrollMode mode)
{
    ctrl->fire_troll_mode = mode;
    ctrl->fire_troll_since = get_gameturn();
    ctrl->fire_troll_direction = 0;
}

static TbBool ft_slab_is_lava(MapSlabCoord sx, MapSlabCoord sy)
{
    const struct SlabMap *slb = get_slabmap_block(sx, sy);
    return (!slabmap_block_invalid(slb)) && (slb->kind == SlbT_LAVA);
}

void fire_troll_submerge_at_once(struct Thing *thing)
{
    if (netstate_is_client() || !ft_control(thing) || !ft_on_lava(thing)) /* mp: server */
        return;
    struct CreatureControl *ctrl = creature_control_get_from_thing(thing);
    if (ctrl->combat_flags || ctrl->instance_id || ctrl->stateblock_flags)
        return;
    ft_set_mode(ctrl, FTMode_Submerged);
    set_creature_graphic(thing);
}

TbBool fire_troll_transition_anim(const struct Thing *thing, unsigned short *gfx, long *speed)
{
    const struct CreatureControl *r = ft_control(thing);
    if (r == NULL)
        return false;
    if ((r->fire_troll_mode == FTMode_Rising) || (r->fire_troll_mode == FTMode_Submerging) || (r->fire_troll_mode == FTMode_Grabbing))
    {
        if (gfx != NULL) *gfx = CGI_Stand;
        if (speed != NULL) *speed = 0;
        return true;
    }
    return false;
}

int fire_troll_transition_frame(const struct Thing *thing, int max_frames)
{
    if (max_frames <= 0)
        return -1;
    const struct CreatureControl *r = ft_control(thing);
    if (r == NULL)
        return -1;
    uint32_t dur = 0;
    if ((r->fire_troll_mode == FTMode_Rising) || (r->fire_troll_mode == FTMode_Submerging))
        dur = FT_TRANSITION_TURNS;
    else if (r->fire_troll_mode == FTMode_Grabbing)
        dur = FT_GRAB_TURNS;
    else
        return -1;
    const uint32_t elapsed = (uint32_t)get_gameturn() - r->fire_troll_since;
    int frame = (int)((elapsed * (uint32_t)max_frames) / dur);
    if (frame < 0) frame = 0;
    if (frame >= max_frames) frame = max_frames - 1;
    return frame;
}

int32_t fire_troll_anim(const struct Thing *thing, unsigned short seq_idx)
{
    const struct CreatureControl *r = ft_control(thing);
    if (r == NULL)
        return 0;

    if (r->fire_troll_mode == FTMode_Submerged)
    {
        if ((seq_idx == CGI_Ambulate) || (seq_idx == CGI_Drag))
            return get_anim_id_("FIRE_TROLL_SUBMERGEDAMBULATE");
        return get_anim_id_("FIRE_TROLL_SUBMERGEDSTAND");
    }
    if (r->fire_troll_mode == FTMode_Rising)
        return get_anim_id_("FIRE_TROLL_LAVARISE");
    if (r->fire_troll_mode == FTMode_Submerging)
        return get_anim_id_("FIRE_TROLL_LAVASUBMERGE");
    if (r->fire_troll_mode == FTMode_Grabbing)
        return get_anim_id_("FIRE_TROLL_LAVAGRAB");

    if (r->fire_troll_mode == FTMode_Rock)
    {
        switch (seq_idx)
        {
        case CGI_Stand: case CGI_Smoke: case CGI_Relax: return get_anim_id_("FIRE_TROLL_LAVASTAND");
        case CGI_Ambulate: case CGI_Drag: return get_anim_id_("FIRE_TROLL_LAVAAMBULATE");
        case CGI_Attack: case CGI_Dig: return get_anim_id_("FIRE_TROLL_LAVAATTACK");
        case CGI_RangedAttack: case CGI_CastSpell: return get_anim_id_("FIRE_TROLL_LAVATHROW");
        case CGI_Celebrate: case CGI_PrettyDance: return get_anim_id_("FIRE_TROLL_LAVACELEBRATE");
        case CGI_GotHit: return get_anim_id_("FIRE_TROLL_LAVAGOTHIT");
        case CGI_GotSlapped: return get_anim_id_("FIRE_TROLL_LAVAGOTSLAPPED");
        case CGI_Scream: case CGI_Roar: return get_anim_id_("FIRE_TROLL_LAVASCREAM");
        default: return 0;
        }
    }
    return 0;
}

/* Keep the ordinary combat rules (including custody, invisibility, truces,
 * Shadows and submerged creatures) even when choosing a prey under lava. */
static TbBool ft_target(struct Thing *thing, struct Thing *other)
{
    return thing_exists(other) && thing_is_creature(other) && other != thing &&
        !creature_is_dying(other) && !thing_is_creature_spectator(other) &&
        !thing_is_dragged_or_pulled(other) && !creature_is_kept_in_custody(other) &&
        players_are_enemies(thing->owner, other->owner) &&
        creature_will_attack_creature(thing, other) && creature_can_see_thing(thing, other);
}

static struct Thing *ft_nearest(struct Thing *thing)
{
    struct Thing *best = INVALID_THING;
    long distance = FT_SIGHT_DIST_COORD;
    ThingIndex i = get_list_for_thing_class(TCls_Creature)->index;
    for (int n = 0; i && n < THINGS_COUNT; ++n)
    {
        struct Thing *other = thing_get(i);
        if (thing_is_invalid(other)) break;
        i = other->next_of_class;
        const long d = get_2d_distance(&thing->mappos, &other->mappos);
        if (d < distance && ft_target(thing, other))
        {
            best = other;
            distance = d;
        }
    }
    return best;
}

TbBool fire_troll_rock_instance(const struct Thing *thing, CrInstance inst)
{
    return inst > 0 && fire_troll_is_model(thing->model) &&
        strcmp(creature_instance_code_name(inst), "FIRE_TROLL_ROCK_THROW") == 0;
}

/* Validate again on the release frame. An interrupted shot keeps its rock,
 * and a recycled thing slot must never inherit the pending attack. */
TbBool fire_troll_release_rock(struct Thing *thing, struct CreatureControl *ctrl)
{
    if (ctrl->fire_troll_mode != FTMode_Rock || !creature_instance_has_reset(thing, ctrl->instance_id))
        return false;
    if (ctrl->targtng_idx)
    {
        struct Thing *target = thing_get(ctrl->targtng_idx);
        if (!thing_exists(target) || target->creation_turn != ctrl->fire_troll_shot_birth ||
            !ft_target(thing, target))
            return false;
    }
    else if (!(thing->alloc_flags & TAlF_IsControlled))
        return false;
    ft_set_mode(ctrl, FTMode_Surface);
    return true;
}

static TbBool ft_interrupted(const struct Thing *thing, const struct CreatureControl *ctrl)
{
    return ctrl->stateblock_flags || creature_is_dying(thing) || thing_is_picked_up(thing) ||
        creature_is_being_unconscious(thing) || creature_is_being_dropped(thing) ||
        thing_is_dragged_or_pulled(thing) || creature_is_kept_in_custody(thing) ||
        creature_is_being_tortured_including_kinky(thing) || creature_is_sleeping(thing) ||
        creature_is_leaving_and_cannot_be_stopped(thing) || thing->active_state == CrSt_CreatureEat;
}

TbBool fire_troll_busy(const struct Thing *thing, const struct CreatureControl *ctrl)
{
    return ctrl->fire_troll_mode >= FTMode_Submerged && fire_troll_is_model(thing->model) &&
        !ft_interrupted(thing, ctrl) && !(thing->alloc_flags & TAlF_IsControlled);
}

/* Breadth-first through the connected pool within sight. A cardinal step
 * cannot cut between two diagonally touching lava tiles. Prefer the shortest
 * route to the nearest bank, even if its first step leads away from prey. */
static const int ft_dx[] = {0, 0, 1, 0, -1};
static const int ft_dy[] = {0, -1, 0, 1, 0};

static int ft_route(const struct Thing *thing, const struct Thing *enemy)
{
    enum { Radius = FT_SIGHT_DIST_COORD / (STL_PER_SLB * COORD_PER_STL), Side = 2 * Radius + 1 };
    const MapSlabCoord sx = subtile_slab(thing->mappos.x.stl.num);
    const MapSlabCoord sy = subtile_slab(thing->mappos.y.stl.num);
    struct Step { int x, y, first; } queue[Side * Side];
    TbBool seen[Side][Side] = {{0}};
    queue[0] = (struct Step){0, 0, 0};
    seen[Radius][Radius] = true;
    int count = 1, best = 0;
    long distance = get_2d_distance(&thing->mappos, &enemy->mappos);
    for (int head = 0; head < count; ++head)
    {
        const struct Step from = queue[head];
        for (int dir = 1; dir <= 4; ++dir)
        {
            const int x = from.x + ft_dx[dir], y = from.y + ft_dy[dir];
            if (abs(x) > Radius || abs(y) > Radius || seen[x+Radius][y+Radius]) continue;
            seen[x+Radius][y+Radius] = true;
            if (slab_coords_invalid(sx+x, sy+y) || !ft_slab_is_lava(sx+x, sy+y)) continue;
            const int first = from.first ? from.first : dir;
            queue[count++] = (struct Step){x, y, first};
            struct Coord3d center = thing->mappos;
            center.x.val = subtile_coord_center(slab_subtile_center(sx+x));
            center.y.val = subtile_coord_center(slab_subtile_center(sy+y));
            const long d = get_2d_distance(&center, &enemy->mappos);
            if (d < distance)
            {
                best = first;
                distance = d;
                if (d <= FT_RISE_DIST_COORD) return first;
            }
        }
    }
    return best;
}

static void ft_swim(struct Thing *thing, struct CreatureControl *ctrl, int dir)
{
    const MapSlabCoord x = subtile_slab(thing->mappos.x.stl.num) + ft_dx[dir];
    const MapSlabCoord y = subtile_slab(thing->mappos.y.stl.num) + ft_dy[dir];
    if (!dir || slab_coords_invalid(x, y) || !ft_slab_is_lava(x, y)) return;
    struct Coord3d step = thing->mappos;
    step.x.val = subtile_coord_center(slab_subtile_center(x));
    step.y.val = subtile_coord_center(slab_subtile_center(y));
    /* Align with the new channel before turning around a solid corner. */
    if (ft_dx[dir] && step.y.val != thing->mappos.y.val)
        step.x.val = thing->mappos.x.val;
    if (ft_dy[dir] && step.x.val != thing->mappos.x.val)
        step.y.val = thing->mappos.y.val;
    const long dist = get_2d_distance(&thing->mappos, &step);
    const long speed = min(dist, get_creature_speed(thing));
    if (speed <= 0) return;
    step.x.val = thing->mappos.x.val + (step.x.val - thing->mappos.x.val) * speed / dist;
    step.y.val = thing->mappos.y.val + (step.y.val - thing->mappos.y.val) * speed / dist;
    /* The raised rim can overlap the Troll's collision box even though
     * its centre is still over the lower lava surface. */
    step.z.val = get_thing_height_at(thing, &step);
    if (!ft_slab_is_lava(subtile_slab(step.x.stl.num), subtile_slab(step.y.stl.num)) ||
        thing_in_wall_at(thing, &step)) return;
    thing->move_angle_xy = get_angle_xy_to(&thing->mappos, &step);
    ctrl->distance_to_destination = speed;
    move_thing_in_map(thing, &step);
}

/* Keeper orders and room jobs take precedence over an idle ambush. */
static TbBool ft_can_lurk(const struct Thing *thing, const struct CreatureControl *ctrl)
{
    if (ctrl->called_to_arms || (thing->alloc_flags & TAlF_IsControlled))
        return false;
    if (world_wild_creature(thing))
        return true;
    const CrtrStateId state = get_creature_state_besides_interruptions(thing);
    return state == CrSt_CreatureDoingNothing || state == CrSt_CreatureCannotFindAnythingToDo ||
        state == CrSt_CreatureDormant || state == CrSt_GoodDoingNothing;
}

void fire_troll_after_move(struct Thing *thing)
{
    if (netstate_is_client() || thing_is_invalid(thing) || !fire_troll_is_model(thing->model)) /* mp: server */
        return;
    struct CreatureControl *ctrl = creature_control_get_from_thing(thing);
    if (creature_control_invalid(ctrl)) return;
    const GameTurn now = get_gameturn();
    const GameTurn age = now - ctrl->fire_troll_since;
    const TbBool lava = ft_on_lava(thing);
    const TbBool controlled = (thing->alloc_flags & TAlF_IsControlled) != 0;
    if (ft_interrupted(thing, ctrl) || (controlled && ctrl->fire_troll_mode >= FTMode_Submerged &&
        ctrl->fire_troll_mode != FTMode_Grabbing))
    {
        ft_set_mode(ctrl, FTMode_Surface);
        return;
    }
    const CrInstance rock = lava && ctrl->fire_troll_mode != FTMode_Submerged ?
        get_id(instance_desc, "FIRE_TROLL_ROCK_THROW") : CrInst_NULL;
    const TbBool can_load = lava && rock > 0 && rock < INSTANCE_TYPES_MAX &&
        ctrl->instance_available[rock] && creature_instance_has_reset(thing, rock);
    switch (ctrl->fire_troll_mode)
    {
    case FTMode_Submerged:
    {
        /* Reacquire every step. No pursuit survives a pickup, conversion or lost sight. */
        struct Thing *enemy = ft_nearest(thing);
        if (!lava || ctrl->combat_flags || !ft_can_lurk(thing, ctrl))
            ft_set_mode(ctrl, FTMode_Rising);
        else if (thing_exists(enemy))
        {
            const int dir = get_2d_distance(&thing->mappos, &enemy->mappos) <= FT_RISE_DIST_COORD ?
                0 : ft_route(thing, enemy);
            ctrl->fire_troll_direction = 0;
            if (!dir) ft_set_mode(ctrl, FTMode_Rising);
            else ft_swim(thing, ctrl, dir);
        }
        else
        {
            if (age % 40 == 1) ctrl->fire_troll_direction = 1 + THING_RANDOM(thing, 4);
            if (age % 40 > 0 && age % 40 <= 15 && ctrl->fire_troll_direction <= 4)
                ft_swim(thing, ctrl, ctrl->fire_troll_direction);
        }
        return;
    }
    case FTMode_Rising:
        if (age >= FT_TRANSITION_TURNS)
            ft_set_mode(ctrl, can_load ? FTMode_Grabbing : FTMode_Surface);
        return;
    case FTMode_Grabbing:
        if (!can_load) ft_set_mode(ctrl, FTMode_Surface);
        else if (age >= FT_GRAB_TURNS) ft_set_mode(ctrl, FTMode_Rock);
        return;
    case FTMode_Submerging:
        if (!lava || ctrl->combat_flags || !ft_can_lurk(thing, ctrl) || thing_exists(ft_nearest(thing)))
            ft_set_mode(ctrl, FTMode_Surface);
        else if (age >= FT_TRANSITION_TURNS)
            ft_set_mode(ctrl, FTMode_Submerged);
        return;
    }
    /* Keep a loaded rock on the bank. Never begin a pickup in the middle
     * of an attack, or override a keeper's orders with autonomous swimming. */
    if (ctrl->fire_troll_mode == FTMode_Surface && can_load && !ctrl->instance_id &&
        !creature_is_fleeing_combat(thing))
    {
        ft_set_mode(ctrl, FTMode_Grabbing);
        return;
    }
    if (!lava || ctrl->combat_flags || ctrl->instance_id || !ft_can_lurk(thing, ctrl) ||
        thing_exists(ft_nearest(thing)))
        ctrl->fire_troll_since = now;
    else if (age >= FT_RESUBMERGE_TURNS)
        ft_set_mode(ctrl, FTMode_Submerging);
}

void fire_troll_test_turn(void)
{
    static int done = 0;
    if (done || netstate_is_client()) /* mp: test */
        return;
    const char *v = getenv("KFX_FIRE_TROLL_TEST");
    if ((v == NULL) || (atoi(v) <= 0))
        return;
    if (get_gameturn() < 20)
        return;
    const ThingModel ft_model = get_id(creature_desc, "FIRE_TROLL");
    if (ft_model <= 0)
        return;
    struct Thing *heart = find_players_dungeon_heart(0);
    if (!thing_exists(heart))
        return;
    done = 1;

    const MapSlabCoord hx = subtile_slab(heart->mappos.x.stl.num);
    const MapSlabCoord hy = subtile_slab(heart->mappos.y.stl.num);

    /* Open claimed path east to a 4x4 Lava pool for wild submerged Fire Trolls */
    for (int dy = -1; dy <= 1; dy++)
        place_slab_type_on_map(SlbT_CLAIMED, slab_subtile_center(hx + 3), slab_subtile_center(hy + dy), 0, 0);
    for (int dy = -2; dy <= 1; dy++)
        for (int dx = 4; dx <= 7; dx++)
            place_slab_type_on_map(SlbT_LAVA, slab_subtile_center(hx + dx), slab_subtile_center(hy + dy), game.neutral_player_num, 0);

    /* 3x3 Lair west & 3x3 Hatchery south so the Keeper-owned Fire Troll can sleep & roast chickens right away */
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -5; dx <= -3; dx++)
        {
            place_slab_type_on_map(SlbT_CLAIMED, slab_subtile_center(hx + dx), slab_subtile_center(hy + dy), 0, 0);
            place_room(0, RoK_LAIR, slab_subtile_center(hx + dx), slab_subtile_center(hy + dy));
        }
    for (int dy = 4; dy <= 6; dy++)
        for (int dx = -1; dx <= 1; dx++)
        {
            place_slab_type_on_map(SlbT_CLAIMED, slab_subtile_center(hx + dx), slab_subtile_center(hy + dy), 0, 0);
            place_room(0, RoK_GARDEN, slab_subtile_center(hx + dx), slab_subtile_center(hy + dy));
        }

    /* 3x3 Torture Chamber north of Heart so you can drop a Fire Troll in right away! */
    for (int dy = -6; dy <= -4; dy++)
        for (int dx = -1; dx <= 1; dx++)
        {
            place_slab_type_on_map(SlbT_CLAIMED, slab_subtile_center(hx + dx), slab_subtile_center(hy + dy), 0, 0);
            place_room(0, RoK_TORTURE, slab_subtile_center(hx + dx), slab_subtile_center(hy + dy));
        }

    /* 1 Keeper-owned Fire Troll right next to the Heart */
    struct Coord3d pos;
    pos.x.val = subtile_coord_center(slab_subtile_center(hx + 2));
    pos.y.val = subtile_coord_center(slab_subtile_center(hy));
    pos.z.val = get_floor_height_at(&pos);
    struct Thing *owned = create_creature(&pos, ft_model, 0);

    /* 2 Wild Submerged Fire Trolls roaming the 4x4 Lava pool */
    int wild_made = 0;
    const int wx[2] = {5, 6};
    const int wy[2] = {-1, 0};
    for (int k = 0; k < 2; k++)
    {
        pos.x.val = subtile_coord_center(slab_subtile_center(hx + wx[k]));
        pos.y.val = subtile_coord_center(slab_subtile_center(hy + wy[k]));
        pos.z.val = get_floor_height_at(&pos);
        struct Thing *wt = create_creature(&pos, ft_model, PLAYER_GOOD);
        if (thing_exists(wt))
        {
            struct CreatureControl *wctrl = creature_control_get_from_thing(wt);
            if (!creature_control_invalid(wctrl))
            {
                wctrl->party.objective = CHeroTsk_DefendSpawn;
                wctrl->party.original_objective = CHeroTsk_DefendSpawn;
                wctrl->party.target_plyr_idx = -1;
            }
            fire_troll_submerge_at_once(wt);
            wild_made++;
        }
    }
    SYNCLOG("Fire Troll test: spawned %d keeper-owned + %d submerged wild Fire Trolls in 4x4 lava pool beside heart",
        thing_exists(owned) ? 1 : 0, wild_made);
}
