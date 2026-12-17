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
#include "thing_stats.h"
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
#include "config_objects.h"
#include "creature_control.h"
#include "creature_jobs.h"
#include "creature_states.h"
#include "dungeon_data.h"
#include "player_computer.h"
#include "keeperfx.hpp"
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
#include "world_migrate.h"
#include "bflib_planar.h"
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
#include "world_circles.h"
#include "creature_groups.h"
#include "world_progress.h"
#include "world_threat.h"
#include "creature_weapon.h"
#include "creature_batform.h"
#include "creature_submerge.h"
#include "config_crtrmodel.h"
#include "creature_graphics.h"
#include "engine_render.h"
#include "creature_instances.h"
#include "world_intimidate.h"
#include "world_wild.h"
#include "world_workshop.h"
#include "world_keepsake.h"
#include "spdigger_stack.h"
#include "creature_instances.h"
#include "config_magic.h"
#include "room_list.h"
#include "world_resurrect.h"
#include "world_torture.h"
#include "creature_states_hero.h"
#include "room_util.h"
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
 *  a player's cap with one portal, 10). */
static int rt_cap(PlayerNumber p)
{
    struct Dungeon *dungeon = get_players_num_dungeon(p);
    return dungeon_invalid(dungeon) ? world_rules_creature_start() : (int)dungeon->max_creatures_attracted;
}

