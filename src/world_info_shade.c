/** @file world_info_shade.c
 *     Endless Keeper: local, read-only F3 shade. The canvas moves on every frame.
 *     Statistics and paint have separate clocks so neither depends on the simulation speed.
 */
#include "pre_inc.h"
#include "world_info_shade.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <SDL3/SDL.h>
#if defined(__i386__) || defined(__x86_64__)
#include <cpuid.h>
#endif
#include "bflib_datetm.h"
#include "bflib_enet.h"
#include "bflib_video.h"
#include "builtin_server.h"
#include "config_keeperfx.h"
#include "frontend.h"
#include "gui_frontmenu.h"
#include "kfx/platform/PlatformManager.h"
#include "kfx/renderer/RendererManager.h"
#include "lag_watch.h"
#include "local_camera.h"
#include "map_data.h"
#include "ui_molten.h"
#include "ui_safe_area.h"
#include "ver_defs.h"
#include "world_stream.h"
#include "world_creature_window.h"
#include "world_game_menu.h"
#include "world_inventory.h"
#include "world_keeper_panel.h"
#include "world_level_window.h"
#include "world_pentagram_screen.h"
#include "world_social_screen.h"
#include "post_inc.h"

#define HISTORY 40
#define MINT UIC(116, 231, 206, 255)
#define IVORY UIC(252, 243, 224, 255)
#define MUTED UIC(192, 187, 181, 255)
#define HAIRLINE UIC(255, 218, 164, 42)

static struct UmHost panel;
static struct {
    TbBool open, sampled, network, have_rate;
    float slide, fps[HISTORY], alloc_rate;
    uint32_t last_frame, last_fps, last_stats, last_paint;
    uint32_t tx, rx, tx_rate, rx_rate;
    int frames, samples, ping, hz, visible_height;
    long long resident, allocated, total, available;
    char cpu[64];
} shade;

void world_info_shade_reset(void)
{
    um_host_forget(&panel);
    memset(&shade, 0, sizeof(shade));
}

int world_info_shade_height(void)
{
    return shade.visible_height;
}

static void cpu_name(void)
{
#if defined(__i386__) || defined(__x86_64__)
    if (__get_cpuid_max(0x80000000u, NULL) >= 0x80000004u)
    {
        for (int i = 0; i < 3; ++i)
        {
            unsigned int words[4];
            if (!__get_cpuid(0x80000002u + i, &words[0], &words[1], &words[2], &words[3]))
                break;
            memcpy(shade.cpu + 16*i, words, 16);
        }
        char *name = shade.cpu;
        while (*name == ' ')
            ++name;
        memmove(shade.cpu, name, strlen(name) + 1);
    }
#endif
    if (!shade.cpu[0])
        snprintf(shade.cpu, sizeof(shade.cpu), "%d logical cores", SDL_GetNumLogicalCPUCores());
}

void world_info_shade_toggle(void)
{
    if (shade.slide == 0 && !shade.open)
    {
        shade.last_frame = shade.last_fps = (uint32_t)LbTimerClock();
        shade.last_paint = shade.last_frame - 100;
        shade.samples = shade.frames = 0;
        shade.sampled = shade.have_rate = false;
        if (!shade.cpu[0])
            cpu_name();
    }
    shade.open = !shade.open;
}

static void sample(uint32_t now)
{
    uint32_t dt = now - shade.last_fps;
    shade.frames++;
    if (dt >= 250)
    {
        memmove(shade.fps, shade.fps + 1, (HISTORY - 1) * sizeof(float));
        shade.fps[HISTORY - 1] = shade.frames * 1000.0f / dt;
        if (shade.samples < HISTORY)
            shade.samples++;
        shade.frames = 0;
        shade.last_fps = now;
    }

    dt = now - shade.last_stats;
    if (shade.sampled && dt < 1000)
        return;
    const long long previous = shade.allocated;
    const uint32_t tx = shade.tx, rx = shade.rx;
    lag_watch_memory_stats(&shade.resident, &shade.allocated, &shade.total, &shade.available);
    shade.have_rate = shade.sampled && previous >= 0 && shade.allocated >= 0;
    if (shade.have_rate)
        shade.alloc_rate = (shade.allocated - previous) * 1000.0f / (1024 * dt);
    const TbBool connected = enet_packet_totals(&shade.tx, &shade.rx);
    if (connected && shade.network && shade.sampled)
    {
        /* ENet's 32-bit counters wrap. Never reset them on behalf of the overlay. */
        shade.tx_rate = (uint32_t)(((uint64_t)(shade.tx - tx) * 1000 + dt / 2) / dt);
        shade.rx_rate = (uint32_t)(((uint64_t)(shade.rx - rx) * 1000 + dt / 2) / dt);
    }
    else
        shade.tx_rate = shade.rx_rate = 0;
    shade.network = connected;
    shade.ping = connected ? (int)GetPlayersPing() : 0;
    shade.hz = PlatformManager_GetDisplayRefreshRate();
    shade.last_stats = now;
    shade.sampled = true;
}

