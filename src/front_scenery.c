/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file front_scenery.c
 *     Endless Keeper: the main menu's live background (see front_scenery.h).
 * @par How:
 *     The shared memory is the launcher's (world_attract.h: a header, then two pictures; the copy writes picture
 *     frame & 1 and then counts the frame), made here with mode 1 (scenery). Its name is the copy's "-attract"
 *     argument: a Windows file mapping, or a POSIX shared memory object ("/" + the name) on Linux. The copy draws at a
 *     size of the screen's shape (720 to 1080 rows), an even share of the screen's refreshes (at most 90 a second:
 *     144 Hz 72; its camera placed every frame, world_attract_frame_camera), at a lower priority; the newest frame is
 *     handed to the renderer under the UI (an "under" picture slot: the side panel's, never shown in the frontend) and
 *     scaled smoothly to cover the screen. Its own cuts between scenes (the copy's `fade`) and the pages' veil are a
 *     second picture over it: one black pixel, as see-through as wanted, stretched over the screen. The first scene
 *     of each copy comes in from black over FS_FADE_IN_MS by the menu's own clock (smooth at any refresh rate).
 */
/******************************************************************************/
#include "pre_inc.h"
#include "front_scenery.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>
#include "ek_android_process.h" /* (Android: its own processes behind SDL's names; nothing elsewhere) */
#ifdef _WIN32
#include <windows.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __ANDROID__
#include <sys/syscall.h>
#endif
#endif

#include "bflib_basics.h"
#include "bflib_datetm.h"
#include "bflib_video.h"
#include "config_keeperfx.h"
#include "net_state.h"
#include "ui_molten.h"
#include "world_attract.h"
#include "kfx/renderer/RendererManager.h"
#include "kfx/platform/PlatformManager.h"
#include "post_inc.h"

#define FS_SLOT_PICTURE UmSl_SideGlass /* (under the UI: the side panel's slots, which the frontend never shows) */
#define FS_SLOT_VEIL UmSl_Side
#define FS_STARTS 3             /* a copy that ends by itself is started again this many times in a game's run */
#define FS_FIRST_WAIT_MS 6000   /* black while the copy's first picture is awaited; after that the frontend's own */
#define FS_FADE_IN_MS 1200      /* the first scene's way in from black (eased at both ends) */
#define FS_HOLD_MS 6000         /* the loading screen held for the first scene this long at most, from the menus' first frame */

static struct {
    TbBool failed;              /* given up for this run of the game */
    struct AttractShared *shared;
    unsigned char *pictures;
    size_t size;
#ifdef _WIN32
    HANDLE map;
#else
    int fd;
    TbBool unlinked;
#endif
    char name[64];
    int cap_w, cap_h;           /* the copy's size (its pictures' room) */
    SDL_Process *proc;
    int starts;
    int ended;                  /* copies that ended by themselves (not stopped) in this run: FS_STARTS more at most;
                                   (2026-12-07: every visit to the menu counted, so the fourth return had the picture) */
    TbClockMSec started_at;
    uint32_t frame_seen;
    int64_t taken_at;
    const unsigned char *rgba;  /* mapped until fs_close_memory. The renderer owns its synchronous snapshot. */
    int w, h;
    uint32_t gen;
    TbBool have;
    unsigned char veil_px[4];
    uint32_t veil_gen;
    unsigned veil_a;
    TbBool lit;                 /* the copy's first scene is in view (its fade below 255): the fade in started */
    TbClockMSec lit_at;
    TbBool hold;                /* a fresh start: the loading screen stays up until the first scene (front_scenery_holding) */
    TbClockMSec hold_from;      /* the menus' first frame it held (0: none yet) */
    struct FrontSceneryStats st; /* (the menu lag line's: front_scenery_stats) */
} FS;

void front_scenery_stats(struct FrontSceneryStats *out)
{
    if (out != NULL)
        *out = FS.st;
    memset(&FS.st, 0, sizeof(FS.st));
}

static TbBool fs_wanted(void)
{
#ifdef __ANDROID__
    /* (a phone too since 2026-12-10, the user: "the main menu also needs the background game working as the PC
       version": the copy is the app's windowless libkfxhost.so, drawing with the software renderer) */
    static int host = -1;
    if (host < 0)
    {
        char exe[1024];
        host = (getenv("KFX_ANDROID_HOST") == NULL) && ek_android_host_exe(exe, sizeof(exe));
    }
    if (!host)
        return false;
#endif
    if (FS.failed || netstate_dedicated() || world_attract_active() || (window_style == WinStyle_Classic))
        return false;
    if (um_host_flat())
        return false; /* the software renderer has no true-colour pictures */
    const char *env = getenv("KFX_MENU_SCENERY");
    if ((env != NULL) && (env[0] != '\0'))
        return (atoi(env) != 0);
    return true;
}

static TbBool fs_own_exe(char *buf, size_t len)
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

static unsigned long fs_own_pid(void)
{
#ifdef _WIN32
    return (unsigned long)GetCurrentProcessId();
#else
    return (unsigned long)getpid();
#endif
}

static void fs_close_memory(void)
{
#ifdef _WIN32
    if (FS.shared != NULL)
        UnmapViewOfFile(FS.shared);
    if (FS.map != NULL)
        CloseHandle(FS.map);
    FS.map = NULL;
#else
    if (FS.shared != NULL)
        munmap(FS.shared, FS.size);
    if (FS.fd > 0)
        close(FS.fd);
    FS.fd = 0;
#ifndef __ANDROID__
    if (!FS.unlinked && (FS.name[0] != '\0'))
    {
        char path[80];
        snprintf(path, sizeof(path), "/%s", FS.name);
        shm_unlink(path);
    }
#endif
    FS.unlinked = true;
#endif
    FS.shared = NULL;
    FS.pictures = NULL;
    FS.rgba = NULL;
}

/** The shared memory for pictures of w x h. */
static TbBool fs_open_memory(int w, int h)
{
    const uint32_t capacity = (uint32_t)w * (uint32_t)h * 4;
    FS.size = sizeof(struct AttractShared) + (size_t)capacity * 2;
    snprintf(FS.name, sizeof(FS.name), "EndlessKeeperMenu_%lu", fs_own_pid());
#ifdef _WIN32
    FS.map = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, (DWORD)FS.size, FS.name);
    if (FS.map == NULL)
        return false;
    FS.shared = (struct AttractShared *)MapViewOfFile(FS.map, FILE_MAP_ALL_ACCESS, 0, 0, 0);
#elif defined(__ANDROID__)
    /* (Android has no shm_open: memory with no name, its descriptor left open across the start of the copy, which is
       given its number as the name: "fd:<n>", world_attract_configure) */
    FS.unlinked = true;
    FS.fd = (int)syscall(__NR_memfd_create, "EndlessKeeperMenu", 0u); /* (memfd_create: declared only for _GNU_SOURCE) */
    if (FS.fd <= 0)
    {
        FS.fd = 0;
        return false;
    }
    snprintf(FS.name, sizeof(FS.name), "fd:%d", FS.fd);
    if (ftruncate(FS.fd, (off_t)FS.size) != 0)
    {
        fs_close_memory();
        return false;
    }
    void *at = mmap(NULL, FS.size, PROT_READ | PROT_WRITE, MAP_SHARED, FS.fd, 0);
    FS.shared = (at == MAP_FAILED) ? NULL : (struct AttractShared *)at;
#else
    char path[80];
    snprintf(path, sizeof(path), "/%s", FS.name);
    shm_unlink(path); /* (one left by a crash of an earlier game with the same id) */
    FS.unlinked = false;
    FS.fd = shm_open(path, O_CREAT | O_RDWR, 0600);
    if (FS.fd <= 0)
    {
        FS.fd = 0;
        return false;
    }
    if (ftruncate(FS.fd, (off_t)FS.size) != 0)
    {
        fs_close_memory();
        return false;
    }
    void *at = mmap(NULL, FS.size, PROT_READ | PROT_WRITE, MAP_SHARED, FS.fd, 0);
    FS.shared = (at == MAP_FAILED) ? NULL : (struct AttractShared *)at;
#endif
    if (FS.shared == NULL)
    {
        fs_close_memory();
        return false;
    }
    memset(FS.shared, 0, sizeof(*FS.shared));
    FS.shared->magic = ATTRACT_MAGIC;
    FS.shared->capacity = capacity;
    FS.shared->launcher_pid = (uint32_t)fs_own_pid();
    FS.shared->mode = 1;
    FS.shared->fade = 255;
    FS.pictures = (unsigned char *)(FS.shared + 1);
    FS.cap_w = w;
    FS.cap_h = h;
    return true;
}

/** The copy's environment: this game's, without its KFX_ test switches (they are this game's), but for the router's
 *  dry run, a quiet crash and the director's own test switch; KFX_MENU_SCENERY_ENV='NAME=value;...' adds some. */
static SDL_Environment *fs_environment(void)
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
            if ((strcmp(name, "KFX_PORTFORWARD_DRYRUN") != 0) && (strcmp(name, "KFX_CRASH_QUIET") != 0) &&
                (strcmp(name, "KFX_ATTRACT_TEST") != 0))
                SDL_UnsetEnvironmentVariable(env, name);
        }
        SDL_free(vars);
    }
