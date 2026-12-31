#ifndef DK_NET_SPECTATOR_H
#define DK_NET_SPECTATOR_H

#include "bflib_basics.h"
#include "globals.h"
#include "net_main.h"
#include "packets.h"

struct QueuedGameplayChat;

#ifdef __cplusplus
extern "C" {
#endif

extern TbBool network_spectator_desynced;
extern TbBool network_spectator_resync_pending;
extern TbBool network_spectator_resync_requested;
extern TbBool network_spectator_chat_visible;
extern int32_t network_spectator_turn_count;
void network_spectator_send_bootstrap(NetUserId user_id);
TbBool network_spectator_wait(enum NetMessageType message_type);
TbBool network_spectator_start(void);
TbBool network_spectator_is_catching_up(void);
TbError process_network_spectator_bootstrap(NetUserId source, const char *buffer, size_t size);
/** A seatless watcher of a full endless world (sent the world); a joiner not seated yet is not one. */
TbBool thin_user_watching(NetUserId user);
TbError process_network_spectator_ready(NetUserId source, const char *buffer, size_t size);
void network_spectator_request_resync(void);
TbError process_network_spectator_chat(NetUserId source, const char *buffer, size_t size);
TbError process_network_spectator_notice(NetUserId source, const char *buffer, size_t size);
void network_spectator_notify(NetUserId user, TbBool joined);
void network_player_left_notify(NetUserId user, const char *name, TbBool timed_out);
void network_spectator_service(void);
TbBool network_spectator_request_conversion(void);
void network_spectator_convert_requested_users(void);
TbBool network_spectator_convert_seatless_users(void);
TbError process_network_spectator_conversion(NetUserId source, const char *buffer, size_t size);
void network_spectator_finish_conversion(void);
TbBool network_spectator_seat_open(const struct NetUser *returning);
void network_spectator_evict_stalled_user(const struct NetUser *returning);
void network_spectator_seat_users(void);
int network_free_world_seats(void);
TbBool network_seat_stalled(NetUserId user);
TbError process_network_spectator_seat(NetUserId source, const char *buffer, size_t size);
void network_spectator_finish_seat(void);
void network_spectator_thin_notice(void);

TbBool network_user_is_spectator(NetUserId user_id);
void network_spectator_update_roles(void);
void network_spectator_clear_roles(void);
void network_spectator_reset(void);
/** Dedicated server: the host watches as an observer; its keeper becomes a free seat. */
void network_host_become_observer(void);
void network_spectator_init_icons(uint32_t seed);
enum PacketExchangeResult network_spectator_load_turn(TbBigChecksum checksum);
void network_spectator_prepare_turn(TbBigChecksum checksum);
void network_spectator_send_pending_turn(const struct QueuedGameplayChat *messages, int32_t count);
void network_spectator_send_snapshots(void);
void network_spectator_receive_turns(void *server_buf, size_t frame_size);
TbError process_network_spectator_turn_message(NetUserId source, const char *buffer, size_t buffer_size);

#ifdef __cplusplus
}
#endif

#endif