struct Column {
    struct UiCanvas *c;
    float x, y, w, u;
};

static void label(struct Column b, float y, float size, int align, UiColour colour, const char *str)
{
    const int font = size > 25 ? UiF_Num : UiF_Body;
    const float px = ui_text_fit(font, size * b.u, 0, b.w, str);
    ui_text_box(b.c, font, px, b.x, b.y + (y - 10) * b.u, b.w, 20 * b.u, align, colour, 0, false, str);
}

static void row(struct Column b, float y, const char *key, const char *value)
{
    struct Column value_box = b;
    const float gap = ui_text_width(UiF_Body, 16 * b.u, 0, key) + 9 * b.u;
    value_box.x += gap;
    value_box.w -= gap;
    label(b, y, 16, 0, MUTED, key);
    label(value_box, y, 17, 2, IVORY, value);
}

static void performance(struct Column b)
{
    char s[96];
    const float u = b.u;
    label(b, 12, 16, 0, UM_GOLD_HI, "PERFORMANCE");
    if (shade.samples)
        snprintf(s, sizeof(s), "%.0f FPS", shade.fps[HISTORY - 1]);
    else
        snprintf(s, sizeof(s), "-- FPS");
    struct Column number = b;
    number.w = 118 * u;
    label(number, 47, 32, 0, IVORY, s);

    const float left = b.x + 128 * u, base = b.y + 64 * u;
    const int count = max(12, shade.samples);
    const float step = (b.w - 128 * u) / count;
    float peak = 1;
    for (int i = HISTORY - shade.samples; i < HISTORY; i++)
        peak = fmaxf(peak, shade.fps[i]);
    for (int i = HISTORY - count; i < HISTORY; i++)
    {
        const float x = left + (i - HISTORY + count) * step;
        const float h = (i < HISTORY - shade.samples) ? 1 : 32 * shade.fps[i] / peak;
        ui_fill_rrect(b.c, x, base - h*u, x + step * .76f, base, .6f*u,
            i < HISTORY - shade.samples ? HAIRLINE : MINT, UIC(47, 161, 149, 90), false);
    }
    const char *mode = builtin_server_playing() ? "Built-in" : (shade.network ? "Remote" : "Local");
    row(b, 88, "Server", mode);
    if (shade.network)
        snprintf(s, sizeof(s), "%d ms", shade.ping);
    else
        snprintf(s, sizeof(s), "Offline");
    row(b, 114, "Round trip", s);
    snprintf(s, sizeof(s), "%u TX   %u RX", shade.tx_rate, shade.rx_rate);
    row(b, 140, "Packets/s", s);
}

static void compass(struct Column b, int angle)
{
    const float u = b.u, x = b.x + b.w - 19*u, y = b.y + 130*u;
    const float a = angle * (6.2831853f / (ANGLE_MASK + 1));
    const float dx = sinf(a)*u, dy = -cosf(a)*u;
    ui_stroke_rrect(b.c, x-18*u, y-18*u, x+18*u, y+18*u, 18*u, fmaxf(1,u), UIC(242,194,103,130));
    for (int sign = -1; sign <= 1; sign += 2)
    {
        const int n = 3;
        float points[] = {x + sign*14*dx, y + sign*14*dy, x + 5*dy, y - 5*dx, x - 5*dy, y + 5*dx};
        ui_fill_path(b.c, points, &n, 1, sign > 0 ? UM_GOLD_HI : UIC(157, 114, 71, 255));
    }
}

