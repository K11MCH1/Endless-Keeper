/* Standalone ENet loopback test. Run in an isolated network namespace.
 * Use the actual wire messages with fifteen independent client sockets.
 * The game renderer, map generation and game networking stay out of this test. */
#include "../../src/dm_lobby.c"
#include "../../src/dm_maps.c"
#include "../../src/player_card.c"
#include <assert.h>

#include <unistd.h>

/* No external discovery or simulation. Isolate the preferences file. */
/* The test host has no save data. Two of the fifteen peers share portraits. */
struct OnlineData online;
const struct Career *profile_read(void) { return NULL; }
void profile_add_totals(struct ProfileTotals *t,const struct CareerEntry *e) { assert(0); }
const struct Portrait *portrait_current(void) { return NULL; }
int portrait_index(const struct Portrait *p) { return -1; }
int portrait_frames(const struct Portrait *p,uint32_t *period) { *period = 0; return 1; }
int portrait_frame_at(const struct Portrait *p,uint32_t t) { return 0; }
uint32_t portrait_frame_delay(const struct Portrait *p,int i) { return 0; }
void portrait_pixels(const struct Portrait *p,int frame,uint8_t *rgba,int side) { assert(0); }

static char test_dir[] = "/tmp/dm-test-XXXXXX";
static int listed, capacity, away;
static uint16_t lobby_port;
static int renewals;
void port_forward_set_lobby_mapping(uint16_t port) { assert(!port || !lobby_port); lobby_port = port; }
void port_forward_keepalive(void) { ++renewals; }
void dm_normalize_economy(struct WorldGameRules *rules) {}
void wnet_server_end(void) {}
void wnet_server_set_locked(TbBool locked) { assert(!locked); }
void wnet_server_begin(const char *title, int port) { assert(dm_world_title(title) && port == DmPort); }
void wnet_server_tick(int n, int limit) { listed = n; capacity = limit; }
void wnet_server_set_absent(int n) { away = n; }
int wnet_game_port_intercept(void *host) { return 0; }
TbBool network_is_active(void) { return false; }
GameTurn get_gameturn(void) { return 0; }
int LbWarnLog(const char *format, ...) { return 0; }
int LbErrorLog(const char *format, ...) { assert(0); return 0; }
int LbSyncLog(const char *format, ...) { return 0; }
struct PlayerInfo *get_player_f(PlayerNumber idx,const char *name) { return NULL; }
NetUserId get_player_primary_user(const struct PlayerInfo *player) { return -1; }
const char *save_folder_file(const char *name, char *buf, size_t size) {
    if (!strncmp(name,"deathmatch-settings.",20) || !strncmp(name,"deathmatch-favorites.",21)) snprintf(buf,size,"%s/%s",test_dir,name);
    else SDL_strlcpy(buf,"/dev/null",size);
    return buf;
}
uint64_t netsec_derive(uint64_t ticket, const uint8_t nonce[NETSEC_KEY_LEN]) { return ticket; }

void dm_setup_defaults(struct DmSetup *s) { memset(s,0,sizeof(*s)); }
void world_loading_start(TbBool creating) { assert(creating); }
void netsec_random(void *data, size_t n)
{
    static uint8_t sequence;
    memset(data,++sequence,n); /* distinct deterministic test tickets */
}
void wg_dm_border(struct DmBoard *b, unsigned seed) { b->ground[0] = WgS_Rock; }
void wg_dm_generate(struct DmBoard *b, unsigned seed)
{
    b->inset = 4 + (b->side-8)%WG_CHUNK/2;
    /* These adjacent slabs disappear in the old 40x40 sample. */
    b->ground[b->side+1] = WgS_Gems;
    b->ground[b->side+2] = WgS_Portal;
    b->count = DmMaxRealms;
    for (int i = 0; i < DmMaxRealms; ++i) {
        b->x[i] = i%DmFamilies;
        b->y[i] = i/DmFamilies;
    }
}

static void test_start_colours(void)
{
    enum { side = 32, pitch = 3*side+1 };
    uint8_t slabs[side*side*2] = {0}, owners[pitch*pitch] = {0};
    // Heart order is unrelated to the player IDs or the chunk centres.
    for (int y = 4; y <= 6; ++y)
        for (int x = 4; x <= 6; ++x) {
            slabs[2*(y*side+x)] = SlbT_DUNGHEART;
            slabs[2*(y*side+x+16)] = SlbT_DUNGHEART;
        }
    owners[16*pitch+16] = 4;
    owners[16*pitch+64] = 2;
    assert(SDL_SaveFile("multiplayer/classic/owners.slb",slabs,sizeof(slabs)));
    assert(SDL_SaveFile("multiplayer/classic/owners.own",owners,sizeof(owners)));
    assert(dm_list_maps() == 1);
    const struct DmMapMetadata *meta = &dm_map_info(0)->meta;
    assert(meta->start_colour[0] == 8 && meta->start_colour[1] == 3);
    struct DmMapMetadata bad = *meta;
    bad.start_colour[1] = 255;
    assert(!dm_valid_metadata(&bad));
    assert(!remove("multiplayer/classic/owners.own") && dm_list_maps() == 1);
    assert(!dm_map_info(0)->meta.start_colour[0]);
    assert(!remove("multiplayer/classic/owners.slb"));
}

