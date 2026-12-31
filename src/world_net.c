/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_net.c
 *     Endless worlds: the world list (servers) and the menu chat.
 * @par Purpose:
 *     The protocol: one WebSocket per client, JSON text
 *     frames. This file has the three ends of it:
 *     - the client (libcurl's WebSocket): a player in the World List menu, or a game server registering;
 *     - the hub (a small WebSocket server over ENet's sockets), which a dedicated server runs;
 *     - the ping, measured by each player's game on each server's own game port (UDP).
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_text.h"

#include <SDL3/SDL.h>
#ifndef _WIN32
#include <sys/select.h>
#endif
#include <curl/curl.h>
#include <curl/websockets.h>
#include <json-dom.h>
#include <enet6/enet.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <stdarg.h>

#include "world_net.h"
#include "online_client.h"
#include "dm_lobby.h"
#include "bflib_basics.h"
#include "bflib_enet.h"
#include "bflib_netsession.h"
#include "ver_defs.h"
#include "net_portforward.h"
#include "net_diag.h"
#include "net_secure.h"
#include "config.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif
/******************************************************************************/
/* A public display hint, never a credential or authorization. Older hubs
 * preserve the build label. Older clients ignore the extended UDP replies. */
const char *wnet_listed_owner(void)
{
    const char *id = getenv("KFX_WORLD_OWNER");
    if (!id) id = social.id[0] ? social.id : online.me.id;
    return strlen(id) == 8 && strspn(id,"0123456789ABCDEF") == 8 ? id : "";
}

static void read_owner(char id[9], const unsigned char *bytes)
{
    memcpy(id,bytes,8);
    id[8] = 0;
    if (strspn(id,"0123456789ABCDEF") != 8) id[0] = 0;
}

char world_list_server[WNET_URL_MAX] = WNET_PUBLIC_HUB;
TbBool world_list_server_from_cmdline = false;
/* the World List's Server box (settings.toml [network] world_list_server; "" = world_list_server) */
static char menu_hub_url[WNET_URL_MAX] = "";
static const char *menu_url(void) { return (menu_hub_url[0] != '\0') ? menu_hub_url : world_list_server; }
void wnet_menu_set_hub(const char *url) { snprintf(menu_hub_url, sizeof(menu_hub_url), "%s", (url != NULL) ? url : ""); }
const char *wnet_menu_hub_setting(void) { return menu_hub_url; }
const char *wnet_menu_hub(void) { return menu_url(); }
char wnet_title[WNET_TITLE_MAX] = "";
int wnet_hub_port_wanted = WNET_HUB_PORT;
TbBool wnet_hub_off = false;

#define WS_MSG_MAX        262144
#define WS_CONNECT_MS     5000
#define WS_RETRY_MS       5000
#define WS_PING_MS        30000
#define SERVER_UPDATE_MS  50000  /* a Worker drops a server it hasn't heard from in 120 s */
#define PING_EVERY_MS     2000
#define PING_MAGIC        "KFXWPING"
#define PONG_MAGIC        "KFXWPONG"
/* the World List looking for worlds on its own network (2026-11-08): a broadcast to the usual game port, answered
   by each endless world's server on it with its title (a phone's list can't reach a hub at 127.0.0.1) */
#define FIND_MAGIC        "KFXWFIND"
#define FOUND_MAGIC       "KFXWFOUN"
#define WNET_FLAG_LOCKED  0x01   /* an answer's flags: joining needs a password (2026-12-12) */
#define LAN_GAME_PORT     5556
#define LAN_GAME_PORTS    4    /* worlds are looked for on this port and the next ones (a game beside a server on
                                  the same computer hosts on the next free port: bflib_enet.cpp HOST_PORT_TRIES) */
#define LAN_FORGET_MS     7000
#define LAN_MAX           16
/* worlds added by hand (2026-12-07): asked with a FIND of their own, its number marked so that the answer isn't taken
   for a world on this network (FAV_SEQ_BIT, the world's place in the list from bit 20) */
#define FAV_MAX           32
#define FAV_FNAME         "favourite_worlds.txt"
#define FAV_SEQ_BIT       0x80000000u
#define FAV_GRACE_MS      3000  /* asked this long without an answer (or its name not found): offline */
#define FAV_RESOLVE_MS    30000 /* a name that wasn't found is looked up again after this */

#ifdef KFX_ANDROID
/* the phone's trusted CAs, a PEM file the launcher writes before each start (--ca-bundle): the engine's OpenSSL has
   no CA store of its own there, so wss:// (the public hub) fails its TLS check without it */
const char *KfxAndroidCaBundle(void);
#endif

static Uint32 now_ms(void)
{
    return (Uint32)SDL_GetTicks();
}

void world_net_set_list_server(const char *url)
{
    if ((url == NULL) || (url[0] == '\0'))
        return;
    snprintf(world_list_server, sizeof(world_list_server), "%s", url);
}

/** Copies a JSON string field, cut to the size. */
static void json_copy(char *dst, size_t size, const VALUE *obj, const char *key)
{
    const char *s = value_string(value_dict_get(obj, key));
    snprintf(dst, size, "%s", (s != NULL) ? s : "");
}

static int json_int(const VALUE *obj, const char *key, int dflt)
{
    const VALUE *v = value_dict_get(obj, key);
    return (v != NULL) ? (int)value_int32(v) : dflt;
}

/** The host part of a ws:// or wss:// URL. */
static void url_host(const char *url, char *host, size_t size)
{
    const char *p = strstr(url, "://");
    p = (p != NULL) ? p + 3 : url;
    size_t n = 0;
    if (*p == '[')
    {
        p++;
        while ((p[n] != '\0') && (p[n] != ']'))
            n++;
    } else
    {
        while ((p[n] != '\0') && (p[n] != ':') && (p[n] != '/'))
            n++;
    }
    if (n >= size)
        n = size - 1;
    memcpy(host, p, n);
    host[n] = '\0';
}

/******************************************************************************/
/* The client: libcurl's WebSocket. The connection is made on a thread (it may take seconds); after that the main
   thread sends and receives without blocking. */
enum WsState { WsS_Idle = 0, WsS_Connecting, WsS_Open, WsS_Failed };

struct WsClient {
    char url[WNET_URL_MAX];
    CURL *curl;
    SDL_Thread *thread;
    SDL_AtomicInt state;
    char *rbuf;
    size_t rlen;
    Uint32 retry_at;
    Uint32 last_ping;
    TbBool hello_sent;
    TbBool ipv4_only;
    char error[96];
    unsigned int fails; /* tries in a row that failed (for the log) */
};

static int ws_connect_thread(void *data)
{
    struct WsClient *c = (struct WsClient *)data;
    CURL *curl = curl_easy_init();
    if (curl == NULL)
    {
        SDL_SetAtomicInt(&c->state, WsS_Failed);
        return -1;
    }
    curl_easy_setopt(curl, CURLOPT_URL, c->url);
#ifdef KFX_ANDROID
    if (KfxAndroidCaBundle() != NULL)
        curl_easy_setopt(curl, CURLOPT_CAINFO, KfxAndroidCaBundle());
#endif
    curl_easy_setopt(curl, CURLOPT_CONNECT_ONLY, 2L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, (long)WS_CONNECT_MS);
    CURLcode res = CURLE_OK;
    if (c->ipv4_only)
        res = curl_easy_setopt(curl, CURLOPT_IPRESOLVE, (long)CURL_IPRESOLVE_V4);
    if (res == CURLE_OK)
        res = curl_easy_perform(curl);
    if (res != CURLE_OK)
    {
        snprintf(c->error, sizeof(c->error), "%s", curl_easy_strerror(res));
        curl_easy_cleanup(curl);
        SDL_SetAtomicInt(&c->state, WsS_Failed);
        return -1;
    }
    c->curl = curl;
    SDL_SetAtomicInt(&c->state, WsS_Open);
    return 0;
}

static void ws_close(struct WsClient *c)
{
    if (c->thread != NULL)
    {
        SDL_WaitThread(c->thread, NULL);
        c->thread = NULL;
    }
    if (c->curl != NULL)
    {
        curl_easy_cleanup(c->curl);
        c->curl = NULL;
    }
    free(c->rbuf);
    c->rbuf = NULL;
    c->rlen = 0;
    c->hello_sent = false;
    SDL_SetAtomicInt(&c->state, WsS_Idle);
}

/** Keeps the connection going: starts it, reaps the connecting thread, and tries again after a failure. */
static void ws_maintain(struct WsClient *c, const char *url)
{
    const int state = SDL_GetAtomicInt(&c->state);
    if (state == WsS_Connecting)
        return;
    if ((c->thread != NULL) && (state != WsS_Connecting))
    {
        SDL_WaitThread(c->thread, NULL);
        c->thread = NULL;
        if (state == WsS_Failed)
        {
            if ((c->fails % 60) == 0)
                LbNetLog("World list: can't reach %s (%s)%s\n", c->url, c->error, (c->fails > 0) ? ", still" : "");
            c->fails++;
            c->retry_at = now_ms() + WS_RETRY_MS;
        } else
        {
            LbNetLog("World list: connected to %s\n", c->url);
            c->fails = 0;
        }
    }
    if (((state == WsS_Idle) || (state == WsS_Failed)) && ((int32_t)(now_ms() - c->retry_at) >= 0))
    {
        snprintf(c->url, sizeof(c->url), "%s", url);
        c->error[0] = '\0';
        c->hello_sent = false;
        c->last_ping = now_ms();
        SDL_SetAtomicInt(&c->state, WsS_Connecting);
        c->thread = SDL_CreateThread(ws_connect_thread, "world_list_connect", c);
        if (c->thread == NULL)
        {
            SDL_SetAtomicInt(&c->state, WsS_Failed);
            c->retry_at = now_ms() + WS_RETRY_MS;
        }
    }
}

static TbBool ws_open(struct WsClient *c)
{
    return (SDL_GetAtomicInt(&c->state) == WsS_Open) && (c->thread == NULL) && (c->curl != NULL);
}

/** The connection broke: close it, try again later. */
static void ws_broken(struct WsClient *c, const char *why)
{
    LbNetLog("World list: connection to %s lost (%s)\n", c->url, why);
    ws_close(c);
    SDL_SetAtomicInt(&c->state, WsS_Failed);
    snprintf(c->error, sizeof(c->error), "%s", why);
    c->retry_at = now_ms() + WS_RETRY_MS;
}

static void ws_send(struct WsClient *c, const char *text)
{
    if (!ws_open(c))
        return;
    size_t remaining = strlen(text);
    const Uint32 deadline = now_ms() + 300;
    while (remaining > 0)
    {
        size_t sent = 0;
        CURLcode res = curl_ws_send(c->curl, text, remaining, &sent, 0, CURLWS_TEXT);
        if ((res != CURLE_OK) && (res != CURLE_AGAIN))
        {
            ws_broken(c, curl_easy_strerror(res));
            return;
        }
        text += sent;
        remaining -= sent;
        if (remaining == 0)
            break;
        if ((int32_t)(now_ms() - deadline) >= 0)
        {
            ws_broken(c, "send timed out");
            return;
        }
        SDL_Delay(1);
    }
}

/** One whole text message into out (NUL-terminated); 0 when none waits. */
static size_t ws_recv(struct WsClient *c, char **out)
{
    if (!ws_open(c))
        return 0;
    if (c->rbuf == NULL)
    {
        c->rbuf = (char *)malloc(WS_MSG_MAX);
        if (c->rbuf == NULL)
            return 0;
        c->rlen = 0;
    }
    for (;;)
    {
        size_t got = 0;
        const struct curl_ws_frame *frame = NULL;
        CURLcode res = curl_ws_recv(c->curl, c->rbuf + c->rlen, WS_MSG_MAX - c->rlen - 1, &got, &frame);
        if (res == CURLE_AGAIN)
            return 0;
        if ((res != CURLE_OK) || (frame == NULL) || (frame->flags & CURLWS_CLOSE))
        {
            ws_broken(c, (res != CURLE_OK) ? curl_easy_strerror(res) : "closed by the hub");
            return 0;
        }
        if (frame->flags & (CURLWS_PING | CURLWS_PONG))
            continue;
        c->rlen += got;
        if (c->rlen >= WS_MSG_MAX - 1)
        {
            ws_broken(c, "message too long");
            return 0;
        }
        if (frame->bytesleft || (frame->flags & CURLWS_CONT))
            continue;
        const size_t len = c->rlen;
        c->rbuf[len] = '\0';
        c->rlen = 0;
        *out = c->rbuf;
        return len;
    }
}

static void ws_keepalive(struct WsClient *c)
{
    if (ws_open(c) && ((int32_t)(now_ms() - c->last_ping) >= WS_PING_MS))
    {
        c->last_ping = now_ms();
        ws_send(c, "{\"t\":\"ping\"}");
    }
}

/******************************************************************************/
/* A player in the World List menu */
static struct {
    TbBool on;
    struct WsClient ws;
    char want_name[WNET_NAME_MAX];
    char name[WNET_NAME_MAX];
    char hub_host[WNET_HOST_MAX];
    struct WnetServer servers[WNET_SERVERS_MAX];
    int server_count;
    char names[WNET_NAMES_MAX][WNET_NAME_MAX];
    int name_count;
    struct WnetChatLine chat[WNET_CHAT_MAX];
    int chat_count;
    unsigned long chat_serial;
    char status[384];
    /* the hub's worlds as it sent them (the list, servers[], is made from them, the worlds on this network and the
       worlds added by hand: menu_rebuild) */
    struct WnetServer hub[WNET_SERVERS_MAX];
    int hub_count;
    uint32_t fav_round;
    /* the party (names as the hub gives them; "" for none) */
    char party[WNET_NAME_MAX];
    uint64_t party_key;          /* its key from the hub (0: an older hub): both players give it to the world they join */
    char go_id[16];              /* the partner entered this world: this game follows ("" when none) */
    uint64_t go_key;
    char invite_from[WNET_NAME_MAX];
    char invite_to[WNET_NAME_MAX];
    Uint32 invite_to_at;
    /* pings: one UDP socket, a request to each server every 2 s */
    ENetSocket udp;
    /* worlds found on this network: kept apart, merged into servers[] after each change (id "lan") */
    struct { struct WnetServer sv; Uint32 seen; } lan[LAN_MAX];
    int lan_count;
    uint32_t find_seq;
    Uint32 find_sent;
    Uint32 last_ping_round;
    uint32_t ping_seq;
    struct { char host[WNET_HOST_MAX]; int port; ENetAddress addr; TbBool resolved; uint32_t seq; Uint32 sent; } pinged[WNET_SERVERS_MAX];
} WM;

static void menu_add_chat(const char *name, const char *text)
{
    if (WM.chat_count == WNET_CHAT_MAX)
    {
        memmove(&WM.chat[0], &WM.chat[1], sizeof(WM.chat[0]) * (WNET_CHAT_MAX - 1));
        WM.chat_count--;
    }
    struct WnetChatLine *line = &WM.chat[WM.chat_count++];
    snprintf(line->name, sizeof(line->name), "%s", name);
    snprintf(line->text, sizeof(line->text), "%s", text);
    WM.chat_serial++;
}

/** A line of its own in the chat box (no name): what happened to an invite or to the party. */
static void menu_note(const char *fmt, ...)
{
    char text[WNET_TEXT_MAX];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);
    LbNetLog("World list: %s\n", text);
    va_start(ap, fmt);
    vsnprintf(text, sizeof(text), world_text(fmt), ap);
    va_end(ap);
    menu_add_chat("", text);
}

