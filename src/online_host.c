/** @file online_host.c
 * The private per-process mailbox is created by online/host/host.py.
 * The only inputs are the assigned roster and port. The only outputs
 * are lifecycle events and observations from the dedicated simulation.
 */
#include "pre_inc.h"
#include "online_client.h"
#include "bflib_enet.h"
#include "dm_lobby.h"
#include "dm_report.h"
#include "dungeon_data.h"
#include "game_legacy.h"
#include "keeperfx.hpp"
#include "net_game.h"
#include "net_main.h"
#include "net_state.h"
#include "net_spectator.h"
#include "player_data.h"
#include "player_utils.h"
#include "world_daynight.h"
#include "world_progress.h"
#include "world_stream.h"
#include <SDL3/SDL.h>
#include <json-dom.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "post_inc.h"

enum { OnlineSeats = MAX_NET_USERS-1, HostMessageMax = 49152 };
struct HostMember {
    uint64_t ticket, owner;
    char name[20], id[9];
};
static struct {
    const char *dir;
    struct HostMember seats[OnlineSeats];
    struct OnlineMatch assignment;
    int count, port;
    uint64_t next, done;
    unsigned serial;
    TbBool arena, ready, started;
} server;

const char *online_build(void)
{
    /* Change the prefix on a breaking league protocol change. */
    return "ek1-" ENDLESS_RELEASE;
}

uint64_t online_read_hex(const char *s)
{
    if (!s || strlen(s) != 16 || strspn(s,"0123456789abcdef") != 16) return 0;
    return strtoull(s,NULL,16);
}

static TbBool read_message(const char *name, VALUE *msg)
{
    char path[1024], data[HostMessageMax];
    if (snprintf(path,sizeof(path),"%s/%s",server.dir,name) >= (int)sizeof(path)) return false;
    SDL_IOStream *file = SDL_IOFromFile(path,"rb");
    if (!file) return false;
    const size_t len = SDL_ReadIO(file,data,sizeof(data));
    SDL_CloseIO(file);
    return len && len < sizeof(data) && !json_dom_parse(data,len,NULL,0,msg,NULL);
}

static TbBool publish(const char *name, const char *data)
{
    char path[1024], tmp[1024];
    if (snprintf(path,sizeof(path),"%s/%s",server.dir,name) >= (int)sizeof(path) ||
        snprintf(tmp,sizeof(tmp),"%s.tmp",path) >= (int)sizeof(tmp)) return false;
    return SDL_SaveFile(tmp,data,strlen(data)) && SDL_RenamePath(tmp,path);
}

static TbBool roster(const VALUE *list)
{
    if (value_type(list) != VALUE_ARRAY || value_array_size(list) > OnlineSeats) return false;
    const int n = (int)value_array_size(list);
    if (server.arena && n != 2) return false;
    struct HostMember seats[OnlineSeats] = {0};
    for (int i = 0; i < n; ++i) {
        const VALUE *seat = value_array_get(list,i);
        const char *name = value_string(value_dict_get(seat,"name"));
        if (!name || !name[0] || strlen(name) >= sizeof(seats[i].name)) return false;
        SDL_strlcpy(seats[i].name,name,sizeof(seats[i].name));
        if (!server.arena) {
            const char *id = value_string(value_dict_get(seat,"player"));
            if (!id || strlen(id) != 8 || strspn(id,"0123456789ABCDEF") != 8) return false;
            SDL_strlcpy(seats[i].id,id,sizeof(seats[i].id));
        }
        seats[i].ticket = online_read_hex(value_string(value_dict_get(seat,"ticket")));
        seats[i].owner = server.arena ? seats[i].ticket : online_read_hex(value_string(value_dict_get(seat,"seatkey")));
        if (!seats[i].ticket || !seats[i].owner) return false;
        for (int j = 0; j < i; ++j) {
            if (seats[j].ticket == seats[i].ticket || seats[j].owner == seats[i].owner) return false;
        }
    }
    memcpy(server.seats,seats,sizeof(seats));
    server.count = n;
    return true;
}

