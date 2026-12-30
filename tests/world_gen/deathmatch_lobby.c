/* Standalone ENet loopback test. Run in an isolated network namespace.
 * Use the actual wire messages with thirteen independent client sockets.
 * The game renderer, map generation and game networking stay out of this test. */
#include "../../src/dm_lobby.c"
#include <assert.h>

/* No external discovery, disk storage or simulation in this fixture. */
static int listed, capacity, away;
void wnet_server_end(void) {}
void wnet_server_set_locked(TbBool locked) { assert(!locked); }
void wnet_server_begin(const char *title, int port) { assert(dm_world_title(title) && port == DmPort); }
void wnet_server_tick(int n, int limit) { listed = n; capacity = limit; }
void wnet_server_set_absent(int n) { away = n; }
int wnet_game_port_intercept(void *host) { return 0; }
TbBool network_is_active(void) { return false; }
GameTurn get_gameturn(void) { return 0; }
int LbWarnLog(const char *format, ...) { return 0; }
int LbSyncLog(const char *format, ...) { return 0; }
struct PlayerInfo *get_player_f(PlayerNumber idx,const char *name) { return NULL; }
NetUserId get_player_primary_user(const struct PlayerInfo *player) { return -1; }
const char *save_folder_file(const char *name, char *buf, size_t size) { SDL_strlcpy(buf,"/dev/null",size); return buf; }
uint64_t netsec_derive(uint64_t ticket, const uint8_t nonce[NETSEC_KEY_LEN]) { return ticket; }

void dm_setup_defaults(struct DmSetup *s) { memset(s,0,sizeof(*s)); }
void world_loading_start(TbBool creating) { assert(creating); }
void netsec_random(void *data, size_t n)
{
    static uint8_t sequence;
    memset(data,++sequence,n); /* distinct deterministic test tickets */
}
TbBool dm_generate_board(int side, int biome, uint32_t seed)
{
    dm_room.board.side = side;
    dm_room.board.biome = biome;
    dm_room.board.count = DmMaxRealms;
    for (int i = 0; i < DmMaxRealms; ++i) {
        dm_room.board.x[i] = i%7;
        dm_room.board.y[i] = i/7;
    }
    dm_room.roster.seed = seed;
    dm_changed(true);
    return true;
}

static struct Client {
    ENetHost *socket;
    ENetPeer *host;
    int seat, general, team, count, denied, resumed;
    uint64_t ticket;
} clients[DmMaxAI];

static void pump(void)
{
    dm_poll();
    for (int i = 0; i < DmMaxAI; ++i) {
        struct Client *c = &clients[i];
        ENetEvent e;
        while (enet_host_service(c->socket,&e,0) > 0) {
            if (e.type == ENET_EVENT_TYPE_CONNECT) {
                char name[20] = {0};
                snprintf(name,sizeof(name),"Guest %d",i+1);
                send_to(c->host,Hello,name,sizeof(name));
            } else if (e.type == ENET_EVENT_TYPE_RECEIVE) {
                const uint8_t *p = e.packet->data;
                if (*p == Snapshot) {
                    struct DmRoster r;
                    memcpy(&r,p+2,sizeof(r));
                    c->seat = p[1];
                    c->count = r.count;
                } else if (*p == Talk) {
                    if (p[1] == 0) ++c->general;
                    else ++c->team;
                } else if (*p == Launch) memcpy(&c->ticket,p+1,sizeof(c->ticket));
                else if (*p == Challenge) send_to(c->host,Reclaim,&c->ticket,sizeof(c->ticket));
                else if (*p == Refused) ++c->denied;
                else if (*p == Resume) ++c->resumed;
                enet_packet_destroy(e.packet);
            }
        }
    }
    SDL_Delay(1);
}

static void submit(struct Client *c, int cmd, int seat, int value)
{
    struct DmRequest req = {dm_room.roster.revision,cmd,seat,value,0};
    send_to(c->host,Claim,&req,sizeof(req));
}

