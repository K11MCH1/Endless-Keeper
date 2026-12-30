/******************************************************************************/
/** @file world_stream.h
 *     Endless world: a fixed-size map window that slides over a generated world.
 * @par Purpose:
 *     A level with ENDLESS_WORLD(<seed>) in its script is played as a window of
 *     WORLD_WINDOW_CHUNKS x WORLD_WINDOW_CHUNKS chunks (16x16 slabs each) plus a
 *     one-slab rock frame. When the view nears an edge, the whole game state is
 *     shifted by whole chunks (world_shift.c), the chunks left behind are frozen
 *     into a chunk store and the uncovered band is filled from the store or from
 *     the generator (world_gen.c). Nothing here runs on other levels.
 */
/******************************************************************************/
#ifndef DK_WORLD_STREAM_H
#define DK_WORLD_STREAM_H

#include "bflib_basics.h"
#include "globals.h"

#ifdef __cplusplus
extern "C" {
#endif

struct Thing;

#define WORLD_CHUNK_SLABS 16
#define WORLD_CHUNK_SUBTILES (WORLD_CHUNK_SLABS * 3)
#define WORLD_WINDOW_CHUNKS 10
#define WORLD_WINDOW_SLABS (WORLD_WINDOW_CHUNKS * WORLD_CHUNK_SLABS + 2)
/** The window shifts when the view comes within this many chunks of an edge... */
#define WORLD_SHIFT_MARGIN_CHUNKS 3
/** ...by this many chunks. */
#define WORLD_SHIFT_CHUNKS 3

/** True while an endless-world level is being played (after ENDLESS_WORLD was seen). Shared by Endless and DM. */
TbBool world_mode_active(void);
/** True only in Endless-mode worlds: false in Deathmatch and outside world mode. Endless-only systems gate on this. */
TbBool world_endless_active(void);
/** Gameplay shared by Endless worlds and the Deathmatch Endless ruleset.
 * Map paging, networking and the Deathmatch roster still use world_mode_active. */
TbBool world_uses_endless_rules(void);
/** The next world_save_blob is a resync for other machines: no seats' owners, upgrades or the world's key in it. */
void world_blob_for_network(TbBool on);
/** ENDLESS_WORLD script command, at script load: remembers the seed for world_level_start. */
TbBool world_request(const char *seed_text);
/** Endless Mode's New Run: the next ENDLESS_WORLD uses this seed instead of the script's (once). NULL clears it. */
void world_set_next_seed(const char *seed_text);
/** The seed the next world level will use instead of its script's ("" when none). */
const char *world_next_seed_text(void);
/** Generator versions: a world keeps the one it was made with (saved with it; older saves are version 6). */
#define WORLD_GEN_OLDEST 6
/** The version this build gives a new world (test hook KFX_WORLD_GENVERSION=6 or 7). */
#define WORLD_NEW_GEN_VERSION 17 /* Custom generation, 16 Gems from Circle 4, 15 Dark Forest path network, 14 Special dungeons, 13 Terrain blending, 12 Dark Forests and castles, 11 redesigned strongholds (10 from 2026-12-05, 9 from 2026-11-24, 8 from 2026-11-22, 7 from 2026-11-12, 6 before) */
int world_new_gen_version(void);
/** A replay or a network game's host says which version the next new world has (0: this build's). */
void world_set_next_gen_version(int version);
/** The version the next new world will have. */
int world_next_gen_version(void);
/** The world's generator version (0: no world). */
int world_gen_version(void);
/** The seed as written (script or New Run), without a copy's tag: titles, the Keeper Map app, replays. */
const char *world_seed_text(void);
/** Same-seed worlds (2026-12-09, the user: "This should be allowed. Minecraft does."): the world's key, which names its
 *  autosaves and its name in world_names.txt. The seed for the first world of a seed; "<seed>#<c>" for the next ones
 *  (c one of 2-9, a-z), the same world made again with its own saves. Kept in the save as the seed text. */
const char *world_key_text(void);
/** A key's seed and its copy tag: "4242#2" -> "4242", '2'; a plain seed -> itself, 0. False: no seed in it. */
TbBool world_key_split(const char *key, char *seed, size_t seed_len, char *copy);
/** After the level's map files are loaded: generates the first window around the start. */
void world_level_start(void);
/** Every game turn (from update()): shifts the window when needed, wakes keepers, checks hearts. */
void world_process_turn(void);
int forest_perch(MapSlabCoord x, MapSlabCoord y);
unsigned forest_noise(unsigned x, unsigned y);
struct Coord3d;
int forest_kind(int x, int y);
int forest_obstacle_at(int x, int y);
TbBool forest_blocks_step(const struct Thing *thing, const struct Coord3d *pos);
void forest_clip_move(const struct Thing *thing, struct Coord3d *next);
int forest_cover(int sx, int sy);
TbBool forest_grass_slab(MapSlabCoord sx, MapSlabCoord sy);
/** Tall grass alone blocks claiming. Both heights keep their normal cover until claimed. */
TbBool forest_tall_grass_slab(MapSlabCoord sx, MapSlabCoord sy);
/** A thin client's world turn (network play): only this machine's presentation (colours, test shots). */
void world_client_turn(void);
void world_local_turn(void);
void world_client_test_input(void);
/** KFX_WORLD_CLIENTTEST's walk (w<n>): its fixed heading for the first-person look, or -1. */
long world_client_test_look_yaw(void);
/** KFX_WORLD_CLIENTTEST's S<turn> chat line: logs where (chat box or message line) and when after Enter it is shown. */
void world_client_test_chat_shown(const char *text, TbBool chat_box);
void world_client_test_notice(const char *text);
/** A seat's owner: its player's reconnect token (the server's; 0 for none). */
uint64_t world_seat_token(PlayerNumber plyr_idx);
/** An imp's swing at gold (endless worlds): experience from mining. */
void world_imp_mined_gold(struct Thing *creatng);
/** A possessed imp's dig shot mined a valuable slab: the experience of the swing's turns (world_stream.c). */
void world_imp_mined_gold_swing(struct Thing *creatng);
void world_imp_mined_gold_for(struct Thing *creatng, int turns);
void world_set_seat_token(PlayerNumber plyr_idx, uint64_t token);
/** The box made in place of one of this model at a place (endless worlds: no Reveal Map box). */
ThingModel world_box_kind(ThingModel model, MapCoord x, MapCoord y);
/** The world's machine: a user that leaves (or a world that stops and saves) lets go of the creature it possesses. */
void world_user_leaves_creature(int user);
/** A server opening the world: creatures saved possessed by a player who had left are let go (how many). */
int world_release_orphan_possessions(void);
/** A player joined the running world (server): a new start dungeon, gold, the kit, and the view on the heart. */
void world_seat_joined(PlayerNumber plyr_idx);
/* Co-op (2026-11-10): two players who made a party in the World List are allied keepers in the world they enter: allied
   both ways and locked, creatures dropped on each other's ground. The pair is the seats', kept in the save, until a
   dungeon reset of either. */
/** The seat's partner (PLAYER_NONE: none). */
PlayerNumber world_coop_partner(PlayerNumber plyr_idx);
/** Are the two a party's allied keepers: allied both ways and locked (game state, the same on every machine; the
 *  pairs themselves are the server's)? Each can drop creatures on the other's ground. */
TbBool world_coop_allies(PlayerNumber a, PlayerNumber b);
/** A keeper's allied keeper of a party (PLAYER_NONE: none), read from the alliances each turn (world_coop_refresh):
 *  the same on every machine. A party's allies see what each other sees. */
PlayerNumber world_coop_ally(PlayerNumber plyr_idx);
void world_coop_refresh(void);
/** Co-op: enemies made for a keeper in a party are so many levels higher (1, or 0): for a keeper; for the keeper whose
 *  start dungeon is nearest a world slab, or an engine slab. */
int world_coop_level_bonus(PlayerNumber plyr_idx);
int world_coop_level_bonus_at(int64_t wx, int64_t wy);
int world_coop_level_bonus_at_slab(MapSlabCoord slb_x, MapSlabCoord slb_y);
/** Two seats become a pair (false when either has a partner already). */
TbBool world_coop_bond(PlayerNumber a, PlayerNumber b);
/** The seat's pair ends; returns the partner it had (PLAYER_NONE: none). */
PlayerNumber world_coop_unbond(PlayerNumber plyr_idx);
/** A pair's two new seats join the running world: their start dungeons side by side. */
void world_seats_joined_coop(PlayerNumber first, PlayerNumber second);
/** A seat made for a party's second player (its dungeon stands, beside the first's): held for the login with this
 *  key; the key of a held seat (0: not held); the seat held for a key (PLAYER_NONE: none). */
void world_coop_hold_seat(PlayerNumber plyr_idx, uint64_t key);
uint64_t world_coop_held_key(PlayerNumber plyr_idx);
PlayerNumber world_coop_held_seat(uint64_t key);
/** The held seat has its player now. */
void world_coop_seat_taken(PlayerNumber plyr_idx);
/** Party dungeons (2026-11-10): a player's co-op dungeon is a seat of its own (the player's token, and the partner's:
 *  COOP_SEAT_ORPHAN = 1 once the party has ended); solo seats have none. The server's, kept in the save. */
#define COOP_SEAT_ORPHAN UINT64_C(1)
TbBool world_seat_is_coop(PlayerNumber plyr_idx);
uint64_t world_seat_partner_token(PlayerNumber plyr_idx);
/** Makes the seat a co-op seat with this partner (0: a solo seat), played now. */
void world_set_seat_partner_token(PlayerNumber plyr_idx, uint64_t partner_token);
/** The co-op seat of the player with this seat token (PLAYER_NONE: none). */
PlayerNumber world_coop_seat_of(uint64_t token);
/** A co-op seat whose player is away: frozen (no caretaker, keeps no chunk loaded, no raids). */
TbBool world_coop_seat_away(PlayerNumber plyr_idx);
/** Personal dungeons on a persistent server, separate from legacy party seats. */
TbBool world_dormant(PlayerNumber p);
TbBool world_relocating(PlayerNumber p);
void world_residence_left(PlayerNumber p);
void world_residence_return(PlayerNumber p);
void world_residence_request(PlayerNumber p, PlayerNumber q, int what);
void world_residence_place(PlayerNumber p, uint32_t packed_x, uint32_t packed_y);
/** A deleted seat, freed once its player has gone. */
TbBool world_seat_deleted(PlayerNumber plyr_idx);
/** !delete dungeon: the player's dungeon is deleted (its ground made again), the player sent back to the World List. The
 *  server only. */
TbBool world_seat_delete_by_player(PlayerNumber plyr_idx);
/** The server program's Reset: the dungeon is deleted and the seat cleared (its player comes in again as a new one). */
TbBool world_seat_delete_by_server(PlayerNumber plyr_idx, char *why, size_t why_len);
/** A player plays under this name now: every seat with its token takes it. */
void world_seats_rename(uint64_t token, const char *name);
/** Start again (2026-11-08): may this defeated keeper's seat start again (an endless world's human seat)? */
TbBool world_seat_can_respawn(PlayerNumber plyr_idx);
/** Frees the defeated keeper's seat (its leftovers nobody's, its records from zero) and gives it to the same player
 *  again with a new start dungeon at the next spawn point. Game state: the server, or the one machine, does it. */
TbBool world_seat_respawn(PlayerNumber plyr_idx);
/** Dungeon reset (2026-11-09, Keeper Server's /reset): the keeper's dungeon is wiped (its ground made again from the
 *  generator) and the same seat starts elsewhere with a new start dungeon, keeping level, XP, research and upgrades.
 *  False (and why) when it can't. Game state: the server, or the one machine, does it. */
TbBool world_seat_reset(PlayerNumber plyr_idx, char *why, size_t why_len);
/** This machine's camera to its keeper's heart (false while the heart isn't known here yet). */
TbBool world_local_camera_to_heart(void);
/** After each game turn, once game.play_gameturn has moved on (between turns, like a save from the menu). */
void world_after_turn(void);
/** When the level ends or another level is loaded: frees the world. */
void world_level_end(void);

/** Computer keepers that are generated but haven't seen the player yet don't run their AI. */
TbBool world_keeper_is_passive(PlayerNumber plyr_idx);
TbBool world_pays_at_nearest_treasury(PlayerNumber plyr_idx);
uint64_t world_seed(void);
/** The biome at an engine subtile (world levels). */
int world_biome_at_subtile(MapSubtlCoord stl_x, MapSubtlCoord stl_y);
/** Generator version 7's five provinces count as their parent biome wherever a table has the eight biomes of
 *  versions 2-6: lava ocean and lava rivers are Volcanic, flooded ocean and flooded rivers Flooded, Dead Man's Land
 *  Earthen. The eight are themselves. */
int world_biome_parent(int biome);
/** Does the player own a portal that stands in one of these biomes (a mask of 1 << biome; a province counts as its
 *  parent)? From the world's portal list, so portals on ground that isn't loaded count too. */
struct Room;
/** The portal a keeper's new creatures come from: its first portal; when that is lost, the one nearest its Heart
 *  (INVALID_ROOM: none of its portals is loaded, or not an endless world). */
struct Room *world_spawn_portal(PlayerNumber plyr_idx);
/** A seat begins again: its first portal is chosen again. */
void world_spawn_portal_reset(PlayerNumber plyr_idx);
/** The keeper's Heart moved beside this portal (world_migrate.c, the user 2026-11-28): it is the main portal from now on,
 *  where new creatures come in and leaving ones go out (until it is lost: then the one nearest the Heart comes in). */
void world_spawn_portal_set_main(PlayerNumber plyr_idx, const struct Room *room);
/** The portal a leaving creature makes for: its keeper's main portal, when a migration chose it and the creature can get
 *  there; INVALID_ROOM: the nearest portal, as the game does. */
struct Thing;
struct Room *world_leave_portal(struct Thing *creatng);
TbBool world_player_owns_portal_in(PlayerNumber plyr_idx, uint32_t biome_mask);
/** Version 7 worlds: is the land in this box of world slabs fit to build on: no Dead Man's Land and no ocean (nor,
 *  with no_provinces, the river provinces either), its biomes sampled every 8 slabs? Always true in a version 6
 *  world. */
TbBool world_land_fits(int64_t x1, int64_t y1, int64_t x2, int64_t y2, TbBool no_provinces);
int world_biome_at_engine_slab(MapSlabCoord slb_x, MapSlabCoord slb_y);
TbBool world_player_heart_loaded(void);
/** Network resync: the host's world over this machine's (no exploration or heart binding after it), and then,
 *  after the host's navigation mesh is in, what derives from the map. */
TbBool world_load_blob_for_resync(const unsigned char *data, uint32_t len);
void world_after_resync(void);
/** From a replay (LTK_WorldBudget): the chunk and book budgets from that turn on. */
void world_replay_budget_set(uint32_t turn, uint16_t ops, uint16_t steps);
/** A human player's heart isn't in a frozen chunk. */
TbBool world_human_heart_loaded(PlayerNumber plyr_idx);
/** A human player of the endless world: PLAYER0, or (network games) another user's player; not a world keeper,
 *  heroes or neutral. */
TbBool world_player_is_human(PlayerNumber plyr_idx);
/** Check a neutral recruit and notify a blocked Keeper once while full. */
TbBool world_can_recruit_neutral(PlayerNumber p, const struct Thing *neutral);
#define WORLD_MAX_KEEPERS 256 /* permanent computer identities, including sleeping and destroyed keepers */
/** Who holds a player slot: a world keeper (1000 + its index; slots are reused) or the player number itself. */
int32_t world_player_identity(PlayerNumber plyr_idx);
/** Is this player number held by a world keeper (not a seat)? */
TbBool world_player_is_keeper(PlayerNumber plyr_idx);
/** The players a human seat can take in a network world, in the order they are given out. */
int world_seat_players(const PlayerNumber **seats);
TbBool world_view_slab(MapSlabCoord *slb_x, MapSlabCoord *slb_y);
/** Where a user is looking (possessed creature or dungeon camera): game state, the same on every machine. */
TbBool world_user_view_slab(int user, MapSlabCoord *slb_x, MapSlabCoord *slb_y);
/* Replace an engine slab with the closest loaded matching guard post. */
TbBool world_dm_guard_post(const struct Thing *guard, MapSlabCoord *x, MapSlabCoord *y);
void world_slab_to_world(MapSlabCoord slb_x, MapSlabCoord slb_y, int64_t *wx, int64_t *wy);
/** This machine's camera goes to a map position (the camera is local: nothing is loaded for it). */
TbBool world_local_camera_to(MapCoord x, MapCoord y);
TbBool world_local_camera_to_heart(void);
TbBool world_user_view_to(MapCoord x, MapCoord y);
TbBool world_user_view_to_heart(void);
void world_remove_thing_quietly(struct Thing *thing);
/** Is a world chunk made already (stored, or on the map)? */
TbBool world_chunk_made(int32_t cx, int32_t cy);
/** Slabs from a world slab to the nearest player start. */
double world_dist_to_nearest_start(int64_t x, int64_t y);
/** The keeper whose start is nearest a world slab (PLAYER_NONE: none); circles (world_circles.c) go by it. */
PlayerNumber world_nearest_start_player(int64_t wx, int64_t wy);
/** Initial level of a generated thing, with the start copy's slab offset (zero for ordinary chunks). */
struct WgThing;
uint8_t world_generated_thing_level(const struct WgThing *wt, int64_t dx, int64_t dy);
/** The world's generator (NULL outside a world). */
struct WgWorld *world_generator(void);
/** The other human seats' copies of the start: how many, and does one lie in this box of world slabs? */
int world_stamp_count(void);
TbBool world_stamps_overlap(int64_t x1, int64_t y1, int64_t x2, int64_t y2);
/** The engine slab of a world slab, when it is on the map now (a loaded page, or inside the window). */
TbBool world_engine_slab(int64_t wx, int64_t wy, MapSlabCoord *ex, MapSlabCoord *ey);
/** Dig marks anywhere (2026-12-02): is the engine slab's ground loaded (always, outside a paged world); a mark on ground
 *  that is not loaded is held (add) or let go (!add), true when the slab is not loaded (the caller does nothing more);
 *  is one held there for the player. */
TbBool world_slab_loaded(MapSlabCoord slb_x, MapSlabCoord slb_y);
TbBool world_dig_mark_unloaded(MapSlabCoord slb_x, MapSlabCoord slb_y, PlayerNumber plyr_idx, TbBool add);
TbBool world_dig_mark_held(MapSlabCoord slb_x, MapSlabCoord slb_y, PlayerNumber plyr_idx);
/** Check a queued Imp job against the current terrain. Cancel a bad mark once visible. */
TbBool world_check_dig_task(PlayerNumber p, MapSubtlCoord x, MapSubtlCoord y);
/** A computer keeper of the world (world_keeper_ai.c): its record, by its player slot. */
struct WorldKeeperInfo {
    int index;
    uint32_t id_hash;      /* the same for this keeper in every load of the world (its personality comes from it) */
    TbBool active, set_up;
    int64_t heart_x, heart_y;
    int32_t threat_radius;
    long days_alone;       /* world days since a human was last near it (0: not known) */
};
TbBool world_keeper_of_player(PlayerNumber plyr_idx, struct WorldKeeperInfo *out);
/** A keeper of a rival pair (world_rivals.c): what the generator made of its pair, and its rival now. */
struct WorldKeeperRival {
    int index;                        /* its keeper record */
    int rival_index;                  /* its rival's record, -1 while the rival is not on record */
    PlayerNumber rival;               /* its rival's player; PLAYER_NONE while it has none (no colour, not set up, destroyed) */
    TbBool active, rival_active;      /* awake */
    uint8_t which;                    /* 1: the pair's first keeper (west or north), 2: the second */
    uint8_t field_kind;               /* WgField */
    int64_t heart_x, heart_y, rival_heart_x, rival_heart_y, field_x, field_y; /* world slabs */
    int32_t field_half, field_width;
    int32_t pair_cx, pair_cy;         /* the pair's name: its first keeper's start chunk */
};
/** False when the player is no computer keeper of a rival pair. */
TbBool world_keeper_rival(PlayerNumber plyr_idx, struct WorldKeeperRival *out);
/** The portals the world knows (world slabs, owner or -1); returns how many were written. */
int world_portals_list(int64_t *x, int64_t *y, int *owner, int max_portals);
/** The world apart (2026-11-14, chunked worlds): the far corner of the world plane, from world slab WORLD_APART_MIN
 *  on in both x and y, is nobody's ground. The generator is never asked for its chunks: they load as plain rock with
 *  nothing in them. They are never stored and never remembered on the map when they freeze, so the next time they
 *  load they are rock again. None of the world's systems (wild packs, raids, outposts, circles, the dark, the
 *  Misdeeds' counters) acts there: it is a second, empty world on the same map, where a World Boss arena is cut for
 *  each fight (world_boss.c) and nothing else can ever be in the way. It is 400,000 slabs from the world's start: a
 *  creature would walk for days to get near it, and the generator's ground simply ends there. */
#define WORLD_APART_MIN 400000
TbBool world_apart_slab(int64_t wx, int64_t wy);                        /* world slabs */
TbBool world_apart_engine_slab(MapSlabCoord slb_x, MapSlabCoord slb_y); /* engine slabs (false outside a chunked world) */
TbBool world_apart_thing(const struct Thing *thing);                    /* where a thing stands */
/** Chunked world: the engine slab of a world slab, loaded or not (a joined player's camera can go to ground the
 *  server will stream once the camera is there). */
TbBool world_engine_slab_unloaded(int64_t wx, int64_t wy, MapSlabCoord *ex, MapSlabCoord *ey);
/** The world chunks on the map now; returns how many (at most max). */
int world_loaded_chunks(int32_t *wcx, int32_t *wcy, int max);
/** How many chunks are loaded now; how many the world keeps (explored). */
int world_loaded_chunk_count(void);
TbBool world_stream_can_scout(void);
long world_stored_chunk_count(void);

/** Development timer (KFX_WORLD_PROFILE=1, any level): world_prof_now() is 0 when it is off; world_prof_add adds
 *  the time since t0 to a section; every 200 game turns the averages and maxima are logged. */
enum WorldProfSection {
    WPS_Turn = 0, WPS_Packets, WPS_Things, WPS_Rooms, WPS_Dungeons, WPS_Research, WPS_Events, WPS_Script,
    WPS_Computers, WPS_Players, WPS_Lighting, WPS_World, WPS_Chunks, WPS_Frame,
    WPS_CmCollect, WPS_CmLoad, WPS_CmFreeze, WPS_CmAfter, WPS_CmScores, WPS_CmGold,
    WPS_FzRecord, WPS_FzClear, WPS_LdData, WPS_LdFill, WPS_RfNav, WPS_RfCeil, WPS_RfLight, WPS_RfPanel,
    WPS_PkChecksum, WPS_PkWrite, WPS_PkUsers,
    /* the things of a turn by kind, and route finding: summed over a turn (world_prof_sum) */
    WPS_TCreatures, WPS_TTraps, WPS_TShots, WPS_TObjects, WPS_TEffects, WPS_TOther, WPS_Path, WPS_Needs, WPS_CombatSearch, WPS_Doors, WPS_COUNT
};
int64_t world_prof_now(void);
/** Switches the timer on for the rest of the run (lag_watch.c, after a lag). */
void world_prof_force_on(void);
void world_prof_add(int section, int64_t t0);
/** Adds the time since t0 to a section shown as a total a turn (many calls a turn). */
void world_prof_sum(int section, int64_t t0);
#include "kfx/profiling/KfxProfilingC.h"
/* each section is a Tracy zone too (KEEPERFX_TRACY builds), named by its statement */
#define WORLD_PROF(section, stmt) do { KFX_C_ZONE_BEGIN(wp_zone_, #stmt); const int64_t wp_t0_ = world_prof_now(); stmt; \
    world_prof_add((section), wp_t0_); KFX_C_ZONE_END(wp_zone_); } while (0)
