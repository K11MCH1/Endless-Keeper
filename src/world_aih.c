/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_aih.c
 *     Endless worlds: the AI harness's metric lines (test only).
 * @par Purpose:
 *     The user, 2026-12-01, the computer assistant's overhaul: tools/ai-harness/harness.py runs many windowless games
 *     and compares the assistant's modes. With the test switch KFX_AIH=n every human seat logs one line every n turns:
 *       "AIH t=<turn> p=<player> on=<assistant on> model=<computer model> imps= cre= gold= area= dugfar= lvl=<mean
 *        creature level> maxlvl= angry= idle= work= fight= heart=<health> heroes= kills= hearts= hearts_lost= portals=
 *        rooms=<KIND:slabs,...> tasks=<type:age turns,...>"
 *     Nothing else: no game state is touched.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_aih.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bflib_basics.h"
#include "config_terrain.h"
#include "creature_control.h"
#include "dungeon_data.h"
#include "game_legacy.h"
#include "player_computer.h"
#include "player_data.h"
#include "player_instances.h"
#include "slab_data.h"
#include "room_data.h"
#include "thing_creature.h"
#include "thing_data.h"
#include "thing_list.h"
#include "world_progress.h"
#include "world_stream.h"
#include "spdigger_stack.h"
#include "world_keeper_ai.h"
#include "world_game_rules.h"
#include "room_entrance.h"
#include "room_list.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif


/** Test switch KFX_AIH_MAP="turn[,turn...]": at those turns the ground round every awake keeper's Heart (and player 0's)
 *  is logged as rows of letters, 81 x 81 slabs: "AIHMAP p=<player> row=<n> <letters>". # rock, . earth, $ gold, * gems,
 *  ~ water, ^ lava, space dug floor, - claimed floor (its own), + another's floor, = a wall, & Heart; rooms: T Treasury,
 *  L Lair, H Hatchery, R Library, X Training, W Workshop, P Prison, Q Torture, B Barracks, G Graveyard, E Temple,
 *  N portal, S Scavenger, U Guard post, b bridge, o another's room. */
static char aih_room_char(const struct SlabMap *slb, PlayerNumber p)
{
    const struct Room *room = room_get(slb->room_index);
    if (room_is_invalid(room))
        return '?';
    if (room->owner != p)
        return 'o';
    static const struct { const char *name; char c; } rc[] = {{"TREASURE", 'T'}, {"LAIR", 'L'}, {"GARDEN", 'H'},
        {"RESEARCH", 'R'}, {"TRAINING", 'X'}, {"WORKSHOP", 'W'}, {"PRISON", 'P'}, {"TORTURE", 'Q'}, {"BARRACKS", 'B'},
        {"GRAVEYARD", 'G'}, {"TEMPLE", 'E'}, {"ENTRANCE", 'N'}, {"SCAVENGER", 'S'}, {"GUARD_POST", 'U'},
        {"BRIDGE", 'b'}, {"DUNGEON_HEART", '&'}};
    const char *name = room_code_name(room->kind);
    for (size_t i = 0; i < sizeof(rc) / sizeof(rc[0]); i++)
        if (strcmp(rc[i].name, name) == 0)
            return rc[i].c;
    return 'r';
}

