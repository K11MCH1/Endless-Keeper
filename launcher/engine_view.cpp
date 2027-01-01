// Endless Keeper launcher: the background - the game itself, running hidden and handing its frames over
// (src/world_attract.c: "-attract <shared memory>").
#include "engine_view.h"
#include "net.h"
#include "../src/world_attract.h"
#include <SDL3/SDL.h>
#include "imgui.h"
#ifdef _WIN32
#include <windows.h>
#else
#include "linux.h"
#include <signal.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <sys/resource.h>
#endif
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

namespace {

const int VIEW_W = 1280, VIEW_H = 720;

SDL_Renderer *g_ren = nullptr;
SDL_Texture *g_tex = nullptr;
int g_tex_w = 0, g_tex_h = 0;
#ifdef _WIN32
HANDLE g_map = nullptr, g_process = nullptr;
#else
std::string map_name;
pid_t g_process = 0;
constexpr size_t frame_bytes = VIEW_W * VIEW_H * 4;
constexpr size_t map_bytes = sizeof(AttractShared) + 2 * frame_bytes;
#endif
AttractShared *g_shared = nullptr;
const unsigned char *g_pictures = nullptr;
uint32_t g_seen = 0;
std::wstring g_exe, g_dir;
bool g_wanted = false, g_have_picture = false;
Uint64 g_started_at = 0, g_retry_at = 0;
int g_quick_ends = 0;
float g_shown = 0; /* 0 .. 1: the picture comes in softly once the first frame is here */
/* the last picture of the launcher's last run: shown at once, until the hidden game has loaded and sends its own */
SDL_Texture *g_still = nullptr;
int g_still_w = 0, g_still_h = 0;
float g_live = 0; /* 0 .. 1: how far the live picture has taken over from the still one */
Uint64 g_still_saved_at = 0;
bool g_first_noted = false;
float g_focus_x = -1, g_focus_y = -1, g_at_x = -1, g_at_y = -1; /* asked for; where it is (it follows softly) */

struct Mark { const char *what; unsigned ms; };
std::vector<Mark> g_marks;
std::mutex g_marks_mx;
std::mutex g_proc_mx;
std::thread g_spawn_thread;
bool g_spawning = false;

unsigned ms_since_process_began()
{
#ifdef _WIN32
    FILETIME made, ended, kernel, user, now;
    if (!GetProcessTimes(GetCurrentProcess(), &made, &ended, &kernel, &user))
        return 0;
    /* looked up, not imported: Windows 7 has no GetSystemTimePreciseAsFileTime (Windows 8+), and a launcher that
       imported it did not start there at all (2026-11-18); the plain clock is coarser (~16 ms), good enough there */
    typedef void (WINAPI *PreciseTime)(LPFILETIME);
    static PreciseTime precise = nullptr;
    static bool looked = false;
    if (!looked)
    {
        looked = true;
        precise = (PreciseTime)(void *)GetProcAddress(GetModuleHandleA("kernel32.dll"), "GetSystemTimePreciseAsFileTime");
    }
    if (precise != nullptr)
        precise(&now);
    else
        GetSystemTimeAsFileTime(&now);
    const unsigned long long a = ((unsigned long long)made.dwHighDateTime << 32) | made.dwLowDateTime;
    const unsigned long long b = ((unsigned long long)now.dwHighDateTime << 32) | now.dwLowDateTime;
    return (b > a) ? (unsigned)((b - a) / 10000ull) : 0;
#else
    return (unsigned)SDL_GetTicks();
#endif
}

void join_spawn_thread()
{
    if (g_spawn_thread.joinable())
        g_spawn_thread.join();
}

void stop_process()
{
    join_spawn_thread();
    std::lock_guard<std::mutex> lock(g_proc_mx);
#ifdef _WIN32
    if (g_process != nullptr)
    {
        TerminateProcess(g_process, 0);
        WaitForSingleObject(g_process, 2000);
        CloseHandle(g_process);
        g_process = nullptr;
    }
#else
    if (g_process > 0)
    {
        kill(g_process, SIGKILL);
        while (waitpid(g_process, nullptr, 0) < 0 && errno == EINTR) {}
        g_process = 0;
    }
#endif
}

/** A line in endlesskeeper-launcher.log (beside the game): what the background's game did. */
void note(const char *format, ...)
{
#ifdef _WIN32
    FILE *f = _wfopen((g_dir + L"/endlesskeeper-launcher.log").c_str(), L"a");
#else
    FILE *f = fopen(narrow((g_dir + L"/endlesskeeper-launcher.log")).c_str(), "a");
#endif
    if (f == nullptr)
        return;
    va_list args;
    va_start(args, format);
    vfprintf(f, format, args);
    va_end(args);
    fputc(10, f);
    fclose(f);
}

std::wstring still_file() { return g_dir + L"/endlesskeeper-launcher.bg"; }

/* The director can already be playing while the renderer is still handing
   over black loading frames. Sample RGB only at startup and for previews.
   Alpha differs between renderers and is ignored by the live texture. */
bool has_scene_pixels(const unsigned char *rgba, int w, int h)
{
    const int dx = std::max(1, w / 32), dy = std::max(1, h / 18);
    for (int y = dy / 2; y < h; y += dy)
        for (int x = dx / 2; x < w; x += dx)
        {
            const unsigned char *p = rgba + ((size_t)y * w + x) * 4;
            if (p[0] || p[1] || p[2])
                return true;
        }
    return false;
}

void load_still()
{
#ifdef _WIN32
    FILE *f = _wfopen(still_file().c_str(), L"rb");
#else
    FILE *f = fopen(narrow(still_file()).c_str(), "rb");
#endif
    if (f == nullptr)
        return;
    uint32_t head[2] = {0, 0};
    if ((fread(head, 4, 2, f) == 2) && (head[0] >= 16) && (head[1] >= 16) && (head[0] <= 4096) && (head[1] <= 4096))
    {
        std::vector<unsigned char> px((size_t)head[0] * head[1] * 4);
        if (fread(px.data(), 1, px.size(), f) == px.size() && has_scene_pixels(px.data(), (int)head[0], (int)head[1]))
        {
            g_still = SDL_CreateTexture(g_ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, (int)head[0], (int)head[1]);
            if (g_still != nullptr)
            {
                if (!SDL_UpdateTexture(g_still, nullptr, px.data(), (int)head[0] * 4))
                {
                    SDL_DestroyTexture(g_still);
                    g_still = nullptr;
                    fclose(f);
                    return;
                }
                SDL_SetTextureScaleMode(g_still, SDL_SCALEMODE_LINEAR);
                SDL_SetTextureBlendMode(g_still, SDL_BLENDMODE_BLEND);
                g_still_w = (int)head[0];
                g_still_h = (int)head[1];
            }
        }
    }
    fclose(f);
}

/** Keeps the picture on screen (at half its size) for the launcher's next start. */
void save_still()
{
    if ((g_shared == nullptr) || !g_have_picture || (g_shared->fade > 40) || (g_seen == 0))
        return;
    const uint32_t slot = (g_seen - 1) & 1;
    const int w = (int)g_shared->width[slot], h = (int)g_shared->height[slot];
    if ((w < 32) || (h < 32) || ((uint64_t)w * h > g_shared->capacity / 4))
        return;
    /* Rate-limit attempts as well as successes, including read-only installs. */
    g_still_saved_at = SDL_GetTicks();
    const unsigned char *src = g_pictures + (size_t)slot * g_shared->capacity;
    const uint32_t head[2] = {(uint32_t)(w / 2), (uint32_t)(h / 2)};
    std::vector<unsigned char> px((size_t)head[0] * head[1] * 4);
    for (uint32_t y = 0; y < head[1]; y++)
        for (uint32_t x = 0; x < head[0]; x++)
        {
            const unsigned char *a = src + ((size_t)(y * 2) * w + x * 2) * 4;
            unsigned char *o = &px[((size_t)y * head[0] + x) * 4];
            o[0] = a[0];
            o[1] = a[1];
            o[2] = a[2];
            o[3] = 255;
        }
    if (!has_scene_pixels(px.data(), (int)head[0], (int)head[1]))
        return;
#ifdef _WIN32
    FILE *f = _wfopen(still_file().c_str(), L"wb");
#else
    FILE *f = fopen(narrow(still_file()).c_str(), "wb");
#endif
    if (f == nullptr)
    {
        note("Background: unable to open the preview for writing");
        return;
    }
    const bool written = fwrite(head, 4, 2, f) == 2 && fwrite(px.data(), 1, px.size(), f) == px.size();
    if (fclose(f) != 0 || !written)
        note("Background: unable to save the preview");
}

bool start_process_impl(const std::wstring exe, const std::wstring dir)
{
    (void)dir;
    if ((g_shared == nullptr) || exe.empty())
        return false;
#ifdef _WIN32
    char name[64];
    snprintf(name, sizeof(name), "EndlessKeeperAttract_%lu", (unsigned long)GetCurrentProcessId());
    wchar_t args[1024];
    swprintf(args, 1024, L"\"%ls\" -attract %hs -level 1 -campaign levels/endless -seed %u -nointro -nosound -altinput -log attract.log"
        L" -cfg \"FRONTEND_RES=%dx%dw32 %dx%dw32 %dx%dw32\" -cfg INGAME_RES=%dx%dw32 -cfg FRAMES_PER_SECOND=30 -cfg AUTOMATIC_REPLAYS=FALSE -cfg FREEZE_GAME_ON_FOCUS_LOST=FALSE"
        L" -cfg CURSOR_EDGE_CAMERA_PANNING=FALSE -cfg API_ENABLED=FALSE",
        exe.c_str(), name, (unsigned)(SDL_GetPerformanceCounter() % 99999989u) + 1, VIEW_W, VIEW_H, VIEW_W, VIEW_H, VIEW_W, VIEW_H, VIEW_W, VIEW_H);
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    if (!CreateProcessW(exe.c_str(), args, nullptr, nullptr, FALSE, BELOW_NORMAL_PRIORITY_CLASS, nullptr, dir.c_str(), &si, &pi))
    {
        note("Background: the game could not be started (error %lu): %s", (unsigned long)GetLastError(), narrow(args).c_str());
        return false;
    }
    note("Background: started %s", narrow(args).c_str());
    start_mark("background started");
    CloseHandle(pi.hThread);
    {
        std::lock_guard<std::mutex> lock(g_proc_mx);
        g_process = pi.hProcess;
        g_started_at = SDL_GetTicks();
    }
#else
    const std::string res = std::to_string(VIEW_W) + "x" + std::to_string(VIEW_H) + "w32";
    const std::string seed = std::to_string(SDL_GetPerformanceCounter() % 99999989u + 1);
    pid_t pid = linux_launcher::spawn({narrow(exe), "-attract", map_name.substr(1), "-level", "1", "-campaign",
        "levels/endless", "-seed", seed, "-nointro", "-nosound", "-altinput", "-log", "attract.log",
        "-cfg", "FRONTEND_RES=" + res + " " + res + " " + res, "-cfg", "INGAME_RES=" + res,
        "-cfg", "FRAMES_PER_SECOND=30", "-cfg", "AUTOMATIC_REPLAYS=FALSE", "-cfg", "FREEZE_GAME_ON_FOCUS_LOST=FALSE",
        "-cfg", "CURSOR_EDGE_CAMERA_PANNING=FALSE", "-cfg", "API_ENABLED=FALSE",
        "-cfg", "BUILTIN_SERVER=OFF", "-cfg", "MATCHMAKING_SERVER=OFF"});
    if (!pid)
    {
        note("Background: could not start endlesskeeper");
        return false;
    }
    setpriority(PRIO_PROCESS, pid, 10);
    start_mark("background started");
    {
        std::lock_guard<std::mutex> lock(g_proc_mx);
        g_process = pid;
        g_started_at = SDL_GetTicks();
    }
#endif
    return true;
}

bool start_process()
{
    if ((g_shared == nullptr) || g_exe.empty())
        return false;
    join_spawn_thread();
    g_shared->frame = 0;
    g_shared->fade = 255;
    g_shared->caption[0] = '\0';
    g_seen = 0;
    g_have_picture = false;
    g_first_noted = false;
    g_live = g_shown = 0;
    {
        std::lock_guard<std::mutex> lock(g_proc_mx);
        g_spawning = true;
        g_started_at = SDL_GetTicks();
    }
    const std::wstring exe = g_exe, dir = g_dir;
    g_spawn_thread = std::thread([exe, dir]() {
        const bool started = start_process_impl(exe, dir);
        std::lock_guard<std::mutex> lock(g_proc_mx);
        if (!started)
        {
            ++g_quick_ends;
            g_retry_at = SDL_GetTicks() + 2000;
            note("Background: failed start %d of 3", g_quick_ends);
        }
        g_spawning = false;
    });
    return true;
}

} // namespace

