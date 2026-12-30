/** @file world_deathmatch.c
 * Deathmatch defaults and decisions. Operate only on the caller's private setup.
 */
#include "pre_inc.h"
#include <string.h>
#include "world_deathmatch.h"
#include "dungeon_data.h"
#include "world_dm_arena.h"
#include "post_inc.h"

/* Costs and points grow with the level. The list is the approved order (Decisiones, punto 5). */
static const struct DmResearchInfo dm_research[] = {
    /* level 1 */
    {WgrI_Room, 1, 3600, 250, "TRAINING"},
    {WgrI_Room, 1, 3600, 250, "WORKSHOP"},
    {WgrI_Spell, 1, 3600, 250, "POWER_SIGHT"},
    {WgrI_Spell, 1, 3600, 250, "POWER_CALL_TO_ARMS"},
    {WgrI_Trap, 1, 3600, 250, "ALARM"},
    {WgrI_Door, 1, 3600, 250, "WOOD"},
    /* level 2 */
    {WgrI_Room, 2, 6400, 500, "BRIDGE"},
    {WgrI_Room, 2, 6400, 500, "GUARD_POST"},
    {WgrI_Spell, 2, 6400, 500, "POWER_SPEED"},
    {WgrI_Spell, 2, 6400, 500, "POWER_HEAL_CREATURE"},
    {WgrI_Trap, 2, 6400, 500, "POISON_GAS"},
    {WgrI_Door, 2, 6400, 500, "BRACED"},
    /* level 3 */
    {WgrI_Room, 3, 9600, 850, "BARRACKS"},
    {WgrI_Room, 3, 9600, 850, "PRISON"},
    {WgrI_Spell, 3, 9600, 850, "POWER_OBEY"},
    {WgrI_Spell, 3, 9600, 850, "POWER_PROTECT"},
    {WgrI_Spell, 3, 9600, 850, "POWER_LIGHTNING"},
    {WgrI_Trap, 3, 9600, 850, "LIGHTNING"},
    {WgrI_Trap, 3, 9600, 850, "BOULDER"},
    {WgrI_Door, 3, 9600, 850, "STEEL"},
    /* level 4 */
    {WgrI_Room, 4, 13600, 1300, "TORTURE"},
    {WgrI_Spell, 4, 13600, 1300, "POWER_CONCEAL"},
    {WgrI_Spell, 4, 13600, 1300, "POWER_HOLD_AUDIENCE"},
    {WgrI_Spell, 4, 13600, 1300, "POWER_REBOUND"},
    {WgrI_Spell, 4, 13600, 1300, "POWER_CAVE_IN"},
    {WgrI_Spell, 4, 13600, 1300, "POWER_TUNNELLER"},
    {WgrI_Trap, 4, 13600, 1300, "LAVA"},
    {WgrI_Trap, 4, 13600, 1300, "WORD_OF_POWER"},
    {WgrI_Door, 4, 13600, 1300, "MAGIC"},
    /* level 5 */
    {WgrI_Room, 5, 18400, 1900, "TEMPLE"},
    {WgrI_Room, 5, 18400, 1900, "GRAVEYARD"},
    {WgrI_Spell, 5, 18400, 1900, "POWER_SLOW"},
    {WgrI_Spell, 5, 18400, 1900, "POWER_FLIGHT"},
    {WgrI_Spell, 5, 18400, 1900, "POWER_FREEZE"},
    {WgrI_Spell, 5, 18400, 1900, "POWER_CHICKEN"},
    {WgrI_Trap, 5, 18400, 1900, "SENTRY"},
    {WgrI_Trap, 5, 18400, 1900, "TNT"},
    {WgrI_Trap, 5, 18400, 1900, "BALLISTA"},
    {WgrI_Door, 5, 18400, 1900, "SECRET"},
    {WgrI_Door, 5, 18400, 1900, "MIDAS"},
};

/* The lobby may remove or pre-unlock part or all of a tier. */
int dm_tier_quota(const struct DmTiers *tiers, int level)
{
    return tiers->total[level] < DmTierQuota ? tiers->total[level] : DmTierQuota;
}

int dm_tier_blocker(const struct DmTiers *tiers, int level)
{
    for (int i = 1; i < level && i <= DmTierCount; ++i)
        if (tiers->done[i] < dm_tier_quota(tiers,i)) return i;
    return 0;
}

