/** @file dm_lobby.h
 * Endless Keeper: the Deathmatch host owns the roster and the frozen launch snapshot.
 */
#ifndef DK_DM_LOBBY_H
#define DK_DM_LOBBY_H
#include "world_deathmatch.h"
#include "world_dm_arena.h"
#ifdef __cplusplus
extern "C" {
#endif

enum { DmFamilies = 8, DmChatLen = 96, DmLines = 32, DmPort = 5568 };
enum DmCommand { DmcReady, DmcColour, DmcFaction, DmcTeam, DmcHeart, DmcRemove, DmcAdd, DmcSlot };
struct DmMember {
    char name[20];
    uint8_t slot, bot, team, colour, faction, ready, spot, order, progress;
};
enum DmMapType { DmMapProcedural, DmMapCustom, DmMapSeed };
enum DmMapGroup { DmClassicMaps, DmCommunityMaps, DmDeveloperMaps, DmFavorites, DmMapTabs };
enum { DmMapLimit = 512 };
/* Plain display data only. Also retained when a guest re-hosts the board. */
enum { DmMapLanguages = 17 };
struct DmMapMetadata {
    uint8_t start_colour[DmSeatLimit]; /* One-based thumbnail palette. Zero uses start order. */
    char author[64], version[32], created[24], updated[24], description[320];
    struct { char code[4], text[320]; } translation[DmMapLanguages];
};
struct DmMapInfo {
    struct DmMapMetadata meta;
    char name[64];
    uint32_t checksum;
    uint8_t group, players;
    TbBool favorite;
};
struct DmRoster {
    uint32_t revision, seed, closed, session;
    uint8_t owner, epoch;
    uint8_t count, style, map_type, starting;
    char map[64];
    struct DmMember member[DmMaxRealms];
};
struct DmRoom {
    struct DmRoster roster;
    struct WorldGameRules rules;
    struct DmBoard board;
    struct DmArena arena;
    unsigned humans, surrender, timed_out;
    TbBool online; /* Assigned, two-player game with a dedicated referee. */
    TbBool leaving;
    int self;
    TbBool active, host, loading, failed, full, rejoining, detailed, returning;
    struct DmMapMetadata map_meta;
    uint8_t map_group; /* optional preview metadata, outside the v6 roster */
    int download; /* 0..100 while receiving a missing arena, -1 for a cache hit. */
    char chat[2][DmLines][DmChatLen+24];
    int lines[2];
};
extern struct DmRoom dm_room;
struct OnlineMatch;
TbBool dm_online_open(const struct OnlineMatch *match, TbBool dedicated);
void dm_online_message(int source, const char *data, size_t length);
TbBool dm_host(const char *name, TbBool offline);
TbBool dm_connect(const char *name, const char *address, int port);
void dm_leave(void);
const char *dm_world_title(const char *title);
TbBool dm_invite_code(char code[11]);
void dm_advertise(void);
void dm_game_tick(void);
void dm_return_to_lobby(void);
TbBool dm_leave_match(void);
TbBool dm_take_over(void);
TbBool dm_follow_world(const char *title);
void dm_poll(void);
void dm_changed(TbBool board);
int dm_spot_target(int spot);
void dm_set_slots(int ai, int empty);
void dm_command(int cmd, int seat, int value);
void dm_chat(int team, const char *text);
TbBool dm_can_start(void);
TbBool dm_preview_layout(struct DmArena *arena);
void dm_launch(void);
TbBool dm_join_pending(void);
void dm_join_game(void);
void dm_load_progress(int progress);
TbBool dm_loading_turn(void);
TbBool dm_game_reserved(uint64_t ticket);
int dm_ticket_player(uint64_t ticket);
int dm_player(int seat);
int dm_seat(int player);
int dm_at(int cx, int cy);
int dm_shade(int seat);
int dm_occupant(int spot);
int dm_slot(int slot);
uint8_t dm_seat_palette(int seat, TbBool path);
void dm_colour_rgb(int family, int shade, uint8_t rgb[3]);
TbBool dm_generate_board(int side, int biome, uint32_t seed);
int dm_list_maps(void);
int dm_browse_maps(void);
const struct DmMapInfo *dm_map_info(int i);
TbBool dm_read_board(int i, struct DmBoard *board);
TbBool dm_toggle_favorite(int i);
TbBool dm_store_received_map(void);
const char *dm_map_description(const struct DmMapMetadata *meta, const char *language);
TbBool dm_valid_metadata(const struct DmMapMetadata *meta);
TbBool dm_valid_board(const struct DmBoard *b);
TbBool dm_restore_map(const char *name);
void dm_map_key(char *key, size_t size);
TbBool dm_select_map(int i);
TbBool dm_default_board(void);
#ifdef __cplusplus
}
#endif
#endif
