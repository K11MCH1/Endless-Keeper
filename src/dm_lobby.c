/** @file dm_lobby.c
 * Endless Keeper: a separate reliable lobby channel survives the switch to the game's state stream.
 * Only the host mutates the roster. Never trust a peer's claimed seat, chat sender or recipients.
 */
#include "pre_inc.h"
#include "dm_lobby.h"
#include "online_client.h"
#include "dm_report.h"
#include "kfx_deflate.h"
#include "world_gen.h"
#include "world_net.h"
#include "config.h"
#include "net_resync.h"
#include "player_card.h"
#include "world_stream.h"
#include "net_portforward.h"
#include <stdlib.h>
#include "net_secure.h"
#include "net_main.h"
#include "net_game.h"
#include "net_state.h"
#include "net_lobby.h"
#include "net_spectator.h"
#include "player_data.h"
#include "player_instances.h"
#include "bflib_enet.h"
#include "game_legacy.h"
#include "world_loading.h"
#include "world_menu.h"
#include "front_network.h"
#include "front_input.h"
#include "dungeon_data.h"
#include "keeperfx.hpp"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#endif
#include <enet6/enet.h>
#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>
#include "post_inc.h"

struct DmRoom dm_room;
struct DmReport dm_report, dm_summary;
static struct {
    ENetHost *net;
    ENetPeer *peer[DmMaxRealms];
    uint8_t nonce[DmMaxRealms+4][NETSEC_KEY_LEN];
    TbBool challenge[DmMaxRealms+4];
    uint64_t tickets[DmMaxRealms], mine;
    char address[64], name[20];
    uint64_t since, release;
    unsigned port;
    TbBool joined, go, batching, listed, remember;
    uint32_t settings_crc;
    int received, standby;
    uint8_t previous_header[offsetof(struct DmBoard,ground)];
    uint64_t checkpoint_at;
    uint8_t *checkpoint;
    size_t checkpoint_len;
    uint32_t map_id;
    TbBool cards;
    unsigned sent_card;
    uint64_t card_next;
    uint64_t away[2], ready_at;
    int ready_user[2];
} link_dm;
static struct DmRoster *const roster = &dm_room.roster;

enum { Hello = 1, Board, Snapshot, Claim, Talk, Launch, Progress, Play, Abort, Rules, Fetch, Terrain, Resume, Refused, Backup, Stored, Deputy, Challenge, Reclaim, BoardDetail, MapGroup, MapMetadata, History, Results, Returned, Forfeit, RequestCard, PublicCard };
/* v7 requires reliable postgame results and lobby return on both ends. */
#define DM_PROTOCOL 0x444d0007
/* Wire types contain only fixed-width fields. All supported game targets are little endian. */
struct DmRequest { uint32_t revision; uint8_t cmd, seat, value, pad; };
struct DmMessage { uint8_t channel; char line[DmChatLen+24]; };

static void receive_backup(const uint8_t *data, size_t size);
static void send_backup(void);

static void send_to(ENetPeer *peer, int type, const void *data, size_t len)
{
    if (!peer) return;
    ENetPacket *packet = enet_packet_create(NULL,len+1,ENET_PACKET_FLAG_RELIABLE);
    if (!packet) return;
    packet->data[0] = type;
    if (len) memcpy(packet->data+1,data,len);
    if (enet_peer_send(peer,0,packet)) enet_packet_destroy(packet);
}

static void broadcast(int type, const void *data, size_t len)
{
    for (int i = 0; i < roster->count; ++i)
        send_to(link_dm.peer[i],type,data,len);
}

/* Optional v7 extension. Keep artwork out of the frequently sent roster.
 * Slot numbers survive team sorting and removals, unlike roster indices. */
static struct PlayerCard dm_cards[DmMaxRealms];
static uint64_t card_allowed[DmMaxRealms];

const struct PlayerCard *dm_player_card(int seat)
{
    if (seat < 0 || seat >= roster->count || roster->member[seat].bot) return NULL;
    if (dm_room.online) {
        if (dm_room.host || !online.joined || seat >= 2) return NULL;
        const struct OnlinePlayer *player = seat == dm_room.self ? &online.me : &online.opponent;
        return player->card.version ? &player->card : NULL;
    }
    if (seat == dm_room.self) return player_card_local();
    const int slot = roster->member[seat].slot;
    if (slot < 0 || slot >= DmMaxRealms) return NULL;
    const struct PlayerCard *card = &dm_cards[slot];
    return card->version ? card : NULL;
}

static void dm_send_card(ENetPeer *peer, int seat)
{
    const struct PlayerCard *card = dm_player_card(seat);
    if (!card) return;
    /* The relay assigns the slot. Neither a guest nor its on-disk data can claim one. */
    struct PlayerCard *out = &dm_cards[roster->member[seat].slot];
    if (card != out) {
        memcpy(out,card,player_card_size(card));
        out->slot = roster->member[seat].slot;
    }
    send_to(peer,PublicCard,out,player_card_size(out));
}

static void relay_card(int who, const uint8_t *data, size_t n)
{
    if (who < 0 || who >= roster->count || roster->member[who].bot) return;
    int slot = roster->member[who].slot;
    uint64_t now = SDL_GetTicks();
    if (now < card_allowed[slot]) return;
    const TbBool first = !card_allowed[slot];
    if (!player_card_receive(&dm_cards[slot],data,n,slot)) return;
    card_allowed[slot] = now+1000;
    for (int i = 0; i < roster->count; ++i) {
        if (i == who || roster->member[i].bot) continue;
        if (first) dm_send_card(link_dm.peer[who],i);
        if (link_dm.peer[i] && card_allowed[roster->member[i].slot])
            dm_send_card(link_dm.peer[i],who);
    }
    SYNCLOG("Deathmatch: shared profile from seat %d (%d frames)",who,dm_cards[slot].frames);
}

static void dm_publish_card(void)
{
    if (!roster->count || dm_room.self >= roster->count || dm_room.self < 0 ||
        (!dm_room.host && !link_dm.cards) || link_dm.sent_card == player_card_revision() ||
        SDL_GetTicks() < link_dm.card_next) return;
    const struct PlayerCard *card = player_card_local();
    link_dm.card_next = SDL_GetTicks()+1500;
    if (!card) return;
    link_dm.sent_card = player_card_revision();
    if (!dm_room.host) send_to(link_dm.peer[0],PublicCard,card,player_card_size(card));
    else for (int i = 0; i < roster->count; ++i)
        if (link_dm.peer[i] && card_allowed[roster->member[i].slot])
            dm_send_card(link_dm.peer[i],dm_room.self);
}

static void snapshot(int i)
{
    uint8_t packet[1+sizeof(*roster)];
    packet[0] = i;
    memcpy(packet+1,roster,sizeof(*roster));
    send_to(link_dm.peer[i],Snapshot,packet,sizeof(packet));
}

static void sync_roster(void)
{
    for (int i = 0; i < roster->count; ++i)
        if (link_dm.peer[i]) snapshot(i);
}

/* Keep the small v6 Board packet for compatibility. New clients also take
 * a lossless slab layer on the same ordered channel before the snapshot. */
struct Preview {
    uint32_t checksum;
    uint8_t header[offsetof(struct DmBoard,ground)], tiles[40*40];
};
static void send_preview(ENetPeer *peer)
{
    const struct DmBoard *b = &dm_room.board;
    struct Preview p = {0};
    p.checksum = SDL_crc32(0,b,sizeof(*b));
    memcpy(p.header,b,sizeof(p.header));
    for (int y = 0; y < 40; ++y)
        for (int x = 0; x < 40; ++x)
            p.tiles[y*40+x] = b->ground[(y*b->side/40)*b->side+x*b->side/40];
    send_to(peer,Board,&p,sizeof(p));
    if (roster->map_type == DmMapCustom) {
        send_to(peer,MapGroup,&dm_room.map_group,1);
        send_to(peer,MapMetadata,&dm_room.map_meta,sizeof(dm_room.map_meta));
    }
    size_t size = kfx_zlib_bound(sizeof(b->ground));
    uint8_t *data = malloc(size);
    if (data && kfx_zlib_compress(data,&size,b->ground,sizeof(b->ground),1))
        send_to(peer,BoardDetail,data,size);
    free(data);
}

/* Local host preferences are separate from the network snapshot and
 * reconnect tickets. A guest always leaves an open slot in the template. */
struct DmPreferences {
    uint32_t version, seed, closed;
    uint8_t style, type, side, biome;
    char map[sizeof(roster->map)];
    struct WorldGameRules rules;
    struct { uint8_t team, colour, faction; } seats[DmMaxRealms];
    uint32_t checksum;
};

