/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_ruletest.c
 *     Endless world: rule tests, the rules each system promises the player, checked in a played world (see
 *     world_ruletest.h; runner tools/test-suite/run_rules.ps1).
 * @par How a scenario is written:
 *     One entry in rt_scenarios: a name, what the machine that plays the world does each turn (sets the scene, watches,
 *     checks) and what the player's own game checks (a joined game: single player's game on its built-in server). A
 *     check reports once (rt_check); a scenario ends with rt_done on each machine. Checks look at the game from outside
 *     the system they test: the player's creatures counted here (not by the system's own measure), raiders and wild
 *     creatures by what they are, places by distance. Each turn function runs only with KFX_RULETEST set; nothing here
 *     changes the game otherwise.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_ruletest.h"
#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bflib_basics.h"
#include "config.h"
#include "config_creature.h"
#include "config_terrain.h"
#include "config_trapdoor.h"
#include "config_crtrstates.h"
#include "creature_control.h"
#include "creature_jobs.h"
#include "creature_states.h"
#include "dungeon_data.h"
#include "game_legacy.h"
#include "map_blocks.h"
#include "map_data.h"
#include "power_hand.h"
#include "map_events.h"
#include "net_state.h"
#include "packets.h"
#include "player_data.h"
#include "player_instances.h"
#include "player_utils.h"
#include "room_data.h"
#include "slab_data.h"
#include "thing_creature.h"
#include "thing_data.h"
#include "thing_list.h"
#include "thing_doors.h"
#include "thing_navigate.h"
#include "thing_physics.h"
#include "map_columns.h"
#include "builtin_server.h"
#include "world_boss.h"
#include "world_daynight.h"
#include "world_game_menu.h"
#include "world_gen.h"
#include "world_grade.h"
#include "world_misdeeds.h"
#include "world_champion.h"
#include "world_pentagram.h"
#include "world_progress.h"
#include "world_siegecamp.h"
#include "world_siege_roles.h"
#include "local_camera.h"
#include "world_stream.h"
#include "world_game_rules.h"
#include "world_progress.h"
#include "world_threat.h"
#include "world_intimidate.h"
#include "world_wild.h"
#include "world_workshop.h"
#include "post_inc.h"

/******************************************************************************/
/* the framework */

struct RtScenario {
    const char *name;
    void (*server_turn)(void);       /* the machine that plays the world (single player's built-in server) */
    void (*client_turn)(void);       /* the player's own game; NULL: the server's checks are all */
    void (*wild_spawned)(const struct Thing *thing);
};

static const struct RtScenario *rt_scen(void);

#define RT_MAX_CHECKS 48
static char rt_reported[RT_MAX_CHECKS][48];
static int rt_reported_n = 0;
static TbBool rt_finished = false;

static TbBool rt_already(const char *check)
{
    for (int i = 0; i < rt_reported_n; i++)
        if (strcmp(rt_reported[i], check) == 0)
            return true;
    return false;
}

/** Reports a check once: "RULE <scenario>.<check> PASS|FAIL <detail>". Later reports of the same check are dropped. */
static void rt_check(const char *check, TbBool pass, const char *fmt, ...)
{
    const struct RtScenario *sc = rt_scen();
    if ((sc == NULL) || rt_already(check))
        return;
    if (rt_reported_n < RT_MAX_CHECKS)
    {
        snprintf(rt_reported[rt_reported_n], sizeof(rt_reported[0]), "%s", check);
        rt_reported_n++;
    }
    char detail[320];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(detail, sizeof(detail), fmt, ap);
    va_end(ap);
    SYNCLOG("RULE %s.%s %s %s", sc->name, check, pass ? "PASS" : "FAIL", detail);
}