/* Combined Library output per turn, in 8-bit fixed point. Keep small
 * teams at full speed and approach nine points/turn with larger teams. */
long dm_research_work(long raw)
{
    const long knee = 9L << 7;
    return raw <= knee ? raw : 2 * knee - 1 - (knee * knee - 1) / raw;
}

/* The host has already checked that the requested item is still researchable. */
void dm_prioritize_research(struct Dungeon *d, int index)
{
    if (index < 0 || index >= d->research_num)
        return;
    if (d->current_research_idx == index || d->dm_research_priority == index + 1)
        d->dm_research_priority = 0;
    else if (d->current_research_idx >= 0 && d->dm_research_paid == d->current_research_idx + 1)
        d->dm_research_priority = index + 1;
    else
    {
        d->current_research_idx = index;
        d->dm_research_priority = 0;
        d->dm_research_paid = 0;
        d->research_progress = 0;
    }
}

int dm_research_count(void)
{
    return (int)(sizeof(dm_research) / sizeof(dm_research[0]));
}

const struct DmResearchInfo *dm_research_at(int index)
{
    return ((index >= 0) && (index < dm_research_count())) ? &dm_research[index] : NULL;
}

const struct DmResearchInfo *dm_research_for(int kind, const char *name)
{
    if (name == NULL)
        return NULL;
    for (int i = 0; i < dm_research_count(); i++)
    {
        if ((dm_research[i].kind == kind) && (strcmp(dm_research[i].name, name) == 0))
            return &dm_research[i];
    }
    return NULL;
}

TbBool dm_item_fixed(int key)
{
    const struct WgrItemInfo *it = world_game_rules_item_info(key);
    if (!it || it->kind != WgrI_Room)
        return false;
    return strcmp(it->name, "TREASURE") == 0 || strcmp(it->name, "LAIR") == 0 ||
        strcmp(it->name, "GARDEN") == 0 || strcmp(it->name, "RESEARCH") == 0;
}

TbBool dm_item_disabled(int key)
{
    const struct WgrItemInfo *it = world_game_rules_item_info(key);
    if (!it)
        return true;
    if (it->banned)
        return true;
    if (it->kind == WgrI_Room && strcmp(it->name, "SCAVENGER") == 0)
        return true;
    return it->kind == WgrI_Spell && strcmp(it->name, "POWER_EXPEDITION") == 0;
}

TbBool dm_event_vetoed(enum DmEvent event)
{
    switch (event)
    {
    case DmE_Raids:
    case DmE_Sieges:
    case DmE_Bosses:
    case DmE_Wild:
    case DmE_Alarms:
        return true;
    default:
        return false;
    }
}

TbBool dm_workshop_on(const struct WorldGameRules *rules)
{
    const int workshop = world_game_rules_item_find(WgrI_Room, "WORKSHOP");
    return workshop >= 0 && world_game_rules_item_on_in(rules, workshop);
}

void dm_enforce_workshop(struct WorldGameRules *rules)
{
    if (!rules || dm_workshop_on(rules))
        return;
    for (int i = 0; i < world_game_rules_item_count(); ++i)
    {
        const struct WgrItemInfo *it = world_game_rules_item_info(i);
        if (it && (it->kind == WgrI_Door || it->kind == WgrI_Trap))
            rules->item[i] = WgrA_Off;
    }
}

static void dm_keeper_world(struct WorldGameRules *rules)
{
    /* No roaming armies, hero invasions or neutral objectives. */
    world_game_rules_set_choice(rules, WgrR_Raids, 0);
    world_game_rules_set_choice(rules, WgrR_Sieges, 0);
    world_game_rules_set_choice(rules, WgrR_AlarmBells, 0);
    world_game_rules_set_choice(rules, WgrR_WildPacks, 0);
    world_game_rules_set_choice(rules, WgrR_Bosses, 0);

    /* Only lobby seats may add kingdoms. Random structures can carry their own armies. */
    struct WgOptions *map = &rules->generation;
    wg_set(map, WoKeeper, 0);
    wg_set(map, WoRival, 0);
    wg_set(map, WoFort, 0);
    wg_set(map, WoPost, 0);
    wg_set(map, WoCastle, 0);
    wg_set(map, WoPiece, 0);
    wg_set(map, WoVault, 0);
    wg_set(map, WoReward, 0);
}