static void save_preferences(void)
{
    struct DmPreferences pref = {0};
    pref.version = 1;
    pref.seed = roster->seed;
    pref.closed = roster->closed;
    pref.style = roster->style;
    pref.type = roster->map_type;
    pref.side = dm_room.board.side;
    pref.biome = dm_room.board.biome;
    pref.rules = dm_room.rules;
    if (roster->map_type == DmMapCustom) dm_map_key(pref.map,sizeof(pref.map));
    for (int i = 0; i < roster->count; ++i) {
        const struct DmMember *m = &roster->member[i];
        if (i && !m->bot) continue;
        pref.seats[m->slot].team = m->team;
        pref.seats[m->slot].colour = m->colour;
        pref.seats[m->slot].faction = m->faction;
    }
    pref.checksum = SDL_crc32(0,&pref,offsetof(struct DmPreferences,checksum));
    if (pref.checksum == link_dm.settings_crc) return;
    char path[DISKPATH_SIZE], temp[DISKPATH_SIZE];
    save_folder_file("deathmatch-settings.bin",path,sizeof(path));
    save_folder_file("deathmatch-settings.tmp",temp,sizeof(temp));
    if (SDL_SaveFile(temp,&pref,sizeof(pref)) && SDL_RenamePath(temp,path))
        link_dm.settings_crc = pref.checksum;
    else
        WARNLOG("Could not save Deathmatch settings: %s",SDL_GetError());
}

void dm_changed(TbBool board)
{
    if (!dm_room.host || dm_room.active || link_dm.batching) return;
    if (link_dm.remember) save_preferences();
    ++roster->revision;
    for (int i = 0; i < roster->count; ++i)
        roster->member[i].ready = roster->member[i].bot;
    broadcast(Rules,&dm_room.rules,sizeof(dm_room.rules));
    if (board)
        for (int i = 1; i < roster->count; ++i)
            if (link_dm.peer[i]) send_preview(link_dm.peer[i]);
    sync_roster();
}

int dm_player(int seat)
{
    static const int seats[] = {0,1,2,3,6,7,10,11,12,13,14,15,16,17,18,19};
    _Static_assert(sizeof(seats)/sizeof(seats[0]) == DmMaxRealms, "Missing Deathmatch player IDs");
    return seat >= 0 && seat < roster->count ? seats[seat] : PLAYER_NONE;
}

int dm_seat(int player)
{
    for (int i = 0; i < roster->count; ++i)
        if (dm_player(i) == player) return i;
    return -1;
}

int dm_at(int cx, int cy)
{
    if (dm_room.active)
        for (int i = 0; i < roster->count; ++i)
            if (dm_room.arena.seats[i].cx == cx && dm_room.arena.seats[i].cy == cy) return i;
    return -1;
}

int dm_occupant(int spot)
{
    for (int i = 0; i < roster->count; ++i)
        if (roster->member[i].spot == spot) return i;
    return -1;
}

int dm_shade(int seat)
{
    int shade = 0;
    for (int i = 0; i < seat; ++i)
        if (roster->member[i].colour == roster->member[seat].colour) ++shade;
    return shade;
}

static void unclaim(int seat)
{
    int order = roster->member[seat].order;
    if (order)
        for (int i = 0; i < roster->count; ++i)
            if (roster->member[i].order > order) --roster->member[i].order;
    roster->member[seat].order = roster->member[seat].spot = 0;
}

static void remove_member(int seat)
{
    int slot = roster->member[seat].slot;
    dm_cards[slot].version = 0;
    card_allowed[slot] = 0;
    unclaim(seat);
    --roster->count;
    for (int i = seat; i < roster->count; ++i) {
        roster->member[i] = roster->member[i+1];
        link_dm.peer[i] = link_dm.peer[i+1];
    }
    link_dm.peer[roster->count] = NULL;
    memset(&roster->member[roster->count],0,sizeof(roster->member[0]));
    dm_changed(false);
}

int dm_slot(int slot)
{
    for (int i = 0; i < roster->count; ++i)
        if (roster->member[i].slot == slot) return i;
    return -1;
}

static int open_slot(void)
{
    for (int i = 0; i < DmMaxRealms; ++i)
        if (!(roster->closed & (1u << i)) && dm_slot(i) < 0) return i;
    return -1;
}

static void add_member(const char *name, ENetPeer *peer, TbBool bot, int slot)
{
    if (slot < 0) return;
    int seat = roster->count++;
    struct DmMember *m = &roster->member[seat];
    m->slot = slot;
    /* Free for all initially, including bots added after a slot change. */
    unsigned used = 0;
    for (int i = 0; i < seat; ++i) used |= 1u << roster->member[i].team;
    m->team = 1;
    while (used & (1u << m->team)) ++m->team;
    for (int i = 0; i < DmFamilies; ++i) {
        m->colour = (seat+i)%DmFamilies;
        int j = 0;
        while (j < seat && (roster->member[j].team != m->team || roster->member[j].colour != m->colour)) ++j;
        if (j == seat) break;
    }
    m->bot = bot;
    SDL_strlcpy(m->name,name,sizeof(m->name));
    link_dm.peer[seat] = peer;
    if (peer) send_preview(peer);
    dm_changed(false);
    if (peer) send_to(peer,RequestCard,NULL,0);
}

/* The same team-sorted order the player sees, even after individual slot edits. */
int dm_spot_target(int spot)
{
    int owner = dm_occupant(spot);
    if (owner >= 0) return owner == dm_room.self || (dm_room.host && roster->member[owner].bot) ? owner : -1;
    if (dm_room.host && roster->member[0].spot) {
        int next = -1;
        for (int i = 1; i < roster->count; ++i) {
            struct DmMember *m = &roster->member[i];
            if (m->bot && !m->spot && (next < 0 || m->team < roster->member[next].team)) next = i;
        }
        if (next >= 0) return next;
    }
    return dm_room.self;
}

/* Keep humans and already configured bots in place. Open is the remainder. */
void dm_set_slots(int ai, int empty)
{
    if (!dm_room.host || dm_room.active || ai < 0 || empty < 0) return;
    int humans = 0;
    for (int i = 0; i < roster->count; ++i) humans += !roster->member[i].bot;
    if (ai+humans > dm_room.board.count || ai+humans+empty > DmMaxRealms) return;
    link_dm.batching = true;
    for (int slot = DmMaxRealms-1; slot > 0 && roster->count > humans+ai; --slot) {
        int i = dm_slot(slot);
        if (i >= 0 && roster->member[i].bot) remove_member(i);
    }
    roster->closed = 0;
    while (roster->count < humans+ai) add_member("",NULL,true,open_slot());
    for (int slot = DmMaxRealms-1; slot > 0 && empty; --slot)
        if (dm_slot(slot) < 0) { roster->closed |= 1u << slot; --empty; }
    link_dm.batching = false;
    dm_changed(false);
}

static void apply(int who, int cmd, int seat, int value)
{
    if (dm_room.active || who < 0 || who >= roster->count) return;
    if (cmd == DmcSlot && !who && seat > 0 && seat < DmMaxRealms && value >= 0 && value <= 2) {
        const int idx = dm_slot(seat);
        if (idx >= 0) {
            if (value == 1 && roster->member[idx].bot) return;
            if (link_dm.peer[idx]) enet_peer_disconnect(link_dm.peer[idx],0);
            remove_member(idx);
        }
        if (value == 2) roster->closed |= 1u << seat;
        else roster->closed &= ~(1u << seat);
        if (value == 1 && roster->count < dm_room.board.count) add_member("",NULL,true,seat);
        else dm_changed(false);
        return;
    }
    if (cmd == DmcAdd && !who && roster->count < dm_room.board.count) {
        add_member("",NULL,true,open_slot());
        return;
    }
    if (seat < 0 || seat >= roster->count) return;
    struct DmMember *m = &roster->member[seat];
    if (seat != who && (who || !m->bot)) return;
    switch (cmd) {
    case DmcReady:
        if (m->bot || value != !m->ready) return;
        m->ready = value;
        sync_roster();
        return;
    case DmcRemove:
        if (m->bot && !who) remove_member(seat);
        return;
    case DmcColour:
        if (value < 0 || value >= DmFamilies) return;
        m->colour = value;
        break;
    case DmcFaction:
        if (value < 0 || value > WgrF_Undead) return;
        m->faction = value;
        break;
    case DmcTeam:
        if (value < 1 || value > DmMaxRealms) return;
        m->team = value;
        break;
    case DmcHeart:
        if (value < 1 || value > dm_room.board.count) return;
        if (m->spot == value) unclaim(seat);
        else {
            if (dm_occupant(value) >= 0) return;
            if (!m->order) {
                m->order = 1;
                for (int j = 0; j < roster->count; ++j)
                    if (roster->member[j].spot) ++m->order;
            }
            m->spot = value;
        }
        break;
    default: return;
    }
    dm_changed(false);
}

void dm_command(int cmd, int seat, int value)
{
    if (dm_room.host) apply(0,cmd,seat,value);
    else {
        const struct DmRequest req = {roster->revision,cmd,seat,value,0};
        send_to(link_dm.peer[0],Claim,&req,sizeof(req));
    }
}

static int safe_text(const char *s, size_t n)
{
    if (!n || !s[0] || s[n-1]) return 0;
    while (*s) {
        Uint32 cp = SDL_StepUTF8(&s,NULL);
        if (cp < 32 || cp == 127 || cp == 0xfffd) return 0;
    }
    return 1;
}

