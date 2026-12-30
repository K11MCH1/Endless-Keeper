/** @file world_info_shade.c
 *     Endless Keeper: local, read-only F3 shade. The canvas moves on every frame.
 *     Statistics and paint have separate clocks so neither depends on the simulation speed.
 */
#include "pre_inc.h"
#include "world_text.h"
#include "world_info_shade.h"
#include "globals.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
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
#include "kfx/renderer/RendererCosts.h"
#include "bflib_keybrd.h"
#include "kjm_input.h"
#include "local_camera.h"
#include "local_possession.h"
#include "net_state.h"
#include "net_playout.h"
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

// Separate denominators: the driver can be submitting frame N while the
// game prepares N+1. Adding the two threads would double-count elapsed time.
enum { CostTurn, CostTerrain, CostSubmit, CostEffects, CostUI, CostOther, CostPresent,
       CostBusy, CostCap, CostBoth, CostPoll, CostGap, CostCount };
static const char *const game_names[CostCount] = {
    "Game turns", "Terrain and objects", "World drawing", "Scene effects", "Game UI", "Other drawing",
    "Present handoff", "Renderer busy", "FPS limiter", "Busy + limiter", "Input polling", "Unaccounted"
};
static const char *const render_names[RcCount] = {
    "World commands", "Antialiasing", "Bloom", "Supersampling resolve", "Dynamic lighting",
    "Heat shimmer", "Volumetric fog", "Depth fog", "Colour grading", "UI commands", "Frame fence",
    "Image acquire", "Queue submit", "Queue present / swap", "Other render work"
};

enum { FrameSamples = 4096 };
static struct {
    uint64_t main[CostCount], game_ns[CostCount], peak, samples[FrameSamples];
    uint64_t previous[CostCount], worst[CostCount], worst_frame;
    unsigned long worst_turn;
    struct RenderCosts render;
    int64_t last;
    unsigned frames, turns, displayed;
    double mean, p50, p95, p99, per_turn;
    uint32_t start, logged;
    int trace;
} costs;

static struct UmHost panel;
static struct {
    TbBool open, sampled, network, have_rate;
    TbBool detail, held, close_pending, link;
    float drop;
    int extra;
    float slide, fps[HISTORY], alloc_rate;
    uint32_t last_frame, last_fps, last_stats, last_paint, last_video;
    uint32_t tx, rx, tx_rate, rx_rate;
    int frames, samples, ping, hz, visible_height;
    long long resident, allocated, total, available;
    char cpu[64];
} shade;

static void reset_panel(void)
{
    um_host_forget(&panel);
    memset(&shade, 0, sizeof(shade));
}

void world_info_shade_reset(void)
{
    reset_panel();
    renderer_take_costs(&costs.render);
    memset(&costs,0,sizeof(costs));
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
        snprintf(shade.cpu, sizeof(shade.cpu), world_text("%d logical cores"), SDL_GetNumLogicalCPUCores());
}

static void world_info_shade_toggle(void)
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

void world_info_shade_keys(void)
{
    const TbBool down=lbKeyOn[KC_F3]!=0;
    if (!shade.held && is_key_pressed(KC_F3,KMod_NONE))
    {
        shade.close_pending=shade.open;
        if (!shade.open) world_info_shade_toggle();
    }
    if ((down || shade.held) && shade.open && is_key_pressed(KC_1,KMod_NONE))
    {
        clear_key_pressed(KC_1);
        shade.detail=!shade.detail;
        shade.close_pending=false;
        shade.last_paint=0;
        costs.logged=0;
    }
    if ((down || shade.held) && shade.open && netstate_remote_play() && is_key_pressed(KC_2,KMod_NONE))
    {
        clear_key_pressed(KC_2);
        shade.link = !shade.link;
        shade.close_pending = false;
        shade.last_paint = 0;
    }
    if (!down && shade.close_pending)
    {
        shade.close_pending=false;
        if (shade.open) world_info_shade_toggle();
    }
    shade.held=down;
    lbKeyPressed[KC_F3]=0; // keep the physical down state for F3+1
}

int world_info_offenders_height(void) { return shade.extra; }

