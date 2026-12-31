/* Endless Keeper: local touch controls in dungeon view. */
#ifndef WORLD_TOUCH_H
#define WORLD_TOUCH_H
#include "bflib_basics.h"
#ifdef __cplusplus
extern "C" {
#endif
TbBool world_touch_enabled(void);
int world_touch_column_width(void);
int world_touch_dial_units(int units);
int world_touch_tip_edge(void);
void world_touch_draw(TbBool unobstructed);
TbBool world_touch_inputs(void);
TbBool world_touch_finish_pressed(void);
void world_touch_test_finish(void);
TbBool world_touch_over(long x, long y);
TbBool world_touch_slap_active(void);
#ifdef __cplusplus
}
#endif
#endif
