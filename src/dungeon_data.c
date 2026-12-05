/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file dungeon_data.c
 *     Dungeon data structures definitions.
 * @par Purpose:
 *     Defines functions for dungeon-related structures support.
 * @par Comment:
 *     None.
 * @author   Tomasz Lis
 * @date     10 Nov 2009 - 20 Jan 2010
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "dungeon_data.h"

#include <inttypes.h>
#include "globals.h"
#include "bflib_basics.h"
#include "config_terrain.h"
#include "game_legacy.h"
#include "player_instances.h"
#include "gui_soundmsgs.h"
#include "bflib_joyst.h"
#include "world_pages.h"
#include "world_progress.h"
#include "post_inc.h"

/******************************************************************************/
struct Dungeon bad_dungeon;
/******************************************************************************/
struct Dungeon *get_players_num_dungeon_f(PlayerNumber plyr_idx,const char *func_name)
{
    struct PlayerInfo* player = get_player(plyr_idx);
    PlayerNumber plyr_num = player->id_number;
    if (player_invalid(player) || (plyr_num < 0) || (plyr_num >= DUNGEONS_COUNT))
    {
        ERRORMSG("%s: Tried to get players %d non-existing dungeon %d!",func_name,(int)plyr_idx,(int)plyr_num);
        return INVALID_DUNGEON;
    }
    if (plyr_num != player->id_number)
    {
        WARNDBG(7,"%s: Player number(%d) differ from index(%d)!",func_name,(int)plyr_num,(int)plyr_idx);
    }
    return &(game.dungeon[(int)plyr_num]);
}

struct Dungeon *get_players_dungeon_f(const struct PlayerInfo *player,const char *func_name)
{
    PlayerNumber plyr_num = player->id_number;
    if (player_invalid(player) || (plyr_num < 0) || (plyr_num >= DUNGEONS_COUNT))
    {
        ERRORLOG("%s: Tried to get non-existing dungeon %ld!",func_name,(long)plyr_num);
        return INVALID_DUNGEON;
    }
    return &(game.dungeon[(int)plyr_num]);
}

struct Dungeon *get_dungeon_f(PlayerNumber plyr_num,const char *func_name)
{
    if ((plyr_num < 0) || (plyr_num >= DUNGEONS_COUNT))
    {
        ERRORLOG("%s: Tried to get non-existing dungeon %d!", func_name, plyr_num);
        return INVALID_DUNGEON;
    }
    return &(game.dungeon[(int)plyr_num]);
}

TbBool dungeon_invalid(const struct Dungeon *dungeon)
{
    if (dungeon == INVALID_DUNGEON)
        return true;
    return (dungeon < &game.dungeon[0]);
}

void clear_dungeons(void)
{
  SYNCDBG(6,"Starting");
  for (int i = 0; i < DUNGEONS_MAX; i++)
  {
      memset(&game.dungeon[i], 0, sizeof(struct Dungeon));
      game.dungeon[i].owner = PLAYERS_COUNT;
  }
  memset(&bad_dungeon, 0, sizeof(struct Dungeon));
  bad_dungeon.owner = PLAYERS_COUNT;
}

void decrease_dungeon_area(PlayerNumber plyr_idx, int32_t value)
{
    if (plyr_idx == game.neutral_player_num)
        return;
    struct Dungeon* dungeon = get_dungeon(plyr_idx);
    if (dungeon->total_area < value)
      dungeon->total_area = 0;
    else
      dungeon->total_area -= value;
}

void increase_room_area(PlayerNumber plyr_idx, int32_t value)
{
    if (plyr_idx == game.neutral_player_num)
        return;
    struct Dungeon* dungeon = get_dungeon(plyr_idx);
    dungeon->room_manage_area += value;
    dungeon->total_area += value;
}

void decrease_room_area(PlayerNumber plyr_idx, int32_t value)
{
    if (plyr_idx == game.neutral_player_num)
        return;
    struct Dungeon* dungeon = get_dungeon(plyr_idx);

    if (dungeon->room_manage_area < value)
      dungeon->room_manage_area = 0;
    else
      dungeon->room_manage_area -= value;

    if (dungeon->total_area < value)
      dungeon->total_area = 0;
    else
      dungeon->total_area -= value;
}

void increase_dungeon_area(PlayerNumber plyr_idx, int32_t value)
{
    if (plyr_idx == game.neutral_player_num)
        return;
    struct Dungeon* dungeon = get_dungeon(plyr_idx);
    dungeon->total_area += value;
}

