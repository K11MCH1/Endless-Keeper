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
#include "compiler_compat.h"
#include "world_ping.h"
#include "bflib_datetm.h"
#include "thing_stats.h"
#include "thing_effects.h"
#include "thing_shots.h"
#include "thing_shots.h"
#include "thing_effects.h"
#include "world_undead.h"
#include "world_vault.h"
#include "world_forest.h"
#include "replay_rewind.h"
#include "room_entrance.h"
#include "thing_objects.h"
#include "light_data.h"
#include "sprite_recolour.h"
#include "scrcapt.h"
#include "custom_sprites.h"
#include "world_colours.h"
#include "frontmenu_ingame_tabs.h"
#include "frontmenu_ingame_map.h"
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
#include "config_cubes.h"
#include "config_trapdoor.h"
#include "config_crtrstates.h"
#include "config_objects.h"
#include "config_effects.h"
#include "creature_control.h"
#include "magic_powers.h"
#include "power_specials.h"
#include "creature_jobs.h"
#include "creature_states.h"
#include "creature_states_combt.h"
#include "dungeon_data.h"
#include "player_computer.h"
#include "keeperfx.hpp"
#include "game_legacy.h"
#include "map_blocks.h"
#include "map_data.h"
#include "power_hand.h"
#include "power_process.h"
#include "map_events.h"
#include "net_game.h"
#include "net_main.h"
#include "world_debug_menu.h"
#include "frontmenu_ingame_evnt.h"
#include "net_state.h"
#include "net_playout.h"
#include "packets.h"
#include "player_data.h"
#include "player_instances.h"
#include "player_utils.h"
#include "room_data.h"
#include "ariadne.h"
#include "ariadne_update.h"
#include "bflib_math.h"
#include "world_migrate.h"
#include "bflib_planar.h"
#include "slab_data.h"
#include "thing_creature.h"
#include "thing_corpses.h"
#include "world_fill.h"
#include "thing_data.h"
#include "thing_list.h"
#include "thing_doors.h"
#include "thing_navigate.h"
#include "thing_physics.h"
#include "map_columns.h"
#include "builtin_server.h"
#include <SDL3/SDL_timer.h>
#include "world_boss.h"
#include "world_truce.h"
#include "world_consecrate.h"
#include "world_daynight.h"
#include "world_game_menu.h"
#include "world_info_shade.h"
#include "kfx/renderer/RendererManager.h"
#include "kfx/renderer/RendererCosts.h"
#include "ui_edit.h"
#include "ui_safe_area.h"
#include "world_touch.h"
#include "config_keeperfx.h"
#include "front_input.h"
#include "roomspace.h"
#include "roomspace_input.h"
#include "world_touch.h"
#include "ui_safe_area.h"
#include "config_keeperfx.h"
#include "bflib_keybrd.h"
#include "bflib_mouse.h"
#include "bflib_guibtns.h"
#include "gui_frontmenu.h"
#include "gui_parchment.h"
#include "frontend.h"
#include "bflib_video.h"
#include "world_gen.h"
#include "world_options.h"
#include "world_outpost.h"
#include "world_setpiece.h"
#include "world_setpiece_script.h"
#include "custom_sprites.h"
#include "world_grade.h"
#include "world_misdeeds.h"
#include "world_champion.h"
#include "world_ice.h"
#include "tasks_list.h"
#include "world_assist.h"
#include "world_keeper_ai.h"
#include "world_pentagram_hooks.h"
#include "world_expedition.h"
#include "world_pages.h"
#include "world_pentagram.h"
#include "world_progress.h"
#include "world_siegecamp.h"
#include "world_alarm.h"
#include "world_siege_roles.h"
#include "local_camera.h"
#include "world_stream.h"
#include "world_consecrate.h"
#include "config_strings.h"
#include "world_game_rules.h"
#include "dm_lobby.h"
#include "world_dm_arena.h"
#include "world_creature_window.h"
#include "world_imp_heal.h"
#include "engine_camera.h"
#include "world_keeper_panel.h"
#include "world_trade.h"
#include "world_circles.h"
#include "creature_groups.h"
#include "world_progress.h"
#include "world_threat.h"
#include "creature_weapon.h"
#include "creature_batform.h"
#include "creature_submerge.h"
#include "creature_shadow.h"
#include "config_crtrmodel.h"
#include "creature_graphics.h"
#include "engine_render.h"
#include "engine_redraw.h"
#include "creature_instances.h"
#include "world_intimidate.h"
#include "world_wild.h"
#include "creature_fire_troll.h"
#include "engine_arrays.h"
#include "forest_elf_trap.h"
#include "creature_states_prisn.h"
#include "creature_states_tortr.h"
#include "world_workshop.h"
#include "world_keepsake.h"
#include "spdigger_stack.h"
#include "creature_instances.h"
#include "config_magic.h"
#include "room_list.h"
#include "world_resurrect.h"
#include "world_torture.h"
#include "world_risen.h"
#include "power_specials.h"
#include "creature_states_hero.h"
#include "room_util.h"
#include "creature_states_lair.h"
#include "thing_traps.h"
#include "creature_states_combt.h"
#include "config_effects.h"
#include "sound_manager.h"
#include "room_graveyard.h"
#include "creature_states_spdig.h"
#include "world_crowns.h"
#include "creature_states_scavn.h"
#include "world_level_window.h"
#include "world_seek.h"
#include "world_social.h"
#include "player_profile.h"
#include "player_card.h"
#include "online_client.h"
#include "world_net.h"
#include "world_caretaker.h"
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
static void KFX_PRINTF_FORMAT(3, 4) rt_check(const char *check, TbBool pass, const char *fmt, ...)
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
static void KFX_PRINTF_FORMAT(2, 3) rt_value(const char *name, const char *fmt, ...)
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
/* Sample the coastlines on the seed used to tune the Archipelago preset.
 * Count transitions as well as water so one large sea cannot pass. */
static void rt_archipelago_server(void)
{
    if (game.play_gameturn != 400)
        return;
    struct WgWorld *w = world_generator();
    const struct WgOptions *o = wg_options(w);
    rt_check("preset", wg_world_seed(w) == 55223557 && wg_value(o, WoSingle) == WgB_FloodedOcean + 1 &&
        wg_value(o, WoSize) == 25 && wg_value(o, WoIslands) == 50 && wg_value(o, WoOcean) == 500,
        "seed %s, biome %d, size %d, islands %d, oceans %d", world_seed_text(), wg_value(o, WoSingle),
        wg_value(o, WoSize), wg_value(o, WoIslands), wg_value(o, WoOcean));
    int crossings = 0, water = 0, samples = 0;
    for (int y = -592; y <= 608; y += 100)
    {
        int last = -1;
        for (int x = -592; x <= 608; x += 8)
        {
            const int wet = wg_terrain_at(w, x, y) == WgS_Water;
            if (last >= 0 && wet != last)
                crossings++;
            water += wet;
            samples++;
            last = wet;
        }
    }
    rt_check("coasts", crossings >= 250 && water * 2 > samples && water * 4 < samples * 3,
        "%d coast crossings, %d of %d samples are water", crossings, water, samples);
    rt_done();
}

/* Check actual map exploration for every player, independently of
 * the lobby preview, player colour and current camera position. */
static void rt_dm_exploration(void)
{
    const struct DmArena *a = dm_current_arena();
    if (!a) return;
    const TbBool show = dm_resources_shown(&dm_room.rules);
    int portals = 0, hidden = 0, deposits = 0, fogged = 0;
    for (int y = 0; y < a->side; ++y)
        for (int x = 0; x < a->side; ++x) {
            MapSlabCoord sx, sy;
            if (!world_engine_slab(8+a->left+x,8+a->top+y,&sx,&sy)) continue;
            const SlabKind k = get_slabmap_block(sx,sy)->kind;
            if (k != SlbT_ENTRANCE && k != SlbT_GOLD && k != SlbT_DENSEGOLD && k != SlbT_GEMS) continue;
            for (int i = 0; i < dm_room.roster.count; ++i) {
                const TbBool seen = subtile_revealed(slab_subtile_center(sx),slab_subtile_center(sy),dm_player(i));
                if (k == SlbT_ENTRANCE) { ++portals; hidden += !seen; }
                else { ++deposits; fogged += !seen; }
            }
        }
    rt_check("reveal",show == dm_resources_shown(NULL) && portals && (show ? !hidden && !fogged :
        hidden && (!deposits || fogged)), "show %d: fog covers %d/%d portal and %d/%d valuable slabs across all seats",
        show,hidden,portals,fogged,deposits);
}

/* Inspect the running game after the loading barrier and Heart animation. */
/* A host or guest who used cheats in another mode must have no extra
   permissions here. Probe the live permission check, then restore the prefs. */
static void rt_dm_cheats(void)
{
    struct UserState *host = get_user_state(SERVER_ID);
    const uint32_t saved = host->prefs[UPref_Cheats];
    host->prefs[UPref_Cheats] = 1;
    int allowed = user_cheats_allowed(SERVER_ID);
    int humans = 0;
    for (int i = 0; i < dm_room.roster.count; ++i) {
        if (dm_room.roster.member[i].bot) continue;
        const PlayerNumber p = dm_player(i);
        const NetUserId user = get_player_primary_user(get_player(p));
        if (user < 0 || user >= MAX_NET_USERS) continue;
        struct UserState *state = get_user_state(user);
        const uint32_t pref = state->prefs[UPref_Cheats];
        state->prefs[UPref_Cheats] = 1;
        allowed += user_cheats_allowed(user) || world_debug_player_sees_all(p);
        state->prefs[UPref_Cheats] = pref;
        ++humans;
    }
    host->prefs[UPref_Cheats] = saved;
    rt_check("cheats",humans && !allowed,"server and human seats (%d), %d grants with cheats requested",humans,allowed);
    if (!netstate_dedicated()) {
        lbKeyOn[KC_F9] = 1;
        world_debug_menu_inputs();
        lbKeyOn[KC_F9] = 0;
        rt_check("fogkey",!world_debug_fog_off,"F9 leaves fog enabled");
    }
}

/* Run the mining calculation on private slabs so the test also exercises the
 * last-hit remainder. Gems give a per-hit amount and keep their health. */
static long rt_dm_yield(const struct Thing *imp, SlabKind kind)
{
    struct SlabMap slab = {.kind = kind, .owner = game.neutral_player_num};
    slab.health = game.block_health[get_slab_kind_stats(kind)->block_health_index];
    const long damage = calculate_damage_did_to_slab_with_single_hit(imp,&slab);
    if (damage <= 0 || slab.health <= 0 || slab.health > 1000) return -1;
    const TbBool renewable = slab_kind_is_indestructible(kind);
    long total = 0;
    do {
        if (!renewable) slab.health -= damage;
        total += world_rules_gold(imp->owner,calculate_gold_digged_out_of_slab_with_single_hit(damage,&slab));
    } while (!renewable && slab.health > 0);
    return total;
}

static TbBool rt_dm_research(const struct Dungeon *d, TbBool classic)
{
    if (!classic) {
        for (int j = 0; j < d->research_num; ++j)
            if (!world_dm_research_info(&d->research[j])) return false;
        return true;
    }
    const struct Dungeon *first = get_dungeon(dm_player(0));
    if (!d->research_num || d->research_num != first->research_num ||
        memcmp(d->research,first->research,d->research_num * sizeof(d->research[0]))) return false;
    TbBool training = false;
    for (int j = 0; j < d->research_num; ++j) {
        const struct ResearchVal *entry = &d->research[j];
        if (entry->rtyp == RsCat_Trap || entry->rtyp == RsCat_Door) return false;
        if (entry->rtyp == RsCat_Room && entry->rkind == RoK_TRAINING && entry->req_amount == 1000)
            training = true;
    }
    const int alarm = get_id(trap_desc,"ALARM"), wood = get_id(door_desc,"WOOD");
    return training && d->research[0].rtyp == RsCat_Power && d->research[0].rkind == PwrK_HAND &&
        d->research[0].req_amount == 250 && alarm > 0 && wood > 0 &&
        !!(d->mnfct_info.trap_build_flags[alarm] & MnfBldF_Manufacturable) ==
            !!world_rules_item_on(world_game_rules_item_find(WgrI_Trap,"ALARM")) &&
        !!(d->mnfct_info.door_build_flags[wood] & MnfBldF_Manufacturable) ==
            !!world_rules_item_on(world_game_rules_item_find(WgrI_Door,"WOOD"));
}

static void rt_deathmatch_server(void)
{
    static long damaged_health;
    static int round;
    const char *mode = getenv("KFX_DM_REPORT_TEST");
    const TbBool report = mode && !round;
    if (report && game.play_gameturn == 110 && !strcmp(mode,"leave")) {
        gui_quit_game(NULL);
        ++round;
        return;
    }
    if (report && game.play_gameturn >= 110) {
        /* Exercise the real elimination, last-team, event and report paths. */
        if (!strcmp(mode,"touch") || !strcmp(mode,"early")) {
            set_player_as_lost_level(get_player(dm_player(0)));
            if (!strcmp(mode,"early") && game.play_gameturn < 720) return;
            for (int i = 1; i < dm_room.roster.count; ++i)
                if (dm_room.roster.member[i].bot) set_player_as_lost_level(get_player(dm_player(i)));
        } else {
            for (int i = 1; i < dm_room.roster.count; ++i)
                if (dm_room.roster.member[i].team != dm_room.roster.member[0].team)
                    set_player_as_lost_level(get_player(dm_player(i)));
        }
        ++round;
        return;
    }
    // AI keepers can spend gold on the very first playable turn. Remote humans
    // take their seats later, when the loading barrier opens.
    if (game.play_gameturn == 0 || game.play_gameturn == 3) {
        const TbBool bots = game.play_gameturn == 0;
        const struct DmRoster *roster = &dm_room.roster;
        const struct WgOptions *settings = &dm_room.rules.generation;
        int correct = 0, checked = 0;
        for (int i = 0; i < roster->count; ++i) {
            if (!!roster->member[i].bot != bots) continue;
            ++checked;
            const int multiplier = bots && !dm_rules_classic(&dm_room.rules) ? 2 : 1;
            const int gold = dm_start_resource(settings,WoMoney,0) * multiplier;
            const int imps = dm_start_resource(settings,WoImps,0) * multiplier;
            const struct Dungeon *d = get_dungeon(dm_player(i));
            if (d->total_money_owned == gold && d->num_active_diggers == imps) ++correct;
            else SYNCLOG("Deathmatch test: seat %d has %ld gold and %d workers, expected %d and %d",
                i,(long)d->total_money_owned,(int)d->num_active_diggers,gold,imps);
        }
        if (checked) rt_check(bots ? "ai_resources" : "resources",correct == checked,
            "%d of %d correct starting gold and workers",correct,checked);
    }
    if (game.play_gameturn == 25) {
        if (!netstate_dedicated()) set_menu_mode(GMnu_QUERY);
        struct Thing *heart = find_players_dungeon_heart(dm_player(0));
        if (thing_exists(heart)) {
            heart->health -= 200;
            heart->last_turn_damaged = game.play_gameturn;
            damaged_health = heart->health;
        }
    }
    if (game.play_gameturn != 100) return;
    rt_dm_cheats();
    const struct DmRoster *r = &dm_room.roster;
    int hearts = 0, factions = 0, errors = 0, seated = 0, workers = 0, portals = 0;
    const TbBool classic = dm_rules_classic(&dm_room.rules);
    int limits = 0, queues = 0;
    for (int i = 0; i < r->count; ++i) {
        const PlayerNumber p = dm_player(i);
        const struct Thing *heart = find_players_dungeon_heart(p);
        if (thing_exists(heart)) {
            int64_t x, y;
            world_slab_to_world(subtile_slab(heart->mappos.x.stl.num),subtile_slab(heart->mappos.y.stl.num),&x,&y);
            if (x == 8 + WG_CHUNK * dm_room.arena.seats[i].cx &&
                y == 8 + WG_CHUNK * dm_room.arena.seats[i].cy && heart->owner == p) ++hearts;
            const MapSlabCoord hx = subtile_slab(heart->mappos.x.stl.num), hy = subtile_slab(heart->mappos.y.stl.num);
            for (int dir = -1; dir <= 1; dir += 2) {
                const struct SlabMap *slb = get_slabmap_block(hx+dir*6,hy);
                if (slb->kind == SlbT_ENTRANCE && room_exists(room_get(slb->room_index))) {
                    ++portals;
                    break;
                }
            }
        }
        const struct Dungeon *d = get_dungeon(p);
        if (d->max_creatures_attracted == (classic ? 200 : 30)) ++limits;
        if (rt_dm_research(d,classic)) ++queues;
        const ThingModel worker = get_players_special_digger_model(p);
        if (worker > 0 && d->num_active_diggers && d->owned_creatures_of_model[worker]) ++workers;
        else SYNCLOG("Deathmatch test: seat %d, player %d missing worker %d",i,(int)p,(int)worker);
        if (!!world_undead_player(p) == (r->member[i].faction == WgrF_Undead)) ++factions;
        if (r->member[i].progress == 100 &&
            (get_player_primary_user(get_player(p)) >= 0) == !r->member[i].bot) ++seated;
        for (int j = 0; j < i; ++j)
            if (!!players_are_mutual_allies(p,dm_player(j)) != (r->member[i].team == r->member[j].team)) ++errors;
    }
    rt_check("roster",dm_room.active && r->count >= 2 && r->count == dm_live_realms() &&
        !dm_room.loading && seated == r->count,"%d of %d players loaded in assigned roles",seated,r->count);
    rt_check("workers",workers == r->count,"%d of %d dungeons with active diggers",workers,r->count);
    rt_check("starts",hearts == r->count,"%d of %d Hearts in chosen dungeons",hearts,r->count);
    rt_check("portals",portals == r->count,"%d of %d starts with portals",portals,r->count);
    const struct DmArena *a = dm_current_arena();
    int border = 0;
    if (a) {
        const int l = 8+a->left, t = 8+a->top;
        for (int i = 0; i < a->side; ++i) {
            const int xs[] = {l,l+a->side-1,l+i,l+i}, ys[] = {t+i,t+i,t,t+a->side-1};
            for (int e = 0; e < 4; ++e) {
                MapSlabCoord sx, sy;
                if (world_engine_slab(xs[e],ys[e],&sx,&sy) && get_slabmap_block(sx,sy)->kind == SlbT_ROCK) ++border;
            }
        }
        for (int corner = 0; corner <= 1; ++corner) {
            MapSlabCoord sx, sy;
            long ox, oy;
            int64_t wx, wy;
            world_parchment_centre_on(corner ? 10000 : -10000,corner ? 10000 : -10000);
            world_parchment_view(320,240,8,&sx,&sy,&ox,&oy);
            world_slab_to_world(sx,sy,&wx,&wy);
            rt_check(corner ? "lower_right" : "upper_left",
                wx == l+corner*(a->side-40) && wy == t+corner*(a->side-30) && !ox && !oy,
                "map origin %ld,%ld",(long)wx,(long)wy);
        }
        world_parchment_centre_on(8,8);
        MapCoord px, py;
        MapSlabCoord left, top;
        set_view_position(&px,&py,0,INT32_MAX);
        rt_check("camera",world_engine_slab(l,t,&left,&top) && coord_slab(px) == left &&
            coord_slab(py) == top+a->side-1,"camera stops at the arena edges");
    }
    rt_check("bounds",a && border == 4*a->side,"%d rock edge checks",border);
    rt_check("circles",!world_endless_active() && world_circle_at_world(10000,10000) == 1 &&
        world_circle_of_distance(10000) == 1,"no Endless progression");
    rt_check("factions",factions == r->count,"%d of %d factions",factions,r->count);
    rt_check("teams",errors == 0,"%d incorrect alliances",errors);
    const TbBool fire = dm_general_on(&dm_room.rules,DmFriendlyFire);
    const TbBool assist = dm_general_on(&dm_room.rules,DmAllowAssist);
    int damage_errors = 0;
    for (int i = 1; i < r->count; ++i) {
        const struct Thing *heart = find_players_dungeon_heart(dm_player(i));
        const TbBool protect = !fire && r->member[i].team == r->member[0].team;
        if (world_truce_no_harm(heart,1,dm_player(0)) != protect ||
            world_truce_spares_shot(heart,dm_player(0)) != protect ||
            world_truce_area_spares(heart,dm_player(0)) != protect) ++damage_errors;
    }
    if (!netstate_dedicated()) {
        unsigned shown = 0;
        for (int k = 0; k < r->count; ++k) {
            const int p = world_info_panel_player(k), i = dm_seat(p);
            if (i < 0) continue;
            uint8_t expected[3], actual[3];
            dm_colour_rgb(r->member[i].colour,dm_shade(i),expected);
            if (world_display_colour_rgb(p,actual,actual+1,actual+2) && !memcmp(expected,actual,3))
                shown |= 1u << i;
        }
        rt_check("query",shown == (1u << r->count)-1,"matching keeper colours, seat mask %x",shown);
    }
    rt_dm_exploration();
    const PlayerNumber host = dm_player(0);
    const struct Thing *home = find_players_dungeon_heart(host);
    int hidden_hearts = 0, known_hearts = 0, revealed_hearts = 0;
    for (int i = 1; i < r->count && thing_exists(home); ++i) {
        const PlayerNumber observer = dm_player(i);
        if (!r->member[i].bot || thing_revealed(home, observer)) continue;
        ++hidden_hearts;
        if (thing_exists(world_keeper_ai_known_heart(observer,host))) ++known_hearts;
        struct Map *tile = get_map_block_at(home->mappos.x.stl.num,home->mappos.y.stl.num);
        const struct Map saved = *tile;
        reveal_map_block(tile,observer);
        if (world_keeper_ai_known_heart(observer,host) == home) ++revealed_hearts;
        *tile = saved;
    }
    rt_check("fog",known_hearts == (classic ? 0 : hidden_hearts) && revealed_hearts == hidden_hearts,
        "%d of %d AI see host Heart through fog, %d after discovery",known_hearts,hidden_hearts,revealed_hearts);
    // From turn 25 to 100 KeeperFX heals nine times. Endless is still on cooldown.
    const long healed = thing_exists(home) ? home->health - damaged_health : -1;
    rt_check("healing",healed == (classic ? 36 : 0),"Heart recovered %ld health",healed);
    rt_check("limit",limits == r->count,"%d of %d keeper limits",limits,r->count);
    rt_check("research",queues == r->count,"%d of %d research queues",queues,r->count);
    rt_check("training",world_rules_train_xp(host,100) == (classic ? 100 : 1000),
        "100 base training XP gives %ld",world_rules_train_xp(host,100));
    struct Thing *imp = thing_get(get_dungeon(host)->digger_list_start);
    struct CreatureControl *ctrl = creature_control_get_from_thing(imp);
    if (!creature_control_invalid(ctrl)) {
        const long before = ctrl->exp_points;
        world_imp_mined_gold_for(imp,1);
        rt_check("mining",classic ? ctrl->exp_points == before && !world_imp_heal_applies(imp) : ctrl->exp_points > before,
            "classic %d, mining XP %ld -> %ld",classic,before,(long)ctrl->exp_points);
    } else rt_check("mining",false,"missing digger");
    if (classic && !netstate_dedicated()) {
        rt_check("classic_ui",world_test_classic_windows_closed() &&
            !object_is_clickable_by_player(find_players_dungeon_heart(host),host),
            "room and Heart actions stay closed");
    }
    rt_check("training_cap",!classic || world_creature_level_cap(host) == CREATURE_MAX_LEVEL,
        "classic %d, training cap %d",classic,world_creature_level_cap(host));
    rt_check("ruleset",classic == dm_classic_active() && classic != world_leveling_on(host,0) &&
        classic != world_leveling_on(host,1) && classic != world_workshop_room_rules(host) &&
        (netstate_dedicated() || classic != world_creature_window_used()),
        "classic %d, library %d, workshop %d, creature window %d, unlimited gold %d",classic,
        world_leveling_on(host,0),world_workshop_room_rules(host),world_creature_window_used(),world_rules_gold_unlimited(host));
    if (thing_exists(imp)) {
        const long seam = rt_dm_yield(imp,SlbT_GOLD), dense = rt_dm_yield(imp,SlbT_DENSEGOLD);
        const long gems = rt_dm_yield(imp,SlbT_GEMS);
        rt_check("dm_gold",!world_rules_gold_unlimited(host) && seam == 1024 && dense == 3072 && gems == 8 &&
            slab_kind_is_indestructible(SlbT_GEMS) && get_slab_kind_stats(SlbT_GEMS)->gold_held == 174,
            "classic %d, finite seams %d, gold %ld, dense %ld, gems per hit %ld",classic,
            !world_rules_gold_unlimited(host),seam,dense,gems);
        struct Thing *pile = create_gold_pile(&imp->mappos,game.neutral_player_num,237);
        const long initial = thing_exists(pile) ? pile->valuable.gold_stored : 0;
        const long combined = thing_exists(pile) && add_gold_to_pile(pile,331) ? pile->valuable.gold_stored : 0;
        rt_check("dm_pile",initial == 237 && combined == 568 && gold_object_typical_value(pile) == 200 &&
            game.conf.rules[game.neutral_player_num].gameplay.gold_pile_maximum == 1024,
            "dropped %ld, after adding 331 got %ld",initial,combined);
        if (thing_exists(pile)) delete_thing_structure(pile,0);
    }
    rt_check("friendly_fire",world_friendly_fire() == fire && !damage_errors,
        "friendly fire %d, %d damage policy errors",(int)fire,damage_errors);
    rt_check("assist",computer_assistant_allowed() == assist,"allow computer assist %d",(int)assist);
    if (!report) rt_done();
}

/* Exercise a real Create World draft, including generation fields past the
 * old command line limit and a non-default Circle 1 boundary. */
static void rt_customworld_server(void)
{
    if (game.play_gameturn != 400) return;
    const struct WgOptions *o=wg_options(world_generator());
    const int first=world_circle_at_world(132,8), second=world_circle_at_world(133,8);
    rt_check("width",first==1 && second==2 && world_circle_at_world(508,8)==3,
        "Circles at distances 124, 125, 500: %d %d %d",first,second,world_circle_at_world(508,8));
    const int start=wg_value(o,WoFirst), end=wg_value(o,WoLast);
    rt_check("range",wg_value(o,WoGemMode) && start==2 && end==2 && wg_value(o,WoGold)==100,
        "Custom %d-%d, gold %d",start,end,wg_value(o,WoGold));
    struct WgWorld *w=wg_world_custom(2,WG_GENERATOR_LATEST,o);
    const int xy[][2]={{-68,-59},{249,107},{-1434,422}};
    int gems=0;
    for (int i=0;w && i<3;i++) {
        struct WgChunk chunk;
        int x=xy[i][0],y=xy[i][1];
        if (!wg_generate_chunk(w,(int)floor(x/16.0),(int)floor(y/16.0),&chunk) &&
            chunk.slabs[(y&15)*16+(x&15)]==WgS_Gems) gems|=1<<i;
    }
    wg_world_destroy(w);
    rt_check("deposits",gems==2,"seed 2, only the middle site has Gems: mask %d",gems);
    const struct Dungeon *d=get_players_num_dungeon(rt_human());
    rt_check("start",!dungeon_invalid(d) && d->total_money_owned==23000,"gold %ld",
        dungeon_invalid(d) ? -1L : (long)d->total_money_owned);
    const struct WgOptions expected=*o;
    uint8_t buf[1+sizeof(struct WorldGameRules)+sizeof(game.world_player_faction)];
    size_t n=world_game_rules_save_size();
    world_game_rules_save(buf);
    world_game_rules_reset();
    rt_check("saved",n && world_game_rules_load(buf,n) && !memcmp(&expected,world_generation_options(),sizeof(expected)),
        "generation options saved in %u bytes",(unsigned)n);
    rt_done();
}

/* Seed 2 has a two-slab deposit straddling the Circle 3/4 boundary. Check
 * both the unloaded terrain preview and the slabs actually put on the map. */
static void rt_gemcircles_server(void)
{
    if (game.play_gameturn != 400)
        return;
    static const struct { int x, y, circle; } sites[] = {
        {-68, -59, 1}, {249, 107, 2}, {-1433, 422, 3}, {-1434, 422, 4}, {-1833, 1723, 5}
    };
    for (int i = 0; i < 5; i++)
    {
        const int wx = sites[i].x, wy = sites[i].y;
        MapSlabCoord x = 0, y = 0;
        uint8_t preview = 0, owned = 0;
        const TbBool read = world_engine_slab_unloaded(wx, wy, &x, &y) &&
            world_read_slab_box(x, y, x, y, &preview, &owned, rt_human());
        world_load_chunks_round_world(wx, wy, 0);
        const int kind = world_engine_slab(wx, wy, &x, &y) ? get_slabmap_block(x, y)->kind : -1;
        const int circle = world_circle_at_world(wx, wy);
        const int want = sites[i].circle < 4 ? SlbT_EARTH : SlbT_GEMS;
        char check[16];
        snprintf(check, sizeof(check), "circle%d", sites[i].circle);
        rt_check(check, circle == sites[i].circle && read && preview == want && kind == want,
            "(%d,%d) circle %d, preview %d, loaded %d, expected %d", wx, wy, circle, preview, kind, want);
    }
    int keepers = 0, gems = 0;
    for (PlayerNumber p = 0; p < PLAYERS_COUNT && p < PLAYERS_MAX; p++)
    {
        struct WorldKeeperInfo info;
        MapSlabCoord hx, hy;
        if (!world_keeper_of_player(p, &info) || !info.set_up || !info.active || !rt_heart_slab(p, &hx, &hy) ||
            world_circle_at_engine_slab(hx, hy) >= 4)
            continue;
        keepers++;
        for (int dy = -20; dy <= 20; dy++)
            for (int dx = -20; dx <= 20; dx++)
                if (dx * dx + dy * dy <= 400 && world_slab_loaded(hx + dx, hy + dy) &&
                    get_slabmap_block(hx + dx, hy + dy)->kind == SlbT_GEMS &&
                    world_circle_at_engine_slab(hx + dx, hy + dy) < 4)
                    gems++;
    }
    rt_check("keeper", keepers > 0 && !gems, "%d awake keepers, %d inner Gem slabs", keepers, gems);
    rt_done();
}

/* the biome grading on the player's game: the biome its server finds under the player's view (the player's game knows
   no seed: its own generator would give another world's biomes, audit 2026-12-09 13-1) */

#define RT_BIOME_AT 400

static void rt_biome_server(void)
{
    const PlayerNumber h = rt_human();
    if ((h < 0) || (game.play_gameturn != RT_BIOME_AT))
        return;
    if (strcmp(rt_scen()->name, "biome9") == 0)
        rt_check("capacity", PLAYERS_COUNT == STOCK_PLAYERS_COUNT, "%d player slots", PLAYERS_COUNT);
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

/* Cast Fill down a one-slab tunnel, both over a pile of bodies and just
 * before another body lands. Check the floor and the actual bodies afterwards. */
static void rt_fillcorpses_server(void)
{
    static ThingIndex bodies[3];
    const GameTurn t = game.play_gameturn;
    const PlayerNumber p = rt_human();
    MapSlabCoord x, y;
    if (p < 0 || (t != 120 && t != 155 && t != 170) || !rt_heart_slab(p, &x, &y))
        return;
    x += 7;
    y += 6;
    struct Coord3d pos;
    pos.x.val = subtile_coord_center(slab_subtile_center(x));
    pos.y.val = subtile_coord_center(slab_subtile_center(y));
    pos.z.val = 0;
    const ThingModel orc = get_id(creature_desc, "ORC");
    if (t == 120)
    {
        for (int dx = -1; dx <= 5; dx++)
        {
            rt_slab(p, x + dx, y, SlbT_CLAIMED);
            for (int dy = -1; dy <= 1; dy += 2)
                place_slab_type_on_map(SlbT_EARTH, slab_subtile_center(x + dx), slab_subtile_center(y + dy),
                    game.neutral_player_num, 0);
        }
        const RoomKind kind = world_fill_room_kind();
        bodies[0] = create_dead_creature(&pos, orc, DCrSt_Dead, p, 0)->index;
        bodies[1] = create_dead_creature(&pos, orc, DCrSt_Dead, PLAYER_GOOD, 0)->index;
        const TbBool preview = can_build_room_at_slab_fast(p, kind, x, y);
        const TbBool cast = world_fill_place(-1, p, x, y);
        rt_check("cast", bodies[0] && bodies[1] && preview && cast, "preview %d, cast %d over two corpses", preview, cast);
        rt_check("empty", world_fill_place(-1, p, x + 2, y), "cast on open floor");
        pos.x.val += 4 * STL_PER_SLB * COORD_PER_STL;
        struct Thing *c = create_creature(&pos, orc, p);
        const TbBool live = thing_exists(c) && !world_fill_can_mark(p, x + 4, y);
        if (thing_exists(c))
            make_creature_unconscious(c);
        rt_check("living", live && creature_is_being_unconscious(c) && !world_fill_place(-1, p, x + 4, y),
            "living and unconscious creatures still prevent Fill");
    }
    if (t == 155)
    {
        pos.x.val += (2 * STL_PER_SLB + 1) * COORD_PER_STL;
        bodies[2] = create_dead_creature(&pos, orc, DCrSt_Dead, PLAYER_GOOD, 0)->index;
    }
    if (t == 170)
    {
        const int first = get_slabmap_block(x, y)->kind;
        const int late = get_slabmap_block(x + 2, y)->kind;
        rt_check("earth", first == SlbT_EARTH && late == SlbT_EARTH &&
            !world_fill_marked_by(p, x, y) && !world_fill_marked_by(p, x + 2, y),
            "pile slab %d, late corpse slab %d, earth %d", first, late, SlbT_EARTH);
        int moved = 0;
        for (int i = 0; i < 3; i++)
        {
            const struct Thing *body = thing_get(bodies[i]);
            if (thing_exists(body) && body->class_id == TCls_DeadCreature &&
                body->creation_turn == (i < 2 ? 120 : 155) &&
                get_slabmap_for_subtile(body->mappos.x.stl.num, body->mappos.y.stl.num)->kind == SlbT_CLAIMED &&
                subtile_slab(body->mappos.x.stl.num) != (i < 2 ? x : x + 2))
                moved++;
        }
        rt_check("clear", moved == 3, "%d of 3 bodies moved to open floor", moved);
        rt_done();
    }
}

/* Reproduce the closed corner reached by an incoming raid in a long
 * game. The diagonal block has an open far face across two dirt walls.
 * A tunneller must first work on one of the adjacent faces. */
static void rt_raid_corner(PlayerNumber h,MapSlabCoord x,MapSlabCoord y)
{
    for (int j=-2;j<=2;++j)
        for (int i=-2;i<=2;++i)
        {
            const int open=(!i && (j==0 || j==1)) || (i==1 && (j==1 || j==2));
            const SlabKind kind=i==-2 ? SlbT_CLAIMED : open ? SlbT_PATH : SlbT_EARTH;
            place_slab_type_on_map(kind,slab_subtile_center(x+i),slab_subtile_center(y+j),
                i==-2 ? h : game.neutral_player_num,0);
        }
    struct Coord3d start={0};
    start.x.val=x*COORD_PER_SLB+112;
    start.y.val=y*COORD_PER_SLB+136;
    start.z.val=get_floor_height_at(&start);
    struct Thing *u=create_creature(&start,get_id(creature_desc,"TUNNELLER"),PLAYER_GOOD);
    if (!thing_exists(u)) { rt_check("face",false,"no digger"); return; }
    struct CreatureControl *cc=creature_control_get_from_thing(u);
    cc->max_speed=48;
    struct Coord3d end=start;
    end.x.val=subtile_coord_center(slab_subtile_center(x-4));
    end.y.val=subtile_coord_center(slab_subtile_center(y-11));
    creature_tunnel_to(u,&end,48);
    const int dx=subtile_slab(stl_num_decode_x(cc->navi.first_colliding_block))-x;
    const int dy=subtile_slab(stl_num_decode_y(cc->navi.first_colliding_block))-y;
    const int length=get_2d_distance(&start,&cc->navi.pos_next);
    rt_check("face",((dx==-1 && !dy) || (dy==-1 && !dx)) && length<=COORD_PER_SLB &&
        !get_2d_distance(&start,&u->mappos) && cc->navi.navstate==NavS_WallhugDirectionCheck,
        "first contact %d,%d slabs, approach %d units, state %d",dx,dy,length,(int)cc->navi.navstate);
    world_remove_thing_quietly(u);
}

/* Drop one creature on distant claimed floor, then have a Monk cast back
 * at the starting end. The rest of the Hand and the first pickup still work. */
static void rt_handrange_server(void)
{
    const GameTurn t = game.play_gameturn;
    static ThingIndex dropped;
    static GameTurn born;
    const PlayerNumber h = rt_human();
    MapSlabCoord x, y;
    if (t < 120 || h < 0 || !rt_heart_slab(h, &x, &y))
        return;
    if (!dropped)
    {
        x += 7;
        const MapSlabCoord far_x = x + 960;
        world_load_chunks_round(far_x, y, 1);
        if (!world_slab_loaded(far_x, y))
        {
            rt_check("ready", false, "distant chunk unavailable");
            rt_done();
            return;
        }
        for (int i = -1; i <= 6; i++)
            rt_slab(h, x + i, y, SlbT_CLAIMED);
        for (int i = -1; i <= 1; i++)
            for (int j = -1; j <= 1; j++)
                rt_slab(h, far_x + i, y + j, SlbT_CLAIMED);
        struct Coord3d pos;
        pos.x.val = subtile_coord_center(slab_subtile_center(x));
        pos.y.val = subtile_coord_center(slab_subtile_center(y));
        pos.z.val = COORD_PER_STL;
        struct Thing *monk = create_creature(&pos, get_id(creature_desc, "MONK"), PLAYER_GOOD);
        struct Thing *enemy = create_creature(&pos, get_id(creature_desc, "FLY"), h);
        int held = 0;
        for (int i = 0; i < 3; i++)
        {
            struct Thing *fly = create_creature(&pos, get_id(creature_desc, "FLY"), h);
            if (thing_exists(fly) && place_thing_in_power_hand(fly, h))
                held++;
        }
        const MapSubtlCoord fx = slab_subtile_center(far_x), fy = slab_subtile_center(y);
        struct Thing *first = get_first_thing_in_power_hand(get_player(h));
        const TbBool ready = thing_exists(monk) && thing_exists(enemy) && held == 3 && thing_exists(first) &&
            dump_first_held_thing_on_map(h, fx, fy, true);
        rt_check("ready", ready, "%d held before first drop to claimed ground 960 slabs away", held);
        if (!ready)
        {
            rt_done();
            return;
        }
        dropped = first->index;
        born = first->creation_turn;
        world_consecrate_combat_turn(monk, enemy);
        rt_check("local", !can_thing_be_picked_up_by_player(enemy, h) &&
            !can_drop_thing_here(slab_subtile_center(x + 2), fy, h, false) &&
            can_drop_thing_here(slab_subtile_center(x + 3), fy, h, false),
            "enemy circle blocks the centre and edge but allows the third slab");
        int count = 0;
        for (int i = 0; i < 2; i++)
            count += dump_first_held_thing_on_map(h, fx, fy, true);
        rt_check("drops", count == 2 && power_hand_is_empty(get_player(h)), "%d of 2 more dropped", count);
        return;
    }
    if (t == born + 25)
    {
        struct Thing *first = thing_get(dropped);
        if (thing_exists(first) && first->creation_turn == born)
            use_power_hand(h, first->mappos.x.stl.num, first->mappos.y.stl.num, dropped);
    }
    if (t >= born + 40)
    {
        struct Thing *first = thing_get(dropped);
        rt_check("pickup", thing_exists(first) && first->creation_turn == born &&
            thing_is_in_power_hand_list(first, h), "first creature picked up again while the circle is active");
        rt_done();
    }
}

/* Give a level-ten raid Tunneller an open walk to the Heart. A follower
 * must still be there when the leader reaches the next stretch of tunnel.
 * Then interrupt the retreat route for two invasion ticks and reopen it. */
static void rt_raidmarch_server(void)
{
    const GameTurn t=game.play_gameturn;
    const PlayerNumber h=rt_human();
    MapSlabCoord hx,hy;
    static ThingIndex lead,escort;
    static GameTurn born;
    if (h<0 || t<90 || !rt_heart_slab(h,&hx,&hy)) return;
    if (t==90)
    {
        for (int i=2; i<=17; ++i)
        {
            rt_slab(h,hx-i,hy,SlbT_CLAIMED);
            if (i>4)
            {
                rt_slab(h,hx-i,hy-1,SlbT_WALLDRAPE);
                rt_slab(h,hx-i,hy+1,SlbT_WALLDRAPE);
            }
        }
        rt_slab(h,hx-18,hy,SlbT_WALLDRAPE);
    }
    if (t==120)
    {
        struct Coord3d pos=find_players_dungeon_heart(h)->mappos;
        pos.x.val=subtile_coord_center(slab_subtile_center(hx-16));
        pos.y.val=subtile_coord_center(slab_subtile_center(hy));
        pos.z.val=0;
        struct Thing *leader=create_creature(&pos,get_id(creature_desc,"TUNNELLER"),PLAYER_GOOD);
        struct Thing *archer=create_creature(&pos,get_id(creature_desc,"ARCHER"),PLAYER_GOOD);
        if (!thing_exists(leader) || !thing_exists(archer))
        {
            rt_check("ready",false,"could not create the raid party");
            rt_done();
            return;
        }
        lead=leader->index;
        escort=archer->index;
        born=archer->creation_turn;
        init_creature_level(leader,9);
        struct CreatureControl *cc=creature_control_get_from_thing(leader);
        struct CreatureControl *ac=creature_control_get_from_thing(archer);
        cc->party.original_objective=ac->party.original_objective=CHeroTsk_AttackEnemies;
        cc->party.objective=ac->party.objective=CHeroTsk_AttackEnemies;
        cc->party.target_plyr_idx=ac->party.target_plyr_idx=h;
        add_creature_to_group(archer,leader);
        pos.x.val=subtile_coord_center(slab_subtile_center(hx-2));
        TbBool route=setup_person_move_to_coord(leader,&pos,NavRtF_Default);
        leader->continue_state=CrSt_GoodDoingNothing;
        cc->instance_use_turn[CrInst_TELEPORT]=0;
        TbBool ready=creature_instance_is_available(leader,CrInst_TELEPORT) &&
            creature_instance_has_reset(leader,CrInst_TELEPORT) && cc->instance_id==CrInst_NULL;
        rt_check("ready",route && ready && creature_is_group_leader(leader),
            "route %d, Teleport available %d, level %d",route,ready,cc->exp_level+1);
        move_to_position(leader);
        rt_check("on_foot",cc->instance_id!=CrInst_TELEPORT,"automatic Teleport %d",cc->instance_id==CrInst_TELEPORT);
    }
    if (t<121) return;
    struct Thing *leader=thing_get(lead);
    struct Thing *archer=thing_get(escort);
    TbBool here=thing_exists(archer) && archer->creation_turn==born && archer->owner==PLAYER_GOOD;
    if (t==155)
    {
        const double distance=thing_exists(leader) ? rt_slabs_between(leader,hx,hy) : 0;
        rt_check("together",here && distance>8 && distance<16 && rt_slabs_between(archer,hx,hy)>8,
            "leader %.1f slabs from Heart, escort present %d",distance,here);
        if (!here || !thing_exists(leader))
        {
            rt_done();
            return;
        }
        /* A shove at a corner left the next wall-following step 1,112
         * units behind a real raider. The destination stays the same.
         * A new step must be local, ahead and leave the leader in place. */
        struct CreatureControl *cc=creature_control_get_from_thing(leader);
        const struct Coord3d here_now=leader->mappos;
        struct Coord3d gate=here_now;
        gate.x.val=subtile_coord_center(slab_subtile_center(hx-2));
        cc->navi.pos_final=gate;
        cc->navi.navstate=NavS_WallhugDirectionCheck;
        cc->navi.pos_next=here_now;
        cc->navi.pos_next.x.val-=1112;
        creature_tunnel_to(leader,&gate,cc->max_speed);
        const int leg=get_2d_distance(&leader->mappos,&cc->navi.pos_next);
        rt_check("corner",leg>0 && leg<=3*COORD_PER_STL && cc->navi.pos_next.x.val>here_now.x.val &&
            !get_2d_distance(&here_now,&leader->mappos) && cc->navi.pos_final.x.val==gate.x.val,
            "next step %d units, forward %d, leader displaced %d",leg,cc->navi.pos_next.x.val>here_now.x.val,
            (int)get_2d_distance(&here_now,&leader->mappos));
        /* The invasion recorded the party's original position at turn 133.
           Separate its Archer from that landing with a temporary rock. */
        struct Coord3d pos=archer->mappos;
        pos.x.val=subtile_coord_center(slab_subtile_center(hx-7));
        pos.y.val=subtile_coord_center(slab_subtile_center(hy));
        move_thing_in_map(archer,&pos);
        /* Keep the keeper's Imps out of sight. Otherwise ranged combat
           takes priority over walking back along the reopened route. */
        rt_slab(h,hx-5,hy,SlbT_WALLDRAPE);
        rt_slab(h,hx-10,hy,SlbT_WALLDRAPE);
        kill_creature(leader,INVALID_THING,-1,CrDed_NoEffects | CrDed_NoUnconscious);
        initialise_thing_state(archer,CrSt_GoodDoingNothing);
        rt_check("retreat",world_raid_hero_retreating(archer),"the surviving escort heads home");
    }
    if (t==190)
    {
        rt_check("retry",here,"escort present after temporary obstruction %d",here);
        rt_slab(h,hx-10,hy,SlbT_CLAIMED);
    }
    if (t==230)
    {
        rt_raid_corner(h,hx+13,hy+8);
        rt_check("return",here && rt_slabs_between(archer,hx,hy)>7,
            "escort moving back %.1f slabs from Heart",here ? rt_slabs_between(archer,hx,hy) : 0.0);
        rt_done();
    }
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

/* A late join to a dungeon with more torches than the old shared pool could hold.
 * Use an unused seat, then put it back before another turn or a network update. */
static void rt_lights_server(void)
{
    const PlayerNumber h = rt_human();
    if (h < 0)
        return;
    struct InitLight lamp = {0};
    lamp.radius = 6 * COORD_PER_STL;
    lamp.intensity = 50;
    lamp.mappos = find_players_dungeon_heart(h)->mappos;
    static unsigned short ids[5000];
    int n = 0;
    while (n < 5000 && (ids[n] = light_create_light(&lamp)) != 0)
        n++;
    rt_check("static", n == 5000, "%d of 5000 static lights created", n);
    struct Thing *torch = create_object(&lamp.mappos, ObjMdl_Torch, h, -1);
    TbBool repaired = false;
    if (thing_exists(torch))
    {
        if (torch->light_id != 0)
            light_delete_light(torch->light_id);
        torch->light_id = 0; /* as stored by a save made at the old limit */
        restore_missing_object_lights();
        const int idx = torch->light_id;
        restore_missing_object_lights();
        repaired = light_is_light_allocated(idx) && torch->light_id == idx && !(game.lish.lights[idx].flags & LgtF_Dynamic);
        delete_thing_structure(torch, 0);
    }
    rt_check("restore", repaired, "missing torch light restored once");
    /* A cursor must still work when all the cache entries are in use. */
    lamp.is_dynamic = 1;
    unsigned short moving[SHADOW_CACHE_COUNT];
    int count = 0;
    while (count < SHADOW_CACHE_COUNT && (moving[count] = light_create_light(&lamp)) != 0)
        count++;
    rt_check("dynamic", count > 0, "%d moving lights after the static lights", count);
    const NetUserId user = MAX_NET_USERS - 1;
    struct UserState *seat = get_user_state(user);
    const struct UserState saved = *seat;
    int cursor = 0;
    if (seat->player_id == PLAYER_NONE && seat->cursor_light_idx == 0)
    {
        init_user_state(user, h);
        cursor = seat->cursor_light_idx;
        *seat = saved;
    }
    rt_check("cursor", light_is_light_allocated(cursor) && (game.lish.lights[cursor].flags & LgtF_Dynamic),
        "new keeper cursor light %d", cursor);
    if (cursor)
        light_delete_light(cursor);
    while (count > 0)
        light_delete_light(moving[--count]);
    while (n > 0)
        light_delete_light(ids[--n]);
    rt_done();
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

/* Open Social with KFX_WORLD_SOCIALTEST=30p. Exercise the actual profile
 * button in both direct and built-in games and verify what the player sees. */
static void rt_profiles(void)
{
    if (netstate_dedicated()) { rt_done(); return; }
    static long first = -1;
    if (first < 0) first = (long)game.play_gameturn;
    if ((long)game.play_gameturn-first < 78) return;
    rt_check("social",profile_visible(),"Social opens the local player profile");
    const struct Career *db = profile_read();
    const uint64_t id = world_career_id();
    const struct CareerEntry *row = NULL;
    int copies = 0;
    if (db) for (uint32_t i = 0; i < db->count; ++i) {
        const struct CareerEntry *e = &db->rows[i];
        if (e->result == CareerWorld && e->id == id && e->self == my_player_number) {
            row = e;
            ++copies;
        }
    }
    rt_check("unique",id && copies == 1 && !profile_save_failed(),"saved dungeon records for this keeper %d, world ID present %d, keeper %d",
        copies,id != 0,(int)my_player_number);
    const struct WorldPlayerStats *stats = world_player_stats(my_player_number);
    rt_check("progress",row && row->seconds && row->world.hearts >= stats->hearts &&
        row->world.heroes >= stats->heroes_killed && row->world.level >= (unsigned)world_player_level(my_player_number),
        "recorded at least the observed level and kills, time %u",row ? row->seconds : 0);
    const struct PlayerCard *card = world_player_card(my_player_number);
    rt_check("card",card && db && card->id == (uint32_t)db->id && card->frames && card->worlds.count &&
        card->worlds.count+card->matches.count == db->count && !world_player_card(PLAYER_NONE),
        "shared summary belongs to this player, has a portrait and counts all records");
    if (db) rt_value("entries","%u",db->count);
    rt_done();
}

static void rt_social(void)
{
    if (netstate_dedicated()) { rt_done(); return; }
    const int view = wnet_menu_test_blocks();
    rt_check("hidden",(view & 1) != 0,"all listings from a blocked account disappear");
    rt_check("visible",(view & 2) != 0,"unrelated and anonymous rows remain addressable in order");
    rt_check("unblock",(view & 4) != 0,"unblocking restores original rows");
    rt_done();
}

/* The printed recovery code must work with or without the group separators.
 * Use synthetic text only. This scenario never contacts the account service. */
static void rt_recovery(void)
{
    if (netstate_dedicated()) { rt_done(); return; }
    char raw[33], shown[40], parsed[33];
    const char alphabet[] = "23456789abcdefghjklmnpqrstuvwxyz";
    TbBool roundtrip = true;
    for (int j = 0; j < 32; ++j) {
        for (int i = 0; i < 13; ++i) raw[i] = alphabet[(i+j)%32];
        raw[13] = 0;
        online_format_code(raw,shown);
        roundtrip = roundtrip && strlen(shown) == 15 && shown[4] == '-' && shown[10] == '-' &&
            !strpbrk(shown,"abcdefghijklmnopqrstuvwxyz") &&
            online_parse_code(shown,parsed) && !strcmp(raw,parsed) &&
            online_parse_code(raw,parsed) && !strcmp(raw,parsed);
    }
    rt_check("printed",roundtrip,"all symbols read back correctly in 4-5-4 groups and as plain text");
    shown[4] = 'F';
    rt_check("length",!online_parse_code(shown,parsed) && !online_parse_code(raw+1,parsed) && !parsed[0],
        "reject extra and missing characters before sending");
    shown[4] = '-';
    TbBool invalid = true;
    for (const char *p = "01IO!"; *p; ++p) {
        shown[5] = *p;
        invalid = invalid && !online_parse_code(shown,parsed) && !parsed[0];
    }
    rt_check("invalid",invalid,"reject ambiguous and invalid characters");
    rt_done();
}

/* Read the public card the Social list or match report will actually open.
 * Run only on a client signed into a disposable loopback service. */
static void rt_online_client(void)
{
    static uint64_t first;
    if (!first) first = SDL_GetTicks();
    if (dm_room.loading || my_player_number >= PLAYERS_COUNT) return;
    const struct PlayerCard *me = world_player_card(my_player_number);
    if (!me && SDL_GetTicks()-first < 12000) return;
    rt_check("signed",online_loopback() && online.joined && online_has_session() && online.me.id[0],
        "playing through a local Online assignment");
    rt_check("identity",me && me != player_card_local() && me->id == online.me.card.id &&
        me->version && me->frames == online.me.card.frames && me->date == online.me.card.date,
        "the signed-in player's card and portrait are shown");
    if (dm_room.active) {
        const struct PlayerCard *other = dm_player_card(1-dm_room.self);
        rt_check("opponent",dm_room.online && dm_room.roster.count == 2 && dm_room.humans == 3 &&
            me && other && other->id != me->id && other->id == online.opponent.card.id && !dm_player_card(2),
            "two authenticated humans and no profile for another seat");
    } else {
        int invalid = 0;
        for (PlayerNumber p = 0; p < PLAYERS_COUNT; ++p)
            if (world_player_card(p) && !world_player_is_human(p)) ++invalid;
        rt_check("human",invalid == 0 && !world_player_card(PLAYER_NONE),
            "no AI or empty seat has a player profile");
    }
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

/* Use the same caster model for every faction. Check actual launched shots,
 * including a fixed-damage spell and a weapon that must keep its damage. */
static void rt_spell_damage(PlayerNumber owner, int divisor, const char *check)
{
    const struct Thing *heart = find_players_dungeon_heart(rt_human());
    if (!thing_exists(heart)) { rt_check(check, false, "missing heart"); return; }
    struct Coord3d pos = heart->mappos;
    pos.x.val += 3 * COORD_PER_STL;
    struct Thing *caster = create_creature(&pos, get_id(creature_desc, "SORCEROR"), owner);
    if (!thing_exists(caster)) { rt_check(check, false, "missing caster"); return; }
    struct CreatureModelConfig *cfg = creature_stats_get(caster->model);
    const int luck = cfg->luck;
    cfg->luck = 0;
    const ThingModel models[] = {ShM_Fireball, ShM_Fireball, ShM_Arrow};
    int hits[3] = {-1,-1,-1};
    const int normal = calculate_shot_damage(caster, ShM_Fireball);
    for (int i = 0; i < 3; ++i)
    {
        struct ShotConfigStats *stats = get_shot_model_stats(models[i]);
        const struct ShotConfigStats saved = *stats;
        if (i > 0) { stats->model_flags |= ShMF_FixedDamage; stats->damage = 100; }
        thing_fire_shot(caster, INVALID_THING, models[i], 0, THit_CrtrsOnlyNotOwn);
        *stats = saved;
        struct Thing *shot = thing_get(get_list_for_thing_class(TCls_Shot)->index);
        if (thing_exists(shot) && shot->parent_idx == caster->index && shot->model == models[i])
        {
            hits[i] = shot->shot.damage;
            delete_thing_structure(shot, 0);
        }
    }
    cfg->luck = luck;
    delete_thing_structure(caster, 0);
    rt_check(check, normal > 0 && hits[0] == normal/divisor && hits[1] == 100/divisor && hits[2] == 100,
        "owner %d Fireball %d of %d, fixed %d of 100, arrow %d of 100", owner, hits[0], normal, hits[1], hits[2]);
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
            rt_spell_damage(q, 2, "rival_magic");
            struct Thing *soldier = create_creature(&find_players_dungeon_heart(q)->mappos, get_id(creature_desc, "ORC"), q);
            if (thing_exists(soldier))
            {
                init_creature_level(soldier, 49);
                world_keepsake_equip_enemy(soldier, 9);
                const struct WorldKeepsakeSet *set = world_keepsake_set_of(soldier);
                rt_check("rival_gear", set && set->gem[0].grade == 7 && set->gem[1].grade == 7 &&
                    set->gem[2].grade == 7 && !set->gem[3].id, "rival %d, three Grade VII Gems and room for loot", (int)q);
                delete_thing_structure(soldier, 0);
            }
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
/* Playback under a synthetic 240 ms RTT. Only variation should increase
 * the buffer. Include a server pause and the millisecond counter wrapping. */
static void rt_netplay(void)
{
    if (game.play_gameturn < 60)
        return;
    struct NetPlayout p = {0};
    uint32_t sent = UINT32_MAX-500;
    for (int i = 0; i < 40; i++, sent += 50)
        playout_arrive(&p, sent+120, sent, 1, 50, 1);
    rt_check("stable", p.target < 5 && p.underruns == 0, "fixed latency, %.1f ms", p.target);
    sent += 400;
    playout_arrive(&p, sent+120, sent, 1, 50, 1);
    rt_check("pause", p.target < 5 && p.stalls == 1, "server pause, %.1f ms", p.target);
    for (int i = 0; i < 40; i++)
    {
        sent += 50;
        if (i%2 == 0)
            playout_empty(&p, sent+140, 50);
        playout_arrive(&p, sent+120+(i%2 ? 0 : 40), sent, 1, 50, 1);
    }
    rt_check("jitter", p.target > 35 && p.target <= 90 && p.underruns == 20,
        "%.1f ms, %u gaps", p.target, (unsigned)p.underruns);
    const double peak = p.target;
    const double rate = playout_rate(&p, 3, 100, 50);
    for (int i = 0; i < 300; i++)
    {
        sent += 50;
        playout_arrive(&p, sent+120, sent, 1, 50, 1);
    }
    rt_check("settles", p.target < 5 && p.target < peak && rate >= .94 && rate <= 1.06,
        "target %.1f ms, playback %.3f", p.target, rate);
    rt_done();
}

/* The opening zoom disables input. Send key events after it on the playing machine. Check the height submitted for drawing,
 * including intermediate frames in both directions, while the world keeps running. */
static void rt_shade_client(void)
{
    const GameTurn turn = game.play_gameturn;
    const int height = world_info_shade_height();
    static int first, full;
    static TbBool rising, falling;
    if (turn == 100)
    {
        rt_check("hidden", height == 0, "initial height %d", height);
        keyboardControl(KActn_KEYDOWN, KC_F3, KMod_NONE, 0);
    }
    if (turn == 101 || turn == 146)
        keyboardControl(KActn_KEYUP, KC_F3, KMod_NONE, 0);
    if (turn > 100 && turn < 145 && height > 0)
    {
        if (first == 0)
            first = height;
        rising |= height > first;
    }
    if (turn==122) keyboardControl(KActn_KEYDOWN,KC_F3,KMod_NONE,0);
    if (turn==124) keyboardControl(KActn_KEYDOWN,KC_1,KMod_NONE,0);
    if (turn==125) keyboardControl(KActn_KEYUP,KC_1,KMod_NONE,0);
    if (turn==126) keyboardControl(KActn_KEYUP,KC_F3,KMod_NONE,0);
    if (turn == 145)
    {
        full = height;
        struct RenderMemory v;
        renderer_read_memory(&v);
        rt_check("video", RendererIsGPUBackend() ?
            (v.width > 0 && v.height > 0 && v.assets && v.targets &&
             (v.buffers || RendererGetActiveType() == RENDERER_VULKAN) &&
             v.capacity > 0 && v.pages <= v.capacity && v.pages <= v.peak && v.hits <= v.lookups &&
             v.tiles > 0 && v.tiles <= v.tile_capacity && v.tiles <= v.tile_peak) : !v.width,
            "%dx%d assets %llu targets %llu buffers %llu, pages %d/%d peak %d grows %d evictions %llu hits %llu/%llu, tiles %d/%d peak %d",
            v.width, v.height, (unsigned long long)v.assets, (unsigned long long)v.targets,
            (unsigned long long)v.buffers, v.pages, v.capacity, v.peak, v.grows, (unsigned long long)v.evictions,
            (unsigned long long)v.hits, (unsigned long long)v.lookups, v.tiles, v.tile_capacity, v.tile_peak);
        rt_check("offenders",world_info_offenders_height()>0 && height>world_info_offenders_height(),
            "F3+1 height %d of %d",world_info_offenders_height(),height);
        rt_check("slides_down", rising && full > first && full < MyScreenHeight,
            "height %d to %d in %d pixels", first, full, MyScreenHeight);
        keyboardControl(KActn_KEYDOWN, KC_F3, KMod_NONE, 0);
    }
    if (turn > 145 && height > 0 && height < full)
        falling = true;
    if (turn >= 165)
    {
        rt_check("slides_up", falling && height == 0, "height %d to %d, intermediate %d", full, height, (int)falling);
        rt_done();
    }
}

/* A direct solo test has no thin client to drive the key sequence. */
static void rt_shade_solo(void)
{
    if (!netstate_dedicated() && !netstate_is_server())
        rt_shade_client();
}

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
            world_progress_power_banned((PowerKind)tunn) && world_progress_power_banned((PowerKind)get_id(power_desc, "POWER_ARMAGEDDON")),
            "Workshop %d/%d (off), Training %d/%d (researchable), Library %d/%d (unlocked), Sight of Evil %d (unlocked), the "
            "Scavenger Room banned %d (switched on), Tunneller banned %d (switched off), Armageddon banned %d",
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

/* Mirror TouchBridge's deferred dig hold: the size finger updates the live
 * width while the square key stays down. Only lifting the anchor sends a click. */
static void rt_digresize_server(void)
{
    const PlayerNumber p = rt_human();
    MapSlabCoord x, y;
    if (p < 0 || !rt_heart_slab(p, &x, &y)) return;
    x += 4;
    if (game.play_gameturn == 90)
    {
        for (int dy = -2; dy <= 2; dy++)
            for (int dx = -2; dx <= 2; dx++)
            {
                rt_slab(game.neutral_player_num, x+dx, y+dy, SlbT_EARTH);
                set_slab_explored(p, x+dx, y+dy);
            }
    }
    if (game.play_gameturn < 150) return;
    int marked = 0;
    for (int dy = -2; dy <= 2; dy++)
        for (int dx = -2; dx <= 2; dx++)
            marked += find_from_task_list_by_slab(p, x+dx, y+dy) >= 0;
    if (game.play_gameturn == 150)
        rt_check("deferred", marked == 0, "%d slabs marked during preview", marked);
    if (marked || game.play_gameturn >= 225)
    {
        rt_check("dig_square", marked == 9, "%d slabs marked on release, expected 3x3", marked);
        rt_done();
    }
}

static void rt_digresize_client(void)
{
    static struct TbPoint none;
    static TbBool aimed, pressed, released;
    static int stage;
    const GameTurn turn = game.play_gameturn;
    if (turn < 90) return;
    const struct UserState *u = get_local_user_state_prediction();
    if (turn >= 190)
    {
        lbKeyOn[KC_LCONTROL] = 0;
        if (pressed && !released)
        {
            mouseControl(MActn_LBUTTONUP, &none);
            released = true;
        }
        if (turn >= 205)
        {
            rt_check("release", released && u->roomspace_highlight_mode != roomspace_detection_mode,
                "click %d, mode after release %d", pressed, u->roomspace_highlight_mode);
            rt_done();
        }
        return;
    }

    const struct Thing *heart = get_player_soul_container(my_player_number);
    if (!thing_exists(heart) || get_local_view_type() != PVT_DungeonTop) return;
    struct Coord3d pos = heart->mappos;
    pos.x.val += 4 * STL_PER_SLB * COORD_PER_STL;
    pos.z.val = 3 * COORD_PER_STL;
    /* The test cell can be outside a 640x480 viewport at the saved zoom.
       Centre it before the hold, allowing a frame to update the projection. */
    if (!aimed)
    {
        jump_local_camera_to_position(pos.x.val, pos.y.val);
        aimed = true;
        return;
    }
    if (turn < 110) return;
    int32_t x, y;
    if (!map_to_screen(&pos, &x, &y)) return;
    LbMouseSetPositionInitial(x/max(1,pixel_size), y/max(1,pixel_size));
    lbKeyOn[KC_LCONTROL] = 1;
    if (turn < 175)
        local_state.roomspace_size = turn < 130 ? 5 : turn < 150 ? 8 : 3;
    static const struct { GameTurn at; int width; const char *name; } holds[] = {
        {125,5,"hold"}, {145,8,"grow"}, {170,3,"shrink"}
    };
    if (stage < 3 && turn >= holds[stage].at)
    {
        const int expected = holds[stage].width;
        rt_check(holds[stage].name,
            u->roomspace_highlight_mode == roomspace_detection_mode &&
            u->roomspace_width == expected && u->roomspace_height == expected,
            "wanted %d, got %dx%d, mode %d, cursor %d", expected, u->roomspace_width,
            u->roomspace_height, u->roomspace_highlight_mode, u->primary_cursor_state);
        ++stage;
    }
    if (!pressed && turn >= 180)
    {
        mouseControl(MActn_LBUTTONDOWN, &none);
        pressed = true;
    }
    else if (pressed && !released && turn >= 183)
    {
        mouseControl(MActn_LBUTTONUP, &none);
        released = true;
    }
}

/* Check the two dungeon shortcuts from off-centre and the map's separate home command. */
static void rt_hearthome_client(void)
{
    static GameTurn start;
    static struct TbPoint none;
    const struct Thing *heart = get_player_soul_container(my_player_number);
    if (!thing_exists(heart) || get_local_view_type() != PVT_DungeonTop)
        return;
    if (!start) start = game.play_gameturn;
    const int t = game.play_gameturn - start;
    const MapCoord x = heart->mappos.x.val, y = heart->mappos.y.val;
    const struct Camera *cam = get_local_active_camera();
    if (t == 80 || t == 120)
        jump_local_camera_to_position(x + 24 * COORD_PER_SLB, y + 8 * COORD_PER_SLB);
    if (t == 100 || t == 140) {
        rt_check(t == 100 ? "away" : "away_touch", cam->mappos.x.val != x, "camera away from Heart");
        if (t == 100)
            lbKeyOn[KC_H] = 1;
        else {
            const int step = world_touch_column_width();
            const int sx = ui_safe_right_edge() - step/2;
            const int sy = (ui_safe_top + ui_safe_bottom_edge())/2 + (show_slap_button ? step : 0);
            rt_check("icon", show_go_to_heart_button && world_touch_over(sx,sy), "Heart button at %d,%d",sx,sy);
            LbMouseSetPositionInitial(sx/max(1,pixel_size),sy/max(1,pixel_size));
            mouseControl(MActn_LBUTTONDOWN,&none);
        }
    }
    if (t == 101 || t == 141) {
        lbKeyOn[KC_H] = 0;
        if (t == 141) mouseControl(MActn_LBUTTONUP,&none);
        rt_check(t == 101 ? "key" : "tap", cam->mappos.x.val == x && cam->mappos.y.val == y &&
            !local_state.camera.move_cam, "first update at %d,%d expected %d,%d",cam->mappos.x.val,cam->mappos.y.val,x,y);
    }
    if (t == 160) {
        rt_check("settled", cam->mappos.x.val == x && cam->mappos.y.val == y, "camera stayed at Heart");
        world_parchment_scroll(32,18);
        world_parchment_glide_to_subtile(heart->mappos.x.stl.num + 100, heart->mappos.y.stl.num);
        world_parchment_home();
        world_parchment_glide(0.05f);
        MapSlabCoord sx, sy;
        long ox, oy;
        world_parchment_view(0,0,1,&sx,&sy,&ox,&oy);
        rt_check("map", sx == coord_slab(x) && sy == coord_slab(y), "map at %d,%d",sx,sy);
        rt_done();
    }
}

/* Real Shift-drag on isolated earth. Check the task list and the drawn
 * marks after prediction has settled, then deliberately unmark the same box. */
static void rt_shiftmark_server(void)
{
    static TbBool ready[PLAYERS_MAX];
    for (PlayerNumber p = 0; p < PLAYERS_COUNT && p < PLAYERS_MAX; ++p)
    {
        MapSlabCoord x, y;
        if (ready[p] || !world_player_is_human(p) || !rt_heart_slab(p,&x,&y))
            continue;
        ready[p] = true;
        for (int dy = 3; dy <= 9; ++dy)
            for (int dx = 4; dx <= 10; ++dx) {
                rt_slab(game.neutral_player_num,x+dx,y+dy,SlbT_EARTH);
                set_slab_explored(p,x+dx,y+dy);
            }
    }
}

static void rt_shiftmark_client(void)
{
    static GameTurn start;
    static struct TbPoint none;
    const struct Thing *heart = get_player_soul_container(my_player_number);
    if (!thing_exists(heart) || get_local_view_type()!=PVT_DungeonTop)
        return;
    if (!start) start = game.play_gameturn;
    const int t = game.play_gameturn - start;
    if (t < 100) return;
    struct Coord3d pos = heart->mappos;
    pos.x.val += 7 * STL_PER_SLB * COORD_PER_STL;
    pos.y.val += 6 * STL_PER_SLB * COORD_PER_STL;
    pos.z.val = 3 * COORD_PER_STL;
    if (t == 100) jump_local_camera_to_position(pos.x.val,pos.y.val);
    const TbBool single = t >= 320;
    const int phase = single ? t-320 : (t < 220 ? t-120 : t-220);
    if (phase < 0) return;
    static MapSlabCoord x, y;
    if (t == 139) {
        const struct RoomSpace *box = &get_local_user_state_prediction()->render_roomspace;
        x = box->left + 1;
        y = box->top;
        rt_check("box",box->width == 3 && box->height == 1,"preview %dx%d at %d,%d",box->width,box->height,x,y);
    }
    if (!single)
        pos.x.val += (phase < 15 ? -1 : 1) * STL_PER_SLB * COORD_PER_STL;
    int32_t sx, sy;
    if (!map_to_screen(&pos,&sx,&sy)) return;
    LbMouseSetPositionInitial(sx/max(1,pixel_size),sy/max(1,pixel_size));
    lbKeyOn[KC_LSHIFT] = phase < ((t < 220 || single) ? 30 : 18);
    if (phase == 10) mouseControl(MActn_LBUTTONDOWN,&none);
    if (phase == (single ? 11 : 20)) mouseControl(MActn_LBUTTONUP,&none);
    if (t < 139) return;
    int tags = 0, visible = 0;
    for (int i = -1; i <= 1; ++i) {
        tags += find_from_task_list_by_slab(my_player_number,x+i,y) != -1;
        const MapSubtlCoord tx = slab_subtile_center(x+i), ty = slab_subtile_center(y);
        visible += !!(dig_marks_display_flags(tx,ty,get_map_block_at(tx,ty)->flags) & SlbAtFlg_Unexplored);
    }
    /* An acknowledged task must replace its prediction without disappearing. */
    static TbBool marked_then_lost;
    if (t >= 145 && t < 240 && visible != 3)
        marked_then_lost = true;
    if (t == 239)
        rt_check("retained", !marked_then_lost, "marks stayed visible until the next release");
    if (single) {
        if (phase == 70) {
            rt_check("click", tags == 1 && visible == 1, "one Shift-click left %d tasks and %d visible marks",tags,visible);
            rt_done();
        }
        return;
    }
    if (phase == 19 || phase == 90) {
        const TbBool first = (t < 220);
        const int want = (first == (phase == 90)) ? 3 : 0;
        rt_check(first ? (phase == 19 ? "held" : "marked") : (phase == 19 ? "still_marked" : "cleared"),
            tags == want && visible == want, "tasks %d visible %d expected %d",tags,visible,want);
    }
}

/* Use the dungeon mouse and modifier, including the release after Shift comes up. */
static void rt_shift_server(void)
{
    if (game.play_gameturn != 100) return;
    struct Thing *c = rt_make_one(rt_human(), "DRAGON", 5, 3, 0);
    if (thing_is_creature(c))
        initialise_thing_state(c, CrSt_ManualControl);
    rt_check("spawn", thing_is_creature(c), "level 5 Dragon index %d", (int)c->index);
    rt_done();
}

static void rt_shift_client(void)
{
    static GameTurn click;
    static int stage;
    static struct TbPoint none;
    const GameTurn turn = game.play_gameturn;
    if (turn < 110) return;
    struct Thing *c = rt_find_creature(my_player_number, "DRAGON", 5);
    if (!stage && turn < 180 && c)
    {
        struct Coord3d pos = c->mappos;
        pos.z.val += COORD_PER_STL / 2;
        int32_t x, y;
        if (!map_to_screen(&pos, &x, &y)) return;
        LbMouseSetPositionInitial(x/max(1,pixel_size), y/max(1,pixel_size));
        lbKeyOn[KC_LSHIFT] = 1;
        if (turn < 122) return;
        click = turn;
        stage = 1;
        rt_check("hover", local_state.local_thing_under_hand == c->index, "hover %d at %d,%d target %d",
            (int)local_state.local_thing_under_hand, (int)x, (int)y, (int)c->index);
        mouseControl(MActn_LBUTTONDOWN, &none);
    }
    if (stage == 1 && turn >= click+3)
    {
        lbKeyOn[KC_LSHIFT] = 0;
        mouseControl(MActn_LBUTTONUP, &none);
        stage = 2;
    }
    if (turn < 205) return;
    const struct UserState *us = get_local_user_state();
    const MenuNumber menu = menu_id_to_number(GMnu_CREATURE_QUERY1);
    const int attack = c ? creature_instance_get_available_id_for_pos(c, 0) : 0;
    rt_check("control", c && us->controlled_thing_idx == c->index && us->view_type == PVT_CreatureContrl &&
        user_controls_thing(get_my_user(), c, UCT_Direct), "controlled %d view %d state %d",
        (int)us->controlled_thing_idx, (int)us->view_type, (int)us->work_state);
    rt_check("attacks", menu >= 0 && menu_is_shown(get_active_menu(menu)) && attack,
        "ability menu %d, first ability %d", (int)menu, attack);
    rt_done();
}

/* Keep the same Dragon facing the same doorway while its experience changes. */
enum { RtEyeStart = 120, RtEyeHold = 200 };

static void rt_poseye_client(void)
{
    local_state.camera.third_person_chosen = true;
    local_state.camera.third_person = PossV_FirstPerson;
    const long t = (long)game.play_gameturn - RtEyeStart;
    /* At fast-forward several server turns share one frame. Allow the entry
     * glide to settle before measuring the last quarter of each interval. */
    if (t < 0 || t % RtEyeHold < 3 * RtEyeHold / 4 || t >= 3 * RtEyeHold)
        return;
    const int level = (t < RtEyeHold) ? 1 : (t < 2 * RtEyeHold) ? 10 : 30;
    const struct Thing *c = thing_get(get_user_state(get_my_user())->controlled_thing_idx);
    if (!thing_is_creature(c) || get_local_active_camera() != &local_state.camera.current[CamIV_FirstPerson])
        return;
    if (level == 1)
    {
        const MenuNumber menu = menu_id_to_number(GMnu_CREATURE_QUERY1);
        rt_check("page", menu >= 0 && menu_is_shown(get_active_menu(menu)),
            "direct control without entry zoom, attack page %d", (int)menu);
    }
    const int eye = local_state.camera.destination[CamIV_FirstPerson].mappos.z.val - c->mappos.z.val;
    const int base = creature_stats_get_from_thing(c)->base_eye_height;
    const int actual = creature_control_get_from_thing(c)->exp_level + 1;
    rt_check(level == 1 ? "base" : level == 10 ? "ten" : "thirty",
        actual == level && abs(eye - base) <= 1, "level %d eye %d base %d", actual, eye, base);
    if (level == 30)
        rt_done();
}

static void rt_poseye_server(void)
{
    const long t = (long)game.play_gameturn - RtEyeStart;
    static ThingIndex dragon;
    if (t == 0)
    {
        const PlayerNumber h = rt_human();
        MapSlabCoord x, y;
        if (h < 0 || !rt_heart_slab(h, &x, &y))
            return;
        y -= 5;
        for (int dx = -1; dx <= 2; dx++)
            for (int dy = -1; dy <= 1; dy++)
                rt_slab(h, x + dx, y + dy, dy ? SlbT_ROCK : SlbT_CLAIMED);
        script_place_door(h, 1, x + 1, y, false, true);
        struct Thing *c = rt_make_one(h, "DRAGON", 1, 0, -5 * STL_PER_SLB);
        const TbBool ready = thing_exists(get_door_for_position(slab_subtile_center(x + 1), slab_subtile_center(y)))
            && thing_is_creature(c) && control_creature_as_controller(get_player_primary_user(get_player(h)), c);
        rt_check("door", ready, "possessed Dragon at wooden doorway");
        if (!ready) { rt_done(); return; }
        c->move_angle_xy = ANGLE_EAST;
        dragon = c->index;
    }
    if ((t == RtEyeHold || t == 2 * RtEyeHold) && thing_is_creature(thing_get(dragon)))
        init_creature_level(thing_get(dragon), t == RtEyeHold ? 9 : 29);
    if (!netstate_dedicated())
        rt_poseye_client();
    else if (t >= 3 * RtEyeHold)
        rt_done();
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
        for (PlayerNumber q = 0; q < PLAYERS_COUNT; q++)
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
/* The Troll starts inside the detection circle, flees just beyond it, then returns.
 * The channel bends around a bank, so steering straight at it would strand the hunter. */
static void rt_subhunt_server(void)
{
    static ThingIndex hunter = 0, prey = 0;
    static TbBool over = false, stayed_wet = true, took_detour = false;
    static struct Coord3d origin, stop, goal;
    const PlayerNumber h = rt_human();
    const long t = (long)game.play_gameturn - 150;
    if (over || (h < 0) || (t < 0))
        return;
    if (t == 0)
    {
        MapSlabCoord x, y;
        if (!rt_heart_slab(h, &x, &y))
            return;
        x += 15;
        for (int i = 0; i <= 10; i++)
        {
            rt_slab(game.neutral_player_num, x+i, y, (i == 2) ? SlbT_ROCK : (i == 7) ? SlbT_PATH : SlbT_WATER);
            rt_slab(game.neutral_player_num, x+i, y+1, SlbT_WATER);
        }
        origin.x.val = subtile_coord_center(slab_subtile_center(x));
        origin.y.val = subtile_coord_center(slab_subtile_center(y));
        origin.z.val = get_floor_height_at(&origin);
        goal = origin;
        goal.x.val += 7 * COORD_PER_SLB - 80;
        const long model = get_id(creature_desc, "ORC");
        creature_submerge_set_model(model, true);
        struct Thing *o = create_creature(&origin, (ThingModel)model, PLAYER_GOOD);
        struct Thing *k = create_creature(&goal, (ThingModel)get_id(creature_desc, "TROLL"), h);
        if (!thing_exists(o) || !thing_exists(k) || !creature_submerge_begin(o, true))
        {
            rt_check("hunt_started", false, "pool setup failed");
            creature_submerge_set_model(model, false);
            over = true;
            rt_done();
            return;
        }
        hunter = o->index;
        prey = k->index;
        return;
    }
    struct Thing *o = thing_get(hunter);
    struct Thing *k = thing_get(prey);
    const int phase = creature_submerge_phase(o);
    if (!thing_exists(o) || !thing_exists(k) || (phase != 1) || (t > 175))
    {
        rt_check("water_route", (phase == 3) && stayed_wet && took_detour, "turn %ld phase %d wet %d detour %d", t, phase, (int)stayed_wet, (int)took_detour);
        creature_submerge_set_model(get_id(creature_desc, "ORC"), false);
        over = true;
        rt_done();
        return;
    }
    if (get_slabmap_block(coord_slab(o->mappos.x.val), coord_slab(o->mappos.y.val))->kind != SlbT_WATER)
        stayed_wet = false;
    if (o->mappos.y.val - origin.y.val > COORD_PER_SLB / 2)
        took_detour = true;
    if (t == 8)
    {
        stop = o->mappos;
        rt_check("hunt_started", (stop.x.val > origin.x.val), "swam %ld units toward prey", (long)(stop.x.val - origin.x.val));
    }
    if (t == 22)
        rt_check("hunt_lost", (stop.x.val == o->mappos.x.val) && (stop.y.val == o->mappos.y.val),
            "movement after target left radius %ld", (long)get_2d_distance(&stop, &o->mappos));
    struct Coord3d pos = goal;
    if ((t >= 8) && (t < 22))
        pos.x.val = stop.x.val + 7 * COORD_PER_SLB + COORD_PER_STL / 2;
    pos.z.val = get_floor_height_at(&pos);
    move_thing_in_map(k, &pos);
}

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
    static long grab_at = -1, drag_at = -1, eject_at = -1, leap_at = -1, out_at = -1;
    static long height = 0;
    static TbBool victim_free = false;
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
    if (ph == 7)
    {
        if (eject_at < 0)
        {
            eject_at = t;
            victim_free = !creature_submerge_untouchable(k) && !flag_is_set(k->movement_flags, TMvF_BeingSacrificed)
                && (creature_submerge_look(o) == SubLook_Hidden);
        }
        const long above = k->mappos.z.val - get_floor_height_at(&k->mappos);
        if (above > height)
            height = above;
    }
    if ((ph == 5) && (leap_at < 0))
        leap_at = t;
    if ((grab_at >= 0) && (ph == 0) && (out_at < 0))
    {
        out_at = t;
        rt_check("grabs_it", (grab_at <= 10) && seen_jump, "grabbed %ld turns after it stepped on the slab, seen jumping out %d",
            grab_at - 5, (int)seen_jump);
        rt_check("seen_going_down", seen_sinking, "the Troll drawn sinking and see-through while dragged: %d", (int)seen_sinking);
        rt_check("drag_3_seconds", (drag_at >= 0) && (eject_at - drag_at == 60)
            && (k->health < troll_health) && (k->health > 0),
            "dragged from %ld to %ld (%ld turns, 60 = 3 s), health %d -> %d", drag_at, eject_at, eject_at - drag_at,
            (int)troll_health, (int)k->health);
    }
    if ((out_at >= 0) && (t == out_at + 3))
    {
        rt_check("victim_first", victim_free && (height > COORD_PER_STL) && (leap_at - eject_at == 20),
            "victim free %d, height %ld, launched %ld, hunter jumped %ld", (int)victim_free, height, eject_at, leap_at);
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
static void rt_ghost_circle(void)
{
    const PlayerNumber p=rt_human();
    MapSlabCoord x,y;
    if (p<0 || game.play_gameturn<120 || !rt_heart_slab(p,&x,&y))
        return;
    rt_slab(p,x,y+3,SlbT_CLAIMED);
    struct Coord3d pos={0};
    pos.x.val=subtile_coord_center(slab_subtile_center(x));
    pos.y.val=subtile_coord_center(slab_subtile_center(y+3));
    pos.z.val=get_floor_height_at(&pos);
    struct Thing *ghost=create_creature(&pos,get_id(creature_desc,"GHOST"),p);
    struct Thing *enemy=create_creature(&pos,get_id(creature_desc,"ORC"),PLAYER_GOOD);
    if (thing_exists(ghost) && thing_exists(enemy))
    {
        int casts=world_consecrate_casts(NULL,NULL);
        init_creature_level(ghost,0);
        world_consecrate_combat_turn(ghost,enemy);
        int early=world_consecrate_casts(NULL,NULL)-casts;
        init_creature_level(ghost,1);
        world_consecrate_combat_turn(ghost,enemy);
        world_consecrate_combat_turn(ghost,enemy);
        int total=world_consecrate_casts(NULL,NULL)-casts;
        rt_check("circle",!early && total==1 && world_consecrate_silenced(enemy) && !world_consecrate_kind(ghost),
            "casts at level 1 and 2: %d %d",early,total);
        struct CreatureControl *ctrl=creature_control_get_from_thing(enemy);
        ctrl->instance_available[CrInst_FIREBALL]=true;
        TbBool melee=creature_has_melee_attack(enemy) && !creature_has_ranged_weapon(enemy)
            && !creature_instance_is_available(enemy,CrInst_FIREBALL);
        ctrl->instance_available[CrInst_FIRE_ARROW]=true;
        TbBool arrow=creature_has_ranged_weapon(enemy) && creature_instance_is_available(enemy,CrInst_FIRE_ARROW);
        rt_check("physical",melee && arrow,"melee fallback %d, arrow available %d",melee,arrow);
        const CrInstance spells[]={CrInst_SWING_WEAPON_FIST,CrInst_INVISIBILITY,CrInst_REBOUND,CrInst_WIND,CrInst_DRAIN};
        const int levels[]={1,4,11,21,31};
        int bad=0;
        for (int level=1;level<=31;++level)
        {
            init_creature_level(ghost,level-1);
            for (int i=0;i<5;++i)
                if (!!creature_instance_is_available(ghost,spells[i])!=(level>=levels[i]))
                    ++bad;
        }
        rt_check("levels",!bad,"incorrect Ghost abilities across levels 1 to 31: %d",bad);
    }
    else
        rt_check("circle",false,"missing duel pair");
    rt_done();
}

/* Force only the hit roll, so the actual sword and fist still have to
 * collide with the intended creature on the first swing. */
static int rt_overlap_swing(struct Thing *a, struct Thing *b, ThingModel weapon)
{
    const HitPoints before=b->health;
    struct ShotConfigStats *stats=get_shot_model_stats(weapon);
    const uint32_t flags=stats->model_flags;
    stats->model_flags |= ShMF_NeverBlock;
    thing_fire_shot(a,b,weapon,0,THit_CrtrsOnlyNotOwn);
    struct Thing *shot=thing_get(get_list_for_thing_class(TCls_Shot)->index);
    const TbBool valid=thing_exists(shot) && shot->model==weapon && shot->parent_idx==a->index;
    if (valid)
    {
        update_thing(shot);
        if (thing_exists(shot) && thing_is_shot(shot))
            delete_thing_structure(shot,0);
    }
    stats->model_flags=flags;
    return valid ? before-b->health : -1;
}

static void rt_flying_melee(void)
{
    const PlayerNumber p=rt_human();
    MapSlabCoord x,y;
    if (p<0 || game.play_gameturn<80 || !rt_heart_slab(p,&x,&y))
        return;
    rt_slab(p,x,y+3,SlbT_CLAIMED);
    struct Coord3d pos={0};
    pos.x.val=subtile_coord_center(slab_subtile_center(x));
    pos.y.val=subtile_coord_center(slab_subtile_center(y+3));
    pos.z.val=get_floor_height_at(&pos);
    struct Thing *bile=create_creature(&pos,get_id(creature_desc,"BILE_DEMON"),p);
    pos.z.val+=NORMAL_FLYING_ALTITUDE;
    struct Thing *vamp=create_creature(&pos,get_id(creature_desc,"VAMPIRE"),PLAYER_GOOD);
    if (thing_exists(bile) && thing_exists(vamp))
    {
        init_creature_level(bile,4);
        init_creature_level(vamp,4);
        apply_spell_effect_to_thing(vamp,get_spell_kind_from_instance(CrInst_FLY),4,vamp->owner);
        move_thing_in_map(vamp,&pos);
        const int sword=rt_overlap_swing(bile,vamp,ShM_SwingSword);
        const int fist=rt_overlap_swing(vamp,bile,ShM_SwingFist);
        rt_check("contact",sword>0 && fist>0 && (vamp->movement_flags & TMvF_Flying),
            "Bile Demon sword %d, flying Vampire fist %d",sword,fist);
    }
    else
        rt_check("contact",false,"missing duel pair");
    rt_done();
}

/* Seed 7 preview. Check real movement, the drop and the resulting combat target. */
static void rt_earth_duel(void)
{
    static ThingIndex elemental, archer;
    static int seen = 0;
    const int t = game.play_gameturn;
    const PlayerNumber h = rt_human();
    const int model = get_id(creature_desc, "EARTH_ELEMENTAL");
    if (t < 120 || h < 0 || model <= 0)
        return;
    if (!elemental)
    {
        MapSlabCoord x, y;
        if (!rt_heart_slab(h, &x, &y))
            return;
        for (int dx = -2; dx <= 2; ++dx)
            for (int dy = 2; dy <= 4; ++dy)
                rt_slab(h, x+dx, y+dy, SlbT_CLAIMED);
        struct Coord3d p = {0};
        p.x.val = subtile_coord_center(slab_subtile_center(x-1));
        p.y.val = subtile_coord_center(slab_subtile_center(y+2));
        p.z.val = COORD_PER_STL;
        struct Thing *a = create_creature(&p, model, h);
        p.x.val += 7 * COORD_PER_STL;
        struct Thing *b = create_creature(&p, get_id(creature_desc, "ARCHER"), PLAYER_GOOD);
        if (thing_is_invalid(a) || thing_is_invalid(b))
        {
            rt_check("spawn", false, "no duel");
            rt_done();
            return;
        }
        elemental = a->index;
        archer = b->index;
        init_creature_level(a, 5);
        init_creature_level(b, 9);
        a->move_angle_xy = DEGREES_90;
        b->move_angle_xy = DEGREES_270;
        set_creature_in_combat_to_the_death(a, b, AttckT_Ranged);
        set_creature_in_combat_to_the_death(b, a, AttckT_Ranged);
    }
    const struct Thing *unit = thing_get(elemental);
    const struct Thing *victim = thing_get(archer);
    if (thing_is_creature(unit) && thing_is_creature(victim))
    {
        const struct CreatureControl *cc = creature_control_get_from_thing(unit);
        const int lob = get_id(instance_desc, "BOULDER_THROW");
        const int grab = get_id(instance_desc, "GRAB");
        int mask = (lob > 0 && cc->instance_use_turn[lob] ? 1 : 0) |
                   (grab > 0 && cc->instance_use_turn[grab] ? 2 : 0) |
                   (creature_under_spell_effect(victim, CSAfF_RockGrab) ? 4 : 0);
        if (t < 165 || mask != seen)
            SYNCLOG("Earth duel turn %d: action %d, mask %d, archer hp %ld", t, cc->instance_id, mask, (long)victim->health);
        seen = mask;
    }
    if (t >= 255)
        rt_done();
}

/* Offline, sound enabled. Walk across the camera's normal hearing range
 * and check the actual stone sample on the moving creature's emitter. */
static void rt_earth_walk(void)
{
    static ThingIndex walker;
    static int counter, steps, outer, contacts, cues;
    static MapCoord center;
    const PlayerNumber h = rt_human();
    const int t = game.play_gameturn - 120;
    if (t < 0 || h < 0)
        return;
    if (!walker)
    {
        MapSlabCoord x,y;
        if (!rt_heart_slab(h,&x,&y))
            return;
        y += 5;
        for (int dx=-5; dx<=5; ++dx)
            for (int dy=-1; dy<=1; ++dy)
                rt_slab(h,x+dx,y+dy,SlbT_CLAIMED);
        struct Coord3d pos = {0};
        center = subtile_coord_center(slab_subtile_center(x));
        pos.x.val = center - 13*COORD_PER_STL;
        pos.y.val = subtile_coord_center(slab_subtile_center(y));
        pos.z.val = get_floor_height_at(&pos);
        world_user_view_to(center,pos.y.val);
        const int model = get_id(creature_desc,"EARTH_ELEMENTAL");
        struct Thing *a = model > 0 ? create_creature(&pos,model,h) : INVALID_THING;
        pos.x.val = center + 13*COORD_PER_STL;
        if (!thing_is_creature(a) || !setup_person_move_to_coord(a,&pos,NavRtF_Default))
        {
            rt_check("walk",false,"missing Elemental or walking route");
            rt_done();
            return;
        }
        a->continue_state = CrSt_CreatureDoingNothing;
        walker = a->index;
    }
    struct Thing *a = thing_get(walker);
    if (thing_is_creature(a))
    {
        const struct CreatureControl *cc = creature_control_get_from_thing(a);
        const struct CreatureSound *foot = get_creature_sound(a,CrSnd_Foot);
        const int distance = abs(a->mappos.x.val - center);
        if (counter != cc->footstep_counter)
        {
            ++cues;
            counter = cc->footstep_counter;
            const int playing = S3DEmitterIsPlayingSample(a->snd_emitter_id,creature_sound_unified_id(foot,0));
            rt_value("stride","frame %d distance %d sample %d",a->current_frame,distance,playing);
            if (playing)
            {
                ++steps;
                if (distance >= 10*COORD_PER_STL) ++outer;
                if (a->current_frame == 0 || a->current_frame == 5) ++contacts;
            }
        }
        if (t < 250 && a->mappos.x.val < center + 12*COORD_PER_STL)
            return;
    }
    rt_check("walk",steps >= 20 && outer >= 2 && contacts == steps && steps == cues,
        "%d of %d steps playing, %d beyond ten subtiles, %d on contact frames",steps,cues,outer,contacts);
    rt_done();
}

/* Opposing Elementals have a clear route, ranged openers and immunity to Grab.
 * Start the fight but let combat AI choose every action and movement. */
static void rt_earth_mirror(void)
{
    static ThingIndex pair[2];
    static int throws, fists, grabs, closest = INT_MAX;
    static HitPoints previous, slam_hit;
    static int rock_damage;
    static int dodge;
    const int t = game.play_gameturn;
    const PlayerNumber h = rt_human();
    if (t < 120 || h < 0)
        return;
    const int model = get_id(creature_desc,"EARTH_ELEMENTAL");
    const int lob = get_id(instance_desc,"BOULDER_THROW");
    const int grab = get_id(instance_desc,"GRAB");
    if (!pair[0])
    {
        MapSlabCoord x,y;
        if (model<=0 || lob<=0 || grab<=0 || !rt_heart_slab(h,&x,&y))
        {
            rt_check("approach",false,"missing Earth Elemental or dungeon");
            rt_done();
            return;
        }
        for (int dx=-3; dx<=3; ++dx)
            for (int dy=2; dy<=6; ++dy)
                rt_slab(h,x+dx,y+dy,SlbT_CLAIMED);
        struct Coord3d pos = {0};
        pos.x.val = subtile_coord_center(slab_subtile_center(x)-5);
        pos.y.val = subtile_coord_center(slab_subtile_center(y+4));
        pos.z.val = get_floor_height_at(&pos);
        struct Thing *a = create_creature(&pos,model,h);
        pos.x.val += 11 * COORD_PER_STL;
        struct Thing *b = create_creature(&pos,model,PLAYER_GOOD);
        if (!thing_is_creature(a) || !thing_is_creature(b))
        {
            rt_check("approach",false,"failed to spawn opponents");
            rt_done();
            return;
        }
        pair[0] = a->index;
        pair[1] = b->index;
        init_creature_level(a,29);
        init_creature_level(b,29);
        /* A normal hit on this target would always be dodged. */
        int gem = rt_att_gem(h,WksS_Armour,25,WksP_Displacement,100,0);
        if (gem >= 0 && world_keepsake_slot(h,gem,a,0,"the rule test"))
            dodge = world_keepsake_passive(a,WksP_Displacement);
        previous = a->health;
        a->move_angle_xy = DEGREES_90;
        b->move_angle_xy = DEGREES_270;
        set_creature_in_combat_to_the_death(a,b,AttckT_Melee);
        set_creature_in_combat_to_the_death(b,a,AttckT_Melee);
        if (getenv("KFX_WORLD_SHOTS"))
            world_user_view_to(subtile_coord_center(slab_subtile_center(x)),pos.y.val);
    }
    struct Thing *a = thing_get(pair[0]);
    struct Thing *b = thing_get(pair[1]);
    if (thing_is_creature(a) && thing_is_creature(b))
    {
        const int dist = get_combat_distance(a,b);
        closest = min(closest,dist);
        const HitPoints loss = previous - a->health;
        if (loss > 0 && loss < 1500) rock_damage += loss;
        if (loss == 1500) slam_hit = loss;
        previous = a->health;
        for (int k=0; k<2; ++k)
        {
            const struct CreatureControl *cc = creature_control_get_from_thing(thing_get(pair[k]));
            if (cc->instance_use_turn[lob])
                throws |= 1<<k;
            if (cc->instance_id==grab)
                grabs++;
            if (cc->instance_use_turn[CrInst_SWING_WEAPON_FIST])
                fists |= 1<<k;
        }
        if (t < 275 && fists != 3)
            return;
    }
    rt_check("impact",dodge==100 && rock_damage==0 && slam_hit==1500,
        "Displacement %d%%, projectile damage %d, Shatter %d",dodge,rock_damage,slam_hit);
    rt_check("opener",throws==3 && grabs==0,"boulder mask %d, turns attempting immune Grab %d",throws,grabs);
    rt_check("approach",closest<=284 && fists==3,"closest combat distance %d, fist mask %d",closest,fists);
    rt_done();
}

/* A line of enemies with a friendly unit in it. All actors are stationary
 * during measurement. Release them afterwards for the normal combat AI. */
/* Endless world: verify actual digger selection and casting at a Black Heart.
 * The local yard is a separate play fixture. It gives the human player two Hands. */
static void rt_crawling_hand(void)
{
    const PlayerNumber h = rt_human();
    MapSlabCoord x, y;
    if (game.play_gameturn < 120 || h < 0 || !rt_heart_slab(h,&x,&y)) return;
    const int m = get_id(creature_desc,"CRAWLING_HAND"), imp = get_id(creature_desc,"IMP");
    if (m <= 0 || imp <= 0)
    {
        rt_check("kit",false,"missing Crawling Hand or Imp");
        rt_done();
        return;
    }
    if (!strcmp(rt_scen()->name,"handyard"))
    {
        for (int dx=-4; dx<=4; ++dx)
            for (int dy=2; dy<=6; ++dy)
                rt_slab(h,x+dx,y+dy,dx==4 ? SlbT_GOLD : SlbT_CLAIMED);
        for (int k=0; k<2; ++k)
        {
            struct Coord3d pos = {0};
            pos.x.val = subtile_coord_center(slab_subtile_center(x-1));
            pos.y.val = subtile_coord_center(slab_subtile_center(y+3+k*2));
            pos.z.val = get_floor_height_at(&pos);
            struct Thing *c = create_creature(&pos,m,h);
            if (!thing_is_creature(c)) continue;
            if (k) init_creature_level(c,2);
            c->move_angle_xy = DEGREES_90;
            SYNCLOG("Hand yard: model %d worker %d level %d",m,c->index,k?3:1);
        }
        for (int dy=2; dy<=6; ++dy)
            tag_blocks_for_digging_in_area(slab_subtile_center(x+4),slab_subtile_center(y+dy),h);
        world_user_view_to(subtile_coord_center(slab_subtile_center(x)),subtile_coord_center(slab_subtile_center(y+4)));
        rt_done();
        return;
    }
    if (game.play_gameturn < 200) return;
    PlayerNumber p;
    for (p=0; p<PLAYERS_COUNT; ++p)
        if (undead_keeper(p) && rt_heart_slab(p,&x,&y)) break;
    if (p==PLAYERS_COUNT && game.play_gameturn < 310) return;
    const struct CreatureModelConfig *a=creature_stats_get(m), *b=creature_stats_get(imp);
    rt_check("kit",a->health==70 && a->base_speed==102 && a->dexterity==64 && a->defense==6 &&
        a->strength==b->strength && a->gold_hold==b->gold_hold && (a->model_flags & CMF_IsSpecDigger) &&
        !memcmp(a->learned_instance_id,b->learned_instance_id,sizeof(a->learned_instance_id)) &&
        !memcmp(a->learned_instance_level,b->learned_instance_level,sizeof(a->learned_instance_level)),
        "hp %d speed %d dex %d def %d",a->health,a->base_speed,a->dexterity,a->defense);
    rt_check("keepers",get_players_special_digger_model(h)==imp && p<PLAYERS_COUNT && get_players_special_digger_model(p)==m,
        "player %d Black %d expected %d / %d",get_players_special_digger_model(h),
        p<PLAYERS_COUNT ? get_players_special_digger_model(p) : 0,imp,m);
    if (p<PLAYERS_COUNT)
    {
        struct Dungeon *d=get_dungeon(p);
        const int count=d->num_active_diggers;
        const int result=magic_use_power_on_subtile(p,PwrK_MKDIGGER,0,slab_subtile_center(x)+2,
            slab_subtile_center(y),PwCast_Unrevealed,PwMod_CastForFree);
        const struct Thing *worker=thing_get(d->digger_list_start);
        rt_check("summon",result==Lb_SUCCESS && d->num_active_diggers==count+1 && thing_is_creature(worker) &&
            worker->model==m && worker->owner==p && undead_room(m)==RoK_NONE,
            "cast %d diggers %d to %d model %d",result,count,d->num_active_diggers,thing_is_creature(worker)?worker->model:0);
    }
    else rt_check("summon",false,"Blackglass did not load");
    rt_done();
}

static TbBool rt_wisp_glow(const struct Thing *w)
{
    return light_is_light_allocated(w->light_id) && game.lish.lights[w->light_id].radius == 2*COORD_PER_STL &&
        light_get_light_intensity(w->light_id) == 20;
}

static void rt_wisp(void)
{
    static ThingIndex ids[8];
    static HitPoints hp[8];
    static int seen_shock, seen_bolt, reflected;
    const int t = game.play_gameturn-120;
    const PlayerNumber p = rt_human();
    MapSlabCoord x,y;
    if (t<0 || p<0 || !rt_heart_slab(p,&x,&y))
        return;
    const int model = get_id(creature_desc,"WILL_O_WISP");
    const int shock = get_id(instance_desc,"SHOCK"), bolt = get_id(instance_desc,"LIGHTNING_BOLT");
    if (model<=0 || shock<=0 || bolt<=0)
    {
        rt_check("kit",false,"missing Will-O-Wisp mod");
        rt_done();
        return;
    }
    if (!ids[0])
    {
        for (int dx=-4; dx<=4; ++dx)
            for (int dy=2; dy<=6; ++dy)
                rt_slab(p,x+dx,y+dy,dx==3 ? SlbT_ROCK : SlbT_CLAIMED);
        if (getenv("KFX_WORLD_SHOTS"))
            world_user_view_to(subtile_coord_center(slab_subtile_center(x)),subtile_coord_center(slab_subtile_center(y+5)));
        for (int k=0; k<8; ++k)
        {
            const int offsets[] = {0,3,5,7,9,11,6,8};
            struct Coord3d at = {0};
            at.x.val = subtile_coord_center(slab_subtile_center(x-2)+offsets[k]);
            at.y.val = subtile_coord_center(slab_subtile_center(y+4)+(k==7?3:0));
            at.z.val = get_floor_height_at(&at);
            struct Thing *c = create_creature(&at,k ? get_id(creature_desc,k==6 ? "FLY" : "ARCHER") : model,
                (k==0 || k==6) ? p : PLAYER_GOOD);
            if (!thing_is_creature(c))
            {
                rt_check("kit",false,"spawn %d",k);
                rt_done();
                return;
            }
            ids[k] = c->index;
            if (k) init_creature_level(c,9);
            c->move_angle_xy = k ? DEGREES_270 : DEGREES_90;
            creature_control_get_from_thing(c)->stopped_for_hand_turns = 78;
            hp[k] = c->health;
        }
        struct Thing *w = thing_get(ids[0]);
        const struct CreatureModelConfig *cfg = creature_stats_get(model);
        const struct CreatureModelConfig *fly = creature_stats_get(get_id(creature_desc,"FLY"));
        rt_check("kit",cfg->strength==fly->strength && cfg->health==fly->health && cfg->base_speed==fly->base_speed &&
            cfg->luck==fly->luck && undead_room(model)!=RoK_NONE && (w->movement_flags & TMvF_Flying) && w->light_id &&
            get_anim_id_("WISP_LIGHT")>0 && get_anim_id_("WISP_ARC")>0,
            "health %d strength %d speed %d light %d",cfg->health,cfg->strength,cfg->base_speed,w->light_id);
        const TbBool spawn = rt_wisp_glow(w);
        if (light_is_light_allocated(w->light_id))
        {
            game.lish.lights[w->light_id].radius = 20*COORD_PER_STL;
            light_set_light_intensity(w->light_id,56);
            restore_wisp_lights();
        }
        rt_check("glow",spawn && rt_wisp_glow(w),"spawn %d, old light corrected %d",spawn,rt_wisp_glow(w));
        TbBool levels = true;
        for (int level=1; level<=10; ++level)
        {
            init_creature_level(w,level-1);
            levels &= creature_instance_is_available(w,shock) &&
                !!creature_instance_is_available(w,CrInst_FREEZE)==(level>=7) &&
                !!creature_instance_is_available(w,bolt)==(level>=10);
        }
        rt_check("levels",levels,"Shock 1, Freeze 7, Lightning Bolt 10");
    }
    struct Thing *w = thing_get(ids[0]);
    if (t==10)
        thing_fire_shot(w,thing_get(ids[2]),get_instance_shot_model(shock),1,THit_CrtrsOnlyNotOwn);
    if (t==20)
    {
        rt_check("range",thing_get(ids[2])->health==hp[2] && !seen_shock,"no Shock at five subtiles");
        thing_fire_shot(w,thing_get(ids[1]),get_instance_shot_model(shock),1,THit_CrtrsOnlyNotOwn);
    }
    if (t==35)
    {
        const int loss = hp[1]-thing_get(ids[1])->health;
        const int strength = calculate_correct_creature_strength(thing_get(ids[6]));
        const int pass = 256-calculate_correct_creature_armour(thing_get(ids[1]));
        rt_check("shock",seen_shock && (loss==strength*pass/256 || loss==2*strength*pass/256),
            "one slab, damage %d vs Fly after armour %d (critical %d), arc %d",
            loss,strength*pass/256,2*strength*pass/256,seen_shock);
        hp[1] = thing_get(ids[1])->health;
    }
    if (t==45)
        thing_fire_shot(w,thing_get(ids[1]),get_instance_shot_model(bolt),1,THit_CrtrsOnlyNotOwn);
    for (ThingIndex i=get_list_for_thing_class(TCls_EffectElem)->index; i; )
    {
        const struct Thing *e=thing_get(i);
        i=e->next_of_class;
        if (e->model==get_id(effectelem_desc,"EFFECTELEMENT_WISP_SHOCK")) seen_shock++;
        if (e->model==get_id(effectelem_desc,"EFFECTELEMENT_WISP_BOLT"))
        {
            seen_bolt++;
            reflected |= e->shot.originpos.x.val < e->mappos.x.val;
        }
    }
    if (t==65)
    {
        const int damage = hp[1]-thing_get(ids[1])->health;
        int hits=0;
        for (int k=1; k<=5; ++k)
            hits += hp[k]-thing_get(ids[k])->health==damage && damage>0;
        rt_check("pierce",hits==5 && seen_bolt && reflected,"equal hits %d, damage %d, trail %d, bounce %d",
            hits,damage,seen_bolt,reflected);
        rt_check("spare",thing_get(ids[6])->health==hp[6] && thing_get(ids[7])->health==hp[7],"friendly and off-axis");
        for (int k=1; k<=7; ++k)
            creature_control_get_from_thing(thing_get(ids[k]))->stopped_for_hand_turns = 110;
        creature_control_get_from_thing(w)->stopped_for_hand_turns = 0;
        set_creature_in_combat_to_the_death(w,thing_get(ids[1]),AttckT_Melee);
    }
    if (t>=145)
    {
        const struct CreatureControl *cc=creature_control_get_from_thing(w);
        rt_check("ai",cc->instance_use_turn[shock] && cc->instance_use_turn[bolt],
            "natural combat Shock %lu Lightning Bolt %lu", (unsigned long)cc->instance_use_turn[shock],
            (unsigned long)cc->instance_use_turn[bolt]);
        const TbBool held = place_thing_in_power_hand(w,p) && !w->light_id;
        const TbBool dropped = held && dump_first_held_thing_on_map(p,slab_subtile_center(x),slab_subtile_center(y+4),true);
        rt_check("drop",dropped && rt_wisp_glow(w),"held %d dropped %d local glow %d",held,dropped,rt_wisp_glow(w));
        rt_done();
    }
}

/* A real melee duel. Keep the defender looking east so the return has
 * a known rear side. Retry missed ordinary swipes without waiting 12 s. */
static void rt_shadow(void)
{
    static ThingIndex actor, foe;
    static int start_x, original_hp, strength, drain, hidden, back, health_before, raised, slam;
    static int death, nearby_hp, wind_playing;
    const int turn = game.play_gameturn;
    const PlayerNumber p = rt_human();
    if (p < 0 || turn < 100) return;
    const int kind = get_id(creature_desc,"SHADOW");
    const int swipe = get_id(instance_desc,"DRAINING_SWIPE");
    const int vanish = get_id(instance_desc,"VANISH");
    if (kind <= 0 || swipe <= 0 || vanish <= 0)
    {
        rt_check("kit",false,"missing Shadow mod");
        rt_done();
        return;
    }
    if (!actor)
    {
        MapSlabCoord x,y;
        if (!rt_heart_slab(p,&x,&y)) return;
        for (int dx=-3;dx<=3;dx++)
            for (int dy=2;dy<=6;dy++) rt_slab(p,x+dx,y+dy,SlbT_CLAIMED);
        struct Coord3d pos={0};
        pos.x.val=subtile_coord_center(slab_subtile_center(x));
        pos.y.val=subtile_coord_center(slab_subtile_center(y+4));
        pos.z.val=get_floor_height_at(&pos);
        struct InitLight lamp={0};
        lamp.radius=7*COORD_PER_STL;
        lamp.intensity=19;
        lamp.mappos=pos;
        lamp.mappos.z.val=3*COORD_PER_STL;
        light_create_light(&lamp);
        if (getenv("KFX_WORLD_SHOTS")) world_user_view_to(pos.x.val,pos.y.val);
        struct Thing *v=create_creature(&pos,get_id(creature_desc,"GIANT"),PLAYER_GOOD);
        pos.x.val+=320;
        pos.z.val+=NORMAL_FLYING_ALTITUDE;
        struct Thing *a=create_creature(&pos,kind,p);
        if (!thing_exists(v) || !thing_exists(a))
        {
            rt_check("kit",false,"creation failed");
            rt_done();
            return;
        }
        actor=a->index;
        foe=v->index;
        init_creature_level(v,11);
        original_hp=creature_control_get_from_thing(v)->max_health;
        strength=calculate_correct_creature_strength(v);
        init_creature_level(a,1);
        int early=creature_instance_is_available(a,swipe);
        init_creature_level(a,2);
        int learned=creature_instance_is_available(a,swipe);
        init_creature_level(a,4);
        early+=creature_instance_is_available(a,vanish);
        init_creature_level(a,5);
        struct CreatureModelConfig *stats=creature_stats_get(kind);
        struct CreatureModelConfig *bug=creature_stats_get(get_id(creature_desc,"BUG"));
        rt_check("kit",!early && learned && creature_instance_is_available(a,vanish) &&
            creature_instance_is_available(a,CrInst_SWING_WEAPON_FIST) && (a->movement_flags & TMvF_Flying) &&
            stats->health==bug->health && stats->strength==bug->strength && stats->dexterity==bug->dexterity &&
            stats->armour==bug->armour && stats->defense==bug->defense && get_anim_id_("SHADOW_MIST")>0,
            "early %d, swipe at 3 %d, vanish at 6 %d, flying %d",early,learned,creature_instance_is_available(a,vanish),
            !!(a->movement_flags & TMvF_Flying));
        v->move_angle_xy=DEGREES_90;
        a->move_angle_xy=DEGREES_270;
        set_creature_in_combat_to_the_death(a,v,AttckT_Melee);
        rt_check("choice",get_best_melee_offensive_weapon(a,120)==swipe && creature_opportunity_attack(a,vanish) &&
            !creature_opportunity_attack(a,swipe) && !creature_opportunity_attack(a,CrInst_SWING_WEAPON_FIST),
            "selected %d, swipe %d, vanish %d",get_best_melee_offensive_weapon(a,120),swipe,vanish);
        set_creature_instance(a,swipe,foe,NULL);
    }
    struct Thing *a=thing_get(actor), *v=thing_get(foe);
    if (death)
    {
        if (!thing_is_creature(v) || v->health < nearby_hp)
        {
            rt_check("burst",false,"nearby Giant took damage at age %d",turn-death);
            rt_done();
            return;
        }
        creature_control_get_from_thing(v)->stopped_for_hand_turns=4;
        if (turn - death >= 32)
        {
            int fog=get_anim_id_("SHADOW_BURST");
            int frames=fog > 0 ? keepersprite_frames(fog) : 0;
            rt_check("burst",frames==28 && v->health==nearby_hp,
                "mist frames %d, nearby Giant HP %d to %d",frames,nearby_hp,v->health);
            rt_done();
        }
        return;
    }
    if (!thing_is_creature(a) || !thing_is_creature(v) || turn > 700)
    {
        rt_check("duel",false,"lost actor or timeout, drain %d hidden %d return %d",drain,hidden,back);
        rt_done();
        return;
    }
    struct CreatureControl *ac=creature_control_get_from_thing(a), *vc=creature_control_get_from_thing(v);
    vc->stopped_for_hand_turns=4;
    vc->frozen_on_hit=3;
    v->move_angle_xy=DEGREES_90;
    if (ac->instance_id==swipe)
    {
        raised |= a->current_frame==7;
        slam |= a->current_frame==10;
    }
    if (!drain && vc->exp_level==10)
    {
        drain=turn;
        rt_check("loss",vc->max_health<original_hp && calculate_correct_creature_strength(v)<strength &&
            vc->max_health==calculate_correct_creature_max_health(v) && raised && slam,
            "level 12 to 11, max health %d to %d, strength %d to %ld, poses %d/%d",original_hp,vc->max_health,
            strength,calculate_correct_creature_strength(v),raised,slam);
    }
    if (!drain && ac->instance_use_turn[swipe] && ac->inst_turn>=13)
    {
        ac->instance_use_turn[swipe]=0;
        set_creature_instance(a,swipe,foe,NULL);
    }
    const SoundSmplTblID wind=sound_manager_get_id("SHADOW_VANISH_WIND");
    if (ac->vanish_target && !wind_playing && wind>0 && turn-(int)ac->vanish_started<=2)
        wind_playing=S3DEmitterIsPlayingSample(a->snd_emitter_id,wind);
    if (!ac->instance_use_turn[vanish]) start_x=a->mappos.x.val;
    else if (!hidden && creature_is_invisible(a))
    {
        hidden=turn;
        rt_check("fade",turn-(int)ac->instance_use_turn[vanish]==20 && a->mappos.x.val>start_x &&
            !thing_is_shootable(a,PLAYER_GOOD,HitTF_EnemyCreatures) && !creature_will_attack_creature(v,a),
            "retreated %d, fade %d turns",a->mappos.x.val-start_x,turn-(int)ac->instance_use_turn[vanish]);
    }
    if (hidden && !back && !creature_is_invisible(a))
    {
        back=turn;
        rt_check("return",back-hidden==3*turns_per_second && a->mappos.x.val<v->mappos.x.val &&
            v->health<health_before && thing_is_shootable(a,PLAYER_GOOD,HitTF_EnemyCreatures),
            "hidden %d turns, rear offset %d, HP %d to %d",back-hidden,v->mappos.x.val-a->mappos.x.val,health_before,v->health);
    }
    health_before=v->health;
    if (drain && (vc->exp_level!=10 || turn-drain>=10*turns_per_second))
    {
        rt_check("restore",turn-drain==10*turns_per_second && vc->exp_level==11 && vc->max_health==original_hp &&
            calculate_correct_creature_strength(v)==strength && back>hidden && hidden>drain,
            "elapsed %d level %d max HP %d strength %ld",turn-drain,vc->exp_level+1,vc->max_health,calculate_correct_creature_strength(v));
        death=turn;
        nearby_hp=v->health;
        struct Thing *body=kill_creature(a,INVALID_THING,-1,CrDed_NoUnconscious);
        if (!thing_exists(body) || body->class_id!=TCls_DeadCreature || body->active_state!=DCrSt_Dying)
        {
            rt_check("burst",false,"missing Shadow death");
            rt_done();
            return;
        }
        const struct CreatureSound *die=get_creature_sound(body,CrSnd_Die);
        const int blast=playing_creature_sound(body,CrSnd_Die);
        /* A soundless server only registers the two samples. Check live emitters in a local audio run. */
        const int listen=!netstate_dedicated() && !SoundDisabled && getenv("KFX_SOUND_BANKLOG")!=NULL;
        rt_check("audio",wind>0 && die->index<0 && die->count==1 && creature_sound_unified_id(die,0)!=wind &&
            (!listen || (wind_playing && blast)), "wind %d death %d checking emitters %d playing %d/%d",
            wind,die->index,listen,wind_playing,blast);
    }
}

/* One real, unaccelerated casting animation. The stationary test targets
 * bracket both edges of the arc, the range limit and the caster's back. */
/* Endless world. Observe real spell casts, collision, armour and the damage buffer. */
static void rt_wight(void)
{
    static ThingIndex ids[4];
    static int hp[4], cast, struck, contact, before, arc, before_hit;
    const int now=game.play_gameturn;
    const PlayerNumber p=rt_human();
    if (p<0 || now<100) return;
    const int kind=get_id(creature_desc,"WIGHT"), aura=get_id(instance_desc,"DEATH_AURA");
    const int touch=get_id(instance_desc,"GHOUL_TOUCH"), bolt=get_id(instance_desc,"NECROTIC_BLAST");
    if (kind<=0 || aura<=0 || touch<=0 || bolt<=0) { rt_check("kit",false,"missing mod"); rt_done(); return; }
    if (!ids[0])
    {
        MapSlabCoord x,y;
        if (!rt_heart_slab(p,&x,&y)) return;
        for (int dx=-3;dx<=4;dx++) for (int dy=2;dy<=6;dy++) rt_slab(p,x+dx,y+dy,SlbT_CLAIMED);
        struct Coord3d pos={0};
        pos.x.val=subtile_coord_center(slab_subtile_center(x));
        pos.y.val=subtile_coord_center(slab_subtile_center(y+4));
        pos.z.val=get_floor_height_at(&pos);
        struct InitLight lamp={0};
        lamp.radius=11*COORD_PER_STL; lamp.intensity=23; lamp.mappos=pos; lamp.mappos.z.val=3*COORD_PER_STL;
        light_create_light(&lamp);
        if (getenv("KFX_WORLD_SHOTS")) world_user_view_to(pos.x.val+320,pos.y.val);
        const int offsets[4][2]={{0,0},{900,0},{2080,0},{0,660}};
        for (int i=0;i<4;i++)
        {
            struct Coord3d at=pos;
            at.x.val+=offsets[i][0]; at.y.val+=offsets[i][1];
            struct Thing *c=create_creature(&at,i ? get_id(creature_desc,"GIANT") : kind,(i==0 || i==3) ? p : PLAYER_GOOD);
            if (!thing_exists(c)) { rt_check("kit",false,"creation failed"); rt_done(); return; }
            ids[i]=c->index;
            if (i==0)
            {
                init_creature_level(c,1);
                int good=!creature_instance_is_available(c,aura);
                init_creature_level(c,2);
                good &= creature_instance_is_available(c,aura);
                init_creature_level(c,5);
                good &= !creature_instance_is_available(c,touch);
                init_creature_level(c,6);
                good &= creature_instance_is_available(c,touch);
                init_creature_level(c,8);
                good &= !creature_instance_is_available(c,bolt);
                init_creature_level(c,9);
                const struct CreatureModelConfig *w=creature_stats_get(kind), *tr=creature_stats_get(get_id(creature_desc,"TROLL"));
                rt_check("kit",good && creature_instance_is_available(c,bolt) && w->health==tr->health &&
                    w->job_primary==tr->job_primary && w->manufacture_value==4 && undead_room(kind)==RoK_WORKSHOP &&
                    get_anim_id_("WIGHT_ATTACK")>0,"levels, attack sprite and Workshop %d",w->manufacture_value);
            }
            else init_creature_level(c,11);
            hp[i]=c->health;
        }
        struct Thing *actor=thing_get(ids[0]);
        actor->move_angle_xy=DEGREES_90;
        const int selected=get_best_melee_offensive_weapon(actor,120);
        rt_check("choice",selected==aura,"opens with %d, aura %d",selected,aura);
        set_creature_instance(actor,aura,0,NULL);
    }
    struct Thing *a=thing_get(ids[0]), *v=thing_get(ids[1]), *far=thing_get(ids[2]), *friend_t=thing_get(ids[3]);
    if (!thing_is_creature(a) || !thing_is_creature(v) || !thing_is_creature(far) || !thing_is_creature(friend_t) || now>360)
    { rt_check("duel",false,"lost unit or timeout"); rt_done(); return; }
    struct CreatureControl *ac=creature_control_get_from_thing(a), *vc=creature_control_get_from_thing(v);
    for (int i=0;i<4;i++)
    {
        struct CreatureControl *cc=creature_control_get_from_thing(thing_get(ids[i]));
        if (i!=3 || !struck || now-struck<82) cc->stopped_for_hand_turns=3;
    }
    // Hold the actors in place and advance the requested combat action once per turn.
    if (ac->instance_id) process_creature_instance(a);
    if (!cast && ac->death_aura_until)
    {
        cast=ac->death_aura_cast;
        rt_check("aura",ac->death_aura_until-cast==1080 && ac->false_life==100,
            "duration %d, false HP %d",(int)ac->death_aura_until-cast,ac->false_life);
        int health=a->health;
        apply_fixed_spell_damage(a,75,PLAYER_GOOD);
        int kept=health==a->health && ac->false_life==25;
        apply_fixed_spell_damage(a,42,PLAYER_GOOD);
        rt_check("buffer",kept && health-a->health==17 && !ac->false_life,"75 + 42 cost %d real HP",health-a->health);
    }
    if (!cast) return;
    const int age=now-cast;
    if (age==39) before=v->health;
    if (age==41)
    {
        rt_check("pulse",before==hp[1] && hp[1]-v->health==10 && hp[2]==far->health && hp[3]==friend_t->health,
            "near %d far %d ally %d",hp[1]-v->health,hp[2]-far->health,hp[3]-friend_t->health);
        struct Coord3d away=a->mappos; away.y.val-=730;
        move_thing_in_map(v,&away);
        set_creature_instance(a,bolt,far->index,NULL);
    }
    if (age>41 && age<75)
    {
        const struct StructureList *list=get_list_for_thing_class(TCls_Shot);
        struct Thing *s=thing_get(list->index);
        if (thing_is_shot(s) && s->model==get_id(shot_desc,"SHOT_NECROTIC_BLAST"))
        {
            const int offset=s->mappos.y.val-a->mappos.y.val;
            SYNCLOG("Wight helix turn %d, side %d, height %d",age,offset,(int)s->mappos.z.val);
            if (offset>32) arc|=1;
            if (offset< -32) arc|=2;
        }
    }
    if (age==76)
    {
        rt_check("blast",hp[2]-far->health==200 && arc==3,"damage %d, spiral sides %d",hp[2]-far->health,arc);
        struct Coord3d nearpos=a->mappos;nearpos.x.val+=310;
        move_thing_in_map(v,&nearpos);
        a->move_angle_xy=DEGREES_90;
        set_creature_instance(a,touch,v->index,NULL);
    }
    if (age>=85 && !struck)
    {
        if (vc->ghoul_touch_until)
        {
            struck=now;
            rt_check("touch",before_hit>v->health && vc->ghoul_touch_until-now>=79 && vc->ghoul_touch_until-now<=80,
                "melee %d, hold %d",before_hit-v->health,(int)vc->ghoul_touch_until-now);
            contact=v->mappos.x.val;
        }
        else if (age>97)
        {
            // Use the actual hit roll. Misses must leave the victim mobile.
            struct Coord3d t=v->mappos;
            struct Thing *s=create_shot(&t,get_id(shot_desc,"SHOT_GHOUL_TOUCH"),p);
            if (thing_exists(s))
            {
                before_hit=v->health;
                s->parent_idx=a->index; s->shot.damage=40; s->shot.dexterity=255;
                s->shot.hit_type=THit_CrtrsOnlyNotOwn;
                shot_hit_creature_at(s,v,&t);
                if (thing_exists(s) && thing_is_shot(s)) delete_thing_structure(s,0);
            }
        }
        if (!vc->ghoul_touch_until) before_hit=v->health;
    }
    if (struck)
    {
        if (now-struck<78) { vc->stopped_for_hand_turns=0; vc->move_speed=32; }
        if (now-struck==77) rt_check("still",v->mappos.x.val==contact && vc->ghoul_touch_until!=0,"movement %d",v->mappos.x.val-contact);
        if (now-struck==82)
        {
            rt_check("released",vc->ghoul_touch_until==0,"timer %d",(int)vc->ghoul_touch_until);
            // Let the AI choose and execute a cast independently of the directed tests.
            struct Coord3d pt=a->mappos;
            pt.x.val-=560;
            struct Thing *smith=create_creature(&pt,kind,p);
            if (!thing_exists(smith)) { rt_check("auto",false,"creation failed"); rt_done(); return; }
            init_creature_level(smith,2);
            set_creature_in_combat_to_the_death(smith,v,AttckT_Melee);
            ids[3]=smith->index;
        }
        if (now-struck==113)
        {
            struct CreatureControl *smith=creature_control_get_from_thing(friend_t);
            rt_check("auto",smith->false_life==100 && smith->death_aura_until-smith->death_aura_cast==660,
                "level 3 release %d duration %d HP %d",(int)smith->death_aura_cast,
                (int)(smith->death_aura_until-smith->death_aura_cast),smith->false_life);
            rt_done();
        }
    }
}

static void rt_shatter(void)
{
    static ThingIndex indices[8];
    static HitPoints hp[8];
    static int raised, planted, shook, peak, spires, furthest;
    const int t = game.play_gameturn;
    PlayerNumber p = rt_human();
    MapSlabCoord x,y;
    if (t < 120 || p < 0 || !rt_heart_slab(p,&x,&y))
        return;
    const int slam = get_id(instance_desc,"SHATTER");
    const int earth = get_id(creature_desc,"EARTH_ELEMENTAL");
    if (slam <= 0 || earth <= 0)
    {
        rt_check("unlock",false,"Shatter or Earth Elemental missing");
        rt_done();
        return;
    }
    if (!indices[0])
    {
        for (int dx=-4; dx<=4; ++dx)
            for (int dy=2; dy<=6; ++dy)
                rt_slab(p,x+dx,y+dy,SlbT_CLAIMED);
        for (int dx=-2; dx<=2; dx+=2)
        {
            struct InitLight lamp = {0};
            lamp.radius = 7 * COORD_PER_STL;
            lamp.intensity = 45;
            lamp.mappos.x.val = subtile_coord_center(slab_subtile_center(x+dx));
            lamp.mappos.y.val = subtile_coord_center(slab_subtile_center(y+4));
            lamp.mappos.z.val = 3 * COORD_PER_STL;
            light_create_light(&lamp);
        }
        if (getenv("KFX_WORLD_SHOTS"))
            world_user_view_to(subtile_coord_center(slab_subtile_center(x)),subtile_coord_center(slab_subtile_center(y+4)));
        PlayerNumber ally;
        for (ally = 0; ally < PLAYERS_COUNT; ++ally)
            if (ally != p && is_active_keeper(get_player(ally)) && thing_exists(find_players_dungeon_heart(ally)))
                break;
        if (ally == PLAYERS_COUNT || !set_ally_with_player(p,ally,true) || !set_ally_with_player(ally,p,true))
        {
            rt_check("cone",false,"need a second keeper for the allied target");
            rt_done();
            return;
        }
        const int offset[][2]={{0,0},{4,0},{7,-3},{9,0},{10,2},{-3,0},{4,5},{7,3}};
        for (int k=0; k<8; ++k)
        {
            struct Coord3d at = {0};
            at.x.val = subtile_coord_center(slab_subtile_center(x-2)+offset[k][0]);
            at.y.val = subtile_coord_center(slab_subtile_center(y+4)+offset[k][1]);
            at.z.val = get_floor_height_at(&at);
            const PlayerNumber owner = (k==0 || k==2) ? p : (k==7 ? ally : PLAYER_GOOD);
            struct Thing *c = create_creature(&at,k ? get_id(creature_desc,"GIANT") : earth,owner);
            if (!thing_is_creature(c))
            {
                rt_check("spawn",false,"actor %d",k);
                rt_done();
                return;
            }
            indices[k]=c->index;
            if (k)
                creature_control_get_from_thing(c)->stopped_for_hand_turns = 70;
            else
            {
                init_creature_level(c,8);
                const TbBool locked = !creature_instance_is_available(c,slam);
                init_creature_level(c,9);
                rt_check("unlock",locked && creature_instance_is_available(c,slam),"level 9 locked %d, level 10 learned %d",
                    locked,creature_instance_is_available(c,slam));
            }
            /* Keep the targets alive so we can measure the full hit. */
            init_creature_level(c,29);
            hp[k] = c->health;
        }
        struct Thing *actor = thing_get(indices[0]);
        actor->move_angle_xy = DEGREES_90;
        const int portrait = get_icon_id("ELEM_PORTRAIT");
        const int icon = get_icon_id("ELEM_ICON");
        const struct CreatureSound *step = get_creature_sound(actor,CrSnd_Foot);
        const struct CreatureSound *hit = get_creature_sound(actor,CrSnd_Hit);
        const struct CreatureSound *die = get_creature_sound(actor,CrSnd_Die);
        rt_check("art",portrait>0 && icon>0 && portrait!=icon &&
            get_creature_model_graphics(earth,CGI_QuerySymbol)==portrait &&
            get_creature_model_graphics(earth,CGI_HandSymbol)==icon &&
            step->index<0 && hit->index<0 && die->index<0 && sound_manager_get_id("EARTH_SMASH")>0,
            "portrait %d hand %d samples %d %d %d %d",portrait,icon,step->index,hit->index,die->index,sound_manager_get_id("EARTH_SMASH"));
        const int chosen=get_best_melee_offensive_weapon(actor,100);
        const int reach = 3 * COORD_PER_SLB;
        rt_check("choice",chosen==slam && get_best_ranged_offensive_weapon(actor,reach)==slam &&
            get_best_ranged_offensive_weapon(actor,reach+1)!=slam &&
            creature_instance_is_available(actor,get_id(instance_desc,"BOULDER_THROW")) &&
            creature_instance_is_available(actor,get_id(instance_desc,"GRAB")), "level 30, weapon %d vs %d",chosen,slam);
        set_creature_in_combat_to_the_death(actor,thing_get(indices[1]),AttckT_Ranged);
        set_creature_instance(actor,slam,indices[1],NULL);
    }
    struct Thing *actor = thing_get(indices[0]);
    const struct CreatureControl *cc = creature_control_get_from_thing(actor);
    if (cc->instance_id == slam && cc->inst_turn > 0)
    {
        shook += world_boss_tremble(&actor->mappos)>0;
        if (actor->anim_sprite == get_anim_id_("ELEM_SLAM") && keepersprite_rotable(actor->anim_sprite) && actor->max_frames == 12)
        {
            raised += actor->current_frame==5;
            planted += actor->current_frame==8;
        }
    }
    int count=0;
    const int anim = get_anim_id_("WB_SPIRE");
    for (ThingIndex i=get_list_for_thing_class(TCls_EffectElem)->index; i; )
    {
        const struct Thing *e=thing_get(i);
        i=e->next_of_class;
        if (e->anim_sprite==anim)
        {
            count++;
            furthest=max(furthest,get_2d_distance(&actor->mappos,&e->mappos));
            peak=max(peak,(int)e->sprite_size);
        }
    }
    spires=max(spires,count);
    if (t < 156)
        return;
    int loss[8];
    for (int k=0; k<8; k++)
        loss[k]=hp[k]-thing_get(indices[k])->health;
    rt_check("cone",!loss[0] && loss[1]==1500 && !loss[2] && loss[3]==1500 && !loss[4] && !loss[5] && !loss[6] && !loss[7] &&
        players_are_mutual_allies(p,thing_get(indices[7])->owner),
        "caster %d enemy %d own %d edge %d outside %d rear %d side %d ally %d",
        loss[0],loss[1],loss[2],loss[3],loss[4],loss[5],loss[6],loss[7]);
    rt_check("animation",raised && planted>=15 && shook>=35,"raised %d planted %d shaking %d turns",raised,planted,shook);
    rt_check("rocks",spires==15 && peak>=1100 && furthest>2*COORD_PER_SLB && furthest<=3*COORD_PER_SLB,
        "spires %d peak %d furthest %d",spires,peak,furthest);
    const GameTurn impact = cc->instance_use_turn[slam];
    rt_check("cooldown",impact && !creature_instance_has_reset_at(actor,cc,slam,impact+399) &&
        creature_instance_has_reset_at(actor,cc,slam,impact+400),"impact turn %ld",(long)impact);
    rt_done();
}

static void rt_earth_server(void)
{
    const PlayerNumber h = rt_human();
    if (h < 0 || game.play_gameturn < 120)
        return;
    MapSlabCoord x, y;
    if (!rt_heart_slab(h, &x, &y))
        return;
    for (int dx = -2; dx <= 2; ++dx)
        for (int dy = 2; dy <= 4; ++dy)
            rt_slab(h, x+dx, y+dy, SlbT_CLAIMED);
    const int model = get_id(creature_desc, "EARTH_ELEMENTAL");
    const TbBool mod = model > 0;
    const int rock = get_id(shot_desc, mod ? "SHOT_EARTH_BOULDER" : "SHOT_ARROW");
    const int spell = get_id(spell_desc, mod ? "SPELL_ROCK_GRAB" : "SPELL_SIGHT");
    const int lob = get_id(instance_desc, mod ? "BOULDER_THROW" : "FIRE_ARROW");
    const int grab = get_id(instance_desc, mod ? "GRAB" : "FREEZE");
    struct Coord3d pos = {0};
    pos.x.val = subtile_coord_center(slab_subtile_center(x-1));
    pos.y.val = subtile_coord_center(slab_subtile_center(y+2));
    pos.z.val = COORD_PER_STL;
    struct Thing *unit = create_creature(&pos, mod ? model : get_id(creature_desc, "GIANT"), h);
    pos.x.val += 7 * COORD_PER_STL;
    struct Thing *foe = create_creature(&pos, get_id(creature_desc, "ARCHER"), PLAYER_GOOD);
    if (thing_is_invalid(unit) || thing_is_invalid(foe) || rock <= 0 || spell <= 0 || lob <= 0 || grab <= 0)
    {
        rt_check("kit", false, "missing actor or config");
        rt_done();
        return;
    }
    struct SpellConfig *sp = get_spell_config(spell);
    struct ShotConfigStats *sh = get_shot_model_stats(rock);
    struct InstanceInfo *b = creature_instance_info_get(lob);
    struct InstanceInfo *g = creature_instance_info_get(grab);
    struct CreatureModelConfig *cfg = creature_stats_get(unit->model);
    const struct SpellConfig old_sp = *sp;
    const struct ShotConfigStats old_sh = *sh;
    const struct InstanceInfo old_b = *b, old_g = *g;
    const unsigned int old_immunity = cfg->immunity_flags;
    if (!mod) // Exercise the same mechanics on stock data without requiring the art.
    {
        sh->update_logic = ShUL_ThrownRock;
        sh->model_flags |= ShMF_FixedDamage;
        sh->damage = 180;
        sh->speed = 155;
        sp->spell_flags = CSAfF_RockGrab;
        sp->duration = 80;
        sp->linked_power = 0;
        sp->cast_at_thing = 1;
        g->func_params[0] = spell;
        b->reset_time = b->fp_reset_time = 120;
        g->reset_time = g->fp_reset_time = 400;
        b->instance_property_flags |= InstPF_FixedCooldown;
        g->instance_property_flags |= InstPF_FixedCooldown;
        cfg->immunity_flags |= CSAfF_Electricity | CSAfF_PoisonCloud | CSAfF_Freeze | CSAfF_Paralysis | CSAfF_RockGrab;
    }
    init_creature_level(unit, 1);
    TbBool levels = !creature_instance_is_available(unit, lob);
    init_creature_level(unit, 2);
    levels &= creature_instance_is_available(unit, lob) && !creature_instance_is_available(unit, grab);
    init_creature_level(unit, 4);
    levels &= !creature_instance_is_available(unit, grab);
    init_creature_level(unit, 5);
    init_creature_level(foe, 9);
    levels &= creature_instance_is_available(unit, grab);
    rt_check("kit", !mod || (levels && cfg->health == 1500 && cfg->strength == 180 && cfg->defense == 140
        && cfg->dexterity == 110 && cfg->luck == 20 && cfg->base_speed == 32 && cfg->armour == 60
        && b->graphics_idx == CGI_Attack && g->graphics_idx == CGI_CastSpell),
        "mod %d, unlocks %d, graphics %d/%d", mod, levels, b->graphics_idx, g->graphics_idx);
    rt_check("immune", creature_is_immune_to_spell_effect(unit, CSAfF_PoisonCloud)
        && creature_is_immune_to_spell_effect(unit, CSAfF_Freeze) && creature_is_immune_to_spell_effect(unit, CSAfF_Paralysis)
        && creature_is_immune_to_spell_effect(unit, CSAfF_RockGrab) && !world_keepsake_resist(unit, WksP_ElectricRes, 70),
        "mask %lx", (unsigned long)cfg->immunity_flags);
    struct CreatureControl *cc = creature_control_get_from_thing(unit);
    /* Test a real hit with poor offensive stats against heavy armour, then
     * repeat the throw with the target stepping out of the flight path. */
    struct CreatureModelConfig *guard = creature_stats_get_from_thing(foe);
    const int strength = cfg->strength, dexterity = cfg->dexterity, luck = cfg->luck;
    const int armour = guard->armour, defense = guard->defense;
    cfg->strength = cfg->dexterity = cfg->luck = 1;
    guard->armour = guard->defense = 250;
    for (int sidestep = 0; sidestep < 2; ++sidestep)
    {
        clear_creature_instance(unit);
        cc->instance_use_turn[lob] = 0;
        set_creature_instance(unit, lob, foe->index, NULL);
        for (int i = 0; i < 20 && !cc->instance_use_turn[lob]; i++)
            process_creature_instance(unit);
        struct Thing *projectile = thing_get(get_list_for_thing_class(TCls_Shot)->index);
        const HitPoints initial = foe->health;
        int rise = 0, frames = 0;
        if (thing_exists(projectile) && projectile->model == rock && projectile->parent_idx == unit->index)
        {
            int z = projectile->mappos.z.val;
            while (frames++ < 25 && update_shot(projectile) != TUFRet_Deleted)
            {
                rise = max(rise, projectile->mappos.z.val - z);
                if (sidestep && frames==2)
                {
                    struct Coord3d moved = foe->mappos;
                    moved.y.val += 2 * COORD_PER_STL;
                    move_thing_in_map(foe,&moved);
                }
            }
        }
        const int damage = initial - foe->health;
        rt_check(sidestep ? "sidestep" : "arc", rise > 0 && frames > 3 &&
            damage == (sidestep ? 0 : 180),
            "rise %d, frames %d, damage %d",rise,frames,damage);
    }
    cfg->strength = strength;
    cfg->dexterity = dexterity;
    cfg->luck = luck;
    guard->armour = armour;
    guard->defense = defense;
    move_thing_in_map(foe,&pos);
    clear_creature_instance(unit);
    set_creature_instance(unit, grab, foe->index, NULL);
    for (int i = 0; i < 20 && !cc->instance_use_turn[grab]; i++)
        process_creature_instance(unit);
    GameTurn release = cc->instance_use_turn[grab];
    rt_check("cooldowns", release && cc->instance_use_turn[lob] == release && b->fp_reset_time == 120 && g->fp_reset_time == 400
        && !creature_instance_has_reset_at(unit, cc, lob, release+119) && creature_instance_has_reset_at(unit, cc, lob, release+120)
        && !creature_instance_has_reset_at(unit, cc, grab, release+399) && creature_instance_has_reset_at(unit, cc, grab, release+400),
        "released %ld/%ld, cooldowns %ld/%ld", (long)cc->instance_use_turn[lob], (long)release, (long)b->reset_time, (long)g->reset_time);
    const HitPoints hp = foe->health;
    int held = 0;
    TbBool ticks = true, shot = false;
    const CrInstance arrow = get_id(instance_desc, "FIRE_ARROW");
    clear_creature_instance(foe);
    set_creature_instance(foe, arrow, unit->index, NULL);
    for (int turn = 1; turn <= 80; ++turn)
    {
        struct Coord3d next = foe->mappos;
        foe->velocity.x.val = 50;
        get_creature_move_position(foe, &next, true);
        if (creature_under_spell_effect(foe, CSAfF_RockGrab) && next.x.val == foe->mappos.x.val)
            ++held;
        process_creature_instance(foe);
        if (creature_under_spell_effect(foe, CSAfF_RockGrab) && creature_control_get_from_thing(foe)->instance_use_turn[arrow])
            shot = true;
        process_thing_spell_effects(foe);
        ticks &= hp - foe->health == (turn/30)*25;
    }
    rt_check("hold", held == 80 && !creature_under_spell_effect(foe, CSAfF_RockGrab) && shot,
        "pinned %d, fired while pinned %d", held, shot);
    rt_check("ticks", ticks, "health %d to %d, expected 25 on turns 30 and 60", hp, foe->health);
    *sp = old_sp;
    *sh = old_sh;
    *b = old_b;
    *g = old_g;
    cfg->immunity_flags = old_immunity;
    rt_done();
}

static void rt_forest_elf_server(void)
{
    static ThingIndex elf, targets[5];
    static HitPoints remaining[5];
    static struct Coord3d home;
    static long cast = -1;
    static struct SpellConfig old_spell;
    static struct ShotConfigStats old_arrow;
    static struct InstanceInfo old_instance;
    const PlayerNumber h = rt_human();
    const long t = (long)game.play_gameturn - 120;
    if (h < 0 || t < 0)
        return;
    const int model = get_id(creature_desc, "FOREST_ELF");
    const TbBool mod = model > 0;
    const SpellKind spell = get_id(spell_desc, mod ? "SPELL_MIRROR_IMAGE" : "SPELL_SIGHT");
    const ThingModel shot = get_id(shot_desc, mod ? "SHOT_PIERCING_ARROW" : "SHOT_ARROW");
    const CrInstance inst = get_id(instance_desc, mod ? "MIRROR_IMAGE" : "SPEED");
    if (spell <= 0 || shot <= 0 || inst <= 0)
    {
        rt_check("spells", false, "missing spell %d, shot %d or instance %d", (int)spell, (int)shot, (int)inst);
        rt_done();
        return;
    }
    struct SpellConfig *sp = get_spell_config(spell);
    struct ShotConfigStats *ar = get_shot_model_stats(shot);
    struct InstanceInfo *mi = creature_instance_info_get(inst);
    if (t == 0)
    {
        MapSlabCoord x, y;
        if (!rt_heart_slab(h, &x, &y))
            return;
        for (int dx = -3; dx <= 4; dx++)
            for (int dy = 2; dy <= 4; dy++)
                rt_slab(h, x + dx, y + dy, SlbT_CLAIMED);
        home.x.val = subtile_coord_center(slab_subtile_center(x - 1));
        home.y.val = subtile_coord_center(slab_subtile_center(y + 2));
        home.z.val = COORD_PER_STL;
        struct Thing *unit = create_creature(&home, mod ? model : get_id(creature_desc, "ARCHER"), h);
        if (thing_is_invalid(unit))
        {
            rt_check("spells", false, "no archer");
            rt_done();
            return;
        }
        elf = unit->index;
        init_creature_level(unit, 9);
        old_spell = *sp;
        old_arrow = *ar;
        old_instance = *mi;
        if (!mod)
        {
            sp->spell_flags = CSAfF_MirrorImage;
            sp->duration = 120;
            sp->caster_affected = 1;
            sp->linked_power = 0;
            mi->func_params[0] = spell;
            mi->reset_time = mi->fp_reset_time = 1200;
            ar->model_flags |= ShMF_PiercingArrow | ShMF_Penetrating;
            ar->destroy_on_first_hit = 0;
        }
        const CrInstance pierce = get_id(instance_desc, mod ? "PIERCING_ARROW" : "FIRE_ARROW");
        rt_check("spells", (!mod || (creature_instance_is_available(unit, inst) && creature_instance_is_available(unit, pierce)
            && creature_instance_info_get(pierce)->func_params[0] == shot && get_spell_kind_from_instance(inst) == spell
            && !creature_instance_is_available(unit, CrInst_SPEED))) && mi->fp_reset_time == 1200 && sp->duration == 120,
            "mod %d, mirror %d, piercing %d, duration %d, reset %d", mod, (int)inst, (int)pierce, (int)sp->duration, (int)mi->fp_reset_time);
    }
    struct Thing *unit = thing_get(elf);
    if (!thing_is_creature(unit) || (t > 22 && cast < 0))
    {
        rt_check("cast", false, "the spell did not activate");
        rt_done();
        return;
    }
    struct CreatureControl *cc = creature_control_get_from_thing(unit);
    // Let the initial state change finish before giving the elf a casting action.
    if (t == 5)
        set_creature_instance(unit, inst, elf, NULL);
    if (cast < 0 && creature_under_spell_effect(unit, CSAfF_MirrorImage))
    {
        cast = t;
        rt_check("cast", MIRROR_IMAGE_BITS(cc->spell_flags) == 15, "four images on turn %ld, mask %u", t, (unsigned)MIRROR_IMAGE_BITS(cc->spell_flags));
        const GameTurn used = cc->instance_use_turn[inst];
        rt_check("minute", used != 0 && !creature_instance_has_reset_at(unit, cc, inst, used + 1199)
            && creature_instance_has_reset_at(unit, cc, inst, used + 1200), "cast at %ld, reset %d", (long)used, (int)mi->reset_time);
    }
    if (cast < 0)
        return;
    const long age = t - cast;
    if (age < 120)
    {
        move_thing_in_map(unit, &home);
        if (!creature_under_spell_effect(unit, CSAfF_MirrorImage))
            rt_check("six_seconds", false, "ended after %ld turns", age);
        return;
    }
    if (age == 120)
    {
        rt_check("six_seconds", !creature_under_spell_effect(unit, CSAfF_MirrorImage),
            "remaining image mask at 120 turns: %u", (unsigned)MIRROR_IMAGE_BITS(cc->spell_flags));
        apply_spell_effect_to_thing(unit, spell, 9, h);
        const HitPoints hp = unit->health;
        apply_damage_to_thing(unit, 0, PLAYER_GOOD);
        TbBool blocked = MIRROR_IMAGE_BITS(cc->spell_flags) == 15;
        for (int i = 0; i < 4; ++i)
        {
            const int dealt = apply_damage_to_thing(unit, 80, PLAYER_GOOD);
            blocked = blocked && dealt == 0 && hp == unit->health && MIRROR_IMAGE_BITS(cc->spell_flags) == (15u >> (i + 1));
        }
        rt_check("four_blocks", blocked, "four hits, health %ld to %ld", (long)hp, (long)unit->health);
        apply_damage_to_thing(unit, 80, PLAYER_GOOD);
        rt_check("fifth_hurts", unit->health < hp, "fifth hit, health %ld to %ld", (long)hp, (long)unit->health);
        struct Thing *row[5];
        HitPoints before[5];
        struct Coord3d p = home;
        for (int i = 0; i < 5; ++i)
        {
            p.x.val += 2 * COORD_PER_STL;
            row[i] = create_creature(&p, get_id(creature_desc, "KNIGHT"), PLAYER_GOOD);
            if (thing_is_invalid(row[i]))
            {
                rt_check("four_targets", false, "could not make target %d", i);
                rt_done();
                return;
            }
            init_creature_level(row[i], 0);
            before[i] = row[i]->health;
        }
        p = home;
        p.z.val += COORD_PER_STL;
        struct Thing *arrow = create_shot(&p, shot, h);
        if (thing_is_invalid(arrow))
        {
            rt_check("four_targets", false, "could not shoot");
            rt_done();
            return;
        }
        arrow->shot.hit_type = THit_CrtrsOnlyNotOwn;
        arrow->shot.damage = 25;
        arrow->parent_idx = elf;
        arrow->velocity.x.val = 80;
        // Only show the live shot in screenshots.
        ar->visual.effect_model = 0;
        for (int i = 0; i < 35 && thing_exists(arrow); ++i)
            if (update_shot(arrow) == TUFRet_Deleted)
                break;
        int hits = 0;
        for (int i = 0; i < 4; ++i)
            hits += row[i]->health < before[i];
        rt_check("four_targets", hits == 4 && !thing_exists(arrow) && before[4] == row[4]->health,
            "hit %d of the first four, fifth lost %ld, shot alive %d", hits, (long)(before[4] - row[4]->health), (int)thing_exists(arrow));
        *sp = old_spell;
        *ar = old_arrow;
        *mi = old_instance;
        if (!mod)
        {
            rt_done();
            return;
        }
        for (int i = 0; i < 5; ++i)
        {
            targets[i] = row[i]->index;
            remaining[i] = row[i]->health;
            creature_control_get_from_thing(row[i])->frozen_on_hit = 15;
        }
        unit->move_angle_xy = DEGREES_90;
        thing_fire_shot(unit, row[0], shot, 9, THit_CrtrsOnlyNotOwn);
    }
    if (mod && age >= 120)
    {
        if (age == 130)
        {
            int hits = 0;
            for (int i = 0; i < 4; i++)
                hits += thing_get(targets[i])->health < remaining[i];
            rt_check("live_shot", hits == 4 && thing_get(targets[4])->health == remaining[4],
                "normal launch hit %d, fifth lost %ld", hits, (long)(remaining[4] - thing_get(targets[4])->health));
            int glints = 0;
            const struct StructureList *el = get_list_for_thing_class(TCls_EffectElem);
            for (long i = el->index, k = 0; i != 0 && k < THINGS_COUNT; k++)
            {
                const struct Thing *e = thing_get(i);
                i = e->next_of_class;
                if (e->model == -ar->visual.effect_model && e->shot_effect.parent_model == shot && !(e->rendering_flags & TRF_Invisible))
                    glints++;
            }
            rt_check("trail", glints >= 10, "%d glints along path, effect %d", glints, (int)ar->visual.effect_model);
            rt_done();
        }
    }
}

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
    world_keepsake_packet(h, (uint32_t)(mask & 0xFFFFFFFFu), ((uint32_t)what << 24) | (uint32_t)((mask >> 32) & 0xFFFFFFu));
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
        MapSlabCoord gx,gy;
        if (rt_heart_slab(h,&gx,&gy))
        {
            gx+=8;
            rt_slab(game.neutral_player_num,gx,gy,SlbT_PATH);
            set_slab_explored(h,gx,gy);
            struct Coord3d at=find_players_dungeon_heart(h)->mappos;
            at.x.val=subtile_coord_center(slab_subtile_center(gx));
            at.y.val=subtile_coord_center(slab_subtile_center(gy));
            struct Thing *item=world_keepsake_drop(1,&at,"claim test");
            int before=world_keepsake_count(h);
            int blocked=thing_exists(item) && !can_thing_be_picked_up_by_player(item,h) &&
                !thing_can_be_picked_to_place_in_player_room_of_role(item,h,RoRoF_GoldStorage,TngFRPickF_Default) &&
                use_power_hand(h,at.x.stl.num,at.y.stl.num,item->index)==Lb_FAIL && world_keepsake_count(h)==before;
            rt_slab(h,gx,gy,SlbT_CLAIMED);
            int taken=thing_exists(item) && use_power_hand(h,at.x.stl.num,at.y.stl.num,item->index)==Lb_SUCCESS;
            rt_check("claim",blocked && taken && world_keepsake_count(h)==before+1,
                "unclaimed blocked %d, claimed taken %d",blocked,taken);
            const PlayerNumber other=h==0 ? 1:0;
            struct Thing *gem=world_keepsake_drop(1,&at,"target test");
            world_reward_assign(gem,other);
            const TbBool guarded=thing_exists(gem) && gem->owner==other && world_reward_owner(gem)==other &&
                !can_thing_be_picked_up_by_player(gem,h) && !world_keepsake_take(h,gem) &&
                !thing_can_be_picked_to_place_in_player_room_of_role(gem,h,RoRoF_GoldStorage,TngFRPickF_Default);
            if (thing_exists(gem)) delete_thing_structure(gem,0);
            struct Thing *raider=create_creature(&at,get_id(creature_desc,"ARCHER"),PLAYER_GOOD);
            TbBool assigned=false;
            if (thing_exists(raider)) {
                struct CreatureControl *cc=creature_control_get_from_thing(raider);
                cc->party.original_objective=CHeroTsk_AttackEnemies;
                cc->party.target_plyr_idx=other;
                world_progress_raid(other,1,0,1);
                world_progress_creature_died(raider);
                struct Thing *book=thing_get(get_list_for_thing_class(TCls_Object)->index);
                assigned=thing_exists(book) && book->model==world_progress_book_model() && book->owner==other &&
                    world_reward_owner(book)==other && !can_thing_be_picked_up_by_player(book,h) &&
                    !thing_can_be_picked_to_place_in_player_room_of_role(book,h,RoRoF_PowersStorage,TngFRPickF_Default);
                if (assigned) delete_thing_structure(book,0);
                delete_thing_structure(raider,0);
            }
            rt_check("rewards",guarded && assigned,"gem protected %d, raider book targets second keeper %d",guarded,assigned);
        }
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
    rt_check("g2_passives", (passive >= 330) && (passive <= 470) && (kinds == WKS_GRADE2_PASSIVES), "%d of 4,000 have a passive "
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
        int grades[WKS_DROP_MAX] = {0, 0};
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
    rt_att_drop_rates(WksSrc_Wild,1,r);
    rt_att_drop_rates(WksSrc_Wild,2,h);
    rt_check("pack_odds",!r[0] && !r[2] && rt_att_near(r[1],560) &&
        rt_att_near(h[0],560) && rt_att_near(h[1],320) && rt_att_near(h[2],179),
        "per mille, first I %d, second II %d I %d both %d",r[1],h[0],h[1],h[2]);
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

static TbBool rt_garrison_gems(const struct Thing *t, int count, int grade)
{
    const struct WorldKeepsakeSet *s = world_keepsake_set_of(t);
    if (!s) return count == 0;
    for (int i = 0; i < WKS_WORN_SLOTS; i++)
    {
        const struct WorldKeepsakeGem *g = &s->gem[i];
        if (i >= count ? g->id != 0 : (!g->id || g->grade != grade || g->curse || g->boss))
            return false;
    }
    return true;
}

/* Fire actual creature shots and resolve effects against the same targets. */
static void rt_spellbalance_server(void)
{
    const PlayerNumber h = rt_human();
    if (h < 0 || game.play_gameturn != 100) return;
    /* Give the control blast a clear, above-ground line of sight across eight subtiles. */
    MapSlabCoord x, y;
    if (!rt_heart_slab(h, &x, &y)) { rt_done(); return; }
    for (int dx = -2; dx <= 2; dx++) rt_slab(h, x + dx, y + 3, SlbT_CLAIMED);
    struct Thing *mage = rt_make_hero(h, "WIZARD", 50);
    struct Thing *victim = rt_make_one(h, "ORC", 50, -4, 9);
    struct Thing *farther = rt_make_one(h, "ORC", 50, 4, 9);
    if (!thing_exists(mage) || !thing_exists(victim) || !thing_exists(farther)) { rt_done(); return; }
    victim->mappos.z.val = get_floor_height_at(&victim->mappos) + 80;
    farther->mappos.z.val = get_floor_height_at(&farther->mappos) + 80;
    struct CreatureModelConfig *cfg = creature_stats_get(mage->model);
    const int luck = cfg->luck;
    cfg->luck = 0;
    thing_fire_shot(mage, victim, ShM_Lightning, 0, THit_CrtrsOnlyNotOwn);
    struct Thing *beam = thing_get(get_list_for_thing_class(TCls_Shot)->index);
    if (!thing_exists(beam) || beam->parent_idx != mage->index || beam->model != ShM_Lightning)
    { cfg->luck = luck; rt_done(); return; }
    const int lifetime = beam->health;
    const int before = victim->health;
    shot_hit_creature_at(beam, victim, &victim->mappos);
    const int flinch = creature_control_get_from_thing(victim)->frozen_on_hit;
    rt_check("beam_ticks", lifetime == 4 && flinch == 2 && victim->health < before,
        "beam %d turns, flinch %d, first hit %d", lifetime, flinch, before-victim->health);
    if (thing_exists(beam)) delete_thing_structure(beam, 0);

    /* Use the same level and centre for an unscaled control and a creature blast. */
    int near_hit[2] = {0}, far_hit[2] = {0};
    for (int trial = 0; trial < 2; trial++)
    {
        struct Thing *shot = create_shot(&victim->mappos, ShM_Firebomb, mage->owner);
        if (!thing_exists(shot)) break;
        shot->parent_idx = mage->index;
        if (trial) shot->flags |= TAF_CreatureSpell;
        int near_hp = victim->health, far_hp = farther->health;
        detonate_shot(shot, true);
        near_hit[trial] = near_hp - victim->health;
        far_hit[trial] = far_hp - farther->health;
    }
    cfg->luck = luck;
    rt_check("meteor_blast", near_hit[1] > 0 && abs(near_hit[1]*10-near_hit[0]*6) <= 15 &&
        far_hit[0] > 0 && !far_hit[1], "centre %d -> %d, eight subtiles %d -> %d",
        near_hit[0], near_hit[1], far_hit[0], far_hit[1]);

    struct Thing *targets[] = {victim,farther};
    int pulses = 0, overlaps = 0, independent = 0;
    begin_creature_gas_turn();
    for (int i = 0; i < 2; i++)
    {
        struct Thing *t = targets[i];
        for (int trial = 0; trial < 3; trial++)
        {
            struct Thing *gas = create_used_effect_or_element(&t->mappos, trial == 1 ? TngEff_CrazyGas :
                TngEff_Gas3, mage->owner, trial == 2 ? 0 : mage->index);
            if (!thing_exists(gas)) continue;
            const int hp = t->health;
            update_effect(gas);
            if (trial == 0) pulses += hp > t->health;
            if (trial == 1) overlaps += hp > t->health;
            if (trial == 2) independent += hp > t->health;
            if (thing_exists(gas)) delete_thing_structure(gas, 0);
        }
    }
    rt_check("gas_pulses", pulses == 1 && !overlaps && independent == 2,
        "two staggered targets: first cloud %d, overlap %d, unrelated gas %d", pulses, overlaps, independent);
    rt_done();
}

static void rt_gemdefence_server(void)
{
    const PlayerNumber h = rt_human();
    if (h < 0 || game.play_gameturn != 100) return;
    struct Thing *army[50];
    for (int i = 0; i < 50; i++)
    {
        army[i] = rt_make_one(h, "ORC", 50, i % 7 - 3, i / 7 - 3);
        if (!thing_exists(army[i])) { rt_done(); return; }
    }
    struct WorldArmy bare, worn;
    world_threat_army(h, &bare);
    world_keepsake_equip_enemy(army[0], 9);
    const double initial = world_raid_budget(h);
    int slot = rt_att_gem(h, WksS_Armour, 180, 0, 0, 0);
    if (slot < 0) { rt_done(); return; }
    world_threat_equipped_army(h, &worn);
    rt_check("bare_army", !world_keepsake_set_of(army[0]) && worn.power == bare.power &&
        initial == world_raid_budget(h), "fighters %d, power %.2f, inventory unchanged budget %.2f", bare.count, bare.power, initial);
    int equipped = 0;
    for (int i = 0; i < 50; i++)
        for (int k = 0; k < 4; k++)
        {
            struct WorldKeepsakeGem *g = &game.world_keepsakes[h][slot];
            world_keepsake_roll(g, 8, 0xDEF000ULL + 4*i + k);
            g->id = ++game.world_keepsake_found[h];
            equipped += world_keepsake_slot(h, slot, army[i], k, "the rule test");
        }
    world_threat_equipped_army(h, &worn);
    const double final_budget = world_raid_budget(h);
    rt_check("gem_budget", equipped == 200 && worn.power > bare.power && worn.power <= 1.501*bare.power &&
        final_budget > initial && final_budget <= 1.501*initial && worn.upper == 50 && worn.median == 50,
        "50 level-50 Orcs, %d Grade VIII Gems: power %.2f -> %.2f, raid %.2f -> %.2f (+%.1f%%)",
        equipped, bare.power, worn.power, initial, final_budget, 100*(final_budget/initial-1));
    struct Thing *dragon = rt_make_one(h, "DRAGON", 50, 3, 0);
    if (!thing_exists(dragon)) { rt_done(); return; }
    const long natural = calculate_correct_creature_armour(dragon);
    slot = rt_att_gem(h, WksS_Armour, 180, 0, 0, 0);
    if (slot < 0) { rt_done(); return; }
    rt_att_slot_packet(h, slot, dragon, 0);
    const long armour = calculate_correct_creature_armour(dragon);
    const long hit = apply_damage_to_thing(dragon, 1000, PLAYER_GOOD);
    rt_check("armour_cap", natural <= 204 && armour == 230 && hit == 101 &&
        world_keepsake_stat(dragon, WksS_Armour, 240) == 240 &&
        apply_acid_damage(dragon, 100, PLAYER_GOOD) == 100 && apply_fixed_spell_damage(dragon, 100, PLAYER_GOOD) == 100,
        "Dragon Armour %ld -> %ld, 1000 ordinary damage -> %ld", natural, armour, hit);
    const int inventory = world_keepsake_count(h);
    const int slots[] = {0,1,1,2,2,3};
    int passed = 0;
    for (int circle = 4; circle <= 9; circle++)
    {
        struct Thing *guard = rt_make_hero(h, "KNIGHT", 50);
        if (!thing_exists(guard)) continue;
        world_keepsake_equip_enemy(guard, circle);
        if (circle >= 5) world_keepsake_equip_enemy(guard, circle == 9 ? 5 : 9);
        passed += rt_garrison_gems(guard, slots[circle-4], circle-2) &&
            guard->health == calculate_correct_creature_max_health(guard);
    }
    rt_check("guard_grades", passed == 6 && inventory == world_keepsake_count(h),
        "%d of 6 Circles, inventory %d -> %d", passed, inventory, world_keepsake_count(h));
    struct Thing *low = rt_make_hero(h, "KNIGHT", 1);
    if (!thing_exists(low)) { rt_done(); return; }
    world_keepsake_equip_enemy(low, 9);
    const uint32_t frozen = world_keepsake_freeze(low);
    delete_thing_structure(low, 0);
    size_t len = world_keepsake_save_size();
    uint8_t *buf = malloc(len);
    if (buf) world_keepsake_save(buf);
    TbBool saved = buf && world_keepsake_load(buf, len);
    free(buf);
    low = rt_make_hero(h, "KNIGHT", 1);
    if (thing_exists(low)) world_keepsake_thaw(low, frozen);
    rt_check("guard_thaw", saved && frozen && thing_exists(low) && rt_garrison_gems(low, 1, 7),
        "level 1, one open slot after freeze, save and thaw %d", saved);
    rt_done();
}

static void rt_gemtiers_server(void)
{
    const PlayerNumber h=rt_human();
    if (h<0 || game.play_gameturn!=100) return;
    int errors=0, seen[WksP_Count]={0}, spells[WksSp_Count]={0}, curses[WksC_Count]={0};
    static const int lo[]={0,5,25,45,65,85,105,130,155,185};
    static const int hi[]={0,20,40,60,80,100,125,150,180,220};
    static const int pct[]={0,1,6,14,21,28,35,42,49,56,66};
    struct WorldKeepsakeGem g;
    for (int grade=3;grade<=9;grade++) {
        int triples=0,doubles=0;
        for (int i=0;i<20000;i++) {
            world_keepsake_roll(&g,grade,i+grade*20000);
            errors+=!g.stat[0] || g.grade!=grade || (g.stat[2] && !g.stat[1]) || (g.passive2 && !g.passive);
            for (int k=0;k<3 && g.stat[k];k++) {
                if (g.pct&(1<<k)) errors+=g.val[k]<pct[grade] || g.val[k]>=pct[grade+1];
                else errors+=g.val[k]<lo[grade] || g.val[k]>hi[grade];
                for (int l=0;l<k;l++) errors+=g.stat[k]==g.stat[l];
            }
            triples+=g.stat[2]!=0;
            doubles+=g.passive2!=0;
            errors+=g.passive>12+5*(grade-2) || g.passive2>12+5*(grade-2) ||
                (g.passive && g.passive==g.passive2) || g.spell>2*(grade-1);
            if (g.passive<WksP_Count) seen[g.passive]++;
            if (g.spell<WksSp_Count) spells[g.spell]++;
        }
        errors+=!triples || ((doubles>0)!=(grade>=5));
    }
    for (int i=1;i<WksP_Count;i++) errors+=!seen[i];
    for (int i=1;i<WksSp_Count;i++) errors+=!spells[i];
    rt_check("tier_rolls",!errors,"140000 rolls, %d bad ranges, prerequisites or missing powers",errors);
    errors=0;
    int black=0;
    for (int c=3;c<=9;c++) for (int src=0;src<WksSrc_Count;src++) for (int i=0;i<3000;i++) {
        int grades[WKS_DROP_MAX]={0};
        int n=world_keepsake_drop_table(src,c,i,grades);
        if (src==WksSrc_Siege || src==WksSrc_KeeperHeart || src==WksSrc_HeroHeart || src==WksSrc_Fortress)
            errors+=grades[0]!=c;
        for (int k=0;k<n;k++) {
            if (grades[k]==WKS_GRADE_CURSED) black++;
            else errors+=grades[k]<c-2 || grades[k]>c;
        }
    }
    rt_check("tier_drops",!errors && black>3800 && black<5100,"%d bad drops, %d bonus cursed",errors,black);
    for (int i=0;i<600;i++) {
        world_keepsake_roll(&g,WKS_GRADE_CURSED,i);
        if (g.curse<WksC_Count) curses[g.curse]++;
    }
    int types=0;
    for (int i=1;i<WksC_Count;i++) types+=curses[i]>0;
    struct Thing *t=rt_make_one(h,"TROLL",10,3,3);
    struct Thing *foe=rt_make_hero(h,"KNIGHT",5);
    if (thing_is_invalid(t) || thing_is_invalid(foe)) { rt_done(); return; }
    struct WorldKeepsakeGem *inv=game.world_keepsakes[h];
    int slot=WKS_SLOTS-1;
    inv[slot]=g;
    inv[slot].curse=WksC_Blood;
    inv[slot].id=++game.world_keepsake_found[h];
    world_keepsake_packet(h,inv[slot].id,(WksPk_Lock<<24)|slot);
    world_keepsake_packet(h,inv[slot].id,(WksPk_Favourite<<24)|slot);
    rt_ks_packet(h,1ULL<<slot,WksPk_Destroy);
    TbBool locked=inv[slot].id && (inv[slot].flags&WKSF_Favourite) && !world_keepsake_slot(h,slot,t,0,"locked");
    world_keepsake_packet(h,inv[slot].id,(WksPk_Lock<<24)|slot);
    rt_att_slot_packet(h,slot,t,0);
    TbBool refused=inv[slot].id!=0;
    world_keepsake_packet(h,t->index|((uint32_t)(t->creation_turn&255)<<24),
        slot|((inv[slot].id&65535)<<8)|(WksPk_ConfirmCurse<<24));
    rt_check("curse_packet",types==6 && locked && refused && !inv[slot].id && world_keepsake_curse(t,WksC_Blood)
        && world_keepsake_stat(t,WksS_Health,100)==70 && world_keepsake_hit_damage(t,foe,100,false)==150,
        "%d curses, lock %d, unconfirmed rejected %d",types,locked,refused);
    int k=rt_att_gem(h,WksS_Strength,200,WksP_Phoenix,50,WksSp_Resurrection);
    if (k<0) { rt_done(); return; }
    inv[k].grade=9;
    inv[k].stat[1]=WksS_Luck; inv[k].val[1]=190;
    inv[k].stat[2]=WksS_Defence; inv[k].val[2]=200;
    inv[k].passive2=WksP_Ward; inv[k].pval2=25;
    rt_att_slot_packet(h,k,t,1);
    world_keepsake_test_day(2);
    long first=world_keepsake_absorb(t,100000);
    long second=world_keepsake_absorb(t,100000);
    rt_check("daily_rescue",first==0 && second==100000 && world_keepsake_stat(t,WksS_Defence,100)==300 &&
        world_keepsake_hit_damage(foe,t,100,true)==75,"lethal damage %ld then %ld",first,second);
    size_t len=world_keepsake_save_size();
    uint8_t *buf=malloc(len);
    if (buf) world_keepsake_save(buf);
    TbBool saved=buf && world_keepsake_load(buf,len);
    world_keepsake_test_day(2); /* load resets the synthetic day override */
    free(buf);
    const struct WorldKeepsakeSet *s=world_keepsake_set_of(t);
    saved=saved && s && s->gem[1].stat[2]==WksS_Defence && s->gem[1].passive2==WksP_Ward &&
        s->gem[0].curse==WksC_Blood && world_keepsake_absorb(t,100000)>0;
    world_keepsake_test_day(3);
    rt_check("tier_save",saved && !world_keepsake_absorb(t,100000),"extended set and rescue day restored %d",saved);
    world_keepsake_test_day(-1);
    if (!s) { rt_done(); return; }
    /* Exercise the combat callbacks with a real wearer. Check both sides of
     * the curse, the combined leech ceiling, and a triggered spell's budget. */
    struct CreatureControl *cc=creature_control_get_from_thing(t);
    struct WorldKeepsakeSet *set=&game.world_keepsake_sets[cc->keepsake_set-1];
    set->gem[0].curse=WksC_Ravenous;
    set->gem[1].passive=WksP_Vampire;
    set->gem[1].pval=15;
    set->gem[1].passive2=WksP_Lifesteal;
    set->gem[1].pval2=40;
    t->health=1;
    world_keepsake_melee_hit(t,foe,100);
    int leech=t->health-1;
    set->gem[0].curse=WksC_Glass;
    long spell=world_keepsake_hit_damage(t,foe,100,true);
    long armour=world_keepsake_stat(t,WksS_Armour,100);
    set->gem[1].passive2=WksP_FireRes;
    long fire=world_keepsake_resist(t,WksP_FireRes,30);
    set->gem[1].passive=WksP_AttackSpeed;
    set->gem[1].pval=26;
    set->gem[0].curse=WksC_Berserker;
    int32_t delay=100;
    world_keepsake_reset_time(t,&delay);
    rt_check("tier_limits",leech==50 && spell==200 && armour==50 && fire==3 && delay==50,
        "100 damage healed %d, Glass spell %ld armour %ld, fire %ld, delay %ld",leech,spell,armour,fire,(long)delay);
    set->gem[0].curse=WksC_Greed;
    long greedy=calculate_correct_creature_pay(t);
    set->gem[0].curse=WksC_Immortal;
    long wage=calculate_correct_creature_pay(t);
    set->gem[1].spell=WksSp_Gravity;
    world_keepsake_test_day(4);
    int casts=world_keepsake_spell_left(set,WksSp_Gravity);
    world_keepsake_melee_hit(t,foe,100);
    int left=world_keepsake_spell_left(set,WksSp_Gravity);
    TbBool rose=!world_keepsake_absorb(t,100000) && t->health==cc->max_health;
    world_keepsake_test_day(5);
    int tomorrow=world_keepsake_spell_left(set,WksSp_Gravity);
    rt_check("tier_powers",greedy==wage*4 && wage>0 && casts==1 && !left && tomorrow==1 && rose,
        "Greed wage %ld vs %ld, Gravity %d -> %d -> %d, Immortal %d",greedy,wage,casts,left,tomorrow,rose);
    world_keepsake_test_day(-1);
    set->gem[1].passive=WksP_Mana;
    set->gem[1].pval=20;
    t->health=cc->max_health;
    int blocked=0;
    for (int j=0;j<6;j++) blocked+=100-world_keepsake_absorb(t,100);
    rt_check("tier_shield",blocked==100,"six successive hits spent %d of 100 reserve",blocked);
    TbBool ground=true;
    for (int grade=8;grade<=9;grade++) {
        struct Thing *obj=world_keepsake_drop(grade,&t->mappos,"tier test");
        ground=ground && thing_exists(obj) && world_keepsake_gem_grade(obj)==grade && world_keepsake_take(h,obj);
    }
    rt_check("tier_ground",ground,"cyan and prismatic retain their grades %d",ground);
    TbBool signature=true;
    for (int b=1;b<=3;b++) {
        struct Thing *obj=world_keepsake_drop(b,&t->mappos,"boss test");
        world_keepsake_mark(obj,b,b);
        signature=signature && world_keepsake_take(h,obj);
        int found=0;
        for (int j=0;j<WKS_SLOTS;j++) if (inv[j].id && inv[j].boss==b)
            found=inv[j].passive==(b==1 ? WksP_Cleave : b==2 ? WksP_Crush : WksP_Siphon);
        signature=signature && found;
    }
    rt_check("boss_signature",signature,"all three boss signatures %d",signature);
    rt_room_beside_heart(h,"TREASURE",1);
    int cap=world_keepsake_capacity(h);
    rt_room_beside_heart(h,"TREASURE",-1);
    int full=world_keepsake_capacity(h);
    for (int i=0;i<WKS_SLOTS;i++) world_keepsake_add(h,9,i);
    int limit=world_keepsake_count(h);
    rt_ks_packet(h,1ULL<<55,WksPk_Destroy);
    rt_check("tier_capacity",cap>=48 && full==56 && limit==full && world_keepsake_count(h)==55,
        "one Treasury %d, two %d, filled %d, destroyed last %d",cap,full,limit,world_keepsake_count(h));
    uint8_t old[142]={0};
    uint32_t head[]={0x324B534B,1,1,1,96,1};
    memcpy(old,head,sizeof(head));
    old[24]=(uint8_t)h; old[26]=1; old[30]=8;
    /* The first ten bytes of the KSK2 set identify the wearer. Give the
       legacy set to the test Troll so the next upkeep can still find it. */
    const uint16_t worn_id=cc->keepsake_set;
    memcpy(old+44,&worn_id,sizeof(worn_id));
    memcpy(old+46,set,10);
    old[70]=2; old[74]=2; old[83]=WksSp_Speed;
    TbBool migrated=world_keepsake_load(old,sizeof(old));
    const struct WorldKeepsakeSet *worn=world_keepsake_set_of(t);
    rt_check("legacy_gems",migrated && game.world_keepsakes[h][0].grade==WKS_GRADE_CURSED &&
        worn && worn->born==(int32_t)t->creation_turn && worn->gem[0].spell==WksSp_Speed,
        "KSK2 black gem and worn Speed %d",migrated);
    rt_done();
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

/* Three parallel tunnels. Each stationary Orc is outside the cube's possible
 * centre line. The cube has to draw it away from the rock before it can feed. */
static void rt_cube_wall(void)
{
    const PlayerNumber h = rt_human();
    const long t = (long)game.play_gameturn - 120;
    if (h < 0 || t < 0) return;
    static const char *const names[] = {"side","end","corner"};
    static ThingIndex gel[3], orc[3];
    static long caught[3] = {-1,-1,-1};
    static int steps[3], hits[3], screams, hurt;
    static TbBool last_hit;
    static TbBool early[3];
    const int model = get_id(creature_desc,"GELATINOUS_CUBE");
    if (t == 0 && model > 0)
    {
        MapSlabCoord x,y;
        if (!rt_heart_slab(h,&x,&y)) return;
        y -= 5; /* clear of the starting creatures beside the Heart */
        for (int i=0; i<3; ++i, y-=2)
        {
            for (int dx=-3; dx<=3; ++dx)
            {
                rt_slab(h,x+dx,y-1,SlbT_ROCK);
                rt_slab(h,x+dx,y+1,SlbT_ROCK);
                rt_slab(h,x+dx,y,(i && dx>0) ? SlbT_ROCK : SlbT_CLAIMED);
            }
            struct Coord3d p;
            p.x.val = subtile_coord_center(slab_subtile_center(x));
            p.y.val = subtile_coord_center(slab_subtile_center(y));
            p.z.val = get_floor_height_at(&p);
            p.x.val -= 600;
            struct Thing *a = create_creature(&p,model,h);
            p.x.val += 600 + (i == 0 ? 0 : 272);
            p.y.val += i == 1 ? 0 : (i == 2 ? -272 : 272);
            struct Thing *b = create_creature(&p,get_id(creature_desc,"ORC"),PLAYER_GOOD);
            if (!thing_exists(a) || !thing_exists(b)) break;
            gel[i] = a->index;
            orc[i] = b->index;
            creature_control_get_from_thing(b)->stopped_for_hand_turns = 240;
            b->health = 300;
        }
    }
    for (int i=0; i<3; ++i)
    {
        struct Thing *a = thing_get(gel[i]);
        struct Thing *b = thing_get(orc[i]);
        /* Count audible folds separately in each lane, including the return
         * trip after the Orc dies. A silent rule run only tests movement. */
        if (thing_is_creature(a) && a->model == model && a->current_frame == 2 &&
            a->anim_sprite == get_creature_anim(a, CGI_Ambulate))
        {
            const struct CreatureControl *cc = creature_control_get_from_thing(a);
            const struct CreatureSound *foot = get_creature_sound(a,CrSnd_Foot);
            int active = 0;
            for (int k=0; k<foot->count; ++k)
                if (S3DEmitterIsPlayingSample(a->snd_emitter_id,creature_sound_unified_id(foot,k))) active = k+1;
            rt_value("stride","%s t%ld moved %d floor %d selected %d sample %d",names[i],t,
                (int)cc->distance_to_destination,(int)thing_touching_floor(a),!!(a->state_flags & TF1_DoFootsteps),active);
        }
        /* The dying Orc is gone by this turn. Listen for its hit sample on
         * the separate emitter at the point where the body fell. */
        if (i == 0 && caught[i] >= 0 && t-caught[i] == 59 && thing_exists(a))
        {
            const struct CreatureSound *snd = &game.conf.crtr_conf.creature_sounds[get_id(creature_desc,"ORC")].hit;
            ThingIndex idx = get_list_for_thing_class(TCls_Effect)->index;
            for (int n=0; idx && n<THINGS_COUNT; ++n)
            {
                const struct Thing *e = thing_get(idx);
                if (thing_is_invalid(e)) break;
                idx = e->next_of_class;
                if (e->model != TngEff_Dummy || abs(e->mappos.y.val-a->mappos.y.val)>64 ||
                    abs(e->mappos.x.val-a->mappos.x.val)>64) continue;
                for (int k=0; k<snd->count; ++k)
                    if (S3DEmitterIsPlayingSample(e->snd_emitter_id,creature_sound_unified_id(snd,k))) last_hit = true;
            }
        }
        if (!thing_exists(a) || !thing_exists(b) || a->model != model || !thing_is_creature(b))
        {
            if (caught[i] < 0) rt_check(names[i],false,"lost test pair");
            continue;
        }
        const long dx = abs(a->mappos.x.val-b->mappos.x.val);
        const long dy = abs(a->mappos.y.val-b->mappos.y.val);
        if (caught[i] < 0)
        {
            if (b->health != 300) early[i] = true;
            if ((i == 1 ? dx : dy) > 64 && (i == 1 ? dx : dy) < 240) ++steps[i];
            if (dx == 0 && dy == 0) caught[i] = t;
        }
        if (caught[i] >= 0)
        {
            const long age = t-caught[i];
            if (i == 0 && age % 40 == 0 && playing_creature_sound(b,CrSnd_Torture)) ++screams;
            if (age == 19 || age == 39)
            {
                if (b->health == (age == 19 ? 200 : 100) && dx == 0 && dy == 0) ++hits[i];
                if (i == 0 && playing_creature_sound(b,CrSnd_Hit)) ++hurt;
            }
            if (age == 39)
                rt_check(names[i],steps[i] > 1 && !early[i] && hits[i] == 2,
                    "centred %ld approach %d early %d pulses %d",caught[i],steps[i],early[i],hits[i]);
        }
        if (t == 150 && (caught[i] < 0 || t-caught[i] < 39))
            rt_check(names[i],false,"centre gap %ld,%ld hp %ld",dx,dy,(long)b->health);
    }
    if (t == 150)
    {
        /* The suite also runs with -nosound. Only inspect live emitters for an audio run. */
        rt_value("voices","torture %d hit %d fatal %d",screams,hurt,last_hit);
        rt_done();
    }
}

/* Compare actual HP before and after the normal collision and blast handlers. */
static void rt_cube_hit(struct Thing *a, struct Thing *b, ThingModel model, TbBool blast, TbBool spell, const char *label)
{
    struct Coord3d pos = a->mappos;
    pos.z.val += 80;
    struct Thing *s = create_shot(&pos,model,b->owner);
    if (!thing_exists(s))
    {
        rt_check(label,false,"failed to create shot");
        return;
    }
    const HitPoints hp = a->health;
    s->parent_idx = b->index;
    s->shot.damage = 45;
    s->shot.dexterity = 255;
    s->shot.hit_type = THit_CrtrsOnlyNotOwn;
    if (blast)
        explosion_affecting_thing(s,a,&pos,512,45,0,get_shot_model_stats(model));
    else
        shot_hit_creature_at(s,a,&pos);
    const long left = thing_is_creature(a) ? (long)a->health : 0;
    rt_check(label,spell ? left < hp : left == hp,"hp %ld -> %ld",(long)hp,left);
    if (thing_exists(s) && thing_is_shot(s)) delete_thing_structure(s,0);
}

/* A real map trap, a keeper Orc with its own bed, and a Sorceror.
 * Observe positions and damage through the regular trap and shot paths. */
static void rt_cube_trap(void)
{
    const PlayerNumber h = rt_human();
    const long t = (long)game.play_gameturn - 120;
    if (t < 0 || h < 0) return;
    static ThingIndex trap, orc, mage, gel;
    static struct Coord3d spot, bed, launch;
    static long fell = -1, landed = -1, fired = -1, hit = -1, home = -1;
    static int high, previous_z, fall_steps, flight_steps, closest = 99999;
    static TbBool square = true, fled, launched;
    const int model = get_id(creature_desc,"GELATINOUS_CUBE");
    const int kind = get_id(trap_desc,"GELATINOUS_CUBE_TRAP");
    if (t == 0 && model > 0 && kind > 0)
    {
        MapSlabCoord x,y;
        if (!rt_heart_slab(h,&x,&y)) return;
        y -= 9; /* keep the worked ground by the Heart out of this lane */
        for (int i=-6; i<=5; ++i)
        {
            rt_slab(h,x+i,y-1,SlbT_ROCK);
            rt_slab(h,x+i,y,SlbT_CLAIMED);
            rt_slab(h,x+i,y+1,SlbT_CLAIMED);
            rt_slab(h,x+i,y+2,SlbT_CLAIMED);
            rt_slab(h,x+i,y+3,SlbT_ROCK);
        }
        reveal_map_area(h,slab_subtile(x-6,0),slab_subtile(x+5,2),slab_subtile(y-1,0),slab_subtile(y+3,2));
        spot.x.val = subtile_coord_center(slab_subtile_center(x));
        spot.y.val = subtile_coord_center(slab_subtile_center(y));
        spot.z.val = get_floor_height_at(&spot);
        bed = spot;
        bed.x.val -= 5*COORD_PER_SLB;
        struct Room *room = place_room(h,get_id(room_desc,"LAIR"),bed.x.stl.num,bed.y.stl.num);
        struct Coord3d p = spot;
        p.x.val -= 2*COORD_PER_SLB;
        struct Thing *b = create_creature(&p,get_id(creature_desc,"ORC"),h);
        place_room(h,get_id(room_desc,"PRISON"),slab_subtile_center(x+5),slab_subtile_center(y+2));
        p.x.val = spot.x.val + 2*COORD_PER_SLB;
        struct Thing *m = create_creature(&p,get_id(creature_desc,"SORCEROR"),h);
        struct Thing *a = create_trap(&spot,kind,PLAYER_GOOD);
        if (thing_exists(a) && thing_exists(b) && thing_exists(m) && !room_is_invalid(room)
            && creature_place_lair_totem(b,room,&bed))
        {
            trap = a->index;
            mage = m->index;
            orc = b->index;
            creature_control_get_from_thing(b)->stopped_for_hand_turns = 250;
            creature_control_get_from_thing(m)->stopped_for_hand_turns = 250;
            b->move_angle_xy = 512;
            m->move_angle_xy = 1536;
            set_creature_tendencies(get_player(h),CrTend_Imprison,true);
        }
    }
    struct Thing *b = thing_get(orc);
    struct Thing *m = thing_get(mage);
    if (!thing_is_creature(b) || !thing_is_creature(m) || !trap)
    {
        rt_check("setup",false,"model %d trap %d Orc %d Sorceror %d",model,kind,orc,mage);
        rt_done();
        return;
    }
    struct Thing *marker = thing_get(trap);
    if (t == 40)
        rt_check("ambush",thing_exists(marker) && marker->class_id == TCls_Trap &&
            (marker->rendering_flags & TRF_Invisible) && marker->mappos.z.val > spot.z.val + COORD_PER_SLB,
            "out of range, hidden %d z %d",(int)!!(marker->rendering_flags & TRF_Invisible),(int)marker->mappos.z.val);
    if (!gel)
    {
        ThingIndex idx = get_list_for_thing_class(TCls_Creature)->index;
        for (int i=0; idx && i<CREATURES_COUNT; ++i)
        {
            const struct Thing *a = thing_get(idx);
            if (thing_is_invalid(a)) break;
            idx = a->next_of_class;
            if (a->model == model) { gel = a->index; break; }
        }
        if (!gel)
        {
            if (t >= 40) creature_control_get_from_thing(b)->move_speed = 32;
            if (t > 80) { rt_check("trigger",false,"no drop at x %ld",(long)(b->mappos.x.val-spot.x.val)); rt_done(); }
            return;
        }
        fell = t;
        clear_thing_velocity(b);
        creature_control_get_from_thing(b)->move_speed = 0;
        const int gap = subtile_slab(spot.x.stl.num) - subtile_slab(b->mappos.x.stl.num);
        rt_check("trigger",t>40 && gap==1 && (!thing_exists(marker) || marker->class_id!=TCls_Trap),
            "turn %ld gap %d slab",t,gap);
    }
    struct Thing *a = thing_get(gel);
    if (hit < 0 && (!thing_is_creature(a) || a->model != model))
    {
        rt_check("chase",false,"lost cube at %ld",t);
        rt_done();
        return;
    }
    if (landed < 0)
    {
        const int z = a->mappos.z.val-spot.z.val;
        if (t == fell) high = z;
        if (z < previous_z) ++fall_steps;
        previous_z = z;
        square &= a->mappos.x.val == spot.x.val && a->mappos.y.val == spot.y.val;
        if (z > 0 && t < fell+30) return;
        landed = t;
        rt_check("fall",square && z == 0 && high > COORD_PER_SLB && fall_steps>3,
            "start %d steps %d same slab %d at %ld",high,fall_steps,square,landed);
        change_creature_owner(a,h);
        rt_check("convert",a->owner==PLAYER_GOOD,"owner %d",a->owner);
    }
    if (fired < 0)
    {
        if (t%20==0) rt_value("pursuit","t%ld x%ld Orc x%ld gap%ld hp%ld",t,
            (long)(a->mappos.x.val-spot.x.val),(long)(b->mappos.x.val-spot.x.val),
            (long)get_chessboard_distance(&a->mappos,&b->mappos),(long)b->health);
        if (b->health == 700 && t < landed+160) return;
        const TbBool held = get_chessboard_distance(&a->mappos,&b->mappos)==0;
        rt_check("chase",held && b->health == 600 && a->mappos.x.val < spot.x.val-COORD_PER_SLB,
            "held %d hp %ld turn %ld",held,(long)b->health,t);
        rt_check("bound",!can_cast_power_on_thing(h,b,PwrK_HAND),"pickup blocked");
        rt_cube_hit(a,m,ShM_Arrow,false,false,"arrow");
        rt_check("held",!creature_is_fleeing_combat(b) && b->mappos.z.val > spot.z.val,"after arrow");
        /* Even a creature's spell must actually do damage. */
        struct CreatureControl *ac = creature_control_get_from_thing(a);
        ac->creature_control_flags |= CCFlg_PreventDamage;
        rt_cube_hit(a,m,ShM_Fireball,false,false,"blocked");
        ac->creature_control_flags &= ~CCFlg_PreventDamage;
        rt_check("still_held",!creature_is_fleeing_combat(b) && !can_cast_power_on_thing(h,b,PwrK_HAND),
            "blocked spell left the captive inside");
        fired = t;
        thing_fire_shot(m,a,ShM_Fireball,0,THit_CrtrsOnlyNotOwn);
        return;
    }
    if (hit < 0)
    {
        if (a->health == 1200 && t < fired+35) return;
        rt_check("rescue",a->health < 1200 && creature_is_fleeing_combat(b),
            "one projectile, flight %ld turns Cube hp %ld Orc hp %ld",t-fired,(long)a->health,(long)b->health);
        launch = b->mappos;
        hit = t;
        return;
    }
    const int dist = get_chessboard_distance(&launch,&b->mappos);
    const int to_bed = get_chessboard_distance(&bed,&b->mappos);
    if (to_bed < closest) closest = to_bed;
    if (home < 0 && to_bed <= COORD_PER_STL/2) home = t;
    if (t <= hit+12 && b->mappos.z.val > spot.z.val) ++flight_steps;
    if (t == hit+12)
    {
        launched = dist == 2*COORD_PER_SLB && b->mappos.z.val == spot.z.val;
        rt_check("eject",launched && flight_steps > 4 && b->health == 600,
            "distance %d airborne %d z %d hp %ld",dist,flight_steps,(int)b->mappos.z.val,(long)b->health);
    }
    if (t > hit+12 && creature_is_fleeing_combat(b) && dist > 2*COORD_PER_SLB) fled = true;
    if (t == hit+20)
    {
        const TbBool imprison = player_creature_tends_to(h,CrTend_Imprison) && player_has_room_of_role(h,RoRoF_Prison);
        const TbBool immune = !creature_can_be_set_unconscious(a,m,CrDed_Default);
        a->health = 45;
        rt_cube_hit(a,m,ShM_Fireball,false,true,"lethal");
        rt_check("death",imprison && immune && (!thing_is_creature(a) || a->model != model),
            "imprison %d immune %d still alive %d",imprison,immune,thing_is_creature(a));
    }
    if ((home >= 0 && t > hit+20) || t >= hit+160)
    {
        rt_check("lair",fled && home >= 0 && b->health >= 600,"flee %d home %ld closest %d",fled,home,closest);
        rt_done();
    }
}

/* Exercise the real slap and possession transitions separately from the playable encounter. */
static void rt_cube_control(void)
{
    const PlayerNumber h = rt_human();
    const long t = (long)game.play_gameturn - 120;
    static ThingIndex gel, orc;
    static struct Coord3d start;
    static TbBool reacted, still = true;
    if (t < 0 || h < 0) return;
    struct PlayerInfo *player = get_player(h);
    const NetUserId user = get_player_primary_user(player);
    const int model = get_id(creature_desc,"GELATINOUS_CUBE");
    if (t == 0 && model > 0)
    {
        MapSlabCoord x,y;
        if (!rt_heart_slab(h,&x,&y)) return;
        y -= 5;
        for (int i=-3; i<=3; ++i)
            for (int j=-1; j<=1; ++j)
                rt_slab(h,x+i,y+j,SlbT_CLAIMED);
        start.x.val = subtile_coord_center(slab_subtile_center(x));
        start.y.val = subtile_coord_center(slab_subtile_center(y));
        start.z.val = get_floor_height_at(&start);
        struct Thing *a = create_creature(&start,model,h);
        start.x.val += 950;
        struct Thing *b = create_creature(&start,get_id(creature_desc,"ORC"),PLAYER_GOOD);
        if (thing_exists(a) && thing_exists(b))
        {
            gel = a->index;
            orc = b->index;
            creature_control_get_from_thing(b)->stopped_for_hand_turns = 150;
            b->health = 500;
            const HitPoints hp = a->health;
            slap_creature(player,a);
            rt_check("slap",a->health == hp,"hp %ld -> %ld",(long)hp,(long)a->health);
            reacted = a->active_state == CrSt_CreatureSlapCowers;
        }
    }
    struct Thing *a = thing_get(gel);
    struct Thing *b = thing_get(orc);
    if (!thing_exists(a) || !thing_exists(b) || a->model != model || !thing_is_creature(b))
    {
        rt_check("setup",false,"need a cube and an Orc");
        rt_done();
        return;
    }
    struct CreatureControl *cc = creature_control_get_from_thing(a);
    if (t == 24)
    {
        rt_check("recover",reacted && a->active_state != CrSt_CreatureSlapCowers &&
            a->anim_sprite != get_creature_anim(a,CGI_GotSlapped) && !cc->cowers_from_slap_turns,
            "reacted %d remaining %d",reacted,cc->cowers_from_slap_turns);
        if (!control_creature_as_controller(user,a) || !(a->alloc_flags & TAlF_IsControlled))
        {
            rt_check("possess",false,"could not take control");
            rt_done();
            return;
        }
        start = a->mappos;
        a->move_angle_xy = 1536; /* face west, away from the Orc */
    }
    if (t > 24 && t <= 34)
        still &= a->mappos.x.val == start.x.val && a->mappos.y.val == start.y.val && a->move_angle_xy == 1536;
    if (t == 34)
        rt_check("idle",still,"drift %ld facing %d",(long)(a->mappos.x.val-start.x.val),a->move_angle_xy);
    if (t >= 34 && t < 44)
        cc->move_speed = 12;
    if (t == 44)
    {
        rt_check("steer",a->mappos.x.val < start.x.val-80 && a->move_angle_xy == 1536,
            "west %ld facing %d",(long)(start.x.val-a->mappos.x.val),a->move_angle_xy);
        move_thing_in_map(b,&a->mappos);
    }
    if (t >= 44 && t < 66) cc->move_speed = -6;
    if (t == 66)
    {
        rt_check("passive",b->health == 400 && b->mappos.x.val == a->mappos.x.val &&
            b->mappos.y.val == a->mappos.y.val && (a->alloc_flags & TAlF_IsControlled),
            "captive hp %ld",(long)b->health);
        leave_creature_as_controller(user,a);
        start = a->mappos;
    }
    if (t == 80)
    {
        rt_check("resume",!(a->alloc_flags & TAlF_IsControlled) &&
            (a->mappos.x.val != start.x.val || a->mappos.y.val != start.y.val),"wander after release");
        rt_cube_hit(a,b,ShM_SwingSword,false,false,"sword");
        rt_cube_hit(a,b,ShM_Arrow,false,false,"arrow");
        rt_cube_hit(a,b,get_id(shot_desc,"SHOT_BALLISTA"),false,false,"ballista");
        rt_cube_hit(a,b,ShM_TrapTNT,true,false,"tnt");
        rt_cube_hit(a,b,ShM_Hail_storm,false,true,"hail");
        rt_cube_hit(a,b,ShM_Fireball,false,true,"fireball");
        rt_cube_hit(a,b,ShM_WordOfPower,true,true,"blast");
        rt_done();
    }
}

/* Run a measured step at four depths, then let the cube catch an armoured Orc. */
static struct Thing *rt_res_body(PlayerNumber h, const char *kind);
static void rt_cube_server(void)
{
    const PlayerNumber h = rt_human();
    const long t = (long)game.play_gameturn - 120;
    static ThingIndex gel, orc, second;
    static struct Coord3d home;
    static long step[4], from, caught = -1, start_x, facing;
    static TbBool carried = true, walk, rage, turned, foam, pulse = true, away;
    if (t < 0 || h < 0) return;
    const int model = get_id(creature_desc, "GELATINOUS_CUBE");
    if (model <= 0)
    {
        rt_check("width",false,"enable the Gelatinous Cube mod");
        rt_done();
        return;
    }
    if (t == 0)
    {
        MapSlabCoord x, y;
        if (!rt_heart_slab(h,&x,&y)) return;
        y -= 5;
        for (int dx=-4; dx<=5; ++dx)
        {
            rt_slab(h,x+dx,y,SlbT_CLAIMED);
            if (!getenv("KFX_CUBE_GALLERY"))
                rt_slab(h,x+dx,y+1,SlbT_ROCK);
            else
                for (int j=1; j<=2; ++j) rt_slab(h,x+dx,y+j,SlbT_CLAIMED);
            rt_slab(h,x+dx,y-1,SlbT_ROCK);
        }
        reveal_map_area(h, slab_subtile(x-4,0), slab_subtile(x+5,2), slab_subtile(y-1,0), slab_subtile(y+2,2));
        home.x.val = subtile_coord_center(slab_subtile_center(x-1));
        home.y.val = subtile_coord_center(slab_subtile_center(y));
        home.z.val = get_floor_height_at(&home);
        struct Thing *a = create_creature(&home,model,h);
        struct Thing *b = create_creature(&home,get_id(creature_desc,"ORC"),PLAYER_GOOD);
        if (!thing_exists(a) || !thing_exists(b))
        {
            rt_check("width",false,"creation failed");
            rt_done();
            return;
        }
        gel = a->index;
        orc = b->index;
        rt_check("width",a->clipbox_size_xy==718 && a->solid_size_xy==COORD_PER_SLB,
            "clip %d solid %d",(int)a->clipbox_size_xy,(int)a->solid_size_xy);
        creature_control_get_from_thing(b)->stopped_for_hand_turns = 200;
        b->health = 500;
    }
    struct Thing *a = thing_get(gel);
    struct Thing *b = thing_get(orc);
    if (!thing_exists(a) || !thing_is_creature(a))
    {
        rt_check("live",false,"lost cube");
        rt_done();
        return;
    }
    /* The sound-enabled local showcase can verify the emitted sample as
     * well as the animation. The headless rule suite runs with -nosound. */
    static int prev_step;
    const struct CreatureControl *cc = creature_control_get_from_thing(a);
    if (prev_step != cc->footstep_counter)
    {
        const struct CreatureSound *foot = get_creature_sound(a,CrSnd_Foot);
        int active = 0;
        for (int k=0; k<foot->count; ++k)
            if (S3DEmitterIsPlayingSample(a->snd_emitter_id,creature_sound_unified_id(foot,k))) active = k+1;
        rt_value("stride","turn %ld frame %d sample %d of %d",t,(int)a->current_frame,active,(int)foot->count);
        prev_step = cc->footstep_counter;
    }
    if (t && t <= 4) step[t-1] = from - b->mappos.x.val;
    if (t<=4)
    {
        if (t==4)
            rt_check("drag",step[0]>step[1] && step[1]>step[2] && step[2]>step[3] && step[3]>0,
                "free %ld touch %ld halfway %ld deep %ld",step[0],step[1],step[2],step[3]);
        const int dist[] = {700,384+b->clipbox_size_xy/2,280,110,650};
        struct Coord3d pos = home;
        pos.x.val += dist[t];
        move_thing_in_map(a,&home);
        move_thing_in_map(b,&pos);
        clear_thing_velocity(a);
        clear_thing_velocity(b);
        b->move_angle_xy = 1536;
        creature_control_get_from_thing(b)->move_speed = t==4 ? 0 : 48;
        from = pos.x.val;
        return;
    }
    if (t > 210 || !thing_exists(b) || !thing_is_creature(b) || b->model != get_id(creature_desc,"ORC"))
    {
        struct Thing *body = rt_res_body(PLAYER_GOOD,"ORC");
        rt_check("struggle",walk && rage && turned && carried,"walk %d rage %d turned %d held %d",walk,rage,turned,carried);
        rt_check("acid",foam && pulse && caught>=0 && t-caught==99,"bubbles %d damage %d first %ld end %ld",foam,pulse,caught,t);
        rt_check("wander",away && second && thing_get(second)->health==700,"moved away %d",away);
        rt_check("body",body && body->mappos.z.val==get_floor_height_at(&body->mappos),
            "corpse %d z %ld",body!=NULL,body?(long)body->mappos.z.val:-1L);
        rt_done();
        return;
    }
    if (caught<0 && a->mappos.x.val==b->mappos.x.val && a->mappos.y.val==b->mappos.y.val)
    {
        caught = t;
        facing = b->move_angle_xy;
        start_x = a->mappos.x.val;
        rt_check("engulf",t>20 && t<100 && b->health==500 && start_x-home.x.val>=560,
            "turn %ld travelled %ld health %ld",t,start_x-home.x.val,(long)b->health);
        struct Coord3d pos = a->mappos;
        pos.x.val -= 940;
        struct Thing *o = create_creature(&pos,get_id(creature_desc,"ORC"),PLAYER_GOOD);
        if (thing_exists(o))
        {
            second = o->index;
            creature_control_get_from_thing(o)->stopped_for_hand_turns = 180;
            o->health = 700;
        }
    }
    if (t%10==0)
        rt_value("motion","t%ld x%ld gap%ld hp%ld anim%d frame%d",t,(long)(a->mappos.x.val-home.x.val),
            (long)(b->mappos.x.val-a->mappos.x.val),(long)b->health,(int)b->anim_sprite,(int)a->current_frame);
    if (caught<0) return;
    carried &= a->mappos.x.val==b->mappos.x.val && a->mappos.y.val==b->mappos.y.val;
    walk |= b->anim_sprite==get_creature_anim(b,CGI_Ambulate);
    rage |= b->anim_sprite==get_creature_anim(b,CGI_Roar);
    turned |= b->move_angle_xy!=facing;
    away |= a->mappos.x.val>start_x+100;
    pulse &= b->health==500-100*((t-caught+1)/20);
    const long fx = get_id(effectelem_desc,"EFFECTELEMENT_GEL_ACID");
    ThingIndex idx = get_list_for_thing_class(TCls_EffectElem)->index;
    for (int n=0; idx && n<THINGS_COUNT; ++n)
    {
        struct Thing *e = thing_get(idx);
        if (thing_is_invalid(e)) break;
        if (e->model==fx && abs(e->mappos.x.val-a->mappos.x.val)<384) foam=true;
        idx = e->next_of_class;
    }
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

/* A successful roll with a full army must keep its device and survive the quit autosave.
 * Use actual room jobs and advance only the break clock, leaving custody and ownership to the game. */
static void rt_conversion_save(void)
{
    const PlayerNumber h = rt_human();
    const GameTurn t = game.play_gameturn;
    if (h < 0 || t < 100)
        return;
    struct Dungeon *d = get_players_num_dungeon(h);
    if (t == 100)
    {
        struct Room *west = rt_room_beside_heart(h, "TORTURE", -1);
        struct Room *east = rt_room_beside_heart(h, "TORTURE", 1);
        if (!room_exists(west) || !room_exists(east) || d->max_creatures_attracted != 10)
        {
            rt_check("devices", false, "missing chamber or wrong initial limit");
            rt_done();
            return;
        }
        game.conf.rules[h].rooms.torture_death_chance = 0;
        for (int i = 0; i < 10 && d->num_active_creatrs < 10; i++)
            rt_make_one(h, "ORC", 1, 0, i % 3);
        for (int i = 0; i < 2; i++)
        {
            struct Room *r = i ? east : west;
            struct Thing *c = rt_make_hero(h, i ? "ARCHER" : "KNIGHT", 1);
            if (thing_is_invalid(c))
                continue;
            struct Coord3d pos = c->mappos;
            pos.x.val = subtile_coord_center(r->central_stl_x);
            pos.y.val = subtile_coord_center(r->central_stl_y);
            pos.z.val = get_thing_height_at(c, &pos);
            move_thing_in_map(c, &pos);
            initialise_thing_state(c, CrSt_AtTortureRoom);
        }
        return;
    }
    static GameTurn ready;
    static HitPoints hp[2];
    struct Thing *a = rt_find_creature(PLAYER_GOOD, "KNIGHT", 1);
    struct Thing *b = rt_find_creature(PLAYER_GOOD, "ARCHER", 1);
    if (!ready && t < 400 && (a == NULL || b == NULL || a->active_state != CrSt_Torturing ||
        b->active_state != CrSt_Torturing || !creature_control_get_from_thing(a)->tortured.assigned_torturer ||
        !creature_control_get_from_thing(b)->tortured.assigned_torturer))
        return;
    if (!a || !b || !creature_is_being_tortured(a) || !creature_is_being_tortured(b))
    {
        rt_check("waits", false, "lost a captive at turn %lu, army %d/10", (unsigned long)t, (int)d->num_active_creatrs);
        rt_done();
        return;
    }
    struct CreatureControl *ac = creature_control_get_from_thing(a);
    struct CreatureControl *bc = creature_control_get_from_thing(b);
    if (!ready)
    {
        ready = t;
        rt_check("devices", ac->tortured.assigned_torturer && bc->tortured.assigned_torturer &&
            ac->tortured.assigned_torturer != bc->tortured.assigned_torturer && d->num_active_creatrs == 10,
            "devices %d and %d, army %d/10", (int)ac->tortured.assigned_torturer,
            (int)bc->tortured.assigned_torturer, (int)d->num_active_creatrs);
        ac->tortured.accumulated_torture_points = 30000 * TORTURE_ACCUM_FAC * ROOM_EFFICIENCY_MAX;
        process_torture_function(a);
        hp[0] = a->health;
        hp[1] = b->health;
        bc->tortured.accumulated_torture_points = 30000 * TORTURE_ACCUM_FAC * ROOM_EFFICIENCY_MAX;
        game.conf.rules[h].health.turns_per_torture_health_loss = 2;
        const TbBool sk = world_risen_counts(h, WRis_Skeleton, 1, get_id(creature_desc, "SKELETON"));
        const TbBool gh = world_risen_counts(h, WRis_Ghost, 1, get_id(creature_desc, "GHOST"));
        const TbBool va = world_risen_counts(h, WRis_Vampire, 1, get_id(creature_desc, "VAMPIRE"));
        rt_check("risen_full", !sk && !gh && !va, "Skeleton %d Ghost %d Vampire %d", sk, gh, va);
        return;
    }
    if (t >= ready + 150)
    {
        const struct Thing *device = thing_get(ac->tortured.assigned_torturer);
        rt_check("waits", thing_exists(device) && device->torturer.belongs_to == a->index &&
            a->health == hp[0] && b->health == hp[1] && d->num_active_creatrs == 10 &&
            d->lvstats.creatures_converted == 0, "Knight %ld/%ld Archer %ld/%ld, army %d/10",
            (long)a->health, (long)hp[0], (long)b->health, (long)hp[1], (int)d->num_active_creatrs);
        rt_done();
    }
}

static void rt_conversion_load(void)
{
    if (!rt_loaded && game.play_gameturn < 600)
        return;
    const PlayerNumber h = PLAYER0;
    struct Dungeon *d = get_players_num_dungeon(h);
    struct Thing *a = rt_find_creature(PLAYER_GOOD, "KNIGHT", 1);
    struct Thing *b = rt_find_creature(PLAYER_GOOD, "ARCHER", 1);
    struct Thing *orc = rt_find_creature(h, "ORC", 1);
    if (!rt_loaded || !a || !b || !orc)
    {
        rt_check("loaded", false, "missing save or captives");
        rt_done();
        return;
    }
    rt_check("loaded", creature_is_being_tortured(a) && creature_is_being_tortured(b) &&
        d->num_active_creatrs == 10, "two captives after load, army %d/10", (int)d->num_active_creatrs);
    if (!dungeon_has_room_of_role(d, RoRoF_CrPoolSpawn))
    {
        MapSlabCoord x, y;
        if (rt_heart_slab(h, &x, &y))
            place_room(h, get_id(room_desc, "ENTRANCE"), slab_subtile_center(x), slab_subtile_center(y + 4));
    }
    /* An old over-cap army loses no units. Even back at exactly the cap it must wait. */
    struct Thing *extra = rt_make_one(h, "ORC", 1, 1, 0);
    if (!thing_is_invalid(extra))
    {
        process_torture_function(a);
        rt_check("over_cap", d->num_active_creatrs == 11 && a->owner == PLAYER_GOOD,
            "army %d/10", (int)d->num_active_creatrs);
        delete_thing_structure(extra, 0);
    }
    process_torture_function(a);
    delete_thing_structure(orc, 0);
    rt_check("portal_ready", dungeon_has_room_of_role(d, RoRoF_CrPoolSpawn), "a Portal exists before the free place is tested");
    /* A second victim may be processed first. A new break would fail, so the original roll must be kept. */
    game.conf.rules[h].rooms.torture_death_chance = 100;
    process_torture_function(b);
    rt_check("reserved", d->num_active_creatrs == 9 && !generation_available_to_dungeon(d) &&
        !world_risen_counts(h, WRis_Ghost, 1, get_id(creature_desc, "GHOST")) && b->owner == PLAYER_GOOD,
        "army %d/10 before the waiting Knight's turn", (int)d->num_active_creatrs);
    process_torture_function(a);
    rt_check("joins", a->owner == h && !creature_is_kept_in_custody(a) && d->num_active_creatrs == 10 &&
        d->lvstats.creatures_converted == 1, "Knight owner %d, army %d/10", (int)a->owner, (int)d->num_active_creatrs);
    game.conf.rules[h].rooms.torture_death_chance = 0;
    d->max_creatures_attracted = world_rules_creature_cap_with(2);
    process_torture_function(b);
    rt_check("resumes", b->owner == h && d->num_active_creatrs == 11 && d->lvstats.creatures_converted == 2 &&
        generation_available_to_dungeon(d) && world_risen_counts(h, WRis_Ghost, 1, get_id(creature_desc, "GHOST")),
        "Archer owner %d, army %d/12", (int)b->owner, (int)d->num_active_creatrs);
    struct Coord3d pos = a->mappos;
    struct Thing *box = create_object(&pos, ObjMdl_SpecboxStealHero, h, -1);
    if (thing_exists(box))
    {
        box->custom_box.box_kind = 2;
        activate_dungeon_special(box, get_player(h));
        if (thing_exists(box))
            activate_dungeon_special(box, get_player(h));
    }
    rt_check("hero_box", d->num_active_creatrs == 12 && thing_exists(box) && world_progress_box_power(box) == 2,
        "one free place, army %d/12, %d uses left", (int)d->num_active_creatrs,
        thing_exists(box) ? world_progress_box_power(box) : 0);
    rt_done();
}

/* A computer keeper has its own limit and its own reservation. Use the nearest awake
 * keeper, with the test victim already at its device before advancing the break clock. */
static void rt_conversion_ai(void)
{
    if (game.play_gameturn < 200)
        return;
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
    {
        struct WorldKeeperInfo info;
        if (!world_keeper_of_player(p, &info) || !info.set_up || !thing_exists(find_players_dungeon_heart(p)))
            continue;
        struct Room *room = find_room_of_role_with_spare_capacity(p, RoRoF_Torture, 1);
        if (!room_exists(room))
            room = rt_room_beside_heart(p, "TORTURE", -1);
        if (!room_exists(room) || !room_role_matches(room->kind, RoRoF_Torture))
            break;
        struct Coord3d pos;
        pos.x.val = subtile_coord_center(room->central_stl_x);
        pos.y.val = subtile_coord_center(room->central_stl_y);
        pos.z.val = get_floor_height_at(&pos);
        struct Thing *c = create_creature(&pos, get_id(creature_desc, "ARCHER"), PLAYER_GOOD);
        if (!thing_exists(c) || !at_torture_room(c))
            break;
        struct Dungeon *d = get_players_num_dungeon(p);
        const int count = d->num_active_creatrs;
        d->max_creatures_attracted = count;
        game.conf.rules[p].rooms.torture_death_chance = 0;
        torturing(c);
        struct CreatureControl *cc = creature_control_get_from_thing(c);
        cc->tortured.accumulated_torture_points = 30000 * TORTURE_ACCUM_FAC * ROOM_EFFICIENCY_MAX;
        process_torture_function(c);
        rt_check("ai_full", c->owner == PLAYER_GOOD && creature_is_being_tortured(c) &&
            cc->tortured.assigned_torturer != 0 && d->num_active_creatrs == count,
            "keeper %d army %d/%d", (int)p, (int)d->num_active_creatrs, count);
        d->max_creatures_attracted++;
        game.conf.rules[p].rooms.torture_death_chance = 100;
        process_torture_function(c);
        rt_check("ai_joins", c->owner == p && d->num_active_creatrs == count + 1,
            "keeper %d army %d/%d after a place opens", (int)p, (int)d->num_active_creatrs, count + 1);
        rt_done();
        return;
    }
    if (game.play_gameturn > 600)
    {
        rt_check("ai_full", false, "no computer keeper with a working Torture Chamber");
        rt_done();
    }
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
    rt_check("own_entries_apart", apart && (CREATURE_GRAPHICS_INSTANCES == CGI_WaterDrag + 1) && (CGI_GoToSleep == CGI_Custom + 1),
        "%d entries; the 10 own ones written, the 25 stock ones %s", CREATURE_GRAPHICS_INSTANCES, apart ? "unchanged" : "CHANGED");
    memcpy(gfx, keep, sizeof(keep));

    char old_file[] = "[sprites]\nRoar = 700\n";
    char new_file[] = "[sprites]\nJump = 701\nRoar = 702\nWaterDrag = 703\n";
    creature_submerge_set_model(m, true);
    gfx[CGI_Jump] = ANIMATION_NONE;
    parse_creaturemodel_sprites_blocks(m, old_file, (long)strlen(old_file), "animlist (a file of before)", 0);
    rt_check("old_file_leaps", (gfx[CGI_Jump] == 700) && (gfx[CGI_Roar] == 700),
        "a file of before, leap written as Roar 700: Jump %u, Roar %u", gfx[CGI_Jump], gfx[CGI_Roar]);
    gfx[CGI_Jump] = ANIMATION_NONE;
    parse_creaturemodel_sprites_blocks(m, new_file, (long)strlen(new_file), "animlist (a file of now)", 0);
    rt_check("water_drag_apart", (gfx[CGI_WaterDrag] == 703) && (gfx[CGI_Drag] == keep[CGI_Drag])
        && (gfx[CGI_Attack] == keep[CGI_Attack]), "WaterDrag %u, Drag %u, Attack %u", gfx[CGI_WaterDrag], gfx[CGI_Drag], gfx[CGI_Attack]);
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

/* A blind dig order followed by direct reveal (without the normal exploration cleanup).
 * Also exercise a stale task already assigned to an Imp at the moment of the stroke. */
static void rt_portaldig_server(void)
{
    const PlayerNumber h = rt_human();
    MapSlabCoord x, y;
    if (h < 0 || game.play_gameturn != 160 || !rt_heart_slab(h, &x, &y))
        return;
    struct Thing *imp = rt_make_one(h, "IMP", 1, 0, 3);
    if (!thing_exists(imp))
    {
        rt_check("blind", false, "missing Imp");
        rt_done();
        return;
    }
    x += 6;
    const MapSubtlCoord sx = slab_subtile_center(x), sy = slab_subtile_center(y);
    const SubtlCodedCoords target = get_subtile_number(sx, sy);
    rt_slab(h, x - 1, y, SlbT_CLAIMED);
    place_slab_type_on_map(SlbT_ENTRANCE, sx, sy, game.neutral_player_num, 0);
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++)
            conceal_map_block(get_map_block_at(sx + dx, sy + dy), h);
    const TbBool blind = tag_blocks_for_digging_in_area(sx, sy, h);
    rt_check("blind", blind && !subtile_revealed(sx, sy, h), "blind mark %d", blind);
    set_slab_explored(h, x, y);
    rt_check("reveal", find_from_task_list(h, target) < 0, "task after direct reveal %ld", find_from_task_list(h, target));
    if (find_from_task_list(h, target) < 0)
        add_task_list_entry(h, SDDigTask_MineGems, target);
    struct Dungeon *d = get_dungeon(h);
    d->digger_stack_update_turn = 0;
    imp_stack_update(imp);
    TbBool queued = false;
    for (int i = 0; i < d->digger_stack_length; i++)
        if (d->digger_stack[i].task_type == DigTsk_DigOrMine && d->digger_stack[i].stl_num == target)
            queued = true;
    rt_check("portal_clear", !queued && find_from_task_list(h, target) < 0 && !tag_blocks_for_digging_in_area(sx, sy, h),
        "queued %d, task %ld", queued, find_from_task_list(h, target));
    if (find_from_task_list(h, target) < 0)
        add_task_list_entry(h, SDDigTask_MineGems, target);
    struct CreatureControl *cc = creature_control_get_from_thing(imp);
    cc->digger_task_stl = target;
    struct InstanceInfo *dig = creature_instance_info_get(CrInst_DIG);
    creature_instances_func_list[dig->func_idx](imp, dig->func_params);
    rt_check("stale", find_from_task_list(h, target) < 0 && get_slabmap_block(x, y)->kind == SlbT_ENTRANCE,
        "after stroke task %ld", find_from_task_list(h, target));
    rt_ir_slab(game.neutral_player_num, h, x - 2, y, SlbT_GEMS);
    rt_ir_slab(game.neutral_player_num, h, x - 1, y + 1, SlbT_EARTH);
    rt_check("diggable", tag_blocks_for_digging_in_area(sx - 6, sy, h) && tag_blocks_for_digging_in_area(sx - 3, sy + 3, h)
        && find_dig_from_task_list(h, get_subtile_number(sx - 6, sy)) >= 0
        && find_dig_from_task_list(h, get_subtile_number(sx - 3, sy + 3)) >= 0, "real gems and earth");
    rt_done();
}

/* A distant cave used to arrive at level 7 or 8 even beside a new multiplayer start. Probe the
 * same slabs at two stages of that keeper's army, including a translated copy of the start. */
static void rt_neutral_levels(PlayerNumber h, MapSlabCoord x, MapSlabCoord y, int top, const char *check)
{
    int64_t wx, wy;
    world_slab_to_world(x, y, &wx, &wy);
    struct WgThing raw = {0};
    raw.is_creature = 1;
    raw.owner = WgO_Neutral;
    raw.level = 7;
    int seen = 0;
    TbBool valid = world_nearest_start_player(wx, wy) == h;
    for (int i = 0; i < 64; i++)
    {
        raw.x = (double)(wx + i % 8) * STL_PER_SLB + 1;
        raw.y = (double)(wy + i / 8) * STL_PER_SLB + 1;
        const int level = world_generated_thing_level(&raw, 0, 0);
        raw.x -= 1000 * STL_PER_SLB;
        raw.level = 8;
        if (level < top - 2 || level > top || world_generated_thing_level(&raw, 1000, 0) != level)
            valid = false;
        else
            seen |= 1 << (top - level);
        raw.level = 7;
    }
    raw.owner = WgO_Heroes;
    rt_check(check, valid && seen == 7 && world_generated_thing_level(&raw, 0, 0) == 7,
        "keeper %d expected %d-%d seen mask %d", (int)h, top - 2, top, seen);
}

/* Separate the scout and recruit from all other explorers. Neither can cross a slab boundary. */
static void rt_neutral_server(void)
{
    static ThingIndex recruit, spare, hidden;
    static struct Coord3d meeting;
    const PlayerNumber h = rt_human();
    MapSlabCoord x, y;
    const GameTurn t = game.play_gameturn;
    if (h < 0 || t < 100 || !rt_heart_slab(h, &x, &y))
        return;
    struct Dungeon *d = get_dungeon(h);
    if (t == 100)
    {
        x += 15;
        const PlayerNumber neutral = game.neutral_player_num;
        for (int dy = -1; dy <= 1; dy++)
            for (int dx = -1; dx <= 3; dx++)
                rt_ir_slab(neutral, h, x + dx, y + dy, dy == 0 && (dx == 0 || dx == 2) ? SlbT_PATH : SlbT_ROCK);
        struct Thing *last = INVALID_THING;
        for (int i = 0; i < 10 && d->num_active_creatrs < 10; i++)
            last = rt_make_one(h, "ORC", 1, 0, i % 3);
        struct Thing *scout = rt_make_one(h, "IMP", 1, 45, 0);
        if (!thing_exists(scout))
        {
            rt_check("full", false, "missing scout");
            rt_done();
            return;
        }
        struct Coord3d pos = scout->mappos;
        pos.x.val += COORD_PER_STL;
        struct Thing *worker = create_creature(&pos, get_id(creature_desc, "IMP"), neutral);
        pos.x.val -= 2 * COORD_PER_STL;
        struct Thing *orc = create_creature(&pos, get_id(creature_desc, "ORC"), neutral);
        pos.x.val += 7 * COORD_PER_STL;
        struct Thing *other = create_creature(&pos, get_id(creature_desc, "TROLL"), neutral);
        if (!thing_exists(last) || !thing_exists(orc) || !thing_exists(worker) || !thing_exists(other))
        {
            rt_check("full", false, "missing creature");
            rt_done();
            return;
        }
        init_creature_level(last, 6); /* One veteran among new fighters must not set the cave level. */
        rt_neutral_levels(h, x - 15, y, 3, "early_levels");
        spare = last->index;
        recruit = orc->index;
        meeting = orc->mappos;
        hidden = other->index;
        check_map_explored(scout, scout->mappos.x.stl.num, scout->mappos.y.stl.num);
        rt_check("full", orc->owner == neutral && d->num_active_creatrs == 10, "owner %d army %d", orc->owner, d->num_active_creatrs);
        rt_check("worker", worker->owner == h, "Imp owner %d", worker->owner);
    }
    /* Two scouts see the same Orc for over 20 seconds. Break contact for
     * another 22 seconds, then meet again with the same full army. */
    if (t == 540)
        rt_res_put(thing_get(recruit), &thing_get(hidden)->mappos);
    if (t == 980)
        rt_res_put(thing_get(recruit), &meeting);
    if (t == 1020)
    {
        rt_check("still_full", thing_get(recruit)->owner == game.neutral_player_num && d->num_active_creatrs == 10,
            "owner %d army %d", thing_get(recruit)->owner, d->num_active_creatrs);
        world_remove_thing_quietly(thing_get(spare));
    }
    if (t == 1050)
    {
        rt_check("retry", thing_get(recruit)->owner == h && d->num_active_creatrs == 10, "owner %d army %d",
            thing_get(recruit)->owner, d->num_active_creatrs);
        rt_check("wall", thing_get(hidden)->owner == game.neutral_player_num, "other owner %d", thing_get(hidden)->owner);
        int guard = 0;
        for (ThingIndex i = d->creatr_list_start; i > 0 && guard++ < CREATURES_COUNT; )
        {
            struct Thing *fighter = thing_get(i);
            i = creature_control_get_from_thing(fighter)->players_next_creature_idx;
            init_creature_level(fighter, 4);
        }
        rt_neutral_levels(h, x, y, 5, "trained_levels");
        rt_done();
    }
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
        /* The west end can lie beyond the Heart's loaded pages. Painting
           an absent page drops jobs before the reachability test sees them. */
        world_load_chunks_round(rir.bx0 + 7, hy, 1);
        for (MapSlabCoord y = rir.by0; y <= rir.by1; y++)
        {
            for (MapSlabCoord x = rir.bx0; x <= rir.bx1; x++)
                if (!world_slab_loaded(x, y))
                {
                    rt_check("box_ready", false, "unloaded ground at (%d,%d)", (int)x, (int)y);
                    rt_done();
                    return;
                }
        }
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
        int paths = 0;
        for (MapSlabCoord y = rir.by0 + 1; y < rir.by1; y++)
            for (MapSlabCoord x = rir.bx0 + 2; x < rir.bx1; x += 2)
                if (get_slabmap_block(x, y)->kind == SlbT_PATH &&
                    slabmap_owner(get_slabmap_block(x - 1, y)) == h &&
                    slabmap_owner(get_slabmap_block(x + 1, y)) == h)
                    paths++;
        rt_check("box_ready", paths == 78, "%d of 78 paths between strips of claimed ground", paths);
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
    int equipped, eligible, wrong_gear;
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
            if (world_keepsake_set_of(t)) ++rcc.equipped;
            if (!thing_is_creature_digger(t))
            {
                ++rcc.eligible;
                if (!rt_garrison_gems(t, min(3, world_keepsake_creature_slots(t)), 7)) ++rcc.wrong_gear;
            }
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
        rt_check("circle4_gear", rcc.n && !rcc.equipped, "%d of %d with Gems", rcc.equipped, rcc.n);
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
        rt_check("siege9_gear", rcc.eligible && !rcc.wrong_gear && rcc.equipped == rcc.eligible,
            "%d equipped, %d eligible, %d wrong grades", rcc.equipped, rcc.eligible, rcc.wrong_gear);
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
/* Move Only runs the stock Prison1 check. Exercise both directions, starting with
   the joining player's actual defaults and then switching both off with a Prison. */

#define RT_AI_AT 200
#define RT_AI_WATCH 1500
static struct {
    unsigned long kept0;
    int samples, imprison_off, flee_off;
    GameTurn first_off;
} rai;

/* Start a discovered expedition with real rooms and creatures, keep half
 * the dungeon home, then trigger a breach during deployment. */
static void rt_assistfield_server(void)
{
    const PlayerNumber h = rt_human();
    MapSlabCoord x, y;
    if (h < 0 || !rt_heart_slab(h,&x,&y)) return;
    const GameTurn t = game.play_gameturn;
    struct Dungeon *d = get_players_num_dungeon(h);
    static int away, peak, here, pinned;
    static ThingIndex lock;
    if (t == 200)
    {
        player_add_offmap_gold(h,50000);
        for (int i = 0; i < 9; ++i)
        {
            struct Thing *c = rt_make_one(h,"ORC",8,i%3-1,i/3+2);
            if (i == 0 && !thing_is_invalid(c)) lock = c->index;
        }
        char line[64];
        snprintf(line,sizeof(line),"lock creature %d",lock);
        world_assist_command(-1,h,line);
        world_assist_command(-1,h,"books manual");
        set_autopilot_type(h,1);
        if (!(d->computer_enabled & 1)) toggle_computer_player(h);
    }
    if (t == 350)
    {
        rt_check("wait",!is_room_available(h,RoK_LIBRARY),"Library while books are manual %d",is_room_available(h,RoK_LIBRARY));
        world_assist_command(-1,h,"books auto");
    }
    if (t == 600)
    {
        rt_check("books",is_room_available(h,RoK_LIBRARY) && is_room_available(h,RoK_TRAINING),
            "Library %d Training %d",is_room_available(h,RoK_LIBRARY),is_room_available(h,RoK_TRAINING));
        struct WorldLevelEntry entries[16];
        const int n = world_level_entries(h,0,entries,16);
        for (int j = 0; j < n; ++j)
            if (entries[j].owned && entries[j].kind == RoK_LAIR)
            {
                world_level_focus_packet(h,entries[j].entry);
                pinned = entries[j].entry+1;
            }
        for (int k = 16; k <= 24; ++k)
            if (!get_slabmap_block(x+k,y)->room_index) rt_slab(h,x+k,y,SlbT_CLAIMED);
        rt_slab(PLAYER_GOOD,x+25,y,SlbT_CLAIMED);
        place_room(PLAYER_GOOD,RoK_LAIR,slab_subtile_center(x+25),slab_subtile_center(y));
        reveal_map_area(h,slab_subtile(x+16,0),slab_subtile(x+26,2),slab_subtile(y-1,0),slab_subtile(y+1,2));
    }
    if (t >= 600 && t%10 == 0)
    {
        int guard = 0;
        here = away = 0;
        for (ThingIndex i = d->creatr_list_start; i && guard++ < CREATURES_COUNT;)
        {
            const struct Thing *u = thing_get(i);
            const struct CreatureControl *c = creature_control_get_from_thing(u);
            if (thing_is_invalid(u) || creature_control_invalid(c)) break;
            i = c->players_next_creature_idx;
            if (thing_is_picked_up(u) || thing_is_creature_digger(u)) continue;
            if (subtile_slab(u->mappos.x.stl.num) >= x+16) away++;
            else here++;
        }
        if (t < 1250) peak = max(peak,away);
    }
    if (t == 1250)
    {
        rt_check("deployment",peak > 0 && peak <= 6 && here >= 3,"peak %d away, %d home",peak,here);
        rt_check("locked",lock && world_assist_locked(thing_get(lock)) &&
            subtile_slab(thing_get(lock)->mappos.x.stl.num) < x+16,"protected Orc %d",lock);
        rt_check("pinned",pinned && game.world_room_researching[h] == pinned,"chosen %d current %d",pinned,game.world_room_researching[h]);
        d->times_broken_into++;
    }
    if (t == 2050)
    {
        rt_check("recall",peak && away < peak,"peak %d away, %d after breach",peak,away);
        rt_done();
    }
}

/* Observe real automatic actions, including two preset changes. */
static void rt_assistplan_server(void)
{
    const PlayerNumber h = rt_human();
    if (h < 0) return;
    const GameTurn t = game.play_gameturn;
    static int spent, gem = -1;
    static ThingIndex orc;
    static uint32_t initial;
    struct Dungeon *d = get_players_num_dungeon(h);
    if (t == 200)
    {
        struct Thing *a = rt_make_one(h,"ORC",12,2,3);
        if (!thing_is_invalid(a)) orc = a->index;
        world_set_player_xp(h,world_pentagram_level_xp(8));
        spent = world_pentagram_spent(h);
        gem = rt_att_gem(h,WksS_Health,100,WksP_Displacement,15,0);
        if (gem >= 0) initial = game.world_keepsakes[h][gem].id;
        set_autopilot_type(h,1);
        if (!(d->computer_enabled & 1)) toggle_computer_player(h);
    }
    if (t == 500)
    {
        rt_check("safe_default",orc && initial && world_pentagram_spent(h) == spent &&
            !world_champion_named(h) && game.world_keepsakes[h][gem].id == initial,
            "spent %d, Champion %d, inventory slot %d",world_pentagram_spent(h)-spent,world_champion_named(h),gem);
        char lock[64];
        snprintf(lock,sizeof(lock),"lock gem %d",gem+1);
        world_assist_command(-1,h,lock);
        world_assist_command(-1,h,"points auto");
        world_assist_command(-1,h,"champion auto");
        world_assist_command(-1,h,"gems auto");
        set_autopilot_type(h,2);
    }
    if (t == 850)
    {
        rt_check("automatic",world_pentagram_spent(h) > spent && world_champion_named(h),
            "spent %d, Champion %d",world_pentagram_spent(h)-spent,world_champion_named(h));
        rt_check("gem_lock",initial && game.world_keepsakes[h][gem].id == initial,"protected slot %d",gem);
        char unlock[64];
        snprintf(unlock,sizeof(unlock),"unlock gem %d",gem+1);
        world_assist_command(-1,h,unlock);
        world_assist_command(-1,h,"points manual");
        spent = world_pentagram_spent(h);
        world_set_player_xp(h,world_pentagram_level_xp(12));
        set_autopilot_type(h,4);
    }
    if (t == 1200)
    {
        rt_check("equipped",initial && !game.world_keepsakes[h][gem].id && orc &&
            world_keepsake_set_of(thing_get(orc)) != NULL,"released slot %d, Orc %d",gem,orc);
        rt_check("manual",world_pentagram_spent(h) == spent && world_pentagram_free(h) > 0,
            "Move Only kept %d free points",world_pentagram_free(h));
        set_autopilot_type(h,3);
    }
    if (t == 1500)
    {
        const size_t size = world_assist_size();
        uint8_t *copy = size ? malloc(size) : NULL;
        TbBool ok = false;
        if (copy)
        {
            world_assist_save(copy);
            world_assist_reset();
            ok = world_assist_load(copy,size);
            free(copy);
        }
        rt_check("saved",ok && world_assist_size() == size,"assistant extra %lu bytes",(unsigned long)size);
    }
    if (t == 2500)
    {
        int risk = 0;
        const long eta = world_assist_deadline(h,0,&risk);
        rt_check("forecast",risk == 3 && eta > 0 && eta < 2400 && world_siege_dial(h) == 1,
            "Siege dial %d, risk %d, ETA %ld turns",world_siege_dial(h),risk,eta);
        rt_check("retained",world_pentagram_spent(h) == spent,"saved policy spent %d extra",world_pentagram_spent(h)-spent);
        rt_done();
    }
}

static void rt_book_room(PlayerNumber p, int x, int y, RoomKind kind, int side);

/* The game drives Options through KFX_GAME_MENU. Check the world's copy
   after each edit, including edits made while the menu pauses the game. */
static void rt_assistoptions_server(void)
{
    static int next;
    const PlayerNumber h = rt_human();
    if (h < 0 || player_is_placeholder(get_player(h)))
        return;
    struct Dungeon *d = get_players_num_dungeon(h);
    if (dungeon_invalid(d) || !(d->creature_tendencies & CrTend_Chosen))
        return;
    const int value = d->creature_tendencies & (CrTend_Imprison | CrTend_Flee);
    if (!next)
    {
        set_autopilot_type(h, 4);
        if (!(d->computer_enabled & 1))
            toggle_computer_player(h);
        rt_check("start", value == 0 && (d->computer_enabled & 1), "Move Only, initial choices %d", value);
        next = 1;
        return;
    }
    static const int expected[] = {0, CrTend_Imprison, CrTend_Imprison | CrTend_Flee, CrTend_Flee, 0};
    static const char *const checks[] = {"start", "imprison", "both", "flee", "neither"};
    if (value == expected[next-1])
        return;
    rt_check(checks[next], value == expected[next] && (d->computer_enabled & 1),
        "server has %d, expected %d with Assist on", value, expected[next]);
    if (value != expected[next] || next == 4)
        rt_done();
    else
        next++;
}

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
        rt_check("defaults", player_creature_tends_to(h, CrTend_Imprison) && player_creature_tends_to(h, CrTend_Flee),
            "the new Keeper received both enabled options from the joining player");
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
    if (t > RT_AI_AT + RT_AI_WATCH)
    {
        if (t < RT_AI_AT + RT_AI_WATCH + 900)
            return;
        const unsigned long attempts = computer_prison_tendency_kept() - rai.kept0;
        rt_check("prison", attempts > 0 && !player_creature_tends_to(h, CrTend_Imprison),
            "Imprison stayed off with a Prison through %lu attempts to enable it", attempts);
        rt_check("flee_off", !player_creature_tends_to(h, CrTend_Flee), "Flee stayed off");

        /* Exercise the other computer-controlled human seat without
           disconnecting the test client. */
        const unsigned int flags = player->allocflags;
        const unsigned char choices = dungeon->creature_tendencies;
        const TbBool away = world_caretaker_start(h);
        if (away)
        {
            game_action(h, GA_SetTendencies, 0, 0, 0, CrTend_Imprison | CrTend_Flee, 0);
            world_caretaker_end(h);
            player->allocflags = flags;
            toggle_computer_player(h);
        }
        rt_check("caretaker", away && dungeon->creature_tendencies == choices, "caretaker kept both choices");
        rt_done();
        return;
    }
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

    MapSlabCoord x, y;
    if (!rt_heart_slab(h, &x, &y)) { rt_check("heart", false, "no Heart"); rt_done(); return; }
    rt_book_room(h, x+3, y-1, RoK_PRISON, 3);
    toggle_creature_tendencies(player, CrTend_Imprison);
    const unsigned char selected = dungeon->creature_tendencies;
    TbBool preserved = true;
    for (int mode = 1; mode <= COMPUTER_ASSIST_TYPES_COUNT; mode++)
    {
        set_autopilot_type(h, mode);
        game_action(h, GA_SetTendencies, 0, 0, 0, CrTend_Imprison, 0);
        if (dungeon->creature_tendencies != selected)
            preserved = false;
    }
    rt_check("presets", preserved && (selected & (CrTend_Imprison | CrTend_Flee)) == CrTend_Flee,
        "all four presets kept Imprison off and Flee on");
    /* Isolate the scheduled prison check from any failed preset check. */
    set_creature_tendencies(player, CrTend_Imprison, false);
    set_creature_tendencies(player, CrTend_Flee, false);
    rai.kept0 = computer_prison_tendency_kept();
}

/* Use the real generator, day clock, streamed pages and restored site record.
 * Count guards in the world, including casualties, independently of the roster. */
/* Isolate path finding and attacks. Wound the targets and clear the
 * garrison, then let the prisoners do the rest without Keeper orders. */
static void rt_rescue_server(void)
{
    static int64_t x,y;
    static int n,first,departed;
    GameTurn turn=game.play_gameturn;
    PlayerNumber h=rt_human();
    if (h<0 || turn<50) return;
    if (turn==50)
    {
        int tier;
        int64_t gx,gy,ex,ey;
        world_stronghold_test_target(0,8,8,&x,&y,&n,&gx,&gy,&ex,&ey,&tier);
    }
    if (n && turn%8==2) world_load_chunks_round_world(x+n/2,y+n/2,1+n/32);
    if (turn%20!=0 || turn<100) return;
    int goals=0,doors=0,hearts=0,walking=0,leaving=0,rx=0,ry=0;
    for (int i=1; i<THINGS_COUNT; ++i)
    {
        struct Thing *t=thing_get(i);
        if (!thing_exists(t) || t->health<=0) continue;
        int64_t wx,wy;
        world_slab_to_world(subtile_slab(t->mappos.x.stl.num),subtile_slab(t->mappos.y.stl.num),&wx,&wy);
        if (wx<x || wy<y || wx>=x+n || wy>=y+n) continue;
        if (t->class_id==TCls_Creature && world_sh_freed(t))
        {
            if (creature_control_get_from_thing(t)->party.original_objective>=SH_LEAVE) ++leaving;
            ++walking;
            rx=wx-x; ry=wy-y;
        }
        if (t->owner!=PLAYER_GOOD) continue;
        if (t->class_id==TCls_Trap || t->class_id==TCls_Creature)
            delete_thing_structure(t,false);
        else if (t->class_id==TCls_Object && (t->flags&TAF_ShObjective))
        {
            ++goals;
            if (turn==100)
                apply_damage_to_thing(t,t->health-(t->valuable.unusedparam!=ShO_Cage),h);
        }
        else if (t->class_id==TCls_Door)
        {
            ++doors;
            if (turn==100 && !(t->flags&TAF_ShSealed)) t->health=1;
        }
        else if (t->class_id==TCls_Object && thing_is_dungeon_heart(t))
        {
            ++hearts;
            t->health=1;
        }
    }
    if (turn==100) first=goals;
    if (turn==120) rt_check("rebels",walking==2 && first>3,"released %d into %d goals",walking,first);
    if (turn%200==0) rt_value("route","%d goals %d doors %d hearts %d walking at %d,%d",goals,doors,hearts,walking,rx,ry);
    if (leaving) departed=1;
    if ((departed && !walking) || turn>=3000)
    {
        rt_check("raid",!goals && !hearts && departed && !walking,"goals %d, hearts %d, left %d, walking %d",goals,hearts,departed,walking);
        rt_done();
    }
}

/* A ritual summon and an ordinary Avatar of the same level must have different
 * combat stats. Let three unassisted Skeletons fight the summon on open ground. */
static void rt_ritual_server(void)
{
    static ThingIndex enemy, team[3];
    const GameTurn turn = game.play_gameturn;
    const PlayerNumber h = rt_human();
    if (h < 0 || turn < 100)
        return;
    if (turn == 100)
    {
        MapSlabCoord x, y;
        if (!rt_heart_slab(h, &x, &y))
            return;
        for (int dx = -2; dx <= 2; ++dx)
            for (int dy = 3; dy <= 7; ++dy)
                rt_slab(h, x+dx, y+dy, SlbT_CLAIMED);
        struct Coord3d pos = {0};
        pos.x.val = subtile_coord_center(slab_subtile_center(x));
        pos.y.val = subtile_coord_center(slab_subtile_center(y+5));
        pos.z.val = get_floor_height_at(&pos);
        struct Thing *a = create_creature(&pos, get_id(creature_desc,"AVATAR"), PLAYER_GOOD);
        if (!thing_is_creature(a))
            return;
        enemy = a->index;
        struct CreatureControl *cc = creature_control_get_from_thing(a);
        init_creature_level(a, 2);
        const int hp = cc->max_health, str = calculate_correct_creature_strength(a);
        cc->party.original_objective = SH_AVATAR;
        init_creature_level(a, 2);
        const long hit = calculate_melee_damage(a, 100);
        rt_check("profile", hp == 5100 && str == 255 && cc->max_health == 1360 &&
            calculate_correct_creature_strength(a) == 68 && (hit == 68 || hit == 136) &&
            !world_boss_is_active(a) && !world_dodge_bypass_percent(a),
            "ordinary HP/strength %d/%d, ritual %d/%ld, sword %ld", hp, str,
            (int)cc->max_health, calculate_correct_creature_strength(a), hit);
        for (int k = 0; k < 3; ++k)
        {
            struct Coord3d at = pos;
            at.x.val += (k-1)*COORD_PER_STL;
            if (k == 1) at.y.val += COORD_PER_STL;
            struct Thing *b = create_creature(&at, get_id(creature_desc,"SKELETON"), h);
            if (!thing_is_creature(b))
                return;
            team[k] = b->index;
            init_creature_level(b, 2);
            set_creature_in_combat_to_the_death(b, a, AttckT_Melee);
            if (!k) set_creature_in_combat_to_the_death(a, b, AttckT_Melee);
        }
    }
    struct Thing *a = thing_get(enemy);
    const TbBool alive = thing_is_creature(a) && a->model == get_id(creature_desc,"AVATAR") && a->health > 0;
    int left = 0;
    for (int k = 0; k < 3; ++k)
    {
        struct Thing *b = thing_get(team[k]);
        if (thing_is_creature(b) && b->model == get_id(creature_desc,"SKELETON") && b->health > 0)
            ++left;
    }
    if (alive && left && turn < 1000)
        return;
    rt_check("fight", enemy && !alive && left, "turn %lu, Avatar HP %d, Skeletons left %d",
        (unsigned long)turn, alive ? (int)a->health : 0, left);
    rt_done();
}

/* Only the design rolls are fixed in this scenario. Exercise both outcomes
 * using generated sites, real combat damage and a round trip through OPS. */
static void rt_objectives_server(void)
{
    static int64_t x[2],y[2],gx[2],gy[2];
    static ThingIndex survivor;
    static GameTurn released;
    static int n[2], freed, leaving, saw_avatar;
    const GameTurn turn=game.play_gameturn;
    PlayerNumber h=rt_human();
    if (h<0 || turn<50) return;
    if (turn==50)
    {
        rt_give(h,"ORC",6,4);
        for (int f=0; f<2; ++f)
        {
            int tier;
            int64_t ex,ey;
            world_stronghold_test_target(f,8,8,&x[f],&y[f],&n[f],&gx[f],&gy[f],&ex,&ey,&tier);
        }
    }
    /* After the release only the prisoners and ordinary streaming keep
       these sites active. No test camera or repeated test load is needed. */
    if (turn<=124 && turn%16==2)
        for (int f=0; f<2; ++f)
            if (n[f]) world_load_chunks_round_world(x[f]+n[f]/2,y[f]+n[f]/2,1+n[f]/32);
    /* The site's invasion check is on turn 107. Give it an actual
       intruder on that tick even when the new corridor is full of traps. */
    if (turn==106)
    {
        for (int f=0; f<2; f++)
        {
            MapSlabCoord sx,sy;
            if (!world_engine_slab(gx[f],gy[f],&sx,&sy)) continue;
            struct Coord3d pos;
            pos.x.val=subtile_coord_center(slab_subtile_center(sx));
            pos.y.val=subtile_coord_center(slab_subtile_center(sy));
            pos.z.val=0;
            create_creature(&pos,get_id(creature_desc,"TROLL"),h);
        }
    }
    /* Keep one rescued ally alive for the timed blessing, Heart and exit
     * checks. If both die fighting the garrison, their remote site can
     * unload before the scripted attack. Leave navigation, combat, site
     * streaming and departure to the game. The rescue scenario separately
     * exercises a complete raid without healing the prisoners. */
    if (survivor && turn <= 944)
    {
        struct Thing *ally = thing_get(survivor);
        if (world_sh_freed(ally) && ally->creation_turn == released && ally->health > 0)
            ally->health = creature_control_get_from_thing(ally)->max_health;
    }
    /* Test a fresh reinforcement on the premises. The liberated prisoners
       can wipe out the initial patrol before the blessing is cast. */
    if (turn==920)
    {
        MapSlabCoord sx,sy;
        if (world_engine_slab(gx[0],gy[0],&sx,&sy))
        {
            struct Coord3d pos;
            pos.x.val=subtile_coord_center(slab_subtile_center(sx));
            pos.y.val=subtile_coord_center(slab_subtile_center(sy));
            pos.z.val=get_floor_height_at(&pos);
            create_creature(&pos,get_id(creature_desc,"ARCHER"),PLAYER_GOOD);
        }
    }
    if (turn!=100 && turn!=124 && turn!=150 && turn!=180 && turn!=220 && turn!=920 &&
        turn!=944 && turn!=970 && turn!=1100) return;
    int flowers=0;
    int fell=0,doors=0,hearts=0,swords=0,art=0,cages=0,racks=0,bells=0,standards=0,fountains=0;
    int captives=0,blessed=0,armoured=0,cubes=0,commanders=0,corrupt=0;
    const int cube=get_id(trap_desc,"GELATINOUS_CUBE_TRAP");
    struct Thing *avatar=INVALID_THING, *runner=INVALID_THING, *bell=INVALID_THING;
    for (int i=1; i<THINGS_COUNT; i++)
    {
        struct Thing *t=thing_get(i);
        if (!thing_exists(t) || t->health<=0) continue;
        int64_t wx,wy;
        world_slab_to_world(subtile_slab(t->mappos.x.stl.num),subtile_slab(t->mappos.y.stl.num),&wx,&wy);
        int f=0;
        while (f<2 && (wx<x[f] || wx>=x[f]+n[f] || wy<y[f] || wy>=y[f]+n[f])) ++f;
        if (f==2) continue;
        if (t->class_id==TCls_Trap && t->model==cube && t->trap.num_shots==1 && (t->rendering_flags&TRF_Invisible)) ++cubes;
        if (t->class_id==TCls_Door && (t->flags&TAF_ShSealed))
        {
            HitPoints hp=t->health;
            if (turn==100) apply_damage_to_thing(t,5000,h);
            if (t->health==hp) ++doors;
        }
        if (t->class_id==TCls_Creature)
        {
            if (world_sh_freed(t))
            {
                if (!f && turn == 124 && !survivor)
                {
                    survivor = t->index;
                    released = t->creation_turn;
                }
                ++captives;
                if (creature_control_get_from_thing(t)->party.original_objective>=SH_LEAVE) ++leaving;
            }
            if (t->owner!=PLAYER_GOOD) continue;
            if (t->flags&TAF_ShCaptain) ++commanders;
            if (f && creature_control_get_from_thing(t)->party.original_objective==SH_MARK) runner=t;
            if (creature_control_get_from_thing(t)->party.original_objective==SH_AVATAR) avatar=t;
            if (world_sh_bonus(t,ShStat_Armour)>=110) ++armoured;
            if (!f && world_sh_bonus(t,ShStat_Defence)==120 && world_sh_bonus(t,ShStat_Dexterity)==120 &&
                world_sh_bonus(t,ShStat_Melee)==120) ++blessed;
        }
        if (t->class_id!=TCls_Object) continue;
        if (thing_is_dungeon_heart(t) && t->owner==PLAYER_GOOD)
        {
            ++hearts;
            if (turn==944)
            {
                apply_damage_to_thing(t,10000000,h);
                if (t->health<=0) ++fell;
            }
        }
        if (!(t->flags & TAF_ShObjective)) continue;
        int kind=t->valuable.unusedparam;
        if (kind==ShO_Sword)
        {
            ++swords;
            if (t->anim_sprite==get_anim_id_("SH_SWORD")) ++art;
            if (turn==100)
            {
                const int full=t->health;
                apply_damage_to_thing(t,full/2,h);
                if (full==t->valuable.gold_stored && t->health==full-full/2 && t->last_turn_damaged==turn) ++flowers;
            }
        }
        racks+=kind==ShO_Rack;
        bells+=kind==ShO_Bell;
        if (kind==ShO_Bell && f) bell=t;
        cages+=kind==ShO_Cage;
        fountains+=kind==ShO_Fountain;
        if (kind==ShO_Fountain && f)
        {
            if (turn==100)
            {
                int sx=subtile_slab(t->mappos.x.stl.num),sy=subtile_slab(t->mappos.y.stl.num);
                set_slab_owner(sx-1,sy,h);
                set_slab_owner(sx+1,sy,h);
                set_slab_owner(sx,sy+1,h);
            }
            if (t->owner==h && t->anim_sprite==get_anim_id_("SH_TAINTED")) ++corrupt;
        }
        standards+=kind==ShO_Standard;
        if ((turn==100 && (kind==ShO_Cage || kind==ShO_Standard || (kind==ShO_Bell && !f))) ||
            (turn==150 && (kind==ShO_Sword || kind==ShO_Rack)) || (turn==920 && kind==ShO_Altar && !f))
            apply_damage_to_thing(t,5000,h);
    }
    if (turn==100)
    {
        if (thing_exists(runner) && thing_exists(bell))
            move_thing_in_map(runner,&bell->mappos);
        rt_check("sites",hearts==1 && swords>=2 && cages==2 && racks==4 && bells==2 && fountains==2 && standards==2,
            "hearts %d swords %d cages %d racks %d bells %d fountains %d standards %d",hearts,swords,cages,racks,bells,fountains,standards);
        rt_check("art",art==swords && art>0,"%d swords with custom art",art);
        rt_check("flowers",flowers==swords && flowers>0,"%d objectives retained maximum after hit",flowers);
        rt_check("sealed",doors>=2,"%d golden doors resisted damage",doors);
        rt_check("cube",cube<=0 || cubes==2,"trap kind %d hidden ambushes %d",cube,cubes);
    }
    if (turn==124)
    {
        freed=captives;
        rt_check("free",captives==4 && !cages && !standards && bells==1,"independent %d, cages %d standards %d bells %d",captives,cages,standards,bells);
        rt_check("armour",armoured>0,"%d heroes receive armour",armoured);
    }
    if (turn==150)
    {
        size_t len=world_outposts_save_size();
        uint8_t *buf=malloc(len);
        TbBool restored=false;
        if (buf)
        {
            world_outposts_save(buf);
            restored=world_outposts_load(buf,len);
            free(buf);
        }
        rt_check("record",restored,"OPS %lu bytes",(unsigned long)len);
    }
    if (turn==180)
        rt_check("corruption",corrupt==1,"claimed and restored %d fountains",corrupt);
    if (turn==180)
        rt_check("unlock",!swords && !doors && !racks && !cages,"after load %d swords %d doors %d racks %d cages",swords,doors,racks,cages);
    if (turn==220)
    {
        int heard=0;
        for (int i=0; i<game.sh_reports; ++i)
        {
            const struct ShIntel *v=&game.sh_intel[i];
            if (v->bell_turn) heard|=1<<v->family;
        }
        rt_check("alarm",heard==2,"only the intact fortress bell rang, mask %d",heard);
        rt_check("commanders",commanders>0,"%d crowned leaders",commanders);
    }
    if (turn==920)
    {
        struct WorldArmy army;
        world_threat_army(h,&army);
        if (thing_exists(avatar)) saw_avatar=creature_control_get_from_thing(avatar)->exp_level+1;
        rt_check("summon",saw_avatar==army.best+2,"Avatar level %d best %d",saw_avatar,army.best);
        const int hp = thing_exists(avatar) ? get_thing_max_health(avatar) : 0;
        rt_check("summon_stats", saw_avatar && hp == compute_creature_max_health(800,saw_avatar-1),
            "summoned Avatar level %d has %d maximum health",saw_avatar,hp);
        rt_check("bless",blessed>0,"%d heroes with all three bonuses",blessed);
        if (thing_exists(avatar)) kill_creature(avatar,INVALID_THING,h,CrDed_NoUnconscious);
    }
    if (turn==944) rt_check("heart",fell==1,"lethal hits on live Hearts %d",fell);
    if (turn==944) rt_check("lift",!blessed && !thing_exists(avatar),"blessed %d, avatar %d",blessed,thing_exists(avatar));
    if (turn==1100)
    {
        rt_check("exit",freed && leaving && !captives,"freed %d, celebrating or leaving %d, left %d",freed,leaving,captives);
        rt_done();
    }
}

/* The reference castle's authored slab positions, independent of the runtime link table. */
kfx_rewindable static struct Coord3d ward_view;
static void rt_undead_client(void)
{
    if (!ward_view.x.val) return;
    static long seen;
    if (!seen) seen = game.play_gameturn;
    if (game.play_gameturn < seen + 35) return;
    for (ThingIndex i=get_list_for_thing_class(TCls_Door)->index; i>0; i=thing_get(i)->next_of_class)
    {
        struct Thing *door=thing_get(i);
        if (!undead_sealed(door)) continue;
        if (game.play_gameturn < seen + 145) return;
        rt_check("black", world_display_colour(door->owner)==7, "Black seal on client owner %d", door->owner);
        rt_done();
        return;
    }
    if (game.play_gameturn > seen + 240)
    {
        rt_check("black", false, "no field among %d doors map %d visible %d",get_list_for_thing_class(TCls_Door)->count,
            map_block_invalid(get_map_block_at(ward_view.x.stl.num,ward_view.y.stl.num)),
            subtile_revealed(ward_view.x.stl.num,ward_view.y.stl.num,my_player_number));
        rt_done();
    }
}
/* The door thing can survive a terrain rebuild with the wrong graphics. Check
 * all nine columns against its current animation, including open doors. */
static void rt_undead_doors(PlayerNumber p, int expected_count)
{
    int doors = 0, broken = 0;
    for (ThingIndex i = get_list_for_thing_class(TCls_Door)->index; i; i = thing_get(i)->next_of_class)
    {
        const struct Thing *door = thing_get(i);
        if (door->owner != p) continue;
        doors++;
        MapSubtlCoord x = door->mappos.x.stl.num, y = door->mappos.y.stl.num;
        int kind = get_door_model_stats(door->model)->slbkind[door->door.orientation];
        int frame = door->door.closing_counter / 256;
        const struct SlabSet *set = &game.slabset[SLABSETS_PER_SLAB * kind + frame];
        for (int j = 0; j < 9; j++)
        {
            const struct Column *actual = get_column_at(x-1+j%3, y-1+j/3);
            const struct Column *expected = get_column(-set->col_idx[j]);
            if (get_slabmap_for_subtile(x,y)->kind != kind || actual->solidmask != expected->solidmask)
            {
                SYNCLOG("Door %d at %d,%d kind %d frame %d column %d mask %d expected %d",
                    i,x,y,kind,frame,j,actual->solidmask,expected->solidmask);
                broken++;
                break;
            }
        }
    }
    rt_check("doors",doors==expected_count && !broken,"doors %d broken %d",doors,broken);
}

static void rt_undead_server(void)
{
    static const int blackglass[][2] = {{13,13},{71,13},{13,65},{71,65},{30,25},{54,25},{30,45},{54,45},
        {42,23},{28,35},{56,35},{42,47},{42,28},{35,35},{49,35},{42,42}};
    static const int gloamspire[][2] = {{9,17},{36,8},{62,39},{100,38},{85,12},{96,7},{95,18},{119,8},
        {79,9},{79,15},{85,24},{93,24},{103,16},{109,10},{109,22},{115,16}};
    const TbBool spire = strcmp(rt_scen()->name,"gloamspire")==0;
    const int (*pos)[2] = spire ? gloamspire : blackglass;
    const int heart_x = spire ? 109 : 42, heart_y = spire ? 16 : 35;
    long t = game.play_gameturn;
    if (t < 200) return;
    PlayerNumber p;
    struct WorldKeeperInfo info;
    for (p = 0; p < PLAYERS_COUNT; p++)
        if (undead_keeper(p) && world_keeper_of_player(p, &info) && info.set_up) break;
    if (p >= PLAYERS_COUNT)
    {
        if (t >= 300) { rt_check("castle", false, "no Black keeper"); rt_done(); }
        return;
    }
    static long start;
    if (!start) start = t;
    t -= start;
    struct Thing *v[16] = {0};
    int ne = 0, nd = 0, outer = 0, inner = 0;
    for (int i = 0; i < 16; i++)
    {
        MapSlabCoord x, y;
        if (!world_engine_slab(info.heart_x + pos[i][0]-heart_x, info.heart_y + pos[i][1]-heart_y, &x, &y)) continue;
        MapSubtlCoord sx = slab_subtile_center(x), sy = slab_subtile_center(y);
        v[i] = i < 8 ? get_object_at_subtile_of_model_and_owned_by(sx, sy, get_id(object_desc,"SCAVENGE_EYE"), p) :
            get_door_for_position(sx, sy);
        if (!thing_exists(v[i])) continue;
        if (i < 8) ne += undead_eye(v[i]);
        else
        {
            nd++;
            if (i < 12) outer += undead_sealed(v[i]);
            else inner += undead_sealed(v[i]);
        }
    }
    if (ne != 8 || nd != 8)
    {
        rt_check("castle", false, "%d eyes and %d doors", ne, nd);
        rt_done();
        return;
    }
    int delay = 4*turns_per_second;
    if (t == 0)
    {
        struct Dungeon *d = get_dungeon(p);
        rt_undead_doors(p, spire ? 54 : 63);
        if (!spire)
        {
            rt_spell_damage(rt_human(), 2, "keeper_magic");
            rt_spell_damage(PLAYER_GOOD, 1, "hero_magic");
            rt_spell_damage(p, 1, "undead_magic");
        }
        if (spire)
        {
            struct Thing *heart = get_player_soul_container(p);
            int pools = 0;
            for (int y=0; y<47; y++)
                for (int x=0; x<127; x++)
                {
                    MapSlabCoord sx,sy;
                    if (world_engine_slab(info.heart_x+x-heart_x,info.heart_y+y-heart_y,&sx,&sy) &&
                        bloody_pool_at(slab_subtile_center(sx),slab_subtile_center(sy))) pools++;
                }
            rt_check("sanctum",pools==106 && undead_heart_guarded(heart) && !apply_damage_to_thing(heart,100,PLAYER0),
                "Bloody Pool slabs %d Heart shield %d",pools,undead_heart_guarded(heart));
        }
        game.pay_day_progress[p] = game.conf.rules[p].gameplay.pay_day_gap;
        int red = 0, blue = 0, boss = 0, jobs = 0, near = 0, bad = 0, models = 0;
        int minred = 100, maxred = 0, minblue = 100, maxblue = 0;
        int training = 0, research = 0, barracks = 0, guarding = 0;
        for (ThingIndex i = get_list_for_thing_class(TCls_Creature)->index; i; i = thing_get(i)->next_of_class)
        {
            struct Thing *c = thing_get(i);
            if (c->owner != p) continue;
            struct CreatureControl *cc = creature_control_get_from_thing(c);
            cc->hunger_level = creature_stats_get_from_thing(c)->hunger_rate + 1;
            const int level = cc->exp_level + 1;
            uint16_t post = undead_post(c);
            if (c->model == get_id(creature_desc, "VAMPIRE_LORD"))
            {
                boss = level;
                continue;
            }
            if (!post) continue;
            int x = (post & 127), y = (post >> 7) & 127;
            if (spire ? (x >= 79 && x <= 125 && y >= 1 && y <= 26) : (x >= 27 && x <= 57 && y >= 23 && y <= 47))
            {
                blue++;
                minblue = min(minblue,level);
                maxblue = max(maxblue,level);
                if (c->model != get_id(creature_desc,"VAMPIRE") || level < 6 || level > 10 || (level & 1)) bad++;
            }
            else
            {
                red++;
                minred = min(minred,level);
                maxred = max(maxred,level);
                if (level < 3 || level > 5) bad++;
                const char *const name[] = {"GHOST","SKELETON","VAMPIRE","ZOMBIE"};
                for (int n=0;n<4;n++) if (c->model == get_id(creature_desc,name[n])) models |= 1<<n;
            }
            MapSlabCoord hx,hy;
            if (world_engine_slab(info.heart_x+x-heart_x,info.heart_y+y-heart_y,&hx,&hy) &&
                abs(subtile_slab(c->mappos.x.stl.num)-hx)<=6 && abs(subtile_slab(c->mappos.y.stl.num)-hy)<=6) near++;
            if (cc->work_room_id)
            {
                struct Room *work = room_get(cc->work_room_id);
                training += work->kind == RoK_TRAINING;
                research += work->kind == RoK_LIBRARY;
                barracks += work->kind == RoK_BARRACKS;
                guarding += work->kind == RoK_GUARDPOST;
                jobs++;
            }
        }
        rt_check("posts",red==105 && blue==34 && models==15,"red %d blue %d roster %d",red,blue,models);
        rt_check("grades",!bad && boss==7,"red %d-%d blue %d-%d Lord %d bad %d",minred,maxred,minblue,maxblue,boss,bad);
        rt_check("duty",near>=130 && jobs>=50 && research>0 && guarding>0 && training>0 && barracks>0,"near post %d working %d train %d research %d barracks %d guard %d",
            near,jobs,training,research,barracks,guarding);
        int traps[4]={0};
        uint32_t layout = 0;
        for (ThingIndex i = get_list_for_thing_class(TCls_Trap)->index; i; i = thing_get(i)->next_of_class)
        {
            struct Thing *tr = thing_get(i);
            if (tr->owner != p) continue;
            int type = tr->model==get_id(trap_desc,"LIGHTNING") ? 0 : tr->model==get_id(trap_desc,"POISON_GAS") ? 1 :
                tr->model==get_id(trap_desc,"WORD_OF_POWER") ? 2 : 3;
            traps[tr->trap.num_shots ? type : 3]++;
            int64_t wx, wy;
            world_slab_to_world(subtile_slab(tr->mappos.x.stl.num),subtile_slab(tr->mappos.y.stl.num),&wx,&wy);
            uint32_t cell = (uint32_t)((wy-info.heart_y+35)*85 + wx-info.heart_x+42);
            layout += (cell*cell+1u)*(type+1u);
        }
        rt_check("traps",traps[0]==23 && traps[1]==23 && traps[2]==23 && !traps[3],
            "lightning %d gas %d word %d wrong or empty %d layout %u",traps[0],traps[1],traps[2],traps[3],layout);
        /* Isolate the objective so the Knight does not fight its Vampire guard first. */
        struct Coord3d attack = v[6]->mappos;
        for (ThingIndex i=get_list_for_thing_class(TCls_Creature)->index; i>0;)
        {
            struct Thing *guard = thing_get(i);
            i=guard->next_of_class;
            if (guard->owner==p && abs(guard->mappos.x.stl.num-attack.x.stl.num)<20 &&
                abs(guard->mappos.y.stl.num-attack.y.stl.num)<20)
            {
                set_start_state(guard);
                move_thing_in_map(guard, &v[1]->mappos);
            }
        }
        attack.x.val += COORD_PER_STL;
        struct Thing *attacker = create_creature(&attack, get_id(creature_desc, "KNIGHT"), rt_human());
        rt_check("target",thing_exists(attacker) && undead_target(attacker)==v[6],
            "Knight near Eyestalk %d",v[6]->index);
        ward_view = v[8]->mappos;
        ward_view.x.val -= 3 * COORD_PER_STL;
        int lord = get_id(creature_desc, "VAMPIRE_LORD");
        rt_check("castle", world_display_colour(p)==7 && lord>0 && d->owned_creatures_of_model[lord]==1 &&
            !d->num_active_diggers, "owner %d lord %d owned %d diggers %d",p,lord,
            lord>0 ? d->owned_creatures_of_model[lord]:0,d->num_active_diggers);
        /* Compare each model with the castle roster independently of undead_room().
         * Optional creatures only count when their mod and room are present. */
        const int wisp = get_id(creature_desc, "WILL_O_WISP");
        const int shadow = get_id(creature_desc, "SHADOW");
        const int wight = get_id(creature_desc, "WIGHT");
        const TbBool have_wight = wight > 0 && get_room_slabs_count(p, RoK_WORKSHOP) > 0;
        const int roster_size = 4 + (wisp > 0) + (shadow > 0) + have_wight;
        int wanted = 0, unwanted = 0, missing = 0;
        for (int m = 1; m < game.conf.crtr_conf.model_count; ++m)
        {
            const TbBool expected = m == get_id(creature_desc, "GHOST") ||
                m == get_id(creature_desc, "SKELETON") || m == get_id(creature_desc, "ZOMBIE") ||
                m == get_id(creature_desc, "VAMPIRE") || m == wisp || m == shadow ||
                (m == wight && have_wight);
            const TbBool eligible = creature_will_generate_for_dungeon(d, m);
            if (expected && eligible) ++wanted;
            if (expected && !eligible) ++missing;
            if (!expected && eligible) ++unwanted;
        }
        rt_check("pool", wanted == roster_size && !missing && !unwanted,
            "eligible %d missing %d outside pool %d", wanted, missing, unwanted);
        int full = 0, total = 0;
        for (RoomIndex r=d->room_list_start[RoK_TREASURE]; r; r=room_get(r)->next_of_owner)
        {
            struct Room *room=room_get(r);
            total++;
            full += room->used_capacity && room->used_capacity==room->total_capacity;
        }
        rt_check("gold", full && full==total && d->total_money_owned==WORLD_GOLD_CAP,
            "full %d/%d gold %ld",full,total,(long)d->total_money_owned);
        int blocked=0;
        for (int i=8;i<16;i++) blocked += !apply_damage_to_thing(v[i],20,PLAYER0);
        rt_check("protected", blocked==8 && outer==4 && inner==4, "blocked %d",blocked);
        apply_damage_to_thing(v[0],10,PLAYER0);
        rt_check("hit",v[0]->health==190 && v[0]->anim_speed==256,"hp %d speed %d",v[0]->health,v[0]->anim_speed);
    }
    if (t == 20)
    {
        int guards = 0, hungry = 0, paid = 0;
        for (ThingIndex i = get_list_for_thing_class(TCls_Creature)->index; i; i = thing_get(i)->next_of_class)
        {
            struct Thing *c = thing_get(i);
            if (c->owner != p) continue;
            const struct CreatureControl *cc = creature_control_get_from_thing(c);
            guards++;
            if (cc->hunger_level || cc->hunger_amount) hungry++;
            if (cc->paydays_owed || calculate_correct_creature_pay(c)) paid++;
        }
        rt_check("needs",guards >= 140 && !hungry && !paid && !game.pay_day_progress[p],
            "guards %d hunger %d wages %d payday %ld", guards,hungry,paid,(long)game.pay_day_progress[p]);
    }
    if (t == 145)
    {
        ward_view = v[4]->mappos;
        ward_view.x.val -= 3 * COORD_PER_STL;
    }
    int user = builtin_server_owner_user();
    if (user >= 0)
    {
        struct UserState *u = get_user_state(user);
        reveal_map_rect(rt_human(),ward_view.x.stl.num-40,ward_view.x.stl.num+40,ward_view.y.stl.num-32,ward_view.y.stl.num+32);
        u->dungeon_camera.x = ward_view.x.val;
        u->dungeon_camera.y = ward_view.y.val;
        if (t == 0)
        {
            u->dungeon_camera.zoom[false] = 9700;
        }
    }
    if (t == turns_per_second + turns_per_second/2)
        rt_check("flinch", v[0]->anim_speed==256 && get_anim_id_("WARD_HIT")>0, "speed %d",v[0]->anim_speed);
    if (t == delay + 2*turns_per_second + turns_per_second/2)
        rt_check("dying", v[0]->anim_speed==384 && get_anim_id_("WARD_DYING")>0 && outer==4,
            "speed %d outer %d",v[0]->anim_speed,outer);
    if (t == delay)
    {
        rt_check("combat",v[6]->health<200,"HP after Knight attack %d",v[6]->health);
        rt_check("recovered",v[0]->anim_speed==128,"speed %d",v[0]->anim_speed);
        for (int i=0;i<3;i++) apply_damage_to_thing(v[i],200,PLAYER0);
    }
    if (t == 2*delay)
    {
        rt_check("four_required",outer==4 && inner==4 && v[0]->current_frame==7 && get_anim_id_("WARD_FALL")>0,
            "outer %d inner %d frame %d",outer,inner,v[0]->current_frame);
        apply_damage_to_thing(v[3],200,PLAYER0);
        int clear=0, protected=0;
        for (int i=8;i<12;++i)
        {
            clear+=!undead_sealed(v[i]) && v[i]->health>0;
            protected+=undead_sealed(v[i+4]);
        }
        rt_check("instant",clear==4 && protected==4 && !v[3]->health && v[3]->anim_speed==384,
            "on lethal hit %d doors unsealed, %d still protected",clear,protected);
    }
    if (t == 3*delay)
    {
        rt_check("outer",!outer && inner==4 && apply_damage_to_thing(v[8],1,PLAYER0)>0,
            "outer %d inner %d",outer,inner);
        for (int i=4;i<8;i++) apply_damage_to_thing(v[i],200,PLAYER0);
    }
    if (t >= 4*delay+30)
    {
        rt_check("inner",!outer && !inner && apply_damage_to_thing(v[12],1,PLAYER0)>0,
            "outer %d inner %d",outer,inner);
        rt_done();
    }
}

static void rt_stronghold_server(void)
{
    static int64_t x[2], y[2], gx[2], gy[2], ex[2], ey[2];
    static int n[2], tier[2], first, previous, reserves;
    static ThingIndex sentry;
    const GameTurn t=game.play_gameturn;
    const PlayerNumber h=rt_human();
    if (h<0 || t<50) return;
    if (t==50)
    {
        rt_give(h,"ORC",4,3);
        for (int f=0; f<2; f++)
        {
            TbBool ok=world_stronghold_test_target(f,8,8,&x[f],&y[f],&n[f],&gx[f],&gy[f],&ex[f],&ey[f],&tier[f]);
            rt_check(f?"fortress":"outpost",ok && n[f]>= (f?31:21) && world_gen_version()>=WG_STRONGHOLDS_VERSION,
                "family %d site (%ld,%ld) size %d tier %d", f,(long)x[f],(long)y[f],n[f],tier[f]);
        }
    }
    /* The chunk manager can freeze a courtyard between refreshes. Count
       both complete sites on each observation turn, including after reload. */
    const TbBool observe=t==100 || t==140 || t==440 || t==500 || t==540 || t==556 || t==580;
    if (t==96)
    {
        for (int f=0; f<2; ++f)
        {
            int cx=x[f]+n[f]/2, cy=y[f]+n[f]/2;
            world_load_chunks_round_world(cx,cy,1+n[f]/32);
            struct WorldExpedition *e=&game.world_expedition[h][0];
            *e=(struct WorldExpedition){.used=1,.from_x=cx,.from_y=cy,.to_x=cx,.to_y=cy,.start_turn=t,.walk_turns=10};
            world_expedition_turn();
            world_expedition_turn();
            memset(e,0,sizeof(*e));
            int marks=0;
            for (int i=0;i<WORLD_EXPEDITION_MARKS;++i)
            {
                const struct WorldExpeditionMark *m=&game.world_expedition_mark[h][i];
                marks+=m->used && abs(m->x-cx)<=n[f]/2 && abs(m->y-cy)<=n[f]/2;
            }
            rt_check(f?"fort_mark":"post_mark",marks==1,"site %d, %d marks after two scans",f,marks);
        }
    }
    if (t%16==2 || observe)
        for (int f=0; f<2; f++)
            if (n[f]) world_load_chunks_round_world(x[f]+n[f]/2,y[f]+n[f]/2,1+n[f]/32);
    if (!observe) return;
    int seen=0, power=0, doors=0, reports=0, patrols[2]={0};
    for (int f=0; f<2; f++)
    {
        MapSlabCoord sx,sy;
        if (world_engine_slab(ex[f],ey[f],&sx,&sy) &&
            thing_exists(get_door_for_position(slab_subtile_center(sx),slab_subtile_center(sy)))) doors++;
        char info[128];
        if (world_engine_slab(gx[f],gy[f],&sx,&sy) && world_stronghold_tooltip(sx,sy,info,sizeof(info))
            && strstr(info,f?"Fortress":"Outpost") && strstr(info,"in reserve")) reports++;
    }
    int waiting=0, duplicates=0;
    GameTurn bell=0;
    for (int i=0; i<game.sh_reports; ++i)
    {
        const struct ShIntel *v=&game.sh_intel[i];
        if (v->x==x[1]+n[1]/2 && v->y==y[1]+n[1]/2)
        {
            waiting=v->waiting;
            bell=v->bell_turn;
        }
    }
    uint64_t deployed[2]={0};
    const struct StructureList *list=get_list_for_thing_class(TCls_Creature);
    long guard=0;
    for (ThingIndex i=list->index; i && ++guard<=THINGS_COUNT;)
    {
        struct Thing *th=thing_get(i);
        if (thing_is_invalid(th)) break;
        i=th->next_of_class;
        if (th->owner!=PLAYER_GOOD) continue;
        int64_t wx,wy;
        world_slab_to_world(subtile_slab(th->mappos.x.stl.num),subtile_slab(th->mappos.y.stl.num),&wx,&wy);
        for (int f=0; f<2; f++)
            if (wx>=x[f] && wx<x[f]+n[f] && wy>=y[f] && wy<y[f]+n[f])
            {
                if (t==100)
                {
                    MapSlabCoord ax=subtile_slab(th->mappos.x.stl.num), ay=subtile_slab(th->mappos.y.stl.num);
                    reveal_map_area(h,slab_subtile(ax-1,0),slab_subtile(ax+1,2),slab_subtile(ay-1,0),slab_subtile(ay+1,2));
                }
                const int slot=creature_control_get_from_thing(th)->party.original_objective-SH_MARK;
                if (slot>=0 && slot<SH_SLOTS)
                {
                    const uint64_t bit=UINT64_C(1)<<slot;
                    if (deployed[f]&bit) duplicates++;
                    deployed[f]|=bit;
                }
                patrols[f]++;
                seen++;
                power+=creature_control_get_from_thing(th)->exp_level+1;
                sentry=th->index;
            }
    }
    if (t==100)
    {
        if (world_gen_version()>=WG_BLEND_VERSION)
        {
            /* Look outwards from each actual door. Count the claimed
               courtyard down its centre, then across its guard bays. */
            for (int f=0; f<2; ++f)
            {
                const int64_t ax=ex[f]-x[f]-n[f]/2, ay=ey[f]-y[f]-n[f]/2;
                const int dx=(ax>0)-(ax<0), dy=(ay>0)-(ay<0);
                int depth=0,width=0;
                for (int line=0; line<2; ++line)
                    for (int i=1; i<=10; ++i)
                    {
                        const int j=line ? 2 : i, k=line ? i : 0;
                        MapSlabCoord sx,sy;
                        if (!world_engine_slab(ex[f]+dx*j-dy*k,ey[f]+dy*j+dx*k,&sx,&sy)) break;
                        const struct SlabMap *slb=get_slabmap_block(sx,sy);
                        if (slb->kind!=SlbT_CLAIMED || slabmap_owner(slb)!=PLAYER_GOOD) break;
                        if (line) width++; else depth++;
                    }
                rt_check(f?"fort_yard":"post_yard",width>=2 && width<=3 && depth==width+1,
                    "guard bay width %d, depth with throat %d",width*2+1,depth);
            }
        }
        int temples=0, knights=0, suits=0, off_axis=0, seals=0;
        const long statue=get_id(object_desc,"STATUE4"), armour=get_id(object_desc,"STATUE3");
        for (int f=0; f<2; ++f)
            for (int j=0; j<n[f]; ++j)
                for (int k=0; k<n[f]; ++k)
                {
                    MapSlabCoord sx,sy;
                    if (!world_engine_slab(x[f]+k,y[f]+j,&sx,&sy)) continue;
                    const struct SlabMap *slb=get_slabmap_block(sx,sy);
                    if (slabmap_owner(slb)!=PLAYER_GOOD) continue;
                    if (slb->kind==SlbT_TEMPLE) temples++;
                    struct Thing *door=get_door_for_position(slab_subtile_center(sx),slab_subtile_center(sy));
                    if (thing_exists(door) && (door->flags & TAF_ShSealed))
                    {
                        ++seals;
                        off_axis+=j!=n[f]/2 && k!=n[f]/2;
                    }
                    if (slb->kind==SlbT_CLAIMED && thing_exists(get_object_at_subtile_of_model_and_owned_by(
                        slab_subtile_center(sx),slab_subtile_center(sy),f ? statue : armour,PLAYER_NEUTRAL)))
                    {
                        if (f) knights++;
                        else suits++;
                    }
                }
        if (world_gen_version()>=WG_BLEND_VERSION)
            rt_check("wards",seals==2 && (world_seed()!=7 || off_axis>0),
                "%d protected doors, %d away from both central axes",seals,off_axis);
        /* Seed 7 has a Fortress hall. Seed 11 has halls in both sites. */
        const uint64_t seed=world_seed();
        rt_check("halls",temples==0 && ((seed!=7 && seed!=11) || knights>=2) && (seed!=11 || suits>=2),
            "%d Temple slabs, %d knight statues, %d suits of armour",temples,knights,suits);
        rt_check("fog",reports==0,"%d sites reported before revealing the patrols",reports);
        rt_check("doors",doors==2,"%d hero entrance doors",doors);
        rt_check("patrols",patrols[0]>0 && patrols[1]>0,"outpost %d fortress %d",patrols[0],patrols[1]);
        first=power;
        rt_give(h,"DRAGON",8,15);
    }
    if (t==140)
    {
        rt_check("intel",reports==2,"%d sites reporting guards and reserves",reports);
        rt_check("no_jump",power==first,"before dawn %d -> %d",first,power);
    }
    if (t==440)
    {
        rt_check("growth",power>first,"after dawn %d -> %d",first,power);
        previous=seen;
        if (sentry) delete_thing_structure(thing_get(sentry),0);
    }
    if (t==500)
    {
        size_t len=world_outposts_save_size();
        uint8_t *buf=malloc(len), *check=malloc(len);
        TbBool ok=false;
        if (buf && check)
        {
            world_outposts_save(buf);
            ok=world_outposts_load(buf,len) && world_outposts_save_size()==len;
            if (ok) { world_outposts_save(check); ok=memcmp(buf,check,len)==0; }
        }
        free(buf); free(check);
        rt_check("saved",ok,"site records restored, %lu bytes",(unsigned long)len);
    }
    if (t==540)
    {
        rt_check("casualty",seen==previous-1,"before %d, now %d",previous,seen);
        previous=seen;
        MapSlabCoord sx,sy;
        if (world_engine_slab(gx[1],gy[1],&sx,&sy))
        {
            struct Coord3d pos;
            pos.x.val=subtile_coord_center(slab_subtile_center(sx));
            pos.y.val=subtile_coord_center(slab_subtile_center(sy));
            pos.z.val=0;
            create_creature(&pos,(ThingModel)get_id(creature_desc,"TROLL"),h);
        }
    }
    if (t==556)
    {
        rt_check("reserve",seen>previous && !duplicates,"breach %d -> %d, %d waiting",previous,seen,waiting);
        reserves=waiting;
        previous=seen;
    }
    if (t==580)
    {
        /* A runner can ring after the first portal responds. Only the
           remaining reserves can join, and each roster slot appears once. */
        const int called=bell>556 && bell<=t ? reserves-waiting : 0;
        rt_check("once",seen<=previous+called && !duplicates,
            "after breach %d -> %d, bell %ld, %d called, %d duplicate slots",previous,seen,(long)bell,called,duplicates);
        rt_done();
    }
}

static void rt_stronghold_client(void)
{
    if (game.play_gameturn < 110) return;
    /* The full map requests scouted pages beyond the current camera view.
       Ask through the same packet as the map key. Guards may have moved
       since the look at turn 100, so inspect the revealed ground itself. */
    static int peak, looked;
    if (game.sh_reports>peak) peak=game.sh_reports;
    if (!looked && game.sh_reports && get_local_packet()->action==PckA_None)
    {
        set_players_packet_action(get_my_player(),PckA_SaveViewType,PVT_MapScreen,0,0,0);
        looked=1;
    }
    for (int i=0; i<game.sh_reports && i<SH_INTEL; ++i)
    {
        const struct ShIntel *v=&game.sh_intel[i];
        for (int y=-v->half; y<=v->half; ++y)
            for (int x=-v->half; x<=v->half; ++x)
            {
                MapSlabCoord sx,sy;
                if (!world_engine_slab(v->x+x,v->y+y,&sx,&sy) ||
                    !subtile_revealed(slab_subtile_center(sx),slab_subtile_center(sy),my_player_number)) continue;
                char text[128];
                if (world_stronghold_tooltip(sx,sy,text,sizeof(text)))
                {
                    rt_check("scouting",strstr(text,"on duty")!=NULL,"%s",text);
                    rt_done();
                    return;
                }
            }
    }
    if (game.play_gameturn>900)
    {
        rt_check("scouting",false,"no scouted ground (%d reports at peak, map requested %d)",peak,looked);
        rt_done();
    }
}

/* Test the same approach to the altar during the last life and after it. */
static void rt_blood_target(struct Thing *heart, TbBool open)
{
    struct Coord3d pos = heart->mappos;
    pos.y.val += 2*COORD_PER_STL;
    pos.z.val = get_floor_height_at(&pos);
    struct Thing *c = create_creature(&pos,get_id(creature_desc,"KNIGHT"),PLAYER0);
    if (!thing_is_creature(c)) { rt_check("attacker",false,"no Knight"); return; }
    init_creature_level(c,4);
    set_start_state(c);
    TbBool seen = get_enemy_soul_container_creature_can_see(c) == heart;
    TbBool nearby = get_nearest_enemy_object_possible_to_attack_by(c) == heart;
    TbBool route = creature_can_get_to_dungeon_heart(c,heart->owner);
    TbBool attack = creature_look_for_enemy_heart_combat(c);
    struct CreatureControl *cc = creature_control_get_from_thing(c);
    if (open)
        rt_check("exposed",seen && nearby && route && attack && cc->combat.battle_enemy_idx == heart->index,
            "seen %d nearby %d route %d attack %d",seen,nearby,route,attack);
    else
    {
        TbBool melee = set_creature_object_combat(c,heart);
        TbBool snipe = set_creature_object_snipe(c,heart);
        rt_check("ignored",!seen && !nearby && !route && !attack && !melee && !snipe &&
            !(cc->combat_flags & CmbtF_ObjctFight),
            "seen %d nearby %d route %d attack %d melee %d snipe %d",seen,nearby,route,attack,melee,snipe);
    }
    kill_creature(c,INVALID_THING,-1,CrDed_NoEffects|CrDed_NoUnconscious);
}

/* Test the real map and creature updates. Use unowned probes so neither the
 * garrison's roster nor the player's bonuses affect the measured deltas. */
static void rt_blood_server(void)
{
    static const char *const kind[] = {"VAMPIRE","VAMPIRE_LORD","KNIGHT","SKELETON","ZOMBIE","GHOST","TROLL"};
    static const int slab[][2] = {{39,49},{37,49},{35,49},{46,49},{48,49},{50,49},{42,2}};
    static ThingIndex probe[7], lord, last;
    static HitPoints hp[7];
    const long t = game.play_gameturn;
    if (t < 60 || t > 190) return;
    PlayerNumber p;
    struct WorldKeeperInfo info;
    for (p = 0; p < PLAYERS_COUNT; p++)
        if (undead_keeper(p) && world_keeper_of_player(p,&info) && info.set_up) break;
    if (p >= PLAYERS_COUNT)
    {
        rt_check("terrain",false,"castle unavailable");
        rt_done();
        return;
    }
    struct Thing *heart = get_player_soul_container(p);
    if (t == 60)
    {
        int pools=0, outside=0, bad=0;
        for (int y=0; y<85; y++)
            for (int x=0; x<85; x++)
            {
                MapSlabCoord sx,sy;
                if (!world_engine_slab(info.heart_x+x-42,info.heart_y+y-35,&sx,&sy)) continue;
                const struct SlabMap *s = get_slabmap_block(sx,sy);
                TbBool inside = x>=25 && x<=59 && y>=20 && y<=59;
                TbBool blood = bloody_pool_at(slab_subtile_center(sx),slab_subtile_center(sy));
                if (blood) pools++;
                if (inside && s->kind == SlbT_LAVA) bad++;
                if (s->kind == SlbT_WATER && inside != blood) bad++;
                if (!inside && s->kind == SlbT_WATER) outside++;
            }
        rt_check("terrain",pools==232 && !bad && outside>=1037,"pools %d outside %d wrong %d",pools,outside,bad);
        for (int i=0;i<7;i++)
        {
            MapSlabCoord x,y;
            if (!world_engine_slab(info.heart_x+slab[i][0]-42,info.heart_y+slab[i][1]-35,&x,&y))
            { rt_done(); return; }
            struct Coord3d pos = {0};
            pos.x.val = subtile_coord_center(slab_subtile_center(x));
            pos.y.val = subtile_coord_center(slab_subtile_center(y));
            pos.z.val = get_floor_height_at(&pos);
            struct Thing *c = create_creature(&pos,get_id(creature_desc,kind[i]),game.neutral_player_num);
            if (!thing_exists(c)) { rt_done(); return; }
            init_creature_level(c,4);
            struct CreatureControl *cc = creature_control_get_from_thing(c);
            cc->stopped_for_hand_turns = 175;
            c->health = cc->max_health - (i<2 ? 150 : 0);
            probe[i]=c->index;
            hp[i]=c->health;
        }
        if (!netstate_dedicated())
            world_user_view_to(thing_get(probe[0])->mappos.x.val,thing_get(probe[0])->mappos.y.val);
        rt_check("shield",undead_heart_guarded(heart) && !apply_damage_to_thing(heart,100,PLAYER0),
            "Heart %d z %d size %d",heart->index,heart->mappos.z.val,heart->sprite_size);
    }
    /* A neutral can be recruited while standing here. Keep each probe on
     * its test slab after the ownership change clears its previous orders. */
    if (t>=60 && t<=165)
    {
        for (int n=0;n<7;n++)
        {
            struct Thing *c=thing_get(probe[n]);
            if (!thing_is_creature(c)) { rt_done(); return; }
            creature_control_get_from_thing(c)->stopped_for_hand_turns = 150;
        }
    }
    if (t==60)
    {
        struct Thing *v=thing_get(probe[0]);
        struct Coord3d over=v->mappos;
        struct Coord3d moat=thing_get(probe[6])->mappos;
        move_thing_in_map(v,&moat);
        SpellKind fly=get_spell_kind_from_instance(CrInst_FLY);
        apply_spell_effect_to_thing(v,fly,4,v->owner);
        rt_check("fly",creature_under_spell_effect(v,CSAfF_Flying) && creature_instance_is_available(v,CrInst_FLY),
            "Fly on ordinary water, spell %d",fly);
        over.z.val+=NORMAL_FLYING_ALTITUDE;
        move_thing_in_map(v,&over);
    }
    if (t==65)
    {
        struct Thing *v=thing_get(probe[0]);
        SpellKind fly=get_spell_kind_from_instance(CrInst_FLY);
        apply_spell_effect_to_thing(v,fly,4,v->owner);
        struct Thing *knight=thing_get(probe[2]);
        apply_spell_effect_to_thing(knight,fly,4,knight->owner);
        rt_check("grounded",!creature_instance_is_available(v,CrInst_FLY) && !creature_instance_has_reset(v,CrInst_FLY)
            && !creature_under_spell_effect(v,CSAfF_Flying) && !(v->movement_flags & TMvF_Flying) &&
            get_spell_slot(v,fly)<0 && creature_under_spell_effect(knight,CSAfF_Flying),
            "Vampire flying %d slot %ld Knight flying %d",!!(v->movement_flags & TMvF_Flying),
            get_spell_slot(v,fly),creature_under_spell_effect(knight,CSAfF_Flying));
        terminate_thing_spell_effect(knight,fly);
    }
    if (t==75 || t==85 || t==125 || t==165)
    {
        int bad=0;
        for (int i=0;i<7;i++)
        {
            struct Thing *c=thing_get(probe[i]);
            int n = (t-60+20)/40;
            int diff = i<2 ? min(n*100,150) : i==2 ? -100*n : 0;
            int streak = (c->flags & TAF_BloodyHeal) != 0;
            if (!thing_exists(c) || c->health-hp[i]!=diff || streak != (i<2 && (n==1 || n==2)))
            {
                bad++;
                SYNCLOG("Pool probe %s delta %ld expected %d streak %d water %d",kind[i],
                    (long)(c->health-hp[i]),diff,streak,!!(c->movement_flags & TMvF_IsOnWater));
            }
        }
        rt_check(t==75?"interval":t==85?"first":t==125?"cap":"full",!bad,"wrong deltas or effects %d",bad);
        if (t==85)
        {
            struct Thing *vl=thing_get(probe[1]);
            rt_check("invulnerable",!apply_damage_to_thing(vl,450,PLAYER0) && vl->health==hp[1]+100,
                "Lord HP %ld",(long)vl->health);
        }
    }
    if (t==87)
    {
        struct Thing *v = thing_get(probe[0]);
        struct Thing *s = create_effect_element(&v->mappos,TngEffElm_Splash,p);
        if (thing_exists(s))
            SYNCLOG("Bloody pool spray: %d",!!(s->flags & TAF_BloodySplash));
        create_effect(&v->mappos,TngEff_Drip1,p);
    }
    if (t==130 && !netstate_dedicated()) world_user_view_to(heart->mappos.x.val,heart->mappos.y.val);
    if (t==153 && !netstate_dedicated())
    {
        struct UserState *u=get_user_state(get_my_user());
        if (!user_state_invalid(u))
        {
            u->dungeon_camera.yaw[0]=(u->dungeon_camera.yaw[0]+256)&2047;
            world_user_view_to(heart->mappos.x.val,heart->mappos.y.val);
        }
    }
    if (t==166)
    {
        struct Thing *vl=thing_get(probe[1]);
        struct Coord3d bank = heart->mappos;
        bank.y.val += 2*COORD_PER_STL;
        bank.z.val = get_thing_height_at(vl,&bank);
        move_thing_in_map(vl,&bank);
        rt_check("bank",apply_damage_to_thing(vl,200,PLAYER0)>0,"on land %ld HP",(long)vl->health);
        struct Thing *v=thing_get(probe[0]);
        move_thing_in_map(v,&bank);
        apply_spell_effect_to_thing(v,get_spell_kind_from_instance(CrInst_FLY),4,v->owner);
        rt_check("fly_again",creature_instance_is_available(v,CrInst_FLY) && creature_under_spell_effect(v,CSAfF_Flying),
            "Vampire can fly on land");
        /* Neutral probes may have joined the nearest keeper by now. */
        for (int n=0;n<7;n++)
            if (thing_is_creature(thing_get(probe[n])))
                kill_creature(thing_get(probe[n]),INVALID_THING,-1,CrDed_NoEffects|CrDed_NoUnconscious);
        for (ThingIndex i=get_list_for_thing_class(TCls_Creature)->index;i;)
        {
            struct Thing *c=thing_get(i);
            i=c->next_of_class;
            if (!undead_castle_vampire(c)) continue;
            if (c->model==get_id(creature_desc,"VAMPIRE_LORD")) lord=c->index;
            else if (!last) last=c->index;
            else kill_creature(c,INVALID_THING,-1,CrDed_NoEffects|CrDed_NoUnconscious);
        }
        if (!lord || !last) { rt_done(); return; }
        struct Thing *c = thing_get(lord);
        set_creature_level(c,2);
        kill_creature(c,INVALID_THING,-1,CrDed_NoUnconscious);
    }
    if (t==170)
    {
        struct Thing *c=thing_get(lord);
        rt_check("rebirth",thing_is_creature(c) && creature_control_get_from_thing(c)->exp_level==1 &&
            undead_heart_guarded(heart) && !apply_damage_to_thing(heart,50,PLAYER0),"Lord slot %d",lord);
        if (thing_is_creature(c)) kill_creature(c,INVALID_THING,-1,CrDed_NoEffects|CrDed_NoUnconscious);
    }
    if (t==174)
    {
        struct Thing *c=thing_get(last);
        set_creature_level(c,2);
        kill_creature(c,INVALID_THING,-1,CrDed_NoUnconscious);
    }
    if (t==178)
    {
        struct Thing *c=thing_get(last);
        rt_blood_target(heart,false);
        rt_check("last",thing_is_creature(c) && creature_control_get_from_thing(c)->exp_level==1 &&
            undead_heart_guarded(heart) && !apply_damage_to_thing(heart,50,PLAYER0),"Vampire slot %d",last);
        if (thing_is_creature(c)) kill_creature(c,INVALID_THING,-1,CrDed_NoUnconscious);
    }
    if (t==184)
    {
        rt_blood_target(heart,true);
        rt_check("breach",!undead_heart_guarded(heart) && apply_damage_to_thing(heart,50,PLAYER0)>0,
            "Heart shield %d, Vampires %d Lord %d castle loaded %d",undead_heart_guarded(heart),
            get_dungeon(p)->owned_creatures_of_model[get_id(creature_desc,"VAMPIRE")],
            get_dungeon(p)->owned_creatures_of_model[get_id(creature_desc,"VAMPIRE_LORD")],
            world_castle_loaded(info.index));
        rt_done();
    }
}

/* Let the totem finish its normal growth animation at each level. */
static void rt_lairsize_server(void)
{
    static ThingIndex orc;
    static int size_at_ten;
    const GameTurn t = game.play_gameturn;
    if (t == 100) {
        const PlayerNumber h = rt_human();
        if (h < 0) { rt_check("ready", false, "no keeper"); rt_done(); return; }
        struct Room *room = rt_room_beside_heart(h, "LAIR", 1);
        struct Thing *c = rt_make_one(h, "ORC", 9, 1, 0);
        if (room_is_invalid(room) || !thing_exists(c)) {
            rt_check("ready", false, "missing Lair or Orc");
            rt_done();
            return;
        }
        struct Coord3d pos = c->mappos;
        pos.x.val = subtile_coord_center(room->central_stl_x);
        pos.y.val = subtile_coord_center(room->central_stl_y);
        pos.z.val = get_floor_height_at(&pos);
        const TbBool placed = creature_place_lair_totem(c, room, &pos);
        rt_check("ready", placed, "placed Orc lair %d", (int)placed);
        if (!placed) { rt_done(); return; }
        orc = c->index;
    }
    if (t != 140 && t != 180 && t != 220 && t != 260) return;
    struct Thing *c = thing_get(orc);
    if (!thing_is_creature(c)) { rt_check("owner", false, "lost Orc"); rt_done(); return; }
    const struct CreatureControl *cc = creature_control_get_from_thing(c);
    struct Thing *bed = thing_get(cc->lairtng_idx);
    if (!thing_exists(bed) || bed->lair.belongs_to != orc) {
        rt_check("bed", false, "lost lair");
        rt_done();
        return;
    }
    const int size = bed->sprite_size;
    const int level = cc->exp_level + 1;
    if (t == 140) {
        size_at_ten = game.conf.crtr_conf.sprite_size + game.conf.crtr_conf.sprite_size * 9
            * game.conf.crtr_conf.exp.size_increase_on_exp / 100;
        rt_check("growing", level == 9 && size < size_at_ten, "level %d size %d", level, size);
        set_creature_level(c, 9);
    } else if (t == 180) {
        rt_check("ten", level == 10 && size == size_at_ten, "level %d size %d", level, size);
        set_creature_level(c, 10);
    } else if (t == 220) {
        rt_check("eleven", level == 11 && size == size_at_ten, "level %d size %d expected %d", level, size, size_at_ten);
        set_creature_level(c, 99);
        /* Reproduce an oversized totem restored from an older save. */
        bed->lair.cssize = bed->lair.spr_size = size_at_ten + 128;
    } else {
        rt_check("restored", level == 100 && size == size_at_ten && bed->lair.spr_size == size_at_ten,
            "level %d size %d expected %d", level, size, size_at_ten);
        rt_done();
    }
}

#include "world_biome_rules.inc"
#include "world_vault_rules.inc"
#include "world_assist_rules.inc"

/* Exercise the actual objects, choice handler and the two upgrade windows. */
static int rt_draw_book(PlayerNumber p, int sx, int sy, int circle, struct AssistBook *offers)
{
    world_progress_drop_books(sx, sy, circle, 0, 1);
    struct Thing *book = rt_assist_book(sx, sy);
    if (!thing_exists(book) || book->custom_box.box_circle != circle)
        return -1;
    activate_dungeon_special(book, get_player(p));
    return world_assist_offers(p, offers);
}

static void rt_book_room(PlayerNumber p, int x, int y, RoomKind kind, int side)
{
    for (int i = 0; i < side; i++)
        for (int j = 0; j < side; j++)
        {
            rt_slab(p, x + i, y + j, SlbT_CLAIMED);
            place_room(p, kind, slab_subtile_center(x + i), slab_subtile_center(y + j));
        }
}

/* Give the human two Portals before the first meeting. After two days asleep
 * an ordinary keeper still needs to take the second Portal to recruit past ten. */
static void rt_keepercap_server(void)
{
    static PlayerNumber enemy = -1;
    const GameTurn t = game.play_gameturn;
    const PlayerNumber h = rt_human();
    MapSlabCoord x, y;
    if (h < 0 || !rt_heart_slab(h, &x, &y))
        return;
    if (t == 60)
    {
        rt_book_room(h, x + 5, y + 5, RoK_ENTRANCE, 1);
        rt_book_room(h, x - 5, y - 5, RoK_ENTRANCE, 1);
    }
    if (t == 101 || t == 220)
    {
        /* Seed 92's fourth dungeon rolls eleven fighters. Check before and after wake-up. */
        int seen = 0, largest = 0, wrong = 0, highest = 0;
        for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
        {
            struct WorldKeeperInfo info;
            if (!world_keeper_of_player(p, &info) || !info.set_up || (t == 220 && !info.active) ||
                undead_keeper(p) || world_keeper_rival(p, NULL))
                continue;
            if (t == 220 && enemy < 0)
                enemy = p;
            seen++;
            const int army = rt_fighters(p, NULL);
            const int cap = rt_cap(p);
            largest = max(largest, army);
            highest = max(highest, cap);
            if (cap != 10 || army > cap)
                wrong++;
        }
        rt_check(t == 101 ? "start" : "wake", seen > 0 && !wrong && largest == 10 && rt_cap(h) == 12,
            "%d ordinary keepers, largest army %d, highest limit %d, human limit %d", seen, largest, highest, rt_cap(h));
        if (t == 101)
            return;
        if (enemy < 0) { rt_done(); return; }
        struct Room *portal = subtile_room_get(slab_subtile_center(x + 5), slab_subtile_center(y + 5));
        if (room_exists(portal))
            take_over_room(portal, enemy);
    }
    if (t == 252 && enemy >= 0)
    {
        struct Dungeon *d = get_players_num_dungeon(enemy);
        rt_give(enemy, "ORC", 11 - (int)d->num_active_creatrs, 1);
        rt_check("capture", rt_cap(enemy) == 12 && rt_cap(h) == 10 && d->num_active_creatrs == 11 &&
            generation_available_to_dungeon(d), "keeper %d has %d/%d, human limit %d", (int)enemy,
            (int)d->num_active_creatrs, rt_cap(enemy), rt_cap(h));
        struct Room *portal = subtile_room_get(slab_subtile_center(x + 5), slab_subtile_center(y + 5));
        if (room_exists(portal))
            take_over_room(portal, h);
    }
    if (t == 284 && enemy >= 0)
    {
        const struct Dungeon *d = get_players_num_dungeon(enemy);
        rt_check("loss", rt_cap(enemy) == 10 && rt_cap(h) == 12 && d->num_active_creatrs == 11 &&
            !generation_available_to_dungeon(d), "keeper %d has %d/%d, human limit %d", (int)enemy,
            (int)d->num_active_creatrs, rt_cap(enemy), rt_cap(h));
        rt_done();
    }
}

/* Claiming a room gives the player its slabs, never its construction or research rights. */
static void rt_claimrooms_server(void)
{
    const PlayerNumber p = rt_human();
    MapSlabCoord x, y;
    if (p < 0 || game.play_gameturn < 220 || !rt_heart_slab(p, &x, &y))
        return;
    struct Dungeon *d = get_players_num_dungeon(p);
    struct Thing *imp = rt_make_one(p, "IMP", 1, 2, 3);
    const ThingModel hound = get_id(creature_desc, "HELL_HOUND");
    const int sx = slab_subtile_center(x), sy = slab_subtile_center(y - 5);
    rt_book_room(p, x + 4, y + 3, RoK_LAIR, 3); /* the Hell Hound also needs nine Lair slabs */
    rt_book_room(PLAYER_GOOD, x, y - 5, RoK_GUARDPOST, 1);
    struct Room *post = subtile_room_get(sx, sy);
    const TbBool locked = !is_room_obtainable(p, RoK_GUARDPOST) && !creature_will_generate_for_dungeon(d, hound);
    const TbBool taken = !thing_is_invalid(imp) && room_exists(post) && post->owner == PLAYER_GOOD && claim_enemy_room(post, imp);
    rt_check("usable", locked && taken && get_room_slabs_count(p, RoK_GUARDPOST) == 1 &&
        creature_will_generate_for_dungeon(d, hound), "locked %d taken %d Hell Hound %d", locked, taken,
        creature_will_generate_for_dungeon(d, hound));
    rt_slab(p, x + 1, y - 5, SlbT_CLAIMED);
    struct Room *extra = player_build_room_at(slab_subtile_center(x + 1), sy, p, RoK_GUARDPOST, 1);
    rt_check("no_expansion", taken && room_is_invalid(extra) && !is_room_available(p, RoK_GUARDPOST) &&
        get_room_slabs_count(p, RoK_GUARDPOST) == 1, "buildable %d slabs %ld", is_room_available(p, RoK_GUARDPOST),
        get_room_slabs_count(p, RoK_GUARDPOST));
    rt_check("no_discovery", taken && !is_room_obtainable(p, RoK_GUARDPOST), "Guard Post flags %d research %d",
        d->room_buildable[RoK_GUARDPOST], d->room_resrchable[RoK_GUARDPOST]);

    /* Stock discovery modes can grant construction immediately (3) or open research (4). */
    set_room_available(p, RoK_PRISON, 3, 0);
    rt_book_room(PLAYER_GOOD, x + 5, y, RoK_PRISON, 1);
    struct Room *prison = subtile_room_get(slab_subtile_center(x + 5), slab_subtile_center(y));
    const TbBool claimed = !thing_is_invalid(imp) && room_exists(prison) && claim_enemy_room(prison, imp);
    rt_check("no_unlock", claimed && get_room_slabs_count(p, RoK_PRISON) == 1 && !is_room_available(p, RoK_PRISON) &&
        d->room_resrchable[RoK_PRISON] == 3, "Prison flags %d research %d", d->room_buildable[RoK_PRISON], d->room_resrchable[RoK_PRISON]);

    set_room_available(p, RoK_WORKSHOP, 4, 0);
    struct Room *shop = place_room(game.neutral_player_num, RoK_WORKSHOP, slab_subtile_center(x - 5), slab_subtile_center(y));
    const TbBool found = !thing_is_invalid(imp) && room_exists(shop) && claim_room(shop, imp);
    rt_check("no_research", found && get_room_slabs_count(p, RoK_WORKSHOP) == 1 && !d->room_buildable[RoK_WORKSHOP] &&
        d->room_resrchable[RoK_WORKSHOP] == 4, "Workshop flags %d research %d",
        d->room_buildable[RoK_WORKSHOP], d->room_resrchable[RoK_WORKSHOP]);

    rt_book_room(PLAYER_GOOD, x, y + 5, RoK_BARRACKS, 1);
    struct Room *barracks = subtile_room_get(sx, slab_subtile_center(y + 5));
    const TbBool transferred = room_exists(barracks) && take_over_room(barracks, p);
    rt_check("transfer", transferred && get_room_slabs_count(p, RoK_BARRACKS) == 1 && !is_room_obtainable(p, RoK_BARRACKS),
        "Barracks flags %d research %d", d->room_buildable[RoK_BARRACKS], d->room_resrchable[RoK_BARRACKS]);
    rt_done();
}

static void rt_book_circle(PlayerNumber p, int circle)
{
    uint8_t state[1 + PLAYERS_MAX];
    world_circles_save(state);
    state[1 + p] = (uint8_t)circle;
    world_circles_load(state, sizeof(state));
}

/* Two eligible rewards per colour. The other pending, finished and
 * non-upgradeable items must stay out of both slots. */
static void rt_book_colours(PlayerNumber p, int sx, int sy)
{
    static const char *const powers[] = {"POWER_SPEED", "POWER_HEAL_CREATURE", "POWER_PROTECT", "POWER_LIGHTNING",
        "POWER_REBOUND", "POWER_TUNNELLER", "POWER_FREEZE", "POWER_FLIGHT"};
    static const char *const labels[] = {"Workshop", "Wooden Door", "Speed Monster", "Heal", "Protect Monster",
        "Lightning Strike", "Rebound", "Create Tunneller", "Freeze", "Flight"};
    const int masks[] = {7, 15, 15, 15, 15, 14, 30, 28, 28};
    struct Dungeon *d = get_players_num_dungeon(p);
    int ids[8], wrong = 0, mixed = 0, seen = 0;
    for (int j = 0; j < 8; j++)
    {
        ids[j] = get_id(power_desc, powers[j]);
        if (ids[j] <= 0)
        {
            rt_check("colours", false, "missing %s", powers[j]);
            return;
        }
    }
    for (int circle = 1; circle <= 9; circle++)
    {
        for (int trial = 0; trial < 20; trial++)
        {
            struct AssistBook offers[3];
            memset(game.world_room_xp[p], 0, sizeof(game.world_room_xp[p]));
            memset(game.world_room_allowed[p], 0, sizeof(game.world_room_allowed[p]));
            for (int j = 0; j < 8; j++)
                d->magic_resrchable[ids[j]] = 0;
            const int n = rt_draw_book(p, sx, sy, circle, offers);
            if (n != 2 || !strcmp(offers[0].label, offers[1].label))
            {
                rt_check("colours", false, "Circle %d, %d choices", circle, n);
                return;
            }
            int mask = 0;
            for (int k = 0; k < 2; k++)
            {
                int j = 0;
                while (j < 10 && strcmp(offers[k].label, labels[j]))
                    j++;
                mask |= 1 << (j / 2);
                wrong += (j >= 10 || offers[k].upgrade != (j < 2));
            }
            seen |= mask;
            wrong += (mask & ~masks[circle - 1]) != 0;
            mixed += (mask & (mask - 1)) != 0;
            activate_dungeon_special(offers[0].thing, get_player(p));
        }
    }
    rt_check("colours", !wrong && mixed > 0 && seen == 31, "180 pairs, %d mixed, %d errors, colours %d", mixed, wrong, seen);
}

static void rt_book_upgrades(PlayerNumber p, int sx, int sy)
{
    struct Dungeon *d = get_players_num_dungeon(p);
    struct AssistBook offers[3];
    struct WorldLevelEntry entries[16];
    /* Leave the Workshop and Wooden Door as the only unfinished items. */
    memset(d->room_resrchable, 1, sizeof(d->room_resrchable));
    memset(d->magic_resrchable, 1, sizeof(d->magic_resrchable));
    d->room_buildable[RoK_WORKSHOP] = 1;
    for (int k = 1; k < TRAPDOOR_TYPES_MAX; k++)
    {
        d->mnfct_info.trap_build_flags[k] |= MnfBldF_Manufacturable;
        d->mnfct_info.door_build_flags[k] |= MnfBldF_Manufacturable;
    }
    int room = -1, door = -1;
    for (int page = 0; page < 4; page++)
    {
        const int n = world_level_entries(p, page, entries, 16);
        for (int k = 0; k < n; k++)
        {
            const struct WorldLevelEntry *e = &entries[k];
            if (page == 0 && e->kind == RoK_WORKSHOP)
                room = e->entry;
            else if (page == 3 && !strcmp(e->label, "Wooden Door"))
                door = e->entry;
            else
                game.world_room_level[p][e->entry] = e->top;
        }
    }
    int n = rt_draw_book(p, sx, sy, 9, offers);
    rt_check("cutoff", n == 0 && !thing_exists(rt_assist_book(sx, sy)), "Circle 9 when only White remains: %d choices", n);
    n = rt_draw_book(p, sx, sy, 1, offers);
    const size_t len = world_progress_save_size();
    uint8_t *buf = malloc(len);
    TbBool restored = false;
    if (buf && len && n == 2)
    {
        world_progress_save(buf);
        restored = world_progress_load(buf, len) && world_assist_offers(p, offers) == 2;
    }
    free(buf);
    rt_check("saved", restored, "two choices after loading progression %d", restored);
    for (int page = 0; page <= 3; page += 3)
    {
        if (page)
            n = rt_draw_book(p, sx, sy, 1, offers);
        int k = 0;
        while (k < n && strcmp(offers[k].label, page ? "Wooden Door" : "Workshop"))
            k++;
        const TbBool found = k < n && offers[k].upgrade;
        if (found)
            activate_dungeon_special(offers[k].thing, get_player(p));
        int total = world_level_entries(p, page, entries, 16);
        int progress = 0;
        for (k = 0; k < total; k++)
            if (entries[k].entry == (page ? door : room))
                progress = entries[k].bar > 0 && entries[k].bar == (entries[k].need + 19) / 20;
        rt_check(page ? "door" : "workshop", found && progress, "upgrade present %d, correct progress %d", found, progress);
    }
    rt_book_colours(p, sx, sy);
}

/* Start from the actual Create World draft. Check recruitment before the
 * player claims any Portal, and then through a real delivery and spawn. */
/* Same worker level, owner, terrain and modifiers at home and beyond the
 * first two boundaries. Drive the real DIG stroke and read the instance time. */
static void rt_digpace(void)
{
    PlayerNumber p=rt_human();
    MapSlabCoord hx,hy;
    if (p<0 || game.play_gameturn!=160 || !rt_heart_slab(p,&hx,&hy)) return;
    int64_t wx,wy;
    world_slab_to_world(hx,hy,&wx,&wy);
    const int distances[]={8,320,820};
    int base=0;
    for (int k=0;k<3;k++)
    {
        int64_t dx=wx+distances[k];
        MapSlabCoord x,y;
        world_load_chunks_round_world(dx,wy,1);
        if (!world_engine_slab(dx,wy,&x,&y)) {rt_check("loaded",false,"distance %d",distances[k]);break;}
        for (int i=0;i<2;i++)
        {
            int row=y+2*i;
            rt_ir_slab(p,p,x,row,SlbT_CLAIMED);
            rt_ir_slab(game.neutral_player_num,p,x+1,row,SlbT_EARTH);
            struct Thing *t=rt_make_one(p,i ? "CRAWLING_HAND" : "IMP",7,0,0);
            if (!thing_exists(t)) {rt_check("worker",false,"worker %d",i);rt_done();return;}
            struct Coord3d pos;
            set_coords_to_slab_center(&pos,x,row);
            pos.z.val=get_floor_height_at(&pos);
            move_thing_in_map(t,&pos);
            int32_t duration,action;
            get_creature_instance_times(t,CrInst_DIG,&duration,&action);
            int sx=slab_subtile_center(x+1),sy=slab_subtile_center(row);
            tag_blocks_for_digging_in_area(sx,sy,p);
            struct CreatureControl *cc=creature_control_get_from_thing(t);
            cc->digger_task_stl=get_subtile_number(sx,sy);
            struct InstanceInfo *dig=creature_instance_info_get(CrInst_DIG);
            int hits=0;
            while (get_slabmap_block(x+1,row)->kind==SlbT_EARTH && hits<64)
            {
                creature_instances_func_list[dig->func_idx](t,dig->func_params);
                hits++;
            }
            int ticks=(hits-1)*duration+action;
            apply_spell_effect_to_thing(t,get_spell_kind_from_instance(CrInst_SPEED),6,p);
            int32_t fast,early;
            get_creature_instance_times(t,CrInst_DIG,&fast,&early);
            if (!base) base=ticks;
            char key[32];
            snprintf(key,sizeof(key),"%s%d",i?"hand":"imp",k+1);
            rt_check(key,hits>0 && hits<64 && base==ticks && fast*2==duration && early*2==action,
                "distance %d level %d hits %d period %d turns %d with Speed %d",
                distances[k],cc->exp_level+1,hits,(int)duration,ticks,(int)((hits-1)*fast+early));
            delete_thing_structure(t,false);
        }
    }
    rt_done();
}

/* Local presentation only. Meet both sides of a battlefield first, then fill one palette cycle. */
static void rt_keepercolours(void)
{
    if (game.play_gameturn < 100) return;
    const PlayerNumber seats[] = {6, 7, 1, 2, 3, 8};
    unsigned char expected[] = {1, 2, 3, 8, 6, 1};
    world_colours_reset();
    for (size_t i = 0; i < sizeof(seats) / sizeof(seats[0]); i++)
    {
        world_colours_test_meet(seats[i]);
        if (undead_keeper(seats[i]))
            expected[i] = 7; /* Loaded worlds may already have a Black Undead castle. */
    }
    unsigned char shown[6];
    for (size_t i = 0; i < sizeof(shown); i++)
        shown[i] = world_display_colour(seats[i]);
    rt_check("cycle", memcmp(shown, expected, sizeof(shown)) == 0,
        "keeper colours %d %d %d %d %d %d", shown[0], shown[1], shown[2], shown[3], shown[4], shown[5]);
    uint8_t r, g, b;
    rt_check("rivals", world_display_colour_rgb(6, &r, &g, &b) && b > r && b > g &&
        world_display_colour_rgb(7, &r, &g, &b) && g > r && g > b &&
        world_display_palette_colour(6) != world_display_palette_colour(7),
        "first enemy blue, second green, different minimap colours");
    TbBool match = world_display_colour(my_player_number) == 0 &&
        world_display_colour(PLAYER_GOOD) == 4 && world_display_colour(PLAYER_NEUTRAL) == 5;
    for (int i = 0; i < 5; ++i)
        match = match && world_display_palette_colour(seats[i]) == player_room_colours[expected[i]];
    rt_check("map_codes", panel_test_owner_codes(), "room and path codes preserve all seats and computer identities");
    rt_check("families", match, "map swatches match artwork for every family and self stays red");
    uint8_t r2,g2,b2;
    rt_check("shade", world_display_colour_rgb(6,&r,&g,&b) &&
        world_display_colour_rgb(8,&r2,&g2,&b2) && b2 > r2 && b2 > g2 &&
        (r != r2 || g != g2 || b != b2), "second blue has a separate shade");
    /* A thin client may be sent a green flash for its own (locally red) creature. */
    struct Thing sample = {0};
    sample.class_id = TCls_Creature;
    sample.owner = my_player_number;
    sample.rendering_flags = TRF_Tint_1;
    sample.tint_colour = possession_hit_colours[2];
    rt_check("local_flash", creature_display_tint(&sample) == possession_hit_colours[0] &&
        sample.tint_colour == possession_hit_colours[2], "local red, replicated green unchanged");
    sample.owner = seats[0];
    rt_check("enemy_flash", creature_display_tint(&sample) == player_flash_colours[shown[0]],
        "enemy flash follows viewer colour %d", shown[0]);
    sample.class_id = TCls_EffectElem;
    rt_check("effect_tint", creature_display_tint(&sample) == sample.tint_colour, "unrelated tints unchanged");
    sample.model = room_effect_elements[0];
    sample.anim_sprite = get_td_animation_sprite(get_effect_element_model_stats(sample.model)->sprite_idx);
    TbBool flames = true;
    for (int i = 0; i < 5; ++i)
    {
        sample.owner = seats[i];
        const int model = room_effect_elements[expected[i]];
        flames = flames && world_team_effect(&sample) && world_display_thing_sprite(&sample) ==
            get_td_animation_sprite(get_effect_element_model_stats(model)->sprite_idx) &&
            world_display_path_colour(sample.owner) == player_path_colours[expected[i]];
    }
    rt_check("flames",flames,"same source flame follows each owner and its claimed ground");
    sample.class_id = TCls_Object;
    sample.owner = seats[0];
    sample.model = ObjMdl_HeartFlameRed;
    sample.anim_sprite = get_td_animation_sprite(get_object_model_stats(sample.model)->sprite_anim_idx);
    const TbBool heart = world_display_thing_sprite(&sample) ==
        get_td_animation_sprite(get_object_model_stats(ObjMdl_HeartFlameBlue)->sprite_anim_idx);
    sample.model = ObjMdl_GuardFlagRed;
    sample.anim_sprite = get_td_animation_sprite(get_object_model_stats(sample.model)->sprite_anim_idx);
    rt_check("objects",heart && world_display_thing_sprite(&sample) ==
        get_td_animation_sprite(get_object_model_stats(ObjMdl_GuardFlagBlue)->sprite_anim_idx),
        "Heart flame and Guard Post both render blue");
    sample.model = ObjMdl_CTAEnsign;
    const struct CallToArmsGraphics *from = &call_to_arms_graphics[get_player_color_idx(sample.owner)];
    const struct CallToArmsGraphics *to = &call_to_arms_graphics[1];
    sample.anim_sprite = get_td_animation_sprite(from->birth_anim_idx);
    const TbBool birth = world_display_thing_sprite(&sample) == get_td_animation_sprite(to->birth_anim_idx);
    sample.anim_sprite = get_td_animation_sprite(from->alive_anim_idx);
    const TbBool alive = world_display_thing_sprite(&sample) == get_td_animation_sprite(to->alive_anim_idx);
    sample.anim_sprite = get_td_animation_sprite(from->leave_anim_idx);
    rt_check("banner",birth && alive && world_display_thing_sprite(&sample) == get_td_animation_sprite(to->leave_anim_idx),
        "Call to Arms stays blue while entering, waving and leaving");
    rt_done();
}

static void rt_allyscale(void)
{
    if (game.play_gameturn < 100) return;
    rt_check("initial",global_hand_scale == 1.75f && ally_hand_scale == 0.5f,
        "separate sizes loaded from configuration");
    config_keeperfx_apply("ALLY_HAND_SIZE","25");
    rt_check("minimum",ally_hand_scale == 0.25f && global_hand_scale == 1.75f,
        "shrinking allied Hands leaves the local Hand alone");
    config_keeperfx_apply("ALLY_HAND_SIZE","300");
    config_keeperfx_apply("HAND_SIZE","100");
    rt_check("maximum",ally_hand_scale == 3.0f && global_hand_scale == 1.0f,
        "resizing the local Hand leaves allied Hands alone");
    rt_done();
}

static void rt_idlewrap(void)
{
    if (game.play_gameturn<100) return;
    struct Thing *t = rt_make_one(rt_human(),"SKELETON",1,2,0);
    const GameTurn saved = game.play_gameturn;
    const GameTurn turns[] = {32768,50845,65537};
    int pass = 0;
    if (thing_exists(t)) {
        struct CreatureControl *cc = creature_control_get_from_thing(t);
        for (int i=0; i<3; ++i) {
            game.play_gameturn = turns[i];
            cc->countdown = (short)(turns[i]-1);
            const int wander = creature_cannot_find_anything_to_do(t);
            cc->countdown = (short)(turns[i]-128);
            if (wander==1 && creature_cannot_find_anything_to_do(t)==0) ++pass;
        }
        game.play_gameturn = saved;
    }
    rt_check("wander",pass==3,"%d/3 late turns allow wandering then expire at 128 turns",pass);
    rt_done();
}

/* A distant friend has coordinates in the social list but no local Thing. */
static void rt_hudheart_server(void)
{
    const PlayerNumber p=rt_human(), other=PLAYERS_COUNT-1;
    if (p<0 || p==other) return;
    const struct Thing *heart=get_player_soul_container(p);
    if (!thing_exists(heart)) return;
    pmask_add(&game.world_social.seats[p].friends,other);
    game.world_social.heart_x[other]=heart->mappos.x.val+32*COORD_PER_SLB;
    game.world_social.heart_y[other]=heart->mappos.y.val+16*COORD_PER_SLB;
}

static void rt_hudheart_client(void)
{
    static GameTurn start;
    if (get_local_view_type()!=PVT_DungeonTop || !thing_exists(get_player_soul_container(my_player_number))) return;
    if (!start) start=game.play_gameturn;
    const GameTurn t=game.play_gameturn-start;
    static struct TbPoint none;
    static MapCoord x,y;
    if (t==110 || t==145) {
        const MenuNumber menu=menu_id_to_number(GMnu_FRIEND_HEARTS_BAR);
        const struct GuiMenu *bar=menu>=0 ? get_active_menu(menu) : NULL;
        rt_check(t==110 ? "icon":"drawer",bar && menu_is_shown(bar) &&
            (t==110 || bar->width>bar->height*2),"HUD bar width %ld",(long)(bar ? bar->width : 0));
        if (!bar) {rt_done(); return;}
        const int sx=bar->pos_x+bar->width/2, sy=bar->pos_y+bar->height/2;
        LbMouseSetPositionInitial(sx/max(1,pixel_size),sy/max(1,pixel_size));
        mouseControl(MActn_LBUTTONDOWN,&none);
        x=game.world_social.heart_x[PLAYERS_COUNT-1];
        y=game.world_social.heart_y[PLAYERS_COUNT-1];
    }
    if (t==111 || t==146) mouseControl(MActn_LBUTTONUP,&none);
    if (t==147 || t==170) {
        const struct Camera *cam=get_local_active_camera();
        rt_check(t==147 ? "jump":"settled",cam && x && y && cam->mappos.x.val==x && cam->mappos.y.val==y &&
            !local_state.camera.move_cam,"view %d,%d expected %d,%d",cam ? cam->mappos.x.val:0,cam ? cam->mappos.y.val:0,x,y);
        if (t==170) rt_done();
    }
}

static void rt_editboxes(void)
{
    if (game.play_gameturn<100 || get_local_view_type()!=PVT_DungeonTop) return;
    const ThingIndex first=get_list_for_thing_class(TCls_Creature)->index;
    const ThingIndex next=first ? thing_get(first)->next_of_class : 0;
    if (!next && game.play_gameturn<400) return; /* initial snapshot still arriving */
    rt_check("possession",input_test_possession_target(first,next),"press %d release over %d",first,next);
    rt_check("chat",ui_chat_edit_test(),"active chat clipboard, undo, right-click, M and focus release");
    rt_check("edit",ui_edit_test(),"dummy clipboard, keyboard, context selection and numeric filtering");
    rt_done();
}

static void rt_gatehunt(void)
{
    static ThingIndex gate,hand;
    static int nearest;
    const GameTurn turn=game.play_gameturn;
    PlayerNumber p=rt_human();
    MapSlabCoord x,y;
    if (p<0 || turn<90 || !rt_heart_slab(p,&x,&y)) return;
    if (turn==90)
    {
        for (int i=2;i<=21;i++) rt_ir_slab(game.neutral_player_num,p,x+i,y,SlbT_PATH);
        for (int i=2;i<=8;i++) rt_ir_slab(p,p,x-i,y,SlbT_CLAIMED);
        rt_ir_slab(PLAYER_GOOD,p,x-9,y,SlbT_CLAIMED);
        game.map_changed_for_navigation=1;
    }
    if (turn==100)
    {
        struct Thing *worker=rt_make_one(p,"CRAWLING_HAND",7,-21,0);
        if (!thing_exists(worker)) {rt_check("claim",false,"worker missing");rt_done();return;}
        hand=worker->index;
    }
    if (turn>=100 && turn<108 && (turn+hand)%8==0)
    {
        struct Thing *worker=thing_get(hand);
        if (!thing_exists(worker)) {rt_check("claim",false,"worker lost");rt_done();return;}
        set_start_state(worker);
        struct Dungeon *d=get_dungeon(p);
        struct CreatureControl *wc=creature_control_get_from_thing(worker);
        d->digger_stack_length=0;
        d->digger_stack_update_turn=turn;
        check_out_available_imp_tasks(worker);
        rt_check("claim",worker->continue_state==CrSt_ImpArrivesAtConvertDungeon,
            "empty stack, worker %d next state %d job %d",worker->index,worker->continue_state,wc->digger.last_did_job);
        struct Thing *hero=rt_make_one(p,"BARBARIAN",2,60,0);
        struct Thing *ally=rt_make_one(p,"ORC",2,57,0);
        if (!thing_exists(hero) || !thing_exists(ally)) {rt_check("march",false,"missing actors");rt_done();return;}
        change_creature_owner(hero,PLAYER_GOOD);
        change_creature_owner(ally,game.neutral_player_num);
        set_start_state(hero);
        set_start_state(ally);
        struct CreatureControl *cc=creature_control_get_from_thing(hero);
        cc->party.original_objective=CHeroTsk_AttackDnHeart;
        creature_control_get_from_thing(ally)->party.original_objective=SH_FREED;
        rt_check("hostility",creature_will_attack_creature(hero,ally) && creature_will_attack_creature(ally,hero) &&
            !creature_will_attack_creature(ally,worker),"heroes and freed prisoners only");
        TbBool fought=world_sh_engage(ally,hero);
        rt_check("combat",fought && cc->combat_flags && creature_control_get_from_thing(ally)->combat_flags,
            "hero %d prisoner %d",cc->combat_flags,creature_control_get_from_thing(ally)->combat_flags);
        set_start_state(ally);
        set_start_state(hero);
        delete_thing_structure(ally,false);
        gate=hero->index;
        nearest=60;
        TbBool moving=world_stronghold_hero_wanders(hero);
        rt_check("march",moving && cc->party.target_plyr_idx==p && cc->party.objective==CHeroTsk_AttackDnHeart,
            "keeper %d next state %d",cc->party.target_plyr_idx,hero->continue_state);
    }
    if (turn>100 && gate)
    {
        const struct Thing *hero=thing_get(gate);
        if (thing_exists(hero) && hero->owner==PLAYER_GOOD)
            nearest=min(nearest,get_chessboard_distance(&hero->mappos,&find_players_dungeon_heart(p)->mappos)/COORD_PER_STL);
        if (nearest<=5 || turn>=580)
        {
            rt_check("reach",nearest<=5,"closest to Heart %d subtiles",nearest);
            rt_done();
        }
    }
}

static void rt_creature_icons(void)
{
    const PlayerNumber p=rt_human();
    const GameTurn t=game.play_gameturn;
    if (t<80 || p<0 || netstate_dedicated()) return;
    const struct Thing *heart=find_players_dungeon_heart(p);
    if (!thing_exists(heart)) return;
    static ThingIndex markers[4];
    if (t==80) {
        const char *const kinds[]={"WIGHT","SORCEROR","CRAWLING_HAND","TROLL"};
        for (int i=0; i<4; i++) {
            struct Thing *c=rt_make_one(p,kinds[i],1,(i%2)*3-2,(i/2)*3-2);
            if (!thing_is_creature(c)) {rt_check("spawn",false,"missing %s",kinds[i]);rt_done();return;}
            markers[i]=c->index;
            const int icon=get_creature_model_graphics(c->model,CGI_HandSymbol);
            const struct TbSprite *spr=get_panel_sprite(icon);
            rt_check(kinds[i],spr && spr->SWidth && (i || (spr->SWidth < spr->SHeight && spr->SHeight <= 20)),
                "icon %d size %d x %d",icon,spr ? spr->SWidth : 0,spr ? spr->SHeight : 0);
        }
    }
    for (int i=0; i<4; i++) {
        struct Thing *c=thing_get(markers[i]);
        if (!thing_is_creature(c)) continue;
        struct Coord3d at=heart->mappos;
        at.x.val+=((i%2)*4-2)*COORD_PER_STL;
        at.y.val+=((i/2)*4-3)*COORD_PER_STL;
        at.z.val=get_thing_height_at(c,&at);
        move_thing_in_map(c,&at);
    }
    if (t==86) set_menu_mode(GMnu_CREATURE);
    if (t==120) set_players_packet_action(get_my_player(),PckA_SaveViewType,PVT_MapScreen,0,0,0);
    if (t>=182 && t<191) parchment_zoom(1,MyScreenWidth/2,MyScreenHeight/2);
    if (t==226) rt_done();
}

/* A local visual fixture. Keep the same eye while replacing the opening
 * with a solid wall, so a projected overlay cannot pass for a world object. */
static void rt_pool_view(void)
{
    const PlayerNumber p = rt_human();
    MapSlabCoord x,y;
    const GameTurn t = game.play_gameturn;
    static ThingIndex eye;
    if (p < 0 || t < 80 || netstate_dedicated() || !rt_heart_slab(p,&x,&y)) return;
    if (t == 80) {
        for (int j=-5;j<=3;j++)
            for (int i=j < -1 ? 0 : 2;i<=10;i++) rt_slab(p,x+i,y+j,SlbT_CLAIMED);
        rt_book_room(p,x+5,y-2,RoK_BLOODY_POOL,5);
        struct Room *r = slab_room_get(x+7,y);
        rt_check("basin", room_exists(r) && bloody_fountain_fits(r,x+7,y), "complete pool");
    }
    if (t == 93 || t == 158 || t == 190) {
        const SoundSmplTblID loop = sound_manager_get_id("BLOODY_FOUNTAIN");
        if (t == 93) rt_check("sample",loop>0,"fountain sound ID %d",loop);
        if (!SoundDisabled) {
            int playing = 0;
            TbBool centred = false;
            for (int i=1; i<SOUND_EMITTERS_MAX; i++) {
                if (!S3DEmitterIsAllocated(i) || !S3DEmitterIsPlayingSample(i,loop)) continue;
                const struct SoundEmitter *em = S3DGetSoundEmitter(i);
                playing++;
                centred = em->pos.val_x == (unsigned long)subtile_coord_center(slab_subtile_center(x+7)) &&
                          em->pos.val_y == (unsigned long)subtile_coord_center(slab_subtile_center(y));
            }
            rt_check(t==93 ? "overhead_sound" : t==158 ? "possessed_sound" : "distant_sound",
                t==190 ? playing==0 : playing==1 && centred, "emitters %d centred %d",playing,centred);
        }
    }
    if (t==81 || t==89) set_user_dungeon_view(get_my_user(),t==81,false);
    if (t>=81 && t<95)
        world_user_view_to(subtile_coord_center(slab_subtile_center(x+7)),subtile_coord_center(slab_subtile_center(y)));
    if (t == 95) {
        struct Thing *c = rt_make_one(p,"WILL_O_WISP",1,10,0);
        const TbBool ok = thing_is_creature(c) && control_creature_as_controller(get_player_primary_user(get_player(p)),c);
        rt_check("eye",ok,"possessing Wisp");
        if (!ok) {rt_done(); return;}
        eye = c->index;
    }
    if (t >= 95 && thing_is_creature(thing_get(eye))) {
        local_state.camera.third_person_chosen = true;
        local_state.camera.third_person = PossV_FirstPerson;
        struct Thing *c=thing_get(eye);
        c->move_angle_xy = (t>=150 && t<170) ? ANGLE_NORTH : ANGLE_EAST;
        if (t>=140 && t<150) c->move_angle_xy = ANGLE_NORTHEAST;
        c->move_angle_z = (t>=150 && t<170) ? (t<160 ? 45 : 160) : 0;
        if (t>=140 && t<150) c->move_angle_z=110;
        local_state.camera.first_person_look_pending = true;
        local_state.camera.first_person_look_yaw = c->move_angle_xy;
        local_state.camera.first_person_look_pitch = c->move_angle_z;
        local_state.camera.first_person_look_roll = 0;
    }
    if (t>=140 && t<170 && thing_is_creature(thing_get(eye))) {
        struct Thing *c=thing_get(eye);
        if (t==140 || t==150 || t==160) {
            struct Coord3d at=find_players_dungeon_heart(p)->mappos;
            at.x.val+=(t==140 ? 18 : 21)*COORD_PER_STL;
            at.y.val+=(t==150 ? 4 : 3)*COORD_PER_STL;
            at.z.val=c->mappos.z.val;
            move_thing_in_map(c,&at);
        }
        if (t==168) {
            const int rim=subtile_coord_center(slab_subtile_center(y))+
                BLOODY_FOUNTAIN_RADIUS+thing_nav_sizexy(c)/2;
            struct Coord3d at=c->mappos;
            at.y.val=rim+20;
            move_thing_in_map(c,&at);
            c->velocity.y.val=-128;
            struct Coord3d next=at;
            const TbBool moves=get_creature_move_position(c,&next,true);
            c->velocity.y.val=0;
            rt_check("rim",!moves || next.y.val>=rim,"possessed Wisp, clearance %d",next.y.val-rim);
        }
    }
    if (t==170 || t==210) {
        struct Thing *c=thing_get(eye);
        if (!thing_is_creature(c)) return;
        struct Coord3d at=find_players_dungeon_heart(p)->mappos;
        at.x.val+=(t==170 ? 2 : 6)*COORD_PER_STL;
        at.y.val-=(t==170 ? 13 : 0)*COORD_PER_STL;
        at.z.val=c->mappos.z.val;
        move_thing_in_map(c,&at);
    }

    if (t == 215) {
        for (int j=-3;j<=3;j++) rt_slab(p,x+4,y+j,SlbT_ROCK);
    }
    if (t == 245) {
        rt_check("intact",bloody_fountain_fits(slab_room_get(x+7,y),x+7,y),"pool behind wall");
        rt_done();
    }
}

/* A dry peninsula splits a lava pool. The only way round is north, then east.
 * A stationary keeper Troll on dry land cannot supply its own ammunition. */
static void rt_fire_troll(void)
{
    static ThingIndex wild, dry, captive, quiet;
    static GameTurn rise, grab, ready, thrown, lost;
    static int early, crossed, detour, dry_rock, dunk, lowered;
    const GameTurn t = get_gameturn();
    const PlayerNumber p = rt_human();
    MapSlabCoord x, y;
    if (p < 0 || t < 90 || !rt_heart_slab(p, &x, &y)) return;
    const CrInstance rock = get_id(instance_desc, "FIRE_TROLL_ROCK_THROW");
    x += 9;
    if (t == 90) {
        for (int i = -1; i <= 7; ++i)
            for (int j = -2; j <= 1; ++j)
                rt_slab(p, x+i, y+j, (j == 0 && i >= 0 && i <= 6 && i != 2) ?
                    (i == 0 ? SlbT_LAVA : SlbT_PATH) : SlbT_ROCK);
        struct Thing *a = world_wild_test_member("FIRE_TROLL", x, y, NULL);
        struct Thing *b = rt_make_one(p, "FIRE_TROLL", 1, 15*STL_PER_SLB, 0);
        if (!thing_exists(a) || !thing_exists(b) || rock <= 0) {
            rt_check("spawn", false, "missing Troll or rock"); rt_done(); return;
        }
        const uint32_t pack = creature_control_get_from_thing(a)->party.wild_pack;
        wild = a->index;
        dry = b->index;
        rise = grab = ready = thrown = lost = 0;
        early = crossed = detour = dry_rock = dunk = lowered = 0;
        /* A separate Troll walks onto quiet lava with no one in sight. */
        for (int i = -1; i <= 1; ++i)
            for (int j = -1; j <= 1; ++j)
                rt_slab(p, x+i, y+6+j, i || j ? SlbT_ROCK : SlbT_PATH);
        struct Thing *idle = world_wild_test_member("FIRE_TROLL", x, y+6, NULL);
        if (!thing_exists(idle)) { rt_check("quiet", false, "missing idle Troll"); rt_done(); return; }
        quiet = idle->index;
        rt_slab(p, x, y+6, SlbT_LAVA);
        rt_check("spawn", pack && world_wild_creature(a) && fire_troll_is_hidden(a), "pack %u", (unsigned)pack);
    }
    if (t <= 330) {
        struct Thing *a = thing_get(wild), *b = thing_get(dry);
        if (!thing_is_creature(a) || !thing_is_creature(b)) {
            rt_check("alive", false, "lost a Troll"); rt_done(); return;
        }
        struct CreatureControl *ac = creature_control_get_from_thing(a);
        struct CreatureControl *bc = creature_control_get_from_thing(b);
        bc->stopped_for_hand_turns = 2;
        dry_rock |= creature_instance_is_available(b, rock) || bc->instance_id == rock;
        if (t == 120) {
            rt_check("wall", fire_troll_is_hidden(a), "waited behind solid rock");
            bc->spell_flags |= CSAfF_Invisibility;
            rt_slab(p, x+2, y, SlbT_PATH);
        }
        if (t == 135) {
            rt_check("invisible", creature_is_invisible(b) && fire_troll_is_hidden(a), "unseen on open ground");
            bc->spell_flags &= ~CSAfF_Invisibility;
            for (int i = 0; i <= 3; ++i) rt_slab(p, x+i, y-1, SlbT_LAVA);
            rt_slab(p, x+3, y, SlbT_LAVA);
            /* Keep the shore in view along the entire detour. */
            for (int i = 4; i <= 6; ++i) rt_slab(p, x+i, y-1, SlbT_PATH);
        }
        if (fire_troll_is_hidden(a)) {
            crossed |= get_slabmap_thing_is_on(a)->kind != SlbT_LAVA;
            detour |= subtile_slab(a->mappos.y.stl.num) == y-1;
        } else if (!rise) rise = t;
        if (!grab && a->anim_sprite == get_td_animation_sprite(get_anim_id_("FIRE_TROLL_LAVAGRAB"))) grab = t;
        if (!ready && creature_instance_is_available(a, rock)) ready = t;
        if (!ready && (ac->instance_id || ac->combat_flags)) early++;
        /* Disappear during the wind-up. Only the next, valid shot can spend the load. */
        if (!lost && ac->instance_id == rock) {
            lost = t;
            bc->spell_flags |= CSAfF_Invisibility;
        }
        if (lost && t == lost+15) {
            rt_check("lost", !ac->instance_use_turn[rock] && creature_instance_is_available(a, rock),
                "target vanished at %u, rock retained", (unsigned)lost);
            bc->spell_flags &= ~CSAfF_Invisibility;
        }
        if (!thrown && ac->instance_use_turn[rock]) thrown = t;
        if (t != 330) return;
        if (!lost) rt_check("lost", false, "no wind-up");
        rt_check("route", detour && !crossed && rise > 120, "detour %d dry %d rise %u", detour, crossed, (unsigned)rise);
        rt_check("sequence", rise && grab == rise+50 && ready == grab+20 && !early,
            "rise %u grab %u ready %u early %d", (unsigned)rise, (unsigned)grab, (unsigned)ready, early);
        rt_check("throw", ready && thrown > ready && !creature_instance_is_available(a, rock),
            "released %u, single load spent", (unsigned)thrown);
        rt_check("dry", !dry_rock, "dry throw available %d", dry_rock);
        struct Room *r = rt_room_beside_heart(p, "TORTURE", -1);
        struct Thing *c = rt_make_hero(p, "FIRE_TROLL", 1);
        if (!room_exists(r) || !thing_is_creature(c)) {
            rt_check("device", false, "missing room or captive"); rt_done(); return;
        }
        struct Coord3d pos = c->mappos;
        pos.x.val = subtile_coord_center(r->central_stl_x);
        pos.y.val = subtile_coord_center(r->central_stl_y);
        pos.z.val = get_thing_height_at(c, &pos);
        move_thing_in_map(c, &pos);
        initialise_thing_state(c, CrSt_AtTortureRoom);
        captive = c->index;
        return;
    }
    struct Thing *c = thing_get(captive);
    if (thing_is_creature(c) && creature_is_being_tortured(c)) {
        const struct CreatureControl *cc = creature_control_get_from_thing(c);
        struct Thing *device = thing_get(cc->tortured.assigned_torturer);
        if (thing_exists(device) && device->model == ObjMdl_Torturer && device->torturer.belongs_to == captive) {
            if (!(device->rendering_flags & TRF_Invisible) && device->sprite_size < device->torturer.cssize) lowered++;
            if ((device->rendering_flags & TRF_Invisible) && c->anim_sprite == get_creature_anim(c, CGI_Torture)) dunk++;
            if (t >= 465) {
                const int original = device->torturer.cssize;
                set_start_state(c);
                rt_check("restore", device->sprite_size == original && !device->torturer.belongs_to &&
                    !(device->rendering_flags & TRF_Invisible), "table released at size %d", device->sprite_size);
            }
        }
    }
    if (t >= 465) {
        struct Thing *idle = thing_get(quiet);
        rt_check("quiet", thing_is_creature(idle) && fire_troll_is_hidden(idle), "returned to lava after idle time");
        rt_check("device", lowered && dunk, "lowered for %d turns, dunked for %d", lowered, dunk);
        rt_done();
    }
}

/* A disconnected floor has no path to home, but local squares are usable. */
static void rt_stranded(void)
{
    static ThingIndex ids[4];
    static struct Coord3d prev[4];
    static long travel[4];
    static int home, escaped;
    static int walk, frames, last;
    const PlayerNumber p = rt_human();
    if (p<0) return;
    const char *const names[] = {"WIGHT","ZOMBIE","TROLL",world_undead_player(p) ? "CRAWLING_HAND" : "IMP"};
    const GameTurn t = game.play_gameturn;
    MapSlabCoord x,y;
    if (t < 90 || !rt_heart_slab(p,&x,&y)) return;
    if (t == 90) {
        for (int dx=-3;dx<=3;dx++)
            for (int dy=4;dy<=8;dy++)
                rt_slab(p,x+dx,y+dy,(abs(dx)==3 || dy==4 || dy==8) ? SlbT_ROCK : SlbT_PATH);
        for (int i=0;i<4;i++) {
            struct Thing *c=rt_make_one(p,names[i],1,(i-1)*3,18);
            if (!thing_is_creature(c)) {rt_check("spawn",false,"missing %s",names[i]);rt_done();return;}
            ids[i]=c->index;
            if (i<3) c->health=max(1,c->health/3);
            prev[i]=c->mappos;
            travel[i]=0;
        }
        struct Thing *w=thing_get(ids[0]);
        const int head=get_creature_model_graphics(w->model,CGI_HandSymbol);
        const int warlock=get_creature_model_graphics(get_id(creature_desc,"SORCEROR"),CGI_HandSymbol);
        rt_check("head",head>0 && head!=warlock && head==get_icon_id("WIGHT_ICON"),
            "Wight head %d vs Warlock %d",head,warlock);
        rt_check("sealed",!creature_can_navigate_to(w,&find_players_dungeon_heart(p)->mappos,NavRtF_Default),"no path to heart");
        walk=frames=last=home=escaped=0;
    }
    for (int i=0;i<4;i++) {
        struct Thing *c=thing_get(ids[i]);
        if (!thing_is_creature(c)) continue;
        const long distance=get_2d_distance(&prev[i],&c->mappos);
        prev[i]=c->mappos;
        if (t<105) continue;
        travel[i]+=distance;
        if (t<=320 && subtile_slab(c->mappos.y.stl.num) < y+5)
            escaped |= 1<<i;
        if (t>320 && subtile_slab(c->mappos.y.stl.num) <= y+2)
            home |= 1<<i;
        if (!i && distance>0 && c->anim_sprite==get_creature_anim(c,CGI_Ambulate)) {
            walk++;
            if (last!=c->current_frame) frames++;
            last=c->current_frame;
        }
        // Reclaiming the opened passage is useful work and takes priority
        // over returning to the Heart. Require an actual claim action.
        if (i==3 && t>320 && c->active_state==CrSt_ImpImprovesDungeon)
            home |= 1<<i;
    }
    if (t==320) {
        for (int i=0;i<4;i++) rt_check(names[i],travel[i]>COORD_PER_STL*2,"travel %ld",travel[i]);
        rt_check("blocked",!escaped,"crossed solid wall mask %d",escaped);
        rt_check("gait",walk>10 && frames*3>=walk,"walking %d frames advanced %d",walk,frames);
        for (int dy=2;dy<=4;dy++) rt_slab(p,x,y+dy,SlbT_PATH);
    }
    if (t==720) {
        rt_check("return",home==15,"returned or resumed work mask %d of 15",home);
        rt_done();
    }
}

/* Test movement and navigation separately. A creature must go around the
 * bowl without being stranded at the lip when its direct path is blocked. */
static void rt_pool_obstacle(void)
{
    const PlayerNumber p=rt_human();
    MapSlabCoord x,y;
    const GameTurn t=game.play_gameturn;
    static ThingIndex walker;
    static int closest, furthest;
    if (p<0 || t<90 || !rt_heart_slab(p,&x,&y)) return;
    const int cx=slab_subtile_center(x+5), cy=slab_subtile_center(y);
    const int pool_x=subtile_coord_center(cx), pool_y=subtile_coord_center(cy);
    if (t==90) {
        rt_book_room(p,x+3,y-2,RoK_BLOODY_POOL,5);
        walker=0;
        closest=10*COORD_PER_STL;
        furthest=0;
    }
    if (t==100) {
        struct Thing *c=rt_make_one(p,"WIGHT",1,10,0);
        if (!thing_is_creature(c)) {rt_check("route",false,"no Wight");rt_done();return;}
        walker=c->index;
        struct Coord3d goal=c->mappos;
        goal.x.val=pool_x+5*COORD_PER_STL;
        goal.y.val=pool_y;
        const TbBool route=setup_person_move_to_coord(c,&goal,NavRtF_Default);
        c->continue_state=CrSt_CreatureDoingNothing;
        rt_check("route",route,"route across pool, start %d,%d",c->mappos.x.val-pool_x,c->mappos.y.val-pool_y);
        rt_check("drop",!can_drop_thing_here_as(cx,cy,p,0,true) && can_drop_thing_here_as(cx-5,cy,p,0,true),
            "centre blocked, water open");
    }
    struct Thing *c=thing_get(walker);
    if (t>=100 && t<=240 && thing_is_creature(c)) {
        int dx=c->mappos.x.val-pool_x, dy=c->mappos.y.val-pool_y;
        closest=min(closest,LbSqrL(dx*dx+dy*dy));
        furthest=max(furthest,dx);
    }
    if (t==240) {
        rt_check("detour",closest>=BLOODY_FOUNTAIN_RADIUS && furthest>=4*COORD_PER_STL,
            "nearest %d, east %d",closest,furthest);
        // Leave the Wight where the new centre will be when the pool grows.
        if (thing_is_creature(c)) {
            struct Coord3d at=c->mappos;
            at.x.val=pool_x+3*COORD_PER_STL;
            at.y.val=pool_y;
            move_thing_in_map(c,&at);
        }
        for (int i=8;i<=9;i++)
            for (int j=-2;j<=2;j++) rt_book_room(p,x+i,y+j,RoK_BLOODY_POOL,1);
    }
    if (t==250) {
        const int old=navmap_colour_at(cx,cy), now=navmap_colour_at(cx+3,cy);
        rt_check("clear",thing_is_creature(c) && !thing_in_wall_at(c,&c->mappos),
            "creature outside relocated fountain");
        rt_check("shift",old!=NAVMAP_FLOORHEIGHT_MAX && now==NAVMAP_FLOORHEIGHT_MAX,
            "old %d new %d",old,now);
        delete_room_slab(x+6,y,0);
    }
    if (t==260) {
        rt_check("remove",navmap_colour_at(cx+4,cy)!=NAVMAP_FLOORHEIGHT_MAX &&
            can_drop_thing_here_as(cx+4,cy,p,0,true),"former basin accessible");
        rt_done();
    }
}

/* A Keeper-default server with an Undead seat, like a multiplayer faction pick. */
static void rt_mixedbooks(void)
{
    PlayerNumber p = rt_human();
    MapSlabCoord x, y;
    if (game.play_gameturn != 100 || p < 0 || !rt_heart_slab(p, &x, &y)) return;
    struct Dungeon *d = get_dungeon(p);
    world_set_player_faction(p, WgrF_Undead);
    world_progress_reapply_kit(p);
    world_progress_new_player(p);
    rt_book_room(p, x-4, y-1, RoK_GRAVEYARD, 3);
    const struct GraveStatus w = grave_status(d, Ur_Wisp), l = grave_status(d, Ur_Lich);
    rt_check("roster", game.world_game_rules.faction == WgrF_Keeper &&
        w.model == get_id(creature_desc, "WILL_O_WISP") && l.model == get_id(creature_desc, "LICH") &&
        creature_will_generate_for_dungeon(d, w.model), "Wisp %d Lich %d", w.model, l.model);
    rt_check("start", (d->room_buildable[RoK_GRAVEYARD]&1) && !(d->room_buildable[RoK_LAIR]&1),
        "Graveyard %d Lair %d", d->room_buildable[RoK_GRAVEYARD], d->room_buildable[RoK_LAIR]);
    const int sx = slab_subtile_center(x+2), sy = slab_subtile_center(y);
    rt_slab(p, x+2, y, SlbT_CLAIMED);
    rt_book_circle(p, 6);
    TbBool found = false;
    for (int trial = 0; trial < 120 && !found; ++trial)
    {
        struct AssistBook offers[3];
        const int n = rt_draw_book(p, sx, sy, 6, offers);
        if (n <= 0) continue;
        int choice = 0;
        for (int j = 0; j < n; ++j)
            if (!strcmp(offers[j].label, "Lair and Hatchery"))
            {
                choice = j;
                found = true;
            }
        activate_dungeon_special(offers[choice].thing, get_player(p));
    }
    rt_check("book", found && d->room_resrchable[RoK_LAIR], "Lair offered %d research %d",
        found, d->room_resrchable[RoK_LAIR]);
    rt_done();
}

static void rt_trade_accept(struct WorldTradeSession *s)
{
    world_trade_confirm(s, 0, s->revision);
    world_trade_confirm(s, 1, s->revision);
}

static void rt_trades(void)
{
    const PlayerNumber p = rt_human(), q = PLAYER_GOOD;
    MapSlabCoord x,y;
    if (game.play_gameturn != 100 || p < 0 || !rt_heart_slab(p, &x, &y)) return;
    struct Dungeon *d = get_dungeon(p), *other = get_dungeon(q);
    struct WorldTradeSession *s = &game.world_trade.sessions[0];
    memset(s, 0, sizeof(*s));
    s->active = 1;
    s->side[0].plyr = q;
    s->side[1].plyr = p;
    const uint32_t gold_action = ((uint32_t)WTrA_Packet << 28) | (WTrSub_SetGold << 24);
    world_keeper_panel_packet(p, (unsigned long)(int32_t)gold_action, 1);
    const uint32_t old = s->revision;
    world_keeper_panel_packet(p, (unsigned long)(int32_t)gold_action, 0);
    world_trade_confirm(s, 0, old);
    rt_check("stale", old && s->revision != old && !s->side[0].accepted, "offer %u to %u", old, s->revision);
    player_add_offmap_gold(p, WORLD_GOLD_CAP-10-d->total_money_owned);
    player_add_offmap_gold(q, 500);
    const long b = d->total_money_owned, a = other->total_money_owned;
    s->side[0].gold = 100;
    rt_trade_accept(s);
    rt_check("gold", s->error && a == other->total_money_owned && b == d->total_money_owned,
        "sent %ld received %ld", a-other->total_money_owned, (long)d->total_money_owned-b);
    s->side[1].gold = 90;
    rt_trade_accept(s);
    rt_check("closed", !s->active && !s->side[0].accepted && !s->side[1].accepted, "successful exchange ends session");
    rt_check("net", !s->error && a-10 == other->total_money_owned && b+10 == d->total_money_owned,
        "received %ld error %d", (long)d->total_money_owned-b, s->error);
    s->active = 1; /* a new invitation */
    s->side[0].gold = s->side[1].gold = 100;
    rt_trade_accept(s);
    rt_check("equal", !s->error && a-10 == other->total_money_owned && b+10 == d->total_money_owned,
        "at cap %ld error %d", (long)d->total_money_owned, s->error);
    struct Coord3d pos;
    set_coords_to_slab_center(&pos, x+4, y);
    struct Thing *t = create_creature(&pos, get_id(creature_desc,"ARCHER"), q);
    if (!thing_exists(t)) { rt_check("setup", false, "Archer"); rt_done(); return; }
    s->active = 1; /* a new invitation */
    struct WorldTradeSlot *sl = &s->side[0].slots[0];
    sl->kind = WTrK_Creature;
    sl->ref_id = t->index;
    sl->cr_model = t->model;
    sl->cr_level = 1;
    sl->creation_turn = t->creation_turn;
    sl->cr_health = t->health;
    sl->cr_max_hp = creature_control_get_from_thing(t)->max_health;
    const struct WorldTradeSlot offer = *sl;
    const uint32_t shown = s->revision;
    world_trade_confirm(s, 0, shown);
    delete_thing_structure(t, 0);
    t = create_creature(&pos, get_id(creature_desc,"ARCHER"), q);
    if (!thing_exists(t)) { rt_check("setup", false, "replacement"); rt_done(); return; }
    world_trade_confirm(s, 1, shown);
    rt_check("reuse", t->index == offer.ref_id && t->creation_turn == offer.creation_turn && t->owner == q &&
        s->revision != shown && !s->side[0].accepted && !s->side[1].accepted && !sl->kind,
        "slot %d to %d revision %u to %u", offer.ref_id, t->index, shown, s->revision);
    *sl = offer;
    sl->ref_id = t->index;
    sl->creation_turn = t->creation_turn - 1;
    rt_trade_accept(s);
    rt_check("identity", s->error && t->owner == q, "replacement stays with %d", t->owner);
    sl->creation_turn = t->creation_turn;
    struct CreatureControl *archer = creature_control_get_from_thing(t);
    sl->cr_health = t->health;
    sl->cr_max_hp = archer->max_health;
    const uint32_t healthy = s->revision;
    world_trade_confirm(s, 0, healthy);
    t->health = 1;
    world_trade_confirm(s, 1, healthy);
    rt_check("injury", s->active && s->error && t->owner == q && s->revision != healthy &&
        !s->side[0].accepted && !s->side[1].accepted && sl->cr_health == 1,
        "revision %u to %u HP %ld owner %d", healthy, s->revision, (long)sl->cr_health, t->owner);
    if (!s->active) { rt_done(); return; }
    const uint32_t hurt = s->revision;
    world_trade_confirm(s, 0, hurt);
    archer->max_health++;
    world_trade_confirm(s, 1, hurt);
    rt_check("maxhp", s->active && s->error && s->revision != hurt && sl->cr_max_hp == archer->max_health &&
        !s->side[0].accepted && !s->side[1].accepted, "new maximum %ld", (long)sl->cr_max_hp);
    const uint32_t unpaid = s->revision;
    world_trade_confirm(s, 1, unpaid);
    archer->paydays_owed = 2;
    archer->paydays_advanced = -1;
    world_trade_confirm(s, 0, unpaid);
    rt_check("paychange", s->active && s->error && s->revision != unpaid && t->owner == q &&
        !s->side[0].accepted && !s->side[1].accepted, "revision %u to %u", unpaid, s->revision);
    const int orig = d->max_creatures_attracted;
    d->max_creatures_attracted = d->num_active_creatrs;
    rt_trade_accept(s);
    rt_check("limit", s->error && t->owner == q && archer->paydays_owed == 2 && archer->paydays_advanced == -1, "at limit %d error %d", d->max_creatures_attracted, s->error);
    d->max_creatures_attracted = orig;
    const uint32_t healing = s->revision;
    world_trade_confirm(s, 0, healing);
    t->health++; /* Healing need not interrupt a sale. */
    world_trade_confirm(s, 1, healing);
    rt_check("transfer", !s->active && !s->error && t->owner == p, "received by %d error %d", t->owner, s->error);
    rt_check("wages", t->owner == p && archer->paydays_owed == 2 && archer->paydays_advanced == -1 &&
        a-10 == other->total_money_owned && b+10 == d->total_money_owned,
        "owed %u advanced %d", (unsigned)archer->paydays_owed, (int)archer->paydays_advanced);
    s->active = 1;
    t = create_creature(&pos, get_id(creature_desc,"ARCHER"), q);
    if (!thing_exists(t)) { rt_check("setup", false, "prepaid archer"); rt_done(); return; }
    archer = creature_control_get_from_thing(t);
    *sl = offer;
    sl->ref_id = t->index;
    sl->creation_turn = t->creation_turn;
    archer->paydays_advanced = 2;
    world_trade_confirm(s, 0, s->revision); /* Refresh terms after prepayment. */
    rt_trade_accept(s);
    rt_check("prepaid", !s->active && t->owner == p && !archer->paydays_owed && archer->paydays_advanced == 2,
        "owner %d advanced %d", t->owner, (int)archer->paydays_advanced);
    s->active = 1; /* a new invitation */
    rt_book_room(q, x+3, y-1, RoK_PRISON, 3);
    rt_book_room(p, x-1, y+3, RoK_PRISON, 3);
    t = create_creature(&pos, get_id(creature_desc,"ARCHER"), PLAYER_NEUTRAL);
    if (!thing_exists(t) || !creature_arrived_at_prison(t)) { rt_check("setup", false, "prisoner"); rt_done(); return; }
    struct CreatureControl *cc = creature_control_get_from_thing(t);
    const int before = cc->work_room_id;
    sl->kind = WTrK_Prisoner;
    sl->ref_id = t->index;
    sl->cr_model = t->model;
    sl->cr_level = 1;
    sl->creation_turn = t->creation_turn;
    sl->cr_health = t->health;
    sl->cr_max_hp = cc->max_health;
    const uint32_t captive = s->revision;
    world_trade_confirm(s, 0, captive);
    t->health--;
    world_trade_confirm(s, 1, captive);
    rt_check("hurtprison", s->active && s->error && s->revision != captive && before == cc->work_room_id &&
        !s->side[0].accepted && !s->side[1].accepted && sl->cr_health == t->health,
        "captivity room %d HP %ld", cc->work_room_id, (long)sl->cr_health);
    struct Room *dest = slab_room_get(x, y+4);
    struct Thing *second = create_creature(&pos, t->model, PLAYER_NEUTRAL);
    if (!room_exists(dest) || !thing_exists(second) || !creature_arrived_at_prison(second))
        { rt_check("setup", false, "second prisoner"); rt_done(); return; }
    const int capacity = dest->total_capacity;
    dest->total_capacity = dest->used_capacity + get_required_room_capacity_for_job(Job_CAPTIVITY, t->model);
    sl[1] = *sl;
    sl[1].ref_id = second->index;
    sl[1].cr_health = second->health;
    sl[1].cr_max_hp = creature_control_get_from_thing(second)->max_health;
    rt_trade_accept(s);
    rt_check("batch", s->error && before == cc->work_room_id &&
        before == creature_control_get_from_thing(second)->work_room_id && !dest->used_capacity,
        "two prisoners for one space, destination used %d", dest->used_capacity);
    memset(&sl[1], 0, sizeof(sl[1]));
    dest->total_capacity = capacity;
    rt_trade_accept(s);
    creature_in_prison(t);
    rt_check("prison", !s->active && !s->error && cc->work_room_id && before != cc->work_room_id &&
        room_get(cc->work_room_id)->owner == p && creature_is_kept_in_prison(t),
        "work room %d to %d error %d", before, cc->work_room_id, s->error);
    pmask_add(&game.world_trade.invites[p], q);
    pmask_add(&game.world_trade.invites[q], p);
    world_trade_seat_freed(q);
    rt_check("release", !s->active && !pmask_has(game.world_trade.invites[p],q) &&
        !pmask_has(game.world_trade.invites[q],p), "seat %d", q);
    rt_done();
}

static void rt_bloodsouls(void)
{
    const PlayerNumber p = rt_human();
    const GameTurn t = game.play_gameturn;
    MapSlabCoord x, y;
    if (p < 0 || t < 90 || !rt_heart_slab(p, &x, &y)) return;
    struct Dungeon *d = get_dungeon(p);
    static ThingIndex archer;
    static long hp;
    static size_t empty;
    if (t == 90)
    {
        rt_book_room(p, x+2, y-1, RoK_BLOODY_POOL, 3);
        rt_book_room(p, x-4, y-1, RoK_GRAVEYARD, 3);
        struct Thing *a = rt_make_one(p, "ARCHER", 2, 3, 0);
        if (!world_undead_player(p) || !thing_exists(a)) { rt_check("setup", false, "Undead Archer"); rt_done(); return; }
        archer = a->index;
        set_start_state(a);
        hp = --a->health;
        creature_control_get_from_thing(a)->hunger_level = creature_stats_get_from_thing(a)->hunger_rate + 1;
        process_person_moods_and_needs(a);
        rt_check("seek", get_creature_state_besides_interruptions(a) == CrSt_BathingInBlood,
            "hungry Archer state %d", get_creature_state_besides_interruptions(a));
    }
    struct Thing *a = thing_get(archer);
    if (t == 210 && thing_exists(a))
    {
        struct CreatureControl *cc = creature_control_get_from_thing(a);
        rt_check("drink", cc->hunger_level < 200 && !cc->hunger_amount && !cc->hunger_loss && a->health == hp,
            "hunger %ld health %ld -> %ld", (long)cc->hunger_level, hp, (long)a->health);
        set_room_available(p, RoK_LAIR, 1, 1);
        rt_book_room(p, x-1, y+2, RoK_GARDEN, 3);
        struct Coord3d pos;
        set_coords_to_slab_center(&pos, x, y+3);
        pos.z.val = get_floor_height_at(&pos);
        struct Thing *food = create_object(&pos, ObjMdl_ChickenMature, p, -1);
        struct Room *garden = slab_room_get(x, y+3);
        if (thing_exists(food)) garden->used_capacity++;
        /* Repeat from the same approach, regardless of where the Archer wandered after drinking. */
        set_coords_to_slab_center(&pos, x+1, y);
        pos.z.val = get_floor_height_at(&pos);
        move_thing_in_map(a, &pos);
        set_start_state(a);
        cc->garden_eat_check_turn = 0;
        cc->hunger_level = creature_stats_get_from_thing(a)->hunger_rate + 1;
        process_person_moods_and_needs(a);
        rt_check("priority", creature_is_doing_garden_activity(a), "stocked Hatchery state %d", a->active_state);
        if (thing_exists(food))
        {
            delete_thing_structure(food, 0);
            garden->used_capacity--;
        }
    }
    if (t == 280 && thing_exists(a))
    {
        struct CreatureControl *cc = creature_control_get_from_thing(a);
        rt_check("empty", cc->hunger_level < 90 && a->health <= hp,
            "last chicken taken, hunger %ld health %ld state %d", (long)cc->hunger_level, (long)a->health,
            get_creature_state_besides_interruptions(a));
    }
    if (t == 300 && thing_exists(a))
    {
        empty = grave_souls_save(NULL);
        const int bodies = get_list_for_thing_class(TCls_DeadCreature)->count;
        struct Thing *wizard = rt_make_one(p, "WIZARD", 1, 3, 0);
        if (!thing_exists(wizard)) { rt_check("setup", false, "Wizard"); rt_done(); return; }
        strcpy(creature_control_get_from_thing(wizard)->creature_name, "First");
        strcpy(creature_control_get_from_thing(a)->creature_name, "Second");
        kill_creature(wizard, INVALID_THING, -1, CrDed_NoUnconscious);
        kill_creature(a, INVALID_THING, -1, CrDed_NoUnconscious);
        rt_check("souls", grave_souls_save(NULL) > empty && bodies == get_list_for_thing_class(TCls_DeadCreature)->count &&
            !grave_status(d, Ur_Lich).energy, "no corpses or free energy, queue bytes %lu", (unsigned long)(grave_souls_save(NULL)-empty));
        const size_t size = world_amenity_save_size();
        uint8_t *buf = malloc(size);
        TbBool saved = false;
        if (buf)
        {
            world_amenity_save(buf);
            saved = world_amenity_load(buf, size - grave_souls_save(NULL)) && grave_souls_save(NULL) == empty &&
                world_amenity_load(buf, size) && grave_souls_save(NULL) > empty;
            free(buf);
        }
        rt_check("save", saved, "old bars load empty and new souls survive AMX1");
        rt_book_room(p, x-1, y-4, RoK_LIBRARY, 3);
        game.grave_attraction[p][Ur_Lich].energy = 79;
        d->last_entrance_generation_gameturn = 0;
        d->turns_between_entrance_generation = 1;
    }
    if (t == 305)
    {
        rt_check("wait", grave_status(d, Ur_Lich).energy == 79 && !rt_find_creature(p,"LICH",1),
            "Lich waits one energy short");
        game.grave_attraction[p][Ur_Lich].energy = 80;
        d->last_entrance_generation_gameturn = 0;
        d->turns_between_entrance_generation = 1;
    }
    if (t == 310)
    {
        struct Thing *lich = rt_find_creature(p,"LICH",1);
        const struct GraveStatus s = grave_status(d, Ur_Lich);
        rt_check("raise", lich && !strcmp(creature_control_get_from_thing(lich)->creature_name, "Second") &&
            s.energy == 0 && s.cost == 100 && grave_souls_save(NULL) > empty,
            "Archer returns before locked Wizard, gate %d energy %d next cost %d", s.gate, s.energy, s.cost);
        rt_book_circle(p,3);
    }
    /* Roster permissions follow the breached Circle every eight turns. */
    if (t == 321)
    {
        game.grave_attraction[p][Ur_Vampire].energy = 100;
        d->last_entrance_generation_gameturn = 0;
        d->turns_between_entrance_generation = 1;
    }
    if (t == 325)
    {
        struct Thing *v = rt_find_creature(p,"VAMPIRE",1);
        rt_check("wizard", v && !strcmp(creature_control_get_from_thing(v)->creature_name, "First") &&
            !grave_status(d, Ur_Vampire).energy && grave_souls_save(NULL) == empty,
            "Wizard Vampire gate %d energy %d", grave_status(d, Ur_Vampire).gate, grave_status(d, Ur_Vampire).energy);
        rt_book_room(p, x+2, y+2, RoK_WORKSHOP, 2);
        struct Thing *monk = rt_make_one(p, "MONK", 1, 3, 0);
        if (!thing_exists(monk)) { rt_check("setup", false, "Monk"); rt_done(); return; }
        strcpy(creature_control_get_from_thing(monk)->creature_name, "Third");
        kill_creature(monk, INVALID_THING, -1, CrDed_NoUnconscious);
        game.grave_attraction[p][Ur_Wight].energy = 40;
        d->last_entrance_generation_gameturn = 0;
        d->turns_between_entrance_generation = 1;
    }
    if (t == 330)
    {
        struct Thing *w = rt_find_creature(p,"WIGHT",1);
        rt_check("monk", w && !strcmp(creature_control_get_from_thing(w)->creature_name, "Third") &&
            !grave_status(d, Ur_Wight).energy && grave_souls_save(NULL) == empty,
            "Monk Wight gate %d energy %d", grave_status(d, Ur_Wight).gate, grave_status(d, Ur_Wight).energy);
        rt_done();
    }
}

static void rt_blood_pool(void)
{
    static ThingIndex patient;
    static long before;
    static int steps;
    static MapSubtlCoord ox,oy;
    PlayerNumber p=rt_human();
    MapSlabCoord x,y;
    const GameTurn t=game.play_gameturn;
    if (p<0 || t<90 || !rt_heart_slab(p,&x,&y)) return;
    struct Dungeon *d=get_players_num_dungeon(p);
    if (t==90)
    {
        rt_check("kit", world_undead_player(p) && (d->room_buildable[RoK_BLOODY_POOL]&1) &&
            !(d->room_buildable[RoK_GARDEN]&1) && !(d->room_buildable[RoK_LAIR]&1),
            "pool %d food %d beds %d",d->room_buildable[RoK_BLOODY_POOL],d->room_buildable[RoK_GARDEN],d->room_buildable[RoK_LAIR]);
        if (!(d->room_buildable[RoK_BLOODY_POOL]&1)) {rt_done();return;}
        rt_book_room(p,x+2,y-2,RoK_BLOODY_POOL,4);
        rt_check("small", !bloody_fountain_fits(slab_room_get(x+3,y),x+3,y),"4x4 has no fountain");
        for (int j=-2;j<=2;j++) rt_book_room(p,x+6,y+j,RoK_BLOODY_POOL,1);
        for (int i=2;i<6;i++) rt_book_room(p,x+i,y+2,RoK_BLOODY_POOL,1);
        struct Room *pool=slab_room_get(x+4,y);
        rt_check("fountain",bloody_fountain_fits(pool,x+4,y) && pool->central_stl_x==slab_subtile_center(x+4) &&
            pool->central_stl_y==slab_subtile_center(y),"5x5 has %d tiles, centre %d,%d",pool->slabs_count,
            subtile_slab(pool->central_stl_x)-x,subtile_slab(pool->central_stl_y)-y);
        struct Coord3d pos;
        pos.x.val=subtile_coord_center(slab_subtile_center(x+4));
        pos.y.val=subtile_coord_center(slab_subtile_center(y));
        pos.z.val=0;
        rt_check("water",get_floor_height_at(&pos)==0 && bloody_pool_at(pos.x.stl.num,pos.y.stl.num) &&
            get_room_slabs_count(p,RoK_GARDEN)==0,"depth %ld, pool tiles %ld",(long)get_floor_height_at(&pos),get_room_slabs_count(p,RoK_BLOODY_POOL));
        struct Thing *worker=rt_make_one(p,"CRAWLING_HAND",7,0,3);
        if (thing_exists(worker))
        {
            struct CreatureControl *wc=creature_control_get_from_thing(worker);
            set_start_state(worker);
            worker->health=wc->max_health-1;
            TbBool scratched=creature_needs_blood_healing(worker);
            worker->health=wc->max_health/2;
            TbBool due=creature_needs_blood_healing(worker);
            process_person_moods_and_needs(worker);
            rt_check("worker",!scratched && due && get_creature_state_besides_interruptions(worker)==CrSt_BathingInBlood,
                "scratch %d half %d state %d",scratched,due,get_creature_state_besides_interruptions(worker));
        }
        struct Thing *c=rt_make_one(p,"SHADOW",5,3,0);
        if (!thing_exists(c)) {rt_check("patient",false,"Shadow missing");rt_done();return;}
        patient=c->index;
        c->health--;
        TbBool scratch=creature_needs_blood_healing(c);
        c->health=max(1,c->health/4);
        rt_check("threshold",!scratch && creature_needs_blood_healing(c),"scratch %d quarter %d",scratch,creature_needs_blood_healing(c));
        before=c->health;
        steps=0;
        ox=oy=0;
    }
    struct Thing *c=thing_get(patient);
    if (thing_exists(c) && get_creature_state_besides_interruptions(c)==CrSt_BathingInBlood &&
        room_exists(get_room_thing_is_on(c)) && get_room_thing_is_on(c)->kind==RoK_BLOODY_POOL && (c->mappos.x.stl.num!=ox || c->mappos.y.stl.num!=oy))
    {
        ox=c->mappos.x.stl.num; oy=c->mappos.y.stl.num; steps++;
    }
    if (t==300)
    {
        for (int i=7;i<=8;i++)
            for (int j=-2;j<=2;j++) rt_book_room(p,x+i,y+j,RoK_BLOODY_POOL,1);
        struct Room *pool=slab_room_get(x+5,y);
        rt_check("wider",bloody_fountain_fits(pool,x+5,y) && pool->central_stl_x==slab_subtile_center(x+5),
            "7x5 centre %d,%d",subtile_slab(pool->central_stl_x)-x,subtile_slab(pool->central_stl_y)-y);
        set_room_available(p,RoK_LAIR,1,1);
    }
    if (t==470)
    {
        rt_check("living", (d->room_buildable[RoK_GARDEN]&1) && (d->room_buildable[RoK_LAIR]&1),"Hatchery follows Lair");
        rt_check("wander",steps>=2,"visited %d pool subtiles",steps);
        rt_check("recover",thing_exists(c) && c->health>before && !creature_can_do_healing_sleep(c),
            "health %ld to %ld without sleeping",before,thing_exists(c)?(long)c->health:0L);
        rt_done();
    }
}

static void rt_assistfees(void)
{
    const PlayerNumber p=rt_human();
    const GameTurn t=game.play_gameturn;
    MapSlabCoord x,y;
    if (p<0 || t<90 || !rt_heart_slab(p,&x,&y)) return;
    struct Dungeon *d=get_players_num_dungeon(p);
    static ThingIndex aid,manual;
    static int both,paid,auto_work;
    struct Coord3d pos={0};
    pos.x.val=subtile_coord_center(slab_subtile_center(x+3));
    pos.y.val=subtile_coord_center(slab_subtile_center(y));
    if (t==90)
    {
        rt_book_room(p,x+2,y-1,RoK_TRAINING,3);
        set_autopilot_type(p,KaiA_Aggressive+1);
        if (!(d->computer_enabled&1)) toggle_computer_player(p);
        struct Thing *a=rt_make_one(p,"SHADOW",1,0,1);
        struct Thing *b=rt_make_one(p,"SHADOW",1,0,-1);
        if (!thing_exists(a) || !thing_exists(b)) { rt_check("orders",false,"missing trainees"); rt_done(); return; }
        aid=a->index;
        manual=b->index;
        place_thing_in_limbo(b);
        drop_held_thing_on_ground(d,b,&pos);
        rt_check("orders",create_task_move_creature_to_pos(get_computer_player(p),a,pos,CrSt_Training),
            "Computer Assist task and manual drop");
    }
    struct Thing *a=thing_get(aid), *b=thing_get(manual);
    if (!thing_exists(a) || !thing_exists(b)) { rt_check("trainees",false,"lost trainee"); rt_done(); return; }
    const struct CreatureControl *ac=creature_control_get_from_thing(a);
    const struct CreatureControl *bc=creature_control_get_from_thing(b);
    if (t<260 && creature_is_training(a) && creature_is_training(b) &&
        (ac->creature_control_flags&CCFlg_AssistTraining) && !(bc->creature_control_flags&CCFlg_AssistTraining)) ++both;
    if (t==260) rt_check("both",both>0,"%d turns training together",both);
    if (t>=260 && d->total_money_owned>1600) take_money_from_dungeon(p,d->total_money_owned-1600,true);
    if (t>330)
    {
        paid+=creature_is_training(b);
        auto_work+=creature_is_training(a);
    }
    if (t==590)
    {
        rt_check("manual",paid>100,"%d manual training turns below reserve",paid);
        rt_check("pause",!auto_work && ac->job_assigned!=Job_TRAIN,
            "%d automatic training turns below reserve, order %d",auto_work,ac->job_assigned==Job_TRAIN);
        rt_done();
    }
}

static void rt_gravehold(void)
{
    const PlayerNumber p=rt_human();
    MapSlabCoord x,y;
    const GameTurn t=game.play_gameturn;
    if (p<0 || t<90 || !rt_heart_slab(p,&x,&y)) return;
    struct Dungeon *d=get_players_num_dungeon(p);
    if (t==90) rt_book_room(p,x+2,y-1,RoK_GRAVEYARD,3);
    if (t!=93) return;
    rt_book_room(p,x-2,y+2,RoK_TREASURE,1);
    rt_book_room(p,x-2,y-2,RoK_TRAINING,1);
    rt_give(p,"SHADOW",8,1);
    struct Coord3d pos={0};
    pos.x.val=subtile_coord_center(slab_subtile_center(x+3));
    pos.y.val=subtile_coord_center(slab_subtile_center(y));
    struct Thing *worker=thing_get(d->digger_list_start);
    struct Thing *body=create_dead_creature(&pos,get_id(creature_desc,"ORC"),DCrSt_Dead,PLAYER_GOOD,0);
    if (!thing_exists(worker) || !thing_exists(body)) { rt_check("hold",false,"missing Hand or body"); rt_done(); return; }
    move_thing_in_map(worker,&pos);
    creature_drag_object(worker,body);
    const int before=d->num_active_creatrs;
    d->last_entrance_generation_gameturn=0;
    d->turns_between_entrance_generation=1;
    process_entrance_generation();
    rt_check("hold",before==9 && d->num_active_creatrs==before && d->last_entrance_generation_gameturn==t,
        "enemy delivery in progress, army %d to %d",before,d->num_active_creatrs);
    if (!strcmp(rt_scen()->name,"gravetimeout"))
    {
        d->last_entrance_generation_gameturn=0;
        d->turns_between_entrance_generation=1;
        process_entrance_generation();
        rt_check("timeout",d->num_active_creatrs==before+1 && !grave_status(d,Ur_Zombie).energy,
            "undelivered body, army %d",d->num_active_creatrs);
        creature_drops_corpse_in_graveyard(worker);
        rt_done();
        return;
    }
    creature_drops_corpse_in_graveyard(worker);
    d->last_entrance_generation_gameturn=0;
    d->turns_between_entrance_generation=1;
    process_entrance_generation();
    const int zombies=d->owned_creatures_of_model[get_id(creature_desc,"ZOMBIE")];
    rt_check("raised",d->num_active_creatrs==before+1 && zombies==1 && !grave_status(d,Ur_Zombie).energy,
        "army %d, Zombies %d",d->num_active_creatrs,zombies);
    const struct WorldPlayerStats *st=world_player_stats(p);
    const int heroes=st->heroes_killed, wild=st->creatures_killed;
    struct Thing *beetle=create_creature(&pos,get_id(creature_desc,"BUG"),PLAYER_GOOD);
    if (thing_exists(beetle))
    {
        struct CreatureControl *cc=creature_control_get_from_thing(beetle);
        cc->party.original_objective=CHeroTsk_DefendSpawn;
        world_record_kill(beetle,p);
    }
    rt_check("wild",st->heroes_killed==heroes && st->creatures_killed==wild+1,
        "wild Beetle, heroes %ld creatures %ld",(long)st->heroes_killed,(long)st->creatures_killed);
    struct Room *yard=get_room_thing_is_on(worker);
    for (int n=0;n<3;++n)
    {
        body=create_dead_creature(&pos,get_id(creature_desc,"ORC"),DCrSt_Dead,PLAYER_GOOD,0);
        if (thing_exists(body) && room_exists(yard)) add_body_to_graveyard(body,yard);
    }
    rt_check("full",!world_can_recruit(p) && grave_status(d,Ur_Skeleton).order==1 &&
        grave_status(d,Ur_Zombie).order==2,"full army, Skeleton %d Zombie %d",
        grave_status(d,Ur_Skeleton).order,grave_status(d,Ur_Zombie).order);
    rt_done();
}

static void rt_undead_player(void)
{
    const PlayerNumber p = rt_human();
    MapSlabCoord x, y;
    const long t = game.play_gameturn;
    if (p < 0 || t < 90 || !rt_heart_slab(p, &x, &y)) return;
    struct Dungeon *d = get_players_num_dungeon(p);
    const ThingModel hand = get_id(creature_desc, "CRAWLING_HAND"), wisp = get_id(creature_desc, "WILL_O_WISP");
    const ThingModel shadow = get_id(creature_desc, "SHADOW"), zombie = get_id(creature_desc, "ZOMBIE");
    const ThingModel lich = get_id(creature_desc, "LICH"), wight = get_id(creature_desc, "WIGHT");
    const ThingModel skeleton = get_id(creature_desc, "SKELETON"), vampire = get_id(creature_desc, "VAMPIRE");
    const ThingModel lord = get_id(creature_desc, "VAMPIRE_LORD");
    if (t == 90)
    {
        rt_check("kit", world_undead_player(p) && (d->room_buildable[RoK_GRAVEYARD]&1) &&
            !(d->room_buildable[RoK_LAIR]&1) && !(d->room_buildable[RoK_GARDEN]&1) &&
            (d->room_buildable[RoK_BLOODY_POOL]&1) &&
            (d->room_buildable[RoK_TREASURE]&1), "faction %d Graveyard %d Lair %d", game.world_game_rules.faction,
            d->room_buildable[RoK_GRAVEYARD],d->room_buildable[RoK_LAIR]);
        if (!world_undead_player(p)) { rt_done(); return; }
        struct Thing *worker = thing_get(d->digger_list_start);
        rt_check("workers", hand > 0 && thing_exists(worker) && worker->model == hand &&
            d->num_active_diggers == 8 && get_players_special_digger_model(p) == hand,
            "%d diggers model %d expected %d",d->num_active_diggers,worker->model,hand);
        rt_check("empty", !creature_will_generate_for_dungeon(d,wisp) && !generation_available_to_dungeon(d),
            "no Graveyard, cap %d",d->max_creatures_attracted);
        rt_book_room(p,x+2,y-1,RoK_GRAVEYARD,3);
        rt_check("source", creature_will_generate_for_dungeon(d,wisp) &&
            !creature_will_generate_for_dungeon(d,shadow) && !creature_will_generate_for_dungeon(d,get_id(creature_desc,"FLY")),
            "Wisp %d Shadow %d",creature_will_generate_for_dungeon(d,wisp),creature_will_generate_for_dungeon(d,shadow));
    }
    if (t == 93)
    {
        /* A joined player also owns a spectator, which can head the list. */
        struct Thing *arrival = rt_find_creature(p, "WILL_O_WISP", 1);
        rt_check("arrival", arrival != NULL && arrival->model == wisp && d->lvstats.creatures_attracted == 1 &&
            get_room_slabs_count(p,RoK_ENTRANCE) == 0,"arrived %d, first model %d, cap %d",
            (int)d->lvstats.creatures_attracted,arrival ? arrival->model : 0,d->max_creatures_attracted);
        rt_check("needs",arrival != NULL && !creature_can_do_healing_sleep(arrival) &&
            calculate_correct_creature_pay(arrival) == 2*creature_stats_get(wisp)->pay,
            "Wisp base %d actual %ld",creature_stats_get(wisp)->pay,arrival != NULL?(long)calculate_correct_creature_pay(arrival):0);
        rt_book_room(p,x-2,y+2,RoK_TREASURE,1);
        rt_book_room(p,x-2,y-2,RoK_TRAINING,1);
        rt_check("starter",creature_will_generate_for_dungeon(d,shadow) && !creature_will_generate_for_dungeon(d,zombie)
            && !creature_will_generate_for_dungeon(d,skeleton), "treasury and training without corpses");
        struct Coord3d pos;
        pos.x.val = subtile_coord_center(slab_subtile_center(x+3));
        pos.y.val = subtile_coord_center(slab_subtile_center(y));
        pos.z.val = 0;
        struct Room *grave = subtile_room_get(pos.x.stl.num,pos.y.stl.num);
        struct Thing *body = create_dead_creature(&pos,get_id(creature_desc,"ORC"),DCrSt_Dead,p,0);
        TbBool own = thing_exists(body) && add_body_to_graveyard(body,grave) && grave_status(d,Ur_Zombie).energy == 0;
        body = create_dead_creature(&pos,get_id(creature_desc,"ORC"),DCrSt_Dead,PLAYER_GOOD,0);
        struct Thing *worker = thing_get(d->digger_list_start);
        if (thing_exists(worker) && thing_exists(body))
        {
            move_thing_in_map(worker, &pos);
            creature_drag_object(worker,body);
            creature_drops_corpse_in_graveyard(worker);
        }
        TbBool enemy = thing_exists(body) && corpse_laid_to_rest(body) && body->owner == p;
        rt_check("bodies",own && enemy && creature_will_generate_for_dungeon(d,zombie) &&
            grave_status(d,Ur_Zombie).energy == 20 && grave_status(d,Ur_Skeleton).energy == 10 &&
            !creature_will_generate_for_dungeon(d,skeleton) && grave_status(d,Ur_Lich).energy == 0,
            "own excluded %d enemy accepted %d Zombie %d Skeleton %d",own,enemy,
            grave_status(d,Ur_Zombie).energy, grave_status(d,Ur_Skeleton).energy);
        rt_book_room(p,x+5,y-1,RoK_LIBRARY,2);
        TbBool small = grave_status(d,Ur_Lich).gate == Gr_Library && grave_status(d,Ur_Wight).gate == Gr_Workshop;
        rt_book_room(p,x+5,y-1,RoK_LIBRARY,3);
        rt_book_room(p,x,y-3,RoK_WORKSHOP,1);
        rt_check("rooms",small && grave_status(d,Ur_Lich).gate == Gr_Open && grave_status(d,Ur_Wight).gate == Gr_Open &&
            !creature_will_generate_for_dungeon(d,lich) && !creature_will_generate_for_dungeon(d,wight),
            "no retroactive energy for newly opened rooms");
        body = create_dead_creature(&pos,get_id(creature_desc,"WIZARD"),DCrSt_Dead,PLAYER_GOOD,1);
        TbBool wizard = thing_exists(body) && add_body_to_graveyard(body,grave);
        rt_check("shared",wizard && grave_status(d,Ur_Zombie).energy == 32 && grave_status(d,Ur_Lich).energy == 24 &&
            grave_status(d,Ur_Wight).energy == 12 && grave_status(d,Ur_Skeleton).energy == 22 &&
            grave_status(d,Ur_Zombie).order == 1 && grave_status(d,Ur_Skeleton).order == 2 &&
            grave_status(d,Ur_Lord).energy == 0 && grave_status(d,Ur_Vampire).energy == 0,
            "level 2 Wizard, Zombie %d Skeleton %d Lich %d Wight %d",grave_status(d,Ur_Zombie).energy,
            grave_status(d,Ur_Skeleton).energy,grave_status(d,Ur_Lich).energy,grave_status(d,Ur_Wight).energy);
        rt_book_room(p,x-5,y-1,RoK_TEMPLE,3);
        rt_check("gates",grave_status(d,Ur_Vampire).gate == Gr_Circle && grave_status(d,Ur_Lord).gate == Gr_Circle,
            "Circle %d Vampire %d Lord %d",world_circles_breached(p),creature_will_generate_for_dungeon(d,vampire),creature_will_generate_for_dungeon(d,lord));
        const int tx = slab_subtile_center(x-4), ty = slab_subtile_center(y);
        rt_check("pool",bloody_pool_at(tx,ty),"temple pool %d",bloody_pool_at(tx,ty));
        d->last_entrance_generation_gameturn = 0;
        d->turns_between_entrance_generation = 1;
    }
    if (t == 95)
    {
        rt_check("spent",d->owned_creatures_of_model[zombie] == 1 && grave_status(d,Ur_Zombie).energy == 12 &&
            grave_status(d,Ur_Zombie).cost == 25 && grave_status(d,Ur_Lich).energy == 24 &&
            grave_status(d,Ur_Skeleton).energy == 22 && creature_will_generate_for_dungeon(d,skeleton),
            "after first arrival Zombie %d/%d Skeleton %d Lich %d",grave_status(d,Ur_Zombie).energy,
            grave_status(d,Ur_Zombie).cost,grave_status(d,Ur_Skeleton).energy,grave_status(d,Ur_Lich).energy);
        const size_t len = world_amenity_save_size();
        uint8_t *state = malloc(len);
        TbBool restored = false;
        if (state && len)
        {
            world_amenity_save(state);
            world_amenity_reset();
            restored = !grave_status(d,Ur_Zombie).energy && world_amenity_load(state,len) &&
                grave_status(d,Ur_Zombie).energy == 12 && grave_status(d,Ur_Zombie).cost == 25 &&
                grave_status(d,Ur_Skeleton).order == 1 && grave_status(d,Ur_Lich).energy == 24;
        }
        free(state);
        rt_check("bars", restored, "energy, queue and price round trip %d",restored);
        uint8_t buf[1 + sizeof(struct WorldGameRules) + PLAYERS_MAX];
        const size_t sz = world_game_rules_save_size();
        world_game_rules_save(buf);
        world_game_rules_reset();
        rt_check("save", world_game_rules_load(buf, sz) && world_undead_player(p), "rules round trip");
        d->last_entrance_generation_gameturn = 0;
        d->turns_between_entrance_generation = 1;
        rt_book_circle(p,3);
    }
    if (t == 110)
    {
        rt_check("queue",d->owned_creatures_of_model[skeleton] == 1 && grave_status(d,Ur_Skeleton).energy == 2 &&
            grave_status(d,Ur_Lich).energy == 24,"Skeleton %d, remaining %d",d->owned_creatures_of_model[skeleton],
            grave_status(d,Ur_Skeleton).energy);
        rt_check("third",grave_status(d,Ur_Vampire).gate == Gr_Open && grave_status(d,Ur_Lord).gate == Gr_Circle,
            "Circle %d Vampire %d Lord %d",world_circles_breached(p),creature_will_generate_for_dungeon(d,vampire),creature_will_generate_for_dungeon(d,lord));
        rt_book_circle(p,4);
    }
    if (t == 125)
    {
        rt_check("fourth",grave_status(d,Ur_Lord).gate == Gr_Open && !creature_will_generate_for_dungeon(d,lord),
            "Circle %d Lord %d",world_circles_breached(p),creature_will_generate_for_dungeon(d,lord));
        struct Room *yard = room_get(d->room_list_start[RoK_GRAVEYARD]);
        if (!room_is_invalid(yard))
        {
            struct Coord3d pos = {0};
            pos.x.val = subtile_coord_center(yard->central_stl_x);
            pos.y.val = subtile_coord_center(yard->central_stl_y);
            struct Thing *dragon = create_dead_creature(&pos,get_id(creature_desc,"DRAGON"),DCrSt_Dead,PLAYER_GOOD,9);
            const TbBool delivered = thing_exists(dragon) && add_body_to_graveyard(dragon,yard);
            rt_check("dragon",delivered && grave_status(d,Ur_Lord).energy == 56 && grave_status(d,Ur_Vampire).energy == 28 &&
                grave_status(d,Ur_Wight).energy == 40 && grave_status(d,Ur_Lich).energy == 52,
                "level 10 Dragon, Lord %d Vampire %d Wight %d Lich %d",grave_status(d,Ur_Lord).energy,
                grave_status(d,Ur_Vampire).energy,grave_status(d,Ur_Wight).energy,grave_status(d,Ur_Lich).energy);
        }
        rt_done();
    }
}

static void rt_undead_player_client(void)
{
    if (game.play_gameturn < 110) return;
    const PlayerNumber p = my_player_number;
    const struct Dungeon *d = get_players_num_dungeon(p);
    const struct GraveStatus lich = grave_status(d,Ur_Lich);
    rt_check("replicated",lich.energy >= 24 && lich.cost == 80 && grave_status(d,Ur_Zombie).cost >= 25,
        "client Lich %d/%d Zombie cost %d",lich.energy,lich.cost,grave_status(d,Ur_Zombie).cost);
    rt_check("joined",world_undead_faction() && !dungeon_invalid(d) &&
        (d->room_buildable[RoK_GRAVEYARD]&1) && !(d->room_buildable[RoK_LAIR]&1) &&
        get_players_special_digger_model(p) == get_id(creature_desc,"CRAWLING_HAND"),
        "player %d faction %d worker %d",p,game.world_game_rules.faction,get_players_special_digger_model(p));
    rt_done();
}

/* Create World switches Hell Hounds off and unlocks both Circle-gated creatures. */
static void rt_creatureavail_server(void)
{
    const PlayerNumber p = rt_human();
    MapSlabCoord x, y;
    if (p < 0 || game.play_gameturn < 220 || !rt_heart_slab(p, &x, &y))
        return;
    const struct Dungeon *d = get_players_num_dungeon(p);
    const ThingModel bile = get_id(creature_desc, "BILE_DEMON"), dragon = get_id(creature_desc, "DRAGON");
    const ThingModel hound = get_id(creature_desc, "HELL_HOUND");
    const TbBool early_bile = creature_will_generate_for_dungeon(d, bile);
    const TbBool early_dragon = creature_will_generate_for_dungeon(d, dragon);
    rt_check("need_rooms", !early_bile && !early_dragon, "before building rooms: Bile Demon %d Dragon %d", early_bile, early_dragon);
    rt_book_room(p, x + 5, y - 2, RoK_LAIR, 5);
    rt_book_room(p, x - 9, y - 2, RoK_GARDEN, 5);
    rt_book_room(p, x - 2, y + 5, RoK_TREASURE, 5);
    rt_book_room(p, x, y - 5, RoK_GUARDPOST, 1);
    const TbBool allow_bile = creature_will_generate_for_dungeon(d, bile);
    const TbBool allow_dragon = creature_will_generate_for_dungeon(d, dragon);
    rt_check("skip_circles", world_circles_breached(p) < 2 && allow_bile && allow_dragon,
        "Circle %d Bile Demon %d Dragon %d", world_circles_breached(p), allow_bile, allow_dragon);
    rt_check("disabled", !creature_will_generate_for_dungeon(d, hound), "Hell Hound with Guard Post %d",
        creature_will_generate_for_dungeon(d, hound));
    uint8_t buf[1 + sizeof(struct WorldGameRules) + PLAYERS_MAX];
    const size_t sz = world_game_rules_save_size();
    world_game_rules_save(buf);
    world_game_rules_reset();
    const TbBool loaded = world_game_rules_load(buf, sz);
    rt_check("persisted", loaded && world_game_rules_save_size() == sz &&
        !world_rules_item_on(world_game_rules_item_find(WgrI_Creature, "HELL_HOUND")) &&
        world_rules_item_how(world_game_rules_item_find(WgrI_Creature, "DRAGON")) == WgrH_Unlocked,
        "loaded %d, %u bytes", loaded, (unsigned)world_game_rules_save_size());
    rt_done();
}

static void rt_circlebooks_server(void)
{
    const PlayerNumber p = rt_human();
    MapSlabCoord x, y;
    const long t = game.play_gameturn;
    if (p < 0 || t < 220 || !rt_heart_slab(p, &x, &y))
        return;
    struct Dungeon *d = get_players_num_dungeon(p);
    const ThingModel bile = get_id(creature_desc, "BILE_DEMON"), dragon = get_id(creature_desc, "DRAGON");
    static ThingIndex spawn;
    if (t == 240)
    {
        rt_check("second", creature_will_generate_for_dungeon(d, bile) && !creature_will_generate_for_dungeon(d, dragon),
            "Bile Demon %d Dragon %d", creature_will_generate_for_dungeon(d, bile), creature_will_generate_for_dungeon(d, dragon));
        struct Coord3d pos = find_players_dungeon_heart(p)->mappos;
        struct Thing *c = create_creature(&pos, get_id(creature_desc, "DEMONSPAWN"), p);
        if (thing_exists(c))
        {
            spawn = c->index;
            set_creature_level(c, creature_levels_count(c) - 1);
            struct CreatureControl *cc = creature_control_get_from_thing(c);
            cc->exp_level_up = true;
            const int held = update_creature_levels(c) == 0 && cc->exp_level_up;
            rt_check("wait", held, "evolution waiting %d", held);
        }
        rt_book_circle(p, 3);
    }
    if (t == 260)
    {
        rt_check("third", creature_will_generate_for_dungeon(d, dragon), "Dragon allowed %d", d->creature_allowed[dragon]);
        rt_check("evolution", d->owned_creatures_of_model[dragon] > 0, "Demon Spawn %d, Dragons %d", (int)spawn, d->owned_creatures_of_model[dragon]);
        rt_done();
    }
    if (t != 220)
        return;
    const int sx = slab_subtile_center(x + 1), sy = slab_subtile_center(y);
    struct AssistBook offers[3];
    for (int k = 0; k < 3; k++)
    {
        world_progress_drop_outpost_book(sx, sy);
        struct Thing *book = rt_assist_book(sx, sy);
        if (thing_exists(book))
            activate_dungeon_special(book, get_player(p));
    }
    rt_check("start", is_room_available(p, RoK_LIBRARY) && is_room_available(p, RoK_TRAINING),
        "Library %d Training %d", is_room_available(p, RoK_LIBRARY), is_room_available(p, RoK_TRAINING));
    const int count = world_assist_offers(p, offers);
    rt_check("outpost", count == 2 && strcmp(offers[0].label, offers[1].label) != 0, "choices %d", count);
    if (count)
        activate_dungeon_special(offers[0].thing, get_player(p));
    static const char *const spells[] = {"POWER_FREEZE", "POWER_FLIGHT", "POWER_SLOW", "POWER_TUNNELLER"};
    int enabled = 0;
    for (int k = 0; k < 4; k++)
    {
        const int id = get_id(power_desc, spells[k]);
        enabled += id > 0 && !world_progress_power_banned(id);
    }
    rt_check("defaults", enabled == 4 && !world_progress_room_banned(RoK_SCAVENGER),
        "spells enabled %d Scavenger disabled %d", enabled, world_progress_room_banned(RoK_SCAVENGER));
    rt_book_room(p, x + 5, y - 2, RoK_LAIR, 5);
    rt_book_room(p, x - 9, y - 2, RoK_GARDEN, 5);
    rt_book_room(p, x - 2, y + 5, RoK_TREASURE, 5);
    const ThingModel hound = get_id(creature_desc, "HELL_HOUND");
    const int before = creature_will_generate_for_dungeon(d, hound);
    rt_book_room(p, x, y - 5, RoK_GUARDPOST, 1);
    rt_check("hound", !before && creature_will_generate_for_dungeon(d, hound),
        "before Guard Post %d after %d", before, creature_will_generate_for_dungeon(d, hound));
    rt_check("first", !creature_will_generate_for_dungeon(d, bile) && !creature_will_generate_for_dungeon(d, dragon),
        "Bile Demon %d Dragon %d", creature_will_generate_for_dungeon(d, bile), creature_will_generate_for_dungeon(d, dragon));
    rt_book_upgrades(p, sx, sy);
    rt_book_circle(p, 2);
}

#include "world_boss_rules.inc"

/* Release the actual possession attack and advance its projectile to contact.
 * Repeat from the same spot after breaking the alliance to rule out a miss. */
static int rt_heart_attack(struct Thing *orc, struct Thing *heart, int instance, TbBool detached)
{
    struct CreatureControl *cc = creature_control_get_from_thing(orc);
    struct InstanceInfo *info = creature_instance_info_get(instance);
    cc->targtng_idx = heart->index;
    cc->instance_id = instance;
    const HitPoints hp = heart->health;
    creature_instances_func_list[info->func_idx](orc, info->func_params);
    cc->instance_id = CrInst_NULL;
    cc->targtng_idx = 0;
    struct Thing *shot = thing_get(get_list_for_thing_class(TCls_Shot)->index);
    if (!thing_is_shot(shot) || shot->parent_idx != orc->index || shot->model != info->func_params[0])
        return -1;
    if (detached)
    {
        // Simulate a shot outliving its caster. Ignore the Orc still standing at the launch point.
        shot->parent_idx = 0;
        shot->shot.hit_type = THit_HeartOnlyNotOwn;
    }
    update_thing(shot);
    if (thing_exists(shot) && thing_is_shot(shot))
        delete_thing_structure(shot, 0);
    return hp - heart->health;
}

static void rt_allyheart_server(void)
{
    const PlayerNumber p = rt_human();
    if (p < 0 || game.play_gameturn < 220)
        return;
    PlayerNumber other;
    for (other = 0; other < PLAYERS_COUNT; ++other)
        if (other != p && is_active_keeper(get_player(other)) && thing_exists(find_players_dungeon_heart(other)))
            break;
    if (other == PLAYERS_COUNT)
    {
        rt_check("possess", false, "missing second Heart");
        rt_done();
        return;
    }
    struct Thing *heart = find_players_dungeon_heart(other);
    struct Coord3d pos = heart->mappos;
    pos.x.val -= COORD_PER_STL;
    pos.z.val = get_floor_height_at(&pos);
    struct Thing *orc = create_creature(&pos, get_id(creature_desc, "ORC"), p);
    set_ally_with_player(p, other, true);
    set_ally_with_player(other, p, true);
    const TbBool ready = thing_exists(orc) && control_creature_as_controller(get_player_primary_user(get_player(p)), orc)
        && (orc->alloc_flags & TAlF_IsControlled) && players_are_mutual_allies(p, other) && !world_friendly_fire();
    rt_check("possess", ready, "keeper %d against %d", p, other);
    if (!ready) { rt_done(); return; }

    const HitTargetFlags targets = hit_type_to_hit_targets(THit_CrtrsNObjcts);
    const TbBool ally = thing_is_shootable(heart, p, targets);
    const TbBool own = thing_is_shootable(heart, other, targets);
    world_set_friendly_fire(true);
    const TbBool override = thing_is_shootable(heart, p, targets);
    world_set_friendly_fire(false);
    rt_check("targets", !ally && own && override, "ally %d own %d friendly fire on %d", ally, own, override);

    for (int pass = 0; pass < 2; ++pass)
    {
        if (pass)
        {
            set_ally_with_player(p, other, false);
            set_ally_with_player(other, p, false);
        }
        const int sword = rt_heart_attack(orc, heart, CrInst_SWING_WEAPON_SWORD, false);
        const int fireball = rt_heart_attack(orc, heart, CrInst_FIREBALL, false);
        const int detached = rt_heart_attack(orc, heart, CrInst_FIREBALL, true);
        const HitPoints hp = heart->health;
        struct Thing *bomb = create_shot(&heart->mappos, ShM_Firebomb, p);
        if (!thing_exists(bomb)) { rt_check("blast", false, "no Fire Bomb"); rt_done(); return; }
        bomb->parent_idx = orc->index;
        explosion_affecting_area(bomb, &bomb->mappos, 512, 45, 0, hit_type_to_hit_targets(THit_HeartOnlyNotOwn));
        delete_thing_structure(bomb, 0);
        const int blast = hp - heart->health;
        const int reverse = apply_damage_to_thing(find_players_dungeon_heart(p), 20, other);
        const TbBool alarm = event_exists(get_event_of_type_for_player(EvKind_HeartAttacked, other));
        rt_check(pass ? "enemy" : "ally", pass ?
            (sword > 0 && fireball > 0 && detached > 0 && blast > 0 && reverse > 0 && alarm) :
            (sword == 0 && fireball == 0 && detached == 0 && blast == 0 && reverse == 0 && !alarm),
            "sword %d fireball %d detached %d blast %d reverse %d alarm %d",
            sword, fireball, detached, blast, reverse, alarm);
    }
    rt_done();
}

/* Online Co-op rules for allied players (even when not ally-locked as a spawn party):
 * drop creatures and cast spells on allied claimed land; friendly fire off by default
 * (no melee, creature spell or player spell damage, while Heal/Speed/Armour work);
 * no Create Imp, no room building, no digging/breaking allied fortified walls. */
static void rt_coop_server(void)
{
    const PlayerNumber p = rt_human();
    MapSlabCoord x, y;
    if (p < 0 || game.play_gameturn < 220 || !rt_heart_slab(p, &x, &y))
        return;
    PlayerNumber ally = PLAYER_NONE;
    for (PlayerNumber q = 0; q < PLAYERS_COUNT; q++)
    {
        if (q != p && is_active_keeper(get_player(q)))
        {
            ally = q;
            break;
        }
    }
    if (ally == PLAYER_NONE)
    {
        if (game.play_gameturn < 600)
            return;
        rt_check("drop", false, "no second active keeper available");
        rt_done();
        return;
    }
    set_ally_with_player(p, ally, true);
    set_ally_with_player(ally, p, true);
    set_player_ally_locked(p, ally, false);
    set_player_ally_locked(ally, p, false);

    const MapSlabCoord ax = x + 4, ay = y;
    const MapSlabCoord wx = x + 5, wy = y;
    rt_slab(ally, ax, ay, SlbT_CLAIMED);
    rt_slab(ally, wx, wy, SlbT_WALLDRAPE);
    set_slab_explored(p, ax, ay);
    set_slab_explored(p, wx, wy);
    const MapSubtlCoord asx = slab_subtile_center(ax), asy = slab_subtile_center(ay);
    const MapSubtlCoord wsx = slab_subtile_center(wx), wsy = slab_subtile_center(wy);

    const TbBool drop_crtr = can_drop_thing_here_as(asx, asy, p, 0, true);
    const TbBool drop_other = can_drop_thing_here_as(asx, asy, p, 0, false);
    rt_check("drop", drop_crtr && !drop_other,
        "creature %d other %d locked %d", (int)drop_crtr, (int)drop_other, (int)is_player_ally_locked(p, ally));

    const TbBool c_lgt = can_cast_power_at_xy(p, PwrK_LIGHTNING, asx, asy, 0);
    const TbBool c_cav = can_cast_power_at_xy(p, PwrK_CAVEIN, asx, asy, 0);
    const TbBool c_cta = can_cast_power_at_xy(p, PwrK_CALL2ARMS, asx, asy, 0);
    const TbBool c_hea = can_cast_power_at_xy(p, PwrK_HEALCRTR, asx, asy, 0);
    const TbBool c_spd = can_cast_power_at_xy(p, PwrK_SPEEDCRTR, asx, asy, 0);
    const TbBool c_arm = can_cast_power_at_xy(p, PwrK_PROTECT, asx, asy, 0);
    const TbBool c_dis = can_cast_power_at_xy(p, PwrK_DISEASE, asx, asy, 0);
    const TbBool cast_ok = c_lgt && c_cav && c_cta && c_hea && c_spd && c_arm && c_dis;
    rt_check("spells", cast_ok, "lgt %d cav %d cta %d hea %d spd %d arm %d dis %d",
        (int)c_lgt, (int)c_cav, (int)c_cta, (int)c_hea, (int)c_spd, (int)c_arm, (int)c_dis);

    const TbBool imp_ok = can_cast_power_at_xy(p, PwrK_MKDIGGER, asx, asy, 0);
    rt_check("no_imp", !imp_ok, "Create Imp on allied land %d", (int)imp_ok);

    const TbBool build_ok = can_build_room_at_slab(p, RoK_LAIR, ax, ay) || can_build_room_at_slab_fast(p, RoK_LAIR, ax, ay);
    rt_check("no_build", !build_ok, "build room on allied land %d", (int)build_ok);

    const TbBool dig_ok = subtile_is_diggable_for_player(p, wsx, wsy, false);
    const TbBool task_ok = world_check_dig_task(p, wsx, wsy);
    const TbBool destroy_ok = can_cast_power_at_xy(p, PwrK_DESTRWALLS, wsx, wsy, 0);
    rt_check("no_dig", !dig_ok && !task_ok && !destroy_ok,
        "dig %d task %d destroy_walls %d", (int)dig_ok, (int)task_ok, (int)destroy_ok);

    struct Coord3d pos;
    pos.x.val = subtile_coord_center(asx);
    pos.y.val = subtile_coord_center(asy);
    pos.z.val = get_floor_height_at(&pos);
    struct Thing *acr = create_creature(&pos, (ThingModel)get_id(creature_desc, "ORC"), ally);
    if (thing_is_invalid(acr))
    {
        rt_check("ff_off", false, "failed to create allied creature");
        rt_check("buffs", false, "failed to create allied creature");
        rt_done();
        return;
    }
    const HitPoints hp0 = acr->health;
    const TbBool shoot_melee = thing_is_shootable(acr, p, hit_type_to_hit_targets(THit_CrtrsOnly));
    const TbBool shoot_spell = thing_is_shootable(acr, p, hit_type_to_hit_targets(THit_CrtrsOnlyNotOwn));
    const HitPoints direct_dmg = apply_damage_to_thing(acr, 100, p);
    const TbBool area_spare = world_truce_area_spares(acr, p);
    electricity_affecting_area(&pos, p, COORD_PER_STL * 3, 200);
    const TbBool disease_cast = can_cast_power_on_thing(p, acr, PwrK_DISEASE);
    const TbBool disease_spread = players_disease_can_infect_target_players_creatures(p, ally);
    const TbBool chicken_cast = can_cast_power_on_thing(p, acr, PwrK_CHICKEN);
    rt_check("ff_off", !world_friendly_fire() && !shoot_melee && !shoot_spell && direct_dmg == 0 &&
        area_spare && acr->health == hp0 && !disease_cast && !disease_spread && !chicken_cast,
        "ff %d melee %d spell %d dmg %ld hp %ld/%ld area %d dis %d/%d chk %d",
        (int)world_friendly_fire(), (int)shoot_melee, (int)shoot_spell, (long)direct_dmg,
        (long)acr->health, (long)hp0, (int)area_spare, (int)disease_cast, (int)disease_spread, (int)chicken_cast);

    /* Damage allied creature from an enemy so Heal has room to heal, then cast Heal, Speed, Armour. */
    apply_damage_to_thing(acr, hp0 / 2, PLAYER_GOOD);
    const HitPoints hurt_hp = acr->health;
    const TbBool can_buff = can_cast_power_on_thing(p, acr, PwrK_HEALCRTR) &&
        can_cast_power_on_thing(p, acr, PwrK_SPEEDCRTR) &&
        can_cast_power_on_thing(p, acr, PwrK_PROTECT);
    const TbResult r_heal = magic_use_power_on_thing(p, PwrK_HEALCRTR, 0, asx, asy, acr, PwMod_CastForFree);
    const TbResult r_speed = magic_use_power_on_thing(p, PwrK_SPEEDCRTR, 0, asx, asy, acr, PwMod_CastForFree);
    const TbResult r_armour = magic_use_power_on_thing(p, PwrK_PROTECT, 0, asx, asy, acr, PwMod_CastForFree);
    rt_check("buffs", can_buff && r_heal == Lb_SUCCESS && r_speed == Lb_SUCCESS && r_armour == Lb_SUCCESS &&
        creature_under_spell_effect(acr, CSAfF_Speed) && creature_under_spell_effect(acr, CSAfF_Armour) &&
        (creature_under_spell_effect(acr, CSAfF_Heal) || acr->health > hurt_hp),
        "can %d res %d/%d/%d hp %ld->%ld spd %d arm %d",
        (int)can_buff, (int)r_heal, (int)r_speed, (int)r_armour, (long)hurt_hp, (long)acr->health,
        (int)creature_under_spell_effect(acr, CSAfF_Speed), (int)creature_under_spell_effect(acr, CSAfF_Armour));

    /* Allied players see each other's Hand (cursor) light; non-allied players do not. */
    NetUserId test_user = -1;
    for (NetUserId u = 0; u < MAX_NET_USERS; u++)
    {
        if (game.user_states[u].player_id == PLAYER_NONE && game.user_states[u].cursor_light_idx == 0)
        {
            test_user = u;
            break;
        }
    }
    TbBool hl_ok = false;
    int hl_range = 0, hl_ally = 0, hl_enemy = 0;
    if (test_user >= 0)
    {
        struct UserState saved_u = game.user_states[test_user];
        struct InitLight il = {0};
        il.radius = 2560;
        il.intensity = 48;
        il.flags = 5;
        il.is_dynamic = 1;
        const long lidx = light_create_cursor_light(&il);
        if (lidx > 0)
        {
            const struct Light *lgt = &game.lish.lights[lidx];
            hl_range = (int)lgt->range;
            game.user_states[test_user].player_id = ally;
            game.user_states[test_user].cursor_light_idx = (short)lidx;
            hl_ally = light_cursor_visible_to_player(lgt, p) ? 1 : 0;
            set_ally_with_player(p, ally, false);
            set_ally_with_player(ally, p, false);
            hl_enemy = light_cursor_visible_to_player(lgt, p) ? 1 : 0;
            set_ally_with_player(p, ally, true);
            set_ally_with_player(ally, p, true);
            light_delete_light(lidx);
            hl_ok = (hl_range > 0) && (hl_ally == 1) && (hl_enemy == 0);
        }
        game.user_states[test_user] = saved_u;
    }
    rt_check("hand_light", hl_ok, "user %d range %d ally_vis %d enemy_vis %d",
        (int)test_user, hl_range, hl_ally, hl_enemy);

    rt_done();
}

/* Heart migration through a Dark Forest corridor (dirt path, short grass, tall grass, and solid obstacles). */
static void rt_migrateforest_server(void)
{
    static TbBool started = false;
    static GameTurn start_turn = 0;
    const PlayerNumber h = rt_human();
    if (h < 0 || game.play_gameturn < 220)
        return;
    const struct Thing *heart = get_player_soul_container(h);
    if (!thing_exists(heart))
        return;
    if (!started)
    {
        MapSlabCoord hx, hy;
        if (!rt_heart_slab(h, &hx, &hy))
            return;
        const MapSlabCoord tx = hx + 14, ty = hy;
        int paths = 0, short_g = 0, tall_g = 0, obsts = 0;
        /* Paint a 3-slab-wide Dark Forest corridor from the Heart to the new 5x5 home. */
        for (MapSlabCoord sx = hx + 2; sx <= tx - 3; sx++)
        {
            for (MapSlabCoord sy = hy - 1; sy <= hy + 1; sy++)
            {
                place_slab_type_on_map(SlbT_PATH, slab_subtile_center(sx), slab_subtile_center(sy), game.neutral_player_num, 0);
                *slab_ext_ptr(get_slab_number(sx, sy)) = 15;
                set_slab_explored(h, sx, sy);
                const int cov = forest_cover(sx, sy);
                if (cov == 0) paths++;
                else if (cov == 1) short_g++;
                else if (cov == 2) tall_g++;
                if (forest_obstacle_at(slab_subtile(sx, 0), slab_subtile(sy, 0)))
                    obsts++;
            }
        }
        /* Build the 5x5 claimed destination and a Portal beside it. */
        for (MapSlabCoord dy = -2; dy <= 2; dy++)
            for (MapSlabCoord dx = -2; dx <= 2; dx++)
            {
                place_slab_type_on_map(SlbT_CLAIMED, slab_subtile_center(tx + dx), slab_subtile_center(ty + dy), h, 0);
                set_slab_explored(h, tx + dx, ty + dy);
            }
        rt_book_room(h, tx, ty - 5, RoK_ENTRANCE, 3);
        for (MapSlabCoord dy = -5; dy <= -3; dy++)
            for (MapSlabCoord dx = -1; dx <= 1; dx++)
                set_slab_explored(h, tx + dx, ty + dy);
        /* Refresh navigation across the Dark Forest corridor so Ariadne sees the forest obstacles. */
        update_navigation_triangulation(slab_subtile(hx - 2, 0), slab_subtile(hy - 4, 0),
            slab_subtile(tx + 3, 2), slab_subtile(ty + 3, 2));
        /* Ensure at least 4 Imps at the Heart. */
        for (int i = 0; i < 4; i++)
            rt_make_one(h, "IMP", 1, (i & 1) ? 2 : -2, (i & 2) ? 2 : -2);
        rt_check("forest_built", (paths > 0 || short_g > 0 || tall_g > 0) && obsts > 0,
            "paths %d short %d tall %d obstacles %d", paths, short_g, tall_g, obsts);
        world_migrate_packet(h, 1, slab_subtile_center(tx), slab_subtile_center(ty));
        rt_check("started", world_migrate_state(h) == WMig_Going, "state %d", world_migrate_state(h));
        started = true;
        start_turn = game.play_gameturn;
        return;
    }
    if ((world_migrate_state(h) == WMig_None) && game.world_migration[h].moved)
    {
        rt_check("arrived", true, "arrived in %lu turns", (unsigned long)(game.play_gameturn - start_turn));
        rt_done();
        return;
    }
    if (game.play_gameturn > start_turn + 3000)
    {
        rt_check("arrived", false, "stuck at (%d,%d) state %d carriers %d",
            (int)heart->mappos.x.stl.num, (int)heart->mappos.y.stl.num,
            world_migrate_state(h), world_migrate_carriers(h));
        rt_done();
    }
}

static int rt_spwards_kill_heroes_in(int64_t x1, int64_t y1, int64_t x2, int64_t y2, PlayerNumber killer, int keep_n)
{
    int alive = 0, killed = 0;
    const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex i = list->index; i && ++guard <= THINGS_COUNT;)
    {
        struct Thing *t = thing_get(i);
        if (thing_is_invalid(t)) break;
        i = t->next_of_class;
        if (t->owner != PLAYER_GOOD || t->health <= 0 || creature_is_dying(t) || creature_is_being_unconscious(t))
            continue;
        int64_t wx, wy;
        world_slab_to_world(subtile_slab(t->mappos.x.stl.num), subtile_slab(t->mappos.y.stl.num), &wx, &wy);
        if (wx < x1 || wx > x2 || wy < y1 || wy > y2)
            continue;
        alive++;
        if (alive > keep_n)
        {
            kill_creature(t, INVALID_THING, killer, CrDed_NoUnconscious);
            killed++;
        }
    }
    return killed;
}

static struct Thing *rt_spwards_heart_at(int64_t wx, int64_t wy)
{
    MapSlabCoord hx, hy;
    if (!world_engine_slab(wx, wy, &hx, &hy))
        return INVALID_THING;
    struct Map *blk = get_map_block_at(slab_subtile_center(hx), slab_subtile_center(hy));
    int guard = 0;
    for (ThingIndex idx = map_block_invalid(blk) ? 0 : get_mapwho_thing_index(blk); idx && ++guard <= THINGS_COUNT;)
    {
        struct Thing *cand = thing_get(idx);
        if (thing_is_invalid(cand)) break;
        if (cand->class_id == TCls_Object && cand->owner == PLAYER_GOOD && thing_is_dungeon_heart(cand))
            return cand;
        idx = cand->next_on_mapblk;
    }
    return INVALID_THING;
}

static struct Thing *rt_cinder_target(int64_t wx, int64_t wy, TbBool door)
{
    MapSlabCoord x, y;
    if (!world_engine_slab(wx, wy, &x, &y))
        return INVALID_THING;
    if (door)
        return get_door_for_position(slab_subtile_center(x), slab_subtile_center(y));
    return get_object_at_subtile_of_model_and_owned_by(slab_subtile_center(x), slab_subtile_center(y),
        get_id(object_desc, "STATUE2"), PLAYER_GOOD);
}

static TbBool rt_eclipse_cloth(const struct Thing *door)
{
    for (int dx=-1; dx<=1; ++dx)
    {
        const struct Column *col=get_column_at(door->mappos.x.stl.num+dx,door->mappos.y.stl.num);
        const struct CubeConfigStats *cloth=get_cube_model_stats(col->cubes[4]);
        if (!cloth->ownershipGroup || cloth->owner!=get_player_color_idx(door->owner)) return false;
    }
    return true;
}

static int rt_eclipse_gate(int64_t x, int64_t y, int state)
{
    int count = 0, height = -1;
    for (int i=148;i<=151;++i)
    {
        struct Thing *door=rt_cinder_target(x+i,y,true);
        if (!thing_exists(door) || eclipse_door_bay(door)!=i-147 || door->model!=get_id(door_desc,"STEEL") ||
            door->owner!=PLAYER_GOOD || door->door.orientation || door->active_state!=state ||
            undead_sealed(door)!=(state==DorSt_Closed)) continue;
        if (!rt_eclipse_cloth(door)) continue;
        if (height<0) height=door->door.closing_counter;
        if (height!=door->door.closing_counter) continue;
        if (state==DorSt_Opening && (height<=0 || height>=768)) continue;
        if (state==DorSt_Open)
        {
            int clear=0;
            for (int dx=-1;dx<=1;++dx)
                clear+=get_floor_filled_subtiles_at(door->mappos.x.stl.num+dx,door->mappos.y.stl.num)==1;
            if (clear!=3 || height!=768) continue;
        }
        ++count;
    }
    return count;
}

static struct Thing *rt_lectern(int64_t x, int64_t y, int i, TbBool filled)
{
    MapSlabCoord sx,sy;
    if (!world_engine_slab(x+142+4*i,y+282+abs(i-2),&sx,&sy)) return INVALID_THING;
    char model[32];
    snprintf(model,sizeof(model),"%sLECTERN_%d",filled ? "FILLED_" : "",4+i);
    set_slab_explored(rt_human(),sx,sy);
    return get_object_at_subtile_of_model_and_owned_by(slab_subtile_center(sx),slab_subtile_center(sy),
        get_id(object_desc,model),-1);
}

static TbBool rt_key_hand(struct Thing *t)
{
    if (!thing_exists(t)) return false;
    const PlayerNumber p=rt_human();
    const MapSubtlCoord u=t->mappos.x.stl.num,v=t->mappos.y.stl.num;
    set_slab_explored(p,subtile_slab(u),subtile_slab(v));
    return can_thing_be_picked_up_by_player(t,p) && use_power_hand(p,u,v,t->index)==Lb_SUCCESS;
}

static void rt_slot_all(int64_t x,int64_t y)
{
    for (int i=0;i<5;++i)
    {
        world_seek_grant(rt_human(),4+i);
        rt_key_hand(rt_lectern(x,y,i,false));
    }
}

/* Claim from a single foothold, across the raised bays and into the citadel. */
static void rt_eclipse_passage_server(void)
{
    const GameTurn t=game.play_gameturn;
    const PlayerNumber p=rt_human();
    if (p<0 || t<40 || t%4) return;
    const char *name="Citadel_of_the_Last_Eclipse";
    int64_t x,y;
    if (!world_setpiece_hero_ward_info(name,&x,&y,NULL,NULL,NULL,NULL))
    {
        rt_check("closed",false,"missing Eclipse");
        rt_done();
        return;
    }
    world_load_chunks_round_world(x+150,y+258,2);
    /* Joining reinitialises the player's exploration. Wait until after
     * that handoff before revealing the approach for the Imp. */
    static GameTurn start=0;
    if (t<120 || builtin_server_owner_user()<0) return;
    if (!start) start=t;
    const GameTurn elapsed=t-start;
    MapSlabCoord a,b,c,d;
    if (!world_engine_slab(x+148,y+278,&a,&b) || !world_engine_slab(x+150,y+238,&c,&d))
    {
        rt_check("closed",false,"missing entrance");
        rt_done();
        return;
    }
    const MapSubtlCoord u=slab_subtile_center(c), v=slab_subtile_center(d);
    if (elapsed==0)
    {
        struct Thing *door=get_door_for_position(u,v);
        rt_check("route",thing_exists(door) && undead_sealed(door) && (door->flags&TAF_ShSealed) &&
            navmap_colour_at(u,v)==NAVMAP_FLOORHEIGHT_MAX,"sealed route colour %d",(int)navmap_colour_at(u,v));
        rt_slab(p,a,b+1,SlbT_CLAIMED);
        for (int i=0;i<4;++i) set_slab_explored(p,a+i,b);
        rt_check("closed",rt_eclipse_gate(x,y+278,DorSt_Closed)==4 && !player_can_claim_slab(p,a,b),
            "the closed entrance rejects a claim");
        rt_slot_all(x,y);
    }
    if (elapsed==24)
        rt_check("lifting",rt_eclipse_gate(x,y+278,DorSt_Opening)==4 && !player_can_claim_slab(p,a,b),
            "the moving leaf still blocks the floor");
    if (elapsed==68)
    {
        struct Coord3d pos;
        set_coords_to_slab_center(&pos,a,b+1);
        struct Thing *imp=create_creature(&pos,get_id(creature_desc,"IMP"),p);
        rt_check("job",thing_exists(imp) && check_out_unconverted_spiral(imp,1) &&
            imp->continue_state==CrSt_ImpArrivesAtConvertDungeon &&
            subtile_slab(creature_control_get_from_thing(imp)->moveto_pos.y.stl.num)==b,
            "Imp selected a conversion job from the approach");
        int taken=0;
        struct InstanceInfo *strike=creature_instance_info_get(CrInst_DESTROY_AREA);
        for (int i=0;i<4 && thing_exists(imp);++i)
        {
            set_coords_to_slab_center(&pos,a+i,b);
            if (!creature_can_navigate_to(imp,&pos,NavRtF_Default)) break;
            move_thing_in_map(imp,&pos);
            for (int k=0;k<64 && check_place_to_convert_excluding(imp,a+i,b);++k)
                creature_instances_func_list[strike->func_idx](imp,strike->func_params);
            struct Thing *bay=get_door_for_position(slab_subtile_center(a+i),slab_subtile_center(b));
            if (thing_exists(bay) && eclipse_door_bay(bay)==i+1 && bay->owner==p &&
                slabmap_owner(get_slabmap_block(a+i,b))==p && rt_eclipse_cloth(bay) &&
                !thing_is_sellable_door(bay) && door_will_open_for_thing(bay,imp)) ++taken;
        }
        set_slab_explored(p,a+3,b-1);
        rt_check("claimed",taken==4 && player_can_claim_slab(p,a+3,b-1),"claimed bays %d, far slab kind %d",taken,get_slabmap_block(a+3,b-1)->kind);
        world_setpiece_hero_finish_remaining(name);
    }
    if (elapsed==88)
    {
        rt_check("released",!thing_exists(get_door_for_position(u,v)) && navmap_colour_at(u,v)!=NAVMAP_FLOORHEIGHT_MAX,
            "released route colour %d",(int)navmap_colour_at(u,v));
        rt_done();
    }
}

/* Exercise the played entrance through the normal combat and gate paths. */
static void rt_spassault_server(void)
{
    if (game.play_gameturn<240 || builtin_server_owner_user()<0) return;
    int64_t x,y;
    const TbBool site=world_setpiece_hero_ward_info("Citadel_of_the_Last_Eclipse",&x,&y,NULL,NULL,NULL,NULL);
    rt_check("entry",site && world_seek_keys(PLAYER0)==31 && !world_seek_slots() && rt_eclipse_gate(x,y+278,DorSt_Closed)==4,
        "site %d keys %u",site,(unsigned)world_seek_keys(PLAYER0));
    int team=0, safe=0, imps=0;
    struct Thing *enemy=INVALID_THING;
    for (ThingIndex i=get_list_for_thing_class(TCls_Creature)->index;i;)
    {
        struct Thing *c=thing_get(i);
        if (thing_is_invalid(c)) break;
        i=c->next_of_class;
        if (c->owner==PLAYER_GOOD && c->health>0 && !(c->flags&TAF_ShSealed)) enemy=c;
        if (c->owner!=PLAYER0) continue;
        ++team;
        if (c->model==get_id(creature_desc,"IMP")) ++imps;
        const HitPoints before=c->health;
        apply_damage_to_thing(c,100000,PLAYER_GOOD);
        if (c->health!=before) continue;
        kill_creature(c,INVALID_THING,PLAYER_GOOD,CrDed_NoUnconscious);
        if (thing_exists(c) && c->class_id==TCls_Creature && c->health>0) ++safe;
    }
    rt_check("squad",team==21 && imps==5 && safe==team,"team %d imps %d protected %d",team,imps,safe);
    rt_check("enemy",thing_exists(enemy) && apply_damage_to_thing(enemy,100,PLAYER0)>0,"ordinary defender takes damage");
    rt_done();
}

/* Move the test Hand over the elevated socket. Use real mouse packets from
 * the joined client, including the final shield transition on the server. */
static void rt_keys_client(void)
{
    static GameTurn down,aim;
    static int last=-1;
    static struct TbPoint none;
    const GameTurn t=game.play_gameturn;
    if (down)
    {
        if (t>=down+3) { mouseControl(MActn_LBUTTONUP,&none); down=0; }
        return;
    }
    if (t<155) return;
    const int mask=world_seek_keys(my_player_number);
    if (!mask) return;
    static const int order[]={2,1,3,0,4};
    for (int i=0;i<5;++i)
    {
        if (!(mask & (1<<order[i]))) continue;
        char name[20];
        snprintf(name,sizeof(name),"LECTERN_%d",4+order[i]);
        const int id=get_id(object_desc,name);
        const struct StructureList *list=get_list_for_thing_class(TCls_Object);
        for (ThingIndex k=list->index;k;)
        {
            struct Thing *o=thing_get(k);
            if (thing_is_invalid(o)) break;
            k=o->next_of_class;
            if (o->model!=id) continue;
            struct Coord3d pos=o->mappos;
            pos.z.val+=COORD_PER_STL;
            int32_t x,y;
            if (!map_to_screen(&pos,&x,&y)) return;
            LbMouseSetPositionInitial(x/max(1,pixel_size),y/max(1,pixel_size));
            if (last!=i) { last=i; aim=t; }
            if (t>=aim+8 && local_state.local_thing_under_hand==o->index)
            {
                SYNCLOG("Key test hover %s at %d,%d held %d",name,x,y,mask);
                mouseControl(MActn_LBUTTONDOWN,&none);
                down=t;
                aim=t+16;
            }
            return;
        }
        return;
    }
}

static void rt_keys_server(void)
{
    if (game.play_gameturn<150 || builtin_server_owner_user()<0) return;
    int64_t x,y;
    const TbBool site=world_setpiece_hero_ward_info("Citadel_of_the_Last_Eclipse",&x,&y,NULL,NULL,NULL,NULL);
    const TbBool open=site && rt_eclipse_gate(x,y+278,DorSt_Open)==4;
    if (!open && game.play_gameturn<1200) return;
    rt_check("clicks",world_seek_slots()==31 && !world_seek_keys(PLAYER0),"held %d slots %d",world_seek_keys(PLAYER0),world_seek_slots());
    rt_check("lift",open,"all four bays raised %d",open);
    rt_done();
}

static void rt_lion_server(void)
{
    const GameTurn t=game.play_gameturn;
    const int user=builtin_server_owner_user();
    const PlayerNumber p=rt_human();
    int64_t x,y;
    if (user<0 || p<0 || t<48) return;
    if (!world_setpiece_hero_ward_info("Citadel_of_the_Last_Eclipse",&x,&y,NULL,NULL,NULL,NULL))
    {
        rt_check("room",false,"missing eclipse");
        rt_done();
        return;
    }
    if (!(t%4)) world_load_chunks_round_world(x+150,y+28,1);
    if (t<120) return;
    struct Thing *king=INVALID_THING, *guard=INVALID_THING;
    int guards=0, waves=0, west=0;
    const struct StructureList *list=get_list_for_thing_class(TCls_Creature);
    for (ThingIndex id=list->index;id;)
    {
        struct Thing *c=thing_get(id);
        if (thing_is_invalid(c)) break;
        id=c->next_of_class;
        if (world_lion_stage(c)) king=c;
        else if (world_lion_knight(c) && (c->flags & TAF_ShCaptain)) { guard=c; ++guards; }
        else if (c->owner==PLAYER_GOOD && c->creation_turn>=240)
        {
            int64_t a,b;
            world_slab_to_world(subtile_slab(c->mappos.x.stl.num),subtile_slab(c->mappos.y.stl.num),&a,&b);
            if (a>=x+108 && a<=x+192 && b>=y+7 && b<=y+57)
            {
                /* Wild Fire Trolls can enter this room independently. */
                if (c->model==get_id(creature_desc,"KNIGHT") || c->model==get_id(creature_desc,"ARCHER") ||
                    c->model==get_id(creature_desc,"WIZARD") || c->model==get_id(creature_desc,"MONK"))
                {
                    ++waves;
                    if (a<x+150) ++west;
                }
            }
        }
    }
    const int stage=world_lion_stage(king);
    static GameTurn broken,exhausted,fallen;
    static ThingIndex fighter;
    if (t==160)
    {
        int portals=0;
        for (int side=0;side<2;++side)
        {
            MapSlabCoord sx,sy;
            if (world_engine_slab(x+(side ? 165 : 135),y+28,&sx,&sy) &&
                thing_exists(get_object_at_subtile_of_model_and_owned_by(slab_subtile_center(sx),slab_subtile_center(sy),
                    get_id(object_desc,"HERO_GATE"),PLAYER_GOOD))) ++portals;
        }
        rt_check("room",stage==LionWaiting && guards==2 && portals==2 &&
            king->sprite_size==game.conf.crtr_conf.sprite_size*350/100,
            "stage %d guards %d portals %d",stage,guards,portals);
    }
    if (!stage)
    {
        if (t<160) return;
        static GameTurn finish;
        static Uint64 started;
        static int32_t body_x,body_y;
        if (!finish) {
            finish=t;
            started=SDL_GetTicks();
            body_x=game.lion_x; body_y=game.lion_y;
            rt_check("victory",fallen && t-fallen==(30*turns_per_second+11)/12,"death lasts %ld turns",(long)(t-fallen));
            rt_check("devas",get_anim_id_("DEVAP_IDLE")>0 && get_anim_id_("DEVAP_MOVE")>0 &&
                get_anim_id_("DEVA_IDLE")>0 && get_anim_id_("DEVA_MOVE")>0 && get_anim_id_("HK_FALLEN")>0,
                "both flying actors and the body loaded");
            rt_check("curtain",game.lion_scene && game.lion_rift && body_x && body_y,
                "death turn %ld at %ld,%ld",(long)t,(long)body_x,(long)body_y);
            return;
        }
        if (t==finish+1) {
            const Uint64 elapsed=SDL_GetTicks()-started;
            rt_check("time_stop",!game.lion_scene && elapsed>=LION_END_MS-100,
                "first live turn %ld after %lu ms",(long)t,(unsigned long)elapsed);
        }
        if (t==finish+2) {
            const size_t bytes=world_setpiece_scripts_save_size();
            uint8_t *buf=malloc(bytes);
            if (buf) world_setpiece_scripts_save(buf);
            game.lion_x=game.lion_y=game.lion_rift=0;
            const TbBool loaded=buf && world_setpiece_scripts_load(buf,bytes);
            free(buf);
            rt_check("rift_load",loaded && game.lion_rift && !game.lion_scene &&
                game.lion_x==body_x && game.lion_y==body_y,"SPS1 restores only the wedged portal");
        }
        if (t<finish+10) return;
        rt_check("rift",!game.lion_scene && game.lion_rift && game.lion_x==body_x && game.lion_y==body_y,
            "portal still at %ld,%ld after play resumed",(long)body_x,(long)body_y);
        rt_done();
        return;
    }
    struct CreatureControl *cc=creature_control_get_from_thing(king);
    const int a=king->mappos.x.stl.num,b=king->mappos.y.stl.num;
    if (!(t%4))
    {
        reveal_map_rect(p,a-65,a+65,b-55,b+55);
        struct UserState *u=get_user_state(user);
        u->dungeon_camera.x=king->mappos.x.val+2*COORD_PER_SLB;
        u->dungeon_camera.y=king->mappos.y.val+(t<180 ? 4 : -1)*COORD_PER_SLB;
        u->dungeon_camera.zoom[false]=t<180 ? 1550 : 4150;
        if (t==140 || t==180) user_camera_jump(user,CJmp_Pose);
    }
    if (t==160 || t==200)
    {
        if (t==200) rt_check("one",stage==LionWaiting && guards==1,"stage %d left %d",stage,guards);
        else rt_check("immune",(king->flags & TAF_ShSealed) && !apply_damage_to_thing(king,1000,p),"hp %ld",(long)king->health);
        if (guards) kill_creature(guard,INVALID_THING,p,CrDed_NoEffects);
    }
    if (t==212)
    {
        rt_check("holy",stage==LionHoly && !cc->instance_id && king->anim_sprite==get_td_animation_sprite(get_anim_id_("HK_HOLYLIGHT")),
            "stage %d frame %d",stage,king->current_frame);
        struct Coord3d pos=king->mappos;
        pos.y.val+=COORD_PER_SLB;
        struct Thing *c=create_creature(&pos,get_id(creature_desc,"TROLL"),p);
        if (thing_exists(c))
        {
            fighter=c->index;
            creature_control_get_from_thing(c)->max_health=c->health=1000000;
        }
    }
    if (t==252)
    {
        rt_check("plate",stage==LionPlate && !(king->flags & TAF_ShSealed) && cc->combat_flags,
            "stage %d combat %d hp %ld",stage,cc->combat_flags,(long)king->health);
        king->health=(int64_t)cc->max_health*70/100;
    }
    if (t==272)
    {
        rt_check("wave",waves==8 && west==4,"west %d east %d",west,waves-west);
        king->health=(int64_t)cc->max_health*40/100;
    }
    if (t==282)
    {
        rt_check("second",waves==16 && west==8,"west %d east %d",west,waves-west);
        king->health=(int64_t)cc->max_health/10;
    }
    if (t==288 || t==440)
    {
        king->health=1;
        apply_damage_to_thing(king,100000,p);
        if (t==288)
        {
            broken=t;
            struct Thing *c=thing_get(fighter);
            if (thing_exists(c))
            {
                struct Coord3d pos=c->mappos;
                pos.x.val+=2*COORD_PER_STL;
                create_creature(&pos,get_id(creature_desc,"GIANT"),PLAYER_GOOD);
            }
        }
        else exhausted=t;
    }
    if (t==310 || t==460)
    {
        struct Thing *c=thing_get(fighter);
        const TbBool released=thing_exists(c) && creature_control_get_from_thing(c)->combat.battle_enemy_idx!=king->index;
        const TbBool paused=released && !cc->combat_flags && !apply_damage_to_thing(king,1000,p);
        if (t==310)
            rt_check("break",paused && stage==LionBreak && waves==24 && king->anim_sprite==get_td_animation_sprite(get_anim_id_("HK_SUNDERING")),
                "stage %d heroes %d released %d combat %d",stage,waves,released,cc->combat_flags);
        else
            rt_check("spent",paused && stage==LionExhausted && king->anim_sprite==get_td_animation_sprite(get_anim_id_("HK_EXHAUSTION")),
                "stage %d released %d combat %d",stage,released,cc->combat_flags);
    }
    if (t==318)
    {
        const size_t bytes=world_setpiece_scripts_save_size();
        uint8_t *buf=malloc(bytes);
        if (buf) world_setpiece_scripts_save(buf);
        const TbBool loaded=buf && world_setpiece_scripts_load(buf,bytes);
        free(buf);
        king->flags&=~TAF_ShSealed;
        world_lion_restore(king);
        rt_check("restore",loaded && (king->flags & TAF_ShSealed) && king->current_frame==20,
            "frame %d hp %ld",king->current_frame,(long)king->health);
    }
    if (t==340)
    {
        struct Thing *c=thing_get(fighter);
        struct Thing *target=thing_exists(c) ? thing_get(creature_control_get_from_thing(c)->combat.battle_enemy_idx) : INVALID_THING;
        rt_check("retarget",thing_exists(target) && target!=king && target->owner==PLAYER_GOOD,
            "enemy %d",thing_exists(target) ? (int)target->index : 0);
    }
    if (stage==LionTunic && broken)
    {
        rt_check("tunic",t-broken==3*turns_per_second && king->health==cc->max_health && !(king->flags & TAF_ShSealed),
            "break %ld hp %ld/%ld",(long)(t-broken),(long)king->health,(long)cc->max_health);
        broken=0;
    }
    if (t==380) king->health=(int64_t)cc->max_health/10;
    if (t==406) rt_check("burst",stage==LionTunic && waves==48,"heroes %d stage %d",waves,stage);
    if (stage==LionDeath && !fallen)
    {
        fallen=t;
        rt_check("fall",t-exhausted==3*turns_per_second && king->anim_sprite==get_td_animation_sprite(get_anim_id_("HK_KNIGHTDEATH")),
            "exhaustion %ld turns",(long)(t-exhausted));
    }
    if (t>=630) { rt_check("victory",false,"stuck in stage %d",stage); rt_done(); }
}

/* Inspect the player-facing door columns, including the four owner marks,
 * with the same camera cue and streamed pages as the Blackglass fixture. */
static void rt_eclipseview_server(void)
{
    int64_t x,y;
    const int user=builtin_server_owner_user();
    const GameTurn t=game.play_gameturn;
    if (user<0 || rt_human()<0 || t<48 || t%4) return;
    if (!world_setpiece_hero_ward_info("Citadel_of_the_Last_Eclipse",&x,&y,NULL,NULL,NULL,NULL))
    {
        rt_check("sealed",false,"missing eclipse");
        rt_done();
        return;
    }
    /* Eight single doors, including both branches of the same ward.
     * Inspect the single doors after the two multi-bay gates. */
    static const int seals[][2] = {
        {150,238},{150,174},{150,128},{51,208},{252,206},{52,104},{253,93},{46,78}
    };
    const TbBool single=t>=500;
    const int row=single ? 238 : t>=340 ? 58 : 278;
    world_load_chunks_round_world(x+150,y+row,1);
    if (single)
        for (size_t i=1; i<sizeof(seals)/sizeof(seals[0]); ++i)
            world_load_chunks_round_world(x+seals[i][0],y+seals[i][1],1);
    struct Thing *door=rt_cinder_target(x+(single ? 150 : 149),y+row,true);
    if (!thing_exists(door))
    {
        if (t>=216)
        {
            rt_check("sealed",false,"missing gate at %d",row);
            rt_done();
        }
        return;
    }
    const int a=door->mappos.x.stl.num, b=door->mappos.y.stl.num;
    reveal_map_rect(rt_human(),a-42,a+42,b-36,b+36);
    struct UserState *u=get_user_state(user);
    u->dungeon_camera.x=door->mappos.x.val+(single ? 0 : COORD_PER_SLB/2);
    u->dungeon_camera.y=door->mappos.y.val-COORD_PER_SLB/2;
    u->dungeon_camera.zoom[false]=single ? 5700 : 8500;
    /* Re-centre once the client has streamed the inner corridor. */
    if (t==140 || t==340 || t==500 || t==540 || t==580)
        user_camera_jump(user,CJmp_Pose);
    if (t==216)
    {
        rt_check("sealed",rt_eclipse_gate(x,y+278,DorSt_Closed)==4,"four shielded bays");
        rt_slot_all(x,y);
    }
    if (t==308) rt_check("raised",rt_eclipse_gate(x,y+278,DorSt_Open)==4,"clear passage");
    if (t==440)
    {
        rt_check("north",rt_eclipse_gate(x,y+58,DorSt_Closed)==4,"independent northern seal");
        /* Repaint the test gate for the local Keeper after checking the actual
         * white gate. A fixed white lintel would pass the other assertions. */
        int coloured=0;
        for (int i=148;i<=151;++i)
        {
            struct Thing *bay=rt_cinder_target(x+i,y+58,true);
            if (!thing_exists(bay)) continue;
            bay->owner=rt_human();
            place_animating_slab_type_on_map(get_door_model_stats(bay->model)->slbkind[0],0,
                bay->mappos.x.stl.num,bay->mappos.y.stl.num,bay->owner);
            set_eclipse_door_step(bay,0);
            if (rt_eclipse_cloth(bay)) ++coloured;
        }
        rt_check("colour",coloured==4,"Keeper drapes %d",coloured);
    }
    if (t==640)
    {
        int shielded=0;
        for (size_t i=0; i<sizeof(seals)/sizeof(seals[0]); ++i)
        {
            struct Thing *target=rt_cinder_target(x+seals[i][0],y+seals[i][1],true);
            if (thing_exists(target) && undead_sealed(target) && (target->flags & TAF_ShSealed) &&
                apply_damage_to_thing(target,500,rt_human())==0)
                ++shielded;
            else
                SYNCLOG("Missing objective shield at %d,%d",seals[i][0],seals[i][1]);
        }
        rt_check("shields",shielded==8,"shielded single doors %d/8",shielded);
        rt_done();
    }
}

static void rt_eclipse_server(void)
{
    static int64_t x,y;
    static int waves;
    const char *name="Citadel_of_the_Last_Eclipse";
    const GameTurn t=game.play_gameturn;
    const PlayerNumber h=rt_human();
    if (h<0 || t<40 || t%8) return;
    if (t==40)
    {
        int w=0,d=0,n=0,s=0;
        const TbBool found=world_setpiece_hero_ward_info(name,&x,&y,&w,&d,&n,&s);
        rt_check("site",found && w==300 && d==300 && n==12 && s==16 &&
            world_circle_at_world(x+150,y+150)==9,"found %d %dx%d goals %d seals %d",found,w,d,n,s);
        if (!found) { rt_done(); return; }
    }
    if (t<=136) world_load_chunks_round_world(x+150,y+283,2);
    if (t<=112)
    {
        world_load_chunks_round_world(x+97,y+254,1);
        world_load_chunks_round_world(x+19,y+252,1);
        world_load_chunks_round_world(x+205,y+220,2);
        world_load_chunks_round_world(x+34,y+86,2);
    }
    if (t==56)
    {
        world_seek_grant(h,6);
        struct Thing *wrong=rt_lectern(x,y,0,false);
        rt_check("wrong",thing_exists(wrong) && !rt_key_hand(wrong) && world_seek_keys(h)==4 && !world_seek_slots(),
            "wrong socket, held %d",world_seek_keys(h));
        for (int i=4;i<=8;++i) world_seek_grant(h,i);
        int n=0;
        for (int i=3;i>=0;--i)
            if (rt_key_hand(rt_lectern(x,y,i,false))) ++n;
        const size_t len=world_seek_size();
        uint8_t *buf=malloc(len);
        world_seek_save(buf);
        world_seek_reset();
        const TbBool restored=world_seek_load(buf,len);
        free(buf);
        rt_check("sockets",restored && n==4 && world_seek_slots()==15 && world_seek_keys(h)==16 &&
            !rt_key_hand(rt_lectern(x,y,1,true)), "inserted %d saved slots %d held %d",n,world_seek_slots(),world_seek_keys(h));
        struct Thing *ward=rt_cinder_target(x+19,y+252,false);
        MapSlabCoord sx,sy;
        rt_check("wall",thing_exists(ward) && world_engine_slab(x+97,y+258,&sx,&sy) &&
            get_slabmap_block(sx,sy)->health==ARCHIVE_WALL_HEALTH,"remote ward %d",thing_exists(ward));
        if (thing_exists(ward)) apply_damage_to_thing(ward,10000,h);
    }
    if (t==72)
    {
        int stone=0,black=0,jail=0;
        const struct StructureList *list=get_list_for_thing_class(TCls_Creature);
        for (ThingIndex id=list->index; id;)
        {
            const struct Thing *c=thing_get(id);
            if (thing_is_invalid(c)) break;
            id=c->next_of_class;
            if (is_earth_elemental(c) && (c->flags & TAF_ShCaptain)) ++stone;
            if (undead_keeper(c->owner)) ++black;
            if (c->model==get_id(creature_desc,"DARK_MISTRESS") && players_are_enemies(c->owner,h) &&
                players_are_enemies(c->owner,PLAYER_GOOD)) ++jail;
        }
        rt_check("court",stone==2 && rt_eclipse_gate(x,y+278,DorSt_Closed)==4,"stone %d doors %d",stone,rt_eclipse_gate(x,y+278,DorSt_Closed));
        struct Thing *west=rt_cinder_target(x+188,y+216,true);
        struct Thing *east=rt_cinder_target(x+218,y+204,true);
        rt_check("pens",thing_exists(west) && thing_exists(east) && west->door.is_locked && east->door.is_locked &&
            !undead_sealed(west) && !undead_sealed(east),
            "doors %d and %d",thing_exists(west),thing_exists(east));
        rt_check("factions",black && jail,"black %d enemy %d",black,jail);
        rt_check("fifth",rt_key_hand(rt_lectern(x,y,4,false)) && world_seek_slots()==31 && !world_seek_keys(h),
            "last socket");
    }
    if (t==104)
    {
        int freed=0;
        const struct StructureList *list=get_list_for_thing_class(TCls_Creature);
        for (ThingIndex id=list->index; id;)
        {
            struct Thing *c=thing_get(id);
            if (thing_is_invalid(c)) break;
            id=c->next_of_class;
            if (world_sh_freed(c) && c->owner==game.neutral_player_num &&
                creature_control_get_from_thing(c)->exp_level>=99) ++freed;
        }
        MapSlabCoord sx,sy;
        struct Thing *altar=rt_cinder_target(x+34,y+111,false);
        rt_check("altar",thing_exists(altar) && altar->health>0,"altar %d",thing_exists(altar));
        rt_check("rescue",freed==2 && world_engine_slab(x+97,y+258,&sx,&sy) &&
            get_slabmap_block(sx,sy)->kind==SlbT_CLAIMED,"neutral %d",freed);
        int keys=0;
        for (int i=0; i<5; ++i)
            if (thing_exists(rt_lectern(x,y,i,true)) && !thing_exists(rt_lectern(x,y,i,false))) ++keys;
        rt_check("keys",keys==5,"pedestals lit %d",keys);
        rt_check("entry_lift",rt_eclipse_gate(x,y+278,DorSt_Opening)==4,"lifting bays %d",rt_eclipse_gate(x,y+278,DorSt_Opening));
    }
    if (t<112) return;
    world_load_chunks_round_world(x+270,y+93,2);
    world_load_chunks_round_world(x+150,y+58,1);
    if (t<=192)
    {
        world_load_chunks_round_world(x+31,y+197,2);
        world_load_chunks_round_world(x+270,y+206,2);
        world_load_chunks_round_world(x+69,y+209,2);
    }
    if (t==136)
    {
        rt_check("entry",rt_eclipse_gate(x,y+278,DorSt_Open)==4,"clear bays %d",rt_eclipse_gate(x,y+278,DorSt_Open));
        int bosses=0;
        const struct StructureList *list=get_list_for_thing_class(TCls_Creature);
        for (ThingIndex id=list->index; id;)
        {
            struct Thing *c=thing_get(id);
            if (thing_is_invalid(c)) break;
            id=c->next_of_class;
            if (!world_lion_stage(c) && world_setpiece_is_boss(c) && world_boss_no_fear(c) && world_boss_immune_flags(c) &&
                c->sprite_size==game.conf.crtr_conf.sprite_size*350/100) ++bosses;
        }
        rt_check("trials",bosses==3 && rt_eclipse_gate(x,y+58,DorSt_Closed)==4,"bosses %d doors %d",bosses,rt_eclipse_gate(x,y+58,DorSt_Closed));
        struct Thing *ward=rt_cinder_target(x+69,y+209,false);
        rt_check("guarded",thing_exists(ward) && (ward->flags & TAF_ShSealed),"ward %d",thing_exists(ward));
        rt_spwards_kill_heroes_in(x+58,y+199,x+80,y+220,h,0);
        waves=world_setpiece_script_party_spawns();
        MapSlabCoord sx,sy;
        if (world_engine_slab(x+254,y+93,&sx,&sy))
        {
            struct Coord3d pos={0};
            pos.x.val=subtile_coord_center(slab_subtile_center(sx));
            pos.y.val=subtile_coord_center(slab_subtile_center(sy));
            pos.z.val=get_floor_height_at(&pos);
            create_creature(&pos,get_id(creature_desc,"ORC"),h);
        }
    }
    if (t==160)
    {
        struct Thing *ward=rt_cinder_target(x+69,y+209,false);
        rt_check("exposed",thing_exists(ward) && !(ward->flags & TAF_ShSealed),"ward %d",thing_exists(ward));
        int strong=0;
        const struct StructureList *list=get_list_for_thing_class(TCls_Creature);
        for (ThingIndex id=list->index; id;)
        {
            const struct Thing *c=thing_get(id);
            if (thing_is_invalid(c)) break;
            id=c->next_of_class;
            if (c->owner==PLAYER_GOOD && c->creation_turn>=136 && creature_control_get_from_thing(c)->exp_level>=99)
                ++strong;
        }
        rt_check("level",strong>=8,"circle strength %d",strong);
        rt_check("portals",world_setpiece_script_party_spawns()==waves+2,"waves %d",world_setpiece_script_party_spawns()-waves);
        rt_spwards_kill_heroes_in(x+16,y+181,x+47,y+215,h,0);
        rt_spwards_kill_heroes_in(x+254,y+190,x+286,y+222,h,0);
        const size_t bytes=world_setpiece_scripts_save_size();
        uint8_t *buf=bytes ? malloc(bytes) : NULL;
        if (buf) world_setpiece_scripts_save(buf);
        rt_check("saved",buf && world_setpiece_scripts_load(buf,bytes),"script bytes %llu",(unsigned long long)bytes);
        free(buf);
    }
    if (t==760)
    {
        rt_check("repeat",world_setpiece_script_party_spawns()==waves+4,"parties %d",world_setpiece_script_party_spawns()-waves);
        struct Thing *rack=rt_cinder_target(x+270,y+89,false);
        if (thing_exists(rack)) apply_damage_to_thing(rack,10000,h);
    }
    if (t==1360)
    {
        rt_check("silent",world_setpiece_script_party_spawns()==waves+4,"parties %d",world_setpiece_script_party_spawns()-waves);
        world_setpiece_hero_finish_remaining(name);
    }
    if (t==1384)
    {
        rt_check("last",rt_eclipse_gate(x,y+58,DorSt_Closed)==4,"doors %d",rt_eclipse_gate(x,y+58,DorSt_Closed));
        rt_spwards_kill_heroes_in(x+255,y+77,x+286,y+110,h,0);
    }
    if (t==1408)
    {
        rt_check("arena_lift",rt_eclipse_gate(x,y+58,DorSt_Opening)==4,"lifting bays %d",rt_eclipse_gate(x,y+58,DorSt_Opening));
    }
    if (t==1456)
    {
        rt_check("arena",rt_eclipse_gate(x,y+58,DorSt_Open)==4,"clear bays %d",rt_eclipse_gate(x,y+58,DorSt_Open));
        rt_done();
    }
}

/* Camera fixture for the room indicator, isolated from the generation test. */
static void rt_seekview_server(void)
{
    const PlayerNumber h=rt_human();
    MapSlabCoord x,y;
    if (h<0 || game.play_gameturn<38 || !rt_heart_slab(h,&x,&y)) return;
    x+=8;
    if (game.play_gameturn==38)
    {
        rt_book_room(h,x-2,y-2,RoK_SCAVENGER,5);
        reveal_map_area(h,slab_subtile(x-4,0),slab_subtile(x+4,2),slab_subtile(y-4,0),slab_subtile(y+4,2));
        rt_make_one(h,"ARCANALOTH",6,8*3,0);
    }
    struct Room *r=slab_room_get(x,y);
    if (room_is_invalid(r)) return;
    r->bearing.progress=game.play_gameturn<210 ? 6200 : 10000;
    r->bearing.dx=28000;
    r->bearing.dy=-17020;
    r->bearing.circle=4;
    if (game.play_gameturn==380)
    {
        int n=0;
        for (int i=-7;i<=7;i++) for (int j=-7;j<=7;j++)
            n+=thing_exists(get_object_at_subtile_of_model_and_owned_by(r->central_stl_x+i,r->central_stl_y+j,ObjMdl_ScavangeEye,-1));
        rt_check("eyes",n>0,"eyes %d",n);
        rt_done();
    }
}

static void rt_seekview_client(void)
{
    const struct Dungeon *d=get_dungeon(my_player_number);
    if (dungeon_invalid(d) || !d->room_list_start[RoK_SCAVENGER]) return;
    struct Room *r=room_get(d->room_list_start[RoK_SCAVENGER]);
    if (room_is_invalid(r)) return;
    static int phase;
    const int stage=r->bearing.progress==10000 ? 2 : 1;
    if (game.play_gameturn>=125 && stage!=phase)
    {
        phase=stage;
        SYNCLOG("Viewing research progress %d",r->bearing.progress);
        world_seek_test_view(r->index);
    }
}

/* Exercise the shared-world bearing with the actual carrier and a second
 * observer. Keep this simulation within one turn, restoring the Heart. */
static void rt_seek_carrier(PlayerNumber p, struct Room *r)
{
    struct Thing *heart=find_players_dungeon_heart(p);
    if (!thing_exists(heart)) { rt_check("carrier",false,"no Heart"); return; }
    struct Room observer=*r;
    observer.owner=p==PLAYER0 ? 1 : PLAYER0;
    const struct Coord3d home=heart->mappos;
    struct Coord3d away=home;
    away.x.val=subtile_coord_center(r->central_stl_x+3);
    away.y.val=subtile_coord_center(r->central_stl_y);
    move_thing_in_map(heart,&away);
    world_seek_track(&observer);
    const TbBool native=observer.bearing.tracking && observer.bearing.dx==32767 && !observer.bearing.dy;
    world_seek_track(r);
    const TbBool own=!r->bearing.tracking && !r->bearing.dx && !r->bearing.dy;
    move_thing_in_map(heart,&home);
    world_seek_track(&observer);
    const TbBool left=!observer.bearing.tracking && !observer.bearing.dx && !observer.bearing.dy;
    observer.central_stl_x=home.x.stl.num+6;
    observer.central_stl_y=home.y.stl.num;
    observer.bearing.progress=123;
    world_seek_track(&observer);
    rt_check("carrier",native && own && left && observer.bearing.tracking && observer.bearing.dx==-32767 &&
        !observer.bearing.dy && observer.bearing.progress==123,
        "native %d own %d departed %d foreign %d",native,own,left,observer.bearing.tracking);
}

/* Real generated fortress, ward damage, room job and persisted results. */
static void rt_seek_server(void)
{
    static int64_t gate_x,gate_y,ward_x,ward_y,centre_x,centre_y;
    static ThingIndex captive;
    static int expected;
    const GameTurn t=game.play_gameturn;
    const PlayerNumber h=rt_human();
    if (t<48 || h<0) return;
    if (t==48)
    {
        int64_t x,y;
        if (!world_seek_site(6,&x,&y)) { rt_done(); return; }
        expected=world_archive_test_site(x,y,&centre_x,&centre_y,&gate_x,&gate_y,&ward_x,&ward_y);
        rt_check("fort",expected>=1 && expected<=2 && world_circle_at_world(centre_x,centre_y)>=6,
            "library with %d residents in circle %d",expected,world_circle_at_world(centre_x,centre_y));
        if (!expected) { rt_done(); return; }
    }
    if (t>112 && t%8) return;
    if (t<=112 && t%8==0) world_load_chunks_round_world(centre_x,centre_y,3);
    MapSlabCoord x,y,u,v;
    if (!world_engine_slab(gate_x,gate_y,&x,&y) || !world_engine_slab(ward_x,ward_y,&u,&v)) return;
    if (t==64)
    {
        int n=0;
        const int model=get_id(creature_desc,"ARCANALOTH");
        const struct StructureList *list=get_list_for_thing_class(TCls_Creature);
        for (ThingIndex i=list->index; i;)
        {
            const struct Thing *a=thing_get(i);
            if (thing_is_invalid(a)) break;
            i=a->next_of_class;
            if (a->model==model && a->owner==PLAYER_GOOD && (get_creature_model_flags(a) & CMF_NoStealHero) && !world_seek_worker(a))
            {
                ++n;
                captive=a->index;
            }
        }
        rt_check("white",model>0 && n==expected && !creature_will_generate_for_dungeon(get_dungeon(h),model),
            "model %d white %d expected %d",model,n,expected);
        struct Thing *eye=get_object_at_subtile_of_model_and_owned_by(slab_subtile_center(u),slab_subtile_center(v),
            ObjMdl_ScavangeEye,PLAYER_GOOD);
        struct SlabMap *wall=get_slabmap_block(x,y);
        rt_check("sealed",wall->kind==SlbT_ROCK && wall->health==ARCHIVE_WALL_HEALTH && thing_exists(eye) &&
            undead_eye(eye) && (x-u)*(x-u)+(y-v)*(y-v)>=64,"wall %d hp %d eye %d",wall->kind,wall->health,thing_exists(eye));
        if (thing_exists(eye))
        {
            eye->health=0;
            undead_hit(eye);
        }
    }
    if (t==80)
    {
        rt_check("lift",get_slabmap_block(x,y)->health>ARCHIVE_WALL_HEALTH,"wall %d",get_slabmap_block(x,y)->health);
        const size_t len=world_outposts_save_size();
        uint8_t *buf=malloc(len);
        if (buf) world_outposts_save(buf);
        rt_check("ward_save",buf && world_outposts_load(buf,len),"outpost bytes %llu",(unsigned long long)len);
        free(buf);
    }
    if (t<112) return;
    struct Thing *scholar=thing_get(captive);
    if (!thing_is_creature(scholar) || !world_seek_model(scholar->model)) { rt_done(); return; }
    if (t==112)
    {
        rt_check("open",get_slabmap_block(x,y)->kind==SlbT_CLAIMED,"entrance %d",get_slabmap_block(x,y)->kind);
        /* Simulate delivery. Match the fixture keeper's level and remove the death roll. */
        struct Room *prison=rt_room_beside_heart(h,"PRISON",1);
        struct Room *chamber=rt_room_beside_heart(h,"TORTURE",-1);
        if (!room_exists(prison) || !room_exists(chamber)) { rt_done(); return; }
        set_creature_level(scholar,0);
        game.conf.rules[h].rooms.torture_death_chance=0;
        struct Coord3d pos=scholar->mappos;
        pos.x.val=subtile_coord_center(prison->central_stl_x);
        pos.y.val=subtile_coord_center(prison->central_stl_y);
        pos.z.val=get_thing_height_at(scholar,&pos);
        move_thing_in_map(scholar,&pos);
        initialise_thing_state(scholar,CrSt_CreatureArrivedAtPrison);
        rt_check("prison",creature_arrived_at_prison(scholar) && creature_is_kept_in_prison(scholar) &&
            !world_seek_worker(scholar),"captive %d",captive);
        initialise_thing_state(scholar,CrSt_AtTortureRoom);
        pos.x.val=subtile_coord_center(chamber->central_stl_x);
        pos.y.val=subtile_coord_center(chamber->central_stl_y);
        pos.z.val=get_thing_height_at(scholar,&pos);
        move_thing_in_map(scholar,&pos);
        return;
    }
    struct CreatureControl *cc=creature_control_get_from_thing(scholar);
    if (t<480 && (!creature_is_being_tortured(scholar) || !cc->tortured.assigned_torturer)) return;
    cc->tortured.accumulated_torture_points=30000*TORTURE_ACCUM_FAC*ROOM_EFFICIENCY_MAX;
    process_torture_function(scholar);
    rt_check("converted",scholar->owner==h && world_seek_worker(scholar),"owner %d",scholar->owner);
    if (scholar->owner!=h) { rt_done(); return; }
    for (int c=4;c<=8;++c)
    {
        int64_t tx,ty;
        if (!world_seek_site(c,&tx,&ty)) continue;
        const int64_t rx=tx+12,ry=ty+12;
        world_load_chunks_round_world(rx,ry,1);
        if (!world_engine_slab(rx,ry,&x,&y)) continue;
        rt_book_room(h,x-1,y-1,RoK_SCAVENGER,3);
        struct Room *r=slab_room_get(x,y);
        if (room_is_invalid(r)) continue;
        struct Coord3d pos={0};
        pos.x.val=subtile_coord_center(slab_subtile_center(x));
        pos.y.val=subtile_coord_center(slab_subtile_center(y));
        pos.z.val=get_floor_height_at(&pos);
        struct Thing *a=c==4 ? scholar : create_creature(&pos,get_id(creature_desc,"ARCANALOTH"),h);
        if (c==4) move_thing_in_map(a,&pos);
        struct Thing *b=create_creature(&pos,get_id(creature_desc,"ARCANALOTH"),h);
        if (!thing_exists(a) || !thing_exists(b)) continue;
        if (c==4)
        {
            struct Thing *other=create_creature(&pos,get_id(creature_desc,"TROLL"),h);
            rt_check("only",!world_progress_room_banned(RoK_SCAVENGER) && creature_can_do_scavenging(a) &&
                thing_exists(other) && !creature_can_do_scavenging(other) && world_seek_available(r),
                "room %d worker %d",r->kind,world_seek_worker(a));
            initialise_thing_state(a,CrSt_AtScavengerRoom);
            at_scavenger_room(a);
            for (int k=0; k<90; ++k) scavengering(a);
            rt_check("job",a->active_state==CrSt_Scavengering && r->bearing.progress>0,
                "state %d progress %d",a->active_state,r->bearing.progress);
        }
        const int turns=(c-2)*1800*turns_per_second;
        for (int j=(c==4 ? 45 : 0); j<turns/4; ++j)
        {
            world_seek_work(r,a);
            world_seek_work(r,b);
        }
        const int half=r->bearing.progress;
        const size_t len=world_seek_size();
        uint8_t *buf=malloc(len);
        if (!buf) continue;
        world_seek_save(buf);
        world_seek_reset();
        const TbBool loaded=world_seek_load(buf,len);
        free(buf);
        for (int j=0; j<turns/2; ++j) world_seek_work(r,a);
        const int dx=r->bearing.dx,dy=r->bearing.dy;
        static const char *const id[]={"four","five","six","seven","eight"};
        rt_check(id[c-4],loaded && half==5000 && r->bearing.progress==10000 && r->bearing.circle==c &&
            dx<0 && dy<0 && abs(dx-dy)<10 && !world_seek_work(r,b),
            "circle %d half %d final %d direction %d,%d",r->bearing.circle,half,r->bearing.progress,dx,dy);
        if (c<8)
        {
            MapSlabCoord hx,hy;
            if (!world_engine_slab(tx,ty,&hx,&hy)) continue;
            struct Thing *heart=get_object_at_subtile_of_model_and_owned_by(slab_subtile_center(hx),slab_subtile_center(hy),
                get_id(object_desc,"SOUL_CONTAINER"),-1);
            if (thing_exists(heart)) world_heart_destroyed(heart);
            world_seek_turn();
            world_seek_turn();
            static const char *const models[]={"ENDGAME_KEY_4","ENDGAME_KEY_5","ENDGAME_KEY_6","ENDGAME_KEY_7"};
            static const char *const checks[]={"key","key5","key6","key7"};
            const long key=get_id(object_desc,models[c-4]);
            struct Thing *drop=get_object_at_subtile_of_model_and_owned_by(slab_subtile_center(hx),slab_subtile_center(hy),key,-1);
            const TbBool took=rt_key_hand(drop);
            world_seek_turn();
            if (c==4) rt_seek_carrier(h,r);
            rt_check(checks[c-4],key>0 && took && (world_seek_keys(h)&(1<<(c-4))) &&
                !thing_exists(get_object_at_subtile_of_model_and_owned_by(slab_subtile_center(hx),slab_subtile_center(hy),key,-1)),
                "heart %d key model %ld held %d",thing_exists(heart),key,world_seek_keys(h));
        }
    }
    rt_done();
}


/* Presentation colours belong to the viewer. The dedicated server has
   stock slot colours and only supplies the five authored identities. */
static void rt_spfive_client(void)
{
    if (game.play_gameturn < 100) return;
    int matches = 0;
    unsigned seen = 0;
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; ++p)
    {
        const int col = world_crown_colour(p);
        if (col > 0 && col < COLOURS_COUNT && world_display_colour(p) == col &&
            world_player_identity(p) >= 1000)
        {
            seen |= 1u << col;
            ++matches;
        }
    }
    const unsigned expected = (1u<<1) | (1u<<2) | (1u<<3) | (1u<<6) | (1u<<8);
    if ((matches != 5 || seen != expected) && game.play_gameturn < 288) return;
    rt_check("colours", matches == 5 && seen == expected, "%d matching Keepers, families %x", matches, seen);
    rt_done();
}

static void rt_spfive_server(void)
{
    static int64_t x, y;
    static PlayerNumber seat[10];
    static ThingIndex scout;
    static int arrivals[10], intervals[10];
    const GameTurn t = game.play_gameturn;
    if (t < 40) return;
    if (t == 40)
    {
        int w = 0, h = 0;
        world_setpiece_in_box(-300, -300, 300, 300);
        world_setpiece_hero_ward_info("War_of_the_Five_Crowns", &x, &y, &w, &h, NULL, NULL);
        static const int hearts[][2] = {{65,66}, {235,66}, {236,224}, {150,249}, {64,224}};
        int in_circle = 0;
        for (int i = 0; i < 5; ++i)
            if (world_circle_at_world(x+hearts[i][0], y+hearts[i][1]) == 8)
                ++in_circle;
        rt_check("castle", w == 300 && h == 300 && world_circle_at_world(x+150,y+150) == 8 && in_circle == 5,
            "%dx%d at %lld,%lld, %d Hearts in Circle 8", w,h,(long long)x,(long long)y,in_circle);
        if (!w) { rt_done(); return; }
        world_load_chunks_round_world(x+150,y+150,9);
        MapSlabCoord sx, sy;
        if (!world_engine_slab(x+150,y+20,&sx,&sy)) { rt_done(); return; }
        struct Coord3d pos;
        pos.x.val = subtile_coord_center(slab_subtile_center(sx));
        pos.y.val = subtile_coord_center(slab_subtile_center(sy));
        pos.z.val = get_floor_height_at(&pos);
        struct Thing *c = create_creature(&pos, get_id(creature_desc,"DRAGON"),rt_human());
        if (thing_exists(c))
        {
            scout = c->index;
            initialise_thing_state(c, CrSt_ManualControl);
        }
    }
    if (t < 72 || t%8 != 0) return;
    int count = 0, imps = 0, kit = 0, allies = 0, demons = 0;
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; ++p)
    {
        const int col = world_crown_colour(p);
        if (!col) continue;
        seat[col] = p;
        count++;
        const struct Dungeon *d = get_players_num_dungeon(p);
        imps += d->num_active_diggers;
        demons += d->owned_creatures_of_model[get_id(creature_desc,"HORNY")];
        if ((d->room_buildable[RoK_TEMPLE]&1) && !(d->room_buildable[RoK_SCAVENGER]&1) &&
            d->magic_level[PwrK_CALL2ARMS] && !d->magic_level[PwrK_HOLDAUDNC] &&
            !d->magic_level[PwrK_ARMAGEDDON] && !d->magic_level[PwrK_DISEASE] &&
            (d->mnfct_info.trap_build_flags[1]&MnfBldF_Manufacturable) &&
            (d->mnfct_info.door_build_flags[1]&MnfBldF_Manufacturable)) ++kit;
        for (PlayerNumber q = 0; q < p; ++q)
            if (world_crown_colour(q) && players_are_mutual_allies(p,q)) allies++;
    }
    int gates = 0, waves = 0, shield = 0, keys = 0;
    static const char *const roster[5] = {"GIANT", "KNIGHT", "WITCH", "ARCHER", "DROW"};
    int kinds[5] = {0};
    PlayerNumber target = -1;
    TbBool single = true;
    for (int cls = 0; cls <= 1; ++cls)
    {
        const struct StructureList *list = get_list_for_thing_class(cls ? TCls_Creature : TCls_Object);
        int limit = (int)list->count+1;
        for (ThingIndex id = list->index; id && --limit >= 0;)
        {
            struct Thing *a = thing_get(id);
            if (thing_is_invalid(a)) break;
            id = a->next_of_class;
            int64_t wx,wy;
            world_slab_to_world(subtile_slab(a->mappos.x.stl.num),subtile_slab(a->mappos.y.stl.num),&wx,&wy);
            if (wx < x || wy < y || wx >= x+300 || wy >= y+300) continue;
            if (!cls)
            {
                if (a->model == get_id(object_desc,"HERO_GATE")) ++gates;
                if (wx == x+150 && wy == y+150 && a->model == get_id(object_desc,"ENDGAME_KEY_8")) ++keys;
                if (wx == x+150 && wy == y+150 && (a->flags & TAF_HeartShield)) ++shield;
            }
            else
            {
                const PlayerNumber q = world_crown_target(a,-1);
                if (!world_crown_colour(q)) continue;
                if (target >= 0 && q != target) single = false;
                target = q;
                waves++;
                for (int i = 0; i < 5; ++i)
                    if (a->model == get_id(creature_desc,roster[i])) kinds[i]++;
            }
        }
    }
    if (t == 72)
    {
        rt_check("keepers", count == 5 && imps == 150 && kit == 5, "%d keepers, %d imps, %d kits",count,imps,kit);
        rt_check("pair", allies == 1 && players_are_mutual_allies(seat[1],seat[2]), "%d alliances",allies);
        rt_check("gates", gates == 5 && waves == 25 && shield == 1, "%d gates %d heroes %d shield",gates,waves,shield);
        rt_check("party", single && target >= 0 && !world_player_is_human(target) &&
            kinds[0]==5 && kinds[1]==5 && kinds[2]==5 && kinds[3]==5 && kinds[4]==5,
            "target %d, Giant/Knight/Priestess/Archer/Drow %d/%d/%d/%d/%d",target,kinds[0],kinds[1],kinds[2],kinds[3],kinds[4]);
        if (count != 5) { rt_done(); return; }
    }
    if (t == 120)
    {
        int gems = 0, bounded = 0, orders = 0;
        MapSlabCoord cx, cy, bx, by;
        if (!world_engine_slab(x+150,y+144,&cx,&cy) || !world_engine_slab(x+150,y+20,&bx,&by))
        {
            rt_done();
            return;
        }
        for (PlayerNumber p = 0; p < PLAYERS_COUNT; ++p)
        {
            if (!world_crown_colour(p)) continue;
            const struct Thing *heart = find_players_dungeon_heart(p);
            if (!thing_exists(heart)) continue;
            const int hx = subtile_slab(heart->mappos.x.stl.num);
            const int hy = subtile_slab(heart->mappos.y.stl.num);
            const int gy = hy+(hy < cy ? -12 : 12);
            for (int a = -1; a <= 1; ++a)
                if (find_from_task_list_by_slab(p,hx+a,gy) >= 0 && world_crown_ground(p,hx+a,gy,true)) gems++;
            if (!world_crown_ground(p,bx,by,false) && world_crown_ground(p,cx,cy,false) &&
                !world_crown_ground(p,cx,cy,true)) bounded++;
            if (is_task_in_progress(get_computer_player(p), CTT_MagicCallToArms)) ++orders;
        }
        rt_check("mines", gems == 15 && bounded == 5,"%d gem marks, %d bounded",gems,bounded);
        rt_check("rally", orders > 0, "%d rallies",orders);
        rt_check("daily", waves == 50,"%d heroes",waves);
        struct Thing *worker = thing_get(get_players_num_dungeon(seat[1])->digger_list_start);
        if (thing_exists(worker)) kill_creature(worker,INVALID_THING,-1,CrDed_NoEffects|CrDed_NoUnconscious);
        const size_t len = world_setpiece_scripts_save_size();
        uint8_t *buf = malloc(len);
        if (buf) world_setpiece_scripts_save(buf);
        rt_check("save", buf && len > 4 && world_setpiece_scripts_load(buf,len),"%lu bytes",(unsigned long)len);
        free(buf);
    }
    if (t == 168)
    {
        rt_check("rest", allies == 10, "day %ld alliances %d",world_day_number(),allies);
        rt_check("temple", demons >= 5, "%d Reapers",demons);
    }
    if (t == 184)
    {
        int portals = 0, raised = 0, sized = 0;
        for (PlayerNumber p = 0; p < PLAYERS_COUNT; ++p)
        {
            const int col = world_crown_colour(p);
            if (!col) continue;
            struct Room *r = world_spawn_portal(p);
            if (!room_exists(r) || r->owner != p || r->kind != RoK_ENTRANCE || r->slabs_count != 9) continue;
            ++portals;
            if (get_room_slabs_count(p,RoK_LAIR)==100 && get_room_slabs_count(p,RoK_GARDEN)==49 &&
                get_room_slabs_count(p,RoK_LIBRARY)==49 && get_room_slabs_count(p,RoK_TRAINING)==49 &&
                get_room_slabs_count(p,RoK_GRAVEYARD)==25 && get_room_slabs_count(p,RoK_BARRACKS)==12 &&
                get_room_slabs_count(p,RoK_TEMPLE)==16 && get_room_slabs_count(p,RoK_PRISON)==49 &&
                get_room_slabs_count(p,RoK_TORTURE)==25 && get_room_slabs_count(p,RoK_WORKSHOP)==49 &&
                get_room_slabs_count(p,RoK_TREASURE)==114) ++sized;
            struct Dungeon *d = get_players_num_dungeon(p);
            /* Make room for two veteran portal recruits and their successor. */
            for (int n = 0; n < 12 && d->num_active_creatrs+3 > d->max_creatures_attracted; ++n)
            {
                struct Thing *lost = thing_get(d->creatr_list_start);
                if (!thing_exists(lost)) break;
                kill_creature(lost,INVALID_THING,-1,CrDed_NoEffects|CrDed_NoUnconscious);
            }
            for (int n = 0; n < 2; ++n)
            {
                struct Thing *alum = create_creature_at_entrance(r,get_id(creature_desc,"ORC"));
                if (!thing_exists(alum)) continue;
                set_creature_level(alum,49);
                ++raised;
            }
            arrivals[col] = d->lvstats.creatures_attracted;
            intervals[col] = d->turns_between_entrance_generation;
            d->turns_between_entrance_generation = 20;
            d->last_entrance_generation_gameturn = t;
        }
        rt_check("portals", portals==5 && raised==10, "%d owned portals, %d veterans",portals,raised);
        rt_check("rooms", sized==5,"%d fully sized keeps",sized);
    }
    if (t > 184 && t < 272)
    {
        /* A due portal recalculates every keeper's generation interval.
           Keep the fixture's shortened wait for each unfilled vacancy,
           leaving the real last-attempt time and eligibility checks intact. */
        for (PlayerNumber p = 0; p < PLAYERS_COUNT; ++p)
        {
            const int col = world_crown_colour(p);
            if (!col) continue;
            struct Dungeon *d = get_players_num_dungeon(p);
            if ((int)d->lvstats.creatures_attracted == arrivals[col])
                d->turns_between_entrance_generation = 20;
        }
    }
    if (t == 272)
    {
        int trained = 0, recovered = 0, promoted = 0;
        for (PlayerNumber p = 0; p < PLAYERS_COUNT; ++p)
        {
            const int col = world_crown_colour(p);
            if (!col) continue;
            struct Dungeon *d = get_players_num_dungeon(p);
            d->turns_between_entrance_generation = intervals[col];
            if ((int)d->lvstats.creatures_attracted > arrivals[col]) ++recovered;
            int level, have, need, arrive;
            world_misdeeds_portal_level(p,&level,&have,&need,&arrive);
            if (level < 2 || arrive < 2 || world_misdeeds_entrance_wait(p,400) >= 400) continue;
            ++trained;
            struct Room *r = world_spawn_portal(p);
            if (!room_exists(r)) continue;
            if (d->num_active_creatrs >= d->max_creatures_attracted)
            {
                struct Thing *lost = thing_get(d->creatr_list_start);
                if (thing_exists(lost)) kill_creature(lost,INVALID_THING,-1,CrDed_NoEffects|CrDed_NoUnconscious);
            }
            struct Thing *fresh = create_creature_at_entrance(r,get_id(creature_desc,"ORC"));
            if (thing_exists(fresh) && creature_control_get_from_thing(fresh)->exp_level+1 >= arrive)
                ++promoted;
        }
        rt_check("recruit", recovered==5,"%d keeps replenished through timed generation",recovered);
        rt_check("renown", trained==5 && promoted==5,"%d faster portals, %d boosted arrivals",trained,promoted);
    }
    if (t == 328)
    {
        rt_check("refill", get_players_num_dungeon(seat[1])->num_active_diggers == 30, "%d Blue Imps",
            get_players_num_dungeon(seat[1])->num_active_diggers);
        rt_check("resume", allies == 1 && players_are_mutual_allies(seat[1],seat[2]), "%d alliances",allies);
        get_player(seat[1])->victory_state = VicS_LostLevel;
    }
    if (t == 344)
    {
        rt_check("rotate", allies == 1 && players_are_mutual_allies(seat[2],seat[3]) && gates == 4,
            "%d alliances %d gates",allies,gates);
        get_player(seat[2])->victory_state = VicS_LostLevel;
    }
    if (t == 360)
    {
        rt_check("limit", !allies && gates == 3, "%d alliances %d gates",allies,gates);
        struct Thing *watcher = thing_get(scout);
        struct Thing *heart = find_players_dungeon_heart(rt_human());
        if (thing_exists(watcher) && thing_exists(heart))
        {
            move_thing_in_map(watcher, &heart->mappos);
            reset_interpolation_of_thing(watcher);
        }
    }
    if (t == 368)
    {
        MapSlabCoord sx, sy;
        if (world_engine_slab(x+150,y+20,&sx,&sy) && thing_exists(thing_get(scout)))
        {
            struct Coord3d pos;
            pos.x.val = subtile_coord_center(slab_subtile_center(sx));
            pos.y.val = subtile_coord_center(slab_subtile_center(sy));
            pos.z.val = get_floor_height_at(&pos);
            move_thing_in_map(thing_get(scout), &pos);
            reset_interpolation_of_thing(thing_get(scout));
        }
    }
    if (t == 376)
    {
        rt_check("return", allies == 1 && players_are_mutual_allies(seat[3],seat[8]), "%d alliances",allies);
        get_player(seat[3])->victory_state = VicS_LostLevel;
        get_player(seat[6])->victory_state = VicS_LostLevel;
    }
    if (t == 384)
    {
        rt_check("last", shield == 1 && gates == 1 && !keys,"%d shield %d gate %d keys",shield,gates,keys);
        get_player(seat[8])->victory_state = VicS_LostLevel;
    }
    if (t == 408)
    {
        MapSlabCoord sx,sy;
        TbBool clear=world_engine_slab(x+150,y+150,&sx,&sy);
        if (clear)
        {
            for (int j=-3;j<=3;++j)
                if (navmap_colour_at(slab_subtile_center(sx+j),slab_subtile_center(sy))==NAVMAP_FLOORHEIGHT_MAX ||
                    navmap_colour_at(slab_subtile_center(sx),slab_subtile_center(sy+j))==NAVMAP_FLOORHEIGHT_MAX) clear=false;
            struct Thing *drop=get_object_at_subtile_of_model_and_owned_by(slab_subtile_center(sx),slab_subtile_center(sy),
                get_id(object_desc,"ENDGAME_KEY_8"),-1);
            clear=rt_key_hand(drop) && clear && (world_seek_keys(rt_human())&16);
        }
        rt_check("open", !shield && !gates && keys == 1 && clear,"%d shield %d gates %d keys, accessible %d",shield,gates,keys,clear);
        rt_done();
    }
}

static void rt_spcinder_server(void)
{
    const char *name = "Castle_of_the_Cinder_Crown";
    static int64_t x, y;
    static int base, stopped;
    static HitPoints full;
    const PlayerNumber p = rt_human();
    const GameTurn t = game.play_gameturn;
    if (p < 0 || t < 40)
        return;
    if (t == 40)
    {
        int w = 0, h = 0, goals = 0, doors = 0;
        world_setpiece_in_box(-300, -300, 300, 300);
        world_setpiece_hero_ward_info(name, &x, &y, &w, &h, &goals, &doors);
        rt_check("castle", w == 200 && h == 300 && goals == 5 && doors == 9,
            "%dx%d goals %d seals %d", w, h, goals, doors);
        if (!w) { rt_done(); return; }
    }
    if (t <= 96 && t % 8 == 0)
    {
        world_load_chunks_round_world(x + 40, y + 174, 2);
        world_load_chunks_round_world(x + 131, y + 160, 1);
    }
    if (t == 64 || t == 80 || t == 96)
    {
        struct Thing *ward = rt_cinder_target(x+31, y+174, false);
        struct Thing *door = rt_cinder_target(x+131, y+160, true);
        const TbBool locked = thing_exists(door) && (door->flags & TAF_ShSealed);
        const TbBool shield = thing_exists(ward) && (ward->flags & TAF_ShSealed) && (ward->flags & TAF_HeartShield);
        if (t == 64)
        {
            const long dmg = thing_exists(ward) ? apply_damage_to_thing(ward, 1000, p) : -1;
            const int slain = rt_spwards_kill_heroes_in(x+21,y+162,x+58,y+186,p,0);
            rt_check("protected", locked && shield && !dmg && slain > 0, "door %d ward %d hit %ld guards %d", locked, shield, dmg, slain);
        }
        else if (t == 80)
        {
            const long hit = thing_exists(ward) ? apply_damage_to_thing(ward, 1000, p) : -1;
            rt_check("exposed", locked && !shield && hit > 0, "door %d shield %d hit %ld", locked, shield, hit);
        }
        else
            rt_check("open", !locked, "door shield %d", locked);
    }
    if (t >= 96 && t <= 960 && t % 16 == 0)
    {
        world_load_chunks_round_world(x+163, y+215, 2);
        world_load_chunks_round_world(x+160, y+151, 2);
    }
    if (t == 116)
    {
        base = world_setpiece_script_party_spawns();
        MapSlabCoord sx, sy;
        for (int f = 0; f < 2; f++)
        {
            if (!world_engine_slab(x + (f ? 149 : 151), y + (f ? 157 : 219), &sx, &sy))
                continue;
            struct Coord3d pos;
            pos.x.val = subtile_coord_center(slab_subtile_center(sx));
            pos.y.val = subtile_coord_center(slab_subtile_center(sy));
            pos.z.val = get_floor_height_at(&pos);
            struct Thing *scout = create_creature(&pos, get_id(creature_desc, "KNIGHT"), p);
            if (thing_exists(scout)) init_creature_level(scout, 9);
        }
    }
    if (t == 540)
    {
        stopped = world_setpiece_script_party_spawns();
        struct Thing *rack = rt_cinder_target(x+163, y+220, false);
        struct Thing *rack2 = rt_cinder_target(x+160, y+151, false);
        rt_check("forge", stopped == base+4 && thing_exists(rack) && thing_exists(rack2),
            "parties %d racks %d/%d", stopped-base, thing_exists(rack), thing_exists(rack2));
        if (thing_exists(rack2)) apply_damage_to_thing(rack2, 1000, p);
        if (thing_exists(rack)) apply_damage_to_thing(rack, 1000, p);
    }
    if (t == 960)
    {
        base = world_setpiece_script_party_spawns();
        rt_check("silenced", base == stopped, "extra %d", base-stopped);
        world_setpiece_hero_finish_remaining(name);
    }
    if (t < 960)
        return;
    if (t % 16 == 0)
        world_load_chunks_round_world(x+100, y+35, 2);
    if (t < 992 || t % 16)
        return;
    struct Thing *boss = INVALID_THING;
    const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
    ThingIndex id = list->index;
    for (uint32_t n = 0; id && n < list->count; n++)
    {
        struct Thing *cr = thing_get(id);
        if (thing_is_invalid(cr)) break;
        id = cr->next_of_class;
        if (world_setpiece_is_boss(cr)) { boss = cr; break; }
    }
    const int waves = world_setpiece_script_party_spawns() - base;
    struct Thing *heart = rt_spwards_heart_at(x+100,y+24);
    const TbBool shielded = thing_exists(heart) && (heart->flags & TAF_HeartShield);
    if (t == 992)
    {
        rt_check("drow", thing_exists(boss) && boss->model == get_id(creature_desc,"DROW") &&
            world_boss_immune_flags(boss) && world_boss_no_fear(boss) && shielded &&
            boss->sprite_size == game.conf.crtr_conf.sprite_size*350/100, "boss %d shield %d", thing_exists(boss), shielded);
        if (!thing_exists(boss)) { rt_done(); return; }
        full = creature_control_get_from_thing(boss)->max_health;
        boss->health = (HitPoints)(4LL*full/5);
    }
    else if (t == 1008)
    {
        rt_check("pair", waves == 2, "parties %d", waves);
        const size_t bytes = world_setpiece_scripts_save_size();
        uint8_t *buf = bytes ? malloc(bytes) : NULL;
        if (buf) world_setpiece_scripts_save(buf);
        rt_check("saved", buf && world_setpiece_scripts_load(buf, bytes), "SPS1 %lu bytes", (unsigned long)bytes);
        free(buf);
        if (thing_exists(boss)) boss->health = full;
    }
    else if (t == 1024 && thing_exists(boss))
        boss->health = (HitPoints)(4LL*full/5);
    else if (t == 1040)
    {
        rt_check("once", waves == 2, "after healing %d", waves);
        if (thing_exists(boss)) boss->health = full/5;
    }
    else if (t == 1056)
    {
        rt_check("burst", waves == 8, "parties %d", waves);
        rt_spwards_kill_heroes_in(x+71,y+9,x+129,y+58,p,0);
    }
    else if (t == 1072)
    {
        rt_check("last", shielded && waves == 10, "shield %d parties %d", shielded, waves);
        rt_spwards_kill_heroes_in(x+71,y+9,x+129,y+58,p,0);
    }
    else if (t >= 1088)
    {
        rt_check("heart", thing_exists(heart) && !shielded && waves == 10, "shield %d parties %d", shielded, waves);
        rt_done();
    }
}

static void rt_spwards_server(void)
{
    static int stage = 0;
    static int64_t sx0 = 0, sy0 = 0;
    static TbBool k1_pre_ok = false, master_pre_ok = false, orb_pre_ok = false;
    static int base_spawns = 0, wave1 = 0, wave2 = 0, pre_stop_spawns = 0;
    static TbBool door2_opened = false;
    const PlayerNumber p = rt_human();
    if (p < 0)
        return;
    const GameTurn t = game.play_gameturn;
    const ThingModel statue = (ThingModel)get_id(object_desc, "STATUE2");
    /* Keep the active stage's chunks loaded across long timer intervals (chunk manager freezes unvisited chunks). */
    if (stage >= 1 && stage <= 2 && (t % 16) == 2)
        world_load_chunks_round_world(sx0 + 50, sy0 + 134, 2);
    else if (stage >= 3 && stage <= 6 && (t % 16) == 2)
        world_load_chunks_round_world(sx0 + 100, sy0 + 114, 2);
    else if (stage >= 7 && stage <= 9 && (t % 16) == 2)
        world_load_chunks_round_world(sx0 + 99, sy0 + 56, 2);

    if (stage == 0 && t >= 40)
    {
        int w = 0, h = 0, nw = 0, ns = 0;
        if (!world_setpiece_hero_ward_info("Citadel_of_the_Gilded_Sun", &sx0, &sy0, &w, &h, &nw, &ns))
        {
            world_setpiece_in_box(-300, -300, 300, 300);
            world_setpiece_hero_ward_info("Citadel_of_the_Gilded_Sun", &sx0, &sy0, &w, &h, &nw, &ns);
        }
        rt_check("size_200", w == 200 && h == 200 && nw == 13 && ns == 5,
            "piece %dx%d goals %d seals %d at (%lld,%lld)", w, h, nw, ns, (long long)sx0, (long long)sy0);
        if (w != 200 || h != 200) { rt_done(); return; }
        /* Stage 1: load Key Room I (48, 136) + Shielded Door #1 (63, 134) */
        world_load_chunks_round_world(sx0 + 50, sy0 + 134, 2);
        stage = 1;
        return;
    }
    if (stage == 1 && t >= 64)
    {
        MapSlabCoord w1x, w1y, b1x, b1y, d1x, d1y;
        const TbBool loaded = world_engine_slab(sx0 + 44, sy0 + 134, &w1x, &w1y) &&
            world_engine_slab(sx0 + 52, sy0 + 138, &b1x, &b1y) &&
            world_engine_slab(sx0 + 63, sy0 + 134, &d1x, &d1y);
        struct Thing *sw = loaded ? get_object_at_subtile_of_model_and_owned_by(slab_subtile_center(w1x), slab_subtile_center(w1y), statue, PLAYER_GOOD) : INVALID_THING;
        struct Thing *bell = loaded ? get_object_at_subtile_of_model_and_owned_by(slab_subtile_center(b1x), slab_subtile_center(b1y), statue, PLAYER_GOOD) : INVALID_THING;
        struct Thing *door1 = loaded ? get_door_for_position(slab_subtile_center(d1x), slab_subtile_center(d1y)) : INVALID_THING;
        const long sealed_dmg = (thing_exists(door1) && (door1->flags & TAF_ShSealed)) ? apply_damage_to_thing(door1, 500, p) : -1;
        if (thing_exists(sw)) apply_damage_to_thing(sw, 1000, p);
        if (thing_exists(bell)) apply_damage_to_thing(bell, 1000, p);
        /* Door 1 must STILL be sealed until Key Room I Heroes (HERO_CLEAR 1) are defeated! */
        k1_pre_ok = loaded && thing_exists(sw) && thing_exists(bell) && thing_exists(door1) &&
            sealed_dmg == 0 && sw->health <= 0 && bell->health <= 0 && (door1->flags & TAF_ShSealed);
        rt_spwards_kill_heroes_in(sx0 + 36, sy0 + 124, sx0 + 60, sy0 + 148, p, 0);
        stage = 2;
        return;
    }
    if (stage == 2 && t >= 76)
    {
        MapSlabCoord d1x, d1y;
        struct Thing *door1 = world_engine_slab(sx0 + 63, sy0 + 134, &d1x, &d1y) ? get_door_for_position(slab_subtile_center(d1x), slab_subtile_center(d1y)) : INVALID_THING;
        const TbBool opened = !thing_exists(door1) || !(door1->flags & TAF_ShSealed);
        rt_check("keyroom_gate", k1_pre_ok && opened, "pre_sealed %d door1_opened %d", k1_pre_ok, opened);
        /* Stage 3: load Key Room II (100, 120) + Portal -3 (100, 95) + Shielded Door #2 (119, 114) */
        world_load_chunks_round_world(sx0 + 100, sy0 + 114, 2);
        stage = 3;
        return;
    }
    if (stage == 3 && t >= 96)
    {
        /* Drop a Player 0 scout into Key Room II (AP 3) to arm Hero Portal -3 continuous spawning */
        base_spawns = world_setpiece_script_party_spawns();
        MapSlabCoord px, py;
        if (world_engine_slab(sx0 + 100, sy0 + 120, &px, &py))
        {
            struct Coord3d pos;
            pos.x.val = subtile_coord_center(slab_subtile_center(px));
            pos.y.val = subtile_coord_center(slab_subtile_center(py));
            pos.z.val = get_floor_height_at(&pos);
            struct Thing *scout = create_creature(&pos, get_id(creature_desc, "KNIGHT"), p);
            if (thing_exists(scout)) init_creature_level(scout, 9);
        }
        stage = 4;
        return;
    }
    if (stage == 4 && t >= 120)
    {
        wave1 = world_setpiece_script_party_spawns() - base_spawns;
        stage = 5;
        return;
    }
    if (stage == 5 && t >= 560)
    {
        /* Second interval wave (TIMER2 >= 420) must have spawned while Group 2 key objects still stand! */
        wave2 = world_setpiece_script_party_spawns() - base_spawns;
        MapSlabCoord a, b, c, d, e, f, d2x, d2y;
        if (world_engine_slab(sx0 + 92, sy0 + 117, &a, &b))
        {
            struct Thing *s1 = get_object_at_subtile_of_model_and_owned_by(slab_subtile_center(a), slab_subtile_center(b), statue, PLAYER_GOOD);
            if (thing_exists(s1)) apply_damage_to_thing(s1, 1000, p);
        }
        if (world_engine_slab(sx0 + 108, sy0 + 117, &c, &d))
        {
            struct Thing *s2 = get_object_at_subtile_of_model_and_owned_by(slab_subtile_center(c), slab_subtile_center(d), statue, PLAYER_GOOD);
            if (thing_exists(s2)) apply_damage_to_thing(s2, 1000, p);
        }
        if (world_engine_slab(sx0 + 100, sy0 + 124, &e, &f))
        {
            struct Thing *fn = get_object_at_subtile_of_model_and_owned_by(slab_subtile_center(e), slab_subtile_center(f), statue, PLAYER_GOOD);
            if (thing_exists(fn)) apply_damage_to_thing(fn, 1000, p);
        }
        struct Thing *door2 = world_engine_slab(sx0 + 119, sy0 + 114, &d2x, &d2y) ? get_door_for_position(slab_subtile_center(d2x), slab_subtile_center(d2y)) : INVALID_THING;
        door2_opened = !thing_exists(door2) || !(door2->flags & TAF_ShSealed);
        pre_stop_spawns = world_setpiece_script_party_spawns();
        stage = 6;
        return;
    }
    if (stage == 6 && t >= 1020)
    {
        /* Over 460 turns (> 420 interval) elapsed after Group 2 key objects fell: ZERO new portal waves may spawn! */
        const int after = world_setpiece_script_party_spawns() - pre_stop_spawns;
        rt_check("portal_spawner", wave1 == 1 && wave2 == 2 && after == 0 && door2_opened,
            "wave1_parties %d wave2_parties %d after_destroy %d door2_opened %d", wave1, wave2, after, door2_opened);
        /* Stage 7: load Circular Heart Sanctum (99, 51) + Twin Master Doors (99, 70) & (99, 65) */
        world_load_chunks_round_world(sx0 + 99, sy0 + 56, 2);
        stage = 7;
        return;
    }
    if (stage == 7 && t >= 1044)
    {
        MapSlabCoord m1x, m1y, m2x, m2y;
        struct Thing *md1 = world_engine_slab(sx0 + 99, sy0 + 70, &m1x, &m1y) ? get_door_for_position(slab_subtile_center(m1x), slab_subtile_center(m1y)) : INVALID_THING;
        struct Thing *md2 = world_engine_slab(sx0 + 99, sy0 + 65, &m2x, &m2y) ? get_door_for_position(slab_subtile_center(m2x), slab_subtile_center(m2y)) : INVALID_THING;
        struct Thing *heart = rt_spwards_heart_at(sx0 + 99, sy0 + 51);
        const long md_dmg = (thing_exists(md1) && thing_exists(md2)) ? (apply_damage_to_thing(md1, 500, p) + apply_damage_to_thing(md2, 500, p)) : -1;
        const long h_dmg = thing_exists(heart) ? apply_damage_to_thing(heart, 500, p) : -1;
        master_pre_ok = thing_exists(md1) && (md1->flags & TAF_ShSealed) &&
            thing_exists(md2) && (md2->flags & TAF_ShSealed) && md_dmg == 0;
        orb_pre_ok = thing_exists(heart) && undead_heart_guarded(heart) && h_dmg == 0;
        /* Complete all remaining Citadel objectives -> BOTH Master Doors must burst open while Heart Orb STAYS ON! */
        world_setpiece_hero_finish_remaining("Citadel_of_the_Gilded_Sun");
        const TbBool master_opened = !thing_exists(md1) && !thing_exists(md2);
        const TbBool orb_still_on = thing_exists(heart) && undead_heart_guarded(heart);
        rt_check("master_seal", master_pre_ok && master_opened && orb_still_on,
            "pre_sealed %d master_opened %d orb_still_on %d", master_pre_ok, master_opened, orb_still_on);
        /* Kill all but 1 Sanctum Hero -> Shield Orb must STILL stay ON! */
        rt_spwards_kill_heroes_in(sx0 + 86, sy0 + 39, sx0 + 112, sy0 + 64, p, 1);
        stage = 8;
        return;
    }
    if (stage == 8 && t >= 1056)
    {
        struct Thing *heart = rt_spwards_heart_at(sx0 + 99, sy0 + 51);
        orb_pre_ok = orb_pre_ok && thing_exists(heart) && undead_heart_guarded(heart);
        /* Now kill the final Sanctum Hero -> Shield Orb must dissipate! */
        rt_spwards_kill_heroes_in(sx0 + 86, sy0 + 39, sx0 + 112, sy0 + 64, p, 0);
        stage = 9;
        return;
    }
    if (stage == 9 && t >= 1068)
    {
        struct Thing *heart = rt_spwards_heart_at(sx0 + 99, sy0 + 51);
        const TbBool orb_gone = thing_exists(heart) && !undead_heart_guarded(heart);
        const long hit_after = orb_gone ? apply_damage_to_thing(heart, 50, p) : 0;
        rt_check("heart_orb", orb_pre_ok && orb_gone && hit_after > 0,
            "orb_pre %d orb_gone %d dmg_after %ld", orb_pre_ok, orb_gone, hit_after);
        /* Save/load SPW1 round-trip */
        const size_t sz = world_setpiece_wards_save_size();
        TbBool rt_ok = false;
        if (sz > 0)
        {
            uint8_t *b1 = (uint8_t *)malloc(sz);
            uint8_t *b2 = (uint8_t *)malloc(sz);
            if (b1 && b2)
            {
                world_setpiece_wards_save(b1);
                world_setpiece_wards_reset();
                if (world_setpiece_wards_load(b1, sz) && world_setpiece_wards_save_size() == sz)
                {
                    world_setpiece_wards_save(b2);
                    rt_ok = (memcmp(b1, b2, sz) == 0);
                }
            }
            free(b1);
            free(b2);
        }
        rt_check("save_roundtrip", rt_ok, "spw1 bytes %u", (unsigned)sz);
        rt_done();
        stage = 10;
    }
}

/* Four-way reach on the actual 60x300 overlay. For bypasses, assume even
 * water, diggable walls and all the other doors can be crossed. */
static TbBool rt_thorn_reach(const uint8_t *pass, int from, int to, int sealed)
{
    uint8_t seen[18000] = {0};
    int queue[18000], head = 0, tail = 0;
    if (!pass[from])
        return false;
    queue[tail++] = from;
    seen[from] = 1;
    while (head < tail)
    {
        const int i = queue[head++];
        if (i == to)
            return true;
        const int next[] = {i-60, i+60, i%60 ? i-1 : -1, i%60 < 59 ? i+1 : -1};
        for (int d = 0; d < 4; ++d)
        {
            const int j = next[d];
            if (j >= 0 && j < 18000 && j != sealed && pass[j] && !seen[j])
            {
                seen[j] = 1;
                queue[tail++] = j;
            }
        }
    }
    return false;
}

static void rt_thorn_terrain(int64_t x0, int64_t y0)
{
    struct SetPieceOverlay ov;
    uint8_t pass[18000], dirt[18000];
    int rim = 0, doors = 0;
    for (int y = 0; y < 300; ++y)
        for (int x = 0; x < 60; ++x)
        {
            const int64_t wx = x0+x, wy = y0+y;
            const int u = (wx%WG_CHUNK+WG_CHUNK)%WG_CHUNK;
            const int v = (wy%WG_CHUNK+WG_CHUNK)%WG_CHUNK;
            if (x == 0 || u == 0)
                world_setpiece_overlay((wx-u)/WG_CHUNK, (wy-v)/WG_CHUNK, &ov);
            const int j = v*WG_CHUNK+u, i = y*60+x;
            pass[i] = ov.set[j] != 1 || ov.kind[j] != SlbT_ROCK;
            dirt[i] = ov.set[j] == 1 && ov.kind[j] == SlbT_PATH && ov.texture[j] == 1 && ov.owner[j] == SPO_Neutral;
            if (!pass[i] && (x < 3 || x > 56 || y < 7 || y > 292))
                ++rim;
        }
    const int gates[] = {205*60+24,165*60+28,101*60+29,83*60+29,63*60+29,44*60+29,40*60+29};
    for (int i = 0; i < 7; ++i)
        doors += !rt_thorn_reach(pass, 0, 25*60+29, gates[i]);
    rt_check("trail", rt_thorn_reach(dirt, 290*60+29, 256*60+26, -1), "neutral dirt from staging pad to entry");
    rt_check("barriers", !rim && doors == 7 && rt_thorn_reach(pass, 0, 25*60+29, -1),
        "rim rock %d, required gates %d/7", rim, doors);
}

/* Exercise normal generation, with neither a pinned map nor a simulated circle.
 * Check the persisted SPC2 sites after surveying more regions in Circles 4 through 8. */
static void rt_spendgame_server(void)
{
    if (game.play_gameturn < 32 || rt_human() < 0)
        return;
    static const struct { const char *name, *check; int x, y; } sites[] = {
        {"Keep_of_the_Thorn_Crown", "keep", 29, 25},
        {"Citadel_of_the_Gilded_Sun", "citadel", 99, 51},
        {"Sanctum_of_the_Crimson_Pale", "sanctum", 59, 23},
        {"Castle_of_the_Cinder_Crown", "cinder", 100, 24},
        {"War_of_the_Five_Crowns", "crowns", 150, 150},
    };
    enum { nsites = sizeof(sites)/sizeof(sites[0]) };
    int64_t x[nsites] = {0}, y[nsites] = {0};
    for (int i = 0; i < nsites; ++i)
    {
        int w = 0, h = 0;
        const TbBool found = world_setpiece_hero_ward_info(sites[i].name, &x[i], &y[i], &w, &h, NULL, NULL);
        const int circle = world_circle_at_world(x[i] + w/2, y[i] + h/2);
        const int objective = world_circle_at_world(x[i] + sites[i].x, y[i] + sites[i].y);
        rt_check(sites[i].check, found && circle == i+4 && objective == circle,
            "found %d centre %d objective %d", found, circle, objective);
        if (i == 0 && found && w == 60 && h == 300)
            rt_thorn_terrain(x[i], y[i]);
    }
    const int radius = wg_circle_end(wg_options(world_generator()), 8)/320 + 1;
    for (int ry = -radius; ry <= radius; ++ry)
        for (int rx = -radius; rx <= radius; ++rx)
        {
            const int64_t wx = rx*320 + 160, wy = ry*320 + 160;
            const int circle = world_circle_at_world(wx, wy);
            if (circle >= 4 && circle <= 8)
                world_setpiece_in_box(wx, wy, wx, wy);
        }
    const size_t bytes = world_setpieces_save_size();
    uint8_t *buf = bytes >= 4 ? (uint8_t *)malloc(bytes) : NULL;
    int count[nsites] = {0};
    if (buf)
    {
        world_setpieces_save(buf);
        for (int i = 0; i < nsites; ++i)
        {
            uint32_t hash = 0;
            for (size_t off = 4; off+36 <= bytes; off += 36)
                if (!memcmp(buf+off+20, &x[i], 8) && !memcmp(buf+off+28, &y[i], 8))
                    memcpy(&hash, buf+off+16, 4);
            for (size_t off = 4; hash && off+36 <= bytes; off += 36)
                count[i] += !memcmp(buf+off+16, &hash, 4);
        }
        free(buf);
    }
    rt_check("unique", count[0] == 1 && count[1] == 1 && count[2] == 1 && count[3] == 1 && count[4] == 1,
        "keep %d citadel %d sanctum %d cinder %d crowns %d", count[0], count[1], count[2], count[3], count[4]);
    rt_done();
}

static void rt_spthorn_server(void)
{
    static int stage = 0;
    static int64_t sx0 = 0, sy0 = 0;
    static TbBool mg_pre_ok = false, master_pre_ok = false, orb_pre_ok = false;
    static int mg_total = 0, mg_prom = 0, mg_door = 0, mg_sealed = 0;
    const PlayerNumber p = rt_human();
    if (p < 0)
        return;
    const GameTurn t = game.play_gameturn;
    if (stage >= 1 && stage <= 2 && (t % 16) == 2)
        world_load_chunks_round_world(sx0 + 29, sy0 + 91, 2);
    else if (stage >= 3 && stage <= 5 && (t % 16) == 2)
        world_load_chunks_round_world(sx0 + 29, sy0 + 34, 2);

    if (stage == 0 && t >= 40)
    {
        int w = 0, h = 0, nw = 0, ns = 0;
        if (!world_setpiece_hero_ward_info("Keep_of_the_Thorn_Crown", &sx0, &sy0, &w, &h, &nw, &ns))
        {
            world_setpiece_in_box(-320, -320, 320, 320);
            world_setpiece_hero_ward_info("Keep_of_the_Thorn_Crown", &sx0, &sy0, &w, &h, &nw, &ns);
        }
        rt_check("size_60x300", w == 60 && h == 300 && nw == 11 && ns == 7,
            "piece %dx%d goals %d seals %d at (%lld,%lld)", w, h, nw, ns, (long long)sx0, (long long)sy0);
        if (w != 60 || h != 300) { rt_done(); return; }
        /* Stage 1: load Gauntlet Tier 1 (21..37, 86..98) + surrounding Dark Forest flanks + Shielded Door #4 (29, 83) */
        world_load_chunks_round_world(sx0 + 29, sy0 + 91, 2);
        stage = 1;
        return;
    }
    if (stage == 1 && t >= 72)
    {
        /* Verify Dark Forest surrounds the Castle flanks with real 3D Dark Forest grass/trees (slx==15, forest_grass_slab!) */
        int df_checked = 0, df_tex = 0, df_grass = 0;
        for (int fy_off = 86; fy_off <= 98; fy_off++)
            for (int side = 0; side < 2; side++)
                for (int fx_off = (side == 0 ? 6 : 46); fx_off <= (side == 0 ? 12 : 52); fx_off++)
                {
                    MapSlabCoord fx, fy;
                    if (!world_engine_slab(sx0 + fx_off, sy0 + fy_off, &fx, &fy))
                        continue;
                    df_checked++;
                    if ((*slab_ext_ptr(get_slab_number(fx, fy)) & 31) == 15)
                        df_tex++;
                    if (forest_grass_slab(fx, fy))
                        df_grass++;
                }
        rt_check("dark_forest", df_checked >= 150 && df_tex * 100 >= df_checked * 95 && df_grass * 100 >= df_checked * 50,
            "forest_tex %d/%d forest_grass %d/%d", df_tex, df_checked, df_grass, df_checked);
        MapSlabCoord d4x, d4y;
        const TbBool loaded = world_engine_slab(sx0 + 29, sy0 + 83, &d4x, &d4y);
        struct Thing *door4 = loaded ? get_door_for_position(slab_subtile_center(d4x), slab_subtile_center(d4y)) : INVALID_THING;
        const long sealed_dmg = (thing_exists(door4) && (door4->flags & TAF_ShSealed)) ? apply_damage_to_thing(door4, 500, p) : -1;
        /* Count Mid-size Heroes promoted by HERO_MIDGUARD inside Gauntlet Tier 1 (21..37, 86..98) */
        const uint16_t thresh = (uint16_t)(game.conf.crtr_conf.sprite_size * 150 / 100);
        int total_h = 0, promoted = 0;
        const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
        long guard = 0;
        for (ThingIndex id = list->index; id && ++guard <= THINGS_COUNT;)
        {
            struct Thing *cr = thing_get(id);
            if (thing_is_invalid(cr)) break;
            id = cr->next_of_class;
            if (cr->owner != PLAYER_GOOD || cr->health <= 0) continue;
            int64_t wx, wy;
            world_slab_to_world(subtile_slab(cr->mappos.x.stl.num), subtile_slab(cr->mappos.y.stl.num), &wx, &wy);
            if (wx >= sx0 + 21 && wx <= sx0 + 37 && wy >= sy0 + 86 && wy <= sy0 + 98)
            {
                total_h++;
                if ((cr->flags & TAF_ShCaptain) && cr->sprite_size >= thresh)
                    promoted++;
            }
        }
        mg_total = total_h;
        mg_prom = promoted;
        mg_door = thing_exists(door4) ? 1 : 0;
        mg_sealed = (thing_exists(door4) && (door4->flags & TAF_ShSealed)) ? 1 : 0;
        mg_pre_ok = loaded && thing_exists(door4) && (door4->flags & TAF_ShSealed) && sealed_dmg == 0 &&
            total_h >= 5 && promoted == total_h;
        rt_spwards_kill_heroes_in(sx0 + 21, sy0 + 86, sx0 + 37, sy0 + 98, p, 0);
        stage = 2;
        return;
    }
    if (stage == 2 && t >= 88)
    {
        MapSlabCoord d4x, d4y;
        struct Thing *door4 = world_engine_slab(sx0 + 29, sy0 + 83, &d4x, &d4y) ? get_door_for_position(slab_subtile_center(d4x), slab_subtile_center(d4y)) : INVALID_THING;
        const TbBool opened = !thing_exists(door4) || !(door4->flags & TAF_ShSealed);
        rt_check("midguard_gauntlet", mg_pre_ok && opened,
            "mg_pre %d door4 %d sealed %d midguards %d/%d opened %d", mg_pre_ok, mg_door, mg_sealed, mg_prom, mg_total, opened);
        /* Stage 3: load Twin Master Shielded Doors (29, 44) & (29, 40) + Heart Sanctum (29, 25) */
        world_load_chunks_round_world(sx0 + 29, sy0 + 34, 2);
        stage = 3;
        return;
    }
    if (stage == 3 && t >= 120)
    {
        MapSlabCoord m1x, m1y, m2x, m2y;
        struct Thing *md1 = world_engine_slab(sx0 + 29, sy0 + 44, &m1x, &m1y) ? get_door_for_position(slab_subtile_center(m1x), slab_subtile_center(m1y)) : INVALID_THING;
        struct Thing *md2 = world_engine_slab(sx0 + 29, sy0 + 40, &m2x, &m2y) ? get_door_for_position(slab_subtile_center(m2x), slab_subtile_center(m2y)) : INVALID_THING;
        struct Thing *heart = rt_spwards_heart_at(sx0 + 29, sy0 + 25);
        const long md_dmg = (thing_exists(md1) && thing_exists(md2)) ? (apply_damage_to_thing(md1, 500, p) + apply_damage_to_thing(md2, 500, p)) : -1;
        const long h_dmg = thing_exists(heart) ? apply_damage_to_thing(heart, 500, p) : -1;
        master_pre_ok = thing_exists(md1) && (md1->flags & TAF_ShSealed) &&
            thing_exists(md2) && (md2->flags & TAF_ShSealed) && md_dmg == 0;
        orb_pre_ok = thing_exists(heart) && undead_heart_guarded(heart) && h_dmg == 0;
        world_setpiece_hero_finish_remaining("Keep_of_the_Thorn_Crown");
        const TbBool master_opened = !thing_exists(md1) && !thing_exists(md2);
        const TbBool orb_still_on = thing_exists(heart) && undead_heart_guarded(heart);
        rt_check("master_seal", master_pre_ok && master_opened && orb_still_on,
            "pre_sealed %d master_opened %d orb_still_on %d", master_pre_ok, master_opened, orb_still_on);
        rt_spwards_kill_heroes_in(sx0 + 16, sy0 + 16, sx0 + 42, sy0 + 38, p, 1);
        stage = 4;
        return;
    }
    if (stage == 4 && t >= 132)
    {
        struct Thing *heart = rt_spwards_heart_at(sx0 + 29, sy0 + 25);
        orb_pre_ok = orb_pre_ok && thing_exists(heart) && undead_heart_guarded(heart);
        rt_spwards_kill_heroes_in(sx0 + 16, sy0 + 16, sx0 + 42, sy0 + 38, p, 0);
        stage = 5;
        return;
    }
    if (stage == 5 && t >= 144)
    {
        struct Thing *heart = rt_spwards_heart_at(sx0 + 29, sy0 + 25);
        const TbBool orb_gone = thing_exists(heart) && !undead_heart_guarded(heart);
        const long hit_after = orb_gone ? apply_damage_to_thing(heart, 50, p) : 0;
        rt_check("heart_orb", orb_pre_ok && orb_gone && hit_after > 0,
            "orb_pre %d orb_gone %d dmg_after %ld", orb_pre_ok, orb_gone, hit_after);
        const size_t sz = world_setpiece_wards_save_size();
        TbBool rt_ok = false;
        if (sz > 0)
        {
            uint8_t *b1 = (uint8_t *)malloc(sz);
            uint8_t *b2 = (uint8_t *)malloc(sz);
            if (b1 && b2)
            {
                world_setpiece_wards_save(b1);
                world_setpiece_wards_reset();
                if (world_setpiece_wards_load(b1, sz) && world_setpiece_wards_save_size() == sz)
                {
                    world_setpiece_wards_save(b2);
                    rt_ok = (memcmp(b1, b2, sz) == 0);
                }
            }
            free(b1);
            free(b2);
        }
        rt_check("save_roundtrip", rt_ok, "spw1 bytes %u", (unsigned)sz);
        rt_done();
        stage = 6;
    }
}

static int rt_spcrimson_kill_in(PlayerNumber owner, int64_t x1, int64_t y1, int64_t x2, int64_t y2, PlayerNumber killer)
{
    int killed = 0;
    const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex id = list->index; id && ++guard <= THINGS_COUNT;)
    {
        struct Thing *t = thing_get(id);
        if (thing_is_invalid(t)) break;
        id = t->next_of_class;
        if (t->owner != owner || t->health <= 0 || creature_is_dying(t)) continue;
        int64_t wx, wy;
        world_slab_to_world(subtile_slab(t->mappos.x.stl.num), subtile_slab(t->mappos.y.stl.num), &wx, &wy);
        if (wx >= x1 && wx <= x2 && wy >= y1 && wy <= y2)
        {
            set_creature_level(t, 1);
            kill_creature(t, INVALID_THING, killer, CrDed_NoEffects | CrDed_NoUnconscious);
            killed++;
        }
    }
    return killed;
}

static void rt_spcrimson_server(void)
{
    static int stage = 0;
    static int64_t sx0 = 0, sy0 = 0;
    static PlayerNumber up = -1;
    static TbBool eye_pre_ok = false, mg_pre_ok = false, sanctum_pre_ok = false;
    const PlayerNumber p = rt_human();
    if (p < 0) return;
    const GameTurn t = game.play_gameturn;
    if (stage >= 1 && stage <= 3 && (t % 16) == 2)
        world_load_chunks_round_world(sx0 + 72, sy0 + 224, 3);
    else if (stage >= 4 && stage <= 5 && (t % 16) == 2)
        world_load_chunks_round_world(sx0 + 59, sy0 + 112, 2);
    else if (stage >= 6 && stage <= 8 && (t % 16) == 2)
        world_load_chunks_round_world(sx0 + 59, sy0 + 36, 2);

    if (stage == 0 && t >= 40)
    {
        int w = 0, h = 0, nw = 0, ns = 0;
        if (!world_setpiece_hero_ward_info("Sanctum_of_the_Crimson_Pale", &sx0, &sy0, &w, &h, &nw, &ns))
        {
            world_setpiece_in_box(-320, -320, 320, 320);
            world_setpiece_hero_ward_info("Sanctum_of_the_Crimson_Pale", &sx0, &sy0, &w, &h, &nw, &ns);
        }
        rt_check("size_120x300", w == 120 && h == 300 && nw == 4 && ns == 8,
            "piece %dx%d eyes %d seals %d at (%lld,%lld)", w, h, nw, ns, (long long)sx0, (long long)sy0);
        if (w != 120 || h != 300) { rt_done(); return; }
        /* Stage 1: load Crimson Foyer Blood Pool (59,244) + Eye Room I (86,222) + Shielded Door #1 (59,203) */
        world_load_chunks_round_world(sx0 + 72, sy0 + 224, 3);
        stage = 1;
        return;
    }
    if (stage == 1 && t >= 76)
    {
        /* Find the Black Undead Keeper player slot */
        for (PlayerNumber pl = 0; pl < PLAYERS_COUNT; pl++)
            if (undead_keeper(pl)) { up = pl; break; }
        MapSlabCoord bpx, bpy;
        const TbBool bp_loaded = world_engine_slab(sx0 + 59, sy0 + 244, &bpx, &bpy);
        const struct SlabMap *bps = bp_loaded ? get_slabmap_block(bpx, bpy) : NULL;
        const struct Room *bpr = bp_loaded ? slab_room_get(bpx, bpy) : NULL;
        rt_check("bloody_pools", up >= 0 && bp_loaded && bps && bps->kind == SlbT_BLOODY_POOL &&
            room_exists(bpr) && bloody_fountain_fits(bpr, bpx, bpy),
            "undead_p %d kind %d fountain %d", (int)up, bps ? (int)bps->kind : -1,
            (room_exists(bpr) && bloody_fountain_fits(bpr, bpx, bpy)) ? 1 : 0);
        /* Verify Eye Stalk #1 (86, 222) has TAF_HeartShield (Shield Orb!) & refuses damage while Undead party lives */
        const ThingModel em = (ThingModel)get_id(object_desc, "SCAVENGE_EYE");
        MapSlabCoord ex, ey, d1x, d1y;
        const TbBool e_ok = up >= 0 && em > 0 && world_engine_slab(sx0 + 86, sy0 + 222, &ex, &ey) &&
            world_engine_slab(sx0 + 59, sy0 + 203, &d1x, &d1y);
        struct Thing *eye = e_ok ? get_object_at_subtile_of_model_and_owned_by(slab_subtile_center(ex), slab_subtile_center(ey), em, up) : INVALID_THING;
        struct Thing *door1 = e_ok ? get_door_for_position(slab_subtile_center(d1x), slab_subtile_center(d1y)) : INVALID_THING;
        const long eye_blk = thing_exists(eye) ? apply_damage_to_thing(eye, 500, p) : -1;
        const long door_blk = thing_exists(door1) ? apply_damage_to_thing(door1, 500, p) : -1;
        eye_pre_ok = e_ok && thing_exists(eye) && undead_eye(eye) && undead_heart_guarded(eye) && eye_blk == 0 &&
            thing_exists(door1) && undead_sealed(door1) && door_blk == 0;
        /* Now clear the Undead party in Eye Room I -> Shield Orb on Eye Stalk #1 must dissipate! */
        rt_spcrimson_kill_in(up, sx0 + 74, sy0 + 212, sx0 + 98, sy0 + 232, p);
        stage = 2;
        return;
    }
    if (stage == 2 && t >= 92)
    {
        const ThingModel em = (ThingModel)get_id(object_desc, "SCAVENGE_EYE");
        MapSlabCoord ex, ey;
        struct Thing *eye = (up >= 0 && em > 0 && world_engine_slab(sx0 + 86, sy0 + 222, &ex, &ey))
            ? get_object_at_subtile_of_model_and_owned_by(slab_subtile_center(ex), slab_subtile_center(ey), em, up) : INVALID_THING;
        const TbBool orb_dropped = thing_exists(eye) && !undead_heart_guarded(eye);
        const long hit = orb_dropped ? apply_damage_to_thing(eye, 500, p) : 0;
        eye_pre_ok = eye_pre_ok && orb_dropped && hit > 0 && eye->health <= 0;
        stage = 3;
        return;
    }
    if (stage == 3 && t >= 104)
    {
        MapSlabCoord d1x, d1y;
        struct Thing *door1 = world_engine_slab(sx0 + 59, sy0 + 203, &d1x, &d1y)
            ? get_door_for_position(slab_subtile_center(d1x), slab_subtile_center(d1y)) : INVALID_THING;
        const TbBool unsealed = !thing_exists(door1) || !undead_sealed(door1);
        rt_check("eye_shield_orb", eye_pre_ok && unsealed, "eye_pre %d door1_unsealed %d", eye_pre_ok, unsealed);
        /* Stage 4: load Gauntlet Room 1 (Mid-size Skeletons ONLY) + Room 2 (Mid-size Wights ONLY) + Door #4 (59, 111) */
        world_load_chunks_round_world(sx0 + 59, sy0 + 112, 2);
        stage = 4;
        return;
    }
    if (stage == 4 && t >= 136)
    {
        const ThingModel skel = (ThingModel)get_id(creature_desc, "SKELETON");
        const ThingModel wight = (ThingModel)get_id(creature_desc, "WIGHT");
        const uint16_t thresh = (uint16_t)(game.conf.crtr_conf.sprite_size * 150 / 100);
        int r1_tot = 0, r1_ok = 0, r2_tot = 0, r2_ok = 0;
        const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
        long guard = 0;
        for (ThingIndex id = list->index; id && ++guard <= THINGS_COUNT;)
        {
            struct Thing *cr = thing_get(id);
            if (thing_is_invalid(cr)) break;
            id = cr->next_of_class;
            if (cr->owner != up || cr->health <= 0) continue;
            int64_t wx, wy;
            world_slab_to_world(subtile_slab(cr->mappos.x.stl.num), subtile_slab(cr->mappos.y.stl.num), &wx, &wy);
            if (wx >= sx0 + 44 && wx <= sx0 + 74 && wy >= sy0 + 114 && wy <= sy0 + 130)
            {
                r1_tot++;
                if (cr->model == skel && (cr->flags & TAF_ShCaptain) && cr->sprite_size >= thresh) r1_ok++;
            } else if (wx >= sx0 + 44 && wx <= sx0 + 74 && wy >= sy0 + 94 && wy <= sy0 + 110)
            {
                r2_tot++;
                if (cr->model == wight && (cr->flags & TAF_ShCaptain) && cr->sprite_size >= thresh) r2_ok++;
            }
        }
        MapSlabCoord d4x, d4y;
        struct Thing *door4 = world_engine_slab(sx0 + 59, sy0 + 111, &d4x, &d4y)
            ? get_door_for_position(slab_subtile_center(d4x), slab_subtile_center(d4y)) : INVALID_THING;
        const long d4_blk = (thing_exists(door4) && (door4->flags & TAF_ShSealed)) ? apply_damage_to_thing(door4, 500, p) : -1;
        mg_pre_ok = r1_tot >= 6 && r1_ok == r1_tot && r2_tot >= 5 && r2_ok == r2_tot &&
            thing_exists(door4) && (door4->flags & TAF_ShSealed) && d4_blk == 0;
        rt_spcrimson_kill_in(up, sx0 + 44, sy0 + 114, sx0 + 74, sy0 + 130, p);
        stage = 5;
        return;
    }
    if (stage == 5 && t >= 152)
    {
        MapSlabCoord d4x, d4y;
        struct Thing *door4 = world_engine_slab(sx0 + 59, sy0 + 111, &d4x, &d4y)
            ? get_door_for_position(slab_subtile_center(d4x), slab_subtile_center(d4y)) : INVALID_THING;
        const TbBool opened = !thing_exists(door4) || !(door4->flags & TAF_ShSealed);
        rt_check("midguard_rooms", mg_pre_ok && opened, "mg_pre %d door4_opened %d", mg_pre_ok, opened);
        /* Stage 6: load Twin Master Doors (59, 50) & (59, 46) + Final Vampire Lord Sanctum (59, 23) */
        world_load_chunks_round_world(sx0 + 59, sy0 + 36, 2);
        stage = 6;
        return;
    }
    if (stage == 6 && t >= 188)
    {
        MapSlabCoord m1x, m1y, m2x, m2y;
        struct Thing *md1 = world_engine_slab(sx0 + 59, sy0 + 50, &m1x, &m1y) ? get_door_for_position(slab_subtile_center(m1x), slab_subtile_center(m1y)) : INVALID_THING;
        struct Thing *md2 = world_engine_slab(sx0 + 59, sy0 + 46, &m2x, &m2y) ? get_door_for_position(slab_subtile_center(m2x), slab_subtile_center(m2y)) : INVALID_THING;
        struct Thing *heart = (up >= 0) ? find_players_dungeon_heart(up) : INVALID_THING;
        const ThingModel vl = (ThingModel)get_id(creature_desc, "VAMPIRE_LORD");
        const struct Dungeon *ud = (up >= 0) ? get_dungeon(up) : INVALID_DUNGEON;
        const TbBool has_vl = !dungeon_invalid(ud) && vl > 0 && ud->owned_creatures_of_model[vl] > 0;
        const long md_blk = (thing_exists(md1) && thing_exists(md2)) ? (apply_damage_to_thing(md1, 500, p) + apply_damage_to_thing(md2, 500, p)) : -1;
        const long h_blk = thing_exists(heart) ? apply_damage_to_thing(heart, 500, p) : -1;
        sanctum_pre_ok = has_vl && thing_exists(md1) && (md1->flags & TAF_ShSealed) &&
            thing_exists(md2) && (md2->flags & TAF_ShSealed) && md_blk == 0 &&
            thing_exists(heart) && undead_heart_guarded(heart) && h_blk == 0;
        /* Finish remaining Eye Stalks & Gauntlet rooms -> Twin Master Doors burst open while Heart stays shielded! */
        world_setpiece_hero_finish_remaining("Sanctum_of_the_Crimson_Pale");
        sanctum_pre_ok = sanctum_pre_ok && !thing_exists(md1) && !thing_exists(md2) &&
            thing_exists(heart) && undead_heart_guarded(heart);
        /* Now slay Vampire Lord + Royal Vampires in Final Sanctum -> Heart's Shield Orb must dissipate! */
        rt_spcrimson_kill_in(up, sx0 + 30, sy0 + 10, sx0 + 90, sy0 + 45, p);
        stage = 7;
        return;
    }
    if (stage == 7 && t >= 204)
    {
        struct Thing *heart = (up >= 0) ? find_players_dungeon_heart(up) : INVALID_THING;
        const TbBool orb_gone = thing_exists(heart) && !undead_heart_guarded(heart);
        const long hit_after = orb_gone ? apply_damage_to_thing(heart, 50, p) : 0;
        rt_check("vampire_lord_sanctum", sanctum_pre_ok && orb_gone && hit_after > 0,
            "pre %d orb_gone %d dmg_after %ld", sanctum_pre_ok, orb_gone, hit_after);
        const size_t sz = world_setpiece_wards_save_size();
        TbBool rt_ok = false;
        if (sz > 0)
        {
            uint8_t *b1 = (uint8_t *)malloc(sz);
            uint8_t *b2 = (uint8_t *)malloc(sz);
            if (b1 && b2)
            {
                world_setpiece_wards_save(b1);
                world_setpiece_wards_reset();
                if (world_setpiece_wards_load(b1, sz) && world_setpiece_wards_save_size() == sz)
                {
                    world_setpiece_wards_save(b2);
                    rt_ok = (memcmp(b1, b2, sz) == 0);
                }
            }
            free(b1);
            free(b2);
        }
        rt_check("save_roundtrip", rt_ok, "spw1 bytes %u", (unsigned)sz);
        rt_done();
        stage = 8;
    }
}

static TbBool rt_slab_has_pillar(MapSlabCoord sx, MapSlabCoord sy)
{
    for (MapSubtlCoord dy = 0; dy < STL_PER_SLB; dy++)
        for (MapSubtlCoord dx = 0; dx < STL_PER_SLB; dx++)
            if (get_floor_filled_subtiles_at(slab_subtile(sx, dx), slab_subtile(sy, dy)) > 1)
                return true;
    return false;
}

/* Heart migration through a walled 5x5 Bloody Pool (must go around the fountain and avoid its corner pillars)
 * followed by a forced 1-slab choke across a Treasury's corner pillar slabs (must not get stuck on pillars). */
static void rt_migratepool_server(void)
{
    static int phase = 0;
    static GameTurn leg_start = 0;
    static MapSlabCoord hx0 = 0, hy0 = 0;
    static TbBool hit_fountain = false, hit_pillar = false;
    static long min_fountain_dist = INT32_MAX;
    const PlayerNumber h = rt_human();
    if (h < 0 || game.play_gameturn < 220)
        return;
    const struct Thing *heart = get_player_soul_container(h);
    if (!thing_exists(heart))
        return;
    if (phase == 0)
    {
        if (!rt_heart_slab(h, &hx0, &hy0))
            return;
        const MapSlabCoord fx = hx0 + 5, fy = hy0;
        const MapSlabCoord tx = hx0 + 14, ty = hy0;
        /* Seal north and south of the Bloody Pool so the Heart must traverse the pool room. */
        for (MapSlabCoord sx = hx0 + 2; sx <= hx0 + 8; sx++)
        {
            rt_slab(h, sx, hy0 - 3, SlbT_ROCK);
            rt_slab(h, sx, hy0 + 3, SlbT_ROCK);
        }
        /* Claim entry/exit corridors around the 5x5 Bloody Pool. */
        rt_slab(h, hx0 + 2, hy0, SlbT_CLAIMED);
        for (MapSlabCoord sx = hx0 + 8; sx <= hx0 + 11; sx++)
            rt_slab(h, sx, hy0, SlbT_CLAIMED);
        /* Build the 5x5 Bloody Pool centered at (fx, fy) and destination 1 at (tx, ty). */
        rt_book_room(h, hx0 + 3, hy0 - 2, RoK_BLOODY_POOL, 5);
        for (MapSlabCoord dy = -2; dy <= 2; dy++)
            for (MapSlabCoord dx = -2; dx <= 2; dx++)
            {
                place_slab_type_on_map(SlbT_CLAIMED, slab_subtile_center(tx + dx), slab_subtile_center(ty + dy), h, 0);
                set_slab_explored(h, tx + dx, ty + dy);
            }
        rt_book_room(h, tx - 1, ty - 6, RoK_ENTRANCE, 3);
        for (MapSlabCoord dy = -6; dy <= -3; dy++)
            for (MapSlabCoord dx = -1; dx <= 1; dx++)
                set_slab_explored(h, tx + dx, ty + dy);
        update_navigation_triangulation(slab_subtile(hx0 - 2, 0), slab_subtile(hy0 - 7, 0),
            slab_subtile(tx + 3, 2), slab_subtile(ty + 4, 2));
        for (int i = 0; i < 4; i++)
            rt_make_one(h, "IMP", 1, (i & 1) ? 2 : -2, (i & 2) ? 2 : -2);
        const TbBool has_fountain = bloody_fountain_fits(slab_room_get(fx, fy), fx, fy);
        rt_check("fountain", has_fountain, "pool at (%d,%d)", (int)fx, (int)fy);
        world_migrate_packet(h, 1, slab_subtile_center(tx), slab_subtile_center(ty));
        rt_check("started", world_migrate_state(h) == WMig_Going, "state %d", world_migrate_state(h));
        hit_fountain = false;
        hit_pillar = false;
        min_fountain_dist = INT32_MAX;
        leg_start = game.play_gameturn;
        phase = 1;
        return;
    }
    if (phase == 1)
    {
        const MapSlabCoord fx = hx0 + 5, fy = hy0;
        const MapSlabCoord cur_x = subtile_slab(heart->mappos.x.stl.num);
        const MapSlabCoord cur_y = subtile_slab(heart->mappos.y.stl.num);
        const long pool_x = subtile_coord_center(slab_subtile_center(fx));
        const long pool_y = subtile_coord_center(slab_subtile_center(fy));
        const long dx = (long)heart->mappos.x.val - pool_x;
        const long dy = (long)heart->mappos.y.val - pool_y;
        const long dist = LbSqrL(dx * dx + dy * dy);
        if (dist < min_fountain_dist)
            min_fountain_dist = dist;
        if (bloody_fountain_at(heart->mappos.x.stl.num, heart->mappos.y.stl.num))
            hit_fountain = true;
        if ((cur_x == hx0 + 3 || cur_x == hx0 + 7) && (cur_y == hy0 - 2 || cur_y == hy0 + 2))
            hit_pillar = true;
        if ((world_migrate_state(h) == WMig_None) && game.world_migration[h].moved)
        {
            rt_check("around_fountain", !hit_fountain && min_fountain_dist >= BLOODY_FOUNTAIN_RADIUS,
                "hit_fountain %d min_dist %ld", (int)hit_fountain, min_fountain_dist);
            rt_check("avoid_pillars", !hit_pillar, "hit_pillar %d", (int)hit_pillar);
            rt_check("arrived_pool", true, "arrived in %lu turns", (unsigned long)(game.play_gameturn - leg_start));
            /* Phase 2: forced 1-slab choke through a 3x3 Treasury's NW and SE corner pillar slabs. */
            const MapSlabCoord tx1 = hx0 + 14, ty1 = hy0;
            const MapSlabCoord tx2 = tx1, ty2 = ty1 + 12;
            for (MapSlabCoord sy = ty1 + 3; sy <= ty1 + 9; sy++)
                for (MapSlabCoord sx = tx1 - 3; sx <= tx1 + 3; sx++)
                    rt_slab(h, sx, sy, SlbT_ROCK);
            rt_book_room(h, tx1 - 1, ty1 + 5, RoK_TREASURE, 3);
            /* Enter only at NW corner pillar (tx1-1, ty1+5) and exit only at SE corner pillar (tx1+1, ty1+7). */
            rt_slab(h, tx1, ty1 + 3, SlbT_CLAIMED);
            rt_slab(h, tx1 - 1, ty1 + 3, SlbT_CLAIMED);
            rt_slab(h, tx1 - 1, ty1 + 4, SlbT_CLAIMED);
            rt_slab(h, tx1 + 1, ty1 + 8, SlbT_CLAIMED);
            rt_slab(h, tx1 + 1, ty1 + 9, SlbT_CLAIMED);
            rt_slab(h, tx1, ty1 + 9, SlbT_CLAIMED);
            for (MapSlabCoord dy2 = -2; dy2 <= 2; dy2++)
                for (MapSlabCoord dx2 = -2; dx2 <= 2; dx2++)
                {
                    place_slab_type_on_map(SlbT_CLAIMED, slab_subtile_center(tx2 + dx2), slab_subtile_center(ty2 + dy2), h, 0);
                    set_slab_explored(h, tx2 + dx2, ty2 + dy2);
                }
            rt_book_room(h, tx2 + 4, ty2 - 1, RoK_ENTRANCE, 3);
            for (MapSlabCoord sy = ty1 + 2; sy <= ty2 + 3; sy++)
                for (MapSlabCoord sx = tx1 - 3; sx <= tx2 + 7; sx++)
                    set_slab_explored(h, sx, sy);
            update_navigation_triangulation(slab_subtile(tx1 - 4, 0), slab_subtile(ty1 - 3, 0),
                slab_subtile(tx2 + 8, 2), slab_subtile(ty2 + 4, 2));
            const TbBool nw_pillar = rt_slab_has_pillar(tx1 - 1, ty1 + 5);
            const TbBool se_pillar = rt_slab_has_pillar(tx1 + 1, ty1 + 7);
            rt_check("pillar_choke", nw_pillar && se_pillar, "nw %d se %d", (int)nw_pillar, (int)se_pillar);
            world_migrate_packet(h, 1, slab_subtile_center(tx2), slab_subtile_center(ty2));
            rt_check("started_pillar", world_migrate_state(h) == WMig_Going, "state %d", world_migrate_state(h));
            leg_start = game.play_gameturn;
            phase = 2;
            return;
        }
        if (game.play_gameturn > leg_start + 3000)
        {
            rt_check("around_fountain", !hit_fountain && min_fountain_dist >= BLOODY_FOUNTAIN_RADIUS,
                "hit_fountain %d min_dist %ld", (int)hit_fountain, min_fountain_dist);
            rt_check("avoid_pillars", !hit_pillar, "hit_pillar %d", (int)hit_pillar);
            rt_check("arrived_pool", false, "stuck at (%d,%d) state %d carriers %d",
                (int)heart->mappos.x.stl.num, (int)heart->mappos.y.stl.num,
                world_migrate_state(h), world_migrate_carriers(h));
            rt_done();
        }
        return;
    }
    if (phase == 2)
    {
        const MapSlabCoord ty2 = hy0 + 12;
        if ((world_migrate_state(h) == WMig_None) && (subtile_slab(heart->mappos.y.stl.num) == ty2))
        {
            rt_check("arrived_pillar", true, "arrived in %lu turns", (unsigned long)(game.play_gameturn - leg_start));
            rt_done();
            return;
        }
        if (game.play_gameturn > leg_start + 3500)
        {
            rt_check("arrived_pillar", false, "stuck at (%d,%d) state %d carriers %d",
                (int)heart->mappos.x.stl.num, (int)heart->mappos.y.stl.num,
                world_migrate_state(h), world_migrate_carriers(h));
            rt_done();
        }
    }
}

/* Two connected clients point at different spots by the first Heart.
 * Test the hand submitted to the renderer, including the true-colour row. */
static GameTurn rt_hand_drawn;
static TbBool rt_hand_blue, rt_hand_wrong, rt_hand_contents;

void world_ruletest_allied_hand(PlayerNumber owner, int x, int y, long size, const unsigned char *remap,
    TbBool held, int count, int icons, int cell)
{
    if (!rt_scen() || strcmp(rt_scen()->name,"allyhand")) return;
    if (owner != 1-my_player_number || !players_are_mutual_allies(owner,my_player_number))
        rt_hand_wrong = true;
    if (!rt_hand_drawn) {
        rt_check("scale",size == scale_ui_value(my_player_number ? 96 : 32),
            "viewer %d submits allied Hand size %ld",my_player_number,size);
        unsigned char rgba[1024] = {0};
        const unsigned char pal[768] = {0};
        if (sprite_recolour_row_pal6(remap,pal,rgba))
            for (int i=1; i<256; i++)
                if (rgba[4*i+2] > 160 && rgba[4*i+2] > rgba[4*i]+60) rt_hand_blue = true;
        SYNCLOG("Ally hand: viewer %d sees %d at %d,%d, blue %d",my_player_number,owner,x,y,rt_hand_blue);
    }
    rt_hand_contents = held && count==2 && icons==2 && cell==clamp(scale_ui_value(40),24,min(MyScreenWidth,MyScreenHeight)/10);
    rt_hand_drawn = game.play_gameturn;
}

/* Two real keepers, with the normal invitation event and replicated session. */
static void rt_tradechat_server(void)
{
    static GameTurn start;
    if (!game.world_social.seats[0].online || !game.world_social.seats[1].online) return;
    if (!start) start=game.play_gameturn;
    const GameTurn t=game.play_gameturn-start;
    if (t==130) world_trade_packet(0,WTrSub_Invite<<24,1);
    if (t==200) {
        world_trade_packet(1,WTrSub_AcceptInvite<<24,0);
        world_trade_packet(0,WTrSub_SetGold<<24,25);
    }
    if (t==360) {
        const uint32_t rev=game.world_trade.sessions[0].revision;
        world_trade_packet(0,WTrSub_Accept<<24,rev);
        world_trade_packet(1,WTrSub_Accept<<24,rev);
    }
}

static void rt_tradechat_client(void)
{
    static GameTurn start;
    static struct Event old;
    const struct WorldSocial *ws=world_social_state();
    if (!ws->seats[0].online || !ws->seats[1].online || my_player_number>1) return;
    if (!start) start=game.play_gameturn;
    const GameTurn t=game.play_gameturn-start;
    const struct WorldTradeSession *s=&game.world_trade.sessions[0];
    /* A starting objective can already be visible. It must never be
     * replaced by a second copy of the trade request. */
    const TbBool request_behind=my_visible_event_idx && world_trade_is_event(&game.event[my_visible_event_idx]);
    if (t==160) {
        for (int i=1;i<EVENTS_COUNT;++i) {
            if (game.event[i].owner==my_player_number && world_trade_is_event(&game.event[i])) {
                old=game.event[i];
                activate_event_box(i);
                break;
            }
        }
        rt_check("invite",world_trade_ui_open()==(my_player_number==1) &&
            (!my_visible_event_idx || !world_trade_is_event(&game.event[my_visible_event_idx])),
            "recipient only, no generic event behind request");
    }
    if (t==230) {
        rt_check("panel",s->active && world_trade_ui_open() && !request_behind,"offers without request");
        lbKeyOn[KC_RETURN]=1;
    }
    if (t==234) {
        rt_check("focus",(get_local_user_state()->init_flags&UsrIF_NewMPMessage)!=0,"Enter opens chat over trade");
        snprintf(local_state.mp_message_text,PLAYER_MP_MESSAGE_LEN,"Trade test %d",my_player_number);
    }
    /* Both loopback clients can share one screenshots directory. */
    if (t==250 && my_player_number==1 && getenv("KFX_TEST_LOOPBACK"))
        take_screenshot("scrshots/tradechat.png");
    if (t==265) lbKeyOn[KC_RETURN]=1;
    if (t==290)
        rt_check("sent",!(get_local_user_state()->init_flags&UsrIF_NewMPMessage) &&
            !local_state.mp_message_text[0] && !strncmp(local_state.mp_message_text_last,"Trade test",10) &&
            s->active && s->side[0].gold==25 && world_trade_ui_open(),"chat sent, offer intact");
    if (t==390) {
        if (my_player_number==1) world_trade_event_click(&old);
        rt_check("closed",!s->active && !world_trade_ui_open() && !request_behind,
            "both panels closed, stale event ignored");
        rt_done();
    }
}

/* Two loopback clients, a real alliance and private network messages. */
static void rt_ping_server(void)
{
    static GameTurn start;
    if (!game.world_social.seats[0].online || !game.world_social.seats[1].online) return;
    if (!start) start = game.play_gameturn;
    const GameTurn t = game.play_gameturn-start;
    if (t == 480 || t == 695) {
        set_player_ally_locked(0,1,t == 480);
        set_player_ally_locked(1,0,t == 480);
        world_coop_refresh();
    }
    if (t == 135 || t == 695) {
        set_ally_with_player(0,1,t == 135);
        set_ally_with_player(1,0,t == 135);
    }
}

static int rt_pings_seen(int kind)
{
    int count;
    const struct PingMark *marks = world_ping_marks(LbTimerClock(),&count);
    int n = 0;
    for (int i = 0; i < count; ++i)
        if (kind < 0 || marks[i].ping.kind == kind)
            ++n;
    return n;
}

static void rt_ping_layout(void)
{
    static const int dx[] = {0,1,1,1,0,-1,-1,-1};
    static const int dy[] = {-1,-1,0,1,1,1,0,-1};
    static const int alt[] = {Ping_Danger,Ping_Dig,Ping_Attack,Ping_Buff,Ping_Fortify,Ping_Heal,Ping_Assist,Ping_Scout};
    TbBool layout = world_ping_kind(world_ping_slice(1,1,8),false)==Ping_Here;
    for (int k=0;k<8;k++) {
        const int slice = world_ping_slice(80*dx[k],80*dy[k],8);
        if (slice!=k || world_ping_kind(slice,false)!=k+1 || world_ping_kind(slice,true)!=alt[k]) layout = false;
    }
    rt_check("ping_layout",layout && world_ping_kind(-1,true)==Ping_Here,"eight directions and centre in both views");
}

static void rt_ping_client(void)
{
    const struct WorldSocial *ws = world_social_state();
    if (!ws->seats[0].online || !ws->seats[1].online || !ws->heart_x[0] || my_player_number>1) return;
    static GameTurn start, allied;
    if (!start) start = game.play_gameturn;
    const GameTurn t = game.play_gameturn-start;
    if (t == 50) jump_local_camera_to_position(ws->heart_x[0],ws->heart_y[0]);
    if (t == 60) lbKeyOn[KC_SPACE] = 1;
    if (t == 70) {
        rt_ping_layout();
        rt_check("solo",!world_ping_open() && !world_ping_available(get_local_user()),"unallied");
        lbKeyOn[KC_SPACE] = 0;
    }
    if (!allied && players_are_mutual_allies(0,1)) allied = t;
    if (!allied) return;
    const int n = t-allied;
    if (n == 5) {
        const int x = local_state.engine_window_x+local_state.engine_window_width/2;
        const int y = local_state.engine_window_y+local_state.engine_window_height/2;
        LbMouseSetPositionInitial(x/max(1,pixel_size),y/max(1,pixel_size));
    }
    if (n==15 || n==62 || n==134) lbKeyOn[KC_SPACE] = 1;
    if (n==28) {
        rt_check("open",world_ping_open(),"Space opens the wheel for allies");
        take_screenshot("scrshots/ping-wheel.png");
    }
    if (n==32) world_ping_motion(0,-160);
    if (n==43) take_screenshot("scrshots/ping-danger.png");
    if (n==50 || n==110 || n==160) lbKeyOn[KC_SPACE] = 0;
    if (n==58) rt_check("cancel",!world_ping_open() && !rt_pings_seen(-1),"release cancels");
    if (n==72) world_ping_motion(my_player_number ? -180 : 180,-180);
    if (n==88) lbDisplay.LeftButton = 1;
    if (n==96) LbMouseSetPositionInitial(MyScreenWidth*4/(5*pixel_size),MyScreenHeight/(3*pixel_size));
    if (n==102) rt_check("once",!world_ping_open(),"a click closes even while still holding Space");
    if (n==118) {
        rt_check("share",rt_pings_seen(Ping_Dig)==1 && rt_pings_seen(Ping_Scout)==1 && rt_pings_seen(-1)==2,
            "%d signals, both clients",rt_pings_seen(-1));
        take_screenshot("scrshots/ping-mark.png");
    }
    if (n==145 && !my_player_number) lbDisplay.LeftButton=1;
    if (n==180) rt_check("neutral",rt_pings_seen(Ping_Here)==1,"centre click");
    if (n==390) {
        rt_check("expire",!rt_pings_seen(-1),"markers ended after ten seconds");
        rt_check("coop",world_coop_allies(0,1) && world_ping_available(get_local_user()),"locked co-op alliance");
        struct Thing *imp = thing_get(get_dungeon(my_player_number)->digger_list_start);
        if (thing_exists(imp))
            set_players_packet_action(get_my_player(),PckA_UsePwrOnThing,PwrK_POSSESS,imp->index,0,0);
    }
    if (n==447) lbKeyOn[KC_SPACE] = 1;
    if (n==459) {
        rt_check("possess",get_local_view_type()==PVT_CreatureContrl && world_ping_open(),
            "view %d, wheel %d",get_local_view_type(),world_ping_open());
        world_ping_motion(my_player_number ? 130 : -130,130);
    }
    if (n==469) take_screenshot("scrshots/ping-possession.png");
    if (n==476) lbDisplay.LeftButton=1;
    if (n==490) lbKeyOn[KC_SPACE] = 0;
    if (n==505) {
        rt_check("support",rt_pings_seen(Ping_Heal)==1 && rt_pings_seen(Ping_Buff)==1,
            "heal %d, buff %d",rt_pings_seen(Ping_Heal),rt_pings_seen(Ping_Buff));
        take_screenshot("scrshots/ping-rider.png");
    }
    if (n==575) lbKeyOn[KC_SPACE] = 1;
    if (n==595) {
        lbKeyOn[KC_SPACE] = 0;
        rt_check("unlink",!world_ping_open() && !world_ping_available(get_local_user()) && !rt_pings_seen(-1),
            "breaking the alliance clears current markers");
        rt_done();
    }
}

static void rt_allyhand_server(void)
{
    static GameTurn start;
    if (!game.world_social.seats[0].online || !game.world_social.seats[1].online) return;
    if (!start) start = game.play_gameturn;
    const GameTurn t = game.play_gameturn-start;
    if (t == 175) {
        for (int p=0; p<2; ++p) {
            struct Thing *imp = rt_make_one(p,"IMP",1,2,0);
            struct Thing *troll = rt_make_one(p,"TROLL",1,-2,0);
            if (thing_exists(imp)) place_thing_in_power_hand(imp,p);
            if (thing_exists(troll)) place_thing_in_power_hand(troll,p);
        }
    }
    if (t == 150 || t == 320) {
        set_ally_with_player(0,1,t == 150);
        set_ally_with_player(1,0,t == 150);
    }
}

static void rt_allyhand_client(void)
{
    static GameTurn start, allied, ended;
    const struct WorldSocial *ws = world_social_state();
    if (!ws->seats[0].online || !ws->seats[1].online || !ws->heart_x[0] || my_player_number > 1) return;
    if (!start) start = game.play_gameturn;
    const GameTurn t = game.play_gameturn-start;
    if (t < 70) return;
    const PlayerNumber other = 1 - my_player_number;
    const TbBool team = world_display_colour(my_player_number) == 0 && world_display_colour(other) == 1 &&
        world_display_palette_colour(other) == player_room_colours[1] && world_social_team_index(my_player_number,other) == 0;
    if (t == 70) {
        jump_local_camera_to_position(ws->heart_x[0],ws->heart_y[0]);
        config_keeperfx_apply("ALLY_HAND_SIZE", my_player_number ? "150" : "50");
        rt_check("before",team,"self red, other blue before alliance");
    }
    const int x = local_state.engine_window_x + local_state.engine_window_width * (my_player_number ? 2 : 1) / 3;
    const int y = local_state.engine_window_y + local_state.engine_window_height / 2;
    LbMouseSetPositionInitial(x/max(1,pixel_size),y/max(1,pixel_size));
    if (players_are_mutual_allies(0,1)) {
        if (!allied) {
            allied = t;
            rt_check("hidden",!rt_hand_drawn,"no hand before alliance");
        }
        if (t == allied+100) {
            rt_check("contents",rt_hand_contents,"gripped creature, fixed HUD count and two hand symbols");
            rt_check("allied",team,"alliance leaves both team colours unchanged");
            rt_check("visible",rt_hand_drawn && game.play_gameturn-rt_hand_drawn < 10 && rt_hand_blue,
                "last draw %lu blue %d",(unsigned long)rt_hand_drawn,rt_hand_blue);
            if (getenv("KFX_TEST_LOOPBACK")) {
                char path[64];
                snprintf(path,sizeof(path),"scrshots/allyhand-%d.png",my_player_number);
                take_screenshot(path);
            }
        }
    } else if (allied) {
        if (!ended) ended=t;
        if (t == ended+30) {
            rt_check("after",team,"former ally still blue");
            rt_check("removed", !rt_hand_wrong && rt_hand_drawn && game.play_gameturn-rt_hand_drawn >= 30,
                "hidden after ending alliance");
            rt_done();
        }
    }
}

/* The builtin server supplies the real moving player. The other seat has
 * only a user during the packet exchange and no network connection. */
static void rt_residence_server(void)
{
    const PlayerNumber p = rt_human(), q = 1;
    const GameTurn t = game.play_gameturn;
    if (p != PLAYER0 || t < 100) return;
    struct PlayerInfo *host = get_player(q);
    static ThingIndex heart, raider;
    static MapSlabCoord ox,oy,ax,ay;
    if (t == 100)
    {
        if (player_exists(host)) { rt_check("setup",false,"seat in use"); rt_done(); return; }
        host->id_number = q;
        host->allocflags = PlaF_Allocated | PlaF_Seat;
        host->victory_state = VicS_Undecided;
        world_set_seat_token(q,123);
        world_seat_joined(q);
        heart = find_players_dungeon_heart(p)->index;
        rt_heart_slab(p,&ox,&oy);
    }
    if (t == 200)
    {
        const TbBool setup = rt_heart_slab(q,&ax,&ay) && game.world_social.seats[q].kind == WSoK_Human;
        rt_check("setup",setup,"host %d,%d",ax,ay);
        if (!setup) { rt_done(); return; }
        const size_t size = world_social_save_size();
        uint8_t *data = malloc(size);
        if (!data) { rt_check("colour_save",false,"allocation"); rt_done(); return; }
        world_social_save(data);
        uint32_t old_size;
        memcpy(&old_size,data+1,4);
        const TbBool assigned = world_social_team_index(p,q) == 0 && world_social_team_index(q,p) == 0;
        const TbBool legacy = world_social_load(data,5 + old_size) && world_social_team_index(p,q) == -1;
        const TbBool restored = world_social_load(data,size);
        rt_check("colour_save",assigned && legacy && restored && world_social_team_index(p,q) == 0 &&
            world_social_team_index(q,p) == 0,"old Social accepted and saved order restored for both viewers");
        free(data);
        struct UserState *remote = get_user_state(MAX_NET_USERS-1);
        remote->player_id = q;
        world_keeper_panel_packet(q,(unsigned long)WSoA_Invite<<28,p);
        rt_check("alliance",!game.world_social.invite[p],"unallied request refused");
        world_keeper_panel_packet(q,(unsigned long)WSoA_AcceptToggle<<28,1);
        world_keeper_panel_packet(p,(unsigned long)WSoA_Request<<28,q);
        world_keeper_panel_packet(q,(unsigned long)WSoA_Accept<<28,p);
        world_keeper_panel_packet(p,(unsigned long)WSoA_Relocate<<28,q);
        rt_check("consent",world_social_friends(p,q) && rt_slabs_between(thing_get(heart),ox,oy)<1,
            "no invitation, no move");
        game.hh_dungeon[p] = p+1;
        world_keeper_panel_packet(q,(unsigned long)WSoA_Invite<<28,p);
        rt_check("shared",!game.world_social.invite[p],"a shared Hellhound dungeon cannot be relocated through co-op");
        game.hh_dungeon[p] = 0;
        world_keeper_panel_packet(q,(unsigned long)WSoA_Invite<<28,p);
        rt_check("invite",game.world_social.invite[p]==q+1,"host invited guest");
        struct WorldSocial *ws = &game.world_social;
        const unsigned long place = ((unsigned long)WSoA_Place<<28) | ((unsigned long)(q+1)<<20);
        world_keeper_panel_packet(p,(unsigned long)WSoA_Decline<<28,q);
        rt_check("decline",!ws->invite[p] && !ws->placement[p].host,"declined without moving");
        struct Dungeon *guest = get_players_num_dungeon(p), *inviter = get_players_num_dungeon(q);
        guest->num_things_in_hand++;
        world_keeper_panel_packet(q,(unsigned long)WSoA_Invite<<28,p);
        world_keeper_panel_packet(p,(unsigned long)WSoA_Relocate<<28,q);
        guest->num_things_in_hand--;
        rt_check("hand",!ws->invite[p] && !ws->placement[p].host,"guest must empty their Hand");
        /* Start a raid well away from the old Heart. The normal invasion
         * tracker registers it on the next 16-turn scan. */
        rt_slab(game.neutral_player_num,ox+14,oy,SlbT_PATH);
        struct Coord3d pos = thing_get(heart)->mappos;
        pos.x.val += 14 * COORD_PER_SLB;
        pos.z.val = 0;
        struct Thing *hero = create_creature(&pos,get_id(creature_desc,"ARCHER"),PLAYER_GOOD);
        if (!thing_exists(hero)) {rt_check("raid",false,"cannot create raider"); rt_done(); return;}
        raider = hero->index;
        struct CreatureControl *cc = creature_control_get_from_thing(hero);
        cc->party.original_objective = cc->party.objective = CHeroTsk_AttackEnemies;
        cc->party.target_plyr_idx = p;
        cc->combat_flags = CmbtF_ObjctFight;
        cc->combat.battle_enemy_idx = heart;
        world_keeper_panel_packet(q,(unsigned long)WSoA_Invite<<28,p);
        world_keeper_panel_packet(p,(unsigned long)WSoA_Relocate<<28,q);
        rt_check("defend",!ws->placement[p].host,"Heart targeted on accept");
        cc->combat_flags = 0;
        cc->combat.battle_enemy_idx = 0;
        inviter->num_things_in_hand++;
        world_keeper_panel_packet(q,(unsigned long)WSoA_Invite<<28,p);
        world_keeper_panel_packet(p,(unsigned long)WSoA_Relocate<<28,q);
        inviter->num_things_in_hand--;
        rt_check("host_busy",ws->placement[p].host == q+1,"inviter can keep holding an item");
        rt_check("accept",ws->placement[p].host == q+1 && rt_slabs_between(thing_get(heart),ox,oy)<1,
            "view and cursor only");
        world_keeper_panel_packet(p,place|(ax+70),0x08000000UL|ay);
        rt_check("checking",ws->placement[p].status==WCoop_Checking && !world_slab_loaded(ax+70,ay),
            "waiting for unstreamed ground");
        /* The harness has no second connection. Scope its synthetic user
         * to each packet burst, or it disconnects on the next net update. */
        remote->player_id = PLAYER_NONE;
    }
    if (t == 216)
    {
        struct UserState *remote = get_user_state(MAX_NET_USERS-1);
        remote->player_id = q;
        struct WorldSocial *ws = &game.world_social;
        const unsigned long place = ((unsigned long)WSoA_Place<<28) | ((unsigned long)(q+1)<<20);
        world_keeper_panel_packet(p,place|(ax+70),0x08000000UL|ay);
        rt_check("fog",world_slab_loaded(ax+70,ay) && ws->placement[p].status!=WCoop_Checking &&
            !map_block_revealed(get_map_block_at(slab_subtile_center(ax+70),slab_subtile_center(ay)),p),
            "hidden site loaded %d state %d host %d",world_slab_loaded(ax+70,ay),
            (int)ws->placement[p].status,(int)ws->placement[p].host);
        world_keeper_panel_packet(p,place|ax,ay);
        rt_check("blocked",ws->placement[p].status == WCoop_Blocked && ws->placement[p].host && rt_slabs_between(thing_get(heart),ox,oy)<1,
            "cannot place over host");
        MapSlabCoord px=0,py=0;
        for (int dx = 12; dx <= 30 && !px; dx++)
            for (int dy = -12; dy <= 12; dy++)
            {
                world_keeper_panel_packet(p,place|(ax+dx),0x08000000UL|(ay+dy));
                if (ws->placement[p].status == WCoop_Valid) { px=ax+dx; py=ay+dy; break; }
            }
        rt_check("preview",px && rt_slabs_between(thing_get(heart),ox,oy)<1,"green at %d,%d",px,py);
        if (!px) { rt_done(); return; }
        /* Every click must refer to the precise offset shown in the preview.
         * Keep the Heart fixed so an old green reply cannot mask a new site. */
        const int suggested = ws->placement[p].portal;
        int site = suggested;
        int valid = 0;
        TbBool controls = true, echoed = true;
        const int dir_x[] = {0,-1,0,1}, dir_y[] = {-1,0,1,0};
        int choice = 4; /* north at the minimum distance */
        for (int distance = WORLD_COOP_PORTAL_MIN; distance <= WORLD_COOP_PORTAL_MAX; distance++)
        {
            for (int side = 0; side < 4; ++side)
            {
                int sx,sy;
                world_coop_portal_offset(choice,&sx,&sy);
                if (sx != dir_x[side]*distance || sy != dir_y[side]*distance ||
                    (distance == WORLD_COOP_PORTAL_MIN && world_coop_adjust_portal(choice,-1,false) != choice) ||
                    (distance == WORLD_COOP_PORTAL_MAX && world_coop_adjust_portal(choice,1,false) != choice))
                    controls = false;
                world_keeper_panel_packet(p,place|px,0x08000000UL|((unsigned long)choice<<20)|py);
                if (ws->placement[p].portal != choice || !ws->placement[p].host) echoed = false;
                if (ws->placement[p].status == WCoop_Valid)
                {
                    valid++;
                    if (choice != suggested) site = choice;
                }
                choice = world_coop_adjust_portal(choice,0,true);
            }
            choice = world_coop_adjust_portal(choice,1,false);
        }
        rt_check("portal_controls",controls && world_coop_adjust_portal(choice,-1,false) == choice-4,
            "north, west, south, east, one slab per step with both limits");
        world_keeper_panel_packet(p,place|px,(31UL<<20)|py);
        rt_check("portal_choice",echoed && valid > 1 && site != suggested && !ws->placement[p].portal && ws->placement[p].host &&
            ws->placement[p].status == WCoop_Blocked && rt_slabs_between(thing_get(heart),ox,oy)<1,
            "%d clear sites, suggestion %d, chosen %d, invalid code rejected",valid,suggested,site);
        const unsigned long click_y = (unsigned long)py | ((unsigned long)site<<20);
        world_keeper_panel_packet(p,place|px,0x08000000UL|click_y);
        int dx,dy;
        world_coop_portal_offset(site,&dx,&dy);
        struct SlabMap *proposed = get_slabmap_block(px+dx,py+dy);
        const SlabKind old_kind = proposed->kind;
        proposed->kind = SlbT_GEMS;
        world_keeper_panel_packet(p,place|px,click_y);
        rt_check("portal_recheck",site && ws->placement[p].portal == site && ws->placement[p].status == WCoop_Blocked &&
            old_kind == SlbT_EARTH && proposed->kind == SlbT_GEMS &&
            ws->placement[p].host && rt_slabs_between(thing_get(heart),ox,oy)<1,
            "no move or terrain changes if the previewed Portal site is taken");
        proposed->kind = old_kind;
        /* Change the far corner after approval. A stale green click must
         * never overwrite a resource or a newly claimed slab. */
        struct SlabMap *corner = get_slabmap_block(px+2,py-2);
        const struct SlabMap before = *corner;
        const SlabKind forbidden[] = {SlbT_GOLD,SlbT_DENSEGOLD,SlbT_GEMS,SlbT_ROCK,SlbT_PATH,SlbT_CLAIMED};
        int rejected = 0;
        for (int k = 0; k < 6; k++)
        {
            corner->kind = forbidden[k];
            world_keeper_panel_packet(p,place|px,click_y);
            if (ws->placement[p].status == WCoop_Blocked && ws->placement[p].host && rt_slabs_between(thing_get(heart),ox,oy)<1)
                rejected++;
        }
        *corner = before;
        rt_check("terrain",rejected == 6,"%d of 6 non-dirt footprints rejected on click",rejected);
        world_keeper_panel_packet(p,(unsigned long)WSoA_Decline<<28,q);
        world_keeper_panel_packet(p,place|px,click_y);
        rt_check("cancel",!ws->invite[p] && !ws->placement[p].host && rt_slabs_between(thing_get(heart),ox,oy)<1,
            "cancel revokes placement");
        world_keeper_panel_packet(q,(unsigned long)WSoA_Invite<<28,p);
        world_keeper_panel_packet(p,(unsigned long)WSoA_Relocate<<28,q);
        struct Dungeon *d = get_players_num_dungeon(p);
        struct Thing *escort = rt_make_one(p,"ORC",8,2,3);
        GoldAmount gold = d->total_money_owned;
        int imps = d->num_active_diggers;
        struct Thing *hero = thing_get(raider);
        rt_check("raid",world_raid_present(p) && thing_exists(hero) && ws->placement[p].host == q+1,
            "active raid away from the Heart allows placement");
        if (!thing_exists(hero) || !thing_exists(escort)) {rt_done(); return;}
        struct CreatureControl *cc = creature_control_get_from_thing(hero);
        world_keeper_panel_packet(p,place|px,0x08000000UL|click_y);
        cc->combat_flags = CmbtF_Ranged;
        cc->combat.battle_enemy_idx = escort->index;
        world_keeper_panel_packet(p,place|px,click_y);
        rt_check("recheck",ws->placement[p].host == q+1 && rt_slabs_between(thing_get(heart),ox,oy)<1,
            "combat started by the Heart after acceptance");
        cc->combat_flags = 0;
        cc->combat.battle_enemy_idx = 0;
        world_keeper_panel_packet(p,place|px,click_y);
        rt_check("withdraw",!world_raid_on(p),"old raid no longer pursuing");
        rt_check("escort",thing_exists(escort) && escort->owner==p && rt_slabs_between(escort,px,py)<4 &&
            creature_control_get_from_thing(escort)->exp_level==7,"level 8 Orc moved with the Heart");
        struct Thing *moved = find_players_dungeon_heart(p);
        rt_check("move",thing_exists(moved) && moved->index == heart && rt_slabs_between(moved,px,py)<1 &&
            !game.world_social.invite[p],"same Heart %d distance %.1f",(int)moved->index,rt_slabs_between(moved,ax,ay));
        const struct Room *entry = world_spawn_portal(p);
        const int ex = room_exists(entry) ? subtile_slab(entry->central_stl_x) : 0;
        const int ey = room_exists(entry) ? subtile_slab(entry->central_stl_y) : 0;
        const int reach = abs(ex-px)+abs(ey-py);
        rt_check("owned_portal",room_exists(entry) && entry->owner == p && entry->slabs_count == 9 &&
            get_room_of_role_slabs_count(p,RoRoF_CrPoolSpawn)==9 && reach >= 8 && reach <= 14 &&
            d->max_creatures_attracted == world_rules_creature_cap_with(1),
            "own main Portal at %d,%d after co-op, capacity %d",ex,ey,(int)d->max_creatures_attracted);
        TbBool untouched = site && px+dx == ex && py+dy == ey;
        for (int step = 3; untouched && step < reach-2; step++)
        {
            const struct SlabMap *s = get_slabmap_block(px+step*dx/reach,py+step*dy/reach);
            untouched = s->kind == SlbT_EARTH && slabmap_owner(s) == game.neutral_player_num;
        }
        for (int j = -1; untouched && j <= 1; j++)
            for (int i = -1; untouched && i <= 1; i++)
                untouched = slabmap_owner(get_slabmap_block(ex+i,ey+j)) == p && slab_room_get(ex+i,ey+j) == entry;
        rt_check("portal_dig",untouched && map_block_revealed(get_map_block_at(slab_subtile_center(ex),
            slab_subtile_center(ey)),p),"all 9 tiles owned and visible, diggable gap of %d",reach-5);
        rt_check("ruins",slabmap_owner(get_slabmap_block(ox,oy))==game.neutral_player_num &&
            slabmap_owner(get_slabmap_block(ax,ay))==q,"old centre owner %ld",slabmap_owner(get_slabmap_block(ox,oy)));
        rt_check("retain",gold==d->total_money_owned && imps>0 && imps==d->num_active_diggers,
            "gold %ld/%ld imps %d/%d",(long)gold,(long)d->total_money_owned,imps,d->num_active_diggers);
        const MapSlabCoord move_x = subtile_slab(moved->mappos.x.stl.num), move_y = subtile_slab(moved->mappos.y.stl.num);
        world_keeper_panel_packet(q,(unsigned long)WSoA_Invite<<28,p);
        world_keeper_panel_packet(p,(unsigned long)WSoA_Relocate<<28,q);
        rt_check("cooldown",!game.world_social.placement[p].host && rt_slabs_between(moved,move_x,move_y)<1,
            "second move blocked");
        remote->player_id = PLAYER_NONE;
        host->allocflags |= PlaF_Placeholder;
        world_caretaker_player_left(q);
        world_residence_left(q);
    }
    static long pay;
    if (t == 260)
    {
        rt_check("sleep",world_dormant(q) && !world_caretaker_due(q) && !world_dormant(p),
            "neighbour asleep, mover awake");
        pay = game.pay_day_progress[q];
        struct Room *portal = world_spawn_portal(p);
        if (room_exists(portal)) take_over_room(portal,q);
        rt_check("portal_loss",room_exists(portal) && portal->owner == q && world_test_sleep_save(q),
            "ordinary takeover survives the residence save");
    }
    if (t == 320)
    {
        rt_check("portal_once",!room_exists(world_spawn_portal(p)),"losing a Portal does not grant another");
        /* Pre-fix co-op left neither a Portal nor a saved main entrance. */
        world_spawn_portal_reset(p);
        world_test_sleep_save(q);
    }
    if (t == 360)
    {
        rt_check("pay",pay == game.pay_day_progress[q] && thing_exists(find_players_dungeon_heart(q)),
            "shared terrain loaded, payday %ld/%ld",pay,(long)game.pay_day_progress[q]);
        host->allocflags &= ~PlaF_Placeholder;
        world_residence_return(q);
    }
    if (t == 430)
    {
        const struct Room *restored = world_spawn_portal(p);
        rt_check("portal_legacy",room_exists(restored) && restored->owner == p && restored->slabs_count == 9 &&
            get_room_of_role_slabs_count(p,RoRoF_CrPoolSpawn) == 9,"older move without an entrance gets one Portal");
        rt_check("colour_wake",world_social_team_index(p,q) == 0 && world_social_team_index(q,p) == 0,
            "same colours after alliance, relocation, hibernation and return");
        rt_check("wake",!world_dormant(q) && game.pay_day_progress[q] != pay && thing_exists(find_players_dungeon_heart(q)),
            "payday resumes at home");
    }
    static MapSlabCoord rx,ry;
    static GameTurn returned;
    static int diggers;
    const PlayerNumber r = 2;
    struct PlayerInfo *remote = get_player(r);
    if (t == 450)
    {
        if (player_exists(remote)) { rt_check("archive",false,"extra seat in use"); rt_done(); return; }
        remote->id_number = r;
        remote->allocflags = PlaF_Allocated | PlaF_Seat;
        remote->victory_state = VicS_Undecided;
        world_set_seat_token(r,456);
        world_seat_joined(r);
    }
    if (t == 560)
    {
        if (!rt_heart_slab(r,&rx,&ry)) { rt_check("archive",false,"no distant Heart"); rt_done(); return; }
        diggers = get_players_num_dungeon(r)->num_active_diggers;
        remote->allocflags |= PlaF_Placeholder;
        world_residence_left(r);
    }
    if (t > 600 && !returned && (world_test_archived(r) || t > 4200))
    {
        rt_check("archive",world_test_archived(r) && !world_slab_loaded(rx,ry),
            "frozen %d backed %d",!world_slab_loaded(rx,ry),world_test_archived(r));
        rt_check("save_sleep",world_test_sleep_save(r),"sleep record restored before return");
        remote->allocflags &= ~PlaF_Placeholder;
        world_residence_return(r);
        returned = t;
    }
    static GameTurn expired, rejoined;
    if (returned && t > returned+300 && !expired)
    {
        MapSlabCoord tx=0,ty=0;
        struct Dungeon *d = get_players_num_dungeon(r);
        const TbBool alive = rt_heart_slab(r,&tx,&ty);
        rt_check("restore",alive && tx==rx && ty==ry && diggers && d->num_active_diggers==diggers,
            "restored %d,%d old %d,%d diggers %d/%d",tx,ty,rx,ry,d->num_active_diggers,diggers);
        remote->allocflags |= PlaF_Placeholder;
        world_residence_left(r);
        expired = t;
    }
    if (expired && !rejoined && (world_test_release(r) || t > expired+900))
    {
        world_load_chunks_round(rx,ry,0);
        rt_check("release",world_dormant(r) && world_slab_loaded(rx,ry) &&
            slabmap_owner(get_slabmap_block(rx,ry)) == game.neutral_player_num,"old territory free");
        remote->allocflags &= ~PlaF_Placeholder;
        world_residence_return(r);
        rejoined = t;
    }
    if (rejoined && t > rejoined+300)
    {
        MapSlabCoord tx=0,ty=0;
        const TbBool alive = rt_heart_slab(r,&tx,&ty);
        const int count = get_players_num_dungeon(r)->num_active_diggers;
        rt_check("restart",alive && (tx!=rx || ty!=ry) && count==diggers,
            "new Heart at %d,%d with %d/%d diggers",tx,ty,count,diggers);
        rt_done();
    }
}

/* A second user sharing the built-in owner's Keeper. Exercise the packet dispatch and
 * delayed grab callbacks, then disconnect with a full Hand and a possessed creature. */
static void rt_hellhound_action(NetUserId user, unsigned char action, int arg1, int arg2)
{
    struct Packet *pkt = get_packet(user);
    const struct Packet saved = *pkt;
    memset(pkt, 0, sizeof(*pkt));
    set_packet_action(pkt, action, arg1, arg2, 0, 0);
    process_user_packet(user);
    *pkt = saved;
}

/* Synthetic connections exercise the packet boundary, including a leader
 * whose user number is higher than every one of their guests. */
static void rt_hhlobby_server(void)
{
    const NetUserId leader = MAX_NET_USERS - 1;
    const PlayerNumber h = rt_human();
    if (h < 0 || game.play_gameturn < 120)
        return;
    struct UserState users[HH_TEAM];
    struct PlayerInfo players[HH_TEAM];
    struct WorldSocialSeat seats[HH_TEAM];
    uint32_t targets = 0;
    for (int i = 0; i < HH_TEAM; ++i) {
        const NetUserId u = leader - i;
        const PlayerNumber p = PLAYERS_COUNT - 1 - i;
        struct PlayerInfo *player = get_player(p);
        users[i] = *get_user_state(u);
        players[i] = *player;
        seats[i] = game.world_social.seats[p];
        player->id_number = p;
        player->allocflags = PlaF_Allocated | PlaF_Seat;
        player->victory_state = VicS_Undecided;
        game.world_social.seats[p].online = 1;
        game.world_social.seats[p].kind = WSoK_Human;
        get_user_state(u)->player_id = p;
        get_user_state(u)->view_type = PVT_DungeonTop;
        if (i)
            targets |= (uint32_t)(p + 1) << ((i - 1) * 8);
    }
    const NetUserId g = leader - 1;
    struct HellhoundMember *m = game.hh_members;
    rt_hellhound_action(leader, PckA_Hellhound, HH_Invite, targets);
    const uint32_t key = m[leader].session << 8;
    NetUserId group[HH_TEAM];
    rt_check("invite", hh_members(leader, group) == 4 && m[g].state == HH_Invited && !hh_lobby_open(leader),
        "three invitations, waiting for the first answer");
    rt_hellhound_action(g, PckA_Hellhound, (key + 256) | HH_Accept, 0);
    rt_check("stale", m[g].state == HH_Invited, "stale confirmation ignored");
    rt_hellhound_action(g, PckA_Hellhound, key | HH_Accept, 0);
    rt_hellhound_action(g, PckA_Hellhound, key | HH_Ready, 0);
    rt_check("accept", hh_lobby_open(leader) && hh_lobby_open(g) && !m[g].ready && !hh_can_start(leader),
        "both panels open, no Ready without a role");
    rt_hellhound_action(g, PckA_Hellhound, key | HH_Select, HH_KEEPER);
    rt_check("reserved", m[g].role == 0, "Keeper is not a selectable role");
    rt_hellhound_action(leader, PckA_Hellhound, key | HH_Select, 1);
    rt_hellhound_action(g, PckA_Hellhound, key | HH_Select, 1);
    rt_check("unique", m[leader].role == 1 && !m[g].role, "first request wins the role");
    for (int i = 0; i < HH_TEAM; ++i) {
        const NetUserId u = leader - i;
        rt_hellhound_action(u, PckA_Hellhound, key | HH_Accept, 0);
        rt_hellhound_action(u, PckA_Hellhound, key | HH_Select, i + 1);
        rt_hellhound_action(u, PckA_Hellhound, key | HH_Ready, 0);
    }
    rt_hellhound_action(g, PckA_Hellhound, key | HH_Clear, 0);
    rt_hellhound_action(g, PckA_Hellhound, key | HH_Start, 0);
    rt_check("gate", hh_can_start(leader) && !hh_can_start(g) && m[g].role == 2 && m[g].state == HH_Lobby,
        "four ready, guest cannot change role or start");
    rt_hellhound_action(g, PckA_Hellhound, key | HH_Unready, 0);
    rt_hellhound_action(g, PckA_Hellhound, key | HH_Clear, 0);
    rt_hellhound_action(leader, PckA_Hellhound, key | HH_Start, 0);
    rt_check("unready", !m[g].ready && !m[g].role && m[leader].state == HH_Lobby, "cleared and blocked start");
    rt_hellhound_action(g, PckA_Hellhound, key | HH_Leave, 0);
    rt_check("cancel", !m[g].leader && hh_members(leader, group) == 3 && hh_can_start(leader), "cancel freed the seat");
    rt_hellhound_action(leader, PckA_Hellhound, key | HH_Leave, 0);
    rt_check("close", !m[leader].leader && !m[leader-3].role, "leader closes the group");
    /* Repeat on one Keeper, disconnect the owner first, then both other
       guests. Simulate the same token returning via normal seat recovery. */
    const PlayerNumber p0 = PLAYERS_COUNT - 1;
    const uint64_t owner_token = world_seat_token(p0);
    const uint64_t guest_token = world_seat_token(p0-1);
    world_set_seat_token(p0, 123456);
    world_set_seat_token(p0-1, 456789);
    for (int i = 0; i < HH_TEAM; ++i) {
        const NetUserId u = leader-i;
        m[u] = (struct HellhoundMember){.home=p0-i, .leader=leader, .state=HH_Playing,
            .session=73, .role=i+1, .chosen=i+1};
        get_user_state(u)->player_id = p0;
        if (i)
            game.hh_keeper[u] = p0+1;
    }
    game.hh_owner[p0] = leader;
    const uint32_t active = 73u << 8;
    const NetUserId scout = leader-3, war = leader-2;
    rt_hellhound_action(scout, PckA_WorldPentagramReset, 0, 0);
    const TbBool tree = m[scout].denied_role == HH_Overseer;
    rt_hellhound_action(scout, PckA_WorldKeeperPanel, 1 << 28, 0);
    const TbBool move = m[scout].denied_role == HH_Architect;
    rt_hellhound_action(scout, PckA_WorldLevelFocus, 1, 0);
    const TbBool study = m[scout].denied_role == HH_Overseer;
    rt_hellhound_action(scout, PckA_WorldBossJoin, 0, 0);
    const TbBool boss = m[scout].denied_role == HH_Warlord;
    rt_hellhound_action(scout, PckA_ApplyRoomspaceDigTag, 0, 0);
    rt_check("denied", tree && study && move && boss && m[scout].denied_role == HH_Architect &&
        !m[leader].denied_role && !m[g].denied_role && !m[war].denied_role && !m[leader].request,
        "only the blocked player receives the required role, without a team prompt");
    rt_hellhound_action(war, PckA_SetPlyrState, PSt_CtrlDirect, 0);
    rt_check("possession", m[war].denied_role == HH_Champion && get_user_state(war)->work_state != PSt_CtrlDirect,
        "unauthorized possession stays blocked and names the Champion");
    const uint32_t until = m[scout].denied_until;
    m[scout].denied_until = until - 1;
    rt_hellhound_action(scout, PckA_UndoDigTag, 0, 0);
    const TbBool quiet = m[scout].denied_until == until - 1;
    m[scout].denied_until = game.play_gameturn;
    rt_hellhound_action(scout, PckA_UndoDigTag, 0, 0);
    rt_check("repeat", quiet && m[scout].denied_until == until && until > game.play_gameturn,
        "repeated denied packets are grouped and later attempts give feedback again");
    struct Event event = {0};
    event_initialise_event(&event, COORD_PER_SLB * 10, COORD_PER_SLB * 11, EvKind_CreatrHungry, p0, 0);
    const uint32_t hunger = m[g].alert.id;
    const TbBool private_notice = hunger && !m[leader].alert.kind && !m[war].alert.kind && !m[scout].alert.kind;
    event_initialise_event(&event, COORD_PER_SLB * 10, COORD_PER_SLB * 11, EvKind_CreatrHungry, p0, 0);
    event_initialise_event(&event, 1, 1, EvKind_Breach, p0, 0);
    event_initialise_event(&event, 1, 1, EvKind_TreasureRoomFull, p0, 0);
    event_initialise_event(&event, 1, 1, EvKind_SecretDoorSpotted, p0, 0);
    rt_check("notices", private_notice && hunger == m[g].alert.id && m[g].alert.point.x == 10 &&
        m[leader].alert.kind == EvKind_TreasureRoomFull && m[war].alert.kind == EvKind_Breach &&
        m[scout].alert.kind == EvKind_SecretDoorSpotted, "route four event types to their specialists and group duplicates");
    event_initialise_event(&event, 1, 1, EvKind_HeartAttacked, p0, 0);
    event_initialise_event(&event, 1, 1, EvKind_NewDoor, p0, 0);
    rt_check("heart", m[leader].alert.kind == EvKind_HeartAttacked && m[g].alert.kind == EvKind_HeartAttacked &&
        m[scout].alert.kind == EvKind_HeartAttacked && m[war].alert.kind == EvKind_HeartAttacked,
        "an attack on the Heart overrides routine notices for everyone");
    rt_hellhound_action(leader, PckA_Hellhound, active | HH_Swap, HH_Overseer);
    const uint32_t swap = m[leader].request_id;
    rt_hellhound_action(leader-3, PckA_Hellhound, active | HH_Yes, swap);
    rt_hellhound_action(g, PckA_Hellhound, active | HH_Yes, swap+1);
    const TbBool held = swap && m[leader].role == HH_Architect && m[leader].target == g;
    rt_hellhound_action(g, PckA_Hellhound, active | HH_Yes, swap);
    rt_check("swap", held && !m[leader].request && m[g].chosen == HH_Architect && m[leader].role == HH_Overseer,
        "only the requested teammate may agree to exchange the two roles");
    rt_hellhound_action(leader, PckA_UndoDigTag, 0, 0);
    rt_check("duties", m[leader].denied_role == HH_Architect && !m[g].denied_role && hh_has_role(g, HH_Architect),
        "permission checks follow the role swap without notifying the new Architect");
    rt_hellhound_action(g, PckA_Hellhound, active | HH_Swap, HH_Overseer);
    rt_hellhound_action(leader, PckA_Hellhound, active | HH_Yes, m[leader].request_id);
    rt_hellhound_action(g, PckA_WorldDelete, 0, 0);
    const TbBool guest_blocked = !m[leader].request;
    rt_hellhound_action(leader, PckA_WorldDelete, 0, 0);
    const uint32_t vote = m[leader].request_id;
    rt_hellhound_action(g, PckA_Hellhound, active | HH_Yes, swap);
    const TbBool guarded = guest_blocked && vote && m[leader].request == HH_Delete &&
        m[leader].answer == HH_Yes && !m[g].answer;
    rt_hellhound_action(g, PckA_Hellhound, active | HH_Yes, vote);
    rt_hellhound_action(g, PckA_Hellhound, active | HH_No, vote);
    rt_check("vote", guarded && m[g].answer == HH_Yes && !m[leader-2].answer &&
        !m[leader-3].answer, "owner starts a vote, stale replies and second votes do not count");
    get_player(p0)->roomspace.is_active = true;
    hh_disconnect(leader);
    get_user_state(leader)->player_id = PLAYER_NONE;
    rt_check("backup", !get_player(p0)->roomspace.is_active && hh_has_role(g, HH_Architect) && !m[g].denied_role,
        "the covering Architect inherits permission and no blocked action from the old Architect");
    rt_check("owneraway", !m[g].request && !m[g].answer && m[g].state == HH_Playing && m[g].role == 2 && hh_shared(p0),
        "three stay in the dungeon with their roles");
    rt_check("cover", hh_has_role(g, HH_Architect) && !hh_has_role(leader-2, HH_Architect) &&
        !hh_has_role(leader-3, HH_Architect) && hh_has_role(g, HH_Overseer), "Overseer covers the absent Architect");
    hh_disconnect(leader-2);
    hh_disconnect(leader-3);
    rt_check("sole", hh_request_dungeon(g, HH_Delete) && !m[g].request && m[g].role == HH_KEEPER && hh_has_role(g, HH_Architect) && hh_has_role(g, HH_Champion) &&
        get_player_primary_user(get_player(p0)) == g &&
        get_net_user_player_number(g) == p0, "sole guest has full control of original dungeon");
    get_user_state(leader)->player_id = p0;
    hh_rejoin(leader, p0);
    rt_check("restore", m[g].role == 2 && m[leader].role == 1 && game.hh_owner[p0] == leader &&
        hh_has_role(leader, HH_Warlord) && hh_has_role(g, HH_Champion) && !hh_has_role(g, HH_Architect),
        "original player returns and restores the team roles");
    hh_disconnect(leader);
    get_user_state(leader)->player_id = PLAYER_NONE;
    hh_disconnect(g);
    get_user_state(g)->player_id = PLAYER_NONE;
    const TbBool asleep = !game.hh_owner[p0] && game.hh_dungeon[p0-1] == p0+1 &&
        game.hh_role[p0-1] == HH_Overseer && game.hh_role[p0] == HH_Architect;
    hh_after_load();
    get_user_state(g)->player_id = p0-1;
    hh_rejoin(g, p0-1);
    const TbBool first = m[g].role == HH_KEEPER && get_user_state(g)->player_id == p0 && hh_guest(g);
    get_user_state(leader)->player_id = p0;
    hh_rejoin(leader, p0);
    rt_check("roster", asleep && first && m[g].role == HH_Overseer && m[leader].role == HH_Architect &&
        game.hh_owner[p0] == leader, "guest recovers as Keeper after a full team disconnect and clear of transient state");
    struct HhSeat roster[HH_TEAM];
    const uint32_t live = m[leader].session << 8;
    const unsigned seat = p0-1; /* war's home plus one */
    rt_hellhound_action(g, PckA_Hellhound, live | HH_Remove, seat);
    rt_check("offline", !hh_open_slots(leader) && hh_roster(leader, roster) == HH_TEAM &&
        game.hh_role[p0-2] == HH_Warlord && !hh_is_owner(g) && m[leader].syncing,
        "offline seats keep their roles, non-owners cannot remove them");
    rt_hellhound_action(leader, PckA_Hellhound, live | HH_Remove, seat);
    get_user_state(war)->player_id = p0-2;
    get_user_state(war)->view_type = PVT_DungeonTop;
    rt_hellhound_action(g, PckA_Hellhound, live | HH_Invite, seat);
    rt_hellhound_action(leader, PckA_Hellhound, (live+256) | HH_Invite, seat);
    rt_check("vacancy", !m[war].leader && hh_open_slots(leader) == 1 && !game.hh_dungeon[p0-2],
        "an owner opens a seat without restarting, stale and guest invitations fail");
    rt_hellhound_action(leader, PckA_Hellhound, live | HH_Invite, seat);
    rt_hellhound_action(war, PckA_Hellhound, live | HH_Accept, 0);
    rt_hellhound_action(war, PckA_Hellhound, live | HH_Select, HH_Architect);
    rt_hellhound_action(war, PckA_Hellhound, live | HH_Select, HH_Champion);
    rt_hellhound_action(war, PckA_Hellhound, live | HH_Ready, 0);
    rt_check("candidate", m[war].late && m[war].state == HH_Lobby && !m[war].role && !hh_in_team(war) &&
        !hh_open_slots(leader) && hh_members(leader, group) == 2 && !hh_guest(war),
        "a candidate cannot take a reserved role, read team chat or vote");
    rt_hellhound_action(war, PckA_Hellhound, live | HH_Select, HH_Warlord);
    rt_hellhound_action(war, PckA_Hellhound, live | HH_Ready, 0);
    rt_hellhound_action(leader, PckA_Hellhound, live | HH_Remove, seat);
    rt_check("late", !m[war].late && m[war].state == HH_Playing && hh_guest(war) &&
        hh_members(leader, group) == 3 && !hh_has_role(leader, HH_Warlord) && game.hh_role[p0-2] == HH_Warlord,
        "ready joins live play and reassigns duties, an old offline remove cannot evict a live member");
    rt_hellhound_action(leader, PckA_Hellhound, live | HH_Remove, seat | ((uint32_t)war<<8));
    rt_check("kick", !m[war].leader && !hh_guest(war) && get_user_state(war)->player_id == p0-2 &&
        !game.hh_dungeon[p0-2] && hh_open_slots(leader) == 1, "removed member returns to the original dungeon");
    hh_leave(leader);
    rt_check("forget", !game.hh_dungeon[p0-1] && !game.hh_dungeon[p0] && !game.hh_role[p0-1],
        "ending shared play removes the saved team");
    world_set_seat_token(p0-1, guest_token);
    world_set_seat_token(p0, owner_token);
    for (int i = 0; i < HH_TEAM; ++i) {
        const PlayerNumber p = PLAYERS_COUNT - 1 - i;
        *get_user_state(leader-i) = users[i];
        *get_player(p) = players[i];
        game.world_social.seats[p] = seats[i];
    }
    rt_done();
}

static void rt_hellhound_server(void)
{
    const PlayerNumber p = rt_human();
    const NetUserId host = builtin_server_owner_user(), guest = MAX_NET_USERS - 1;
    if (p < 0 || host <= 0 || game.play_gameturn < 120)
        return;
    struct PlayerInfo *player = get_player(p);
    struct UserState *owner = get_user_state(host);
    struct UserState *partner = get_user_state(guest);
    /* The first two Heart animations block the owner's Hand. The client
       may join less than 32 turns before the server reaches turn 120. */
    if (owner->instance_num == PI_HeartZoom || owner->instance_num == PI_HeartZoomOut)
        return;
    if (partner->player_id != PLAYER_NONE)
        return;
    UserPreferences prefs = {0};
    const uint64_t token = world_seat_token(p);
    char name[sizeof(player->player_name)];
    memcpy(name, player->player_name, sizeof(name));
    owner->dungeon_camera.x += COORD_PER_STL;
    const int x = owner->dungeon_camera.x;
    game.hh_owner[p] = host;
    game.hh_keeper[guest] = p + 1;
    game.hh_members[host] = (struct HellhoundMember){.leader=host, .home=p, .state=HH_Playing};
    game.hh_members[guest] = (struct HellhoundMember){.leader=host, .home=PLAYER_NONE, .state=HH_Playing};
    seat_network_user(guest, p, prefs);
    partner->dungeon_camera.x += 2 * COORD_PER_STL;
    rt_check("share", get_user_player(guest) == player && get_user_player(host) == player &&
        get_player_primary_user(player) == host && world_seat_token(p) == token && strcmp(player->player_name, name) == 0 &&
        owner->dungeon_camera.x == x && partner->dungeon_camera.x != x, "two users, one seat, owner and camera preserved");
    rt_give(p, "FLY", 1, 1);
    rt_give(p, "TROLL", 1, 1);
    struct Thing *a = rt_find_creature(p, "FLY", 1);
    struct Thing *b = rt_find_creature(p, "TROLL", 1);
    if (!a || !b)
    {
        rt_check("hands", false, "could not make test creatures");
        rt_done();
        return;
    }
    game.hh_members[host].role = HH_Architect;
    game.hh_members[guest].role = HH_Champion;
    rt_hellhound_action(guest, PckA_SetPlyrState, PSt_BuildRoom, RoK_TREASURE);
    rt_hellhound_action(host, PckA_SetPlyrState, PSt_CtrlDirect, PwrK_POSSESS);
    rt_check("specialists", partner->work_state != PSt_BuildRoom && owner->work_state != PSt_CtrlDirect,
        "only the Architect can enter build mode and only the Champion can possess");
    rt_hellhound_action(guest, PckA_SetPlyrState, PSt_CtrlDungeon, 0);
    rt_hellhound_action(host, PckA_SetPlyrState, PSt_CtrlDungeon, 0);
    rt_hellhound_action(host, PckA_SetPlyrState, PSt_CallToArms, PwrK_CALL2ARMS);
    rt_hellhound_action(guest, PckA_SetPlyrState, PSt_CastPowerOnSubtile, PwrK_MKDIGGER);
    rt_check("casts", owner->work_state != PSt_CallToArms && partner->work_state != PSt_CastPowerOnSubtile,
        "combat powers and worker spells both check the caster");
    rt_hellhound_action(guest, PckA_SetPlyrState, PSt_CtrlDungeon, 0);
    rt_hellhound_action(host, PckA_SetPlyrState, PSt_CtrlDungeon, 0);
    const NetUserId acting = set_acting_user(guest);
    /* A map click uses the current Hand target without a pick-up packet.
       Looking at the same creature must not produce an error. */
    game.hh_members[guest].denied_role = HH_Any;
    const ThingIndex previous_target = partner->thing_under_hand;
    partner->thing_under_hand = b->index;
    const TbBool hover = !can_thing_be_picked_up_by_player(b, p) && !game.hh_members[guest].denied_role;
    const TbResult pickup = use_power_hand(p, b->mappos.x.stl.num, b->mappos.y.stl.num, 0);
    partner->thing_under_hand = previous_target;
    rt_check("creatures", hover && pickup == Lb_FAIL && game.hh_members[guest].denied_role == HH_Overseer,
        "Champion gets an Overseer error on a creature pickup attempt, never on hover");
    set_acting_user(acting);
    /* Use a walking worker. The two newly created creatures are still spawning. */
    struct Thing *walking = thing_get(get_dungeon(p)->digger_list_start);
    rt_hellhound_action(guest, PckA_UsePwrOnThing, PwrK_POSSESS, walking->index);
    const TbBool entering = partner->instance_num == PI_DirctCtrl;
    game.hh_members[host].role = HH_Champion;
    game.hh_members[guest].role = HH_Architect;
    hh_change_duties(guest);
    rt_check("handoff", entering && partner->instance_num != PI_DirctCtrl && !partner->influenced_thing_idx &&
        !(partner->init_flags & UsrIF_KeyboardInputDisabled) && walking->active_state != CrSt_ManualControl,
        "Champion swap during entry %d, instance %d, target %d, input flags %u, state %d", entering,
        partner->instance_num, partner->influenced_thing_idx, (unsigned)partner->init_flags, walking->active_state);
    /* Exercise conflict resolution with two authorized inputs. The lobby
       still prevents selecting the same specialist twice. */
    game.hh_members[host].role = game.hh_members[guest].role = HH_Overseer;
    rt_hellhound_action(host, PckA_UsePwrHandPick, a->index, 0);
    rt_hellhound_action(guest, PckA_UsePwrHandPick, b->index, 0);
    for (int i = 0; i < 12; ++i)
    {
        process_user_instance(host);
        process_user_instance(guest);
    }
    rt_check("hands", get_first_thing_in_power_hand(player) == a && game.hh_count[guest] == 1 &&
        game.hh_items[guest][0] == b->index && thing_is_in_power_hand_list(b, p) &&
        thing_is_picked_up(a) && thing_is_picked_up(b), "owner holds %d/%d, partner holds %d/%d",
        power_hand_item(p, 0), a->index, game.hh_items[guest][0], b->index);
    struct Dungeon *dungeon = get_dungeon(p);
    const struct Thing *heart = get_player_soul_container(p);
    game.hh_members[host].role = game.hh_members[guest].role = HH_Architect;
    const MapSlabCoord x0 = subtile_slab(heart->mappos.x.stl.num) + 6;
    const MapSlabCoord y0 = subtile_slab(heart->mappos.y.stl.num);
    struct RoomSpace queue = {0};
    queue.is_roomspace_a_box = true;
    queue.width = 2;
    queue.height = 1;
    queue.left = x0;
    queue.right = x0 + 1;
    for (int k = 0; k < 2; ++k)
    {
        queue.top = queue.bottom = y0 + k * 3;
        rt_slab(p, x0, queue.top, SlbT_CLAIMED);
        rt_slab(p, x0 + 1, queue.top, SlbT_CLAIMED);
        keeper_start_roomspace(k ? guest : host, &queue, RoK_TREASURE);
    }
    const long before = dungeon->total_money_owned;
    update_roomspaces();
    const struct Room *one = slab_room_get(x0, y0);
    const struct Room *two = slab_room_get(x0, y0 + 3);
    rt_check("building", !room_is_invalid(one) && !room_is_invalid(two) && one->kind == RoK_TREASURE &&
        two->kind == RoK_TREASURE && one->owner == p && two->owner == p &&
        player->roomspace.is_active && game.hh_build[guest].is_active &&
        before - dungeon->total_money_owned == 2 * get_room_kind_stats(RoK_TREASURE)->cost,
        "two Treasury slabs in one turn, shared gold %ld to %ld", before, (long)dungeon->total_money_owned);
    game.hh_members[host].role = game.hh_members[guest].role = HH_Champion;
    /* Two workers already walking in this dungeon, just like the possession shortcut. */
    struct Thing *c = thing_get(dungeon->digger_list_start);
    struct Thing *d = NULL;
    for (ThingIndex i = get_list_for_thing_class(TCls_Creature)->index, n = 0; i && n < THINGS_COUNT; ++n)
    {
        struct Thing *worker = thing_get(i);
        if (!thing_exists(worker))
            break;
        if (worker != c && worker->owner == p && creature_is_for_dungeon_diggers_list(worker) &&
            can_cast_spell(p, PwrK_POSSESS, worker->mappos.x.stl.num, worker->mappos.y.stl.num, worker, CastChk_Default))
        {
            d = worker;
            break;
        }
        i = worker->next_of_class;
    }
    if (thing_exists(c) && d)
    {
        rt_hellhound_action(host, PckA_UsePwrOnThing, PwrK_POSSESS, c->index);
        rt_hellhound_action(guest, PckA_UsePwrOnThing, PwrK_POSSESS, c->index);
        rt_check("conflict", owner->instance_num == PI_DirctCtrl && partner->instance_num != PI_DirctCtrl &&
            !can_thing_be_picked_up_by_player(c, p), "first possession wins during zoom, instances %d %d",
            owner->instance_num, partner->instance_num);
        rt_hellhound_action(guest, PckA_UsePwrOnThing, PwrK_POSSESS, d->index);
        for (int i = 0; i < 20; ++i)
        {
            process_user_instance(host);
            process_user_instance(guest);
        }
    }
    else
        rt_check("conflict", false, "no worker pair for possession, power available %d", is_power_available(p, PwrK_POSSESS));
    rt_check("possession", thing_exists(c) && d && owner->controlled_thing_idx == c->index && partner->controlled_thing_idx == d->index &&
        !can_thing_be_picked_up_by_player(d, p), "controllers %d %d", owner->controlled_thing_idx, partner->controlled_thing_idx);
    /* The two riders must not be able to ping as each other, even
     * though they share the same Keeper. Use mismatched input coordinates. */
    rt_ping_layout();
    game.hh_members[guest].session = game.hh_members[host].session = 17;
    struct WorldPing signal = {.keeper=p, .session=17, .kind=Ping_Heal, .possessed=1};
    const TbBool heal = d && world_ping_link(guest,host) && world_ping_resolve(guest,&signal) &&
        signal.sender == guest && signal.x == d->mappos.x.val && signal.y == d->mappos.y.val;
    signal.kind = Ping_Buff;
    const TbBool buff = c && world_ping_resolve(host,&signal) && signal.sender == host &&
        signal.x == c->mappos.x.val && signal.y == c->mappos.y.val;
    signal.kind = Ping_Missing;
    const TbBool restricted = !world_ping_resolve(host,&signal);
    signal.kind = Ping_Way;
    rt_check("ping_rider",heal && buff && restricted && !world_ping_resolve(guest,&signal),
        "shared dungeon, distinct creature positions, heal %d buff %d",heal,buff);
    signal.kind = Ping_Heal;
    game.hh_members[guest].session = 18;
    rt_check("ping_privacy",!world_ping_link(guest,host) && !world_ping_resolve(guest,&signal),
        "different team sessions cannot exchange pings or reuse stale requests");
    game.hh_members[guest].session = game.hh_members[host].session = 0;
    rt_hellhound_action(guest, PckA_WorldDelete, 0, 0);
    rt_check("owner", get_player_soul_container(p) == heart && player_exists(player) && !world_seat_deleted(p),
        "partner cannot delete the shared dungeon");
    rt_hellhound_action(guest, PckA_QuitToMainMenu, 0, 0);
    rt_check("leave", partner->player_id == PLAYER_NONE && owner->player_id == p && player->roomspace.is_active &&
        !hh_guest(guest) && !game.hh_build[guest].is_active && !thing_is_picked_up(b) &&
        !(player->display_flags & PlaF6_PlyrHasQuit) &&
        get_first_thing_in_power_hand(player) == a && c && d && owner->controlled_thing_idx == c->index &&
        !flag_is_set(d->alloc_flags, TAlF_IsControlled), "guest %d, partner held %d, owner held %d, controller %d",
        (int)partner->player_id, (int)thing_is_picked_up(b), (int)power_hand_item(p, 0), (int)owner->controlled_thing_idx);
    update_roomspaces();
    rt_check("finish", !room_is_invalid(slab_room_get(x0 + 1, y0)) && room_is_invalid(slab_room_get(x0 + 1, y0 + 3)),
        "only the owner's second slab was built");
    game.hh_owner[p] = host;
    game.hh_keeper[guest] = p + 1;
    game.hh_members[host] = (struct HellhoundMember){.leader=host, .home=p, .state=HH_Playing};
    game.hh_members[guest] = (struct HellhoundMember){.leader=host, .home=PLAYER_NONE, .state=HH_Playing};
    seat_network_user(guest, p, prefs);
    const NetUserId previous = set_acting_user(guest);
    const TbBool empty = power_hand_is_empty(player);
    set_acting_user(previous);
    rt_check("rejoin", empty && !partner->controlled_thing_idx && !user_build_queue(guest)->is_active &&
        world_seat_token(p) == token && get_first_thing_in_power_hand(player) == a && c && owner->controlled_thing_idx == c->index,
        "partner rejoined with fresh controls, same Keeper and owner");
    /* The player's own Hand remains separate while the teammate carries them. */
    game.hh_members[guest].role = game.hh_members[guest].chosen = HH_Champion;
    game.hh_members[host].role = game.hh_members[host].chosen = HH_Architect;
    set_acting_user(guest);
    const TbBool summon_denied = !can_cast_spell(p, PwrK_MKDIGGER, heart->mappos.x.stl.num, heart->mappos.y.stl.num,
        INVALID_THING, CastChk_SkipAvailiabilty);
    set_acting_user(previous);
    rt_hellhound_action(guest, PckA_UsePwrHandPick, c->index, 0);
    for (int i = 0; i < 12; ++i)
        process_user_instance(guest);
    rt_check("imps", summon_denied && !thing_is_picked_up(c) && !game.hh_count[guest] &&
        owner->controlled_thing_idx == c->index, "only the Architect can summon or pick up an Imp");
    game.hh_members[guest].role = game.hh_members[guest].chosen = HH_Architect;
    game.hh_members[host].role = game.hh_members[host].chosen = HH_Champion;
    if (thing_exists(c)) {
        rt_hellhound_action(guest, PckA_UsePwrHandPick, c->index, 0);
        for (int i = 0; i < 12; ++i)
            process_user_instance(guest);
    }
    rt_check("held", game.hh_members[host].carrier == guest && thing_exists(c) && thing_is_picked_up(c) && game.hh_count[guest] == 1 &&
        game.hh_items[guest][0] == c->index && owner->controlled_thing_idx == c->index &&
        get_user_view_type(host) == PVT_CreatureContrl && get_first_thing_in_power_hand(player) == a,
        "the teammate carries the possessed creature without ejecting the player");
    process_user_leave_game_packet(guest);
    rt_check("release", !game.hh_members[host].carrier && thing_exists(c) && !thing_is_picked_up(c) && !game.hh_count[guest] &&
        owner->controlled_thing_idx == c->index && (c->alloc_flags & TAlF_IsControlled),
        "carrier disconnect returns the creature under its original control");
    rt_check("solodelete", !hh_request_dungeon(host, HH_Delete), "sole owner needs no team vote");
    game.hh_keeper[guest] = p + 1;
    game.hh_members[guest] = (struct HellhoundMember){.leader=host, .home=PLAYER_NONE, .state=HH_Playing,
        .chosen=HH_Architect, .role=HH_Architect};
    game.hh_members[host].role = HH_Champion;
    seat_network_user(guest, p, prefs);
    rt_hellhound_action(guest, PckA_UsePwrHandPick, c->index, 0);
    for (int i = 0; i < 12; ++i)
        process_user_instance(guest);
    const TbBool carried = game.hh_members[host].carrier == guest;
    world_user_leaves_creature(host);
    rt_check("exit", carried && !game.hh_members[host].carrier && !owner->controlled_thing_idx &&
        thing_is_picked_up(c) && game.hh_items[guest][0] == c->index && !(c->alloc_flags & TAlF_IsControlled),
        "rider can leave while held, and the creature remains in the teammate's Hand");
    release_hellhound_guest_hands(p == 0 ? 1 : 0);
    const TbBool still_held = game.hh_count[guest] == 1 && thing_is_picked_up(c);
    release_hellhound_guest_hands(p);
    rt_check("defeat", still_held && !game.hh_count[guest] && !thing_is_picked_up(c) &&
        get_first_thing_in_power_hand(player) == a, "defeat returns guest Hands only for the affected dungeon");
    process_user_leave_game_packet(guest);
    rt_done();
}

static const struct RtScenario rt_scenarios[] = {
    {"residence", rt_residence_server, NULL, NULL},
    {"hhlobby",rt_hhlobby_server,NULL,NULL},
    {"hellhound",rt_hellhound_server,NULL,NULL},
    {"migratepool",rt_migratepool_server,NULL,NULL},
    {"migrateforest",rt_migrateforest_server,NULL,NULL},
    {"grassclaim",rt_grassclaim_server,NULL,NULL},
    {"forestroads",rt_forestroads_server,rt_forestroads_client,NULL},
    {"allyheart",rt_allyheart_server,NULL,NULL},
    {"coop",rt_coop_server,NULL,NULL},
    {"ambush",rt_ambush_server,NULL,NULL},
    {"vault",rt_vault_server,NULL,NULL},
    {"castle",rt_castle_server,NULL,NULL},
    {"rescue",rt_rescue_server,NULL,NULL},
    {"objectives",rt_objectives_server,NULL,NULL},
    {"ritual",rt_ritual_server,NULL,NULL},
    {"stronghold", rt_stronghold_server, rt_stronghold_client, NULL},
    {"blood", rt_blood_server, NULL, NULL},
    {"undead", rt_undead_server, rt_undead_client, NULL},
    {"gloamspire", rt_undead_server, rt_undead_client, NULL},
    {"raidmarch", rt_raidmarch_server, NULL, NULL},
    {"raids", rt_raids_server, rt_raids_client, NULL},
    {"assistweb",rt_assistweb_server,NULL,NULL},
    {"assistswarm",rt_assistswarm_server,NULL,NULL},
    {"assistclaims",rt_assistclaims_server,NULL,NULL},
    {"gatehunt",rt_gatehunt,NULL,NULL},
    {"keepercolours",NULL,rt_keepercolours,NULL},
    {"allyscale",NULL,rt_allyscale,NULL},
    {"hudheart",rt_hudheart_server,rt_hudheart_client,NULL},
    {"idlewrap",rt_idlewrap,NULL,NULL},
    {"editboxes",NULL,rt_editboxes,NULL},
    {"digpace",rt_digpace,NULL,NULL},
    {"firetroll",rt_fire_troll,NULL,NULL},
    {"stranded",rt_stranded,NULL,NULL},
    {"creatureicons",rt_creature_icons,NULL,NULL},
    {"poolview",rt_pool_view,NULL,NULL},
    {"poolobstacle", rt_pool_obstacle, NULL, NULL},
    {"trades",rt_trades,NULL,NULL},
    {"mixedbooks",rt_mixedbooks,NULL,NULL},
    {"bloodsouls",rt_bloodsouls,NULL,NULL},
    {"bloodpool",rt_blood_pool,NULL,NULL},
    {"assistfees",rt_assistfees,NULL,NULL},
    {"gravehold",rt_gravehold,NULL,NULL},
    {"gravetimeout",rt_gravehold,NULL,NULL},
    {"undeadplayer",rt_undead_player,rt_undead_player_client,NULL},
    {"creatureavail",rt_creatureavail_server,NULL,NULL},
    {"claimrooms",rt_claimrooms_server,NULL,NULL},
    {"circlebooks",rt_circlebooks_server,NULL,NULL},
    {"assistbooks",rt_assistbooks_server,NULL,NULL},
    {"assistfork",rt_assistfork_server,NULL,NULL},
    {"assistblind",rt_assistfork_server,NULL,NULL},
    {"speclipse",rt_eclipse_server,NULL,NULL},
    {"sppassage",rt_eclipse_passage_server,NULL,NULL},
    {"spkeys",rt_keys_server,rt_keys_client,NULL},
    {"spassault",rt_spassault_server,NULL,NULL},
    {"splion",rt_lion_server,NULL,NULL},
    {"speclipseview",rt_eclipseview_server,NULL,NULL},
    {"spseekview",rt_seekview_server,rt_seekview_client,NULL},
    {"spseek",rt_seek_server,NULL,NULL},
    {"spfive",rt_spfive_server,rt_spfive_client,NULL},
    {"spcinder",rt_spcinder_server,NULL,NULL},
    {"spwards",rt_spwards_server,NULL,NULL},
    {"spendgame",rt_spendgame_server,NULL,NULL},
    {"spthorn",rt_spthorn_server,NULL,NULL},
    {"spcrimson",rt_spcrimson_server,NULL,NULL},
    {"assistsight",rt_assistsight_server,NULL,NULL},
    {"assiststudy",rt_assiststudy_server,NULL,NULL},
    {"assistcamp",rt_assistcamp_server,NULL,NULL},
    {"assistsally",rt_assistcamp_server,NULL,NULL},
    {"assistraid",rt_assistraid_server,NULL,NULL},
    {"assistline",rt_assistline_server,NULL,NULL},
    {"assistbell",rt_assistbell_server,NULL,NULL},
    {"assistevac",rt_assistevac_server,NULL,NULL},
    {"assistedge",rt_assistedge_server,NULL,NULL},
    {"assistrelief",rt_assistrelief_server,NULL,NULL},
    {"assistwatch",rt_assistwatch_server,NULL,NULL},
    {"assiststream",rt_assiststream_server,NULL,NULL},
    {"assistreach",rt_assistreach_server,NULL,NULL},
    {"assistswitch",rt_assistswitch_server,NULL,NULL},
    {"assistbend",rt_assistbend_server,NULL,NULL},
    {"assiststore",rt_assiststore_server,NULL,NULL},
    {"assistgems",rt_assistgems_server,NULL,NULL},
    {"assisthaul",rt_assisthaul_server,NULL,NULL},
    {"assistrecover",rt_assistrecover_server,NULL,NULL},
    {"assistmine",rt_assistmine_server,NULL,NULL},
    {"assistincome",rt_assistincome_server,NULL,NULL},
    {"assistrescue",rt_assault_server,NULL,NULL},
    {"assistflank",rt_assault_server,NULL,NULL},
    {"assistvoyage",rt_assistvoyage_server,NULL,NULL},
    {"assistvault",rt_assistvault_server,NULL,NULL},
    {"assistcastle",rt_assistcastle_server,NULL,NULL},
    {"assistpool",rt_assistcastle_server,NULL,NULL},
    {"assistboulder",rt_assault_server,NULL,NULL},
    {"assistbreach",rt_assault_server,NULL,NULL},
    {"assistpay",rt_assault_server,NULL,NULL},
    {"assistpost",rt_assault_server,NULL,NULL},
    {"assistfort",rt_assault_server,NULL,NULL},
    {"assistfield", rt_assistfield_server, NULL, NULL},
    {"assistrest",rt_assistrest_server,NULL,NULL},
    {"assiststand",rt_assiststand_server,NULL,NULL},
    {"assistcrown",rt_assiststand_server,NULL,NULL},
    {"assisttriage",rt_assisttriage_server,NULL,NULL},
    {"assistguard",rt_assistguard_server,NULL,NULL},
    {"assistplan", rt_assistplan_server, NULL, NULL},
    {"assistimp", rt_assistimp_server, NULL, NULL},
    {"assistoptions", rt_assistoptions_server, NULL, NULL},
    {"lairsize", rt_lairsize_server, NULL, NULL},
    {"handrange", rt_handrange_server, NULL, NULL},
    {"migrate", rt_migrate_server, NULL, NULL},
    {"migratenl", rt_migrate_server, NULL, NULL},
    {"siege", rt_siege_server, rt_siege_client, NULL},
    {"siegeretry", rt_siegeretry_server, NULL, NULL},
    {"siegeskip", rt_siegeskip_server, rt_siegeskip_client, NULL},
    {"siegecamp", rt_siegecamp_server, rt_siegecamp_client, NULL},
    {"siegeroles", rt_siegeroles_server, NULL, NULL},
    {"wild", rt_wild_server, NULL, rt_wild_spawned},
    {"archipelago", rt_archipelago_server, NULL, NULL},
    {"deathmatch", rt_deathmatch_server, NULL, NULL},
    {"customworld", rt_customworld_server, NULL, NULL},
    {"gemcircles", rt_gemcircles_server, NULL, NULL},
    {"biome", rt_biome_server, rt_biome_client, NULL},
    {"biome9", rt_biome_server, rt_biome_client, NULL},
    {"workshop", rt_workshop_server, NULL, NULL},
    {"levels", rt_levels_server, NULL, NULL},
    {"names", rt_names_server, rt_names_client, NULL},
    {"profiles", rt_profiles, rt_profiles, NULL},
    {"social", rt_social, rt_social, NULL},
    {"recovery", rt_recovery, rt_recovery, NULL},
    {"online", NULL, rt_online_client, NULL},
    {"save", rt_save_server, NULL, NULL},
    {"lights", rt_lights_server, NULL, NULL},
    {"load", rt_load_server, rt_load_client, NULL},
    {"seedA", rt_seeds_server, NULL, NULL},
    {"seedB", rt_seeds_server, NULL, NULL},
    {"bosses", rt_boss_server, NULL, NULL},
    {"lord", rt_encounter, NULL, NULL},
    {"lordhigh", rt_lord_high, NULL, NULL},
    {"quake", rt_encounter, NULL, NULL},
    {"quakehigh", rt_encounter, NULL, NULL},
    {"abyss", rt_abyss, NULL, NULL},
    {"keepers", rt_keepers_server, NULL, NULL},
    {"netplay", rt_netplay, NULL, NULL},
    {"shade", rt_shade_solo, rt_shade_client, NULL},
    {"assist", NULL, rt_assist_client, NULL},
    {"owner", NULL, NULL, NULL}, /* (pause and speed: KFX_BUILTIN_TEST's own lines, read by the runner) */
    {"gamerules", rt_gamerules_server, NULL, NULL},
    {"tanks", rt_tanks_server, NULL, NULL},
    {"champion", rt_champion_server, NULL, NULL},
    {"pastlives", rt_pastlives_server, NULL, NULL},
    {"curve", rt_curve_server, NULL, NULL},
    {"weapon", rt_weapon_server, NULL, NULL},
    {"cube", rt_cube_server, NULL, NULL},
    {"cubecontrol", rt_cube_control, NULL, NULL},
    {"cubetrap", rt_cube_trap, NULL, NULL},
    {"cubewall", rt_cube_wall, NULL, NULL},
    {"earthwalk", rt_earth_walk, NULL, NULL},
    {"ghostcircle", rt_ghost_circle, NULL, NULL},
    {"digresize", rt_digresize_server, rt_digresize_client, NULL},
    {"tradechat", rt_tradechat_server, rt_tradechat_client, NULL},
    {"pingwheel", rt_ping_server, rt_ping_client, NULL},
    {"allyhand", rt_allyhand_server, rt_allyhand_client, NULL},
    {"hearthome", NULL, rt_hearthome_client, NULL},
    {"shiftmark", rt_shiftmark_server, rt_shiftmark_client, NULL},
    {"shiftpossess", rt_shift_server, rt_shift_client, NULL},
    {"poseye", rt_poseye_server, rt_poseye_client, NULL},
    {"flyingmelee", rt_flying_melee, NULL, NULL},
    {"earthduel", rt_earth_duel, NULL, NULL},
    {"earthmirror", rt_earth_mirror, NULL, NULL},
    {"earth", rt_earth_server, NULL, NULL},
    {"crawlinghand", rt_crawling_hand, NULL, NULL},
    {"handyard", rt_crawling_hand, NULL, NULL},
    {"wisp", rt_wisp, NULL, NULL},
    {"shadow", rt_shadow, NULL, NULL},
    {"wight", rt_wight, NULL, NULL},
    {"shatter", rt_shatter, NULL, NULL},
    {"forestelf", rt_forest_elf_server, NULL, NULL},
    {"batform", rt_batform_server, NULL, NULL},
    {"batretreat", rt_batretreat_server, NULL, NULL},
    {"batrebirth", rt_batrebirth_server, NULL, NULL},
    {"submerge", rt_submerge_server, NULL, NULL},
    {"subhunt", rt_subhunt_server, NULL, NULL},
    {"keepsakes", rt_keepsakes_server, NULL, NULL},
    {"spellbalance", rt_spellbalance_server, NULL, NULL},
    {"gemdefence", rt_gemdefence_server, NULL, NULL},
    {"gemtiers", rt_gemtiers_server, NULL, NULL},
    {"attune", rt_attune_server, NULL, NULL},
    {"portaldig", rt_portaldig_server, NULL, NULL},
    {"neutral", rt_neutral_server, NULL, NULL},
    {"conversionA", rt_conversion_save, NULL, NULL},
    {"conversionB", rt_conversion_load, rt_load_client, NULL},
    {"conversionAI", rt_conversion_ai, NULL, NULL},
    {"torture", rt_torture_server, NULL, NULL},
    {"resurrect", rt_resurrect_server, NULL, NULL},
    {"bossraise", rt_bossraise_server, NULL, NULL},
    {"tunnelfall", rt_tunnelfall_server, NULL, NULL},
    {"growup", rt_growup_server, NULL, NULL},
    {"animlist", rt_animlist_server, NULL, NULL},
    {"fillcorpses", rt_fillcorpses_server, NULL, NULL},
    {"impreach", rt_impreach_server, NULL, NULL},
    {"keepercap", rt_keepercap_server, NULL, NULL},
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