static void remember(const struct DmMessage *msg)
{
    int t = msg->channel;
    if (t > 1 || !safe_text(msg->line,sizeof(msg->line))) return;
    SDL_strlcpy(dm_room.chat[t][dm_room.lines[t]++ % DmLines],msg->line,sizeof(msg->line));
}

static void relay(int sender, int team, const char *line)
{
    if (team < 0 || team > 1 || sender < 0 || sender >= roster->count || !line[0]) return;
    struct DmMessage msg = { .channel = team };
    snprintf(msg.line,sizeof(msg.line),"%s  >  %.*s",roster->member[sender].name,DmChatLen-1,line);
    for (int i = 0; i < roster->count; ++i) {
        if (team && roster->member[i].team != roster->member[sender].team) continue;
        if (i == 0) remember(&msg);
        else send_to(link_dm.peer[i],Talk,&msg,sizeof(msg));
    }
}

void dm_chat(int team, const char *text)
{
    if (!*text || dm_room.loading) return;
    if (dm_room.host) relay(0,team,text);
    else {
        struct DmMessage msg = { .channel = team };
        SDL_strlcpy(msg.line,text,DmChatLen);
        send_to(link_dm.peer[0],Talk,&msg,sizeof(msg));
    }
}

TbBool dm_can_start(void)
{
    if (!dm_room.host || dm_room.loading || roster->count < 2 || roster->count > dm_room.board.count) return false;
    TbBool opponent = false;
    for (int i = 0; i < roster->count; ++i) {
        if (!roster->member[i].ready) return false;
        if (roster->member[i].team != roster->member[0].team) opponent = true;
    }
    return opponent;
}

/* A seat capability is random and scoped to one match. Keep the last few locally
 * across app restarts. Neither player names nor a claimed slot authenticate a login. */
struct Reservation { uint64_t ticket; uint32_t session, seat; };
static struct Reservation saved_seat(uint64_t issue)
{
    static struct Reservation recent[8];
    char path[512];
    save_folder_file("deathmatch-seats.bin",path,sizeof(path));
    FILE *f = fopen(path,"rb");
    if (f) {
        struct Reservation disk[8];
        if (fread(disk,sizeof(disk),1,f) == 1) memcpy(recent,disk,sizeof(disk));
        fclose(f);
    }
    int i = 0;
    while (i < 8 && recent[i].session != roster->session) ++i;
    if (!issue) return i < 8 ? recent[i] : (struct Reservation){0};
    memmove(recent+1,recent,min(i,7)*sizeof(*recent));
    recent[0] = (struct Reservation){issue,roster->session,dm_room.self};
    f = fopen(path,"wb");
    if (f) {
        if (fwrite(recent,sizeof(recent),1,f) != 1) WARNLOG("Cannot persist Deathmatch seat");
        fclose(f);
    }
    return recent[0];
}

static TbBool matches_preview(const struct DmBoard *b)
{
    return dm_valid_board(b) && SDL_crc32(0,b,sizeof(*b)) == link_dm.map_id &&
        !memcmp(b,link_dm.previous_header,sizeof(link_dm.previous_header));
}

static TbBool cached_map(TbBool store)
{
    /* Bounded, data-only cache. A remote filename never becomes a filesystem path. */
    char path[512], name[48];
    snprintf(name,sizeof(name),"deathmatch-map-%u.bin",link_dm.map_id%16);
    FILE *f = fopen(save_folder_file(name,path,sizeof(path)),store ? "wb" : "rb");
    if (!f) return false;
    struct DmBoard b;
    TbBool ok;
    if (store) ok = fwrite(&dm_room.board,sizeof(b),1,f) == 1;
    else {
        ok = fread(&b,sizeof(b),1,f) == 1 && matches_preview(&b);
        if (ok) dm_room.board = b;
    }
    fclose(f);
    return ok;
}

/* Both the lobby and launch resolve unclaimed Hearts by greatest distance
 * to the nearest occupied start. Previewing must not claim or number a spot. */
static TbBool assign_spots(struct DmRoster *r, const struct DmBoard *b)
{
    if (!r->count || r->count > b->count) return false;
    unsigned taken = 0;
    for (int i = 0; i < r->count; ++i) {
        int spot = r->member[i].spot;
        if (spot > b->count || (spot && (taken & (1u << spot)))) return false;
        if (spot) taken |= 1u << spot;
    }
    for (int i = 0; i < r->count; ++i) {
        struct DmMember *m = &r->member[i];
        if (m->spot) continue;
        int best = -1;
        for (int j = 0; j < b->count; ++j) {
            if (taken & (1u << (j+1))) continue;
            int d = 1000;
            for (int k = 0; k < r->count; ++k) {
                int t = r->member[k].spot-1;
                if (t < 0 || k == i) continue;
                int x = b->x[t]-b->x[j], y = b->y[t]-b->y[j];
                d = min(d,x*x+y*y);
            }
            if (d > best) { best = d; m->spot = j+1; }
        }
        taken |= 1u << m->spot;
    }
    return true;
}

static void seat_layout(const struct DmRoster *r, const struct DmBoard *b, struct DmArena *arena)
{
    const int origin = r->member[0].spot-1;
    *arena = (struct DmArena){ .side = b->side,
        .left = -DmHome - b->inset - WG_CHUNK*b->x[origin],
        .top = -DmHome - b->inset - WG_CHUNK*b->y[origin] };
    for (int i = 0; i < r->count; ++i) {
        int j = r->member[i].spot-1;
        arena->seats[i].cx = b->x[j]-b->x[origin];
        arena->seats[i].cy = b->y[j]-b->y[origin];
    }
}

TbBool dm_preview_layout(struct DmArena *arena)
{
    struct DmRoster projected = *roster;
    if (!assign_spots(&projected,&dm_room.board)) return false;
    seat_layout(&projected,&dm_room.board,arena);
    return true;
}

/* Both the lossless lobby preview and the older loading transfer can
 * supply a map. Publish only the verified board when the game starts. */
static void keep_received_map(void)
{
    if (roster->map_type == DmMapCustom && !dm_room.board.inset &&
        safe_text(roster->map,sizeof(roster->map)) && dm_store_received_map())
        dm_room.download = 100;
}

static void freeze_layout(void)
{
    memset(&dm_report,0,sizeof(dm_report));
    memset(&dm_summary,0,sizeof(dm_summary));
    dm_room.surrender = 0;
    dm_room.leaving = false;
    seat_layout(roster,&dm_room.board,&dm_room.arena);
    dm_room.humans = 0;
    for (int i = 0; i < roster->count; ++i)
        if (!roster->member[i].bot) dm_room.humans |= 1u << i;
    dm_room.active = dm_room.loading = true;
    link_dm.since = SDL_GetTicks();
    dm_room.download = -1;
    if (dm_room.online) {
        /* All three processes generated the assigned board. There is no
         * public lobby, map download or checkpoint migration. */
        if (!dm_room.host) world_loading_start(false);
        return;
    }
    if (!dm_room.host && matches_preview(&dm_room.board)) {
        /* The preview already supplied the verified map. Older hosts
           and incomplete previews still use the normal loading transfer. */
        if (!cached_map(false)) cached_map(true);
        SYNCLOG("Deathmatch: verified lobby terrain for launch (%d slabs)",dm_room.board.side);
    } else if (!dm_room.host && !cached_map(false)) {
        dm_room.download = 0;
        link_dm.received = 0;
        send_to(link_dm.peer[0],Fetch,NULL,0);
    }
    if (!dm_room.host && dm_room.download < 0) keep_received_map();
    world_loading_start(true);
}

TbBool dm_online_open(const struct OnlineMatch *match, TbBool dedicated)
{
    if (!match || !match->session || !match->seed || match->seed > 99999999 ||
        match->self < 0 || match->self > 1 || !match->name[0][0] || !match->name[1][0] ||
        (dedicated && (!match->ticket[0] || !match->ticket[1] || match->ticket[0] == match->ticket[1])))
        return false;
    dm_leave();
    dm_room.online = true;
    dm_room.host = dedicated;
    dm_room.self = match->self;
    dm_room.rejoining = match->rejoining;
    struct DmSetup setup;
    dm_setup_defaults(&setup);
    setup.seed = match->seed;
    setup.opponents = 1;
    dm_room.rules = setup.rules.world;
    dm_set_general(&dm_room.rules,DmAllowAssist,false);
    setup.rules.world = dm_room.rules;
    roster->session = (uint32_t)(match->session >> 32);
    roster->revision = (uint32_t)match->session;
    roster->seed = setup.seed;
    roster->style = setup.style;
    roster->starting = true;
    link_dm.batching = true;
    for (int i = 0; i < 2; ++i) {
        add_member(match->name[i],NULL,false,i);
        roster->member[i].ready = 1;
        link_dm.tickets[i] = match->ticket[i];
        link_dm.ready_user[i] = -1;
    }
    link_dm.batching = false;
    link_dm.joined = true;
    link_dm.standby = -1;
    dm_room.board.side = DmDefaultSide;
    wg_dm_generate(&dm_room.board,setup.seed);
    if (!assign_spots(roster,&dm_room.board)) {
        dm_leave();
        return false;
    }
    if (dedicated) {
        struct WorldGameRules rules;
        dm_match_rules(&setup,&rules);
        world_game_rules_set_next(&rules);
    }
    freeze_layout();
    SYNCLOG("Online: assigned two human seats (%s)",dedicated ? "referee" : "player");
    return true;
}