bool engine_view_start(const std::wstring &game_exe, const std::wstring &game_dir)
{
    g_exe = game_exe;
    g_dir = game_dir;
#ifdef _WIN32
    if (GetFileAttributesW(game_exe.c_str()) == INVALID_FILE_ATTRIBUTES)
        return false;
    const DWORD capacity = (DWORD)VIEW_W * VIEW_H * 4, size = (DWORD)sizeof(AttractShared) + capacity * 2;
    char name[64];
    snprintf(name, sizeof(name), "EndlessKeeperAttract_%lu", (unsigned long)GetCurrentProcessId());
    g_map = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, size, name);
    if (g_map == nullptr)
        return false;
    g_shared = (AttractShared *)MapViewOfFile(g_map, FILE_MAP_ALL_ACCESS, 0, 0, 0);
    if (g_shared == nullptr)
        return false;
#else
    if (access(narrow(game_exe).c_str(), X_OK)) return false;
    const uint32_t capacity = frame_bytes;
    // The native engine opens "/" + the -attract argument (world_attract_configure).
    const std::string name = "/EndlessKeeperAttract_" + std::to_string(getpid()) + "_" +
        std::to_string(SDL_GetPerformanceCounter());
    const int fd = shm_open(name.c_str(), O_CREAT | O_EXCL | O_RDWR, 0600);
    if (fd < 0) return false;
    void *mem = MAP_FAILED;
    if (ftruncate(fd, map_bytes) == 0 && posix_fallocate(fd, 0, map_bytes) == 0)
        mem = mmap(nullptr, map_bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (mem == MAP_FAILED)
    {
        shm_unlink(name.c_str());
        return false;
    }
    map_name = name;
    g_shared = static_cast<AttractShared *>(mem);
#endif
    memset(g_shared, 0, sizeof(*g_shared));
    g_shared->magic = ATTRACT_MAGIC;
    g_shared->capacity = capacity;
#ifdef _WIN32
    g_shared->launcher_pid = GetCurrentProcessId();
#else
    g_shared->launcher_pid = getpid();
#endif
    g_pictures = (const unsigned char *)(g_shared + 1);
    g_wanted = true;
    return start_process();
}

