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
    for (int i = 0; i <= DmReaper; ++i) {
        struct WorldGameRules off = *rules;
        int index = world_undead_rule(i);
        assert(world_game_rules_item_info(index)->kind == WgrI_Creature);
        if (i == Ur_Vampire)
            off.item[world_game_rules_item_find(WgrI_Creature,"VAMPIRE")] = WgrA_Off;
        else
            off.item[index] |= DmRecruitOff;
        world_game_rules_set_next(&off);
        world_game_rules_new_world();
        world_game_rules_turn();
        for (int view = 0; view < 2; ++view) {
            client = view;
            assert(!world_recruit_on(i) && world_rules_item_on(index));
            for (int j = 0; j <= DmReaper; ++j)
                if (j != i) assert(world_recruit_on(j));
        }
        client = false;
    }
    const struct WorldGameRules ordinary = {0};
    world_game_rules_set_next(&ordinary);
    world_game_rules_new_world();
    dm_match_finish(DmO_Won);
    assert(dm_match_result() == DmO_Invalid);
    assert(!memcmp(&game.world_game_rules, &ordinary, sizeof(ordinary)));
}

static void test_research_priority(void)
{
    static struct Dungeon d;
    d.research_num = 40;
    d.current_research_idx = 0;
    dm_prioritize_research(&d, 39);
    assert(d.current_research_idx == 39 && d.dm_research_priority == 0);
    d.dm_research_paid = 40;
    d.research_progress = 600 << 8;
    dm_prioritize_research(&d, 0);
    assert(d.dm_research_priority == 1);
    dm_prioritize_research(&d, 16);
    assert(d.dm_research_priority == 17);
    dm_prioritize_research(&d, -1);
    dm_prioritize_research(&d, 40);
    assert(d.dm_research_priority == 17);
    dm_prioritize_research(&d, 16);
    assert(!d.dm_research_priority);
    assert(d.current_research_idx == 39 && d.dm_research_paid == 40 && d.research_progress == (600 << 8));
}

