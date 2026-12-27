/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file builtin_server.h
 *     Endless Keeper, Option B (2026-12-07): single player as a built-in server.
 * @par Purpose:
 *     With the switch on (keeperfx.cfg BUILTIN_SERVER=ON, test switch KFX_BUILTIN_SERVER=1), Endless Mode's single
 *     player runs its world in a second copy of the game, started hidden (`-builtin`), and joins it on this computer
 *     like any joined player: every game takes the multiplayer path. The two copies can't share one process: the
 *     game's state is global. On by default since 2026-12-07; off (BUILTIN_SERVER=OFF, the fallback), and always on
 *     Android, single player runs its world inside the game as before.
 *     Plan: tools/keeperfx-engine-patch/SP-MP-LAYERS.md (the user's dev notes).
 */
/******************************************************************************/
#ifndef BUILTIN_SERVER_H
#define BUILTIN_SERVER_H

#include "bflib_basics.h"

#ifdef __cplusplus
extern "C" {
#endif

/** keeperfx.cfg BUILTIN_SERVER (the test switch KFX_BUILTIN_SERVER overrides it) */
extern TbBool builtin_server_cfg;

/* ---- the game (the player's side) ---- */
/** Single player's Endless worlds go through a built-in server (the switch; never on Android). */
TbBool builtin_server_wanted(void);
/** Starts the built-in server: a new world with the seed (load_slot -1), or the save in load_slot. The game then
 *  waits on the Endless menu (builtin_server_frontend_tick) and joins the world when the server is ready. */
TbBool builtin_server_start(const char *seed, int load_slot);
/** Each frontend frame on the Endless menu: the start's progress; joins when the server is ready, says why it
 *  failed otherwise. True while a start is under way (the menu shows "Starting the world"). */
TbBool builtin_server_frontend_tick(void);
/** A start is under way (the Endless menu says "Starting the world"). */
TbBool builtin_server_starting(void);
/** This game left its built-in server's world (Quit, or the connection ended): the server saves and stops. */
void builtin_server_left(const char *why);
/** The built-in server of this game is running (started, not ended). */
TbBool builtin_server_running(void);
/** Waits up to ms for the built-in server to end (it saves when its owner leaves), then ends it. */
void builtin_server_wait_end(unsigned long ms);
/** This game plays a world of its own built-in server (joined to it). */
TbBool builtin_server_playing(void);

/* ---- the built-in server itself (-builtin) ---- */
/** -builtin <ready file>: this run is a built-in server. */
void builtin_server_child_configure(const char *ready_file);
/** This run is a built-in server (implies a dedicated server). */
TbBool builtin_server_child(void);
/** How far it is (its share done now and at its next step, 0..1, and what it does: enum WorldLoadingWhat): written
 *  next to the ready file for its game's loading screen (world_loading.c, 2026-12-09). */
void builtin_server_child_progress(float at, float next, int what);
/** The network is up: tells the game the port (the ready file). */
void builtin_server_child_ready(unsigned short port);
/** The first player to join a built-in server is its owner. */
void builtin_server_child_user_joined(int user);
/** The owner's network user, or -1. */
int builtin_server_owner_user(void);
/** D9, the direct path: the game sends its input once a turn when its turn is due and its built-in server runs that
 *  turn as soon as the input has come (KFX_BUILTIN_DIRECT=0: the server's own clock) */
TbBool builtin_server_direct(void);
TbBool builtin_server_child_batches(void);
long double builtin_server_direct_lead(void);
TbBool builtin_server_direct_holds_input(void);
/** test switch KFX_BUILTIN_DIRECTLOG: whether to log this line of the direct path (counts it) */
TbBool builtin_server_direct_log_on(void);
TbBool builtin_server_direct_input_due(TbClockMSec now);
void builtin_server_direct_input_sent(TbClockMSec now);
void builtin_server_direct_turn_came(void);
/** the built-in server: its turn clock follows its owner's inputs (the direct path; each loop, before the turn) */
void builtin_server_child_clock(void);
void builtin_server_test_frame(void);
/* B2: a thin-client server's pause, told to its players (the server's side; the game's: the notice, kept over the
   streamed flags after each turn, forgotten at a level's start) */
/* Clock for the Last Eclipse freeze. No simulation turns pass during it. */
#define LION_END_MS 55500
unsigned long lion_scene_ms(void);
TbBool lion_scene_hold(void);
void builtin_server_pause_changed(TbBool paused);
TbBool builtin_server_pause_notice(const char *notice);
void builtin_server_pause_keep(void);
void builtin_server_pause_reset(void); /* test hook KFX_BUILTIN_TEST (B2: speed and pause) */
/* D39: a message game logic added on the built-in server, for its owner's machine; and that machine's side of it */
void builtin_server_child_message(char type, short idx, short target, unsigned long timeout, const char *text);
/* around this machine's presentation code (local_ui, world_local_turn): its messages are not game logic's (D39) */
void builtin_server_local_code(TbBool on);
TbBool builtin_server_message_notice(const char *notice);
/* D55: the game's Save under its built-in server. The game asks (true: asked; false: not under a built-in server, so it
   saves itself); the server saves for its owner (true: the line was a save request, not chat); the game takes the
   answer (true: it was one) */
TbBool builtin_server_save_ask(int slot, const char *name);
void builtin_server_background(void);
TbBool builtin_server_save_request(int user, const char *message);
TbBool builtin_server_save_notice(const char *notice);
/* Online (2026-12-07): the pause menu's toggle (world_online.c). The owner's game asks (on: with the world's name for
   the World List; true: asked), and reads the state: 0 off, 1 asked on, 2 on, 3 asked off; the server takes the ask
   (true: the line was one, not chat) and goes online or offline at its next turn; the game takes the answers (the new
   port, the state; true: it was one). builtin_server_online: the server is online now. */
TbBool builtin_server_online_ask(TbBool on, const char *name);
/** The owner's game: the password new players log in with ("": anyone may join). */
TbBool builtin_server_password_ask(const char *password);
TbBool builtin_server_open_command(const char *text);
int builtin_server_online_state(void);
TbBool builtin_server_online_notice(const char *notice);
TbBool builtin_server_online_request(int user, const char *message);
TbBool builtin_server_online(void);
/** The owner left, or the game that started it is gone: the server saves and stops. Each turn on the server. */
void builtin_server_child_turn(void);
/** A loaded single-player save: its own keeper, which the owner takes back (not a new joiner's start). */
void builtin_server_child_save_loaded(int save_player);
/** The owner's seat to take back (a loaded single-player save's keeper), or -1. */
int builtin_server_owner_seat(void);

#ifdef __cplusplus
}
#endif
#endif
