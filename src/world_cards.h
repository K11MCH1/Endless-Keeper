#ifndef DK_WORLD_CARDS_H
#define DK_WORLD_CARDS_H
#include "net_main.h"
#define NETSTATE_CAP_PROFILE 0x100u
void world_cards_reset(void);
void world_cards_forget(NetUserId user);
void world_cards_message(NetUserId source, const char *data, size_t size);
void world_cards_server(NetUserMask clients);
void world_cards_client(void);
#endif