static int menu_ping_slot(const char *host, int port)
{
    for (int i = 0; i < WNET_SERVERS_MAX; i++)
        if (WM.pinged[i].port == port && strcmp(WM.pinged[i].host, host) == 0)
            return i;
    return -1;
}

/* Worlds added by hand (the World List's Add World, 2026-12-07). Kept apart from the menu's state (which starts afresh
   each time the list opens): read from the save folder when the list opens, written when one is added, deleted or
   learns its name. */
static struct {
    int count;
    struct {
        char host[WNET_HOST_MAX];
        int port;
        char owner[9];
        char name[WNET_TITLE_MAX]; /* "" until it has answered once: "Unknown World" */
        ENetAddress addr;
        char ip[WNET_HOST_MAX];    /* addr as text: an answer must come from it */
        int resolved;              /* 0 not looked up yet, 1 found, -1 not found (looked up again later) */
        Uint32 resolved_at;
        Uint32 asked;              /* the first ask since the list opened (0: none) */
        Uint32 sent;               /* the last ask */
        Uint32 seen;               /* the last answer (0: none since the list opened) */
        TbBool told_online;        /* (the log says when it comes online and goes) */
        TbBool locked;             /* its answer says joining needs a password */
        unsigned char absent;
        int players, max, ping_ms;
    } w[FAV_MAX];
} FAV;

/** "host", "host:port", "[IPv6]:port" or a bare IPv6 address: its host and port (5556 when none). */
static TbBool fav_parse(const char *address, char *host, size_t size, int *port)
{
    while ((*address == ' ') || (*address == '\t'))
        address++;
    char a[WNET_HOST_MAX + 16];
    snprintf(a, sizeof(a), "%s", address);
    for (size_t n = strlen(a); (n > 0) && ((unsigned char)a[n - 1] <= ' '); n--)
        a[n - 1] = '\0';
    *port = LAN_GAME_PORT;
    const char *h = a;
    char *colon = strchr(a, ':');
    if (a[0] == '[')
    {
        char *end = strchr(a, ']');
        if (end == NULL)
            return false;
        *end = '\0';
        h = a + 1;
        if (end[1] == ':')
            *port = atoi(end + 2);
        else if (end[1] != '\0')
            return false;
    } else if ((colon != NULL) && (strchr(colon + 1, ':') == NULL))
    {
        *colon = '\0';
        *port = atoi(colon + 1);
    }
    if ((h[0] == '\0') || (*port <= 0) || (*port > 65535) || (strlen(h) >= size))
        return false;
    for (const char *p = h; *p != '\0'; p++)
        if ((unsigned char)*p <= ' ')
            return false;
    if (strchr(h, ':') != NULL)
    {
        /* an IPv6 address (2026-12-09, audit 11-5): the list's names are looked up, and its worlds asked, over IPv4
           only, so one stayed "offline" for good; not taken until IPv6 is (an IPv4 address or a name is) */
        LbNetLog("World list: %s is an IPv6 address: the list asks worlds over IPv4 only\n", h);
        return false;
    }
    snprintf(host, size, "%s", h);
    return true;
}

static void fav_save(void)
{
    char path[320];
    FILE *f = fopen(save_folder_file(FAV_FNAME, path, sizeof(path)), "w");
    if (f == NULL)
    {
        LbNetLog("World list: can't write %s\n", path);
        return;
    }
    for (int k = 0; k < FAV.count; k++)
    {
        if (strchr(FAV.w[k].host, ':') != NULL)
            fprintf(f, "[%s]:%d\t%s\n", FAV.w[k].host, FAV.w[k].port, FAV.w[k].name);
        else
            fprintf(f, "%s:%d\t%s\n", FAV.w[k].host, FAV.w[k].port, FAV.w[k].name);
    }
    fclose(f);
}

static void fav_load(void)
{
    memset(&FAV, 0, sizeof(FAV));
    char path[320];
    FILE *f = fopen(save_folder_file(FAV_FNAME, path, sizeof(path)), "r");
    if (f == NULL)
        return;
    char line[WNET_HOST_MAX + WNET_TITLE_MAX + 32];
    while ((fgets(line, sizeof(line), f) != NULL) && (FAV.count < FAV_MAX))
    {
        line[strcspn(line, "\r\n")] = '\0';
        if ((line[0] == '#') || (line[0] == '\0'))
            continue;
        char *tab = strchr(line, '\t');
        const char *name = "";
        if (tab != NULL)
        {
            *tab = '\0';
            name = tab + 1;
        }
        int port = 0;
        if (!fav_parse(line, FAV.w[FAV.count].host, sizeof(FAV.w[FAV.count].host), &port))
            continue;
        FAV.w[FAV.count].port = port;
        snprintf(FAV.w[FAV.count].name, sizeof(FAV.w[FAV.count].name), "%s", name);
        FAV.count++;
    }
    fclose(f);
    LbNetLog("World list: %d worlds added by hand (%s)\n", FAV.count, path);
}

static TbBool fav_online(int k)
{
    return (FAV.w[k].seen != 0) && ((int32_t)(now_ms() - FAV.w[k].seen) < LAN_FORGET_MS);
}

/** Offline: its name wasn't found, or it was asked a while ago and hasn't answered for a while. (Before that it is
 *  neither: the list shows it as not known yet, and a join is tried.) */
static TbBool fav_offline(int k)
{
    if (fav_online(k))
        return false;
    return (FAV.w[k].resolved < 0) || ((FAV.w[k].asked != 0) && ((int32_t)(now_ms() - FAV.w[k].asked) >= FAV_GRACE_MS));
}

static int fav_at(const char *host, int port)
{
    for (int k = 0; k < FAV.count; k++)
        if ((FAV.w[k].port == port) && ((SDL_strcasecmp(FAV.w[k].host, host) == 0) || (strcmp(FAV.w[k].ip, host) == 0)))
            return k;
    return -1;
}

static void fav_row(int k, struct WnetServer *sv)
{
    memset(sv, 0, sizeof(*sv));
    snprintf(sv->id, sizeof(sv->id), "fav");
    snprintf(sv->title, sizeof(sv->title), "%s", (FAV.w[k].name[0] != '\0') ? FAV.w[k].name : world_text("Unknown World"));
    snprintf(sv->host, sizeof(sv->host), "%s", FAV.w[k].host);
    sv->port = FAV.w[k].port;
    sv->fav = k + 1;
    SDL_strlcpy(sv->owner,FAV.w[k].owner,sizeof(sv->owner));
    const TbBool reachable = fav_online(k);
    sv->offline = fav_offline(k);
    sv->players = reachable ? FAV.w[k].players : 0;
    sv->max = reachable ? FAV.w[k].max : 0;
    sv->ping_ms = reachable ? FAV.w[k].ping_ms : -1;
    sv->absent = reachable ? FAV.w[k].absent : 0;
    sv->locked = reachable && FAV.w[k].locked;
}

/** The list as the menu shows it: the worlds the player added first, then the worlds on this network, then the
 *  hub's. A world is listed once: a hub's or this network's row at an added world's address is that world's. A world
 *  both on this network and on the hub keeps the hub's row (a party enters a world by the hub's name for it), among
 *  this network's, but from here it is joined on this network (lan_host): its internet address works only through the
 *  router's port forward, and from inside the network not on every router (2026-11-14: a party could not enter the
 *  server in its own house). */
static void menu_rebuild(void)
{
    int n = 0;
    TbBool hub_used[WNET_SERVERS_MAX];
    memset(hub_used, 0, sizeof(hub_used));
    for (int k = 0; (k < FAV.count) && (n < WNET_SERVERS_MAX); k++)
        fav_row(k, &WM.servers[n++]);
    const int favs = n;
    for (int k = 0; (k < WM.lan_count) && (n < WNET_SERVERS_MAX); k++)
    {
        const struct WnetServer *l = &WM.lan[k].sv;
        const int fav = fav_at(l->host,l->port);
        if (fav >= 0) {
            if (fav < favs && *l->owner)
                SDL_strlcpy(WM.servers[fav].owner,l->owner,sizeof(l->owner));
            continue;
        }
        /* an added world by its internet address that answered with this name and port: joined here */
        TbBool taken = false;
        for (int f = 0; (f < favs) && !taken; f++)
        {
            struct WnetServer *sv = &WM.servers[f];
            taken = !sv->offline && (sv->port == l->port) && (FAV.w[f].name[0] != '\0') && (strcmp(FAV.w[f].name, l->title) == 0);
            if (taken)
                snprintf(sv->lan_host, sizeof(sv->lan_host), "%s", l->host);
        }
        if (taken)
            continue;
        int h = 0;
        while ((h < WM.hub_count) && !((WM.hub[h].port == l->port) &&
            ((strcmp(WM.hub[h].host, l->host) == 0) || (strcmp(WM.hub[h].title, l->title) == 0))))
            h++;
        if (h < WM.hub_count)
        {
            if (hub_used[h])
            {
                /* Same dedicated server answered on a second local interface (e.g. VPN + LAN):
                   keep the single row and prefer a standard LAN address (192.168./172./10.) for lan_host. */
                for (int s = favs; s < n; s++)
                {
                    if ((WM.servers[s].port == WM.hub[h].port) && (strcmp(WM.servers[s].title, WM.hub[h].title) == 0))
                    {
                        const TbBool new_priv = (strncmp(l->host, "192.168.", 8) == 0) ||
                            (strncmp(l->host, "172.", 4) == 0) || (strncmp(l->host, "10.", 3) == 0);
                        const TbBool old_priv = (strncmp(WM.servers[s].lan_host, "192.168.", 8) == 0) ||
                            (strncmp(WM.servers[s].lan_host, "172.", 4) == 0) || (strncmp(WM.servers[s].lan_host, "10.", 3) == 0);
                        if (new_priv && !old_priv && (strcmp(WM.hub[h].host, l->host) != 0))
                            snprintf(WM.servers[s].lan_host, sizeof(WM.servers[s].lan_host), "%s", l->host);
                        break;
                    }
                }
                continue;
            }
            hub_used[h] = true;
            WM.servers[n] = WM.hub[h];
            WM.servers[n].lan_host[0] = '\0';
            WM.servers[n].absent = l->absent;
            if (*l->owner) SDL_strlcpy(WM.servers[n].owner,l->owner,sizeof(l->owner));
            WM.servers[n].locked = WM.hub[h].locked || l->locked;
            if (strcmp(WM.hub[h].host, l->host) != 0)
                snprintf(WM.servers[n].lan_host, sizeof(WM.servers[n].lan_host), "%s", l->host);
            n++;
        } else
        {
            /* Deduplicate LAN-only entries for the same server answering on multiple local interfaces. */
            TbBool dup = false;
            for (int s = favs; (s < n) && !dup; s++)
            {
                if ((WM.servers[s].port == l->port) && (strcmp(WM.servers[s].title, l->title) == 0))
                    dup = true;
            }
            if (!dup)
                WM.servers[n++] = *l;
        }
    }
    for (int h = 0; (h < WM.hub_count) && (n < WNET_SERVERS_MAX); h++)
    {
        if (hub_used[h]) continue;
        const int fav = fav_at(WM.hub[h].host,WM.hub[h].port);
        if (fav >= 0) {
            if (fav < favs && *WM.hub[h].owner)
                SDL_strlcpy(WM.servers[fav].owner,WM.hub[h].owner,sizeof(WM.hub[h].owner));
            continue;
        }
        WM.servers[n] = WM.hub[h];
        WM.servers[n].lan_host[0] = '\0';
        n++;
    }
    WM.server_count = n;
}

/** A ping's answer at host:port (ms -1: none came; players, max < 0: as they were), in the list and in the rows it is
 *  made from. */
static void menu_ping_result(const char *host, int port, int ms, int players, int max, int flags, const unsigned char *owner)
{
    struct WnetServer *sets[2] = {WM.servers, WM.hub};
    const int counts[2] = {WM.server_count, WM.hub_count};
    for (int t = 0; t < 2; t++)
    {
        for (int s = 0; s < counts[t]; s++)
        {
            struct WnetServer *sv = &sets[t][s];
            if ((sv->fav > 0) || (sv->port != port) || (strcmp(sv->host, host) != 0))
                continue;
            sv->ping_ms = ms;
            if (owner) read_owner(sv->owner,owner);
            if (players >= 0)
                sv->players = players; /* fresher than the hub's */
            if (max >= 0)
                sv->max = max;
            if (flags >= 0) {
                sv->locked = !!(flags & WNET_FLAG_LOCKED);
                sv->absent = flags >> 4;
            }
        }
    }
    for (int k = 0; k < WM.lan_count; k++)
        if ((WM.lan[k].sv.port == port) && (strcmp(WM.lan[k].sv.host, host) == 0))
        {
            WM.lan[k].sv.ping_ms = ms;
            if (flags >= 0) {
                WM.lan[k].sv.locked = !!(flags & WNET_FLAG_LOCKED);
                WM.lan[k].sv.absent = flags >> 4;
            }
        }
}