void engine_view_attach(SDL_Renderer *renderer)
{
    g_ren = renderer;
    load_still();
}

void engine_view_pause()
{
    save_still();
    g_wanted = false;
    stop_process();
    g_have_picture = false;
    g_shown = 0;
}

void engine_view_resume()
{
    if ((g_shared == nullptr) || g_wanted)
        return;
    g_wanted = true;
    {
        std::lock_guard<std::mutex> lock(g_proc_mx);
        g_quick_ends = 0;
        g_retry_at = 0;
    }
    start_process();
}

void engine_view_shutdown()
{
    save_still();
    g_wanted = false;
    stop_process();
    if (g_tex != nullptr)
        SDL_DestroyTexture(g_tex);
    g_tex = nullptr;
    if (g_still != nullptr)
        SDL_DestroyTexture(g_still);
    g_still = nullptr;
#ifdef _WIN32
    if (g_shared != nullptr)
        UnmapViewOfFile(g_shared);
    g_shared = nullptr;
    if (g_map != nullptr)
        CloseHandle(g_map);
    g_map = nullptr;
#else
    if (g_shared) munmap(g_shared, map_bytes);
    g_shared = nullptr;
    if (!map_name.empty()) shm_unlink(map_name.c_str());
    map_name.clear();
#endif
}