static void position(struct Column b)
{
    const struct Camera *cam = get_local_active_camera();
    const int x = cam->mappos.x.val, y = cam->mappos.y.val;
    int64_t sx, sy;
    world_slab_to_world(coord_slab(x), coord_slab(y), &sx, &sy);
    const int n = WORLD_CHUNK_SLABS;
    /* Floor division west and north of the origin keeps section coordinates in 0..15. */
    const int lx = (int)((sx % n + n) % n), ly = (int)((sy % n + n) % n);
    const int yaw = cam->rotation_angle_x & ANGLE_MASK;
    const char *const dirs[] = {"North", "NE", "East", "SE", "South", "SW", "West", "NW"};
    char s[96];
    label(b, 12, 16, 0, UM_GOLD_HI, "POSITION");
    snprintf(s, sizeof(s), "%.2f / %.2f / %.2f", sx * (double)STL_PER_SLB + (x % COORD_PER_SLB) / (double)COORD_PER_STL,
        sy * (double)STL_PER_SLB + (y % COORD_PER_SLB) / (double)COORD_PER_STL, cam->mappos.z.val / (double)COORD_PER_STL);
    row(b, 39, "XYZ", s);
    snprintf(s, sizeof(s), "%lld, %lld", (long long)sx, (long long)sy);
    row(b, 63, "Slab", s);
    snprintf(s, sizeof(s), "%lld, %lld", (long long)((sx-lx)/n), (long long)((sy-ly)/n));
    row(b, 87, "Chunk", s);
    compass(b, yaw);
    b.w -= 48*b.u;
    snprintf(s, sizeof(s), "%d, %d", lx, ly);
    row(b, 114, "Section-relative", s);
    snprintf(s, sizeof(s), "%s  %03d deg", dirs[((yaw+DEGREES_22_5) & ANGLE_MASK)/DEGREES_45],
        (yaw * 360 + DEGREES_180) / (ANGLE_MASK + 1) % 360);
    row(b, 140, "Facing", s);
}

static void memory(struct Column b)
{
    char s[80];
    label(b, 12, 16, 0, UM_GOLD_HI, "MEMORY");
    snprintf(s, sizeof(s), "%lld MiB", shade.resident / 1024);
    row(b, 39, "Game in RAM", shade.resident >= 0 ? s : "--");
    snprintf(s, sizeof(s), "%lld MiB", shade.allocated / 1024);
    row(b, 64, "Allocated", shade.allocated >= 0 ? s : "--");
    snprintf(s, sizeof(s), "%+.1f MiB/s", shade.alloc_rate);
    row(b, 89, "Net allocation", shade.have_rate ? s : "--");
    if (shade.total > 0 && shade.available >= 0)
    {
        const float used = (float)(shade.total - shade.available) / shade.total;
        snprintf(s, sizeof(s), "%.1f / %.1f GiB", (shade.total - shade.available)/1048576.0, shade.total/1048576.0);
        row(b, 119, "System RAM", s);
        const float y = b.y + 137*b.u, h = 7*b.u;
        ui_fill_rrect(b.c, b.x, y, b.x+b.w, y+h, h/2, HAIRLINE, HAIRLINE, false);
        ui_fill_rrect(b.c, b.x, y, b.x+b.w*used, y+h, h/2, UM_EMBER, UM_GOLD_HI, true);
    }
}

static void system_specs(struct Column b)
{
    const int type = RendererGetActiveType();
    const char *renderer = type == RENDERER_VULKAN ? "Vulkan" : (type == RENDERER_OPENGL ? "OpenGL" : "Software");
    char s[128];
    label(b, 12, 16, 0, UM_GOLD_HI, "SYSTEM");
    snprintf(s, sizeof(s), "%s   /   %d-bit game   /   %d threads", SDL_GetPlatform(), (int)(8*sizeof(void*)), SDL_GetNumLogicalCPUCores());
    label(b, 39, 17, 0, IVORY, s);
    label(b, 64, 17, 0, IVORY, shade.cpu);
    if (shade.hz > 0)
        snprintf(s, sizeof(s), "%d x %d   /   %d Hz", MyScreenWidth, MyScreenHeight, shade.hz);
    else
        snprintf(s, sizeof(s), "%d x %d", MyScreenWidth, MyScreenHeight);
    row(b, 89, "Display", s);
    row(b, 114, "Renderer", renderer);
    const char *gpu = RendererGetDeviceName();
    label(b, 140, 17, 0, IVORY, type == RENDERER_SOFTWARE ? "CPU rendering" : (*gpu ? gpu : "GPU unavailable"));
}

