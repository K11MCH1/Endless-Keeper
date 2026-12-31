/** Optional, session-scoped Endless profile exchange, separate from saves and
 * keyframes. A connection can supply only its own card. A Social row shows
 * the primary user of the keeper, including when a co-op team changes seats. */
#include "pre_inc.h"
#include "world_cards.h"
#include "player_card.h"
#include "online_client.h"
#include "dm_lobby.h"
#include "net_state.h"
#include "net_spectator.h"
#include "game_legacy.h"
#include "player_data.h"
#include "player_utils.h"
#include "world_stream.h"
#include <SDL3/SDL.h>
#include <stdlib.h>
#include <string.h>
#include "post_inc.h"

_Static_assert(sizeof(struct PlayerCard)+1 <= NET_MSG_BUFFER_SIZE,"Profile must fit one reliable message");
static struct CardPeer {
    struct PlayerCard *card;
    NetUserMask pending;
    uint64_t next;
    TbBool enabled;
} users[MAX_NET_USERS];
static unsigned sent;
static uint64_t next_send;
static TbBool requested;

static void queue_update(int user)
{
    for (int i = SERVER_ID+1; i < MAX_NET_USERS; ++i)
        if (users[i].enabled && i != user) numask_add(&users[i].pending,user);
}

void world_cards_forget(NetUserId user)
{
    if (user < 0 || user >= MAX_NET_USERS) return;
    if (users[user].card) queue_update(user);
    free(users[user].card);
    memset(&users[user],0,sizeof(users[user]));
}

void world_cards_reset(void)
{
    for (int i = 0; i < MAX_NET_USERS; ++i) free(users[i].card);
    memset(users,0,sizeof(users));
    requested = false;
    sent = next_send = 0;
    player_card_changed();
}

const struct PlayerCard *world_player_card(int player)
{
    if (player < 0 || player >= PLAYERS_COUNT) return NULL;
    if (dm_room.active) return dm_player_card(dm_seat(player));
    if (!world_player_is_human(player) || player_is_placeholder(get_player(player))) return NULL;
    if (player == my_player_number && !online.joined) return player_card_local();
    int user = get_player_primary_user(get_player(player));
    if (user < 0 || user >= MAX_NET_USERS || game.user_states[user].player_id != player) return NULL;
    if (user == SERVER_ID && netstate_is_server() && !netstate_dedicated()) return player_card_local();
    return users[user].card;
}

static TbBool store(int user, const void *data, size_t size)
{
    struct CardPeer *peer = &users[user];
    if (!peer->card) peer->card = calloc(1,sizeof(*peer->card));
    if (!peer->card) return false;
    if (!player_card_receive(peer->card,data,size,user)) {
        if (!peer->card->version) { free(peer->card); peer->card = NULL; }
        return false;
    }
    SYNCLOG("Social: received profile for user %d (%d frames)",user,peer->card->frames);
    return true;
}

void world_cards_message(NetUserId source, const char *data, size_t size)
{
    if (dm_room.active || !world_endless_active() || source < 0 || source >= MAX_NET_USERS) return;
    if (netstate_is_server()) {
        if (online_host_enabled()) return;
        struct CardPeer *peer = &users[source];
        uint64_t now = SDL_GetTicks();
        if (source == SERVER_ID || !peer->enabled || now < peer->next ||
            network_user_is_spectator(source) || size < offsetof(struct PlayerCard,pixels)) return;
        peer->next = now+1000;
        if (store(source,data,size)) queue_update(source);
    } else if (source == SERVER_ID && netstate_is_client()) { /* mp: net */
        if (!size) { requested = true; return; }
        if (!requested) return;
        if (size == 1) { world_cards_forget((uint8_t)data[0]); return; }
        if (size < offsetof(struct PlayerCard,pixels)) return;
        int user = (uint8_t)data[offsetof(struct PlayerCard,slot)];
        if (user < MAX_NET_USERS && (online.joined || user != netstate.my_id)) store(user,data,size);
    }
}

static void transmit(int to, const struct PlayerCard *card, int user)
{
    char *msg = begin_net_message(NETMSG_PROFILE);
    if (card) {
        const size_t n = player_card_size(card);
        memcpy(msg,card,n);
        msg[offsetof(struct PlayerCard,slot)] = user;
        msg += n;
    } else if (user >= 0) *msg++ = user;
    send_message_buffer(to,msg);
}

void world_cards_client(void)
{
    if (online.joined || !requested || sent == player_card_revision() || dm_room.active || SDL_GetTicks() < next_send) return;
    const struct PlayerCard *card = player_card_local();
    next_send = SDL_GetTicks()+1500;
    if (!card) return;
    transmit(SERVER_ID,card,netstate.my_id);
    sent = player_card_revision();
}

void world_cards_server(NetUserMask clients)
{
    if (dm_room.active || !world_endless_active()) return;
    uint64_t now = SDL_GetTicks();
    if (!netstate_dedicated() && sent != player_card_revision() && now >= next_send) {
        next_send = now+1500;
        if (player_card_local()) { sent = player_card_revision(); queue_update(SERVER_ID); }
    }
    for (int u = SERVER_ID+1; u < MAX_NET_USERS; ++u) {
        struct CardPeer *peer = &users[u];
        if (!numask_has(clients,u) || network_user_is_spectator(u)) {
            if (peer->enabled) world_cards_forget(u);
            continue;
        }
        if (!(netstate_client_caps(u) & NETSTATE_CAP_PROFILE)) continue;
        if (!peer->enabled) {
            peer->enabled = true;
            transmit(u,NULL,-1); /* Invite only clients that advertised support. */
            for (int j = 0; j < MAX_NET_USERS; ++j)
                if (users[j].card || (j == SERVER_ID && !netstate_dedicated())) numask_add(&peer->pending,j);
        }
        if (online_host_enabled() && !peer->card && now >= peer->next) {
            /* This roster is provided by the coordinator. Never relay a
             * client-supplied profile as the owner of a trusted seat. */
            peer->next = now+1200;
            struct PlayerCard *card = calloc(1,sizeof(*card));
            if (card && online_host_card(u,card)) {
                peer->card = card;
                queue_update(u);
                numask_add(&peer->pending,u);
                SYNCLOG("Online: shared profile for user %d (%d frames)",u,card->frames);
            } else free(card);
        }
        /* Pace a late joiner's backlog. Coalesce updates to the same player. */
        if (!numask_any(peer->pending)) continue;
        for (int j = 0; j < MAX_NET_USERS; ++j) {
            if (!numask_has(peer->pending,j)) continue;
            numask_del(&peer->pending,j);
            transmit(u,j == SERVER_ID ? player_card_local() : users[j].card,j);
            break;
        }
    }
}
