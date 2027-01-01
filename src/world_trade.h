/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_trade.h
 *     Endless Keeper: Player-to-player Trading System (Creatures, Gems, Prisoners, Gold).
 */
/******************************************************************************/
#ifndef DK_WORLD_TRADE_H
#define DK_WORLD_TRADE_H

#include <stdint.h>
#include <stddef.h>
#include "globals.h"
#include "bflib_basics.h"

#ifdef __cplusplus
extern "C" {
#endif

struct Event;
struct WorldKeepsakeGem;

#define WORLD_TRADE_SESSIONS 8
#define WORLD_TRADE_SLOTS    20

enum WorldTradeKind {
    WTrK_None = 0,
    WTrK_Creature = 1,
    WTrK_Gem = 2,
    WTrK_Prisoner = 3,
};

/** Sub-commands carried inside PckA_WorldKeeperPanel when (par1 >> 28) == WTrA_Packet. */
#define WTrA_Packet 10
enum WorldTradeSub {
    WTrSub_Invite       = 1, /* par2 = target player */
    WTrSub_AcceptInvite = 2, /* par2 = inviter player */
    WTrSub_RefuseInvite = 3, /* par2 = inviter player */
    WTrSub_SetSlot      = 4, /* par1[0..7]=slot, par1[8..15]=kind, par2=thing_idx or gem_slot */
    WTrSub_SetGold      = 5, /* par2 = gold amount */
    WTrSub_Accept       = 6, /* par2 = displayed offer revision */
    WTrSub_Close        = 7, /* close/cancel trade session */
};

#pragma pack(1)

struct WorldTradeSlot {
    uint8_t kind;        /* WTrK_* */
    uint16_t cr_model;    /* ThingModel for Creature/Prisoner */
    uint8_t cr_level;    /* 1..10 */
    uint8_t gem_grade;   /* 1..10 for Gem */
    uint16_t ref_id;     /* ThingIndex (Creature/Prisoner) or inventory slot (Gem) */
    uint8_t paydays_owed;    /* Creature only. Reuse two reserved bytes on the wire. */
    int8_t paydays_advanced;
    int32_t creation_turn; /* distinguish recycled creature slots */
    int32_t cr_health;
    int32_t cr_max_hp;
    /* Mirror of WorldKeepsakeGem fields so both thin clients can render gem title + full tooltip */
    uint32_t gem_id;
    uint8_t gem_flags;
    uint8_t gem_stat[3];
    uint8_t gem_val[3];
    uint8_t gem_pct;
    uint8_t gem_passive;
    uint8_t gem_pval, gem_passive2, gem_pval2, gem_curse, gem_boss;
    uint8_t gem_spell;
    uint16_t gem_found_day;
};

struct WorldTradeSide {
    int8_t plyr;         /* PlayerNumber or -1 */
    uint8_t accepted;    /* 1 when this player clicked Accept */
    uint8_t pad[2];
    uint32_t gold;
    struct WorldTradeSlot slots[WORLD_TRADE_SLOTS];
};

struct WorldTradeSession {
    uint8_t active;
    uint8_t pad;
    uint16_t seq;
    uint32_t err_turn;
    uint32_t revision; /* changes on opening and editing, never just on acceptance */
    uint8_t error;
    int8_t error_player;
    struct WorldTradeSide side[2];
};

struct WorldTrade {
    uint32_t next_revision;
    PlayerBitFlags invites[PLAYERS_MAX]; /* invites[receiver] has bit inviter set */
    struct WorldTradeSession sessions[WORLD_TRADE_SESSIONS];
};

#pragma pack()

/** Register the built-in flashing handshake event icon ("ENDLESS_TRADE_INVITE"). */
void world_trade_register_icons(void);
/** Reset all trade state (new game / load). */
void world_trade_reset(void);
void world_trade_seat_freed(PlayerNumber p);
void world_trade_forget_creature(ThingIndex idx);
/** Server side, after checking session membership and the other player. */
void world_trade_confirm(struct WorldTradeSession *s, int side, uint32_t revision);
/** Server-side turn tick: clean up disconnected/invalid players in trades or invites. */
void world_trade_turn(void);
/** Server-side packet handler for PckA_WorldKeeperPanel with what == WTrA_Packet. */
void world_trade_packet(PlayerNumber p, unsigned long par1, unsigned long par2);
/** Client helper: send a trade invite to target player (from Social right-click menu). */
void world_trade_send_invite(PlayerNumber target);

/** Event hooks for the falling flashing handshake icon. */
TbBool world_trade_is_event(const struct Event *event);
TbBool world_trade_event_click(const struct Event *event);
TbBool world_trade_event_text(const struct Event *event, char *out, size_t len);

/** Client UI hooks (Trade Invite popup & Trade Panel). */
TbBool world_trade_ui_open(void);
void world_trade_ui_close(void);
void world_trade_ui_turn(void);
void world_trade_ui_draw(void);
TbBool world_trade_ui_inputs(void);

#ifdef __cplusplus
}
#endif
#endif