int main(void)
{
    assert(dm_host("Host",false));
    dm_set_slots(13,0);
    assert(dm_room.roster.count == 14 && open_slot() < 0);
    dm_set_slots(2,10);
    dm_advertise();
    assert(listed == 3 && capacity == 4 && !away);
    dm_command(DmcTeam,1,4);
    dm_command(DmcTeam,2,2);
    assert(dm_spot_target(1) == 0);
    dm_command(DmcHeart,0,1);
    assert(dm_spot_target(2) == 2);
    dm_command(DmcHeart,2,2);
    assert(dm_spot_target(3) == 1);
    dm_command(DmcHeart,0,1);
    dm_set_slots(0,0);
    dm_command(DmcSlot,2,2);
    assert(open_slot() == 1);
    dm_command(DmcSlot,1,1);
    assert(dm_room.roster.count == 2 && open_slot() == 3);
    dm_command(DmcSlot,1,0);
    dm_command(DmcSlot,2,0);
    ENetAddress addr;
    assert(enet_address_set_host(&addr,ENET_ADDRESS_TYPE_IPV4,"127.0.0.1") >= 0);
    addr.port = DmPort;
    for (int i = 0; i < DmMaxAI; ++i) {
        struct Client *c = &clients[i];
        c->socket = enet_host_create(ENET_ADDRESS_TYPE_IPV4,NULL,1,1,0,0);
        assert(c->socket);
        c->host = enet_host_connect(c->socket,&addr,1,DM_PROTOCOL);
        assert(c->host);
    }
    for (int j = 0; j < 500; ++j) pump();
    assert(dm_room.roster.count == DmMaxRealms && open_slot() < 0);
    dm_set_slots(1,0);
    assert(dm_room.roster.count == DmMaxRealms);
    dm_command(DmcHeart,0,14);
    for (int i = 0; i < DmMaxAI; ++i) {
        struct Client *c = &clients[i];
        assert(c->count == DmMaxRealms && c->seat > 0);
        submit(c,DmcTeam,0,5); /* no peer can edit another player's seat */
        submit(c,DmcHeart,c->seat,14);
        submit(c,DmcHeart,c->seat,c->seat);
        submit(c,DmcTeam,c->seat,1+c->seat%2);
        submit(c,DmcColour,c->seat,0);
    }
    for (int j = 0; j < 200; ++j) pump();
    assert(dm_room.roster.member[0].team == 1 && dm_room.roster.member[0].order == 1);
    dm_chat(0,"All");
    dm_chat(1,"Team one");
    dm_command(DmcReady,0,1);
    assert(!dm_can_start());
    for (int i = 0; i < DmMaxAI; ++i) {
        struct Client *c = &clients[i];
        assert(dm_room.roster.member[c->seat].spot == c->seat && dm_shade(c->seat) == c->seat);
        submit(c,DmcReady,c->seat,1);
    }
    for (int j = 0; j < 200; ++j) pump();
    assert(dm_can_start());
    dm_launch();
    for (int j = 0; j < 200; ++j) pump();
    assert(dm_room.humans == 0x3fff);
    for (int i = 0; i < DmMaxAI; ++i) {
        struct Client *c = &clients[i];
        assert(c->general == 1 && c->team == !(c->seat%2));
        assert(dm_game_reserved(c->ticket) && dm_ticket_player(c->ticket) == dm_player(c->seat));
    }
    dm_room.loading = false;
    link_dm.go = true;
    /* A fresh installation using the same display name cannot take the seat.
     * The real reservation can still return afterwards. */
    struct Client *guest = &clients[0];
    uint64_t original = guest->ticket;
    enet_peer_disconnect_now(guest->host,0);
    for (int j = 0; j < 60; ++j) pump();
    assert(!link_dm.peer[guest->seat]);
    for (int attempt = 0; attempt < 2; ++attempt) {
        guest->ticket = attempt ? original : 0;
        guest->host = enet_host_connect(guest->socket,&addr,1,DM_PROTOCOL);
        assert(guest->host);
        for (int j = 0; j < 200; ++j) pump();
        assert(guest->denied == 1 && guest->resumed == attempt);
    }
    assert(link_dm.peer[guest->seat] && dm_ticket_player(original) == dm_player(guest->seat));
    for (int i = 0; i < DmMaxAI; ++i) enet_host_destroy(clients[i].socket);
    dm_advertise();
    assert(away == DmMaxRealms && !listed && capacity == DmMaxRealms);
    dm_leave();
    puts("14 human seats, chat, permissions, Heart claims, readiness and reserved seat recovery passed");
    return 0;
}
