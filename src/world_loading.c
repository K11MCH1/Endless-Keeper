/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_loading.c
 *     Endless Keeper (2026-12-09): the world's loading screen with a progress bar (see world_loading.h).
 * @par How:
 *     The bar is in two halves. The first is the built-in server's: its process writes how far it is to a small file
 *     at each of its level-load phases (builtin_server_child_progress), which its game reads while it waits
 *     (builtin_server_frontend_tick). The second is this game's: the join, its own load of the level (the same
 *     phases), and the wait for the server's first keyframe. A step puts the bar at its share and lets it creep
 *     towards the next step's while it takes time, so the bar never stands still and never goes back.
 *     The disc is the loading picture (world_curtain.c: the user's upscaled copy on OpenGL and Vulkan), drawn smaller
 *     at the top middle with black round it; the bar and its line are a Molten picture of their own (ui_molten.c).
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_text.h"
#include "world_loading.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "bflib_basics.h"
#include "bflib_datetm.h"
#include "bflib_video.h"
#include "builtin_server.h"
#include "timer.h"
#include "ui_molten.h"
#include "vidmode.h"
#include "world_curtain.h"
#include "scrcapt.h"
#include <stdlib.h>
#include "kfx/renderer/RendererManager.h"
#include "dm_lobby.h"
#include "config_keeperfx.h"
#include "config.h"
#include "config_creature.h"
#include "world_keeper_panel.h"
#include "post_inc.h"

#define WL_LONGEST_MS 120000 /* (a start that never ends doesn't keep the player behind it: the menu again) */

static struct {
    TbBool on;
    TbBool creating;      /* Create World (else Play: a save) */
    TbClockMSec since;    /* the click */
    float at, next;       /* the bar's share at this step and at the next */
    TbClockMSec step_at;  /* when this step came */
    int what;             /* its line (enum WorldLoadingWhat) */
    float shown;          /* the bar as drawn */
    TbClockMSec shown_at;
} wl;

static struct UmHost wl_host, dm_load_host;

/** In the built-in server: the level phase before this one (its GameSetup phases come between others). */
static int wl_child_last = -1;
/** In the game: the same for its own load. */
static int wl_game_last = -1;

static const char *wl_words(int what)
{
    switch (what)
    {
    case WlW_Start: return wl.creating ? world_text("Starting a new world...") : world_text("Starting the world...");
    case WlW_Game: return world_text("Loading the game...");
    case WlW_Rules: return world_text("Loading creatures and rules...");
    case WlW_World: return wl.creating ? world_text("Generating the world...") : world_text("Loading the saved world...");
    case WlW_Open: return world_text("Opening the world...");
    case WlW_Join: return world_text("Joining the world...");
    case WlW_Load: return world_text("Loading the world...");
    case WlW_Receive: return world_text("Receiving the world...");
    default: return world_text("Loading...");
    }
}

void world_loading_start(TbBool creating)
{
    memset(&wl, 0, sizeof(wl));
    wl.on = true;
    wl.creating = creating;
    wl.since = LbTimerClock();
    wl.step_at = wl.since;
    wl.shown_at = wl.since;
    wl.next = 0.18f;
    wl.what = WlW_Start;
    wl_game_last = -1;
    SYNCLOG("World loading: the loading screen comes up (%s)", creating ? "Create World" : "Play");
}

void world_loading_stop(const char *why)
{
    if (!wl.on)
        return;
    wl.on = false;
    um_host_forget(&wl_host);
    um_host_forget(&dm_load_host);
    SYNCLOG("World loading: the loading screen goes after %lu ms%s%s", (unsigned long)(LbTimerClock() - wl.since),
        (why != NULL) ? ": " : "", (why != NULL) ? why : "");
}

TbBool world_loading_on(void)
{
    if (wl.on && (LbTimerClock() - wl.since > WL_LONGEST_MS))
        world_loading_stop("its longest");
    return wl.on;
}

void world_loading_step(float at, float next, int what)
{
    if (!wl.on || (at < wl.at) || ((at == wl.at) && (what == wl.what)))
        return;
    wl.at = at;
    wl.next = max(next, at);
    wl.what = what;
    wl.step_at = LbTimerClock();
    SYNCLOG("World loading: %.0f%%, %s (%lu ms after the click)", (double)(at * 100.0f), wl_words(what),
        (unsigned long)(wl.step_at - wl.since));
}

void world_loading_server_step(float at, float next, int what)
{
    /* (the server's process is the bar's first half and a little: it takes most of the time) */
    world_loading_step(0.02f + 0.53f * at, 0.02f + 0.53f * next, what);
}

void world_loading_phase(int kind)
{
    if (builtin_server_child())
    {
        float at = 0.0f, next = 0.0f;
        int what = WlW_Game;
        switch (kind)
        {
        case LevelLoadTime_EngineStartup: at = 0.30f; next = 0.70f; what = WlW_Game; break;
        case LevelLoadTime_Sprites:       at = 0.70f; next = 0.72f; what = WlW_Rules; break;
        case LevelLoadTime_Configs:       at = 0.72f; next = 0.78f; what = WlW_Rules; break;
        case LevelLoadTime_Data:          at = 0.80f; next = 0.86f; what = WlW_World; break;
        case LevelLoadTime_Navigation:    at = 0.92f; next = 0.94f; what = WlW_World; break;
        case LevelLoadTime_Total:         at = 0.97f; next = 1.00f; what = WlW_Open; break;
        case LevelLoadTime_GameSetup:
            if (wl_child_last == LevelLoadTime_Data)
            {
                at = 0.86f; next = 0.92f; what = WlW_World; /* (world_level_start: the ground round the start) */
            } else
            if (wl_child_last == LevelLoadTime_Navigation)
            {
                at = 0.94f; next = 0.97f; what = WlW_Open;
            } else
            {
                at = 0.78f; next = 0.80f; what = WlW_Rules;
            }
            break;
        default:
            return;
        }
        wl_child_last = kind;
        builtin_server_child_progress(at, next, what);
        return;
    }
    if (!world_loading_on())
        return;
    float at = 0.0f, next = 0.0f;
    int what = WlW_Load;
    switch (kind)
    {
    case LevelLoadTime_EngineStartup: at = 0.62f; next = 0.66f; break;
    case LevelLoadTime_Sprites:       at = 0.66f; next = 0.68f; break;
    case LevelLoadTime_Configs:       at = 0.68f; next = 0.74f; break;
    case LevelLoadTime_Data:          at = 0.76f; next = 0.80f; break;
    case LevelLoadTime_Navigation:    at = 0.84f; next = 0.86f; break;
    case LevelLoadTime_Total:         at = 0.90f; next = 0.99f; what = WlW_Receive; break;
    case LevelLoadTime_GameSetup:
        if (wl_game_last == LevelLoadTime_Data)
        {
            at = 0.80f; next = 0.84f;
        } else
        if (wl_game_last == LevelLoadTime_Navigation)
        {
            at = 0.86f; next = 0.90f;
        } else
        {
            at = 0.74f; next = 0.76f;
        }
        break;
    default:
        return;
    }
    if (dm_room.loading) dm_load_progress((int)(at*100));
    wl_game_last = kind;
    world_loading_step(at, next, what);
    world_loading_frame(); /* (the level loads without frames of its own: the bar moves at each phase) */
}

/** The bar as drawn now: towards this step's share, creeping on towards the next one's while the step takes time. */
static float wl_advance(void)
{
    const TbClockMSec now = LbTimerClock();
    const float since_step = (float)(now - wl.step_at);
    const float target = wl.at + (wl.next - wl.at) * 0.9f * (1.0f - expf(-since_step / 1500.0f));
    const float dt = (float)(now - wl.shown_at);
    wl.shown_at = now;
    const float k = 1.0f - expf(-max(dt, 0.0f) / 90.0f);
    const float shown = wl.shown + (target - wl.shown) * k;
    if (shown > wl.shown)
        wl.shown = min(shown, 1.0f);
    return wl.shown;
}

/* New keepers have no profile before the world exists. Give each one a creature
 * portrait from their faction using the same portrait atlas as the Keeper panel. */
static TbBool dm_loading_draw(void)
{
    const int sw = MyScreenWidth, sh = MyScreenHeight;
    const struct DmRoster *r = &dm_room.roster;
    if (!r->count || sw <= 0 || sh <= 0) return false;
    const int columns = r->count > 7 ? 2 : 1, rows = (r->count+columns-1)/columns;
    const float u = fminf(fminf(sw/640.f,sh/fmaxf(460.f,rows*54.f+78.f)),sh/480.f*max(50,ui_scale_percent)/100.f);
    const TbBool classic = window_style == WinStyle_Classic;
    const struct UmStyle st = {u,classic || um_host_flat()};
    int faces[DmMaxRealms] = {0};
    static const char *const portraits[2][8] = {
        {"WARLOCK","TROLL","ORC","DRAGON","BILE_DEMON","DARK_MISTRESS","DEMONSPAWN","FLY"},
        {"SKELETON","GHOST","VAMPIRE","ZOMBIE","LICH","WIGHT","SHADOW","VAMPIRE_LORD"}
    };
    const float x0 = (sw-308*columns*u)/2, y0 = (sh-(rows*54+58)*u)/2;
    const unsigned char *portrait[DmMaxRealms];
    int fw[DmMaxRealms] = {0}, fh[DmMaxRealms] = {0};
    struct UmPart changes[DmMaxRealms+1];
    int n = 0;
    um_part(changes,&n,1,0,0,y0+35*u,sw,18*u,4*u,(uint32_t)dm_room.download);
    uint32_t key = um_hash("%d %d %d",r->count,classic,ui_scale_percent);
    for (int i = 0; i < r->count; ++i) {
        const struct DmMember *m = &r->member[i];
        faces[i] = get_id(creature_desc,portraits[m->faction][i%8]);
        if (faces[i] <= 0) faces[i] = get_id(creature_desc,"IMP");
        portrait[i] = world_keeper_panel_face(faces[i],&fw[i],&fh[i]);
        key = key*257u + um_hash("%s %d %d %d %d %d %d",m->name,m->slot,m->bot,m->colour,
            dm_shade(i),faces[i],portrait[i] != NULL);
        const float x = x0+(i%columns)*308*u, y = y0+(58+(i/columns)*54)*u;
        um_part(changes,&n,1,0,x+55*u,y+4*u,234*u,36*u,12*u,m->progress);
    }
    char tag[80];
    snprintf(tag,sizeof(tag),"dm %u",key);
    struct UmHost *host = &dm_load_host;
    host->name = "dm_loading";
    host->slot = UmSl_Front2;
    const TbBool full = um_host_begin(host,sw,sh,tag);
    if (!host->canvas.px || host->canvas.w != sw || host->canvas.h != sh) return false;
    const TbBool redraw = um_host_base_begin(host,tag);
    const TbBool cached = host->base.px && host->base.w == sw && host->base.h == sh;
    /* The portrait atlas and roster may become ready during loading. Progress
       alone never invalidates static art. Fall back to a full draw on low memory. */
    if (redraw || !cached) {
        struct UiCanvas *c = cached ? &host->base : &host->canvas;
        ui_fill_rrect(c,0,0,sw,sh,0,UIC(32,18,14,255),UIC(9,6,10,255),true);
        ui_text_box(c,UiF_Head,24*u,0,y0,sw,38*u,1,UM_GOLD,0,true,world_text("Deathmatch"));
        for (int i = 0; i < r->count; ++i) {
            const struct DmMember *m = &r->member[i];
            const float x = x0+(i%columns)*308*u, y = y0+(58+(i/columns)*54)*u;
            const float rad = classic ? 0 : 6*u;
            uint8_t rgb[3];
            dm_colour_rgb(m->colour,dm_shade(i),rgb);
            ui_fill_rrect(c,x,y,x+302*u,y+49*u,rad,UIC(55,38,33,255),UIC(28,21,23,255),true);
            ui_stroke_rrect(c,x,y,x+302*u,y+49*u,rad,max(1,u),UIC(151,105,55,255));
            if (portrait[i]) ui_image(c,x+5*u,y+4*u,41*u,41*u,portrait[i],fw[i],fh[i],rad);
            ui_stroke_rrect(c,x+4*u,y+4*u,x+46*u,y+45*u,rad,max(1,u),UIC(rgb[0],rgb[1],rgb[2],255));
            char name[64];
            if (m->bot) snprintf(name,sizeof(name),"%s %d",world_text("AI"),m->slot);
            else snprintf(name,sizeof(name),"%s",m->name);
            ui_text_box(c,UiF_Head,ui_text_fit(UiF_Head,14*u,0,182*u,name),x+55*u,y+4*u,182*u,23*u,0,UM_BRIGHT,0,true,name);
        }
    }
    if (!cached || um_host_parts(host,changes,n,full || redraw)) {
        struct UiCanvas *c = &host->canvas;
        if (!cached) host->nparts = 0;
        char phase[140];
        if (dm_room.download == 100)
            snprintf(phase,sizeof(phase),"%s",world_text("Map downloaded"));
        else if (dm_room.download >= 0 && dm_room.download < 100)
            snprintf(phase,sizeof(phase),world_text("Downloading map... %d%%"),dm_room.download);
        else snprintf(phase,sizeof(phase),"%s",world_text("Loading..."));
        ui_text_box(c,UiF_Body,12*u,0,y0+35*u,sw,18*u,1,UM_SOFT,0,false,phase);
        for (int i = 0; i < r->count; ++i) {
            const struct DmMember *m = &r->member[i];
            const float x = x0+(i%columns)*308*u, y = y0+(58+(i/columns)*54)*u;
            char pct[12];
            snprintf(pct,sizeof(pct),"%d%%",m->progress);
            ui_text_box(c,UiF_Body,12*u,x+241*u,y+4*u,48*u,23*u,2,UM_SOFT,0,false,pct);
            um_bar(c,&st,x+55*u,y+31*u,x+289*u,y+39*u,m->progress/100.f);
        }
        um_host_parts_end(host);
        um_host_painted(host,0);
    }
    um_host_show(host,0,0);
    static int last_pct = -1;
    int slowest = 100;
    for (int i = 0; i < r->count; ++i) slowest = min(slowest,r->member[i].progress);
    if (getenv("KFX_LOADING_SHOT") && slowest != last_pct) {
        char file[64];
        last_pct = slowest;
        snprintf(file,sizeof(file),"scrshots/dm_load_%d.png",last_pct);
        take_screenshot(file);
    }
    return true;
}

TbBool world_loading_draw(void)
{
    if (!world_loading_on())
        return false;
    set_pointer_graphic_none();
    if (dm_room.loading) return dm_loading_draw();
    if (!RendererIsGPUBackend())
        return world_curtain_draw_picture(); /* (the software renderer: the whole picture, as before) */
    const int sw = MyScreenWidth, sh = MyScreenHeight;
    if ((sw <= 0) || (sh <= 0))
        return false;
    /* the disc: the picture half the screen's height, its top at the screen's top, in the middle (its own black
       round the disc goes into the screen's) */
    int pw = 4, ph = 3;
    world_curtain_picture_size(&pw, &ph);
    int dh = (int)(sh * 0.52f);
    int dw = (int)((int64_t)dh * pw / max(ph, 1));
    if (dw > (int)(sw * 0.96f))
    {
        dw = (int)(sw * 0.96f);
        dh = (int)((int64_t)dw * ph / max(pw, 1));
    }
    if (!world_curtain_draw_at((sw - dw) / 2, 0, dw, dh))
        return false;
    /* the bar under it, and the line under the bar */
    const float u = (float)sh / 1080.0f;
    const float frac = wl_advance();
    const int bw = (int)min((float)sw * 0.40f, (float)sh * 0.70f);
    const int bh = max(4, (int)(11.0f * u));
    const int m = (int)ceilf(16.0f * u);
    const float px = max(11.0f, 24.0f * u);
    const int gap = (int)(16.0f * u);
    const int th = (int)ceilf(px * 1.6f);
    const int cw = bw + 2 * m, ch = m + bh + gap + th + m;
    const char *line = wl_words(wl.what);
    char key[160];
    snprintf(key, sizeof(key), "%d %d %d %s", cw, ch, (int)(frac * 1000.0f), line);
    wl_host.name = "world_loading";
    wl_host.slot = UmSl_Front2; /* (nothing else is shown with it) */
    if (um_host_begin(&wl_host, cw, ch, key))
    {
        const unsigned long t0 = (unsigned long)LbTimerClock();
        struct UiCanvas *c = &wl_host.canvas;
        const struct UmStyle st = {u, false};
        const float x0 = (float)m, y0 = (float)m, x1 = (float)(m + bw), y1 = (float)(m + bh);
        ui_stroke_rrect(c, x0 - 1.5f * u, y0 - 1.5f * u, x1 + 1.5f * u, y1 + 1.5f * u, (bh * 0.5f) + 1.5f * u, max(1.0f, u),
            UIC(222, 178, 88, 90));
        um_bar(c, &st, x0, y0, x1, y1, frac);
        ui_text_box(c, UiF_Head, ui_text_fit(UiF_Head, px, 0.5f * u, (float)bw, line), x0, y1 + (float)gap, (float)bw, (float)th, 1, UM_TEXT, 0.5f * u, true, line);
        um_host_painted(&wl_host, t0);
    }
    um_host_show(&wl_host, (sw - cw) / 2, (int)(sh * 0.60f) - m);
    {
        /* test switch KFX_LOADING_SHOT (as the game's loading screens): a screenshot at each new line, the second frame
           of it, scrshots/world_loading_<n>.png (16 at most) */
        static int shots = 0, shot_what = -1, frames_on = 0;
        if ((getenv("KFX_LOADING_SHOT") != NULL) && (shots < 16))
        {
            frames_on = (wl.what == shot_what) ? frames_on + 1 : 0;
            shot_what = wl.what;
            if (frames_on == 1)
            {
                char name[64];
                snprintf(name, sizeof(name), "scrshots/world_loading_%d.png", shots++);
                take_screenshot(name);
                SYNCLOG("World loading: %s, %.0f%% shown, %s", name, (double)(frac * 100.0f), line);
            }
        }
    }
    return true;
}

TbBool world_loading_frame(void)
{
    if (!world_loading_on() || RendererIsFrameOpen())
        return false;
    if (!RendererBeginFrame())
        return false;
    world_loading_draw();
    RendererEndFrame();
    RendererPresentFrame();
    return true;
}

void world_loading_world_shown(void)
{
    if (!wl.on)
        return;
    wl.shown = 1.0f;
    world_loading_stop("the world is shown");
}

void world_loading_frontend_tick(void)
{
    if (dm_join_pending()) { dm_join_game(); return; }
    builtin_server_frontend_tick(); /* (single player's built-in server: joins it when it is ready) */
}

TbBool world_loading_screen_kept(void)
{
    return world_loading_on() || world_curtain_picture_shown();
}

void world_loading_screen_keep(void)
{
    /* twice: the window's size set again ("kept composited") makes the next frame's swap chain anew */
    for (int i = 0; i < 2; i++)
    {
        if (!world_loading_frame())
            world_curtain_picture_frame();
    }
}
