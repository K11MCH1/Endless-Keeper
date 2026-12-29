/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_ruletest.h
 *     Endless world: rule tests - what each system promises the player, checked in a played world (2026-12-09).
 * @par Purpose:
 *     The parity suite compares how single player and a joined game feel; it never checks game rules, so systems broke
 *     unseen when something else changed (raids and Wild Packs when single player moved onto its built-in server). A
 *     rule test plays one scenario (test switch KFX_RULETEST=<name>) in single player as players have it: the game
 *     joined to its built-in server, which gets the same switch through KFX_BUILTIN_SERVER_ENV. The machine that plays
 *     the world sets the scene and checks the rules from outside the system (the creatures there, their owners, power
 *     and places; what the player's own game holds), so a test says what the player gets, not how a system works.
 *     Lines in the logs: "RULE <scenario>.<check> PASS|FAIL <detail>", "RULE <scenario> DONE (<machine>)" and
 *     "RULEVAL <scenario>.<name> <value>" (a value the runner compares between the two machines).
 *     Runner: tools/test-suite/run_rules.ps1 (the scenarios' switches and expected checks are listed there too).
 */
/******************************************************************************/
#ifndef DK_WORLD_RULETEST_H
#define DK_WORLD_RULETEST_H

#include "bflib_basics.h"
#include "globals.h"

#ifdef __cplusplus
extern "C" {
#endif

struct Thing;

enum RtSiegeFault { RtSiege_None, RtSiege_Away, RtSiege_Read, RtSiege_Ground, RtSiege_Zero, RtSiege_Partial };
enum RtSiegeFault world_ruletest_siege_fault(PlayerNumber p);

/** Is a rule test running on this machine (KFX_RULETEST)? */
TbBool world_ruletest_on(void);
void world_ruletest_allied_hand(PlayerNumber owner, int x, int y, long size, const unsigned char *remap,
    TbBool held, int count, int icons, int cell);
/** The machine that plays the world, each world turn (world_process_turn, after the world's systems). */
void world_ruletest_server_turn(void);
/** A joined game (single player's game on its built-in server), each turn (world_client_turn). */
void world_ruletest_client_turn(void);
/** A wild creature was just made by the Wild Packs (world_wild.c wild_spawn): a roaming pack's member, its Beetles, a
 *  burrow's pack. */
void world_ruletest_wild_spawned(const struct Thing *thing);
/** The built-in server wrote its owner's save (builtin_server_save_request): what the save holds, for the next run. */
void world_ruletest_saved(int slot, TbBool ok);
/** An autosave of the world is being written (world_menu.c; on a background thread too, its state taken now). */
void world_ruletest_autosave(int slot, const char *why);
/** A saved world was read (world_stream.c, as the save's world extras are read). */
void world_ruletest_after_load(void);

#ifdef __cplusplus
}
#endif
#endif
