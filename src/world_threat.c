/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_threat.c
 *     Endless world: how strong a keeper's army is, for sizing raids and wild packs (see world_threat.h).
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_threat.h"
#include "world_keepsake.h"
#include "thing_stats.h"

#include <stdlib.h>
#include <string.h>

#include "game_legacy.h"
#include "dungeon_data.h"
#include "thing_data.h"
#include "creature_control.h"
#include "config_creature.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif
/******************************************************************************/
#define THREAT_FULL 10          /* the strongest creatures counted in full; the rest at a quarter */
#define THREAT_REST_SHARE 0.25
#define THREAT_MAX_COUNTED 1024

double world_threat_power(ThingModel model, int level)
{
    const struct CreatureModelConfig *crconf = creature_stats_get(model);
    if (crconf == NULL)
        return 0.0;
    if (level < 1)
        level = 1;
    /* the game's own growth per level (35% health and 35% strength in the stock config, on the level curve past level 10
       since 2026-12-14: thing_stats.c): fighting power grows with both */
    const double h = world_level_scale_permille(level - 1, (int)game.conf.crtr_conf.exp.health_increase_on_exp) / 1000.0;
    const double s = world_level_scale_permille(level - 1, (int)game.conf.crtr_conf.exp.strength_increase_on_exp) / 1000.0;
    const double health = (crconf->health > 0) ? (double)crconf->health : 1.0;
    const double strength = (crconf->strength > 0) ? (double)crconf->strength : 1.0;
    return health * h * strength * s / 1000.0;
}

static int cmp_desc(const void *a, const void *b)
{
    const double x = *(const double *)a, y = *(const double *)b;
    return (x < y) ? 1 : (x > y) ? -1 : 0;
}

static int cmp_int(const void *a, const void *b)
{
    return *(const int *)a - *(const int *)b;
}

/* Price only part of permanent gains so better equipment remains an advantage.
 * Ignore current HP, temporary spells and nearby allies. Count the fraction of
 * ordinary damage stopped, not the near-singular effective HP at high Armour. */
static double equipment_factor(const struct Thing *t, CrtrExpLevel level)
{
    const struct WorldKeepsakeSet *set = world_keepsake_set_of(t);
    if (!set)
        return 1.0;
    const struct CreatureModelConfig *cfg = creature_stats_get_from_thing(t);
    const long hp = compute_creature_max_health(cfg->health, level);
    const long str = compute_creature_max_strength(cfg->strength, level);
    const long armour = min(204L, compute_creature_max_armour(cfg->armour, level));
    const long geared = world_keepsake_equipped_stat(t, WksS_Armour, armour);
    double gain = 0.30 * (world_keepsake_equipped_stat(t, WksS_Health, hp) - hp) / max(1L, hp)
                + 0.30 * (world_keepsake_equipped_stat(t, WksS_Strength, str) - str) / max(1L, str)
                + 0.20 * (geared - armour) / (256 - armour);
    const long base[] = {compute_creature_max_defense(cfg->defense, level),
        compute_creature_max_dexterity(cfg->dexterity, level), cfg->luck};
    for (int i = 0; i < 3; i++)
    {
        const long value = world_keepsake_equipped_stat(t, WksS_Defence + i, base[i]);
        const long cap = i == 2 ? 100 : 255;
        gain += 0.10 * (min(cap, value) - min(cap, base[i])) / cap;
    }
    /* Small allowances for situational effects. Price a repeated power once. */
    TbBool passive[WksP_Count] = {0}, spell[WksSp_Count] = {0}, curse[WksC_Count] = {0};
    for (int k = 0; k < WKS_WORN_SLOTS; k++)
    {
        const struct WorldKeepsakeGem *g = &set->gem[k];
        if (!g->id)
            continue;
        if (g->passive < WksP_Count) passive[g->passive] = true;
        if (g->passive2 < WksP_Count) passive[g->passive2] = true;
        if (g->spell < WksSp_Count) spell[g->spell] = true;
        if (g->curse < WksC_Count) curse[g->curse] = true;
    }
    for (int i = 1; i < WksP_Count; i++) gain += passive[i] ? 0.03 : 0;
    for (int i = 1; i < WksSp_Count; i++) gain += spell[i] ? 0.02 : 0;
    if (curse[WksC_Blood]) gain += 0.15;
    if (curse[WksC_Glass]) gain += 0.10;
    if (curse[WksC_Berserker]) gain += 0.15;
    if (curse[WksC_Ravenous]) gain += 0.05;
    if (curse[WksC_Immortal]) gain += 0.05;
    return 1.0 + min(0.50, max(0.0, gain));
}