void world_info_turn(int64_t ns)
{
    costs.main[CostTurn] += ns;
    ++costs.turns;
}

void world_info_gate(int64_t ns, int busy, int capped)
{
    costs.main[busy ? (capped ? CostBoth : CostBusy) : CostCap] += ns;
}

void world_info_ui(int64_t ns) { costs.main[CostUI] += ns; }
void world_info_poll(int64_t ns) { costs.main[CostPoll] += ns; }

void world_info_scene(int64_t terrain,int64_t submit,int64_t effects)
{
    costs.main[CostTerrain]+=terrain;
    costs.main[CostSubmit]+=submit;
    costs.main[CostEffects]+=effects;
}

static void cost_report(const char *thread,const char *const *names,const uint64_t *ns,int count,unsigned frames)
{
    if (!frames) return;
    uint64_t sum=0;
    for (int i=0;i<count;i++) sum+=ns[i];
    if (!sum) return;
    char text[512]={0};
    unsigned shown=0;
    for (int r=0;r<count;r++)
    {
        int i=-1;
        for (int j=0;j<count;j++)
            if (!(shown&(1u<<j)) && ns[j] && (i<0 || ns[j]>ns[i])) i=j;
        if (i<0) break;
        shown|=1u<<i;
        size_t n=strlen(text);
        snprintf(text+n,sizeof(text)-n," %s %.2fms (%.1f%%)",names[i],ns[i]/1e6/frames,100.0*ns[i]/sum);
    }
    SYNCLOG("Performance offenders | %s wall spans per frame (%u frames) |%s",thread,frames,text);
}

