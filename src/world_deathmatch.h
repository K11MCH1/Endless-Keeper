/** @file world_deathmatch.h
 * Rules owned by a Deathmatch lobby. No process-wide match state.
 */
#ifndef DK_WORLD_DEATHMATCH_H
#define DK_WORLD_DEATHMATCH_H

#include "world_game_rules.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { DmMaxRealms = 8, DmMaxAI = DmMaxRealms - 1 };
enum DmStyle { DmS_Mixed, DmS_Aggressive, DmS_Defensive, DmS_Count };
enum DmSize { DmZ_Compact, DmZ_Medium, DmZ_Large, DmZ_Count };
enum DmOutcome { DmO_Invalid, DmO_Playing, DmO_Won, DmO_Lost, DmO_Draw };

struct DmRules {
    struct WorldGameRules world;
    TbBool fog_of_war;
    TbBool show_capitals;
    TbBool allow_alliances;
    TbBool allow_respawn;
};

struct DmSetup {
    struct DmRules rules;
    unsigned seed;
    int opponents;
    enum DmStyle style;
    enum DmSize size;
    uint8_t colours[DmMaxRealms][3];
};

/* Live duel state is carried by the world's existing rules snapshot. */
TbBool dm_duel_active(void);
enum DmOutcome dm_duel_result(void);
void dm_duel_finish(enum DmOutcome outcome);

void dm_setup_defaults(struct DmSetup *setup);
int dm_map_span(const struct DmSetup *setup);
TbBool dm_realms_hostile(const struct DmSetup *setup, int first, int second);
/* One bit per lobby seat. Only confirmed Heart destruction counts, never unloaded terrain. */
enum DmOutcome dm_outcome(const struct DmSetup *setup, int seat, uint8_t destroyed_hearts);

#ifdef __cplusplus
}
#endif
#endif