#ifdef __ANDROID__
    /* (no window on a phone: the copy draws into memory, RendererSoftware.cpp) */
    SDL_SetEnvironmentVariable(env, "SDL_VIDEO_DRIVER", "dummy", true);
    SDL_SetEnvironmentVariable(env, "SDL_AUDIO_DRIVER", "dummy", true);
#endif
    const char *more = getenv("KFX_MENU_SCENERY_ENV");
    if (more != NULL)
    {
        char buf[512];
        snprintf(buf, sizeof(buf), "%s", more);
        for (char *tok = strtok(buf, ";"); tok != NULL; tok = strtok(NULL, ";"))
        {
            char *eq = strchr(tok, '=');
            if (eq == NULL)
                continue;
            *eq = '\0';
            SDL_SetEnvironmentVariable(env, tok, eq + 1, true);
        }
    }
    return env;
}

static void fs_lower_priority(void)
{
    const Sint64 pid = SDL_GetNumberProperty(SDL_GetProcessProperties(FS.proc), SDL_PROP_PROCESS_PID_NUMBER, 0);
    if (pid <= 0)
        return;
#ifdef _WIN32
    HANDLE h = OpenProcess(PROCESS_SET_INFORMATION, FALSE, (DWORD)pid);
    if (h != NULL)
    {
        SetPriorityClass(h, BELOW_NORMAL_PRIORITY_CLASS);
        CloseHandle(h);
    }
#else
    setpriority(PRIO_PROCESS, (id_t)pid, 10);
#endif
}