static double rt_cap_mod(PlayerNumber p)
{
    return 1.0 + 0.01 * (double)max(0, rt_cap(p) - world_rules_creature_start());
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

/* siegeretry: lose the morning on day 3, then every landing until night. Day 4 is safe.
   Day 5 must deliver once, even after reloading the raid extra. Day 6 recovers the same day. */
enum RtSiegeFault world_ruletest_siege_fault(PlayerNumber p)
{
    const struct RtScenario *sc = rt_scen();
    if ((sc == NULL) || (strcmp(sc->name, "siegeretry") != 0) || (p != rt_human()))
        return RtSiege_None;
    const GameTurn now = game.play_gameturn;
    if ((now >= RT_SK_DAWN(3)) && (now < RT_SK_DAWN(4)))
    {
        const GameTurn t = now - RT_SK_DAWN(3);
        if (t < 200) return RtSiege_Away;
        if (t < 400) return RtSiege_Read;
        if (t < 600) return RtSiege_Ground;
        if (t < 800) return RtSiege_Zero;
        return RtSiege_Partial;
    }
    if ((now >= RT_SK_DAWN(6)) && (now < RT_SK_DAWN(6) + 400))
        return RtSiege_Partial;
    return RtSiege_None;
}

static void rt_siegeretry_server(void)
{
    const PlayerNumber h = rt_human();
    if (h < 0)
        return;
    const GameTurn now = game.play_gameturn;
    if (now == 200)
        rt_give(h, "TROLL", 5, 6);
    if (now == RT_SK_DAWN(2) + 100)
        rt_check("warned", rt_siege_notice(h), "notice before the missed morning");
    if ((now == RT_SK_DAWN(4) + 100) || (now == RT_SK_DAWN(5) + 300))
    {
        const size_t len = world_raids_extra_save_size();
        uint8_t *buf = (uint8_t *)malloc(len);
        TbBool ok = false;
        if ((len > 0) && (buf != NULL))
        {
            world_raids_extra_save(buf);
            world_raids_extra_reset();
            ok = world_raids_extra_load(buf, len);
        }
        free(buf);
        rt_check(now < RT_SK_DAWN(5) ? "pending_saved" : "landed_saved", ok, "raid extra %lu bytes", (unsigned long)len);
    }
    static int early, carried, retried, avatars, leaders, kinds;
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
        if ((now < RT_SK_DAWN(5) + 50) || ((now >= RT_SK_DAWN(6)) && (now < RT_SK_DAWN(6) + 400)))
            early++;
        else if (now < RT_SK_DAWN(6))
        {
            carried++;
            avatars += t->model == get_id(creature_desc, "AVATAR");
            leaders += t->model == get_id(creature_desc, "TUNNELLER");
            for (int m = 0; m < 6; m++)
                if (t->model == get_id(creature_desc, rt_siege_must[m]))
                    kinds |= 1 << m;
        }
        else
            retried++;
        world_remove_thing_quietly(t); /* end it immediately so duplicate deliveries are observable */
    }
    if (now == RT_SK_DAWN(5) + 800)
        rt_check("carried_once", (carried == 20) && (avatars == 1) && (leaders == 3) && (kinds == 63) &&
            (world_siege_dial(h) == 2), "day 5: %d heroes, %d Avatars, %d leaders, kinds %d", carried, avatars, leaders, kinds);
    if (now >= RT_SK_DAWN(6) + 900)
    {
        rt_check("no_partial", early == 0, "%d heroes during failed attempts or safe day", early);
        rt_check("retry_once", (retried == 20) && (carried == 20), "day 5: %d heroes, day 6: %d", carried, retried);
        rt_done();
    }
}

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
    /* the Siege: its time, its groups (a Tunneller leads each; on the Siege's first days more Tunnellers come among the
       others, so the leaders are counted: 2026-12-16, the 50-hero Siege of the new creature cap) */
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
        if ((now <= rc.land_turn + 100) && (t->model == tunneller) && (!creature_is_group_member(t) || creature_is_group_leader(t)))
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
    /* the Heart stays whole while the fight is watched: the roles are looked at, not the Heart (with the level curve,
       2026-12-14, the heroes' spells hit harder and the Heart fell about 300 turns after they were set down by it) */
    if (rl.hurt && !rl.watched)
    {
        struct Thing *heartng = get_player_soul_container(h);
        if (thing_exists(heartng))
            heartng->health = get_object_model_stats(heartng->model)->health;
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
           seasons Off, walls Both; Hunger Disabled, Creatures EXP x6; the creature cap 120, 7 a portal; Vampires 2,
           Skeletons no limit */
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
        /* the creature cap typed on the Creatures tab (2026-12-16): 120, and 7 more a portal after the first (a player
           starts at 10: 2026-12-17) */
        rt_check("creature_cap", (world_rules_creature_cap() == 120) && (world_rules_creatures_per_portal() == 7) &&
            (rt_cap(h) >= 10) && (rt_cap(h) <= 120) && (((rt_cap(h) - 10) % 7 == 0) || (rt_cap(h) == 120)),
            "the world's creature cap %d, %d a portal; player %d's cap %d (want 120, 7: 10 and 7 more for each portal "
            "after the first, at most 120)", world_rules_creature_cap(), world_rules_creatures_per_portal(), (int)h, rt_cap(h));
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
        struct Thing *a = rt_make_one(h, "TROLL", 30, -2, 3);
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
        SYNCLOG("Rule test: a level-30 Troll and level-8 Orc for player %d", (int)h);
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
        world_misdeeds_packet_pick(h, a->index, MdPick_Reincarnate);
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
        rt_check("mark_wakes", a_here && world_reincarnation_marked(a) && world_reincarnation_enabled(h, a),
            "Champion keeps its mark through knockout and level loss");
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
static int rt_att_gem(PlayerNumber h, int stat, int val, int passive, int pval, int spell);
static struct {
    uint32_t gem;           /* a gem the Troll wears: the reborn wears it too (the user, 2026-12-16) */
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
        const int g = !thing_is_invalid(a) ? rt_att_gem(h, WksS_Health, 30, 0, 0, 0) : -1;
        rpl.gem = (g >= 0) ? game.world_keepsakes[h][g].id : 0;
        if ((g < 0) || !world_keepsake_slot(h, g, a, 0, "the rule test"))
            rpl.gem = 0;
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
    {
        world_misdeeds_packet_pick((h + 1) % PLAYERS_MAX, a->index, MdPick_Reincarnate);
        rt_check("owner_only", !world_reincarnation_marked(a), "another keeper cannot mark this Troll");
        world_misdeeds_packet_pick(h, a->index, MdPick_Reincarnate);
        rt_check("marked", world_reincarnation_marked(a), "the keeper marks its level 30 Troll");
        rt_pl_onto_pool(a);
    }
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
    if ((rpl.born_at != 0) && (t == rpl.born_at + 5) && b_here)
    {
        world_misdeeds_packet_pick(h, b->index, MdPick_Reincarnate);
        make_creature_unconscious(b);
        creature_control_get_from_thing(b)->conscious_back_turns = 15;
    }
    if ((rpl.born_at != 0) && (t == rpl.born_at + 10))
        rt_check("marked_knockout", b_here && creature_is_being_unconscious(b) && world_reincarnation_marked(b),
            "ordinary Orc is unconscious with its mark intact");
    if ((rpl.born_at != 0) && (t == rpl.born_at + 60))
    {
        struct Thing *born = thing_get(rpl.born);
        const TbBool here = (rpl.born != 0) && thing_is_creature(born) && (born->model == rpl.kind);
        if (here)
            world_misdeeds_packet_pick(h, born->index, MdPick_Reincarnate);
        rt_check("level_gate", here && !world_reincarnation_marked(born) && !world_reincarnation_enabled(h, born),
            "reborn creature below level 30 has no mark and cannot be marked");
        rt_check("one_past_life", here && (world_misdeeds_petal_lives(born) == 1), "its petals: %d past lives",
            here ? world_misdeeds_petal_lives(born) : -1);
        rt_check("champion_reborn", here && (game.world_ch_thing[h] == rpl.born), "Champion of player %d: index %d (reborn index %d)",
            (int)h, (int)game.world_ch_thing[h], (int)rpl.born);
        const struct WorldKeepsakeSet *ks = here ? world_keepsake_set_of(born) : NULL;
        rt_check("gems_reborn", (rpl.gem != 0) && (ks != NULL) && (ks->gem[0].id == rpl.gem), "the gem %u the Troll wore: the "
            "reborn wears %u", (unsigned)rpl.gem, (ks != NULL) ? (unsigned)ks->gem[0].id : 0u);
        rt_check("risen", here && (born->active_state != CrSt_CreatureBeingSummoned) && !(born->movement_flags & TMvF_BeingSacrificed),
            "60 turns on (a rise takes 48): state %d, rising %d", here ? (int)born->active_state : -1,
            here ? (int)((born->movement_flags & TMvF_BeingSacrificed) != 0) : -1);
        if (b_here)
        {
            rt_check("orc_wakes", !creature_is_being_unconscious(b) && world_reincarnation_marked(b),
                "ordinary Orc wakes marked and is offered without a second click");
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
        if (b_here)
        {
            world_misdeeds_packet_pick(h, b->index, MdPick_Reincarnate);
            const TbBool marked = world_reincarnation_marked(b);
            world_misdeeds_packet_pick(h, b->index, MdPick_CancelReincarnation);
            rt_check("cancel_mark", marked && !world_reincarnation_marked(b), "cancel before the drop");
            rt_pl_onto_pool(b);
        }
    }
    if ((rpl.cancel_at != 0) && (t == rpl.cancel_at + 145))
    {
        rt_check("unmarked_sinks", b_here && (game.world_pl_thing[h] == 0) && (b->movement_flags & TMvF_BeingSacrificed),
            "unmarked level 30 Orc: offer %d, sinking %d", (int)game.world_pl_thing[h],
            (int)(b_here && (b->movement_flags & TMvF_BeingSacrificed)));
        rt_done();
    }
    if (t > RT_PL_LATE)
    {
        rt_check((rpl.born_at == 0) ? "reborn" : "cancel_throws_out", false, "not reached by turn %lu", (unsigned long)t);
        rt_done();
    }
}

/******************************************************************************/
/* "curve" (2026-12-14, the user: "Rebalance creature level scaling"): the level curve (thing_stats.c) and what follows
   it. Up to level 10 the stock straight line; then each level adds no more than the one before, joining without a jump;
   about 10x at level 50 and 14x at level 100 with the shipped creature.cfg; creature health, strength and spell damage
   on it; the Workshop's and Lightning Strike's level multipliers rise from 1x. Prints the table (levels 1, 10, 20, 50,
   100) to the log: run_rules.ps1 -Only curve. */

static void rt_curve_line(int lvl, int g, int gs)
{
    const long m = world_level_scale_permille(lvl - 1, g), line = 100 + (long)g * (lvl - 1);
    const long sm = world_level_scale_permille(lvl - 1, gs);
    const long old = 100 + (long)game.conf.crtr_conf.exp.spell_damage_increase_on_exp * (lvl - 1);
    SYNCLOG("Level curve: level %3d: health/strength %2ld.%03ldx (straight line %2ld.%02ldx), creature spells %2ld.%03ldx "
        "(stock %ld.%02ldx)", lvl, m / 1000, m % 1000, line / 100, line % 100, sm / 1000, sm % 1000, old / 100, old % 100);
}

static void rt_curve_server(void)
{
    const PlayerNumber h = rt_human();
    if ((h < 0) || ((long)game.play_gameturn != 300))
        return;
    const int g = (int)game.conf.crtr_conf.exp.health_increase_on_exp, gs = (int)endless_spell_damage_increase_on_exp;
    SYNCLOG("Level curve: health %d%%, strength %d%%, creature spells %d%% a level; falloff %d levels past 10", g,
        (int)game.conf.crtr_conf.exp.strength_increase_on_exp, gs, (int)endless_level_curve_falloff);
    static const int shown[] = {1, 10, 20, 50, 100};
    for (size_t i = 0; i < sizeof(shown) / sizeof(shown[0]); i++)
        rt_curve_line(shown[i], g, gs);
    TbBool stock = true;
    for (int l = 0; l < CREATURE_MAX_LEVEL; l++)
        stock = stock && (world_level_scale_permille(l, g) == 1000 + 10 * g * l);
    rt_check("stock_to_10", stock, "levels 1 to 10 %s the stock line (level 10: %d)", stock ? "follow" : "DO NOT follow",
        (int)world_level_scale_permille(CREATURE_MAX_LEVEL - 1, g));
    const int step9 = world_level_scale_permille(CREATURE_MAX_LEVEL - 1, g) - world_level_scale_permille(CREATURE_MAX_LEVEL - 2, g);
    const int step10 = world_level_scale_permille(CREATURE_MAX_LEVEL, g) - world_level_scale_permille(CREATURE_MAX_LEVEL - 1, g);
    rt_check("smooth_join", (step10 <= step9) && (step10 * 100 >= step9 * 85), "level 10 adds %d, level 11 adds %d (thousandths)",
        step9, step10);
    TbBool falls = true;
    int worst = 0, prev = step9;
    for (int l = CREATURE_MAX_LEVEL; l < CREATURE_MAX_LEVEL_LIMIT; l++)
    {
        const int step = world_level_scale_permille(l, g) - world_level_scale_permille(l - 1, g);
        if ((step <= 0) || (step > prev + 1)) /* (a thousandth either way is the rounding of whole thousandths) */
        {
            falls = false;
            worst = l + 1;
        }
        prev = step;
    }
    rt_check("diminishing", falls, "every level past 10 adds more than nothing and no more than the one before%s (level "
        "100 adds %d thousandths)", falls ? "" : " - NOT at every level", prev);
    if (!falls)
        SYNCLOG("Level curve: first level out of step: %d", worst);
    const long at50 = world_level_scale_permille(49, g), at100 = world_level_scale_permille(99, g);
    rt_check("targets", (g != 35) || (endless_level_curve_falloff != ENDLESS_LEVEL_CURVE_FALLOFF) ||
        ((at50 >= 9500) && (at50 <= 10500) && (at100 >= 13000) && (at100 <= 15000)), "level 50 %ld.%03ldx, level 100 "
        "%ld.%03ldx (about 10x and 14x with the shipped creature.cfg)", at50 / 1000, at50 % 1000, at100 / 1000, at100 % 1000);
    const struct Dungeon *dungeon = get_dungeon(h);
    const long spell_mod = dungeon_invalid(dungeon) ? 100 : (long)dungeon->modifier.spell_damage;
    const HitPoints hp = compute_creature_max_health(1000, 49);
    const long st = compute_creature_max_strength(100, 49);
    const long sp = compute_creature_attack_spell_damage(1000, 0, 49, h);
    const HitPoints dot = compute_creature_spell_damage_over_time(1000, 49, h);
    const long want_sp = (long)((int64_t)1000 * world_level_scale_permille(49, gs) / 1000 * spell_mod / 100);
    const TbBool stats = (hp == (HitPoints)at50) && (st == (long)((int64_t)100 * world_level_scale_permille(49,
        (int)game.conf.crtr_conf.exp.strength_increase_on_exp) / 1000)) && (sp == want_sp) && (dot == (HitPoints)want_sp);
    rt_check("creature_stats", stats, "a level-50 creature with 1000 health, 100 strength and a 1000 spell: %ld health, "
        "%ld strength, %ld spell, %ld a turn over time (spells want %ld)", (long)hp, st, sp, (long)dot, want_sp);
    for (int what = 0; what < 3; what++)
    {
        static const char *const names[] = {"Workshop trap", "Workshop door", "Lightning Strike"};
        static const char *const checks[] = {"workshop_rises", "doors_rise", "lightning_rises"};
        const int top = world_level_curve_test_top(what);
        TbBool rises = (world_level_curve_test_mult(what, 1) == 1000);
        char line[200];
        int len = snprintf(line, sizeof(line), "Level curve: %s levels:", names[what]);
        for (int l = 1; l <= top; l++)
        {
            const long m = world_level_curve_test_mult(what, l);
            if ((l > 1) && (m <= world_level_curve_test_mult(what, l - 1)))
                rises = false;
            if ((len > 0) && (len < (int)sizeof(line)))
                len += snprintf(line + len, sizeof(line) - (size_t)len, " %ld.%02ldx", m / 1000, (m % 1000) / 10);
        }
        SYNCLOG("%s", line);
        rt_check(checks[what], rises, "%d levels, from 1x, each above the last%s", top, rises ? "" : " - NOT");
    }
    const long lp = world_lightning_level_permille(h);
    rt_check("lightning_cast", lp == world_level_curve_test_mult(2, 1), "a new keeper's Lightning Strike: %ld.%03ldx from "
        "its level", lp / 1000, lp % 1000);
    rt_done();
}

/* weapon: the summoned weapon (creature_weapon.c, creature property SUMMONED_WEAPON; the Vampire Lord's sword).
 * The kind is a mod's, so the scene gives the property to the Orc for the test: an Orc of level 8 by the Heart, then
 * a hero Knight beside it. Promises: no weapon out of battle; the weapon is never out without having formed first
 * (the forming takes CREATURE_WEAPON_CHANGE_TURNS); it stays out CREATURE_WEAPON_HOLD_TURNS after the last
 * fighting turn, then fades; then the Orc is unarmed again. */
#define RT_WPN_AT 300
#define RT_WPN_GIVE_UP 2400

static void rt_weapon_server(void)
{
    static ThingIndex orc = 0;
    static long drawn_at = -1, out_at = -1, last_fight = -1, sheathe_at = -1;
    static TbBool over = false, popped = false;
    const PlayerNumber h = rt_human();
    if ((h < 0) || over)
        return;
    const long t = (long)game.play_gameturn - RT_WPN_AT;
    if (t < 0)
        return;
    const long model = get_id(creature_desc, "ORC");
    if (t == 0)
    {
        const struct Thing *heart = find_players_dungeon_heart(h);
        struct CreatureModelConfig *crconf = creature_stats_get((ThingModel)model);
        struct Coord3d pos = heart->mappos;
        pos.y.val += 3 * COORD_PER_STL;
        pos.z.val = 0;
        set_flag(crconf->model_flags, CMF_SummonedWeapon);
        struct Thing *o = create_creature(&pos, (ThingModel)model, h);
        if (thing_is_invalid(o))
        {
            rt_check("away_out_of_battle", false, "no Orc could be made");
            over = true;
            rt_done();
            return;
        }
        init_creature_level(o, 7);
        orc = o->index;
        return;
    }
    struct Thing *o = thing_get(orc);
    const struct CreatureControl *oc = creature_control_get_from_thing(o);
    if (!thing_exists(o) || creature_control_invalid(oc) || (t > RT_WPN_GIVE_UP))
    {
        rt_check("away_out_of_battle", false, "turn %ld: the Orc is gone or the fight never ended", t);
        rt_check("forms_first", false, "formed at %ld, out at %ld", drawn_at, out_at);
        rt_check("held_then_fades", false, "last fighting turn %ld, fading from %ld", last_fight, sheathe_at);
        rt_check("away_again", false, "not reached");
        over = true;
        clear_flag(creature_stats_get((ThingModel)model)->model_flags, CMF_SummonedWeapon);
        rt_done();
        return;
    }
    const int phase = creature_weapon_phase(o);
    if (t == 40)
    {
        rt_check("away_out_of_battle", phase == WpnPh_Away, "40 turns with no enemy: weapon phase %d (1 = away)", phase);
        struct Coord3d pos = o->mappos;
        pos.x.val += 4 * COORD_PER_STL;
        struct Thing *k = create_creature(&pos, (ThingModel)get_id(creature_desc, "KNIGHT"), PLAYER_GOOD);
        if (thing_is_invalid(k))
            rt_check("forms_first", false, "no Knight could be made");
        return;
    }
    if (t < 40)
        return;
    if ((oc->combat_flags != 0) || (phase == WpnPh_Drawing))
        last_fight = (oc->combat_flags != 0) ? t : last_fight;
    if ((phase == WpnPh_Drawing) && (drawn_at < 0))
        drawn_at = t;
    if ((phase == WpnPh_Out) && (out_at < 0))
    {
        out_at = t;
        popped = (drawn_at < 0);
        rt_check("forms_first", !popped && (out_at - drawn_at == CREATURE_WEAPON_CHANGE_TURNS),
            "the weapon formed from turn %ld and was out at %ld (%d turns of forming)", drawn_at, out_at, CREATURE_WEAPON_CHANGE_TURNS);
    }
    if ((phase == WpnPh_Sheathing) && (sheathe_at < 0) && (out_at >= 0))
    {
        sheathe_at = t;
        /* (the phase is worked out before the turn's fighting is known: one turn either way) */
        rt_check("held_then_fades", (last_fight >= 0) && (sheathe_at - last_fight >= CREATURE_WEAPON_HOLD_TURNS - 1),
            "last fighting turn %ld, the weapon fades from %ld (held %d turns)", last_fight, sheathe_at, CREATURE_WEAPON_HOLD_TURNS);
    }
    if ((sheathe_at >= 0) && (t == sheathe_at + CREATURE_WEAPON_CHANGE_TURNS + 2))
    {
        rt_check("away_again", (phase == WpnPh_Away) || (oc->combat_flags != 0),
            "%d turns after the fading began: weapon phase %d (1 = away)", CREATURE_WEAPON_CHANGE_TURNS + 2, phase);
        over = true;
        clear_flag(creature_stats_get((ThingModel)model)->model_flags, CMF_SummonedWeapon);
        rt_done();
    }
}

/******************************************************************************/
/* submerge: moving underwater (creature_submerge.c; the Sahuagin, the user's design of 2026-12-15). The kind is a
 * mod's, so the scene gives the property SUBMERGE to the Orc: a pool of water east of the Heart, a wild (heroes') Orc
 * of level 3 waiting under it, and the keeper's Troll of level 1 set down on its slab. Promises: the grab's chance is
 * the user's (100% up to its own level, 10% less a level above); under water it is not drawn, not hit and not
 * fought; it grabs what steps on its slab, jumping out where it is seen; the one dragged is seen going down; the
 * drag lasts 3 seconds and hurts it (never to death); then both are out and fight. */
#define RT_SUB_AT 300
#define RT_SUB_GIVE_UP 400

static void rt_submerge_server(void)
{
    static ThingIndex orc = 0, troll = 0;
    static long grab_at = -1, drag_at = -1, leap_at = -1, out_at = -1;
    static HitPoints troll_health = 0;
    static TbBool over = false, seen_jump = false, seen_sinking = false;
    const PlayerNumber h = rt_human();
    if ((h < 0) || over)
        return;
    const long t = (long)game.play_gameturn - RT_SUB_AT;
    if (t < 0)
        return;
    const long omodel = get_id(creature_desc, "ORC");
    if (t == 0)
    {
        MapSlabCoord hx = 0, hy = 0;
        if (!rt_heart_slab(h, &hx, &hy))
            return;
        rt_check("chance_rule", (creature_submerge_grab_chance(2, 0) == 100) && (creature_submerge_grab_chance(2, 2) == 100)
            && (creature_submerge_grab_chance(2, 3) == 90) && (creature_submerge_grab_chance(2, 5) == 70)
            && (creature_submerge_grab_chance(2, 12) == 0),
            "levels 3 against 1, 3, 4, 6, 13: %d%% %d%% %d%% %d%% %d%%", creature_submerge_grab_chance(2, 0),
            creature_submerge_grab_chance(2, 2), creature_submerge_grab_chance(2, 3), creature_submerge_grab_chance(2, 5),
            creature_submerge_grab_chance(2, 12));
        for (int dx = 3; dx <= 7; dx++)
            for (int dy = -1; dy <= 1; dy++)
                rt_slab(game.neutral_player_num, hx + dx, hy + dy, SlbT_WATER);
        creature_submerge_set_model(omodel, true);
        struct Coord3d pos;
        pos.x.val = subtile_coord_center(slab_subtile_center(hx + 5));
        pos.y.val = subtile_coord_center(slab_subtile_center(hy));
        pos.z.val = 0;
        struct Thing *o = create_creature(&pos, (ThingModel)omodel, PLAYER_GOOD);
        pos.x.val = subtile_coord_center(slab_subtile_center(hx + 1));
        struct Thing *k = create_creature(&pos, (ThingModel)get_id(creature_desc, "TROLL"), h);
        if (thing_is_invalid(o) || thing_is_invalid(k))
        {
            rt_check("hidden_untouchable", false, "no Orc or Troll could be made");
            over = true;
            creature_submerge_set_model(omodel, false);
            rt_done();
            return;
        }
        init_creature_level(o, 2);
        init_creature_level(k, 0);
        orc = o->index;
        troll = k->index;
        rt_check("goes_under", creature_submerge_begin(o, true), "the Orc on water goes under at once");
        return;
    }
    struct Thing *o = thing_get(orc);
    struct Thing *k = thing_get(troll);
    struct CreatureControl *oc = creature_control_get_from_thing(o);
    struct CreatureControl *kc = creature_control_get_from_thing(k);
    if (!thing_exists(o) || !thing_exists(k) || creature_control_invalid(oc) || creature_control_invalid(kc) || (t > RT_SUB_GIVE_UP))
    {
        rt_check("grabs_it", grab_at >= 0, "turn %ld: Orc or Troll gone, or nothing happened (grab at %ld)", t, grab_at);
        rt_check("seen_going_down", false, "not reached");
        rt_check("drag_3_seconds", false, "drag from %ld, out at %ld", drag_at, leap_at);
        rt_check("out_and_fight", false, "not reached");
        over = true;
        creature_submerge_set_model(omodel, false);
        rt_done();
        return;
    }
    if (t == 5)
    {
        rt_check("hidden_untouchable", (creature_submerge_look(o) == SubLook_Hidden) && !thing_is_shootable(o, h, HitTF_EnemyCreatures)
            && !creature_will_attack_creature(k, o) && (thing_is_shootable(k, PLAYER_GOOD, HitTF_EnemyCreatures)),
            "look %d (2 = hidden), shootable %d, the Troll would fight it %d", creature_submerge_look(o),
            (int)thing_is_shootable(o, h, HitTF_EnemyCreatures), (int)creature_will_attack_creature(k, o));
        /* the Troll is set down on its slab */
        struct Coord3d pos = o->mappos;
        pos.x.val += 60;
        pos.z.val = get_floor_height_at(&pos);
        move_thing_in_map(k, &pos);
        troll_health = k->health;
        return;
    }
    if (t < 5)
        return;
    const int ph = creature_submerge_phase(o);
    if ((ph == 3) && (grab_at < 0))
        grab_at = t;
    if ((ph == 3) && (creature_submerge_look(o) != SubLook_Hidden))
        seen_jump = true;
    if ((ph == 4) && (drag_at < 0))
        drag_at = t;
    if ((ph == 4) && flag_is_set(kc->stateblock_flags, CCSpl_Dragged) && (creature_submerge_look(k) == SubLook_Faded)
        && flag_is_set(k->movement_flags, TMvF_BeingSacrificed) && (kc->sacrifice.animation_counter < kc->sacrifice.animation_duration))
        seen_sinking = true;
    if ((ph == 5) && (leap_at < 0))
        leap_at = t;
    if ((grab_at >= 0) && (ph == 0) && (out_at < 0))
    {
        out_at = t;
        rt_check("grabs_it", (grab_at <= 10) && seen_jump, "grabbed %ld turns after it stepped on the slab, seen jumping out %d",
            grab_at - 5, (int)seen_jump);
        rt_check("seen_going_down", seen_sinking, "the Troll drawn sinking and see-through while dragged: %d", (int)seen_sinking);
        rt_check("drag_3_seconds", (drag_at >= 0) && (leap_at - drag_at >= 59) && (leap_at - drag_at <= 61)
            && (k->health < troll_health) && (k->health > 0),
            "dragged from %ld to %ld (%ld turns, 60 = 3 s), health %d -> %d", drag_at, leap_at, leap_at - drag_at,
            (int)troll_health, (int)k->health);
    }
    if ((out_at >= 0) && (t == out_at + 3))
    {
        rt_check("out_and_fight", (oc->stateblock_flags == 0) && (kc->stateblock_flags == 0)
            && !flag_is_set(o->movement_flags, TMvF_BeingSacrificed) && !flag_is_set(k->movement_flags, TMvF_BeingSacrificed)
            && (creature_submerge_look(o) == SubLook_Solid) && ((oc->combat_flags != 0) || (kc->combat_flags != 0)),
            "blocked %d/%d, look %d, fighting %d/%d", (int)oc->stateblock_flags, (int)kc->stateblock_flags,
            creature_submerge_look(o), (int)(oc->combat_flags != 0), (int)(kc->combat_flags != 0));
        over = true;
        creature_submerge_set_model(omodel, false);
        rt_done();
    }
}

/******************************************************************************/
/* batform: the spell effect BAT_FORM (creature_batform.c; the Vampire Lord's Swarm of Bats). The spell is a mod's, so
 * the scene gives the effect to the Sight spell for the test: an Orc of level 8 on a strip of claimed ground running
 * 11 slabs east of the Heart. Promises: under the spell it is a swarm (hidden, not hit, its bats round it); the
 * swarm flies BATFORM_REACH_SLABS and no further, never through anything solid; then it is itself again, on the
 * floor, free to act; and with a wall close ahead the spell does nothing at all. */
#define RT_BAT_AT 300
#define RT_BAT_GIVE_UP 400

static void rt_batform_server(void)
{
    static ThingIndex orc = 0;
    static struct Coord3d from;
    static long cast_at = -1, landed_at = -1;
    static TbBool over = false, in_wall = false, shown = false;
    static struct SpellConfig kept;
    const PlayerNumber h = rt_human();
    if ((h < 0) || over)
        return;
    const long t = (long)game.play_gameturn - RT_BAT_AT;
    if (t < 0)
        return;
    const SpellKind spell = (SpellKind)get_id(spell_desc, "SPELL_SIGHT");
    struct SpellConfig *spconf = get_spell_config(spell);
    MapSlabCoord hx = 0, hy = 0;
    if (t == 0)
    {
        if (!rt_heart_slab(h, &hx, &hy))
            return;
        for (int dx = 2; dx <= 12; dx++)
            for (int dy = -1; dy <= 1; dy++)
                rt_slab(h, hx + dx, hy + dy, SlbT_CLAIMED);
        struct Coord3d pos;
        pos.x.val = subtile_coord_center(slab_subtile_center(hx + 2));
        pos.y.val = subtile_coord_center(slab_subtile_center(hy));
        pos.z.val = 0;
        struct Thing *o = create_creature(&pos, (ThingModel)get_id(creature_desc, "ORC"), h);
        if (thing_is_invalid(o))
        {
            rt_check("becomes_swarm", false, "no Orc could be made");
            over = true;
            rt_done();
            return;
        }
        init_creature_level(o, 7);
        orc = o->index;
        kept = *spconf;
        spconf->spell_flags = CSAfF_BatForm;
        spconf->duration = 60;
        spconf->aura_effect = effect_or_effect_element_id("EFFECTELEMENT_CLEANSE_DURATION");
        spconf->aura_duration = 0;
        spconf->aura_frequency = 0;
        spconf->linked_power = 0;
        return;
    }
    struct Thing *o = thing_get(orc);
    struct CreatureControl *oc = creature_control_get_from_thing(o);
    if (!thing_exists(o) || creature_control_invalid(oc) || (t > RT_BAT_GIVE_UP))
    {
        rt_check("becomes_swarm", false, "turn %ld: the Orc is gone or the flight never ended (cast at %ld, landed at %ld)", t, cast_at, landed_at);
        rt_check("flies_six_slabs", false, "not reached");
        rt_check("itself_again", false, "not reached");
        rt_check("wall_stops_it", false, "not reached");
        over = true;
        *spconf = kept;
        rt_done();
        return;
    }
    if (t == 2)
    {
        from = o->mappos;
        o->move_angle_xy = ANGLE_EAST;
        apply_spell_effect_to_thing(o, spell, 8, h);
        cast_at = t;
        return;
    }
    if (cast_at < 0)
        return;
    if (landed_at < 0)
    {
        if (creature_in_bat_form(o))
        {
            in_wall = in_wall || thing_in_wall_at(o, &o->mappos);
            if ((t == cast_at + 14) && !shown)
            {
                int bats = 0;
                const struct StructureList *el = get_list_for_thing_class(TCls_EffectElem);
                for (long i = el->index, k = 0; (i != 0) && (k < THINGS_COUNT); k++)
                {
                    const struct Thing *e = thing_get(i);
                    i = e->next_of_class;
                    if (e->parent_idx == o->index)
                        bats++;
                }
                shown = true;
                rt_check("becomes_swarm", (creature_batform_look(o) == BatLook_Hidden) && (oc->stateblock_flags != 0)
                    && !thing_is_shootable(o, PLAYER_GOOD, HitTF_EnemyCreatures | HitTF_ArmourAffctdCreatrs | HitTF_PreventDmgCreatrs) && (bats == BATFORM_BATS),
                    "14 turns in: look %d (2 = hidden), blocked %d, %d bats round it (of %d), %.2f slabs flown", creature_batform_look(o),
                    (int)oc->stateblock_flags, bats, BATFORM_BATS, (double)get_2d_distance(&from, &o->mappos) / COORD_PER_SLB);
            }
            return;
        }
        landed_at = t;
        const double flown = (double)get_2d_distance(&from, &o->mappos) / COORD_PER_SLB;
        if (!shown)
            rt_check("becomes_swarm", false, "the form was over after %ld turns", landed_at - cast_at);
        rt_check("flies_six_slabs", (flown > BATFORM_REACH_SLABS - 0.5) && (flown <= BATFORM_REACH_SLABS + 0.01) && !in_wall,
            "flew %.2f slabs in %ld turns (reach %d), %s", flown, landed_at - cast_at, BATFORM_REACH_SLABS,
            in_wall ? "passed through something solid" : "never inside anything solid");
        struct Coord3d floor = o->mappos;
        floor.z.val = get_floor_height_at(&floor);
        rt_check("itself_again", (oc->stateblock_flags == 0) && !creature_under_spell_effect(o, CSAfF_BatForm)
            && !flag_is_set(o->movement_flags, TMvF_Flying) && (o->mappos.z.val == floor.z.val) && (creature_batform_look(o) == BatLook_Solid),
            "blocked %d, flying %d, height %ld over the floor, look %d", (int)oc->stateblock_flags,
            (int)flag_is_set(o->movement_flags, TMvF_Flying), (long)o->mappos.z.val - (long)floor.z.val, creature_batform_look(o));
        return;
    }
    if (t == landed_at + 5)
    {
        /* from the middle row, facing the wall north of the strip: no flight of 1.5 slabs, so no spell */
        struct Coord3d pos = o->mappos;
        pos.y.val = subtile_coord_center(slab_subtile_center(subtile_slab(from.y.stl.num)));
        move_thing_in_map(o, &pos);
        o->move_angle_xy = ANGLE_NORTH;
        struct Coord3d dest;
        const TbBool way = creature_batform_destination(o, &dest);
        apply_spell_effect_to_thing(o, spell, 8, h);
        rt_check("wall_stops_it", !way && !creature_in_bat_form(o) && !creature_under_spell_effect(o, CSAfF_BatForm),
            "facing a wall 1.5 slabs away: a way %d, in bat form %d", (int)way, (int)creature_in_bat_form(o));
        /* its sound comes in files by the swarm's length (22 turns, then 4 more each): the shortest flight takes
         * the first, the longest the last of six, and the count of turns is the swarm's real one */
        const int near_turns = creature_batform_flight_turns(BATFORM_MIN_FLIGHT);
        const int far_turns = creature_batform_flight_turns(COORD_PER_SLB * BATFORM_REACH_SLABS);
        rt_check("sound_fits_flight", (creature_batform_sound_variant(near_turns, 6) == 0)
            && (creature_batform_sound_variant(far_turns, 6) >= 4) && (creature_batform_sound_variant(far_turns, 0) == -1)
            && (abs(far_turns - (int)(landed_at - cast_at)) <= 3),
            "1.5 slabs: %d turns, file %d; 6 slabs: %d turns counted, %d flown in this test, file %d of 6", near_turns,
            creature_batform_sound_variant(near_turns, 6) + 1, far_turns, (int)(landed_at - cast_at),
            creature_batform_sound_variant(far_turns, 6) + 1);
        over = true;
        *spconf = kept;
        rt_done();
    }
}

/******************************************************************************/
/* batrebirth: a creature with a swarm of bats among its powers is reborn at its lair as bats (creature_batform.c;
 * the user, 2026-12-15: where it died "transforms into the bats and they spread out, make it procedural between 3
 * slabs to 5"; at the lair "the bats appear procedurally between 5 to 3 slabs and move in to merge and make the
 * Vampire Lord appear"). The spell is a mod's: the Sight spell gets the effect and is named every creature's swarm
 * spell for the test. An Orc of level 7 eight slabs east of the Heart; the test calls the return itself (who returns is stock: a
 * creature needs a lair for it, the user, 2026-12-15: "Do not make him return to the Heart in case of no Lair").
 * Promises: its bats scatter from where it died, each 3 to 5 slabs, and are gone after; at home it is hidden and
 * not hit while bats come in from 3 to 5 slabs; then it stands there, itself, one level lower, full health; a
 * creature without the power is reborn in the gas clouds as ever. */
#define RT_BRB_AT 300
#define RT_BRB_GIVE_UP 200

/** Bats (effect elements of the model) with this parent: how many, and the nearest and farthest from the spot. */
static int rt_bats_round(ThingIndex parent, ThingModel model, const struct Coord3d *spot, double *nearest, double *farthest)
{
    int bats = 0;
    *nearest = 1e9;
    *farthest = 0;
    const struct StructureList *el = get_list_for_thing_class(TCls_EffectElem);
    for (long i = el->index, k = 0; (i != 0) && (k < THINGS_COUNT); k++)
    {
        const struct Thing *e = thing_get(i);
        i = e->next_of_class;
        if ((e->parent_idx != parent) || (e->model != model))
            continue;
        const double d = (double)get_2d_distance(spot, &e->mappos) / COORD_PER_SLB;
        bats++;
        if (d < *nearest) *nearest = d;
        if (d > *farthest) *farthest = d;
    }
    return bats;
}

static void rt_batrebirth_server(void)
{
    static ThingIndex orc = 0;
    static struct Coord3d died, home;
    static long back_at = -1;
    static int level0 = 0, out_bats = 0, in_bats = 0, hidden_turns = 0, hit_turns = 0;
    static double out_near = 0, out_far = 0, in_near = 0, in_far = 0, out_first = 0;
    static TbBool over = false;
    static struct SpellConfig kept;
    const PlayerNumber h = rt_human();
    if ((h < 0) || over)
        return;
    const long t = (long)game.play_gameturn - RT_BRB_AT;
    if (t < 0)
        return;
    const SpellKind spell = (SpellKind)get_id(spell_desc, "SPELL_SIGHT");
    struct SpellConfig *spconf = get_spell_config(spell);
    MapSlabCoord hx = 0, hy = 0;
    if (t == 0)
    {
        if (!rt_heart_slab(h, &hx, &hy))
            return;
        for (int dx = 2; dx <= 10; dx++)
            for (int dy = -1; dy <= 1; dy++)
                rt_slab(h, hx + dx, hy + dy, SlbT_CLAIMED);
        struct Coord3d pos;
        pos.x.val = subtile_coord_center(slab_subtile_center(hx + 8));
        pos.y.val = subtile_coord_center(slab_subtile_center(hy));
        pos.z.val = 0;
        struct Thing *o = create_creature(&pos, (ThingModel)get_id(creature_desc, "ORC"), h);
        if (thing_is_invalid(o))
        {
            rt_check("scatters_3_to_5", false, "no Orc could be made");
            over = true;
            rt_done();
            return;
        }
        init_creature_level(o, 7);
        orc = o->index;
        kept = *spconf;
        spconf->spell_flags = CSAfF_BatForm;
        spconf->duration = 60;
        spconf->aura_effect = effect_or_effect_element_id("EFFECTELEMENT_CLEANSE_DURATION");
        spconf->aura_duration = 0;
        spconf->aura_frequency = 0;
        spconf->linked_power = 0;
        return;
    }
    struct Thing *o = thing_get(orc);
    struct CreatureControl *oc = creature_control_get_from_thing(o);
    const ThingModel eel = (ThingModel)(-spconf->aura_effect);
    if (!thing_exists(o) || creature_control_invalid(oc) || (t > RT_BRB_GIVE_UP))
    {
        rt_check("scatters_3_to_5", false, "turn %ld: the Orc is gone or it never came back (back at %ld)", t, back_at);
        rt_check("gathers_3_to_5", false, "not reached");
        rt_check("appears_one_lower", false, "not reached");
        rt_check("others_keep_gas", false, "not reached");
        over = true;
        *spconf = kept;
        creature_batform_test_spell(0);
        rt_done();
        return;
    }
    if (t == 1)
    {
        /* without the power: the gas clouds as ever, no swarm */
        const int level = oc->exp_level;
        o->health = 1;
        creature_rebirth_at_lair(o);
        rt_check("others_keep_gas", (creature_batform_flocks() == 0) && !creature_in_bat_form(o) && (oc->exp_level == level - 1),
            "an Orc without the power: %d scattering swarms, in bat form %d, level %d -> %d", creature_batform_flocks(),
            (int)creature_in_bat_form(o), level + 1, oc->exp_level + 1);
        return;
    }
    if (t == 3)
    {
        struct Coord3d pos;
        if (!rt_heart_slab(h, &hx, &hy))
            return;
        pos.x.val = subtile_coord_center(slab_subtile_center(hx + 8));
        pos.y.val = subtile_coord_center(slab_subtile_center(hy));
        pos.z.val = 0;
        pos.z.val = get_floor_height_at(&pos);
        move_thing_in_map(o, &pos);
        return;
    }
    if (t == 5)
    {
        creature_batform_test_spell(spell);
        died = o->mappos;
        level0 = oc->exp_level;
        o->health = 1;
        creature_rebirth_at_lair(o);
        home = o->mappos;
        return;
    }
    if (t < 5)
        return;
    const long since = t - 5;
    double n = 0, f = 0;
    /* where it died: bats with no parent */
    const int ob = rt_bats_round(0, eel, &died, &n, &f);
    if (since == 2)
        out_first = f;
    if (since == BATFORM_SCATTER_TURNS - 6)
    {
        out_bats = ob;
        out_near = n;
        out_far = f;
    }
    /* at home: its own bats */
    if (back_at < 0)
    {
        const int ib = rt_bats_round(o->index, eel, &home, &n, &f);
        if (since == 1)
        {
            in_bats = ib;
            in_near = n;
            in_far = f;
        }
        if (creature_in_bat_form(o))
        {
            hidden_turns += (creature_batform_look(o) == BatLook_Hidden) ? 1 : 0;
            hit_turns += thing_is_shootable(o, PLAYER_GOOD, HitTF_EnemyCreatures | HitTF_ArmourAffctdCreatrs | HitTF_PreventDmgCreatrs) ? 1 : 0;
            return;
        }
        back_at = since;
    }
    if (since < BATFORM_SCATTER_TURNS + 6)
        return;
    const int left = rt_bats_round(0, eel, &died, &n, &f);
    /* a bat's own way is 3 to 5 slabs; the cloud's loop adds up to about half a slab either way */
    rt_check("scatters_3_to_5", (out_bats == BATFORM_BATS) && (out_first < 1.5) && (out_near > 2.3) && (out_far < 5.6)
        && (out_far - out_near > 0.5) && (left == 0) && (creature_batform_flocks() == 0),
        "where it died: %d bats (of %d), within %.2f slabs 2 turns in, %.2f to %.2f slabs out near the end; %d bats and %d swarms left after",
        out_bats, BATFORM_BATS, out_first, out_near, out_far, left, creature_batform_flocks());
    rt_check("gathers_3_to_5", (in_bats == BATFORM_BATS) && (in_near > 2.3) && (in_far < 5.6) && (hit_turns == 0)
        && (hidden_turns >= BATFORM_ARRIVE_TURNS) && (get_2d_distance(&home, &died) > COORD_PER_SLB * 4),
        "at home (%.1f slabs from where it died): %d bats %.2f to %.2f slabs out at the start; hidden %d turns, could be hit on %d",
        (double)get_2d_distance(&home, &died) / COORD_PER_SLB, in_bats, in_near, in_far, hidden_turns, hit_turns);
    rt_check("appears_one_lower", (back_at >= BATFORM_ARRIVE_TURNS) && (back_at <= BATFORM_ARRIVE_TURNS + 12)
        && (oc->stateblock_flags == 0) && (creature_batform_look(o) == BatLook_Solid) && (oc->exp_level == level0 - 1)
        && (o->health == oc->max_health) && !flag_is_set(o->movement_flags, TMvF_Flying),
        "itself again after %ld turns: blocked %d, look %d, level %d -> %d, health %d of %d", back_at,
        (int)oc->stateblock_flags, creature_batform_look(o), level0 + 1, oc->exp_level + 1, (int)o->health, (int)oc->max_health);
    over = true;
    *spconf = kept;
    creature_batform_test_spell(0);
    rt_done();
}

/******************************************************************************/
/* batretreat: the Swarm of Bats in a fight (creature_batform.c; the user, 2026-12-14: "The bat spell should only be
 * used every 2 lost health petals to retreat from the enemy, then barrage them with the Drain spell until the enemy
 * gets close again, then start melee'ing"). The spell and its power are a mod's, so the scene lends them to the Orc:
 * the Sight spell gets the effect, the Sight power the swarm's check. An Orc of level 8 in the middle of a strip of
 * claimed ground, a hero Knight beside it; both are kept alive, the Orc's health is put where the test wants it.
 * Promises: one lost petal is no reason to leave; at two it becomes a swarm, and the swarm lands further from the
 * enemy than it was; landed, it stands its ground while the enemy is more than BATFORM_HOLD_CLOSE away; with the
 * enemy close again it fights by hand; and it does not leave again without two more petals lost. */
#define RT_BRT_AT 300
#define RT_BRT_GIVE_UP 900

static void rt_batretreat_server(void)
{
    static ThingIndex orc = 0, knight = 0;
    static long fight_at = -1, hurt_at = -1, cast_at = -1, landed_at = -1, free_at = -1, melee_at = -1;
    static long casts = 0, held_turns = 0;
    static int lent_slot = -1;
    static double cast_dist = 0, held_moved = 0, free_dist = 0;
    static struct Coord3d landed;
    static TbBool over = false, set_up = false, was_swarm = false;
    static struct SpellConfig kept;
    static struct InstanceInfo kept_inst;
    const PlayerNumber h = rt_human();
    if ((h < 0) || over)
        return;
    const long t = (long)game.play_gameturn - RT_BRT_AT;
    if (t < 0)
        return;
    const SpellKind spell = (SpellKind)get_id(spell_desc, "SPELL_SIGHT");
    struct SpellConfig *spconf = get_spell_config(spell);
    struct InstanceInfo *inst_inf = creature_instance_info_get(CrInst_SIGHT);
    const ThingModel model = (ThingModel)get_id(creature_desc, "ORC");
    struct CreatureModelConfig *crconf = creature_stats_get(model);
    MapSlabCoord hx = 0, hy = 0;
    if (t == 0)
    {
        if (!rt_heart_slab(h, &hx, &hy))
            return;
        for (int dx = 2; dx <= 14; dx++)
            for (int dy = -1; dy <= 1; dy++)
                rt_slab(h, hx + dx, hy + dy, SlbT_CLAIMED);
        kept = *spconf;
        kept_inst = *inst_inf;
        spconf->spell_flags = CSAfF_BatForm;
        spconf->duration = 70;
        spconf->aura_effect = effect_or_effect_element_id("EFFECTELEMENT_CLEANSE_DURATION");
        spconf->aura_duration = 0;
        spconf->aura_frequency = 0;
        spconf->linked_power = 0;
        inst_inf->reset_time = 100;
        inst_inf->validate_source_func = 0;
        inst_inf->validate_target_func = 0;
        for (int i = 1; creature_instances_validate_func_list[i] != NULL; i++)
        {
            if (creature_instances_validate_func_list[i] == validate_source_generic)
                inst_inf->validate_source_func = (uint8_t)i;
            if (creature_instances_validate_func_list[i] == validate_target_benefits_from_bat_form)
                inst_inf->validate_target_func = (uint8_t)i;
        }
        inst_inf->validate_source_func_params[0] = inst_inf->validate_source_func_params[1] = 0;
        inst_inf->validate_target_func_params[0] = inst_inf->validate_target_func_params[1] = 0;
        for (int i = 0; (i < LEARNED_INSTANCES_COUNT) && (lent_slot < 0); i++)
            if (crconf->learned_instance_id[i] <= CrInst_NULL)
                lent_slot = i;
        if (lent_slot >= 0)
        {
            crconf->learned_instance_id[lent_slot] = CrInst_SIGHT;
            crconf->learned_instance_level[lent_slot] = 1;
        }
        set_up = true;
        struct Coord3d pos;
        pos.x.val = subtile_coord_center(slab_subtile_center(hx + 8));
        pos.y.val = subtile_coord_center(slab_subtile_center(hy));
        pos.z.val = 0;
        struct Thing *o = create_creature(&pos, model, h);
        if (!thing_is_invalid(o))
        {
            init_creature_level(o, 7);
            creature_increase_available_instances(o);
            orc = o->index;
            pos.x.val += 4 * COORD_PER_STL;
            struct Thing *k = create_creature(&pos, (ThingModel)get_id(creature_desc, "KNIGHT"), PLAYER_GOOD);
            if (!thing_is_invalid(k))
            {
                init_creature_level(k, 7);
                knight = k->index;
            }
        }
        return;
    }
    struct Thing *o = thing_get(orc);
    struct Thing *k = thing_get(knight);
    struct CreatureControl *oc = creature_control_get_from_thing(o);
    struct CreatureControl *kc = creature_control_get_from_thing(k);
    TbBool done = false;
    if ((lent_slot < 0) || !thing_exists(o) || !thing_exists(k) || creature_control_invalid(oc) || creature_control_invalid(kc)
     || (inst_inf->validate_target_func == 0) || (t > RT_BRT_GIVE_UP))
    {
        static const char *const names[5] = {"one_petal_stays", "two_petals_swarm", "lands_away", "holds_ground", "melee_when_close"};
        const TbBool reached[5] = {cast_at >= 0, cast_at >= 0, landed_at >= 0, free_at >= 0, melee_at >= 0};
        for (int i = 0; i < 5; i++)
            if (!reached[i])
                rt_check(names[i], false, "turn %ld: not reached (the fight from %ld, hurt at %ld, cast at %ld, landed at %ld, free at %ld)",
                    t, fight_at, hurt_at, cast_at, landed_at, free_at);
        rt_check("no_second_swarm", false, "not reached");
        done = true;
    }
    else
    {
        const long dist = get_2d_distance(&o->mappos, &k->mappos);
        const TbBool swarm = creature_in_bat_form(o);
        if (swarm && !was_swarm)
            casts++;
        was_swarm = swarm;
        k->health = kc->max_health;
        /* the Orc's health: whole, then one petal lost (6 of 7 left), then two (5 left) */
        if ((oc->combat_flags != 0) && (fight_at < 0))
            fight_at = t;
        const long whole = oc->max_health;
        if (fight_at < 0)
            o->health = whole;
        else if (t < fight_at + 80)
            o->health = whole * 80 / 100;
        else
            o->health = whole * 70 / 100;
        if ((fight_at >= 0) && (t == fight_at + 80))
        {
            hurt_at = t;
            rt_check("one_petal_stays", (casts == 0) && (dist < 2 * COORD_PER_SLB),
                "80 turns of the fight at 80%% of its health: %ld swarms, the Knight %.2f slabs away", casts, (double)dist / COORD_PER_SLB);
        }
        if ((hurt_at >= 0) && (cast_at < 0) && swarm)
        {
            cast_at = t;
            cast_dist = (double)dist / COORD_PER_SLB;
            rt_check("two_petals_swarm", cast_at - hurt_at <= 40, "at 70%% of its health from turn %ld: a swarm at %ld", hurt_at, cast_at);
        }
        if ((cast_at >= 0) && (landed_at < 0) && !swarm)
        {
            int mark = 0;
            landed_at = t;
            landed = o->mappos;
            const int state = creature_batform_retreat_state(o, &mark);
            rt_check("lands_away", ((double)dist / COORD_PER_SLB >= cast_dist + 2.0) && (state == 2),
                "the Knight was %.2f slabs away, is %.2f away at the landing (%ld turns); state %d (2 = holding), petals counted from %d",
                cast_dist, (double)dist / COORD_PER_SLB, landed_at - cast_at, state, mark);
        }
        if ((landed_at >= 0) && (free_at < 0))
        {
            const double moved = (double)get_2d_distance(&o->mappos, &landed) / COORD_PER_SLB;
            if (creature_batform_retreat_state(o, NULL) == 2)
            {
                held_turns++;
                if (moved > held_moved)
                    held_moved = moved;
            } else
            {
                free_at = t;
                free_dist = (double)dist / COORD_PER_SLB;
                /* (an Orc throws nothing: bare-handed, the holding is over after BATFORM_HOLD_BARE_TURNS at the latest) */
                rt_check("holds_ground", (held_turns >= 20) && (held_moved < 0.5),
                    "held %ld turns, moved %.2f slabs in them; over with the Knight %.2f slabs away", held_turns, held_moved, free_dist);
            }
        }
        if ((free_at >= 0) && (melee_at < 0) && (oc->combat_flags != 0) && (dist < 3 * COORD_PER_SLB / 2)
         && (oc->instance_id != CrInst_NULL) && (oc->instance_id != CrInst_SIGHT))
        {
            melee_at = t;
            rt_check("melee_when_close", true, "%ld turns after the holding: power %d at the Knight %.2f slabs away",
                melee_at - free_at, (int)oc->instance_id, (double)dist / COORD_PER_SLB);
        }
        if ((melee_at >= 0) && (t == melee_at + 150))
        {
            rt_check("no_second_swarm", casts == 1, "150 turns more of the fight at the same health: %ld swarms in all", casts);
            done = true;
        }
    }
    if (done)
    {
        over = true;
        if (set_up)
        {
            *spconf = kept;
            *inst_inf = kept_inst;
            if (lent_slot >= 0)
            {
                crconf->learned_instance_id[lent_slot] = CrInst_NULL;
                crconf->learned_instance_level[lent_slot] = 0;
            }
        }
        rt_done();
    }
}

/******************************************************************************/
/* Keepsakes, torture, Resurrection (2026-12-15) */

/** A 3x3 room of the kind beside the heart room, on its east (side 1) or west (side -1); the room on its middle slab. */
static struct Room *rt_room_beside_heart(PlayerNumber h, const char *kind_name, int side)
{
    MapSlabCoord hx, hy;
    if (!rt_heart_slab(h, &hx, &hy))
        return INVALID_ROOM;
    const int hroom = get_slabmap_block(hx, hy)->room_index;
    int e = 1;
    while ((e < 6) && (get_slabmap_block(hx + side * e, hy)->room_index == hroom))
        e++;
    const long kind_id = get_id(room_desc, kind_name);
    if (kind_id <= 0)
    {
        SYNCLOG("Rule test: no room kind %s", kind_name);
        return INVALID_ROOM;
    }
    const RoomKind kind = (RoomKind)kind_id;
    int placed = 0;
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = 0; dx < 3; dx++)
        {
            const MapSlabCoord x = hx + side * (e + dx), y = hy + dy;
            const struct SlabMap *slb = get_slabmap_block(x, y);
            if (slabmap_block_invalid(slb) || (slb->room_index > 0))
                continue;
            if (!room_is_invalid(place_room(h, kind, slab_subtile_center(x), slab_subtile_center(y))))
                placed++;
        }
    struct Room *room = subtile_room_get(slab_subtile_center(hx + side * (e + 1)), slab_subtile_center(hy));
    SYNCLOG("Rule test: a %s of %d slabs for player %d beside its heart room (side %d)", kind_name, placed, (int)h, side);
    return room;
}

static void rt_ks_packet(PlayerNumber h, uint64_t mask, int what)
{
    world_keepsake_packet(h, (uint32_t)(mask & 0xFFFFFFFFu), ((uint32_t)what << 24) | (uint32_t)((mask >> 32) & 0xFFu));
}

/** A Grade II gem made to order in the keeper's Inventory: its slot there (-1: no room). */
static int rt_att_gem(PlayerNumber h, int stat, int val, int passive, int pval, int spell)
{
    static uint64_t made;
    if (!world_keepsake_add(h, 2, 0xA77E0000ULL + (uint64_t)game.play_gameturn * 131u + (made++)))
        return -1;
    int slot = -1;
    uint32_t newest = 0;
    for (int i = 0; i < WKS_SLOTS; i++)
        if (game.world_keepsakes[h][i].id > newest)
        {
            newest = game.world_keepsakes[h][i].id;
            slot = i;
        }
    if (slot < 0)
        return -1;
    struct WorldKeepsakeGem *g = &game.world_keepsakes[h][slot];
    g->stat[0] = (uint8_t)stat;
    g->val[0] = (uint8_t)val;
    g->stat[1] = 0;
    g->val[1] = 0;
    g->pct = 0;
    g->passive = (uint8_t)passive;
    g->pval = (uint8_t)pval;
    g->spell = (uint8_t)spell;
    return slot;
}

/** The Attunement page's packet: the keeper slots its Inventory's gem in the creature's slot (as
 *  world_keepsake_send_slot sends it). */
static void rt_att_slot_packet(PlayerNumber h, int inv_slot, const struct Thing *c, int cslot)
{
    const uint32_t id = game.world_keepsakes[h][inv_slot].id;
    const uint32_t par1 = (uint32_t)c->index | ((uint32_t)cslot << 16) | ((uint32_t)(c->creation_turn & 0xFF) << 24);
    const uint32_t par2 = (uint32_t)inv_slot | ((id & 0xFFFFu) << 8) | ((uint32_t)WksPk_Slot << 24);
    world_keepsake_packet(h, par1, par2);
}

static struct {
    int before;
    ThingIndex gem;
    int32_t gem_born;
    GameTurn dropped_at, carried_at;
    TbBool carried;
} rks;

static void rt_keepsakes_server(void)
{
    const PlayerNumber h = rt_human();
    if (h < 0)
        return;
    const GameTurn t = game.play_gameturn;
    if (t == 100)
    {
        /* the user's Grade I rules (2026-12-15), over 4,000 rolls: one stat, 5-20 flat or 1-5%; 30% a second;
           10% one of the seven passives, each in its range */
        int two = 0, passive = 0, bad = 0, kinds = 0;
        int seen[WksP_Count];
        memset(seen, 0, sizeof(seen));
        for (int i = 0; i < 4000; i++)
        {
            struct WorldKeepsakeGem g;
            world_keepsake_roll(&g, 1, 0x9E3779B97F4A7C15ULL * (uint64_t)(i + 1) + 12345u);
            const int n = (g.stat[1] != 0) ? 2 : 1;
            two += (n == 2);
            if (g.grade != 1)
                bad++;
            for (int k = 0; k < n; k++)
            {
                if ((g.stat[k] <= WksS_None) || (g.stat[k] >= WksS_Count))
                    bad++;
                else if ((g.pct & (1u << k)) != 0)
                    bad += ((g.val[k] < 1) || (g.val[k] > 5));
                else
                    bad += ((g.val[k] < 5) || (g.val[k] > 20));
            }
            if ((n == 2) && (g.stat[0] == g.stat[1]))
                bad++;
            if (g.passive == WksP_None)
                continue;
            passive++;
            if (g.passive >= WksP_Count)
            {
                bad++;
                continue;
            }
            seen[g.passive]++;
            int lo = 0, hi = 0;
            switch (g.passive)
            {
            case WksP_Lifesteal:    lo = 5;  hi = 10; break;
            case WksP_AttackSpeed:  lo = 1;  hi = 6;  break;
            case WksP_FireRes:
            case WksP_ElectricRes:
            case WksP_GasRes:       lo = 10; hi = 20; break;
            case WksP_ArmourPierce: lo = 5;  hi = 10; break;
            default:                lo = 2;  hi = 2;  break; /* Knockback: 2 slabs */
            }
            bad += ((g.pval < lo) || (g.pval > hi));
        }
        for (int p = 1; p < WksP_Count; p++)
            kinds += (seen[p] > 0);
        rt_check("roll_ranges", bad == 0, "4,000 Grade I gems rolled: %d values out of the user's ranges", bad);
        rt_check("two_stats_30", (two >= 1080) && (two <= 1320), "%d of 4,000 have a second stat (30%%: 1,200 wanted)", two);
        rt_check("passive_10", (passive >= 330) && (passive <= 470) && (kinds == WKSP_GRADE1_COUNT), "%d of 4,000 have a passive "
            "(10%%: 400 wanted); %d of the 7 passives seen", passive, kinds);
        /* the Inventory: gems come in New; Seen clears it; Destroy takes the marked; all of it survives a save */
        rks.before = world_keepsake_count(h);
        for (int i = 0; i < 3; i++)
            world_keepsake_add(h, 1, 0xC0FFEEu + (uint64_t)i);
        int fresh = 0;
        uint64_t all = 0;
        for (int i = 0; i < WKS_SLOTS; i++)
            if (game.world_keepsakes[h][i].id != 0)
            {
                all |= (uint64_t)1 << i;
                fresh += ((game.world_keepsakes[h][i].flags & WKSF_New) != 0);
            }
        rt_check("inventory_adds", (world_keepsake_count(h) == rks.before + 3) && (fresh >= 3), "3 gems given: %d in the "
            "Inventory (%d before), %d marked New", world_keepsake_count(h), rks.before, fresh);
        rt_ks_packet(h, all, WksPk_Seen);
        fresh = 0;
        for (int i = 0; i < WKS_SLOTS; i++)
            fresh += ((game.world_keepsakes[h][i].id != 0) && ((game.world_keepsakes[h][i].flags & WKSF_New) != 0));
        rt_check("seen_clears_new", fresh == 0, "after the Inventory is seen %d gems are still New", fresh);
        struct WorldKeepsakeGem kept[PLAYERS_MAX][WKS_SLOTS];
        memcpy(kept, game.world_keepsakes, sizeof(kept));
        const size_t sz = world_keepsake_save_size();
        uint8_t *buf = (uint8_t *)malloc(sz);
        TbBool loaded = false;
        if (buf != NULL)
        {
            world_keepsake_save(buf);
            memset(game.world_keepsakes, 0, sizeof(game.world_keepsakes));
            loaded = world_keepsake_load(buf, sz);
            free(buf);
        }
        rt_check("saved", loaded && (memcmp(kept, game.world_keepsakes, sizeof(kept)) == 0), "the Inventories through a save of "
            "%lu bytes and a load: loaded %d, the same %d", (unsigned long)sz, (int)loaded,
            (int)(memcmp(kept, game.world_keepsakes, sizeof(kept)) == 0));
        int last = -1;
        for (int i = 0; i < WKS_SLOTS; i++)
            if (game.world_keepsakes[h][i].id != 0)
                last = i;
        const int n_before = world_keepsake_count(h);
        if (last >= 0)
            rt_ks_packet(h, (uint64_t)1 << last, WksPk_Destroy);
        rt_check("destroy", (last >= 0) && (world_keepsake_count(h) == n_before - 1) && (game.world_keepsakes[h][last].id == 0),
            "Destroy on slot %d: %d gems from %d", last, world_keepsake_count(h), n_before);
        /* a gem on the keeper's ground: an Imp carries it to a Treasury, into the Inventory */
        rt_room_beside_heart(h, "TREASURE", 1);
        rt_make_one(h, "IMP", 1, -2, -3);
        rt_make_one(h, "IMP", 1, 2, -3);
        const struct Thing *heart = find_players_dungeon_heart(h);
        if (thing_exists(heart))
        {
            struct Coord3d pos = heart->mappos;
            pos.y.val += 4 * COORD_PER_STL;
            struct Thing *gem = world_keepsake_drop(1, &pos, "the rule test's");
            if (!thing_is_invalid(gem))
            {
                rks.gem = gem->index;
                rks.gem_born = gem->creation_turn;
            }
        }
        rks.before = world_keepsake_count(h);
        rks.dropped_at = t;
        if (rks.gem == 0)
        {
            rt_check("imp_carries", false, "no gem object to drop (objects.cfg's KEEPSAKE_DIAMOND objects?)");
            rt_done();
        }
        return;
    }
    if ((rks.dropped_at == 0) || rt_finished)
        return;
    if (!rks.carried && ((t - rks.dropped_at) % 300 == 150))
    {
        /* (what an Imp sees of the gem, in the world's log while it waits) */
        const struct Thing *gem = thing_get(rks.gem);
        const struct Dungeon *dg = get_players_num_dungeon(h);
        if (thing_exists(gem) && !dungeon_invalid(dg))
        {
            const struct Room *on = get_room_thing_is_on((struct Thing *)gem);
            const SubtlCodedCoords at = get_subtile_number(gem->mappos.x.stl.num, gem->mappos.y.stl.num);
            int tasks = 0, here = 0;
            for (unsigned long k = 0; k < dg->digger_stack_length; k++)
            {
                tasks += (dg->digger_stack[k].task_type == DigTsk_PicksUpSpellBook);
                here += (dg->digger_stack[k].stl_num == at);
            }
            SYNCLOG("Rule test: the gem (grade %d, owner %d) on ground of player %d, room %s; revealed %d, pickable %d, Treasury %d, "
                "wanted %d; %lu tasks, %d book/gem tasks, %d at the gem; %d Imps", world_keepsake_gem_grade(gem), (int)gem->owner,
                (int)slabmap_owner(get_slabmap_for_subtile(gem->mappos.x.stl.num, gem->mappos.y.stl.num)),
                room_is_invalid(on) ? "none" : room_code_name(on->kind), (int)thing_revealed(gem, h),
                (int)thing_can_be_picked_to_place_in_player_room_of_role(gem, h, RoRoF_GoldStorage, TngFRPickF_Default),
                (int)player_has_room_of_role(h, RoRoF_GoldStorage), (int)world_keepsake_wanted(h),
                (unsigned long)dg->digger_stack_length, tasks, here, (int)dg->num_active_diggers);
        }
    }
    if (!rks.carried)
    {
        const struct Thing *gem = thing_get(rks.gem);
        const TbBool gone = !thing_exists(gem) || (gem->creation_turn != rks.gem_born);
        if (gone && (world_keepsake_count(h) == rks.before + 1))
        {
            rks.carried = true;
            rks.carried_at = t;
            rt_check("imp_carries", true, "an Imp took the gem to the Treasury %lu turns after it fell: %d gems",
                (unsigned long)(t - rks.dropped_at), world_keepsake_count(h));
        } else if (t > rks.dropped_at + 3000)
        {
            rt_check("imp_carries", false, "after %lu turns the gem is %s and the Inventory has %d gems (%d before)",
                (unsigned long)(t - rks.dropped_at), gone ? "gone" : "still lying", world_keepsake_count(h), rks.before);
            rt_done();
        }
        return;
    }
    if (t == rks.carried_at + 20)
    {
        /* the user: an enemy that takes all of a keeper's Treasuries takes every gem, but those on creatures (one is
           slotted in a Troll by the Attunement page's packet) */
        int worn = -1;
        for (int i = 0; (i < WKS_SLOTS) && (worn < 0); i++)
            if (game.world_keepsakes[h][i].id != 0)
                worn = i;
        struct Thing *wearer = rt_make_one(h, "TROLL", 6, 3, 3);
        uint32_t worn_id = 0;
        if ((worn >= 0) && !thing_is_invalid(wearer))
        {
            worn_id = game.world_keepsakes[h][worn].id;
            rt_att_slot_packet(h, worn, wearer, 0);
        }
        const int n_before = world_keepsake_count(h);
        struct Dungeon *dungeon = get_players_num_dungeon(h);
        const RoomKind tk = (RoomKind)get_id(room_desc, "TREASURE");
        int taken = 0;
        for (int guard = 0; (guard < 64) && !dungeon_invalid(dungeon) && (dungeon->room_list_start[tk] > 0); guard++)
        {
            struct Room *room = room_get(dungeon->room_list_start[tk]);
            if (room_is_invalid(room))
                break;
            take_over_room(room, PLAYER_GOOD);
            taken++;
        }
        const struct WorldKeepsakeSet *ws = thing_is_invalid(wearer) ? NULL : world_keepsake_set_of(wearer);
        const TbBool kept = (worn_id != 0) && (ws != NULL) && (ws->gem[0].id == worn_id);
        rt_check("treasuries_lost", kept && (n_before > 0) && (world_keepsake_count(h) == 0), "%d Treasuries taken by the heroes: "
            "%d gems left in the Inventory of %d; the gem slotted in a Troll (id %u) %s", taken, world_keepsake_count(h), n_before,
            (unsigned)worn_id, kept ? "is still on it" : "is gone");
        rt_done();
    }
}

/* Grade II gems and Attunement (2026-12-15): the rolls, the second circle's drops, slots by level, slotting by the
   Attunement page's packet, what worn gems do, daily spells, enemy keepers' slotting, death and Resurrection */
static struct {
    ThingIndex troll, orc, hero;
    long fire;
    long shot;
    TbBool knew;
    int left_after;
    uint32_t gem_a, gem_b;
} rat;

static struct Thing *rt_make_hero(PlayerNumber h, const char *kind, int level);

static struct Thing *rt_att_get(ThingIndex i)
{
    struct Thing *t = thing_get(i);
    return ((i != 0) && thing_is_creature(t)) ? t : NULL;
}

static void rt_att_rolls(void)
{
    /* the user's Grade II rules over 4,000 rolls: one stat 25-40 flat or 6-13%; 30% a second; 10% one of twelve
       passives, each in its range; 3% a daily spell, Fireball or Speed */
    int two = 0, passive = 0, spells = 0, bad = 0, kinds = 0;
    int seen[WksP_Count], sp_seen[WksSp_Count];
    memset(seen, 0, sizeof(seen));
    memset(sp_seen, 0, sizeof(sp_seen));
    for (int i = 0; i < 4000; i++)
    {
        struct WorldKeepsakeGem g;
        world_keepsake_roll(&g, 2, 0x51ED270B27ULL * (uint64_t)(i + 1) + 777u);
        const int n = (g.stat[1] != 0) ? 2 : 1;
        two += (n == 2);
        bad += (g.grade != 2);
        for (int k = 0; k < n; k++)
        {
            if ((g.stat[k] <= WksS_None) || (g.stat[k] >= WksS_Count))
                bad++;
            else if ((g.pct & (1u << k)) != 0)
                bad += ((g.val[k] < 6) || (g.val[k] > 13));
            else
                bad += ((g.val[k] < 25) || (g.val[k] > 40));
        }
        if ((n == 2) && (g.stat[0] == g.stat[1]))
            bad++;
        if (g.spell != 0)
        {
            spells++;
            if (g.spell >= WksSp_Count)
                bad++;
            else
                sp_seen[g.spell]++;
        }
        if (g.passive == WksP_None)
            continue;
        passive++;
        if (g.passive >= WksP_Count)
        {
            bad++;
            continue;
        }
        seen[g.passive]++;
        int lo = 0, hi = 0;
        switch (g.passive)
        {
        case WksP_Lifesteal:    lo = 15; hi = 30; break;
        case WksP_AttackSpeed:  lo = 7;  hi = 12; break;
        case WksP_FireRes:
        case WksP_ElectricRes:
        case WksP_GasRes:       lo = 25; hi = 40; break;
        case WksP_ArmourPierce: lo = 12; hi = 17; break;
        case WksP_Knockback:    lo = 2;  hi = 2;  break; /* 2 slabs */
        case WksP_Rupture:      lo = 30; hi = 30; break; /* slowed 30 seconds */
        case WksP_Displacement: lo = 20; hi = 20; break; /* 20% miss */
        case WksP_SpellPower:   lo = 5;  hi = 5;  break; /* 5% */
        case WksP_Destruction:  lo = 1;  hi = 1;  break; /* -1 Defence a stack */
        default:                lo = 50; hi = 50; break; /* Hate: 50% */
        }
        bad += ((g.pval < lo) || (g.pval > hi));
    }
    for (int p = 1; p < WksP_Count; p++)
        kinds += (seen[p] > 0);
    rt_check("g2_ranges", bad == 0, "4,000 Grade II gems rolled: %d values out of the user's ranges", bad);
    rt_check("g2_two_stats", (two >= 1080) && (two <= 1320), "%d of 4,000 have a second stat (30%%: 1,200 wanted)", two);
    rt_check("g2_passives", (passive >= 330) && (passive <= 470) && (kinds == WksP_Count - 1), "%d of 4,000 have a passive "
        "(10%%: 400 wanted); %d of the 12 passives seen", passive, kinds);
    rt_check("g2_spells", (spells >= 70) && (spells <= 170) && (sp_seen[WksSp_Fireball] > 0) && (sp_seen[WksSp_Speed] > 0),
        "%d of 4,000 have a daily spell (3%%: 120 wanted): %d Fireball, %d Speed", spells, sp_seen[WksSp_Fireball],
        sp_seen[WksSp_Speed]);
}

/** The share (per mille) of 4,000 drops from a source in a circle that give a gem of the grade as their first/second. */
static void rt_att_drop_rates(int source, int circle, int out[4])
{
    /* out: [0] has a Grade II, [1] has a Grade I, [2] two gems, [3] a Grade I with no Grade II */
    memset(out, 0, 4 * sizeof(int));
    for (int i = 0; i < 4000; i++)
    {
        int grades[2] = {0, 0};
        const int n = world_keepsake_drop_table(source, circle, 0xD80B5EEDULL * (uint64_t)(i + 1) + (uint64_t)source, grades);
        int g1 = 0, g2 = 0;
        for (int k = 0; k < n; k++)
        {
            g1 += (grades[k] == 1);
            g2 += (grades[k] == 2);
        }
        out[0] += (g2 > 0);
        out[1] += (g1 > 0);
        out[2] += (n == 2);
        out[3] += ((g1 > 0) && (g2 == 0));
    }
    for (int k = 0; k < 4; k++)
        out[k] = out[k] / 4; /* (per mille) */
}

static TbBool rt_att_near(int got, int want)
{
    return (got >= want - 30) && (got <= want + 30); /* (3%: four times a share's spread over 4,000) */
}

static void rt_att_drops(void)
{
    int r[4], h[4], c[4], k[4];
    /* the first circle: Grade I only - raids and caves 70%; hero hearts one and 50% a second; keepers 70%, then 50% */
    rt_att_drop_rates(WksSrc_Raid, 1, r);
    rt_att_drop_rates(WksSrc_HeroHeart, 1, h);
    rt_att_drop_rates(WksSrc_Cave, 1, c);
    rt_att_drop_rates(WksSrc_KeeperHeart, 1, k);
    rt_check("drops_circle1", (r[0] == 0) && (h[0] == 0) && (c[0] == 0) && (k[0] == 0) && rt_att_near(r[1], 700) &&
        (h[1] == 1000) && rt_att_near(h[2], 500) && rt_att_near(c[1], 700) && rt_att_near(k[1], 700) && rt_att_near(k[2], 350),
        "per mille - raids %d gem, hero hearts %d gem %d two, caves %d, keepers %d gem %d two; Grade II: %d %d %d %d", r[1], h[1],
        h[2], c[1], k[1], k[2], r[0], h[0], c[0], k[0]);
    /* the second circle: raids 70% Grade II and 40% Grade I; caves 70% and 50%; hero hearts a Grade II, 50% a second, and
       when that fails 50% a Grade I; keepers 70% Grade II, then 50% a second */
    rt_att_drop_rates(WksSrc_Raid, 2, r);
    rt_att_drop_rates(WksSrc_HeroHeart, 2, h);
    rt_att_drop_rates(WksSrc_Cave, 2, c);
    rt_att_drop_rates(WksSrc_KeeperHeart, 2, k);
    rt_check("drops_circle2", rt_att_near(r[0], 700) && rt_att_near(r[1], 400) && (h[0] == 1000) && rt_att_near(h[2], 750) &&
        rt_att_near(h[1], 250) && rt_att_near(c[0], 700) && rt_att_near(c[1], 500) && rt_att_near(k[0], 700) &&
        rt_att_near(k[2], 350) && (k[1] == 0), "per mille - raids Grade II %d Grade I %d; hero hearts Grade II %d, two %d, a "
        "Grade I %d; caves %d %d; keepers Grade II %d, two %d, Grade I %d", r[0], r[1], h[0], h[2], h[1], c[0], c[1], k[0], k[2], k[1]);
}

static void rt_attune_server(void)
{
    const PlayerNumber h = rt_human();
    if (h < 0)
        return;
    const GameTurn t = game.play_gameturn;
    if (t == 100)
    {
        rt_att_rolls();
        rt_att_drops();
        /* the user: "Level 1 to 5 creatures have 1 slot. Level 5 to 10 have 2 slots and so on ... till a max 4 slots." */
        char got[120] = "";
        TbBool ok = true;
        for (int lv = 1; lv <= 20; lv++)
        {
            const int want = min(4, 1 + lv / 5), n = world_keepsake_slots_for_level(lv);
            ok = ok && (n == want);
            char one[8];
            snprintf(one, sizeof(one), "%d", n);
            strncat(got, one, sizeof(got) - strlen(got) - 1);
        }
        rt_check("slots_by_level", ok, "slots at levels 1-20: %s", got);
        struct Thing *troll = rt_make_one(h, "TROLL", 6, 3, 3);
        struct Thing *orc = rt_make_one(h, "ORC", 10, -3, 3);
        struct Thing *hero = rt_make_hero(h, "KNIGHT", 5);
        rat.fire = get_id(instance_desc, "FIREBALL");
        if (thing_is_invalid(troll) || thing_is_invalid(orc) || thing_is_invalid(hero) || (rat.fire <= 0))
        {
            rt_check("slot_packet", false, "the test's creatures were not made (or no FIREBALL ability)");
            rt_done();
            return;
        }
        rat.troll = troll->index;
        rat.orc = orc->index;
        rat.hero = hero->index;
        rat.shot = creature_instance_info_get(rat.fire)->func_params[0];
        struct CreatureControl *tc = creature_control_get_from_thing(troll);
        rat.knew = tc->instance_available[rat.fire];
        /* the Attunement page's packet: a Health +30 gem with Destruction in the Troll's first slot */
        const long hp0 = (long)tc->max_health;
        const int a = rt_att_gem(h, WksS_Health, 30, WksP_Destruction, 1, 0);
        rat.gem_a = (a >= 0) ? game.world_keepsakes[h][a].id : 0;
        if (a >= 0)
            rt_att_slot_packet(h, a, troll, 0);
        const struct WorldKeepsakeSet *s = world_keepsake_set_of(troll);
        rt_check("slot_packet", (rat.gem_a != 0) && (s != NULL) && (s->gem[0].id == rat.gem_a) && (game.world_keepsakes[h][a].id == 0),
            "gem %u slotted by the packet: on the Troll %u, left the Inventory %d", (unsigned)rat.gem_a,
            (s != NULL) ? (unsigned)s->gem[0].id : 0u, (a >= 0) ? (int)(game.world_keepsakes[h][a].id == 0) : 0);
        rt_check("health_rises", (long)tc->max_health == hp0 + 30, "the Troll's max health %ld (it was %ld: +30 wanted)",
            (long)tc->max_health, hp0);
        /* a Strength gem with Fireball: refused in the full first slot and in the third (shut at level 6), taken in the
           second */
        const int b = rt_att_gem(h, WksS_Strength, 25, 0, 0, WksSp_Fireball);
        rat.gem_b = (b >= 0) ? game.world_keepsakes[h][b].id : 0;
        TbBool refused = (b >= 0);
        if (b >= 0)
        {
            rt_att_slot_packet(h, b, troll, 0);
            refused = refused && (game.world_keepsakes[h][b].id == rat.gem_b);
            rt_att_slot_packet(h, b, troll, 2);
            refused = refused && (game.world_keepsakes[h][b].id == rat.gem_b);
            rt_att_slot_packet(h, b, troll, 1);
        }
        s = world_keepsake_set_of(troll);
        rt_check("slot_refused", refused, "a gem for a full slot and for a slot not open at level 6: %s", refused ? "both refused" :
            "taken");
        rt_check("second_slot", (s != NULL) && (s->gem[1].id == rat.gem_b) && (b >= 0) && (game.world_keepsakes[h][b].id == 0),
            "the Fireball gem %u in the second slot: %u", (unsigned)rat.gem_b, (s != NULL) ? (unsigned)s->gem[1].id : 0u);
        /* the Orc (level 10: three slots) wears Displacement, Rupture and Spell Power */
        const int c = rt_att_gem(h, WksS_Armour, 25, WksP_Displacement, 20, 0);
        const int d = rt_att_gem(h, WksS_Luck, 25, WksP_Rupture, 30, 0);
        const int e = rt_att_gem(h, WksS_Dexterity, 25, WksP_SpellPower, 5, 0);
        const TbBool orc_ok = (c >= 0) && (d >= 0) && (e >= 0) && world_keepsake_slot(h, c, orc, 0, "the rule test") &&
            world_keepsake_slot(h, d, orc, 1, "the rule test") && world_keepsake_slot(h, e, orc, 2, "the rule test");
        /* the sets through a save */
        static struct WorldKeepsakeSet kept[WKS_SETS];
        memcpy(kept, game.world_keepsake_sets, sizeof(kept));
        const size_t sz = world_keepsake_save_size();
        uint8_t *buf = (uint8_t *)malloc(sz);
        TbBool loaded = false;
        if (buf != NULL)
        {
            world_keepsake_save(buf);
            memset(game.world_keepsake_sets, 0, sizeof(game.world_keepsake_sets));
            loaded = world_keepsake_load(buf, sz);
            free(buf);
        }
        rt_check("sets_saved", orc_ok && loaded && (memcmp(kept, game.world_keepsake_sets, sizeof(kept)) == 0), "the worn gems "
            "through a save of %lu bytes and a load: the Orc's three slotted %d, loaded %d, the same %d", (unsigned long)sz,
            (int)orc_ok, (int)loaded, (int)(memcmp(kept, game.world_keepsake_sets, sizeof(kept)) == 0));
        /* Destruction: -1 Defence a blow, ten stacks at most */
        for (int i = 0; i < 12; i++)
            world_keepsake_melee_hit(troll, hero, 10);
        const int stacks = world_keepsake_sunder_stacks(hero);
        const long def = world_keepsake_stat(hero, WksS_Defence, 60);
        rt_check("destruction_stacks", (stacks == 10) && (def == 50), "12 blows by the Troll: %d stacks on the Knight (10 wanted), "
            "its Defence 60 -> %ld", stacks, def);
        /* Displacement: 20% of an enemy's blows miss */
        int dodged = 0;
        for (int i = 0; i < 2000; i++)
            dodged += world_keepsake_dodges(orc, hero) ? 1 : 0;
        rt_check("displacement_20", (dodged >= 330) && (dodged <= 470), "%d of the Knight's 2,000 blows miss the Orc (20%%: 400)",
            dodged);
        /* Rupture: a luck strike slows the target */
        world_keepsake_luck_strike(orc, true);
        world_keepsake_melee_hit(orc, hero, 10);
        rt_check("rupture_slows", creature_under_spell_effect(hero, CSAfF_Slow), "the Orc's luck strike: the Knight %s",
            creature_under_spell_effect(hero, CSAfF_Slow) ? "is slowed" : "is not slowed");
        /* Spell Power: 5% more damage on spells */
        const long sp = world_keepsake_shot_damage(orc, rat.shot, 100);
        rt_check("spell_power", sp == 105, "a spell of 100 damage by the Orc: %ld (105 wanted)", sp);
        /* the hate list: the one that hurt it most is its top; a Hate blow puts the striker on top */
        world_intimidate_hurt(hero, troll, 10);
        world_intimidate_hurt(hero, orc, 40);
        long amount = 0;
        const struct Thing *top1 = world_intimidate_hated(hero, &amount);
        world_intimidate_hate(hero, troll);
        const struct Thing *top2 = world_intimidate_hated(hero, &amount);
        rt_check("hate_list", (top1 == orc) && (top2 == troll), "the Knight hurt by the Troll (10) and the Orc (40) hates the %s "
            "most; after a Hate blow by the Troll the %s", (top1 == orc) ? "Orc" : (top1 == troll) ? "Troll" : "none",
            (top2 == troll) ? "Troll" : (top2 == orc) ? "Orc" : "none");
        delete_thing_structure(hero, 0); /* (gone: no fight to spend the Troll's Fireballs before they are counted) */
        rat.hero = 0;
        return;
    }
    struct Thing *troll = rt_att_get(rat.troll);
    if ((troll == NULL) || rt_finished)
        return;
    struct CreatureControl *tc = creature_control_get_from_thing(troll);
    const struct WorldKeepsakeSet *s = world_keepsake_set_of(troll);
    if (t == 140)
    {
        /* the daily spell lent: 3 Fireballs of 50 damage today */
        const int left = world_keepsake_spell_left(s, WksSp_Fireball);
        const long dmg = world_keepsake_shot_damage(troll, rat.shot, 20);
        const TbBool lent = tc->instance_available[rat.fire];
        rt_check("spell_lent", !rat.knew && lent && (left == 3) && (dmg == 50), "the Troll (knew Fireball before: %d) can cast its "
            "gem's Fireball %d; %d left today (3 wanted), its damage %ld (50 wanted)", (int)rat.knew, (int)lent, left, dmg);
        for (int i = 0; i < 4; i++)
            world_keepsake_instance_used(troll, rat.fire);
        rat.left_after = world_keepsake_spell_left(s, WksSp_Fireball);
    }
    if (t == 180)
    {
        rt_check("spell_spent", (rat.left_after == 0) && !tc->instance_available[rat.fire], "four casts: %d left; the Troll can "
            "still cast it %d", rat.left_after, (int)tc->instance_available[rat.fire]);
        world_keepsake_test_day(world_day_number() + 1);
    }
    if (t == 220)
    {
        rt_check("spell_next_day", tc->instance_available[rat.fire] && (world_keepsake_spell_left(s, WksSp_Fireball) == 3), "the next "
            "day: the Troll can cast it %d, %d left", (int)tc->instance_available[rat.fire], world_keepsake_spell_left(s, WksSp_Fireball));
        world_keepsake_test_day(-1);
        /* enemy keepers slot their best gem in their best creature with room (here the keeper's own, by the same code) */
        struct Thing *mistress = rt_make_one(h, "DARK_MISTRESS", 20, 0, 4);
        world_keepsake_add(h, 1, 0x1234ULL);
        const int best = rt_att_gem(h, WksS_Strength, 30, 0, 0, 0);
        const uint32_t best_id = (best >= 0) ? game.world_keepsakes[h][best].id : 0;
        const TbBool did = !thing_is_invalid(mistress) && world_keepsake_ai_slot(h);
        const struct WorldKeepsakeSet *ms = thing_is_invalid(mistress) ? NULL : world_keepsake_set_of(mistress);
        rt_check("ai_slots_best", did && (ms != NULL) && (ms->gem[0].id == best_id), "the slotting enemy keepers do: done %d; the "
            "level-20 Mistress wears %u (the Grade II gem %u wanted)", (int)did, (ms != NULL) ? (unsigned)ms->gem[0].id : 0u,
            (unsigned)best_id);
        /* a creature's gems go with it when it dies for good */
        struct Thing *orc = rt_att_get(rat.orc);
        const int orc_set = (orc != NULL) ? (int)creature_control_get_from_thing(orc)->keepsake_set : 0;
        if (orc != NULL)
            delete_thing_structure(orc, 0);
        rt_check("death_frees", (orc_set >= 1) && (orc_set <= WKS_SETS) && (game.world_keepsake_sets[orc_set - 1].flags == 0),
            "the Orc gone: its set %d %s", orc_set, ((orc_set >= 1) && (orc_set <= WKS_SETS) &&
            (game.world_keepsake_sets[orc_set - 1].flags == 0)) ? "is free" : "is still kept");
        /* held for a Monk, then raised: the risen creature wears them again */
        const uint16_t held = world_keepsake_hold(troll);
        delete_thing_structure(troll, 0);
        struct Thing *risen = rt_make_one(h, "TROLL", 6, 3, 3);
        if (!thing_is_invalid(risen))
            world_keepsake_raised(risen, held);
        const struct WorldKeepsakeSet *rset = thing_is_invalid(risen) ? NULL : world_keepsake_set_of(risen);
        rt_check("held_and_raised", (held != 0) && (rset != NULL) && (rset->gem[0].id == rat.gem_a) && (rset->gem[1].id == rat.gem_b),
            "the Troll's set held (%d) through its death and given to the risen one: %u, %u (%u, %u wanted)", (int)held,
            (rset != NULL) ? (unsigned)rset->gem[0].id : 0u, (rset != NULL) ? (unsigned)rset->gem[1].id : 0u, (unsigned)rat.gem_a,
            (unsigned)rat.gem_b);
        rt_done();
    }
}

/** A hero (the heroes have no heart) at the keeper's, 5 subtiles south of its heart. */
static struct Thing *rt_make_hero(PlayerNumber h, const char *kind, int level)
{
    const struct Thing *heart = find_players_dungeon_heart(h);
    const long model = get_id(creature_desc, kind);
    if (!thing_exists(heart) || (model <= 0))
        return INVALID_THING;
    struct Coord3d pos = heart->mappos;
    pos.y.val += 5 * COORD_PER_STL;
    pos.z.val = 0;
    struct Thing *c = create_creature(&pos, (ThingModel)model, PLAYER_GOOD);
    if (!thing_is_invalid(c) && (level > 1))
        init_creature_level(c, (CrtrExpLevel)(level - 1));
    return c;
}

/** The newest body of the keeper's creatures of the kind. */
static struct Thing *rt_res_body(PlayerNumber h, const char *kind)
{
    const ThingModel model = (ThingModel)get_id(creature_desc, kind);
    struct Thing *best = NULL;
    const struct StructureList *slist = get_list_for_thing_class(TCls_DeadCreature);
    long i = slist->index;
    long k = 0;
    while ((i > 0) && (k++ < THINGS_COUNT))
    {
        struct Thing *th = thing_get(i);
        if (!thing_exists(th))
            break;
        i = th->next_of_class;
        if ((th->owner == h) && (th->model == model) && ((best == NULL) || (th->creation_turn > best->creation_turn)))
            best = th;
    }
    return best;
}

static void rt_torture_server(void)
{
    const PlayerNumber h = rt_human();
    if ((h < 0) || (game.play_gameturn != 100))
        return;
    const int keeper = world_player_level(h);
    /* the user: 100% at the keeper's level or below; 10% less for each level above it */
    static const int over[] = {-1, 0, 1, 4, 9, 10, 12};
    char got[200] = "";
    TbBool ok = true;
    for (size_t i = 0; i < sizeof(over) / sizeof(over[0]); i++)
    {
        const int level = max(1, min(30, keeper + over[i]));
        struct Thing *c = rt_make_hero(h, "ARCHER", level);
        if (thing_is_invalid(c))
        {
            ok = false;
            break;
        }
        const int lv = (int)creature_control_get_from_thing(c)->exp_level + 1;
        const int want = max(0, min(100, 100 - 10 * max(0, lv - keeper)));
        const int chance = world_torture_convert_chance(c, h);
        ok = ok && (chance == want);
        char one[24];
        snprintf(one, sizeof(one), "%sL%d:%d%%", (i > 0) ? ", " : "", lv, chance);
        strncat(got, one, sizeof(got) - strlen(got) - 1);
        delete_thing_structure(c, 0);
    }
    rt_check("chance_by_level", ok, "the keeper at level %d; heroes' chances to convert: %s", keeper, got);
    /* a broken victim that does not convert goes free and goes for a room to wreck (here a Treasury) */
    rt_room_beside_heart(h, "TREASURE", -1);
    struct Thing *low = rt_make_hero(h, "ARCHER", 1);
    struct Thing *high = rt_make_hero(h, "KNIGHT", min(30, keeper + 11));
    if (thing_is_invalid(low) || thing_is_invalid(high))
    {
        rt_check("low_converts", false, "the test's heroes were not made");
        rt_done();
        return;
    }
    rt_check("low_converts", world_torture_converts(low, h), "a level-1 Archer under a level-%d keeper converts", keeper);
    const TbBool converts = world_torture_converts(high, h);
    const TbBool wrecks = converts ? false : world_torture_release(high, h);
    const struct CreatureControl *cc = creature_control_get_from_thing(high);
    rt_check("high_freed", !converts && (high->owner == PLAYER_GOOD) && !creature_is_kept_in_custody(high) &&
        (cc->party.objective == CHeroTsk_AttackRooms) && (cc->party.target_plyr_idx == h), "a level-%d Knight: converts %d; "
        "freed as player %d, in custody %d, objective %d (Attack Rooms %d) against player %d", (int)cc->exp_level + 1,
        (int)converts, (int)high->owner, (int)creature_is_kept_in_custody(high), (int)cc->party.objective,
        (int)CHeroTsk_AttackRooms, (int)cc->party.target_plyr_idx);
    rt_check("goes_wrecking", wrecks, "the freed Knight %s", wrecks ? "heads for a room to wreck" : "found no room to wreck");
    delete_thing_structure(low, 0);
    delete_thing_structure(high, 0);
    rt_done();
}

/* Resurrection: a Monk raises a body within 5 slabs inside 10 seconds, once in 5 minutes, at a third of its health */
static struct {
    ThingIndex monk, monk2, monk3, troll, orc, sleeper, hero, imp;
    uint32_t troll_gem;
    uint16_t troll_rec;
    int32_t troll_born;
    int troll_level;
    MapSlabCoord far_x, far_y;
    GameTurn troll_fell, orc_fell, sleeper_fell, hero_fell, imp_fell;
    int casts_at_far, casts_at_orc;
    TbBool raised;
} rrs;

static struct Thing *rt_res_get(ThingIndex i)
{
    struct Thing *t = thing_get(i);
    return ((i != 0) && thing_is_creature(t)) ? t : NULL;
}

static void rt_res_put(struct Thing *t, const struct Coord3d *pos)
{
    struct Coord3d p = *pos;
    p.z.val = 0;
    p.z.val = get_thing_height_at(t, &p);
    move_thing_in_map(t, &p);
}

static void rt_resurrect_server(void)
{
    const PlayerNumber h = rt_human();
    if (h < 0)
        return;
    const GameTurn t = game.play_gameturn;
    MapSlabCoord hx, hy;
    if (!rt_heart_slab(h, &hx, &hy))
        return;
    if (t == 100)
    {
        /* a corridor south out of the heart room: claimed ground between walls, 10 slabs long */
        const int hroom = get_slabmap_block(hx, hy)->room_index;
        int n = 1;
        while ((n < 6) && (get_slabmap_block(hx, hy + n)->room_index == hroom))
            n++;
        for (int d = n; d < n + 10; d++)
        {
            rt_slab(h, hx, hy + d, SlbT_CLAIMED);
            rt_slab(h, hx - 1, hy + d, SlbT_WALLDRAPE);
            rt_slab(h, hx + 1, hy + d, SlbT_WALLDRAPE);
        }
        rt_slab(h, hx, hy + n + 10, SlbT_WALLDRAPE);
        rrs.far_x = hx;
        rrs.far_y = hy + n + 8;
        struct Thing *m = rt_make_one(h, "MONK", 5, 0, -3);
        struct Thing *tr = rt_make_one(h, "TROLL", 6, 0, -3);
        if (thing_is_invalid(m) || thing_is_invalid(tr))
        {
            rt_check("out_of_reach", false, "the test's Monk or Troll was not made");
            rt_done();
            return;
        }
        rrs.monk = m->index;
        rrs.troll = tr->index;
        rrs.troll_level = (int)creature_control_get_from_thing(tr)->exp_level;
        rrs.troll_rec = world_misdeeds_record_of(tr); /* (its Misdeeds record now, with two past lives in it) */
        world_misdeeds_test_past_lives(tr, 2);
        {
            /* a gem in its first slot (Strength: its health is the test's) */
            const int gs = rt_att_gem(h, WksS_Strength, 30, 0, 0, 0);
            if ((gs >= 0) && world_keepsake_slot(h, gs, tr, 0, "the rule test"))
                rrs.troll_gem = world_keepsake_set_of(tr)->gem[0].id;
        }
        struct Coord3d far;
        far.x.val = subtile_coord_center(slab_subtile_center(rrs.far_x));
        far.y.val = subtile_coord_center(slab_subtile_center(rrs.far_y));
        far.z.val = 0;
        rt_res_put(tr, &far);
        SYNCLOG("Rule test: a Monk in the heart room, a level-%d Troll %d slabs south at slab (%d,%d)", rrs.troll_level + 1,
            (int)(rrs.far_y - hy), (int)rrs.far_x, (int)rrs.far_y);
    }
    struct Thing *monk = rt_res_get(rrs.monk);
    if ((t == 110) && (rt_res_get(rrs.troll) != NULL))
    {
        rrs.troll_fell = t;
        kill_creature(rt_res_get(rrs.troll), INVALID_THING, -1, CrDed_Default);
    }
    if (t == 150)
    {
        /* 40 turns (2 seconds) with the Monk 8+ slabs away: no orb */
        rrs.casts_at_far = world_resurrect_casts(NULL, NULL);
        rt_check("out_of_reach", (rrs.casts_at_far == 0), "a body %d slabs from the Monk: %d Resurrections in 2 seconds",
            (int)(rrs.far_y - hy), rrs.casts_at_far);
        /* then the Monk comes within 2 slabs of it (inside its 10 seconds) */
        if (monk != NULL)
        {
            struct Coord3d p;
            p.x.val = subtile_coord_center(slab_subtile_center(rrs.far_x));
            p.y.val = subtile_coord_center(slab_subtile_center(rrs.far_y - 2));
            rt_res_put(monk, &p);
        }
    }
    if ((t > 150) && (t <= 230) && !rrs.raised)
    {
        int last_monk = 0, last_target = 0;
        const int casts = world_resurrect_casts(&last_monk, &last_target);
        struct Thing *risen = rt_pl_find_born(h, (ThingModel)get_id(creature_desc, "TROLL"), rrs.troll_fell);
        if (!thing_is_invalid(risen) && (casts == 1))
        {
            rrs.raised = true;
            rrs.troll = risen->index;
            rrs.troll_born = risen->creation_turn;
            const struct CreatureControl *cc = creature_control_get_from_thing(risen);
            const long third = max(1L, (long)cc->max_health / 3);
            rt_check("in_reach", last_monk == (int)rrs.monk, "within 2 slabs the Monk (index %d) sent the orb: caster %d, %d casts, "
                "%lu turns after the Troll fell", (int)rrs.monk, last_monk, casts, (unsigned long)(t - rrs.troll_fell));
            rt_check("raised_third", ((long)risen->health == third) && ((int)cc->exp_level == rrs.troll_level) &&
                (risen->owner == h), "the Troll stands again: health %ld of %ld (a third: %ld), level %d (was %d), player %d",
                (long)risen->health, (long)cc->max_health, third, (int)cc->exp_level + 1, rrs.troll_level + 1, (int)risen->owner);
            int shine = 0;
            for (int i = 0; i < WRES_SHINES; i++)
                shine += (game.world_res_shine[i].thing == risen->index);
            rt_check("shines", shine == 1, "the raised Troll's white shine is %s", (shine == 1) ? "on" : "missing");
            {
                const uint16_t rec = world_misdeeds_record_of(risen);
                const int lives = world_misdeeds_test_past_lives(risen, -1);
                rt_check("keeps_record", (rrs.troll_rec != 0) && (rec == rrs.troll_rec) && (lives == 2), "the raised Troll's "
                    "Misdeeds record %d (it had %d), %d past lives (it had 2)", (int)rec, (int)rrs.troll_rec, lives);
                const struct WorldKeepsakeSet *gs = world_keepsake_set_of(risen);
                rt_check("keeps_gems", (rrs.troll_gem != 0) && (gs != NULL) && (gs->gem[0].id == rrs.troll_gem), "the raised Troll "
                    "wears gem %u in its first slot (it wore %u)", (gs != NULL) ? (unsigned)gs->gem[0].id : 0u, (unsigned)rrs.troll_gem);
            }
            /* an Orc falls beside the Monk at once: on its 5 minutes' wait, no orb */
            struct Thing *o = rt_make_one(h, "ORC", 3, 0, 0);
            if ((o != NULL) && !thing_is_invalid(o) && (monk != NULL))
            {
                struct Coord3d p = monk->mappos;
                p.x.val += COORD_PER_STL;
                rt_res_put(o, &p);
                rrs.orc = o->index;
                rrs.orc_fell = t;
                kill_creature(o, INVALID_THING, -1, CrDed_Default);
            }
        } else if (t == 230)
        {
            rt_check("in_reach", false, "no Troll raised 4 seconds after the Monk came near: %d casts (last by %d)", casts, last_monk);
            rt_done();
            return;
        }
    }
    if ((rrs.orc_fell != 0) && (t == rrs.orc_fell + 60))
    {
        rrs.casts_at_orc = world_resurrect_casts(NULL, NULL);
        rt_check("cooldown", rrs.casts_at_orc == 1, "an Orc fell beside the Monk 3 seconds after its Resurrection: %d casts in all",
            rrs.casts_at_orc);
    }
    /* a second Monk, 11 seconds after the Orc fell: too late for it */
    if ((rrs.orc_fell != 0) && (t == rrs.orc_fell + 220))
    {
        struct Thing *m2 = rt_make_one(h, "MONK", 5, 0, 0);
        if (!thing_is_invalid(m2) && (monk != NULL))
        {
            struct Coord3d p = monk->mappos;
            p.y.val -= COORD_PER_STL;
            rt_res_put(m2, &p);
            rrs.monk2 = m2->index;
        }
    }
    if ((rrs.orc_fell != 0) && (t == rrs.orc_fell + 260))
    {
        const int casts = world_resurrect_casts(NULL, NULL);
        const struct Thing *body = rt_res_body(h, "ORC");
        rt_check("ten_seconds", (rrs.monk2 != 0) && (body != NULL) && (casts == 1), "a ready Monk beside the Orc's body 11 "
            "seconds after it fell: the body there %d, %d casts in all", (int)(body != NULL), casts);
        /* the same Monk wakes a creature knocked out (the Imprison case) */
        struct Thing *m2 = rt_res_get(rrs.monk2);
        struct Thing *s = rt_make_one(h, "ORC", 3, 0, 0);
        if ((m2 != NULL) && !thing_is_invalid(s))
        {
            struct Coord3d p = m2->mappos;
            p.x.val += COORD_PER_STL;
            rt_res_put(s, &p);
            rrs.sleeper = s->index;
            rrs.sleeper_fell = t;
            make_creature_unconscious(s);
            s->health = 1;
        }
    }
    if ((rrs.sleeper_fell != 0) && (t == rrs.sleeper_fell + 60))
    {
        struct Thing *s = rt_res_get(rrs.sleeper);
        const struct CreatureControl *cc = (s != NULL) ? creature_control_get_from_thing(s) : NULL;
        const long third = (cc != NULL) ? max(1L, (long)cc->max_health / 3) : 0;
        rt_check("wakes_senseless", (s != NULL) && !creature_is_being_unconscious(s) && ((long)s->health >= third) &&
            (world_resurrect_casts(NULL, NULL) == 2), "an Orc knocked out beside a ready Monk: here %d, unconscious %d, health %ld "
            "(a third: %ld); %d casts in all", (int)(s != NULL), (s != NULL) ? (int)creature_is_being_unconscious(s) : 0,
            (s != NULL) ? (long)s->health : -1L, third, world_resurrect_casts(NULL, NULL));
        /* a third Monk: a hero falls beside it (no ally: stays dead), then one of its keeper's Imps (raised) */
        struct Thing *m3 = rt_make_one(h, "MONK", 5, 0, 0);
        const struct Thing *heart = find_players_dungeon_heart(h);
        if (!thing_is_invalid(m3) && thing_exists(heart))
        {
            struct Coord3d p;
            p.x.val = subtile_coord_center(slab_subtile_center(rrs.far_x));
            p.y.val = subtile_coord_center(slab_subtile_center(rrs.far_y - 5));
            rt_res_put(m3, &p);
            rrs.monk3 = m3->index;
            p.x.val += COORD_PER_STL;
            p.z.val = 0;
            struct Thing *hero = create_creature(&p, (ThingModel)get_id(creature_desc, "ARCHER"), PLAYER_GOOD);
            if (!thing_is_invalid(hero))
            {
                rrs.hero = hero->index;
                rrs.hero_fell = t;
                kill_creature(hero, INVALID_THING, -1, CrDed_Default);
            }
        }
    }
    if ((rrs.hero_fell != 0) && (t == rrs.hero_fell + 60))
    {
        const int casts = world_resurrect_casts(NULL, NULL);
        rt_check("enemies_stay", casts == 2, "a hero fell beside the keeper's ready Monk: %d casts in all", casts);
        struct Thing *m3 = rt_res_get(rrs.monk3);
        struct Thing *imp = rt_make_one(h, "IMP", 2, 0, 0);
        if ((m3 != NULL) && !thing_is_invalid(imp))
        {
            struct Coord3d p = m3->mappos;
            p.x.val -= COORD_PER_STL;
            rt_res_put(imp, &p);
            rrs.imp_fell = t;
            kill_creature(imp, INVALID_THING, -1, CrDed_Default);
        }
    }
    if ((rrs.imp_fell != 0) && (t == rrs.imp_fell + 60))
    {
        int last_monk = 0;
        const int casts = world_resurrect_casts(&last_monk, NULL);
        rt_check("allies_raised", (casts == 3) && (last_monk == (int)rrs.monk3), "then one of its keeper's Imps fell there: %d "
            "casts in all, the last by index %d (the third Monk %d)", casts, last_monk, (int)rrs.monk3);
        rt_done();
    }
}

/* Resurrection at a World Boss fight (2026-12-15, the user: "Should work in World Boss Events"): a Monk on the team
   raises a creature that falls there - it takes its place on the team, its Misdeeds record its again, and it comes home
   with the rest; the other Monk wakes the keeper's fallen Champion at once. The boss and the test's creatures are kept
   whole while it works (the boss's blows or the team's would end it first), then the boss is felled. */
static struct {
    ThingIndex monk1, monk2, orc, troll, risen;
    uint16_t orc_rec;
    GameTurn fight_turn, orc_fell, troll_fell, boss_felled, end_turn;
    TbBool named, raised, woke;
} rbr;

static void rt_bossraise_whole(ThingIndex i)
{
    struct Thing *c = rt_res_get(i);
    const struct CreatureControl *cc = (c != NULL) ? creature_control_get_from_thing(c) : NULL;
    if ((cc != NULL) && !creature_control_invalid(cc) && !creature_is_dying(c) && !creature_is_being_unconscious(c))
        c->health = cc->max_health;
}

static void rt_bossraise_beside(struct Thing *who, const struct Thing *monk)
{
    struct Coord3d p = monk->mappos;
    p.x.val += COORD_PER_STL;
    rt_res_put(who, &p);
}

static void rt_bossraise_server(void)
{
    const PlayerNumber h = rt_human();
    if (h < 0)
        return;
    const GameTurn t = game.play_gameturn;
    const int phase = (int)game.world_boss_phase;
    if (t == 100)
    {
        struct Thing *m1 = rt_make_one(h, "MONK", 8, -2, 2);
        struct Thing *m2 = rt_make_one(h, "MONK", 8, 2, 2);
        struct Thing *o = rt_make_one(h, "ORC", 8, -2, 3);
        struct Thing *tr = rt_make_one(h, "TROLL", 8, 2, 3);
        if (thing_is_invalid(m1) || thing_is_invalid(m2) || thing_is_invalid(o) || thing_is_invalid(tr))
        {
            rt_check("raised_on_team", false, "the test's creatures were not made");
            rt_done();
            return;
        }
        rbr.monk1 = m1->index;
        rbr.monk2 = m2->index;
        rbr.orc = o->index;
        rbr.troll = tr->index;
        rbr.orc_rec = world_misdeeds_record_of(o);
        world_misdeeds_test_past_lives(o, 1);
        SYNCLOG("Rule test: two Monks, an Orc (record %d, one past life) and a Troll, level 8, for player %d's team",
            (int)rbr.orc_rec, (int)h);
    }
    if (t == 110)
        world_champion_packet_choose(h, rbr.troll); /* (the Troll is the keeper's Champion) */
    if ((t == 130) && !rbr.named)
    {
        rbr.named = world_champion_is(rt_res_get(rbr.troll));
        if (!rbr.named)
        {
            rt_check("champion_raised", false, "the Troll did not become the Champion");
            rt_done();
            return;
        }
    }
    if ((phase == WBP_Fight) && (rbr.fight_turn == 0))
        rbr.fight_turn = t;
    struct Thing *boss = (game.world_boss_thing != 0) ? thing_get(game.world_boss_thing) : NULL;
    if ((rbr.boss_felled == 0) && (phase == WBP_Fight))
    {
        if ((boss != NULL) && thing_is_creature(boss))
        {
            const struct CreatureControl *bc = creature_control_get_from_thing(boss);
            if (!creature_control_invalid(bc) && !creature_is_dying(boss))
                boss->health = bc->max_health;
        }
        rt_bossraise_whole(rbr.monk1);
        rt_bossraise_whole(rbr.monk2);
        if (rbr.orc_fell == 0)
            rt_bossraise_whole(rbr.orc);
        if (rbr.troll_fell == 0)
            rt_bossraise_whole(rbr.troll);
    }
    struct Thing *m1 = rt_res_get(rbr.monk1);
    struct Thing *m2 = rt_res_get(rbr.monk2);
    /* the Orc falls beside the first Monk, in the arena */
    if ((rbr.fight_turn != 0) && (t == rbr.fight_turn + 100))
    {
        struct Thing *o = rt_res_get(rbr.orc);
        if ((m1 == NULL) || (o == NULL) || !world_apart_thing(m1) || !world_apart_thing(o) || !world_boss_on_team(o))
        {
            rt_check("raised_on_team", false, "the Monk or the Orc is not at the fight (Monk %d, Orc %d, Orc on the team %d)",
                (int)(m1 != NULL), (int)(o != NULL), (o != NULL) ? (int)world_boss_on_team(o) : 0);
            rt_done();
            return;
        }
        rt_bossraise_beside(o, m1);
        rbr.orc_fell = t;
        kill_creature(o, INVALID_THING, -1, CrDed_Default);
    }
    if ((rbr.orc_fell != 0) && !rbr.raised && (t > rbr.orc_fell) && (t <= rbr.orc_fell + 100))
    {
        struct Thing *risen = rt_pl_find_born(h, (ThingModel)get_id(creature_desc, "ORC"), rbr.orc_fell);
        if (!thing_is_invalid(risen))
        {
            rbr.raised = true;
            rbr.risen = risen->index;
            rt_check("raised_on_team", world_apart_thing(risen) && world_boss_on_team(risen), "the Orc stands again %lu turns "
                "after it fell, in the arena %d, on its keeper's team %d", (unsigned long)(t - rbr.orc_fell),
                (int)world_apart_thing(risen), (int)world_boss_on_team(risen));
            const uint16_t rec = world_misdeeds_record_of(risen);
            const int lives = world_misdeeds_test_past_lives(risen, -1);
            rt_check("keeps_record", (rbr.orc_rec != 0) && (rec == rbr.orc_rec) && (lives == 1), "its Misdeeds record %d (it "
                "had %d), %d past lives (it had 1)", (int)rec, (int)rbr.orc_rec, lives);
            /* the Champion falls beside the Monk that did not cast */
            int last_monk = 0;
            world_resurrect_casts(&last_monk, NULL);
            struct Thing *other = (last_monk == (int)rbr.monk1) ? m2 : m1;
            struct Thing *tr = rt_res_get(rbr.troll);
            if ((other != NULL) && (tr != NULL))
            {
                rt_bossraise_beside(tr, other);
                rbr.troll_fell = t;
                kill_creature(tr, INVALID_THING, -1, CrDed_Default);
                SYNCLOG("Rule test: the Champion is struck down beside Monk %d (fallen %d)", (int)other->index,
                    (int)creature_is_being_unconscious(tr));
            }
        } else if (t == rbr.orc_fell + 100)
        {
            rt_check("raised_on_team", false, "no Orc raised 5 seconds after it fell beside a ready Monk (%d casts)",
                world_resurrect_casts(NULL, NULL));
            rt_done();
            return;
        }
    }
    if ((rbr.troll_fell != 0) && !rbr.woke && (t > rbr.troll_fell))
    {
        struct Thing *tr = rt_res_get(rbr.troll);
        const TbBool up = (tr != NULL) && !creature_is_being_unconscious(tr);
        if (up || (t == rbr.troll_fell + 100))
        {
            rbr.woke = true;
            rt_check("champion_raised", up && world_champion_is(tr) && !world_champion_debuff(h) && world_boss_on_team(tr),
                "the fallen Champion %s %lu turns later: the Champion %d, its keeper at half strength %d, on the team %d",
                up ? "stands" : "still lies", (unsigned long)(t - rbr.troll_fell), (tr != NULL) ? (int)world_champion_is(tr) : 0,
                (int)world_champion_debuff(h), (tr != NULL) ? (int)world_boss_on_team(tr) : 0);
            /* then the boss falls */
            if ((boss != NULL) && thing_is_creature(boss) && !creature_is_dying(boss))
            {
                rbr.boss_felled = t;
                kill_creature(boss, INVALID_THING, -1, CrDed_NoUnconscious);
                SYNCLOG("Rule test: the boss is felled");
            }
        }
    }
    if ((rbr.boss_felled != 0) && (phase == WBP_Waiting) && (rbr.end_turn == 0))
        rbr.end_turn = t;
    if ((rbr.end_turn != 0) && (t == rbr.end_turn + 60))
    {
        struct Thing *risen = rt_res_get(rbr.risen);
        rt_check("raised_comes_home", (risen != NULL) && !world_apart_thing(risen) && !creature_is_dying(risen),
            "60 turns after the event the raised Orc is %s", (risen == NULL) ? "gone" : world_apart_thing(risen) ?
            "still in the arena" : "home");
        rt_done();
        return;
    }
    const char *late = ((rbr.fight_turn == 0) && (t > 9000)) ? "raised_on_team" :
        ((rbr.boss_felled != 0) && (rbr.end_turn == 0) && (t > rbr.boss_felled + 4000)) ? "raised_comes_home" : NULL;
    if (late != NULL)
    {
        rt_check(late, false, "not reached by turn %lu (phase %d)", (unsigned long)t, phase);
        rt_done();
    }
}

/******************************************************************************/
/* tunnelfall: a raid's tunnel falls in by day behind the raiders, never between a keeper's creature and home (a
   player's report, 2026-12-16: the keeper's creatures that fought raiders in their tunnel were shut in when it fell in
   round them). The scene, east of the heart: the keeper's claimed corridor out into earth, a slab of water, then a
   tunnel of 14 slabs
   (the wild tunnel list, as a raid Tunneller's dug slabs are) with a branch of 5 north from its middle; a Troll of the
   keeper held at the tunnel's far end. The branch falls in; the way from the Troll home stays open; once the Troll is
   home, the rest falls in as well. */
#define RT_TF_AT 200
#define RT_TF_HOLD 400               /* turns the way home is watched after the branch fell */
#define RT_TF_GIVE_UP 3000
#define RT_TF_LEN 14
#define RT_TF_BRANCH 5

static void rt_tunnelfall_server(void)
{
    static TbBool over = false;
    static ThingIndex troll = 0;
    static long branch_gone = -1, sent_home = -1;
    static MapSlabCoord hx = 0, hy = 0;
    const PlayerNumber h = rt_human();
    if ((h < 0) || over)
        return;
    const long t = (long)game.play_gameturn - RT_TF_AT;
    if (t < 0)
        return;
    const MapSlabCoord tx0 = hx + 8, tx1 = hx + 8 + RT_TF_LEN - 1, bx = hx + 8 + RT_TF_LEN / 2;
    if (t == 0)
    {
        if (!rt_heart_slab(h, &hx, &hy))
        {
            rt_check("branch_falls", false, "player %d has no heart", (int)h);
            over = true;
            rt_done();
            return;
        }
        const MapSlabCoord ex1 = hx + 8 + RT_TF_LEN + 2;
        for (MapSlabCoord x = hx + 3; x <= ex1; x++)
            for (MapSlabCoord y = hy - RT_TF_BRANCH - 2; y <= hy + 2; y++)
                rt_slab(game.neutral_player_num, x, y, SlbT_EARTH);
        for (MapSlabCoord x = hx + 2; x <= hx + 6; x++)
            rt_slab(h, x, hy, SlbT_CLAIMED);
        /* (a slab of water between: creatures walk through it, the keeper's Imps can't claim it, so they don't claim the
           tunnel from its mouth) */
        rt_slab(game.neutral_player_num, hx + 7, hy, SlbT_WATER);
        for (MapSlabCoord x = hx + 8; x <= hx + 8 + RT_TF_LEN - 1; x++)
            world_wild_tunnel_slab(x, hy);
        for (MapSlabCoord y = hy - 1; y >= hy - RT_TF_BRANCH; y--)
            world_wild_tunnel_slab(hx + 8 + RT_TF_LEN / 2, y);
        struct Coord3d pos;
        pos.x.val = subtile_coord_center(slab_subtile_center(hx + 8 + RT_TF_LEN - 1));
        pos.y.val = subtile_coord_center(slab_subtile_center(hy));
        pos.z.val = 0;
        struct Thing *k = create_creature(&pos, (ThingModel)get_id(creature_desc, "TROLL"), h);
        if (thing_is_invalid(k))
        {
            rt_check("branch_falls", false, "no Troll could be made");
            over = true;
            rt_done();
            return;
        }
        troll = k->index;
        SYNCLOG("Rule test: tunnel of %d slabs from engine slab (%d,%d) east, a branch of %d north from (%d,%d); player %d's"
            " Troll held at its far end (%d,%d); day %d", RT_TF_LEN, (int)(hx + 8), (int)hy, RT_TF_BRANCH,
            (int)(hx + 8 + RT_TF_LEN / 2), (int)hy, (int)h, (int)(hx + 8 + RT_TF_LEN - 1), (int)hy, (int)world_is_day());
        return;
    }
    struct Thing *k = thing_get(troll);
    if (!thing_exists(k) || (t > RT_TF_GIVE_UP))
    {
        rt_check("branch_falls", branch_gone >= 0, "the Troll gone or time up at turn %ld", t);
        rt_check("way_home_open", false, "not reached (turn %ld)", t);
        rt_check("falls_behind", false, "not reached (turn %ld)", t);
        over = true;
        rt_done();
        return;
    }
    int main_open = 0, branch_open = 0;
    MapSlabCoord first_shut = -1;
    for (MapSlabCoord x = tx0; x <= tx1; x++)
    {
        const struct SlabMap *slb = get_slabmap_block(x, hy);
        if (!slabmap_block_invalid(slb) && (slb->kind == SlbT_PATH))
            main_open++;
        else if (first_shut < 0)
            first_shut = x;
    }
    for (MapSlabCoord y = hy - 1; y >= hy - RT_TF_BRANCH; y--)
    {
        const struct SlabMap *slb = get_slabmap_block(bx, y);
        if (!slabmap_block_invalid(slb) && (slb->kind == SlbT_PATH))
            branch_open++;
    }
    if (sent_home < 0)
    {
        /* held at the far end (as a creature fighting there stays): frozen, the spell cast again while it lasts */
        struct Coord3d pos;
        pos.x.val = subtile_coord_center(slab_subtile_center(tx1));
        pos.y.val = subtile_coord_center(slab_subtile_center(hy));
        pos.z.val = 0;
        if (!creature_under_spell_effect(k, CSAfF_Freeze))
        {
            if ((subtile_slab(k->mappos.x.stl.num) != tx1) || (subtile_slab(k->mappos.y.stl.num) != hy))
            {
                pos.z.val = get_floor_height_at(&pos);
                move_thing_in_map(k, &pos);
            }
            apply_spell_effect_to_thing(k, (SpellKind)get_id(spell_desc, "SPELL_FREEZE"), 8, game.neutral_player_num);
        }
        if ((subtile_slab(k->mappos.x.stl.num) != tx1) || (subtile_slab(k->mappos.y.stl.num) != hy))
        {
            rt_check("way_home_open", false, "the Troll moved off the tunnel's end while frozen (turn %ld)", t);
            rt_check("falls_behind", false, "not reached");
            rt_check("branch_falls", branch_open == 0, "%d of the branch's %d slabs open (turn %ld)", branch_open,
                RT_TF_BRANCH, t);
            over = true;
            rt_done();
            return;
        }
        if ((branch_gone < 0) && (branch_open == 0))
        {
            branch_gone = t;
            rt_check("branch_falls", true, "the branch's %d slabs fell in by turn %ld (day %d)", RT_TF_BRANCH, t,
                (int)world_is_day());
        }
        if ((main_open < RT_TF_LEN) || ((branch_gone >= 0) && (t >= branch_gone + RT_TF_HOLD)))
        {
            rt_check("branch_falls", branch_open == 0, "%d of the branch's %d slabs open when the way home was looked at "
                "(turn %ld)", branch_open, RT_TF_BRANCH, t);
            rt_check("way_home_open", main_open == RT_TF_LEN, "%d of the %d tunnel slabs between the Troll and home open "
                "%ld turns after the branch fell (first shut: %+d slabs from the tunnel's mouth)", main_open, RT_TF_LEN,
                (branch_gone >= 0) ? t - branch_gone : -1L, (first_shut >= 0) ? (int)(first_shut - tx0) : 0);
            /* home: it walks off the tunnel (put on its keeper's corridor) */
            pos.x.val = subtile_coord_center(slab_subtile_center(hx + 5));
            pos.z.val = 0;
            pos.z.val = get_floor_height_at(&pos);
            move_thing_in_map(k, &pos);
            sent_home = t;
        }
        if ((branch_gone < 0) && (t > 1200))
        {
            rt_check("branch_falls", false, "%d of the branch's %d slabs still open at turn %ld (day %d)", branch_open,
                RT_TF_BRANCH, t, (int)world_is_day());
            rt_check("way_home_open", false, "not reached");
            rt_check("falls_behind", false, "not reached");
            over = true;
            rt_done();
        }
        return;
    }
    if (main_open == 0)
    {
        rt_check("falls_behind", true, "the whole tunnel fell in %ld turns after the Troll left it", t - sent_home);
        over = true;
        rt_done();
    } else if (t > sent_home + 1200)
    {
        rt_check("falls_behind", false, "%d of the %d tunnel slabs still open %ld turns after the Troll left it", main_open,
            RT_TF_LEN, t - sent_home);
        over = true;
        rt_done();
    }
}

/******************************************************************************/
/* What a creature keeps when it grows up, and a freed seat (audit 2026-12-16): a level-9 Demon Spawn wearing a gem, its
   keeper's Champion, grows into a Dragon: the Dragon wears the gem, keeps the record (its title) and is the Champion;
   a creature left possessed by a player who is gone is let go when a server opens the world; a seat's reset leaves no
   Champion, no week's wait and no half strength for the next player */

static struct {
    ThingIndex spawn, grown, orc;
    int32_t spawn_born, orc_born;
    uint32_t gem;
    uint16_t set, rec;
} rgu;

/* animlist: the animation list (2026-12-16). Endless's own creatures' abilities have entries of their own; until then
 * each borrowed a stock one (the Sahuagin's leap was its Roar, so a furious Sahuagin played its leap). The Orc stands in,
 * and everything is put back: an own entry written leaves the 25 stock entries as they are; a creature file of before
 * (the leap written as Roar) still leaps with it once the creature has SUBMERGE; a file of now keeps the leap and the
 * roar apart; without the ability nothing is copied; a creature without a roar stands while it rages. */
static void rt_animlist_server(void)
{
    static TbBool over = false;
    if (over || (rt_human() < 0) || (game.play_gameturn < 100))
        return;
    over = true;
    const long m = get_id(creature_desc, "ORC");
    unsigned short *gfx = game.conf.crtr_conf.creature_graphics[m];
    unsigned short keep[CREATURE_GRAPHICS_INSTANCES];
    memcpy(keep, gfx, sizeof(keep));
    const TbBool had_submerge = creature_submerge_model(m);

    TbBool apart = true;
    for (int k = CGI_GoToSleep; k < CREATURE_GRAPHICS_INSTANCES; k++)
        gfx[k] = 777;
    for (int k = 0; k <= CGI_Custom; k++)
        if (gfx[k] != keep[k])
            apart = false;
    rt_check("own_entries_apart", apart && (CREATURE_GRAPHICS_INSTANCES == CGI_Dive + 1) && (CGI_GoToSleep == CGI_Custom + 1),
        "%d entries; the 9 own ones written, the 25 stock ones %s", CREATURE_GRAPHICS_INSTANCES, apart ? "unchanged" : "CHANGED");
    memcpy(gfx, keep, sizeof(keep));

    char old_file[] = "[sprites]\nRoar = 700\n";
    char new_file[] = "[sprites]\nJump = 701\nRoar = 702\n";
    creature_submerge_set_model(m, true);
    gfx[CGI_Jump] = ANIMATION_NONE;
    parse_creaturemodel_sprites_blocks(m, old_file, (long)strlen(old_file), "animlist (a file of before)", 0);
    rt_check("old_file_leaps", (gfx[CGI_Jump] == 700) && (gfx[CGI_Roar] == 700),
        "a file of before, leap written as Roar 700: Jump %u, Roar %u", gfx[CGI_Jump], gfx[CGI_Roar]);
    gfx[CGI_Jump] = ANIMATION_NONE;
    parse_creaturemodel_sprites_blocks(m, new_file, (long)strlen(new_file), "animlist (a file of now)", 0);
    rt_check("new_file_apart", (gfx[CGI_Jump] == 701) && (gfx[CGI_Roar] == 702),
        "a file of now, Jump 701 and Roar 702: Jump %u, Roar %u", gfx[CGI_Jump], gfx[CGI_Roar]);
    creature_submerge_set_model(m, had_submerge);
    gfx[CGI_Jump] = ANIMATION_NONE;
    parse_creaturemodel_sprites_blocks(m, old_file, (long)strlen(old_file), "animlist (no ability)", 0);
    rt_check("no_ability_no_copy", had_submerge || (gfx[CGI_Jump] == ANIMATION_NONE),
        "the same file of before without SUBMERGE: Jump %u (%u = none)", gfx[CGI_Jump], (unsigned)ANIMATION_NONE);

    gfx[CGI_Roar] = ANIMATION_NONE;
    const int32_t raging = get_creature_model_graphics(m, CGI_Roar);
    rt_check("no_roar_stands", (gfx[CGI_Stand] != ANIMATION_NONE) && (raging == gfx[CGI_Stand]),
        "no Roar: it plays %ld (its Stand is %u)", (long)raging, gfx[CGI_Stand]);
    memcpy(gfx, keep, sizeof(keep));
    rt_done();
}

static void rt_growup_server(void)
{
    const PlayerNumber h = rt_human();
    if (h < 0)
        return;
    const GameTurn t = game.play_gameturn;
    if (t == 100)
    {
        struct Thing *spawn = rt_make_one(h, "DEMONSPAWN", 9, -2, 3);
        struct Thing *orc = rt_make_one(h, "ORC", 5, 2, 3);
        if (thing_is_invalid(spawn) || thing_is_invalid(orc))
        {
            rt_check("grow_gems", false, "the test's creatures were not made");
            rt_done();
            return;
        }
        rgu.spawn = spawn->index;
        rgu.spawn_born = spawn->creation_turn;
        rgu.orc = orc->index;
        rgu.orc_born = orc->creation_turn;
        const int g = rt_att_gem(h, WksS_Health, 30, 0, 0, 0);
        rgu.gem = (g >= 0) ? game.world_keepsakes[h][g].id : 0;
        if ((g < 0) || !world_keepsake_slot(h, g, spawn, 0, "the rule test"))
            rgu.gem = 0;
        world_champion_packet_choose(h, spawn->index);
        SYNCLOG("Rule test: a level-9 Demon Spawn wearing gem %u, named Champion, and an Orc for player %d", (unsigned)rgu.gem,
            (int)h);
    }
    struct Thing *spawn = thing_get(rgu.spawn);
    const TbBool spawn_here = (rgu.spawn != 0) && thing_is_creature(spawn) && (spawn->creation_turn == rgu.spawn_born);
    if (t == 120)
    {
        const long dragon = get_id(creature_desc, "DRAGON");
        if (!spawn_here || (dragon <= 0) || (game.world_ch_thing[h] != rgu.spawn))
        {
            rt_check("grow_gems", false, "before growing up: the Demon Spawn here %d, Champion %d (it is %d)", (int)spawn_here,
                (int)game.world_ch_thing[h], (int)rgu.spawn);
            rt_done();
            return;
        }
        struct CreatureControl *sc = creature_control_get_from_thing(spawn);
        rgu.set = sc->keepsake_set;
        rgu.rec = sc->misdeed_id;
        struct Thing *grown = grow_up_creature(spawn, (ThingModel)dragon, sc->exp_level);
        rgu.grown = thing_is_invalid(grown) ? 0 : grown->index;
        SYNCLOG("Rule test: the Demon Spawn (set %u, record %u) grows up: index %d", (unsigned)rgu.set, (unsigned)rgu.rec,
            (int)rgu.grown);
    }
    if (t == 140)
    {
        struct Thing *grown = thing_get(rgu.grown);
        const TbBool here = (rgu.grown != 0) && thing_is_creature(grown);
        const struct CreatureControl *gc = here ? creature_control_get_from_thing(grown) : NULL;
        const struct WorldKeepsakeSet *ks = here ? world_keepsake_set_of(grown) : NULL;
        rt_check("grow_gems", (rgu.gem != 0) && (ks != NULL) && (ks->gem[0].id == rgu.gem) && (gc->keepsake_set == rgu.set),
            "the Dragon wears gem %u (the Demon Spawn wore %u), set %u (was %u)", (ks != NULL) ? (unsigned)ks->gem[0].id : 0u,
            (unsigned)rgu.gem, (gc != NULL) ? (unsigned)gc->keepsake_set : 0u, (unsigned)rgu.set);
        rt_check("grow_record", (rgu.rec != 0) && (gc != NULL) && (gc->misdeed_id == rgu.rec) && !spawn_here, "the Dragon's record "
            "%u (the Demon Spawn's %u); the Demon Spawn gone %d", (gc != NULL) ? (unsigned)gc->misdeed_id : 0u, (unsigned)rgu.rec,
            (int)!spawn_here);
        rt_check("grow_champion", here && (game.world_ch_thing[h] == rgu.grown) && world_champion_is(grown), "Champion of player "
            "%d: index %d (the Dragon is %d)", (int)h, (int)game.world_ch_thing[h], (int)rgu.grown);
        /* a creature saved possessed by a player who is gone: the server lets it go when it opens the world */
        struct Thing *orc = thing_get(rgu.orc);
        const TbBool orc_here = (rgu.orc != 0) && thing_is_creature(orc) && (orc->creation_turn == rgu.orc_born);
        if (orc_here)
        {
            orc->alloc_flags |= TAlF_IsControlled;
            orc->rendering_flags |= TRF_Invisible;
        }
        const int freed = world_release_orphan_possessions();
        rt_check("orphan_let_go", orc_here && (freed >= 1) && !flag_is_set(orc->alloc_flags, TAlF_IsControlled) &&
            !flag_is_set(orc->rendering_flags, TRF_Invisible), "a creature left possessed: %d let go, controlled %d, unseen %d",
            freed, orc_here ? (int)flag_is_set(orc->alloc_flags, TAlF_IsControlled) : -1,
            orc_here ? (int)flag_is_set(orc->rendering_flags, TRF_Invisible) : -1);
        world_champion_seat_reset(h);
    }
    if (t == 160)
    {
        rt_check("seat_reset_champion", (game.world_ch_thing[h] == 0) && (game.world_ch_model[h] == 0) &&
            (world_champion_wait_seconds(h) == 0) && !world_champion_debuff(h) && !world_champion_named(h), "after the seat's "
            "reset: Champion %d (kind %d), %ld seconds to wait, half strength %d", (int)game.world_ch_thing[h],
            (int)game.world_ch_model[h], world_champion_wait_seconds(h), (int)world_champion_debuff(h));
        rt_done();
    }
}

/******************************************************************************/
/* impreach (player report 2026-12-16, "imps stop reinforcing walls far out"): jobs no Imp of the keeper can walk to
   stay off the Imps' job list (spdigger_stack.c, imp_reach_begin). The keeper's land in a box of rock west of its Heart,
   with path slabs beside it (78 claim jobs no Imp can reach: more than the 32 that kept wall reinforcing off the list),
   and a corridor of earth walls east of the Heart: the box's jobs stay off the list, walls get on it, and the Imps
   reinforce the corridor. */

#define RT_IR_AT 300
#define RT_IR_RUN 3000

static struct {
    MapSlabCoord bx0, by0, bx1, by1;   /* the box of rock, its ring included */
    MapSlabCoord wall_x[24], wall_y[24];
    int walls;
    GameTurn seen_update;
    int lists, island_most, reinforce_most, len_most;
} rir;

static void rt_ir_slab(PlayerNumber owner, PlayerNumber seer, MapSlabCoord x, MapSlabCoord y, SlabKind kind)
{
    place_slab_type_on_map(kind, slab_subtile_center(x), slab_subtile_center(y), owner, 0);
    set_slab_explored(seer, x, y);
}

static int rt_ir_reinforced(void)
{
    int n = 0;
    for (int i = 0; i < rir.walls; i++)
    {
        const SlabKind k = get_slabmap_block(rir.wall_x[i], rir.wall_y[i])->kind;
        if (!slab_kind_is_friable_dirt(k) && (get_slab_kind_stats(k)->category == SlbAtCtg_FortifiedWall))
            n++;
    }
    return n;
}

static void rt_impreach_server(void)
{
    const PlayerNumber h = rt_human();
    MapSlabCoord hx, hy;
    if ((h < 0) || !rt_heart_slab(h, &hx, &hy))
        return;
    const GameTurn t = game.play_gameturn;
    struct Dungeon *dungeon = get_players_num_dungeon(h);
    const PlayerNumber neutral = game.neutral_player_num;
    if (t == RT_IR_AT)
    {
        /* the box: 15 x 15 slabs of rock, 30 slabs west of the Heart; inside, columns of the keeper's claimed ground
           and of path, every path slab beside the keeper's ground */
        rir.bx1 = hx - 30;
        rir.bx0 = rir.bx1 - 14;
        rir.by0 = hy - 7;
        rir.by1 = hy + 7;
        for (MapSlabCoord y = rir.by0; y <= rir.by1; y++)
        {
            for (MapSlabCoord x = rir.bx0; x <= rir.bx1; x++)
            {
                if ((x == rir.bx0) || (x == rir.bx1) || (y == rir.by0) || (y == rir.by1))
                    rt_ir_slab(neutral, h, x, y, SlbT_ROCK);
                else if (((x - rir.bx0) & 1) != 0)
                    rt_ir_slab(h, h, x, y, SlbT_CLAIMED);
                else
                    rt_ir_slab(neutral, h, x, y, SlbT_PATH);
            }
        }
        /* the corridor: east out of the heart room, claimed ground between earth walls, an earth wall at its end */
        const int hroom = get_slabmap_block(hx, hy)->room_index;
        int n = 1;
        while ((n < 6) && (get_slabmap_block(hx + n, hy)->room_index == hroom))
            n++;
        rir.walls = 0;
        for (int d = n; d < n + 8; d++)
        {
            rt_ir_slab(h, h, hx + d, hy, SlbT_CLAIMED);
            for (int s = -1; s <= 1; s += 2)
            {
                rt_ir_slab(neutral, h, hx + d, hy + s, SlbT_EARTH);
                rir.wall_x[rir.walls] = hx + d;
                rir.wall_y[rir.walls] = hy + s;
                rir.walls++;
            }
        }
        rt_ir_slab(neutral, h, hx + n + 8, hy, SlbT_EARTH);
        rir.wall_x[rir.walls] = hx + n + 8;
        rir.wall_y[rir.walls] = hy;
        rir.walls++;
        rt_give(h, "IMP", 8, 1);
        game.map_changed_for_navigation = 1;
        dungeon->digger_stack_update_turn = 0; /* the Imps' job list is built again at once */
        rir.seen_update = t;
        SYNCLOG("Rule test: player %d's land boxed in rock at slabs (%d,%d)-(%d,%d); a corridor of %d earth walls east of "
            "its heart (%d,%d)", (int)h, (int)rir.bx0, (int)rir.by0, (int)rir.bx1, (int)rir.by1, rir.walls, (int)hx, (int)hy);
        return;
    }
    if (t <= RT_IR_AT)
        return;
    if (dungeon->digger_stack_update_turn != rir.seen_update)
    {
        /* a new job list: the box's jobs on it, and the walls */
        rir.seen_update = dungeon->digger_stack_update_turn;
        int island = 0, reinforce = 0;
        for (int i = 0; i < dungeon->digger_stack_length; i++)
        {
            const struct DiggerStack *ds = &dungeon->digger_stack[i];
            if (ds->task_type == DigTsk_None)
                continue;
            const MapSlabCoord x = subtile_slab(stl_num_decode_x(ds->stl_num));
            const MapSlabCoord y = subtile_slab(stl_num_decode_y(ds->stl_num));
            if ((x >= rir.bx0) && (x <= rir.bx1) && (y >= rir.by0) && (y <= rir.by1))
                island++;
            if (ds->task_type == DigTsk_ReinforceWall)
                reinforce++;
        }
        rir.lists++;
        if (rir.lists >= 2) /* (the first may come before the navigation knows the new ground) */
        {
            rir.island_most = max(rir.island_most, island);
            rir.reinforce_most = max(rir.reinforce_most, reinforce);
            rir.len_most = max(rir.len_most, (int)dungeon->digger_stack_length);
        }
        SYNCLOG("Rule test: job list %d at turn %lu: %d jobs, %d in the box, %d walls to reinforce, %d corridor walls "
            "reinforced", rir.lists, (unsigned long)t, (int)dungeon->digger_stack_length, island, reinforce, rt_ir_reinforced());
    }
    if (t == RT_IR_AT + 600)
    {
        rt_check("box_jobs_off", (rir.lists >= 3) && (rir.island_most == 0), "%d job lists: at most %d jobs in the "
            "box of rock (none can be walked to)", rir.lists, rir.island_most);
        rt_check("walls_listed", rir.reinforce_most > 0, "at most %d walls to reinforce on a list (at most %d jobs)",
            rir.reinforce_most, rir.len_most);
    }
    if (t == RT_IR_AT + RT_IR_RUN)
    {
        const int done = rt_ir_reinforced();
        rt_value("corridor_reinforced", "%d", done);
        rt_check("walls_reinforced", done >= 4, "%d of the corridor's %d earth walls reinforced in %d turns", done,
            rir.walls, RT_IR_RUN);
        rt_done();
    }
}

/******************************************************************************/
/* lockA / lockB (a player's report 2026-12-16: "My Horned Reaper that lives on a separate locked area, is now guarding
   a guard Post with other creatures when I load the game"): a level-5 Horned Reaper in a 3x3 Lair shut in by rock and
   one locked door of his keeper's, east of the heart room; three Orcs guarding a Guard Post west of it. lockA: the Save
   button's save, then the quit's autosave; lockB loads it and watches him and the door from the loaded world's first
   turn on. The Assistant is off. */

#define RT_LK_AT 100
#define RT_LK_WATCH 1200

static struct {
    MapSlabCoord dx, dy;          /* the door's slab */
    MapSlabCoord x0, y0, x1, y1;  /* the Lair's slabs */
    GameTurn from;                /* watched from this turn */
    int looks, out;               /* turns looked, turns he stood outside the Lair */
    GameTurn first_out;
    MapSlabCoord out_x, out_y;
} rlk;

static TbBool rt_lk_layout(PlayerNumber h)
{
    MapSlabCoord hx, hy;
    if (!rt_heart_slab(h, &hx, &hy))
        return false;
    const int hroom = get_slabmap_block(hx, hy)->room_index;
    int n = 1;
    while ((n < 6) && (get_slabmap_block(hx + n, hy)->room_index == hroom))
        n++;
    rlk.dx = hx + n + 3;
    rlk.dy = hy;
    rlk.x0 = rlk.dx + 1;
    rlk.x1 = rlk.dx + 3;
    rlk.y0 = hy - 1;
    rlk.y1 = hy + 1;
    return true;
}

static void rt_lk_build(PlayerNumber h)
{
    const PlayerNumber neutral = game.neutral_player_num;
    if (!rt_lk_layout(h))
        return;
    const MapSlabCoord hy = rlk.dy;
    for (MapSlabCoord x = rlk.dx - 3; x < rlk.dx; x++)
    {
        rt_ir_slab(h, h, x, hy, SlbT_CLAIMED);
        rt_ir_slab(neutral, h, x, hy - 1, SlbT_ROCK);
        rt_ir_slab(neutral, h, x, hy + 1, SlbT_ROCK);
    }
    for (MapSlabCoord y = hy - 2; y <= hy + 2; y++)
        for (MapSlabCoord x = rlk.dx; x <= rlk.x1 + 1; x++)
        {
            const TbBool inside = (x >= rlk.x0) && (x <= rlk.x1) && (y >= rlk.y0) && (y <= rlk.y1);
            rt_ir_slab((inside || ((x == rlk.dx) && (y == hy))) ? h : neutral, h, x, y,
                (inside || ((x == rlk.dx) && (y == hy))) ? SlbT_CLAIMED : SlbT_ROCK);
        }
    const long lair = get_id(room_desc, "LAIR");
    int placed = 0;
    for (MapSlabCoord y = rlk.y0; (y <= rlk.y1) && (lair > 0); y++)
        for (MapSlabCoord x = rlk.x0; x <= rlk.x1; x++)
            if (!room_is_invalid(place_room(h, (RoomKind)lair, slab_subtile_center(x), slab_subtile_center(y))))
                placed++;
    script_place_door(h, 1, rlk.dx, rlk.dy, true, true);
    const struct Thing *doortng = get_door_for_position(slab_subtile_center(rlk.dx), slab_subtile_center(rlk.dy));
    struct Coord3d pos;
    pos.x.val = subtile_coord_center(slab_subtile_center(rlk.x0 + 1));
    pos.y.val = subtile_coord_center(slab_subtile_center(hy));
    pos.z.val = 0;
    struct Thing *reaper = create_creature(&pos, (ThingModel)get_id(creature_desc, "HORNY"), h);
    if (thing_exists(reaper))
        init_creature_level(reaper, 4);
    struct Room *gp = rt_room_beside_heart(h, "GUARD_POST", -1);
    int guards = 0;
    for (int k = 0; (k < 3) && !room_is_invalid(gp); k++)
    {
        pos.x.val = subtile_coord_center(gp->central_stl_x + (k - 1));
        pos.y.val = subtile_coord_center(gp->central_stl_y);
        struct Thing *orc = create_creature(&pos, (ThingModel)get_id(creature_desc, "ORC"), h);
        if (thing_exists(orc) && send_creature_to_job_for_player(orc, h, Job_GUARD))
            guards++;
    }
    game.map_changed_for_navigation = 1;
    SYNCLOG("Rule test: player %d: a Lair of %d slabs at (%d,%d)-(%d,%d) shut in by rock, its door at (%d,%d) %s; a Horned "
        "Reaper %d in it; a Guard Post %s with %d Orcs sent to guard", (int)h, placed, (int)rlk.x0, (int)rlk.y0, (int)rlk.x1,
        (int)rlk.y1, (int)rlk.dx, (int)rlk.dy, (thing_exists(doortng) && doortng->door.is_locked) ? "locked" : "NOT LOCKED",
        thing_exists(reaper) ? (int)reaper->index : -1, room_is_invalid(gp) ? "not made" : "made", guards);
}

/** Where the Reaper is, each turn from rlk.from (logged every 100 turns and when he is first seen out). */
static void rt_lk_watch(PlayerNumber h, const char *when)
{
    const struct Thing *reaper = rt_find_creature(h, "HORNY", 5);
    const GameTurn t = game.play_gameturn;
    if (!thing_exists(reaper))
    {
        if ((t % 100) == 0)
            SYNCLOG("Rule test: %s, turn %lu: no level-5 Horned Reaper of player %d", when, (unsigned long)t, (int)h);
        return;
    }
    const MapSlabCoord x = subtile_slab(reaper->mappos.x.stl.num), y = subtile_slab(reaper->mappos.y.stl.num);
    const TbBool in = (x >= rlk.x0) && (x <= rlk.x1) && (y >= rlk.y0) && (y <= rlk.y1);
    rlk.looks++;
    if (!in)
    {
        if (rlk.out == 0)
        {
            rlk.first_out = t;
            rlk.out_x = x;
            rlk.out_y = y;
        }
        rlk.out++;
    }
    if (((t % 100) == 0) || (!in && (rlk.out == 1)))
    {
        const struct Thing *doortng = get_door_for_position(slab_subtile_center(rlk.dx), slab_subtile_center(rlk.dy));
        const struct Room *room = get_room_thing_is_on(reaper);
        SYNCLOG("Rule test: %s, turn %lu: the Reaper %d at slab (%d,%d) %s the Lair, in room %s, state %s; the door %s",
            when, (unsigned long)t, (int)reaper->index, (int)x, (int)y, in ? "in" : "OUT OF", room_is_invalid(room) ? "none" :
            room_code_name(room->kind), creature_state_code_name(reaper->active_state), !thing_exists(doortng) ? "GONE" :
            (doortng->door.is_locked ? "locked" : "NOT LOCKED"));
    }
}

static void rt_lock_save_server(void)
{
    const PlayerNumber h = rt_human();
    if (h < 0)
        return;
    rt_save_h = h;
    const GameTurn t = game.play_gameturn;
    if (t == RT_LK_AT)
    {
        rt_lk_build(h);
        rlk.from = t + 1;
        return;
    }
    if ((t < RT_LK_AT) || (rlk.from == 0))
        return;
    rt_lk_watch(h, "before the quit");
    if ((rt_saved_turn != 0) && (t == rt_saved_turn + 300))
    {
        rt_check("stays_before_quit", (rlk.looks > 0) && (rlk.out == 0), "the Reaper was out of his Lair %d of %d turns "
            "before the quit (first at turn %lu, slab %d,%d)", rlk.out, rlk.looks, (unsigned long)rlk.first_out,
            (int)rlk.out_x, (int)rlk.out_y);
        rt_done(); /* (the runner quits the game now: the world's machine autosaves as it stops) */
    }
    if ((rt_saved_turn == 0) && (t > 4000))
    {
        rt_check("saved", false, "no save asked for by turn 4000 (KFX_BUILTIN_SAVETEST)");
        rt_done();
    }
}

static void rt_lock_load_server(void)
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
    const PlayerNumber h = PLAYER0;
    const GameTurn t = game.play_gameturn;
    if (rlk.from == 0)
    {
        rt_lk_layout(h);
        rlk.from = t;
        const struct Thing *doortng = get_door_for_position(slab_subtile_center(rlk.dx), slab_subtile_center(rlk.dy));
        const struct Thing *reaper = rt_find_creature(h, "HORNY", 5);
        const TbBool in = thing_exists(reaper) && (subtile_slab(reaper->mappos.x.stl.num) >= rlk.x0) &&
            (subtile_slab(reaper->mappos.x.stl.num) <= rlk.x1) && (subtile_slab(reaper->mappos.y.stl.num) >= rlk.y0) &&
            (subtile_slab(reaper->mappos.y.stl.num) <= rlk.y1);
        rt_check("loaded", true, "the save loaded; the loaded world's first turn here is %lu", (unsigned long)t);
        rt_check("in_lair_on_load", in, "on the loaded world's first turn the Reaper %s at slab (%d,%d); the Lair is "
            "(%d,%d)-(%d,%d)", thing_exists(reaper) ? "stands" : "is MISSING", thing_exists(reaper) ?
            (int)subtile_slab(reaper->mappos.x.stl.num) : -1, thing_exists(reaper) ? (int)subtile_slab(reaper->mappos.y.stl.num) :
            -1, (int)rlk.x0, (int)rlk.y0, (int)rlk.x1, (int)rlk.y1);
        rt_check("door_locked_on_load", thing_exists(doortng) && doortng->door.is_locked, "the door at (%d,%d) %s",
            (int)rlk.dx, (int)rlk.dy, !thing_exists(doortng) ? "is GONE" : (doortng->door.is_locked ? "is locked" :
            "is NOT LOCKED"));
    }
    rt_lk_watch(h, "after the load");
    if (t == rlk.from + RT_LK_WATCH)
    {
        rt_check("stays_after_load", (rlk.looks > 0) && (rlk.out == 0), "the Reaper was out of his Lair %d of %d turns "
            "after the load (first at turn %lu, slab %d,%d)", rlk.out, rlk.looks, (unsigned long)rlk.first_out,
            (int)rlk.out_x, (int)rlk.out_y);
        rt_done();
    }
}

