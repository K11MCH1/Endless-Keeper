/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_daynight.h
 *     Endless world: day and night, the day/night icon, and the heroes who break in by day.
 */
/******************************************************************************/
#ifndef DK_WORLD_DAYNIGHT_H
#define DK_WORLD_DAYNIGHT_H

#include "bflib_basics.h"
#include "globals.h"

#ifdef __cplusplus
extern "C" {
#endif

struct Thing;

/** Day number (1 = the first day) and whether it is day now; both follow from the game turn. */
long world_day_number(void);
/** The days a keeper's dungeon has lived (1 = its first day): the world's clock, counted from the day it began. */
long world_seat_day(PlayerNumber plyr_idx);
/** The keeper a day raid's hero raids (its invasion's), or -1 (not a raid hero, or its raid is over). */
PlayerNumber world_raid_hero_target(const struct Thing *thing);
/** A safe day (every third world day, and its night): no raids, no wild packs; the dial's text is green. */
TbBool world_safe_day(void);
/** A keeper's dungeon (re)starts: its days count from today. */
void world_daynight_seat_started(PlayerNumber plyr_idx);
void world_seatdays_reset(void);
size_t world_seatdays_save_size(void);
void world_seatdays_save(uint8_t *buf);
TbBool world_seatdays_load(const uint8_t *buf, size_t len);
TbBool world_is_day(void);
/** The turn the day now going began (its sunrise; at night, the sunrise before). */
GameTurn world_daylight_began(void);
/** A day and its night, in game turns. */
long world_day_turns(void);

/** Once per game turn in endless levels (from world_process_turn): day/night changes and the day's raids. */
void world_daynight_turn(void);
/** Between turns (world_after_turn): the dawn autosave the last turn asked for. */
void world_daynight_after_turn(void);
/** Clears what must not carry over into the next run. */
void world_daynight_level_end(void);

/** Is this one of the heroes of a day raid? (They show on the maps like tunnelling hero parties.) */
TbBool world_raid_hero(const struct Thing *thing);
/** Heroes are raiding this keeper now. */
TbBool world_raid_on(PlayerNumber plyr_idx);
/** Are any of a raid's heroes on the map for this player (going home after dawn too)? */
TbBool world_raid_present(PlayerNumber plyr_idx);
/** Is any of a raid's heroes for this player within this many slabs of its heart (the raid is at its dungeon)? */
TbBool world_raid_at_dungeon(PlayerNumber plyr_idx, int slabs);
/** A raid hero whose raid is over (after its third night) walks back to its landing and leaves; true when this one
 *  was seen to (the hero AI then leaves it alone). */
TbBool world_raid_hero_goes_home(struct Thing *thing);
/** Is this raid hero's raid going home (turned back at dawn, or its party's leader died)? Only asks. */
TbBool world_raid_hero_retreating(const struct Thing *thing);
/** The RDX1 extra of the world save: the day's owed first raid and the fleeing parties' clock. */
void world_raids_extra_reset(void);
size_t world_raids_extra_save_size(void);
void world_raids_extra_save(uint8_t *buf);
TbBool world_raids_extra_load(const uint8_t *buf, size_t len);
/** The THR1 extra of the world save: the threat budget's state per player (2026-11-18). */
void world_raids_threat_reset(void);
size_t world_raids_threat_save_size(void);
void world_raids_threat_save(uint8_t *buf);
TbBool world_raids_threat_load(const uint8_t *buf, size_t len);
/** A raid's leader (a raiding Tunneller at the head of its party) is led slab by slab: straight for the heart, round
 *  what it cannot dig, round and round a dungeon closed by its walls until it finds a hole. From the tunnelling
 *  state, every turn: 0 it is not led (the stock code goes on), 1 its state changed (it walks in), 2 it is led
 *  (its next slab is set when it stands on the last). */
short world_raid_leader_leg(struct Thing *creatng);
/** The same from the Tunneller's idle state: true when it was sent on its way (or walks in). */
TbBool world_raid_leader_send(struct Thing *creatng);
/** The same for a leader that went in on foot and has no way to the heart any more: true when it digs on. */
TbBool world_raid_leader_resume(struct Thing *creatng);
/** A creature died: when it led a raiding party, the rest of the party goes home at once (2026-11-11). */
void world_raid_creature_died(struct Thing *thing);
/** The raids going on (saved with the world, RDS1). */
size_t world_raids_save_size(void);
void world_raids_save(uint8_t *buf);
TbBool world_raids_load(const uint8_t *buf, size_t len);
void world_raids_reset(void);
/** Start again: the raid on that player (if any) goes home now. */
void world_raids_player_retreat(PlayerNumber plyr_idx);
/** A computer keeper's player slot is given back: its raids' records go (the next keeper there starts afresh). */
void world_raids_forget_player(PlayerNumber plyr_idx);
/** The Siege (every 10 days of a dungeon's own, 2026-12-09): what the dial shows a keeper - 1 the day before a Siege
 *  (its day flashes red and white), 2 a Siege's day (red and bold), 0 neither. Streamed to the players' own games. */
long world_assist_deadline(PlayerNumber p, GameTurn last_raid, int *risk);
double world_raid_budget(PlayerNumber p);
int world_siege_dial(PlayerNumber plyr_idx);
struct Event;
/** The Siege's notice (an information event the day before): its words. False: not that notice. */
TbBool world_siege_event_text(const struct Event *event, char *out, size_t len);

/** Draws the day/night icon in the top right corner (endless levels only; from the in-game UI). */
void world_daynight_draw(void);

/** The chunk manager: the chunks the day's raids keep loaded (retreating heroes' landings), as world slabs. */
void world_daynight_want_chunks(void (*want)(int64_t wx, int64_t wy, int r));

#ifdef __cplusplus
}
#endif
#endif