/** An added world's answer to its own ask (seq: FAV_SEQ_BIT, its place, the round): its name, players and seats. */
static void fav_answer(uint32_t seq, const ENetAddress *from, const unsigned char *buf, int flags, const unsigned char *owner)
{
    const int k = (int)((seq >> 20) & 0x7FF);
    if ((k >= FAV.count) || (FAV.w[k].resolved <= 0) || (from->port != FAV.w[k].addr.port) ||
        !enet_address_equal_host(from, &FAV.w[k].addr))
        return; /* (an answer to an ask from before a world was deleted: its place is another's now) */
    char title[WNET_TITLE_MAX];
    snprintf(title, sizeof(title), "%s", (const char *)buf + 16);
    if (owner) read_owner(FAV.w[k].owner,owner);
    FAV.w[k].players = buf[12];
    FAV.w[k].max = buf[13];
    FAV.w[k].locked = !!(flags & WNET_FLAG_LOCKED);
    FAV.w[k].absent = flags >> 4;
    FAV.w[k].ping_ms = (FAV.w[k].sent != 0) ? (int)(now_ms() - FAV.w[k].sent) : -1;
    FAV.w[k].seen = now_ms();
    if (FAV.w[k].seen == 0)
        FAV.w[k].seen = 1;
    if (!FAV.w[k].told_online)
    {
        FAV.w[k].told_online = true;
        LbNetLog("World list: %s:%d (added by hand) is online: \"%s\"\n", FAV.w[k].host, FAV.w[k].port, title);
    }
    if ((title[0] != '\0') && (strcmp(title, FAV.w[k].name) != 0))
    {
        /* the user: "Once it is online the World name changes to its actual name" */
        snprintf(FAV.w[k].name, sizeof(FAV.w[k].name), "%s", title);
        fav_save();
    }
    menu_rebuild();
}

/** Each round: every added world asked for its name and players (its address looked up first), and the list made
 *  again (one that stopped answering is greyed). */
static void fav_round(void)
{
    WM.fav_round++;
    for (int k = 0; k < FAV.count; k++)
    {
        if ((FAV.w[k].resolved == 0) || ((FAV.w[k].resolved < 0) && ((int32_t)(now_ms() - FAV.w[k].resolved_at) >= FAV_RESOLVE_MS)))
        {
            FAV.w[k].resolved = (enet_address_set_host(&FAV.w[k].addr, ENET_ADDRESS_TYPE_IPV4, FAV.w[k].host) == 0) ? 1 : -1;
            FAV.w[k].addr.port = (enet_uint16)FAV.w[k].port;
            FAV.w[k].resolved_at = now_ms();
            FAV.w[k].ip[0] = '\0';
            if (FAV.w[k].resolved > 0)
            {
                if (enet_address_get_host_ip(&FAV.w[k].addr, FAV.w[k].ip, sizeof(FAV.w[k].ip)) < 0)
                    FAV.w[k].ip[0] = '\0';
                else if (strncmp(FAV.w[k].ip, "::ffff:", 7) == 0)
                    memmove(FAV.w[k].ip, FAV.w[k].ip + 7, strlen(FAV.w[k].ip + 7) + 1);
            } else
                LbNetLog("World list: %s (added by hand) can't be found\n", FAV.w[k].host);
        }
        if (FAV.w[k].told_online && !fav_online(k))
        {
            FAV.w[k].told_online = false;
            LbNetLog("World list: %s:%d (added by hand) doesn't answer: offline\n", FAV.w[k].host, FAV.w[k].port);
        }
        if (FAV.w[k].resolved <= 0)
            continue;
        unsigned char req[12];
        memcpy(req, FIND_MAGIC, 8);
        const uint32_t seq = FAV_SEQ_BIT | ((uint32_t)k << 20) | (WM.fav_round & 0xFFFFFu);
        memcpy(req + 8, &seq, 4);
        ENetBuffer b = {.data = req, .dataLength = sizeof(req)};
        FAV.w[k].sent = now_ms();
        if (FAV.w[k].sent == 0)
            FAV.w[k].sent = 1;
        if (FAV.w[k].asked == 0)
            FAV.w[k].asked = FAV.w[k].sent;
        enet_socket_send(WM.udp, &FAV.w[k].addr, &b, 1);
    }
    menu_rebuild();
}

int wnet_menu_favourite_add(const char *address)
{
    char host[WNET_HOST_MAX];
    int port = 0;
    if ((address == NULL) || !fav_parse(address, host, sizeof(host), &port))
    {
        LbNetLog("World list: \"%s\" isn't an address (host or host:port)\n", (address != NULL) ? address : "");
        return 0;
    }
    for (int k = 0; k < FAV.count; k++)
        if ((FAV.w[k].port == port) && (SDL_strcasecmp(FAV.w[k].host, host) == 0))
            return k + 1;
    if (FAV.count >= FAV_MAX)
    {
        LbNetLog("World list: %d worlds are added by hand already: %s isn't\n", FAV_MAX, address);
        return 0;
    }
    memset(&FAV.w[FAV.count], 0, sizeof(FAV.w[0]));
    snprintf(FAV.w[FAV.count].host, sizeof(FAV.w[FAV.count].host), "%s", host);
    FAV.w[FAV.count].port = port;
    FAV.count++;
    fav_save();
    LbNetLog("World list: %s:%d added by hand\n", host, port);
    WM.last_ping_round = now_ms() - PING_EVERY_MS; /* (asked at once) */
    menu_rebuild();
    return FAV.count;
}

TbBool wnet_menu_favourite_remove(int fav)
{
    const int k = fav - 1;
    if ((k < 0) || (k >= FAV.count))
        return false;
    LbNetLog("World list: %s:%d (\"%s\") deleted from the worlds added by hand\n", FAV.w[k].host, FAV.w[k].port, FAV.w[k].name);
    memmove(&FAV.w[k], &FAV.w[k + 1], sizeof(FAV.w[0]) * (size_t)(FAV.count - k - 1));
    FAV.count--;
    fav_save();
    menu_rebuild();
    return true;
}

static void menu_read_servers(const VALUE *msg)
{
    const VALUE *list = value_dict_get(msg, "list");
    if (value_type(list) != VALUE_ARRAY)
        return;
    struct WnetServer old[WNET_SERVERS_MAX];
    const int old_count = WM.hub_count;
    memcpy(old, WM.hub, sizeof(old));
    WM.hub_count = 0;
    for (int i = 0; (i < (int)value_array_size(list)) && (WM.hub_count < WNET_SERVERS_MAX); i++)
    {
        const VALUE *s = value_array_get(list, i);
        struct WnetServer *sv = &WM.hub[WM.hub_count];
        memset(sv, 0, sizeof(*sv));
        json_copy(sv->id, sizeof(sv->id), s, "id");
        json_copy(sv->title, sizeof(sv->title), s, "title");
        char build[40];
        json_copy(build,sizeof(build),s,"build");
        const char *mark = strrchr(build,'#');
        if (mark && strlen(mark+1) == 8) read_owner(sv->owner,(const unsigned char *)(mark+1));
        json_copy(sv->host, sizeof(sv->host), s, "host");
        if (sv->host[0] == '\0')
            snprintf(sv->host, sizeof(sv->host), "%s", WM.hub_host); /* on the hub's own machine */
        sv->port = json_int(s, "port", 5556);
        sv->players = json_int(s, "players", 0);
        sv->max = json_int(s, "max", 0);
        sv->ping_ms = -1;
        for (int k = 0; k < old_count; k++)
            if ((strcmp(old[k].host, sv->host) == 0) && (old[k].port == sv->port))
                sv->ping_ms = old[k].ping_ms;
        WM.hub_count++;
    }
    menu_rebuild();
}

static void menu_handle(const char *text, size_t len)
{
    VALUE msg = {0};
    if (json_dom_parse(text, len, NULL, 0, &msg, NULL) != 0)
    {
        value_fini(&msg);
        return;
    }
    const char *t = value_string(value_dict_get(&msg, "t"));
    if (t == NULL)
        t = "";
    if (strcmp(t, "welcome") == 0)
    {
        json_copy(WM.name, sizeof(WM.name), &msg, "name");
    } else if (strcmp(t, "servers") == 0)
    {
        menu_read_servers(&msg);
    } else if (strcmp(t, "names") == 0)
    {
        const VALUE *list = value_dict_get(&msg, "list");
        WM.name_count = 0;
        for (int i = 0; (value_type(list) == VALUE_ARRAY) && (i < (int)value_array_size(list)) && (WM.name_count < WNET_NAMES_MAX); i++)
        {
            const char *n = value_string(value_array_get(list, i));
            snprintf(WM.names[WM.name_count++], WNET_NAME_MAX, "%s", (n != NULL) ? n : "");
        }
    } else if (strcmp(t, "history") == 0)
    {
        const VALUE *lines = value_dict_get(&msg, "lines");
        WM.chat_count = 0;
        for (int i = 0; (value_type(lines) == VALUE_ARRAY) && (i < (int)value_array_size(lines)); i++)
        {
            const VALUE *l = value_array_get(lines, i);
            const char *n = value_string(value_dict_get(l, "name"));
            const char *x = value_string(value_dict_get(l, "text"));
            menu_add_chat((n != NULL) ? n : "", (x != NULL) ? x : "");
        }
    } else if (strcmp(t, "chat") == 0)
    {
        const char *n = value_string(value_dict_get(&msg, "name"));
        const char *x = value_string(value_dict_get(&msg, "text"));
        menu_add_chat((n != NULL) ? n : "", (x != NULL) ? x : "");
    } else if (strcmp(t, "invite") == 0)
    {
        /* another player asks this one into their party: the menu asks "Join <name> to party?" */
        char from[WNET_NAME_MAX];
        json_copy(from, sizeof(from), &msg, "from");
        if ((from[0] != '\0') && (WM.party[0] == '\0'))
        {
            snprintf(WM.invite_from, sizeof(WM.invite_from), "%s", from);
            LbNetLog("World list: %s invites this player to a party\n", from);
        }
    } else if (strcmp(t, "invite_off") == 0)
    {
        /* that invite is gone (its sender left, joined another party, or nobody answered it) */
        char from[WNET_NAME_MAX];
        json_copy(from, sizeof(from), &msg, "from");
        if ((from[0] != '\0') && (strcmp(from, WM.invite_from) == 0))
        {
            WM.invite_from[0] = '\0';
            menu_note("%s's invite has ended.", from);
        }
    } else if (strcmp(t, "invite_result") == 0)
    {
        /* this player's invite didn't make a party */
        char to[WNET_NAME_MAX], result[24];
        json_copy(to, sizeof(to), &msg, "to");
        json_copy(result, sizeof(result), &msg, "result");
        if (strcmp(to, WM.invite_to) == 0)
            WM.invite_to[0] = '\0';
        if (strcmp(result, "refused") == 0)
            menu_note("%s refused your invite.", to);
        else if (strcmp(result, "no_answer") == 0)
            menu_note("%s didn't answer your invite.", to);
        else if (strcmp(result, "busy") == 0)
            menu_note("%s is answering another invite.", to);
        else if (strcmp(result, "in_party") == 0)
            menu_note("%s is already in a party.", to);
        else if (strcmp(result, "you_in_party") == 0)
            menu_note("You are already in a party.");
        else
            menu_note("%s isn't in the World List any more.", to);
    } else if (strcmp(t, "party") == 0)
    {
        char with[WNET_NAME_MAX];
        json_copy(with, sizeof(with), &msg, "with");
        if (with[0] != '\0')
        {
            snprintf(WM.party, sizeof(WM.party), "%s", with);
            WM.invite_from[0] = '\0';
            WM.invite_to[0] = '\0';
            char key[24];
            json_copy(key, sizeof(key), &msg, "key");
            WM.party_key = strtoull(key, NULL, 16);
            menu_note("You are in a party with %s.", with);
        } else if (WM.party[0] != '\0')
        {
            char why[16];
            json_copy(why, sizeof(why), &msg, "why");
            if (strcmp(why, "gone") == 0)
                menu_note("%s left the World List: the party is over.", WM.party);
            else
                menu_note("%s left the party.", WM.party);
            WM.party[0] = '\0';
            WM.party_key = 0;
        }
    } else if (strcmp(t, "go") == 0)
    {
        /* the partner entered a world: this game follows it there, with the party's key (co-op) */
        char id[16], name[WNET_NAME_MAX];
        json_copy(id, sizeof(id), &msg, "id");
        json_copy(name, sizeof(name), &msg, "name");
        if ((WM.party[0] != '\0') && (id[0] != '\0'))
        {
            snprintf(WM.go_id, sizeof(WM.go_id), "%s", id);
            WM.go_key = WM.party_key;
            menu_note("%s enters a world: your party follows.", (name[0] != '\0') ? name : WM.party);
            LbNetLog("World list: the party follows %s into world %s\n", WM.party, id);
            WM.party[0] = '\0';
            WM.party_key = 0;
        }
    } else if (strcmp(t, "error") == 0)
    {
        const char *r = value_string(value_dict_get(&msg, "reason"));
        LbNetLog("World list: the hub says: %s\n", (r != NULL) ? r : "error");
    }
    value_fini(&msg);
}

