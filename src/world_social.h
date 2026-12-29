/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_social.h
 *     Endless worlds: the Social list's state (players, computer keepers met, friends, Friend Requests).
 * @par Purpose:
 *     The data the Keeper panel's Social screen shows (world_social_screen.c), kept in struct Game so that a thin
 *     client gets it with the rest of the game, and the server's rules for friends (world_social.c).
 */
/******************************************************************************/
#ifndef DK_WORLD_SOCIAL_H
#define DK_WORLD_SOCIAL_H

#include <stdint.h>
#include <stddef.h>
#include "globals.h"
#include "bflib_basics.h"

#ifdef __cplusplus
extern "C" {
#endif

#pragma pack(1)

#define WORLD_SOCIAL_SEEN 40     /* computer keepers a player remembers having met */
#define WORLD_SOCIAL_KEEPERS 128 /* computer keepers whose last numbers the world remembers */

/** A computer keeper a player met: when. */
struct WorldSocialSeen {
    int32_t keeper;   /* the world keeper's index + 1 (0: a free entry) */
    uint32_t turn;    /* the game turn it was first met */
};

/** A computer keeper met by anyone: its numbers as last seen (it may hold no seat now: asleep, out of the window). */
struct WorldSocialKeeper {
    int32_t keeper;   /* the world keeper's index + 1 (0: a free entry) */
    int16_t seat;     /* the player number it holds now (-1: none) */
    uint16_t level;
    uint16_t creatures, rooms, spells, traps;
    uint16_t portrait; /* the creature kind whose portrait it shows (picked once, at random) */
    uint16_t undead; /* formerly reserved. A sleeping castle's name stays black. */
    uint32_t touched; /* the game turn its numbers were last read */
};

/** A seat (player number): its player's social state. */
struct WorldSocialSeat {
    uint32_t joined;      /* order in which its player first came into the world (1, 2, ...; 0: not a human's seat) */
    uint32_t last_online; /* the server's clock (seconds since 1970) when its player was last online */
    uint8_t kind;         /* WSoK_* */
    uint8_t online;       /* its player is online now */
    uint8_t accept;       /* Accept Friend Requests (off when a seat begins) */
    uint8_t ping;         /* its player's ping to the world's server while online: 0 not known, 1-201 0-200 ms, then
                             20 ms steps (world_social_ping_ms; was a spare byte, so saves keep their size) */
    uint16_t creatures, rooms, spells, traps; /* the seat's numbers, read by the server every second */
    PlayerBitFlags friends;  /* its friends (both ways) */
    PlayerBitFlags requests; /* players who asked to be its friend, not answered yet */
    struct WorldSocialSeen seen[WORLD_SOCIAL_SEEN];
};

enum WorldCoopSite { WCoop_Blocked, WCoop_Valid, WCoop_Checking };
struct WorldCoopPlacement {
    uint32_t x, y; /* last footprint checked by the server, in engine slabs */
    uint8_t host; /* host + 1 during placement, 0 otherwise */
    uint8_t status : 2; /* WorldCoopSite */
    uint8_t portal : 6; /* 0 absent, else 4 directions per distance. Keep the same wire size. */
};

#define WORLD_COOP_PORTAL_MIN 8
#define WORLD_COOP_PORTAL_MAX 14
#define WORLD_COOP_PORTAL_OPTIONS (4*(WORLD_COOP_PORTAL_MAX-WORLD_COOP_PORTAL_MIN+1))
/* The existing wire order is east, south, west, north, repeated per slab.
 * A counterclockwise tap walks that order backwards without changing range. */
static inline int world_coop_adjust_portal(int site, int steps, TbBool rotate)
{
    const int side = ((site-1) + (rotate ? 3 : 0)) % 4;
    int range = (site-1)/4 + steps;
    if (range < 0) range = 0;
    if (range > WORLD_COOP_PORTAL_MAX-WORLD_COOP_PORTAL_MIN)
        range = WORLD_COOP_PORTAL_MAX-WORLD_COOP_PORTAL_MIN;
    return 1 + 4*range + side;
}

static inline void world_coop_portal_offset(int site, int *dx, int *dy)
{
    const int distance = WORLD_COOP_PORTAL_MIN + (site-1)/4;
    const int side = (site-1)%4;
    *dx = side == 0 ? distance : side == 2 ? -distance : 0;
    *dy = side == 1 ? distance : side == 3 ? -distance : 0;
}

struct WorldSocial {
    uint32_t now;         /* the server's clock (seconds since 1970), every second: "last online" counts from it */
    uint32_t next_join;
    struct WorldSocialKeeper keepers[WORLD_SOCIAL_KEEPERS];
    struct WorldSocialSeat seats[PLAYERS_MAX];
    int32_t heart_x[PLAYERS_MAX]; /* server-synced Dungeon Heart map coords (0 = none), so thin clients can jump to distant friends */
    int32_t heart_y[PLAYERS_MAX];
    /* Ephemeral, indexed by guest. 0 means no invite, otherwise host + 1. */
    uint8_t invite[PLAYERS_MAX];
    uint8_t dormant[PLAYERS_MAX];
    struct WorldCoopPlacement placement[PLAYERS_MAX];
};

#pragma pack()

enum WorldSocialKind { WSoK_None = 0, WSoK_Human, WSoK_Keeper };

/** What a social packet asks (the Keeper panel's packet, PckA_WorldKeeperPanel, what 5-9 and 11-15; world_keeper_panel.c). */
enum WorldSocialAsk { WSoA_Request = 5, WSoA_Accept = 6, WSoA_Refuse = 7, WSoA_Remove = 8, WSoA_AcceptToggle = 9,
    WSoA_Invite = 11, WSoA_Relocate = 12, WSoA_Withdraw = 13, WSoA_Decline = 14, WSoA_Place = 15 };

/** Game state (the server, or the one machine): every turn (the numbers and the meetings once a second). */
void world_social_turn(void);
/** Game state: a social packet from player p (what: WSoA_*; target: the other player, or the toggle's value). */
void world_social_packet(PlayerNumber p, int what, long target);
/** A seat is freed (its player gone): its social state and every tie to it go. */
void world_social_seat_freed(PlayerNumber p);
/** Are the two friends (the Social list's; allied both ways while they are)? */
TbBool world_social_friends(PlayerNumber a, PlayerNumber b);
/** May the two stop being friends: neither has a creature on the other's claimed ground? */
TbBool world_social_apart(PlayerNumber a, PlayerNumber b);
/** The state (read only; the screen reads it). */
const struct WorldSocial *world_social_state(void);
/** Zero-based colour order for this viewer and world_player_identity, -1 if unassigned. */
int world_social_team_index(PlayerNumber viewer, int32_t identity);
/** A seat's ping in ms (-1: not known). */
int world_social_ping_ms(const struct WorldSocialSeat *s);
/** A computer keeper's name, made from its world index (the same on every machine, every time). */
void world_social_keeper_name(int32_t keeper, char *out, size_t len);
/** The Friend Request notices (events): is this one ours; its text; the eye opens the Social screen. */
struct Event;
TbBool world_social_is_event(const struct Event *event);
TbBool world_social_event_text(const struct Event *event, char *out, size_t len);
TbBool world_social_event_eye(const struct Event *event);
/** The notice's icon (built in: the user's invitation.png, plain, lit and blinking); registered with the other icons. */
void world_social_register_icons(void);
/** Thin-client notice from the server (top-of-screen message, e.g. unfriend blocked by creatures on claimed land). */
TbBool world_social_net_notice(const char *text);

/** Allied friends' Dungeon Heart teleport tab (middle-right edge, hidden when there are no friends). */
void world_friend_hearts_draw(TbBool hidden);
void world_friend_hearts_local_turn(void);
void world_friend_hearts_reset(void);
extern struct GuiMenu world_friend_hearts_menu;

void world_social_reset(void);
size_t world_social_save_size(void);
void world_social_save(uint8_t *buf);
TbBool world_social_load(const uint8_t *buf, size_t len);

#ifdef __cplusplus
}
#endif
#endif