/** The copy's frames a second: an even share of the screen's refreshes, so every picture stays up as long (144 Hz: 72,
 *  120 Hz: 60, 60 Hz: 60, 240 Hz: 80), at most 90: the copy reads each frame back, and asked for 144 it gave about 88
 *  on the user's PC, an uneven cadence. 30 before 2026-12-07: "it feels like it plays at 30 FPS which is jittery" (the
 *  user). That read-back was the limit: straight from the picture to host memory it ran at ~0.4 GB/s on the user's Arc
 *  B580, so at 2560x1440 (a 1706x960 copy) the copy gave ~35 uneven pictures a second of 82; since 2026-12-08 it goes
 *  through video memory (~1 ms a picture) and is not waited for (VkCore::Readback). */
static int fs_frame_rate(void)
{
    int hz = PlatformManager_GetDisplayRefreshRate();
    const char *test_hz = getenv("KFX_MENU_SCENERY_HZ"); /* (test: the screen's rate, for a window kept off the screen) */
    if ((test_hz != NULL) && (atoi(test_hz) > 0))
        hz = atoi(test_hz);
    if (hz <= 0)
        hz = 60;
    /* Keep the exact divisor in shared memory. A 165 Hz display needs 82.5,
       otherwise one picture every two seconds must be held an extra refresh. */
    hz = min(max(hz, 30), 1000);
    const int n = (hz + 89) / 90;
    FS.shared->scenery_millihz = (uint32_t)((hz * 1000 + n / 2) / n);
    return (int)(FS.shared->scenery_millihz / 1000);
}

