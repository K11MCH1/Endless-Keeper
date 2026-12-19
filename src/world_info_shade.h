/** @file world_info_shade.h
 *     Local F3 performance and world information.
 */
#ifndef WORLD_INFO_SHADE_H
#define WORLD_INFO_SHADE_H
#ifdef __cplusplus
extern "C" {
#endif

void world_info_shade_toggle(void);
void world_info_shade_draw(void);
void world_info_shade_reset(void);
int world_info_shade_height(void);

#ifdef __cplusplus
}
#endif
#endif
