/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_hand_predict.h
 *     A joined game: the Hand picks up and drops creatures at once on the player's own screen.
 * @par Purpose:
 *     On a thin client a pick-up or a drop waited for the server: the input's trip there, the stock three-turn grab,
 *     the state's trip back and the client's turn buffer (the user, 2026-12-06: "There is a pickup creature delay and
 *     a drop creature delay"). This machine now shows the result as soon as it sends the input: a picked creature
 *     leaves the floor and hangs in the Hand, a dropped one leaves the Hand and stands where it was dropped. These are
 *     only pictures (the game's own state is never changed outside a frame's drawing): as soon as the server's state shows the
 *     creature in the Hand (or out of it), or after HP_TIMEOUT_MS if it never does (a refused pick or drop), the real
 *     state is drawn again. Nothing changes on a server, in single player or in a replay.
 */
/******************************************************************************/
#ifndef DK_WORLD_HAND_PREDICT_H
#define DK_WORLD_HAND_PREDICT_H

#include "bflib_basics.h"
#include "globals.h"

#ifdef __cplusplus
extern "C" {
#endif

struct Thing;
struct Packet;

#define WORLD_HAND_PREDICT_MAX 16
/** A predicted pick-up: the Hand's grab is drawn this long before the creature hangs in it (single player: the grab
 *  instance's 3 turns and the turn the Hand takes to change to holding). */
#define WORLD_HAND_PREDICT_GRAB_MS 200

/** net_state.c: this machine's input is about to go to the server (a thin client): start what it will do. Also runs the
 *  test switch KFX_HANDPREDICT_TEST (which may add a pick or a drop to the packet). */
void world_hand_predict_input(struct Packet *pckt);
/** The thing was just picked up here and the server hasn't confirmed it: it is not drawn on the map (nor pointed at). */
TbBool world_hand_predict_hidden(const struct Thing *thing);
/** The Hand as this machine predicts it: false when nothing is pending (draw the real Hand); else *held is what hangs
 *  in it (a just-picked creature, the next thing held, or NULL for an empty Hand), drawn with the sprite *anim_sprite
 *  at *frame, and *age_ms is how long ago the newest pick or drop was. */
TbBool world_hand_predict_hand(struct Thing **held, long *anim_sprite, long *frame, long *age_ms);
/** For the map's drawing: the just-dropped creatures put where they were dropped (the real things, which are in the
 *  Hand and not drawn on this machine until the server has them out): how many, at most `max`. Their state is put
 *  back by world_hand_predict_ghosts_end, which must follow in the same frame (after the drawing list is drawn). */
int world_hand_predict_ghosts_begin(struct Thing **out, int max);
void world_hand_predict_ghosts_end(void);
/** A game starts or ends: nothing pending. */
void world_hand_predict_reset(void);
/** Each frame after input(): test switch KFX_HANDPREDICT_MOUSETEST (the mouse picks up and drops an Imp by itself). */
void world_hand_predict_mouse_test(void);

#ifdef __cplusplus
}
#endif
#endif