static void menu_pings(void)
{
    if (WM.udp == ENET_SOCKET_NULL)
    {
        WM.udp = enet_socket_create(ENET_ADDRESS_TYPE_IPV4, ENET_SOCKET_TYPE_DATAGRAM);
        if (WM.udp == ENET_SOCKET_NULL)
            return;
        enet_socket_set_option(WM.udp, ENET_SOCKOPT_NONBLOCK, 1);
        enet_socket_set_option(WM.udp, ENET_SOCKOPT_BROADCAST, 1);
        ENetAddress any;
        enet_address_build_any(&any, ENET_ADDRESS_TYPE_IPV4);
        any.port = 0;
        enet_socket_bind(WM.udp, &any);
    }
    /* answers */
    for (;;)
    {
        enet_uint32 wait = ENET_SOCKET_WAIT_RECEIVE;
        if ((enet_socket_wait(WM.udp, &wait, 0) < 0) || !(wait & ENET_SOCKET_WAIT_RECEIVE))
            break;
        unsigned char buf[16 + WNET_TITLE_MAX + 12];
        ENetBuffer b = {.data = buf, .dataLength = sizeof(buf)};
        ENetAddress from;
        const int n = enet_socket_receive(WM.udp, &from, &b, 1);
        if (n <= 0)
            break;
        if ((n >= 19) && (memcmp(buf, FOUND_MAGIC, 8) == 0))
        {
            /* a world on this network: seq(4) players(1) max(1) port(2) title(0-terminated) */
            uint32_t found_seq;
            memcpy(&found_seq, buf + 8, 4);
            buf[sizeof(buf) - 1] = 0;
            /* the flags byte after the title's end (none from older servers) */
            const size_t ftl = strnlen((const char *)buf + 16, (size_t)n - 16);
            const int flags = ((size_t)n > 16 + ftl + 1) ? buf[16 + ftl + 1] : 0;
            const unsigned char *owner = (size_t)n >= 16+ftl+10 ? buf+16+ftl+2 : NULL;
            if ((found_seq & FAV_SEQ_BIT) != 0)
            {
                fav_answer(found_seq, &from, buf, flags, owner); /* (a world added by hand, asked by itself) */
                continue;
            }
            struct WnetServer found;
            memset(&found, 0, sizeof(found));
            snprintf(found.id, sizeof(found.id), "lan");
            if (enet_address_get_host_ip(&from, found.host, sizeof(found.host)) < 0)
                continue;
            {
                /* the address alone: "a.b.c.d:port" or "[::ffff:a.b.c.d]:port" */
                char *h = found.host;
                if (h[0] == '[')
                {
                    char *e = strchr(h, ']');
                    if (e != NULL)
                        *e = '\0';
                    memmove(h, h + 1, strlen(h + 1) + 1);
                }
                if (strncmp(h, "::ffff:", 7) == 0)
                    memmove(h, h + 7, strlen(h + 7) + 1);
                char *colon = strchr(h, ':');
                if ((colon != NULL) && (strchr(colon + 1, ':') == NULL))
                    *colon = '\0';
            }
            if (owner) read_owner(found.owner,owner);
            found.players = buf[12];
            found.max = buf[13];
            found.port = buf[14] | (buf[15] << 8);
            buf[sizeof(buf) - 1] = 0;
            snprintf(found.title, sizeof(found.title), "%s", (const char *)buf + 16);
            found.ping_ms = (WM.find_sent != 0) ? (int)(now_ms() - WM.find_sent) : -1;
            found.locked = !!(flags & WNET_FLAG_LOCKED);
            found.absent = flags >> 4;
            int k = 0;
            while ((k < WM.lan_count) && !((WM.lan[k].sv.port == found.port) && (strcmp(WM.lan[k].sv.host, found.host) == 0)))
                k++;
            if (k == WM.lan_count)
            {
                if (WM.lan_count == LAN_MAX)
                    continue;
                WM.lan_count++;
                LbNetLog("World list: found \"%s\" on this network at %s:%d\n", found.title, found.host, found.port);
            }
            WM.lan[k].sv = found;
            WM.lan[k].seen = now_ms();
            menu_rebuild();
            continue;
        }
        if ((n < 16) || (memcmp(buf, PONG_MAGIC, 8) != 0))
            continue;
        uint32_t seq;
        memcpy(&seq, buf + 8, 4);
        for (int i = 0; i < WNET_SERVERS_MAX; i++)
        {
            if (!WM.pinged[i].resolved || (WM.pinged[i].seq != seq) || (WM.pinged[i].sent == 0))
                continue;
            if (from.port != WM.pinged[i].addr.port || !enet_address_equal_host(&from,&WM.pinged[i].addr)) continue;
            const int ms = (int)(now_ms() - WM.pinged[i].sent);
            WM.pinged[i].sent = 0;
            menu_ping_result(WM.pinged[i].host, WM.pinged[i].port, ms, buf[12], buf[13], buf[14], n >= 24 ? buf+16 : NULL);
        }
    }
    /* requests, every 2 s */
    if ((int32_t)(now_ms() - WM.last_ping_round) < PING_EVERY_MS)
        return;
    WM.last_ping_round = now_ms();
    {
        /* worlds on this network: the ones not heard from for a while go, then a new broadcast */
        int n = 0;
        for (int k = 0; k < WM.lan_count; k++)
            if ((int32_t)(now_ms() - WM.lan[k].seen) < LAN_FORGET_MS)
                WM.lan[n++] = WM.lan[k];
        if (n != WM.lan_count)
        {
            WM.lan_count = n;
            menu_rebuild();
        }
        unsigned char req[12];
        memcpy(req, FIND_MAGIC, 8);
        WM.find_seq++;
        memcpy(req + 8, &WM.find_seq, 4);
        /* 255.255.255.255 leaves by one network only (Windows: the adapter with the lowest metric, often a VPN's such
           as Radmin or Tailscale: 2026-12-08, a PC never found the phone's world beside it), so each network's own
           broadcast address is asked too (the list read again every 30 s) */
        static char bcasts[1 + 8][16];
        static int bcast_count = 0;
        static uint32_t bcast_read = 0;
        if ((bcast_count == 0) || ((int32_t)(now_ms() - bcast_read) >= 30000))
        {
            snprintf(bcasts[0], sizeof(bcasts[0]), "255.255.255.255");
            bcast_count = 1 + net_ipv4_broadcasts(bcasts + 1, 8);
            bcast_read = now_ms();
        }
        /* (test hook KFX_WORLD_LANPORT: the first port to ask, for test servers on other ports) */
        static int first_port = 0;
        if (first_port == 0)
        {
            const char *env = getenv("KFX_WORLD_LANPORT");
            first_port = ((env != NULL) && (atoi(env) > 0) && (atoi(env) < 65536 - LAN_GAME_PORTS)) ? atoi(env) : LAN_GAME_PORT;
        }
        WM.find_sent = now_ms();
        for (int a = 0; a < bcast_count; a++)
        {
            ENetAddress all;
            if (enet_address_set_host_ip(&all, bcasts[a]) != 0)
                continue;
            for (int k = 0; k <= LAN_GAME_PORTS; k++)
            {
                all.port = k == LAN_GAME_PORTS ? DmPort : (enet_uint16)(first_port + k);
                ENetBuffer b = {.data = req, .dataLength = sizeof(req)};
                enet_socket_send(WM.udp, &all, &b, 1);
            }
        }
    }
    fav_round();
    for (int s = 0; s < WM.server_count; s++)
    {
        if (WM.servers[s].fav > 0)
            continue; /* (its own ask measures its ping) */
        int i = menu_ping_slot(WM.servers[s].host, WM.servers[s].port);
        if (i < 0)
        {
            for (i = 0; i < WNET_SERVERS_MAX; i++)
                if (WM.pinged[i].port == 0)
                    break;
            if (i == WNET_SERVERS_MAX)
                continue;
            snprintf(WM.pinged[i].host, sizeof(WM.pinged[i].host), "%s", WM.servers[s].host);
            WM.pinged[i].port = WM.servers[s].port;
            WM.pinged[i].resolved = (enet_address_set_host(&WM.pinged[i].addr, ENET_ADDRESS_TYPE_IPV4, WM.servers[s].host) == 0);
            WM.pinged[i].addr.port = (enet_uint16)WM.servers[s].port;
        }
        if (!WM.pinged[i].resolved)
            continue;
        if (WM.pinged[i].sent != 0)
            menu_ping_result(WM.servers[s].host, WM.servers[s].port, -1, -1, -1, -1, NULL); /* the last one went unanswered */
        unsigned char req[12];
        memcpy(req, PING_MAGIC, 8);
        WM.pinged[i].seq = ++WM.ping_seq;
        memcpy(req + 8, &WM.pinged[i].seq, 4);
        ENetBuffer b = {.data = req, .dataLength = sizeof(req)};
        WM.pinged[i].sent = now_ms();
        if (WM.pinged[i].sent == 0)
            WM.pinged[i].sent = 1;
        enet_socket_send(WM.udp, &WM.pinged[i].addr, &b, 1);
    }
}

/** The World List's test content (KFX_WORLD_MENU step f): a busy hub's messages - twelve worlds, sixteen names and
 *  a dozen chat lines, long ones too - handled as if the hub had sent them (the screen's layout with content in it; the
 *  worlds' addresses are this machine's, on ports nothing answers). */
void wnet_menu_test_feed(void)
{
    if (!WM.on)
        return;
    static const char *const msgs[] = {
        "{\"t\":\"welcome\",\"name\":\"Tester\"}",
        "{\"t\":\"servers\",\"list\":["
        "{\"id\":\"a\",\"title\":\"The Endless Underworld (official)\",\"host\":\"127.0.0.1\",\"port\":5701,\"players\":37,\"max\":104},"
        "{\"id\":\"b\",\"title\":\"Gold Rush - fast economy, no raids for 3 days\",\"host\":\"127.0.0.1\",\"port\":5702,\"players\":12,\"max\":64},"
        "{\"id\":\"c\",\"title\":\"Slow and Cosy\",\"host\":\"127.0.0.1\",\"port\":5703,\"players\":3,\"max\":16},"
        "{\"id\":\"d\",\"title\":\"Hardcore Keepers EU\",\"host\":\"127.0.0.1\",\"port\":5704,\"players\":58,\"max\":104},"
        "{\"id\":\"e\",\"title\":\"Co-op Night\",\"host\":\"127.0.0.1\",\"port\":5705,\"players\":8,\"max\":8},"
        "{\"id\":\"f\",\"title\":\"World Boss Weekend\",\"host\":\"127.0.0.1\",\"port\":5706,\"players\":21,\"max\":50},"
        "{\"id\":\"g\",\"title\":\"Newcomers welcome - tutorials in chat\",\"host\":\"127.0.0.1\",\"port\":5707,\"players\":5,\"max\":32},"
        "{\"id\":\"h\",\"title\":\"Deep Lava\",\"host\":\"127.0.0.1\",\"port\":5708,\"players\":0,\"max\":24},"
        "{\"id\":\"i\",\"title\":\"Rival Pairs League\",\"host\":\"127.0.0.1\",\"port\":5709,\"players\":16,\"max\":16},"
        "{\"id\":\"j\",\"title\":\"Asia Pacific\",\"host\":\"127.0.0.1\",\"port\":5710,\"players\":44,\"max\":104},"
        "{\"id\":\"k\",\"title\":\"Builders Only\",\"host\":\"127.0.0.1\",\"port\":5711,\"players\":2,\"max\":10},"
        "{\"id\":\"l\",\"title\":\"Midnight Imps\",\"host\":\"127.0.0.1\",\"port\":5712,\"players\":9,\"max\":40}]}",
        "{\"t\":\"names\",\"list\":[\"Tester\",\"Morgana\",\"ImpWrangler\",\"Horny Fan 77\",\"Dungeon_Dad\","
        "\"Lady of the Lair\",\"Grub\",\"Archmage of Nothing\",\"x_Reaper_x\",\"Tunneller\",\"Bileman\",\"Salamander\","
        "\"Kettle\",\"Warlock Wendy\",\"Brother Moth\",\"Gnasher\"]}",
        "{\"t\":\"history\",\"lines\":["
        "{\"name\":\"Morgana\",\"text\":\"anyone up for the World Boss tonight?\"},"
        "{\"name\":\"ImpWrangler\",\"text\":\"me, after I finish this library\"},"
        "{\"name\":\"Dungeon_Dad\",\"text\":\"Gold Rush is great for learning the Workshop, the raids come late so you have time\"},"
        "{\"name\":\"\",\"text\":\"Grub joined the World List.\"},"
        "{\"name\":\"Grub\",\"text\":\"hi\"},"
        "{\"name\":\"Lady of the Lair\",\"text\":\"hi Grub, the official world is the busiest, Slow and Cosy is the friendliest\"},"
        "{\"name\":\"x_Reaper_x\",\"text\":\"Hardcore EU needs two more for the rival pairs\"},"
        "{\"name\":\"Tunneller\",\"text\":\"I'll take one\"},"
        "{\"name\":\"Bileman\",\"text\":\"does anyone know how to move the heart? the button is greyed out for me\"},"
        "{\"name\":\"Morgana\",\"text\":\"you need the Pentagram node first, then it costs gold\"},"
        "{\"name\":\"Salamander\",\"text\":\"gg everyone\"},"
        "{\"name\":\"Kettle\",\"text\":\"see you in the deep lava world\"}]}",
    };
    for (size_t i = 0; i < sizeof(msgs) / sizeof(msgs[0]); i++)
        menu_handle(msgs[i], strlen(msgs[i]));
    LbNetLog("World list: test content fed (%d worlds, %d names, %d chat lines)\n", WM.server_count, WM.name_count,
        WM.chat_count);
}

void wnet_menu_open(const char *player_name)
{
    wnet_menu_close();
    memset(&WM, 0, sizeof(WM));
    WM.udp = ENET_SOCKET_NULL;
    WM.on = true;
    fav_load();
    menu_rebuild();
    snprintf(WM.want_name, sizeof(WM.want_name), "%s", ((player_name != NULL) && (player_name[0] != '\0')) ? player_name : "Keeper");
    url_host(menu_url(), WM.hub_host, sizeof(WM.hub_host));
    SDL_SetAtomicInt(&WM.ws.state, WsS_Idle);
    LbNetLog("World list: menu open, hub %s, name %s\n", menu_url(), WM.want_name);
}

void wnet_menu_close(void)
{
    if (!WM.on)
        return;
    ws_close(&WM.ws);
    if (WM.udp != ENET_SOCKET_NULL)
        enet_socket_destroy(WM.udp);
    WM.udp = ENET_SOCKET_NULL;
    WM.on = false;
}

void wnet_menu_refresh(void)
{
    if (!WM.on) return;
    /* Existing hubs send a full list on hello and push changes after that.
       Preserve live invitations and parties, which belong to the current connection.
       Never wait here for a pending connection or discard the visible rows. */
    if (ws_open(&WM.ws) && !*WM.party && !*WM.invite_from && !*WM.invite_to) {
        ws_close(&WM.ws);
        WM.name[0] = '\0';
    }
    WM.ws.retry_at = now_ms();
    WM.last_ping_round = now_ms() - PING_EVERY_MS;
    memset(WM.pinged, 0, sizeof(WM.pinged));
    LbNetLog("World list: refreshing hub, LAN and favourites\n");
}