void player_add_offmap_gold(PlayerNumber plyr_idx, GoldAmount value)
{
    // note that we can't get_players_num_dungeon() because players
    // may be uninitialized yet when this is called.
    struct Dungeon* dungeon = get_dungeon(plyr_idx);
    if (dungeon_invalid(dungeon)) {
        WARNLOG("Cannot give gold player %d with no dungeon",(int)plyr_idx);
        return;
    }
    // If we're removing gold instead of adding, make sure we won't remove too much
    if ((value < 0) && (dungeon->offmap_money_owned < -value)) {
        value = -dungeon->offmap_money_owned;
    }
    // Endless worlds: no more than the gold cap (2026-12-05)
    if ((value > 0) && (value > world_gold_room_left(plyr_idx))) {
        value = world_gold_room_left(plyr_idx);
    }
    dungeon->offmap_money_owned += value;
    dungeon->total_money_owned += value;
}

/** Returns if given player owns a room of given role.
 *
 * @param plyr_idx Player index being checked.
 * @param rrole Room role being checked.
 * @return
 */
TbBool player_has_room_of_role(PlayerNumber plyr_idx, RoomRole rrole)
{
    if (plyr_idx == game.neutral_player_num)
        return false;
    struct Dungeon* dungeon = get_dungeon(plyr_idx);
    for (RoomKind rkind = 0; rkind < game.conf.slab_conf.room_types_count; rkind++)
    {
        if (room_role_matches(rkind, rrole))
        {
            if (dungeon->room_list_start[rkind] > 0)
                return true;
        }
    }
    return false;
}

/** counts all discrete rooms with the given role.
 *
 * @param plyr_idx Player index being checked.
 * @param rrole Room role being checked.
 * @return
 */
int32_t count_player_discrete_rooms_with_role(PlayerNumber plyr_idx, RoomRole rrole)
{
    if (plyr_idx == game.neutral_player_num)
        return 0;
    struct Dungeon* dungeon = get_dungeon(plyr_idx);
    int count = 0;
    for (RoomKind rkind = 0; rkind < game.conf.slab_conf.room_types_count; rkind++)
    {
        if (room_role_matches(rkind, rrole))
        {
            count += dungeon->room_discrete_count[rkind];
        }
    }
    return count;
}

struct Thing *get_player_soul_container(PlayerNumber plyr_idx)
{
    struct Dungeon* dungeon = get_players_num_dungeon(plyr_idx);
    if (dungeon->dnheart_idx > 0) {
        return thing_get(dungeon->dnheart_idx);
    }
    return INVALID_THING;
}

TbBool player_has_heart(PlayerNumber plyr_idx)
{
    return thing_exists(get_player_soul_container(plyr_idx));
}

/**
 * Returns whether losing (or never having) a Dungeon Heart defeats the player.
 * Set per player with the HEARTREQUIRED game rule, e.g. SET_GAME_RULE(HeartRequired,0,PLAYER_GOOD);
 * such a player is only defeated by the level script.
 */
TbBool player_needs_heart(PlayerNumber plyr_idx)
{
    if ((plyr_idx < 0) || (plyr_idx >= PLAYERS_COUNT))
        return true;
    return game.conf.rules[plyr_idx].gameplay.heart_required;
}

/**
 * Returns whether the player can act as a keeper: it has a Dungeon Heart, or plays without one.
 */
TbBool player_has_heart_or_needs_none(PlayerNumber plyr_idx)
{
    return player_has_heart(plyr_idx) || !player_needs_heart(plyr_idx);
}

/**
 * For a player who has no Dungeon Heart and plays without one (HEARTREQUIRED off): sets pos to where its
 * dungeon is, for use where the heart's position would be. That is the centre of its first room, else the
 * claimed slab nearest to the middle of its claimed ground, else its essential position (where its heart
 * was, or the map centre).
 * @return true if pos was set; false, leaving pos unchanged, if the player has a heart or needs one.
 */
