/******************************************************************************/
// Endless Keeper (private): summoned weapon.
/******************************************************************************/
/** @file creature_weapon.h
 *     A creature that carries its weapon only while it fights (property SUMMONED_WEAPON).
 */
/******************************************************************************/
#ifndef DK_CREATURE_WEAPON_H
#define DK_CREATURE_WEAPON_H

#include "bflib_basics.h"
#include "globals.h"

#ifdef __cplusplus
extern "C" {
#endif

struct Thing;
struct CreatureControl;

enum CreatureWeaponPhases {
    WpnPh_None = 0,   /* not a summoned-weapon creature */
    WpnPh_Away,       /* out of battle: no weapon */
    WpnPh_Drawing,    /* the weapon forms in the hand (DrawWeapon / WalkDrawWeapon, first half) */
    WpnPh_Out,        /* in battle: armed stand and walk */
    WpnPh_Sheathing,  /* the weapon fades from the hand (DrawWeapon / WalkDrawWeapon, second half) */
};

/* Game turns the forming / fading takes, and how long after the last fighting turn the weapon stays out. */
#define CREATURE_WEAPON_CHANGE_TURNS 16
#define CREATURE_WEAPON_HOLD_TURNS 50

/* Called once a game turn per creature by the sprite pick: moves the creature on between the phases. */
int creature_weapon_update(struct Thing *thing, const struct CreatureControl *cctrl);
/* Sets the sprite and frame of a creature whose weapon is forming or fading this turn (phase WpnPh_Drawing or
 * WpnPh_Sheathing): the standing set, or while it walks the walking set with its walk cycle carried on. The steps
 * go by the turns since the phase began, so a creature that starts or stops walking half way keeps its place. */
void creature_weapon_show_change(struct Thing *thing, const struct CreatureControl *cctrl, int phase);
/* After the sprite pick of a walking summoned-weapon creature: when one of its walking sprites was just swapped
 * for another (armed, unarmed, forming or fading), the walk goes on from the frame it was at. */
void creature_weapon_keep_walk(struct Thing *thing, unsigned short sprite_before);
/* For effects: is this thing's weapon forming (1) or fading (2) on screen right now, and how far through (0..1)?
 * Read from the thing's sprite and frame, so it is also right on a joined game. 0 = neither. */
int creature_weapon_change_shown(const struct Thing *thing, float *progress);
/* The phase creature_weapon_update last gave this creature (WpnPh_None when it has no summoned weapon). */
int creature_weapon_phase(const struct Thing *thing);
/* Does this creature change between an unarmed and an armed sprite set (SUMMONED_WEAPON or BATTLE_STANCE)? Only
 * SUMMONED_WEAPON shows the motes (creature_weapon_change_shown). */
TbBool creature_weapon_changes(const struct Thing *thing);

#ifdef __cplusplus
}
#endif
#endif