/** True when the endless level runs on the chunked (paged) world rather than the sliding window. */
TbBool world_is_chunked(void);
/** Slab kinds in a box of engine slabs, whether loaded or not: loaded chunks are read from the map, frozen ones
 *  from the chunk store, the rest from the generator. Nothing is loaded or registered. kinds and player_owned
 *  hold (x2-x1+1)*(y2-y1+1) cells, row by row; player_owned is 1 where plyr_idx owns the slab. */
TbBool world_read_slab_box(MapSlabCoord x1, MapSlabCoord y1, MapSlabCoord x2, MapSlabCoord y2, uint8_t *kinds,
    uint8_t *player_owned, PlayerNumber plyr_idx);
/** The same without reading anything (it costs nothing): the slabs of chunks that are neither loaded nor remembered
 *  from an earlier read are given as rock, and *unknown counts those chunks. */
TbBool world_read_slab_box_known(MapSlabCoord x1, MapSlabCoord y1, MapSlabCoord x2, MapSlabCoord y2, uint8_t *kinds,
    uint8_t *player_owned, PlayerNumber plyr_idx, int *unknown);
/** Chunked world: loads the chunks within r of the chunk holding an engine slab now (a raid's landing spot).
 *  Returns how many were loaded. */
int world_load_chunks_round(MapSlabCoord slb_x, MapSlabCoord slb_y, int r);
/** Test hooks (Strays): the engine slab 6 chunks east of the start, its chunks loaded; and a chunk frozen at once. */
TbBool world_test_archived(PlayerNumber p);
TbBool world_test_sleep_save(PlayerNumber p);
TbBool world_test_release(PlayerNumber p);
TbBool world_test_stray_spot(MapSlabCoord *sx, MapSlabCoord *sy);
void world_test_stray_freeze(MapSlabCoord sx, MapSlabCoord sy);
/** The same round a world slab (loaded or not). */
int world_load_chunks_round_world(int64_t wx, int64_t wy, int r);
/** Incremental version of world_load_chunks_round_world: loads at most max_chunks missing chunks in the (2r+1)^2
 *  square and returns how many missing chunks remain (0 when all are loaded or no room is left). */
