/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_siege_roles.h
 *     Endless world: combat roles of a Siege's heroes (2026-12-09).
 * @par Purpose:
 *     The user, 2026-12-09: "implement the "Roles" system that we implemented for the World Boss Event, to the Siege's
 *     heroes. Each hero will receive a Role randomly, but on whom it fits." Close Combat, Ranged Combat, Tank, Support
 *     (Speed, Armour, Rebound on fellow heroes within 3 slabs) and Healer (Heal on fellow heroes within 3 slabs); the
 *     Avatar, Knight, Barbarian and Samurai are only ever Close Combat. See world_siege_roles.c.
 */
/******************************************************************************/
#ifndef DK_WORLD_SIEGE_ROLES_H
#define DK_WORLD_SIEGE_ROLES_H

#include "bflib_basics.h"
#include "globals.h"

struct Thing;

#ifdef __cplusplus
extern "C" {
#endif

enum WorldSiegeRole {
    WSR_None = 0,  /* not a Siege hero (or one from before roles): the game's own combat */
    WSR_Close,     /* fights by hand: no ranged attacks on the way in */
    WSR_Ranged,    /* fights from afar with its ranged attacks and spells, keeping its distance */
    WSR_Tank,      /* fights as Close Combat (no use of its own yet, as at the World Boss) */
    WSR_Support,   /* casts Speed, Armour and Rebound on fellow heroes within 3 slabs; from afar if it has a ranged attack */
    WSR_Healer,    /* casts Heal on fellow heroes within 3 slabs; from afar if it has a ranged attack */
    WSR_COUNT,
};

/** The role's name. */
const char *world_siege_role_name(int role);
/** The hero's role (WSR_None: none). */
int world_siege_role_of(const struct Thing *thing);
/** Could the hero have this role, by what it can do now (its kind and the abilities of its level)? */
TbBool world_siege_role_fits(const struct Thing *thing, int role);
/** The Siege on a keeper has landed: each of its heroes made this turn gets a role at random among those it fits. */
void world_siege_roles_assign(PlayerNumber plyr_idx, long day);

/* Hooks in the game's combat (creature_states_combt.c, creature_instances.c); nothing changes for a creature without a
   role. */
/** Fights from afar (ranged combat state, only its attacks that reach past a blow by hand): Ranged Combat, Support and
 *  Healer heroes that have such an attack. */
TbBool world_siege_role_ranged(const struct Thing *fighter);
/** Goes in by hand without casting its ranged attacks on the way in: Close Combat and Tank heroes. */
TbBool world_siege_role_melee_only(const struct Thing *fighter);
/** The distances a hero that fights from afar keeps from its enemy (ranged_combat_move). Left as they are otherwise. */
void world_siege_role_distance(const struct Thing *fighter, MapCoordDelta *near_dist, MapCoordDelta *far_dist);
/** get_self_spell_casting: not the spells a Support or Healer casts by its rotation (on allies, itself among them). */
TbBool world_siege_role_skips_self(const struct Thing *thing, CrInstance inst);
/** instf_creature_cast_spell: a rotation's spell cast at a fellow hero lands on it directly, at the caster's level.
 *  True: done. */
TbBool world_siege_role_cast(struct Thing *caster, ThingIndex target_idx, SpellKind spl_idx);
/** Once a turn (world_daynight_turn): Support and Healer heroes cast on fellow heroes when a spell is ready and someone
 *  needs it; the watch. */
void world_siege_roles_turn(void);

/* Kept through chunk freezing (a byte of the frozen creature's record) and the world's save. */
uint8_t world_siege_role_freeze(const struct Thing *thing);
void world_siege_role_thaw(struct Thing *thing, uint8_t role);
size_t world_siege_roles_save_size(void);
void world_siege_roles_save(uint8_t *buf);
TbBool world_siege_roles_load(const uint8_t *buf, size_t len);
void world_siege_roles_reset(void);

/** What the rule test reads: roles given, casts, the combat watch. */
struct WorldSiegeRoleStats {
    long given[WSR_COUNT];
    long casts[4];               /* Heal, Armour, Rebound, Speed (on another hero or itself) */
    long casts_on_other;         /* ... on another hero */
    long casts_out_of_reach;     /* a target further than the reach when the cast began */
    long heal_self_high;         /* a Healer healing itself at half its health or more */
    long heal_full;              /* a Heal on a hero at full health */
    long buff_not_fighting;      /* a buff on a hero that wasn't fighting */
    long combat[WSR_COUNT][2];   /* samples in combat: [role][0 by hand, 1 from afar] (heroes that have a ranged attack
                                    for Ranged, Support and Healer) */
    long max_cast_dist;          /* the furthest a cast's target was */
};
void world_siege_roles_stats(struct WorldSiegeRoleStats *out);

#ifdef __cplusplus
}
#endif
#endif