/******************************************************************************/
/* The creature cap and the circles' raids (the user, 2026-12-16): every keeper's cap 50 with one portal, 2 more for each
   portal after the first, at most 999 (the world's Game Rules, typed on Create World); from the fourth circle each raid
   party (each Siege group) brings more heroes on top of its budget, none of them a Tunneller, Dwarf or Thief; in the
   ninth every hero is at level 100 and a Siege group brings 10 more. capcircle: the numbers, the player's cap and a
   raid in the fourth circle (KFX_WORLD_CIRCLETEST=breach=4@100); siege9: a Siege in the ninth (breach=9@100,
   KFX_WORLD_SIEGECAP=20: 3 groups of 20 heroes, 50 with the circle's). */

#define RCC_MAX RT_SIEGE_MAX

static struct {
    TbBool given, rules_checked, cap_checked;
    GameTurn land_turn;
    int seen;
    ThingIndex seen_idx[RCC_MAX];
    int32_t seen_made[RCC_MAX];
    int n;
    ThingIndex leader[RCC_MAX];
    ThingModel model[RCC_MAX];
    int level[RCC_MAX];
    int top[RCC_MAX];   /* the highest level its kind can have, at most 100 */
} rcc;

static TbBool rcc_new(const struct Thing *t)
{
    for (int i = 0; i < rcc.seen; i++)
        if ((rcc.seen_idx[i] == t->index) && (rcc.seen_made[i] == t->creation_turn))
            return false;
    if (rcc.seen < RCC_MAX)
    {
        rcc.seen_idx[rcc.seen] = t->index;
        rcc.seen_made[rcc.seen] = t->creation_turn;
        rcc.seen++;
    }
    return true;
}