int world_load_chunks_round_world_step(int64_t wx, int64_t wy, int r, int max_chunks);
/** Chunked world, a raid's landing: loads the chunk holding an engine slab now, and has the eight round it come in
 *  first in the chunk manager's next passes (one turn's work spread over a few). Returns how many were loaded now. */
int world_load_chunks_landing(MapSlabCoord slb_x, MapSlabCoord slb_y);
/** The same for a world slab (loaded or not). */
int world_load_chunks_landing_world(int64_t wx, int64_t wy);
/** Chunked world: reads up to `budget` chunks of a box of engine slabs that aren't loaded into world_read_slab_box's
 *  cache ahead of time (no effect on the game; it only spreads the work). Returns how many it read. */
int world_peek_warm(MapSlabCoord x1, MapSlabCoord y1, MapSlabCoord x2, MapSlabCoord y2, int budget);

/** Minimap: the panel colour code of an engine subtile outside the loaded window (or in the frame), from
 *  the map memory. 0 (unexplored) when nothing is remembered. Never generates or loads anything. */
unsigned short world_minimap_code(MapSubtlCoord stl_x, MapSubtlCoord stl_y);
/** A joined machine: a page its server stops sending, kept on the minimap (its colour codes). */
void world_memory_remember_page(int32_t pcx, int32_t pcy, const unsigned short *panel);

