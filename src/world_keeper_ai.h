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
/** Its Training Room closed by its treasury: nobody trains, trainees leave, nobody is angry for being untrained. */
TbBool world_keeper_ai_training_closed(PlayerNumber plyr_idx);
/** It forces no creature to work (KeeperFX's moves of creatures to rooms are off) and sacrifices no Imp. */
TbBool world_keeper_ai_lets_creatures_be(PlayerNumber plyr_idx);
/** May KeeperFX's room processes build (or grow) a room of this kind now? */
TbBool world_keeper_ai_may_build_room(PlayerNumber plyr_idx, RoomKind rkind);
/** The player's Defensive assistant drops no creature and calls to arms only on a breach (its own call): true when this
 *  drop (call_to_arms false) or Call To Arms is held back. KeeperFX's own drop and Call To Arms tasks ask. */
TbBool world_keeper_ai_assist_holds_back(PlayerNumber plyr_idx, TbBool call_to_arms);
/** Does the brain lay out this keeper's rooms itself (world_layout.c)? KeeperFX's room building and expanding ask. */
TbBool world_keeper_ai_layout_builds(PlayerNumber plyr_idx);
/** Does its treasury allow an attack (KeeperFX's quick attack asks)? */
TbBool world_keeper_ai_economy_allows_attack(PlayerNumber plyr_idx);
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