/** Raid heroes for the player landing within 100 turns of the first: each with its party's leader. */
static void rcc_collect(PlayerNumber h, GameTurn from)
{
    const GameTurn now = game.play_gameturn;
    const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex i = list->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
    {
        struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        i = t->next_of_class;
        if ((now < from) || (world_raid_hero_target(t) != h) || !rcc_new(t))
            continue;
        if (rcc.land_turn == 0)
            rcc.land_turn = now;
        if ((now <= rcc.land_turn + 100) && (rcc.n < RCC_MAX))
        {
            const struct CreatureControl *cctrl = creature_control_get_from_thing(t);
            const struct Thing *lt = get_group_leader(t);
            rcc.leader[rcc.n] = thing_is_invalid(lt) ? t->index : lt->index;
            rcc.model[rcc.n] = t->model;
            rcc.level[rcc.n] = creature_control_invalid(cctrl) ? 1 : (int)cctrl->exp_level + 1;
            /* (a kind that grows up at 10 goes no higher: a Thief becomes a Knight) */
            rcc.top[rcc.n] = min(100, (int)creature_levels_count(t));
            rcc.n++;
        }
    }
}

/** The parties among the heroes seen: how many, the smallest, and the fewest of a party's heroes that are no Tunneller,
 *  Dwarf or Thief (the circle's extras are among those). */
