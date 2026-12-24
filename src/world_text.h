/** @file world_text.h
 *     Endless Keeper text in the local player's game language.
 */
#ifndef DK_WORLD_TEXT_H
#define DK_WORLD_TEXT_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

/** For Endless UI strings only. Translate formats before inserting player data. */
const char *world_text(const char *english);

/** Exact, fixed Endless notices only. The server sends the original English line. */
const char *world_notice_text(const char *english);

/** Format only known game-generated notices, never player chat or input. */
const char *world_notice_display(const char *english, char *out, size_t size);

/* Allow a whole list of connected players in one field (send_notice in server_admin.c). */
#define WORLD_TEXT_FIELD 300
/** Split a complete English line into bounded fields. The pattern comes from the game. */
int world_text_fields(const char *line, const char *pattern, char fields[][WORLD_TEXT_FIELD], size_t capacity);

#ifdef __cplusplus
}
#endif
#endif