void dm_launch(void)
{
    if (!dm_can_start() || !assign_spots(roster,&dm_room.board)) return;
    roster->starting = true;
    netsec_random(&link_dm.tickets[0],sizeof(uint64_t));
    if (link_dm.net) saved_seat(link_dm.tickets[0]);
    sync_roster();
    for (int i = 1; i < roster->count; ++i)
        if (link_dm.peer[i]) {
            uint64_t *ticket = &link_dm.tickets[i];
            netsec_random(ticket,sizeof(*ticket));
            send_to(link_dm.peer[i],Launch,ticket,sizeof(*ticket));
        }
    if (link_dm.net) enet_host_flush(link_dm.net);
    freeze_layout();
}

int dm_ticket_player(uint64_t ticket)
{
    if (ticket && dm_room.active && dm_room.host)
        for (int i = 0; i < roster->count; ++i)
            if ((dm_room.online || i != dm_room.self) && link_dm.tickets[i] == ticket &&
                !dm_report.finished && !(dm_report.eliminated & (1u << i))) return dm_player(i);
    return PLAYER_NONE;
}

TbBool dm_game_reserved(uint64_t ticket)
{
    int player = dm_ticket_player(ticket);
    return player != PLAYER_NONE && (dm_room.loading || get_player_primary_user(get_player(player)) < 0);
}

static void close_lobby(void)
{
    if (link_dm.listed) {
        wnet_server_end();
        wnet_server_set_absent(0);
        link_dm.listed = false;
    }
    if (link_dm.net) {
        if (dm_room.host) port_forward_set_lobby_mapping(0);
        for (int i = 0; i < DmMaxRealms; ++i)
            if (link_dm.peer[i]) enet_peer_disconnect_now(link_dm.peer[i],0);
        enet_host_destroy(link_dm.net);
        enet_deinitialize();
    }
    link_dm.net = NULL;
    memset(link_dm.peer,0,sizeof(link_dm.peer));
}

/* The simulation alone takes the snapshot. The worker sees only private bytes.
 * Join it before replacing the standby or freeing any session state. */
static struct {
    SDL_Thread *thread;
    SDL_AtomicInt done;
    char *raw, *packed;
    size_t len, bytes;
    uint32_t generation;
    struct DmReport history;
} checkpoint_job;

static int SDLCALL pack_checkpoint(void *unused)
{
    (void)unused;
    checkpoint_job.packed = pack_resync_data(checkpoint_job.generation,checkpoint_job.raw,checkpoint_job.len,&checkpoint_job.bytes);
    free(checkpoint_job.raw);
    SDL_SetAtomicInt(&checkpoint_job.done,1);
    return 0;
}

static void discard_job(void)
{
    if (!checkpoint_job.thread) return;
    SDL_WaitThread(checkpoint_job.thread,NULL);
    free(checkpoint_job.packed);
    checkpoint_job.thread = NULL;
}

void dm_leave(void)
{
    discard_job();
    close_lobby();
    free(link_dm.checkpoint);
    memset(&link_dm,0,sizeof(link_dm));
    memset(dm_cards,0,sizeof(dm_cards));
    memset(card_allowed,0,sizeof(card_allowed));
    player_card_changed();
    memset(&dm_room,0,sizeof(dm_room));
    memset(&dm_report,0,sizeof(dm_report));
    memset(&dm_summary,0,sizeof(dm_summary));
}

/* The public hub also serves older games. Preserve its title wire format,
 * with a stable match ID and host generation for automatic rediscovery. */
const char *dm_world_title(const char *title)
{
    return !strncmp(title,"DM-",3) && strspn(title+3,"0123456789abcdef") == 10 && title[13] == ' ' ? title+14 : NULL;
}

static int ENET_CALLBACK dm_intercept(ENetHost *h, ENetEvent *event)
{
    (void)event;
    return wnet_game_port_intercept(h);
}

static TbBool listen_lobby(void)
{
    ENetAddress addr;
    enet_address_build_any(&addr,ENET_ADDRESS_TYPE_IPV4);
    addr.port = DmPort;
    if (enet_initialize()) return false;
    link_dm.net = enet_host_create(ENET_ADDRESS_TYPE_IPV4,&addr,DmMaxRealms+4,1,0,0);
    if (!link_dm.net) { enet_deinitialize(); return false; }
    link_dm.net->intercept = dm_intercept;
    port_forward_set_lobby_mapping(addr.port);
    SYNCLOG("Deathmatch: lobby listening on UDP %u",(unsigned)addr.port);
    return true;
}

TbBool dm_invite_code(char code[11])
{
    if (!link_dm.net || !roster->count || dm_room.active || dm_room.online ||
        dm_room.loading || roster->starting) return false;
    snprintf(code,11,"%08x%02x",(unsigned)roster->session,(unsigned)roster->epoch);
    return true;
}

void dm_advertise(void)
{
    if (!dm_room.host || !link_dm.net) return;
    port_forward_keepalive();
    if (!link_dm.listed) {
        char title[WNET_TITLE_MAX];
        snprintf(title,sizeof(title),"DM-%08x%02x %s",(unsigned)roster->session,roster->epoch,roster->member[0].name);
        wnet_server_set_locked(false);
        wnet_server_begin(title,DmPort);
        link_dm.listed = true;
    }
    int absent = 0, capacity = roster->count;
    if (dm_room.active) {
        if (!dm_room.loading)
            for (int i = 0; i < roster->count; ++i)
                if (!roster->member[i].bot && get_player_primary_user(get_player(dm_player(i))) < 0) ++absent;
    } else {
        for (int i = 0; i < DmMaxRealms; ++i)
            if (dm_slot(i) < 0 && !(roster->closed & (1u<<i))) ++capacity;
    }
    wnet_server_set_absent(absent);
    wnet_server_tick(roster->count-absent,min(capacity,dm_room.board.count));
}

/* Rebuild from the current map catalogue. Never open a path supplied
 * by the preferences file or restore active players, chat or readiness. */
static void load_preferences(void)
{
    char path[DISKPATH_SIZE];
    struct DmPreferences pref;
    FILE *fp = fopen(save_folder_file("deathmatch-settings.bin",path,sizeof(path)),"rb");
    if (!fp) return;
    const TbBool read_ok = fread(&pref,sizeof(pref),1,fp) == 1 && fgetc(fp) == EOF;
    fclose(fp);
    if (!read_ok || pref.version != 1 || SDL_crc32(0,&pref,offsetof(struct DmPreferences,checksum)) != pref.checksum ||
        !pref.seed || pref.seed > 99999999 || pref.style >= DmS_Count || pref.type > DmMapSeed ||
        pref.map[sizeof(pref.map)-1] || !pref.seats[0].team || (pref.closed >> DmMaxRealms) ||
        (pref.type != DmMapCustom && (pref.side < DmMinSide || pref.side > DmMaxSide || pref.biome > WgB_COUNT)))
        return;
    for (int slot = 0; slot < DmMaxRealms; ++slot)
        if (pref.seats[slot].team > DmMaxRealms || pref.seats[slot].colour >= DmFamilies ||
            pref.seats[slot].faction > WgrF_Undead || (pref.seats[slot].team && (pref.closed & (1u<<slot))))
            return;
    link_dm.settings_crc = pref.checksum;
    dm_room.rules = pref.rules;
    dm_normalize_economy(&dm_room.rules);
    roster->seed = pref.seed;
    roster->style = pref.style;
    roster->closed = pref.closed;
    for (int slot = 0; slot < DmMaxRealms; ++slot) {
        if (!pref.seats[slot].team) continue;
        if (slot) add_member("",NULL,true,slot);
        struct DmMember *m = &roster->member[roster->count-1];
        m->team = pref.seats[slot].team;
        m->colour = pref.seats[slot].colour;
        m->faction = pref.seats[slot].faction;
    }
    roster->map_type = pref.type;
    if (pref.type == DmMapCustom) {
        dm_restore_map(pref.map);
    } else {
        dm_generate_board(pref.side,pref.biome,pref.seed);
    }
}

TbBool dm_host(const char *name, TbBool offline)
{
    dm_leave();
    if (!offline && !listen_lobby()) return false;
    netsec_random(&roster->session,sizeof(roster->session));
    link_dm.standby = -1;
    dm_room.host = true;
    struct DmSetup defaults;
    dm_setup_defaults(&defaults);
    dm_room.rules = defaults.rules.world;
    link_dm.batching = true;
    add_member(name,NULL,false,0);
    roster->seed = 73041926;
    /* Menu automation normally starts from clean defaults. */
    const TbBool remember = !getenv("KFX_WORLD_MENU") || getenv("KFX_DM_TEST_SETTINGS");
    if (remember) load_preferences();
    if (!dm_room.board.count && !dm_default_board() && !dm_generate_board(DmDefaultSide,0,roster->seed)) {
        dm_leave();
        return false;
    }
    link_dm.batching = false;
    dm_changed(true);
    link_dm.remember = remember;
    if (!offline) dm_advertise();
    return true;
}

