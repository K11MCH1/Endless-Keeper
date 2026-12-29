/** @file world_deathmatch.c
 * Deathmatch defaults and decisions. Operate only on the caller's private setup.
 */
#include "pre_inc.h"
#include "world_deathmatch.h"
#include "world_dm_arena.h"
#include "post_inc.h"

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

static void dm_fast_start(struct WorldGameRules *rules)
{
    rules->faction = WgrF_Keeper;
    for (int i = 0; i < world_game_rules_item_count(); ++i)
        rules->item[i] = WgrA_On | (WgrH_Unlocked << 2);

    const int expedition = world_game_rules_item_find(WgrI_Spell, "POWER_EXPEDITION");
    if (expedition >= 0)
        rules->item[expedition] = WgrA_Off;

    /* Top slider positions are unlimited mining and 10x player/training XP. */
    world_game_rules_set_choice(rules, WgrR_Gold, world_game_rules_info(WgrR_Gold)->nch - 1);
    world_game_rules_set_choice(rules, WgrR_PlayerXp, world_game_rules_info(WgrR_PlayerXp)->nch - 1);
    world_game_rules_set_choice(rules, WgrR_CreatureXp, world_game_rules_info(WgrR_CreatureXp)->nch - 1);
    world_game_rules_set_number(rules, WgrN_CreatureCap, 30);
    world_game_rules_set_number(rules, WgrN_PerPortal, 0);
    wg_set(&rules->generation, WoMoney, 40000);
    wg_set(&rules->generation, WoImps, 13);
    wg_set(&rules->generation, WoFirst, 1);
}

void dm_setup_defaults(struct DmSetup *setup)
{
    *setup = (struct DmSetup){
        .seed = 73041926,
        .opponents = 1,
        .style = DmS_Mixed,
        .size = DmZ_Compact,
        .rules = {
            .fog_of_war = true,
            .show_capitals = true,
            .allow_alliances = false,
            .allow_respawn = false,
        },
    };
    dm_keeper_world(&setup->rules.world);
    dm_fast_start(&setup->rules.world);
}

int dm_map_span(const struct DmSetup *setup)
{
    static const int spans[DmZ_Count] = {DmArenaSide, 192, 240};
    return (unsigned)setup->size < DmZ_Count ? spans[setup->size] : 0;
}

static TbBool dm_has_seat(const struct DmSetup *setup, int seat)
{
    return setup->opponents >= 1 && setup->opponents <= DmMaxAI && seat >= 0 && seat <= setup->opponents;
}

TbBool dm_realms_hostile(const struct DmSetup *setup, int first, int second)
{
    return first != second && dm_has_seat(setup, first) && dm_has_seat(setup, second);
}

enum DmOutcome dm_outcome(const struct DmSetup *setup, int seat, uint8_t destroyed_hearts)
{
    if (!dm_has_seat(setup, seat))
        return DmO_Invalid;
    const unsigned roster = (1u << (setup->opponents + 1)) - 1u;
    const unsigned survivors = roster & ~destroyed_hearts;
    if (!survivors)
        return DmO_Draw;
    if (!(survivors & (1u << seat)))
        return DmO_Lost;
    return survivors == (1u << seat) ? DmO_Won : DmO_Playing;
}