TbBool get_heartless_home_pos(PlayerNumber plyr_idx, struct Coord3d *pos)
{
    if (player_needs_heart(plyr_idx) || player_has_heart(plyr_idx))
        return false;
    struct Dungeon* dungeon = get_players_num_dungeon(plyr_idx);
    if (dungeon_invalid(dungeon))
        return false;
    for (RoomKind rkind = 1; rkind < game.conf.slab_conf.room_types_count; rkind++)
    {
        struct Room* room = room_get(dungeon->room_list_start[rkind]);
        if (!room_is_invalid(room))
        {
            pos->x.val = subtile_coord_center(room->central_stl_x);
            pos->y.val = subtile_coord_center(room->central_stl_y);
            pos->z.val = get_floor_height_at(pos);
            return true;
        }
    }
    // 64-bit sums: in paged mode slab coordinates are around 2^20
    int64_t sum_x = 0;
    int64_t sum_y = 0;
    long count = 0;
    if (world_paged)
    {
        // Paged mode: the loaded slabs, in the same row-major order as the loops below
        struct WpSlabIter it;
        MapSlabCoord slb_x, slb_y;
        struct SlabMap *slb;
        wp_slab_iter_init(&it);
        while (wp_slab_iter_next(&it, &slb_x, &slb_y, &slb))
        {
            if ((slb->kind == SlbT_CLAIMED) && (slabmap_owner(slb) == plyr_idx))
            {
                sum_x += slb_x;
                sum_y += slb_y;
                count++;
            }
        }
        if (count > 0)
        {
            MapSlabCoord mid_x = sum_x / count;
            MapSlabCoord mid_y = sum_y / count;
            MapSlabCoord best_x = mid_x;
            MapSlabCoord best_y = mid_y;
            long best_dist = INT32_MAX;
            wp_slab_iter_init(&it);
            while (wp_slab_iter_next(&it, &slb_x, &slb_y, &slb))
            {
                if ((slb->kind == SlbT_CLAIMED) && (slabmap_owner(slb) == plyr_idx))
                {
                    long dist = abs(slb_x - mid_x) + abs(slb_y - mid_y);
                    if (dist < best_dist)
                    {
                        best_dist = dist;
                        best_x = slb_x;
                        best_y = slb_y;
                    }
                }
            }
            pos->x.val = subtile_coord_center(slab_subtile_center(best_x));
            pos->y.val = subtile_coord_center(slab_subtile_center(best_y));
            pos->z.val = get_floor_height_at(pos);
            return true;
        }
        *pos = dungeon->essential_pos;
        return true;
    }
    for (MapSlabCoord slb_y = 0; slb_y < game.map_tiles_y; slb_y++)
    {
        for (MapSlabCoord slb_x = 0; slb_x < game.map_tiles_x; slb_x++)
        {
            struct SlabMap* slb = get_slabmap_block(slb_x, slb_y);
            if ((slb->kind == SlbT_CLAIMED) && (slabmap_owner(slb) == plyr_idx))
            {
                sum_x += slb_x;
                sum_y += slb_y;
                count++;
            }
        }
    }
    if (count > 0)
    {
        MapSlabCoord mid_x = sum_x / count;
        MapSlabCoord mid_y = sum_y / count;
        MapSlabCoord best_x = mid_x;
        MapSlabCoord best_y = mid_y;
        long best_dist = INT32_MAX;
        for (MapSlabCoord slb_y = 0; slb_y < game.map_tiles_y; slb_y++)
        {
            for (MapSlabCoord slb_x = 0; slb_x < game.map_tiles_x; slb_x++)
            {
                struct SlabMap* slb = get_slabmap_block(slb_x, slb_y);
                if ((slb->kind == SlbT_CLAIMED) && (slabmap_owner(slb) == plyr_idx))
                {
                    long dist = abs(slb_x - mid_x) + abs(slb_y - mid_y);
                    if (dist < best_dist)
                    {
                        best_dist = dist;
                        best_x = slb_x;
                        best_y = slb_y;
                    }
                }
            }
        }
        pos->x.val = subtile_coord_center(slab_subtile_center(best_x));
        pos->y.val = subtile_coord_center(slab_subtile_center(best_y));
        pos->z.val = get_floor_height_at(pos);
        return true;
    }
    *pos = dungeon->essential_pos;
    return true;
}

void add_heart_health(PlayerNumber plyr_idx,HitPoints healthdelta,TbBool warn_on_damage)
{
    struct Thing* heartng = get_player_soul_container(plyr_idx);
    if (thing_exists(heartng))
    {
        struct ObjectConfigStats* objst = get_object_model_stats(heartng->model);
        long old_health = heartng->health;
        int64_t new_health = heartng->health + healthdelta;
        if (new_health > objst->health)
        {
            SCRIPTDBG(7,"Player %u's calculated heart health (%" PRId64 ") is greater than maximum: %d", heartng->owner, new_health, objst->health);
            new_health = objst->health;
        }
        heartng->health = new_health;
        if (warn_on_damage)
        {
            if (heartng->health < old_health)
            {
                event_create_event_or_update_nearby_existing_event(heartng->mappos.x.val, heartng->mappos.y.val, EvKind_HeartAttacked, heartng->owner, heartng->index);
                if (is_my_player_number(heartng->owner)) {
                    output_message(SMsg_HeartUnderAttack, 400);
                    controller_rumble(50);
                }
            }
        }
    }
}