TbBool dm_connect(const char *name, const char *address, int port)
{
    dm_leave();
    link_dm.standby = -1;
    ENetAddress addr;
    if (!address[0] || port < 1 || port > UINT16_MAX || enet_initialize()) return false;
    if (enet_address_set_host(&addr,ENET_ADDRESS_TYPE_IPV4,address) < 0) { enet_deinitialize(); return false; }
    addr.port = (uint16_t)port;
    SYNCLOG("Deathmatch: connecting to lobby on UDP %d",port);
    link_dm.net = enet_host_create(ENET_ADDRESS_TYPE_IPV4,NULL,1,1,0,0);
    if (!link_dm.net) { enet_deinitialize(); return false; }
    link_dm.peer[0] = enet_host_connect(link_dm.net,&addr,1,DM_PROTOCOL);
    if (!link_dm.peer[0]) { dm_leave(); return false; }
    SDL_strlcpy(link_dm.address,address,sizeof(link_dm.address));
    SDL_strlcpy(link_dm.name,name,sizeof(link_dm.name));
    link_dm.since = SDL_GetTicks();
    return true;
}

static void on_request(ENetPeer *peer, int type, const uint8_t *p, size_t n)
{
    const int connection = peer->incomingPeerID;
    if (connection < 0 || connection >= DmMaxRealms+4) return;
    int who = 0;
    while (who < roster->count && link_dm.peer[who] != peer) ++who;
    if (who == roster->count) {
        if (type == Reclaim && n == sizeof(uint64_t) && link_dm.go && link_dm.challenge[connection]) {
            link_dm.challenge[connection] = false;
            uint64_t proof;
            memcpy(&proof,p,sizeof(proof));
            for (int i = 0; i < roster->count; ++i) {
                if (i == dm_room.self || !link_dm.tickets[i] ||
                    netsec_derive(link_dm.tickets[i],link_dm.nonce[connection]) != proof) continue;
                if (dm_ticket_player(link_dm.tickets[i]) == PLAYER_NONE ||
                    get_player_primary_user(get_player(dm_player(i))) >= 0) break;
                if (link_dm.peer[i]) enet_peer_disconnect_now(link_dm.peer[i],0);
                link_dm.peer[i] = peer;
                SYNCLOG("Deathmatch: returning player authenticated for slot %d",i);
                send_preview(peer);
                send_to(peer,Rules,&dm_room.rules,sizeof(dm_room.rules));
                send_to(peer,Resume,roster,sizeof(*roster));
                card_allowed[roster->member[i].slot] = 0;
                send_to(peer,RequestCard,NULL,0);
                uint8_t port[2] = {link_dm.port&255,link_dm.port>>8};
                send_to(peer,Progress,port,sizeof(port));
                return;
            }
            send_to(peer,Refused,NULL,0);
            enet_peer_disconnect_later(peer,0);
        } else if (type != Hello || n != sizeof(link_dm.name) || !safe_text((const char *)p,n)) {
            enet_peer_disconnect(peer,0);
        } else if (dm_room.active && link_dm.go) {
            uint8_t msg[sizeof(roster->session)+NETSEC_KEY_LEN];
            netsec_random(link_dm.nonce[connection],NETSEC_KEY_LEN);
            link_dm.challenge[connection] = true;
            memcpy(msg,&roster->session,sizeof(roster->session));
            memcpy(msg+sizeof(roster->session),link_dm.nonce[connection],NETSEC_KEY_LEN);
            send_to(peer,Challenge,msg,sizeof(msg));
        } else if (dm_room.active || open_slot() < 0 || roster->count >= dm_room.board.count) {
            send_to(peer,Refused,NULL,0);
            enet_peer_disconnect_later(peer,0);
        } else add_member((const char *)p,peer,false,open_slot());
        return;
    }
    if (type == PublicCard) { relay_card(who,p,n); return; }
    if (dm_room.active) {
        if (type == Forfeit && !n && link_dm.go) dm_room.surrender |= 1u << who;
        if (type == Fetch && !n && !peer->data) {
            peer->data = (void *)roster;
            const uint8_t *bytes = (const uint8_t *)&dm_room.board;
            for (size_t pos = 0; pos < sizeof(dm_room.board); pos += 4096)
                send_to(peer,Terrain,bytes+pos,min(4096,sizeof(dm_room.board)-pos));
            return;
        }
        if (type == Stored && !n && who == link_dm.standby) {
            link_dm.checkpoint_len = 0;
            if (!link_dm.checkpoint_at) link_dm.checkpoint_at = SDL_GetTicks();
        }
        if (type == Progress && n == 1 && p[0] <= 100 && p[0] > roster->member[who].progress) {
            roster->member[who].progress = p[0];
            sync_roster();
        }
        return;
    }
    if (type == Returned && !n) {
        /* The host might have edited the board while this guest was reading. */
        send_preview(peer);
        send_to(peer,Rules,&dm_room.rules,sizeof(dm_room.rules));
        snapshot(who);
    } else if (type == Claim && n == sizeof(struct DmRequest)) {
        struct DmRequest req;
        memcpy(&req,p,n);
        if (req.seat == who && (req.cmd != DmcReady || req.revision == roster->revision))
            apply(who,req.cmd,who,req.value);
    } else if (type == Talk && n == sizeof(struct DmMessage)) {
        struct DmMessage msg;
        memcpy(&msg,p,n);
        if (safe_text(msg.line,DmChatLen)) relay(who,msg.channel,msg.line);
    }
}

TbBool dm_valid_board(const struct DmBoard *b)
{
    if (b->side < 32 || b->side > DmMaxSide || b->count < 2 ||
        b->count > DmSeatLimit || b->biome > WgB_COUNT) return false;
    if (b->inset) {
        if (b->side < DmMinSide || b->count != DmSeatLimit || b->inset != 4 + (b->side-8)%WG_CHUNK/2)
            return false;
    } else if (b->side%WG_CHUNK) return false;
    const int chunks = (b->side-2*b->inset)/WG_CHUNK;
    for (int i = 0; i < b->count; ++i) {
        if (b->x[i] >= chunks || b->y[i] >= chunks) return false;
        for (int j = 0; j < i; ++j)
            if (b->x[i] == b->x[j] && b->y[i] == b->y[j]) return false;
    }
    for (int i = 0; i < b->side*b->side; ++i) {
        if (b->ground[i] > WgS_Water && b->ground[i] != WgS_Ice && b->ground[i] != WgS_Portal) return false;
        if (b->ground[i] == WgS_Claimed) return false;
    }
    return true;
}

/* Histories accompany the exact takeover checkpoint that produced them.
 * The final report goes to every guest, independently of the last game frame. */
static void send_history(ENetPeer *peer, int type, const struct DmReport *r)
{
    size_t size = kfx_zlib_bound(sizeof(*r));
    uint8_t *data = malloc(size);
    if (data && kfx_zlib_compress(data,&size,r,sizeof(*r),1)) {
        if (peer) send_to(peer,type,data,size);
        else broadcast(type,data,size);
    }
    free(data);
}

static void receive_history(const uint8_t *p, size_t n, TbBool final)
{
    struct DmReport r;
    size_t size = 0;
    if (dm_report.finished || n > kfx_zlib_bound(sizeof(r)) ||
        !kfx_zlib_uncompress(&r,sizeof(r),p,n,&size) || size != sizeof(r) ||
        r.finished > (unsigned)final || r.samples > DmSamples || r.events > DmEvents ||
        ((r.samples || final) && (!r.samples || !r.rate || !r.interval))) return;
    for (unsigned i = 1; i < r.samples; ++i)
        if (r.sample[i].turn < r.sample[i-1].turn) return;
    for (unsigned i = 0; i < r.events; ++i)
        if (r.mark[i].seat >= roster->count || r.mark[i].team > DmMaxRealms ||
            r.mark[i].kind > DmDisconnect) return;
    if (final && !r.finished && !(r.eliminated & (1u << dm_room.self))) return;
    if (final && !dm_summary.samples) dm_summary = r;
    if (!final || r.finished) dm_report = r;
    if (final) SYNCLOG("Deathmatch: received match report, %u samples, %u events",r.samples,r.events);
}

/* Online seats use the existing reliable gameplay transport. Clients can
 * acknowledge their own load or surrender. Only the referee sends results. */
enum ArenaMessage { ArenaReady = 1, ArenaPlay, ArenaSurrender, ArenaReport };

