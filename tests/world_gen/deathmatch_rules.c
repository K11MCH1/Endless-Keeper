/* Standalone rule checks. Link with world_deathmatch.c, world_game_rules.c and world_gen.c using LTO. */
#include "pre_inc.h"
#include <assert.h>
#include <string.h>
#include "world_deathmatch.h"
#include "world_dm_arena.h"
#include "world_gen.h"
#include "game_legacy.h"
#include "net_state.h"
#include "world_stream.h"
#include "post_inc.h"

/* Test the same rule snapshot on the built-in host and its local client. */
#ifdef ENDLESS_WIN_WRITE_WATCH
static struct Game live_game;
struct Game *ek_live_game = &live_game;
#else
struct Game game;
#endif
static TbBool client;
static TbBool active;
TbBool netstate_is_client(void) { return client; }
TbBool world_mode_active(void) { return active; }
GameTurn get_gameturn(void) { return 0; }
int LbSyncLog(const char *format, ...) { (void)format; return 0; }

static void test_match_result(const struct WorldGameRules *rules)
{
    active = true;
    for (int result = DmO_Won; result <= DmO_Draw; ++result)
    {
        world_game_rules_set_next(rules);
        world_game_rules_new_world();
        assert(dm_match_result() == DmO_Playing);
        client = true;
        dm_match_finish(DmO_Lost);
        assert(dm_match_result() == DmO_Playing);
        client = false;
        dm_match_finish(result);
        dm_match_finish(result == DmO_Won ? DmO_Lost : DmO_Won);
        assert(dm_match_result() == result);
        world_game_rules_turn();
        client = true;
        assert(dm_match_result() == result);
        active = false;
        assert(dm_match_result() == DmO_Invalid);
        active = true;
        client = false;
    }
    const struct WorldGameRules ordinary = {0};
    world_game_rules_set_next(&ordinary);
    world_game_rules_new_world();
    dm_match_finish(DmO_Won);
    assert(dm_match_result() == DmO_Invalid);
    assert(!memcmp(&game.world_game_rules, &ordinary, sizeof(ordinary)));
}

int main(void)
{
    struct WorldGameRules *draft = world_game_rules_draft();
    world_game_rules_set_choice(draft, WgrR_Raids, 3);
    wg_set(&draft->generation, WoMoney, 12345);
    const struct WorldGameRules before = *draft;
    struct DmSetup setup;
    dm_setup_defaults(&setup);
    const struct WorldGameRules *r = &setup.rules.world;
    assert(setup.opponents == 1 && setup.rules.fog_of_war && setup.rules.show_capitals);
    assert(!setup.rules.allow_alliances && !setup.rules.allow_respawn);
    assert(dm_map_span(&setup) == 64);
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
    const int expedition = world_game_rules_item_find(WgrI_Spell, "POWER_EXPEDITION");
    assert(expedition >= 0 && !world_game_rules_item_on_in(r, expedition));
    for (int k = 0; k < world_game_rules_item_count(); ++k)
    {
        if (k == expedition)
            continue;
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
    struct WorldGameRules duel = *r;
    duel.reserved = DmDuelTag;
    char text[2 * sizeof(duel) + 8];
    world_game_rules_to_text(&duel, text, sizeof(text));
    struct WorldGameRules decoded;
    assert(world_game_rules_from_text(text, &decoded));
    assert(dm_is_match(decoded.reserved) && !dm_is_match(before.reserved));
    test_match_result(&decoded);
    assert(world_rules_creature_cap_with_in(&decoded, 1) == 30);
    assert(world_rules_creature_cap_with_in(&decoded, 2) == 30);
    assert(world_rules_creature_cap_with_in(&before, 1) == WGR_CAP_START);

    struct WgWorld *world = wg_world_custom(42, WG_GENERATOR_LATEST, &decoded.generation);
    assert(world);
    wg_enable_dm(world, 2);
    struct WgStructRef enemy;
    assert(wg_structures_in(world, -100, -100, 100, 100, 1u << WgT_Keeper, &enemy, 1) == 1);
    assert(enemy.heart_x == 8 && enemy.heart_y == -24);
    /* The only breaks in diggable earth are the two starting bases. Verify the
     * streamed chunks as well as the point queries used by the lobby preview. */
    int earth = 0;
    for (int cy = -3; cy <= 1; ++cy)
        for (int cx = -2; cx <= 2; ++cx)
        {
            struct WgChunk page;
            assert(wg_generate_chunk(world, cx, cy, &page) == 0);
            for (int i = 0; i < WG_CHUNK_CELLS; ++i)
            {
                const int x = cx * WG_CHUNK + i % WG_CHUNK, y = cy * WG_CHUNK + i / WG_CHUNK;
                const int slab = page.slabs[i];
                assert(slab == wg_terrain_at(world, x, y));
                if (x < -24 || x >= 40 || y < -40 || y >= 24)
                    assert(slab == WgS_Rock);
                else if (slab == WgS_Earth)
                    ++earth;
                else
                    assert(slab == WgS_Heart || slab == WgS_Claimed || slab == WgS_Portal ||
                        slab == WgS_Gems || slab == WgS_Lair || slab == WgS_Hatchery);
            }
        }
    assert(earth == DmArenaSide * DmArenaSide - 2 * (49 + 9 + 4 + 9 + 9));
    for (int side = 0; side < 2; ++side)
    {
        struct WgChunk chunk;
        assert(wg_generate_chunk(world, 0, dm_arena(2)->seats[side].cy, &chunk) == 0);
        assert(chunk.thing_count == 13);
        int gems = 0, hearts = 0, portals = 0;
        for (int i = 0; i < WG_CHUNK_CELLS; ++i)
        {
            const int slab = chunk.slabs[i];
            gems += slab == WgS_Gems;
            hearts += slab == WgS_Heart;
            portals += slab == WgS_Portal;
            if (slab == WgS_Portal || slab == WgS_Heart)
                assert(chunk.owners[i] == (side ? WgO_Keeper : WgO_Player));
        }
        assert(gems == 4 && hearts == 9 && portals == 9);
    }
    wg_world_destroy(world);
    assert(!memcmp(draft, &before, sizeof(before)));
    return 0;
}