void wnet_menu_poll(void)
{
    if (!WM.on)
        return;
    ws_maintain(&WM.ws, menu_url());
    if (!ws_open(&WM.ws) && ((WM.party[0] != '\0') || (WM.invite_from[0] != '\0') || (WM.invite_to[0] != '\0')))
    {
        /* the hub forgets a player who drops: so does this end */
        if (WM.party[0] != '\0')
            menu_note("Lost the World List: the party with %s is over.", WM.party);
        WM.party[0] = '\0';
        WM.party_key = 0;
        WM.invite_from[0] = '\0';
        WM.invite_to[0] = '\0';
    }
    if ((WM.invite_to[0] != '\0') && ((int32_t)(now_ms() - WM.invite_to_at) >= 70000))
    {
        /* a hub with parties ends an invite after 60 s; one from before parties never answers */
        menu_note("No answer from %s.", WM.invite_to);
        WM.invite_to[0] = '\0';
    }
    if (ws_open(&WM.ws))
    {
        if (!WM.ws.hello_sent)
        {
            char esc[WNET_NAME_MAX * 6 + 1];
            char msg[512];
            net_json_escape(esc, sizeof(esc), WM.want_name);
            snprintf(msg, sizeof(msg), "{\"t\":\"hello\",\"role\":\"player\",\"name\":\"%s\",\"build\":\"%s\"}", esc, VER_STRING);
            WM.ws.hello_sent = true;
            ws_send(&WM.ws, msg);
        }
        char *text = NULL;
        size_t len;
        while ((len = ws_recv(&WM.ws, &text)) > 0)
            menu_handle(text, len);
        ws_keepalive(&WM.ws);
    }
    const int state = SDL_GetAtomicInt(&WM.ws.state);
    if (ws_open(&WM.ws))
    {
        /* the hub's name for this player, when it isn't the one asked for (the name was taken: " (2)") */
        if ((WM.name[0] != '\0') && (strcmp(WM.name, WM.want_name) != 0))
            snprintf(WM.status, sizeof(WM.status), world_text("World list: %s (you are %s)"), menu_url(), WM.name);
        else
            snprintf(WM.status, sizeof(WM.status), world_text("World list: %s"), menu_url());
    }
    else if ((state == WsS_Connecting) && (WM.ws.fails == 0))
        snprintf(WM.status, sizeof(WM.status), world_text("Connecting to %s..."), menu_url());
    else
        snprintf(WM.status, sizeof(WM.status), world_text("Can't reach %s: trying again"), menu_url());
    menu_pings();
}

const char *wnet_menu_status(void) { return WM.status; }
int wnet_menu_state(void)
{
    if (!WM.on)
        return 2;
    if (ws_open(&WM.ws))
        return 1;
    return ((SDL_GetAtomicInt(&WM.ws.state) == WsS_Connecting) && (WM.ws.fails == 0)) ? 0 : 2;
}
/* Filter only the view. Background pings, deduplication and favourites
 * continue using the original indices. Unblocking is immediately reversible. */
int wnet_menu_server_count(void)
{
    if (!WM.on) return 0;
    int total = WM.server_count;
    if (social.blocks)
        for (int i = 0; i < WM.server_count; ++i)
            if (social_blocked(WM.servers[i].owner)) --total;
    return total;
}

const struct WnetServer *wnet_menu_server(int index)
{
    if (index < 0 || index >= WM.server_count) return NULL;
    if (!social.blocks) return &WM.servers[index];
    for (int i = 0; i < WM.server_count; ++i)
        if (!social_blocked(WM.servers[i].owner) && !index--) return &WM.servers[i];
    return NULL;
}

/* Exercise both World List accessors without running discovery, touching
 * favourites or relying on the title to identify a host. */
int wnet_menu_test_blocks(void)
{
    if (WM.on || !getenv("KFX_RULETEST")) return 0;
    struct WnetServer saved[4];
    memcpy(saved,WM.servers,sizeof(saved));
    const int count = WM.server_count, blocks = social.blocks;
    const struct SocialContact prev = social.blocked[0];
    WM.on = true;
    WM.server_count = 4;
    memset(WM.servers,0,sizeof(saved));
    for (int i = 0; i < 4; ++i)
        read_owner(WM.servers[i].owner,(const unsigned char *)(i == 1 ? "11111111" : i == 3 ? "invalid!" : "CAFE0001"));
    SDL_strlcpy(social.blocked[0].id,"CAFE0001",sizeof(social.blocked[0].id));
    social.blocks = 1;
    int checks = wnet_menu_server_count() == 2 ? 1 : 0;
    if (wnet_menu_server(0) == WM.servers+1 && wnet_menu_server(1) == WM.servers+3 &&
        !*WM.servers[3].owner && !wnet_menu_server(2)) checks |= 2;
    social.blocks = 0;
    if (wnet_menu_server_count() == 4 && wnet_menu_server(2) == WM.servers+2) checks |= 4;
    social.blocked[0] = prev;
    social.blocks = blocks;
    memcpy(WM.servers,saved,sizeof(saved));
    WM.server_count = count;
    WM.on = false;
    return checks;
}

int wnet_menu_name_count(void) { return WM.on ? WM.name_count : 0; }
const char *wnet_menu_name(int i) { return ((i >= 0) && (i < WM.name_count)) ? WM.names[i] : ""; }
int wnet_menu_chat_count(void) { return WM.on ? WM.chat_count : 0; }
const struct WnetChatLine *wnet_menu_chat_line(int i) { return ((i >= 0) && (i < WM.chat_count)) ? &WM.chat[i] : NULL; }
unsigned long wnet_menu_chat_serial(void) { return WM.chat_serial; }

TbBool wnet_menu_connected(void) { return WM.on && ws_open(&WM.ws) && (WM.name[0] != '\0'); }
const char *wnet_menu_my_name(void) { return WM.on ? WM.name : ""; }
const char *wnet_menu_party(void) { return WM.on ? WM.party : ""; }
const char *wnet_menu_invite_from(void) { return WM.on ? WM.invite_from : ""; }
const char *wnet_menu_invite_to(void) { return WM.on ? WM.invite_to : ""; }

void wnet_menu_party_invite(const char *name)
{
    if (!wnet_menu_connected() || (name == NULL) || (name[0] == '\0') || (strcmp(name, WM.name) == 0) ||
        (WM.party[0] != '\0') || (WM.invite_to[0] != '\0'))
        return;
    char esc[WNET_NAME_MAX * 6 + 1];
    net_json_escape(esc, sizeof(esc), name);
    char msg[WNET_NAME_MAX * 6 + 32];
    snprintf(msg, sizeof(msg), "{\"t\":\"invite\",\"to\":\"%s\"}", esc);
    ws_send(&WM.ws, msg);
    snprintf(WM.invite_to, sizeof(WM.invite_to), "%s", name);
    WM.invite_to_at = now_ms();
    menu_note("Invite sent to %s.", name);
}

void wnet_menu_party_answer(TbBool accept)
{
    if (!WM.on || (WM.invite_from[0] == '\0'))
        return;
    char esc[WNET_NAME_MAX * 6 + 1];
    net_json_escape(esc, sizeof(esc), WM.invite_from);
    char msg[WNET_NAME_MAX * 6 + 64];
    snprintf(msg, sizeof(msg), "{\"t\":\"answer\",\"from\":\"%s\",\"accept\":%s}", esc, accept ? "true" : "false");
    ws_send(&WM.ws, msg);
    LbNetLog("World list: this player %s %s's invite\n", accept ? "accepts" : "refuses", WM.invite_from);
    WM.invite_from[0] = '\0';
}

void wnet_menu_party_leave(void)
{
    if (!WM.on || (WM.party[0] == '\0'))
        return;
    ws_send(&WM.ws, "{\"t\":\"leave\"}");
    menu_note("You left the party with %s.", WM.party);
    WM.party[0] = '\0';
    WM.party_key = 0;
}

uint64_t wnet_menu_party_go(const char *server_id)
{
    if (!WM.on || (WM.party[0] == '\0') || (server_id == NULL) || (server_id[0] == '\0'))
        return 0;
    char esc[16 * 6 + 1];
    net_json_escape(esc, sizeof(esc), server_id);
    char msg[sizeof(esc) + 32];
    snprintf(msg, sizeof(msg), "{\"t\":\"go\",\"id\":\"%s\"}", esc);
    ws_send(&WM.ws, msg);
    LbNetLog("World list: this player enters world %s; the party (%s) follows\n", server_id, WM.party);
    const uint64_t key = WM.party_key;
    WM.party[0] = '\0';
    WM.party_key = 0;
    return key;
}

int wnet_menu_party_follow(uint64_t *key)
{
    if (!WM.on || (WM.go_id[0] == '\0'))
        return -1;
    int found = -1;
    for (int i = 0; (i < wnet_menu_server_count()) && (found < 0); i++)
        if (strcmp(wnet_menu_server(i)->id, WM.go_id) == 0)
            found = i;
    if (found < 0)
        menu_note("The world your party entered isn't in this list.");
    else if (key != NULL)
        *key = WM.go_key;
    WM.go_id[0] = '\0';
    WM.go_key = 0;
    return found;
}

void wnet_menu_say(const char *text)
{
    if (!WM.on || (text == NULL) || (text[0] == '\0'))
        return;
    char cut[WNET_TEXT_MAX];
    snprintf(cut, sizeof(cut), "%s", text);
    char esc[WNET_TEXT_MAX * 6 + 1];
    net_json_escape(esc, sizeof(esc), cut);
    char msg[WNET_TEXT_MAX * 6 + 64];
    snprintf(msg, sizeof(msg), "{\"t\":\"say\",\"text\":\"%s\"}", esc);
    ws_send(&WM.ws, msg);
}

/******************************************************************************/
/* A game server, registered with the configured hub and with its own (if it runs one) */
#define REG_MAX 2
static struct {
    TbBool on;
    char title[WNET_TITLE_MAX];
    int port;
    int players, max;
    struct { struct WsClient ws; char url[WNET_URL_MAX]; int sent_players, sent_max; Uint32 last_update; TbBool used; } reg[REG_MAX];
} WS;

/* what a ping on the game port is answered with */
static volatile int status_players = 0, status_max = 0;

static void reg_add(const char *url)
{
    for (int i = 0; i < REG_MAX; i++)
        if (WS.reg[i].used && (strcmp(WS.reg[i].url, url) == 0))
            return;
    for (int i = 0; i < REG_MAX; i++)
    {
        if (WS.reg[i].used)
            continue;
        memset(&WS.reg[i], 0, sizeof(WS.reg[i]));
        WS.reg[i].used = true;
        /* The hub lists the address it sees on this WebSocket. An IPv4 game socket
           cannot accept joins at the machine's IPv6 address. */
        WS.reg[i].ws.ipv4_only = (enet_get_bound_ipv6_port() == 0);
        snprintf(WS.reg[i].url, sizeof(WS.reg[i].url), "%s", url);
        SDL_SetAtomicInt(&WS.reg[i].ws.state, WsS_Idle);
        return;
    }
}

void wnet_server_begin(const char *title, int port)
{
    wnet_server_end();
    memset(&WS, 0, sizeof(WS));
    WS.on = true;
    snprintf(WS.title, sizeof(WS.title), "%s", ((title != NULL) && (title[0] != '\0')) ? title : "Endless world");
    WS.port = port;
    if (wnet_hub_running())
    {
        char own[WNET_URL_MAX];
        snprintf(own, sizeof(own), "ws://127.0.0.1:%d/hub", wnet_hub_port());
        reg_add(own);
    }
    if (world_list_server[0] != '\0')
        reg_add(world_list_server);
    LbNetLog("World list: this server is \"%s\" on port %d\n", WS.title, port);
}

void wnet_server_tick(int players, int max)
{
    status_players = players;
    status_max = max;
    if (!WS.on)
        return;
    WS.players = players;
    WS.max = max;
    for (int i = 0; i < REG_MAX; i++)
    {
        if (!WS.reg[i].used)
            continue;
        struct WsClient *c = &WS.reg[i].ws;
        ws_maintain(c, WS.reg[i].url);
        if (!ws_open(c))
            continue;
        char *text = NULL;
        while (ws_recv(c, &text) > 0)
            ; /* "registered" and "pong": nothing to do */
        if (!ws_open(c))
            continue;
        if (!c->hello_sent)
        {
            char esc[WNET_TITLE_MAX * 6 + 1];
            char msg[512];
            net_json_escape(esc, sizeof(esc), WS.title);
            const char *owner = wnet_listed_owner();
            char build[32];
            if (*owner) snprintf(build,sizeof(build),"%.*s#%.8s",(int)min(14,strcspn(VER_STRING," ")),VER_STRING,owner);
            else SDL_strlcpy(build,VER_STRING,sizeof(build));
            snprintf(msg, sizeof(msg), "{\"t\":\"hello\",\"role\":\"server\",\"title\":\"%s\",\"port\":%d,\"players\":%d,\"max\":%d,\"build\":\"%s\"}",
                esc, WS.port, players, max, build);
            c->hello_sent = true;
            WS.reg[i].sent_players = players;
            WS.reg[i].sent_max = max;
            WS.reg[i].last_update = now_ms();
            ws_send(c, msg);
            continue;
        }
        if ((players != WS.reg[i].sent_players) || (max != WS.reg[i].sent_max) ||
            ((int32_t)(now_ms() - WS.reg[i].last_update) >= SERVER_UPDATE_MS))
        {
            char msg[128];
            snprintf(msg, sizeof(msg), "{\"t\":\"update\",\"players\":%d,\"max\":%d}", players, max);
            WS.reg[i].sent_players = players;
            WS.reg[i].sent_max = max;
            WS.reg[i].last_update = now_ms();
            ws_send(c, msg);
        }
        ws_keepalive(c);
    }
}

void wnet_server_end(void)
{
    if (!WS.on)
        return;
    for (int i = 0; i < REG_MAX; i++)
        if (WS.reg[i].used)
            ws_close(&WS.reg[i].ws);
    WS.on = false;
}

/******************************************************************************/
/* The hub: a WebSocket server over ENet's TCP sockets, polled from the game loop */
#define HUB_CLIENTS_MAX 200
#define HUB_IN_MAX      16384
#define HUB_HISTORY     WNET_CHAT_MAX

