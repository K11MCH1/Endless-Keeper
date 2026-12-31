/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_workshop.c
 *     Endless worlds: traps and doors bought with gold, their boxes built to order (2026-12-03).
 * @par Purpose:
 *     The user, 2026-12-03: "The penalty is no longer that you need to wait for a random trap or door to be
 *     constructed at the workshop. The penalty is now wait time and Gold." In an endless world, for every keeper:
 *     - A trap or door is there to place once it is unlocked; placing it costs its price (`wtd_base`: Poison Gas
 *       3,000, Alarm 1,000, Lightning 6,000, Word of Power 8,000, Boulder 12,000, Lava 4,000; the user's door choice:
 *       Wooden 1,000, Braced 2,000, Iron 4,000, Magic 6,000, Secret 5,000; others four times their selling value), +200
 *       Gold for each Workshop level of it above the first. The panel shows the price, not a number to place.
 *     - A trap is placed as before, see-through and unarmed; a door is placed as a plan: its door slab stands open
 *       (the open frame), the closed door is drawn see-through over it (`world_plan_door_column`, engine_render.c), it
 *       can't be locked and has 1 health (an enemy breaks it in one blow).
 *     - The Workshop builds a box for every placed trap that is empty (also one that ran out of charges: free, the
 *       user's choice) and every door plan, minus the boxes the keeper already has; the oldest first. A box takes the
 *       config's manufacture points, +25% for each Workshop level of it above the first (the user's choice).
 *     - Imps carry the box to the trap (as before) or to the door plan (the same task; door boxes look like trap
 *       boxes); a door whose box arrives stands, closed, at its full health.
 *     - Selling gives the whole price back while the box was never brought, half of it after (the user's choice).
 *     - With no box to build, the Workshop's workers still level a trap or door (world_workshop_focus); its workers
 *       and the Library's no longer take room space that its boxes and books need (room_jobs.c), so a full room
 *       keeps them working.
 *     Computer keepers place traps and doors when they can pay for them and keep a reserve for wages.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_text.h"
#include "world_workshop.h"

#include <string.h>
#include <stdlib.h>
#include <stdio.h>

#include "game_legacy.h"
#include "globals.h"
#include "config_trapdoor.h"
#include "config_terrain.h"
#include "config_objects.h"
#include "dungeon_data.h"
#include "player_data.h"
#include "player_utils.h"
#include "player_instances.h"
#include "thing_data.h"
#include "thing_list.h"
#include "thing_objects.h"
#include "thing_doors.h"
#include "thing_stats.h"
#include "room_data.h"
#include "room_workshop.h"
#include "map_blocks.h"
#include "map_ceiling.h"
#include "map_columns.h"
#include "map_data.h"
#include "slab_data.h"
#include "ariadne.h"
#include "ariadne_update.h"
#include "config_sounds.h"
#include "spdigger_stack.h"
#include "gui_soundmsgs.h"
#include "gui_draw.h"
#include "creature_control.h"
#include "frontend.h"
#include "sounds.h"
#include "world_outpost.h"
#include "world_stream.h"
#include "world_deathmatch.h"
#include "net_state.h"
#include "world_progress.h"
#include "world_pentagram_hooks.h"
#include "thing_creature.h"
#include "room_library.h"
#include "local_camera.h"
#include "thing_navigate.h"
#include "creature_states.h"
#include "config_magic.h"
#include "thing_traps.h"
#include "config_creature.h"
#include "slab_data.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif

long find_in_dungeon_imp_stack_using_pos(SubtlCodedCoords stl_num, SpDiggerTaskType task_type, const struct Dungeon *dungeon);
void gui_area_trap_button(struct GuiButton *gbtn);
void gui_area_big_trap_button(struct GuiButton *gbtn);

#define WTD_LEVEL_STEP 200   /* gold more for each Workshop level */
#define WTD_TIME_STEP 25     /* percent more build time for each Workshop level */

/** What each keeper's Workshop builds next is looked up again this often (the lists are walked then). */
#define WWS_PICK_TURNS 16

static TbBool wws_has_need[PLAYERS_MAX];

TbBool world_workshop_purchases = true;

void world_workshop_setting_turn(void)
{
    if (netstate_thin_mode() && netstate_is_client()) /* mp: D66 */
        return; /* (the server's comes with its game state) */
    const uint8_t classic = world_workshop_purchases && !dm_classic_active() ? 0 : 1;
    if (game.world_workshop_classic != classic)
    {
        game.world_workshop_classic = classic;
        SYNCLOG("World workshop: traps and doors %s", classic ? "the stock way (the option is off)" : "bought with gold");
    }
}

TbBool world_workshop_rules(PlayerNumber p)
{
    return !game.world_workshop_classic && world_workshop_room_rules(p);
}

TbBool world_workshop_room_rules(PlayerNumber p)
{
    if (!world_uses_endless_rules() || (p < 0) || (p >= PLAYERS_COUNT) || (p >= PLAYERS_MAX) || (p == PLAYER_GOOD) || (p == game.neutral_player_num))
        return false;
    return !dungeon_invalid(get_players_num_dungeon(p));
}

static GoldAmount wtd_base(ThingClass cls, ThingModel model)
{
    static const struct { const char *name; GoldAmount price; } traps[] = {
        {"POISON_GAS", 3000}, {"ALARM", 1000}, {"LIGHTNING", 6000}, {"WORD_OF_POWER", 8000}, {"BOULDER", 12000}, {"LAVA", 4000}};
    static const struct { const char *name; GoldAmount price; } doors[] = {
        {"WOOD", 1000}, {"BRACED", 2000}, {"STEEL", 4000}, {"MAGIC", 6000}, {"SECRET", 5000}};
    GoldAmount sell = 0;
    if (cls == TCls_Trap)
    {
        if ((model <= 0) || (model >= game.conf.trapdoor_conf.trap_types_count))
            return 0;
        const char *name = trap_code_name(model);
        for (size_t i = 0; (name != NULL) && (i < sizeof(traps) / sizeof(traps[0])); i++)
            if (strcmp(name, traps[i].name) == 0)
                return traps[i].price;
        sell = get_trap_model_stats(model)->selling_value;
    } else if (cls == TCls_Door)
    {
        if ((model <= 0) || (model >= game.conf.trapdoor_conf.door_types_count))
            return 0;
        const char *name = door_code_name(model);
        for (size_t i = 0; (name != NULL) && (i < sizeof(doors) / sizeof(doors[0])); i++)
            if (strcmp(name, doors[i].name) == 0)
                return doors[i].price;
        sell = get_door_model_stats(model)->selling_value;
    } else
        return 0;
    return max((GoldAmount)500, (GoldAmount)(sell * 4)); /* (a mod's trap or door) */
}

GoldAmount world_trapdoor_price_at(ThingClass cls, ThingModel model, int level)
{
    return wtd_base(cls, model) + (GoldAmount)WTD_LEVEL_STEP * (GoldAmount)max(0, level - 1);
}

GoldAmount world_trapdoor_price(PlayerNumber p, ThingClass cls, ThingModel model)
{
    return world_trapdoor_price_at(cls, model, world_trapdoor_level(p, cls, model));
}

TbBool world_trapdoor_affordable(PlayerNumber p, ThingClass cls, ThingModel model)
{
    const struct Dungeon *dungeon = get_players_num_dungeon(p);
    if (dungeon_invalid(dungeon))
        return false;
    return dungeon->total_money_owned >= world_trapdoor_price(p, cls, model);
}

int world_trapdoor_pay(PlayerNumber p, ThingClass cls, ThingModel model)
{
    const int level = world_trapdoor_level(p, cls, model);
    const GoldAmount price = world_trapdoor_price_at(cls, model, level);
    if (!world_trapdoor_affordable(p, cls, model))
        return 0;
    if ((price > 0) && (take_money_from_dungeon(p, price, 1) < 0))
        return 0;
    SYNCDBG(6, "Player %d paid %ld for %s %d at level %d", (int)p, (long)price, (cls == TCls_Trap) ? "trap" : "door",
        (int)model, level);
    return max(1, level);
}

TbBool world_trapdoor_ai_can_buy(PlayerNumber p, ThingClass cls, ThingModel model)
{
    const struct Dungeon *dungeon = get_players_num_dungeon(p);
    if (dungeon_invalid(dungeon))
        return false;
    const unsigned char flags = (cls == TCls_Trap) ? dungeon->mnfct_info.trap_build_flags[model] :
        (cls == TCls_Door) ? dungeon->mnfct_info.door_build_flags[model] : 0;
    if ((flags & MnfBldF_Manufacturable) == 0)
        return false;
    /* what's left after it must still pay the wages twice over */
    return dungeon->total_money_owned >= world_trapdoor_price(p, cls, model) + 2 * max((GoldAmount)1000, (GoldAmount)dungeon->creatures_total_pay);
}

TbBool world_trapdoor_sell_value(const struct Thing *thing, GoldAmount *value)
{
    if (!thing_exists(thing) || !world_uses_endless_rules())
        return false;
    int level = 0;
    TbBool built = true;
    if (thing->class_id == TCls_Trap)
    {
        level = thing->trap.plan & 0x7F;
        built = ((thing->trap.plan & 0x80) != 0);
    } else if (thing->class_id == TCls_Door)
    {
        level = thing->door.plan & 0x7F;
        built = ((thing->door.plan & 0x80) == 0);
    }
    if (level <= 0)
        return false;
    const GoldAmount price = world_trapdoor_price_at(thing->class_id, thing->model, level);
    *value = built ? price / 2 : price;
    return true;
}

/******************************************************************************/
/* door plans */

TbBool world_door_is_plan(const struct Thing *doortng)
{
    return thing_exists(doortng) && (doortng->class_id == TCls_Door) && ((doortng->door.plan & 0x80) != 0);
}

void world_door_make_plan(struct Thing *doortng, int level)
{
    if (!thing_exists(doortng) || (doortng->class_id != TCls_Door))
        return;
    struct DoorConfigStats *doorst = get_door_model_stats(doortng->model);
    doortng->door.plan = (unsigned char)(0x80 | max(1, min(level, 0x7F)));
    doortng->door.is_locked = 0;
    doortng->health = 1;
    /* standing open (the open frame of its slab), so it keeps nobody of its keeper out */
    doortng->active_state = DorSt_Open;
    doortng->door.closing_counter = 768;
    doortng->door.opening_counter = 10;
    const MapSubtlCoord stl_x = doortng->mappos.x.stl.num, stl_y = doortng->mappos.y.stl.num;
    place_animating_slab_type_on_map(doorst->slbkind[doortng->door.orientation & 1], 3, stl_x, stl_y, doortng->owner);
    ceiling_partially_recompute_heights(stl_x - 1, stl_y - 1, stl_x + 2, stl_y + 2);
    if (nav_map_initialised)
        update_navigation_triangulation(stl_x - 1, stl_y - 1, stl_x + 2, stl_y + 2);
}

void world_door_complete(struct Thing *doortng)
{
    if (!world_door_is_plan(doortng))
        return;
    struct DoorConfigStats *doorst = get_door_model_stats(doortng->model);
    doortng->door.plan &= 0x7F;
    doortng->health = world_pentagram_door_max(doortng, world_door_level_health(doortng->owner, doortng->model, doorst->health));
    doortng->active_state = DorSt_Closing; /* (it shuts as a door does, unless somebody of its keeper's is near) */
    doortng->door.opening_counter = 0;
    thing_play_sample(doortng, snd_door_close, NORMAL_PITCH, 0, 3, 0, 2, FULL_LOUDNESS);
    SYNCLOG("World workshop: player %d's %s at (%d,%d) built", (int)doortng->owner, door_code_name(doortng->model),
        (int)doortng->mappos.x.stl.num, (int)doortng->mappos.y.stl.num);
}

const struct Column *world_plan_door_column(MapSubtlCoord stl_x, MapSubtlCoord stl_y)
{
    if (!world_mode_active())
        return NULL;
    /* (by the slab: an open door's map blocks don't carry the door flag, update_map_collide) */
    const struct SlabMap *slb = get_slabmap_for_subtile(stl_x, stl_y);
    if (slabmap_block_invalid(slb) || !slab_kind_is_door(slb->kind))
        return NULL;
    const struct Thing *doortng = get_door_for_position(stl_x, stl_y);
    if (!world_door_is_plan(doortng))
        return NULL;
    const struct DoorConfigStats *doorst = get_door_model_stats(doortng->model);
    const long set = (long)SLABSETS_PER_SLAB * doorst->slbkind[doortng->door.orientation & 1]; /* (frame 0: closed) */
    if ((set < 0) || (set >= SLABSET_COUNT))
        return NULL;
    return get_column(-game.slabset[set].col_idx[(stl_y % STL_PER_SLB) * STL_PER_SLB + stl_x % STL_PER_SLB]);
}

struct Column *world_plan_door_shown_column(MapSubtlCoord stl_x, MapSubtlCoord stl_y, struct Column *real)
{
    /* The archive entrance is as solid as its rock surround. Its facing
     * retracts up into the ceiling one course at a time as the ward dies. */
    if (world_mode_active())
    {
        const struct SlabMap *slb = get_slabmap_for_subtile(stl_x,stl_y);
        if (!slabmap_block_invalid(slb) && slb->kind == SlbT_ROCK &&
            slb->health >= ARCHIVE_WALL_HEALTH && slb->health <= ARCHIVE_WALL_HEALTH+4)
        {
            const int i=(stl_y%STL_PER_SLB)*STL_PER_SLB + stl_x%STL_PER_SLB;
            const struct Column *wall=get_column(-game.slabset[SLABSETS_PER_SLAB*SlbT_WALLDRAPE].col_idx[i]);
            const struct Column *floor=get_column(-game.slabset[SLABSETS_PER_SLAB*SlbT_CLAIMED].col_idx[i]);
            const int rise=slb->health-ARCHIVE_WALL_HEALTH;
            if (!column_invalid(wall) && !column_invalid(floor))
            {
                static struct Column lifted;
                lifted=*wall;
                for (int z=COLUMN_STACK_HEIGHT-1; z>=0; --z)
                    lifted.cubes[z]=z>rise ? wall->cubes[z-rise] : floor->cubes[z];
                make_solidmask(&lifted);
                return &lifted;
            }
        }
    }
    const struct Column *plan = world_plan_door_column(stl_x, stl_y);
    if (plan == NULL)
        return real;
    static struct Column shown; /* (one column at a time: used until the next one is drawn) */
    shown = *real;
    for (int i = 1; i < COLUMN_STACK_HEIGHT; i++)
        if ((plan->solidmask & (1 << i)) != 0)
        {
            shown.cubes[i] = 0;
            shown.solidmask &= ~(1 << i);
        }
    return &shown;
}

/******************************************************************************/
/* the boxes to build */

static int wws_crate_model(const struct Thing *t, ThingClass *cls)
{
    if (thing_is_trap_crate(t))
        *cls = TCls_Trap;
    else if (thing_is_door_crate(t))
        *cls = TCls_Door;
    else
        return -1;
    return crate_thing_to_workshop_item_model(t);
}

/** The box the keeper's Workshop should build now: the kind whose oldest waiting trap or door plan has no box yet. */
static TbBool wws_pick(PlayerNumber p, ThingClass *out_cls, ThingModel *out_model)
{
    int need[2][TRAPDOOR_TYPES_MAX];
    GameTurn oldest[2][TRAPDOOR_TYPES_MAX];
    memset(need, 0, sizeof(need));
    memset(oldest, 0xFF, sizeof(oldest));
    const int ntraps = min((int)game.conf.trapdoor_conf.trap_types_count, TRAPDOOR_TYPES_MAX);
    const int ndoors = min((int)game.conf.trapdoor_conf.door_types_count, TRAPDOOR_TYPES_MAX);
    const struct StructureList *slist = get_list_for_thing_class(TCls_Trap);
    for (long i = slist->index, guard = 0; (i > 0) && (guard < THINGS_COUNT); guard++)
    {
        const struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        i = t->next_of_class;
        if ((t->owner != p) || (t->trap.num_shots != 0) || (t->model <= 0) || (t->model >= ntraps))
            continue;
        if (get_trap_model_stats(t->model)->manufct_required <= 0)
            continue;
        need[0][t->model]++;
        if (t->creation_turn < oldest[0][t->model])
            oldest[0][t->model] = t->creation_turn;
    }
    slist = get_list_for_thing_class(TCls_Door);
    for (long i = slist->index, guard = 0; (i > 0) && (guard < THINGS_COUNT); guard++)
    {
        const struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        i = t->next_of_class;
        if ((t->owner != p) || ((t->door.plan & 0x80) == 0) || (t->model <= 0) || (t->model >= ndoors))
            continue;
        need[1][t->model]++;
        if (t->creation_turn < oldest[1][t->model])
            oldest[1][t->model] = t->creation_turn;
    }
    /* the boxes the keeper has already (in its rooms, carried, on its ground) */
    slist = get_list_for_thing_class(TCls_Object);
    for (long i = slist->index, guard = 0; (i > 0) && (guard < THINGS_COUNT); guard++)
    {
        const struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        i = t->next_of_class;
        if (t->owner != p)
            continue;
        ThingClass c = TCls_Empty;
        const int m = wws_crate_model(t, &c);
        if (m <= 0)
            continue;
        const int k = (c == TCls_Trap) ? 0 : 1;
        if ((m < ((k == 0) ? ntraps : ndoors)) && (need[k][m] > 0))
            need[k][m]--;
    }
    /* and the boxes its Imps carry (a dragged box is nobody's while carried) */
    const struct Dungeon *dungeon = get_players_num_dungeon(p);
    for (long i = dungeon->digger_list_start, guard = 0; (i > 0) && (guard < CREATURES_COUNT); guard++)
    {
        const struct Thing *imp = thing_get(i);
        const struct CreatureControl *cctrl = creature_control_get_from_thing(imp);
        if (thing_is_invalid(imp) || creature_control_invalid(cctrl))
            break;
        i = cctrl->players_next_creature_idx;
        if (cctrl->dragtng_idx <= 0)
            continue;
        ThingClass c = TCls_Empty;
        const int m = wws_crate_model(thing_get(cctrl->dragtng_idx), &c);
        if (m <= 0)
            continue;
        const int k = (c == TCls_Trap) ? 0 : 1;
        if ((m < ((k == 0) ? ntraps : ndoors)) && (need[k][m] > 0))
            need[k][m]--;
    }
    int best_k = -1, best_m = 0;
    GameTurn best_t = 0;
    for (int k = 0; k < 2; k++)
        for (int m = 1; m < ((k == 0) ? ntraps : ndoors); m++)
            if ((need[k][m] > 0) && ((best_k < 0) || (oldest[k][m] < best_t)))
            {
                best_k = k;
                best_m = m;
                best_t = oldest[k][m];
            }
    if (best_k < 0)
        return false;
    *out_cls = (best_k == 0) ? TCls_Trap : TCls_Door;
    *out_model = (ThingModel)best_m;
    return true;
}

long world_workshop_points_required(PlayerNumber p, ThingClass cls, ThingModel model)
{
    const long base = manufacture_points_required(cls, model);
    const int level = world_trapdoor_level(p, cls, model);
    return base * (100 + WTD_TIME_STEP * max(0, level - 1)) / 100;
}

TbBool world_workshop_has_work(PlayerNumber p)
{
    if ((p < 0) || (p >= PLAYERS_COUNT) || (p >= PLAYERS_MAX))
        return false;
    return wws_has_need[p] || (world_workshop_focus(p) >= 0);
}

/** The Workshop's and Library's workers took room space in older saves (room_jobs.c): what they hold is the items. */
static void wws_room_space(PlayerNumber p)
{
    struct Dungeon *dungeon = get_players_num_dungeon(p);
    for (RoomKind rk = 1; rk < game.conf.slab_conf.room_types_count; rk++)
    {
        if (!room_role_matches(rk, RoRoF_CratesManufctr | RoRoF_Research))
            continue;
        for (long i = dungeon->room_list_start[rk], guard = 0; (i > 0) && (guard < ROOMS_COUNT); guard++)
        {
            struct Room *room = room_get(i);
            if (room_is_invalid(room))
                break;
            i = room->next_of_owner;
            if (room->used_capacity != room->capacity_used_for_storage)
                room->used_capacity = room->capacity_used_for_storage;
        }
    }
}

/******************************************************************************/
/* test hook KFX_WORLD_TRAPDOORTEST="T[,fast][,full|,lib]" (local, single player): at T a corridor out of the heart's room with walls
   along it, a 3x3 Workshop beside the room, two level-5 Trolls and two Imps, every trap and door unlocked (none given)
   and 100,000 gold; at T+10 a Lightning Trap and a Wooden Door are placed the player's way (the gold logged before and
   after); every 200 turns the state logged; "fast": at T+60 the door finished and the trap armed at once (for
   screenshots); "full": a 3x3 Library and two Warlocks too, and at T+5 the Workshop filled with Boulder Trap boxes and
   the Library with books (the workers must stay); "lib": the Library and Warlocks, left empty. */
static long wws_test_at = -2;
static int wws_test_fast, wws_test_full, wws_test_lib_only;
static RoomIndex wws_test_lib;
static MapSlabCoord wws_tx, wws_ty, wws_dx, wws_dy;
static GameTurn wws_trap_done, wws_door_done;

static void wws_test_slab(PlayerNumber p, MapSlabCoord x, MapSlabCoord y, SlabKind kind)
{
    const struct SlabMap *slb = get_slabmap_block(x, y);
    if (slabmap_block_invalid(slb) || (slb->room_index > 0))
        return;
    place_slab_type_on_map(kind, slab_subtile_center(x), slab_subtile_center(y), p, 0);
    set_slab_explored(p, x, y);
}

static struct Thing *wws_test_thing_at(ThingClass cls, MapSlabCoord x, MapSlabCoord y)
{
    const struct StructureList *slist = get_list_for_thing_class(cls);
    for (long i = slist->index, guard = 0; (i > 0) && (guard < THINGS_COUNT); guard++)
    {
        struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        i = t->next_of_class;
        if ((subtile_slab(t->mappos.x.stl.num) == x) && (subtile_slab(t->mappos.y.stl.num) == y))
            return t;
    }
    return INVALID_THING;
}

static void wws_test_state(PlayerNumber p, const char *why)
{
    struct Dungeon *dungeon = get_players_num_dungeon(p);
    struct Thing *trap = wws_test_thing_at(TCls_Trap, wws_tx, wws_ty);
    struct Thing *door = wws_test_thing_at(TCls_Door, wws_dx, wws_dy);
    int crates = 0, workers = 0, used = 0, total = 0;
    const struct StructureList *slist = get_list_for_thing_class(TCls_Object);
    for (long i = slist->index, guard = 0; (i > 0) && (guard < THINGS_COUNT); guard++)
    {
        const struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        i = t->next_of_class;
        ThingClass c;
        if ((t->owner == p) && (wws_crate_model(t, &c) > 0))
            crates++;
    }
    for (RoomKind rk = 1; rk < game.conf.slab_conf.room_types_count; rk++)
    {
        if (!room_role_matches(rk, RoRoF_CratesManufctr))
            continue;
        for (long i = dungeon->room_list_start[rk], guard = 0; (i > 0) && (guard < ROOMS_COUNT); guard++)
        {
            struct Room *room = room_get(i);
            if (room_is_invalid(room))
                break;
            i = room->next_of_owner;
            used += room->used_capacity;
            total += room->total_capacity;
            for (long c = room->creatures_list, g2 = 0; (c > 0) && (g2 < THINGS_COUNT); g2++)
            {
                struct Thing *ct = thing_get(c);
                if (thing_is_invalid(ct))
                    break;
                workers++;
                c = creature_control_get_from_thing(ct)->next_in_room;
            }
        }
    }
    int lworkers = 0, lused = 0, ltotal = 0;
    struct Room *lroom = (wws_test_lib > 0) ? room_get(wws_test_lib) : INVALID_ROOM;
    if (!room_is_invalid(lroom) && room_exists(lroom))
    {
        lused = lroom->used_capacity;
        ltotal = lroom->total_capacity;
        for (long c = lroom->creatures_list, g2 = 0; (c > 0) && (g2 < THINGS_COUNT); g2++)
        {
            struct Thing *ct = thing_get(c);
            if (thing_is_invalid(ct))
                break;
            lworkers++;
            c = creature_control_get_from_thing(ct)->next_in_room;
        }
    }
    SYNCLOG("World: trap/door test %s: Library workers %d, space %d/%d; Lightning level %d, the Workshop levels entry %d", why,
        lworkers, lused, ltotal, world_trapdoor_level(p, TCls_Trap, (ThingModel)get_id(trap_desc, "LIGHTNING")),
        world_workshop_focus(p));
    const long req = (dungeon->manufacture_class != TCls_Empty) ?
        world_workshop_points_required(p, dungeon->manufacture_class, dungeon->manufacture_kind) : 0;
    GoldAmount tsell = -1, dsell = -1;
    if (!thing_is_invalid(trap))
        world_trapdoor_sell_value(trap, &tsell);
    if (!thing_is_invalid(door))
        world_trapdoor_sell_value(door, &dsell);
    SYNCLOG("World: trap/door test %s: gold %ld; making class %d kind %d, %ld/%ld points; boxes %d; Workshop workers %d, "
        "space %d/%d; trap %s shots %d plan 0x%02x sell %ld; door %s plan 0x%02x health %ld state %d sell %ld", why,
        (long)dungeon->total_money_owned, (int)dungeon->manufacture_class, (int)dungeon->manufacture_kind,
        (long)(dungeon->manufacture_progress >> 8), req, crates, workers, used, total,
        thing_is_invalid(trap) ? "none" : "here", thing_is_invalid(trap) ? -1 : (int)trap->trap.num_shots,
        thing_is_invalid(trap) ? 0 : trap->trap.plan, (long)tsell,
        thing_is_invalid(door) ? "none" : "here", thing_is_invalid(door) ? 0 : door->door.plan,
        thing_is_invalid(door) ? -1L : (long)door->health, thing_is_invalid(door) ? -1 : (int)door->active_state, (long)dsell);
}

static void wws_test_turn(PlayerNumber p)
{
    if (wws_test_at == -2)
    {
        const char *v = getenv("KFX_WORLD_TRAPDOORTEST");
        wws_test_at = (v != NULL) ? atol(v) : -1;
        wws_test_fast = (v != NULL) && (strstr(v, "fast") != NULL);
        wws_test_full = (v != NULL) && (strstr(v, "full") != NULL);
        wws_test_lib_only = (v != NULL) && (strstr(v, "lib") != NULL);
        if (wws_test_at >= 0)
            SYNCLOG("World: test switch KFX_WORLD_TRAPDOORTEST=%s", v);
    }
    if ((wws_test_at < 0) || (p != my_player_number) || !world_mode_active())
        return;
    const long t = (long)game.play_gameturn;
    if (t == wws_test_at)
    {
        const struct Thing *heart = get_player_soul_container(p);
        if (!thing_exists(heart))
        {
            SYNCLOG("World: trap/door test: no heart");
            wws_test_at = -1;
            return;
        }
        const MapSlabCoord hx = subtile_slab(heart->mappos.x.stl.num), hy = subtile_slab(heart->mappos.y.stl.num);
        const int hroom = get_slabmap_block(hx, hy)->room_index;
        int n = 1;
        while ((n < 6) && (get_slabmap_block(hx, hy - n)->room_index == hroom))
            n++;
        for (int d = n; d < n + 6; d++)
        {
            wws_test_slab(p, hx, hy - d, SlbT_CLAIMED);
            wws_test_slab(p, hx - 1, hy - d, SlbT_WALLDRAPE);
            wws_test_slab(p, hx + 1, hy - d, SlbT_WALLDRAPE);
        }
        wws_test_slab(p, hx, hy - n - 6, SlbT_WALLDRAPE);
        wws_tx = hx;
        wws_ty = hy - n - 1;
        wws_dx = hx;
        wws_dy = hy - n - 3;
        int e = 1;
        while ((e < 6) && (get_slabmap_block(hx + e, hy)->room_index == hroom))
            e++;
        int placed = 0;
        for (int dy = -1; dy <= 1; dy++)
            for (int dx = 0; dx < 3; dx++)
            {
                const struct SlabMap *slb = get_slabmap_block(hx + e + dx, hy + dy);
                if (slabmap_block_invalid(slb) || (slb->room_index > 0))
                    continue;
                struct Room *r = place_room(p, (RoomKind)get_id(room_desc, "WORKSHOP"), slab_subtile_center(hx + e + dx),
                    slab_subtile_center(hy + dy));
                if (!room_is_invalid(r))
                    placed++;
                set_slab_explored(p, hx + e + dx, hy + dy);
            }
        if (wws_test_full || wws_test_lib_only)
        {
            int w = 1;
            while ((w < 6) && (get_slabmap_block(hx - w, hy)->room_index == hroom))
                w++;
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = 0; dx < 3; dx++)
                {
                    const struct SlabMap *slb = get_slabmap_block(hx - w - dx, hy + dy);
                    if (slabmap_block_invalid(slb) || (slb->room_index > 0))
                        continue;
                    struct Room *r = place_room(p, (RoomKind)get_id(room_desc, "RESEARCH"), slab_subtile_center(hx - w - dx),
                        slab_subtile_center(hy + dy));
                    if (!room_is_invalid(r))
                        wws_test_lib = r->index;
                    set_slab_explored(p, hx - w - dx, hy + dy);
                }
            for (int i = 0; i < 2; i++)
            {
                struct Coord3d pos = heart->mappos;
                pos.x.val -= (MapCoord)(i + 1) * COORD_PER_STL;
                pos.z.val = 0;
                struct Thing *crtng = create_creature(&pos, (ThingModel)get_id(creature_desc, "WIZARD"), p);
                if (!thing_is_invalid(crtng))
                    set_creature_level(crtng, 4);
            }
        }
        struct Dungeon *tdungeon = get_players_num_dungeon(p); /* (unlocked quietly: no messages over the screenshots) */
        for (ThingModel m = 1; (m < game.conf.trapdoor_conf.trap_types_count) && (m < TRAPDOOR_TYPES_MAX); m++)
            tdungeon->mnfct_info.trap_build_flags[m] |= MnfBldF_Manufacturable;
        for (ThingModel m = 1; (m < game.conf.trapdoor_conf.door_types_count) && (m < TRAPDOOR_TYPES_MAX); m++)
            tdungeon->mnfct_info.door_build_flags[m] |= MnfBldF_Manufacturable;
        player_add_offmap_gold(p, 100000);
        static const char *const names[4] = {"TROLL", "TROLL", "IMP", "IMP"};
        for (int i = 0; i < 4; i++)
        {
            struct Coord3d pos = heart->mappos;
            pos.x.val += (MapCoord)((i % 2) ? 2 : -2) * COORD_PER_STL;
            pos.y.val += (MapCoord)((i < 2) ? 2 : -2) * COORD_PER_STL;
            pos.z.val = 0;
            struct Thing *crtng = create_creature(&pos, (ThingModel)get_id(creature_desc, names[i]), p);
            if (!thing_is_invalid(crtng) && (i < 2))
                set_creature_level(crtng, 4);
        }
        game.map_changed_for_navigation = 1;
        SYNCLOG("World: trap/door test: heart room edge %d north, %d east; corridor at engine slab (%d,%d), trap slab (%d,%d), "
            "door slab (%d,%d); Workshop slabs placed %d", n, e, (int)hx, (int)(hy - n), (int)wws_tx, (int)wws_ty,
            (int)wws_dx, (int)wws_dy, placed);
    } else if (wws_test_full && (t == wws_test_at + 5))
    {
        int boxes = 0, books = 0;
        const ThingModel boulder = (ThingModel)get_id(trap_desc, "BOULDER");
        while ((boxes < 40) && create_workshop_object_in_workshop_room(p, TCls_Trap, boulder))
        {
            add_workshop_item_to_amounts(p, TCls_Trap, boulder);
            boxes++;
        }
        struct Room *lroom = (wws_test_lib > 0) ? room_get(wws_test_lib) : INVALID_ROOM;
        if (!room_is_invalid(lroom))
            for (PowerKind pw = 1; (pw < game.conf.magic_conf.power_types_count) && (lroom->used_capacity < lroom->total_capacity); pw++)
            {
                const ThingModel art = get_power_model_stats(pw)->artifact_model;
                if (art <= 0)
                    continue;
                struct Coord3d pos;
                struct Thing *book = create_spell_in_library(lroom, art, lroom->central_stl_x, lroom->central_stl_y);
                if (thing_is_invalid(book))
                    continue;
                if (find_random_valid_position_for_thing_in_room_avoiding_object(book, lroom, &pos))
                    move_thing_in_map(book, &pos);
                books++;
            }
        SYNCLOG("World: trap/door test: the rooms filled: %d Boulder Trap boxes in the Workshop, %d books in the Library",
            boxes, books);
    } else if (t == wws_test_at + 8)
    {
        /* the view between the trap and the door, near (for the screenshots) */
        struct UserState *ustate = get_user_state(get_my_user());
        if (!user_state_invalid(ustate))
        {
            struct DungeonCamera pose = ustate->dungeon_camera;
            pose.x = subtile_coord_center(slab_subtile_center(wws_tx));
            pose.y = subtile_coord_center(slab_subtile_center(wws_dy));
            pose.zoom[false] = 8000;
            ustate->dungeon_camera = pose;
            user_camera_jump(get_my_user(), CJmp_Pose); /* (local_screen_turns; the layer split, stage 3) */
        }
    } else if (t == wws_test_at + 10)
    {
        struct Dungeon *dungeon = get_players_num_dungeon(p);
        const ThingModel lightning = (ThingModel)get_id(trap_desc, "LIGHTNING");
        const ThingModel wood = (ThingModel)get_id(door_desc, "WOOD");
        GoldAmount g0 = dungeon->total_money_owned;
        const TbBool tok = player_place_trap_at(slab_subtile_center(wws_tx), slab_subtile_center(wws_ty), p, lightning);
        GoldAmount g1 = dungeon->total_money_owned;
        const TbBool dok = player_place_door_at(slab_subtile_center(wws_dx), slab_subtile_center(wws_dy), p, wood);
        GoldAmount g2 = dungeon->total_money_owned;
        SYNCLOG("World: trap/door test: Lightning Trap %s (price shown %ld, gold %ld -> %ld), Wooden Door %s (price shown %ld, "
            "gold -> %ld); placeable without stock: trap %d door %d", tok ? "placed" : "REFUSED",
            (long)world_trapdoor_price(p, TCls_Trap, lightning), (long)g0, (long)g1, dok ? "placed" : "REFUSED",
            (long)world_trapdoor_price(p, TCls_Door, wood), (long)g2, (int)is_trap_placeable(p, lightning),
            (int)is_door_placeable(p, wood));
        wws_test_state(p, "placed");
        {
            /* the trap and door buttons' tooltips, as the panel shows them */
            struct GuiButton fake;
            char tip[640];
            memset(&fake, 0, sizeof(fake));
            fake.draw_call = gui_area_trap_button;
            fake.content.lval = get_manufacture_data_index_for_thing(TCls_Trap, lightning);
            if (world_workshop_tooltip(&fake, "Lightning Trap: ...", tip, sizeof(tip)))
                SYNCLOG("World: trap/door test: tooltip \"%s\"", tip);
            fake.content.lval = get_manufacture_data_index_for_thing(TCls_Door, wood);
            if (world_workshop_tooltip(&fake, "Wooden Door: ...", tip, sizeof(tip)))
                SYNCLOG("World: trap/door test: tooltip \"%s\"", tip);
        }
    } else if (wws_test_fast && (t == wws_test_at + 60))
    {
        struct Thing *door = wws_test_thing_at(TCls_Door, wws_dx, wws_dy);
        if (!thing_is_invalid(door) && world_door_is_plan(door))
            world_door_complete(door);
        struct Thing *trap = wws_test_thing_at(TCls_Trap, wws_tx, wws_ty);
        if (!thing_is_invalid(trap) && (trap->trap.num_shots == 0))
            rearm_trap(trap);
        wws_test_state(p, "finished at once");
    } else if ((t > wws_test_at + 10) && (((t - wws_test_at) % 200) == 0))
        wws_test_state(p, "now");
    if (t > wws_test_at + 10)
    {
        struct Thing *trap = wws_test_thing_at(TCls_Trap, wws_tx, wws_ty);
        if ((wws_trap_done == 0) && !thing_is_invalid(trap) && (trap->trap.num_shots != 0))
        {
            wws_trap_done = t;
            SYNCLOG("World: trap/door test: the trap was armed at turn %ld (%ld after placing)", t, t - wws_test_at - 10);
        }
        struct Thing *door = wws_test_thing_at(TCls_Door, wws_dx, wws_dy);
        if ((wws_door_done == 0) && !thing_is_invalid(door) && !world_door_is_plan(door))
        {
            wws_door_done = t;
            SYNCLOG("World: trap/door test: the door stands at turn %ld (%ld after placing)", t, t - wws_test_at - 10);
        }
    }
}

