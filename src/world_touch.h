/* Endless Keeper: local touch controls in dungeon view. */
#ifndef WORLD_TOUCH_H
#define WORLD_TOUCH_H
#include "bflib_basics.h"
#ifdef __cplusplus
extern "C" {
#endif
TbBool world_touch_enabled(void);
void world_touch_slap_draw(TbBool unobstructed);
TbBool world_touch_slap_inputs(void);
TbBool world_touch_slap_active(void);
#ifdef __cplusplus
}
#endif
#endif
