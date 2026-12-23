/** @file world_info_shade.h
 *     Local F3 performance and world information.
 */
#ifndef WORLD_INFO_SHADE_H
#define WORLD_INFO_SHADE_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

void world_info_shade_keys(void);
void world_info_turn(int64_t ns);
void world_info_scene(int64_t terrain, int64_t submit, int64_t effects);
void world_info_gate(int64_t ns, int busy, int capped);
void world_info_poll(int64_t ns);
void world_info_ui(int64_t ns);
void world_info_frame(int64_t end, int64_t draw, int64_t present);
int world_info_offenders_height(void);
void world_info_shade_draw(void);
void world_info_shade_reset(void);
int world_info_shade_height(void);

#ifdef __cplusplus
}
#endif
#endif
