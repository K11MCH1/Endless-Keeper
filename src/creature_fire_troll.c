/******************************************************************************/
// Endless Keeper: Fire Troll lava-submerge, rising, rock-throw, and roaming logic.
/******************************************************************************/
#include "creature_fire_troll.h"

#include <stdlib.h>
#include <string.h>
#include "bflib_math.h"
#include "config_creature.h"
#include "engine_arrays.h"
#include "creature_graphics.h"
#include "creature_control.h"
#include "creature_graphics.h"
#include "creature_instances.h"
#include "creature_senses.h"
#include "creature_states.h"
#include "creature_states_combt.h"
#include "creature_states_hero.h"
#include "creature_states_lair.h"
#include "custom_sprites.h"
#include "game_legacy.h"
#include "map_data.h"
#include "net_state.h"
#include "player_data.h"
#include "player_instances.h"
#include "room_data.h"
#include "room_util.h"
#include "map_blocks.h"
#include "map_utils.h"
#include "config_objects.h"
#include "slab_data.h"
#include "thing_creature.h"
#include "thing_data.h"
#include "thing_list.h"
#include "thing_navigate.h"
#include "thing_physics.h"
#include "world_stream.h"
#include "post_inc.h"

#define FT_MAX_THINGS       THINGS_COUNT
#define FT_TRANSITION_TURNS 50U   /* 2.5 seconds at 20 turns/sec */
#define FT_GRAB_TURNS       20U   /* 1.0 second rock pickup from lava */
#define FT_RESUBMERGE_TURNS 200U  /* 10.0 seconds roaming on top of lava */
#define FT_RISE_DIST_COORD  1536  /* 2 slabs = 2 * 3 * 256 */
#define FT_SIGHT_DIST_COORD 6144  /* 8 slabs = 24 subtiles */

struct FireTrollRec {
    uint32_t creation_turn;
    uint8_t mode;
    uint32_t phase_start;
    uint32_t lava_roam_start;
    uint32_t next_roam_turn;
    ThingIndex target_idx;
};

static struct FireTrollRec ft_state[FT_MAX_THINGS];

void fire_troll_reset_all(void)
{
    memset(ft_state, 0, sizeof(ft_state));
}

TbBool fire_troll_is_model(long model)
{
    if (model <= 0)
        return false;
    const char *name = creature_code_name(model);
    return (name != NULL) && (strcmp(name, "FIRE_TROLL") == 0);
}

static struct FireTrollRec *ft_rec(const struct Thing *thing)
{
    if (thing_is_invalid(thing) || (thing->index <= 0) || (thing->index >= FT_MAX_THINGS))
        return NULL;
    struct FireTrollRec *r = &ft_state[thing->index];
    if (r->creation_turn != (uint32_t)thing->creation_turn)
    {
        memset(r, 0, sizeof(*r));
        r->creation_turn = (uint32_t)thing->creation_turn;
        r->mode = FTMode_Surface;
    }
    return r;
}

static TbBool ft_on_lava(const struct Thing *thing)
{
    const struct SlabMap *slb = get_slabmap_thing_is_on(thing);
    return (!slabmap_block_invalid(slb)) && (slb->kind == SlbT_LAVA);
}

TbBool fire_troll_is_submerged(const struct Thing *thing)
{
    if (!fire_troll_is_model(thing->model))
        return false;
    const struct FireTrollRec *r = ft_rec(thing);
    return (r != NULL) && (r->mode == FTMode_Submerged);
}

TbBool fire_troll_is_hidden(const struct Thing *thing)
{
    if (!fire_troll_is_model(thing->model))
        return false;
    const struct FireTrollRec *r = ft_rec(thing);
    return (r != NULL) && (r->mode == FTMode_Submerged);
}

