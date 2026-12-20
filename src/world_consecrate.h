/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_consecrate.h
 *     Endless worlds: Consecrated Ground, the Monk's silence circle (the user, 2026-12-12).
 * @par Comment:
 *     A Monk in a fight casts a circle four slabs across for 10 seconds (30 seconds' cooldown): enemy creatures inside can't cast
 *     spells and wear the "silenced" mark; an enemy keeper can't cast powers, drop, pick up or slap there. One circle
 *     per place: a Monk must stand outside its side's live circle to cast, and Monks held back queue. Room-edge flames
 *     of the side's colour go round its edge clockwise. Hooks: creature_states_combt.c (casting), creature_instances.c
 *     (silence), magic_powers.c / power_hand.c (the keeper), engine_render.c (the mark), world_stream.c (the turn).
 */
/******************************************************************************/
#ifndef DK_WORLD_CONSECRATE_H
#define DK_WORLD_CONSECRATE_H

#include "bflib_basics.h"
#include "globals.h"

#ifdef __cplusplus
extern "C" {
#endif

struct Thing;

/** A Monk: the kind with Consecrated Ground. */
TbBool world_consecrate_kind(const struct Thing *thing);
/** creature_in_combat, each turn of a fight with a creature: a Monk may cast. */
void world_consecrate_combat_turn(struct Thing *fighter, struct Thing *enemy);
/** Each world turn (the world's machine): the circles' flames, ended circles freed. */
void world_consecrate_turn(void);
/** A creature inside an enemy's live circle. */
TbBool world_consecrate_silenced(const struct Thing *thing);
/** creature_instance_is_available: a silenced creature's spell (not its blows nor a plain arrow). */
TbBool world_consecrate_blocks_instance(const struct Thing *thing, CrInstance inst_id);
/** The keeper's powers, drop: the subtile is inside a circle of the keeper's enemy. */
TbBool world_consecrate_blocks_keeper(PlayerNumber plyr_idx, MapSubtlCoord stl_x, MapSubtlCoord stl_y);
/** Pick-up, slap: the creature stands inside a circle of the keeper's enemy. */
TbBool world_consecrate_blocks_thing(PlayerNumber plyr_idx, const struct Thing *thing);
/** draw_status_sprites: the "silenced" mark over a silenced creature (units_per_px as the status sprites'). */
void world_consecrate_status_at(const struct Thing *thing, long scrpos_x, long scrpos_y, long units_per_px);
/** A new world: no circles, no cooldowns. */
void world_consecrate_reset(void);
/** Tests: Monks cast outside Endless worlds too. */
void world_consecrate_test_anywhere(TbBool on);
/** Tests: casts so far, the last caster and its turn. */
int world_consecrate_casts(int *last_caster, GameTurn *last_turn);

#ifdef __cplusplus
}
#endif
#endif
