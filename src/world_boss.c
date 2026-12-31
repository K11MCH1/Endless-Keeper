/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_boss.c
 *     Endless world: World Bosses (2026-11-13; see world_boss.h).
 * @par Purpose:
 *     Decisions on the page's open points and on what this first version leaves out (the user was away; the
 *     recommended choice each time):
 *     - When: the countdown is 24 hours of real time (the user, 2026-11-28: "it should be real time"; it was game
 *       time, so it stood still while the game was paused or closed), the first a day after the world began. It runs again only when
 *       a boss has been beaten (the user, 2026-11-14): until then the event stays ready, and a lost fight puts it back
 *       to ready with the same boss, whole again. The schedule is the world's, so everyone on a server sees one timer.
 *     - The crowned creature opens the Circle picker. One lobby and schedule serve both fights. The Knight has
 *       its own stats and Cleave plus Knight spells, three levels above the highest owned creature up to 20.
 *       The Quakemaster starts at 20 and follows the strongest participating army's equivalent level. Both keep
 *       the 350% size and party health rules. See world_boss_battle.inc for the two portal parties at each of
 *       70%, 40% and 10%, the timed Giant attacks and their effects.
 *     - How many: up to five creatures a keeper online (imps can't go), and ten keepers an event (the user, 2026-11-14;
 *       it was four creatures at first, then any number for a day); in a single-player world as many as the player
 *       ticks (the user, 2026-11-29). The picker lists all of a keeper's creatures that
 *       may go, the best first, eight rows at a time (it scrolls), with none ticked: the player ticks the ones to
 *       send, and Join is greyed out and does nothing while none is ticked.
 *     - The lobby counts down once all listed keepers are ready. The first keeper chooses the encounter.
 *     - The world apart (the user, 2026-11-14: "an alternative empty world that Players and their selected
 *       creatures get transported to"): a bevelled 33 x 33 slab courtyard cut out of the rock of the world apart
 *       (world_stream.h), the far corner of the world plane where the generator makes nothing and nothing is kept:
 *       no keeper's ground, no structure, no wild pack or raid can ever be in the way, and no spot has to be
 *       looked for. It is cut for each fight and kept loaded while the fight is on; when the fight is over and
 *       everyone has gone, its ground freezes and is forgotten, so the next fight's arena is cut from fresh rock.
 *       A keeper at the fight sees the arena only: its camera stays inside it, and its full-screen map stays on it
 *       (the zoom works). (Before: a room 2,600 to 4,400 slabs from the world's start, clear of the keepers' starts
 *       and the generator's structures.)
 *     - The journey: when the round starts, every keeper who goes sees the game's loading screen (the red disc) for
 *       three seconds. Behind it the arena is cut and the teams arrive at four positions along the south wall;
 *       at its end the boss appears and the fight begins for everyone at once. The same screen, two seconds of it,
 *       takes a keeper home: when the 30 seconds after the boss fell are up, when all its creatures have fallen, or
 *       when the fight is lost. (A keeper who did not join sees no loading screen: its game goes on.)
 *     - The pull: the boss draws every creature at the fight as an enemy's Dungeon Heart does. A creature that isn't
 *       fighting walks up to the boss (the game's own combat begins when it senses the boss); none knows fear there,
 *       and one that leaves the arena (Teleport, a spell that calls creatures home) is put back. And the creatures
 *       draw the boss: with nobody to fight it goes for the nearest creature, and it lets go of one that gets more
 *       than three tiles away when another is closer (the user, 2026-11-14; it does not stand in the middle).
 *     - No clock, no health bar: a fight has no time limit and shows neither. It ends for a keeper when all its
 *       creatures have fallen (the keeper goes back to its Dungeon Heart; the others fight on), and for everyone when
 *       the boss falls. Only a fight in which nothing at all is hurt for ten minutes is given up (a guard against a
 *       stuck fight).
 *     - No Hand: the Hand can't pick up anything in the arena; spells work as anywhere.
 *     - The caretaker holds each participating dungeon during the fight. Each winner gets a personal set
 *       of gold, books and boxes by the north wall plus two to four gems that arc out of the fallen boss.
 *       The encounter determines the Circle of books and gems. The Hand sends gems straight to Inventory.
 *       Untaken rewards go to the Heart when the teams leave.
 *     - Losing: when every creature sent has died, the boss leaves and there is no loot; the event is ready again.
 *     - Survivors go back to their keeper's Dungeon Heart.
 *     - Combat roles (2026-11-30): each creature sent has a role picked in the Join window (world_boss_roles.c).
 *     Saved: BOS1 (the phase, the schedule, who joined with what and in which roles, the boss, the arena).
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_text.h"
#include "world_boss.h"
#include "world_undead.h"
#include "world_outpost.h"
#include "world_vault.h"
#include "thing_doors.h"
#include "ariadne_update.h"
#include "creature_batform.h"
#include "world_champion.h"
#include "world_ice.h"
#include "gui_tooltips.h"
#include "world_pastlives.h"
#include "world_boss_roles.h"
#include "world_intimidate.h"
#include "world_consecrate.h"
#include "world_resurrect.h"
#include "world_stream.h"
#include "world_setpiece.h"
#include "world_progress.h"
#include "world_circles.h"
#include "world_daynight.h"
#include "world_threat.h"
#include "world_keepsake.h"
#include "replay_rewind.h"
#include "world_storage.h"
#include "world_gen.h"
#include "world_wild.h"
#include <math.h>
#include <limits.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "bflib_basics.h"
#include "bflib_guibtns.h"
#include "bflib_planar.h"
#include "bflib_mouse.h"
#include "bflib_datetm.h"
#include "config_strings.h"
#include "bflib_sprfnt.h"
#include "bflib_video.h"
#include "bflib_vidraw.h"
#include "config_creature.h"
#include "config_objects.h"
#include "config_trapdoor.h"
#include "creature_control.h"
#include "creature_states.h"
#include "creature_states_combt.h"
#include "creature_instances.h"
#include "dungeon_data.h"
#include "frontend.h"
#include "engine_redraw.h"
#include "game_legacy.h"
#include "globals.h"
#include "gui_draw.h"
#include "gui_frontmenu.h"
#include "gui_msgs.h"
#include "gui_soundmsgs.h"
#include "config_magic.h"
#include "sounds.h"
#include "sound_manager.h"
#include "local_camera.h"
#include "map_blocks.h"
#include "map_data.h"
#include "packets.h"
#include "player_data.h"
#include "player_instances.h"
#include "player_utils.h"
#include "slab_data.h"
#include "thing_creature.h"
#include "thing_data.h"
#include "thing_effects.h"
#include "thing_shots.h"
#include "config_effects.h"
#include "engine_camera.h"
#include "thing_factory.h"
#include "server_admin.h"
#include "thing_list.h"
#include "thing_navigate.h"
#include "thing_objects.h"
#include "thing_physics.h"
#include "vidfade.h"
#include "light_data.h"
#include "frontmenu_ingame_map.h"
#include "net_state.h"
#include "net_game.h"
#include "player_data.h"
#include "observer.h"
#include "frontend.h"
#include "kfx/renderer/RendererManager.h"
#include "world_caretaker.h"
#include "creature_graphics.h"
#include "kjm_input.h"
#include "sprites.h"
#include "custom_sprites.h"
#include "thing_stats.h"
#include "world_misdeeds.h"
#include "config_crtrstates.h"
#include "world_curtain.h"
#include "ui_safe_area.h"
#include "world_touch.h"
#include "world_side_panel.h"
#include "world_creature_window.h"
#include "ui_paint.h"
#include "ui_molten.h"
#include "config_keeperfx.h"
#include "config.h"
#include "world_pentagram.h"
#include "replay.h"
#include "world_rules.h"
#include "world_game_rules.h"
#include "world_hellhound.h"
#include "post_inc.h"

#define WB_EVERY_DEFAULT (24L * 60 * 60 * 20)  /* turns between two fights: 24 hours of game time */
#define WB_QUIET_TURNS (10 * 60 * 20)           /* a fight in which nothing is hurt for this long is given up (a stuck fight) */
#define WB_LOOT_TURNS (30 * 20)                 /* after the boss falls, then home */
#define WB_TEAM_MAX 255                         /* creatures a keeper may send: as many as it ticks (a list holds this many) */
#define WB_VIEW_MARGIN 5                        /* a keeper's camera stays this many slabs inside the arena's walls */
#define WB_LOSE_SLABS 3                         /* the boss lets go of a creature that is further than this when another is closer */
#define WB_HIT_PERCENT 50                       /* the boss's blows land half as often as the game would have them (the
                                                   user, 2026-11-14: "Decrease its hitting chance") */
#define WB_SPELL_TURNS 60                       /* the boss casts one of its spells this often when one is ready (3 seconds) */
#define WB_PLAYERS_LIMIT 5                      /* keepers at one event (the user, 2026-11-14: "Limit the event to 10 players";
                                                   2026-12-12: "The event will be capped to 5 Players and 30 creatures") */
#define WB_EVENT_CREATURES 30                   /* creatures at one event, all keepers together (2026-12-12) */
#define WB_GO_TURNS (10 * 20)                   /* the start, once every keeper in the Players list is ready ("starts a 10
                                                   seconds countdown above the ready button. It launches the event when it
                                                   hits 0") */
#define WB_DEFEAT_TURNS (60 * 20)               /* a lost fight (every keeper's creatures fallen) ends this long after the
                                                   last fall, whether or not each Defeated keeper has chosen (2026-12-12,
                                                   the user: no keeper is sent home on its own - Spectate or Leave) */
#define WB_REPORT_TURNS (90 * 20)               /* the Battle Report: the way home waits this long at most for every keeper
                                                   to close it */
#define WB_LOOT_N 8                             /* places of game.world_boss_loot a keeper */
#define WBC_LOBBY 1                             /* commands in a join packet of length 255 (world_boss_packet_join): the
                                                   keeper's ticked creatures and roles, not ready */
#define WBC_REPORT_OK 2                         /* ... the Battle Report closed */
#define WBC_HOME 3                              /* ... Leave (Defeated), or Space while spectating */
#define WBC_SPECTATE 4                          /* ... Spectate (Defeated): game.world_boss_defeated 3 */
#define WB_TEAM_LIMIT 5                         /* creatures a keeper may send online ("Limit the amount of creatures a Player
                                                   can choose to 5"; any number for a day before that, four at first); in
                                                   single player as many as it ticks (wb_team_limit) */
#define WB_WOP_TURNS 200                        /* a boss's Word of Power comes back in ten seconds ("Set the Avatar's Word
                                                   of Power spells to a 10 seconds cooldown"; 40 seconds before) */
#define WB_WOP_REACH_STL 3                      /* a boss's Word of Power reaches a slab further on every side: two slabs
                                                   wider in all ("Increase the width of The Avatar's Word of Power's
                                                   sprite reach by 2 slabs") */
#define WB_WOP_KNOCK_SLABS 3                    /* and throws creatures three slabs further back ("Increase the knockback
                                                   of The Avatar's Word of Power by 3 slabs") */
#define WB_CLEAVE_PERCENT 50                    /* Cleave: this chance at each of the Avatar's blows by hand ... */
#define WB_CLEAVE_KNOCK_SLABS 2                 /* ... to throw the creatures in front of it this far back ... */
#define WB_CLEAVE_REACH (5 * STL_PER_SLB * COORD_PER_STL / 2) /* ... those within two and a half slabs of its middle ... */
#define WB_CLEAVE_ARC DEGREES_60                /* ... and within 60 degrees either side of where it faces (the reach and
                                                   the arc are my numbers: "the enemies in front of him") */
#define WB_CLEAVE_HITS 3                        /* the blow also strikes this many more (the user, 2026-12-11: "the
                                                   Avatar's custom Cleave attacks only hitting 1 creature ... It should
                                                   hit 3 to 4 creatures": it threw them back, but only its target took
                                                   the blow) ... */
#define WB_CLEAVE_HIT_ARC DEGREES_90            /* ... the nearest within its reach and in front of it (half round) */
#define WB_BOSS_ABOVE 3                         /* the boss's level above the best creature of the keepers who joined */
#define WB_GOLD_PER_LEVEL 1000                  /* a share's gold for each level of the boss its keeper alone would meet */
#define WB_GOLD_MIN 5000
/* The arena's middle, world slabs: set when a fight starts, kept in the game state (every machine's camera goes
   there). It is one fixed place in the world apart (world_stream.h): the far corner of the world plane where the
   generator makes nothing and nothing is kept, 80,000 slabs inside it, in the middle of a chunk (the room and its
   walls then lie in three chunks by three). (The first version had this corner too, in generated ground, and hung
   after a load: the map-wide loops walked the box round every loaded page. They walk the loaded ground now. In
   between, the arena was cut 2,600 to 4,400 slabs from the world's start: a save made during such a fight still
   has its arena there, and finishes there.) */
#define WB_ARENA_X ((int64_t)game.world_boss_arena_x)
#define WB_ARENA_Y ((int64_t)game.world_boss_arena_y)
#define WB_APART_X (WORLD_APART_MIN + 80000 + 8)
#define WB_APART_Y (WORLD_APART_MIN + 80000 + 8)
#define WB_ARENA_HALF 16                        /* 33 square before clipping the corners */
#define WB_WALL 3                               /* rock round it */
#define WB_SIZE_PERCENT 350                     /* the boss's size */
#define WB_TEAM_PERCENT 300                     /* the boss's health: this percent of the combined health of the creatures
                                                   it meets (the user, 2026-11-14: "Scale to the team") ... */
#define WB_TEAM_FLOOR 3                         /* ... and never less than if this many of the keepers' best creature
                                                   had come (one weakling sent alone met a boss of straw) */
#define WB_HARM_PERCENT 50                      /* all its harm - blows by hand, spells, their blasts - at half the
                                                   creature's own (2026-12-13, the user: "Just increase his damage by 500%
                                                   on all his damage-dealing sources", then after playing it "Dial it down
                                                   to 300%", then "Dial the boss' damage down to 100%", then "dial down to 50%"; it was 72% by hand, 90% for spells, 300% for Drain and the
                                                   missile, all turned down or up by a pace) */
#define WB_SLOW_TIMES 2                         /* and each attack's cooldown twice as long */

static const char *const wb_boss_kinds[] = {"KNIGHT", "GIANT", "VAMPIRE_LORD"};
static const char *const wb_boss_names[WORLD_BOSS_COUNT] = {"Lord Of The Land", "The Quakemaster", "Dark Lord of The Abyss"};
enum { WB_ABYSS = 2, WB_THRONE = 6, WB_ROOM_CAPACITY = 20 };
#define WB_BLACKGLASS (game.world_boss_kind == WB_ABYSS)
#define WB_HALF_X (WB_BLACKGLASS ? 19 : WB_ARENA_HALF)
#define WB_HALF_Y (WB_BLACKGLASS ? 36 : WB_ARENA_HALF)
#define WB_KIND_BITS (wb_selected == WB_ABYSS ? 0x4000u : wb_selected ? 0x8000u : 0u) /* join packet par3: the low nine bits hold the three roles */
#define WB_SLAB (STL_PER_SLB * COORD_PER_STL)
#define WB_GEMS 4
struct WbGem {
    uint16_t index;
    int16_t dx, dy;
    uint32_t born;
};
struct WbMark {
    uint32_t born;
    ThingIndex index;
};
struct WbAbyss {
    struct WbMark targets[4], shrine;
    uint32_t next_mist, next_wolf, wolf_until, mist_end;
    MapSlabCoord from_x, from_y, to_x, to_y;
    uint8_t stage, defeated;
    uint8_t reserved_caught[PLAYERS_MAX][(WB_TEAM_MAX+7)/8]; /* preserve old battle saves */
    /* One expiry per pick. Low two bits hold the levels to give back. */
    uint32_t drain[PLAYERS_MAX][WB_TEAM_MAX];
};
struct WbRoom {
    struct WbMark guards[WB_ROOM_CAPACITY];
    int count;
};
struct WbBattle {
    uint8_t waves, cast, next_cast, wave_level;
    uint32_t begin, next, quakewave;
    struct Coord3d origin, fall;
    uint8_t quakewave_hit[PLAYERS_MAX][(WB_TEAM_MAX+7)/8];
    struct WbGem gems[PLAYERS_MAX][WB_GEMS];
    uint16_t loot[PLAYERS_MAX][WB_LOOT_N];
    /* Optional save tail, indexed by the same picks as the damage pulses. */
    uint32_t impact_turn;
    uint16_t push_to[PLAYERS_MAX][WB_TEAM_MAX];
    struct WbAbyss abyss;
    struct WbMark extra_guardians[4]; /* appended for older Blackglass saves */
    GameTurn blocked_since;
    struct WbMark pursuit;
    struct WbRoom rooms[WB_THRONE+1]; /* optional save tail for the standing garrison */
    struct WbMark chair;
    uint8_t seated, entered, mist_width, mist_height;
};
kfx_rewindable static struct WbBattle wb;
static TbBool wb_lord_waiting(void)
{
    return WB_BLACKGLASS && (wb.abyss.stage < WB_THRONE || wb.seated);
}
static TbBool wb_keep_build(int x1,int y1);
static void wb_keep_clear(void);
static TbBool wb_keep_stage(int stage,struct Thing *boss);
static void wb_keep_drive(struct Thing *t,int k);
static void wb_mist_restore(PlayerNumber p,TbBool force);
static TbBool wb_wolf(void);
static int wb_selected; /* local picker only */

/* Encounter base stats before level bonuses. The arena sets its own team-scaled HP.
 * Keep the models for graphics, abilities and behaviour only. */
static const struct WorldCombatStats wb_combat[WORLD_BOSS_COUNT] = {
    /* HP  STR  ARM  DEX  DEF LCK SPD */
    { 950, 150, 120, 160, 165, 20, 48 }, /* Lord of the Land */
    { 650, 100,  60,  60,  45, 20, 32 }, /* Quakemaster */
    {1100,  95,  60, 150, 130, 25, 56 }, /* Dark Lord */
};
static const struct WorldCombatStats ritual_avatar = {800, 40, 50, 75, 60, 10, 48};

TbBool world_ritual_avatar(const struct Thing *thing)
{
    if (!thing_is_creature(thing) || thing->owner != PLAYER_GOOD || !world_endless_active())
        return false;
    const struct CreatureControl *ctrl = creature_control_get_from_thing(thing);
    return !creature_control_invalid(ctrl) && ctrl->party.original_objective == SH_AVATAR &&
        thing->model == get_id(creature_desc, "AVATAR");
}

struct WorldCombatStats world_combat_stats(const struct Thing *thing)
{
    if (world_boss_is_active(thing) && game.world_boss_kind < WORLD_BOSS_COUNT)
        return wb_combat[game.world_boss_kind];
    if (world_ritual_avatar(thing))
        return ritual_avatar;
    const struct CreatureModelConfig *cfg = creature_stats_get_from_thing(thing);
    return (struct WorldCombatStats){cfg->health, cfg->strength, cfg->armour, cfg->dexterity,
        cfg->defense, cfg->luck, cfg->base_speed};
}

/* The server's state (saved; the phase, its end, who joined and the boss's kind and health are also in the game
   state, game.world_boss_*, for every machine's timer) */
static long wb_every = -1;
static TbBool wb_arena_cut;
static ThingIndex wb_boss_idx;
static ThingIndex wb_picks[PLAYERS_MAX][WB_TEAM_MAX]; /* the creatures each keeper sends (0: taken off the team) */
static uint16_t wb_pick_n[PLAYERS_MAX];               /* how many places of that list are used */
static ThingIndex wb_pend[PLAYERS_MAX][WB_TEAM_MAX];  /* a join that is still arriving, piece by piece */
static uint16_t wb_pend_n[PLAYERS_MAX];
/* each pick's combat role (enum WorldBossRole, world_boss_roles.c), beside it in the same place (2026-11-30) */
static uint8_t wb_pick_role[PLAYERS_MAX][WB_TEAM_MAX];
static uint8_t wb_pend_role[PLAYERS_MAX][WB_TEAM_MAX];
static int wb_lobby_count(PlayerNumber except);
static int wb_lobby_creatures(PlayerNumber except);
static void wb_lobby_shares(void);
static GameTurn wb_fight_start;
/* The journey (the user, 2026-11-14: "All Players get the loading screen with the red disc. Players and Creatures
   are transported to a different world where the Arena is drawn."): when a round starts, the keepers who go see the
   game's loading screen (world_curtain.c) for WB_TRAVEL_TURNS. WB_TRAVEL_LEAD turns into it, behind the screens, the
   arena is cut and their teams and views are taken there; at its end the boss appears and the fight begins for
   everyone at once. The phase is WBP_Fight from the journey's first turn (the keepers are away from then on) and
   world_boss_until its last; the boss's thing in the game state stays 0 until it is there. */
#define WB_TRAVEL_TURNS (3 * 20)
#define WB_TRAVEL_LEAD 4
#define WB_PREP_CHUNKS_TURN 3                         /* max arena chunks loaded per turn during journey */
#define WB_LIGHT_STRIPS 4                             /* arena lighting split across this many turns */
#define WB_HOME_TURNS (2 * 20)                        /* the loading screen on the way home (this machine's own) */
static uint8_t wb_travel;                             /* 0: no journey; 1: the screens are up, the teams still at
                                                         home; 2: the teams are in the arena, the boss not yet */
static uint8_t wb_prep_stage;                         /* transient journey prep: 0 chunks, 1 slabs, 2 light, 3 teams */
static uint8_t wb_light_strip;
/* The way home: a keeper's views are held at its Dungeon Heart until this turn. A joined machine sends where its view
   is with every packet, as a place modulo 170 slabs that the server reads as the one nearest its own copy of that
   camera: a packet sent from the arena that arrives after the server has taken the view home is read as a place a
   few dozen slabs from the Heart, and the player came home to black rock. The loading screen is up for as long, so
   nobody is panning. (On the way in the arena's box holds the views: wb_bound_cameras.) */
static GameTurn wb_home_pin[PLAYERS_MAX];
static long wb_quiet_sum;                             /* the health of everything at the fight, added up ... */
static GameTurn wb_quiet_since;                       /* ... and since when it has been the same */

/** How many creatures a keeper may send: five in a network game (a server's, and every joined machine's picker), as
 *  many as the list holds in a single-player world (the user, 2026-11-29: "In Singleplayer Endless Mode allow players
 *  to select as many Creatures as they like on the list"). */
/* (2026-12-12, the user changed it: "maximum 5 players can play and the creatures are split between them. Solo player
   30 creatures, 2 players 15 creatures each, 3 players 10 each, 4 players 7 creatures each, 5 players 6 creatures
   each") - a keeper's share, by how many keepers are in the Players list with it */
static int wb_share_of(int keepers)
{
    static const int share[WB_PLAYERS_LIMIT + 1] = {30, 30, 15, 10, 7, 6};
    return share[max(1, min(keepers, WB_PLAYERS_LIMIT))];
}

/** A keeper's share now: the keepers in the Players list, it among them. */
static int wb_team_limit_p(PlayerNumber p)
{
    return wb_share_of(wb_lobby_count(p) + 1);
}

static int wb_team_limit(void)
{
    return wb_team_limit_p(my_player_number);
}


/** The percent of its team's combined health that a boss gets (test switch KFX_WORLD_BOSSPERCENT=<n>: another
 *  percent, to try a longer or a shorter fight in a played game without a new build). */
static long wb_team_percent(void)
{
    static long percent = -1;
    if (percent < 0)
    {
        const char *v = getenv("KFX_WORLD_BOSSPERCENT");
        percent = ((v != NULL) && (atol(v) > 0)) ? atol(v) : WB_TEAM_PERCENT;
        if (v != NULL)
            SYNCLOG("World boss test: a boss has %ld%% of its team's health", percent);
    }
    return percent;
}

static long wb_every_turns(void)
{
    if (wb_every < 0)
    {
        const char *v = getenv("KFX_WORLD_BOSSEVERY");
        wb_every = ((v != NULL) && (atol(v) > 0)) ? atol(v) : 0;
        if (v != NULL)
            SYNCLOG("World boss test: a fight every %ld turns", wb_every);
    }
    if (wb_every > 0)
        return wb_every;
    /* (WB_EVERY_DEFAULT is Endless Keeper's; a world's Game Rules may have another, 2026-12-10) */
    return max(1L, WB_EVERY_DEFAULT / 100 * world_rules_boss_pct());
}

/* Per-encounter UTC deadlines survive time offline. Zero has never been
 * unlocked and -1 stays open until this particular encounter is won.
 * Only the shared arena uses world_boss_until during travel/fight/loot. */
static int64_t wb_due_utc[WORLD_BOSS_COUNT];
static GameTurn wb_due_turn[WORLD_BOSS_COUNT];
static int64_t wb_legacy_due;

static void wb_reset_clocks(void)
{
    memset(wb_due_utc,0,sizeof(wb_due_utc));
    memset(wb_due_turn,0,sizeof(wb_due_turn));
    memset(game.world_boss_cooldown,0,sizeof(game.world_boss_cooldown));
    wb_legacy_due=0;
}

static int wb_unlocked(void)
{
    int n=1;
    for (PlayerNumber p=0;p<PLAYERS_MAX;++p)
        n=max(n,world_circles_breached(p));
    return min(n,WORLD_BOSS_COUNT);
}

void world_boss_replay_due(uint32_t turn, int kind)
{
    /* Old recordings opened every unlocked encounter together. */
    for (int k=0;k<WORLD_BOSS_COUNT;++k)
        if (kind==k || kind<0) wb_due_turn[k]=turn;
}

void world_boss_debug_now(void)
{
    if (game.world_boss_phase>=WBP_Fight) return;
    for (int k=0;k<wb_unlocked();++k)
        if (wb_due_utc[k]!=-1) wb_due_utc[k]=1;
    SYNCLOG("World boss: started now from the debug menu");
}

static void wb_real_time_countdown(void)
{
    static long now_s=-2;
    static TbBool instant_unlock;
    static int64_t first;
    const int64_t now=replay.load_enable ? 0 : (int64_t)time(NULL);
    if (now_s==-2)
    {
        const char *v=getenv("KFX_WORLD_BOSSNOW");
        now_s=v ? atol(v) : -1;
        instant_unlock=now_s==0; /* test sessions can breach more circles after turn one */
        first=now;
    }
    if (now_s>=0 && !replay.load_enable && game.world_boss_phase==WBP_Waiting && now-first>=now_s)
    {
        now_s=-1;
        world_boss_debug_now();
    }
    const int unlocked=wb_unlocked();
    uint32_t soonest=0x3fffffff;
    for (int k=0;k<WORLD_BOSS_COUNT;++k)
    {
        int64_t *due=&wb_due_utc[k];
        if (!*due && k<unlocked)
            *due=wb_legacy_due ? wb_legacy_due : instant_unlock ? 1 : now+max(1L,wb_every_turns()/20);
        if (*due>0 && !wb_due_turn[k] && !replay.load_enable && now>=*due)
        {
            wb_due_turn[k]=game.play_gameturn+1;
            if (!wb_due_turn[k]) wb_due_turn[k]=1;
            replay_record_world_boss_due(wb_due_turn[k],k);
        }
        if (wb_due_turn[k] && (GameTurnDelta)(game.play_gameturn-wb_due_turn[k])>=0)
        {
            wb_due_turn[k]=0;
            *due=-1;
            SYNCLOG("World boss: %s is ready",wb_boss_names[k]);
        }
        const uint32_t left=*due<0 ? 0 : !*due || replay.load_enable ? 0x3fffffff :
            (uint32_t)max((int64_t)1,min((int64_t)0x3fffffff,(*due-now)*20));
        game.world_boss_cooldown[k]=left;
        if (k<unlocked) soonest=min(soonest,left);
    }
    wb_legacy_due=0;
    if (game.world_boss_phase==WBP_Waiting)
        game.world_boss_until=game.play_gameturn+soonest;
}

static TbBool wb_engine_box(MapSlabCoord *x1, MapSlabCoord *y1, MapSlabCoord *x2, MapSlabCoord *y2)
{
    MapSlabCoord cx, cy;
    if (!world_engine_slab(WB_ARENA_X, WB_ARENA_Y, &cx, &cy))
        return false;
    *x1 = cx - WB_HALF_X;
    *y1 = cy - WB_HALF_Y;
    *x2 = cx + WB_HALF_X;
    *y2 = cy + WB_HALF_Y;
    return true;
}

static uint8_t wb_got_books[PLAYERS_MAX], wb_got_box[PLAYERS_MAX]; /* loot collected in the arena */
static uint8_t wb_care[PLAYERS_MAX]; /* the caretaker keeps the dungeon because its keeper is at the fight */
static uint8_t wb_top[PLAYERS_MAX];  /* the level of each keeper's best creature when the fight began (its share's measure) */
/* The Battle Report (2026-12-12): each keeper's harm to the boss, its help (harm its Tanks took from the boss, 100 for each
   Armour or Speed cast on an ally) and the health its Heals gave back; its team's size when the fight began; its
   performance 0-100 (the rewards' measure); when its creatures all fell. Not saved. */
static int64_t wb_perf_dmg[PLAYERS_MAX], wb_perf_assist[PLAYERS_MAX], wb_perf_heal[PLAYERS_MAX];
static uint16_t wb_sent_n[PLAYERS_MAX];
static uint8_t wb_perf[PLAYERS_MAX];
static GameTurn wb_defeat_at[PLAYERS_MAX];
static TbBool wb_report_wait;
static GameTurn wb_report_since;

/** The level a keeper's share is measured by: its best creature's when the fight began. */
static int wb_share_level(PlayerNumber p)
{
    return (wb_top[p] > 0) ? (int)wb_top[p] : world_keeper_top_level(p); /* (0: a fight saved before this was kept) */
}

static int wb_alive_count(PlayerNumber p);

/** A share's gold, by its keeper's performance at the fight (2026-12-12: "Gold reward should start from: 10,000"). */
static long wb_perf_gold(PlayerNumber p);

static long wb_share_gold(PlayerNumber p)
{
    return max((long)WB_GOLD_MIN, (long)WB_GOLD_PER_LEVEL * (wb_share_level(p) + WB_BOSS_ABOVE));
}

PlayerNumber world_boss_loot_owner(const struct Thing *thing)
{
    if (!world_endless_active() || (game.world_boss_phase != WBP_Loot) || !thing_exists(thing) || (thing->index == 0))
        return PLAYER_NONE;
    if (thing->class_id != TCls_Object)
        return PLAYER_NONE;
    if (thing->owner != game.neutral_player_num && thing->owner < PLAYERS_MAX &&
        game.world_boss_joined[thing->owner] == 1 && world_keepsake_gem_grade(thing) && world_apart_thing(thing))
        return thing->owner;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
        for (int k = 0; k < WB_LOOT_N; k++)
            if (game.world_boss_loot[p][k] == thing->index)
                return p;
    return PLAYER_NONE;
}

TbBool world_boss_loot_hidden(const struct Thing *thing)
{
    const PlayerNumber o = world_boss_loot_owner(thing);
    return (o != PLAYER_NONE) && (o != my_player_number);
}

/* Match the Gem pickup at the reward's original floor position. */
static void wb_finish_pickup(struct Thing *thing, PlayerNumber owner)
{
    struct Coord3d pos=thing->mappos;
    delete_thing_structure(thing,0);
    create_effect(&pos,TngEff_ResearchComplete,owner);
}

TbBool world_boss_collect(struct Thing *thing, PlayerNumber plyr_idx)
{
    const PlayerNumber o = world_boss_loot_owner(thing);
    if ((o == PLAYER_NONE) || (o != plyr_idx))
        return false;
    if (world_keepsake_gem_grade(thing))
    {
        const ThingIndex idx = thing->index;
        if (!world_keepsake_take(o,thing))
            return false;
        for (int k = 0; k < WB_GEMS; k++)
            if (wb.gems[o][k].index == idx)
                wb.gems[o][k].index = 0;
        return true;
    }
    if (thing->model == world_progress_book_model())
        wb_got_books[o]++;
    else
        wb_got_box[o]++;
    for (int k = 0; k < WB_LOOT_N; k++)
        if (game.world_boss_loot[o][k] == thing->index)
            game.world_boss_loot[o][k] = 0;
    SYNCLOG("World boss: player %d collects a %s", (int)o, thing_model_name(thing));
    wb_finish_pickup(thing, o);
    return true;
}

TbBool world_boss_take_gold(struct Thing *thing, PlayerNumber plyr_idx)
{
    /* (the pile went into the Hand as any gold does, and with no Treasury in the arena the Hand was stuck holding it;
       the user, 2026-11-14: "picking up gold should go straight to the Gold counter") */
    if (!thing_exists(thing) || (thing->class_id != TCls_Object) || !object_is_gold_pile(thing))
        return false;
    const PlayerNumber o = world_boss_loot_owner(thing);
    if ((o == PLAYER_NONE) || (o != plyr_idx))
        return false;
    const long gold = thing->valuable.gold_stored;
    struct Coord3d pos = thing->mappos;
    pos.z.val += 128;
    /* the floating number and the sound of gold picked up, as the Hand's own pick-up gives them */
    struct Thing *number = (gold > 0) ? create_price_effect(&pos, o, gold) : INVALID_THING;
    const struct PowerConfigStats *powerst = get_power_model_stats(PwrK_PICKUPGOLD);
    if (thing_exists(number) && (powerst != NULL))
        thing_play_sample(number, powerst->select_sound_idx, NORMAL_PITCH, 0, 3, 0, 2, FULL_LOUDNESS);
    if (gold > 0)
        player_add_offmap_gold(o, gold);
    for (int k = 0; k < WB_LOOT_N; k++)
        if (game.world_boss_loot[o][k] == thing->index)
            game.world_boss_loot[o][k] = 0;
    const struct Dungeon *dungeon = get_players_num_dungeon(o);
    SYNCLOG("World boss: player %d takes its %ld gold: straight to its gold, now %ld", (int)o, gold,
        dungeon_invalid(dungeon) ? -1L : (long)dungeon->total_money_owned);
    wb_finish_pickup(thing, o);
    return true;
}

TbBool world_boss_blocks_pickup(const struct Thing *thing, PlayerNumber plyr_idx)
{
    if (!world_endless_active() || (game.world_boss_phase < WBP_Fight) || !thing_exists(thing))
        return false;
    const PlayerNumber lo = world_boss_loot_owner(thing);
    if (lo != PLAYER_NONE)
        return (lo != plyr_idx); /* its own player's loot only */
    MapSlabCoord x1, y1, x2, y2;
    if (!wb_engine_box(&x1, &y1, &x2, &y2))
        return false;
    const MapSlabCoord sx = subtile_slab(thing->mappos.x.stl.num), sy = subtile_slab(thing->mappos.y.stl.num);
    return (sx >= x1 - WB_WALL) && (sx <= x2 + WB_WALL) && (sy >= y1 - WB_WALL) && (sy <= y2 + WB_WALL);
}

/** A World Boss's harm in its fight, from every source (blows by hand, spells, their blasts): WB_HARM_PERCENT of the
 *  creature's own. Anyone else, or the boss out of its fight: 100. */
long world_boss_damage_percent(const struct Thing *thing)
{
    if ((wb_boss_idx == 0) || (thing == NULL) || (thing->index != wb_boss_idx) || !world_endless_active() ||
        (game.world_boss_phase != WBP_Fight))
        return 100;
    return WB_HARM_PERCENT;
}

/** The Dodge Bypass stat (2026-12-13, the user: "implement a new stat that bypasses Dodge: Dodge Bypass and give him
 *  60%"): the percent chance that a blow the victim dodged lands anyway. Nobody has it but a World Boss in its fight. */
#define WB_DODGE_BYPASS 60
long world_dodge_bypass_percent(const struct Thing *attacker)
{
    if ((wb_boss_idx == 0) || (attacker == NULL) || (attacker->index != wb_boss_idx) || !world_endless_active() ||
        (game.world_boss_phase != WBP_Fight))
        return 0;
    return WB_DODGE_BYPASS;
}

long world_boss_reset_turns(const struct Thing *thing, int inst_idx, long turns)
{
    /* (the first version pushed the turn an ability was last used into the future, and took the pushed turn for a
       new use when it came round: after its first use every ability was put off for good, and the boss never struck
       again; the user saw it stand still with creatures in front of it) */
    if ((wb_boss_idx == 0) || (thing == NULL) || (thing->index != wb_boss_idx) || !world_endless_active() ||
        (game.world_boss_phase != WBP_Fight))
        return turns;
    if (wb_wolf())
        return turns;
    static long wop = -2; /* Word of Power's number among the abilities */
    if (wop == -2)
        wop = get_id(instance_desc, "WORD_OF_POWER");
    if ((wop > 0) && (inst_idx == wop))
        return WB_WOP_TURNS;
    return turns * WB_SLOW_TIMES;
}

/** Blows by hand on a World Boss land WB_BLOWS_LAND percent of the time whatever the dexterity and defence, and its
 *  armour counts WB_ARMOUR_COUNTS percent (the user, 2026-11-29, after two fights lost with 37 and 35 creatures: "my
 *  level 4-6 creatures are barely doing any damage. The Boss's armor, dodge, HP scaling seems off the charts"; asked
 *  "Yes to the hit and armour fix"). The game's roll had a boss three levels above the team's best dodge 7 blows in 8
 *  (its defence far over their dexterity), and its 120 armour took 47% off the rest. Measured with 37 creatures of
 *  levels 4 to 16: lost with the boss at 55% before, won in about three minutes after.
 *  Test switch KFX_WORLD_BOSSBALANCE="hit,armour": other numbers (hit 0: the game's roll; "0,100": as before). */
#define WB_BLOWS_LAND 50
#define WB_ARMOUR_COUNTS 50
static void wb_balance(int *hit, int *armour)
{
    static int h = -1, a = WB_ARMOUR_COUNTS;
    if (h < 0)
    {
        h = WB_BLOWS_LAND;
        const char *v = getenv("KFX_WORLD_BOSSBALANCE");
        if ((v != NULL) && (sscanf(v, "%d,%d", &h, &a) >= 1))
            SYNCLOG("World boss test: blows on the boss land %d%% of the time (0: the game's roll), its armour counts %d%%", h, a);
        h = max(0, min(h, 100));
        a = max(0, min(a, 400));
    }
    *hit = h;
    *armour = a;
}

long world_boss_blow_chance(const struct Thing *target)
{
    int hit, armour;
    wb_balance(&hit, &armour);
    return ((hit > 0) && world_boss_takes_all(target)) ? (long)hit * 256 / 100 : -1;
}

long world_boss_armour_percent(const struct Thing *thing)
{
    int hit, armour;
    wb_balance(&hit, &armour);
    return world_boss_takes_all(thing) ? armour : 100;
}

/* test switch KFX_WORLD_BOSSHITS (2026-12-12): every harm the boss deals is logged as it lands (what the game gave, what
   armour left). The pace that turned the boss's harm to the team down or up, capped each harm at an eighth of the
   victim's health and turned the team's harm to the boss up, was taken out on 2026-12-13 (the user: "drop the pacing
   logic. Just increase his damage by 500% on all his damage-dealing sources and we'll start from there"). */
static ThingIndex wb_hit_victim;
static long wb_hit_raw;
static TbBool wb_hits_on(void)
{
    static int on = -1;
    if (on < 0)
        on = (getenv("KFX_WORLD_BOSSHITS") != NULL) ? 1 : 0;
    return on == 1;
}

void world_boss_note_harm(const struct Thing *victim, HitPoints dmg, PlayerNumber from)
{
    /* (the boss's, or nobody's: in the arena nothing else can harm the team, and some of its spells' harm comes as
       nobody's) */
    if (!wb_hits_on() || ((from != PLAYER_GOOD) && (from >= 0)) || (dmg <= 0) || (victim == NULL) ||
        (victim->class_id != TCls_Creature) || !world_endless_active() || (game.world_boss_phase != WBP_Fight) ||
        (victim->owner >= PLAYERS_MAX) || (game.world_boss_joined[victim->owner] != 1) || !world_apart_thing(victim))
        return;
    wb_hit_victim = victim->index; /* (the hit, for its log line when it lands) */
    wb_hit_raw = (long)dmg;
}

TbBool world_boss_no_fear(const struct Thing *thing)
{
    if (world_setpiece_is_boss(thing))
        return true;
    /* (a mark on the creatures, set once a turn, was not enough: the game's own combat takes such a mark off as it
       begins a fight and asks about fear in the same step, so the weak ran from the boss the moment they reached it) */
    if (!world_endless_active() || (game.world_boss_phase != WBP_Fight) || (thing == NULL) || (wb_boss_idx == 0))
        return false;
    MapSlabCoord x1, y1, x2, y2;
    if (!wb_engine_box(&x1, &y1, &x2, &y2))
        return false;
    const MapSlabCoord sx = subtile_slab(thing->mappos.x.stl.num), sy = subtile_slab(thing->mappos.y.stl.num);
    return (sx >= x1) && (sx <= x2) && (sy >= y1) && (sy <= y2);
}

unsigned long world_boss_immune_flags(const struct Thing *thing)
{
    if (world_setpiece_is_boss(thing))
        return CSAfF_Slow | CSAfF_Freeze;
    /* the user, 2026-12-11: "The World Boss should be immune to Slow and Freeze" (from its coming to its end, by any
       caster, trap or power) */
    if ((wb_boss_idx != 0) && (thing != NULL) && (thing->index == wb_boss_idx) && world_endless_active())
        return CSAfF_Slow | CSAfF_Freeze;
    return 0;
}

TbBool world_boss_takes_all(const struct Thing *victim)
{
    return (wb_boss_idx != 0) && (victim != NULL) && (victim->index == wb_boss_idx) && world_endless_active() &&
        (game.world_boss_phase == WBP_Fight) && !wb_lord_waiting();
}

long world_boss_release_attackers(struct Thing *victim, TbBool melee)
{
    if (!world_boss_takes_all(victim))
        return 0;
    /* (the attackers without a place are not in the boss's lists: they are the creatures at the fight that have the
       boss as their enemy in this kind of combat; those with a place were let go just before this is asked) */
    long num = 0;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
    {
        if (game.world_boss_joined[p] != 1)
            continue;
        for (int k = 0; k < (int)wb_pick_n[p]; k++)
        {
            struct Thing *thing = thing_get(wb_picks[p][k]);
            if ((wb_picks[p][k] == 0) || !thing_exists(thing) || (thing->class_id != TCls_Creature))
                continue;
            const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
            if (creature_control_invalid(cctrl) || (cctrl->combat.battle_enemy_idx != victim->index) ||
                ((cctrl->combat_flags & (melee ? CmbtF_Melee : CmbtF_Ranged)) == 0))
                continue;
            if (melee ? remove_melee_attacker(thing, victim) : remove_ranged_attacker(thing, victim))
                num++;
        }
    }
    return num;
}

/* The creatures waiting for a place (the user, 2026-11-30: "Creatures that are just spectating (jumping) should do so
   3 slabs away and not be in the World Boss' attack range until a slot to join the fight opens up"): three slabs from
   the boss's edge at least (combat distance), and walking in no nearer than a slab and a third beyond that. From the
   boss's middle that is out of its Cleave (2.5 slabs) and its Word of Power (WB_WOP_REACH_STL past the spell's own). */
#define WB_WAIT_NEAR (3 * STL_PER_SLB * COORD_PER_STL)
#define WB_WAIT_FAR (WB_WAIT_NEAR + 4 * COORD_PER_STL)

void world_boss_waiting_distance(const struct Thing *fighter, const struct Thing *enemy, long *near_d, long *far_d)
{
    if ((fighter == NULL) || !world_boss_takes_all(enemy) || (fighter->owner == enemy->owner))
        return;
    *near_d = WB_WAIT_NEAR;
    *far_d = WB_WAIT_FAR;
}

TbBool world_boss_truce(const struct Thing *thing1, const struct Thing *thing2)
{
    /* (found in a test on a server, 2026-11-14: two keepers who were not allied sent eight creatures each, and
       the sixteen fought each other to the death beside a boss that lost 83 health of 337,500) */
    if (!world_endless_active() || (game.world_boss_phase < WBP_Fight) || (thing1 == NULL) || (thing2 == NULL) ||
        (thing1->owner == thing2->owner))
        return false;
    /* Role-based combat assumes an open arena. A dormant Lord must
     * never attract a melee chase or ranged attacks through a seal. */
    if (wb_lord_waiting() && wb_boss_idx &&
        (thing1->index == wb_boss_idx || thing2->index == wb_boss_idx))
        return true;
    const PlayerNumber p1 = thing1->owner, p2 = thing2->owner;
    if ((p1 < 0) || (p1 >= PLAYERS_MAX) || (p2 < 0) || (p2 >= PLAYERS_MAX) || (game.world_boss_joined[p1] != 1) ||
        (game.world_boss_joined[p2] != 1))
        return false;
    MapSlabCoord x1, y1, x2, y2;
    if (!wb_engine_box(&x1, &y1, &x2, &y2))
        return false;
    const MapSlabCoord ax = subtile_slab(thing1->mappos.x.stl.num), ay = subtile_slab(thing1->mappos.y.stl.num);
    const MapSlabCoord bx = subtile_slab(thing2->mappos.x.stl.num), by = subtile_slab(thing2->mappos.y.stl.num);
    return (ax >= x1) && (ax <= x2) && (ay >= y1) && (ay <= y2) && (bx >= x1) && (bx <= x2) && (by >= y1) && (by <= y2);
}

TbBool world_boss_spares(const struct Thing *victim, PlayerNumber from)
{
    /* (the keepers at the fight need not be allied; whether a truce stops harm at all is the world's friendly-fire
       variable, world_truce.c, which asks this) */
    if (!world_endless_active() || (game.world_boss_phase < WBP_Fight) || (victim == NULL) ||
        (victim->class_id != TCls_Creature) || (from < 0) || (from == PLAYER_GOOD))
        return false;
    const PlayerNumber p = victim->owner;
    if ((p < 0) || (p >= PLAYERS_MAX) || (from == p) || (game.world_boss_joined[p] != 1))
        return false;
    MapSlabCoord x1, y1, x2, y2;
    if (!wb_engine_box(&x1, &y1, &x2, &y2))
        return false;
    const MapSlabCoord sx = subtile_slab(victim->mappos.x.stl.num), sy = subtile_slab(victim->mappos.y.stl.num);
    return (sx >= x1) && (sx <= x2) && (sy >= y1) && (sy <= y2);
}

long world_boss_hit_percent(const struct Thing *shotng)
{
    if ((wb_boss_idx == 0) || (shotng == NULL) || ((ThingIndex)shotng->parent_idx != wb_boss_idx) || !world_endless_active() ||
        (game.world_boss_phase != WBP_Fight))
        return 100;
    return WB_HIT_PERCENT;
}

TbBool world_boss_is_active(const struct Thing *thing)
{
    return world_endless_active() && (thing != NULL) && (game.world_boss_thing != 0) &&
        (thing->index == game.world_boss_thing) && (thing->class_id == TCls_Creature) &&
        (game.world_boss_phase == WBP_Fight);
}

TbBool world_boss_resists_flinch(const struct Thing *thing)
{
    return world_boss_is_active(thing) || (game.world_boss_phase == WBP_Fight && thing != NULL &&
        thing->class_id == TCls_Creature && thing->owner == PLAYER_GOOD && world_endless_active() && world_apart_thing(thing));
}

static int wbc_pl_rect[4];
static unsigned long wbc_pl_drawn;
TbBool world_boss_panel_mouse_over(void)
{
    /* (the classic window's Players list beside it: a click on it is not a click on the dungeon) */
    if ((wbc_pl_rect[2] <= 0) || ((unsigned long)LbTimerClock() - wbc_pl_drawn > 250) || !menu_is_active(GMnu_WORLD_BOSS_PICK))
        return false;
    const int mx = GetMouseX(), my = GetMouseY();
    return (mx >= wbc_pl_rect[0]) && (mx < wbc_pl_rect[0] + wbc_pl_rect[2]) && (my >= wbc_pl_rect[1]) &&
        (my < wbc_pl_rect[1] + wbc_pl_rect[3]);
}

TbBool world_boss_keeper_defeated(PlayerNumber plyr_idx)
{
    /* (2026-12-12, the user: a Defeated keeper who spectates "can't help their allies though, so casting spells are
       disabled"; on its prompt as well) */
    return world_endless_active() && (plyr_idx >= 0) && (plyr_idx < PLAYERS_MAX) && (game.world_boss_phase >= WBP_Fight) &&
        (game.world_boss_joined[plyr_idx] == 1) && (game.world_boss_defeated[plyr_idx] != 0);
}

TbBool world_boss_player_away(PlayerNumber plyr_idx)
{
    return world_endless_active() && (plyr_idx >= 0) && (plyr_idx < PLAYERS_MAX) && (game.world_boss_phase >= WBP_Fight) &&
        (game.world_boss_joined[plyr_idx] == 1);
}

TbBool world_boss_holds_needs(const struct Thing *thing)
{
    /* (the user, 2026-11-29: "Hunger, damage from starvation and mood should be disabled during World Boss Events": the
       creatures of a keeper at the fight, those fighting and those paused at home alike) */
    if ((game.world_boss_phase < WBP_Fight) || (thing == NULL) || (thing->class_id != TCls_Creature) || !world_endless_active())
        return false;
    const PlayerNumber p = thing->owner;
    return (p >= 0) && (p < PLAYERS_MAX) && (game.world_boss_joined[p] == 1);
}

static TbBool wb_watching(void);
static TbBool wb_celebrating(void);

/* An idle creature at the fight stands this long between walks (turns; and up to as long again, by its own random) */
#define WB_WANDER_TURNS 40

TbBool world_boss_idle_wander(struct Thing *creatng)
{
    /* (the user, 2026-11-30: "make creatures wander around after the battle is won. They are just standing idle" and
       "Disable their wanting to sleep": an idle creature of a keeper at the fight, in the arena, looks for no Lair, no
       sleep and no job (there are none there, and asking for them raised "cannot reach the room it needs: Lair"); it
       walks to a spot of the arena picked at random, stands a while and walks on) */
    if (!world_boss_holds_needs(creatng) || !world_apart_thing(creatng) || thing_is_picked_up(creatng))
        return false;
    struct CreatureControl *cctrl = creature_control_get_from_thing(creatng);
    if (creature_control_invalid(cctrl))
        return false;
    if ((game.world_boss_phase != WBP_Loot) || wb_celebrating())
        return true; /* (the fight is on: it stands, and the boss's pull, wb_drive, marches it in; or it celebrates) */
    const GameTurn now = game.play_gameturn;
    if ((cctrl->wander_around_check_turn <= now + 2 * WB_WANDER_TURNS) && (now < cctrl->wander_around_check_turn))
        return true; /* (standing a while) */
    cctrl->wander_around_check_turn = now + WB_WANDER_TURNS + (GameTurn)THING_RANDOM(creatng, WB_WANDER_TURNS);
    MapSlabCoord x1, y1, x2, y2;
    if (wb_engine_box(&x1, &y1, &x2, &y2))
    {
        for (int tries = 0; tries < 4; tries++)
        {
            struct Coord3d pos;
            const MapSlabCoord sx = x1 + 2 + (MapSlabCoord)THING_RANDOM(creatng, x2 - x1 - 3);
            const MapSlabCoord sy = y1 + 2 + (MapSlabCoord)THING_RANDOM(creatng, y2 - y1 - 3);
            pos.x.val = subtile_coord_center(slab_subtile_center(sx));
            pos.y.val = subtile_coord_center(slab_subtile_center(sy));
            pos.z.val = get_floor_height_at(&pos);
            if (setup_person_move_to_coord(creatng, &pos, NavRtF_Default))
            {
                creatng->continue_state = CrSt_CreatureDoingNothing;
                if (wb_watching())
                    SYNCLOG("World boss: player %d's %s index %d wanders to slab (%d,%d)", (int)creatng->owner,
                        thing_model_name(creatng), (int)creatng->index, (int)(sx - x1), (int)(sy - y1));
                return true;
            }
        }
    }
    if (creature_choose_random_destination_on_valid_adjacent_slab(creatng))
        creatng->continue_state = CrSt_CreatureDoingNothing;
    return true;
}

/* The keepers at a fight whose dungeons are paused, and their Hearts' places: worked out once a turn */
#define WB_PAUSE_SLABS 48 /* round a Heart this far (and on its keeper's ground anywhere) everything is paused */
static GameTurn wb_away_turn = (GameTurn)-1;
static int wb_away_n;
static PlayerNumber wb_away_p[PLAYERS_MAX];
static MapSubtlCoord wb_away_x[PLAYERS_MAX], wb_away_y[PLAYERS_MAX];
static TbBool wb_away_heart[PLAYERS_MAX];

static void wb_away_update(void)
{
    if (wb_away_turn == game.play_gameturn)
        return;
    wb_away_turn = game.play_gameturn;
    wb_away_n = 0;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
    {
        if ((game.world_boss_joined[p] != 1) || !world_player_is_human(p))
            continue;
        const struct Thing *heart = find_players_dungeon_heart(p);
        wb_away_p[wb_away_n] = p;
        wb_away_heart[wb_away_n] = thing_exists(heart);
        wb_away_x[wb_away_n] = wb_away_heart[wb_away_n] ? heart->mappos.x.stl.num : 0;
        wb_away_y[wb_away_n] = wb_away_heart[wb_away_n] ? heart->mappos.y.stl.num : 0;
        wb_away_n++;
    }
}

TbBool world_boss_thing_paused(const struct Thing *thing)
{
    /* (the user, 2026-11-29: "Enemies and Player creatures back at the Player's dungeon should all pause until the
       Player is teleported back to their Dungeon after the World Boss Event": from the journey's start until the
       keeper goes home, its creatures outside the arena and every creature round its dungeon (its Heart's
       WB_PAUSE_SLABS, or on its ground) stand still: no turn of theirs is played and nothing harms them. A dying
       creature dies on. The machine that runs the world decides; a joined machine is sent the result.) */
    if ((game.world_boss_phase < WBP_Fight) || (thing == NULL) || (thing->class_id != TCls_Creature) || !world_endless_active())
        return false;
    if (WB_BLACKGLASS && thing->index == wb_boss_idx && (wb_lord_waiting() || wb.abyss.defeated))
        return true;
    /* Keep the garrison in its rooms until a breach. A flying defender
     * must not engage through a gate or leave its room by Teleport. */
    if (WB_BLACKGLASS && thing->owner == PLAYER_GOOD && world_apart_thing(thing))
    {
        for (int stage=wb.abyss.stage+1; stage<=WB_THRONE; ++stage)
        {
            const struct WbRoom *room=&wb.rooms[stage];
            for (int i=0; i<room->count && i<WB_ROOM_CAPACITY; ++i)
                if (room->guards[i].index==thing->index && room->guards[i].born==thing->creation_turn)
                    return true;
        }
    }
    wb_away_update();
    if ((wb_away_n == 0) || creature_is_dying(thing) || world_apart_thing(thing))
        return false;
    const PlayerNumber o = thing->owner;
    const MapSubtlCoord sx = thing->mappos.x.stl.num, sy = thing->mappos.y.stl.num;
    const struct SlabMap *slb = get_slabmap_for_subtile(sx, sy);
    const PlayerNumber ground = slabmap_block_invalid(slb) ? PLAYER_NONE : slabmap_owner(slb);
    for (int i = 0; i < wb_away_n; i++)
    {
        const PlayerNumber p = wb_away_p[i];
        if ((o == p) || (ground == p))
            return true;
        if (wb_away_heart[i] && (abs((int)sx - (int)wb_away_x[i]) <= WB_PAUSE_SLABS * STL_PER_SLB) &&
            (abs((int)sy - (int)wb_away_y[i]) <= WB_PAUSE_SLABS * STL_PER_SLB))
            return true;
    }
    return false;
}

/** Where a camera may be while its keeper is at the fight: the arena without WB_VIEW_MARGIN slabs along its walls
 *  (map coordinates). On a joined machine the arena's ground may not have come yet: its place is known all the same. */
static TbBool wb_view_box(MapCoord *bx1, MapCoord *by1, MapCoord *bx2, MapCoord *by2)
{
    MapSlabCoord cx, cy;
    if (!world_engine_slab(WB_ARENA_X, WB_ARENA_Y, &cx, &cy) && !world_engine_slab_unloaded(WB_ARENA_X, WB_ARENA_Y, &cx, &cy))
        return false;
    const int rx = WB_HALF_X - WB_VIEW_MARGIN, ry = WB_HALF_Y - WB_VIEW_MARGIN;
    *bx1 = subtile_coord(slab_subtile(cx - rx, 0), 0);
    *by1 = subtile_coord(slab_subtile(cy - ry, 0), 0);
    *bx2 = subtile_coord(slab_subtile(cx + rx, 2), COORD_PER_STL - 1);
    *by2 = subtile_coord(slab_subtile(cy + ry, 2), COORD_PER_STL - 1);
    return true;
}

/** Is this machine's keeper at a fight (in the arena, from the fight's start until it goes home)? */
static TbBool wb_me_at_fight(void)
{
    const PlayerNumber me = my_player_number;
    return world_endless_active() && (game.world_boss_phase >= WBP_Fight) && (me >= 0) && (me < PLAYERS_MAX) &&
        (game.world_boss_joined[me] == 1) && !observer_is_active() && !netstate_dedicated();
}

TbBool world_boss_view_box(MapCoord *x1, MapCoord *y1, MapCoord *x2, MapCoord *y2)
{
    return wb_me_at_fight() && wb_view_box(x1, y1, x2, y2);
}

TbBool world_boss_map_locked(int64_t *wx, int64_t *wy)
{
    if (!wb_me_at_fight())
        return false;
    *wx = WB_ARENA_X;
    *wy = WB_ARENA_Y;
    return true;
}

/* A keeper's creatures are waiting in the world apart with no fight on (wb_sweep_apart): its ground stays loaded */
static TbBool wb_waiting_apart;

void world_boss_want_chunks(void (*want)(int64_t wx, int64_t wy, int r))
{
    if (!world_endless_active())
        return;
    if (game.world_boss_phase >= WBP_Fight)
        want(WB_ARENA_X, WB_ARENA_Y, 2);
    else if (wb_waiting_apart)
        want(WB_APART_X, WB_APART_Y, 2);
}

/** Where this fight's arena goes: the world apart. */
static TbBool wb_choose_arena(void)
{
    if (!world_apart_slab(WB_APART_X - WB_ARENA_HALF - WB_WALL - 16, WB_APART_Y - WB_ARENA_HALF - WB_WALL - 16))
        return false;
    game.world_boss_arena_x = (int32_t)WB_APART_X;
    game.world_boss_arena_y = (int32_t)WB_APART_Y;
    SYNCLOG("World boss: the arena goes to the world apart, world slab (%ld,%ld)", (long)WB_APART_X, (long)WB_APART_Y);
    return true;
}

/** Does an object of this kind already stand on this slab's middle? (A lost fight is fought again in the same arena:
 *  its lights are not put up twice.) */
static TbBool wb_has_object(ThingModel model, MapSlabCoord sx, MapSlabCoord sy)
{
    const struct Map *mapblk = get_map_block_at(slab_subtile_center(sx), slab_subtile_center(sy));
    long guard = 0;
    for (ThingIndex i = get_mapwho_thing_index(mapblk); (i != 0) && (guard++ < (long)THINGS_COUNT);)
    {
        const struct Thing *thing = thing_get(i);
        if (thing_is_invalid(thing))
            break;
        i = thing->next_on_mapblk;
        if ((thing->class_id == TCls_Object) && (thing->model == model))
            return true;
    }
    return false;
}

static void wb_furnish(const char *name, int x, int y)
{
    const long model = get_id(object_desc, name);
    if (model <= 0 || wb_has_object(model, x, y))
        return;
    struct Coord3d pos = {0};
    pos.x.val = subtile_coord_center(slab_subtile_center(x));
    pos.y.val = subtile_coord_center(slab_subtile_center(y));
    pos.z.val = get_floor_height_at(&pos);
    struct Thing *obj = create_object(&pos, model, PLAYER_GOOD, -1);
    if (thing_exists(obj) && !strcmp(name, "CANDLESTCK"))
    {
        /* Broad static pools overlap between the six-slab rows. Keep
         * ownership on the prop so arena teardown releases each light. */
        struct InitLight light = {0};
        light.mappos = pos;
        light.mappos.z.val += COORD_PER_STL;
        light.radius = 6 * WB_SLAB;
        light.intensity = 48;
        if (obj->light_id)
            light_delete_light(obj->light_id);
        obj->light_id = light_create_light(&light);
    }
}

static int wb_gate_x(int side, int x1, int x2)
{
    return side ? x2 - 6 : x1 + 6;
}

static void wb_light_arena_strip(int strip, int total)
{
    MapSlabCoord x1, y1, x2, y2;
    if (!wb_engine_box(&x1, &y1, &x2, &y2) || (total <= 0))
        return;
    const MapSubtlCoord sx1 = slab_subtile(x1 - WB_WALL, 0);
    const MapSubtlCoord sx2 = slab_subtile(x2 + WB_WALL, 2);
    const MapSubtlCoord sy_min = slab_subtile(y1 - WB_WALL, 0);
    const MapSubtlCoord sy_max = slab_subtile(y2 + WB_WALL, 2);
    const long rows = (long)(sy_max - sy_min + 1);
    const MapSubtlCoord sy1 = sy_min + (MapSubtlCoord)((rows * strip) / total);
    const MapSubtlCoord sy2 = (strip + 1 >= total) ? sy_max : (sy_min + (MapSubtlCoord)((rows * (strip + 1)) / total) - 1);
    if (sy1 <= sy2)
        light_render_area_now(sx1, sy1, sx2, sy2);
}

/* Four independently bevelled corners remove at most 84 of 1089 slabs.
 * Even the shortest diagonal leaves both gates over four slabs inside. */
static TbBool wb_cut_arena(TbBool light_now)
{
    world_load_chunks_round_world(WB_ARENA_X, WB_ARENA_Y, 2);
    MapSlabCoord x1, y1, x2, y2;
    if (!wb_engine_box(&x1, &y1, &x2, &y2))
        return false;
    const int cx = (x1+x2)/2, cy = (y1+y2)/2;
    int cut[4];
    for (int i = 0; i < 4; i++)
        cut[i] = 2 + GAME_RANDOM(5);
    const TbBool dirt = game.world_boss_kind == 1;
    /* Rebuild decoration if the last fight ended before the pages froze. */
    const struct StructureList *list = get_list_for_thing_class(TCls_Object);
    for (ThingIndex i = list->index; i; )
    {
        struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        i = t->next_of_class;
        if (world_apart_thing(t))
            delete_thing_structure(t, 0);
    }
    wb_keep_clear();
    if (WB_BLACKGLASS)
    {
        if (!wb_keep_build(x1,y1))
            return false;
    }
    else
    {
        const int bx1 = x1 - WB_WALL, by1 = y1 - WB_WALL;
        const int bx2 = x2 + WB_WALL, by2 = y2 + WB_WALL;
        for (int y = by1; y <= by2; y++)
            for (int x = bx1; x <= bx2; x++)
            {
                *slab_ext_ptr(get_slab_number(x,y)) = *slab_ext_initial_ptr(get_slab_number(x,y)) = 0;
                const int dx = min(x-x1, x2-x), dy = min(y-y1, y2-y);
                const int bevel = cut[(x > cx) + 2*(y > cy)];
                const TbBool inside = dx >= 0 && dy >= 0 && dx+dy >= bevel;
                const TbBool wall = !inside && dx >= -1 && dy >= -1 && dx+dy >= bevel-2;
                const TbBool north = y == y1-1 && dx >= bevel;
                SlabKind want = SlbT_ROCK;
                if (inside)
                    want = dirt && y >= y1+2 ? SlbT_PATH : SlbT_CLAIMED;
                else if (north || (wall && !dirt))
                    want = north && (abs(x-cx)%4 == 0) ? SlbT_WALLWTWINS :
                        ((x+y)%4 == 0 ? SlbT_WALLTORCH : SlbT_WALLDRAPE);
                const PlayerNumber owner = (want == SlbT_ROCK || want == SlbT_PATH) ? game.neutral_player_num : PLAYER_GOOD;
                struct SlabMap *slb = get_slabmap_block(x,y);
                if (slabmap_block_invalid(slb))
                    return false;
                slb->kind = alter_rock_style(want, x, y, owner);
                set_slab_owner(x, y, owner);
            }
        for (int y = by1; y <= by2; y++)
            for (int x = bx1; x <= bx2; x++)
            {
                struct SlabMap *slb = get_slabmap_block(x,y);
                place_single_slab_type_on_map(slb->kind, x, y, slabmap_owner(slb));
                do_slab_efficiency_alteration(x, y);
            }
        panel_map_update(slab_subtile(bx1, 0), slab_subtile(by1, 0),
            (bx2 - bx1 + 1) * STL_PER_SLB, (by2 - by1 + 1) * STL_PER_SLB);
        update_blocks_in_area(slab_subtile(bx1 - 1, 0), slab_subtile(by1 - 1, 0),
            slab_subtile(bx2 + 1, 2), slab_subtile(by2 + 1, 2));
        for (int i = 0; i < 4; i++)
        {
            const int x = (i&1) ? x2 : x1, y = (i&2) ? y2 : y1;
            wb_furnish("ROCK_PILLAR", x + ((i&1) ? -cut[i] : cut[i]), y);
            wb_furnish("ROCK_PILLAR", x, y + ((i&2) ? -cut[i] : cut[i]));
        }
        for (int side = 0; side < 2; side++)
        {
            wb_furnish("HERO_GATE", wb_gate_x(side,x1,x2), y1+6);
            wb_furnish("TEMPLE_STATUE", cx+(side ? 5 : -5), y1);
        }
        for (int y = y1+4; y <= y2-4; y += 6)
            for (int x = x1+4; x <= x2-4; x += 6)
                wb_furnish("CANDLESTCK", x, y);
    }
    if (light_now)
    {
        wb_arena_cut = true;
        /* its light, now: a dedicated server works light out only round its own view, so the arena's pages would go to
           the players unlit */
        wb_light_arena_strip(0, 1);
    }
    SYNCLOG("World boss: the arena is cut at engine slabs (%d,%d)-(%d,%d)", (int)x1, (int)y1, (int)x2, (int)y2);
    return true;
}

/** The server moves the dungeon cameras of a player's users (game state): a camera packet holds a position relative
 *  to where the server has the camera, so a jump of thousands of slabs can't come from the player's machine (it came
 *  as 40 slabs, and the stream never sent the arena). The player's machine moves its own camera too. */
static void wb_users_camera(PlayerNumber p, MapCoord x, MapCoord y)
{
    for (NetUserId u = 0; u < MAX_NET_USERS; u++)
    {
        if (get_net_user_player_number(u) != p)
            continue;
        struct UserState *ustate = get_user_state(u);
        if (user_state_invalid(ustate))
            continue;
        ustate->dungeon_camera.x = x;
        ustate->dungeon_camera.y = y;
    }
}

static void wb_move_to(struct Thing *thing, MapSlabCoord sx, MapSlabCoord sy, int k)
{
    struct Coord3d pos;
    pos.x.val = subtile_coord_center(slab_subtile_center(sx)) + (MapCoord)(((k * 53) % 129) - 64);
    pos.y.val = subtile_coord_center(slab_subtile_center(sy)) + (MapCoord)(((k * 97) % 129) - 64);
    pos.z.val = 0;
    pos.z.val = get_thing_height_at(thing, &pos);
    move_thing_in_map(thing, &pos);
    reset_interpolation_of_thing(thing);
    create_effect(&thing->mappos, TngEff_RoomSparkeMedium, thing->owner);
}

/* the creation turn of each pick, so a thing index used again for another creature is not taken for it (not saved:
   after a load 0, which is not checked) */
static GameTurn wb_pick_turn[PLAYERS_MAX][WB_TEAM_MAX];

/** May this creature go to the fight: not held in an enemy's Prison or Torture Chamber, not knocked out (a captive
 *  keeps its owner, and the fight would carry it out of its cell and send it home). */
static TbBool wb_free_to_go(const struct Thing *thing)
{
    return !creature_is_kept_in_custody(thing) && !creature_is_being_unconscious(thing);
}

/** Can this keeper send this thing: a living creature of its own that is free to go, not an imp, and not the spirit
 *  a joined player's seat keeps as a creature. */
static TbBool wb_may_go(const struct Thing *thing, PlayerNumber p)
{
    return thing_exists(thing) && (thing->class_id == TCls_Creature) && (thing->owner == p) && !creature_is_dying(thing) &&
        !thing_is_creature_digger(thing) && ((get_creature_model_flags(thing) & CMF_IsSpectator) == 0) &&
        wb_free_to_go(thing);
}

/** Is this one of the creatures a player sent, still alive? */
static TbBool wb_pick_alive(PlayerNumber p, int k, struct Thing **out)
{
    struct Thing *thing = thing_get(wb_picks[p][k]);
    if ((wb_picks[p][k] == 0) || !thing_exists(thing) || (thing->class_id != TCls_Creature) || (thing->owner != p) ||
        creature_is_dying(thing) || ((wb_pick_turn[p][k] != 0) && (thing->creation_turn != wb_pick_turn[p][k])))
        return false;
    *out = thing;
    return true;
}

/* The first seconds after the boss falls the creatures sent celebrate where they stand (the user, 2026-11-30: "when the
   fight is won, make the creatures play their "celebration" animation for 6 seconds"), then they wander */
#define WB_CELEBRATE_TURNS (6 * 20)
#define WB_CLEARED_TURNS (3 * 20)
#define WB_ABYSS_END_TURNS (BATFORM_SCATTER_TURNS + 2 * 20 + WB_CLEARED_TURNS)
static uint8_t wb_cheers[PLAYERS_MAX][WB_TEAM_MAX];

/* Before the report, the replicated deadline includes the presentation
 * plus the full loot period. The report then holds the loot clock at 30s. */
static int wb_before_report(void)
{
    if (!WB_BLACKGLASS || game.world_boss_phase != WBP_Loot)
        return 0;
    return max(0, (GameTurnDelta)(game.world_boss_until - game.play_gameturn) - WB_LOOT_TURNS);
}

static TbBool wb_celebrating(void)
{
    if (WB_BLACKGLASS) return wb_before_report() > WB_CLEARED_TURNS;
    /* (worked out from the loot's countdown, which is saved: the same on every machine and after a load) */
    return (game.world_boss_phase == WBP_Loot) &&
        ((GameTurnDelta)(game.world_boss_until - game.play_gameturn) > (GameTurnDelta)(WB_LOOT_TURNS - WB_CELEBRATE_TURNS));
}

static long wb_happy_voices; /* the watch: happy voices this celebration */

static void wb_celebrate_turn(void)
{
    if (!wb_celebrating())
    {
        wb_happy_voices = 0;
        return;
    }
    int n = 0;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
    {
        if (game.world_boss_joined[p] != 1)
            continue;
        for (int k = 0; k < (int)wb_pick_n[p]; k++)
        {
            struct Thing *thing;
            if (!wb_pick_alive(p, k, &thing) || !world_apart_thing(thing) || thing_is_picked_up(thing) ||
                ((thing->alloc_flags & TAlF_IsControlled) != 0))
                continue; /* (one the player has taken over moves as the player steers it) */
            struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
            if (creature_control_invalid(cctrl))
                continue;
            if (WB_BLACKGLASS && wb_cheers[p][k] >= 3)
                continue;
            /* its happy voice, as the game's own celebrating creature has (creature_states_mood.c; the user, 2026-12-01:
               "the creatures celebrating ... aren't playing their happiness audio"); thin clients hear it through the
               sample's own forwarding */
            if ((cctrl->instance_id == CrInst_NULL) || (cctrl->instance_id == CrInst_CELEBRATE_SHORT))
            {
                if (get_gameturn() - cctrl->mood.last_mood_sound_turn > 32)
                {
                    play_creature_sound(thing, CrSnd_Happy, 2, 0);
                    cctrl->mood.last_mood_sound_turn = get_gameturn();
                    wb_happy_voices++;
                }
            }
            if (cctrl->instance_id != CrInst_NULL)
            {
                n += (cctrl->instance_id == CrInst_CELEBRATE_SHORT) ? 1 : 0;
                continue; /* (a blow begun as the boss fell ends first; a celebration goes on) */
            }
            if (get_creature_state_besides_interruptions(thing) != CrSt_CreatureDoingNothing)
            {
                /* it stops where it is: the fight's chase or walk is over */
                cleanup_current_thing_state(thing);
                internal_set_thing_state(thing, CrSt_CreatureDoingNothing);
                creature_set_speed(thing, 0);
            }
            set_creature_instance(thing, CrInst_CELEBRATE_SHORT, 0, 0);
            if (WB_BLACKGLASS && cctrl->instance_id == CrInst_CELEBRATE_SHORT)
                ++wb_cheers[p][k];
            n++;
        }
    }
    if (wb_watching() && (((game.world_boss_until - game.play_gameturn) % 20) == 0))
        SYNCLOG("World boss: %d creatures celebrate (%ld happy voices so far)", n, wb_happy_voices);
}

int world_boss_role_of(const struct Thing *thing)
{
    /* (asked by the game's combat for every creature that fights anywhere: the fight's phase first) */
    if ((wb_boss_idx == 0) || (game.world_boss_phase != WBP_Fight) || (wb_travel != 0) || (thing == NULL) ||
        (thing->class_id != TCls_Creature) || !world_endless_active())
        return WBR_None;
    const PlayerNumber p = thing->owner;
    if ((p < 0) || (p >= PLAYERS_MAX) || (game.world_boss_joined[p] != 1))
        return WBR_None;
    for (int k = 0; k < (int)wb_pick_n[p]; k++)
        if (wb_picks[p][k] == thing->index)
        {
            struct Thing *alive;
            return wb_pick_alive(p, k, &alive) ? world_boss_role_valid(wb_pick_role[p][k]) : WBR_None;
        }
    return WBR_None;
}

/* Resurrection at the fight (world_resurrect.c, 2026-12-15, the user: "Should work in World Boss Events"): a creature of
   a team that falls there may be raised while its keeper still fights (not Defeated); raised from its body it is a new
   thing, which takes the fallen one's place on the team - its role kept - so it is driven to the boss, counted standing
   and taken home with the rest. */

/** The place on its keeper's team of the creature that was thing `was`, made at `born` (-1: none, or no fight). */
static int wb_pick_of(PlayerNumber p, ThingIndex was, GameTurn born)
{
    if (!world_endless_active() || (p < 0) || (p >= PLAYERS_MAX) || (game.world_boss_phase < WBP_Fight) ||
        (game.world_boss_joined[p] != 1) || (was == 0))
        return -1;
    for (int k = 0; k < (int)wb_pick_n[p]; k++)
        if ((wb_picks[p][k] == was) && ((wb_pick_turn[p][k] == 0) || (wb_pick_turn[p][k] == born)))
            return k;
    return -1;
}

void world_boss_note_death(const struct Thing *thing)
{
    if (game.world_boss_phase != WBP_Fight || netstate_is_client()) /* mp: server */
        return;
    const PlayerNumber p = thing->owner;
    if (wb_pick_of(p, thing->index, thing->creation_turn) >= 0 && game.world_boss_rep_deaths[p] < UINT16_MAX)
        ++game.world_boss_rep_deaths[p];
}

TbBool world_boss_may_raise(PlayerNumber plyr_idx, ThingIndex was, GameTurn born)
{
    return (wb_pick_of(plyr_idx, was, born) >= 0) && (game.world_boss_defeated[plyr_idx] == 0);
}

void world_boss_raised(struct Thing *thing, ThingIndex was, GameTurn born)
{
    const PlayerNumber p = thing->owner;
    const int k = wb_pick_of(p, was, born);
    if (k < 0)
        return;
    wb_picks[p][k] = thing->index;
    wb_pick_turn[p][k] = thing->creation_turn;
    wb.push_to[p][k] = 0;
    SYNCLOG("World boss: player %d's %s raised at the fight takes its place on the team (index %d, was %d)", (int)p,
        creature_code_name(thing->model), (int)thing->index, (int)was);
}

TbBool world_boss_on_team(const struct Thing *thing)
{
    if ((thing == NULL) || !thing_exists(thing) || (thing->class_id != TCls_Creature))
        return false;
    const int k = wb_pick_of(thing->owner, thing->index, thing->creation_turn);
    struct Thing *alive;
    return (k >= 0) && wb_pick_alive(thing->owner, k, &alive);
}

/** The greatest health among the creatures a keeper owns, sent or not (not its imps, not a joined seat's spirit). */
static long wb_keeper_top_health(PlayerNumber p)
{
    long top = 0;
    struct Dungeon *dungeon = get_players_num_dungeon(p);
    long guard = 0;
    for (long i = dungeon_invalid(dungeon) ? 0 : dungeon->creatr_list_start; (i > 0) && (guard++ < CREATURES_COUNT);)
    {
        const struct Thing *thing = thing_get(i);
        const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        if (!thing_exists(thing) || creature_control_invalid(cctrl))
            break;
        i = cctrl->players_next_creature_idx;
        if (creature_is_dying(thing) || thing_is_creature_digger(thing) ||
            ((get_creature_model_flags(thing) & CMF_IsSpectator) != 0))
            continue;
        top = max(top, (long)cctrl->max_health);
    }
    return top;
}

/** Test switch KFX_WORLD_BOSSPLAIN=1: the boss's Word of Power and blows as the game has them (no wider reach, no
 *  further throw, no Cleave), to measure what the changes add. */
static TbBool wb_plain(void)
{
    static int on = -1;
    if (on < 0)
        on = (getenv("KFX_WORLD_BOSSPLAIN") != NULL) ? 1 : 0;
    return (on != 0);
}

static TbBool wb_watching(void)
{
    static int on = -1;
    if (on < 0)
        on = (getenv("KFX_WORLD_BOSSWATCH") != NULL) ? 1 : 0;
    return (on != 0);
}

/* (the watch, KFX_WORLD_BOSSWATCH: how far a throw carried the creatures it threw, at their furthest in the two
   seconds after it) */
#define WB_THROW_WATCH 24
static ThingIndex wb_tw_idx[WB_THROW_WATCH];
static MapCoordDelta wb_tw_dist[WB_THROW_WATCH], wb_tw_far[WB_THROW_WATCH];
static int wb_tw_n;
static GameTurn wb_tw_turn;
static struct Coord3d wb_tw_from;
static const char *wb_tw_what = "";

static void wb_throw_watch_turn(void)
{
    if (wb_tw_n == 0)
        return;
    for (int i = 0; i < wb_tw_n; i++)
    {
        const struct Thing *thing = thing_get(wb_tw_idx[i]);
        if (thing_exists(thing) && (thing->class_id == TCls_Creature))
            wb_tw_far[i] = max(wb_tw_far[i], get_2d_distance(&wb_tw_from, &thing->mappos));
    }
    if ((GameTurnDelta)(game.play_gameturn - wb_tw_turn) < 40)
        return;
    long sum = 0, most = 0;
    for (int i = 0; i < wb_tw_n; i++)
    {
        const long d = (long)(wb_tw_far[i] - wb_tw_dist[i]);
        sum += d;
        most = max(most, d);
    }
    SYNCLOG("World boss watch: %s threw %d creatures back: %ld subtiles on average, %ld at the most (hundredths: %ld, %ld)",
        wb_tw_what, wb_tw_n, sum / wb_tw_n / COORD_PER_STL, most / COORD_PER_STL, sum * 100 / wb_tw_n / COORD_PER_STL,
        most * 100 / COORD_PER_STL);
    wb_tw_n = 0;
}

/** Throws a creature back from a point by about `slabs` slabs: a push that the game's own sliding carries that far
 *  (a thing loses inertia/256 of its speed each turn: its floor inertia on the ground, its air inertia above it, so
 *  a push of v slides v * 256 / inertia in all). A creature walks back towards its enemy while it still slides:
 *  measured in a fight of fifty, a push worked out for 9 subtiles carried creatures 5.3 on average and one for 6
 *  carried them 3.7, so the push is five thirds of what the sliding alone would need. */
static void wb_throw_back(struct Thing *thing, const struct Coord3d *from, int slabs, const char *what)
{
    if (slabs > 0) /* (0: the watch only measures, for the test switch KFX_WORLD_BOSSPLAIN) */
    {
        const long dist = (long)slabs * STL_PER_SLB * COORD_PER_STL;
        const TbBool in_air = (thing->mappos.z.val > thing->floor_height);
        const long inertia = max(1L, (long)(in_air ? thing->inertia_air : thing->inertia_floor));
        const long speed = max(1L, dist * inertia * 5 / (256 * 3));
        const long angle = get_angle_xy_to(from, &thing->mappos);
        thing->veloc_push_add.x.val += distance_with_angle_to_coord_x(speed, angle);
        thing->veloc_push_add.y.val += distance_with_angle_to_coord_y(speed, angle);
        thing->state_flags |= TF1_PushAdd;
        thing->pushed_by_player = PLAYER_GOOD;
        thing->last_turn_pushed = game.play_gameturn;
    }
    if (wb_watching() && ((wb_tw_n == 0) || ((wb_tw_turn == game.play_gameturn) && (wb_tw_what == what))) &&
        (wb_tw_n < WB_THROW_WATCH))
    {
        if (wb_tw_n == 0)
        {
            wb_tw_turn = game.play_gameturn;
            wb_tw_from = *from;
            wb_tw_what = what;
        }
        wb_tw_idx[wb_tw_n] = thing->index;
        wb_tw_dist[wb_tw_n] = get_2d_distance(from, &thing->mappos);
        wb_tw_far[wb_tw_n] = wb_tw_dist[wb_tw_n];
        wb_tw_n++;
    }
}

long world_boss_corpse_size(const struct Thing *thing)
{
    return world_boss_takes_all(thing) ? (long)thing->sprite_size : 0;
}

MapCoordDelta world_boss_wop_reach(const struct Thing *caster)
{
    return (world_boss_takes_all(caster) && !wb_plain()) ? (MapCoordDelta)(WB_WOP_REACH_STL * COORD_PER_STL) : 0;
}

long world_boss_effect_spread_percent(const struct Thing *efftng)
{
    /* (by the game state, so that a joined player's machine draws the same flames) */
    if (!world_endless_active() || (efftng == NULL) || (game.world_boss_thing == 0) ||
        (efftng->parent_idx != game.world_boss_thing) || (game.world_boss_phase != WBP_Fight) || wb_plain())
        return 100;
    const struct EffectConfigStats *effcst = get_effect_model_stats(efftng->model);
    if (effcst->area_affect_type != AAffT_WOPDamage)
        return 100;
    const long range = max(1L, (long)get_shot_model_stats(ShM_WordOfPower)->area_range);
    return 100 * (range + WB_WOP_REACH_STL) / range;
}

void world_boss_wop_cast(struct Thing *caster, const struct Coord3d *pos, MapCoordDelta reach)
{
    if (!world_boss_takes_all(caster) || (wb_plain() && !wb_watching()))
        return;
    int thrown = 0;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
    {
        if (game.world_boss_joined[p] != 1)
            continue;
        for (int k = 0; k < (int)wb_pick_n[p]; k++)
        {
            struct Thing *thing;
            if (!wb_pick_alive(p, k, &thing) || thing_is_picked_up(thing) || (get_2d_distance(pos, &thing->mappos) > reach))
                continue;
            wb_throw_back(thing, pos, wb_plain() ? 0 : WB_WOP_KNOCK_SLABS, "Word of Power");
            thrown++;
        }
    }
    if (wb_watching())
        SYNCLOG("World boss watch: the boss's Word of Power reaches %ld subtiles and throws %d creatures", (long)reach /
            COORD_PER_STL, thrown);
}

int world_boss_cleave(struct Thing *shooter, struct Thing *shotng, const struct Thing *target, struct Thing **struck,
    int max_struck)
{
    if (!world_boss_takes_all(shooter) || (game.world_boss_kind != 0) || wb_plain() || (shotng == NULL))
        return 0;
    if ((long)THING_RANDOM(shotng, 100) >= WB_CLEAVE_PERCENT)
        return 0;
    /* the blow strikes the nearest others in front of it too (thing_shots.c deals them its damage) */
    int nstruck = 0;
    MapCoordDelta struck_dist[WB_CLEAVE_HITS];
    max_struck = min(max_struck, WB_CLEAVE_HITS);
    for (PlayerNumber p = 0; (p < PLAYERS_MAX) && (struck != NULL); p++)
    {
        if (game.world_boss_joined[p] != 1)
            continue;
        for (int k = 0; k < (int)wb_pick_n[p]; k++)
        {
            struct Thing *thing;
            if (!wb_pick_alive(p, k, &thing) || (thing == target) || thing_is_picked_up(thing) || (thing->health < 0))
                continue;
            const MapCoordDelta d = get_2d_distance(&shooter->mappos, &thing->mappos);
            if ((d > WB_CLEAVE_REACH) || (get_angle_difference(shooter->move_angle_xy, get_angle_xy_to(&shooter->mappos,
                &thing->mappos)) > WB_CLEAVE_HIT_ARC))
                continue;
            /* kept nearest first */
            int at = nstruck;
            while ((at > 0) && (struck_dist[at - 1] > d))
                at--;
            if (at >= max_struck)
                continue;
            for (int j = min(nstruck, max_struck - 1); j > at; j--)
            {
                struck[j] = struck[j - 1];
                struck_dist[j] = struck_dist[j - 1];
            }
            struck[at] = thing;
            struck_dist[at] = d;
            nstruck = min(nstruck + 1, max_struck);
        }
    }
    int thrown = 0;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
    {
        if (game.world_boss_joined[p] != 1)
            continue;
        for (int k = 0; k < (int)wb_pick_n[p]; k++)
        {
            struct Thing *thing;
            if (!wb_pick_alive(p, k, &thing) || thing_is_picked_up(thing) ||
                (get_2d_distance(&shooter->mappos, &thing->mappos) > WB_CLEAVE_REACH))
                continue;
            /* in front of it: the creature the blow is for, and those within the arc of where it faces */
            if ((thing != target) && (get_angle_difference(shooter->move_angle_xy, get_angle_xy_to(&shooter->mappos,
                &thing->mappos)) > WB_CLEAVE_ARC))
                continue;
            wb_throw_back(thing, &shooter->mappos, WB_CLEAVE_KNOCK_SLABS, "Cleave");
            thrown++;
        }
    }
    if (wb_watching())
        SYNCLOG("World boss watch: the boss cleaves: %d creatures thrown back, %d struck besides its target", thrown,
            nstruck);
    return nstruck;
}

/* Four squads on the south rank. Each fans out behind its leader. */
static void wb_move_to_south(struct Thing *thing, int squad, int j, MapSlabCoord x1, MapSlabCoord x2, MapSlabCoord y2)
{
    if (WB_BLACKGLASS)
    {
        wb_move_to(thing,x1+13+4*squad+(j%3)-1,y2-6-(j/3)%3,j);
        return;
    }
    const int x = (x1+x2)/2 - 9 + 6*squad;
    const int lane[] = {0, -1, 1};
    wb_move_to(thing, x + lane[j%3], y2-2-j/3, j);
}

int world_boss_tank_limit(int creatures)
{
    return (max(creatures, 1) + 9) / 10;
}

/******************************************************************************/
/* The Battle Report (2026-12-12): "Damage Dealt, Assisted, Healed, Deaths, Rating" and a grade F E D C B A S */

void world_boss_on_damage(const struct Thing *victim, HitPoints dmg, PlayerNumber from)
{
    if ((dmg <= 0) || !world_endless_active() || (game.world_boss_phase != WBP_Fight) || netstate_is_client() || /* mp: server */
        !thing_is_creature(victim))
        return;
    if ((wb_boss_idx > 0) && (victim->index == wb_boss_idx))
    {
        wb.fall = victim->mappos;
        if ((from >= 0) && (from < PLAYERS_MAX) && (game.world_boss_joined[from] == 1))
            wb_perf_dmg[from] += dmg;
        return;
    }
    if (wb_hits_on() && (wb_hit_victim == victim->index))
    {
        /* (the boss's last-used ability and how long ago: its blow, or the spell whose shot is landing) */
        int last_i = 0, now_i = 0;
        GameTurn last_t = 0;
        long dist = -1;
        struct Thing *boss = (wb_boss_idx > 0) ? thing_get(wb_boss_idx) : NULL;
        if (thing_is_creature(boss))
        {
            const struct CreatureControl *bctrl = creature_control_get_from_thing(boss);
            for (int32_t i = 1; (i < game.conf.crtr_conf.instances_count) && (i < INSTANCE_TYPES_MAX); i++)
                if ((bctrl->instance_use_turn[i] != 0) && ((GameTurnDelta)(game.play_gameturn - bctrl->instance_use_turn[i]) >= 0) &&
                    ((last_i == 0) || ((GameTurnDelta)(bctrl->instance_use_turn[i] - last_t) > 0)))
                    last_i = i, last_t = bctrl->instance_use_turn[i]; /* (a use turn ahead of now is a lock, not a use) */
            now_i = bctrl->instance_id;
            dist = (long)(get_2d_distance(&boss->mappos, &victim->mappos) * 10 / (STL_PER_SLB * COORD_PER_STL));
        }
        const struct CreatureControl *vctrl = creature_control_get_from_thing(victim);
        SYNCLOG("World boss hit: age %ld, doing %s, by %s %ld turns ago, from %d, on %s %d (health %ld of %ld), %.1f slabs: "
            "game %ld, after armour %ld", (long)(GameTurnDelta)(game.play_gameturn - wb_fight_start),
            (now_i > 0) ? creature_instance_code_name(now_i) : "none",
            (last_i > 0) ? creature_instance_code_name(last_i) : "none", (long)(GameTurnDelta)(game.play_gameturn - last_t),
            (int)from, thing_model_name(victim), (int)victim->index, (long)victim->health,
            creature_control_invalid(vctrl) ? 0L : (long)vctrl->max_health, (double)dist / 10.0, wb_hit_raw, (long)dmg);
        wb_hit_victim = 0;
    }
    /* (help: the harm a keeper's Tanks took from the boss) */
    if ((from == PLAYER_GOOD) && (victim->owner < PLAYERS_MAX) && (game.world_boss_joined[victim->owner] == 1) &&
        (world_boss_role_of(victim) == WBR_Tank))
        wb_perf_assist[victim->owner] += dmg;
}

void world_boss_note_support(PlayerNumber plyr_idx, long healed)
{
    if ((plyr_idx >= PLAYERS_MAX) || (game.world_boss_phase != WBP_Fight) || netstate_is_client()) /* mp: server */
        return;
    if (healed > 0)
        wb_perf_heal[plyr_idx] += healed;
    else
        wb_perf_assist[plyr_idx] += 100;
}

/** Is a creature at the fight still fighting as Close Combat, Tank or Ranged Combat (standing, not knocked out), on
 *  any keeper's team? While one is, Healers and Support stand back and only help (the user, 2026-12-13: "These two
 *  roles should only start close combat if there is no Close Combat, Tank, Ranged combat creatures left"). Worked out
 *  once a turn. */
TbBool world_boss_fighters_left(void)
{
    static GameTurn turn = 0;
    static TbBool any = false, have = false;
    if (have && (turn == game.play_gameturn))
        return any;
    have = true;
    turn = game.play_gameturn;
    any = false;
    if (!world_endless_active() || (game.world_boss_phase != WBP_Fight))
        return any;
    for (PlayerNumber p = 0; (p < PLAYERS_MAX) && !any; p++)
    {
        if (game.world_boss_joined[p] != 1)
            continue;
        for (int k = 0; (k < (int)wb_pick_n[p]) && !any; k++)
        {
            struct Thing *thing;
            if (!wb_pick_alive(p, k, &thing) || creature_is_being_unconscious(thing))
                continue;
            const int role = world_boss_role_valid(wb_pick_role[p][k]);
            if ((role == WBR_Close) || (role == WBR_Tank) || (role == WBR_Ranged))
                any = true;
        }
    }
    return any;
}

static int wb_alive_count(PlayerNumber p)
{
    int alive = 0;
    for (int k = 0; k < (int)wb_pick_n[p]; k++)
    {
        struct Thing *thing;
        if (wb_pick_alive(p, k, &thing) && !creature_is_being_unconscious(thing))
            alive++; /* (a knocked-out creature - a fallen Champion - is not standing) */
    }
    return alive;
}

static long wb_perf_gold(PlayerNumber p)
{
    return 10000L + wb_share_gold(p) * (long)wb_perf[p] / 100L;
}

/** At the boss's fall: each keeper's performance, 0-100: its share of the work (harm, help and healing added up) against
 *  the keepers' average, 70 at the average or above, and 30 reduced in proportion to deaths, including revived casualties; a keeper whose
 *  creatures all fell has none. Grades: S 90, A 80, B 70, C 60, D 45, E 30, F below. */
static char wb_grade_letter(int perf)
{
    return (perf >= 90) ? 'S' : (perf >= 80) ? 'A' : (perf >= 70) ? 'B' : (perf >= 60) ? 'C' : (perf >= 45) ? 'D' :
        (perf >= 30) ? 'E' : 'F';
}

static void wb_rate(void)
{
    int64_t total = 0;
    int n = 0;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
        if (wb_sent_n[p] > 0)
        {
            total += wb_perf_dmg[p] + wb_perf_assist[p] + wb_perf_heal[p];
            n++;
        }
    const int64_t avg = (n > 0) ? total / n : 0;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
    {
        if (wb_sent_n[p] == 0)
            continue; /* (a keeper whose creatures all fell is in the report too, with none: its grade F) */
        const int64_t mine = wb_perf_dmg[p] + wb_perf_assist[p] + wb_perf_heal[p];
        const int64_t share = (avg > 0) ? min((int64_t)1000, mine * 1000 / avg) : 1000;
        const int alive = wb_alive_count(p);
        const int deaths = game.world_boss_rep_deaths[p];
        const int survival = max(0, (int)wb_sent_n[p] - deaths) * 30 / wb_sent_n[p];
        int perf = (int)(share * 70 / 1000) + survival;
        if (game.world_boss_defeated[p] != 0)
            perf = 0;
        perf = max(0, min(perf, 100));
        wb_perf[p] = (uint8_t)perf;
        game.world_boss_rep_dmg[p] = (int32_t)min(wb_perf_dmg[p], (int64_t)INT32_MAX);
        game.world_boss_rep_assist[p] = (int32_t)min(wb_perf_assist[p], (int64_t)INT32_MAX);
        game.world_boss_rep_heal[p] = (int32_t)min(wb_perf_heal[p], (int64_t)INT32_MAX);
        game.world_boss_rep_grade[p] = (uint8_t)(perf + 1); /* (the rating 0-100, and 1 more: 0 is none) */
        game.world_boss_rep_closed[p] = (world_player_is_human(p) && (game.world_boss_defeated[p] == 0)) ? 0 : 1;
        SYNCLOG("World boss: player %d's Battle Report: harm %lld, help %lld, healing %lld; %d of %d creatures standing; %d deaths; "
            "performance %d, grade %c", (int)p, (long long)wb_perf_dmg[p], (long long)wb_perf_assist[p],
            (long long)wb_perf_heal[p], alive, (int)wb_sent_n[p], deaths, perf, wb_grade_letter(perf));
    }
}

/** A keeper's join is whole: the creatures of the list that may go are its team. The first keeper to join starts the
 *  wait for the others (WB_OPEN_TURNS). */
static void wb_commit_join(PlayerNumber p)
{
    int n = 0;
    memset(wb_picks[p], 0, sizeof(wb_picks[p]));
    memset(wb_pick_turn[p], 0, sizeof(wb_pick_turn[p]));
    memset(wb_pick_role[p], 0, sizeof(wb_pick_role[p]));
    int roles[WBR_COUNT] = {0};
    const int limit = wb_team_limit_p(p);
    for (int k = 0; (k < (int)wb_pend_n[p]) && (n < limit); k++)
    {
        const ThingIndex idx = wb_pend[p][k];
        struct Thing *thing = thing_get(idx);
        if ((idx == 0) || !wb_may_go(thing, p))
            continue;
        TbBool twice = false;
        for (int j = 0; (j < n) && !twice; j++)
            twice = (wb_picks[p][j] == idx);
        if (twice)
            continue;
        wb_pick_turn[p][n] = thing->creation_turn;
        wb_pick_role[p][n] = (uint8_t)world_boss_role_valid(wb_pend_role[p][k]);
        roles[wb_pick_role[p][n]]++;
        wb_picks[p][n++] = idx;
    }
    /* 1 Tank a 10 creatures of the team (the user, 2026-12-11; 1-10 creatures 1, 11-20 2): the first ones listed keep it,
       the rest fight as Close Combat (the Join window already keeps to it; this is a machine's that doesn't) */
    const int tank_limit = world_boss_tank_limit(n);
    int tanks = 0, demoted = 0;
    for (int k = 0; k < n; k++)
    {
        if (wb_pick_role[p][k] != WBR_Tank)
            continue;
        if (++tanks <= tank_limit)
            continue;
        wb_pick_role[p][k] = WBR_Close;
        roles[WBR_Tank]--;
        roles[WBR_Close]++;
        demoted++;
    }
    if (demoted > 0)
        SYNCLOG("World boss: player %d asked for %d tanks, %d at most for %d creatures: %d made Close Combat", (int)p, tanks,
            tank_limit, n, demoted);
    const int asked = (int)wb_pend_n[p];
    {
        /* (the event's thirty creatures, all keepers together: 2026-12-12) */
        const int room = max(0, WB_EVENT_CREATURES - wb_lobby_creatures(p));
        if (n > room)
        {
            SYNCLOG("World boss: player %d sends %d creatures, %d of the event's %d are left: the rest stay home", (int)p, n,
                room, WB_EVENT_CREATURES);
            n = room;
        }
    }
    wb_pick_n[p] = (uint16_t)n;
    wb_pend_n[p] = 0;
    const int others = wb_lobby_count(p);
    const TbBool was = (game.world_boss_joined[p] != 0) || (game.world_boss_lobby[p] != 0);
    if (!was && (others >= WB_PLAYERS_LIMIT))
    {
        /* the event is full: this keeper stays out */
        memset(wb_picks[p], 0, sizeof(wb_picks[p]));
        memset(wb_pick_turn[p], 0, sizeof(wb_pick_turn[p]));
        wb_pick_n[p] = 0;
        SYNCLOG("World boss: player %d cannot join: the event is full (%d keepers)", (int)p, WB_PLAYERS_LIMIT);
        return;
    }
    game.world_boss_joined[p] = (n > 0) ? 1 : 0;
    game.world_boss_lobby[p] = (uint8_t)min(n, 255);
    memset(game.world_boss_lobby_roles[p], 0, sizeof(game.world_boss_lobby_roles[p]));
    for (int r = WBR_Close; r < WBR_COUNT; r++)
        game.world_boss_lobby_roles[p][r] = (uint8_t)min(roles[r], 255);
    if (!was && (n > 0))
        wb_lobby_shares();
    SYNCLOG("World boss: player %d %s with %d creatures (%d asked for); roles: %d close, %d ranged, %d tank, %d support, "
        "%d none", (int)p, (n > 0) ? "joins" : "doesn't join", n, asked, roles[WBR_Close], roles[WBR_Ranged], roles[WBR_Tank],
        roles[WBR_Support], roles[WBR_None]);
}

/** A join comes in pieces, since a packet has room for three creatures: two thing indexes in par1 and one in the low
 *  half of par2, the piece's place in the list in par2's bits 16-23 and the list's length in bits 24-31. The pieces
 *  come in order; the first empties the list and the last makes the join (a piece out of order is dropped, and the
 *  player's machine sends the join again). Length 0 takes the join back. par3 (2026-11-30): the three creatures' combat
 *  roles, three bits each (enum WorldBossRole; 0: none). */
static int wb_lobby_count(PlayerNumber except)
{
    int n = 0;
    for (PlayerNumber q = 0; q < PLAYERS_MAX; q++)
        n += ((q != except) && ((game.world_boss_lobby[q] != 0) || (game.world_boss_joined[q] != 0))) ? 1 : 0;
    return n;
}

/** A keeper came into the Players list: the shares get smaller - a ready keeper with more than its share now is not
 *  ready any more (its machine unticks the extra ones), the list's numbers no more than the share (the server). */
static void wb_lobby_shares(void)
{
    for (PlayerNumber q = 0; q < PLAYERS_MAX; q++)
    {
        if ((game.world_boss_lobby[q] == 0) && (game.world_boss_joined[q] == 0))
            continue;
        const int share = wb_team_limit_p(q);
        if (game.world_boss_joined[q] && ((int)wb_pick_n[q] > share))
        {
            game.world_boss_joined[q] = 0;
            wb_pick_n[q] = 0;
            SYNCLOG("World boss: player %d is not ready any more: another keeper came, its share is %d now", (int)q, share);
            world_misdeeds_tell(q, "Another keeper joined the World Boss: your share of creatures is smaller now. Pick again, then Ready.");
        }
        if ((int)game.world_boss_lobby[q] > share)
            game.world_boss_lobby[q] = (uint8_t)share;
    }
}

static int wb_lobby_creatures(PlayerNumber except)
{
    int n = 0;
    for (PlayerNumber q = 0; q < PLAYERS_MAX; q++)
        if (q != except)
            n += game.world_boss_joined[q] ? (int)wb_pick_n[q] : (int)game.world_boss_lobby[q];
    return n;
}

/** A command in a join packet of length 255 (2026-12-12): WBC_LOBBY (par1: the creatures ticked in bits 25-31, their
 *  roles' counts five bits a role from Close Combat on; not ready: a keeper who was is not any more), WBC_REPORT_OK,
 *  WBC_HOME. */
static void wb_packet_cmd(PlayerNumber p, int cmd, uint32_t par1, uint16_t par3)
{
    switch (cmd)
    {
    case WBC_LOBBY:
    {
        if (game.world_boss_phase != WBP_Open)
            return;
        const int ticked = (int)min(par1 >> 25, (uint32_t)wb_team_limit_p(p)); /* (the count in bits 25-31, each role's in 5 bits from 0) */
        if ((ticked > 0) && (game.world_boss_lobby[p] == 0) && !game.world_boss_joined[p] &&
            (wb_lobby_count(p) >= WB_PLAYERS_LIMIT))
        {
            SYNCLOG("World boss: player %d cannot come into the Players list: it is full (%d keepers)", (int)p, WB_PLAYERS_LIMIT);
            return;
        }
        if (game.world_boss_joined[p])
        {
            game.world_boss_joined[p] = 0; /* (Unready: the picks stay in the list, not ready) */
            wb_pick_n[p] = 0;
            SYNCLOG("World boss: player %d is not ready any more", (int)p);
        }
        const TbBool came_in = (ticked > 0) && (game.world_boss_lobby[p] == 0);
        game.world_boss_lobby[p] = (uint8_t)ticked;
        memset(game.world_boss_lobby_roles[p], 0, sizeof(game.world_boss_lobby_roles[p]));
        for (int r = WBR_Close; (r < WBR_COUNT) && (ticked > 0); r++)
            game.world_boss_lobby_roles[p][r] = (uint8_t)((par1 >> (5 * (r - WBR_Close))) & 31u);
        (void)par3;
        if (came_in)
            wb_lobby_shares();
        return;
    }
    case WBC_REPORT_OK:
        if (!wb_before_report()) game.world_boss_rep_closed[p] = 1;
        return;
    case WBC_HOME:
        if ((game.world_boss_defeated[p] == 1) || (game.world_boss_defeated[p] == 3))
            game.world_boss_defeated[p] = 2; /* (sent home at the fight's next turn) */
        return;
    case WBC_SPECTATE:
        if (game.world_boss_defeated[p] == 1)
        {
            game.world_boss_defeated[p] = 3; /* (watching: no spells, Space or Leave goes home) */
            SYNCLOG("World boss: player %d spectates the fight", (int)p);
        }
        return;
    default:
        return;
    }
}

static TbBool wb_keep_installed(void)
{
    return get_id(creature_desc,"VAMPIRE_LORD") > 0 && get_id(creature_desc,"ZOMBIE") > 0 &&
        get_anim_id_("WB_MORPH") > 0;
}

void world_boss_packet_join(PlayerNumber plyr_idx, uint32_t par1, uint32_t par2, uint16_t par3)
{
    if (!world_endless_active() || (plyr_idx < 0) || (plyr_idx >= PLAYERS_MAX))
        return;
    const int at = (int)((par2 >> 16) & 0xFF), total = (int)((par2 >> 24) & 0xFF);
    /* One arena. The first non-empty party chooses the encounter. Recheck
     * the breach and the event on every piece, including direct Ready. */
    const int kind = ((par3 >> 15) & 1) | ((par3 >> 13) & 2);
    if (kind > WB_ABYSS || (kind == WB_ABYSS && !wb_keep_installed()))
        return;
    if ((total == 0xFF && at == WBC_LOBBY && (par1 >> 25)) || (total > 0 && total != 0xFF))
    {
        if (game.world_boss_phase != WBP_Open || game.world_boss_cooldown[kind] || kind >= world_circles_breached(plyr_idx) ||
            (wb_lobby_count(PLAYER_NONE) && game.world_boss_kind != kind))
            return;
        game.world_boss_kind = (uint8_t)kind;
    }
    if (total == 0xFF)
    {
        wb_packet_cmd(plyr_idx, at, par1, par3);
        return;
    }
    if (game.world_boss_phase != WBP_Open)
        return;
    if (total == 0)
    {
        wb_pend_n[plyr_idx] = 0;
        wb_commit_join(plyr_idx);
        return;
    }
    if (at == 0)
        wb_pend_n[plyr_idx] = 0;
    if (at != (int)wb_pend_n[plyr_idx])
    {
        SYNCLOG("World boss: a piece of player %d's join came out of order (place %d, %d expected): dropped", (int)plyr_idx,
            at, (int)wb_pend_n[plyr_idx]);
        return;
    }
    const ThingIndex in[3] = {(ThingIndex)(par1 & 0xFFFF), (ThingIndex)(par1 >> 16), (ThingIndex)(par2 & 0xFFFF)};
    for (int k = 0; (k < 3) && ((int)wb_pend_n[plyr_idx] < total); k++)
    {
        wb_pend_role[plyr_idx][wb_pend_n[plyr_idx]] = (uint8_t)world_boss_role_valid((int)((par3 >> (3 * k)) & 7));
        wb_pend[plyr_idx][wb_pend_n[plyr_idx]++] = in[k];
    }
    if ((int)wb_pend_n[plyr_idx] >= total)
        wb_commit_join(plyr_idx);
}

/** Test switch KFX_WORLD_BOSSKEEPERS: the world's computer keepers take part as players do, for a session with ten
 *  keepers and one person at the mouse (the user, 2026-11-14: "I meant AI keepers, not real players"). =1: each sends
 *  the five best creatures of its own dungeon. =2: each gets the test team the players get (KFX_WORLD_BOSSTEAM) and
 *  sends the five best of that team only, so that all the teams are the same. Without the switch a computer keeper
 *  never joins. */
static int wb_keepers_play(void)
{
    static int mode = -1;
    if (mode < 0)
    {
        const char *v = getenv("KFX_WORLD_BOSSKEEPERS");
        mode = (v != NULL) ? max(0, min(atoi(v), 2)) : 0;
    }
    return mode;
}

static GameTurn wb_team_turn[PLAYERS_MAX]; /* the turn each computer keeper's test team was made (0: it has none) */

/** An awake computer keeper of the world that has its Dungeon Heart. */
static TbBool wb_computer_keeper(PlayerNumber p)
{
    return world_player_is_keeper(p) && !world_keeper_is_passive(p) && thing_exists(find_players_dungeon_heart(p));
}

/** Would this computer keeper come (the test switch): awake, with a Heart, and with a creature it may send? */
static TbBool wb_keeper_will_come(PlayerNumber p, int mode)
{
    if ((mode == 0) || !wb_computer_keeper(p) || ((mode == 2) && (wb_team_turn[p] == 0)))
        return false;
    struct Dungeon *dungeon = get_players_num_dungeon(p);
    long guard = 0;
    for (long i = dungeon_invalid(dungeon) ? 0 : dungeon->creatr_list_start; (i > 0) && (guard++ < CREATURES_COUNT);)
    {
        struct Thing *thing = thing_get(i);
        const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        if (!thing_exists(thing) || creature_control_invalid(cctrl))
            break;
        i = cctrl->players_next_creature_idx;
        if (wb_may_go(thing, p) && !thing_is_picked_up(thing) &&
            ((mode != 2) || (thing->creation_turn == wb_team_turn[p])))
            return true;
    }
    return false;
}

#define WB_KEEPER_GAP 40 /* turns between two computer keepers being ready (two seconds) */

/** The computer keepers' part in an event that is ready (the test switch above). Each awake one joins as soon as a
 *  player is ready, with its five best creatures (the highest levels; of one level, the healthiest), while the event
 *  has room (WB_PLAYERS_LIMIT keepers). They are ready one after another, two seconds apart, the first two seconds
 *  after the player, so that the player's window counts them in ("Players ready: 3 of 10") and the last of them
 *  starts the fight, as the last player to click Ready does; the round waits for them (wb_all_joined). A computer
 *  keeper gets no share of the loot, its dungeon is not held and nothing is shown to it. When no player is ready any
 *  more (Ready was clicked again), the computer keepers are out again: a fight never begins without a player. */
static void wb_keepers_join(void)
{
    const int mode = wb_keepers_play();
    if (mode == 0)
        return;
    int humans = 0, joined = 0;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
    {
        if (!game.world_boss_joined[p])
            continue;
        joined++;
        humans += world_player_is_human(p) ? 1 : 0;
    }
    static GameTurn next_at; /* the turn the next computer keeper is ready (0: no player is ready) */
    if (humans == 0)
        next_at = 0;
    else if (next_at == 0)
        next_at = game.play_gameturn + WB_KEEPER_GAP;
    const TbBool may = (humans > 0) && ((GameTurnDelta)(game.play_gameturn - next_at) >= 0);
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
    {
        if (!world_player_is_keeper(p))
            continue;
        if (humans == 0)
        {
            if (game.world_boss_joined[p])
            {
                SYNCLOG("World boss: no player is joined any more: computer keeper %d is out again", (int)p);
                game.world_boss_joined[p] = 0;
                wb_pick_n[p] = 0;
            }
            continue;
        }
        if (!may || game.world_boss_joined[p] || (joined >= WB_PLAYERS_LIMIT) || !wb_computer_keeper(p) ||
            ((mode == 2) && (wb_team_turn[p] == 0)))
            continue;
        ThingIndex pick[WB_EVENT_CREATURES];
        int level[WB_EVENT_CREATURES];
        long health[WB_EVENT_CREATURES];
        const int lim = min(wb_team_limit_p(p), WB_EVENT_CREATURES);
        int n = 0;
        struct Dungeon *dungeon = get_players_num_dungeon(p);
        long guard = 0;
        for (long i = dungeon_invalid(dungeon) ? 0 : dungeon->creatr_list_start; (i > 0) && (guard++ < CREATURES_COUNT);)
        {
            struct Thing *thing = thing_get(i);
            const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
            if (!thing_exists(thing) || creature_control_invalid(cctrl))
                break;
            i = cctrl->players_next_creature_idx;
            if (!wb_may_go(thing, p) || thing_is_picked_up(thing) ||
                ((mode == 2) && (thing->creation_turn != wb_team_turn[p])))
                continue;
            const int l = (int)cctrl->exp_level + 1;
            const long h = (long)cctrl->max_health;
            int k = n;
            while ((k > 0) && ((level[k - 1] < l) || ((level[k - 1] == l) && (health[k - 1] < h))))
                k--;
            if (k >= lim)
                continue; /* weaker than the ones it has */
            for (int j = min(n, lim - 1); j > k; j--)
            {
                pick[j] = pick[j - 1];
                level[j] = level[j - 1];
                health[j] = health[j - 1];
            }
            pick[k] = thing->index;
            level[k] = l;
            health[k] = h;
            n = min(n + 1, lim);
        }
        if (n == 0)
            continue; /* (it has no creature to send yet: asked again next turn) */
        for (int k = 0; k < n; k++)
        {
            wb_pend[p][k] = pick[k];
            wb_pend_role[p][k] = (uint8_t)world_boss_role_default(thing_get(pick[k]), k); /* (as a player's window starts) */
        }
        wb_pend_n[p] = (uint16_t)n;
        SYNCLOG("World boss: computer keeper %d sends its %d best creatures (levels %d to %d)", (int)p, n, level[n - 1],
            level[0]);
        wb_commit_join(p);
        joined += game.world_boss_joined[p] ? 1 : 0;
        next_at = game.play_gameturn + WB_KEEPER_GAP;
        break; /* (one at a time) */
    }
}

static void wb_give_abilities(struct Thing *boss);

/** The event stays ready, with nobody joined (a fight could not begin: its keepers pick again). */
static void wb_stay_ready(const char *why)
{
    SYNCLOG("World boss: %s: the event stays ready", why);
    wb_travel = 0;
    memset(game.world_boss_joined, 0, sizeof(game.world_boss_joined));
    memset(wb_pick_n, 0, sizeof(wb_pick_n));
    memset(wb_pend_n, 0, sizeof(wb_pend_n));
    game.world_boss_phase = WBP_Open;
    game.world_boss_until = game.play_gameturn;
    game.world_boss_go = 0;
    memset(game.world_boss_lobby, 0, sizeof(game.world_boss_lobby));
    memset(game.world_boss_lobby_roles, 0, sizeof(game.world_boss_lobby_roles));
}

/** Who goes, and what they are measured by: the keepers that joined and have a creature of their team that can still
 *  go. `prune` (when the round starts): a creature that died, lies in the Hand, or was captured or knocked out since
 *  it was picked stays where it is and is off the team (it is not fetched later, and does not count as alive); a
 *  keeper with none left has not joined; and each keeper's best creature is noted (its share's measure). Returns how
 *  many keepers go. */
static int wb_census(TbBool prune, int *best_out, int64_t *team_health_out, long *top_health_out)
{
    int players = 0, best = 1;
    int64_t team_health = 0; /* the health of every creature that goes, added up */
    long top_health = 0;     /* the greatest health of one creature the keepers own */
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
    {
        if (prune)
            wb_top[p] = 0;
        if (!game.world_boss_joined[p] || (!prune && (game.world_boss_joined[p] != 1)))
            continue;
        int n = 0;
        for (int k = 0; k < (int)wb_pick_n[p]; k++)
        {
            struct Thing *thing;
            if (!wb_pick_alive(p, k, &thing) || (prune && (thing_is_picked_up(thing) || !wb_free_to_go(thing))))
            {
                if (prune)
                    wb_picks[p][k] = 0;
                continue;
            }
            n++;
            best = max(best, (int)creature_control_get_from_thing(thing)->exp_level + 1);
            team_health += (int64_t)creature_control_get_from_thing(thing)->max_health;
        }
        if (n == 0)
        {
            if (prune)
            {
                SYNCLOG("World boss: none of player %d's creatures can go: it has not joined", (int)p);
                game.world_boss_joined[p] = 0;
                wb_pick_n[p] = 0;
            }
            continue;
        }
        players++;
        /* the best creature this keeper owns, sent or not */
        if (prune)
            wb_top[p] = (uint8_t)min(world_keeper_top_level(p), 255);
        best = max(best, (int)wb_top[p]);
        top_health = max(top_health, wb_keeper_top_health(p));
    }
    *best_out = best;
    *team_health_out = team_health;
    *top_health_out = top_health;
    return players;
}

static void wb_end(TbBool won);
static void wb_bound_cameras(void);

/** A round starts: the journey begins. The keepers who go are away from this turn on, and their machines put up the
 *  loading screen; the arena, the teams and the boss follow behind it (wb_journey_turn). */
static void wb_start_fight(void)
{
    int best;
    int64_t team_health;
    long top_health;
    const int players = wb_census(true, &best, &team_health, &top_health);
    if (players == 0)
    {
        wb_stay_ready("nobody is left to fight");
        return;
    }
    if (!wb_choose_arena())
    {
        ERRORLOG("World boss: no place for an arena");
        wb_stay_ready("there is no arena");
        return;
    }
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
        if (game.world_boss_joined[p])
            game.world_boss_joined[p] = 1;
    memset(wb_perf_dmg, 0, sizeof(wb_perf_dmg));
    memset(wb_perf_assist, 0, sizeof(wb_perf_assist));
    memset(wb_perf_heal, 0, sizeof(wb_perf_heal));
    memset(game.world_boss_rep_deaths, 0, sizeof(game.world_boss_rep_deaths));
    memset(wb_perf, 0, sizeof(wb_perf));
    memset(game.world_boss_defeated, 0, sizeof(game.world_boss_defeated));
    memset(game.world_boss_rep_grade, 0, sizeof(game.world_boss_rep_grade));
    memset(game.world_boss_rep_closed, 0, sizeof(game.world_boss_rep_closed));
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
        wb_sent_n[p] = game.world_boss_joined[p] ? wb_pick_n[p] : 0;
    wb_report_wait = false;
    {
        /* the views go now (each machine takes its own view there this turn too; the ground comes with the teams) */
        MapCoord bx1, by1, bx2, by2;
        if (wb_view_box(&bx1, &by1, &bx2, &by2))
            for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
                if ((game.world_boss_joined[p] == 1) && world_player_is_human(p))
                    wb_users_camera(p, (bx1 + bx2) / 2, (by1 + by2) / 2);
    }
    wb_boss_idx = 0;
    memset(&wb, 0, sizeof(wb));
    game.world_boss_health = 100;
    game.world_boss_thing = 0;
    game.world_boss_hp = 0;
    game.world_boss_hp_max = 0;
    wb_travel = 1;
    wb_prep_stage = 0;
    wb_light_strip = 0;
    game.world_boss_phase = WBP_Fight;
    game.world_boss_until = game.play_gameturn + WB_TRAVEL_TURNS;
    SYNCLOG("World boss: the round starts: %d players are on their way to the arena (%d turns behind the loading screen)",
        players, WB_TRAVEL_TURNS);
}

/** The journey, behind the loading screens: the arena is cut in the world apart, and each keeper's creatures come in
 *  at its own place near a corner (wb_spot), its view with them. False: there is no arena (the round is off). */
static TbBool wb_teams_arrive(void)
{
    MapSlabCoord x1, y1, x2, y2;
    if ((game.world_boss_arena_x == 0 && game.world_boss_arena_y == 0) || !wb_engine_box(&x1, &y1, &x2, &y2))
        return false;
    int moved = 0;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
    {
        if (game.world_boss_joined[p] != 1)
            continue;
        if (world_player_is_human(p)) /* (a computer keeper, test switch KFX_WORLD_BOSSKEEPERS, only sends creatures) */
        {
            if (WB_BLACKGLASS)
            {
                /* The arena page is reused. Clear the previous expedition's sight. */
                conceal_map_area(p, slab_subtile(x1-1,0), slab_subtile(x2+1,2),
                    slab_subtile(y1-1,0), slab_subtile(y2+1,2), true);
            }
            else
                reveal_map_area(p, slab_subtile(x1 - 1, 0), slab_subtile(x2 + 1, 2), slab_subtile(y1 - 1, 0),
                    slab_subtile(y2 + 1, 2));
            /* the home dungeon is held as an away player's is: no training, research or experience, no alarms, the
               dread held (world_caretaker_hold; no computer takes the seat: the keeper casts spells in the arena) */
            if (!world_caretaker_active(p))
            {
                world_caretaker_hold(p, true);
                wb_care[p] = 1;
            }
            wb_users_camera(p, subtile_coord_center(slab_subtile_center((x1 + x2) / 2)),
                subtile_coord_center(slab_subtile_center(WB_BLACKGLASS ? y1+64 : (y1 + y2) / 2)));
        }
        for (int k = 0; k < (int)wb_pick_n[p]; k++)
        {
            struct Thing *thing;
            if (!wb_pick_alive(p, k, &thing))
                continue;
            cleanup_current_thing_state(thing);
            wb_move_to_south(thing, moved%4, moved/4, x1, x2, y2);
            if (WB_BLACKGLASS)
                check_map_explored(thing, thing->mappos.x.stl.num, thing->mappos.y.stl.num);
            set_start_state(thing);
            moved++;
        }
    }
    SYNCLOG("World boss: %d creatures on the south rank; the boss comes in %ld turns", moved,
        (long)max((GameTurnDelta)(game.world_boss_until - game.play_gameturn), (GameTurnDelta)0));
    return true;
}

static void wb_price_wave(int boss_level);

static int wb_keeper_boss_level(int kind, PlayerNumber p, int best)
{
    return kind ? world_threat_equivalent_level(p,20*kind,20*(kind+1)) :
        min(best + WB_BOSS_ABOVE,20);
}

static int64_t wb_health_measure(int64_t team_health, long top_health)
{
    return max(team_health,(int64_t)WB_TEAM_FLOOR * top_health);
}

int32_t world_boss_prepare_guard(struct Thing *boss, int64_t team, long strongest, int32_t saved_max)
{
    struct CreatureControl *cc = creature_control_get_from_thing(boss);
    if (creature_control_invalid(cc))
        return saved_max;
    if (!(boss->flags & TAF_ShCaptain) && cc->exp_level < 9)
    {
        const HitPoints hp = boss->health;
        init_creature_level(boss, 9);
        if (saved_max > 0)
            boss->health = hp;
    }
    boss->flags |= TAF_ShCaptain;
    boss->sprite_size = (unsigned short)(game.conf.crtr_conf.sprite_size * WB_SIZE_PERCENT / 100);
    if (saved_max <= 0)
    {
        const int64_t scaled = wb_health_measure(team, strongest) * wb_team_percent() / 100;
        saved_max = (int32_t)min((int64_t)INT32_MAX, max(scaled, (int64_t)cc->max_health));
        boss->health = saved_max;
    }
    cc->max_health = saved_max;
    return saved_max;
}

/** The journey's end: the boss appears in the arena's middle, and the fight is on. False: it could not be made. */
static TbBool wb_boss_arrives(void)
{
    int best;
    int64_t team_health;
    long top_health;
    const int players = wb_census(false, &best, &team_health, &top_health);
    MapSlabCoord x1, y1, x2, y2;
    if ((players == 0) || !wb_engine_box(&x1, &y1, &x2, &y2))
        return false;
    const int kind = game.world_boss_kind;
    const long model = get_id(creature_desc, wb_boss_kinds[kind]);
    struct Coord3d pos;
    pos.x.val = subtile_coord_center(slab_subtile_center((x1 + x2) / 2));
    pos.y.val = subtile_coord_center(slab_subtile_center(WB_BLACKGLASS ? y1+2 : (y1 + y2) / 2));
    pos.z.val = 0;
    struct Thing *boss = (model > 0) ? create_thing_at_position_then_move_to_valid_and_add_light(&pos, TCls_Creature,
        (ThingModel)model, PLAYER_GOOD) : INVALID_THING;
    if (thing_is_invalid(boss))
    {
        ERRORLOG("World boss: couldn't make %s", wb_boss_kinds[kind]);
        return false;
    }
#ifdef CREATURE_MAX_LEVEL_LIMIT
    const int cap = CREATURE_MAX_LEVEL_LIMIT;
#else
    const int cap = CREATURE_MAX_LEVEL;
#endif
    /* test switch KFX_WORLD_BOSSWEAK=1: a level 1 boss with a hundredth of its health (to see a fight won) */
    const TbBool weak = (getenv("KFX_WORLD_BOSSWEAK") != NULL);
    int level = 1;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
        if (game.world_boss_joined[p] == 1)
        {
            const int player_level = wb_keeper_boss_level(kind,p,best);
            level = max(level,player_level);
        }
    wb_boss_idx = game.world_boss_thing = boss->index;
    init_creature_level(boss, (CrtrExpLevel)(weak ? 0 : min(level, cap) - 1));
    wb.fall = boss->mappos;
    wb.next = game.play_gameturn + 80;
    struct CreatureControl *bctrl = creature_control_get_from_thing(boss);
    if (!WB_BLACKGLASS)
        wb_price_wave(bctrl->exp_level + 1);
    /* Its health is scaled to the team it meets: WB_TEAM_PERCENT of the combined health of the creatures that came,
       so a small team and a big one have a fight of much the same length. Never less than if WB_TEAM_FLOOR of the
       keepers' healthiest creature had come: sent alone, a weakling would meet a boss of straw that one Lightning
       fells, for the same loot (the level and the loot are measured by what the keepers own for the same reason). */
    const int64_t measure = wb_health_measure(team_health,top_health);
    bctrl->max_health = weak ? max(1L, (long)bctrl->max_health / 100) :
        (HitPoints)max((int64_t)1, min(measure * wb_team_percent() / 100, (int64_t)INT32_MAX));
    {
        /* test switch KFX_WORLD_BOSSHEALTH=<n>: the boss at its real level and strength, with n health (a fight a
           small test team can win, to see the whole event in a played game) */
        const char *hv = getenv("KFX_WORLD_BOSSHEALTH");
        if ((hv != NULL) && (atol(hv) > 0))
            bctrl->max_health = atol(hv);
    }
    boss->health = bctrl->max_health;
    boss->sprite_size = (unsigned short)(game.conf.crtr_conf.sprite_size * WB_SIZE_PERCENT / 100);
    wb_give_abilities(boss);
    wb_boss_idx = boss->index;
    game.world_boss_kind = (uint8_t)kind;
    game.world_boss_health = 100;
    game.world_boss_thing = boss->index;
    game.world_boss_hp = (int32_t)boss->health;
    game.world_boss_hp_max = (int32_t)bctrl->max_health;
    int creatures = 0;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
        for (int k = 0; (game.world_boss_joined[p] == 1) && (k < (int)wb_pick_n[p]); k++)
        {
            struct Thing *thing;
            creatures += wb_pick_alive(p, k, &thing) ? 1 : 0;
        }
    if (WB_BLACKGLASS)
    {
        wb.seated=true;
        /* VLORD_SLEEP already includes the occupied throne. */
        set_thing_draw(boss,get_anim_id_("VLORD_SLEEP"),256,-1,-1,0,ODC_Default);
        if (!wb_keep_stage(0,boss))
            return false;
    }
    wb_travel = 0;
    wb_fight_start = game.play_gameturn;
    world_boss_roles_watch_reset();
    wb_quiet_sum = -1;
    wb_quiet_since = game.play_gameturn;
    game.world_boss_until = game.play_gameturn; /* (a fight has no clock) */
    SYNCLOG("World boss: fight %lu: %s at level %d (%ld health: %ld%% of %lld, the team's combined health is %lld and %d "
        "of the keepers' healthiest creature make %lld) against %d creatures of %d players (the best creature they own: "
        "level %d)", (unsigned long)game.world_boss_number + 1, wb_boss_names[kind], (int)bctrl->exp_level + 1,
        (long)boss->health, wb_team_percent(), (long long)measure, (long long)team_health, WB_TEAM_FLOOR,
        (long long)((int64_t)WB_TEAM_FLOOR * top_health), creatures, players, best);
    server_admin_log("world", "A World Boss fight begins: %s against %d players", wb_boss_names[kind], players);
    return true;
}

/** A turn of the journey (the phase is WBP_Fight, wb_travel says how far it is). */
static void wb_journey_turn(void)
{
    const GameTurnDelta left = (GameTurnDelta)(game.world_boss_until - game.play_gameturn);
    if (wb_travel == 1)
    {
        /* Spread arena chunk loading, slab cutting, and lighting across the journey turns behind the loading screen
           so joiners staying in their dungeons do not stall or lag when the host enters a World Boss event. */
        const TbBool hurry = (left <= 6);
        if (wb_prep_stage == 0)
        {
            if (hurry)
            {
                world_load_chunks_round_world(WB_ARENA_X, WB_ARENA_Y, 2);
                wb_prep_stage = 1;
            }
            else if (world_load_chunks_round_world_step(WB_ARENA_X, WB_ARENA_Y, 2, WB_PREP_CHUNKS_TURN) == 0)
                wb_prep_stage = 1;
        }
        if ((wb_prep_stage == 1) && (hurry || (left <= WB_TRAVEL_TURNS - WB_TRAVEL_LEAD)))
        {
            if ((game.world_boss_arena_x == 0 && game.world_boss_arena_y == 0) || !wb_cut_arena(hurry))
            {
                SYNCLOG("World boss: there is no arena: everyone stays home, and the event is ready again");
                wb_end(false);
                return;
            }
            wb_light_strip = 0;
            wb_prep_stage = hurry ? 3 : 2;
            if (!hurry)
            {
                wb_bound_cameras();
                return;
            }
        }
        if (wb_prep_stage == 2)
        {
            if (hurry)
            {
                wb_light_arena_strip(0, 1);
                wb_arena_cut = true;
                wb_prep_stage = 3;
            }
            else
            {
                wb_light_arena_strip(wb_light_strip, WB_LIGHT_STRIPS);
                if (++wb_light_strip >= WB_LIGHT_STRIPS)
                {
                    wb_arena_cut = true;
                    wb_prep_stage = 3;
                }
                wb_bound_cameras();
                return;
            }
        }
        if (wb_prep_stage == 3)
        {
            if (wb_teams_arrive())
                wb_travel = 2;
            else
            {
                SYNCLOG("World boss: there is no arena: everyone stays home, and the event is ready again");
                wb_end(false);
                return;
            }
        }
    }
    wb_bound_cameras();
    if ((wb_travel == 2) && (left <= 0) && !wb_boss_arrives())
    {
        SYNCLOG("World boss: the boss could not be made: everyone goes home, and the event is ready again");
        wb_end(false);
    }
}

/** The boss fell: each player who joined gets a share in the arena, seen by that player only: a gold pile, two deep
 *  research books and an Increase Level box, in a row of its own along the west wall. */
static struct Coord3d wb_radial(const struct Coord3d *from, int angle, int radius);
static TbBool wb_floor(const struct Coord3d *at);
static void wb_portal_heroes(TbBool dismiss);

static void wb_scatter(PlayerNumber p)
{
    const int gems = 2 + GAME_RANDOM(3);
    for (int k = 0; k < gems; k++)
    {
        struct Thing *t = world_keepsake_drop(game.world_boss_kind+1, &wb.fall, "World Boss");
        if (!thing_exists(t))
            continue;
        if (!k) world_keepsake_mark(t,game.world_boss_kind+1,game.world_boss_kind+1);
        /* The object's owner travels with it to thin clients. The
         * server additionally tracks creation turns for the flight. */
        t->owner = p;
        struct WbGem *g = &wb.gems[p][k];
        g->index = t->index;
        g->born = t->creation_turn;
        for (int i = 0; i < 16; i++)
        {
            struct Coord3d at = wb_radial(&wb.fall, GAME_RANDOM(DEGREES_360), COORD_PER_STL + GAME_RANDOM(5*COORD_PER_STL));
            if (!wb_floor(&at))
                continue;
            g->dx = at.x.val - wb.fall.x.val;
            g->dy = at.y.val - wb.fall.y.val;
            break;
        }
    }
}

static void wb_flying_gems(void)
{
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
        for (int k = 0; k < WB_GEMS; k++)
        {
            const struct WbGem *g = &wb.gems[p][k];
            const int age = game.play_gameturn - g->born;
            if (!g->index || age < 0 || age > 20)
                continue;
            struct Thing *t = thing_get(g->index);
            if (!thing_exists(t) || t->creation_turn != g->born || !world_keepsake_gem_grade(t))
                continue;
            struct Coord3d at = wb.fall;
            at.x.val += g->dx * age / 20;
            at.y.val += g->dy * age / 20;
            at.z.val = get_floor_height_at(&at) + (20-age)*(12+9*age);
            move_thing_in_map(t,&at);
        }
}

static void wb_drop_loot(void)
{
    memset(game.world_boss_loot, 0, sizeof(game.world_boss_loot));
    memset(wb_got_books, 0, sizeof(wb_got_books));
    memset(wb_got_box, 0, sizeof(wb_got_box));
    MapSlabCoord x1, y1, x2, y2;
    if (!wb_engine_box(&x1, &y1, &x2, &y2))
        return;
    const ThingModel book = world_progress_book_model();
    const long box_model = get_id(object_desc, "SPECBOX_INCLEV");
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
    {
        if ((game.world_boss_joined[p] != 1) || !world_player_is_human(p))
            continue; /* (a keeper whose creatures all fell has gone home: no share; nor has a computer keeper one) */
        const MapSlabCoord ly = y1+(WB_BLACKGLASS ? 6 : 1), lx = (x1+x2)/2-2;
        if (game.world_boss_defeated[p] != 0)
            continue; /* ("Players that lost all their Creatures gain nothing", 2026-12-12) */
        int n = 0;
        struct Coord3d pos;
        pos.x.val = subtile_coord_center(slab_subtile_center(lx));
        pos.y.val = subtile_coord_center(slab_subtile_center(ly));
        pos.z.val = 0;
        /* by the keeper's performance (2026-12-12): gold from 10,000, 1 to 4 spellbooks, 0 to 2 boxes */
        const int perf = (int)wb_perf[p];
        const int books = max(1, min(4, 1 + (3 * perf + 50) / 100));
        const int boxes = (perf >= 90) ? 2 : (perf >= 60) ? 1 : 0;
        /* (the Pentagram's Boss Slayer: half again as much gold) */
        /* drop_gold_pile merges piles on the same tile across keepers. */
        const long amount = world_pentagram_fx(p, WFX_BOSS_SLAYER) > 0 ? wb_perf_gold(p) * 3 / 2 : wb_perf_gold(p);
        struct Thing *gold = create_gold_pile(&pos, game.neutral_player_num, amount);
        if (thing_exists(gold))
            game.world_boss_loot[p][n++] = gold->index;
        /* Only take the new head of the object list. All players see
         * their own drops at the same north-wall coordinates. */
        const ThingIndex before = get_list_for_thing_class(TCls_Object)->index;
        world_progress_drop_books(slab_subtile_center(lx + 2), slab_subtile_center(ly), game.world_boss_kind+1, -1, books);
        const struct StructureList *olist = get_list_for_thing_class(TCls_Object);
        long guard = 0;
        for (ThingIndex i = olist->index; i != before && (i > 0) && (guard++ <= (long)THINGS_COUNT) && (n < 1 + books);)
        {
            struct Thing *obj = thing_get(i);
            if (thing_is_invalid(obj))
                break;
            i = obj->next_of_class;
            if ((obj->model == book) && (obj->creation_turn == game.play_gameturn) &&
                (abs((int)subtile_slab(obj->mappos.x.stl.num) - (int)(lx + 2)) <= 2) &&
                (abs((int)subtile_slab(obj->mappos.y.stl.num) - (int)ly) <= 2))
                game.world_boss_loot[p][n++] = obj->index;
        }
        for (int b = 0; b < boxes; b++)
        {
            pos.x.val = subtile_coord_center(slab_subtile_center(lx + 4 + b));
            struct Thing *box = (box_model > 0) ? create_object(&pos, (ThingModel)box_model, game.neutral_player_num, -1) : INVALID_THING;
            if (thing_exists(box) && (n < WB_LOOT_N))
                game.world_boss_loot[p][n++] = box->index;
        }
        wb_scatter(p);
        SYNCLOG("World boss: player %d's share lies in the arena: %d things (performance %d: %ld gold, %d books from Circle %d, "
            "%d boxes; its best creature was level %d)", (int)p, n, perf, wb_perf_gold(p), books, game.world_boss_kind+1, boxes,
            wb_share_level(p));
    }
}

/** A keeper's creatures leave the arena: what is left of its team goes to its Dungeon Heart, its camera with it, and
 *  its dungeon is its own again. Returns how many came home. */
static int wb_send_home(PlayerNumber p)
{
    if (WB_BLACKGLASS)
        wb_mist_restore(p,true);
    struct Thing *heart = find_players_dungeon_heart(p);
    if (thing_exists(heart))
    {
        wb_users_camera(p, heart->mappos.x.val, heart->mappos.y.val);
        wb_home_pin[p] = game.play_gameturn + WB_HOME_TURNS;
    }
    int home = 0;
    for (int k = 0; k < (int)wb_pick_n[p]; k++)
    {
        struct Thing *thing;
        if (!wb_pick_alive(p, k, &thing))
            continue;
        if (thing_exists(heart) && creature_is_being_unconscious(thing))
        {
            /* (a knocked-out creature - a fallen Champion - is carried to the Dungeon Heart as it lies, won or lost: the
               user, 2026-12-13; its state is left as it is, so it stays down for the rest of its day) */
            wb_move_to(thing, subtile_slab(heart->mappos.x.stl.num) + 2, subtile_slab(heart->mappos.y.stl.num), k);
            SYNCLOG("World boss: player %d's %s %d lies knocked out: carried to its Dungeon Heart%s", (int)p,
                thing_model_name(thing), (int)thing->index, world_champion_is(thing) ? " (its fallen Champion)" : "");
            home++;
        } else if (thing_exists(heart))
        {
            cleanup_current_thing_state(thing);
            wb_move_to(thing, subtile_slab(heart->mappos.x.stl.num) + 2, subtile_slab(heart->mappos.y.stl.num), k);
            set_start_state(thing);
            home++;
        }
    }
    if (wb_care[p])
    {
        world_caretaker_hold(p, false);
        wb_care[p] = 0;
    }
    return home;
}

/** The fight is over. Won (the 30 seconds after the boss fell are up): the survivors go home, what each keeper
 *  collected waits in its storage (gold went to the Treasury when the Hand took it), what nobody collected is lost,
 *  and the countdown to the next boss begins. Lost (every creature sent has fallen): the boss leaves, there is no
 *  loot, and the event is ready again with the same boss, whole again: the countdown runs again only when a boss has
 *  been beaten. */
static void wb_end(TbBool won)
{
    world_boss_roles_watch_log(-1, wb_watching()); /* (the roles' totals, with the test switch or the watch) */
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
    {
        if (game.world_boss_joined[p] != 1)
            continue;
        struct Thing *heart = find_players_dungeon_heart(p);
        const int home = wb_send_home(p);
        if (won && thing_exists(heart) && (wb_got_books[p] + wb_got_box[p] > 0))
        {
            const MapSubtlCoord bx = heart->mappos.x.stl.num - 3, by = heart->mappos.y.stl.num;
            const ThingModel book = world_progress_book_model();
            if (wb_got_books[p] > 0)
                world_progress_drop_books(bx, by, game.world_boss_kind+1, -1, wb_got_books[p]);
            int stored = 0;
            const struct StructureList *olist = get_list_for_thing_class(TCls_Object);
            long guard = 0;
            for (ThingIndex i = olist->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
            {
                struct Thing *obj = thing_get(i);
                if (thing_is_invalid(obj))
                    break;
                i = obj->next_of_class;
                if ((obj->model == book) && (obj->creation_turn == game.play_gameturn) &&
                    (abs((int)obj->mappos.x.stl.num - (int)bx) <= 6) && (abs((int)obj->mappos.y.stl.num - (int)by) <= 6) &&
                    world_storage_add_loot(obj, p))
                    stored++;
            }
            const long box_model = get_id(object_desc, "SPECBOX_INCLEV");
            for (int k = 0; (k < wb_got_box[p]) && (box_model > 0); k++)
            {
                struct Coord3d bpos = heart->mappos;
                bpos.y.val += 3 * COORD_PER_STL;
                bpos.z.val = 0;
                struct Thing *box = create_object(&bpos, (ThingModel)box_model, game.neutral_player_num, -1);
                if (thing_exists(box) && world_storage_add_loot(box, p))
                    stored++;
            }
            SYNCLOG("World boss: player %d collected %d books and %d boxes (%d in its storage); %d creatures come home",
                (int)p, (int)wb_got_books[p], (int)wb_got_box[p], stored, home);
        } else
            SYNCLOG("World boss: %d of player %d's creatures come home%s", home, (int)p, won ? " (no loot collected)" : "");
        if (won)
            world_pentagram_boss_won(p, game.world_boss_kind+1); /* XP; the Pentagram's Boss Slayer */
        /* Send unclaimed objects themselves home, preserving book rolls. */
        for (int k = 0; k < WB_LOOT_N; k++)
        {
            struct Thing *obj = thing_get(game.world_boss_loot[p][k]);
            if ((game.world_boss_loot[p][k] != 0) && thing_exists(obj) && (obj->class_id == TCls_Object) &&
                !thing_is_picked_up(obj))
            {
                if (won && thing_exists(heart) && world_apart_thing(obj))
                {
                    struct Coord3d pos = heart->mappos;
                    pos.x.val += (k%3-1)*COORD_PER_STL;
                    pos.y.val += (2+k/3)*COORD_PER_STL;
                    pos.z.val = get_floor_height_at(&pos);
                    move_thing_in_map(obj,&pos);
                    reset_interpolation_of_thing(obj);
                }
                else if (world_apart_thing(obj))
                    delete_thing_structure(obj,0);
            }
            game.world_boss_loot[p][k] = 0;
        }
        for (int k = 0; k < WB_GEMS; k++)
        {
            struct WbGem *g = &wb.gems[p][k];
            struct Thing *gem = thing_get(g->index);
            if (g->index && thing_exists(gem) && gem->creation_turn == g->born && world_keepsake_gem_grade(gem) &&
                thing_exists(heart))
            {
                struct Coord3d pos = heart->mappos;
                pos.x.val += (k-2)*COORD_PER_STL;
                pos.y.val -= 2*COORD_PER_STL;
                pos.z.val = get_floor_height_at(&pos);
                gem->owner = game.neutral_player_num;
                move_thing_in_map(gem,&pos);
                reset_interpolation_of_thing(gem);
            }
            g->index = 0;
        }
    }
    wb_portal_heroes(true);
    if (WB_BLACKGLASS)
        wb_keep_clear();
    struct Thing *boss = thing_get(wb_boss_idx);
    if ((wb_boss_idx > 0) && thing_exists(boss) && (boss->class_id == TCls_Creature) && !creature_is_dying(boss))
        world_remove_thing_quietly(boss);
    wb_boss_idx = 0;
    wb_travel = 0;
    game.world_boss_thing = 0;
    game.world_boss_hp = 0;
    game.world_boss_hp_max = 0;
    memset(wb_picks, 0, sizeof(wb_picks));
    memset(wb_pick_n, 0, sizeof(wb_pick_n));
    memset(wb_pend_n, 0, sizeof(wb_pend_n));
    memset(wb_pick_turn, 0, sizeof(wb_pick_turn));
    memset(wb_top, 0, sizeof(wb_top));
    memset(game.world_boss_joined, 0, sizeof(game.world_boss_joined));
    memset(game.world_boss_lobby, 0, sizeof(game.world_boss_lobby));
    memset(game.world_boss_lobby_roles, 0, sizeof(game.world_boss_lobby_roles));
    memset(game.world_boss_defeated, 0, sizeof(game.world_boss_defeated));
    game.world_boss_go = 0;
    wb_report_wait = false;
    if (won)
    {
        game.world_boss_number++;
        game.world_boss_phase = WBP_Waiting;
        const int k=game.world_boss_kind;
        game.world_boss_cooldown[k]=wb_every_turns();
        wb_due_utc[k]=(replay.load_enable ? 0 : (int64_t)time(NULL))+max(1L,wb_every_turns()/20);
        wb_due_turn[k]=0;
        game.world_boss_until=game.play_gameturn+game.world_boss_cooldown[k];
        SYNCLOG("World boss: %s cooldown begins: %ld turns",wb_boss_names[k],wb_every_turns());
    } else
    {
        game.world_boss_phase = WBP_Open;
        game.world_boss_until = game.play_gameturn;
    }
}

/** Test switch KFX_WORLD_BOSSKNOCK=T: at T player 0's highest-level creature (not an imp) is knocked out, so a join
 *  just after shows that a knocked-out (or captive) creature is not sent. */
static void wb_knock_test(void)
{
    static long at = -1;
    if (at < 0)
    {
        const char *v = getenv("KFX_WORLD_BOSSKNOCK");
        at = (v != NULL) ? atol(v) : 0;
    }
    if ((at <= 0) || ((long)game.play_gameturn != at))
        return;
    struct Dungeon *dungeon = get_players_num_dungeon(PLAYER0);
    if (dungeon_invalid(dungeon))
        return;
    struct Thing *best = INVALID_THING;
    int best_lv = -1;
    long guard = 0;
    for (long i = dungeon->creatr_list_start; (i > 0) && (guard++ < CREATURES_COUNT);)
    {
        struct Thing *t = thing_get(i);
        struct CreatureControl *c = creature_control_get_from_thing(t);
        if (!thing_exists(t) || creature_control_invalid(c))
            break;
        i = c->players_next_creature_idx;
        if (!thing_is_creature_digger(t) && (c->exp_level > best_lv))
        {
            best = t;
            best_lv = c->exp_level;
        }
    }
    if (thing_exists(best))
        make_creature_unconscious(best);
    SYNCLOG("World boss test: player 0's %s (index %d) knocked out before the join", thing_exists(best) ?
        thing_model_name(best) : "nothing", thing_exists(best) ? (int)best->index : 0);
}

/** With the watch switch on (KFX_WORLD_BOSSWATCH): every use of an ability by the boss, by whoever started it (the
 *  game's own fighting or the spell timer), with the turns since it last used that one. */
static void wb_watch_uses(const struct Thing *boss)
{
    static int on = -1;
    static GameTurn last[INSTANCE_TYPES_MAX];
    static ThingIndex of_boss;
    if (on < 0)
        on = (getenv("KFX_WORLD_BOSSWATCH") != NULL) ? 1 : 0;
    if (!on)
        return;
    const struct CreatureControl *bctrl = creature_control_get_from_thing(boss);
    if (of_boss != boss->index)
    {
        /* another boss: its abilities' turns as they stand are where the count starts */
        of_boss = boss->index;
        memcpy(last, bctrl->instance_use_turn, sizeof(last));
        return;
    }
    for (int32_t i = 1; (i < game.conf.crtr_conf.instances_count) && (i < INSTANCE_TYPES_MAX); i++)
    {
        if (bctrl->instance_use_turn[i] == last[i])
            continue;
        const struct InstanceInfo *inst_inf = creature_instance_info_get(i);
        if (inst_inf->reset_time >= 40) /* (not the hand weapon or Drain: they would fill the log) */
            SYNCLOG("World boss watch: the boss uses %s, %ld turns after the last time", creature_instance_code_name(i),
                (last[i] == 0) ? -1L : (long)(GameTurnDelta)(bctrl->instance_use_turn[i] - last[i]));
        last[i] = bctrl->instance_use_turn[i];
    }
}

/** Test switch KFX_WORLD_BOSSWATCH=n: every n turns of a fight, what the boss and each creature sent are doing. */
static void wb_watch_test(const struct Thing *boss)
{
    static long every = -2;
    if (every == -2)
    {
        const char *v = getenv("KFX_WORLD_BOSSWATCH");
        every = (v != NULL) ? atol(v) : -1;
    }
    if ((every <= 0) || ((game.play_gameturn % every) != 0))
        return;
    const struct CreatureControl *bctrl = creature_control_get_from_thing(boss);
    SYNCLOG("World boss watch: the boss: %s then %s, combat flags %02x, instance %d, health %ld of %ld, at (%d,%d), opponents %d melee %d ranged",
        creature_state_code_name(boss->active_state), creature_state_code_name(boss->continue_state), (unsigned)bctrl->combat_flags,
        (int)bctrl->instance_id, (long)boss->health, (long)bctrl->max_health, (int)boss->mappos.x.stl.num, (int)boss->mappos.y.stl.num,
        (int)bctrl->opponents_melee_count, (int)bctrl->opponents_ranged_count);
    int alive = 0, fighting = 0, waiting = 0, walking = 0, fleeing = 0;
    long nearest = -1, farthest = 0;
    long wait_near = -1, wait_far = 0; /* the waiting ones' combat distance (subtiles from the boss's edge) */
    int airborne = 0;                  /* (in the air, not a flier: a hop or a throw) */
    char air_what[160] = "";
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
    {
        if (game.world_boss_joined[p] != 1)
            continue;
        for (int k = 0; k < (int)wb_pick_n[p]; k++)
        {
            struct Thing *thing;
            if (!wb_pick_alive(p, k, &thing))
                continue;
            const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
            const long dist = (long)(get_chessboard_distance(&thing->mappos, &boss->mappos) / COORD_PER_STL);
            alive++;
            if (((cctrl->combat_flags & CmbtF_Waiting) != 0) || ((cctrl->combat_flags != 0) && (cctrl->combat.state_id == CmbtSt_Waiting)))
            {
                waiting++;
                const long wd = get_combat_distance(thing, boss) / COORD_PER_STL;
                wait_near = (wait_near < 0) ? wd : min(wait_near, wd);
                wait_far = max(wait_far, wd);
            }
            else if (cctrl->combat_flags != 0)
                fighting++;
            else if (creature_is_fleeing_combat(thing))
                fleeing++;
            else if (thing->active_state == CrSt_MoveToPosition)
                walking++;
            nearest = (nearest < 0) ? dist : min(nearest, dist);
            farthest = max(farthest, dist);
            if (!thing_touching_floor(thing) && ((thing->movement_flags & TMvF_Flying) == 0))
            {
                airborne++;
                const size_t used = strlen(air_what);
                if (used + 40 < sizeof(air_what))
                    snprintf(air_what + used, sizeof(air_what) - used, " %s/%s/%02x", thing_model_name(thing),
                        creature_state_code_name(thing->active_state), (unsigned)cctrl->combat_flags);
            }
            if ((alive <= 12) || ((thing->alloc_flags & TAlF_IsControlled) != 0))
                SYNCLOG("World boss watch: player %d's %s%s (level %d): %s then %s, combat flags %02x, instance %d, health %ld of %ld, "
                    "%ld subtiles from the boss", (int)p, ((thing->alloc_flags & TAlF_IsControlled) != 0) ? "taken-over " : "",
                    thing_model_name(thing), (int)cctrl->exp_level + 1,
                    creature_state_code_name(thing->active_state), creature_state_code_name(thing->continue_state),
                    (unsigned)cctrl->combat_flags, (int)cctrl->instance_id, (long)thing->health, (long)cctrl->max_health, dist);
        }
    }
    SYNCLOG("World boss watch: %d creatures alive: %d fighting, %d waiting for a place, %d walking, %d fleeing, %d other; "
        "%ld to %ld subtiles from the boss", alive, fighting, waiting, walking, fleeing, alive - fighting - waiting - walking -
        fleeing, max(nearest, 0L), farthest);
    if (airborne > 0)
        SYNCLOG("World boss watch: %d in the air:%s", airborne, air_what);
    if (waiting > 0)
        SYNCLOG("World boss watch: the %d waiting for a place are %ld to %ld subtiles from the boss's edge", waiting,
            wait_near, wait_far);
    {
        /* whom the boss is on, and how far that one and the nearest creature are */
        const struct Thing *enemy = (bctrl->combat_flags != 0) ? thing_get(bctrl->combat.battle_enemy_idx) : INVALID_THING;
        if (thing_exists(enemy))
            SYNCLOG("World boss watch: the boss fights player %d's %s, %ld subtiles away; the nearest creature is %ld subtiles away",
                (int)enemy->owner, thing_model_name(enemy), (long)(get_chessboard_distance(&boss->mappos, &enemy->mappos) /
                COORD_PER_STL), max(nearest, 0L));
        else
            SYNCLOG("World boss watch: the boss fights nobody (%s); the nearest creature is %ld subtiles away, its walk ends "
                "%ld subtiles from where it stands", creature_state_code_name(boss->active_state), max(nearest, 0L),
                (long)(get_chessboard_distance(&boss->mappos, &bctrl->moveto_pos) / COORD_PER_STL));
    }
    /* which abilities the boss has used since the last line */
    {
        static GameTurn last_seen[INSTANCE_TYPES_MAX];
        char used[200] = "";
        for (int32_t i = 1; (i < game.conf.crtr_conf.instances_count) && (i < INSTANCE_TYPES_MAX); i++)
        {
            if ((bctrl->instance_use_turn[i] == 0) || (bctrl->instance_use_turn[i] == last_seen[i]))
                continue;
            last_seen[i] = bctrl->instance_use_turn[i];
            const size_t len = strlen(used);
            snprintf(used + len, sizeof(used) - len, " %s", creature_instance_code_name(i));
        }
        if (used[0] != 0)
            SYNCLOG("World boss watch: the boss used:%s", used);
    }
}

/** Every keeper who is playing has joined: nobody is left to wait for, and the round starts. (A keeper who is away, or
 *  whose co-op seat is empty, is not waited for.) */
/** Test switch KFX_WORLD_BOSSWAIT=1: the event counts on one keeper more, who is never ready, so that a round waits
 *  for its clock (KFX_WORLD_BOSSOPEN) even in a single-player game: the window can be seen with this keeper ready
 *  and the others not. */
static TbBool wb_wait_test(void)
{
    static int on = -1;
    if (on < 0)
        on = (getenv("KFX_WORLD_BOSSWAIT") != NULL) ? 1 : 0;
    return (on != 0);
}

/** The start waits (2026-12-12: the Players list's Ready decides it): the test switch KFX_WORLD_BOSSWAIT holds it, and
 *  with the test switch for computer keepers (KFX_WORLD_BOSSKEEPERS) the ones that will come are waited for. */
static TbBool wb_start_held(void)
{
    if (wb_wait_test())
        return true;
    const int mode = wb_keepers_play();
    if ((mode == 0) || (wb_lobby_count(PLAYER_NONE) >= WB_PLAYERS_LIMIT))
        return false;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
        if (!game.world_boss_joined[p] && (game.world_boss_lobby[p] == 0) && wb_keeper_will_come(p, mode))
            return true;
    return false;
}

/** How many keepers the event counts on: those who are ready and those who could still be (the keepers a round is
 *  waited for, as the start was before the Players list (2026-12-12); with the test switch for computer keepers, those that will come), never more
 *  than an event holds. Every machine's window shows it ("Players ready: 2 of 4"). */
static int wb_count_wanted(void)
{
    const int mode = wb_keepers_play();
    int n = 0;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
    {
        if (game.world_boss_joined[p])
            n++;
        else if (world_player_is_human(p) && thing_exists(get_player_soul_container(p)) && !world_caretaker_active(p) &&
            !world_coop_seat_away(p))
            n++;
        else if (wb_keeper_will_come(p, mode))
            n++;
    }
    return min(n + (wb_wait_test() ? 1 : 0), WB_PLAYERS_LIMIT);
}

/** Test switch KFX_WORLD_BOSSTEAM="n,from,to[,turn]": at that turn (60 when not given) every keeper a player plays
 *  (in a single player game: the local keeper) gets n creatures beside its Heart, of ten kinds in turn, their levels
 *  spread evenly from `from` to `to` ("10,1,10": one of each level from 1 to 10), so that the picker and a fight can be
 *  tried in a new world, on a server too. With KFX_WORLD_BOSSKEEPERS=2 every computer keeper that takes part gets the
 *  same team at its Heart, once, when it has woken (a keeper's base is loaded after that turn). */
static void wb_team_test(void)
{
    static int count = -1, from = 1, to = 10, at = 60;
    if (count < 0)
    {
        const char *v = getenv("KFX_WORLD_BOSSTEAM");
        count = 0;
        if (v != NULL)
            sscanf(v, "%d,%d,%d,%d", &count, &from, &to, &at);
        count = max(0, min(count, 60));
        from = max(1, min(from, 100));
        to = max(from, min(to, 100));
    }
    if (count == 0)
        return;
    static const char *kinds[10] = {"FLY", "BUG", "SPIDER", "DEMONSPAWN", "TROLL", "SORCEROR", "ORC", "HELL_HOUND",
        "DARK_MISTRESS", "BILE_DEMON"};
    static int nkinds = -1;
    if (nkinds < 0)
    {
        /* test switch KFX_WORLD_BOSSTEAMKINDS="SORCEROR,DARK_MISTRESS": the team's kinds in turn instead (2026-11-30: a
           team of casters, for the combat roles) */
        nkinds = 10;
        static char buf[200];
        const char *v = getenv("KFX_WORLD_BOSSTEAMKINDS");
        if (v != NULL)
        {
            snprintf(buf, sizeof(buf), "%s", v);
            nkinds = 0;
            for (char *tok = strtok(buf, ","); (tok != NULL) && (nkinds < 10); tok = strtok(NULL, ","))
                kinds[nkinds++] = tok;
            if (nkinds == 0)
                nkinds = 10;
        }
    }
    const TbBool now = ((long)game.play_gameturn == (long)at);
    const TbBool keepers = (wb_keepers_play() == 2) && ((long)game.play_gameturn > (long)at) &&
        ((game.play_gameturn % 20) == 0);
    if (now)
        memset(wb_team_turn, 0, sizeof(wb_team_turn));
    if (!now && !keepers)
        return;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
    {
        const TbBool human = world_player_is_human(p);
        if (human ? !now : (!keepers || (wb_team_turn[p] != 0) || !wb_computer_keeper(p)))
            continue;
        const struct Thing *heart = human ? get_player_soul_container(p) : find_players_dungeon_heart(p);
        if (!thing_exists(heart))
            continue;
        if (!human)
            wb_team_turn[p] = game.play_gameturn;
        int made = 0;
        for (int i = 0; i < count; i++)
        {
            const long model = get_id(creature_desc, kinds[i % nkinds]);
            if (model <= 0)
                continue;
            struct Coord3d pos = heart->mappos;
            if (human)
            {
                pos.x.val += (2 + (i % 5)) * COORD_PER_STL;
                pos.y.val += (5 + (i / 5) % 4) * COORD_PER_STL;
            } else
            {
                /* (a computer keeper's base is not cleared in a ring: on the Heart's own room, south of the Heart) */
                pos.x.val += ((i % 5) - 2) * COORD_PER_STL;
                pos.y.val += (3 + (i / 5) % 2) * COORD_PER_STL;
            }
            struct Thing *thing = create_creature(&pos, (ThingModel)model, p);
            if (thing_is_invalid(thing))
                continue;
            const int level = (count > 1) ? from + (to - from) * i / (count - 1) : to;
            set_creature_level(thing, (CrtrExpLevel)(level - 1));
            made++;
            SYNCLOG("World boss test: a %s of level %d for player %d", thing_model_name(thing), level, (int)p);
        }
        SYNCLOG("World boss test: %d creatures of levels %d to %d for player %d", made, from, to, (int)p);
    }
}

/** A creature at the fight goes for the boss the way creatures go for an enemy's Dungeon Heart: it knows no fear
 *  there (world_boss_no_fear), and while it isn't fighting it walks up to the boss; the game's own combat begins when
 *  it senses the boss.
 *  (The first version ordered a fight to the death once a second from wherever the creature stood. From across the
 *  arena the order was dropped at once, so the creatures flashed red for a moment and wandered off again; and the
 *  boss, with enemies it could not sense, ran away.) A creature that left the arena (Teleport, a spell that calls
 *  creatures home) is put back: none escapes. */
static void wb_drive(struct Thing *thing, struct Thing *boss, int k, MapSlabCoord x1, MapSlabCoord y1, MapSlabCoord x2,
    MapSlabCoord y2)
{
    struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    if (creature_control_invalid(cctrl) || thing_is_picked_up(thing))
        return;
    const MapSlabCoord sx = subtile_slab(thing->mappos.x.stl.num), sy = subtile_slab(thing->mappos.y.stl.num);
    if ((sx < x1) || (sx > x2) || (sy < y1) || (sy > y2))
    {
        SYNCLOG("World boss: player %d's %s left the arena: it is put back", (int)thing->owner, thing_model_name(thing));
        cleanup_current_thing_state(thing);
        (void)k;
        wb_move_to_south(thing, k%4, k/4, x1, x2, y2);
        set_start_state(thing);
        return;
    }
    if ((thing->alloc_flags & TAlF_IsControlled) != 0)
        return; /* the player has taken it over: it goes where the player steers it (it was marched to the boss
                   under the player's hands; the user, 2026-11-14) */
    if (((game.play_gameturn + (GameTurn)k) % 10) != 0)
        return; /* twice a second each */
    if (creature_is_being_unconscious(thing) || creature_under_spell_effect(thing, CSAfF_Chicken) ||
        creature_under_spell_effect(thing, CSAfF_Freeze))
        return;
    if (wb_lord_waiting() && cctrl->combat_flags)
    {
        struct Thing *enemy=thing_get(cctrl->combat.battle_enemy_idx);
        if (enemy==boss || (thing_exists(enemy) && (undead_sealed(enemy) ||
            (undead_eye(enemy) && (!enemy->health || undead_heart_guarded(enemy))))))
        {
            cleanup_current_thing_state(thing);
            set_start_state(thing);
        }
    }
    if ((cctrl->combat_flags != 0) || (cctrl->instance_id != CrInst_NULL))
        return; /* fighting, or in the middle of a blow or a spell */
    if (wb_lord_waiting())
    {
        wb_keep_drive(thing,k);
        return;
    }
    if (get_chessboard_distance(&thing->mappos, &boss->mappos) < 3 * COORD_PER_STL)
        return; /* at the boss */
    if (world_boss_role_stands_off(thing, boss))
        return; /* a ranged fighter (its combat role) within its reach: it isn't marched in closer (2026-11-30) */
    if ((thing->active_state == CrSt_MoveToPosition) &&
        (get_chessboard_distance(&cctrl->moveto_pos, &boss->mappos) < 4 * COORD_PER_STL))
        return; /* on its way to it */
    cleanup_current_thing_state(thing);
    if (setup_person_move_to_coord(thing, &boss->mappos, NavRtF_Default))
        thing->continue_state = CrSt_CreatureDoingNothing;
    else
        set_start_state(thing);
}

/** The boss turns on this creature: it fights it if it senses it and can get at it, else it walks up to it. In a
 *  fight already, it changes its enemy and stays in the fight (ending the fight would let go of every creature that
 *  is fighting the boss, and they would all have to find it again). */
static void wb_boss_goes_for(struct Thing *boss, struct Thing *target)
{
    const struct CreatureControl *bctrl = creature_control_get_from_thing(boss);
    const CrAttackType how = creature_can_have_combat_with_creature(boss, target, get_combat_distance(boss, target), 1, 0);
    if (how > AttckT_Unset)
    {
        if (bctrl->combat_flags != 0)
        {
            if (change_current_combat(boss, target, how))
                return;
        } else if (set_creature_in_combat_to_the_death(boss, target, how))
            return;
    }
    if (bctrl->combat_flags != 0)
        set_start_state(boss); /* (it leaves the fight it was in) */
    if (setup_person_move_to_coord(boss, &target->mappos, NavRtF_Default))
        boss->continue_state = CrSt_GoodDoingNothing;
}

/* Ordinary hunting keeps a target several slabs away, even behind
 * a crowd. After two seconds outside melee reach, look for a blow the
 * boss can land now. The distance is between collision boxes, as in
 * melee_combat_move. A ready spell or a swing always finishes first. */
static TbBool wb_blocked_target(struct Thing *boss,struct Thing *nearest)
{
    const struct CreatureControl *ctrl=creature_control_get_from_thing(boss);
    struct Thing *target=ctrl->combat_flags ? thing_get(ctrl->combat.battle_enemy_idx) : nearest;
    if (!thing_exists(target) || !thing_is_creature(target) || target->health<=0 ||
        (get_combat_distance(boss,target)<=284 &&
         creature_can_see_combat_path(boss,target,get_combat_distance(boss,target))))
    {
        wb.pursuit.index=0;
        return false;
    }
    if (wb.pursuit.index!=target->index || wb.pursuit.born!=target->creation_turn)
    {
        wb.pursuit=(struct WbMark){target->creation_turn,target->index};
        wb.blocked_since=game.play_gameturn;
        return false;
    }
    if (game.play_gameturn-wb.blocked_since<40 || ctrl->instance_id!=CrInst_NULL)
        return false;
    struct Thing *best=INVALID_THING;
    long reach=285;
    for (PlayerNumber p=0;p<PLAYERS_MAX;++p)
    {
        if (game.world_boss_joined[p]!=1)
            continue;
        for (int k=0;k<wb_pick_n[p];++k)
        {
            struct Thing *t;
            if (!wb_pick_alive(p,k,&t) || t==target || thing_is_picked_up(t) || creature_is_being_unconscious(t))
                continue;
            const long gap=get_combat_distance(boss,t);
            if (gap<reach && creature_can_see_combat_path(boss,t,gap) &&
                creature_can_have_combat_with_creature(boss,t,gap,1,0)==AttckT_Melee)
            {
                best=t;
                reach=gap;
            }
        }
    }
    if (!thing_exists(best))
        return false;
    wb_boss_goes_for(boss,best);
    if (ctrl->combat.battle_enemy_idx!=best->index)
        return false;
    if (wb_watching())
        SYNCLOG("World boss: switched after %lu turns out of reach, %d to %d, gap %ld",
            (unsigned long)(game.play_gameturn-wb.blocked_since),target->index,best->index,reach);
    wb.pursuit.index=0;
    return true;
}

/** The creatures at the fight draw the boss as a magnet draws iron (the user, 2026-11-14: "He should walk to creatures
 *  and attack. If creatures flee a few tiles away, he targets another creature that is closer."). With nobody to
 *  fight it goes for the creature nearest to it (a hero left to itself stands about, or walks off looking for a
 *  dungeon). It keeps the creature it fights while that one stays near; once that one is more than WB_LOSE_SLABS
 *  tiles away and another creature is at least a tile closer, it turns on the closer one. Looked at four times a
 *  second, and never in the middle of a blow or a spell. */
static void wb_boss_hunt(struct Thing *boss, struct Thing *nearest, MapCoordDelta nearest_dist)
{
    struct CreatureControl *bctrl = creature_control_get_from_thing(boss);
    if (creature_control_invalid(bctrl) || creature_is_being_unconscious(boss) || thing_is_picked_up(boss) || creature_under_spell_effect(boss, CSAfF_Freeze) ||
        creature_under_spell_effect(boss, CSAfF_Chicken))
        return;
    if (wb_blocked_target(boss,nearest) || game.play_gameturn%5 || bctrl->instance_id!=CrInst_NULL)
        return;
    {
        /* a Tank's Intimidation (world_intimidate.c, 2026-12-11): the boss goes for the one that roared, before the
           nearest (the Tank role's plan in world_boss_roles.c) */
        struct Thing *held_by = world_intimidate_taunter(boss);
        if (held_by != NULL)
        {
            if ((bctrl->combat_flags != 0) && (bctrl->combat.battle_enemy_idx == held_by->index))
                return;
            if ((bctrl->combat_flags != 0) || (boss->active_state != CrSt_MoveToPosition) ||
                (get_chessboard_distance(&bctrl->moveto_pos, &held_by->mappos) >= 3 * COORD_PER_STL))
                wb_boss_goes_for(boss, held_by);
            return;
        }
    }
    const MapCoordDelta tile = STL_PER_SLB * COORD_PER_STL;
    if (bctrl->combat_flags != 0)
    {
        const struct Thing *now = thing_get(bctrl->combat.battle_enemy_idx);
        if (thing_exists(now) && (now->index == nearest->index))
            return; /* it is on the nearest one */
        const MapCoordDelta now_dist = thing_exists(now) ? get_chessboard_distance(&boss->mappos, &now->mappos) : INT32_MAX;
        if ((now_dist <= WB_LOSE_SLABS * tile) || (nearest_dist + tile > now_dist))
            return; /* the one it fights is still near, or nobody is clearly closer */
        wb_boss_goes_for(boss, nearest);
        return;
    }
    if ((boss->active_state == CrSt_MoveToPosition) &&
        (get_chessboard_distance(&bctrl->moveto_pos, &nearest->mappos) < 3 * COORD_PER_STL))
        return; /* on its way to it */
    wb_boss_goes_for(boss, nearest);
}

/** A World Boss has every ability of its kind, whatever its level. In an endless world a creature learns its third
 *  ability at level 10, its fourth at 20 and so on (world_spread_abilities), so the Avatar a team with a level 10
 *  creature meets, at level 13, had its sword, Armour and Heal and none of its spells (the user, 2026-11-14: "Allow
 *  the Avatar to use its Spells"). Not Invisibility: the creatures could not find a boss they cannot see, and the
 *  fight would stand still. Given again every few turns: a level gained in the fight would take them away. */
static void wb_give_abilities(struct Thing *boss)
{
    const struct CreatureModelConfig *crconf = creature_stats_get_from_thing(boss);
    struct CreatureControl *bctrl = creature_control_get_from_thing(boss);
    if ((crconf == NULL) || creature_control_invalid(bctrl))
        return;
    if (WB_BLACKGLASS)
    {
        memset(bctrl->instance_available,0,sizeof(bctrl->instance_available));
        if (wb_wolf())
        {
            const long wolf = get_id(creature_desc,"ABYSS_WOLF");
            if (wolf > 0)
                crconf = creature_stats_get(wolf);
            else
            {
                const char *const preview[] = {"SWING_WEAPON_FIST","SPEED"};
                for (int i = 0; i < 2; ++i)
                {
                    const long id = get_id(instance_desc,preview[i]);
                    if (id > 0 && id < INSTANCE_TYPES_MAX)
                        bctrl->instance_available[id] = true;
                }
                return;
            }
        }
    }
    /* (the Avatar has no Heal as a boss: the user, 2026-11-29, "Remove the Heal spell from the Avatar"; it healed
       faster than a small team could hurt it) */
    const char *kind = creature_code_name(boss->model);
    const TbBool avatar = (kind != NULL) && (strcmp(kind, "AVATAR") == 0);
    for (int i = 0; i < LEARNED_INSTANCES_COUNT; i++)
    {
        const int k = crconf->learned_instance_id[i];
        if ((k <= 0) || (k >= INSTANCE_TYPES_MAX))
            continue;
        const char *name = creature_instance_code_name(k);
        bctrl->instance_available[k] = (name == NULL) || ((strcmp(name, "INVISIBILITY") != 0) &&
            !(avatar && (strcmp(name, "HEAL") == 0)));
    }
}

static GameTurn wb_next_spell; /* the turn from which the boss may cast its next spell (not saved: a load casts at once) */

/** The boss uses its spells (the user, 2026-11-14: "Allow the Avatar to use its Spells"). Left to the game, a creature
 *  that fights hand to hand takes the first of its abilities that is ready and reaches its enemy, and that is always
 *  its hand weapon: the Avatar never cast Freeze, Drain, its missile or Word of Power. Every WB_SPELL_TURNS the boss
 *  takes one of its other attacking abilities that is ready (the rarest first) and uses it, once the blow it is in
 *  the middle of has ended, on the nearest creature at the fight that the ability reaches and that it can see. (Abilities a creature
 *  uses on itself, Armour or Heal, are the game's own doing as before.) */
static void wb_boss_casts(struct Thing *boss)
{
    struct CreatureControl *bctrl = creature_control_get_from_thing(boss);
    if (((GameTurnDelta)(game.play_gameturn - wb_next_spell) < 0) || creature_control_invalid(bctrl) ||
        creature_is_being_unconscious(boss) || thing_is_picked_up(boss) ||
        creature_under_spell_effect(boss, CSAfF_Freeze) || creature_under_spell_effect(boss, CSAfF_Chicken))
        return;
    /* its hand weapon: the ability the game takes for a blow at arm's length */
    CrInstance weapon = get_best_melee_offensive_weapon(boss, 0);
    if (weapon < 0)
        weapon = -weapon; /* (not ready this turn) */
    CrInstance ready[24];
    int n = 0;
    for (int32_t i = 1; (i < game.conf.crtr_conf.instances_count) && (n < 24); i++)
    {
        const struct InstanceInfo *inst_inf = creature_instance_info_get(i);
        if ((inst_inf->range_min < 0) || (i == weapon) || ((inst_inf->instance_property_flags & (InstPF_RangedAttack |
            InstPF_RangedDebuff | InstPF_MeleeAttack)) == 0))
            continue; /* not an attack, or the hand weapon */
        if (creature_instance_is_available(boss, i) && creature_instance_has_reset(boss, i))
            ready[n++] = (CrInstance)i;
    }
    if (n == 0)
        return;
    /* the rarest first: the ability that takes longest to come back is the one used when it is ready (Freeze, then
       Word of Power, then the missile; Drain, back almost at once, fills the gaps) */
    for (int a = 1; a < n; a++)
        for (int b = a; (b > 0) && (world_boss_reset_turns(boss, ready[b - 1], creature_instance_info_get(ready[b - 1])->reset_time) <
            world_boss_reset_turns(boss, ready[b], creature_instance_info_get(ready[b])->reset_time)); b--)
        {
            const CrInstance t = ready[b - 1];
            ready[b - 1] = ready[b];
            ready[b] = t;
        }
    for (int j = 0; j < n; j++)
    {
        const CrInstance inst = ready[j];
        const struct InstanceInfo *inst_inf = creature_instance_info_get(inst);
        struct Thing *target = INVALID_THING;
        MapCoordDelta target_dist = 0;
        for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
        {
            if (game.world_boss_joined[p] != 1)
                continue;
            for (int k = 0; k < (int)wb_pick_n[p]; k++)
            {
                struct Thing *thing;
                if (!wb_pick_alive(p, k, &thing) || creature_is_being_unconscious(thing) || thing_is_picked_up(thing))
                    continue;
                const MapCoordDelta dist = get_combat_distance(boss, thing);
                if ((dist < inst_inf->range_min) || (dist > inst_inf->range_max))
                    continue;
                if (thing_is_invalid(target) || (dist < target_dist))
                {
                    target = thing;
                    target_dist = dist;
                }
            }
        }
        if (thing_is_invalid(target) || !creature_can_see_combat_path(boss, target, target_dist))
            continue;
        if (bctrl->instance_id != CrInst_NULL)
        {
            /* In the middle of a blow: a spell waits for the blow to end, and the hand weapon is held back so that
               this blow is the last before it. (A boss in a crowd swings without a pause: left to that it found a
               free moment for a spell about once in six seconds, and for Word of Power once in a fight.) */
            if ((weapon > 0) && (weapon < INSTANCE_TYPES_MAX))
                bctrl->instance_use_turn[weapon] = game.play_gameturn;
            return;
        }
        creature_turn_to_face(boss, &target->mappos);
        set_creature_instance(boss, inst, target->index, 0);
        wb_next_spell = game.play_gameturn + WB_SPELL_TURNS;
        if (getenv("KFX_WORLD_BOSSWATCH") != NULL) /* (the watch: each spell as it is cast) */
            SYNCLOG("World boss watch: the boss casts %s at player %d's %s, %ld subtiles away", creature_instance_code_name(inst),
                (int)target->owner, thing_model_name(target), (long)(target_dist / COORD_PER_STL));
        return;
    }
}

/** The cameras of the keepers at the fight stay inside the arena (the game state's; each machine bounds its own view
 *  as well, local_camera.c). */
static void wb_bound_cameras(void)
{
    MapCoord bx1, by1, bx2, by2;
    if (!wb_view_box(&bx1, &by1, &bx2, &by2))
        return;
    for (NetUserId u = 0; u < MAX_NET_USERS; u++)
    {
        const PlayerNumber p = get_net_user_player_number(u);
        if ((p < 0) || (p >= PLAYERS_MAX) || (game.world_boss_joined[p] != 1))
            continue;
        struct UserState *ustate = get_user_state(u);
        if (user_state_invalid(ustate))
            continue;
        ustate->dungeon_camera.x = max(bx1, min(ustate->dungeon_camera.x, bx2));
        ustate->dungeon_camera.y = max(by1, min(ustate->dungeon_camera.y, by2));
    }
}

/** Nobody stays in the world apart when no fight is on. Every team is sent home when its fight ends; this finds a
 *  keeper's creature only when its keeper's Dungeon Heart was not on the map then (a party's dungeon freezes while
 *  its player is away). Such a creature waits where it is, and the arena's ground with it (that ground is not kept:
 *  what stands on it when it freezes is gone), until the Heart is on the map again; then it goes there. A hero or a
 *  neutral creature left there is removed. */
static void wb_sweep_apart(void)
{
    if ((game.play_gameturn % 16) != 5)
        return;
    MapSlabCoord ax, ay;
    if ((game.world_boss_phase >= WBP_Fight) || !world_engine_slab(WB_APART_X, WB_APART_Y, &ax, &ay))
    {
        wb_waiting_apart = false; /* a fight keeps the ground itself; ground that isn't loaded holds nobody */
        return;
    }
    int waiting = 0;
    const struct StructureList *clist = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex i = clist->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
    {
        struct Thing *thing = thing_get(i);
        if (thing_is_invalid(thing))
            break;
        i = thing->next_of_class;
        if (!world_apart_thing(thing) || thing_is_picked_up(thing) || creature_is_dying(thing))
            continue;
        if ((thing->owner == PLAYER_GOOD) || is_neutral_thing(thing))
        {
            SYNCLOG("World boss: a %s of player %d was left in the arena with no fight on: removed", thing_model_name(thing),
                (int)thing->owner);
            world_remove_thing_quietly(thing);
            continue;
        }
        struct Thing *heart = find_players_dungeon_heart(thing->owner);
        if (!thing_exists(heart))
        {
            waiting++; /* its keeper's Heart isn't on the map: it waits */
            continue;
        }
        SYNCLOG("World boss: a %s of player %d was left in the arena with no fight on: it goes to its Dungeon Heart",
            thing_model_name(thing), (int)thing->owner);
        cleanup_current_thing_state(thing);
        wb_move_to(thing, subtile_slab(heart->mappos.x.stl.num) + 2, subtile_slab(heart->mappos.y.stl.num), 0);
        set_start_state(thing);
    }
    if ((waiting > 0) && !wb_waiting_apart)
        SYNCLOG("World boss: %d creatures wait in the arena for their keeper's Dungeon Heart to be on the map again", waiting);
    wb_waiting_apart = (waiting > 0);
}

/** Test switch KFX_WORLD_BOSSPAYDAY=n: n turns into each fight the paydays of the keepers at it come due (they must
 *  wait for the homecoming); the log says when each player's payday came and whether the keeper was away. */
static void wb_payday_test(void)
{
    static int on = -1;
    static GameTurn fight_turn;
    static GameTurnDelta last[PLAYERS_MAX];
    if (on < 0)
    {
        const char *s = getenv("KFX_WORLD_BOSSPAYDAY");
        on = (s != NULL) ? atoi(s) : 0;
        if ((s != NULL) && (on <= 0))
            on = 1;
    }
    if (on == 0)
        return;
    if (game.world_boss_phase != WBP_Fight)
        fight_turn = 0;
    else if (fight_turn == 0)
        fight_turn = game.play_gameturn;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
    {
        const GameTurnDelta now = game.pay_day_progress[p];
        if ((now < last[p]) && world_player_is_human(p))
            SYNCLOG("World boss payday test: player %d's payday came at turn %lu (phase %d, away %d)", (int)p,
                (unsigned long)game.play_gameturn, (int)game.world_boss_phase, (int)world_boss_player_away(p));
        last[p] = now;
        if ((fight_turn != 0) && (game.play_gameturn == fight_turn + (GameTurn)on) && (game.world_boss_joined[p] == 1))
        {
            game.pay_day_progress[p] = game.conf.rules[p].gameplay.pay_day_gap;
            last[p] = game.pay_day_progress[p];
            SYNCLOG("World boss payday test: player %d's payday made due at turn %lu", (int)p, (unsigned long)game.play_gameturn);
        }
    }
}

#include "world_boss_battle.inc"
#include "world_boss_abyss.inc"

void world_boss_turn(void)
{
    if (!world_endless_active())
        return;
    if ((world_rules_boss_pct() <= 0) && (wb_every <= 0) && (getenv("KFX_WORLD_BOSSEVERY") == NULL) &&
        (game.world_boss_phase == WBP_Waiting))
    {
        /* the world's Game Rules: no World Boss (2026-12-10); no countdown, no strip under the dial */
        game.world_boss_until = 0;
        wb_reset_clocks();
        return;
    }
    wb_knock_test();
    wb_team_test();
    wb_payday_test();
    wb_sweep_apart();
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
    {
        /* the way home: the views stay at the Heart while the loading screen is up */
        if (wb_home_pin[p] == 0)
            continue;
        struct Thing *heart = find_players_dungeon_heart(p);
        if (((GameTurnDelta)(wb_home_pin[p] - game.play_gameturn) <= 0) || (game.world_boss_joined[p] == 1) || !thing_exists(heart))
        {
            wb_home_pin[p] = 0;
            continue;
        }
        wb_users_camera(p, heart->mappos.x.val, heart->mappos.y.val);
    }
    wb_real_time_countdown();
    const TbBool due = ((GameTurnDelta)(game.play_gameturn - game.world_boss_until) >= 0);
    switch (game.world_boss_phase)
    {
    case WBP_Waiting:
        if (due)
        {
            /* ready, and it stays ready until a fight is won: no clock runs until a keeper joins */
            game.world_boss_phase = WBP_Open;
            game.world_boss_until = game.play_gameturn;
            memset(game.world_boss_joined, 0, sizeof(game.world_boss_joined));
            memset(wb_pick_n, 0, sizeof(wb_pick_n));
            memset(wb_pend_n, 0, sizeof(wb_pend_n));
            memset(game.world_boss_lobby, 0, sizeof(game.world_boss_lobby));
            memset(game.world_boss_lobby_roles, 0, sizeof(game.world_boss_lobby_roles));
            memset(game.world_boss_rep_grade, 0, sizeof(game.world_boss_rep_grade));
            memset(game.world_boss_defeated, 0, sizeof(game.world_boss_defeated));
            game.world_boss_go = 0;
            SYNCLOG("World boss: fight %lu is ready: players may join", (unsigned long)game.world_boss_number + 1);
            server_admin_log("world", "A World Boss is ready to fight");
        }
        break;
    case WBP_Open:
    {
        /* the round starts WB_OPEN_TURNS after the first keeper joined (world_boss_until, set by that join), or at
           once when every keeper who is playing has joined */
        wb_keepers_join(); /* (test switch KFX_WORLD_BOSSKEEPERS) */
        if (((game.play_gameturn % 4) == 0) || (game.world_boss_wanted == 0))
            game.world_boss_wanted = (uint8_t)wb_count_wanted();
        int joined = 0;
        for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
            joined += game.world_boss_joined[p] ? 1 : 0;
        {
            /* (the log says it when it changes: what every window shows as "Players ready") */
            static int said_ready = -1, said_wanted = -1;
            static long said_event = -1;
            if ((said_ready != joined) || (said_wanted != (int)game.world_boss_wanted) ||
                (said_event != (long)game.world_boss_number))
            {
                if ((joined > 0) || (said_ready > 0))
                    SYNCLOG("World boss: %d of %d players are ready", joined, max((int)game.world_boss_wanted, joined));
                said_ready = joined;
                said_wanted = (int)game.world_boss_wanted;
                said_event = (long)game.world_boss_number;
            }
        }
        /* the Players list (2026-12-12): "The event can only start when all Player tap on 'Ready'... When all the
           Players have their checkbox checked, the event starts a 10 seconds countdown ... Clicking 'Unready' removes the
           checkmark and the countdown stops." A keeper who has left the world (or is away) leaves the list. */
        (void)due;
        int inlist = 0, nready = 0;
        for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
        {
            if ((game.world_boss_lobby[p] == 0) && (game.world_boss_joined[p] == 0))
                continue;
            if (world_player_is_human(p) && (!thing_exists(get_player_soul_container(p)) || world_caretaker_active(p) ||
                world_coop_seat_away(p)))
            {
                SYNCLOG("World boss: player %d has gone: it leaves the Players list", (int)p);
                game.world_boss_lobby[p] = 0;
                game.world_boss_joined[p] = 0;
                wb_pick_n[p] = 0;
                memset(game.world_boss_lobby_roles[p], 0, sizeof(game.world_boss_lobby_roles[p]));
                continue;
            }
            inlist++;
            nready += game.world_boss_joined[p] ? 1 : 0;
        }
        if ((inlist > 0) && (nready == inlist) && !wb_start_held())
        {
            if (game.world_boss_go == 0)
            {
                game.world_boss_go = game.play_gameturn + WB_GO_TURNS;
                if (game.world_boss_go == 0)
                    game.world_boss_go = 1;
                SYNCLOG("World boss: all %d players in the list are ready: the fight starts in %d seconds", inlist, WB_GO_TURNS / 20);
            } else if ((GameTurnDelta)(game.play_gameturn - game.world_boss_go) >= 0)
            {
                game.world_boss_go = 0;
                wb_start_fight();
            }
        } else if (game.world_boss_go != 0)
        {
            game.world_boss_go = 0;
            SYNCLOG("World boss: %d of %d players in the list are ready: the start is stopped", nready, inlist);
        }
        break;
    }
    case WBP_Fight:
    {
        for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
            if (wb_care[p] && (game.world_boss_joined[p] == 1) && !world_caretaker_active(p))
                world_caretaker_hold(p, true); /* (a load: the hold isn't in the caretaker's own state) */
        if (wb_travel != 0)
        {
            wb_journey_turn(); /* the loading screens are up: the teams, then the boss, arrive */
            break;
        }
        wb_bound_cameras();
        struct Thing *boss = thing_get(wb_boss_idx);
        if ((wb_boss_idx > 0) && thing_exists(boss) && (boss->class_id == TCls_Creature) && !creature_is_dying(boss) &&
            creature_is_being_unconscious(boss))
        {
            /* (2026-11-29, players: "Not receiving rewards after the Boss is defeated", "Not able to teleport back":
               a keeper with a Prison and Imprison on knocked the boss out instead of killing it; it lay there with 1
               health, still "alive", and the fight ran on until the ten quiet minutes gave it up as lost. A boss can't
               be knocked out now (creature_can_be_set_unconscious); one lying so in a saved game falls here.) */
            SYNCLOG("World boss: the boss lies knocked out: it falls");
            kill_creature(boss, INVALID_THING, -1, CrDed_NoUnconscious);
        }
        if (WB_BLACKGLASS && wb_boss_idx && thing_exists(boss) && wb.abyss.defeated)
        {
            wb_abyss_wave(boss,0);
            wb.fall = boss->mappos;
            /* Overflow attackers have no slot on the boss. Detach them
             * before the first book can reuse his thing index. */
            for (PlayerNumber p=0; p<PLAYERS_MAX; ++p)
                for (int k=0;k<wb_pick_n[p];++k)
                {
                    struct Thing *t;
                    if (wb_pick_alive(p,k,&t) && creature_control_get_from_thing(t)->combat.battle_enemy_idx==boss->index)
                    {
                        cleanup_current_thing_state(t);
                        set_start_state(t);
                    }
                }
            if (!creature_batform_boss_leave(boss))
                WARNLOG("Blackglass: bat swarm unavailable on departure");
            wb_boss_idx = 0;
            world_remove_thing_quietly(boss);
        }
        const TbBool boss_alive = (wb_boss_idx > 0) && thing_exists(boss) && (boss->class_id == TCls_Creature) &&
            !creature_is_dying(boss);
        if (!boss_alive)
        {
            SYNCLOG("World boss: the boss has fallen: 30 seconds, then everyone goes home");
            if (wb_watching())
            {
                /* (the watch: the body it left, and the size that body is drawn at) */
                MapSlabCoord bx1, by1, bx2, by2;
                const struct StructureList *dlist = get_list_for_thing_class(TCls_DeadCreature);
                long guard = 0;
                for (ThingIndex i = dlist->index; (i > 0) && (guard++ <= (long)THINGS_COUNT) &&
                    wb_engine_box(&bx1, &by1, &bx2, &by2);)
                {
                    const struct Thing *body = thing_get(i);
                    if (thing_is_invalid(body))
                        break;
                    i = body->next_of_class;
                    const MapSlabCoord sx = subtile_slab(body->mappos.x.stl.num), sy = subtile_slab(body->mappos.y.stl.num);
                    if ((body->owner == PLAYER_GOOD) && (sx >= bx1) && (sx <= bx2) && (sy >= by1) && (sy <= by2))
                        SYNCLOG("World boss watch: the boss's body (%s) is drawn at size %d (a boss alive: %d, the game's "
                            "own for a creature: %d)", thing_model_name(body), (int)body->sprite_size,
                            (int)(game.conf.crtr_conf.sprite_size * WB_SIZE_PERCENT / 100), (int)game.conf.crtr_conf.sprite_size);
                }
            }
            wb.cast = 0;
            if (WB_BLACKGLASS)
                for (PlayerNumber p=0;p<PLAYERS_MAX;++p)
                    wb_mist_restore(p,true);
            wb_portal_heroes(true);
            wb_rate();
            wb_drop_loot();
            wb_report_wait = true;
            memset(wb_cheers,0,sizeof(wb_cheers));
            wb_report_since = game.play_gameturn + (WB_BLACKGLASS ? WB_ABYSS_END_TURNS : 0);
            server_admin_log("world", "The World Boss has fallen");
            game.world_boss_health = 0;
            game.world_boss_thing = 0;
            game.world_boss_hp = 0;
            game.world_boss_phase = WBP_Loot;
            game.world_boss_until = wb_report_since + WB_LOOT_TURNS;
            break;
        }
        struct CreatureControl *bctrl = creature_control_get_from_thing(boss);
        {
            /* test switch KFX_WORLD_BOSSPOSSESS=n (single player): n turns into the fight this machine's keeper takes
               over the first creature it sent, as the Possess spell does, and nobody steers it: the watch shows
               whether it is left standing where the player has it */
            static long at = -2;
            if (at == -2)
            {
                const char *v = getenv("KFX_WORLD_BOSSPOSSESS");
                at = (v != NULL) ? atol(v) : -1;
            }
            const PlayerNumber me = my_player_number;
            if ((at >= 0) && ((long)(GameTurnDelta)(game.play_gameturn - wb_fight_start) == at) && (me >= 0) && (me < PLAYERS_MAX))
                for (int k = 0; k < (int)wb_pick_n[me]; k++)
                {
                    struct Thing *thing;
                    if (!wb_pick_alive(me, k, &thing))
                        continue;
                    const TbBool ok = control_creature_as_controller(get_my_user(), thing);
                    SYNCLOG("World boss test: this player takes over its %s (index %d): %s", thing_model_name(thing),
                        (int)thing->index, ok ? "done" : "refused");
                    break;
                }
        }
        wb.fall = boss->mappos;
        if (WB_BLACKGLASS)
        {
            if (!wb_keep_turn(boss))
            {
                wb_end(false);
                return;
            }
        }
        else while (wb.waves < 3 && (int64_t)boss->health*100 <= (int64_t)bctrl->max_health*(70-30*wb.waves))
        {
            wb.waves++;
            wb_portal_wave(bctrl->exp_level + 1);
        }
        wb_portal_heroes(false);
        if (wb_quaking())
        {
            wb_shock_targets(true);
            wb_quakewave_debris(game.play_gameturn - wb.quakewave);
        }
        wb_watch_test(boss);
        wb_watch_uses(boss);
        wb_throw_watch_turn();
        game.world_boss_health = (uint8_t)max(1L, min(100L, (int64_t)boss->health * 100 / max(1L, (long)bctrl->max_health)));
        game.world_boss_thing = boss->index;
        game.world_boss_hp = (int32_t)max(0L, (long)boss->health);
        game.world_boss_hp_max = (int32_t)max(1L, (long)bctrl->max_health);
        if (wb_lord_waiting())
            wb_keep_status();
        if ((game.play_gameturn % 8) == 0)
        {
            boss->sprite_size = (unsigned short)(game.conf.crtr_conf.sprite_size * WB_SIZE_PERCENT / 100);
            wb_give_abilities(boss);
        }
        MapSlabCoord x1, y1, x2, y2;
        const TbBool box = wb_engine_box(&x1, &y1, &x2, &y2);
        /* the boss stands its ground (nothing in the arena knows fear, world_boss_no_fear; it would still back off
           from an enemy it cannot sense) and stays in its arena */
        if (creature_is_fleeing_combat(boss))
            set_start_state(boss);
        if (box && !thing_is_picked_up(boss))
        {
            const MapSlabCoord bx = subtile_slab(boss->mappos.x.stl.num), by = subtile_slab(boss->mappos.y.stl.num);
            if ((bx < x1) || (bx > x2) || (by < y1) || (by > y2))
            {
                SYNCLOG("World boss: the boss left the arena: it is put back");
                cleanup_current_thing_state(boss);
                wb_move_to(boss, (x1 + x2) / 2, WB_BLACKGLASS ? y1+2 : (y1 + y2) / 2, 0);
                set_start_state(boss);
            }
        }
        int keepers = 0, left = 0, defeated_waiting = 0;
        GameTurn last_fall = 0; /* (the latest turn a keeper's last creature fell) */
        long sum = (long)boss->health;
        struct Thing *nearest = INVALID_THING; /* the creature at the fight that is nearest to the boss */
        MapCoordDelta nearest_dist = 0;
        for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
        {
            if (game.world_boss_joined[p] != 1)
                continue;
            int alive = 0;
            for (int k = 0; k < (int)wb_pick_n[p]; k++)
            {
                struct Thing *thing;
                if (!wb_pick_alive(p, k, &thing))
                    continue;
                /* (a creature knocked out fights no more: a fallen Champion lies at 1 health for a day, and with every
                   other creature fallen it kept a lost fight from ending - no Defeat, the user, 2026-12-13. It is still
                   driven back into the arena and goes home with the rest.) */
                if (!creature_is_being_unconscious(thing))
                    alive++;
                sum += (long)thing->health;
                if (wb_quaking() &&
                    get_creature_state_besides_interruptions(thing) == CrSt_CreatureEscapingDeath)
                    continue;
                if (box)
                    wb_drive(thing, boss, k, x1, y1, x2, y2);
                world_boss_support_turn(thing, boss); /* (a Support creature helps its allies first) */
                world_boss_roles_watch((int)p * 256 + min(k, 255), thing, boss, wb_pick_role[p][k], wb_watching());
                if (!creature_is_being_unconscious(thing) && !thing_is_picked_up(thing))
                {
                    const MapCoordDelta dist = get_chessboard_distance(&boss->mappos, &thing->mappos);
                    if (thing_is_invalid(nearest) || (dist < nearest_dist))
                    {
                        nearest = thing;
                        nearest_dist = dist;
                    }
                }
            }
            if (alive == 0)
            {
                /* all its creatures have fallen: the "Defeated" screen (2026-12-12), then this keeper goes back to its
                   Dungeon Heart when it clicks Return to Dungeon (or a minute later); the others fight on */
                if (game.world_boss_defeated[p] == 0)
                {
                    game.world_boss_defeated[p] = world_player_is_human(p) ? 1 : 2;
                    wb_defeat_at[p] = game.play_gameturn;
                    SYNCLOG("World boss: every creature of player %d has fallen: Defeated", (int)p);
                }
                if (game.world_boss_defeated[p] == 2)
                {
                    SYNCLOG("World boss: player %d goes home", (int)p);
                    game.world_boss_defeated[p] = 2;
                    wb_send_home(p);
                    wb_pick_n[p] = 0;
                    game.world_boss_joined[p] = 2;
                } else
                {
                    if ((game.world_boss_defeated[p] == 1) || (game.world_boss_defeated[p] == 3))
                        defeated_waiting++; /* (a keeper on its Defeated prompt or watching: a lost fight - nobody left
                                               standing - stays up to 60 s after the last fall for them, or until they go) */
                    if ((GameTurnDelta)(game.play_gameturn - wb_defeat_at[p]) < (GameTurnDelta)(game.play_gameturn - last_fall))
                        last_fall = wb_defeat_at[p];
                }
                continue;
            }
            keepers++;
            left += alive;
        }
        {
            /* (the log: how the fight stands, every fifteen seconds; a played game's log had nothing between the
               fight's start and its end) */
            const long age = (long)(GameTurnDelta)(game.play_gameturn - wb_fight_start);
            if ((age > 0) && ((age % 300) == 0))
                SYNCLOG("World boss: %ld seconds into the fight: the boss has %ld of %ld health (%ld%%); %d creatures of %d "
                    "keepers are left (%ld health)", age / 20, (long)boss->health,
                    (long)bctrl->max_health, (long)boss->health * 100 / max(1L, (long)bctrl->max_health), left, keepers,
                    (long)(sum - (long)boss->health));
            if ((age > 0) && ((age % 300) == 0))
                world_boss_roles_watch_log(age, wb_watching());
            if ((age > 0) && ((age % 300) == 0) && wb_watching())
            {
                /* (the watch: what is paused round the dungeons at home, a sum of where it stands, and the hunger and
                   anger of the creatures of the keepers at the fight, which must all stay the same) */
                long paused = 0, needs = 0;
                int64_t where = 0, hunger = 0, anger = 0;
                const struct StructureList *clist = get_list_for_thing_class(TCls_Creature);
                long guard = 0;
                for (ThingIndex i = clist->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
                {
                    const struct Thing *c = thing_get(i);
                    if (thing_is_invalid(c))
                        break;
                    i = c->next_of_class;
                    if (world_boss_thing_paused(c))
                    {
                        paused++;
                        where += (int64_t)c->mappos.x.val * 3 + (int64_t)c->mappos.y.val * 7 + c->health;
                    }
                    if (world_boss_holds_needs(c))
                    {
                        const struct CreatureControl *cc = creature_control_get_from_thing(c);
                        needs++;
                        hunger += cc->hunger_level;
                        for (int a = 0; a < 5; a++)
                            anger += cc->annoyance_level[a];
                    }
                }
                SYNCLOG("World boss watch: %ld creatures paused round the dungeons (where and health: %lld); %ld creatures of "
                    "the keepers at the fight: hunger %lld, anger %lld", paused, (long long)where, needs, (long long)hunger,
                    (long long)anger);
            }
        }
        if (WB_BLACKGLASS)
            wb_form_turn(boss);
        if (!wb_lord_waiting() && box && !thing_is_invalid(nearest))
        {
            if ((!WB_BLACKGLASS || wb_dark_lord_turn(boss,nearest,nearest_dist)) &&
                !wb_quakemaster_turn(boss,get_2d_distance(&boss->mappos,&nearest->mappos)))
            {
                wb_boss_hunt(boss, nearest, nearest_dist);
                wb_boss_casts(boss);
            }
        }
        else if (wb.cast && !WB_BLACKGLASS)
            wb_quakemaster_turn(boss, LONG_MAX); /* finish recovery even if everyone fled */
        if (WB_BLACKGLASS)
        {
            for (PlayerNumber p=0;p<PLAYERS_MAX;++p)
                wb_mist_restore(p,false);
            wb_mist_turn();
        }
        if (sum != wb_quiet_sum)
        {
            wb_quiet_sum = sum;
            wb_quiet_since = game.play_gameturn;
        }
        const TbBool stuck = ((GameTurnDelta)(game.play_gameturn - wb_quiet_since) >= WB_QUIET_TURNS);
        if (((keepers == 0) && ((defeated_waiting == 0) || ((GameTurnDelta)(game.play_gameturn - last_fall) >= WB_DEFEAT_TURNS))) ||
            stuck) /* (a lost fight: every Defeated prompt answered first, or a minute after the last fall) */
        {
            SYNCLOG("World boss: %s: the boss leaves, no loot; the event is ready again", (keepers == 0) ?
                "every creature sent has fallen" : "nothing has been hurt for ten minutes");
            server_admin_log("world", "The World Boss fight is lost");
            wb_end(false);
        }
        break;
    }
    case WBP_Loot:
        wb_flying_gems();
        for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
        {
            /* (a Defeated keeper that leaves while the others take the loot: home at once) */
            if ((game.world_boss_joined[p] == 1) && (game.world_boss_defeated[p] == 2))
            {
                SYNCLOG("World boss: player %d goes home", (int)p);
                wb_send_home(p);
                wb_pick_n[p] = 0;
                game.world_boss_joined[p] = 2;
            }
        }
        wb_bound_cameras();
        wb_celebrate_turn();
        if (wb_before_report()) break;
        if (wb_report_wait)
        {
            /* "After the Performance panel closed. The usual countdown to leave the area starts." (2026-12-12): the 30
               seconds begin once every keeper at the fight has closed its Battle Report (90 seconds at most) */
            TbBool all = true;
            for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
                if ((game.world_boss_joined[p] == 1) && (game.world_boss_defeated[p] == 0) && world_player_is_human(p) &&
                    (game.world_boss_rep_closed[p] == 0))
                    all = false;
            if (all || ((GameTurnDelta)(game.play_gameturn - wb_report_since) >= WB_REPORT_TURNS))
            {
                wb_report_wait = false;
                SYNCLOG("World boss: the Battle Reports are closed: %d seconds, then home", WB_LOOT_TURNS / 20);
            }
            game.world_boss_until = game.play_gameturn + WB_LOOT_TURNS;
            break;
        }
        if (due)
            wb_end(true);
        break;
    }
}

/******************************************************************************/
/* This machine: the timer, the join button and window, the camera */

/** A line of text at (x, y), w wide, px high; align 0 left, 1 centre, 2 right; in the font's own colours, or all in
 *  one colour (colour >= 0: a greyed-out button's text). */
static void wb_text_col(int x, int y, int w, int px, int align, const char *text, int colour)
{
    if (install_info.lang_id != Lang_English && install_info.lang_id != Lang_Unset)
    {
        world_window_plain(x, y + px * 5 / 6, w, px, align, colour >= 0 ? (TbPixel)colour : world_window_ink(WwI_Bright), text);
        return;
    }
    const unsigned long flg_mem = RendererGetDrawFlags();
    const struct TbSpriteSheet *font_mem = lbFontPtr;
    LbTextSetFont(winfont);
    RendererClearDrawFlags(Lb_TEXT_ONE_COLOR | Lb_TEXT_HALIGN_CENTER | Lb_TEXT_HALIGN_RIGHT | Lb_TEXT_HALIGN_LEFT |
        Lb_TEXT_HALIGN_JUSTIFY);
    RendererAddDrawFlags((align == 1) ? Lb_TEXT_HALIGN_CENTER : (align == 2) ? Lb_TEXT_HALIGN_RIGHT : Lb_TEXT_HALIGN_LEFT);
    if (colour >= 0)
    {
        RendererAddDrawFlags(Lb_TEXT_ONE_COLOR);
        RendererSetDrawColour((TbPixel)colour);
    }
    LbTextSetWindow(x, y, w, 2 * px + 4);
    const int line = max(LbTextLineHeight(), 1);
    LbTextDrawResized(0, 0, max(36 * px / line, 4), text);
    LbTextSetWindow(0, 0, MyScreenWidth, MyScreenHeight);
    RendererSetDrawFlags(flg_mem);
    LbTextSetFont(font_mem); /* the menus' own drawing takes the font as it finds it (audit 2026-11-21) */
}

static void wb_text(int x, int y, int w, int px, int align, const char *text)
{
    wb_text_col(x, y, w, px, align, text, -1);
}

/** The y for wb_text that puts the letters themselves on the middle of a box (the font has empty space above them:
 *  their middle is about 4/3 of the size below the top of the text window; measured on screen). */
static int wb_text_y(int box_y, int box_h, int px)
{
    return box_y + box_h / 2 - px * 4 / 3;
}

static void wb_clock(char *out, size_t size, long turns)
{
    const long s = max(0L, turns) / 20;
    if (s >= 3600)
        snprintf(out, size, "%ld:%02ld:%02ld", s / 3600, (s / 60) % 60, s % 60);
    else
        snprintf(out, size, "%ld:%02ld", s / 60, s % 60);
}

enum { WbcPickW = 352, WbcPickH = 358, WbcRosterW = 248, WbcGap = 58, WbcLeft = 36, WbcRight = 22 };

/* The picker may be scaled down to leave room for the roster. */
static int wbc_unit(void)
{
    const int num = menu_id_to_number(GMnu_WORLD_BOSS_PICK);
    return num < 0 ? 1 : max(1, (get_active_menu(num)->width + WbcPickW/2) / WbcPickW);
}

/** A box in the game's own UI stone (the texture behind the in-game menus), darkened by half when dim, in a thin
 *  frame of the given colour. */
static void wb_stone_box(int x, int y, int w, int h, TbPixel frame, TbBool dim)
{
    const int u = wbc_unit();
    draw_slab64k_background(x, y, w, h);
    if (dim)
    {
        RendererAddDrawFlags(Lb_SPRITE_TRANSPAR4);
        LbDrawBox(x, y, w, h, colours[0][0][0]);
        RendererClearDrawFlags(Lb_SPRITE_TRANSPAR4);
    }
    LbDrawBox(x, y, w, u, frame);
    LbDrawBox(x, y + h - u, w, u, frame);
    LbDrawBox(x, y, u, h, frame);
    LbDrawBox(x + w - u, y, u, h, frame);
}

static int wb_strip_box[5];             /* the timer strip on the screen (x, y, w, h); w 0: not drawn */

void world_boss_strip_rect(int *r)
{
    memcpy(r, wb_strip_box, 4*sizeof(*r));
}
static TbBool wb_drawer;
static float wb_slide;
static TbClockMSec wb_slide_time;
static int wb_rows;
static long wb_tapped_event = -1;       /* the event (world_boss_number) whose strip this player has tapped */
static TbBool wb_sent;
static GameTurn wb_sent_turn;           /* when this player's join was sent */

/** The strip can be clicked: the countdown is over (players may join) and this player hasn't joined. */
/** How many keepers have joined the event. */
static int wb_joined_count(void)
{
    int n = 0;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
        n += game.world_boss_joined[p] ? 1 : 0;
    return n;
}

/** Keepers in the event's Players list (ticked creatures in their windows, or ready; 2026-12-12). */
static int wb_list_count(void)
{
    int n = 0;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
        n += ((game.world_boss_lobby[p] != 0) || (game.world_boss_joined[p] != 0)) ? 1 : 0;
    return n;
}

/** The seconds left of the start once every keeper in the list is ready. */
static int wb_go_seconds(void)
{
    const long left = (long)(GameTurnDelta)(game.world_boss_go - game.play_gameturn);
    return (int)max(0L, (left + 19) / 20);
}

static TbBool wb_leaving;               /* this player clicked Ready again: its join is being taken back */
static TbBool wb_leave_sent;
static int wb_leave_tries;
static GameTurn wb_leave_turn;

/** Is this machine's keeper ready (its join has gone to the server, or is on its way, and is not being taken back)? */
static TbBool wb_i_am_ready(void)
{
    const PlayerNumber me = my_player_number;
    const TbBool mine = (me >= 0) && (me < PLAYERS_MAX) && (game.world_boss_joined[me] != 0);
    return (mine || wb_sent) && !wb_leaving && (game.world_boss_phase == WBP_Open);
}

/** The World Boss button can be clicked while the event is ready: it opens the window (and shuts it again). A keeper
 *  who is ready opens it to be not ready any more; one who is not cannot open it while the event is full. */
static TbBool wb_strip_clickable(void);
TbBool world_boss_strip_clickable(void)
{
    return game.world_boss_until != 0 && !observer_is_active() && !netstate_dedicated();
}

static TbBool wb_strip_clickable(void)
{
    const PlayerNumber me = my_player_number;
    const TbBool joined = (me >= 0) && (me < PLAYERS_MAX) && game.world_boss_joined[me];
    const TbBool listed = (me >= 0) && (me < PLAYERS_MAX) && (game.world_boss_lobby[me] != 0);
    return world_endless_active() && (game.world_boss_phase == WBP_Open) && !observer_is_active() && !netstate_dedicated() &&
        (joined || wb_sent || listed || (wb_list_count() < WB_PLAYERS_LIMIT));
}

/** The boss's health, for the keepers at the fight: its name and a long thin bar at the top of the view, as the
 *  Soulslike games draw a boss's (the user, 2026-11-14: "design a health bar that appears at the top of the screen
 *  like Soulslike games such as Elden Ring do"). The red part is its health now; the pale part behind it is what it
 *  has just lost, which closes up after a moment; the number at the right is the health it has left (the first
 *  version counted the damage dealt there; the user, 2026-11-14: "The number to the right should reflect the HP
 *  left"). Read from the game state (world_boss_hp, world_boss_hp_max), so a joined player's machine draws the same. */
static void wbm_health_bar(const char *title, long hp, long ghost, long full);

static void wb_draw_health_bar(const char *title, long hp, long full, long event)
{
    static long shown_event = -1;   /* the fight the trail belongs to */
    static long ghost;              /* where the pale part ends, in health */
    static long last_hp;
    static TbClockMSec trail_since, last_frame;
    if (full <= 0)
        return;
    hp = max(0L, min(hp, full));
    const TbClockMSec now = LbTimerClock();
    if (shown_event != event * 4 + 1 + (long)(full & 3))
    {
        /* another fight (or the same boss again, whole): no trail yet */
        shown_event = event * 4 + 1 + (long)(full & 3);
        ghost = hp;
        last_hp = hp;
        trail_since = last_frame = now;
    }
    if ((hp < last_hp) && (ghost <= last_hp))
    {
        ghost = last_hp;     /* a new trail begins where the health stood */
        trail_since = now;
    }
    last_hp = hp;
    if (ghost < hp)
        ghost = hp;
    /* the trail stands for half a second, then closes at a seventh of the bar a second */
    const long dt = (long)min((TbClockMSec)250, now - last_frame);
    last_frame = now;
    if ((ghost > hp) && (now - trail_since > 500))
        ghost = max(hp, ghost - max(1L, (long)((int64_t)full * dt / 7000)));
    if (world_side_hud_modern())
    {
        wbm_health_bar(title, hp, ghost, full); /* (the Molten look, 2026-11-29) */
        return;
    }

    const int upp = units_per_pixel;
    const int u = max(1, upp / 16);
    const int view_x = engine_window_reserved_left();
    const int view_w = ui_safe_right_edge() - view_x;
    const int bar_w = view_w * 56 / 100;
    const int bar_x = view_x + (view_w - bar_w) / 2;
    const int px = 7 * upp / 16;                 /* the lettering's size */
    const int name_y = ui_safe_top + 5 * upp / 16;
    const int bar_y = name_y + 17 * upp / 16;
    const int bar_h = max(3 * u, 6 * upp / 16);
    const TbPixel black = colours[0][0][0], gold = colours[11][8][3], gold_dim = colours[6][4][2];
    const TbPixel pit = colours[3][0][0], red = colours[12][1][1], red_dark = colours[8][0][0], red_lit = colours[15][5][4];
    const TbPixel pale = colours[14][11][6];
    /* the frame: a dark surround, a gold line above and below, and a point at each end */
    LbDrawBox(bar_x - 2 * u, bar_y - 2 * u, bar_w + 4 * u, bar_h + 4 * u, black);
    LbDrawBox(bar_x - 2 * u, bar_y - 2 * u, bar_w + 4 * u, u, gold);
    LbDrawBox(bar_x - 2 * u, bar_y + bar_h + u, bar_w + 4 * u, u, gold);
    for (int k = 0; k < 4; k++)
    {
        const int h = bar_h + 4 * u - 2 * k * u;
        if (h <= 0)
            break;
        const TbPixel col = (k == 0) ? gold : gold_dim;
        LbDrawBox(bar_x - (3 + k) * u, bar_y - 2 * u + k * u, u, h, col);
        LbDrawBox(bar_x + bar_w + (2 + k) * u, bar_y - 2 * u + k * u, u, h, col);
    }
    LbDrawBox(bar_x, bar_y, bar_w, bar_h, pit);
    const int fill_w = (int)((int64_t)bar_w * hp / full);
    const int ghost_w = (int)((int64_t)bar_w * ghost / full);
    if (ghost_w > fill_w)
        LbDrawBox(bar_x + fill_w, bar_y, ghost_w - fill_w, bar_h, pale);
    if (fill_w > 0)
    {
        LbDrawBox(bar_x, bar_y, fill_w, bar_h, red);
        LbDrawBox(bar_x, bar_y, fill_w, u, red_lit);
        LbDrawBox(bar_x, bar_y + bar_h - max(u, bar_h / 3), fill_w, max(u, bar_h / 3), red_dark);
    }
    /* its name above the bar's left end; the health it has left above its right end */
    wb_text(bar_x, name_y, bar_w, px, 0, title);
    char left[24];
    snprintf(left, sizeof(left), "%ld", hp);
    wb_text(bar_x, name_y, bar_w, px, 2, left);
}

/** A small gold rhombus with its point on (x, y), `s` from its middle to each point, pointing left or right. */
static void wbm_diamond(struct UiCanvas *c, float x, float y, float s, TbBool left, UiColour col)
{
    const float cx = left ? x - s : x + s;
    const float xy[8] = {cx - s, y, cx, y - s, cx + s, y, cx, y + s};
    const int counts[1] = {4};
    ui_fill_path(c, xy, counts, 1, col);
}

/* The boss's health bar in the Molten look (the modern window style; the user, 2026-11-29: "the UI needs the Molten
   design"): what the classic bar shows (the name, the health, the pale trail of what was just lost, the health left),
   as a dark glass capsule in a gold edge with the health in molten red; true colour on OpenGL/Vulkan, the palette's
   version in software. What changes seldom (the glass, the edge, the name) is the host's base. */
static struct UmHost wbm_bar_host;
static long wbm_bar_bottom_y;            /* the boss's health bar's foot on the screen ... */
static unsigned long wbm_bar_drawn;      /* ... when it was last drawn */

static void wbm_health_bar(const char *title, long hp, long ghost, long full)
{
    const float u = world_side_hud_unit();
    const TbBool flat = um_host_flat();
    const int view_x = engine_window_reserved_left();
    const int view_w = max(64, ui_safe_right_edge() - view_x);
    const int bar_w = view_w * 56 / 100;
    const int bar_x = view_x + (view_w - bar_w) / 2;
    const int m = flat ? (int)ceilf(8.0f * u) : (int)ceilf(18.0f * u); /* (room for the end points, the glow, the shadow) */
    const float name_h = 24.0f * u, gap = 4.0f * u, bar_h = max(6.0f, floorf(12.0f * u + 0.5f));
    const int top = ui_safe_top + (int)(4.0f * u);
    const int cw = bar_w + 2 * m, ch = (int)ceilf(name_h + gap + bar_h) + 2 * m;
    const float bx0 = (float)m, bx1 = (float)(m + bar_w), by0 = (float)m + name_h + gap, by1 = by0 + bar_h;
    const float inset = max(1.0f, floorf(2.0f * u + 0.5f));
    const float ix0 = bx0 + inset, iy0 = by0 + inset, ix1 = bx1 - inset, iy1 = by1 - inset;
    const float iw = ix1 - ix0, ri = flat ? 0.0f : (iy1 - iy0) * 0.5f;
    full = max(full, 1L);
    const int fill_px = (int)(iw * (float)max(0L, min(hp, full)) / (float)full);
    const int ghost_px = (int)(iw * (float)max(0L, min(ghost, full)) / (float)full);
    char num[24];
    snprintf(num, sizeof(num), "%ld", hp);
    char key[160];
    snprintf(key, sizeof(key), "%s|%s|%d %d %.4f", title, num, fill_px, ghost_px, (double)u);
    wbm_bar_host.name = "boss_bar";
    wbm_bar_host.slot = UmSl_BossBar;
    if (um_host_begin(&wbm_bar_host, cw, ch, key))
    {
        const unsigned long t0 = (unsigned long)LbTimerClock();
        struct UiCanvas *c = &wbm_bar_host.canvas;
        const float r = flat ? 0.0f : bar_h * 0.5f;
        char bkey[96];
        snprintf(bkey, sizeof(bkey), "%s %.4f %d", title, (double)u, bar_w);
        if (um_host_base_begin(&wbm_bar_host, bkey))
        {
            struct UiCanvas *b = &wbm_bar_host.base;
            ui_canvas_clear(b);
            const float pt = 5.0f * u; /* (the end points) */
            if (flat)
            {
                ui_fill_rrect(b, bx0, by0, bx1, by1, 0.0f, UIC(20, 14, 11, 255), UIC(20, 14, 11, 255), false);
                ui_fill_rrect(b, ix0, iy0, ix1, iy1, 0.0f, UIC(44, 8, 5, 255), UIC(44, 8, 5, 255), false);
                ui_stroke_rrect(b, bx0, by0, bx1, by1, 0.0f, 1.0f, UM_GOLD);
            } else
            {
                ui_shadow_rrect(b, bx0, by0, bx1, by1, r, 14.0f * u, 3.0f * u, UIC(0, 0, 0, 170));
                ui_fill_rrect(b, bx0, by0, bx1, by1, r, UIC(36, 22, 16, 236), UIC(12, 8, 7, 244), false);
                ui_fill_rrect(b, ix0, iy0, ix1, iy1, ri, UIC(48, 8, 5, 255), UIC(24, 4, 3, 255), false);
                ui_stroke_rrect(b, bx0, by0, bx1, by1, r, max(1.0f, 1.25f * u), UIC(222, 178, 88, 220));
            }
            wbm_diamond(b, bx0 - 1.0f * u, (by0 + by1) * 0.5f, pt, true, flat ? UM_GOLD : UIC(222, 178, 88, 235));
            wbm_diamond(b, bx1 + 1.0f * u, (by0 + by1) * 0.5f, pt, false, flat ? UM_GOLD : UIC(222, 178, 88, 235));
            /* its name over the bar's left end */
            ui_text_box(b, UiF_Head, 17.0f * u, bx0 + 2.0f * u, (float)m, (float)bar_w * 0.7f, name_h, 0, UM_BRIGHT, 0.6f * u,
                !flat, title);
        }
        um_host_base_down(&wbm_bar_host);
        /* the trail of what was just lost, then the health over it */
        if (ghost_px > fill_px)
            ui_fill_rrect(c, ix0, iy0, ix0 + (float)ghost_px, iy1, min(ri, (float)ghost_px * 0.5f),
                flat ? UIC(226, 196, 150, 255) : UIC(255, 222, 176, 200), flat ? UIC(226, 196, 150, 255) : UIC(220, 180, 132, 200), false);
        if (fill_px > 0)
        {
            const float fx = ix0 + (float)fill_px, fr = min(ri, (float)fill_px * 0.5f);
            if (flat)
                ui_fill_rrect(c, ix0, iy0, fx, iy1, 0.0f, UIC(200, 40, 18, 255), UIC(200, 40, 18, 255), false);
            else
            {
                ui_glow_rrect(c, ix0, iy0, fx, iy1, fr, 8.0f * u, UIC(255, 70, 24, 70));
                ui_fill_rrect(c, ix0, iy0, fx, iy1, fr, UIC(238, 64, 26, 255), UIC(118, 14, 8, 255), false);
                ui_fill_rrect(c, ix0 + 1.0f, iy0, fx - 1.0f, iy0 + (iy1 - iy0) * 0.45f, fr, UIC(255, 222, 186, 80),
                    UIC(255, 222, 186, 0), false);
            }
        }
        /* the health it has left over the bar's right end */
        ui_text_box(c, UiF_Num, 16.0f * u, bx0, (float)m, (float)bar_w - 2.0f * u, name_h, 2, UM_EMBER, 0.0f, !flat, num);
        um_host_painted(&wbm_bar_host, t0);
    }
    um_host_show(&wbm_bar_host, bar_x - m, top - m);
    wbm_bar_bottom_y = (long)(top - m + ch);
    wbm_bar_drawn = (unsigned long)LbTimerClock();
}

/** The game's own sparkle (the "spangle" a newly unlocked room, spell or trap button gets: button sprites
 *  GBS_guisymbols_new_function_1..8, eight frames, spangle_button in frontend.cpp), drawn small at both ends of a box so
 *  its text stays readable. */
static void wb_sparkle(int bx, int by, int bw, int bh, long t)
{
    const struct TbSprite *first = get_button_sprite(GBS_guisymbols_new_function_1);
    if ((first == NULL) || (first->SHeight <= 0))
        return;
    const int size = bh * 8 / 5;                               /* a little taller than the strip */
    const int units = max(size * 16 / first->SHeight, 1);
    const struct TbSprite *spr = get_button_sprite(GBS_guisymbols_new_function_1 + (int)((t >> 1) & 7));
    if (spr == NULL)
        return;
    const int sw = spr->SWidth * units / 16, sh = spr->SHeight * units / 16;
    const int cy = by + bh / 2 - sh / 2;
    LbSpriteDrawResized(bx - sw / 2, cy, units, spr);          /* centred on the left edge ... */
    LbSpriteDrawResized(min(bx + bw - sw / 2, ui_safe_right_edge() - sw), cy, units, spr); /* ... and on the right edge (inside the safe area) */
}

static TbBool wb_can_select(int kind)
{
    if (kind == WB_ABYSS && !wb_keep_installed())
        return false;
    return hh_local_allows(HH_Warlord) && wb_strip_clickable() && kind >= 0 && kind < min(WORLD_BOSS_COUNT,world_circles_local_breached()) && !game.world_boss_cooldown[kind] &&
        (!wb_list_count() || game.world_boss_kind == kind);
}

static void wb_overlays_draw(void);
static TbBool wb_overlay_on(void);

static const char *wb_kind_name(ThingModel model);

/* The throne fight is local to the arena. It doesn't occupy the global event slot. */
static TbBool wb_lion_bar(void)
{
    static ThingIndex index;
    static GameTurn checked;
    struct Thing *king = thing_get(index);
    if (!world_lion_stage(king))
    {
        if ((GameTurn)(game.play_gameturn - checked) < 12) return false;
        checked = game.play_gameturn;
        const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
        index = list->index;
        for (uint32_t i=0; index && i<list->count; ++i)
        {
            king = thing_get(index);
            if (thing_is_invalid(king) || world_lion_stage(king)) break;
            index = king->next_of_class;
        }
    }
    const int stage = world_lion_stage(king);
    const struct Camera *cam = get_local_active_camera();
    if (stage <= LionWaiting || !cam || !thing_revealed(king, my_player_number) ||
        get_2d_distance(&king->mappos, &cam->mappos) > 48*COORD_PER_SLB)
        return false;
    const TbBool second = stage >= LionTunic;
    char title[128];
    snprintf(title, sizeof(title), "%s %s", wb_kind_name(king->model), second ? "II" : "I");
    const long hp = (stage==LionBreak || stage>=LionExhausted) ? 0 : king->health;
    wb_draw_health_bar(title, hp, creature_control_get_from_thing(king)->max_health, second ? -3 : -2);
    return true;
}

void world_boss_draw(int x, int y, int w)
{
    wb_overlays_draw(); /* (the Battle Report, Defeated: over the view, in possession too) */
    /* (Past Lives' panel, 2026-12-12: in the same picture slot, while the boss's windows are away) */
    if (!world_boss_local_away() && !wb_overlay_on() && !menu_is_active(GMnu_WORLD_BOSS_PICK))
        world_pastlives_draw();
    else
        world_pastlives_hide();
    wb_strip_box[2] = 0; /* (not drawn: its button goes too) */
    if (world_endless_active() && !world_boss_local_away() && wb_lion_bar())
        return;
    if (!world_endless_active() || (game.world_boss_until == 0) || (w < 0)) /* (w < 0: hidden, its button gone) */
        return;
    const PlayerNumber me = my_player_number;
    const uint8_t mine = ((me >= 0) && (me < PLAYERS_MAX)) ? game.world_boss_joined[me] : 0;
    const long left = (long)(GameTurnDelta)(game.world_boss_until - game.play_gameturn);
    (void)x;
    if (mine == 1 && game.world_boss_phase == WBP_Fight)
    {
        wb_draw_health_bar(world_text(wb_keep_title()), game.world_boss_hp, game.world_boss_hp_max, game.world_boss_number);
        return;
    }
    const TbClockMSec now = LbTimerClock();
    const float step = min(1.f,(float)(now-wb_slide_time)/260.f);
    wb_slide_time = now;
    wb_slide = wb_drawer ? min(1.f,wb_slide+step) : max(0.f,wb_slide-step);
    const float open = wb_slide*wb_slide*(3.f-2.f*wb_slide);
    char status[WORLD_BOSS_COUNT][32] = {{0}};
    wb_rows = min(WORLD_BOSS_COUNT,world_circles_local_breached());
    int enabled = 0;
    for (int k = 0; k < wb_rows; k++)
    {
        if (wb_can_select(k))
            enabled |= 1<<k;
        if (k==WB_ABYSS && !wb_keep_installed())
            snprintf(status[k], sizeof(status[k]), "%s", world_text("Missing"));
        else if (game.world_boss_cooldown[k])
            wb_clock(status[k],sizeof(status[k]),game.world_boss_cooldown[k]);
        else if ((wb_list_count() || game.world_boss_phase>=WBP_Fight) && k != game.world_boss_kind)
            snprintf(status[k], sizeof(status[k]), "%s", world_text("Busy"));
        else if (game.world_boss_phase == WBP_Fight)
            snprintf(status[k], sizeof(status[k]), "%s", world_text("Fighting"));
        else if (game.world_boss_phase == WBP_Loot)
            wb_clock(status[k],sizeof(status[k]),min(left,WB_LOOT_TURNS));
        else if (game.world_boss_go)
            snprintf(status[k],sizeof(status[k]),"%ds",wb_go_seconds());
        else
            snprintf(status[k], sizeof(status[k]), "%s", wb_i_am_ready() ? world_text("Ready") : wb_list_count() >= WB_PLAYERS_LIMIT ? world_text("Full") : world_text("Open"));
    }
    const char *names[WORLD_BOSS_COUNT];
    for (int k = 0; k < WORLD_BOSS_COUNT; ++k)
        names[k] = world_text(wb_boss_names[k]);
    world_side_boss_strip(y,names,status,wb_rows,enabled,open,wb_strip_box);
    if (wb_strip_box[2] && enabled && !wb_drawer && wb_tapped_event != (long)game.world_boss_number)
        wb_sparkle(wb_strip_box[0],y,wb_strip_box[4],wb_strip_box[4]/3,(long)game.play_gameturn);
}

/* The join window: every creature of this machine's keeper that may go (not imps), the best first. Eight rows show at
   a time and the list scrolls (the mouse wheel, or the bar at its right); any number may be ticked. */
#define WB_ROWS 8
#define WB_ROW_W 270  /* a row's width in the classic window's units ... */
#define WB_CHIP_X 232 /* ... and its role chip's left edge, from the row's (36 wide, to 2 short of the end: the role's icon
                         and an arrow only; at 640x480 a chip with the role's name squeezed the names and levels) */
#define WB_CHIP_W 36
static ThingIndex wb_list_thing[WB_TEAM_MAX];
static uint8_t wb_list_level[WB_TEAM_MAX];
static uint8_t wb_list_on[WB_TEAM_MAX];
static uint8_t wb_list_role[WB_TEAM_MAX]; /* each listed creature's combat role (enum WorldBossRole; 2026-11-30) */
static int wb_role_open = -1;          /* the row whose role drop-down is open (-1: none) */
static struct GuiButton *wb_dd_btn;    /* the drop-down's button: its place on the screen (wb_role_menu_maintain) */
static int wb_dd_pad;                  /* its edge above the first entry and below the last, pixels */
static int wb_list_n;                  /* creatures listed */
static int wb_scroll;                  /* the list's entry in the top row */
#define wb_title world_text(wb_boss_names[wb_selected])

/** A creature kind's name as players read it (Bile Demon), else its code name. */
static const char *wb_kind_name(ThingModel model)
{
    const struct CreatureModelConfig *crconf = creature_stats_get(model);
    const char *name = (crconf != NULL) ? get_string(crconf->namestr_idx) : NULL;
    return ((name != NULL) && (name[0] != 0)) ? name : creature_code_name(model);
}

/** The list's entry a row shows (-1: an empty row). */
static int wb_row_entry(int row)
{
    const int e = wb_scroll + row;
    return ((row >= 0) && (row < WB_ROWS) && (e < wb_list_n)) ? e : -1;
}

/** How many creatures are ticked. */
static int wb_ticked(void)
{
    int n = 0;
    for (int k = 0; k < wb_list_n; k++)
        n += wb_list_on[k] ? 1 : 0;
    return n;
}

/** "Select best <share>" */
static const char *wb_select_best_text(void)
{
    static char text[80];
    snprintf(text, sizeof(text), world_text("Select best %d"), wb_team_limit());
    return text;
}

/** How many must be ticked before Ready can be clicked (2026-12-12: "Each Player will have to select 5 creatures. When
 *  the 5 creatures are selected, the 'Ready' button becomes clickable."): five, or all a keeper has that may go when it
 *  has fewer. */
static int wb_need(void)
{
    int avail = 0;
    for (int k = 0; k < wb_list_n; k++)
        avail += wb_may_go(thing_get(wb_list_thing[k]), my_player_number) ? 1 : 0;
    return max(1, min(wb_team_limit(), avail));
}

/** This machine's numbers for the Players list (2026-12-12): the creatures ticked in its open window in bits 25-31,
 *  each role's count in five bits from Close Combat on; 0 while the window is shut. */
static uint32_t wb_lobby_word(void)
{
    if (!menu_is_active(GMnu_WORLD_BOSS_PICK))
        return 0;
    int counts[WBR_COUNT] = {0};
    int ticked = 0;
    for (int k = 0; k < wb_list_n; k++)
        if (wb_list_on[k])
        {
            ticked++;
            counts[world_boss_role_valid(wb_list_role[k])]++;
        }
    uint32_t w = (uint32_t)min(ticked, 127) << 25;
    for (int r = WBR_Close; r < WBR_COUNT; r++)
        w |= (uint32_t)min(counts[r], 31) << (5 * (r - WBR_Close));
    return w;
}

/** Tanks among the ticked creatures, but for entry `except` (-1: none). */
static int wb_ticked_tanks(int except)
{
    int n = 0;
    for (int k = 0; k < wb_list_n; k++)
        n += ((k != except) && wb_list_on[k] && (wb_list_role[k] == WBR_Tank)) ? 1 : 0;
    return n;
}

/** May entry e not be made a Tank: the team (with it, ticked or not) has its 1 Tank a 10 creatures already? */
static TbBool wb_tank_full(int e)
{
    if ((e < 0) || (e >= wb_list_n) || (wb_list_role[e] == WBR_Tank))
        return false;
    return wb_ticked_tanks(e) >= world_boss_tank_limit(wb_ticked() + (wb_list_on[e] ? 0 : 1));
}

/** The ticked tanks beyond the limit (a creature unticked, or a Tank ticked) fight as Close Combat: the last ticked
 *  ones in the list give it up. */
static void wb_tanks_fit(void)
{
    const int limit = world_boss_tank_limit(wb_ticked());
    int tanks = wb_ticked_tanks(-1);
    for (int k = wb_list_n - 1; (k >= 0) && (tanks > limit); k--)
    {
        if (!wb_list_on[k] || (wb_list_role[k] != WBR_Tank))
            continue;
        wb_list_role[k] = WBR_Close;
        tanks--;
        SYNCLOG("World boss: this player's %s (index %d) is Close Combat: %d Tank%s at most for %d creatures",
            thing_model_name(thing_get(wb_list_thing[k])), (int)wb_list_thing[k], limit, (limit == 1) ? "" : "s", wb_ticked());
    }
}

static void wb_scroll_by(int rows)
{
    wb_scroll = max(0, min(wb_scroll + rows, wb_list_n - WB_ROWS));
    wb_role_open = -1; /* (the drop-down belongs to a row: the list moved under it) */
}

/* The role drop-down (2026-11-30): each row has a chip with its creature's role at its right; a click on it opens a
   list of the four roles under it (above it near the window's foot). While the list is open, a click anywhere in the
   window picks the role under the mouse, or closes the list when it is outside (whichever button the click lands on:
   the list lies over the rows, and the input gives a click to the last button under the mouse). Roles are fixed while
   the keeper is ready, as the ticks are. */

/** Is the mouse over the open drop-down? */
static TbBool wb_role_mouse_in_menu(void)
{
    const struct GuiButton *g = wb_dd_btn;
    if ((wb_role_open < 0) || (g == NULL) || (g->width <= 0) || (g->height <= 0))
        return false;
    const int mx = (int)GetMouseX(), my = (int)GetMouseY();
    return (mx >= g->pos_x) && (mx < g->pos_x + g->width) && (my >= g->pos_y) && (my < g->pos_y + g->height);
}

/** The drop-down's entry under the mouse: 0-3 (Close Combat, Ranged Combat, Tank, Support), -1: none. */
static int wb_role_entry_under_mouse(void)
{
    if (!wb_role_mouse_in_menu())
        return -1;
    const struct GuiButton *g = wb_dd_btn;
    const int inner = max(g->height - 2 * wb_dd_pad, 4);
    const int i = ((int)GetMouseY() - g->pos_y - wb_dd_pad) * (WBR_COUNT - 1) / inner;
    return max(0, min(i, WBR_COUNT - 2));
}

/** A click while the drop-down is open: the role under the mouse is taken, and the list closes. False: it wasn't open
 *  (the click is the button's own). */
static TbBool wb_role_take_click(void)
{
    if (wb_role_open < 0)
        return false;
    const int e = wb_row_entry(wb_role_open);
    const int i = wb_role_entry_under_mouse();
    if ((e >= 0) && (i >= 0) && !wb_i_am_ready() && !wb_leaving && !(((WBR_Close + i) == WBR_Tank) && wb_tank_full(e)))
    {
        wb_list_role[e] = (uint8_t)(WBR_Close + i);
        const struct Thing *thing = thing_get(wb_list_thing[e]);
        SYNCLOG("World boss: this player gives its %s (index %d) the role %s",
            thing_exists(thing) ? thing_model_name(thing) : "creature", (int)wb_list_thing[e], world_boss_role_name(wb_list_role[e]));
    }
    wb_role_open = -1;
    return true;
}

/** A text cut to a width, as wb_text draws it at this size: whole when it fits, else its start and "...". */
static const char *wb_fit(const char *text, int w, int px, char *buf, size_t size)
{
    /* The localized plain font scales to the available width without splitting UTF-8. */
    if (install_info.lang_id != Lang_English && install_info.lang_id != Lang_Unset)
        return text;
    LbTextSetFont(winfont);
    const int units = max(36 * px / max(LbTextLineHeight(), 1), 4);
    if (LbTextStringWidthM(text, units) <= w)
        return text;
    snprintf(buf, size, "%s", text);
    for (size_t len = strlen(buf); len > 1; len--)
    {
        snprintf(buf + len - 1, size - (len - 1), "...");
        if (LbTextStringWidthM(buf, units) <= w)
            break;
    }
    return buf;
}

static void wb_fill_rows(void)
{
    wb_list_n = 0;
    wb_scroll = 0;
    memset(wb_list_thing, 0, sizeof(wb_list_thing));
    memset(wb_list_on, 0, sizeof(wb_list_on)); /* nothing is ticked: the player picks */
    struct Dungeon *dungeon = get_players_num_dungeon(my_player_number);
    if (dungeon_invalid(dungeon))
        return;
    long i = dungeon->creatr_list_start;
    long guard = 0;
    while ((i > 0) && (guard++ < CREATURES_COUNT))
    {
        struct Thing *thing = thing_get(i);
        if (!thing_exists(thing))
            break;
        struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        if (creature_control_invalid(cctrl))
            break;
        i = cctrl->players_next_creature_idx;
        if (!wb_may_go(thing, my_player_number))
            continue; /* a captive or a knocked-out creature can't be sent */
        const int l = min((int)cctrl->exp_level + 1, 255);
        if (wb_list_n >= WB_TEAM_MAX)
        {
            if (l <= (int)wb_list_level[WB_TEAM_MAX - 1])
                continue;
            wb_list_n = WB_TEAM_MAX - 1; /* the list is full: the weakest listed makes room */
        }
        int k = wb_list_n++;
        while ((k > 0) && ((int)wb_list_level[k - 1] < l))
        {
            wb_list_thing[k] = wb_list_thing[k - 1];
            wb_list_level[k] = wb_list_level[k - 1];
            k--;
        }
        wb_list_thing[k] = thing->index;
        wb_list_level[k] = (uint8_t)l;
    }
    /* each starts with the role its abilities suit (world_boss_role_default) */
    for (int k = 0; k < wb_list_n; k++)
        wb_list_role[k] = (uint8_t)world_boss_role_default(thing_get(wb_list_thing[k]), k);
    wb_role_open = -1;
}

static int wb_hover_row = -1; /* the picker's row under the mouse (-1: none) */

static void wb_flat_button(struct GuiButton *gbtn)
{
    if ((gbtn->flags & LbBtnF_Enabled) == 0)
        return;
    if (world_side_hud_modern())
        return; /* (the Molten window paints its buttons itself: wbm_paint) */
    const TbBool over = (gbtn->flags & LbBtnF_MouseOver) != 0;
    const int row = (int)gbtn->content.lval;
    const int u = wbc_unit();
    const int px = max(8, gbtn->height / 2);
    if (row == 103)
    {
        wb_hover_row = -1; /* (the title is drawn first: the rows below say which one the mouse is over) */
        wb_text(gbtn->scr_pos_x, wb_text_y(gbtn->scr_pos_y, gbtn->height, px), gbtn->width, px, 1, wb_title);
        return;
    }
    if (row == 107)
    {
        /* how many are ticked, of how many listed */
        char count[112];
        if (wb_list_n == 0)
            snprintf(count, sizeof(count), "%s", world_text("No creatures to send"));
        else
            snprintf(count, sizeof(count), world_text("%d of %d selected"), wb_ticked(), min(wb_team_limit(), wb_list_n));
        wb_text(gbtn->scr_pos_x, wb_text_y(gbtn->scr_pos_y, gbtn->height, px), gbtn->width, px, 0, count);
        return;
    }
    if (row == 108)
    {
        /* how many keepers are ready, of how many the event counts on (the user, 2026-11-14: "an indicator that shows
           how may players have Ready'd above the current buttons in the middle of the window") */
        char ready[112];
        const int n = wb_joined_count();
        snprintf(ready, sizeof(ready), world_text("Players ready: %d of %d"), n, max(max((int)game.world_boss_wanted, n), 1));
        wb_text(gbtn->scr_pos_x, wb_text_y(gbtn->scr_pos_y, gbtn->height, px), gbtn->width, px, 1, ready);
        return;
    }
    if ((row == 100) || (row == 101) || (row == 105))
    {
        /* the game's own button bar (as the in-game Options menu's buttons), lit while the mouse is on it */
        const int ticked = wb_ticked();
        const TbBool ready = wb_i_am_ready();
        /* Ready is greyed out, and does nothing, while nothing is ticked; a keeper who is ready has its team (the
           list is not changed until it is not ready any more) */
        const TbBool dull = ((row == 100 || row == 105) && !hh_local_allows(HH_Warlord)) || ((row == 100) && !ready && ((ticked == 0) || wb_leaving)) ||
            ((row == 105) && ((wb_list_n == 0) || ready || wb_leaving));
        const char *text = (row == 100) ? (ready ? world_text("Unready") : world_text("Ready")) :
            (row == 101) ? (ready ? world_text("Close") : world_text("Cancel")) :
            ((ticked > 0) && (ticked >= min(wb_team_limit(), wb_list_n))) ? world_text("Select none") :
            (wb_team_limit() >= WB_TEAM_MAX) ? world_text("Select all") : wb_select_best_text();
        world_window_classic_bar(gbtn->scr_pos_x, gbtn->scr_pos_y, gbtn->width, gbtn->height, text,
            over || (row == 100 && ready), !dull);
        return;
    }
    /* a creature row: the stone, bright with a gold edge when ticked, darker when not */
    const int e = wb_row_entry(row);
    if (e < 0)
        return;
    const struct Thing *thing = thing_get(wb_list_thing[e]);
    const TbBool here = wb_may_go(thing, my_player_number);
    if (!here)
        wb_list_on[e] = 0; /* it died or was captured while the window was open: it can't be sent */
    const TbBool ticked = (wb_list_on[e] != 0);
    wb_stone_box(gbtn->scr_pos_x, gbtn->scr_pos_y, gbtn->width, gbtn->height,
        ticked ? colours[15][12][3] : over ? colours[9][6][2] : colours[4][3][2], !ticked && !over);
    if (over && !wb_role_mouse_in_menu())
        wb_hover_row = row;
    /* the creature's icon (as the Creature Menu shows it), its name, and its level; its role's chip at the right edge
       (a button of its own, laid over the row: wb_role_chip_draw) */
    int icon_w = 0;
    const long spr_idx = thing_exists(thing) ? get_creature_model_graphics(thing->model, CGI_HandSymbol) : 0;
    if (spr_idx > 0)
    {
        const struct TbSprite *spr = get_panel_sprite(spr_idx);
        if ((spr != NULL) && (spr->SHeight > 0) && (spr->SWidth > 0))
        {
            /* sized as the Creature Menu's buttons size it (the sprite's width to 138% of a square the row's height;
               its bottom at the row.s bottom: the portrait is there, the rest is clear) */
            const int sq = gbtn->height - 2 * u;
            const int iu = max(((sq * 138 / 100) * 16 + spr->SWidth / 2) / spr->SWidth, 1);
            icon_w = sq;
            /* the portrait is low in the sprite, with a clear margin under it: its middle is about 68% down the sprite
               (measured on screen), and that middle goes on the row's middle */
            const int sh = spr->SHeight * iu / 16;
            draw_gui_panel_sprite_left(gbtn->scr_pos_x + 3 * u, gbtn->scr_pos_y + gbtn->height / 2 - sh * 68 / 100, iu, spr_idx);
        }
    }
    const int tx = gbtn->scr_pos_x + max(icon_w, gbtn->height - 8 * u) + 12 * u;
    char lv[48];
    snprintf(lv, sizeof(lv), world_text("Lv %d"), (int)wb_list_level[e]);
    const int lw = gbtn->width / 5;
    const int lx = gbtn->scr_pos_x + gbtn->width * WB_CHIP_X / WB_ROW_W - 4 * u - lw; /* (the level, left of the chip) */
    char fit[64];
    const int name_w = lx - tx - 4 * u; /* (clear of the level) */
    /* the name its keeper gave it, else its kind (the row's icon shows the kind too) */
    const char *given = here ? world_misdeeds_shown_name(thing) : NULL;
    const char *name = !here ? world_text("(gone)") : (given != NULL) ? given : wb_kind_name(thing->model);
    wb_text(tx, wb_text_y(gbtn->scr_pos_y, gbtn->height, px), name_w, px, 0, wb_fit(name, name_w, px, fit, sizeof(fit)));
    world_window_display(lx, gbtn->scr_pos_y + (gbtn->height - px)/2, lw, px, 2, lv);
}

/* The bar at the list's right: an arrow at each end (a row up, a row down) and between them a thumb that shows where
   the eight rows are in the list (a click above or below it: a page). Not drawn while the whole list fits. */
static void wb_arrow(int x, int y, int a, TbBool up, TbBool lit)
{
    const TbPixel col = lit ? colours[15][12][3] : colours[5][4][3];
    const int rows = max(a / 3, 2);
    const int top = y + (a - rows) / 2;
    for (int i = 0; i < rows; i++)
    {
        const int half = (up ? i : rows - 1 - i) * max(a / 2 - 2, 1) / max(rows - 1, 1) + 1;
        LbDrawBox(x + a / 2 - half, top + i, 2 * half, 1, col);
    }
}

/** The thumb's place in the bar: its top (from the bar's top) and its height. */
static void wb_thumb(const struct GuiButton *gbtn, int *top, int *height)
{
    const int a = gbtn->width, track = max(gbtn->height - 2 * a, 1);
    *height = max(track * WB_ROWS / max(wb_list_n, 1), min(track, 6));
    *top = a + (track - *height) * wb_scroll / max(wb_list_n - WB_ROWS, 1);
}

static void wb_scroll_draw(struct GuiButton *gbtn)
{
    if ((wb_list_n <= WB_ROWS) || world_side_hud_modern())
        return;
    const int u = wbc_unit();
    const TbBool over = (gbtn->flags & LbBtnF_MouseOver) != 0;
    wb_stone_box(gbtn->scr_pos_x, gbtn->scr_pos_y, gbtn->width, gbtn->height, colours[4][3][2], true);
    int top, height;
    wb_thumb(gbtn, &top, &height);
    LbDrawBox(gbtn->scr_pos_x + 2 * u, gbtn->scr_pos_y + top, gbtn->width - 4 * u, height, over ? colours[15][12][3] :
        colours[9][6][2]);
    wb_arrow(gbtn->scr_pos_x, gbtn->scr_pos_y, gbtn->width, true, wb_scroll > 0);
    wb_arrow(gbtn->scr_pos_x, gbtn->scr_pos_y + gbtn->height - gbtn->width, gbtn->width, false,
        wb_scroll < wb_list_n - WB_ROWS);
}

/* The thumb dragged with the button held (the user, 2026-12-01: "actually movable with mouse hold - You need to fix
   this on the World Boss Events panel"): the arrows and a click beside the thumb went a row or a page, but the thumb
   itself did not follow the mouse. */
static float wbm_u; /* (the Molten window's scale, set with it below) */
static TbBool wb_bar_drag_on, wb_bar_was_down, wb_bar_dragged;
static int wb_bar_grab_y, wb_bar_grab_scroll;

/** The thumb of the bar's button as either look draws it: its top (screen) and height, pixels. */
static void wb_bar_thumb(const struct GuiButton *gbtn, float *ty, float *th, float *track)
{
    const float a = (float)gbtn->width;
    *track = max(1.0f, (float)gbtn->height - 2.0f * a);
    const float least = world_side_hud_modern() ? 10.0f * wbm_u : 6.0f;
    *th = max(*track * (float)WB_ROWS / (float)max(wb_list_n, 1), min(*track, least));
    *ty = (float)gbtn->scr_pos_y + a + (*track - *th) * (float)wb_scroll / (float)max(wb_list_n - WB_ROWS, 1);
}

static void wb_bar_drag(struct GuiMenu *gmnu)
{
    const TbBool down = (lbDisplay.MLeftButton != 0);
    struct GuiButton *bar = NULL;
    for (int i = 0; (i < ACTIVE_BUTTONS_COUNT) && (bar == NULL); i++)
    {
        struct GuiButton *gbtn = &active_buttons[i];
        if (((gbtn->flags & LbBtnF_Active) != 0) && (gbtn->gmenu_idx == gmnu->number) && (gbtn->draw_call == wb_scroll_draw))
            bar = gbtn;
    }
    if ((bar == NULL) || (wb_list_n <= WB_ROWS))
    {
        wb_bar_drag_on = false;
        wb_bar_was_down = down;
        return;
    }
    const int mx = GetMouseX(), my = GetMouseY();
    float ty, th, track;
    wb_bar_thumb(bar, &ty, &th, &track);
    if (down && !wb_bar_was_down && (wb_role_open < 0) && (mx >= bar->scr_pos_x - 4) && (mx < bar->scr_pos_x + bar->width + 4) &&
        (my >= (int)ty) && (my < (int)(ty + th)))
    {
        wb_bar_drag_on = true;
        wb_bar_dragged = false;
        wb_bar_grab_y = my;
        wb_bar_grab_scroll = wb_scroll;
    }
    if (wb_bar_drag_on)
    {
        const int span = max(1, wb_list_n - WB_ROWS);
        if (abs(my - wb_bar_grab_y) > 2)
            wb_bar_dragged = true;
        if (track - th > 1.0f)
            wb_scroll = max(0, min(span, wb_bar_grab_scroll + (int)floorf((float)(my - wb_bar_grab_y) / (track - th) * (float)span + 0.5f)));
        if (!down)
            wb_bar_drag_on = false;
    }
    wb_bar_was_down = down;
}

static void wb_scroll_click(struct GuiButton *gbtn)
{
    if (wb_role_take_click())
        return;
    if (wb_list_n <= WB_ROWS)
        return;
    if (wb_bar_dragged)
    {
        wb_bar_dragged = false; /* (the click that ends a drag is the drag's) */
        return;
    }
    const int my = (int)GetMouseY() - gbtn->pos_y;
    int top, height;
    wb_thumb(gbtn, &top, &height);
    if (my < gbtn->width)
        wb_scroll_by(-1);
    else if (my >= gbtn->height - gbtn->width)
        wb_scroll_by(1);
    else if (my < top)
        wb_scroll_by(-WB_ROWS);
    else if (my >= top + height)
        wb_scroll_by(WB_ROWS);
}

/* The role chips (button values 110-117, one a row) and the drop-down (120), in the classic look; the Molten look
   paints them in wbm_paint. */
#define WB_CHIP_LVAL 110
#define WB_MENU_LVAL 120

/** A role's icon (the game's ability picture) in a square (x, y, a x a), classic look. */
static void wb_role_icon_classic(int x, int y, int a, int role)
{
    const long spr_idx = world_boss_role_icon(role);
    const struct TbSprite *spr = (spr_idx > 0) ? get_panel_sprite(spr_idx) : NULL;
    if ((spr == NULL) || (spr->SWidth <= 0) || (spr->SHeight <= 0) || (a <= 0))
        return;
    const int iu = max(a * 16 / max((int)spr->SWidth, (int)spr->SHeight), 1);
    draw_gui_panel_sprite_left(x + (a - spr->SWidth * iu / 16) / 2, y + (a - spr->SHeight * iu / 16) / 2, iu, spr_idx);
}

static void wb_role_chip_draw(struct GuiButton *gbtn)
{
    if (((gbtn->flags & LbBtnF_Enabled) == 0) || world_side_hud_modern())
        return;
    const int row = (int)gbtn->content.lval - WB_CHIP_LVAL;
    const int e = wb_row_entry(row);
    if (e < 0)
        return;
    const int u = wbc_unit();
    const int x = gbtn->scr_pos_x, y = gbtn->scr_pos_y, w = gbtn->width, h = gbtn->height;
    const TbBool lit = (((gbtn->flags & LbBtnF_MouseOver) != 0) && !wb_role_mouse_in_menu()) || (wb_role_open == row);
    wb_stone_box(x, y, w, h, lit ? colours[9][6][2] : colours[4][3][2], !lit);
    const int a = max(h - 2 * u, 1), ar = max(h / 2, 4), px = h * 5 / 12;
    wb_role_icon_classic(x + u, y + u, a, wb_list_role[e]);
    const int tx = x + a + 3 * u, tw = w - a - ar - 7 * u;
    char fit[32];
    if (tw >= 4 * h) /* (the name only where it has room: the classic window's chip is the icon and the arrow) */
        wb_text(tx, wb_text_y(y, h, px), tw, px, 0, wb_fit(world_text(world_boss_role_name(wb_list_role[e])), tw, px, fit, sizeof(fit)));
    wb_arrow(x + w - ar - 2 * u, y + (h - ar) / 2, ar, false, lit);
}

static void wb_role_chip_click(struct GuiButton *gbtn)
{
    const int row = (int)gbtn->content.lval - WB_CHIP_LVAL;
    if (wb_role_take_click())
        return; /* (a click on a chip while a list is open closes it, or picks the entry lying over the chip) */
    const int e = wb_row_entry(row);
    if ((e < 0) || !wb_may_go(thing_get(wb_list_thing[e]), my_player_number) || wb_i_am_ready() || wb_leaving)
        return;
    wb_role_open = row;
}

static void wb_role_chip_maintain(struct GuiButton *gbtn)
{
    if (wb_row_entry((int)gbtn->content.lval - WB_CHIP_LVAL) >= 0)
        gbtn->flags |= LbBtnF_Enabled;
    else
        gbtn->flags &= ~LbBtnF_Enabled;
}

/** The drop-down opens under its chip for the top half of the rows, above it for the bottom half (it never lies over
 *  Ready and Cancel). */
static TbBool wb_role_menu_below(int row)
{
    return row < WB_ROWS / 2;
}

static void wb_role_menu_maintain(struct GuiButton *gbtn)
{
    wb_dd_btn = gbtn;
    if ((wb_role_open >= 0) && ((wb_row_entry(wb_role_open) < 0) || wb_i_am_ready() || wb_leaving))
        wb_role_open = -1;
    if (wb_role_open < 0)
    {
        /* (no size: the input gives a click to the last button under the mouse, and this one must never be it) */
        gbtn->flags &= ~LbBtnF_Enabled;
        gbtn->scr_pos_x = gbtn->pos_x = -1;
        gbtn->scr_pos_y = gbtn->pos_y = -1;
        gbtn->width = gbtn->height = 0;
        return;
    }
    gbtn->flags |= LbBtnF_Enabled;
    if (world_side_hud_modern())
        return; /* (placed by wbm_place) */
    const struct GuiButton *chip = NULL;
    for (int i = 0; (i < ACTIVE_BUTTONS_COUNT) && (chip == NULL); i++)
    {
        const struct GuiButton *b = &active_buttons[i];
        if (((b->flags & LbBtnF_Active) != 0) && (b->gmenu_idx == gbtn->gmenu_idx) && (b->draw_call == wb_role_chip_draw) &&
            (b->content.lval == WB_CHIP_LVAL + wb_role_open))
            chip = b;
    }
    if (chip == NULL)
    {
        wb_role_open = -1;
        return;
    }
    const int u = wbc_unit();
    const int eh = chip->height + 2 * u;
    wb_dd_pad = 4 * u;
    const int w = chip->width * 140 / WB_CHIP_W, h = (WBR_COUNT - 1) * eh + 2 * wb_dd_pad; /* (140 of the window's units) */
    const int x = max(0, min(chip->scr_pos_x + chip->width - w, (int)MyScreenWidth - w));
    const int y = wb_role_menu_below(wb_role_open) ? chip->scr_pos_y + chip->height + u : chip->scr_pos_y - h - u;
    gbtn->scr_pos_x = gbtn->pos_x = x;
    gbtn->scr_pos_y = gbtn->pos_y = max(0, min(y, (int)MyScreenHeight - h));
    gbtn->width = w;
    gbtn->height = h;
}

static void wb_role_menu_click(struct GuiButton *gbtn)
{
    (void)gbtn;
    wb_role_take_click();
}

static void wb_role_menu_draw(struct GuiButton *gbtn)
{
    const int e = wb_row_entry(wb_role_open);
    if ((e < 0) || ((gbtn->flags & LbBtnF_Enabled) == 0) || (gbtn->width <= 0) || world_side_hud_modern())
        return;
    const int u = wbc_unit();
    const int x = gbtn->scr_pos_x, y = gbtn->scr_pos_y, w = gbtn->width, h = gbtn->height;
    wb_stone_box(x, y, w, h, colours[4][3][2], true);                    /* (as the tooltip: solid stone ...) */
    draw_round_slab64k(x, y, u * 16, w, h, ROUNDSLAB64K_DARK); /* (... in the game's message frame) */
    const int eh = (h - 2 * wb_dd_pad) / (WBR_COUNT - 1);
    const int hot = wb_role_entry_under_mouse();
    for (int i = 0; i < WBR_COUNT - 1; i++)
    {
        const int role = WBR_Close + i, ey = y + wb_dd_pad + i * eh;
        if ((role == WBR_Tank) && wb_tank_full(e))
        {
            const int a = max(eh - 4 * u, 1), px = eh * 5 / 12;
            wb_role_icon_classic(x + 6 * u, ey + 2 * u, a, role);
            const int tx = x + 6 * u + a + 4 * u, tw = max(x + w - 6 * u - tx, 1);
            char fit[48];
            wb_text(tx, wb_text_y(ey, eh, px), tw, px, 0, wb_fit(world_text("Tank (1 per 10)"), tw, px, fit, sizeof(fit)));
            continue; /* (full: 1 Tank a 10 creatures) */
        }
        if ((i == hot) || (role == wb_list_role[e]))
            wb_stone_box(x + 4 * u, ey + u, w - 8 * u, eh - 2 * u, (i == hot) ? colours[15][12][3] : colours[9][6][2], i != hot);
        const int a = max(eh - 4 * u, 1), px = eh * 5 / 12;
        wb_role_icon_classic(x + 6 * u, ey + 2 * u, a, role);
        const int tx = x + 6 * u + a + 4 * u, tw = max(x + w - 6 * u - tx, 1);
        char fit[32];
        wb_text(tx, wb_text_y(ey, eh, px), tw, px, 0, wb_fit(world_text(world_boss_role_name(role)), tw, px, fit, sizeof(fit)));
    }
}

/* The tooltip of the creature the mouse is over: its stats on one page, its vices on the other; the mouse wheel turns
   the page. Drawn by the menu's last button, so it lies over the rows. */
#define WB_TIP_PAGES 2
#define WB_TIP_WAIT_MS 2000  /* the mouse stays this long over a creature before its tooltip opens */
static int wb_tip_row = -1;  /* the row the page belongs to (a new row starts at the first page) */
static int wb_tip_page = 0;
static TbClockMSec wb_tip_since;     /* when the mouse came over that row */
static TbBool wb_tip_forced = false; /* the test switch KFX_WORLD_BOSSTIP: no waiting */

/** The row whose tooltip is on the screen now (-1: none): the one the mouse has been over for WB_TIP_WAIT_MS. */
static int wb_tip_shown_row(void)
{
    if (wb_tip_forced)
        return wb_hover_row;
    if ((wb_hover_row < 0) || (wb_hover_row != wb_tip_row) || (LbTimerClock() - wb_tip_since < WB_TIP_WAIT_MS))
        return -1;
    return wb_hover_row;
}

static void wb_tip_maintain(struct GuiButton *gbtn)
{
    (void)gbtn;
    static int tip_scroll = -1;
    if ((wb_hover_row != wb_tip_row) || (wb_scroll != tip_scroll))
    {
        /* another row under the mouse (or the list moved under it): its tooltip waits again */
        wb_tip_row = wb_hover_row;
        tip_scroll = wb_scroll;
        wb_tip_page = 0;
        wb_tip_since = LbTimerClock();
    }
    if (!wheel_scrolled_up && !wheel_scrolled_down)
        return;
    /* the wheel in the window: with a tooltip open it turns the tooltip's page, else it moves the list (never the
       camera's zoom) */
    if (wb_tip_shown_row() >= 0)
        wb_tip_page = (wb_tip_page + (wheel_scrolled_down ? 1 : WB_TIP_PAGES - 1)) % WB_TIP_PAGES;
    else
        wb_scroll_by(wheel_scrolled_down ? 1 : -1);
    wheel_scrolled_up = false;
    wheel_scrolled_down = false;
    clear_key_pressed(KC_MOUSEWHEEL_UP);
    clear_key_pressed(KC_MOUSEWHEEL_DOWN);
}

static void wbm_tip(char lines[][160], int n);

static void wb_tip_draw(struct GuiButton *gbtn)
{
    {
        /* test switch KFX_WORLD_BOSSTIP=row: that row counts as under the mouse, and the page turns every 40 turns
           (screenshots of both pages, with nobody at the mouse) */
        const char *v = getenv("KFX_WORLD_BOSSTIP");
        if (v != NULL)
        {
            wb_hover_row = atoi(v);
            wb_tip_row = wb_hover_row;
            wb_tip_page = (int)((game.play_gameturn / 40) % WB_TIP_PAGES);
            wb_tip_forced = true;
        }
    }
    const int e = wb_row_entry(wb_tip_shown_row());
    if ((e < 0) || (wb_role_open >= 0))
        return; /* (none while a role drop-down is open) */
    const struct Thing *thing = thing_get(wb_list_thing[e]);
    if (!thing_exists(thing) || (thing->class_id != TCls_Creature))
        return;
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    if (creature_control_invalid(cctrl))
        return;
    const int u = wbc_unit();
    const int px = 10 * u, line = 2 * px + 2 * u;
    /* the lines of this page */
    char lines[8][160];
    int n = 0;
    if (wb_tip_page == 0)
    {
        snprintf(lines[n++], sizeof(lines[0]), "%s", world_text("Stats"));
        snprintf(lines[n++], sizeof(lines[0]), world_text("Level %d"), (int)cctrl->exp_level + 1);
        snprintf(lines[n++], sizeof(lines[0]), "%s %ld / %ld", world_text("Health"), (long)thing->health, (long)cctrl->max_health);
        snprintf(lines[n++], sizeof(lines[0]), "%s %ld", world_text("Strength"), calculate_correct_creature_strength(thing));
        snprintf(lines[n++], sizeof(lines[0]), "%s %ld", world_text("Armour"), calculate_correct_creature_armour(thing));
        snprintf(lines[n++], sizeof(lines[0]), "%s %ld", world_text("Defence"), calculate_correct_creature_defense(thing));
        snprintf(lines[n++], sizeof(lines[0]), "%s %ld", world_text("Dexterity"), calculate_correct_creature_dexterity(thing));
        snprintf(lines[n++], sizeof(lines[0]), "%s %ld", world_text("Speed"), calculate_correct_creature_maxspeed(thing));
    } else
    {
        snprintf(lines[n++], sizeof(lines[0]), "%s", world_text("Vices"));
        const char *names[5], *does[5];
        const int v = world_misdeeds_vices_of(thing, names, does, 3);
        if (v < 0)
            snprintf(lines[n++], sizeof(lines[0]), "%s", world_text("Open its Rap Sheet to see them"));
        else if (v == 0)
            snprintf(lines[n++], sizeof(lines[0]), "%s", world_text("None"));
        for (int i = 0; i < v; i++)
        {
            snprintf(lines[n++], sizeof(lines[0]), "%s", names[i]);
            snprintf(lines[n++], sizeof(lines[0]), "  %s", does[i]);
        }
    }
    (void)gbtn;
    if (world_side_hud_modern())
    {
        wbm_tip(lines, n); /* (the Molten look) */
        return;
    }
    /* the window: below the mouse cursor (clear of the pointer), kept on the screen */
    const int w = 200 * u, h = n * line + 2 * line + 10 * u;
    int x = (int)GetMouseX() - w / 4, y = (int)GetMouseY() + 22 * u;
    x = max(0, min(x, MyScreenWidth - w));
    if (y + h > MyScreenHeight)
        y = max((int)GetMouseY() - h - 6 * u, 0); /* no room below: above the cursor */
    wb_stone_box(x, y, w, h, colours[4][3][2], true);                    /* solid stone, darkened for the text ... */
    draw_round_slab64k(x, y, u * 16, w, h, ROUNDSLAB64K_DARK); /* ... in the game's own message frame */
    for (int i = 0; i < n; i++)
    {
        char fit[64];
        wb_text(x + 8 * u, y + 5 * u + i * line, w - 16 * u, px, (i == 0) ? 1 : 0, wb_fit(lines[i], w - 16 * u, px, fit, sizeof(fit)));
    }
    /* the pages: "<  1 / 2  >", and how to turn them */
    char pages[24];
    snprintf(pages, sizeof(pages), "<   %d / %d   >", wb_tip_page + 1, WB_TIP_PAGES);
    wb_text(x + 8 * u, y + h - 2 * line - 3 * u, w - 16 * u, px, 1, pages);
    wb_text(x + 8 * u, y + h - line - 3 * u, w - 16 * u, px * 4 / 5, 1, world_text("Mouse scroll to next page"));
}

static void wb_row_click(struct GuiButton *gbtn)
{
    if (!hh_try_local(HH_Warlord)) return;
    if (wb_role_take_click())
        return;
    const int e = wb_row_entry((int)gbtn->content.lval);
    if ((e < 0) || !wb_may_go(thing_get(wb_list_thing[e]), my_player_number))
        return;
    if (wb_i_am_ready() || wb_leaving)
        return; /* ready: the team is as it was sent (Ready again, and it can be changed) */
    if (wb_list_on[e])
        wb_list_on[e] = 0;
    else if (wb_ticked() < wb_team_limit())
    {
        wb_list_on[e] = 1; /* online five at most: a sixth is not ticked until one is unticked */
        if ((wb_list_role[e] == WBR_Tank) && (wb_ticked_tanks(e) >= world_boss_tank_limit(wb_ticked())))
        {
            wb_list_role[e] = WBR_Close; /* (the team's Tanks are full: the one just ticked gives it up, not another) */
            SYNCLOG("World boss: this player's %s (index %d) is Close Combat: the team's Tanks are full",
                thing_model_name(thing_get(wb_list_thing[e])), (int)wb_list_thing[e]);
        }
    }
    wb_tanks_fit();
}

static void wb_row_maintain(struct GuiButton *gbtn)
{
    if (wb_row_entry((int)gbtn->content.lval) >= 0)
        gbtn->flags |= LbBtnF_Enabled;
    else
        gbtn->flags &= ~LbBtnF_Enabled;
}

/** "Select best 5" ticks the five best creatures listed (the list has the best first) and unticks the others; with
 *  five ticked it reads "Select none" and unticks them all. In single player it is "Select all". */
static void wb_all_click(struct GuiButton *gbtn)
{
    if (!hh_try_local(HH_Warlord)) return;
    (void)gbtn;
    if (wb_role_take_click())
        return;
    if (wb_i_am_ready() || wb_leaving)
        return;
    const int ticked = wb_ticked(), limit = wb_team_limit();
    const TbBool none = ((ticked > 0) && (ticked >= min(limit, wb_list_n)));
    int n = 0;
    for (int k = 0; k < wb_list_n; k++)
    {
        wb_list_on[k] = (!none && (n < limit) && wb_may_go(thing_get(wb_list_thing[k]), my_player_number)) ? 1 : 0;
        n += wb_list_on[k] ? 1 : 0;
    }
    wb_tanks_fit();
}

/* This machine's join on its way to the server: three creatures a packet (world_boss_packet_join), one packet a turn */
static ThingIndex wb_queue[WB_TEAM_MAX];
static uint8_t wb_queue_role[WB_TEAM_MAX]; /* (and their roles, par3) */
static int wb_queue_n, wb_queue_pos, wb_queue_tries;

static void wb_send_join(void)
{
    wb_queue_n = 0;
    wb_role_open = -1;
    wb_tanks_fit();
    for (int k = 0; (k < wb_list_n) && (wb_queue_n < WB_TEAM_MAX); k++)
        if (wb_list_on[k] && (wb_list_thing[k] != 0))
        {
            wb_queue_role[wb_queue_n] = wb_list_role[k];
            wb_queue[wb_queue_n++] = wb_list_thing[k];
        }
    wb_queue_pos = 0;
    wb_queue_tries = 0;
    wb_sent = (wb_queue_n > 0);
    wb_sent_turn = game.play_gameturn;
    wb_leaving = false;
    SYNCLOG("World boss: this player is ready with %d creatures", wb_queue_n);
}

/** The next piece of this machine's join goes out with this turn's packet, when no other order is in it. When all of
 *  it has gone and the server still doesn't have this keeper as joined two seconds later (a piece was lost to another
 *  order of the same turn), it is sent again, twice at most; then the player may pick again. */
static void wb_pump_cmds(void);

static void wb_pump_join(void)
{
    const PlayerNumber me = my_player_number;
    if ((me < 0) || (me >= PLAYERS_MAX))
        return;
    wb_pump_cmds();
    if (wb_leaving)
    {
        /* not ready any more: the join is taken back (a piece with length 0), sent when no other order is in this
           turn's packet, and again if the server still has this keeper as ready two seconds later */
        if (game.world_boss_phase != WBP_Open)
        {
            wb_leaving = false; /* (too late: the fight has begun) */
            return;
        }
        if (!wb_leave_sent)
        {
            if (get_players_packet_action(get_my_player()) != PckA_None)
                return;
            /* (2026-12-12: Unready keeps the keeper in the Players list, not ready, with what is ticked) */
            set_players_packet_action(get_my_player(), PckA_WorldBossJoin, wb_lobby_word(),
                ((uint32_t)WBC_LOBBY << 16) | (0xFFu << 24), WB_KIND_BITS, 0);
            wb_leave_sent = true;
            wb_leave_turn = game.play_gameturn;
            return;
        }
        const long age = (long)(GameTurnDelta)(game.play_gameturn - wb_leave_turn);
        if (!game.world_boss_joined[me] && (age >= 6))
            wb_leaving = false;
        else if (age > 40)
        {
            if (wb_leave_tries++ < 2)
                wb_leave_sent = false;
            else
                wb_leaving = false;
        }
        return;
    }
    if (!wb_sent || (wb_queue_n == 0) || (game.world_boss_phase != WBP_Open))
        return;
    if (wb_queue_pos >= wb_queue_n)
    {
        if (game.world_boss_joined[me] || ((GameTurnDelta)(game.play_gameturn - wb_sent_turn) <= 40))
            return;
        if (wb_queue_tries >= 2)
        {
            SYNCLOG("World boss: this player's join was not taken: it may pick again");
            wb_sent = false;
            wb_queue_n = 0;
            return;
        }
        wb_queue_tries++;
        wb_queue_pos = 0;
        SYNCLOG("World boss: this player's join is sent again");
    }
    if (get_players_packet_action(get_my_player()) != PckA_None)
        return;
    const int at = wb_queue_pos;
    ThingIndex t[3] = {0, 0, 0};
    uint16_t roles = WB_KIND_BITS;
    for (int k = 0; (k < 3) && (at + k < wb_queue_n); k++)
    {
        t[k] = wb_queue[at + k];
        roles |= (uint16_t)((wb_queue_role[at + k] & 7) << (3 * k));
    }
    const uint32_t par1 = (uint32_t)t[0] | ((uint32_t)t[1] << 16);
    const uint32_t par2 = (uint32_t)t[2] | ((uint32_t)at << 16) | ((uint32_t)wb_queue_n << 24);
    set_players_packet_action(get_my_player(), PckA_WorldBossJoin, par1, par2, roles, 0);
    wb_queue_pos = min(at + 3, wb_queue_n);
    wb_sent_turn = game.play_gameturn;
}

/** Ready (the user, 2026-11-14: "replace the Join button for a 'Ready', that also stays highlighted when clicked.
 *  Clicking again cancels being Ready'd."): the team that is ticked goes to the server and this keeper is ready; the
 *  window stays, with the button lit. Clicked again, the keeper is not ready any more. The fight begins when the
 *  last keeper the event counts on is ready (or three minutes after the first was). */
static void wb_fight_click(struct GuiButton *gbtn)
{
    if (!hh_try_local(HH_Warlord)) return;
    (void)gbtn;
    if (wb_role_take_click())
        return; /* (the list lay over the button, or the click closed it) */
    if ((game.world_boss_phase != WBP_Open) || wb_leaving)
        return;
    if (wb_i_am_ready())
    {
        wb_leaving = true;
        wb_leave_sent = false;
        wb_leave_tries = 0;
        wb_leave_turn = game.play_gameturn;
        wb_sent = false; /* (no more pieces of the join go out) */
        SYNCLOG("World boss: this player is not ready any more");
        return;
    }
    if (wb_ticked() < wb_need())
        return; /* (fewer than five ticked: Ready does nothing; 2026-12-12) */
    wb_send_join();
}

static void wb_cancel_click(struct GuiButton *gbtn)
{
    (void)gbtn;
    if (wb_role_take_click())
        return; /* (the list lay over the button, or the click closed it) */
    turn_off_menu(GMnu_WORLD_BOSS_PICK);
}

static void wb_join_click(struct GuiButton *gbtn)
{
    if (gbtn != NULL)
    {
        if (GetMouseX() < wb_strip_box[0]+wb_strip_box[4])
        {
            wb_drawer = !wb_drawer;
            wb_slide_time = LbTimerClock();
            return;
        }
        const int row = (GetMouseY()-wb_strip_box[1])*wb_rows/max(1,wb_strip_box[3]);
        if (!wb_drawer || !wb_can_select(row))
            return;
        wb_selected = row;
        wb_drawer = false;
    }
    if (!wb_can_select(wb_selected))
        return;
    wb_tapped_event = (long)game.world_boss_number; /* the sparkle stops */
    if (menu_is_active(GMnu_WORLD_BOSS_PICK))
    {
        turn_off_menu(GMnu_WORLD_BOSS_PICK); /* (the button opens the window and shuts it) */
        return;
    }
    wb_fill_rows();
    if (wb_i_am_ready())
    {
        /* a keeper who is ready sees the team it sent */
        for (int k = 0; k < wb_list_n; k++)
            for (int q = 0; q < wb_queue_n; q++)
                if (wb_queue[q] == wb_list_thing[k])
                {
                    wb_list_on[k] = 1;
                    wb_list_role[k] = wb_queue_role[q]; /* (and the roles it gave them) */
                }
    }
    turn_on_menu(GMnu_WORLD_BOSS_PICK);
}

/** The strip's button: laid over the timer strip (drawn by world_boss_draw under the day/night dial). */
static void wb_strip_maintain(struct GuiButton *gbtn)
{
    struct GuiMenu *gmnu = get_active_menu(gbtn->gmenu_idx);
    if (wb_strip_box[2] > 0)
    {
        /* both of the button's places: where it is drawn (scr_pos) and where the mouse is tested against it (pos).
           Only the first was set, so the click area stayed where the menu was made, off the screen, and no mouse
           could click the strip (the tests clicked it by calling its handler). */
        gbtn->scr_pos_x = wb_strip_box[0];
        gbtn->scr_pos_y = wb_strip_box[1];
        gbtn->pos_x = wb_strip_box[0];
        gbtn->pos_y = wb_strip_box[1];
        gbtn->width = wb_strip_box[2];
        gbtn->height = wb_strip_box[3];
        gbtn->flags |= LbBtnF_Visible | LbBtnF_Enabled;
        if (gmnu != NULL)
        {
            gmnu->pos_x = wb_strip_box[0];
            gmnu->pos_y = wb_strip_box[1];
            gmnu->width = wb_strip_box[2];
            gmnu->height = wb_strip_box[3];
        }
    } else
    {
        gbtn->scr_pos_x = -4000;
        gbtn->pos_x = -4000;
        gbtn->flags &= ~(LbBtnF_Visible | LbBtnF_Enabled);
    }
    {
        /* test switch KFX_WORLD_BOSSCLICK=1: once for each event, says whether a mouse at the strip's middle is over
           its button (the test the game's input makes), since an unattended run has no mouse to click with */
        static int on = -1;
        static long said = -1;
        if (on < 0)
            on = (getenv("KFX_WORLD_BOSSCLICK") != NULL) ? 1 : 0;
        if (on && (wb_strip_box[2] > 0) && (said != (long)game.world_boss_number))
        {
            said = (long)game.world_boss_number;
            SYNCLOG("World boss test: the strip is at (%d,%d), %d x %d; a mouse at its middle is over its button: %d",
                wb_strip_box[0], wb_strip_box[1], wb_strip_box[2], wb_strip_box[3], (int)check_if_pos_is_over_button(gbtn,
                wb_strip_box[0] + wb_strip_box[2] / 2, wb_strip_box[1] + wb_strip_box[3] / 2));
        }
    }
}

static void wb_strip_button(struct GuiButton *gbtn)
{
    (void)gbtn; /* (nothing: the strip itself is drawn with the dial) */
}

/******************************************************************************/
/* The join window in the Molten look (the modern window style; the user, 2026-11-29: "the UI needs the Molten design"):
   dark glass, the title in the book face, each creature a card with its own icon (the Creature Menu's picture, cut off
   its frame), its name and its level, ticked ones lit in molten red with a gold edge, the launcher's buttons. It lays
   itself out and sets its own scale as the creature window does (the middle of the view beside the side panel, a unit
   no larger than the screen's height / 720 times UI_SCALE, smaller when the screen is), and moves the game's buttons
   onto its cards: their clicks, the wheel and the tooltip's wait stay the game's, as in the classic window, which the
   classic window style keeps. */
#define WBM_W 500.0f /* the creatures' side (400 before the role chips: 2026-11-30) ... */
#define WBM_PL_W 372.0f /* ... and the Players list right of it (2026-12-12) */
#define WBM_TW (WBM_W + WBM_PL_W)
#define WBM_PL_X (WBM_W - 4.0f)          /* the list's left edge */
#define WBM_PL_IW (WBM_PL_W - WBM_PAD + 4.0f) /* and its width */
#define WBM_PL_HEAD_Y 98.0f
#define WBM_PL_ROW_Y 130.0f
#define WBM_PL_PITCH 42.0f
#define WBM_PL_ROW_H 36.0f
#define WBM_H 462.0f
#define WBM_PAD 22.0f
#define WBM_LIST_Y 98.0f
#define WBM_PITCH 34.0f
#define WBM_ROW_H 30.0f
#define WBM_BAR_W 12.0f
#define WBM_BTNS 121 /* (the buttons' numbers: the rows 0-7, the others 100-108, the role chips 110-117, the drop-down 120) */
#define WBM_LEVEL_W 70.0f  /* a row: the level's column at its right ... */
#define WBM_CHIP_W 162.0f  /* ... the role chip left of it ("Ranged Combat" whole) */
#define WBM_MENU_W 168.0f  /* the drop-down: its width, */
#define WBM_ENTRY_H 28.0f  /* an entry's height */
#define WBM_MENU_PAD 6.0f  /* and its edge above the first entry and below the last */

struct WbmRect { float x, y, w, h; };
static struct UmHost wbm_host, wbm_tip_host;
static float wbm_u = 1.0f;
static int wbm_x, wbm_y; /* the window's top left on the screen */

/** Where a button of the window is (design units from the window's top left); false: it has no place (the tooltip's). */
static TbBool wbm_rect(int what, struct WbmRect *r)
{
    const float list_w = WBM_W - 2.0f * WBM_PAD - WBM_BAR_W - 6.0f;
    if ((what >= 0) && (what < WB_ROWS))
    {
        *r = (struct WbmRect){WBM_PAD, WBM_LIST_Y + WBM_PITCH * (float)what, list_w, WBM_ROW_H};
        return true;
    }
    if ((what >= WB_CHIP_LVAL) && (what < WB_CHIP_LVAL + WB_ROWS))
    {
        *r = (struct WbmRect){WBM_PAD + list_w - WBM_LEVEL_W - WBM_CHIP_W, WBM_LIST_Y + WBM_PITCH * (float)(what - WB_CHIP_LVAL) + 4.0f,
            WBM_CHIP_W, WBM_ROW_H - 8.0f};
        return true;
    }
    if (what == WB_MENU_LVAL)
    {
        struct WbmRect chip;
        if ((wb_role_open < 0) || !wbm_rect(WB_CHIP_LVAL + wb_role_open, &chip))
            return false;
        const float h = WBM_ENTRY_H * (float)(WBR_COUNT - 1) + 2.0f * WBM_MENU_PAD;
        *r = (struct WbmRect){chip.x + chip.w - WBM_MENU_W, wb_role_menu_below(wb_role_open) ? chip.y + chip.h + 4.0f : chip.y - h - 4.0f,
            WBM_MENU_W, h};
        return true;
    }
    switch (what)
    {
    case 103: *r = (struct WbmRect){WBM_PAD, 14.0f, WBM_TW - 2.0f * WBM_PAD, 34.0f}; return true;
    case 107: *r = (struct WbmRect){WBM_PAD, 62.0f, 210.0f, 28.0f}; return true;
    case 105: *r = (struct WbmRect){WBM_W - WBM_PAD - 130.0f, 62.0f, 130.0f, 28.0f}; return true;
    case 106: *r = (struct WbmRect){WBM_W - WBM_PAD - WBM_BAR_W, WBM_LIST_Y, WBM_BAR_W, WBM_PITCH * WB_ROWS - (WBM_PITCH - WBM_ROW_H)};
        return true;
    case 108: *r = (struct WbmRect){WBM_PAD, 374.0f, WBM_W - 2.0f * WBM_PAD, 24.0f}; return true;
    case 100: *r = (struct WbmRect){WBM_W * 0.5f - 10.0f - 150.0f, 406.0f, 150.0f, 38.0f}; return true;
    case 101: *r = (struct WbmRect){WBM_W * 0.5f + 10.0f, 406.0f, 150.0f, 38.0f}; return true;
    default: return false;
    }
}

/** The window's scale and place, and the game's buttons moved onto its cards (both their places: drawn and clicked). */
static void wbm_place(struct GuiMenu *gmnu, struct GuiButton **btn)
{
    const int vx0 = max((int)ui_safe_left, engine_window_reserved_left()), vy0 = ui_safe_top;
    const int vw = max(64, ui_safe_right_edge() - vx0), vh = max(64, ui_safe_bottom_edge() - vy0);
    float u = min((float)vw * 0.94f / WBM_TW, (float)vh * 0.94f / WBM_H);
#ifndef __ANDROID__
    u = min(u, (float)MyScreenHeight / 720.0f * (float)ui_scale_percent / 100.0f);
#endif
    wbm_u = max(0.45f, u);
    const int pw = (int)(WBM_TW * wbm_u + 0.5f), ph = (int)(WBM_H * wbm_u + 0.5f);
    wbm_x = max(0, min(vx0 + (vw - pw) / 2, (int)MyScreenWidth - pw));
    wbm_y = max(0, min(vy0 + (vh - ph) / 2, (int)MyScreenHeight - ph));
    gmnu->pos_x = wbm_x;
    gmnu->pos_y = wbm_y;
    gmnu->width = pw;
    gmnu->height = ph;
    memset(btn, 0, sizeof(struct GuiButton *) * WBM_BTNS);
    for (int i = 0; i < ACTIVE_BUTTONS_COUNT; i++)
    {
        struct GuiButton *gbtn = &active_buttons[i];
        if (((gbtn->flags & LbBtnF_Active) == 0) || (gbtn->gmenu_idx != gmnu->number))
            continue;
        const int what = (int)gbtn->content.lval;
        struct WbmRect r;
        if ((what < 0) || (what >= WBM_BTNS) || !wbm_rect(what, &r))
            continue;
        btn[what] = gbtn;
        gbtn->scr_pos_x = wbm_x + (int)(r.x * wbm_u + 0.5f);
        gbtn->scr_pos_y = wbm_y + (int)(r.y * wbm_u + 0.5f);
        gbtn->pos_x = gbtn->scr_pos_x;
        gbtn->pos_y = gbtn->scr_pos_y;
        gbtn->width = max(1, (int)(r.w * wbm_u + 0.5f));
        gbtn->height = max(1, (int)(r.h * wbm_u + 0.5f));
    }
    wb_dd_pad = (int)(WBM_MENU_PAD * wbm_u + 0.5f); /* (the drop-down's edge, for the entry under the mouse) */
}

static TbBool wbm_hot(const struct GuiButton *gbtn)
{
    return (gbtn != NULL) && ((gbtn->flags & LbBtnF_MouseOver) != 0);
}

/** A text cut to a width at a size: whole when it fits, else its start and "...". */
static const char *wbm_fit(const char *text, int font, float px, float w, char *buf, size_t size)
{
    if (ui_text_width(font, px, 0.0f, text) <= w)
        return text;
    if (size < 4)
        return "";
    size_t len = min(strlen(text), size - 4);
    memcpy(buf, text, len);
    for (;;)
    {
        while (len && ((unsigned char)text[len] & 0xc0) == 0x80)
            --len;
        memcpy(buf + len, "...", 4);
        if (!len || ui_text_width(font, px, 0.0f, buf) <= w)
            break;
        --len;
    }
    return buf;
}

/** A small triangle in (x, y, s x s), pointing up or down: the list bar's ends. */
static void wbm_arrow(struct UiCanvas *c, float x, float y, float s, TbBool up, UiColour col)
{
    const float h = s * 0.42f, w = s * 0.62f, cx = x + s * 0.5f, cy = y + s * 0.5f;
    const float xy[6] = {cx - w * 0.5f, up ? cy + h * 0.5f : cy - h * 0.5f, cx + w * 0.5f, up ? cy + h * 0.5f : cy - h * 0.5f,
        cx, up ? cy - h * 0.5f : cy + h * 0.5f};
    const int counts[1] = {3};
    ui_fill_path(c, xy, counts, 1, col);
}

/** A keeper's name for the Players list. */
static const char *wbm_player_name(PlayerNumber p)
{
    static char buf[PLAYERS_MAX][32];
    const struct PlayerInfo *player = get_player(p);
    if (!player_invalid(player) && (player->player_name[0] != 0))
        return player->player_name;
    snprintf(buf[p], sizeof(buf[p]), world_text("Keeper %d"), (int)p + 1);
    return buf[p];
}

/** The Players list's columns (design units from the list's left edge): the name, the creatures, the five roles, Ready. */
static const float wbm_pl_col[9] = {0.0f, 124.0f, 166.0f, 196.0f, 226.0f, 256.0f, 286.0f, 316.0f, WBM_PL_IW};
static const int wbm_pl_role[5] = {WBR_Tank, WBR_Close, WBR_Ranged, WBR_Support, WBR_Healer};

/* where the Players list was drawn this frame: the screen point of the window's design origin and its scale (the Molten
   window's, or the classic window's panel beside it) */
static float wb_pl_sx, wb_pl_sy, wb_pl_u = 1.0f;
/* Give the full Ready label space in the wider Classic font. */
static const float wbc_pl_col[9] = {0, 98, 140, 170, 200, 230, 260, 290, WBM_PL_IW};
static const char *const wb_pl_heads[8] = {"Player", "Creatures selected", "Tanks", "Close Combat", "Ranged Combat", "Support",
    "Healers", "Ready"};

/** The header column under the mouse (-1: none): 0 the name, 1 the creatures, 2-6 the roles, 7 Ready. */
static int wbm_pl_head_hot(void)
{
    if (!menu_is_active(GMnu_WORLD_BOSS_PICK) || (wb_pl_u <= 0.0f))
        return -1;
    const float mx = ((float)GetMouseX() - wb_pl_sx) / wb_pl_u, my = ((float)GetMouseY() - wb_pl_sy) / wb_pl_u;
    if ((my < WBM_PL_HEAD_Y) || (my >= WBM_PL_HEAD_Y + 26.0f))
        return -1;
    const float *columns = world_side_hud_modern() ? wbm_pl_col : wbc_pl_col;
    for (int k = 0; k < 8; k++)
        if ((mx >= WBM_PL_X + columns[k]) && (mx < WBM_PL_X + columns[k + 1]))
            return k;
    return -1;
}

/** A tick in (x, y, s x s). */
static void wbm_tick(struct UiCanvas *c, float x, float y, float s, UiColour col)
{
    const float xy[12] = {x + s * 0.16f, y + s * 0.52f, x + s * 0.30f, y + s * 0.38f, x + s * 0.42f, y + s * 0.52f,
        x + s * 0.74f, y + s * 0.16f, x + s * 0.88f, y + s * 0.30f, x + s * 0.42f, y + s * 0.80f};
    const int counts[1] = {6};
    ui_fill_path(c, xy, counts, 1, col);
}

/** The Players list (2026-12-12: "the Player name that joined, the amount of creatures they have selected, the amount of
 *  Tanks, Close Combat, Ranged Combat, Support and Healers ... a 'Ready' column that contains a checkbox"): from the game
 *  state, so every machine shows the same. */
static void wbm_paint_players(struct UiCanvas *c, const struct UmStyle *st, float ox, float oy, float u, TbBool flat, int hot)
{
    #define PX(v) (ox + (WBM_PL_X + (v)) * u)
    #define PY(v) (oy + (v) * u)
    #define PS(v) ((v) * u)
    char text[48];
    int n = 0;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
        n += ((game.world_boss_lobby[p] != 0) || (game.world_boss_joined[p] != 0)) ? 1 : 0;
    snprintf(text, sizeof(text), world_text("Players %d of %d"), n, WB_PLAYERS_LIMIT);
    ui_text_box(c, UiF_Body, PS(14.0f), PX(2.0f), PY(62.0f), PS(WBM_PL_IW), PS(28.0f), 0, UM_SOFT, 0.0f, !flat, text);
    um_well(c, st, PX(0.0f), PY(WBM_PL_HEAD_Y), PX(WBM_PL_IW), PY(WBM_PL_ROW_Y + WBM_PL_PITCH * (float)WB_PLAYERS_LIMIT), PS(8.0f));
    /* the header: words, the roles' icons */
    const float hy = PY(WBM_PL_HEAD_Y), hh = PS(26.0f);
    ui_text_box(c, UiF_Body, PS(12.5f), PX(wbm_pl_col[0] + 10.0f), hy, PS(wbm_pl_col[1] - wbm_pl_col[0] - 10.0f), hh, 0,
        (hot == 0) ? UM_GOLD_HI : UM_GOLD, 0.0f, !flat, world_text("Player"));
    ui_text_box(c, UiF_Body, PS(12.5f), PX(wbm_pl_col[1]), hy, PS(wbm_pl_col[2] - wbm_pl_col[1]), hh, 1,
        (hot == 1) ? UM_GOLD_HI : UM_GOLD, 0.0f, !flat, world_text("Sel."));
    for (int k = 0; k < 5; k++)
    {
        const long spr = world_boss_role_icon(wbm_pl_role[k]);
        const float ia = PS(20.0f), cx = PX((wbm_pl_col[2 + k] + wbm_pl_col[3 + k]) * 0.5f);
        if (spr > 0)
            um_icon_draw(c, spr, cx - ia * 0.5f, hy + (hh - ia) * 0.5f, cx + ia * 0.5f, hy + (hh + ia) * 0.5f, 1.0f, (hot == 2 + k) ? 1.0f : 0.8f);
    }
    ui_text_box(c, UiF_Body, PS(12.5f), PX(wbm_pl_col[7]), hy, PS(wbm_pl_col[8] - wbm_pl_col[7]), hh, 1,
        (hot == 7) ? UM_GOLD_HI : UM_GOLD, 0.0f, !flat, world_text("Ready"));
    um_rule(c, st, PX(6.0f), PY(WBM_PL_HEAD_Y + 28.0f), PX(WBM_PL_IW - 6.0f));
    /* a row a keeper */
    int row = 0;
    for (PlayerNumber p = 0; (p < PLAYERS_MAX) && (row < WB_PLAYERS_LIMIT); p++)
    {
        if ((game.world_boss_lobby[p] == 0) && (game.world_boss_joined[p] == 0))
            continue;
        const float y0 = PY(WBM_PL_ROW_Y + WBM_PL_PITCH * (float)row), y1 = y0 + PS(WBM_PL_ROW_H);
        const TbBool me = (p == my_player_number), ready = (game.world_boss_joined[p] != 0);
        if (me)
            ui_fill_rrect(c, PX(4.0f), y0, PX(WBM_PL_IW - 4.0f), y1, flat ? 0.0f : PS(7.0f), UIC(255, 226, 196, 26),
                UIC(255, 226, 196, 12), false);
        char fit[40];
        const float nw = PS(wbm_pl_col[1] - wbm_pl_col[0] - 14.0f);
        ui_text_box(c, UiF_Body, PS(14.0f), PX(wbm_pl_col[0] + 10.0f), y0, nw, y1 - y0, 0, me ? UM_GOLD_HI : UM_BRIGHT, 0.0f, !flat,
            wbm_fit(wbm_player_name(p), UiF_Body, PS(14.0f), nw, fit, sizeof(fit)));
        snprintf(text, sizeof(text), "%d", (int)game.world_boss_lobby[p]);
        ui_text_box(c, UiF_Num, PS(14.0f), PX(wbm_pl_col[1]), y0, PS(wbm_pl_col[2] - wbm_pl_col[1]), y1 - y0, 1, UM_LIGHT, 0.0f, !flat, text);
        for (int k = 0; k < 5; k++)
        {
            const int v = game.world_boss_lobby_roles[p][wbm_pl_role[k]];
            snprintf(text, sizeof(text), "%d", v);
            ui_text_box(c, UiF_Num, PS(14.0f), PX(wbm_pl_col[2 + k]), y0, PS(wbm_pl_col[3 + k] - wbm_pl_col[2 + k]), y1 - y0, 1,
                (v > 0) ? UM_LIGHT : UM_DIM, 0.0f, !flat, text);
        }
        /* the checkbox */
        const float bs = PS(20.0f), bx = PX((wbm_pl_col[7] + wbm_pl_col[8]) * 0.5f) - bs * 0.5f, by = y0 + ((y1 - y0) - bs) * 0.5f;
        if (ready)
        {
            if (!flat)
                ui_glow_rrect(c, bx, by, bx + bs, by + bs, PS(4.0f), PS(6.0f), UIC(255, 90, 30, 60));
            ui_fill_rrect(c, bx, by, bx + bs, by + bs, flat ? 0.0f : PS(4.0f), UIC(150, 44, 20, 230), UIC(80, 18, 10, 240), false);
            ui_stroke_rrect(c, bx, by, bx + bs, by + bs, flat ? 0.0f : PS(4.0f), max(1.0f, PS(1.5f)), UM_GOLD_HI);
            wbm_tick(c, bx + PS(1.0f), by + PS(1.0f), bs - PS(2.0f), UM_GOLD_HI);
        } else
        {
            ui_fill_rrect(c, bx, by, bx + bs, by + bs, flat ? 0.0f : PS(4.0f), UIC(20, 13, 10, 230), UIC(12, 8, 6, 230), false);
            ui_stroke_rrect(c, bx, by, bx + bs, by + bs, flat ? 0.0f : PS(4.0f), 1.0f, UIC(170, 130, 80, 170));
        }
        row++;
    }
    if (row == 0)
        ui_text_box(c, UiF_Body, PS(13.0f), PX(10.0f), PY(WBM_PL_ROW_Y), PS(WBM_PL_IW - 20.0f), PS(WBM_PL_ROW_H), 1, UM_DIM, 0.0f, !flat,
            world_text("Tick creatures to join the list"));
    #undef PX
    #undef PY
    #undef PS
}

#include "world_boss_difficulty.inc"

static void wbm_paint(struct GuiMenu *gmnu)
{
    struct GuiButton *btn[WBM_BTNS];
    wbm_place(gmnu, btn);
    /* the row under the mouse (the tooltip waits on it, wb_tip_maintain) */
    wb_hover_row = -1;
    const TbBool in_menu = wb_role_mouse_in_menu(); /* (the open drop-down lies over the rows: none is under the mouse) */
    for (int r = 0; r < WB_ROWS; r++)
        if (wbm_hot(btn[r]) && (wb_row_entry(r) >= 0) && !in_menu)
            wb_hover_row = r;
    const int menu_hot = wb_role_entry_under_mouse();
    const float u = wbm_u;
    const TbBool flat = um_host_flat();
    const struct UmStyle stv = {u, flat};
    const struct UmStyle *st = &stv;
    const int m = flat ? 0 : (int)ceilf(um_window_margin(st) * 0.6f);
    const int pw = gmnu->width, ph = gmnu->height;
    #define WX(v) ((float)m + (v) * u)
    #define WS(v) ((v) * u)
    const int ticked = wb_ticked(), limit = wb_team_limit(), need = wb_need();
    const TbBool ready = wb_i_am_ready();
    const TbBool dull_ready = !hh_local_allows(HH_Warlord) || (!ready && ((ticked < need) || wb_leaving));
    const TbBool dull_select = !hh_local_allows(HH_Warlord) || (wb_list_n == 0) || ready || wb_leaving;
    char count[112], ready_text[160];
    if (wb_list_n == 0)
        snprintf(count, sizeof(count), "%s", world_text("No creatures to send"));
    else
        snprintf(count, sizeof(count), world_text("%d of %d selected"), ticked, min(limit, wb_list_n));
    const char *select_text = ((ticked > 0) && (ticked >= min(limit, wb_list_n))) ? world_text("Select none") :
        (limit >= WB_TEAM_MAX) ? world_text("Select all") : wb_select_best_text();
    const int nready = wb_joined_count(), nlist = wb_list_count();
    if (game.world_boss_go != 0)
        snprintf(ready_text, sizeof(ready_text), world_text("Starting in %d"), wb_go_seconds());
    else if (ready)
        snprintf(ready_text, sizeof(ready_text), "%s", world_text("Ready: waiting for the other players"));
    else if ((ticked < need) && (wb_list_n > 0))
        snprintf(ready_text, sizeof(ready_text), world_text("Select %d creatures, then Ready"), need);
    else
        snprintf(ready_text, sizeof(ready_text), world_text("Players ready: %d of %d"), nready, max(nlist, 1));
    /* the Players list's header under the mouse (its tooltip names the column) */
    wb_pl_sx = (float)wbm_x;
    wb_pl_sy = (float)wbm_y;
    wb_pl_u = u;
    const int pl_hot = wbm_pl_head_hot();
    const struct WbDifficulty rating = wb_difficulty(true);
    /* all that the window shows, for its key */
    char key[1200];
    int kn = snprintf(key, sizeof(key), "%d %.4f %d %d|%s|%s|%s|%d%d%d%d%d%d%d %d %d|", wb_selected, (double)u, pw, ph, count, select_text, ready_text,
        (int)ready, (int)dull_ready, (int)dull_select, (int)wbm_hot(btn[100]), (int)wbm_hot(btn[101]), (int)wbm_hot(btn[105]),
        (int)wbm_hot(btn[106]), wb_scroll, wb_list_n);
    for (int r = 0; (r < WB_ROWS) && (kn > 0) && (kn < (int)sizeof(key) - 64); r++)
    {
        const int e = wb_row_entry(r);
        if (e < 0)
            break;
        const struct Thing *thing = thing_get(wb_list_thing[e]);
        const TbBool here = wb_may_go(thing, my_player_number);
        const char *given = here ? world_misdeeds_shown_name(thing) : NULL;
        kn += snprintf(key + kn, sizeof(key) - (size_t)kn, "%d:%d%d%d%d:%x:%d%d;", (int)wb_list_thing[e], (int)wb_list_on[e], (int)here,
            (int)(wbm_hot(btn[r]) && !in_menu), (int)wb_list_level[e], (unsigned)um_hash("%s", (given != NULL) ? given : ""),
            (int)wb_list_role[e], (int)(wbm_hot(btn[WB_CHIP_LVAL + r]) && !in_menu));
    }
    if ((kn > 0) && (kn < (int)sizeof(key) - 24))
        kn += snprintf(key + kn, sizeof(key) - (size_t)kn, "|%d %d", wb_role_open, menu_hot);
    for (PlayerNumber p = 0; (p < PLAYERS_MAX) && (kn > 0) && (kn < (int)sizeof(key) - 48); p++)
        if ((game.world_boss_lobby[p] != 0) || (game.world_boss_joined[p] != 0))
            kn += snprintf(key + kn, sizeof(key) - (size_t)kn, "|%d:%d:%d%d%d%d%d:%d:%x", (int)p, (int)game.world_boss_lobby[p],
                (int)game.world_boss_lobby_roles[p][WBR_Close], (int)game.world_boss_lobby_roles[p][WBR_Ranged],
                (int)game.world_boss_lobby_roles[p][WBR_Tank], (int)game.world_boss_lobby_roles[p][WBR_Support],
                (int)game.world_boss_lobby_roles[p][WBR_Healer], (int)game.world_boss_joined[p], (unsigned)um_hash("%s", wbm_player_name(p)));
    if ((kn > 0) && (kn < (int)sizeof(key) - 16))
        kn += snprintf(key + kn, sizeof(key) - (size_t)kn, "|h%d", pl_hot);
    if (kn > 0 && kn < (int)sizeof(key)-80)
        snprintf(key+kn,sizeof(key)-(size_t)kn,"|%d %s",rating.mark,rating.detail);
    wbm_host.name = "boss_window";
    wbm_host.slot = UmSl_BossWindow;
    if (um_host_begin(&wbm_host, pw + 2 * m, ph + 2 * m, key))
    {
        const unsigned long t0 = (unsigned long)LbTimerClock();
        struct UiCanvas *c = &wbm_host.canvas;
        struct WbmRect r;
        char bkey[64];
        snprintf(bkey, sizeof(bkey), "%.4f %d %d", (double)u, pw, ph);
        if (um_host_base_begin(&wbm_host, bkey))
        {
            /* the glass, the title and the rule under it: they change with the window's size only */
            struct UiCanvas *b = &wbm_host.base;
            ui_canvas_clear(b);
            um_window(b, st, (float)m, (float)m, (float)(m + pw), (float)(m + ph));
            wbm_rect(103, &r);
            ui_text_box(b, UiF_Head, WS(22.0f), WX(r.x), WX(r.y), WS(r.w), WS(r.h), 1, UM_GOLD_HI, WS(0.8f), !flat, wb_title);
            um_rule(b, st, WX(WBM_PAD), WX(54.0f), WX(WBM_TW - WBM_PAD));
        }
        um_host_base_down(&wbm_host);
        /* how many are ticked, and "Select best 5" (single player: "Select all") */
        wbm_rect(107, &r);
        ui_text_box(c, UiF_Body, WS(14.0f), WX(r.x + 2.0f), WX(r.y), WS(r.w), WS(r.h), 0, UM_SOFT, 0.0f, !flat, count);
        wbm_rect(105, &r);
        um_button(c, st, WX(r.x), WX(r.y), WX(r.x + r.w), WX(r.y + r.h), UmB_Normal,
            dull_select ? UmS_Off : wbm_hot(btn[105]) ? UmS_Hot : UmS_Normal, WS(13.0f), select_text);
        /* the rows */
        for (int row = 0; row < WB_ROWS; row++)
        {
            const int e = wb_row_entry(row);
            if ((e < 0) || !wbm_rect(row, &r))
                continue;
            const struct Thing *thing = thing_get(wb_list_thing[e]);
            const TbBool here = wb_may_go(thing, my_player_number);
            const TbBool on = here && (wb_list_on[e] != 0), hot = here && wbm_hot(btn[row]) && !in_menu;
            const float x0 = WX(r.x), y0 = WX(r.y), x1 = WX(r.x + r.w), y1 = WX(r.y + r.h);
            const float rr = flat ? 0.0f : WS(9.0f);
            if (on)
            {
                if (!flat)
                    ui_glow_rrect(c, x0, y0, x1, y1, rr, WS(8.0f), UIC(255, 90, 30, 50));
                ui_fill_rrect(c, x0, y0, x1, y1, rr, flat ? UIC(120, 30, 14, 255) : UIC(150, 44, 20, 210),
                    flat ? UIC(120, 30, 14, 255) : UIC(70, 16, 10, 225), false);
                ui_stroke_rrect(c, x0, y0, x1, y1, rr, max(1.0f, WS(1.5f)), UM_GOLD_HI);
            } else if (hot)
            {
                ui_fill_rrect(c, x0, y0, x1, y1, rr, flat ? UIC(44, 32, 24, 255) : UIC(255, 226, 196, 30),
                    flat ? UIC(44, 32, 24, 255) : UIC(255, 226, 196, 16), false);
                ui_stroke_rrect(c, x0, y0, x1, y1, rr, 1.0f, flat ? UM_GOLD : UIC(255, 214, 170, 96));
            } else
                um_card(c, st, x0, y0, x1, y1);
            /* its icon (the game's own picture of its kind), in a well */
            const float ws = WS(r.h - 6.0f), wx0 = x0 + WS(4.0f), wy0 = y0 + WS(3.0f);
            um_well(c, st, wx0, wy0, wx0 + ws, wy0 + ws, WS(6.0f));
            const long spr_idx = thing_exists(thing) ? get_creature_model_graphics(thing->model, CGI_HandSymbol) : 0;
            if (spr_idx > 0)
                um_icon_draw(c, spr_idx, wx0 + WS(1.0f), wy0 + WS(1.0f), wx0 + ws - WS(1.0f), wy0 + ws - WS(1.0f), 1.0f, here ? 1.0f : 0.55f);
            /* its level at the right, its name (the one its keeper gave it, else its kind) between */
            char lv[48], fit[64];
            snprintf(lv, sizeof(lv), world_text("Level %d"), (int)wb_list_level[e]);
            const char *given = here ? world_misdeeds_shown_name(thing) : NULL;
            const char *name = !here ? world_text("(gone)") : (given != NULL) ? given : wb_kind_name(thing->model);
            /* its role's chip, left of the level (the drop-down opens from it): the role's icon, its name, an arrow */
            struct WbmRect cr;
            wbm_rect(WB_CHIP_LVAL + row, &cr);
            const float cx0 = WX(cr.x), cy0 = WX(cr.y), cx1 = WX(cr.x + cr.w), cy1 = WX(cr.y + cr.h);
            const float level_w = x1 - cx1 - WS(16.0f);
            const float lpx = ui_text_fit(UiF_Num, WS(14.0f), 0.0f, level_w, lv);
            ui_text_box(c, UiF_Num, lpx, cx1 + WS(6.0f), y0, level_w, y1 - y0, 2,
                on ? UM_GOLD_HI : UM_GOLD, 0.0f, !flat, lv);
            const float nx = wx0 + ws + WS(9.0f), nw = (cx0 - WS(8.0f)) - nx;
            ui_text_box(c, UiF_Body, WS(15.0f), nx, y0, nw, y1 - y0, 0, !here ? UM_DIM : on ? UM_LIGHT : UM_BRIGHT, 0.0f, !flat,
                wbm_fit(name, UiF_Body, WS(15.0f), nw, fit, sizeof(fit)));
            if (here)
            {
                const TbBool chot = (wbm_hot(btn[WB_CHIP_LVAL + row]) && !in_menu) || (wb_role_open == row);
                const float cr_r = flat ? 0.0f : (cy1 - cy0) * 0.5f;
                ui_fill_rrect(c, cx0, cy0, cx1, cy1, cr_r, chot ? UIC(84, 52, 30, 245) : UIC(30, 20, 15, 220),
                    chot ? UIC(60, 36, 22, 245) : UIC(18, 12, 9, 220), false);
                ui_stroke_rrect(c, cx0, cy0, cx1, cy1, cr_r, 1.0f, chot ? UM_GOLD_HI : on ? UM_GOLD : UIC(170, 130, 80, 150));
                const int role = wb_list_role[e];
                const float ia = (cy1 - cy0) - WS(4.0f);
                const long rspr = world_boss_role_icon(role);
                if (rspr > 0)
                    um_icon_draw(c, rspr, cx0 + WS(6.0f), cy0 + WS(2.0f), cx0 + WS(6.0f) + ia, cy0 + WS(2.0f) + ia, 1.0f, 1.0f);
                const float aw = WS(10.0f), tx0 = cx0 + WS(6.0f) + ia + WS(5.0f), tw = (cx1 - WS(8.0f) - aw - WS(4.0f)) - tx0;
                char rfit[32];
                ui_text_box(c, UiF_Body, WS(12.5f), tx0, cy0, tw, cy1 - cy0, 0, chot ? UM_GOLD_HI : UM_LIGHT, 0.0f, !flat,
                    wbm_fit(world_text(world_boss_role_name(role)), UiF_Body, WS(12.5f), tw, rfit, sizeof(rfit)));
                wbm_arrow(c, cx1 - WS(8.0f) - aw, cy0 + ((cy1 - cy0) - aw) * 0.5f, aw, wb_role_open == row,
                    chot ? UM_GOLD_HI : UM_GOLD);
            }
        }
        /* the list's bar, when the list is longer than the window: an arrow at each end, the thumb between */
        if ((wb_list_n > WB_ROWS) && wbm_rect(106, &r))
        {
            const float x0 = WX(r.x), y0 = WX(r.y), x1 = WX(r.x + r.w), y1 = WX(r.y + r.h), a = x1 - x0;
            um_well(c, st, x0, y0, x1, y1, flat ? 0.0f : a * 0.5f);
            const float track = max(1.0f, (y1 - y0) - 2.0f * a);
            const float th = max(track * (float)WB_ROWS / (float)max(wb_list_n, 1), min(track, WS(10.0f)));
            const float ty = y0 + a + (track - th) * (float)wb_scroll / (float)max(wb_list_n - WB_ROWS, 1);
            const TbBool hot = wbm_hot(btn[106]);
            ui_fill_rrect(c, x0 + WS(2.0f), ty, x1 - WS(2.0f), ty + th, flat ? 0.0f : (a - WS(4.0f)) * 0.5f, hot ? UM_GOLD_HI : UM_GOLD,
                hot ? UIC(222, 160, 70, 255) : UIC(150, 112, 50, 255), false);
            wbm_arrow(c, x0, y0, a, true, (wb_scroll > 0) ? UM_GOLD_HI : UIC(120, 100, 80, 200));
            wbm_arrow(c, x0, y1 - a, a, false, (wb_scroll < wb_list_n - WB_ROWS) ? UM_GOLD_HI : UIC(120, 100, 80, 200));
        }
        /* the Players list, right of the creatures (2026-12-12) */
        wbm_paint_players(c, st, (float)m, (float)m, u, flat, pl_hot);
        wbm_difficulty(c,st,WX(WBM_PL_X),WX(354.0f),u,&rating);
        /* how many keepers are ready, or the start's countdown, above Ready; Ready (Unready) and Cancel (Close) */
        wbm_rect(108, &r);
        if (game.world_boss_go != 0)
            ui_text_box(c, UiF_Head, WS(20.0f), WX(r.x), WX(r.y - 4.0f), WS(r.w), WS(r.h + 6.0f), 1, UM_GOLD_HI, WS(0.6f), !flat, ready_text);
        else
            ui_text_box(c, UiF_Body, WS(14.0f), WX(r.x), WX(r.y), WS(r.w), WS(r.h), 1, UM_SOFT, 0.0f, !flat, ready_text);
        wbm_rect(100, &r);
        const char *ready_label = ready ? world_text("Unready") : world_text("Ready");
        if (dull_ready)
            um_button(c, st, WX(r.x), WX(r.y), WX(r.x + r.w), WX(r.y + r.h), UmB_Normal, UmS_Off, WS(16.0f), ready_label);
        else
            um_button(c, st, WX(r.x), WX(r.y), WX(r.x + r.w), WX(r.y + r.h), UmB_Primary,
                ready ? UmS_Armed : wbm_hot(btn[100]) ? UmS_Hot : UmS_Normal, WS(16.0f), ready_label);
        wbm_rect(101, &r);
        um_button(c, st, WX(r.x), WX(r.y), WX(r.x + r.w), WX(r.y + r.h), UmB_Normal, wbm_hot(btn[101]) ? UmS_Hot : UmS_Normal,
            WS(16.0f), ready ? world_text("Close") : world_text("Cancel"));
        /* the role drop-down, over everything: dark glass in a gold edge, an entry a role (its icon and name), the role
           the creature has marked, the one under the mouse lit */
        const int de = wb_row_entry(wb_role_open);
        if ((de >= 0) && wbm_rect(WB_MENU_LVAL, &r))
        {
            const float x0 = WX(r.x), y0 = WX(r.y), x1 = WX(r.x + r.w), y1 = WX(r.y + r.h);
            if (flat)
            {
                ui_fill_rrect(c, x0, y0, x1, y1, 0.0f, UIC(16, 11, 9, 255), UIC(16, 11, 9, 255), false);
                ui_stroke_rrect(c, x0, y0, x1, y1, 0.0f, 1.0f, UM_GOLD);
            } else
            {
                ui_shadow_rrect(c, x0, y0, x1, y1, WS(9.0f), WS(10.0f), WS(3.0f), UIC(0, 0, 0, 170));
                ui_fill_rrect(c, x0, y0, x1, y1, WS(9.0f), UIC(40, 25, 18, 250), UIC(18, 11, 8, 252), false);
                ui_stroke_rrect(c, x0, y0, x1, y1, WS(9.0f), 1.0f, UIC(222, 178, 88, 150));
            }
            for (int i = 0; i < WBR_COUNT - 1; i++)
            {
                const int role = WBR_Close + i;
                const float ey0 = y0 + WS(WBM_MENU_PAD + WBM_ENTRY_H * (float)i), ey1 = ey0 + WS(WBM_ENTRY_H);
                const TbBool full = (role == WBR_Tank) && wb_tank_full(de); /* (1 Tank a 10 creatures: dim, never lit) */
                const TbBool mine = (role == wb_list_role[de]), lit = (i == menu_hot) && !full;
                if (lit || mine)
                {
                    const float ex0 = x0 + WS(4.0f), ex1 = x1 - WS(4.0f), er = flat ? 0.0f : WS(6.0f);
                    ui_fill_rrect(c, ex0, ey0 + WS(1.0f), ex1, ey1 - WS(1.0f), er, lit ? UIC(150, 44, 20, 220) : UIC(255, 226, 196, 22),
                        lit ? UIC(80, 18, 10, 230) : UIC(255, 226, 196, 12), false);
                    if (mine)
                        ui_stroke_rrect(c, ex0, ey0 + WS(1.0f), ex1, ey1 - WS(1.0f), er, 1.0f, UM_GOLD);
                }
                const float ia = WS(WBM_ENTRY_H - 6.0f), ix = x0 + WS(10.0f);
                const long rspr = world_boss_role_icon(role);
                if (rspr > 0)
                    um_icon_draw(c, rspr, ix, ey0 + WS(3.0f), ix + ia, ey0 + WS(3.0f) + ia, 1.0f, full ? 0.45f : 1.0f);
                char rfit[48];
                const float tx0 = ix + ia + WS(8.0f), tw = (x1 - WS(10.0f)) - tx0;
                ui_text_box(c, UiF_Body, WS(14.0f), tx0, ey0, tw, ey1 - ey0, 0, full ? UM_DIM : lit ? UM_GOLD_HI : mine ? UM_GOLD : UM_BRIGHT,
                    0.0f, !flat, wbm_fit(full ? world_text("Tank (1 per 10)") : world_text(world_boss_role_name(role)), UiF_Body, WS(14.0f), tw, rfit, sizeof(rfit)));
            }
        }
        um_host_painted(&wbm_host, t0);
    }
    #undef WX
    #undef WS
    um_host_show(&wbm_host, wbm_x - m, wbm_y - m);
    /* the Players list's column under the mouse: its name */
    if ((pl_hot >= 0) && (pl_hot < 8))
        world_ui_tooltip(world_text(wb_pl_heads[pl_hot]), GetMouseX(), GetMouseY());
}

/** The tooltip of the creature under the mouse in the Molten look: the classic tooltip's lines (its heading first) on
 *  dark glass in a gold edge, below the pointer and kept on the screen. */
static void wbm_tip(char lines[][160], int n)
{
    if (n <= 0)
        return;
    const float u = wbm_u;
    const TbBool flat = um_host_flat();
    const float px = 14.0f * u, line = 20.0f * u, pad = 12.0f * u, head_h = 26.0f * u, foot_h = 40.0f * u;
    float widest = ui_text_width(UiF_Head, 16.0f * u, 0.6f * u, lines[0]);
    for (int i = 1; i < n; i++)
        widest = max(widest, ui_text_width(UiF_Body, px, 0.0f, lines[i]));
    const float max_w = (float)MyScreenWidth * 0.6f;
    const int tw = (int)ceilf(min(max(widest, 180.0f * u), max_w) + 2.0f * pad);
    const int th = (int)ceilf(pad + head_h + (float)(n - 1) * line + 6.0f * u + foot_h + pad * 0.5f);
    const int m = flat ? 0 : (int)ceilf(10.0f * u);
    int x = (int)GetMouseX() - tw / 4, y = (int)GetMouseY() + (int)(22.0f * u);
    x = max(0, min(x, (int)MyScreenWidth - tw));
    if (y + th > (int)MyScreenHeight)
        y = max((int)GetMouseY() - th - (int)(6.0f * u), 0); /* no room below: above the pointer */
    char key[1400];
    int kn = snprintf(key, sizeof(key), "%.4f %d %d|", (double)u, wb_tip_page, n);
    for (int i = 0; (i < n) && (kn > 0) && (kn < (int)sizeof(key) - 162); i++)
        kn += snprintf(key + kn, sizeof(key) - (size_t)kn, "%s|", lines[i]);
    wbm_tip_host.name = "boss_tip";
    wbm_tip_host.slot = UmSl_BossTip;
    if (um_host_begin(&wbm_tip_host, tw + 2 * m, th + 2 * m, key))
    {
        const unsigned long t0 = (unsigned long)LbTimerClock();
        struct UiCanvas *c = &wbm_tip_host.canvas;
        const float x0 = (float)m, y0 = (float)m, x1 = (float)(m + tw), y1 = (float)(m + th);
        if (flat)
        {
            ui_fill_rrect(c, x0, y0, x1, y1, 0.0f, UIC(16, 11, 9, 255), UIC(16, 11, 9, 255), false);
            ui_stroke_rrect(c, x0, y0, x1, y1, 0.0f, 1.0f, UM_GOLD);
        } else
        {
            const float r = 10.0f * u;
            ui_shadow_rrect(c, x0, y0, x1, y1, r, (float)m, 3.0f * u, UIC(0, 0, 0, 170));
            ui_fill_rrect(c, x0, y0, x1, y1, r, UIC(36, 22, 16, 248), UIC(16, 10, 8, 250), false);
            ui_stroke_rrect(c, x0, y0, x1, y1, r, 1.0f, UIC(222, 178, 88, 130));
        }
        char fit[160];
        const float iw = (float)tw - 2.0f * pad;
        ui_text_box(c, UiF_Head, 16.0f * u, x0 + pad, y0 + pad, iw, head_h, 1, UM_GOLD, 0.6f * u, !flat, lines[0]);
        for (int i = 1; i < n; i++)
        {
            const TbBool sub = (lines[i][0] == ' '); /* (a vice's description, under its name) */
            ui_text_box(c, UiF_Body, sub ? px * 0.9f : px, x0 + pad, y0 + pad + head_h + (float)(i - 1) * line, iw, line, 0,
                sub ? UM_SOFT : UM_BRIGHT, 0.0f, !flat, wbm_fit(lines[i], UiF_Body, sub ? px * 0.9f : px, iw, fit, sizeof(fit)));
        }
        char pages[24];
        snprintf(pages, sizeof(pages), "<   %d / %d   >", wb_tip_page + 1, WB_TIP_PAGES);
        const float fy = y1 - pad * 0.5f - foot_h;
        um_rule(c, &(struct UmStyle){u, flat}, x0 + pad, fy - 2.0f * u, x1 - pad);
        ui_text_box(c, UiF_Body, px, x0 + pad, fy, iw, foot_h * 0.5f, 1, UM_GOLD, 0.0f, !flat, pages);
        ui_text_box(c, UiF_Body, px * 0.8f, x0 + pad, fy + foot_h * 0.5f, iw, foot_h * 0.5f, 1, UM_DIM, 0.0f, !flat,
            world_text("Mouse scroll to next page"));
        um_host_painted(&wbm_tip_host, t0);
    }
    um_host_show(&wbm_tip_host, x - m, y - m);
}

/* Fit the picker and its roster together before create_button scales the hit targets.
   On narrow screens the pair can cover the HUD, but neither window covers the other. */
int world_boss_classic_place(struct GuiMenu *menu, int upp)
{
    const int sw = ui_safe_right_edge() - ui_safe_left, sh = ui_safe_bottom_edge() - ui_safe_top;
    const int width = WbcLeft + WbcPickW + WbcGap + WbcRosterW + WbcRight;
    upp = max(upp, sh * 16 / 520);
    upp = max(1, min(upp, min(sw*16 / width, sh*16 / (WbcPickH+48))));
    const int spare = max(0, sw - width * upp / 16);
    const int left = min(spare, max(0, (int)local_state.engine_window_x - ui_safe_left));
    menu->pos_x = ui_safe_left + left + (spare-left)/2 + WbcLeft*upp/16;
    menu->pos_y = ui_safe_top + (sh - (WbcPickH+16)*upp/16)/2;
    return upp;
}

static void wbc_paint_players(const struct GuiMenu *menu)
{
    const int upp = (menu->height*16 + WbcPickH/2)/WbcPickH;
    const int x = menu->pos_x + menu->width + WbcGap*upp/16;
    const int y = menu->pos_y, pw = WbcRosterW*upp/16;
    const float u = (float)pw / (WBM_PL_IW + 24.0f);
    const int ph = (int)(398*u);
    world_window_frame(x, y, pw, ph, max(1, upp/2));
    wb_pl_sx = x + (12.0f - WBM_PL_X)*u;
    wb_pl_sy = y - 50.0f*u;
    wb_pl_u = u;
    const int hot = wbm_pl_head_hot();
    int count = 0;
    for (int p = 0; p < PLAYERS_MAX; ++p)
        count += game.world_boss_lobby[p] || game.world_boss_joined[p];
    char text[64];
    snprintf(text, sizeof(text), world_text("Players %d of %d"), count, WB_PLAYERS_LIMIT);
    world_window_display(x, y+(int)(13*u), pw, max(9,(int)(20*u)), 1, text);
    const int cap = max(7, (int)(14*u)), left = x+(int)(12*u);
    const int top = y + (int)((WBM_PL_HEAD_Y-50)*u);
    wb_stone_box(left, top, (int)(WBM_PL_IW*u), (int)(30*u), world_window_ink(WwI_Rule), true);
    for (int col = 0; col < 8; ++col)
    {
        const int cx = left + (int)(wbc_pl_col[col]*u);
        const int width = (int)((wbc_pl_col[col+1]-wbc_pl_col[col])*u);
        if (col >= 2 && col < 7)
        {
            const int side = (int)((col == hot ? 30 : 28)*u);
            wb_role_icon_classic(cx+(width-side)/2, top+((int)(30*u)-side)/2, side, wbm_pl_role[col-2]);
        }
        else
            world_window_plain(cx+1, top+((int)(30*u)-cap)/2, width-2, cap, 1,
                world_window_ink(col == hot ? WwI_Bright : WwI_Gold), col == 1 ? world_text("Sel.") : world_text(wb_pl_heads[col]));
    }
    int row = 0;
    for (int p = 0; p < PLAYERS_MAX && row < WB_PLAYERS_LIMIT; ++p)
    {
        if (!game.world_boss_lobby[p] && !game.world_boss_joined[p])
            continue;
        const int ry = y+(int)((WBM_PL_ROW_Y-50 + row*WBM_PL_PITCH)*u);
        const int rh = (int)(WBM_PL_ROW_H*u);
        wb_stone_box(left, ry, (int)(WBM_PL_IW*u), rh, world_window_ink(p == my_player_number ? WwI_Gold : WwI_Rule), true);
        for (int col = 0; col < 8; ++col)
        {
            const int cx = left + (int)(wbc_pl_col[col]*u);
            const int width = (int)((wbc_pl_col[col+1]-wbc_pl_col[col])*u);
            if (col == 0)
                snprintf(text, sizeof(text), "%s", wbm_player_name(p));
            else if (col == 7)
                snprintf(text, sizeof(text), "%s", game.world_boss_joined[p] ? world_text("Yes") : "-");
            else
                snprintf(text, sizeof(text), "%d", col == 1 ? game.world_boss_lobby[p] : game.world_boss_lobby_roles[p][wbm_pl_role[col-2]]);
            world_window_plain(cx+2, ry+(rh-cap)/2, width-4, cap, 1,
                world_window_ink(col == 7 && game.world_boss_joined[p] ? WwI_Green : WwI_Bright), text);
        }
        ++row;
    }
    if (!row)
        world_window_plain(left, y+(int)(100*u), (int)(WBM_PL_IW*u), cap, 1, world_window_ink(WwI_Bright), world_text("Tick creatures to join the list"));
    const struct WbDifficulty rating = wb_difficulty(true);
    wbc_difficulty(left,y+(int)(300*u),u,&rating);
    wbc_pl_rect[0] = x; wbc_pl_rect[1] = y; wbc_pl_rect[2] = pw; wbc_pl_rect[3] = ph;
    wbc_pl_drawn = (unsigned long)LbTimerClock();
    if (hot >= 0)
        world_window_tip(GetMouseX(), top + (int)(30*u), world_text(wb_pl_heads[hot]));
}

static void wb_pick_background(struct GuiMenu *gmnu)
{
    wb_bar_drag(gmnu);
    if (world_side_hud_modern())
    {
        wbm_paint(gmnu); /* (the Molten look) */
        return;
    }
    world_window_frame(gmnu->pos_x, gmnu->pos_y, gmnu->width, gmnu->height, max(1, (gmnu->height*16+WbcPickH/2)/WbcPickH));
    if (world_endless_active())
        wbc_paint_players(gmnu);
}

static struct GuiButtonInit world_boss_bar_buttons[] = {
  /* (button flag 0, here and on the rows and Join: 1 closes a button's menu at every click, which shut the picker the
     moment a row was clicked, so that nothing could be ticked or unticked) */
  {LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, wb_join_click, NULL, NULL, 0, 0, 0, 0, 0, 200, 24, wb_strip_button, 0, GUIStr_Empty, 0, {.lval = 102}, 0, wb_strip_maintain },
  {              -1, BID_DEFAULT, 0, 0, NULL,          NULL, NULL, 0, 0, 0, 0, 0,   0,  0, NULL,           0, 0,            0, {0},           0, NULL },
};

struct GuiMenu world_boss_bar_menu =
 { GMnu_WORLD_BOSS_BAR, 0, 1, world_boss_bar_buttons, 9999, 66, 200, 24, NULL, 0, NULL, NULL, 0, 0, 0,};

/* The window, from the top: the title; a line with how many are ticked and "Select best 5"; eight rows with the bar
   at their right; how many players are ready; Ready and Cancel */
#define WB_ROW_BTN(r) {LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, wb_row_click, NULL, NULL, 0, 30, 62 + 28 * (r), 30, 62 + 28 * (r), 270, 24, wb_flat_button, 0, GUIStr_Empty, 0, {.lval = (r)}, 0, wb_row_maintain }
/* (each row's role chip, laid over the row's right end, after the rows: the last button under the mouse takes a click) */
#define WB_CHIP_BTN(r) {LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, wb_role_chip_click, NULL, NULL, 0, 30 + WB_CHIP_X, 64 + 28 * (r), 30 + WB_CHIP_X, 64 + 28 * (r), WB_CHIP_W, 20, wb_role_chip_draw, 0, GUIStr_Empty, 0, {.lval = WB_CHIP_LVAL + (r)}, 0, wb_role_chip_maintain }
static struct GuiButtonInit world_boss_pick_buttons[] = {
  {LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, NULL, NULL, NULL, 0, 30, 8, 30, 8, 292, 26, wb_flat_button, 0, GUIStr_Empty, 0, {.lval = 103}, 0, NULL },
  {LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, NULL,            NULL, NULL, 0,  30,  36,  30,  36, 180, 20, wb_flat_button, 0, GUIStr_Empty, 0, {.lval = 107}, 0, NULL },
  {LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, wb_all_click,    NULL, NULL, 0, 218,  36, 218,  36, 104, 20, wb_flat_button, 0, GUIStr_Empty, 0, {.lval = 105}, 0, NULL },
  WB_ROW_BTN(0), WB_ROW_BTN(1), WB_ROW_BTN(2), WB_ROW_BTN(3), WB_ROW_BTN(4), WB_ROW_BTN(5), WB_ROW_BTN(6), WB_ROW_BTN(7),
  WB_CHIP_BTN(0), WB_CHIP_BTN(1), WB_CHIP_BTN(2), WB_CHIP_BTN(3), WB_CHIP_BTN(4), WB_CHIP_BTN(5), WB_CHIP_BTN(6), WB_CHIP_BTN(7),
  {LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, wb_scroll_click, NULL, NULL, 0, 304,  62, 304,  62,  18, 220, wb_scroll_draw, 0, GUIStr_Empty, 0, {.lval = 106}, 0, NULL },
  {LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, NULL,            NULL, NULL, 0,  30, 290,  30, 290, 292, 22, wb_flat_button, 0, GUIStr_Empty, 0, {.lval = 108}, 0, NULL },
  {LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, wb_fight_click,  NULL, NULL, 0,  46, 318,  46, 318, 124, 28, wb_flat_button, 0, GUIStr_Empty, 0, {.lval = 100}, 0, NULL },
  {LbBtnT_NormalBtn, BID_DEFAULT, 0, 1, wb_cancel_click, NULL, NULL, 0, 182, 318, 182, 318, 124, 28, wb_flat_button, 0, GUIStr_Empty, 0, {.lval = 101}, 0, NULL },
  {LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, wb_role_menu_click, NULL, NULL, 0, 0,  0,   0,   0,   1,  1, wb_role_menu_draw, 0, GUIStr_Empty, 0, {.lval = WB_MENU_LVAL}, 0, wb_role_menu_maintain },
  {LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, NULL,            NULL, NULL, 0,   0,   0,   0,   0,   1,  1, wb_tip_draw,    0, GUIStr_Empty, 0, {.lval = 104}, 0, wb_tip_maintain },
  {              -1, BID_DEFAULT, 0, 0, NULL,            NULL, NULL, 0,   0,   0,   0,   0,   0,  0, NULL,           0, 0,            0, {0},            0, NULL },
};

struct GuiMenu world_boss_pick_menu =
 { GMnu_WORLD_BOSS_PICK, 0, 1, world_boss_pick_buttons, POS_GAMECTR, POS_GAMECTR, 352, 358, wb_pick_background, 0, NULL, NULL, 0, 1, 0,};

/** Test hook KFX_WORLD_BOSSJOIN (a run with nobody at the mouse): this machine joins as soon as a fight is ready.
 *  =1: with its best four; =<n> (2 or more): with its best n; =all: with every creature it may send; =worst: with
 *  the weakest listed alone (the boss must still be measured by its best). */
static void wb_test_join(void)
{
    static int on = -1;
    if (on < 0)
        on = (getenv("KFX_WORLD_BOSSJOIN") != NULL) ? 1 : 0;
    static int pick = -1;
    if (pick < 0)
        pick = (getenv("KFX_WORLD_BOSSPICK") != NULL) ? 1 : 0; /* test: the picker opens by itself (a screenshot) */
    static long tap = -2;
    if (tap == -2)
        tap = (getenv("KFX_WORLD_BOSSTAP") != NULL) ? atol(getenv("KFX_WORLD_BOSSTAP")) : -1;
    if ((tap >= 0) && (game.play_gameturn == (GameTurn)tap))
        wb_join_click(NULL);
    if (pick && (game.world_boss_phase == WBP_Open) && !wb_sent && !menu_is_active(GMnu_WORLD_BOSS_PICK))
    {
        wb_fill_rows();
        turn_on_menu(GMnu_WORLD_BOSS_PICK);
    }
    if (on && (game.world_boss_phase == WBP_Loot) && ((game.play_gameturn % 10) == 0) &&
        (my_player_number < PLAYERS_MAX))
    {
        /* the test also collects its share, as a click of the Hand on a book or a box does (the packet) */
        for (int k = 0; k < WB_LOOT_N; k++)
        {
            struct Thing *obj = thing_get(game.world_boss_loot[my_player_number][k]);
            if ((game.world_boss_loot[my_player_number][k] == 0) || !thing_exists(obj))
                continue;
            /* (the gold as a click of the Hand on the pile does: the pick-up packet) */
            set_players_packet_action(get_my_player(), object_is_gold_pile(obj) ? PckA_UsePwrHandPick : PckA_UseSpecialBox,
                obj->index, 0, 0, 0);
            SYNCLOG("World boss test: this player's Hand takes its %s", thing_model_name(obj));
            break;
        }
    }
    if (!on || wb_sent || (game.world_boss_phase != WBP_Open))
        return;
    /* (once for each time the event is ready: a lost fight makes it ready again, and the test would join for ever) */
    static long joined_event = -1;
    static int joins = 0;
    if (joined_event != (long)game.world_boss_number)
    {
        joined_event = (long)game.world_boss_number;
        joins = 0;
    }
    const char *again = getenv("KFX_WORLD_BOSSAGAIN"); /* =<n>: after a lost fight the test joins again, n times */
    if (joins > ((again != NULL) ? atoi(again) : 0))
        return;
    wb_selected = getenv("KFX_WORLD_BOSSTHIRD") ? WB_ABYSS : getenv("KFX_WORLD_BOSSSECOND") != NULL;
    if (game.world_boss_cooldown[wb_selected]) return;
    wb_fill_rows();
    if (wb_list_n == 0)
        return;
    joins++;
    const struct WbDifficulty preview = wb_difficulty(false);
    SYNCLOG("World boss test: preview %s",preview.detail);
    const char *v = getenv("KFX_WORLD_BOSSJOIN");
    const int best = min((strcmp(v, "all") == 0) ? wb_list_n : (atoi(v) >= 2) ? atoi(v) : 4, wb_team_limit());
    for (int k = 0; k < wb_list_n; k++)
        wb_list_on[k] = (k < best) ? 1 : 0; /* (the picker starts with nothing ticked: the test ticks its best) */
    if (strcmp(v, "worst") == 0)
    {
        memset(wb_list_on, 0, sizeof(wb_list_on));
        wb_list_on[wb_list_n - 1] = 1;
        SYNCLOG("World boss test: this player sends only its weakest listed creature (level %d; its best is level %d)",
            (int)wb_list_level[wb_list_n - 1], (int)wb_list_level[0]);
    }
    wb_send_join();
}

/** A button of the timer strip or the picker, for the mouse test: 'S' the strip, 'R' the picker's row `row`, 'J' its
 *  Join button, 'C' its Cancel button, 'A' its "Select all" button, 'B' the bar at the list's right. */
static struct GuiButton *wb_test_button(char what, int row)
{
    for (int i = 0; i < ACTIVE_BUTTONS_COUNT; i++)
    {
        struct GuiButton *gbtn = &active_buttons[i];
        if ((gbtn->flags & LbBtnF_Active) == 0)
            continue;
        if (what == 'S' || what == 'L' || what == 'Q' || what == 'V')
        {
            if (gbtn->maintain_call == wb_strip_maintain)
                return gbtn;
            continue;
        }
        if (what == 'B')
        {
            if (gbtn->draw_call == wb_scroll_draw)
                return gbtn;
            continue;
        }
        if (what == 'O')
        {
            if ((gbtn->draw_call == wb_role_chip_draw) && (gbtn->content.lval == WB_CHIP_LVAL + row))
                return gbtn;
            continue;
        }
        if (what == 'E')
        {
            if ((gbtn->draw_call == wb_role_menu_draw) && (gbtn->width > 0))
                return gbtn;
            continue;
        }
        if (gbtn->draw_call != wb_flat_button)
            continue;
        const long v = gbtn->content.lval;
        if (((what == 'R') && (v == row)) || ((what == 'J') && (v == 100)) || ((what == 'C') && (v == 101)) ||
            ((what == 'A') && (v == 105)))
            return gbtn;
    }
    return NULL;
}

/** Test switch KFX_WORLD_BOSSMOUSE="S,R0,R0,R2,J" (a run with nobody at the mouse, at normal speed): the game plays
 *  a mouse itself, through its own mouse feed, so that the buttons are clicked the way a player clicks them and not
 *  by calling their handlers (that is how a strip no mouse could click passed its tests). From 40 turns after the
 *  event opens, one step every 20 turns: S the timer strip, R<n> the picker's row n, J its Join button, C its Cancel
 *  button, A its "Select all" button, D and U the arrows of the bar at the list's right (a row down, a row up), P the
 *  bar's foot just above the down arrow (a page down), H<n> the mouse held still over row n (no click; HC, HJ, HS:
 *  over Cancel, Join, the World Boss button), W nothing. A
 *  step moves the mouse to the button's middle and presses the left button, lets go 3 turns later, and 11 turns later
 *  says what the picker holds. */
static void wb_mouse_test(void)
{
    static const char *steps = NULL;
    static int read = 0;
    static long open_turn = -1;
    if (!read)
    {
        steps = getenv("KFX_WORLD_BOSSMOUSE");
        read = 1;
    }
    if (steps == NULL)
        return;
    if ((open_turn < 0) && (game.world_boss_phase != WBP_Open))
        return;
    if (open_turn < 0)
        open_turn = (long)game.play_gameturn;
    const long t = (long)game.play_gameturn - open_turn - 40;
    if (t < 0)
        return;
    const char *sp = steps;
    for (long i = 0; (i < t / 20) && (sp != NULL); i++)
    {
        sp = strchr(sp, ',');
        if (sp != NULL)
            sp++;
    }
    if ((sp == NULL) || (*sp == 0))
        return;
    const char what = *sp;
    const int row = ((what == 'R') || (what == 'H') || (what == 'O') || (what == 'E')) ? atoi(sp + 1) : -1;
    const TbBool bar = (what == 'D') || (what == 'U') || (what == 'P') || (what == 'G');
    struct TbPoint none = {0, 0};
    if ((t % 20) == 0)
    {
        /* (H followed by a letter: the mouse held still over that button, HC over Cancel, HJ over Join, HS over the
           World Boss button, for a screenshot of the lit bar) */
        const char held = ((what == 'H') && (sp[1] >= 'A') && (sp[1] <= 'Z')) ? sp[1] : 0;
        struct GuiButton *gbtn = wb_test_button(held ? held : (what == 'H') ? 'R' : bar ? 'B' : what, row);
        if ((what == 'W') || (gbtn == NULL))
        {
            SYNCLOG("World boss mouse test: step %c%d: %s", what, max(row, 0), (what == 'W') ? "wait" : "no such button on screen");
            return;
        }
        int x = gbtn->pos_x + gbtn->width / 2;
        int y = gbtn->pos_y + gbtn->height / 2;
        if (what == 'R') /* hit the name, clear of the role drop-down */
            x = gbtn->pos_x + gbtn->width/4;
        if (what == 'S')
            x = gbtn->pos_x + wb_strip_box[4]/2;
        if ((what == 'L' || what == 'Q' || what == 'V') && wb_rows)
            y = gbtn->pos_y + gbtn->height*(what == 'L' ? 1 : what == 'Q' ? 3 : 5)/(2*wb_rows);
        if (what == 'U')
            y = gbtn->pos_y + gbtn->width / 2;
        else if (what == 'D')
            y = gbtn->pos_y + gbtn->height - gbtn->width / 2;
        else if (what == 'P')
            y = gbtn->pos_y + gbtn->height - gbtn->width - 2;
        else if (what == 'G')
        {
            /* (G: the thumb taken, dragged down at +8, let go at +12) */
            float ty, th, track;
            wb_bar_thumb(gbtn, &ty, &th, &track);
            y = (int)(ty + th * 0.5f);
        }
        else if (what == 'E')
            y = gbtn->pos_y + wb_dd_pad + (gbtn->height - 2 * wb_dd_pad) * (2 * max(0, min(row, WBR_COUNT - 2)) + 1) /
                (2 * (WBR_COUNT - 1)); /* (the middle of entry n of the open drop-down) */
        LbMouseSetPositionInitial(x / max((int)pixel_size, 1), y / max((int)pixel_size, 1));
        /* the buttons under that point, in the order the input looks at them (the last one takes the click) */
        char under[160] = "";
        for (int i = 0; i < ACTIVE_BUTTONS_COUNT; i++)
        {
            const struct GuiButton *b = &active_buttons[i];
            if (((b->flags & LbBtnF_Active) == 0) || !check_if_pos_is_over_button(b, x, y))
                continue;
            const size_t len = strlen(under);
            if (len + 40 >= sizeof(under))
                break;
            snprintf(under + len, sizeof(under) - len, " #%d(menu %d, value %ld, flags %02x)", i, (int)b->gmenu_idx,
                ((b->draw_call == wb_flat_button) || (b->draw_call == wb_scroll_draw)) ? b->content.lval : -1L,
                (unsigned)b->flags);
        }
        SYNCLOG("World boss mouse test: step %c%d: the mouse goes to (%d,%d)%s; under it:%s", what, max(row, 0), x, y,
            (what == 'H') ? " and stays" : " and presses", under);
        if (what != 'H')
            mouseControl(MActn_LBUTTONDOWN, &none);
    }
    if (((t % 20) == 3) && (what != 'H') && (what != 'W') && (what != 'G'))
        mouseControl(MActn_LBUTTONUP, &none);
    if ((what == 'G') && ((t % 20) == 8))
    {
        struct GuiButton *gbtn = wb_test_button('B', -1);
        if (gbtn != NULL)
        {
            float ty, th, track;
            wb_bar_thumb(gbtn, &ty, &th, &track);
            const int x = gbtn->pos_x + gbtn->width / 2, y = (int)(ty + th * 0.5f + (track - th) * 0.6f);
            LbMouseSetPositionInitial(x / max((int)pixel_size, 1), y / max((int)pixel_size, 1));
            SYNCLOG("World boss mouse test: step G: dragged to (%d,%d) with the button held (drag %d)", x, y, (int)wb_bar_drag_on);
        }
    }
    if ((what == 'G') && ((t % 20) == 12))
        mouseControl(MActn_LBUTTONUP, &none);
    if ((t % 20) == 14)
    {
        char ticks[WB_ROWS + 1], roles[WB_ROWS + 1];
        for (int k = 0; k < WB_ROWS; k++)
        {
            const int e = wb_row_entry(k);
            ticks[k] = (e < 0) ? '-' : wb_list_on[e] ? 'X' : '.';
            roles[k] = (e < 0) ? '-' : "-CRTSH"[min((int)wb_list_role[e], WBR_COUNT - 1)];
        }
        ticks[WB_ROWS] = 0;
        roles[WB_ROWS] = 0;
        SYNCLOG("World boss mouse test: after %c%d: roles [%s] (C close, R ranged, T tank, S support), drop-down on row %d",
            what, max(row, 0), roles, wb_role_open);
        const PlayerNumber me = my_player_number;
        SYNCLOG("World boss mouse test: after %c%d: picker open %d, %d creatures listed, %d ticked, top row %d, rows [%s], "
            "tooltip on row %d, join sent %d, joined %d, phase %d", what, max(row, 0), (int)menu_is_active(GMnu_WORLD_BOSS_PICK),
            wb_list_n, wb_ticked(), wb_scroll, ticks, wb_tip_shown_row(), (int)wb_sent,
            (int)((me >= 0) && (me < PLAYERS_MAX) && game.world_boss_joined[me]), (int)game.world_boss_phase);
    }
}

static TbBool was_at_fight = false;   /* this machine's keeper was in the arena last turn */
static TbBool camera_away = false;    /* its view is at the arena */
static TbBool camera_settled = false; /* moved again once the arena's ground was here (a camera moved to ground this
                                         machine didn't have yet was clamped to the ground it had) */
static TbBool was_journey = false;    /* this machine's keeper was on its way to the arena last turn */
static TbBool wb_pan_arm = false;     /* (test KFX_WORLD_BOSSPAN: a load or a homecoming arms the next pan check) */
static GameTurn wb_home_until = 0;    /* this machine's view is held at the Heart until this turn (the way home) */

/* The boss's taunt (the user, 2026-11-30: "use the 8 hero taunts for the World Boss Event. Play one randomly at the
   start of the event once the Player teleports in the arena, at least 2 seconds in"): one of the eight Lord of the
   Land taunts (speech SMsg_EnemyLordQuote..+7, htaunt01-08), on this machine only, WB_TAUNT_TURNS after the loading
   screen is down and its view is in the arena; once a fight (a fight is known by its first turn: world_boss_until
   while it is on), and not for a saved game loaded more than WB_TAUNT_LATEST into one. */
#define WB_TAUNT_TURNS (2 * 20)
#define WB_TAUNT_LATEST (60 * 20)
static GameTurn wb_taunt_fight = 0;   /* the fight this machine's taunt was played for (0: none) */
static GameTurn wb_taunt_at = 0;      /* it plays on this turn (0: not counting) */

static void wb_taunt_turn(TbBool at_fight)
{
    const TbBool in_arena = at_fight && (game.world_boss_phase == WBP_Fight) && (game.world_boss_thing != 0) &&
        camera_settled && !world_curtain_up();
    if (!in_arena || (wb_taunt_fight == game.world_boss_until))
    {
        wb_taunt_at = 0;
        return;
    }
    if (wb_taunt_at == 0)
    {
        wb_taunt_at = game.play_gameturn + WB_TAUNT_TURNS;
        return;
    }
    if (game.play_gameturn < wb_taunt_at)
        return;
    wb_taunt_fight = game.world_boss_until;
    wb_taunt_at = 0;
    const GameTurnDelta age = (GameTurnDelta)(game.play_gameturn - game.world_boss_until);
    if ((age < 0) || (age > WB_TAUNT_LATEST))
        return;
    const int n = (int)UNSYNC_RANDOM(8);
    output_message(SMsg_EnemyLordQuote + n, MESSAGE_DURATION_LORD);
    SYNCLOG("World boss: the boss taunts (Lord of the Land taunt %d), %ld turns into the fight", n + 1, (long)age);
}

/** Test switch KFX_WORLD_BOSSPAN=1 (a run with nobody at the keys): 30 turns after every load of a saved game and
 *  after every homecoming from a fight, this machine's view is pushed east for 40 turns as the 'move right' key does;
 *  the log says where the view was before and 20 turns after, and whether it moved ("pans" or "STUCK"). */
static void wb_pan_test(void)
{
    static int on = -1;
    if (on < 0)
        on = (getenv("KFX_WORLD_BOSSPAN") != NULL) ? 1 : 0;
    static GameTurn from = 0;
    static int64_t x0 = 0, y0 = 0;
    if (!on)
        return;
    if (wb_pan_arm)
    {
        from = game.play_gameturn + 30;
        wb_pan_arm = false;
    }
    if (from == 0)
        return;
    const struct Camera *view = get_local_active_camera();
    if (view == NULL)
        return;
    const GameTurnDelta age = (GameTurnDelta)(game.play_gameturn - from);
    if (age == 0)
    {
        x0 = view->mappos.x.val;
        y0 = view->mappos.y.val;
    }
    if ((age >= 0) && (age < 40))
        local_state.camera_movement_x = 1.0f;
    if (age == 60)
    {
        const int64_t dx = (int64_t)view->mappos.x.val - x0, dy = (int64_t)view->mappos.y.val - y0;
        SYNCLOG("World boss pan test: the view went from subtile (%lld,%lld) to (%lld,%lld): %s (phase %d, joined %d)",
            (long long)(x0 / COORD_PER_STL), (long long)(y0 / COORD_PER_STL), (long long)(view->mappos.x.val / COORD_PER_STL),
            (long long)(view->mappos.y.val / COORD_PER_STL), (dx >= 3 * COORD_PER_STL) ? "pans" : "STUCK",
            (int)game.world_boss_phase, ((int)my_player_number < PLAYERS_MAX) ? (int)game.world_boss_joined[my_player_number] : -1);
        (void)dy;
        from = 0;
    }
}

TbBool world_boss_local_away(void)
{
    return world_endless_active() && !observer_is_active() && !netstate_dedicated() && (world_boss_player_away(my_player_number) ||
        camera_away || (wb_home_until && (GameTurnDelta)(wb_home_until-game.play_gameturn)>0 &&
        (GameTurnDelta)(wb_home_until-game.play_gameturn)<=WB_HOME_TURNS));
}

void world_boss_local_turn(void)
{
    if (!world_endless_active() || netstate_dedicated())
        return;
    world_boss_support_test_turn(); /* (test KFX_WORLD_BOSSCAST: possession's support spells) */
    const PlayerNumber me = my_player_number;
    const uint8_t mine = ((me >= 0) && (me < PLAYERS_MAX)) ? game.world_boss_joined[me] : 0;
    const uint8_t phase = game.world_boss_phase;
    const TbBool at_fight = (phase >= WBP_Fight) && (mine == 1); /* in the arena, until this keeper goes home */
    if (at_fight && !was_at_fight)
    {
        silence_dungeon_messages();
        if (getenv("KFX_WORLD_BOSSJOIN"))
        {
            struct GuiMenu probe = {0};
            probe.is_turned_on=1;
            const int ids[]={GMnu_MAIN,GMnu_EVENT,GMnu_TEXT_INFO,GMnu_BATTLE,GMnu_DUNGEON_SPECIAL};
            int visible=0;
            for (int i=0;i<(int)(sizeof(ids)/sizeof(ids[0]));++i)
            {
                probe.ident=ids[i];
                visible+=menu_is_shown(&probe);
            }
            SYNCLOG("World boss test: visible dungeon menus %d, battle warning accepted %d",visible,
                (int)output_message(SMsg_BattleDeath,0));
        }
    }
    /* A lethal hit can land during the transformation howl. Stop only
     * that voice on each listener, leaving the defeat scream playing. */
    static TbBool heard_abyss_fight;
    if (heard_abyss_fight && phase == WBP_Loot && Non3DEmitter > 0)
    {
        const SoundSmplTblID howl = sound_manager_get_id("ABYSS_WOLF_HOWL");
        if (howl > 0)
            S3DDeleteSampleFromEmitter(Non3DEmitter, howl);
    }
    heard_abyss_fight = at_fight && phase == WBP_Fight && WB_BLACKGLASS;
    /* Keep the return timer accessible while collecting rewards. */
    const TbBool want_bar = world_boss_strip_clickable() && !(at_fight && phase == WBP_Fight);
    if (want_bar && !menu_is_active(GMnu_WORLD_BOSS_BAR))
        turn_on_menu(GMnu_WORLD_BOSS_BAR);
    else if (!want_bar && menu_is_active(GMnu_WORLD_BOSS_BAR))
        turn_off_menu(GMnu_WORLD_BOSS_BAR);
    if ((phase != WBP_Open || (wb_list_count() && game.world_boss_kind != wb_selected)) && menu_is_active(GMnu_WORLD_BOSS_PICK))
        turn_off_menu(GMnu_WORLD_BOSS_PICK);
    if (phase != WBP_Open)
    {
        /* (a lost fight makes the event ready again: this player may then be ready again) */
        wb_sent = false;
        wb_queue_n = 0;
        wb_leaving = false;
    }
    wb_pump_join();
    wb_test_join();
    wb_mouse_test();
    if (!at_fight && was_at_fight)
        wb_pan_arm = true;
    wb_pan_test();
    {
        /* The loading screen (world_curtain.c). On the way in: from the round's start until the boss is in the arena
           (the game state's boss thing is 0 until then), and after that for as long as this machine has not got the
           arena's ground yet (a joined machine gets it from the server). On the way home: WB_HOME_TURNS from the turn
           this keeper goes home (its fight is over, won or lost), and until its view is back at its Dungeon Heart. */
        const TbBool journey = at_fight && (phase == WBP_Fight) && (game.world_boss_thing == 0);
        if (journey && !was_journey)
        {
            world_curtain_raise(max((long)(GameTurnDelta)(game.world_boss_until - game.play_gameturn), 1L));
            SYNCLOG("World boss: this player is on its way to the arena");
        }
        if (!at_fight && was_at_fight)
            world_curtain_raise(WB_HOME_TURNS);
        world_curtain_hold(journey || (at_fight && camera_away && !camera_settled) || (!at_fight && camera_away));
        was_journey = journey;
    }
    /* Blackglass reserves its dialogue for the throne room. */
    wb_taunt_turn(at_fight && !WB_BLACKGLASS);
    /* the camera goes to the arena when this keeper's fight begins ... */
    if (at_fight && !was_at_fight)
    {
        MapSlabCoord cx, cy;
        if (world_engine_slab(WB_ARENA_X, WB_ARENA_Y, &cx, &cy) || world_engine_slab_unloaded(WB_ARENA_X, WB_ARENA_Y, &cx, &cy))
        {
            world_local_camera_to(subtile_coord_center(slab_subtile_center(cx)), subtile_coord_center(slab_subtile_center(cy+(WB_BLACKGLASS ? 28 : 0))));
            camera_away = true;
            camera_settled = false;
        }
        else
            return; /* not here yet: next turn */
    }
    if (at_fight && camera_away && !camera_settled)
    {
        MapSlabCoord cx, cy;
        if (world_engine_slab(WB_ARENA_X, WB_ARENA_Y, &cx, &cy))
        {
            /* The page becoming available used to undo the arrival view. */
            world_local_camera_to(subtile_coord_center(slab_subtile_center(cx)),
                subtile_coord_center(slab_subtile_center(cy+(WB_BLACKGLASS ? 28 : 0))));
            camera_settled = true;
            {
                /* test switch KFX_WORLD_BOSSZOOM="zoom,dx,dy" (zoom 520 far to 12000 near; dx, dy slabs from the
                   arena's middle): this machine's view of the arena, for a screenshot that shows the boss large */
                const char *v = getenv("KFX_WORLD_BOSSZOOM");
                struct UserState *ustate = get_user_state(get_my_user());
                long zoom = 0;
                int dx = 0, dy = 0;
                if ((v != NULL) && (sscanf(v, "%ld,%d,%d", &zoom, &dx, &dy) >= 1) && (zoom > 0) && !user_state_invalid(ustate))
                {
                    struct DungeonCamera pose = ustate->dungeon_camera;
                    pose.zoom[false] = (int32_t)zoom;
                    pose.x += dx * STL_PER_SLB * COORD_PER_STL;
                    pose.y += (dy-(WB_BLACKGLASS ? 28 : 0)) * STL_PER_SLB * COORD_PER_STL;
                    ustate->dungeon_camera = pose;
                    sync_local_camera_pose(get_my_user(), &pose);
                    SYNCLOG("World boss test: this machine's view zooms to %ld, %d slabs east and %d south of the middle", zoom, dx, dy);
                }
            }
            /* (test: the arena drawn black on a joined machine; its lights and map panel worked out again) */
            if (getenv("KFX_WORLD_BOSSLIGHT") != NULL)
            {
                light_stat_refresh();
                panel_map_update(slab_subtile(cx - WB_HALF_X - WB_WALL, 0), slab_subtile(cy - WB_HALF_Y - WB_WALL, 0),
                    (2 * (WB_HALF_X + WB_WALL) + 1) * STL_PER_SLB, (2 * (WB_HALF_Y + WB_WALL) + 1) * STL_PER_SLB);
                SYNCLOG("World boss test: lights and map refreshed");
            }
        }
    }
    /* ... and home when it is over for this keeper: the 30 seconds after the boss fell are up, or all its creatures
       have fallen (the fight may go on for other keepers) */
    if (!at_fight && was_at_fight && (phase != WBP_Waiting) && !game.world_boss_rep_grade[me])
    {
        message_add_fmt(MsgType_Blank, 0, "%s", world_text("Your creatures have fallen to the World Boss"));
        SYNCLOG("World boss: this player's creatures have all fallen: its view goes home");
    }
    {
        /* (for the loading screen's time this machine's view is put back at the Heart whenever it is found
           elsewhere: the server may have read a late packet of this machine's as a place near home, see wb_home_pin) */
        GameTurn home_until = wb_home_until;
        if (!at_fight && was_at_fight)
            home_until = game.play_gameturn + WB_HOME_TURNS;
        /* (2026-11-29, players: "loading a save game ... gets the camera stuck. Panning not working": this was a static
           of this function, kept through a load; a save from before the lost fight went back to a turn before its end,
           and the view was put back at the Heart every turn until the game caught up with it, hundreds of turns. It is
           reset with the event now, and a time further ahead than the way home's is a stale one.) */
        if (at_fight || ((GameTurnDelta)(home_until - game.play_gameturn) > WB_HOME_TURNS))
            home_until = 0;
        wb_home_until = home_until;
        const struct UserState *mine_state = get_user_state(get_my_user());
        const struct Thing *heart = ((me >= 0) && (me < PLAYERS_MAX)) ? find_players_dungeon_heart(me) : INVALID_THING;
        const TbBool homing = !at_fight && (home_until != 0) && ((GameTurnDelta)(home_until - game.play_gameturn) > 0);
        const TbBool off = homing && thing_exists(heart) && !user_state_invalid(mine_state) &&
            ((labs((long)mine_state->dungeon_camera.x - (long)heart->mappos.x.val) > COORD_PER_STL) ||
             (labs((long)mine_state->dungeon_camera.y - (long)heart->mappos.y.val) > COORD_PER_STL));
        if (!at_fight && (camera_away || off))
        {
            if (world_local_camera_to_heart())
                camera_away = false;
        }
    }
    if (at_fight && ((game.play_gameturn % 100) == 0) && ((getenv("KFX_WORLD_BOSSJOIN") != NULL) ||
        (getenv("KFX_WORLD_BOSSWATCH") != NULL)))
    {
        /* test log (with the join or the watch switch): does this machine have the arena's ground and the boss, and
           is its view inside the arena? */
        MapSlabCoord ax = 0, ay = 0;
        const TbBool page = world_engine_slab(WB_ARENA_X, WB_ARENA_Y, &ax, &ay);
        const struct UserState *ustate = get_user_state(get_my_user());
        int crs = 0;
        const struct StructureList *clist = get_list_for_thing_class(TCls_Creature);
        long guard = 0;
        for (ThingIndex i = clist->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
        {
            struct Thing *c = thing_get(i);
            if (thing_is_invalid(c))
                break;
            i = c->next_of_class;
            if (page && (abs((int)subtile_slab(c->mappos.x.stl.num) - (int)ax) < 20) &&
                (abs((int)subtile_slab(c->mappos.y.stl.num) - (int)ay) < 20))
                crs++;
        }
        const int cam_sx = user_state_invalid(ustate) ? -1 : (int)(ustate->dungeon_camera.x / COORD_PER_STL / 3);
        const int cam_sy = user_state_invalid(ustate) ? -1 : (int)(ustate->dungeon_camera.y / COORD_PER_STL / 3);
        SYNCLOG("World boss test: this machine: the arena's page %s (its middle at slab (%d,%d)), %d creatures in it, camera "
            "at slab (%d,%d)", page ? "here" : "missing", (int)ax, (int)ay, crs, cam_sx, cam_sy);
    }
    was_at_fight = at_fight;
}

/******************************************************************************/
/* Saving (XTR2 record BOS1): a head of fixed size, then each keeper's team (pick_n[p] thing indexes, 16 bits each,
   keeper by keeper), the real-time end of the countdown (8 bytes), and since version 0xB3 (2026-11-30) each pick's
   combat role (a byte each, in the teams' order). 0xB2 loads with no roles (the game's own combat). */
#define WB_SAVE_VERSION 0xB3
#define WB_SAVE_VERSION_NO_ROLES 0xB2
#pragma pack(1)
struct WbSaved {
    uint8_t version;                   /* WB_SAVE_VERSION (the first layout began with the phase, 0 to 3: it is not
                                          read, and the countdown starts anew) */
    uint8_t phase, kind, health, arena_cut;
    uint32_t number;
    int32_t until_in;                  /* turns from now */
    int32_t fight_age;                 /* turns since the fight began */
    uint32_t boss;
    uint8_t joined[PLAYERS_MAX];
    int32_t arena_x, arena_y;
    uint8_t care[PLAYERS_MAX], got_books[PLAYERS_MAX], got_box[PLAYERS_MAX];
    uint16_t loot[PLAYERS_MAX][4];
    uint8_t top[PLAYERS_MAX];
    uint16_t pick_n[PLAYERS_MAX];
};
#pragma pack()

void world_boss_reset(void)
{
    wb_tapped_event = -1; /* (this machine's strip and taunt were the last world's: 2026-12-09, audit 04-2) */
    wb_taunt_fight = 0;
    wb_taunt_at = 0;
    world_intimidate_reset(); /* (Intimidation's holds and pictures were the last world's) */
    world_consecrate_reset(); /* (and Consecrated Ground's circles) */
    world_resurrect_reset(); /* (and the Monks' Resurrections: orbs, the raised's glow, the dead written down) */
    wb_reset_clocks();
    wb_arena_cut = false;
    wb_boss_idx = 0;
    wb_travel = 0;
    wb_prep_stage = 0;
    wb_light_strip = 0;
    wb_waiting_apart = false;
    memset(wb_home_pin, 0, sizeof(wb_home_pin));
    world_curtain_reset();
    memset(wb_picks, 0, sizeof(wb_picks));
    memset(wb_pick_n, 0, sizeof(wb_pick_n));
    memset(wb_pend_n, 0, sizeof(wb_pend_n));
    memset(wb_pick_turn, 0, sizeof(wb_pick_turn));
    memset(wb_pick_role, 0, sizeof(wb_pick_role));
    memset(wb_pend_role, 0, sizeof(wb_pend_role));
    world_boss_roles_watch_reset();
    wb_fight_start = 0;
    wb_quiet_sum = -1;
    wb_quiet_since = game.play_gameturn;
    wb_sent = false;
    wb_queue_n = 0;
    was_at_fight = false;
    was_journey = false;
    camera_away = false;
    camera_settled = false;
    wb_home_until = 0;
    game.world_boss_phase = WBP_Waiting;
    game.world_boss_until = 0;
    game.world_boss_number = 0;
    game.world_boss_kind = 0;
    wb_selected = 0;
    wb_drawer = false;
    wb_slide = 0;
    memset(&wb, 0, sizeof(wb));
    game.world_boss_health = 0;
    game.world_boss_thing = 0;
    game.world_boss_hp = 0;
    game.world_boss_hp_max = 0;
    game.world_boss_wanted = 0;
    game.world_boss_arena_x = 0;
    game.world_boss_arena_y = 0;
    memset(game.world_boss_joined, 0, sizeof(game.world_boss_joined));
    memset(game.world_boss_loot, 0, sizeof(game.world_boss_loot));
    memset(wb_got_books, 0, sizeof(wb_got_books));
    memset(wb_got_box, 0, sizeof(wb_got_box));
    memset(wb_care, 0, sizeof(wb_care));
    memset(wb_top, 0, sizeof(wb_top));
}

size_t world_boss_save_size(void)
{
    if (game.world_boss_until == 0)
        return 0;
    size_t n = sizeof(struct WbSaved);
    for (int p = 0; p < PLAYERS_MAX; p++)
        n += (sizeof(uint16_t) + sizeof(uint8_t)) * min((size_t)wb_pick_n[p], (size_t)WB_TEAM_MAX); /* (index and role) */
    return n + sizeof(int64_t) + sizeof(wb) + sizeof(wb_due_utc); /* (and the real-time end of the countdown: 2026-11-28; older games don't read it) */
}

void world_boss_save(uint8_t *buf)
{
    struct WbSaved s;
    memset(&s, 0, sizeof(s));
    s.version = WB_SAVE_VERSION;
    s.phase = game.world_boss_phase;
    s.kind = game.world_boss_kind;
    s.health = game.world_boss_health;
    s.arena_cut = (uint8_t)((wb_arena_cut ? 1 : 0) | ((wb_travel & 3) << 1)); /* (and the journey's step) */
    s.number = game.world_boss_number;
    s.until_in = (int32_t)(GameTurnDelta)(game.world_boss_until - game.play_gameturn);
    s.fight_age = (int32_t)(GameTurnDelta)(game.play_gameturn - wb_fight_start);
    s.boss = wb_boss_idx;
    s.arena_x = game.world_boss_arena_x;
    s.arena_y = game.world_boss_arena_y;
    memcpy(s.care, wb_care, sizeof(s.care));
    memcpy(s.got_books, wb_got_books, sizeof(s.got_books));
    memcpy(s.got_box, wb_got_box, sizeof(s.got_box));
    for (int p = 0; p < PLAYERS_MAX; p++)
        for (int k = 0; k < 4; k++)
            s.loot[p][k] = game.world_boss_loot[p][k]; /* (the first four places: the record's own size) */
    memcpy(s.top, wb_top, sizeof(s.top));
    memcpy(s.joined, game.world_boss_joined, sizeof(s.joined));
    for (int p = 0; p < PLAYERS_MAX; p++)
        s.pick_n[p] = (uint16_t)min((int)wb_pick_n[p], WB_TEAM_MAX);
    memcpy(buf, &s, sizeof(s));
    uint8_t *at = buf + sizeof(s);
    for (int p = 0; p < PLAYERS_MAX; p++)
        for (int k = 0; k < (int)s.pick_n[p]; k++)
        {
            const uint16_t idx = (uint16_t)wb_picks[p][k];
            memcpy(at, &idx, sizeof(idx));
            at += sizeof(idx);
        }
    const int64_t due = (game.world_boss_phase == WBP_Waiting) ? wb_due_utc[0] : 0;
    memcpy(at, &due, sizeof(due));
    at += sizeof(due);
    for (int p = 0; p < PLAYERS_MAX; p++)
        for (int k = 0; k < (int)s.pick_n[p]; k++)
            *at++ = wb_pick_role[p][k];
    /* Optional BOS1 tail. Keep all seven ordinary drops, plus flying gems. */
    struct WbBattle state = wb;
    memcpy(state.loot, game.world_boss_loot, sizeof(state.loot));
    memcpy(at, &state, sizeof(state));
    memcpy(at+sizeof(state),wb_due_utc,sizeof(wb_due_utc));
}

TbBool world_boss_load(const uint8_t *buf, size_t len)
{
    world_boss_reset();
    struct WbSaved s;
    if ((len < sizeof(s)) || ((buf[0] != WB_SAVE_VERSION) && (buf[0] != WB_SAVE_VERSION_NO_ROLES)))
        return false;
    memcpy(&s, buf, sizeof(s));
    size_t teams = 0;
    for (int p = 0; p < PLAYERS_MAX; p++)
    {
        if (s.pick_n[p] > WB_TEAM_MAX)
            return false;
        teams += s.pick_n[p];
    }
    if (len < sizeof(s) + teams * sizeof(uint16_t))
        return false;
    game.world_boss_phase = (s.phase <= WBP_Loot) ? s.phase : WBP_Waiting;
    game.world_boss_kind = s.kind <= WB_ABYSS ? s.kind : 0;
    game.world_boss_health = s.health;
    wb_arena_cut = ((s.arena_cut & 1) != 0);
    wb_travel = (uint8_t)((s.arena_cut >> 1) & 3);
    if ((wb_travel > 2) || (s.phase != WBP_Fight))
        wb_travel = 0;
    game.world_boss_number = s.number;
    wb_legacy_due = game.world_boss_phase==WBP_Waiting ?
        (int64_t)time(NULL)+max(0,s.until_in)/20 : -1;
    game.world_boss_until = game.play_gameturn + (GameTurn)(GameTurnDelta)s.until_in;
    if (game.world_boss_until == 0)
        game.world_boss_until = 1;
    wb_fight_start = game.play_gameturn - (GameTurn)(GameTurnDelta)s.fight_age;
    wb_boss_idx = (ThingIndex)s.boss;
    game.world_boss_thing = ((game.world_boss_phase == WBP_Fight) && (wb_travel == 0)) ? wb_boss_idx : 0; /* (its health: the next turn) */
    game.world_boss_arena_x = s.arena_x;
    game.world_boss_arena_y = s.arena_y;
    memcpy(wb_care, s.care, sizeof(wb_care));
    memcpy(wb_got_books, s.got_books, sizeof(wb_got_books));
    memcpy(wb_got_box, s.got_box, sizeof(wb_got_box));
    memcpy(wb_top, s.top, sizeof(wb_top));
    memset(game.world_boss_loot, 0, sizeof(game.world_boss_loot));
    for (int p = 0; p < PLAYERS_MAX; p++)
        for (int k = 0; k < 4; k++)
            game.world_boss_loot[p][k] = s.loot[p][k];
    memcpy(game.world_boss_joined, s.joined, sizeof(s.joined));
    /* (the creation turns of the teams are not saved: not checked after a load) */
    const uint8_t *at = buf + sizeof(s);
    for (int p = 0; p < PLAYERS_MAX; p++)
    {
        wb_pick_n[p] = s.pick_n[p];
        for (int k = 0; k < (int)s.pick_n[p]; k++)
        {
            uint16_t idx;
            memcpy(&idx, at, sizeof(idx));
            at += sizeof(idx);
            wb_picks[p][k] = (ThingIndex)idx;
        }
    }
    /* the real-time end of the countdown (saved since 2026-11-28): the time the game was closed has passed too. Without
       it (an older save) the countdown goes on from the time it had left. */
    if (len >= (size_t)(at - buf) + sizeof(int64_t))
    {
        int64_t due;
        memcpy(&due, at, sizeof(due));
        if (game.world_boss_phase == WBP_Waiting && due>0)
            wb_legacy_due = due;
        at += sizeof(due);
        /* each pick's combat role (version 0xB3 on; an older save has none: the game's own combat) */
        if ((buf[0] == WB_SAVE_VERSION) && (len >= (size_t)(at - buf) + teams))
            for (int p = 0; p < PLAYERS_MAX; p++)
                for (int k = 0; k < (int)s.pick_n[p]; k++)
                    wb_pick_role[p][k] = (uint8_t)world_boss_role_valid(*at++);
    }
    const size_t battle_base = offsetof(struct WbBattle, impact_turn);
    if (len >= (size_t)(at - buf) + battle_base)
    {
        const size_t available = len - (size_t)(at - buf);
        const size_t before_keep = offsetof(struct WbBattle, abyss);
        const size_t before_guards = offsetof(struct WbBattle, extra_guardians);
        const size_t before_pursuit = offsetof(struct WbBattle, blocked_since);
        const size_t before_rooms = offsetof(struct WbBattle, rooms);
        const size_t before_throne = offsetof(struct WbBattle, chair);
        const size_t saved = available >= sizeof(wb) ? sizeof(wb) : available >= before_throne ? before_throne :
            available >= before_rooms ? before_rooms :
            available >= before_pursuit ? before_pursuit :
            available >= before_guards ? before_guards :
            available >= before_keep ? before_keep : battle_base;
        memcpy(&wb,at,saved);
        if (available>=sizeof(wb)+sizeof(wb_due_utc))
        {
            memcpy(wb_due_utc,at+sizeof(wb),sizeof(wb_due_utc));
            wb_legacy_due=0;
            for (int k=0;k<WORLD_BOSS_COUNT;++k)
                game.world_boss_cooldown[k]=wb_due_utc[k]<0 ? 0 : 1;
        }
        memcpy(game.world_boss_loot, wb.loot, sizeof(wb.loot));
    }
    if (teams > 0)
    {
        int roles[WBR_COUNT] = {0};
        for (int p = 0; p < PLAYERS_MAX; p++)
            for (int k = 0; k < (int)s.pick_n[p]; k++)
                roles[world_boss_role_valid(wb_pick_role[p][k])]++;
        SYNCLOG("World boss: loaded (record version %02X, phase %d): %d picks; roles: %d close, %d ranged, %d tank, %d support, "
            "%d none", (unsigned)buf[0], (int)game.world_boss_phase, (int)teams, roles[WBR_Close], roles[WBR_Ranged],
            roles[WBR_Tank], roles[WBR_Support], roles[WBR_None]);
    }
    wb_quiet_sum = -1;
    wb_quiet_since = game.play_gameturn;
    wb_pan_arm = true; /* (test KFX_WORLD_BOSSPAN) */
    return true;
}

/** The boss's health bar's foot (screen pixels) while it is drawn, else 0: the buffs row keeps below it. */
long world_boss_health_bar_bottom(void)
{
    if ((wbm_bar_drawn == 0) || ((unsigned long)LbTimerClock() - wbm_bar_drawn > 250UL))
        return 0;
    return wbm_bar_bottom_y;
}

/** Touch (Android, 2026-12-10): the picker's scroll bar at the point (screen pixels): a finger there drags it. */
TbBool world_boss_bar_at(long x, long y)
{
    for (int i = 0; i < ACTIVE_BUTTONS_COUNT; i++)
    {
        const struct GuiButton *gbtn = &active_buttons[i];
        if (((gbtn->flags & LbBtnF_Active) == 0) || (gbtn->draw_call != wb_scroll_draw) || (wb_list_n <= WB_ROWS))
            continue;
        if (!menu_is_shown(&active_menus[(unsigned char)gbtn->gmenu_idx]))
            continue;
        return (x >= gbtn->scr_pos_x - 8) && (x < gbtn->scr_pos_x + gbtn->width + 8) && (y >= gbtn->scr_pos_y) &&
            (y < gbtn->scr_pos_y + gbtn->height);
    }
    return false;
}

/******************************************************************************/
/* The Battle Report and the Defeated screen (2026-12-12), and this machine's commands to the server for them and the
   Players list */

static GameTurn wb_cmd_turn;
static uint8_t wb_rep_page;          /* this machine's Battle Report: 0 not shown, 1 its own, 2 everyone's, 3 closed */
static long wb_rep_event = -1;       /* the event it is for */
static unsigned long wb_rep_t0;      /* when its page began (real time, ms) */
static long wb_def_event = -1;       /* the event this keeper was Defeated at */
static unsigned long wb_def_t0;
static TbBool wb_def_clicked;
static int wb_ov_kind;               /* what is on the screen: 0 none, 1 the report's first page, 2 its second, 3 the
                                        Defeated prompt; its panel and button on the screen */
static int wb_ov_panel[4], wb_ov_btn[4], wb_ov_btn2[4]; /* (btn2: the Defeated prompt's Leave; btn its Spectate) */
static int wb_ov_spec[4];            /* "Tap Space to leave" at the foot of the screen while spectating (a tap leaves too) */
static TbBool wb_spec_sent;
static TbBool wb_ov_btn_live;        /* (the button can be clicked: the first page's appears at its animation's end) */
static struct UmHost wb_ov_host;

#define WB_REP_ROW_MS 900
#define WB_REP_FIRST_MS 400
#define WB_REP_COUNT_MS 700
#define WB_REP_STAMP_MS (WB_REP_FIRST_MS + 5 * WB_REP_ROW_MS + 200)
#define WB_REP_STAMP_LEN 420
#define WB_DEF_IN_MS 1000   /* (2026-12-12: "a fast invisible to visible transition ... like the names for the nine circles") */
#define WB_DEF_HOLD_MS 4000
#define WB_DEF_OUT_MS 600

static TbBool wb_send_cmd(int cmd, uint32_t par1)
{
    if (get_players_packet_action(get_my_player()) != PckA_None)
        return false;
    set_players_packet_action(get_my_player(), PckA_WorldBossJoin, par1, ((uint32_t)cmd << 16) | (0xFFu << 24), WB_KIND_BITS, 0);
    wb_cmd_turn = game.play_gameturn;
    return true;
}

/** The Players list's numbers as the server has them for this keeper. */
static uint32_t wb_lobby_word_server(PlayerNumber me)
{
    uint32_t w = (uint32_t)min((int)game.world_boss_lobby[me], 127) << 25;
    for (int r = WBR_Close; r < WBR_COUNT; r++)
        w |= (uint32_t)min((int)game.world_boss_lobby_roles[me][r], 31) << (5 * (r - WBR_Close));
    return (game.world_boss_lobby[me] != 0) ? w : 0;
}

/** Each turn: this machine's numbers for the Players list while its window is open (and 0 when it shuts: it leaves the
 *  list), the Battle Report closed, Return to Dungeon; each sent again after a second while the server has not taken
 *  it. */
static void wb_pump_cmds(void)
{
    const PlayerNumber me = my_player_number;
    if ((me < 0) || (me >= PLAYERS_MAX) || ((GameTurnDelta)(game.play_gameturn - wb_cmd_turn) < 10))
        return;
    if ((game.world_boss_phase == WBP_Open) && !wb_sent && !wb_leaving && !game.world_boss_joined[me])
    {
        {
            /* (another keeper came into the Players list: its share is smaller - the extra ones, last first, go) */
            int over = wb_ticked() - wb_team_limit();
            for (int k = wb_list_n - 1; (k >= 0) && (over > 0); k--)
                if (wb_list_on[k])
                {
                    wb_list_on[k] = 0;
                    over--;
                }
        }
        const uint32_t want = wb_lobby_word();
        if (want != wb_lobby_word_server(me))
        {
            wb_send_cmd(WBC_LOBBY, want);
            return;
        }
    }
    if ((wb_rep_page == 3) && (game.world_boss_phase == WBP_Loot) && (game.world_boss_rep_closed[me] == 0) &&
        ((GameTurnDelta)(game.play_gameturn - wb_cmd_turn) >= 20))
    {
        wb_send_cmd(WBC_REPORT_OK, 0);
        return;
    }
    if (wb_def_clicked && ((game.world_boss_defeated[me] == 1) || (game.world_boss_defeated[me] == 3)) &&
        ((GameTurnDelta)(game.play_gameturn - wb_cmd_turn) >= 20))
        wb_send_cmd(WBC_HOME, 0);
    else if (wb_spec_sent && !wb_def_clicked && (game.world_boss_defeated[me] == 1) &&
        ((GameTurnDelta)(game.play_gameturn - wb_cmd_turn) >= 20))
        wb_send_cmd(WBC_SPECTATE, 0);
}

static float wb_ease_out(float t)
{
    t = max(0.0f, min(t, 1.0f));
    return 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
}

static UiColour wb_grade_colour(char g, int a)
{
    switch (g)
    {
    case 'S': return UIC(255, 214, 90, a);
    case 'A': return UIC(120, 226, 110, a);
    case 'B': return UIC(96, 206, 224, a);
    case 'C': return UIC(150, 176, 255, a);
    case 'D': return UIC(224, 184, 120, a);
    case 'E': return UIC(236, 132, 60, a);
    default: return UIC(226, 52, 40, a);
    }
}

/** The overlays' scale: as the join window's (a unit no larger than the screen's height / 720 times UI_SCALE). */
static float wb_ov_scale(float w, float h, int *vx0, int *vy0, int *vw, int *vh)
{
    *vx0 = max((int)ui_safe_left, engine_window_reserved_left());
    *vy0 = ui_safe_top;
    *vw = max(64, ui_safe_right_edge() - *vx0);
    *vh = max(64, ui_safe_bottom_edge() - *vy0);
    float u = min((float)*vw * 0.94f / w, (float)*vh * 0.94f / h);
#ifndef __ANDROID__
    u = min(u, (float)MyScreenHeight / 720.0f * (float)ui_scale_percent / 100.0f);
#endif
    return max(0.4f, u);
}

static TbBool wb_ov_mouse_in(const int *r)
{
    const int mx = GetMouseX(), my = GetMouseY();
    return (r[2] > 0) && (mx >= r[0]) && (mx < r[0] + r[2]) && (my >= r[1]) && (my < r[1] + r[3]);
}

/** The report's first page: "Damage Dealt, Assisted, Healed, Deaths, Rating", top down, each number counting up from 0; then
 *  the grade's stamp, big to small; then Ok. */
static void wb_report_page1(unsigned long ms)
{
    const PlayerNumber me = my_player_number;
    const float PW = 440.0f, PH = 508.0f;
    int vx0, vy0, vw, vh;
    const float u = wb_ov_scale(PW, PH, &vx0, &vy0, &vw, &vh);
    const TbBool flat = um_host_flat();
    const struct UmStyle stv = {u, flat};
    const struct UmStyle *st = &stv;
    const int m = flat ? 0 : (int)ceilf(um_window_margin(st) * 0.6f);
    const int pw = (int)(PW * u + 0.5f), ph = (int)(PH * u + 0.5f);
    const int x = vx0 + (vw - pw) / 2, y = vy0 + (vh - ph) / 2;
    const int perf = max(0, (int)game.world_boss_rep_grade[me] - 1);
    const char g = wb_grade_letter(perf);
    const long values[5] = {game.world_boss_rep_dmg[me], game.world_boss_rep_assist[me], game.world_boss_rep_heal[me], game.world_boss_rep_deaths[me], perf};
    static const char *const labels[5] = {"Damage Dealt", "Assisted", "Healed", "Deaths", "Rating"};
    const TbBool done = (ms >= (unsigned long)(WB_REP_STAMP_MS + WB_REP_STAMP_LEN));
    wb_ov_panel[0] = x; wb_ov_panel[1] = y; wb_ov_panel[2] = pw; wb_ov_panel[3] = ph;
    wb_ov_btn[0] = x + (int)((PW * 0.5f - 75.0f) * u); wb_ov_btn[1] = y + (int)(452.0f * u);
    wb_ov_btn[2] = (int)(150.0f * u); wb_ov_btn[3] = (int)(38.0f * u);
    wb_ov_btn_live = done;
    const TbBool hot = done && wb_ov_mouse_in(wb_ov_btn);
    char key[160];
    snprintf(key, sizeof(key), "rep1 %.4f %d %d %lu %ld %ld %ld %ld %d %d", (double)u, pw, ph, done ? 999999UL : ms / 16UL, values[0], values[1],
        values[2], values[3], perf, (int)hot);
    wb_ov_host.name = "boss_report";
    wb_ov_host.slot = UmSl_BossWindow;
    #define RX(v) ((float)m + (v) * u)
    #define RS(v) ((v) * u)
    if (um_host_begin(&wb_ov_host, pw + 2 * m, ph + 2 * m, key))
    {
        const unsigned long t0 = (unsigned long)LbTimerClock();
        struct UiCanvas *c = &wb_ov_host.canvas;
        ui_canvas_clear(c);
        um_window(c, st, (float)m, (float)m, (float)(m + pw), (float)(m + ph));
        ui_text_box(c, UiF_Head, RS(26.0f), RX(20.0f), RX(16.0f), RS(PW - 40.0f), RS(36.0f), 1, UM_GOLD_HI, RS(1.6f), !flat, world_text("BATTLE REPORT"));
        um_rule(c, st, RX(22.0f), RX(60.0f), RX(PW - 22.0f));
        for (int i = 0; i < 5; i++)
        {
            const long at = (long)ms - (long)(WB_REP_FIRST_MS + i * WB_REP_ROW_MS);
            if (at < 0)
                break;
            const float in = wb_ease_out((float)at / 250.0f);
            const int a = (int)(255.0f * in);
            const float ry = 76.0f + 52.0f * (float)i + (1.0f - in) * 14.0f;
            um_card(c, st, RX(24.0f), RX(ry), RX(PW - 24.0f), RX(ry + 42.0f));
            ui_text_box(c, UiF_Body, RS(17.0f), RX(40.0f), RX(ry), RS(200.0f), RS(42.0f), 0, UIC(236, 220, 196, a), 0.0f, !flat, world_text(labels[i]));
            const float f = wb_ease_out((float)at / (float)WB_REP_COUNT_MS);
            const long shown = done ? values[i] : (long)((float)values[i] * f + 0.5f);
            char num[32];
            snprintf(num, sizeof(num), "%ld", shown);
            ui_text_box(c, UiF_Num, RS(20.0f), RX(PW - 240.0f), RX(ry), RS(200.0f), RS(42.0f), 2, UIC(255, 214, 140, a), 0.0f, !flat, num);
        }
        /* the stamp: from three times its size and clear, to its place and whole */
        const long sat = (long)ms - (long)WB_REP_STAMP_MS;
        if (sat >= 0)
        {
            const float f = done ? 1.0f : min(1.0f, (float)sat / (float)WB_REP_STAMP_LEN);
            const float k = f * f;
            const float scale = 3.0f - 2.0f * k;
            const int a = (int)(255.0f * min(1.0f, f * 1.6f));
            const float cx = PW * 0.5f, cy = 392.0f, half = 40.0f * scale;
            const float x0 = RX(cx - half), y0 = RX(cy - half), x1 = RX(cx + half), y1 = RX(cy + half);
            ui_fill_rrect(c, x0, y0, x1, y1, RS(12.0f * scale), UIC(30, 16, 10, (a * 200) / 255), UIC(14, 8, 5, (a * 220) / 255), false);
            ui_stroke_rrect(c, x0, y0, x1, y1, RS(12.0f * scale), max(1.0f, RS(3.0f * scale)), wb_grade_colour(g, a));
            char letter[2] = {g, 0};
            ui_text_box(c, UiF_Head, RS(58.0f * scale), x0, y0, x1 - x0, y1 - y0, 1, wb_grade_colour(g, a), 0.0f, !flat, letter);
        }
        if (done)
            um_button(c, st, RX(PW * 0.5f - 75.0f), RX(452.0f), RX(PW * 0.5f + 75.0f), RX(490.0f), UmB_Primary,
                hot ? UmS_Hot : UmS_Normal, RS(16.0f), world_text("Ok"));
        um_host_painted(&wb_ov_host, t0);
    }
    #undef RX
    #undef RS
    um_host_show(&wb_ov_host, x - m, y - m);
}

/** The report's second page: every keeper at the fight, its numbers and grade, the best first. */
static void wb_report_page2(void)
{
    const PlayerNumber me = my_player_number;
    const float PW = 710.0f, PH = 420.0f;
    int vx0, vy0, vw, vh;
    const float u = wb_ov_scale(PW, PH, &vx0, &vy0, &vw, &vh);
    const TbBool flat = um_host_flat();
    const struct UmStyle stv = {u, flat};
    const struct UmStyle *st = &stv;
    const int m = flat ? 0 : (int)ceilf(um_window_margin(st) * 0.6f);
    const int pw = (int)(PW * u + 0.5f), ph = (int)(PH * u + 0.5f);
    const int x = vx0 + (vw - pw) / 2, y = vy0 + (vh - ph) / 2;
    PlayerNumber order[PLAYERS_MAX];
    int n = 0;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
        if (game.world_boss_rep_grade[p] != 0)
            order[n++] = p;
    for (int i = 1; i < n; i++)
        for (int j = i; (j > 0) && (game.world_boss_rep_grade[order[j]] > game.world_boss_rep_grade[order[j - 1]]); j--)
        {
            const PlayerNumber t = order[j];
            order[j] = order[j - 1];
            order[j - 1] = t;
        }
    wb_ov_panel[0] = x; wb_ov_panel[1] = y; wb_ov_panel[2] = pw; wb_ov_panel[3] = ph;
    wb_ov_btn[0] = x + (int)((PW * 0.5f - 75.0f) * u); wb_ov_btn[1] = y + (int)(364.0f * u);
    wb_ov_btn[2] = (int)(150.0f * u); wb_ov_btn[3] = (int)(38.0f * u);
    wb_ov_btn_live = true;
    const TbBool hot = wb_ov_mouse_in(wb_ov_btn);
    char key[512];
    int kn = snprintf(key, sizeof(key), "rep2 %.4f %d %d %d", (double)u, pw, ph, (int)hot);
    for (int i = 0; (i < n) && (kn > 0) && (kn < (int)sizeof(key) - 64); i++)
    {
        const PlayerNumber p = order[i];
        kn += snprintf(key + kn, sizeof(key) - (size_t)kn, "|%d %ld %ld %ld %d %d %x", (int)p, (long)game.world_boss_rep_dmg[p],
            (long)game.world_boss_rep_assist[p], (long)game.world_boss_rep_heal[p], (int)game.world_boss_rep_deaths[p], (int)game.world_boss_rep_grade[p],
            (unsigned)um_hash("%s", wbm_player_name(p)));
    }
    wb_ov_host.name = "boss_report";
    wb_ov_host.slot = UmSl_BossWindow;
    #define RX(v) ((float)m + (v) * u)
    #define RS(v) ((v) * u)
    if (um_host_begin(&wb_ov_host, pw + 2 * m, ph + 2 * m, key))
    {
        const unsigned long t0 = (unsigned long)LbTimerClock();
        struct UiCanvas *c = &wb_ov_host.canvas;
        ui_canvas_clear(c);
        um_window(c, st, (float)m, (float)m, (float)(m + pw), (float)(m + ph));
        ui_text_box(c, UiF_Head, RS(26.0f), RX(20.0f), RX(16.0f), RS(PW - 40.0f), RS(36.0f), 1, UM_GOLD_HI, RS(1.6f), !flat, world_text("BATTLE REPORT"));
        um_rule(c, st, RX(22.0f), RX(60.0f), RX(PW - 22.0f));
        static const float cols[7] = {30.0f, 210.0f, 320.0f, 420.0f, 520.0f, 590.0f, 680.0f};
        static const char *const heads[6] = {"Player", "Damage Dealt", "Assisted", "Healed", "Deaths", "Rating"};
        for (int k = 0; k < 6; k++)
            ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, RS(13.0f), 0, RS(cols[k + 1] - cols[k] - 4), world_text(heads[k])),
                RX(cols[k]), RX(70.0f), RS(cols[k + 1] - cols[k]), RS(26.0f), (k == 0) ? 0 : 1, UM_GOLD,
                0.0f, !flat, world_text(heads[k]));
        for (int i = 0; (i < n) && (i < WB_PLAYERS_LIMIT + 1); i++)
        {
            const PlayerNumber p = order[i];
            const float ry = 102.0f + 50.0f * (float)i;
            if (p == me)
                ui_fill_rrect(c, RX(22.0f), RX(ry), RX(PW - 22.0f), RX(ry + 42.0f), flat ? 0.0f : RS(8.0f), UIC(150, 44, 20, 120),
                    UIC(80, 18, 10, 120), false);
            else
                um_card(c, st, RX(22.0f), RX(ry), RX(PW - 22.0f), RX(ry + 42.0f));
            char fit[40], num[24];
            const float nw = RS(cols[1] - cols[0] - 8.0f);
            ui_text_box(c, UiF_Body, RS(15.0f), RX(cols[0]), RX(ry), nw, RS(42.0f), 0, (p == me) ? UM_GOLD_HI : UM_BRIGHT, 0.0f, !flat,
                wbm_fit(wbm_player_name(p), UiF_Body, RS(15.0f), nw, fit, sizeof(fit)));
            const long v[4] = {game.world_boss_rep_dmg[p], game.world_boss_rep_assist[p], game.world_boss_rep_heal[p], game.world_boss_rep_deaths[p]};
            for (int k = 0; k < 4; k++)
            {
                snprintf(num, sizeof(num), "%ld", v[k]);
                ui_text_box(c, UiF_Num, RS(16.0f), RX(cols[1 + k]), RX(ry), RS(cols[2 + k] - cols[1 + k]), RS(42.0f), 1, UM_LIGHT, 0.0f,
                    !flat, num);
            }
            const int perf = max(0, (int)game.world_boss_rep_grade[p] - 1);
            const char g = wb_grade_letter(perf);
            snprintf(num, sizeof(num), "%c  %d", g, perf);
            ui_text_box(c, UiF_Head, RS(18.0f), RX(cols[5]), RX(ry), RS(cols[6] - cols[5]), RS(42.0f), 1, wb_grade_colour(g, 255), 0.0f,
                !flat, num);
        }
        um_button(c, st, RX(PW * 0.5f - 75.0f), RX(364.0f), RX(PW * 0.5f + 75.0f), RX(402.0f), UmB_Primary, hot ? UmS_Hot : UmS_Normal,
            RS(16.0f), world_text("Ok"));
        um_host_painted(&wb_ov_host, t0);
    }
    #undef RX
    #undef RS
    um_host_show(&wb_ov_host, x - m, y - m);
}

/** "Defeated" in the middle of the screen, in red, slowly from clear to whole; four seconds later it goes, and a prompt
 *  with Return to Dungeon comes. */
static void wb_defeated_draw(unsigned long ms)
{
    const unsigned long gone = WB_DEF_IN_MS + WB_DEF_HOLD_MS + WB_DEF_OUT_MS;
    const float PW = ms < gone ? 640.0f : 420.0f, PH = ms < gone ? 160.0f : 190.0f;
    int vx0, vy0, vw, vh;
    const float u = wb_ov_scale(PW, PH, &vx0, &vy0, &vw, &vh);
    const TbBool flat = um_host_flat();
    const struct UmStyle stv = {u, flat};
    const struct UmStyle *st = &stv;
    const int m = flat ? 0 : (int)ceilf(um_window_margin(st) * 0.6f);
    const int pw = (int)(PW * u + 0.5f), ph = (int)(PH * u + 0.5f);
    const int x = vx0 + (vw - pw) / 2, y = vy0 + (vh - ph) / 2;
    wb_ov_panel[0] = x; wb_ov_panel[1] = y; wb_ov_panel[2] = (ms < gone) ? 0 : pw; wb_ov_panel[3] = ph;
    wb_ov_btn[0] = x + (int)((PW * 0.5f - 190.0f) * u); wb_ov_btn[1] = y + (int)(122.0f * u);
    wb_ov_btn[2] = (int)(180.0f * u); wb_ov_btn[3] = (int)(40.0f * u);
    wb_ov_btn2[0] = x + (int)((PW * 0.5f + 10.0f) * u); wb_ov_btn2[1] = wb_ov_btn[1];
    wb_ov_btn2[2] = wb_ov_btn[2]; wb_ov_btn2[3] = wb_ov_btn[3];
    wb_ov_btn_live = (ms >= gone);
    if (!wb_ov_btn_live)
    {
        wb_ov_btn[2] = 0;
        wb_ov_btn2[2] = 0;
    }
    const TbBool hot = wb_ov_btn_live && wb_ov_mouse_in(wb_ov_btn);
    const TbBool hot2 = wb_ov_btn_live && wb_ov_mouse_in(wb_ov_btn2);
    int a = 255;
    if (ms < WB_DEF_IN_MS)
        a = (int)(255.0f * (float)ms / (float)WB_DEF_IN_MS);
    else if ((ms >= WB_DEF_IN_MS + WB_DEF_HOLD_MS) && (ms < gone))
        a = (int)(255.0f * (1.0f - (float)(ms - WB_DEF_IN_MS - WB_DEF_HOLD_MS) / (float)WB_DEF_OUT_MS));
    char key[96];
    snprintf(key, sizeof(key), "def %.4f %d %d %d %d %d %d", (double)u, pw, ph, (ms < gone) ? a : 300, (int)(ms >= gone), (int)hot,
        (int)hot2);
    wb_ov_host.name = "boss_defeated";
    wb_ov_host.slot = UmSl_BossWindow;
    #define RX(v) ((float)m + (v) * u)
    #define RS(v) ((v) * u)
    if (um_host_begin(&wb_ov_host, pw + 2 * m, ph + 2 * m, key))
    {
        const unsigned long t0 = (unsigned long)LbTimerClock();
        struct UiCanvas *c = &wb_ov_host.canvas;
        ui_canvas_clear(c);
        if (ms < gone)
        {
            /* (in Impact: the user's font, fxdata/ui_impact.ttf or Windows' own; large, red, with a dark edge) */
            ui_text_box(c, UiF_Impact, RS(112.0f), RX(0.0f) + RS(3.0f), RX(0.0f) + RS(4.0f), RS(PW), RS(PH), 1,
                UIC(0, 0, 0, (a * 200) / 255), 0.0f, false, world_text("DEFEATED"));
            ui_text_box(c, UiF_Impact, RS(112.0f), RX(0.0f), RX(0.0f), RS(PW), RS(PH), 1, UIC(214, 30, 24, a), 0.0f, false, world_text("DEFEATED"));
        } else
        {
            um_window(c, st, (float)m, (float)m, (float)(m + pw), (float)(m + ph));
            ui_text_box(c, UiF_Head, RS(26.0f), RX(20.0f), RX(18.0f), RS(PW - 40.0f), RS(36.0f), 1, UIC(226, 52, 40, 255), RS(1.0f), !flat,
                world_text("Defeated"));
            {
                /* (two lines: the box doesn't wrap) */
                const char *l1 = world_text("All your creatures have fallen. You gain nothing."), *l2 = world_text("Watch the rest of the fight, or go home.");
                const float tpx = min(ui_text_fit(UiF_Body, RS(15.0f), 0.0f, RS(PW - 40.0f), l1),
                    ui_text_fit(UiF_Body, RS(15.0f), 0.0f, RS(PW - 40.0f), l2));
                ui_text_box(c, UiF_Body, tpx, RX(20.0f), RX(58.0f), RS(PW - 40.0f), RS(24.0f), 1, UM_LIGHT, 0.0f, !flat, l1);
                ui_text_box(c, UiF_Body, tpx, RX(20.0f), RX(82.0f), RS(PW - 40.0f), RS(24.0f), 1, UM_LIGHT, 0.0f, !flat, l2);
            }
            um_button(c, st, RX(PW * 0.5f - 190.0f), RX(122.0f), RX(PW * 0.5f - 10.0f), RX(162.0f), UmB_Normal,
                hot ? UmS_Hot : UmS_Normal, RS(16.0f), world_text("Spectate"));
            um_button(c, st, RX(PW * 0.5f + 10.0f), RX(122.0f), RX(PW * 0.5f + 190.0f), RX(162.0f), UmB_Primary,
                hot2 ? UmS_Hot : UmS_Normal, RS(16.0f), world_text("Leave"));
        }
        um_host_painted(&wb_ov_host, t0);
    }
    #undef RX
    #undef RS
    um_host_show(&wb_ov_host, x - m, y - m);
}

/** "Tap Space to leave" at the foot of the screen while this Defeated keeper watches (a click or tap on it leaves too). */
static struct UmHost wb_spec_host;
static void wb_spectate_draw(void)
{
    const float PW = 360.0f, PH = 44.0f;
    int vx0, vy0, vw, vh;
    const float u = min(wb_ov_scale(PW * 2.6f, PH * 14.0f, &vx0, &vy0, &vw, &vh) * 1.0f, (float)vw / (PW + 20.0f));
    const TbBool flat = um_host_flat();
    const struct UmStyle stv = {u, flat};
    const struct UmStyle *st = &stv;
    const int m = flat ? 0 : (int)ceilf(um_window_margin(st) * 0.6f);
    const int pw = (int)(PW * u + 0.5f), ph = (int)(PH * u + 0.5f);
    int foot = vy0 + vh - (int)(70.0f * u);
    {
        /* (above the level's message box while it shows, as Past Lives' panel) */
        const MenuNumber mn = menu_id_to_number(GMnu_TEXT_INFO);
        const struct GuiMenu *bm = (mn >= 0) ? get_active_menu(mn) : NULL;
        if ((bm != NULL) && menu_is_shown(bm) && (bm->pos_y > vy0 + 160) && (bm->pos_y - 8 < foot))
            foot = bm->pos_y - 8;
    }
    const int x = vx0 + (vw - pw) / 2, y = foot - ph;
    wb_ov_spec[0] = x; wb_ov_spec[1] = y; wb_ov_spec[2] = pw; wb_ov_spec[3] = ph;
    const TbBool hot = wb_ov_mouse_in(wb_ov_spec);
    char key[64];
    snprintf(key, sizeof(key), "spec %.4f %d %d %d", (double)u, pw, ph, (int)hot);
    wb_spec_host.name = "boss_spectate";
    wb_spec_host.slot = UmSl_BossWindow;
    if (um_host_begin(&wb_spec_host, pw + 2 * m, ph + 2 * m, key))
    {
        const unsigned long t0 = (unsigned long)LbTimerClock();
        struct UiCanvas *c = &wb_spec_host.canvas;
        ui_canvas_clear(c);
        um_window(c, st, (float)m, (float)m, (float)(m + pw), (float)(m + ph));
#ifdef KFX_ANDROID
        const char *line = world_text("Spectating - tap here to leave");
#else
        const char *line = world_text("Spectating - tap Space to leave");
#endif
        ui_text_box(c, UiF_Body, 17.0f * u, (float)m, (float)m, (float)pw, (float)ph, 1, hot ? UM_BRIGHT : UM_LIGHT, 0.0f, !flat,
            line);
        um_host_painted(&wb_spec_host, t0);
    }
    um_host_show(&wb_spec_host, x - m, y - m);
}

static void wb_overlays_draw(void)
{
    wb_ov_kind = 0;
    wb_ov_panel[2] = 0;
    wb_ov_btn[2] = 0;
    if (!world_endless_active() || netstate_dedicated())
        return;
    const PlayerNumber me = my_player_number;
    if ((me < 0) || (me >= PLAYERS_MAX))
        return;
    const unsigned long now = (unsigned long)LbTimerClock();
    const long event = (long)game.world_boss_number;
    wb_ov_spec[2] = 0;
    /* Defeated: from the turn this keeper's creatures have all fallen until it goes home; Spectate keeps it watching
       (2026-12-12, the user: "Give them a prompt 'Spectate' and 'Leave' ... 'Tap Space to leave'") */
    if (((game.world_boss_phase == WBP_Fight) || (game.world_boss_phase == WBP_Loot)) && (game.world_boss_joined[me] == 1) &&
        ((game.world_boss_defeated[me] == 1) || (game.world_boss_defeated[me] == 3)))
    {
        if (wb_def_event != event)
        {
            wb_def_event = event;
            wb_def_t0 = now;
            wb_def_clicked = false;
            wb_spec_sent = false;
            SYNCLOG("World boss: this player is Defeated");
        }
        if (wb_def_clicked)
            return;
        if ((game.world_boss_defeated[me] == 3) || wb_spec_sent)
        {
            wb_ov_kind = 4;
            wb_spectate_draw();
        } else
        {
            wb_ov_kind = 3;
            wb_defeated_draw(now - wb_def_t0);
        }
        return;
    }
    if ((game.world_boss_phase != WBP_Loot) || (game.world_boss_joined[me] != 1) || (game.world_boss_rep_grade[me] == 0) ||
        (game.world_boss_defeated[me] != 0))
    {
        if (game.world_boss_phase != WBP_Loot)
            wb_rep_page = 0;
        return;
    }
    const int remaining=wb_before_report();
    if (remaining)
    {
        if (remaining<=WB_CLEARED_TURNS)
            world_circles_draw_cleared(WB_CLEARED_TURNS-remaining,WB_CLEARED_TURNS);
        return;
    }
    if (wb_rep_event != event)
    {
        wb_rep_event = event;
        wb_rep_page = 1;
        wb_rep_t0 = now;
        SYNCLOG("World boss: this player's Battle Report: rating %d", (int)game.world_boss_rep_grade[me] - 1);
    }
    if (wb_rep_page == 1)
    {
        wb_ov_kind = 1;
        wb_report_page1(now - wb_rep_t0);
    } else if (wb_rep_page == 2)
    {
        wb_ov_kind = 2;
        wb_report_page2();
    }
}

static TbBool wb_overlay_on(void)
{
    return wb_ov_kind != 0;
}

/** The Battle Report's or Defeated's panel under the pointer (the game's tooltips and the Hand stay off it). */
TbBool world_boss_overlay_mouse_over(void)
{
    if (wb_ov_kind == 0)
        return false;
    return wb_ov_mouse_in(wb_ov_panel) || wb_ov_mouse_in(wb_ov_btn) || ((wb_ov_kind == 3) && wb_ov_mouse_in(wb_ov_btn2)) ||
        ((wb_ov_kind == 4) && wb_ov_mouse_in(wb_ov_spec));
}

TbBool world_boss_overlay_inputs(void)
{
    {
        /* test switch KFX_WORLD_BOSSDEFEAT="S[,L]" (2026-12-12): S seconds after the Defeated prompt's buttons show, Spectate is
           chosen; L seconds into spectating, Space is pressed */
        static int on = -1;
        static long spec_ms = 0, leave_ms = -1;
        static unsigned long seen3 = 0, seen4 = 0;
        if (on < 0)
        {
            const char *v = getenv("KFX_WORLD_BOSSDEFEAT");
            on = (v != NULL) ? 1 : 0;
            if (on)
            {
                spec_ms = atol(v) * 1000L;
                const char *c = strchr(v, ',');
                leave_ms = (c != NULL) ? atol(c + 1) * 1000L : -1;
            }
        }
        if (on)
        {
            const unsigned long now = (unsigned long)LbTimerClock();
            if ((wb_ov_kind == 3) && wb_ov_btn_live && !wb_spec_sent)
            {
                if (seen3 == 0)
                    seen3 = now;
                if (now - seen3 >= (unsigned long)spec_ms)
                {
                    wb_spec_sent = true;
                    wb_send_cmd(WBC_SPECTATE, 0);
                    SYNCLOG("World boss: defeat test: Spectate chosen");
                }
            }
            if ((wb_ov_kind == 4) && (leave_ms >= 0) && !wb_def_clicked)
            {
                if (seen4 == 0)
                    seen4 = now;
                if (now - seen4 >= (unsigned long)leave_ms)
                {
                    lbKeyOn[KC_SPACE] = 1;
                    SYNCLOG("World boss: defeat test: Space pressed while spectating");
                }
            }
        }
    }
    if ((wb_ov_kind == 4) && is_key_pressed(KC_SPACE, KMod_DONTCARE))
    {
        /* (spectating: Space goes home) */
        clear_key_pressed(KC_SPACE);
        wb_def_clicked = true;
        wb_send_cmd(WBC_HOME, 0);
        SYNCLOG("World boss: this player leaves the fight it watched (Space)");
        return true;
    }
    if ((wb_ov_kind == 0) || !left_button_released)
        return false;
    if (wb_ov_kind == 4)
    {
        if (!wb_ov_mouse_in(wb_ov_spec))
            return false;
        left_button_released = 0;
        left_button_clicked = 0;
        wb_def_clicked = true;
        wb_send_cmd(WBC_HOME, 0);
        SYNCLOG("World boss: this player leaves the fight it watched");
        return true;
    }
    const TbBool on_btn2 = (wb_ov_kind == 3) && wb_ov_btn_live && wb_ov_mouse_in(wb_ov_btn2);
    const TbBool on_btn = wb_ov_btn_live && wb_ov_mouse_in(wb_ov_btn), on_panel = wb_ov_mouse_in(wb_ov_panel);
    if (!on_btn && !on_btn2 && !on_panel)
        return false;
    left_button_released = 0;
    left_button_clicked = 0;
    const unsigned long now = (unsigned long)LbTimerClock();
    switch (wb_ov_kind)
    {
    case 1:
        if (!on_btn)
        {
            /* (a click on the report before its end: the rest at once) */
            if (now - wb_rep_t0 < (unsigned long)(WB_REP_STAMP_MS + WB_REP_STAMP_LEN))
                wb_rep_t0 = now - (unsigned long)(WB_REP_STAMP_MS + WB_REP_STAMP_LEN);
            break;
        }
        wb_rep_page = 2;
        break;
    case 2:
        if (!on_btn)
            break;
        wb_rep_page = 3;
        wb_send_cmd(WBC_REPORT_OK, 0);
        SYNCLOG("World boss: this player closed its Battle Report");
        break;
    case 3:
        if (on_btn2)
        {
            wb_def_clicked = true;
            wb_send_cmd(WBC_HOME, 0);
            SYNCLOG("World boss: this player returns to its dungeon (Defeated: Leave)");
        } else if (on_btn)
        {
            wb_spec_sent = true;
            wb_send_cmd(WBC_SPECTATE, 0);
            SYNCLOG("World boss: this player spectates (Defeated: Spectate)");
        }
        break;
    default:
        break;
    }
    return true;
}
