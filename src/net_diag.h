/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file net_diag.h
 *     Network diagnostics: socket error texts, this PC's address, and the network log file.
 */
/******************************************************************************/
#ifndef NET_DIAG_H
#define NET_DIAG_H

#include "bflib_basics.h"

#ifdef __cplusplus
extern "C" {
#endif

/** The last socket error of this thread (WSAGetLastError() on Windows, errno elsewhere). */
int net_socket_error(void);
/** True when the error only means "nothing to read or send yet". */
TbBool net_socket_would_block(int err);
/** The destination or its address family is unreachable from this machine. */
TbBool net_socket_unreachable(int err);
/** What a socket error means, with its number: "the other side reset the connection (error 10054)". */
const char *net_socket_error_text(int err);
/** Why a join was turned away or a peer was dropped (a NetJoinRejection value), in plain words. */
const char *net_join_reason_text(int reason);
/** This PC's address on its network (the one its internet traffic leaves from); no packet is sent. */
TbBool net_local_ipv4(char *buf, size_t size);
/** The broadcast address of each IPv4 network this machine is on ("a.b.c.d"), up to max; the count. 255.255.255.255
 *  leaves by one adapter only (Windows: the lowest metric, often a VPN's such as Radmin or Tailscale), these reach
 *  every network. */
int net_ipv4_broadcasts(char out[][16], int max);

/** Starts the network log: every "Net:" line, with the date and time, appended to this file (real addresses,
    unlike keeperfx.log). Kept below 4 MB: a bigger one becomes <file>.old. */
void net_log_file_setup(const char *path, const char *role);
void net_log_file_write(const char *text);

#ifdef __cplusplus
}
#endif
#endif
