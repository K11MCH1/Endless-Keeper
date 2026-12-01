/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_aih.h
 *     Endless worlds: the AI harness's metric lines (world_aih.c; test switch KFX_AIH=n).
 */
/******************************************************************************/
#ifndef DK_WORLD_AIH_H
#define DK_WORLD_AIH_H

#ifdef __cplusplus
extern "C" {
#endif

/** Each world turn: with KFX_AIH=n, one "AIH ..." line a human seat every n turns. */
void world_aih_turn(void);

#ifdef __cplusplus
}
#endif
#endif
