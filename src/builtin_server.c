/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file builtin_server.c
 *     Endless Keeper, Option B (2026-12-07): single player as a built-in server. See builtin_server.h.
 * @par How:
 *     The game starts itself again as `-dedicated -builtin <ready file>` with `-seed` or `-loadslot`, hidden (SDL's
 *     dummy video and audio drivers, the software renderer, which it never draws with), and waits on the Endless menu.
 *     The built-in server listens on 127.0.0.1 only (no firewall prompt, no router forward, no World List entry), and
 *     writes its port to the ready file once its world is open. The game joins 127.0.0.1 on that port like any joined
 *     player; the first player to join is the owner, who has every right (pause, speed, save, cheats) and takes back
 *     a loaded single-player save's own keeper. When the owner leaves, or the game that started it is gone, the
 *     server saves (autosave, named as single player's) and stops.
 *     The server's test switches: KFX_BUILTIN_SERVER_ENV='NAME=value;NAME=value' (the game's own KFX_ switches are
 *     not handed down: they are the client's).
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_text.h"
#include "builtin_server.h"
long world_day_number(void); /* world_daynight.h: the day the dial shows (its header clashes with this file's) */
TbBool world_is_day(void);

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>
#include "ek_android_process.h" /* (Android: its own processes behind SDL's names; nothing elsewhere) */
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#include <signal.h>
#endif

#include "bflib_datetm.h"
#include "bflib_basics.h"
#include "net_state.h"
#include "net_game.h"
#include "player_data.h"
#include "game_legacy.h"
#include "keeperfx.hpp"
#include "world_menu.h"
#include "world_stream.h"
#include "server_admin.h"
#include "gui_msgs.h"
#include "front_input.h"
#include "packets.h"
#include "lag_watch.h"
#include "net_exchange_common.h"
#include "gui_soundmsgs.h"
#include "config.h"
#include "config_strings.h"
#include "frontend.h"
#include "kfx/save/SaveManager.h"
#include "bflib_enet.h"
#include "net_portforward.h"
#include "world_net.h"
#include "world_rules.h"
#include "world_ruletest.h"
#include "world_loading.h"
#include "world_game_rules.h"
#include "world_online.h"
#include "net_lobby.h"
#include "post_inc.h"

/** keeperfx.cfg BUILTIN_SERVER (config_keeperfx.c): on by default (Windows, Linux, and Android since 2026-12-10) */
TbBool builtin_server_cfg = true;

#define BS_READY_FILE "builtin_server.ready"
#define BS_LOG_FILE "keeperfx_builtin.log"
#define BS_START_MS 90000   /* a new world's first ground takes a few seconds; a big save more */
#define BS_OWNER_WAIT_MS 60000
#define BS_END_WAIT_MS 90000  /* the last world's server saving a big world before the next one starts (it was 10 s and
                                 a server still saving was ended unsaved) */

enum BsState { BsS_None = 0, BsS_Starting, BsS_Joining, BsS_Failed };

static struct {
    SDL_Process *proc;
    enum BsState state;
    TbClockMSec started_at;
    char ready_path[256];
    unsigned short port;
    TbBool joined;
    int online;           /* the pause menu's Online (world_online.c): 0 off, 1 asked on, 2 on, 3 asked off */
    TbClockMSec online_asked_at; /* when 1 or 3 was asked */
} G;

static struct {
    TbBool on;
    char ready_path[256];
    int owner;            /* the owner's network user, -1 before the first join */
    int owner_seat;       /* a loaded single-player save's own keeper, -1 */
    TbClockMSec started_at;
    TbClockMSec checked_at;
    unsigned long parent_pid;
    TbBool stopping;
} C = {false, "", -1, -1, 0, 0, 0, false};

/******************************************************************************/
/* the direct path (D9): the game clocks its built-in server (KFX_BUILTIN_DIRECT=0: the server's own clock) */

static TbBool direct_enabled(void)
{
    static int on = -1;
    if (on < 0)
    {
        const char *v = getenv("KFX_BUILTIN_DIRECT");
        on = ((v != NULL) && (v[0] == '0')) ? 0 : 1;
    }
    return (on != 0);
}

static struct { TbBool awaiting; TbClockMSec sent_at; unsigned long turns, resent; long double rtt_ms; } direct;

/** test switch KFX_BUILTIN_DIRECTLOG=1: the direct path line by line (600 lines at most) */
static TbBool direct_log(void)
{
    static long on = -1;
    static int lines = 0;
    static TbBool started = false; /* (=1: from the first pause on, the pause and what follows it; =T: from turn T) */
    if (on < 0)
    {
        const char *v = getenv("KFX_BUILTIN_DIRECTLOG");
        on = (v != NULL) ? max(atol(v), 1L) : 0;
    }
    if ((on == 1) && flag_is_set(game.operation_flags, GOF_Paused))
        started = true;
    if ((on > 1) && (game.play_gameturn >= (GameTurn)on))
        started = true;
    return on && started && (lines++ < 600);
}

TbBool builtin_server_direct_log_on(void)
{
    return direct_log();
}

TbBool builtin_server_direct(void)
{
    /* (an Online world runs on its server's own clock: the others' turns don't wait for its owner's input; so does a
       world its owner fast-forwards: it runs as fast as it can and sends some of its turns, builtin_server_child_batches) */
    const TbBool on = builtin_server_playing() && direct_enabled() && (G.online == 0) && (local_state.fast_forward == 0);
    static TbBool was_on = false;
    if (on != was_on)
        direct.awaiting = false; /* (the path starts or ends: the next input goes at once, not on the resend's clock) */
    was_on = on;
    return on;
}

TbBool builtin_server_direct_input_due(TbClockMSec now)
{
    if (flag_is_set(game.operation_flags, GOF_Paused))
        return (now - direct.sent_at >= 50); /* (a paused server runs no turns: its owner's keys go on the clock) */
    if (!direct.awaiting)
        return (netstate_client_queued() == 0); /* (a turn that came is played first: the input's own turn is the next) */
    if (now - direct.sent_at >= 250)
    {
        direct.resent++; /* (the turn didn't come: the input once more) */
        return true;
    }
    return false;
}

/** The turn's input has gone and its turn is on the way (100 ms at most: then a stall, and the input is read again so
 *  that the window answers): the game reads no input meanwhile, once a turn as single player (game_loop.c). */
TbBool builtin_server_direct_holds_input(void)
{
    if (!builtin_server_direct() || !direct.awaiting || flag_is_set(game.operation_flags, GOF_Paused))
        return false;
    return (LbTimerClock() - direct.sent_at < 100);
}

void builtin_server_direct_input_sent(TbClockMSec now)
{
    if (direct_log())
        SYNCLOG("Direct: input sent at %lu ms, turn %lu, paused %d, %s, action %d", (unsigned long)now,
            (unsigned long)game.play_gameturn, (int)flag_is_set(game.operation_flags, GOF_Paused),
            direct.awaiting ? "again" : "new", (int)get_local_packet()->action);
    direct.awaiting = true;
    direct.sent_at = now;
}