TbBool world_workshop_manufacture(PlayerNumber p)
{
    wws_test_turn(p);
    if (world_workshop_room_rules(p) && (((game.play_gameturn + p) % 256) == 0))
        wws_room_space(p);
    if (!world_workshop_rules(p))
        return false;
    struct Dungeon *dungeon = get_players_num_dungeon(p);
    if (!player_has_room_of_role(p, RoRoF_CratesManufctr))
    {
        wws_has_need[p] = false;
        return true;
    }
    if ((dungeon->manufacture_class == TCls_Empty) || (((game.play_gameturn + p) % WWS_PICK_TURNS) == 0))
    {
        ThingClass cls = TCls_Empty;
        ThingModel model = 0;
        wws_has_need[p] = wws_pick(p, &cls, &model);
        dungeon->manufacture_class = wws_has_need[p] ? cls : TCls_Empty;
        dungeon->manufacture_kind = wws_has_need[p] ? model : 0;
        if (!wws_has_need[p])
            dungeon->manufacture_progress = 0; /* (nothing to build: no work banked for the next one) */
    }
    if (dungeon->manufacture_class == TCls_Empty)
        return true;
    const long k = world_workshop_points_required(p, dungeon->manufacture_class, dungeon->manufacture_kind);
    if (dungeon->manufacture_progress < (k << 8))
        return true;
    struct Room *room = find_room_of_role_with_spare_room_item_capacity(p, RoRoF_CratesStorage);
    if (room_is_invalid(room))
    {
        dungeon->manufacture_progress = (k << 8); /* (it waits, one box's work kept and no more, until a box is taken out) */
        return true;
    }
    if (!create_workshop_object_in_workshop_room(p, dungeon->manufacture_class, dungeon->manufacture_kind))
        return true;
    add_workshop_item_to_amounts(p, dungeon->manufacture_class, dungeon->manufacture_kind);
    if (dungeon->manufacture_class == TCls_Trap)
    {
        dungeon->lvstats.manufactured_traps++;
        output_player_message(p, SMsg_ManufacturedTrap, 0);
    } else
    {
        dungeon->lvstats.manufactured_doors++;
        output_player_message(p, SMsg_ManufacturedDoor, 0);
    }
    dungeon->manufacture_progress -= (k << 8);
    dungeon->turn_last_manufacture = get_gameturn();
    dungeon->lvstats.manufactured_items++;
    dungeon->manufacture_class = TCls_Empty; /* (the next one is picked next turn, the new box counted) */
    return true;
}

