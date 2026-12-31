/** @file player_profile.h
 * Private career of this installation. Neither login credentials nor online
 * identities are stored here. A row describes one dungeon or one round.
 */
#ifndef DK_PLAYER_PROFILE_H
#define DK_PLAYER_PROFILE_H

#include "bflib_basics.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { ProfileSeats = 16 };
enum CareerResult { CareerWorld, CareerPending, CareerWin, CareerLoss, CareerDraw };
enum CareerFlags { CareerClassic = 1, CareerPvp = 2, CareerTeams = 4, CareerForfeit = 8 };

#pragma pack(push,1)
struct CareerSeat {
    char name[20];
    uint8_t team, bot, faction, eliminated;
    uint32_t killed, lost, gold;
};
struct CareerEntry {
    uint64_t id, updated;
    char title[64];
    uint8_t result, flags, count, self;
    uint32_t seconds, disconnects, seed;
    union {
        struct {
            uint32_t hearts, losses, heroes, creatures, distance, portals, outposts, level, day, gold;
            uint8_t faction;
        } world;
        struct CareerSeat seats[ProfileSeats];
    };
};
struct Career {
    uint32_t magic, version, size, count;
    uint64_t created, id;
    uint32_t checksum;
    struct CareerEntry rows[];
};
#pragma pack(pop)

struct ProfileTotals {
    uint64_t seconds, kills, gold, lost, heroes, hearts, distance, outposts, portals, level, day;
    uint32_t count, wins, losses, draws, pending, departures, drops, undead, streak, best;
};
void profile_add_totals(struct ProfileTotals *t, const struct CareerEntry *e);

/* Pointers remain valid until the next observation. NULL means unreadable. */
const struct Career *profile_read(void);
TbBool profile_save_failed(void);
TbBool profile_first_visit(void);
void profile_welcome(void);
void profile_online(void);
void profile_observe(TbBool ending);
void profile_show(TbBool frontend);
TbBool profile_visible(void);
void profile_close(void);
TbBool profile_input(void);
void profile_draw(void);
void profile_menu_draw(void);
TbBool social_panel_input(void);
void social_panel_draw(void);
TbBool social_panel_active(void);
int social_panel_reserve(void);
void social_panel_test(int action);
TbBool profile_menu_input(void);
TbBool profile_menu_visible(void);
void profile_menu_test(void);
void profile_test_click(int action);

#ifdef __cplusplus
}
#endif
#endif
