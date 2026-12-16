/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_champion.h
 *     Endless Keeper: the Keeper's Champion (2026-12-12).
 */
/******************************************************************************/
#ifndef WORLD_CHAMPION_H
#define WORLD_CHAMPION_H

#include "bflib_basics.h"
#include "globals.h"

#ifdef __cplusplus
extern "C" {
#endif

struct Thing;

#define WCH_WEEK_SECONDS (7L * 24L * 60L * 60L)

/** Each turn on every machine (the world's machine keeps the Champions; every machine reads game.world_ch_*). */
void world_champion_turn(void);
/** A keeper names its Champion (the world's machine; a Misdeeds pick of 150). */
void world_champion_packet_choose(PlayerNumber plyr_idx, ThingIndex idx);
/** Is this creature its keeper's Champion (every machine)? */
TbBool world_champion_is(const struct Thing *thing);
/** The keeper's levels it fights with on top of its own (every machine; 0: not a Champion). */
int world_champion_bonus_levels(const struct Thing *thing);
/** kill_creature: a Champion is never killed for good - it falls, is pulled back to its lair and lies there a whole day
 *  (true: so it went; not killed). */
TbBool world_champion_felled(struct Thing *creatng, struct Thing *killertng);
/** kill_creature: a Champion's kills, for its page. */
/** A Monk's Resurrection woke the fallen Champion (world_resurrect.c; at a World Boss fight only, the user 2026-12-15:
 *  Resurrection "Should work in World Boss Events"): it is up at once, and its keeper's creatures strike at full
 *  strength. */
void world_champion_raised(struct Thing *thing);
void world_champion_on_kill(struct Thing *victim, struct Thing *killer);
/** The Temple took it: the title and the page start again (the week's wait does not). */
void world_champion_sacrificed(struct Thing *thing);
/** Past Lives: it is reborn as another kind - its title goes with it (true: it was the Champion); then given to the
 *  new body. */
TbBool world_champion_take(struct Thing *thing);
void world_champion_give_reborn(struct Thing *born);
/** Combat (thing_shots.c): the Champion's +5% and its keeper's levels; a fallen Champion's keeper strikes at half. */
HitPoints world_champion_adjust_damage(struct Thing *victim, struct Thing *attacker, HitPoints dmg);
/** thing_stats.c: its health, armour and speed. */
HitPoints world_champion_max_health(const struct Thing *thing, HitPoints max_health);
long world_champion_armour_percent(const struct Thing *thing);
long world_champion_speed(const struct Thing *thing, long speed);
/** The crown over a Champion's head (engine_render.c, every creature it draws a status for). */
void world_champion_status_at(const struct Thing *thing, long scrpos_x, long scrpos_y, long units_per_px);
/** The key: this machine's keeper goes into its Champion (front_input.c). */
void world_champion_possess_key(void);
/** The aura (every machine): how many of its keeper's Champions stand within 5 slabs of the creature (not counting
 *  itself); a stat with it (+2% each; cap > 0: no higher); an instance's reset time with it. */
int world_champion_aura(const struct Thing *thing);
/** the rule test only: the week's wait ends now */
void world_champion_test_open_week(PlayerNumber p);
long world_champion_stat(const struct Thing *thing, long value, long cap);
void world_champion_reset_time(const struct Thing *thing, int32_t *ritime);
/** The keeper's creatures strike at half: its Champion lies fallen, or is held or was turned by an enemy (every machine). */
TbBool world_champion_debuff(PlayerNumber plyr_idx);
/** For the Champion page: seconds until this keeper may name another Champion (0: now). */
long world_champion_wait_seconds(PlayerNumber plyr_idx);
/** Every machine: the keeper has a Champion, also one frozen with its chunk (then game.world_ch_thing is 0). */
TbBool world_champion_named(PlayerNumber plyr_idx);
/** The seat starts again (Start again, or another player takes it): no Champion, no week's wait, no half strength,
 *  and its turned Champions are plain creatures (world_progress_seat_reset). */
void world_champion_seat_reset(PlayerNumber plyr_idx);

void world_champion_reset(void);
size_t world_champion_save_size(void);
void world_champion_save(uint8_t *buf);
TbBool world_champion_load(const uint8_t *buf, size_t len);

#ifdef __cplusplus
}
#endif
#endif