static TbBool fs_start_process(void)
{
    char exe[1024];
    if (!fs_own_exe(exe, sizeof(exe)))
        return false;
    FS.shared->frame = 0;
    FS.shared->fade = 255;
    FS.shared->caption[0] = '\0';
    FS.frame_seen = 0;
    FS.taken_at = 0;
    FS.have = false;
    FS.lit = false;
    char seed[16], res1[64], res3[200], fps[40];
    snprintf(fps, sizeof(fps), "FRAMES_PER_SECOND=%d", fs_frame_rate());
    const char *fixed = getenv("KFX_MENU_SCENERY_SEED");
    const unsigned long number = fixed ? strtoul(fixed,NULL,10) : 0;
    snprintf(seed, sizeof(seed), "%u", number > 0 && number <= 99999999u ? (unsigned)number :
        (unsigned)(SDL_GetPerformanceCounter() % 99999989u) + 1);
    snprintf(res1, sizeof(res1), "INGAME_RES=%dx%dw32", FS.cap_w, FS.cap_h);
    snprintf(res3, sizeof(res3), "FRONTEND_RES=%dx%dw32 %dx%dw32 %dx%dw32", FS.cap_w, FS.cap_h, FS.cap_w, FS.cap_h, FS.cap_w, FS.cap_h);
    const char *args[48];
    int n = 0;
    args[n++] = exe;
    args[n++] = "-attract";
    args[n++] = FS.name;
    args[n++] = "-level";
    args[n++] = "1";
    args[n++] = "-campaign";
    args[n++] = "levels/endless";
    args[n++] = "-seed";
    args[n++] = seed;
    args[n++] = "-nointro";
    args[n++] = "-nosound";
    args[n++] = "-altinput";
    args[n++] = "-log";
    args[n++] = "scenery.log";
    args[n++] = "-cfg"; args[n++] = res3;
    args[n++] = "-cfg"; args[n++] = res1;
    args[n++] = "-cfg"; args[n++] = fps;
    /* This copy is scaled back to a two-thirds-size picture before transfer.
       At 150% it already renders a full display's worth of world pixels.
       Keep the actual game's sample rate untouched. */
    if (supersampling_percent > 150) {
        args[n++] = "-cfg"; args[n++] = "SUPERSAMPLING=150";
    }
    args[n++] = "-cfg"; args[n++] = "DELTA_TIME=ON"; /* (frames between the turns: the glide and the creatures smooth) */
    args[n++] = "-cfg"; args[n++] = "AUTOMATIC_REPLAYS=FALSE";
    args[n++] = "-cfg"; args[n++] = "FREEZE_GAME_ON_FOCUS_LOST=FALSE";
    args[n++] = "-cfg"; args[n++] = "CURSOR_EDGE_CAMERA_PANNING=FALSE";
    args[n++] = "-cfg"; args[n++] = "API_ENABLED=FALSE";
    args[n++] = "-cfg"; args[n++] = "BUILTIN_SERVER=OFF";
    args[n++] = "-cfg"; args[n++] = "MATCHMAKING_SERVER=OFF";
#ifdef __ANDROID__
    /* (the windowless copy on a phone draws in the processor: RendererSoftware.cpp hands its pictures over) */
    args[n++] = "-cfg"; args[n++] = "RENDERER=SOFTWARE";
#endif
    args[n] = NULL;
    SDL_Environment *env = fs_environment();
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void *)args);
    if (env != NULL)
        SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ENVIRONMENT_POINTER, env);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_NULL);
    FS.proc = SDL_CreateProcessWithProperties(props);
    SDL_DestroyProperties(props);
    if (env != NULL)
        SDL_DestroyEnvironment(env);
    if (FS.proc == NULL)
    {
        WARNLOG("Menu scenery: could not start %s: %s", exe, SDL_GetError());
        return false;
    }
    fs_lower_priority();
    FS.starts++;
    FS.started_at = LbTimerClock();
    SYNCLOG("Menu scenery: started the background world (%dx%d, %s, seed %s, its log scenery.log)", FS.cap_w, FS.cap_h, fps, seed);
    return true;
}

static void fs_kill_process(void)
{
    if (FS.proc == NULL)
        return;
    SDL_KillProcess(FS.proc, true);
    SDL_WaitProcess(FS.proc, true, NULL);
    SDL_DestroyProcess(FS.proc);
    FS.proc = NULL;
}

/** The copy's size: the screen's shape, 720 to 1080 rows (two thirds of the screen's). */
static void fs_view_size(int *w, int *h)
{
    const int sw = max((int)MyScreenWidth, 320), sh = max((int)MyScreenHeight, 200);
#ifdef __ANDROID__
    int vh = min(max(sh / 2, 540), 720); /* (a phone's copy draws in the processor: fewer rows, scaled smoothly) */
#else
    int vh = min(max(sh * 2 / 3, 720), 1080);
#endif
    int vw = (int)((long long)vh * sw / sh);
    vw = min(max(vw, vh), vh * 12 / 5);
    *w = vw & ~1;
    *h = vh & ~1;
}

