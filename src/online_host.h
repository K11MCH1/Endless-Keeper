/** Dedicated Online games. The engine never has the coordinator's credential. */
#ifndef DK_ONLINE_HOST_H
#define DK_ONLINE_HOST_H
#include "bflib_basics.h"
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

struct OnlineMatch {
    uint64_t session, ticket[2];
    uint32_t seed;
    char name[2][20];
    int self;
    TbBool rejoining;
};

struct NetUser;
struct PlayerCard;
TbBool online_host_card(int user, struct PlayerCard *out);
TbBool online_host_init(void);
TbBool online_host_enabled(void);
TbBool online_host_login(int source, struct NetUser *user);
TbBool online_host_start(void);
void online_host_tick(void);
uint64_t online_read_hex(const char *s);
const char *online_build(void);

#ifdef __cplusplus
}
#endif
#endif
