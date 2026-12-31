/** @file online_client.h
 * Private, opt-in Online state. Never part of a world, replay or local career.
 */
#ifndef DK_ONLINE_CLIENT_H
#define DK_ONLINE_CLIENT_H
#include "online_host.h"
#include "player_card.h"
#ifdef __cplusplus
extern "C" {
#endif

enum OnlineCall {
    OcNone, OcLogin, OcRegister, OcProfile, OcInspect, OcPicture, OcEquip,
    OcFriends, OcAdd, OcAccept, OcRemove, OcBoard, OcHistory, OcQueue, OcStatus,
    OcCancel, OcWorlds, OcJoin, OcLeave, OcRevoke, OcLogout,
    OcLookup, OcReset, OcReplace, OcCalls
};
enum OnlinePhase { OpIdle, OpQueued, OpLoading, OpReady, OpPlaying, OpWaiting };
enum OnlineRelation { OrNone, OrSelf, OrIncoming, OrSent, OrFriends };
enum { OnlineRows = 6, OnlinePasswordSize = 257 };
struct OnlinePlayer {
    char id[9], name[20];
    int frame, title, level, tier, placements, required, rating, best, unlocks;
    int devices, pending, relation, selected;
    uint64_t created, xp, next;
    unsigned milestones;
    TbBool shared;
    struct PlayerCard card;
};
struct OnlineRow {
    char id[33], name[20], host[33], result[12], reason[16], kind[12];
    int position, tier, level, delta, relation, free, mine;
    uint64_t score, ended, seconds, day, keepers, heroes, xp;
};
struct OnlineRecovery {
    char code[33], salt[33], name[20];
};
struct OnlineData {
    struct OnlineRecovery recovery;
    struct OnlinePlayer me, viewed, opponent;
    int season, phase, waited, count, servers;
    TbBool more, ranked, save_failed, joined;
    char error[24], address[80];
    struct OnlineRow row[OnlineRows];
    struct OnlineMatch match;
    uint64_t world_ticket;
};
extern struct OnlineData online;

/* Menu-only snapshots. Portraits are fetched on demand, not on every heartbeat. */
enum { SocialLimit = 100, SocialLines = 50, SocialText = 241 };
struct SocialContact {
    char id[9], name[20], nonce[17], preview[SocialText];
    uint64_t portrait, seq;
    int relation;
    TbBool available, invites, unread;
};
struct SocialLine { char text[SocialText]; TbBool mine; };
struct SocialData {
    struct SocialContact contacts[SocialLimit], results[SocialLimit], blocked[SocialLimit];
    struct SocialLine lines[SocialLines];
    int count, found, blocks, messages;
    char id[9], name[20], thread[9], query[21], join[11], error[24];
    TbBool invites, live;
    unsigned revision;
};
extern struct SocialData social;
TbBool social_busy(void);
TbBool social_call(const char *body);
TbBool social_poll(void);
TbBool social_blocked(const char *id);
const struct PlayerCard *social_face(const struct SocialContact *who, TbBool fetch);

TbBool online_has_session(void);
TbBool online_busy(void);
TbBool online_loopback(void);
void online_format_code(const char code[33], char text[40]);
TbBool online_parse_code(const char *text, char code[33]);
TbBool online_lookup(const char *code);
TbBool online_auth(int op, const char *name, char *password, TbBool remember);
TbBool online_call(int operation, const char *format, ...);
TbBool online_picture(TbBool clear);
TbBool online_public_card(const char *data, size_t len, const char *id, struct PlayerCard *dest);
int online_poll(void);
void online_wipe(void *data, size_t length);
void online_shutdown(void);
void online_forget(void);
TbBool online_save_recovery(const char *path, const char *text);
TbBool online_session_file(const char *origin, char *token, TbBool save);

#ifdef __cplusplus
}
#endif
#endif