static void arena_send(int user, enum ArenaMessage type, const void *payload, size_t n)
{
    if (!network_is_active() || user < 0 || user >= MAX_NET_USERS || !IsUserActive(user) ||
        n > NET_MSG_BUFFER_SIZE-2) return;
    char *ptr = begin_net_message(NETMSG_ARENA);
    *ptr++ = type;
    if (n) memcpy(ptr,payload,n);
    send_message_buffer(user,ptr+n);
}

static int arena_user(int seat)
{
    int u = get_player_primary_user(get_player(dm_player(seat)));
    return u > SERVER_ID && u < MAX_NET_USERS && user_present(u) &&
        netstate.users[u].party_key == link_dm.tickets[seat] ? u : -1;
}

void dm_online_message(int source, const char *data, size_t length)
{
    if (!dm_room.online || !dm_room.active || !length) return;
    if (!dm_room.host) {
        if (source != SERVER_ID) return;
        if (data[0] == ArenaPlay && length == 1) link_dm.go = true;
        if (data[0] == ArenaReport && length > 1)
            receive_history((const uint8_t *)data+1,length-1,true);
        return;
    }
    if (source <= SERVER_ID || source >= MAX_NET_USERS || length != 1 || dm_report.finished) return;
    const int seat = dm_seat(get_net_user_player_number(source));
    if (seat < 0 || seat >= 2 || arena_user(seat) != source) return;
    if (data[0] == ArenaReady) {
        link_dm.ready_user[seat] = source;
        roster->member[seat].progress = 100;
        if (link_dm.go) arena_send(source,ArenaPlay,NULL,0);
    } else if (data[0] == ArenaSurrender && link_dm.go) {
        dm_room.surrender |= 1u << seat;
    }
}

static void arena_result(void)
{
    size_t size = kfx_zlib_bound(sizeof(dm_report));
    uint8_t *data = malloc(size);
    /* The unused 14 columns are zero. Even a long 1v1 fits a single message. */
    if (data && kfx_zlib_compress(data,&size,&dm_report,sizeof(dm_report),1) && size <= NET_MSG_BUFFER_SIZE-2) {
        for (int i = 0; i < 2; ++i) arena_send(arena_user(i),ArenaReport,data,size);
    } else ERRORLOG("Online: could not send the match report");
    free(data);
}

static void on_host(int type, const uint8_t *p, size_t n)
{
    if (type == RequestCard && !n && roster->count) {
        link_dm.cards = true;
    } else if (type == PublicCard && n >= offsetof(struct PlayerCard,pixels)) {
        int slot = p[offsetof(struct PlayerCard,slot)];
        int seat = dm_slot(slot);
        if (seat >= 0 && seat != dm_room.self && !roster->member[seat].bot &&
            player_card_receive(&dm_cards[slot],p,n,slot))
            SYNCLOG("Deathmatch: received profile for seat %d (%d frames)",seat,dm_cards[slot].frames);
    } else if (type == Rules && n == sizeof(dm_room.rules) && !dm_room.active) {
        memcpy(&dm_room.rules,p,n); /* Read-only options page. Never used to generate a client world. */
    } else if (type == Challenge && n == sizeof(roster->session)+NETSEC_KEY_LEN && !dm_room.active) {
        memcpy(&roster->session,p,sizeof(roster->session));
        struct Reservation claim = saved_seat(0);
        if (!claim.ticket) { dm_room.failed = dm_room.full = true; return; }
        const uint64_t proof = netsec_derive(claim.ticket,p+sizeof(roster->session));
        send_to(link_dm.peer[0],Reclaim,&proof,sizeof(proof));
    } else if (type == Refused) {
        dm_room.failed = dm_room.full = true;
    } else if (type == Board && n == sizeof(struct Preview) && !dm_room.active) {
        struct Preview info;
        struct DmBoard b = {0};
        memcpy(&info,p,n);
        memcpy(&b,info.header,sizeof(info.header));
        if (!dm_valid_board(&b)) { dm_room.failed = true; return; }
        for (int y = 0; y < b.side; ++y)
            for (int x = 0; x < b.side; ++x)
                b.ground[y*b.side+x] = info.tiles[y*40/b.side*40+x*40/b.side];
        if (!dm_valid_board(&b)) { dm_room.failed = true; return; }
        memcpy(link_dm.previous_header,info.header,sizeof(info.header));
        link_dm.map_id = info.checksum;
        dm_room.detailed = false;
        memset(&dm_room.map_meta,0,sizeof(dm_room.map_meta));
        dm_room.map_group = DmCommunityMaps; /* Earlier hosts have no source tag. */
        dm_room.board = b;
    } else if (type == MapGroup && !dm_room.active && n == 1 && *p < DmFavorites) {
        dm_room.map_group = *p;
    } else if (type == MapMetadata && !dm_room.active && n == sizeof(dm_room.map_meta)) {
        struct DmMapMetadata meta;
        memcpy(&meta,p,sizeof(meta));
        if (dm_valid_metadata(&meta)) dm_room.map_meta = meta;
    } else if (type == BoardDetail && !dm_room.active && dm_room.board.side) {
        struct DmBoard b = dm_room.board;
        size_t size = 0;
        if (n <= kfx_zlib_bound(sizeof(b.ground)) &&
            kfx_zlib_uncompress(b.ground,sizeof(b.ground),p,n,&size) &&
            size == sizeof(b.ground) && matches_preview(&b)) {
            dm_room.board = b;
            dm_room.detailed = true;
        }
    } else if (type == Terrain && dm_room.loading && dm_room.download >= 0 && dm_room.download < 100) {
        const size_t remain = sizeof(dm_room.board)-link_dm.received;
        if (!n || n > remain) { dm_room.failed = true; return; }
        memcpy((uint8_t *)&dm_room.board+link_dm.received,p,n);
        link_dm.received += n;
        dm_room.download = link_dm.received*100/sizeof(dm_room.board);
        if (dm_room.download == 100) {
            if (!matches_preview(&dm_room.board)) { dm_room.failed = true; return; }
            cached_map(true);
            keep_received_map();
            SYNCLOG("Deathmatch: downloaded and verified %d arena bytes",link_dm.received);
        }
    } else if (dm_room.active && (type == Results || (type == History && link_dm.standby == dm_room.self))) {
        receive_history(p,n,type == Results);
    } else if (type == Backup && dm_room.active) {
        receive_backup(p,n);
    } else if (type == Deputy && n == 1 && p[0] < roster->count) {
        link_dm.standby = p[0];
    } else if ((type == Snapshot && n == 1+sizeof(*roster)) ||
               (type == Resume && n == sizeof(*roster) && !dm_room.active)) {
        struct DmRoster r;
        int self = -1;
        memcpy(&r,p+(type==Snapshot),sizeof(r));
        if (type == Resume) {
            if (!r.starting) return;
            roster->session = r.session;
            struct Reservation claim = saved_seat(0);
            if (!claim.ticket || claim.seat >= r.count || claim.seat == r.owner) {
                dm_room.failed = dm_room.full = true;
                return;
            }
            self = claim.seat;
            link_dm.mine = claim.ticket;
        } else self = p[0];
        if (r.count < 1 || r.count > dm_room.board.count || self < 0 || self >= r.count || r.owner >= r.count ||
            self == r.owner || r.style >= DmS_Count || r.map[sizeof(r.map)-1] || r.member[self].bot ||
            r.member[0].bot || r.member[0].slot != 0 || r.starting > 1 || r.map_type > DmMapSeed) return;
        for (int i = 0; i < r.count; ++i) {
            struct DmMember *m = &r.member[i];
            if (m->bot > 1 || m->ready > 1 || m->name[sizeof(m->name)-1] ||
                (!m->bot && !safe_text(m->name,sizeof(m->name))) || !m->team || m->team > DmMaxRealms ||
                m->slot >= DmMaxRealms || m->colour >= DmFamilies || m->faction > WgrF_Undead || (r.starting && !m->spot) ||
                m->spot > dm_room.board.count || m->order > DmMaxRealms || m->progress > 100) return;
            for (int j = 0; j < i; ++j) {
                const struct DmMember *prev = &r.member[j];
                if (prev->slot == m->slot || (m->spot && prev->spot == m->spot)) return;
            }
        }
        if (dm_room.active) {
            if (r.count != roster->count) return;
            for (int i = 0; i < r.count; ++i)
                roster->member[i].progress = max(roster->member[i].progress,r.member[i].progress);
        } else {
            dm_room.self = self;
            *roster = r;
            for (int slot = 0; slot < DmMaxRealms; ++slot) {
                int seat = dm_slot(slot);
                if (seat < 0 || roster->member[seat].bot || seat == self) dm_cards[slot].version = 0;
            }
            if (type == Resume) {
                SYNCLOG("Deathmatch: reclaiming slot %d",self);
                dm_room.rejoining = true;
                roster->member[self].progress = 0;
                freeze_layout();
            }
        }
    } else if (type == Talk && n == sizeof(struct DmMessage)) {
        struct DmMessage msg;
        memcpy(&msg,p,n);
        remember(&msg);
    } else if (type == Launch && !dm_room.active && roster->starting && n == sizeof(uint64_t)) {
        memcpy(&link_dm.mine,p,n);
        saved_seat(link_dm.mine);
        freeze_layout();
    } else if (type == Progress && dm_room.active && n == 2 && !link_dm.joined) {
        link_dm.port = p[0]+p[1]*256u;
    } else if (type == Play && link_dm.joined) link_dm.go = true;
    else if (type == Abort) {
        WARNLOG("Deathmatch: host cancelled loading");
        dm_room.failed = true;
    }
}

