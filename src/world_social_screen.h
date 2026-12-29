/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_social_screen.h
 *     Endless worlds: the Social screen (the Keeper panel's Social tab opens it; see world_social_screen.c).
 */
/******************************************************************************/
#ifndef DK_WORLD_SOCIAL_SCREEN_H
#define DK_WORLD_SOCIAL_SCREEN_H

#include "bflib_basics.h"

#ifdef __cplusplus
extern "C" {
#endif

TbBool world_social_screen_open(void);
/** Touch: the list's scroll bar at the point: a finger there drags it. */
TbBool world_social_screen_bar_at(long x, long y);
void world_social_screen_show(void);
void world_social_screen_invite(void);
void world_social_view_heart(int seat);
TbBool world_coop_prompt_open(void);
void world_social_screen_close(void);
/** Each frame (GameUI, over everything but a player's Profile and the pointer). */
void world_social_screen_draw(void);
/** The input loop, after the Pentagram's: true while it is open (it takes everything but a Profile over it). */
TbBool world_social_screen_inputs(void);
/** Each turn on this machine (its test switch; it closes when the view leaves the dungeon). */
void world_social_screen_turn(void);

#ifdef __cplusplus
}
#endif
#endif