TbBool online_host_init(void)
{
    if (!netstate_dedicated()) return true;
    const char *path = getenv("EK_ONLINE_HOST_DIR");
    if (!path || !path[0]) return true;
    server.dir = path;
    VALUE msg = {0};
    TbBool ok = read_message("assignment.json",&msg);
    const char *kind = value_string(value_dict_get(&msg,"kind"));
    if (ok && kind) {
        server.port = value_int32(value_dict_get(&msg,"port"));
        server.arena = !strcmp(kind,"arena");
        ok = server.port > 0 && server.port <= 65535 && (server.arena || !strcmp(kind,"world"));
        if (ok && server.arena) {
            struct OnlineMatch *m = &server.assignment;
            m->seed = value_uint32(value_dict_get(&msg,"seed"));
            m->session = online_read_hex(value_string(value_dict_get(&msg,"session")));
            ok = m->session && m->seed && m->seed <= 99999999 && roster(value_dict_get(&msg,"seats"));
            for (int i = 0; i < 2; ++i) {
                m->ticket[i] = server.seats[i].ticket;
                SDL_strlcpy(m->name[i],server.seats[i].name,sizeof(m->name[i]));
            }
        }
    } else ok = false;
    value_fini(&msg);
    if (!ok) ERRORLOG("Online: refused an invalid host assignment");
    return ok;
}

TbBool online_host_enabled(void) { return server.dir != NULL; }

TbBool online_host_start(void)
{
    if (!server.arena) return true;
    return dm_online_open(&server.assignment,true);
}

TbBool online_host_login(int source, struct NetUser *user)
{
    if (!server.dir || source == SERVER_ID) return true;
    if (!server.ready || !user->party_key || !network_user_is_spectator(source)) return false;
    for (int i = 0; i < server.count; ++i) {
        const struct HostMember *seat = &server.seats[i];
        if (seat->ticket != user->party_key) continue;
        for (int u = SERVER_ID+1; u < MAX_NET_CONNECTIONS; ++u) {
            if (u == source || !IsUserActive(u)) continue;
            if (netstate.users[u].party_key != seat->ticket && netstate.users[u].reconnect_token != seat->owner) continue;
            /* A crashed world client can reclaim the same seat through the
             * existing stalled-user path. Never create two seats for it. */
            if (server.arena || u >= MAX_NET_USERS || !network_seat_stalled(u)) return false;
        }
        /* This trusted world owns a different stable seat key per account.
         * A nickname, another device's settings and a party cannot claim it. */
        user->reconnect_token = seat->owner;
        SDL_strlcpy(user->name,seat->name,sizeof(user->name));
        return true;
    }
    return false;
}

TbBool online_host_card(int user, struct PlayerCard *out)
{
    if (!server.dir || server.arena || user <= SERVER_ID || user >= MAX_NET_USERS || !user_present(user)) return false;
    for (int i = 0; i < server.count; ++i) {
        const struct HostMember *seat = &server.seats[i];
        if (netstate.users[user].party_key != seat->ticket ||
            netstate.users[user].reconnect_token != seat->owner) continue;
        char path[1024];
        if (snprintf(path,sizeof(path),"%s/card-%s.json",server.dir,seat->id) >= (int)sizeof(path)) return false;
        SDL_PathInfo info;
        if (!SDL_GetPathInfo(path,&info) || info.type != SDL_PATHTYPE_FILE || info.size > 98304) return false;
        size_t len = 0;
        char *data = SDL_LoadFile(path,&len);
        TbBool ok = data && len <= 98304 && online_public_card(data,len,seat->id,out);
        SDL_free(data);
        return ok;
    }
    return false;
}

