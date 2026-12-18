/** @file forest_elf_trap.c
 * Endless world: a wild archer waits above the path in the pine on her slab.
 */
#include "pre_inc.h"
#include "forest_elf_trap.h"
#include <stdio.h>
#include <limits.h>
#include "config_terrain.h"
#include <stdlib.h>
#include "config.h"
#include "config_creature.h"
#include "creature_battle.h"
#include "creature_control.h"
#include "creature_states.h"
#include "creature_submerge.h"
#include "engine_camera.h"
#include "game_legacy.h"
#include "map_columns.h"
#include "map_data.h"
#include "net_state.h"
#include "player_data.h"
#include "player_instances.h"
#include "power_hand.h"
#include "slab_data.h"
#include "thing_creature.h"
#include "thing_data.h"
#include "thing_list.h"
#include "thing_physics.h"
#include "thing_navigate.h"
#include "thing_stats.h"
#include "world_stream.h"
#include "world_truce.h"
#include "post_inc.h"

struct Perch {
    int x, y, level, height;
    PlayerNumber owner;
    ThingModel model;
    ThingIndex elf, victim;
    GameTurn born, victim_born;
};
static TbBool enemy(const struct Perch *p, const struct Thing *t)
{
    if (!thing_exists(t) || !thing_is_creature(t) || !players_are_enemies(p->owner, t->owner)
        || world_truce_no_touch(t, p->owner) || t->health <= 0 || thing_is_in_limbo(t)
        || thing_is_picked_up(t) || thing_is_dragged_or_pulled(t) || creature_is_dying(t)
        || creature_is_being_unconscious(t) || creature_is_kept_in_custody(t)
        || creature_is_being_dropped(t) || creature_submerge_untouchable(t)
        || (get_creature_model_flags(t) & CMF_IsSpectator)) return false;
    const struct CreatureControl *cc = creature_control_get_from_thing(t);
    return !creature_control_invalid(cc) && !cc->stateblock_flags;
}

static struct Thing *find_walker(const struct Perch *p)
{
    const int cx = slab_subtile_center(subtile_slab(p->x)), cy = slab_subtile_center(subtile_slab(p->y));
    struct Thing *best = INVALID_THING;
    int nearest = INT_MAX;
    /* The host slab and its complete one-slab border, even if the pine
     * was moved to a corner of its slab when spacing the trees. */
    const int reach = STL_PER_SLB + STL_PER_SLB/2;
    for (int y = cy-reach; y <= cy+reach; ++y)
        for (int x = cx-reach; x <= cx+reach; ++x) {
            const struct Map *block = get_map_block_at(x,y);
            if (map_block_invalid(block)) continue;
            ThingIndex idx = get_mapwho_thing_index(block);
            for (int n = 0; idx && n < THINGS_COUNT; ++n) {
                struct Thing *t = thing_get(idx);
                if (thing_is_invalid(t)) break;
                idx = t->next_on_mapblk;
                if (!enemy(p,t) || (t->movement_flags & TMvF_Flying) || !thing_touching_floor(t)) continue;
                int d = (x-p->x)*(x-p->x) + (y-p->y)*(y-p->y);
                if (d < nearest) {
                    best = t;
                    nearest = d;
                }
            }
        }
    return best;
}

/* Land on the slab the victim entered. Choose a walkable subtile near the
 * pine, preferring space beside the victim to sharing its exact position. */
