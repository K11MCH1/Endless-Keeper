/* Temporary, private map signals in Endless worlds. */
#ifndef DK_WORLD_PING_H
#define DK_WORLD_PING_H
#include "globals.h"
#include "net_main.h"

#ifdef __cplusplus
extern "C" {
#endif

enum PingKind {
    Ping_Here, Ping_Danger, Ping_Dig, Ping_Way, Ping_Attack, Ping_Fortify,
    Ping_Assist, Ping_Missing, Ping_Scout, Ping_Heal, Ping_Buff, Ping_Count
};
enum { PING_LIFETIME = 10000 };
struct WorldPing {
    int32_t x, y;
    uint32_t session;
    uint8_t kind, sender, keeper, possessed;
};
struct PingMark {
    struct WorldPing ping;
    uint32_t started;
};
void world_ping_reset(void);
TbBool world_ping_link(NetUserId from, NetUserId to);
TbBool world_ping_available(NetUserId user);
int world_ping_slice(int dx, int dy, int radius);
int world_ping_kind(int slice, TbBool possessed);
TbBool world_ping_resolve(NetUserId from, struct WorldPing *ping);
void world_ping_send(const struct WorldPing *ping);
void world_ping_message(NetUserId source, char *payload, size_t len);
const struct PingMark *world_ping_marks(uint32_t now, int *count);

TbBool world_ping_open(void);
TbBool world_ping_input(void);
TbBool world_ping_motion(int dx, int dy);
void world_ping_draw(void);
void world_ping_draw_marks(void);
#ifdef __cplusplus
}
#endif
#endif