/** How early the game reads and sends its input, in turns: the round trip to its built-in server (an average of the
 *  last ones, and 1 ms more), so that the turn is there when it is due (game_loop.c get_turn_start; 2026-12-07). */
long double builtin_server_direct_lead(void)
{
    if (direct.rtt_ms <= 0.0L)
        return 0.0L;
    const long double per_ms = (long double)max(turns_per_second, 1) * max(local_state.fast_forward, 1) / 1000.0L;
    const long double lead = (direct.rtt_ms + 1.0L) * per_ms;
    return (lead < 0.5L) ? lead : 0.5L;
}

void builtin_server_direct_turn_came(void)
{
    const TbClockMSec now = LbTimerClock();
    if (direct_log())
        SYNCLOG("Direct: a turn came at %lu ms, turn %lu, %s, turn time %.2f, lead %.2f", (unsigned long)now,
            (unsigned long)game.play_gameturn, direct.awaiting ? "awaited" : "not awaited", (double)local_state.process_turn_time,
            (double)builtin_server_direct_lead());
    if (!direct.awaiting)
        return;
    direct.awaiting = false;
    /* the round trip, for how early the next input goes (a turn that took long, a save or a stall, is left out); the
       game's turn clock ran on meanwhile (game_loop.c), so a turn that came late is played at once and the time is
       kept (until 2026-12-07 the clock was held below a turn and the wait added back here: a held frame and a fast one) */
    const TbClockMSec rtt = now - direct.sent_at;
    if (rtt < 100)
        direct.rtt_ms = (direct.rtt_ms <= 0.0L) ? (long double)rtt : (direct.rtt_ms * 0.9L + (long double)rtt * 0.1L);
    if ((++direct.turns % 2000) == 0)
        SYNCLOG("Built-in server: the direct path, %lu turns (%lu inputs sent again), the round trip %.1f ms", direct.turns,
            direct.resent, (double)direct.rtt_ms);
}

/******************************************************************************/
/* the game */

TbBool builtin_server_wanted(void)
{
    /* (Android too since 2026-12-10, the user: "Singleplayer needs to be a server just like PC version": the server is
       the app's libkfxhost.so, ek_android_process.c) */
    const char *env = getenv("KFX_BUILTIN_SERVER");
    if ((env != NULL) && (env[0] != '\0'))
        return (atoi(env) != 0);
#ifdef __ANDROID__
    if (getenv("KFX_ANDROID_HOST") != NULL)
        return false; /* (the windowless process itself never starts another) */
    char host[1024];
    if (!ek_android_host_exe(host, sizeof(host)))
        return false; /* (an APK without the program: single player keeps its own path) */
#endif
    return builtin_server_cfg;
}

static TbBool own_exe_path(char *buf, size_t len)
{
#ifdef __ANDROID__
    return ek_android_host_exe(buf, len);
#elif defined(_WIN32)
    const DWORD n = GetModuleFileNameA(NULL, buf, (DWORD)len);
    return (n > 0) && (n < len);
#else
    const ssize_t n = readlink("/proc/self/exe", buf, len - 1);
    if ((n <= 0) || ((size_t)n >= len - 1))
        return false;
    buf[n] = '\0';
    return true;
#endif
}

static unsigned long own_pid(void)
{
#ifdef _WIN32
    return (unsigned long)GetCurrentProcessId();
#else
    return (unsigned long)getpid();
#endif
}

/** The server's environment: the game's without its own test switches (KFX_*: they are the client's), with the
 *  dummy drivers and KFX_BUILTIN_SERVER_ENV's switches. */
static SDL_Environment *server_environment(void)
{
    SDL_Environment *env = SDL_CreateEnvironment(true);
    if (env == NULL)
        return NULL;
    char **vars = SDL_GetEnvironmentVariables(env);
    if (vars != NULL)
    {
        for (int i = 0; vars[i] != NULL; i++)
        {
            if (strncmp(vars[i], "KFX_", 4) != 0)
                continue;
            char name[128];
            const char *eq = strchr(vars[i], '=');
            const size_t n = (eq != NULL) ? (size_t)(eq - vars[i]) : strlen(vars[i]);
            if (n >= sizeof(name))
                continue;
            memcpy(name, vars[i], n);
            name[n] = '\0';
            /* (the router stays alone and no crash box shows, as for the game) */
            if ((strcmp(name, "KFX_PORTFORWARD_DRYRUN") != 0) && (strcmp(name, "KFX_CRASH_QUIET") != 0))
                SDL_UnsetEnvironmentVariable(env, name);
        }
        SDL_free(vars);
    }
    SDL_SetEnvironmentVariable(env, "SDL_VIDEO_DRIVER", "dummy", true);
    SDL_SetEnvironmentVariable(env, "SDL_VIDEODRIVER", "dummy", true);
    SDL_SetEnvironmentVariable(env, "SDL_AUDIO_DRIVER", "dummy", true);
    char pid[24];
    snprintf(pid, sizeof(pid), "%lu", own_pid());
    SDL_SetEnvironmentVariable(env, "KFX_BUILTIN_PARENT", pid, true);
    SDL_SetEnvironmentVariable(env, "KFX_WORLD_OWNER", wnet_listed_owner(), true);
    if (!direct_enabled())
        SDL_SetEnvironmentVariable(env, "KFX_BUILTIN_DIRECT", "0", true); /* (the server's own clock, as the game says) */
    const char *extra = getenv("KFX_BUILTIN_SERVER_ENV");
    if ((extra != NULL) && (extra[0] != '\0'))
    {
        char copy[1024];
        snprintf(copy, sizeof(copy), "%s", extra);
        char *kv = copy;
        while ((kv != NULL) && (*kv != '\0'))
        {
            char *next = strchr(kv, ';');
            if (next != NULL)
                *next++ = '\0';
            char *eq = strchr(kv, '=');
            if (eq != NULL)
            {
                *eq = '\0';
                SDL_SetEnvironmentVariable(env, kv, eq + 1, true);
            }
            kv = next;
        }
    }
    return env;
}

