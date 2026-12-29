/* Endless worlds: one Social invitation group per user. Users keep their
 * original Keeper identity while the group borrows the inviter's dungeon. */
#ifndef DK_WORLD_HELLHOUND_H
#define DK_WORLD_HELLHOUND_H

#include "globals.h"
#include "net_main.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { HH_GUESTS = 3, HH_TEAM = 1 + HH_GUESTS, HH_ROLES = 5, HH_KEEPER = HH_ROLES };
enum HhRole { HH_Any, HH_Architect, HH_Overseer, HH_Warlord, HH_Champion };
enum HhState { HH_None, HH_Invited, HH_Lobby, HH_Playing };
enum HhAction { HH_Invite = 1, HH_Accept, HH_Leave, HH_Select, HH_Clear, HH_Ready, HH_Unready, HH_Start,
    HH_Swap, HH_Yes, HH_No, HH_Remove };

struct HhPoint {
    int32_t x, y; /* engine slabs in the paged world */
};
struct HhSignal {
    struct HhPoint point;
    uint32_t id, until;
    uint8_t kind;
};
enum HhRequest { HH_NoRequest, HH_Exchange, HH_Delete, HH_Restart };

struct HellhoundMember {
    uint32_t session;
    uint32_t expires;
    uint8_t leader; /* user ID, zero when idle (thin server is user 0) */
    PlayerNumber home;
    uint8_t state, role, ready, chosen;
    uint8_t late, syncing; /* an unseated candidate / waiting for first post-reconnect input */
    /* The carried player's view follows a verified Hand. The creature itself
       stays in limbo and never reveals terrain under the cursor. */
    uint8_t carrier;
    int32_t hand_x, hand_y;
    /* One live request per group. Only the primary holds its details.
       Each member supplies their own answer. */
    uint32_t request_id;
    uint8_t request, proposer, target, answer;
    /* Only the acting client displays a refused action. */
    uint32_t denied_until;
    uint8_t denied_role;
    struct HhSignal alert;
};

struct HhSeat {
    PlayerNumber home;
    NetUserId user; /* zero for a reserved offline seat */
    uint8_t role, state;
};
int hh_roster(NetUserId leader, struct HhSeat *seats);
int hh_open_slots(NetUserId owner);
TbBool hh_is_owner(NetUserId user);
void hh_party_draw(void);
TbBool hh_party_inputs(void);
void hh_hand_label(NetUserId user, int x, int y, int size, int anim, int frame);
struct Thing;
struct Packet;
const char *hh_role_name(int role);
void hh_ui_role_error(int role);
TbBool hh_local_allows(enum HhRole role);
TbBool hh_try_local(enum HhRole role);
enum HhRole hh_power_role(int power, const struct Thing *thing);
enum HhRole hh_state_role(int state, int selection);
TbBool hh_require_role(NetUserId user, enum HhRole role);
TbBool hh_allow_packet(NetUserId user, const struct Packet *packet);
void hh_dungeon_event(PlayerNumber p, int kind, MapCoord x, MapCoord y);
void hh_change_duties(NetUserId user);
TbBool hh_has_role(NetUserId user, enum HhRole role);
TbBool hh_may_carry(NetUserId user, const struct Thing *thing);
void hh_track_hand(NetUserId user, const struct Packet *packet);
TbBool hh_guest(NetUserId user);
TbBool hh_shared(PlayerNumber p);
TbBool hh_building(PlayerNumber p);
TbBool hh_can_start(NetUserId leader);
TbBool hh_lobby_open(NetUserId user);
int hh_members(NetUserId leader, NetUserId *out);
void hh_packet(NetUserId user, uint32_t command, uint32_t value);
void hh_leave(NetUserId user);
void hh_disconnect(NetUserId user);
void hh_rejoin(NetUserId user, PlayerNumber home);
void hh_forget_home(PlayerNumber home);
NetUserId hh_home_user(PlayerNumber p);
TbBool hh_in_team(NetUserId user);
TbBool hh_request_dungeon(NetUserId user, enum HhRequest kind);
void hh_ui_team(void);
void hh_team_receive(NetUserId sender, uint32_t session, const char *message);
void hh_turn(void);
void hh_after_load(void);
void hh_ui_turn(void);
TbBool hh_ui_open(void);
TbBool hh_ui_inputs(void);
void hh_ui_draw(void);

#ifdef __cplusplus
}
#endif
#endif