/** Full-screen (parchment) map: it shows a game-map-sized view of the world that can be scrolled beyond the
 *  loaded window; outside the window it draws the map memory. These are local view settings, not game
 *  state. The view's top-left engine slab (outside 0..map_tiles when scrolled away); the view is centred
 *  on the camera again whenever the map is opened. */
void world_parchment_view_origin(MapSlabCoord *slb_x, MapSlabCoord *slb_y);
/** The same for a view of width x height pixels at block pixels per slab, and how many pixels of the top left
 *  slab are scrolled out of sight (0..block-1): the view scrolls smoothly, a pixel at a time. */
void world_parchment_view(long width, long height, long block, MapSlabCoord *slb_x, MapSlabCoord *slb_y,
    long *off_x, long *off_y);
void world_parchment_scroll(int dx_slabs, int dy_slabs);
/** Scrolls by 1/256 slabs (and stops a glide). */
void world_parchment_scroll_fine(int64_t dx, int64_t dy);
/** Centres the map on the player's Dungeon Heart immediately. */
void world_parchment_home(void);
/** The full-screen map's middle goes to this world slab at once (a World Boss fight keeps it on the arena). */
void world_parchment_centre_on(int64_t wx, int64_t wy);
/** Glides the view to an engine subtile (a battle). */
void world_parchment_glide_to_subtile(MapSubtlCoord stl_x, MapSubtlCoord stl_y);
/** Moves a glide on by this much real time (each frame). */
void world_parchment_glide(float seconds);
/** Test hook KFX_WORLD_MAPEDGE: true while it puts the game's mouse at the window's edges (the system cursor is
 *  elsewhere, so the window check would say the mouse is outside). */