void engine_view_update(float dt)
{
    if ((g_shared == nullptr) || (g_ren == nullptr))
        return;
    bool spawning = false;
    bool need_restart = false;
    {
        std::lock_guard<std::mutex> lock(g_proc_mx);
        spawning = g_spawning;
        if (!spawning)
        {
#ifdef _WIN32
            if (g_wanted && (g_process != nullptr) && (WaitForSingleObject(g_process, 0) == WAIT_OBJECT_0))
            {
                /* the game ended (its keeper fell, or it could not run): another, unless it keeps ending at once */
                DWORD code = 0;
                GetExitCodeProcess(g_process, &code);
                note("Background: the game ended after %d s (exit code %lu)", (int)((SDL_GetTicks() - g_started_at) / 1000), (unsigned long)code);
                CloseHandle(g_process);
                g_process = nullptr;
                g_quick_ends = (SDL_GetTicks() - g_started_at < 20000) ? g_quick_ends + 1 : 0;
                g_retry_at = SDL_GetTicks() + 2000;
                g_have_picture = false;
            }
            if (g_wanted && (g_process == nullptr) && (g_quick_ends < 3) && (SDL_GetTicks() >= g_retry_at))
                need_restart = true;
#else
            int code;
            if (g_wanted && g_process && linux_launcher::finished(g_process, code))
            {
                note("Background: the game ended (status %d)", code);
                g_process = 0;
                g_quick_ends = (SDL_GetTicks() - g_started_at < 20000) ? g_quick_ends + 1 : 0;
                g_retry_at = SDL_GetTicks() + 2000;
                g_have_picture = false;
            }
            if (g_wanted && !g_process && (g_quick_ends < 3) && (SDL_GetTicks() >= g_retry_at))
                need_restart = true;
#endif
        }
    }
    if (need_restart)
        start_process();
    const uint32_t frame = g_shared->frame;
    if ((frame != g_seen) && (frame > 0))
    {
        g_seen = frame;
        const uint32_t slot = (frame - 1) & 1;
        const int w = (int)g_shared->width[slot], h = (int)g_shared->height[slot];
        if ((w > 0) && (h > 0) && ((uint64_t)w * h <= g_shared->capacity / 4))
        {
            const unsigned char *pixels = g_pictures + (size_t)slot * g_shared->capacity;
            /* Consume the loading frame so a later fade change cannot make
               the old picture ready without a new frame from the game. */
            if (!g_have_picture && (g_shared->fade >= 80 || !has_scene_pixels(pixels, w, h)))
                return;
            if ((g_tex == nullptr) || (w != g_tex_w) || (h != g_tex_h))
            {
                if (g_tex != nullptr)
                    SDL_DestroyTexture(g_tex);
                g_have_picture = false;
                g_tex = SDL_CreateTexture(g_ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, w, h);
                if (g_tex != nullptr)
                {
                    SDL_SetTextureScaleMode(g_tex, SDL_SCALEMODE_LINEAR);
                    SDL_SetTextureBlendMode(g_tex, SDL_BLENDMODE_NONE);
                }
                g_tex_w = w;
                g_tex_h = h;
            }
            if (g_tex != nullptr && SDL_UpdateTexture(g_tex, nullptr, pixels, w * 4))
            {
                g_have_picture = true;
                if (!g_first_noted)
                {
                    g_first_noted = true;
                    note("Background: the first picture came %d ms after the game was started", (int)(SDL_GetTicks() - g_started_at));
                    start_mark("first picture");
                }
            }
        }
    }
    const float target = (g_have_picture && (g_shared->fade < 255)) ? 1.0f : 0.0f;
    const float shown_rate = (g_still != nullptr) ? 4.0f : 2.0f;
    g_shown += (target - g_shown) * std::min(1.0f, dt * shown_rate);
    /* A short blend on recovery. The first normal frame already contains the live scene. */
    g_live = std::max(0.0f, std::min(1.0f, g_live + (((target > 0) && (g_shared->fade < 60)) ? dt * 4.0f : -dt * 3.0f)));
    if (g_have_picture && (SDL_GetTicks() - g_still_saved_at > 30000))
        save_still();
}