/******************************************************************************/
/* the Imps */

struct Thing *world_workshop_plan_door_for_crate(const struct Thing *digger, ThingModel door_model)
{
    const struct StructureList *slist = get_list_for_thing_class(TCls_Door);
    for (long i = slist->index, guard = 0; (i > 0) && (guard < THINGS_COUNT); guard++)
    {
        struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        i = t->next_of_class;
        if ((t->owner == digger->owner) && (t->model == door_model) && ((t->door.plan & 0x80) != 0) && !imp_will_soon_be_arming_trap(t))
            return t;
    }
    return INVALID_THING;
}

int world_workshop_add_door_tasks(struct Dungeon *dungeon, int max_tasks)
{
    if (!world_mode_active()) /* (not the rules: plans placed before the option was turned off still get their boxes) */
        return 0;
    int added = 0;
    const struct StructureList *slist = get_list_for_thing_class(TCls_Door);
    for (long i = slist->index, guard = 0; (i > 0) && (guard < THINGS_COUNT) && (added < max_tasks); guard++)
    {
        const struct Thing *door = thing_get(i);
        if (thing_is_invalid(door))
            break;
        i = door->next_of_class;
        if ((door->owner != dungeon->owner) || ((door->door.plan & 0x80) == 0))
            continue;
        if (dungeon->digger_stack_length >= DIGGER_TASK_MAX_COUNT)
            break;
        /* a box of its kind on the keeper's ground */
        const ThingModel crate_model = door_crate_object_model(door->model);
        const struct StructureList *olist = get_list_for_thing_class(TCls_Object);
        for (long j = olist->index, g2 = 0; (j > 0) && (g2 < THINGS_COUNT); g2++)
        {
            const struct Thing *crate = thing_get(j);
            if (thing_is_invalid(crate))
                break;
            j = crate->next_of_class;
            if (crate->model != crate_model)
                continue;
            if (slabmap_owner(get_slabmap_thing_is_on(crate)) != dungeon->owner)
                continue;
            const SubtlCodedCoords stl_num = get_subtile_number(crate->mappos.x.stl.num, crate->mappos.y.stl.num);
            if (find_in_dungeon_imp_stack_using_pos(stl_num, DigTsk_PicksUpCrateToArm, dungeon) == -1)
            {
                add_to_dungeon_imp_stack_using_pos(stl_num, DigTsk_PicksUpCrateToArm, dungeon);
                added++;
                break;
            }
        }
    }
    return added;
}