TbBool builtin_server_start(const char *seed, int load_slot)
{
    lag_watch_memory_mark("the game, before its built-in server starts");
    if (G.proc != NULL)
        builtin_server_wait_end(BS_END_WAIT_MS); /* (the last world's server is still saving: it is waited for) */
    char exe[1024];
    if (!own_exe_path(exe, sizeof(exe)))
    {
        ERRORLOG("Built-in server: this game's own program path is unknown");
        return false;
    }
    snprintf(G.ready_path, sizeof(G.ready_path), "%s", BS_READY_FILE);
    remove(G.ready_path);
    char progress[300];
    snprintf(progress, sizeof(progress), "%s.progress", G.ready_path);
    remove(progress); /* (how far the server is: builtin_server_child_progress; an old one's isn't this one's) */
    char slot[16];
    snprintf(slot, sizeof(slot), "%d", load_slot);
    const char *args[32];
    int n = 0;
    args[n++] = exe;
    args[n++] = "-dedicated";
    args[n++] = "-builtin";
    args[n++] = G.ready_path;
    args[n++] = "-nohub";
    args[n++] = "-nointro";
    args[n++] = "-nosound";
    args[n++] = "-log";
    args[n++] = BS_LOG_FILE;
    args[n++] = "-cfg";
    args[n++] = "RENDERER=SOFTWARE";
    args[n++] = "-cfg";
    args[n++] = "INGAME_RES=640x480w32";
    args[n++] = "-cfg";
    args[n++] = "MATCHMAKING_SERVER=OFF";
    args[n++] = "-cfg";
    args[n++] = "API_ENABLED=FALSE";
    if (start_params.easter_egg)
        args[n++] = "-alex"; /* (cheats as the game was started with: the server's own user allows them, 2026-12-09
                                audit 11-3; without it a game started with -alex had no cheat menu in single player) */
    if (save_dir_override[0] != '\0')
    {
        /* (the game's own saves folder: the world it listed is the one loaded, and saved, there) */
        args[n++] = "-savedir";
        args[n++] = save_dir_override;
    }
    char hub[WNET_URL_MAX];
    snprintf(hub, sizeof(hub), "%s", wnet_menu_hub());
    if (hub[0] != '\0')
    {
        /* (the World List the player looks at is the one an Online world is listed on) */
        args[n++] = "-worldlist";
        args[n++] = hub;
    }
    if (load_slot >= 0)
    {
        args[n++] = "-loadslot";
        args[n++] = slot;
    }
    else if ((seed != NULL) && (seed[0] != '\0'))
    {
        args[n++] = "-seed";
        args[n++] = seed;
    }
    char rules[2 * sizeof(struct WorldGameRules) + 8];
    if ((load_slot < 0) && !world_game_rules_is_default(world_game_rules_draft()))
    {
        /* (Create World's Game Rules: the new world's own, world_game_rules.c) */
        world_game_rules_to_text(world_game_rules_draft(), rules, sizeof(rules));
        args[n++] = "-worldrules";
        args[n++] = rules;
    }
    args[n] = NULL;
    SDL_Environment *env = server_environment();
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void *)args);
    if (env != NULL)
        SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ENVIRONMENT_POINTER, env);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_NULL);
    G.proc = SDL_CreateProcessWithProperties(props);
    SDL_DestroyProperties(props);
    if (env != NULL)
        SDL_DestroyEnvironment(env);
    if (G.proc == NULL)
    {
        ERRORLOG("Built-in server: could not start %s: %s", exe, SDL_GetError());
        return false;
    }
    G.state = BsS_Starting;
    G.started_at = LbTimerClock();
    G.port = 0;
    G.joined = false;
    G.online = 0;
    SYNCLOG("Built-in server: started (%s, its log %s)", (load_slot >= 0) ? "a save" : "a new world", BS_LOG_FILE);
    return true;
}

static void fail(const char *why)
{
    ERRORLOG("Built-in server: %s", why);
    if (G.proc != NULL)
    {
        SDL_KillProcess(G.proc, true);
        SDL_WaitProcess(G.proc, true, NULL);
        SDL_DestroyProcess(G.proc);
        G.proc = NULL;
    }
    G.state = BsS_Failed;
    world_menu_builtin_failed(why);
}

TbBool builtin_server_starting(void)
{
    return (G.state == BsS_Starting);
}

void builtin_server_left(const char *why)
{
    SYNCLOG("Built-in server: its game left the world%s%s", (why != NULL) ? ": " : "", (why != NULL) ? why : "");
    G.joined = false;
    G.state = BsS_None;
    G.online = 0;
}

TbBool builtin_server_frontend_tick(void)
{
    int code = 0;
    if ((G.state != BsS_Starting) && !G.joined && (G.proc != NULL))
    {
        /* the world was left: the server saves and stops; its process is let go once it has ended */
        if (SDL_WaitProcess(G.proc, false, &code))
        {
            SYNCLOG("Built-in server: ended (exit %d)", code);
            SDL_DestroyProcess(G.proc);
            G.proc = NULL;
        }
        return false;
    }
    if (G.state != BsS_Starting)
        return false;
    {
        /* how far the server is (2026-12-09): the world's loading screen's bar (world_loading.c) */
        static TbClockMSec progress_read_at = 0;
        if (LbTimerClock() - progress_read_at >= 40)
        {
            progress_read_at = LbTimerClock();
            char progress[300];
            snprintf(progress, sizeof(progress), "%s.progress", G.ready_path);
            FILE *pf = fopen(progress, "r");
            if (pf != NULL)
            {
                int at = 0, next = 0, what = 0;
                if (fscanf(pf, "%d %d %d", &at, &next, &what) == 3)
                    world_loading_server_step((float)at / 1000.0f, (float)next / 1000.0f, what);
                fclose(pf);
            }
        }
    }
    if ((G.proc != NULL) && SDL_WaitProcess(G.proc, false, &code))
    {
        SDL_DestroyProcess(G.proc);
        G.proc = NULL;
        char why[320];
        snprintf(why, sizeof(why), world_text("The world could not start (exit %d): see %s"), code, BS_LOG_FILE);
        G.state = BsS_None;
        fail(why);
        return false;
    }
    FILE *f = fopen(G.ready_path, "r");
    if (f != NULL)
    {
        unsigned port = 0;
        const int got = fscanf(f, "port %u", &port);
        fclose(f);
        if ((got == 1) && (port > 0) && (port < 65536))
        {
            G.port = (unsigned short)port;
            G.state = BsS_Joining;
            remove(G.ready_path);
            SYNCLOG("Built-in server: ready on 127.0.0.1 port %u after %lu ms: joining", port,
                (unsigned long)(LbTimerClock() - G.started_at));
            G.joined = true;
            world_menu_builtin_join(G.port);
            return false;
        }
    }
    if (LbTimerClock() - G.started_at > BS_START_MS)
    {
        fail(world_text("The world took too long to start"));
        return false;
    }
    return true;
}

TbBool builtin_server_running(void)
{
    return (G.proc != NULL);
}

TbBool builtin_server_playing(void)
{
    return G.joined && (G.proc != NULL);
}

void builtin_server_wait_end(unsigned long ms)
{
    if (G.proc == NULL)
        return;
    const TbClockMSec until = LbTimerClock() + ms;
    int code = 0;
    while (!SDL_WaitProcess(G.proc, false, &code))
    {
        if (LbTimerClock() >= until)
        {
            WARNLOG("Built-in server: still running after %lu ms: ended", ms);
            SDL_KillProcess(G.proc, true);
            SDL_WaitProcess(G.proc, true, &code);
            break;
        }
        SDL_Delay(20);
    }
    SYNCLOG("Built-in server: ended (exit %d)", code);
    SDL_DestroyProcess(G.proc);
    G.proc = NULL;
    G.joined = false;
    G.state = BsS_None;
    G.online = 0;
}

/******************************************************************************/
/* the built-in server */

void builtin_server_child_configure(const char *ready_file)
{
    C.on = true;
    snprintf(C.ready_path, sizeof(C.ready_path), "%s", (ready_file != NULL) ? ready_file : BS_READY_FILE);
    C.owner = -1;
    C.owner_seat = -1;
    const char *pid = getenv("KFX_BUILTIN_PARENT");
    C.parent_pid = (pid != NULL) ? strtoul(pid, NULL, 10) : 0;
    builtin_server_child_progress(0.05f, 0.30f, WlW_Start);
}