static TbBool world_sample(void)
{
    VALUE msg = {0};
    if (read_message("roster.json",&msg) && !roster(value_dict_get(&msg,"seats"))) {
        value_fini(&msg);
        return false;
    }
    value_fini(&msg);
    if (!world_endless_active() || dm_room.active || !world_career_id() || !game_cheats_locked()) return false;
    char data[HostMessageMax];
    int available = min(OnlineSeats,network_free_world_seats());
    int off = snprintf(data,sizeof(data),"{\"serial\":%u,\"free\":%d,\"accepted\":[",++server.serial,available);
    for (int i = 0; i < server.count; ++i)
        off += snprintf(data+off,sizeof(data)-off,"%s\"%016llx\"",i ? "," : "",(unsigned long long)server.seats[i].ticket);
    off += snprintf(data+off,sizeof(data)-off,"],\"samples\":[");
    int found = 0;
    for (int u = SERVER_ID+1; u < MAX_NET_USERS; ++u) {
        if (!user_present(u)) continue;
        /* ENet keeps the seat open for reconnects far longer than one
         * accounting interval. Stop crediting a silent peer right away. */
        const int quiet = enet_user_ms_since_receive(u);
        if (quiet < 0 || quiet >= 3000) continue;
        const PlayerNumber p = get_net_user_player_number(u);
        if (p < 0 || p >= PLAYERS_MAX || !player_exists(get_player(p)) || !world_player_is_human(p) ||
            player_is_placeholder(get_player(p)) || get_player_primary_user(get_player(p)) != u) continue;
        const uint64_t ticket = netstate.users[u].party_key;
        int i = 0;
        while (i < server.count && server.seats[i].ticket != ticket) ++i;
        if (i == server.count || server.seats[i].owner != netstate.users[u].reconnect_token) continue;
        const struct WorldPlayerStats *s = world_player_stats(p);
        const struct Dungeon *d = get_dungeon(p);
        if (dungeon_invalid(d) || !s || !s->play_turns) continue;
        if (off < 0 || off >= (int)sizeof(data)-512 || found >= OnlineSeats) return false;
        off += snprintf(data+off,sizeof(data)-off,
            "%s{\"ticket\":\"%016llx\",\"world\":\"%016llx\",\"seat\":%d,\"played\":%u,\"day\":%u,"
            "\"keepers\":%u,\"heroes\":%u,\"creatures\":%u,\"gold\":%u}",
            found++ ? "," : "",(unsigned long long)ticket,(unsigned long long)world_career_id(),p,
            (unsigned)(s->play_turns/max(1,turns_per_second)),(unsigned)max(0L,world_seat_day(p)),
            (unsigned)s->hearts,(unsigned)s->heroes_killed,(unsigned)s->creatures_killed,(unsigned)d->lvstats.gold_mined);
    }
    SDL_strlcat(data,"]}",sizeof(data));
    return publish("world.json",data);
}

static TbBool arena_sample(uint64_t now)
{
    if (!dm_room.online || !dm_room.host || dm_room.humans != 3 || dm_room.roster.count != 2 ||
        !dm_match_active() || !game_cheats_locked() || dm_room.failed) return false;
    if (dm_room.loading) return true;
    if (!server.started) {
        if (!publish("start.json","{}")) return false;
        server.started = true;
        SYNCLOG("Online: both assigned players started");
    }
    if (!dm_report.finished || server.done) return true;
    const unsigned out = dm_report.eliminated & 3;
    const int winner = out == 1 ? 1 : out == 2 ? 0 : -1;
    int drops[2] = {0};
    for (unsigned i = 0; i < dm_report.events; ++i) {
        const struct DmMark *mark = &dm_report.mark[i];
        if (mark->kind == DmDisconnect && mark->seat < 2) ++drops[mark->seat];
    }
    const char *reason = winner < 0 ? "draw" : (dm_room.timed_out & out) ? "disconnect" :
        (dm_room.surrender & out) ? "forfeit" : "defeat";
    char data[192];
    snprintf(data,sizeof(data),"{\"winner\":%d,\"reason\":\"%s\",\"drop0\":%d,\"drop1\":%d}",
        winner,reason,drops[0],drops[1]);
    if (!publish("result.json",data)) return false;
    server.done = now;
    SYNCLOG("Online: referee finished (%s, winner %d)",reason,winner);
    return true;
}

void online_host_tick(void)
{
    if (!server.dir || !network_is_active() || game.play_gameturn < 2 || quit_game || exit_keeper) return;
    const uint64_t now = SDL_GetTicks();
    if (now < server.next) return;
    server.next = now + 1000;
    if (!server.ready) {
        char msg[96];
        snprintf(msg,sizeof(msg),"{\"build\":\"%s\",\"port\":%u}",online_build(),(unsigned)enet_get_bound_port());
        server.ready = enet_get_bound_port() == server.port && publish("ready.json",msg);
        if (server.ready) SYNCLOG("Online: dedicated %s ready",server.arena ? "arena" : "world");
    }
    if (!server.ready || !(server.arena ? arena_sample(now) : world_sample()) ||
        (server.arena && !publish("alive.json","{}"))) {
        ERRORLOG("Online: host state unavailable, stopping the dedicated game");
        exit_keeper = true;
    }
    if (server.done && now >= server.done+8000) exit_keeper = true;
}
