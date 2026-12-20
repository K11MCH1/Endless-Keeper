/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_siegecamp.h
 *     Endless worlds: the camps a Siege makes round a dungeon it couldn't get into.
 * @par Purpose:
 *     The user, 2026-12-09: "If by end of dawn, they have not found a way to breach, they settle around the keeper's
 *     dungeon at least 20 slabs away from their walls. The Avatar leaves, but each hero party that initially spawned
 *     settle and build an Outpost around the Player/Keeper's dungeon (the game generates the outpost). The outpost need
 *     to be spread out covering a corner or side of the Dungeon. The hero parties wander around in their outpost and
 *     only move towards the Player's/Keeper's dungeon Heart once Player/Keeper tunneled towards the outpost and created
 *     a clear path for the heroes. Once they settled their outpost, their dots disappear on the minimap/fullmap."
 *     And: a camp is walls with a Lair and a Hatchery, no traps, portals or heart; it stays until its heroes are beaten;
 *     its heroes on their way to the heart are not the keeper's raid (raids keep coming).
 *
 *     A camp's heroes are marked in party.original_objective (kept when their chunk freezes, sent to the players'
 *     games with the rest of the creature): WORLD_CAMP_WAIT in the camp, WORLD_CAMP_MARCH on the way to the heart.
 */
/******************************************************************************/
#ifndef DK_WORLD_SIEGECAMP_H
#define DK_WORLD_SIEGECAMP_H

#include "bflib_basics.h"
#include "globals.h"

#ifdef __cplusplus
extern "C" {
#endif

struct Thing;

/* (past the stock hero objectives, 0-11: a set piece's heroes may have any of those) */
#define WORLD_CAMP_WAIT 0x40   /* in its camp, waiting for a way to the heart: no dot on the maps */
#define WORLD_CAMP_MARCH 0x41  /* a way to the heart is open: on its way there */

/** Is this a Siege camp's hero (waiting or on its way)? */
TbBool world_siegecamp_hero(const struct Thing *thing);
/** The maps (minimap and the full map) draw no dot for this creature: a camp's hero waiting in its camp. */
TbBool world_siegecamp_hidden(const struct Thing *thing);
/** At the dawn after a Siege: the groups (gsize[g] heroes each, their thing indices one group after another in
 *  members) that found no way in each get a camp on one side or corner of the dungeon, at least 20 slabs from its
 *  ground, and go into it. settled[g] says which did (the others had no room: they go home). Returns how many did. */
int world_siegecamp_settle(PlayerNumber plyr_idx, long day, int ngroups, const int *gsize, const ThingIndex *members,
    uint8_t *settled);
/** A camp's hero with nothing to do (good_doing_nothing, tunneller_doing_nothing): it ambles about its camp, or goes
 *  for the heart once the way is open. True: it has been given something to do. */
TbBool world_siegecamp_hero_idle(struct Thing *creatng);
/** Every turn (the server): the camps' heroes counted, a camp with none left is beaten, the way to the heart looked
 *  for. */
void world_siegecamps_turn(void);
/** How many camps there are round this keeper's dungeon (-1: every keeper's). */
int world_siegecamp_count(PlayerNumber plyr_idx);
/** The entrance must be on a loaded page the Keeper has explored.
 * The camp's box, occupation and route to the Heart are not reported. */
TbBool world_siegecamp_seen_gate(PlayerNumber p, int n, MapSlabCoord *x, MapSlabCoord *y);
/** Test support: camp n of this keeper (n from 0): its box (engine slabs, loaded or not), its way in, open or not. */
TbBool world_siegecamp_get(PlayerNumber plyr_idx, int n, MapSlabCoord *x1, MapSlabCoord *y1, MapSlabCoord *x2,
    MapSlabCoord *y2, MapSlabCoord *ex, MapSlabCoord *ey, TbBool *open);

/* the SCP1 extra of the world save */
size_t world_siegecamps_save_size(void);
void world_siegecamps_save(uint8_t *buf);
TbBool world_siegecamps_load(const uint8_t *buf, size_t len);
void world_siegecamps_reset(void);

#ifdef __cplusplus
}
#endif
#endif
