/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file room_entrance.h
 *     Header file for room_entrance.c.
 * @par Purpose:
 *     Entrance maintain functions.
 * @par Comment:
 *     Just a header file - #defines, typedefs, function prototypes etc.
 * @author   Tomasz Lis
 * @date     07 Apr 2011 - 19 Nov 2012
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#ifndef DK_ROOM_ENTRANCE_H
#define DK_ROOM_ENTRANCE_H

#include "globals.h"
#include "bflib_basics.h"
#include "room_data.h"
#include "thing_data.h"
#include "dungeon_data.h"

#ifdef __cplusplus
extern "C" {
#endif

/******************************************************************************/
#pragma pack(1)

#pragma pack()
/******************************************************************************/
enum GraveGate { Gr_Open, Gr_Disabled, Gr_Circle, Gr_Graveyard, Gr_Treasury, Gr_Training, Gr_Library, Gr_Workshop, Gr_Temple, Gr_Limit };
struct GraveStatus {
    ThingModel model;
    enum GraveGate gate;
    int energy, cost, order, wage;
};
struct GraveStatus grave_status(const struct Dungeon *d, int recruit);
void grave_harvest(PlayerNumber owner, const struct Thing *corpse);
TbBool grave_claim_soul(const struct Thing *dying);
void grave_souls_reset(PlayerNumber p);
size_t grave_souls_save(uint8_t *buf);
TbBool grave_souls_load(const uint8_t *buf, size_t len);
TbBool generation_due_for_dungeon(struct Dungeon * dungeon);
TbBool generation_available_to_dungeon(const struct Dungeon * dungeon);

TbBool generation_available_to_dungeon(const struct Dungeon *dungeon);
void process_entrance_generation(void);
struct Thing *create_creature_at_entrance(struct Room * room, ThingModel crtr_kind);

TbBool remove_creature_from_generate_pool(ThingModel crtr_kind, PlayerNumber plyr_idx);
/** The creatures of a kind in the pool a keeper's portals draw from (endless worlds: its own). */
int32_t creature_pool_count(PlayerNumber plyr_idx, ThingModel crmodel);
TbBool creature_will_generate_for_dungeon(const struct Dungeon * dungeon, ThingModel crtr_kind);
long count_player_available_creatures_of_model(PlayerNumber plyr_idx, ThingModel crtr_kind);
/******************************************************************************/
TbBool update_creature_pool_state(void);
/******************************************************************************/
#ifdef __cplusplus
}
#endif
#endif