static void drop(struct Perch *p, struct Thing *target, struct Thing *elf)
{
    const int cx = slab_subtile_center(coord_slab(target->mappos.x.val));
    const int cy = slab_subtile_center(coord_slab(target->mappos.y.val));
    struct Coord3d landing = {0};
    const int clearance = creature_stats_get(p->model)->size_z;
    int best = INT_MAX;
    for (int y = cy-1; y <= cy+1; ++y)
        for (int x = cx-1; x <= cx+1; ++x) {
            const struct Map *block = get_map_block_at(x,y);
            if (map_block_invalid(block) || (block->flags & SlbAtFlg_Blocking) || forest_obstacle_at(x,y)) continue;
            struct Coord3d pos = {0};
            pos.x.val = subtile_coord_center(x);
            pos.y.val = subtile_coord_center(y);
            pos.z.val = get_floor_height_at(&pos);
            if (abs(pos.z.val-target->mappos.z.val) > 128 || get_ceiling_height_at(&pos)-pos.z.val < clearance+COORD_PER_STL) continue;
            int score = (x-p->x)*(x-p->x)+(y-p->y)*(y-p->y);
            if (x == target->mappos.x.stl.num && y == target->mappos.y.stl.num) score += 100;
            if (score < best) {
                best = score;
                landing = pos;
            }
        }
    if (best == INT_MAX) return;
    p->height = min(5*COORD_PER_STL, get_ceiling_height_at(&landing)-landing.z.val-clearance);
    landing.z.val += p->height;
    elf->flags &= ~TAF_Perched;
    move_thing_in_map(elf, &landing);
    elf->floor_height = landing.z.val - p->height;
    elf->move_angle_xy = get_angle_xy_to(&elf->mappos, &target->mappos);
    initialise_thing_state(elf, CrSt_CreatureBeingDropped);
    p->elf = elf->index;
    p->born = elf->creation_turn;
    p->victim = target->index;
    p->victim_born = target->creation_turn;
}

/* The creature itself owns the waiting state, including the map limit,
 * level, creation turn and the usual pack expiry rules. Only a short leap
 * needs extra information to direct the first shot on landing. */
static struct Perch leaps[THINGS_COUNT];

TbBool forest_elf_wait(struct Thing *elf)
{
    struct Perch *p = &leaps[elf->index];
    if (elf->flags & TAF_Perched) {
        const int sx=coord_slab(elf->mappos.x.val), sy=coord_slab(elf->mappos.y.val);
        if (!forest_perch(sx,sy) || elf->owner!=PLAYER_GOOD || elf->health<0) {
            elf->flags &= ~TAF_Perched;
            return false;
        }
        *p=(struct Perch){.x=slab_subtile(sx,0), .y=slab_subtile(sy,0), .owner=elf->owner, .model=elf->model};
        struct Thing *walker=find_walker(p);
        if (thing_exists(walker)) drop(p,walker,elf);
        return true;
    }
    if (p->elf && p->born==elf->creation_turn && !creature_is_being_dropped(elf)) {
        struct Thing *t=thing_get(p->victim);
        if (elf->owner==p->owner && !thing_is_picked_up(elf) && !creature_is_dying(elf) &&
            enemy(p,t) && t->creation_turn==p->victim_born && !creature_control_get_from_thing(elf)->combat_flags)
            set_creature_in_combat(elf,t,AttckT_Ranged);
        p->elf=0;
    }
    return false;
}

int forest_elf_shadow_strength(int x, int y)
{
    const struct Map *block=get_map_block_at(x+1,y+1);
    if (map_block_invalid(block)) return 0;
    ThingIndex idx=get_mapwho_thing_index(block);
    for (int n=0; idx && n<THINGS_COUNT; n++) {
        const struct Thing *t=thing_get(idx);
        if (thing_is_invalid(t)) break;
        if (thing_is_creature(t) && (t->flags & TAF_Perched)) return 100;
        idx=t->next_on_mapblk;
    }
    return 0;
}

void forest_elf_drop_pose(const struct Thing *t, struct Coord3d *pose)
{
    const struct Perch *p=&leaps[t->index];
    if (p->elf==t->index && p->born==t->creation_turn && p->height>0) {
        const int h=min(p->height,max(0,pose->z.val-t->floor_height));
        pose->x.val+=(subtile_coord_center(p->x)-pose->x.val)*h/p->height;
        pose->y.val+=(subtile_coord_center(p->y)-pose->y.val)*h/p->height;
    }
}