static void ft_set_mode(struct Thing *thing, struct FireTrollRec *r, uint8_t new_mode, uint32_t now)
{
    if (r->mode == new_mode)
        return;
    r->mode = new_mode;
    if ((new_mode == FTMode_Rising) || (new_mode == FTMode_Submerging) || (new_mode == FTMode_Grabbing) || (new_mode == FTMode_Submerged))
        r->phase_start = now;
    set_creature_graphic(thing);
}

static TbBool ft_slab_is_lava(MapSlabCoord sx, MapSlabCoord sy)
{
    const struct SlabMap *slb = get_slabmap_block(sx, sy);
    return (!slabmap_block_invalid(slb)) && (slb->kind == SlbT_LAVA);
}

/* Pick the adjacent lava slab closest to target; returns false if no adjacent lava slab gets closer (at lava edge). */
static TbBool ft_lava_step_toward(const struct Thing *thing, const struct Coord3d *target, struct Coord3d *out_pos)
{
    const MapSlabCoord sx = subtile_slab(thing->mappos.x.stl.num);
    const MapSlabCoord sy = subtile_slab(thing->mappos.y.stl.num);
    const MapCoord cur_d = get_2d_distance(&thing->mappos, target);
    MapCoord best_d = cur_d;
    TbBool found = false;
    for (int dy = -1; dy <= 1; dy++)
    {
        for (int dx = -1; dx <= 1; dx++)
        {
            if ((dx == 0) && (dy == 0))
                continue;
            const MapSlabCoord nx = sx + dx;
            const MapSlabCoord ny = sy + dy;
            if (!ft_slab_is_lava(nx, ny))
                continue;
            struct Coord3d cand;
            cand.x.val = subtile_coord_center(slab_subtile_center(nx));
            cand.y.val = subtile_coord_center(slab_subtile_center(ny));
            cand.z.val = get_floor_height_at(&cand);
            const MapCoord d = get_2d_distance(&cand, target);
            if (d < best_d)
            {
                best_d = d;
                *out_pos = cand;
                found = true;
            }
        }
    }
    return found;
}

void fire_troll_submerge_at_once(struct Thing *thing)
{
    if (thing_is_invalid(thing) || !fire_troll_is_model(thing->model))
        return;
    struct FireTrollRec *r = ft_rec(thing);
    if (r == NULL)
        return;
    r->lava_roam_start = 0;
    ft_set_mode(thing, r, FTMode_Submerged, (uint32_t)get_gameturn());
}

TbBool fire_troll_transition_anim(const struct Thing *thing, unsigned short *gfx, long *speed)
{
    if (thing_is_invalid(thing) || !fire_troll_is_model(thing->model))
        return false;
    const struct FireTrollRec *r = ft_rec(thing);
    if (r == NULL)
        return false;
    if ((r->mode == FTMode_Rising) || (r->mode == FTMode_Submerging) || (r->mode == FTMode_Grabbing))
    {
        if (gfx != NULL) *gfx = CGI_Stand;
        if (speed != NULL) *speed = 0;
        return true;
    }
    return false;
}

int fire_troll_transition_frame(const struct Thing *thing, int max_frames)
{
    if (thing_is_invalid(thing) || !fire_troll_is_model(thing->model) || (max_frames <= 0))
        return -1;
    const struct FireTrollRec *r = ft_rec(thing);
    if (r == NULL)
        return -1;
    uint32_t dur = 0;
    if ((r->mode == FTMode_Rising) || (r->mode == FTMode_Submerging))
        dur = FT_TRANSITION_TURNS;
    else if (r->mode == FTMode_Grabbing)
        dur = FT_GRAB_TURNS;
    else
        return -1;
    const uint32_t elapsed = (uint32_t)get_gameturn() - r->phase_start;
    int frame = (int)((elapsed * (uint32_t)max_frames) / dur);
    if (frame < 0) frame = 0;
    if (frame >= max_frames) frame = max_frames - 1;
    return frame;
}