TbBool world_test_mouse_in_window(void);
/** Engine slab of the player's Dungeon Heart, also while its chunk is dropped (then outside the window). */
TbBool world_parchment_heart(MapSlabCoord *slb_x, MapSlabCoord *slb_y);
/** PckA_ZoomFromMap for a subtile outside the loaded window: moves the window there, in the game turn, and
 *  rewrites the subtile into the new window. Returns true if it moved the window. */
TbBool world_zoom_from_map(int user, int32_t *stl_x, int32_t *stl_y);
/** After the zoom packet: puts the local cameras on the new position if the window moved. */
void world_after_zoom_from_map(int user);

/** Saves: the world state as one blob (malloc'd, caller frees), and loading it back. */
TbBool world_save_blob(unsigned char **data, uint32_t *len);
/** Detach a private snapshot for disk only. The worker receives no live game pointers. */
void world_drop_save_pages(void);
/* Local save only. The worker returns the raw allocation after packing.
 * The main thread can borrow it again only after joining that worker. */
struct WorldSaveScratch {
    unsigned char *data;
    uint32_t cap;
    int mode;
    struct WorldPageSnapshot *pages;
    int local_defaults;
};
void world_release_capture(struct WorldSaveScratch *scratch);
TbBool world_finish_capture(struct WorldSaveScratch *scratch, unsigned char *raw, uint32_t len);
TbBool world_capture_save(unsigned char **data, uint32_t *len, TbBool *deferred, struct WorldSaveScratch *scratch);
TbBool world_pack_capture(const unsigned char *raw, uint32_t len, unsigned char **data, uint32_t *stored);
TbBool world_load_blob(const unsigned char *data, uint32_t len);
/** What world_blob_check says of a saved world. */
enum WorldBlobCheck {
    WBC_Ok = 0,
    /** Made by a build this one can't read (e.g. chunk pages kept as raw memory of other map cells). */
    WBC_Incompatible,
    /** Cut short or not a world. */
    WBC_Damaged,
};
/** Reads a saved world without loading it (nothing changes), as far as the chunk pages, so a load can refuse a
 *  world it couldn't restore before it changes anything. why (may be NULL) gets the reason in plain text. */
enum WorldBlobCheck world_blob_check(const unsigned char *data, uint32_t len, char *why, size_t why_len);
/** Called after a save without a world blob was loaded: no world. */
void world_load_none(void);

/** Remember and restore a seat's camera pose (world position, rotation, zoom, tilt) across exit/load/rejoin. */
void world_camera_remember_user(int user);
TbBool world_camera_restore_user(int user, PlayerNumber plyr_idx);

/** Test hook KFX_WORLD_TESTLIQUID: a thin client notes a sound the server's stream made it play. */
void world_test_note_sample(long smptbl_idx);

#ifdef __cplusplus
}
#endif
#endif
