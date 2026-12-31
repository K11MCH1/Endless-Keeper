/** @file player_portrait.h
 * Local portrait for the player profile. Independent of a world's Keeper record.
 */
#ifndef DK_PLAYER_PORTRAIT_H
#define DK_PLAYER_PORTRAIT_H

#include "bflib_basics.h"
#include <stdint.h>

enum { PortraitCreatures = 30 };
struct PortraitCrop {
    float zoom, x, y; /* offsets as fractions of the crop diameter, in screen axes */
    uint8_t turns, mirror;
    uint8_t reserved[2];
};

struct Portrait;
const struct Portrait *portrait_current(void);
struct Portrait *portrait_creature(int index);
struct Portrait *portrait_open(const char *path);
struct Portrait *portrait_copy_current(void);
void portrait_release(struct Portrait *p);
TbBool portrait_apply(struct Portrait *p); /* takes ownership only on success */
int portrait_index(const struct Portrait *p); /* -1 for imported pictures */
int portrait_frames(const struct Portrait *p, uint32_t *period);
uint32_t portrait_frame_delay(const struct Portrait *p, int frame);
int portrait_frame_at(const struct Portrait *p, uint32_t time_ms);
int portrait_frame(const struct Portrait *p);
struct PortraitCrop *portrait_crop(struct Portrait *p);
void portrait_clamp(struct Portrait *p);
void portrait_pixels(const struct Portrait *p, int frame, uint8_t *rgba, int side);

#endif