int main(void)
{
    test_research_priority();
    assert(dm_heart_regen(500, 1000, 299, 101) == 500);
    assert(dm_heart_regen(500, 1000, 300, 101) == 510);
    assert(dm_heart_regen(510, 1000, 339, 101) == 510);
    assert(dm_heart_regen(510, 1000, 340, 101) == 520);
    assert(dm_heart_regen(490, 1000, 340, 340) == 490);
    assert(dm_heart_regen(999, 1000, 300, 101) == 1000);
    assert(dm_heart_regen(0, 1000, 300, 101) == 0);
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
    assert(wg_value(&r->generation, WoMoney) == 4000);
    assert(wg_value(&r->generation, WoImps) == 13);
    const int disabled[] = {WoPost, WoFort, WoKeeper, WoRival, WoCastle, WoPiece, WoVault, WoReward};
    for (size_t i = 0; i < sizeof(disabled)/sizeof(disabled[0]); ++i)
        assert(wg_value(&r->generation, disabled[i]) == 0);
    const int expedition = world_game_rules_item_find(WgrI_Spell, "POWER_EXPEDITION");
    assert(expedition >= 0 && !world_game_rules_item_on_in(r, expedition));
    /* Phase 4: no Circles in Deathmatch, so the two Circle-gated portal creatures are unlocked from the start. */
    for (size_t i = 0; i < 2; ++i)
    {
        const int creature = world_game_rules_item_find(WgrI_Creature, i == 0 ? "BILE_DEMON" : "DRAGON");
        assert(creature >= 0 && world_game_rules_item_on_in(r, creature));
        assert(world_game_rules_item_how_in(r, creature) == WgrH_Unlocked);
    }
    assert(world_game_rules_number_in(r, WgrN_CreatureCap) == 30);
    assert(world_game_rules_number_in(r, WgrN_PerPortal) == 0);
    for (int k = 0; k < world_game_rules_item_count(); ++k)
    {
        const struct WgrItemInfo *it = world_game_rules_item_info(k);
        if (dm_item_disabled(k) || dm_default_off(it))
        {
            assert(!world_game_rules_item_on_in(r, k));
            continue;
        }
        assert(world_game_rules_item_on_in(r, k));
        const int expected_how = (dm_item_fixed(k) || it->kind == WgrI_Creature ||
            (it->kind == WgrI_Spell && (strcmp(it->name, "POWER_IMP") == 0 || strcmp(it->name, "POWER_POSSESS") == 0)))
            ? WgrH_Unlocked : WgrH_Researched;
        assert(world_game_rules_item_how_in(r, k) == expected_how);
    }
    int default_off = 0;
    for (int k = 0; k < world_game_rules_item_count(); ++k)
        if (dm_default_off(world_game_rules_item_info(k))) {
            assert(!dm_item_disabled(k));
            ++default_off;
        }
    assert(default_off == 9);
    assert(dm_workshop_on(r));
    struct WorldGameRules no_ws = *r;
    const int ws = world_game_rules_item_find(WgrI_Room, "WORKSHOP");
    assert(ws >= 0);
    no_ws.item[ws] = WgrA_Off;
    dm_enforce_workshop(&no_ws);
    assert(!dm_workshop_on(&no_ws));
    for (int k = 0; k < world_game_rules_item_count(); ++k)
    {
        const struct WgrItemInfo *it = world_game_rules_item_info(k);
        if (it->kind == WgrI_Door || it->kind == WgrI_Trap)
            assert(!world_game_rules_item_on_in(&no_ws, k));
    }
    for (int ev = 0; ev < DmE_Count; ++ev)
    {
        if (dm_event_vetoed(ev))
        {
            assert(!dm_event_on(r, ev));
            dm_set_event(&no_ws, ev, true);
            assert(!dm_event_on(&no_ws, ev));
        }
    }
    for (int n = 2; n <= DmMaxRealms; ++n)
    {
        setup.opponents = n - 1;
        assert(dm_outcome(&setup, n, 0) == DmO_Invalid);
        for (int i = 0; i < n; ++i)
        {
            for (int j = 0; j < n; ++j)
                assert(dm_realms_hostile(&setup, i, j) == (i != j));
            for (unsigned destroyed = 0; destroyed < (1u << n); ++destroyed)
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
    setup.teams[0] = setup.teams[13] = 1;
    assert(!dm_realms_hostile(&setup,0,13));
    assert(dm_outcome(&setup,0,0x1fff) == DmO_Won);
    assert(dm_outcome(&setup,1,0x1fff) == DmO_Lost);
    assert(dm_outcome(&setup,0,0x3fff) == DmO_Draw);
    setup.teams[0] = setup.teams[13] = 0;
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

    /* Phase 5: approved Library research order, level costs growing by tier. */
    assert(dm_research_count() == 40);
    const char *first_research[] = {"TRAINING", "WORKSHOP", "POWER_SIGHT", "POWER_CALL_TO_ARMS", "ALARM", "WOOD"};
    for (int i = 0; i < 6; ++i)
    {
        const struct DmResearchInfo *ri = dm_research_at(i);
        assert(ri && ri->level == 1 && strcmp(ri->name, first_research[i]) == 0);
    }
    assert(dm_research_at(6)->kind == WgrI_Room && strcmp(dm_research_at(6)->name, "BRIDGE") == 0);
    const struct DmResearchInfo *tunneller = dm_research_for(WgrI_Spell, "POWER_TUNNELLER");
    assert(tunneller && tunneller->level == 4);
    int level_counts[6] = {0};
    int last_gold[6] = {0}, last_points[6] = {0};
    int seen_gold = 0, seen_points = 0;
    for (int i = 0; i < dm_research_count(); ++i)
    {
        const struct DmResearchInfo *ri = dm_research_at(i);
        assert(ri && ri->level >= 1 && ri->level <= 5);
        level_counts[ri->level]++;
        const int key = world_game_rules_item_find(ri->kind, ri->name);
        assert(key >= 0 && !dm_item_disabled(key));
        const struct WgrItemInfo *item = world_game_rules_item_info(key);
        assert(item && item->label && *item->label && strcmp(item->label, ri->name) != 0);
        assert(world_game_rules_item_on_in(r, key) == !dm_default_off(item));
        if (!dm_default_off(item)) assert(world_game_rules_item_how_in(r, key) == WgrH_Researched);
        for (int j = 0; j < i; ++j)
        {
            const struct DmResearchInfo *prev = dm_research_at(j);
            assert(prev->level <= ri->level);
            assert(!(prev->kind == ri->kind && strcmp(prev->name, ri->name) == 0));
        }
        if (ri->level > 1)
        {
            const struct DmResearchInfo *prev = dm_research_at(i - 1);
            if (prev->level != ri->level)
            {
                assert(seen_gold && seen_points);
                assert(ri->gold > last_gold[ri->level - 1]);
                assert(ri->points > last_points[ri->level - 1]);
            }
        }
        if (last_gold[ri->level] == 0)
        {
            assert(level_counts[ri->level] == 1);
            last_gold[ri->level] = ri->gold;
            last_points[ri->level] = ri->points;
            seen_gold = seen_points = 1;
        }
        else
        {
            assert(ri->gold == last_gold[ri->level]);
            assert(ri->points == last_points[ri->level]);
        }
    }
    const int expected_counts[6] = {0, 6, 6, 8, 9, 11};
    for (int lv = 1; lv <= 5; ++lv)
        assert(level_counts[lv] == expected_counts[lv]);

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
                        slab == WgS_Gems);
            }
        }
    assert(earth == DmArenaSide * DmArenaSide - 2 * (25 + 9 + 4));
    for (int side = 0; side < 2; ++side)
    {
        struct WgChunk chunk;
        assert(wg_generate_chunk(world, 0, dm_arena(2)->seats[side].cy, &chunk) == 0);
        assert(chunk.thing_count == (side ? 26 : 13));
        assert(chunk.structs[0].money == (side ? 8000 : 4000));
        int gold = 0, gems = 0, hearts = 0, portals = 0;
        for (int i = 0; i < WG_CHUNK_CELLS; ++i)
        {
            const int slab = chunk.slabs[i];
            gold += slab == WgS_Gold;
            gems += slab == WgS_Gems;
            hearts += slab == WgS_Heart;
            portals += slab == WgS_Portal;
            if (slab == WgS_Heart)
                assert(chunk.owners[i] == (side ? WgO_Keeper : WgO_Player));
            if (slab == WgS_Portal)
                assert(chunk.owners[i] == WgO_Neutral);
        }
        assert(gold == 0 && gems == 4 && hearts == 9 && portals == 9);
    }
    wg_world_destroy(world);
    /* Exercise the lobby snapshot and each seat, including the two DM-only high presets. */
    const int gold_choices[] = {0, 2000, 4000, 10000, 25000, 50000};
    const int imp_choices[] = {2, 4, 8, 12, 13, 20};
    for (int k = 0; k < DmStartChoices; ++k)
    {
        struct DmSetup custom = setup;
        custom.opponents = DmMaxAI;
        dm_set_start_choice(&custom.rules.world.generation, WoMoney, k);
        dm_set_start_choice(&custom.rules.world.generation, WoImps, k);
        struct WorldGameRules opts;
        dm_match_rules(&custom, &opts);
        world_game_rules_to_text(&opts, text, sizeof(text));
        assert(world_game_rules_from_text(text, &decoded));
        world = wg_world_custom(42, WG_GENERATOR_LATEST, &decoded.generation);
        assert(world);
        assert(dm_realm_count(decoded.reserved) == DmMaxRealms);
        wg_enable_dm(world, DmMaxRealms);
        const struct DmArena *layout = dm_arena(DmMaxRealms);
        struct DmBoard board = { .side = DmMaxSide, .count = DmMaxRealms };
        memset(board.ground,WgS_Earth,sizeof(board.ground));
        const unsigned humans = k%3 == 0 ? 1u : k%3 == 1 ? 0x1555u : 0x3fffu;
        wg_dm_board(world,&board,layout,humans);
        for (int seat = 0; seat < DmMaxRealms; ++seat)
        {
            struct WgChunk chunk;
            const struct DmSpot at = layout->seats[seat];
            assert(wg_generate_chunk(world, at.cx, at.cy, &chunk) == 0);
            const int hx = chunk.structs[0].heart_x - at.cx * WG_CHUNK;
            const int hy = chunk.structs[0].heart_y - at.cy * WG_CHUNK;
            const int center = hy * WG_CHUNK + hx;
            const int dir = seat ? 1 : -1;
            for (int step = -4; step <= 4; ++step)
            {
                if (step > -3 && step < 3) continue;
                const int pos = center + dir * step;
                assert(chunk.slabs[pos] == WgS_Earth);
                assert(chunk.owners[pos] == WgO_Neutral);
            }
            for (int row = -2; row <= 1; ++row)
            {
                const int gem = center + dir * (row * WG_CHUNK - 5);
                assert(chunk.slabs[gem] == WgS_Gems && chunk.owners[gem] == WgO_Neutral);
                assert(chunk.slabs[gem + dir] == WgS_Earth);
            }
            assert(chunk.owners[center + 6 * dir] == WgO_Neutral);
            const int multiplier = (humans & (1u << seat)) ? 1 : 2;
            assert(chunk.struct_count == 1 && chunk.structs[0].money == gold_choices[k] * multiplier);
            assert(chunk.thing_count == imp_choices[k] * multiplier);
            for (int i = 0; i < chunk.thing_count; ++i)
            {
                const struct WgThing *imp = &chunk.things[i];
                assert(imp->is_creature && !strcmp(imp->name, "IMP"));
                assert(imp->owner == (seat ? WgO_Keeper : WgO_Player));
                for (int j = 0; j < i; ++j)
                    assert(imp->x != chunk.things[j].x || imp->y != chunk.things[j].y);
            }
        }
        wg_world_destroy(world);
    }
    assert(!memcmp(draft, &before, sizeof(before)));
    return 0;
}
