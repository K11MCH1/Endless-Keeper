/******************************************************************************/
/** @file world_stream.c
 *     Endless world: a fixed-size map window that slides over a generated world.
 * @par Purpose:
 *     See world_stream.h. The window is WORLD_WINDOW_CHUNKS x WORLD_WINDOW_CHUNKS chunks of 16x16 slabs
 *     plus a one-slab rock frame: engine slab (ex, ey) is world slab (16*origin_cx + ex - 1, ...).
 *     Chunks that leave the window are frozen into the chunk store (every chunk that was ever loaded is
 *     stored; only never-loaded chunks come from the generator). The minimap draws dropped chunks from the
 *     map memory: the panel colour codes the chunk had when it left.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_text.h"
#include <limits.h>
#include <time.h>
#include "world_stream.h"
#include "kfx/LocalPerformance.h"
#include "world_grade.h"
#include "replay_rewind.h"
#include "chat_box.h"
#include "world_shift.h"
#include "world_gen.h"
#include "sounds.h"
#include "world_daynight.h"
#include "world_siegecamp.h"
#include "world_siege_roles.h"
#include "world_wild.h"
#include "world_ice.h"
#include "world_ruletest.h"
#include "world_circles.h"
#include "world_misdeeds.h"
#include "world_torture.h"
#include "world_champion.h"

#include <string.h>
#include <stdlib.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <math.h>
#include <zlib.h>

#include "bflib_basics.h"
#include "bflib_datetm.h"
#include "kfx/platform/SaveTrace.h"
#include "bflib_keybrd.h"
#include "game_legacy.h"
#include "globals.h"
#include "creature_shadow.h"
#include <stddef.h>
#include "world_genahead.h"
#include "map_data.h"
#include "map_blocks.h"
#include "map_columns.h"
#include "slab_data.h"
#include "room_data.h"
#include "room_util.h"
#include "thing_data.h"
#include "thing_list.h"
#include "thing_objects.h"
#include "thing_creature.h"
#include "thing_doors.h"
#include "thing_traps.h"
#include "thing_factory.h"
#include "creature_control.h"
#include "creature_states.h"
#include "creature_battle.h"
#include "config_creature.h"
#include "config_objects.h"
#include "config_trapdoor.h"
#include "config_terrain.h"
#include "config_rules.h"
#include "dungeon_data.h"
#include "player_data.h"
#include "player_utils.h"
#include "player_computer.h"
#include "player_instances.h"
#include "game_loop.h"
#include "player_complookup.h"
#include "power_hand.h"
#include "frontmenu_ingame_map.h"
#include "kfx/save/SaveManager.h"
#include "local_camera.h"
#include "gui_parchment.h"
#include "bflib_video.h"
#include "bflib_planar.h"
#include "engine_camera.h"
#include "packets.h"
#include "tasks_list.h"
#include "world_pages.h"
#include "world_menu.h"
#include "kfx_jobs.h"
#include "replay.h"
#include "kfx/save/core/save_codec.h"
#include "../deps/zstd/zstd.h"
#include "kfx/save/core/save_schema.h"
#include "kfx/save/core/schema/save_tables_decl.h"
#include "map_ceiling.h"
#include "ariadne_update.h"
#include "ariadne.h"
#include "ariadne_tringls.h"
#include "ariadne_points.h"
#include "light_data.h"
#include "thing_stats.h"
#include "keeperfx.hpp"
#include "thing_navigate.h"
#include "room_lair.h"
#include "net_game.h"
#include "world_colours.h"
#include "scrcapt.h"
#include "custom_sprites.h"
#include "config_spritecolors.h"
#include "room_workshop.h"
#include "config_magic.h"
#include "creature_states_lair.h"
#include "net_state.h"
#include "world_progress.h"
#include "world_outpost.h"
#include "world_forest.h"
#include "creature_cube.h"
#include "world_setpiece.h"
#include "thing_effects.h"
#include "config_effects.h"
#include "power_specials.h"
#include "net_spectator.h"
#include "roomspace_input.h"
#include "frontmenu_ingame_tabs.h"
#include "frontend.h"
#include "gui_frontmenu.h"
#include "creature_instances.h"
#include "thing_corpses.h"
#include "creature_jobs.h"
#include "room_jobs.h"
#include "creature_states_hero.h"
#include "server_admin.h"
#include "net_exchange_common.h"
#include "world_caretaker.h"
#include "world_attract.h"
#include "kfx_deflate.h"
#include "net_secure.h"
#define XXH_INLINE_ALL
#include "../deps/xxhash/xxhash.h"
#include "world_boss.h"
#include "world_faction_pick.h"
#include "world_risen.h"
#include "world_truce.h"
#include "world_game_rules.h"
#include "world_dm_arena.h"
#include "world_deathmatch.h"
#include "world_debug_menu.h"
#include "world_defectors.h"
#include "world_crusade.h"
#include "world_alarm.h"
#include "world_pools.h"
#include "room_entrance.h"
#include "world_progress.h"
#include "world_creature_window.h"
#include "world_storage.h"
#include "world_sword.h"
#include "world_hand.h"
#include "world_watchfire.h"
#include "world_dark.h"
#include "world_migrate.h"
#include "world_fill.h"
#include "world_expedition.h"
#include "world_keeper_panel.h"
#include "world_level_window.h"
#include "world_keeper_ai.h"
#include "world_assist.h"
#include "world_aih.h"
#include "world_layout.h"
#include "world_rivals.h"
#include "world_consecrate.h"
#include "world_keepsake.h"
#include "world_resurrect.h"
#include "world_pentagram.h"
#include "world_pentagram_screen.h"
#include "world_reaper.h"
#include "world_social.h"
#include "world_workshop.h"
#include "creature_graphics.h"
#include "world_rules.h"
#include "world_threat.h"
#include "builtin_server.h"
#include "world_online.h"
#include "creature_weapon.h"
#include "creature_batform.h"
#include "creature_submerge.h"
#include "thing_shots.h"
#include "world_vault.h"
#include "world_crowns.h"
#include "world_seek.h"
#include "world_archive.h"
#include "dm_lobby.h"
#include "online_host.h"
#include "dm_report.h"
#include "world_undead.h"
#include "post_inc.h"

/******************************************************************************/
#define WORLD_MFLG_DEADBACKTOPOOL 0x08 /* MFlg_DeadBackToPool, keeperfx.hpp */

/* map_blocks.c, not in its header */
void remove_block_from_map_element(MapSubtlCoord stl_x, MapSubtlCoord stl_y);
void place_single_slab_type_on_map(SlabKind slbkind, MapSlabCoord slb_x, MapSlabCoord slb_y, PlayerNumber plyr_idx);
void delete_attached_lights_on_slab(MapSlabCoord slb_x, MapSlabCoord slb_y);
#define CHUNK_STL WORLD_CHUNK_SUBTILES
#define CHUNK_STL_CELLS (CHUNK_STL * CHUNK_STL)
#define WORLD_REC_MAGIC_V1 0x314B4357u /* "WCK1": no slab textures */
#define WORLD_REC_MAGIC_V2 0x324B4357u /* "WCK2": with slab textures */
#define WORLD_REC_MAGIC_V3 0x334B4357u /* "WCK3": with slab textures and dig orders */
#define WORLD_REC_MAGIC_V4 0x344B4357u /* "WCK4": revealed flags and dig orders, 16 bits (players 0-15) */
#define WORLD_REC_MAGIC_V5 0x354B4357u /* "WCK5": revealed flags and dig orders as player sets of n 32-bit words */
#define WORLD_REC_MAGIC 0x364B4357u /* "WCK6" (2026-11-09): as WCK5, owners coded for 104 players (humans 152 + player;
                                       before: 0xF0 + player, which wrapped from player 16 on) */
#define WORLD_BLOB_MAGIC 0x31444C57u /* "WLD1" */
#define WORLD_PORTALS_MAGIC 0x31545250u /* "PRT1": optional section after the chunk tables */
#define WORLD_PAGES_MAGIC 0x31534750u /* "PGS1": paged mode only, after the portals: the loaded chunk pages (raw) */
#define WORLD_PAGES2_MAGIC 0x32534750u /* "PGS2": the same, field by field through the save schema */
#define WORLD_PROGRESS_MAGIC 0x31475250u /* "PRG1": optional: the research-book progression */
#define WORLD_STAMPS_MAGIC 0x314D5453u /* "STM1": optional: the start dungeons of the other human seats */
#define WORLD_EXTRA_MAGIC 0x31525458u /* "XTR1": optional, last: lair waits and keepers' last-near turns */
#define WORLD_KEYS_MAGIC 0x31594B50u /* "PKY1": optional, last: each seat's owner (its reconnect token), the server's */
#define WORLD_HEARTS_MAGIC 0x315A4648u /* "HFZ1": optional, after the progression: heart-frozen bits of players 8-15 */
#define WORLD_HEARTS2_MAGIC 0x325A4648u /* "HFZ2": in its place: the players with frozen hearts (u8 words, the words) */
#define WORLD_LEVELS_MAGIC 0x31564C50u /* "PLV1": optional, before the seats' owners: the players' XP (player levels) */
#define WORLD_OUTPOSTS_MAGIC 0x3153504Fu /* "OPS1": optional, after PLV1: what happened to the heroes outposts */
#define WORLD_STARTGOLD_MAGIC 0x31594D53u /* "SMY1": optional, after OPS1: the gold seats that join get */
#define WORLD_RAIDS_MAGIC 0x31534452u /* "RDS1": optional, after SMY1: the hero raids going on */
#define WORLD_STATS_MAGIC 0x31545350u /* "PST1": optional, after PKY1 (last): the players' records (server console) */
#define WORLD_PERKS_MAGIC 0x314B5250u /* "PRK1": optional, after PST1 (last): the players' passive upgrades, by token */
#define WORLD_SKEY_MAGIC 0x3159454Bu /* "KEY1": optional, after PRK1 (last): the world's key, secret half (net_secure.c) */
#define WORLD_COOP_MAGIC 0x31504F43u /* "COP1": optional, after KEY1 (last): the allied pairs of a party (co-op) */
#define WORLD_EXTRAS_MAGIC 0x32525458u /* "XTR2" (not XTR1: that is the lair waits' section above; audit 2026-11-11):
                                          optional, the very last: tagged records (tag, length, bytes) of later
                                          systems, so that one more never needs a place in this order. Game state:
                                          also in a resync. Unknown tags are skipped. */
#define WORLD_EXTRA_MISDEEDS 0x3144534Du /* "MSD1": the creatures' Misdeeds records */
#define WORLD_EXTRA_WILD 0x31544257u   /* "WBT1": the wild packs' burrows and tunnels */
#define WORLD_EXTRA_RAIDS 0x31584452u  /* "RDX1": the raids' owed first raid and fleeing clock */
#define WORLD_EXTRA_THREAT 0x31524854u /* "THR1": the raids' threat budget per player (world_daynight.c, 2026-11-18) */
#define WORLD_EXTRA_AMENITY 0x31584D41u /* "AMX1": Amenity Mastery's bars */
#define WORLD_EXTRA_GROWTH 0x31474C53u  /* "SLG1": since when each computer keeper is left alone (slow growth) */
#define WORLD_EXTRA_CIRCLES 0x31524943u /* "CIR1": the circles each keeper has breached (world_circles.c) */
#define WORLD_EXTRA_SWORD 0x31445753u   /* "SWD1": guests invited to lead raids, their tallies (world_sword.c) */
#define WORLD_EXTRA_POOLS 0x31504C50u   /* "PLP1": each keeper's creature pool (world_pools.c) */
#define WORLD_EXTRA_SEATDAYS 0x31594453u /* "SDY1": the day each keeper's dungeon began (world_daynight.c) */
#define WORLD_EXTRA_BOSS 0x31534F42u     /* "BOS1": World Bosses: the schedule, who joined, the boss, the arena */
#define WORLD_EXTRA_RISEN 0x31534952u    /* "RIS1": the last day's corpses and deaths that raise Vampires, Skeletons, Ghosts (world_risen.c) */
#define WORLD_EXTRA_STORAGE 0x31525453u  /* "STR1": the loot registry (world_storage.c) */
#define WORLD_EXTRA_GAMERULES 0x314C5247u /* "GRL1": the world's own Game Rules, chosen on Create World (world_game_rules.c) */
#define WORLD_EXTRA_TRUCE 0x31435254u    /* "TRC1": friendly fire between keepers who are allied or truced (world_truce.c) */
#define WORLD_EXTRA_DEFECTORS 0x31464544u /* "DEF1": each defector's line: the keeper it left, why, the day */
#define WORLD_EXTRA_CRUSADE 0x31535243u  /* "CRS1": the Crusade roads */
#define WORLD_EXTRA_ALARM 0x314D4C41u    /* "ALM1": Alarm Bells: each keeper's alarms, the razed fortresses */
#define WORLD_EXTRA_KEEPERAI 0x3149414Bu /* "KAI1": the enemy keepers' brain (world_keeper_ai.c) */
#define WORLD_EXTRA_FIRES 0x31524657u    /* "WFR1": the watchfires (world_watchfire.c) */
#define WORLD_EXTRA_DARK 0x314B5244u     /* "DRK1": untended floor's neglect (world_dark.c) */
#define WORLD_EXTRA_RECORD 0x32434552u   /* "REC2": the Keeper panel's statistics (world_progress.c) */
#define WORLD_EXTRA_MIGRATE 0x3147494Du  /* "MIG1": Move The Heart (world_migrate.c) */
#define WORLD_EXTRA_PENTAGRAM 0x31544E50u /* "PNT1": the seats' Pentagrams (world_pentagram.c) */
#define WORLD_EXTRA_FILL 0x314C4946u     /* "FIL1": the Fill room's marks (world_fill.c) */
#define WORLD_EXTRA_EXPEDITION 0x31505845u /* "EXP1": the Expedition spell's expeditions and marks (world_expedition.c) */
#define WORLD_EXTRA_SPAWNPORTAL 0x314F5046u /* "FPO1": the portal each keeper's creatures come from (world_spawn_portal) */
#define WORLD_EXTRA_RIVALS 0x31564952u    /* "RIV1": the rival pairs' truces and reinforcements (world_rivals.c) */
#define WORLD_EXTRA_LAYOUT 0x3159414Cu   /* "LAY1": each seat's layout plan (world_layout.c) */
#define WORLD_EXTRA_KEEPERXP 0x3150584Bu /* "KXP1": each world keeper's Pentagram XP while it holds no seat (world_keeper_ai.c) */
#define WORLD_EXTRA_KEEPERGROW 0x3152474Bu /* "KGR1": each world keeper's growth: meeting day and grants (world_keeper_ai.c) */
#define WORLD_EXTRA_SEEK 0x314b4553u /* SEK1: Scavenger Room bearings and endgame Keys */
#define WORLD_EXTRA_SETPIECES 0x32435053u /* "SPC2": the set pieces decided (world_setpiece.c) */
#define WORLD_EXTRA_SPSCRIPTS 0x31535053u /* "SPS1": the set pieces' scripts (after SPC2) */
#define WORLD_EXTRA_SPWARDS 0x31575053u /* "SPW1": hero breakable wards/objectives on set pieces (after SPC2) */
#define WORLD_EXTRA_SOCIAL 0x31434F53u   /* "SOC1": the Social list: players, keepers met, friends, requests (world_social.c) */
#define WORLD_EXTRA_DIGMARKS 0x314D4744u /* "DGM1": dig marks on ground that is not loaded (world_stream.c, wdm_*) */
#define WORLD_EXTRA_SIEGECAMPS 0x31504353u /* "SCP1": the camps of Sieges that couldn't get in (world_siegecamp.c) */
#define WORLD_EXTRA_CHAMPION 0x314D4843u /* "CHM1": each keeper's Champion (world_champion.c) */
#define WORLD_EXTRA_PASTLIVES 0x314F4C50u /* "PLO1": Past Lives' open offers (world_misdeeds.c, 2026-12-12) */
#define WORLD_EXTRA_SIEGEROLES 0x314C5253u /* "SRL1": the roles of Siege heroes (world_siege_roles.c) */
#define WORLD_EXTRA_KEEPSAKES 0x314B534Bu /* "KSK1": each keeper's Inventory of Keepsakes gems (world_keepsake.c, 2026-12-15) */
#define WORLD_EXTRA_CAMERAS   0x314D4143u /* "CAM1": each keeper's saved camera position, rotation, zoom and tilt */
static void world_extras_reset(void);
#define WORLD_COOPSEATS_MAGIC 0x31535043u /* "CPS1": optional, after COP1 (last): co-op seats (partner token, played at) */
#define WORLD_MAX_PORTALS 65536
/* Rivals and Undead castles keep their special rules. */
#define WORLD_SPECIAL_KEEPER_START_CREATURES 25
/* Chunked world: how far a keeper's threat radius (at most 56 slabs from its heart) reaches beyond its box (24) */
#define WORLD_KEEPER_REACH 40

/** World owner ids, as stored in chunk records (colours are only assigned while loaded). */
enum WorldOwner {
    WOwn_Neutral = 0,
    WOwn_Player  = 1, /* PLAYER0, the level's own player */
    WOwn_Heroes  = 2,
    WOwn_Keeper0 = 3, /* WOwn_Keeper0 + index in the keeper list (keepers 0-148) */
    WOwn_HumanBase = 152, /* WOwn_HumanBase + player number: other human players, 1-103 (network games) */
};
#define WOWN_HUMAN_BASE_V5 0xF0 /* records before WCK6: 0xF0 + player */
#define WORLD_KEEPER_CODES (WOwn_HumanBase - WOwn_Keeper0) /* keepers an owner byte can name */

enum WorldKeeperState {
    WKSt_Waiting = 0,  /* known, no colour (none was free) */
    WKSt_Passive,      /* has a colour; its AI doesn't run */
    WKSt_Active,       /* the player came within its threat radius */
    WKSt_Destroyed,
};

struct WorldKeeper {
    struct WgStructId id;
    int64_t heart_x, heart_y;          /* world slabs */
    int64_t bbox_x1, bbox_y1, bbox_x2, bbox_y2;
    int32_t threat_radius;
    int32_t money;
    int8_t slot;                       /* player number, -1 when none */
    uint8_t state;
    uint8_t set_up;                    /* made a computer player */
    uint8_t heart_frozen;
};

struct ChunkSlot {
    int32_t cx, cy;
    uint8_t used;
    uint32_t len;
    uint8_t *data;
    struct WorldArchive *archive;
};

static void chunk_dispose(struct ChunkSlot *s)
{
    if (s->archive) world_archive_release(s->archive);
    else free(s->data);
    s->archive = NULL;
    s->data = NULL;
}

struct ChunkTable {
    struct ChunkSlot *slots;
    uint32_t cap;
    uint32_t count;
};

/** A portal the player has seen: who owned it when last in the window (it keeps that owner while frozen). */
struct WorldPortal {
    int64_t x, y;                      /* world slab of the room's centre */
    int8_t owner;                      /* engine player number, -1: nobody's */
    uint8_t seen;                      /* scratch for update_portals */
    int8_t last_owner;                 /* the last player who owned it (not saved): a capture is a new one */
};

/** A creature whose lair is on ground that isn't loaded (paged mode): it gets the lair back when the ground loads. */
struct WorldLairWait {
    int32_t thing_idx;
    int32_t creation_turn;             /* tells the creature from a later thing in the same slot */
    MapSubtlCoord stl_x, stl_y;        /* engine subtile of the lair */
};
#define WORLD_LAIR_WAITS_MAX 256

/** A copy of the start structure for another human seat (network games): world slabs moved by (dx, dy). */
struct WorldStamp {
    int32_t plyr;
    int64_t dx, dy;
};
#define WORLD_MAX_STAMPS 2048        /* every new seat, "Start again" and reset takes one (256 before 2026-11-09) */
#define WORLD_STAMP_RETIRED (-2)     /* a start whose seat started again elsewhere: ruins, nobody's (it still counts
                                        for the spacing of the next starts) */
#define WORLD_STAMP_WIPED (-3)       /* a start wiped by a dungeon reset (2026-11-09): its ground was made again from the
                                        generator, and nothing of it is copied any more (it still counts for the spacing) */
/* each copy takes the ground within this many slabs of the start's heart (the rooms, the portal and the gold-free
   ground round them) */
#define WORLD_STAMP_RADIUS 24

struct WorldState {
    TbBool pending;
    TbBool active;
    char seed_text[64];
    uint64_t seed;
    struct WgWorld *gen;
    int gen_version;                   /* the generator version the world was made with (6, 7 or 8; kept for good) */
    int32_t origin_cx, origin_cy;      /* world chunk at window chunk (0,0) */
    struct ChunkTable store;           /* frozen chunk records (zlib) */
    struct ChunkTable memory;          /* map memory: CHUNK_STL_CELLS u16 panel codes, raw */
    struct WorldKeeper keepers[WORLD_MAX_KEEPERS];
    int16_t keeper_slot[PLAYERS_MAX]; /* derived index + 1, zero empty, negative for shared slots */
    int keeper_count;
    PlayerBitFlags player_heart_frozen; /* the human players whose heart is in a frozen chunk */
    GameTurn last_shift_turn;
    long shifts;
    int64_t home_x, home_y;            /* world slab of the player's heart */
    struct WorldPortal *portals;
    int portal_count, portal_cap;
    GameTurn neutral_notice[PLAYERS_MAX]; /* per Keeper for this session only, zero until warned */
    TbBool first_turn_pending; /* new world only, never reset player resources on a reload */
    TbBool rebind_hearts;              /* set after loading a save: bind_hearts on the next turn */
    struct WorldLairWait lair_waits[WORLD_LAIR_WAITS_MAX]; /* not saved: a save drops lairs still waiting */
    GameTurn keeper_last_near[WORLD_MAX_KEEPERS]; /* last turn a human was near an awake keeper (not saved) */
    struct WorldStamp stamps[WORLD_MAX_STAMPS];
    int stamp_count;
    GoldAmount start_money;              /* PLAYER0's gold at the first turn: seats that join later get it */
    int lair_wait_count;
};

static struct WorldState W;
/* each seat's owner: its player's reconnect token (0: none yet, or a world from before). The server's own: not in W
   or any streamed memory, so no client can read another player's token */
static uint64_t seat_tokens[PLAYERS_MAX];

uint64_t world_seat_token(PlayerNumber plyr_idx)
{
    return ((plyr_idx >= 0) && (plyr_idx < PLAYERS_MAX)) ? seat_tokens[plyr_idx] : 0;
}

void world_set_seat_token(PlayerNumber plyr_idx, uint64_t token)
{
    if ((plyr_idx >= 0) && (plyr_idx < PLAYERS_MAX)) {
        if (token != seat_tokens[plyr_idx] && game.hh_dungeon[plyr_idx])
            hh_forget_home(plyr_idx);
        seat_tokens[plyr_idx] = token;
    }
}

/******************************************************************************/
/* Party dungeons (the user, 2026-11-10): a player has a solo dungeon and a co-op dungeon, each a seat of its own with
   the player's token. A co-op seat also has its partner's token (COOP_SEAT_ORPHAN once the party has ended: the partner
   was defeated or deleted theirs), and when it was last played (real time, seconds). Two players who haven't partied
   before start a new pair of co-op dungeons side by side, far out; a party that has played together comes back to its
   pair. One co-op dungeon a player: a new party needs the old one deleted first (!delete dungeon). A co-op dungeon
   freezes while its player is away (no caretaker), and one nobody of its party has played for COOP_EXPIRE_DAYS is
   deleted, its ground made again. Server state, kept in the save (CPS1). */
#define COOP_EXPIRE_DAYS 15
static uint64_t seat_partner_tokens[PLAYERS_MAX]; /* 0: a solo seat */
static uint64_t seat_played_at[PLAYERS_MAX];      /* unix seconds a co-op seat was last played (0: not known yet) */
static PlayerBitFlags seats_to_free;              /* deleted seats: freed once their player has left them */
#define SEAT_PLAYED_TO_FREE UINT64_MAX            /* the save's mark of a seat in seats_to_free */

TbBool world_seat_is_coop(PlayerNumber plyr_idx)
{
    return (plyr_idx >= 0) && (plyr_idx < PLAYERS_MAX) && (seat_partner_tokens[plyr_idx] != 0);
}

uint64_t world_seat_partner_token(PlayerNumber plyr_idx)
{
    return ((plyr_idx >= 0) && (plyr_idx < PLAYERS_MAX)) ? seat_partner_tokens[plyr_idx] : 0;
}

void world_set_seat_partner_token(PlayerNumber plyr_idx, uint64_t partner_token)
{
    if ((plyr_idx < 0) || (plyr_idx >= PLAYERS_MAX))
        return;
    seat_partner_tokens[plyr_idx] = partner_token;
    seat_played_at[plyr_idx] = (partner_token != 0) ? (uint64_t)time(NULL) : 0;
}

TbBool world_seat_deleted(PlayerNumber plyr_idx)
{
    return (plyr_idx >= 0) && (plyr_idx < PLAYERS_MAX) && pmask_has(seats_to_free, plyr_idx);
}

PlayerNumber world_coop_seat_of(uint64_t token)
{
    if (token == 0)
        return PLAYER_NONE;
    for (PlayerNumber p = 0; (p < PLAYERS_COUNT) && (p < PLAYERS_MAX); p++)
        if ((seat_tokens[p] == token) && (seat_partner_tokens[p] != 0) && !pmask_has(seats_to_free, p) &&
            player_exists(get_player(p)))
            return p;
    return PLAYER_NONE;
}

static void residence_want(void);
static void residence_clear(PlayerNumber p);
static void residence_clear_orders(PlayerNumber p);
static void residence_clear_camera(PlayerNumber p);
static TbBool residence_waking(PlayerNumber p);

TbBool world_dormant(PlayerNumber p)
{
    return (p >= 0 && p < PLAYERS_MAX && game.world_social.dormant[p] && world_mode_active());
}

TbBool world_coop_seat_away(PlayerNumber plyr_idx)
{
    if (world_dormant(plyr_idx)) return true;
    if ((world_coop_held_key(plyr_idx) != 0) && player_exists(get_player(plyr_idx)))
        return true; /* held for a party's second player who hasn't taken it yet */
    return world_seat_is_coop(plyr_idx) && player_exists(get_player(plyr_idx)) &&
        player_is_placeholder(get_player(plyr_idx));
}

static void coop_seats_clear(void)
{
    memset(seat_partner_tokens, 0, sizeof(seat_partner_tokens));
    memset(seat_played_at, 0, sizeof(seat_played_at));
    seats_to_free = pmask_none();
}

/******************************************************************************/
/* Co-op (2026-11-10): two players who made a party in the World List enter a world as allied keepers. The pair is the
   seats' (the server's, kept in the save): allied both ways and locked, so neither can end it; creatures can be
   dropped on each other's ground. Allies can't claim each other's ground or rooms, and nobody digs another keeper's
   reinforced walls (the game's own rules). Two new seats start side by side; a new seat whose partner has a dungeon
   starts on the nearest untouched ground. A dungeon reset of either ends it. */
static int64_t world_slab_x_of(int64_t x);
static int64_t world_slab_y_of(int64_t y);
static void coop_selftest_levels(PlayerNumber a, const struct Thing *ha);
static int16_t coop_partner[PLAYERS_MAX];    /* the seat's partner + 1 (0: none) */
static uint64_t coop_held[PLAYERS_MAX];      /* a seat made for a party's second player, until that player takes it:
                                                the party's key (0: not held) */
/* each keeper's allied keeper of a party + 1 (0: none), read from the players' alliances each turn: game state, so the
   same on every machine (the pairs above are the server's). Allies of a party see what each other sees. */
static int16_t coop_ally_of[PLAYERS_MAX];
#define COOP_SIDE 11 /* slabs between partners' hearts: two walled 9x9 start dungeons with 2 slabs of earth between */

static void coop_clear(void)
{
    memset(coop_partner, 0, sizeof(coop_partner));
    memset(coop_held, 0, sizeof(coop_held));
    memset(coop_ally_of, 0, sizeof(coop_ally_of));
}

TbBool world_coop_allies(PlayerNumber a, PlayerNumber b)
{
    return world_mode_active() && (a != b) && (a >= 0) && (b >= 0) && (a < PLAYERS_COUNT) && (b < PLAYERS_COUNT) &&
        players_are_mutual_allies(a, b) && is_player_ally_locked(a, b) && is_player_ally_locked(b, a);
}

PlayerNumber world_coop_ally(PlayerNumber p)
{
    if (!W.active || (p < 0) || (p >= PLAYERS_MAX) || (coop_ally_of[p] == 0))
        return PLAYER_NONE;
    return (PlayerNumber)(coop_ally_of[p] - 1);
}

void world_coop_refresh(void)
{
    if (!W.active)
        return;
    TbBool changed = false;
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
    {
        int16_t now = 0;
        const struct PlayerInfo *player = get_player(p);
        if (player_exists(player) && pmask_any(player->players_with_locked_ally_status))
        {
            for (PlayerNumber q = 0; (q < PLAYERS_COUNT) && (now == 0); q++)
                if (world_coop_allies(p, q))
                    now = (int16_t)(q + 1);
        }
        if (now != coop_ally_of[p])
        {
            coop_ally_of[p] = now;
            changed = true;
        }
    }
    /* what a player sees has changed (its ally's ground comes into view, or goes): the minimap follows */
    if (changed && !netstate_dedicated())
    {
        if (world_paged)
        {
            for (struct WorldPage *pg = wp_first(); pg != NULL; pg = pg->next)
                panel_map_update((MapSubtlCoord)pg->cx * CHUNK_STL, (MapSubtlCoord)pg->cy * CHUNK_STL, CHUNK_STL, CHUNK_STL);
        } else
            panel_map_update(0, 0, game.map_subtiles_x, game.map_subtiles_y);
    }
}

PlayerNumber world_coop_partner(PlayerNumber p)
{
    if ((p < 0) || (p >= PLAYERS_MAX) || (coop_partner[p] == 0))
        return PLAYER_NONE;
    return (PlayerNumber)(coop_partner[p] - 1);
}

/** The pair's effects on the game (again after a load, or a new start of either): allied and locked both ways (which
 *  is what lets each drop creatures on the other's ground: world_coop_allies); never the same colour. */
static void coop_apply(PlayerNumber a, PlayerNumber b)
{
    if (!player_exists(get_player(a)) || !player_exists(get_player(b)))
        return;
    TbBool changed = false;
    for (int k = 0; k < 2; k++)
    {
        const PlayerNumber p = (k == 0) ? a : b, q = (k == 0) ? b : a;
        if (!player_allied_with(get_player(p), q))
        {
            set_ally_with_player(p, q, true);
            changed = true;
        }
        if (!is_player_ally_locked(p, q))
            set_player_ally_locked(p, q, true);
    }
    if (get_player_color_idx(a) == get_player_color_idx(b))
    {
        /* Preserve distinct simulation colours for legacy pairs. Display colours use identity. */
        static const unsigned char others[] = {1, 2, 3, 6, 7, 8};
        const unsigned char taken = get_player_color_idx(a);
        for (size_t i = 0; i < sizeof(others); i++)
        {
            if (others[i] != taken)
            {
                set_player_colour(b, others[i]);
                break;
            }
        }
    }
    if (changed)
        update_navigation_around_all_doors(); /* an ally's doors let its partner's creatures through */
    world_coop_refresh();
}

TbBool world_coop_bond(PlayerNumber a, PlayerNumber b)
{
    if (!W.active || (a == b) || (a < 0) || (b < 0) || (a >= PLAYERS_COUNT) || (b >= PLAYERS_COUNT) ||
        (coop_partner[a] != 0) || (coop_partner[b] != 0))
        return false;
    coop_partner[a] = (int16_t)(b + 1);
    coop_partner[b] = (int16_t)(a + 1);
    coop_apply(a, b);
    SYNCLOG("World: players %d and %d are allied keepers (a party) until a dungeon reset", (int)a, (int)b);
    return true;
}

PlayerNumber world_coop_unbond(PlayerNumber p)
{
    const PlayerNumber q = world_coop_partner(p);
    if (q == PLAYER_NONE)
        return PLAYER_NONE;
    coop_partner[p] = 0;
    if ((q >= 0) && (q < PLAYERS_MAX))
        coop_partner[q] = 0;
    for (int k = 0; k < 2; k++)
    {
        const PlayerNumber a = (k == 0) ? p : q, b = (k == 0) ? q : p;
        if (player_invalid(get_player(a)))
            continue;
        set_player_ally_locked(a, b, false);
        set_ally_with_player(a, b, false);
    }
    update_navigation_around_all_doors();
    world_coop_refresh();
    SYNCLOG("World: players %d and %d are allied keepers no more", (int)p, (int)q);
    return q;
}

/** Test hook KFX_COOP_TEST=1 (the server): once a pair's two hearts stand, each is shown the other's start dungeon (the
 *  test's screenshots show both) and the log says what the alliance does: nobody claims the other's floor or digs its
 *  wall, and a creature can be dropped there. */
static void coop_selftest(PlayerNumber a, PlayerNumber b)
{
    static PlayerBitFlags tested;
    static int on = -1;
    if (on < 0)
        on = (getenv("KFX_COOP_TEST") != NULL) ? 1 : 0;
    if (!on || pmask_has(tested, a))
        return;
    const struct Thing *ha = find_players_dungeon_heart(a), *hb = find_players_dungeon_heart(b);
    if (!thing_exists(ha) || !thing_exists(hb))
        return;
    pmask_add(&tested, a);
    for (int k = 0; k < 2; k++)
    {
        const PlayerNumber me = (k == 0) ? a : b, other = (k == 0) ? b : a;
        const struct Thing *heartng = (k == 0) ? hb : ha; /* the other's heart */
        const MapSlabCoord sx = subtile_slab(heartng->mappos.x.stl.num), sy = subtile_slab(heartng->mappos.y.stl.num);
        /* the other's floor 3 slabs west of its heart, and its wall beyond */
        const TbBool seen = subtile_revealed(slab_subtile_center(sx - 3), slab_subtile_center(sy), me);
        const TbBool seen_own = map_block_revealed_directly(get_map_block_at(slab_subtile_center(sx - 3), slab_subtile_center(sy)), me);
        const TbBool claim = player_can_claim_slab(me, sx - 3, sy);
        const TbBool dig = subtile_is_diggable_for_player(me, slab_subtile_center(sx - 4), slab_subtile_center(sy), false);
        const TbBool drop = can_drop_thing_here_as(slab_subtile_center(sx - 3), slab_subtile_center(sy), me, 0, true);
        const TbBool drop_other = can_drop_thing_here_as(slab_subtile_center(sx - 3), slab_subtile_center(sy), me, 0, false);
        const struct SlabMap *floor = get_slabmap_block(sx - 3, sy), *wall = get_slabmap_block(sx - 4, sy);
        SYNCLOG("World co-op test: player %d and its ally %d: allied %d, locked %d; the ally's floor (kind %d, owner %d): "
            "seen %d (by its own creatures %d), claim %d, drop a creature %d, drop another thing %d; the ally's wall "
            "(kind %d, owner %d): dig %d; enemies for it a level higher: %d", (int)me, (int)other,
            (int)players_are_mutual_allies(me, other), (int)is_player_ally_locked(me, other), (int)floor->kind,
            (int)slabmap_owner(floor), (int)seen, (int)seen_own, (int)claim, (int)drop, (int)drop_other, (int)wall->kind,
            (int)slabmap_owner(wall), (int)dig, world_coop_level_bonus(me));
    }
    coop_selftest_levels(a, ha);
    SYNCLOG("World co-op test: hearts of players %d and %d at world slabs (%ld,%ld) and (%ld,%ld), colours %d and %d", (int)a, (int)b,
        (long)world_slab_x_of(subtile_slab(ha->mappos.x.stl.num)), (long)world_slab_y_of(subtile_slab(ha->mappos.y.stl.num)),
        (long)world_slab_x_of(subtile_slab(hb->mappos.x.stl.num)), (long)world_slab_y_of(subtile_slab(hb->mappos.y.stl.num)),
        (int)get_player_color_idx(a), (int)get_player_color_idx(b));
}

/** Every pair's effects are in place (each 64 turns: a load or a new start of either sets a keeper's allies anew). */
static void coop_keep(void)
{
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
    {
        const PlayerNumber q = world_coop_partner(p);
        if ((q != PLAYER_NONE) && (p < q))
        {
            coop_apply(p, q);
            coop_selftest(p, q);
        }
    }
}

void world_coop_hold_seat(PlayerNumber p, uint64_t key)
{
    if ((p >= 0) && (p < PLAYERS_MAX))
        coop_held[p] = key;
}

uint64_t world_coop_held_key(PlayerNumber p)
{
    return ((p >= 0) && (p < PLAYERS_MAX)) ? coop_held[p] : 0;
}

PlayerNumber world_coop_held_seat(uint64_t key)
{
    for (PlayerNumber p = 0; (p < PLAYERS_MAX) && (key != 0); p++)
        if (coop_held[p] == key)
            return p;
    return PLAYER_NONE;
}
/* bumped whenever a map memory record is written, replaced or freed (world_minimap_code caches a record pointer) */
static uint32_t world_memory_gen = 0;

/******************************************************************************/
/* Chunk tables (open addressing, keyed by world chunk) */

static uint32_t chunk_hash(int32_t cx, int32_t cy)
{
    uint64_t h = ((uint64_t)(uint32_t)cx * 0x9E3779B97F4A7C15ULL) ^ ((uint64_t)(uint32_t)cy * 0xC2B2AE3D27D4EB4FULL);
    h ^= h >> 29;
    return (uint32_t)h;
}

static void table_free(struct ChunkTable *t)
{
    for (uint32_t i = 0; i < t->cap; i++)
        chunk_dispose(&t->slots[i]);
    free(t->slots);
    memset(t, 0, sizeof(*t));
}

static struct ChunkSlot *table_find(const struct ChunkTable *t, int32_t cx, int32_t cy)
{
    if (t->cap == 0)
        return NULL;
    uint32_t i = chunk_hash(cx, cy) & (t->cap - 1);
    while (t->slots[i].used)
    {
        if ((t->slots[i].cx == cx) && (t->slots[i].cy == cy))
            return &t->slots[i];
        i = (i + 1) & (t->cap - 1);
    }
    return NULL;
}

static struct ChunkSlot *table_insert(struct ChunkTable *t, int32_t cx, int32_t cy);

static TbBool table_grow(struct ChunkTable *t)
{
    struct ChunkTable n;
    n.cap = (t->cap == 0) ? 256 : t->cap * 2;
    n.count = 0;
    n.slots = (struct ChunkSlot *)calloc(n.cap, sizeof(struct ChunkSlot));
    if (n.slots == NULL)
        return false;
    for (uint32_t i = 0; i < t->cap; i++)
    {
        if (!t->slots[i].used)
            continue;
        struct ChunkSlot *s = table_insert(&n, t->slots[i].cx, t->slots[i].cy);
        s->len = t->slots[i].len;
        s->data = t->slots[i].data;
        s->archive = t->slots[i].archive;
    }
    free(t->slots);
    *t = n;
    return true;
}

static struct ChunkSlot *table_insert(struct ChunkTable *t, int32_t cx, int32_t cy)
{
    struct ChunkSlot *s = table_find(t, cx, cy);
    if (s != NULL)
        return s;
    if ((t->count + 1) * 2 > t->cap)
    {
        if (!table_grow(t))
            return NULL;
    }
    uint32_t i = chunk_hash(cx, cy) & (t->cap - 1);
    while (t->slots[i].used)
        i = (i + 1) & (t->cap - 1);
    s = &t->slots[i];
    s->used = 1;
    s->cx = cx;
    s->cy = cy;
    s->len = 0;
    s->data = NULL;
    t->count++;
    return s;
}

/******************************************************************************/
/* Coordinates */

static int64_t floor_div(int64_t a, int64_t b)
{
    int64_t q = a / b;
    if ((a % b != 0) && ((a < 0) != (b < 0)))
        q--;
    return q;
}

/** Engine slab of the first slab of a window chunk. */
static MapSlabCoord window_chunk_slab(int lc)
{
    if (world_paged) /* chunks at their world positions; the origin is the same on both axes */
        return (MapSlabCoord)(WP_ORIGIN_SLB + (int64_t)(W.origin_cx + lc) * WORLD_CHUNK_SLABS);
    return (MapSlabCoord)(1 + lc * WORLD_CHUNK_SLABS);
}

static int64_t engine_slab_x(int64_t wx) { return world_paged ? wx + WP_ORIGIN_SLB : wx - (int64_t)W.origin_cx * WORLD_CHUNK_SLABS + 1; }
static int64_t world_slab_x_of(int64_t ex) { return world_paged ? ex - WP_ORIGIN_SLB : (int64_t)W.origin_cx * WORLD_CHUNK_SLABS + ex - 1; }
static int64_t world_slab_y_of(int64_t ey) { return world_paged ? ey - WP_ORIGIN_SLB : (int64_t)W.origin_cy * WORLD_CHUNK_SLABS + ey - 1; }
static int64_t engine_slab_y(int64_t wy) { return world_paged ? wy + WP_ORIGIN_SLB : wy - (int64_t)W.origin_cy * WORLD_CHUNK_SLABS + 1; }

/******************************************************************************/
/* The world apart (see world_stream.h) */

TbBool world_apart_slab(int64_t wx, int64_t wy)
{
    return (wx >= WORLD_APART_MIN) && (wy >= WORLD_APART_MIN);
}

/** Is a world chunk in the world apart? (WORLD_APART_MIN is a whole number of chunks.) */
static TbBool chunk_apart(int64_t cx, int64_t cy)
{
    return world_paged && world_apart_slab(cx * WORLD_CHUNK_SLABS, cy * WORLD_CHUNK_SLABS);
}

TbBool world_apart_engine_slab(MapSlabCoord slb_x, MapSlabCoord slb_y)
{
    return W.active && world_paged && world_apart_slab(world_slab_x_of(slb_x), world_slab_y_of(slb_y));
}

TbBool world_apart_thing(const struct Thing *thing)
{
    return (thing != NULL) && world_apart_engine_slab(subtile_slab(thing->mappos.x.stl.num), subtile_slab(thing->mappos.y.stl.num));
}

/** New runs play the chunked world. A replay plays the world it was
 *  recorded on (replays from before have no flag: the sliding window). Test hook: KFX_WORLD_PAGED=0 starts new
 *  runs in the sliding window instead, as saves from before the chunked world still play. */
static TbBool world_paged_requested(void)
{
    if (replay.load_enable)
        return flag_is_set(replay.head.flags, PSHF_ChunkedWorld);
    const char *env = getenv("KFX_WORLD_PAGED");
    return (env == NULL) || (atoi(env) != 0);
}

/******************************************************************************/
/* Owners */

static int keeper_rival_index(int k);

static int keeper_index(const struct WgStructId *id)
{
    for (int i = 0; i < W.keeper_count; i++)
    {
        if ((W.keepers[i].id.start_cx == id->start_cx) && (W.keepers[i].id.start_cy == id->start_cy))
            return i;
    }
    return -1;
}

static void rebuild_keeper_slots(void);

static int keeper_slot_scan(PlayerNumber p, TbBool live)
{
    for (int k = 0; k < W.keeper_count; ++k)
        if (W.keepers[k].slot == p && (!live || W.keepers[k].state != WKSt_Destroyed))
            return k;
    return -1;
}

static int keeper_in_slot(PlayerNumber p, TbBool live)
{
    if (p < 0 || p >= PLAYERS_MAX)
        return -1;
    const int entry = W.keeper_slot[p];
    /* Preserve first-match order if an older save has overlapping assignments. */
    if (entry < 0)
        return keeper_slot_scan(p, live);
    if (entry == 0 || (live && W.keepers[entry - 1].state == WKSt_Destroyed))
        return -1;
    return entry - 1;
}

static TbBool slot_in_use(PlayerNumber plyr_idx)
{
    return keeper_in_slot(plyr_idx, true) >= 0;
}

/* The players the world's keepers take, in order. A single-player run: 1-3 and 6-8 as before, then 10-15. A network
   world leaves 1-3 to human seats and starts at 8, which no seat takes, then the high numbers, so the seats (given
   out from the low end) and the keepers meet in the middle. Player 9 is never a player (ALL_PLAYERS). Worlds without
   players 10-15 (older saves and replays) keep the lists they had. */
static const PlayerNumber keeper_slots_9[] = {1, 2, 3, 6, 7, 8};
/* with more players: 1-3, 6-8, then 10 up (single player); 8, then the highest down to 10, then 7 and 6 (network) */
static PlayerNumber keeper_slots_ext[PLAYERS_MAX];
static PlayerNumber keeper_slots_mp_ext[PLAYERS_MAX];

static size_t keeper_slots_extended(TbBool network, const PlayerNumber **slots)
{
    const int count = players_in_use();
    size_t n = 0;
    if (network)
    {
        keeper_slots_mp_ext[n++] = 8;
        for (int p = count - 1; p >= 10; p--)
            keeper_slots_mp_ext[n++] = (PlayerNumber)p;
        keeper_slots_mp_ext[n++] = 7;
        keeper_slots_mp_ext[n++] = 6;
        *slots = keeper_slots_mp_ext;
    } else
    {
        static const PlayerNumber first[] = {1, 2, 3, 6, 7, 8};
        for (size_t i = 0; i < sizeof(first) / sizeof(first[0]); i++)
            keeper_slots_ext[n++] = first[i];
        for (int p = 10; p < count; p++)
            keeper_slots_ext[n++] = (PlayerNumber)p;
        *slots = keeper_slots_ext;
    }
    return n;
}

/* The players human seats take in a network world, in order: 0-3, then 6 and 7, then 10 up (when in use), each when
   no world keeper holds it. Player 8 is left to the world's keepers, so a keeper that wakes finds a colour. */
static const PlayerNumber world_seats_9[] = {0, 1, 2, 3, 6, 7};
static PlayerNumber world_seats_ext[PLAYERS_MAX];

/** Endless worlds have no Reveal Map or Multiply Creatures boxes (2026-11-12, 2026-12-25): one of the others takes
 *  its place, chosen by the place (the generator's weights without them: Steal Hero 2, Increase Level 3, Make Safe 1,
 *  Heal All 2). */
ThingModel world_box_kind(ThingModel model, MapCoord x, MapCoord y)
{
    static long revmap = -2, multply = -2;
    if (revmap == -2)
        revmap = get_id(object_desc, "SPECBOX_REVMAP");
    if (multply == -2)
        multply = get_id(object_desc, "SPECBOX_MULTPLY");
    if (!world_mode_active() || (((revmap <= 0) || (model != (ThingModel)revmap)) &&
        ((multply <= 0) || (model != (ThingModel)multply))))
        return model;
    static const char *const names[8] = {"SPECBOX_STEALHR", "SPECBOX_STEALHR", "SPECBOX_INCLEV",
        "SPECBOX_INCLEV", "SPECBOX_INCLEV", "SPECBOX_MKSAFE", "SPECBOX_HEALALL", "SPECBOX_HEALALL"};
    uint64_t h = (uint64_t)(uint32_t)x * 0x9E3779B97F4A7C15ULL ^ (uint64_t)(uint32_t)y * 0xC2B2AE3D27D4EB4FULL;
    h ^= h >> 31;
    const long other = get_id(object_desc, names[h % 8]);
    return (other > 0) ? (ThingModel)other : model;
}

/** Reveal Map and Multiply Creatures boxes already on the map (saved worlds): each becomes another box. */
static void swap_reveal_map_boxes(void)
{
    static long revmap = -2, multply = -2;
    if (revmap == -2)
        revmap = get_id(object_desc, "SPECBOX_REVMAP");
    if (multply == -2)
        multply = get_id(object_desc, "SPECBOX_MULTPLY");
    if ((revmap <= 0) && (multply <= 0))
        return;
    const struct StructureList *slist = get_list_for_thing_class(TCls_Object);
    long guard = 0;
    for (ThingIndex i = slist->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
    {
        struct Thing *thing = thing_get(i);
        if (thing_is_invalid(thing))
            break;
        i = thing->next_of_class;
        if ((((revmap <= 0) || (thing->model != (ThingModel)revmap)) &&
            ((multply <= 0) || (thing->model != (ThingModel)multply))) || thing_is_picked_up(thing))
            continue;
        struct Coord3d pos = thing->mappos;
        const PlayerNumber owner = thing->owner;
        const ThingModel other = world_box_kind(thing->model, pos.x.val, pos.y.val);
        if (other == thing->model)
            continue;
        const char *old_name = thing_model_name(thing);
        delete_thing_structure(thing, 0);
        struct Thing *box = create_object(&pos, other, owner, -1);
        SYNCLOG("World: a %s box at subtile (%d,%d) became %s", old_name, (int)pos.x.stl.num, (int)pos.y.stl.num,
            thing_is_invalid(box) ? "nothing" : thing_model_name(box));
    }
}

int world_seat_players(const PlayerNumber **seats)
{
    if (game.players_extended)
    {
        int n = 0;
        for (size_t i = 0; i < sizeof(world_seats_9) / sizeof(world_seats_9[0]); i++)
            world_seats_ext[n++] = world_seats_9[i];
        for (int p = 10; p < players_in_use(); p++)
            world_seats_ext[n++] = (PlayerNumber)p;
        /* test hook KFX_WORLD_SEATSHIGH=1: seats after the first from the highest player down (players 16+ in a
           test with a few windows) */
        static int high = -1;
        if (high < 0)
            high = (getenv("KFX_WORLD_SEATSHIGH") != NULL) ? 1 : 0;
        if (high)
        {
            for (int i = 1, j = n - 1; i < j; i++, j--)
            {
                const PlayerNumber t = world_seats_ext[i];
                world_seats_ext[i] = world_seats_ext[j];
                world_seats_ext[j] = t;
            }
        }
        *seats = world_seats_ext;
        return n;
    }
    *seats = world_seats_9;
    return (int)(sizeof(world_seats_9) / sizeof(world_seats_9[0]));
}

/** Every player a human seat can take. */
static PlayerBitFlags world_seat_mask(void)
{
    const PlayerNumber *seats = NULL;
    const int n = world_seat_players(&seats);
    PlayerBitFlags mask = pmask_none();
    for (int i = 0; i < n; i++)
        pmask_add(&mask, seats[i]);
    return mask;
}

/** Gives the keeper a colour if it has none. Returns its player number, or neutral. */
static PlayerNumber keeper_take_slot(int k)
{
    struct WorldKeeper *wk = &W.keepers[k];
    if (wk->slot >= 0)
        return wk->slot;
    if (wk->state == WKSt_Destroyed)
        return game.neutral_player_num;
    if (dm_room.active) {
        const int seat = dm_at(wk->id.start_cx,wk->id.start_cy);
        if (seat < 1 || !dm_room.roster.member[seat].bot) return game.neutral_player_num;
        wk->slot = dm_player(seat);
        wk->state = WKSt_Passive;
        rebuild_keeper_slots();
        return wk->slot;
    }
    const PlayerNumber *slots = keeper_slots_9;
    size_t nslots = sizeof(keeper_slots_9) / sizeof(keeper_slots_9[0]);
    if (game.players_extended)
        nslots = keeper_slots_extended(world_rule_seat_keeper_numbers(), &slots); /* (D63, a rule) */
    for (size_t i = 0; i < nslots; i++)
    {
        PlayerNumber p = slots[i];
        if (slot_in_use(p))
            continue;
        /* a network game: players 1-3 are human seats (the seats are settled after the first chunks are filled) */
        if (world_rule_seat_keeper_numbers() && (p <= 3)) /* (D63, a rule) */
            continue;
        struct PlayerInfo *player = get_player(p);
        if (player_exists(player))
            continue;
        undead_bind(k, p);
        wk->slot = p;
        wk->state = WKSt_Passive;
        rebuild_keeper_slots();
        SYNCLOG("World: keeper@%d,%d takes player %d", (int)wk->id.start_cx, (int)wk->id.start_cy, (int)p);
        return p;
    }
    WARNLOG("World: no free colour for keeper@%d,%d, its things are neutral", (int)wk->id.start_cx, (int)wk->id.start_cy);
    return game.neutral_player_num;
}

static int keeper_register(const struct WgStructRef *ref)
{
    if (dm_room.active) {
        const int seat = dm_at(ref->id.start_cx,ref->id.start_cy);
        if (seat < 1 || !dm_room.roster.member[seat].bot) return -1;
    }
    int k = keeper_index(&ref->id);
    if (k >= 0)
        return k;
    if (W.keeper_count >= WORLD_KEEPER_CODES)
    {
        /* (audit 2026-11-21: this was silent; keepers met from here on are made neutral) */
        static GameTurn told = (GameTurn)-1;
        if (told != game.play_gameturn / 20000)
        {
            told = game.play_gameturn / 20000;
            WARNLOG("World: all %d keeper codes are taken: keepers met from now on stay neutral ground", (int)WORLD_KEEPER_CODES);
        }
        return -1; /* an owner byte names keepers 0-148 (a world saved before kept more on record: those stay) */
    }
    k = W.keeper_count++;
    struct WorldKeeper *wk = &W.keepers[k];
    memset(wk, 0, sizeof(*wk));
    wk->id = ref->id;
    wk->heart_x = ref->heart_x;
    wk->heart_y = ref->heart_y;
    wk->bbox_x1 = ref->bbox_x1;
    wk->bbox_y1 = ref->bbox_y1;
    wk->bbox_x2 = ref->bbox_x2;
    wk->bbox_y2 = ref->bbox_y2;
    wk->threat_radius = ref->threat_radius;
    wk->money = ref->money;
    wk->slot = -1;
    wk->state = WKSt_Waiting;
    return k;
}

/******************************************************************************/
/* Human players. A single-player run has one, PLAYER0; a network game has one per user. The world treats each of
 * them as "the player": their hearts, creatures and ground load chunks, and raids come for each of them. */

TbBool world_player_is_human(PlayerNumber plyr_idx)
{
    if ((plyr_idx < 0) || (plyr_idx >= PLAYERS_COUNT) || (plyr_idx == PLAYER_GOOD) || (plyr_idx == game.neutral_player_num))
        return false;
    if (keeper_in_slot(plyr_idx, false) >= 0)
        return false;
    if (plyr_idx == PLAYER0)
        return true;
    const struct PlayerInfo *player = get_player(plyr_idx);
    /* a dropped human's seat, played by the computer for now (a placeholder), is still theirs */
    return player_exists(player) && (((player->allocflags & PlaF_CompCtrl) == 0) || player_is_placeholder(player));
}

TbBool world_player_is_keeper(PlayerNumber plyr_idx)
{
    return keeper_in_slot(plyr_idx, false) >= 0;
}

/* each slot's keeper as its server knows it (world_player_identity + 1; 0: not known), for joined games (2026-12-09,
   audit 13-3): a joined game has no keeper list (W.keepers is the server's), so a slot a new keeper took kept the
   old one's colour and "met" state there. kfx_rewindable: the thin-client stream sends these statics. */
kfx_rewindable static int32_t slot_identity[PLAYERS_MAX];

/* Only the world ID travels to clients. Profile contents never enter Game,
 * saved worlds, checkpoints or replay packets. */
kfx_rewindable static uint64_t career_world;
uint64_t world_career_id(void)
{
    return career_world;
}

int32_t world_player_identity(PlayerNumber plyr_idx)
{
    if (netstate_is_client() && (plyr_idx >= 0) && (plyr_idx < PLAYERS_MAX) && (slot_identity[plyr_idx] != 0)) /* mp: server */
        return slot_identity[plyr_idx] - 1;
    const int k = keeper_in_slot(plyr_idx, false);
    return k >= 0 ? 1000 + k : plyr_idx;
}

static void publish_keeper_slots(void)
{
    if (netstate_is_server())
        for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
            slot_identity[p] = world_player_identity(p) + 1;
}

/* Registration starts unassigned. Assignment, release and loading a save
   are the only ways to change a slot. Publish on that turn so a newly
   occupied seat cannot lend its colours to the previous keeper. */
static void rebuild_keeper_slots(void)
{
    memset(W.keeper_slot, 0, sizeof(W.keeper_slot));
    for (int k = 0; k < W.keeper_count; ++k)
    {
        const PlayerNumber p = W.keepers[k].slot;
        if (p >= 0 && p < PLAYERS_MAX)
            W.keeper_slot[p] = W.keeper_slot[p] ? -1 : k + 1;
    }
    publish_keeper_slots();
}

static void slot_identity_server_turn(void)
{
    if ((game.play_gameturn & 15) != 5)
        return;
    publish_keeper_slots();
    if (getenv("KFX_PERF_CHECK"))
        for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
            if (keeper_in_slot(p, false) != keeper_slot_scan(p, false) ||
                keeper_in_slot(p, true) != keeper_slot_scan(p, true))
                ERRORLOG("Keeper slot index differs for player %d", (int)p);
}

/** Every human player. */
static PlayerBitFlags world_human_mask(void)
{
    PlayerBitFlags mask = pmask_none();
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
        if (world_player_is_human(p))
            pmask_add(&mask, p);
    return mask;
}

static TbBool owner_in_mask(PlayerNumber owner, PlayerBitFlags mask)
{
    return (owner >= 0) && (owner < PLAYERS_COUNT) && pmask_has(mask, owner);
}

static PlayerNumber owner_to_engine(uint8_t wown)
{
    switch (wown)
    {
    case WOwn_Neutral: return game.neutral_player_num;
    case WOwn_Player: return PLAYER0;
    case WOwn_Heroes: return PLAYER_GOOD;
    default:
        if ((wown > WOwn_HumanBase) && (wown < WOwn_HumanBase + PLAYERS_COUNT))
            return (PlayerNumber)(wown - WOwn_HumanBase);
        if ((wown >= WOwn_Keeper0) && (wown < WOwn_HumanBase) && (wown - WOwn_Keeper0 < W.keeper_count))
            return keeper_take_slot(wown - WOwn_Keeper0);
        return game.neutral_player_num;
    }
}

static uint8_t owner_to_world(PlayerNumber plyr_idx)
{
    if (plyr_idx == PLAYER0)
        return WOwn_Player;
    if (plyr_idx == PLAYER_GOOD)
        return WOwn_Heroes;
    const int i = keeper_in_slot(plyr_idx, true);
    if (i >= 0 && i < WORLD_KEEPER_CODES)
        return (uint8_t)(WOwn_Keeper0 + i);
    if (world_player_is_human(plyr_idx) && (plyr_idx > 0) && (plyr_idx < 256 - WOwn_HumanBase))
        return (uint8_t)(WOwn_HumanBase + plyr_idx);
    return WOwn_Neutral;
}

/******************************************************************************/
/* Chunk contents in engine terms: what a frozen record or a generated chunk holds. */

enum WorldThingFlags {
    WTF_AwaitingConversion = 0x04, /* creature only, same bit as a corpse laid to rest */
    WTF_RitualHealth = 0x20, /* creature only: saved HP already uses the ritual profile */
    WTF_WaterAmbush = 0x40, /* an authored Sahuagin still waiting when the chunk froze */
    WTF_SetpieceBoss = 0x01, /* creature only: SPS1 restores its army-scaled cap */
    WTF_Reward = 0x01, /* object only: encounter reward for its saved owner */
    WTF_Locked = 0x01,
    WTF_Lair = 0x02,       /* creature: z holds its lair's subtile relative to the chunk (x low 16 bits, y high) */
    WTF_LaidToRest = 0x04, /* a dead body in a graveyard */
    WTF_Prisoner = 0x08,   /* a creature kept in its captor's prison */
    WTF_Tortured = 0x10,   /* a creature on its captor's torture room */
    WTF_Revealed = 0x20,   /* a trap that has gone off: it shows (2026-11-08: frozen traps came back hidden) */
};

/** What a frozen creature keeps besides its WorldThing: its mood, hunger, wages and kills (the CEX1 block). */
#define WORLD_CREXT_MAGIC 0x31584543u  /* "CEX1": optional, after the dig flags */
#define WORLD_CREXT_MAGIC2 0x32584543u /* "CEX2" (2026-12-15): the same with the Keepsakes a creature wears */
#define WORLD_CREXT_MAGIC3 0x33584543u /* CEX3 adds the absolute expiry of a temporary level loss. */
#define WORLD_CREXT_V1_BYTES 42
#define WORLD_CREXT_V2_BYTES offsetof(struct WorldCreatureExt, drain_until)
#pragma pack(1)
struct WorldCreatureExt {
    uint16_t ordinal;           /* its index in the chunk's things */
    uint8_t hunger_amount;
    uint8_t hunger_loss;
    int32_t hunger_level;
    int32_t annoyance_level[5];
    uint8_t paydays_owed;
    int8_t paydays_advanced;
    uint8_t mood_flags;
    uint8_t joining_age;
    int16_t kills_num;
    int16_t kills_num_allied;
    int16_t kills_num_enemy;
    uint8_t blood_type;
    uint8_t spare[3];
    uint32_t keepsakes;         /* (CEX2) its Keepsakes' set: number | key << 16 (world_keepsake.c; 0: none) */
    GameTurn drain_until;
};
#pragma pack()

struct WorldThing {
    uint8_t oclass;
    uint8_t owner;          /* WorldOwner */
    uint8_t level;          /* creature level 1..10 */
    uint8_t flags;
    uint16_t model;
    int32_t x, y, z;        /* map coordinates relative to the chunk's first subtile */
    int32_t health;
    uint32_t exp_points;
    uint32_t gold;
    uint16_t extra;         /* hero gate number, trap shots, a creature's original hero objective */
    char name[CREATURE_NAME_MAX];
};

#define WORLD_MAX_THINGS_PER_CHUNK 384

struct WorldChunkData {
    int32_t cx, cy;
    uint8_t fresh;                      /* from the generator, never loaded before */
    uint8_t kind[WG_CHUNK_CELLS];       /* engine slab kinds */
    uint8_t owner[WG_CHUNK_CELLS];      /* WorldOwner */
    uint16_t health[WG_CHUNK_CELLS];    /* 0: default for the kind */
    uint8_t texture[WG_CHUNK_CELLS];    /* slab texture pack (slab_ext_data); 0: the level's own */
    uint8_t texture_initial[WG_CHUNK_CELLS]; /* what it goes back to when nobody owns it (biome texture) */
    uint8_t wall[WG_CHUNK_CELLS];       /* generated: automatic wall, kind chosen on placement */
    uint8_t door[WG_CHUNK_CELLS];       /* generated: door kind (door model) to place */
    PlayerBitFlags revealed[CHUNK_STL_CELLS]; /* the players each subtile is revealed to */
    PlayerBitFlags dig[WG_CHUNK_CELLS];       /* the players that had the slab marked for digging */
    int thing_count;
    struct WorldThing things[WORLD_MAX_THINGS_PER_CHUNK];
    int ext_count;
    struct WorldCreatureExt ext[WORLD_MAX_THINGS_PER_CHUNK];
};

static struct WorldChunkData chunk_buf;

static const SlabKind wg_kinds[WgS_COUNT] = {
    [WgS_Rock] = SlbT_ROCK, [WgS_Gold] = SlbT_GOLD, [WgS_DenseGold] = SlbT_DENSEGOLD, [WgS_Gems] = SlbT_GEMS,
    [WgS_Earth] = SlbT_EARTH, [WgS_Path] = SlbT_PATH, [WgS_Claimed] = SlbT_CLAIMED, [WgS_Lava] = SlbT_LAVA,
    [WgS_Water] = SlbT_WATER, [WgS_Wall] = SlbT_WALLDRAPE, [WgS_Portal] = SlbT_ENTRANCE,
    [WgS_Heart] = SlbT_DUNGHEART, [WgS_Treasury] = SlbT_TREASURE, [WgS_Lair] = SlbT_LAIR,
    [WgS_Hatchery] = SlbT_GARDEN, [WgS_Training] = SlbT_TRAINING, [WgS_Library] = SlbT_LIBRARY,
    [WgS_DoorWood] = SlbT_CLAIMED, [WgS_DoorBrace] = SlbT_CLAIMED, [WgS_Ice] = SlbT_ICE,
};

static uint8_t wg_owner_to_world(uint8_t wgown, const struct WgStructId *keeper)
{
    switch (wgown)
    {
    case WgO_Player: return WOwn_Player;
    case WgO_Heroes: return WOwn_Heroes;
    case WgO_Keeper:
    {
        if (dm_room.active) {
            int seat = dm_at(keeper->start_cx,keeper->start_cy);
            if (seat > 0 && (dm_room.humans & (1u << seat)))
                return (uint8_t)(WOwn_HumanBase + dm_player(seat));
        }
        int k = keeper_index(keeper);
        return ((k >= 0) && (k < WORLD_KEEPER_CODES)) ? (uint8_t)(WOwn_Keeper0 + k) : WOwn_Neutral;
    }
    default: return WOwn_Neutral;
    }
}

/** The world slabs a stamp covers: those within WORLD_STAMP_RADIUS of the start's heart, moved. */
static void stamp_rect(const struct WorldStamp *st, int64_t *x1, int64_t *y1, int64_t *x2, int64_t *y2)
{
    struct WgStructRef start;
    wg_start_ref(W.gen, &start);
    *x1 = start.heart_x - WORLD_STAMP_RADIUS + st->dx;
    *y1 = start.heart_y - WORLD_STAMP_RADIUS + st->dy;
    *x2 = start.heart_x + WORLD_STAMP_RADIUS + st->dx;
    *y2 = start.heart_y + WORLD_STAMP_RADIUS + st->dy;
}

/** Has the seat a start dungeon of its own (a stamp)? Player 0 has one only after "Start again" or a reset; until then
 *  its home is the level's own start. */
static TbBool seat_has_stamp(PlayerNumber p)
{
    for (int n = 0; n < W.stamp_count; n++)
        if (W.stamps[n].plyr == p)
            return true;
    return false;
}

/** A slab of the start structure itself (the player's dungeon and its portal), as opposed to the ground round it. */
static TbBool stamp_structure_cell(uint8_t wg_slab, uint8_t wg_owner)
{
    if (wg_owner == WgO_Player)
        return true;
    switch (wg_slab)
    {
    case WgS_Wall: case WgS_Portal: case WgS_Heart: case WgS_Treasury: case WgS_Lair: case WgS_Hatchery:
    case WgS_Training: case WgS_Library: case WgS_DoorWood: case WgS_DoorBrace: case WgS_Claimed:
        return true;
    default:
        return false;
    }
}

/* the ground round a copied start follows the start's rules: no gold or gems this close to the heart, no rock,
   lava or water this close (nothing seals the dungeon or its portal in), no dug paths at all */
/* (2026-11-10) in a rough ring, as the first start's own ground (a blob), not a square: a square cut rock, lava and
   water off along straight lines. The reach moves in and out round the ring, and a little slab by slab. */
#define STAMP_NO_GOLD_DIST 20.0   /* slabs from the heart, give or take the wobble */
#define STAMP_NO_GOLD_WOBBLE 2.5
#define STAMP_CLEAR_DIST 14.0
#define STAMP_CLEAR_WOBBLE 3.0

static uint64_t stamp_hash(uint64_t a, int64_t x, int64_t y)
{
    uint64_t h = a ^ ((uint64_t)x * 0x9E3779B97F4A7C15ULL) ^ ((uint64_t)y * 0xC2B2AE3D27D4EB4FULL);
    h ^= h >> 33;
    h *= 0xff51afd7ed558ccdULL;
    h ^= h >> 33;
    h *= 0xc4ceb9fe1a85ec53ULL;
    h ^= h >> 33;
    return h;
}

/** How far the cleared ground reaches from a copied start's heart towards a slab (dx, dy from the heart): the base,
 *  moved in and out smoothly round the ring (three waves, their phases from the world's seed and the start's place),
 *  and by up to 0.6 slab by slab (a ragged edge). */
static double stamp_reach(uint64_t salt, int64_t dx, int64_t dy, double base, double wobble)
{
    const double two_pi = 6.283185307179586;
    const double a = atan2((double)dy, (double)dx);
    const double p1 = (double)(salt & 0xFFFF) / 65536.0 * two_pi;
    const double p2 = (double)((salt >> 16) & 0xFFFF) / 65536.0 * two_pi;
    const double p3 = (double)((salt >> 32) & 0xFFFF) / 65536.0 * two_pi;
    const double wave = 0.5 * sin(2.0 * a + p1) + 0.3 * sin(3.0 * a + p2) + 0.2 * sin(5.0 * a + p3);
    const double rag = (double)(stamp_hash(salt, dx, dy) % 1000) / 1000.0 - 0.5;
    return base + wobble * wave + rag * 1.2;
}

/** A slab on the way from the heart to the portal (a slab to each side), or within 3 of the portal: never sealed in,
 *  wherever the ring's edge falls. (dx, dy) and the portal (px, py) are from the heart. */
static TbBool stamp_way_to_portal(int64_t dx, int64_t dy, int64_t px, int64_t py)
{
    if (max(llabs(dx - px), llabs(dy - py)) <= 3)
        return true;
    const double len2 = (double)(px * px + py * py);
    if (len2 <= 0.0)
        return false;
    double t = (double)(dx * px + dy * py) / len2;
    t = (t < 0.0) ? 0.0 : ((t > 1.0) ? 1.0 : t);
    const double ex = (double)dx - t * (double)px, ey = (double)dy - t * (double)py;
    return ex * ex + ey * ey <= 1.5 * 1.5;
}
#define WTF_StampCopy 0x80 /* generation only: a thing copied by a stamp (never stored) */

/** Can a creature stand on the slab (open floor, liquids too)? Off the map counts as solid. */
static TbBool door_side_open(MapSlabCoord x, MapSlabCoord y)
{
    if ((x < 0) || (y < 0) || (x >= game.map_tiles_x) || (y >= game.map_tiles_y))
        return false;
    struct SlabMap *slb = get_slabmap_block(x, y);
    const struct SlabConfigStats *slabst = get_slab_stats(slb);
    return ((slabst->block_flags & SlbAtFlg_Filled) == 0) || slab_kind_is_door(slb->kind);
}

/** A door the world places (generated, or brought back with its chunk), turned across the way through it
 *  (2026-11-08): by the slabs round it, not by the columns' heights (room furniture and walls not built yet fooled
 *  that, and a door with walls on three or four sides, or none, came out facing a wall). */
static TbBool world_place_door(MapSlabCoord x, MapSlabCoord y, PlayerNumber owner, ThingModel model)
{
    const TbBool n = door_side_open(x, y - 1), s = door_side_open(x, y + 1);
    const TbBool e = door_side_open(x + 1, y), w = door_side_open(x - 1, y);
    char angle;
    if ((n || s) && !e && !w)
        angle = 0; /* walls east and west: the way runs north-south */
    else if ((e || w) && !n && !s)
        angle = 1; /* walls north and south */
    else
    {
        angle = determine_door_angle(x, y);
        if (angle < 0)
            angle = ((int)n + (int)s >= (int)e + (int)w) ? 0 : 1;
    }
    struct Coord3d pos;
    set_coords_to_slab_center(&pos, x, y);
    int step = 0;
    /* An Imp may own the ground under a permanently raised bay. */
    const int bay = world_eclipse_gate(x,y,&step);
    if (bay)
    {
        angle = 0;
        model = get_id(door_desc,"STEEL");
    }
    struct Thing *door = create_door(&pos, model, (unsigned char)angle, owner, 0);
    if (thing_is_invalid(door))
        return false;
    if (bay)
    {
        door->door.opening_counter = 0x80 | bay;
        set_eclipse_door_step(door,step);
    }
    do_slab_efficiency_alteration(x, y);
    return true;
}

static int32_t engine_chunk_of(int64_t wc);
TbBool world_chunk_made(int32_t cx, int32_t cy)
{
    if (!W.active)
        return false;
    if (table_find(&W.store, cx, cy) != NULL)
        return true;
    /* the chunked world: a page is made just before its chunk is generated (the one being generated is skipped) */
    return world_paged && (wp_page(engine_chunk_of(cx), engine_chunk_of(cy)) != NULL);
}

static TbBool outpost_gallery_clear(const struct OutpostOverlay *ov, int i)
{
    if (!ov->gallery[i])
        return false;
    const int x = i % WG_CHUNK, y = i / WG_CHUNK;
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++)
        {
            const int nx = x + dx, ny = y + dy;
            if (nx < 0 || nx >= WG_CHUNK || ny < 0 || ny >= WG_CHUNK)
                continue;
            const int ni = ny * WG_CHUNK + nx;
            if (ov->set[ni] && (ov->door[ni] || ov->kind[ni] == SlbT_PATH))
                return false;
        }
    return true;
}

/* Start with the original cave floor. Keep its occupants, books, gems and
 * treasure out of walls, doorways, entrances, traps and mission plinths.
 * Prefer surviving floor, then a pocket in the nearest soil or a clear part
 * of the stronghold. */
static void blend_outpost(struct WorldChunkData *cd, const struct OutpostOverlay *ov)
{
    uint8_t space[WG_CHUNK_CELLS]={0};
    const int unit=COORD_PER_STL*STL_PER_SLB;
    for (int i=0;i<WG_CHUNK_CELLS;i++)
    {
        if (ov->set[i])
        {
            if (outpost_gallery_clear(ov, i))
                space[i]=ShSpace_Gallery;
        }
        else if (cd->owner[i]==WOwn_Neutral && !cd->door[i])
        {
            if (cd->kind[i]==SlbT_EARTH) space[i]=ShSpace_Soil;
            else if (cd->kind[i]==SlbT_PATH || cd->kind[i]==SlbT_TREASURE || cd->kind[i]==SlbT_CLAIMED)
                space[i]=ShSpace_Floor;
        }
    }
    for (int t=0;t<cd->thing_count;t++)
    {
        const struct WorldThing *th=&cd->things[t];
        const int x=th->x/unit, y=th->y/unit;
        if (x>=0 && x<WG_CHUNK && y>=0 && y<WG_CHUNK && !ov->set[y*WG_CHUNK+x])
            space[y*WG_CHUNK+x]=ShSpace_Blocked;
    }
    for (int t=0;t<cd->thing_count;t++)
    {
        struct WorldThing *th=&cd->things[t];
        const int x=th->x/unit, y=th->y/unit;
        if (th->owner!=WOwn_Neutral || x<0 || x>=WG_CHUNK || y<0 || y>=WG_CHUNK) continue;
        const int at=y*WG_CHUNK+x;
        if (!ov->set[at]) continue;
        const int to=sh_relocate(space,at,false);
        if (to<0) continue;
        if (!ov->set[to] && cd->kind[to]==SlbT_EARTH) cd->kind[to]=SlbT_PATH;
        th->x=(to%WG_CHUNK)*unit+unit/2;
        th->y=(to/WG_CHUNK)*unit+unit/2;
    }
    for (int pass=0;pass<3;pass++)
    {
        const SlabKind mineral=pass==0 ? SlbT_GEMS : pass==1 ? SlbT_DENSEGOLD : SlbT_GOLD;
        for (int i=0;i<WG_CHUNK_CELLS;i++)
            if (ov->set[i] && cd->kind[i]==mineral)
            {
                const int to=sh_relocate(space,i,true);
                if (to<0) return;
                cd->kind[to]=mineral;
            }
    }
}

/** Apply the heroes' stronghold to a freshly generated chunk. */
static void apply_outposts(int32_t cx, int32_t cy, struct WorldChunkData *cd)
{
    static struct OutpostOverlay ov;
    if (world_outpost_overlay(cx, cy, &ov) <= 0)
        return;
    const TbBool blend=W.gen_version>=WG_BLEND_VERSION;
    const int forest = wg_biome_texture(WgB_DarkForest);
    if (blend) blend_outpost(cd,&ov);
    for (int i = 0; i < WG_CHUNK_CELLS; i++)
    {
        if (!ov.set[i])
            continue;
        cd->kind[i] = ov.kind[i];
        cd->owner[i] = ov.heroes[i] ? WOwn_Heroes : WOwn_Neutral;
        cd->wall[i] = ov.wall[i];
        cd->door[i] = ov.door[i];
        if (slab_kind_has_no_ownership(cd->kind[i]))
            cd->owner[i] = WOwn_Neutral;
        if (W.gen_version >= WG_FOREST_VERSION && (cd->texture[i] & 0x1F) == forest)
        {
            cd->texture[i] |= SLAB_EXT_FOREST_PATH;
            cd->texture_initial[i] |= SLAB_EXT_FOREST_PATH;
        }
    }
    int kept = 0;
    for (int t = 0; t < cd->thing_count; t++)
    {
        const struct WorldThing *th = &cd->things[t];
        const int sx = th->x / (COORD_PER_STL * STL_PER_SLB), sy = th->y / (COORD_PER_STL * STL_PER_SLB);
        if ((sx >= 0) && (sx < WG_CHUNK) && (sy >= 0) && (sy < WG_CHUNK) && ov.set[sy * WG_CHUNK + sx] &&
            !(blend && th->owner==WOwn_Neutral && outpost_gallery_clear(&ov, sy*WG_CHUNK+sx)))
            continue;
        if (kept != t)
            cd->things[kept] = *th;
        kept++;
    }
    cd->thing_count = kept;
    for (int t = 0; (t < ov.thing_count) && (cd->thing_count < WORLD_MAX_THINGS_PER_CHUNK); t++)
    {
        struct WorldThing *th = &cd->things[cd->thing_count++];
        memset(th, 0, sizeof(*th));
        th->oclass = ov.things[t].oclass;
        th->model = ov.things[t].model;
        th->owner = ov.things[t].heroes ? WOwn_Heroes : WOwn_Neutral;
        th->level = (th->oclass == TCls_Creature) ? (uint8_t)max(1, (int)ov.things[t].level) : 0;
        th->x = ov.things[t].x;
        th->y = ov.things[t].y;
        th->z = -1;
        th->health = -1;
        th->extra = ov.things[t].extra;
    }
}

static int forest_extra_sites(void *ctx, int64_t x1, int64_t y1, int64_t x2, int64_t y2,
    struct WfSite *out, int max_out)
{
    (void)ctx;
    return world_outpost_forest_sites(x1, y1, x2, y2, out, max_out);
}

/** Dark Forest v15+ path network, structure entrance access paths, protected slab mask,
 *  and post-generation connectivity validation (world_forest.c). */
static void apply_forest_network(int32_t cx, int32_t cy, struct WorldChunkData *cd)
{
    if (W.gen_version < WG_FOREST_VERSION || W.gen == NULL)
        return;
    const int forest = wg_biome_texture(WgB_DarkForest);
    TbBool has_forest = false;
    for (int i = 0; i < WG_CHUNK_CELLS; i++)
    {
        if ((cd->texture[i] & 0x1F) == forest)
        {
            has_forest = true;
            break;
        }
    }
    if (!has_forest)
        return;
    /* The main menu's camera tours isolated scenes. Building a cross-region
       road network for travel between them can stall the glide for hundreds
       of ms. Keep the object mask below and the full planner in every game. */
    if (W.gen_version >= WG_FOREST_ROADS_VERSION && !world_attract_scenery())
    {
        struct WfChunkPlan plan;
        if (wf_plan_chunk(W.gen, cx, cy, forest_extra_sites, NULL, &plan) == 0)
        {
            for (int i = 0; i < WG_CHUNK_CELLS; i++)
            {
                if ((cd->texture[i] & 0x1F) != forest)
                    continue;
                if ((plan.flags[i] & WF_CHUNK_CARVE) && cd->kind[i] == SlbT_EARTH &&
                    cd->owner[i] == WOwn_Neutral && !cd->wall[i] && !cd->door[i])
                {
                    cd->kind[i] = SlbT_PATH;
                }
                /* Protect planned roads, entrance corridors, plazas, and every non-path
                 * Dark Forest slab (so digging earth/walls or opening a Vault never
                 * sprouts Tall Grass on newly exposed floor). */
                if (cd->kind[i] != SlbT_PATH || cd->owner[i] != WOwn_Neutral ||
                    cd->wall[i] || cd->door[i] || (plan.flags[i] & WF_CHUNK_PROTECTED))
                {
                    cd->texture[i] |= SLAB_EXT_FOREST_PATH;
                    cd->texture_initial[i] |= SLAB_EXT_FOREST_PATH;
                }
            }
        }
    }
    /* Keep Dark Forest objects, traps and doors free of Tall Grass (all forest versions). */
    const int unit = COORD_PER_STL * STL_PER_SLB;
    for (int t = 0; t < cd->thing_count; t++)
    {
        const struct WorldThing *th = &cd->things[t];
        if (th->oclass != TCls_Object && th->oclass != TCls_Trap && th->oclass != TCls_Door)
            continue;
        const int lx = th->x / unit, ly = th->y / unit;
        if (lx < 0 || lx >= WG_CHUNK || ly < 0 || ly >= WG_CHUNK)
            continue;
        const int idx = ly * WG_CHUNK + lx;
        if ((cd->texture[idx] & 0x1F) == forest)
        {
            cd->texture[idx] |= SLAB_EXT_FOREST_PATH;
            cd->texture_initial[idx] |= SLAB_EXT_FOREST_PATH;
        }
    }
}

/** A set piece's keeper (world_setpiece.c) on the world's record, the first time one of its chunks is made; returns
 *  its owner byte. Its id is its heart's world slab, with bit 30 of start_cy set: generator keepers' ids are their
 *  chunks (far smaller), so the two never meet. */
static uint8_t setpiece_keeper_owner(const struct SetPieceKeeper *sk)
{
    struct WgStructRef ref;
    memset(&ref, 0, sizeof(ref));
    ref.id.type = WgT_Keeper;
    ref.id.start_cx = (int32_t)sk->heart_x;
    ref.id.start_cy = (int32_t)((uint32_t)(int32_t)sk->heart_y ^ 0x40000000u);
    ref.origin_x = ref.heart_x = sk->heart_x;
    ref.origin_y = ref.heart_y = sk->heart_y;
    ref.bbox_x1 = sk->bbox_x1;
    ref.bbox_y1 = sk->bbox_y1;
    ref.bbox_x2 = sk->bbox_x2;
    ref.bbox_y2 = sk->bbox_y2;
    ref.threat_radius = sk->threat_radius;
    ref.money = sk->money;
    const int k = keeper_register(&ref);
    if (k >= 0 && sk->undead)
        undead_register(k, sk);
    return ((k >= 0) && (k < WORLD_KEEPER_CODES)) ? (uint8_t)(WOwn_Keeper0 + k) : (uint8_t)WOwn_Neutral;
}

/** The set pieces in a freshly generated chunk (world_setpiece.c, generator version 9 on): their slabs, doors and
 *  things (whatever the generator put on those slabs goes), and round them the blending ring, where rock becomes
 *  earth. The heroes outposts keep off them. */
static void apply_setpieces(int32_t cx, int32_t cy, struct WorldChunkData *cd)
{
    static struct SetPieceOverlay ov;
    if (world_setpiece_overlay(cx, cy, &ov) <= 0)
        return;
    uint8_t keeper_own[SETPIECE_CHUNK_KEEPERS];
    for (int k = 0; k < ov.keeper_count; k++)
        keeper_own[k] = setpiece_keeper_owner(&ov.keepers[k]);
    for (int i = 0; i < WG_CHUNK_CELLS; i++)
    {
        if (ov.set[i] == 2)
        {
            if (cd->kind[i] == SlbT_ROCK)
                cd->kind[i] = SlbT_EARTH;
            continue;
        }
        if (ov.set[i] != 1)
            continue;
        cd->kind[i] = ov.kind[i];
        cd->owner[i] = (ov.owner[i] == SPO_Heroes) ? WOwn_Heroes :
            ((ov.owner[i] >= SPO_Keeper0) ? keeper_own[ov.owner[i] - SPO_Keeper0] : WOwn_Neutral);
        if (slab_kind_has_no_ownership(cd->kind[i]))
            cd->owner[i] = WOwn_Neutral;
        cd->texture[i] = ov.texture[i];
        cd->texture_initial[i] = ov.texture[i];
        cd->wall[i] = 0;
        cd->door[i] = ov.door[i];
    }
    int kept = 0;
    for (int t = 0; t < cd->thing_count; t++)
    {
        const struct WorldThing *th = &cd->things[t];
        const int sx = th->x / (COORD_PER_STL * STL_PER_SLB), sy = th->y / (COORD_PER_STL * STL_PER_SLB);
        if ((sx >= 0) && (sx < WG_CHUNK) && (sy >= 0) && (sy < WG_CHUNK) && (ov.set[sy * WG_CHUNK + sx] == 1))
            continue;
        if (kept != t)
            cd->things[kept] = *th;
        kept++;
    }
    cd->thing_count = kept;
    for (int t = 0; (t < ov.thing_count) && (cd->thing_count < WORLD_MAX_THINGS_PER_CHUNK); t++)
    {
        const struct SetPieceThing *o = &ov.things[t];
        struct WorldThing *th = &cd->things[cd->thing_count++];
        memset(th, 0, sizeof(*th));
        th->oclass = o->oclass;
        th->model = o->model;
        th->owner = (o->owner == SPO_Heroes) ? WOwn_Heroes :
            ((o->owner >= SPO_Keeper0) ? keeper_own[o->owner - SPO_Keeper0] : WOwn_Neutral);
        th->level = (th->oclass == TCls_Creature) ? (uint8_t)max(1, (int)o->level) : 0;
        th->x = o->x;
        th->y = o->y;
        th->z = -1;
        th->health = -1;
        th->extra = o->extra;
        if (o->oclass == TCls_Creature && (o->extra & UD_POST) && th->owner >= WOwn_Keeper0 && th->owner < WOwn_HumanBase)
            th->level = undead_guard_level(th->owner - WOwn_Keeper0, o->level);
        th->gold = o->gold;
    }
}

#include "world_vault.inc"

/** Reward caves get a few decorations along their edges (2026-11-08): candles and lanterns round a box's shrine,
 *  barrels and lanterns in a hoard's treasury, the biome's rocks, ferns and mushrooms where creatures wait. Seeded by
 *  the world slab, so a cave across chunks gets the same either way. */
static void decorate_rewards(const struct WgChunk *ch, int32_t cx, int32_t cy, struct WorldChunkData *cd)
{
    static const char *const box_decor[] = {"CANDLESTCK", "CANDLESTCK", "LANTERN_PST"};
    static const char *const hoard_decor[] = {"BARREL", "LANTERN_PST", "CANDLESTCK"};
    static const char *const biome_decor[WgB_COUNT][3] = {
        [WgB_Earthen] = {"FERN", "MUSHROOM_YELLOW", "FERN_SMALL"},
        [WgB_Rocky] = {"ROCK", "ROCK_PILLAR", "ROCK"},
        [WgB_Volcanic] = {"LAVA_ROCK", "LAVA_PILLAR", "LAVA_ROCK"},
        [WgB_Flooded] = {"CATTAILS", "FERN_SMALL", "MUSHROOM_GREEN"},
        [WgB_Frozen] = {"ICE_ROCK", "ICE_PILLAR", "ICE_ROCK"},
        [WgB_Sandstone] = {"ROCK", "FERN_BROWN", "FERN_SMALL_BROWN"},
        [WgB_Crystal] = {"ROCK_PILLAR", "MUSHROOM_RED", "ROCK"},
        [WgB_Ruins] = {"GRAVE_STONE", "ROCK", "FERN_BROWN"},
        [WgB_LavaOcean] = {"LAVA_ROCK", "LAVA_PILLAR", "LAVA_ROCK"},
        [WgB_FloodedOcean] = {"CATTAILS", "FERN_SMALL", "MUSHROOM_GREEN"},
        [WgB_LavaRivers] = {"LAVA_ROCK", "LAVA_PILLAR", "LAVA_ROCK"},
        [WgB_FloodedRivers] = {"CATTAILS", "FERN_SMALL", "MUSHROOM_GREEN"},
        [WgB_DarkForest] = {"FERN_BROWN", "ROCK", "FERN_BROWN"},
        [WgB_DeadMans] = {"GRAVE_STONE", "ROCK", "GRAVE_STONE"},
    };
    for (int s = 0; s < ch->struct_count; s++)
    {
        const struct WgStructRef *ref = &ch->structs[s];
        if ((ref->id.type != WgT_Reward) || (ref->reward == WgR_None))
            continue;
        if (ref->vault) {
            vault_populate(cd,ref,biome_decor[ref->biome]);
            continue;
        }
        const SlabKind floor = (ref->reward == WgR_SpecialBox) ? SlbT_CLAIMED :
            ((ref->reward == WgR_GoldHoard) ? SlbT_TREASURE : SlbT_PATH);
        /* (2026-12-15) a gold hoard's treasury holds Keepsakes gems by its circle (the first: 70% a Grade I; the second:
           70% a Grade II and 50% a Grade I): on the slabs east and west of its middle (fixed spots, so a cave across two
           chunks gets each gem once: the chunk that holds the spot lays it) */
        int gem_grades[WKS_DROP_MAX] = {0, 0};
        const int gems = (ref->reward == WgR_GoldHoard) ? world_keepsake_cave_gems(W.seed, ref->origin_x, ref->origin_y,
            gem_grades) : 0;
        for (int gi = 0; gi < gems; gi++)
        {
            const long gem_model = world_keepsake_object_model(gem_grades[gi]);
            if ((gem_model <= 0) || (cd->thing_count >= WORLD_MAX_THINGS_PER_CHUNK))
                continue;
            const int64_t lx = ref->origin_x + (gi==0 ? 1 : gi==1 ? -1 : 0) - (int64_t)cx * WG_CHUNK;
            const int64_t ly = ref->origin_y + (gi==2 ? 1 : gi==3 ? -1 : 0) - (int64_t)cy * WG_CHUNK;
            if ((lx >= 0) && (ly >= 0) && (lx < WG_CHUNK) && (ly < WG_CHUNK) && (cd->kind[ly * WG_CHUNK + lx] == floor))
            {
                struct WorldThing *th = &cd->things[cd->thing_count++];
                memset(th, 0, sizeof(*th));
                th->oclass = TCls_Object;
                th->model = (uint16_t)gem_model;
                if (gem_grades[gi]==8 || gem_grades[gi]==9) th->extra=0x4b00 | gem_grades[gi];
                th->owner = WOwn_Neutral;
                th->x = (int32_t)(lx * STL_PER_SLB + 1) * COORD_PER_STL + COORD_PER_STL / 2;
                th->y = (int32_t)(ly * STL_PER_SLB + 1) * COORD_PER_STL + COORD_PER_STL / 2;
                th->z = -1;
                th->health = -1;
            }
        }
        for (int64_t wy = ref->origin_y - 3; wy <= ref->origin_y + 3; wy++)
            for (int64_t wx = ref->origin_x - 3; wx <= ref->origin_x + 3; wx++)
            {
                const int64_t lx = wx - (int64_t)cx * WG_CHUNK, ly = wy - (int64_t)cy * WG_CHUNK;
                if ((lx < 0) || (ly < 0) || (lx >= WG_CHUNK) || (ly >= WG_CHUNK) || (cd->thing_count >= WORLD_MAX_THINGS_PER_CHUNK))
                    continue;
                if ((cd->kind[ly * WG_CHUNK + lx] != floor) || ((wx == ref->origin_x) && (wy == ref->origin_y)))
                    continue;
                /* on the edge: next to something that isn't the cave's floor (this chunk's cells only) */
                TbBool edge = false;
                static const int ddx[4] = {1, -1, 0, 0}, ddy[4] = {0, 0, 1, -1};
                for (int k = 0; k < 4; k++)
                {
                    const int64_t nx = lx + ddx[k], ny = ly + ddy[k];
                    if ((nx >= 0) && (ny >= 0) && (nx < WG_CHUNK) && (ny < WG_CHUNK) && (cd->kind[ny * WG_CHUNK + nx] != floor))
                        edge = true;
                }
                if (!edge)
                    continue;
                uint64_t h = W.seed ^ ((uint64_t)wx * 0x9E3779B97F4A7C15ULL) ^ ((uint64_t)wy * 0xC2B2AE3D27D4EB4FULL) ^ 0x4445434FULL;
                h ^= h >> 33;
                h *= 0xff51afd7ed558ccdULL;
                h ^= h >> 33;
                h *= 0xc4ceb9fe1a85ec53ULL;
                h ^= h >> 33;
                if ((h % 100) >= 30)
                    continue;
                /* not on another thing */
                TbBool taken = false;
                for (int t = 0; (t < cd->thing_count) && !taken; t++)
                    taken = ((cd->things[t].x / (COORD_PER_STL * STL_PER_SLB)) == lx) &&
                        ((cd->things[t].y / (COORD_PER_STL * STL_PER_SLB)) == ly);
                if (taken)
                    continue;
                const char *name = (ref->reward == WgR_SpecialBox) ? box_decor[(h >> 8) % 3] :
                    ((ref->reward == WgR_GoldHoard) ? hoard_decor[(h >> 8) % 3] :
                    ((ref->biome < WgB_COUNT) ? biome_decor[ref->biome][(h >> 8) % 3] : "ROCK"));
                const long model = (name != NULL) ? get_id(object_desc, name) : -1;
                if (model <= 0)
                    continue;
                struct WorldThing *th = &cd->things[cd->thing_count++];
                memset(th, 0, sizeof(*th));
                th->oclass = TCls_Object;
                th->model = (uint16_t)model;
                th->owner = WOwn_Neutral;
                th->x = (int32_t)(lx * STL_PER_SLB + 1) * COORD_PER_STL + COORD_PER_STL / 2 + (int32_t)((h >> 16) % 129) - 64;
                th->y = (int32_t)(ly * STL_PER_SLB + 1) * COORD_PER_STL + COORD_PER_STL / 2 + (int32_t)((h >> 24) % 129) - 64;
                th->z = -1;
                th->health = -1;
            }
    }
}

/* The start's own chunks as the generator makes them, kept: every stamp copies from the same sixteen, and a chunk
   under a stamp reads up to four of them, so a new start's ground generated them some fifty times over (2026-11-13:
   half of the 190 ms a joiner's 25 chunks took). The generator gives the same chunk every time, so a kept one is the
   same as a fresh one; they are let go when the world's generator is made or ends. */
#define STAMP_SRC_MAX 16
static struct StampSrc {
    int32_t cx, cy;
    TbBool ok;
    struct WgChunk ch;
} stamp_src[STAMP_SRC_MAX];
static int stamp_src_n, stamp_src_next;

static const struct WgChunk *stamp_source_chunk(int32_t scx, int32_t scy)
{
    for (int i = 0; i < stamp_src_n; i++)
        if ((stamp_src[i].cx == scx) && (stamp_src[i].cy == scy))
            return stamp_src[i].ok ? &stamp_src[i].ch : NULL;
    struct StampSrc *s = &stamp_src[(stamp_src_n < STAMP_SRC_MAX) ? stamp_src_n++ : (stamp_src_next++ % STAMP_SRC_MAX)];
    s->cx = scx;
    s->cy = scy;
    s->ok = (wg_generate_chunk(W.gen, scx, scy, &s->ch) == 0);
    return s->ok ? &s->ch : NULL;
}

/** Only fresh cave recruits follow the local army. Read it here on the simulation thread, never in the
 *  generator worker or when restoring a creature. A copied start supplies its offset in world slabs. */
uint8_t world_generated_thing_level(const struct WgThing *wt, int64_t dx, int64_t dy)
{
    if (!wt->is_creature)
        return 0;
    if (wt->owner != WgO_Neutral || world_attract_active())
        return wt->level;

    const int64_t wx = (int64_t)floor(wt->x / STL_PER_SLB) + dx;
    const int64_t wy = (int64_t)floor(wt->y / STL_PER_SLB) + dy;
    const PlayerNumber p = world_nearest_start_player(wx, wy);
    int top = 3;
    if (p >= 0 && p < PLAYERS_COUNT)
    {
        struct WorldArmy army;
        world_threat_army(p, &army);
        const int cap = world_creature_level_cap(p);
        top = min(cap, max(3, army.median));
    }
    /* Stable per slab. Above the starting range, even repeated recruits cannot raise the next ceiling. */
    const int low = max(1, top - 2);
    return (uint8_t)(low + (int)(stamp_hash(W.seed, wx, wy) % (uint64_t)(top - low + 1)));
}

/** Copies the start structure into a freshly generated chunk wherever a stamp covers it: the dungeon's slabs, walls,
 *  doors and things (the player's become the seat's) and its portal. The ground round them stays the chunk's own,
 *  cleared as round the first start. */
static void apply_stamps(int32_t cx, int32_t cy, struct WorldChunkData *cd)
{
    ThingModel wood = get_id(door_desc, "WOOD");
    ThingModel brace = get_id(door_desc, "BRACED");
    struct WgStructRef start;
    if (W.stamp_count > 0)
        wg_start_ref(W.gen, &start);
    for (int n = 0; n < W.stamp_count; n++)
    {
        const struct WorldStamp *st = &W.stamps[n];
        if (st->plyr == WORLD_STAMP_WIPED)
            continue; /* a reset's: the generator's own ground there */
        int64_t x1, y1, x2, y2;
        stamp_rect(st, &x1, &y1, &x2, &y2);
        const int64_t cx1 = (int64_t)cx * WG_CHUNK, cy1 = (int64_t)cy * WG_CHUNK;
        const int64_t ox1 = max(x1, cx1), oy1 = max(y1, cy1);
        const int64_t ox2 = min(x2, cx1 + WG_CHUNK - 1), oy2 = min(y2, cy1 + WG_CHUNK - 1);
        if ((ox1 > ox2) || (oy1 > oy2))
            continue;
        const TbBool retired = (st->plyr < 0); /* its seat started again: the old start is nobody's, with no things */
        const uint8_t wown = retired ? (uint8_t)WOwn_Neutral : (uint8_t)((st->plyr == PLAYER0) ? WOwn_Player : WOwn_HumanBase + st->plyr);
        const int64_t hx = start.heart_x + st->dx, hy = start.heart_y + st->dy;
        uint8_t structure[WG_CHUNK_CELLS];
        memset(structure, 0, sizeof(structure));
        /* the dungeon's slabs and things, one source chunk at a time */
        for (int64_t scy = floor_div(oy1 - st->dy, WG_CHUNK); scy <= floor_div(oy2 - st->dy, WG_CHUNK); scy++)
        {
            for (int64_t scx = floor_div(ox1 - st->dx, WG_CHUNK); scx <= floor_div(ox2 - st->dx, WG_CHUNK); scx++)
            {
                const struct WgChunk *src = stamp_source_chunk((int32_t)scx, (int32_t)scy);
                if (src == NULL)
                    continue;
                for (int j = 0; j < WG_CHUNK_CELLS; j++)
                {
                    const int64_t x = scx * WG_CHUNK + j % WG_CHUNK + st->dx, y = scy * WG_CHUNK + j / WG_CHUNK + st->dy;
                    if ((x < ox1) || (x > ox2) || (y < oy1) || (y > oy2) || !stamp_structure_cell(src->slabs[j], src->owners[j]))
                        continue;
                    const int i = (int)((y - cy1) * WG_CHUNK + (x - cx1));
                    const uint8_t sl = src->slabs[j];
                    structure[i] = 1;
                    cd->kind[i] = (sl < WgS_COUNT) ? wg_kinds[sl] : SlbT_ROCK;
                    cd->owner[i] = (src->owners[j] == WgO_Player) ? wown : WOwn_Neutral;
                    cd->wall[i] = (sl == WgS_Wall);
                    cd->door[i] = 0;
                    if (sl == WgS_DoorWood)
                        cd->door[i] = (wood > 0) ? (uint8_t)wood : 1;
                    else if (sl == WgS_DoorBrace)
                        cd->door[i] = (brace > 0) ? (uint8_t)brace : 2;
                    if (slab_kind_has_no_ownership(cd->kind[i]))
                        cd->owner[i] = WOwn_Neutral;
                }
                for (int t = 0; !retired && (t < src->thing_count) && (cd->thing_count < WORLD_MAX_THINGS_PER_CHUNK); t++)
                {
                    const struct WgThing *wt = &src->things[t];
                    const int64_t ssx = (int64_t)floor(wt->x / STL_PER_SLB), ssy = (int64_t)floor(wt->y / STL_PER_SLB);
                    if ((ssx < scx * WG_CHUNK) || (ssx >= scx * WG_CHUNK + WG_CHUNK) || (ssy < scy * WG_CHUNK) ||
                        (ssy >= scy * WG_CHUNK + WG_CHUNK))
                        continue;
                    const int j = (int)((ssy - scy * WG_CHUNK) * WG_CHUNK + (ssx - scx * WG_CHUNK));
                    const int64_t sx = ssx + st->dx, sy = ssy + st->dy;
                    if ((sx < ox1) || (sx > ox2) || (sy < oy1) || (sy > oy2) || !stamp_structure_cell(src->slabs[j], src->owners[j]))
                        continue;
                    long model = get_id(wt->is_creature ? creature_desc : object_desc,
                        (wt->is_creature && wt->owner == WgO_Player && world_undead_player(st->plyr) && !strcmp(wt->name, "IMP")) ? "CRAWLING_HAND" : wt->name);
                    if (model <= 0)
                        continue;
                    const double tx = wt->x + (double)st->dx * STL_PER_SLB, ty = wt->y + (double)st->dy * STL_PER_SLB;
                    struct WorldThing *th = &cd->things[cd->thing_count];
                    memset(th, 0, sizeof(*th));
                    th->oclass = wt->is_creature ? TCls_Creature : TCls_Object;
                    th->model = (uint16_t)model;
                    th->owner = (wt->owner == WgO_Player) ? wown : WOwn_Neutral;
                    th->level = world_generated_thing_level(wt, st->dx, st->dy);
                    th->x = (int32_t)llround((tx - (double)cx1 * STL_PER_SLB) * COORD_PER_STL);
                    th->y = (int32_t)llround((ty - (double)cy1 * STL_PER_SLB) * COORD_PER_STL);
                    th->z = -1;
                    th->health = -1;
                    th->flags |= WTF_StampCopy;
                    cd->thing_count++;
                }
            }
        }
        /* the chunk's own ground round the dungeon, cleared as round the first start */
        const uint64_t salt = stamp_hash(W.seed, st->dx, st->dy);
        for (int64_t y = oy1; y <= oy2; y++)
        {
            for (int64_t x = ox1; x <= ox2; x++)
            {
                const int i = (int)((y - cy1) * WG_CHUNK + (x - cx1));
                if (structure[i])
                    continue;
                const int64_t ddx = x - hx, ddy = y - hy;
                const double d = sqrt((double)(ddx * ddx + ddy * ddy));
                const SlabKind k = cd->kind[i];
                if (((k == SlbT_GOLD) || (k == SlbT_DENSEGOLD) || (k == SlbT_GEMS))
                 && (d <= stamp_reach(salt ^ 0x474F4C44u, ddx, ddy, STAMP_NO_GOLD_DIST, STAMP_NO_GOLD_WOBBLE)))
                    cd->kind[i] = SlbT_EARTH;
                /* (and generator v10's Ice, frozen water: never claimed, it walled a start or its way to the portal off;
                   2026-12-09, audit 06-3) */
                if (((k == SlbT_ROCK) || (k == SlbT_LAVA) || (k == SlbT_WATER) || (k == SlbT_ICE) || (k == SlbT_CRACKED_ICE))
                 && ((d <= stamp_reach(salt, ddx, ddy, STAMP_CLEAR_DIST, STAMP_CLEAR_WOBBLE))
                  || stamp_way_to_portal(ddx, ddy, start.portal_x - start.heart_x, start.portal_y - start.heart_y)))
                    cd->kind[i] = SlbT_EARTH;
                if (k == SlbT_PATH)
                    cd->kind[i] = SlbT_EARTH;
                if (cd->kind[i] != k)
                {
                    cd->owner[i] = WOwn_Neutral;
                    cd->wall[i] = 0;
                    cd->door[i] = 0;
                }
            }
        }
        /* the chunk's own things on the dungeon's slabs, or on cleared ground, go: the clearing turns paths to earth, so a
           creature of the chunk's own (a neutral one in a cave there) was left inside it and tried to get out every turn
           (found 2026-11-12: a Beetle after Start again) */
        int kept = 0;
        for (int t = 0; t < cd->thing_count; t++)
        {
            struct WorldThing *th = &cd->things[t];
            const int64_t tx = cx1 + floor_div(th->x / COORD_PER_STL, STL_PER_SLB);
            const int64_t ty = cy1 + floor_div(th->y / COORD_PER_STL, STL_PER_SLB);
            const TbBool copied = (th->flags & WTF_StampCopy) != 0;
            th->flags &= (uint8_t)~WTF_StampCopy;
            if (!copied && (tx >= ox1) && (tx <= ox2) && (ty >= oy1) && (ty <= oy2))
            {
                const int i = (int)((ty - cy1) * WG_CHUNK + (tx - cx1));
                if (structure[i] || ((cd->kind[i] == SlbT_EARTH) && ((th->oclass == TCls_Object) || (th->oclass == TCls_Creature))))
                    continue;
            }
            cd->things[kept++] = *th;
        }
        cd->thing_count = kept;
    }
}

/** The player starts (world slabs): the first player's, then every seat's start dungeon. */
/** World slab of player start s: 0 the level's own (the home), then each stamp's (1 + W.stamp_count in all). */
static void world_start_at(const struct WgStructRef *start, int s, int64_t *x, int64_t *y)
{
    if (s == 0)
    {
        *x = W.home_x;
        *y = W.home_y;
        return;
    }
    *x = start->heart_x + W.stamps[s - 1].dx;
    *y = start->heart_y + W.stamps[s - 1].dy;
}

/** Slabs from a world slab to the nearest player start: research books grade by it, so every player's books grow
 *  from their own start outward. */
static double dist_to_nearest_start(int64_t x, int64_t y);
double world_dist_to_nearest_start(int64_t x, int64_t y)
{
    return dist_to_nearest_start(x, y);
}

static double dist_to_nearest_start(int64_t x, int64_t y)
{
    struct WgStructRef start;
    wg_start_ref(W.gen, &start);
    double best = 1e30;
    for (int i = 0; i < 1 + W.stamp_count; i++)
    {
        int64_t sx, sy;
        world_start_at(&start, i, &sx, &sy);
        const double dx = (double)(x - sx), dy = (double)(y - sy);
        const double d = sqrt(dx * dx + dy * dy);
        if (d < best)
            best = d;
    }
    return best;
}

/* Co-op (2026-11-10): enemies made for keepers in a party are a level higher. "For" a keeper: the one a raid comes
   for; else the keeper whose start dungeon is nearest the place (as the heroes' and books' grades go by the nearest
   start). Heroes and computer keepers' creatures of new ground, what an outpost or fortress sends, wild creatures. */
int world_coop_level_bonus(PlayerNumber plyr_idx)
{
    return (W.active && (world_coop_partner(plyr_idx) != PLAYER_NONE)) ? 1 : 0;
}

int world_coop_level_bonus_at(int64_t wx, int64_t wy)
{
    if (!W.active || (W.gen == NULL))
        return 0;
    TbBool any = false;
    for (PlayerNumber p = 0; (p < PLAYERS_COUNT) && !any; p++)
        any = (coop_partner[p] != 0);
    if (!any)
        return 0;
    struct WgStructRef start;
    wg_start_ref(W.gen, &start);
    PlayerNumber nearest = PLAYER_NONE;
    double best = 1e30;
    if (!seat_has_stamp(PLAYER0))
    {
        /* the level's own start is player 0's */
        const double dx = (double)(wx - start.heart_x), dy = (double)(wy - start.heart_y);
        best = dx * dx + dy * dy;
        nearest = PLAYER0;
    }
    for (int n = 0; n < W.stamp_count; n++)
    {
        if (W.stamps[n].plyr < 0)
            continue; /* a start given up */
        const double dx = (double)(wx - (start.heart_x + W.stamps[n].dx)), dy = (double)(wy - (start.heart_y + W.stamps[n].dy));
        if (dx * dx + dy * dy < best)
        {
            best = dx * dx + dy * dy;
            nearest = (PlayerNumber)W.stamps[n].plyr;
        }
    }
    return world_coop_level_bonus(nearest);
}

/** Circles (world_circles.c): the keeper whose start is nearest a world slab. */
PlayerNumber world_nearest_start_player(int64_t wx, int64_t wy)
{
    if (!W.active || (W.gen == NULL))
        return PLAYER_NONE;
    struct WgStructRef start;
    wg_start_ref(W.gen, &start);
    PlayerNumber nearest = PLAYER_NONE;
    double best = 1e30;
    if (!seat_has_stamp(PLAYER0))
    {
        /* the level's own start is player 0's */
        const double dx = (double)(wx - start.heart_x), dy = (double)(wy - start.heart_y);
        best = dx * dx + dy * dy;
        nearest = PLAYER0;
    }
    for (int n = 0; n < W.stamp_count; n++)
    {
        if (W.stamps[n].plyr < 0)
            continue; /* a start given up */
        const double dx = (double)(wx - (start.heart_x + W.stamps[n].dx)), dy = (double)(wy - (start.heart_y + W.stamps[n].dy));
        if (dx * dx + dy * dy < best)
        {
            best = dx * dx + dy * dy;
            nearest = (PlayerNumber)W.stamps[n].plyr;
        }
    }
    return nearest;
}

/* Circles of Hell, slow growth (2026-11-13): an enemy keeper grows slowly while left alone. The world day since
   which each keeper on record has been left alone (0: not known yet); every two days alone its creatures stand a
   level higher than their circle says, ten levels at most, given when its ground comes into play again (a chunk
   record is graded as it thaws). Being near it (its AI awake) starts the count again. Not farmable: the level is
   the circle's plus the days, never added up thaw after thaw. */
#define SLG_DAYS 2
#define SLG_CAP 10
static int32_t keeper_alone_since[WORLD_MAX_KEEPERS];

static int keeper_growth(int k)
{
    if ((k < 0) || (k >= WORLD_MAX_KEEPERS) || (k >= W.keeper_count))
        return 0;
    static int forced = -2;
    if (forced == -2)
    {
        const char *v = getenv("KFX_WORLD_GROWTEST");
        forced = (v != NULL) ? atoi(v) : -1;
    }
    if (forced >= 0)
        return min(forced, SLG_CAP);
    if (keeper_alone_since[k] <= 0)
        return 0;
    const long days = world_day_number() - keeper_alone_since[k];
    return (int)max(0L, min((long)SLG_CAP, days / SLG_DAYS));
}

static void keepers_alone_turn(void)
{
    if (!W.active || ((game.play_gameturn % 600) != 450))
        return;
    const int32_t today = (int32_t)world_day_number();
    for (int i = 0; (i < W.keeper_count) && (i < WORLD_MAX_KEEPERS); i++)
    {
        const struct WorldKeeper *wk = &W.keepers[i];
        if (wk->state == WKSt_Destroyed)
            continue;
        if ((keeper_alone_since[i] <= 0) || (wk->state == WKSt_Active))
            keeper_alone_since[i] = today;
    }
}

static void world_growth_reset(void)
{
    memset(keeper_alone_since, 0, sizeof(keeper_alone_since));
}

static size_t world_growth_save_size(void)
{
    return 4 + sizeof(keeper_alone_since);
}

static void world_growth_save(uint8_t *buf)
{
    {
        int known = 0;
        for (int i = 0; i < WORLD_MAX_KEEPERS; i++)
            known += (keeper_alone_since[i] > 0) ? 1 : 0;
        SYNCLOG("World: slow growth: saved, %d keepers with a day they were last near", known);
    }
    const uint32_t n = WORLD_MAX_KEEPERS;
    memcpy(buf, &n, 4);
    memcpy(buf + 4, keeper_alone_since, sizeof(keeper_alone_since));
}

static TbBool world_growth_load(const uint8_t *buf, size_t len)
{
    world_growth_reset();
    uint32_t n = 0;
    if (len < 4)
        return false;
    memcpy(&n, buf, 4);
    if ((n != WORLD_MAX_KEEPERS) || (len < 4 + sizeof(keeper_alone_since)))
        return false;
    memcpy(keeper_alone_since, buf + 4, sizeof(keeper_alone_since));
    int known = 0;
    for (int i = 0; i < WORLD_MAX_KEEPERS; i++)
        known += (keeper_alone_since[i] > 0) ? 1 : 0;
    SYNCLOG("World: slow growth: loaded, %d keepers with a day they were last near", known);
    return true;
}

/** Circles (world_circles.c): the heroes and computer keepers' creatures in a chunk's record get the level of the
 *  circle they stand in (never below the level they have; imps stay as they are). Returns how many changed. */
static int circles_grade_chunk(struct WorldChunkData *cd)
{
    int changed = 0, seen = 0, lo = 255, hi = 0, cmin = WC_CIRCLES, cmax = 1, grown = 0;
    for (int t = 0; t < cd->thing_count; t++)
    {
        struct WorldThing *th = &cd->things[t];
        if ((th->oclass != TCls_Creature) || (th->level == 0))
            continue;
        const TbBool keeper = (th->owner >= WOwn_Keeper0) && (th->owner < WOwn_HumanBase);
        if ((th->owner != WOwn_Heroes) && !keeper)
            continue;
        if (keeper && ((game.conf.crtr_conf.model[th->model].model_flags & CMF_IsSpecDigger) != 0))
            continue;
        const int64_t wx = (int64_t)cd->cx * WG_CHUNK + floor_div(th->x / COORD_PER_STL, STL_PER_SLB);
        const int64_t wy = (int64_t)cd->cy * WG_CHUNK + floor_div(th->y / COORD_PER_STL, STL_PER_SLB);
        int circle = 1;
        int level = world_circles_level_at_world(wx, wy, (int)th->level, &circle);
        if (keeper)
        {
            /* slow growth: a keeper left alone stands higher than its circle says */
            const int grow = keeper_growth((int)th->owner - WOwn_Keeper0);
            if (grow > 0)
                level = max((int)th->level, min(level + grow, 100));
            grown += (grow > 0) ? 1 : 0;
        }
        seen++;
        changed += (level != (int)th->level) ? 1 : 0;
        th->level = (uint8_t)level;
        lo = min(lo, level);
        hi = max(hi, level);
        cmin = min(cmin, circle);
        cmax = max(cmax, circle);
    }
    if (seen > 0)
        SYNCLOG("World circles: chunk (%d,%d), circle %d-%d: %d heroes and keepers' creatures at levels %d-%d (%d changed, %d "
            "grown while left alone; nearest keeper %d)", (int)cd->cx, (int)cd->cy, cmin, cmax, seen, lo, hi, changed, grown,
            (int)world_nearest_start_player((int64_t)cd->cx * WG_CHUNK + WG_CHUNK / 2, (int64_t)cd->cy * WG_CHUNK + WG_CHUNK / 2));
    return changed;
}

int world_coop_level_bonus_at_slab(MapSlabCoord slb_x, MapSlabCoord slb_y)
{
    return world_coop_level_bonus_at(world_slab_x_of(slb_x), world_slab_y_of(slb_y));
}

/** The enemies of a chunk's record (heroes, computer keepers' creatures) go up by so many levels; returns how many. */
static int coop_raise_enemies(struct WorldChunkData *cd, int bonus)
{
    int raised = 0;
    for (int t = 0; (t < cd->thing_count) && (bonus > 0); t++)
    {
        struct WorldThing *th = &cd->things[t];
        if ((th->oclass != TCls_Creature) || (th->level == 0))
            continue;
        if ((th->owner != WOwn_Heroes) && !((th->owner >= WOwn_Keeper0) && (th->owner < WOwn_HumanBase)))
            continue;
        th->level = (uint8_t)min(255, (int)th->level + bonus);
        raised++;
    }
    return raised;
}

/** The self-test's part on levels (KFX_COOP_TEST): by place (at a's heart; 400 slabs east of it), and the pass over
 *  a chunk's record. */
static void coop_selftest_levels(PlayerNumber a, const struct Thing *ha)
{
    const int64_t ax = world_slab_x_of(subtile_slab(ha->mappos.x.stl.num)), ay = world_slab_y_of(subtile_slab(ha->mappos.y.stl.num));
    static struct WorldChunkData probe;
    memset(&probe, 0, sizeof(probe));
    probe.thing_count = 5;
    const uint8_t owners[5] = {WOwn_Heroes, WOwn_Keeper0, WOwn_Neutral, WOwn_Player, WOwn_Heroes};
    for (int t = 0; t < 5; t++)
    {
        probe.things[t].oclass = (t == 4) ? TCls_Object : TCls_Creature;
        probe.things[t].owner = owners[t];
        probe.things[t].level = (uint8_t)((t == 4) ? 0 : 3);
    }
    const int raised = coop_raise_enemies(&probe, world_coop_level_bonus_at(ax, ay));
    SYNCLOG("World co-op test: a level higher at player %d's heart: %d; 400 slabs east: %d; of a hero, a keeper's "
        "creature, a neutral one and a player's at level 3 a chunk's pass makes %d, %d, %d, %d (%d raised)", (int)a,
        world_coop_level_bonus_at(ax, ay), world_coop_level_bonus_at(ax + 400, ay), (int)probe.things[0].level,
        (int)probe.things[1].level, (int)probe.things[2].level, (int)probe.things[3].level, raised);
}

/* Research books: the two reward caves nearest each player start always hold one. Which two they are depends on the
   generator and the start's place alone, but finding them asks the generator for every reward cave within 200 slabs
   of the start, and that took 44 ms (2026-11-13) in the turn the first cave near a start was made, in every session
   and at every new start. So each start's answer is kept once it is known, and worked out ahead of need
   (world_books_ahead): the same question asked of small squares, a few a turn, fills the generator's own memory of
   where structures are, and the one big question at the end - the very one that was always asked - is then answered
   from that memory. Asked before it is ready, it is answered at once, as before. */
#define BOOK_REACH 200
#define BOOK_SQUARE 64                                               /* slabs: a reward cave's region is 4 chunks wide */
#define BOOK_SQUARES_SIDE ((2 * BOOK_REACH + BOOK_SQUARE) / BOOK_SQUARE) /* squares across the box of the big question */
#define BOOK_SQUARES (BOOK_SQUARES_SIDE * BOOK_SQUARES_SIDE)
struct BookStart {
    int64_t xs, ys;      /* the start, a world slab */
    int64_t cave[2][2];  /* its two nearest reward caves (their origins; INT64_MIN: none) */
    uint8_t ready;
    uint8_t next;        /* the next square to ask about, while not ready */
    uint8_t again;       /* times the squares began again */
    unsigned epoch;      /* the generator's structure memory when the squares began (emptied since: they begin again) */
};
static struct BookStart *book_starts;
static int book_start_n, book_start_cap;

/** The two reward caves nearest a start: the question as it was always asked. */
static void book_caves_find(int64_t xs, int64_t ys, int64_t cave[2][2], TbBool urgent)
{
    /* The regular background scan has already visited the whole box. Split
       only a blocking lookup, and finish it on the same simulation turn. */
    int64_t origins[WG_REWARD_ORIGINS][2];
    const int found = wg_reward_origins(W.gen, xs - BOOK_REACH, ys - BOOK_REACH, xs + BOOK_REACH, ys + BOOK_REACH,
        origins, urgent && kfx_job_threads() > 1 ? kfx_parallel_for : NULL);
    const int n = min(found, WG_REWARD_ORIGINS);
    if (getenv("KFX_PERF_CHECK"))
    {
        struct WgStructRef refs[WG_REWARD_ORIGINS];
        const int expected = wg_structures_in(W.gen, xs - BOOK_REACH, ys - BOOK_REACH, xs + BOOK_REACH, ys + BOOK_REACH,
            1u << WgT_Reward, refs, WG_REWARD_ORIGINS);
        if (expected != found)
            ERRORLOG("Reward cave count differs (%d vs %d)", found, expected);
        for (int i = 0; i < n && i < expected; ++i)
            if ((refs[i].origin_x != origins[i][0]) || (refs[i].origin_y != origins[i][1]))
                ERRORLOG("Reward cave origin differs at %d", i);
    }
    double best[2] = {1e30, 1e30};
    cave[0][0] = cave[0][1] = cave[1][0] = cave[1][1] = INT64_MIN;
    for (int i = 0; i < n; i++)
    {
        const double dx = (double)(origins[i][0] - xs), dy = (double)(origins[i][1] - ys);
        const double d = sqrt(dx * dx + dy * dy);
        const int slot = (d < best[0]) ? 0 : ((d < best[1]) ? 1 : -1);
        if (slot < 0)
            continue;
        if (slot == 0)
        {
            best[1] = best[0];
            cave[1][0] = cave[0][0];
            cave[1][1] = cave[0][1];
        }
        best[slot] = d;
        cave[slot][0] = origins[i][0];
        cave[slot][1] = origins[i][1];
    }
}

/** The kept answer of a start, made (not ready) if it has none; NULL: no memory for one. */
static struct BookStart *book_start_of(int64_t xs, int64_t ys)
{
    for (int i = book_start_n - 1; i >= 0; i--)
        if ((book_starts[i].xs == xs) && (book_starts[i].ys == ys))
            return &book_starts[i];
    if (book_start_n >= book_start_cap)
    {
        const int ncap = (book_start_cap > 0) ? book_start_cap * 2 : 16;
        struct BookStart *n = (struct BookStart *)realloc(book_starts, (size_t)ncap * sizeof(*n));
        if (n == NULL)
            return NULL;
        book_starts = n;
        book_start_cap = ncap;
    }
    struct BookStart *b = &book_starts[book_start_n++];
    memset(b, 0, sizeof(*b));
    b->xs = xs;
    b->ys = ys;
    return b;
}

static void book_starts_forget(void)
{
    free(book_starts);
    book_starts = NULL;
    book_start_n = book_start_cap = 0;
}

/** One more square of a start's box asked about (nothing is kept of the answer but what the generator remembers);
 *  after the last, the big question itself. True when the start's answer is ready. */
static TbBool book_start_step(struct BookStart *b)
{
    if (b->ready)
        return true;
    const unsigned epoch = wg_structure_memory_epoch(W.gen);
    if ((b->next > 0) && (b->epoch != epoch) && (b->again < 3))
    {
        b->next = 0; /* the generator emptied its memory meanwhile: what the squares put there is gone */
        b->again++;
    }
    if (b->next == 0)
        b->epoch = epoch;
    if (b->next < BOOK_SQUARES)
    {
        const int64_t x1 = b->xs - BOOK_REACH + (int64_t)(b->next % BOOK_SQUARES_SIDE) * BOOK_SQUARE;
        const int64_t y1 = b->ys - BOOK_REACH + (int64_t)(b->next / BOOK_SQUARES_SIDE) * BOOK_SQUARE;
        wg_structures_in(W.gen, x1, y1, min(x1 + BOOK_SQUARE - 1, b->xs + BOOK_REACH), min(y1 + BOOK_SQUARE - 1, b->ys + BOOK_REACH),
            1u << WgT_Reward, NULL, 0);
        b->next++;
        if (b->next < BOOK_SQUARES)
            return false;
        if ((wg_structure_memory_epoch(W.gen) != b->epoch) && (b->again < 3))
            return false; /* (emptied during the last square: once more, at the next step) */
    }
    book_caves_find(b->xs, b->ys, b->cave, false);
    b->ready = 1;
    return true;
}

/** Is a start's answer known (or never needed: no research books in this world)? */
static TbBool book_start_ready(int64_t xs, int64_t ys)
{
    if (!world_progress_books_active() || (world_progress_book_model() <= 0))
        return true;
    for (int i = book_start_n - 1; i >= 0; i--)
        if ((book_starts[i].xs == xs) && (book_starts[i].ys == ys))
            return book_starts[i].ready != 0;
    return false;
}

static TbBool book_cave_guaranteed(const struct WgStructRef *ref)
{
    struct WgStructRef start;
    wg_start_ref(W.gen, &start);
    for (int st_i = 0; st_i < 1 + W.stamp_count; st_i++)
    {
        int64_t xs, ys;
        world_start_at(&start, st_i, &xs, &ys);
        /* only a start within the search's reach can have this cave among its two (the box is +-200) */
        if ((ref->origin_x < xs - BOOK_REACH) || (ref->origin_x > xs + BOOK_REACH) || (ref->origin_y < ys - BOOK_REACH) ||
            (ref->origin_y > ys + BOOK_REACH))
            continue;
        int64_t found[2][2];
        struct BookStart *b = book_start_of(xs, ys);
        if (b == NULL)
            book_caves_find(xs, ys, found, true);
        else
        {
            if (!b->ready)
            {
                book_caves_find(xs, ys, b->cave, true); /* needed before the squares were through: at once, as it always was */
                b->ready = 1;
            }
            memcpy(found, b->cave, sizeof(found));
        }
        for (int k = 0; k < 2; k++)
        {
            if ((found[k][0] == ref->origin_x) && (found[k][1] == ref->origin_y))
                return true;
        }
    }
    return false;
}

static TbBool book_floor(SlabKind kind)
{
    return (kind != SlbT_ROCK) && (kind != SlbT_GOLD) && (kind != SlbT_DENSEGOLD) && (kind != SlbT_GEMS) &&
        (kind != SlbT_EARTH) && (kind != SlbT_TORCHDIRT) && (kind != SlbT_LAVA) && (kind != SlbT_WATER) &&
        !slab_kind_is_door(kind) && (kind < SlbT_WALLDRAPE || kind > SlbT_WALLPAIRSHR);
}

/** Books of the reward caves and fortresses in a fresh chunk: in the cave's middle, or inside the fortress by its
 *  gate. Only the chunk that holds a book's spot places it. */
static void place_books(const struct WgChunk *ch, int32_t cx, int32_t cy, struct WorldChunkData *cd)
{
    const ThingModel model = world_progress_book_model();
    if (!world_progress_books_active() || (model <= 0))
        return;
    for (int s = 0; s < ch->struct_count; s++)
    {
        const struct WgStructRef *ref = &ch->structs[s];
        if ((ref->id.type != WgT_Reward) && (ref->id.type != WgT_Fortress))
            continue;
        if (ref->id.type == WgT_Fortress && W.gen_version >= WG_STRONGHOLDS_VERSION)
            continue; /* only the selected stronghold plan places its books */
        uint8_t kind = 0;
        struct WgStructRef graded = *ref;
        graded.distance = dist_to_nearest_start(ref->origin_x, ref->origin_y);
        const int n = world_progress_books_of(&graded, W.seed, (ref->id.type == WgT_Reward) && book_cave_guaranteed(ref), &kind);
        const int64_t mx = (ref->bbox_x1 + ref->bbox_x2) / 2, my = (ref->bbox_y1 + ref->bbox_y2) / 2;
        for (int k = 0; k < n; k++)
        {
            int64_t bx = mx + k, by = my;
            if (ref->vault && vault_plan(ref->vault).kind==VkLibrary) {
                int turn=vault_plan(ref->vault).turn;
                bx=ref->origin_x+vault_dx(turn,-4,0);
                by=ref->origin_y+vault_dy(turn,-4,0);
            }
            if (ref->id.type == WgT_Fortress)
            {
                /* one slab inside the gate, toward the middle */
                bx = ref->gate_x + ((mx > ref->gate_x) ? 1 : ((mx < ref->gate_x) ? -1 : 0)) + k;
                by = ref->gate_y + ((my > ref->gate_y) ? 1 : ((my < ref->gate_y) ? -1 : 0));
            }
            const int64_t lx = bx - (int64_t)cx * WG_CHUNK, ly = by - (int64_t)cy * WG_CHUNK;
            if ((lx < 0) || (ly < 0) || (lx >= WG_CHUNK) || (ly >= WG_CHUNK) || (cd->thing_count >= WORLD_MAX_THINGS_PER_CHUNK))
                continue;
            if (!book_floor(cd->kind[ly * WG_CHUNK + lx]))
                continue;
            struct WorldThing *th = &cd->things[cd->thing_count++];
            memset(th, 0, sizeof(*th));
            th->oclass = TCls_Object;
            th->model = (uint16_t)model;
            th->owner = WOwn_Neutral;
            th->x = (int32_t)(lx * STL_PER_SLB + 1) * COORD_PER_STL + COORD_PER_STL / 2;
            th->y = (int32_t)(ly * STL_PER_SLB + 1) * COORD_PER_STL + COORD_PER_STL / 2;
            th->z = -1;
            th->health = -1;
            th->extra = kind;
            SYNCLOG("World progress: chunk (%d,%d) holds a research book (kind %d) at world slab (%ld,%ld) in a %s",
                (int)cx, (int)cy, (int)kind, (long)bx, (long)by, wg_struct_type_name(ref->id.type));
        }
    }
}

int world_biome_parent(int biome)
{
    switch (biome)
    {
    case WgB_LavaOcean: case WgB_LavaRivers: return WgB_Volcanic;
    case WgB_FloodedOcean: case WgB_FloodedRivers: return WgB_Flooded;
    case WgB_DeadMans: return WgB_Earthen;
    default: return ((biome >= 0) && (biome < WG_V6_BIOMES)) ? biome : WgB_Earthen;
    }
}

TbBool world_land_fits(int64_t x1, int64_t y1, int64_t x2, int64_t y2, TbBool no_provinces)
{
    if (!W.active || (W.gen == NULL) || (W.gen_version < 7))
        return true; /* version 6 places as it always did */
    return wg_land_fits(W.gen, x1, y1, x2, y2, no_provinces);
}

int world_biome_at_subtile(MapSubtlCoord stl_x, MapSubtlCoord stl_y)
{
    if (!W.active || (W.gen == NULL))
        return WgB_Earthen;
    return wg_biome_at(W.gen, world_slab_x_of(subtile_slab(stl_x)), world_slab_y_of(subtile_slab(stl_y)));
}

/* worldgen.py HERO_TYPES: name, weight, the distance from which it guards fortresses */
static const struct { const char *name; int weight; int from; } hero_table[] = {
    {"ARCHER", 4, 0}, {"DWARFA", 3, 0}, {"THIEF", 2, 0}, {"BARBARIAN", 3, 120}, {"MONK", 2, 160},
    {"WIZARD", 2, 200}, {"WITCH", 1, 260}, {"SAMURAI", 1, 320}, {"GIANT", 1, 320}, {"KNIGHT", 1, 400},
};
#define HERO_TABLE_LEN ((int)(sizeof(hero_table) / sizeof(hero_table[0])))

static uint64_t hero_hash(uint64_t seed, int64_t x, int64_t y)
{
    uint64_t h = seed ^ ((uint64_t)x * 0x9E3779B97F4A7C15ULL) ^ ((uint64_t)y * 0xC2B2AE3D27D4EB4FULL) ^ 0x4845524FULL;
    h ^= h >> 33;
    h *= 0xff51afd7ed558ccdULL;
    h ^= h >> 33;
    h *= 0xc4ceb9fe1a85ec53ULL;
    h ^= h >> 33;
    return h;
}

static int hero_level_at(double d) /* worldgen.py _level_for(distance, 120, 8) */
{
    return max(1, min(8, 1 + (int)(d / 120.0)));
}

/** A fortress guard of a fresh chunk, re-graded for the nearest player start: false when it isn't there at all (a
 *  fortress near a start has fewer guards). Deterministic from the guard's position. */
static TbBool regrade_hero(int64_t wx, int64_t wy, long *model, uint8_t *level)
{
    const double dx = (double)(wx - W.home_x), dy = (double)(wy - W.home_y);
    const double d_first = sqrt(dx * dx + dy * dy);
    const double d = dist_to_nearest_start(wx, wy);
    if (d + 1.0 >= d_first)
        return true; /* the first player's start is the nearest: as generated */
    const uint64_t h = hero_hash(W.seed, wx, wy);
    /* fewer guards: as many as the generator puts there (3 + d / 100, at most 11) */
    const double keep = (3.0 + d / 100.0) / min(11.0, 3.0 + d_first / 100.0);
    if ((double)(h % 1000) >= keep * 1000.0)
        return false;
    /* the level, with the generator's random step kept */
    const int step = max(0, min(1, (int)*level - hero_level_at(d_first)));
    *level = (uint8_t)(hero_level_at(d) + step);
    /* a hero too strong for here becomes one of those that guard at this distance */
    const char *name = NULL;
    for (int i = 0; i < HERO_TABLE_LEN; i++)
    {
        if (*model == get_id(creature_desc, hero_table[i].name))
            name = hero_table[i].name;
    }
    int from = 0;
    for (int i = 0; (i < HERO_TABLE_LEN) && (name != NULL); i++)
    {
        if (strcmp(name, hero_table[i].name) == 0)
            from = hero_table[i].from;
    }
    if ((name == NULL) || (from <= d))
        return true;
    int total = 0;
    for (int i = 0; i < HERO_TABLE_LEN; i++)
        total += (hero_table[i].from <= d) ? hero_table[i].weight : 0;
    int pick = (int)((h >> 20) % (uint64_t)max(total, 1));
    for (int i = 0; i < HERO_TABLE_LEN; i++)
    {
        if (hero_table[i].from > d)
            continue;
        if (pick < hero_table[i].weight)
        {
            const long m = get_id(creature_desc, hero_table[i].name);
            if (m > 0)
                *model = m;
            break;
        }
        pick -= hero_table[i].weight;
    }
    return true;
}

static void cm_soon_mats(int32_t cx, int32_t cy, struct WorldChunkData *cd);

/* The generator knows only the original start. Other starts can be added
 * while a worker is generating, and strongholds can relocate a deposit. */
static void limit_generated_gems(int64_t cx, int64_t cy, uint8_t *kinds)
{
    if (W.gen_version < WG_GEM_CIRCLES_VERSION || dm_match_active())
        return;
    for (int i = 0; i < WG_CHUNK_CELLS; i++)
        if (kinds[i] == SlbT_GEMS &&
            !wg_gems_allowed(wg_options(W.gen), world_circle_at_world(cx * WG_CHUNK + i % WG_CHUNK, cy * WG_CHUNK + i / WG_CHUNK)))
            kinds[i] = SlbT_EARTH;
}

static TbBool gen_ahead_hit; /* KFX_WORLD_CMTRACE: the last generated chunk came from the worker */
static TbBool generate_chunk_data(int32_t cx, int32_t cy, struct WorldChunkData *cd)
{
    static struct WgChunk ch;
    memset(cd, 0, sizeof(*cd));
    cd->cx = cx;
    cd->cy = cy;
    cd->fresh = 1;
    int64_t gt[7] = {0}; /* KFX_WORLD_PROFILE: when each part of making the chunk was done */
    const int64_t gt0 = world_prof_now();
    const TbBool ahead = wga_take_full(cx, cy, &ch); /* (KFX_WORLD_GENAHEAD: made ahead) */
    gen_ahead_hit = ahead;
    if (ahead && getenv("KFX_PERF_CHECK"))
    {
        static struct WgChunk reference;
        if (wg_generate_chunk(W.gen, cx, cy, &reference) != 0 || memcmp(&reference, &ch, sizeof(ch)) != 0)
            ERRORLOG("Worker chunk mismatch at %d,%d", (int)cx, (int)cy);
        else
            SYNCLOG("Worker chunk checked %d,%d", (int)cx, (int)cy);
    }
    if (!ahead && (wg_generate_chunk(W.gen, cx, cy, &ch) != 0))
    {
        ERRORLOG("World: chunk (%d,%d) could not be generated", (int)cx, (int)cy);
        for (int i = 0; i < WG_CHUNK_CELLS; i++)
            cd->kind[i] = SlbT_ROCK;
        return false;
    }
    gt[0] = world_prof_now();
    for (int s = 0; s < ch.struct_count; s++)
    {
        if (ch.structs[s].id.type == WgT_Keeper)
            keeper_register(&ch.structs[s]);
    }
    if (world_paged)
    {
        /* the chunked world: also the keepers whose threat radius may reach this chunk, so that the player's
           creatures coming near load their base (cm_collect_wanted) */
        struct WgStructRef near[4];
        const int64_t x1 = (int64_t)cx * WG_CHUNK - WORLD_KEEPER_REACH, y1 = (int64_t)cy * WG_CHUNK - WORLD_KEEPER_REACH;
        const int n = wg_structures_in(W.gen, x1, y1, x1 + WG_CHUNK - 1 + 2 * WORLD_KEEPER_REACH,
            y1 + WG_CHUNK - 1 + 2 * WORLD_KEEPER_REACH, 1u << WgT_Keeper, near, 4);
        for (int s = 0; (s < n) && (s < 4); s++)
            keeper_register(&near[s]);
    }
    gt[1] = world_prof_now();
    ThingModel wood = get_id(door_desc, "WOOD");
    ThingModel brace = get_id(door_desc, "BRACED");
    for (int i = 0; i < WG_CHUNK_CELLS; i++)
    {
        uint8_t s = ch.slabs[i];
        cd->kind[i] = (s < WgS_COUNT) ? wg_kinds[s] : SlbT_ROCK;
        cd->texture[i] = (uint8_t)wg_biome_texture(ch.biomes[i]);
        cd->texture_initial[i] = cd->texture[i];
        cd->owner[i] = wg_owner_to_world(ch.owners[i], &ch.keeper);
        cd->wall[i] = (s == WgS_Wall);
        if (s == WgS_DoorWood)
            cd->door[i] = (wood > 0) ? (uint8_t)wood : 1;
        else if (s == WgS_DoorBrace)
            cd->door[i] = (brace > 0) ? (uint8_t)brace : 2;
        if (slab_kind_has_no_ownership(cd->kind[i]))
            cd->owner[i] = WOwn_Neutral;
    }
    const int64_t ox = (int64_t)cx * WG_CHUNK * STL_PER_SLB, oy = (int64_t)cy * WG_CHUNK * STL_PER_SLB;
    int heroes_regraded = 0, heroes_dropped = 0;
    for (int t = 0; (t < ch.thing_count) && (cd->thing_count < WORLD_MAX_THINGS_PER_CHUNK); t++)
    {
        const struct WgThing *wt = &ch.things[t];
        if (wt->starting_fighter && wt->starting_fighter > world_rules_creature_start())
            continue; /* Only newly generated armies. Never trim saved creatures. */
        struct WorldThing *th = &cd->things[cd->thing_count];
        memset(th, 0, sizeof(*th));
        th->oclass = wt->is_creature ? TCls_Creature : TCls_Object;
        long model = get_id(wt->is_creature ? creature_desc : object_desc,wt->name);
        if (wt->is_creature && !strcmp(wt->name,"IMP")) {
            /* Respect the owner's faction and the normal Imp fallback when
               the Crawling Hand mod is absent. */
            const int seat = dm_at(cx,cy);
            if (seat >= 0) model = undead_digger(dm_player(seat),model);
            else if (wt->owner == WgO_Player) model = undead_digger(PLAYER0,model);
        }
        if (model <= 0)
        {
            WARNLOG("World: unknown %s %s", wt->is_creature ? "creature" : "object", wt->name);
            continue;
        }
        th->owner = wg_owner_to_world(wt->owner, &wt->keeper);
        th->level = world_generated_thing_level(wt, 0, 0);
        if (wt->is_creature && (th->owner == WOwn_Heroes) && (W.stamp_count > 0))
        {
            /* fortress guards follow the nearest player start */
            const long was_model = model;
            const uint8_t was_level = th->level;
            if (!regrade_hero((int64_t)floor(wt->x / STL_PER_SLB), (int64_t)floor(wt->y / STL_PER_SLB), &model, &th->level))
            {
                heroes_dropped++;
                continue;
            }
            if ((model != was_model) || (th->level != was_level))
                heroes_regraded++;
        }
        th->model = (uint16_t)model;
        th->x = (int32_t)llround((wt->x - (double)ox) * COORD_PER_STL);
        th->y = (int32_t)llround((wt->y - (double)oy) * COORD_PER_STL);
        th->z = -1; /* on the floor */
        th->health = -1;
        if (wt->has_gate)
            th->extra = 1;
        cd->thing_count++;
    }
    if (heroes_regraded + heroes_dropped > 0)
        SYNCLOG("World: chunk (%d,%d): %d fortress guards re-graded and %d left out for the nearest player start",
            (int)cx, (int)cy, heroes_regraded, heroes_dropped);
    /* no heart objects: placing the heart pedestal makes the heart (a slab object) */
    gt[2] = world_prof_now();
    if (dm_is_match(dm_live_profile())) return true; /* No additional structures in the arena. */
    place_books(&ch, cx, cy, cd);
    gt[3] = world_prof_now();
    decorate_rewards(&ch, cx, cy, cd);
    gt[4] = world_prof_now();
    apply_setpieces(cx, cy, cd); /* set pieces (world_setpiece.c): decided before the outposts, which keep off them */
    const int64_t after_sp = world_prof_now();
    apply_outposts(cx, cy, cd);
    const int64_t after_sites = world_prof_now();
    apply_forest_network(cx, cy, cd);
    const int64_t after_op = world_prof_now();
    if (!world_attract_active())
        circles_grade_chunk(cd); /* circles (world_circles.c): enemies as strong as the circle they stand in */
    {
        /* co-op: the enemies of ground nearest a party's start are a level higher */
        const int bonus = world_coop_level_bonus_at((int64_t)cx * WG_CHUNK + WG_CHUNK / 2, (int64_t)cy * WG_CHUNK + WG_CHUNK / 2);
        const int raised = coop_raise_enemies(cd, bonus);
        if (raised > 0)
            SYNCLOG("World: chunk (%d,%d): %d enemies a level higher (the nearest start is a party's)", (int)cx, (int)cy, raised);
    }
    /* Elite posts double the final stronghold grade, including circles and co-op.
     * Only fresh generation takes this path. A thawed Vampire keeps its earned level. */
    for (int t = 0; t < cd->thing_count; t++)
    {
        struct WorldThing *th = &cd->things[t];
        if (th->oclass == TCls_Creature && th->owner >= WOwn_Keeper0 && th->owner < WOwn_HumanBase &&
            (th->extra & (UD_POST|UD_ELITE)) == (UD_POST|UD_ELITE))
            th->level = min(CREATURE_MAX_LEVEL_LIMIT, 2 * th->level);
    }
    cm_soon_mats(cx, cy, cd); /* a new start's Welcome Mat, laid while this chunk of its ground was still to come */
    gt[5] = world_prof_now();
    if (gt0 && gt[5] - gt[4] >= 1000000)
        SYNCLOG("Overlay us (%d,%d) setpieces %ld outposts %ld forest %ld grading %ld", (int)cx,(int)cy,
            (long)((after_sp-gt[4])/1000),(long)((after_sites-after_sp)/1000),(long)((after_op-after_sites)/1000),
            (long)((gt[5]-after_op)/1000));
    apply_stamps(cx, cy, cd);
    limit_generated_gems(cx, cy, cd->kind);
    gt[6] = world_prof_now();
    if ((gt0 != 0) && (gt[6] - gt0 >= 3000000))
        SYNCLOG("World profile: chunk (%d,%d) took %.1f ms to make: the generator %.1f, keepers near %.1f, its ground and "
            "things %.1f, books %.1f, cave decorations %.1f, outposts and levels %.1f, start copies %.1f", (int)cx, (int)cy,
            (double)(gt[6] - gt0) / 1e6, (double)(gt[0] - gt0) / 1e6, (double)(gt[1] - gt[0]) / 1e6,
            (double)(gt[2] - gt[1]) / 1e6, (double)(gt[3] - gt[2]) / 1e6, (double)(gt[4] - gt[3]) / 1e6,
            (double)(gt[5] - gt[4]) / 1e6, (double)(gt[6] - gt[5]) / 1e6);
    return true;
}

/******************************************************************************/
/* Chunk records */

struct RecWriter {
    uint8_t *buf;
    uint32_t len, cap;
    TbBool err;                        /* an allocation failed: the record is incomplete */
    TbBool trace_growth;
    unsigned growths;
    int64_t growth_ns;
};

static void rec_reserve(struct RecWriter *w, uint32_t n)
{
    if (w->err || n > UINT32_MAX / 2 - w->len)
    {
        w->err = true;
        return;
    }
    if (n == 0)
        return; /* (nothing to copy; an empty writer has no buffer yet, and memcpy must not be given NULL) */
    if (w->len + n > w->cap)
    {
        uint32_t ncap = (w->cap == 0) ? 4096 : w->cap;
        while (w->len + n > ncap)
            ncap *= 2;
        const int64_t started = w->trace_growth ? get_time_tick_ns() : 0;
        uint8_t *nb = (uint8_t *)realloc(w->buf, ncap);
        if (w->trace_growth)
        {
            ++w->growths;
            w->growth_ns += get_time_tick_ns() - started;
        }
        if (nb == NULL)
        {
            w->err = true;
            return;
        }
        w->buf = nb;
        w->cap = ncap;
    }
}

static void rec_put(struct RecWriter *w, const void *p, uint32_t n)
{
    if (!n) return;
    rec_reserve(w, n);
    if (w->err) return;
    memcpy(w->buf + w->len, p, n);
    w->len += n;
}

static void rec_u32(struct RecWriter *w, uint32_t v) { rec_put(w, &v, 4); }

struct RecReader {
    const uint8_t *buf;
    uint32_t len, pos;
    TbBool bad;
};

static void rec_get(struct RecReader *r, void *p, uint32_t n)
{
    if (r->pos + n > r->len)
    {
        r->bad = true;
        memset(p, 0, n);
        return;
    }
    memcpy(p, r->buf + r->pos, n);
    r->pos += n;
}

static uint32_t rec_get_u32(struct RecReader *r) { uint32_t v; rec_get(r, &v, 4); return v; }
/** The next u32 without reading it (0 when there are fewer than 4 bytes left). */
static uint32_t rec_peek_u32(const struct RecReader *r)
{
    uint32_t v = 0;
    if (!r->bad && (r->len - r->pos >= 4))
        memcpy(&v, r->buf + r->pos, 4);
    return v;
}

static TbBool pack_zstd(const uint8_t *raw, uint32_t raw_len, uint8_t **out, uint32_t *out_len);

/** Compressed blob: u32 raw length, then the zlib stream. */
static TbBool pack_zlib(const uint8_t *raw, uint32_t raw_len, uint8_t **out, uint32_t *out_len)
{
    size_t zlen = kfx_zlib_bound(raw_len); /* libdeflate: zlib's format, about twice as fast (2026-11-09) */
    uint8_t *z = (uint8_t *)malloc(zlen + 4);
    if (z == NULL)
        return false;
    memcpy(z, &raw_len, 4);
    if (!kfx_zlib_compress(z + 4, &zlen, raw, raw_len, 1))
    {
        free(z);
        return false;
    }
    *out = z;
    *out_len = (uint32_t)zlen + 4;
    return true;
}

/* The whole world blob may be far bigger than one chunk's record (audit 2026-11-21: a busy server's loaded pages and
   explored chunks can pass 64 MiB, and such a save was written but refused when loaded: "saved world is damaged"). */
#define WORLD_BLOB_RAW_MAX (1024u * 1024u * 1024u)
/* In a packed blob's raw length: the stream is zstd, not zlib (KFX_SAVE_CODEC=zstd or ksc, research prototype
   2026-11-28: the world blob of a 15-day save, 13.8 MB, packed in 5 ms instead of 25). */
#define WORLD_PACK_ZSTD 0x80000000u

/* each thread its own (chunk records are packed on the job threads) */
static __thread ZSTD_CCtx *pack_cctx;
static __thread ZSTD_DCtx *pack_dctx;

/** A blob or a chunk record packed as zstd level 1, with WORLD_PACK_ZSTD in its length (a chunk record: 8 us
 *  instead of libdeflate's 103, read back in 6 instead of 48, measured 2026-11-28). */
static TbBool pack_zstd(const uint8_t *raw, uint32_t raw_len, uint8_t **out, uint32_t *out_len)
{
    if ((pack_cctx == NULL) && ((pack_cctx = ZSTD_createCCtx()) == NULL))
        return false;
    const size_t cap = (size_t)raw_len + (raw_len >> 8) + 64; /* >= ZSTD_COMPRESSBOUND (whose test against its max is always false for a u32 on 64-bit: -Werror=type-limits) */
    uint8_t *z = (uint8_t *)malloc(cap + 4);
    if (z == NULL)
        return false;
    const size_t zl = ZSTD_compressCCtx(pack_cctx, z + 4, cap, raw, raw_len, 1);
    if (ZSTD_isError(zl))
    {
        free(z);
        return false;
    }
    const uint32_t mark = raw_len | WORLD_PACK_ZSTD;
    memcpy(z, &mark, 4);
    *out = z;
    *out_len = (uint32_t)zl + 4;
    return true;
}

/** A chunk record or the world blob: zstd with KFX_SAVE_CODEC (research prototype 2026-11-28), else zlib as before. */
static TbBool pack(const uint8_t *raw, uint32_t raw_len, uint8_t **out, uint32_t *out_len)
{
    if (save_codec_choice() != SCC_Zlib)
        return pack_zstd(raw, raw_len, out, out_len);
    return pack_zlib(raw, raw_len, out, out_len);
}

static TbBool unpack_max(const uint8_t *z, uint32_t zlen, uint8_t **out, uint32_t *out_len, uint32_t max_raw)
{
    if (zlen < 4)
        return false;
    uint32_t raw_len;
    memcpy(&raw_len, z, 4);
    const TbBool zstd = (raw_len & WORLD_PACK_ZSTD) != 0;
    raw_len &= ~WORLD_PACK_ZSTD;
    if (raw_len > max_raw)
        return false;
    uint8_t *raw = (uint8_t *)malloc(raw_len ? raw_len : 1);
    if (raw == NULL)
        return false;
    size_t rl = 0;
    if (zstd)
    {
        rl = ((pack_dctx != NULL) || ((pack_dctx = ZSTD_createDCtx()) != NULL)) ? ZSTD_decompressDCtx(pack_dctx, raw, raw_len, z + 4, zlen - 4) : (size_t)-1;
        if (ZSTD_isError(rl))
            rl = (size_t)-1;
    }
    if ((zstd && (rl != raw_len)) || (!zstd && (!kfx_zlib_uncompress(raw, raw_len, z + 4, zlen - 4, &rl) || (rl != raw_len))))
    {
        free(raw);
        return false;
    }
    *out = raw;
    *out_len = raw_len;
    return true;
}

static TbBool unpack(const uint8_t *z, uint32_t zlen, uint8_t **out, uint32_t *out_len)
{
    return unpack_max(z, zlen, out, out_len, 64u * 1024u * 1024u);
}

/* What world_read_slab_box read of chunks that weren't loaded: slab kinds and the player's slabs, by world chunk
 * (direct-mapped). An entry is forgotten when its chunk's record is written; the cache is dropped at level end and
 * when a save is loaded. */
#define PEEK_CACHE_BITS 12
#define PEEK_CACHE_SIZE (1 << PEEK_CACHE_BITS)
struct PeekEntry {
    int32_t cx, cy;
    uint8_t valid;
    uint8_t kind[WG_CHUNK_CELLS];
    uint8_t owner[WG_CHUNK_CELLS];     /* WorldOwner (generated chunks: only the start's player and neutral) */
};
static struct PeekEntry *peek_cache = NULL;

static struct PeekEntry *peek_cache_slot(int64_t cx, int64_t cy)
{
    const uint64_t key = ((uint64_t)(uint32_t)cx << 32) | (uint32_t)cy;
    return &peek_cache[(key * 0x9E3779B97F4A7C15ull) >> (64 - PEEK_CACHE_BITS)];
}

static void peek_cache_forget(int64_t cx, int64_t cy)
{
    if (peek_cache == NULL)
        return;
    struct PeekEntry *e = peek_cache_slot(cx, cy);
    if (e->valid && (e->cx == cx) && (e->cy == cy))
        e->valid = 0;
}

static void peek_cache_drop(void)
{
    free(peek_cache);
    peek_cache = NULL;
}

/** The 32-bit words of a player set a chunk record keeps: enough for the players in use. */
static uint32_t rec_mask_words(void)
{
    const uint32_t n = (uint32_t)(PLAYERS_COUNT + 31) / 32;
    return (n < 1) ? 1 : (n > PLAYER_MASK_WORDS) ? PLAYER_MASK_WORDS : n;
}

static void rec_put_masks(struct RecWriter *w, const PlayerBitFlags *masks, int count, uint32_t words)
{
    for (int i = 0; i < count; i++)
        rec_put(w, masks[i].w, 4 * words);
}

/** Player sets of `words` words a cell; the words past this build's are dropped. */
static void rec_get_masks(struct RecReader *r, PlayerBitFlags *masks, int count, uint32_t words)
{
    for (int i = 0; i < count; i++)
    {
        for (uint32_t k = 0; k < words; k++)
        {
            uint32_t v = rec_get_u32(r);
            if (k < PLAYER_MASK_WORDS)
                masks[i].w[k] = v;
        }
    }
}

/** 16-bit player sets (records before WCK5). */
static void rec_get_masks16(struct RecReader *r, PlayerBitFlags *masks, int count)
{
    for (int i = 0; i < count; i++)
    {
        uint16_t v = 0;
        rec_get(r, &v, 2);
        masks[i] = pmask_from_u32(v);
    }
}

/** Stores a chunk's record; false when it couldn't be (out of memory). */
/** A chunk's record packed (touches nothing shared: job threads may make several at once). */
static TbBool record_pack(const struct WorldChunkData *cd, uint8_t **out, uint32_t *out_len)
{
    struct RecWriter w;
    memset(&w, 0, sizeof(w));
    rec_u32(&w, WORLD_REC_MAGIC);
    rec_put(&w, &cd->cx, 4);
    rec_put(&w, &cd->cy, 4);
    rec_put(&w, cd->kind, sizeof(cd->kind));
    rec_put(&w, cd->owner, sizeof(cd->owner));
    rec_put(&w, cd->health, sizeof(cd->health));
    rec_put(&w, cd->texture, sizeof(cd->texture));
    rec_put(&w, cd->texture_initial, sizeof(cd->texture_initial));
    const uint32_t words = rec_mask_words();
    rec_u32(&w, words);
    rec_put_masks(&w, cd->revealed, CHUNK_STL_CELLS, words);
    rec_u32(&w, (uint32_t)cd->thing_count);
    rec_put(&w, cd->things, (uint32_t)(sizeof(struct WorldThing) * cd->thing_count));
    rec_put_masks(&w, cd->dig, WG_CHUNK_CELLS, words);
    if (cd->ext_count > 0)
    {
        rec_u32(&w, WORLD_CREXT_MAGIC3);
        rec_u32(&w, (uint32_t)cd->ext_count);
        rec_put(&w, cd->ext, (uint32_t)(sizeof(struct WorldCreatureExt) * cd->ext_count));
    }
    if ((w.buf == NULL) || w.err)
    {
        free(w.buf);
        return false;
    }
    const TbBool ok = pack(w.buf, w.len, out, out_len);
    free(w.buf);
    return ok;
}

/** Puts a packed record into the store (it takes z). */
static TbBool store_packed_record(int32_t cx, int32_t cy, uint8_t *z, uint32_t zlen)
{
    peek_cache_forget(cx, cy);
    struct ChunkSlot *s = table_insert(&W.store, cx, cy);
    if (s == NULL)
    {
        free(z);
        return false;
    }
    chunk_dispose(s);
    /* A frozen record may live for the whole session. Keep its packed
     * bytes without retaining the compression bound for every chunk.
     * A failed shrink leaves the original, valid allocation intact. */
    uint8_t *packed = zlen ? (uint8_t *)realloc(z, zlen) : NULL;
    s->data = (packed != NULL) ? packed : z;
    s->len = zlen;
    return true;
}

static TbBool store_chunk_record(const struct WorldChunkData *cd)
{
    peek_cache_forget(cd->cx, cd->cy);
    uint8_t *z;
    uint32_t zlen;
    if (!record_pack(cd, &z, &zlen))
        return false;
    return store_packed_record(cd->cx, cd->cy, z, zlen);
}

/** An owner in a record from before WCK6: humans were 0xF0 + player (players 1-15), keepers 3 + index. */
static uint8_t owner_from_v5(uint8_t o)
{
    if (o > WOWN_HUMAN_BASE_V5)
        return (uint8_t)(WOwn_HumanBase + (o - WOWN_HUMAN_BASE_V5));
    if ((o >= WOwn_Keeper0) && (o - WOwn_Keeper0 >= WORLD_KEEPER_CODES))
        return WOwn_Neutral;
    return o;
}

static TbBool load_chunk_record(int32_t cx, int32_t cy, struct WorldChunkData *cd)
{
    struct ChunkSlot *s = table_find(&W.store, cx, cy);
    if ((s == NULL) || (s->data == NULL))
        return false;
    uint8_t *raw;
    uint32_t raw_len;
    if (!unpack(s->data, s->len, &raw, &raw_len))
    {
        ERRORLOG("World: stored chunk (%d,%d) is damaged", (int)cx, (int)cy);
        return false;
    }
    struct RecReader r = {raw, raw_len, 0, false};
    memset(cd, 0, sizeof(*cd));
    uint32_t magic = rec_get_u32(&r);
    if ((magic != WORLD_REC_MAGIC) && (magic != WORLD_REC_MAGIC_V5) && (magic != WORLD_REC_MAGIC_V4) &&
        (magic != WORLD_REC_MAGIC_V3) && (magic != WORLD_REC_MAGIC_V2) && (magic != WORLD_REC_MAGIC_V1))
        r.bad = true;
    const TbBool player_sets = (magic == WORLD_REC_MAGIC) || (magic == WORLD_REC_MAGIC_V5);
    rec_get(&r, &cd->cx, 4);
    rec_get(&r, &cd->cy, 4);
    rec_get(&r, cd->kind, sizeof(cd->kind));
    rec_get(&r, cd->owner, sizeof(cd->owner));
    rec_get(&r, cd->health, sizeof(cd->health));
    if (magic != WORLD_REC_MAGIC_V1)
    {
        rec_get(&r, cd->texture, sizeof(cd->texture));
        rec_get(&r, cd->texture_initial, sizeof(cd->texture_initial));
    }
    uint32_t words = 0;
    if (player_sets)
    {
        words = rec_get_u32(&r);
        if ((words < 1) || (words > 64))
            r.bad = true;
        else
            rec_get_masks(&r, cd->revealed, CHUNK_STL_CELLS, words);
    } else
    if (magic == WORLD_REC_MAGIC_V4)
        rec_get_masks16(&r, cd->revealed, CHUNK_STL_CELLS);
    else
    {
        /* older records hold one flag a subtile: the local player's, PLAYER0 in a single-player run */
        uint8_t old_revealed[CHUNK_STL_CELLS];
        rec_get(&r, old_revealed, sizeof(old_revealed));
        for (int i = 0; i < CHUNK_STL_CELLS; i++)
            cd->revealed[i] = old_revealed[i] ? pmask_of(PLAYER0) : pmask_none();
    }
    uint32_t n = rec_get_u32(&r);
    if (n > WORLD_MAX_THINGS_PER_CHUNK)
        r.bad = true;
    else
        rec_get(&r, cd->things, (uint32_t)(sizeof(struct WorldThing) * n));
    if (player_sets && !r.bad)
        rec_get_masks(&r, cd->dig, WG_CHUNK_CELLS, words);
    else
    if ((magic == WORLD_REC_MAGIC_V4) || (magic == WORLD_REC_MAGIC_V3))
        rec_get_masks16(&r, cd->dig, WG_CHUNK_CELLS);
    cd->thing_count = r.bad ? 0 : (int)n;
    if (!r.bad && (r.len - r.pos >= 8) && ((rec_peek_u32(&r) == WORLD_CREXT_MAGIC) || (rec_peek_u32(&r) == WORLD_CREXT_MAGIC2) ||
        (rec_peek_u32(&r) == WORLD_CREXT_MAGIC3)))
    {
        const uint32_t version = rec_get_u32(&r);
        const uint32_t ne = rec_get_u32(&r);
        const size_t each = version == WORLD_CREXT_MAGIC ? WORLD_CREXT_V1_BYTES :
            version == WORLD_CREXT_MAGIC2 ? WORLD_CREXT_V2_BYTES : sizeof(struct WorldCreatureExt);
        if ((ne <= WORLD_MAX_THINGS_PER_CHUNK) && (r.len - r.pos >= each * ne))
        {
            if (version != WORLD_CREXT_MAGIC3)
            {
                /* Older records have no drain timer. CEX1 also predates Keepsakes. */
                for (uint32_t k = 0; k < ne; k++)
                {
                    memset(&cd->ext[k], 0, sizeof(cd->ext[k]));
                    rec_get(&r, &cd->ext[k], (uint32_t)each);
                }
            } else
                rec_get(&r, cd->ext, (uint32_t)(sizeof(struct WorldCreatureExt) * ne));
            cd->ext_count = r.bad ? 0 : (int)ne;
        } else
            WARNLOG("World: chunk (%d,%d): its creatures' moods are damaged; they are left out", (int)cx, (int)cy);
    }
    free(raw);
    if (r.bad || (cd->cx != cx) || (cd->cy != cy))
    {
        ERRORLOG("World: stored chunk (%d,%d) is damaged", (int)cx, (int)cy);
        return false;
    }
    if (magic != WORLD_REC_MAGIC)
    {
        /* an older record: its owners in today's code (it is written as WCK6 at its next freeze) */
        for (int i = 0; i < (int)sizeof(cd->owner); i++)
            cd->owner[i] = owner_from_v5(cd->owner[i]);
        for (int i = 0; i < cd->thing_count; i++)
            cd->things[i].owner = owner_from_v5(cd->things[i].owner);
    }
    return true;
}

/******************************************************************************/
/* Freezing a chunk of the window */

static TbBool thing_is_slab_object(const struct Thing *thing)
{
    if ((thing->class_id != TCls_Object) && (thing->class_id != TCls_EffectGen))
        return false;
    long p = thing->parent_idx;
    long sx = subtile_slab(thing->mappos.x.stl.num), sy = subtile_slab(thing->mappos.y.stl.num);
    if (world_paged)
    {
        /* paged slab numbers don't fit parent_idx: it holds slab_parent_key of the slab, on or next to the thing */
        if (p < 0)
            return false;
        for (long dy = -1; dy <= 1; dy++)
            for (long dx = -1; dx <= 1; dx++)
                if ((sx + dx >= 0) && (sy + dy >= 0) && (p == slab_parent_key(get_slab_number(sx + dx, sy + dy))))
                    return true;
        return false;
    }
    if ((p <= 0) || (p >= (int64_t)game.map_tiles_x * game.map_tiles_y))
        return false;
    long px = p % game.map_tiles_x, py = p / game.map_tiles_x;
    return (labs(px - sx) <= 1) && (labs(py - sy) <= 1);
}

static TbBool thing_is_frozen_kind(const struct Thing *thing)
{
    switch (thing->class_id)
    {
    case TCls_Creature:
        /* wild creatures despawn when their chunk leaves the window; one a keeper fed tonight is kept (Strays: it is
           wild until dawn, and the dawn it is next seen at makes it a stray) */
        return !world_wild_creature(thing) || world_misdeeds_stray_fed(thing) ||
            (creature_control_get_from_thing(thing)->creature_control_flags & CCFlg_AwaitingConversion);
    case TCls_Trap:
    case TCls_Door:
    case TCls_DeadCreature:
        return true;
    case TCls_Object:
        if (thing->flags & (TAF_ShObjective|TAF_Vault|TAF_Eyestalk)) return false; /* OPS, VLT1, UND1 and WRD1 */
        if (thing_is_dungeon_heart(thing))
            return true; /* a slab object, but its health is kept while the chunk is frozen */
        if (thing_is_slab_object(thing))
            return false;
        if ((thing->model == ObjMdl_RoomFlag) || object_is_mature_food(thing) || thing_is_lair_totem(thing))
            return (thing->model != ObjMdl_RoomFlag) && !thing_is_lair_totem(thing);
        return true;
    default:
        return false;
    }
}

/******************************************************************************/
/* Lairs across frozen chunks */

static int lair_wait_find(const struct Thing *creatng)
{
    for (int i = 0; i < W.lair_wait_count; i++)
        if ((W.lair_waits[i].thing_idx == creatng->index) && (W.lair_waits[i].creation_turn == creatng->creation_turn))
            return i;
    return -1;
}

static void lair_wait_drop(int i)
{
    W.lair_waits[i] = W.lair_waits[--W.lair_wait_count];
}

static void lair_wait_add(const struct Thing *creatng, MapSubtlCoord stl_x, MapSubtlCoord stl_y)
{
    if (!world_paged)
        return;
    int i = lair_wait_find(creatng);
    if (i < 0)
    {
        if (W.lair_wait_count >= WORLD_LAIR_WAITS_MAX)
            lair_wait_drop(0);
        i = W.lair_wait_count++;
    }
    W.lair_waits[i].thing_idx = creatng->index;
    W.lair_waits[i].creation_turn = creatng->creation_turn;
    W.lair_waits[i].stl_x = stl_x;
    W.lair_waits[i].stl_y = stl_y;
}

/** Gives a creature its lair back at a subtile: 1 done, 0 not possible any more, -1 the ground isn't loaded yet. */
static int lair_try_attach(struct Thing *creatng, MapSubtlCoord stl_x, MapSubtlCoord stl_y)
{
    if (world_paged)
    {
        if ((stl_x < 0) || (stl_y < 0) || (wp_page_of_subtile(stl_x, stl_y) == NULL))
            return -1;
    }
    else if ((stl_x < 0) || (stl_y < 0) || (stl_x >= game.map_subtiles_x) || (stl_y >= game.map_subtiles_y))
        return 0;
    struct CreatureControl *cctrl = creature_control_get_from_thing(creatng);
    if (creature_control_invalid(cctrl) || (cctrl->lairtng_idx > 0))
        return 0;
    struct Room *room = subtile_room_get(stl_x, stl_y);
    if (room_is_invalid(room) || (room->owner != creatng->owner) || !room_role_matches(room->kind, RoRoF_LairStorage))
        return 0;
    if (!thing_is_invalid(find_lair_totem_at(stl_x, stl_y)))
        return 0;
    if (!room_has_enough_free_capacity_for_creature_job(room, creatng, Job_TAKE_SLEEP))
        return 0;
    struct Coord3d pos;
    pos.x.val = subtile_coord_center(stl_x);
    pos.y.val = subtile_coord_center(stl_y);
    pos.z.val = 0;
    return creature_place_lair_totem(creatng, room, &pos) ? 1 : 0;
}

/** After chunks load: the creatures waiting for a lair on them get it. */
static void lair_waits_process(void)
{
    for (int i = 0; i < W.lair_wait_count; )
    {
        const struct WorldLairWait *lw = &W.lair_waits[i];
        struct Thing *creatng = thing_get(lw->thing_idx);
        int res = 0;
        if (thing_exists(creatng) && (creatng->class_id == TCls_Creature) && (creatng->creation_turn == lw->creation_turn))
            res = lair_try_attach(creatng, lw->stl_x, lw->stl_y);
        if (res > 0)
            SYNCLOG("World: %s index %d: lair at (%d,%d) back", thing_model_name(creatng), (int)creatng->index,
                (int)lw->stl_x, (int)lw->stl_y);
        if (res < 0)
            i++;
        else
            lair_wait_drop(i);
    }
}

static void freeze_thing(const struct Thing *thing, MapSubtlCoord stl_x0, MapSubtlCoord stl_y0, struct WorldChunkData *cd)
{
    if (cd->thing_count >= WORLD_MAX_THINGS_PER_CHUNK)
        return;
    struct WorldThing *th = &cd->things[cd->thing_count];
    memset(th, 0, sizeof(*th));
    th->oclass = thing->class_id;
    th->model = thing->model;
    th->owner = owner_to_world(thing->owner);
    th->x = thing->mappos.x.val - stl_x0 * COORD_PER_STL;
    th->y = thing->mappos.y.val - stl_y0 * COORD_PER_STL;
    th->z = thing->mappos.z.val;
    th->health = thing->health;
    switch (thing->class_id)
    {
    case TCls_Creature:
    {
        struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        if (!creature_control_invalid(cctrl))
        {
            th->level = (uint8_t)(cctrl->exp_level + 1);
            th->exp_points = (uint32_t)cctrl->exp_points;
            if ((thing->flags & TAF_WaterAmbush) && creature_is_submerged(thing))
                th->flags |= WTF_WaterAmbush;
            if (world_ritual_avatar(thing))
                th->flags |= WTF_RitualHealth;
            if (world_setpiece_is_boss(thing) || world_lion_knight(thing))
                th->flags |= WTF_SetpieceBoss;
            th->extra = undead_keeper(thing->owner) ? undead_post(thing) : cctrl->party.original_objective; /* day-raid heroes: CHeroTsk_AttackEnemies */
            if ((thing->owner == PLAYER_GOOD) && (th->extra > 0) && (cctrl->party.target_plyr_idx > PLAYER0) &&
                (cctrl->party.target_plyr_idx < PLAYERS_COUNT))
                th->extra |= (uint16_t)((cctrl->party.target_plyr_idx + 1) << 8); /* raid target other than PLAYER0 */
            memcpy(th->name, cctrl->creature_name, sizeof(th->name));
            th->name[sizeof(th->name) - 1] = 0;
            /* its mood, hunger, wages and kills */
            if (cd->ext_count < WORLD_MAX_THINGS_PER_CHUNK)
            {
                struct WorldCreatureExt *e = &cd->ext[cd->ext_count++];
                memset(e, 0, sizeof(*e));
                e->ordinal = (uint16_t)cd->thing_count;
                e->hunger_amount = cctrl->hunger_amount;
                e->hunger_loss = cctrl->hunger_loss;
                e->hunger_level = cctrl->hunger_level;
                for (int k = 0; k < 5; k++)
                    e->annoyance_level[k] = cctrl->annoyance_level[k];
                e->paydays_owed = cctrl->paydays_owed;
                e->paydays_advanced = cctrl->paydays_advanced;
                e->mood_flags = cctrl->mood_flags;
                e->joining_age = cctrl->joining_age;
                e->kills_num = cctrl->kills_num;
                e->kills_num_allied = cctrl->kills_num_allied;
                e->kills_num_enemy = cctrl->kills_num_enemy;
                e->blood_type = cctrl->blood_type;
                e->drain_until = cctrl->drain_until;
                {
                    const uint16_t md = world_misdeeds_freeze(thing); /* Misdeeds: its record's number */
                    e->spare[0] = (uint8_t)(md & 0xFF);
                    e->spare[1] = (uint8_t)(md >> 8);
                }
                e->spare[2] = world_siege_role_freeze(thing); /* a Siege hero's role (2026-12-09; 0: none) */
                e->keepsakes = world_keepsake_freeze(thing); /* the Keepsakes it wears (2026-12-15; 0: none) */
            }
            if (creature_is_kept_in_prison(thing))
                th->flags |= WTF_Prisoner;
            else if (creature_is_being_tortured(thing))
            {
                th->flags |= WTF_Tortured;
                if (cctrl->creature_control_flags & CCFlg_AwaitingConversion)
                    th->flags |= WTF_AwaitingConversion;
            }
        }
        th->gold = (uint32_t)thing->creature.gold_carried;
        th->z = -1;
        /* its lair (standing, or waiting for its ground to load), relative to the chunk */
        MapSubtlCoord lx = 0, ly = 0;
        TbBool has_lair = false;
        if (!creature_control_invalid(cctrl) && (cctrl->lairtng_idx > 0))
        {
            const struct Thing *lairtng = thing_get(cctrl->lairtng_idx);
            if (thing_exists(lairtng))
            {
                lx = lairtng->mappos.x.stl.num;
                ly = lairtng->mappos.y.stl.num;
                has_lair = true;
            }
        }
        const int wait = lair_wait_find(thing);
        if (wait >= 0)
        {
            if (!has_lair)
            {
                lx = W.lair_waits[wait].stl_x;
                ly = W.lair_waits[wait].stl_y;
                has_lair = true;
            }
            lair_wait_drop(wait);
        }
        const int32_t ox = lx - stl_x0, oy = ly - stl_y0;
        if (has_lair && (ox >= -32768) && (ox <= 32767) && (oy >= -32768) && (oy <= 32767))
        {
            th->flags |= WTF_Lair;
            th->z = (int32_t)(((uint32_t)(uint16_t)(int16_t)oy << 16) | (uint32_t)(uint16_t)(int16_t)ox);
        }
        break;
    }
    case TCls_Object:
        if (object_is_gold_pile(thing) || thing_is_gold_hoard(thing))
            th->gold = (uint32_t)thing->valuable.gold_stored;
        if (object_is_hero_gate(thing))
            th->extra = thing->hero_gate.number;
        else if (world_keepsake_tag(thing)) th->extra = world_keepsake_tag(thing);
        else if (thing_is_special_box(thing)) /* custom boxes' kind; Library-fused boxes' upgrades; a book's circle */
            th->extra = (uint16_t)(thing->custom_box.box_kind | ((uint16_t)thing->custom_box.box_circle << 8));
        const PlayerNumber recipient = world_reward_owner(thing);
        if (recipient != PLAYER_NONE)
        {
            th->flags |= WTF_Reward;
            th->owner = owner_to_world(recipient);
        }
        break;
    case TCls_Door:
        if (thing->door.is_locked)
            th->flags |= WTF_Locked;
        break;
    case TCls_Trap:
        th->extra = (uint16_t)thing->trap.num_shots;
        if (thing->trap.revealed)
            th->flags |= WTF_Revealed;
        break;
    case TCls_DeadCreature:
        th->level = (uint8_t)(thing->corpse.exp_level + 1);
        if (thing->corpse.laid_to_rest)
            th->flags |= WTF_LaidToRest;
        th->z = -1;
        break;
    default:
        break;
    }
    cd->thing_count++;
}

/** Removes a thing from the map without any of the effects of dying or being sold. */
static void remove_thing_quietly(struct Thing *thing)
{
    if (thing->class_id == TCls_Creature)
    {
        thing->creature.gold_carried = 0;
        unsigned char mode = game.mode_flags;
        game.mode_flags &= ~WORLD_MFLG_DEADBACKTOPOOL;
        kill_creature(thing, INVALID_THING, -1, CrDed_NoEffects | CrDed_NotReallyDying);
        game.mode_flags = mode;
        return;
    }
    if (thing->class_id == TCls_Object && thing_is_dungeon_heart(thing))
    {
        delete_thing_structure(thing, 0);
        return;
    }
    if (thing->class_id == TCls_Object && thing_is_gold_hoard(thing))
    {
        struct Room *room = get_room_thing_is_on(thing);
        if (!room_is_invalid(room) && (thing->valuable.gold_stored > 0))
        {
            remove_gold_from_hoarde(thing, room, thing->valuable.gold_stored);
            return;
        }
    }
    if (thing->class_id == TCls_Object && thing_is_lair_totem(thing))
    {
        struct Thing *crtng = thing_get(thing->lair.belongs_to);
        if (thing_exists(crtng) && (crtng->class_id == TCls_Creature))
        {
            remove_creature_lair(crtng);
            return;
        }
    }
    delete_thing_structure(thing, 0);
}

/* Re-placing a slab deletes the dungeon heart attached to it (sets its health to 0) and places a new one. The slabs
 * round a chunk that loads are re-placed (walls and columns meet the new ground), and deleting a freezing chunk's
 * room slabs re-places the room slabs next to them; a keeper's heart room can straddle a chunk border. A heart on
 * those slabs is detached while that happens, and a heart placed meanwhile on its slab is removed. */
struct HeartGuard {
    struct Thing *heart;
    long parent_idx;
};
#define HEART_GUARDS_MAX 16

/** Detaches the hearts standing on slabs of the box [x1,x2]x[y1,y2] outside [ex1,ex2]x[ey1,ey2]. */
static int guard_hearts(MapSlabCoord x1, MapSlabCoord y1, MapSlabCoord x2, MapSlabCoord y2, MapSlabCoord ex1,
    MapSlabCoord ey1, MapSlabCoord ex2, MapSlabCoord ey2, struct HeartGuard *guards)
{
    int n = 0;
    for (MapSlabCoord y = max(y1, 0); y <= y2; y++)
    {
        for (MapSlabCoord x = max(x1, 0); x <= x2; x++)
        {
            if ((x >= ex1) && (x <= ex2) && (y >= ey1) && (y <= ey2))
                continue;
            for (int k = 0; k < STL_PER_SLB * STL_PER_SLB; k++)
            {
                struct Map *mapblk = get_map_block_at(x * STL_PER_SLB + k % STL_PER_SLB, y * STL_PER_SLB + k / STL_PER_SLB);
                if (map_block_invalid(mapblk))
                    continue;
                unsigned long guard_steps = 0;
                for (struct Thing *thing = thing_get(get_mapwho_thing_index(mapblk)); !thing_is_invalid(thing);
                     thing = thing_get(thing->next_on_mapblk))
                {
                    if (++guard_steps > THINGS_COUNT)
                        break;
                    if ((thing->class_id != TCls_Object) || !thing_is_dungeon_heart(thing) || (thing->parent_idx < 0) ||
                        (n >= HEART_GUARDS_MAX))
                        continue;
                    guards[n].heart = thing;
                    guards[n].parent_idx = thing->parent_idx;
                    thing->parent_idx = -1;
                    n++;
                }
            }
        }
    }
    return n;
}

static struct Thing *find_heart_near(MapSubtlCoord stl_x, MapSubtlCoord stl_y, const struct Thing *except);

static void unguard_hearts(const struct HeartGuard *guards, int n)
{
    for (int i = 0; i < n; i++)
    {
        struct Thing *heart = guards[i].heart;
        heart->parent_idx = guards[i].parent_idx;
        for (int tries = 0; tries < 4; tries++)
        {
            struct Thing *copy = find_heart_near(heart->mappos.x.stl.num, heart->mappos.y.stl.num, heart);
            if (!thing_exists(copy) || (copy->owner != heart->owner))
                break;
            struct Dungeon *dungeon = get_players_num_dungeon(copy->owner);
            if (!dungeon_invalid(dungeon))
            {
                if (dungeon->backup_heart_idx == copy->index)
                    dungeon->backup_heart_idx = 0;
                if (dungeon->dnheart_idx == copy->index)
                    dungeon->dnheart_idx = heart->index;
            }
            SYNCLOG("World: kept the heart of player %d (index %d) through a chunk border, removed its copy %d",
                (int)heart->owner, (int)heart->index, (int)copy->index);
            delete_thing_structure(copy, 0);
        }
    }
}

static TbBool cm_trace_on(void);

/** Freezes a chunk of the window into the store; false when its record couldn't be stored (chunk_buf still holds it). */
static TbBool freeze_window_chunk(int lcx, int lcy)
{
    struct WorldChunkData *cd = &chunk_buf;
    memset(cd, 0, sizeof(*cd));
    cd->cx = W.origin_cx + lcx;
    cd->cy = W.origin_cy + lcy;
    const MapSlabCoord sx0 = window_chunk_slab(lcx), sy0 = window_chunk_slab(lcy);
    const MapSubtlCoord stl_x0 = sx0 * STL_PER_SLB, stl_y0 = sy0 * STL_PER_SLB;
    const int64_t fq0 = cm_trace_on() ? get_time_tick_ns() : 0;
    KFX_C_ZONE_BEGIN(z_frz_map, "Freeze: record the map");
    /* slabs */
    for (int ly = 0; ly < WG_CHUNK; ly++)
    {
        for (int lx = 0; lx < WG_CHUNK; lx++)
        {
            struct SlabMap *slb = get_slabmap_block(sx0 + lx, sy0 + ly);
            int i = ly * WG_CHUNK + lx;
            SlabKind kind = slb->kind;
            if (slab_kind_is_door(kind))
                kind = SlbT_CLAIMED; /* the door thing is stored, and placed again over claimed ground */
            cd->kind[i] = (uint8_t)kind;
            cd->owner[i] = owner_to_world(slabmap_owner(slb));
            cd->health[i] = (uint16_t)max(0, min(65535, (long)slb->health));
            SlabCodedCoords slb_num = get_slab_number(sx0 + lx, sy0 + ly);
            cd->texture[i] = (*slab_ext_ptr(slb_num));
            cd->texture_initial[i] = (*slab_ext_initial_ptr(slb_num));
        }
    }
    /* The same slab-centre keys as find_from_task_list, one walk per keeper. Duplicate
       entries set the same bit. A hole or an off-centre entry cannot match a centre. */
    static int check_orders = -1;
    if (check_orders < 0)
        check_orders = getenv("KFX_PERF_CHECK") != NULL;
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
    {
        if (!player_is_keeper(p))
            continue;
        const struct Dungeon *dungeon = get_dungeon(p);
        const long imax = min((long)dungeon->highest_task_number, (long)MAPTASKS_COUNT);
        for (long j = 0; j < imax; j++)
        {
            const SubtlCodedCoords c = dungeon->task_list[j].coords;
            const MapSlabCoord x = subtile_slab(stl_num_decode_x(c)), y = subtile_slab(stl_num_decode_y(c));
            if (x >= sx0 && x < sx0 + WG_CHUNK && y >= sy0 && y < sy0 + WG_CHUNK &&
                c == get_subtile_number_at_slab_center(x, y))
                pmask_add(&cd->dig[(y - sy0) * WG_CHUNK + x - sx0], p);
        }
        if (check_orders)
        {
            for (int i = 0; i < WG_CHUNK * WG_CHUNK; i++)
            {
                const SubtlCodedCoords c = get_subtile_number_at_slab_center(sx0 + i % WG_CHUNK, sy0 + i / WG_CHUNK);
                if (!!pmask_has(cd->dig[i], p) != (find_from_task_list(p, c) != -1))
                    ERRORLOG("Freeze dig order mismatch for player %d slab %d", (int)p, i);
            }
        }
    }
    /* revealed flags and the map memory */
    const struct WorldPage *page = world_paged ? wp_page_of_subtile(stl_x0, stl_y0) : NULL;
    TbBool any_revealed = false;
    uint16_t *codes = (uint16_t *)calloc(CHUNK_STL_CELLS, sizeof(uint16_t));
    for (int y = 0; y < CHUNK_STL; y++)
    {
        for (int x = 0; x < CHUNK_STL; x++)
        {
            int i = y * CHUNK_STL + x;
            cd->revealed[i] = page ? wp_visibility(page, i) : map_visibility(get_map_block_at(stl_x0 + x, stl_y0 + y));
            if (codes != NULL)
            {
                codes[y * CHUNK_STL + x] = panel_remember_code(panel_map_code_at(stl_x0 + x, stl_y0 + y));
                if (codes[y * CHUNK_STL + x] != 0)
                    any_revealed = true;
            }
        }
    }
    const TbBool apart = chunk_apart(cd->cx, cd->cy); /* the world apart: not remembered on the map, not stored */
    if (codes != NULL)
    {
        if (any_revealed && !apart)
        {
            struct ChunkSlot *s = table_insert(&W.memory, cd->cx, cd->cy);
            world_memory_gen++;
            if (s != NULL)
            {
                free(s->data);
                s->data = (uint8_t *)codes;
                s->len = CHUNK_STL_CELLS * sizeof(uint16_t);
                codes = NULL;
            }
        }
        free(codes);
    }
    KFX_C_ZONE_END(z_frz_map);
    const int64_t fq1 = fq0 ? get_time_tick_ns() : 0;
    KFX_C_ZONE_BEGIN(z_frz_things, "Freeze: record the things");
    /* things: everything standing in the chunk, except what is held in a hand. Hearts and creatures first (audit
       2026-11-21): a record holds WORLD_MAX_THINGS_PER_CHUNK things and the rest were lost without a word, a Heart too
       when its index came late (its keeper then never needed one again) */
    /* Recording preserves positions and slot membership. Select once in index order,
       then keep the three priority passes. Room deletion below still needs fresh scans. */
    static ThingIndex local_things[THINGS_COUNT];
    int local_count = 0;
    long dropped = 0;
    for (long i = 1; i < THINGS_COUNT; i++)
    {
        struct Thing *thing = thing_get(i);
        if (!thing_exists(thing) || thing_is_picked_up(thing))
            continue;
        MapSubtlCoord tx = thing->mappos.x.stl.num, ty = thing->mappos.y.stl.num;
        if ((tx < stl_x0) || (tx >= stl_x0 + CHUNK_STL) || (ty < stl_y0) || (ty >= stl_y0 + CHUNK_STL))
            continue;
        local_things[local_count++] = (ThingIndex)i;
    }
    for (int pass = 0; pass < 3; pass++)
    for (int j = 0; j < local_count; j++)
    {
        struct Thing *thing = thing_get(local_things[j]);
        const MapSubtlCoord tx = thing->mappos.x.stl.num, ty = thing->mappos.y.stl.num;
        const int rank = thing_is_dungeon_heart(thing) ? 0 : (thing->class_id == TCls_Creature) ? 1 : 2;
        if (rank != pass)
            continue;
        if (thing_is_frozen_kind(thing) && (cd->thing_count >= WORLD_MAX_THINGS_PER_CHUNK))
            dropped++;
        if ((thing->class_id == TCls_Object) && thing_is_lair_totem(thing))
        {
            /* a creature that isn't frozen with this chunk gets this lair back when the chunk loads again */
            struct Thing *crtng = thing_get(thing->lair.belongs_to);
            if (thing_exists(crtng) && (crtng->class_id == TCls_Creature) && (thing_is_picked_up(crtng) ||
                (crtng->mappos.x.stl.num < stl_x0) || (crtng->mappos.x.stl.num >= stl_x0 + CHUNK_STL) ||
                (crtng->mappos.y.stl.num < stl_y0) || (crtng->mappos.y.stl.num >= stl_y0 + CHUNK_STL)))
                lair_wait_add(crtng, tx, ty);
        }
        if (thing_is_frozen_kind(thing))
        {
            freeze_thing(thing, stl_x0, stl_y0, cd);
            if (thing_is_dungeon_heart(thing))
            {
                /* while its heart is frozen, a player doesn't need one */
                game.conf.rules[thing->owner].gameplay.heart_required = 0;
                if (world_player_is_human(thing->owner))
                    pmask_add(&W.player_heart_frozen, thing->owner);
                for (int k = 0; k < W.keeper_count; k++)
                    if (W.keepers[k].slot == thing->owner)
                        W.keepers[k].heart_frozen = 1;
            }
        }
    }
    if (dropped > 0)
        WARNLOG("World: chunk (%d,%d) holds more things than a record keeps (%d): %ld were not kept", (int)cd->cx, (int)cd->cy,
            (int)WORLD_MAX_THINGS_PER_CHUNK, dropped);
    KFX_C_ZONE_END(z_frz_things);
    const int64_t fq2 = fq0 ? get_time_tick_ns() : 0;
    KFX_C_ZONE_BEGIN(z_frz_books, "Freeze: books and crates");
    /* spellbooks and workshop crates in the chunk's rooms: off the map now, out of their owners' totals (the thaw
       assimilates them again). Deleting the room slabs would move them onto room slabs outside the chunk, where they
       would stay while the frozen record also holds them. */
    for (long i = 1; i < THINGS_COUNT; i++)
    {
        struct Thing *thing = thing_get(i);
        if (!thing_exists(thing) || (thing->class_id != TCls_Object) || thing_is_picked_up(thing) ||
            thing_is_dragged_or_pulled(thing) || (!thing_is_spellbook(thing) && !thing_is_workshop_crate(thing)))
            continue;
        MapSubtlCoord tx = thing->mappos.x.stl.num, ty = thing->mappos.y.stl.num;
        if ((tx < stl_x0) || (tx >= stl_x0 + CHUNK_STL) || (ty < stl_y0) || (ty >= stl_y0 + CHUNK_STL))
            continue;
        struct Room *room = get_room_thing_is_on(thing);
        if (!room_is_invalid(room) && (thing->owner == room->owner) && !is_neutral_thing(thing))
        {
            if (thing_is_spellbook(thing) && room_role_matches(room->kind, RoRoF_PowersStorage))
            {
                remove_power_from_player(book_thing_to_power_kind(thing), thing->owner);
            } else
            if (thing_is_workshop_crate(thing) && room_role_matches(room->kind, RoRoF_CratesStorage))
            {
                const ThingClass tngclass = crate_thing_to_workshop_item_class(thing);
                const ThingModel tngmodel = crate_thing_to_workshop_item_model(thing);
                if (remove_workshop_item_from_amount_stored(thing->owner, tngclass, tngmodel, WrkCrtF_NoOffmap) > WrkCrtS_None)
                    remove_workshop_item_from_amount_placeable(thing->owner, tngclass, tngmodel);
            }
        }
        delete_thing_structure(thing, 0);
    }
    KFX_C_ZONE_END(z_frz_books);
    const int64_t fq3 = fq0 ? get_time_tick_ns() : 0;
    KFX_C_ZONE_BEGIN(z_frz_rooms, "Freeze: delete the rooms");
    /* rooms first: the engine takes their contents (treasury gold, books, boxes) out of their owners' totals; the
       room slabs next to the chunk are re-placed meanwhile, so a heart there is guarded */
    struct HeartGuard guards[HEART_GUARDS_MAX];
    const int nguards = guard_hearts(sx0 - 1, sy0 - 1, sx0 + WG_CHUNK, sy0 + WG_CHUNK, sx0, sy0, sx0 + WG_CHUNK - 1,
        sy0 + WG_CHUNK - 1, guards);
    TbBool batch = false;
    for (int ly = 0; ly < WG_CHUNK; ly++)
    {
        for (int lx = 0; lx < WG_CHUNK; lx++)
        {
            struct SlabMap *slb = get_slabmap_block(sx0 + lx, sy0 + ly);
            if (slb->room_index > 0) {
                if (!batch && world_paged) {
                    light_begin_slab_batch();
                    batch = true;
                }
                delete_room_slab(sx0 + lx, sy0 + ly, 0);
            }
        }
    }
    if (batch) light_end_slab_batch();
    unguard_hearts(guards, nguards);
    KFX_C_ZONE_END(z_frz_rooms);
    const int64_t fq4 = fq0 ? get_time_tick_ns() : 0;
    KFX_C_ZONE_BEGIN(z_frz_remove, "Freeze: remove the things");
    for (long i = 1; i < THINGS_COUNT; i++)
    {
        struct Thing *thing = thing_get(i);
        if (!thing_exists(thing) || thing_is_picked_up(thing))
            continue;
        MapSubtlCoord tx = thing->mappos.x.stl.num, ty = thing->mappos.y.stl.num;
        if ((tx < stl_x0) || (tx >= stl_x0 + CHUNK_STL) || (ty < stl_y0) || (ty >= stl_y0 + CHUNK_STL))
            continue;
        if (thing_is_slab_object(thing))
            continue; /* goes with its slab */
        remove_thing_quietly(thing);
    }
    KFX_C_ZONE_END(z_frz_remove);
    const int64_t fq5 = fq0 ? get_time_tick_ns() : 0;
    KFX_C_ZONE_BEGIN(z_frz_store, "Freeze: store the record");
    const TbBool record_stored = apart ? true : store_chunk_record(cd);
    KFX_C_ZONE_END(z_frz_store);
    const int64_t fq6 = fq0 ? get_time_tick_ns() : 0;
    if (fq0 && fq6 - fq0 >= 1000000)
        SYNCLOG("Freeze us %ld %ld map %ld things %ld books %ld rooms %ld remove %ld store %ld",
            (long)cd->cx, (long)cd->cy, (long)((fq1-fq0)/1000), (long)((fq2-fq1)/1000), (long)((fq3-fq2)/1000),
            (long)((fq4-fq3)/1000), (long)((fq5-fq4)/1000), (long)((fq6-fq5)/1000));
    if (!record_stored)
    {
        ERRORLOG("World: chunk (%d,%d) could not be stored", (int)cd->cx, (int)cd->cy);
        return false;
    }
    return true;
}

/** Every keeper's dig orders on a band of slabs. Unlike all_players_untag_blocks_for_digging_in_area this also takes
 *  orders on slabs the player hasn't explored: left in the task list, the shift would clamp them onto the window's
 *  edge, and imps would dig there. Slab by slab from one walk of each keeper's task list (2026-11-09: slab by
 *  slab, 256 slabs a chunk times every keeper's list, was 1.8 ms a chunk). Each keeper's orders go in the band's row
 *  order, as slab by slab; one keeper's untagging doesn't touch another's list. */
static void untag_band_for_all_keepers(MapSlabCoord x1, MapSlabCoord y1, MapSlabCoord x2, MapSlabCoord y2)
{
    static int32_t keys[MAPTASKS_COUNT];
    const int32_t w = x2 - x1 + 1;
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
    {
        if (!player_is_keeper(p))
            continue;
        const struct Dungeon *dungeon = get_dungeon(p);
        const long imax = min((long)dungeon->highest_task_number, (long)MAPTASKS_COUNT);
        int n = 0;
        for (long i = 0; i < imax; i++)
        {
            const SubtlCodedCoords c = dungeon->task_list[i].coords;
            const MapSlabCoord bx = subtile_slab(stl_num_decode_x(c)), by = subtile_slab(stl_num_decode_y(c));
            if ((bx < x1) || (bx > x2) || (by < y1) || (by > y2) || (c != get_subtile_number_at_slab_center(bx, by)))
                continue;
            const int32_t key = (by - y1) * w + (bx - x1);
            int at = n++;
            while ((at > 0) && (keys[at - 1] > key))
            {
                keys[at] = keys[at - 1];
                at--;
            }
            keys[at] = key;
        }
        for (int k = 0; k < n; k++)
        {
            if ((k > 0) && (keys[k] == keys[k - 1]))
                continue;
            const MapSlabCoord x = x1 + keys[k] % w, y = y1 + keys[k] / w;
            untag_blocks_for_digging_in_area(slab_subtile(x, 0), slab_subtile(y, 0), p);
        }
    }
}

/** Takes the room slabs and dig tags of a band of slabs out of the game, and releases their columns. */
static void clear_band(MapSlabCoord x1, MapSlabCoord y1, MapSlabCoord x2, MapSlabCoord y2)
{
    x1 = max(x1, 0); y1 = max(y1, 0);
    x2 = min(x2, game.map_tiles_x - 1); y2 = min(y2, game.map_tiles_y - 1);
    if ((x2 < x1) || (y2 < y1))
        return;
    if (world_paged) light_begin_slab_batch();
    KFX_C_ZONE_BEGIN(z_clr_slabs, "Clear: rooms, dig tags, lights");
    for (MapSlabCoord y = y1; y <= y2; y++)
    {
        for (MapSlabCoord x = x1; x <= x2; x++)
        {
            struct SlabMap *slb = get_slabmap_block(x, y);
            if (slabmap_block_invalid(slb))
                continue;
            if (slb->room_index > 0)
                delete_room_slab(x, y, 0);
            delete_attached_lights_on_slab(x, y);
        }
    }
    if (world_paged) light_end_slab_batch();
    untag_band_for_all_keepers(x1, y1, x2, y2);
    KFX_C_ZONE_END(z_clr_slabs);
    KFX_C_ZONE_BEGIN(z_clr_things, "Clear: things left");
    /* slab objects and lights left on those slabs */
    for (long i = 1; i < THINGS_COUNT; i++)
    {
        struct Thing *thing = thing_get(i);
        if (!thing_exists(thing) || thing_is_picked_up(thing))
            continue;
        MapSlabCoord sx = subtile_slab(thing->mappos.x.stl.num), sy = subtile_slab(thing->mappos.y.stl.num);
        if ((sx >= x1) && (sx <= x2) && (sy >= y1) && (sy <= y2))
            remove_thing_quietly(thing);
    }
    KFX_C_ZONE_END(z_clr_things);
    KFX_C_ZONE_BEGIN(z_clr_map, "Clear: map elements");
    for (MapSubtlCoord y = y1 * STL_PER_SLB; y < (y2 + 1) * STL_PER_SLB; y++)
        for (MapSubtlCoord x = x1 * STL_PER_SLB; x < (x2 + 1) * STL_PER_SLB; x++)
            remove_block_from_map_element(x, y);
    KFX_C_ZONE_END(z_clr_map);
}

/******************************************************************************/
/* Filling chunks into the window */

/** A dungeon heart other than `except` within a subtile of (stl_x, stl_y). */
static struct Thing *find_heart_near(MapSubtlCoord stl_x, MapSubtlCoord stl_y, const struct Thing *except)
{
    /* the lowest-index heart within a subtile, as the scan below finds it, from the list of hearts (a scan of every
       thing slot ran once per heart, per pass; audit 2026-11-09) */
    static ThingIndex hearts[512];
    const int nh = dungeon_hearts_by_index(hearts, 512);
    if (nh >= 0)
    {
        for (int h = 0; h < nh; h++)
        {
            struct Thing *thing = thing_get(hearts[h]);
            if (!thing_exists(thing) || (thing == except) || (thing->class_id != TCls_Object) || !thing_is_dungeon_heart(thing))
                continue;
            if ((abs(thing->mappos.x.stl.num - stl_x) <= 1) && (abs(thing->mappos.y.stl.num - stl_y) <= 1))
                return thing;
        }
        return INVALID_THING;
    }
    for (long i = 1; i < THINGS_COUNT; i++)
    {
        struct Thing *thing = thing_get(i);
        if (!thing_exists(thing) || (thing == except) || (thing->class_id != TCls_Object) || !thing_is_dungeon_heart(thing))
            continue;
        if ((abs(thing->mappos.x.stl.num - stl_x) <= 1) && (abs(thing->mappos.y.stl.num - stl_y) <= 1))
            return thing;
    }
    return INVALID_THING;
}

/* Old saves and unloaded chunks contain ordinary Avatar HP. Preserve the
 * fraction remaining, including across repeated loads of an injured summon. */
static void restore_ritual_health(struct Thing *thing, TbBool already_scaled)
{
    if (!world_ritual_avatar(thing))
        return;
    struct CreatureControl *ctrl = creature_control_get_from_thing(thing);
    const HitPoints old = ctrl->max_health;
    const HitPoints cap = calculate_correct_creature_max_health(thing);
    ctrl->max_health = cap;
    if (thing->health <= 0 || old == cap)
        return;
    if (!already_scaled && old > 0)
    {
        const int64_t scaled = ((int64_t)thing->health * cap + old/2) / old;
        thing->health = (HitPoints)max(1, min(scaled, cap));
        SYNCLOG("World: ritual Avatar %d adjusted to %d/%d HP (previous maximum %d)",
            (int)thing->index, (int)thing->health, (int)cap, (int)old);
    }
    else if (thing->health > cap)
        thing->health = cap;
}

static void place_world_thing(const struct WorldThing *th, const struct WorldCreatureExt *ext, MapSubtlCoord stl_x0,
    MapSubtlCoord stl_y0)
{
    struct Coord3d pos;
    pos.x.val = stl_x0 * COORD_PER_STL + th->x;
    pos.y.val = stl_y0 * COORD_PER_STL + th->y;
    pos.z.val = 0;
    if ((pos.x.stl.num < stl_x0) || (pos.x.stl.num >= stl_x0 + CHUNK_STL) ||
        (pos.y.stl.num < stl_y0) || (pos.y.stl.num >= stl_y0 + CHUNK_STL))
        return;
    pos.z.val = get_floor_height_at(&pos);
    if ((th->z > 0) && (th->oclass != TCls_Creature))
        pos.z.val = max(pos.z.val, th->z);
    PlayerNumber owner = owner_to_engine(th->owner);
    struct Thing *thing = INVALID_THING;
    switch (th->oclass)
    {
    case TCls_Creature:
    {
        thing = create_creature(&pos, th->model, owner);
        if (thing_is_invalid(thing))
            return;
        if ((th->extra & UD_POST) && th->owner >= WOwn_Keeper0 && th->owner < WOwn_HumanBase)
            undead_post_set(thing, th->extra);
        init_creature_level(thing, (th->level > 0) ? th->level - 1 : 0);
        /* Fresh garrison only. A frozen creature keeps its own set, including empty slots. */
        if (ext == NULL && th->health < 0 && th->level > 0 &&
            (th->owner == WOwn_Heroes || (th->owner >= WOwn_Keeper0 && th->owner < WOwn_HumanBase)))
            world_keepsake_equip_enemy(thing, 0);
        struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        if (!creature_control_invalid(cctrl) && (th->name[0] != 0))
        {
            memcpy(cctrl->creature_name, th->name, sizeof(cctrl->creature_name));
            cctrl->creature_name[sizeof(cctrl->creature_name) - 1] = 0;
        }
        if (!creature_control_invalid(cctrl))
            cctrl->exp_points = th->exp_points;
        if (!creature_control_invalid(cctrl) && owner==game.neutral_player_num && (th->extra==SH_FREED || (th->extra>=SH_LEAVE && th->extra<=SH_LEAVE+48)))
            cctrl->party.original_objective=th->extra;
        if (!creature_control_invalid(cctrl) && (th->extra > 0) && (owner == PLAYER_GOOD))
        {
            cctrl->party.original_objective = (unsigned char)(th->extra & 0xFF);
            cctrl->party.objective = (W.gen_version>=WG_STRONGHOLDS_VERSION &&
                world_stronghold_guard(th->extra & 0xFF)) ? CHeroTsk_DefendRooms : (unsigned char)(th->extra & 0xFF);
            cctrl->party.target_plyr_idx = (th->extra >> 8) ? (PlayerNumber)((th->extra >> 8) - 1) : PLAYER0;
        }
        /* Restore Health Gems before clamping a returning veteran to its maximum. */
        if (ext && ext->keepsakes && !creature_control_invalid(cctrl))
            world_keepsake_thaw(thing, ext->keepsakes);
        if (th->health > 0)
            thing->health = th->health;
        if (owner==PLAYER_GOOD && (th->extra & 0xff)>=SH_LION_KNIGHT)
            world_lion_restore(thing);
        if ((th->extra & 0xff) == SH_AVATAR)
            restore_ritual_health(thing, (th->flags & WTF_RitualHealth) != 0);
        /* (a creature past level 10 stored before the level curve, 2026-12-14, had more health than it has now) */
        if (!(th->flags & WTF_SetpieceBoss) && !creature_control_invalid(cctrl) &&
            (cctrl->exp_level >= CREATURE_MAX_LEVEL) && (thing->health > cctrl->max_health))
            thing->health = cctrl->max_health;
        thing->creature.gold_carried = th->gold;
        if ((ext != NULL) && !creature_control_invalid(cctrl))
        {
            if (!undead_keeper(thing->owner))
            {
                cctrl->hunger_amount = ext->hunger_amount;
                cctrl->hunger_loss = ext->hunger_loss;
                cctrl->hunger_level = ext->hunger_level;
                cctrl->paydays_owed = ext->paydays_owed;
                cctrl->paydays_advanced = ext->paydays_advanced;
            }
            for (int k = 0; k < 5; k++)
                cctrl->annoyance_level[k] = ext->annoyance_level[k];
            cctrl->mood_flags = ext->mood_flags;
            cctrl->joining_age = ext->joining_age;
            cctrl->kills_num = ext->kills_num;
            cctrl->kills_num_allied = ext->kills_num_allied;
            cctrl->kills_num_enemy = ext->kills_num_enemy;
            cctrl->blood_type = ext->blood_type;
            world_misdeeds_thaw(thing, (uint16_t)(ext->spare[0] | (ext->spare[1] << 8)));
            world_siege_role_thaw(thing, ext->spare[2]);
        }
        if (ext && ext->drain_until && !creature_control_invalid(cctrl))
        {
            cctrl->drain_until = ext->drain_until;
            if ((GameTurnDelta)(get_gameturn()-ext->drain_until) >= 0) shadow_restore(thing);
        }
        if ((th->flags & WTF_WaterAmbush) && creature_submerge_begin(thing,true))
            thing->flags |= TAF_WaterAmbush;
        if ((th->flags & (WTF_Prisoner | WTF_Tortured)) && !creature_control_invalid(cctrl))
        {
            /* back into the captor's prison or torture room it was frozen in */
            const TbBool prisoner = (th->flags & WTF_Prisoner) != 0;
            struct Room *room = get_room_thing_is_on(thing);
            if (!room_is_invalid(room) && (room->owner != thing->owner) &&
                room_role_matches(room->kind, get_room_role_for_job(prisoner ? Job_CAPTIVITY : Job_PAINFUL_TORTURE)))
            {
                cleanup_current_thing_state(thing);
                internal_set_thing_state(thing, prisoner ? CrSt_CreatureArrivedAtPrison : CrSt_AtTortureRoom);
                if (!prisoner && (th->flags & WTF_AwaitingConversion))
                    cctrl->creature_control_flags |= CCFlg_AwaitingConversion;
            }
        }
        if ((th->flags & WTF_Lair) && !creature_control_invalid(cctrl))
        {
            const MapSubtlCoord lx = stl_x0 + (int16_t)(uint16_t)((uint32_t)th->z & 0xFFFFu);
            const MapSubtlCoord ly = stl_y0 + (int16_t)(uint16_t)((uint32_t)th->z >> 16);
            const int res = lair_try_attach(thing, lx, ly);
            if (res < 0)
                lair_wait_add(thing, lx, ly);
            SYNCLOG("World: %s index %d: lair at (%d,%d) %s", thing_model_name(thing), (int)thing->index,
                (int)lx, (int)ly, (res > 0) ? "back" : ((res < 0) ? "waits for its ground" : "gone"));
        }
        break;
    }
    case TCls_Object:
    {
        if (th->model == ObjMdl_SoulCountainer)
        {
            struct Thing *heart = find_heart_near(pos.x.stl.num, pos.y.stl.num, INVALID_THING);
            if (thing_exists(heart))
            {
                if (th->health > 0)
                    heart->health = th->health;
                break;
            }
        }
        thing = create_object(&pos, world_box_kind(th->model, pos.x.val, pos.y.val), owner, -1);
        if (thing_is_invalid(thing))
            return;
        if (object_is_hero_gate(thing))
            thing->hero_gate.number = (unsigned char)th->extra;
        else if ((th->extra&0xff00)==0x4b00) world_keepsake_restore(thing,th->extra);
        else if (thing_is_special_box(thing))
        {
            thing->custom_box.box_kind = (unsigned char)th->extra;
            thing->custom_box.box_circle = (unsigned char)(th->extra >> 8);
            world_progress_book_thawed(thing);
        }
        if (th->flags & WTF_Reward) world_reward_assign(thing,owner);
        if ((th->gold > 0) && object_is_gold_pile(thing))
        {
            thing->valuable.gold_stored = 0;
            add_gold_to_pile(thing, th->gold);
        }
        else if ((th->gold > 0) && thing_is_gold_hoard(thing))
        {
            thing->valuable.gold_stored = th->gold; /* the treasury takes it in below */
        }
        if (th->health > 0)
            thing->health = th->health;
        check_and_asimilate_thing_by_room(thing);
        break;
    }
    case TCls_Trap:
        thing = create_trap(&pos, th->model, owner);
        if (!thing_is_invalid(thing))
        {
            /* its charges and the look that goes with them: create_trap makes a trap empty and see-through, and
               the number alone left a trap with charges looking empty (the outposts' traps, and a keeper's own
               once its ground had been put away and brought back) */
            set_trap_shots(thing, th->extra);
            if (th->extra && is_cube_trap(thing)) cube_arm_trap(thing);
            thing->trap.revealed = (th->flags & WTF_Revealed) ? 1 : 0; /* hidden until it goes off, then it shows */
        }
        break;
    case TCls_DeadCreature:
    {
        /* a body; one laid to rest goes back into its graveyard, with its time to rise */
        const TbBool laid = (th->flags & WTF_LaidToRest) != 0;
        thing = create_dead_creature(&pos, th->model, laid ? DCrSt_Dying : DCrSt_Dead, owner,
            (CrtrExpLevel)((th->level > 0) ? th->level - 1 : 0));
        if (thing_is_invalid(thing))
            return;
        if (laid)
        {
            struct Room *room = get_room_thing_is_on(thing);
            if (!room_is_invalid(room) && room_role_matches(room->kind, RoRoF_DeadStorage) &&
                (room->used_capacity < room->total_capacity))
            {
                room->used_capacity++;
                thing->corpse.laid_to_rest = 1;
            }
        }
        if (th->health > 0)
            thing->health = th->health;
        break;
    }
    case TCls_Door:
        if (world_place_door(subtile_slab(pos.x.stl.num), subtile_slab(pos.y.stl.num), owner, th->model))
        {
            thing = get_door_for_position(pos.x.stl.num, pos.y.stl.num);
            if (!thing_is_invalid(thing))
            {
                if ((th->flags & WTF_Locked) && !eclipse_door_bay(thing))
                    lock_door(thing);
                if (th->health > 0)
                    thing->health = th->health;
            }
        }
        break;
    default:
        break;
    }
}

struct FillChunk {
    int lcx, lcy;
    struct WorldChunkData *cd;
};

/* player_utils.c, not in a header: what init_keeper_map_exploration_by_terrain shows a keeper at the level start */
TbBool map_position_initially_explored_for_player(PlayerNumber plyr_idx, MapSlabCoord slb_x, MapSlabCoord slb_y);

/** What a level start shows one keeper (init_keeper_map_exploration_by_terrain): all rock, gold and gems, neutral
 *  portals and the ground round them, and its own ground, in the chunk at engine slab (sx0, sy0). */
static int explore_like_level_start_for(PlayerNumber p, MapSlabCoord sx0, MapSlabCoord sy0)
{
    int explored = 0;
    if (!player_exists(get_player(p)) || !player_is_keeper(p))
        return 0;
    for (int i = 0; i < WG_CHUNK_CELLS; i++)
    {
        MapSlabCoord x = sx0 + i % WG_CHUNK, y = sy0 + i / WG_CHUNK;
        if (map_position_initially_explored_for_player(p, x, y) && set_slab_explored(p, x, y))
            explored++;
    }
    return explored;
}

/** The chunked world (2026-11-13): a keeper's own heart or creature at a subtile: the loaded chunks within r of it
 *  are shown to that keeper as a level start shows its ground (their rock, gold, gems and portals), once for each
 *  time a chunk is loaded. Every chunk used to be shown to every keeper when it first loaded
 *  (explore_like_level_start, below, which the sliding window still uses); but chunks also load for raid parties on
 *  their way and for other players, so the rock and gold along a raid's route appeared on the maps as the raid
 *  passed. Chunks that load for someone else now show a keeper nothing until its own creatures come near. */
static void cm_view(PlayerNumber plyr_idx, MapSubtlCoord stl_x, MapSubtlCoord stl_y, int r)
{
    const int32_t ecx = (int32_t)(subtile_slab(stl_x) / WORLD_CHUNK_SLABS), ecy = (int32_t)(subtile_slab(stl_y) / WORLD_CHUNK_SLABS);
    for (int dy = -r; dy <= r; dy++)
        for (int dx = -r; dx <= r; dx++)
        {
            struct WorldPage *pg = wp_page(ecx + dx, ecy + dy);
            if ((pg == NULL) || pmask_has(pg->start_view, plyr_idx))
                continue;
            pmask_add(&pg->start_view, plyr_idx);
            explore_like_level_start_for(plyr_idx, (MapSlabCoord)pg->cx * WORLD_CHUNK_SLABS, (MapSlabCoord)pg->cy * WORLD_CHUNK_SLABS);
        }
}

/** What a level start shows every keeper (init_keeper_map_exploration_by_terrain): all rock, gold and gems,
 *  neutral portals and the ground round them, and their own ground, in the chunk at engine slab (sx0, sy0). The
 *  level start only covers the chunks there are then; chunks that come in later get it here, so the world's
 *  rock masses and gold show on the maps as the player's creatures load new ground. */
static int explore_like_level_start(MapSlabCoord sx0, MapSlabCoord sy0)
{
    int explored = 0;
    if (world_paged)
        return 0; /* the chunked world: each keeper is shown the chunks its own heart and creatures want (cm_view) */
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
    {
        if (!player_exists(get_player(p)) || !player_is_keeper(p))
            continue;
        for (int i = 0; i < WG_CHUNK_CELLS; i++)
        {
            MapSlabCoord x = sx0 + i % WG_CHUNK, y = sy0 + i / WG_CHUNK;
            if (map_position_initially_explored_for_player(p, x, y) && set_slab_explored(p, x, y))
                explored++;
        }
    }
    return explored;
}

/* Liquid sounds (2026-11-13): the generated lava and water get the original campaign's sound makers, the lava's
   effect generator (its flames and their crackle) and dripping water, spread out as the campaign spreads them. Its
   maps put them on the liquid itself, sparsely: lava generators at least ~3 slabs apart (6 on average, one per
   25-200 lava slabs), dripping water ~13 apart (one per 100-200 water slabs). Here each 8x8 cell of world slabs may
   hold one lava generator and each 16x16 cell (a chunk) one dripping water: on the first slab, in a seeded order, of
   the cell's middle (its outer ring left out, so two are at least 3 slabs apart) that is the liquid with at least two
   neighbours the same, if the cell has at least three such slabs (no sound for a puddle). The cells lie inside one
   chunk, so the choice never depends on another chunk being loaded. They are made where a chunk comes into the game
   and belong to their slab (slab objects): a chunk that freezes drops them with its slabs and makes them again when it
   comes back, so stored chunks and worlds saved before get them too, never twice; a liquid slab that changes (a
   bridge) loses its own. Test switch: KFX_WORLD_LIQUIDSOUNDS=0 makes none (read in endless worlds only). */
#define LIQSND_LAVA_CELL 8
#define LIQSND_WATER_CELL 16
#define LIQSND_MIN_SLABS 3
#define LIQSND_LAVA_RANGE (3 * COORD_PER_STL)  /* the campaign gives its lava generators 2-10 subtiles, mostly 4-5 */
#define LIQSND_WATER_RANGE (5 * COORD_PER_STL)

static int liqsnd_made_lava, liqsnd_made_water;

static TbBool liqsnd_same(MapSlabCoord x, MapSlabCoord y, SlabKind kind)
{
    const struct SlabMap *slb = get_slabmap_block(x, y);
    return !slabmap_block_invalid(slb) && (slb->kind == kind);
}

static TbBool liqsnd_fits(MapSlabCoord x, MapSlabCoord y, SlabKind kind)
{
    if (!liqsnd_same(x, y, kind))
        return false;
    const int n = liqsnd_same(x - 1, y, kind) + liqsnd_same(x + 1, y, kind) + liqsnd_same(x, y - 1, kind) +
        liqsnd_same(x, y + 1, kind);
    return n >= 2;
}

/** One liquid's sound makers in a chunk just filled (world chunk wcx, wcy at engine slab sx0, sy0). */
/** Does a generator of that model stand on (belong to) this slab already? */
static TbBool liqsnd_has(MapSlabCoord x, MapSlabCoord y, ThingModel model)
{
    const short key = slab_parent_key(get_slab_number(x, y));
    for (int sy = 0; sy < STL_PER_SLB; sy++)
        for (int sx = 0; sx < STL_PER_SLB; sx++)
        {
            const struct Map *mapblk = get_map_block_at(slab_subtile(x, sx), slab_subtile(y, sy));
            if (map_block_invalid(mapblk))
                continue;
            unsigned long k = 0;
            for (long i = get_mapwho_thing_index(mapblk); (i != 0) && (k < THINGS_COUNT); k++)
            {
                const struct Thing *thing = thing_get(i);
                if (thing_is_invalid(thing))
                    break;
                i = thing->next_on_mapblk;
                if ((thing->class_id == TCls_EffectGen) && (thing->model == model) && (thing->parent_idx == key))
                    return true;
            }
        }
    return false;
}

static void liqsnd_chunk_kind(int32_t wcx, int32_t wcy, MapSlabCoord sx0, MapSlabCoord sy0, SlabKind kind, int cell,
    ThingModel model, unsigned short range, TbBool check)
{
    const int inner = cell - 2, area = inner * inner; /* 36 or 196: the step, 11, shares no factor with either */
    for (int cy = 0; cy < WG_CHUNK; cy += cell)
        for (int cx = 0; cx < WG_CHUNK; cx += cell)
        {
            const int64_t gx = (int64_t)wcx * WG_CHUNK + cx, gy = (int64_t)wcy * WG_CHUNK + cy;
            int fits = 0, pick = -1;
            uint64_t h = W.seed ^ ((uint64_t)gx * 0x9E3779B97F4A7C15ULL) ^ ((uint64_t)gy * 0xC2B2AE3D27D4EB4FULL) ^
                ((uint64_t)kind * 0x4C49515355ULL);
            h ^= h >> 33;
            h *= 0xff51afd7ed558ccdULL;
            h ^= h >> 33;
            h *= 0xc4ceb9fe1a85ec53ULL;
            h ^= h >> 33;
            if (check)
            {
                /* after a load: a cell with a maker anywhere in its middle has one (its choice may have moved since: a
                   bridge built or sold beside it) */
                TbBool has = false;
                for (int k = 0; (k < area) && !has; k++)
                    has = liqsnd_has(sx0 + cx + 1 + k % inner, sy0 + cy + 1 + k / inner, model);
                if (has)
                    continue;
            }
            const int first = (int)(h % (uint64_t)area);
            for (int j = 0; j < area; j++)
            {
                const int k = (first + 11 * j) % area;
                if (!liqsnd_fits(sx0 + cx + 1 + k % inner, sy0 + cy + 1 + k / inner, kind))
                    continue;
                if (pick < 0)
                    pick = k;
                fits++;
            }
            if ((pick < 0) || (fits < LIQSND_MIN_SLABS))
                continue;
            const MapSlabCoord x = sx0 + cx + 1 + pick % inner, y = sy0 + cy + 1 + pick / inner;
            struct Coord3d pos;
            pos.x.val = subtile_coord_center(slab_subtile_center(x));
            pos.y.val = subtile_coord_center(slab_subtile_center(y));
            pos.z.val = 0;
            struct Thing *gen = create_effect_generator(&pos, model, range, game.neutral_player_num,
                slab_parent_key(get_slab_number(x, y)));
            if (!thing_exists(gen))
                return; /* no thing slots left: the rest of this chunk goes without */
            if (kind == SlbT_LAVA)
                liqsnd_made_lava++;
            else
                liqsnd_made_water++;
        }
}

static int liqsnd_on = -1;
static ThingModel liqsnd_lava_model, liqsnd_water_model;
static void liqsnd_chunk(const struct WorldChunkData *cd, MapSlabCoord sx0, MapSlabCoord sy0)
{
    if (liqsnd_on < 0)
    {
        const char *v = getenv("KFX_WORLD_LIQUIDSOUNDS");
        liqsnd_on = ((v != NULL) && (atoi(v) == 0)) ? 0 : 1;
        liqsnd_lava_model = (ThingModel)get_id(effectgen_desc, "EFFECTGENERATOR_LAVA");
        liqsnd_water_model = (ThingModel)get_id(effectgen_desc, "EFFECTGENERATOR_DRIPPING_WATER");
        if (!liqsnd_on)
            SYNCLOG("World: liquid sounds off (KFX_WORLD_LIQUIDSOUNDS=0)");
    }
    if (!liqsnd_on)
        return;
    TbBool lava = false, water = false;
    for (int i = 0; (i < WG_CHUNK_CELLS) && !(lava && water); i++)
    {
        lava |= (cd->kind[i] == SlbT_LAVA);
        water |= (cd->kind[i] == SlbT_WATER);
    }
    if (lava && (liqsnd_lava_model > 0))
        liqsnd_chunk_kind(cd->cx, cd->cy, sx0, sy0, SlbT_LAVA, LIQSND_LAVA_CELL, liqsnd_lava_model, LIQSND_LAVA_RANGE, false);
    if (water && (liqsnd_water_model > 0))
        liqsnd_chunk_kind(cd->cx, cd->cy, sx0, sy0, SlbT_WATER, LIQSND_WATER_CELL, liqsnd_water_model, LIQSND_WATER_RANGE, false);
}

/** After a save is loaded: the chunks it brought back loaded were not filled, so a world saved before the sounds (or a
 *  maker lost with a bridge) gets them now, by the same seeded choice; what stands already is left as it is. */
static void liqsnd_loaded_chunk(int32_t wcx, int32_t wcy, MapSlabCoord sx0, MapSlabCoord sy0)
{
    if (liqsnd_on < 0)
    {
        static struct WorldChunkData none; /* (reads the switch and the models) */
        none.cx = wcx;
        none.cy = wcy;
        liqsnd_chunk(&none, sx0, sy0);
    }
    if (!liqsnd_on)
        return;
    TbBool lava = false, water = false;
    for (int y = 0; (y < WG_CHUNK) && !(lava && water); y++)
        for (int x = 0; x < WG_CHUNK; x++)
        {
            const struct SlabMap *slb = get_slabmap_block(sx0 + x, sy0 + y);
            if (slabmap_block_invalid(slb))
                continue;
            lava |= (slb->kind == SlbT_LAVA);
            water |= (slb->kind == SlbT_WATER);
        }
    if (lava && (liqsnd_lava_model > 0))
        liqsnd_chunk_kind(wcx, wcy, sx0, sy0, SlbT_LAVA, LIQSND_LAVA_CELL, liqsnd_lava_model, LIQSND_LAVA_RANGE, true);
    if (water && (liqsnd_water_model > 0))
        liqsnd_chunk_kind(wcx, wcy, sx0, sy0, SlbT_WATER, LIQSND_WATER_CELL, liqsnd_water_model, LIQSND_WATER_RANGE, true);
}

/* Tall grass cannot be claimed. Connect cave mouths, chunk crossings and
 * loot to one another on existing path slabs. Every crossing is an endpoint
 * on both pages, so even frozen neighbours need no lookahead. Use the same
 * terrain pass on old chunks before navigation and the client pages are built. */
static void forest_paths(struct WorldChunkData *cd, MapSlabCoord sx0, MapSlabCoord sy0)
{
    const int forest = wg_biome_texture(WgB_DarkForest);
    if (world_gen_version() < WG_FOREST_VERSION || !memchr(cd->texture,forest,WG_CHUNK_CELLS))
        return;
    const int step[] = {-1,1,-WG_CHUNK,WG_CHUNK};
    uint8_t end[WG_CHUNK_CELLS] = {0}, trail[WG_CHUNK_CELLS] = {0};
    for (int i=0; i<WG_CHUNK_CELLS; ++i)
    {
        if (cd->kind[i]!=SlbT_PATH) continue;
        if (i%WG_CHUNK==0 || i%WG_CHUNK==WG_CHUNK-1 || i<WG_CHUNK || i>=WG_CHUNK_CELLS-WG_CHUNK ||
            (cd->texture[i]==forest && !forest_cover(sx0+i%WG_CHUNK,sy0+i/WG_CHUNK)))
            end[i]=1;
        else for (int d=0; d<4; ++d)
        {
            int j=i+step[d];
            if (cd->kind[j]!=SlbT_PATH && cd->kind[j]!=SlbT_ROCK &&
                cd->kind[j]!=SlbT_LAVA && cd->kind[j]!=SlbT_WATER)
                end[i]=1;
        }
    }
    for (int t=0; t<cd->thing_count; ++t)
    {
        const struct WorldThing *th=&cd->things[t];
        const int x=th->x/(COORD_PER_STL*STL_PER_SLB), y=th->y/(COORD_PER_STL*STL_PER_SLB);
        if (th->oclass==TCls_Object && x>=0 && y>=0 && x<WG_CHUNK && y<WG_CHUNK)
            end[y*WG_CHUNK+x]=1;
    }
    /* Grow each connected trail by the shortest branch to its next endpoint.
     * Leave the interiors wooded and never cut through a wall or a puzzle. */
    for (int start=0; start<WG_CHUNK_CELLS; ++start)
    {
        if (!end[start] || trail[start] || cd->kind[start]!=SlbT_PATH) continue;
        int parent[WG_CHUNK_CELLS]={0}, queue[WG_CHUNK_CELLS];
        int tail=0, join=start;
        queue[tail++]=start;
        parent[start]=start+1;
        for (int head=0; head<tail; ++head)
        {
            const int i=queue[head];
            if (trail[i]) { join=i; break; }
            for (int d=0; d<4; ++d)
            {
                const int j=i+step[d];
                if (j<0 || j>=WG_CHUNK_CELLS || abs(i%WG_CHUNK-j%WG_CHUNK)>1 ||
                    parent[j] || cd->kind[j]!=SlbT_PATH) continue;
                parent[j]=i+1;
                queue[tail++]=j;
            }
        }
        for (int i=join; ; i=parent[i]-1)
        {
            trail[i]=1;
            if (cd->texture[i]==forest)
                cd->texture[i]=cd->texture_initial[i]=wg_biome_texture(WgB_Earthen);
            if (i==start) break;
        }
    }
}

/* A paged chunk starts at a page boundary and uses the same row order.
   Keep the ordinary window and unaligned coordinates on their accessors. */
static struct WorldPage *fill_page(MapSlabCoord x, MapSlabCoord y)
{
    if (!world_paged || WG_CHUNK != WP_CHUNK_SLABS || wp_slb_index(x, y) != 0)
        return NULL;
    return wp_page_of_slab(x, y);
}

/** Writes chunks into the window. The band's columns must have been released (clear_band). */
static void fill_chunks(struct FillChunk *list, int count)
{
    /* 1. slab kinds and owners, raw */
    for (int c = 0; c < count; c++)
    {
        struct WorldChunkData *cd = list[c].cd;
        MapSlabCoord sx0 = window_chunk_slab(list[c].lcx), sy0 = window_chunk_slab(list[c].lcy);
        if (world_gen_version() < WG_FOREST_ROADS_VERSION)
            forest_paths(cd,sx0,sy0);
        struct WorldPage *page = fill_page(sx0, sy0);
        for (int i = 0; i < WG_CHUNK_CELLS; i++)
        {
            const MapSlabCoord x = sx0 + i % WG_CHUNK, y = sy0 + i / WG_CHUNK;
            struct SlabMap *slb = page ? &page->slab[i] : get_slabmap_block(x, y);
            slb->kind = cd->kind[i];
            slb->room_index = 0;
            slb->next_in_room = 0;
            /* Scripts observe the initial texture and the owner's pack,
               then the saved texture overrides the result. */
            const SlabCodedCoords number = page ? 0 : get_slab_number(x, y);
            unsigned char *initial = page ? &page->ext_initial[i] : slab_ext_initial_ptr(number);
            *initial = cd->texture_initial[i];
            set_slab_owner(x, y, owner_to_engine(cd->owner[i]));
            unsigned char *texture = page ? &page->ext[i] : slab_ext_ptr(number);
            *texture = cd->texture[i];
        }
    }
    /* 2. automatic walls and earth next to claimed ground */
    for (int c = 0; c < count; c++)
    {
        struct WorldChunkData *cd = list[c].cd;
        MapSlabCoord sx0 = window_chunk_slab(list[c].lcx), sy0 = window_chunk_slab(list[c].lcy);
        struct WorldPage *page = fill_page(sx0, sy0);
        for (int i = 0; i < WG_CHUNK_CELLS; i++)
        {
            MapSlabCoord x = sx0 + i % WG_CHUNK, y = sy0 + i / WG_CHUNK;
            struct SlabMap *slb = page ? &page->slab[i] : get_slabmap_block(x, y);
            if (cd->wall[i])
                slb->kind = choose_pretty_type(slabmap_owner(slb), x, y);
            else if (slb->kind == SlbT_EARTH)
                slb->kind = alter_rock_style(SlbT_EARTH, x, y, slabmap_owner(slb));
        }
    }
    /* 3. columns and slab objects, the band and the ring of slabs around it */
    MapSlabCoord bx1 = 0x7FFFFFFF, by1 = 0x7FFFFFFF, bx2 = -1, by2 = -1; /* paged slabs are about a million */
    for (int c = 0; c < count; c++)
    {
        MapSlabCoord sx0 = window_chunk_slab(list[c].lcx), sy0 = window_chunk_slab(list[c].lcy);
        bx1 = min(bx1, sx0); by1 = min(by1, sy0);
        bx2 = max(bx2, sx0 + WG_CHUNK - 1); by2 = max(by2, sy0 + WG_CHUNK - 1);
    }
    struct HeartGuard guards[HEART_GUARDS_MAX]; /* a heart on the ring (a neighbour chunk's) is kept as it is */
    const int nguards = guard_hearts(bx1 - 1, by1 - 1, min(bx2 + 1, game.map_tiles_x - 1), min(by2 + 1, game.map_tiles_y - 1),
        bx1, by1, bx2, by2, guards);
    /* The membership filter tracks new fixture lights as they are placed.
       A miss avoids walking every static light for each incoming slab. */
    if (world_paged) light_begin_slab_batch();
    for (MapSlabCoord y = max(by1 - 1, 0); y <= min(by2 + 1, game.map_tiles_y - 1); y++)
    {
        for (MapSlabCoord x = max(bx1 - 1, 0); x <= min(bx2 + 1, game.map_tiles_x - 1); x++)
        {
            struct SlabMap *slb = get_slabmap_block(x, y);
            if (slabmap_block_invalid(slb))
                continue; /* paged mode: a chunk that isn't loaded */
            /* The bounding box and its ring can include previously loaded doors.
             * Their animation owns the columns. Static terrain variants contain
             * placeholder graphics. Incoming doors are placed over claimed land below. */
            if (slab_kind_is_door(slb->kind))
                continue;
            TbBool in_band = (x >= bx1) && (x <= bx2) && (y >= by1) && (y <= by2);
            HitPoints health = slb->health;
            place_single_slab_type_on_map(slb->kind, x, y, slabmap_owner(slb));
            if (!in_band)
                slb->health = health;
        }
    }
    if (world_paged) light_end_slab_batch();
    unguard_hearts(guards, nguards);
    /* 4. health, rooms, doors, things, revealed flags */
    for (int c = 0; c < count; c++)
    {
        struct WorldChunkData *cd = list[c].cd;
        MapSlabCoord sx0 = window_chunk_slab(list[c].lcx), sy0 = window_chunk_slab(list[c].lcy);
        struct WorldPage *page = fill_page(sx0, sy0);
        for (int i = 0; i < WG_CHUNK_CELLS; i++)
        {
            if (cd->health[i] > 0)
            {
                struct SlabMap *slb = page ? &page->slab[i] : get_slabmap_block(sx0 + i % WG_CHUNK, sy0 + i / WG_CHUNK);
                slb->health = cd->health[i];
            }
        }
    }
    for (int c = 0; c < count; c++)
    {
        MapSlabCoord sx0 = window_chunk_slab(list[c].lcx), sy0 = window_chunk_slab(list[c].lcy);
        struct WorldPage *page = fill_page(sx0, sy0);
        for (int i = 0; i < WG_CHUNK_CELLS; i++)
        {
            MapSlabCoord x = sx0 + i % WG_CHUNK, y = sy0 + i / WG_CHUNK;
            struct SlabMap *slb = page ? &page->slab[i] : get_slabmap_block(x, y);
            RoomKind rkind = slab_corresponding_room(slb->kind);
            if ((rkind > 0) && (slb->room_index == 0))
            {
                struct Room *room = create_room(slabmap_owner(slb), rkind, slab_subtile_center(x), slab_subtile_center(y));
                if (!room_is_invalid(room))
                    do_room_integration(room);
            }
        }
    }
    for (int c = 0; c < count; c++)
    {
        struct WorldChunkData *cd = list[c].cd;
        MapSlabCoord sx0 = window_chunk_slab(list[c].lcx), sy0 = window_chunk_slab(list[c].lcy);
        for (int i = 0; i < WG_CHUNK_CELLS; i++)
        {
            if (cd->door[i] == 0)
                continue;
            MapSlabCoord x = sx0 + i % WG_CHUNK, y = sy0 + i / WG_CHUNK;
            PlayerNumber owner = owner_to_engine(cd->owner[i]);
            world_place_door(x, y, owner, cd->door[i]);
        }
    }
    /* set pieces (world_setpiece.c): their maps' own columns back on their slabs still as made, the band and its ring */
    world_setpiece_columns_box(max(bx1 - 1, 0), max(by1 - 1, 0), min(bx2 + 1, game.map_tiles_x - 1),
        min(by2 + 1, game.map_tiles_y - 1));
    for (int c = 0; c < count; c++)
    {
        struct WorldChunkData *cd = list[c].cd;
        const MapSubtlCoord stl_x0 = window_chunk_slab(list[c].lcx) * STL_PER_SLB;
        const MapSubtlCoord stl_y0 = window_chunk_slab(list[c].lcy) * STL_PER_SLB;
        static int16_t ext_of[WORLD_MAX_THINGS_PER_CHUNK];
        for (int t = 0; t < cd->thing_count; t++)
            ext_of[t] = -1;
        for (int e = 0; e < cd->ext_count; e++)
            if (cd->ext[e].ordinal < cd->thing_count)
                ext_of[cd->ext[e].ordinal] = (int16_t)e;
        for (int t = 0; t < cd->thing_count; t++)
            place_world_thing(&cd->things[t], (ext_of[t] >= 0) ? &cd->ext[ext_of[t]] : NULL, stl_x0, stl_y0);
        liqsnd_chunk(cd, window_chunk_slab(list[c].lcx), window_chunk_slab(list[c].lcy)); /* lava and water sounds */
        /* test hook: KFX_WORLD_REVEAL=1 shows every chunk that comes in (only read in world levels) */
        static int reveal_all = -1;
        if (reveal_all < 0)
            reveal_all = (getenv("KFX_WORLD_REVEAL") != NULL) ? 1 : 0;
        PlayerBitFlags everyone = pmask_none();
        if (reveal_all) /* every seat, even one seated after the chunk came in */
            everyone = pmask_or(world_human_mask(), world_rule_seats() ? world_seat_mask() : pmask_none());
        for (int y = 0; y < CHUNK_STL; y++)
        {
            for (int x = 0; x < CHUNK_STL; x++)
            {
                const PlayerBitFlags bits = pmask_or(cd->revealed[y * CHUNK_STL + x], everyone);
                for (int k = 0; k < PLAYER_MASK_WORDS; k++)
                {
                    for (uint32_t v = bits.w[k]; v != 0; v &= v - 1)
                    {
                        const int pl = k * 32 + __builtin_ctz(v);
                        if (pl < PLAYERS_COUNT)
                            reveal_map_subtile(stl_x0 + x, stl_y0 + y, (PlayerNumber)pl);
                    }
                }
            }
        }
        if (cd->fresh)
            explore_like_level_start(window_chunk_slab(list[c].lcx), window_chunk_slab(list[c].lcy));
    }
    /* 5. dig orders stored with the chunk, as the hand marks them */
    for (int c = 0; c < count; c++)
    {
        struct WorldChunkData *cd = list[c].cd;
        MapSlabCoord sx0 = window_chunk_slab(list[c].lcx), sy0 = window_chunk_slab(list[c].lcy);
        for (int i = 0; i < WG_CHUNK_CELLS; i++)
        {
            if (!pmask_any(cd->dig[i]))
                continue;
            for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
                if (pmask_has(cd->dig[i], p) && player_is_keeper(p))
                    tag_blocks_for_digging_in_area(slab_subtile(sx0 + i % WG_CHUNK, 0), slab_subtile(sy0 + i / WG_CHUNK, 0), p);
        }
    }
    if ((liqsnd_made_lava + liqsnd_made_water > 0) && (getenv("KFX_WORLD_TESTLIQUID") != NULL))
    {
        SYNCLOG("World: liquid sounds: %d lava and %d dripping water generators made for %d chunks", liqsnd_made_lava,
            liqsnd_made_water, count);
    }
    liqsnd_made_lava = liqsnd_made_water = 0;
}

/** The rock frame round the window. */
static void place_frame(void)
{
    if (world_paged)
        return; /* no frame: chunks that aren't loaded are the border */
    for (MapSlabCoord y = 0; y < game.map_tiles_y; y++)
    {
        for (MapSlabCoord x = 0; x < game.map_tiles_x; x++)
        {
            if ((x != 0) && (y != 0) && (x != game.map_tiles_x - 1) && (y != game.map_tiles_y - 1))
                continue;
            struct SlabMap *slb = get_slabmap_block(x, y);
            if (slb->room_index > 0)
                delete_room_slab(x, y, 0);
            slb->kind = SlbT_ROCK;
            (*slab_ext_initial_ptr(get_slab_number(x, y))) = 0;
            set_slab_owner(x, y, game.neutral_player_num);
            (*slab_ext_ptr(get_slab_number(x, y))) = 0;
            place_single_slab_type_on_map(SlbT_ROCK, x, y, game.neutral_player_num);
        }
    }
}

/** A chunk of the world apart: rock, nobody's, nothing in it. Not "fresh": nothing of a new chunk's set-up (the
 *  level-start look round, outposts, a copy of the start) is for it. */
static void apart_chunk_data(int32_t cx, int32_t cy, struct WorldChunkData *cd)
{
    memset(cd, 0, sizeof(*cd));
    cd->cx = cx;
    cd->cy = cy;
    for (int i = 0; i < WG_CHUNK_CELLS; i++)
    {
        cd->kind[i] = SlbT_ROCK;
        cd->owner[i] = WOwn_Neutral;
    }
}

static char cm_data_source = '?'; /* KFX_WORLD_CMTRACE: where chunk_data_for's last record came from */
static struct WorldChunkData *chunk_data_for(int32_t cx, int32_t cy)
{
    struct WorldChunkData *cd = (struct WorldChunkData *)malloc(sizeof(struct WorldChunkData));
    if (cd == NULL)
        return NULL;
    cm_data_source = 'S';
    if (chunk_apart(cx, cy))
    {
        apart_chunk_data(cx, cy, cd); /* the world apart: never from the store, never from the generator */
        cm_data_source = 'A';
    }
    else if (!load_chunk_record(cx, cy, cd))
    {
        generate_chunk_data(cx, cy, cd);
        cm_data_source = gen_ahead_hit ? 'g' : 'G';
    }
    return cd;
}

/******************************************************************************/
/* Keepers and hearts */

/** Removes a second heart standing on a heart: older versions placed one over the heart the pedestal makes. */
static void remove_duplicate_hearts(void)
{
    /* the hearts by index (the same order as the scan of every slot it was) */
    static ThingIndex hearts[512];
    const int nh = dungeon_hearts_by_index(hearts, 512);
    for (long h = 0; h < ((nh >= 0) ? nh : THINGS_COUNT - 1); h++)
    {
        const long i = (nh >= 0) ? hearts[h] : h + 1;
        struct Thing *heart = thing_get(i);
        if (!thing_exists(heart) || (heart->class_id != TCls_Object) || !thing_is_dungeon_heart(heart))
            continue;
        struct Thing *other = find_heart_near(heart->mappos.x.stl.num, heart->mappos.y.stl.num, heart);
        if (!thing_exists(other) || (other->owner != heart->owner))
            continue;
        struct Thing *keep = thing_is_slab_object(other) ? other : heart;
        struct Thing *drop = (keep == other) ? heart : other;
        if ((keep->health <= 0) && (drop->health > 0))
        {
            /* a live heart wins over a dead one; it takes over the slab attachment */
            struct Thing *live = drop;
            drop = keep;
            keep = live;
            if (thing_is_slab_object(drop) && !thing_is_slab_object(keep))
                keep->parent_idx = drop->parent_idx;
        }
        if ((drop->health > 0) && (drop->health < keep->health))
            keep->health = drop->health;
        SYNCLOG("World: removed a second dungeon heart of player %d (index %d, keeping %d)", (int)drop->owner,
            (int)drop->index, (int)keep->index);
        struct Dungeon *dungeon = get_players_num_dungeon(drop->owner);
        if (!dungeon_invalid(dungeon) && (dungeon->dnheart_idx == drop->index))
            dungeon->dnheart_idx = keep->index;
        if (!dungeon_invalid(dungeon) && (dungeon->backup_heart_idx == drop->index))
            dungeon->backup_heart_idx = 0;
        delete_thing_structure(drop, 0);
    }
}

static void bind_hearts(void)
{
    remove_duplicate_hearts();
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
    {
        if (p == game.neutral_player_num)
            continue;
        if (p == PLAYER_GOOD)
        {
            /* the heroes' hearts (outposts) stay unbound: one destroyed only explodes with its room, it doesn't start
               the heroes' "dungeon destroyed" sweep over every loaded hero door and floor */
            struct Dungeon *gd = get_players_num_dungeon(p);
            if (!dungeon_invalid(gd) && (gd->heart_destroy_state == 0))
            {
                gd->dnheart_idx = 0;
                gd->backup_heart_idx = 0;
            }
            continue;
        }
        struct Thing *heartng = find_players_dungeon_heart(p);
        if (!thing_exists(heartng))
            continue;
        struct Dungeon *dungeon = get_players_num_dungeon(p);
        if (dungeon_invalid(dungeon))
            continue;
        if (dungeon->dnheart_idx != heartng->index)
        {
            init_player_start(get_player(p), true);
        }
        /* a backup heart must be another heart of the player's */
        struct Thing *backup = thing_get(dungeon->backup_heart_idx);
        if ((dungeon->backup_heart_idx == dungeon->dnheart_idx) || !thing_exists(backup) || !thing_is_dungeon_heart(backup) ||
            (backup->owner != p))
            dungeon->backup_heart_idx = 0;
        game.conf.rules[p].gameplay.heart_required = 1;
        pmask_del(&W.player_heart_frozen, p);
        for (int k = 0; k < W.keeper_count; k++)
            if (W.keepers[k].slot == p)
                W.keepers[k].heart_frozen = 0;
    }
}

static void setup_keepers(void)
{
    const int64_t start = world_prof_now();
    int added = 0;
    panel_map_batch_begin();
    for (int k = 0; k < W.keeper_count; k++)
    {
        struct WorldKeeper *wk = &W.keepers[k];
        if (wk->slot >= 0)
            undead_bind(k, wk->slot);
        if ((wk->slot < 0) || wk->set_up || (wk->state == WKSt_Destroyed))
            continue;
        struct Thing *heartng = find_players_dungeon_heart(wk->slot);
        if (!thing_exists(heartng))
            continue;
        PlayerNumber p = wk->slot;
        if (!script_support_setup_player_as_computer_keeper(p, 1))
        {
            WARNLOG("World: keeper@%d,%d could not be set up as player %d", (int)wk->id.start_cx, (int)wk->id.start_cy, (int)p);
            continue;
        }
        struct PlayerInfo *player = get_player(p);
        post_init_player(player);
        added++;
        init_creature_states_for_player(p);
        struct Dungeon *dungeon = get_players_num_dungeon(p);
        if (!dungeon_invalid(dungeon))
        {
            dungeon->offmap_money_owned += wk->money;
            dungeon->total_money_owned += wk->money;
            dungeon->max_creatures_attracted = (undead_keeper(p) || world_keeper_rival(p, NULL))
                ? min(WORLD_SPECIAL_KEEPER_START_CREATURES, world_rules_creature_cap()) : world_rules_creature_start();
        }
        game.conf.rules[p].gameplay.heart_required = 1;
        wk->set_up = 1;
        world_crown_bind(p, wk->heart_x, wk->heart_y);
        world_keeper_ai_slot_taken(p, k); /* its Pentagram XP and web (2026-12-01) */
        if (undead_keeper(p))
            undead_setup(p);
        world_progress_keeper_set_up(p); /* the nearest human's rooms, spells and traps (2026-12-02) */
        if (wk->state < WKSt_Passive)
            wk->state = WKSt_Passive;
        SYNCLOG("World: keeper@%d,%d set up as player %d (passive, threat radius %d)", (int)wk->id.start_cx,
            (int)wk->id.start_cy, (int)p, (int)wk->threat_radius);
    }
    const int64_t refresh = added && start ? world_prof_now() : 0;
    panel_map_batch_end();
    if (refresh)
        SYNCLOG("World profile: %d keepers set up in %.2f ms, local map %.2f ms", added,
            (double)(refresh-start) / 1e6, (double)(world_prof_now()-refresh) / 1e6);
}

static TbBool human_creature_near_keeper(const struct WorldKeeper *wk, PlayerNumber plyr_idx);

/** Is one of a human player's creatures within the keeper's threat radius of its heart? */
static TbBool player_creature_near_keeper(const struct WorldKeeper *wk, PlayerBitFlags humans)
{
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
    {
        if (owner_in_mask(p, humans) && human_creature_near_keeper(wk, p))
            return true;
    }
    return false;
}

/** Is one of the player's creatures within the keeper's threat radius of its heart? */
static TbBool human_creature_near_keeper(const struct WorldKeeper *wk, PlayerNumber plyr_idx)
{
    int64_t hx = engine_slab_x(wk->heart_x), hy = engine_slab_y(wk->heart_y);
    int64_t r = wk->threat_radius;
    struct Dungeon *dungeon = get_players_num_dungeon(plyr_idx);
    if (dungeon_invalid(dungeon))
        return false;
    ThingIndex lists[2] = {dungeon->creatr_list_start, dungeon->digger_list_start};
    for (int l = 0; l < 2; l++)
    {
        long i = lists[l];
        long guard = 0;
        while ((i > 0) && (guard++ < CREATURES_COUNT))
        {
            struct Thing *thing = thing_get(i);
            if (!thing_exists(thing))
                break;
            struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
            i = creature_control_invalid(cctrl) ? 0 : cctrl->players_next_creature_idx;
            int64_t dx = subtile_slab(thing->mappos.x.stl.num) - hx, dy = subtile_slab(thing->mappos.y.stl.num) - hy;
            if (dx * dx + dy * dy <= r * r)
                return true;
        }
    }
    return false;
}

/** Is anything of a human player's (a creature, or a slab) within the keeper's threat radius of its heart? */
static TbBool player_near_keeper(const struct WorldKeeper *wk)
{
    const PlayerBitFlags humans = world_human_mask();
    if (player_creature_near_keeper(wk, humans))
        return true;
    int64_t hx = engine_slab_x(wk->heart_x), hy = engine_slab_y(wk->heart_y);
    int64_t r = wk->threat_radius;
    for (int64_t y = max(hy - r, 0); y <= min(hy + r, (int64_t)game.map_tiles_y - 1); y++)
    {
        for (int64_t x = max(hx - r, 0); x <= min(hx + r, (int64_t)game.map_tiles_x - 1); x++)
        {
            if ((x - hx) * (x - hx) + (y - hy) * (y - hy) > r * r)
                continue;
            struct SlabMap *slb = get_slabmap_block((MapSlabCoord)x, (MapSlabCoord)y);
            if (owner_in_mask(slabmap_owner(slb), humans))
                return true;
        }
    }
    return false;
}

static int32_t engine_chunk_of(int64_t wc);

/* An awake keeper with no human near for this long goes back to sleep (10 minutes). */
#define WORLD_KEEPER_SLEEP_TURNS (20 * 60 * 10)

/** Nothing of a keeper's is loaded: no chunk of its box, no thing and no slab of its player. */
static TbBool keeper_slot_unused(const struct WorldKeeper *wk)
{
    if (!world_paged || (wk->slot < 0))
        return false;
    const PlayerNumber p = wk->slot;
    for (int64_t cy = floor_div(wk->bbox_y1, WG_CHUNK); cy <= floor_div(wk->bbox_y2, WG_CHUNK); cy++)
        for (int64_t cx = floor_div(wk->bbox_x1, WG_CHUNK); cx <= floor_div(wk->bbox_x2, WG_CHUNK); cx++)
            if (wp_page(engine_chunk_of(cx), engine_chunk_of(cy)) != NULL)
                return false;
    for (long i = 1; i < THINGS_COUNT; i++)
    {
        const struct Thing *thing = thing_get(i);
        if (thing_index_synced(i) && thing_exists(thing) && (thing->owner == p))
            return false;
    }
    for (struct WorldPage *pg = wp_first(); pg != NULL; pg = pg->next)
        for (int i = 0; i < WP_CHUNK_SLAB_CELLS; i++)
            if (slabmap_owner(&pg->slab[i]) == p)
                return false;
    return true;
}

/** Gives a keeper's player slot back. The player and its dungeon are emptied of what was the keeper's own (the
 *  level's settings for the slot, such as what can be built, stay); its gold outside treasuries is kept for when it
 *  comes back. */
static void keeper_release_slot(int k)
{
    struct WorldKeeper *wk = &W.keepers[k];
    const PlayerNumber p = wk->slot;
    struct PlayerInfo *player = get_player(p);
    struct Dungeon *dungeon = get_players_num_dungeon(p);
    if (undead_keeper(p))
        world_pools_release(p);
    undead_bind(-1, p);
    world_keeper_ai_slot_released(p, k); /* its Pentagram XP kept for it, the seat's web emptied (2026-12-01) */
    if (wk->set_up && !dungeon_invalid(dungeon) && (wk->state != WKSt_Destroyed))
        wk->money = (int32_t)max((GoldAmount)0, dungeon->offmap_money_owned);
    struct Computer2 *comp = get_computer_player(p);
    if (!computer_player_invalid(comp))
    {
        for (int guard = 0; (comp->task_idx > 0) && (guard < COMPUTER_TASKS_COUNT); guard++)
        {
            struct ComputerTask *ctask = get_computer_task(comp->task_idx);
            if (computer_task_invalid(ctask) || !remove_task(comp, ctask))
                break;
        }
    }
    if (!dungeon_invalid(dungeon))
    {
        for (long t = min((long)dungeon->highest_task_number, (long)MAPTASKS_COUNT) - 1; t >= 0; t--)
        {
            const struct MapTask *mtask = &dungeon->task_list[t];
            if (mtask->kind != 0)
                untag_blocks_for_digging_in_area(stl_num_decode_x(mtask->coords), stl_num_decode_y(mtask->coords), p);
        }
        memset(dungeon->task_list, 0, sizeof(dungeon->task_list));
        dungeon->highest_task_number = 0;
        dungeon->total_money_owned = 0;
        dungeon->offmap_money_owned = 0;
        dungeon->dnheart_idx = 0;
        dungeon->backup_heart_idx = 0;
        dungeon->heart_destroy_state = 0;
        dungeon->heart_destroy_turn = 0;
        dungeon->devastation_turn = 0;
        dungeon->num_active_diggers = 0;
        dungeon->num_active_creatrs = 0;
        dungeon->creatr_list_start = 0;
        dungeon->digger_list_start = 0;
    }
    if (!player_invalid(player))
    {
        player->allocflags &= ~(PlaF_Allocated | PlaF_CompCtrl);
        player->victory_state = VicS_Undecided;
        player->allied_players = pmask_none();
    }
    for (PlayerNumber q = 0; q < PLAYERS_COUNT; q++)
        pmask_del(&get_player(q)->allied_players, p);
    /* the next keeper in this slot doesn't know the ground this one had seen */
    for (struct WorldPage *pg = wp_first(); pg != NULL; pg = pg->next)
        wp_forget_player(pg, p);
    for (int i = 0; i < W.portal_count; i++)
        if (W.portals[i].owner == p)
            W.portals[i].owner = -1; /* its frozen portals don't count for the next holder of the slot */
    world_raids_forget_player(p); /* (raids come for awake keepers too, 2026-11-25) */
    SYNCLOG("World: keeper@%d,%d gives player %d back (%s, %d gold kept)", (int)wk->id.start_cx, (int)wk->id.start_cy,
        (int)p, (wk->state == WKSt_Destroyed) ? "destroyed" : "asleep", (int)wk->money);
    if (world_crown_colour(p)) world_misdeeds_clear_renown(p);
    world_crown_release(p);
    wk->slot = -1;
    rebuild_keeper_slots();
    wk->set_up = 0;
    wk->heart_frozen = 0;
    if (wk->state != WKSt_Destroyed)
        wk->state = WKSt_Waiting;
}

/* Registration follows the lobby, never the order in which pages load. A
 * permanent seat index also ties the server's keeper identity to the map pin. */
static void dm_register_keepers(void)
{
    struct WgStructRef refs[DmMaxAI];
    const struct DmArena *arena = (dm_room.active ? &dm_room.arena : dm_arena(dm_live_realms()));
    const int n = wg_structures_in(W.gen, W.home_x + arena->left, W.home_y + arena->top,
        W.home_x + arena->left + arena->side - 1, W.home_y + arena->top + arena->side - 1,
        1u << WgT_Keeper, refs, DmMaxAI);
    for (int i = 0; i < n && i < DmMaxAI; ++i)
        keeper_register(&refs[i]);
}

/* Check each living seat on the same turn. The regular Keeper update records
 * defeat only every 16 turns. An unallocated slot is never an elimination. */
static void dm_check_hearts(void)
{
    const struct PlayerInfo *player = get_player(PLAYER0);
    if (!dm_room.active && !player_exists(player))
        return;
    const int opponents = dm_live_realms() - 1;
    const unsigned previous = dm_eliminated();
    unsigned destroyed = previous;
    if (dm_room.active) {
        unsigned teams = 0;
        for (int k = 0; k < W.keeper_count; ++k) {
            const struct WorldKeeper *wk = &W.keepers[k];
            if (wk->state != WKSt_Destroyed) continue;
            int seat = dm_at(wk->id.start_cx,wk->id.start_cy);
            if (seat >= 0) destroyed |= 1u << seat;
        }
        for (int i = 0; i <= opponents; ++i) {
            struct PlayerInfo *p = get_player(dm_player(i));
            if ((dm_room.surrender & (1u << i)) && player_exists(p) && p->victory_state == VicS_Undecided)
                set_player_as_lost_level(p);
            if (player_exists(p) && p->victory_state == VicS_LostLevel) destroyed |= 1u << i;
            if (!(destroyed & (1u << i))) teams |= 1u << dm_room.roster.member[i].team;
        }
        if (destroyed != previous) dm_record_eliminations(destroyed);
        if (!teams) dm_match_finish(DmO_Draw);
        else if (!(teams & (teams-1))) dm_match_finish((teams & (1u << dm_room.roster.member[0].team)) ? DmO_Won : DmO_Lost);
        else if (!(dm_room.humans & ~destroyed)) dm_match_finish(DmO_Draw); /* no human left to play */
        return;
    }
    if (player->victory_state == VicS_LostLevel)
        destroyed |= 1;
    for (int k = 0; k < opponents && k < W.keeper_count; ++k)
    {
        const struct WorldKeeper *wk = &W.keepers[k];
        if (wk->state == WKSt_Destroyed || (wk->set_up && wk->slot >= 0 &&
            get_player(wk->slot)->victory_state == VicS_LostLevel))
            destroyed |= 1u << (k + 1);
    }
    if (destroyed == previous)
        return;
    const struct DmSetup match = { .opponents = opponents };
    dm_record_eliminations(destroyed);
    dm_match_finish(dm_outcome(&match, 0, destroyed));
}

static void update_keepers(void)
{
    for (int k = 0; k < W.keeper_count; k++)
    {
        struct WorldKeeper *wk = &W.keepers[k];
        if (wk->slot < 0)
            continue;
        struct PlayerInfo *player = get_player(wk->slot);
        if (wk->set_up && (player->victory_state == VicS_LostLevel) && (wk->state != WKSt_Destroyed))
        {
            world_crown_fallen(wk->slot);
            wk->state = WKSt_Destroyed;
            SYNCLOG("World: keeper@%d,%d (player %d) is destroyed", (int)wk->id.start_cx, (int)wk->id.start_cy, (int)wk->slot);
            {
                const int circle = world_circle_at_world(wk->heart_x, wk->heart_y);
                world_progress_drop_books(slab_subtile_center(engine_slab_x(wk->heart_x)),
                    slab_subtile_center(engine_slab_y(wk->heart_y)), circle, wg_biome_at(W.gen, wk->heart_x, wk->heart_y), 3);
            }
            continue;
        }
        /* test hook: KFX_WORLD_WAKE=1 wakes keepers as soon as they are set up (only read in world levels) */
        static int wake_all = -1;
        if (wake_all < 0)
            wake_all = (getenv("KFX_WORLD_WAKE") != NULL) ? 1 : 0;
        if ((wk->state == WKSt_Passive) && wk->set_up && !wk->heart_frozen && (wake_all || dm_is_match(dm_live_profile()) || (world_crown_colour(wk->slot) ? world_crown_awake(wk->slot) : player_near_keeper(wk))))
        {
            const long days_alone = (keeper_alone_since[k] > 0) ? max(0L, world_day_number() - keeper_alone_since[k]) : 0;
            wk->state = WKSt_Active;
            W.keeper_last_near[k] = game.play_gameturn;
            SYNCLOG("World: keeper@%d,%d (player %d) wakes up", (int)wk->id.start_cx, (int)wk->id.start_cy, (int)wk->slot);
            if (!undead_keeper(wk->slot))
                world_keeper_ai_woke(wk->slot, days_alone); /* its life while it slept (world_keeper_ai.c) */
        } else
        if ((wk->state == WKSt_Active) && world_paged && !wake_all && !dm_is_match(dm_live_profile()))
        {
            /* no human near for a long time: back to sleep, so its ground can freeze and its slot be reused */
            if ((W.keeper_last_near[k] == 0) || world_crown_awake(wk->slot) || player_near_keeper(wk))
                W.keeper_last_near[k] = game.play_gameturn;
            else if (game.play_gameturn - W.keeper_last_near[k] > WORLD_KEEPER_SLEEP_TURNS)
            {
                wk->state = WKSt_Passive;
                SYNCLOG("World: keeper@%d,%d (player %d) goes back to sleep", (int)wk->id.start_cx, (int)wk->id.start_cy,
                    (int)wk->slot);
            }
        }
        if (((wk->state == WKSt_Passive) || (wk->state == WKSt_Destroyed)) && keeper_slot_unused(wk))
            keeper_release_slot(k);
    }
    /* rival pairs (world_rivals.c) wake and sleep together: their war goes on while either is awake (a human near either
       wakes both), and they go back to sleep together once no human has been near either for a long time */
    for (int k = 0; k < W.keeper_count; k++)
    {
        struct WorldKeeper *wk = &W.keepers[k];
        if (wk->state != WKSt_Active)
            continue;
        const int j = keeper_rival_index(k);
        if (j < 0)
            continue;
        struct WorldKeeper *rk = &W.keepers[j];
        if ((rk->state == WKSt_Passive) && rk->set_up && !rk->heart_frozen && (rk->slot >= 0))
        {
            const long days_alone = (keeper_alone_since[j] > 0) ? max(0L, world_day_number() - keeper_alone_since[j]) : 0;
            rk->state = WKSt_Active;
            W.keeper_last_near[j] = W.keeper_last_near[k];
            SYNCLOG("World: keeper@%d,%d (player %d) wakes up with its rival keeper@%d,%d (player %d)", (int)rk->id.start_cx,
                (int)rk->id.start_cy, (int)rk->slot, (int)wk->id.start_cx, (int)wk->id.start_cy, (int)wk->slot);
            world_keeper_ai_woke(rk->slot, days_alone);
        }
        if ((rk->state == WKSt_Active) && (W.keeper_last_near[j] != W.keeper_last_near[k]))
        {
            const GameTurn last = (game.play_gameturn - W.keeper_last_near[j] < game.play_gameturn - W.keeper_last_near[k]) ?
                W.keeper_last_near[j] : W.keeper_last_near[k];
            W.keeper_last_near[j] = W.keeper_last_near[k] = last;
        }
    }
}

/** A dungeon's "essential position" is where the game puts down a thing a Hand holds when it cannot be dropped where
 *  it was meant to go: a computer keeper's failed drop (player_comptask.c), the creatures a defeated keeper still held
 *  (power_hand.c). The game sets it at a level's start from the dungeon's rooms. An endless world's dungeons have no
 *  rooms then (theirs come with their chunks), so each got the middle of the map, and the world's origin moved that to
 *  the map's far corner: ground that is never loaded. A computer keeper that could not drop a creature where it wanted
 *  left it there, off the map for good (found 2026-11-14: keepers whose creatures fought in a World Boss's arena
 *  carried more creatures to that fight, could not put them down on ground that is not theirs, and lost them; two
 *  keepers' creatures then fought each other in that corner). Every dungeon with a Dungeon Heart keeps its Heart's
 *  place instead, as a level's dungeon does. */
static void keep_essential_positions(void)
{
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
    {
        if ((p == PLAYER_GOOD) || (p == game.neutral_player_num))
            continue;
        struct Dungeon *dungeon = get_players_num_dungeon(p);
        const struct Thing *heartng = find_players_dungeon_heart(p);
        if (dungeon_invalid(dungeon) || !thing_exists(heartng))
            continue;
        dungeon->essential_pos.x.val = heartng->mappos.x.val;
        dungeon->essential_pos.y.val = heartng->mappos.y.val;
        dungeon->essential_pos.z.val = subtile_coord(0, 1);
    }
}

TbBool world_keeper_is_passive(PlayerNumber plyr_idx)
{
    if (!W.active || plyr_idx < 0 || plyr_idx >= PLAYERS_MAX)
        return false;
    const int entry = W.keeper_slot[plyr_idx];
    if (entry >= 0)
        return entry && W.keepers[entry - 1].state == WKSt_Passive;
    for (int k = 0; k < W.keeper_count; k++)
        if ((W.keepers[k].slot == plyr_idx) && (W.keepers[k].state == WKSt_Passive))
            return true;
    return false;
}

uint64_t world_seed(void)
{
    return W.seed;
}

int world_biome_at_engine_slab(MapSlabCoord slb_x, MapSlabCoord slb_y)
{
    if (!W.active || (W.gen == NULL))
        return 0;
    return wg_biome_at(W.gen, world_slab_x_of(slb_x), world_slab_y_of(slb_y));
}

const struct DmArena *dm_current_arena(void)
{
    if (!dm_match_active()) return NULL;
    return dm_room.active ? &dm_room.arena : dm_arena(dm_live_realms());
}

void world_slab_to_world(MapSlabCoord slb_x, MapSlabCoord slb_y, int64_t *wx, int64_t *wy)
{
    *wx = world_slab_x_of(slb_x);
    *wy = world_slab_y_of(slb_y);
}

/** Test hooks (Strays): the engine slab 6 chunks east of the start, with its chunks loaded. */
TbBool world_test_stray_spot(MapSlabCoord *sx, MapSlabCoord *sy)
{
    if (W.gen == NULL)
        return false;
    struct WgStructRef start;
    wg_start_ref(W.gen, &start);
    *sx = (MapSlabCoord)engine_slab_x(start.heart_x + 6 * WG_CHUNK);
    *sy = (MapSlabCoord)engine_slab_y(start.heart_y);
    world_load_chunks_round(*sx, *sy, 0);
    return true;
}

static void cm_unload_chunk(int64_t cx, int64_t cy);
static void cm_after_changes(void);
/** Test hooks (Strays): the chunk holding an engine slab freezes at once (as the chunk manager freezes one). */
void world_test_stray_freeze(MapSlabCoord sx, MapSlabCoord sy)
{
    cm_unload_chunk(floor_div(world_slab_x_of(sx), WORLD_CHUNK_SLABS), floor_div(world_slab_y_of(sy), WORLD_CHUNK_SLABS));
    cm_after_changes();
}

TbBool world_player_heart_loaded(void)
{
    return world_human_heart_loaded(PLAYER0);
}

TbBool world_human_heart_loaded(PlayerNumber plyr_idx)
{
    return W.active && (plyr_idx >= 0) && (plyr_idx < PLAYERS_MAX) && !pmask_has(W.player_heart_frozen, plyr_idx);
}

TbBool world_pays_at_nearest_treasury(PlayerNumber plyr_idx)
{
    if (!W.active)
        return false;
    struct Dungeon *dungeon = get_players_num_dungeon(plyr_idx);
    return !dungeon_invalid(dungeon) && (dungeon->total_money_owned > 0);
}

/******************************************************************************/
/* Portals and the creature limit */

static struct WorldPortal *portal_at(int64_t wx, int64_t wy)
{
    for (int i = 0; i < W.portal_count; i++)
    {
        int64_t dx = W.portals[i].x - wx, dy = W.portals[i].y - wy;
        if ((dx >= -2) && (dx <= 2) && (dy >= -2) && (dy <= 2))
            return &W.portals[i];
    }
    return NULL;
}

static struct WorldPortal *portal_add(int64_t wx, int64_t wy)
{
    if (W.portal_count >= W.portal_cap)
    {
        if (W.portal_cap >= WORLD_MAX_PORTALS)
            return NULL;
        int cap = (W.portal_cap > 0) ? W.portal_cap * 2 : 32;
        struct WorldPortal *grown = (struct WorldPortal *)realloc(W.portals, sizeof(struct WorldPortal) * (size_t)cap);
        if (grown == NULL)
            return NULL;
        W.portals = grown;
        W.portal_cap = cap;
    }
    struct WorldPortal *p = &W.portals[W.portal_count++];
    p->x = wx;
    p->y = wy;
    p->owner = -1;
    p->seen = 0;
    p->last_owner = -1;
    return p;
}

TbBool world_can_recruit_neutral(PlayerNumber p, const struct Thing *neutral)
{
    if (!world_mode_active() || creature_kind_is_for_dungeon_diggers_list(p, neutral->model) || world_can_recruit(p))
        return true;
    if (p < 0 || p >= PLAYERS_MAX || W.neutral_notice[p] || !world_player_is_human(p))
        return false;

    const struct Dungeon *d = get_players_num_dungeon(p);
    if (dungeon_invalid(d))
        return false;
    /* One HUD line covers the whole group, including other scouts and Heart checks. */
    W.neutral_notice[p] = max(1, game.play_gameturn);
    char msg[sizeof(game.messages[0].text)];
    if (world_army_has_space(p))
        world_misdeeds_tell(p, "Last slot reserved for a captive. Neutrals need another.");
    else
    {
        snprintf(msg, sizeof(msg), "Dungeon full (%d/%d). Make room for neutral creatures.",
            (int)d->num_active_creatrs, (int)min(d->max_creatures_attracted, world_rules_creature_cap()));
        world_misdeeds_tell(p, msg);
    }
    return false;
}

/** Human and ordinary computer keepers use their own Portals, loaded or frozen.
 *  Losing one stops recruitment above the new limit. Existing armies stay intact. */
static void update_creature_limit(void)
{
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
    {
        if (!world_player_is_human(p) &&
            (!world_player_is_keeper(p) || undead_keeper(p) || world_rivals_is_rival(p)))
            continue;
        struct Dungeon *dungeon = get_players_num_dungeon(p);
        if (dungeon_invalid(dungeon))
            continue;
        int owned = 0;
        for (int i = 0; i < W.portal_count; i++)
            if (W.portals[i].owner == p)
                owned++;
        /* the first portal adds nothing (the user, 2026-11-15); 2026-12-17: 10, and 2 more for each portal after it, at
           most the Creature Cap (more portals at the cap add nothing) */
        const int limit = world_rules_creature_cap_with(owned);
        if (dungeon->max_creatures_attracted != limit)
        {
            if (p == PLAYER0)
                SYNCLOG("World: the player owns %d portals, creature limit %d", owned, limit);
            else
                SYNCLOG("World: player %d owns %d portals, creature limit %d", (int)p, owned, limit);
            dungeon->max_creatures_attracted = limit;
        }
        /* Losing sight of a neutral never rearms the notice. Require a free
         * slot and a cooldown so rapid changes at the cap stay quiet too. */
        if (W.neutral_notice[p] && game.play_gameturn >= W.neutral_notice[p] + 20 * 20 && world_can_recruit(p))
            W.neutral_notice[p] = 0;
    }
}

/******************************************************************************/
/* The portal a keeper's creatures come from (the user, 2026-11-22: "Creatures should always come from the 1st portal
   Player captures. The extra portals only serves to increase the max creature players can have. If the 1st portal is
   somehow lost, the game should use the portal nearest to the Player Dungeon Heart that was captured"). The first is
   the keeper's portal nearest its Heart when its first creature comes (its start portal); kept by the place (world
   slab), as rooms are made again when their chunk comes back. Saved: FPO1. */
struct SpawnPortal {
    int64_t x, y;   /* the first portal's middle, world slab */
    uint8_t state;  /* 0 none yet, 1 the first portal, 2 lost (the nearest to the Heart from now on), 3 the portal a
                       migration chose (world_migrate.c): the entrance, and the exit of leaving creatures */
};
static struct SpawnPortal spawn_portal[PLAYERS_MAX];

struct Room *world_spawn_portal(PlayerNumber p)
{
    if (!W.active || (p < 0) || (p >= PLAYERS_COUNT) || (p >= PLAYERS_MAX))
        return INVALID_ROOM;
    struct SpawnPortal *sp = &spawn_portal[p];
    const struct Thing *heart = find_players_dungeon_heart(p);
    struct Room *nearest = INVALID_ROOM;
    long best = LONG_MAX;
    for (long ri = 1; ri < ROOMS_COUNT; ri++)
    {
        struct Room *room = room_get(ri);
        if (!room_exists(room) || (room->owner != p) || !room_role_matches(room->kind, RoRoF_CrPoolSpawn))
            continue;
        long d = 0;
        if (thing_exists(heart))
        {
            const long dx = (long)room->central_stl_x - heart->mappos.x.stl.num, dy = (long)room->central_stl_y - heart->mappos.y.stl.num;
            d = dx * dx + dy * dy;
        }
        if (d < best)
        {
            best = d;
            nearest = room;
        }
    }
    /* The Heart moved (Move The Heart): only the portal nearest it, whatever was chosen before (the user, 2026-12-05:
       creatures still came through the other portals; a world migrated before the main portal existed kept its first
       portal, and a main portal not loaded or lost gave way to another) */
    if ((p < PLAYERS_MAX) && (game.world_migration[p].moved != 0) && room_exists(nearest))
        return nearest;
    if (sp->state == 0)
    {
        if (room_is_invalid(nearest))
            return INVALID_ROOM;
        sp->x = world_slab_x_of(subtile_slab(nearest->central_stl_x));
        sp->y = world_slab_y_of(subtile_slab(nearest->central_stl_y));
        sp->state = 1;
        SYNCLOG("World: player %d's creatures come from its first portal, at world slab (%ld,%ld)", (int)p, (long)sp->x, (long)sp->y);
        return nearest;
    }
    if ((sp->state == 1) || (sp->state == 3))
    {
        MapSlabCoord ex, ey;
        if (world_engine_slab(sp->x, sp->y, &ex, &ey))
        {
            struct Room *first = slab_room_get(ex, ey);
            if (room_exists(first) && (first->owner == p) && room_role_matches(first->kind, RoRoF_CrPoolSpawn))
                return first;
            sp->state = 2;
            SYNCLOG("World: player %d's first portal at world slab (%ld,%ld) is lost: its creatures come from the portal nearest "
                "its Heart from now on", (int)p, (long)sp->x, (long)sp->y);
        }
        /* (not loaded: the nearest one meanwhile) */
    }
    return nearest;
}

void world_spawn_portal_set_main(PlayerNumber p, const struct Room *room)
{
    if (!W.active || (p < 0) || (p >= PLAYERS_COUNT) || (p >= PLAYERS_MAX) || room_is_invalid(room))
        return;
    struct SpawnPortal *sp = &spawn_portal[p];
    sp->x = world_slab_x_of(subtile_slab(room->central_stl_x));
    sp->y = world_slab_y_of(subtile_slab(room->central_stl_y));
    sp->state = 3;
    SYNCLOG("World: player %d's main portal is at world slab (%ld,%ld) (its Heart moved beside it): its creatures come in and "
        "leave there", (int)p, (long)sp->x, (long)sp->y);
}

struct Room *world_leave_portal(struct Thing *creatng)
{
    if (!W.active || !thing_exists(creatng))
        return INVALID_ROOM;
    const PlayerNumber p = creatng->owner;
    if ((p < 0) || (p >= PLAYERS_COUNT) || (p >= PLAYERS_MAX) || ((spawn_portal[p].state != 3) && (game.world_migration[p].moved == 0)))
        return INVALID_ROOM;
    struct Room *room = world_spawn_portal(p);
    if (room_is_invalid(room) || !room_role_matches(room->kind, RoRoF_CrPoolLeave))
        return INVALID_ROOM;
    struct Coord3d pos;
    pos.x.val = subtile_coord_center(room->central_stl_x);
    pos.y.val = subtile_coord_center(room->central_stl_y);
    pos.z.val = 0;
    if (!creature_can_navigate_to(creatng, &pos, NavRtF_Default))
        return INVALID_ROOM; /* (cut off from it: the nearest portal, as before) */
    return room;
}

void world_spawn_portal_reset(PlayerNumber p)
{
    if ((p >= 0) && (p < PLAYERS_MAX))
        memset(&spawn_portal[p], 0, sizeof(spawn_portal[p]));
}

static void spawn_portal_reset_all(void)
{
    memset(spawn_portal, 0, sizeof(spawn_portal));
}

#pragma pack(1)
struct SpawnPortalSaved {
    uint32_t plyr;
    int64_t x, y;
    uint8_t state;
};
#pragma pack()

static size_t spawn_portal_save_size(void)
{
    size_t n = 0;
    for (int p = 0; p < PLAYERS_MAX; p++)
        n += (spawn_portal[p].state != 0) ? 1 : 0;
    return (n == 0) ? 0 : 4 + n * sizeof(struct SpawnPortalSaved);
}

static void spawn_portal_save(uint8_t *buf)
{
    uint32_t n = 0;
    uint8_t *at = buf + 4;
    for (int p = 0; p < PLAYERS_MAX; p++)
    {
        if (spawn_portal[p].state == 0)
            continue;
        struct SpawnPortalSaved s;
        s.plyr = (uint32_t)p;
        s.x = spawn_portal[p].x;
        s.y = spawn_portal[p].y;
        s.state = spawn_portal[p].state;
        memcpy(at, &s, sizeof(s));
        at += sizeof(s);
        n++;
    }
    memcpy(buf, &n, 4);
}

static TbBool spawn_portal_load(const uint8_t *buf, size_t len)
{
    spawn_portal_reset_all();
    if (len < 4)
        return false;
    uint32_t n;
    memcpy(&n, buf, 4);
    if (len < 4 + (size_t)n * sizeof(struct SpawnPortalSaved))
        return false;
    for (uint32_t i = 0; i < n; i++)
    {
        struct SpawnPortalSaved s;
        memcpy(&s, buf + 4 + i * sizeof(s), sizeof(s));
        if ((s.plyr < PLAYERS_MAX) && (s.state <= 3))
        {
            spawn_portal[s.plyr].x = s.x;
            spawn_portal[s.plyr].y = s.y;
            spawn_portal[s.plyr].state = s.state;
        }
    }
    return true;
}

/** Who owns each portal in the window now. Portals outside it keep the owner they had when their chunk left. */
static void update_portals(void)
{
    for (int i = 0; i < W.portal_count; i++)
        W.portals[i].seen = 0;
    for (long ri = 1; ri < ROOMS_COUNT; ri++)
    {
        struct Room *room = room_get(ri);
        if (!room_exists(room) || !room_role_matches(room->kind, RoRoF_CrPoolSpawn))
            continue;
        int64_t wx = world_slab_x_of(subtile_slab(room->central_stl_x));
        int64_t wy = world_slab_y_of(subtile_slab(room->central_stl_y));
        struct WorldPortal *p = portal_at(wx, wy);
        const TbBool known = (p != NULL);
        if (p == NULL)
            p = portal_add(wx, wy);
        if (p == NULL)
            continue;
        p->seen = 1;
        const int before = p->owner;
        p->owner = ((room->owner == game.neutral_player_num) || (room->owner >= PLAYERS_COUNT)) ? -1 : (int8_t)room->owner;
        /* a known portal changing hands to a player: captured (the server console's, and the player's record) */
        if (known && (p->owner >= 0) && (p->owner != before) && (p->owner != p->last_owner))
            world_player_portal_captured(p->owner, world_biome_at_subtile(room->central_stl_x, room->central_stl_y));
        if (p->owner >= 0)
            p->last_owner = p->owner;
    }
    for (int i = 0; i < W.portal_count; i++)
    {
        struct WorldPortal *p = &W.portals[i];
        int64_t ex = engine_slab_x(p->x), ey = engine_slab_y(p->y);
        /* gone from the loaded map without being frozen (destroyed): the window, or a loaded chunk */
        const TbBool loaded = world_paged ? (wp_page_of_slab((MapSlabCoord)ex, (MapSlabCoord)ey) != NULL)
            : ((ex >= 1) && (ex <= WORLD_WINDOW_SLABS - 2) && (ey >= 1) && (ey <= WORLD_WINDOW_SLABS - 2));
        if (!p->seen && loaded)
            p->owner = -1;
    }
    update_creature_limit();
}

/** Window chunks that must stay loaded: the boxes of awake keepers. */
TbBool world_player_owns_portal_in(PlayerNumber plyr_idx, uint32_t biome_mask)
{
    if (!W.active)
        return false;
    for (int i = 0; i < W.portal_count; i++)
    {
        const struct WorldPortal *p = &W.portals[i];
        if (p->owner != plyr_idx)
            continue;
        const int biome = world_biome_parent(world_biome_at_engine_slab((MapSlabCoord)engine_slab_x(p->x), (MapSlabCoord)engine_slab_y(p->y)));
        if ((biome >= 0) && (biome < 32) && ((biome_mask & (1u << biome)) != 0))
            return true;
    }
    return false;
}

static TbBool window_chunk_pinned(int lcx, int lcy)
{
    int64_t cx = W.origin_cx + lcx, cy = W.origin_cy + lcy;
    for (int k = 0; k < W.keeper_count; k++)
    {
        const struct WorldKeeper *wk = &W.keepers[k];
        if (wk->state != WKSt_Active)
            continue;
        if ((cx >= floor_div(wk->bbox_x1, WG_CHUNK)) && (cx <= floor_div(wk->bbox_x2, WG_CHUNK)) &&
            (cy >= floor_div(wk->bbox_y1, WG_CHUNK)) && (cy <= floor_div(wk->bbox_y2, WG_CHUNK)))
            return true;
    }
    return false;
}

/******************************************************************************/
/* Shifting */

static void world_log_dig_tasks(const char *when);

/** Before a shift: any task (of any player) on a slab that won't be in the window's chunks afterwards is
 *  removed, because the shift would otherwise clamp it onto the edge. clear_band has normally taken them all. */
static void drop_tasks_leaving_window(MapSlabCoord dslb_x, MapSlabCoord dslb_y)
{
    int dropped = 0;
    for (PlayerNumber p = 0; p < DUNGEONS_COUNT; p++)
    {
        struct Dungeon *dungeon = get_dungeon(p);
        if (dungeon_invalid(dungeon))
            continue;
        for (long i = min((long)dungeon->highest_task_number, (long)MAPTASKS_COUNT) - 1; i >= 0; i--)
        {
            struct MapTask *mtask = &dungeon->task_list[i];
            if (mtask->kind == 0)
                continue;
            MapSlabCoord sx = subtile_slab(stl_num_decode_x(mtask->coords)) - dslb_x;
            MapSlabCoord sy = subtile_slab(stl_num_decode_y(mtask->coords)) - dslb_y;
            if ((sx >= 1) && (sy >= 1) && (sx < game.map_tiles_x - 1) && (sy < game.map_tiles_y - 1))
                continue;
            remove_from_task_list(p, i);
            dropped++;
        }
    }
    if (dropped > 0)
        WARNLOG("World: dropped %d tasks that the shift would have put on the window's edge", dropped);
}

static void gold_rescan(void); /* (by gold_tick, below) */

static TbBool shift_window(int dcx, int dcy)
{
    if (world_paged)
        return false;
    if ((dcx == 0) && (dcy == 0))
        return false;
    update_portals();
    const TbClockMSec started = LbTimerClock();
    /* which window chunks leave */
    for (int lcy = 0; lcy < WORLD_WINDOW_CHUNKS; lcy++)
    {
        for (int lcx = 0; lcx < WORLD_WINDOW_CHUNKS; lcx++)
        {
            int nlcx = lcx - dcx, nlcy = lcy - dcy;
            TbBool stays = (nlcx >= 0) && (nlcx < WORLD_WINDOW_CHUNKS) && (nlcy >= 0) && (nlcy < WORLD_WINDOW_CHUNKS);
            if (!stays && window_chunk_pinned(lcx, lcy))
                return false;
        }
    }
    for (int lcy = 0; lcy < WORLD_WINDOW_CHUNKS; lcy++)
    {
        for (int lcx = 0; lcx < WORLD_WINDOW_CHUNKS; lcx++)
        {
            int nlcx = lcx - dcx, nlcy = lcy - dcy;
            TbBool stays = (nlcx >= 0) && (nlcx < WORLD_WINDOW_CHUNKS) && (nlcy >= 0) && (nlcy < WORLD_WINDOW_CHUNKS);
            if (!stays)
                freeze_window_chunk(lcx, lcy);
        }
    }
    /* the leaving band (and the frame next to it) loses rooms, tags, leftover things and columns */
    MapSlabCoord lx1 = 0, lx2 = game.map_tiles_x - 1, ly1 = 0, ly2 = game.map_tiles_y - 1;
    if (dcx > 0) lx2 = window_chunk_slab(min(dcx, WORLD_WINDOW_CHUNKS)) - 1;
    if (dcx < 0) lx1 = window_chunk_slab(max(WORLD_WINDOW_CHUNKS + dcx, 0));
    if (dcy > 0) ly2 = window_chunk_slab(min(dcy, WORLD_WINDOW_CHUNKS)) - 1;
    if (dcy < 0) ly1 = window_chunk_slab(max(WORLD_WINDOW_CHUNKS + dcy, 0));
    if (dcx != 0)
        clear_band(lx1, 0, lx2, game.map_tiles_y - 1);
    if (dcy != 0)
        clear_band(0, ly1, game.map_tiles_x - 1, ly2);
    /* the frame on the far side holds world slabs of the chunks coming in: release it too */
    const TbClockMSec t_frozen = LbTimerClock();
    if (dcx > 0) clear_band(game.map_tiles_x - 1, 0, game.map_tiles_x - 1, game.map_tiles_y - 1);
    if (dcx < 0) clear_band(0, 0, 0, game.map_tiles_y - 1);
    if (dcy > 0) clear_band(0, game.map_tiles_y - 1, game.map_tiles_x - 1, game.map_tiles_y - 1);
    if (dcy < 0) clear_band(0, 0, game.map_tiles_x - 1, 0);

    const TbClockMSec t_cleared = LbTimerClock();
    drop_tasks_leaving_window((MapSlabCoord)(dcx * WORLD_CHUNK_SLABS), (MapSlabCoord)(dcy * WORLD_CHUNK_SLABS));
    world_shift_state((MapSlabCoord)(dcx * WORLD_CHUNK_SLABS), (MapSlabCoord)(dcy * WORLD_CHUNK_SLABS));
    const TbClockMSec t_shifted = LbTimerClock();
    W.origin_cx += dcx;
    W.origin_cy += dcy;

    /* fill the chunks that came in */
    struct FillChunk list[WORLD_WINDOW_CHUNKS * WORLD_WINDOW_CHUNKS];
    int count = 0;
    for (int lcy = 0; lcy < WORLD_WINDOW_CHUNKS; lcy++)
    {
        for (int lcx = 0; lcx < WORLD_WINDOW_CHUNKS; lcx++)
        {
            int olcx = lcx + dcx, olcy = lcy + dcy;
            TbBool was_in = (olcx >= 0) && (olcx < WORLD_WINDOW_CHUNKS) && (olcy >= 0) && (olcy < WORLD_WINDOW_CHUNKS);
            if (was_in)
                continue;
            list[count].lcx = lcx;
            list[count].lcy = lcy;
            list[count].cd = chunk_data_for(W.origin_cx + lcx, W.origin_cy + lcy);
            if (list[count].cd != NULL)
                count++;
        }
    }
    const TbClockMSec t_loaded = LbTimerClock();
    fill_chunks(list, count);
    for (int c = 0; c < count; c++)
        free(list[c].cd);
    place_frame();
    const TbClockMSec t_filled = LbTimerClock();
    world_log_dig_tasks("after a shift");
    bind_hearts();
    setup_keepers();
    calculate_dungeon_area_scores();
    /* diggers' task stacks and the computers' gold lookups are rebuilt from the new map */
    for (PlayerNumber p = 0; p < DUNGEONS_COUNT; p++)
    {
        struct Dungeon *dungeon = get_dungeon(p);
        if (dungeon_invalid(dungeon))
            continue;
        dungeon->digger_stack_length = 0;
        dungeon->digger_stack_update_turn = 0;
    }
    {
        MapSubtlCoord bsx = game.map_subtiles_x, bsy = game.map_subtiles_y, bex = 0, bey = 0;
        for (int c = 0; c < count; c++)
        {
            MapSubtlCoord sx = window_chunk_slab(list[c].lcx) * STL_PER_SLB, sy = window_chunk_slab(list[c].lcy) * STL_PER_SLB;
            bsx = min(bsx, sx); bsy = min(bsy, sy);
            bex = max(bex, sx + CHUNK_STL - 1); bey = max(bey, sy + CHUNK_STL - 1);
        }
        if (count == 0) { bsx = bsy = bex = bey = 0; }
        world_shift_rebuild(bsx, bsy, bex, bey);
    }
    gold_rescan();
    const TbClockMSec t_rebuilt = LbTimerClock();
    SYNCLOG("World: shift timing: freeze %ld, clear %ld, move %ld, load/generate %ld, fill %ld, rebuild %ld ms",
        (long)(t_frozen - started), (long)(t_cleared - t_frozen), (long)(t_shifted - t_cleared),
        (long)(t_loaded - t_shifted), (long)(t_filled - t_loaded), (long)(t_rebuilt - t_filled));
    W.shifts++;
    W.last_shift_turn = game.play_gameturn;
    SYNCLOG("World: window moved by (%d,%d) chunks to origin (%d,%d) in %ld ms, %d chunks filled, %lu stored, %lu remembered",
        dcx, dcy, (int)W.origin_cx, (int)W.origin_cy, (long)(LbTimerClock() - started), count,
        (unsigned long)W.store.count, (unsigned long)W.memory.count);
    return true;
}

/** Where a user is looking: the possessed creature, or the dungeon camera. */
static TbBool user_view_slab(NetUserId user, MapSlabCoord *slb_x, MapSlabCoord *slb_y)
{
    struct UserState *ustate = get_user_state(user);
    if (ustate == NULL)
        return false;
    if ((get_user_view_type(user) == PVT_CreatureContrl) || (get_user_view_type(user) == PVT_CreaturePasngr))
    {
        struct Thing *thing = thing_get(ustate->controlled_thing_idx);
        if (thing_exists(thing))
        {
            const struct HellhoundMember *m = (user > SERVER_ID && user < MAX_NET_USERS) ? &game.hh_members[user] : NULL;
            *slb_x = m && m->carrier ? coord_slab(m->hand_x) : subtile_slab(thing->mappos.x.stl.num);
            *slb_y = m && m->carrier ? coord_slab(m->hand_y) : subtile_slab(thing->mappos.y.stl.num);
            return true;
        }
    }
    *slb_x = coord_slab(ustate->dungeon_camera.x);
    *slb_y = coord_slab(ustate->dungeon_camera.y);
    return true;
}

/** Where the local player is looking (the window follows it). */
static TbBool view_slab(MapSlabCoord *slb_x, MapSlabCoord *slb_y)
{
    return user_view_slab(get_my_user(), slb_x, slb_y);
}

/******************************************************************************/
/* The chunk manager (paged mode) */

#define CM_PERIOD 4              /* turns between passes */
#define CM_HEART_RADIUS 2        /* chunks round the heart (5x5): the start area and its portal stay reachable */
#define CM_CREATURE_RADIUS 1     /* round each of the player's creatures and each raid hero (3x3) */
#define CM_TERRITORY_RADIUS 1    /* round each chunk holding a slab the player owns: the ground ahead can be seen and dug */
#define CM_UNLOAD_TURNS 200      /* a chunk nobody has wanted for this long is frozen */
#define CM_LOAD_BUDGET 3         /* chunks loaded per pass */
#define WORLD_CREATURE_MARGIN 96 /* creature slots kept free for a chunk's creatures (a keeper's base, an outpost) */
#define CM_UNLOAD_BUDGET 2       /* chunks frozen per pass, and only in passes that loaded none (unloading can wait) */
#define CM_MARGIN_STL 6          /* navigation, ceilings and the minimap are refreshed this far round a chunk */
#define CM_LIGHT_MARGIN_STL 16   /* static light this far (the reach of the longest static light) */

static struct ChunkTable cm_wanted;  /* the world chunks wanted in this pass (keys only) */

struct CmCandidate {
    int64_t cx, cy, d;
};

static void table_clear(struct ChunkTable *t)
{
    for (uint32_t i = 0; i < t->cap; i++)
    {
        chunk_dispose(&t->slots[i]);
        memset(&t->slots[i], 0, sizeof(t->slots[i]));
    }
    t->count = 0;
}

static int64_t page_world_cx(const struct WorldPage *pg) { return (int64_t)pg->cx - WP_ORIGIN_SLB / WORLD_CHUNK_SLABS; }
static int64_t page_world_cy(const struct WorldPage *pg) { return (int64_t)pg->cy - WP_ORIGIN_SLB / WORLD_CHUNK_SLABS; }
static int32_t engine_chunk_of(int64_t wc) { return (int32_t)(wc + WP_ORIGIN_SLB / WORLD_CHUNK_SLABS); }

static void cm_want(int64_t wcx, int64_t wcy, int r)
{
    for (int dy = -r; dy <= r; dy++)
        for (int dx = -r; dx <= r; dx++)
            table_insert(&cm_wanted, (int32_t)(wcx + dx), (int32_t)(wcy + dy));
}

static void cm_want_world(int64_t wx, int64_t wy, int r)
{
    cm_want(floor_div(wx, WORLD_CHUNK_SLABS), floor_div(wy, WORLD_CHUNK_SLABS), r);
}

static void cm_want_subtile(MapSubtlCoord stl_x, MapSubtlCoord stl_y, int r)
{
    cm_want(floor_div(world_slab_x_of(subtile_slab(stl_x)), WORLD_CHUNK_SLABS),
            floor_div(world_slab_y_of(subtile_slab(stl_y)), WORLD_CHUNK_SLABS), r);
}

/* Chunks wanted soon: the ring round a place that loaded only its own chunk at once (a raid's landing; 2026-11-13: its
   nine chunks in one turn were a 30 to 70 ms turn, four fifths of it navigation, ceilings and light), and the rest of
   the 5x5 block round a new start's heart (a joiner's or a "Start again": the 25 at once were a 200 ms turn for
   everyone). They are wanted in every pass and go to the front of its queue, the nearer ring first, ahead of chunks
   nearer the home heart, until they are loaded or CM_SOON_TURNS have gone by. Not saved: after a load the creatures
   and the hearts there want the same chunks anyway. */
#define CM_SOON_MAX 96
#define CM_SOON_TURNS 400
#define CM_SOON_MATS 2
static struct CmSoon {
    int64_t cx, cy;
    GameTurn until;
    uint8_t ring;       /* 1: next to the chunk that came at once; 2: the ring beyond it (a new start's) */
    uint8_t mat_count;  /* Welcome Mats laid while the chunk was still to come (cm_soon_mats) */
    struct {
        int64_t sx, sy; /* the new start's heart, a world slab */
        int level;      /* what the enemies near it came down to */
    } mat[CM_SOON_MATS];
} cm_soon[CM_SOON_MAX];
static int cm_soon_n;

/** An entry's turn has not gone by, and it is this game's (one from a later turn than now is a game loaded since). */
static TbBool cm_soon_live(const struct CmSoon *s)
{
    return (game.play_gameturn <= s->until) && (s->until <= game.play_gameturn + CM_SOON_TURNS);
}

static struct CmSoon *cm_soon_find(int64_t cx, int64_t cy)
{
    for (int i = 0; i < cm_soon_n; i++)
        if ((cm_soon[i].cx == cx) && (cm_soon[i].cy == cy))
            return &cm_soon[i];
    return NULL;
}

/* Only schedule raw generation. The main thread still chooses whether and
 * when to load each chunk, and always checks for a saved record first. */
static void cm_request_fresh(int64_t cx, int64_t cy)
{
    if (wga_enabled() && !wp_page(engine_chunk_of(cx), engine_chunk_of(cy)) &&
        !chunk_apart(cx, cy) && !table_find(&W.store, (int32_t)cx, (int32_t)cy))
        wga_request((int32_t)cx, (int32_t)cy, true);
}

static void cm_request_square(int64_t cx, int64_t cy, int r, TbBool skip_first)
{
    if (!wga_enabled() || r < 0 || r > 3)
        return;
    for (int y = -r; y <= r; ++y)
        for (int x = -r; x <= r; ++x)
            if (!skip_first || x != -r || y != -r)
                cm_request_fresh(cx + x, cy + y);
}

/** The chunk's entry, made if it has none (NULL: the list is full). */
static struct CmSoon *cm_soon_add(int64_t cx, int64_t cy, int ring)
{
    struct CmSoon *s = cm_soon_find(cx, cy);
    if (s != NULL)
    {
        s->until = game.play_gameturn + CM_SOON_TURNS;
        s->ring = (uint8_t)min((int)s->ring, ring);
        return s;
    }
    if (cm_soon_n >= CM_SOON_MAX)
        return NULL;
    /* A staged arrival has lead time before the next chunk-manager pass. */
    cm_request_fresh(cx, cy);
    s = &cm_soon[cm_soon_n++];
    memset(s, 0, sizeof(*s));
    s->cx = cx;
    s->cy = cy;
    s->until = game.play_gameturn + CM_SOON_TURNS;
    s->ring = (uint8_t)ring;
    return s;
}

/** The chunk's ring when it is wanted soon (1 or 2); 0: it is not. */
static int cm_soon_ring(int64_t cx, int64_t cy)
{
    const struct CmSoon *s = cm_soon_find(cx, cy);
    return ((s != NULL) && cm_soon_live(s)) ? max((int)s->ring, 1) : 0;
}

/** A new start's chunk waits, CM_SOON_HOLD turns at most, while the start's research books are being worked out
 *  (world_books_ahead): made before that, a reward cave in it would ask the generator the whole question on the spot
 *  (44 ms). */
#define CM_SOON_HOLD 60
static TbBool cm_soon_held(int64_t cx, int64_t cy)
{
    const struct CmSoon *s = cm_soon_find(cx, cy);
    if ((s == NULL) || !cm_soon_live(s) || (s->mat_count == 0))
        return false;
    if ((GameTurn)(game.play_gameturn + CM_SOON_TURNS - s->until) > CM_SOON_HOLD)
        return false;
    for (int m = 0; (m < s->mat_count) && (m < CM_SOON_MATS); m++)
        if (!book_start_ready(s->mat[m].sx, s->mat[m].sy))
            return true;
    return false;
}

/** A chunk generated while it was still to come for a new start: the Welcome Mats laid meanwhile (circles_welcome_mat
 *  found it neither on the map nor in the store) bring its heroes and computer keepers' creatures down as they would
 *  have, had the chunk come with the start as it used to. As on the map: no imp, no tunneller, and only the ones
 *  above the mat's level. */
static void cm_soon_mats(int32_t cx, int32_t cy, struct WorldChunkData *cd)
{
    const struct CmSoon *s = cm_soon_find(cx, cy);
    if ((s == NULL) || (s->mat_count == 0) || !cm_soon_live(s))
        return;
    const double reach2 = (double)wg_circle_end(wg_options(W.gen), 1) * (double)wg_circle_end(wg_options(W.gen), 1);
    for (int m = 0; (m < s->mat_count) && (m < CM_SOON_MATS); m++)
    {
        const int level = s->mat[m].level;
        int lowered = 0;
        for (int t = 0; t < cd->thing_count; t++)
        {
            struct WorldThing *th = &cd->things[t];
            if ((th->oclass != TCls_Creature) || ((int)th->level <= level))
                continue;
            const TbBool keeper = (th->owner >= WOwn_Keeper0) && (th->owner < WOwn_HumanBase);
            if ((th->owner != WOwn_Heroes) && !keeper)
                continue;
            if ((game.conf.crtr_conf.model[th->model].model_flags & CMF_IsSpecDigger) != 0)
                continue;
            const double dx = (double)((int64_t)cx * WG_CHUNK + floor_div(th->x / COORD_PER_STL, STL_PER_SLB) - s->mat[m].sx);
            const double dy = (double)((int64_t)cy * WG_CHUNK + floor_div(th->y / COORD_PER_STL, STL_PER_SLB) - s->mat[m].sy);
            if (dx * dx + dy * dy > reach2)
                continue;
            th->level = (uint8_t)level;
            th->health = -1; /* full, at its new level */
            lowered++;
        }
        if (lowered > 0)
            SYNCLOG("World circles: chunk (%d,%d), come after the new start at world slab (%ld,%ld): %d enemies brought down "
                "to level %d", (int)cx, (int)cy, (long)s->mat[m].sx, (long)s->mat[m].sy, lowered, level);
    }
}

/** Drops the ones that are loaded or too old (or from a later turn than now: another game was loaded), and wants the
 *  rest. */
static void cm_soon_collect(void)
{
    int n = 0;
    for (int i = 0; i < cm_soon_n; i++)
    {
        const struct CmSoon s = cm_soon[i];
        if ((game.play_gameturn > s.until) || (s.until > game.play_gameturn + CM_SOON_TURNS) ||
            (wp_page(engine_chunk_of(s.cx), engine_chunk_of(s.cy)) != NULL))
            continue;
        table_insert(&cm_wanted, (int32_t)s.cx, (int32_t)s.cy);
        cm_soon[n++] = s;
    }
    cm_soon_n = n;
}

/* New starts made while the world runs whose ground is still coming (load_start_staged). */
#define START_COMING_MAX 32 /* (audit 2026-11-21: was 8; a ninth start at once never got its setup look round) */
static struct StartComing {
    PlayerNumber plyr;
    int64_t hx, hy;      /* its heart, a world slab */
    GameTurn made, until;
} start_coming[START_COMING_MAX];
static int start_coming_n;

void fill_in_explored_area(PlayerNumber plyr_idx, MapSubtlCoord stl_x, MapSubtlCoord stl_y);

/** A new start whose block is whole now (or that has waited CM_SOON_TURNS) shows its keeper what a start made with all
 *  its ground at once showed it: the open ground joined to its heart, its own ground and the rock, gold and portals of
 *  its block, and what its creatures see from where they stand. (The keeper's setup did all that the turn it joined,
 *  when only the heart's chunk was there.) */
static void starts_coming_check(void)
{
    int kept = 0;
    for (int i = 0; i < start_coming_n; i++)
    {
        const struct StartComing sc = start_coming[i];
        if (sc.until > game.play_gameturn + CM_SOON_TURNS)
            continue; /* from a later turn than now: another game was loaded */
        const int64_t ccx = floor_div(sc.hx, WG_CHUNK), ccy = floor_div(sc.hy, WG_CHUNK);
        int missing = 0;
        for (int dy = -CM_HEART_RADIUS; dy <= CM_HEART_RADIUS; dy++)
            for (int dx = -CM_HEART_RADIUS; dx <= CM_HEART_RADIUS; dx++)
                missing += (wp_page(engine_chunk_of(ccx + dx), engine_chunk_of(ccy + dy)) == NULL) ? 1 : 0;
        if ((missing > 0) && (game.play_gameturn <= sc.until))
        {
            start_coming[kept++] = sc;
            continue;
        }
        world_outpost_heart_here(sc.plyr); /* (every chunk that used to come before the heart has come) */
        struct PlayerInfo *player = get_player(sc.plyr);
        struct Thing *heartng = find_players_dungeon_heart(sc.plyr);
        if (!player_exists(player) || !thing_exists(heartng))
            continue;
        /* (a seat that started again elsewhere meanwhile: this is no longer its start) */
        if ((llabs((long long)(world_slab_x_of(subtile_slab(heartng->mappos.x.stl.num)) - sc.hx)) > 1) ||
            (llabs((long long)(world_slab_y_of(subtile_slab(heartng->mappos.y.stl.num)) - sc.hy)) > 1))
            continue;
        fill_in_explored_area(sc.plyr, heartng->mappos.x.stl.num, heartng->mappos.y.stl.num);
        for (int dy = -CM_HEART_RADIUS; dy <= CM_HEART_RADIUS; dy++)
        {
            for (int dx = -CM_HEART_RADIUS; dx <= CM_HEART_RADIUS; dx++)
            {
                if (wp_page(engine_chunk_of(ccx + dx), engine_chunk_of(ccy + dy)) == NULL)
                    continue;
                const MapSlabCoord sx0 = (MapSlabCoord)engine_slab_x((ccx + dx) * WG_CHUNK);
                const MapSlabCoord sy0 = (MapSlabCoord)engine_slab_y((ccy + dy) * WG_CHUNK);
                for (int c = 0; c < WG_CHUNK_CELLS; c++)
                    if (map_position_initially_explored_for_player(sc.plyr, sx0 + c % WG_CHUNK, sy0 + c / WG_CHUNK))
                        set_slab_explored(sc.plyr, sx0 + c % WG_CHUNK, sy0 + c / WG_CHUNK);
            }
        }
        init_keeper_map_exploration_by_creatures(player);
        SYNCLOG("World: player %d's start at world slab (%ld,%ld) has %s, %ld turns after it was made", (int)sc.plyr,
            (long)sc.hx, (long)sc.hy, (missing == 0) ? "all its ground" : "waited long enough for its ground",
            (long)(game.play_gameturn - sc.made));
    }
    start_coming_n = kept;
}

/** The chunks that must be loaded now. Only game state is read, so every machine and replay agrees. The camera
 *  isn't one of them: like players in Minecraft, the player's creatures load (and generate) the world. */
static void cm_collect_wanted(int64_t *home_cx, int64_t *home_cy)
{
    table_clear(&cm_wanted);
    *home_cx = floor_div(W.home_x, WORLD_CHUNK_SLABS);
    *home_cy = floor_div(W.home_y, WORLD_CHUNK_SLABS);
    /* The arena stays simulated even when no human has explored a remote base.
     * cm_want loads pages only. Visibility remains with each player's cm_view. */
    const struct DmArena *arena = dm_current_arena();
    if (arena)
    {
        const int64_t x = W.home_x + arena->left, y = W.home_y + arena->top;
        for (int64_t cy = floor_div(y, WG_CHUNK); cy <= floor_div(y + arena->side - 1, WG_CHUNK); ++cy)
            for (int64_t cx = floor_div(x, WG_CHUNK); cx <= floor_div(x + arena->side - 1, WG_CHUNK); ++cx)
                cm_want(cx, cy, 0);
        /* The finite board is the complete simulation. No roaming loads. */
        return;
    }
    if (!world_dormant(PLAYER0) && !game.world_migration[PLAYER0].moved && !residence_waking(PLAYER0))
        cm_want(*home_cx, *home_cy, CM_HEART_RADIUS);
    residence_want();
    cm_soon_collect();
    PlayerBitFlags humans = world_human_mask();
    /* party dungeons (2026-11-10): a co-op dungeon whose player is away keeps nothing loaded (no caretaker): it freezes,
       unless another player's creatures or ground keep its chunks */
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
        if (pmask_has(humans, p) && world_coop_seat_away(p))
            pmask_del(&humans, p);
    struct WgStructRef start;
    if (W.gen != NULL)
        wg_start_ref(W.gen, &start);
    /* the other human players' hearts (network games) */
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
    {
        if (!owner_in_mask(p, humans) || residence_waking(p))
            continue;
        if ((p == PLAYER0) && !seat_has_stamp(PLAYER0))
        {
            /* player 0 at the level's start: the home above, and its Heart wherever it stands now (Move The Heart
               carries it off: world_migrate.c) */
            struct Thing *h0 = find_players_dungeon_heart(PLAYER0);
            if (thing_exists(h0))
                cm_want_subtile(h0->mappos.x.stl.num, h0->mappos.y.stl.num, CM_HEART_RADIUS);
            continue;
        }
        struct Thing *heartng = find_players_dungeon_heart(p);
        if (thing_exists(heartng))
            cm_want_subtile(heartng->mappos.x.stl.num, heartng->mappos.y.stl.num, CM_HEART_RADIUS);
        else if ((W.gen != NULL) && (get_player(p)->victory_state == VicS_Undecided))
        {
            /* no heart, not defeated: its start couldn't load when it was made (the pools were full); it comes
               when there is room (nothing else would ever load it; audit 2026-11-09) */
            for (int n = W.stamp_count - 1; n >= 0; n--)
            {
                if (W.stamps[n].plyr != p)
                    continue;
                cm_want(floor_div(start.heart_x + W.stamps[n].dx, WORLD_CHUNK_SLABS),
                    floor_div(start.heart_y + W.stamps[n].dy, WORLD_CHUNK_SLABS), CM_HEART_RADIUS);
                break;
            }
        }
    }
    /* retreating raiders' landings stay while they walk back (they were frozen and loaded again, 9 a landing) */
    world_daynight_want_chunks(cm_want_world);
    world_misdeeds_want_chunks(cm_want_world); /* bodies waiting to be carried home */
    world_expedition_want_chunks(cm_want_world); /* the ground round each expedition (world_expedition.c) */
    world_circles_want_chunks(cm_want_world); /* (a test switch's dig front: world_circles.c) */
    world_setpiece_want_chunks(cm_want_world); /* (a test switch's revealed set piece: world_setpiece.c) */
    world_attract_want_chunks(cm_want_world); /* the main menu's scenery: the scene shown and the next (world_attract.c) */
    /* the human players' creatures and imps, and raid heroes (the creature list: the same set as a scan of every slot,
       in another order, which a table of keys doesn't mind) */
    const struct StructureList *creatures = get_list_for_thing_class(TCls_Creature);
    long cguard = 0;
    for (ThingIndex ci = creatures->index; (ci > 0) && (cguard++ <= (long)THINGS_COUNT);)
    {
        struct Thing *thing = thing_get(ci);
        if (thing_is_invalid(thing))
            break;
        ci = thing->next_of_class;
        if (!thing_exists(thing) || (thing->class_id != TCls_Creature) || thing_is_picked_up(thing))
            continue;
        if (thing->owner==game.neutral_player_num && W.gen_version>=WG_STRONGHOLDS_VERSION)
            world_sh_rescue_pages(thing,cm_want_world);
        /* A remote chamber must keep its reservation while the captor is playing. */
        if (creature_control_get_from_thing(thing)->creature_control_flags & CCFlg_AwaitingConversion)
        {
            const struct Room *room = get_room_thing_is_on(thing);
            if (room_exists(room) && owner_in_mask(room->owner, humans))
                cm_want_subtile(thing->mappos.x.stl.num, thing->mappos.y.stl.num, 1);
        }
        if (owner_in_mask(thing->owner, humans) || world_raid_hero(thing) || world_alarm_hero(thing))
            cm_want_subtile(thing->mappos.x.stl.num, thing->mappos.y.stl.num, CM_CREATURE_RADIUS);
        if (world_paged && owner_in_mask(thing->owner, humans))
            cm_view(thing->owner, thing->mappos.x.stl.num, thing->mappos.y.stl.num, CM_CREATURE_RADIUS);
    }
    /* and the ground round each human keeper's heart is shown to it (player 0's home too) */
    for (PlayerNumber p = 0; world_paged && (p < PLAYERS_COUNT); p++)
    {
        if (!owner_in_mask(p, humans))
            continue;
        const struct Thing *heartng = find_players_dungeon_heart(p);
        if (thing_exists(heartng))
            cm_view(p, heartng->mappos.x.stl.num, heartng->mappos.y.stl.num, CM_HEART_RADIUS);
    }
    /* awake keepers keep their whole box; one of the player's creatures within a keeper's threat radius loads its
       box, so that it is set up and wakes (update_keepers) */
    for (int k = 0; k < W.keeper_count; k++)
    {
        const struct WorldKeeper *wk = &W.keepers[k];
        if (wk->state == WKSt_Destroyed)
            continue;
        if ((wk->state != WKSt_Active) && !dm_is_match(dm_live_profile()) && !player_creature_near_keeper(wk, humans))
        {
            /* a rival pair's keeper whose rival is awake: its ground loads, so that it is set up and wakes as well */
            const int j = keeper_rival_index(k);
            if ((j < 0) || (W.keepers[j].state != WKSt_Active))
                continue;
        }
        for (int64_t cy = floor_div(wk->bbox_y1, WG_CHUNK); cy <= floor_div(wk->bbox_y2, WG_CHUNK); cy++)
            for (int64_t cx = floor_div(wk->bbox_x1, WG_CHUNK); cx <= floor_div(wk->bbox_x2, WG_CHUNK); cx++)
                table_insert(&cm_wanted, (int32_t)cx, (int32_t)cy);
    }
    /* the player's territory (any loaded chunk with a slab they own) and the chunks next to it, so that the ground
       just past the claimed area can always be seen and marked for digging, wherever the imps are; an awake computer
       keeper's too (2026-11-25: its tunnels out to the world's structures stopped where its box ended) */
    PlayerBitFlags diggers = humans;
    for (int k = 0; k < W.keeper_count; k++)
        if ((W.keepers[k].state == WKSt_Active) && (W.keepers[k].slot >= 0))
            pmask_add(&diggers, W.keepers[k].slot);
    for (struct WorldPage *pg = wp_first(); pg != NULL; pg = pg->next)
    {
        for (int i = 0; i < WP_CHUNK_SLAB_CELLS; i++)
        {
            if (owner_in_mask(slabmap_owner(&pg->slab[i]), diggers))
            {
                cm_want(page_world_cx(pg), page_world_cy(pg), CM_TERRITORY_RADIUS);
                break;
            }
        }
    }
    /* the human players' (and awake keepers') dig orders: their chunks stay until they are dug */
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
    {
        if (!owner_in_mask(p, diggers))
            continue;
        struct Dungeon *dungeon = get_dungeon(p);
        if (dungeon_invalid(dungeon))
            continue;
        for (long t = min((long)dungeon->highest_task_number, (long)MAPTASKS_COUNT) - 1; t >= 0; t--)
        {
            const struct MapTask *mtask = &dungeon->task_list[t];
            if (mtask->kind != 0)
                cm_want_subtile(stl_num_decode_x(mtask->coords), stl_num_decode_y(mtask->coords), 0);
        }
    }
}

/* The dungeons' areas follow the chunks that come and go (2026-11-09: calculate_dungeon_area_scores walked every
 * loaded slab after every change, 2.5 ms with 2,048 chunks). Around a chunk's load or freeze the areas are taken, and
 * set after to those plus or minus the chunk's slabs (what a whole count would give; filling or clearing the chunk
 * may itself add or take rooms' areas). A whole count every AREA_FULL_TURNS keeps them right; KFX_WORLD_AREACHECK=1
 * counts the whole world after every change and says when the two differ. */
#define AREA_FULL_TURNS 400 /* stock's own counting drifts a little (a room slab sold to claimed ground) */
static long area_tot0[PLAYERS_MAX], area_room0[PLAYERS_MAX];
static GameTurn area_next_full;

static void area_take(void)
{
    for (PlayerNumber p = 0; (p < PLAYERS_COUNT) && (p < PLAYERS_MAX); p++)
    {
        const struct Dungeon *dungeon = get_players_num_dungeon(p);
        area_tot0[p] = dungeon_invalid(dungeon) ? 0 : (long)dungeon->total_area;
        area_room0[p] = dungeon_invalid(dungeon) ? 0 : (long)dungeon->room_manage_area;
    }
}

/** The areas taken, plus (sign 1) or minus (-1) the parts given. */
static void area_set(const long *tot, const long *room, int sign)
{
    for (PlayerNumber p = 0; (p < PLAYERS_COUNT) && (p < PLAYERS_MAX); p++)
    {
        struct Dungeon *dungeon = get_players_num_dungeon(p);
        if (dungeon_invalid(dungeon))
            continue;
        dungeon->total_area = (unsigned short)max(0L, min(65535L, area_tot0[p] + sign * tot[p]));
        dungeon->room_manage_area = (short)max(0L, min(32767L, area_room0[p] + sign * room[p]));
    }
}

static void area_after_changes(void)
{
    static int check = -1;
    if (check < 0)
        check = (getenv("KFX_WORLD_AREACHECK") != NULL) ? 1 : 0;
    if (!check && (game.play_gameturn < area_next_full))
        return;
    area_next_full = game.play_gameturn + AREA_FULL_TURNS;
    area_take(); /* what the chunks' changes made of them */
    calculate_dungeon_area_scores();
    if (check)
    {
        static uint32_t counts, differ;
        counts++;
        for (PlayerNumber p = 0; (p < PLAYERS_COUNT) && (p < PLAYERS_MAX); p++)
        {
            const struct Dungeon *dungeon = get_players_num_dungeon(p);
            if (dungeon_invalid(dungeon))
                continue;
            if ((area_tot0[p] != (long)dungeon->total_area) || (area_room0[p] != (long)dungeon->room_manage_area))
            {
                differ++;
                if (differ <= 20)
                    SYNCLOG("Area check: player %d by chunks %ld/%ld, counted %d/%d (turn %lu)", (int)p, area_tot0[p], area_room0[p],
                        (int)dungeon->total_area, (int)dungeon->room_manage_area, (unsigned long)game.play_gameturn);
            }
        }
        if ((counts % 50) == 0)
            SYNCLOG("Area check: %u counts, %u players differed", (unsigned)counts, (unsigned)differ);
    }
}

/* The gold veins (for the computer keepers' digging) are found again at most every GOLD_TURNS after chunks changed
 * (2026-11-09: check_map_for_gold walked every loaded slab after every change, 3.9 ms with 2,048 chunks) */
#define GOLD_TURNS 100
static TbBool gold_dirty;
static GameTurn gold_next;

/* The computer keepers' can't-reach notes on gold veins (KeeperFX's dig-to-gold marks a vein its Imps can't get to,
 * player_interested 0x02, and goes for another) are kept across these re-scans: check_map_for_gold starts the table
 * afresh, so every 100 turns the note went and a keeper tried the same vein again (the user's play 2026-12-09: 43
 * "ComputerDig calls count (356) exceeds limit" lines, one vein 142 slabs off). By world slab, as long as KeeperFX
 * keeps its own (its re-check of the gold is every GOLD_DEMAND_CHECK_INTERVAL, 5000 turns). Not saved: the table a save
 * keeps brings them back at the first re-scan. */
#define GOLD_NOTES 128
#define GOLD_NOTE_TURNS 5000
#define GOLD_NOTE_R 2
struct GoldNote { int64_t wx, wy; GameTurn since; int plyr; };
static struct GoldNote gold_notes[GOLD_NOTES];
static int gold_note_n;

static TbBool gold_note_near(const struct GoldNote *gn, int64_t wx, int64_t wy)
{
    const int64_t dx = gn->wx - wx, dy = gn->wy - wy;
    return (dx >= -GOLD_NOTE_R) && (dx <= GOLD_NOTE_R) && (dy >= -GOLD_NOTE_R) && (dy <= GOLD_NOTE_R);
}

static void gold_rescan(void)
{
    const GameTurn now = game.play_gameturn;
    /* new notes: the table's that none of the kept ones (young or old) explains */
    for (long i = 0; i < GOLD_LOOKUP_COUNT; i++)
    {
        const struct GoldLookup *gl = &game.gold_lookup[i];
        if ((gl->flags & 0x01) == 0)
            continue;
        int64_t wx, wy;
        world_slab_to_world(subtile_slab(gl->stl_x), subtile_slab(gl->stl_y), &wx, &wy);
        for (int p = 0; p < PLAYERS_MAX; p++)
        {
            if ((gl->player_interested[p] & 0x02) == 0)
                continue;
            TbBool have = false;
            for (int k = 0; (k < gold_note_n) && !have; k++)
                have = (gold_notes[k].plyr == p) && gold_note_near(&gold_notes[k], wx, wy);
            if (have)
                continue;
            int at = gold_note_n;
            if (at >= GOLD_NOTES)
            {
                at = 0; /* (full: the oldest goes) */
                for (int k = 1; k < GOLD_NOTES; k++)
                    if (gold_notes[k].since < gold_notes[at].since)
                        at = k;
            } else
                gold_note_n++;
            gold_notes[at].wx = wx;
            gold_notes[at].wy = wy;
            gold_notes[at].since = now;
            gold_notes[at].plyr = p;
            SYNCLOG("World: player %d's computer can't reach the gold vein at world slab (%lld,%lld): noted for %d turns", p,
                (long long)wx, (long long)wy, GOLD_NOTE_TURNS);
        }
    }
    /* old ones go (KeeperFX tries the vein again, and notes it again if it still can't get there) */
    int n = 0;
    for (int k = 0; k < gold_note_n; k++)
        if ((now >= gold_notes[k].since) && ((GameTurnDelta)(now - gold_notes[k].since) < GOLD_NOTE_TURNS))
            gold_notes[n++] = gold_notes[k];
    gold_note_n = n;
    check_map_for_gold();
    for (long i = 0; (i < GOLD_LOOKUP_COUNT) && (gold_note_n > 0); i++)
    {
        struct GoldLookup *gl = &game.gold_lookup[i];
        if ((gl->flags & 0x01) == 0)
            continue;
        int64_t wx, wy;
        world_slab_to_world(subtile_slab(gl->stl_x), subtile_slab(gl->stl_y), &wx, &wy);
        for (int k = 0; k < gold_note_n; k++)
            if (gold_note_near(&gold_notes[k], wx, wy))
                gl->player_interested[gold_notes[k].plyr] |= 0x02;
    }
}

static void gold_tick(void)
{
    if (!gold_dirty || (game.play_gameturn < gold_next))
        return;
    gold_dirty = false;
    gold_next = game.play_gameturn + GOLD_TURNS;
    WORLD_PROF(WPS_CmGold, gold_rescan());
}

static int64_t cm_rf_us[4]; /* KFX_WORLD_CMTRACE: the last refresh's navigation, ceilings, light, minimap (us) */
/** Navigation, ceilings, static light and the minimap round a chunk that was loaded or freed. */
static void cm_refresh_span(int32_t ecx, int32_t ecy, int width)
{
    const MapSubtlCoord x1 = (MapSubtlCoord)ecx * CHUNK_STL, y1 = (MapSubtlCoord)ecy * CHUNK_STL;
    const MapSubtlCoord x2 = x1 + width * CHUNK_STL - 1, y2 = y1 + CHUNK_STL - 1;
    int64_t q0 = get_time_tick_ns();
    WORLD_PROF(WPS_RfNav, nav_refresh_area(x1 - CM_MARGIN_STL, y1 - CM_MARGIN_STL, x2 + CM_MARGIN_STL, y2 + CM_MARGIN_STL));
    int64_t q1 = get_time_tick_ns();
    cm_rf_us[0] = (q1 - q0) / 1000;
    WORLD_PROF(WPS_RfCeil, ceiling_partially_recompute_heights(x1 - CM_MARGIN_STL, y1 - CM_MARGIN_STL, x2 + CM_MARGIN_STL, y2 + CM_MARGIN_STL));
    q0 = get_time_tick_ns();
    cm_rf_us[1] = (q0 - q1) / 1000;
    WORLD_PROF(WPS_RfLight, light_stat_refresh_area(x1 - CM_LIGHT_MARGIN_STL, y1 - CM_LIGHT_MARGIN_STL, x2 + CM_LIGHT_MARGIN_STL, y2 + CM_LIGHT_MARGIN_STL));
    q1 = get_time_tick_ns();
    cm_rf_us[2] = (q1 - q0) / 1000;
    WORLD_PROF(WPS_RfPanel, panel_map_update(x1 - CM_MARGIN_STL, y1 - CM_MARGIN_STL, width * CHUNK_STL + 2 * CM_MARGIN_STL, CHUNK_STL + 2 * CM_MARGIN_STL));
    cm_rf_us[3] = (get_time_tick_ns() - q1) / 1000;
}

/* Test-only: merge contiguous same-row refreshes within this turn.
 * Triangulation order may affect paths. Keep disabled for ordinary games. */
static struct { int enabled, x, y, width; } cm_batch;
static void cm_flush_span(void)
{
    if (!cm_batch.width) return;
    int width = cm_batch.width;
    cm_batch.width = 0;
    int64_t t = get_time_tick_ns();
    cm_refresh_span(cm_batch.x, cm_batch.y, width);
    if (getenv("KFX_WORLD_CMTRACE"))
        SYNCLOG("CMTRACE B %d %ld nav %ld ceil %ld light %ld panel %ld", width,
            (long)((get_time_tick_ns()-t)/1000), (long)cm_rf_us[0], (long)cm_rf_us[1],
            (long)cm_rf_us[2], (long)cm_rf_us[3]);
}
static void cm_refresh_chunk(int32_t x, int32_t y)
{
    if (!cm_batch.enabled) {
        cm_refresh_span(x, y, 1);
        return;
    }
    if (cm_batch.width && (y != cm_batch.y || (x != cm_batch.x-1 && x != cm_batch.x+cm_batch.width)))
        cm_flush_span();
    if (!cm_batch.width) {
        cm_batch.x = x;
        cm_batch.y = y;
    }
    if (x < cm_batch.x) cm_batch.x = x;
    cm_batch.width++;
    memset(cm_rf_us, 0, sizeof(cm_rf_us));
}

/** After chunks came or went: what the window's shift rebuilt for the whole map, minus what cm_refresh_chunk did. */
static void cm_after_changes(void)
{
    bind_hearts();
    setup_keepers();
    WORLD_PROF(WPS_CmScores, area_after_changes()); /* the areas followed each chunk; a whole count now and then */
    for (PlayerNumber p = 0; p < DUNGEONS_COUNT; p++)
    {
        struct Dungeon *dungeon = get_dungeon(p);
        if (dungeon_invalid(dungeon))
            continue;
        /* a stack that points into ground that went is made again at once; new ground comes in at the next of the
           usual rebuilds (every 128 turns). Every dungeon rebuilt after every chunk change, each rebuild walking every
           loaded slab (audit 2026-11-09) */
        TbBool stale = !world_paged;
        for (int k = 0; (k < dungeon->digger_stack_length) && (k < DIGGER_TASK_MAX_COUNT) && !stale; k++)
        {
            const SubtlCodedCoords stl = dungeon->digger_stack[k].stl_num;
            const MapSubtlCoord sx = stl_num_decode_x(stl), sy = stl_num_decode_y(stl);
            stale = (wp_page((int32_t)(sx / CHUNK_STL), (int32_t)(sy / CHUNK_STL)) == NULL);
        }
        if (!stale)
            continue;
        dungeon->digger_stack_length = 0;
        dungeon->digger_stack_update_turn = 0;
    }
    gold_dirty = true; /* found again by gold_tick, at most every GOLD_TURNS */
    gold_tick();
    {
        const struct StructureList *creatures = get_list_for_thing_class(TCls_Creature);
        long cguard = 0;
        for (ThingIndex ci = creatures->index; (ci > 0) && (cguard++ <= (long)THINGS_COUNT);)
        {
            struct Thing *thing = thing_get(ci);
            if (thing_is_invalid(thing))
                break;
            ci = thing->next_of_class;
            if (!thing_exists(thing) || (thing->class_id != TCls_Creature))
                continue;
            struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
            if (!creature_control_invalid(cctrl))
                cctrl->arid.may_need_reroute = 1;
        }
    }
    game.map_changed_for_navigation = 1;
    me_pointed_at = INVALID_MAP_BLOCK; /* it may point into a freed page; the next frame finds it again */
}

static int cm_candidate_cmp(const void *a, const void *b)
{
    const struct CmCandidate *ca = (const struct CmCandidate *)a, *cb = (const struct CmCandidate *)b;
    if (ca->d != cb->d) return (ca->d < cb->d) ? -1 : 1;
    if (ca->cy != cb->cy) return (ca->cy < cb->cy) ? -1 : 1;
    if (ca->cx != cb->cx) return (ca->cx < cb->cx) ? -1 : 1;
    return 0;
}

/* KFX_WORLD_PROFILE: where the time of the chunk loads went since it was last read (world_load_chunks_round logs a
   burst's share of each: a raid's landing or a new start loads 9 or 25 chunks in one turn) */
static int64_t cm_ns_data, cm_ns_fill, cm_ns_refresh;

/* Test switch KFX_WORLD_CMTRACE=1 (streaming study, 2026-11-28): a line for every chunk the manager loads or freezes,
   with where its data came from and what each step cost (microseconds), for counting chunks that come and go. */
static TbBool cm_trace_on(void)
{
    static int on = -1;
    if (on < 0)
    {
        on = (getenv("KFX_WORLD_CMTRACE") != NULL) ? 1 : 0;
        if (on)
            SYNCLOG("CMTRACE sizes: page %u, chunk record (unpacked) %u, map block %u, slab %u, thing %u, creature control %u, "
                "game %u", (unsigned)sizeof(struct WorldPage), (unsigned)sizeof(struct WorldChunkData), (unsigned)sizeof(struct Map),
                (unsigned)sizeof(struct SlabMap), (unsigned)sizeof(struct Thing), (unsigned)sizeof(struct CreatureControl),
                (unsigned)sizeof(struct Game));
    }
    return on > 0;
}

/** Loads one world chunk into a new page. */
static void wdm_chunk_loaded(int32_t ecx, int32_t ecy);

static TbBool cm_load_chunk(int64_t cx, int64_t cy, uint32_t now)
{
    const int32_t ecx = engine_chunk_of(cx), ecy = engine_chunk_of(cy);
    struct WorldPage *pg = wp_create(ecx, ecy);
    if (pg == NULL)
        return false;
    pg->wanted_turn = now;
    struct FillChunk fc;
    fc.lcx = (int)(cx - W.origin_cx);
    fc.lcy = (int)(cy - W.origin_cy);
    const int64_t t0 = world_prof_now();
    const int64_t tr0 = cm_trace_on() ? get_time_tick_ns() : 0;
    WORLD_PROF(WPS_LdData, fc.cd = chunk_data_for((int32_t)cx, (int32_t)cy));
    const int64_t tr1 = cm_trace_on() ? get_time_tick_ns() : 0;
    if (fc.cd == NULL)
    {
        wp_free(ecx, ecy);
        return false;
    }
    const int64_t t1 = world_prof_now();
    area_take();
    WORLD_PROF(WPS_LdFill, fill_chunks(&fc, 1));
    free(fc.cd);
    {
        long tot[PLAYERS_MAX] = {0}, room[PLAYERS_MAX] = {0};
        dungeon_area_of_page(wp_page(ecx, ecy), tot, room);
        area_set(tot, room, 1);
    }
    const int64_t t2 = world_prof_now();
    const int64_t tr2 = cm_trace_on() ? get_time_tick_ns() : 0;
    cm_refresh_chunk(ecx, ecy);
    wdm_chunk_loaded(ecx, ecy); /* (dig marks held while it was away; marks on what can't be dug cleared) */
    if (tr0 != 0)
        SYNCLOG("CMTRACE L %ld %ld %c %ld %ld %ld nav %ld ceil %ld light %ld panel %ld", (long)cx, (long)cy, cm_data_source,
            (long)((tr1 - tr0) / 1000), (long)((tr2 - tr1) / 1000), (long)((get_time_tick_ns() - tr2) / 1000),
            (long)cm_rf_us[0], (long)cm_rf_us[1], (long)cm_rf_us[2], (long)cm_rf_us[3]);
    if (W.lair_wait_count > 0)
        lair_waits_process();
    if (t0 != 0)
    {
        cm_ns_data += t1 - t0;
        cm_ns_fill += t2 - t1;
        cm_ns_refresh += world_prof_now() - t2;
    }
    return true;
}

/** Freezes one loaded chunk into the store and frees its page. */
static void cm_unload_chunk(int64_t cx, int64_t cy)
{
    const int32_t ecx = engine_chunk_of(cx), ecy = engine_chunk_of(cy);
    TbBool stored;
    long area_tot[PLAYERS_MAX] = {0}, area_room[PLAYERS_MAX] = {0};
    area_take();
    dungeon_area_of_page(wp_page(ecx, ecy), area_tot, area_room);
    nav_defer_begin(); /* cm_refresh_chunk refreshes the chunk's navigation after */
    const int64_t tr0 = cm_trace_on() ? get_time_tick_ns() : 0;
    WORLD_PROF(WPS_FzRecord, stored = freeze_window_chunk((int)(cx - W.origin_cx), (int)(cy - W.origin_cy)));
    const int64_t after_record = tr0 ? get_time_tick_ns() : 0;
    const MapSlabCoord sx0 = (MapSlabCoord)ecx * WORLD_CHUNK_SLABS, sy0 = (MapSlabCoord)ecy * WORLD_CHUNK_SLABS;
    WORLD_PROF(WPS_FzClear, clear_band(sx0, sy0, sx0 + WORLD_CHUNK_SLABS - 1, sy0 + WORLD_CHUNK_SLABS - 1));
    const int64_t after_clear = tr0 ? get_time_tick_ns() : 0;
    {
        /* the area cm_refresh_chunk triangulates (nav_refresh_area: x1 .. x2 + 1, clamped to the map) */
        const long rx1 = max((long)ecx * CHUNK_STL - CM_MARGIN_STL, 2L), ry1 = max((long)ecy * CHUNK_STL - CM_MARGIN_STL, 2L);
        const long rx2 = min((long)ecx * CHUNK_STL + CHUNK_STL - 1 + CM_MARGIN_STL, (long)game.map_subtiles_x - 2) + 1;
        const long ry2 = min((long)ecy * CHUNK_STL + CHUNK_STL - 1 + CM_MARGIN_STL, (long)game.map_subtiles_y - 2) + 1;
        nav_defer_end(rx1, ry1, rx2, ry2);
    }
    const int64_t after_nav = tr0 ? get_time_tick_ns() : 0;
    if (!stored)
    {
        /* out of memory: the chunk goes back as it was (its record data is still in chunk_buf) and stays loaded */
        struct FillChunk fc;
        fc.lcx = (int)(cx - W.origin_cx);
        fc.lcy = (int)(cy - W.origin_cy);
        fc.cd = &chunk_buf;
        fill_chunks(&fc, 1);
        struct WorldPage *pg = wp_page(ecx, ecy);
        if (pg != NULL)
            pg->wanted_turn = (uint32_t)max((long)game.play_gameturn, 1L);
        area_set(area_tot, area_room, 0); /* the chunk is back as it was */
        cm_refresh_chunk(ecx, ecy);
        return;
    }
    wp_free(ecx, ecy);
    const int64_t after_free = tr0 ? get_time_tick_ns() : 0;
    area_set(area_tot, area_room, -1);
    const int64_t tr1 = cm_trace_on() ? get_time_tick_ns() : 0;
    cm_refresh_chunk(ecx, ecy);
    if (tr0 != 0)
        SYNCLOG("CMTRACE F %ld %ld %ld %ld nav %ld ceil %ld light %ld panel %ld", (long)cx, (long)cy, (long)((tr1 - tr0) / 1000),
            (long)((get_time_tick_ns() - tr1) / 1000), (long)cm_rf_us[0], (long)cm_rf_us[1], (long)cm_rf_us[2],
            (long)cm_rf_us[3]);
    if (tr0 != 0 && getenv("KFX_UNLOAD_TIMING"))
        SYNCLOG("Unload us %ld %ld record %ld clear %ld nav %ld free %ld area %ld", (long)cx, (long)cy,
            (long)((after_record - tr0)/1000), (long)((after_clear - after_record)/1000),
            (long)((after_nav - after_clear)/1000), (long)((after_free - after_nav)/1000), (long)((tr1 - after_free)/1000));
}

static int count_creatures_with_lairs(void)
{
    int n = 0;
    for (long i = 1; i < THINGS_COUNT; i++)
    {
        struct Thing *thing = thing_get(i);
        if (!thing_exists(thing) || (thing->class_id != TCls_Creature))
            continue;
        struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        if (!creature_control_invalid(cctrl) && (cctrl->lairtng_idx > 0))
            n++;
    }
    return n;
}

/** Test hook KFX_WORLD_LAIRTEST="<turn>[,1]": at that turn (or the first one after it) every chunk holding a lair or a
 *  creature with one (",1": only the lairs, so creatures elsewhere wait for them) but no dungeon heart freezes; the chunk manager loads the wanted ones again. Creatures with a lair are counted then and
 *  200 turns later. Only read in paged world levels. */
static void world_lair_test(void)
{
    static long test_turn = -2;
    static int totems_only = 0;
    if (test_turn == -2)
    {
        const char *v = getenv("KFX_WORLD_LAIRTEST");
        test_turn = (v != NULL) ? atol(v) : -1;
        totems_only = (v != NULL) && (strchr(v, ',') != NULL) && (atoi(strchr(v, ',') + 1) == 1);
    }
    static GameTurn fired_at = 0;
    if (test_turn < 0)
        return;
    if ((fired_at > 0) && (fired_at + 200 == game.play_gameturn))
        SYNCLOG("World lairtest: %d creatures have a lair 200 turns later, %d still waiting", count_creatures_with_lairs(),
            W.lair_wait_count);
    /* once, at the first turn from test_turn on (after a loaded save is bound) */
    if ((fired_at > 0) || (game.play_gameturn < (GameTurn)test_turn) || W.rebind_hearts || !world_paged)
        return;
    fired_at = game.play_gameturn;
    const int before = count_creatures_with_lairs();
    int64_t list[2 * 64];
    int n = 0;
    for (long i = 1; i < THINGS_COUNT; i++)
    {
        struct Thing *thing = thing_get(i);
        if (!thing_exists(thing) || thing_is_picked_up(thing))
            continue;
        TbBool pick = (thing->class_id == TCls_Object) && thing_is_lair_totem(thing);
        if ((thing->class_id == TCls_Creature) && !totems_only)
        {
            struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
            pick = !creature_control_invalid(cctrl) && (cctrl->lairtng_idx > 0);
        }
        if (!pick)
            continue;
        const int64_t cx = floor_div(world_slab_x_of(subtile_slab(thing->mappos.x.stl.num)), WORLD_CHUNK_SLABS);
        const int64_t cy = floor_div(world_slab_y_of(subtile_slab(thing->mappos.y.stl.num)), WORLD_CHUNK_SLABS);
        TbBool have = false;
        for (int k = 0; k < n; k++)
            have = have || ((list[2 * k] == cx) && (list[2 * k + 1] == cy));
        if (!have && (n < 64))
        {
            list[2 * n] = cx;
            list[2 * n + 1] = cy;
            n++;
        }
    }
    /* not the chunks of hearts */
    int frozen = 0;
    for (int k = 0; k < n; k++)
    {
        TbBool heart = false;
        for (long i = 1; (i < THINGS_COUNT) && !heart; i++)
        {
            struct Thing *thing = thing_get(i);
            if (!thing_exists(thing) || (thing->class_id != TCls_Object) || !thing_is_dungeon_heart(thing))
                continue;
            heart = (floor_div(world_slab_x_of(subtile_slab(thing->mappos.x.stl.num)), WORLD_CHUNK_SLABS) == list[2 * k]) &&
                    (floor_div(world_slab_y_of(subtile_slab(thing->mappos.y.stl.num)), WORLD_CHUNK_SLABS) == list[2 * k + 1]);
        }
        if (heart)
            continue;
        cm_unload_chunk(list[2 * k], list[2 * k + 1]);
        frozen++;
    }
    if (frozen > 0)
        cm_after_changes();
    SYNCLOG("World lairtest: %d creatures had a lair; %d of %d chunks with lairs frozen; %d now, %d waiting",
        before, frozen, n, count_creatures_with_lairs(), W.lair_wait_count);
}

/* A pass every CM_PERIOD turns decides what to load and freeze, as before (up to CM_LOAD_BUDGET loads, nearest the
 * heart first; up to CM_UNLOAD_BUDGET freezes, one in a pass that loads); they are done that turn and the next ones,
 * a turn stopping after CM_TURN_BUDGET_NS of them (2026-11-09 profile: a pass's three loads and a freeze in one turn
 * took up to 46 ms). One no longer due when its turn comes (loaded meanwhile, wanted again) is passed over. */
#define CM_TURN_BUDGET_NS 5000000
static struct CmCandidate cm_load_q[CM_LOAD_BUDGET], cm_freeze_q[CM_UNLOAD_BUDGET];
static int cm_load_n, cm_load_i, cm_freeze_n, cm_freeze_i, cm_last_ncand;

/* Loading a save rebuilds whole islands, which can take more points than
 * refreshing the same ground one chunk at a time. Keep the last eighth of
 * both pools available for that rebuild, digging and other terrain changes. */
_Static_assert(TRIANLGLES_COUNT >= 2 * POINTS_COUNT, "navigation pools out of balance");
#define CM_POINT_LIMIT (POINTS_COUNT - POINTS_COUNT / 8)
#define CM_TRIANGLE_LIMIT (TRIANLGLES_COUNT - TRIANLGLES_COUNT / 8)

static TbBool cm_room_for_more(void)
{
    return (game.synced_free_things_count > 2 * WORLD_MAX_THINGS_PER_CHUNK) &&
        (count_Triangles < CM_TRIANGLE_LIMIT) && (count_Points < CM_POINT_LIMIT) &&
        (game.thing_lists[TngList_Creatures].count < CREATURES_COUNT - WORLD_CREATURE_MARGIN);
}

/* An optional Expedition can briefly keep a 3x3 area in addition to
 * ordinary traffic. Stop dispatching scouts well before the hard limit. */
TbBool world_stream_can_scout(void)
{
    return W.active && cm_room_for_more() && cm_load_i>=cm_load_n &&
        game.synced_free_things_count>10*WORLD_MAX_THINGS_PER_CHUNK &&
        count_Triangles<TRIANLGLES_COUNT-6000 && count_Points<POINTS_COUNT-3000;
}

static void cm_plan_pass(uint32_t now)
{
    cm_load_n = cm_load_i = cm_freeze_n = cm_freeze_i = 0;
    int64_t hcx, hcy;
    WORLD_PROF(WPS_CmCollect, cm_collect_wanted(&hcx, &hcy));
    /* wanted chunks: loaded ones are kept, the others are candidates, nearest the heart first */
    struct CmCandidate *cand = (struct CmCandidate *)malloc(sizeof(struct CmCandidate) * (cm_wanted.count + 1));
    int ncand = 0;
    for (uint32_t i = 0; (cand != NULL) && (i < cm_wanted.cap); i++)
    {
        const struct ChunkSlot *s = &cm_wanted.slots[i];
        if (!s->used)
            continue;
        struct WorldPage *pg = wp_page(engine_chunk_of(s->cx), engine_chunk_of(s->cy));
        if (pg != NULL)
        {
            pg->wanted_turn = now;
            continue;
        }
        cand[ncand].cx = s->cx;
        cand[ncand].cy = s->cy;
        /* (the chunks round a landing or a new start that came in alone go first, the nearer ring before the farther:
           cm_soon) */
        const int ring = cm_soon_ring(s->cx, s->cy);
        if ((ring > 0) && cm_soon_held(s->cx, s->cy))
            continue; /* a new start's, waiting a few turns for the start's research books */
        cand[ncand].d = (ring > 0) ? (int64_t)ring - 1000 : (s->cx - hcx) * (s->cx - hcx) + (s->cy - hcy) * (s->cy - hcy);
        ncand++;
    }
    /* room for another chunk: up to WORLD_MAX_THINGS_PER_CHUNK things, and about 100 triangles and 50 points of the
       navigation mesh (both fixed pools). Short of room, nothing loads (creation would fail silently and those
       things would be gone at the next freeze); freezing goes on and makes room. */
    const TbBool room_for_more = cm_room_for_more();
    if ((ncand > 0) && !room_for_more)
    {
        static GameTurn last_warned = 0;
        if ((last_warned == 0) || (game.play_gameturn >= last_warned + 1000) || (game.play_gameturn < last_warned))
        {
            WARNLOG("World: no room to load more chunks: %d free things, %ld/%d triangles, %ld/%d points",
                (int)game.synced_free_things_count, (long)count_Triangles, TRIANLGLES_COUNT, (long)count_Points,
                POINTS_COUNT);
            last_warned = game.play_gameturn;
        }
    }
    if ((ncand > 0) && room_for_more)
    {
        qsort(cand, (size_t)ncand, sizeof(struct CmCandidate), cm_candidate_cmp);
        for (int i = 0; (i < ncand) && (cm_load_n < CM_LOAD_BUDGET); i++)
            cm_load_q[cm_load_n++] = cand[i];
        /* KFX_WORLD_GENAHEAD: this pass's loads after the first and the next passes' are made ahead (those with no
           record: the generator's part of their load) */
        for (int i = 1; wga_enabled() && (i < ncand) && (i < CM_LOAD_BUDGET + 12); i++)
            if (!chunk_apart(cand[i].cx, cand[i].cy) && (table_find(&W.store, (int32_t)cand[i].cx, (int32_t)cand[i].cy) == NULL))
                wga_request((int32_t)cand[i].cx, (int32_t)cand[i].cy, true);
    }
    free(cand);
    cm_last_ncand = ncand;
    /* chunks nobody has wanted for CM_UNLOAD_TURNS: freeze them (pages from a save or the level start count as
       wanted now) */
    for (struct WorldPage *pg = wp_first(); pg != NULL; pg = pg->next)
    {
        if (pg->wanted_turn == 0)
            pg->wanted_turn = now;
        /* in a pass that loaded, one may still freeze: with several players exploring every pass loaded, nothing
           froze, and the world grew to the pools' limits (audit 2026-11-09) */
        if ((cm_freeze_n < ((cm_load_n == 0) ? CM_UNLOAD_BUDGET : 1)) && (now - pg->wanted_turn >= CM_UNLOAD_TURNS))
        {
            cm_freeze_q[cm_freeze_n].cx = page_world_cx(pg);
            cm_freeze_q[cm_freeze_n].cy = page_world_cy(pg);
            cm_freeze_n++;
        }
    }
    if (cm_freeze_n == CM_UNLOAD_BUDGET)
        wga_yield_previews();
}

/** Test switch KFX_WORLD_CMBUDGET=<n>: a turn does at most n queued chunk loads and freezes, counted, instead of
 *  stopping after CM_TURN_BUDGET_NS of wall-clock time. With the time budget the turn a chunk comes in or goes
 *  depends on how fast the machine (or the build) is, so two runs of one world differ and a replay of a chunked
 *  world goes out of sync; with the count they are the same on every machine. 0 or unset: the time budget. */
static int cm_count_budget(void)
{
    static int budget = -1;
    if (budget < 0)
    {
        const char *v = getenv("KFX_WORLD_CMBUDGET");
        budget = (v != NULL) ? max(0, atoi(v)) : 0;
    }
    return budget;
}

/* Counted budgets (audit 2026-11-21: a replay of a chunked world went out of sync, because the turn a chunk came in or
   a start's books were ready depended on the wall clock). A turn does at most `ops` queued chunk loads and freezes and
   `steps` book steps. The counts for the next turn are worked out from this machine's timing at the end of a turn
   (wrb_plan_next) and go into the replay when they change; a replay uses the recorded ones. Both are the same game. */
#define WRB_DEFAULT_OPS 2
#define WRB_DEFAULT_STEPS 16
#define WRB_PENDING 8
static struct { GameTurn turn; uint16_t ops, steps; } wrb_pending[WRB_PENDING];
static int wrb_pending_n;
static uint16_t wrb_ops = WRB_DEFAULT_OPS, wrb_steps = WRB_DEFAULT_STEPS; /* from the turn the last change took effect */
static GameTurn wrb_last_turn;
static int64_t wrb_op_ns = 4000000, wrb_step_ns = 100000; /* this machine's cost of one, averaged */

/** From the replay: from turn `turn` on, these counts (replay.c, LTK_WorldBudget). */
void world_replay_budget_set(uint32_t turn, uint16_t ops, uint16_t steps)
{
    if (wrb_pending_n >= WRB_PENDING)
        return;
    wrb_pending[wrb_pending_n].turn = (GameTurn)turn;
    wrb_pending[wrb_pending_n].ops = (uint16_t)max(1, (int)ops);
    wrb_pending[wrb_pending_n].steps = (uint16_t)max(1, (int)steps);
    wrb_pending_n++;
}

/** The counts of this turn (changes due now taken in; a new world or an earlier turn: the defaults again). */
static void wrb_current(void)
{
    if (game.play_gameturn < wrb_last_turn)
    {
        wrb_ops = WRB_DEFAULT_OPS;
        wrb_steps = WRB_DEFAULT_STEPS;
    }
    wrb_last_turn = game.play_gameturn;
    int keep = 0;
    for (int i = 0; i < wrb_pending_n; i++)
    {
        if (wrb_pending[i].turn <= game.play_gameturn)
        {
            wrb_ops = wrb_pending[i].ops;
            wrb_steps = wrb_pending[i].steps;
        } else
            wrb_pending[keep++] = wrb_pending[i];
    }
    wrb_pending_n = keep;
}

/** At a turn's end: the next turn's counts from this machine's timing (not in a replay: it has them). */
static void wrb_plan_next(void)
{
    if (replay.load_enable)
        return;
    const int ops = (int)max(1L, min(32L, (long)(CM_TURN_BUDGET_NS / max(wrb_op_ns, (int64_t)1))));
    int steps = (int)max(1L, min(4096L, (long)(3000000 / max(wrb_step_ns, (int64_t)1))));
    int p2 = 1;
    while (p2 * 2 <= steps)
        p2 *= 2;
    steps = p2; /* (powers of two: fewer changes to record) */
    if ((ops == wrb_ops) && (steps == wrb_steps) && (wrb_pending_n == 0))
        return;
    wrb_pending_n = 0;
    world_replay_budget_set((uint32_t)(game.play_gameturn + 1), (uint16_t)ops, (uint16_t)steps);
    replay_record_world_budget((uint32_t)(game.play_gameturn + 1), (uint16_t)ops, (uint16_t)steps);
}

/* Sight of Evil can outlive the last creature on a distant page.
 * Freezing its object leaves the dungeon pointing at a reusable Thing
 * index. Keep only existing pages under a live eye, even if a freeze
 * was already queued when the Keeper cast it. Never load a page here. */
static TbBool cm_under_sight(int64_t cx, int64_t cy)
{
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; ++p)
    {
        const struct Dungeon *d = get_dungeon(p);
        if (dungeon_invalid(d) || !d->sight_casted_thing_idx || world_coop_seat_away(p))
            continue;
        const struct Thing *eye = thing_get(d->sight_casted_thing_idx);
        if (!thing_exists(eye) || eye->class_id != TCls_Object || eye->model != ObjMdl_PowerSight || eye->owner != p)
            continue;
        const int64_t x = world_slab_x_of(subtile_slab(eye->mappos.x.stl.num)) - cx * WORLD_CHUNK_SLABS;
        const int64_t y = world_slab_y_of(subtile_slab(eye->mappos.y.stl.num)) - cy * WORLD_CHUNK_SLABS;
        const int r = (MAX_SOE_RADIUS + STL_PER_SLB - 1) / STL_PER_SLB;
        if (x >= -r && x < WORLD_CHUNK_SLABS + r && y >= -r && y < WORLD_CHUNK_SLABS + r)
            return true;
    }
    return false;
}

static void cm_do_queued(uint32_t now, int *loaded, int *ngone)
{
    const int64_t t0 = get_time_tick_ns();
    /* Scenery has a full glide to prepare its next location, and no replay. */
    const int count_budget = (cm_count_budget() > 0) ? cm_count_budget() :
        (world_attract_scenery() ? 1 : (int)wrb_ops);
    static int batch_test = -1;
    if (batch_test < 0) batch_test = getenv("KFX_WORLD_BATCH") && atoi(getenv("KFX_WORLD_BATCH"));
    cm_batch.enabled = batch_test && !network_is_active() && !replay.load_enable && cm_count_budget() > 0;
    while ((cm_load_i < cm_load_n) || (cm_freeze_i < cm_freeze_n))
    {
        if (*loaded + *ngone >= count_budget)
            break;
        if (cm_load_i < cm_load_n)
        {
            const struct CmCandidate c = cm_load_q[cm_load_i++];
            if (wp_page(engine_chunk_of(c.cx), engine_chunk_of(c.cy)) != NULL)
                continue;
            TbBool ok = cm_room_for_more();
            if (ok)
                WORLD_PROF(WPS_CmLoad, ok = cm_load_chunk(c.cx, c.cy, now));
            if (!ok)
            {
                cm_load_i = cm_load_n; /* as a pass's loading stopped at a failure */
                continue;
            }
            (*loaded)++;
        } else
        {
            const struct CmCandidate c = cm_freeze_q[cm_freeze_i++];
            struct WorldPage *pg = wp_page(engine_chunk_of(c.cx), engine_chunk_of(c.cy));
            if ((pg == NULL) || (now - pg->wanted_turn < CM_UNLOAD_TURNS))
                continue;
            if (cm_under_sight(c.cx, c.cy))
            {
                pg->wanted_turn = now;
                continue;
            }
            cm_flush_span();
            cm_batch.enabled = 0;
            update_portals(); /* portal owners are remembered when their chunk freezes */
            WORLD_PROF(WPS_CmFreeze, cm_unload_chunk(c.cx, c.cy));
            (*ngone)++;
        }
    }
    cm_batch.enabled = 0;
    cm_flush_span();
    /* Crossing into the next row or column exposes three chunks, a
     * diagonal exposes five and spans two passes. After serving this pass
     * (both passes already requested), prepare each exposed edge. Skip
     * large backlogs. This neither creates pages nor bypasses the store. */
    if (*loaded && cm_load_i == cm_load_n && cm_last_ncand <= 2 * CM_LOAD_BUDGET && wga_enabled())
    {
        for (int i = 0; i < cm_load_n; ++i)
        {
            const int64_t x = cm_load_q[i].cx, y = cm_load_q[i].cy;
            if (!wp_page(engine_chunk_of(x), engine_chunk_of(y)))
                continue;
            cm_request_fresh(x - 1, y);
            cm_request_fresh(x + 1, y);
            cm_request_fresh(x, y - 1);
            cm_request_fresh(x, y + 1);
        }
    }
    if (*loaded + *ngone > 0)
    {
        const int64_t each = (get_time_tick_ns() - t0) / (*loaded + *ngone);
        wrb_op_ns = (3 * wrb_op_ns + each) / 4;
    }
}

/** Research books ahead (book_cave_guaranteed): a little of a start's answer every turn. A new start whose ground is
 *  still coming goes first and gets BOOKS_AHEAD_NS of the turn (its chunks wait for it: cm_soon_held); after that the
 *  level's own start and every seat's, the newest first, one square a turn. */
#define BOOKS_AHEAD_NS 3000000
static void world_books_ahead(void)
{
    static int cursor, cursor_stamps = -1;
    if ((W.gen == NULL) || !world_progress_books_active() || (world_progress_book_model() <= 0))
        return;
    for (int i = 0; i < start_coming_n; i++)
    {
        struct BookStart *b = book_start_of(start_coming[i].hx, start_coming[i].hy);
        if ((b == NULL) || b->ready)
            continue;
        /* counted steps (about BOOKS_AHEAD_NS of this machine's time; wrb_plan_next) */
        const int64_t t0 = get_time_tick_ns();
        int done = 0;
        while (done < (int)wrb_steps)
        {
            done++;
            if (book_start_step(b))
                break;
        }
        wrb_step_ns = (3 * wrb_step_ns + (get_time_tick_ns() - t0) / done) / 4;
        return;
    }
    if ((cursor_stamps != W.stamp_count) || (book_start_n == 0))
    {
        cursor = 0; /* a start was made or given up, or another world began: from the first again */
        cursor_stamps = W.stamp_count;
    }
    struct WgStructRef start;
    wg_start_ref(W.gen, &start);
    while (cursor <= W.stamp_count)
    {
        /* 0: the level's own start; 1 and up: the seats' starts, the newest first */
        int64_t xs, ys;
        world_start_at(&start, (cursor == 0) ? 0 : W.stamp_count + 1 - cursor, &xs, &ys);
        struct BookStart *b = book_start_of(xs, ys);
        if ((b != NULL) && !b->ready)
        {
            book_start_step(b);
            return;
        }
        cursor++;
    }
}

/* Test switch KFX_WORLD_ACTDUMP=<period> (streaming study, 2026-11-28): every period turns, logs/actdump_<turn>.txt
   lists what keeps ground loaded, in world slabs: creatures (C x y owner human), hearts (H x y owner), slabs owned
   by a player or a keeper (O x y owner), dig orders (D x y owner), awake keepers' boxes (K x1 y1 x2 y2) and the loaded
   chunks (P cx cy). For working out offline what other chunk sizes or shapes would keep loaded. */
static void world_actdump(void)
{
    static int period = -1;
    if (period < 0)
    {
        const char *v = getenv("KFX_WORLD_ACTDUMP");
        period = (v != NULL) ? max(1, atoi(v)) : 0;
    }
    if ((period == 0) || !world_paged || ((game.play_gameturn % (GameTurn)period) != 0))
        return;
    char name[96];
    snprintf(name, sizeof(name), "logs/actdump_%06lu.txt", (unsigned long)game.play_gameturn);
    FILE *f = fopen(name, "w");
    if (f == NULL)
        return;
    const PlayerBitFlags humans = world_human_mask();
    const struct StructureList *creatures = get_list_for_thing_class(TCls_Creature);
    long cguard = 0;
    for (ThingIndex ci = creatures->index; (ci > 0) && (cguard++ <= (long)THINGS_COUNT);)
    {
        struct Thing *thing = thing_get(ci);
        if (thing_is_invalid(thing))
            break;
        ci = thing->next_of_class;
        if (!thing_exists(thing) || (thing->class_id != TCls_Creature) || thing_is_picked_up(thing))
            continue;
        fprintf(f, "C %lld %lld %d %d\n", (long long)world_slab_x_of(subtile_slab(thing->mappos.x.stl.num)),
            (long long)world_slab_y_of(subtile_slab(thing->mappos.y.stl.num)), (int)thing->owner,
            (owner_in_mask(thing->owner, humans) || world_raid_hero(thing) || world_alarm_hero(thing)) ? 1 : 0);
    }
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
    {
        const struct Thing *h = find_players_dungeon_heart(p);
        if (thing_exists(h))
            fprintf(f, "H %lld %lld %d\n", (long long)world_slab_x_of(subtile_slab(h->mappos.x.stl.num)),
                (long long)world_slab_y_of(subtile_slab(h->mappos.y.stl.num)), (int)p);
        struct Dungeon *dungeon = get_dungeon(p);
        if (dungeon_invalid(dungeon))
            continue;
        for (long t = min((long)dungeon->highest_task_number, (long)MAPTASKS_COUNT) - 1; t >= 0; t--)
        {
            const struct MapTask *mtask = &dungeon->task_list[t];
            if (mtask->kind != 0)
                fprintf(f, "D %lld %lld %d\n", (long long)world_slab_x_of(subtile_slab(stl_num_decode_x(mtask->coords))),
                    (long long)world_slab_y_of(subtile_slab(stl_num_decode_y(mtask->coords))), (int)p);
        }
    }
    for (int k = 0; k < W.keeper_count; k++)
        if (W.keepers[k].state == WKSt_Active)
            fprintf(f, "K %lld %lld %lld %lld %d\n", (long long)W.keepers[k].bbox_x1, (long long)W.keepers[k].bbox_y1,
                (long long)W.keepers[k].bbox_x2, (long long)W.keepers[k].bbox_y2, (int)W.keepers[k].slot);
    for (struct WorldPage *pg = wp_first(); pg != NULL; pg = pg->next)
    {
        fprintf(f, "P %lld %lld\n", (long long)page_world_cx(pg), (long long)page_world_cy(pg));
        for (int i = 0; i < WP_CHUNK_SLAB_CELLS; i++)
        {
            const PlayerNumber o = slabmap_owner(&pg->slab[i]);
            if ((o == game.neutral_player_num) || (o == PLAYER_GOOD) || (o < 0) || (o >= PLAYERS_COUNT))
                continue;
            fprintf(f, "O %lld %lld %d\n", (long long)(page_world_cx(pg) * WORLD_CHUNK_SLABS + i % WP_CHUNK_SLABS),
                (long long)(page_world_cy(pg) * WORLD_CHUNK_SLABS + i / WP_CHUNK_SLABS), (int)o);
        }
    }
    fclose(f);
}

static void chunk_manager_turn(void)
{
    if (wga_enabled() && ((game.play_gameturn % 2000) == 0 ||
        ((game.play_gameturn % 100) == 0 && cm_trace_on())))
    {
        unsigned long rq, us, mk, dr;
        wga_stats(&rq, &us, &mk, &dr);
        SYNCLOG("World: generated ahead: %lu asked, %lu made, %lu used, %lu dropped", rq, mk, us, dr);
    }
    world_actdump();
    world_lair_test();
    if (start_coming_n > 0)
        starts_coming_check();
    world_books_ahead();
    const TbBool pass = ((game.play_gameturn % CM_PERIOD) == 0);
    if (!pass && (cm_load_i >= cm_load_n) && (cm_freeze_i >= cm_freeze_n))
    {
        gold_tick(); /* veins of changes before, when it is time */
        return;
    }
    const TbClockMSec started = LbTimerClock();
    const uint32_t now = (uint32_t)max((long)game.play_gameturn, 1L);
    if (pass)
        cm_plan_pass(now);
    int loaded = 0, ngone = 0;
    cm_do_queued(now, &loaded, &ngone);
    if (loaded + ngone == 0)
    {
        gold_tick(); /* veins of changes before, when it is time */
        return;
    }
    WORLD_PROF(WPS_CmAfter, cm_after_changes());
    long objects = -1, effgens = -1; /* counted with the profiler on (a scan of every thing slot) */
    if (world_prof_now() != 0)
    {
        objects = effgens = 0;
        for (long i = 1; i < THINGS_COUNT; i++)
        {
            const struct Thing *thing = thing_get(i);
            if (thing_exists(thing) && (thing->class_id == TCls_Object)) objects++;
            if (thing_exists(thing) && (thing->class_id == TCls_EffectGen)) effgens++;
        }
    }
    SYNCLOG("World: chunks: %d loaded, %d frozen (%d wanted, %d to load), %d in memory, %lu stored, %ld ms; mesh %ld/%d triangles, %ld/%d points; %ld objects, %ld effect generators",
        loaded, ngone, (int)cm_wanted.count, cm_last_ncand - loaded, wp_count(), (unsigned long)W.store.count,
        (long)(LbTimerClock() - started), (long)count_Triangles, TRIANLGLES_COUNT, (long)count_Points, POINTS_COUNT,
        objects, effgens);
}

int world_load_chunks_round_world(int64_t wx, int64_t wy, int r)
{
    if (!W.active)
        return 0;
    return world_load_chunks_round((MapSlabCoord)engine_slab_x(wx), (MapSlabCoord)engine_slab_y(wy), r);
}

int world_load_chunks_round_world_step(int64_t wx, int64_t wy, int r, int max_chunks)
{
    if (!W.active || !world_paged)
        return 0;
    const MapSlabCoord slb_x = (MapSlabCoord)engine_slab_x(wx);
    const MapSlabCoord slb_y = (MapSlabCoord)engine_slab_y(wy);
    const int64_t cx = floor_div(world_slab_x_of(slb_x), WORLD_CHUNK_SLABS);
    const int64_t cy = floor_div(world_slab_y_of(slb_y), WORLD_CHUNK_SLABS);
    const uint32_t now = (uint32_t)max((long)game.play_gameturn, 1L);
    int loaded = 0;
    int missing = 0;
    cm_request_square(cx, cy, r, true);
    for (int dy = -r; dy <= r; dy++)
    {
        for (int dx = -r; dx <= r; dx++)
        {
            if (wp_page(engine_chunk_of(cx + dx), engine_chunk_of(cy + dy)) != NULL)
                continue;
            if ((max_chunks > 0) && (loaded >= max_chunks))
            {
                missing++;
                continue;
            }
            if (!cm_room_for_more())
            {
                WARNLOG("World: no room for more chunks (things or navigation): %d left unloaded round (%d,%d)",
                    (2 * r + 1) * (2 * r + 1) - loaded, (int)cx, (int)cy);
                dy = r + 1;
                missing = 0;
                break;
            }
            if (cm_load_chunk(cx + dx, cy + dy, now))
                loaded++;
        }
    }
    if (loaded > 0)
        cm_after_changes();
    return missing;
}

int world_load_chunks_round(MapSlabCoord slb_x, MapSlabCoord slb_y, int r)
{
    if (!W.active || !world_paged)
        return 0;
    const int64_t cx = floor_div(world_slab_x_of(slb_x), WORLD_CHUNK_SLABS);
    const int64_t cy = floor_div(world_slab_y_of(slb_y), WORLD_CHUNK_SLABS);
    const uint32_t now = (uint32_t)max((long)game.play_gameturn, 1L);
    int loaded = 0;
    const int64_t burst_t0 = world_prof_now();
    cm_ns_data = cm_ns_fill = cm_ns_refresh = 0;
    /* The first missing corner is needed immediately. */
    cm_request_square(cx, cy, r, true);
    for (int dy = -r; dy <= r; dy++)
    {
        for (int dx = -r; dx <= r; dx++)
        {
            if (wp_page(engine_chunk_of(cx + dx), engine_chunk_of(cy + dy)) != NULL)
                continue;
            if (!cm_room_for_more())
            {
                WARNLOG("World: no room for more chunks (things or navigation): %d left unloaded round (%d,%d)",
                    (2 * r + 1) * (2 * r + 1) - loaded, (int)cx, (int)cy);
                dy = r + 1;
                break;
            }
            if (cm_load_chunk(cx + dx, cy + dy, now))
                loaded++;
        }
    }
    if (loaded > 0)
    {
        const int64_t after_t0 = world_prof_now();
        cm_after_changes();
        if (burst_t0 != 0)
            SYNCLOG("World profile: %d chunks loaded at once round world chunk (%ld,%ld): %.1f ms (their data %.1f, fill %.1f,"
                " navigation, ceilings and light %.1f, afterwards %.1f)", loaded, (long)cx, (long)cy,
                (double)(world_prof_now() - burst_t0) / 1e6, (double)cm_ns_data / 1e6, (double)cm_ns_fill / 1e6,
                (double)cm_ns_refresh / 1e6, (double)(world_prof_now() - after_t0) / 1e6);
    }
    return loaded;
}

int world_load_chunks_landing(MapSlabCoord slb_x, MapSlabCoord slb_y)
{
    if (!W.active || !world_paged)
        return 0;
    const int loaded = world_load_chunks_round(slb_x, slb_y, 0);
    const int64_t cx = floor_div(world_slab_x_of(slb_x), WORLD_CHUNK_SLABS);
    const int64_t cy = floor_div(world_slab_y_of(slb_y), WORLD_CHUNK_SLABS);
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++)
            if (((dx != 0) || (dy != 0)) && (wp_page(engine_chunk_of(cx + dx), engine_chunk_of(cy + dy)) == NULL))
                cm_soon_add(cx + dx, cy + dy, 1); /* (list full: the creatures there want them too, in the usual order) */
    return loaded;
}

int world_load_chunks_landing_world(int64_t wx, int64_t wy)
{
    if (!W.active)
        return 0;
    return world_load_chunks_landing((MapSlabCoord)engine_slab_x(wx), (MapSlabCoord)engine_slab_y(wy));
}

/******************************************************************************/
/* Reading slabs that may not be loaded (the day raids' landing search) */

static struct WgChunk peek_gen;

/** Is an engine slab on the live map: a loaded page, or inside the window's frame? */
static TbBool slab_is_live(int64_t x, int64_t y)
{
    if (world_paged)
        return wp_page_of_slab((MapSlabCoord)x, (MapSlabCoord)y) != NULL;
    return (x >= 1) && (y >= 1) && (x <= game.map_tiles_x - 2) && (y <= game.map_tiles_y - 2);
}

/** A chunk that isn't loaded, as world_read_slab_box sees it: from the cache, else the chunk store, else the
 *  generator (and then cached). *cd is a scratch record, allocated on first use (the caller frees it). */
static struct PeekEntry *peek_get(int64_t wcx, int64_t wcy, struct WorldChunkData **cd, int *stored, int *generated)
{
    static struct PeekEntry peek_scratch;
    if (peek_cache == NULL)
        peek_cache = (struct PeekEntry *)calloc(PEEK_CACHE_SIZE, sizeof(struct PeekEntry));
    struct PeekEntry *pe = (peek_cache != NULL) ? peek_cache_slot(wcx, wcy) : &peek_scratch;
    if (pe->valid && (pe->cx == wcx) && (pe->cy == wcy))
        return pe;
    pe->valid = 0;
    pe->cx = (int32_t)wcx;
    pe->cy = (int32_t)wcy;
    if (chunk_apart(wcx, wcy))
    {
        /* the world apart: rock */
        for (int k = 0; k < WG_CHUNK_CELLS; k++)
        {
            pe->kind[k] = SlbT_ROCK;
            pe->owner[k] = WOwn_Neutral;
        }
        pe->valid = 1;
        return pe;
    }
    if (*cd == NULL)
        *cd = (struct WorldChunkData *)malloc(sizeof(struct WorldChunkData));
    if ((*cd != NULL) && load_chunk_record((int32_t)wcx, (int32_t)wcy, *cd))
    {
        for (int k = 0; k < WG_CHUNK_CELLS; k++)
        {
            pe->kind[k] = (*cd)->kind[k];
            pe->owner[k] = (*cd)->owner[k];
        }
        pe->valid = 1;
        (*stored)++;
    } else
    {
        const TbBool cached = wga_peek((int32_t)wcx, (int32_t)wcy, peek_gen.slabs, peek_gen.owners);
        if (!cached && wg_generate_chunk(W.gen, (int32_t)wcx, (int32_t)wcy, &peek_gen) != 0)
            return pe;
        if (cached && getenv("KFX_PERF_CHECK"))
        {
            static struct WgChunk reference;
            if (wg_generate_chunk(W.gen, (int32_t)wcx, (int32_t)wcy, &reference) != 0 ||
                memcmp(reference.slabs, peek_gen.slabs, sizeof(reference.slabs)) != 0 ||
                memcmp(reference.owners, peek_gen.owners, sizeof(reference.owners)) != 0)
                ERRORLOG("Worker preview mismatch at %d,%d", (int)wcx, (int)wcy);
            else
                SYNCLOG("Worker preview checked %d,%d", (int)wcx, (int)wcy);
        }
        /* (KFX_WORLD_GENAHEAD: the worker's slabs and owners, the same bytes the generator gives here) */
        for (int k = 0; k < WG_CHUNK_CELLS; k++)
        {
            const uint8_t s = peek_gen.slabs[k];
            pe->kind[k] = (uint8_t)((s < WgS_COUNT) ? wg_kinds[s] : SlbT_ROCK);
            pe->owner[k] = (peek_gen.owners[k] == WgO_Player) ? WOwn_Player : WOwn_Neutral;
        }
        limit_generated_gems(wcx, wcy, pe->kind);
        pe->valid = 1;
        (*generated)++;
    }
    return pe;
}

int world_peek_warm(MapSlabCoord x1, MapSlabCoord y1, MapSlabCoord x2, MapSlabCoord y2, int budget)
{
    if (!W.active || (W.gen == NULL) || !world_paged || (x2 < x1) || (y2 < y1) || (budget <= 0))
        return 0;
    const int64_t wcx1 = floor_div(world_slab_x_of(x1), WG_CHUNK), wcx2 = floor_div(world_slab_x_of(x2), WG_CHUNK);
    const int64_t wcy1 = floor_div(world_slab_y_of(y1), WG_CHUNK), wcy2 = floor_div(world_slab_y_of(y2), WG_CHUNK);
    struct WorldChunkData *cd = NULL;
    int stored = 0, generated = 0, done = 0;
    if (wga_enabled())
    {
        /* KFX_WORLD_GENAHEAD: the worker makes the box's unstored chunks; this turn does nothing more (the search reads
           the worker's copies, or makes what isn't there yet itself) */
        for (int64_t wcy = wcy1; wcy <= wcy2; wcy++)
            for (int64_t wcx = wcx1; wcx <= wcx2; wcx++)
            {
                if ((wp_page(engine_chunk_of(wcx), engine_chunk_of(wcy)) != NULL) || chunk_apart(wcx, wcy) ||
                    (table_find(&W.store, (int32_t)wcx, (int32_t)wcy) != NULL))
                    continue;
                if ((peek_cache != NULL) && peek_cache_slot(wcx, wcy)->valid && (peek_cache_slot(wcx, wcy)->cx == wcx) &&
                    (peek_cache_slot(wcx, wcy)->cy == wcy))
                    continue;
                wga_request((int32_t)wcx, (int32_t)wcy, false);
                done++;
            }
        return done;
    }
    for (int64_t wcy = wcy1; (wcy <= wcy2) && (done < budget); wcy++)
    {
        for (int64_t wcx = wcx1; (wcx <= wcx2) && (done < budget); wcx++)
        {
            if (wp_page(engine_chunk_of(wcx), engine_chunk_of(wcy)) != NULL)
                continue; /* loaded: read live */
            if ((peek_cache != NULL) && peek_cache_slot(wcx, wcy)->valid)
                continue; /* cached, or its slot holds another chunk: warming doesn't evict (audit 2026-11-09) */
            peek_get(wcx, wcy, &cd, &stored, &generated);
            done++;
        }
    }
    free(cd);
    return done;
}

TbBool world_read_slab_box(MapSlabCoord x1, MapSlabCoord y1, MapSlabCoord x2, MapSlabCoord y2, uint8_t *kinds,
    uint8_t *player_owned, PlayerNumber plyr_idx)
{
    const uint8_t wown = owner_to_world(plyr_idx);
    if (!W.active || (W.gen == NULL) || (x2 < x1) || (y2 < y1))
        return false;
    const int64_t w = (int64_t)x2 - x1 + 1;
    const int64_t wcx1 = floor_div(world_slab_x_of(x1), WG_CHUNK), wcx2 = floor_div(world_slab_x_of(x2), WG_CHUNK);
    const int64_t wcy1 = floor_div(world_slab_y_of(y1), WG_CHUNK), wcy2 = floor_div(world_slab_y_of(y2), WG_CHUNK);
    struct WorldChunkData *cd = NULL;
    int stored = 0, generated = 0;
    for (int64_t wcy = wcy1; wcy <= wcy2; wcy++)
    {
        for (int64_t wcx = wcx1; wcx <= wcx2; wcx++)
        {
            const int64_t ex0 = engine_slab_x(wcx * WG_CHUNK), ey0 = engine_slab_y(wcy * WG_CHUNK);
            int src = 0; /* 0: not read yet, 1: read (pe: cache entry), -1: unreadable */
            struct PeekEntry *pe = NULL;
            for (int ly = 0; ly < WG_CHUNK; ly++)
            {
                const int64_t y = ey0 + ly;
                if ((y < y1) || (y > y2))
                    continue;
                for (int lx = 0; lx < WG_CHUNK; lx++)
                {
                    const int64_t x = ex0 + lx;
                    if ((x < x1) || (x > x2))
                        continue;
                    const size_t o = (size_t)((y - y1) * w + (x - x1));
                    if (slab_is_live(x, y))
                    {
                        struct SlabMap *slb = get_slabmap_block((MapSlabCoord)x, (MapSlabCoord)y);
                        kinds[o] = (uint8_t)slb->kind;
                        player_owned[o] = (slabmap_owner(slb) == plyr_idx);
                        continue;
                    }
                    if (src == 0)
                    {
                        pe = peek_get(wcx, wcy, &cd, &stored, &generated);
                        src = pe->valid ? 1 : -1;
                    }
                    const int i = ly * WG_CHUNK + lx;
                    if (src == 1)
                    {
                        kinds[o] = pe->kind[i];
                        player_owned[o] = (pe->owner[i] == wown);
                    } else
                    {
                        kinds[o] = SlbT_ROCK;
                        player_owned[o] = 0;
                    }
                }
            }
        }
    }
    free(cd);
    if (stored + generated > 0)
        SYNCLOG("World: read %ldx%ld slabs, %d chunks from the store and %d from the generator", (long)w,
            (long)((int64_t)y2 - y1 + 1), stored, generated);
    return true;
}

TbBool world_read_slab_box_known(MapSlabCoord x1, MapSlabCoord y1, MapSlabCoord x2, MapSlabCoord y2, uint8_t *kinds,
    uint8_t *player_owned, PlayerNumber plyr_idx, int *unknown)
{
    const uint8_t wown = owner_to_world(plyr_idx);
    *unknown = 0;
    if (!W.active || (W.gen == NULL) || (x2 < x1) || (y2 < y1))
        return false;
    const int64_t w = (int64_t)x2 - x1 + 1;
    const int64_t wcx1 = floor_div(world_slab_x_of(x1), WG_CHUNK), wcx2 = floor_div(world_slab_x_of(x2), WG_CHUNK);
    const int64_t wcy1 = floor_div(world_slab_y_of(y1), WG_CHUNK), wcy2 = floor_div(world_slab_y_of(y2), WG_CHUNK);
    for (int64_t wcy = wcy1; wcy <= wcy2; wcy++)
    {
        for (int64_t wcx = wcx1; wcx <= wcx2; wcx++)
        {
            const int64_t ex0 = engine_slab_x(wcx * WG_CHUNK), ey0 = engine_slab_y(wcy * WG_CHUNK);
            int src = 0; /* 0: not looked up yet, 1: remembered (pe), -1: not known */
            const struct PeekEntry *pe = NULL;
            for (int ly = 0; ly < WG_CHUNK; ly++)
            {
                const int64_t y = ey0 + ly;
                if ((y < y1) || (y > y2))
                    continue;
                for (int lx = 0; lx < WG_CHUNK; lx++)
                {
                    const int64_t x = ex0 + lx;
                    if ((x < x1) || (x > x2))
                        continue;
                    const size_t o = (size_t)((y - y1) * w + (x - x1));
                    if (slab_is_live(x, y))
                    {
                        struct SlabMap *slb = get_slabmap_block((MapSlabCoord)x, (MapSlabCoord)y);
                        kinds[o] = (uint8_t)slb->kind;
                        player_owned[o] = (slabmap_owner(slb) == plyr_idx);
                        continue;
                    }
                    if (src == 0)
                    {
                        const struct PeekEntry *e = (peek_cache != NULL) ? peek_cache_slot(wcx, wcy) : NULL;
                        pe = ((e != NULL) && e->valid && (e->cx == wcx) && (e->cy == wcy)) ? e : NULL;
                        src = (pe != NULL) ? 1 : -1;
                        if (src < 0)
                            (*unknown)++;
                    }
                    const int i = ly * WG_CHUNK + lx;
                    if (src == 1)
                    {
                        kinds[o] = pe->kind[i];
                        player_owned[o] = (pe->owner[i] == wown);
                    } else
                    {
                        kinds[o] = SlbT_ROCK;
                        player_owned[o] = 0;
                    }
                }
            }
        }
    }
    return true;
}

/******************************************************************************/
/* Lifecycle */

TbBool world_mode_active(void)
{
    return W.active;
}

TbBool world_endless_active(void)
{
    return world_mode_active() && !dm_match_active();
}

/******************************************************************************/
/* Development timer (KFX_WORLD_PROFILE=1) */

static const char *const prof_names[WPS_COUNT] = {
    "turn", "packets", "things", "rooms", "dungeons", "research", "events", "script", "computers", "players",
    "lighting", "world", "chunks", "frame", "cm_collect", "cm_load", "cm_freeze", "cm_after", "cm_scores", "cm_gold",
    "fz_record", "fz_clear", "ld_data", "ld_fill", "rf_nav", "rf_ceil", "rf_light", "rf_panel",
    "pk_checksum", "pk_write", "pk_users",
    "t_creatures", "t_traps", "t_shots", "t_objects", "t_effects", "t_other", "path", "needs", "combat_search", "door_check"};
static int64_t prof_sum[WPS_COUNT], prof_max[WPS_COUNT];
static long prof_count[WPS_COUNT];
static GameTurn prof_last_report;

static int prof_enabled = -1;

void world_prof_force_on(void)
{
    prof_enabled = 1;
}

int64_t world_prof_now(void)
{
    if (prof_enabled < 0)
        prof_enabled = (getenv("KFX_WORLD_PROFILE") != NULL) ? 1 : 0;
    if (!prof_enabled)
        return 0;
    const int64_t t = get_time_tick_ns();
    return (t != 0) ? t : 1;
}

static int64_t prof_turn_sum[WPS_COUNT]; /* world_prof_sum: this turn's total so far */
static TbBool prof_per_turn[WPS_COUNT];
static unsigned prof_calls[WPS_COUNT];

void world_prof_sum(int section, int64_t t0)
{
    if ((t0 == 0) || (section < 0) || (section >= WPS_COUNT))
        return;
    prof_calls[section]++;
    prof_turn_sum[section] += get_time_tick_ns() - t0;
    prof_per_turn[section] = true;
}

void world_prof_add(int section, int64_t t0)
{
    if ((section == WPS_Turn) && (t0 != 0))
    {
        /* the per-turn sums become one entry each */
        for (int i = 0; i < WPS_COUNT; i++)
        {
            if (!prof_per_turn[i])
                continue;
            prof_sum[i] += prof_turn_sum[i];
            prof_count[i]++;
            if (prof_turn_sum[i] > prof_max[i])
                prof_max[i] = prof_turn_sum[i];
            prof_turn_sum[i] = 0;
        }
    }
    if ((t0 == 0) || (section < 0) || (section >= WPS_COUNT))
        return;
    const int64_t d = get_time_tick_ns() - t0;
    prof_sum[section] += d;
    prof_count[section]++;
    if (d > prof_max[section])
        prof_max[section] = d;
    if ((section == WPS_Turn) && (game.play_gameturn >= prof_last_report + 200))
    {
        char line[2048];
        int n = 0;
        for (int i = 0; (i < WPS_COUNT) && (n < (int)sizeof(line) - 48); i++)
        {
            if (prof_count[i] == 0)
                continue;
            n += snprintf(line + n, sizeof(line) - n, " %s %.2f/%.1f", prof_names[i],
                (double)prof_sum[i] / prof_count[i] / 1e6, (double)prof_max[i] / 1e6);
        }
        SYNCLOG("World profile (ms, average/max over %ld turns, %d chunks loaded):%s",
            prof_count[WPS_Turn], world_paged ? wp_count() : 0, line);
        /* columns: how many are in use and the most shared one (a column's use counter is 16 bits) */
        long used = 0, negative = 0, negative_inactive = 0, max_use = 0, max_idx = 0, max_active = 0;
        for (long i = 1; i < COLUMNS_COUNT; i++)
        {
            const struct Column *col = &game.columns_data[i];
            if ((col->use != 0) || (col->bitfields & CLF_ACTIVE))
                used++;
            if (col->use < 0)
            {
                negative++;
                if ((col->bitfields & CLF_ACTIVE) == 0)
                    negative_inactive++;
            }
            if (col->use > max_use)
            {
                max_use = col->use;
                max_idx = i;
                max_active = (col->bitfields & CLF_ACTIVE) ? 1 : 0;
            }
        }
        SYNCLOG("World profile: %ld columns in use, most used %ld (%ld uses, %s), %ld with a negative count (%ld not active)",
            used, max_idx, max_use, max_active ? "active" : "not active", negative, negative_inactive);
        long creatures = 0, things = 0;
        long per_owner[PLAYERS_MAX] = {0};
        for (long i = 1; i < THINGS_COUNT; i++)
        {
            const struct Thing *thing = thing_get(i);
            if (!thing_index_synced(i) || !thing_exists(thing))
                continue;
            things++;
            if (thing->class_id == TCls_Creature)
            {
                creatures++;
                if (thing->owner < PLAYERS_COUNT)
                    per_owner[thing->owner]++;
            }
        }
        SYNCLOG("World profile: %ld synced things, %ld creatures (by player: %ld %ld %ld %ld %ld %ld %ld %ld %ld)", things,
            creatures, per_owner[0], per_owner[1], per_owner[2], per_owner[3], per_owner[4], per_owner[5], per_owner[6],
            per_owner[7], per_owner[8]);
        /* Keep the legacy prefix for timing parsers. Include empty seats and non-seat owners too. */
        if (dm_room.active)
        {
            long seated = 0;
            for (int i = 0; i < dm_room.roster.count; i++)
            {
                const int p = dm_player(i);
                if (p >= 0 && p < PLAYERS_MAX)
                {
                    seated += per_owner[p];
                    SYNCLOG("World profile: seat %d player %d creatures %ld", i, p, per_owner[p]);
                }
            }
            SYNCLOG("World profile: seated creatures %ld, other %ld", seated, creatures - seated);
        }
        memset(prof_sum, 0, sizeof(prof_sum));
        memset(prof_max, 0, sizeof(prof_max));
        if (prof_calls[WPS_Needs])
            SYNCLOG("AiCalls %ld %u %u %u %u", prof_count[WPS_Turn], prof_calls[WPS_Needs],
                prof_calls[WPS_CombatSearch], prof_calls[WPS_Doors], prof_calls[WPS_Path]);
        memset(prof_count, 0, sizeof(prof_count));
        memset(prof_calls, 0, sizeof(prof_calls));
        prof_last_report = game.play_gameturn;
    }
}

TbBool world_is_chunked(void)
{
    return W.active && world_paged;
}

static char world_next_seed[64];
/* the generator version of the next new world: 0 is this build's (world_new_gen_version); a replay or a network
   game's host says which (sync_initial_network_seed) */
static int world_next_gen;

void world_set_next_seed(const char *seed_text)
{
    snprintf(world_next_seed, sizeof(world_next_seed), "%s", (seed_text != NULL) ? seed_text : "");
}

/** The generator version this build gives a new world. Test hook: KFX_WORLD_GENVERSION=6, 7 or 8. */
int world_new_gen_version(void)
{
    const char *v = getenv("KFX_WORLD_GENVERSION");
    if ((v != NULL) && (atoi(v) >= WORLD_GEN_OLDEST) && (atoi(v) <= WG_GENERATOR_LATEST))
        return atoi(v);
    return WORLD_NEW_GEN_VERSION;
}

void world_set_next_gen_version(int version)
{
    world_next_gen = ((version >= WORLD_GEN_OLDEST) && (version <= WG_GENERATOR_LATEST)) ? version : 0;
}

int world_next_gen_version(void)
{
    return (world_next_gen != 0) ? world_next_gen : world_new_gen_version();
}

int world_gen_version(void)
{
    return W.active ? W.gen_version : 0;
}

const char *world_next_seed_text(void)
{
    return world_next_seed;
}

TbBool world_key_split(const char *key, char *seed, size_t seed_len, char *copy)
{
    if (copy != NULL)
        *copy = 0;
    if ((key == NULL) || (seed == NULL) || (seed_len == 0))
        return false;
    const size_t n = strlen(key);
    const char c = (n >= 3) ? key[n - 1] : 0;
    if ((n >= 3) && (key[n - 2] == '#') && (((c >= '2') && (c <= '9')) || ((c >= 'a') && (c <= 'z'))))
    {
        snprintf(seed, seed_len, "%.*s", (int)(n - 2), key);
        if (copy != NULL)
            *copy = c;
    } else
        snprintf(seed, seed_len, "%s", key);
    return seed[0] != '\0';
}

const char *world_seed_text(void)
{
    static char plain[sizeof(W.seed_text)];
    world_key_split(W.seed_text, plain, sizeof(plain), NULL);
    return plain;
}

const char *world_key_text(void)
{
    return W.seed_text;
}

void world_after_turn(void)
{
    world_game_rules_turn();
    world_workshop_setting_turn();
    world_misdeeds_setting_turn();
    if (W.active)
        world_daynight_after_turn();
}

TbBool world_request(const char *seed_text)
{
    uint64_t seed;
    char next_seed[sizeof(world_next_seed)];
    if (world_next_seed[0] != '\0')
    {
        snprintf(next_seed, sizeof(next_seed), "%s", world_next_seed);
        world_next_seed[0] = '\0';
        SYNCLOG("World: seed %s instead of the script's %s", next_seed, seed_text);
        seed_text = next_seed;
    }
    char plain[sizeof(W.seed_text)];
    char copy = 0;
    world_key_split(seed_text, plain, sizeof(plain), &copy); /* (a same-seed world's copy tag makes no other world) */
    if (wg_parse_seed(plain, &seed) != 0)
    {
        ERRORLOG("ENDLESS_WORLD: bad seed \"%s\"", seed_text);
        return false;
    }
    if (copy != 0)
        SYNCLOG("World: seed %s, the world's copy %c (its own saves)", plain, copy);
    world_level_end();
    W.pending = true;
    W.seed = seed;
    W.gen_version = world_next_gen_version();
    world_next_gen = 0;
    SYNCLOG("World: generator version %d", W.gen_version);
    snprintf(W.seed_text, sizeof(W.seed_text), "%s", seed_text);
    /* players 10 and up for keepers and seats: every slot (PLAYERS_MAX) in a new world; a replay keeps what it was
       made with (16 before more were possible, nine before that). Test hooks: KFX_WORLD_PLAYERS9=1 keeps nine,
       KFX_WORLD_PLAYERS=n uses n. */
    if (replay.load_enable)
    {
        if (replay.head.players_in_use > 16)
            players_extend(replay.head.players_in_use);
        else if (flag_is_set(replay.head.flags, PSHF_Players16))
            players_extend(16);
    } else
    if (getenv("KFX_WORLD_PLAYERS9") == NULL)
    {
        const char *n = getenv("KFX_WORLD_PLAYERS");
        players_extend(((n != NULL) && (atoi(n) > STOCK_PLAYERS_COUNT)) ? atoi(n) : PLAYERS_MAX);
    }
    return true;
}

static unsigned forest_raw_noise(unsigned x, unsigned y)
{
    unsigned v = x * 0x9e3779b9u + y * 0x85ebca6bu;
    v = (v ^ (v >> 16)) * 0x7feb352du;
    v = (v ^ (v >> 15)) * 0x846ca68bu;
    return v ^ (v >> 16);
}

/* Choose once per slab. In v15+ protected road/entrance/floor slabs carry
 * SLAB_EXT_FOREST_PATH (cover 0) and unprotected slabs form organic clusters
 * of tall and short grass; earlier versions keep the winding leaf-path grid. */
int forest_cover(int sx,int sy)
{
    if (world_mode_active() && world_gen_version() >= WG_FOREST_VERSION && !slab_coords_invalid(sx, sy))
    {
        const unsigned char ext = *slab_ext_ptr(get_slab_number(sx, sy));
        if ((ext & SLAB_EXT_FOREST_PATH) != 0)
            return 0;
        if (world_gen_version() >= WG_FOREST_ROADS_VERSION)
            return wf_grass_cover_world(0, (int64_t)sx, (int64_t)sy);
    }
    static const int bend[9]={1,1,0,0,-1,0,0,1,1};
    int dx=((sx+4)%9+9)%9-4-bend[(sy%9+9)%9];
    if (dx==0 || (dx==1 && sy%3!=0)) return 0;
    return forest_raw_noise(sx,sy)%5<2 ? 2 : 1;
}

/* Only unclaimed forest paths have ground cover. Claiming one clears its vegetation. */
static TbBool forest_ground(MapSlabCoord sx, MapSlabCoord sy)
{
    return world_mode_active() && world_gen_version() >= WG_FOREST_VERSION && !slab_coords_invalid(sx,sy) &&
        !slabmap_block_invalid(get_slabmap_block(sx,sy)) &&
        (*slab_ext_ptr(get_slab_number(sx,sy)) & 31)==15 &&
        get_slabmap_block(sx,sy)->kind==SlbT_PATH;
}

TbBool forest_grass_slab(MapSlabCoord sx, MapSlabCoord sy)
{
    return forest_ground(sx,sy) && forest_cover(sx,sy)!=0;
}

TbBool forest_tall_grass_slab(MapSlabCoord sx, MapSlabCoord sy)
{
    return forest_ground(sx,sy) && forest_cover(sx,sy)==2;
}

unsigned forest_noise(unsigned x, unsigned y)
{
    return forest_raw_noise(x,y);
}

/* One possible trunk per slab. Roots are three subtiles apart in both
 * axes. Keep two clear lanes, including every slab centre, across seams. */
int forest_kind(int x, int y)
{
    int sx=subtile_slab(x), sy=subtile_slab(y);
    if (!forest_cover(sx,sy)) return -1;
    unsigned h=forest_noise(x,y)%100;
    if (x==slab_subtile(sx,0) && y==slab_subtile(sy,0))
        return h<47 ? 2 : h<60 ? 3 : h<69 ? 4 : h<76 ? 6 : -1;
    return h<4 ? 5 : h<50 ? 0 : 1;
}

int forest_obstacle_at(int x, int y)
{
    if (x%3 || y%3 || !forest_grass_slab(subtile_slab(x),subtile_slab(y))) return 0;
    int kind=forest_kind(x,y);
    return kind>=2 && kind!=5 ? kind : 0;
}

int forest_perch(MapSlabCoord x, MapSlabCoord y)
{
    return forest_obstacle_at(slab_subtile(x,0),slab_subtile(y,0))==2;
}

TbBool forest_blocks_step(const struct Thing *thing, const struct Coord3d *pos)
{
    if (!world_mode_active() || world_gen_version()<WG_FOREST_VERSION) return false;
    /* Follow the same cell boundaries used by the triangulation. Wall hugging
     * expects straight edges, even though manual movement slides around a trunk. */
    int margin=thing_nav_sizexy(thing)/2;
    for (int y=coord_subtile(pos->y.val-margin);y<=coord_subtile(pos->y.val+margin);y++)
        for (int x=coord_subtile(pos->x.val-margin);x<=coord_subtile(pos->x.val+margin);x++)
            if (forest_obstacle_at(x,y))
            {
                int dx=abs(pos->x.val-subtile_coord_center(x));
                int dy=abs(pos->y.val-subtile_coord_center(y));
                int ox=abs(thing->mappos.x.val-subtile_coord_center(x));
                int oy=abs(thing->mappos.y.val-subtile_coord_center(y));
                if (max(dx,dy)<=max(ox,oy)) return true;
            }
    return false;
}

/* Test the full step against the same displaced roots and scaled props as the renderer.
 * Project the remainder along the first tangent and repeat at corners. */
void forest_clip_move(const struct Thing *thing, struct Coord3d *next)
{
    const int sx=coord_subtile(thing->mappos.x.val), sy=coord_subtile(thing->mappos.y.val);
    if (!world_mode_active() || world_gen_version()<WG_FOREST_VERSION) return;
    if (!forest_obstacle_at(((sx+1)/3)*3,((sy+1)/3)*3)) return;
    /* Measured around the lower trunks, above the roots. Dead wood varies most. */
    static const int radii[]={0,0,88,0,104,0,115};
    static const int dead_radii[]={155,150,119,112};
    double px=thing->mappos.x.val, py=thing->mappos.y.val;
    double vx=next->x.val-px, vy=next->y.val-py;
    const double body=fmin(115,thing->clipbox_size_xy*.5);
    for (int pass=0;pass<4;pass++)
    {
        double step=vx*vx+vy*vy;
        if (step<.25) break;
        double hit=1, nx=0, ny=0;
        for (int y=sy-2;y<=sy+2;y++)
            for (int x=sx-2;x<=sx+2;x++)
            {
                int kind=forest_obstacle_at(x,y);
                if (!kind) continue;
                unsigned h=forest_noise(x,y);
                double dx=px-subtile_coord_center(x), dy=py-subtile_coord_center(y);
                int radius=kind==3 ? dead_radii[(h>>6)&3] : radii[kind];
                /* Keep the trunk collider inside the cell the pathfinder marks blocked. */
                double r=body+fmin(120.,radius*(.82+((h>>23)%40)*.01));
                double approach=-(dx*vx+dy*vy);
                if (approach<=0) continue; /* Allow escape if dropped onto a prop. */
                double disc=approach*approach-step*(dx*dx+dy*dy-r*r);
                if (disc<=0) continue;
                double t=fmax(0,(approach-sqrt(disc))/step);
                if (t>=hit) continue;
                hit=t;
                nx=dx+t*vx;
                ny=dy+t*vy;
            }
        px+=vx*hit;
        py+=vy*hit;
        if (hit>=1) break;
        double dot=(vx*nx+vy*ny)/(nx*nx+ny*ny);
        vx=(vx-dot*nx)*(1-hit);
        vy=(vy-dot*ny)*(1-hit);
    }
    next->x.val=lround(px);
    next->y.val=lround(py);
}

static void world_start_test(void);

static TbBool world_init_state(void)
{
    if ((W.gen_version < WORLD_GEN_OLDEST) || (W.gen_version > WG_GENERATOR_LATEST))
        W.gen_version = WORLD_GEN_OLDEST;
    struct WgOptions gen_opts = *world_generation_options();
    const char *single_biome = getenv("KFX_WORLD_SINGLEBIOME");
    if ((single_biome != NULL) && (single_biome[0] != '\0'))
    {
        for (int b = 0; b < WgB_COUNT; b++)
            if (strcasecmp(wg_biome_name(b), single_biome) == 0)
            {
                wg_set(&gen_opts, WoSingle, b + 1);
                SYNCLOG("World: TEST: single biome forced to %s (KFX_WORLD_SINGLEBIOME)", wg_biome_name(b));
                break;
            }
    }
    const int realms = dm_live_realms();
    // The rules snapshot is ready, but W.active stays false until generation succeeds.
    W.gen = realms ? wg_dm_world(W.seed, W.gen_version, &gen_opts, realms, dm_rules_classic(&game.world_game_rules)) :
        wg_world_custom(W.seed, W.gen_version, &gen_opts);
    if (W.gen && realms && dm_room.active) {
        wg_dm_board(W.gen,&dm_room.board,&dm_room.arena,dm_room.humans);
        for (int i = 0; i < dm_room.roster.count; ++i)
            world_set_player_faction(dm_player(i), dm_room.roster.member[i].faction);
    }
    wg_defer_gem_end(W.gen);
    if ((W.gen != NULL) && (getenv("KFX_WORLD_RIVALNEAR") != NULL) && (atoi(getenv("KFX_WORLD_RIVALNEAR")) > 0))
    {
        /* test hook (a played session, 2026-11-25): rival pairs from this many slabs out (the rule: 220) */
        wg_world_set_rival_min_dist(W.gen, atoi(getenv("KFX_WORLD_RIVALNEAR")));
        SYNCLOG("World: TEST: rival pairs from %d slabs from the start (the rule: 220)", atoi(getenv("KFX_WORLD_RIVALNEAR")));
    }
    /* a joined game (single player's on its built-in server too) generates nothing ahead: its server sends the ground,
       and its own generator is the level script's stub world. The worker took ~35 MB and generated chunks nobody used
       (2026-12-09, audit 06-2). */
    const TbBool joined = network_is_active() && !network_is_host() && !replay.load_enable;
    if ((W.gen != NULL) && !joined && !dm_is_match(dm_live_profile()))
        wga_start(W.seed, W.gen_version, (getenv("KFX_WORLD_RIVALNEAR") != NULL) ? atoi(getenv("KFX_WORLD_RIVALNEAR")) : 0, wg_options(W.gen));
    stamp_src_n = stamp_src_next = 0; /* (a new generator: the start's chunks kept for the stamps were another's, */
    book_starts_forget();             /* and so were the starts' nearest reward caves) */
    if (W.gen == NULL)
        return false;
    W.active = true;
    {
        struct WgStructRef start;
        wg_start_ref(W.gen, &start);
        W.home_x = start.heart_x;
        W.home_y = start.heart_y;
    }
    int missing = world_shift_audit();
    if (missing > 0)
        WARNLOG("World: %d position fields are not covered by the shift table", missing);
    return true;
}

void world_level_start(void)
{
    if (!SoundDisabled) {
        forest_load_steps();
        ice_load_sounds();
    }
    if (!W.pending)
        return;
    W.pending = false;
    if (online_host_enabled() && !online_host_start()) {
        ERRORLOG("Online: could not initialise arena");
        exit_keeper = true;
        return;
    }
    netstate_level_start();
    if (dm_room.active && !dm_room.host) {
        /* The joined client's temporary world needs the same footprint as the
           first keyframe. Keep the placeholder rules local until it arrives. */
        struct DmSetup setup;
        struct WorldGameRules rules;
        dm_setup_defaults(&setup);
        setup.opponents = dm_room.roster.count-1;
        setup.style = dm_room.roster.style;
        dm_match_rules(&setup,&rules);
        world_game_rules_set_next(&rules);
    }
    world_game_rules_new_world(); /* (a new world's own Game Rules, from Create World; a load's come with its save) */
    world_progress_level_start();
    if ((game.map_tiles_x != WORLD_WINDOW_SLABS) || (game.map_tiles_y != WORLD_WINDOW_SLABS))
    {
        ERRORLOG("ENDLESS_WORLD needs a %dx%d map, this one is %dx%d", WORLD_WINDOW_SLABS, WORLD_WINDOW_SLABS,
            (int)game.map_tiles_x, (int)game.map_tiles_y);
        return;
    }
    if (!world_init_state())
        return;
    W.first_turn_pending = true;
    if (dm_room.active || dm_match_active())
        dm_debug_fog_reset();
    else if (!replay.load_enable && (!network_is_active() || network_is_host())) {
        netsec_random(&career_world,sizeof(career_world));
        if (!career_world) career_world = 1;
    }
    if (dm_match_active())
        dm_register_keepers();
    netstate_take_all_users();
    /* a network game: the other seats get their start dungeon at the first world turn; until their heart is bound
       they must not lose for having none */
    if (world_rule_seats()) /* (D59, a rule) */
    {
        const PlayerNumber *seats = NULL;
        const int nseats = world_seat_players(&seats);
        for (int i = 1; i < nseats; i++)
            game.conf.rules[seats[i]].gameplay.heart_required = 0; /* a world keeper set up on one needs one again */
    }
    /* the start (chunk 0,0) goes in the middle of the window */
    W.origin_cx = -(WORLD_WINDOW_CHUNKS / 2);
    W.origin_cy = -(WORLD_WINDOW_CHUNKS / 2);
    /* whatever the stub map held goes */
    for (long i = 1; i < THINGS_COUNT; i++)
    {
        struct Thing *thing = thing_get(i);
        if (thing_exists(thing) && !thing_is_picked_up(thing))
            remove_thing_quietly(thing);
    }
    /* players get their numbers only after the level files are loaded; things and rooms made now need them */
    PlayerNumber saved_ids[PLAYERS_MAX];
    for (int p = 0; p < PLAYERS_COUNT && p < PLAYERS_MAX; p++)
    {
        saved_ids[p] = get_player(p)->id_number;
        get_player(p)->id_number = p;
    }
    clear_band(0, 0, game.map_tiles_x - 1, game.map_tiles_y - 1);
    /* Paged Deathmatch loads the entire arena before the first turn. The
     * initial batch can be larger than the ordinary sliding window. */
    enum { ArenaChunks = (DmMaxSide+2*WG_CHUNK-2)/WG_CHUNK, /* both edges can be partial */
           StartChunks = ArenaChunks > WORLD_WINDOW_CHUNKS ? ArenaChunks : WORLD_WINDOW_CHUNKS };
    struct FillChunk list[StartChunks * StartChunks];
    int count = 0;
    if (world_paged_requested())
    {
        /* the chunked world: the map becomes pages at world positions; the stub's flat map is left behind.
           The chunks round the heart come now, the chunk manager loads the rest as they are wanted. */
        wp_set_paged(true);
        const int64_t hcx = floor_div(W.home_x, WORLD_CHUNK_SLABS), hcy = floor_div(W.home_y, WORLD_CHUNK_SLABS);
        if (wga_enabled())
            for (int y = -CM_HEART_RADIUS; y <= CM_HEART_RADIUS; y++)
                for (int x = -CM_HEART_RADIUS; x <= CM_HEART_RADIUS; x++)
                    if (x != -CM_HEART_RADIUS || y != -CM_HEART_RADIUS)
                        wga_request((int32_t)hcx + x, (int32_t)hcy + y, true);
        const struct DmArena *arena = dm_current_arena();
        const int64_t left = arena ? floor_div(W.home_x + arena->left, WG_CHUNK) : hcx - CM_HEART_RADIUS;
        const int64_t top = arena ? floor_div(W.home_y + arena->top, WG_CHUNK) : hcy - CM_HEART_RADIUS;
        const int64_t right = arena ? floor_div(W.home_x + arena->left + arena->side - 1, WG_CHUNK) : hcx + CM_HEART_RADIUS;
        const int64_t bottom = arena ? floor_div(W.home_y + arena->top + arena->side - 1, WG_CHUNK) : hcy + CM_HEART_RADIUS;
        for (int64_t cy = top; cy <= bottom; cy++)
        {
            for (int64_t cx = left; cx <= right; cx++)
            {
                if (wp_create(engine_chunk_of(cx), engine_chunk_of(cy)) == NULL)
                    continue;
                list[count].lcx = (int)(cx - W.origin_cx);
                list[count].lcy = (int)(cy - W.origin_cy);
                list[count].cd = chunk_data_for((int32_t)cx, (int32_t)cy);
                if (list[count].cd != NULL)
                    count++;
            }
        }
        SYNCLOG("World: paged mode, %d chunk pages, map %ldx%ld slabs", wp_count(), (long)game.map_tiles_x, (long)game.map_tiles_y);
    } else
    {
        for (int lcy = 0; lcy < WORLD_WINDOW_CHUNKS; lcy++)
        {
            for (int lcx = 0; lcx < WORLD_WINDOW_CHUNKS; lcx++)
            {
                list[count].lcx = lcx;
                list[count].lcy = lcy;
                list[count].cd = chunk_data_for(W.origin_cx + lcx, W.origin_cy + lcy);
                if (list[count].cd != NULL)
                    count++;
            }
        }
    }
    /* Ordinary starting chunks can contain doors too. Keep their navigation
     * colours current, but do not patch an empty mesh. init_navigation builds
     * the whole mesh immediately after world_level_start returns. */
    if (world_paged)
        nav_defer_begin();
    fill_chunks(list, count);
    if (world_paged)
        nav_defer_end(0, 0, game.map_subtiles_x, game.map_subtiles_y);
    for (int c = 0; c < count; c++)
        free(list[c].cd);
    place_frame();
    if (world_paged)
        ceiling_init(); /* the level loader computed ceilings for the stub, not for the pages */
    for (int p = 0; p < PLAYERS_COUNT && p < PLAYERS_MAX; p++)
        get_player(p)->id_number = saved_ids[p];
    W.last_shift_turn = 0;
    SYNCLOG("World: seed %s, %d chunks generated around the start, %d keepers known", W.seed_text, count, W.keeper_count);
    if (W.gen_version >= 7)
    {
        /* what the start stands in (version 7: an ocean's island, by a river, Dead Man's Land) */
        int counts[WgB_COUNT] = {0};
        long liquid = 0, samples = 0;
        for (int64_t y = W.home_y - 48; y <= W.home_y + 48; y += 8)
            for (int64_t x = W.home_x - 48; x <= W.home_x + 48; x += 8)
            {
                const int b = wg_biome_at(W.gen, x, y), t = wg_terrain_at(W.gen, x, y);
                if ((b >= 0) && (b < WgB_COUNT))
                    counts[b]++;
                liquid += ((t == WgS_Lava) || (t == WgS_Water));
                samples++;
            }
        char text[256] = "";
        for (int b = 0; b < WgB_COUNT; b++)
            if (counts[b] > 0)
                snprintf(text + strlen(text), sizeof(text) - strlen(text), "%s%s %d", text[0] ? ", " : "", wg_biome_name(b),
                    counts[b]);
        SYNCLOG("World: generator version %d start in %s; within 48 slabs: %s; %ld%% lava or water",
            W.gen_version, wg_biome_name(wg_biome_at(W.gen, W.home_x, W.home_y)), text, (samples > 0) ? liquid * 100 / samples : 0);
    }
    world_start_test();
    server_admin_log("world", "New world, seed %s: %d chunks generated around the start, %d keepers known", W.seed_text, count,
        W.keeper_count);
}

/** A place for seat plyr's copy of the start (2026-11-08): 1000-2000 slabs from the nearest other start, where no
 *  structure lies. */
#define SPAWN_SPACING (wg_value(wg_options(W.gen),WoSpacing))          /* slabs: the spiral's scale, and the least distance between two starts */
#define SPAWN_MAX_GAP (2 * SPAWN_SPACING)          /* slabs: the most a new start may be from the start nearest it */
#define SPAWN_GOLDEN_ANGLE 782      /* the golden angle in the engine's 2048 steps: spawns spread all round */

/** Where the n-th player after the first starts (n = 1, 2, ...): on a golden-angle spiral round the first player's
 *  start whose radius grows with the square root of n (a sunflower: SPAWN_SPACING for the second player, then evenly
 *  spread, about 1.6-1.9 times SPAWN_SPACING between neighbours). Integer maths, so every machine places it the same.
 *  Nudged out and sideways until no keeper, fortress or portal is near and the nearest start is 1000-2000 slabs off. */
/* co-op: the place being chosen needs this much more room to the east or south, for the partner's start beside it */
static int64_t place_ext_x, place_ext_y;

/** Version 7: a start's copy goes nowhere in or by an ocean, a river province or Dead Man's Land (a copy of the start
 *  there would be a blob cut off by liquid, or bare earth). Players may spawn near a Dark Forest, never inside one.
 *  Asked after the cheaper checks: it reads biomes round it. */
static TbBool stamp_land_fits(const struct WorldStamp *st)
{
    int64_t x1, y1, x2, y2;
    stamp_rect(st, &x1, &y1, &x2, &y2);
    if (!world_land_fits(x1 - 48, y1 - 48, x2 + place_ext_x + 48, y2 + place_ext_y + 48, true))
        return false;
    if ((W.gen != NULL) && (W.gen_version >= WG_FOREST_VERSION))
    {
        const int64_t fx1 = x1 - 6, fy1 = y1 - 6;
        const int64_t fx2 = x2 + place_ext_x + 6, fy2 = y2 + place_ext_y + 6;
        for (int64_t y = fy1; y <= fy2 + 2; y += 3)
        {
            const int64_t sy = (y > fy2) ? fy2 : y;
            for (int64_t x = fx1; x <= fx2 + 2; x += 3)
            {
                const int64_t sx = (x > fx2) ? fx2 : x;
                if (wg_biome_at(W.gen, sx, sy) == WgB_DarkForest)
                    return false;
            }
        }
    }
    return true;
}

/** Can a start's copy go here: no keeper, fortress, portal or heroes outpost near, and only ground not made yet. */
static TbBool stamp_place_free(const struct WorldStamp *st, TbBool land_first)
{
    int64_t x1, y1, x2, y2;
    stamp_rect(st, &x1, &y1, &x2, &y2);
    x2 += place_ext_x;
    y2 += place_ext_y;
    /* Most rejected starts can be ruled out from the outpost regions
       alone. Keep set piece decisions in their original order. */
    if (world_outpost_in_box(x1 - 8, y1 - 8, x2 + 8, y2 + 8))
        return false;
    if (land_first && !stamp_land_fits(st))
        return false;
    /* no keeper, fortress or portal near (a reward cave under it is just covered) */
    const unsigned mask = (1u << WgT_Keeper) | (1u << WgT_Fortress) | (1u << WgT_Portal);
    /* (only how many: given room for two, the generator built them, a keeper's or a fortress's whole layout) */
    if (wg_has_structure(W.gen, x1 - 8, y1 - 8, x2 + 8, y2 + 8, mask))
        return false;
    if (world_setpiece_in_box(x1 - 8, y1 - 8, x2 + 8, y2 + 8))
        return false; /* nor a set piece (generator version 9 on) */
    /* nor ground already made (stored or loaded): the copy goes only into freshly generated chunks */
    for (int64_t cy = floor_div(y1 - 8, WG_CHUNK); cy <= floor_div(y2 + 8, WG_CHUNK); cy++)
        for (int64_t cx = floor_div(x1 - 8, WG_CHUNK); cx <= floor_div(x2 + 8, WG_CHUNK); cx++)
            if ((table_find(&W.store, (int32_t)cx, (int32_t)cy) != NULL) ||
                (world_paged && (wp_page(engine_chunk_of(cx), engine_chunk_of(cy)) != NULL)) ||
                (cm_soon_ring(cx, cy) > 0)) /* (still coming for another new start or a landing: made, as it used to be) */
                return false;
    return true;
}

/** Where a pair's second start goes from the first: beside it, across the arm that leads to the portal. */
static void coop_side(int64_t *sx, int64_t *sy)
{
    struct WgStructRef start;
    wg_start_ref(W.gen, &start);
    const int64_t px = start.portal_x - start.heart_x, py = start.portal_y - start.heart_y;
    *sx = (llabs(px) > llabs(py)) ? 0 : COOP_SIDE; /* the portal east or west: the partner to the south */
    *sy = (llabs(px) > llabs(py)) ? COOP_SIDE : 0;
}

/** Where the seat's start dungeon is (its stamp's offset; the level's own start for player 0). */
static TbBool seat_start_offset(PlayerNumber p, int64_t *dx, int64_t *dy)
{
    for (int n = W.stamp_count - 1; n >= 0; n--)
    {
        if (W.stamps[n].plyr == p)
        {
            *dx = W.stamps[n].dx;
            *dy = W.stamps[n].dy;
            return true;
        }
    }
    if ((p == PLAYER0) && thing_exists(find_players_dungeon_heart(PLAYER0)))
    {
        *dx = 0;
        *dy = 0;
        return true;
    }
    return false;
}

/** Co-op: a start for a seat whose partner has a dungeon: the nearest ground to it that nobody has seen or dug yet
 *  (rings of 16 slabs outwards, 16 directions each). */
static TbBool choose_offset_near(PlayerNumber plyr, int64_t ndx, int64_t ndy, int64_t *dx, int64_t *dy)
{
    for (long r = 64; r <= 640; r += 16)
    {
        for (long k = 0; k < 16; k++)
        {
            const long a = (k * (ANGLE_MASK + 1) / 16) & ANGLE_MASK;
            const struct WorldStamp st = {plyr, ndx + ((int64_t)LbSinL(a) * r) / 65536, ndy - ((int64_t)LbCosL(a) * r) / 65536};
            if (!stamp_place_free(&st, false) || !stamp_land_fits(&st))
                continue;
            *dx = st.dx;
            *dy = st.dy;
            return true;
        }
    }
    return false;
}

/* party dungeons (the user, 2026-11-10): co-op starts are 3 times as far from solo starts as solo starts are from each
   other, and outwards: beyond the farthest solo start */
#define COOP_SPAWN_GAP (3 * SPAWN_SPACING)

/** Is this start a co-op seat's (a party dungeon)? Starts of seats freed since count as solo ones. */
static TbBool stamp_is_coop(const struct WorldStamp *st)
{
    return (st->plyr >= 0) && (st->plyr < PLAYERS_MAX) && (seat_partner_tokens[st->plyr] != 0);
}

static int64_t isqrt64(int64_t v)
{
    if (v <= 0)
        return 0;
    int64_t r = 0, bit = (int64_t)1 << 62;
    while (bit > v)
        bit >>= 2;
    while (bit != 0)
    {
        if (v >= r + bit)
        {
            v -= r + bit;
            r = (r >> 1) + bit;
        } else
            r >>= 1;
        bit >>= 2;
    }
    return r;
}

/** The least squared distance from (dx,dy) to a start of the kind (co-op or solo; the level's own start at 0,0 is a
 *  solo one); INT64_MAX when there is none. */
static int64_t nearest_start2(PlayerNumber plyr, int64_t dx, int64_t dy, TbBool coop)
{
    int64_t nearest = coop ? INT64_MAX : (dx * dx + dy * dy);
    for (int k = 0; k < W.stamp_count; k++)
    {
        if (stamp_is_coop(&W.stamps[k]) != coop)
            continue;
        const int64_t ex = dx - W.stamps[k].dx, ey = dy - W.stamps[k].dy;
        if (ex * ex + ey * ey < nearest)
            nearest = ex * ex + ey * ey;
    }
    return nearest;
}

static TbBool choose_seat_offset(PlayerNumber plyr, int64_t *dx, int64_t *dy)
{
    /* the solo spiral counts the solo starts only: counting the co-op ones too put the next solo start beyond
       reach of every solo start (two parties and one solo start: radius 2236 against the 2000 allowed), and every
       later solo joiner was left without a dungeon. A place that is taken tries the next ones (audit 2026-11-11) */
    int solo = 0;
    for (int k = 0; k < W.stamp_count; k++)
        if (!stamp_is_coop(&W.stamps[k]))
            solo++;
    static const int outs[] = {0, 40, 80, 120, 160, 200, 260};
    static const int turns[] = {0, 40, -40, 80, -80, 120, -120};
    for (int n = solo + 1; n <= solo + 65; n++)
    {
    const long radius = (long)isqrt64((int64_t)n * SPAWN_SPACING * SPAWN_SPACING);
    const long angle = (ANGLE_EAST + (long)(n - 1) * SPAWN_GOLDEN_ANGLE) & ANGLE_MASK;
    /* The second pass only relaxes the co-op clearance. A site that
       already met the larger gap failed for an unchanged reason. */
    const int passes = solo == W.stamp_count ? 1 : 2;
    for (int pass = 0; pass < passes; pass++)
    {
        const int64_t coop_gap = (pass == 0) ? COOP_SPAWN_GAP : SPAWN_SPACING;
        for (size_t o = 0; o < sizeof(outs) / sizeof(outs[0]); o++)
        {
            for (size_t t = 0; t < sizeof(turns) / sizeof(turns[0]); t++)
            {
                const long r = radius + outs[o];
                const long a = (angle + turns[t]) & ANGLE_MASK;
                struct WorldStamp st = {plyr, ((int64_t)LbSinL(a) * r) / 65536, -((int64_t)LbCosL(a) * r) / 65536};
                /* the cheap tests first (each is a plain yes or no, so the place chosen is the same in any order): the
                   distances are integer sums, the land reads biomes on a grid, and "no structure near" is the dearest
                   question the generator is asked (2026-11-13: a joiner's place took 7 to 100 ms) */
                /* 1000-2000 slabs from the nearest solo start (the first player's is at offset 0,0), the co-op
                   starts' gap from those */
                const int64_t nearest = nearest_start2(plyr, st.dx, st.dy, false);
                if ((nearest < (int64_t)SPAWN_SPACING * SPAWN_SPACING) || (nearest > (int64_t)SPAWN_MAX_GAP * SPAWN_MAX_GAP))
                    continue;
                if (passes > 1)
                {
                    const int64_t party = nearest_start2(plyr, st.dx, st.dy, true);
                    if (party < coop_gap * coop_gap || (pass && party >= (int64_t)COOP_SPAWN_GAP * COOP_SPAWN_GAP))
                        continue;
                }
                if (!stamp_place_free(&st, true))
                    continue;
                if (pass > 0)
                    SYNCLOG("World: player %d's start goes nearer the co-op starts than %d slabs (no room on the spiral)",
                        (int)plyr, (int)COOP_SPAWN_GAP);
                *dx = st.dx;
                *dy = st.dy;
                return true;
            }
        }
    }
    }
    return false;
}

/** A co-op seat's start (the first of a new pair: place_ext_* makes room for the partner's beside it): on a spiral of its
 *  own, COOP_SPAWN_GAP beyond the farthest solo start, at least COOP_SPAWN_GAP from every solo start and SPAWN_SPACING
 *  from other parties' starts. */
static TbBool choose_coop_offset(PlayerNumber plyr, int64_t *dx, int64_t *dy)
{
    int64_t far2 = 0;
    int coops = 0;
    for (int k = 0; k < W.stamp_count; k++)
    {
        if ((W.stamps[k].plyr == plyr) || (W.stamps[k].plyr < 0))
            continue; /* (a freed seat's old start, solo or co-op, doesn't push the co-op ring out) */
        const int64_t d2 = W.stamps[k].dx * W.stamps[k].dx + W.stamps[k].dy * W.stamps[k].dy;
        if (stamp_is_coop(&W.stamps[k]))
            coops++;
        else if (d2 > far2)
            far2 = d2;
    }
    const long radius = (long)(isqrt64(far2) + COOP_SPAWN_GAP);
    const long angle = (ANGLE_EAST + (long)coops * SPAWN_GOLDEN_ANGLE) & ANGLE_MASK;
    static const int turns[] = {0, 40, -40, 80, -80, 120, -120, 200, -200, 300, -300};
    for (long out = 0; out <= 3000; out += 150)
    {
        for (size_t t = 0; t < sizeof(turns) / sizeof(turns[0]); t++)
        {
            const long r = radius + out;
            const long a = (angle + turns[t]) & ANGLE_MASK;
            struct WorldStamp st = {plyr, ((int64_t)LbSinL(a) * r) / 65536, -((int64_t)LbCosL(a) * r) / 65536};
            /* (the cheap tests first, as in choose_seat_offset: the same place is chosen) */
            if (nearest_start2(plyr, st.dx, st.dy, false) < (int64_t)COOP_SPAWN_GAP * COOP_SPAWN_GAP)
                continue;
            if (nearest_start2(plyr, st.dx, st.dy, true) < (int64_t)SPAWN_SPACING * SPAWN_SPACING)
                continue;
            if (!stamp_place_free(&st, true))
                continue;
            *dx = st.dx;
            *dy = st.dy;
            SYNCLOG("World: co-op seat %d starts %ld slabs out (the farthest solo start is %ld out)", (int)plyr, r,
                (long)isqrt64(far2));
            return true;
        }
    }
    return false;
}

/** Where a seat's new start goes: a co-op seat's far out, a solo one's on the spawn spiral. */
static TbBool choose_start_offset(PlayerNumber plyr, int64_t *dx, int64_t *dy)
{
    if (world_seat_is_coop(plyr) && choose_coop_offset(plyr, dx, dy))
        return true;
    return choose_seat_offset(plyr, dx, dy);
}

/** Network games: every human seat other than PLAYER0 without a heart gets a copy of the start structure, and the
 *  chunks round its heart load now. Returns the seats that got one (bit p). */
static void cameras_to_hearts(PlayerNumber only);

/** Circles (world_circles.c), "the Welcome Mat": a new keeper's start appeared; the heroes and computer keepers'
 *  creatures that already exist within a circle's width of it come down to the first circle's strength (on the map,
 *  and in the stored chunks). Farther out, what exists stays as strong as it was. */
static void circles_welcome_mat(PlayerNumber p, int64_t sx, int64_t sy)
{
    const int level = world_circles_welcome_level(p);
    const double reach2 = (double)wg_circle_end(wg_options(W.gen), 1) * (double)wg_circle_end(wg_options(W.gen), 1);
    int live = 0, stored = 0, chunks = 0;
    /* on the map */
    const struct StructureList *slist = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex i = slist->index; (i > 0) && (guard++ < THINGS_COUNT);)
    {
        struct Thing *thing = thing_get(i);
        if (thing_is_invalid(thing))
            break;
        i = thing->next_of_class;
        TbBool enemy = (thing->owner == PLAYER_GOOD) && !world_raid_hero(thing);
        if (!enemy)
            enemy = world_player_is_keeper(thing->owner);
        if (!enemy || ((get_creature_model_flags(thing) & CMF_IsSpecDigger) != 0))
            continue;
        const double dx = (double)(world_slab_x_of(subtile_slab(thing->mappos.x.stl.num)) - sx);
        const double dy = (double)(world_slab_y_of(subtile_slab(thing->mappos.y.stl.num)) - sy);
        struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        if ((dx * dx + dy * dy > reach2) || creature_control_invalid(cctrl) || ((int)cctrl->exp_level + 1 <= level))
            continue;
        set_creature_level(thing, (CrtrExpLevel)(level - 1));
        if (thing->health > cctrl->max_health)
            thing->health = cctrl->max_health;
        live++;
    }
    /* stored chunks (the ones on the map are stored again, as they are, when they leave it) */
    static struct WorldChunkData mat;
    const int32_t span = wg_circle_end(wg_options(W.gen), 1) / WG_CHUNK + 1;
    const int32_t ccx = (int32_t)floor_div(sx, WG_CHUNK), ccy = (int32_t)floor_div(sy, WG_CHUNK);
    for (int32_t cy = ccy - span; cy <= ccy + span; cy++)
    {
        for (int32_t cx = ccx - span; cx <= ccx + span; cx++)
        {
            if (world_paged && (wp_page(engine_chunk_of(cx), engine_chunk_of(cy)) != NULL))
                continue;
            if ((table_find(&W.store, cx, cy) == NULL) || !load_chunk_record(cx, cy, &mat))
                continue;
            int n = 0;
            for (int t = 0; t < mat.thing_count; t++)
            {
                struct WorldThing *th = &mat.things[t];
                if ((th->oclass != TCls_Creature) || ((int)th->level <= level))
                    continue;
                const TbBool keeper = (th->owner >= WOwn_Keeper0) && (th->owner < WOwn_HumanBase);
                if ((th->owner != WOwn_Heroes) && !keeper)
                    continue;
                if (keeper && ((game.conf.crtr_conf.model[th->model].model_flags & CMF_IsSpecDigger) != 0))
                    continue;
                const double dx = (double)((int64_t)cx * WG_CHUNK + floor_div(th->x / COORD_PER_STL, STL_PER_SLB) - sx);
                const double dy = (double)((int64_t)cy * WG_CHUNK + floor_div(th->y / COORD_PER_STL, STL_PER_SLB) - sy);
                if (dx * dx + dy * dy > reach2)
                    continue;
                th->level = (uint8_t)level;
                th->health = -1; /* full, at its new level */
                n++;
            }
            if ((n > 0) && store_chunk_record(&mat))
            {
                stored += n;
                chunks++;
            }
        }
    }
    SYNCLOG("World circles: player %d's new start at world slab (%ld,%ld): %d enemies on the map and %d in %d stored "
        "chunks within %d slabs brought down to level %d", (int)p, (long)sx, (long)sy, live, stored, chunks,
        wg_circle_end(wg_options(W.gen), 1), level);
}

/* the seat starting again right now (PLAYER_NONE: none): PLAYER0 then gets a start like the other seats */
static PlayerNumber respawn_seat = PLAYER_NONE;

/** Test hook KFX_WORLD_STARTTEST=n: where n joiners' starts would go (every third the first of a co-op pair, with room
 *  for its partner), what land is round each and how long the choice took; nothing is kept. */
static void world_start_test(void)
{
    if ((getenv("KFX_WORLD_OPSURVEY") != NULL) && (atoi(getenv("KFX_WORLD_OPSURVEY")) > 0))
        world_outpost_survey(atoi(getenv("KFX_WORLD_OPSURVEY")));
    if ((getenv("KFX_WORLD_SPSURVEY") != NULL) && (atoi(getenv("KFX_WORLD_SPSURVEY")) > 0))
        world_setpiece_survey(atoi(getenv("KFX_WORLD_SPSURVEY")));
    const char *v = getenv("KFX_WORLD_STARTTEST");
    if ((v == NULL) || (atoi(v) <= 0))
        return;
    const int saved = W.stamp_count;
    int placed = 0, provinces = 0;
    for (int i = 0; (i < atoi(v)) && (W.stamp_count < WORLD_MAX_STAMPS); i++)
    {
        const PlayerNumber p = (PlayerNumber)(1 + i % 8);
        int64_t dx = 0, dy = 0;
        const TbClockMSec t0 = LbTimerClock();
        TbBool ok;
        if (i % 3 == 2)
        {
            coop_side(&place_ext_x, &place_ext_y);
            ok = choose_start_offset(p, &dx, &dy);
            place_ext_x = 0;
            place_ext_y = 0;
        } else
            ok = choose_start_offset(p, &dx, &dy);
        const long ms = (long)(LbTimerClock() - t0);
        if (!ok)
        {
            SYNCLOG("World starttest %d: no place (%ld ms)", i + 1, ms);
            continue;
        }
        placed++;
        int counts[WgB_COUNT] = {0};
        long liquid = 0, samples = 0;
        const int64_t hx = W.home_x + dx, hy = W.home_y + dy;
        for (int64_t y = hy - 48; y <= hy + 48; y += 8)
            for (int64_t x = hx - 48; x <= hx + 48; x += 8)
            {
                const int b = wg_biome_at(W.gen, x, y), t = wg_terrain_at(W.gen, x, y);
                if ((b >= 0) && (b < WgB_COUNT))
                    counts[b]++;
                provinces += (b >= WG_V6_BIOMES && b!=WgB_DarkForest);
                liquid += ((t == WgS_Lava) || (t == WgS_Water));
                samples++;
            }
        char text[256] = "";
        for (int b = 0; b < WgB_COUNT; b++)
            if (counts[b] > 0)
                snprintf(text + strlen(text), sizeof(text) - strlen(text), "%s%s %d", text[0] ? ", " : "", wg_biome_name(b),
                    counts[b]);
        SYNCLOG("World starttest %d%s: offset (%lld,%lld), %ld ms; within 48 slabs: %s; %ld%% lava or water", i + 1,
            (i % 3 == 2) ? " (co-op)" : "", (long long)dx, (long long)dy, ms, text, (samples > 0) ? liquid * 100 / samples : 0);
        W.stamps[W.stamp_count].plyr = p;
        W.stamps[W.stamp_count].dx = dx;
        W.stamps[W.stamp_count].dy = dy;
        W.stamp_count++;
    }
    W.stamp_count = saved;
    SYNCLOG("World starttest: %d of %s placed, %d province samples near them", placed, v, provinces);
}

/* KFX_WORLD_PROFILE: what the last new starts' search for a place took (seats_joined) */
static int64_t start_ns_place;

/** A new start made while the world runs: the chunks its heart stands on come at once (the keeper's setup needs the
 *  heart on the map), the rest of the 5x5 block round it in the chunk manager's next passes, the nearer ring first
 *  (cm_soon; 2026-11-13: the 25 at once were a 200 ms turn for everyone at every join and every "Start again").
 *  Returns the chunks loaded at once; *coming: how many were left for the next passes. Without a heart after that
 *  (its room reaches further than a slab from its middle, or there was no room for a chunk) the whole block comes at
 *  once, as it always did. */
static int load_start_staged(PlayerNumber p, int64_t hx, int64_t hy, int *coming)
{
    *coming = 0;
    const int64_t ccx = floor_div(hx, WG_CHUNK), ccy = floor_div(hy, WG_CHUNK);
    /* the chunks under the heart: its middle slab and the eight round it (two or four chunks by a chunk's edge) */
    const int64_t nx1 = floor_div(hx - 1, WG_CHUNK), nx2 = floor_div(hx + 1, WG_CHUNK);
    const int64_t ny1 = floor_div(hy - 1, WG_CHUNK), ny2 = floor_div(hy + 1, WG_CHUNK);
    int loaded = 0;
    for (int64_t cy = ny1; cy <= ny2; cy++)
        for (int64_t cx = nx1; cx <= nx2; cx++)
            loaded += world_load_chunks_round_world(cx * WG_CHUNK, cy * WG_CHUNK, 0);
    if (!thing_exists(find_players_dungeon_heart(p)))
        return loaded + world_load_chunks_round_world(hx, hy, CM_HEART_RADIUS);
    {
        /* The block was always made row by row, the heart appearing with its own chunk: the heroes' outposts and
           fortresses first reached by an earlier chunk were sized by another keeper's heart. They still are, now that
           those chunks come after the heart: the rows above it, and its own row up to it. */
        const int64_t bx1 = (ccx - CM_HEART_RADIUS) * WG_CHUNK, bx2 = (ccx + CM_HEART_RADIUS) * WG_CHUNK + WG_CHUNK - 1;
        const int64_t above[4] = {bx1, (ccy - CM_HEART_RADIUS) * WG_CHUNK, bx2, ny2 * WG_CHUNK - 1};
        const int64_t beside[4] = {bx1, ny2 * WG_CHUNK, nx2 * WG_CHUNK + WG_CHUNK - 1, ny2 * WG_CHUNK + WG_CHUNK - 1};
        world_outpost_heart_late(p, above, beside, game.play_gameturn + CM_SOON_TURNS);
    }
    for (int dy = -CM_HEART_RADIUS; dy <= CM_HEART_RADIUS; dy++)
    {
        for (int dx = -CM_HEART_RADIUS; dx <= CM_HEART_RADIUS; dx++)
        {
            if (wp_page(engine_chunk_of(ccx + dx), engine_chunk_of(ccy + dy)) != NULL)
                continue;
            if (cm_soon_add(ccx + dx, ccy + dy, max(abs(dx), abs(dy))) != NULL)
                (*coming)++;
            else /* the list is full: at once, as it always was */
                loaded += world_load_chunks_round_world((ccx + dx) * WG_CHUNK, (ccy + dy) * WG_CHUNK, 0);
        }
    }
    return loaded;
}

/** A new start whose ground is still coming: the Welcome Mat just laid for it goes with every chunk near it that is
 *  still to come (its own block's, and those of a start or a landing made a moment before: all of them were on the
 *  map when such ground came at once), and the start is kept until its block is whole (starts_coming_check). */
static void start_ground_coming(PlayerNumber p, int64_t hx, int64_t hy)
{
    const int level = world_circles_welcome_level(p);
    const double near2 = (double)(wg_circle_end(wg_options(W.gen), 1) + WG_CHUNK) * (double)(wg_circle_end(wg_options(W.gen), 1) + WG_CHUNK);
    for (int i = 0; i < cm_soon_n; i++)
    {
        struct CmSoon *s = &cm_soon[i];
        const double dx = (double)(s->cx * WG_CHUNK + WG_CHUNK / 2 - hx), dy = (double)(s->cy * WG_CHUNK + WG_CHUNK / 2 - hy);
        if (!cm_soon_live(s) || (s->mat_count >= CM_SOON_MATS) || (dx * dx + dy * dy > near2))
            continue;
        s->mat[s->mat_count].sx = hx;
        s->mat[s->mat_count].sy = hy;
        s->mat[s->mat_count].level = level;
        s->mat_count++;
    }
    if (start_coming_n >= START_COMING_MAX)
        return;
    struct StartComing *sc = &start_coming[start_coming_n++];
    sc->plyr = p;
    sc->hx = hx;
    sc->hy = hy;
    sc->made = game.play_gameturn;
    sc->until = game.play_gameturn + CM_SOON_TURNS;
}

/** staged: the world is running (a joiner, "Start again"): only the heart's chunks of a new start come this turn. */
static PlayerBitFlags make_seat_starts(TbBool staged)
{
    PlayerBitFlags made = pmask_none();
    start_ns_place = 0;
    if (dm_room.active) return made; /* Every dungeon is on the board before anyone joins. */
    if (!world_paged || (W.gen == NULL))
        return made;
    const int64_t place_t0 = world_prof_now();
    struct WgStructRef start;
    wg_start_ref(W.gen, &start);
    for (PlayerNumber p = (respawn_seat == PLAYER0) ? PLAYER0 : 1; p < PLAYERS_COUNT; p++)
    {
        if (!world_player_is_human(p) || thing_exists(find_players_dungeon_heart(p)) || world_seat_deleted(p) ||
            world_dormant(p) || residence_waking(p))
            continue; /* (a deleted seat waits for its player to go, and is freed: no new start for it) */
        if (W.stamp_count >= WORLD_MAX_STAMPS)
        {
            WARNLOG("World: no start for player %d: the world's %d starts are used up", (int)p, WORLD_MAX_STAMPS);
            continue;
        }
        TbBool have = false;
        for (int n = 0; n < W.stamp_count; n++)
            have = have || (W.stamps[n].plyr == p);
        if (have)
            continue;
        int64_t dx = 0, dy = 0;
        TbBool placed = false;
        const PlayerNumber mate = world_coop_partner(p);
        if (mate != PLAYER_NONE)
        {
            /* co-op: beside the partner's start made a moment ago; near the dungeon it has had for longer; or, the
               first of two new ones, where the other's fits beside it */
            int64_t mdx, mdy, sx, sy;
            coop_side(&sx, &sy);
            if (seat_start_offset(mate, &mdx, &mdy))
            {
                if (pmask_has(made, mate))
                {
                    dx = mdx + sx;
                    dy = mdy + sy;
                    placed = true;
                } else
                    placed = choose_offset_near(p, mdx, mdy, &dx, &dy);
            } else
            {
                place_ext_x = sx;
                place_ext_y = sy;
                placed = choose_start_offset(p, &dx, &dy);
                place_ext_x = 0;
                place_ext_y = 0;
            }
        }
        if (!placed && !choose_start_offset(p, &dx, &dy))
        {
            struct WorldStamp probe = {p, 180, 0};
            int64_t x1, y1, x2, y2;
            stamp_rect(&probe, &x1, &y1, &x2, &y2);
            struct WgStructRef refs[8];
            const int found = wg_structures_in(W.gen, x1 - 8, y1 - 8, x2 + 8, y2 + 8,
                (1u << WgT_Keeper) | (1u << WgT_Fortress) | (1u << WgT_Portal), refs, 8);
            WARNLOG("World: no place for player %d's start dungeon (start box %ldx%ld; at 180 east %d structures, first type %d)",
                (int)p, (long)(x2 - x1 + 1), (long)(y2 - y1 + 1), found, (found > 0) ? (int)refs[0].id.type : -1);
            continue;
        }
        struct WorldStamp *st = &W.stamps[W.stamp_count++];
        st->plyr = p;
        st->dx = dx;
        st->dy = dy;
        pmask_add(&made, p);
        world_circles_player_reset(p); /* a new dungeon: only the first circle is breached */
        world_sword_player_reset(p); /* and a guest's invitations and drive end */
    }
    if (pmask_any(made) && W.gen_version >= WG_GEM_CIRCLES_VERSION)
        peek_cache_drop(); /* the nearest start for a preview may have changed */
    start_ns_place = world_prof_now() - place_t0;
    /* their ground comes once every new start has its place (a pair's two are in the same chunks) */
    for (int n = 0; n < W.stamp_count; n++)
    {
        const struct WorldStamp *st = &W.stamps[n];
        if ((st->plyr < 0) || (st->plyr >= PLAYERS_COUNT) || !pmask_has(made, st->plyr))
            continue;
        const int64_t hx = start.heart_x + st->dx, hy = start.heart_y + st->dy;
        /* When several players arrive together, keep at most two 5x5
         * windows in flight. The generator has 64 full-chunk slots. */
        if (!staged && wga_enabled())
        {
            cm_request_square(floor_div(hx, WG_CHUNK), floor_div(hy, WG_CHUNK), CM_HEART_RADIUS, true);
            for (int j = n + 1; j < W.stamp_count; ++j)
            {
                const struct WorldStamp *next = &W.stamps[j];
                if (next->plyr < 0 || next->plyr >= PLAYERS_COUNT || !pmask_has(made, next->plyr))
                    continue;
                cm_request_square(floor_div(start.heart_x + next->dx, WG_CHUNK),
                    floor_div(start.heart_y + next->dy, WG_CHUNK), CM_HEART_RADIUS, false);
                break;
            }
        }
        int coming = 0;
        const int loaded = (staged && (start_coming_n < START_COMING_MAX)) ?
            load_start_staged((PlayerNumber)st->plyr, hx, hy, &coming) :
            world_load_chunks_round((MapSlabCoord)engine_slab_x(hx), (MapSlabCoord)engine_slab_y(hy), CM_HEART_RADIUS);
        char more[48] = "";
        if (coming > 0)
            snprintf(more, sizeof(more), ", %d more in the next turns", coming);
        SYNCLOG("World: player %d starts at world slab (%ld,%ld), %d chunks loaded%s%s", (int)st->plyr, (long)hx, (long)hy,
            loaded, more, (world_coop_partner(st->plyr) != PLAYER_NONE) ? " (an allied keeper's start)" : "");
        circles_welcome_mat((PlayerNumber)st->plyr, hx, hy);
        if (coming > 0)
            start_ground_coming((PlayerNumber)st->plyr, hx, hy);
    }
    return made;
}

/** After the level's players are set up: hearts, keepers. Called from the first world turn. */
/** Levels to 100 (2026-11-07): a creature's abilities in the order it learns them; the 1st and 2nd keep
 *  their levels, the 3rd comes at level 10, the 4th at 20, the 5th at 30 ... Every model, heroes too, but the Imp
 *  (the user, 2026-11-15: Imps keep their stock levels, Speed at 3 and Teleport at 10), and but for a creature whose own
 *  list already goes past level 10: that one was written for these levels and keeps them (the Vampire Lord mod, the
 *  user 2026-12-14: "Learns Drain at Level 6. Learns Armour at Level 10. Learns Slow at Level 15."). It gives the
 *  same result when run again (a load: a list moved before goes past 10 only where it is already as moved), and every
 *  creature's abilities follow at once. */
static TbBool abilities_spread = false;
static void world_spread_abilities(void)
{
    if (abilities_spread)
        return;
    abilities_spread = true;
#ifdef CREATURE_MAX_LEVEL_LIMIT
    const int level_cap = (int)creature_max_levels_for_owner(PLAYER0);
#else
    const int level_cap = CREATURE_MAX_LEVEL;
#endif
    if (level_cap <= CREATURE_MAX_LEVEL)
        return; /* creatures stop at level 10 here: the stock levels stay */
    int changed = 0;
    const long imp = get_id(creature_desc, "IMP");
    const long ghost = get_id(creature_desc, "GHOST");
    for (ThingModel model = 1; model < game.conf.crtr_conf.model_count; model++)
    {
        struct CreatureModelConfig *crconf = creature_stats_get(model);
        if (model == get_id(creature_desc,"WILL_O_WISP"))
            continue; /* Shock, Freeze and Lightning Bolt stay at 1, 7 and 10. */
        if (model == get_id(creature_desc,"SHADOW")) continue; /* Swipe at 3 and Vanish at 6. */
        if (model == get_id(creature_desc,"LICH")) continue;
        if (model == get_id(creature_desc,"WIGHT")) continue; /* 1, 3, 7 and 10 */
        if (model == get_id(creature_desc,"DROW")) continue; /* Four techniques at levels 1, 3, 6 and 10. */
        if (model == get_id(creature_desc,"EARTH_ELEMENTAL"))
            continue; /* Keep Boulder Throw at 3, Grab at 6 and Shatter at 10 in extended worlds. */
        if (model == ghost)
        {
            /* Consecration is automatic at 2. Offset the other Endless unlocks
             * once, including on worlds saved with the previous progression. */
            for (int i=0; i<LEARNED_INSTANCES_COUNT; ++i)
            {
                int level;
                switch (crconf->learned_instance_id[i])
                {
                case CrInst_INVISIBILITY: level=4; break;
                case CrInst_REBOUND: level=11; break;
                case CrInst_WIND: level=21; break;
                case CrInst_DRAIN: level=31; break;
                default: continue;
                }
                if (crconf->learned_instance_level[i]!=level)
                {
                    crconf->learned_instance_level[i]=level;
                    ++changed;
                }
            }
            continue;
        }
        if (model == imp || model == get_id(creature_desc,"CRAWLING_HAND"))
        {
            /* the Imp's abilities keep their stock levels; a world saved before has the moved ones in its config
               overlay, which the load puts back: the stock ones (the config as loaded from files) again */
            if (conf_baseline != NULL)
            {
                const struct CreatureModelConfig *stock = &conf_baseline->crtr_conf.model[model];
                for (int i = 0; i < LEARNED_INSTANCES_COUNT; i++)
                    if ((crconf->learned_instance_id[i] == stock->learned_instance_id[i]) &&
                        (crconf->learned_instance_level[i] != stock->learned_instance_level[i]))
                    {
                        crconf->learned_instance_level[i] = stock->learned_instance_level[i];
                        changed++;
                    }
            }
            continue;
        }
        int order[LEARNED_INSTANCES_COUNT];
        int n = 0, highest = 0;
        for (int i = 0; i < LEARNED_INSTANCES_COUNT; i++)
            if (crconf->learned_instance_id[i] > 0)
            {
                order[n++] = i;
                if (crconf->learned_instance_level[i] > highest)
                    highest = crconf->learned_instance_level[i];
            }
        if (highest > CREATURE_MAX_LEVEL)
            continue; /* written for levels past 10 (or moved here before): as it is */
        /* by the level it was learnt at, the slot order breaking ties */
        for (int a = 1; a < n; a++)
            for (int b = a; (b > 0) && (crconf->learned_instance_level[order[b - 1]] > crconf->learned_instance_level[order[b]]); b--)
            {
                const int t = order[b - 1];
                order[b - 1] = order[b];
                order[b] = t;
            }
        for (int r = 2; r < n; r++)
        {
            const unsigned char level = (unsigned char)((r - 1) * 10); /* the 3rd (r = 2) at 10, the 4th at 20 ... */
            if (crconf->learned_instance_level[order[r]] != level)
            {
                crconf->learned_instance_level[order[r]] = level;
                changed++;
            }
        }
    }
    const struct StructureList *slist = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex i = slist->index; (i > 0) && (guard++ <= (long)slist->count);)
    {
        struct Thing *thing = thing_get(i);
        if (thing_is_invalid(thing))
            break;
        i = thing->next_of_class;
        creature_increase_available_instances(thing);
    }
    if (changed > 0)
    {
        /* for example, the Wizard's */
        char levels[64] = "";
        const long wizard = get_id(creature_desc, "WIZARD");
        if (wizard > 0)
        {
            const struct CreatureModelConfig *crconf = creature_stats_get((ThingModel)wizard);
            for (int i = 0; i < LEARNED_INSTANCES_COUNT; i++)
                if (crconf->learned_instance_id[i] > 0)
                    snprintf(levels + strlen(levels), sizeof(levels) - strlen(levels), "%s%d", levels[0] ? "," : "", (int)crconf->learned_instance_level[i]);
        }
        char imp_levels[64] = "";
        if (imp > 0)
        {
            const struct CreatureModelConfig *crconf = creature_stats_get((ThingModel)imp);
            for (int i = 0; i < LEARNED_INSTANCES_COUNT; i++)
                if (crconf->learned_instance_id[i] > 0)
                    snprintf(imp_levels + strlen(imp_levels), sizeof(imp_levels) - strlen(imp_levels), "%s%d", imp_levels[0] ? "," : "", (int)crconf->learned_instance_level[i]);
        }
        SYNCLOG("World: creatures learn their 3rd ability at level 10, then every 10 levels (%d moved; the Wizard's at %s;"
            " the Imp's stay at %s)", changed, levels, imp_levels);
    }
}

/** Endless worlds (2026-11-07): an imp learns from mining gold, dense gold or gems (all three are valuable slabs: the
 *  same mining task). A turn of mining gives what a turn in a full training room gives it (its training work value at
 *  full efficiency), twice that on the way to levels 2 and 3 (the user, 2026-11-18: "the 2 first levels should receive
 *  double the XP ... to have Imps unlock their Speed spell at Level 3"); from level 3 on it is divided by the level less
 *  one, so each level after 3 comes slower. */
void world_imp_mined_gold(struct Thing *creatng)
{
    world_imp_mined_gold_for(creatng, 1);
}

/** The same for a possessed imp's dig (a shot, one swing at a time: the user, 2026-11-18: "imps are not receiving the
 *  XP while in possession"): the swing's turns at the same rate, so it learns as fast as when it mines by itself. */
void world_imp_mined_gold_swing(struct Thing *creatng)
{
    if (!thing_is_creature(creatng))
        return;
    const struct CreatureControl *cctrl = creature_control_get_from_thing(creatng);
    const int turns = (!creature_control_invalid(cctrl) && (cctrl->inst_total_turns > 0)) ? (int)cctrl->inst_total_turns : 8;
    world_imp_mined_gold_for(creatng, turns);
}

void world_imp_mined_gold_for(struct Thing *creatng, int turns)
{
    if (!world_uses_endless_rules() || !thing_is_creature(creatng) || (turns < 1))
        return;
    struct CreatureControl *cctrl = creature_control_get_from_thing(creatng);
    if (creature_control_invalid(cctrl) || cctrl->exp_level_up)
        return; /* a level-up is pending: it comes first */
    if (world_creature_growth_frozen(creatng))
        return; /* the caretaker keeps the dungeon: no experience (2026-11-13) */
    long gain = compute_creature_work_value_for_room_role(creatng, RoRoF_CrTrainExp, ROOM_EFFICIENCY_MAX);
    if (gain < 1)
        gain = 1;
    if (cctrl->exp_level < 2)
        gain *= 2; /* levels 1 and 2: double, so its Speed (level 3) comes sooner */
    else
        gain /= (long)cctrl->exp_level; /* level 3 (exp_level 2): half; level 4: a third ... */
    cctrl->exp_points += gain * turns * (1+world_keepsake_curse(creatng,WksC_Greed));
    if (check_experience_upgrade(creatng) && cctrl->exp_level_up)
        SYNCLOG("World: %s %d of player %d reaches level %d mining gold", thing_model_name(creatng), (int)creatng->index,
            (int)creatng->owner, (int)cctrl->exp_level + 2);
}

static void world_first_turn(void)
{
    world_pools_first_turn(); /* the script's pool, before any portal draws from it */
    const PlayerBitFlags new_seats = make_seat_starts(false); /* (the world is starting: all their ground at once) */
    bind_hearts();
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
    {
        if ((p == PLAYER0) || pmask_has(new_seats, p))
        {
            world_pools_seat_started(p);
            world_daynight_seat_started(p);
        }
    }
    world_progress_first_turn();
    /* a new seat starts with the gold the level gives PLAYER0 (the script's START_MONEY names PLAYER0 only) */
    struct Dungeon *first = get_players_num_dungeon(PLAYER0);
    if (!dungeon_invalid(first) && dm_match_active())
        first->total_money_owned = first->offmap_money_owned = dm_start_resource(wg_options(W.gen), WoMoney, 0);
    else if (!dungeon_invalid(first) && wg_options(W.gen)->delta[WoMoney])
        first->total_money_owned = first->offmap_money_owned = wg_value(wg_options(W.gen),WoMoney);
    if (!dungeon_invalid(first))
        W.start_money = first->total_money_owned;
    for (PlayerNumber p = 1; (p < PLAYERS_COUNT) && !dungeon_invalid(first); p++)
    {
        struct Dungeon *dungeon = get_players_num_dungeon(p);
        if (pmask_has(new_seats, p) && !dungeon_invalid(dungeon) && (dungeon->total_money_owned == 0))
        {
            dungeon->offmap_money_owned = first->offmap_money_owned;
            dungeon->total_money_owned = first->total_money_owned;
        }
    }
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
    {
        if (!world_player_is_human(p))
            continue;
        struct Thing *heartng = find_players_dungeon_heart(p);
        if (thing_exists(heartng))
            SYNCLOG("World: human player %d, heart %d at world slab (%ld,%ld)", (int)p, (int)heartng->index,
                (long)world_slab_x_of(subtile_slab(heartng->mappos.x.stl.num)),
                (long)world_slab_y_of(subtile_slab(heartng->mappos.y.stl.num)));
        else
            WARNLOG("World: human player %d has no heart", (int)p);
    }
    if (world_paged)
        cameras_to_hearts(PLAYER_NONE);
    setup_keepers();
    update_portals();
}

/** The users of a player (or of every human player: PLAYER_NONE) look at their heart. The cameras are game state,
 *  so on every machine all of them are set. */
static void cameras_to_hearts(PlayerNumber only)
{
    {
        for (NetUserId user = 0; user < MAX_NET_USERS; user++)
        {
            const PlayerNumber plyr_idx = get_net_user_player_number(user);
            struct UserState *ustate = get_user_state(user);
            if ((ustate == NULL) || !world_player_is_human(plyr_idx) || ((only != PLAYER_NONE) && (plyr_idx != only)))
                continue;
            struct DungeonCamera pose = ustate->dungeon_camera;
            if ((plyr_idx == PLAYER0) && (plyr_idx != respawn_seat) && !game.world_migration[PLAYER0].moved && !seat_has_stamp(PLAYER0))
            {
                pose.x = (MapCoord)(slab_subtile_center(engine_slab_x(W.home_x)) * COORD_PER_STL + COORD_PER_STL / 2);
                pose.y = (MapCoord)(slab_subtile_center(engine_slab_y(W.home_y)) * COORD_PER_STL + COORD_PER_STL / 2);
            } else
            {
                struct Thing *heartng = find_players_dungeon_heart(plyr_idx);
                if (!thing_exists(heartng))
                    continue;
                pose.x = heartng->mappos.x.val;
                pose.y = heartng->mappos.y.val;
            }
            ustate->dungeon_camera = pose;
            user_camera_jump(user, CJmp_Pose); /* every user's view, a joined one's too (local_screen_turns; the layer split, stage 3) */
        }
    }
}

/* D73: the turn a joined keeper's objective box opens (0: none). Some turns after its join: a cue given at the join itself
   is in the state of the keyframe the seat brings, which a joined screen takes as it is (local_ui.c), so never opened
   it (2026-12-07). 16 turns: single player's box opens at its level's turn 16. Not saved. */
#define FIRST_OBJECTIVE_BOX_TURNS 1 /* (then as its heart zoom ends, as single player's: first_objective_boxes) */
static GameTurn first_objective_box_at[PLAYERS_MAX];

/** D73 (2026-12-07): the level's first objective (its script's, given at the level's start) for a keeper who joins the
 *  running world: its event now and its box a little later, as single player's keeper gets them at the start. */
static void give_first_objective(PlayerNumber plyr_idx)
{
    if (dm_match_active())
        return;
    const char *text = level_first_objective_text();
    if ((text[0] == '\0') || (plyr_idx < 0) || (plyr_idx >= PLAYERS_COUNT))
        return;
    snprintf(game.evntbox_text_objective[plyr_idx], MESSAGE_TEXT_LEN, "%s", text); /* (set_level_objective's text) */
    display_objectives(plyr_idx, 0, 0);
    first_objective_box_at[plyr_idx] = game.play_gameturn + FIRST_OBJECTIVE_BOX_TURNS;
    SYNCLOG("World: player %d joined: it gets the level's first objective (its box opens at turn %lu)", (int)plyr_idx,
        (unsigned long)first_objective_box_at[plyr_idx]);
}

/** Is one of the keeper's users still zooming in to its heart at its start? (Its panel comes back as the zoom in ends,
 *  and single player's first objective box with it; the zoom out follows: D73.) */
static TbBool keeper_in_heart_zoom(PlayerNumber plyr_idx)
{
    for (NetUserId user = 0; user < MAX_NET_USERS; user++)
    {
        if (!user_present(user) || (get_net_user_player_number(user) != plyr_idx))
            continue;
        const struct UserState *ustate = get_user_state(user);
        if (!user_state_invalid(ustate) && (ustate->instance_num == PI_HeartZoom))
            return true;
    }
    return false;
}

/* the boxes give_first_objective put off: each opens as its keeper's zoom in to the heart ends, as single player's (the
   panel and the objective's event button come back then; the zoom out goes on) */
static void first_objective_boxes(void)
{
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
    {
        if ((first_objective_box_at[p] != 0) && (game.play_gameturn >= first_objective_box_at[p]) && !keeper_in_heart_zoom(p))
        {
            first_objective_box_at[p] = 0;
            player_ui_cue(p, UiC_NewObjective, 0);
            SYNCLOG("World: player %d's first objective box opens now", (int)p);
        }
    }
}

/** A keeper new to the running world opens with the zoom out of its Dungeon Heart, as single player's level does: the
 *  game loop gives it only to the users there at the level's start (2026-12-07; a joined screen resumes it from the
 *  keyframe its seat brings, local_ui.c ui_resume). Not on a respawn, nor for a dedicated server's own user. */
static void heart_zoom_for_joiner(PlayerNumber plyr_idx)
{
    for (NetUserId user = 0; user < MAX_NET_USERS; user++)
    {
        if (!user_present(user) || (get_net_user_player_number(user) != plyr_idx))
            continue;
        if ((user == SERVER_ID) && netstate_dedicated())
            continue;
        if (user_has_heart_zoom(user))
            set_user_instance(user, PI_HeartZoom, 0);
    }
}

/** One seat, or a pair's two (co-op: the second is PLAYER_NONE otherwise), join the running world. */
static void seats_joined(PlayerNumber first, PlayerNumber second)
{
    if (!W.active || !world_paged)
        return;
    const int64_t join_t0 = world_prof_now();
    const PlayerBitFlags made = make_seat_starts(true);
    const int64_t join_t1 = world_prof_now();
    bind_hearts();
    for (int k = 0; k < 2; k++)
    {
        const PlayerNumber plyr_idx = (k == 0) ? first : second;
        if (plyr_idx == PLAYER_NONE)
            continue;
        struct Dungeon *dungeon = get_players_num_dungeon(plyr_idx);
        if ((dm_room.active || pmask_has(made, plyr_idx)) && !dungeon_invalid(dungeon) && (dungeon->total_money_owned == 0))
        {
            dungeon->offmap_money_owned = W.start_money;
            dungeon->total_money_owned = W.start_money;
        }
        /* the keeper's start (exploration, cameras, allies) now that it has a heart */
        init_player(get_player(plyr_idx), 0);
        if (dm_room.active || pmask_has(made, plyr_idx))
        {
            world_pools_seat_started(plyr_idx);   /* a fresh pool of its own, */
            world_daynight_seat_started(plyr_idx); /* and its days count from today */
        }
        world_progress_new_player(plyr_idx);
        world_perks_seat_started(plyr_idx); /* what the player keeps from earlier starts (by player, not seat) */
        cameras_to_hearts(plyr_idx);
        if (dm_room.active) {
            for (int i = 0; i < dm_room.roster.count; ++i)
                if (dm_player(i) != plyr_idx && dm_room.roster.member[i].team ==
                    dm_room.roster.member[dm_seat(plyr_idx)].team) coop_apply(plyr_idx,dm_player(i));
        }
        if (!dm_room.active && respawn_seat != plyr_idx)
            heart_zoom_for_joiner(plyr_idx); /* (as single player's level opens) */
        if (respawn_seat != plyr_idx)
            give_first_objective(plyr_idx); /* (not again on a respawn) */
        const struct Thing *heartng = find_players_dungeon_heart(plyr_idx);
        SYNCLOG("World: player %d joined the running world%s, heart %d", (int)plyr_idx,
            pmask_has(made, plyr_idx) ? " with a new start dungeon" : "", thing_exists(heartng) ? (int)heartng->index : 0);
    }
    coop_keep(); /* a new start sets the keeper's allies anew: its partner is one again */
    if (join_t0 != 0) /* KFX_WORLD_PROFILE: what a join cost the turn it came in */
        SYNCLOG("World profile: player %d's join took %.1f ms of this turn (finding its start's place %.1f, the ground "
            "that came at once %.1f, the keeper's setup %.1f)", (int)first, (double)(world_prof_now() - join_t0) / 1e6,
            (double)start_ns_place / 1e6, (double)(join_t1 - join_t0 - start_ns_place) / 1e6,
            (double)(world_prof_now() - join_t1) / 1e6);
}

void world_seat_joined(PlayerNumber plyr_idx)
{
    seats_joined(plyr_idx, PLAYER_NONE);
}

void world_seats_joined_coop(PlayerNumber first, PlayerNumber second)
{
    world_coop_bond(first, second);
    seats_joined(first, second);
}

void world_coop_seat_taken(PlayerNumber plyr_idx)
{
    if ((plyr_idx < 0) || (plyr_idx >= PLAYERS_MAX))
        return;
    coop_held[plyr_idx] = 0;
    world_perks_seat_started(plyr_idx); /* now that the seat has its player */
    cameras_to_hearts(plyr_idx);
}

/******************************************************************************/
/* Start again (2026-11-08): a defeated keeper's seat is freed - everything it owned becomes nobody's, its creatures
   and traps go, what it had seen is forgotten - and the same player takes it again with a new start dungeon at the
   next point of the spawn spiral: the start's gold (10,000) and kit, player level 1, its records from zero (XP,
   levels and records belong to the seat). What a player keeps through it is kept by player (world_perks_*). */

/** The seat's creatures and traps in the loaded window go; its ground, rooms, doors and other things become
 *  nobody's. Returns how many slabs changed hands. */
static void seat_creatures_and_traps_go(PlayerNumber p, int *creatures_out, int *traps_out)
{
    int creatures = 0, traps = 0;
    {
        const struct StructureList *slist = get_list_for_thing_class(TCls_Creature);
        long guard = 0;
        for (ThingIndex i = slist->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
        {
            struct Thing *thing = thing_get(i);
            if (thing_is_invalid(thing))
                break;
            i = thing->next_of_class;
            if (thing->owner != p)
                continue;
            kill_creature(thing, INVALID_THING, -1, CrDed_NoEffects | CrDed_NoUnconscious | CrDed_NoRebirth);
            creatures++;
        }
    }
    {
        const struct StructureList *slist = get_list_for_thing_class(TCls_Trap);
        long guard = 0;
        for (ThingIndex i = slist->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
        {
            struct Thing *thing = thing_get(i);
            if (thing_is_invalid(thing))
                break;
            i = thing->next_of_class;
            if (thing->owner != p)
                continue;
            destroy_trap(thing);
            traps++;
        }
    }
    *creatures_out = creatures;
    *traps_out = traps;
}

static int free_seat_loaded(PlayerNumber p, int *creatures_out)
{
    int creatures = 0, traps = 0, slabs = 0;
    seat_creatures_and_traps_go(p, &creatures, &traps);
    /* its ground: rooms (the whole room at its first slab), doors, claimed paths and walls */
    for (struct WorldPage *pg = wp_first(); pg != NULL; pg = pg->next)
    {
        for (int j = 0; j < WP_CHUNK_SLAB_CELLS; j++)
        {
            const MapSlabCoord sx = (MapSlabCoord)(pg->cx * WP_CHUNK_SLABS + j % WP_CHUNK_SLABS);
            const MapSlabCoord sy = (MapSlabCoord)(pg->cy * WP_CHUNK_SLABS + j / WP_CHUNK_SLABS);
            struct SlabMap *slb = get_slabmap_block(sx, sy);
            if (slabmap_block_invalid(slb) || (slabmap_owner(slb) != p))
                continue;
            change_slab_owner_from_script(sx, sy, game.neutral_player_num);
            slabs++;
        }
        wp_forget_player(pg, p);
    }
    /* what is still its own (gold, books, lights ...) */
    {
        const struct StructureList *slist = get_list_for_thing_class(TCls_Object);
        long guard = 0;
        for (ThingIndex i = slist->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
        {
            struct Thing *thing = thing_get(i);
            if (thing_is_invalid(thing))
                break;
            i = thing->next_of_class;
            if (thing->owner == p)
                thing->owner = game.neutral_player_num;
        }
    }
    SYNCLOG("World: player %d's seat freed in the loaded window: %d creatures and %d traps gone, %d slabs nobody's",
        (int)p, creatures, traps, slabs);
    *creatures_out = creatures;
    return slabs;
}

/** What is left of a seat in one record: its slabs and things become nobody's, its creatures and traps go, its
 *  revealed and dig marks are cleared. True when the record changed. */
static TbBool record_free_seat(struct WorldChunkData *cd, PlayerNumber p, uint8_t wown)
{
    TbBool changed = false;
    for (int i = 0; i < WG_CHUNK_CELLS; i++)
    {
        if (cd->owner[i] == wown)
        {
            cd->owner[i] = WOwn_Neutral;
            changed = true;
        }
        if (pmask_has(cd->dig[i], p))
        {
            pmask_del(&cd->dig[i], p);
            changed = true;
        }
    }
    for (int i = 0; i < CHUNK_STL_CELLS; i++)
    {
        if (pmask_has(cd->revealed[i], p))
        {
            pmask_del(&cd->revealed[i], p);
            changed = true;
        }
    }
    int remap[WORLD_MAX_THINGS_PER_CHUNK]; /* (not static: job threads run this for several records at once) */
    const int old_count = cd->thing_count;
    int n = 0;
    for (int t = 0; t < old_count; t++)
    {
        struct WorldThing th = cd->things[t];
        if (th.owner == wown)
        {
            changed = true;
            if ((th.oclass == TCls_Creature) || (th.oclass == TCls_Trap))
            {
                remap[t] = -1;
                continue;
            }
            th.owner = WOwn_Neutral;
        }
        remap[t] = n;
        cd->things[n++] = th;
    }
    cd->thing_count = n;
    int ne = 0;
    for (int e = 0; e < cd->ext_count; e++)
    {
        const int o = cd->ext[e].ordinal;
        if ((o >= old_count) || (remap[o] < 0))
            continue;
        cd->ext[ne] = cd->ext[e];
        cd->ext[ne].ordinal = (uint16_t)remap[o];
        ne++;
    }
    cd->ext_count = ne;
    return changed;
}

/** The keys of the stored records (storing a record may move the table's slots); free() the result. */
static int32_t *store_keys(int *count)
{
    *count = 0;
    int32_t *keys = (int32_t *)malloc(sizeof(int32_t) * 2 * (size_t)(W.store.count + 1));
    if (keys == NULL)
        return NULL;
    for (uint32_t s = 0; (s < W.store.cap) && (*count < (int)W.store.count); s++)
    {
        const struct ChunkSlot *slot = &W.store.slots[s];
        if (slot->used && (slot->data != NULL))
        {
            keys[2 * *count] = slot->cx;
            keys[2 * *count + 1] = slot->cy;
            (*count)++;
        }
    }
    return keys;
}

/** The same in the stored (frozen) ground. Returns the records changed. */
/* Each stored record is read, freed of the seat and packed again on the job threads (audit 2026-11-21: one after
   another this held a big server for seconds at every Start again, reset or delete: ~0.1 ms a record, 20,000 records);
   the store itself is only changed afterwards, here, in the keys' order: the same records as before. */
static struct WorldChunkData respawn_chunk; /* (the main thread's record in a dungeon reset) */
struct FreeSeatJob {
    int32_t *keys;
    int count;
    PlayerNumber p;
    uint8_t wown;
    uint8_t **z;      /* per key: its new packed record, NULL when unchanged */
    uint32_t *zlen;
    TbBool moving;
};

static void free_seat_job(uint32_t start, uint32_t end, uint32_t thread, void *args)
{
    (void)thread;
    const struct FreeSeatJob *job = (const struct FreeSeatJob *)args;
    struct WorldChunkData *cd = (struct WorldChunkData *)malloc(sizeof(struct WorldChunkData));
    for (uint32_t k = start; k < end; k++)
    {
        const int32_t x = job->keys[2*k], y = job->keys[2*k+1];
        job->z[k] = NULL;
        const TbBool live = job->zlen[k] != 0;
        job->zlen[k] = UINT32_MAX; /* failed preflight */
        if (!cd || !load_chunk_record(x,y,cd)) continue;
        /* A live page supersedes its old snapshot. Never apply the reset
         * rule that discards creatures to a keeper's still-frozen troops. */
        if (job->moving && !live)
        {
            int t;
            for (t = 0; t < cd->thing_count; t++)
                if (cd->things[t].owner == job->wown && cd->things[t].oclass == TCls_Creature)
                    break;
            if (t < cd->thing_count) continue;
        }
        job->zlen[k] = 0;
        if (record_free_seat(cd,job->p,job->wown) && !record_pack(cd,&job->z[k],&job->zlen[k]))
        {
            job->z[k] = NULL;
            job->zlen[k] = UINT32_MAX;
        }
    }
    free(cd);
}

static int free_seat_finish(struct FreeSeatJob *job, TbBool apply)
{
    int changed = 0;
    if (job->z)
        for (int k = 0; k < job->count; k++)
        {
            if (!job->z[k]) continue;
            if (!apply) free(job->z[k]);
            else if (store_packed_record(job->keys[2*k],job->keys[2*k+1],job->z[k],job->zlen[k]))
                changed++;
        }
    free(job->z);
    free(job->zlen);
    free(job->keys);
    if (apply) peek_cache_drop();
    return changed;
}

static TbBool free_seat_prepare(PlayerNumber p, TbBool moving, struct FreeSeatJob *job)
{
    job->moving = moving;
    job->p = p;
    job->wown = (p == PLAYER0) ? (uint8_t)WOwn_Player : (uint8_t)(WOwn_HumanBase + p);
    job->keys = store_keys(&job->count);
    if (!job->keys) return false;
    job->z = calloc((size_t)job->count+1,sizeof(*job->z));
    job->zlen = calloc((size_t)job->count+1,sizeof(*job->zlen));
    if (job->z && job->zlen)
    {
        /* wp_page updates a shared lookup cache. Snapshot page presence
         * on this thread before the workers reuse zlen for packed sizes. */
        if (moving)
            for (int k = 0; k < job->count; k++)
                job->zlen[k] = wp_page(engine_chunk_of(job->keys[2*k]),engine_chunk_of(job->keys[2*k+1])) != NULL;
        kfx_parallel_for((uint32_t)job->count,16,free_seat_job,job);
        int k = 0;
        while (k < job->count && job->zlen[k] != UINT32_MAX) k++;
        if (!moving || k == job->count) return true;
        WARNLOG("Co-op: relocation deferred for keeper %d, frozen record unavailable or occupied",(int)p);
    }
    free_seat_finish(job,false);
    return false;
}

static int free_seat_stored(PlayerNumber p)
{
    struct FreeSeatJob job;
    const int64_t t0 = get_time_tick_ns();
    if (!free_seat_prepare(p,false,&job)) return 0;
    const int changed = free_seat_finish(&job,true);
    SYNCLOG("World: player %d's things taken out of %d stored chunks (%d changed) in %.1f ms", (int)p, job.count,
        changed, (double)(get_time_tick_ns() - t0) / 1e6);
    return changed;
}

/** The seat's dungeon as at its first start: no heart, no gold, no tasks, no research or manufacture under way,
 *  no records. What the level allows (rooms, powers, creatures) stays; the kit is applied again after. A reset
 *  (keep_records) only empties the dungeon: research and manufacture, records and modifiers stay. */
static void seat_dungeon_reset(PlayerNumber p, TbBool keep_records)
{
    struct Dungeon *dungeon = get_players_num_dungeon(p);
    if (dungeon_invalid(dungeon))
        return;
    dungeon->dnheart_idx = 0;
    dungeon->backup_heart_idx = 0;
    dungeon->free_soul_idx = 0;
    dungeon->heart_destroy_state = 0;
    dungeon->heart_destroy_turn = 0;
    memset(dungeon->things_in_hand, 0, sizeof(dungeon->things_in_hand));
    dungeon->num_things_in_hand = 0;
    memset(dungeon->summon_list, 0, sizeof(dungeon->summon_list));
    dungeon->num_summon = 0;
    dungeon->sight_casted_thing_idx = 0;
    memset(dungeon->soe_explored_flags, 0, sizeof(dungeon->soe_explored_flags));
    dungeon->cta_start_turn = 0;
    dungeon->must_obey_turn = 0;
    dungeon->hold_audience_cast_turn = 0;
    memset(dungeon->task_list, 0, sizeof(dungeon->task_list));
    dungeon->task_count = 0;
    dungeon->highest_task_number = 0;
    dungeon->digger_stack_length = 0;
    dungeon->digger_stack_update_turn = 0;
    dungeon->total_money_owned = 0;
    dungeon->offmap_money_owned = 0;
    memset(dungeon->event_button_index, 0, sizeof(dungeon->event_button_index));
    memset(dungeon->visible_battles, 0, sizeof(dungeon->visible_battles));
    dungeon->devastation_turn = 0;
    dungeon->last_creature_dropped_gameturn = 0;
    dungeon->total_area = 0;
    dungeon->room_manage_area = 0;
    dungeon->total_rooms = 0;
    dungeon->total_doors = 0;
    if (keep_records)
        return;
    dungeon->research_progress = 0;
    dungeon->total_research_points = 0;
    dungeon->last_research_complete_gameturn = 0;
    dungeon->manufacture_progress = 0;
    dungeon->manufacture_class = 0;
    dungeon->manufacture_kind = 0;
    dungeon->manufacture_level = 0;
    dungeon->total_manufacture_points = 0;
    dungeon->turn_last_manufacture = 0;
    dungeon->manufacture_gold = 0;
    memset(&dungeon->lvstats, 0, sizeof(dungeon->lvstats));
    dungeon->manage_score = 0;
    dungeon->total_score = 0;
    dungeon->score = 0;
    dungeon->max_gameplay_score = 0;
    dungeon->battles_lost = 0;
    dungeon->battles_won = 0;
    memset(dungeon->battles_lost_vs, 0, sizeof(dungeon->battles_lost_vs));
    memset(dungeon->battles_won_vs, 0, sizeof(dungeon->battles_won_vs));
    dungeon->rooms_destroyed = 0;
    dungeon->spells_stolen = 0;
    dungeon->times_broken_into = 0;
    dungeon->gold_pots_stolen = 0;
    dungeon->doors_destroyed = 0;
    dungeon->creatures_annoyed = 0;
    dungeon->total_experience_creatures_gained = 0;
    memset(dungeon->creature_models_joined, 0, sizeof(dungeon->creature_models_joined));
    memset(dungeon->creature_awarded, 0, sizeof(dungeon->creature_awarded));
    memset(dungeon->creature_sacrifice, 0, sizeof(dungeon->creature_sacrifice));
    memset(dungeon->creature_sacrifice_exp, 0, sizeof(dungeon->creature_sacrifice_exp));
    dungeon->chickens_sacrificed = 0;
    dungeon->gold_piles_sacrificed = 0;
    memset(dungeon->dead_creatures, 0, sizeof(dungeon->dead_creatures));
    dungeon->dead_creatures_count = 0;
    dungeon->dead_creature_idx = 0;
    memset(dungeon->tortured_creatures, 0, sizeof(dungeon->tortured_creatures));
    dungeon->bodies_rotten_for_vampire = 0;
    dungeon->fights_num = 0;
    dungeon->evil_creatures_converted = 0;
    dungeon->good_creatures_converted = 0;
    dungeon->creatures_transferred = 0;
    dungeon->traps_sold = 0;
    dungeon->doors_sold = 0;
    dungeon->creatures_total_pay = 0;
    dungeon->creatures_total_backpay = 0;
    dungeon->portal_scavenge_boost = 0;
    dungeon->modifier.health = 100;
    dungeon->modifier.strength = 100;
    dungeon->modifier.armour = 100;
    dungeon->modifier.spell_damage = 100;
    dungeon->modifier.speed = 100;
    dungeon->modifier.pay = 100;
    dungeon->modifier.training_cost = 100;
    dungeon->modifier.scavenging_cost = 100;
    dungeon->modifier.loyalty = 100;
}

TbBool world_local_camera_to(MapCoord x, MapCoord y)
{
    const NetUserId user = get_my_user();
    struct UserState *ustate = get_user_state(user);
    if (!W.active || user_state_invalid(ustate))
        return false;
    struct DungeonCamera pose = ustate->dungeon_camera;
    pose.x = x;
    pose.y = y;
    ustate->dungeon_camera = pose;
    sync_local_camera_pose(user, &pose);
    SYNCLOG("World: this machine's camera goes to subtile (%d,%d)", (int)coord_subtile(x), (int)coord_subtile(y));
    return true;
}

TbBool world_local_camera_to_heart(void)
{
    const NetUserId user = get_my_user();
    const PlayerNumber plyr = get_net_user_player_number(user);
    struct UserState *ustate = get_user_state(user);
    const struct Thing *heartng = find_players_dungeon_heart(plyr);
    if (!W.active || user_state_invalid(ustate) || !thing_exists(heartng))
        return false;
    struct DungeonCamera pose = ustate->dungeon_camera;
    pose.x = heartng->mappos.x.val;
    pose.y = heartng->mappos.y.val;
    ustate->dungeon_camera = pose;
    sync_local_camera_pose(user, &pose);
    SYNCLOG("World: this machine's camera goes to the new heart at subtile (%d,%d)", (int)heartng->mappos.x.stl.num,
        (int)heartng->mappos.y.stl.num);
    return true;
}

/** Game logic (its test hooks): this machine's user's camera goes to a place, and its view follows at the turn's end
 *  (the camera cue; the layer split, stage 3). world_local_camera_to is the screen layer's own. */
TbBool world_user_view_to(MapCoord x, MapCoord y)
{
    const NetUserId user = get_my_user();
    struct UserState *ustate = get_user_state(user);
    if (!W.active || user_state_invalid(ustate))
        return false;
    ustate->dungeon_camera.x = x;
    ustate->dungeon_camera.y = y;
    user_camera_jump(user, CJmp_Pose);
    SYNCLOG("World: this machine's camera goes to subtile (%d,%d)", (int)coord_subtile(x), (int)coord_subtile(y));
    return true;
}

TbBool world_user_view_to_heart(void)
{
    const PlayerNumber plyr = get_net_user_player_number(get_my_user());
    const struct Thing *heartng = find_players_dungeon_heart(plyr);
    if (!thing_exists(heartng))
        return false;
    return world_user_view_to(heartng->mappos.x.val, heartng->mappos.y.val);
}

TbBool world_seat_can_respawn(PlayerNumber p)
{
    if (dm_match_active())
        return false;
    if (!W.active || !world_paged || (W.gen == NULL) || (p < 0) || (p >= PLAYERS_COUNT) || (p >= PLAYERS_MAX))
        return false;
    const struct PlayerInfo *player = get_player(p);
    return player_exists(player) && world_player_is_human(p) && (player->victory_state == VicS_LostLevel);
}

static TbBool seat_delete(PlayerNumber p, const char *farewell, const char *how, char *why, size_t why_len);

TbBool world_seat_respawn(PlayerNumber p)
{
    if (!world_seat_can_respawn(p))
    {
        SYNCLOG("World: player %d can't start again (not a defeated keeper of an endless world)", (int)p);
        return false;
    }
    struct PlayerInfo *player = get_player(p);
    if (world_seat_is_coop(p))
    {
        /* party dungeons: a defeated co-op keeper's party has ended, and its dungeon goes; the player joins again (a
           solo dungeon of theirs, or a new co-op dungeon with a party) */
        char why[128];
        SYNCLOG("World: player %d (%s) was a defeated co-op keeper: its dungeon is deleted", (int)p, player->player_name);
        return seat_delete(p, "Your co-op dungeon is gone. Join the world again: on your own for your solo dungeon, with "
            "a party for a new co-op dungeon.", "defeated", why, sizeof(why));
    }
    SYNCLOG("World: player %d (%s) starts again: its seat is freed and taken again with a new start", (int)p, player->player_name);
    /* 1. the seat is freed: its leftovers are nobody's, its records from zero */
    int creatures = 0;
    const int slabs = free_seat_loaded(p, &creatures);
    const int records = free_seat_stored(p);
    for (int i = 0; i < W.portal_count; i++)
        if (W.portals[i].owner == p)
            W.portals[i].owner = -1;
    int retired = 0;
    for (int n = 0; n < W.stamp_count; n++)
    {
        if (W.stamps[n].plyr == p)
        {
            W.stamps[n].plyr = WORLD_STAMP_RETIRED;
            retired++;
        }
    }
    world_progress_seat_reset(p, true); /* (the same player: its lifetime record stays) */
    world_raids_player_retreat(p);
    seat_dungeon_reset(p, false);
    /* 2. taken again: undefeated, at the next point of the spiral, as a joiner */
    player->victory_state = VicS_Undecided;
    for (NetUserId user = 0; user < MAX_NET_USERS; user++)
    {
        if (get_net_user_player_number(user) != p)
            continue;
        set_user_work_state(user, PSt_CtrlDungeon, 0);
        set_user_view_type(user, PVT_DungeonTop);
        get_user_state(user)->controlled_thing_idx = 0;
    }
    respawn_seat = p;
    world_seat_joined(p);
    respawn_seat = PLAYER_NONE;
    if (netstate_is_server())
    {
        /* its thin clients get the whole state again, as a joiner does: the new ground, what it sees, the camera */
        for (NetUserId user = SERVER_ID + 1; user < MAX_NET_USERS; user++)
            if ((get_net_user_player_number(user) == p) && (netstate.users[user].progress != USER_UNUSED))
                netstate_server_request_keyframe(user);
    }
    const struct Thing *heartng = find_players_dungeon_heart(p);
    SYNCLOG("World: player %d started again (%d slabs and %d stored chunks given up, %d creatures gone, %d old start retired)%s",
        (int)p, slabs, records, creatures, retired, thing_exists(heartng) ? "" : ": NO new start (no place for one)");
    if (!thing_exists(heartng))
    {
        server_admin_log("warn", "%s could not start again: no place for a new start dungeon", server_admin_player_name(p));
        set_player_as_lost_level(player); /* still defeated: the player is asked again */
        return false;
    }
    {
        const struct Dungeon *dungeon = get_players_num_dungeon(p);
        SYNCLOG("World: player %d's new start: heart %d at world slab (%ld,%ld), %ld gold, level %d (%u XP), %d creatures",
            (int)p, (int)heartng->index, (long)world_slab_x_of(subtile_slab(heartng->mappos.x.stl.num)),
            (long)world_slab_y_of(subtile_slab(heartng->mappos.y.stl.num)), dungeon_invalid(dungeon) ? 0L : (long)dungeon->total_money_owned,
            world_player_level(p), (unsigned)world_player_xp(p), dungeon_invalid(dungeon) ? 0 : (int)(dungeon->num_active_creatrs + dungeon->num_active_diggers));
    }
    server_admin_log("join", "%s started again with a new start dungeon (seat %d)", server_admin_player_name(p), (int)p);
    return true;
}

/******************************************************************************/
/* Dungeon reset (2026-11-09, Keeper Server's /reset): a keeper's dungeon is wiped - the ground it had is made again
   from the world's generator, its creatures, traps and gold go - and the same seat starts at the next point of the
   spawn spiral with a new start dungeon and the start's gold. Unlike "Start again", what the player has earned stays:
   level, XP, records, research and the passive upgrades. Works for a player online or away (the caretaker). */

static struct ChunkTable reset_chunks;      /* the loaded world chunks to make again (keys only) */
static struct WorldChunkData reset_fresh;

static TbBool chunk_in_box(int64_t cx, int64_t cy, const int64_t *box)
{
    return (box != NULL) && (cx * WG_CHUNK <= box[2]) && (box[0] <= cx * WG_CHUNK + WG_CHUNK - 1) &&
        (cy * WG_CHUNK <= box[3]) && (box[1] <= cy * WG_CHUNK + WG_CHUNK - 1);
}

/** Can a creature stand on this slab of a chunk record (not inside rock, a wall or liquid)? */
static TbBool record_slab_open(const struct WorldChunkData *cd, int i)
{
    const SlabKind k = cd->kind[i];
    if (cd->wall[i] || (k == SlbT_LAVA) || (k == SlbT_WATER))
        return false;
    const struct SlabConfigStats *stats = get_slab_kind_stats(k);
    return (stats == NULL) || ((stats->block_flags & (SlbAtFlg_Blocking | SlbAtFlg_Filled)) == 0);
}

/** A chunk made again from the generator (the old start no longer copied in). The other keepers' creatures standing
 *  there stay (on open ground: a slab of rock under one is dug out), and so does what the other players had seen. */
static void remake_chunk(const struct WorldChunkData *old, int32_t cx, int32_t cy, PlayerNumber p, uint8_t wown,
    TbBool origin_home, int *kept_creatures)
{
    struct WorldChunkData *cd = &reset_fresh;
    generate_chunk_data(cx, cy, cd);
    if (origin_home)
    {
        /* player 0's dungeon was the level's own start, which the generator makes there: its slabs become earth,
           its things go, and so do objects left on the new earth */
        uint8_t earthed[WG_CHUNK_CELLS];
        memset(earthed, 0, sizeof(earthed));
        for (int i = 0; i < WG_CHUNK_CELLS; i++)
        {
            if (cd->owner[i] != WOwn_Player)
                continue;
            cd->kind[i] = SlbT_EARTH;
            cd->owner[i] = WOwn_Neutral;
            cd->wall[i] = 0;
            cd->door[i] = 0;
            earthed[i] = 1;
        }
        int n = 0;
        for (int t = 0; t < cd->thing_count; t++)
        {
            const struct WorldThing *th = &cd->things[t];
            const int lx = (int)max(0L, min((long)WG_CHUNK - 1, (long)(th->x / COORD_PER_STL / STL_PER_SLB)));
            const int ly = (int)max(0L, min((long)WG_CHUNK - 1, (long)(th->y / COORD_PER_STL / STL_PER_SLB)));
            if ((th->owner == WOwn_Player) || earthed[ly * WG_CHUNK + lx])
                continue;
            cd->things[n++] = *th;
        }
        cd->thing_count = n;
        cd->ext_count = 0; /* a generated chunk has none */
    }
    if (old != NULL)
    {
        for (int i = 0; i < CHUNK_STL_CELLS; i++)
        {
            cd->revealed[i] = old->revealed[i];
            pmask_del(&cd->revealed[i], p);
        }
        for (int t = 0; (t < old->thing_count) && (cd->thing_count < WORLD_MAX_THINGS_PER_CHUNK); t++)
        {
            struct WorldThing th = old->things[t];
            if ((th.oclass != TCls_Creature) || (th.owner == WOwn_Neutral) || (th.owner == WOwn_Heroes) || (th.owner == wown))
                continue;
            if (th.flags & WTF_Lair)
                th.z = -1; /* its lair went with the old ground */
            th.flags &= (uint8_t)~(WTF_Lair | WTF_Prisoner | WTF_Tortured | WTF_LaidToRest);
            const int lx = (int)max(0L, min((long)WG_CHUNK - 1, (long)(th.x / COORD_PER_STL / STL_PER_SLB)));
            const int ly = (int)max(0L, min((long)WG_CHUNK - 1, (long)(th.y / COORD_PER_STL / STL_PER_SLB)));
            const int i = ly * WG_CHUNK + lx;
            if (!record_slab_open(cd, i))
            {
                cd->kind[i] = SlbT_PATH;
                cd->owner[i] = WOwn_Neutral;
                cd->wall[i] = 0;
                cd->door[i] = 0;
            }
            const int ord = cd->thing_count;
            cd->things[cd->thing_count++] = th;
            for (int e = 0; e < old->ext_count; e++)
            {
                if ((old->ext[e].ordinal != t) || (cd->ext_count >= WORLD_MAX_THINGS_PER_CHUNK))
                    continue;
                cd->ext[cd->ext_count] = old->ext[e];
                cd->ext[cd->ext_count].ordinal = (uint16_t)ord;
                cd->ext_count++;
            }
            (*kept_creatures)++;
        }
    }
    if (!store_chunk_record(cd))
        ERRORLOG("World: chunk (%d,%d) could not be stored after a reset", (int)cx, (int)cy);
    /* the minimap's memory of it: unknown again */
    struct ChunkSlot *mem = table_find(&W.memory, cx, cy);
    if ((mem != NULL) && (mem->data != NULL))
    {
        memset(mem->data, 0, mem->len);
        world_memory_gen++;
    }
}

/** Has the chunk record ground of a human seat other than this one? */
static TbBool record_has_other_seat(const struct WorldChunkData *cd, uint8_t wown);

/* A dungeon reset's store pass, the part the job threads can do: each record that is not made again is freed of the
   seat and packed (remake[k] = 0); a record to be made again is left to the main thread (remake[k] = 1). */
struct ResetSeatJob {
    struct FreeSeatJob base;
    const int64_t *boxp;
    uint8_t *remake;
};

static void reset_seat_job(uint32_t start, uint32_t end, uint32_t thread, void *args)
{
    (void)thread;
    struct ResetSeatJob *job = (struct ResetSeatJob *)args;
    struct WorldChunkData *cd = (struct WorldChunkData *)malloc(sizeof(struct WorldChunkData));
    for (uint32_t k = start; k < end; k++)
    {
        const int32_t cx = job->base.keys[2 * k], cy = job->base.keys[2 * k + 1];
        job->base.z[k] = NULL;
        job->remake[k] = 1;
        if ((cd == NULL) || !load_chunk_record(cx, cy, cd))
            continue;
        TbBool remake = (table_find(&reset_chunks, cx, cy) != NULL) || chunk_in_box(cx, cy, job->boxp);
        for (int i = 0; (i < WG_CHUNK_CELLS) && !remake; i++)
            remake = (cd->owner[i] == job->base.wown);
        if (remake)
            continue;
        job->remake[k] = 0;
        if (record_free_seat(cd, job->base.p, job->base.wown) && !record_pack(cd, &job->base.z[k], &job->base.zlen[k]))
            job->base.z[k] = NULL;
    }
    free(cd);
}

static TbBool record_has_other_seat(const struct WorldChunkData *cd, uint8_t wown)
{
    for (int i = 0; i < WG_CHUNK_CELLS; i++)
    {
        const uint8_t o = cd->owner[i];
        if ((o != wown) && ((o == WOwn_Player) || (o > WOwn_HumanBase)))
            return true;
    }
    return false;
}

/** A reset in a chunk the seat shares with another player (an allied keeper's dungeon is next door; 2026-11-10): only
 *  the seat's own ground is made again from the generator (plain earth where the generator has a structure), and its
 *  things go with it. Everything else in the chunk stays as it is. */
static void reset_shared_chunk(struct WorldChunkData *cd, int32_t cx, int32_t cy, PlayerNumber p, uint8_t wown,
    int *kept_creatures)
{
    struct WorldChunkData *fresh = &reset_fresh;
    const TbBool have_fresh = generate_chunk_data(cx, cy, fresh);
    static uint8_t gone[WG_CHUNK_CELLS];
    for (int i = 0; i < WG_CHUNK_CELLS; i++)
    {
        gone[i] = (cd->owner[i] == wown);
        pmask_del(&cd->dig[i], p);
        if (!gone[i])
            continue;
        SlabKind k = SlbT_EARTH;
        if (have_fresh && (fresh->owner[i] == WOwn_Neutral) && !fresh->wall[i] && (fresh->door[i] == 0))
        {
            const SlabKind fk = fresh->kind[i];
            if ((fk == SlbT_ROCK) || (fk == SlbT_GOLD) || (fk == SlbT_DENSEGOLD) || (fk == SlbT_GEMS) || (fk == SlbT_LAVA) ||
                (fk == SlbT_WATER) || (fk == SlbT_PATH))
                k = fk;
        }
        cd->kind[i] = k;
        cd->owner[i] = WOwn_Neutral;
        cd->health[i] = 0;
        cd->wall[i] = 0;
        cd->door[i] = 0;
        cd->texture[i] = cd->texture_initial[i];
        cd->dig[i] = pmask_none();
    }
    for (int i = 0; i < CHUNK_STL_CELLS; i++)
        pmask_del(&cd->revealed[i], p);
    static int remap[WORLD_MAX_THINGS_PER_CHUNK];
    const int old_count = cd->thing_count;
    int n = 0;
    for (int t = 0; t < old_count; t++)
    {
        struct WorldThing th = cd->things[t];
        const int lx = (int)max(0L, min((long)WG_CHUNK - 1, (long)(th.x / COORD_PER_STL / STL_PER_SLB)));
        const int ly = (int)max(0L, min((long)WG_CHUNK - 1, (long)(th.y / COORD_PER_STL / STL_PER_SLB)));
        const int i = ly * WG_CHUNK + lx;
        TbBool keep = true;
        if (th.owner == wown)
        {
            /* its creatures and traps went before; what is left on its ground goes with it, the rest is nobody's */
            keep = !gone[i] && (th.oclass != TCls_Creature) && (th.oclass != TCls_Trap);
            th.owner = WOwn_Neutral;
        } else if (gone[i])
        {
            /* another keeper's creature standing there stays (the slab under it open); things go with the ground */
            keep = (th.oclass == TCls_Creature) && (th.owner != WOwn_Neutral) && (th.owner != WOwn_Heroes);
            if (keep)
            {
                if (th.flags & WTF_Lair)
                    th.z = -1;
                th.flags &= (uint8_t)~(WTF_Lair | WTF_Prisoner | WTF_Tortured | WTF_LaidToRest);
                if (!record_slab_open(cd, i))
                    cd->kind[i] = SlbT_PATH;
                (*kept_creatures)++;
            }
        }
        remap[t] = keep ? n : -1;
        if (keep)
            cd->things[n++] = th;
    }
    cd->thing_count = n;
    int ne = 0;
    for (int e = 0; e < cd->ext_count; e++)
    {
        const int o = cd->ext[e].ordinal;
        if ((o >= old_count) || (remap[o] < 0))
            continue;
        cd->ext[ne] = cd->ext[e];
        cd->ext[ne].ordinal = (uint16_t)remap[o];
        ne++;
    }
    cd->ext_count = ne;
    if (!store_chunk_record(cd))
        ERRORLOG("World: chunk (%d,%d) could not be stored after a reset", (int)cx, (int)cy);
    struct ChunkSlot *mem = table_find(&W.memory, cx, cy);
    if ((mem != NULL) && (mem->data != NULL))
    {
        memset(mem->data, 0, mem->len);
        world_memory_gen++;
    }
}

void world_user_leaves_creature(int user)
{
    /* (audit 2026-12-16 MP-3: a player who quit, crashed or dropped while possessing left the creature controlled,
       unseen and still for good, and saved so: Continue brought it back that way) */
    if (!world_mode_active() || netstate_is_client()) /* mp: server */
        return;
    struct UserState *ustate = get_user_state(user);
    if (user_state_invalid(ustate) || (ustate->controlled_thing_idx <= 0))
        return;
    struct Thing *ctrl = thing_get(ustate->controlled_thing_idx);
    if (!thing_exists(ctrl) || (ctrl->class_id != TCls_Creature))
        return;
    if (ustate->view_type == PVT_CreatureContrl)
    {
        SYNCLOG("World: user %d leaves the %s (index %d) it possessed", (int)user, thing_model_name(ctrl), (int)ctrl->index);
        leave_creature_as_controller(user, ctrl);
    } else if (ustate->view_type == PVT_CreaturePasngr)
        leave_creature_as_passenger(user, ctrl);
}

int world_release_orphan_possessions(void)
{
    /* a world saved by an older build may hold a creature its player left while possessing it: controlled, unseen and
       still for good (audit 2026-12-16 MP-3). A server opening the world lets go of every one no joined user drives
       (spectator spirits are release_stray_spectators' in net_spectator.c). */
    if (!world_mode_active() || netstate_is_client()) /* mp: server */
        return 0;
    int freed = 0;
    const struct StructureList *slist = get_list_for_thing_class(TCls_Creature);
    ThingIndex i = slist->index;
    long guard = 0;
    while ((i != 0) && (guard++ <= (long)THINGS_COUNT))
    {
        struct Thing *thing = thing_get(i);
        if (thing_is_invalid(thing))
            break;
        i = thing->next_of_class;
        struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        if (creature_control_invalid(cctrl) || !flag_is_set(thing->alloc_flags, TAlF_IsControlled) ||
            flag_is_set(cctrl->creature_state_flags, TF2_Spectator))
            continue;
        TbBool held = false;
        for (NetUserId u = SERVER_ID + 1; (u < MAX_NET_USERS) && !held; u++)
            held = user_present(u) && (get_user_state(u)->controlled_thing_idx == thing->index);
        if (held)
            continue;
        struct UserState *host = get_user_state(SERVER_ID); /* (the server's own user drives nothing: it watches) */
        if (!user_state_invalid(host) && (host->controlled_thing_idx == thing->index))
        {
            host->controlled_thing_idx = 0;
            host->controlled_thing_creatrn = 0;
        }
        thing->alloc_flags &= ~TAlF_IsControlled;
        thing->rendering_flags &= ~TRF_Invisible;
        set_start_state(thing);
        cctrl->max_speed = calculate_correct_creature_maxspeed(thing);
        const struct CreatureModelConfig *crconf = creature_stats_get_from_thing(thing);
        if ((thing->light_id != 0) && !crconf->illuminated && !creature_under_spell_effect(thing, CSAfF_Light))
        {
            light_delete_light(thing->light_id); /* (the possession's light, as leave_creature_as_controller) */
            thing->light_id = 0;
        }
        SYNCLOG("World: a %s of player %d (index %d) was saved possessed by a player who had left: it is let go",
            thing_model_name(thing), (int)thing->owner, (int)thing->index);
        freed++;
    }
    return freed;
}

/** Users of the seat out of a creature and back over the dungeon. */
static void seat_users_to_dungeon(PlayerNumber p)
{
    for (NetUserId user = 0; user < MAX_NET_USERS; user++)
    {
        if (get_net_user_player_number(user) != p)
            continue;
        struct UserState *ustate = get_user_state(user);
        if (ustate == NULL)
            continue;
        struct Thing *ctrl = thing_get(ustate->controlled_thing_idx);
        if ((ustate->controlled_thing_idx > 0) && thing_exists(ctrl))
        {
            if (ustate->view_type == PVT_CreatureContrl)
                leave_creature_as_controller(user, ctrl);
            else if (ustate->view_type == PVT_CreaturePasngr)
                leave_creature_as_passenger(user, ctrl);
        }
        set_user_instance(user, PI_Unset, false);
        set_user_work_state(user, PSt_CtrlDungeon, 0);
        set_user_view_type(user, PVT_DungeonTop);
        ustate->controlled_thing_idx = 0;
    }
}

static TbBool seat_reset_ex(PlayerNumber p, char *why, size_t why_len, TbBool restart)
{
    if (!W.active || !world_paged || (W.gen == NULL) || (p < 0) || (p >= PLAYERS_COUNT) || (p >= PLAYERS_MAX) ||
        !player_exists(get_player(p)) || !world_player_is_human(p))
    {
        snprintf(why, why_len, "not a keeper of this endless world");
        return false;
    }
    struct PlayerInfo *player = get_player(p);
    if ((player->victory_state != VicS_Undecided) && (player->victory_state != VicS_LostLevel))
    {
        snprintf(why, why_len, "the level is over for this player");
        return false;
    }
    int64_t ndx = 0, ndy = 0;
    if (restart && !choose_start_offset(p, &ndx, &ndy))
    {
        snprintf(why, why_len, "no place for a new start dungeon");
        return false;
    }
    if (restart && (W.stamp_count >= WORLD_MAX_STAMPS))
    {
        /* checked before anything is wiped (it was found only after the dungeon had gone; audit 2026-11-09) */
        snprintf(why, why_len, "the world's %d start places are used up", WORLD_MAX_STAMPS);
        return false;
    }
    const uint8_t wown = (p == PLAYER0) ? (uint8_t)WOwn_Player : (uint8_t)(WOwn_HumanBase + p);
    const TbBool cared = world_caretaker_active(p);
    if (restart)
        SYNCLOG("World: player %d (%s): the dungeon is reset (a new start at offset %ld,%ld)", (int)p, player->player_name,
            (long)ndx, (long)ndy);
    else
        SYNCLOG("World: player %d (%s): the dungeon is deleted (its ground made again)", (int)p, player->player_name);
    {
        /* party dungeons: the party has ended; the partner's co-op dungeon stays theirs */
        const PlayerNumber mate = world_coop_partner(p);
        if (world_seat_is_coop(p))
            seat_partner_tokens[p] = COOP_SEAT_ORPHAN;
        if ((mate != PLAYER_NONE) && world_seat_is_coop(mate))
            seat_partner_tokens[mate] = COOP_SEAT_ORPHAN;
    }
    world_coop_unbond(p); /* co-op: the alliance of a party lasts until this */
    /* the old start's box: its stamp, or the level's own start for player 0 */
    int64_t box[4];
    const int64_t *boxp = NULL;
    TbBool origin_home = false;
    for (int n = 0; n < W.stamp_count; n++)
    {
        if (W.stamps[n].plyr != p)
            continue;
        stamp_rect(&W.stamps[n], &box[0], &box[1], &box[2], &box[3]);
        boxp = box;
    }
    if ((boxp == NULL) && (p == PLAYER0))
    {
        const struct WorldStamp home = {PLAYER0, 0, 0};
        stamp_rect(&home, &box[0], &box[1], &box[2], &box[3]);
        boxp = box;
        origin_home = true;
    }
    /* 1. out of any creature, the hand emptied at the heart */
    if (hh_shared(p))
        hh_leave(game.hh_owner[p]);
    seat_users_to_dungeon(p);
    {
        struct Thing *heartng = find_players_dungeon_heart(p);
        if (thing_exists(heartng))
            dump_all_held_things_on_map(p, heartng->mappos.x.stl.num, heartng->mappos.y.stl.num);
    }
    /* 2. the loaded chunks to make again: those with ground of the seat's, or in the old start's box */
    table_clear(&reset_chunks);
    int nloaded = 0;
    for (struct WorldPage *pg = wp_first(); pg != NULL; pg = pg->next)
    {
        const int64_t wcx = page_world_cx(pg), wcy = page_world_cy(pg);
        TbBool hit = chunk_in_box(wcx, wcy, boxp);
        for (int i = 0; (i < WP_CHUNK_SLAB_CELLS) && !hit; i++)
            hit = (slabmap_owner(&pg->slab[i]) == p);
        if (hit && (table_insert(&reset_chunks, (int32_t)wcx, (int32_t)wcy) != NULL))
            nloaded++;
    }
    int32_t *loaded = (int32_t *)malloc(sizeof(int32_t) * 2 * (size_t)(nloaded + 1));
    if (loaded == NULL)
    {
        snprintf(why, why_len, "out of memory");
        return false;
    }
    {
        int n = 0;
        for (uint32_t s = 0; (s < reset_chunks.cap) && (n < nloaded); s++)
        {
            if (!reset_chunks.slots[s].used)
                continue;
            loaded[2 * n] = reset_chunks.slots[s].cx;
            loaded[2 * n + 1] = reset_chunks.slots[s].cy;
            n++;
        }
        nloaded = n;
    }
    /* 3. its creatures and traps go; what it had seen is forgotten */
    int creatures = 0, traps = 0;
    seat_creatures_and_traps_go(p, &creatures, &traps);
    for (struct WorldPage *pg = wp_first(); pg != NULL; pg = pg->next)
        wp_forget_player(pg, p);
    /* the powers it has, by level: spells researched in a Library are its books there, which go with the old ground
       (audit 2026-11-09) */
    uint16_t magic_had[POWER_TYPES_MAX];
    {
        const struct Dungeon *dungeon = get_players_num_dungeon(p);
        for (int k = 0; k < POWER_TYPES_MAX; k++)
            magic_had[k] = dungeon_invalid(dungeon) ? 0 : (uint16_t)dungeon->magic_level[k];
    }
    /* 4. those chunks freeze into the store (its heart and rooms with them) */
    for (int k = 0; k < nloaded; k++)
        cm_unload_chunk(loaded[2 * k], loaded[2 * k + 1]);
    /* 5. the old start is no longer copied into new ground */
    for (int n = 0; n < W.stamp_count; n++)
        if (W.stamps[n].plyr == p)
            W.stamps[n].plyr = WORLD_STAMP_WIPED;
    /* 6. the store: those chunks and every record with ground of the seat's (or in the box) are made again; in the
          others what is left of the seat's is nobody's */
    int remade = 0, freed = 0, kept = 0, shared = 0;
    {
        int nkeys = 0;
        int32_t *keys = store_keys(&nkeys);
        struct WorldChunkData *cd = &respawn_chunk;
        /* the records only freed of the seat are made on the job threads first (audit 2026-11-21: seconds on a big
           server); those made again, and the store's changes, follow in the keys' order as before */
        struct ResetSeatJob rj;
        memset(&rj, 0, sizeof(rj));
        rj.base.keys = keys;
        rj.base.p = p;
        rj.base.wown = wown;
        rj.boxp = boxp;
        if (keys != NULL)
        {
            rj.base.z = (uint8_t **)calloc((size_t)nkeys + 1, sizeof(uint8_t *));
            rj.base.zlen = (uint32_t *)calloc((size_t)nkeys + 1, sizeof(uint32_t));
            rj.remake = (uint8_t *)calloc((size_t)nkeys + 1, 1);
            if ((rj.base.z != NULL) && (rj.base.zlen != NULL) && (rj.remake != NULL))
                kfx_parallel_for((uint32_t)nkeys, 16, reset_seat_job, &rj);
            else
            {
                free(rj.base.z);
                free(rj.base.zlen);
                free(rj.remake);
                memset(&rj, 0, sizeof(rj)); /* (one after another, as before) */
            }
        }
        for (int k = 0; (keys != NULL) && (k < nkeys); k++)
        {
            const int32_t cx = keys[2 * k], cy = keys[2 * k + 1];
            if ((rj.remake != NULL) && !rj.remake[k])
            {
                if ((rj.base.z[k] != NULL) && store_packed_record(cx, cy, rj.base.z[k], rj.base.zlen[k]))
                    freed++;
                continue;
            }
            if (!load_chunk_record(cx, cy, cd))
                continue;
            TbBool remake = (table_find(&reset_chunks, cx, cy) != NULL) || chunk_in_box(cx, cy, boxp);
            for (int i = 0; (i < WG_CHUNK_CELLS) && !remake; i++)
                remake = (cd->owner[i] == wown);
            if (remake && record_has_other_seat(cd, wown))
            {
                /* another player's ground is in it (an allied keeper's dungeon beside this one): that stays */
                reset_shared_chunk(cd, cx, cy, p, wown, &kept);
                remade++;
                shared++;
            } else
            if (remake)
            {
                remake_chunk(cd, cx, cy, p, wown, origin_home, &kept);
                remade++;
            } else
            if (record_free_seat(cd, p, wown) && store_chunk_record(cd))
                freed++;
        }
        free(rj.base.z);
        free(rj.base.zlen);
        free(rj.remake);
        free(keys);
        peek_cache_drop();
    }
    /* 7. the loaded ones come back, made again */
    const uint32_t now = (uint32_t)max((long)game.play_gameturn, 1L);
    int reloaded = 0;
    for (int k = 0; k < nloaded; k++)
        reloaded += cm_load_chunk(loaded[2 * k], loaded[2 * k + 1], now) ? 1 : 0;
    free(loaded);
    cm_after_changes();
    /* 8. what is still the seat's in the loaded ground (gold, books ...) is nobody's */
    {
        const struct StructureList *slist = get_list_for_thing_class(TCls_Object);
        long guard = 0;
        for (ThingIndex i = slist->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
        {
            struct Thing *thing = thing_get(i);
            if (thing_is_invalid(thing))
                break;
            i = thing->next_of_class;
            if ((thing->owner == p) && !thing_is_dungeon_heart(thing))
                thing->owner = game.neutral_player_num;
        }
    }
    for (int i = 0; i < W.portal_count; i++)
        if (W.portals[i].owner == p)
            W.portals[i].owner = -1;
    world_raids_player_retreat(p);
    residence_clear(p);
    seat_dungeon_reset(p, true);
    if (!restart)
    {
        /* deleted (party dungeons, 2026-11-10): no new start; the seat is freed once its player has gone */
        if (cared)
            world_caretaker_end(p);
        SYNCLOG("World: player %d's dungeon deleted: %d chunks made again (%d were loaded, %d loaded again; in %d shared "
            "with other players only its own ground), %d other records freed, %d creatures and %d traps gone", (int)p, remade,
            nloaded, reloaded, shared, freed, creatures, traps);
        return true;
    }
    /* 9. a new start at the next point of the spiral, as a joiner (the kit isn't given again: what was unlocked stays) */
    if (cared)
        world_caretaker_end(p);
    player->victory_state = VicS_Undecided;
    respawn_seat = p;
    world_seat_joined(p);
    respawn_seat = PLAYER_NONE;
    {
        /* the spells it had come back (a reset keeps research) */
        struct Dungeon *dungeon = get_players_num_dungeon(p);
        int restored = 0;
        for (int k = 1; (k < POWER_TYPES_MAX) && (k < game.conf.magic_conf.power_types_count) && !dungeon_invalid(dungeon); k++)
        {
            for (int guard = 0; (dungeon->magic_level[k] < magic_had[k]) && (guard < 16); guard++)
            {
                if (!add_power_to_player(k, p))
                    break;
                restored++;
            }
        }
        if (restored > 0)
            SYNCLOG("World: player %d's reset: %d spell level(s) researched in the Library given back", (int)p, restored);
    }
    if (cared)
        world_caretaker_start(p); /* still away: the caretaker keeps the new dungeon */
    if (netstate_is_server())
    {
        for (NetUserId user = SERVER_ID + 1; user < MAX_NET_USERS; user++)
            if ((get_net_user_player_number(user) == p) && (netstate.users[user].progress != USER_UNUSED))
                netstate_server_request_keyframe(user);
    }
    const struct Thing *heartng = find_players_dungeon_heart(p);
    SYNCLOG("World: player %d's dungeon reset: %d chunks made again (%d were loaded, %d loaded again; in %d shared with "
        "other players only its own ground), %d other records freed, %d creatures and %d traps gone, %d other keepers' "
        "creatures kept; %s", (int)p, remade, nloaded, reloaded, shared, freed, creatures, traps, kept,
        thing_exists(heartng) ? "new start placed" : "NO new start");
    if (!thing_exists(heartng))
    {
        set_player_as_lost_level(player); /* no dungeon at all: "Start again" is offered */
        snprintf(why, why_len, "the new start dungeon could not be placed");
        return false;
    }
    {
        const struct Dungeon *dungeon = get_players_num_dungeon(p);
        SYNCLOG("World: player %d's new start: heart %d at world slab (%ld,%ld), %ld gold, level %d (%u XP)", (int)p,
            (int)heartng->index, (long)world_slab_x_of(subtile_slab(heartng->mappos.x.stl.num)),
            (long)world_slab_y_of(subtile_slab(heartng->mappos.y.stl.num)),
            dungeon_invalid(dungeon) ? 0L : (long)dungeon->total_money_owned, world_player_level(p), (unsigned)world_player_xp(p));
    }
    return true;
}

TbBool world_seat_reset(PlayerNumber p, char *why, size_t why_len)
{
    return seat_reset_ex(p, why, why_len, true);
}

/******************************************************************************/
/* Party dungeons (2026-11-10): deleting a dungeon (!delete dungeon, a defeated or long-unplayed co-op dungeon). The
   dungeon is wiped as by a reset, without a new start; the seat stops being its player's, and once its player has gone
   it is a free seat again, for anyone who joins. */

/** The seat's player, when online (a thin client's user), or INVALID_USER_ID. */
static NetUserId seat_online_user(PlayerNumber p)
{
    if ((p < 0) || (p >= PLAYERS_COUNT))
        return INVALID_USER_ID;
    const struct PlayerInfo *player = get_player(p);
    if (!player_exists(player) || player_is_placeholder(player))
        return INVALID_USER_ID;
    const NetUserId u = get_player_primary_user(player);
    return ((u > SERVER_ID) && (u < MAX_NET_USERS)) ? u : INVALID_USER_ID;
}

static void seat_notice(PlayerNumber p, const char *text)
{
    const NetUserId u = seat_online_user(p);
    if (u != INVALID_USER_ID)
        server_admin_notice(u, text);
}

/** Deletes the seat's dungeon; its player (when online) is sent back to the World List with the farewell. */
static TbBool seat_delete(PlayerNumber p, const char *farewell, const char *how, char *why, size_t why_len)
{
    if (world_seat_deleted(p))
    {
        snprintf(why, why_len, "the dungeon is deleted already");
        return false;
    }
    const PlayerNumber mate = world_coop_partner(p);
    const TbBool coop = world_seat_is_coop(p);
    char name[64];
    snprintf(name, sizeof(name), "%s", server_admin_player_name(p));
    if (!seat_reset_ex(p, why, why_len, false))
        return false;
    hh_forget_home(p);
    world_seek_release(p);
    seat_tokens[p] = 0;
    seat_partner_tokens[p] = 0;
    seat_played_at[p] = 0;
    coop_held[p] = 0;
    pmask_add(&seats_to_free, p);
    server_admin_log("world", "%s's %s dungeon was deleted (%s; seat %d)", name, coop ? "co-op" : "solo", how, (int)p);
    if (coop && (mate != PLAYER_NONE))
    {
        char text[200];
        snprintf(text, sizeof(text), "%s deleted their co-op dungeon: your party has ended. To start a new co-op dungeon "
            "together, delete yours too (!delete dungeon).", name);
        seat_notice(mate, text);
    }
    if ((farewell != NULL) && (seat_online_user(p) != INVALID_USER_ID))
        server_admin_drop_seat(p, farewell);
    return true;
}

TbBool world_seat_delete_by_server(PlayerNumber p, char *why, size_t why_len)
{
    /* the server program's Reset (the user, 2026-11-15: "when I reset a dungeon of a user from the server program, their
       seat is also cleared"): the dungeon is deleted and the seat stops being theirs, as with !delete dungeon; online,
       they go back to the World List, and come in again as a new player (a new start, level and research from zero) */
    if (!W.active || !world_paged || !netstate_is_server())
    {
        snprintf(why, why_len, "only on a server's endless world");
        return false;
    }
    return seat_delete(p, "The server reset your dungeon: join again for a new start", "by the server", why, why_len);
}

void world_seats_rename(uint64_t token, const char *name)
{
    /* a player who renamed itself (the user, 2026-11-15: "I was Hamas, now KIMCHI"): all its seats, solo and co-op,
       take the name it plays under now (the seats are its by its token; the old name stayed on the seat it wasn't
       playing, and the server program listed one player twice) */
    if ((token == 0) || (name == NULL) || (name[0] == '\0'))
        return;
    for (PlayerNumber p = 0; (p < PLAYERS_COUNT) && (p < PLAYERS_MAX); p++)
    {
        struct PlayerInfo *player = get_player(p);
        if ((seat_tokens[p] != token) || !player_exists(player) || pmask_has(seats_to_free, p) ||
            (strcmp(player->player_name, name) == 0))
            continue;
        SYNCLOG("World: seat %d's player %s is %s now", (int)p, player->player_name, name);
        snprintf(player->player_name, sizeof(player->player_name), "%s", name);
    }
}

/** A deleted seat whose player has gone: a seat nobody has had (player 0, the level's own, is retired instead: it stays
 *  a defeated seat nobody comes back to). */
static void seat_free(PlayerNumber p)
{
    residence_clear(p);
    struct PlayerInfo *player = get_player(p);
    pmask_del(&seats_to_free, p);
    world_caretaker_end(p);
    struct Dungeon *dungeon = get_players_num_dungeon(p);
    if (!dungeon_invalid(dungeon) && ((dungeon->computer_enabled & 0x01) != 0))
        toggle_computer_player(p);
    world_progress_seat_reset(p, false);
    seat_dungeon_reset(p, false);
    world_social_seat_freed(p); /* (its friends and requests go with its player) */
    memset(player->player_name, 0, sizeof(player->player_name));
    /* nobody's ally any more, either way, and its own colour again (a party's seat had a borrowed one; the next player
       here inherited both: co-op audit 2026-11-15) */
    for (PlayerNumber q = 0; q < PLAYERS_COUNT; q++)
    {
        if ((q == p) || player_invalid(get_player(q)))
            continue;
        set_player_ally_locked(p, q, false);
        set_player_ally_locked(q, p, false);
        set_ally_with_player(p, q, false);
        set_ally_with_player(q, p, false);
    }
    if (!dungeon_invalid(dungeon))
    {
        static const unsigned char extra_colours[] = {PLAYER_NEUTRAL, 1, 2, 3, 6, 7, 8};
        dungeon->color_idx = (p < COLOURS_COUNT) ? (unsigned char)p : extra_colours[(p - COLOURS_COUNT) % (int)sizeof(extra_colours)];
    }
    world_coop_refresh();
    if (p == PLAYER0)
    {
        player->allocflags &= ~PlaF_CompCtrl;
        player->allocflags |= PlaF_Placeholder;
        player->victory_state = VicS_LostLevel;
    } else
    {
        player->allocflags &= ~(PlaF_Allocated | PlaF_Seat | PlaF_Placeholder | PlaF_CompCtrl);
        player->victory_state = VicS_Undecided;
    }
    SYNCLOG("World: seat %d is free again (its dungeon was deleted)", (int)p);
}

TbBool world_seat_delete_by_player(PlayerNumber p)
{
    char why[128] = "";
    if (!W.active || !world_paged || !netstate_is_server() || (seat_online_user(p) == INVALID_USER_ID))
    {
        SYNCLOG("World: player %d can't delete its dungeon here (a server's thin client only)", (int)p);
        return false;
    }
    if (!seat_delete(p, "Dungeon deleted", "by its player", why, sizeof(why)))
    {
        char text[160];
        snprintf(text, sizeof(text), "Your dungeon couldn't be deleted: %s.", why);
        seat_notice(p, text);
        return false;
    }
    return true;
}

/** Test hook KFX_WORLD_COOPEXPIRE=<seconds>: how long an unplayed co-op dungeon lasts (default 15 days). */
static int64_t coop_expire_seconds(void)
{
    static int64_t secs = -1;
    if (secs < 0)
    {
        const char *env = getenv("KFX_WORLD_COOPEXPIRE");
        secs = ((env != NULL) && (atoll(env) > 0)) ? atoll(env) : (int64_t)COOP_EXPIRE_DAYS * 24 * 3600;
    }
    return secs;
}

/** The server, every 32 turns: deleted seats freed once their players have gone; co-op dungeons played now noted; a
 *  defeated co-op keeper ends its party (and its dungeon goes once its player has); co-op dungeons nobody of the party
 *  has played for COOP_EXPIRE_DAYS are deleted. */
static void coop_upkeep(void)
{
    if (!W.active || !world_paged || !network_is_active() || !netstate_is_server() || ((game.play_gameturn % 32) != 5))
        return;
    const uint64_t now = (uint64_t)time(NULL);
    for (PlayerNumber p = 0; (p < PLAYERS_COUNT) && (p < PLAYERS_MAX); p++)
    {
        struct PlayerInfo *player = get_player(p);
        if (pmask_has(seats_to_free, p))
        {
            if (!player_exists(player) || (get_player_primary_user(player) < 0))
                seat_free(p);
            continue;
        }
        if (!world_seat_is_coop(p) || !player_exists(player) || (coop_held[p] != 0))
            continue; /* (a seat held for a party's second player is its: not deleted while it comes) */
        const TbBool online = (seat_online_user(p) != INVALID_USER_ID);
        {
            /* said once each time: an away co-op dungeon's heart freezes (unless another player's things keep it) */
            static PlayerBitFlags said_frozen;
            const TbBool frozen = !online && !world_human_heart_loaded(p);
            if (frozen && !pmask_has(said_frozen, p))
            {
                pmask_add(&said_frozen, p);
                SYNCLOG("World: co-op seat %d's player is away: its dungeon is frozen", (int)p);
            } else if (!frozen && pmask_has(said_frozen, p))
            {
                pmask_del(&said_frozen, p);
                SYNCLOG("World: co-op seat %d's dungeon is loaded again%s", (int)p, online ? " (its player is back)" : "");
            }
        }
        if (online || (seat_played_at[p] == 0))
            seat_played_at[p] = now;
        char why[128];
        if (player->victory_state == VicS_LostLevel)
        {
            if (seat_partner_tokens[p] != COOP_SEAT_ORPHAN)
            {
                const PlayerNumber mate = world_coop_partner(p);
                seat_partner_tokens[p] = COOP_SEAT_ORPHAN;
                if ((mate != PLAYER_NONE) && world_seat_is_coop(mate))
                {
                    seat_partner_tokens[mate] = COOP_SEAT_ORPHAN;
                    char text[200];
                    snprintf(text, sizeof(text), "%s was defeated: your party has ended. To start a new co-op dungeon "
                        "together, delete yours (!delete dungeon).", server_admin_player_name(p));
                    seat_notice(mate, text);
                }
                world_coop_unbond(p);
                server_admin_player_event(p, "%s was defeated: the party has ended", server_admin_player_name(p));
            }
            if (!online)
                seat_delete(p, NULL, "defeated", why, sizeof(why));
            continue;
        }
        if (online || (player->victory_state != VicS_Undecided))
            continue;
        const PlayerNumber mate = world_coop_partner(p);
        uint64_t last = seat_played_at[p];
        if ((mate != PLAYER_NONE) && world_seat_is_coop(mate))
        {
            if (seat_online_user(mate) != INVALID_USER_ID)
                continue;
            if (seat_played_at[mate] > last)
                last = seat_played_at[mate];
        }
        if ((now > last) && ((int64_t)(now - last) > coop_expire_seconds()))
        {
            SYNCLOG("World: co-op seat %d unplayed for %ld s: deleted", (int)p, (long)(now - last));
            seat_delete(p, NULL, "nobody of its party played it", why, sizeof(why));
        }
    }
}

/** Test hook KFX_WORLD_TAGDIG: reads the variable once. */
#include "world_residence.inc"

static const char *world_tagdig_env(void)
{
    static const char *env = NULL;
    static TbBool read = false;
    if (!read)
    {
        env = getenv("KFX_WORLD_TAGDIG");
        read = true;
    }
    return ((env != NULL) && (env[0] != '\0')) ? env : NULL;
}

/** Test hook: logs the player's dig tasks (count, world bounding box, how many lie on the window's outer ring). */
static void world_log_dig_tasks(const char *when)
{
    if (world_tagdig_env() == NULL)
        return;
    struct Dungeon *dungeon = get_players_num_dungeon(PLAYER0);
    if (dungeon_invalid(dungeon))
        return;
    int n = 0, on_edge = 0;
    int64_t wx1 = 0, wy1 = 0, wx2 = 0, wy2 = 0;
    long imax = min((long)dungeon->highest_task_number, (long)MAPTASKS_COUNT);
    for (long i = 0; i < imax; i++)
    {
        const struct MapTask *mtask = &dungeon->task_list[i];
        if (mtask->kind == 0)
            continue;
        MapSlabCoord sx = subtile_slab(stl_num_decode_x(mtask->coords)), sy = subtile_slab(stl_num_decode_y(mtask->coords));
        int64_t wx, wy;
        world_slab_to_world(sx, sy, &wx, &wy);
        if (n == 0)
        {
            wx1 = wx2 = wx;
            wy1 = wy2 = wy;
        }
        wx1 = min(wx1, wx); wx2 = max(wx2, wx); wy1 = min(wy1, wy); wy2 = max(wy2, wy);
        if ((sx <= 1) || (sy <= 1) || (sx >= game.map_tiles_x - 2) || (sy >= game.map_tiles_y - 2))
            on_edge++;
        n++;
    }
    SYNCLOG("World tagdig %s: %d dig tasks, world slabs x %lld..%lld y %lld..%lld, %d on the window's outer ring",
        when, n, (long long)wx1, (long long)wx2, (long long)wy1, (long long)wy2, on_edge);
}

/** Test hook: KFX_WORLD_TAGDIG="dx,dy,w,h[,1[,n]]" marks that rectangle of slabs (relative to the player's heart) for
 *  digging as the player at turn 30, the way a drag with the hand does; with ,1 it reveals the rectangle first; with a
 *  sixth number n it is marked again every n turns, as a player keeps marking a road, and the log says how far from
 *  the heart the imps have been. Only read in world levels. */
/** Test hook KFX_WORLD_TESTGOLD="dx,dy,w,h": at turn 25 the earth there (slabs from player 0's heart) is gold. */
/** Test hook KFX_WORLD_TESTZOOM="zoom[@T]": this machine's dungeon view zooms to zoom (520 far to 12000 near) at turn
 *  T (default 40), for close-up screenshots of the 3D view's effects. */
/* KFX_MODEL_FOLLOW="cgi[@T]" (3D creature models' screenshots, 2026-12-04): from turn T (default 40), every 10 turns,
   this machine's dungeon view centres on the first of its creatures showing animation cgi (CGI_*: 4 digging, 7 the
   claiming dance, 2 dragging, 3 fighting) */
static void world_testfollow(void)
{
    static int cgi = -2;
    static long from = 40;
    if (cgi == -2)
    {
        const char *env = getenv("KFX_MODEL_FOLLOW");
        cgi = (env != NULL) ? atoi(env) : -1;
        const char *at = (env != NULL) ? strchr(env, '@') : NULL;
        if (at != NULL)
            from = atol(at + 1);
    }
    if ((cgi < 0) || ((long)game.play_gameturn < from) || ((game.play_gameturn % 10) != 0))
        return;
    struct Dungeon *dungeon = get_players_num_dungeon(my_player_number);
    struct UserState *ustate = get_user_state(get_my_user());
    if (dungeon_invalid(dungeon) || user_state_invalid(ustate))
        return;
    ThingIndex lists[2] = {dungeon->digger_list_start, dungeon->creatr_list_start};
    for (int l = 0; l < 2; l++)
    {
        int guard = 0;
        for (ThingIndex i = lists[l]; (i > 0) && (guard++ < CREATURES_COUNT);)
        {
            struct Thing *thing = thing_get(i);
            struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
            if (!thing_exists(thing) || creature_control_invalid(cctrl))
                break;
            if (thing->anim_sprite == get_creature_anim(thing, (unsigned short)cgi))
            {
                struct DungeonCamera pose = ustate->dungeon_camera;
                pose.x = thing->mappos.x.val;
                pose.y = thing->mappos.y.val;
                ustate->dungeon_camera = pose;
                user_camera_jump(get_my_user(), CJmp_Pose); /* (local_screen_turns; the layer split, stage 3) */
                return;
            }
            i = cctrl->players_next_creature_idx;
        }
    }
}

static void world_testzoom(void)
{
    const char *env = getenv("KFX_WORLD_TESTZOOM");
    const char *at = (env != NULL) ? strchr(env, '@') : NULL;
    /* once, at T or the first turn played after it (a thin client calls this too, from its test input, and may play
       several turns at once) */
    static TbBool zoomed = false;
    if ((env == NULL) || zoomed || (game.play_gameturn < (GameTurn)((at != NULL) ? atol(at + 1) : 40)))
        return;
    zoomed = true;
    const long zoom = atol(env);
    struct UserState *ustate = get_user_state(get_my_user());
    if ((zoom <= 0) || user_state_invalid(ustate))
        return;
    struct DungeonCamera pose = ustate->dungeon_camera;
    pose.zoom[false] = (int32_t)zoom;
    const char *test = getenv("KFX_RULETEST");
    if (test && !strcmp(test,"bloodpool"))
    {
        struct Thing *heart=find_players_dungeon_heart(my_player_number);
        if (thing_exists(heart))
        {
            pose.x=heart->mappos.x.val+12*COORD_PER_STL;
            pose.y=heart->mappos.y.val;
        }
    }
    ustate->dungeon_camera = pose;
    sync_local_camera_pose(get_my_user(), &pose);
    SYNCLOG("World test: view zooms to %ld", zoom);
}

static void world_testgold(void)
{
    const char *env = getenv("KFX_WORLD_TESTGOLD");
    /* "...@T": at turn T instead (a joined player arrives later than turn 25) */
    const char *at25 = (env != NULL) ? strchr(env, '@') : NULL;
    if ((env == NULL) || (game.play_gameturn != (GameTurn)((at25 != NULL) ? atol(at25 + 1) : 25)))
        return;
    int dx = 0, dy = 0, w = 0, h = 0;
    if (sscanf(env, "%d,%d,%d,%d", &dx, &dy, &w, &h) < 4)
        return;
    /* ",w" or ",l" after the size: water or lava instead of gold (the WATER_EFFECTS / HEAT_SHIMMER test scenes);
     * ",f": the earth becomes player 0's fortified walls with their banners (the RELIEF emblem test scene);
     * ",fN": player N's walls (other keeper colours use other tile textures) */
    const char *fw = strchr(env, 'f');
    const TbBool walls = (fw != NULL);
    const PlayerNumber wall_owner = ((fw != NULL) && (fw[1] >= '0') && (fw[1] <= '9')) ? (PlayerNumber)(fw[1] - '0') : PLAYER0;
    const SlabKind slab_kind = walls ? SlbT_WALLDRAPE :
        ((strchr(env, 'w') != NULL) ? SlbT_WATER : ((strchr(env, 'l') != NULL) ? SlbT_LAVA : SlbT_GOLD));
    struct Dungeon *dungeon = get_players_num_dungeon(PLAYER0);
    struct Thing *heart = dungeon_invalid(dungeon) ? INVALID_THING : thing_get(dungeon->dnheart_idx);
    if (!thing_exists(heart))
        return;
    const MapSlabCoord hx = subtile_slab(heart->mappos.x.stl.num), hy = subtile_slab(heart->mappos.y.stl.num);
    int made = 0;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
        {
            const MapSlabCoord sx = hx + dx + x, sy = hy + dy + y;
            if (slab_coords_invalid(sx, sy))
                continue;
            /* gold goes into earth; water and lava onto open floor */
            const SlabKind was = get_slabmap_block(sx, sy)->kind;
            if (((slab_kind == SlbT_GOLD) || walls) ? (was != SlbT_EARTH) : ((was != SlbT_PATH) && (was != SlbT_CLAIMED)))
                continue;
            place_slab_type_on_map(slab_kind, slab_subtile_center(sx), slab_subtile_center(sy),
                walls ? wall_owner : game.neutral_player_num, 0);
            made++;
        }
    SYNCLOG("World test: %d slabs at heart%+d,%+d (%dx%d) are %s", made, dx, dy, w, h, walls ? "fortified walls" : ((slab_kind == SlbT_WATER) ? "water" : ((slab_kind == SlbT_LAVA) ? "lava" : "gold")));
}

/** Test hook KFX_WORLD_EXPLORE="dig_turns,party_turns[,reach]": makes player 0 explore, for unattended balance
 *  runs where the computer assistant plays (it never leaves its first cave by itself).
 *  Every dig_turns turns four corridors, two slabs wide, are marked for digging eight slabs further out from
 *  the heart (north, east, south, west), up to reach slabs (default 100); the slabs are revealed first, as a
 *  player who has seen them could mark them.
 *  Every party_turns turns each of the player's fighters that is free walks to the nearest enemy creature
 *  within 60 slabs, if there is a way: a player sending a party out. Only read in world levels. */
static void world_explore_hook(void)
{
    static int dig_turns = -1, party_turns = 0, reach = 100;
    if (dig_turns < 0)
    {
        const char *env = getenv("KFX_WORLD_EXPLORE");
        dig_turns = 0;
        if ((env != NULL) && (sscanf(env, "%d,%d,%d", &dig_turns, &party_turns, &reach) < 1))
            dig_turns = 0;
    }
    if ((dig_turns <= 0) || (game.play_gameturn < 600))
        return;
    struct Dungeon *dungeon = get_players_num_dungeon(PLAYER0);
    struct Thing *heart = dungeon_invalid(dungeon) ? INVALID_THING : thing_get(dungeon->dnheart_idx);
    if (!thing_exists(heart))
        return;
    if ((game.play_gameturn % dig_turns) == 0)
    {
        const MapSlabCoord hx = subtile_slab(heart->mappos.x.stl.num), hy = subtile_slab(heart->mappos.y.stl.num);
        int far = 8 * (int)(game.play_gameturn / dig_turns);
        if (far > reach)
            far = reach;
        static const int ddx[4] = {0, 1, 0, -1}, ddy[4] = {-1, 0, 1, 0};
        int tagged = 0;
        for (int d = 0; d < 4; d++)
        {
            for (int n = 3; n <= far; n++)
            {
                for (int side = 0; side < 2; side++)
                {
                    const MapSlabCoord sx = hx + ddx[d] * n + ((ddx[d] == 0) ? side : 0);
                    const MapSlabCoord sy = hy + ddy[d] * n + ((ddy[d] == 0) ? side : 0);
                    if ((sx < 1) || (sy < 1) || (sx >= game.map_tiles_x - 1) || (sy >= game.map_tiles_y - 1))
                        continue;
                    for (int k = 0; k < STL_PER_SLB * STL_PER_SLB; k++)
                        reveal_map_subtile(slab_subtile(sx, k % STL_PER_SLB), slab_subtile(sy, k / STL_PER_SLB), PLAYER0);
                    if (tag_blocks_for_digging_in_area(slab_subtile(sx, 0), slab_subtile(sy, 0), PLAYER0))
                        tagged++;
                }
            }
        }
        /* The assistant marks gold it sees but no way to it. Like a player, mark a corridor from the heart to
         * the nearest marked slab that lies off the four corridors: along the heart row, then up or down. */
        long best = -1;
        MapSlabCoord bx = 0, by = 0;
        const long imax = min((long)dungeon->highest_task_number, (long)MAPTASKS_COUNT);
        for (long t = 0; t < imax; t++)
        {
            const struct MapTask *mtask = &dungeon->task_list[t];
            if (mtask->kind == 0)
                continue;
            const MapSlabCoord tx = subtile_slab(stl_num_decode_x(mtask->coords)), ty = subtile_slab(stl_num_decode_y(mtask->coords));
            if ((tx == hx) || (tx == hx + 1) || (ty == hy) || (ty == hy + 1))
                continue;
            const long dist = labs((long)tx - hx) + labs((long)ty - hy);
            if ((dist >= 6) && (dist <= 160) && ((best < 0) || (dist < best)))
            {
                best = dist;
                bx = tx;
                by = ty;
            }
        }
        int linked = 0;
        if (best >= 0)
        {
            MapSlabCoord sx = hx, sy = hy;
            while ((sx != bx) || (sy != by))
            {
                if (sx != bx)
                    sx += (bx > sx) ? 1 : -1;
                else
                    sy += (by > sy) ? 1 : -1;
                if ((sx < 1) || (sy < 1) || (sx >= game.map_tiles_x - 1) || (sy >= game.map_tiles_y - 1))
                    break;
                for (int k = 0; k < STL_PER_SLB * STL_PER_SLB; k++)
                    reveal_map_subtile(slab_subtile(sx, k % STL_PER_SLB), slab_subtile(sy, k / STL_PER_SLB), PLAYER0);
                if (tag_blocks_for_digging_in_area(slab_subtile(sx, 0), slab_subtile(sy, 0), PLAYER0))
                    linked++;
            }
        }
        if ((tagged > 0) || (linked > 0))
            SYNCLOG("World explore: %d slabs marked for digging, corridors %d slabs out; %d slabs marked towards a marked spot %ld slabs away",
                tagged, far, linked, best);
    }
    if ((party_turns > 0) && ((game.play_gameturn % party_turns) == 0))
    {
        int sent = 0, free_fighters = 0;
        unsigned long k = 0;
        int i = dungeon->creatr_list_start;
        while (i != 0)
        {
            struct Thing *thing = thing_get(i);
            struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
            if (thing_is_invalid(thing) || creature_control_invalid(cctrl))
                break;
            i = cctrl->players_next_creature_idx;
            if (++k > CREATURES_COUNT)
                break;
            if ((cctrl->combat_flags != 0) || creature_is_kept_in_custody(thing) || creature_is_being_unconscious(thing)
                || creature_is_dying(thing) || thing_is_picked_up(thing))
                continue;
            if (!can_change_from_state_to(thing, thing->active_state, CrSt_SeekTheEnemy))
                continue;
            free_fighters++;
            struct Thing *enmtng = get_nearest_enemy_creature_possible_to_attack_by(thing);
            if (thing_is_invalid(enmtng))
                continue;
            const long dx = abs((long)enmtng->mappos.x.stl.num - (long)thing->mappos.x.stl.num);
            const long dy = abs((long)enmtng->mappos.y.stl.num - (long)thing->mappos.y.stl.num);
            if ((dx > 60 * STL_PER_SLB) || (dy > 60 * STL_PER_SLB))
                continue;
            if (setup_person_move_close_to_position(thing, enmtng->mappos.x.stl.num, enmtng->mappos.y.stl.num, NavRtF_Default))
            {
                thing->continue_state = CrSt_SeekTheEnemy;
                sent++;
            }
        }
        SYNCLOG("World explore: %d of %d free fighters sent at the nearest enemy", sent, free_fighters);
    }
}

static void world_tagdig(void)
{
    const char *env = world_tagdig_env();
    /* "...@T": at turn T instead of 30 (a joined player arrives later than turn 30) */
    const char *at30 = (env != NULL) ? strchr(env, '@') : NULL;
    const GameTurn start = (GameTurn)((at30 != NULL) ? atol(at30 + 1) : 30);
    int dx = 0, dy = 0, w = 0, h = 0, reveal = 0, every = 0;
    if ((env == NULL) || (sscanf(env, "%d,%d,%d,%d,%d,%d", &dx, &dy, &w, &h, &reveal, &every) < 4))
        return;
    /* With a sixth number n: every n turns the rectangle is marked again, as a player keeps marking a road when new
       ground comes into view (marked once, the imps stop where the ground loaded at turn 30 ended), and the log says
       how far from the heart the player's imps have been: how far the road has got. */
    const TbBool first = (game.play_gameturn == start);
    const TbBool again = (every > 0) && (game.play_gameturn > start) && ((game.play_gameturn % (GameTurn)every) == 0);
    if (!first && !again)
        return;
    struct Dungeon *dungeon = get_players_num_dungeon(PLAYER0);
    struct Thing *heart = dungeon_invalid(dungeon) ? INVALID_THING : thing_get(dungeon->dnheart_idx);
    if (!thing_exists(heart))
        return;
    MapSlabCoord hx = subtile_slab(heart->mappos.x.stl.num), hy = subtile_slab(heart->mappos.y.stl.num);
    if (again)
    {
        static long farthest;
        long now_far = 0;
        int imps = 0;
        const struct StructureList *slist = get_list_for_thing_class(TCls_Creature);
        long guard = 0;
        for (ThingIndex i = slist->index; (i > 0) && (guard++ < THINGS_COUNT);)
        {
            const struct Thing *thing = thing_get(i);
            if (thing_is_invalid(thing))
                break;
            i = thing->next_of_class;
            if ((thing->owner != PLAYER0) || ((get_creature_model_flags(thing) & CMF_IsSpecDigger) == 0))
                continue;
            imps++;
            const long ex = labs((long)subtile_slab(thing->mappos.x.stl.num) - (long)hx);
            const long ey = labs((long)subtile_slab(thing->mappos.y.stl.num) - (long)hy);
            now_far = max(now_far, max(ex, ey));
        }
        farthest = max(farthest, now_far);
        SYNCLOG("World tagdig progress: %d imps, the farthest %ld slabs from the heart now, %ld at the most so far", imps,
            now_far, farthest);
    }
    int tagged = 0, unrevealed = 0;
    /* (marking again and again: along the rectangle's long side, so that the slabs marked while the task list has room
       are the ones nearest its start; marked once: row by row, as it always was) */
    const TbBool along = (every > 0) && (w > h);
    const int n_outer = along ? w : h, n_inner = along ? h : w;
    for (int a = 0; a < n_outer; a++)
    {
        for (int b = 0; b < n_inner; b++)
        {
            const int x = along ? a : b, y = along ? b : a;
            MapSlabCoord sx = hx + dx + x, sy = hy + dy + y;
            if ((sx < 1) || (sy < 1) || (sx >= game.map_tiles_x - 1) || (sy >= game.map_tiles_y - 1))
                continue;
            if (reveal)
                for (int k = 0; k < STL_PER_SLB * STL_PER_SLB; k++)
                    reveal_map_subtile(slab_subtile(sx, k % STL_PER_SLB), slab_subtile(sy, k / STL_PER_SLB), PLAYER0);
            if (!map_block_revealed(get_map_block_at(slab_subtile_center(sx), slab_subtile_center(sy)), PLAYER0))
                unrevealed++;
            if (tag_blocks_for_digging_in_area(slab_subtile(sx, 0), slab_subtile(sy, 0), PLAYER0))
                tagged++;
        }
    }
    if (first || (tagged > 0))
        SYNCLOG("World tagdig: marked %d slabs (%d of them unexplored) at heart%+d,%+d, %dx%d", tagged, unrevealed, dx, dy, w, h);
    if (first)
        world_log_dig_tasks("after marking");
}

/** Test hook: KFX_WORLD_AUTOSHIFT="E2,S1,W3,N1" moves the window by itself (3 chunks per step, one step every
 *  50 turns), so streaming can be checked without anyone at the controls. V<n> saves in slot n, L<n> loads
 *  it, Q quits to the menu, other letters wait. Only read in world levels. */
static TbBool world_autoshift(void)
{
    static const char *route = NULL;
    static int route_read = 0;
    static int step = 0, done_in_step = 0;
    if (!route_read)
    {
        route = getenv("KFX_WORLD_AUTOSHIFT");
        route_read = 1;
    }
    if ((route == NULL) || (route[0] == 0))
        return false;
    if ((game.play_gameturn < 100) || (game.play_gameturn < W.last_shift_turn + 50))
        return true;
    /* find step number `step` in the route */
    const char *p = route;
    for (int i = 0; (i < step) && (p != NULL); i++)
    {
        p = strchr(p, ',');
        if (p != NULL) p++;
    }
    if ((p == NULL) || (*p == 0))
        return true;
    char dir = *p;
    int n = atoi(p + 1);
    if (n <= 0) n = 1;
    if (dir == 'Q')
    {
        /* Q: quit to the menu, as the options panel does */
        W.last_shift_turn = game.play_gameturn;
        step++;
        done_in_step = 0;
        SYNCLOG("World autoshift: quit to the menu");
        set_players_packet_action(get_my_player(), PckA_QuitToMainMenu, 0, 0, 0, 0);
        return true;
    }
    if ((dir == 'V') || (dir == 'L'))
    {
        /* V<slot>: save the game in that slot; L<slot>: load it again */
        W.last_shift_turn = game.play_gameturn;
        step++;
        done_in_step = 0;
        const int64_t t0 = get_time_tick_ns();
        if (dir == 'V')
        {
            SaveManager_FillSlot(n, "World test");
            int ok = SaveManager_Save(n);
            SYNCLOG("World autoshift: saved slot %d (%s) in %.1f ms", n, ok ? "ok" : "failed", (double)(get_time_tick_ns() - t0) / 1e6);
        } else
        {
            enum SaveCheckResult why;
            enum SaveLoadOutcome outcome = SaveManager_Load(n, &why);
            SYNCLOG("World autoshift: loaded slot %d, outcome %d, check %d in %.1f ms", n, (int)outcome, (int)why,
                (double)(get_time_tick_ns() - t0) / 1e6);
            if (outcome == SvLoad_Done)
                network_after_save_loaded(); /* as the game's other load paths do (a server: its stream again) */
            W.last_shift_turn = game.play_gameturn;
        }
        return true;
    }
    int dcx = (dir == 'E') ? 1 : (dir == 'W') ? -1 : 0;
    int dcy = (dir == 'S') ? 1 : (dir == 'N') ? -1 : 0;
    if (!shift_window(dcx * WORLD_SHIFT_CHUNKS, dcy * WORLD_SHIFT_CHUNKS))
        SYNCLOG("World autoshift: step %c%d refused (pinned chunks)", dir, n);
    W.last_shift_turn = game.play_gameturn;
    if (++done_in_step >= n)
    {
        step++;
        done_in_step = 0;
    }
    return true;
}

/** Test hook (paged mode): KFX_WORLD_SENDIMP="dx,dy,period,count" makes the player's first imp hop dx,dy slabs onto
 *  open, loaded ground every `period` turns from turn 200, `count` times and then `count` times back, to see
 *  creatures load the world and chunks come back from the store. A hop over 32 slabs loads the target's chunks
 *  first, so one hop can go far (a big box of loaded ground). */
/** Test hook (chunked world): KFX_WORLD_PROFKEEPERS="n[,turn]" loads the bases of the n keepers nearest the start at
 *  turn 100 (and again at `turn`; with KFX_WORLD_WAKE=1 they wake at once), to measure what active keepers cost and
 *  to see keeper slots reused. Only read in world levels. */
/* Test hook KFX_WORLD_RNGTRACE=1: logs every draw from the synced random seeds (desync hunting in network tests) */
static void world_rng_trace(const uint32_t *seed, unsigned long range, const char *func_name, unsigned long place)
{
    const char *which = (seed == &game.player_random_seed) ? "player" : (seed == &game.action_random_seed) ? "action" :
        (seed == &game.ai_random_seed) ? "ai" : NULL;
    if (which != NULL)
        SYNCLOG("RNG %s %s:%lu range %lu seed %08x", which, func_name, place, range, (unsigned)*seed);
}

/** Test hook KFX_WORLD_PROFCREATURES=n (with KFX_WORLD_PROFKEEPERS): at turn 400 every keeper with a heart gets n more
 *  creatures of eight kinds at its heart (the map's creature cap raised for it), to measure what thousands of
 *  creatures cost. Logs how many came and the sizes of the tables. */
/** Test hook KFX_WORLD_PROFFIGHT=n (with KFX_WORLD_PROFKEEPERS and PROFCREATURES): at turn 700 every keeper with a
 *  heart gets n heroes of level 4 three slabs from it, so that fights break out everywhere at once. */
static void world_proffight(void)
{
    static int want = -1;
    if (want < 0)
    {
        const char *v = getenv("KFX_WORLD_PROFFIGHT");
        want = (v != NULL) ? atoi(v) : 0;
    }
    if ((want <= 0) || (game.play_gameturn != 700))
        return;
    static const char *const kinds[4] = {"KNIGHT", "ARCHER", "WIZARD", "BARBARIAN"};
    int keepers = 0, made = 0;
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
    {
        if ((p == PLAYER_GOOD) || (p == game.neutral_player_num))
            continue;
        const struct Thing *heart = find_players_dungeon_heart(p);
        if (!thing_exists(heart))
            continue;
        keepers++;
        for (int k = 0; k < want; k++)
        {
            struct Coord3d pos = heart->mappos;
            pos.x.val += (MapCoord)(9 + (k % 3) - 1) * COORD_PER_STL;
            pos.y.val += (MapCoord)((k / 3) % 3 - 1) * COORD_PER_STL;
            pos.z.val = 0;
            struct Thing *h = create_creature(&pos, (ThingModel)get_id(creature_desc, kinds[k % 4]), PLAYER_GOOD);
            if (thing_exists(h))
            {
                move_thing_in_map(h, &pos);
                set_creature_level(h, 3);
                made++;
            }
        }
    }
    SYNCLOG("World proffight: %d heroes beside %d keepers' hearts; creatures now %ld", made, keepers,
        (long)game.thing_lists[TngList_Creatures].count);
}

static void world_profcreatures(void)
{
    world_proffight();
    static int want = -1;
    if (want < 0)
    {
        const char *v = getenv("KFX_WORLD_PROFCREATURES");
        want = (v != NULL) ? atoi(v) : 0;
    }
    if ((want <= 0) || (game.play_gameturn != 400))
        return;
    game.conf.rules[0].gameplay.creatures_count = CREATURES_COUNT - 2;
    static const char *const kinds[8] = {"TROLL", "ORC", "DEMONSPAWN", "BILE_DEMON", "DARK_MISTRESS", "SORCEROR",
        "SPIDER", "HELL_HOUND"};
    int keepers = 0, made = 0, failed = 0;
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
    {
        if ((p == PLAYER_GOOD) || (p == game.neutral_player_num))
            continue;
        const struct Thing *heart = find_players_dungeon_heart(p);
        if (!thing_exists(heart))
            continue;
        keepers++;
        for (int k = 0; k < want; k++)
        {
            struct Coord3d pos = heart->mappos;
            pos.x.val += (MapCoord)((k % 5) - 2) * COORD_PER_STL;
            pos.y.val += (MapCoord)(((k / 5) % 5) - 2) * COORD_PER_STL;
            pos.z.val = 0;
            struct Thing *crtng = create_creature(&pos, (ThingModel)get_id(creature_desc, kinds[k % 8]), p);
            if (thing_exists(crtng))
            {
                move_thing_in_map(crtng, &pos);
                made++;
            } else
                failed++;
        }
    }
    SYNCLOG("World profcreatures: %d keepers, %d creatures made, %d failed; creatures now %ld of %d; a creature control is %d "
        "bytes, a thing %d, the game state %ld", keepers, made, failed, (long)game.thing_lists[TngList_Creatures].count,
        CREATURES_COUNT, (int)sizeof(struct CreatureControl), (int)sizeof(struct Thing), (long)sizeof(struct Game));
}

/** Test hook KFX_WORLD_TRAINTEST="T" (single player, player 0): at turn T a 3x3 Training Room east of the heart,
 *  200,000 gold and four level 1 creatures (Troll, Orc, Demon Spawn, Dark Mistress) sent to train; every 250 turns, and
 *  on the first turn after a load, each of player 0's creatures' level and experience points. */
static int world_train_test_at = -1;
static TbBool world_train_test_loaded = false;

static void world_train_test_after_load(void)
{
    world_train_test_loaded = true;
}

static void world_train_test_log(const char *when)
{
    struct Dungeon *dungeon = get_players_num_dungeon(PLAYER0);
    if (dungeon_invalid(dungeon))
        return;
    char line[900];
    int n = 0;
    line[0] = 0;
    long guard = 0;
    for (ThingIndex i = dungeon->digger_list_start; (i > 0) && (guard++ < CREATURES_COUNT);)
    {
        /* the imps too (2026-11-18: their mining experience) */
        struct Thing *t = thing_get(i);
        struct CreatureControl *c = creature_control_get_from_thing(t);
        if (thing_is_invalid(t) || creature_control_invalid(c))
            break;
        i = c->players_next_creature_idx;
        if (n < (int)sizeof(line) - 60)
            n += snprintf(line + n, sizeof(line) - n, "%s%s#%d L%d xp%ld st%d", (n > 0) ? ", " : "", thing_model_name(t),
                (int)t->index, (int)c->exp_level + 1, (long)c->exp_points, (int)get_creature_state_besides_interruptions(t));
    }
    guard = 0;
    for (ThingIndex i = dungeon->creatr_list_start; (i > 0) && (guard++ < CREATURES_COUNT);)
    {
        struct Thing *t = thing_get(i);
        struct CreatureControl *c = creature_control_get_from_thing(t);
        if (thing_is_invalid(t) || creature_control_invalid(c))
            break;
        i = c->players_next_creature_idx;
        if (n < (int)sizeof(line) - 60)
            n += snprintf(line + n, sizeof(line) - n, "%s%s#%d L%d xp%ld st%d", (n > 0) ? ", " : "", thing_model_name(t),
                (int)t->index, (int)c->exp_level + 1, (long)c->exp_points, (int)get_creature_state_besides_interruptions(t));
    }
    SYNCLOG("Train test (%s): %s", when, line);
}

static void world_train_test(void)
{
    if (world_train_test_at < 0)
    {
        const char *v = getenv("KFX_WORLD_TRAINTEST");
        world_train_test_at = (v != NULL) ? max(1, atoi(v)) : 0;
    }
    if (world_train_test_at <= 0)
        return;
    if (world_train_test_loaded)
    {
        world_train_test_loaded = false;
        world_train_test_log("after a load");
    }
    const GameTurn t = game.play_gameturn;
    if ((t > (GameTurn)world_train_test_at) && ((t % 250) == 0))
        world_train_test_log("now");
    if (t != (GameTurn)world_train_test_at)
        return;
    struct Thing *heart = find_players_dungeon_heart(PLAYER0);
    if (!thing_exists(heart))
        return;
    const MapSlabCoord hx = subtile_slab(heart->mappos.x.stl.num), hy = subtile_slab(heart->mappos.y.stl.num);
    const RoomKind traink = (RoomKind)get_id(room_desc, "TRAINING");
    struct Room *room = NULL;
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = 4; dx <= 6; dx++)
        {
            const MapSubtlCoord sx = slab_subtile_center(hx + dx), sy = slab_subtile_center(hy + dy);
            place_slab_type_on_map(SlbT_CLAIMED, sx, sy, PLAYER0, 0);
            struct Room *r = place_room(PLAYER0, traink, sx, sy);
            if (!room_is_invalid(r))
                room = r;
        }
    player_add_offmap_gold(PLAYER0, 200000);
    static const char *const kinds[4] = {"TROLL", "ORC", "DEMONSPAWN", "DARK_MISTRESS"};
    int sent = 0;
    /* "T,L": the four start at level L (2026-11-18: to see training go on past level 10 under MaxCreatureLevel) */
    const char *spec = getenv("KFX_WORLD_TRAINTEST");
    const int start_level = ((spec != NULL) && (strchr(spec, ',') != NULL)) ? max(1, atoi(strchr(spec, ',') + 1)) : 1;
    for (int k = 0; k < 4; k++)
    {
        struct Coord3d pos;
        pos.x.val = subtile_coord_center(slab_subtile_center(hx + 5));
        pos.y.val = subtile_coord_center(slab_subtile_center(hy));
        pos.z.val = 0;
        struct Thing *c = create_creature(&pos, (ThingModel)get_id(creature_desc, kinds[k]), PLAYER0);
        if (!thing_exists(c))
            continue;
        move_thing_in_map(c, &pos);
        if (start_level > 1)
            init_creature_level(c, (CrtrExpLevel)(start_level - 1));
        if (send_creature_to_job_for_player(c, PLAYER0, Job_TRAIN))
            sent++;
    }
    SYNCLOG("Train test: a Training Room of %d slabs, %d of 4 creatures sent to train", room_is_invalid(room) ? 0 :
        (int)room->slabs_count, sent);
}

/** Test hook KFX_WORLD_B3TEST="T" (single player, player 0; run fast-forwarded): batch 3 in play.
 *  T: player 0 takes the nine nearest portals (creature limit 50), a Lair of 9 east of the heart and a Scavenger Room
 *  west of it (a room an old save could hold) with a Troll on it, gold, a Reveal Map box beside the heart; Hell Hounds
 *  unlocked as a volcanic portal does (forced when none of the nine is volcanic). Every 250 turns a status line.
 *  T+600: a creature leaves as an angry one does (pool counts before and after). T+4000: the dungeon is filled to 48
 *  creatures, and the status lines show whether the portals stop at the limit. */
static void world_b3_status(const char *when)
{
    struct Dungeon *dungeon = get_players_num_dungeon(PLAYER0);
    if (dungeon_invalid(dungeon))
        return;
    const ThingModel hound = (ThingModel)get_id(creature_desc, "HELL_HOUND");
    const ThingModel revmap = (ThingModel)get_id(object_desc, "SPECBOX_REVMAP");
    int all = 0, hounds = 0, imps = 0, scav = 0, revs = 0, boxes = 0;
    const struct StructureList *clist = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex i = clist->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
    {
        struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        i = t->next_of_class;
        if (t->owner != PLAYER0)
            continue;
        all++;
        if (t->model == hound)
            hounds++;
        if (creature_is_for_dungeon_diggers_list(t))
            imps++;
        const CrtrStateId st = get_creature_state_besides_interruptions(t);
        if ((st == CrSt_Scavengering) || (st == CrSt_CreatureScavengedDisappear) || (st == CrSt_CreatureScavengedReappear))
            scav++;
    }
    const struct StructureList *olist = get_list_for_thing_class(TCls_Object);
    guard = 0;
    for (ThingIndex i = olist->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
    {
        struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        i = t->next_of_class;
        if (t->model == revmap)
            revs++;
        else if (thing_is_special_box(t))
            boxes++;
    }
    const long scavroom = get_id(room_desc, "SCAVENGER");
    const long lairk = get_id(room_desc, "LAIR");
    int lair_slabs = 0;
    for (long ri = 1; ri < ROOMS_COUNT; ri++)
    {
        const struct Room *room = room_get(ri);
        if (room_exists(room) && (room->owner == PLAYER0) && (room->kind == (RoomKind)lairk))
            lair_slabs += room->slabs_count;
    }
    SYNCLOG("B3 test %s (turn %lu): Lair slabs %d, limit %d, active %d, creatures %d (imps %d), Hell Hounds %d (allowed %d, will come %d,"
        " in pool %d), scavenging %d, Scavenger buildable %d researchable %d, Reveal Map boxes %d (other boxes %d),"
        " dungeon day %ld", when, (unsigned long)game.play_gameturn, lair_slabs, (int)dungeon->max_creatures_attracted,
        (int)dungeon->num_active_creatrs, all, imps, hounds, (hound > 0) ? (int)dungeon->creature_allowed[hound] : -1,
        (hound > 0) ? (int)creature_will_generate_for_dungeon(dungeon, hound) : -1,
        (hound > 0) ? (int)creature_pool_count(PLAYER0, hound) : -1, scav,
        (scavroom > 0) ? (int)dungeon->room_buildable[scavroom] : -1, (scavroom > 0) ? (int)dungeon->room_resrchable[scavroom] : -1,
        revs, boxes, world_seat_day(PLAYER0));
}

static void world_b3_test(void)
{
    static long base = -2;
    if (base == -2)
    {
        const char *v = getenv("KFX_WORLD_B3TEST");
        base = (v != NULL) ? atol(v) : -1;
    }
    if ((base < 0) || ((long)game.play_gameturn < base))
        return;
    const long t = (long)game.play_gameturn - base;
    struct Thing *heart = get_player_soul_container(PLAYER0);
    if (!thing_exists(heart))
        return;
    const MapSlabCoord hx = subtile_slab(heart->mappos.x.stl.num), hy = subtile_slab(heart->mappos.y.stl.num);
    if (t == 0)
    {
        world_b3_status("before");
        for (int n = 0; n < 9; n++)
        {
            struct Room *best = NULL;
            long best_d = LONG_MAX;
            for (long ri = 1; ri < ROOMS_COUNT; ri++)
            {
                struct Room *room = room_get(ri);
                if (!room_exists(room) || !room_role_matches(room->kind, RoRoF_CrPoolSpawn) || (room->owner == PLAYER0))
                    continue;
                const long d = labs((long)room->central_stl_x - heart->mappos.x.stl.num) +
                    labs((long)room->central_stl_y - heart->mappos.y.stl.num);
                if (d < best_d)
                {
                    best_d = d;
                    best = room;
                }
            }
            if (best == NULL)
            {
                SYNCLOG("B3 test: only %d portals to take", n);
                break;
            }
            const int biome = world_biome_at_subtile(best->central_stl_x, best->central_stl_y);
            SYNCLOG("B3 test: takes the portal at subtile (%d,%d), %ld subtiles away, %s", (int)best->central_stl_x,
                (int)best->central_stl_y, best_d, wg_biome_name(biome));
            take_over_room(best, PLAYER0);
        }
        /* portals far away that never load (test only), so player 0 owns eight in all: 10 + 5 x 8 = 50 */
        {
            int owned = 0;
            for (int i = 0; i < W.portal_count; i++)
                if (W.portals[i].owner == PLAYER0)
                    owned++;
            const int64_t wx = world_slab_x_of(hx), wy = world_slab_y_of(hy);
            int added = 0;
            for (int n = 0; owned + added < 8; n++)
            {
                struct WorldPortal *p = portal_add(wx + 5000 + 40 * n, wy + 5000);
                if (p == NULL)
                    break;
                p->owner = PLAYER0;
                p->last_owner = PLAYER0;
                added++;
            }
            SYNCLOG("B3 test: %d test-only portals far away, player 0 owns %d", added, owned + added);
        }
        const RoomKind lairk = (RoomKind)get_id(room_desc, "LAIR"), scavk = (RoomKind)get_id(room_desc, "SCAVENGER");
        struct Room *rooms[2] = {NULL, NULL};
        for (int dy = -1; dy <= 1; dy++)
            for (int dx = 4; dx <= 6; dx++)
            {
                for (int k = 0; k < 2; k++)
                {
                    const MapSubtlCoord sx = slab_subtile_center((k == 0) ? hx + dx : hx - dx), sy = slab_subtile_center(hy + dy);
                    place_slab_type_on_map(SlbT_CLAIMED, sx, sy, PLAYER0, 0);
                    struct Room *r = place_room(PLAYER0, (k == 0) ? lairk : scavk, sx, sy);
                    if (!room_is_invalid(r))
                        rooms[k] = r;
                }
            }
        for (int k = 0; k < 2; k++)
            SYNCLOG("B3 test: a %s of %d slabs", (k == 0) ? "Lair" : "Scavenger Room",
                room_is_invalid(rooms[k]) ? 0 : (int)rooms[k]->slabs_count);
        player_add_offmap_gold(PLAYER0, 200000);
        struct Coord3d pos = heart->mappos;
        pos.x.val -= 5 * COORD_PER_STL * 3;
        pos.z.val = 0;
        struct Thing *troll = create_creature(&pos, (ThingModel)get_id(creature_desc, "TROLL"), PLAYER0);
        if (thing_exists(troll))
            move_thing_in_map(troll, &pos);
        pos = heart->mappos;
        pos.y.val += 2 * COORD_PER_STL * 3;
        pos.z.val = 0;
        struct Thing *box = create_object(&pos, (ThingModel)get_id(object_desc, "SPECBOX_REVMAP"), game.neutral_player_num, -1);
        SYNCLOG("B3 test: a Troll on the Scavenger Room (%s), a Reveal Map box placed by hand (%s)",
            thing_exists(troll) ? "made" : "failed", thing_exists(box) ? "made" : "failed");
        world_b3_status("after setup");
        return;
    }
    if (t == 600)
    {
        const struct StructureList *clist = get_list_for_thing_class(TCls_Creature);
        long guard = 0;
        for (ThingIndex i = clist->index; (i > 0) && (guard++ <= (long)THINGS_COUNT);)
        {
            struct Thing *c = thing_get(i);
            if (thing_is_invalid(c))
                break;
            i = c->next_of_class;
            if ((c->owner != PLAYER0) || creature_is_for_dungeon_diggers_list(c))
                continue;
            const ThingModel m = c->model;
            const int own_before = creature_pool_count(PLAYER0, m), world_before = game.pool.crtr_kind[m];
            kill_creature(c, INVALID_THING, -1, CrDed_NoEffects | CrDed_NotReallyDying);
            SYNCLOG("B3 test: a %s leaves the dungeon: player 0's pool %d -> %d, the world's %d -> %d", creature_code_name(m),
                own_before, (int)creature_pool_count(PLAYER0, m), world_before, (int)game.pool.crtr_kind[m]);
            break;
        }
    }
    if (t == 4000)
    {
        struct Dungeon *dungeon = get_players_num_dungeon(PLAYER0);
        static const char *const kinds[4] = {"ORC", "TROLL", "DEMONSPAWN", "BILE_DEMON"};
        int made = 0;
        for (int k = 0; (k < 80) && !dungeon_invalid(dungeon) && (dungeon->num_active_creatrs < 48); k++)
        {
            struct Coord3d pos = heart->mappos;
            pos.x.val += (MapCoord)((k % 5) - 2) * COORD_PER_STL;
            pos.y.val += (MapCoord)(((k / 5) % 5) - 2) * COORD_PER_STL;
            pos.z.val = 0;
            struct Thing *c = create_creature(&pos, (ThingModel)get_id(creature_desc, kinds[k % 4]), PLAYER0);
            if (thing_exists(c))
            {
                move_thing_in_map(c, &pos);
                made++;
            }
        }
        SYNCLOG("B3 test: filled with %d creatures", made);
    }
    if ((t % 250) == 0)
        world_b3_status("status");
}

static void world_profkeepers(void)
{
    static int rng_trace = -1;
    if (rng_trace < 0)
    {
        rng_trace = (getenv("KFX_WORLD_RNGTRACE") != NULL) ? 1 : 0;
        if (rng_trace)
            lb_random_trace = world_rng_trace;
    }
    static int want = -1;
    static long again = 0;
    if (want < 0)
    {
        const char *v = getenv("KFX_WORLD_PROFKEEPERS");
        want = (v != NULL) ? atoi(v) : 0;
        again = ((v != NULL) && (strchr(v, ',') != NULL)) ? atol(strchr(v, ',') + 1) : 0;
    }
    if ((want <= 0) || !world_paged || (W.gen == NULL) ||
        ((game.play_gameturn != 100) && ((again <= 0) || (game.play_gameturn != (GameTurn)again))))
        return;
    static struct WgStructRef refs[WORLD_MAX_KEEPERS];
    const char *rank = getenv("KFX_WORLD_KEEPER_RANK");
    const int mode = rank ? atoi(rank) : 1;
    const int64_t t0 = get_time_tick_ns();
    const int ranked = mode ? wg_rank_keepers(W.gen, refs, WORLD_MAX_KEEPERS, want,
        kfx_job_threads() > 1 ? kfx_parallel_for : NULL) : -1;
    static struct WgStructRef verify[WORLD_MAX_KEEPERS];
    if (mode == 2 && ranked >= 0)
        memcpy(verify, refs, sizeof(verify));
    const TbBool original = ranked < 0 || mode == 2;
    const int found = original ? wg_structures_in(W.gen, -3000, -3000, 3000, 3000, 1u << WgT_Keeper, refs, WORLD_MAX_KEEPERS) : ranked;
    const int64_t t1 = get_time_tick_ns();
    const int n = min(found, WORLD_MAX_KEEPERS);
    /* Keep the historical comparison order. */
    for (int i = 0; original && i < n && i < want; i++)
        for (int j = i + 1; j < n; j++)
            if (refs[j].distance < refs[i].distance)
            {
                struct WgStructRef t = refs[i];
                refs[i] = refs[j];
                refs[j] = t;
            }
    if (mode == 2 && ranked >= 0)
    {
        if (ranked != found || memcmp(verify, refs, sizeof(*refs) * (size_t)min(want, n)))
            ERRORLOG("Keeper ranking DIFFERENT");
        else
            SYNCLOG("Keeper ranking identical %d", min(want, n));
    }
    const int64_t t2 = get_time_tick_ns();
    int64_t requests = 0;
    int loaded = 0;
    for (int i = 0; (i < n) && (i < want); i++)
    {
        const int64_t hx = engine_slab_x(refs[i].heart_x), hy = engine_slab_y(refs[i].heart_y);
        const int64_t before_requests = get_time_tick_ns();
        /* Use the same two-window pipeline as simultaneous new starts. */
        if (!i)
            cm_request_square(floor_div(refs[i].heart_x, WG_CHUNK), floor_div(refs[i].heart_y, WG_CHUNK), 2, true);
        if (i + 1 < n && i + 1 < want)
            cm_request_square(floor_div(refs[i+1].heart_x, WG_CHUNK), floor_div(refs[i+1].heart_y, WG_CHUNK), 2, false);
        requests += get_time_tick_ns() - before_requests;
        loaded += world_load_chunks_round((MapSlabCoord)hx, (MapSlabCoord)hy, 2);
        SYNCLOG("World profkeepers: keeper %d at world slab (%ld,%ld), %.0f slabs out", i + 1, (long)refs[i].heart_x,
            (long)refs[i].heart_y, refs[i].distance);
    }
    SYNCLOG("KeeperCost %d %lld %lld %lld %lld", (int)(ranked >= 0), (long long)(t1-t0),
        (long long)(t2-t1), (long long)requests, (long long)(get_time_tick_ns()-t2-requests));
    SYNCLOG("World profkeepers: %d chunks loaded for %d keepers (%d found)", loaded, min(n, want), found);
}

/* The local effect list can be interleaved with synchronized things on the
 * same tile. Keep the order of all synced entries when comparing two dumps. */
static ThingIndex statehash_synced_link(ThingIndex idx, TbBool forward)
{
    for (int i = 0; !thing_index_synced(idx) && i < UNSYNCED_THINGS_COUNT; ++i) {
        const struct Thing *local = thing_get(idx);
        idx = forward ? local->next_on_mapblk : local->prev_on_mapblk;
    }
    return idx;
}

static uint64_t statehash_page(const struct WorldPage *pg, const struct MapRecord *records, uint64_t key)
{
    uint64_t h = XXH3_64bits_withSeed(records, WP_CHUNK_STL_CELLS * sizeof(*records), key);
    h = XXH3_64bits_withSeed(pg->slab, sizeof(pg->slab), h);
    h = XXH3_64bits_withSeed(pg->ext, sizeof(pg->ext), h);
    return XXH3_64bits_withSeed(pg->ext_initial, sizeof(pg->ext_initial), h);
}

/** Test switch KFX_WORLD_STATEHASH=<n>: every n turns a fingerprint of the simulation's state goes to the log, in
 *  parts, so that two runs (or two builds) can be compared and a difference placed: every synced thing (the whole
 *  struct), every creature's control block, the loaded pages (map, slabs, slab extras; their navigation colours,
 *  static lights and lightness apart), the three synced random seeds and every player's gold. "light" (the
 *  subtiles' lightness) is the renderer's cache and follows what was drawn: it is not simulation state.
 *  Read only: it changes nothing. */
static void world_statehash(void)
{
    static int every = -1;
    if (every < 0)
    {
        const char *v = getenv("KFX_WORLD_STATEHASH");
        every = (v != NULL) ? max(0, atoi(v)) : 0;
    }
    if ((every <= 0) || !W.active || ((game.play_gameturn % every) != 0))
        return;
    TbBool dump_now = false;
    {
        /* KFX_WORLD_STATEDUMP="<turn>[+<turn>...],<file>": at those turns every synced thing (index, struct) goes
           to <file>.<turn> and every creature's control block (thing index, struct) to <file>.<turn>.cc, to find
           which bytes differ between two runs */
        const char *dump = getenv("KFX_WORLD_STATEDUMP");
        if ((dump != NULL) && (strchr(dump, ',') != NULL))
        {
            for (const char *t = dump; (t != NULL) && (t < strchr(dump, ',')); t = strchr(t, '+') ? strchr(t, '+') + 1 : NULL)
                if ((GameTurn)atol(t) == game.play_gameturn)
                    dump_now = true;
        }
        if (dump_now)
        {
            char path[600];
            snprintf(path, sizeof(path), "%s.%lu", strchr(dump, ',') + 1, (unsigned long)game.play_gameturn);
            FILE *ft = fopen(path, "wb");
            snprintf(path, sizeof(path), "%s.%lu.cc", strchr(dump, ',') + 1, (unsigned long)game.play_gameturn);
            FILE *fc = fopen(path, "wb");
            for (int32_t i = 1; (i < THINGS_COUNT) && (ft != NULL) && (fc != NULL); i++)
            {
                const struct Thing *thing = thing_get(i);
                if (!thing_index_synced(i) || !thing_exists(thing))
                    continue;
                fwrite(&i, 4, 1, ft);
                fwrite(thing, sizeof(struct Thing), 1, ft);
                const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
                if ((thing->class_id == TCls_Creature) && !creature_control_invalid(cctrl))
                {
                    fwrite(&i, 4, 1, fc);
                    fwrite(cctrl, sizeof(struct CreatureControl), 1, fc);
                }
            }
            if (ft != NULL) fclose(ft);
            if (fc != NULL) fclose(fc);
            SYNCLOG("World statehash: state dumped (thing %d bytes, creature control %d bytes)", (int)sizeof(struct Thing),
                (int)sizeof(struct CreatureControl));
        }
    }
    uint64_t h_sim_things = 0, h_sim_pages = 0;
    uint64_t h_things = 0, h_cctrl = 0, h_pages = 0, h_light = 0, h_statlight = 0, h_nav = 0, h_gold = 0;
    long n_things = 0, n_creatures = 0, n_pages = 0;
    for (long i = 1; i < THINGS_COUNT; i++)
    {
        if (!thing_index_synced(i))
            continue;
        const struct Thing *thing = thing_get(i);
        if (!thing_exists(thing))
            continue;
        n_things++;
        /* without this machine's drawing and sound bookkeeping (the fields the thin-client stream leaves out too:
           net_state.c excl_setup): the renderer writes them, at the rate it draws */
        static struct Thing tcopy;
        memcpy(&tcopy, thing, sizeof(tcopy));
        tcopy.last_turn_drawn = 0;
        tcopy.snd_emitter_id = 0;
        tcopy.state_flags &= ~TF1_DoFootsteps; /* the three creatures nearest this machine's camera (game_update.cpp) */
        if (tcopy.draw_class == ODC_RoomStatusFlag)
        {
            /* a room's status flag: the renderer counts the turns it was drawn in a row (engine_render.c) */
            tcopy.roomflag.last_turn_drawn = 0;
            tcopy.roomflag.display_timer = 0;
        }
        h_things = XXH3_64bits_withSeed(&tcopy, sizeof(struct Thing), h_things);
        if (dump_now) {
            /* Preserve the original hash and raw dump. The second comparison
               ignores local particle links and the UNSYNC_RANDOM emitter timer. */
            tcopy.next_on_mapblk = statehash_synced_link(tcopy.next_on_mapblk, true);
            tcopy.prev_on_mapblk = statehash_synced_link(tcopy.prev_on_mapblk, false);
            if (tcopy.class_id == TCls_EffectGen)
                tcopy.effect_generator.generation_delay = 0;
            h_sim_things = XXH3_64bits_withSeed(&tcopy, sizeof(tcopy), h_sim_things);
        }
        if (thing->class_id == TCls_Creature)
        {
            const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
            if (!creature_control_invalid(cctrl))
            {
                n_creatures++;
                static struct CreatureControl ccopy;
                memcpy(&ccopy, cctrl, sizeof(ccopy));
                ccopy.thought_bubble_last_turn_drawn = 0;
                ccopy.thought_bubble_display_timer = 0;
                ccopy.footstep_variant = 0;
                ccopy.footstep_counter = 0;
                /* two heights in the route data that the engine never sets (it fills x and y of these positions and
                   leaves z as it was on the stack): leftover memory, different from run to run or build to build,
                   and read by nothing (found 2026-11-11 comparing builds) */
                ccopy.arid.endpos.z.val = 0;
                ccopy.arid.manoeuvre_requested_position.z.val = 0;
                h_cctrl = XXH3_64bits_withSeed(&ccopy, sizeof(struct CreatureControl), h_cctrl);
            }
        }
    }
    if (world_paged)
    {
        /* the list's order is the order of loading: summed, so only the set of pages and their contents count */
        for (const struct WorldPage *pg = wp_first(); pg != NULL; pg = pg->next)
        {
            const uint64_t key = ((uint64_t)(uint32_t)pg->cx << 32) | (uint32_t)pg->cy;
            static struct MapRecord records[WP_CHUNK_STL_CELLS];
            wp_export_map(pg, records);
            h_pages += statehash_page(pg, records, key);
            if (dump_now) {
                for (int i = 0; i < WP_CHUNK_STL_CELLS; ++i)
                    records[i].block.mapwho = statehash_synced_link(records[i].block.mapwho, true);
                h_sim_pages += statehash_page(pg, records, key);
            }
            h_statlight += XXH3_64bits_withSeed(pg->stat_light, sizeof(pg->stat_light), key);
            h_light += XXH3_64bits_withSeed(pg->lightness, sizeof(pg->lightness), key);
            h_nav += XXH3_64bits_withSeed(pg->nav, sizeof(pg->nav), key);
            n_pages++;
        }
    }
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
    {
        const struct Dungeon *dungeon = get_dungeon(p);
        const int64_t gold = dungeon_invalid(dungeon) ? 0 : (int64_t)dungeon->total_money_owned;
        h_gold = XXH3_64bits_withSeed(&gold, sizeof(gold), h_gold);
    }
    if (dump_now)
        SYNCLOG("World dump without local effects turn %lu: things %016llx pages %016llx",
            (unsigned long)game.play_gameturn, (unsigned long long)h_sim_things, (unsigned long long)h_sim_pages);
    SYNCLOG("World statehash turn %lu: things %016llx (%ld) creatures %016llx (%ld) pages %016llx (%ld) light %016llx "
        "statlight %016llx nav %016llx gold %016llx seeds %08lx %08lx %08lx stored %lu",
        (unsigned long)game.play_gameturn, (unsigned long long)h_things, n_things, (unsigned long long)h_cctrl,
        n_creatures, (unsigned long long)h_pages, n_pages, (unsigned long long)h_light, (unsigned long long)h_statlight, (unsigned long long)h_nav,
        (unsigned long long)h_gold, (unsigned long)game.action_random_seed, (unsigned long)game.ai_random_seed,
        (unsigned long)game.player_random_seed, (unsigned long)W.store.count);
}

static void world_sendimp(void)
{
    static const char *env = NULL;
    static int env_read = 0;
    static int hops = 0;
    if (!env_read)
    {
        env = getenv("KFX_WORLD_SENDIMP");
        env_read = 1;
    }
    int dx = 0, dy = 0, period = 0, count = 0;
    if (!world_paged || (env == NULL) || (sscanf(env, "%d,%d,%d,%d", &dx, &dy, &period, &count) < 4) || (period <= 0))
        return;
    if ((game.play_gameturn < 200) || (((game.play_gameturn - 200) % period) != 0) || (hops >= 2 * count))
        return;
    if (hops >= count)
    {
        /* then the same way back, over the chunks that froze behind it */
        dx = -dx;
        dy = -dy;
    }
    static ThingIndex imp_idx = 0; /* the same imp every hop */
    struct Thing *imp = thing_get(imp_idx);
    if ((imp_idx == 0) || !thing_exists(imp) || (imp->class_id != TCls_Creature))
    {
        struct Dungeon *dungeon = get_players_num_dungeon(PLAYER0);
        imp = dungeon_invalid(dungeon) ? INVALID_THING : thing_get(dungeon->digger_list_start);
        if (!thing_exists(imp))
            return;
        imp_idx = imp->index;
    }
    hops++;
    const MapSlabCoord tx = subtile_slab(imp->mappos.x.stl.num) + dx, ty = subtile_slab(imp->mappos.y.stl.num) + dy;
    /* a long jump (over 32 slabs) loads the ground round the target first */
    if ((abs(dx) > 32) || (abs(dy) > 32))
        world_load_chunks_round(tx, ty, 1);
    for (int r = 0; r <= 16; r++)
    {
        for (int oy = -r; oy <= r; oy++)
        {
            for (int ox = -r; ox <= r; ox++)
            {
                if ((abs(ox) != r) && (abs(oy) != r))
                    continue;
                const MapSlabCoord sx = tx + ox, sy = ty + oy;
                struct Map *mapblk = get_map_block_at(slab_subtile_center(sx), slab_subtile_center(sy));
                if (map_block_invalid(mapblk))
                    continue;
                /* plain earth is dug out as the imp lands (a hole of one slab); lava, water and rock are skipped */
                const SlabKind kind = get_slabmap_block(sx, sy)->kind;
                if ((kind == SlbT_EARTH) || (kind == SlbT_TORCHDIRT))
                    dig_out_block(slab_subtile_center(sx), slab_subtile_center(sy), PLAYER0);
                if (((mapblk->flags & SlbAtFlg_Blocking) != 0) || !slab_is_safe_land(PLAYER0, sx, sy))
                    continue;
                struct Coord3d pos;
                pos.x.val = subtile_coord_center(slab_subtile_center(sx));
                pos.y.val = subtile_coord_center(slab_subtile_center(sy));
                pos.z.val = 0;
                pos.z.val = get_floor_height_at(&pos);
                move_thing_in_map(imp, &pos);
                reset_interpolation_of_thing(imp);
                set_start_state(imp);
                SYNCLOG("World sendimp: hop %d, imp %d to world slab (%ld,%ld), slab kind %d", hops, (int)imp->index,
                    (long)world_slab_x_of(sx), (long)world_slab_y_of(sy), (int)get_slabmap_block(sx, sy)->kind);
                return;
            }
        }
    }
    SYNCLOG("World sendimp: hop %d, no open loaded ground near world slab (%ld,%ld)", hops,
        (long)world_slab_x_of(tx), (long)world_slab_y_of(ty));
}

/** Test hook helper (KFX_WORLD_SHOTS): the heart of the keeper nearest the local player's heart, or NULL. */
static const struct Thing *shots_nearest_other_heart(void)
{
    const struct Thing *mine = get_player_soul_container(my_player_number);
    const struct Thing *best = NULL;
    long best_d = LONG_MAX;
    for (PlayerNumber pl = 0; (pl < PLAYERS_COUNT) && thing_exists(mine); pl++)
    {
        if ((pl == my_player_number) || (pl == PLAYER_GOOD) || (pl == PLAYER_NEUTRAL))
            continue;
        const struct Thing *heart = get_player_soul_container(pl);
        if (!thing_exists(heart))
            continue;
        const long d = labs((long)heart->mappos.x.val - mine->mappos.x.val) +
            labs((long)heart->mappos.y.val - mine->mappos.y.val);
        if (d < best_d)
        {
            best_d = d;
            best = heart;
        }
    }
    return best;
}
static void world_parchment_look_at(int64_t wx, int64_t wy);
static void local_home_slab(int64_t *wx, int64_t *wy);

/** Test hook (VOLUMETRIC_FOG): KFX_VFOG_LOOK="portal|graveyard|lava|water[@turn]" moves this machine's view, from that
 *  turn (default 150), to the middle of the nearest 3x3 of such slabs within 160 slabs and holds it there. */
static void world_vfog_look(void)
{
    static const char *spec = NULL;
    static int read = 0, found = 0, tried = 0;
    static struct DungeonCamera held;
    if (!read)
    {
        spec = getenv("KFX_VFOG_LOOK");
        read = 1;
    }
    if ((spec == NULL) || (spec[0] == 0))
        return;
    const char *at = strchr(spec, '@');
    const GameTurn from = (at != NULL) ? (GameTurn)atol(at + 1) : 150;
    if (game.play_gameturn < from)
        return;
    struct UserState *ustate = get_user_state(get_my_user());
    if (ustate == NULL)
        return;
    if (!found && !tried)
    {
        tried = 1;
        SlabKind kind = SlbT_ENTRANCE;
        if (strncmp(spec, "graveyard", 9) == 0) kind = SlbT_GRAVEYARD;
        else if (strncmp(spec, "lava", 4) == 0) kind = SlbT_LAVA;
        else if (strncmp(spec, "water", 5) == 0) kind = SlbT_WATER;
        const long cx = coord_slab(ustate->dungeon_camera.x), cy = coord_slab(ustate->dungeon_camera.y);
        long best = -1, bx = 0, by = 0;
        /* (a square round the view: a paged world is 2^20 slabs a side) */
        const long r = 160;
        for (long y = max(1L, cy - r); y < min((long)game.map_tiles_y - 1, cy + r); y++)
            for (long x = max(1L, cx - r); x < min((long)game.map_tiles_x - 1, cx + r); x++)
            {
                int all = 1;
                for (int k = 0; (k < 9) && all; k++)
                    all = (get_slabmap_block(x + k % 3 - 1, y + k / 3 - 1)->kind == kind);
                if (!all)
                    continue;
                const long d = labs(x - cx) + labs(y - cy);
                if ((best < 0) || (d < best))
                {
                    best = d;
                    bx = x;
                    by = y;
                }
            }
        if (best < 0)
        {
            WARNLOG("Fog look: no 3x3 of %s in the loaded map", spec);
            return;
        }
        found = 1;
        held = ustate->dungeon_camera;
        held.x = (MapCoord)(slab_subtile_center(bx) * COORD_PER_STL + COORD_PER_STL / 2);
        held.y = (MapCoord)(slab_subtile_center(by) * COORD_PER_STL + COORD_PER_STL / 2);
        SYNCLOG("Fog look: %s at slab (%ld,%ld), %ld slabs from the view", spec, bx, by, best);
    }
    if (!found)
        return;
    struct DungeonCamera pose = ustate->dungeon_camera;
    pose.x = held.x;
    pose.y = held.y;
    ustate->dungeon_camera = pose;
    user_camera_jump(get_my_user(), CJmp_Pose); /* (local_screen_turns; the layer split, stage 3) */
}

/** Test hook: KFX_WORLD_AUTOPAN="E300,S120,W400" scrolls the view by itself, one slab per turn (after turn
 *  100), so the window follows through the normal trigger. Only read in world levels; thin clients too. */
static void world_autopan(void)
{
    static const char *route = NULL;
    static int route_read = 0;
    static int step = 0, done_in_step = 0;
    if (!route_read)
    {
        route = getenv("KFX_WORLD_AUTOPAN");
        route_read = 1;
    }
    if ((route == NULL) || (route[0] == 0))
        return;
    const char *p = route;
    for (int i = 0; (i < step) && (p != NULL); i++)
    {
        p = strchr(p, ',');
        if (p != NULL) p++;
    }
    /* before turn 100 the view is held still; after the route it is left alone */
    if ((p == NULL) || (*p == 0))
        return;
    char dir = (game.play_gameturn < 100) ? 'H' : *p;
    int n = (dir == 'H') ? 1 : atoi(p + 1);
    int dx = (dir == 'E') ? 1 : (dir == 'W') ? -1 : 0;
    int dy = (dir == 'S') ? 1 : (dir == 'N') ? -1 : 0;
    struct UserState *ustate = get_user_state(get_my_user());
    if (ustate == NULL)
        return;
    /* the view is kept in world coordinates, so shifts and edge scrolling don't move it */
    static int64_t view_wx = 0, view_wy = 0;
    static int view_set = 0;
    const int64_t org_x = world_paged ? -(int64_t)WP_ORIGIN_SLB * STL_PER_SLB * COORD_PER_STL
                                      : ((int64_t)W.origin_cx * WORLD_CHUNK_SLABS - 1) * STL_PER_SLB * COORD_PER_STL;
    const int64_t org_y = world_paged ? -(int64_t)WP_ORIGIN_SLB * STL_PER_SLB * COORD_PER_STL
                                      : ((int64_t)W.origin_cy * WORLD_CHUNK_SLABS - 1) * STL_PER_SLB * COORD_PER_STL;
    if (!view_set)
    {
        view_wx = ustate->dungeon_camera.x + org_x;
        view_wy = ustate->dungeon_camera.y + org_y;
        view_set = 1;
    }
    view_wx += dx * STL_PER_SLB * COORD_PER_STL;
    view_wy += dy * STL_PER_SLB * COORD_PER_STL;
    struct DungeonCamera pose = ustate->dungeon_camera;
    pose.x = (MapCoord)max(STL_PER_SLB * COORD_PER_STL, min(view_wx - org_x, (int64_t)(game.map_subtiles_x - STL_PER_SLB) * COORD_PER_STL));
    pose.y = (MapCoord)max(STL_PER_SLB * COORD_PER_STL, min(view_wy - org_y, (int64_t)(game.map_subtiles_y - STL_PER_SLB) * COORD_PER_STL));
    ustate->dungeon_camera = pose;
    sync_local_camera_pose(get_my_user(), &pose);
    if (dir == 'H')
        return;
    if (++done_in_step >= n)
    {
        step++;
        done_in_step = 0;
        SYNCLOG("World autopan: step %d done, view at world slab (%ld,%ld)", step,
            (long)world_slab_x_of(coord_slab(pose.x)), (long)world_slab_y_of(coord_slab(pose.y)));
    }
}


/** Test hook KFX_WORLD_SHOTS (local only). */
static void world_shots_hook(void)
{
    {
        /* test hook: KFX_WORLD_SHOTS="600,900k" saves the game's own screenshot at those turns as
           scrshots/world_p<player>_t<turn>.png: the frame as drawn, whatever the desktop shows (local only); "k"
           puts the view on the nearest other keeper's heart 40 turns before (single player only); "m" opens
           the parchment map on that heart (also in network games: the map view is local) */
        static const char *shots = NULL;
        static int shots_read = 0;
        if (!shots_read)
        {
            shots = getenv("KFX_WORLD_SHOTS");
            shots_read = 1;
        }
        for (const char *sp = shots; sp != NULL; sp = strchr(sp, ','))
        {
            if (*sp == ',')
                sp++;
            const char *end = sp;
            while ((*end >= '0') && (*end <= '9'))
                end++;
            if ((*end == 'm') && (atol(sp) - 40 == (long)game.play_gameturn))
                zoom_to_parchment_map();
            if ((*end == 'm') && (atol(sp) - 20 == (long)game.play_gameturn))
            {
                const struct Thing *best = shots_nearest_other_heart();
                if (best != NULL)
                {
                    world_parchment_look_at(world_slab_x_of(coord_slab(best->mappos.x.val)),
                        world_slab_y_of(coord_slab(best->mappos.y.val)));
                    SYNCLOG("World shots: map on %s's heart", player_code_name(best->owner));
                }
            }
            if ((*end=='k' || *end=='o' || *end=='v') && (atol(sp)-40==(long)game.play_gameturn) && game.game_kind!=GKind_MultiGame)
            {
                const struct Thing *best=(*end=='k') ? shots_nearest_other_heart() : NULL;
                if (*end=='v')
                {
                    int wx,wy;
                    MapSlabCoord x,y;
                    if (sscanf(end+1,"%d:%d",&wx,&wy)==2 && world_engine_slab(wx,wy,&x,&y)) {
                        static struct Thing centre;
                        set_coords_to_slab_center(&centre.mappos,x,y);
                        best=&centre;
                    }
                }
                if (*end=='o')
                    for (int i=1; i<THINGS_COUNT; ++i)
                    {
                        const struct Thing *obj=thing_get(i);
                        if (!thing_exists(obj) || !(obj->flags & TAF_ShObjective) ||
                            obj->valuable.unusedparam!=atoi(end+1)) continue;
                        best=obj;
                        int ax=obj->mappos.x.stl.num,ay=obj->mappos.y.stl.num;
                        reveal_map_area(my_player_number,ax-24,ay-24,ax+24,ay+24);
                        break;
                    }
                struct UserState *ustate = get_user_state(get_my_user());
                if ((best != NULL) && (ustate != NULL))
                {
                    struct DungeonCamera pose = ustate->dungeon_camera;
                    pose.x = best->mappos.x.val;
                    pose.y = best->mappos.y.val;
                    if (*end=='v') pose.zoom[false]=3400;
                    ustate->dungeon_camera = pose;
                    sync_local_camera_pose(get_my_user(), &pose);
                    SYNCLOG("World shots: view on %s",*end=='v' ? "dungeon" : thing_model_name(best));
                }
            }
            if (atol(sp) == (long)game.play_gameturn)
            {
                char fname[64];
                if (network_is_active() && (netstate.my_id >= MAX_NET_USERS)) /* a spectator: no player of its own */
                    snprintf(fname, sizeof(fname), "scrshots/world_pS%d_t%lu.png", (int)netstate.my_id,
                        (unsigned long)game.play_gameturn);
                else
                    snprintf(fname, sizeof(fname), "scrshots/world_p%d_t%lu.png", (int)my_player_number,
                        (unsigned long)game.play_gameturn);
                take_screenshot(fname);
            }
        }
    }
}

/** Test hook KFX_WORLD_FLOWERCOLS=T (local, plain single player; 2026-12-14, the user: "There is a bug with the health
 *  flowers from team colors after Green. They do not show up."): at T a row of level 10 Archers south of the heart, at
 *  half health with their flowers forced on, one for the local player, then players 1, 2, 3, 6, 7 and 8 met in that
 *  order (shown blue, green, yellow, purple, black, orange), then the heroes; the view on the row; each one's flower
 *  index logged; the game's own screenshot at T+20 (scrshots/flowercols.png). */
static void world_flowercols_hook(void)
{
    static long at = -2;
    if (at == -2)
    {
        const char *v = getenv("KFX_WORLD_FLOWERCOLS");
        at = (v != NULL) ? atol(v) : -1;
    }
    if (at < 0)
        return;
    static ThingIndex made[8];
    if ((long)game.play_gameturn == at)
    {
        const struct Thing *heart = find_players_dungeon_heart(my_player_number);
        if (!thing_exists(heart))
        {
            SYNCLOG("Flower colours test: no heart");
            at = -1;
            return;
        }
        static const PlayerNumber owners[8] = {0, 1, 2, 3, 6, 7, 8, PLAYER_GOOD};
        for (int k = 0; k < 8; k++)
        {
            const PlayerNumber p = owners[k];
            if ((p != my_player_number) && (p != PLAYER_GOOD) && !((p == 8) && (getenv("KFX_WORLD_FLOWERCOLS_UNMET") != NULL)))
                world_colours_test_meet(p);
            struct Coord3d pos = heart->mappos;
            pos.x.val += (MapCoord)(k * 2 - 7) * COORD_PER_STL;
            pos.y.val += (MapCoord)5 * COORD_PER_STL;
            pos.z.val = 0;
            struct Thing *c = create_creature(&pos, (ThingModel)get_id(creature_desc, "ARCHER"), p);
            if (!thing_exists(c))
            {
                SYNCLOG("Flower colours test: no Archer for player %d", (int)p);
                continue;
            }
            move_thing_in_map(c, &pos);
            set_creature_level(c, 9);
            struct CreatureControl *cctrl = creature_control_get_from_thing(c);
            cctrl->force_health_flower_displayed = true;
            c->health = cctrl->max_health / 2;
            made[k] = c->index;
        }
        world_user_view_to(heart->mappos.x.val, heart->mappos.y.val + 5 * COORD_PER_STL);
    }
    if ((long)game.play_gameturn == at + 19)
    {
        for (int k = 0; k < 8; k++)
        {
            struct Thing *c = thing_get(made[k]);
            if (!thing_exists(c) || (made[k] == 0))
                continue;
            struct CreatureControl *cctrl = creature_control_get_from_thing(c);
            c->health = cctrl->max_health / 2;
            SYNCLOG("Flower colours test: player %d's Archer %d, shown as colour %d, flower sprite %d",
                (int)c->owner, (int)c->index, (int)world_display_colour(c->owner),
                (int)get_player_colored_button_sprite_idx(88, c->owner));
        }
    }
    if ((long)game.play_gameturn == at + 20)
    {
        take_screenshot("scrshots/flowercols.png");
        SYNCLOG("Flower colours test: done");
    }
}

/** Test hook KFX_WORLD_BUFFMSG="T[,d]" (local, plain single player; 2026-12-15, the user: the notifications covered the
 *  buffs row): at T three messages (a room's level, a long one, a creature's); with "d" the Champion's debuff too (the
 *  row's second icon; KFX_WORLD_SEASON=n gives the first); the game's own screenshot at T+15 (scrshots/buffmsg.png). */
static void world_buffmsg_hook(void)
{
    static long at = -2;
    static TbBool debuff = false;
    if (at == -2)
    {
        const char *v = getenv("KFX_WORLD_BUFFMSG");
        at = (v != NULL) ? atol(v) : -1;
        debuff = (v != NULL) && (strchr(v, 'd') != NULL);
    }
    if (at < 0)
        return;
    if (debuff && ((long)game.play_gameturn >= at) && (my_player_number < PLAYERS_MAX))
        game.world_ch_lost[my_player_number] = 1; /* (each turn: the Champion's turn copies its own record) */
    if ((long)game.play_gameturn == at)
    {
        message_add_fmt(MsgType_Room, RoK_GARDEN, "Your Hatchery is now level 2");
        message_add_fmt(MsgType_Blank, 0, "A long notification, to see where its lines break now that it starts further right than before");
        message_add_fmt(MsgType_Creature, get_id(creature_desc, "ORC"), "An Orc has joined your dungeon");
        SYNCLOG("Buffs and messages test: messages added%s", debuff ? ", the Champion's debuff on" : "");
    }
    if ((long)game.play_gameturn == at + 15)
    {
        take_screenshot("scrshots/buffmsg.png");
        SYNCLOG("Buffs and messages test: done");
    }
}

/** Test hook KFX_WORLD_MAPDRAG=T (local only): at T-60 the full-screen map opens; at T the left button goes down on
 *  the middle of the map, the mouse moves 80 pixels right and 50 down over 10 turns and the button comes up (a drag:
 *  the view moves, the map stays open); at T+30 a click that doesn't move (the camera goes there, the map closes).
 *  It sets the mouse state the game's input code reads each frame (lbDisplay), not the system's mouse. */
/** Test hook KFX_WORLD_HOLDTEST=T (local, single player): at T player 0 takes over an Orc made beside its heart, with a
 *  hero Knight to fight in front of it; from T+40 the left button is held (the mouse's state, as a held button sets it)
 *  for 300 turns, then let go. Each attack the Orc starts is counted; the count is logged at T+360 (2026-11-18:
 *  hold-to-attack while possessing). */
static void world_holdtest_hook(void)
{
    static long at = -2;
    static ThingIndex orc = 0;
    static int attacks = 0;
    static CrInstance last_inst = CrInst_NULL;
    if (at == -2)
    {
        const char *v = getenv("KFX_WORLD_HOLDTEST");
        at = (v != NULL) ? atol(v) : -1;
    }
    if (at < 0)
        return;
    const long t = (long)game.play_gameturn - at;
    if ((t < 0) || (t > 360))
        return;
    static int imp_mode = -1; /* "T,imp": an imp beside gold instead, the button held to dig; its XP and gold logged */
    if (imp_mode < 0)
    {
        const char *v = getenv("KFX_WORLD_HOLDTEST");
        imp_mode = ((v != NULL) && (strstr(v, ",imp") != NULL)) ? 1 : 0;
    }
    if (imp_mode && (t == 0))
    {
        struct Thing *heart = find_players_dungeon_heart(PLAYER0);
        if (!thing_exists(heart))
        {
            at = -1;
            return;
        }
        const MapSlabCoord hx = subtile_slab(heart->mappos.x.stl.num), hy = subtile_slab(heart->mappos.y.stl.num);
        /* a claimed slab 4 east of the heart with gold east and north of it, the imp in its north-east corner (its
           facing comes from the player's view each turn: either way it faces gold) */
        place_slab_type_on_map(SlbT_CLAIMED, slab_subtile_center(hx + 4), slab_subtile_center(hy), PLAYER0, 0);
        place_slab_type_on_map(SlbT_GOLD, slab_subtile_center(hx + 5), slab_subtile_center(hy), game.neutral_player_num, 0);
        place_slab_type_on_map(SlbT_GOLD, slab_subtile_center(hx + 4), slab_subtile_center(hy - 1), game.neutral_player_num, 0);
        struct Coord3d pos;
        pos.x.val = subtile_coord_center(slab_subtile(hx + 4, 2));
        pos.y.val = subtile_coord_center(slab_subtile(hy, 0));
        pos.z.val = 0;
        struct Thing *imp = create_creature(&pos, (ThingModel)get_id(creature_desc, "IMP"), PLAYER0);
        if (!thing_exists(imp))
        {
            at = -1;
            return;
        }
        orc = imp->index;
        SYNCLOG("Hold test (imp): taking over an imp beside gold: %d", (int)control_creature_as_controller(get_my_user(), imp));
        return;
    }
    if (imp_mode)
    {
        struct Thing *imp = thing_get(orc);
        struct CreatureControl *ic = creature_control_get_from_thing(imp);
        if (!thing_exists(imp) || creature_control_invalid(ic))
            return;
        ic->active_instance_id = CrInst_FIRST_PERSON_DIG; /* its dig, as the player picks it */
        if ((t >= 20) && (t < 340))
        {
            if (t == 20)
                lbDisplay.LeftButton = 1; /* the press */
            lbDisplay.MLeftButton = 1;     /* held: it digs on (hold-to-attack covers the dig) */
        } else if (t == 340)
            lbDisplay.MLeftButton = 0;
        if ((t == 20) || (t == 360))
            SYNCLOG("Hold test (imp): turn %ld: the imp at level %d with %ld experience, carrying %ld gold (active %s, facing %d,"
                " at subtile %d,%d)", t, (int)ic->exp_level + 1, (long)ic->exp_points, (long)imp->creature.gold_carried,
                creature_instance_code_name(ic->active_instance_id), (int)imp->move_angle_xy, (int)imp->mappos.x.stl.num,
                (int)imp->mappos.y.stl.num);
        return;
    }
    if (t == 0)
    {
        struct Thing *heart = find_players_dungeon_heart(PLAYER0);
        if (!thing_exists(heart))
        {
            at = -1;
            return;
        }
        struct Coord3d pos = heart->mappos;
        pos.x.val += 3 * COORD_PER_STL;
        struct Thing *o = create_creature(&pos, (ThingModel)get_id(creature_desc, "ORC"), PLAYER0);
        pos.x.val += 2 * COORD_PER_STL;
        struct Thing *k = create_creature(&pos, (ThingModel)get_id(creature_desc, "KNIGHT"), PLAYER_GOOD);
        if (!thing_exists(o))
        {
            at = -1;
            return;
        }
        orc = o->index;
        SYNCLOG("Hold test: an Orc and %s; taking over the Orc: %d", thing_exists(k) ? "a Knight" : "no Knight",
            (int)control_creature_as_controller(get_my_user(), o));
        return;
    }
    struct Thing *o = thing_get(orc);
    struct CreatureControl *oc = creature_control_get_from_thing(o);
    if (!thing_exists(o) || creature_control_invalid(oc))
        return;
    if ((t >= 40) && (t < 340))
    {
        if (t == 40)
            lbDisplay.LeftButton = 1; /* the press */
        lbDisplay.MLeftButton = 1;     /* held */
    } else if (t == 340)
        lbDisplay.MLeftButton = 0;     /* let go */
    if ((oc->instance_id != CrInst_NULL) && (oc->inst_turn <= 1) && ((oc->instance_id != last_inst) || (oc->inst_turn == 0)))
        attacks++;
    last_inst = oc->instance_id;
    if (t == 360)
        SYNCLOG("Hold test: %d attacks started while the button was held for 300 turns (active instance %s)", attacks,
            creature_instance_code_name(oc->active_instance_id));
}

/** Test hook KFX_WORLD_VLORDTEST=T (local, single player; 2026-12-14, the Vampire Lord's summoned sword and throne):
 *  at T a claimed yard and a 3x3 Lair are laid east of player 0's heart and a Vampire Lord of level 8 stands in the
 *  yard, the view on him; at T+60 a hero Knight of level 3 comes at him. The game's own screenshots are saved as
 *  scrshots/vlord_<stage>.png: unarmed, the sword forming, the fight, the sword fading, unarmed again. Then the Lord
 *  is hurt to a fifth of his health, so that he goes to the Lair, makes his throne and sleeps on it (two more
 *  pictures). Every change of the weapon's phase is logged.
 *  KFX_WORLD_VLORDTEST=play[,T[,shot]] is the set-up of a game somebody plays: at T (60) the yard, the Lair, a 3x3
 *  Hatchery beyond it and the Vampire Lord, and nothing after that (no Knight, no hurting, the view left alone);
 *  with "shot" one picture scrshots/vlord_play.png 40 turns later (the unattended check of this set-up).
 *  KFX_WORLD_VLORDTEST=play,T,possess (plain single player): the same set-up; at T+30 the Lord is taken over in
 *  third-person Possession (behind) facing east, at T+50 he casts the Swarm of Bats; pictures
 *  scrshots/vlord_possess_NN.png every 3 turns from T+48 to T+120 with his look logged (0 solid, 1 half-clear,
 *  2 hidden): while he is the swarm his body must not be in the picture (the user, 2026-12-15: "In possession mode,
 *  when retreating in 3rd person mode, it still shows the body"). */
/** KFX_WORLD_VLORDTEST=rebirth[,T]: the Vampire Lord is reborn as bats (creature_batform.c). He stands 8 slabs east
 * of where he was made; at turn 60 he is reborn (no lair: at the Heart). Pictures every other turn
 * (vlord_rebirth_NN), the view between the two places. */
static void world_vlordtest_rebirth(struct Thing *l, long t, TbBool screen, const struct Coord3d *start)
{
    static int shots = 0;
    struct CreatureControl *lc = creature_control_get_from_thing(l);
    if (screen)
    {
        struct UserState *ustate = get_user_state(get_my_user());
        if (ustate != NULL)
        {
            struct DungeonCamera pose = ustate->dungeon_camera;
            /* the view: on him (where he dies, then where he appears); "stay" keeps it where he died */
            static int stay = -1;
            static struct Coord3d view;
            if (stay < 0)
            {
                const char *v = getenv("KFX_WORLD_VLORDTEST");
                stay = ((v != NULL) && (strstr(v, "stay") != NULL)) ? 1 : 0;
            }
            if (!stay || (t <= 59))
                view = l->mappos;
            if ((pose.x != view.x.val) || (pose.y != view.y.val))
            {
                pose.x = view.x.val;
                pose.y = view.y.val;
                ustate->dungeon_camera = pose;
                sync_local_camera_pose(get_my_user(), &pose);
            }
        }
        lbDisplay.MMouseX = lbDisplay.MouseX = 3;
        lbDisplay.MMouseY = lbDisplay.MouseY = (long)lbDisplay.PhysicalScreenHeight - 3;
    }
    if (t == 39)
    {
        struct Coord3d pos = *start;
        pos.x.val += 8 * COORD_PER_SLB;
        pos.z.val = get_floor_height_at(&pos);
        move_thing_in_map(l, &pos);
        reset_interpolation_of_thing(l);
    }
    if (t == 60)
    {
        const struct Coord3d was = l->mappos;
        const int level = lc->exp_level;
        /* the return itself: he has no lair in this scene, and without one a real death is for good (the user,
         * 2026-12-15: "Do not make him return to the Heart in case of no Lair") */
        creature_rebirth_at_lair(l);
        SYNCLOG("VLord rebirth: turn %ld: reborn %.2f slabs away, level %d -> %d, in bat form %d, %d scattering swarms", t,
            (double)get_2d_distance(&was, &l->mappos) / COORD_PER_SLB, level + 1, lc->exp_level + 1, (int)creature_in_bat_form(l),
            creature_batform_flocks());
    }
    if ((t > 60) && (t <= 112) && ((t % 4) == 0))
        SYNCLOG("VLord rebirth: turn %ld: in bat form %d, look %d, %d scattering swarms", t, (int)creature_in_bat_form(l),
            creature_batform_look(l), creature_batform_flocks());
    if (screen && (t >= 58) && (t <= 112) && ((t & 1) == 0) && (shots < 30))
    {
        char fname[64];
        snprintf(fname, sizeof(fname), "scrshots/vlord_rebirth_%02d.png", shots++);
        take_screenshot(fname);
    }
    if (t == 125)
        SYNCLOG("VLord bats: done at turn %ld (rebirth)", t);
}

/** The Swarm of Bats part of KFX_WORLD_VLORDTEST (=bats[,T]): the retreat (creature_batform.c). A Vampire Lord of
 *  level 8 six slabs along a strip of claimed ground running east of the heart; 40 turns in a Knight of level 8 comes
 *  from the strip's east end. Once they fight his health is put just under three quarters (two petals lost): he must
 *  become the swarm, fly away from the Knight, hold his ground and throw Drain until the Knight is within 1.5 slabs,
 *  then fight by hand. 100 turns after that his health is put just under half, for a second retreat. Both are kept
 *  alive. Everything is logged; pictures scrshots/vlord_bats_<a|b>_NN.png while a cast, a flight, the landing or the
 *  holding shows. */
static void world_vlordtest_bats(struct Thing *l, long t, TbBool screen, const struct Coord3d *start)
{
    static int stage = 0, shots = 0, was = 0, hold_was = 0, hurts = 0, drains = 0, drains_held = 0, swung = 0;
    static long since = -1, cast_at = -1, hold_at = -1, held_end = -1;
    static ThingIndex knight = 0;
    static CrInstance last_inst = 0;
    static struct Coord3d from;
    struct CreatureControl *lc = creature_control_get_from_thing(l);
    const CrInstance inst = (CrInstance)get_id(instance_desc, "BAT_SWARM");
    const CrInstance drain = (CrInstance)get_id(instance_desc, "DRAIN");
    const CrInstance swing = (CrInstance)get_id(instance_desc, "SWING_WEAPON_SWORD");
    if (screen)
    {
        struct UserState *ustate = get_user_state(get_my_user());
        if (ustate != NULL)
        {
            struct DungeonCamera pose = ustate->dungeon_camera;
            /* the view stays on the middle of the strip */
            if ((pose.x != start->x.val + 2 * COORD_PER_SLB) || (pose.y != start->y.val))
            {
                pose.x = start->x.val + 2 * COORD_PER_SLB;
                pose.y = start->y.val;
                ustate->dungeon_camera = pose;
                sync_local_camera_pose(get_my_user(), &pose);
            }
        }
        lbDisplay.MMouseX = lbDisplay.MouseX = 3;
        lbDisplay.MMouseY = lbDisplay.MouseY = (long)lbDisplay.PhysicalScreenHeight - 3;
    }
    if (t == 39)
    {
        struct Coord3d pos = *start;
        pos.x.val += 6 * COORD_PER_SLB;
        pos.z.val = get_floor_height_at(&pos);
        l->move_angle_xy = ANGLE_EAST;
        move_thing_in_map(l, &pos);
        reset_interpolation_of_thing(l);
    }
    if (t == 40)
    {
        struct Coord3d pos = *start;
        pos.x.val += 10 * COORD_PER_SLB;
        struct Thing *k = create_creature(&pos, (ThingModel)get_id(creature_desc, "KNIGHT"), PLAYER_GOOD);
        if (thing_exists(k))
        {
            init_creature_level(k, 7);
            knight = k->index;
        }
        SYNCLOG("VLord bats: turn %ld: %s four slabs east of him (his powers: swarm %d, Drain %d)", t,
            thing_exists(k) ? "a Knight of level 8 comes" : "no Knight", (int)creature_instance_is_available(l, inst),
            (int)creature_instance_is_available(l, drain));
    }
    struct Thing *k = thing_get(knight);
    const TbBool kok = (knight != 0) && thing_exists(k) && thing_is_creature(k);
    const double kdist = kok ? (double)get_2d_distance(&l->mappos, &k->mappos) / COORD_PER_SLB : -1.0;
    int mark = -1;
    const int hold = creature_batform_retreat_state(l, &mark);
    if (kok)
    {
        /* both live through the test */
        struct CreatureControl *kc = creature_control_get_from_thing(k);
        if (k->health < kc->max_health / 2)
            k->health = kc->max_health;
        if (l->health < lc->max_health * 3 / 10)
            l->health = lc->max_health * 3 / 10;
    }
    if ((hurts < 2) && kok && (lc->combat_flags != 0) && !creature_in_bat_form(l) && (hold == 0)
     && (((hurts == 0) && (t >= 100)) || ((hurts == 1) && (held_end >= 0) && (t - held_end >= 100))))
    {
        const HitPoints want = lc->max_health * ((hurts == 0) ? 74 : 49) / 100;
        if (l->health > want)
            l->health = want;
        hurts++;
        SYNCLOG("VLord bats: turn %ld: his health put to %ld of %ld (petals counted from %d; the Knight %.2f slabs away)", t,
            (long)l->health, (long)lc->max_health, mark, kdist);
    }
    /* what he starts doing */
    if ((lc->instance_id != CrInst_NULL) && (lc->inst_turn <= 1) && ((lc->instance_id != last_inst) || (lc->inst_turn == 0)))
    {
        if (lc->instance_id == drain)
        {
            drains++;
            if (hold == 2)
                drains_held++;
        }
        if ((lc->instance_id == swing) && (held_end >= 0) && !swung)
        {
            swung = 1;
            SYNCLOG("VLord bats: turn %ld: his first sword swing after holding (%ld turns after; the Knight %.2f slabs away)", t,
                t - held_end, kdist);
        }
    }
    last_inst = lc->instance_id;
    const int now = creature_in_bat_form(l) ? 2 : ((inst > 0) && (lc->instance_id == inst)) ? 1 : 0;
    if (now != was)
    {
        if ((now != 0) && (was == 0))
        {
            stage++;
            shots = 0;
            cast_at = t;
            from = l->mappos;
            swung = 0;
            held_end = -1;
        }
        SYNCLOG("VLord bats: turn %ld: %s (weapon phase %d, state %d, %.2f slabs from the cast, the Knight %.2f slabs away)", t,
            (now == 2) ? "a swarm of bats" : (now == 1) ? "casting" : "himself again", creature_weapon_phase(l),
            (int)l->active_state, (cast_at >= 0) ? (double)get_2d_distance(&from, &l->mappos) / COORD_PER_SLB : 0.0, kdist);
        if (now == 0)
            since = t;
        was = now;
    }
    if (hold != hold_was)
    {
        if (hold == 2)
        {
            hold_at = t;
            drains_held = 0;
            SYNCLOG("VLord bats: turn %ld: holds his ground (the Knight %.2f slabs away, state %d, combat %d)", t, kdist,
                (int)l->active_state, (int)lc->combat_flags);
        } else if (hold_was == 2)
        {
            held_end = t;
            SYNCLOG("VLord bats: turn %ld: holding over after %ld turns: %d Drains thrown from there, the Knight %.2f slabs away", t,
                t - hold_at, drains_held, kdist);
        }
        hold_was = hold;
    }
    if ((hold == 2) && (((t - hold_at) % 20) == 10))
        SYNCLOG("VLord bats: turn %ld: holding: the Knight %.2f slabs away, %d Drains so far, state %d, instance %d", t, kdist,
            drains_held, (int)l->active_state, (int)lc->instance_id);
    if (screen && (stage > 0) && (stage <= 2) && (shots < 70)
     && ((((t & 1) == 0) && ((now != 0) || ((since >= 0) && (t - since <= 16)))) || ((hold == 2) && ((t % 5) == 0))
      || ((held_end >= 0) && (t - held_end <= 30) && ((t % 5) == 0))))
    {
        char fname[64];
        snprintf(fname, sizeof(fname), "scrshots/vlord_bats_%c_%02d.png", 'a' + stage - 1, shots++);
        take_screenshot(fname);
    }
    if ((t == 1200) || ((stage >= 2) && (held_end >= 0) && (t - held_end == 60)))
        SYNCLOG("VLord bats: done at turn %ld (%d retreats, %d Drains in all)", t, stage, drains);
}

/** Test hook KFX_WORLD_SAHTEST=T[,sleep] (local, single player; 2026-12-15, the Sahuagin under water,
 *  creature_submerge.c): at T a pool of water 5x3 slabs is laid east of player 0's heart with a claimed strip
 *  before it, a wild (heroes') Sahuagin of level 3 waits under its middle, a keeper's Sahuagin of level 2 stands on
 *  the strip, the view on the pool. At T+60 a keeper's Troll of level 1 is set down on the hidden one's slab. The
 *  game's own screenshots: scrshots/sah_<NN>.png every 4 turns from T+30 to T+200 (bubbles and shadow, the grab, the
 *  drag, the leap, the fight), every phase change logged. "sleep": instead a 3x3 Lair beside the strip and the
 *  keeper's Sahuagin hurt to a fifth, so that it sleeps in its altar (pictures sah_sleep_NN every 10 turns). */
/** KFX_WORLD_SAHTEST=play (2026-12-15): the user's play scene. At T, east of player 0's Heart (beside its 3x3): a claimed yard
 *  3 slabs wide, a pool of 6x5 slabs beyond it with three wild (heroes') Sahuagins of levels 3, 4 and 5 hidden under
 *  it, two of the keeper's Sahuagins of level 4 and two Trolls of level 2 on the yard, a 3x3 Lair south of the yard,
 *  the area revealed and the view on the pool. Nothing is driven after that. "shot": one picture at T+40
 *  (scrshots/sah_play.png). */
static ThingIndex sahtest_wader = 0;
static TbBool sahtest_corpse = false;
static TbBool sahtest_speed = false;    /* "play,T,wade,speed": the wader under Speed (its afterimages) */   /* "play,T,wade,corpse": the wader killed on the yard, then one in the Hand */
static struct Coord3d sahtest_corpse_pos;

static void world_sahtest_play(long t, int mode)
{
    if ((mode == 2) && (t == 40))
        take_screenshot("scrshots/sah_play.png");
    if ((mode == 3) && (t > 0))
    {
        /* the wading check: the view kept on the keeper's Sahuagin in the pool, a picture every 3 turns */
        struct Thing *wd = thing_get(sahtest_wader);
        if (sahtest_corpse)
        {
            /* the corpse check: the wader moved onto the yard and killed; its corpse pictured; then a Sahuagin held */
            if ((t == 20) && thing_exists(wd))
            {
                struct Coord3d yp = wd->mappos;
                yp.x.val -= 4 * COORD_PER_STL * STL_PER_SLB;
                yp.z.val = get_floor_height_at(&yp);
                move_thing_in_map(wd, &yp);
            }
            if ((t == 24) && thing_exists(wd))
            {
                sahtest_corpse_pos = wd->mappos;
                kill_creature(wd, INVALID_THING, -1, CrDed_Default);
                SYNCLOG("Sah corpse: killed at (%d,%d)", (int)sahtest_corpse_pos.x.val, (int)sahtest_corpse_pos.y.val);
            }
            const TbBool hold = (t >= 100);
            if (t == 100)
            {
                struct Thing *heart = find_players_dungeon_heart(PLAYER0);
                const long model = get_id(creature_desc, "SAHUAGIN");
                struct Thing *h = thing_exists(heart) ? create_creature(&heart->mappos, (ThingModel)model, PLAYER0) : INVALID_THING;
                SYNCLOG("Sah corpse: held %d", (int)(thing_exists(h) && place_thing_in_power_hand(h, PLAYER0)));
            }
            lbDisplay.MMouseX = lbDisplay.MouseX = hold ? (long)lbDisplay.PhysicalScreenWidth / 2 : 3;
            lbDisplay.MMouseY = lbDisplay.MouseY = hold ? (long)lbDisplay.PhysicalScreenHeight / 2 : (long)lbDisplay.PhysicalScreenHeight - 3;
            struct UserState *us = get_user_state(get_my_user());
            if ((us != NULL) && (t >= 24))
            {
                struct DungeonCamera pose = us->dungeon_camera;
                pose.x = sahtest_corpse_pos.x.val;
                pose.y = sahtest_corpse_pos.y.val;
                us->dungeon_camera = pose;
                sync_local_camera_pose(get_my_user(), &pose);
            }
            if ((t >= 30) && ((t % 10) == 0) && (t <= 120))
            {
                char fname[64];
                snprintf(fname, sizeof(fname), "scrshots/sah_corpse_%03ld.png", t);
                take_screenshot(fname);
            }
            return;
        }
        if (!thing_exists(wd))
            return;
        if (sahtest_speed && ((t == 10) || (t == 90)))
        {
            const long spk = get_id(spell_desc, "SPELL_SPEED");
            if (spk > 0)
                apply_spell_effect_to_thing(wd, (SpellKind)spk, 5, PLAYER0);
            SYNCLOG("Sah speed: spell %ld, under it %d", spk, (int)creature_under_spell_effect(wd, CSAfF_Speed));
        }
        lbDisplay.MMouseX = lbDisplay.MouseX = 3; /* (the hand out of the pictures) */
        lbDisplay.MMouseY = lbDisplay.MouseY = (long)lbDisplay.PhysicalScreenHeight - 3;
        if (t == 60)
        {
            /* a hero to fight in the water (the thrust while wading) */
            struct Coord3d bp = wd->mappos;
            bp.x.val += 300;
            struct Thing *b = create_creature(&bp, (ThingModel)get_id(creature_desc, "BARBARIAN"), PLAYER_GOOD);
            if (thing_exists(b))
                init_creature_level(b, 1);
        }
        struct UserState *us = get_user_state(get_my_user());
        if (us != NULL)
        {
            struct DungeonCamera pose = us->dungeon_camera;
            pose.x = wd->mappos.x.val;
            pose.y = wd->mappos.y.val;
            us->dungeon_camera = pose;
            sync_local_camera_pose(get_my_user(), &pose);
        }
        if ((t >= 10) && ((t % 3) == 0) && (t <= 160))
        {
            char fname[64];
            snprintf(fname, sizeof(fname), "scrshots/sah_wade_%03ld.png", t);
            take_screenshot(fname);
            SYNCLOG("Sah wade: turn %ld %s: state %d, sprite %d frame %d, on water %d, at (%d,%d) z %d", t, fname,
                (int)wd->active_state, (int)wd->anim_sprite, (int)wd->current_frame,
                (int)((wd->movement_flags & TMvF_IsOnWater) != 0), (int)wd->mappos.x.val, (int)wd->mappos.y.val,
                (int)wd->mappos.z.val);
        }
        return;
    }
    if (t != 0)
        return;
    struct Thing *heart = find_players_dungeon_heart(PLAYER0);
    const long model = get_id(creature_desc, "SAHUAGIN");
    if (!thing_exists(heart) || (model <= 0))
    {
        SYNCLOG("Sah play: no heart or no SAHUAGIN kind (%ld)", model);
        return;
    }
    const MapSlabCoord hx = subtile_slab(heart->mappos.x.stl.num), hy = subtile_slab(heart->mappos.y.stl.num);
    for (int dy = -2; dy <= 5; dy++)
        for (int dx = 2; dx <= 4; dx++)
            place_slab_type_on_map(SlbT_CLAIMED, slab_subtile_center(hx + dx), slab_subtile_center(hy + dy), PLAYER0, 0);
    for (int dy = -2; dy <= 2; dy++)
        for (int dx = 5; dx <= 10; dx++)
            place_slab_type_on_map(SlbT_WATER, slab_subtile_center(hx + dx), slab_subtile_center(hy + dy), game.neutral_player_num, 0);
    for (int dy = 3; dy <= 5; dy++)
        for (int dx = 2; dx <= 4; dx++)
            replace_slab_from_script(hx + dx, hy + dy, SlbT_LAIR); /* (claimed first: a room keeps the slab's owner) */
    reveal_map_area(PLAYER0, slab_subtile_center(hx) - 4, slab_subtile_center(hx + 11) + 2, slab_subtile_center(hy - 3) - 2,
        slab_subtile_center(hy + 6) + 2);
    static const signed char wild_at[3][2] = {{7, -1}, {9, 1}, {6, 2}};
    int made = 0;
    for (int i = 0; i < ((mode == 3) ? 0 : 3); i++)
    {
        struct Coord3d pos = heart->mappos;
        pos.x.val = subtile_coord_center(slab_subtile_center(hx + wild_at[i][0]));
        pos.y.val = subtile_coord_center(slab_subtile_center(hy + wild_at[i][1]));
        pos.z.val = 0;
        struct Thing *w = create_creature(&pos, (ThingModel)model, PLAYER_GOOD);
        if (thing_exists(w))
        {
            init_creature_level(w, 2 + i);
            creature_submerge_begin(w, true);
            made++;
        }
    }
    const long troll = get_id(creature_desc, "TROLL");
    for (int i = 0; i < 4; i++)
    {
        struct Coord3d pos = heart->mappos;
        pos.x.val = subtile_coord_center(slab_subtile_center(hx + 3));
        pos.y.val = subtile_coord_center(slab_subtile_center(hy - 1 + i));
        pos.z.val = 0;
        const long kind = (i < 2) ? model : troll;
        struct Thing *c = (kind > 0) ? create_creature(&pos, (ThingModel)kind, PLAYER0) : INVALID_THING;
        if (thing_exists(c))
            init_creature_level(c, (i < 2) ? 3 : 1);
    }
    if (mode == 3)
    {
        struct Coord3d pos = heart->mappos;
        pos.x.val = subtile_coord_center(slab_subtile_center(hx + 7));
        pos.y.val = subtile_coord_center(slab_subtile_center(hy));
        pos.z.val = 0;
        struct Thing *wd = create_creature(&pos, (ThingModel)model, PLAYER0);
        if (thing_exists(wd))
        {
            init_creature_level(wd, 3);
            sahtest_wader = wd->index;
        }
    }
    struct UserState *ustate = get_user_state(get_my_user());
    if (ustate != NULL)
    {
        struct DungeonCamera pose = ustate->dungeon_camera;
        pose.x = subtile_coord_center(slab_subtile_center(hx + 6));
        pose.y = subtile_coord_center(slab_subtile_center(hy + 1));
        ustate->dungeon_camera = pose;
        sync_local_camera_pose(get_my_user(), &pose);
    }
    SYNCLOG("Sah play: yard, pool and Lair east of the heart at slab (%d,%d); %d wild Sahuagins hidden in the pool", (int)hx,
        (int)hy, made);
}

static void world_sahtest_hook(void)
{
    static long at = -2;
    static int sleep_mode = 0, fight_mode = 0, dive_mode = 0, play_mode = 0;
    static ThingIndex wild = 0, own = 0, prey = 0, foe = 0;
    static int last_phase = -1;
    if (at == -2)
    {
        const char *v = getenv("KFX_WORLD_SAHTEST");
        at = (v != NULL) ? atol(v) : -1;
        if ((v != NULL) && (strstr(v, "sleep") != NULL))
            sleep_mode = 1;
        if ((v != NULL) && (strstr(v, "dive") != NULL))
            dive_mode = 1; /* the wild one stands in the pool and dives at T+30 (pictures every turn) */
        if ((v != NULL) && (strstr(v, "fight") != NULL))
            sleep_mode = fight_mode = 1; /* (the sleep test's open ground, no Lair) */
        if ((v != NULL) && (strncmp(v, "play", 4) == 0))
        {
            /* "play[,T][,shot]": a scene for the user to PLAY (play_sahuagin.ps1), nothing driven after it is laid */
            const char *c = strchr(v, ',');
            at = (c != NULL) ? atol(c + 1) : 60;
            play_mode = ((c != NULL) && (strstr(c, "shot") != NULL)) ? 2 : 1;
            if ((c != NULL) && (strstr(c, "wade") != NULL))
                play_mode = 3; /* the check of wading: no wild ones, a keeper's Sahuagin in the pool, pictures */
            sahtest_corpse = (c != NULL) && (strstr(c, "corpse") != NULL);
            sahtest_speed = (c != NULL) && (strstr(c, "speed") != NULL);
        }
        if ((v != NULL) && (at <= 0))
            at = 60;
    }
    if ((at < 0) || netstate_dedicated())
        return;
    const long t = (long)game.play_gameturn - at;
    if (t < 0)
        return;
    if (play_mode)
    {
        world_sahtest_play(t, play_mode);
        if ((t > 0) && ((play_mode == 1) || ((play_mode == 2) && (t >= 40)) || ((play_mode == 3) && (t > 160))))
            at = -1;
        return;
    }
    struct Thing *heart = find_players_dungeon_heart(PLAYER0);
    if (!thing_exists(heart))
    {
        SYNCLOG("Sah test: no heart");
        at = -1;
        return;
    }
    const MapSlabCoord hx = subtile_slab(heart->mappos.x.stl.num), hy = subtile_slab(heart->mappos.y.stl.num);
    const long model = get_id(creature_desc, "SAHUAGIN");
    if (t == 0)
    {
        if (model <= 0)
        {
            SYNCLOG("Sah test: no SAHUAGIN kind");
            at = -1;
            return;
        }
        for (int dy = -1; dy <= 1; dy++)
        {
            place_slab_type_on_map(SlbT_CLAIMED, slab_subtile_center(hx + 2), slab_subtile_center(hy + dy), PLAYER0, 0);
            for (int dx = 3; dx <= 7; dx++)
                place_slab_type_on_map(SlbT_WATER, slab_subtile_center(hx + dx), slab_subtile_center(hy + dy), game.neutral_player_num, 0);
        }
        if (sleep_mode) /* (an open claimed border round it, so nothing stands behind rock) */
            for (int dx = 1; dx <= 5; dx++)
                for (int dy = 2; dy <= 6; dy++)
                    place_slab_type_on_map(SlbT_CLAIMED, slab_subtile_center(hx + dx), slab_subtile_center(hy + dy), PLAYER0, 0);
        if (sleep_mode && !fight_mode)
            for (int dx = 2; dx <= 4; dx++)
                for (int dy = 3; dy <= 5; dy++)
                {
                    /* (claimed first: a room keeps the slab's owner) */
                    place_slab_type_on_map(SlbT_CLAIMED, slab_subtile_center(hx + dx), slab_subtile_center(hy + dy), PLAYER0, 0);
                    replace_slab_from_script(hx + dx, hy + dy, SlbT_LAIR);
                }
        if (sleep_mode)
            reveal_map_area(PLAYER0, slab_subtile_center(hx) - 4, slab_subtile_center(hx + 7), slab_subtile_center(hy) - 4,
                slab_subtile_center(hy + 8));
        struct Coord3d pos = heart->mappos;
        pos.x.val = subtile_coord_center(slab_subtile_center(hx + 5));
        pos.y.val = subtile_coord_center(slab_subtile_center(hy));
        pos.z.val = 0;
        struct Thing *w = sleep_mode ? INVALID_THING : create_creature(&pos, (ThingModel)model, PLAYER_GOOD);
        pos.x.val = subtile_coord_center(slab_subtile_center(hx + 2));
        pos.y.val = subtile_coord_center(slab_subtile_center(hy + 1));
        struct Thing *o = create_creature(&pos, (ThingModel)model, PLAYER0);
        if (thing_exists(w))
        {
            init_creature_level(w, 2);
            wild = w->index;
            if (!dive_mode)
                creature_submerge_begin(w, true);
        }
        if (thing_exists(o))
        {
            init_creature_level(o, 1);
            own = o->index;
        }
        if (fight_mode && thing_exists(o))
        {
            /* a Barbarian of the heroes two slabs off on the diagonal, the keeper's Sahuagin in the open */
            init_creature_level(o, 4);
            struct Coord3d at3 = o->mappos;
            at3.x.val = subtile_coord_center(slab_subtile_center(hx + 2));
            at3.y.val = subtile_coord_center(slab_subtile_center(hy + 3));
            move_thing_in_map(o, &at3);
            pos.x.val = subtile_coord_center(slab_subtile_center(hx + 4));
            pos.y.val = subtile_coord_center(slab_subtile_center(hy + 5));
            struct Thing *b = create_creature(&pos, (ThingModel)get_id(creature_desc, "BARBARIAN"), PLAYER_GOOD);
            if (thing_exists(b))
            {
                init_creature_level(b, 2);
                foe = b->index;
            }
        }
        struct UserState *ustate = get_user_state(get_my_user());
        if (ustate != NULL)
        {
            struct DungeonCamera pose = ustate->dungeon_camera;
            pose.x = subtile_coord_center(slab_subtile_center(hx + 4));
            pose.y = subtile_coord_center(slab_subtile_center(hy + (sleep_mode ? 2 : 0)));
            ustate->dungeon_camera = pose;
            sync_local_camera_pose(get_my_user(), &pose);
        }
        SYNCLOG("Sah test: pool east of the heart, wild Sahuagin %d under it, keeper's Sahuagin %d", (int)wild, (int)own);
        return;
    }
    lbDisplay.MMouseX = lbDisplay.MouseX = 3;
    lbDisplay.MMouseY = lbDisplay.MouseY = (long)lbDisplay.PhysicalScreenHeight - 3;
    {
        /* the view stays where it was put (the arrival view would take it back to the heart) */
        struct UserState *ustate = get_user_state(get_my_user());
        if (ustate != NULL)
        {
            struct DungeonCamera pose = ustate->dungeon_camera;
            const MapCoord want_x = subtile_coord_center(slab_subtile_center(hx + (sleep_mode ? 2 : 4)));
            const MapCoord want_y = subtile_coord_center(slab_subtile_center(hy + (sleep_mode ? 2 : 0)));
            if ((pose.x != want_x) || (pose.y != want_y))
            {
                pose.x = want_x;
                pose.y = want_y;
                ustate->dungeon_camera = pose;
                sync_local_camera_pose(get_my_user(), &pose);
            }
        }
    }
    char fname[64];
    if (sleep_mode)
    {
        struct Thing *o = thing_get(own);
        if (fight_mode)
        {
            struct Thing *b = thing_get(foe);
            if ((t >= 20) && ((t % 2) == 0) && (t <= 260) && thing_exists(o))
            {
                snprintf(fname, sizeof(fname), "scrshots/sah_fight_%03ld.png", t);
                take_screenshot(fname);
                const long want = thing_exists(b) ? (long)get_angle_xy_to(&o->mappos, &b->mappos) : -1;
                SYNCLOG("Sah fight: turn %ld %s: state %d, sprite %d frame %d, facing %d, to foe %ld, cam %d, foe at (%d,%d) me (%d,%d) foe hp %d",
                    t, fname, (int)o->active_state, (int)o->anim_sprite, (int)o->current_frame, (int)o->move_angle_xy, want,
                    (int)get_user_state(get_my_user())->dungeon_camera.yaw[0],
                    thing_exists(b) ? (int)b->mappos.x.val : -1, thing_exists(b) ? (int)b->mappos.y.val : -1,
                    (int)o->mappos.x.val, (int)o->mappos.y.val, thing_exists(b) ? (int)b->health : -1);
            }
            if (t > 260)
            {
                SYNCLOG("Sah test: done (fight)");
                at = -1;
            }
            return;
        }
        if (t == 30 && thing_exists(o))
        {
            o->health = max(1, o->health / 5);
            SYNCLOG("Sah test: turn %ld: the keeper's Sahuagin is hurt to %d", t, (int)o->health);
        }
        if ((t >= 100) && ((t % 4) == 0) && (t <= 300))
        {
            snprintf(fname, sizeof(fname), "scrshots/sah_sleep_%02ld.png", (t - 100) / 4);
            take_screenshot(fname);
            if (thing_exists(o))
                SYNCLOG("Sah test: turn %ld picture %s: state %d, sprite %d", t, fname, (int)o->active_state, (int)o->anim_sprite);
        }
        if (t > 300)
        {
            SYNCLOG("Sah test: done (sleep)");
            at = -1;
        }
        return;
    }
    struct Thing *w = thing_get(wild);
    if (dive_mode)
    {
        if ((t == 30) && thing_exists(w))
            SYNCLOG("Sah test: turn %ld: dive %s", t, creature_submerge_begin(w, false) ? "begun" : "refused");
        const int dph = thing_exists(w) ? creature_submerge_phase(w) : -1;
        if ((t >= 26) && (t <= 60))
        {
            snprintf(fname, sizeof(fname), "scrshots/sah_dive_%03ld.png", t);
            take_screenshot(fname);
            SYNCLOG("Sah test: turn %ld %s: phase %d, look %d, sprite %d frame %d/%d, depth %d", t, fname, dph,
                thing_exists(w) ? creature_submerge_look(w) : -1, thing_exists(w) ? (int)w->anim_sprite : -1,
                thing_exists(w) ? (int)w->current_frame : -1, thing_exists(w) ? (int)w->max_frames : -1,
                thing_exists(w) ? (int)creature_control_get_from_thing(w)->sacrifice.animation_counter : -1);
        }
        if (t > 60)
        {
            SYNCLOG("Sah test: done (dive)");
            at = -1;
        }
        return;
    }
    if (t == 60)
    {
        struct Coord3d pos = thing_exists(w) ? w->mappos : heart->mappos;
        pos.x.val += 60;
        struct Thing *k = create_creature(&pos, (ThingModel)get_id(creature_desc, "TROLL"), PLAYER0);
        if (thing_exists(k))
        {
            init_creature_level(k, 0);
            prey = k->index;
        }
        SYNCLOG("Sah test: turn %ld: a Troll set down on its slab (%d)", t, (int)prey);
    }
    const int ph = thing_exists(w) ? creature_submerge_phase(w) : -1;
    if (ph != last_phase)
    {
        struct Thing *k = thing_get(prey);
        SYNCLOG("Sah test: turn %ld: wild Sahuagin phase %d, look %d, sprite %d; Troll health %d", t, ph,
            thing_exists(w) ? creature_submerge_look(w) : -1, thing_exists(w) ? (int)w->anim_sprite : -1,
            thing_exists(k) ? (int)k->health : -1);
        last_phase = ph;
    }
    if ((t >= 2) && (t <= 200) && ((t <= 40) ? ((t % 2) == 0) : ((t % 4) == 2)))
    {
        snprintf(fname, sizeof(fname), "scrshots/sah_t%03ld.png", t);
        take_screenshot(fname);
    }
    if (t > 200)
    {
        SYNCLOG("Sah test: done");
        at = -1;
    }
}

static void world_vlordtest_hook(void)
{
    static long at = -2;
    static int play = 0, bats = 0;
    static struct Coord3d bats_start;
    static ThingIndex lord = 0, knight = 0;
    static int last_phase = -1, fought = 0, hurt = 0, slept = 0;
    static long phase_at = 0, sleep_at = -1, hurt_at = -1, fight_last = -1;
    static struct Coord3d home;
    if (at == -2)
    {
        const char *v = getenv("KFX_WORLD_VLORDTEST");
        at = (v != NULL) ? atol(v) : -1;
        if ((v != NULL) && (strncmp(v, "play", 4) == 0))
        {
            const char *c = strchr(v, ',');
            at = (c != NULL) ? atol(c + 1) : 60;
            if (at <= 0)
                at = 60;
            play = ((c != NULL) && (strstr(c, "shot") != NULL)) ? 2 : 1;
            if ((c != NULL) && (strstr(c, "possess") != NULL))
                play = 3;
        }
        if ((v != NULL) && (strncmp(v, "bats", 4) == 0))
        {
            const char *c = strchr(v, ',');
            at = (c != NULL) ? atol(c + 1) : 60;
            if (at <= 0)
                at = 60;
            bats = 1;
        }
        if ((v != NULL) && (strncmp(v, "rebirth", 7) == 0))
        {
            /* the bats scene's strip; he is reborn at the Heart from its far end (world_vlordtest_rebirth) */
            const char *c = strchr(v, ',');
            at = (c != NULL) ? atol(c + 1) : 60;
            if (at <= 0)
                at = 60;
            bats = 2;
        }
    }
    if (at < 0)
        return;
    const long t = (long)game.play_gameturn - at;
    if (t < 0)
        return;
    if (play && (t > 0))
    {
        if ((play == 2) && (t == 40) && !netstate_dedicated())
            take_screenshot("scrshots/vlord_play.png");
        if (play == 3)
        {
            struct Thing *l = thing_get(lord);
            if (!thing_exists(l) || network_is_active())
            {
                SYNCLOG("VLord test: the Vampire Lord is gone (possession)");
                at = -1;
                return;
            }
            if (t == 30)
            {
                /* (he has wandered since T: back to where he was made, the whole yard, Lair and Hatchery east of him) */
                move_thing_in_map(l, &home);
                reset_interpolation_of_thing(l);
                l->move_angle_xy = ANGLE_EAST;
                local_state.camera.third_person = PossV_Behind;
                local_state.camera.third_person_chosen = true;
                SYNCLOG("VLord possess: taken over in third person: %d", (int)control_creature_as_controller(get_my_user(), l));
            }
            if (t == 50)
            {
                const CrInstance inst = (CrInstance)get_id(instance_desc, "BAT_SWARM");
                l->move_angle_xy = ANGLE_EAST;
                if (inst > 0)
                    set_creature_instance(l, inst, 0, 0);
                SYNCLOG("VLord possess: casts the Swarm of Bats (instance %d) at (%d,%d)", (int)inst, (int)l->mappos.x.val,
                    (int)l->mappos.y.val);
            }
            if ((t >= 48) && (t <= 120) && ((t % 3) == 0))
            {
                char fname[64];
                snprintf(fname, sizeof(fname), "scrshots/vlord_possess_%02ld.png", (t - 48) / 3);
                take_screenshot(fname);
                SYNCLOG("VLord possess: turn %ld picture %02ld: look %d (2 = hidden), in bat form %d, at (%d,%d), view %d", t,
                    (t - 48) / 3, creature_batform_look(l), (int)creature_in_bat_form(l), (int)l->mappos.x.val,
                    (int)l->mappos.y.val, (int)local_possession_view());
            }
            if (t >= 122)
            {
                SYNCLOG("VLord test: done (possession)");
                at = -1;
            }
            return;
        }
        if ((play == 1) || (t >= 40))
            at = -1;
        return;
    }
    /* on a world's own machine (the built-in server, by KFX_BUILTIN_SERVER_ENV) there is no screen: the scene and
       the log lines only; the player's game takes its pictures with KFX_WORLD_SHOTS */
    const TbBool screen = !netstate_dedicated();
    if (t == 0)
    {
        struct Thing *heart = find_players_dungeon_heart(PLAYER0);
        const long model = get_id(creature_desc, "VAMPIRE_LORD");
        if (!thing_exists(heart) || (model <= 0))
        {
            SYNCLOG("VLord test: no heart or no VAMPIRE_LORD kind (%ld)", model);
            at = -1;
            return;
        }
        const MapSlabCoord hx = subtile_slab(heart->mappos.x.stl.num), hy = subtile_slab(heart->mappos.y.stl.num);
        for (int dx = 2; dx <= 5; dx++)
            for (int dy = -1; dy <= 1; dy++)
                place_slab_type_on_map(SlbT_CLAIMED, slab_subtile_center(hx + dx), slab_subtile_center(hy + dy), PLAYER0, 0);
        for (int dx = 6; dx <= 8; dx++)
            for (int dy = -1; dy <= 1; dy++)
            {
                if (bats)
                    place_slab_type_on_map(SlbT_CLAIMED, slab_subtile_center(hx + dx), slab_subtile_center(hy + dy), PLAYER0, 0);
                else
                    replace_slab_from_script(hx + dx, hy + dy, SlbT_LAIR);
            }
        if (bats)
            for (int dx = 9; dx <= 13; dx++)
                for (int dy = -1; dy <= 1; dy++)
                    place_slab_type_on_map(SlbT_CLAIMED, slab_subtile_center(hx + dx), slab_subtile_center(hy + dy), PLAYER0, 0);
        if (play)
            for (int dx = 9; dx <= 11; dx++)
                for (int dy = -1; dy <= 1; dy++)
                    replace_slab_from_script(hx + dx, hy + dy, SlbT_GARDEN);
        struct Coord3d pos = heart->mappos;
        pos.x.val = subtile_coord_center(slab_subtile_center(hx + 3));
        pos.y.val = subtile_coord_center(slab_subtile_center(hy));
        struct Thing *l = create_creature(&pos, (ThingModel)model, PLAYER0);
        if (!thing_exists(l))
        {
            SYNCLOG("VLord test: the Vampire Lord could not be made");
            at = -1;
            return;
        }
        init_creature_level(l, 7);
        lord = l->index;
        home = pos;
        if (bats)
        {
            bats_start = pos;
            SYNCLOG("VLord bats: a Vampire Lord (kind %ld, thing %d) on a strip east of the heart", model, (int)lord);
            return;
        }
        if (play)
        {
            SYNCLOG("VLord play: a Vampire Lord (kind %ld, thing %d) east of the heart, a Lair and a Hatchery beyond", model,
                (int)lord);
            return;
        }
        struct UserState *ustate = screen ? get_user_state(get_my_user()) : NULL;
        if (ustate != NULL)
        {
            struct DungeonCamera pose = ustate->dungeon_camera;
            pose.x = subtile_coord_center(slab_subtile_center(hx + 5));
            pose.y = pos.y.val;
            ustate->dungeon_camera = pose;
            sync_local_camera_pose(get_my_user(), &pose);
        }
        SYNCLOG("VLord test: a Vampire Lord (kind %ld, thing %d) east of the heart, a Lair beyond", model, (int)lord);
        return;
    }
    struct Thing *l = thing_get(lord);
    if (!thing_exists(l) || !thing_is_creature(l))
    {
        if (lord != 0)
            SYNCLOG("VLord test: turn %ld: the Vampire Lord is gone", t);
        lord = 0;
        at = -1;
        return;
    }
    if (bats == 2)
    {
        world_vlordtest_rebirth(l, t, screen, &bats_start);
        return;
    }
    if (bats)
    {
        world_vlordtest_bats(l, t, screen, &bats_start);
        return;
    }
    if (screen)
    {
        /* the view stays on him (the world's arrival view would take it back to the heart), the mouse out of the way */
        struct UserState *ustate = get_user_state(get_my_user());
        if (ustate != NULL)
        {
            struct DungeonCamera pose = ustate->dungeon_camera;
            if ((pose.x != l->mappos.x.val) || (pose.y != l->mappos.y.val))
            {
                pose.x = l->mappos.x.val;
                pose.y = l->mappos.y.val;
                ustate->dungeon_camera = pose;
                sync_local_camera_pose(get_my_user(), &pose);
            }
        }
        lbDisplay.MMouseX = lbDisplay.MouseX = 3;
        lbDisplay.MMouseY = lbDisplay.MouseY = (long)lbDisplay.PhysicalScreenHeight - 3;
    }
    char fname[64];
    const char *shot = NULL;
    if (t == 50)
        shot = "1_unarmed";
    if (t == 60)
    {
        /* four slabs off, so that the sword forms while he walks at it */
        struct Coord3d pos = l->mappos;
        pos.x.val += 4 * COORD_PER_SLB;
        struct Thing *k = create_creature(&pos, (ThingModel)get_id(creature_desc, "KNIGHT"), PLAYER_GOOD);
        if (thing_exists(k))
        {
            init_creature_level(k, 2);
            knight = k->index;
        }
        SYNCLOG("VLord test: turn %ld: %s", t, thing_exists(k) ? "a Knight comes" : "no Knight");
    }
    const int phase = creature_weapon_phase(l);
    if (phase != last_phase)
    {
        static const char *const names[] = {"none", "away", "drawing", "out", "sheathing"};
        SYNCLOG("VLord test: turn %ld: weapon %s (state %d, sprite %d)", t, names[(phase >= 0 && phase <= 4) ? phase : 0],
            (int)l->active_state, (int)l->anim_sprite);
        last_phase = phase;
        phase_at = t;
        if (phase == WpnPh_Out)
            fought = 1;
    }
    const long pt = t - phase_at;
    static char change_shot[32];
    {
        struct CreatureControl *lc = creature_control_get_from_thing(l);
        if (lc->combat_flags != 0)
            fight_last = t;
        /* 40 turns after the fight he is sent walking (three slabs or more), so that the sword fades as he walks */
        if (fought && (hurt == 0) && (phase == WpnPh_Out) && (fight_last >= 0) && (t - fight_last == 40))
        {
            struct Coord3d to = home;
            to.x.val += (l->mappos.x.val > home.x.val + 2 * COORD_PER_SLB) ? -COORD_PER_SLB : 5 * COORD_PER_SLB;
            const TbBool ok = setup_person_move_to_coord(l, &to, NavRtF_Default);
            if (ok)
                l->continue_state = CrSt_CreatureDoingNothing;
            SYNCLOG("VLord test: turn %ld: sent walking %.1f slabs (%s)", t,
                (double)get_2d_distance(&l->mappos, &to) / COORD_PER_SLB, ok ? "on his way" : "no way");
        }
        if ((phase == WpnPh_Drawing) || (phase == WpnPh_Sheathing))
        {
            /* a picture every turn of the change, and what he shows */
            snprintf(change_shot, sizeof(change_shot), "%s_%02ld", (phase == WpnPh_Drawing) ? "2_draw" : "4_sheathe", pt);
            shot = change_shot;
            if ((pt % 3) == 0)
                SYNCLOG("VLord test: turn %ld: %s turn %ld: sprite %d frame %d of %d, moving %d", t,
                    (phase == WpnPh_Drawing) ? "forming" : "fading", pt, (int)l->anim_sprite, (int)l->current_frame,
                    (int)l->max_frames, (int)lc->distance_to_destination);
        }
    }
    if ((phase == WpnPh_Out) && (hurt == 0))
        shot = (pt == 5) ? "3_fight_a" : (pt == 13) ? "3_fight_b" : (pt == 21) ? "3_fight_c" : (pt == 45) ? "3_fight_d" : shot;
    if ((phase == WpnPh_Away) && fought && (hurt == 0))
    {
        if (pt == 12)
            shot = "5_unarmed_again";
        if (pt == 30)
        {
            /* hurt, so that he goes home to sleep */
            struct CreatureControl *lc = creature_control_get_from_thing(l);
            l->health = lc->max_health / 5;
            hurt = 1;
            hurt_at = t;
            SYNCLOG("VLord test: turn %ld: hurt to %ld of %ld health", t, (long)l->health, (long)lc->max_health);
        }
    }
    if (hurt && !slept && (l->active_state == CrSt_CreatureSleep))
    {
        slept = 1;
        sleep_at = t;
        SYNCLOG("VLord test: turn %ld: asleep at %d,%d (sprite %d)", t, (int)l->mappos.x.stl.num, (int)l->mappos.y.stl.num,
            (int)l->anim_sprite);
        struct UserState *ustate = screen ? get_user_state(get_my_user()) : NULL;
        if (ustate != NULL)
        {
            struct DungeonCamera pose = ustate->dungeon_camera;
            pose.x = l->mappos.x.val;
            pose.y = l->mappos.y.val;
            ustate->dungeon_camera = pose;
            sync_local_camera_pose(get_my_user(), &pose);
        }
    }
    if (hurt && !slept && (((t - hurt_at) % 100) == 99))
        SYNCLOG("VLord test: turn %ld: not asleep yet (state %d, health %ld)", t, (int)l->active_state, (long)l->health);
    if (slept && (t - sleep_at == 20))
        shot = "6_sleep_a";
    if (slept && (t - sleep_at == 50))
    {
        shot = "6_sleep_b";
        SYNCLOG("VLord test: done at turn %ld", t);
    }
    if ((shot != NULL) && screen)
    {
        snprintf(fname, sizeof(fname), "scrshots/vlord_%s.png", shot);
        take_screenshot(fname);
        SYNCLOG("VLord test: turn %ld: picture %s", t, shot);
    }
    (void)knight;
}

/** Test hook KFX_WORLD_HANDPICK="T,KIND[,LEVEL]" (local, single player, with KFX_WORLD_SHOTS for a picture): at T a
 *  creature of that kind and level, an Orc of level 5 and a Fly of level 3 are put in player 0's Hand, and the mouse is kept in the middle of the screen
 *  (2026-11-18: a picked-up Troll drawn huge). */
static void world_handpick_hook(void)
{
    static long at = -2;
    static char kind[32];
    if (at == -2)
    {
        const char *v = getenv("KFX_WORLD_HANDPICK");
        at = (v != NULL) ? atol(v) : -1;
        const char *c = (v != NULL) ? strchr(v, ',') : NULL;
        snprintf(kind, sizeof(kind), "%s", (c != NULL) ? c + 1 : "TROLL");
    }
    if ((at < 0) || ((long)game.play_gameturn < at))
        return;
    lbDisplay.MMouseX = lbDisplay.MouseX = (long)lbDisplay.PhysicalScreenWidth / 2;
    lbDisplay.MMouseY = lbDisplay.MouseY = (long)lbDisplay.PhysicalScreenHeight / 2;
    if ((long)game.play_gameturn != at)
        return;
    struct Thing *heart = find_players_dungeon_heart(PLAYER0);
    if (!thing_exists(heart))
        return;
    struct Coord3d pos = heart->mappos;
    pos.x.val += 3 * COORD_PER_STL;
    if (!thing_exists(thing_get(get_user_state(get_my_user())->hand_thing_idx)))
        create_power_hand(get_my_user()); /* (made the first time the hand is used: a test never moved it) */
    /* the Hand is drawn from the user's predicted state: it has the hand too */
    ((struct UserState *)get_user_state_prediction(get_my_user()))->hand_thing_idx = get_user_state(get_my_user())->hand_thing_idx;
    /* "T,KIND,LEVEL": that one at that level, then an Orc of level 5 and a Fly of level 3 (the Hand shows the last
       one large); "T,KIND,LEVEL,alone": that one only (2026-12-14: where the Hand holds the Vampire Lord) */
    const char *lv = strchr(kind, ',');
    const int level = (lv != NULL) ? max(1, atoi(lv + 1)) : 1;
    const int count = ((lv != NULL) && (strstr(lv + 1, "alone") != NULL)) ? 1 : 3;
    if (lv != NULL)
        *(char *)lv = 0;
    const char *const kinds[3] = {kind, "ORC", "FLY"};
    const int levels[3] = {level, 5, 3};
    for (int k = 0; k < count; k++)
    {
        struct Thing *c = create_creature(&pos, (ThingModel)get_id(creature_desc, kinds[k]), PLAYER0);
        if (!thing_exists(c))
            continue;
        init_creature_level(c, (CrtrExpLevel)(levels[k] - 1));
        SYNCLOG("Hand test: a %s of level %d in the Hand: %d", kinds[k], levels[k], (int)place_thing_in_power_hand(c, PLAYER0));
    }
}

static void world_mapdrag_hook(void)
{
    static long at = -2;
    if (at == -2)
    {
        const char *v = getenv("KFX_WORLD_MAPDRAG");
        at = (v != NULL) ? atol(v) : -1;
    }
    if (at < 0)
        return;
    const long now = (long)game.play_gameturn;
    if (now == at - 60)
        zoom_to_parchment_map();
    if ((now < at) || (now > at + 60))
        return;
    struct TbRect area;
    get_parchment_map_area_rect(&area);
    const long cx = (area.left + area.right) / 2, cy = (area.top + area.bottom) / 2;
    if ((now == at) || (now == at + 12) || (now == at + 29) || (now == at + 60))
    {
        MapSlabCoord vx = 0, vy = 0;
        const TbBool open = (get_local_view_type() == PVT_MapScreen);
        if (open)
            world_parchment_view_origin(&vx, &vy);
        SYNCLOG("World map drag: turn %ld, map %s, view origin (%ld,%ld), one slab is %ld pixels", now,
            open ? "open" : "closed", (long)vx, (long)vy, get_parchment_map_area_rect(&area));
    }
    if ((now == at) || (now == at + 30))
    {
        lbDisplay.MMouseX = cx;
        lbDisplay.MMouseY = cy;
        lbDisplay.MouseX = cx;
        lbDisplay.MouseY = cy;
        lbDisplay.LeftButton = 1;
        lbDisplay.MLeftButton = 1;
    }
    else if (now <= at + 10)
    {
        lbDisplay.MMouseX = cx + 8 * (now - at);
        lbDisplay.MMouseY = cy + 5 * (now - at);
        lbDisplay.MLeftButton = 1;
    }
    else if ((now == at + 11) || (now == at + 31))
        lbDisplay.MLeftButton = 0;
}

static TbBool test_mouse_in_window = false;

TbBool world_test_mouse_in_window(void)
{
    return test_mouse_in_window;
}

/** Test hook KFX_WORLD_MAPEDGE=T (local only): at T-60 the full-screen map opens; from T the game's mouse sits at
 *  the right edge for 20 turns, then at the top left corner for 20 turns, then in the middle. The view origin is
 *  logged at each step: the right edge must scroll right, the corner left and up, the middle not at all. */
static void world_mapedge_hook(void)
{
    static long at = -2;
    if (at == -2)
    {
        const char *v = getenv("KFX_WORLD_MAPEDGE");
        at = (v != NULL) ? atol(v) : -1;
    }
    if (at < 0)
        return;
    const long now = (long)game.play_gameturn;
    if (now == at - 60)
        zoom_to_parchment_map();
    if ((now < at) || (now > at + 60))
        return;
    if ((now == at) || (now == at + 20) || (now == at + 40) || (now == at + 41) || (now == at + 60))
    {
        MapSlabCoord vx = 0, vy = 0;
        const TbBool open = (get_local_view_type() == PVT_MapScreen);
        if (open)
            world_parchment_view_origin(&vx, &vy);
        SYNCLOG("World map edge: turn %ld, map %s, view origin (%ld,%ld)", now, open ? "open" : "closed", (long)vx, (long)vy);
    }
    long mx, my;
    if (now < at + 20)
    {
        mx = (MyScreenWidth - 1) / pixel_size; /* the right edge */
        my = (MyScreenHeight / 2) / pixel_size;
    }
    else if (now < at + 40)
    {
        mx = 0; /* the top left corner */
        my = 0;
    }
    else
    {
        mx = (MyScreenWidth / 2) / pixel_size; /* the middle */
        my = (MyScreenHeight / 2) / pixel_size;
    }
    lbDisplay.MMouseX = mx;
    lbDisplay.MMouseY = my;
    lbDisplay.MouseX = mx;
    lbDisplay.MouseY = my;
    test_mouse_in_window = (now < at + 60);
}

/** Test hook KFX_WORLD_MAPZOOM=T (local only): at T-120 two fights start (three of the player's trolls against
 *  three archers at the heart, and again by the player's creature furthest from it); at T-60 the full-screen map
 *  opens. Then it zooms in two levels, goes to the next battle with ']' three times (round and round) and back with
 *  '[', zooms out all the way, jumps home with the heart key and zooms in all the way. Each step is logged (the
 *  zoom, the view, the battles, the draw time) and saved as scrshots/mapzoom_t<turn>.png just before the next. */
static void mapzoom_fight(const struct Coord3d *where)
{
    const ThingModel mine = (ThingModel)get_id(creature_desc, "TROLL");
    const ThingModel hero = (ThingModel)get_id(creature_desc, "ARCHER");
    for (int i = 0; i < 3; i++)
    {
        struct Coord3d pos = *where;
        pos.x.val += (i - 1) * COORD_PER_STL;
        pos.z.val = 0;
        create_creature(&pos, mine, my_player_number);
        pos.y.val += 2 * COORD_PER_STL;
        create_creature(&pos, hero, PLAYER_GOOD);
    }
}

/* Offline art test. Use real instances, death and corpse processing. */
static void world_wolf_test(void)
{
    static ThingIndex index;
    static struct Coord3d home;
    static long start = -2;
    if (start == -2)
    {
        const char *v = getenv("KFX_WOLF_TEST");
        start = v ? atol(v) : -1;
    }
    const long t = (long)game.play_gameturn - start;
    if (start < 0 || t < 0 || t > 125 || netstate_is_client() || network_is_active()) /* mp: test */
        return;
    const long kind = get_id(creature_desc, "ABYSS_WOLF");
    if (kind <= 0)
        return;
    if (t == 0)
    {
        const struct Thing *heart = find_players_dungeon_heart(my_player_number);
        if (!thing_exists(heart))
            return;
        home = heart->mappos;
        home.x.val -= 4 * COORD_PER_STL;
        home.y.val -= COORD_PER_STL;
        home.z.val = get_floor_height_at(&home);
        struct Thing *wolf = create_creature(&home, (ThingModel)kind, my_player_number);
        if (!thing_exists(wolf))
            return;
        index = wolf->index;
        set_creature_level(wolf, 3);
        home = wolf->mappos;
    }
    struct Thing *w = thing_get(index);
    if (!thing_exists(w) || w->model != kind)
        return;
    if (t >= 18 && t <= 54 && w->class_id == TCls_Creature)
    {
        move_thing_in_map(w, &home);
        reset_interpolation_of_thing(w);
        w->move_angle_xy = ANGLE_EAST;
        if (t == 20 || t == 35)
            set_creature_instance(w, t == 20 ? CrInst_SWING_WEAPON_FIST : CrInst_SPEED, 0, 0);
        if (t == 54)
        {
            w = kill_creature(w, INVALID_THING, -1, CrDed_NoUnconscious | CrDed_NoRebirth);
            if (!thing_exists(w))
                return;
            index = w->index;
        }
    }
    const char *pose = w->anim_sprite == get_creature_anim(w, CGI_Ambulate) ? "run" :
        w->anim_sprite == get_creature_anim(w, CGI_Attack) ? "bite" :
        w->anim_sprite == get_creature_anim(w, CGI_CastSpell) ? "howl" :
        w->anim_sprite == get_creature_anim(w, CGI_Scream) ? "squirm" :
        w->anim_sprite == get_creature_anim(w, CGI_DropDead) ? "fall" : "other";
    SYNCLOG("Wolf test %ld %s frame %d", t, pose, (int)w->current_frame);
}

/** Test hook KFX_WORLD_FIGHTTEST=T (the machine that plays the world: single player, or a server through
 *  KFX_BUILTIN_SERVER_ENV): at turn T, three subtiles east of every human keeper's heart, three of its Trolls, and two
 *  subtiles south of them two Zombies (the zombie mod's; Archers when the kind is not loaded) and two Archers of the
 *  heroes (the wild packs' owner): a fight for the combat box (2026-12-08; KFX_WORLD_SIDETEST=b opens it). */
static void world_fighttest_hook(void)
{
    static long at = -2;
    if (at == -2)
    {
        const char *v = getenv("KFX_WORLD_FIGHTTEST");
        at = (v != NULL) ? atol(v) : -1;
    }
    if ((at < 0) || ((long)game.play_gameturn != at) || netstate_is_client()) /* mp: test */
        return;
    const ThingModel troll = (ThingModel)get_id(creature_desc, "TROLL");
    const long zid = get_id(creature_desc, "ZOMBIE");
    const ThingModel archer = (ThingModel)get_id(creature_desc, "ARCHER");
    const ThingModel zombie = (zid > 0) ? (ThingModel)zid : archer;
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
    {
        if (!world_player_is_human(p))
            continue;
        const struct Thing *heartng = find_players_dungeon_heart(p);
        if (!thing_exists(heartng))
            continue;
        for (int i = 0; i < 3; i++)
        {
            struct Coord3d pos = heartng->mappos;
            pos.x.val += (3 + i - 1) * COORD_PER_STL;
            pos.z.val = 0;
            create_creature(&pos, troll, p);
            if (i < 2)
            {
                pos.y.val += 2 * COORD_PER_STL;
                create_creature(&pos, zombie, PLAYER_GOOD);
                pos.x.val += COORD_PER_STL / 2;
                create_creature(&pos, archer, PLAYER_GOOD);
            }
        }
        SYNCLOG("World fight test: keeper %d: three Trolls against two %s and two Archers by its heart (%d,%d)", (int)p,
            (zid > 0) ? "Zombies" : "Archers (no Zombie kind)", (int)heartng->mappos.x.stl.num,
            (int)heartng->mappos.y.stl.num);
    }
}

static void world_mapzoom_hook(void)
{
    static long at = -2;
    if (at == -2)
    {
        const char *v = getenv("KFX_WORLD_MAPZOOM");
        at = (v != NULL) ? atol(v) : -1;
    }
    if (at < 0)
        return;
    const long now = (long)game.play_gameturn;
    if (now == at - 120)
    {
        const struct Thing *heartng = find_players_dungeon_heart(my_player_number);
        if (!thing_exists(heartng))
        {
            SYNCLOG("World map zoom: no heart");
            return;
        }
        struct Coord3d pos = heartng->mappos;
        pos.x.val += 3 * COORD_PER_STL;
        mapzoom_fight(&pos);
        /* the player's creature furthest from the heart */
        const struct Thing *far_thing = NULL;
        long far_dist = 0;
        const struct StructureList *slist = get_list_for_thing_class(TCls_Creature);
        for (long i = slist->index, k = 0; (i != 0) && (k < THINGS_COUNT); k++)
        {
            const struct Thing *thing = thing_get(i);
            i = thing->next_of_class;
            if (thing->owner != my_player_number)
                continue;
            const long d = labs((long)thing->mappos.x.stl.num - heartng->mappos.x.stl.num) +
                labs((long)thing->mappos.y.stl.num - heartng->mappos.y.stl.num);
            if (d > far_dist)
            {
                far_dist = d;
                far_thing = thing;
            }
        }
        if ((far_thing != NULL) && (far_dist > 30))
        {
            pos = far_thing->mappos;
            mapzoom_fight(&pos);
        }
        SYNCLOG("World map zoom: fights at the heart (%d,%d) and %ld subtiles away", (int)heartng->mappos.x.stl.num,
            (int)heartng->mappos.y.stl.num, (far_dist > 30) ? far_dist : 0L);
        return;
    }
    if (now == at - 60)
        zoom_to_parchment_map();
    if ((now < at) || (now > at + 90))
        return;
    struct TbRect area;
    get_parchment_map_area_rect(&area);
    const long cx = (area.left + area.right) / 2, cy = (area.top + area.bottom) / 2;
    const long t = now - at;
    if ((t % 10) == 9)
    {
        char fname[64];
        snprintf(fname, sizeof(fname), "scrshots/mapzoom_t%03ld.png", t);
        take_screenshot(fname);
        return;
    }
    if ((t % 10) != 0)
        return;
    const char *step = "";
    switch (t)
    {
    case 0: step = "opened"; break;
    case 10: parchment_zoom(1, cx, cy); parchment_zoom(1, cx, cy); step = "zoom in x2"; break;
    case 20: parchment_cycle_battles(1); step = "]"; break;
    case 30: parchment_cycle_battles(1); step = "]"; break;
    case 40: parchment_cycle_battles(1); step = "]"; break;
    case 50: parchment_cycle_battles(-1); step = "["; break;
    case 60: for (int i = 0; i < 12; i++) parchment_zoom(-1, cx, cy); step = "zoom out all the way"; break;
    case 70: world_parchment_home(); step = "heart key"; break;
    case 80: for (int i = 0; i < 12; i++) parchment_zoom(1, cx, cy); step = "zoom in all the way"; break;
    default: step = "end"; break;
    }
    MapSlabCoord vx = 0, vy = 0;
    long ox = 0, oy = 0;
    const TbBool open = (get_local_view_type() == PVT_MapScreen);
    const long block = get_parchment_map_area_rect(&area);
    if (open)
        world_parchment_view(area.right - area.left, area.bottom - area.top, block, &vx, &vy, &ox, &oy);
    SYNCLOG("World map zoom: t+%ld %s: map %s %ldx%ld, %ld pixels per slab, view (%ld,%ld)+(%ld,%ld)px, battles %lu, "
        "draw %ld us", t, step, open ? "open" : "closed", (long)(area.right - area.left), (long)(area.bottom - area.top),
        block, (long)vx, (long)vy, ox, oy, count_active_battles(my_player_number), parchment_draw_micros());
}

/** Test hook KFX_WORLD_LOREMAP=T (local only): at T-30 the full-screen map opens; at T-6 three level-up lore books
 *  (entries 0-2) and a Special box lie in a row three subtiles south of the player's heart (late, before an Imp
 *  carries the box off); from then the game's mouse sits on the row, so the magnifier shows the books' own icon
 *  beside the box's; at T the screen is saved as scrshots/loremap.png and the icons are logged (2026-11-26). */
static void world_loremap_hook(void)
{
    static long at = -2;
    static MapSubtlCoord row_x = 0, row_y = 0;
    static long book_icon = 0, box_icon = 0;
    if (at == -2)
    {
        const char *v = getenv("KFX_WORLD_LOREMAP");
        at = (v != NULL) ? atol(v) : -1;
    }
    if ((at < 60) || netstate_is_client()) /* mp: test */
        return;
    const long now = (long)game.play_gameturn;
    if (now == at - 6)
    {
        const struct Thing *heartng = find_players_dungeon_heart(my_player_number);
        const ThingModel lore = (ThingModel)get_id(object_desc, "LORE_BOOK");
        const ThingModel box = (ThingModel)get_id(object_desc, "SPECBOX_MKSAFE");
        if (!thing_exists(heartng) || (lore <= 0) || (box <= 0))
        {
            SYNCLOG("World lore map: no heart, LORE_BOOK or SPECBOX_MKSAFE");
            return;
        }
        row_x = heartng->mappos.x.stl.num;
        row_y = heartng->mappos.y.stl.num + 3;
        for (int i = 0; i < 4; i++)
        {
            struct Coord3d pos = {0};
            pos.x.val = subtile_coord_center(row_x - 3 + 2 * i);
            pos.y.val = subtile_coord_center(row_y);
            struct Thing *thing = create_object(&pos, (i < 3) ? lore : box, my_player_number, -1);
            if (thing_is_invalid(thing))
                continue;
            if (i < 3)
                thing->custom_box.box_kind = (uint8_t)(WORLD_LEVELUP_KIND_FIRST + i);
            const long icon = (world_progress_map_icon(thing) > 0) ? world_progress_map_icon(thing) :
                (long)get_object_model_stats(thing->model)->map_icon;
            if (i == 0)
                book_icon = icon;
            else if (i == 3)
                box_icon = icon;
            SYNCLOG("World lore map: %s at (%d,%d), map icon %ld", (i < 3) ? "level-up lore book" : "Special box",
                (int)(row_x - 3 + 2 * i), (int)row_y, icon);
        }
        return;
    }
    if (now == at - 30)
        zoom_to_parchment_map();
    if ((now < at - 5) || (now > at + 1))
        return;
    test_mouse_in_window = (now <= at);
    if (get_local_view_type() != PVT_MapScreen)
        return;
    struct TbRect area;
    const long block = get_parchment_map_area_rect(&area);
    MapSlabCoord vx = 0, vy = 0;
    long ox = 0, oy = 0;
    world_parchment_view(area.right - area.left, area.bottom - area.top, block, &vx, &vy, &ox, &oy);
    /* the inverse of the magnifier's pmap_point_to_subtile, at the subtile's middle */
    const long sx = area.left - ox + ((long)row_x - STL_PER_SLB * vx) * block / STL_PER_SLB + block / (2 * STL_PER_SLB);
    const long sy = area.top - oy + ((long)row_y - STL_PER_SLB * vy) * block / STL_PER_SLB + block / (2 * STL_PER_SLB);
    lbDisplay.MMouseX = lbDisplay.MouseX = sx / pixel_size;
    lbDisplay.MMouseY = lbDisplay.MouseY = sy / pixel_size;
    if (now == at)
    {
        char fname[] = "scrshots/loremap.png";
        take_screenshot(fname);
        /* (the sprites the magnifier draws: after the player's colour, as draw_gui_panel_sprite_centered looks them up) */
        const struct TbSprite *bs = (book_icon > 0) ?
            get_panel_sprite(get_player_colored_icon_idx((short)book_icon, my_player_number)) : NULL;
        const struct TbSprite *xs = (box_icon > 0) ?
            get_panel_sprite(get_player_colored_icon_idx((short)box_icon, my_player_number)) : NULL;
        SYNCLOG("World lore map: mouse (%ld,%ld) over subtile (%d,%d), %ld pixels per slab; book icon %ld (%dx%d), "
            "box icon %ld (%dx%d), saved %s", sx, sy, (int)row_x, (int)row_y, block, book_icon,
            (bs != NULL) ? (int)bs->SWidth : 0, (bs != NULL) ? (int)bs->SHeight : 0, box_icon,
            (xs != NULL) ? (int)xs->SWidth : 0, (xs != NULL) ? (int)xs->SHeight : 0, fname);
    }
}

/** Test hook KFX_WORLD_ASSIST (network tests). */
static void world_assist_hook(void)
{
    {
        /* test hook (network tests): KFX_WORLD_ASSIST="kind@turn" hands the local player's seat to the in-game
           assistant at that turn, through packets like the panel button, so the seat plays by itself and stays
           human (simulated players; the host must allow the assistant) */
        static int assist_kind = -1;
        static long assist_turn = 0;
        if (assist_kind < 0)
        {
            const char *v = getenv("KFX_WORLD_ASSIST");
            assist_kind = 0;
            if ((v != NULL) && (strchr(v, '@') != NULL))
            {
                assist_kind = atoi(v);
                assist_turn = atol(strchr(v, '@') + 1);
            }
        }
        /* once each, at the first turn seen at or after its time (a thin client may skip turns while catching up) */
        static GameTurn kind_sent = 0, toggle_sent = 0;
        if (game.play_gameturn < kind_sent)
            kind_sent = toggle_sent = 0; /* a new level */
        if ((assist_kind > 0) && (kind_sent == 0) && (game.play_gameturn >= (GameTurn)assist_turn))
        {
            kind_sent = game.play_gameturn;
            set_players_packet_action(get_my_player(), PckA_SetComputerKind, assist_kind, 0, 0, 0);
        }
        else if ((assist_kind > 0) && (kind_sent != 0) && (toggle_sent == 0) && (game.play_gameturn >= kind_sent + 4))
        {
            toggle_sent = game.play_gameturn;
            set_players_packet_action(get_my_player(), PckA_ToggleComputer, 0, 0, 0, 0);
            SYNCLOG("World assist: player %d asks for the computer assistant (kind %d)", (int)my_player_number, assist_kind);
        }
        {
            /* (KFX_WORLD_ASSIST2="kind@turn": the assistant's mode changes at that turn, as its panel's buttons do; the
               AI harness's Move Only runs on a dungeon another mode built, 2026-12-01) */
            static int kind2 = -1;
            static long turn2 = 0;
            static GameTurn sent2 = 0;
            if (kind2 < 0)
            {
                const char *v2 = getenv("KFX_WORLD_ASSIST2");
                kind2 = 0;
                if ((v2 != NULL) && (strchr(v2, '@') != NULL))
                {
                    kind2 = atoi(v2);
                    turn2 = atol(strchr(v2, '@') + 1);
                }
            }
            if (game.play_gameturn < sent2)
                sent2 = 0;
            if ((kind2 > 0) && (sent2 == 0) && (toggle_sent != 0) && (game.play_gameturn >= (GameTurn)turn2))
            {
                sent2 = game.play_gameturn;
                set_players_packet_action(get_my_player(), PckA_SetComputerKind, kind2, 0, 0, 0);
                SYNCLOG("World assist: player %d changes the assistant to kind %d", (int)my_player_number, kind2);
            }
        }
        if ((assist_kind > 0) && (game.play_gameturn > (GameTurn)assist_turn) && (((game.play_gameturn - assist_turn) % 600) == 100))
        {
            for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
            {
                const struct Dungeon *dungeon = get_players_num_dungeon(p);
                if (!world_player_is_human(p) || dungeon_invalid(dungeon))
                    continue;
                const struct Computer2 *comp = get_computer_player(p);
                SYNCLOG("World assist: player %d computer_enabled %d model %d, %d imps, %d creatures, %ld gold, area %ld",
                    (int)p, (int)dungeon->computer_enabled, computer_player_invalid(comp) ? -1 : (int)comp->model,
                    (int)dungeon->num_active_diggers, (int)dungeon->num_active_creatrs, (long)dungeon->total_money_owned,
                    (long)dungeon->total_area);
            }
        }
    }
}

/** Opening to the network by itself: a dedicated server at once (the host then watches), or the test hook
 *  KFX_WORLD_OPEN=turn at that turn. */
static void world_open_hook(void)
{
    static int open_turn = -1;
    static GameTurn tried_turn = 0;
    if (open_turn < 0)
        open_turn = (getenv("KFX_WORLD_OPEN") != NULL) ? atoi(getenv("KFX_WORLD_OPEN")) : 0;
    if (network_is_active() || (game.play_gameturn < 2) || (tried_turn == game.play_gameturn))
        return;
    if (netstate_dedicated())
    {
        if (tried_turn != 0)
            return; /* it failed once: the log says why */
        tried_turn = game.play_gameturn;
        if (network_open_running_game())
            network_host_become_observer();
        return;
    }
    if (world_menu_open_on_start)
    {
        world_menu_open_on_start = false; /* Host on the Endless Mode menu */
        tried_turn = game.play_gameturn;
        if (!network_open_running_game())
            message_add(MsgType_Blank, 0, world_text("The world couldn't be opened to the network (is port 5556 in use?)"));
        return;
    }
    if ((open_turn > 0) && (game.play_gameturn == (GameTurn)open_turn))
    {
        tried_turn = game.play_gameturn;
        network_open_running_game();
    }
}

/******************************************************************************/
/* engine_render.h's (its globals clash with names here): where a thing is drawn between turns */
struct ThingInterpolateResult
{
    struct Coord3d mappos;
    int32_t floor_height;
};
struct ThingInterpolateResult interpolate_thing(struct Thing *thing);

/* Test hook KFX_WORLD_CLIENTTEST="E300,D500,I600,Q1100" (thin clients, through the real input paths) */
static struct {
    TbBool read;
    int pan_turn, dig_turn, quit_turn, info_turn, possess_turn, walk_turn, walk_after;
    int chat_turn[4], nchat;
    ThingIndex possessed;
    long eye_max;
    TbBool dig_on, dig_found;
    int dig_phase;
    unsigned long dig_seq;
    MapSlabCoord dig_sx, dig_sy;
    int dig_r;                  /* R<n>: the dig row is n..n+8 slabs from the heart (default 4) */
    int leave_after, leave_turn, cam_until;
    GameTurn cam_logged;
    int say_turn, say_phase, say_shown; /* S<turn>: a chat line typed through the real keys */
    int cam_first;              /* K<n>: the camera logged each turn from the level's start to turn n */
    int zoom_turn;              /* Z<turn>: a zoom to a place near the heart (as a click on an event or a room list) */
    TbBool zoom_sent;
    int map_turn, map_phase;    /* M<turn>: the map opened, and closed 40 turns later (as the map key) */
    TbClockMSec say_t0;
    long walk_yaw;              /* the walk's heading, away from the heart (-1: not chosen yet) */
} ct = {0};
#define CT_DIG_SLABS 3
#define CT_SAY_TEXT "parity chat line"

static void client_test_read(void)
{
    if (ct.read)
        return;
    ct.read = true;
    ct.pan_turn = ct.dig_turn = ct.quit_turn = ct.info_turn = ct.possess_turn = ct.walk_turn = ct.walk_after = -1;
    ct.leave_after = ct.leave_turn = ct.cam_until = ct.say_turn = -1;
    ct.walk_yaw = -1;
    ct.zoom_turn = -1;
    ct.map_turn = -1;
    const char *spec = getenv("KFX_WORLD_CLIENTTEST");
    for (const char *p = spec; (p != NULL) && (*p != '\0');)
    {
        const int t = atoi(p + 1);
        if (*p == 'E') ct.pan_turn = t;
        if (*p == 'D') ct.dig_turn = t;
        if (*p == 'Q') ct.quit_turn = t;
        if (*p == 'I') ct.info_turn = t;
        if (*p == 'C') ct.possess_turn = t;
        if (*p == 'W') ct.walk_turn = t;
        if (*p == 'w') ct.walk_after = t; /* (the walk starts that many turns after the possession has begun) */
        if (*p == 'R') ct.dig_r = t;
        if (*p == 'L') ct.leave_after = t; /* (the possession is left that many turns after it has begun) */
        if ((*p == 'T') && (ct.nchat < 4)) ct.chat_turn[ct.nchat++] = t;
        if (*p == 'S') ct.say_turn = t;
        if (*p == 'K') ct.cam_first = t;
        if (*p == 'Z') ct.zoom_turn = t;
        if (*p == 'M') ct.map_turn = t;
        p = strchr(p, ',');
        if (p != NULL) p++;
    }
}

/** Earth slabs in a row of CT_DIG_SLABS, 4-12 slabs from this player's heart (R<n>: n to n+8). */
static TbBool client_test_find_dig(void)
{
    struct Dungeon *dungeon = get_players_num_dungeon(my_player_number);
    struct Thing *heart = thing_get(dungeon->dnheart_idx);
    if (!thing_exists(heart))
        return false;
    const MapSlabCoord hx = subtile_slab(heart->mappos.x.stl.num), hy = subtile_slab(heart->mappos.y.stl.num);
    const int r0 = (ct.dig_r > 0) ? ct.dig_r : 4;
    for (int r = r0; r <= r0 + 8; r++)
        for (int dy = -r; dy <= r; dy++)
            for (int dx = -r; dx <= r; dx++)
            {
                if ((abs(dx) != r) && (abs(dy) != r))
                    continue;
                TbBool row = true;
                for (int k = 0; (k < CT_DIG_SLABS) && row; k++)
                {
                    const MapSlabCoord x = hx + dx + k, y = hy + dy;
                    if (slab_coords_invalid(x, y) || (get_slabmap_block(x, y)->kind != SlbT_EARTH))
                        row = false;
                }
                if (row)
                {
                    ct.dig_sx = hx + dx;
                    ct.dig_sy = hy + dy;
                    return true;
                }
            }
    return false;
}

/** S<turn>: a chat line typed as a player does, through the real keys (Enter opens the line, Enter sends it), in single
 *  player and on a thin client; where and when it is shown is logged by world_client_test_chat_shown (the parity suite
 *  tools/test-suite/run_parity.ps1, 2026-12-06). */
/* KFX_WORLD_CLIENTSAY="line|line|...": the lines S<turn> types, one after another (default CT_SAY_TEXT) */
static char ct_say_lines[8][PLAYER_MP_MESSAGE_LEN];
static int ct_say_count = -1, ct_say_at;

static const char *client_test_say_text(void)
{
    if (ct_say_count < 0)
    {
        ct_say_count = 0;
        const char *env = getenv("KFX_WORLD_CLIENTSAY");
        while ((env != NULL) && (*env != '\0') && (ct_say_count < 8))
        {
            const char *bar = strchr(env, '|');
            const size_t n = (bar != NULL) ? (size_t)(bar - env) : strlen(env);
            snprintf(ct_say_lines[ct_say_count], sizeof(ct_say_lines[0]), "%.*s", (int)n, env);
            ct_say_count++;
            env = (bar != NULL) ? bar + 1 : env + n;
        }
    }
    return (ct_say_count > 0) ? ct_say_lines[min(ct_say_at, ct_say_count - 1)] : CT_SAY_TEXT;
}

static void client_test_say(void)
{
    const TbClockMSec now = LbTimerClock();
    if (ct.say_phase == 0)
    {
        lbKeyOn[KC_RETURN] = 1;
        ct.say_t0 = now;
        ct.say_phase = 1;
        SYNCLOG("Client test: Enter pressed (the chat line opens)");
    } else if (ct.say_phase == 1)
    {
        if ((get_local_user_state()->init_flags & UsrIF_NewMPMessage) == 0)
        {
            if (now - ct.say_t0 > 3000)
            {
                SYNCLOG("Client test: the chat line did not open in 3 s");
                ct.say_phase = 3;
            }
            return;
        }
        snprintf(local_state.mp_message_text, PLAYER_MP_MESSAGE_LEN, "%s", client_test_say_text());
        lbKeyOn[KC_RETURN] = 1;
        ct.say_t0 = now;
        ct.say_phase = 2;
        SYNCLOG("Client test: chat line typed, Enter pressed: \"%s\"", client_test_say_text());
    } else if (now - ct.say_t0 > 5000)
    {
        SYNCLOG("Client test: chat line shown %d times in 5 s", ct.say_shown);
        ct.say_phase = 3;
        if (ct_say_at + 1 < ct_say_count)
        {
            ct_say_at++; /* (the next line) */
            ct.say_phase = 0;
            ct.say_shown = 0;
        }
    }
}

/** Test switch KFX_WORLD_CLIENTSAY: a server notice this game shows (the answers of the typed commands) is logged. */
void world_client_test_notice(const char *text)
{
    if (getenv("KFX_WORLD_CLIENTSAY") != NULL)
        SYNCLOG("Client test: the server's notice: \"%s\"", text);
}

void world_client_test_chat_shown(const char *text, TbBool chat_box)
{
    if ((ct.say_phase != 2) || (strcmp(text, client_test_say_text()) != 0))
        return;
    ct.say_shown++;
    SYNCLOG("Client test: chat line shown in the %s %ld ms after Enter", chat_box ? "chat box" : "message line",
        (long)(LbTimerClock() - ct.say_t0));
}

/** The walk's heading (w<n>), for the first-person look, from the Possession to the walk's end; -1 for none. Away from
 *  this player's heart, chosen once: single player and a joined game then walk the same ground (2026-12-06, the parity
 *  suite: the walk went wherever the imp happened to face, and one walked up onto the heart's middle). */
long world_client_test_look_yaw(void)
{
    client_test_read();
    if ((ct.walk_after < 0) || (ct.possessed == 0) || (get_user_view_type(get_my_user()) != PVT_CreatureContrl)
     || ((ct.walk_turn >= 0) && (game.play_gameturn >= (GameTurn)ct.walk_turn + 320)))
        return -1;
    if (ct.walk_yaw < 0)
    {
        const struct Thing *crtng = thing_get(ct.possessed);
        const struct Thing *heart = get_player_soul_container(my_player_number);
        if (!thing_is_creature(crtng) || !thing_exists(heart))
            return -1;
        ct.walk_yaw = get_angle_xy_to(&heart->mappos, &crtng->mappos) & ANGLE_MASK;
        SYNCLOG("Client test: walking away from the heart, heading %ld", ct.walk_yaw);
    }
    return ct.walk_yaw;
}

/** Each frame, after input(): the dig drag's mouse, the possession and the walk, in the local packet. */
void world_client_test_input(void)
{
    client_test_read();
    const GameTurn turn = game.play_gameturn;
    if ((ct.say_turn >= 0) && (turn >= (GameTurn)ct.say_turn) && (ct.say_phase < 3))
        client_test_say();
    for (int i = 0; i < ct.nchat; i++)
    {
        if ((ct.chat_turn[i] < 0) || (turn < (GameTurn)ct.chat_turn[i]))
            continue;
        ct.chat_turn[i] = -1;
        char msg[64];
        snprintf(msg, sizeof(msg), "hello %d from %s", i + 1, netstate.users[netstate.my_id].name);
        send_network_chat_message_at(netstate.my_id, msg, -1, -1);
        SYNCLOG("Client test: chat \"%s\"", msg);
    }
    if ((ct.possessed != 0) && (get_user_view_type(get_my_user()) == PVT_CreatureContrl))
    {
        /* as the last frame drew them: the eye and the creature, both between their turns */
        struct Thing *crtng = thing_get(get_local_user_state()->controlled_thing_idx);
        const struct Camera *eye = get_local_active_camera();
        if (thing_exists(crtng) && (eye != NULL))
        {
            const struct ThingInterpolateResult drawn = interpolate_thing(crtng);
            const double dx = (double)eye->mappos.x.val - (double)drawn.mappos.x.val;
            const double dy = (double)eye->mappos.y.val - (double)drawn.mappos.y.val;
            const long d = (long)sqrt(dx * dx + dy * dy);
            if (d > ct.eye_max)
                ct.eye_max = d;
        }
    }
    if ((ct.possess_turn >= 0) && (turn >= (GameTurn)ct.possess_turn) && (ct.possessed == 0))
    {
        /* one of this player's creatures (its first imp) */
        struct Dungeon *dungeon = get_players_num_dungeon(my_player_number);
        struct Thing *crtng = thing_get(dungeon->digger_list_start);
        if (thing_is_creature(crtng))
        {
            ct.possessed = crtng->index;
            set_packet_power_on_thing(get_local_packet(), PwrK_POSSESS, crtng->index);
            SYNCLOG("Client test: possessing creature %d", (int)crtng->index);
        }
    }
    if ((ct.leave_after >= 0) && (ct.leave_turn < 0) && (ct.possessed != 0) && (get_user_view_type(get_my_user()) == PVT_CreatureContrl))
    {
        ct.leave_turn = (int)turn + ct.leave_after;
        SYNCLOG("Client test: leaving at turn %d", ct.leave_turn);
    }
    if ((ct.leave_turn >= 0) && (turn >= (GameTurn)ct.leave_turn) && (ct.cam_until < 0))
    {
        set_players_packet_action(get_my_player(), PckA_DirectCtrlExit, get_local_user_state()->controlled_thing_idx, 0, 0, 0);
        ct.cam_until = (int)turn + 40;
        SYNCLOG("Client test: leaving creature %d", (int)get_local_user_state()->controlled_thing_idx);
    }
    if ((ct.zoom_turn >= 0) && (turn >= (GameTurn)ct.zoom_turn) && !ct.zoom_sent)
    {
        /* through the packet a click on an event or a room in a list sends: the camera goes there (PI_ZoomToPos) */
        const struct Thing *heart = get_player_soul_container(my_player_number);
        if (thing_exists(heart))
        {
            const MapCoord x = heart->mappos.x.val + subtile_coord(15, 0);
            const MapCoord y = heart->mappos.y.val + subtile_coord(9, 0);
            set_players_packet_action(get_my_player(), PckA_ZoomToPosition, x, y, 0, 0);
            SYNCLOG("Client test: zooming to %d,%d", (int)x, (int)y);
        }
        ct.zoom_sent = true;
    }
    if ((ct.map_turn >= 0) && (ct.map_phase < 2) && (turn >= (GameTurn)ct.map_turn + 40 * ct.map_phase))
    {
        /* as the map key: the packet, and this machine's view at once (update_local_view_prediction, which input()
           has already run for this frame's packet) */
        if (ct.map_phase == 0)
            zoom_to_parchment_map();
        else
            zoom_from_parchment_map();
        update_local_view_prediction(get_local_packet());
        SYNCLOG("Client test: map %s", (ct.map_phase == 0) ? "opened" : "closed");
        ct.map_phase++;
    }
    const TbBool cam_possession = (ct.leave_after >= 0) && (ct.possess_turn >= 0) && (turn + 2 >= (GameTurn)ct.possess_turn) &&
        ((ct.cam_until < 0) || (turn <= (GameTurn)ct.cam_until));
    const TbBool cam_start = (ct.cam_first > 0) && (turn <= (GameTurn)ct.cam_first);
    const TbBool cam_zoom = (ct.zoom_turn >= 0) && (turn + 2 >= (GameTurn)ct.zoom_turn) && (turn <= (GameTurn)ct.zoom_turn + 60);
    const TbBool cam_map = (ct.map_turn >= 0) && (turn + 2 >= (GameTurn)ct.map_turn) && (turn <= (GameTurn)ct.map_turn + 80);
    if ((cam_possession || cam_start || cam_zoom || cam_map) && (turn != ct.cam_logged))
    {
        /* each turn, the camera as drawn: its zoom (the zoom in and out of a Possession) */
        ct.cam_logged = turn;
        const struct Camera *cam = get_local_active_camera();
        if (cam != NULL)
            /* (eye target: the first-person eye's height for the turn; the drawn height is between two of them, wherever
               in the turn the frame fell) */
        {
            /* (and the creature being taken over or controlled, as this machine has it: the zoom in heads for it) */
            const struct UserState *cus = get_local_user_state();
            const struct Thing *ctng = thing_get((cus->influenced_thing_idx != 0) ? cus->influenced_thing_idx : cus->controlled_thing_idx);
            SYNCLOG("Client test cam: turn %lu view %d inst %d zoom %ld at %d,%d,%d eye target %d zoom target %ld creature %d at %d,%d",
                (unsigned long)turn, (int)get_user_view_type(get_my_user()), (int)get_local_user_state()->instance_num,
                (long)cam->zoom, (int)cam->mappos.x.val, (int)cam->mappos.y.val, (int)cam->mappos.z.val,
                (int)local_state.camera.destination[CamIV_FirstPerson].mappos.z.val,
                (long)local_state.camera.destination[CamIV_Isometric].zoom,
                thing_exists(ctng) ? (int)ctng->index : 0, thing_exists(ctng) ? (int)ctng->mappos.x.val : 0,
                thing_exists(ctng) ? (int)ctng->mappos.y.val : 0);
        }
    }
    if ((ct.walk_after >= 0) && (ct.walk_turn < 0) && (ct.possessed != 0) && (get_user_view_type(get_my_user()) == PVT_CreatureContrl))
    {
        ct.walk_turn = (int)turn + ct.walk_after;
        SYNCLOG("Client test: walking from turn %d", ct.walk_turn);
    }
    if ((ct.walk_turn >= 0) && (turn >= (GameTurn)ct.walk_turn) && (turn < (GameTurn)ct.walk_turn + 320))
    {
        static TbBool walk_measured = false;
        if (!walk_measured)
        {
            possession_move_test_restart(); /* (KFX_POSSESS_MOVETEST's 5 s windows start with the walk) */
            walk_measured = true;
        }
        /* as holding a move key: forward, left, back, right, 40 turns each (one way is open ground) */
        static const unsigned long keys[4] = {PCtr_MoveUp, PCtr_MoveLeft, PCtr_MoveDown, PCtr_MoveRight};
        get_local_packet()->control_flags |= keys[((turn - ct.walk_turn) / 40) % 4];
    }
    if (!ct.dig_on)
        return;
    const struct Packet *last = netstate_client_last_input();
    const unsigned long seq = (last != NULL) ? last->turn : 0;
    if (seq != ct.dig_seq)
    {
        ct.dig_seq = seq;
        ct.dig_phase++;
    }
    if (ct.dig_phase > CT_DIG_SLABS + 1)
    {
        ct.dig_on = false;
        return;
    }
    struct Packet *pckt = get_local_packet();
    const int k = min(max(ct.dig_phase - 1, 0), CT_DIG_SLABS - 1);
    pckt->pos_x = subtile_coord_center(slab_subtile_center(ct.dig_sx + k));
    pckt->pos_y = subtile_coord_center(slab_subtile_center(ct.dig_sy));
    pckt->control_flags &= ~(PCtr_Gui | PCtr_LBtnAnyAction | PCtr_RBtnClick);
    pckt->control_flags |= PCtr_MapCoordsValid;
    pckt->additional_packet_values = (pckt->additional_packet_values & ~PCAdV_ContextMask) | ((CSt_PickAxe << 1) & PCAdV_ContextMask);
    if (ct.dig_phase <= 1)
        pckt->control_flags |= PCtr_LBtnClick | PCtr_LBtnHeld;
    else if (ct.dig_phase <= CT_DIG_SLABS)
        pckt->control_flags |= PCtr_LBtnHeld;
    else
        pckt->control_flags |= PCtr_LBtnRelease;
}

/** Each thin client turn: the camera's push, the dig drag's start, the quit, and the logs. */
static void world_client_test_turn(void)
{
    client_test_read();
    const GameTurn t = game.play_gameturn;
    const struct DungeonCamera *cam = &get_user_state(get_my_user())->dungeon_camera;
    if ((ct.pan_turn >= 0) && ((t == (GameTurn)ct.pan_turn) || (t == (GameTurn)ct.pan_turn + 80)))
        SYNCLOG("Client test: the server has this player's camera at slab (%d,%d)", (int)coord_slab(cam->x), (int)coord_slab(cam->y));
    if ((ct.dig_turn >= 0) && (t >= (GameTurn)ct.dig_turn) && (t <= (GameTurn)ct.dig_turn + 400) && (((t - ct.dig_turn) % 20) == 0))
    {
        const struct Camera *view = get_local_active_camera();
        SYNCLOG("Client test: camera on the server at slab (%d,%d), here at slab (%d,%d)", (int)coord_slab(cam->x), (int)coord_slab(cam->y),
            (view != NULL) ? (int)coord_slab(view->mappos.x.val) : -1, (view != NULL) ? (int)coord_slab(view->mappos.y.val) : -1);
    }
    if ((ct.pan_turn >= 0) && (t >= (GameTurn)ct.pan_turn) && (t < (GameTurn)ct.pan_turn + 40))
        local_state.camera_movement_x = 1.0f; /* as holding the 'move right' key */
    if ((ct.dig_turn >= 0) && (t == (GameTurn)ct.dig_turn))
    {
        ct.dig_found = client_test_find_dig();
        if (ct.dig_found && (ct.dig_r > 0))
        {
            /* the view on the dig row first, as a player looks at what it marks */
            struct UserState *ustate = get_user_state(get_my_user());
            struct DungeonCamera pose = ustate->dungeon_camera;
            pose.x = subtile_coord_center(slab_subtile_center(ct.dig_sx + 1));
            pose.y = subtile_coord_center(slab_subtile_center(ct.dig_sy));
            sync_local_camera_pose(get_my_user(), &pose);
            SYNCLOG("Client test: the view on slab (%d,%d)", (int)ct.dig_sx + 1, (int)ct.dig_sy);
        }
        if (ct.dig_found)
        {
            ct.dig_on = true;
            ct.dig_phase = 0;
            ct.dig_seq = 0;
            SYNCLOG("Client test: dragging a dig mark over slabs (%d..%d,%d)", (int)ct.dig_sx, (int)ct.dig_sx + CT_DIG_SLABS - 1, (int)ct.dig_sy);
        } else
            SYNCLOG("Client test: no earth by the heart to dig");
    }
    if (ct.dig_found && (t >= (GameTurn)ct.dig_turn) && (t <= (GameTurn)ct.dig_turn + 600) && (((t - ct.dig_turn) % 10) == 0))
    {
        int tagged = 0, dug = 0;
        for (int k = 0; k < CT_DIG_SLABS; k++)
        {
            if (find_from_task_list_by_slab(my_player_number, ct.dig_sx + k, ct.dig_sy) != -1)
                tagged++;
            if (get_slabmap_block(ct.dig_sx + k, ct.dig_sy)->kind != SlbT_EARTH)
                dug++;
        }
        SYNCLOG("Client test: dig marks predicted here %d, tagged on the server %d, dug %d", dig_prediction_count(), tagged, dug);
    }
    static int info_tries = 0;
    if ((ct.info_turn >= 0) && (t >= (GameTurn)ct.info_turn) && (info_tries < 10) && !menu_is_active(GMnu_QUERY) && (++info_tries > 0))
        go_to_adjacent_menu_tab(-1); /* the '?' tab: the player list */
    if ((ct.possessed != 0) && ((t % 10) == 0) && (get_user_view_type(get_my_user()) == PVT_CreatureContrl))
    {
        const struct Thing *crtng = thing_get(get_local_user_state()->controlled_thing_idx);
        const long moved = thing_exists(crtng) ? (labs((long)crtng->mappos.x.val - (long)crtng->previous_mappos.x.val)
            + labs((long)crtng->mappos.y.val - (long)crtng->previous_mappos.y.val)) : 0;
        SYNCLOG("Client test: possessed %d, the eye as drawn up to %ld from the creature as drawn; it moved %ld this turn",
            (int)get_local_user_state()->controlled_thing_idx, ct.eye_max, moved);
        ct.eye_max = 0;
    }
    if ((ct.quit_turn >= 0) && (t == (GameTurn)ct.quit_turn))
    {
        SYNCLOG("Client test: Quit");
        set_players_packet_action(get_my_player(), PckA_QuitToMainMenu, 0, 0, 0, 0);
    }
}

/** Test hook KFX_WORLD_TESTHEART="turn,turn,...": at each turn a heroes heart is made beside player 0's heart, hit by
 *  player 0 and destroyed: player 0 gets the XP (player levels). */
static void world_testheart_hook(void)
{
    const char *env = getenv("KFX_WORLD_TESTHEART");
    if (env == NULL)
        return;
    TbBool now = false;
    for (const char *c = env; (c != NULL) && (*c != '\0'); c = strchr(c, ','), c = (c != NULL) ? c + 1 : NULL)
        if ((GameTurn)atol(c) == game.play_gameturn)
            now = true;
    if (!now)
        return;
    struct Dungeon *dungeon = get_players_num_dungeon(PLAYER0);
    struct Thing *heart = dungeon_invalid(dungeon) ? INVALID_THING : thing_get(dungeon->dnheart_idx);
    if (!thing_exists(heart))
        return;
    struct Coord3d pos = heart->mappos;
    pos.x.val += 30 * COORD_PER_STL; /* well away: its fall breaks hearts near it, and the room under it */
    struct Thing *made = create_object(&pos, heart->model, PLAYER_GOOD, -1);
    if (!thing_exists(made))
    {
        SYNCLOG("World test: no heroes heart could be made");
        return;
    }
    world_heart_hit(made, PLAYER0);
    made->health = 0;
    SYNCLOG("World test: heroes heart %d made and hit by player 0", (int)made->index);
}

/** Test hook KFX_WORLD_TESTPORTAL="turn": at that turn the portal nearest player 0's heart becomes player 0's. */
static void world_testportal_hook(void)
{
    const char *env = getenv("KFX_WORLD_TESTPORTAL");
    if ((env == NULL) || ((GameTurn)atol(env) != game.play_gameturn))
        return;
    struct Dungeon *dungeon = get_players_num_dungeon(PLAYER0);
    struct Thing *heart = dungeon_invalid(dungeon) ? INVALID_THING : thing_get(dungeon->dnheart_idx);
    if (!thing_exists(heart))
        return;
    struct Room *best = NULL;
    long best_d = LONG_MAX;
    for (long ri = 1; ri < ROOMS_COUNT; ri++)
    {
        struct Room *room = room_get(ri);
        if (!room_exists(room) || !room_role_matches(room->kind, RoRoF_CrPoolSpawn) || (room->owner == PLAYER0))
            continue;
        const long d = labs((long)room->central_stl_x - heart->mappos.x.stl.num) + labs((long)room->central_stl_y - heart->mappos.y.stl.num);
        if (d < best_d)
        {
            best_d = d;
            best = room;
        }
    }
    if (best == NULL)
    {
        SYNCLOG("World test: no portal to take");
        return;
    }
    SYNCLOG("World test: player 0 takes the portal at subtile (%d,%d), %s", (int)best->central_stl_x, (int)best->central_stl_y,
        wg_biome_name(world_biome_at_subtile(best->central_stl_x, best->central_stl_y)));
    take_over_room(best, PLAYER0);
}

/** Test hook KFX_WORLD_SPAWNTEST="turn": at that turn player 0 takes the two portals nearest its heart (it may own one
 *  already; the ground of the generator's portals near it is loaded at turn-60), the portal its creatures come from is
 *  logged, the first one becomes nobody's, and the choice is logged again (the nearest to the heart); at turn+40 again. */
static void world_spawntest_hook(void)
{
    static long at = -2;
    if (at == -2)
        at = (getenv("KFX_WORLD_SPAWNTEST") != NULL) ? atol(getenv("KFX_WORLD_SPAWNTEST")) : -1;
    if (at < 0)
        return;
    const long t = (long)game.play_gameturn;
    struct Thing *heart = find_players_dungeon_heart(PLAYER0);
    if (!thing_exists(heart))
        return;
    if ((t == at - 60) && (W.gen != NULL))
    {
        /* the ground of the generator's portals near the heart, so that two can be taken */
        const int64_t hx = world_slab_x_of(subtile_slab(heart->mappos.x.stl.num)), hy = world_slab_y_of(subtile_slab(heart->mappos.y.stl.num));
        struct WgStructRef refs[16];
        const int n = wg_structures_in(W.gen, hx - 150, hy - 150, hx + 150, hy + 150, 1u << WgT_Portal, refs, 16);
        for (int i = 0; (i < n) && (i < 16) && (i < 4); i++)
        {
            SYNCLOG("Spawn test: loading the ground of the portal at world slab (%ld,%ld)", (long)refs[i].portal_x, (long)refs[i].portal_y);
            world_load_chunks_landing_world(refs[i].portal_x, refs[i].portal_y);
        }
    }
    if (t == at)
    {
        for (int k = 0; k < 2; k++)
        {
            struct Room *best = NULL;
            long best_d = LONG_MAX;
            for (long ri = 1; ri < ROOMS_COUNT; ri++)
            {
                struct Room *room = room_get(ri);
                if (!room_exists(room) || !room_role_matches(room->kind, RoRoF_CrPoolSpawn) || (room->owner == PLAYER0))
                    continue;
                const long d = labs((long)room->central_stl_x - heart->mappos.x.stl.num) + labs((long)room->central_stl_y - heart->mappos.y.stl.num);
                if (d < best_d)
                {
                    best_d = d;
                    best = room;
                }
            }
            if (best != NULL)
            {
                SYNCLOG("Spawn test: player 0 takes the portal at subtile (%d,%d)", (int)best->central_stl_x, (int)best->central_stl_y);
                take_over_room(best, PLAYER0);
            }
        }
    }
    for (int step = 0; (step < 2) && ((t == at) || (t == at + 40)); step++)
    {
        if ((t == at) && (step == 1))
        {
            const struct SpawnPortal *sp = &spawn_portal[PLAYER0];
            MapSlabCoord ex, ey;
            if ((sp->state == 1) && world_engine_slab(sp->x, sp->y, &ex, &ey))
            {
                struct Room *first = slab_room_get(ex, ey);
                if (room_exists(first))
                {
                    SYNCLOG("Spawn test: the first portal (subtile %d,%d) becomes nobody's", (int)first->central_stl_x, (int)first->central_stl_y);
                    take_over_room(first, game.neutral_player_num);
                }
            }
        }
        int owned = 0;
        for (long ri = 1; ri < ROOMS_COUNT; ri++)
        {
            struct Room *room = room_get(ri);
            if (room_exists(room) && room_role_matches(room->kind, RoRoF_CrPoolSpawn) && (room->owner == PLAYER0))
            {
                owned++;
                SYNCLOG("Spawn test: turn %ld, player 0's portal at subtile (%d,%d), %ld subtiles from the heart", t,
                    (int)room->central_stl_x, (int)room->central_stl_y,
                    labs((long)room->central_stl_x - heart->mappos.x.stl.num) + labs((long)room->central_stl_y - heart->mappos.y.stl.num));
            }
        }
        struct Room *r = world_spawn_portal(PLAYER0);
        SYNCLOG("Spawn test: turn %ld, %d portals; new creatures come from %s (subtile %d,%d), first portal state %d", t, owned,
            room_is_invalid(r) ? "none" : "the portal", room_is_invalid(r) ? -1 : (int)r->central_stl_x,
            room_is_invalid(r) ? -1 : (int)r->central_stl_y, (int)spawn_portal[PLAYER0].state);
    }
}

static struct Thing *test_find_outpost_book(void)
{
    const struct StructureList *slist = get_list_for_thing_class(TCls_Object);
    struct Thing *book = INVALID_THING;
    long guard = 0;
    for (long i = slist->index; (i > 0) && (guard++ <= (long)slist->count);)
    {
        struct Thing *thing = thing_get(i);
        if (thing_is_invalid(thing))
            break;
        i = thing->next_of_class;
        if ((thing->model == world_progress_book_model()) && (thing->custom_box.box_kind >= WORLD_HERO_BOOK_FIRST) &&
            (thing->custom_box.box_kind <= WORLD_OUTPOST_BOOK_KIND))
            book = thing;
    }
    return book;
}

/** Test hook KFX_WORLD_TESTOUTPOST="T": the heroes outpost nearest the start. T: its chunks load (a slab of player 0's
 *  on its way in keeps them, as territory) and the view goes there; T+100: its entrance door breaks; T+200: a creature
 *  of player 0's stands by the heart's portal; T+300: its heart falls to player 0; T+340: the spellbook is clicked
 *  (no Library yet: it teaches the Library), and a second one teaches Training. */
static void world_testoutpost_hook(void)
{
    static long base = -2;
    if (base == -2)
    {
        const char *v = getenv("KFX_WORLD_TESTOUTPOST");
        base = (v != NULL) ? atol(v) : -1;
    }
    if ((base < 0) || (W.gen == NULL))
        return;
    const long t = (long)game.play_gameturn - base;
    if ((t != 0) && (t != 100) && (t != 200) && (t != 300) && (t != 340))
        return;
    struct WgStructRef start;
    wg_start_ref(W.gen, &start);
    int64_t x0, y0, ex, ey, hx, hy, gx, gy;
    int odx, ody;
    if (!world_outpost_nearest(start.heart_x, start.heart_y, &x0, &y0, &ex, &ey, &odx, &ody, &hx, &hy, &gx, &gy))
    {
        SYNCLOG("World test: no outpost near the start");
        return;
    }
    const MapSlabCoord sex = (MapSlabCoord)engine_slab_x(ex), sey = (MapSlabCoord)engine_slab_y(ey);
    if (t == 0)
    {
        const int loaded = world_load_chunks_round((MapSlabCoord)engine_slab_x(x0 + 10), (MapSlabCoord)engine_slab_y(y0 + 10), 1);
        place_slab_type_on_map(SlbT_CLAIMED, slab_subtile_center(sex + 3 * odx), slab_subtile_center(sey + 3 * ody), PLAYER0, 0);
        struct UserState *ustate = get_user_state(get_my_user());
        if (ustate != NULL)
        {
            struct DungeonCamera pose = ustate->dungeon_camera;
            pose.x = subtile_coord_center(slab_subtile_center((MapSlabCoord)engine_slab_x(x0 + 10)));
            pose.y = subtile_coord_center(slab_subtile_center((MapSlabCoord)engine_slab_y(y0 + 10)));
            ustate->dungeon_camera = pose;
            user_camera_jump(get_my_user(), CJmp_Pose); /* (local_screen_turns; the layer split, stage 3) */
        }
        SYNCLOG("World test: %d chunks loaded round the outpost; view on it", loaded);
    } else if (t == 100)
    {
        struct Thing *door = get_door_for_position(slab_subtile_center(sex), slab_subtile_center(sey));
        SYNCLOG("World test: the outpost's entrance door %s", thing_exists(door) ? "breaks" : "is not there");
        if (thing_exists(door))
            destroy_door(door);
    } else if (t == 200)
    {
        struct Coord3d pos;
        pos.x.val = subtile_coord_center(slab_subtile_center((MapSlabCoord)engine_slab_x(gx)));
        pos.y.val = subtile_coord_center(slab_subtile_center((MapSlabCoord)engine_slab_y(gy)));
        pos.z.val = 0;
        struct Thing *crtng = create_creature(&pos, (ThingModel)get_id(creature_desc, "BILE_DEMON"), PLAYER0);
        if (thing_exists(crtng))
            init_creature_level(crtng, 9);
        SYNCLOG("World test: a creature of player 0's by the heart's portal: %s", thing_exists(crtng) ? "yes" : "no");
    } else if (t == 300)
    {
        struct Thing *heart = find_heart_near(slab_subtile_center((MapSlabCoord)engine_slab_x(hx)),
            slab_subtile_center((MapSlabCoord)engine_slab_y(hy)), INVALID_THING);
        SYNCLOG("World test: the outpost's heart %s", thing_exists(heart) ? "falls to player 0" : "is not there");
        if (thing_exists(heart))
        {
            world_heart_hit(heart, PLAYER0);
            heart->health = 0;
        }
    } else if (t == 340)
    {
        struct Thing *book = test_find_outpost_book();
        SYNCLOG("World test: the heroes' spellbook %s", thing_exists(book) ? "is clicked" : "is not there");
        if (thing_exists(book))
            world_progress_activate(book, get_player(PLAYER0));
        struct Thing *heart = get_player_soul_container(PLAYER0);
        if (thing_exists(heart))
        {
            world_progress_drop_outpost_book(heart->mappos.x.stl.num + 3, heart->mappos.y.stl.num + 3);
            book = test_find_outpost_book();
            SYNCLOG("World test: a second heroes' spellbook %s", thing_exists(book) ? "is clicked" : "is not there");
            if (thing_exists(book))
                world_progress_activate(book, get_player(PLAYER0));
        }
    }
}

/** Test hook KFX_WORLD_TESTSTRONG="T,F" (F: 0 outpost, 1 fortress; KFX_WORLD_FINDERLEVEL picks the size): T: the
 *  nearest one is decided, its chunks load (player 0's slabs at its corners keep them) and the view goes there;
 *  T+100: a creature of player 0's (level 10) stands in its first portal room (Small and Moderate outposts: the
 *  entrance door breaks); T+500: where its heroes are (in the box or out roaming). KFX_WORLD_STRONGDUMP=1 logs every
 *  size of both kinds at the first turn. */
static void world_teststrong_hook(void)
{
    static long base = -2;
    static int family = 0;
    static int64_t x0, y0, gx, gy, ex, ey;
    static int n, tier;
    if (base == -2)
    {
        const char *v = getenv("KFX_WORLD_TESTSTRONG");
        base = -1;
        if (v != NULL)
        {
            base = atol(v);
            const char *c = strchr(v, ',');
            family = (c != NULL) ? atoi(c + 1) : 0;
        }
        if (getenv("KFX_WORLD_STRONGDUMP") != NULL)
            world_strongholds_test_dump();
    }
    if ((base < 0) || (W.gen == NULL))
        return;
    const long t = (long)game.play_gameturn - base;
    if ((t == 50) || (t == 600))
    {
        /* the full-screen map on it, for a screenshot (KFX_WORLD_SHOTS at T+80 and T+630); closed again after */
        zoom_to_parchment_map();
        world_parchment_look_at(x0 + n / 2, y0 + n / 2);
        return;
    }
    if ((t == 70) || (t == 620))
    {
        struct TbRect area;
        get_parchment_map_area_rect(&area);
        for (int z = 0; z < 4; z++)
            parchment_zoom(1, (area.left + area.right) / 2, (area.top + area.bottom) / 2);
        return;
    }
    if ((t == 90) || (t == 640))
    {
        zoom_from_parchment_map();
        return;
    }
    static int32_t seen_x[THINGS_COUNT], seen_y[THINGS_COUNT];
    if (t == 300)
    {
        for (long i = 1; i < THINGS_COUNT; i++)
        {
            const struct Thing *th = thing_get(i);
            seen_x[i] = seen_y[i] = -1;
            if (thing_exists(th) && (th->owner == PLAYER_GOOD) && (th->class_id == TCls_Creature))
            {
                seen_x[i] = (int32_t)subtile_slab(th->mappos.x.stl.num);
                seen_y[i] = (int32_t)subtile_slab(th->mappos.y.stl.num);
            }
        }
        return;
    }
    if (t == 110)
    {
        int mine = 0;
        const ThingModel bile = (ThingModel)get_id(creature_desc, "BILE_DEMON");
        for (long i = 1; i < THINGS_COUNT; i++)
        {
            const struct Thing *th = thing_get(i);
            if (thing_exists(th) && (th->owner == PLAYER0) && (th->class_id == TCls_Creature) && (th->model == bile))
                mine++;
        }
        SYNCLOG("World test: player 0's test creature %s", mine ? "is alive" : "is gone");
        return;
    }
    if ((t != 0) && (t != 100) && (t != 500))
        return;
    if (t == 0)
    {
        struct WgStructRef start;
        wg_start_ref(W.gen, &start);
        if (!world_stronghold_test_target(family, start.heart_x, start.heart_y, &x0, &y0, &n, &gx, &gy, &ex, &ey, &tier))
        {
            SYNCLOG("World test: no stronghold found");
            base = -1;
            return;
        }
        const int loaded = world_load_chunks_round((MapSlabCoord)engine_slab_x(x0 + n / 2), (MapSlabCoord)engine_slab_y(y0 + n / 2), 2);
        for (int k = 0; k < 4; k++)
        {
            const int64_t cx = (k & 1) ? x0 + n + 1 : x0 - 2, cy = (k & 2) ? y0 + n + 1 : y0 - 2;
            place_slab_type_on_map(SlbT_CLAIMED, slab_subtile_center((MapSlabCoord)engine_slab_x(cx)),
                slab_subtile_center((MapSlabCoord)engine_slab_y(cy)), PLAYER0, 0);
        }
        struct UserState *ustate = get_user_state(get_my_user());
        if (ustate != NULL)
        {
            struct DungeonCamera pose = ustate->dungeon_camera;
            pose.x = subtile_coord_center(slab_subtile_center((MapSlabCoord)engine_slab_x(x0 + n / 2)));
            pose.y = subtile_coord_center(slab_subtile_center((MapSlabCoord)engine_slab_y(y0 + n / 2)));
            ustate->dungeon_camera = pose;
            user_camera_jump(get_my_user(), CJmp_Pose); /* (local_screen_turns; the layer split, stage 3) */
        }
        /* what came in: traps (and whether they show), doors, heroes */
        int traps = 0, shown = 0, doors = 0, heroes = 0;
        for (long i = 1; i < THINGS_COUNT; i++)
        {
            const struct Thing *th = thing_get(i);
            if (!thing_exists(th) || (th->owner != PLAYER_GOOD))
                continue;
            int64_t wx, wy;
            world_slab_to_world(subtile_slab(th->mappos.x.stl.num), subtile_slab(th->mappos.y.stl.num), &wx, &wy);
            if ((wx < x0) || (wy < y0) || (wx >= x0 + n) || (wy >= y0 + n))
                continue;
            if (th->class_id == TCls_Trap)
            {
                traps++;
                shown += th->trap.revealed ? 1 : 0;
            } else if (th->class_id == TCls_Door)
            {
                doors++;
                SYNCLOG("World test:   door at world (%lld,%lld) angle %d", (long long)wx, (long long)wy, (int)th->door.orientation);
            } else if (th->class_id == TCls_Creature)
                heroes++;
        }
        SYNCLOG("World test: %s %dx%d loaded (%d chunks): %d traps (%d showing), %d doors, %d heroes", family ? "fortress" : "outpost",
            n, n, loaded, traps, shown, doors, heroes);
    } else if (t == 100)
    {
        if ((family == 0) && (tier <= 1))
        {
            struct Thing *door = get_door_for_position(slab_subtile_center((MapSlabCoord)engine_slab_x(ex)),
                slab_subtile_center((MapSlabCoord)engine_slab_y(ey)));
            SYNCLOG("World test: the outpost's entrance door %s", thing_exists(door) ? "breaks" : "is not there");
            if (thing_exists(door))
                destroy_door(door);
            return;
        }
        struct Coord3d pos;
        pos.x.val = subtile_coord_center(slab_subtile_center((MapSlabCoord)engine_slab_x(gx)));
        pos.y.val = subtile_coord_center(slab_subtile_center((MapSlabCoord)engine_slab_y(gy)));
        pos.z.val = 0;
        struct Thing *crtng = create_creature(&pos, (ThingModel)get_id(creature_desc, "BILE_DEMON"), PLAYER0);
        if (thing_exists(crtng))
            init_creature_level(crtng, 29);
        SYNCLOG("World test: a creature of player 0's in the portal room at world (%lld,%lld): %s", (long long)gx, (long long)gy,
            thing_exists(crtng) ? "yes" : "no");
    } else
    {
        int in = 0, out = 0, far = 0, moved = 0, tracked = 0;
        for (long i = 1; i < THINGS_COUNT; i++)
        {
            const struct Thing *th = thing_get(i);
            if (!thing_exists(th) || (th->owner != PLAYER_GOOD) || (th->class_id != TCls_Creature))
                continue;
            int64_t wx, wy;
            world_slab_to_world(subtile_slab(th->mappos.x.stl.num), subtile_slab(th->mappos.y.stl.num), &wx, &wy);
            if ((wx >= x0) && (wy >= y0) && (wx < x0 + n) && (wy < y0 + n))
                in++;
            else
                out++;
            const int64_t dx = wx - (x0 + n / 2), dy = wy - (y0 + n / 2);
            if (dx * dx + dy * dy > 15 * 15)
                far++;
            if (seen_x[i] >= 0)
            {
                const int mv = max(abs(seen_x[i] - (int)subtile_slab(th->mappos.x.stl.num)),
                    abs(seen_y[i] - (int)subtile_slab(th->mappos.y.stl.num)));
                moved += (mv >= 3) ? 1 : 0;
                tracked++;
            }
        }
        SYNCLOG("World test: heroes that moved 3 slabs or more in 200 turns: %d of %d", moved, tracked);
        SYNCLOG("World test: heroes round the stronghold: %d inside its box, %d outside, %d more than 15 slabs from its middle",
            in, out, far);
    }
}

/** Test hook KFX_WORLD_TREASURYTEST="T": at T a walled scene south-east of player 0's heart: Treasury A two slabs
 *  north of an imp through rock (the walk to it goes round, about 36 slabs), Treasury B on the imp's corridor (about
 *  5 slabs), and the imp carrying gold. Logged: which room the search gives the imp, the walk to both; at T+400 the
 *  gold in both. */
static void world_treasurytest_hook(void)
{
    static long base = -2;
    static RoomIndex room_a = 0, room_b = 0;
    if (base == -2)
    {
        const char *v = getenv("KFX_WORLD_TREASURYTEST");
        base = (v != NULL) ? atol(v) : -1;
    }
    if ((base < 0) || (W.gen == NULL))
        return;
    const long t = (long)game.play_gameturn - base;
    if ((t != 0) && (t != 400))
        return;
    if (t == 400)
    {
        const struct Room *ra = room_get(room_a), *rb = room_get(room_b);
        SYNCLOG("World treasury test: gold behind the wall %d, gold on the way %d",
            room_is_invalid(ra) ? -1 : (int)ra->capacity_used_for_storage, room_is_invalid(rb) ? -1 : (int)rb->capacity_used_for_storage);
        return;
    }
    struct Thing *heart = get_player_soul_container(PLAYER0);
    if (!thing_exists(heart))
        return;
    const MapSlabCoord bx = subtile_slab(heart->mappos.x.stl.num) + 8, by = subtile_slab(heart->mappos.y.stl.num) + 8;
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 20; x++)
        {
            SlabKind kind = SlbT_ROCK;
            if (((y == 6) && (x >= 1) && (x <= 18)) || ((x == 18) && (y >= 1) && (y <= 6)) || ((y == 1) && (x >= 2) && (x <= 18)))
                kind = SlbT_CLAIMED;
            if (((x == 2) || (x == 3)) && ((y == 2) || (y == 3)))
                kind = SlbT_TREASURE; /* A: behind the wall */
            if (((x == 8) || (x == 9)) && ((y == 4) || (y == 5)))
                kind = SlbT_TREASURE; /* B: on the way */
            place_slab_type_on_map(kind, slab_subtile_center(bx + x), slab_subtile_center(by + y),
                (kind == SlbT_ROCK) ? game.neutral_player_num : PLAYER0, 0);
        }
    const RoomKind rkind = (RoomKind)get_id(room_desc, "TREASURE");
    struct Room *ra = create_room(PLAYER0, rkind, slab_subtile_center(bx + 2), slab_subtile_center(by + 2));
    struct Room *rb = create_room(PLAYER0, rkind, slab_subtile_center(bx + 8), slab_subtile_center(by + 4));
    if (room_is_invalid(ra) || room_is_invalid(rb))
    {
        SYNCLOG("World treasury test: no rooms");
        return;
    }
    do_room_integration(ra);
    do_room_integration(rb);
    room_a = ra->index;
    room_b = rb->index;
    struct Coord3d pos;
    pos.x.val = subtile_coord_center(slab_subtile_center(bx + 3));
    pos.y.val = subtile_coord_center(slab_subtile_center(by + 6));
    pos.z.val = 0;
    pos.z.val = get_floor_height_at(&pos);
    struct Thing *imp = create_creature(&pos, (ThingModel)get_id(creature_desc, "IMP"), PLAYER0);
    if (thing_is_invalid(imp))
    {
        SYNCLOG("World treasury test: no imp");
        return;
    }
    imp->creature.gold_carried = 300;
    struct Coord3d pa, pb;
    long walk_a = -1, walk_b = -1;
    if (find_first_valid_position_for_thing_anywhere_in_room(imp, ra, &pa))
        walk_a = get_thing_navigation_distance(imp, &pa, 0);
    if (find_first_valid_position_for_thing_anywhere_in_room(imp, rb, &pb))
        walk_b = get_thing_navigation_distance(imp, &pb, 0);
    const struct Room *pick = find_nearest_room_of_role_for_thing_with_spare_capacity(imp, PLAYER0, RoRoF_GoldStorage, NavRtF_Default, 1);
    SYNCLOG("World treasury test: behind the wall: centre %d subtiles away in a straight line, walk %ld; on the way: "
        "centre %d subtiles, walk %ld; the imp is sent to the one %s",
        (int)grid_distance(imp->mappos.x.stl.num, imp->mappos.y.stl.num, ra->central_stl_x, ra->central_stl_y), walk_a / COORD_PER_STL,
        (int)grid_distance(imp->mappos.x.stl.num, imp->mappos.y.stl.num, rb->central_stl_x, rb->central_stl_y), walk_b / COORD_PER_STL,
        (pick == ra) ? "BEHIND THE WALL" : (pick == rb) ? "ON THE WAY" : "elsewhere (another room)");
}

/** Test hook KFX_WORLD_TESTBOX="T": at T a Library of player 0's east of the heart and boxes shelved in it one by one
 *  (12 Increase Level, 2 Steal Hero: they fuse); T+20 the boxes are listed; T+30 the strongest Increase Level box is
 *  opened (imp levels before and after) and the Steal Hero box (creatures before and after). */
static void world_testbox_hook(void)
{
    static long base = -2;
    if (base == -2)
    {
        const char *v = getenv("KFX_WORLD_TESTBOX");
        base = (v != NULL) ? atol(v) : -1;
    }
    if ((base < 0) || (W.gen == NULL))
        return;
    const long t = (long)game.play_gameturn - base;
    if ((t != 0) && (t != 20) && (t != 30))
        return;
    struct Thing *heart = get_player_soul_container(PLAYER0);
    if (!thing_exists(heart))
        return;
    const MapSlabCoord hx = subtile_slab(heart->mappos.x.stl.num), hy = subtile_slab(heart->mappos.y.stl.num);
    const ThingModel inclev = (ThingModel)get_id(object_desc, "SPECBOX_INCLEV");
    const ThingModel steal = (ThingModel)get_id(object_desc, "SPECBOX_STEALHR");
    if (t == 0)
    {
        for (int dy = -1; dy <= 1; dy++)
            for (int dx = 6; dx <= 8; dx++)
                place_slab_type_on_map(SlbT_LIBRARY, slab_subtile_center(hx + dx), slab_subtile_center(hy + dy), PLAYER0, 0);
        struct Room *room = create_room(PLAYER0, (RoomKind)get_id(room_desc, "RESEARCH"), slab_subtile_center(hx + 7),
            slab_subtile_center(hy));
        if (room_is_invalid(room))
        {
            SYNCLOG("World test: no Library");
            return;
        }
        do_room_integration(room);
        for (int k = 0; k < 14; k++)
        {
            struct Coord3d pos;
            pos.x.val = subtile_coord_center(slab_subtile_center(hx + 7) - 1 + (k % 3));
            pos.y.val = subtile_coord_center(slab_subtile_center(hy) - 1 + (k / 3) % 3);
            pos.z.val = 0;
            pos.z.val = get_floor_height_at(&pos);
            struct Thing *box = create_object(&pos, (k < 12) ? inclev : steal, PLAYER0, -1);
            if (thing_is_invalid(box))
                continue;
            struct Room *r = get_room_thing_is_on(box);
            world_progress_box_shelved(box, room_is_invalid(r) ? room : r);
        }
    }
    int imps = 0, imp_levels = 0, creatures = 0;
    struct Dungeon *dungeon = get_players_num_dungeon(PLAYER0);
    for (long i = 1; i < THINGS_COUNT; i++)
    {
        struct Thing *th = thing_get(i);
        if (!thing_exists(th))
            continue;
        if ((th->class_id == TCls_Object) && ((th->model == inclev) || (th->model == steal)) && (t == 20))
            SYNCLOG("World test: box %s owned by %d works x%d", thing_model_name(th), (int)th->owner,
                world_progress_box_power(th));
        if ((th->class_id == TCls_Creature) && (th->owner == PLAYER0))
        {
            creatures++;
            if (thing_is_creature_digger(th))
            {
                imps++;
                imp_levels += creature_control_get_from_thing(th)->exp_level + 1;
            }
        }
    }
    (void)dungeon;
    SYNCLOG("World test: player 0: %d creatures, %d imps, imp levels add up to %d", creatures, imps, imp_levels);
    if (t == 30)
    {
        struct Thing *best = INVALID_THING, *st = INVALID_THING;
        for (long i = 1; i < THINGS_COUNT; i++)
        {
            struct Thing *th = thing_get(i);
            if (!thing_exists(th) || (th->class_id != TCls_Object))
                continue;
            if ((th->model == inclev) && (!thing_exists(best) || (world_progress_box_power(th) > world_progress_box_power(best))))
                best = th;
            if ((th->model == steal) && !thing_exists(st))
                st = th;
        }
        if (thing_exists(best))
        {
            SYNCLOG("World test: opening the Increase Level box that works x%d", world_progress_box_power(best));
            activate_dungeon_special(best, get_player(PLAYER0));
        }
        if (thing_exists(st))
        {
            SYNCLOG("World test: opening the Steal Hero box that works x%d", world_progress_box_power(st));
            activate_dungeon_special(st, get_player(PLAYER0));
        }
        int after_imps = 0, after_levels = 0, after = 0;
        for (long i = 1; i < THINGS_COUNT; i++)
        {
            struct Thing *th = thing_get(i);
            if (!thing_exists(th) || (th->class_id != TCls_Creature) || (th->owner != PLAYER0))
                continue;
            after++;
            if (thing_is_creature_digger(th))
            {
                after_imps++;
                after_levels += creature_control_get_from_thing(th)->exp_level + 1;
            }
        }
        SYNCLOG("World test: after: %d creatures, %d imps, imp levels add up to %d", after, after_imps, after_levels);
    }
}

/** Test hook KFX_WORLD_TESTLIQUID="T": the nearest lava and water to the start (searched chunk by chunk, out to 40
 *  chunks): at T their 3x3 chunks load; every 100 turns from T+30 to T+1030 the lava and dripping water generators in
 *  those chunks are counted (chunks left alone freeze within a few hundred turns; at T+700 they load again). */
static int testliquid_count(int64_t wx, int64_t wy, int *lava, int *water)
{
    const MapSlabCoord sx = (MapSlabCoord)engine_slab_x(wx), sy = (MapSlabCoord)engine_slab_y(wy);
    const ThingModel lm = (ThingModel)get_id(effectgen_desc, "EFFECTGENERATOR_LAVA");
    const ThingModel wm = (ThingModel)get_id(effectgen_desc, "EFFECTGENERATOR_DRIPPING_WATER");
    const struct StructureList *slist = get_list_for_thing_class(TCls_EffectGen);
    long guard = 0;
    int other = 0;
    *lava = *water = 0;
    for (long i = slist->index; (i > 0) && (guard++ <= (long)slist->count);)
    {
        struct Thing *thing = thing_get(i);
        if (thing_is_invalid(thing))
            break;
        i = thing->next_of_class;
        if ((labs((long)subtile_slab(thing->mappos.x.stl.num) - sx) > 24) || (labs((long)subtile_slab(thing->mappos.y.stl.num) - sy) > 24))
            continue;
        const SlabKind k = get_slabmap_block(subtile_slab(thing->mappos.x.stl.num), subtile_slab(thing->mappos.y.stl.num))->kind;
        if ((thing->model == lm) && (k == SlbT_LAVA))
            (*lava)++;
        else if ((thing->model == wm) && (k == SlbT_WATER))
            (*water)++;
        else
            other++;
    }
    return other;
}

/** Test hook KFX_WORLD_TESTLIQUID (a joined thin client): logs the first 40 sounds of the lava's effect generator
 *  that the server's stream makes it play. */
void world_test_note_sample(long smptbl_idx)
{
    static int on = -1, heard = 0;
    static long lava_first = 0, lava_count = 0;
    if (on < 0)
    {
        on = (getenv("KFX_WORLD_TESTLIQUID") != NULL) ? 1 : 0;
        const ThingModel lm = (ThingModel)get_id(effectgen_desc, "EFFECTGENERATOR_LAVA");
        const struct EffectGeneratorConfigStats *egenstat = (lm > 0) ? get_effectgenerator_model_stats(lm) : NULL;
        if (egenstat != NULL)
        {
            lava_first = egenstat->sound_sample_idx;
            lava_count = max(1, (long)egenstat->sound_sample_rng);
        }
    }
    if (!on || (lava_first <= 0) || (smptbl_idx < lava_first) || (smptbl_idx >= lava_first + lava_count) || (heard >= 40))
        return;
    heard++;
    SYNCLOG("World test: liquid: this client plays the lava's sound %ld (%d heard)", smptbl_idx, heard);
}

static void world_testliquid_hook(void)
{
    static long base = -2;
    static int64_t lx, ly, wx, wy;
    static TbBool have_lava, have_water;
    if (base == -2)
    {
        const char *v = getenv("KFX_WORLD_TESTLIQUID");
        base = (v != NULL) ? atol(v) : -1;
    }
    if ((base < 0) || (W.gen == NULL))
        return;
    const long t = (long)game.play_gameturn - base;
    if (t == 0)
    {
        struct WgStructRef start;
        wg_start_ref(W.gen, &start);
        have_lava = have_water = false;
        for (int r = 0; (r <= 40) && !(have_lava && have_water); r++)
            for (int oy = -r; oy <= r; oy++)
                for (int ox = -r; ox <= r; ox++)
                {
                    if ((abs(ox) != r) && (abs(oy) != r))
                        continue;
                    for (int k = 0; k < 16; k++)
                    {
                        const int64_t x = start.heart_x + (int64_t)ox * WG_CHUNK + (k % 4) * 4;
                        const int64_t y = start.heart_y + (int64_t)oy * WG_CHUNK + (k / 4) * 4;
                        const int s = wg_terrain_at(W.gen, x, y);
                        if ((s == WgS_Lava) && !have_lava) { have_lava = true; lx = x; ly = y; }
                        if ((s == WgS_Water) && !have_water) { have_water = true; wx = x; wy = y; }
                    }
                }
        SYNCLOG("World test: liquid: lava %s at world slab (%lld,%lld), water %s at (%lld,%lld)", have_lava ? "found" : "not found",
            (long long)lx, (long long)ly, have_water ? "found" : "not found", (long long)wx, (long long)wy);
    }
    if ((t != 0) && (t != 700) && ((t < 30) || (t > 1030) || ((t - 30) % 100 != 0)))
        return;
    for (int which = 0; which < 2; which++)
    {
        if (!(which ? have_water : have_lava))
            continue;
        const int64_t x = which ? wx : lx, y = which ? wy : ly;
        if ((t == 0) || (t == 700))
        {
            const int n = world_load_chunks_round((MapSlabCoord)engine_slab_x(x), (MapSlabCoord)engine_slab_y(y), 1);
            SYNCLOG("World test: liquid: %d chunks loaded round the %s", n, which ? "water" : "lava");
            continue;
        }
        int nl, nw;
        const int other = testliquid_count(x, y, &nl, &nw);
        if (which == 0)
        {
            /* the lava's flames near it (its generators at work: they need a player's view near) and the views */
            const ThingModel flame = (ThingModel)get_id(effectelem_desc, "EFFECTELEMENT_LAVA_FLAME_STATIONARY");
            const MapSlabCoord ex = (MapSlabCoord)engine_slab_x(x), ey = (MapSlabCoord)engine_slab_y(y);
            const struct StructureList *el = get_list_for_thing_class(TCls_EffectElem);
            long g = 0;
            int flames = 0;
            for (long i = el->index; (i > 0) && (g++ <= (long)el->count);)
            {
                struct Thing *thing = thing_get(i);
                if (thing_is_invalid(thing))
                    break;
                i = thing->next_of_class;
                if ((thing->model == flame) && (labs((long)subtile_slab(thing->mappos.x.stl.num) - ex) <= 24) &&
                    (labs((long)subtile_slab(thing->mappos.y.stl.num) - ey) <= 24))
                    flames++;
            }
            SYNCLOG("World test: liquid: %d lava flames near the lava now", flames);
            for (NetUserId u = 0; u < MAX_NET_USERS; u++)
            {
                const PlayerNumber pl = get_net_user_player_number(u);
                if (pl < 0)
                    continue;
                MapCoord vx = 0, vy = 0;
                const int32_t rad = user_get_visibility_bounds(u, &vx, &vy);
                SYNCLOG("World test: liquid: user %d (player %d) sees %d slabs round world slab (%ld,%ld)", (int)u, (int)pl,
                    (int)(rad / (COORD_PER_STL * STL_PER_SLB)), (long)world_slab_x_of(coord_slab(vx)), (long)world_slab_y_of(coord_slab(vy)));
            }
        }
        SYNCLOG("World test: liquid: round the %s (%s): %d lava and %d dripping water generators on their liquid, %d other",
            which ? "water" : "lava", (wp_page_of_slab((MapSlabCoord)engine_slab_x(x), (MapSlabCoord)engine_slab_y(y)) != NULL) ?
            "loaded" : "frozen", nl, nw, other);
    }
}

/** Test hook KFX_WORLD_TESTFREEZE="T": at T, 7 chunks east of the start, a heroes' Knight with a set mood (hunger 1234,
 *  annoyance 777, 5 kills, 2 paydays owed), a dead Archer, and a heroes' prison holding a neutral Fly; the chunk
 *  freezes when nothing keeps it; at T+700 it loads again and what came back is logged. */
static void world_testfreeze_hook(void)
{
    static long base = -2;
    if (base == -2)
    {
        const char *v = getenv("KFX_WORLD_TESTFREEZE");
        base = (v != NULL) ? atol(v) : -1;
    }
    if ((base < 0) || (W.gen == NULL))
        return;
    const long t = (long)game.play_gameturn - base;
    if ((t != 0) && (t != 30) && (t != 700) && (t != 760))
        return;
    struct WgStructRef start;
    wg_start_ref(W.gen, &start);
    const int64_t wx = start.heart_x + 7 * WG_CHUNK, wy = start.heart_y;
    const MapSlabCoord sx = (MapSlabCoord)engine_slab_x(wx), sy = (MapSlabCoord)engine_slab_y(wy);
    if (t == 0)
    {
        world_load_chunks_round(sx, sy, 0);
        /* a heroes' prison, 3x3, and the things */
        for (int dy = -1; dy <= 1; dy++)
            for (int dx = -1; dx <= 1; dx++)
                place_slab_type_on_map(SlbT_PRISON, slab_subtile_center(sx + 4 + dx), slab_subtile_center(sy + dy), PLAYER_GOOD, 0);
        struct Room *room = create_room(PLAYER_GOOD, (RoomKind)get_id(room_desc, "PRISON"), slab_subtile_center(sx + 4),
            slab_subtile_center(sy));
        if (!room_is_invalid(room))
            do_room_integration(room);
        struct Coord3d pos;
        pos.x.val = subtile_coord_center(slab_subtile_center(sx));
        pos.y.val = subtile_coord_center(slab_subtile_center(sy));
        pos.z.val = 0;
        struct Thing *knight = create_creature(&pos, (ThingModel)get_id(creature_desc, "KNIGHT"), PLAYER_GOOD);
        if (thing_exists(knight))
        {
            struct CreatureControl *cctrl = creature_control_get_from_thing(knight);
            cctrl->hunger_level = 1234;
            cctrl->annoyance_level[1] = 777;
            cctrl->kills_num = 5;
            cctrl->paydays_owed = 2;
            cctrl->party.objective = CHeroTsk_DefendRooms;
            cctrl->party.original_objective = CHeroTsk_DefendRooms;
        }
        pos.x.val += 3 * COORD_PER_STL;
        struct Thing *body = create_dead_creature(&pos, (ThingModel)get_id(creature_desc, "ARCHER"), DCrSt_Dead, PLAYER_GOOD, 3);
        pos.x.val = subtile_coord_center(slab_subtile_center(sx + 4));
        struct Thing *fly = create_creature(&pos, (ThingModel)get_id(creature_desc, "FLY"), game.neutral_player_num);
        if (thing_exists(fly))
        {
            cleanup_current_thing_state(fly);
            internal_set_thing_state(fly, CrSt_CreatureArrivedAtPrison);
        }
        /* two heroes' traps: one gone off already (it shows), one not (hidden) */
        for (int k = 0; k < 2; k++)
        {
            struct Coord3d tpos;
            tpos.x.val = subtile_coord_center(slab_subtile_center(sx + 2 + k));
            tpos.y.val = subtile_coord_center(slab_subtile_center(sy + 2));
            tpos.z.val = 0;
            struct Thing *trap = create_trap(&tpos, (ThingModel)get_id(trap_desc, "LIGHTNING"), PLAYER_GOOD);
            if (thing_exists(trap))
                trap->trap.revealed = (k == 0) ? 1 : 0;
        }
        /* and an armed one (an Alarm: it harms nobody here): its charges and the look of an armed trap are to
           come back with it */
        {
            struct Coord3d tpos;
            tpos.x.val = subtile_coord_center(slab_subtile_center(sx + 1));
            tpos.y.val = subtile_coord_center(slab_subtile_center(sy + 2));
            tpos.z.val = 0;
            struct Thing *trap = create_trap(&tpos, (ThingModel)get_id(trap_desc, "ALARM"), PLAYER_GOOD);
            if (thing_exists(trap))
                rearm_trap(trap);
        }
        SYNCLOG("World test: freeze: knight %d, body %d, prison %d, fly %d at engine slab (%d,%d)",
            thing_exists(knight) ? (int)knight->index : -1, thing_exists(body) ? (int)body->index : -1,
            room_is_invalid(room) ? -1 : (int)room->index, thing_exists(fly) ? (int)fly->index : -1, (int)sx, (int)sy);
        return;
    }
    if (t == 700)
    {
        SYNCLOG("World test: freeze: the chunk is %s", (wp_page_of_slab(sx, sy) != NULL) ? "still loaded" : "frozen; it loads");
        world_load_chunks_round(sx, sy, 0);
    }
    /* T+30 (before it freezes) and T+700/760 (after): what is there */
    const struct StructureList *slist = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (long i = slist->index; (i > 0) && (guard++ <= (long)slist->count);)
    {
        struct Thing *thing = thing_get(i);
        if (thing_is_invalid(thing))
            break;
        i = thing->next_of_class;
        if ((labs((long)subtile_slab(thing->mappos.x.stl.num) - sx) > 8) || (labs((long)subtile_slab(thing->mappos.y.stl.num) - sy) > 8))
            continue;
        const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        if ((thing->model != get_id(creature_desc, "KNIGHT")) && (thing->model != get_id(creature_desc, "FLY")))
            continue;
        SYNCLOG("World test: freeze: %s %d owner %d: hunger %d, annoyance %d, kills %d, owed %d, in prison %d",
            thing_model_name(thing), (int)thing->index, (int)thing->owner, (int)cctrl->hunger_level,
            (int)cctrl->annoyance_level[1], (int)cctrl->kills_num, (int)cctrl->paydays_owed, (int)creature_is_kept_in_prison(thing));
    }
    slist = get_list_for_thing_class(TCls_DeadCreature);
    guard = 0;
    for (long i = slist->index; (i > 0) && (guard++ <= (long)slist->count);)
    {
        struct Thing *thing = thing_get(i);
        if (thing_is_invalid(thing))
            break;
        i = thing->next_of_class;
        if ((labs((long)subtile_slab(thing->mappos.x.stl.num) - sx) <= 8) && (labs((long)subtile_slab(thing->mappos.y.stl.num) - sy) <= 8))
            SYNCLOG("World test: freeze: dead %s %d, level %d", thing_model_name(thing), (int)thing->index,
                (int)thing->corpse.exp_level + 1);
    }
    slist = get_list_for_thing_class(TCls_Trap);
    guard = 0;
    for (long i = slist->index; (i > 0) && (guard++ <= (long)slist->count);)
    {
        struct Thing *thing = thing_get(i);
        if (thing_is_invalid(thing))
            break;
        i = thing->next_of_class;
        if ((labs((long)subtile_slab(thing->mappos.x.stl.num) - sx) <= 8) && (labs((long)subtile_slab(thing->mappos.y.stl.num) - sy) <= 8))
            SYNCLOG("World test: freeze: trap %s at engine slab (%d,%d) owner %d: %s, %d charges, drawn %s",
                thing_model_name(thing), (int)subtile_slab(thing->mappos.x.stl.num),
                (int)subtile_slab(thing->mappos.y.stl.num), (int)thing->owner, thing->trap.revealed ? "shows" : "hidden",
                (int)thing->trap.num_shots, ((thing->rendering_flags & TRF_Transpar_Flags) == TRF_Transpar_4) ?
                "see-through (as an empty trap)" : "solid (as an armed trap)");
    }
}

/** Test hook KFX_WORLD_TESTLOSE="p@turn": player p loses at that turn, as when its heart falls. */
static void world_testlose_hook(void)
{
    static int read = 0, plyr = -1, turn = -1;
    if (!read)
    {
        read = 1;
        const char *spec = getenv("KFX_WORLD_TESTLOSE");
        if ((spec != NULL) && (strchr(spec, '@') != NULL))
        {
            plyr = (spec[0] == 'u') ? PLAYERS_MAX : atoi(spec); /* "u@T": the first seat a joined user holds */
            turn = atoi(strchr(spec, '@') + 1);
        }
    }
    if ((plyr < 0) || (game.play_gameturn != (GameTurn)turn))
        return;
    if (plyr == PLAYERS_MAX)
    {
        for (NetUserId u = SERVER_ID + 1; (u < MAX_NET_USERS) && (plyr == PLAYERS_MAX); u++)
        {
            const PlayerNumber p = get_net_user_player_number(u);
            if ((p >= 0) && (p < PLAYERS_COUNT) && player_exists(get_player(p)) && (netstate.users[u].progress != USER_UNUSED))
                plyr = p;
        }
        if (plyr == PLAYERS_MAX)
        {
            SYNCLOG("World test: no joined user to lose");
            return;
        }
    }
    if (plyr >= PLAYERS_COUNT)
        return;
    struct PlayerInfo *player = get_player(plyr);
    if (player_exists(player))
    {
        SYNCLOG("World test: player %d loses", plyr);
        set_player_as_lost_level(player);
    }
}

/** A thin client's world turn (network play): nothing is simulated here, only this machine's presentation. */
/** This machine's keeper has a heart far from its last one (the server reset its dungeon, or "Start again"): the view
 *  goes there. A thin client keeps its own camera (its packets carry it), so the server can't move it. */
static void client_follow_new_heart(void)
{
    static PlayerNumber last_plyr = PLAYER_NONE;
    static TbBool have = false;
    static MapSubtlCoord last_x = 0, last_y = 0;
    static GameTurn last_turn = 0;
    const PlayerNumber plyr = my_player_number;
    if ((plyr != last_plyr) || (game.play_gameturn < last_turn))
        have = false; /* another seat, or another game */
    last_plyr = plyr;
    last_turn = game.play_gameturn;
    if ((plyr < 0) || (plyr >= PLAYERS_COUNT) || (plyr == PLAYER_GOOD) || (plyr == game.neutral_player_num))
        return;
    const struct Thing *heartng = find_players_dungeon_heart(plyr);
    if (!thing_exists(heartng))
        return;
    const MapSubtlCoord x = heartng->mappos.x.stl.num, y = heartng->mappos.y.stl.num;
    if (have && ((abs(x - last_x) > 64 * STL_PER_SLB) || (abs(y - last_y) > 64 * STL_PER_SLB)))
    {
        SYNCLOG("World: this machine's keeper has a new heart far from the old one: the view follows");
        world_local_camera_to_heart();
    }
    have = true;
    last_x = x;
    last_y = y;
}

/** This machine's part of a world turn: its windows and panels, sounds heard here, the camera's own moves (a World
 *  Boss fight's arena), and the test hooks that look or pan. The same in single player (update(), after
 *  world_process_turn) and on a joined client (world_client_turn): the layer split, stage 3 (2026-12-07; until then
 *  single player ran these inside world_process_turn). */
void world_local_turn(void)
{
    if (!W.active)
        return;
    world_colours_turn(); /* local presentation only */
    world_progress_present();
    world_creature_window_turn();
    world_keeper_panel_turn();
    world_respawn_prompt_turn();
    world_boss_local_turn();
    world_friend_hearts_local_turn();
    world_sword_local_turn();
    world_alarm_local_turn(); /* the Alarm Bells' horn, wherever the camera is */
    world_pentagram_local_turn(); /* the Pentagram's points asked for, a packet a turn */
    world_level_window_turn(); /* (its test hook) */
    chat_box_turn();
    world_shots_hook();
    world_flowercols_hook();
    world_buffmsg_hook();
    /* test hook KFX_WORLD_AUTOPAN: the packets take the moved view to the server (a joined machine from turn 100, when
       the first keyframe has put its camera where the server has the player) */
    if (!netstate_is_client() || (game.play_gameturn >= 100)) /* mp: test */
        world_autopan();
    world_testzoom(); /* test switch KFX_WORLD_TESTZOOM */
}

static void kmap_poll(void);

void world_client_turn(void)
{
    if (!W.active)
        return;
    {
        static int sp_play = -1;
        if (sp_play < 0)
            sp_play = (getenv("KFX_WORLD_SETPIECEPLAY") != NULL) ? 1 : 0;
        if (sp_play && (my_player_number < PLAYERS_COUNT))
            game.conf.rules[my_player_number].gameplay.heart_required = false;
    }
    if (!builtin_server_playing())
        kmap_poll(); /* D70: what this joined machine has (single player's built-in server writes the whole world) */
    world_coop_refresh(); /* who is whose ally of a party (they see what each other sees) */
    client_follow_new_heart();
    world_local_turn();
    world_assist_hook();
    world_progress_client_turn();
    world_misdeeds_client_turn(); /* test hook */
    secret_door_keys_look_here(); /* (a secret door's key as this keeper sees it: the server's look is no keeper's) */
    world_client_test_turn();
    world_online_test_turn(); /* test hook KFX_WORLD_ONLINE: the pause menu's Online */
    world_ruletest_client_turn(); /* test switch KFX_RULETEST: what the player's own game checks */
}

/******************************************************************************/
/* Keeper Map (tools/keepermap): the world as it is, for an app beside the game. The app writes save/keepermap.req;
   at the next check (every 10 turns) this machine writes save/keepermap.dat and deletes the request. The file holds
   the seed and the generator version (the app makes the untouched ground itself), the players' starts, colours and
   Hearts, and every chunk whose ground may differ from the generator's: the loaded pages (live) and the stored
   records, each with its slabs' kinds, owners (engine players) and texture packs, and the things on them. A thin
   client knows no seed: its file has the loaded pages only. Nothing in the game changes; reading the stored records
   takes about 0.02 ms each. */

#define KMAP_MAGIC 0x31504D4Bu /* "KMP1" */
#define KMAP_VERSION 1u

struct KmapBuf {
    uint8_t *p;
    size_t len, cap;
    TbBool err;
};

static void kmap_put(struct KmapBuf *b, const void *v, size_t n)
{
    if (b->err)
        return;
    if (b->len + n > b->cap)
    {
        size_t nc = (b->cap == 0) ? (1u << 20) : b->cap;
        while (nc < b->len + n)
            nc *= 2;
        uint8_t *np = (uint8_t *)realloc(b->p, nc);
        if (np == NULL)
        {
            b->err = true;
            return;
        }
        b->p = np;
        b->cap = nc;
    }
    memcpy(b->p + b->len, v, n);
    b->len += n;
}
static void kmap_u8(struct KmapBuf *b, uint8_t v) { kmap_put(b, &v, 1); }
static void kmap_u16(struct KmapBuf *b, uint16_t v) { kmap_put(b, &v, 2); }
static void kmap_i32(struct KmapBuf *b, int32_t v) { kmap_put(b, &v, 4); }
static void kmap_i64(struct KmapBuf *b, int64_t v) { kmap_put(b, &v, 8); }
static void kmap_str(struct KmapBuf *b, const char *s)
{
    const size_t n = (s != NULL) ? strlen(s) : 0;
    kmap_u8(b, (uint8_t)min(n, (size_t)255));
    kmap_put(b, s, min(n, (size_t)255));
}

/** A stored record's owner as an engine player, without giving a keeper a colour (255: a keeper with none yet). */
static uint8_t kmap_owner(uint8_t wown)
{
    switch (wown)
    {
    case WOwn_Neutral: return (uint8_t)game.neutral_player_num;
    case WOwn_Player: return PLAYER0;
    case WOwn_Heroes: return PLAYER_GOOD;
    default:
        if ((wown > WOwn_HumanBase) && (wown < WOwn_HumanBase + PLAYERS_COUNT))
            return (uint8_t)(wown - WOwn_HumanBase);
        if ((wown >= WOwn_Keeper0) && (wown < WOwn_HumanBase) && (wown - WOwn_Keeper0 < W.keeper_count))
            return (W.keepers[wown - WOwn_Keeper0].slot >= 0) ? (uint8_t)W.keepers[wown - WOwn_Keeper0].slot : 255;
        return (uint8_t)game.neutral_player_num;
    }
}

static void kmap_thing(struct KmapBuf *b, int64_t wsx, int64_t wsy, uint8_t oclass, uint16_t model, uint8_t owner, uint8_t level)
{
    kmap_i64(b, wsx);
    kmap_i64(b, wsy);
    kmap_u8(b, oclass);
    kmap_u16(b, model);
    kmap_u8(b, owner);
    kmap_u8(b, level);
}

static TbBool kmap_write(const char *path)
{
    struct KmapBuf b;
    memset(&b, 0, sizeof(b));
    kmap_i32(&b, (int32_t)KMAP_MAGIC);
    kmap_i32(&b, (int32_t)KMAP_VERSION);
    /* a game joined to someone's server has no seed (the stub world's generator is another world's): no seed, and the app
       draws only the ground sent (2026-12-09, the sweep for server-only state) */
    const TbBool has_gen = (W.gen != NULL) && !netstate_is_client(); /* mp: server */
    char seed[64];
    memset(seed, 0, sizeof(seed));
    if (has_gen)
        snprintf(seed, sizeof(seed), "%s", world_seed_text()); /* (the seed: a same-seed copy's tag is no seed) */
    kmap_put(&b, seed, sizeof(seed));
    kmap_i32(&b, has_gen ? wg_world_version(W.gen) : 0);
    if (has_gen && wg_world_version(W.gen) >= WG_CUSTOM_VERSION)
        kmap_put(&b, wg_options(W.gen), sizeof(struct WgOptions));
    {
        /* "me": on single player's built-in server (which answers the app, D70) its own number is the observer's,
           not the owner's seat (2026-12-09, audit 07-2) */
        int32_t me = my_player_number;
        if (builtin_server_child() && (builtin_server_owner_user() >= 0))
        {
            const PlayerNumber owner = get_net_user_player_number(builtin_server_owner_user());
            if ((owner >= 0) && (owner < PLAYERS_MAX))
                me = owner;
        }
        kmap_i32(&b, me);
    }
    kmap_i32(&b, game.neutral_player_num);
    kmap_i32(&b, game.texture_id);
    kmap_i32(&b, (int32_t)game.play_gameturn);
    /* the players: colour, name, Heart */
    kmap_i32(&b, PLAYERS_COUNT);
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
    {
        struct PlayerInfo *player = get_player(p);
        const TbBool exists = player_exists(player);
        kmap_u8(&b, (uint8_t)exists);
        kmap_u8(&b, (p == game.neutral_player_num) ? (uint8_t)game.neutral_player_num : get_player_color_idx(p));
        kmap_str(&b, exists ? player->player_name : "");
        const struct Thing *heart = find_players_dungeon_heart(p);
        if (thing_exists(heart))
        {
            kmap_u8(&b, 1);
            kmap_i64(&b, world_slab_x_of(subtile_slab(heart->mappos.x.stl.num)));
            kmap_i64(&b, world_slab_y_of(subtile_slab(heart->mappos.y.stl.num)));
        } else
            kmap_u8(&b, 0);
    }
    /* the starts (the circles count from them) */
    if (has_gen)
    {
        struct WgStructRef start;
        wg_start_ref(W.gen, &start);
        kmap_i32(&b, 1 + W.stamp_count);
        for (int i = 0; i < 1 + W.stamp_count; i++)
        {
            int64_t sx, sy;
            world_start_at(&start, i, &sx, &sy);
            kmap_i64(&b, sx);
            kmap_i64(&b, sy);
            kmap_i32(&b, (i == 0) ? PLAYER0 : W.stamps[i - 1].plyr);
        }
    } else
        kmap_i32(&b, 0);
    /* the chunks: loaded pages first (live), then the stored records of chunks that aren't loaded */
    const size_t count_at = b.len;
    kmap_i32(&b, 0);
    int32_t chunks = 0;
    for (struct WorldPage *pg = world_paged ? wp_first() : NULL; pg != NULL; pg = pg->next)
    {
        kmap_i32(&b, (int32_t)(pg->cx - WP_ORIGIN_SLB / WG_CHUNK));
        kmap_i32(&b, (int32_t)(pg->cy - WP_ORIGIN_SLB / WG_CHUNK));
        kmap_u8(&b, 1);
        uint8_t kind[WG_CHUNK_CELLS], owner[WG_CHUNK_CELLS];
        for (int i = 0; i < WG_CHUNK_CELLS; i++)
        {
            kind[i] = pg->slab[i].kind;
            owner[i] = (uint8_t)slabmap_owner(&pg->slab[i]);
        }
        kmap_put(&b, kind, sizeof(kind));
        kmap_put(&b, owner, sizeof(owner));
        kmap_put(&b, pg->ext, WG_CHUNK_CELLS);
        chunks++;
    }
    int nkeys = 0;
    int32_t *keys = has_gen ? store_keys(&nkeys) : NULL;
    struct WorldChunkData *cd = (nkeys > 0) ? (struct WorldChunkData *)malloc(sizeof(struct WorldChunkData)) : NULL;
    /* the stored records' things are kept for the things list below */
    struct KmapBuf tb;
    memset(&tb, 0, sizeof(tb));
    int32_t things = 0;
    for (int k = 0; (k < nkeys) && (cd != NULL); k++)
    {
        const int32_t cx = keys[2 * k], cy = keys[2 * k + 1];
        if (world_paged && (wp_page(engine_chunk_of(cx), engine_chunk_of(cy)) != NULL))
            continue; /* (loaded: written live above) */
        if (!load_chunk_record(cx, cy, cd))
            continue;
        kmap_i32(&b, cx);
        kmap_i32(&b, cy);
        kmap_u8(&b, 0);
        kmap_put(&b, cd->kind, WG_CHUNK_CELLS);
        uint8_t owner[WG_CHUNK_CELLS];
        for (int i = 0; i < WG_CHUNK_CELLS; i++)
            owner[i] = kmap_owner(cd->owner[i]);
        kmap_put(&b, owner, sizeof(owner));
        kmap_put(&b, cd->texture, WG_CHUNK_CELLS);
        chunks++;
        const int64_t ox = (int64_t)cx * WG_CHUNK * STL_PER_SLB, oy = (int64_t)cy * WG_CHUNK * STL_PER_SLB;
        for (int t = 0; t < cd->thing_count; t++)
        {
            const struct WorldThing *wt = &cd->things[t];
            kmap_thing(&tb, ox + wt->x / COORD_PER_STL, oy + wt->y / COORD_PER_STL, wt->oclass, wt->model,
                kmap_owner(wt->owner), wt->level);
            things++;
        }
    }
    free(cd);
    free(keys);
    if (!b.err)
        memcpy(b.p + count_at, &chunks, 4);
    /* the things: the loaded ground's (creatures, objects, traps, doors), then the stored records' */
    static const ThingClass kclasses[] = {TCls_Creature, TCls_Object, TCls_Trap, TCls_Door};
    struct KmapBuf lb;
    memset(&lb, 0, sizeof(lb));
    int32_t live_things = 0;
    for (size_t c = 0; c < sizeof(kclasses) / sizeof(kclasses[0]); c++)
    {
        const struct StructureList *list = get_list_for_thing_class(kclasses[c]);
        long guard = 0;
        for (ThingIndex ti = list->index; (ti > 0) && (guard++ <= (long)THINGS_COUNT);)
        {
            const struct Thing *thing = thing_get(ti);
            if (thing_is_invalid(thing))
                break;
            ti = thing->next_of_class;
            if (!thing_exists(thing) || thing_is_picked_up(thing) || ((thing->alloc_flags & TAlF_IsInLimbo) != 0))
                continue;
            const MapSubtlCoord sx = thing->mappos.x.stl.num, sy = thing->mappos.y.stl.num;
            const int64_t wsx = world_slab_x_of(sx / STL_PER_SLB) * STL_PER_SLB + sx % STL_PER_SLB;
            const int64_t wsy = world_slab_y_of(sy / STL_PER_SLB) * STL_PER_SLB + sy % STL_PER_SLB;
            uint8_t level = 0;
            if (thing->class_id == TCls_Creature)
            {
                const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
                level = creature_control_invalid(cctrl) ? 0 : (uint8_t)min((int)cctrl->exp_level + 1, 255);
            }
            kmap_thing(&lb, wsx, wsy, thing->class_id, (uint16_t)thing->model, (uint8_t)thing->owner, level);
            live_things++;
        }
    }
    kmap_i32(&b, live_things + things);
    if (!lb.err && (lb.len > 0))
        kmap_put(&b, lb.p, lb.len);
    if (!tb.err && (tb.len > 0))
        kmap_put(&b, tb.p, tb.len);
    free(lb.p);
    free(tb.p);
    /* the names of the creature and object models */
    kmap_i32(&b, game.conf.crtr_conf.model_count);
    for (ThingModel m = 0; m < game.conf.crtr_conf.model_count; m++)
        kmap_str(&b, creature_code_name(m));
    kmap_i32(&b, game.conf.object_conf.object_types_count);
    for (ThingModel m = 0; m < game.conf.object_conf.object_types_count; m++)
        kmap_str(&b, object_code_name(m));
    TbBool ok = !b.err;
    if (ok)
    {
        char tmp[2048];
        snprintf(tmp, sizeof(tmp), "%s.tmp", path);
        FILE *f = fopen(tmp, "wb");
        ok = (f != NULL) && (fwrite(b.p, 1, b.len, f) == b.len);
        if (f != NULL)
            fclose(f);
        if (ok)
        {
            remove(path);
            ok = (rename(tmp, path) == 0);
        }
        if (!ok)
            remove(tmp);
    }
    if (ok)
        SYNCLOG("World: Keeper Map: %d chunks and %d things written (%lu KB)", (int)chunks, (int)(live_things + things),
            (unsigned long)(b.len / 1024));
    else
        WARNLOG("World: Keeper Map: %s could not be written", path);
    free(b.p);
    return ok;
}

/** Every 10 turns: the Keeper Map app asked for the world (save/keepermap.req). */
static void kmap_poll(void)
{
    if ((game.play_gameturn % 10) != 0)
        return;
    char req[2048];
    snprintf(req, sizeof(req), "%s", prepare_file_path(FGrp_Save, "keepermap.req"));
    FILE *f = fopen(req, "rb");
    if (f == NULL)
        return;
    fclose(f);
    remove(req);
    kmap_write(prepare_file_path(FGrp_Save, "keepermap.dat"));
}

void world_process_turn(void)
{
    if (!W.active)
    {
        world_keeper_ai_turn(); /* (a normal level: only with its test switch KFX_KAI_CLASSIC) */
        return;
    }
    kmap_poll();
    world_autosave_poll(); /* the dawn autosave is written on its own thread: says how it went, once it is written */
    world_spread_abilities();
    if (W.first_turn_pending && game.play_gameturn <= 1)
    {
        W.first_turn_pending = false;
        world_first_turn();
    }
    if (dm_room.active && dm_room.loading) {
        for (int i = 0; i < dm_room.roster.count; ++i)
            for (int j = 0; j < i; ++j)
                if (dm_room.roster.member[i].team == dm_room.roster.member[j].team)
                    coop_apply(dm_player(i),dm_player(j));
    }
    world_vfog_look();
    world_grade_server_turn(); /* (the biome under each keeper's view, for joined games: they lack the seed) */
    slot_identity_server_turn(); /* (and each slot's keeper: they lack the keeper list) */
    first_objective_boxes(); /* (D73: a joined keeper's start objective) */
    if (W.rebind_hearts)
    {
        W.rebind_hearts = false;
        bind_hearts();
        update_creature_limit(); /* Replace legacy army limits before the next periodic Portal check. */
        /* saves from before chunks that come in were explored as at a level start: the loaded chunks get it now */
        int explored = 0;
        liqsnd_made_lava = liqsnd_made_water = 0;
        if (world_paged)
        {
            for (struct WorldPage *pg = wp_first(); pg != NULL; pg = pg->next)
            {
                liqsnd_loaded_chunk((int32_t)floor_div(world_slab_x_of((int64_t)pg->cx * WORLD_CHUNK_SLABS), WG_CHUNK),
                    (int32_t)floor_div(world_slab_y_of((int64_t)pg->cy * WORLD_CHUNK_SLABS), WG_CHUNK),
                    (MapSlabCoord)pg->cx * WORLD_CHUNK_SLABS, (MapSlabCoord)pg->cy * WORLD_CHUNK_SLABS); /* liquid sounds */
                explored += explore_like_level_start((MapSlabCoord)pg->cx * WORLD_CHUNK_SLABS, (MapSlabCoord)pg->cy * WORLD_CHUNK_SLABS);
                panel_map_update((MapSubtlCoord)pg->cx * CHUNK_STL, (MapSubtlCoord)pg->cy * CHUNK_STL, CHUNK_STL, CHUNK_STL);
            }
        } else
        {
            for (int lcy = 0; lcy < WORLD_WINDOW_CHUNKS; lcy++)
                for (int lcx = 0; lcx < WORLD_WINDOW_CHUNKS; lcx++)
                {
                    liqsnd_loaded_chunk(W.origin_cx + lcx, W.origin_cy + lcy, window_chunk_slab(lcx), window_chunk_slab(lcy));
                    explored += explore_like_level_start(window_chunk_slab(lcx), window_chunk_slab(lcy));
                }
            panel_map_update(0, 0, game.map_subtiles_x, game.map_subtiles_y);
        }
        SYNCLOG("World: liquid sounds after the load: %d lava and %d dripping water generators made on the loaded ground",
            liqsnd_made_lava, liqsnd_made_water);
        liqsnd_made_lava = liqsnd_made_water = 0;
        if (explored > 0)
            SYNCLOG("World: %d slabs of the loaded chunks explored as at a level start (rock, gold, gems, portals)", explored);
    }
    if ((game.play_gameturn % 16) == 0)
    {
        update_keepers();
        update_portals();
        keep_essential_positions();
    }
    if (dm_is_match(dm_live_profile())) {
        dm_check_hearts();
        dm_report_turn();
    }
    if ((game.play_gameturn % 64) == 3)
        coop_keep();
    if ((game.play_gameturn % 64) == 5)
        swap_reveal_map_boxes();
    world_coop_refresh();
    /* (this machine's part of the turn: world_local_turn, from game_update.cpp) */
    world_mapdrag_hook();
    world_holdtest_hook();
    world_vlordtest_hook();
    world_sahtest_hook();
    world_handpick_hook();
    world_mapedge_hook();
    world_mapzoom_hook();
    world_fighttest_hook();
    world_wolf_test();
    world_loremap_hook();
    world_progress_turn();
    undead_turn();
    vault_turn();
    world_keeper_ai_turn(); /* the enemy keepers' brain */
    world_rivals_turn(); /* rival pairs: their war kept going, their truces */
    world_consecrate_turn(); /* Monks' Consecrated Ground: its flames, its end */
    world_resurrect_turn(); /* Monks' Resurrection: casts, orbs landing */
    world_keepsake_turn(); /* Keepsakes diamonds (only the test switch for now) */
    residence_turn();
    world_caretaker_turn(); /* away players' dungeons: the gold held */
    world_attract_turn(); /* the launcher's background: its battles and camera */
    coop_upkeep(); /* party dungeons: defeats, deleted seats freed, unplayed ones deleted */
    server_admin_turn(); /* a dedicated server's console: play time, status */
    world_open_hook();
    world_testlose_hook();
    world_testheart_hook();
    world_spawntest_hook();
    world_testportal_hook();
    world_testoutpost_hook();
    world_setpiece_test_turn(); /* test hook KFX_WORLD_TESTSETPIECE */
    world_setpiece_reveal_turn(); /* test switch KFX_WORLD_SETPIECEREVEAL */
    world_seek_turn();
    world_setpieces_turn(); /* the set pieces' own map scripts */
    world_teststrong_hook();
    world_testbox_hook();
    world_treasurytest_hook();
    world_testfreeze_hook();
    world_testliquid_hook();
    world_daynight_turn();
    world_wild_turn();
    world_ice_turn();
    world_circles_turn();
    keepers_alone_turn();
    world_sword_turn();
    world_misdeeds_turn();
    world_pentagram_turn(); /* the Pentagram's skills that keep time */
    world_reaper_turn(); /* the Heart's Reaper while he is out */
    world_outposts_turn();
    world_testgold();
    world_testfollow();
    world_tagdig();
    world_explore_hook();
    world_sendimp();
    world_profkeepers();
    world_pools_test();
    world_profcreatures();
    world_b3_test();
    world_train_test();
    world_ruletest_server_turn(); /* test switch KFX_RULETEST: a rule test's scene and checks (after the systems' turn) */
    {
        /* test hook KFX_WORLD_RESTARTTEST="t1,t2,...": player 0 starts again (as Start again) at each of those turns */
        static const char *rt = NULL;
        static TbBool rt_read = false;
        if (!rt_read)
        {
            rt_read = true;
            rt = getenv("KFX_WORLD_RESTARTTEST");
        }
        for (const char *q = rt; (q != NULL) && (*q != 0); q = strchr(q, ',') ? strchr(q, ',') + 1 : NULL)
            if ((GameTurn)atol(q) == game.play_gameturn)
            {
                char why[128] = "";
                const TbBool ok = world_seat_reset(PLAYER0, why, sizeof(why));
                SYNCLOG("World restarttest: player 0 starts again: %s %s", ok ? "ok" : "refused", why);
            }
    }
    world_statehash();
    world_assist_hook();
    world_aih_turn(); /* (test switch KFX_AIH: the AI harness's lines) */
    {
        /* test hook: KFX_WORLD_FASTFORWARD=n runs n turns per drawn frame, as fast as the machine allows (pacing
           only, nothing synced) - a measure of how many turns a second the simulation alone can do */
        static int fast = -1;
        if (fast < 0)
        {
            const char *v = getenv("KFX_WORLD_FASTFORWARD");
            fast = (v != NULL) ? max(0, min(atoi(v), GAME_FAST_FORWARD_MAX)) : 0;
        }
        if ((fast > 0) && (local_state.fast_forward != fast))
            local_state.fast_forward = fast;
    }
    if (world_paged)
    {
        world_autoshift(); /* test hook: only its save, load and quit steps do anything here */
        wrb_current(); /* this turn's counted budgets (replays stay in step) */
        WORLD_PROF(WPS_Chunks, chunk_manager_turn()); /* no window to shift: chunks come and go */
        wrb_plan_next();
        return;
    }
    if (world_autoshift())
        return;
    if (game.play_gameturn < W.last_shift_turn + 8)
        return;
    MapSlabCoord vx, vy;
    if (!view_slab(&vx, &vy))
        return;
    int lcx = (int)floor_div(vx - 1, WORLD_CHUNK_SLABS), lcy = (int)floor_div(vy - 1, WORLD_CHUNK_SLABS);
    int dcx = 0, dcy = 0;
    if (lcx < WORLD_SHIFT_MARGIN_CHUNKS) dcx = -WORLD_SHIFT_CHUNKS;
    else if (lcx >= WORLD_WINDOW_CHUNKS - WORLD_SHIFT_MARGIN_CHUNKS) dcx = WORLD_SHIFT_CHUNKS;
    if (lcy < WORLD_SHIFT_MARGIN_CHUNKS) dcy = -WORLD_SHIFT_CHUNKS;
    else if (lcy >= WORLD_WINDOW_CHUNKS - WORLD_SHIFT_MARGIN_CHUNKS) dcy = WORLD_SHIFT_CHUNKS;
    if ((dcx != 0) || (dcy != 0))
        SYNCLOG("World: view at engine slab (%d,%d), window chunk (%d,%d)", (int)vx, (int)vy, lcx, lcy);
    /* one axis per shift; the other one follows a few turns later */
    if (dcx != 0)
    {
        if (shift_window(dcx, 0))
            return;
    }
    if (dcy != 0)
        shift_window(0, dcy);
}

void world_level_end(void)
{
    world_autosave_finish(); /* (an autosave still being written on its own thread is this world's) */
    memset(first_objective_box_at, 0, sizeof(first_objective_box_at)); /* (this world's: 2026-12-09, audit 07-1) */
    SaveManager_SetWorldSlot(-1);
    SaveManager_DropSnapshot();
    nav_level_end(); /* the navigation mesh was this world's: init_navigation builds the next level's */
    abilities_spread = false; /* the next world (or a load) spreads them again */
    cm_load_n = cm_load_i = cm_freeze_n = cm_freeze_i = 0; /* the chunk manager's queued work was this world's */
    cm_soon_n = 0;
    start_coming_n = 0;
    stamp_src_n = stamp_src_next = 0; /* the start's chunks kept for the stamps were this world's generator's */
    book_starts_forget();             /* and so were the starts' nearest reward caves */
    area_next_full = 0;
    gold_dirty = false;
    gold_next = 0;
    memset(seat_tokens, 0, sizeof(seat_tokens)); /* a new world's seats have no owners yet (a load sets them after) */
    coop_clear();
    coop_seats_clear();
    ambient_sound_stop();
    world_faction_pick_reset();
    roomspace_dig_undo_reset();
    world_ice_reset();
    netstate_level_end();
    world_progress_level_end();
    world_hand_reset(); /* the slaps' hurries were this world's */
    world_pentagram_screen_close(); /* (open as the world ended - a drop, a kick, a defeat: the game's sound stayed at 0
                                       and the screen came up in the next world; audit 2026-11-28) */
    world_extras_reset();
    world_levels_reset();
    world_perks_reset();
    world_caretaker_reset();
    world_outposts_reset();
    world_daynight_level_end();
    world_colours_reset();
    peek_cache_drop();
    if (world_paged)
        wp_set_paged(false);
    wga_stop();
    if (W.gen != NULL)
        wg_world_destroy(W.gen);
    table_free(&W.store);
    table_free(&W.memory);
    world_memory_gen++;
    table_free(&cm_wanted);
    free(W.portals);
    memset(&W, 0, sizeof(W));
}

/******************************************************************************/
/* Minimap */

/* A joined machine (single player's built-in server too) holds only the pages its server sends - the ground near it -
   and dropped each one whole, minimap codes and all: the minimap showed a square of the near ground and nothing of
   what the keeper had seen beyond (players' report, 2026-12-11). The machine playing the world keeps such a memory
   when it unloads a chunk (above); a joined machine now keeps one of each page it is told to drop. */
void world_memory_remember_page(int32_t pcx, int32_t pcy, const unsigned short *panel)
{
    if (!W.active || !world_paged || (panel == NULL))
        return;
    TbBool any = false;
    for (int i = 0; i < CHUNK_STL_CELLS; i++)
    {
        if (panel[i] != 0)
        {
            any = true;
            break;
        }
    }
    if (!any)
        return;
    /* (a page and a memory chunk are both 16 slabs; world slab 0 is engine slab WP_ORIGIN_SLB, a whole page) */
    const int32_t cx = pcx - (int32_t)(WP_ORIGIN_SLB / WORLD_CHUNK_SLABS);
    const int32_t cy = pcy - (int32_t)(WP_ORIGIN_SLB / WORLD_CHUNK_SLABS);
    uint16_t *codes = (uint16_t *)malloc(CHUNK_STL_CELLS * sizeof(uint16_t));
    if (codes == NULL)
        return;
    memcpy(codes, panel, CHUNK_STL_CELLS * sizeof(uint16_t));
    struct ChunkSlot *s = table_insert(&W.memory, cx, cy);
    if (s == NULL)
    {
        free(codes);
        return;
    }
    free(s->data);
    s->data = (uint8_t *)codes;
    s->len = CHUNK_STL_CELLS * sizeof(uint16_t);
    world_memory_gen++;
}

unsigned short world_minimap_code(MapSubtlCoord stl_x, MapSubtlCoord stl_y)
{
    if (!W.active)
        return 0;
    int64_t wsx = world_paged ? (int64_t)stl_x - (int64_t)WP_ORIGIN_SLB * STL_PER_SLB
                              : (int64_t)stl_x + ((int64_t)W.origin_cx * WORLD_CHUNK_SLABS - 1) * STL_PER_SLB;
    int64_t wsy = world_paged ? (int64_t)stl_y - (int64_t)WP_ORIGIN_SLB * STL_PER_SLB
                              : (int64_t)stl_y + ((int64_t)W.origin_cy * WORLD_CHUNK_SLABS - 1) * STL_PER_SLB;
    int64_t cx = floor_div(wsx, CHUNK_STL), cy = floor_div(wsy, CHUNK_STL);
    static int32_t last_cx = 0x7FFFFFFF, last_cy = 0x7FFFFFFF;
    static const uint16_t *last = NULL;
    static uint32_t last_gen = 0xFFFFFFFF;
    if ((cx != last_cx) || (cy != last_cy) || (last_gen != world_memory_gen))
    {
        struct ChunkSlot *s = table_find(&W.memory, (int32_t)cx, (int32_t)cy);
        last = (s != NULL) ? (const uint16_t *)s->data : NULL;
        last_cx = (int32_t)cx;
        last_cy = (int32_t)cy;
        last_gen = world_memory_gen;
    }
    if (last == NULL)
        return 0;
    int lx = (int)(wsx - cx * CHUNK_STL), ly = (int)(wsy - cy * CHUNK_STL);
    return last[ly * CHUNK_STL + lx];
}

/******************************************************************************/
/* For the keepers' brain (world_keeper_ai.c) */

/* Rival pairs (world_rivals.c): what the generator says of each keeper on record, looked up once (generator version
   9 on; older worlds have none). */
struct KeeperRivalMemo {
    uint64_t seed;
    int32_t cx, cy;
    uint8_t known, which, kind;
    struct WgStructId rival_id;
    int64_t rival_hx, rival_hy, field_x, field_y;
    int32_t field_half, field_width;
};
static struct KeeperRivalMemo keeper_rival_memo[WORLD_MAX_KEEPERS];

static const struct KeeperRivalMemo *keeper_rival_memo_of(int k)
{
    struct KeeperRivalMemo *m = &keeper_rival_memo[k];
    const struct WorldKeeper *wk = &W.keepers[k];
    if (m->known && (m->seed == W.seed) && (m->cx == wk->id.start_cx) && (m->cy == wk->id.start_cy))
        return m;
    memset(m, 0, sizeof(*m));
    m->known = 1;
    m->seed = W.seed;
    m->cx = wk->id.start_cx;
    m->cy = wk->id.start_cy;
    if ((W.gen == NULL) || (wg_world_version(W.gen) < WG_RIVALS_FROM_VERSION))
        return m;
    struct WgStructRef refs[8];
    const int n = wg_structures_in(W.gen, wk->heart_x, wk->heart_y, wk->heart_x, wk->heart_y, 1u << WgT_Keeper, refs, 8);
    for (int i = 0; (i < n) && (i < 8); i++)
        if (refs[i].rival && (refs[i].id.start_cx == wk->id.start_cx) && (refs[i].id.start_cy == wk->id.start_cy))
        {
            m->which = refs[i].rival;
            m->kind = refs[i].field_kind;
            m->rival_id = refs[i].rival_id;
            m->rival_hx = refs[i].rival_heart_x;
            m->rival_hy = refs[i].rival_heart_y;
            m->field_x = refs[i].field_x;
            m->field_y = refs[i].field_y;
            m->field_half = refs[i].field_half;
            m->field_width = refs[i].field_width;
        }
    return m;
}

/** The record of keeper k's rival, or -1 (no pair, or its rival not on record). */
static int keeper_rival_index(int k)
{
    const struct KeeperRivalMemo *m = keeper_rival_memo_of(k);
    return m->which ? keeper_index(&m->rival_id) : -1;
}

TbBool world_keeper_rival(PlayerNumber plyr_idx, struct WorldKeeperRival *out)
{
    if (!W.active || (plyr_idx < 0))
        return false;
    const int k = keeper_in_slot(plyr_idx, true);
    if (k < 0)
        return false;
    const struct WorldKeeper *wk = &W.keepers[k];
    const struct KeeperRivalMemo *m = keeper_rival_memo_of(k);
    if (!m->which)
        return false;
    if (out != NULL)
    {
        memset(out, 0, sizeof(*out));
        out->index = k;
        out->rival_index = keeper_index(&m->rival_id);
        out->rival = PLAYER_NONE;
        out->active = (wk->state == WKSt_Active);
        if (out->rival_index >= 0)
        {
            const struct WorldKeeper *rk = &W.keepers[out->rival_index];
            if ((rk->slot >= 0) && rk->set_up && (rk->state != WKSt_Destroyed))
                out->rival = rk->slot;
            out->rival_active = (rk->state == WKSt_Active);
        }
        out->which = m->which;
        out->field_kind = m->kind;
        out->heart_x = wk->heart_x;
        out->heart_y = wk->heart_y;
        out->rival_heart_x = m->rival_hx;
        out->rival_heart_y = m->rival_hy;
        out->field_x = m->field_x;
        out->field_y = m->field_y;
        out->field_half = m->field_half;
        out->field_width = m->field_width;
        out->pair_cx = (m->which == 1) ? wk->id.start_cx : m->rival_id.start_cx;
        out->pair_cy = (m->which == 1) ? wk->id.start_cy : m->rival_id.start_cy;
    }
    return true;
}

/* A partial garrison during streaming cannot certify the last death.
 * Gargantuan Black castles (>128 slabs per side, e.g. 120x300) exceed the active streaming
 * window, so certify that the 64-slab Heart Sanctum region around the heart is fully loaded. */
TbBool world_castle_loaded(int k)
{
    if (k < 0 || k >= W.keeper_count) return false;
    const struct WorldKeeper *wk = &W.keepers[k];
    int64_t x1 = wk->bbox_x1, y1 = wk->bbox_y1, x2 = wk->bbox_x2, y2 = wk->bbox_y2;
    if ((x2 - x1 > 128) || (y2 - y1 > 128))
    {
        x1 = max(x1, wk->heart_x - 32);
        x2 = min(x2, wk->heart_x + 32);
        y1 = max(y1, wk->heart_y - 32);
        y2 = min(y2, wk->heart_y + 32);
    }
    for (int64_t cy = floor_div(y1, WG_CHUNK); cy <= floor_div(y2, WG_CHUNK); cy++)
        for (int64_t cx = floor_div(x1, WG_CHUNK); cx <= floor_div(x2, WG_CHUNK); cx++)
        {
            MapSlabCoord x, y;
            if (!world_engine_slab(cx * WG_CHUNK, cy * WG_CHUNK, &x, &y)) return false;
        }
    return true;
}

TbBool world_keeper_of_player(PlayerNumber plyr_idx, struct WorldKeeperInfo *out)
{
    if (!W.active)
        return false;
    const int k = keeper_in_slot(plyr_idx, true);
    if (k < 0)
        return false;
    const struct WorldKeeper *wk = &W.keepers[k];
    if (out != NULL)
    {
        out->index = k;
        /* (splitmix64 of its start chunk and the world's seed) */
        uint64_t h = (uint64_t)world_seed() ^ ((uint64_t)(uint32_t)wk->id.start_cx << 32) ^ (uint64_t)(uint32_t)wk->id.start_cy;
        h += 0x9E3779B97F4A7C15ULL;
        h = (h ^ (h >> 30)) * 0xBF58476D1CE4E5B9ULL;
        h = (h ^ (h >> 27)) * 0x94D049BB133111EBULL;
        h ^= h >> 31;
        out->id_hash = (uint32_t)(h >> 32);
        out->active = (wk->state == WKSt_Active);
        out->set_up = (wk->set_up != 0);
        out->heart_x = wk->heart_x;
        out->heart_y = wk->heart_y;
        out->threat_radius = wk->threat_radius;
        out->days_alone = (keeper_alone_since[k] > 0) ? max(0L, world_day_number() - keeper_alone_since[k]) : 0;
    }
    return true;
}

int world_portals_list(int64_t *x, int64_t *y, int *owner, int max_portals)
{
    int n = 0;
    for (int i = 0; (i < W.portal_count) && (n < max_portals); i++, n++)
    {
        x[n] = W.portals[i].x;
        y[n] = W.portals[i].y;
        owner[n] = W.portals[i].owner;
    }
    return n;
}

/******************************************************************************/
/* Full-screen map */

/* The view's centre in world slabs times PVIEW_FINE (sub-slab steps: it scrolls smoothly, pixel by pixel) */
#define PVIEW_FINE 256
static int64_t pview_x, pview_y;
static TbBool pview_valid;
static TbClockMSec pview_last_used;
static TbBool pview_gliding;            /* moving by itself towards pview_to_x/y (a battle) */
static int64_t pview_to_x, pview_to_y;
static TbBool zoom_jumped;

static MapSlabCoord clamp_slab16(int64_t v)
{
    /* slab coordinates are 32-bit now (they were 16-bit); paged positions are about a million */
    return (MapSlabCoord)max(-0x3FFFFFFF, min(v, 0x3FFFFFFF));
}

static int64_t pview_fine_of_slab(int64_t wslab)
{
    return wslab * PVIEW_FINE + PVIEW_FINE / 2; /* the slab's middle */
}

/** The view's centre, set up on the camera when the map was just opened (not used for a moment). */
static void pview_check(void)
{
    const TbClockMSec now = LbTimerClock();
    if (!pview_valid || (now - pview_last_used > 400))
    {
        /* the map was just opened: start on the camera */
        struct UserState *ustate = get_user_state(get_my_user());
        int64_t hx, hy;
        local_home_slab(&hx, &hy);
        MapSlabCoord ex = engine_slab_x(hx), ey = engine_slab_y(hy);
        if (!world_paged)
        {
            ex = game.map_tiles_x / 2;
            ey = game.map_tiles_y / 2;
        }
        if (ustate != NULL)
        {
            ex = coord_slab(ustate->dungeon_camera.x);
            ey = coord_slab(ustate->dungeon_camera.y);
        }
        pview_x = pview_fine_of_slab(world_slab_x_of(ex));
        pview_y = pview_fine_of_slab(world_slab_y_of(ey));
        pview_valid = true;
        pview_gliding = false;
    }
    pview_last_used = now;
}

static int64_t dm_limit_view(int64_t centre, int start, int side, long pixels, long block)
{
    const int64_t half = (int64_t)pixels * PVIEW_FINE / (2 * block);
    const int64_t lo = (int64_t)start * PVIEW_FINE + half;
    const int64_t hi = (int64_t)(start+side) * PVIEW_FINE - half;
    return max(lo, min(hi, centre));
}

void world_parchment_view(long width, long height, long block, MapSlabCoord *slb_x, MapSlabCoord *slb_y,
    long *off_x, long *off_y)
{
    pview_check();
    if (block < 1)
        block = 1;
    const struct DmArena *a = dm_current_arena();
    if (a) {
        /* Arena offsets are relative to the original host Heart, even on clients. */
        const int left = DmHome + a->left, top = DmHome + a->top;
        pview_x = dm_limit_view(pview_x,left,a->side,width,block);
        pview_y = dm_limit_view(pview_y,top,a->side,height,block);
        if (pview_gliding) {
            pview_to_x = dm_limit_view(pview_to_x,left,a->side,width,block);
            pview_to_y = dm_limit_view(pview_to_y,top,a->side,height,block);
        }
    }
    /* the top left corner, width/2 and height/2 pixels from the centre */
    const int64_t tl_x = pview_x - (int64_t)width * PVIEW_FINE / (2 * block);
    const int64_t tl_y = pview_y - (int64_t)height * PVIEW_FINE / (2 * block);
    const int64_t sx = floor_div(tl_x, PVIEW_FINE), sy = floor_div(tl_y, PVIEW_FINE);
    *slb_x = clamp_slab16(engine_slab_x(sx));
    *slb_y = clamp_slab16(engine_slab_y(sy));
    *off_x = (long)((tl_x - sx * PVIEW_FINE) * block / PVIEW_FINE);
    *off_y = (long)((tl_y - sy * PVIEW_FINE) * block / PVIEW_FINE);
}

void world_parchment_view_origin(MapSlabCoord *slb_x, MapSlabCoord *slb_y)
{
    struct TbRect area;
    const long block = get_parchment_map_area_rect(&area);
    long off_x, off_y;
    world_parchment_view(area.right - area.left, area.bottom - area.top, block, slb_x, slb_y, &off_x, &off_y);
}

/** Test hook (KFX_WORLD_SHOTS "m"): the open parchment map shows this world slab (local view only). */
static void world_parchment_look_at(int64_t wx, int64_t wy)
{
    pview_x = pview_fine_of_slab(wx);
    pview_y = pview_fine_of_slab(wy);
    pview_valid = true;
    pview_gliding = false;
    pview_last_used = LbTimerClock();
}

/** The local player's heart in world slabs: player 0's is the world home; a network seat's heart is kept loaded (the
 *  chunks round every human heart are wanted), so its thing gives it. Local presentation only. */
static void local_home_slab(int64_t *wx, int64_t *wy)
{
    *wx = W.home_x;
    *wy = W.home_y;
    if ((my_player_number >= PLAYERS_COUNT) || (my_player_number == PLAYER_GOOD) || (my_player_number == PLAYER_NEUTRAL))
        return; /* a spectator */
    if ((my_player_number == PLAYER0) && !seat_has_stamp(PLAYER0) && (world_migrate_state(PLAYER0) == WMig_None) &&
        !game.world_migration[PLAYER0].moved)
        return; /* player 0 at the level's start (its Heart where it began; Move The Heart: where it is now) */
    const struct Thing *heartng = find_players_dungeon_heart(my_player_number);
    if (!thing_exists(heartng))
        return;
    *wx = world_slab_x_of(coord_slab(heartng->mappos.x.val));
    *wy = world_slab_y_of(coord_slab(heartng->mappos.y.val));
}

void world_parchment_centre_on(int64_t wx, int64_t wy)
{
    world_parchment_look_at(wx, wy);
}

void world_parchment_scroll_fine(int64_t dx, int64_t dy)
{
    pview_check();
    pview_x += dx;
    pview_y += dy;
    pview_gliding = false; /* the player took over */
}

void world_parchment_scroll(int dx_slabs, int dy_slabs)
{
    world_parchment_scroll_fine((int64_t)dx_slabs * PVIEW_FINE, (int64_t)dy_slabs * PVIEW_FINE);
}

static void pview_glide_to(int64_t fx, int64_t fy)
{
    pview_check();
    pview_to_x = fx;
    pview_to_y = fy;
    pview_gliding = true;
}

void world_parchment_home(void)
{
    int64_t hx, hy;
    local_home_slab(&hx, &hy);
    world_parchment_centre_on(hx, hy);
}

void world_parchment_glide_to_subtile(MapSubtlCoord stl_x, MapSubtlCoord stl_y)
{
    const int64_t sx = floor_div(stl_x, STL_PER_SLB), sy = floor_div(stl_y, STL_PER_SLB);
    const int64_t in_x = stl_x - sx * STL_PER_SLB, in_y = stl_y - sy * STL_PER_SLB; /* the subtile within its slab */
    pview_glide_to(world_slab_x_of(sx) * PVIEW_FINE + (in_x * 2 + 1) * PVIEW_FINE / (2 * STL_PER_SLB),
        world_slab_y_of(sy) * PVIEW_FINE + (in_y * 2 + 1) * PVIEW_FINE / (2 * STL_PER_SLB));
}

void world_parchment_glide(float seconds)
{
    if (!pview_gliding)
        return;
    pview_check();
    /* most of the way in a fifth of a second, whatever the distance */
    const float k = 1.0f - expf(-seconds / 0.06f);
    const int64_t dx = pview_to_x - pview_x, dy = pview_to_y - pview_y;
    if ((llabs(dx) <= 2) && (llabs(dy) <= 2))
    {
        pview_x = pview_to_x;
        pview_y = pview_to_y;
        pview_gliding = false;
        return;
    }
    pview_x += (int64_t)((double)dx * k);
    pview_y += (int64_t)((double)dy * k);
}

TbBool world_parchment_heart(MapSlabCoord *slb_x, MapSlabCoord *slb_y)
{
    if (!W.active)
        return false;
    int64_t hx, hy;
    local_home_slab(&hx, &hy);
    *slb_x = clamp_slab16(engine_slab_x(hx));
    *slb_y = clamp_slab16(engine_slab_y(hy));
    return true;
}

TbBool world_zoom_from_map(int user, int32_t *stl_x, int32_t *stl_y)
{
    zoom_jumped = false;
    if (!W.active)
        return false;
    if (world_paged)
        return false; /* no window to move: the camera goes anywhere (only creatures load chunks) */
    const int32_t lo = STL_PER_SLB, hix = game.map_subtiles_x - STL_PER_SLB, hiy = game.map_subtiles_y - STL_PER_SLB;
    if ((*stl_x >= lo) && (*stl_x < hix) && (*stl_y >= lo) && (*stl_y < hiy))
        return false;
    /* centre the window on the chunk that was clicked */
    int64_t wx = world_slab_x_of(floor_div(*stl_x, STL_PER_SLB));
    int64_t wy = world_slab_y_of(floor_div(*stl_y, STL_PER_SLB));
    int dcx = (int)(floor_div(wx, WORLD_CHUNK_SLABS) - WORLD_WINDOW_CHUNKS / 2 - W.origin_cx);
    int dcy = (int)(floor_div(wy, WORLD_CHUNK_SLABS) - WORLD_WINDOW_CHUNKS / 2 - W.origin_cy);
    if (!shift_window(dcx, dcy))
    {
        SYNCLOG("World: the map jump to world slab (%ld,%ld) is blocked by an awake keeper", (long)wx, (long)wy);
        return false;
    }
    *stl_x -= dcx * WORLD_CHUNK_SUBTILES;
    *stl_y -= dcy * WORLD_CHUNK_SUBTILES;
    zoom_jumped = true;
    SYNCLOG("World: jumped to world slab (%ld,%ld) from the map", (long)wx, (long)wy);
    return true;
}


void world_after_zoom_from_map(int user)
{
    if (!zoom_jumped)
        return;
    zoom_jumped = false;
    /* The local camera reads its own copy of the packet (the packet history, also what replays keep), with
     * the subtile from before the jump; it is put right at the end of this game turn, the zoom as that machine's view has
     * it (the camera cue: every user's, a joined one's too; local_screen_turns, the layer split's stage 3). */
    user_camera_jump(user, CJmp_KeepZoom);
}

/******************************************************************************/
/* Saves */

/** The extras: each system that has something to keep writes one tagged record. */
struct WorldExtra {
    uint32_t tag;
    size_t (*size)(void);
    void (*save)(uint8_t *buf);
    TbBool (*load)(const uint8_t *buf, size_t len);
    void (*reset)(void);
};
/******************************************************************************/
/* Dig marks anywhere (the user, 2026-12-02: "Allow Players and ai to highlight for digging anywhere. If the slab is valid
   for digging, then should not pose a big deal"; "when the chunk loads and the highlights turn out to be on Impenetrable
   walls or anything that can't be dug, clear them"): a mark on ground that is not loaded is held here by world slab and
   owner (tag_blocks_for_digging_in_area / untag_..., map_blocks.c) and put on the map when its chunk loads, if the slab
   can be dug then; when a chunk loads, every keeper's mark in it on what can't be dug (rock, lava, ...; gems are mined)
   is taken off. Marks on loaded ground that unloads go with the chunk's record as before. Saved (DGM1). */
#define WORLD_DIGMARKS_MAX 16384
struct WorldDigMark
{
    int64_t wx, wy;
    uint8_t owner, used;
};
static struct WorldDigMark wdm[WORLD_DIGMARKS_MAX];
static int wdm_top;   /* entries in use lie below this */
static int wdm_count; /* entries in use */

TbBool world_slab_loaded(MapSlabCoord slb_x, MapSlabCoord slb_y)
{
    if (!W.active || !world_paged)
        return true;
    return (wp_page_of_slab(slb_x, slb_y) != NULL);
}

TbBool world_dig_mark_unloaded(MapSlabCoord slb_x, MapSlabCoord slb_y, PlayerNumber plyr_idx, TbBool add)
{
    if (world_slab_loaded(slb_x, slb_y) || (plyr_idx < 0) || (plyr_idx >= PLAYERS_MAX))
        return false;
    int64_t wx, wy;
    world_slab_to_world(slb_x, slb_y, &wx, &wy);
    int free_i = -1;
    for (int i = 0; i < wdm_top; i++)
    {
        if (!wdm[i].used)
        {
            if (free_i < 0)
                free_i = i;
            continue;
        }
        if ((wdm[i].wx == wx) && (wdm[i].wy == wy) && (wdm[i].owner == (uint8_t)plyr_idx))
        {
            if (!add)
            {
                wdm[i].used = 0;
                wdm_count--;
            }
            return true;
        }
    }
    if (!add)
        return true;
    if (free_i < 0)
    {
        if (wdm_top >= WORLD_DIGMARKS_MAX)
            return true; /* (full: the mark is lost, as one on rock would be) */
        free_i = wdm_top++;
    }
    wdm[free_i].wx = wx;
    wdm[free_i].wy = wy;
    wdm[free_i].owner = (uint8_t)plyr_idx;
    wdm[free_i].used = 1;
    wdm_count++;
    return true;
}

TbBool world_dig_mark_held(MapSlabCoord slb_x, MapSlabCoord slb_y, PlayerNumber plyr_idx)
{
    if ((wdm_count == 0) || world_slab_loaded(slb_x, slb_y))
        return false;
    int64_t wx, wy;
    world_slab_to_world(slb_x, slb_y, &wx, &wy);
    for (int i = 0; i < wdm_top; i++)
        if (wdm[i].used && (wdm[i].wx == wx) && (wdm[i].wy == wy) && (wdm[i].owner == (uint8_t)plyr_idx))
            return true;
    return false;
}

/** Can a dig mark stay on this loaded slab? Anything that can be dug, and gems (mined). */
static TbBool wdm_diggable(MapSlabCoord x, MapSlabCoord y)
{
    const struct SlabMap *slb = get_slabmap_block(x, y);
    if (slabmap_block_invalid(slb))
        return false;
    if (slb->kind == SlbT_GEMS)
        return true;
    const struct SlabConfigStats *st = get_slab_stats(slb);
    return (st != NULL) && st->is_diggable;
}

TbBool world_check_dig_task(PlayerNumber p, MapSubtlCoord x, MapSubtlCoord y)
{
    if (!world_mode_active())
        return true;
    const struct SlabMap *slb = get_slabmap_block(subtile_slab(x), subtile_slab(y));
    if (!slabmap_block_invalid(slb) && slab_kind_is_fortified_wall(slb->kind) &&
        (slabmap_owner(slb) != p) && players_are_mutual_allies(p, slabmap_owner(slb)))
    {
        if (subtile_revealed(x, y, p))
            untag_blocks_for_digging_in_area(x, y, p);
        return false;
    }
    if (wdm_diggable(subtile_slab(x), subtile_slab(y)))
        return true;
    /* An order across fog can be recorded as MineGems even on a Portal. Keep
     * blind marks opaque until discovery, but never send an Imp to work one. */
    if (subtile_revealed(x, y, p))
        untag_blocks_for_digging_in_area(x, y, p);
    return false;
}

static void wdm_chunk_loaded(int32_t ecx, int32_t ecy)
{
    const MapSlabCoord x1 = (MapSlabCoord)ecx * WORLD_CHUNK_SLABS, y1 = (MapSlabCoord)ecy * WORLD_CHUNK_SLABS;
    const MapSlabCoord x2 = x1 + WORLD_CHUNK_SLABS - 1, y2 = y1 + WORLD_CHUNK_SLABS - 1;
    int cleared = 0, placed = 0, dropped = 0;
    /* marks already on it (from its record) on what can't be dug */
    for (PlayerNumber p = 0; (p < PLAYERS_COUNT) && (p < PLAYERS_MAX); p++)
    {
        if (!player_is_keeper(p))
            continue;
        struct Dungeon *dungeon = get_dungeon(p);
        if (dungeon_invalid(dungeon))
            continue;
        for (long i = min((long)dungeon->highest_task_number, (long)MAPTASKS_COUNT) - 1; i >= 0; i--)
        {
            const struct MapTask *mtask = &dungeon->task_list[i];
            if (mtask->kind == 0)
                continue;
            const MapSlabCoord bx = subtile_slab(stl_num_decode_x(mtask->coords)), by = subtile_slab(stl_num_decode_y(mtask->coords));
            if ((bx < x1) || (bx > x2) || (by < y1) || (by > y2) || wdm_diggable(bx, by))
                continue;
            untag_blocks_for_digging_in_area(slab_subtile(bx, 0), slab_subtile(by, 0), p);
            cleared++;
        }
    }
    /* marks held while it was away */
    for (int i = 0; (i < wdm_top) && (wdm_count > 0); i++)
    {
        if (!wdm[i].used)
            continue;
        MapSlabCoord ex, ey;
        if (!world_engine_slab(wdm[i].wx, wdm[i].wy, &ex, &ey) || (ex < x1) || (ex > x2) || (ey < y1) || (ey > y2))
            continue;
        const PlayerNumber p = wdm[i].owner;
        wdm[i].used = 0;
        wdm_count--;
        if (player_is_keeper(p) && wdm_diggable(ex, ey) && tag_blocks_for_digging_in_area(slab_subtile(ex, 0), slab_subtile(ey, 0), p))
            placed++;
        else
            dropped++;
    }
    while ((wdm_top > 0) && !wdm[wdm_top - 1].used)
        wdm_top--;
    if (cleared + placed + dropped > 0)
        SYNCLOG("World: chunk at engine slab (%d,%d) loaded: %d held dig marks placed, %d on what can't be dug dropped, %d marks "
            "on it cleared", (int)x1, (int)y1, placed, dropped, cleared);
}

static size_t world_digmarks_save_size(void)
{
    return (wdm_count == 0) ? 0 : (4 + (size_t)wdm_count * 17);
}

static void world_digmarks_save(uint8_t *buf)
{
    uint32_t n = 0;
    uint8_t *at = buf + 4;
    for (int i = 0; (i < wdm_top) && (n < (uint32_t)wdm_count); i++)
    {
        if (!wdm[i].used)
            continue;
        memcpy(at, &wdm[i].wx, 8);
        memcpy(at + 8, &wdm[i].wy, 8);
        at[16] = wdm[i].owner;
        at += 17;
        n++;
    }
    memcpy(buf, &n, 4);
}

static void residence_clear_orders(PlayerNumber p)
{
    for (int i = 0; i < wdm_top; i++)
        if (wdm[i].used && wdm[i].owner == p)
        {
            wdm[i].used = 0;
            wdm_count--;
        }
}

static void world_digmarks_reset(void)
{
    memset(wdm, 0, sizeof(wdm));
    wdm_top = 0;
    wdm_count = 0;
}

static TbBool world_digmarks_load(const uint8_t *buf, size_t len)
{
    world_digmarks_reset();
    if (len < 4)
        return false;
    uint32_t n;
    memcpy(&n, buf, 4);
    if ((n > WORLD_DIGMARKS_MAX) || (len < 4 + (size_t)n * 17))
        return false;
    const uint8_t *at = buf + 4;
    for (uint32_t i = 0; i < n; i++, at += 17)
    {
        memcpy(&wdm[i].wx, at, 8);
        memcpy(&wdm[i].wy, at + 8, 8);
        wdm[i].owner = at[16];
        wdm[i].used = (wdm[i].owner < PLAYERS_MAX) ? 1 : 0;
        wdm_count += wdm[i].used;
    }
    wdm_top = (int)n;
    return true;
}


/******************************************************************************/
/* Per-seat saved camera pose (world_x, world_y, yaw, zoom, pitch) - CAM1 */

#pragma pack(1)
struct WorldSavedCamera {
    uint8_t valid;
    int64_t world_x;
    int64_t world_y;
    int32_t yaw[2];
    int32_t zoom[2];
    int32_t pitch;
};
#pragma pack()

static struct WorldSavedCamera saved_cameras[PLAYERS_MAX];

static void residence_clear_camera(PlayerNumber p)
{
    saved_cameras[p].valid = 0;
}

void world_camera_remember_user(int user)
{
    if (!world_mode_active() || hh_guest(user))
        return;
    const struct UserState *ustate = get_user_state(user);
    if (user_state_invalid(ustate) || (ustate->player_id < 0) || (ustate->player_id >= PLAYERS_MAX))
        return;
    struct WorldSavedCamera *c = &saved_cameras[ustate->player_id];
    const int64_t slab_coords = (int64_t)STL_PER_SLB * (int64_t)COORD_PER_STL;
    c->valid = 1;
    c->world_x = (int64_t)ustate->dungeon_camera.x + world_slab_x_of(0) * slab_coords;
    c->world_y = (int64_t)ustate->dungeon_camera.y + world_slab_y_of(0) * slab_coords;
    c->yaw[0] = ustate->dungeon_camera.yaw[0] & ANGLE_MASK;
    c->yaw[1] = ustate->dungeon_camera.yaw[1] & ANGLE_MASK;
    c->zoom[0] = ustate->dungeon_camera.zoom[0];
    c->zoom[1] = ustate->dungeon_camera.zoom[1];
    c->pitch = ustate->dungeon_camera.pitch;
}

TbBool world_camera_restore_user(int user, PlayerNumber plyr_idx)
{
    if (!world_mode_active() || (plyr_idx < 0) || (plyr_idx >= PLAYERS_MAX))
        return false;
    const struct WorldSavedCamera *c = &saved_cameras[plyr_idx];
    if (!c->valid)
        return false;
    struct UserState *ustate = get_user_state(user);
    if (user_state_invalid(ustate))
        return false;
    const int64_t slab_coords = (int64_t)STL_PER_SLB * (int64_t)COORD_PER_STL;
    int64_t lx = c->world_x - world_slab_x_of(0) * slab_coords;
    int64_t ly = c->world_y - world_slab_y_of(0) * slab_coords;
    const int64_t min_c = (int64_t)COORD_PER_STL;
    const int64_t max_x = (int64_t)max(2, (int)game.map_subtiles_x - 1) * (int64_t)COORD_PER_STL;
    const int64_t max_y = (int64_t)max(2, (int)game.map_subtiles_y - 1) * (int64_t)COORD_PER_STL;
    if (lx < min_c) lx = min_c;
    if (lx > max_x) lx = max_x;
    if (ly < min_c) ly = min_c;
    if (ly > max_y) ly = max_y;
    struct DungeonCamera pose = ustate->dungeon_camera;
    pose.x = (MapCoord)lx;
    pose.y = (MapCoord)ly;
    pose.yaw[0] = c->yaw[0] & ANGLE_MASK;
    pose.yaw[1] = c->yaw[1] & ANGLE_MASK;
    if (c->zoom[0] > 0)
        pose.zoom[0] = clamp(c->zoom[0], CAMERA_ZOOM_MIN, CAMERA_ZOOM_MAX);
    if (c->zoom[1] > 0)
        pose.zoom[1] = clamp(c->zoom[1], FRONTVIEW_CAMERA_ZOOM_MIN, FRONTVIEW_CAMERA_ZOOM_MAX);
    const TbBool ext_tilt = (ustate->prefs[UPref_ExtendedCameraTilt] != 0);
    pose.pitch = clamp(c->pitch, camera_tilt_min_for(ext_tilt), camera_tilt_max_for(ext_tilt));
    ustate->dungeon_camera = pose;
    user_camera_jump(user, CJmp_Pose); /* the local camera consumes the restored pose */
    SYNCLOG("World: restored player %d camera to subtile (%d,%d), yaw (%d,%d), zoom (%d,%d)",
        (int)plyr_idx, (int)coord_subtile(pose.x), (int)coord_subtile(pose.y),
        (int)pose.yaw[0], (int)pose.yaw[1], (int)pose.zoom[0], (int)pose.zoom[1]);
    return true;
}

static void world_camera_reset(void)
{
    memset(saved_cameras, 0, sizeof(saved_cameras));
}

static size_t world_camera_save_size(void)
{
    for (NetUserId u = 0; u < MAX_NET_USERS; u++)
        world_camera_remember_user(u);
    for (int p = 0; p < PLAYERS_MAX; p++)
        if (saved_cameras[p].valid)
            return 1 + sizeof(saved_cameras);
    return 0;
}

static void world_camera_save(uint8_t *buf)
{
    for (NetUserId u = 0; u < MAX_NET_USERS; u++)
        world_camera_remember_user(u);
    buf[0] = 1;
    memcpy(buf + 1, saved_cameras, sizeof(saved_cameras));
}

static TbBool world_camera_load(const uint8_t *buf, size_t len)
{
    world_camera_reset();
    if ((len < 1 + sizeof(saved_cameras)) || (buf[0] != 1))
        return false;
    memcpy(saved_cameras, buf + 1, sizeof(saved_cameras));
    return true;
}

static void career_reset(void) { career_world = 0; }
static size_t career_size(void) { return career_world ? sizeof(career_world) : 0; }
static void career_save(uint8_t *buf) { memcpy(buf,&career_world,sizeof(career_world)); }
static TbBool career_load(const uint8_t *buf, size_t len)
{
    if (len != sizeof(career_world)) return false;
    memcpy(&career_world,buf,len);
    return true;
}

static const struct WorldExtra world_extras[] = {
    {0x31444957u, career_size, career_save, career_load, career_reset}, /* WID1 */
    {WORLD_EXTRA_GAMERULES, world_game_rules_save_size, world_game_rules_save, world_game_rules_load, world_game_rules_reset},
    {WORLD_EXTRA_WILD, world_wild_save_size, world_wild_save, world_wild_load, world_wild_reset},
    {WORLD_EXTRA_RAIDS, world_raids_extra_save_size, world_raids_extra_save, world_raids_extra_load, world_raids_extra_reset},
    {WORLD_EXTRA_THREAT, world_raids_threat_save_size, world_raids_threat_save, world_raids_threat_load, world_raids_threat_reset},
    {WORLD_EXTRA_SIEGECAMPS, world_siegecamps_save_size, world_siegecamps_save, world_siegecamps_load, world_siegecamps_reset},
    {WORLD_EXTRA_SIEGEROLES, world_siege_roles_save_size, world_siege_roles_save, world_siege_roles_load, world_siege_roles_reset},
    {WORLD_EXTRA_AMENITY, world_amenity_save_size, world_amenity_save, world_amenity_load, world_amenity_reset},
    {WORLD_EXTRA_CIRCLES, world_circles_save_size, world_circles_save, world_circles_load, world_circles_reset},
    {WORLD_EXTRA_GROWTH, world_growth_save_size, world_growth_save, world_growth_load, world_growth_reset},
    {WORLD_EXTRA_MISDEEDS, world_misdeeds_save_size, world_misdeeds_save, world_misdeeds_load, world_misdeeds_reset},
    {WORLD_EXTRA_CHAMPION, world_champion_save_size, world_champion_save, world_champion_load, world_champion_reset},
    {WORLD_EXTRA_PASTLIVES, world_pastlives_save_size, world_pastlives_save, world_pastlives_load, world_pastlives_reset},
    {WORLD_EXTRA_POOLS, world_pools_save_size, world_pools_save, world_pools_load, world_pools_reset},
    {WORLD_EXTRA_SWORD, world_sword_save_size, world_sword_save, world_sword_load, world_sword_reset},
    {WORLD_EXTRA_SEATDAYS, world_seatdays_save_size, world_seatdays_save, world_seatdays_load, world_seatdays_reset},
    {WORLD_EXTRA_BOSS, world_boss_save_size, world_boss_save, world_boss_load, world_boss_reset},
    {WORLD_EXTRA_RISEN, world_risen_save_size, world_risen_save, world_risen_load, world_risen_reset},
    {WORLD_EXTRA_STORAGE, world_storage_save_size, world_storage_save, world_storage_load, world_storage_reset},
    {WORLD_EXTRA_TRUCE, world_truce_save_size, world_truce_save, world_truce_load, world_truce_reset},
    {WORLD_EXTRA_DEFECTORS, world_defectors_save_size, world_defectors_save, world_defectors_load, world_defectors_reset},
    {WORLD_EXTRA_CRUSADE, world_crusade_save_size, world_crusade_save, world_crusade_load, world_crusade_reset},
    {WORLD_EXTRA_ALARM, world_alarm_save_size, world_alarm_save, world_alarm_load, world_alarm_reset},
    {0x31534157u, world_assist_size, world_assist_save, world_assist_load, world_assist_reset}, /* WAS1 */
    {WORLD_EXTRA_KEEPERAI, world_keeper_ai_save_size, world_keeper_ai_save, world_keeper_ai_load, world_keeper_ai_reset},
    {WORLD_EXTRA_KEEPERXP, world_keeper_ai_xp_save_size, world_keeper_ai_xp_save, world_keeper_ai_xp_load,
        world_keeper_ai_xp_reset},
    {WORLD_EXTRA_KEEPERGROW, world_keeper_ai_growth_save_size, world_keeper_ai_growth_save, world_keeper_ai_growth_load,
        world_keeper_ai_growth_reset},
    {WORLD_EXTRA_LAYOUT, world_layout_save_size, world_layout_save, world_layout_load, world_layout_reset},
    {WORLD_EXTRA_FIRES, world_watchfire_save_size, world_watchfire_save, world_watchfire_load, world_watchfire_reset},
    {WORLD_EXTRA_DARK, world_dark_save_size, world_dark_save, world_dark_load, world_dark_reset},
    {WORLD_EXTRA_RECORD, world_record_save_size, world_record_save, world_record_load, world_record_reset},
    {WORLD_EXTRA_MIGRATE, world_migrate_save_size, world_migrate_save, world_migrate_load, world_migrate_reset},
    {WORLD_EXTRA_PENTAGRAM, world_pentagram_save_size, world_pentagram_save, world_pentagram_load, world_pentagram_reset},
    {WORLD_EXTRA_FILL, world_fill_save_size, world_fill_save, world_fill_load, world_fill_reset},
    {WORLD_EXTRA_EXPEDITION, world_expedition_save_size, world_expedition_save, world_expedition_load, world_expedition_reset},
    {WORLD_EXTRA_SPAWNPORTAL, spawn_portal_save_size, spawn_portal_save, spawn_portal_load, spawn_portal_reset_all},
    {WORLD_EXTRA_RIVALS, world_rivals_save_size, world_rivals_save, world_rivals_load, world_rivals_reset},
    {0x31544C56u, vault_size, vault_save, vault_load, vault_reset}, /* VLT1 */
    {0x31445257u, ward_remains_size, ward_remains_save, ward_remains_load, ward_remains_reset}, /* WRD1 */
    {0x31444E55u, undead_save_size, undead_save, undead_load, undead_reset}, /* UND1 */
    {WORLD_EXTRA_SETPIECES, world_setpieces_save_size, world_setpieces_save, world_setpieces_load, world_setpieces_reset},
    {WORLD_EXTRA_SEEK, world_seek_size, world_seek_save, world_seek_load, world_seek_reset},
    {WORLD_EXTRA_SPSCRIPTS, world_setpiece_scripts_save_size, world_setpiece_scripts_save, world_setpiece_scripts_load,
        world_setpiece_scripts_reset},
    {WORLD_EXTRA_SPWARDS, world_setpiece_wards_save_size, world_setpiece_wards_save, world_setpiece_wards_load,
        world_setpiece_wards_reset},
    {WORLD_EXTRA_SOCIAL, world_social_save_size, world_social_save, world_social_load, world_social_reset},
    {WORLD_EXTRA_DIGMARKS, world_digmarks_save_size, world_digmarks_save, world_digmarks_load, world_digmarks_reset},
    {WORLD_EXTRA_KEEPSAKES, world_keepsake_save_size, world_keepsake_save, world_keepsake_load, world_keepsake_reset},
    {0x31504C53u, residence_size, residence_save, residence_load, residence_reset}, /* SLP1 */
    {WORLD_EXTRA_CAMERAS, world_camera_save_size, world_camera_save, world_camera_load, world_camera_reset},
};
#define WORLD_EXTRAS ((int)(sizeof(world_extras) / sizeof(world_extras[0])))

static void world_extras_reset(void)
{
    for (int i = 0; i < WORLD_EXTRAS; i++)
        world_extras[i].reset();
}

static void world_extras_write(struct RecWriter *w)
{
    uint32_t count = 0;
    for (int i = 0; i < WORLD_EXTRAS; i++)
        if (world_extras[i].size() > 0)
            count++;
    if (count == 0)
        return;
    rec_u32(w, WORLD_EXTRAS_MAGIC);
    rec_u32(w, count);
    for (int i = 0; i < WORLD_EXTRAS; i++)
    {
        const size_t n = world_extras[i].size();
        if (n == 0)
            continue;
        uint8_t *buf = (uint8_t *)malloc(n);
        if (buf == NULL)
        {
            w->err = true;
            return;
        }
        world_extras[i].save(buf);
        rec_u32(w, world_extras[i].tag);
        rec_u32(w, (uint32_t)n);
        rec_put(w, buf, (uint32_t)n);
        free(buf);
    }
}

static void rec_skip(struct RecReader *r, uint32_t n);
static uint32_t rec_get_u32(struct RecReader *r);
static uint32_t rec_peek_u32(const struct RecReader *r);

static TbBool world_extras_read(struct RecReader *r)
{
    world_extras_reset();
    if (r->bad || (r->len - r->pos < 8) || (rec_peek_u32(r) != WORLD_EXTRAS_MAGIC))
        return !r->bad;
    rec_get_u32(r);
    const uint32_t count = rec_get_u32(r);
    for (uint32_t k = 0; (k < count) && !r->bad; k++)
    {
        const uint32_t tag = rec_get_u32(r), n = rec_get_u32(r);
        if (r->bad || (n > r->len - r->pos))
        {
            r->bad = true;
            break;
        }
        for (int i = 0; i < WORLD_EXTRAS; i++)
            if (world_extras[i].tag == tag)
            {
                if (!world_extras[i].load(r->buf + r->pos, n))
                    WARNLOG("World: the saved extra %08x could not be read: left out", (unsigned)tag);
                else
                    SYNCLOG("World: loaded the extra %c%c%c%c (%u bytes)", (char)(tag & 0xFF), (char)((tag >> 8) & 0xFF),
                        (char)((tag >> 16) & 0xFF), (char)((tag >> 24) & 0xFF), (unsigned)n);
                break;
            }
        rec_skip(r, n);
    }
    return !r->bad;
}

static void blob_table(struct RecWriter *w, const struct ChunkTable *t)
{
    rec_u32(w, t->count);
    for (uint32_t i = 0; i < t->cap; i++)
    {
        const struct ChunkSlot *s = &t->slots[i];
        if (!s->used)
            continue;
        rec_put(w, &s->cx, 4);
        rec_put(w, &s->cy, 4);
        rec_u32(w, s->len);
        rec_put(w, s->data, s->len);
    }
}

static TbBool unblob_table(struct RecReader *r, struct ChunkTable *t)
{
    uint32_t n = rec_get_u32(r);
    for (uint32_t i = 0; (i < n) && !r->bad; i++)
    {
        int32_t cx, cy;
        rec_get(r, &cx, 4);
        rec_get(r, &cy, 4);
        uint32_t len = rec_get_u32(r);
        if ((len > r->len - r->pos) || r->bad)
        {
            r->bad = true;
            break;
        }
        uint8_t *data = (uint8_t *)malloc(len ? len : 1);
        if (data == NULL)
        {
            r->bad = true;
            break;
        }
        rec_get(r, data, len);
        struct ChunkSlot *s = table_insert(t, cx, cy);
        if (s == NULL)
        {
            free(data);
            r->bad = true;
            break;
        }
        chunk_dispose(s);
        s->data = data;
        s->len = len;
    }
    return !r->bad;
}

/* the world's blob as a resync to other machines: without the seats' owners, their upgrades, the world's key */
static TbBool blob_for_network, blob_resync;

void world_blob_for_network(TbBool on)
{
    blob_for_network = on;
}

/** A save from before worlds had keys: its seats' owners and upgrades are by the players' secrets. The world takes
 *  this machine's key, and they become its tokens (net_secure.h). */
static void world_tokens_to_key(void)
{
    netsec_world_key_install();
    int n = 0;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
    {
        if (seat_tokens[p] != 0)
        {
            seat_tokens[p] = netsec_world_token(seat_tokens[p]);
            n++;
        }
        if ((seat_partner_tokens[p] != 0) && (seat_partner_tokens[p] != COOP_SEAT_ORPHAN))
            seat_partner_tokens[p] = netsec_world_token(seat_partner_tokens[p]);
    }
    n += world_perks_tokens_to_key();
    SYNCLOG("World: the world had no key; it takes this machine's, %d owners' tokens made its own", n);
}

/* A loaded page's part of the world blob: its map blocks and slabs as save records (world_save_blob). */
#define BLOB_PAGE_BATCH 64
/* Cache field-walk results by their exact inputs. Each job owns one slot.
 * No pointer to a live page survives a capture, and textures are copied fresh. */
#define SAVE_PAGE_LIMIT 128
struct SavedPage {
    int32_t cx, cy;
    struct Map map[WP_CHUNK_STL_CELLS];
    struct SlabMap slab[WP_CHUNK_SLAB_CELLS];
    uint32_t upper[PLAYER_MASK_WORDS-1][WP_CHUNK_STL_CELLS];
    struct SaveBuffer encoded;
};
static struct SavedPage *saved_pages[SAVE_PAGE_LIMIT];

/* Copy on change at the save barrier. The cache and the in-flight save
 * each own one reference. No live page, list link or visibility pointer
 * escapes to the writer. SaveManager joins it before the next capture or
 * cache drop, so release and publication are serialized. */
struct PageVersion {
    unsigned refs;
    uint32_t wire_len;
    struct SavedPage page;
    unsigned char ext[WP_CHUNK_SLAB_CELLS], initial[WP_CHUNK_SLAB_CELLS];
};
struct WorldPageSnapshot {
    uint32_t offset, bytes, count;
    struct PageVersion *versions[SAVE_PAGE_LIMIT];
};
static struct PageVersion *page_versions[SAVE_PAGE_LIMIT];
// Only the publishing thread retires a version. A job can borrow at most
// one detached object. A reader always keeps its own version alive.
#define SAVE_SPARE_LIMIT 48
static struct PageVersion *page_spares[SAVE_PAGE_LIMIT];
static unsigned spare_count;

static void release_version(struct PageVersion *v)
{
    if (v && !--v->refs)
    {
        save_buf_free(&v->page.encoded);
        free(v);
    }
}

void world_release_capture(struct WorldSaveScratch *scratch)
{
    struct WorldPageSnapshot *s = scratch->pages;
    if (!s) return;
    for (uint32_t i = 0; i < s->count; ++i)
        release_version(s->versions[i]);
    free(s);
    scratch->pages = NULL;
}

void world_drop_save_pages(void)
{
    spare_count = 0;
    for (int i = 0; i < SAVE_PAGE_LIMIT; ++i)
    {
        release_version(page_spares[i]);
        page_spares[i] = NULL;
        release_version(page_versions[i]);
        page_versions[i] = NULL;
        if (!saved_pages[i]) continue;
        save_buf_free(&saved_pages[i]->encoded);
        free(saved_pages[i]);
        saved_pages[i] = NULL;
    }
}

static const uint32_t *save_visibility_words(const struct WorldPage *pg, int i)
{
    static const uint32_t empty[WP_CHUNK_STL_CELLS] = {0};
    return pg->visibility[i] ? pg->visibility[i]->words : empty;
}

static TbBool same_save_page(const struct SavedPage *prev, const struct WorldPage *pg)
{
    if (!prev->encoded.len || memcmp(prev->map, pg->map, sizeof(prev->map)) ||
        memcmp(prev->slab, pg->slab, sizeof(prev->slab)))
        return false;
    for (int i = 0; i < PLAYER_MASK_WORDS-1; ++i)
        if (memcmp(prev->upper[i], save_visibility_words(pg, i), sizeof(prev->upper[i])))
            return false;
    return true;
}

struct BlobPage {
    struct SavedPage **slot;
    TbBool hit;
    const struct WorldPage *pg;
    struct SaveBuffer records;
    struct SaveError err;
    TbBool ok;
};

static void blob_pages_job(uint32_t start, uint32_t end, uint32_t thread, void *args)
{
    (void)thread;
    struct BlobPage *batch = (struct BlobPage *)args;
    for (uint32_t k = start; k < end; k++)
    {
        struct BlobPage *b = &batch[k];
        if (b->slot && !*b->slot)
            *b->slot = (struct SavedPage *)calloc(1, sizeof(struct SavedPage));
        struct SavedPage *prev = b->slot ? *b->slot : NULL;
        if (prev)
        {
            b->hit = same_save_page(prev, b->pg);
            b->records = prev->encoded;
            memset(&prev->encoded, 0, sizeof(prev->encoded));
            if (b->hit)
            {
                b->ok = true;
                continue;
            }
            b->records.len = 0;
            b->records.has_raw_bytes = false;
        }
        TbBool ok = true;
        for (int i = 0; ok && (i < WP_CHUNK_STL_CELLS); i++)
        {
            struct MapRecord record = wp_map_record(b->pg, i);
            ok = (save_encode_record(&b->records, &save_desc_Map, &record, SVM_Save, &b->err) == SVR_Ok);
        }
        for (int i = 0; ok && (i < WP_CHUNK_SLAB_CELLS); i++)
            ok = (save_encode_record(&b->records, &save_desc_SlabMap, &b->pg->slab[i], SVM_Save, &b->err) == SVR_Ok);
        if (ok && prev)
        {
            prev->cx = b->pg->cx;
            prev->cy = b->pg->cy;
            memcpy(prev->map, b->pg->map, sizeof(prev->map));
            memcpy(prev->slab, b->pg->slab, sizeof(prev->slab));
            for (int i = 0; i < PLAYER_MASK_WORDS-1; ++i)
                memcpy(prev->upper[i], save_visibility_words(b->pg, i), sizeof(prev->upper[i]));
        }
        b->ok = ok;
    }
}

// A dirty page may borrow any retired version, including one whose old
// list position is beyond the current page count. The jobs read a fixed
// slot list. Only its ticket counter changes before the join.
struct SpareBatch {
    atomic_uint next;
    unsigned count, slot[SAVE_SPARE_LIMIT];
};

struct FreezeJob {
    struct SpareBatch *batch;
    const struct WorldPage *live;
    struct PageVersion *old, *result, *spare;
    TbBool defer;
};

static void freeze_pages_job(uint32_t start, uint32_t end, uint32_t thread, void *args)
{
    struct FreezeJob *jobs = (struct FreezeJob *)args;
    for (uint32_t i = start; i < end; ++i)
    {
        const struct WorldPage *pg = jobs[i].live;
        struct PageVersion *v = jobs[i].old;
        if (v && same_save_page(&v->page, pg) && !memcmp(v->ext, pg->ext, sizeof(v->ext))
            && !memcmp(v->initial, pg->ext_initial, sizeof(v->initial)))
        {
            jobs[i].result = v;
            continue;
        }
        v = jobs[i].spare;
        jobs[i].spare = NULL;
        if (jobs[i].batch)
        {
            struct SpareBatch *batch = jobs[i].batch;
            const unsigned ticket = atomic_fetch_add_explicit(&batch->next, 1, memory_order_relaxed);
            if (ticket < batch->count) v = page_spares[batch->slot[ticket]];
        }
        if (!v) v = (struct PageVersion *)calloc(1, sizeof(*v));
        if (!v) continue;
        struct SavedPage *slot = &v->page;
        slot->encoded.len = 0;
        slot->encoded.has_raw_bytes = false;
        if (jobs[i].defer)
        {
            slot->cx = pg->cx;
            slot->cy = pg->cy;
            memcpy(slot->map, pg->map, sizeof(slot->map));
            memcpy(slot->slab, pg->slab, sizeof(slot->slab));
            for (int j = 0; j < PLAYER_MASK_WORDS-1; ++j)
                memcpy(slot->upper[j], save_visibility_words(pg, j), sizeof(slot->upper[j]));
        }
        else
        {
            struct BlobPage b = { .slot = &slot, .pg = pg };
            blob_pages_job(0, 1, thread, &b);
            if (!b.ok || b.records.cap > (128u << 10))
            {
                save_buf_free(&b.records);
                free(v);
                continue;
            }
            slot->encoded = b.records;
        }
        v->wire_len = slot->encoded.len;
        memcpy(v->ext, pg->ext, sizeof(v->ext));
        memcpy(v->initial, pg->ext_initial, sizeof(v->initial));
        v->refs = 1;
        jobs[i].result = v;
    }
}

static uint32_t version_bytes(const struct PageVersion *v)
{
    return 12u + v->wire_len + sizeof(v->ext) + sizeof(v->initial);
}

static TbBool freeze_save_pages(struct WorldSaveScratch *scratch, struct RecWriter *w, int *hits)
{
    const int count = wp_count();
    if (count <= 0 || count > SAVE_PAGE_LIMIT || w->err) return false;
    const char *option = kfx_perf_option("KFX_SAVE_PAGE_WORK", "3", scratch->local_defaults);
    const TbBool shared = option && !strcmp(option, "3");
    const TbBool defer = shared || (option && !strcmp(option, "2"));
    const TbBool pool = defer || (option && !strcmp(option, "1"));
    struct SpareBatch batch;
    atomic_init(&batch.next, 0);
    batch.count = 0;
    if (shared)
        for (int i = 0; i < SAVE_PAGE_LIMIT && batch.count < SAVE_SPARE_LIMIT; ++i)
            if (page_spares[i]) batch.slot[batch.count++] = i;
    struct FreezeJob jobs[SAVE_PAGE_LIMIT] = {0};
    int n = 0;
    for (const struct WorldPage *pg = wp_first(); pg; pg = pg->next)
    {
        if (n >= count) return false;
        jobs[n].live = pg;
        // MapRecord and SlabMap have fixed wire widths. Encode the first
        // page normally (or use its exact hit) to size the gap for this save.
        jobs[n].defer = defer && n > 0;
        if (shared) jobs[n].batch = &batch;
        else if (pool) jobs[n].spare = page_spares[n];
        for (int j = 0; j < SAVE_PAGE_LIMIT; ++j)
        {
            struct PageVersion *old = page_versions[j];
            if (old && old->page.cx == pg->cx && old->page.cy == pg->cy)
            {
                jobs[n].old = old;
                break;
            }
        }
        ++n;
    }
    if (n != count) return false;
    struct WorldPageSnapshot *s = (struct WorldPageSnapshot *)calloc(1, sizeof(*s));
    if (!s) return false;
    kfx_parallel_for(n, 1, freeze_pages_job, jobs);
    unsigned recycled = 0, pending = 0;
    if (shared)
    {
        const unsigned claims = atomic_load_explicit(&batch.next, memory_order_relaxed);
        recycled = claims < batch.count ? claims : batch.count;
        for (unsigned i = 0; i < recycled; ++i)
            page_spares[batch.slot[i]] = NULL;
        spare_count -= recycled;
    }
    for (int i = 0; !shared && pool && i < n; ++i)
    {
        if (page_spares[i] && !jobs[i].spare)
        {
            page_spares[i] = NULL;
            --spare_count;
            ++recycled;
        }
    }
    for (int i = 0; i < n; ++i)
    {
        if (!jobs[i].result)
        {
            // Leave the last complete generation intact on a partial failure.
            for (int j = 0; j < n; ++j)
                if (jobs[j].result != jobs[j].old) release_version(jobs[j].result);
            free(s);
            return false;
        }
    }
    for (int i = 0; i < n; ++i)
    {
        struct PageVersion *v = jobs[i].result;
        if (v == jobs[i].old)
        {
            ++*hits;
            ++v->refs;
        }
        if (!v->wire_len)
        {
            v->wire_len = jobs[0].result->page.encoded.len;
            ++pending;
        }
        s->versions[s->count++] = v;
        s->bytes += version_bytes(v);
    }
    for (int i = 0; i < SAVE_PAGE_LIMIT; ++i)
    {
        struct PageVersion *old = page_versions[i];
        int slot = i;
        if (shared && old && old->refs == 1 && spare_count < SAVE_SPARE_LIMIT)
        {
            slot = 0;
            while (slot < SAVE_PAGE_LIMIT && page_spares[slot]) ++slot;
        }
        if (pool && old && old->refs == 1 && slot < SAVE_PAGE_LIMIT && !page_spares[slot] && spare_count < SAVE_SPARE_LIMIT)
        {
            page_spares[slot] = old;
            ++spare_count;
        }
        else
            release_version(old);
        page_versions[i] = s->versions[i];
        if (page_versions[i]) ++page_versions[i]->refs;
    }
    // Leave a hole between the header and the rest of the captured state.
    // The worker fills it in list order before any reader sees the buffer.
    if (w->trace_growth && pool)
        SYNCLOG("PageWork %u %u %u", recycled, pending, spare_count);
    scratch->pages = s;
    s->offset = w->len;
    rec_reserve(w, s->bytes);
    if (!w->err) w->len += s->bytes;
    return true;
}

// The immutable input is complete. Only this worker writes the memoized
// encoding, which the cache cannot inspect before the join.
static TbBool encode_frozen_page(struct PageVersion *v)
{
    struct SavedPage *p = &v->page;
    struct SaveError err = {0};
    TbBool ok = true;
    for (int i = 0; ok && i < WP_CHUNK_STL_CELLS; ++i)
    {
        struct MapRecord record;
        record.block = p->map[i];
        for (int j = 0; j < PLAYER_MASK_WORDS-1; ++j)
            record.revealed_hi[j] = p->upper[j][i];
        ok = save_encode_record(&p->encoded, &save_desc_Map, &record, SVM_Save, &err) == SVR_Ok;
    }
    for (int i = 0; ok && i < WP_CHUNK_SLAB_CELLS; ++i)
        ok = save_encode_record(&p->encoded, &save_desc_SlabMap, &p->slab[i], SVM_Save, &err) == SVR_Ok;
    if (ok && p->encoded.len == v->wire_len && p->encoded.cap <= (128u << 10)) return true;
    // Never let a partially encoded page qualify as a hit.
    save_buf_free(&p->encoded);
    return false;
}

TbBool world_finish_capture(struct WorldSaveScratch *scratch, unsigned char *raw, uint32_t len)
{
    const struct WorldPageSnapshot *s = scratch->pages;
    if (!s) return true;
    if (!raw || s->offset > len || s->bytes > len - s->offset) return false;
    unsigned char *out = raw + s->offset;
    uint32_t left = s->bytes;
    for (uint32_t i = 0; i < s->count; ++i)
    {
        struct PageVersion *v = s->versions[i];
        const struct SavedPage *p = &v->page;
        if (!p->encoded.len && !encode_frozen_page(v)) return false;
        if (version_bytes(v) > left) return false;
        left -= version_bytes(v);
        memcpy(out, &p->cx, 4); out += 4;
        memcpy(out, &p->cy, 4); out += 4;
        memcpy(out, &p->encoded.len, 4); out += 4;
        memcpy(out, p->encoded.data, p->encoded.len); out += p->encoded.len;
        memcpy(out, v->ext, sizeof(v->ext)); out += sizeof(v->ext);
        memcpy(out, v->initial, sizeof(v->initial)); out += sizeof(v->initial);
    }
    return left == 0;
}

static TbBool world_collect_blob(unsigned char **data, uint32_t *len, TbBool *deferred, struct WorldSaveScratch *scratch)
{
    *data = NULL;
    *len = 0;
    if (!W.active)
        return false;
    struct RecWriter w;
    memset(&w, 0, sizeof(w));
    const TbBool local_capture = deferred && !blob_for_network && !blob_resync && save_codec_choice() != SCC_Zlib;
    w.trace_growth = local_capture && getenv("KFX_SAVE_TRACE") != NULL;
    const uint32_t faults = w.trace_growth ? kfx_process_faults() : 0;
    const int mode = local_capture && scratch ? scratch->mode : 0;
    const uint32_t borrowed = mode == 2 && scratch->data ? scratch->cap : 0;
    if (borrowed)
    {
        w.buf = scratch->data;
        w.cap = borrowed;
        scratch->data = NULL;
        scratch->cap = 0;
    }
    else if (mode == 1)
    {
        // Compare a single fresh reservation with the growing writer.
        const uint32_t reserve = wp_count() > 32 ? 16u << 20 : 4u << 20;
        const int64_t started = w.trace_growth ? get_time_tick_ns() : 0;
        w.buf = (uint8_t *)malloc(reserve);
        if (w.buf) w.cap = reserve;
        if (w.trace_growth)
        {
            ++w.growths;
            w.growth_ns += get_time_tick_ns() - started;
        }
    }
    rec_u32(&w, WORLD_BLOB_MAGIC);
    rec_u32(&w, (uint32_t)W.gen_version); /* the world's own; saves from before 2026-11-12 say 6 */
    rec_put(&w, W.seed_text, sizeof(W.seed_text));
    rec_put(&w, &W.seed, 8);
    rec_put(&w, &W.origin_cx, 4);
    rec_put(&w, &W.origin_cy, 4);
    rec_u32(&w, (uint32_t)W.keeper_count);
    rec_put(&w, W.keepers, (uint32_t)(sizeof(struct WorldKeeper) * W.keeper_count));
    {
        const uint8_t low = (uint8_t)(pmask_low32(W.player_heart_frozen) & 0xFFu);
        rec_put(&w, &low, 1); /* players 0-7; the others in the HFZ2 section */
    }
    blob_table(&w, &W.store);
    blob_table(&w, &W.memory);
    rec_u32(&w, WORLD_PORTALS_MAGIC);
    rec_u32(&w, (uint32_t)W.portal_count);
    for (int i = 0; i < W.portal_count; i++)
    {
        rec_put(&w, &W.portals[i].x, 8);
        rec_put(&w, &W.portals[i].y, 8);
        rec_put(&w, &W.portals[i].owner, 1);
    }
    if (world_paged)
    {
        /* the loaded chunks' map: blocks (with their thing lists) and slabs field by field through the save schema
         * (struct Map, struct SlabMap; a load matches the fields by name, so it survives a KeeperFX update that
         * changes them), and the textures as bytes; the rest of a page is rebuilt after loading */
        struct SaveBuffer schema;
        struct SaveError err;
        memset(&schema, 0, sizeof(schema));
        memset(&err, 0, sizeof(err));
        const struct SaveStructDesc *roots[2] = {&save_desc_Map, &save_desc_SlabMap};
        if (save_schema_encode(&schema, roots, 2, SVM_Save, &err) != SVR_Ok)
        {
            ERRORLOG("World: the chunk pages could not be saved: %s", err.message);
            save_buf_free(&schema);
            free(w.buf);
            return false;
        }
        rec_u32(&w, WORLD_PAGES2_MAGIC);
        rec_u32(&w, schema.len);
        rec_put(&w, schema.data, schema.len);
        save_buf_free(&schema);
        rec_u32(&w, (uint32_t)wp_count());
        /* The pages' records are made on the job threads, a batch of pages at a time, and put into the blob in the
           pages' own order: the same bytes as making them one after another, in a fraction of the time (2026-11-13:
           0.3 ms a page, 15 ms of every save with 50 chunks loaded and far more in a busy world). */
        const char *requested = deferred ? kfx_perf_option("KFX_SAVE_PAGES", "1", scratch && scratch->local_defaults) : NULL;
        const TbBool caching = requested && atoi(requested) == 1 && !blob_for_network && !blob_resync;
        const int64_t page_start = caching ? get_time_tick_ns() : 0;
        int visited = 0, hits = 0;
        const char *freeze = caching && local_capture && scratch ? kfx_perf_option("KFX_SAVE_IMMUTABLE", "1", scratch->local_defaults) : NULL;
        const TbBool frozen = freeze && !strcmp(freeze, "1") && freeze_save_pages(scratch, &w, &hits);
        if (frozen) visited = wp_count();
        if (freeze && w.trace_growth)
            SYNCLOG("FrozenPages %d %d %u", visited, hits, frozen ? scratch->pages->bytes : 0);
        struct WorldPage *pg = frozen ? NULL : wp_first();
        while (pg != NULL)
        {
            static struct BlobPage batch[BLOB_PAGE_BATCH];
            int n = 0;
            for (; (pg != NULL) && (n < BLOB_PAGE_BATCH); pg = pg->next)
            {
                memset(&batch[n], 0, sizeof(batch[n]));
                if (caching && visited < SAVE_PAGE_LIMIT)
                {
                    /* Loading a new page can shift every list index. Prefer the
                     * matching slot, then verify every input on the job thread. */
                    int spare = -1;
                    for (int i = visited; i < SAVE_PAGE_LIMIT; ++i)
                    {
                        const struct SavedPage *old = saved_pages[i];
                        if (old && old->cx == pg->cx && old->cy == pg->cy) { spare = i; break; }
                        if (!old && spare < 0) spare = i;
                    }
                    if (spare > visited)
                    {
                        struct SavedPage *tmp = saved_pages[visited];
                        saved_pages[visited] = saved_pages[spare];
                        saved_pages[spare] = tmp;
                    }
                    batch[n].slot = &saved_pages[visited];
                }
                ++visited;
                batch[n++].pg = pg;
            }
            kfx_parallel_for((uint32_t)n, 1, blob_pages_job, batch);
            TbBool batch_ok = true;
            for (int i = 0; i < n; i++)
            {
                const struct WorldPage *bp = batch[i].pg;
                if (batch_ok && !batch[i].ok)
                {
                    ERRORLOG("World: chunk page (%d,%d) could not be saved: %s", (int)bp->cx, (int)bp->cy, batch[i].err.message);
                    batch_ok = false;
                }
                if (batch_ok)
                {
                    rec_put(&w, &bp->cx, 4);
                    rec_put(&w, &bp->cy, 4);
                    rec_u32(&w, batch[i].records.len);
                    rec_put(&w, batch[i].records.data, batch[i].records.len);
                    rec_put(&w, bp->ext, sizeof(bp->ext));
                    rec_put(&w, bp->ext_initial, sizeof(bp->ext_initial));
                }
                if (batch[i].hit) ++hits;
                if (batch[i].ok && batch[i].slot && *batch[i].slot && batch[i].records.cap <= (128u << 10))
                {
                    (*batch[i].slot)->encoded = batch[i].records;
                    memset(&batch[i].records, 0, sizeof(batch[i].records));
                }
                else
                    save_buf_free(&batch[i].records);
            }
            if (!batch_ok)
            {
                free(w.buf);
                return false;
            }
        }
        if (caching && getenv("KFX_SAVE_TRACE"))
            SYNCLOG("PageSave %d %d %lld", visited, hits, (long long)(get_time_tick_ns() - page_start));
    }
    /* lair waits and the keepers' last-near turns (they steer the game; a network resync must carry them) */
    rec_u32(&w, WORLD_EXTRA_MAGIC);
    rec_u32(&w, (uint32_t)W.lair_wait_count);
    rec_put(&w, W.lair_waits, (uint32_t)(sizeof(struct WorldLairWait) * W.lair_wait_count));
    rec_u32(&w, (uint32_t)W.keeper_count);
    rec_put(&w, W.keeper_last_near, (uint32_t)(sizeof(GameTurn) * W.keeper_count));
    if (W.stamp_count > 0)
    {
        rec_u32(&w, WORLD_STAMPS_MAGIC);
        rec_u32(&w, (uint32_t)W.stamp_count);
        for (int n = 0; n < W.stamp_count; n++)
        {
            rec_put(&w, &W.stamps[n].plyr, 4);
            rec_put(&w, &W.stamps[n].dx, 8);
            rec_put(&w, &W.stamps[n].dy, 8);
        }
    }
    {
        /* the research-book progression */
        const size_t prg = world_progress_save_size();
        if (prg > 0)
        {
            uint8_t *pb = (uint8_t *)malloc(prg);
            if (pb != NULL)
            {
                world_progress_save(pb);
                rec_u32(&w, WORLD_PROGRESS_MAGIC);
                rec_u32(&w, (uint32_t)prg);
                rec_put(&w, pb, (uint32_t)prg);
                free(pb);
            }
        }
    }
    {
        PlayerBitFlags high = W.player_heart_frozen;
        high.w[0] &= ~0xFFu;
        if (pmask_any(high))
        {
            const uint8_t words = PLAYER_MASK_WORDS;
            rec_u32(&w, WORLD_HEARTS2_MAGIC);
            rec_put(&w, &words, 1);
            rec_put(&w, W.player_heart_frozen.w, 4 * PLAYER_MASK_WORDS);
        }
    }
    {
        /* the players' XP (player levels) */
        uint32_t nxp = 0;
        for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
            if (world_player_xp(p) != 0)
                nxp++;
        if (nxp > 0)
        {
            rec_u32(&w, WORLD_LEVELS_MAGIC);
            rec_u32(&w, nxp);
            for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
            {
                const uint32_t xp = world_player_xp(p);
                if (xp == 0)
                    continue;
                const uint32_t plyr = (uint32_t)p;
                rec_put(&w, &plyr, 4);
                rec_put(&w, &xp, 4);
            }
        }
    }
    {
        /* what happened to the heroes outposts */
        const size_t ops = world_outposts_save_size();
        uint8_t *ob = (ops > 0) ? (uint8_t *)malloc(ops) : NULL;
        if (ob != NULL)
        {
            world_outposts_save(ob);
            rec_u32(&w, WORLD_OUTPOSTS_MAGIC);
            rec_u32(&w, (uint32_t)ops);
            rec_put(&w, ob, (uint32_t)ops);
            free(ob);
        }
    }
    {
        const int64_t gold = (int64_t)W.start_money;
        rec_u32(&w, WORLD_STARTGOLD_MAGIC);
        rec_put(&w, &gold, 8);
    }
    {
        /* the hero raids going on (also in a lockstep resync: they are game state) */
        const size_t rds = world_raids_save_size();
        uint8_t *rb = (uint8_t *)malloc(rds);
        if (rb != NULL)
        {
            world_raids_save(rb);
            rec_u32(&w, WORLD_RAIDS_MAGIC);
            rec_u32(&w, (uint32_t)rds);
            rec_put(&w, rb, (uint32_t)rds);
            free(rb);
        }
    }
    /* the seats' owners: a save (single player, or a server); never a resync to the other machines */
    if (!blob_for_network && (!network_is_active() || netstate_is_server()))
    {
        uint32_t nkeys = 0;
        for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
            if (seat_tokens[p] != 0)
                nkeys++;
        if (nkeys > 0)
        {
            rec_u32(&w, WORLD_KEYS_MAGIC);
            rec_u32(&w, nkeys);
            for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
            {
                if (seat_tokens[p] == 0)
                    continue;
                const uint32_t plyr = (uint32_t)p;
                rec_put(&w, &plyr, 4);
                rec_put(&w, &seat_tokens[p], 8);
            }
        }
        /* the players' records: last, so an older game reads all it knows and leaves this */
        uint32_t nst = 0;
        for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
        {
            const struct WorldPlayerStats *st = world_player_stats(p);
            if ((st->hearts | st->outposts | st->portals | st->play_turns) != 0)
                nst++;
        }
        if (nst > 0)
        {
            rec_u32(&w, WORLD_STATS_MAGIC);
            rec_u32(&w, nst);
            for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
            {
                const struct WorldPlayerStats *st = world_player_stats(p);
                if ((st->hearts | st->outposts | st->portals | st->play_turns) == 0)
                    continue;
                const uint32_t v[5] = {(uint32_t)p, st->hearts, st->outposts, st->portals, st->play_turns};
                rec_put(&w, v, sizeof(v));
            }
        }
        /* the players' passive upgrades (by token, kept through "Start again"): after the records */
        if (world_perks_count() > 0)
        {
            rec_u32(&w, WORLD_PERKS_MAGIC);
            rec_u32(&w, (uint32_t)world_perks_count());
            rec_u32(&w, (uint32_t)WORLD_PERK_SLOTS);
            for (int i = 0; i < world_perks_count(); i++)
            {
                const struct WorldPerks *pk = world_perks_entry(i);
                rec_put(&w, &pk->token, 8);
                rec_put(&w, pk->level, WORLD_PERK_SLOTS);
            }
        }
        /* the world's key (its owners' tokens are made with it): last */
        uint8_t wsec[NETSEC_KEY_LEN];
        if (netsec_world_key(NULL, wsec))
        {
            rec_u32(&w, WORLD_SKEY_MAGIC);
            rec_put(&w, wsec, NETSEC_KEY_LEN);
            memset(wsec, 0, sizeof(wsec));
        }
        /* co-op: the allied pairs, and a seat still held for a party's second player: last */
        uint32_t ncoop = 0;
        for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
            if ((coop_partner[p] != 0) || (coop_held[p] != 0))
                ncoop++;
        if (ncoop > 0)
        {
            rec_u32(&w, WORLD_COOP_MAGIC);
            rec_u32(&w, ncoop);
            for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
            {
                if ((coop_partner[p] == 0) && (coop_held[p] == 0))
                    continue;
                const uint32_t v[2] = {(uint32_t)p, (uint32_t)coop_partner[p]};
                rec_put(&w, v, sizeof(v));
                rec_put(&w, &coop_held[p], 8);
            }
        }
        /* party dungeons: the co-op seats (their partners' tokens, when last played) and deleted seats still to free */
        uint32_t ncps = 0;
        for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
            if ((seat_partner_tokens[p] != 0) || pmask_has(seats_to_free, p))
                ncps++;
        if (ncps > 0)
        {
            rec_u32(&w, WORLD_COOPSEATS_MAGIC);
            rec_u32(&w, ncps);
            for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
            {
                if ((seat_partner_tokens[p] == 0) && !pmask_has(seats_to_free, p))
                    continue;
                const uint32_t plyr = (uint32_t)p;
                const uint64_t played = pmask_has(seats_to_free, p) ? SEAT_PLAYED_TO_FREE : seat_played_at[p];
                rec_put(&w, &plyr, 4);
                rec_put(&w, &seat_partner_tokens[p], 8);
                rec_put(&w, &played, 8);
            }
        }
    }
    world_extras_write(&w);
    if ((w.buf == NULL) || w.err)
    {
        free(w.buf);
        return false;
    }
    if (w.len > WORLD_BLOB_RAW_MAX)
    {
        ERRORLOG("World: the world is too big to save (%lu bytes, at most %lu)", (unsigned long)w.len,
            (unsigned long)WORLD_BLOB_RAW_MAX);
        free(w.buf);
        return false;
    }
    /* A large allocation kept through GAME construction can fragment a Win32 process.
       Defer only bounded local snapshots. Keep the normal resync and legacy paths. */
    if (w.trace_growth)
        SYNCLOG("WorldArena %d %u %u %u %u %lld %u", mode, borrowed, w.len, w.cap, w.growths,
            (long long)w.growth_ns, (unsigned)(kfx_process_faults() - faults));
    if (local_capture && w.len <= (32u << 20))
    {
        // The raw pointer belongs to the save until the worker has packed it.
        if (mode == 2) scratch->cap = w.cap;
        uint8_t *tight = mode ? NULL : (uint8_t *)realloc(w.buf, w.len);
        *data = tight ? tight : w.buf;
        *len = w.len;
        *deferred = true;
        return true;
    }
    if (scratch && !world_finish_capture(scratch, w.buf, w.len))
    {
        free(w.buf);
        return false;
    }
    /* (a blob for the network stays zlib: other builds read it) */
    const int64_t pack_t0 = get_time_tick_ns();
    TbBool ok = blob_for_network ? pack_zlib(w.buf, w.len, data, len) : pack(w.buf, w.len, data, len);
    if (ok)
        SYNCLOG("World: saved world %lu bytes (%lu packed in %.1f ms), %ld chunk pages", (unsigned long)w.len, (unsigned long)*len,
            (double)(get_time_tick_ns() - pack_t0) / 1e6,
            (long)wp_count());
    free(w.buf);
    return ok;
}

TbBool world_save_blob(unsigned char **data, uint32_t *len)
{
    return world_collect_blob(data, len, NULL, NULL);
}

TbBool world_capture_save(unsigned char **data, uint32_t *len, TbBool *deferred, struct WorldSaveScratch *scratch)
{
    *deferred = false;
    return world_collect_blob(data, len, deferred, scratch);
}

TbBool world_pack_capture(const unsigned char *raw, uint32_t len, unsigned char **data, uint32_t *stored)
{
    /* This short-lived worker must not strand a per-thread context at exit. */
    const TbBool had_ctx = pack_cctx != NULL;
    const TbBool ok = pack_zstd(raw, len, data, stored);
    if (!had_ctx)
    {
        ZSTD_freeCCtx(pack_cctx);
        pack_cctx = NULL;
    }
    return ok;
}

static void rec_skip(struct RecReader *r, uint32_t n)
{
    if (r->bad || (n > r->len - r->pos))
    {
        r->bad = true;
        return;
    }
    r->pos += n;
}

static enum WorldBlobCheck wbc_fail(enum WorldBlobCheck res, char *why, size_t why_len, const char *fmt, ...)
{
    if ((why != NULL) && (why_len > 0))
    {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(why, why_len, fmt, ap);
        va_end(ap);
    }
    return res;
}

/* Follows world_load_blob as far as the chunk pages; keep the two in step. */
enum WorldBlobCheck world_blob_check(const unsigned char *data, uint32_t len, char *why, size_t why_len)
{
    if ((why != NULL) && (why_len > 0))
        why[0] = 0;
    uint8_t *raw;
    uint32_t raw_len;
    if (!unpack_max(data, len, &raw, &raw_len, WORLD_BLOB_RAW_MAX))
        return wbc_fail(WBC_Damaged, why, why_len, "the saved world can't be unpacked");
    struct RecReader r = {raw, raw_len, 0, false};
    enum WorldBlobCheck res = WBC_Ok;
    if (rec_get_u32(&r) != WORLD_BLOB_MAGIC)
        res = wbc_fail(WBC_Damaged, why, why_len, "the world data is not a saved world");
    {
        const uint32_t ver = rec_get_u32(&r); /* the generator version: older ones load as version 6 */
        if ((res == WBC_Ok) && (ver > WG_GENERATOR_LATEST))
            res = wbc_fail(WBC_Incompatible, why, why_len, "the world was made with world generator version %lu, "
                "and this build knows versions up to %d: it needs a newer Endless Keeper", (unsigned long)ver,
                WG_GENERATOR_LATEST);
    }
    rec_skip(&r, (uint32_t)(sizeof(W.seed_text) + 8 + 4 + 4));
    const uint32_t nk = rec_get_u32(&r);
    if ((res == WBC_Ok) && (nk > WORLD_MAX_KEEPERS))
        res = wbc_fail(WBC_Damaged, why, why_len, "the saved world lists %lu keepers", (unsigned long)nk);
    else
        rec_skip(&r, (uint32_t)(sizeof(struct WorldKeeper) * nk) + 1);
    for (int t = 0; (t < 2) && (res == WBC_Ok) && !r.bad; t++)
    {
        const uint32_t n = rec_get_u32(&r);
        for (uint32_t i = 0; (i < n) && !r.bad; i++)
        {
            rec_skip(&r, 8);
            rec_skip(&r, rec_get_u32(&r));
        }
    }
    if ((res == WBC_Ok) && !r.bad && (r.len - r.pos >= 8) && (rec_peek_u32(&r) == WORLD_PORTALS_MAGIC))
    {
        rec_get_u32(&r);
        const uint32_t np = rec_get_u32(&r);
        if (np > WORLD_MAX_PORTALS)
            res = wbc_fail(WBC_Damaged, why, why_len, "the saved world lists %lu portals", (unsigned long)np);
        else
            rec_skip(&r, np * 17);
    }
    if ((res == WBC_Ok) && !r.bad && (r.len - r.pos >= 12) && (rec_peek_u32(&r) == WORLD_PAGES2_MAGIC))
    {
        rec_get_u32(&r);
        const uint32_t schema_len = rec_get_u32(&r);
        struct SaveFileSchema schema;
        struct SaveError err;
        memset(&schema, 0, sizeof(schema));
        memset(&err, 0, sizeof(err));
        if (r.bad || (schema_len > r.len - r.pos) || (save_schema_decode(r.buf + r.pos, schema_len, &schema, &err) != SVR_Ok))
            res = wbc_fail(WBC_Damaged, why, why_len, "the saved chunk pages' layout can't be read: %s", err.message);
        save_schema_free(&schema);
    }
    else if ((res == WBC_Ok) && !r.bad && (r.len - r.pos >= 16) && (rec_peek_u32(&r) == WORLD_PAGES_MAGIC))
    {
        rec_get_u32(&r);
        const uint32_t map_size = rec_get_u32(&r), slab_size = rec_get_u32(&r);
        if ((map_size != sizeof(struct MapRecord)) || (slab_size != sizeof(struct SlabMap)))
            res = wbc_fail(WBC_Incompatible, why, why_len, "the world was saved by an older build: its chunk pages "
                "hold map cells of %lu and %lu bytes, this build's are %lu and %lu", (unsigned long)map_size,
                (unsigned long)slab_size, (unsigned long)sizeof(struct MapRecord), (unsigned long)sizeof(struct SlabMap));
    }
    if ((res == WBC_Ok) && r.bad)
        res = wbc_fail(WBC_Damaged, why, why_len, "the saved world is cut short");
    free(raw);
    return res;
}

TbBool world_load_blob(const unsigned char *data, uint32_t len)
{
    world_level_end();
    uint8_t *raw;
    uint32_t raw_len;
    if (!unpack_max(data, len, &raw, &raw_len, WORLD_BLOB_RAW_MAX))
    {
        ERRORLOG("World: saved world is damaged");
        return false;
    }
    struct RecReader r = {raw, raw_len, 0, false};
    TbBool ok = (rec_get_u32(&r) == WORLD_BLOB_MAGIC);
    const uint32_t ver = rec_get_u32(&r);
    if (ver > WG_GENERATOR_LATEST)
    {
        ERRORLOG("World: made with generator version %u, this build knows versions up to %d", (unsigned)ver,
            WG_GENERATOR_LATEST);
        free(raw);
        world_level_end();
        return false;
    }
    /* the version stays the world's: before version 6 a world was always loaded as version 6 */
    W.gen_version = (ver < WORLD_GEN_OLDEST) ? WORLD_GEN_OLDEST : (int)ver;
    SYNCLOG("World: generator version %d (saved as %u)", W.gen_version, (unsigned)ver);
    rec_get(&r, W.seed_text, sizeof(W.seed_text));
    W.seed_text[sizeof(W.seed_text) - 1] = 0;
    rec_get(&r, &W.seed, 8);
    rec_get(&r, &W.origin_cx, 4);
    rec_get(&r, &W.origin_cy, 4);
    uint32_t nk = rec_get_u32(&r);
    if (nk > WORLD_MAX_KEEPERS)
        ok = false;
    else
    {
        rec_get(&r, W.keepers, (uint32_t)(sizeof(struct WorldKeeper) * nk));
        W.keeper_count = (int)nk;
        rebuild_keeper_slots();
    }
    {
        uint8_t low = 0;
        rec_get(&r, &low, 1);
        W.player_heart_frozen = pmask_from_u32(low); /* the others: the HFZ1 or HFZ2 section, if any */
    }
    ok = ok && unblob_table(&r, &W.store) && unblob_table(&r, &W.memory) && !r.bad;
    world_memory_gen++;
    peek_cache_drop();
    /* portals (saves from before the creature limit have none: portals are learnt again as they come in) */
    if (ok && (r.len - r.pos >= 8) && (rec_peek_u32(&r) == WORLD_PORTALS_MAGIC))
    {
        rec_get_u32(&r);
        uint32_t np = rec_get_u32(&r);
        if (np > WORLD_MAX_PORTALS)
            ok = false;
        for (uint32_t i = 0; ok && (i < np); i++)
        {
            int64_t x, y;
            int8_t owner;
            rec_get(&r, &x, 8);
            rec_get(&r, &y, 8);
            rec_get(&r, &owner, 1);
            struct WorldPortal *p = r.bad ? NULL : portal_add(x, y);
            if (p == NULL)
                ok = false;
            else
            {
                p->owner = owner;
                p->last_owner = owner;
            }
        }
    }
    /* a paged world's chunk pages: field by field (PGS2), or raw memory of the build that wrote them (PGS1) */
    if (ok && (r.len - r.pos >= 12) && (rec_peek_u32(&r) == WORLD_PAGES2_MAGIC))
    {
        rec_get_u32(&r);
        const uint32_t schema_len = rec_get_u32(&r);
        struct SaveFileSchema schema;
        struct SaveDecoder dec;
        struct SaveError err;
        memset(&schema, 0, sizeof(schema));
        memset(&err, 0, sizeof(err));
        if (r.bad || (schema_len > r.len - r.pos) || (save_schema_decode(r.buf + r.pos, schema_len, &schema, &err) != SVR_Ok))
        {
            ERRORLOG("World: the saved chunk pages' layout can't be read: %s", err.message);
            ok = false;
        }
        else
        {
            r.pos += schema_len;
            save_decoder_init(&dec, &schema, SVM_Save);
            const uint32_t npages = rec_get_u32(&r);
            if (npages > 1000000)
                ok = false;
            wp_set_paged(true);
            for (uint32_t n = 0; ok && (n < npages); n++)
            {
                int32_t cx, cy;
                rec_get(&r, &cx, 4);
                rec_get(&r, &cy, 4);
                const uint32_t plen = rec_get_u32(&r);
                struct WorldPage *pg = (r.bad || (plen > r.len - r.pos)) ? NULL : wp_create(cx, cy);
                if (pg == NULL)
                {
                    ok = false;
                    break;
                }
                const uint8_t *pdata = r.buf + r.pos;
                uint32_t pos = 0;
                for (int i = 0; ok && (i < WP_CHUNK_STL_CELLS); i++)
                {
                    uint32_t used = 0;
                    struct MapRecord record = {0};
                    ok = (save_decode_record(&dec, &save_desc_Map, pdata + pos, plen - pos, &used, &record, &err) == SVR_Ok)
                        && wp_set_map_record(pg, i, &record);
                    pos += used;
                }
                for (int i = 0; ok && (i < WP_CHUNK_SLAB_CELLS); i++)
                {
                    uint32_t used = 0;
                    ok = (save_decode_record(&dec, &save_desc_SlabMap, pdata + pos, plen - pos, &used, &pg->slab[i], &err) == SVR_Ok);
                    pos += used;
                }
                if (!ok)
                    ERRORLOG("World: saved chunk page (%d,%d) is damaged: %s", (int)cx, (int)cy, err.message);
                r.pos += plen;
                rec_get(&r, pg->ext, sizeof(pg->ext));
                rec_get(&r, pg->ext_initial, sizeof(pg->ext_initial));
                ok = ok && !r.bad;
            }
            save_decoder_free(&dec);
            save_schema_free(&schema);
            SYNCLOG("World: %d chunk pages loaded", wp_count());
        }
    }
    else if (ok && (r.len - r.pos >= 16) && (rec_peek_u32(&r) == WORLD_PAGES_MAGIC))
    {
        rec_get_u32(&r);
        uint32_t map_size = rec_get_u32(&r), slab_size = rec_get_u32(&r), npages = rec_get_u32(&r);
        if ((map_size != sizeof(struct MapRecord)) || (slab_size != sizeof(struct SlabMap)) || (npages > 1000000))
        {
            ERRORLOG("World: the saved chunk pages are from another build");
            ok = false;
        }
        else
        {
            wp_set_paged(true);
            for (uint32_t i = 0; ok && (i < npages); i++)
            {
                int32_t cx, cy;
                rec_get(&r, &cx, 4);
                rec_get(&r, &cy, 4);
                struct WorldPage *pg = r.bad ? NULL : wp_create(cx, cy);
                if (pg == NULL)
                {
                    ok = false;
                    break;
                }
                size_t bytes = sizeof(struct MapRecord) * WP_CHUNK_STL_CELLS;
                if (r.len - r.pos < bytes || !wp_import_map(pg, r.buf + r.pos))
                {
                    ok = false;
                    break;
                }
                r.pos += bytes;
                rec_get(&r, pg->slab, sizeof(pg->slab));
                rec_get(&r, pg->ext, sizeof(pg->ext));
                rec_get(&r, pg->ext_initial, sizeof(pg->ext_initial));
                ok = !r.bad;
            }
            SYNCLOG("World: %d chunk pages loaded", wp_count());
        }
    }
    if (ok && (r.len - r.pos >= 12) && (rec_peek_u32(&r) == WORLD_EXTRA_MAGIC))
    {
        rec_get_u32(&r);
        const uint32_t nw = rec_get_u32(&r);
        if (nw > WORLD_LAIR_WAITS_MAX)
            r.bad = true;
        else
        {
            rec_get(&r, W.lair_waits, (uint32_t)(sizeof(struct WorldLairWait) * nw));
            W.lair_wait_count = (int)nw;
        }
        const uint32_t nkeepers = rec_get_u32(&r);
        if ((nkeepers > WORLD_MAX_KEEPERS) || (nkeepers != (uint32_t)W.keeper_count))
            r.bad = true;
        else
            rec_get(&r, W.keeper_last_near, (uint32_t)(sizeof(GameTurn) * nkeepers));
        ok = !r.bad;
    }
    if (ok && (r.len - r.pos >= 8) && (rec_peek_u32(&r) == WORLD_STAMPS_MAGIC))
    {
        rec_get_u32(&r);
        const uint32_t n = rec_get_u32(&r);
        for (uint32_t k = 0; (k < n) && !r.bad; k++)
        {
            struct WorldStamp st;
            rec_get(&r, &st.plyr, 4);
            rec_get(&r, &st.dx, 8);
            rec_get(&r, &st.dy, 8);
            if (!r.bad && (W.stamp_count < WORLD_MAX_STAMPS))
                W.stamps[W.stamp_count++] = st;
        }
        ok = !r.bad;
    }
    world_progress_level_end(); /* a save without the section plays without the progression */
    world_outposts_set_enabled(false); /* and one without OPS1 was made before the outposts: it has none */
    if (ok && (r.len - r.pos >= 8) && (rec_peek_u32(&r) == WORLD_PROGRESS_MAGIC))
    {
        rec_get_u32(&r);
        const uint32_t n = rec_get_u32(&r);
        if (!r.bad && (n <= r.len - r.pos))
        {
            world_progress_load(r.buf + r.pos, n);
            r.pos += n;
        } else
            r.bad = true;
        ok = !r.bad;
    }
    if (ok && (r.len - r.pos >= 5) && (rec_peek_u32(&r) == WORLD_HEARTS_MAGIC))
    {
        rec_get_u32(&r);
        uint8_t high = 0;
        rec_get(&r, &high, 1);
        W.player_heart_frozen.w[0] |= (uint32_t)high << 8;
        ok = !r.bad;
    } else
    if (ok && (r.len - r.pos >= 5) && (rec_peek_u32(&r) == WORLD_HEARTS2_MAGIC))
    {
        rec_get_u32(&r);
        uint8_t words = 0;
        rec_get(&r, &words, 1);
        for (int k = 0; (k < words) && !r.bad; k++)
        {
            uint32_t v = rec_get_u32(&r);
            if (k < PLAYER_MASK_WORDS)
                W.player_heart_frozen.w[k] = v;
        }
        ok = !r.bad;
    }
    if (ok && (r.len - r.pos >= 8) && (rec_peek_u32(&r) == WORLD_LEVELS_MAGIC))
    {
        rec_get_u32(&r);
        const uint32_t n = rec_get_u32(&r);
        for (uint32_t k = 0; (k < n) && !r.bad; k++)
        {
            uint32_t plyr = 0, xp = 0;
            rec_get(&r, &plyr, 4);
            rec_get(&r, &xp, 4);
            if (!r.bad && (plyr < PLAYERS_MAX))
                world_set_player_xp((PlayerNumber)plyr, xp);
        }
        ok = !r.bad;
    }
    if (ok && (r.len - r.pos >= 8) && (rec_peek_u32(&r) == WORLD_OUTPOSTS_MAGIC))
    {
        rec_get_u32(&r);
        const uint32_t n = rec_get_u32(&r);
        if (!r.bad && (n <= r.len - r.pos))
        {
            if (!world_outposts_load(r.buf + r.pos, n)) r.bad = true;
            r.pos += n;
        } else
            r.bad = true;
        ok = !r.bad;
    }
    if (ok && (r.len - r.pos >= 12) && (rec_peek_u32(&r) == WORLD_STARTGOLD_MAGIC))
    {
        rec_get_u32(&r);
        int64_t gold = 0;
        rec_get(&r, &gold, 8);
        if (!r.bad && (gold >= 0))
            W.start_money = (GoldAmount)gold;
        ok = !r.bad;
    }
    world_raids_reset();
    if (ok && (r.len - r.pos >= 8) && (rec_peek_u32(&r) == WORLD_RAIDS_MAGIC))
    {
        rec_get_u32(&r);
        const uint32_t n = rec_get_u32(&r);
        if (!r.bad && (n <= r.len - r.pos))
        {
            world_raids_load(r.buf + r.pos, n);
            r.pos += n;
        } else
            r.bad = true;
        ok = !r.bad;
    }
    if (ok && (r.len - r.pos >= 8) && (rec_peek_u32(&r) == WORLD_KEYS_MAGIC))
    {
        rec_get_u32(&r);
        const uint32_t n = rec_get_u32(&r);
        for (uint32_t k = 0; (k < n) && !r.bad; k++)
        {
            uint32_t plyr = 0;
            uint64_t token = 0;
            rec_get(&r, &plyr, 4);
            rec_get(&r, &token, 8);
            if (!r.bad && (plyr < PLAYERS_MAX))
                seat_tokens[plyr] = token;
        }
        ok = !r.bad;
    }
    if (ok && (r.len - r.pos >= 8) && (rec_peek_u32(&r) == WORLD_STATS_MAGIC))
    {
        rec_get_u32(&r);
        const uint32_t n = rec_get_u32(&r);
        for (uint32_t k = 0; (k < n) && !r.bad; k++)
        {
            uint32_t v[5] = {0, 0, 0, 0, 0};
            rec_get(&r, v, sizeof(v));
            if (!r.bad && (v[0] < PLAYERS_MAX))
            {
                /* (the console's four; the Keeper panel's others come with the REC2 extra, read after this) */
                struct WorldPlayerStats st = *world_player_stats((PlayerNumber)v[0]);
                st.hearts = v[1];
                st.outposts = v[2];
                st.portals = v[3];
                st.play_turns = v[4];
                world_set_player_stats((PlayerNumber)v[0], &st);
            }
        }
        ok = !r.bad;
    }
    if (ok && (r.len - r.pos >= 12) && (rec_peek_u32(&r) == WORLD_PERKS_MAGIC))
    {
        rec_get_u32(&r);
        const uint32_t n = rec_get_u32(&r);
        const uint32_t slots = rec_get_u32(&r);
        if ((slots > 1024) || (n > 65536))
            r.bad = true;
        for (uint32_t k = 0; (k < n) && !r.bad; k++)
        {
            uint64_t token = 0;
            uint8_t level[1024];
            rec_get(&r, &token, 8);
            rec_get(&r, level, slots);
            struct WorldPerks *pk = r.bad ? NULL : world_perks_of(token, true);
            if (pk != NULL)
                memcpy(pk->level, level, (slots < WORLD_PERK_SLOTS) ? slots : WORLD_PERK_SLOTS);
        }
        ok = !r.bad;
    }
    TbBool had_key = false;
    if (ok && (r.len - r.pos >= 4 + NETSEC_KEY_LEN) && (rec_peek_u32(&r) == WORLD_SKEY_MAGIC))
    {
        rec_get_u32(&r);
        uint8_t wsec[NETSEC_KEY_LEN];
        rec_get(&r, wsec, NETSEC_KEY_LEN);
        if (!r.bad && !blob_resync)
        {
            netsec_world_key_set(wsec);
            had_key = true;
        }
        memset(wsec, 0, sizeof(wsec));
        ok = !r.bad;
    }
    if (!blob_resync)
        coop_clear(); /* a save from before co-op has no pairs */
    if (ok && (r.len - r.pos >= 8) && (rec_peek_u32(&r) == WORLD_COOP_MAGIC))
    {
        rec_get_u32(&r);
        const uint32_t n = rec_get_u32(&r);
        for (uint32_t k = 0; (k < n) && !r.bad; k++)
        {
            uint32_t v[2] = {0, 0};
            uint64_t held = 0;
            rec_get(&r, v, sizeof(v));
            rec_get(&r, &held, 8);
            if (!r.bad && !blob_resync && (v[0] < PLAYERS_MAX) && (v[1] <= PLAYERS_MAX))
            {
                coop_partner[v[0]] = (int16_t)v[1];
                coop_held[v[0]] = held;
            }
        }
        ok = !r.bad;
    }
    if (!blob_resync)
        coop_seats_clear(); /* a save from before party dungeons: every seat a solo one */
    if (ok && (r.len - r.pos >= 8) && (rec_peek_u32(&r) == WORLD_COOPSEATS_MAGIC))
    {
        rec_get_u32(&r);
        const uint32_t n = rec_get_u32(&r);
        for (uint32_t k = 0; (k < n) && !r.bad; k++)
        {
            uint32_t plyr = 0;
            uint64_t partner = 0, played = 0;
            rec_get(&r, &plyr, 4);
            rec_get(&r, &partner, 8);
            rec_get(&r, &played, 8);
            if (r.bad || blob_resync || (plyr >= PLAYERS_MAX))
                continue;
            seat_partner_tokens[plyr] = partner;
            if (played == SEAT_PLAYED_TO_FREE)
                pmask_add(&seats_to_free, (PlayerNumber)plyr);
            else
                seat_played_at[plyr] = played;
        }
        ok = !r.bad;
    }
    if (ok)
        ok = world_extras_read(&r);
    if (ok)
        for (int k = 0; k < W.keeper_count; k++)
            if (W.keepers[k].slot >= 0 && W.keepers[k].slot < PLAYERS_MAX)
                undead_bind(k, W.keepers[k].slot);
    world_train_test_after_load(); /* (test hook KFX_WORLD_TRAINTEST) */
    world_ruletest_after_load(); /* (test hook KFX_RULETEST=load) */
    free(raw);
    if (!ok || !world_init_state())
    {
        ERRORLOG("World: saved world is damaged");
        world_level_end();
        return false;
    }
    W.last_shift_turn = game.play_gameturn;
    W.first_turn_pending = false; /* a loaded game already owns its resources */
    W.rebind_hearts = true;
    /* Older snapshots lack WID1. Reopening any of the same world's auto
     * saves must choose the same ID, including tagged copies of a seed. */
    if (!career_world && !blob_resync && world_endless_active()) {
        uint8_t pub[NETSEC_KEY_LEN] = {0};
        netsec_world_key(pub,NULL);
        uint64_t h = UINT64_C(14695981039346656037);
        for (size_t i = 0; i < sizeof(pub); ++i)
            h = (h ^ pub[i]) * UINT64_C(1099511628211);
        for (const unsigned char *p = (const unsigned char *)W.seed_text; *p; ++p)
            h = (h ^ *p) * UINT64_C(1099511628211);
        career_world = h ? h : 1;
    }
    if (!blob_resync && !had_key)
        world_tokens_to_key();
    server_admin_log("world", "Loaded world seed %s: %lu chunks explored, %d keepers, %d portals", W.seed_text,
        (unsigned long)W.store.count, W.keeper_count, W.portal_count);
    SYNCLOG("World: loaded seed %s at origin (%d,%d), %lu chunks stored, %d keepers, %d portals", W.seed_text,
        (int)W.origin_cx, (int)W.origin_cy, (unsigned long)W.store.count, W.keeper_count, W.portal_count);
    SYNCLOG("World: loaded player 0 at %u XP (level %d), outposts %s (%u bytes of their state), start gold %ld",
        (unsigned)world_player_xp(PLAYER0), world_player_level(PLAYER0), (world_outposts_save_size() > 0) ? "on" : "off",
        (unsigned)world_outposts_save_size(), (long)W.start_money);
    if (!blob_resync)
    {
        world_caretaker_after_load(); /* a loaded world starts no caretaker (2026-12-16) */
        long guard = 0;
        for (ThingIndex i = get_list_for_thing_class(TCls_Creature)->index; i && guard++ < THINGS_COUNT; )
        {
            struct Thing *thing = thing_get(i);
            if (thing_is_invalid(thing))
                break;
            restore_ritual_health(thing, false);
            i = thing->next_of_class;
        }
    }
    return true;
}

TbBool world_load_blob_for_resync(const unsigned char *data, uint32_t len)
{
    blob_resync = true;
    const TbBool ok = world_load_blob(data, len);
    blob_resync = false;
    if (!ok)
        return false;
    /* the host's game state already has the hearts bound and the ground explored */
    W.rebind_hearts = false;
    ceiling_init();
    return true;
}

void world_after_resync(void)
{
    if (!W.active)
        return;
    navigation_colours_refresh();
    light_stat_refresh();
    if (world_paged)
    {
        for (struct WorldPage *pg = wp_first(); pg != NULL; pg = pg->next)
            panel_map_update((MapSubtlCoord)pg->cx * CHUNK_STL, (MapSubtlCoord)pg->cy * CHUNK_STL, CHUNK_STL, CHUNK_STL);
    } else
        panel_map_update(0, 0, game.map_subtiles_x, game.map_subtiles_y);
}

TbBool world_view_slab(MapSlabCoord *slb_x, MapSlabCoord *slb_y)
{
    return W.active && view_slab(slb_x, slb_y);
}

TbBool world_user_view_slab(int user, MapSlabCoord *slb_x, MapSlabCoord *slb_y)
{
    return W.active && (user >= 0) && (user < MAX_NET_USERS) && user_view_slab((NetUserId)user, slb_x, slb_y);
}

void world_remove_thing_quietly(struct Thing *thing)
{
    remove_thing_quietly(thing);
}

void world_load_none(void)
{
    world_level_end();
}

/******************************************************************************/
/* for the heroes outposts (world_outpost.c) */
struct WgWorld *world_generator(void)
{
    return W.active ? W.gen : NULL;
}

int world_stamp_count(void)
{
    return W.active ? W.stamp_count : 0;
}

TbBool world_stamps_overlap(int64_t x1, int64_t y1, int64_t x2, int64_t y2)
{
    if (!W.active || (W.gen == NULL))
        return false;
    for (int k = 0; k < W.stamp_count; k++)
    {
        int64_t ax1, ay1, ax2, ay2;
        stamp_rect(&W.stamps[k], &ax1, &ay1, &ax2, &ay2);
        if ((x1 <= ax2) && (ax1 <= x2) && (y1 <= ay2) && (ay1 <= y2))
            return true;
    }
    return false;
}

TbBool world_engine_slab_unloaded(int64_t wx, int64_t wy, MapSlabCoord *ex, MapSlabCoord *ey)
{
    if (!W.active || !world_paged)
        return false;
    *ex = (MapSlabCoord)engine_slab_x(wx);
    *ey = (MapSlabCoord)engine_slab_y(wy);
    return true;
}

TbBool world_engine_slab(int64_t wx, int64_t wy, MapSlabCoord *ex, MapSlabCoord *ey)
{
    if (!W.active)
        return false;
    const int64_t x = engine_slab_x(wx), y = engine_slab_y(wy);
    const TbBool loaded = world_paged ? (wp_page_of_slab((MapSlabCoord)x, (MapSlabCoord)y) != NULL)
        : ((x >= 1) && (x <= WORLD_WINDOW_SLABS - 2) && (y >= 1) && (y <= WORLD_WINDOW_SLABS - 2));
    if (!loaded)
        return false;
    *ex = (MapSlabCoord)x;
    *ey = (MapSlabCoord)y;
    return true;
}

int world_loaded_chunk_count(void)
{
    if (!W.active)
        return 0;
    return world_paged ? wp_count() : (WORLD_WINDOW_CHUNKS * WORLD_WINDOW_CHUNKS);
}

long world_stored_chunk_count(void)
{
    return W.active ? (long)W.store.count : 0;
}

int world_loaded_chunks(int32_t *wcx, int32_t *wcy, int max)
{
    int n = 0;
    if (!W.active)
        return 0;
    if (world_paged)
    {
        for (struct WorldPage *pg = wp_first(); (pg != NULL) && (n < max); pg = pg->next)
        {
            wcx[n] = (int32_t)floor_div(world_slab_x_of((int64_t)pg->cx * WORLD_CHUNK_SLABS), WG_CHUNK);
            wcy[n] = (int32_t)floor_div(world_slab_y_of((int64_t)pg->cy * WORLD_CHUNK_SLABS), WG_CHUNK);
            n++;
        }
    } else
    {
        for (int lcy = 0; lcy < WORLD_WINDOW_CHUNKS; lcy++)
            for (int lcx = 0; (lcx < WORLD_WINDOW_CHUNKS) && (n < max); lcx++)
            {
                wcx[n] = W.origin_cx + lcx;
                wcy[n] = W.origin_cy + lcy;
                n++;
            }
    }
    return n;
}