enum HubRole { HubR_None = 0, HubR_Player, HubR_Server };

struct HubClient {
    ENetSocket s;
    TbBool used;
    TbBool upgraded;
    TbBool closing;
    char ip[WNET_HOST_MAX];
    unsigned char in[HUB_IN_MAX];
    size_t inlen;
    unsigned char *out;
    size_t outlen, outcap;
    int role;
    char name[WNET_NAME_MAX];
    char id[16];
    char title[WNET_TITLE_MAX];
    char host[WNET_HOST_MAX];
    int port, players, max;
    char build[24];
    Uint32 say_times[5];
    int say_pos;
    Uint32 accepted;          /* when it connected: the handshake must come within HUB_HANDSHAKE_MS */
    /* a player's party (2026-11-09) */
    int uid;                  /* its number on this hub, never reused: parties and invites refer to it */
    int party;                /* the other player in its party (0: none) */
    uint64_t party_key;       /* the party's key (co-op: both give it to the world they enter) */
    int invite_to;            /* the player it invited, until they answer (0: none) */
    int invite_from;          /* the player whose invite it is answering (0: none) */
    Uint32 invite_at;         /* when that invite came */
    Uint32 invite_times[5];   /* at most 5 invites in any 10 s */
    int invite_pos;
    Uint32 rate_at;           /* its messages in the second from rate_at (at most HUB_RATE_MAX) */
    int rate_n;
};
#define HUB_HANDSHAKE_MS 10000
/* Abuse limits (audit 2026-11-21: an upgraded connection that never said hello kept its slot for good, one address
   could take all 200 slots, messages were not limited, and every hello or drop sent the names list to everyone) */
#define HUB_HELLO_MS 15000      /* an upgraded connection must say hello (player or server) within this */
#define HUB_PER_IP_MAX 8        /* connections from one address (this machine itself: no limit) */
#define HUB_RATE_MAX 30         /* messages a second from one connection; more and it is let go */
#define HUB_INVITE_MS 60000     /* an invite nobody answers ends after this */
#define HUB_OUT_MAX (1u << 20)  /* a client that doesn't read is let go past this */

/** Control characters (and DEL) become spaces: names, chat and titles are shown as text, and each control character
 *  took 6 bytes in JSON. */
static void hub_clean(char *s)
{
    for (; *s != '\0'; s++)
        if (((unsigned char)*s < 0x20) || ((unsigned char)*s == 0x7F))
            *s = ' ';
}

static struct {
    TbBool on;
    int port;
    ENetSocket listen;
    struct HubClient c[HUB_CLIENTS_MAX];
    struct { char name[WNET_NAME_MAX]; char text[WNET_TEXT_MAX]; long long time; } history[HUB_HISTORY];
    int history_count;
    TbBool servers_dirty;
    Uint32 servers_sent;
    TbBool names_dirty;       /* the names list goes out at most once a second */
    Uint32 names_sent;
    int next_id;
    int next_uid;
} H;

TbBool wnet_hub_running(void) { return H.on; }
int wnet_hub_port(void) { return H.port; }

/* SHA-1 (for the handshake's Sec-WebSocket-Accept) */
struct Sha1 { uint32_t h[5]; uint64_t len; unsigned char buf[64]; size_t blen; };
static uint32_t rol32(uint32_t v, int n) { return (v << n) | (v >> (32 - n)); }
static void sha1_block(struct Sha1 *s, const unsigned char *p)
{
    uint32_t w[80];
    for (int i = 0; i < 16; i++)
        w[i] = ((uint32_t)p[4 * i] << 24) | ((uint32_t)p[4 * i + 1] << 16) | ((uint32_t)p[4 * i + 2] << 8) | p[4 * i + 3];
    for (int i = 16; i < 80; i++)
        w[i] = rol32(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    uint32_t a = s->h[0], b = s->h[1], c = s->h[2], d = s->h[3], e = s->h[4];
    for (int i = 0; i < 80; i++)
    {
        uint32_t f, k;
        if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999u; }
        else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1u; }
        else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDCu; }
        else { f = b ^ c ^ d; k = 0xCA62C1D6u; }
        const uint32_t t = rol32(a, 5) + f + e + k + w[i];
        e = d; d = c; c = rol32(b, 30); b = a; a = t;
    }
    s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d; s->h[4] += e;
}
static void sha1(const unsigned char *data, size_t len, unsigned char out[20])
{
    struct Sha1 s = {{0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u}, 0, {0}, 0};
    s.len = (uint64_t)len * 8;
    while (len >= 64) { sha1_block(&s, data); data += 64; len -= 64; }
    unsigned char tail[128] = {0};
    memcpy(tail, data, len);
    tail[len] = 0x80;
    const size_t tl = (len < 56) ? 64 : 128;
    for (int i = 0; i < 8; i++)
        tail[tl - 1 - i] = (unsigned char)(s.len >> (8 * i));
    sha1_block(&s, tail);
    if (tl == 128)
        sha1_block(&s, tail + 64);
    for (int i = 0; i < 5; i++)
    {
        out[4 * i] = (unsigned char)(s.h[i] >> 24);
        out[4 * i + 1] = (unsigned char)(s.h[i] >> 16);
        out[4 * i + 2] = (unsigned char)(s.h[i] >> 8);
        out[4 * i + 3] = (unsigned char)s.h[i];
    }
}
static void base64(const unsigned char *in, size_t len, char *out)
{
    static const char tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t o = 0;
    for (size_t i = 0; i < len; i += 3)
    {
        const uint32_t v = ((uint32_t)in[i] << 16) | ((i + 1 < len) ? (uint32_t)in[i + 1] << 8 : 0) | ((i + 2 < len) ? in[i + 2] : 0);
        out[o++] = tbl[(v >> 18) & 63];
        out[o++] = tbl[(v >> 12) & 63];
        out[o++] = (i + 1 < len) ? tbl[(v >> 6) & 63] : '=';
        out[o++] = (i + 2 < len) ? tbl[v & 63] : '=';
    }
    out[o] = '\0';
}

static void hub_queue(struct HubClient *c, const void *data, size_t len)
{
    if (c->closing && !c->upgraded)
        return;
    if (c->outlen + len > c->outcap)
    {
        size_t cap = (c->outcap == 0) ? 4096 : c->outcap;
        while (cap < c->outlen + len)
            cap *= 2;
        if (cap > HUB_OUT_MAX)
        {
            c->closing = true; /* a client that doesn't read: let it go */
            return;
        }
        unsigned char *nb = (unsigned char *)realloc(c->out, cap);
        if (nb == NULL)
        {
            c->closing = true;
            return;
        }
        c->out = nb;
        c->outcap = cap;
    }
    memcpy(c->out + c->outlen, data, len);
    c->outlen += len;
}

/** A text frame (servers send unmasked). */
static void hub_send_text(struct HubClient *c, const char *text)
{
    if (!c->used || !c->upgraded)
        return;
    const size_t len = strlen(text);
    unsigned char hdr[10];
    size_t hl = 0;
    hdr[hl++] = 0x81;
    if (len < 126)
        hdr[hl++] = (unsigned char)len;
    else if (len < 65536)
    {
        hdr[hl++] = 126;
        hdr[hl++] = (unsigned char)(len >> 8);
        hdr[hl++] = (unsigned char)len;
    } else
    {
        hdr[hl++] = 127;
        for (int i = 7; i >= 0; i--)
            hdr[hl++] = (unsigned char)((uint64_t)len >> (8 * i));
    }
    hub_queue(c, hdr, hl);
    hub_queue(c, text, len);
}

static void hub_send_names_all(void);
static void hub_party_gone(struct HubClient *c);

/* A text message that comes in several frames is put together here, one at a time for the whole hub (the buffer is
   shared): hub_msg_of is the client whose message is under way. Before 2026-11-13 nothing said whose it was, so one
   client's continuation frame was added to another's unfinished message and handled as its own. */
static unsigned char hub_msg[HUB_IN_MAX];
static size_t hub_msglen;
static const struct HubClient *hub_msg_of;

static void hub_drop(struct HubClient *c)
{
    if (!c->used)
        return;
    if (hub_msg_of == c)
    {
        hub_msg_of = NULL; /* its unfinished message goes with it: the slot's next client must not inherit it */
        hub_msglen = 0;
    }
    const int role = c->role;
    if (role == HubR_Player)
        hub_party_gone(c); /* its party and its invites end */
    enet_socket_destroy(c->s);
    free(c->out);
    memset(c, 0, sizeof(*c));
    c->s = ENET_SOCKET_NULL;
    if (role == HubR_Server)
        H.servers_dirty = true;
    else if (role == HubR_Player)
        H.names_dirty = true; /* everyone else's names box (within a second) */
}

static size_t json_esc(char *dst, size_t size, const char *src)
{
    net_json_escape(dst, size, src);
    return strlen(dst);
}

/** The servers list as JSON. */
static char *hub_servers_json(void)
{
    const size_t cap = 256 + (size_t)HUB_CLIENTS_MAX * 512;
    char *buf = (char *)malloc(cap);
    if (buf == NULL)
        return NULL;
    size_t o = (size_t)snprintf(buf, cap, "{\"t\":\"servers\",\"list\":[");
    TbBool first = true;
    for (int i = 0; i < HUB_CLIENTS_MAX; i++)
    {
        const struct HubClient *c = &H.c[i];
        if (!c->used || (c->role != HubR_Server))
            continue;
        char title[WNET_TITLE_MAX * 6 + 1], host[WNET_HOST_MAX * 6 + 1], build[24 * 6 + 1];
        json_esc(title, sizeof(title), c->title);
        json_esc(host, sizeof(host), c->host);
        json_esc(build, sizeof(build), c->build);
        o += (size_t)snprintf(buf + o, cap - o, "%s{\"id\":\"%s\",\"title\":\"%s\",\"host\":\"%s\",\"port\":%d,\"players\":%d,\"max\":%d,\"build\":\"%s\"}",
            first ? "" : ",", c->id, title, host, c->port, c->players, c->max, build);
        first = false;
        if (o >= cap - 600)
            break;
    }
    snprintf(buf + o, cap - o, "]}");
    return buf;
}

static void hub_send_servers(struct HubClient *to)
{
    char *json = hub_servers_json();
    if (json == NULL)
        return;
    if (to != NULL)
        hub_send_text(to, json);
    else
        for (int i = 0; i < HUB_CLIENTS_MAX; i++)
            if (H.c[i].used && (H.c[i].role == HubR_Player))
                hub_send_text(&H.c[i], json);
    free(json);
}

static void hub_send_names_all(void)
{
    char *buf = (char *)malloc(64 + (size_t)HUB_CLIENTS_MAX * (WNET_NAME_MAX * 6 + 4));
    if (buf == NULL)
        return;
    size_t o = (size_t)sprintf(buf, "{\"t\":\"names\",\"list\":[");
    TbBool first = true;
    for (int i = 0; i < HUB_CLIENTS_MAX; i++)
    {
        if (!H.c[i].used || (H.c[i].role != HubR_Player))
            continue;
        char esc[WNET_NAME_MAX * 6 + 1];
        json_esc(esc, sizeof(esc), H.c[i].name);
        o += (size_t)sprintf(buf + o, "%s\"%s\"", first ? "" : ",", esc);
        first = false;
    }
    sprintf(buf + o, "]}");
    for (int i = 0; i < HUB_CLIENTS_MAX; i++)
        if (H.c[i].used && (H.c[i].role == HubR_Player))
            hub_send_text(&H.c[i], buf);
    free(buf);
}

static TbBool hub_name_taken(const char *name, const struct HubClient *except)
{
    for (int i = 0; i < HUB_CLIENTS_MAX; i++)
        if (H.c[i].used && (&H.c[i] != except) && (H.c[i].role == HubR_Player) && (strcmp(H.c[i].name, name) == 0))
            return true;
    return false;
}

static int hub_count(int role)
{
    int n = 0;
    for (int i = 0; i < HUB_CLIENTS_MAX; i++)
        if (H.c[i].used && (H.c[i].role == role))
            n++;
    return n;
}

/* Parties: the hub relays invites between players in the menu and keeps who is in whose party. */
static struct HubClient *hub_player_uid(int uid)
{
    for (int i = 0; (i < HUB_CLIENTS_MAX) && (uid != 0); i++)
        if (H.c[i].used && (H.c[i].role == HubR_Player) && (H.c[i].uid == uid))
            return &H.c[i];
    return NULL;
}

static struct HubClient *hub_player_named(const char *name)
{
    for (int i = 0; (i < HUB_CLIENTS_MAX) && (name[0] != '\0'); i++)
        if (H.c[i].used && (H.c[i].role == HubR_Player) && (strcmp(H.c[i].name, name) == 0))
            return &H.c[i];
    return NULL;
}

/** {"t":"<t>","<k1>":"<v1>"} or, with k2, {"t":"<t>","<k1>":"<v1>","<k2>":"<v2>"}. */
static void hub_send_kv(struct HubClient *c, const char *t, const char *k1, const char *v1, const char *k2, const char *v2)
{
    char e1[WNET_NAME_MAX * 6 + 1], e2[WNET_NAME_MAX * 6 + 1];
    json_esc(e1, sizeof(e1), v1);
    char out[96 + sizeof(e1) + sizeof(e2)];
    if (k2 != NULL)
    {
        json_esc(e2, sizeof(e2), v2);
        snprintf(out, sizeof(out), "{\"t\":\"%s\",\"%s\":\"%s\",\"%s\":\"%s\"}", t, k1, e1, k2, e2);
    } else
        snprintf(out, sizeof(out), "{\"t\":\"%s\",\"%s\":\"%s\"}", t, k1, e1);
    hub_send_text(c, out);
}

/** c's invite (if it has one out) is withdrawn: its player's question closes. */
static void hub_invite_cancel_out(struct HubClient *c)
{
    struct HubClient *d = hub_player_uid(c->invite_to);
    c->invite_to = 0;
    if ((d != NULL) && (d->invite_from == c->uid))
    {
        d->invite_from = 0;
        hub_send_kv(d, "invite_off", "from", c->name, NULL, NULL);
    }
}