/** Returns if given dungeon contains a room of given kind.
 *
 * @param dungeon Target dungeon.
 * @param rkind Room kind being checked.
 * @return
 */
TbBool dungeon_has_room(const struct Dungeon *dungeon, RoomKind rkind)
{
    if (dungeon_invalid(dungeon)) {
        return false;
    }
    if ((rkind < 1) || (rkind >= game.conf.slab_conf.room_types_count)) {
        return false;
    }
    return (dungeon->room_list_start[rkind] > 0);
}

/** Returns if given dungeon contains a room of given kind.
 *
 * @param dungeon Target dungeon.
 * @param rrole Room role being checked.
 * @return
 */
TbBool dungeon_has_room_of_role(const struct Dungeon *dungeon, RoomRole rrole)
{
    if (dungeon_invalid(dungeon)) {
        return false;
    }

    for (RoomKind rkind = 0; rkind < game.conf.slab_conf.room_types_count; rkind++)
    {
        if(room_role_matches(rkind,rrole))
        {
            if ((rkind < 1) || (rkind >= game.conf.slab_conf.room_types_count)) {
                return false;
            }
            if (dungeon->room_list_start[rkind] > 0)
            {
                return true;
            }
        }
    }

    return false;

}

TbBool player_creature_tends_to(PlayerNumber plyr_idx, unsigned short tend_type)
{
    if (plyr_idx == game.neutral_player_num)
        return false;
    const struct Dungeon* dungeon = get_players_num_dungeon(plyr_idx);
    switch (tend_type)
    {
    case CrTend_Imprison:
        return ((dungeon->creature_tendencies & CrTend_Imprison) != 0);
    case CrTend_Flee:
        return ((dungeon->creature_tendencies & CrTend_Flee) != 0);
    default:
        ERRORLOG("Bad tendency type %d",(int)tend_type);
        return false;
    }
}

TbBool toggle_creature_tendencies(struct PlayerInfo *player, unsigned short tend_type)
{
    struct Dungeon* dungeon = get_dungeon(player->id_number);
    switch (tend_type)
    {
    case CrTend_Imprison:
        dungeon->creature_tendencies ^= CrTend_Imprison;
        return true;
    case CrTend_Flee:
        dungeon->creature_tendencies ^= CrTend_Flee;
        return true;
    case CrTend_Imprison | CrTend_Flee:
        // Toggle both tendencies when combined value is passed
        dungeon->creature_tendencies ^= (CrTend_Imprison | CrTend_Flee);
        return true;
    default:
        ERRORLOG("Can't toggle tendency; bad tendency type %d",(int)tend_type);
        return false;
    }
}

TbBool set_creature_tendencies(struct PlayerInfo *player, unsigned short tend_type, TbBool val)
{
    struct Dungeon* dungeon = get_dungeon(player->id_number);
    if (dungeon_invalid(dungeon)) {
        ERRORLOG("Can't set tendency; player %d has no dungeon.",(int)player->id_number);
        return false;
    }
    switch (tend_type)
    {
    case CrTend_Imprison:
        set_flag_value(dungeon->creature_tendencies, CrTend_Imprison, val);
        return true;
    case CrTend_Flee:
        set_flag_value(dungeon->creature_tendencies, CrTend_Flee, val);
        return true;
    default:
        ERRORLOG("Can't set tendency; bad tendency type %d",(int)tend_type);
        return false;
    }
}

TbBool set_trap_buildable_and_add_to_amount(PlayerNumber plyr_idx, ThingModel tngmodel, int32_t buildable, int32_t amount)
{
    if ( (tngmodel <= 0) || (tngmodel >= game.conf.trapdoor_conf.trap_types_count) ) {
        ERRORDBG(1,"Can't set trap availability; invalid trap kind %d.",(int)tngmodel);
        return false;
    }
    struct Dungeon* dungeon = get_dungeon(plyr_idx);

    if (dungeon_invalid(dungeon)) {
        ERRORDBG(11,"Can't set trap availability; player %d has no dungeon.",(int)plyr_idx);
        return false;
    }
    if (buildable)
    {
        dungeon->mnfct_info.trap_build_flags[tngmodel] |= MnfBldF_Manufacturable;
    }
    else
    {
        dungeon->mnfct_info.trap_build_flags[tngmodel] &= ~MnfBldF_Manufacturable;
    }
    dungeon->mnfct_info.trap_amount_offmap[tngmodel] += amount;
    dungeon->mnfct_info.trap_amount_placeable[tngmodel] += amount;
    if (amount > 0)
    {
        dungeon->mnfct_info.trap_build_flags[tngmodel] |= MnfBldF_Built;
    }
    return true;
}

