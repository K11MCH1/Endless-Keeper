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
enum HhRole { HH_Architect = 1, HH_Overseer, HH_Warlord, HH_Champion };
enum HhState { HH_None, HH_Invited, HH_Lobby, HH_Playing };
enum HhAction { HH_Invite = 1, HH_Accept, HH_Leave, HH_Select, HH_Clear, HH_Ready, HH_Unready, HH_Start,
    HH_Swap, HH_Yes, HH_No, HH_Ask, HH_Take, HH_Done, HH_Dismiss };
enum HhJob {
    Hj_None, Hj_Build, Hj_Dig, Hj_Imps, Hj_Move, Hj_Care, Hj_Research, Hj_Trade, Hj_Tree,
    Hj_Defend, Hj_Spell, Hj_Boss, Hj_Scout, Hj_Count
};
enum HhProgress { Hh_Waiting, Hh_Taken, Hh_Finished, Hh_Declined, Hh_Expired };

struct HhPoint {
    int32_t x, y; /* engine slabs in the paged world */
};
struct HhOrder {
    struct HhPoint point;
    uint32_t id, expires;
    uint8_t job, assignee, progress;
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
    /* The carried player's view follows a verified Hand. The creature itself
       stays in limbo and never reveals terrain under the cursor. */
    uint8_t carrier;
    int32_t hand_x, hand_y;
    /* One live request per group. Only the primary holds its details.
       Each member supplies their own answer. */
    uint32_t request_id;
    uint8_t request, proposer, target, answer;
    /* Per requester, independent of the group's role swap or vote. */
    struct HhOrder order;
    struct HhSignal hint, alert;
    uint32_t next_ask;
};

struct Thing;
struct Packet;
int hh_job_role(int job);
const char *hh_job_role_name(int job);
int hh_power_job(int power, const struct Thing *thing);
int hh_state_job(int state, int selection);
TbBool hh_job_allowed(NetUserId user, int job);
TbBool hh_require_job(NetUserId user, int job, const struct Thing *target);
TbBool hh_allow_packet(NetUserId user, const struct Packet *packet);
void hh_dungeon_event(PlayerNumber p, int kind, MapCoord x, MapCoord y);
void hh_order_packet(NetUserId user, unsigned action, uint32_t value);
void hh_update_orders(NetUserId user);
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