TbBool dm_default_off(const struct WgrItemInfo *it)
{
    static const char *const names[] = {
        "POWER_TUNNELLER", "POWER_SLOW", "POWER_FLIGHT", "POWER_FREEZE",
        "MIDAS", "SECRET", "BALLISTA", "SENTRY", "TNT"
    };
    if (it->kind != WgrI_Spell && it->kind != WgrI_Door && it->kind != WgrI_Trap) return false;
    for (size_t i = 0; i < sizeof(names)/sizeof(names[0]); ++i)
        if (!strcmp(it->name,names[i])) return true;
    return false;
}

static void dm_fast_start(struct WorldGameRules *rules)
{
    rules->faction = WgrF_Keeper;
    for (int i = 0; i < world_game_rules_item_count(); ++i)
    {
        const struct WgrItemInfo *it = world_game_rules_item_info(i);
        if (dm_item_disabled(i) || dm_default_off(it))
            rules->item[i] = WgrA_Off;
        else if (dm_item_fixed(i) || it->kind == WgrI_Creature ||
                 (it->kind == WgrI_Spell && (strcmp(it->name, "POWER_IMP") == 0 || strcmp(it->name, "POWER_POSSESS") == 0)))
            rules->item[i] = WgrA_On | (WgrH_Unlocked << 2);
        else
            rules->item[i] = WgrA_On | (WgrH_Researched << 2);
    }

    /* Keep accelerated XP independent of the map economy. */
    world_game_rules_set_choice(rules, WgrR_Gold, world_game_rules_info(WgrR_Gold)->def);
    world_game_rules_set_choice(rules, WgrR_PlayerXp, world_game_rules_info(WgrR_PlayerXp)->nch - 1);
    world_game_rules_set_choice(rules, WgrR_CreatureXp, world_game_rules_info(WgrR_CreatureXp)->nch - 1);
    world_game_rules_set_number(rules, WgrN_CreatureCap, 30);
    world_game_rules_set_number(rules, WgrN_PerPortal, 0);
    wg_set(&rules->generation, WoMoney, 4000);
    wg_set(&rules->generation, WoImps, 13);
    wg_set(&rules->generation, WoFirst, 1);
}

void dm_setup_defaults(struct DmSetup *setup)
{
    *setup = (struct DmSetup){
        .seed = 73041926,
        .opponents = 1,
        .style = DmS_Mixed,
        .rules = {
            .fog_of_war = true,
            .allow_alliances = false,
            .allow_respawn = false,
        },
    };
    dm_keeper_world(&setup->rules.world);
    dm_fast_start(&setup->rules.world);
}

int dm_map_span(const struct DmSetup *setup)
{
    const struct DmArena *arena = dm_arena(setup->opponents + 1);
    return arena ? arena->side : 0;
}

static TbBool dm_has_seat(const struct DmSetup *setup, int seat)
{
    return setup->opponents >= 1 && setup->opponents <= DmMaxAI && seat >= 0 && seat <= setup->opponents;
}

TbBool dm_realms_hostile(const struct DmSetup *setup, int first, int second)
{
    return first != second && dm_has_seat(setup, first) && dm_has_seat(setup, second) &&
        (!setup->teams[first] || setup->teams[first] != setup->teams[second]);
}

/* Object damage records turn + 1. Use simulation turns, independent of client speed. */
HitPoints dm_heart_regen(HitPoints hp, HitPoints top, GameTurn now, GameTurn damage_stamp)
{
    const GameTurn age = now + 1 - damage_stamp;
    enum { Delay = 10 * 20, Interval = 2 * 20 };
    if (hp <= 0 || hp >= top || age < Delay || (age - Delay) % Interval != 0)
        return hp;
    const HitPoints step = top >= 100 ? top / 100 : 1;
    return top - hp <= step ? top : hp + step;
}

enum DmOutcome dm_outcome(const struct DmSetup *setup, int seat, unsigned destroyed_hearts)
{
    if (!dm_has_seat(setup, seat))
        return DmO_Invalid;
    const unsigned roster = (1u << (setup->opponents + 1)) - 1u;
    const unsigned survivors = roster & ~destroyed_hearts;
    if (!survivors)
        return DmO_Draw;
    unsigned friendly = 0;
    for (int i = 0; i <= setup->opponents; ++i)
        if (!dm_realms_hostile(setup, i, seat))
            friendly |= 1u << i;
    if (!(survivors & friendly)) return DmO_Lost;
    return (survivors & ~friendly) ? DmO_Playing : DmO_Won;
}