/** The invite c is answering (if any) fails with `result` for its sender; c's question closes if tell_c. */
static void hub_invite_fail_in(struct HubClient *c, const char *result, TbBool tell_c)
{
    struct HubClient *s = hub_player_uid(c->invite_from);
    c->invite_from = 0;
    if (s == NULL)
        return;
    if (tell_c)
        hub_send_kv(c, "invite_off", "from", s->name, NULL, NULL);
    if (s->invite_to == c->uid)
    {
        s->invite_to = 0;
        hub_send_kv(s, "invite_result", "to", c->name, "result", result);
    }
}

static void hub_party_form(struct HubClient *a, struct HubClient *b)
{
    /* every other invite either of them has open ends */
    for (int k = 0; k < 2; k++)
    {
        struct HubClient *p = (k == 0) ? a : b;
        struct HubClient *q = (k == 0) ? b : a;
        if (p->invite_to == q->uid)
            p->invite_to = 0;
        else
            hub_invite_cancel_out(p);
        if (p->invite_from == q->uid)
            p->invite_from = 0;
        else
            hub_invite_fail_in(p, "in_party", true);
    }
    a->party = b->uid;
    b->party = a->uid;
    /* the party's key: only these two games get it; the world they enter pairs the two logins that bring it */
    uint64_t key = 0;
    while (key == 0)
        netsec_random(&key, sizeof(key));
    a->party_key = key;
    b->party_key = key;
    char hex[20];
    snprintf(hex, sizeof(hex), "%016llx", (unsigned long long)key);
    hub_send_kv(a, "party", "with", b->name, "key", hex);
    hub_send_kv(b, "party", "with", a->name, "key", hex);
    LbNetLog("World list hub: %s and %s are a party\n", a->name, b->name);
}

/** c's party (if any) ends; the other player hears why ("left": c left it, "gone": c left the menu). */
static void hub_party_end(struct HubClient *c, const char *why)
{
    struct HubClient *p = hub_player_uid(c->party);
    c->party = 0;
    c->party_key = 0;
    if ((p == NULL) || (p->party != c->uid))
        return;
    p->party = 0;
    p->party_key = 0;
    char e[WNET_NAME_MAX * 6 + 1];
    json_esc(e, sizeof(e), c->name);
    char out[sizeof(e) + 64];
    snprintf(out, sizeof(out), "{\"t\":\"party\",\"with\":\"\",\"name\":\"%s\",\"why\":\"%s\"}", e, why);
    hub_send_text(p, out);
    LbNetLog("World list hub: the party of %s and %s is over (%s)\n", c->name, p->name, why);
}

static void hub_party_gone(struct HubClient *c)
{
    hub_party_end(c, "gone");
    hub_invite_cancel_out(c);
    hub_invite_fail_in(c, "gone", false);
}

static TbBool hub_invite_allowed(struct HubClient *c)
{
    const Uint32 now = now_ms();
    if ((c->invite_times[c->invite_pos] != 0) && ((int32_t)(now - c->invite_times[c->invite_pos]) < 10000))
        return false;
    c->invite_times[c->invite_pos] = (now == 0) ? 1 : now;
    c->invite_pos = (c->invite_pos + 1) % 5;
    return true;
}

static void hub_party_message(struct HubClient *c, const char *t, const VALUE *msg)
{
    if (strcmp(t, "invite") == 0)
    {
        if (!hub_invite_allowed(c))
            return;
        char to[WNET_NAME_MAX];
        json_copy(to, sizeof(to), msg, "to");
        struct HubClient *d = hub_player_named(to);
        if ((d == NULL) || (d == c))
            hub_send_kv(c, "invite_result", "to", to, "result", "gone");
        else if (c->party != 0)
            hub_send_kv(c, "invite_result", "to", to, "result", "you_in_party");
        else if (d->party != 0)
            hub_send_kv(c, "invite_result", "to", to, "result", "in_party");
        else if (d->invite_to == c->uid)
            hub_party_form(d, c); /* they had invited c: both want it */
        else if ((d->invite_from != 0) && (d->invite_from != c->uid))
            hub_send_kv(c, "invite_result", "to", to, "result", "busy");
        else
        {
            if (c->invite_to != d->uid)
                hub_invite_cancel_out(c); /* one invite out at a time */
            c->invite_to = d->uid;
            d->invite_from = c->uid;
            d->invite_at = now_ms();
            hub_send_kv(d, "invite", "from", c->name, NULL, NULL);
            LbNetLog("World list hub: %s invites %s to a party\n", c->name, d->name);
        }
    } else if (strcmp(t, "answer") == 0)
    {
        char from[WNET_NAME_MAX];
        json_copy(from, sizeof(from), msg, "from");
        struct HubClient *s = hub_player_named(from);
        const VALUE *acc = value_dict_get(msg, "accept");
        const TbBool accept = (value_type(acc) == VALUE_BOOL) && value_bool(acc);
        if ((s == NULL) || (c->invite_from != s->uid))
            return; /* no such invite (any more) */
        c->invite_from = 0;
        if (s->invite_to == c->uid)
            s->invite_to = 0;
        if (!accept)
            hub_send_kv(s, "invite_result", "to", c->name, "result", "refused");
        else if ((s->party == 0) && (c->party == 0))
            hub_party_form(s, c);
    } else if (strcmp(t, "leave") == 0)
    {
        if (c->party != 0)
        {
            hub_party_end(c, "left");
            hub_send_text(c, "{\"t\":\"party\",\"with\":\"\"}");
        }
    } else if (strcmp(t, "go") == 0)
    {
        /* c enters a world: its partner is told to follow, and the party is over here (both leave the menu) */
        struct HubClient *p = hub_player_uid(c->party);
        char id[16];
        json_copy(id, sizeof(id), msg, "id");
        if ((p != NULL) && (p->party == c->uid) && (id[0] != '\0'))
        {
            hub_send_kv(p, "go", "name", c->name, "id", id);
            LbNetLog("World list hub: the party of %s and %s enters world %s\n", c->name, p->name, id);
            p->party = 0;
            p->party_key = 0;
            c->party = 0;
            c->party_key = 0;
        }
    }
}

static void hub_handle(struct HubClient *c, const char *text, size_t len)
{
    {
        const Uint32 now = now_ms();
        if ((c->rate_at == 0) || ((int32_t)(now - c->rate_at) >= 1000))
        {
            c->rate_at = (now != 0) ? now : 1;
            c->rate_n = 0;
        }
        if (++c->rate_n > HUB_RATE_MAX)
        {
            c->closing = true; /* (its messages are not read any more; it goes once its replies are out) */
            return;
        }
    }
    VALUE msg = {0};
    if (json_dom_parse(text, len, NULL, 0, &msg, NULL) != 0)
    {
        value_fini(&msg);
        return;
    }
    const char *t = value_string(value_dict_get(&msg, "t"));
    if (t == NULL)
        t = "";
    if (strcmp(t, "ping") == 0)
    {
        hub_send_text(c, "{\"t\":\"pong\"}");
    } else if ((strcmp(t, "hello") == 0) && (c->role == HubR_None))
    {
        const char *role = value_string(value_dict_get(&msg, "role"));
        if ((role != NULL) && (strcmp(role, "player") == 0))
        {
            if (hub_count(HubR_Player) >= WNET_NAMES_MAX)
            {
                hub_send_text(c, "{\"t\":\"error\",\"reason\":\"the menu is full\"}");
                c->closing = true;
            } else
            {
                char want[WNET_NAME_MAX];
                json_copy(want, sizeof(want), &msg, "name");
                hub_clean(want);
                if (want[0] == '\0')
                    snprintf(want, sizeof(want), "Keeper");
                snprintf(c->name, sizeof(c->name), "%s", want);
                for (int k = 2; hub_name_taken(c->name, c) && (k < 1000); k++)
                {
                    char suffix[8];
                    snprintf(suffix, sizeof(suffix), " (%d)", k);
                    snprintf(c->name, sizeof(c->name), "%.*s%s", (int)(WNET_NAME_MAX - 1 - strlen(suffix)), want, suffix);
                }
                json_copy(c->build, sizeof(c->build), &msg, "build");
                c->role = HubR_Player;
                c->uid = ++H.next_uid;
                char esc[WNET_NAME_MAX * 6 + 1];
                json_esc(esc, sizeof(esc), c->name);
                char out[256];
                snprintf(out, sizeof(out), "{\"t\":\"welcome\",\"name\":\"%s\"}", esc);
                hub_send_text(c, out);
                hub_send_servers(c);
                H.names_dirty = true; /* the newcomer's names, and everyone else's update (within a second) */
                /* history */
                char *hist = (char *)malloc(64 + (size_t)HUB_HISTORY * ((WNET_NAME_MAX + WNET_TEXT_MAX) * 6 + 48));
                if (hist != NULL)
                {
                    size_t o = (size_t)sprintf(hist, "{\"t\":\"history\",\"lines\":[");
                    for (int i = 0; i < H.history_count; i++)
                    {
                        char n[WNET_NAME_MAX * 6 + 1], x[WNET_TEXT_MAX * 6 + 1];
                        json_esc(n, sizeof(n), H.history[i].name);
                        json_esc(x, sizeof(x), H.history[i].text);
                        o += (size_t)sprintf(hist + o, "%s{\"name\":\"%s\",\"text\":\"%s\",\"time\":%lld}", (i == 0) ? "" : ",", n, x, H.history[i].time);
                    }
                    sprintf(hist + o, "]}");
                    hub_send_text(c, hist);
                    free(hist);
                }
                LbNetLog("World list hub: %s is in the menu (%s)\n", c->name, c->ip);
            }
        } else if ((role != NULL) && (strcmp(role, "server") == 0))
        {
            if (hub_count(HubR_Server) >= WNET_SERVERS_MAX)
            {
                hub_send_text(c, "{\"t\":\"error\",\"reason\":\"the list is full\"}");
                c->closing = true;
            } else
            {
                c->role = HubR_Server;
                snprintf(c->id, sizeof(c->id), "s%d", ++H.next_id);
                json_copy(c->title, sizeof(c->title), &msg, "title"); hub_clean(c->title);
                json_copy(c->build, sizeof(c->build), &msg, "build");
                c->port = json_int(&msg, "port", 5556);
                c->players = json_int(&msg, "players", 0);
                c->max = json_int(&msg, "max", 0);
                char given[WNET_HOST_MAX];
                json_copy(given, sizeof(given), &msg, "host");
                if (given[0] != '\0')
                    snprintf(c->host, sizeof(c->host), "%s", given);
                else if ((strncmp(c->ip, "127.", 4) == 0) || (strcmp(c->ip, "::1") == 0))
                    c->host[0] = '\0'; /* on the hub's own machine: players use the hub's address */
                else
                    snprintf(c->host, sizeof(c->host), "%s", c->ip);
                char esc[WNET_HOST_MAX * 6 + 1];
                json_esc(esc, sizeof(esc), c->host);
                char out[256];
                snprintf(out, sizeof(out), "{\"t\":\"registered\",\"id\":\"%s\",\"host\":\"%s\"}", c->id, esc);
                hub_send_text(c, out);
                H.servers_dirty = true;
                LbNetLog("World list hub: server \"%s\" registered from %s, port %d\n", c->title, c->ip, c->port);
            }
        }
    } else if ((strcmp(t, "update") == 0) && (c->role == HubR_Server))
    {
        if (value_dict_get(&msg, "players") != NULL)
            c->players = json_int(&msg, "players", c->players);
        if (value_dict_get(&msg, "max") != NULL)
            c->max = json_int(&msg, "max", c->max);
        if (value_dict_get(&msg, "title") != NULL)
        {
            json_copy(c->title, sizeof(c->title), &msg, "title");
            hub_clean(c->title);
        }
        H.servers_dirty = true;
    } else if (((strcmp(t, "invite") == 0) || (strcmp(t, "answer") == 0) || (strcmp(t, "leave") == 0) || (strcmp(t, "go") == 0))
        && (c->role == HubR_Player))
    {
        hub_party_message(c, t, &msg);
    } else if ((strcmp(t, "say") == 0) && (c->role == HubR_Player))
    {
        /* at most 5 lines in any 5 s */
        const Uint32 now = now_ms();
        if ((c->say_times[c->say_pos] == 0) || ((int32_t)(now - c->say_times[c->say_pos]) >= 5000))
        {
            c->say_times[c->say_pos] = (now == 0) ? 1 : now;
            c->say_pos = (c->say_pos + 1) % 5;
            char text_cut[WNET_TEXT_MAX];
            json_copy(text_cut, sizeof(text_cut), &msg, "text");
            hub_clean(text_cut);
            if (text_cut[0] != '\0')
            {
                if (H.history_count == HUB_HISTORY)
                {
                    memmove(&H.history[0], &H.history[1], sizeof(H.history[0]) * (HUB_HISTORY - 1));
                    H.history_count--;
                }
                const long long tm = (long long)time(NULL);
                snprintf(H.history[H.history_count].name, WNET_NAME_MAX, "%s", c->name);
                snprintf(H.history[H.history_count].text, WNET_TEXT_MAX, "%s", text_cut);
                H.history[H.history_count].time = tm;
                H.history_count++;
                char n[WNET_NAME_MAX * 6 + 1], x[WNET_TEXT_MAX * 6 + 1];
                json_esc(n, sizeof(n), c->name);
                json_esc(x, sizeof(x), text_cut);
                char out[sizeof(n) + sizeof(x) + 64];
                snprintf(out, sizeof(out), "{\"t\":\"chat\",\"name\":\"%s\",\"text\":\"%s\",\"time\":%lld}", n, x, tm);
                for (int i = 0; i < HUB_CLIENTS_MAX; i++)
                    if (H.c[i].used && (H.c[i].role == HubR_Player))
                        hub_send_text(&H.c[i], out);
            }
        }
    }
    value_fini(&msg);
}

