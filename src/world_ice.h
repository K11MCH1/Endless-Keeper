/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_ice.h
 *     Ice terrain (slab ICE): never claimed, and creatures slide on it (world_ice.c).
 */
/******************************************************************************/
#ifndef WORLD_ICE_H
#define WORLD_ICE_H

#include "bflib_basics.h"
#include "globals.h"

#ifdef __cplusplus
extern "C" {
#endif

struct Thing;
struct CreatureControl;

/** True for either intact or cracked ice. */
TbBool slab_kind_is_ice(SlabKind slbkind);

/** Floor anybody may walk on that nobody owns: unclaimed path, or ice (which can never be claimed). */
TbBool slab_kind_is_unowned_floor(SlabKind slbkind);

/** Heavy models share their classification for sliding and boss impacts. */
TbBool world_creature_is_heavy(const struct Thing *thing);

/** True while the creature stands on ice with its feet on the ground (not flying, not in the air). */
TbBool creature_on_ice(const struct Thing *thing);

/** Crack intact ice or shatter cracked ice into water (authoritative server only). */
TbBool world_ice_damage_slab(MapSlabCoord slb_x, MapSlabCoord slb_y);

/** Called when a shot hits or sweeps over a position; fire-based creature attacks crack/break ice. */
void world_ice_fire_hit(const struct Thing *shot, const struct Coord3d *pos);

/** Called after a creature moves; large ground creatures crack ice on first step and break it on second. */
void world_ice_heavy_step(const struct Thing *thing);

/** Per-turn update: refreezes water in Snow (Frozen) biomes back into ice after 30 seconds. */
void world_ice_turn(void);

/** Reset per-world ice cracking / refreeze tracking at level end. */
void world_ice_reset(void);

/** Adds the creature's walk for this turn to its velocity. Off ice: its step as it is (stock behaviour). On ice: its
 *  slide, which follows the wanted step only by the creature's grip, so it eases out and turns wide; never into lava or
 *  an abyss. stepping: update_creature_movements() said the creature moves (cctrl->moveaccel holds the step). turn: the
 *  game turn being played (the possession prediction plays its own). True when the slide was used: then call
 *  creature_ice_after_move() once it has moved. */
TbBool creature_ice_walk(struct Thing *thing, struct CreatureControl *cctrl, TbBool stepping, GameTurn turn);

/** After a move that slid: whatever a wall, a door or another creature stopped is taken out of the slide, so nobody
 *  keeps pushing into a wall or sticks there. prevpos: where the creature was before it moved. */
void creature_ice_after_move(struct Thing *thing, struct CreatureControl *cctrl, const struct Coord3d *prevpos);

/** How close a creature sliding on ice must pass a waypoint to have reached it (0: not on ice, it must stand on it). */
MapCoordDelta creature_ice_reach(const struct Thing *thing);

/** Test switch KFX_ICE_TEST (world_ice.c), called every game turn on any level. */
void world_ice_test_turn(void);

#ifdef __cplusplus
}
#endif

#endif
