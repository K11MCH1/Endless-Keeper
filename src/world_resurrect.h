/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_resurrect.h
 *     Endless Keeper: the Monk's Resurrection (world_resurrect.c, 2026-12-15).
 */
/******************************************************************************/
#ifndef DK_WORLD_RESURRECT_H
#define DK_WORLD_RESURRECT_H

#include "bflib_basics.h"
#include "globals.h"

#ifdef __cplusplus
extern "C" {
#endif

struct Thing;
struct Camera;

/** A creature is about to die and leave a body (destroy_creature_and_create_corpse, before it goes): what it was. */
void world_resurrect_dying(struct Thing *creatng);
/** ... and its body (INVALID_THING: none): it can be raised for 10 seconds. */
void world_resurrect_corpse(const struct Thing *deadtng);
/** A creature falls senseless (make_creature_unconscious: its enemy keeper's Imprison): it can be raised too. */
void world_resurrect_fainted(const struct Thing *creatng);
/** The world's turn (the world's machine): Monks cast, orbs land. */
void world_resurrect_turn(void);
/** Every machine, the isometric view's pass: the orbs, the sparkles, the white glow over the raised. */
void world_resurrect_iso(const struct Camera *cam);
/** A creature's sprite drawn next (engine_render.c): the white edge while it shines. */
void world_resurrect_sprite_glow(const struct Thing *thing);
/** A world starts or is loaded (world_boss_reset). */
void world_resurrect_reset(void);
/** Rule tests: Resurrections cast so far, and the last one's Monk and target. */
int world_resurrect_casts(int *last_monk, int *last_target);

#ifdef __cplusplus
}
#endif
#endif