/** The HTTP upgrade. */
static void hub_handshake(struct HubClient *c)
{
    c->in[c->inlen] = '\0';
    char *end = strstr((char *)c->in, "\r\n\r\n");
    if (end == NULL)
    {
        if (c->inlen >= HUB_IN_MAX - 1)
            c->closing = true;
        return;
    }
    const size_t used = (size_t)(end + 4 - (char *)c->in);
    char key[128] = {0};
    for (char *line = (char *)c->in; line < end; )
    {
        char *eol = strstr(line, "\r\n");
        if (eol == NULL)
            break;
        if ((eol - line > 18) && (SDL_strncasecmp(line, "Sec-WebSocket-Key:", 18) == 0))
        {
            char *v = line + 18;
            while (*v == ' ')
                v++;
            const size_t n = (size_t)(eol - v);
            if (n < sizeof(key))
            {
                memcpy(key, v, n);
                key[n] = '\0';
            }
        }
        line = eol + 2;
    }
    if (key[0] == '\0')
    {
        const char *page = "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nConnection: close\r\nContent-Length: 34\r\n\r\nKeeperFX world list hub (/hub)\r\n\r\n";
        hub_queue(c, page, strlen(page));
        c->closing = true;
        c->inlen = 0;
        return;
    }
    char cat[200];
    snprintf(cat, sizeof(cat), "%s258EAFA5-E914-47DA-95CA-C5AB0DC85B11", key);
    unsigned char digest[20];
    sha1((const unsigned char *)cat, strlen(cat), digest);
    char accept[40];
    base64(digest, sizeof(digest), accept);
    char resp[256];
    snprintf(resp, sizeof(resp), "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: %s\r\n\r\n", accept);
    hub_queue(c, resp, strlen(resp));
    c->upgraded = true;
    memmove(c->in, c->in + used, c->inlen - used);
    c->inlen -= used;
}

/** Whole frames in the input; text ones go to hub_handle. */
static void hub_frames(struct HubClient *c)
{
    for (;;)
    {
        if (c->inlen < 2)
            return;
        const unsigned char *p = c->in;
        const int fin = (p[0] & 0x80) != 0, op = p[0] & 0x0F, masked = (p[1] & 0x80) != 0;
        uint64_t len = p[1] & 0x7F;
        size_t hl = 2;
        if (len == 126)
        {
            if (c->inlen < 4)
                return;
            len = ((uint64_t)p[2] << 8) | p[3];
            hl = 4;
        } else if (len == 127)
        {
            if (c->inlen < 10)
                return;
            len = 0;
            for (int i = 0; i < 8; i++)
                len = (len << 8) | p[2 + i];
            hl = 10;
        }
        if (len > HUB_IN_MAX - 16)
        {
            c->closing = true;
            return;
        }
        const size_t mk = masked ? 4 : 0;
        if (c->inlen < hl + mk + len)
            return;
        unsigned char *payload = c->in + hl + mk;
        if (masked)
            for (size_t i = 0; i < len; i++)
                payload[i] ^= p[hl + (i & 3)];
        if (op == 0x8)
        {
            const unsigned char close_frame[2] = {0x88, 0x00};
            hub_queue(c, close_frame, 2);
            c->closing = true;
        } else if (op == 0x9)
        {
            unsigned char hdr[2] = {0x8A, (unsigned char)((len < 126) ? len : 0)};
            if (len < 126)
            {
                hub_queue(c, hdr, 2);
                hub_queue(c, payload, (size_t)len);
            }
        } else if ((op == 0x1) || (op == 0x0))
        {
            if (op == 0x1)
            {
                /* a new message: it is this client's (an unfinished one of anybody's is given up) */
                hub_msglen = 0;
                hub_msg_of = c;
            }
            /* a continuation is a part only of this client's own message under way */
            if (hub_msg_of == c)
            {
                if (hub_msglen + len < sizeof(hub_msg))
                {
                    memcpy(hub_msg + hub_msglen, payload, (size_t)len);
                    hub_msglen += (size_t)len;
                }
                if (fin)
                {
                    const size_t whole = hub_msglen;
                    hub_msg[whole] = '\0';
                    hub_msg_of = NULL;
                    hub_msglen = 0;
                    hub_handle(c, (const char *)hub_msg, whole);
                }
            }
        }
        const size_t used = hl + mk + (size_t)len;
        if (!c->used)
            return; /* dropped while handling */
        memmove(c->in, c->in + used, c->inlen - used);
        c->inlen -= used;
    }
}

TbBool wnet_hub_start(int port)
{
    wnet_hub_stop();
    memset(&H, 0, sizeof(H));
    hub_msg_of = NULL;
    hub_msglen = 0;
    for (int i = 0; i < HUB_CLIENTS_MAX; i++)
        H.c[i].s = ENET_SOCKET_NULL;
    H.listen = enet_socket_create(ENET_ADDRESS_TYPE_IPV4, ENET_SOCKET_TYPE_STREAM);
    if (H.listen == ENET_SOCKET_NULL)
    {
        LbNetLog("World list hub: no socket\n");
        return false;
    }
    enet_socket_set_option(H.listen, ENET_SOCKOPT_REUSEADDR, 1);
    enet_socket_set_option(H.listen, ENET_SOCKOPT_NONBLOCK, 1);
    ENetAddress addr;
    enet_address_build_any(&addr, ENET_ADDRESS_TYPE_IPV4);
    addr.port = (enet_uint16)port;
    if ((enet_socket_bind(H.listen, &addr) < 0) || (enet_socket_listen(H.listen, 16) < 0))
    {
        LbNetLog("World list hub: can't listen on port %d\n", port);
        enet_socket_destroy(H.listen);
        H.listen = ENET_SOCKET_NULL;
        return false;
    }
    H.on = true;
    H.port = port;
    LbNetLog("World list hub: listening on port %d\n", port);
    port_forward_set_tcp_mapping((uint16_t)port); /* players elsewhere connect to it by this server's address */
    return true;
}

void wnet_hub_stop(void)
{
    if (!H.on)
        return;
    for (int i = 0; i < HUB_CLIENTS_MAX; i++)
        if (H.c[i].used)
        {
            enet_socket_destroy(H.c[i].s);
            free(H.c[i].out);
        }
    enet_socket_destroy(H.listen);
    memset(&H, 0, sizeof(H));
    H.listen = ENET_SOCKET_NULL;
    port_forward_set_tcp_mapping(0);
}

/** The address alone: no port (a.b.c.d:port, [v6]:port) and no IPv4-mapped prefix (::ffff:a.b.c.d). */
static void hub_bare_ip(char *ip)
{
    if (ip[0] == '[')
    {
        char *close = strchr(ip, ']');
        if (close != NULL)
            *close = '\0';
        memmove(ip, ip + 1, strlen(ip + 1) + 1);
    }
    if (strncmp(ip, "::ffff:", 7) == 0)
        memmove(ip, ip + 7, strlen(ip + 7) + 1);
    char *colon = strchr(ip, ':');
    if ((colon != NULL) && (strchr(colon + 1, ':') == NULL))
        *colon = '\0'; /* one colon: IPv4 with a port */
}

void wnet_hub_poll(void)
{
    if (!H.on)
        return;
    /* new connections */
    for (;;)
    {
        ENetAddress from;
        ENetSocket s = enet_socket_accept(H.listen, &from);
        if (s == ENET_SOCKET_NULL)
            break;
        int slot = -1;
        for (int i = 0; (i < HUB_CLIENTS_MAX) && (slot < 0); i++)
            if (!H.c[i].used)
                slot = i;
        if (slot < 0)
        {
            enet_socket_destroy(s);
            continue;
        }
        char ip[WNET_HOST_MAX];
        enet_address_get_host_ip(&from, ip, sizeof(ip));
        hub_bare_ip(ip);
        if ((strcmp(ip, "127.0.0.1") != 0) && (strcmp(ip, "::1") != 0))
        {
            int same = 0;
            for (int i = 0; i < HUB_CLIENTS_MAX; i++)
                if (H.c[i].used && (strcmp(H.c[i].ip, ip) == 0))
                    same++;
            if (same >= HUB_PER_IP_MAX)
            {
                enet_socket_destroy(s);
                continue;
            }
        }
        enet_socket_set_option(s, ENET_SOCKOPT_NONBLOCK, 1);
        struct HubClient *c = &H.c[slot];
        memset(c, 0, sizeof(*c));
        c->s = s;
        c->used = true;
        c->accepted = now_ms();
        snprintf(c->ip, sizeof(c->ip), "%s", ip);
    }
    for (int i = 0; i < HUB_CLIENTS_MAX; i++)
    {
        struct HubClient *c = &H.c[i];
        if (!c->used)
            continue;
        /* out */
        while (c->outlen > 0)
        {
            ENetBuffer b = {.data = c->out, .dataLength = c->outlen};
            const int n = enet_socket_send(c->s, NULL, &b, 1);
            if (n < 0)
            {
                hub_drop(c);
                break;
            }
            if (n == 0)
                break;
            memmove(c->out, c->out + n, c->outlen - (size_t)n);
            c->outlen -= (size_t)n;
        }
        if (!c->used)
            continue;
        if (!c->upgraded && ((int32_t)(now_ms() - c->accepted) >= HUB_HANDSHAKE_MS))
        {
            hub_drop(c); /* connected and said nothing useful: its slot goes to someone else */
            continue;
        }
        if (c->upgraded && (c->role == HubR_None) && ((int32_t)(now_ms() - c->accepted) >= HUB_HELLO_MS))
        {
            hub_drop(c); /* a WebSocket that never said who it is */
            continue;
        }
        if (c->closing)
        {
            if (c->outlen == 0)
                hub_drop(c);
            continue;
        }
        /* in */
        for (;;)
        {
            enet_uint32 wait = ENET_SOCKET_WAIT_RECEIVE;
            if ((enet_socket_wait(c->s, &wait, 0) < 0) || !(wait & ENET_SOCKET_WAIT_RECEIVE))
                break;
            if (c->inlen >= HUB_IN_MAX - 1)
            {
                c->closing = true;
                break;
            }
            ENetBuffer b = {.data = c->in + c->inlen, .dataLength = HUB_IN_MAX - 1 - c->inlen};
            const int n = enet_socket_receive(c->s, NULL, &b, 1);
            if (n <= 0)
            {
                hub_drop(c); /* readable but nothing: closed (or reset) */
                break;
            }
            c->inlen += (size_t)n;
            if (!c->upgraded)
                hub_handshake(c);
            if (c->upgraded && c->used)
                hub_frames(c);
            if (!c->used || c->closing)
                break;
        }
    }
    /* an invite nobody answered ends */
    for (int i = 0; i < HUB_CLIENTS_MAX; i++)
        if (H.c[i].used && (H.c[i].role == HubR_Player) && (H.c[i].invite_from != 0) &&
            ((int32_t)(now_ms() - H.c[i].invite_at) >= HUB_INVITE_MS))
            hub_invite_fail_in(&H.c[i], "no_answer", true);
    if (H.names_dirty && ((int32_t)(now_ms() - H.names_sent) >= 1000))
    {
        H.names_dirty = false;
        H.names_sent = now_ms();
        hub_send_names_all();
    }
    if (H.servers_dirty && ((int32_t)(now_ms() - H.servers_sent) >= 1000))
    {
        H.servers_dirty = false;
        H.servers_sent = now_ms();
        hub_send_servers(NULL);
    }
}

/******************************************************************************/
/* The ping, answered on the game port */
/* (the user, 2026-12-12: "Servers are being advertised across the world either way. Add a lock icon for when a World
   is protected by password in the World List.") The answers carry a flags byte, bit 0 "a password is needed": the
   ping's in its spare byte 14 (0 from older servers), the find's after its title's end (older ones send none). The
   hub only lists worlds: each row's own ping says whether it is locked. */
static TbBool server_locked = false;
static unsigned char server_absent;
void wnet_server_set_absent(int count)
{
    server_absent = (unsigned char)((count & 15) << 4);
}

void wnet_server_set_locked(TbBool locked)
{
    if (locked != server_locked)
        LbNetLog("World list: this world %s\n", locked ? "needs a password to join (a padlock on its row)" : "needs no password");
    server_locked = locked;
}

int wnet_game_port_intercept(void *enet_host)
{
    ENetHost *host = (ENetHost *)enet_host;
    if ((host != NULL) && (host->receivedDataLength == 12) && (memcmp(host->receivedData, FIND_MAGIC, 8) == 0))
    {
        if (!WS.on)
            return 0;
        /* a World List on this network looking for worlds: seq, players, max, port, title */
        unsigned char reply[16 + WNET_TITLE_MAX + 9];
        memcpy(reply, FOUND_MAGIC, 8);
        memcpy(reply + 8, host->receivedData + 8, 4);
        reply[12] = (unsigned char)((status_players < 0) ? 0 : (status_players > 255) ? 255 : status_players);
        reply[13] = (unsigned char)((status_max < 0) ? 0 : (status_max > 255) ? 255 : status_max);
        reply[14] = (unsigned char)(WS.port & 0xFF);
        reply[15] = (unsigned char)((WS.port >> 8) & 0xFF);
        const size_t tl = strnlen(WS.title, WNET_TITLE_MAX - 1);
        memcpy(reply + 16, WS.title, tl);
        reply[16 + tl] = 0;
        reply[16 + tl + 1] = server_absent | (server_locked ? WNET_FLAG_LOCKED : 0);
        const char *id = wnet_listed_owner();
        memcpy(reply+16+tl+2,id,strlen(id));
        ENetBuffer b = {.data = reply, .dataLength = 16 + tl + 2 + strlen(id)};
        enet_socket_send(host->socket, &host->receivedAddress, &b, 1);
        return 1;
    }
    if ((host == NULL) || (host->receivedDataLength != 12) || (memcmp(host->receivedData, PING_MAGIC, 8) != 0))
        return 0;
    if (!WS.on)
        return 0; /* not an endless world on the World List: as stock, the packet goes to ENet */
    unsigned char reply[24];
    memcpy(reply, PONG_MAGIC, 8);
    memcpy(reply + 8, host->receivedData + 8, 4);
    reply[12] = (unsigned char)((status_players < 0) ? 0 : (status_players > 255) ? 255 : status_players);
    reply[13] = (unsigned char)((status_max < 0) ? 0 : (status_max > 255) ? 255 : status_max);
    reply[14] = server_absent | (server_locked ? WNET_FLAG_LOCKED : 0);
    reply[15] = 0;
    const char *id = wnet_listed_owner();
    memcpy(reply+16,id,strlen(id));
    ENetBuffer b = {.data = reply, .dataLength = 16 + strlen(id)};
    enet_socket_send(host->socket, &host->receivedAddress, &b, 1);
    return 1;
}

/******************************************************************************/
#ifdef __cplusplus
}
#endif