static void aih_map_dump(PlayerNumber p)
{
    const struct Thing *heart = find_players_dungeon_heart(p);
    if (!thing_exists(heart))
        return;
    const MapSlabCoord hx = subtile_slab(heart->mappos.x.stl.num), hy = subtile_slab(heart->mappos.y.stl.num);
    char row[90];
    for (int dy = -40; dy <= 40; dy++)
    {
        int n = 0;
        for (int dx = -40; dx <= 40; dx++)
        {
            const MapSlabCoord x = hx + dx, y = hy + dy;
            char c = '#';
            if ((x >= 0) && (y >= 0) && (x < game.map_tiles_x) && (y < game.map_tiles_y))
            {
                const struct SlabMap *slb = get_slabmap_block(x, y);
                if (!slabmap_block_invalid(slb))
                {
                    const PlayerNumber o = slabmap_owner(slb);
                    if (slb->room_index > 0)
                        c = aih_room_char(slb, p);
                    else switch (slb->kind)
                    {
                    case SlbT_ROCK: c = '#'; break;
                    case SlbT_GOLD: case SlbT_DENSEGOLD: c = '$'; break;
                    case SlbT_GEMS: c = '*'; break;
                    case SlbT_EARTH: case SlbT_TORCHDIRT: c = '.'; break;
                    case SlbT_WATER: c = '~'; break;
                    case SlbT_LAVA: c = '^'; break;
                    case SlbT_PATH: c = ' '; break;
                    case SlbT_CLAIMED: c = (o == p) ? '-' : '+'; break;
                    default: c = ((slb->kind >= SlbT_WALLDRAPE) && (slb->kind <= SlbT_DAMAGEDWALL)) ? '=' : '?'; break;
                    }
                }
            }
            row[n++] = c;
        }
        row[n] = '\0';
        SYNCLOG("AIHMAP p=%d row=%d |%s|", (int)p, dy + 40, row);
    }
}

static long aih_every = -1;