TbBool set_door_buildable_and_add_to_amount(PlayerNumber plyr_idx, ThingModel tngmodel, int32_t buildable, int32_t amount)
{
    if ( (tngmodel <= 0) || (tngmodel >= game.conf.trapdoor_conf.door_types_count) ) {
        ERRORDBG(1,"Can't set door availability; invalid door kind %d.",(int)tngmodel);
        return false;
    }
    struct Dungeon* dungeon = get_dungeon(plyr_idx);
    if (dungeon_invalid(dungeon)) {
        ERRORDBG(11,"Can't set door availability; player %d has no dungeon.",(int)plyr_idx);
        return false;
    }
    if (buildable)
    {
        dungeon->mnfct_info.door_build_flags[tngmodel] |= MnfBldF_Manufacturable;
    }
    else
    {
       dungeon->mnfct_info.door_build_flags[tngmodel] &= ~MnfBldF_Manufacturable;
    }
    dungeon->mnfct_info.door_amount_offmap[tngmodel] += amount;
    dungeon->mnfct_info.door_amount_placeable[tngmodel] += amount;
    if (amount > 0)
      dungeon->mnfct_info.door_build_flags[tngmodel] |= MnfBldF_Built;
    return true;
}

/**
 * Returns if there are any traps in the dungeon which can be put on map.
 * @param dungeon
 */
TbBool dungeon_has_any_buildable_traps(struct Dungeon *dungeon)
{
    for (ThingModel tngmodel = 1; tngmodel < game.conf.trapdoor_conf.trap_types_count; tngmodel++)
    {
        if ((dungeon->mnfct_info.trap_amount_stored[tngmodel] + dungeon->mnfct_info.trap_amount_offmap[tngmodel]) > 0)
            return true;

    }
    return false;
}

/**
 * Returns if there are any doors in the dungeon which can be put on map.
 * @param dungeon
 */
TbBool dungeon_has_any_buildable_doors(struct Dungeon *dungeon)
{
    for (ThingModel tngmodel = 1; tngmodel < game.conf.trapdoor_conf.door_types_count; tngmodel++)
    {
        if ((dungeon->mnfct_info.door_amount_stored[tngmodel] + dungeon->mnfct_info.door_amount_offmap[tngmodel]) > 0)
            return true;

    }
    return false;
}

TbBool restart_script_timer(PlayerNumber plyr_idx, int32_t timer_id)
{
    if ( (timer_id < 0) || (timer_id >= TURN_TIMERS_COUNT) ) {
        ERRORLOG("Can't restart timer; invalid timer id %d.",(int)timer_id);
        return false;
    }
    struct Dungeon* dungeon = get_dungeon(plyr_idx);
    if (dungeon_invalid(dungeon)) {
        ERRORLOG("Can't restart timer; player %d has no dungeon.",(int)plyr_idx);
        return false;
    }
    dungeon->turn_timers[timer_id].state = 1;
    dungeon->turn_timers[timer_id].count = get_gameturn();
    return true;
}

void add_to_script_timer(PlayerNumber plyr_idx, unsigned char timer_id, int32_t value)
{
    if (timer_id >= TURN_TIMERS_COUNT) {
        ERRORLOG("Can't manipulate timer; invalid timer id %d.",(int)timer_id);
        return;
    }
    struct Dungeon* dungeon = get_dungeon(plyr_idx);
    if (dungeon_invalid(dungeon)) {
        ERRORLOG("Can't manipulate timer; player %d has no dungeon.",(int)plyr_idx);
        return;
    }
    dungeon->turn_timers[timer_id].count -= value;
}

TbBool set_script_flag(PlayerNumber plyr_idx, int32_t flag_id, int32_t value)
{
    if ( (flag_id < 0) || (flag_id >= SCRIPT_FLAGS_COUNT) ) {
        ERRORLOG("Can't set flag; invalid flag id %d.",(int)flag_id);
        return false;
    }
    struct Dungeon* dungeon       = get_dungeon(plyr_idx);
    if (dungeon_invalid(dungeon)) {
        ERRORLOG("Can't set flag; player %d has no dungeon",(int)plyr_idx);
        return false;
    }
    dungeon->script_flags[flag_id] = value;
    return true;
}