static int compare_ns(const void *a, const void *b)
{
    const uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

static double percentile(unsigned pct)
{
    return costs.samples[(costs.frames * pct + 99) / 100 - 1] / 1e6;
}

void world_info_frame(int64_t end, int64_t draw, int64_t present)
{
    static int trace_save;
    const uint32_t now = (uint32_t)LbTimerClock();
    if (!costs.last || end <= costs.last)
    {
        // The first handoff has no preceding gameplay frame. Exclude loading and menu costs.
        costs.trace = getenv("KFX_FRAME_TIMING") != NULL;
        trace_save = getenv("KFX_SAVE_TRACE") != NULL;
        costs.start = now;
        costs.last = end;
        costs.frames = costs.turns = 0;
        costs.peak = 0;
        memset(costs.main, 0, sizeof(costs.main));
        memset(costs.previous, 0, sizeof(costs.previous));
        renderer_take_costs(&costs.render);
        memset(&costs.render, 0, sizeof(costs.render));
        SYNCLOG("Performance startup | first draw %.2f ms handoff %.2f ms", draw/1e6, present/1e6);
        return;
    }
    const uint64_t elapsed = (uint64_t)(end - costs.last);
    costs.last = end;
    costs.samples[costs.frames++] = elapsed;
    costs.main[CostOther] += draw;
    costs.main[CostPresent] += present;
    if (trace_save)
    {
        uint64_t delta[CostCount];
        for (int i = 0; i < CostCount; ++i)
            delta[i] = costs.main[i] - costs.previous[i];
        SYNCLOG("BenchFrame %lu %lld %llu %lld %llu %lld %llu %llu", (unsigned long)get_gameturn(),
            (long long)end, (unsigned long long)elapsed, (long long)draw, (unsigned long long)delta[CostUI],
            (long long)present, (unsigned long long)delta[CostBusy], (unsigned long long)delta[CostTurn]);
    }
    if (elapsed > costs.peak)
    {
        costs.peak = elapsed;
        costs.worst_frame = renderer_last_sealed_frame();
        costs.worst_turn = (unsigned long)get_gameturn();
        for (int i = 0; i < CostCount; ++i)
            costs.worst[i] = costs.main[i] - costs.previous[i];
    }
    memcpy(costs.previous, costs.main, sizeof(costs.previous));
    if (now - costs.start < 1000 && costs.frames < FrameSamples) return;

    const uint64_t measured = costs.main[CostTerrain] + costs.main[CostSubmit] +
        costs.main[CostEffects] + costs.main[CostUI];
    const uint64_t draw_total = costs.main[CostOther];
    costs.main[CostOther] -= min(measured, draw_total);
    uint64_t wall = 0, known = 0;
    for (unsigned i = 0; i < costs.frames; ++i) wall += costs.samples[i];
    for (int i = 0; i < CostGap; ++i) known += costs.main[i];
    // Network yields can nest a draw in a turn. Report overlaps rather than wrapping the remainder.
    costs.main[CostGap] = wall > known ? wall - known : 0;
    memcpy(costs.game_ns, costs.main, sizeof(costs.game_ns));
    costs.displayed = costs.frames;
    costs.mean = wall / 1e6 / costs.frames;
    costs.per_turn = costs.turns ? costs.main[CostTurn] / 1e6 / costs.turns : 0;
    qsort(costs.samples, costs.frames, sizeof(costs.samples[0]), compare_ns);
    costs.p50 = percentile(50);
    costs.p95 = percentile(95);
    costs.p99 = percentile(99);
    renderer_take_costs(&costs.render);
    const TbBool detail = shade.open && shade.detail;
    const uint32_t interval = detail ? 5000 : (costs.peak >= 50000000 ? 10000 : 60000);
    if (costs.trace || !costs.logged || now - costs.logged >= interval)
    {
        costs.logged = now;
        SYNCLOG("Performance offenders | %dx%d %s %u frames / %u ms peak frame %.2fms | AA %d bloom %d supersampling %d%% lighting %d fog %d particles %d",
            MyScreenWidth,MyScreenHeight,RendererGetActiveType()==RENDERER_VULKAN ? "Vulkan" :
            RendererGetActiveType()==RENDERER_OPENGL ? "OpenGL" : "Software",
            costs.frames,(unsigned)(now-costs.start),costs.peak/1e6,(int)anti_aliasing_on,(int)bloom_level,
            (int)supersampling_percent,(int)dynamic_light_level,(int)volumetric_fog_level,(int)particles_level);
        SYNCLOG("Frame timing ms | mean %.3f p50 %.3f p95 %.3f p99 %.3f draw %.3f UI %.3f handoff %.3f busy %.3f cap %.3f both %.3f gap %.3f overlap %.3f turns %u per turn %.3f",
            costs.mean, costs.p50, costs.p95, costs.p99, draw_total/1e6/costs.frames,
            costs.game_ns[CostUI]/1e6/costs.frames, costs.game_ns[CostPresent]/1e6/costs.frames,
            costs.game_ns[CostBusy]/1e6/costs.frames, costs.game_ns[CostCap]/1e6/costs.frames,
            costs.game_ns[CostBoth]/1e6/costs.frames, costs.game_ns[CostGap]/1e6/costs.frames,
            known > wall ? (known-wall)/1e6/costs.frames : 0, costs.turns, costs.per_turn);
        // CostOther still holds inclusive draw in the per-frame snapshot.
        const uint64_t *w = costs.worst;
        const uint64_t accounted = w[CostTurn] + w[CostOther] + w[CostPresent] + w[CostBusy] +
            w[CostCap] + w[CostBoth] + w[CostPoll];
        SYNCLOG("Frame peak ms | frame %llu turn %lu total %.3f draw %.3f UI %.3f handoff %.3f busy %.3f cap %.3f both %.3f turns %.3f poll %.3f residual %.3f",
            (unsigned long long)costs.worst_frame, costs.worst_turn, costs.peak/1e6, w[CostOther]/1e6,
            w[CostUI]/1e6, w[CostPresent]/1e6, w[CostBusy]/1e6, w[CostCap]/1e6, w[CostBoth]/1e6,
            w[CostTurn]/1e6, w[CostPoll]/1e6, ((double)costs.peak - accounted)/1e6);
        if (costs.render.frames)
            SYNCLOG("Worker peak ms | frame %llu total %.3f fence %.3f present %.3f",
                (unsigned long long)costs.render.peak_frame, costs.render.peak_ns/1e6,
                costs.render.peak_fence/1e6, costs.render.peak_present/1e6);
        cost_report("main",game_names,costs.game_ns,CostCount,costs.frames);
        cost_report("render submission",render_names,costs.render.ns,RcCount,costs.render.frames);
        if (costs.render.gpu_samples)
        {
            const double divisor = 1e6 * costs.render.gpu_samples;
            SYNCLOG("GPU timing ms | %u retired samples | total %.3f upload + world %.3f resolve + post %.3f overlays + output %.3f",
                costs.render.gpu_samples, (costs.render.gpu_world + costs.render.gpu_post + costs.render.gpu_tail)/divisor,
                costs.render.gpu_world/divisor, costs.render.gpu_post/divisor, costs.render.gpu_tail/divisor);
        }
    }
    memset(costs.main, 0, sizeof(costs.main));
    memset(costs.previous, 0, sizeof(costs.previous));
    costs.frames = costs.turns = 0;
    costs.peak = 0;
    costs.start = now;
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
    key = world_text(key);
    struct Column value_box = b;
    const float space = 9 * b.u;
    const float value_width = fminf(b.w * 0.65f, ui_text_width(UiF_Body, 17 * b.u, 0, value));
    const float gap = fminf(b.w - value_width, ui_text_width(UiF_Body, 16 * b.u, 0, key) + space);
    value_box.x += gap;
    value_box.w -= gap;
    b.w = fmaxf(1.f, gap - space);
    label(b, y, 16, 0, MUTED, key);
    label(value_box, y, 17, 2, IVORY, value);
}

static void performance(struct Column b)
{
    char s[96];
    const float u = b.u;
    label(b, 12, 16, 0, UM_GOLD_HI, world_text("PERFORMANCE"));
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
    const char *mode = builtin_server_playing() ? world_text("Built-in") : (shade.network ? world_text("Remote") : world_text("Local"));
    row(b, 88, "Server", mode);
    if (shade.network)
        snprintf(s, sizeof(s), "%d ms", shade.ping);
    else
        snprintf(s, sizeof(s), "%s", world_text("Offline"));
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
    const char *const dirs[] = {world_text("North"), world_text("NE"), world_text("East"), world_text("SE"), world_text("South"), world_text("SW"), world_text("West"), world_text("NW")};
    char s[96];
    label(b, 12, 16, 0, UM_GOLD_HI, world_text("POSITION"));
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
    snprintf(s, sizeof(s), world_text("%s  %03d deg"), dirs[((yaw+DEGREES_22_5) & ANGLE_MASK)/DEGREES_45],
        (yaw * 360 + DEGREES_180) / (ANGLE_MASK + 1) % 360);
    row(b, 140, "Facing", s);
}

static void network_stats(struct Column b, TbBool playback)
{
    char s[80];
    const struct NetPlayout *p = netstate_playout();
    if (playback)
    {
        label(b, 12, 16, 0, UM_GOLD_HI, world_text("PLAYBACK"));
        snprintf(s, sizeof(s), "%.1f Hz", p->arrival_period > 0 ? 1000/p->arrival_period : 0);
        row(b, 39, "State updates", s);
        snprintf(s, sizeof(s), "%d", netstate_client_queued());
        row(b, 64, "Queued turns", s);
        snprintf(s, sizeof(s), "%.0f / %.0f ms", p->depth, p->target);
        row(b, 89, "Delay / target", s);
        snprintf(s, sizeof(s), "%u", (unsigned)p->underruns);
        row(b, 114, "Buffer underruns", s);
        snprintf(s, sizeof(s), "%u", (unsigned)local_possession_corrections());
        row(b, 140, "Walk corrections", s);
        return;
    }
    label(b, 12, 16, 0, UM_GOLD_HI, world_text("NETWORK"));
    snprintf(s, sizeof(s), "%.1f TPS", p->period > 0 ? 1000/p->period : 0);
    row(b, 39, "Server", s);
    snprintf(s, sizeof(s), "%.1f ms", p->jitter);
    row(b, 64, "Arrival jitter", s);
    snprintf(s, sizeof(s), "%u%%", GetPacketLoss(SERVER_ID));
    row(b, 89, "Packet loss", s);
    snprintf(s, sizeof(s), "%u", (unsigned)netstate_server_retries());
    row(b, 114, "Retransmissions", s);
    snprintf(s, sizeof(s), "TX %.1f    RX %.1f KiB/s", GetUploadRateBytesPerSecond()/1024.,
        GetDownloadRateBytesPerSecond()/1024.);
    label(b, 140, 17, 0, IVORY, s);
}

static void memory(struct Column b)
{
    if (shade.link && netstate_remote_play()) { network_stats(b, true); return; }
    char s[80];
    label(b, 12, 16, 0, UM_GOLD_HI, world_text("MEMORY"));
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
    if (shade.link && netstate_remote_play()) { network_stats(b, false); return; }
    const int type = RendererGetActiveType();
    const char *renderer = type == RENDERER_VULKAN ? "Vulkan" : (type == RENDERER_OPENGL ? "OpenGL" : world_text("Software"));
    char s[128];
    label(b, 12, 16, 0, UM_GOLD_HI, world_text("SYSTEM"));
    snprintf(s, sizeof(s), world_text("%s   /   %d-bit game   /   %d threads"), SDL_GetPlatform(), (int)(8*sizeof(void*)), SDL_GetNumLogicalCPUCores());
    label(b, 39, 17, 0, IVORY, s);
    label(b, 64, 17, 0, IVORY, shade.cpu);
    if (shade.hz > 0)
        snprintf(s, sizeof(s), "%d x %d   /   %d Hz", MyScreenWidth, MyScreenHeight, shade.hz);
    else
        snprintf(s, sizeof(s), "%d x %d", MyScreenWidth, MyScreenHeight);
    row(b, 89, "Display", s);
    row(b, 114, "Renderer", renderer);
    const char *gpu = RendererGetDeviceName();
    label(b, 140, 17, 0, IVORY, type == RENDERER_SOFTWARE ? world_text("CPU rendering") : (*gpu ? gpu : world_text("GPU unavailable")));
}

static void video_memory(struct Column b)
{
    struct RenderMemory v;
    renderer_read_memory(&v);
    label(b, 15, 18, 0, UM_GOLD_HI, world_text("Video memory"));
    if (!v.width)
    {
        label(b, 40, 15, 0, MUTED, world_text("Sampling..."));
        return;
    }
    const double mib = 1024.0 * 1024.0;
    char s[80];
    snprintf(s, sizeof(s), "%.1f MiB", (v.assets + v.targets + v.buffers) / mib);
    row(b, 42, "In use", s);
    snprintf(s, sizeof(s), "%.1f MiB", v.assets / mib);
    row(b, 64, "Game assets", s);
    snprintf(s, sizeof(s), "%.1f MiB", v.targets / mib);
    row(b, 86, "Screen targets", s);
    snprintf(s, sizeof(s), "%d x %d", v.width, v.height);
    row(b, 108, "Resolution", s);
    snprintf(s, sizeof(s), "%.1f MiB", v.buffers / mib);
    row(b, 130, "Buffers", s);
    label(b, 162, 15, 0, MINT, world_text("Creature cache"));
    snprintf(s, sizeof(s), world_text("%d / %d   (peak %d)"), v.pages, v.capacity, v.peak);
    row(b, 185, "Layers", s);
    snprintf(s, sizeof(s), "%d", v.grows);
    row(b, 207, "Grows", s);
    snprintf(s, sizeof(s), "%llu", (unsigned long long)v.evictions);
    row(b, 229, "Evictions", s);
    if (v.lookups)
        snprintf(s, sizeof(s), "%.1f%%", 100.0 * v.hits / v.lookups);
    row(b, 251, "Hit rate", v.lookups ? s : "--");
    label(b, 283, 15, 0, MINT, world_text("Tile sets"));
    snprintf(s, sizeof(s), world_text("%d / %d   (peak %d)"), v.tiles, v.tile_capacity, v.tile_peak);
    row(b, 306, "Layers", s);
}

static void offenders(struct Column b)
{
    label(b,15,18,0,UM_GOLD_HI,world_text("Performance offenders"));
    char timing[160];
    if (costs.displayed)
    {
        snprintf(timing,sizeof(timing),world_text("Frame %.2f ms    P95 %.2f    P99 %.2f"), costs.mean, costs.p95, costs.p99);
        label(b,37,14,0,IVORY,timing);
    }
    float y=58;
    for (int pass=0;pass<2;pass++)
    {
        const uint64_t *ns=pass ? costs.render.ns : costs.game_ns;
        const char *const *names=pass ? render_names : game_names;
        const int count=pass ? RcCount : CostCount;
        uint64_t total=0;
        for (int i=0;i<count;i++) total+=ns[i];
        if (pass && !total) continue;
        const unsigned frames = pass ? costs.render.frames : costs.displayed;
        if (pass && costs.render.gpu_samples)
            snprintf(timing,sizeof(timing),world_text("Render worker    GPU %.2f ms"),
                (costs.render.gpu_world + costs.render.gpu_post + costs.render.gpu_tail)/1e6/costs.render.gpu_samples);
        else if (pass)
            snprintf(timing,sizeof(timing),"%s",world_text("Render worker"));
        else
            snprintf(timing,sizeof(timing),world_text("Main thread    %.2f ms / turn"), costs.per_turn);
        label(b,y,14,0,MINT,timing);
        y+=22;
        if (!total) { label(b,y,15,0,MUTED,world_text("Sampling…")); break; }
        unsigned shown=0;
        for (int r=0;r<5;r++)
        {
            int best=-1;
            for (int i=0;i<count;i++)
                if (!(shown&(1u<<i)) && ns[i] && (best<0 || ns[i]>ns[best])) best=i;
            if (best<0) break;
            shown|=1u<<best;
            char value[24];
            snprintf(value,sizeof(value),"%.2f ms  %.0f%%",ns[best]/1e6/frames,100.0*ns[best]/total);
            row(b,y,names[best],value);
            y+=21;
        }
        y+=6;
    }
}

static void paint(struct UiCanvas *c, float u, int columns, float left, float width, uint32_t now)
{
    const float w = (float)c->w, h = (float)c->h-shade.extra, top = (float)ui_safe_top;
    const float line = fmaxf(1, u);
    const float pulse = .5f + .5f * sinf(now * .003f);
    ui_fill_rrect(c, 0, 0, w, h, 0, UIC(14, 14, 21, 247), UIC(26, 21, 25, 230), false);
    ui_fill_rrect(c, 0, 0, w, top+46*u, 0, UIC(106, 49, 27, 106), UIC(29, 22, 27, 0), true);
    ui_fill_rrect(c, left, top+46*u, left+width, top+46*u+line, 0, HAIRLINE, HAIRLINE, false);
    char version[96];
    snprintf(version, sizeof(version), "Endless Keeper  %d.%d.%d-%s %s" ENDLESS_EDITION_SUFFIX, VER_MAJOR, VER_MINOR, VER_RELEASE, ENDLESS_RELEASE, ENDLESS_STAGE);
    const TbBool remote = netstate_remote_play();
    ui_text_box(c, UiF_Head, 21*u, left, top, width-(remote ? 280 : 204)*u, 46*u, 0, UM_LIGHT, 0, false, version);

    const float right = left + width, cy = top + 23*u;
    const float live = right-(remote ? 263 : 189)*u;
    if (remote)
    {
        ui_stroke_rrect(c, right-186*u, cy-12*u, right-122*u, cy+12*u, 5*u, line, shade.link ? MINT : UIC(247, 217, 163, 155));
        ui_text_box(c, UiF_Body, 16*u, right-186*u, top, 64*u, 46*u, 1, shade.link ? MINT : UM_LIGHT, 0, false, "F3 + 2");
    }
    ui_glow_rrect(c, live, cy-4*u, live+8*u, cy+4*u, 4*u, 8*u, UIC(73, 240, 203, 50 + 90*pulse));
    ui_fill_rrect(c, live, cy-4*u, live+8*u, cy+4*u, 4*u, MINT, MINT, false);
    const char *live_text = world_text("LIVE");
    ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, 15*u, u, 54*u, live_text), live+17*u, top, 54*u, 46*u, 0, MINT, u, false, live_text);
    ui_stroke_rrect(c, right-112*u, cy-12*u, right-48*u, cy+12*u, 5*u, line, shade.detail ? MINT : UIC(247, 217, 163, 155));
    ui_text_box(c, UiF_Body, 16*u, right-112*u, top, 64*u, 46*u, 1, shade.detail ? MINT : UM_LIGHT, 0, false, "F3 + 1");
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
        if (i == 2 && !(columns==2 && shade.extra>0)) memory(b);
        if (i == 3 && !(columns==2 && shade.extra>0 && RendererIsGPUBackend())) system_specs(b);
    }
    if (columns == 2)
        ui_line_fade(c, left, top+215*u, right, line, HAIRLINE);
    /* A soft ember edge travels with the shade rather than flashing across the play area. */
    ui_fill_rrect(c, 0, h-10*u, w, h, 0, UIC(242, 116, 40, 0), UIC(239, 115, 53, 40), false);
    ui_fill_rrect(c, 0, h-2*line, w, h, 0, UIC(216, 105, 42, 195), UM_GOLD, true);
    ui_line_fade(c, w*(.32f+.06f*pulse), h-line, w*(.62f+.06f*pulse), 2*line, UM_LIGHT);
    if (shade.extra>0)
    {
        // Move the lower cells below the unfolding rows on narrow screens.
        const float span=pitch-gap, y=columns==2 ? top+216*u : h;
        ui_fill_rrect(c,left-12*u,y,left+span+12*u,y+shade.extra,7*u,UIC(35,26,25,250),UIC(15,14,19,245),false);
        struct Column b={c,left,y+6*u,span,u};
        offenders(b);
        if (columns==2)
        {
            ui_fill_rrect(c,left-12*u,y+shade.extra,left+span+12*u,c->h,0,UIC(18,16,22,255),UIC(26,21,25,255),false);
            b.y=top+224*u+shade.extra;
            memory(b);
        }
        if (RendererIsGPUBackend())
        {
            b.x += pitch;
            b.y = y+6*u;
            ui_fill_rrect(c,b.x-12*u,y,b.x+span+12*u,y+shade.extra,7*u,UIC(35,26,25,250),UIC(15,14,19,245),false);
            video_memory(b);
            if (columns==2)
            {
                ui_fill_rrect(c,b.x-12*u,y+shade.extra,b.x+span+12*u,c->h,0,UIC(18,16,22,255),UIC(26,21,25,255),false);
                b.y=top+224*u+shade.extra;
                system_specs(b);
            }
        }
    }
}

