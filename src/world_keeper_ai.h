/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_keeper_ai.h
 *     Endless worlds: the enemy keepers' brain over KeeperFX's computer player (world_keeper_ai.c).
 */
/******************************************************************************/
#ifndef DK_WORLD_KEEPER_AI_H
#define DK_WORLD_KEEPER_AI_H

#include "bflib_basics.h"
#include "globals.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Each turn of an endless world (the simulation): awake computer keepers think now and then. */
void world_keeper_ai_turn(void);
/** Heart usable for planning, or INVALID_THING if unknown to the observing keeper. */
const struct Thing *world_keeper_ai_known_heart(PlayerNumber observer, PlayerNumber owner);
/** KeeperFX's attack plans ask before they march: true when this keeper's brain allows an assault on the victim now
 *  (always true outside endless worlds and for human keepers' assistants). */
TbBool world_keeper_ai_may_attack(PlayerNumber plyr_idx, PlayerNumber victim);
/** A keeper wakes after being left alone so many world days: what it did meanwhile. */
void world_keeper_ai_woke(PlayerNumber plyr_idx, long days_alone);
/** Its personality's name ("the Warlord"), "" before it first thinks. */
const char *world_keeper_ai_personality_name(PlayerNumber plyr_idx);
/** The gold the endgame-size room a rival pair's keeper wants still costs (0: none wanted; world_rivals.c tops it up). */
long world_keeper_ai_room_gold(PlayerNumber plyr_idx);

/* The economy and the Imps (2026-11-30): hooks in KeeperFX's own code; each is true / false as stock for any keeper
   the brain does not run (humans, normal levels without KFX_KAI_CLASSIC, KFX_KAI_ECO=0). */
/** May its Imps take this job (spdigger_stack.c: every job of the Imps' list)? task_type: enum SpDiggerTaskType. */
TbBool world_keeper_ai_imp_job_ok(PlayerNumber plyr_idx, MapSubtlCoord stl_x, MapSubtlCoord stl_y, int task_type);
/** May its Imps convert or claim this slab (player_can_claim_slab, the path claimed beside its ground)? */
TbBool world_keeper_ai_may_take_slab(PlayerNumber plyr_idx, MapSlabCoord slb_x, MapSlabCoord slb_y);
/** It forces no creature to work (KeeperFX's moves of creatures to rooms are off) and sacrifices no Imp. */
TbBool world_keeper_ai_lets_creatures_be(PlayerNumber plyr_idx);
/** The player's Defensive assistant makes only its own calls (a Call To Arms on a breach or an attack on the Heart; while
 *  it has no Call To Arms, fighters dropped at the attacked Heart): true when this drop (call_to_arms false) or Call To
 *  Arms is held back. KeeperFX's own drop and Call To Arms tasks ask. */
TbBool world_keeper_ai_assist_holds_back(PlayerNumber plyr_idx, TbBool call_to_arms);
/** Is this the player's computer assistant in an endless world (it sacrifices no Imp; its gold digs give up in time)? */
TbBool world_keeper_ai_is_assistant(PlayerNumber plyr_idx);
/** A computer keeper's defend drop: false when it is in its own Prison or Torture Chamber (none made); one in its Barracks
 *  is moved to its floor beside it. */
TbBool world_keeper_ai_defend_spot(PlayerNumber plyr_idx, struct Coord3d *pos);
/** A computer keeper's drop of its own creature: a spot in its own Prison, Torture Chamber or Barracks moves to its floor
 *  within 6 slabs. */
void world_keeper_ai_drop_spot(PlayerNumber plyr_idx, struct Coord3d *pos);
/** An enemy keeper's Treasuries at their cap (25 slabs + 5 a level, more only while it can't hold the gold it needs);
 *  the gold it needs (three paydays, a minute of training). */
TbBool world_keeper_ai_treasury_capped(PlayerNumber plyr_idx);
long world_keeper_ai_gold_need(PlayerNumber plyr_idx);
/** Does its treasury allow an attack (KeeperFX's quick attack asks)? */
TbBool world_keeper_ai_economy_allows_attack(PlayerNumber plyr_idx);
/** A player's research waits for room in a Library for its book (room_library.c): noted for its keeper's brain (another
 *  Library); true: say so in the log (in a world once in 5 minutes, it said so every turn). */
TbBool world_keeper_ai_research_waits(PlayerNumber plyr_idx);
TbBool world_keeper_ai_trace(void);
/** KeeperFX's dig to a portal planned from a room it is building (player_compprocs.c): true in a world when the portal
 *  fails the test it has from its rooms (its owner, its can't-reach mark), so it is skipped there too. */
struct Room;
TbBool world_keeper_ai_entrance_skip(PlayerNumber plyr_idx, const struct Room *entroom, PlayerNumber from_plyr_idx);
/** A creature died (kill_creature): its Imps' deaths are counted and logged. */
struct Thing;
void world_keeper_ai_creature_died(const struct Thing *creatng, const struct Thing *killertng, PlayerNumber killer_plyr_idx);

/* The Pentagram for enemy keepers (2026-12-01): the same web and XP as a human's, spent by its personality. */
/** Does this seat's keeper earn Pentagram XP as a computer keeper (a world keeper's seat in an endless world)? */
TbBool world_keeper_ai_earns_xp(PlayerNumber plyr_idx);
/** world_stream.c: a world keeper took seat plyr_idx (keeper record k) / gives it back: its XP and web go with it. */
void world_keeper_ai_slot_taken(PlayerNumber plyr_idx, int k);
void world_keeper_ai_slot_released(PlayerNumber plyr_idx, int k);
void world_keeper_ai_xp_reset(void);
/* Its growth (meeting day, grants, the random points; world extra KGR1) */
void world_keeper_ai_growth_reset(void);
size_t world_keeper_ai_growth_save_size(void);
void world_keeper_ai_growth_save(uint8_t *buf);
TbBool world_keeper_ai_growth_load(const uint8_t *buf, size_t len);
size_t world_keeper_ai_xp_save_size(void);
void world_keeper_ai_xp_save(uint8_t *buf);
TbBool world_keeper_ai_xp_load(const uint8_t *buf, size_t len);

void world_keeper_ai_reset(void);
size_t world_keeper_ai_save_size(void);
void world_keeper_ai_save(uint8_t *buf);
TbBool world_keeper_ai_load(const uint8_t *buf, size_t len);

#ifdef __cplusplus
}
#endif
#endif
