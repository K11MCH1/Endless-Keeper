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
    uint8_t colour_seed;
    uint8_t colours[DmMaxRealms][3];
};

void dm_match_rules(const struct DmSetup *setup, struct WorldGameRules *rules);
int dm_live_realms(void);
TbBool dm_capital_pin(int seat, MapSlabCoord *x, MapSlabCoord *y);
int dm_live_colour_seed(void);
unsigned dm_eliminated(void);
void dm_record_eliminations(unsigned mask);

/* Live match state is carried by the world's existing rules snapshot. */
TbBool dm_match_active(void);
enum DmOutcome dm_match_result(void);
void dm_match_finish(enum DmOutcome outcome);

void dm_setup_defaults(struct DmSetup *setup);
int dm_map_span(const struct DmSetup *setup);
TbBool dm_realms_hostile(const struct DmSetup *setup, int first, int second);
/* One bit per lobby seat. Only confirmed Heart destruction counts, never unloaded terrain. */
enum DmOutcome dm_outcome(const struct DmSetup *setup, int seat, uint8_t destroyed_hearts);

#ifdef __cplusplus
}
#endif
#endif