static void test_map_library(void)
{
    const char *grid = "H..H\n.g*.\n.p..\nH..H\n";
    const char *meta = "NAME_TEXT = Crystal Lake\nPLAYERS = 8\nAUTHOR = Map Maker\nDATE = 2026-01-01\nVERSION = 1.2\nUPDATED = 2026-01-03\nDESCRIPTION = Lake\nDESCRIPTION_SPA = Lago\n";
    assert(SDL_CreateDirectory("multiplayer/classic"));
    test_start_colours();
    assert(SDL_SaveFile("multiplayer/classic/map001.dmap",grid,strlen(grid)));
    assert(SDL_SaveFile("multiplayer/classic/map001.lof",meta,strlen(meta)));
    assert(dm_browse_maps() == 1);
    SDL_PathInfo dir;
    assert(SDL_GetPathInfo("multiplayer/community",&dir) && dir.type == SDL_PATHTYPE_DIRECTORY);
    assert(SDL_GetPathInfo("multiplayer/developer",&dir) && dir.type == SDL_PATHTYPE_DIRECTORY);
    assert(!strcmp(dm_map_info(0)->name,"Crystal Lake"));
    assert(dm_map_info(0)->group == DmClassicMaps && dm_map_info(0)->players == 4);
    dm_room.host = true;
    assert(dm_toggle_favorite(0) && dm_list_maps() == 1 && dm_map_info(0)->favorite);
    assert(dm_toggle_favorite(0) && !dm_map_info(0)->favorite);
    assert(!remove("deathmatch-favorites.bin"));
    struct DmBoard expected;
    assert(dm_read_board(0,&expected) && expected.ground[WG_CHUNK*expected.side+WG_CHUNK] == WgS_Gold);
    assert(SDL_SaveFile("multiplayer/classic/map002.dmap",grid,strlen(grid)));
    assert(dm_list_maps() == 2 && dm_toggle_favorite(0) && dm_map_info(0)->favorite && !dm_map_info(1)->favorite);
    assert(dm_toggle_favorite(0) && !remove("deathmatch-favorites.bin"));
    assert(!remove("multiplayer/classic/map002.dmap") && dm_list_maps() == 1);
    dm_room.host = false;
    dm_room.board = expected;
    const struct DmMapMetadata *meta_source = &dm_map_info(0)->meta;
    assert(!strcmp(meta_source->author,"Map Maker") && !strcmp(meta_source->version,"1.2"));
    assert(!strcmp(meta_source->created,"2026-01-01") && !strcmp(meta_source->updated,"2026-01-03"));
    struct DmMapMetadata remote = *meta_source;
    remote.start_colour[0] = 3;
    on_host(MapMetadata,(const uint8_t *)&remote,sizeof(remote));
    SDL_strlcpy(roster->map,"../Untrusted title",sizeof(roster->map));
    roster->map_type = DmMapCustom;
    for (uint8_t group = DmCommunityMaps; group <= DmDeveloperMaps; ++group) {
        on_host(MapGroup,&group,1);
        assert(dm_room.map_group == group);
        assert(dm_store_received_map() && !dm_store_received_map());
        assert(dm_list_maps() == 2);
        int copy = dm_map_info(0)->group == group ? 0 : 1;
        assert(dm_map_info(copy)->group == group && !strcmp(dm_map_info(copy)->name,roster->map));
        assert(dm_map_info(copy)->meta.start_colour[0] == 3);
        assert(!strcmp(dm_map_description(&dm_map_info(copy)->meta,"spa"),"Lago"));
        assert(!strcmp(dm_map_description(&dm_map_info(copy)->meta,"ger"),"Lake"));
        struct DmBoard actual;
        assert(dm_read_board(copy,&actual) && !memcmp(&actual,&expected,sizeof(actual)));
        char path[128];
        snprintf(path,sizeof(path),"%s/arena-%08x.dmboard",map_folders[group],(unsigned)board_id(&actual));
        assert(!remove(path) && !rmdir(map_folders[group]));
    }
    memset(&dm_room,0,sizeof(dm_room));
    assert(!remove("multiplayer/classic/map001.lof"));
    assert(!remove("multiplayer/classic/map001.dmap"));
    assert(!rmdir("multiplayer/classic") && !rmdir("multiplayer"));
}