void builtin_server_child_progress(float at, float next, int what)
{
    if (!C.on)
        return;
    /* written whole and then renamed into place: its game never reads half of it */
    char path[300], tmp[310];
    snprintf(path, sizeof(path), "%s.progress", C.ready_path);
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (f == NULL)
        return;
    fprintf(f, "%d %d %d\n", (int)(at * 1000.0f + 0.5f), (int)(next * 1000.0f + 0.5f), what);
    fclose(f);
    remove(path);
    if (rename(tmp, path) != 0)
        remove(tmp);
}

TbBool builtin_server_child(void)
{
    return C.on;
}

void builtin_server_child_ready(unsigned short port)
{
    if (!C.on)
        return;
    char tmp[300];
    snprintf(tmp, sizeof(tmp), "%s.tmp", C.ready_path);
    FILE *f = fopen(tmp, "w");
    if (f == NULL)
    {
        ERRORLOG("Built-in server: can't write %s", tmp);
        return;
    }
    fprintf(f, "port %u\n", (unsigned)port);
    fclose(f);
    char progress[300];
    snprintf(progress, sizeof(progress), "%s.progress", C.ready_path);
    remove(progress); /* (ready: its game joins now) */
    remove(C.ready_path);
    if (rename(tmp, C.ready_path) != 0)
        ERRORLOG("Built-in server: can't write %s", C.ready_path);
    C.started_at = LbTimerClock();
    SYNCLOG("Built-in server: open on 127.0.0.1 port %u for its owner", (unsigned)port);
    lag_watch_memory_mark("the built-in server, its world open");
}

void builtin_server_child_user_joined(int user)
{
    if (!C.on || (C.owner >= 0))
        return;
    C.owner = user;
    SYNCLOG("Built-in server: user %d is the owner", user);
}

/* D39 under Option B: the messages game logic adds here (game.messages, not streamed: each machine's own) go to the
   owner's machine, which shows them as single player did; a mark tells them from the other notices */
#define BS_MESSAGE_MARK "\x01MG"

static int local_code_depth = 0; /* inside this machine's presentation code (builtin_server_local_code) */

void builtin_server_local_code(TbBool on)
{
    local_code_depth += on ? 1 : -1;
    if (local_code_depth < 0)
        local_code_depth = 0;
}

void builtin_server_child_message(char type, short idx, short target, unsigned long timeout, const char *text)
{
    if (!C.on || (C.owner < 0) || C.stopping || (text == NULL) || (local_code_depth > 0))
        return; /* (presentation code's messages are the owner's game's own: it makes them itself) */
    char buf[200];
    snprintf(buf, sizeof(buf), BS_MESSAGE_MARK "%02x%04x%04x%08lx%s", (unsigned)(unsigned char)type, (unsigned)(uint16_t)idx,
        (unsigned)(uint16_t)target, timeout & 0xFFFFFFFFUL, text);
    server_admin_notice(C.owner, buf);
}

TbBool builtin_server_message_notice(const char *notice)
{
    const size_t mark = sizeof(BS_MESSAGE_MARK) - 1;
    if ((notice == NULL) || (strncmp(notice, BS_MESSAGE_MARK, mark) != 0) || (strlen(notice) < mark + 18))
        return false;
    unsigned int type = 0;
    unsigned int idx = 0;
    unsigned int target = 0;
    unsigned long timeout = 0;
    if (sscanf(notice + mark, "%2x%4x%4x%8lx", &type, &idx, &target, &timeout) != 4)
        return false;
    /* (a piece of one already cut to a message's size there: added as it is, with its target and time) */
    targeted_message_add((char)type, (PlayerNumber)(int16_t)(uint16_t)target, (PlayerNumber)(int16_t)(uint16_t)target,
        timeout, "%s", notice + mark + 18);
    game.messages[0].plyr_idx = (short)(uint16_t)idx;
    SYNCLOG("Thin client: a message from the built-in server (type %u, for player %d): %s", type, (int)(int16_t)(uint16_t)target,
        notice + mark + 18);
    return true;
}

/* D55 under Option B: the in-game Save. The world is the built-in server's, so the game asks it on the chat channel (a
   mark tells the line from chat; the server never relays it), the server fills the slot and saves as single player's
   Save did, and tells its owner how it went; the owner's game then plays "Game saved" or shows the error box, as single
   player did, and reads the slot list again (the file is the server's, in the same save folder) */
#define BS_SAVE_MARK "\x01SV"
#define BS_SAVED_MARK "\x01SR"

#define BS_SAVE_AUTOSAVE 9999 /* (the slot number that asks for the world's autosave) */

/* The game went into the background (Android: SDL_EVENT_WILL_ENTER_BACKGROUND; its system may stop it and its
   built-in server there without warning, 2026-12-10): the built-in server autosaves the world. */
void builtin_server_background(void)
{
    if (!builtin_server_playing() || builtin_server_child())
        return;
    char buf[PLAYER_MP_MESSAGE_LEN];
    snprintf(buf, sizeof(buf), BS_SAVE_MARK "%d %s", BS_SAVE_AUTOSAVE, "into the background");
    send_network_chat_message_at(get_local_user(), buf, -1, -1);
    SYNCLOG("Built-in server: its game goes into the background: the world's autosave asked for");
}

TbBool builtin_server_save_ask(int slot, const char *name)
{
    if (!builtin_server_playing() || (slot < 0) || (name == NULL))
        return false;
    char buf[PLAYER_MP_MESSAGE_LEN];
    snprintf(buf, sizeof(buf), BS_SAVE_MARK "%d %s", slot, name);
    send_network_chat_message_at(get_local_user(), buf, -1, -1);
    SYNCLOG("Built-in server: its game asks it to save in slot %d (\"%s\")", slot, name);
    return true;
}

TbBool builtin_server_save_request(int user, const char *message)
{
    const size_t mark = sizeof(BS_SAVE_MARK) - 1;
    if (!C.on || (message == NULL) || (strncmp(message, BS_SAVE_MARK, mark) != 0))
        return false;
    if ((user != C.owner) || C.stopping)
    {
        WARNLOG("Built-in server: a save request from user %d, not its owner's: refused", user);
        return true;
    }
    int slot = -1;
    int used = 0;
    if ((sscanf(message + mark, "%d %n", &slot, &used) < 1) || (slot < 0) || (used <= 0))
    {
        WARNLOG("Built-in server: a save request it can't read: refused");
        server_admin_notice(user, BS_SAVED_MARK "0");
        return true;
    }
    const char *name = message + mark + used;
    if (slot == BS_SAVE_AUTOSAVE)
    {
        /* its game went into the background (a phone): the world's autosave now, as at dawn; no answer (the game
           may be stopped by its system next, and the player saved nothing themselves) */
        SYNCLOG("Built-in server: its game asks for the world's autosave (%s)", name);
        world_autosave("background");
        return true;
    }
    world_autosave_finish(); /* (an autosave still being written comes first) */
    SaveManager_LoadCatalogue();
    const TbBool ok = SaveManager_FillSlot(slot, name) && SaveManager_Save(slot);
    SYNCLOG("Built-in server: its owner's save in slot %d (\"%s\") %s", slot, name, ok ? "is written" : "FAILED");
    world_ruletest_saved(slot, ok); /* (test hook KFX_RULETEST=save) */
    server_admin_notice(user, ok ? BS_SAVED_MARK "1" : BS_SAVED_MARK "0");
    return true;
}