void dm_poll(void)
{
    if (!link_dm.net) return;
    if (!dm_room.active || (dm_room.host && !network_is_active())) dm_advertise();
    ENetEvent e;
    for (int budget = 128; budget > 0 && enet_host_service(link_dm.net,&e,0) > 0; --budget) {
        if (e.type == ENET_EVENT_TYPE_CONNECT) {
            enet_peer_timeout(e.peer,ENET_PEER_TIMEOUT_LIMIT,ENET_PEER_TIMEOUT_MINIMUM,PEER_TIMEOUT_MS);
            if (!dm_room.host) {
                SYNCLOG("Deathmatch: lobby connected, requesting seat");
                send_to(e.peer,Hello,link_dm.name,sizeof(link_dm.name));
            }
            else if (e.data != DM_PROTOCOL) enet_peer_disconnect(e.peer,0);
            else {
                e.peer->data = NULL;
                link_dm.challenge[e.peer->incomingPeerID] = false;
            }
        } else if (e.type == ENET_EVENT_TYPE_RECEIVE) {
            if (e.packet->dataLength) {
                uint8_t *data = e.packet->data;
                if (dm_room.host) on_request(e.peer,data[0],data+1,e.packet->dataLength-1);
                else on_host(data[0],data+1,e.packet->dataLength-1);
            }
            TbBool downloading = !dm_room.host && dm_room.download >= 0 && dm_room.download < 100 && dm_room.loading;
            enet_packet_destroy(e.packet);
            if (downloading) break; /* draw each batch of arena data during load */
        } else if (e.type == ENET_EVENT_TYPE_DISCONNECT || e.type == ENET_EVENT_TYPE_DISCONNECT_TIMEOUT) {
            if (!dm_room.host) {
                SYNCLOG("Deathmatch: lobby connection closed (playing %d, rejoin %d)",link_dm.go,dm_room.rejoining);
                if (!link_dm.go) dm_room.failed = true;
            }
            else for (int i = 0; i < roster->count; ++i)
                if (link_dm.peer[i] == e.peer) {
                    if (dm_room.active) {
                        link_dm.peer[i] = NULL;
                        if (!link_dm.go) dm_room.failed = true;
                    }
                    else remove_member(i);
                    break;
                }
        }
    }
    dm_publish_card();
    if ((!roster->count && SDL_GetTicks()-link_dm.since > 10000) ||
        (dm_room.loading && SDL_GetTicks()-link_dm.since > 110000)) {
        if (!dm_room.failed) WARNLOG("Deathmatch: timeout waiting for %s",roster->count ? "loading barrier" :
            (link_dm.peer[0] && link_dm.peer[0]->state == ENET_PEER_STATE_CONNECTED ? "lobby roster" : "UDP connection to lobby"));
        dm_room.failed = true;
    }
    enet_host_flush(link_dm.net);
}

TbBool dm_join_pending(void)
{
    return dm_room.loading && !dm_room.host && !link_dm.joined;
}

void dm_join_game(void)
{
    if (dm_room.download == 0) world_loading_frame();
    dm_poll();
    if (dm_room.failed) {
        world_loading_stop("Deathmatch cancelled");
        return;
    }
    if (dm_room.download >= 0 && dm_room.download < 100) {
        world_loading_frame();
        return;
    }
    if (!link_dm.port) return;
    link_dm.joined = true;
    char address[80];
    snprintf(address,sizeof(address),"%s:%u",link_dm.address,link_dm.port);
    world_menu_dm_join(address,link_dm.mine);
}

void dm_load_progress(int pct)
{
    if (!dm_room.loading || (dm_room.online && dm_room.host)) return;
    struct DmMember *me = &roster->member[dm_room.self];
    if (pct <= me->progress) return;
    me->progress = pct;
    if (dm_room.host) {
        for (int i = 1; i < roster->count; ++i)
            if (roster->member[i].bot) roster->member[i].progress = pct;
        sync_roster();
    } else send_to(link_dm.peer[0],Progress,&me->progress,1);
    if (link_dm.net) enet_host_flush(link_dm.net);
}

/* Only the designated successor receives the server checkpoint. This is the
 * standard portable game/world resync, with no scripts or global login secrets.
 * Keep one complete snapshot and at most one unacknowledged update in flight. */
static void receive_backup(const uint8_t *data, size_t size)
{
    if (link_dm.standby != dm_room.self || size <= sizeof(link_dm.tickets) || size > 32*1024*1024) return;
    size_t len = size-sizeof(link_dm.tickets);
    uint8_t *next = malloc(len);
    if (!next) return;
    memcpy(next,data+sizeof(link_dm.tickets),len);
    memcpy(link_dm.tickets,data,sizeof(link_dm.tickets));
    free(link_dm.checkpoint);
    link_dm.checkpoint = next;
    link_dm.checkpoint_len = len;
    send_to(link_dm.peer[0],Stored,NULL,0);
}

static void send_backup(void)
{
    int next = -1;
    for (int i = 0; i < roster->count; ++i)
        if (link_dm.peer[i] && get_player_primary_user(get_player(dm_player(i))) >= 0) {
            if (next < 0) next = i;
            if (i == link_dm.standby) { next = i; break; }
        }
    if (link_dm.standby != next) {
        discard_job();
        link_dm.standby = next;
        link_dm.checkpoint_len = link_dm.checkpoint_at = 0;
        if (next >= 0) {
            uint8_t seat = next;
            broadcast(Deputy,&seat,1);
        }
    }
    if (next < 0 || link_dm.checkpoint_len ||
        (link_dm.checkpoint_at && SDL_GetTicks()-link_dm.checkpoint_at < 5000)) return;
    if (!checkpoint_job.thread) {
        checkpoint_job.raw = build_resync_game_data(&checkpoint_job.len);
        if (!checkpoint_job.raw) return;
        checkpoint_job.generation = netstate.gameplay_generation;
        checkpoint_job.history = dm_report;
        SDL_SetAtomicInt(&checkpoint_job.done,0);
        checkpoint_job.thread = SDL_CreateThread(pack_checkpoint,"dm-checkpoint",NULL);
        if (checkpoint_job.thread) return;
        pack_checkpoint(NULL);
    } else {
        if (!SDL_GetAtomicInt(&checkpoint_job.done)) return;
        SDL_WaitThread(checkpoint_job.thread,NULL);
        checkpoint_job.thread = NULL;
    }
    char *msg = checkpoint_job.packed;
    size_t packed = checkpoint_job.bytes;
    if (!msg) return;
    size_t bytes = sizeof(link_dm.tickets)+packed;
    uint8_t *buf = malloc(bytes);
    if (buf) {
        memcpy(buf,link_dm.tickets,sizeof(link_dm.tickets));
        memcpy(buf+sizeof(link_dm.tickets),msg,packed);
        send_to(link_dm.peer[next],Backup,buf,bytes);
        send_history(link_dm.peer[next],History,&checkpoint_job.history);
        free(buf);
        link_dm.checkpoint_len = bytes;
        if (link_dm.go) link_dm.checkpoint_at = SDL_GetTicks();
        SYNCLOG("Deathmatch: checkpoint %lu bytes for seat %d",(unsigned long)bytes,next);
    }
    free(msg);
}

TbBool dm_leave_match(void)
{
    if (!dm_room.active || dm_room.loading || !link_dm.go) return false;
    if (dm_summary.samples || dm_room.leaving) return true;
    dm_room.leaving = true;
    if (dm_room.host) dm_room.surrender |= 1u << dm_room.self;
    else if (dm_room.online) arena_send(SERVER_ID,ArenaSurrender,NULL,0);
    else send_to(link_dm.peer[0],Forfeit,NULL,0);
    return true;
}

void dm_publish_report(unsigned newly)
{
    if (dm_room.online) {
        if (dm_room.host && dm_report.finished) arena_result();
        return;
    }
    if (!dm_summary.samples && (dm_report.finished || (newly & (1u << dm_room.self))))
        dm_summary = dm_report;
    if (!dm_report.finished) {
        for (int i = 0; i < roster->count; ++i)
            if ((newly & (1u << i)) && link_dm.peer[i])
                send_history(link_dm.peer[i],Results,&dm_report);
    } else if (link_dm.net) {
        send_history(NULL,Results,&dm_report);
        enet_host_flush(link_dm.net);
    }
}