static int rcc_parties(int *smallest, int *fewest_other)
{
    const ThingModel tun = (ThingModel)get_id(creature_desc, "TUNNELLER"), dwf = (ThingModel)get_id(creature_desc, "DWARFA"),
        thf = (ThingModel)get_id(creature_desc, "THIEF");
    ThingIndex leaders[RCC_MAX];
    int nl = 0;
    *smallest = 1 << 20;
    *fewest_other = 1 << 20;
    for (int k = 0; k < rcc.n; k++)
    {
        TbBool known = false;
        for (int j = 0; j < nl; j++)
            known = known || (leaders[j] == rcc.leader[k]);
        if (known)
            continue;
        leaders[nl++] = rcc.leader[k];
        int size = 0, other = 0;
        for (int j = 0; j < rcc.n; j++)
        {
            if (rcc.leader[j] != rcc.leader[k])
                continue;
            size++;
            other += ((rcc.model[j] != tun) && (rcc.model[j] != dwf) && (rcc.model[j] != thf)) ? 1 : 0;
        }
        *smallest = min(*smallest, size);
        *fewest_other = min(*fewest_other, other);
    }
    return nl;
}

static void rt_capcircle_server(void)
{
    const PlayerNumber h = rt_human();
    MapSlabCoord hx, hy;
    if ((h < 0) || !rt_heart_slab(h, &hx, &hy))
        return;
    const GameTurn now = game.play_gameturn;
    if (!rcc.rules_checked)
    {
        rcc.rules_checked = true;
        /* the world's numbers (the defaults: no Game Rules given) and the cap with portals (the user, 2026-12-17: start
           at 10, 2 more a portal after the first, until the cap of 50); with a cap of 999 typed, 999 at most */
        const int c1 = world_rules_creature_cap_with(1), c2 = world_rules_creature_cap_with(2),
            c10 = world_rules_creature_cap_with(10), c21 = world_rules_creature_cap_with(21),
            c22 = world_rules_creature_cap_with(22), cbig = world_rules_creature_cap_with(60000);
        struct WorldGameRules r999;
        memset(&r999, 0, sizeof(r999));
        world_game_rules_set_number(&r999, WgrN_CreatureCap, 999);
        const int m495 = world_rules_creature_cap_with_in(&r999, 495), m496 = world_rules_creature_cap_with_in(&r999, 496),
            mbig = world_rules_creature_cap_with_in(&r999, 60000);
        rt_check("cap_rule", (world_rules_creature_cap() == 50) && (world_rules_creatures_per_portal() == 2) && (c1 == 10) &&
            (c2 == 12) && (c10 == 28) && (c21 == 50) && (c22 == 50) && (cbig == 50) && (m495 == 998) && (m496 == 999) &&
            (mbig == 999), "cap %d, %d a portal; with 1, 2, 10, 21, 22 and 60,000 portals: %d, %d, %d, %d, %d, %d (10, 12, "
            "28, 50, 50, 50 wanted); a cap of 999 with 495, 496 and 60,000: %d, %d, %d (998, 999, 999 wanted)",
            world_rules_creature_cap(), world_rules_creatures_per_portal(), c1, c2, c10, c21, c22, cbig, m495, m496, mbig);
        /* typed numbers kept to their ranges, and through the server's command line (-worldrules) */
        struct WorldGameRules r, back, old;
        memset(&r, 0, sizeof(r));
        world_game_rules_set_number(&r, WgrN_CreatureCap, 5000);
        const int over = world_game_rules_number_in(&r, WgrN_CreatureCap);
        world_game_rules_set_number(&r, WgrN_CreatureCap, 0);
        const int under = world_game_rules_number_in(&r, WgrN_CreatureCap);
        world_game_rules_set_number(&r, WgrN_PerPortal, 0);
        const int none = world_game_rules_number_in(&r, WgrN_PerPortal);
        world_game_rules_set_number(&r, WgrN_CreatureCap, 120);
        world_game_rules_set_number(&r, WgrN_PerPortal, 999);
        char text[512];
        world_game_rules_to_text(&r, text, sizeof(text));
        const TbBool read = world_game_rules_from_text(text, &back);
        /* a rules text from a build before the numbers (88 bytes): the numbers' defaults */
        text[2 + 2 * 88] = '\0';
        const TbBool read_old = world_game_rules_from_text(text, &old);
        rt_check("cap_clamp", (over == 999) && (under == 1) && (none == 0) && read &&
            (world_game_rules_number_in(&back, WgrN_CreatureCap) == 120) &&
            (world_game_rules_number_in(&back, WgrN_PerPortal) == 999) && read_old &&
            (world_game_rules_number_in(&old, WgrN_CreatureCap) == 50) && (world_game_rules_number_in(&old, WgrN_PerPortal) == 2),
            "typed 5000, 0 and 0: %d, %d, %d (999, 1, 0 wanted); 120 and 999 through the command line: %d, %d; an older "
            "build's rules text: %d, %d (50, 2 wanted)", over, under, none, world_game_rules_number_in(&back, WgrN_CreatureCap),
            world_game_rules_number_in(&back, WgrN_PerPortal), world_game_rules_number_in(&old, WgrN_CreatureCap),
            world_game_rules_number_in(&old, WgrN_PerPortal));
    }
    if (!rcc.cap_checked && (now >= 600))
    {
        rcc.cap_checked = true;
        const int cap = rt_cap(h);
        /* every enemy keeper at most the Creature Cap too (it was 60) */
        int keepers = 0, over = 0, top = 0;
        for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
        {
            const struct Dungeon *kd = get_players_num_dungeon(p);
            if ((p == h) || !world_player_is_keeper(p) || dungeon_invalid(kd))
                continue;
            keepers++;
            top = max(top, (int)kd->max_creatures_attracted);
            over += ((int)kd->max_creatures_attracted > world_rules_creature_cap()) ? 1 : 0;
        }
        rt_check("human_cap", (cap >= 10) && (cap <= 50) && (((cap - 10) % 2) == 0) && (over == 0), "player %d's creature cap %d "
            "(10, and 2 more for each portal after the first, at most 50, wanted); %d enemy keepers, %d over the cap (the "
            "highest %d)", (int)h, cap, keepers, over, top);
    }
    if ((now == RT_RAID_GIVE) && !rcc.given)
    {
        rcc.given = true;
        SYNCLOG("Rule test: %d creatures given to player %d (circle %d)", rt_give(h, "ORC", 2, 3) + rt_give(h, "TROLL", 1, 3),
            (int)h, world_circles_breached(h));
    }
    rcc_collect(h, RT_RAID_GIVE);
    if ((rcc.land_turn != 0) && (now == rcc.land_turn + 101))
    {
        int smallest = 0, fewest_other = 0;
        const int parties = rcc_parties(&smallest, &fewest_other);
        rt_check("circle_raid", (world_circles_breached(h) == 4) && (parties >= 1) && (smallest >= 5) && (fewest_other >= 3),
            "circle %d: %d heroes in %d parties landed; the smallest party %d (2 bought + 3 wanted), the fewest heroes in a "
            "party that are no Tunneller, Dwarf or Thief %d (3 wanted)", world_circles_breached(h), rcc.n, parties, smallest,
            fewest_other);
        rt_done();
    }
    if ((rcc.land_turn == 0) && (now > RT_RAID_GIVE + RT_RAID_WAIT + 1000))
    {
        rt_check("circle_raid", false, "no raider for player %d by turn %lu", (int)h, (unsigned long)now);
        rt_done();
    }
}

