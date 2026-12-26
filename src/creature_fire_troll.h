/******************************************************************************/
// Endless Keeper: Fire Troll lava-submerge, rising, rock-throw, and roaming logic.
/******************************************************************************/
#ifndef DK_CREATURE_FIRE_TROLL_H
#define DK_CREATURE_FIRE_TROLL_H

#include "bflib_basics.h"
#include "globals.h"

#ifdef __cplusplus
extern "C" {
#endif

struct Thing;
struct CreatureControl;

enum FireTrollMode {
    FTMode_Surface = 0,    /* Mode 1: walking/fighting out of lava (no rock) */
    FTMode_Rock = 1,       /* Mode 2: holding glowing molten rock */
    FTMode_Submerged = 2,  /* Mode 3: submerged in lava (invisible to other creatures) */
    FTMode_Rising = 3,     /* 2.5s (50-turn) LavaRise before combat */
    FTMode_Submerging = 4, /* reverse the rise over 50 turns */
    FTMode_Grabbing   = 5, /* collect a rock over 20 turns */
};

TbBool fire_troll_is_model(long model);
TbBool fire_troll_is_submerged(const struct Thing *thing);
TbBool fire_troll_is_hidden(const struct Thing *thing);
void fire_troll_submerge_at_once(struct Thing *thing);
int32_t fire_troll_anim(const struct Thing *thing, unsigned short seq_idx);
TbBool fire_troll_transition_anim(const struct Thing *thing, unsigned short *gfx, long *speed);
int fire_troll_transition_frame(const struct Thing *thing, int max_frames);
void fire_troll_after_move(struct Thing *thing);
TbBool fire_troll_busy(const struct Thing *thing, const struct CreatureControl *ctrl);
TbBool fire_troll_rock_instance(const struct Thing *thing, CrInstance inst);
TbBool fire_troll_release_rock(struct Thing *thing, struct CreatureControl *ctrl);
void fire_troll_test_turn(void);

#ifdef __cplusplus
}
#endif
#endif