/******************************************************************************/
/* the panel */

static void wws_gold_text(GoldAmount v, char *out, size_t n)
{
    char raw[24];
    snprintf(raw, sizeof(raw), "%ld", (long)v);
    const size_t len = strlen(raw);
    size_t o = 0;
    for (size_t i = 0; (i < len) && (o + 2 < n); i++)
    {
        out[o++] = raw[i];
        const size_t left = len - 1 - i;
        if ((left > 0) && ((left % 3) == 0) && (raw[i] != '-'))
            out[o++] = ',';
    }
    out[o] = '\0';
}

TbBool world_workshop_tooltip(const struct GuiButton *gbtn, const char *text, char *out, size_t out_len)
{
    if ((gbtn == NULL) || !world_workshop_rules(my_player_number))
        return false;
    if ((gbtn->draw_call != gui_area_trap_button) && (gbtn->draw_call != gui_area_big_trap_button))
        return false;
    const struct ManufactureData *manufctr = get_manufacture_data(gbtn->content.lval);
    if ((manufctr == NULL) || ((manufctr->tngclass != TCls_Trap) && (manufctr->tngclass != TCls_Door)))
        return false;
    const int level = world_trapdoor_level(my_player_number, manufctr->tngclass, manufctr->tngmodel);
    char now[24], base[24];
    wws_gold_text(world_trapdoor_price_at(manufctr->tngclass, manufctr->tngmodel, level), now, sizeof(now));
    wws_gold_text(world_trapdoor_price_at(manufctr->tngclass, manufctr->tngmodel, 1), base, sizeof(base));
    snprintf(out, out_len, world_text("%s Price: %s Gold (%s at level 1, +%d Gold for each Workshop level). The Workshop builds its box once it is placed."),
        (text != NULL) ? text : "", now, base, WTD_LEVEL_STEP);
    return true;
}

#ifdef __cplusplus
}
#endif