bool engine_view_draw(ImDrawList *dl, float width, float height)
{
    const bool live = (g_tex != nullptr) && g_have_picture && (g_shown >= 0.004f);
    const bool still = (g_still != nullptr) && (g_live < 0.996f);
    if (!live && !still)
        return false;
    const int pic_w = live ? g_tex_w : g_still_w * 2, pic_h = live ? g_tex_h : g_still_h * 2;
    /* the picture covers the window, its middle where the launcher's boxes leave room: larger as needed, cut at the
       edges, never stretched */
    const float want_x = (g_focus_x >= 0) ? g_focus_x : width * 0.5f, want_y = (g_focus_y >= 0) ? g_focus_y : height * 0.5f;
    if (g_at_x < 0)
    {
        g_at_x = want_x;
        g_at_y = want_y;
    }
    g_at_x += (want_x - g_at_x) * 0.08f;
    g_at_y += (want_y - g_at_y) * 0.08f;
    const float half_w = std::max(g_at_x, width - g_at_x), half_h = std::max(g_at_y, height - g_at_y);
    const float scale = std::max(2.0f * half_w / (float)pic_w, 2.0f * half_h / (float)pic_h);
    const float w = pic_w * scale, h = pic_h * scale, x = g_at_x - w * 0.5f, y = g_at_y - h * 0.5f;
    const float fade = 1.0f - std::min(255u, (unsigned)g_shared->fade) / 255.0f;
    const int a = (int)(255.0f * g_shown * fade);
    if (live)
        dl->AddImage((ImTextureID)(intptr_t)g_tex, ImVec2(x, y), ImVec2(x + w, y + h), ImVec2(0, 0), ImVec2(1, 1), IM_COL32(a, a, a, 255));
    if (still)
        dl->AddImage((ImTextureID)(intptr_t)g_still, ImVec2(x, y), ImVec2(x + w, y + h), ImVec2(0, 0), ImVec2(1, 1),
            IM_COL32(255, 255, 255, (int)(255.0f * (1.0f - g_live))));
    return true;
}

void engine_view_focus(float x, float y)
{
    g_focus_x = x;
    g_focus_y = y;
}

void engine_view_reveal()
{
    if (engine_view_ready())
        g_live = g_shown = 1.0f;
}

bool engine_view_ready()
{
    return (g_shared != nullptr) && g_have_picture && (g_shared->fade < 80);
}

void start_mark(const char *what)
{
    std::lock_guard<std::mutex> lock(g_marks_mx);
    if (g_marks.size() < 40)
        g_marks.push_back({what, ms_since_process_began()});
}

std::string start_timing_line()
{
    std::lock_guard<std::mutex> lock(g_marks_mx);
    std::string line = "Launcher: start timing (ms since it began):";
    char buf[96];
    for (size_t i = 0; i < g_marks.size(); i++)
    {
        snprintf(buf, sizeof(buf), "%s %s %u", (i > 0) ? "," : "", g_marks[i].what, g_marks[i].ms);
        line += buf;
    }
    return line;
}

void engine_view_note(const char *text)
{
    note("%s", text);
}

void engine_view_set_dir(const std::wstring &game_dir)
{
    g_dir = game_dir;
}

const char *engine_view_caption()
{
    return ((g_shared != nullptr) && g_have_picture) ? g_shared->caption : "";
}
