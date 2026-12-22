/******************************************************************************/
// Endless Keeper (private): bat form.
/******************************************************************************/
/** @file creature_batform.h
 *     The spell effect BAT_FORM: a creature turns into a swarm of bats, flies a short way and takes its shape again
 *     (the Vampire Lord's Swarm of Bats).
 */
/******************************************************************************/
#ifndef DK_CREATURE_BATFORM_H
#define DK_CREATURE_BATFORM_H

#include "bflib_basics.h"
#include "globals.h"
#include "creature_instances.h"

#ifdef __cplusplus
extern "C" {
#endif

struct Thing;
struct Coord3d;
struct CastedSpellData;

/* How far the swarm flies at most (the user's rule: 6 slabs), and the shortest flight worth the spell. */
#define BATFORM_REACH_SLABS 6
#define BATFORM_MIN_FLIGHT (COORD_PER_SLB * 3 / 2)
/* Bats in a swarm. */
#define BATFORM_BATS 12
/* Game turns: the bats come out of the creature and spread; they close on the middle at the end; the creature's
 * own picture is drawn half-clear for the first and last turns, so that it never pops. */
#define BATFORM_BURST_TURNS 8
#define BATFORM_FUSE_TURNS 8
#define BATFORM_FADE_TURNS 3
/* The swarm's top speed, map units a game turn (6 slabs in about 1.3 s). */
#define BATFORM_SPEED 200

/* Looks of a creature this turn (creature_batform_look). */
enum BatFormLooks { BatLook_Solid = 0, BatLook_Faded, BatLook_Hidden };

TbBool creature_in_bat_form(const struct Thing *thing);
/* Where a swarm of this creature would land: away from the enemy it is fighting on its own, else straight
 * ahead; up to BATFORM_REACH_SLABS away, as far as nothing solid and no closed door is in the way, on ground it can
 * stand on. False when there is no flight of BATFORM_MIN_FLIGHT at least. */
TbBool creature_batform_destination(const struct Thing *thing, struct Coord3d *dest);
/* Spell applied (set_thing_spell_flags): picks the landing place and takes the creature off the floor. False (and
 * nothing done) when there is nowhere to fly. */
TbBool creature_batform_begin(struct Thing *thing);
/* Spell over, however it ended: back on the floor, the bats let go. */
void creature_batform_end(struct Thing *thing);
/* Once a game turn while the spell lasts: moves the creature and steers its bats. */
void creature_batform_process(struct Thing *thing, struct CastedSpellData *cspell);
/* The swarm's sound: sounds.cfg name, and how many turns of swarm its first file fits and each next one more
 * (the Vampire Lord's art tools make the sound files to these numbers). */
#define BATFORM_SOUND_NAME "BAT_SWARM"
#define BATFORM_SOUND_FIRST 22
#define BATFORM_SOUND_STEP 4
/* How many turns a swarm lasts that flies this far, and which of `count` sound files fits it (0-based; -1: none). */
int creature_batform_flight_turns(MapCoordDelta dist);
int creature_batform_sound_variant(int turns, int count);
/* Rebirth as bats (a creature with Rebirth whose powers include a swarm: thing_creature.c creature_rebirth_at_lair
 * calls these in place of the two gas clouds; false: the gas as ever).
 * leave: before it is moved - its bats burst out where it died and scatter, each 3 to 5 slabs, for
 * BATFORM_SCATTER_TURNS, going see-through at the end, with the swarm's sound.
 * arrive: after it is moved - it is hidden while bats come in from 3 to 5 slabs (BATFORM_ARRIVE_TURNS), close on
 * the middle and it appears (the spell's bat form, so nothing hits it meanwhile), with the sound. */
#define BATFORM_SCATTER_TURNS 38
#define BATFORM_ARRIVE_TURNS 26
TbBool creature_batform_rebirth_leave(struct Thing *thing);
/* The Dark Lord vanishes into a larger flock with his own defeat sound. */
#define BATFORM_BOSS_BATS (3 * BATFORM_BATS)
TbBool creature_batform_boss_leave(struct Thing *thing);
TbBool creature_batform_rebirth_arrive(struct Thing *thing);
/* The spell of the creature's own swarm power (0: it has none). */
SpellKind creature_batform_own_spell(const struct Thing *thing);
/* Once a game turn (update_things): the scattering swarms. How many there are now. */
void creature_batform_turn(void);
int creature_batform_flocks(void);
/* Rule tests: while not 0, every creature's own swarm spell is this one. */
void creature_batform_test_spell(SpellKind spell);
/* How the creature itself is drawn this turn (enum BatFormLooks). */
int creature_batform_look(const struct Thing *thing);
/* Instance validation (creature.cfg ValidateTargetFunc): the computer casts it in a fight, to get away from its
 * enemy, each time the creature has lost param1 more petals of its health flower since the last time (0: two) and
 * there is a way to fly that leaves it farther from the enemy. */
TbBool validate_target_benefits_from_bat_form(struct Thing *source, struct Thing *target, CrInstance inst_idx,
    int32_t param1, int32_t param2);
/* A fight's turn (melee or ranged), before the creature picks its move: starts the swarm's cast when the rule above
 * says so, also in the middle of a hand-to-hand fight (true: nothing else this turn). */
TbBool creature_batform_combat_turn(struct Thing *thing, long enmdist);
/* After a retreat: does the creature hold its ground this turn instead of walking at its enemy? It does until the
 * enemy is within 1.5 slabs ("close again"), using what reaches the enemy from where it stands meanwhile. */
TbBool creature_batform_holds_ground(struct Thing *thing, long enmdist);
/* For tests: 0 nothing, 1 the swarm it is now is a retreat, 2 holding its ground; the petals it counts from. */
int creature_batform_retreat_state(const struct Thing *thing, int *petals_mark);

#ifdef __cplusplus
}
#endif
#endif