TbBool builtin_server_save_notice(const char *notice)
{
    const size_t mark = sizeof(BS_SAVED_MARK) - 1;
    if ((notice == NULL) || (strncmp(notice, BS_SAVED_MARK, mark) != 0) || ((notice[mark] != '0') && (notice[mark] != '1')))
        return false;
    SaveManager_LoadCatalogue(); /* (the slot list: the built-in server wrote the file) */
    if (notice[mark] == '1')
        output_message(SMsg_GameSaved, 0);
    else
        create_error_box(GUIStr_ErrorSaving);
    SYNCLOG("Thin client: the built-in server %s", (notice[mark] == '1') ? "saved the game" : "could not save the game");
    return true;
}

/* Online (2026-12-07, the user: "We will do hosting like Minecraft. Users Create/Load their world and advertise being
   Online through a toggle in the Pause Menu"). The owner's game asks on the chat channel (a mark tells the line from
   chat; the server never relays it). The built-in server moves its socket from 127.0.0.1 to the public game port
   without starting the world again (bflib_enet.cpp): the owner's game is told the new port first and follows (OP).
   Then the world is listed - on the World List's hub by its name, and on this network's lists - the router is asked
   for the port, and the world plays by multiplayer's rules (world_rules.c: seats for others, the chat box; its owner
   no longer pauses it or sets its speed, and the game no longer clocks it: the direct path is off). Offline: the
   others are let go ("The world went offline."), the listing ends and the socket goes back to 127.0.0.1. Never
   saved: a world is offline when it starts (the user's choice). */
#define BS_ONLINE_MARK "\x01ON"       /* the owner's game: ON1<name> online, ON0 offline */
#define BS_MOVED_MARK "\x01OP"        /* the server: its port is now <port> (the owner's connection follows) */
#define BS_ONLINE_STATE_MARK "\x01OS" /* the server: OS1<port> online, OS0 offline, OSE<why> it couldn't */
#define BS_PASSWORD_MARK "\x01PW"     /* the owner's game: PW<password> (none: anyone may join) */

static struct { int ask; char name[WNET_TITLE_MAX]; TbBool on; unsigned short port; } online;

TbBool builtin_server_online_ask(TbBool on, const char *name)
{
    if (!builtin_server_playing() || (G.online == 1) || (G.online == 3))
        return false;
    char buf[PLAYER_MP_MESSAGE_LEN];
    if (on)
        builtin_server_password_ask(world_online_password_effective()); /* (before the world opens) */
    if (on)
        snprintf(buf, sizeof(buf), BS_ONLINE_MARK "1%s", (name != NULL) ? name : "");
    else
        snprintf(buf, sizeof(buf), BS_ONLINE_MARK "0");
    send_network_chat_message_at(get_local_user(), buf, -1, -1);
    G.online = on ? 1 : 3;
    G.online_asked_at = LbTimerClock();
    SYNCLOG("Built-in server: its game asks it to go %s", on ? "online" : "offline");
    return true;
}

/* (2026-12-09, audit 11-6) an Online question never answered (the line lost, the server busy): the button said
   "Online: ..." for good and took no more clicks. After this long it is as it was, and can be asked again; an answer
   that comes after all still sets it (builtin_server_online_notice). A port forward can take some seconds. */
#define BS_ONLINE_ANSWER_MS 30000

/** "!open" (Open to LAN, acad0ba) in single player's game on its built-in server (2026-12-09): the line went to the
 *  server as any "!" line, which runs only its own user's personal commands, so it did nothing. It asks as the Game
 *  Menu's Online does. True: it was "!open" here (the line isn't sent). The old path (KFX_BUILTIN_SERVER=0) still
 *  runs the console's own !open. */
TbBool builtin_server_open_command(const char *text)
{
    if (!netstate_is_client() || !world_mode_active() || (text == NULL) || (text[0] != '!')) /* mp: D5 */
        return false;
    const char *s = text + 1;
    while (*s == ' ')
        s++;
    if (strncasecmp(s, "open", 4) != 0)
        return false;
    s += 4;
    while (*s == ' ')
        s++;
    if (*s != '\0')
        return false;
    if (!builtin_server_playing())
    {
        /* a game joined to someone's server: the line went to it and nothing came back */
        message_add(MsgType_Blank, 0, world_text("!open takes your own world online in single player: this world is its server's."));
        return true;
    }
    const int state = builtin_server_online_state();
    if (state == 2)
        message_add(MsgType_Blank, 0, world_text("Your world is online already (the Game Menu's Online takes it offline)."));
    else if (state != 0)
        message_add(MsgType_Blank, 0, world_text("Your world's server is still answering the last Online."));
    else if (builtin_server_online_ask(true, world_menu_playing_name()))
        SYNCLOG("Built-in server: !open typed: its game asks it to go online");
    return true;
}

int builtin_server_online_state(void)
{
    if (!builtin_server_playing())
        return 0;
    if (((G.online == 1) || (G.online == 3)) && ((TbClockMSec)(LbTimerClock() - G.online_asked_at) > BS_ONLINE_ANSWER_MS))
    {
        SYNCLOG("Built-in server: no answer to going %s in %d s: as it was", (G.online == 1) ? "online" : "offline",
            BS_ONLINE_ANSWER_MS / 1000);
        G.online = (G.online == 3) ? 2 : 0;
        message_add(MsgType_Blank, 0, world_text("Your world's server did not answer. Online is as it was: try again."));
    }
    return G.online;
}

TbBool builtin_server_online_notice(const char *notice)
{
    const size_t mark = sizeof(BS_MOVED_MARK) - 1;
    if ((notice == NULL) || ((strncmp(notice, BS_MOVED_MARK, mark) != 0) && (strncmp(notice, BS_ONLINE_STATE_MARK, mark) != 0)))
        return false;
    if (strncmp(notice, BS_MOVED_MARK, mark) == 0)
    {
        const unsigned long port = strtoul(notice + mark, NULL, 10);
        if ((port > 0) && (port < 65536))
            enet_client_server_moved((uint16_t)port);
        return true;
    }
    char text[512];
    direct.awaiting = false; /* (the direct path ends or starts again: the next input goes at once) */
    if (notice[mark] == '1')
    {
        G.online = 2;
        const TbBool was_fast = (local_state.fast_forward != 0);
        local_state.fast_forward = 0; /* (the server runs it at the normal speed now: online_turn) */
        snprintf(text, sizeof(text), world_text("Your world is online: others can join it (UDP port %s).%s"), notice + mark + 1,
            was_fast ? world_text(" It runs at the normal speed.") : "");
    } else if (notice[mark] == '0')
    {
        G.online = 0;
        snprintf(text, sizeof(text), "%s", world_text("Your world is offline."));
    } else
    {
        G.online = (G.online == 3) ? 2 : 0;
        snprintf(text, sizeof(text), "%s", world_notice_text(notice + mark + 1));
    }
    message_add(MsgType_Blank, 0, text);
    SYNCLOG("Thin client: %s", text);
    return true;
}

