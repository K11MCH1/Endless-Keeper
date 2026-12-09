/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_rules.h
 *     Endless Keeper: the world's rule set, single player's or multiplayer's (2026-12-07).
 * @par Purpose:
 *     One program plays single player and multiplayer. Where multiplayer has rules of its own (docs/sp-mp-differences.md,
 *     the rows marked "intended", "rule"), game logic asks here, never the network state: a shared world (a dedicated
 *     server, a hosted world, a lockstep game, a replay of one) plays by multiplayer's rules; a world of one keeper
 *     (single player, run on the player's own machine or through its built-in server, builtin_server.c) by single
 *     player's. The machine that runs the world decides; a joined machine reads what its server decided, streamed with
 *     the game's state, so the screen code is the same in both modes.
 */
/******************************************************************************/
#ifndef DK_WORLD_RULES_H
#define DK_WORLD_RULES_H

#include "bflib_basics.h"
#include "globals.h"

#ifdef __cplusplus
extern "C" {
#endif

/** game.operation_flags: the rule set as the world's machine decided it (streamed to joined players) */
#define GOF_RulesSet    0x20 /**< the bit below is the world's machine's (set by world_rules_turn) */
#define GOF_SharedWorld 0x40 /**< a shared world: multiplayer's rules */
#define GOF_WorldMods   0x10 /**< the world's machine loaded its level with the mods (mods/load_order.cfg; 2026-12-08) */

/** The level's configs and sprites are about to load: note whether with the mods (world_rule_mods), and on the world's
 *  machine mark it in GOF_WorldMods for joined players */
void world_rules_level_loading(void);
/** A joined machine has its world's state (a keyframe): it checks it loaded the level the way its world did */
void world_rules_keyframe(void);
/** This machine left its network world: the rules its server sent no longer hold */
void world_rules_leave(void);
/** The world's machine: its level was loaded with the mods (told to joiners in the login reply, net_lobby.c) */
TbBool world_rules_level_mods(void);
/** A joining machine, at its server's login reply: 1 the server's level is loaded with the mods, 0 without, -1 it didn't
 *  say (a player's login or an older server). The level then loads as the server's did (world_rule_mods). */
void world_rules_joined_login(int mods);

/** Is this world shared (multiplayer's rules), not one keeper's (single player's)? */
TbBool world_rules_shared(void);

/* The rules multiplayer has of its own, each named for what it decides (the D-row in docs/sp-mp-differences.md). Every
   one is world_rules_shared() today; a server rule file could set them one by one later. */
TbBool world_rule_chat_box(void);           /**< D1 D8: chat and world notices in the chat box with names (else the message line) */
TbBool world_rule_chat_limits(void);        /**< D3: a burst of chat lines, then one every 2 s */
TbBool world_rule_solo_commands(void);      /**< D5: the single-player console commands (pause, step, game.save, ...) */
TbBool world_rule_seats(void);              /**< D6 D59: seats for other players, "!delete dungeon" */
TbBool world_rule_replay_chat(void);        /**< D7: a replay records chat text (multiplayer: "!" commands only) */
TbBool world_rule_heart_zoom_skippable(void); /**< D21: SKIP_HEART_ZOOM is honoured */
TbBool world_rule_focus_freeze(void);       /**< D53: the world stops while the window has no focus (FREEZE_GAME_ON_FOCUS_LOST) */
TbBool world_rule_finish_level(void);       /**< D57: the keeper finishes, wins or loses the level by itself (multiplayer: the host decides) */
TbBool world_rule_seat_keeper_numbers(void); /**< D63: the world's keepers leave players 1-3 to seats */
TbBool world_rule_boss_team_capped(void);   /**< D64: a World Boss team of 5 (single player: any number) */
TbBool world_rule_mods(void);               /**< D67: loaded mods are used */
TbBool world_rule_roles(void);              /**< D62: server roles (chat permission, mute, role "!" commands, "/" server commands) */
TbBool world_rule_keeper_runs_world(void);  /**< D41 D51: the world's own keeper pauses it, ends a pause, sets its speed and lights and
                                                 may do everything (single player; under Option B its built-in server's owner) */
TbBool world_rule_all_taunts(void);         /**< D36: every computer keeper's attack taunt is heard (multiplayer: the attacked keeper's) */
TbBool world_rule_solo_cheats(void);        /**< D68: the cheat box's single-player options (Edit heart health) */
TbBool world_rule_stock_multiplayer(void);  /**< D71: stock KeeperFX's multiplayer rules (Lua os.time off, the script runs on after
                                                 victory, no objective again after the end, the score, no_explore, COMBAT) */

/** The world's machine: the rule set into the game's state (each turn and at a level's start; a joined machine's own
 *  guess until its server's comes: its own built-in server's world is one keeper's, any other server's shared) */
void world_rules_turn(void);
void world_rules_level_start(void);

#ifdef __cplusplus
}
#endif
#endif