struct ShadeLayout { int columns; float design_h, u; };

static struct ShadeLayout shade_layout(float width, float height, int scale)
{
    const float preferred = fmaxf(.8f, height / 920 * scale / 100);
    const int columns = width >= 1200 * fmaxf(.8f, preferred * .8f) ? 4 : 2;
    const float design_h = columns == 4 ? 224 : 390;
    const float u = fminf(preferred, fminf(width / (columns * 300), height * .96f / (design_h + (RendererIsGPUBackend() ? 342 : 204))));
    const struct ShadeLayout layout = {columns, design_h, u};
    return layout;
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
            reset_panel();
        return;
    }
    sample(now);
    if (shade.detail && RendererIsGPUBackend() && (!shade.last_video || now - shade.last_video >= 1000))
    {
        shade.last_video = now;
        renderer_request_memory();
    }
    const float width = (float)(MyScreenWidth - ui_safe_left - ui_safe_right);
    const float height = (float)(MyScreenHeight - ui_safe_top - ui_safe_bottom);
    const struct ShadeLayout layout = shade_layout(width, height, ui_scale_percent);
    const float u = layout.u, design_h = layout.design_h;
    const int columns = layout.columns;
    shade.drop=fminf(1,fmaxf(0,shade.drop+(shade.detail ? 1 : -1)*dt*2));
    const float detail_h=RendererIsGPUBackend() ? 342 : 204;
    const int main_h=ui_safe_top+(int)ceilf(design_h*u);
    shade.extra=(int)ceilf(shade.drop*detail_h*u);
    const int h=main_h+shade.extra;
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