static void paint(struct UiCanvas *c, float u, int columns, float left, float width, uint32_t now)
{
    const float w = (float)c->w, h = (float)c->h, top = (float)ui_safe_top;
    const float line = fmaxf(1, u);
    const float pulse = .5f + .5f * sinf(now * .003f);
    ui_fill_rrect(c, 0, 0, w, h, 0, UIC(14, 14, 21, 247), UIC(26, 21, 25, 230), false);
    ui_fill_rrect(c, 0, 0, w, top+46*u, 0, UIC(106, 49, 27, 106), UIC(29, 22, 27, 0), true);
    ui_fill_rrect(c, left, top+46*u, left+width, top+46*u+line, 0, HAIRLINE, HAIRLINE, false);
    char version[96];
    snprintf(version, sizeof(version), "Endless Keeper  %d.%d.%d-%s %s", VER_MAJOR, VER_MINOR, VER_RELEASE, ENDLESS_RELEASE, ENDLESS_STAGE);
    ui_text_box(c, UiF_Head, 21*u, left, top, width-130*u, 46*u, 0, UM_LIGHT, 0, false, version);

    const float right = left + width, cy = top + 23*u;
    ui_glow_rrect(c, right-115*u, cy-4*u, right-107*u, cy+4*u, 4*u, 8*u, UIC(73, 240, 203, 50 + 90*pulse));
    ui_fill_rrect(c, right-115*u, cy-4*u, right-107*u, cy+4*u, 4*u, MINT, MINT, false);
    ui_text_box(c, UiF_Body, 15*u, right-98*u, top, 50*u, 46*u, 0, MINT, u, false, "LIVE");
    ui_stroke_rrect(c, right-38*u, cy-12*u, right, cy+12*u, 5*u, line, UIC(247, 217, 163, 155));
    ui_text_box(c, UiF_Body, 16*u, right-38*u, top, 38*u, 46*u, 1, UM_LIGHT, 0, false, "F3");

    const float gap = 36*u, pitch = (width+gap)/columns;
    for (int i = 0; i < 4; i++)
    {
        struct Column b = {c, left+(i%columns)*pitch, top+(58+166*(i/columns))*u, pitch-gap, u};
        if (i%columns)
            ui_fill_rrect(c, b.x-gap/2, b.y, b.x-gap/2+line, b.y+148*u, 0, HAIRLINE, HAIRLINE, false);
        if (i == 0) performance(b);
        if (i == 1) position(b);
        if (i == 2) memory(b);
        if (i == 3) system_specs(b);
    }
    if (columns == 2)
        ui_line_fade(c, left, top+215*u, right, line, HAIRLINE);
    /* A soft ember edge travels with the shade rather than flashing across the play area. */
    ui_fill_rrect(c, 0, h-10*u, w, h, 0, UIC(242, 116, 40, 0), UIC(239, 115, 53, 40), false);
    ui_fill_rrect(c, 0, h-2*line, w, h, 0, UIC(216, 105, 42, 195), UM_GOLD, true);
    ui_line_fade(c, w*(.32f+.06f*pulse), h-line, w*(.62f+.06f*pulse), 2*line, UM_LIGHT);
}

void world_info_shade_draw(void)
{
    if (!shade.open && shade.slide <= 0)
        return;
    if (world_game_menu_open() || world_creature_window_open() || world_keeper_panel_open() ||
        world_level_window_open() || world_inventory_open() || world_pentagram_screen_open() ||
        world_social_screen_open() || menu_is_active(GMnu_WORLD_BOSS_PICK))
        return;
    const uint32_t now = (uint32_t)LbTimerClock();
    /* A map or full-screen menu can keep this view hidden for minutes. */
    if (now - shade.last_frame > 1000)
    {
        shade.last_fps = now;
        shade.samples = shade.frames = 0;
        shade.sampled = false;
    }
    const float dt = (now - shade.last_frame) / 300.0f;
    shade.last_frame = now;
    shade.slide = shade.open ? fminf(1, shade.slide+dt) : fmaxf(0, shade.slide-dt);
    if (shade.slide <= 0)
    {
        shade.visible_height = 0;
        if (!shade.open)
            world_info_shade_reset();
        return;
    }
    sample(now);
    const float width = (float)(MyScreenWidth - ui_safe_left - ui_safe_right);
    const float height = (float)(MyScreenHeight - ui_safe_top - ui_safe_bottom);
    const float preferred = fmaxf(.8f, height / 920 * ui_scale_percent / 100);
    const int columns = width >= 1200 * fmaxf(.8f, preferred * .8f) ? 4 : 2;
    const float design_h = columns == 4 ? 224 : 390;
    const float u = fminf(preferred, fminf(width / (columns * 300), height * .82f / design_h));
    const int h = ui_safe_top + (int)ceilf(design_h * u);
    if (now - shade.last_paint >= 100 || panel.canvas.w != MyScreenWidth || panel.canvas.h != h)
    {
        shade.last_paint = now;
        char key[32];
        snprintf(key, sizeof(key), "%u", now);
        panel.name = "infoshade";
        panel.slot = UmSl_InfoShade;
        if (um_host_begin(&panel, MyScreenWidth, h, key))
        {
            const float inner = fminf(width-40*u, 1490*u);
            paint(&panel.canvas, u, columns, ui_safe_left + (width-inner)/2, inner, now);
            um_host_painted(&panel, now);
        }
    }
    const float ease = shade.slide * shade.slide * (3 - 2*shade.slide);
    shade.visible_height = (int)roundf(ease * h);
    um_host_show(&panel, 0, shade.visible_height - h);
}
