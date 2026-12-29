/* Standalone rule checks. Link with world_deathmatch.c, world_game_rules.c and world_gen.c using LTO. */
#include "pre_inc.h"
#include <assert.h>
#include <string.h>
#include "world_deathmatch.h"
#include "post_inc.h"

int main(void)
{
    struct WorldGameRules *draft = world_game_rules_draft();
    world_game_rules_set_choice(draft, WgrR_Raids, 3);
    wg_set(&draft->generation, WoMoney, 12345);
    const struct WorldGameRules before = *draft;
    struct DmSetup setup;
    dm_setup_defaults(&setup);
    const struct WorldGameRules *r = &setup.rules.world;
    assert(setup.opponents == 7 && setup.rules.fog_of_war && setup.rules.show_capitals);
    assert(!setup.rules.allow_alliances && !setup.rules.allow_respawn);
    assert(dm_map_span(&setup) == 144);
    assert(world_game_rules_choice_of(r, WgrR_Raids) == 0);
    assert(world_game_rules_choice_of(r, WgrR_Sieges) == 0);
    assert(world_game_rules_choice_of(r, WgrR_AlarmBells) == 0);
    assert(world_game_rules_choice_of(r, WgrR_WildPacks) == 0);
    assert(world_game_rules_choice_of(r, WgrR_Bosses) == 0);
    assert(wg_value(&r->generation, WoMoney) == 40000);
    assert(wg_value(&r->generation, WoImps) == 13);
    const int disabled[] = {WoPost, WoFort, WoKeeper, WoRival, WoCastle, WoPiece, WoVault, WoReward};
    for (size_t i = 0; i < sizeof(disabled)/sizeof(disabled[0]); ++i)
        assert(wg_value(&r->generation, disabled[i]) == 0);
    for (int k = 0; k < world_game_rules_item_count(); ++k)
    {
        assert(world_game_rules_item_on_in(r, k));
        assert(world_game_rules_item_how_in(r, k) == WgrH_Unlocked);
    }
    for (int n = 2; n <= DmMaxRealms; ++n)
    {
        setup.opponents = n - 1;
        assert(dm_outcome(&setup, n, 0) == DmO_Invalid);
        for (int i = 0; i < n; ++i)
        {
            for (int j = 0; j < n; ++j)
                assert(dm_realms_hostile(&setup, i, j) == (i != j));
            for (unsigned destroyed = 0; destroyed < 256; ++destroyed)
            {
                int alive = 0;
                for (int j = 0; j < n; ++j)
                    if (!(destroyed & (1u << j)))
                        ++alive;
                const enum DmOutcome expected = alive == 0 ? DmO_Draw :
                    (destroyed & (1u << i)) ? DmO_Lost : alive == 1 ? DmO_Won : DmO_Playing;
                assert(dm_outcome(&setup, i, destroyed) == expected);
            }
        }
    }
    assert(!memcmp(draft, &before, sizeof(before)));
    return 0;
}