int32_t fire_troll_anim(const struct Thing *thing, unsigned short seq_idx)
{
    if (thing_is_invalid(thing) || !fire_troll_is_model(thing->model))
        return 0;
    const struct FireTrollRec *r = ft_rec(thing);
    if (r == NULL)
        return 0;

    if (r->mode == FTMode_Submerged)
    {
        if ((seq_idx == CGI_Ambulate) || (seq_idx == CGI_Drag))
            return get_anim_id_("FIRE_TROLL_SUBMERGEDAMBULATE");
        return get_anim_id_("FIRE_TROLL_SUBMERGEDSTAND");
    }
    if (r->mode == FTMode_Rising)
        return get_anim_id_("FIRE_TROLL_LAVARISE");
    if (r->mode == FTMode_Submerging)
        return get_anim_id_("FIRE_TROLL_LAVASUBMERGE");
    if (r->mode == FTMode_Grabbing)
        return get_anim_id_("FIRE_TROLL_LAVAGRAB");

    if (r->mode == FTMode_Rock)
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

static struct Thing *ft_find_nearest_enemy(struct Thing *thing, MapCoord *out_dist)
{
    struct Thing *best = INVALID_THING;
    MapCoord best_d = FT_SIGHT_DIST_COORD;
    const struct StructureList *slist = get_list_for_thing_class(TCls_Creature);
    unsigned long k = 0;
    long i = slist->index;
    while (i != 0)
    {
        struct Thing *other = thing_get(i);
        if (thing_is_invalid(other))
            break;
        i = other->next_of_class;
        if ((other->index != thing->index) && !creature_is_dying(other)
            && !thing_is_picked_up(other) && !fire_troll_is_hidden(other)
            && !creature_is_being_unconscious(other)
            && players_are_enemies(thing->owner, other->owner))
        {
            const MapCoord d = get_2d_distance(&thing->mappos, &other->mappos);
            if (d < best_d)
            {
                best_d = d;
                best = other;
            }
        }
        k++;
        if (k > THINGS_COUNT)
            break;
    }
    if (out_dist != NULL)
        *out_dist = best_d;
    return best;
}

static TbBool ft_rock_throw_ready(const struct Thing *thing)
{
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    if (creature_control_invalid(cctrl))
        return false;
    const CrInstance inst = get_id(instance_desc, "FIRE_TROLL_ROCK_THROW");
    if (inst <= 0)
        return false;
    return creature_instance_has_reset(thing, inst);
}

static void ft_update_torture_table(struct Thing *thing, struct CreatureControl *cctrl, uint32_t now)
{
    if (cctrl->tortured.assigned_torturer <= 0)
        return;
    struct Thing *tbl = thing_get(cctrl->tortured.assigned_torturer);
    if (!thing_exists(tbl) || ((tbl->rendering_flags & TRF_Invisible) != 0))
        return;
    const MapCoord dist = get_2d_distance(&thing->mappos, &tbl->mappos);
    if (dist > 2560) /* transform once the Fire Troll approaches within ~3.3 slabs */
        return;
    const int32_t anim_id = get_anim_id_("FIRE_TROLL_TORTURE_TRANSFORM");
    if (anim_id <= 0)
        return;
    const unsigned short spr = (unsigned short)get_td_animation_sprite(anim_id);
    if (spr == 0)
        return;
    if (tbl->anim_sprite != spr)
    {
        tbl->anim_sprite = spr;
        tbl->max_frames = keepersprite_frames(spr);
        tbl->current_frame = 0;
        tbl->anim_time = 0;
        tbl->anim_speed = 0;
        cctrl->tortured.state_start_turn = now;
    }
    const uint32_t elapsed = now - (uint32_t)cctrl->tortured.state_start_turn;
    const int mf = (tbl->max_frames > 0) ? (int)tbl->max_frames : 12;
    int fr = (int)((elapsed * (uint32_t)mf) / 24U); /* 1.2s smooth transformation */
    if (fr >= mf) fr = mf - 1;
    if (fr < 0) fr = 0;
    tbl->current_frame = (unsigned char)fr;
    tbl->anim_time = (int32_t)fr << 8;
}

void fire_troll_after_move(struct Thing *thing)
{
    if (netstate_is_client() || thing_is_invalid(thing) || !fire_troll_is_model(thing->model))
        return;
    struct FireTrollRec *r = ft_rec(thing);
    struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    if ((r == NULL) || creature_control_invalid(cctrl))
        return;

    const uint32_t now = (uint32_t)get_gameturn();

    /* Transform assigned torture table into the water-dunking contraption as the Fire Troll approaches! */
    ft_update_torture_table(thing, cctrl, now);

    /* Interrupt special lava modes if dead, held, sleeping, eating, or tortured */
    if (creature_is_dying(thing) || thing_is_picked_up(thing)
        || creature_is_sleeping(thing) || creature_is_being_tortured(thing)
        || (thing->active_state == CrSt_CreatureEat))
    {
        ft_set_mode(thing, r, FTMode_Surface, now);
        r->lava_roam_start = 0;
        return;
    }

    const TbBool on_lava = ft_on_lava(thing);
    const TbBool in_combat = (cctrl->combat_flags != 0);

    if (r->mode == FTMode_Submerged)
    {
        /* Never stay submerged on dry floor — play full LavaRise instead of popping! */
        if (!on_lava)
        {
            ft_set_mode(thing, r, FTMode_Rising, now);
            return;
        }
        /* If already in combat somehow, rise out immediately without disrupting combat */
        if (in_combat)
        {
            ft_set_mode(thing, r, FTMode_Rising, now);
            return;
        }
        MapCoord enemy_dist = FT_SIGHT_DIST_COORD;
        struct Thing *enemy = ft_find_nearest_enemy(thing, &enemy_dist);
        if (!thing_is_invalid(enemy))
        {
            r->target_idx = enemy->index;
            struct Coord3d lava_step;
            const TbBool can_swim_closer = ft_lava_step_toward(thing, &enemy->mappos, &lava_step);
            /* Rise out of lava at 2 slabs distance OR as soon as we reach the lava edge facing the enemy! */
            if ((enemy_dist <= FT_RISE_DIST_COORD) || !can_swim_closer)
            {
                ft_set_mode(thing, r, FTMode_Rising, now);
                r->next_roam_turn = now + 15U;
                return;
            }
            /* Chase enemy strictly across lava slabs so he never walks onto floor while submerged */
            if ((now >= r->next_roam_turn) || (thing->active_state != CrSt_MoveToPosition))
            {
                setup_person_move_to_coord(thing, &lava_step, NavRtF_Default);
                r->next_roam_turn = now + 12U;
            }
        }
        else if ((now >= r->next_roam_turn) || (thing->active_state != CrSt_MoveToPosition))
        {
            /* Roam randomly around nearby lava slabs */
            const MapSlabCoord sx = subtile_slab(thing->mappos.x.stl.num);
            const MapSlabCoord sy = subtile_slab(thing->mappos.y.stl.num);
            for (int tries = 0; tries < 8; tries++)
            {
                const MapSlabCoord nx = sx + (MapSlabCoord)((int)THING_RANDOM(thing, 3) - 1);
                const MapSlabCoord ny = sy + (MapSlabCoord)((int)THING_RANDOM(thing, 3) - 1);
                if (ft_slab_is_lava(nx, ny))
                {
                    struct Coord3d pos;
                    pos.x.val = subtile_coord_center(slab_subtile_center(nx));
                    pos.y.val = subtile_coord_center(slab_subtile_center(ny));
                    pos.z.val = get_floor_height_at(&pos);
                    setup_person_move_to_coord(thing, &pos, NavRtF_Default);
                    break;
                }
            }
            r->next_roam_turn = now + 40U;
        }
        return;
    }

    if (r->mode == FTMode_Rising)
    {
        /* Rise out of the lava over 2.5 seconds (50 turns), walking forward toward target */
        MapCoord enemy_dist = FT_SIGHT_DIST_COORD;
        struct Thing *enemy = thing_get(r->target_idx);
        if (thing_is_invalid(enemy) || creature_is_dying(enemy) || !players_are_enemies(thing->owner, enemy->owner))
            enemy = ft_find_nearest_enemy(thing, &enemy_dist);
        /* Only nudge movement if not already in combat; keep him on lava until near end of rise */
        if (!in_combat && !thing_is_invalid(enemy) && ((now - r->phase_start) >= 25U)
            && ((now >= r->next_roam_turn) || (thing->active_state != CrSt_MoveToPosition)))
        {
            setup_person_move_to_coord(thing, &enemy->mappos, NavRtF_Default);
            r->next_roam_turn = now + 15U;
        }
        if ((now - r->phase_start) >= FT_TRANSITION_TURNS)
        {
            if (on_lava && ft_rock_throw_ready(thing))
                ft_set_mode(thing, r, FTMode_Grabbing, now);
            else
                ft_set_mode(thing, r, FTMode_Surface, now);
            r->lava_roam_start = 0;

        }
        return;
    }

    if (r->mode == FTMode_Submerging)
    {
        MapCoord enemy_dist = FT_SIGHT_DIST_COORD;
        struct Thing *enemy = ft_find_nearest_enemy(thing, &enemy_dist);
        if (!on_lava || in_combat || !thing_is_invalid(enemy))
        {
            ft_set_mode(thing, r, FTMode_Surface, now);
            r->lava_roam_start = 0;

            return;
        }
        if ((now - r->phase_start) >= FT_TRANSITION_TURNS)
        {
            ft_set_mode(thing, r, FTMode_Submerged, now);
            r->lava_roam_start = 0;
        }
        return;
    }

    if (r->mode == FTMode_Grabbing)
    {
        if (!on_lava)
        {
            ft_set_mode(thing, r, FTMode_Surface, now);
            return;
        }
        if ((now - r->phase_start) >= FT_GRAB_TURNS)
            ft_set_mode(thing, r, ft_rock_throw_ready(thing) ? FTMode_Rock : FTMode_Surface, now);
        return;
    }

    /* Mode 1 (Surface) / Mode 2 (Rock) */
    if (on_lava && ft_rock_throw_ready(thing))
    {
        if (r->mode != FTMode_Rock)
        {
            ft_set_mode(thing, r, FTMode_Grabbing, now);
            return;
        }
    }
    else
    {
        ft_set_mode(thing, r, FTMode_Surface, now);
    }

    if (!in_combat)
    {
        MapCoord enemy_dist = FT_SIGHT_DIST_COORD;
        struct Thing *enemy = ft_find_nearest_enemy(thing, &enemy_dist);
        if (!thing_is_invalid(enemy))
        {
            r->lava_roam_start = 0;
            return;
        }
        if (on_lava)
        {
            if (r->lava_roam_start == 0)
                r->lava_roam_start = now;
            else if ((now - r->lava_roam_start) >= FT_RESUBMERGE_TURNS)
            {
                /* Roamed on top of lava for 10 seconds -> submerge again (reverse of rising)! */
                ft_set_mode(thing, r, FTMode_Submerging, now);
                r->lava_roam_start = 0;
            }
            return;
        }
    }
    r->lava_roam_start = 0;
}


void fire_troll_test_turn(void)
{
    static int done = 0;
    if (done || netstate_is_client())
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
                wctrl->party.objective = CHeroTsk_AttackEnemies;
                wctrl->party.target_plyr_idx = 0;
            }
            fire_troll_submerge_at_once(wt);
            wild_made++;
        }
    }
    SYNCLOG("Fire Troll test: spawned %d keeper-owned + %d submerged wild Fire Trolls in 4x4 lava pool beside heart",
        thing_exists(owned) ? 1 : 0, wild_made);
}