TbBool builtin_server_online(void)
{
    return C.on && online.on;
}

/* (the user, 2026-12-12: "Also integrate Password protection for Online") the owner's game tells its server the
   password new players must log in with; it goes before each Online ask and whenever the Game Menu changes it. The
   owner's own game is in already (its connection follows the world's moves without a new login). */
TbBool builtin_server_password_ask(const char *password)
{
    if (!builtin_server_playing())
        return false;
    char buf[PLAYER_MP_MESSAGE_LEN];
    snprintf(buf, sizeof(buf), BS_PASSWORD_MARK "%s", (password != NULL) ? password : "");
    send_network_chat_message_at(get_local_user(), buf, -1, -1);
    snprintf(net_join_password, sizeof(net_join_password), "%s", (password != NULL) ? password : "");
    SYNCLOG("Built-in server: its game asks for %s", ((password != NULL) && (password[0] != '\0')) ? "a password" : "no password");
    return true;
}

TbBool builtin_server_online_request(int user, const char *message)
{
    const size_t pw_mark = sizeof(BS_PASSWORD_MARK) - 1;
    if (C.on && (message != NULL) && (strncmp(message, BS_PASSWORD_MARK, pw_mark) == 0))
    {
        if (user != C.owner)
        {
            WARNLOG("Built-in server: a password from user %d, not its owner's: refused", user);
            return true;
        }
        snprintf(netstate.password, sizeof(netstate.password), "%s", message + pw_mark);
        SYNCLOG("Built-in server: joining needs %s", (netstate.password[0] != '\0') ? "a password" : "no password");
        wnet_server_set_locked(netstate.password[0] != '\0');
        return true;
    }
    const size_t mark = sizeof(BS_ONLINE_MARK) - 1;
    if (!C.on || (message == NULL) || (strncmp(message, BS_ONLINE_MARK, mark) != 0))
        return false;
    if ((user != C.owner) || C.stopping || ((message[mark] != '0') && (message[mark] != '1')))
    {
        WARNLOG("Built-in server: an Online request from user %d, not its owner's: refused", user);
        return true;
    }
    online.ask = (message[mark] == '1') ? 1 : 2;
    if (online.ask == 1)
        snprintf(online.name, sizeof(online.name), "%s", message + mark + 1);
    return true;
}

static void online_notice_state(void)
{
    char buf[32];
    if (online.on)
        snprintf(buf, sizeof(buf), BS_ONLINE_STATE_MARK "1%u", (unsigned)online.port);
    else
        snprintf(buf, sizeof(buf), BS_ONLINE_STATE_MARK "0");
    server_admin_notice(C.owner, buf);
}

/** The socket to the other place (public: the game port; else 127.0.0.1), the owner's game told first. */
static TbBool online_move(TbBool public_port)
{
    const uint16_t port = enet_server_socket_prepare(public_port ? 1 : 0);
    if (port == 0)
        return false;
    char buf[32];
    snprintf(buf, sizeof(buf), BS_MOVED_MARK "%u", (unsigned)port);
    server_admin_notice(C.owner, buf);
    enet_server_socket_swap();
    online.port = port;
    return true;
}

/** The owner's ask, each turn (not inside the network's own handling): online or offline. */
static void online_turn(void)
{
    const int ask = online.ask;
    online.ask = 0;
    if ((ask == 0) || (C.owner < 0))
        return;
    if ((ask == 1) && !online.on)
    {
        if (!online_move(true))
        {
            WARNLOG("Built-in server: no public game port is free (UDP %u-%u): the world stays offline", (unsigned)enet_port,
                (unsigned)enet_port + 3);
            server_admin_notice(C.owner, BS_ONLINE_STATE_MARK "EThe world couldn't go online: its UDP ports (5556-5559) are in use on this computer.");
            return;
        }
        online.on = true;
        if (flag_is_set(game.operation_flags, GOF_Paused))
            process_pause_packet(0, 0); /* (an Online world runs on: its owner no longer pauses it) */
        if (local_state.fast_forward != 0)
        {
            /* (the user, 2026-12-09: "just revert fast-forward for the game when Online is enabled") the owner's
               fast-forward was kept, and once shared nobody could turn it off (PckA_BuiltinSpeed is the owner's only
               while its keeper runs the world): the joiners played at x2 to x16 */
            SYNCLOG("Built-in server: the owner's speed x%d goes back to normal: an Online world runs at the normal speed",
                local_state.fast_forward);
            local_state.fast_forward = 0;
        }
        port_forward_set_mapping(online.port);
        char title[WNET_TITLE_MAX];
        if (online.name[0] != '\0')
            snprintf(title, sizeof(title), "%s", online.name);
        else
            snprintf(title, sizeof(title), "World %s", world_seed_text());
        wnet_server_begin(title, (int)online.port);
        world_rules_turn(); /* (multiplayer's rules from this turn) */
        SYNCLOG("Built-in server: online as \"%s\" on UDP port %u (the World List: %s)", title, (unsigned)online.port,
            world_list_server);
    } else if ((ask == 2) && online.on)
    {
        wnet_server_end();
        port_forward_set_mapping(0);
        int let_go = 0;
        for (int user = SERVER_ID + 1; user < MAX_NET_CONNECTIONS; user++)
            if ((user != C.owner) && server_admin_drop_user(user, NetJoin_WorldOffline, "The world went offline."))
                let_go++;
        online.on = false;
        if (!online_move(false))
            WARNLOG("Built-in server: no port on 127.0.0.1: the world stays on UDP port %u, off every list", (unsigned)online.port);
        world_rules_turn();
        SYNCLOG("Built-in server: offline (%d other players let go)", let_go);
    }
    online_notice_state();
}

/* B2: a thin-client server's pause, for its players' screens (a paused server streams no turns, so the pause flag that
   comes with each turn never came: the game showed "Waiting for the server..." and its pause key paused again instead of
   ending the pause). Any thin-client server tells its players; a joined game keeps what it was told over the streamed
   flags until told otherwise (a server without this tells nothing, and nothing changes there) */
#define BS_PAUSE_MARK "\x01PZ"
static struct { TbBool told; TbBool paused; } server_pause;

/** While its owner fast-forwards (offline), the built-in server sends its owner's game a turn about every 50 ms, not
 *  every turn: what changed meanwhile goes with it (net_state.c). Packing and sending a grown world's turn took longer
 *  than the turn itself (about 6 ms against 4.4 in a player's day-38 world), so x512 ran at about x4, and the day dial
 *  and the day count crawled; with the world in the game, as before 2026-12-07, the same world ran at about x12
 *  (2026-12-11). Its own clock runs then, not the direct path (builtin_server_child_clock). */
