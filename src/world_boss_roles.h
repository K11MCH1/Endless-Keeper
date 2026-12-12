/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_boss_roles.h
 *     Endless world: combat roles of the creatures a keeper sends to a World Boss (2026-11-30).
 * @par Purpose:
 *     Each creature on a World Boss team has a role, picked in the Join window's drop-down: Close Combat, Ranged
 *     Combat, Tank or Support. The role changes how the game's own combat (creature_states_combt.c) runs for that
 *     creature while it fights the boss, and nowhere else. Tank is a template for now (see world_boss_roles.c).
 */
/******************************************************************************/
#ifndef DK_WORLD_BOSS_ROLES_H
#define DK_WORLD_BOSS_ROLES_H

#include "bflib_basics.h"
#include "globals.h"

struct Thing;

#ifdef __cplusplus
extern "C" {
#endif

enum WorldBossRole {
    WBR_None = 0,  /* no role: the game's own combat (older saves, a join without roles) */
    WBR_Close,     /* closes in and fights by hand */
    WBR_Ranged,    /* keeps its distance and fights with its ranged attacks and spells */
    WBR_Tank,      /* template: draws the boss to itself (until its taunt exists it fights as Close Combat) */
    WBR_Support,   /* casts Armour and Speed on its allies; fights as it would between (2026-11-30; Heal went to the
                      Healer 2026-12-12) */
    WBR_Healer,    /* casts Heal on its allies (2026-12-12: the event's Players list counts Healers apart from Support, as
                      the Sieges' roles have them) */
    WBR_COUNT,
};

/** The role's name as the drop-down shows it. */
const char *world_boss_role_name(int role);
/** The game's own icon for the role (a panel sprite: an ability's symbol), 0 when it has none. */
long world_boss_role_icon(int role);
/** The role a creature starts with in the Join window: Ranged Combat when it has a ranged attack that reaches past a
 *  blow by hand, else Close Combat. The test switch KFX_WORLD_BOSSROLE overrides it (`k`: its place in the list). */
int world_boss_role_default(const struct Thing *thing, int k);
/** A role read from a packet or a save: kept when it is one, else none. */
int world_boss_role_valid(int role);

/* Hooks in the game's combat (creature_states_combt.c). Each is false / changes nothing unless the fighter is a
   creature of a World Boss team at the fight, fighting the boss. */
/** Fights the boss from afar: a Ranged Combat or Support creature that has a ranged attack (one without falls back to
 *  the game's own combat). */
TbBool world_boss_role_fights_ranged(const struct Thing *fighter, const struct Thing *enemy);
/** Closes in without casting its ranged attacks on the way: a Close Combat or Tank creature. */
TbBool world_boss_role_melee_only(const struct Thing *fighter, const struct Thing *enemy);
/** The ranged weapon of a creature that fights from afar (as get_best_ranged_offensive_weapon, without blows by hand
 *  and breaths that reach no further than one). */
CrInstance world_boss_role_weapon(const struct Thing *fighter, long dist);
/** The distances a ranged fighter keeps (combat distance): it backs off when nearer than `near`, closes in when
 *  further than `far`. Left as they are for any other creature. */
void world_boss_role_distance(const struct Thing *fighter, const struct Thing *enemy, MapCoordDelta *near_dist,
    MapCoordDelta *far_dist);
/** A ranged fighter near enough to the boss: it is not marched closer (wb_drive). */
TbBool world_boss_role_stands_off(const struct Thing *thing, const struct Thing *boss);

/* Support (2026-11-30): Armour, Heal and Speed cast on allies at the fight. */
struct Packet;
/** Once a turn for each creature on a team at the fight (world_boss_turn): a Support creature not taken over casts a
 *  support spell on an ally when one is ready and somebody needs it (its own rotation), else it fights as it would. */
void world_boss_support_turn(struct Thing *thing, const struct Thing *boss);
/** The game's own choice of a spell to cast on itself (get_self_spell_casting): not Armour, Heal or Speed for a
 *  Support creature at the fight (its rotation decides them). */
TbBool world_boss_support_skips_self(const struct Thing *thing, CrInstance inst);
/** instf_creature_cast_spell: a support spell cast at an ally at the fight lands on that ally directly, at the caster's
 *  level (a beam's shot would hit whatever stands at the ally's place: the boss, beside it). True: done. */
TbBool world_boss_support_cast(struct Thing *caster, ThingIndex target_idx, SpellKind spl_idx);
/** world_boss.c: a support spell of a keeper's creature landed on an ally at the fight (the Battle Report): healed > 0
 *  the health a Heal gave back, else an Armour or Speed. */
void world_boss_note_support(PlayerNumber plyr_idx, long healed);
/** Possession at the fight: Armour, Heal and Speed are made ready (the active ability) instead of cast at once. */
TbBool world_boss_support_armed(const struct Thing *thing, CrInstance inst);
/** Possession at the fight, a ready support spell used: its target (right button: the creature itself; left: the ally
 *  the packet aims at, if it is still one), 0 for none. */
ThingIndex world_boss_support_target(const struct Thing *thing, CrInstance inst, const struct Packet *pckt);
/** This machine's possessed creature at the fight: the ally its aim is on (0: none). `view`: the creature as seen
 *  here (prediction), `yaw` the aim. */
ThingIndex world_boss_support_aim(struct Thing *view, int32_t yaw);
/** Drawing: the ally this machine aims at in possession (outlined in yellow; its health bar over it). */
TbBool world_boss_support_outlined(const struct Thing *thing);
/** The palette remap table that paints a sprite in the outline's yellow. */
const unsigned char *world_boss_support_outline_remap(void);
/** draw_status_sprites: where an outlined ally's head is on the screen this frame. */
void world_boss_support_status_at(const struct Thing *thing, long scr_x, long scr_y);
/** Once a frame while a creature is taken over (world_daynight_draw): the outlined ally's health bar, and the "F" note. */
void world_boss_support_draw(void);
/** Test switch KFX_WORLD_BOSSCAST (see world_boss_roles.c): once a turn on this machine. */
void world_boss_support_test_turn(void);
/** Possession input at the fight: right button no longer leaves (it casts on itself), F does. */
TbBool world_boss_possession_at_fight(void);

/* The watch (KFX_WORLD_BOSSROLE, or the fight's watch): distances and attack kinds by role. */
void world_boss_roles_watch_reset(void);
/** Once a turn for each creature at the fight: `slot` = its keeper times 256 plus its place in the team. */
void world_boss_roles_watch(int slot, const struct Thing *thing, const struct Thing *boss, int role, TbBool watching);
/** Every fifteen seconds of the fight, and at its end (`age` < 0): a line for each role seen. */
void world_boss_roles_watch_log(long age, TbBool watching);

#ifdef __cplusplus
}
#endif
#endif