void world_aih_turn(void)
{
    {
        static char map_turns[200] = "";
        static int map_read = 0;
        if (!map_read)
        {
            const char *v = getenv("KFX_AIH_MAP");
            if (v != NULL)
                snprintf(map_turns, sizeof(map_turns), ",%s,", v);
            map_read = 1;
        }
        char key[24];
        snprintf(key, sizeof(key), ",%ld,", (long)game.play_gameturn);
        if ((map_turns[0] != '\0') && (strstr(map_turns, key) != NULL) && world_mode_active())
            for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
                if (player_exists(get_player(p)) && (p != PLAYER_GOOD) && (p != game.neutral_player_num) &&
                    (world_player_is_human(p) || world_keeper_of_player(p, NULL)))
                    aih_map_dump(p);
    }
    if (aih_every < 0)
    {
        const char *v = getenv("KFX_AIH");
        aih_every = (v != NULL) ? atol(v) : 0;
    }
    if ((aih_every <= 0) || !world_mode_active() || ((game.play_gameturn % (GameTurn)aih_every) != 0))
        return;
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
    {
        if (!(world_player_is_human(p) || world_keeper_of_player(p, NULL)) || !player_exists(get_player(p)))
            continue; /* (enemy keepers too: their rooms and Imps' work, 2026-12-02) */
        struct Dungeon *dungeon = get_players_num_dungeon(p);
        if (dungeon_invalid(dungeon))
            continue;
        const struct Computer2 *comp = get_computer_player(p);
        /* its creatures: levels */
        long levels = 0, n = 0;
        int maxlvl = 0;
        long guard = 0;
        for (ThingIndex i = dungeon->creatr_list_start; (i > 0) && (guard++ < CREATURES_COUNT);)
        {
            const struct Thing *t = thing_get(i);
            const struct CreatureControl *cctrl = creature_control_get_from_thing(t);
            if (thing_is_invalid(t) || creature_control_invalid(cctrl))
                break;
            i = cctrl->players_next_creature_idx;
            levels += cctrl->exp_level + 1;
            maxlvl = max(maxlvl, (int)cctrl->exp_level + 1);
            n++;
        }
        int jobs[3] = {0, 0, 0}, angry = 0;
        for (int m = 0; m < CREATURE_TYPES_MAX; m++)
            for (int j = 0; j < 3; j++)
            {
                jobs[j] += dungeon->guijob_all_creatrs_count[m][j];
                angry += dungeon->guijob_angry_creatrs_count[m][j];
            }
        char rooms[400] = "";
        for (RoomKind rk = 1; rk < game.conf.slab_conf.room_types_count; rk++)
        {
            const long slabs = get_room_slabs_count(p, rk);
            if (slabs > 0)
                snprintf(rooms + strlen(rooms), sizeof(rooms) - strlen(rooms), "%s%s:%ld", (rooms[0] != '\0') ? "," : "",
                    room_code_name(rk), slabs);
        }
        char tasks[300] = "";
        long ti = ((dungeon->computer_enabled & 0x01) && !computer_player_invalid(comp)) ? comp->task_idx : 0;
        for (int k = 0; (ti != 0) && (k < 16); k++)
        {
            const struct ComputerTask *ctask = get_computer_task(ti);
            if (computer_task_invalid(ctask))
                break;
            snprintf(tasks + strlen(tasks), sizeof(tasks) - strlen(tasks), "%s%d:%ld", (tasks[0] != '\0') ? "," : "",
                (int)ctask->ttype, (long)game.play_gameturn - (long)ctask->created_turn);
            ti = ctask->next_task;
        }
        int dig[4] = {0, 0, 0, 0}; /* its Imps' marked work: earth, gold, gems, the rest */
        for (long k = 0; k < min((long)dungeon->highest_task_number, (long)MAPTASKS_COUNT); k++)
        {
            const int kind = dungeon->task_list[k].kind;
            if (kind != SDDigTask_None)
                dig[(kind == SDDigTask_DigEarth) ? 0 : (kind == SDDigTask_MineGold) ? 1 : (kind == SDDigTask_MineGems) ? 2 : 3]++;
        }
        snprintf(tasks + strlen(tasks), sizeof(tasks) - strlen(tasks), " dig=%d/%d/%d/%d stack=%d", dig[0], dig[1], dig[2], dig[3],
            (int)dungeon->digger_stack_length);
        const struct Thing *heart = get_player_soul_container(p);
        const long heart_pm = thing_exists(heart) ? (long)heart->health : 0; /* (its health points) */
        if (world_undead_player(p))
        {
            char bars[600] = "";
            for (int i = 0; i < Ur_Count; ++i)
            {
                const struct GraveStatus g = grave_status(dungeon,i);
                const struct WgrItemInfo *kind = world_game_rules_item_for(&game.world_game_rules,world_undead_rule(i));
                const size_t at = strlen(bars);
                snprintf(bars+at,sizeof(bars)-at," %s=%d:%d/%d:%d:%d",kind->name,
                    g.model ? (int)dungeon->owned_creatures_of_model[g.model] : 0,g.energy,g.cost,g.order,(int)g.gate);
            }
            int stored = 0, capacity = 0;
            long limit = 0;
            for (RoomIndex r = dungeon->room_list_start[RoK_GRAVEYARD]; r > 0 && limit++ < ROOMS_COUNT; )
            {
                const struct Room *yard = room_get(r);
                if (room_is_invalid(yard)) break;
                stored += yard->used_capacity;
                capacity += yard->total_capacity;
                r = yard->next_of_owner;
            }
            SYNCLOG("AIHGRAVE t=%ld p=%d army=%d/%d bodies=%d/%d decayed=%ld attracted=%ld%s",
                (long)game.play_gameturn,(int)p,(int)dungeon->num_active_creatrs,(int)dungeon->max_creatures_attracted,
                stored,capacity,(long)dungeon->lvstats.graveyard_bodys,(long)dungeon->lvstats.creatures_attracted,bars);
        }
        const struct WorldPlayerStats *st = world_player_stats(p);
        SYNCLOG("AIH t=%ld p=%d on=%d model=%d imps=%d cre=%ld gold=%ld area=%ld dugfar=%lu lvl=%.2f maxlvl=%d angry=%d "
            "idle=%d work=%d fight=%d heart=%ld heroes=%lu kills=%lu hearts=%lu hearts_lost=%lu portals=%lu rooms=%s tasks=%s",
            (long)game.play_gameturn, (int)p, (int)(dungeon->computer_enabled & 0x01),
            computer_player_invalid(comp) ? -1 : (int)comp->model, (int)dungeon->num_active_diggers, n,
            (long)dungeon->total_money_owned, (long)dungeon->total_area, (unsigned long)st->dug_farthest,
            (n > 0) ? (double)levels / (double)n : 0.0, maxlvl, angry, jobs[0], jobs[1], jobs[2], heart_pm,
            (unsigned long)st->heroes_killed, (unsigned long)st->creatures_killed, (unsigned long)st->hearts,
            (unsigned long)st->hearts_lost, (unsigned long)st->portals, (rooms[0] != '\0') ? rooms : "-",
            (tasks[0] != '\0') ? tasks : "-");
    }
}

#ifdef __cplusplus
}
#endif