TbBool builtin_server_child_batches(void)
{
    return C.on && !online.on && (local_state.fast_forward > 0);
}

/* Only the trigger and landmark ride the last normal turn. The reliable
 * notices used for pause also give a joining viewer the phase of this shot.
 * No clock value is written into a client's replicated state. */
#define BS_LION_MARK "\x01LH"
static TbBool lion_clock_set;
/* Wall-clock adjustments must never skip the scene or replay its cues. */
static Uint64 lion_start, lion_notice;

unsigned long lion_scene_ms(void)
{
    const Uint64 now=SDL_GetTicks();
    if (!lion_clock_set) {
        lion_start=now;
        lion_notice=now-1000;
        lion_clock_set=true;
    }
    return (unsigned long)(now-lion_start);
}

TbBool lion_scene_hold(void)
{
    const unsigned long ms=lion_scene_ms();
    if (ms>=LION_END_MS) {
        lion_clock_set=false;
        game.lion_scene=0;
        SYNCLOG("Last Eclipse: Time Stop ended at turn %lu after %lu ms",(unsigned long)game.play_gameturn,ms);
        return false;
    }
    if (netstate_is_server() && SDL_GetTicks()-lion_notice>=1000) {
        char buf[48];
        snprintf(buf,sizeof(buf),BS_LION_MARK "%lu",ms);
        for (int u=0;u<MAX_NET_USERS;u++)
            if (u!=netstate.my_id && netstate.users[u].progress!=USER_UNUSED)
                server_admin_notice(u,buf);
        lion_notice=SDL_GetTicks();
    }
    return true;
}

void builtin_server_pause_changed(TbBool paused)
{
    if (!network_is_active() || netstate_is_client() || !netstate_thin_mode()) /* mp: net */
        return;
    for (int user = 0; user < MAX_NET_USERS; user++)
    {
        if ((user == netstate.my_id) || (netstate.users[user].progress == USER_UNUSED))
            continue;
        server_admin_notice(user, paused ? BS_PAUSE_MARK "1" : BS_PAUSE_MARK "0");
    }
    SYNCLOG("Built-in server: the world is %s; its players are told", paused ? "paused" : "running again");
}

TbBool builtin_server_pause_notice(const char *notice)
{
    if (notice && !strncmp(notice,BS_LION_MARK,sizeof(BS_LION_MARK)-1)) {
        const unsigned long ms=strtoul(notice+sizeof(BS_LION_MARK)-1,NULL,10);
        if (ms<LION_END_MS && (!lion_clock_set || ms>lion_scene_ms()+80)) {
            lion_start=SDL_GetTicks()-ms;
            lion_clock_set=true;
        }
        return true;
    }
    const size_t mark = sizeof(BS_PAUSE_MARK) - 1;
    if ((notice == NULL) || (strncmp(notice, BS_PAUSE_MARK, mark) != 0) || ((notice[mark] != '0') && (notice[mark] != '1')))
        return false;
    server_pause.told = true;
    server_pause.paused = (notice[mark] == '1');
    set_flag_value(game.operation_flags, GOF_Paused, server_pause.paused);
    if (!server_pause.paused)
        direct.awaiting = false; /* (the direct path: the next input goes at once, not on the resend's clock) */
    SYNCLOG("Thin client: the server's world is %s", server_pause.paused ? "paused" : "running again");
    return true;
}

void builtin_server_pause_keep(void)
{
    if (server_pause.told)
        set_flag_value(game.operation_flags, GOF_Paused, server_pause.paused);
}

void builtin_server_pause_reset(void)
{
    lion_clock_set=false;
    server_pause.told = false;
    server_pause.paused = false;
}

/* test hook KFX_BUILTIN_TEST=1 (the game): 10 s into the world x2 speed (the speed key's code), at 16 s normal speed, at
   22 s request pause. Measure six seconds after the pause takes effect, then resume for six seconds.
   In single player too (the built-in server off), for comparing. */
/* KFX_MEM_MARKS: the first turn played here, 400 and 2000 turns later (every mode) */
static void memory_marks_turn(void)
{
    static GameTurn first = 0;
    static int step = 0;
    if ((step >= 3) || (game.play_gameturn == 0))
        return;
    if (first == 0)
        first = game.play_gameturn;
    static const GameTurn after[3] = {0, 400, 2000};
    if (game.play_gameturn - first < after[step])
        return;
    char where[80];
    snprintf(where, sizeof(where), "%s, %lu turns after its first",
        builtin_server_child() ? "the built-in server" : (netstate_is_client() ? "a joined game" : "the game"), (unsigned long)after[step]); /* mp: log */
    lag_watch_memory_mark(where);
    step++;
}

/* test hook KFX_BUILTIN_SAVETEST=<slot>: 8 s into the world, the Save button's save in that slot ("Save test") */
static void save_test_frame(void)
{
    static int slot = -2;
    static unsigned long t0 = 0;
    if (slot == -2)
    {
        const char *v = getenv("KFX_BUILTIN_SAVETEST");
        slot = ((v != NULL) && (v[0] != '\0')) ? atoi(v) : -1;
    }
    if ((slot < 0) || (game.play_gameturn == 0) || builtin_server_child() || (!builtin_server_playing() && network_is_active()))
        return;
    const unsigned long now = SDL_GetTicks();
    if (t0 == 0)
    {
        t0 = now;
        return;
    }
    if (now - t0 < 8000)
        return;
    const int s = slot;
    slot = -1;
    if (builtin_server_save_ask(s, "Save test"))
    {
        JUSTMSG("Built-in server test: the game asked its built-in server to save in slot %d", s);
        return;
    }
    SaveManager_FillSlot(s, "Save test");
    const TbBool ok = SaveManager_Save(s);
    JUSTMSG("Built-in server test: single player saved in slot %d itself: %s", s, ok ? "written" : "FAILED");
}