void front_scenery_stop(void)
{
    if ((FS.proc == NULL) && (FS.shared == NULL))
        return;
    fs_kill_process();
    fs_close_memory();
    FS.have = false;
    FS.lit = false;
    SYNCLOG("Menu scenery: stopped");
}

TbBool front_scenery_on(void)
{
    if (!fs_wanted())
        return false;
    return FS.have || ((FS.proc != NULL) && (LbTimerClock() - FS.started_at < FS_FIRST_WAIT_MS));
}

/** The newest picture from the copy, when there is a new one. */
static void fs_take_picture(void)
{
    const uint32_t frame = FS.shared->frame;
    if (frame == 0)
        return;
    if (frame == FS.frame_seen)
    {
        FS.st.repeated++;
        return;
    }
    const uint32_t slot = (frame - 1) & 1;
    const int w = (int)FS.shared->width[slot], h = (int)FS.shared->height[slot];
    if ((w < 32) || (h < 32) || ((size_t)w * (size_t)h * 4 > FS.shared->capacity))
        return;
    const int64_t t0 = get_time_tick_ns();
    /* The child publishes opaque pixels. SubmitUIImageSized copies them into
       a renderer-owned frame before it returns. No extra full-size staging copy. */
    FS.rgba = FS.pictures + (size_t)slot * FS.shared->capacity;
    if (FS.frame_seen != 0)
    {
        FS.st.skipped += frame - FS.frame_seen - 1;
        FS.st.gap_max = max(FS.st.gap_max, t0 - FS.taken_at);
    }
    FS.taken_at = t0;
    FS.w = w;
    FS.h = h;
    FS.gen++;
    FS.frame_seen = frame;
    FS.st.pictures++;
    if (!FS.have)
    {
        SYNCLOG("Menu scenery: the first picture came %ld ms after the start", (long)(LbTimerClock() - FS.started_at));
#if !defined(_WIN32) && !defined(__ANDROID__)
        /* (the copy has it open: the name can go, so a crash leaves nothing behind) */
        char path[80];
        snprintf(path, sizeof(path), "/%s", FS.name);
        shm_unlink(path);
        FS.unlinked = true;
#endif
    }
    FS.have = true;
}

static TbBool fs_draw(float veil);

TbBool front_scenery_draw(float veil)
{
    const int64_t t0 = get_time_tick_ns();
    const TbBool r = fs_draw(veil);
    FS.st.draw_ns += get_time_tick_ns() - t0;
    return r;
}