static struct Client {
    ENetHost *socket;
    ENetPeer *host;
    int seat, general, team, count, denied, resumed, detail, reports, cards;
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
                } else if (*p == RequestCard && i < 2) {
                    struct PlayerCard card = {.id=i+1,.slot=0,.version=1,.side=32,.frames=2,.duration={50,100}};
                    send_to(c->host,PublicCard,&card,player_card_size(&card));
                } else if (*p == PublicCard) {
                    struct PlayerCard card;
                    assert(player_card_receive(&card,p+1,e.packet->dataLength-1,p[1+offsetof(struct PlayerCard,slot)]));
                    assert(i < 2 && card.id == 2-i && card.frames == 2 && card.slot != 0);
                    ++c->cards;
                } else if (*p == BoardDetail) {
                    uint8_t ground[sizeof(dm_room.board.ground)];
                    size_t len;
                    assert(kfx_zlib_uncompress(ground,sizeof(ground),p+1,e.packet->dataLength-1,&len));
                    assert(len == sizeof(ground) && !memcmp(ground,dm_room.board.ground,len));
                    ++c->detail;
                } else if (*p == Results) {
                    struct DmReport r;
                    size_t n = 0;
                    assert(kfx_zlib_uncompress(&r,sizeof(r),p+1,e.packet->dataLength-1,&n));
                    assert(n == sizeof(r) && !memcmp(&r,&dm_report,n));
                    ++c->reports;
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
    assert(mkdtemp(test_dir) && !chdir(test_dir));
    test_map_library();
    /* Assigned match cards come from the service, including our own. A
     * reassigned bot seat never inherits an authenticated human card. */
    dm_room.online = online.joined = true;
    dm_room.self = 1;
    roster->count = 2;
    online.me.card.version = online.opponent.card.version = 1;
    assert(dm_player_card(0) == &online.opponent.card && dm_player_card(1) == &online.me.card);
    roster->member[0].bot = true;
    assert(!dm_player_card(0) && !dm_player_card(2));
    online.joined = false;
    assert(!dm_player_card(1));
    dm_leave();
    /* World List joins use the advertised port. Only a listener may request a mapping. */
    assert(!dm_connect("Guest","127.0.0.1",0));
    assert(!dm_connect("Guest","127.0.0.1",65536));
    assert(dm_connect("Guest","127.0.0.1",DmPort+1));
    assert(link_dm.peer[0]->address.port == DmPort+1 && !lobby_port);
    dm_leave();
    assert(dm_host("Host",true));
    dm_command(DmcSlot,5,1);
    dm_command(DmcSlot,3,2);
    dm_command(DmcColour,0,7);
    dm_command(DmcTeam,1,8);
    dm_command(DmcFaction,1,WgrF_Undead);
    dm_room.rules.item[0] = 65;
    dm_room.roster.style = DmS_Defensive;
    dm_room.roster.map_type = DmMapSeed;
    dm_generate_board(180,2,12345678);
    add_member("Guest",NULL,false,1);
    dm_command(DmcHeart,0,1);
    dm_command(DmcReady,0,1);
    dm_leave();
    assert(dm_host("Renamed",true));
    assert(roster->count == 2 && roster->closed == (1u << 3) && open_slot() == 1 && dm_slot(5) == 1);
    assert(!strcmp(roster->member[0].name,"Renamed") && !roster->member[0].ready && !roster->member[0].spot);
    assert(roster->member[0].colour == 7 && roster->member[1].team == 8 && roster->member[1].faction == WgrF_Undead);
    assert(dm_room.rules.item[0] == 65 && roster->style == DmS_Defensive);
    assert(roster->map_type == DmMapSeed && roster->seed == 12345678 && dm_room.board.side == 180 && dm_room.board.biome == 2);
    dm_leave();
    char path[256];
    save_folder_file("deathmatch-settings.bin",path,sizeof(path));
    assert(SDL_SaveFile(path,"bad",3));
    assert(!lobby_port && !renewals);
    assert(dm_host("Host",false));
    assert(lobby_port == DmPort);
    assert(roster->count == 1 && !roster->closed && !dm_room.rules.item[0]);
    dm_set_slots(DmMaxAI,0);
    assert(dm_room.roster.count == DmMaxRealms && open_slot() < 0);
    assert(DmMaxRealms == 16 && DmFamilies == 8);
    /* Even a stale cached human card in a reassigned slot cannot make an AI inspectable. */
    for (int i = 1; i < DmMaxRealms; ++i) {
        assert(roster->member[i].bot);
        int slot = roster->member[i].slot;
        dm_cards[slot].version = 1;
        assert(!dm_player_card(i));
        dm_cards[slot].version = 0;
    }
    for (int i = 0; i < DmMaxRealms; ++i) {
        assert(dm_seat(dm_player(i)) == i);
        assert(dm_room.roster.member[i].team == i+1);
        assert(dm_room.roster.member[i].colour == i%DmFamilies);
        assert(dm_shade(i) == i/DmFamilies);
    }
    /* Moving the host to the far corner changes the origin. The lobby
       projects free starts exactly as launch will, without claiming them. */
    dm_command(DmcHeart,0,DmMaxRealms);
    const struct DmRoster untouched = *roster;
    struct DmRoster started = *roster;
    struct DmArena predicted, launched;
    assert(dm_preview_layout(&predicted));
    assert(!memcmp(roster,&untouched,sizeof(untouched)));
    assert(assign_spots(&started,&dm_room.board));
    seat_layout(&started,&dm_room.board,&launched);
    assert(!memcmp(&predicted,&launched,sizeof(launched)));
    assert(predicted.seats[0].cx == 0 && predicted.seats[0].cy == 0);
    assert(predicted.seats[1].cx < 0 && predicted.seats[1].cy < 0);
    dm_command(DmcHeart,0,DmMaxRealms);
    dm_set_slots(2,DmMaxRealms-4);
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
    for (int i = 0; i < DmMaxAI; ++i) {
        assert(clients[i].detail);
        assert(clients[i].cards == (i < 2));
        const struct PlayerCard *card = dm_player_card(clients[i].seat);
        if (i < 2) assert(card && card->id == i+1 && card->slot == roster->member[clients[i].seat].slot);
        else assert(!card);
    }
    dm_set_slots(1,0);
    assert(dm_room.roster.count == DmMaxRealms);
    dm_command(DmcHeart,0,DmMaxRealms);
    for (int i = 0; i < DmMaxAI; ++i) {
        struct Client *c = &clients[i];
        assert(c->count == DmMaxRealms && c->seat > 0);
        submit(c,DmcTeam,0,5); /* no peer can edit another player's seat */
        submit(c,DmcHeart,c->seat,DmMaxRealms);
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
    assert(dm_room.humans == 0xffff);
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
    /* A forfeit can target only the authenticated sender. The early
     * report is delivered to that seat alone, even in a full lobby. */
    send_to(guest->host,Forfeit,NULL,0);
    for (int j = 0; j < 60; ++j) pump();
    assert(dm_room.surrender == (1u << guest->seat));
    dm_report.rate = dm_report.interval = 20;
    dm_report.samples = 2;
    dm_report.sample[1].turn = 20;
    dm_report.sample[1].point[guest->seat].gold = 1729;
    dm_report.eliminated = dm_room.surrender;
    assert(!dm_game_reserved(original) && dm_ticket_player(original) == PLAYER_NONE);
    dm_publish_report(dm_report.eliminated);
    for (int j = 0; j < 100; ++j) pump();
    assert(!dm_summary.samples);
    for (int i = 0; i < DmMaxAI; ++i) assert(clients[i].reports == (i == 0));
    dm_report.finished = 1;
    dm_report.sample[1].turn = 60;
    dm_publish_report(0);
    for (int j = 0; j < 120; ++j) pump();
    for (int i = 0; i < DmMaxAI; ++i) assert(clients[i].reports == 1+(i == 0));
    assert(dm_summary.finished && dm_summary.sample[1].turn == 60);
    struct DmRoster before = dm_room.roster;
    struct WorldGameRules rules = dm_room.rules;
    dm_return_to_lobby();
    assert(!dm_room.active && !dm_can_start() && !dm_game_reserved(original));
    assert(!memcmp(&rules,&dm_room.rules,sizeof(rules)));
    for (int i = 0; i < DmMaxRealms; ++i) {
        before.member[i].ready = before.member[i].progress = 0;
        assert(!memcmp(&before.member[i],&dm_room.roster.member[i],sizeof(struct DmMember)));
    }
    dm_command(DmcReady,0,1);
    for (int i = 0; i < DmMaxAI; ++i) submit(&clients[i],DmcReady,clients[i].seat,1);
    for (int j = 0; j < 100; ++j) pump();
    assert(dm_can_start());
    dm_launch();
    for (int j = 0; j < 100; ++j) pump();
    assert(dm_room.active && dm_room.humans == 0xffff && !dm_report.samples && !dm_summary.samples);
    assert(!dm_room.surrender && !dm_game_reserved(original) && dm_game_reserved(guest->ticket));
    dm_room.loading = false;
    for (int i = 0; i < DmMaxAI; ++i) enet_host_destroy(clients[i].socket);
    dm_advertise();
    assert(away == DmMaxRealms && !listed && capacity == DmMaxRealms);
    assert(lobby_port == DmPort && renewals);
    dm_leave();
    assert(!lobby_port);
    assert(!remove(path) && !chdir("/tmp") && !rmdir(test_dir));
    puts("Host preferences, 16 human seats, chat, permissions, Heart claims, readiness, reserved seat recovery, reports and rematch passed");
    return 0;
}