void builtin_server_test_frame(void)
{
    memory_marks_turn();
    save_test_frame();
    static int on = -1;
    static int step = 0;
    static unsigned long t0 = 0;
    static unsigned long at_before = 0;
    static GameTurn turn_before = 0;
    if (on < 0) {
        /* (=1: x2; =2..9: the speed key pressed that many times, x4 to x512: 2026-12-11, Fast Forward's top speeds) */
        const char *v = getenv("KFX_BUILTIN_TEST");
        on = ((v != NULL) && (v[0] >= '1') && (v[0] <= '9')) ? (v[0] - '0') : 0;
    }
    if (!on || (step >= 5))
        return;
    if (!builtin_server_playing() && (network_is_active() || (game.play_gameturn == 0)))
        return;
    const unsigned long now = SDL_GetTicks();
    if (t0 == 0) {
        t0 = now;
        at_before = now;
        turn_before = game.play_gameturn;
        return;
    }
    static const unsigned long step_ms[] = {10000, 16000, 22000};
    static TbBool pause_seen = false;
    static TbBool held = true;
    if (step < 3) {
        if (now - t0 < step_ms[step])
            return;
    } else {
        if (step == 3) {
            // A turn may already be in flight when the key is pressed.
            // Begin at the first frame with the server's pause notice.
            const TbBool paused = (game.operation_flags & GOF_Paused) &&
                (!builtin_server_playing() || (server_pause.told && server_pause.paused));
            if (!pause_seen) {
                if (!paused)
                    return;
                pause_seen = true;
                at_before = now;
                turn_before = game.play_gameturn;
            }
            if (!paused || game.play_gameturn != turn_before)
                held = false;
        }
        if (now - at_before < 6000)
            return;
        if (step == 3)
            JUSTMSG("Built-in server test: held pause on the same turn for six seconds: %s", held ? "yes" : "no");
    }
    const double secs = (now - at_before) / 1000.0;
    JUSTMSG("Built-in server test: step %d at %.1f s: turn %lu, %.1f turns a second since the %s, paused %d, "
        "speed x%d, built-in %d; the dial: %s %ld", step, (now - t0) / 1000.0, (unsigned long)game.play_gameturn,
        (secs > 0) ? (double)(game.play_gameturn - turn_before) / secs : 0.0,
        step == 3 ? "pause took effect" : "step before", (int)((game.operation_flags & GOF_Paused) != 0),
        local_state.fast_forward, (int)builtin_server_playing(), world_is_day() ? "Day" : "Night", world_day_number());
    at_before = now;
    turn_before = game.play_gameturn;
    switch (step) {
    case 0:
        for (int i = 0; i < on; i++)
            front_input_change_speed(1);
        break;
    case 1:
        for (int i = 0; i < on; i++)
            front_input_change_speed(-1);
        break;
    case 2:
    case 3:
        set_packet_pause_toggle();
        break;
    default:
        break;
    }
    step++;
}

int builtin_server_owner_user(void)
{
    return C.on ? C.owner : -1;
}

void builtin_server_child_clock(void)
{
    /* the direct path: once its owner's game sends its inputs (it has its first keyframe), a turn runs when the next
       one has come, and not before; until then, and when stopping, the server's own clock */
    if (game.lion_scene || !C.on || (C.owner < 0) || C.stopping || !direct_enabled() || online.on || !netstate_server_input_seen((NetUserId)C.owner))
        return;
    if (local_state.fast_forward > 0)
        return; /* (fast-forwarding: its own clock, as fast as it can; builtin_server_child_batches) */
    static TbBool told = false;
    if (!told)
    {
        told = true;
        SYNCLOG("Built-in server: its owner's game clocks it now (the direct path), turn %lu", (unsigned long)game.play_gameturn);
    }
    if (netstate_server_input_waiting((NetUserId)C.owner))
    {
        static GameTurn logged_turn = 0;
        if ((logged_turn != game.play_gameturn) && direct_log())
        {
            logged_turn = game.play_gameturn;
            SYNCLOG("Direct: its owner's input is here at %lu ms, turn %lu, turn time %.2f, paused %d", (unsigned long)LbTimerClock(),
                (unsigned long)game.play_gameturn, (double)local_state.process_turn_time, (int)flag_is_set(game.operation_flags, GOF_Paused));
        }
        if (local_state.process_turn_time < 1.0)
            local_state.process_turn_time = 1.0;
    }
    else if (local_state.process_turn_time > 0.9)
        local_state.process_turn_time = 0.9;
}

void builtin_server_child_save_loaded(int save_player)
{
    if (!C.on)
        return;
    C.owner_seat = save_player;
    SYNCLOG("Built-in server: the save's own keeper is player %d (its owner takes it back)", save_player);
}

int builtin_server_owner_seat(void)
{
    if (!C.on || (C.owner_seat < 0))
        return -1;
    const int seat = C.owner_seat;
    C.owner_seat = -1; /* taken once */
    return seat;
}

static TbBool parent_alive(void)
{
    if (C.parent_pid == 0)
        return true;
#ifdef _WIN32
    HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, (DWORD)C.parent_pid);
    if (h == NULL)
        return false;
    const DWORD r = WaitForSingleObject(h, 0);
    CloseHandle(h);
    return (r == WAIT_TIMEOUT);
#else
    return (kill((pid_t)C.parent_pid, 0) == 0) || (getppid() == (pid_t)C.parent_pid);
#endif
}

static void stop(const char *why)
{
    if (C.stopping)
        return;
    C.stopping = true;
    SYNCLOG("Built-in server: %s: saving and stopping", why);
    /* a creature its owner possessed is let go before the save: the owner's game may be gone before its leave was
       heard (a paused world plays no turn), and Continue brought the creature back unseen and still (audit 2026-12-16
       MP-3) */
    for (NetUserId user = 0; user < MAX_NET_USERS; user++)
        world_user_leaves_creature(user);
    world_autosave("stop");
    exit_keeper = 1;
}

void builtin_server_child_turn(void)
{
    if (!C.on || C.stopping || (C.started_at == 0))
        return;
    online_turn();
    {
        /* test hook KFX_BUILTIN_TEST=1 here too (KFX_BUILTIN_SERVER_ENV): at turn 200 game logic's three messages, for
           everyone, for the owner's keeper and for another player (D39's forwarding) */
        static int test = -1;
        if (test < 0) {
            const char *v = getenv("KFX_BUILTIN_TEST");
            test = ((v != NULL) && (v[0] == '1')) ? 1 : 0;
        }
        const struct PlayerInfo *op = (test == 1 && game.play_gameturn >= 200 && C.owner >= 0 &&
            user_present((NetUserId)C.owner)) ? get_user_player((NetUserId)C.owner) : INVALID_PLAYER;
        if (!player_invalid(op))
        {
            test = 2;
            const PlayerNumber mine = op->id_number;
            message_add(MsgType_Blank, 0, "Built-in server test: a message for everyone");
            targeted_message_add(MsgType_Player, mine, mine, GUI_MESSAGES_DELAY, "Built-in server test: for the owner's keeper");
            const PlayerNumber other = (mine == 1) ? 2 : 1;
            targeted_message_add(MsgType_Player, other, other, GUI_MESSAGES_DELAY, "Built-in server test: for player %d", (int)other);
            SYNCLOG("Built-in server test: three messages added at turn %lu", (unsigned long)game.play_gameturn);
        }
    }
    const TbClockMSec now = LbTimerClock();
    if (now - C.checked_at < 500)
        return;
    C.checked_at = now;
    if (!parent_alive())
    {
        stop("the game that started it is gone");
        return;
    }
    if (C.owner < 0)
    {
        if (now - C.started_at > BS_OWNER_WAIT_MS)
            stop("its owner never came");
        return;
    }
    if (!user_present((NetUserId)C.owner))
        stop("its owner left");
    else if (!network_user_active((NetUserId)C.owner))
    {
        /* its owner's game has gone from the network, but the world hasn't heard it yet: a leave is heard in a game
           turn, and a world paused when its owner quit (the Game Menu pauses it) played none, so it never saved nor
           stopped, and the game ended it unsaved 10 s into its next Play or Continue (a player's lost worlds,
           2026-12-11) */
        stop("its owner's game left (the world paused)");
    }
}