static void rt_siege9_server(void)
{
    const PlayerNumber h = rt_human();
    MapSlabCoord hx, hy;
    if ((h < 0) || !rt_heart_slab(h, &hx, &hy))
        return;
    const GameTurn now = game.play_gameturn;
    if (!rcc.given && (now >= 200))
    {
        rcc.given = true;
        SYNCLOG("Rule test: %d creatures given to player %d", rt_give(h, "TROLL", 5, 6) + rt_give(h, "ORC", 5, 6), (int)h);
    }
    rcc_collect(h, RT_SIEGE_DAY);
    if ((rcc.land_turn != 0) && (now == rcc.land_turn + 101))
    {
        int smallest = 0, fewest_other = 0;
        const int groups = rcc_parties(&smallest, &fewest_other);
        int at100 = 0;
        for (int k = 0; k < rcc.n; k++)
            at100 += (rcc.level[k] == rcc.top[k]) ? 1 : 0;
        rt_check("siege9_size", (world_circles_breached(h) == 9) && (groups == 3) && (rcc.n == 50), "circle %d: %d heroes in "
            "%d groups (a creature cap of 20: 3 groups, 20 heroes and 10 more a group, 50, wanted)", world_circles_breached(h),
            rcc.n, groups);
        rt_check("siege9_level100", (rcc.n > 0) && (at100 == rcc.n), "%d of the Siege's %d heroes at level 100 (or their"
            " kind's top: a Thief's 10)", at100, rcc.n);
        rt_check("siege9_extras", fewest_other >= 10, "the fewest heroes in a group that are no Tunneller, Dwarf or Thief: %d"
            " (10 wanted)", fewest_other);
        rt_done();
    }
    if ((rcc.land_turn == 0) && (now > RT_SIEGE_DAY + RT_SIEGE_LIGHT))
    {
        rt_check("siege9_size", false, "no Siege for player %d by turn %lu", (int)h, (unsigned long)now);
        rt_done();
    }
}

