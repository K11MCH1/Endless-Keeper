/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_intimidate.h
 *     Endless worlds: Intimidation, the Tank's own ability (the user, 2026-12-11).
 * @par Comment:
 *     A Bile Demon or a Dragon (a Siege or World Boss Tank, or one with no role) roars in a fight: its battle cry, a
 *     red wave out to 2 slabs whose edge runs red along the enemies' outlines, and every enemy creature within 2 slabs
 *     goes for it for 10 seconds (then picks its fight as before). 20 seconds' cooldown. The World Boss goes for it too
 *     (world_boss.c wb_boss_hunt). Hooks in creature_states_combt.c; the picture in engine_render.c and the renderers.
 */
/******************************************************************************/
#ifndef DK_WORLD_INTIMIDATE_H
#define DK_WORLD_INTIMIDATE_H

#include "bflib_basics.h"
#include "globals.h"

#ifdef __cplusplus
extern "C" {
#endif

struct Thing;
struct Camera;

/** Bile Demon or Dragon: the kinds that have Intimidation. */
TbBool world_intimidate_kind(const struct Thing *thing);
/** creature_in_combat, each turn of a fight with a creature: the fighter may cast; a taunted fighter turns on its
 *  taunter. -1: the fighter left combat (it couldn't), 1: its enemy changed, 0: nothing changed. */
int world_intimidate_combat_turn(struct Thing *fighter, struct Thing *enemy);
/** check_for_possible_combat: a taunted creature's fight is with its taunter, when it can have it (else 0). */
int world_intimidate_possible(struct Thing *creatng, struct Thing **enmtng);
/** check_for_better_combat: true while a taunted creature fights its taunter (it looks for no better fight). */
TbBool world_intimidate_holds(const struct Thing *fighter);
/** (2026-12-15) The hate list (Threat): an enemy creature's damage to a creature (thing_shots.c). */
void world_intimidate_hurt(struct Thing *victim, const struct Thing *attacker, long damage);
/** A Keepsake's Hate: the blow puts its striker on top of the victim's hate list and holds the victim on it. */
void world_intimidate_hate(struct Thing *victim, struct Thing *by);
/** The top of a creature's hate list (NULL: none) and how much it has hurt it. */
struct Thing *world_intimidate_hated(const struct Thing *victim, long *amount);
/** Fighters turned by their hate lists so far (the rule tests). */
int world_intimidate_hate_turns(void);
/** The creature whose Intimidation holds the victim, while it lasts (else NULL). */
struct Thing *world_intimidate_taunter(const struct Thing *victim);

/** The picture of a cast on this machine (the caster's, its owner, where it stood). */
void world_intimidate_show(int caster_idx, int owner, long x, long y, long z);
/** The 3D view: the waves' rings. */
void world_intimidate_iso(const struct Camera *cam);
/** draw_jonty_mapwho, after the sprite's context is set: the red edge on an enemy the wave reaches. */
void world_intimidate_sprite_glow(const struct Thing *thing);

void world_intimidate_reset(void);
/** Rule test: Intimidation outside a World Boss fight too (it is cast by a fight's Tanks only, 2026-12-12). */
void world_intimidate_test_anywhere(TbBool on);
/** Casts so far in this play, and the last one's caster and turn (the rule test). */
int world_intimidate_casts(int *last_caster, GameTurn *last_turn);
/** The last roar: its enemy's distance then, when the fight began, and the turns in between (the rule test). */
void world_intimidate_last_cast(long *dist, long *first_dist, GameTurn *fight_turns);

#ifdef __cplusplus
}
#endif
#endif