static TbBool fs_draw(float veil)
{
    if (!fs_wanted())
    {
        if ((FS.proc != NULL) || (FS.shared != NULL))
            front_scenery_stop();
        return false;
    }
    if (FS.shared == NULL)
    {
        int w = 0, h = 0;
        fs_view_size(&w, &h);
        if (!fs_open_memory(w, h))
        {
            WARNLOG("Menu scenery: no shared memory for the background world: the menu keeps its picture");
            FS.failed = true;
            return false;
        }
        FS.hold = true; /* (a fresh start: the menus come up: the loading screen until the first scene) */
        FS.hold_from = 0;
    }
    if (FS.proc == NULL)
    {
        if ((FS.ended > FS_STARTS) || !fs_start_process())
        {
            FS.failed = true;
            front_scenery_stop();
            return false;
        }
    } else
    {
        int code = 0;
        if (SDL_WaitProcess(FS.proc, false, &code))
        {
            WARNLOG("Menu scenery: the background world ended by itself (exit %d)", code);
            FS.ended++;
            SDL_DestroyProcess(FS.proc);
            FS.proc = NULL;
            FS.have = false;
            return front_scenery_on();
        }
    }
    const uint32_t previous = FS.frame_seen;
    fs_take_picture();
    const int sw = (int)MyScreenWidth, sh = (int)MyScreenHeight;
    unsigned fade = FS.have ? min(FS.shared->fade, 255u) : 255u;
    if (!FS.have && (LbTimerClock() - FS.started_at >= FS_FIRST_WAIT_MS))
        return false; /* (no picture yet after a good while: the frontend's own, until one comes) */
    if (FS.have && !FS.lit && (fade < 255))
    {
        FS.lit = true; /* (the first scene is in view: its fade in starts below; the loading screen comes down) */
        FS.lit_at = LbTimerClock();
        SYNCLOG("Menu scenery: the first scene fades in, %ld ms after the start", (long)(FS.lit_at - FS.started_at));
    }
    if (front_scenery_holding())
        return true; /* (the loading screen is drawn instead: frontend_draw) */
    if (FS.have)
    {
        /* cover the screen, its middle in the middle */
        const float k = max((float)sw / (float)FS.w, (float)sh / (float)FS.h);
        const int dw = (int)((float)FS.w * k + 0.999f), dh = (int)((float)FS.h * k + 0.999f);
        RendererSubmitUIImageSized(FS_SLOT_PICTURE, (sw - dw) / 2, (sh - dh) / 2, FS.w, FS.h, FS.rgba, FS.gen, dw, dh);
        if (previous != FS.frame_seen) {
            const int64_t took = get_time_tick_ns() - FS.taken_at;
            FS.st.take_ns += took;
            if (took > FS.st.take_max)
                FS.st.take_max = took;
        }
    }
    /* the first scene comes in from black slowly, by the menu's clock (the copy's own fade lets it in within two of
       its turns: 2026-12-07 the user, "Instead of black to instant background play, can you make it transition from
       black to the background play?") */
    float in_k = 0.0f;
    if (FS.lit)
    {
        const float t = min(max((float)(LbTimerClock() - FS.lit_at) / (float)FS_FADE_IN_MS, 0.0f), 1.0f);
        in_k = t * t * (3.0f - 2.0f * t);
    }
    /* the copy's cut between scenes, the first scene's way in and the page's veil, in one black pixel over the
       screen */
    const float v = min(max(veil, 0.0f), 1.0f);
    const float clear = (1.0f - (float)fade / 255.0f) * (1.0f - v) * in_k;
    const unsigned a = (unsigned)((1.0f - clear) * 255.0f + 0.5f);
    if ((a != FS.veil_a) || (FS.veil_gen == 0))
    {
        FS.veil_a = a;
        FS.veil_px[0] = FS.veil_px[1] = FS.veil_px[2] = 0;
        FS.veil_px[3] = (unsigned char)a;
        FS.veil_gen++;
    }
    if (a > 0)
        RendererSubmitUIImageSized(FS_SLOT_VEIL, 0, 0, 1, 1, FS.veil_px, FS.veil_gen, sw, sh);
    return true;
}

void front_scenery_prestart(void)
{
    if (!fs_wanted() || (FS.shared != NULL))
        return;
    int w = 0, h = 0;
    fs_view_size(&w, &h);
    if (!fs_open_memory(w, h))
        return; /* (the menus try again themselves) */
    if (!fs_start_process())
    {
        fs_close_memory();
        return;
    }
    FS.hold = true;
    FS.hold_from = 0;
    SYNCLOG("Menu scenery: started behind the game's loading screen");
}

TbBool front_scenery_holding(void)
{
    if (!FS.hold)
        return false;
    const TbClockMSec now = LbTimerClock();
    if (FS.hold_from == 0)
        FS.hold_from = now;
    if (fs_wanted() && (FS.proc != NULL) && !FS.lit && (now - FS.hold_from < FS_HOLD_MS))
        return true;
    FS.hold = false;
    SYNCLOG("Menu scenery: the loading screen comes down, %ld ms after the menus came up (%ld ms after the start)%s",
        (long)(now - FS.hold_from), (long)(now - FS.started_at), FS.lit ? "" : ": no scene yet");
    return false;
}

void front_scenery_veil(float veil)
{
    if (um_host_flat())
        return; /* (the software renderer: the palette picture as it is) */
    const float v = min(max(veil, 0.0f), 1.0f);
    const unsigned a = (unsigned)(v * 255.0f + 0.5f);
    if (a == 0)
        return;
    if ((a != FS.veil_a) || (FS.veil_gen == 0))
    {
        FS.veil_a = a;
        FS.veil_px[0] = FS.veil_px[1] = FS.veil_px[2] = 0;
        FS.veil_px[3] = (unsigned char)a;
        FS.veil_gen++;
    }
    RendererSubmitUIImageSized(FS_SLOT_VEIL, 0, 0, 1, 1, FS.veil_px, FS.veil_gen, (int)MyScreenWidth, (int)MyScreenHeight);
}
