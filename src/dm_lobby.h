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
struct DmRoster {
    uint32_t revision, seed, closed, session;
    uint8_t owner, epoch;
    uint8_t count, style, map_type, starting;
    char map[64];
    struct DmMember member[DmMaxRealms];
};
/* Optional display text. Independent of terrain, match rules and cache keys. */
struct DmMapCredits {
    char author[80], version[24], created[24], updated[24], date[24];
    char description[384], description_es[384];
};
static inline int dm_has_credits(const struct DmMapCredits *c)
{
    return c->author[0] || c->version[0] || c->created[0] || c->updated[0] || c->date[0] ||
           c->description[0] || c->description_es[0];
}
struct DmRoom {
    struct DmMapCredits credits;
    uint16_t map_locks;
    struct DmRoster roster;
    char map_key[64]; /* Host preference only, never sent to other players. */
    struct WorldGameRules rules;
    struct DmBoard board;
    struct DmArena arena;
    unsigned humans;
    int self;
    TbBool active, host, loading, failed, full, rejoining, detailed;
    int download; /* 0..100 while receiving a missing arena, -1 for a cache hit. */
    char chat[2][DmLines][DmChatLen+24];
    int lines[2];
};
extern struct DmRoom dm_room;
TbBool dm_host(const char *name, TbBool offline);
TbBool dm_connect(const char *name, const char *address);
void dm_leave(void);
const char *dm_world_title(const char *title);
void dm_advertise(void);
void dm_game_tick(void);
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
enum DmMapCategory { DmCatalogDeathmatch, DmCatalogClassic };
struct DmMapInfo {
    char title[64];
    int side, players;
    enum DmMapCategory category;
};
int dm_list_maps(void);
const struct DmMapInfo *dm_map_info(int index);
const char *dm_map_key(int index);
const char *dm_map_name(int i);
TbBool dm_select_map(int i);
TbBool dm_default_board(void);
#ifdef __cplusplus
}
#endif
#endif