/******************************************************************************/
/* Migrate (2026-12-16, the user: "there has to be a better way to handle the escorts staying at the new dungeon after a
   migration. If a migration is done within 40 slabs, the escorts move back to the old dungeon"): a move of 14 slabs
   (KFX_WORLD_MIGRATETEST on the world's machine: the old dungeon's Treasure Room, Library, Lair, Hatchery and Training
   Room south of the Heart with creatures in them and gold for their wages; the new home 14 slabs east with a Portal,
   and a Lair beside it unless the scenario is "migratenl"). After it, the creatures want the old rooms (they are
   refused them), and none works or keeps its lair in a room nearer the old home than the Heart; with the new home's
   Lair they make their lairs there, without one they wait by the Heart. */

#define RT_MG_AT 300        /* (KFX_WORLD_MIGRATETEST's turn, in run_rules.ps1) */
#define RT_MG_WATCH 2400    /* turns watched after the Heart is home */
static struct {
    GameTurn arrived;
    unsigned long refused0;
    int old_work, old_lair, samples;
    char who[160];
} rmg;

static void rt_migrate_server(void)
{
    const PlayerNumber h = rt_human();
    if (h < 0)
        return;
    const GameTurn t = game.play_gameturn;
    const TbBool nolair = (strcmp(rt_scen()->name, "migratenl") == 0);
    const struct Dungeon *dungeon = get_players_num_dungeon(h);
    const struct Thing *heart = get_player_soul_container(h);
    if (dungeon_invalid(dungeon) || !thing_exists(heart))
        return;
    if ((rmg.arrived == 0) && (t > RT_MG_AT) && (world_migrate_state(h) == WMig_None) && game.world_migration[h].moved)
    {
        rmg.arrived = t;
        rmg.refused0 = world_migrate_old_refusals();
        SYNCLOG("Rule test: the Soul Container of player %d is home at turn %lu", (int)h, (unsigned long)t);
    }
    if ((rmg.arrived == 0) && (t > RT_MG_AT + 4000))
    {
        rt_check("arrived", false, "the Soul Container of player %d isn't home by turn %lu", (int)h, (unsigned long)t);
        rt_done();
        return;
    }
    if ((rmg.arrived == 0) || (t < rmg.arrived + 100) || ((t % 10) != 0))
        return;
    /* every creature (not the Imps): the room it works in and its lair */
    int all = 0, near = 0, new_lair = 0, idle = 0;
    long i = dungeon->creatr_list_start;
    unsigned long guard = 0;
    while ((i != 0) && (guard++ < CREATURES_COUNT))
    {
        const struct Thing *thing = thing_get(i);
        const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        if (creature_control_invalid(cctrl))
            break;
        i = cctrl->players_next_creature_idx;
        if (thing_is_creature_digger(thing))
            continue;
        all++;
        const struct Room *work = (cctrl->work_room_id > 0) ? room_get(cctrl->work_room_id) : INVALID_ROOM;
        const struct Room *lair = (cctrl->lair_room_id > 0) ? room_get(cctrl->lair_room_id) : INVALID_ROOM;
        if (room_exists(work) && world_migrate_room_old(work))
        {
            if (rmg.old_work++ == 0)
                snprintf(rmg.who, sizeof(rmg.who), "%s works in old room %d (%s) at turn %lu", thing_model_name(thing),
                    (int)work->index, room_code_name(work->kind), (unsigned long)t);
        }
        if (room_exists(lair) && world_migrate_room_old(lair))
            rmg.old_lair++;
        else if (room_exists(lair))
            new_lair++;
        if (get_chessboard_distance(&thing->mappos, &heart->mappos) <= 12 * COORD_PER_SLB)
            near++;
        if (!room_exists(work))
            idle++;
    }
    rmg.samples++;
    if (t < rmg.arrived + RT_MG_WATCH)
        return;
    const unsigned long refused = world_migrate_old_refusals() - rmg.refused0;
    SYNCLOG("Rule test: %d creatures (not Imps): %d within 12 slabs of the Heart, %d with lairs in the new home, %d without "
        "work; %lu old rooms refused them since the Heart came home", all, near, new_lair, idle, refused);
    rt_check("arrived", true, "the Soul Container came home at turn %lu (moved 14 slabs east)", (unsigned long)rmg.arrived);
    rt_check("old_rooms_wanted", refused > 0, "the creatures were refused old rooms %lu times in %d turns (without the rule "
        "they would have gone back to them)", refused, RT_MG_WATCH);
    rt_check("no_old_rooms", rmg.old_work == 0, "%d times a creature was seen working in an old room in %d looks%s%s",
        rmg.old_work, rmg.samples, (rmg.old_work > 0) ? ": " : "", rmg.who);
    rt_check("no_old_lairs", rmg.old_lair == 0, "%d times a creature was seen with its lair in an old room", rmg.old_lair);
    if (!nolair)
        rt_check("lairs_new", (all > 0) && (new_lair > 0), "%d of %d creatures have their lairs in the new home's Lair", new_lair, all);
    else
        rt_check("wait_by_heart", (all > 0) && (near * 2 >= all) && (new_lair == 0), "%d of %d creatures wait within 12 slabs "
            "of the Heart, %d with lairs (the new home has no Lair)", near, all, new_lair);
    rt_done();
}

