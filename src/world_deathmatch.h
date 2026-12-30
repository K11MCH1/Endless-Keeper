/** @file world_deathmatch.h
 * Rules owned by a Deathmatch lobby. No process-wide match state.
 */
#ifndef DK_WORLD_DEATHMATCH_H
#define DK_WORLD_DEATHMATCH_H

#include "world_game_rules.h"
#include "world_dm_arena.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { DmMaxRealms = DmSeatLimit, DmMaxAI = DmMaxRealms - 1 };
enum DmStyle { DmS_Mixed, DmS_Aggressive, DmS_Defensive, DmS_Count };
enum DmOutcome { DmO_Invalid, DmO_Playing, DmO_Won, DmO_Lost, DmO_Draw };

struct DmRules {
    struct WorldGameRules world;
    TbBool fog_of_war;
    TbBool allow_alliances;
    TbBool allow_respawn;
};

struct DmSetup {
    struct DmRules rules;
    unsigned seed;
    uint16_t map_locks; /* Applied to the launch copy only. */
    int opponents;
    enum DmStyle style;
    uint8_t teams[DmMaxRealms]; /* zero means free for all */
};

/* Basic Library research in Deathmatch: the approved order, level 1 to 5. */
struct DmResearchInfo {
    uint8_t kind;        /* enum WgrItemKind */
    uint8_t level;       /* 1 to 5 */
    uint16_t points;     /* research points needed */
    uint16_t gold;       /* gold paid when the research starts */
    const char *name;    /* config code name */
};
enum { DmTierCount = 5, DmTierQuota = 3 };
struct DmTiers {
    int total[DmTierCount + 1], done[DmTierCount + 1];
};
int dm_tier_blocker(const struct DmTiers *tiers, int level);
int dm_tier_quota(const struct DmTiers *tiers, int level);
long dm_research_work(long raw);
struct Dungeon;
void dm_prioritize_research(struct Dungeon *d, int index);
int dm_research_count(void);
const struct DmResearchInfo *dm_research_at(int index);
const struct DmResearchInfo *dm_research_for(int kind, const char *name);

enum DmEvent { DmE_DayNight, DmE_Quakes, DmE_Seasons, DmE_Raids, DmE_Sieges, DmE_Bosses, DmE_Wild, DmE_Alarms, DmE_Count };
enum DmGeneralRule { DmFriendlyFire, DmAllowAssist, DmGeneralCount };
/* The low bits use DmEvent indices. Maps may restrict, never enable, a rule. */
enum DmMapLock {
    DmLockReveal = 1 << DmE_Count,
    DmLockFire = 1 << (DmE_Count+1),
    DmLockAssist = 1 << (DmE_Count+2)
};
/* NULL selects the live, replicated rules. */
TbBool dm_general_on(const struct WorldGameRules *rules, enum DmGeneralRule option);
void dm_set_general(struct WorldGameRules *rules, enum DmGeneralRule option, TbBool enabled);
TbBool dm_event_on(const struct WorldGameRules *rules, enum DmEvent event);
void dm_set_event(struct WorldGameRules *rules, enum DmEvent event, TbBool enabled);
TbBool dm_event_disabled(enum DmEvent event);
TbBool dm_event_vetoed(enum DmEvent event);
TbBool dm_default_off(const struct WgrItemInfo *it);
TbBool dm_item_fixed(int key);
TbBool dm_item_disabled(int key);
TbBool dm_workshop_on(const struct WorldGameRules *rules);
void dm_enforce_workshop(struct WorldGameRules *rules);

void dm_match_rules(const struct DmSetup *setup, struct WorldGameRules *rules);
int dm_live_realms(void);
const struct DmArena *dm_current_arena(void);
unsigned dm_eliminated(void);
void dm_record_eliminations(unsigned mask);

/* Live match state is carried by the world's existing rules snapshot. */
TbBool dm_match_active(void);
TbBool dm_classic_active(void);
TbBool dm_resources_shown(const struct WorldGameRules *rules);
void dm_set_resources_shown(struct WorldGameRules *rules, TbBool shown);
TbBool dm_rules_classic(const struct WorldGameRules *rules);
void dm_set_classic(struct WorldGameRules *rules, TbBool classic);
HitPoints dm_heart_regen(HitPoints hp, HitPoints top, GameTurn now, GameTurn damage_stamp);
enum DmOutcome dm_match_result(void);
void dm_match_finish(enum DmOutcome outcome);

void dm_setup_defaults(struct DmSetup *setup);
int dm_map_span(const struct DmSetup *setup);
TbBool dm_realms_hostile(const struct DmSetup *setup, int first, int second);
/* One bit per lobby seat. Only confirmed Heart destruction counts, never unloaded terrain. */
enum DmOutcome dm_outcome(const struct DmSetup *setup, int seat, unsigned destroyed_hearts);

#ifdef __cplusplus
}
#endif
#endif