void dm_game_tick(void)
{
    if (dm_room.online) {
        if (!dm_room.host || !link_dm.go || dm_report.finished) return;
        const uint64_t now = SDL_GetTicks();
        for (int i = 0; i < 2; ++i) {
            if (arena_user(i) >= 0) link_dm.away[i] = 0;
            else if (!link_dm.away[i]) link_dm.away[i] = now;
            else if (now - link_dm.away[i] >= 60000) {
                /* A simultaneous outage is a no contest, never two losses. */
                if (arena_user(1-i) < 0) {
                    dm_room.failed = true;
                    exit_keeper = true;
                } else {
                    dm_room.timed_out |= 1u << i;
                    dm_room.surrender |= 1u << i;
                }
            }
        }
        return;
    }
    dm_poll();
    if (!dm_room.host || !link_dm.go || !link_dm.net) return;
    if (!dm_report.finished) send_backup();
}

/* Only the gameplay transport shuts down. Keep the independent lobby peers,
 * rules, board and slots. Never reuse a launch ticket or a loading barrier. */
void dm_return_to_lobby(void)
{
    player_card_changed();
    discard_job();
    free(link_dm.checkpoint);
    link_dm.checkpoint = NULL;
    link_dm.checkpoint_len = link_dm.checkpoint_at = 0;
    link_dm.standby = -1;
    link_dm.release = link_dm.port = link_dm.mine = 0;
    memset(link_dm.tickets,0,sizeof(link_dm.tickets));
    link_dm.joined = link_dm.go = false;
    dm_room.active = dm_room.loading = dm_room.rejoining = false;
    dm_room.humans = 0;
    dm_room.download = -1;
    if (dm_room.host && dm_room.self) {
        /* A promoted host owns seat zero in the next game. Keep each
         * participant's settings with them, including the chosen Heart. */
        int i = dm_room.self;
        struct DmMember tmp = roster->member[0];
        roster->member[0] = roster->member[i];
        roster->member[i] = tmp;
        int slot = roster->member[0].slot;
        memcpy(&dm_cards[slot],&dm_cards[0],sizeof(dm_cards[0]));
        dm_cards[slot].slot = slot;
        card_allowed[slot] = card_allowed[0];
        card_allowed[0] = 0;
        roster->member[i].slot = slot;
        roster->member[0].slot = 0;
        link_dm.peer[i] = link_dm.peer[0];
        link_dm.peer[0] = NULL;
        roster->owner = dm_room.self = 0;
    }
    for (int i = 0; i < roster->count; ++i) {
        if (link_dm.peer[i]) link_dm.peer[i]->data = NULL;
        struct DmMember *m = &roster->member[i];
        if (!m->order) m->spot = 0; /* automatically assigned for this round only */
        m->progress = 0;
        m->ready = m->bot;
    }
    if (dm_room.host) {
        roster->starting = false;
        link_dm.batching = true;
        for (int i = roster->count-1; i > 0; --i)
            if (!roster->member[i].bot && !link_dm.peer[i]) remove_member(i);
        link_dm.batching = false;
        dm_changed(false);
    } else {
        /* If the guest finishes first the host will push its reset snapshot
         * on return. Otherwise explicitly request the latest lobby state. */
        send_to(link_dm.peer[0],Returned,NULL,0);
    }
    if (link_dm.net) enet_host_flush(link_dm.net);
    SYNCLOG("Deathmatch: returned to lobby, seat %d, %d realms",dm_room.self,roster->count);
}

/* The match tag survives the frontend round trip. Only follow a newer
 * generation of this exact match. Normal joins and Back cancel the search. */
static uint32_t follow_id;
static uint64_t follow_until;
static int follow_epoch;

TbBool dm_follow_world(const char *title)
{
    if (!title) { follow_until = 0; return false; }
    if (SDL_GetTicks() >= follow_until || !dm_world_title(title)) return false;
    unsigned id = 0, epoch = 0;
    if (sscanf(title,"DM-%8x%2x",&id,&epoch) != 2 || id != follow_id || epoch <= (unsigned)follow_epoch)
        return false;
    follow_until = 0;
    return true;
}

TbBool dm_take_over(void)
{
    if (dm_room.online || !dm_room.active || !link_dm.go || dm_room.host) return false;
    dm_poll();
    if (link_dm.standby != dm_room.self || !link_dm.checkpoint) {
        follow_id = roster->session;
        follow_epoch = roster->epoch;
        follow_until = SDL_GetTicks()+45000;
        return false;
    }
    int player = dm_player(dm_room.self);
    close_lobby();
    dm_room.host = true;
    roster->owner = dm_room.self;
    ++roster->epoch;
    if (!network_dm_promote(player,(const char *)link_dm.checkpoint,link_dm.checkpoint_len) ||
        !listen_lobby() || !network_open_running_game()) {
        WARNLOG("Deathmatch: could not resume the server checkpoint");
        quit_game = 1;
        return true;
    }
    free(link_dm.checkpoint);
    link_dm.checkpoint = NULL;
    link_dm.checkpoint_len = link_dm.checkpoint_at = 0;
    link_dm.standby = -1;
    link_dm.port = enet_get_bound_port();
    LbNetwork_SetPeerTimeout(PEER_TIMEOUT_MS);
    dm_advertise();
    SYNCLOG("Deathmatch: resumed match at turn %lu as player %d",(unsigned long)game.play_gameturn,player);
    return true;
}

/* Allow bootstrap and packet service while holding the simulation at the first complete world.
 * A client reports 100 only after applying its own seated keyframe. */
static void arena_loading(void)
{
    const uint64_t now = SDL_GetTicks();
    if (now - link_dm.since > 175000) dm_room.failed = true;
    if (dm_room.host) {
        if (!link_dm.port) {
            if (!network_is_active()) {
                if (!network_open_running_game()) { dm_room.failed = true; return; }
                network_host_become_observer();
            }
            link_dm.port = enet_get_bound_port();
        }
        for (int i = 0; i < 2; ++i) {
            const int user = arena_user(i);
            if (user < 0 || link_dm.ready_user[i] != user) {
                link_dm.ready_user[i] = -1;
                roster->member[i].progress = 0;
                return;
            }
        }
        link_dm.go = true;
        for (int i = 0; i < 2; ++i) {
            int u = arena_user(i);
            arena_send(u,ArenaPlay,NULL,0);
            if (player_has_heart(dm_player(i))) set_user_instance(u,PI_HeartZoom,true);
        }
    } else if (netstate_client_has_world() && my_player_number == dm_player(dm_room.self) &&
        (dm_room.rejoining || player_has_heart(my_player_number)) && now >= link_dm.ready_at) {
        link_dm.ready_at = now+1000;
        dm_load_progress(100);
        arena_send(SERVER_ID,ArenaReady,NULL,0);
    }
}

TbBool dm_loading_turn(void)
{
    if (!dm_room.loading) {
        if (dm_room.active && dm_room.host && link_dm.go) dm_game_tick();
        return false;
    }
    dm_poll();
    if (dm_room.online) {
        if (dm_room.host && game.play_gameturn < 2) return false;
        arena_loading();
    } else if (dm_room.host) {
        if (game.play_gameturn < 2) return false;
        if (!link_dm.port && dm_room.humans != 1) {
            if (!network_open_running_game()) dm_room.failed = true;
            else {
                link_dm.port = enet_get_bound_port();
                uint8_t port[2] = {link_dm.port&255,link_dm.port>>8};
                broadcast(Progress,port,sizeof(port));
            }
        }
        dm_load_progress(100);
        TbBool all = true;
        for (int i = 1; i < roster->count; ++i)
            if (!roster->member[i].bot && (roster->member[i].progress < 100 ||
                get_player_primary_user(get_player(dm_player(i))) < 0)) all = false;
        if (all && dm_room.humans != 1) {
            send_backup();
            all = link_dm.checkpoint_at != 0;
        }
        /* Only remote peers need a grace period to receive the checkpoint. */
        if (all && !link_dm.release) link_dm.release = SDL_GetTicks() + (dm_room.humans == 1 ? 0 : 450);
        if (all && SDL_GetTicks() >= link_dm.release && !link_dm.go) {
            link_dm.go = true;
            broadcast(Play,NULL,0);
            if (link_dm.net) enet_host_flush(link_dm.net);
            for (int u = 0; u < MAX_NET_USERS; ++u)
                if (user_present(u) && player_has_heart(get_net_user_player_number(u)))
                    set_user_instance(u,PI_HeartZoom,true);
        }
    } else if (netstate_client_has_world() && my_player_number == dm_player(dm_room.self) &&
        (dm_room.rejoining || player_has_heart(my_player_number))) {
        dm_load_progress(100);
        if (dm_room.rejoining) link_dm.go = true;
    }
    if (dm_room.failed) {
        if (dm_room.host) broadcast(Abort,NULL,0);
        if (link_dm.net) enet_host_flush(link_dm.net);
        quit_game = true;
    }
    if (!link_dm.go && !dm_room.failed) return true;
    dm_room.loading = false;
    if (network_is_active()) LbNetwork_SetPeerTimeout(PEER_TIMEOUT_MS);
    SYNCLOG("Deathmatch: loading barrier %s, %d realms, local player %d at turn %lu",
        dm_room.failed ? "cancelled" : "released",roster->count,(int)my_player_number,(unsigned long)game.play_gameturn);
    return false;
}