static void measure_army(PlayerNumber plyr_idx, struct WorldArmy *army, int fixed_level, TbBool equipped)
{
    memset(army, 0, sizeof(*army));
    army->median = army->upper = army->best = 1;
    struct Dungeon *dungeon = get_players_num_dungeon(plyr_idx);
    if (dungeon_invalid(dungeon))
        return;
    static double power[THREAT_MAX_COUNTED];
    static int level[THREAT_MAX_COUNTED];
    int n = 0;
    long guard = 0;
    /* the creature list (the imps are on the digger list, not counted: mining imps and Create Imp's level 3 imps outgrew
       the army and brought raids far above it; audit 2026-11-09) */
    for (ThingIndex i = dungeon->creatr_list_start; (i > 0) && (guard++ < CREATURES_COUNT) && (n < THREAT_MAX_COUNTED);)
    {
        struct Thing *thing = thing_get(i);
        struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        if (thing_is_invalid(thing) || creature_control_invalid(cctrl))
            break;
        i = cctrl->players_next_creature_idx;
        if (flag_is_set(cctrl->creature_state_flags, TF2_Spectator))
            continue; /* a floating spirit (a possession view, a heart zoom's) is no fighter: one left over on a dedicated
                         server made a dungeon of Imps alone look like an army, 2026-12-09 */
        const int lv = fixed_level ? fixed_level : (int)cctrl->exp_level + 1;
        power[n] = world_threat_power(thing->model, lv);
        if (equipped && cctrl->keepsake_set)
            power[n] *= equipment_factor(thing, cctrl->exp_level);
        level[n] = lv;
        n++;
    }
    army->count = n;
    if (n == 0)
        return;
    qsort(power, (size_t)n, sizeof(power[0]), cmp_desc);
    qsort(level, (size_t)n, sizeof(level[0]), cmp_int);
    for (int k = 0; k < n; k++)
        army->power += (k < THREAT_FULL) ? power[k] : power[k] * THREAT_REST_SHARE;
    army->median = level[n / 2];
    army->upper = level[(3 * n) / 4];
    army->best = level[n - 1];
}

void world_threat_army(PlayerNumber plyr_idx, struct WorldArmy *army)
{
    measure_army(plyr_idx, army, 0, false);
}

void world_threat_equipped_army(PlayerNumber plyr_idx, struct WorldArmy *army)
{
    measure_army(plyr_idx, army, 0, true);
}

/* Compare with this same roster at a uniform level. Re-sort at each trial
 * because the strongest ten can change as levels change. */
int world_threat_equivalent_level(PlayerNumber p, int floor_level, int cap)
{
    struct WorldArmy actual, trial;
    world_threat_army(p, &actual);
    if (actual.count == 0)
        return floor_level;
    int lo = floor_level, hi = min(cap, max(floor_level, actual.best));
    while (lo < hi)
    {
        int mid = (lo + hi + 1) / 2;
        measure_army(p, &trial, mid, false);
        if (trial.power <= actual.power)
            lo = mid;
        else
            hi = mid - 1;
    }
    return lo;
}

int world_threat_upper_level(PlayerNumber plyr_idx)
{
    struct WorldArmy army;
    world_threat_army(plyr_idx, &army);
    return army.upper;
}

double world_threat_band_power(int n, const ThingModel *models, const int *levels)
{
    static double power[THREAT_MAX_COUNTED];
    if (n > THREAT_MAX_COUNTED)
        n = THREAT_MAX_COUNTED;
    if (n <= 0)
        return 0.0;
    for (int k = 0; k < n; k++)
        power[k] = world_threat_power(models[k], levels[k]);
    qsort(power, (size_t)n, sizeof(power[0]), cmp_desc);
    double sum = 0.0;
    for (int k = 0; k < n; k++)
        sum += (k < THREAT_FULL) ? power[k] : power[k] * THREAT_REST_SHARE;
    return sum;
}

/******************************************************************************/
#ifdef __cplusplus
}
#endif