/******************************************************************************/
/* Computer Assist keeps Imprison and Flee (2026-12-17, a player's report: "looks like the Computer Assist disables it
   even if Imprison Automation is enabled in Options"; the user: "Make it so that Computer Assists do not disable
   Imprison and Flee Automation if they are enabled"). Computer Assist "Move Only" (the only kind with the computer's
   prison check); the keeper has no Prison, so the prison check
   (keepcompp.cfg Prison1: off below 2 prisoners' room) wants Imprison off; with the assist on for 1,500 turns, Imprison
   and Flee stay on. */

#define RT_AI_AT 200
#define RT_AI_WATCH 1500
static struct {
    unsigned long kept0;
    int samples, imprison_off, flee_off;
    GameTurn first_off;
} rai;

static void rt_assistimp_server(void)
{
    const PlayerNumber h = rt_human();
    if (h < 0)
        return;
    const GameTurn t = game.play_gameturn;
    struct PlayerInfo *player = get_player(h);
    struct Dungeon *dungeon = get_players_num_dungeon(h);
    if (dungeon_invalid(dungeon))
        return;
    if (t == RT_AI_AT)
    {
        set_creature_tendencies(player, CrTend_Imprison, true);
        set_creature_tendencies(player, CrTend_Flee, true);
        /* Move Only: of the four kinds the only one with the prison check (keepcompp.cfg computer9, Prison1) */
        set_autopilot_type(h, 4);
        if ((dungeon->computer_enabled & 0x01) == 0)
            toggle_computer_player(h);
        rai.kept0 = computer_prison_tendency_kept();
        SYNCLOG("Rule test: player %d: Imprison and Flee on, Computer Assist on (%d) at turn %lu", (int)h,
            (dungeon->computer_enabled & 0x01) != 0, (unsigned long)t);
        return;
    }
    if ((t <= RT_AI_AT) || ((t % 10) != 0))
        return;
    rai.samples++;
    if ((dungeon->creature_tendencies & CrTend_Imprison) == 0)
    {
        if (rai.imprison_off++ == 0)
            rai.first_off = t;
    }
    if ((dungeon->creature_tendencies & CrTend_Flee) == 0)
        rai.flee_off++;
    if (t < RT_AI_AT + RT_AI_WATCH)
        return;
    const unsigned long wanted = computer_prison_tendency_kept() - rai.kept0;
    SYNCLOG("Rule test: %d looks: Imprison off %d times (first at turn %lu), Flee off %d times; the computer wanted "
        "Imprison off %lu times", rai.samples, rai.imprison_off, (unsigned long)rai.first_off, rai.flee_off, wanted);
    rt_check("assist_on", (dungeon->computer_enabled & 0x01) != 0, "Computer Assist is on for player %d", (int)h);
    rt_check("assist_wanted_off", wanted > 0, "the computer's prison check wanted Imprison off %lu times (no Prison)", wanted);
    rt_check("imprison_kept", rai.imprison_off == 0, "Imprison was off in %d of %d looks", rai.imprison_off, rai.samples);
    rt_check("flee_kept", rai.flee_off == 0, "Flee was off in %d of %d looks", rai.flee_off, rai.samples);
    rt_done();
}

static const struct RtScenario rt_scenarios[] = {
    {"raids", rt_raids_server, rt_raids_client, NULL},
    {"assistimp", rt_assistimp_server, NULL, NULL},
    {"migrate", rt_migrate_server, NULL, NULL},
    {"migratenl", rt_migrate_server, NULL, NULL},
    {"siege", rt_siege_server, rt_siege_client, NULL},
    {"siegeretry", rt_siegeretry_server, NULL, NULL},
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
    {"curve", rt_curve_server, NULL, NULL},
    {"weapon", rt_weapon_server, NULL, NULL},
    {"batform", rt_batform_server, NULL, NULL},
    {"batretreat", rt_batretreat_server, NULL, NULL},
    {"batrebirth", rt_batrebirth_server, NULL, NULL},
    {"submerge", rt_submerge_server, NULL, NULL},
    {"keepsakes", rt_keepsakes_server, NULL, NULL},
    {"attune", rt_attune_server, NULL, NULL},
    {"torture", rt_torture_server, NULL, NULL},
    {"resurrect", rt_resurrect_server, NULL, NULL},
    {"bossraise", rt_bossraise_server, NULL, NULL},
    {"tunnelfall", rt_tunnelfall_server, NULL, NULL},
    {"growup", rt_growup_server, NULL, NULL},
    {"animlist", rt_animlist_server, NULL, NULL},
    {"impreach", rt_impreach_server, NULL, NULL},
    {"capcircle", rt_capcircle_server, NULL, NULL},
    {"siege9", rt_siege9_server, NULL, NULL},
    {"lockA", rt_lock_save_server, NULL, NULL},
    {"lockB", rt_lock_load_server, rt_load_client, NULL},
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
    if ((sc == NULL) || rt_finished || ((strcmp(sc->name, "save") != 0) && (strcmp(sc->name, "lockA") != 0)))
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