/** A value the runner compares between the two machines: "RULEVAL <scenario>.<name> <value>". */
static void rt_value(const char *name, const char *fmt, ...)
{
    const struct RtScenario *sc = rt_scen();
    if (sc == NULL)
        return;
    char v[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(v, sizeof(v), fmt, ap);
    va_end(ap);
    SYNCLOG("RULEVAL %s.%s %s", sc->name, name, v);
}

/** The scenario is over on this machine: "RULE <scenario> DONE (<machine>)". */
static void rt_done(void)
{
    const struct RtScenario *sc = rt_scen();
    if ((sc == NULL) || rt_finished)
        return;
    rt_finished = true;
    SYNCLOG("RULE %s DONE (%s)", sc->name, netstate_is_client() ? "the player's game" : "the world's machine"); /* mp: test */
}

/** The human keeper the world's machine plays for: the first seated human with a heart; -1 none yet. */
static PlayerNumber rt_human(void)
{
    for (PlayerNumber p = 0; (p < PLAYERS_COUNT) && (p < PLAYERS_MAX); p++)
        if (world_player_is_human(p) && thing_exists(find_players_dungeon_heart(p)))
            return p;
    return -1;
}

static TbBool rt_heart_slab(PlayerNumber p, MapSlabCoord *x, MapSlabCoord *y)
{
    const struct Thing *heart = find_players_dungeon_heart(p);
    if (!thing_exists(heart))
        return false;
    *x = subtile_slab(heart->mappos.x.stl.num);
    *y = subtile_slab(heart->mappos.y.stl.num);
    return true;
}

static double rt_slabs_between(const struct Thing *t, MapSlabCoord x, MapSlabCoord y)
{
    const double dx = (double)subtile_slab(t->mappos.x.stl.num) - (double)x;
    const double dy = (double)subtile_slab(t->mappos.y.stl.num) - (double)y;
    return sqrt(dx * dx + dy * dy);
}

/** The keeper's fighting creatures, counted here (not by world_threat.c): its creatures that are not Imps (not on its
 *  digger list) and not a view's floating spirit; their power summed as the threat measure prices one creature. */
static int rt_fighters(PlayerNumber p, double *power)
{
    int n = 0;
    double pw = 0.0;
    const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex i = list->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
    {
        struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        i = t->next_of_class;
        if (t->owner != p)
            continue;
        const struct CreatureControl *cctrl = creature_control_get_from_thing(t);
        if (creature_control_invalid(cctrl) || flag_is_set(cctrl->creature_state_flags, TF2_Spectator) ||
            creature_is_for_dungeon_diggers_list(t))
            continue;
        n++;
        pw += world_threat_power(t->model, (int)cctrl->exp_level + 1);
    }
    if (power != NULL)
        *power = pw;
    return n;
}

/** n creatures of a kind at a level in the keeper's heart room. */
static int rt_give(PlayerNumber p, const char *kind, int n, int level)
{
    const struct Thing *heart = find_players_dungeon_heart(p);
    const long model = get_id(creature_desc, kind);
    if (!thing_exists(heart) || (model <= 0))
        return 0;
    int made = 0;
    for (int i = 0; i < n; i++)
    {
        struct Coord3d pos = heart->mappos;
        pos.x.val += (MapCoordDelta)((i % 3) - 1) * 2 * COORD_PER_STL;
        pos.y.val += (MapCoordDelta)(2 + (i / 3)) * COORD_PER_STL;
        pos.z.val = 0;
        struct Thing *c = create_creature(&pos, (ThingModel)model, p);
        if (thing_is_invalid(c))
            continue;
        if (level > 1)
            init_creature_level(c, (CrtrExpLevel)(level - 1));
        made++;
    }
    return made;
}

/** The player's own game: run the world fast (the owner's speed, as its speed key sends it), once it is in. */
static void rt_client_speed(void)
{
    static int speed = -1, times = 0;
    static GameTurn sent = 0;
    if (speed < 0)
    {
        const char *v = getenv("KFX_RULETEST_SPEED");
        speed = (v != NULL) ? atoi(v) : 8;
        if ((speed < 0) || (speed > 64))
            speed = 8;
    }
    if ((speed == 0) || (times >= 3) || !builtin_server_playing() || (game.play_gameturn < 20))
        return;
    if ((sent != 0) && (game.play_gameturn < sent + 400))
        return; /* (sent three times, 400 turns apart: a packet carries one action a turn) */
    struct PlayerInfo *player = get_my_player();
    if (player_invalid(player))
        return;
    local_state.fast_forward = speed;
    set_players_packet_action(player, PckA_BuiltinSpeed, speed, 0, 0, 0);
    sent = game.play_gameturn;
    times++;
    SYNCLOG("Rule test: the world runs at x%d", speed);
}

/******************************************************************************/
/* raids: no raid while the dungeon has only Imps; one comes once it has a creature; raiders land 40+ slabs out; a raid
   is no stronger than the army allows; the player's own game is sent the raiders (the map's blinking dots) */

#define RT_RAID_GIVE 1950          /* day 1 is 2000 turns of light here (KFX_WORLD_DAYNIGHT=2000,600) */
#define RT_RAID_WAIT 1300          /* turns a raid may take to come once the dungeon has a creature */
#define RT_RAID_LAND_MIN 40        /* slabs (raid rules 2026-11-13: land ~60 slabs out, never nearer than 40) */
#define RT_RAID_MAX_SEEN 256

static struct {
    GameTurn army_turn;            /* the first turn the dungeon had a creature (0: not yet) */
    GameTurn raid_turn;            /* the first turn a raider for the player was seen after that */
    int before;                    /* raiders seen while the dungeon had only Imps */
    double army_power;             /* the army's power when the raid came */
    int seen;
    ThingIndex seen_idx[RT_RAID_MAX_SEEN];
    int32_t seen_made[RT_RAID_MAX_SEEN];
    double seen_power, nearest;
    int heroes;
} rr;

static TbBool rr_new(const struct Thing *t)
{
    for (int i = 0; i < rr.seen; i++)
        if ((rr.seen_idx[i] == t->index) && (rr.seen_made[i] == t->creation_turn))
            return false;
    if (rr.seen < RT_RAID_MAX_SEEN)
    {
        rr.seen_idx[rr.seen] = t->index;
        rr.seen_made[rr.seen] = t->creation_turn;
        rr.seen++;
    }
    return true;
}

/** The keeper's creature cap, and the raids' modifier for it (the user, 2026-12-09: +1% a creature the cap allows over
 *  10). */
static int rt_cap(PlayerNumber p)
{
    struct Dungeon *dungeon = get_players_num_dungeon(p);
    return dungeon_invalid(dungeon) ? 10 : (int)dungeon->max_creatures_attracted;
}

static double rt_cap_mod(PlayerNumber p)
{
    return 1.0 + 0.01 * (double)max(0, rt_cap(p) - 10);
}

static void rt_raids_server(void)
{
    const PlayerNumber h = rt_human();
    MapSlabCoord hx, hy;
    if ((h < 0) || !rt_heart_slab(h, &hx, &hy))
        return;
    const GameTurn now = game.play_gameturn;
    double army_power = 0.0;
    const int fighters = rt_fighters(h, &army_power);
    if ((fighters > 0) && (rr.army_turn == 0))
    {
        rr.army_turn = now;
        SYNCLOG("Rule test: player %d's dungeon has %d creature(s) at turn %lu", (int)h, fighters, (unsigned long)now);
    }
    if ((now == RT_RAID_GIVE) && (rr.army_turn == 0))
        SYNCLOG("Rule test: %d creatures given to player %d", rt_give(h, "ORC", 2, 3) + rt_give(h, "TROLL", 1, 3), (int)h);
    /* the raiders for this player */
    const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex i = list->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
    {
        struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        i = t->next_of_class;
        if (world_raid_hero_target(t) != h)
            continue;
        if (!rr_new(t))
            continue;
        if (rr.army_turn == 0)
        {
            rr.before++;
            continue;
        }
        if (rr.raid_turn == 0)
        {
            rr.raid_turn = now;
            rr.army_power = army_power;
            rr.nearest = 1e9;
        }
        if (now <= rr.raid_turn + 100) /* the raid's parties (they land in one turn, a late third one later) */
        {
            const struct CreatureControl *cctrl = creature_control_get_from_thing(t);
            const double d = rt_slabs_between(t, hx, hy);
            if (d < rr.nearest)
                rr.nearest = d;
            rr.seen_power += world_threat_power(t->model, creature_control_invalid(cctrl) ? 1 : (int)cctrl->exp_level + 1);
            rr.heroes++;
        }
    }
    if ((rr.army_turn == 0) && (rr.before > 0))
        rt_check("waits_for_army", false, "%d raider(s) came at turn %lu while player %d had only Imps", rr.before,
            (unsigned long)now, (int)h);
    if (rr.army_turn != 0)
        rt_check("waits_for_army", rr.before == 0, "%d raider(s) came while player %d had only Imps (the dungeon's first "
            "creature at turn %lu)", rr.before, (int)h, (unsigned long)rr.army_turn);
    if ((rr.raid_turn != 0) && (now == rr.raid_turn + 101))
    {
        rt_check("raid_comes", true, "raiders for player %d at turn %lu, %lu turns after its first creature", (int)h,
            (unsigned long)rr.raid_turn, (unsigned long)(rr.raid_turn - rr.army_turn));
        rt_check("lands_away", rr.nearest >= RT_RAID_LAND_MIN, "the nearest of %d raiders landed %.0f slabs from the "
            "heart (%d at least)", rr.heroes, rr.nearest, RT_RAID_LAND_MIN);
        /* the budget: the army's power x the curve of the dungeon's own days (half on its first day, +5% a day, at most
           1.2) x the last raids' adjustment (at most 1.3); the first party always comes, its heroes lowered to fit, so
           a party of two may stand over it */
        double curve = 0.5 + 0.05 * (double)(world_seat_day(h) - 1);
        curve = (curve > 1.2) ? 1.2 : (curve < 0.5) ? 0.5 : curve;
        const double most = rr.army_power * curve * 1.3 * rt_cap_mod(h); /* (x the creature cap's modifier, 2026-12-09) */
        rt_check("fits_army", (rr.seen_power <= most + 0.5) || (rr.heroes <= 2), "%d raiders of power %.1f against an "
            "army of power %.1f (%.1f at most)", rr.heroes, rr.seen_power, rr.army_power, most);
        rt_done();
    }
    if ((rr.army_turn != 0) && (rr.raid_turn == 0) && (now > max(rr.army_turn, (GameTurn)1000) + RT_RAID_WAIT))
    {
        rt_check("raid_comes", false, "no raider for player %d in %d turns after its first creature (turn %lu)", (int)h,
            RT_RAID_WAIT, (unsigned long)rr.army_turn);
        rt_done();
    }
}

static void rt_raids_client(void)
{
    static GameTurn first = 0;
    const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    int n = 0;
    for (ThingIndex i = list->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
    {
        struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        i = t->next_of_class;
        if (world_raid_hero(t)) /* the map's dots: frontmenu_ingame_map.c, gui_parchment.c */
            n++;
    }
    if ((n > 0) && (first == 0))
    {
        first = game.play_gameturn;
        rt_check("player_sees_raiders", true, "the player's game holds %d raider(s) at turn %lu (their dots on the map)",
            n, (unsigned long)first);
    }
    if ((first != 0) && (game.play_gameturn > first + 40))
        rt_done();
    if ((first == 0) && (game.play_gameturn > RT_RAID_GIVE + RT_RAID_WAIT + 200))
    {
        rt_check("player_sees_raiders", false, "no raider reached the player's game by turn %lu",
            (unsigned long)game.play_gameturn);
        rt_done();
    }
}

/******************************************************************************/
/* Wild Packs: no pack while the dungeon has only Imps; Start again restarts the dungeon's pack clocks: no pack for a
   whole gap after it, though the old clocks had long been due (the dungeon had only Imps till then, so none came); a
   pack comes once the gap is over; a pack is no stronger than the army x the day curve (half on its first day).
   (2026-12-09: the first version reset right after a pack and used a gap shorter than a pack takes to come once due,
   so a Start again that kept the old clocks passed too: checked by running it with the clocks broken.) */

#define RT_WILD_GAP 3000           /* KFX_WORLD_PACKGAP=3000 in the runner: longer than a pack takes to come once due
                                      (1,000-1,600 turns seen), so packs on the old clocks would come inside it */
#define RT_WILD_RESET (RT_WILD_GAP + 200) /* Start again then: both clocks of the dungeon's start long due */
#define RT_WILD_WAIT 3000          /* turns a pack may take to come once due */

static struct {
    GameTurn given;                /* creatures given after Start again */
    GameTurn first_pack, reset_turn;
    int packs, over_budget, imps_only_packs, early_after_reset;
    GameTurn pack_turn;            /* the turn of the pack being added up */
    double pack_power, army_power;
    int pack_n, army_n;
    long pack_day;
} rw;

/** The keeper whose heart is nearest (the keeper a pack there counts for), -1 none. */
static PlayerNumber rt_nearest_heart(const struct Thing *t)
{
    PlayerNumber best = -1;
    double best_d = 1e18;
    for (PlayerNumber p = 0; (p < PLAYERS_COUNT) && (p < PLAYERS_MAX); p++)
    {
        MapSlabCoord x, y;
        if (!rt_heart_slab(p, &x, &y))
            continue;
        const double d = rt_slabs_between(t, x, y);
        if (d < best_d)
        {
            best_d = d;
            best = p;
        }
    }
    return best;
}

static void rt_wild_spawned(const struct Thing *thing)
{
    const PlayerNumber h = rt_human();
    if ((h < 0) || (rt_nearest_heart(thing) != h))
        return; /* (a pack by a computer keeper's heart counts for it) */
    if (rw.pack_turn != game.play_gameturn)
    {
        rw.pack_turn = game.play_gameturn;
        rw.pack_power = 0.0;
        rw.pack_n = 0;
        rw.army_n = rt_fighters(h, &rw.army_power);
        rw.pack_day = world_seat_day(h);
    }
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    rw.pack_power += world_threat_power(thing->model, creature_control_invalid(cctrl) ? 1 : (int)cctrl->exp_level + 1);
    rw.pack_n++;
}

/** The pack made this turn (if any), checked once the turn's packs are made. */
static void rt_wild_pack_done(PlayerNumber h)
{
    if ((rw.pack_turn != game.play_gameturn) || (rw.pack_n == 0))
        return;
    rw.packs++;
    double curve = 0.5 + 0.05 * (double)(rw.pack_day - 1);
    if (curve > 1.2)
        curve = 1.2;
    if (curve < 0.5)
        curve = 0.5;
    const double most = rw.army_power * curve;
    SYNCLOG("Rule test: a pack of %d (power %.1f) for player %d on its day %ld; its army: %d creatures of power %.1f, "
        "the pack may have %.1f", rw.pack_n, rw.pack_power, (int)h, rw.pack_day, rw.army_n, rw.army_power, most);
    if (rw.army_n == 0)
        rw.imps_only_packs++;
    else if (rw.pack_power > most + 0.5)
    {
        rw.over_budget++;
        rt_check("fits_army", false, "a pack of %d of power %.1f at turn %lu: the army's power %.1f x %.2f allows %.1f",
            rw.pack_n, rw.pack_power, (unsigned long)rw.pack_turn, rw.army_power, curve, most);
    }
    if ((rw.reset_turn != 0) && (rw.army_n > 0) && (rw.first_pack == 0))
    {
        if (game.play_gameturn < rw.reset_turn + RT_WILD_GAP - 10)
            rw.early_after_reset++;
        else
            rw.first_pack = game.play_gameturn;
    }
    rw.pack_n = 0;
}

static void rt_wild_server(void)
{
    const PlayerNumber h = rt_human();
    if (h < 0)
        return;
    const GameTurn now = game.play_gameturn;
    rt_wild_pack_done(h);
    if (rw.imps_only_packs > 0)
        rt_check("no_pack_imps_only", false, "%d pack(s) came for player %d while it had only Imps", rw.imps_only_packs,
            (int)h);
    if ((rw.reset_turn == 0) && (now == RT_WILD_RESET))
    {
        rt_check("no_pack_imps_only", rw.imps_only_packs == 0, "no pack for player %d while it had only Imps, to turn %lu "
            "(its pack clocks due from turn %d)", (int)h, (unsigned long)now, RT_WILD_GAP);
        char why[128] = "";
        const TbBool ok = world_seat_reset(h, why, sizeof(why));
        rw.reset_turn = now;
        SYNCLOG("Rule test: player %d starts again (as Start again): %s %s", (int)h, ok ? "ok" : "refused", why);
        if (!ok)
        {
            rt_check("reset_waits_gap", false, "Start again was refused: %s", why);
            rt_done();
        }
        return;
    }
    if ((rw.reset_turn != 0) && (rw.given == 0) && (now >= rw.reset_turn + 10))
    {
        rw.given = now;
        SYNCLOG("Rule test: %d creatures given to player %d after Start again", rt_give(h, "ORC", 2, 2) +
            rt_give(h, "TROLL", 2, 2), (int)h);
    }
    if ((rw.reset_turn != 0) && (now == rw.reset_turn + RT_WILD_GAP - 10))
        rt_check("reset_waits_gap", rw.early_after_reset == 0, "%d pack(s) for player %d in the %d turns after Start "
            "again (the old clocks were due)", rw.early_after_reset, (int)h, RT_WILD_GAP - 10);
    if ((rw.first_pack != 0) && (now >= rw.first_pack + 2))
    {
        rt_check("pack_comes", true, "a pack for player %d %lu turns after Start again (the gap %d)", (int)h,
            (unsigned long)(rw.first_pack - rw.reset_turn), RT_WILD_GAP);
        rt_check("fits_army", rw.over_budget == 0, "%d pack(s) for player %d, none stronger than its army allows",
            rw.packs, (int)h);
        rt_done();
    }
    if ((rw.reset_turn != 0) && (rw.first_pack == 0) && (now > rw.reset_turn + RT_WILD_GAP + RT_WILD_WAIT))
    {
        rt_check("pack_comes", false, "no pack for player %d in %d turns after Start again", (int)h,
            RT_WILD_GAP + RT_WILD_WAIT);
        rt_done();
    }
}

/******************************************************************************/
/* the biome grading on the player's game: the biome its server finds under the player's view (the player's game knows
   no seed: its own generator would give another world's biomes, audit 2026-12-09 13-1) */

#define RT_BIOME_AT 400

static void rt_biome_server(void)
{
    const PlayerNumber h = rt_human();
    if ((h < 0) || (game.play_gameturn != RT_BIOME_AT))
        return;
    const struct PlayerInfo *player = get_player(h);
    MapSlabCoord sx, sy;
    if (!world_user_view_slab(get_player_primary_user(player), &sx, &sy))
    {
        rt_check("view_found", false, "player %d's view isn't known at turn %d", (int)h, RT_BIOME_AT);
        rt_done();
        return;
    }
    const int biome = world_biome_at_engine_slab(sx, sy);
    rt_check("view_found", true, "player %d's view at slab (%d,%d): %s", (int)h, (int)sx, (int)sy,
        ((biome >= 0) && (biome < WgB_COUNT)) ? wg_biome_name(biome) : "no biome");
    rt_value("view_biome", "%d", biome);
    rt_done();
}

static void rt_biome_client(void)
{
    /* (the first turn this game sees from then on: a built-in server fast-forwarding sends some turns, not all) */
    static TbBool done = false;
    if (done || (game.play_gameturn < RT_BIOME_AT + 16))
        return;
    done = true;
    struct WorldGrade g;
    world_grade_current(&g); /* (the renderer asks each frame; the software one never does) */
    const int biome = world_grade_biome_used();
    rt_check("grade_known", (biome >= 0) && (biome < WgB_COUNT), "the player's game grades by %s",
        ((biome >= 0) && (biome < WgB_COUNT)) ? wg_biome_name(biome) : "nothing");
    rt_value("view_biome", "%d", biome);
    rt_done();
}

/******************************************************************************/
/* shared by the scenarios below */

/** The keeper's creatures: all of them (Imps too), its Imps, and the sum of their levels. */
static int rt_creatures(PlayerNumber p, int *imps, int *levels)
{
    int n = 0, im = 0, lv = 0;
    const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex i = list->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
    {
        struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        i = t->next_of_class;
        const struct CreatureControl *cctrl = creature_control_get_from_thing(t);
        if ((t->owner != p) || creature_control_invalid(cctrl) || flag_is_set(cctrl->creature_state_flags, TF2_Spectator))
            continue;
        n++;
        if (creature_is_for_dungeon_diggers_list(t))
            im++;
        lv += (int)cctrl->exp_level + 1;
    }
    if (imps != NULL)
        *imps = im;
    if (levels != NULL)
        *levels = lv;
    return n;
}

/** The keeper's creature of a kind at a level (the first found), or NULL. */
static struct Thing *rt_find_creature(PlayerNumber p, const char *kind, int level)
{
    const long model = get_id(creature_desc, kind);
    const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex i = list->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
    {
        struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        i = t->next_of_class;
        const struct CreatureControl *cctrl = creature_control_get_from_thing(t);
        if ((t->owner == p) && (t->model == model) && !creature_control_invalid(cctrl) && ((int)cctrl->exp_level + 1 == level))
            return t;
    }
    return NULL;
}

/** A trap or door standing on an engine slab, or NULL. */
static struct Thing *rt_trapdoor_at(ThingClass cls, MapSlabCoord x, MapSlabCoord y)
{
    const struct StructureList *list = get_list_for_thing_class(cls);
    long guard = 0;
    for (ThingIndex i = list->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
    {
        struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        i = t->next_of_class;
        if ((subtile_slab(t->mappos.x.stl.num) == x) && (subtile_slab(t->mappos.y.stl.num) == y))
            return t;
    }
    return NULL;
}

static void rt_slab(PlayerNumber p, MapSlabCoord x, MapSlabCoord y, SlabKind kind)
{
    place_slab_type_on_map(kind, slab_subtile_center(x), slab_subtile_center(y), p, 0);
    set_slab_explored(p, x, y);
}

/** Equal, letter case aside. */
static TbBool rt_same_name(const char *a, const char *b)
{
    if ((a == NULL) || (b == NULL))
        return false;
    for (; (*a != '\0') && (*b != '\0'); a++, b++)
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
    return (*a == '\0') && (*b == '\0');
}

/******************************************************************************/
/* workshop: a trap or door is paid in gold when it is placed, the price the panel shows (Workshop purchases
   2026-12-03); one sold gives back what the panel says it is worth: all it cost while it is a plan (its box not yet
   brought), half once it is built */

#define RT_WS_AT 300

static struct {
    MapSlabCoord tx, ty, dx, dy;
    GoldAmount trap_price, door_price;
} rws;

static void rt_workshop_sell(PlayerNumber h, ThingClass cls, const char *check, const char *what)
{
    struct Dungeon *dungeon = get_players_num_dungeon(h);
    const MapSlabCoord x = (cls == TCls_Trap) ? rws.tx : rws.dx, y = (cls == TCls_Trap) ? rws.ty : rws.dy;
    const GoldAmount price = (cls == TCls_Trap) ? rws.trap_price : rws.door_price;
    struct Thing *thing = rt_trapdoor_at(cls, x, y);
    GoldAmount value = -1;
    if (thing_is_invalid(thing) || !world_trapdoor_sell_value(thing, &value))
    {
        rt_check(check, false, "the %s isn't there to sell, or has no sell value", what);
        return;
    }
    const TbBool built = (cls == TCls_Trap) ? ((thing->trap.plan & 0x80) != 0) : !world_door_is_plan(thing);
    const GoldAmount g0 = dungeon->total_money_owned;
    const TbBool ok = (cls == TCls_Trap) ?
        player_sell_trap_at_subtile(h, slab_subtile_center(x), slab_subtile_center(y), true) :
        player_sell_door_at_subtile(h, slab_subtile_center(x), slab_subtile_center(y));
    const GoldAmount back = dungeon->total_money_owned - g0;
    const GoldAmount want = built ? price / 2 : price;
    rt_check(check, ok && (back == value) && (value == want), "the %s (%s) sold %s: %ld gold back, the panel's value %ld, "
        "its price %ld", what, built ? "built" : "a plan", ok ? "" : "REFUSED", (long)back, (long)value, (long)price);
}

static void rt_workshop_server(void)
{
    const PlayerNumber h = rt_human();
    MapSlabCoord hx, hy;
    if ((h < 0) || !rt_heart_slab(h, &hx, &hy))
        return;
    const long t = (long)game.play_gameturn;
    struct Dungeon *dungeon = get_players_num_dungeon(h);
    const ThingModel lightning = (ThingModel)get_id(trap_desc, "LIGHTNING");
    const ThingModel wood = (ThingModel)get_id(door_desc, "WOOD");
    if (t == RT_WS_AT)
    {
        /* a corridor north out of the heart room, claimed ground between walls, as a player digs one; the two kinds
           known (as a book or the Workshop's research gives them) and gold to pay */
        const int hroom = get_slabmap_block(hx, hy)->room_index;
        int n = 1;
        while ((n < 6) && (get_slabmap_block(hx, hy - n)->room_index == hroom))
            n++;
        for (int d = n; d < n + 6; d++)
        {
            rt_slab(h, hx, hy - d, SlbT_CLAIMED);
            rt_slab(h, hx - 1, hy - d, SlbT_WALLDRAPE);
            rt_slab(h, hx + 1, hy - d, SlbT_WALLDRAPE);
        }
        rt_slab(h, hx, hy - n - 6, SlbT_WALLDRAPE);
        rws.tx = hx;
        rws.ty = hy - n - 1;
        rws.dx = hx;
        rws.dy = hy - n - 3;
        dungeon->mnfct_info.trap_build_flags[lightning] |= MnfBldF_Manufacturable;
        dungeon->mnfct_info.door_build_flags[wood] |= MnfBldF_Manufacturable;
        player_add_offmap_gold(h, 100000);
        game.map_changed_for_navigation = 1;
        SYNCLOG("Rule test: a corridor for player %d north of its heart; trap slab (%d,%d), door slab (%d,%d)", (int)h,
            (int)rws.tx, (int)rws.ty, (int)rws.dx, (int)rws.dy);
    } else if (t == RT_WS_AT + 10)
    {
        rws.trap_price = world_trapdoor_price(h, TCls_Trap, lightning);
        GoldAmount g0 = dungeon->total_money_owned;
        TbBool ok = player_place_trap_at(slab_subtile_center(rws.tx), slab_subtile_center(rws.ty), h, lightning);
        GoldAmount paid = g0 - dungeon->total_money_owned;
        rt_check("trap_paid", ok && (rws.trap_price > 0) && (paid == rws.trap_price), "a Lightning Trap %s: %ld gold paid, "
            "the price shown %ld", ok ? "placed" : "REFUSED", (long)paid, (long)rws.trap_price);
        rws.door_price = world_trapdoor_price(h, TCls_Door, wood);
        g0 = dungeon->total_money_owned;
        ok = player_place_door_at(slab_subtile_center(rws.dx), slab_subtile_center(rws.dy), h, wood);
        paid = g0 - dungeon->total_money_owned;
        rt_check("door_paid", ok && (rws.door_price > 0) && (paid == rws.door_price), "a Wooden Door %s: %ld gold paid, "
            "the price shown %ld", ok ? "placed" : "REFUSED", (long)paid, (long)rws.door_price);
    } else if (t == RT_WS_AT + 30)
    {
        rt_workshop_sell(h, TCls_Trap, "trap_sold_back", "Lightning Trap");
        rt_workshop_sell(h, TCls_Door, "door_sold_back", "Wooden Door");
        rt_done();
    }
}

/******************************************************************************/
/* levels: a keeper's creatures never pass the level cap (5 x its Training Room's level, progression rework); training
   raises a creature's experience below the cap */

#define RT_LV_AT 300
#define RT_LV_RUN 3000

static struct {
    ThingIndex idx[4];
    long xp0[4];
    int lv0[4];
    int cap0, over, highest;
    char over_what[96];
} rlv;

static void rt_levels_server(void)
{
    const PlayerNumber h = rt_human();
    MapSlabCoord hx, hy;
    if ((h < 0) || !rt_heart_slab(h, &hx, &hy))
        return;
    const long t = (long)game.play_gameturn;
    if (t == RT_LV_AT)
    {
        /* a 3x3 Training Room east of the heart, gold for the training, four creatures sent to train: two a level
           below the cap, two at it */
        const RoomKind traink = (RoomKind)get_id(room_desc, "TRAINING");
        int slabs = 0;
        for (int dy = -1; dy <= 1; dy++)
            for (int dx = 4; dx <= 6; dx++)
            {
                rt_slab(h, hx + dx, hy + dy, SlbT_CLAIMED);
                if (!room_is_invalid(place_room(h, traink, slab_subtile_center(hx + dx), slab_subtile_center(hy + dy))))
                    slabs++;
            }
        player_add_offmap_gold(h, 200000);
        game.map_changed_for_navigation = 1;
        rlv.cap0 = world_creature_level_cap(h);
        static const char *const kinds[4] = {"TROLL", "ORC", "TROLL", "ORC"};
        int sent = 0;
        for (int k = 0; k < 4; k++)
        {
            const int level = (k < 2) ? max(1, rlv.cap0 - 1) : max(1, rlv.cap0);
            struct Coord3d pos;
            pos.x.val = subtile_coord_center(slab_subtile_center(hx + 5));
            pos.y.val = subtile_coord_center(slab_subtile_center(hy));
            pos.z.val = 0;
            struct Thing *c = create_creature(&pos, (ThingModel)get_id(creature_desc, kinds[k]), h);
            if (thing_is_invalid(c))
                continue;
            if (level > 1)
                init_creature_level(c, (CrtrExpLevel)(level - 1));
            const struct CreatureControl *cctrl = creature_control_get_from_thing(c);
            rlv.idx[k] = c->index;
            rlv.lv0[k] = (int)cctrl->exp_level + 1;
            rlv.xp0[k] = (long)cctrl->exp_points;
            if (send_creature_to_job_for_player(c, h, Job_TRAIN))
                sent++;
        }
        rt_value("cap", "%d", rlv.cap0);
        SYNCLOG("Rule test: a Training Room of %d slabs for player %d, its level cap %d; %d of 4 creatures sent to train",
            slabs, (int)h, rlv.cap0, sent);
        return;
    }
    if ((t < RT_LV_AT) || ((t % 8) != 0))
        return;
    /* every creature of the keeper, every 8 turns: none above the cap of now (rooms level by time: it may rise) */
    const int cap = world_creature_level_cap(h);
    const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex i = list->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
    {
        struct Thing *c = thing_get(i);
        if (thing_is_invalid(c))
            break;
        i = c->next_of_class;
        const struct CreatureControl *cctrl = creature_control_get_from_thing(c);
        if ((c->owner != h) || creature_control_invalid(cctrl))
            continue;
        const int lv = (int)cctrl->exp_level + 1;
        rlv.highest = max(rlv.highest, lv);
        if ((cap > 0) && (lv > cap) && (rlv.over++ == 0))
            snprintf(rlv.over_what, sizeof(rlv.over_what), "%s index %d at level %d over the cap %d at turn %ld",
                thing_model_name(c), (int)c->index, lv, cap, t);
    }
    if (t < RT_LV_AT + RT_LV_RUN)
        return;
    int rose = 0, below = 0;
    char line[200];
    int len = 0;
    line[0] = 0;
    for (int k = 0; k < 4; k++)
    {
        struct Thing *c = thing_get(rlv.idx[k]);
        const struct CreatureControl *cctrl = thing_exists(c) ? creature_control_get_from_thing(c) : NULL;
        if ((cctrl == NULL) || creature_control_invalid(cctrl) || (c->owner != h))
            continue;
        if (rlv.lv0[k] < rlv.cap0)
        {
            below++;
            if (((int)cctrl->exp_level + 1 > rlv.lv0[k]) || ((long)cctrl->exp_points > rlv.xp0[k]))
                rose++;
        }
        if (len < (int)sizeof(line) - 40)
            len += snprintf(line + len, sizeof(line) - len, "%s L%d->L%d xp %ld->%ld; ", thing_model_name(c), rlv.lv0[k],
                (int)cctrl->exp_level + 1, rlv.xp0[k], (long)cctrl->exp_points);
    }
    rt_check("training_raises", (below > 0) && (rose > 0), "%d of %d trainees below the cap gained: %s", rose, below, line);
    if (rlv.over == 0)
        rt_check("cap_holds", rlv.highest > 0, "no creature of player %d above its cap (%d at the start, %d now) in %d "
            "turns; the highest level seen %d", (int)h, rlv.cap0, cap, RT_LV_RUN, rlv.highest);
    else
        rt_check("cap_holds", false, "%d times above the cap; the first: %s", rlv.over, rlv.over_what);
    rt_done();
}

/******************************************************************************/
/* names: a creature's name shows only once its keeper renamed it, and only from level 10 (creature names rule): one
   never renamed shows none, a level-5 one can't be renamed, a level-10 one is, and the player's game shows the name */

#define RT_NM_AT 200
#define RT_NM_NAME "Grimtooth"
#define RT_NM_LOW "Lowly"

static int rt_names_shown(PlayerNumber p, char *first, size_t n)
{
    int shown = 0;
    const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex i = list->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
    {
        struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        i = t->next_of_class;
        const char *name = (t->owner == p) ? world_misdeeds_shown_name(t) : NULL;
        if (name == NULL)
            continue;
        if (shown++ == 0)
            snprintf(first, n, "%s '%s'", thing_model_name(t), name);
    }
    return shown;
}

static void rt_names_check(PlayerNumber p)
{
    struct Thing *hi = rt_find_creature(p, "ORC", 10), *lo = rt_find_creature(p, "TROLL", 5);
    const char *hn = (hi != NULL) ? world_misdeeds_shown_name(hi) : NULL;
    const char *ln = (lo != NULL) ? world_misdeeds_shown_name(lo) : NULL;
    rt_check("renamed_shown", rt_same_name(hn, RT_NM_NAME), "the level-10 Orc renamed '%s' shows '%s'", RT_NM_NAME,
        (hi == NULL) ? "(no such creature)" : (hn != NULL) ? hn : "no name");
    rt_check("low_not_renamed", (lo != NULL) && (ln == NULL), "the level-5 Troll renamed '%s' shows %s", RT_NM_LOW,
        (lo == NULL) ? "(no such creature)" : (ln != NULL) ? ln : "no name");
    rt_value("name", "%s", (hn != NULL) ? hn : "-");
}

static void rt_names_server(void)
{
    const PlayerNumber h = rt_human();
    if (h < 0)
        return;
    const long t = (long)game.play_gameturn;
    if (t == RT_NM_AT)
    {
        rt_give(h, "ORC", 1, 10);
        rt_give(h, "TROLL", 1, 5);
        SYNCLOG("Rule test: a level-10 Orc and a level-5 Troll for player %d", (int)h);
    } else if (t == RT_NM_AT + 400)
    {
        rt_names_check(h);
        rt_done();
    }
}

static void rt_names_client(void)
{
    /* each step on the first turn this game sees from then on (a built-in server fast-forwarding sends some turns, not
       all; 2026-12-11), one step a turn, and a rename only once the last one's packet has gone */
    static int stage = 0;
    const long t = (long)game.play_gameturn;
    const PlayerNumber me = my_player_number;
    if ((stage == 0) && (t >= RT_NM_AT + 60))
    {
        stage = 1;
        char first[80] = "";
        const int shown = rt_names_shown(me, first, sizeof(first));
        rt_check("unrenamed_hidden", shown == 0, "%d of the player's creatures show a name before any was renamed%s%s", shown,
            (shown > 0) ? ": " : "", first);
        world_misdeeds_test_rename(rt_find_creature(me, "ORC", 10), RT_NM_NAME);
    } else if ((stage == 1) && (t >= RT_NM_AT + 80) && (get_local_packet()->action == PckA_None))
    {
        stage = 2;
        world_misdeeds_test_rename(rt_find_creature(me, "TROLL", 5), RT_NM_LOW); /* (a packet carries one action a turn) */
    } else if ((stage == 2) && (t >= RT_NM_AT + 300))
    {
        stage = 3;
        rt_names_check(me);
        rt_done();
    }
}

/******************************************************************************/
/* save and load, as players have it: the game's Save button asks its built-in server to save (KFX_BUILTIN_SAVETEST);
   the dungeon changes after it (one more creature); the player quits (the world's machine autosaves as it stops); the
   next run's Play Selected World (KFX_WORLD_MENU=E,s39,p) loads the world as the player left it. Two runs: "save" logs
   what each save holds (the last one is the quit's), "load" what the loaded world holds; the runner compares them. */

static TbBool rt_loaded = false;
static PlayerNumber rt_save_h = -1;    /* the player the saves are about (its seat may be gone when the last is made) */
static GameTurn rt_saved_turn = 0;     /* the owner's save was written then */

static void rt_fingerprint(PlayerNumber p, char *buf, size_t n)
{
    int imps = 0, levels = 0;
    const int all = rt_creatures(p, &imps, &levels);
    const struct Dungeon *dungeon = get_players_num_dungeon(p);
    MapSlabCoord hx = 0, hy = 0;
    int64_t wx = 0, wy = 0;
    if (rt_heart_slab(p, &hx, &hy))
        world_slab_to_world(hx, hy, &wx, &wy);
    snprintf(buf, n, "player %d: %d creatures (%d Imps), levels %d, rooms %d, heart at world slab (%ld,%ld), xp %lu, "
        "day %ld", (int)p, all, imps, levels, dungeon_invalid(dungeon) ? -1 : (int)dungeon->total_rooms, (long)wx, (long)wy,
        (unsigned long)world_player_xp(p), (long)world_seat_day(p));
}

static void rt_save_server(void)
{
    const PlayerNumber h = rt_human();
    if (h >= 0)
        rt_save_h = h;
    const GameTurn t = game.play_gameturn;
    if ((h >= 0) && (t == 100))
    {
        rt_give(h, "ORC", 2, 3);
        rt_give(h, "TROLL", 1, 4);
        SYNCLOG("Rule test: three creatures for player %d (for the save to hold)", (int)h);
    }
    if ((h >= 0) && (rt_saved_turn != 0) && (t == rt_saved_turn + 100))
    {
        rt_give(h, "DEMONSPAWN", 1, 2); /* (after the Save button: the world the player leaves has it, that save not) */
        SYNCLOG("Rule test: one more creature for player %d after its save", (int)h);
    }
    if ((rt_saved_turn != 0) && (t == rt_saved_turn + 150))
        rt_done(); /* (the runner quits the game now: the world's machine autosaves as it stops) */
    if ((rt_saved_turn == 0) && (t > 4000))
    {
        rt_check("saved", false, "no save asked for by turn 4000 (KFX_BUILTIN_SAVETEST)");
        rt_done();
    }
}

static void rt_load_server(void)
{
    if (!rt_loaded)
    {
        if (game.play_gameturn > 600)
        {
            rt_check("loaded", false, "the world's machine started without a save");
            rt_done();
        }
        return;
    }
    char fp[240];
    rt_fingerprint(PLAYER0, fp, sizeof(fp));
    rt_check("loaded", true, "the save loaded; at turn %lu: %s", (unsigned long)game.play_gameturn, fp);
    rt_value("fingerprint", "%s", fp);
    rt_done();
}

static void rt_load_client(void)
{
    /* the player's game plays the loaded world: its turns go on from the save's, not from a new world's 0 */
    if (!builtin_server_playing() || (game.play_gameturn == 0))
        return;
    rt_check("plays_the_save", game.play_gameturn > 200, "the player's game's first turn here is %lu (a new world starts "
        "at 0; the save was made over 1,000 turns in)", (unsigned long)game.play_gameturn);
    rt_done();
}

/******************************************************************************/
/* seeds: two worlds of one seed (Create World twice with seed 4242: two runs, seedA and seedB) are the same world with
   their own saves and names (2026-12-09, the user: "This should be allowed. Minecraft does."): the second one gets its
   own key; the runner checks that both start alike, autosave to their own slots, and the first's save is untouched */

static void rt_seeds_server(void)
{
    const PlayerNumber h = rt_human();
    if ((h < 0) || (game.play_gameturn != 300))
        return;
    const char *key = world_key_text();
    /* the same world: the ground the generator makes over 129x129 world slabs, 64 to 192 slabs from the start (the
       heart is at world slab 8,8 in every new world: it tells nothing) */
    struct WgWorld *gen = world_generator();
    uint64_t ground = 1469598103934665603ULL;
    for (int64_t y = 64; (gen != NULL) && (y <= 192); y++)
    {
        for (int64_t x = 64; x <= 192; x++)
        {
            ground ^= (uint64_t)(unsigned)wg_terrain_at(gen, x, y);
            ground *= 1099511628211ULL;
        }
    }
    rt_value("start", "seed %s (%llu), generator %d, ground %016llx", world_seed_text(), (unsigned long long)world_seed(),
        world_gen_version(), (unsigned long long)ground);
    rt_value("key", "%s", key);
    if (strcmp(rt_scen()->name, "seedB") == 0)
        rt_check("own_key", strchr(key, '#') != NULL, "the second world of seed %s has the key %s", world_seed_text(), key);
    else
        rt_check("made", true, "a world of seed %s, its key %s", world_seed_text(), key);
    rt_done(); /* (the runner quits the game now: the world's machine autosaves as it stops) */
}

/******************************************************************************/
/* bosses: a World Boss fight opens; the player joins; while it is away its creatures at home are paused; the boss
   falls; every creature comes home and nothing stays paused (world boss rules) */

static struct {
    GameTurn open_turn, fight_turn, loot_turn, end_turn;
    TbBool joined;
} rwb;

static void rt_boss_census(PlayerNumber h, int *apart, int *home, int *paused_home)
{
    *apart = *home = *paused_home = 0;
    const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex i = list->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
    {
        struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        i = t->next_of_class;
        if ((t->owner != h) || creature_is_dying(t))
            continue;
        if (world_apart_thing(t))
            (*apart)++;
        else
        {
            (*home)++;
            if (world_boss_thing_paused(t))
                (*paused_home)++;
        }
    }
}

static void rt_boss_server(void)
{
    const PlayerNumber h = rt_human();
    if (h < 0)
        return;
    const GameTurn t = game.play_gameturn;
    const int phase = (int)game.world_boss_phase;
    if (t == 100)
    {
        rt_give(h, "TROLL", 2, 6);
        rt_give(h, "ORC", 2, 6);
        SYNCLOG("Rule test: four level-6 creatures for player %d (for the fight)", (int)h);
    }
    if ((phase == WBP_Open) && (rwb.open_turn == 0))
    {
        rwb.open_turn = t;
        rt_check("opens", true, "a fight opened to join at turn %lu", (unsigned long)t);
    }
    if (!rwb.joined && (game.world_boss_joined[h] == 1))
    {
        rwb.joined = true;
        rt_check("player_joins", true, "player %d joined at turn %lu", (int)h, (unsigned long)t);
    }
    if ((phase == WBP_Fight) && (rwb.fight_turn == 0))
        rwb.fight_turn = t;
    int apart, home, paused;
    if ((phase == WBP_Fight) && (t == rwb.fight_turn + 40))
    {
        rt_boss_census(h, &apart, &home, &paused);
        rt_check("fight_away", world_boss_player_away(h) && (apart > 0), "player %d away %d: %d of its creatures in the "
            "arena", (int)h, (int)world_boss_player_away(h), apart);
        rt_check("home_paused", (home > 0) && (paused == home), "%d of its %d creatures at home paused", paused, home);
    }
    if ((phase == WBP_Loot) && (rwb.loot_turn == 0))
    {
        rwb.loot_turn = t;
        rt_check("boss_falls", true, "the boss fell at turn %lu (%lu turns of fighting)", (unsigned long)t,
            (unsigned long)(t - rwb.fight_turn));
    }
    if ((rwb.loot_turn != 0) && (phase == WBP_Waiting) && (rwb.end_turn == 0))
        rwb.end_turn = t;
    if ((rwb.end_turn != 0) && (t == rwb.end_turn + 60))
    {
        rt_boss_census(h, &apart, &home, &paused);
        rt_check("comes_home", (apart == 0) && (paused == 0) && !world_boss_player_away(h), "60 turns after the event: %d "
            "creatures still in the arena, %d paused, away %d; %d at home", apart, paused, (int)world_boss_player_away(h), home);
        rt_done();
    }
    /* (turns given generously: a step that never comes fails) */
    const char *late = ((rwb.open_turn == 0) && (t > 6000)) ? "opens" :
        ((rwb.open_turn != 0) && !rwb.joined && (t > rwb.open_turn + 3000)) ? "player_joins" :
        (rwb.joined && (rwb.fight_turn == 0) && (t > rwb.open_turn + 6000)) ? "fight_away" :
        ((rwb.fight_turn != 0) && (rwb.loot_turn == 0) && (t > rwb.fight_turn + 8000)) ? "boss_falls" :
        ((rwb.loot_turn != 0) && (rwb.end_turn == 0) && (t > rwb.loot_turn + 4000)) ? "comes_home" : NULL;
    if (late != NULL)
    {
        rt_check(late, false, "not reached by turn %lu (phase %d)", (unsigned long)t, phase);
        rt_done();
    }
}

/******************************************************************************/
/* keepers: a woken computer keeper (KFX_WORLD_WAKE, revealed by KFX_WORLD_KEEPERREVEAL; seed 123 has one 110 slabs out)
   has every room the player has (rooms follow the nearest human), its level follows the player's, and it grows */

#define RT_KP_LEVEL 5

static struct {
    PlayerNumber p;
    GameTurn found, xp_turn;
    int creatures0, rooms0, ground0;
} rkp = {-1, 0, 0, 0, 0, 0};

static int rt_ground_round(PlayerNumber p, int reach)
{
    MapSlabCoord hx, hy;
    if (!rt_heart_slab(p, &hx, &hy))
        return 0;
    int n = 0;
    for (int dy = -reach; dy <= reach; dy++)
        for (int dx = -reach; dx <= reach; dx++)
        {
            const struct SlabMap *slb = get_slabmap_block(hx + dx, hy + dy);
            if (!slabmap_block_invalid(slb) && (slabmap_owner(slb) == p))
                n++;
        }
    return n;
}

static void rt_keepers_server(void)
{
    const PlayerNumber h = rt_human();
    if (h < 0)
        return;
    const GameTurn t = game.play_gameturn;
    if (rkp.p < 0)
    {
        if ((t < 120) || ((t % 25) != 0))
            return;
        for (PlayerNumber q = 0; (q < PLAYERS_COUNT) && (q < PLAYERS_MAX); q++)
        {
            struct WorldKeeperInfo info;
            if ((q == h) || world_player_is_human(q) || !world_keeper_of_player(q, &info) || !info.set_up ||
                !thing_exists(find_players_dungeon_heart(q)))
                continue;
            rkp.p = q;
            rkp.found = t;
            rkp.creatures0 = rt_creatures(q, NULL, NULL);
            rkp.rooms0 = (int)get_players_num_dungeon(q)->total_rooms;
            rkp.ground0 = rt_ground_round(q, 30);
            rt_check("keeper_found", true, "player %d set up at turn %lu, awake %d: %d creatures, %d rooms, %d slabs of ground",
                (int)q, (unsigned long)t, (int)info.active, rkp.creatures0, rkp.rooms0, rkp.ground0);
            break;
        }
        if ((rkp.p < 0) && (t > 3000))
        {
            rt_check("keeper_found", false, "no computer keeper set up by turn %lu (KFX_WORLD_KEEPERREVEAL, seed 123)",
                (unsigned long)t);
            rt_done();
        }
        return;
    }
    const PlayerNumber p = rkp.p;
    if (t == rkp.found + 40)
    {
        int missing = 0, have = 0;
        char line[160] = "";
        int len = 0;
        for (RoomKind r = 1; r < game.conf.slab_conf.room_types_count; r++)
        {
            if (!is_room_available(h, r))
                continue;
            have++;
            if (is_room_available(p, r))
                continue;
            missing++;
            if (len < (int)sizeof(line) - 24)
                len += snprintf(line + len, sizeof(line) - len, " %s", room_code_name(r));
        }
        rt_check("rooms_follow", missing == 0, "%d of the player's %d rooms missing for the keeper%s", missing, have, line);
    } else if (t == rkp.found + 50)
    {
        world_set_player_xp(h, world_pentagram_level_xp(RT_KP_LEVEL));
        rkp.xp_turn = t;
        SYNCLOG("Rule test: player %d made level %d (the keeper's level %d)", (int)h, world_player_level(h), world_player_level(p));
    } else if ((rkp.xp_turn != 0) && !rt_already("level_follows"))
    {
        if (world_player_level(p) >= world_player_level(h))
            rt_check("level_follows", true, "the keeper is level %d %lu turns after the player became level %d",
                world_player_level(p), (unsigned long)(t - rkp.xp_turn), world_player_level(h));
        else if (t > rkp.xp_turn + 3000)
            rt_check("level_follows", false, "the keeper is still level %d, the player level %d, 3000 turns on",
                world_player_level(p), world_player_level(h));
    }
    if (t == rkp.found + 4000)
    {
        const int c = rt_creatures(p, NULL, NULL), r = (int)get_players_num_dungeon(p)->total_rooms;
        const int g = rt_ground_round(p, 30);
        rt_check("keeper_grows", (c > rkp.creatures0) || (r > rkp.rooms0) || (g > rkp.ground0), "4000 turns on: creatures "
            "%d -> %d, rooms %d -> %d, ground round its heart %d -> %d", rkp.creatures0, c, rkp.rooms0, r, rkp.ground0, g);
        rt_done();
    }
}

/******************************************************************************/
/* assist: the Game Menu's Computer Assist row in a single-player world can be clicked (never greyed by Online), and
   each kind's tooltip names it without "Assistant" (the user, 2026-12-09) and says what it does */

static void rt_assist_client(void)
{
    static TbBool done = false; /* (the first turn this game sees from turn 100 on: as rt_biome_client) */
    if (done || (game.play_gameturn < 100))
        return;
    done = true;
    const char *off = world_game_menu_assist_off();
    rt_check("assist_clickable", off == NULL, "the row %s%s", (off == NULL) ? "can be clicked" : "is greyed: ",
        (off == NULL) ? "" : off);
    int bad = 0;
    char line[300] = "";
    int len = 0;
    for (int k = 0; k < 4; k++)
    {
        char head[320], body[320];
        if (!world_game_menu_assist_tip(k, head, body, sizeof(head)))
        {
            bad++;
            continue;
        }
        if ((head[0] == '\0') || (body[0] == '\0') || (strstr(head, "Assistant") != NULL) || (strcmp(head, body) == 0))
            bad++;
        if (len < (int)sizeof(line) - 60)
            len += snprintf(line + len, sizeof(line) - len, "%s'%s'", (k > 0) ? ", " : "", head);
    }
    rt_check("assist_names", bad == 0, "%d of 4 kinds' tooltips wrong; their names: %s", bad, line);
    rt_done();
}

/******************************************************************************/

/******************************************************************************/
/* The Siege (2026-12-09): the day before it the player is warned (the notice, the Avatar's voice, the dial's flashing
   day); on its day as many heroes as the creature cap come at once (never fewer than a Tunneller a group and the seven
   that always come), each group led by a Tunneller, landing 40+ slabs out round the dungeon, a Dwarf, a Thief, an Archer,
   a Barbarian, a Knight, a Giant and one Avatar among them, no stronger than 2.5 raids allow (measured as an army is;
   the user, 2026-12-09), the Avatar at the army's upper-quarter level; no raider before it. KFX_WORLD_SIEGEEVERY=3: the dungeon's day 3, in days of 2,600 turns (KFX_WORLD_DAYNIGHT=2000,600). */

#define RT_SIEGE_EVE 2600           /* day 2 begins: the day before the Siege */
#define RT_SIEGE_DAY 5200           /* day 3 begins: the Siege's day */
#define RT_SIEGE_LIGHT 2000
#define RT_SIEGE_MAX 128
#define RT_SIEGE_BUDGET 2.5         /* a Siege's budget in raids' (DN_SIEGE_BUDGET) */

static const char *const rt_siege_must[6] = {"DWARFA", "THIEF", "ARCHER", "BARBARIAN", "KNIGHT", "GIANT"};

static struct {
    TbBool given;
    GameTurn notice_turn, land_turn;
    int early, n, seen;
    ThingIndex seen_idx[RT_SIEGE_MAX];
    int32_t seen_made[RT_SIEGE_MAX];
    ThingModel model[RT_SIEGE_MAX];
    int level[RT_SIEGE_MAX];
    MapSlabCoord x[RT_SIEGE_MAX], y[RT_SIEGE_MAX];
    double army_power;
    int cap, upper;
    long sday;
} rs;

static TbBool rs_new(const struct Thing *t)
{
    for (int i = 0; i < rs.seen; i++)
        if ((rs.seen_idx[i] == t->index) && (rs.seen_made[i] == t->creation_turn))
            return false;
    if (rs.seen < RT_SIEGE_MAX)
    {
        rs.seen_idx[rs.seen] = t->index;
        rs.seen_made[rs.seen] = t->creation_turn;
        rs.seen++;
    }
    return true;
}

/** The Siege's notice among a keeper's events: an information sign whose words warn of the Avatar (its index; 0: none). */
static int rt_siege_notice_idx(PlayerNumber p)
{
    for (int e = 1; e < EVENTS_COUNT; e++)
    {
        const struct Event *ev = &game.event[e];
        char text[256];
        if (((ev->flags & EvF_Exists) != 0) && (ev->kind == EvKind_Information) && (ev->owner == p) &&
            world_siege_event_text(ev, text, sizeof(text)) && (strstr(text, "Avatar") != NULL))
            return e;
    }
    return 0;
}

static TbBool rt_siege_notice(PlayerNumber p)
{
    return rt_siege_notice_idx(p) != 0;
}

static int rt_desc(const void *a, const void *b)
{
    const double x = *(const double *)a, y = *(const double *)b;
    return (x < y) ? 1 : ((x > y) ? -1 : 0);
}

static int rt_asc(const void *a, const void *b)
{
    const double x = *(const double *)a, y = *(const double *)b;
    return (x < y) ? -1 : ((x > y) ? 1 : 0);
}

static void rt_siege_server(void)
{
    const PlayerNumber h = rt_human();
    MapSlabCoord hx, hy;
    if ((h < 0) || !rt_heart_slab(h, &hx, &hy))
        return;
    const GameTurn now = game.play_gameturn;
    if (!rs.given && (now >= 200))
    {
        rs.given = true;
        SYNCLOG("Rule test: %d creatures given to player %d", rt_give(h, "TROLL", 5, 6) + rt_give(h, "ORC", 5, 6), (int)h);
    }
    if ((rs.notice_turn == 0) && rt_siege_notice(h))
    {
        rs.notice_turn = now;
        rt_check("notice_eve", (now >= RT_SIEGE_EVE) && (now < RT_SIEGE_DAY), "the Siege's notice for player %d at turn %lu"
            " (the day before the Siege: turns %d to %d)", (int)h, (unsigned long)now, RT_SIEGE_EVE, RT_SIEGE_DAY - 1);
    }
    if ((rs.notice_turn == 0) && (now > RT_SIEGE_EVE + 300))
        rt_check("notice_eve", false, "no Siege notice for player %d by turn %lu", (int)h, (unsigned long)now);
    const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex i = list->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
    {
        struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        i = t->next_of_class;
        if ((world_raid_hero_target(t) != h) || !rs_new(t))
            continue;
        if (now < RT_SIEGE_DAY)
        {
            rs.early++;
            continue;
        }
        if (rs.land_turn == 0)
        {
            rs.land_turn = now;
            rt_fighters(h, &rs.army_power);
            rs.cap = rt_cap(h);
            rs.upper = world_threat_upper_level(h);
            rs.sday = world_seat_day(h);
        }
        if ((now <= rs.land_turn + 100) && (rs.n < RT_SIEGE_MAX))
        {
            const struct CreatureControl *cctrl = creature_control_get_from_thing(t);
            rs.model[rs.n] = t->model;
            rs.level[rs.n] = creature_control_invalid(cctrl) ? 1 : (int)cctrl->exp_level + 1;
            rs.x[rs.n] = subtile_slab(t->mappos.x.stl.num);
            rs.y[rs.n] = subtile_slab(t->mappos.y.stl.num);
            rs.n++;
        }
    }
    if ((rs.land_turn != 0) && (now >= rs.land_turn + 101))
    {
        rt_check("siege_comes", (rs.land_turn >= RT_SIEGE_DAY) && (rs.land_turn < RT_SIEGE_DAY + RT_SIEGE_LIGHT),
            "the Siege came for player %d at turn %lu (its day's light: turns %d to %d)", (int)h, (unsigned long)rs.land_turn,
            RT_SIEGE_DAY, RT_SIEGE_DAY + RT_SIEGE_LIGHT - 1);
        const int want = max(rs.cap, 10);
        rt_check("siege_size", rs.n == want, "%d heroes came at once for player %d (its creature cap %d: %d wanted)", rs.n,
            (int)h, rs.cap, want);
        int must[6] = {0, 0, 0, 0, 0, 0}, avatars = 0, tunnellers = 0;
        const long avatar = get_id(creature_desc, "AVATAR"), tunneller = get_id(creature_desc, "TUNNELLER");
        for (int k = 0; k < rs.n; k++)
        {
            for (int m = 0; m < 6; m++)
                if (rs.model[k] == (ThingModel)get_id(creature_desc, rt_siege_must[m]))
                    must[m]++;
            avatars += (rs.model[k] == (ThingModel)avatar) ? 1 : 0;
            tunnellers += (rs.model[k] == (ThingModel)tunneller) ? 1 : 0;
        }
        TbBool all = (avatars == 1);
        for (int m = 0; m < 6; m++)
            all = all && (must[m] > 0);
        rt_check("always_come", all, "Dwarf %d, Thief %d, Archer %d, Barbarian %d, Knight %d, Giant %d, Avatar %d (one wanted)",
            must[0], must[1], must[2], must[3], must[4], must[5], avatars);
        /* the groups: every hero landed by a Tunneller (its leader), three groups at least */
        int apart = 0;
        double nearest = 1e9, ang[RT_SIEGE_MAX];
        int na = 0;
        for (int k = 0; k < rs.n; k++)
        {
            const double dx = (double)rs.x[k] - hx, dy = (double)rs.y[k] - hy;
            const double d = sqrt(dx * dx + dy * dy);
            nearest = (d < nearest) ? d : nearest;
            if (rs.model[k] == (ThingModel)tunneller)
            {
                double a = atan2(dy, dx) * 180.0 / M_PI;
                ang[na++] = (a < 0.0) ? a + 360.0 : a;
                continue;
            }
            TbBool led = false;
            for (int j = 0; (j < rs.n) && !led; j++)
                led = (rs.model[j] == (ThingModel)tunneller) && (abs(rs.x[j] - rs.x[k]) <= 3) && (abs(rs.y[j] - rs.y[k]) <= 3);
            apart += led ? 0 : 1;
        }
        rt_check("groups_led", (tunnellers >= 3) && (apart == 0), "%d Tunnellers among %d heroes; %d heroes landed away from"
            " every Tunneller", tunnellers, rs.n, apart);
        rt_check("lands_away", nearest >= RT_RAID_LAND_MIN, "the nearest of %d heroes landed %.0f slabs from the heart (%d at"
            " least)", rs.n, nearest, RT_RAID_LAND_MIN);
        /* round the dungeon: the groups' directions from the heart leave no half of the circle empty */
        qsort(ang, (size_t)na, sizeof(ang[0]), rt_asc);
        double gap = (na > 0) ? ang[0] + 360.0 - ang[na - 1] : 360.0;
        for (int k = 1; k < na; k++)
            gap = (ang[k] - ang[k - 1] > gap) ? ang[k] - ang[k - 1] : gap;
        rt_check("round_dungeon", (na >= 3) && (gap < 180.0), "the %d groups' directions from the heart: the largest gap"
            " between them %.0f degrees (under 180)", na, gap);
        /* the budget: the Siege measured as an army is (the strongest ten in full, the rest at a quarter), against 2.5
           raids': the army x the curve of the dungeon's days x the last raids' adjustment (1.3 at most) x the creature
           cap's x 2.5; the Avatar at the army's upper-quarter level, never lowered */
        double pw[RT_SIEGE_MAX];
        TbBool all1 = true;
        int avatar_level = 0, others = 0, others_levels = 0;
        for (int k = 0; k < rs.n; k++)
        {
            pw[k] = world_threat_power(rs.model[k], rs.level[k]);
            if (rs.model[k] == (ThingModel)avatar)
            {
                avatar_level = rs.level[k];
                continue;
            }
            all1 = all1 && (rs.level[k] <= 1);
            others++;
            others_levels += rs.level[k];
        }
        rt_check("avatar_level", avatar_level == max(1, min(rs.upper, 10)), "the Avatar came at level %d (the army's upper"
            " quarter: level %d)", avatar_level, rs.upper);
        qsort(pw, (size_t)rs.n, sizeof(pw[0]), rt_desc);
        double band = 0.0;
        for (int k = 0; k < rs.n; k++)
            band += (k < 10) ? pw[k] : pw[k] * 0.25;
        double curve = 0.5 + 0.05 * (double)(rs.sday - 1);
        curve = (curve > 1.2) ? 1.2 : ((curve < 0.5) ? 0.5 : curve);
        const double most = rs.army_power * curve * 1.3 * rt_cap_mod(h) * RT_SIEGE_BUDGET;
        rt_check("fits_army", (band <= most + 0.5) || all1, "the Siege's power %.1f measured as an army, against an army of"
            " %.1f (%.1f at most: 2.5 raids'); the other heroes' levels %.1f on average%s", band, rs.army_power, most,
            (others > 0) ? (double)others_levels / (double)others : 0.0, all1 ? ": every hero but the Avatar at level 1" : "");
        rt_check("no_raid_before", rs.early == 0, "%d raider(s) came for player %d before the Siege's day", rs.early, (int)h);
        rt_done();
    }
    if ((rs.land_turn == 0) && (now > RT_SIEGE_DAY + RT_SIEGE_LIGHT))
    {
        rt_check("siege_comes", false, "no Siege for player %d by turn %lu", (int)h, (unsigned long)now);
        rt_done();
    }
}

static void rt_siege_client(void)
{
    const GameTurn now = game.play_gameturn;
    const int dial = world_siege_dial(my_player_number);
    if ((now >= 1000) && (now < RT_SIEGE_EVE - 200))
        rt_check("dial_plain_before", dial == 0, "the dial's Siege mark %d at turn %lu, two days before it (0: plain)", dial,
            (unsigned long)now);
    if ((now >= RT_SIEGE_EVE + 300) && (now < RT_SIEGE_DAY - 200))
    {
        rt_check("dial_flashes_eve", dial == 1, "the dial's Siege mark %d at turn %lu, the day before it (1: red and white by"
            " turns)", dial, (unsigned long)now);
        const TbBool here = rt_siege_notice(my_player_number);
        rt_check("notice_reached", here, "the Siege's notice %s the player's game at turn %lu", here ? "is in" : "isn't in",
            (unsigned long)now);
    }
    if ((now >= RT_SIEGE_DAY + 300) && (now < RT_SIEGE_DAY + RT_SIEGE_LIGHT))
    {
        rt_check("dial_red_on_day", dial == 2, "the dial's Siege mark %d at turn %lu, the Siege's day (2: red and bold)", dial,
            (unsigned long)now);
        rt_done();
    }
}

/* The Siege on a safe day or a Day of Rest (2026-12-09: skipped, no warning the day before; 2026-12-12, the user: "Sieges
   not working properly. Reached day 40 and only saw 1 party": it comes on the next day that is neither, warned of the day
   before). Days of 1,300 turns (KFX_WORLD_DAYNIGHT=1000,300), a Siege every 3 days, every 6th day safe: day 3's Siege is
   warned of at dawn of day 2, then a Day of Rest is declared for day 3 (as the Pentagram's skill does): nothing comes on
   day 3, the dial flashes on day 3 and day 3's Siege comes on day 4; day 6 is a safe day: no warning on day 5, nothing
   on day 6, warned of on day 6 and day 6's Siege comes on day 7. */
#define RT_SK_CYCLE 1300
#define RT_SK_LIGHT 1000
#define RT_SK_DAWN(d) ((GameTurn)((d) - 1) * RT_SK_CYCLE)

static struct {
    TbBool given, rested, safe_noticed, warned3, warned6;
    GameTurn land4, land7;
    int early3, on6;
} rk;

static void rt_siegeskip_server(void)
{
    const PlayerNumber h = rt_human();
    MapSlabCoord hx, hy;
    if ((h < 0) || !rt_heart_slab(h, &hx, &hy))
        return;
    const GameTurn now = game.play_gameturn;
    if (!rk.given && (now >= 200))
    {
        rk.given = true;
        SYNCLOG("Rule test: %d creatures given to player %d", rt_give(h, "TROLL", 5, 6) + rt_give(h, "ORC", 5, 6), (int)h);
    }
    if (!rk.rested && (now >= RT_SK_DAWN(2) + 100))
    {
        /* day 3's Siege was warned of at dawn: the keeper now rests on day 3 */
        rk.rested = true;
        const int e = rt_siege_notice_idx(h);
        rt_check("warned_before_rest", e != 0, "the Siege's notice for player %d %s at turn %lu (day 2, before its Day of"
            " Rest is declared)", (int)h, (e != 0) ? "came" : "didn't come", (unsigned long)now);
        if (e != 0)
            event_delete_event(h, (EventIndex)e); /* (so that a later notice would be seen) */
        struct WorldPentagram *s = world_pentagram_state(h);
        if (s != NULL)
        {
            s->rest_declared = 2;
            s->rest_day = 3;
        }
        SYNCLOG("Rule test: player %d declares world day 3 a Day of Rest (%s)", (int)h, (s != NULL) ? "set" : "NO Pentagram");
    }
    if ((now >= RT_SK_DAWN(3) + 100) && !rk.warned3)
    {
        rk.warned3 = true;
        const int e = rt_siege_notice_idx(h);
        rt_check("warned_on_rest_day", e != 0, "the Siege's notice for player %d %s by turn %lu (day 3, its Day of Rest: "
            "the Siege comes on day 4)", (int)h, (e != 0) ? "came" : "didn't come", (unsigned long)now);
    }
    if ((now >= RT_SK_DAWN(5) - 60) && (now < RT_SK_DAWN(5)))
    {
        const int e = rt_siege_notice_idx(h);
        if (e != 0)
            event_delete_event(h, (EventIndex)e); /* (day 3's notice gone before day 5 is watched) */
    }
    if ((now >= RT_SK_DAWN(5) + 20) && (now < RT_SK_DAWN(6)) && rt_siege_notice(h))
        rk.safe_noticed = true;
    if ((now >= RT_SK_DAWN(6)) && (now < RT_SK_DAWN(6) + 50))
        rt_check("safe_no_warning", !rk.safe_noticed, "the Siege's notice for player %d %s on day 5 (day 6 is a safe day)",
            (int)h, rk.safe_noticed ? "came" : "didn't come");
    if ((now >= RT_SK_DAWN(6) + 100) && !rk.warned6)
    {
        rk.warned6 = true;
        rt_check("warned_on_safe_day", rt_siege_notice(h), "the Siege's notice for player %d %s by turn %lu (day 6, a "
            "safe day: the Siege comes on day 7)", (int)h, rt_siege_notice(h) ? "came" : "didn't come", (unsigned long)now);
    }
    const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex i = list->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
    {
        struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        i = t->next_of_class;
        if ((world_raid_hero_target(t) != h) || !rs_new(t))
            continue;
        if (now < RT_SK_DAWN(4))
            rk.early3++;
        else if (now < RT_SK_DAWN(5))
        {
            if (rk.land4 == 0)
                rk.land4 = now;
        } else
        if ((now >= RT_SK_DAWN(6)) && (now < RT_SK_DAWN(7)))
            rk.on6++;
        else if ((now >= RT_SK_DAWN(7)) && (rk.land7 == 0))
            rk.land7 = now;
    }
    if ((now >= RT_SK_DAWN(4)) && (now < RT_SK_DAWN(4) + 50))
        rt_check("rest_skips", rk.early3 == 0, "%d hero(es) came for player %d by day 3's end (day 3 its Day of Rest)",
            rk.early3, (int)h);
    if ((now >= RT_SK_DAWN(5)) && (now < RT_SK_DAWN(5) + 50))
        rt_check("rest_siege_day_4", rk.land4 != 0, "day 3's Siege %s for player %d on day 4 (turn %lu)",
            (rk.land4 != 0) ? "came" : "didn't come", (int)h, (unsigned long)rk.land4);
    if ((now >= RT_SK_DAWN(7)) && (now < RT_SK_DAWN(7) + 50))
        rt_check("safe_skips", rk.on6 == 0, "%d hero(es) came for player %d on day 6 (a safe day)", rk.on6, (int)h);
    if (rk.land7 != 0)
    {
        rt_check("safe_siege_day_7", rk.land7 < RT_SK_DAWN(7) + RT_SK_LIGHT, "day 6's Siege came for player %d at turn %lu"
            " (day 7's light: turns %lu to %lu)", (int)h, (unsigned long)rk.land7, (unsigned long)RT_SK_DAWN(7),
            (unsigned long)(RT_SK_DAWN(7) + RT_SK_LIGHT - 1));
        rt_done();
    }
    if ((rk.land7 == 0) && (now > RT_SK_DAWN(7) + RT_SK_LIGHT))
    {
        rt_check("safe_siege_day_7", false, "no Siege for player %d by turn %lu (day 6's, late on day 7)", (int)h,
            (unsigned long)now);
        rt_done();
    }
}

static void rt_siegeskip_client(void)
{
    const GameTurn now = game.play_gameturn;
    const int dial = world_siege_dial(my_player_number);
    if ((now >= RT_SK_DAWN(2) + 400) && (now < RT_SK_DAWN(2) + RT_SK_LIGHT))
        rt_check("dial_plain_after_rest", dial == 0, "the dial's Siege mark %d at turn %lu, day 2 after day 3 became a Day "
            "of Rest (0: plain)", dial, (unsigned long)now);
    if ((now >= RT_SK_DAWN(3) + 100) && (now < RT_SK_DAWN(3) + RT_SK_LIGHT))
        rt_check("dial_flashes_rest_day", dial == 1, "the dial's Siege mark %d at turn %lu, day 3 (a Day of Rest; 1: the "
            "Siege comes on day 4)", dial, (unsigned long)now);
    if ((now >= RT_SK_DAWN(4) + 100) && (now < RT_SK_DAWN(4) + RT_SK_LIGHT))
        rt_check("dial_red_day_4", dial == 2, "the dial's Siege mark %d at turn %lu, day 4 (2: day 3's Siege comes)", dial,
            (unsigned long)now);
    if ((now >= RT_SK_DAWN(5) + 100) && (now < RT_SK_DAWN(5) + RT_SK_LIGHT))
        rt_check("dial_plain_before_safe", dial == 0, "the dial's Siege mark %d at turn %lu, day 5 (day 6 is a safe day)",
            dial, (unsigned long)now);
    if ((now >= RT_SK_DAWN(6) + 100) && (now < RT_SK_DAWN(6) + RT_SK_LIGHT))
        rt_check("dial_flashes_safe_day", dial == 1, "the dial's Siege mark %d at turn %lu, day 6 (a safe day; 1: the Siege"
            " comes on day 7)", dial, (unsigned long)now);
    if ((now >= RT_SK_DAWN(7) + 100) && (now < RT_SK_DAWN(7) + RT_SK_LIGHT))
    {
        rt_check("dial_red_day_7", dial == 2, "the dial's Siege mark %d at turn %lu, day 7 (2: day 6's Siege comes)", dial,
            (unsigned long)now);
        rt_done();
    }
}

/* The Siege's camps (the user, 2026-12-09): a keeper walled in all round (its floor's every open neighbour made its
   fortified wall), a Siege on its day 3 (days of 2,600 turns, KFX_WORLD_DAYNIGHT=2000,600; KFX_WORLD_SIEGEEVERY=3). It
   comes in the morning; it can't get in; at the next dawn each group makes a camp: at least 20 slabs from the dungeon's
   ground, all on one side or corner, walled with one way in, a Lair and a Hatchery; the heroes in them, marked waiting
   (no dot on the maps), the Avatar going home. Then a way is dug from one camp to the heart: that camp's heroes go for
   it and reach the dungeon; meanwhile no raid is held up by the camps (they are not the keeper's raid). */

#define RT_CP_DAY 5200              /* day 3 begins: the Siege's day */
#define RT_CP_MORNING 100           /* the Siege a twentieth of the day's light in */
#define RT_CP_DAWN 7800             /* day 4 begins: the camps */
#define RT_CP_LOOK (RT_CP_DAWN + 150)
#define RT_CP_OPENED (RT_CP_LOOK + 10)
#define RT_CP_END (RT_CP_DAWN + 5200)

static struct {
    TbBool given, sealed, sealed_again, revealed, opened, looked, marched, arrived, free_checked;
    int ndug;
    MapSlabCoord dug_x[400], dug_y[400]; /* the way dug (the keeper's floor now: not the dungeon the heroes reach) */
    TbBool door;                          /* a locked door of the keeper's put in the way (the user: "Doors let them in") */
    int door_k;                           /* ... at this step of the way (from the camp) */
    MapSlabCoord door_x, door_y;
    GameTurn land_turn, open_turn;
    int groups, seen;
    ThingIndex seen_idx[RT_SIEGE_MAX];
    int32_t seen_made[RT_SIEGE_MAX];
    MapSlabCoord ox, oy;                 /* the camp the way is dug to: its box's corner */
} rc;

static TbBool rc_new(const struct Thing *t)
{
    for (int i = 0; i < rc.seen; i++)
        if ((rc.seen_idx[i] == t->index) && (rc.seen_made[i] == t->creation_turn))
            return false;
    if (rc.seen < RT_SIEGE_MAX)
    {
        rc.seen_idx[rc.seen] = t->index;
        rc.seen_made[rc.seen] = t->creation_turn;
        rc.seen++;
    }
    return true;
}

static TbBool rc_open_slab(const struct SlabMap *slb)
{
    const struct SlabConfigStats *st = get_slab_stats(slb);
    return (st->block_flags & (SlbAtFlg_Filled | SlbAtFlg_Blocking)) == 0;
}

/** The keeper walled in: every slab beside its open ground (floor, rooms, doors) that isn't its own and isn't rock,
 *  gold, gems or lava becomes its fortified wall. */
static int rc_seal(PlayerNumber h, MapSlabCoord hx, MapSlabCoord hy)
{
    int n = 0;
    for (MapSlabCoord y = hy - 60; y <= hy + 60; y++)
        for (MapSlabCoord x = hx - 60; x <= hx + 60; x++)
        {
            const struct SlabMap *slb = get_slabmap_block(x, y);
            if (slabmap_block_invalid(slb) || (slabmap_owner(slb) != h) || !rc_open_slab(slb))
                continue;
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++)
                {
                    const struct SlabMap *s2 = get_slabmap_block(x + dx, y + dy);
                    if (slabmap_block_invalid(s2) || (slabmap_owner(s2) == h))
                        continue;
                    const SlabKind k = s2->kind;
                    if ((k == SlbT_ROCK) || (k == SlbT_GOLD) || (k == SlbT_DENSEGOLD) || (k == SlbT_GEMS) || (k == SlbT_LAVA))
                        continue;
                    place_slab_type_on_map(choose_pretty_type(h, x + dx, y + dy), slab_subtile_center(x + dx),
                        slab_subtile_center(y + dy), h, 0);
                    n++;
                }
        }
    return n;
}

/** A way dug from a camp's way in to the heart: slab by slab, the keeper's own floor where nothing walks. */
static int rc_dig_way(PlayerNumber h, MapSlabCoord ex, MapSlabCoord ey, MapSlabCoord hx, MapSlabCoord hy, TbBool *reached)
{
    MapSlabCoord x = ex, y = ey;
    int n = 0;
    *reached = false;
    for (int guard = 0; guard < 400; guard++)
    {
        if (abs(hx - x) >= abs(hy - y))
            x += (hx > x) ? 1 : -1;
        else
            y += (hy > y) ? 1 : -1;
        const struct SlabMap *slb = get_slabmap_block(x, y);
        if (slabmap_block_invalid(slb))
            return n;
        if ((slabmap_owner(slb) == h) && rc_open_slab(slb))
        {
            *reached = true;
            return n;
        }
        if (rc.ndug < 400)
        {
            rc.dug_x[rc.ndug] = x;
            rc.dug_y[rc.ndug] = y;
            rc.ndug++;
        }
        if (!rc_open_slab(slb) || slab_kind_is_liquid(slb->kind))
        {
            place_slab_type_on_map(SlbT_CLAIMED, slab_subtile_center(x), slab_subtile_center(y), h, 0);
            n++;
        }
        /* seen, as Imps digging see it (a keeper puts a door only on ground it has seen) */
        reveal_map_area(h, slab_subtile(x - 1, 0), slab_subtile(x + 1, 2), slab_subtile(y - 1, 0), slab_subtile(y + 1, 2));
    }
    return n;
}

/** A locked wooden door of the keeper's in the way dug, on a straight stretch with ground on both sides (the game's own
 *  rule for a door); from the middle of the way out. */
static void rc_door(PlayerNumber h)
{
    for (int d = 0; (d < rc.ndug) && !rc.door; d++)
    {
        const int k = rc.ndug / 2 + (((d & 1) != 0) ? -(d + 1) / 2 : d / 2);
        if ((k < 1) || (k >= rc.ndug - 1))
            continue;
        const MapSlabCoord x = rc.dug_x[k], y = rc.dug_y[k];
        const TbBool across = (rc.dug_y[k - 1] == y) && (rc.dug_y[k + 1] == y);
        const TbBool along = (rc.dug_x[k - 1] == x) && (rc.dug_x[k + 1] == x);
        if (!across && !along)
            continue;
        script_place_door(h, 1, x, y, true, true);
        const struct Thing *doortng = get_door_for_position(slab_subtile_center(x), slab_subtile_center(y));
        if (thing_exists(doortng) && (doortng->owner == h))
        {
            rc.door = true;
            rc.door_k = k;
            rc.door_x = x;
            rc.door_y = y;
        }
    }
    SYNCLOG("Rule test: %s", rc.door ? "a locked door of the keeper's put in the way dug" : "no door could be put in the way dug");
}

/** The keeper's door put in the way, still standing and locked. */
static TbBool rc_door_locked(PlayerNumber h)
{
    if (!rc.door)
        return false;
    const struct Thing *doortng = get_door_for_position(slab_subtile_center(rc.door_x), slab_subtile_center(rc.door_y));
    return thing_exists(doortng) && (doortng->owner == h) && doortng->door.is_locked;
}

/** The camp (n) this hero stands in; -1 none. */
static int rc_camp_of(PlayerNumber h, const struct Thing *t)
{
    const MapSlabCoord x = subtile_slab(t->mappos.x.stl.num), y = subtile_slab(t->mappos.y.stl.num);
    MapSlabCoord x1, y1, x2, y2, ex, ey;
    TbBool open;
    for (int c = 0; world_siegecamp_get(h, c, &x1, &y1, &x2, &y2, &ex, &ey, &open); c++)
        if ((x > x1) && (y > y1) && (x < x2) && (y < y2))
            return c;
    return -1;
}

static void rt_siegecamp_server(void)
{
    const PlayerNumber h = rt_human();
    MapSlabCoord hx, hy;
    if ((h < 0) || !rt_heart_slab(h, &hx, &hy))
        return;
    const GameTurn now = game.play_gameturn;
    if (!rc.given && (now >= 200))
    {
        rc.given = true;
        SYNCLOG("Rule test: %d creatures given to player %d", rt_give(h, "TROLL", 5, 6) + rt_give(h, "ORC", 5, 6), (int)h);
    }
    if (!rc.sealed && (now >= 260))
    {
        rc.sealed = true;
        SYNCLOG("Rule test: player %d walled in: %d slabs made its walls", (int)h, rc_seal(h, hx, hy));
    }
    if (!rc.sealed_again && (now >= RT_CP_DAY - 200))
    {
        rc.sealed_again = true; /* (whatever its Imps opened since) */
        SYNCLOG("Rule test: player %d walled in again: %d slabs", (int)h, rc_seal(h, hx, hy));
    }
    /* the Siege: its time, its groups (a Tunneller each) */
    const long tunneller = get_id(creature_desc, "TUNNELLER"), avatar = get_id(creature_desc, "AVATAR");
    const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex i = list->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
    {
        struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        i = t->next_of_class;
        if ((now < RT_CP_DAY) || (world_raid_hero_target(t) != h) || !rc_new(t))
            continue;
        if (rc.land_turn == 0)
            rc.land_turn = now;
        if ((now <= rc.land_turn + 100) && (t->model == tunneller))
            rc.groups++;
    }
    if ((rc.land_turn != 0) && (now == rc.land_turn + 101))
        rt_check("siege_morning", (rc.land_turn >= RT_CP_DAY) && (rc.land_turn <= RT_CP_DAY + RT_CP_MORNING + 40),
            "the Siege came for player %d at turn %lu (its day begins at %d; the morning: turn %d), %d groups", (int)h,
            (unsigned long)rc.land_turn, RT_CP_DAY, RT_CP_DAY + RT_CP_MORNING, rc.groups);
    if ((rc.land_turn == 0) && (now > RT_CP_DAY + 600))
    {
        rt_check("siege_morning", false, "no Siege for player %d by turn %lu", (int)h, (unsigned long)now);
        rt_done();
        return;
    }
    /* the first camp shown to the keeper (as if it had found it): its heroes come to the player's game */
    if (!rc.revealed && (now >= RT_CP_DAWN + 40) && (world_siegecamp_count(h) > 0))
    {
        rc.revealed = true;
        MapSlabCoord x1, y1, x2, y2, ex, ey;
        TbBool open;
        if (world_siegecamp_get(h, 0, &x1, &y1, &x2, &y2, &ex, &ey, &open))
            reveal_map_area(h, slab_subtile(x1, 0), slab_subtile(x2, 2), slab_subtile(y1, 0), slab_subtile(y2, 2));
    }
    /* the next dawn: the camps */
    if (!rc.looked && (now >= RT_CP_LOOK))
    {
        rc.looked = true;
        const int camps = world_siegecamp_count(h);
        rt_check("camps_made", (camps > 0) && (camps == rc.groups), "%d camps round player %d's dungeon (%d groups came)",
            camps, (int)h, rc.groups);
        int too_near = 0, nearest = 9999, unbuilt = 0, rooms_short = 0;
        double ang[64];
        int na = 0;
        MapSlabCoord x1, y1, x2, y2, ex, ey;
        TbBool open;
        for (int c = 0; world_siegecamp_get(h, c, &x1, &y1, &x2, &y2, &ex, &ey, &open); c++)
        {
            /* the dungeon's ground: none within 19 slabs of the box */
            for (MapSlabCoord y = y1 - 25; y <= y2 + 25; y++)
                for (MapSlabCoord x = x1 - 25; x <= x2 + 25; x++)
                {
                    const struct SlabMap *slb = get_slabmap_block(x, y);
                    if (slabmap_block_invalid(slb) || (slabmap_owner(slb) != h))
                        continue;
                    const int d = max(max(x1 - x, x - x2), max(y1 - y, y - y2));
                    nearest = min(nearest, d);
                    if (d < 20)
                        too_near++;
                }
            /* walls all round but its way in; a Lair and a Hatchery of the heroes' */
            int gaps = 0, lair = 0, garden = 0;
            for (MapSlabCoord y = y1; y <= y2; y++)
                for (MapSlabCoord x = x1; x <= x2; x++)
                {
                    const struct SlabMap *slb = get_slabmap_block(x, y);
                    if (slabmap_block_invalid(slb))
                    {
                        unbuilt++;
                        continue;
                    }
                    const TbBool ring = (x == x1) || (y == y1) || (x == x2) || (y == y2);
                    const TbBool wall = (slb->kind >= SlbT_WALLDRAPE) && (slb->kind <= SlbT_WALLPAIRSHR) &&
                        (slabmap_owner(slb) == PLAYER_GOOD);
                    if (ring && !wall)
                        gaps += ((x == ex) && (y == ey)) ? 1 : 100;
                    if ((slb->kind == SlbT_LAIR) && (slabmap_owner(slb) == PLAYER_GOOD) && (slb->room_index != 0))
                        lair++;
                    if ((slb->kind == SlbT_GARDEN) && (slabmap_owner(slb) == PLAYER_GOOD) && (slb->room_index != 0))
                        garden++;
                }
            if (gaps != 1)
                unbuilt++;
            if ((lair < 9) || (garden < 9))
                rooms_short++;
            if (na < 64)
                ang[na++] = atan2((double)((y1 + y2) / 2 - hy), (double)((x1 + x2) / 2 - hx));
            if (c == 0)
            {
                rc.ox = x1;
                rc.oy = y1;
            }
        }
        rt_check("camps_away", (na > 0) && (too_near == 0), "%d slabs of player %d's ground within 19 slabs of its %d camps"
            " (the nearest %d slabs off)", too_near, (int)h, na, nearest);
        rt_check("camps_built", (na > 0) && (unbuilt == 0) && (rooms_short == 0), "player %d's %d camps: %d not walled all"
            " round with one way in (or not loaded), %d short of a 3x3 Lair and Hatchery of the heroes'", (int)h, na, unbuilt,
            rooms_short);
        /* one side or corner: the smallest arc round the heart holding every camp */
        double spread = 0.0;
        if (na > 1)
        {
            for (int a = 0; a < na; a++)
                for (int b = a + 1; b < na; b++)
                    if (ang[b] < ang[a])
                    {
                        const double t = ang[a];
                        ang[a] = ang[b];
                        ang[b] = t;
                    }
            double gap = ang[0] + 2.0 * 3.14159265358979 - ang[na - 1];
            for (int a = 1; a < na; a++)
                gap = fmax(gap, ang[a] - ang[a - 1]);
            spread = 2.0 * 3.14159265358979 - gap;
        }
        rt_check("camps_one_side", (na > 0) && (spread <= 3.14159265358979), "player %d's %d camps in an arc of %.0f degrees"
            " round its heart (one side or corner: 180 at most)", (int)h, na, spread * 180.0 / 3.14159265358979);
        /* the heroes: in the camps, waiting; the Avatar going home */
        int waiting = 0, astray = 0, raiders = 0, avatar_camp = 0, avatar_home = 0;
        guard = 0;
        for (ThingIndex i = list->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
        {
            struct Thing *t = thing_get(i);
            if (thing_is_invalid(t))
                break;
            i = t->next_of_class;
            if (world_siegecamp_hero(t))
            {
                if (t->model == avatar)
                    avatar_camp++;
                if (world_siegecamp_hidden(t) && (rc_camp_of(h, t) >= 0))
                    waiting++;
                else
                    astray++;
            } else
            if (world_raid_hero_target(t) == h)
            {
                if (t->model == avatar)
                    avatar_home += world_raid_hero_retreating(t) ? 1 : 0;
                else
                    raiders++;
            }
        }
        rt_check("heroes_settled", (waiting > 0) && (astray == 0) && (raiders == 0), "%d heroes wait in player %d's camps"
            " (marked: no dot on the maps), %d camp heroes elsewhere, %d of the Siege's heroes not in a camp", waiting, (int)h,
            astray, raiders);
        rt_check("avatar_leaves", avatar_camp == 0, "%d Avatar(s) in a camp; %d going home", avatar_camp, avatar_home);
    }
    /* a way to the heart from the first camp */
    if (rc.looked && !rc.opened && (now >= RT_CP_OPENED))
    {
        rc.opened = true;
        rc.open_turn = now;
        MapSlabCoord x1, y1, x2, y2, ex, ey;
        TbBool open, reached = false;
        if (world_siegecamp_get(h, 0, &x1, &y1, &x2, &y2, &ex, &ey, &open))
        {
            const int dug = rc_dig_way(h, ex, ey, hx, hy, &reached);
            SYNCLOG("Rule test: a way dug from the camp at (%d,%d) (its way in (%d,%d)) to player %d's dungeon: %d slabs%s",
                (int)x1, (int)y1, (int)ex, (int)ey, (int)h, dug, reached ? "" : " (it didn't reach the dungeon's floor)");
            rc_door(h);
        }
    }
    if (rc.opened && !rc.marched)
    {
        int marching = 0;
        guard = 0;
        for (ThingIndex i = list->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
        {
            struct Thing *t = thing_get(i);
            if (thing_is_invalid(t))
                break;
            i = t->next_of_class;
            if (world_siegecamp_hero(t) && !world_siegecamp_hidden(t))
                marching++;
        }
        MapSlabCoord x1, y1, x2, y2, ex, ey;
        TbBool open = false;
        world_siegecamp_get(h, 0, &x1, &y1, &x2, &y2, &ex, &ey, &open);
        if (open && (marching > 0))
        {
            rc.marched = true;
            rt_check("camp_opens", (x1 == rc.ox) && (y1 == rc.oy), "the camp at (%d,%d) found the way %lu turns after it was"
                " dug: %d of its heroes go for player %d's heart", (int)x1, (int)y1, (unsigned long)(now - rc.open_turn),
                marching, (int)h);
            const TbBool locked = rc_door_locked(h);
            struct Thing *doortng = rc.door ? get_door_for_position(slab_subtile_center(rc.door_x),
                slab_subtile_center(rc.door_y)) : INVALID_THING;
            rt_check("door_lets_in", locked, "the camp opened with %s in the way (the user: \"Doors let them in\"; %s)",
                locked ? "a locked door of the keeper's" : (rc.door ? "the keeper's door gone or unlocked" : "no door"),
                !thing_exists(doortng) ? "-" : (door_is_hidden_to_player(doortng, PLAYER_GOOD) ? "hidden from the heroes" :
                "the heroes know of it"));
        } else
        if (now > rc.open_turn + 600)
        {
            rc.marched = true;
            rt_check("camp_opens", false, "the camp at (%d,%d) %s, %d heroes on their way, %lu turns after the way was dug",
                (int)x1, (int)y1, open ? "is open" : "isn't open", marching, (unsigned long)(now - rc.open_turn));
            rt_check("door_lets_in", false, "the camp didn't open with %s in the way", rc.door ? "a locked door of the keeper's" :
                "no door");
        }
    }
    if (rc.marched && !rc.arrived)
    {
        guard = 0;
        int in = 0, past = 0;
        for (ThingIndex i = list->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
        {
            struct Thing *t = thing_get(i);
            if (thing_is_invalid(t))
                break;
            i = t->next_of_class;
            if (!world_siegecamp_hero(t) || world_siegecamp_hidden(t))
                continue;
            const MapSlabCoord tx = subtile_slab(t->mappos.x.stl.num), ty = subtile_slab(t->mappos.y.stl.num);
            int way_k = -1;
            for (int k = 0; (k < rc.ndug) && (way_k < 0); k++)
                if ((rc.dug_x[k] == tx) && (rc.dug_y[k] == ty))
                    way_k = k;
            const struct SlabMap *slb = get_slabmap_block(tx, ty);
            if ((way_k < 0) && !slabmap_block_invalid(slb) && (slabmap_owner(slb) == h) && (rt_slabs_between(t, hx, hy) < 25.0))
                in++;
            else if (rc.door && (way_k > rc.door_k))
                past++;
        }
        if (in + past > 0)
        {
            rc.arrived = true;
            const struct Thing *doortng = rc.door ? get_door_for_position(slab_subtile_center(rc.door_x),
                slab_subtile_center(rc.door_y)) : INVALID_THING;
            rt_check("marchers_arrive", true, "%d of the camp's heroes in player %d's dungeon, %d in the way past the keeper's"
                " door (the door %s), %lu turns after the way was dug", in, (int)h, past, !rc.door ? "never put" :
                (thing_exists(doortng) ? "still standing" : "broken"), (unsigned long)(now - rc.open_turn));
        } else
        if (now > rc.open_turn + 4000)
        {
            rc.arrived = true;
            rt_check("marchers_arrive", false, "none of the camp's heroes got past the keeper's door or into player %d's"
                " dungeon in %lu turns", (int)h, (unsigned long)(now - rc.open_turn));
        }
    }
    /* the camps aren't the keeper's raid: once the Siege's last raiders (the Avatar) are gone, raids may come again */
    if (!rc.free_checked && rc.looked && (now >= RT_CP_DAWN + 2 * 60 * 20 + 400))
    {
        rc.free_checked = true;
        rt_check("raids_not_held", !world_raid_present(h), "player %d %s (%d camps standing)", (int)h,
            world_raid_present(h) ? "still has a raid on: no new raid may come" : "has no raid on: raids may come",
            world_siegecamp_count(h));
    }
    if ((rc.arrived && rc.free_checked) || (now > RT_CP_END))
        rt_done();
}

static void rt_siegecamp_client(void)
{
    static TbBool said = false, viewed = false;
    const GameTurn now = game.play_gameturn;
    /* test switch KFX_RULETEST_CAMPVIEW=zoom: this machine's view on the first camp's heroes it holds (for a screenshot:
       the camp, its heroes and no dot on the map) */
    const char *cv = getenv("KFX_RULETEST_CAMPVIEW");
    if (!viewed && (cv != NULL) && (now >= RT_CP_DAWN + 60))
    {
        const struct StructureList *vlist = get_list_for_thing_class(TCls_Creature);
        long vguard = 0;
        for (ThingIndex i = vlist->index; (i > 0) && (vguard++ <= (long)THINGS_COUNT) && !viewed;)
        {
            struct Thing *t = thing_get(i);
            if (thing_is_invalid(t))
                break;
            i = t->next_of_class;
            if (!world_siegecamp_hero(t))
                continue;
            viewed = true;
            world_local_camera_to(t->mappos.x.val, t->mappos.y.val);
            struct UserState *ustate = get_user_state(get_my_user());
            const long zoom = atol(cv);
            if ((zoom > 0) && !user_state_invalid(ustate))
            {
                struct DungeonCamera pose = ustate->dungeon_camera;
                pose.zoom[false] = (int32_t)zoom;
                ustate->dungeon_camera = pose;
                sync_local_camera_pose(get_my_user(), &pose);
            }
            SYNCLOG("Rule test: this machine's view on a camp's hero at slab (%d,%d), zoom %ld", (int)subtile_slab(t->mappos.x.stl.num),
                (int)subtile_slab(t->mappos.y.stl.num), zoom);
        }
    }
    if (said || (now < RT_CP_DAWN + 60) || (now > RT_CP_OPENED))
        return;
    /* the camps' heroes the player's game holds: every one waiting shows no dot (frontmenu_ingame_map.c, gui_parchment.c) */
    const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    int held = 0, shown = 0;
    for (ThingIndex i = list->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
    {
        struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        i = t->next_of_class;
        if (!world_siegecamp_hero(t))
            continue;
        held++;
        if (!world_siegecamp_hidden(t))
            shown++;
    }
    if ((held > 0) || (now >= RT_CP_OPENED - 5))
    {
        said = true;
        rt_check("camp_dots_hidden", (held > 0) && (shown == 0), "the player's game holds %d camp heroes at turn %lu (the first"
            " camp shown to the keeper): %d would show a dot", held, (unsigned long)now, shown);
        rt_done();
    }
}

/******************************************************************************/
/* Siege roles (the user, 2026-12-09): "implement the "Roles" system that we implemented for the World Boss Event, to
 * the Siege's heroes. Each hero will receive a Role randomly, but on whom it fits" (Close Combat, Ranged Combat, Tank,
 * Support with Speed/Armour/Rebound and Healer with Heal on fellow heroes within 3 slabs; the Avatar, Knight, Barbarian
 * and Samurai only Close Combat). Server switches (run_rules.ps1): a Siege on day 3 at level 30
 * (KFX_WORLD_SIEGELEVEL), its followers Monks, Wizards, Fairies, Archers, Dwarves and Thieves (KFX_WORLD_SIEGEKINDS),
 * a Siege of 30 heroes (KFX_WORLD_SIEGECAP) against 12 level-30 Trolls and Orcs. Once the roles are read the heroes
 * are set down on the keeper's floor round its heart (the fight is what is looked at, not the march: from 60 slabs out
 * a Siege doesn't get in by the next dawn), the ones that aren't Healers hurt to 40%. */
#define RT_RL_DAY 5200
#define RT_RL_LOOK 40               /* turns after the landing: the roles */
#define RT_RL_WATCH 2450            /* ... the casts and the fighting at the latest (the next dawn's camps at 2500) */
#define RT_RL_ENOUGH 5              /* combat samples a role family needs (and a buff, and a Heal): the watch ends early */
#define RT_RL_CAP 30
#define RT_RL_REACH (3 * STL_PER_SLB * COORD_PER_STL)

static struct {
    TbBool given, looked, hurt, watched, done;
    GameTurn land_turn;
} rl;

static TbBool rl_has(const struct Thing *t, const char *inst_name)
{
    for (CrInstance i = 1; i < game.conf.crtr_conf.instances_count; i++)
    {
        const char *n = creature_instance_code_name(i);
        if ((n != NULL) && (strcmp(n, inst_name) == 0))
            return creature_instance_is_available(t, i);
    }
    return false;
}

/** An attack reaching past a blow by hand (284), as the test reads it. */
static TbBool rl_far(const struct Thing *t)
{
    for (CrInstance i = 1; i < game.conf.crtr_conf.instances_count; i++)
    {
        const struct InstanceInfo *inf = creature_instance_info_get(i);
        if (creature_instance_is_available(t, i) && (inf->range_min >= 0) &&
            ((inf->instance_property_flags & InstPF_RangedAttack) != 0) && (inf->range_max > 284))
            return true;
    }
    return false;
}

/** Why a hero's role doesn't fit it (NULL: it fits). */
static const char *rl_misfit(const struct Thing *t, int role)
{
    const char *name = creature_code_name(t->model);
    const TbBool close_only = (strcmp(name, "AVATAR") == 0) || (strcmp(name, "KNIGHT") == 0) ||
        (strcmp(name, "BARBARIAN") == 0) || (strcmp(name, "SAMURAI") == 0);
    if (close_only)
        return (role == WSR_Close) ? NULL : "the Avatar, Knight, Barbarian and Samurai are only Close Combat";
    switch (role)
    {
    case WSR_Close: case WSR_Tank:
        return (creature_has_melee_attack(t) && !rl_far(t)) ? NULL : "Close Combat or Tank without only melee attacks";
    case WSR_Ranged:
        return rl_far(t) ? NULL : "Ranged Combat without a ranged attack";
    case WSR_Support:
        return (rl_has(t, "SPEED") || rl_has(t, "ARMOUR") || rl_has(t, "REBOUND")) ? NULL : "Support without Speed, Armour or Rebound";
    case WSR_Healer:
        return rl_has(t, "HEAL") ? NULL : "Healer without Heal";
    default:
        return "no role";
    }
}

static void rt_siegeroles_server(void)
{
    const PlayerNumber h = rt_human();
    MapSlabCoord hx, hy;
    if ((h < 0) || !rt_heart_slab(h, &hx, &hy) || rl.done)
        return;
    const GameTurn now = game.play_gameturn;
    if (!rl.given && (now >= 200))
    {
        rl.given = true;
        SYNCLOG("Rule test: %d creatures given to player %d", rt_give(h, "TROLL", 6, 30) + rt_give(h, "ORC", 6, 30), (int)h);
    }
    const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    if (rl.land_turn == 0)
    {
        for (ThingIndex i = list->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
        {
            struct Thing *t = thing_get(i);
            if (thing_is_invalid(t))
                break;
            i = t->next_of_class;
            if ((now >= RT_RL_DAY) && (world_raid_hero_target(t) == h))
            {
                rl.land_turn = now;
                break;
            }
        }
        return;
    }
    if (!rl.looked && (now >= rl.land_turn + RT_RL_LOOK))
    {
        rl.looked = true;
        int heroes = 0, without = 0, misfits = 0, exceptions = 0, exceptions_close = 0, by_role[WSR_COUNT] = {0};
        char why[200] = "";
        guard = 0;
        for (ThingIndex i = list->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
        {
            struct Thing *t = thing_get(i);
            if (thing_is_invalid(t))
                break;
            i = t->next_of_class;
            if (world_raid_hero_target(t) != h)
                continue;
            heroes++;
            const int role = world_siege_role_of(t);
            if (role == WSR_None)
            {
                without++;
                continue;
            }
            by_role[role]++;
            const char *name = creature_code_name(t->model);
            if ((strcmp(name, "AVATAR") == 0) || (strcmp(name, "KNIGHT") == 0) || (strcmp(name, "BARBARIAN") == 0) ||
                (strcmp(name, "SAMURAI") == 0))
            {
                exceptions++;
                if (role == WSR_Close)
                    exceptions_close++;
            }
            const char *m = rl_misfit(t, role);
            if (m != NULL)
            {
                if (misfits == 0)
                    snprintf(why, sizeof(why), " (the first: %s %s: %s)", name, world_siege_role_name(role), m);
                misfits++;
            }
        }
        int kinds = 0;
        for (int r = WSR_Close; r < WSR_COUNT; r++)
            kinds += (by_role[r] > 0) ? 1 : 0;
        rt_check("roles_given", (heroes >= RT_RL_CAP) && (without == 0), "%d of player %d's %d Siege heroes have no role",
            without, (int)h, heroes);
        rt_check("roles_fit", (misfits == 0) && (heroes > 0), "%d of the %d heroes' roles don't fit them%s", misfits, heroes, why);
        rt_check("roles_close_only", (exceptions >= 3) && (exceptions_close == exceptions), "%d of the %d Avatars, Knights,"
            " Barbarians and Samurai are Close Combat", exceptions_close, exceptions);
        rt_check("roles_varied", kinds >= 4, "%d of the 5 roles given: Close Combat %d, Ranged Combat %d, Tank %d, Support %d,"
            " Healer %d", kinds, by_role[WSR_Close], by_role[WSR_Ranged], by_role[WSR_Tank], by_role[WSR_Support],
            by_role[WSR_Healer]);
        /* the save: the roles written, wiped and read back */
        {
            const size_t len = world_siege_roles_save_size();
            uint8_t *buf = (len > 0) ? (uint8_t *)malloc(len) : NULL;
            int kept = 0, before = 0;
            if (buf != NULL)
            {
                world_siege_roles_save(buf);
                int roles_before[RT_SIEGE_MAX];
                ThingIndex idx[RT_SIEGE_MAX];
                guard = 0;
                for (ThingIndex i = list->index; (i > 0) && (guard++ <= (long)THINGS_COUNT) && (before < RT_SIEGE_MAX);)
                {
                    struct Thing *t = thing_get(i);
                    if (thing_is_invalid(t))
                        break;
                    i = t->next_of_class;
                    if (world_siege_role_of(t) == WSR_None)
                        continue;
                    idx[before] = t->index;
                    roles_before[before++] = world_siege_role_of(t);
                }
                world_siege_roles_reset();
                world_siege_roles_load(buf, len);
                for (int k = 0; k < before; k++)
                    kept += (world_siege_role_of(thing_get(idx[k])) == roles_before[k]) ? 1 : 0;
                free(buf);
            }
            rt_check("roles_saved", (before > 0) && (kept == before), "%d of %d roles back after being saved and read (%lu"
                " bytes)", kept, before, (unsigned long)len);
        }
    }
    /* the heroes set down in the dungeon to fight; the ones that heal nobody hurt to 40%: the Healers have someone to heal */
    if (rl.looked && !rl.hurt)
    {
        rl.hurt = true;
        int hurt = 0, placed = 0, nfloor = 0;
        MapSlabCoord fx[64], fy[64];
        for (int r = 2; (r <= 8) && (nfloor < 64); r++)
            for (MapSlabCoord y = hy - r; (y <= hy + r) && (nfloor < 64); y++)
                for (MapSlabCoord x = hx - r; (x <= hx + r) && (nfloor < 64); x++)
                {
                    if ((abs(x - hx) != r) && (abs(y - hy) != r))
                        continue; /* (ring by ring outwards) */
                    const struct SlabMap *slb = get_slabmap_block(x, y);
                    if (!slabmap_block_invalid(slb) && (slabmap_owner(slb) == h) && rc_open_slab(slb) &&
                        !slab_kind_is_liquid(slb->kind))
                    {
                        fx[nfloor] = x;
                        fy[nfloor] = y;
                        nfloor++;
                    }
                }
        guard = 0;
        for (ThingIndex i = list->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
        {
            struct Thing *t = thing_get(i);
            if (thing_is_invalid(t))
                break;
            i = t->next_of_class;
            const struct CreatureControl *cctrl = creature_control_get_from_thing(t);
            if ((world_raid_hero_target(t) != h) || creature_control_invalid(cctrl))
                continue;
            if (nfloor > 0)
            {
                struct Coord3d pos;
                pos.x.val = subtile_coord_center(slab_subtile_center(fx[placed % nfloor]));
                pos.y.val = subtile_coord_center(slab_subtile_center(fy[placed % nfloor]));
                pos.z.val = 0;
                pos.z.val = get_floor_height_at(&pos);
                move_thing_in_map(t, &pos);
                reset_interpolation_of_thing(t);
                set_start_state(t);
                placed++;
            }
            if (world_siege_role_of(t) == WSR_Healer)
                continue;
            t->health = max(1L, (long)cctrl->max_health * 40 / 100);
            hurt++;
        }
        SYNCLOG("Rule test: %d of the Siege's heroes set down on %d slabs of player %d's floor round its heart; %d (not its"
            " Healers) hurt to 40%% of their health", placed, nfloor, (int)h, hurt);
    }
    struct WorldSiegeRoleStats st;
    world_siege_roles_stats(&st);
    const TbBool enough = (st.casts[0] > 0) && (st.casts[1] + st.casts[2] + st.casts[3] > 0) &&
        (st.combat[WSR_Ranged][0] + st.combat[WSR_Ranged][1] >= RT_RL_ENOUGH) &&
        (st.combat[WSR_Close][0] + st.combat[WSR_Close][1] + st.combat[WSR_Tank][0] + st.combat[WSR_Tank][1] >= RT_RL_ENOUGH);
    if (rl.looked && !rl.watched && ((now >= rl.land_turn + RT_RL_WATCH) || (enough && (now >= rl.land_turn + 600))))
    {
        rl.watched = true;
        SYNCLOG("Rule test: the watch ends %lu turns after the Siege landed", (unsigned long)(now - rl.land_turn));
        rt_check("healers_heal", (st.casts[0] > 0) && (st.heal_full == 0) && (st.heal_self_high == 0), "%ld Heals by Healers"
            " (%ld on heroes at full health, %ld on itself at half its health or more)", st.casts[0], st.heal_full,
            st.heal_self_high);
        const long buffs = st.casts[1] + st.casts[2] + st.casts[3];
        rt_check("supports_buff", (buffs > 0) && (st.buff_not_fighting == 0), "%ld buffs by Supports: Armour %ld, Rebound %ld,"
            " Speed %ld (%ld on heroes not fighting)", buffs, st.casts[1], st.casts[2], st.casts[3], st.buff_not_fighting);
        rt_check("casts_reach", (st.casts_on_other > 0) && (st.casts_out_of_reach == 0) && (st.max_cast_dist <= RT_RL_REACH),
            "%ld casts on fellow heroes; the furthest %ld from its caster (3 slabs: %d); %ld beyond", st.casts_on_other,
            st.max_cast_dist, RT_RL_REACH, st.casts_out_of_reach);
        const long rn = st.combat[WSR_Ranged][0] + st.combat[WSR_Ranged][1];
        const long cn = st.combat[WSR_Close][0] + st.combat[WSR_Close][1] + st.combat[WSR_Tank][0] + st.combat[WSR_Tank][1];
        const long cm = st.combat[WSR_Close][0] + st.combat[WSR_Tank][0];
        rt_check("ranged_from_afar", (rn >= 5) && (st.combat[WSR_Ranged][1] * 10 >= rn * 6), "Ranged Combat heroes fighting:"
            " %ld times from afar, %ld by hand", st.combat[WSR_Ranged][1], st.combat[WSR_Ranged][0]);
        rt_check("close_by_hand", (cn >= 5) && (cm * 10 >= cn * 6), "Close Combat and Tank heroes fighting: %ld times by hand,"
            " %ld from afar", cm, cn - cm);
        SYNCLOG("Rule test: Support and Healer heroes fighting with a ranged attack: %ld/%ld and %ld/%ld times from afar",
            st.combat[WSR_Support][1], st.combat[WSR_Support][0] + st.combat[WSR_Support][1], st.combat[WSR_Healer][1],
            st.combat[WSR_Healer][0] + st.combat[WSR_Healer][1]);
        rl.done = true;
        rt_done();
    }
}

/******************************************************************************/
/* gamerules (2026-12-10): a world made through Create World's Game Rules screen (the player's game sets them with
   KFX_RULES_SCREEN and clicks Create World) plays by them on its built-in server */

#define RT_GR_AT 300            /* the checks of what the world took (after the kit) */
#define RT_GR_HUNGER 1500       /* a creature's hunger looked at again this many turns later */
static struct { TbBool started, done; ThingIndex crt; long hunger0; } rgr;

static TbBool rgr_room(PlayerNumber h, const char *name, int *buildable, int *researchable)
{
    const struct Dungeon *dungeon = get_players_num_dungeon(h);
    const long id = get_id(room_desc, name);
    if (dungeon_invalid(dungeon) || (id <= 0))
        return false;
    *buildable = dungeon->room_buildable[id] & 1;
    *researchable = dungeon->room_resrchable[id] != 0;
    return true;
}

static void rt_gamerules_server(void)
{
    const PlayerNumber h = rt_human();
    MapSlabCoord hx, hy;
    if ((h < 0) || !rt_heart_slab(h, &hx, &hy) || rgr.done)
        return;
    const long t = (long)game.play_gameturn;
    if (!rgr.started && (t >= RT_GR_AT))
    {
        rgr.started = true;
        /* the choices the screen made: Gold x4, Player EXP -x4, Long days, raids Off, Wild Packs Off, World Bosses Off,
           seasons Off, walls Both; Hunger Disabled, Creatures EXP x6; Vampires 2, Skeletons no limit */
        const int want[WgrR_Count] = {2, 2, 0, 2, 0, 0, 0, 3, 1, 7, 3, 0, 8};
        char got[96];
        size_t n = 0;
        TbBool same = true;
        for (int r = 0; r < WgrR_Count; r++)
        {
            n += (size_t)snprintf(got + n, sizeof(got) - n, "%d", world_game_rule(r));
            same = same && (world_game_rule(r) == want[r]);
        }
        rt_check("rules_taken", same, "the world's rules %s (want 2202000317308)", got);
        rt_value("rules", "%s", got);
        rt_check("day_length", world_day_turns() == 2L * (12 + 8) * 60 * 20, "a day and its night last %ld turns (Long: %d)",
            world_day_turns(), 2 * (12 + 8) * 60 * 20);
        rt_check("gains_scaled", (world_rules_gold(h, 100) == 400) && (world_rules_player_xp(h, 100) == 25) &&
            (world_rules_train_xp(h, 100) == 600), "100 gold mined gives %ld, 100 XP %ld, 100 training XP %ld (x4, -x4, x6)",
            world_rules_gold(h, 100), world_rules_player_xp(h, 100), world_rules_train_xp(h, 100));
        rt_check("off_systems", (world_rules_raid_chance() == 0) && !world_rules_wild_packs() && !world_rules_seasons() &&
            (game.world_boss_until == 0) && world_rules_raid_walls() && world_rules_beetle_walls(),
            "raid chance %d, wild packs %d, seasons %d, the boss countdown %lu, walls %d/%d", world_rules_raid_chance(),
            (int)world_rules_wild_packs(), (int)world_rules_seasons(), (unsigned long)game.world_boss_until,
            (int)world_rules_raid_walls(), (int)world_rules_beetle_walls());
        rt_check("risen_limits", (world_rules_risen_cap(0) == 2) && (world_rules_risen_cap(1) == -1) && (world_rules_risen_cap(2) == 4),
            "Vampires %d, Skeletons %d, Ghosts %d (want 2, -1 no limit, 4)", world_rules_risen_cap(0), world_rules_risen_cap(1),
            world_rules_risen_cap(2));
        int wb = 0, wr = 0, tb = 0, tr = 0, lb = 0, lr = 0;
        const TbBool rooms = rgr_room(h, "WORKSHOP", &wb, &wr) && rgr_room(h, "TRAINING", &tb, &tr) &&
            rgr_room(h, "RESEARCH", &lb, &lr);
        const struct Dungeon *dungeon = get_players_num_dungeon(h);
        const long sight = get_id(power_desc, "POWER_SIGHT"), tunn = get_id(power_desc, "POWER_TUNNELLER");
        const TbBool sight_had = (sight > 0) && (dungeon->magic_level[sight] > 0);
        const long scav = get_id(room_desc, "SCAVENGER");
        rt_check("items", rooms && !wb && !wr && !tb && tr && lb && sight_had && !world_progress_room_banned((RoomKind)scav) &&
            !world_progress_power_banned((PowerKind)tunn) && world_progress_power_banned((PowerKind)get_id(power_desc, "POWER_ARMAGEDDON")),
            "Workshop %d/%d (off), Training %d/%d (researchable), Library %d/%d (unlocked), Sight of Evil %d (unlocked), the "
            "Scavenger Room banned %d (switched on), Tunneller banned %d (switched on), Armageddon banned %d",
            wb, wr, tb, tr, lb, lr, (int)sight_had, (int)world_progress_room_banned((RoomKind)scav),
            (int)world_progress_power_banned((PowerKind)tunn),
            (int)world_progress_power_banned((PowerKind)get_id(power_desc, "POWER_ARMAGEDDON")));
        rt_check("saved_with_world", world_game_rules_save_size() > 0, "the world's save carries its rules (%u bytes)",
            (unsigned)world_game_rules_save_size());
        struct Coord3d pos;
        pos.x.val = subtile_coord_center(slab_subtile_center(hx + 2));
        pos.y.val = subtile_coord_center(slab_subtile_center(hy));
        pos.z.val = 0;
        struct Thing *c = create_creature(&pos, (ThingModel)get_id(creature_desc, "TROLL"), h);
        if (!thing_is_invalid(c))
        {
            rgr.crt = c->index;
            rgr.hunger0 = (long)creature_control_get_from_thing(c)->hunger_level;
        }
        return;
    }
    if (rgr.started && (t >= RT_GR_AT + RT_GR_HUNGER))
    {
        const struct Thing *c = thing_get(rgr.crt);
        const long hl = thing_exists(c) ? (long)creature_control_get_from_thing(c)->hunger_level : -1;
        rt_check("no_hunger", thing_exists(c) && (hl <= rgr.hunger0), "a Troll's hunger %ld after %d turns (was %ld; Disabled)",
            hl, RT_GR_HUNGER, rgr.hunger0);
        rgr.done = true;
        rt_done();
    }
}

/* "tanks" (2026-12-11): an Imp hurt to a third goes to its Heart, smokes there until whole and goes back to work; a
   Bile Demon in a fight roars (Intimidation): the heroes within 2 slabs are held and fight it, and it doesn't roar
   again before its 20 seconds' cooldown. The heroes come from 11 subtiles away: it roars only once the one it fights
   is within 2 slabs, not when it first sees them (the user, 2026-12-11) */
#define RT_TK_IMP_AT    200
#define RT_TK_IMP_BY    700
#define RT_TK_TANK_AT   800
#define RT_TK_ROAR_BY   (RT_TK_TANK_AT + 400)
#define RT_TK_FIGHT     40
#define RT_TK_COOL      380
#define RT_TK_STAY_TO   190   /* held heroes checked every turn up to here: they stay on it (2026-12-12, rubberbanding) */
#define RT_TK_QUIET_AT  250   /* a Bile Demon outside a World Boss fight, a hero beside it: it must not roar (2026-12-12, */
#define RT_TK_QUIET_BY  650   /* the user: "Intimidation spell should only work on World Boss Event for now.") */
static struct {
    TbBool imp_made, imp_toking, imp_checked, tank_made, held_checked, fight_checked, stay_checked, done, quiet_made,
        quiet_checked;
    ThingIndex quiet;
    int32_t quiet_born;
    int stray, stray_turns;
    ThingIndex imp, demon;
    int32_t imp_born, demon_born;
    GameTurn cast_turn;
    int casts_at_cast;
} rtk;

static void rt_tanks_server(void)
{
    const PlayerNumber h = rt_human();
    if ((h < 0) || rtk.done)
        return;
    const struct Thing *heart = find_players_dungeon_heart(h);
    if (!thing_exists(heart))
        return;
    const GameTurn now = game.play_gameturn;
    if (!rtk.imp_made && (now >= RT_TK_IMP_AT))
    {
        rtk.imp_made = true;
        struct Coord3d pos = heart->mappos;
        pos.x.val += 6 * COORD_PER_STL;
        pos.z.val = 0;
        struct Thing *imp = create_creature(&pos, (ThingModel)get_id(creature_desc, "IMP"), h);
        if (!thing_is_invalid(imp))
        {
            struct CreatureControl *cctrl = creature_control_get_from_thing(imp);
            imp->health = cctrl->max_health / 3;
            rtk.imp = imp->index;
            rtk.imp_born = imp->creation_turn;
        }
        SYNCLOG("Rule test: an Imp of player %d at a third of its health, 6 subtiles from its Heart", (int)h);
    }
    if (!rtk.quiet_made && (now >= RT_TK_QUIET_AT))
    {
        rtk.quiet_made = true;
        world_intimidate_test_anywhere(false);
        struct Coord3d pos = heart->mappos;
        pos.x.val -= 9 * COORD_PER_STL;
        pos.z.val = 0;
        struct Thing *demon = create_creature(&pos, (ThingModel)get_id(creature_desc, "BILE_DEMON"), h);
        if (!thing_is_invalid(demon))
        {
            init_creature_level(demon, 7);
            rtk.quiet = demon->index;
            rtk.quiet_born = demon->creation_turn;
        }
        struct Coord3d hp = pos;
        hp.y.val -= 8 * COORD_PER_STL;
        struct Thing *hero = create_creature(&hp, (ThingModel)get_id(creature_desc, "ARCHER"), PLAYER_GOOD);
        if (!thing_is_invalid(hero))
            init_creature_level(hero, 3);
        SYNCLOG("Rule test: a Bile Demon of player %d outside any World Boss fight, an Archer 8 subtiles from it", (int)h);
    }
    if (rtk.quiet_made && !rtk.quiet_checked && (now >= RT_TK_QUIET_BY))
    {
        rtk.quiet_checked = true;
        int qc = 0;
        GameTurn qt = 0;
        const int qcasts = world_intimidate_casts(&qc, &qt);
        rt_check("no_roar_outside_boss", qcasts == 0, "%d roars outside a World Boss fight in %d turns", qcasts,
            RT_TK_QUIET_BY - RT_TK_QUIET_AT);
        struct Thing *q = thing_get(rtk.quiet);
        if (thing_is_creature(q) && (q->creation_turn == rtk.quiet_born))
            kill_creature(q, INVALID_THING, -1, CrDed_NoEffects | CrDed_NoUnconscious);
        world_intimidate_test_anywhere(true); /* the roar itself, tested as before */
    }
    struct Thing *imp = thing_get(rtk.imp);
    const TbBool imp_here = thing_is_creature(imp) && (imp->creation_turn == rtk.imp_born);
    if (rtk.imp_made && !rtk.imp_checked && imp_here)
    {
        const CrtrStateId st = get_creature_state_besides_move(imp);
        if ((st == CrSt_ImpToking) || (st == CrSt_CreatureGoingToSafetyForToking) ||
            (imp->continue_state == CrSt_ImpToking))
            rtk.imp_toking = true;
    }
    if (rtk.imp_made && !rtk.imp_checked && (now >= RT_TK_IMP_BY))
    {
        rtk.imp_checked = true;
        rt_check("imp_goes_to_heal", rtk.imp_toking, "the hurt Imp %s to its Heart to heal", rtk.imp_toking ? "went" : "never went");
        const struct CreatureControl *cctrl = imp_here ? creature_control_get_from_thing(imp) : NULL;
        const TbBool whole = (cctrl != NULL) && (imp->health >= cctrl->max_health);
        rt_check("imp_heals_whole", whole, "the Imp's health %ld of %ld after %d turns", imp_here ? (long)imp->health : -1L,
            (cctrl != NULL) ? (long)cctrl->max_health : -1L, RT_TK_IMP_BY - RT_TK_IMP_AT);
        const CrtrStateId st = imp_here ? get_creature_state_besides_move(imp) : CrSt_Unused;
        rt_check("imp_back_to_work", whole && (st != CrSt_ImpToking) && (st != CrSt_CreatureGoingToSafetyForToking),
            "the whole Imp's state %s", imp_here ? creature_state_code_name(st) : "(gone)");
    }
    if (!rtk.tank_made && (now >= RT_TK_TANK_AT))
    {
        rtk.tank_made = true;
        struct Coord3d pos = heart->mappos;
        pos.y.val += 5 * COORD_PER_STL;
        pos.z.val = 0;
        struct Thing *demon = create_creature(&pos, (ThingModel)get_id(creature_desc, "BILE_DEMON"), h);
        if (!thing_is_invalid(demon))
        {
            init_creature_level(demon, 7);
            rtk.demon = demon->index;
            rtk.demon_born = demon->creation_turn;
        }
        static const char *const kinds[3] = {"ARCHER", "DWARFA", "THIEF"};
        int made = 0;
        for (int k = 0; k < 3; k++)
        {
            struct Coord3d hp = pos;
            hp.x.val += (MapCoordDelta)(k - 1) * 3 * COORD_PER_STL;
            hp.y.val -= 11 * COORD_PER_STL;
            struct Thing *hero = create_creature(&hp, (ThingModel)get_id(creature_desc, kinds[k]), PLAYER_GOOD);
            if (!thing_is_invalid(hero))
            {
                init_creature_level(hero, 3);
                made++;
            }
        }
        SYNCLOG("Rule test: a Bile Demon of player %d and %d heroes 11 subtiles from it", (int)h, made);
        return;
    }
    if (!rtk.tank_made)
        return;
    int last_caster = 0;
    GameTurn last_turn = 0;
    const int casts = world_intimidate_casts(&last_caster, &last_turn);
    struct Thing *demon = thing_get(rtk.demon);
    const TbBool demon_here = thing_is_creature(demon) && (demon->creation_turn == rtk.demon_born);
    if ((rtk.cast_turn == 0) && (casts > 0) && (last_caster == rtk.demon))
    {
        rtk.cast_turn = last_turn;
        rtk.casts_at_cast = casts;
    }
    if ((rtk.cast_turn == 0) && (now >= RT_TK_ROAR_BY))
    {
        rt_check("tank_roars", false, "the Bile Demon never roared in %d turns (%d casts by others)", RT_TK_ROAR_BY - RT_TK_TANK_AT, casts);
        rtk.done = true;
        rt_done();
        return;
    }
    if (rtk.cast_turn == 0)
        return;
    rt_check("tank_roars", true, "the Bile Demon roared %ld turns after it was made", (long)(rtk.cast_turn - RT_TK_TANK_AT));
    if (!rtk.held_checked)
    {
        long dist = 0, first_dist = 0;
        GameTurn fight_turns = 0;
        world_intimidate_last_cast(&dist, &first_dist, &fight_turns);
        rt_check("roar_in_reach", (dist <= 2 * STL_PER_SLB * COORD_PER_STL), "its enemy %ld subtiles away at the roar (2 slabs"
            " are %d)", dist / COORD_PER_STL, 2 * STL_PER_SLB);
        rt_check("not_on_sight", (first_dist > 2 * STL_PER_SLB * COORD_PER_STL) && (fight_turns > 0), "its fight began with "
            "the enemy %ld subtiles away, %lu turns before the roar", first_dist / COORD_PER_STL, (unsigned long)fight_turns);
    }
    int held = 0, held_on_it = 0, held_fighting = 0;
    const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex i = list->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
    {
        struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        i = t->next_of_class;
        if (t->owner != PLAYER_GOOD)
            continue;
        if (world_intimidate_taunter(t) != demon)
            continue;
        held++;
        const struct CreatureControl *cctrl = creature_control_get_from_thing(t);
        if (!creature_control_invalid(cctrl) && (cctrl->combat_flags != 0))
        {
            held_fighting++;
            if (cctrl->combat.battle_enemy_idx == rtk.demon)
                held_on_it++;
        }
    }
    if (!rtk.held_checked)
    {
        rtk.held_checked = true;
        rt_check("enemies_held", demon_here && (held >= 1), "%d heroes held by the Bile Demon's roar", held);
    }
    if (rtk.fight_checked && !rtk.stay_checked)
    {
        /* every turn of the hold: a held hero in a fight fights the Bile Demon, never back on its first target */
        if (held_fighting > held_on_it)
        {
            rtk.stray_turns++;
            rtk.stray += held_fighting - held_on_it;
        }
        if (now >= rtk.cast_turn + RT_TK_STAY_TO)
        {
            rtk.stay_checked = true;
            rt_check("held_stay", rtk.stray_turns == 0, "%d turns of %d with a held hero fighting another (%d in all)",
                rtk.stray_turns, RT_TK_STAY_TO - RT_TK_FIGHT, rtk.stray);
        }
    }
    if (!rtk.fight_checked && (now >= rtk.cast_turn + RT_TK_FIGHT))
    {
        rtk.fight_checked = true;
        rt_check("held_fight_tank", (held_fighting > 0) && (held_on_it == held_fighting), "%d of the %d held heroes in a fight"
            " fight the Bile Demon (%d held)", held_on_it, held_fighting, held);
    }
    if (now >= rtk.cast_turn + RT_TK_COOL)
    {
        const int again = casts - rtk.casts_at_cast;
        rt_check("cooldown", again == 0, "%d more casts in %d turns after the roar (the"
            " last by thing %d)", again, RT_TK_COOL, last_caster);
        rtk.done = true;
        rt_done();
    }
}

/******************************************************************************/
/* The Keeper's Champion (2026-12-12): named, stronger; one change a week; felled it is not killed - out a day, its
   keeper's creatures at half damage; struck again while down it stays down, counted once; it wakes one level lower */

static struct Thing *rt_make_one(PlayerNumber p, const char *kind, int level, int dx, int dy)
{
    const struct Thing *heart = find_players_dungeon_heart(p);
    const long model = get_id(creature_desc, kind);
    if (!thing_exists(heart) || (model <= 0))
        return INVALID_THING;
    struct Coord3d pos = heart->mappos;
    pos.x.val += (MapCoordDelta)dx * COORD_PER_STL;
    pos.y.val += (MapCoordDelta)dy * COORD_PER_STL;
    pos.z.val = 0;
    struct Thing *c = create_creature(&pos, (ThingModel)model, p);
    if (!thing_is_invalid(c) && (level > 1))
        init_creature_level(c, (CrtrExpLevel)(level - 1));
    return c;
}

#define RT_CH_MAKE_AT 100
#define RT_CH_NAME_AT 120
static struct {
    ThingIndex champ, other;
    int32_t champ_born, other_born;
    HitPoints health_before;
    int level_before;
    GameTurn fell_at;
    TbBool woke_checked;
    GameTurn p2;            /* after it woke: the aura, the turned Champion, a new one */
    PlayerNumber q;
} rch;

static void rt_champion_server(void)
{
    const PlayerNumber h = rt_human();
    if (h < 0)
        return;
    const GameTurn t = game.play_gameturn;
    if (t == RT_CH_MAKE_AT)
    {
        struct Thing *a = rt_make_one(h, "TROLL", 8, -2, 3);
        struct Thing *b = rt_make_one(h, "ORC", 8, 2, 3);
        if (!thing_is_invalid(a))
        {
            rch.champ = a->index;
            rch.champ_born = a->creation_turn;
            rch.health_before = creature_control_get_from_thing(a)->max_health;
            rch.level_before = creature_control_get_from_thing(a)->exp_level;
        }
        if (!thing_is_invalid(b))
        {
            rch.other = b->index;
            rch.other_born = b->creation_turn;
        }
        SYNCLOG("Rule test: a level-8 Troll and Orc for player %d", (int)h);
    }
    struct Thing *a = thing_get(rch.champ);
    const TbBool a_here = (rch.champ != 0) && thing_is_creature(a) && (a->creation_turn == rch.champ_born);
    struct Thing *b = thing_get(rch.other);
    const TbBool b_here = (rch.other != 0) && thing_is_creature(b) && (b->creation_turn == rch.other_born);
    if (t == RT_CH_NAME_AT)
    {
        if (!a_here || !b_here)
        {
            rt_check("named", false, "the test's creatures were not made");
            rt_done();
            return;
        }
        world_champion_packet_choose(h, a->index);
    }
    if (t == RT_CH_NAME_AT + 20)
    {
        const struct CreatureControl *cc = creature_control_get_from_thing(a);
        rt_check("named", a_here && world_champion_is(a) && (game.world_ch_thing[h] == a->index), "Champion of player %d: index %d "
            "(the Troll is %d)", (int)h, (int)game.world_ch_thing[h], (int)rch.champ);
        rt_check("stronger", a_here && (cc->max_health > rch.health_before) && (world_champion_speed(a, 100) == 105) &&
            (world_champion_armour_percent(a) >= 105), "max health %ld from %ld, speed 100 -> %ld, armour %ld%%, %d keeper levels on top",
            (long)cc->max_health, (long)rch.health_before, world_champion_speed(a, 100), world_champion_armour_percent(a),
            (int)game.world_ch_bonus[h]);
        world_champion_packet_choose(h, b->index); /* (too soon: one change a week) */
    }
    if (t == RT_CH_NAME_AT + 40)
    {
        rt_check("week_wait", (game.world_ch_thing[h] == rch.champ) && (world_champion_wait_seconds(h) > 0), "after naming another "
            "at once the Champion is index %d; %ld seconds to wait", (int)game.world_ch_thing[h], world_champion_wait_seconds(h));
        rch.fell_at = t;
        kill_creature(a, INVALID_THING, -1, CrDed_Default);
    }
    if ((rch.fell_at != 0) && (t == rch.fell_at + 20))
    {
        rt_check("felled_not_dead", a_here && creature_is_being_unconscious(a) && (game.world_ch_out_until[h] != 0) &&
            (game.world_ch_felled[h] == 1), "after a killing blow the Troll is here %d, unconscious %d, health %ld; out until %lu, "
            "felled %lu", (int)a_here, a_here ? (int)creature_is_being_unconscious(a) : 0, a_here ? (long)a->health : -1L,
            (unsigned long)game.world_ch_out_until[h], (unsigned long)game.world_ch_felled[h]);
        const HitPoints dmg = b_here ? world_champion_adjust_damage(a, b, 100) : -1;
        rt_check("half_damage", dmg == 50, "while it lies fallen another creature of its keeper deals %ld of 100", (long)dmg);
        if (a_here)
            kill_creature(a, INVALID_THING, -1, CrDed_Default); /* (struck again while down) */
    }
    if ((rch.fell_at != 0) && (t == rch.fell_at + 40))
        rt_check("struck_again", a_here && creature_is_being_unconscious(a) && (game.world_ch_felled[h] == 1), "struck again while "
            "down: here %d, unconscious %d, felled %lu", (int)a_here, a_here ? (int)creature_is_being_unconscious(a) : 0,
            (unsigned long)game.world_ch_felled[h]);
    if ((rch.fell_at != 0) && (t > rch.fell_at + 40) && (game.world_ch_out_until[h] == 0) && !rch.woke_checked)
    {
        rch.woke_checked = true;
        const struct CreatureControl *cc = creature_control_get_from_thing(a);
        const HitPoints dmg = b_here ? world_champion_adjust_damage(a, b, 100) : -1;
        const long want = 100L * (100L + 2L * (b_here ? world_champion_aura(b) : 0)) / 100L; /* (+2% if near it) */
        rt_check("wakes_lower", a_here && !creature_is_being_unconscious(a) && ((int)cc->exp_level == rch.level_before - 1) &&
            (dmg == want), "%lu turns after it fell: here %d, unconscious %d, level %d (was %d); another creature deals %ld of 100 "
            "(%ld wanted: the aura)", (unsigned long)(t - rch.fell_at), (int)a_here, a_here ? (int)creature_is_being_unconscious(a) : 0,
            a_here ? (int)cc->exp_level + 1 : 0, rch.level_before + 1, (long)dmg, want);
        rch.p2 = t;
    }
    /* the aura (2026-12-12): +2% to its keeper's creatures within 5 slabs; then its captors turn it: its keeper strikes at
       half until it names another, and the turned one wears its new keeper's crown */
    if ((rch.p2 != 0) && (t == rch.p2 + 1) && a_here && b_here)
    {
        struct Coord3d pos = a->mappos;
        pos.x.val += COORD_PER_STL;
        move_thing_in_map(b, &pos);
    }
    if ((rch.p2 != 0) && (t == rch.p2 + 5))
    {
        const HitPoints dmg = (a_here && b_here) ? world_champion_adjust_damage(a, b, 100) : -1;
        rt_check("aura", a_here && b_here && (world_champion_aura(b) == 1) && (dmg == 102), "beside its Champion the Orc has %d "
            "Champions near and deals %ld of 100", b_here ? world_champion_aura(b) : -1, (long)dmg);
        rch.q = PLAYER_GOOD; /* (no other keeper here: the heroes take it; a neutral one would rejoin at the Heart) */
        for (PlayerNumber q = 0; q < PLAYERS_MAX; q++)
            if ((q != h) && (q != PLAYER_GOOD) && (q != PLAYER_NEUTRAL) && player_exists(get_player(q)) &&
                thing_exists(find_players_dungeon_heart(q)))
            {
                rch.q = q;
                break;
            }
        SYNCLOG("Rule test: the Champion goes over to player %d (its captors)", (int)rch.q);
        if (a_here)
            change_creature_owner(a, rch.q);
    }
    if ((rch.p2 != 0) && (t == rch.p2 + 30))
    {
        const HitPoints dmg = b_here ? world_champion_adjust_damage(a, b, 100) : -1;
        rt_check("turned_half", (game.world_ch_thing[h] == 0) && world_champion_debuff(h) && (dmg == 50), "after its Champion "
            "went over: Champion %d, half strength %d, the Orc deals %ld of 100", (int)game.world_ch_thing[h],
            (int)world_champion_debuff(h), (long)dmg);
        if ((rch.q != PLAYER_NEUTRAL) && (rch.q != PLAYER_GOOD))
        {
            TbBool crowned = false;
            for (int k = 0; k < WCH_EXTRA_MAX; k++)
                crowned |= a_here && (game.world_ch_extra_thing[k] == a->index) && (game.world_ch_extra_owner[k] == rch.q);
            rt_check("turned_crown", crowned && a_here && world_champion_is(a), "the turned Troll is player %d's Champion: %d",
                (int)rch.q, (int)crowned);
        }
        world_champion_test_open_week(h);
        if (b_here)
            world_champion_packet_choose(h, b->index);
    }
    if ((rch.p2 != 0) && (t == rch.p2 + 50))
    {
        rt_check("new_ends_half", b_here && (game.world_ch_thing[h] == b->index) && !world_champion_debuff(h), "after naming the "
            "Orc: Champion %d (the Orc is %d), half strength %d", (int)game.world_ch_thing[h], b_here ? (int)b->index : -1,
            (int)world_champion_debuff(h));
        rt_done();
    }
    if ((rch.fell_at != 0) && !rch.woke_checked && (t > rch.fell_at + (GameTurn)world_day_turns() + 600))
    {
        rt_check("wakes_lower", false, "not awake %lu turns after it fell (a day is %ld turns)", (unsigned long)(t - rch.fell_at),
            world_day_turns());
        rt_done();
    }
}

/******************************************************************************/
/* Past Lives (2026-12-12), through a real Temple: a 3x3 Temple east of the Heart; a level-30 Troll set on its pool (as a
   drop there does) waits on the offer; a reroll adds a kind for its gold; Reincarnate waits for every choice; the Troll
   sinks and is reborn as the kind picked, rising, one past life on (its petals), still its keeper's Champion; then an Orc
   on its "last life" (the offer's count set to 4): Reincarnate is refused, Cancel throws it back out of the pool */

#define RT_PL_LATE 2400
static struct {
    ThingIndex a, b, born;
    int32_t a_born, b_born;
    ThingModel kind;
    GoldAmount gold;
    MapSlabCoord tx, ty;
    GameTurn chosen_at, born_at, b_at, cancel_at;
    TbBool b_offer_checked;
} rpl;

static TbBool rt_pl_temple(PlayerNumber h)
{
    MapSlabCoord hx, hy;
    if (!rt_heart_slab(h, &hx, &hy))
        return false;
    const int hroom = get_slabmap_block(hx, hy)->room_index;
    int e = 1;
    while ((e < 6) && (get_slabmap_block(hx + e, hy)->room_index == hroom))
        e++;
    const RoomKind temple = (RoomKind)get_id(room_desc, "TEMPLE");
    int placed = 0;
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = 0; dx < 3; dx++)
        {
            const struct SlabMap *slb = get_slabmap_block(hx + e + dx, hy + dy);
            if (slabmap_block_invalid(slb) || (slb->room_index > 0))
                continue;
            if (!room_is_invalid(place_room(h, temple, slab_subtile_center(hx + e + dx), slab_subtile_center(hy + dy))))
                placed++;
        }
    rpl.tx = hx + e + 1;
    rpl.ty = hy;
    const TbBool pool = subtile_has_sacrificial_on_top(slab_subtile_center(rpl.tx), slab_subtile_center(rpl.ty));
    SYNCLOG("Rule test: a Temple of %d slabs for player %d, its middle at slab (%d,%d): pool %d", placed, (int)h, (int)rpl.tx,
        (int)rpl.ty, (int)pool);
    return pool;
}

/** As a drop on the Temple's pool does: the creature there, sinking to be offered. */
static void rt_pl_onto_pool(struct Thing *c)
{
    struct Coord3d pos;
    pos.x.val = subtile_coord_center(slab_subtile_center(rpl.tx));
    pos.y.val = subtile_coord_center(slab_subtile_center(rpl.ty));
    pos.z.val = 0;
    pos.z.val = get_thing_height_at(c, &pos);
    move_thing_in_map(c, &pos);
    internal_set_thing_state(c, CrSt_CreatureSacrifice);
}

static struct Thing *rt_pl_find_born(PlayerNumber h, ThingModel kind, GameTurn after)
{
    const struct Dungeon *dungeon = get_players_num_dungeon(h);
    long guard = 0;
    for (long i = dungeon_invalid(dungeon) ? 0 : dungeon->creatr_list_start; (i > 0) && (guard++ < CREATURES_COUNT);)
    {
        struct Thing *c = thing_get(i);
        if (!thing_exists(c))
            break;
        const struct CreatureControl *cc = creature_control_get_from_thing(c);
        if (creature_control_invalid(cc))
            break;
        i = cc->players_next_creature_idx;
        if ((c->model == kind) && ((GameTurn)c->creation_turn > after))
            return c;
    }
    return INVALID_THING;
}

static void rt_pastlives_server(void)
{
    const PlayerNumber h = rt_human();
    if (h < 0)
        return;
    const GameTurn t = game.play_gameturn;
    struct Dungeon *dungeon = get_players_num_dungeon(h);
    if (t == 100)
    {
        const TbBool pool = rt_pl_temple(h);
        struct Thing *a = rt_make_one(h, "TROLL", 30, -2, 3);
        struct Thing *b = rt_make_one(h, "ORC", 30, 2, 3);
        if (!thing_is_invalid(a))
        {
            rpl.a = a->index;
            rpl.a_born = a->creation_turn;
        }
        if (!thing_is_invalid(b))
        {
            rpl.b = b->index;
            rpl.b_born = b->creation_turn;
        }
        player_add_offmap_gold(h, 600000);
        SYNCLOG("Rule test: a level-30 Troll and Orc and 600,000 gold for player %d", (int)h);
        if (!pool || thing_is_invalid(a) || thing_is_invalid(b))
        {
            rt_check("offer_made", false, "no Temple pool (%d) or no test creatures", (int)pool);
            rt_done();
            return;
        }
    }
    struct Thing *a = thing_get(rpl.a);
    const TbBool a_here = (rpl.a != 0) && thing_is_creature(a) && (a->creation_turn == rpl.a_born);
    struct Thing *b = thing_get(rpl.b);
    const TbBool b_here = (rpl.b != 0) && thing_is_creature(b) && (b->creation_turn == rpl.b_born);
    if ((t == 105) && a_here)
        rt_pl_onto_pool(a);
    if ((t == 110) && a_here)
        world_champion_packet_choose(h, a->index); /* (the Troll is its keeper's Champion: it is reborn the Champion) */
    if (t == 130)
    {
        rt_check("offer_made", a_here && (game.world_pl_thing[h] == rpl.a) && (game.world_pl_cand[h][0] != 0) &&
            (game.world_pl_cand[h][0] != a->model) && (game.world_pl_pick[h] == 1), "on the pool: offer for index %d (the Troll %d, "
            "state %d): %s, picked %d; abilities %d,%d,%d,%d (chosen %d); vices chosen %d", (int)game.world_pl_thing[h], (int)rpl.a,
            a_here ? (int)a->active_state : -1, creature_code_name(game.world_pl_cand[h][0]), (int)game.world_pl_pick[h],
            (int)game.world_pl_spells[h][0], (int)game.world_pl_spells[h][1], (int)game.world_pl_spells[h][2],
            (int)game.world_pl_spells[h][3], (int)game.world_pl_spell[h], (int)game.world_pl_vice[h]);
        rpl.gold = dungeon_invalid(dungeon) ? 0 : dungeon->total_money_owned;
        if (a_here)
        {
            world_misdeeds_packet_pick(h, a->index, 140); /* (not ready: the ability not chosen yet, when it has one) */
            rt_check("not_ready_early", (game.world_pl_answer[h] == 0) || (game.world_pl_spell[h] == 255), "Reincarnate before an "
                "ability was chosen: answer %d (ability chosen %d)", (int)game.world_pl_answer[h], (int)game.world_pl_spell[h]);
            world_misdeeds_packet_pick(h, a->index, 100); /* reroll */
        }
    }
    /* the open offer through a save (2026-12-12, the user: "Save it"): written as a world save writes it, the game's copy
       wiped as a load leaves it, then the creature still on the pool gets it back as it was */
    static uint16_t rt_pl_saved_c1;
    if ((t == 134) && a_here)
    {
        const size_t n = world_pastlives_save_size();
        uint8_t *buf = (n > 0) ? (uint8_t *)malloc(n) : NULL;
        rt_pl_saved_c1 = game.world_pl_cand[h][1];
        if (buf != NULL)
        {
            world_pastlives_save(buf);
            const TbBool read = world_pastlives_load(buf, n);
            free(buf);
            game.world_pl_thing[h] = 0;
            memset(game.world_pl_cand[h], 0, sizeof(game.world_pl_cand[h]));
            game.world_pl_pick[h] = 0;
            game.world_pl_rerolls[h] = 0;
            SYNCLOG("Rule test: the open offer saved (%lu bytes, read back %d) and wiped from the game", (unsigned long)n, (int)read);
        } else
            SYNCLOG("Rule test: no open offer to save");
    }
    if (t == 138)
        rt_check("offer_saved", a_here && (game.world_pl_thing[h] == rpl.a) && (game.world_pl_rerolls[h] == 1) &&
            (rt_pl_saved_c1 != 0) && (game.world_pl_cand[h][1] == rt_pl_saved_c1), "after a save and a load the offer is index %d "
            "(the Troll %d), rerolls %d, second kind %s (was %s)", (int)game.world_pl_thing[h], (int)rpl.a,
            (int)game.world_pl_rerolls[h], creature_code_name(game.world_pl_cand[h][1]), creature_code_name(rt_pl_saved_c1));
    if (t == 140)
    {
        const GoldAmount now = dungeon_invalid(dungeon) ? 0 : dungeon->total_money_owned;
        rt_check("reroll_adds", (game.world_pl_cand[h][1] != 0) && (game.world_pl_cand[h][1] != game.world_pl_cand[h][0]) &&
            (rpl.gold - now == 100000) && (game.world_pl_rerolls[h] == 1), "second kind %s; %ld gold taken; rerolls %d",
            creature_code_name(game.world_pl_cand[h][1]), (long)(rpl.gold - now), (int)game.world_pl_rerolls[h]);
        if (a_here)
        {
            world_misdeeds_packet_pick(h, a->index, 111); /* the second kind */
            if (game.world_pl_spells[h][0] != 0)
                world_misdeeds_packet_pick(h, a->index, 120);
            if (game.world_pl_vices[h][0] != 0)
                world_misdeeds_packet_pick(h, a->index, 130);
            rpl.kind = game.world_pl_cand[h][1];
            world_misdeeds_packet_pick(h, a->index, 140);
            rt_check("reincarnate_chosen", (game.world_pl_pick[h] == 2) && (game.world_pl_answer[h] == 1), "picked %d, answer %d",
                (int)game.world_pl_pick[h], (int)game.world_pl_answer[h]);
            rpl.chosen_at = t;
        }
    }
    if ((rpl.chosen_at != 0) && (rpl.born_at == 0))
    {
        struct Thing *born = rt_pl_find_born(h, rpl.kind, rpl.chosen_at);
        if (!thing_is_invalid(born))
        {
            rpl.born = born->index;
            rpl.born_at = t;
            rt_check("reborn", (born->active_state == CrSt_CreatureBeingSummoned) && !a_here, "%lu turns after Reincarnate the Troll "
                "is gone (%d) and a %s rises (index %d, state %d)", (unsigned long)(t - rpl.chosen_at), (int)!a_here,
                creature_code_name(rpl.kind), (int)born->index, (int)born->active_state);
        }
    }
    if ((rpl.born_at != 0) && (t == rpl.born_at + 60))
    {
        struct Thing *born = thing_get(rpl.born);
        const TbBool here = (rpl.born != 0) && thing_is_creature(born) && (born->model == rpl.kind);
        rt_check("one_past_life", here && (world_misdeeds_petal_lives(born) == 1), "its petals: %d past lives",
            here ? world_misdeeds_petal_lives(born) : -1);
        rt_check("champion_reborn", here && (game.world_ch_thing[h] == rpl.born), "Champion of player %d: index %d (reborn index %d)",
            (int)h, (int)game.world_ch_thing[h], (int)rpl.born);
        rt_check("risen", here && (born->active_state != CrSt_CreatureBeingSummoned) && !(born->movement_flags & TMvF_BeingSacrificed),
            "60 turns on (a rise takes 48): state %d, rising %d", here ? (int)born->active_state : -1,
            here ? (int)((born->movement_flags & TMvF_BeingSacrificed) != 0) : -1);
        if (b_here)
        {
            rt_pl_onto_pool(b);
            rpl.b_at = t;
        }
    }
    if ((rpl.b_at != 0) && (t == rpl.b_at + 10) && (game.world_pl_thing[h] == rpl.b))
        game.world_pl_lives[h] = 4; /* (its last life: the panel's warning shows for a while) */
    if ((rpl.b_at != 0) && (t == rpl.b_at + 25) && !rpl.b_offer_checked)
    {
        rpl.b_offer_checked = true;
        const TbBool held = b_here && (game.world_pl_thing[h] == rpl.b) && (game.world_pl_lives[h] == 4);
        if (b_here)
        {
            world_misdeeds_packet_pick(h, b->index, 120);
            world_misdeeds_packet_pick(h, b->index, 130);
            world_misdeeds_packet_pick(h, b->index, 140);
        }
        rt_check("last_life_refused", held && (game.world_pl_answer[h] == 0), "the Orc on the pool: offer %d (the Orc %d); "
            "Reincarnate on the last life: answer %d", (int)game.world_pl_thing[h], (int)rpl.b, (int)game.world_pl_answer[h]);
        if (b_here)
            world_misdeeds_packet_pick(h, b->index, 142);
        rpl.cancel_at = t;
    }
    if ((rpl.cancel_at != 0) && (t == rpl.cancel_at + 120))
    {
        const CrtrStateId st = b_here ? get_creature_state_besides_interruptions(b) : CrSt_Unused;
        rt_check("cancel_throws_out", b_here && !(b->movement_flags & TMvF_BeingSacrificed) && (game.world_pl_thing[h] == 0) &&
            (st != CrSt_CreatureSacrifice) && (st != CrSt_CreatureBeingSacrificed), "120 turns after Cancel: the Orc here %d, "
            "sinking %d, state %d, offer %d", (int)b_here, b_here ? (int)((b->movement_flags & TMvF_BeingSacrificed) != 0) : -1,
            (int)st, (int)game.world_pl_thing[h]);
        rt_done();
    }
    if (t > RT_PL_LATE)
    {
        rt_check((rpl.born_at == 0) ? "reborn" : "cancel_throws_out", false, "not reached by turn %lu", (unsigned long)t);
        rt_done();
    }
}

static const struct RtScenario rt_scenarios[] = {
    {"raids", rt_raids_server, rt_raids_client, NULL},
    {"siege", rt_siege_server, rt_siege_client, NULL},
    {"siegeskip", rt_siegeskip_server, rt_siegeskip_client, NULL},
    {"siegecamp", rt_siegecamp_server, rt_siegecamp_client, NULL},
    {"siegeroles", rt_siegeroles_server, NULL, NULL},
    {"wild", rt_wild_server, NULL, rt_wild_spawned},
    {"biome", rt_biome_server, rt_biome_client, NULL},
    {"workshop", rt_workshop_server, NULL, NULL},
    {"levels", rt_levels_server, NULL, NULL},
    {"names", rt_names_server, rt_names_client, NULL},
    {"save", rt_save_server, NULL, NULL},
    {"load", rt_load_server, rt_load_client, NULL},
    {"seedA", rt_seeds_server, NULL, NULL},
    {"seedB", rt_seeds_server, NULL, NULL},
    {"bosses", rt_boss_server, NULL, NULL},
    {"keepers", rt_keepers_server, NULL, NULL},
    {"assist", NULL, rt_assist_client, NULL},
    {"owner", NULL, NULL, NULL}, /* (pause and speed: KFX_BUILTIN_TEST's own lines, read by the runner) */
    {"gamerules", rt_gamerules_server, NULL, NULL},
    {"tanks", rt_tanks_server, NULL, NULL},
    {"champion", rt_champion_server, NULL, NULL},
    {"pastlives", rt_pastlives_server, NULL, NULL},
};

static const struct RtScenario *rt_scen(void)
{
    static int which = -2;
    if (which == -2)
    {
        which = -1;
        const char *v = getenv("KFX_RULETEST");
        if ((v != NULL) && (v[0] != '\0'))
        {
            for (size_t i = 0; i < sizeof(rt_scenarios) / sizeof(rt_scenarios[0]); i++)
                if (strcmp(v, rt_scenarios[i].name) == 0)
                    which = (int)i;
            if (which < 0)
                SYNCLOG("RULE %s FAIL no such scenario", v);
            else
                SYNCLOG("Rule test: scenario %s on %s", v, netstate_dedicated() ? "the world's machine" : "this game");
        }
    }
    return (which >= 0) ? &rt_scenarios[which] : NULL;
}

TbBool world_ruletest_on(void)
{
    return rt_scen() != NULL;
}

/* test switch KFX_PICKCHECK=1 (2026-12-11, a player: "with these flies, I can pick one up but the other three can't" from
   the Creatures list): every 400 turns, how many of the player's own creatures this machine's Creatures list could pick
   up, and why not the others (the ground under them not revealed here: a joined game holds the map only round its view
   and its heart). On the world's machine and the player's game alike, to compare. */
static void rt_pickcheck(TbBool client)
{
    static int on = -1;
    static GameTurn last = 0;
    static ThingIndex asked = 0;
    static int checks = 0;
    if (on < 0)
        on = (getenv("KFX_PICKCHECK") != NULL) ? 1 : 0;
    if (!on || !world_mode_active() || (game.play_gameturn < 100) || ((last != 0) && (game.play_gameturn < last + 400)))
        return;
    const PlayerNumber p = client ? my_player_number : rt_human();
    const struct Thing *heart = find_players_dungeon_heart(p);
    if ((p < 0) || !thing_exists(heart))
        return;
    last = game.play_gameturn;
    checks++;
    if (client && (asked != 0))
        SYNCLOG("Pick check (the player's game): the creature asked for, index %d, %s", (int)asked,
            thing_is_in_power_hand_list(thing_get(asked), p) ? "is in the hand" : "is NOT in the hand");
    const struct Dungeon *d = get_players_num_dungeon(p);
    int total = 0, ok = 0, unrevealed = 0, other = 0, logged = 0;
    long far_ok = 0, far_no = 0;
    long guard = 0;
    for (ThingIndex i = d->creatr_list_start; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
    {
        struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        const struct CreatureControl *cc = creature_control_get_from_thing(t);
        if (creature_control_invalid(cc))
            break;
        i = cc->players_next_creature_idx;
        total++;
        const long dist = max(labs((long)t->mappos.x.stl.num - (long)heart->mappos.x.stl.num),
            labs((long)t->mappos.y.stl.num - (long)heart->mappos.y.stl.num)) / STL_PER_SLB;
        const TbBool stock = can_thing_be_picked_up_by_player(t, p);
        const TbBool pick = !thing_is_picked_up(t) && (stock || world_pick_own_creature_off_map(t, p));
        if (client && pick && !stock && (asked == 0) && (checks >= 2)) /* (not on the world's first turn here) */
        {
            /* once: the list's pick of a creature whose ground isn't here, as pick_up_creature_of_model_and_gui_job asks */
            asked = t->index;
            set_players_packet_action(get_player(p), PckA_UsePwrHandPick, t->index, 0, 0, 0);
            SYNCLOG("Pick check (the player's game): asked the world to pick up %s index %d, %ld slabs from its heart, on "
                "ground not held here", thing_model_name(t), (int)t->index, dist);
        }
        const TbBool rev = map_block_revealed(get_map_block_at(t->mappos.x.stl.num, t->mappos.y.stl.num), p);
        if (pick)
        {
            ok++;
            far_ok = max(far_ok, dist);
        } else
        {
            far_no = (far_no == 0) ? dist : min(far_no, dist);
            if (!rev)
                unrevealed++;
            else
                other++;
            if (logged++ < 6)
                SYNCLOG("Pick check (%s): %s index %d, %ld slabs from its heart: can't be picked up here (its ground %s here)",
                    client ? "the player's game" : "the world's machine", thing_model_name(t), (int)t->index, dist,
                    rev ? "revealed" : "NOT revealed");
        }
    }
    SYNCLOG("Pick check (%s) at turn %lu: %d own creatures (not Imps): %d can be picked up from the list here (farthest %ld "
        "slabs from the heart), %d can't (nearest %ld slabs): %d on ground not revealed here, %d otherwise",
        client ? "the player's game" : "the world's machine", (unsigned long)game.play_gameturn, total, ok, far_ok,
        total - ok, far_no, unrevealed, other);
}

void world_ruletest_server_turn(void)
{
    rt_pickcheck(false);
    const struct RtScenario *sc = rt_scen();
    if ((sc == NULL) || rt_finished || (sc->server_turn == NULL) || !world_mode_active())
        return;
    sc->server_turn();
}

void world_ruletest_client_turn(void)
{
    rt_pickcheck(true);
    const struct RtScenario *sc = rt_scen();
    if ((sc == NULL) || rt_finished || !world_mode_active())
        return;
    rt_client_speed();
    if (sc->client_turn != NULL)
        sc->client_turn();
}

void world_ruletest_saved(int slot, TbBool ok)
{
    const struct RtScenario *sc = rt_scen();
    if ((sc == NULL) || rt_finished || (strcmp(sc->name, "save") != 0))
        return;
    char fp[240];
    rt_fingerprint((rt_save_h >= 0) ? rt_save_h : PLAYER0, fp, sizeof(fp));
    rt_check("saved", ok, "the owner's save in slot %d %s at turn %lu: %s", slot, ok ? "written" : "FAILED",
        (unsigned long)game.play_gameturn, fp);
    rt_value("fingerprint", "%s", fp);
    if (ok && (rt_saved_turn == 0))
        rt_saved_turn = game.play_gameturn;
}

void world_ruletest_autosave(int slot, const char *why)
{
    const struct RtScenario *sc = rt_scen();
    if (sc == NULL)
        return;
    rt_value("autosave_slot", "%d", slot); /* (which slot a world's autosaves take: seedA and seedB) */
    rt_value("autosave_key", "%s", world_key_text());
    if (strcmp(sc->name, "save") != 0)
        return;
    char fp[240];
    rt_fingerprint((rt_save_h >= 0) ? rt_save_h : PLAYER0, fp, sizeof(fp));
    SYNCLOG("Rule test: the autosave (%s) in slot %d at turn %lu holds %s", why, slot, (unsigned long)game.play_gameturn, fp);
    rt_value("fingerprint", "%s", fp);
}

void world_ruletest_after_load(void)
{
    if (rt_scen() != NULL)
        rt_loaded = true;
}

void world_ruletest_wild_spawned(const struct Thing *thing)
{
    const struct RtScenario *sc = rt_scen();
    if ((sc == NULL) || rt_finished || (sc->wild_spawned == NULL) || thing_is_invalid(thing))
        return;
    sc->wild_spawned(thing);
}
