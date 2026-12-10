/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file ek_android_process.h
 *     Endless Keeper on Android: the game's second process (2026-12-10).
 * @par Purpose:
 *     SDL has no processes on Android, so the built-in server (builtin_server.c) and the main menu's live background
 *     (front_scenery.c) start theirs through these, which take the same properties SDL's calls take; included after
 *     SDL, they stand in for SDL's own names there. The program they start is android/kfxhost.c (libkfxhost.so in the
 *     app's native library folder): the engine without a window, given the game's folders (KFX_ANDROID_PREFDIR,
 *     KFX_ANDROID_ENGINE).
 */
/******************************************************************************/
#ifndef EK_ANDROID_PROCESS_H
#define EK_ANDROID_PROCESS_H

#ifdef __ANDROID__
#include <stdbool.h>
#include <stddef.h>
#include <SDL3/SDL.h>

#ifdef __cplusplus
extern "C" {
#endif

/** The windowless engine's program (the app's libkfxhost.so); false if it isn't there. */
bool ek_android_host_exe(char *buf, size_t len);

SDL_Process *ek_android_create_process(SDL_PropertiesID props);
bool ek_android_wait_process(SDL_Process *process, bool block, int *exitcode);
bool ek_android_kill_process(SDL_Process *process, bool force);
void ek_android_destroy_process(SDL_Process *process);
SDL_PropertiesID ek_android_process_properties(SDL_Process *process);

#ifdef __cplusplus
}
#endif

#define SDL_CreateProcessWithProperties ek_android_create_process
#define SDL_WaitProcess ek_android_wait_process
#define SDL_KillProcess ek_android_kill_process
#define SDL_DestroyProcess ek_android_destroy_process
#define SDL_GetProcessProperties ek_android_process_properties

#endif /* __ANDROID__ */
#endif