TbBool mark_creature_joined_dungeon(struct Thing *creatng)
{
    if (creatng->owner == game.neutral_player_num) {
        // Neutral player has no dungeon
        return false;
    }
    struct Dungeon* dungeon = get_dungeon(creatng->owner);
    if (dungeon_invalid(dungeon)) {
        ERRORLOG("Can't mark; player %d has no dungeon",(int)creatng->owner);
        return false;
    }
    if ((dungeon->owned_creatures_of_model[creatng->model] <= 1) && (dungeon->creature_models_joined[creatng->model] <= 0))
    {
        event_create_event(creatng->mappos.x.val, creatng->mappos.y.val, EvKind_NewCreature, creatng->owner, creatng->index);
    }
    if (dungeon->creature_models_joined[creatng->model] < 255)
    {
        dungeon->creature_models_joined[creatng->model]++;
    }
    return true;
}

void init_dungeon_essential_position(struct Dungeon *dungeon)
{
    struct Room* room = room_get(dungeon->room_list_start[RoK_DUNGHEART]);
    for (RoomKind rkind = 1; rkind < game.conf.slab_conf.room_types_count; rkind++)
    {
        if (!room_is_invalid(room))
            break;
        room = room_get(dungeon->room_list_start[rkind]);
    }
    if (room_is_invalid(room)) {
        dungeon->essential_pos.x.val = subtile_coord_center(game.map_subtiles_x/2);
        dungeon->essential_pos.y.val = subtile_coord_center(game.map_subtiles_y/2);
        dungeon->essential_pos.z.val = subtile_coord(0,1);
        return;
    }
    dungeon->essential_pos.x.val = subtile_coord_center(room->central_stl_x);
    dungeon->essential_pos.y.val = subtile_coord_center(room->central_stl_y);
    dungeon->essential_pos.z.val = subtile_coord(0,1);
}

void init_dungeons_essential_position(void)
{
    for (int i = 0; i < DUNGEONS_COUNT; i++)
    {
        struct Dungeon* dungeon = get_dungeon(i);
        init_dungeon_essential_position(dungeon);
    }
}

const struct Coord3d *dungeon_get_essential_pos(PlayerNumber plyr_idx)
{
    struct Dungeon* dungeon = get_players_num_dungeon(plyr_idx);
    if (dungeon->dnheart_idx > 0) {
        struct Thing* heartng = thing_get(dungeon->dnheart_idx);
        if (thing_exists(heartng)) {
            return &heartng->mappos;
        }
    }
    return &dungeon->essential_pos;
}

void init_dungeons(void)
{
    for (int i = 0; i < DUNGEONS_COUNT; i++)
        init_dungeon(i);
}

/** A dungeon at the level start (or players 10-15 turned on). */
void init_dungeon(int i)
{
    {
        struct Dungeon* dungeon = get_dungeon(i);
        dungeon->num_active_diggers = 0;
        dungeon->num_active_creatrs = 0;
        dungeon->creatr_list_start = 0;
        dungeon->digger_list_start = 0;
        dungeon->owner = i;
        dungeon->max_creatures_attracted = game.conf.rules[i].rooms.default_max_crtrs_gen_entrance;
        dungeon->dead_creatures_count = 0;
        dungeon->dead_creature_idx = 0;
        /** Player modifier default value is set to 100. */
        dungeon->modifier.health = 100;
        dungeon->modifier.strength = 100;
        dungeon->modifier.armour = 100;
        dungeon->modifier.spell_damage = 100;
        dungeon->modifier.speed = 100;
        dungeon->modifier.pay = 100;
        dungeon->modifier.training_cost = 100;
        dungeon->modifier.scavenging_cost = 100;
        dungeon->modifier.loyalty = 100;
        dungeon->color_idx = i;
        if (i >= COLOURS_COUNT)
        {
            /* players 10-15 (endless worlds): a keeper colour; every viewer sees its own colours there anyway */
            static const unsigned char extra_colours[] = {PLAYER_NEUTRAL, 1, 2, 3, 6, 7, 8};
            dungeon->color_idx = extra_colours[(i - COLOURS_COUNT) % (int)sizeof(extra_colours)];
        }
        memset(dungeon->creature_models_joined, 0, CREATURE_TYPES_MAX);
    }
}

/******************************************************************************/
