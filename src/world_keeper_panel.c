/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_keeper_panel.c
 *     Endless worlds: the Keeper panel (Profile, Upgrades, Social), opened by clicking the Soul Container.
 * @par Purpose:
 *     The user, 2026-11-19: "Turn the Soul Container into a clickable object [...] When Player hovers over, the hand
 *     should react to it just like it does when it hovers over creatures. When Player clicks on the Soul Container a ui
 *     panel opens up" (their mockup: Profile, Upgrades and Social tabs; the name, a portrait, the level and its XP bar,
 *     the statistics, Migrate Dungeon, Reset Dungeon, the rank).
 *
 *     The Soul Container answers the Hand through its CLICKABLE property (objects.cfg; power_hand.c), so a map maker
 *     can give it to any object, or take it away. A click on this keeper's own one opens the panel here.
 *
 *     Its look (2026-11-25, the user: "more modern to today's standards", then "Option B and do it in the style of the
 *     new Launcher design", the Molten look, from a mockup they approved): the launcher's dark glass with rounded
 *     corners, a soft shadow, molten-red light and gold, read in TrueType faces, painted in true colour on the CPU
 *     (ui_paint.c, ui_molten.c) and laid over the UI by OpenGL and Vulkan; the software renderer shows the same,
 *     flat and square, in the game's palette. Two layouts (the profile card beside the record, or above it), at a scale
 *     made every frame from the screen's safe area, so that all of it fits any screen; the canvas is painted again only
 *     when something it shows changes.
 *
 *     Its numbers are the keeper's lifetime record (struct WorldPlayerStats, world_progress.c) and its player level, in
 *     struct Game: a joined player sees them too. The portrait is one of the creature kinds the keeper has (a click on
 *     it shows them). The rank is its place among the keepers of this world, by level and then XP. Migrate Dungeon arms
 *     the placing of world_migrate.c (and is Cancel Migration while one goes on). Reset Dungeon (2026-11-19) was taken
 *     out (the user, 2026-12-09: "Remove the Reset Dungeon functionality and the button from the Player Profile"); the
 *     Keeper Server's /reset stays. Upgrades opens the Pentagram (world_pentagram_screen.c), Social the Social screen
 *     (world_social_screen.c, 2026-12-01), which shows other players' Profiles in this panel: kp_view, no tabs, no
 *     Migrate, the portrait not to be chosen, Close called Exit, drawn over that screen.
 *
 * Test hook: KFX_WORLD_PANELTEST=turn: at that turn the panel opens on Profile; 60 turns on the portrait choice shows,
 *     100 on the first kind is picked; 160 on Upgrades shows, 200 on Profile again; 240 on Migrate Dungeon is pressed
 *     (the placing stays armed), 320 on a trap is chosen to place (its cursor box): screenshots at those turns.
 *     KFX_WORLD_PANELHOVER=n (with it): the mouse is held over button n (KpButton) while the panel is open.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_text.h"
#include "kfx/renderer/RendererManager.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "world_side_panel.h"
#include "world_keeper_panel.h"
#include "bflib_basics.h"
#include "bflib_datetm.h"
#include "bflib_guibtns.h"
#include "bflib_mouse.h"
#include "bflib_planar.h"
#include "bflib_sprite.h"
#include "bflib_sprfnt.h"
#include "bflib_video.h"
#include "bflib_vidraw.h"
#include "kjm_input.h"
#include "config_creature.h"
#include "creature_graphics.h"
#include "custom_sprites.h"
#include "dungeon_data.h"
#include "frontend.h"
#include "front_simple.h"
#include "game_legacy.h"
#include "gui_draw.h"
#include "gui_frontbtns.h"
#include "gui_frontmenu.h"
#include "gui_msgs.h"
#include "net_state.h"
#include "packets.h"
#include "player_data.h"
#include "power_hand.h"
#include "sprites.h"
#include "thing_data.h"
#include "ui_molten.h"
#include "ui_safe_area.h"
#include "world_creature_window.h"
#include "world_migrate.h"
#include "world_progress.h"
#include "world_stream.h"
#include "vidfade.h"
#include "observer.h"
#include "local_camera.h"
#include "engine_camera.h"
#include "thing_list.h"
#include "config_strings.h"
#include "config_keeperfx.h"
#include "config_powerhands.h"
/* (engine_render.h names a global my; only this from it) */
#include "world_level_window.h"
#include "engine_lenses.h"
#include "world_pentagram_screen.h"
#include "world_social.h"
#include "world_social_screen.h"
#include "world_trade.h"
#include "world_attract.h"
#include "world_misdeeds.h"
#include "world_champion.h"
#include "creature_control.h"
#include "thing_creature.h"
#include "world_inventory.h"
#include "world_hellhound.h"
#include "post_inc.h"

/* The window in design units. Two layouts: wide (the profile card beside the record) and stacked (the record under
   the profile), whichever comes out larger on the screen. */
#define KP_E 28.0f                      /* the window's inner margin */
#define KP_WIDE_W 880.0f
#define KP_WIDE_H 592.0f                /* (+92: the Portal Level, 2026-12-12) */
#define KP_STACK_W 620.0f
#define KP_STACK_H 732.0f
#define KP_PORTAL_H 80.0f               /* the Portal Level's strip, under the profile and the record */
#define KP_TOP 70.0f                    /* the rule under the tabs: the strip above it drags the window */
#define KP_PICK_COLS 6
#define KP_PICK_ROWS 4
#define KP_PICKS (KP_PICK_COLS * KP_PICK_ROWS)

enum KpTab { KpT_Profile = 0, KpT_Upgrades, KpT_Social, KpT_Champion /* (2026-12-12: the Keeper's Champion) */ };
/* the buttons, in the order of world_keeper_panel_buttons[] */
#define KP_CH_ROWS 8 /* (the Champion's choice: creatures shown at once) */
enum KpButton { KpB_Ground = 0, KpB_Tab0, KpB_Tab1, KpB_Tab2, KpB_Close, KpB_Portrait, KpB_Migrate, KpB_Pick0,
    KpB_TabCh = KpB_Pick0 + KP_PICKS, KpB_ChChoose, KpB_ChRow0, KpB_ChUp = KpB_ChRow0 + KP_CH_ROWS, KpB_ChDown,
    KpB_MigHelp /* (the "?" by Migrate Dungeon, 2026-12-16) */, KpB_Count };

struct KpRect {
    float x, y, w, h;
};

static struct {
    TbBool wide;
    float u;                /* pixels per design unit */
    float w, h;             /* the window in design units */
    int px, py, pw, ph;     /* the window's body on the screen (pixels) */
    int margin;             /* the canvas's room round it for the shadow (pixels) */
} kp_lay;

static struct UmHost kp_host;
static struct GuiButton *kp_btn[KpB_Count]; /* this frame's buttons, by KpButton */
static int kp_tab;
static PlayerNumber kp_view = PLAYER_NONE; /* another player whose Profile this shows (the Social screen's; none: ours) */
static TbBool kp_picking;
static ThingModel kp_kinds[KP_PICKS];  /* the kinds the portrait choice shows, this frame */
static int kp_kinds_n;
/* dragging by the top strip (the user, 2026-11-19: "movable by click holding on the top part of the panel") */
static int kp_off_x, kp_off_y;         /* where the player put it, from the safe area's middle (pixels) */
static TbBool kp_dragging, kp_dragged, kp_was_down;
static int kp_grab_mx, kp_grab_my, kp_grab_x, kp_grab_y;
static long kp_hover_test = -2;        /* KFX_WORLD_PANELHOVER */
/* portraits as true-colour pictures, made once a kind */
static unsigned char *kp_face_px[CREATURE_TYPES_MAX];
static int kp_face_w[CREATURE_TYPES_MAX], kp_face_h[CREATURE_TYPES_MAX];

/******************************************************************************/
/** Whose Profile the panel shows. */
static PlayerNumber kp_who(void)
{
    return (kp_view != PLAYER_NONE) ? kp_view : my_player_number;
}

TbBool world_keeper_panel_open(void)
{
    return world_uses_endless_rules() && !netstate_dedicated() && menu_is_active(GMnu_KEEPER_PANEL);
}

/* The Champion page (2026-12-12, the user: "Add a new tab called 'Champion'. This tab will go for a page like the
   Profile tab ... a drop down menu that shows all available creatures"): its layout in design units, the choice's
   list (this keeper's creatures, highest level first) */
struct KpChLay {
    float cx, cy, cw, ch;       /* the Champion's card */
    float px, py, ps;           /* its portrait */
    float tx, tw, ty;           /* its name's column, from ty down */
    float rx, rw, hy;           /* the right column (or under the card), its heading */
    float dx, dy, dw;           /* the choice's button */
    float timer_y, rules_y, rules_h, stats_y, gear_y;
};
#define KP_CH_LIST 96
static TbBool kp_ch_open;
static int kp_ch_first;
static ThingIndex kp_ch_list[KP_CH_LIST];
static int kp_ch_n;

static TbBool kp_ch_bar_drag, kp_ch_was_down;
static float kp_ch_grab_y;
static int kp_ch_grab_first;
static struct KpRect kp_rect(int b);

/** The scroll bar's thumb (panel units): its top and height. */
static void kp_ch_thumb(float *ty, float *th)
{
    const struct KpRect bar = kp_rect(KpB_ChUp);
    const int span = max(1, kp_ch_n - KP_CH_ROWS);
    *th = max(26.0f, bar.h * (float)KP_CH_ROWS / (float)max(1, kp_ch_n));
    *th = min(*th, bar.h);
    *ty = bar.y + (bar.h - *th) * (float)max(0, min(kp_ch_first, span)) / (float)span;
}

static void kp_ch_lay(struct KpChLay *L)
{
    const float W = kp_lay.w, E = KP_E;
    if (kp_lay.wide)
    {
        L->cx = E; L->cy = 92.0f; L->cw = 292.0f; L->ch = 286.0f;
        L->ps = 124.0f; L->px = E + (292.0f - 124.0f) * 0.5f; L->py = 112.0f;
        L->tx = E + 20.0f; L->tw = 252.0f; L->ty = 246.0f;
        L->rx = E + 292.0f + 28.0f; L->rw = W - E - L->rx; L->hy = 92.0f;
        L->dx = L->rx; L->dy = 120.0f; L->dw = L->rw;
        L->timer_y = 166.0f; L->rules_y = 194.0f; L->rules_h = 180.0f; L->stats_y = 390.0f; L->gear_y = 484.0f;
    } else
    {
        L->cx = E; L->cy = 84.0f; L->cw = W - 2.0f * E; L->ch = 150.0f;
        L->ps = 112.0f; L->px = E + 14.0f; L->py = 103.0f;
        L->tx = L->px + 112.0f + 20.0f; L->tw = W - E - 14.0f - L->tx; L->ty = 96.0f;
        L->rx = E; L->rw = W - 2.0f * E; L->hy = 246.0f;
        L->dx = L->rx; L->dy = 272.0f; L->dw = L->rw;
        L->timer_y = 318.0f; L->rules_y = 342.0f; L->rules_h = 180.0f; L->stats_y = 532.0f; L->gear_y = 622.0f;
    }
}

/** This keeper's creatures for the choice (Imps aside), highest level first. */
static void kp_ch_gather(void)
{
    kp_ch_n = 0;
    const struct Dungeon *dungeon = get_players_num_dungeon(my_player_number);
    long guard = 0;
    for (long i = dungeon_invalid(dungeon) ? 0 : dungeon->creatr_list_start; (i > 0) && (guard++ < CREATURES_COUNT) &&
        (kp_ch_n < KP_CH_LIST);)
    {
        const struct Thing *thing = thing_get(i);
        if (!thing_exists(thing))
            break;
        const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
        if (creature_control_invalid(cctrl))
            break;
        i = cctrl->players_next_creature_idx;
        if (thing_is_creature_digger(thing))
            continue;
        kp_ch_list[kp_ch_n++] = thing->index;
    }
    for (int a = 1; a < kp_ch_n; a++)
        for (int b = a; b > 0; b--)
        {
            const struct CreatureControl *x = creature_control_get_from_thing(thing_get(kp_ch_list[b - 1]));
            const struct CreatureControl *y = creature_control_get_from_thing(thing_get(kp_ch_list[b]));
            if (x->exp_level >= y->exp_level)
                break;
            const ThingIndex t = kp_ch_list[b - 1];
            kp_ch_list[b - 1] = kp_ch_list[b];
            kp_ch_list[b] = t;
        }
    kp_ch_first = max(0, min(kp_ch_first, kp_ch_n - KP_CH_ROWS));
}

/** May this keeper name a Champion now? (0: yes; 1: the week's wait. A fallen or taken Champion does not stop it: a new
 *  one ends the half damage - 2026-12-12, the user: "Assigning a new champion invalidates the previous champion's -50%
 *  debuff") */
static int kp_ch_blocked(void)
{
    if (!hh_local_allows(HH_Overseer)) return 1;
    const PlayerNumber me = my_player_number;
    if ((me < 0) || (me >= PLAYERS_MAX))
        return 1;
    return (world_champion_wait_seconds(me) > 0) ? 1 : 0;
}

static void kp_ch_span(long secs, char *out, size_t len);

/** The line about naming a Champion: what stops it, and the half damage while the Champion is down (colour: 0 plain,
 *  1 waiting, 2 the punishment). */
static int kp_ch_wait_line(char *line, size_t len)
{
    const PlayerNumber me = my_player_number;
    if ((me < 0) || (me >= PLAYERS_MAX))
    {
        snprintf(line, len, "-");
        return 0;
    }
    const TbBool have = world_champion_named(me); /* (also one frozen with its far ground) */
    const long wait = world_champion_wait_seconds(me);
    char t[32];
    kp_ch_span(wait, t, sizeof(t));
    if (game.world_ch_lost[me] != 0)
    {
        if (wait > 0)
            snprintf(line, len, world_text("An enemy took your Champion: half damage until you name a new one (in %s)."), t);
        else
            snprintf(line, len, "%s", world_text("An enemy took your Champion: half damage until you name a new one."));
        return 2;
    }
    if (have && (game.world_ch_out_until[me] != 0))
    {
        if (wait > 0)
            snprintf(line, len, world_text("Your Champion lies fallen: half damage until it wakes, or a new one in %s."), t);
        else
            snprintf(line, len, "%s", world_text("Your Champion lies fallen: half damage until it wakes, or you name a new one."));
        return 2;
    }
    if (wait > 0)
    {
        snprintf(line, len, world_text("You may name a new Champion in %s."), t);
        return 1;
    }
    snprintf(line, len, "%s", have ? world_text("You may pass the title to another creature now.") : world_text("Name your Champion."));
    return 0;
}

static void kp_ch_span(long secs, char *out, size_t len)
{
    secs = max(secs, 0L);
    if (secs >= 86400)
        snprintf(out, len, world_text("%ldd %ldh %02ldm"), secs / 86400, (secs / 3600) % 24, (secs / 60) % 60);
    else if (secs >= 3600)
        snprintf(out, len, world_text("%ldh %02ldm"), secs / 3600, (secs / 60) % 60);
    else
        snprintf(out, len, world_text("%ldm %02lds"), secs / 60, secs % 60);
}

/** Where each button is, in design units (none: zero size, so it cannot be hovered or pressed). */
static struct KpRect kp_rect(int b)
{
    struct KpRect r = {0, 0, 0, 0};
    const float W = kp_lay.w, H = kp_lay.h, E = KP_E;
    const TbBool profile = (kp_tab == KpT_Profile);
    if (b == KpB_Ground)
    {
        r.w = W;
        r.h = H;
    } else if (((b >= KpB_Tab0) && (b <= KpB_Tab2)) || (b == KpB_TabCh))
    {
        if (kp_view != PLAYER_NONE)
            return r; /* (another player's Profile: no tabs) */
        /* (Profile, Champion, Upgrades, Social: narrower in the tall layout, clear of Close) */
        const int slot = (b == KpB_Tab0) ? 0 : (b == KpB_TabCh) ? 1 : (b == KpB_Tab1) ? 2 : 3;
        const float tw = min(112.0f, (W - 2.0f * E - 110.0f - 12.0f - 18.0f) / 4.0f);
        r.x = E + (tw + 6.0f) * (float)slot;
        r.y = 18.0f;
        r.w = tw;
        r.h = 38.0f;
    } else if (b == KpB_Close)
    {
        r.x = W - E - 110.0f;
        r.y = 18.0f;
        r.w = 110.0f;
        r.h = 38.0f;
    } else if ((kp_tab == KpT_Champion) && (b >= KpB_ChChoose) && (b <= KpB_ChDown))
    {
        if (kp_view != PLAYER_NONE)
            return r;
        struct KpChLay L;
        kp_ch_lay(&L);
        const TbBool paged = (kp_ch_n > KP_CH_ROWS);
        if (b == KpB_ChChoose)
        {
            r.x = L.dx; r.y = L.dy; r.w = L.dw; r.h = 40.0f;
        } else if (kp_ch_open && (b >= KpB_ChRow0) && (b < KpB_ChRow0 + KP_CH_ROWS))
        {
            const int k = b - KpB_ChRow0;
            if (kp_ch_first + k < kp_ch_n)
            {
                r.x = L.dx; r.y = L.dy + 42.0f + 34.0f * (float)k; r.w = L.dw - (paged ? 30.0f : 0.0f); r.h = 34.0f;
            }
        } else if (kp_ch_open && paged && (b == KpB_ChUp))
        {
            /* the list's scroll bar (the user, 2026-12-12: "Replace the Arrows to scroll the list with a scroll bar") */
            r.x = L.dx + L.dw - 26.0f; r.w = 20.0f; r.y = L.dy + 46.0f; r.h = 34.0f * (float)KP_CH_ROWS - 8.0f;
        }
    } else if (!profile)
        return r;
    else if (b == KpB_Portrait)
    {
        const float s = kp_lay.wide ? 124.0f : 112.0f;
        r.x = kp_lay.wide ? E + (292.0f - s) * 0.5f : E;
        r.y = kp_lay.wide ? 114.0f : 92.0f;
        r.w = r.h = s;
    } else if (b == KpB_Migrate)
    {
        if (kp_view != PLAYER_NONE)
            return r;
        r.x = E;
        r.y = H - E - 52.0f;
        r.w = kp_lay.wide ? 236.0f : 210.0f;
        r.h = 52.0f;
    } else if (b == KpB_MigHelp)
    {
        /* the "?" beside it (the user, 2026-12-16: "next to the migrate button add a circle icon with "?", same one as
           the Notifications icon"): a round event button */
        if (kp_view != PLAYER_NONE)
            return r;
        const float s = 40.0f;
        r.x = E + (kp_lay.wide ? 236.0f : 210.0f) + 14.0f;
        r.y = H - E - 52.0f + (52.0f - s) * 0.5f;
        r.w = r.h = s;
    } else if ((b >= KpB_Pick0) && (b < KpB_Pick0 + KP_PICKS) && kp_picking)
    {
        /* the portrait choice: a grid in the record's place */
        const int k = b - KpB_Pick0;
        const float gx = kp_lay.wide ? E + 292.0f + 28.0f : E, gy = kp_lay.wide ? 120.0f : 260.0f;
        const float gw = kp_lay.wide ? W - E - gx : W - 2.0f * E, gap = 8.0f;
        const float cell = min((gw - gap * (KP_PICK_COLS - 1)) / KP_PICK_COLS, (258.0f - gap * (KP_PICK_ROWS - 1)) / KP_PICK_ROWS);
        r.x = gx + (cell + gap) * (float)(k % KP_PICK_COLS);
        r.y = gy + (cell + gap) * (float)(k / KP_PICK_COLS);
        r.w = r.h = cell;
    }
    return r;
}

/** Sets the window out on the screen as it is now (its layout, scale, place and its buttons' places). The user,
 *  2026-11-19: "Make the panel bigger so it also draws over the panel on the left": it stands on the middle of the
 *  whole screen (side panel and all) inside the safe area (phones' rounded corners and camera holes), where the
 *  player dragged it (kp_drag), its body kept on the screen. On a computer it grows no larger than the screen's
 *  height / 720 a unit (it need not fill a big screen); on a phone it takes all the room there is (touch). */
static void kp_place(struct GuiMenu *gmnu)
{
    const int sx0 = ui_safe_left, sy0 = ui_safe_top;
    const int sw = max(64, ui_safe_right_edge() - ui_safe_left), sh = max(64, ui_safe_bottom_edge() - ui_safe_top);
    float u_wide = min((float)sw * 0.92f / KP_WIDE_W, (float)sh * 0.92f / KP_WIDE_H);
    float u_stack = min((float)sw * 0.92f / KP_STACK_W, (float)sh * 0.92f / KP_STACK_H);
#ifndef __ANDROID__
    const float cap = (float)MyScreenHeight / 720.0f * (float)ui_scale_percent / 100.0f; /* (UI_SCALE) */
    u_wide = min(u_wide, cap);
    u_stack = min(u_stack, cap);
#endif
    kp_lay.wide = (u_wide >= u_stack * 0.98f);
    kp_lay.u = max(0.72f, kp_lay.wide ? u_wide : u_stack); /* (smaller, text is no longer read: it may stand off the screen, and drag) */
    kp_lay.w = kp_lay.wide ? KP_WIDE_W : KP_STACK_W;
    kp_lay.h = kp_lay.wide ? KP_WIDE_H : KP_STACK_H;
    kp_lay.pw = (int)(kp_lay.w * kp_lay.u + 0.5f);
    kp_lay.ph = (int)(kp_lay.h * kp_lay.u + 0.5f);
    const struct UmStyle st = {kp_lay.u, um_host_flat()};
    kp_lay.margin = (int)um_window_margin(&st);
    int x = sx0 + (sw - kp_lay.pw) / 2 + kp_off_x;
    int y = sy0 + (sh - kp_lay.ph) / 2 + kp_off_y;
    /* (kept on the screen: its body, or as much as fits, top left first) */
    x = max(0, min(x, (int)MyScreenWidth - kp_lay.pw));
    y = max(0, min(y, (int)MyScreenHeight - kp_lay.ph));
    kp_off_x = x - (sx0 + (sw - kp_lay.pw) / 2);
    kp_off_y = y - (sy0 + (sh - kp_lay.ph) / 2);
    kp_lay.px = x;
    kp_lay.py = y;
    gmnu->pos_x = x;
    gmnu->pos_y = y;
    gmnu->width = kp_lay.pw;
    gmnu->height = kp_lay.ph;
    int n = 0;
    memset(kp_btn, 0, sizeof(kp_btn));
    for (int i = 0; (i < ACTIVE_BUTTONS_COUNT) && (gmnu->buttons != NULL) && (n < KpB_Count); i++)
    {
        struct GuiButton *gbtn = &active_buttons[i];
        if (((gbtn->flags & LbBtnF_Active) == 0) || (gbtn->gmenu_idx != gmnu->number))
            continue;
        if (gmnu->buttons[n].gbtype == -1)
            break;
        const struct KpRect r = kp_rect(n);
        kp_btn[n] = gbtn;
        n++;
        gbtn->scr_pos_x = x + (int)(r.x * kp_lay.u + 0.5f);
        gbtn->scr_pos_y = y + (int)(r.y * kp_lay.u + 0.5f);
        gbtn->pos_x = gbtn->scr_pos_x;
        gbtn->pos_y = gbtn->scr_pos_y;
        gbtn->width = (int)(r.w * kp_lay.u + 0.5f);
        gbtn->height = (int)(r.h * kp_lay.u + 0.5f);
    }
}

static void kpc_place(struct GuiMenu *gmnu);

void world_keeper_panel_show(void)
{
    if (!world_uses_endless_rules() || netstate_dedicated())
        return;
    if (menu_is_active(GMnu_CREATURE_WINDOW))
        turn_off_menu(GMnu_CREATURE_WINDOW); /* one window in the middle of the view at a time */
    kp_tab = KpT_Profile;
    kp_picking = false;
    kp_view = PLAYER_NONE;
    if (!menu_is_active(GMnu_KEEPER_PANEL))
    {
        turn_on_menu(GMnu_KEEPER_PANEL);
        const MenuNumber num = menu_id_to_number(GMnu_KEEPER_PANEL);
        if (num >= 0)
        {
            /* (at once: the mouse is tested against the buttons before the first frame) */
            if (window_style == WinStyle_Classic)
                kpc_place(get_active_menu(num));
            else
                kp_place(get_active_menu(num));
        }
    }
    SYNCLOG("World: the Keeper panel opens");
}

void world_keeper_panel_show_player(PlayerNumber plyr_idx)
{
    if ((plyr_idx < 0) || (plyr_idx >= PLAYERS_MAX))
        return;
    if (menu_is_active(GMnu_KEEPER_PANEL))
        turn_off_menu(GMnu_KEEPER_PANEL);
    world_keeper_panel_show();
    kp_view = plyr_idx;
    const MenuNumber num = menu_id_to_number(GMnu_KEEPER_PANEL);
    if (num >= 0)
    {
        if (window_style == WinStyle_Classic)
            kpc_place(get_active_menu(num));
        else
            kp_place(get_active_menu(num));
    }
    SYNCLOG("World: the Keeper panel shows player %d's Profile", (int)plyr_idx);
}

TbBool world_keeper_panel_over(int x, int y)
{
    if (!world_keeper_panel_open())
        return false;
    const MenuNumber num = menu_id_to_number(GMnu_KEEPER_PANEL);
    const struct GuiMenu *gmnu = (num >= 0) ? get_active_menu(num) : NULL;
    return (gmnu != NULL) && (x >= gmnu->pos_x) && (x < gmnu->pos_x + gmnu->width) && (y >= gmnu->pos_y) &&
        (y < gmnu->pos_y + gmnu->height);
}

void world_keeper_panel_close(void)
{
    if (menu_is_active(GMnu_KEEPER_PANEL))
        turn_off_menu(GMnu_KEEPER_PANEL);
    kp_picking = false;
    kp_view = PLAYER_NONE;
}

/******************************************************************************/
/* What the Profile shows */

static int kp_rank(PlayerNumber me)
{
    const int lv = world_player_level(me);
    const uint32_t xp = world_player_xp(me);
    int rank = 1;
    for (PlayerNumber q = 0; (q < PLAYERS_COUNT) && (q < PLAYERS_MAX); q++)
    {
        if ((q == me) || !world_player_is_human(q) || !player_exists(get_player(q)) || world_seat_deleted(q))
            continue;
        const int ql = world_player_level(q);
        if ((ql > lv) || ((ql == lv) && (world_player_xp(q) > xp)))
            rank++;
    }
    return rank;
}

static void kp_time(uint32_t turns, char *out, size_t len)
{
    const unsigned long tps = (unsigned long)max(turns_per_second, 1);
    const unsigned long secs = turns / tps;
    if (secs >= 3600)
        snprintf(out, len, world_text("%luh %02lum"), secs / 3600, (secs / 60) % 60);
    else
        snprintf(out, len, world_text("%lum %02lus"), secs / 60, secs % 60);
}

/** A number with thousands apart: 1,204. */
static void kp_count(unsigned long v, char *out, size_t len)
{
    char digits[32];
    snprintf(digits, sizeof(digits), "%lu", v);
    const size_t n = strlen(digits);
    size_t o = 0;
    for (size_t i = 0; (i < n) && (o + 2 < len); i++)
    {
        if ((i > 0) && ((n - i) % 3 == 0))
            out[o++] = ',';
        out[o++] = digits[i];
    }
    out[o] = '\0';
}

/** The kinds of creature the keeper has now or has ever had (the portrait's choice). */
static void kp_find_kinds(void)
{
    kp_kinds_n = 0;
    const struct Dungeon *dungeon = get_players_num_dungeon(my_player_number);
    if (dungeon_invalid(dungeon))
        return;
    for (ThingModel m = 1; (m < game.conf.crtr_conf.model_count) && (m < CREATURE_TYPES_MAX) && (kp_kinds_n < KP_PICKS); m++)
        if ((dungeon->owned_creatures_of_model[m] > 0) || world_record_kind_seen(my_player_number, m))
            kp_kinds[kp_kinds_n++] = m;
}

static const char *kp_kind_name(ThingModel model)
{
    const struct CreatureModelConfig *crconf = creature_stats_get(model);
    const char *name = (crconf != NULL) ? get_string(crconf->namestr_idx) : NULL;
    return ((name != NULL) && (name[0] != 0)) ? name : creature_code_name(model);
}

/** A creature kind's portrait as a true-colour picture (made once; NULL: none). */
static const unsigned char *kp_face(ThingModel model, int *w, int *h);
const unsigned char *world_keeper_panel_face(ThingModel model, int *w, int *h)
{
    return kp_face(model, w, h);
}

static const unsigned char *kp_face(ThingModel model, int *w, int *h)
{
    if ((model <= 0) || (model >= CREATURE_TYPES_MAX))
        return NULL;
    if (kp_face_px[model] == NULL)
    {
        const long spr_idx = get_creature_model_graphics(model, CGI_QuerySymbol);
        const struct TbSprite *spr = (spr_idx > 0) ? get_button_sprite_for_player(spr_idx, my_player_number) : NULL;
        if ((spr == NULL) || (spr->SWidth == 0) || (spr->SHeight == 0) || (engine_palette == NULL))
            return NULL;
        kp_face_px[model] = (unsigned char *)calloc((size_t)spr->SWidth * spr->SHeight, 4);
        if (kp_face_px[model] == NULL)
            return NULL;
        ui_sprite_rgba(spr, engine_palette, kp_face_px[model]);
        kp_face_w[model] = spr->SWidth;
        kp_face_h[model] = spr->SHeight;
    }
    *w = kp_face_w[model];
    *h = kp_face_h[model];
    return kp_face_px[model];
}

/******************************************************************************/
/* The drag */

/** A press on the top strip (over the rule under the tabs) takes hold; once the mouse has moved a few pixels the
 *  window follows it until the button is let go, and the click that ends a drag does nothing else. */
static void kp_drag(const struct GuiMenu *gmnu)
{
    const TbBool down = (lbDisplay.MLeftButton != 0);
    const int mx = GetMouseX(), my = GetMouseY();
    if (down && !kp_was_down)
    {
        kp_dragged = false;
        const int bottom = gmnu->pos_y + (int)(KP_TOP * kp_lay.u);
        kp_dragging = (mx >= gmnu->pos_x) && (mx < gmnu->pos_x + gmnu->width) && (my >= gmnu->pos_y) && (my < bottom);
        kp_grab_mx = mx;
        kp_grab_my = my;
        kp_grab_x = kp_off_x;
        kp_grab_y = kp_off_y;
    }
    if (down && kp_dragging)
    {
        const int dx = mx - kp_grab_mx, dy = my - kp_grab_my;
        if (kp_dragged || (abs(dx) + abs(dy) > max(4, (int)(kp_lay.u * 6.0f))))
        {
            kp_dragged = true;
            kp_off_x = kp_grab_x + dx;
            kp_off_y = kp_grab_y + dy;
        }
    }
    if (!down)
        kp_dragging = false;
    kp_was_down = down;
}

/** The Champion's list scrolled: its bar's thumb dragged (a press on the track brings the thumb there), the mouse wheel
 *  over the list (a finger's swipe on Android comes as the wheel). */
/* The classic window's place (kpc_place) and its unit, for the choice's list and bar */
static int kpc_x, kpc_y;
static int kpc_upp = 16;
#define KPC_CH_X 250                     /* the choice's button and list (classic units) */
#define KPC_CH_W 206
#define KPC_CH_Y 74
#define KPC_CH_ROW 22

/** The choice's list and its scroll bar on the screen (pixels), in either window style; false while the list is not
 *  paged (or not open). The thumb's top and height too. */
static TbBool kp_ch_px(float *b, float *l, float *ty, float *th)
{
    if (!kp_ch_open || (kp_tab != KpT_Champion) || (kp_view != PLAYER_NONE) || (kp_ch_n <= KP_CH_ROWS))
        return false;
    if (window_style == WinStyle_Classic)
    {
        const float u = (float)kpc_upp / 16.0f;
        b[0] = (float)kpc_x + (float)(KPC_CH_X + KPC_CH_W - 20) * u; b[2] = b[0] + 18.0f * u;
        b[1] = (float)kpc_y + (float)(KPC_CH_Y + 28) * u; b[3] = b[1] + (float)(KPC_CH_ROW * KP_CH_ROWS - 4) * u;
        l[0] = (float)kpc_x + (float)KPC_CH_X * u; l[2] = l[0] + (float)(KPC_CH_W - 24) * u;
        l[1] = (float)kpc_y + (float)(KPC_CH_Y + 26) * u; l[3] = l[1] + (float)(KPC_CH_ROW * KP_CH_ROWS) * u;
        const float bh = b[3] - b[1];
        const int span = max(1, kp_ch_n - KP_CH_ROWS);
        *th = min(bh, max(16.0f * u, bh * (float)KP_CH_ROWS / (float)max(1, kp_ch_n)));
        *ty = b[1] + (bh - *th) * (float)max(0, min(kp_ch_first, span)) / (float)span;
        return true;
    }
    const float u = kp_lay.u;
    const struct KpRect bar = kp_rect(KpB_ChUp);
    struct KpChLay L;
    kp_ch_lay(&L);
    b[0] = (float)kp_lay.px + bar.x * u; b[2] = b[0] + bar.w * u;
    b[1] = (float)kp_lay.py + bar.y * u; b[3] = b[1] + bar.h * u;
    l[0] = (float)kp_lay.px + L.dx * u; l[2] = l[0] + (L.dw - 30.0f) * u;
    l[1] = (float)kp_lay.py + (L.dy + 42.0f) * u; l[3] = l[1] + 34.0f * (float)KP_CH_ROWS * u;
    float dty, dth;
    kp_ch_thumb(&dty, &dth);
    *ty = (float)kp_lay.py + dty * u;
    *th = dth * u;
    return true;
}

static void kp_ch_scroll(void)
{
    const TbBool down = (lbDisplay.MLeftButton != 0);
    const int mx = GetMouseX(), my = GetMouseY();
    float b[4], l[4], pty, pth;
    if (!kp_ch_px(b, l, &pty, &pth))
    {
        kp_ch_bar_drag = false;
        kp_ch_was_down = down;
        return;
    }
    const int span = kp_ch_n - KP_CH_ROWS;
    const float x0 = b[0], x1 = b[2], y0 = b[1], y1 = b[3];
    const float track = (y1 - y0) - pth;
    if (down && !kp_ch_was_down && ((float)mx >= x0 - 6.0f) && ((float)mx < x1 + 6.0f) && ((float)my >= y0) && ((float)my < y1))
    {
        kp_ch_bar_drag = true;
        const float t0 = pty, t1 = t0 + pth;
        if ((track > 1.0f) && (((float)my < t0) || ((float)my >= t1)))
            kp_ch_first = (int)floorf(((float)my - y0 - pth * 0.5f) / track * (float)span + 0.5f);
        kp_ch_first = max(0, min(kp_ch_first, span));
        kp_ch_grab_y = (float)my;
        kp_ch_grab_first = kp_ch_first;
    }
    if (kp_ch_bar_drag)
    {
        if (track > 1.0f)
            kp_ch_first = kp_ch_grab_first + (int)floorf(((float)my - kp_ch_grab_y) / track * (float)span + 0.5f);
        kp_ch_first = max(0, min(kp_ch_first, span));
        if (!down)
            kp_ch_bar_drag = false;
    }
    kp_ch_was_down = down;
}

/* Consume the Android wheel step on its input turn. A skipped render frame must
   neither lose the step nor let it through to the camera. */
void world_keeper_panel_wheel(void)
{
    if (!wheel_scrolled_up && !wheel_scrolled_down)
        return;
    const long x = GetMouseX(), y = GetMouseY();
    if (!world_keeper_panel_swipe_at(x, y) && !world_keeper_panel_bar_at(x, y))
        return;
    kp_ch_first = max(0, min(kp_ch_first + (wheel_scrolled_down ? 1 : -1), kp_ch_n - KP_CH_ROWS));
    wheel_scrolled_up = wheel_scrolled_down = false;
}

TbBool world_keeper_panel_swipe_at(long x, long y)
{
    float b[4], l[4], ty, th;
    if (!world_keeper_panel_open() || !kp_ch_px(b, l, &ty, &th))
        return false;
    return ((float)x >= l[0]) && ((float)x < l[2]) && ((float)y >= l[1]) && ((float)y < l[3]);
}

TbBool world_keeper_panel_bar_at(long x, long y)
{
    float b[4], l[4], ty, th;
    if (!world_keeper_panel_open() || !kp_ch_px(b, l, &ty, &th))
        return false;
    return ((float)x >= b[0] - 10.0f) && ((float)x < b[2] + 10.0f) && ((float)y >= b[1]) && ((float)y < b[3]);
}

/** A button's click at the end of a drag is the drag's, not the button's. */
static TbBool kp_click_was_drag(void)
{
    if (!kp_dragged)
        return false;
    kp_dragged = false;
    return true;
}

/******************************************************************************/
/* The painting */

static TbBool kp_hot(int b)
{
    if ((b < 0) || (b >= KpB_Count) || (kp_btn[b] == NULL) || (kp_btn[b]->width <= 0))
        return false;
    if (kp_hover_test == b)
        return true;
    return ((kp_btn[b]->flags & LbBtnF_MouseOver) != 0) && !kp_dragging;
}

static int kp_state(int b)
{
    if (!kp_hot(b))
        return UmS_Normal;
    return (lbDisplay.MLeftButton != 0) ? UmS_Down : UmS_Hot;
}

/** The record's six numbers as shown. */
static void kp_stat_values(char vals[6][32])
{
    const struct WorldPlayerStats *ws = world_player_stats(kp_who());
    kp_time(ws->play_turns, vals[0], 32);
    kp_count(ws->hearts, vals[1], 32);
    kp_count(ws->hearts_lost, vals[2], 32);
    kp_count(ws->heroes_killed, vals[3], 32);
    kp_count(ws->creatures_killed, vals[4], 32);
    char n[24];
    kp_count(ws->dug_farthest, n, sizeof(n));
    snprintf(vals[5], 32, world_text("%s slabs"), n);
}

/** The panel's live parts this frame (where each is and what it shows): only those that changed are painted again
 *  (2026-11-25, speed at 4K: the time played changes every second, a hover changes one button). */
static int kp_parts(struct UmPart *pt)
{
    int n = 0;
    const float u = kp_lay.u, m = (float)kp_lay.margin, W = kp_lay.w, H = kp_lay.h, E = KP_E;
    const PlayerNumber me = kp_who();
    for (int t = 0; (t < 4) && (kp_view == PLAYER_NONE); t++)
    {
        const int b = (t < 3) ? KpB_Tab0 + t : KpB_TabCh, id = (t < 3) ? t : KpT_Champion;
        const struct KpRect r = kp_rect(b);
        um_part(pt, &n, u, m, r.x, r.y, r.w, r.h, 16.0f, um_hash("tab %d %d %d", t, (int)(id == kp_tab), (int)kp_hot(b)));
    }
    {
        const struct KpRect r = kp_rect(KpB_Close);
        um_part(pt, &n, u, m, r.x, r.y, r.w, r.h, 16.0f, um_hash("close %d", kp_state(KpB_Close)));
    }
    if (kp_tab == KpT_Champion)
    {
        /* (the page as one part: what it shows, by the minute) */
        const PlayerNumber q = my_player_number;
        const long wait = world_champion_wait_seconds(q);
        const long fallen = (long)(GameTurnDelta)(game.world_ch_out_until[q] - game.play_gameturn) / max(1L, (long)turns_per_second);
        int hot = -1;
        for (int b = KpB_ChChoose; b <= KpB_ChDown; b++)
            if (kp_hot(b))
                hot = b;
        if (kp_ch_bar_drag)
            hot = 1000;
        uint32_t list = 0;
        for (int k = 0; kp_ch_open && (k < kp_ch_n); k++)
            list = list * 31u + kp_ch_list[k];
        um_part(pt, &n, u, m, KP_E, KP_TOP + 4.0f, W - 2.0f * KP_E, H - KP_TOP - 4.0f - KP_E, 20.0f,
            um_hash("ch %d %d %d %d %d %s %lu %lu %lu %lu %ld %ld %d %d %d %u %d", (int)game.world_ch_thing[q], (int)game.world_ch_model[q],
            (int)game.world_ch_level[q], (int)game.world_ch_bonus[q], (int)game.world_ch_xp[q], game.world_ch_name[q],
            (unsigned long)game.world_ch_heroes[q], (unsigned long)game.world_ch_creatures[q], (unsigned long)game.world_ch_felled[q],
            (unsigned long)((game.play_gameturn - game.world_ch_since[q]) / (60 * 20)), wait / 60, (game.world_ch_out_until[q] != 0) ? fallen : -1,
            (int)kp_ch_open, kp_ch_first, kp_ch_n, (unsigned)list, hot));
        return n;
    }
    if (kp_tab != KpT_Profile)
        return n;
    const struct PlayerInfo *player = get_player(me);
    const struct KpRect pr = kp_rect(KpB_Portrait);
    const uint32_t who = um_hash("who %s %d %lu", (player != NULL) ? player->player_name : "", world_player_level(me),
        (unsigned long)world_player_xp(me));
    if (kp_lay.wide)
        um_part(pt, &n, u, m, E, pr.y + pr.h, 292.0f, 378.0f - (pr.y + pr.h), 14.0f, who);
    else
        um_part(pt, &n, u, m, pr.x + pr.w, pr.y, W - E - (pr.x + pr.w), 130.0f, 14.0f, who);
    um_part(pt, &n, u, m, pr.x, pr.y, pr.w, pr.h, 20.0f,
        um_hash("face %d %d", (int)world_player_stats(me)->portrait, (int)(kp_hot(KpB_Portrait) || kp_picking)));
    const float rx = kp_lay.wide ? E + 292.0f + 28.0f : E, ry = kp_lay.wide ? 92.0f : 232.0f;
    const float rw = kp_lay.wide ? W - E - rx : W - 2 * E;
    um_part(pt, &n, u, m, rx, ry, rw, 20.0f, 2.0f, um_hash("mig %d", (kp_view == PLAYER_NONE) ? world_migrate_state(me) : 0));
    if (kp_picking)
    {
        kp_find_kinds();
        int hot = -1, kinds = 0;
        for (int k = 0; k < kp_kinds_n; k++)
        {
            kinds = kinds * 31 + kp_kinds[k];
            if (kp_hot(KpB_Pick0 + k))
                hot = k;
        }
        um_part(pt, &n, u, m, rx, ry, rw, 286.0f, 20.0f, um_hash("pick %d %d %d", kp_kinds_n, kinds, hot));
    } else
    {
        char vals[6][32];
        kp_stat_values(vals);
        const float gap = 12.0f, cw = (rw - gap) / 2.0f, ch = 78.0f, top = ry + 28.0f;
        for (int i = 0; i < 6; i++)
            um_part(pt, &n, u, m, rx + (cw + gap) * (float)(i % 2), top + (ch + gap) * (float)(i / 2), cw, ch, 2.0f,
                um_hash("stat %d %s", i, vals[i]));
    }
    {
        int pl = 1, have = 0, need = 1, arrive = 1;
        world_misdeeds_portal_level(me, &pl, &have, &need, &arrive);
        const float py = kp_lay.wide ? 390.0f : 530.0f;
        um_part(pt, &n, u, m, E, py, W - 2.0f * E, KP_PORTAL_H, 2.0f, um_hash("portal %d %d %d %d", pl, have, need, arrive));
    }
    if (kp_view == PLAYER_NONE)
    {
        const struct KpRect r = kp_rect(KpB_Migrate);
        um_part(pt, &n, u, m, r.x, r.y, r.w, r.h, 36.0f, um_hash("migrate %d %d", world_migrate_state(me), kp_state(KpB_Migrate)));
        const struct KpRect q = kp_rect(KpB_MigHelp);
        if (q.w > 0.0f)
            um_part(pt, &n, u, m, q.x, q.y, q.w, q.h, 14.0f, um_hash("mighelp %d", (int)kp_hot(KpB_MigHelp)));
    }
    {
        const float bw = kp_lay.wide ? 168.0f : 140.0f;
        um_part(pt, &n, u, m, W - E - bw, H - E - 52.0f, bw, 52.0f, 2.0f, um_hash("rank %d", kp_rank(me)));
    }
    return n;
}

/** Lines no wider than w (painted when c is given, the first line's top at y); the number of lines. */
static int kp_wrap(struct UiCanvas *c, int font, float px, float x, float y, float w, float lh, UiColour col, TbBool shadow,
    const char *text)
{
    char buf[480];
    int lines = 0;
    const char *p = text;
    while (*p != '\0')
    {
        const int best = ui_text_line_bytes(font, px, w, p, buf, sizeof(buf));
        if (p[best] == '\n')
            ++p;
        if (c != NULL)
        {
            ui_text(c, font, px, x, y + (float)lines * lh + lh * 0.74f, col, 0.0f, shadow, buf);
        }
        lines++;
        p += best;
        while (*p == ' ')
            p++;
    }
    return lines;
}

void world_window_gem_diamond(struct UiCanvas *c, float cx, float cy, float r, TbBool flat, TbBool lit, TbBool shut)
{
    const int counts[1] = {4};
    if (lit && !flat)
    {
        /* (lit: a soft gold glow round it) */
        for (int i = 3; i >= 1; i--)
        {
            const float g = r + max(1.0f, r * 0.06f) * (float)i;
            const float o2[8] = {cx, cy - g, cx + g, cy, cx, cy + g, cx - g, cy};
            ui_fill_path(c, o2, counts, 1, UIC(255, 200, 110, 34));
        }
    }
    const float o[8] = {cx, cy - r, cx + r, cy, cx, cy + r, cx - r, cy};
    ui_fill_path(c, o, counts, 1, lit ? UM_GOLD_HI : shut ? UIC(120, 94, 54, 150) : flat ? UM_GOLD : UIC(222, 178, 88, 200));
    const float k = r - max(2.0f, r * 0.12f);
    const float i[8] = {cx, cy - k, cx + k, cy, cx, cy + k, cx - k, cy};
    ui_fill_path(c, i, counts, 1, shut ? UIC(14, 10, 8, 230) : UIC(20, 13, 10, 240));
    const float g = k * 0.35f;
    const float s[8] = {cx, cy - g, cx + g, cy, cx, cy + g, cx - g, cy};
    ui_fill_path(c, s, counts, 1, lit ? UIC(130, 94, 50, 220) : shut ? UIC(44, 32, 22, 190) : UIC(80, 58, 36, 200));
}

/** A diamond slot (the Champion's gear, a later feature): gold rim, dark well. */
static void kp_ch_diamond(struct UiCanvas *c, float cx, float cy, float r, TbBool flat)
{
    world_window_gem_diamond(c, cx, cy, r, flat, false, false);
}

/** The Champion page: its card (portrait, name, level with the keeper's levels on top, its bar), the choice, the
 *  week's wait, the rules, its record, the gear's slots. */
static void kp_ch_paint(struct UiCanvas *c, const struct UmStyle *st)
{
    const float u = kp_lay.u, m = (float)kp_lay.margin, W = kp_lay.w, E = KP_E;
#define CX(v) (m + (v) * u)
#define CS(v) ((v) * u)
    const PlayerNumber me = my_player_number;
    if ((me < 0) || (me >= PLAYERS_MAX))
        return;
    struct KpChLay L;
    kp_ch_lay(&L);
    const TbBool have = world_champion_named(me); /* (also one frozen with its far ground) */
    const TbBool fallen = have && (game.world_ch_out_until[me] != 0);
    const int blocked = kp_ch_blocked();
    /* the card */
    um_card(c, st, CX(L.cx), CX(L.cy), CX(L.cx + L.cw), CX(L.cy + L.ch));
    {
        const float r = CS(14.0f);
        um_well(c, st, CX(L.px), CX(L.py), CX(L.px + L.ps), CX(L.py + L.ps), r);
        int fw = 0, fh = 0;
        const unsigned char *face = have ? kp_face((ThingModel)game.world_ch_model[me], &fw, &fh) : NULL;
        const int in = (int)max(1.0f, CS(2.0f));
        if (face != NULL)
            ui_image(c, (int)CX(L.px) + in, (int)CX(L.py) + in, (int)CS(L.ps) - 2 * in, (int)CS(L.ps) - 2 * in, face, fw, fh,
                st->flat ? 0.0f : r - (float)in);
        else
            ui_text_box(c, UiF_Head, CS(48.0f), CX(L.px), CX(L.py), CS(L.ps), CS(L.ps), 1, UM_GOLD, 0.0f, !st->flat, "?");
        um_frame(c, st, CX(L.px), CX(L.py), CX(L.px + L.ps), CX(L.py + L.ps), r, have);
    }
    {
        char name[96], level[96], xpline[96];
        if (!have)
        {
            snprintf(name, sizeof(name), "%s", world_text("No Champion"));
            snprintf(level, sizeof(level), "%s", world_text("Choose one of your creatures"));
        } else
        {
            const char *kind = kp_kind_name((ThingModel)game.world_ch_model[me]);
            snprintf(name, sizeof(name), "%s", (game.world_ch_name[me][0] != 0) ? game.world_ch_name[me] : kind);
            if (game.world_ch_bonus[me] > 0)
                snprintf(level, sizeof(level), world_text("Level %d  (+%d)"), (int)game.world_ch_level[me], (int)game.world_ch_bonus[me]);
            else
                snprintf(level, sizeof(level), world_text("Level %d"), (int)game.world_ch_level[me]);
        }
        const int align = kp_lay.wide ? 1 : 0;
        ui_text_box(c, UiF_Head, ui_text_fit(UiF_Head, CS(28.0f), 0.0f, CS(L.tw), name), CX(L.tx), CX(L.ty), CS(L.tw), CS(34.0f), align,
            UM_BRIGHT, 0.0f, !st->flat, name);
        ui_text_box(c, UiF_Head, ui_text_fit(UiF_Head, CS(18.0f), 0.0f, CS(L.tw), level), CX(L.tx), CX(L.ty + 36.0f), CS(L.tw),
            CS(22.0f), align, have ? UM_GOLD_HI : UM_DIM, 0.0f, !st->flat, level);
        if (have)
        {
            const float frac = (float)game.world_ch_xp[me] / 255.0f;
            um_bar(c, st, CX(L.tx), CX(L.ty + 66.0f), CX(L.tx + L.tw), CX(L.ty + 80.0f), frac);
            if (fallen)
            {
                char t[32];
                kp_ch_span((long)(GameTurnDelta)(game.world_ch_out_until[me] - game.play_gameturn) / max(1L, (long)turns_per_second),
                    t, sizeof(t));
                snprintf(xpline, sizeof(xpline), world_text("Fallen: wakes in %s"), t);
                ui_text_box(c, UiF_Body, CS(14.0f), CX(L.tx), CX(L.ty + 86.0f), CS(L.tw), CS(18.0f), align, UIC(226, 70, 52, 255), 0.0f,
                    !st->flat, xpline);
            } else
            {
                snprintf(xpline, sizeof(xpline), world_text("%d%% to Level %d"), (int)game.world_ch_xp[me] * 100 / 255, (int)game.world_ch_level[me] + 1);
                ui_text_box(c, UiF_Body, CS(14.0f), CX(L.tx), CX(L.ty + 86.0f), CS(L.tw), CS(18.0f), align, UM_SOFT, 0.0f, !st->flat,
                    xpline);
            }
        }
    }
    /* the rules */
    um_heading(c, st, CX(L.rx), CX(L.hy), CS(20.0f), CS(15.0f), world_text("The Keeper's Champion"));
    {
        static const char *const rules[5] = {
            "Your Champion wears your crown for every keeper to see. Press K to possess it, wherever it is.",
            "Benefits: +5% damage, armour, health and speed, your keeper levels on top of its own (no more than your "
            "dungeon's age in days), and +2% to your creatures within 5 slabs of it.",
            "It is never killed for good: a fallen Champion is pulled back to its lair, lies there a whole day and wakes one "
            "level lower.",
            "Punishment: while it lies fallen, or an enemy holds or turns it, all your creatures deal half damage - until it "
            "wakes or you name another.",
            "You may pass the title on once a week. Given to the Temple, the title ends; reincarnated, it lives on."};
        /* (wrapped to the column; smaller until all five fit their space) */
        float px = 14.0f, lh = 18.0f, gap = 6.0f;
        for (int tries = 0; tries < 8; tries++)
        {
            int lines = 0;
            for (int i = 0; i < 5; i++)
                lines += kp_wrap(NULL, UiF_Body, CS(px), 0.0f, 0.0f, CS(L.rw), CS(lh), UM_SOFT, false, world_text(rules[i]));
            if ((float)lines * lh + 4.0f * gap <= L.rules_h)
                break;
            px -= 0.75f;
            lh = px * 1.28f;
            gap = max(3.0f, gap - 0.5f);
        }
        float ry = L.rules_y;
        for (int i = 0; i < 5; i++)
        {
            const int n = kp_wrap(c, UiF_Body, CS(px), CX(L.rx), CX(ry), CS(L.rw), CS(lh), (i == 3) ? UIC(240, 150, 120, 255) : UM_SOFT,
                !st->flat, world_text(rules[i]));
            ry += (float)n * lh + gap;
        }
    }
    /* the record */
    {
        char vals[4][32];
        kp_count(game.world_ch_heroes[me], vals[0], 32);
        kp_count(game.world_ch_creatures[me], vals[1], 32);
        if (have)
            kp_ch_span((long)(game.play_gameturn - game.world_ch_since[me]) / max(1L, (long)turns_per_second), vals[2], 32);
        else
            snprintf(vals[2], 32, "-");
        kp_count(game.world_ch_felled[me], vals[3], 32);
        static const char *labels[4] = {"HEROES KILLED", "CREATURES KILLED", "TIME AS CHAMPION", "TIMES FELLED"};
        const float gap = 12.0f, cw = (W - 2.0f * E - 3.0f * gap) / 4.0f, ch = 80.0f;
        for (int i = 0; i < 4; i++)
        {
            const float cx = E + (cw + gap) * (float)i, cy = L.stats_y;
            um_card(c, st, CX(cx), CX(cy), CX(cx + cw), CX(cy + ch));
            const float lpx = ui_text_fit(UiF_Body, CS(12.0f), CS(1.0f), CS(cw - 24.0f), world_text(labels[i]));
            ui_text_box(c, UiF_Body, lpx, CX(cx + 12.0f), CX(cy + 12.0f), CS(cw - 24.0f), CS(18.0f), 0, UM_DIM, CS(1.0f), false, world_text(labels[i]));
            ui_text_box(c, UiF_Head, ui_text_fit(UiF_Head, CS(24.0f), 0.0f, CS(cw - 24.0f), vals[i]), CX(cx + 12.0f), CX(cy + 36.0f),
                CS(cw - 24.0f), CS(30.0f), 0, UM_BRIGHT, 0.0f, !st->flat, vals[i]);
        }
    }
    /* the gear's slots (a later feature) */
    {
        const float gx = E, gw = W - 2.0f * E, gy = L.gear_y, gh = 80.0f;
        um_card(c, st, CX(gx), CX(gy), CX(gx + gw), CX(gy + gh));
        const float tw = gw - 4.0f * 64.0f - 40.0f;
        ui_text_box(c, UiF_Head, CS(17.0f), CX(gx + 18.0f), CX(gy + 12.0f), CS(tw), CS(22.0f), 0, UM_GOLD_HI, 0.0f, !st->flat, world_text("Gear"));
        ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, CS(13.0f), 0.0f, CS(tw), world_text("Slots for your Champion's gear: coming later.")),
            CX(gx + 18.0f), CX(gy + 40.0f), CS(tw), CS(20.0f), 0, UM_DIM, 0.0f, !st->flat, world_text("Slots for your Champion's gear: coming later."));
        for (int i = 0; i < 4; i++)
            kp_ch_diamond(c, CX(gx + gw - 20.0f - 32.0f - 64.0f * (float)(3 - i)), CX(gy + gh * 0.5f), CS(28.0f), st->flat);
    }
    /* the week's wait, and the half damage while the Champion is down or taken */
    {
        char line[256];
        const int kind = kp_ch_wait_line(line, sizeof(line));
        const UiColour col = (kind == 2) ? UIC(226, 70, 52, 255) : (kind == 1) ? UM_EMBER : UM_SOFT;
        ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, CS(14.0f), 0.0f, CS(L.rw), line), CX(L.rx), CX(L.timer_y), CS(L.rw), CS(20.0f), 0,
            col, 0.0f, !st->flat, line);
    }
    /* the choice: its button, and its list over the rules */
    {
        char text[160];
        if (have && (game.world_ch_name[me][0] != 0))
            snprintf(text, sizeof(text), world_text("%s, %s, level %d"), game.world_ch_name[me], kp_kind_name((ThingModel)game.world_ch_model[me]),
                (int)game.world_ch_level[me]);
        else if (have)
            snprintf(text, sizeof(text), world_text("%s, level %d"), kp_kind_name((ThingModel)game.world_ch_model[me]), (int)game.world_ch_level[me]);
        else
            snprintf(text, sizeof(text), "%s", world_text("Choose a creature..."));
        const int state = (blocked != 0) ? UmS_Off : (kp_hot(KpB_ChChoose) || kp_ch_open) ? UmS_Hot : UmS_Normal;
        um_button(c, st, CX(L.dx), CX(L.dy), CX(L.dx + L.dw), CX(L.dy + 40.0f), UmB_Normal, state, CS(15.0f), "");
        ui_text_box(c, UiF_Body, CS(15.0f), CX(L.dx + 14.0f), CX(L.dy), CS(L.dw - 50.0f), CS(40.0f), 0, (blocked != 0) ? UM_DIM : UM_LIGHT,
            0.0f, !st->flat, text);
        const float ax = L.dx + L.dw - 22.0f, ay = L.dy + 20.0f;
        const float xy[6] = {CX(ax - 6.0f), CX(ay - 3.0f), CX(ax + 6.0f), CX(ay - 3.0f), CX(ax), CX(ay + 4.0f)};
        const int counts[1] = {3};
        ui_fill_path(c, xy, counts, 1, (blocked != 0) ? UM_DIM : UM_GOLD);
    }
    if (kp_ch_open && (blocked == 0))
    {
        const int rows = min(KP_CH_ROWS, max(1, kp_ch_n - kp_ch_first));
        const float ly0 = L.dy + 42.0f, ly1 = ly0 + 34.0f * (float)max(rows, 1);
        ui_fill_rrect(c, CX(L.dx), CX(ly0), CX(L.dx + L.dw), CX(ly1), st->flat ? 0.0f : CS(8.0f), UIC(24, 16, 12, 250),
            UIC(24, 16, 12, 250), false);
        if (kp_ch_n == 0)
            ui_text_box(c, UiF_Body, CS(15.0f), CX(L.dx + 14.0f), CX(ly0), CS(L.dw - 28.0f), CS(34.0f), 0, UM_DIM, 0.0f, !st->flat,
                world_text("You have no creatures to choose from."));
        for (int k = 0; k < rows; k++)
        {
            if (kp_ch_first + k >= kp_ch_n)
                break;
            const struct Thing *thing = thing_get(kp_ch_list[kp_ch_first + k]);
            if (!thing_exists(thing))
                continue;
            const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
            const float ry0 = ly0 + 34.0f * (float)k;
            const struct KpRect rr = kp_rect(KpB_ChRow0 + k);
            if (kp_hot(KpB_ChRow0 + k))
                ui_fill_rrect(c, CX(rr.x + 3.0f), CX(ry0 + 2.0f), CX(rr.x + rr.w - 3.0f), CX(ry0 + 32.0f), st->flat ? 0.0f : CS(6.0f),
                    UIC(96, 60, 30, 230), UIC(96, 60, 30, 230), false);
            const char *given = world_misdeeds_shown_name(thing);
            char row[96];
            if ((given != NULL) && (given[0] != 0))
                snprintf(row, sizeof(row), "%s, %s", given, kp_kind_name(thing->model));
            else
                snprintf(row, sizeof(row), "%s", kp_kind_name(thing->model));
            char lv[48];
            snprintf(lv, sizeof(lv), world_text("Level %d"), creature_control_invalid(cctrl) ? 0 : (int)cctrl->exp_level + 1);
            const TbBool cur = (thing->index == game.world_ch_thing[me]);
            ui_text_box(c, UiF_Body, CS(15.0f), CX(rr.x + 14.0f), CX(ry0), CS(rr.w - 130.0f), CS(34.0f), 0, cur ? UM_GOLD_HI : UM_LIGHT,
                0.0f, !st->flat, row);
            ui_text_box(c, UiF_Body, CS(14.0f), CX(rr.x + rr.w - 112.0f), CX(ry0), CS(100.0f), CS(34.0f), 2, UM_SOFT, 0.0f, !st->flat, lv);
        }
        if (kp_ch_n > KP_CH_ROWS)
        {
            const struct KpRect bar = kp_rect(KpB_ChUp);
            float ty, th;
            kp_ch_thumb(&ty, &th);
            ui_fill_rrect(c, CX(bar.x + 6.0f), CX(bar.y), CX(bar.x + bar.w - 6.0f), CX(bar.y + bar.h), st->flat ? 0.0f : CS(4.0f),
                UIC(10, 7, 5, 230), UIC(10, 7, 5, 230), false);
            const TbBool hot = kp_ch_bar_drag || kp_hot(KpB_ChUp);
            const UiColour tc = hot ? UIC(214, 160, 84, 255) : UIC(150, 104, 54, 255);
            ui_fill_rrect(c, CX(bar.x + 3.0f), CX(ty), CX(bar.x + bar.w - 3.0f), CX(ty + th), st->flat ? 0.0f : CS(6.0f), tc, tc, false);
            ui_stroke_rrect(c, CX(bar.x + 3.0f), CX(ty), CX(bar.x + bar.w - 3.0f), CX(ty + th), st->flat ? 0.0f : CS(6.0f), CS(1.0f),
                UM_GOLD);
        }
        ui_stroke_rrect(c, CX(L.dx), CX(ly0), CX(L.dx + L.dw), CX(ly1), st->flat ? 0.0f : CS(8.0f), CS(1.5f), UM_GOLD);
    }
#undef CX
#undef CS
}

/** One layer: base (the glass, the cards and their labels: what changes with the layout, the tab and the choice
 *  only), or the live part over it. */
static void kp_paint(TbBool base)
{
    struct UiCanvas *c = base ? &kp_host.base : &kp_host.canvas;
    const TbBool live = !base;
    const struct UmStyle stv = {kp_lay.u, um_host_flat()};
    const struct UmStyle *st = &stv;
    const float u = kp_lay.u, m = (float)kp_lay.margin, W = kp_lay.w, H = kp_lay.h, E = KP_E;
#define X(v) (m + (v) * u)
#define Y(v) (m + (v) * u)
#define S(v) ((v) * u)
    const PlayerNumber me = kp_who();
    /* the tabs and Close (another player's Profile: Exit alone) */
    static const char *tabs[4] = {"Profile", "Upgrades", "Social", "Champion"};
    for (int t = 0; (t < 4) && live && (kp_view == PLAYER_NONE); t++)
    {
        const int b = (t < 3) ? KpB_Tab0 + t : KpB_TabCh, id = (t < 3) ? t : KpT_Champion;
        const struct KpRect r = kp_rect(b);
        um_tab(c, st, X(r.x), Y(r.y), X(r.x + r.w), Y(r.y + r.h), (id == kp_tab), kp_hot(b), S(17.0f), world_text(tabs[id]));
    }
    if (live)
    {
        const struct KpRect r = kp_rect(KpB_Close);
        um_button(c, st, X(r.x), Y(r.y), X(r.x + r.w), Y(r.y + r.h), UmB_Normal, kp_state(KpB_Close), S(16.0f),
            (kp_view != PLAYER_NONE) ? world_text("Exit") : world_text("Close"));
    }
    if (base)
        um_rule(c, st, X(E), Y(KP_TOP), X(W - E));
    if (kp_tab == KpT_Champion)
    {
        if (live)
            kp_ch_paint(c, st);
        return;
    }
    if (kp_tab != KpT_Profile)
    {
        if (live)
            return;
        const float mid = (KP_TOP + H) * 0.5f;
        ui_text_box(c, UiF_Head, S(30.0f), X(E), Y(mid - 44.0f), S(W - 2 * E), S(40.0f), 1, UM_BRIGHT, 0.0f, !st->flat,
            world_text(tabs[(kp_tab >= 0) && (kp_tab < 3) ? kp_tab : 0]));
        ui_text_box(c, UiF_Body, S(17.0f), X(E), Y(mid + 4.0f), S(W - 2 * E), S(24.0f), 1, UM_DIM, 0.0f, !st->flat, world_text("Coming soon."));
        return;
    }
    /* the profile: portrait, name, level and its bar */
    const struct PlayerInfo *player = get_player(me);
    const char *name = ((player != NULL) && (player->player_name[0] != 0)) ? player->player_name : world_text("Keeper");
    const int lv = world_player_level(me);
    const uint32_t xp = world_player_xp(me);
    char level[32], xpline[64], toline[64];
    snprintf(level, sizeof(level), world_text("Level %d"), lv);
    float frac = 1.0f;
    {
        char a[24], b[24];
        kp_count(xp, a, sizeof(a));
        if (lv >= WORLD_PLAYER_LEVEL_MAX)
        {
            snprintf(xpline, sizeof(xpline), world_text("%s XP"), a);
            snprintf(toline, sizeof(toline), "%s", world_text("Highest level"));
        } else
        {
            const uint32_t from = world_player_level_xp(lv), to = world_player_level_xp(lv + 1);
            const uint32_t have = (xp > from) ? (xp - from) : 0, need = (to > from) ? (to - from) : 1;
            frac = (float)min(have, need) / (float)need;
            kp_count(to, b, sizeof(b));
            snprintf(xpline, sizeof(xpline), world_text("%s / %s XP"), a, b);
            kp_count(need - min(have, need), a, sizeof(a));
            snprintf(toline, sizeof(toline), world_text("%s to Level %d"), a, lv + 1);
        }
    }
    const struct KpRect pr = kp_rect(KpB_Portrait);
    float tx, tw, ty;   /* the name's column */
    if (kp_lay.wide)
    {
        if (base)
            um_card(c, st, X(E), Y(92.0f), X(E + 292.0f), Y(92.0f + 286.0f));
        tx = E + 24.0f;
        tw = 292.0f - 48.0f;
        ty = pr.y + pr.h + 12.0f;
        if (live)
            ui_text_box(c, UiF_Head, ui_text_fit(UiF_Head, S(30.0f), 0.0f, S(tw), name), X(tx), Y(ty), S(tw), S(36.0f), 1,
            UM_BRIGHT, 0.0f, !st->flat, name);
        if (live)
            ui_text_box(c, UiF_Head, S(18.0f), X(tx), Y(ty + 40.0f), S(tw), S(22.0f), 1, UM_GOLD_HI, 0.0f, !st->flat, level);
        ty += 74.0f;
    } else
    {
        tx = pr.x + pr.w + 24.0f;
        tw = W - E - tx;
        if (live)
            ui_text_box(c, UiF_Head, ui_text_fit(UiF_Head, S(30.0f), 0.0f, S(tw), name), X(tx), Y(pr.y + 2.0f), S(tw), S(36.0f), 0,
            UM_BRIGHT, 0.0f, !st->flat, name);
        if (live)
            ui_text_box(c, UiF_Head, S(18.0f), X(tx), Y(pr.y + 42.0f), S(tw), S(22.0f), 0, UM_GOLD_HI, 0.0f, !st->flat, level);
        ty = pr.y + 76.0f;
    }
    if (live)
    {
        um_bar(c, st, X(tx), Y(ty), X(tx + tw), Y(ty + 14.0f), frac);
        ui_text_box(c, UiF_Body, S(14.0f), X(tx), Y(ty + 22.0f), S(tw), S(18.0f), 0, UM_SOFT, 0.0f, !st->flat, xpline);
        ui_text_box(c, UiF_Body, S(14.0f), X(tx), Y(ty + 22.0f), S(tw), S(18.0f), 2, UM_DIM, 0.0f, !st->flat, toline);
    }
    /* the portrait (a click on it shows the choice) */
    if (live)
    {
        const float r = S(14.0f);
        const TbBool lit = kp_hot(KpB_Portrait) || kp_picking;
        um_well(c, st, X(pr.x), Y(pr.y), X(pr.x + pr.w), Y(pr.y + pr.h), r);
        int fw = 0, fh = 0;
        const unsigned char *face = kp_face(world_player_stats(me)->portrait, &fw, &fh);
        const int in = (int)max(1.0f, S(2.0f));
        if (face != NULL)
            ui_image(c, (int)X(pr.x) + in, (int)Y(pr.y) + in, (int)S(pr.w) - 2 * in, (int)S(pr.h) - 2 * in, face, fw, fh,
                st->flat ? 0.0f : r - (float)in);
        else if (kp_view != PLAYER_NONE)
            ui_text_box(c, UiF_Head, S(48.0f), X(pr.x), Y(pr.y), S(pr.w), S(pr.h), 1, UM_GOLD, 0.0f, !st->flat, "?");
        else
        {
            ui_text_box(c, UiF_Head, S(48.0f), X(pr.x), Y(pr.y + 12.0f), S(pr.w), S(pr.h * 0.55f), 1, UM_GOLD, 0.0f, !st->flat, "?");
            ui_text_box(c, UiF_Body, S(14.0f), X(pr.x), Y(pr.y + pr.h * 0.7f), S(pr.w), S(18.0f), 1, UM_DIM, 0.0f, !st->flat, world_text("Choose"));
        }
        um_frame(c, st, X(pr.x), Y(pr.y), X(pr.x + pr.w), Y(pr.y + pr.h), r, lit);
    }
    /* the record, or the portrait choice in its place */
    const float rx = kp_lay.wide ? E + 292.0f + 28.0f : E, ry = kp_lay.wide ? 92.0f : 232.0f;
    const float rw = kp_lay.wide ? W - E - rx : W - 2 * E;
    if (live && (kp_view == PLAYER_NONE) && (world_migrate_state(me) != WMig_None))
        ui_text_box(c, UiF_Body, S(14.0f), X(rx), Y(ry), S(rw), S(20.0f), 2, UM_EMBER, 0.0f, !st->flat,
            (world_migrate_state(me) == WMig_Going) ? world_text("Migration in progress") : world_text("Returning home"));
    if (kp_picking)
    {
        if (base)
            goto foot;
        int hot = -1;
        for (int k = 0; k < kp_kinds_n; k++)
            if (kp_hot(KpB_Pick0 + k))
                hot = k;
        char head[96];
        if (hot >= 0)
            snprintf(head, sizeof(head), world_text("Choose a Portrait: %s"), kp_kind_name(kp_kinds[hot]));
        else
            snprintf(head, sizeof(head), "%s", world_text("Choose a Portrait"));
        um_heading(c, st, X(rx), Y(ry), S(20.0f), S(15.0f), head);
        if (kp_kinds_n == 0)
            ui_text_box(c, UiF_Body, S(15.0f), X(rx), Y(ry + 80.0f), S(rw), S(20.0f), 1, UM_DIM, 0.0f, !st->flat,
                world_text("You have no creatures to choose from."));
        for (int k = 0; k < kp_kinds_n; k++)
        {
            const struct KpRect r = kp_rect(KpB_Pick0 + k);
            const float rad = S(10.0f);
            um_well(c, st, X(r.x), Y(r.y), X(r.x + r.w), Y(r.y + r.h), rad);
            int fw = 0, fh = 0;
            const unsigned char *face = kp_face(kp_kinds[k], &fw, &fh);
            if (face != NULL)
                ui_image(c, (int)X(r.x + r.w * 0.1f), (int)Y(r.y + r.h * 0.1f), (int)S(r.w * 0.8f), (int)S(r.h * 0.8f), face,
                    fw, fh, 0.0f);
            um_frame(c, st, X(r.x), Y(r.y), X(r.x + r.w), Y(r.y + r.h), rad, (k == hot));
        }
    } else
    {
        if (base)
            um_heading(c, st, X(rx), Y(ry), S(20.0f), S(15.0f), world_text("Lifetime Record"));
        char vals[6][32];
        kp_stat_values(vals);
        static const char *labels[6] = {"TIME PLAYED", "KEEPERS DEFEATED", "HEARTS LOST", "HEROES KILLED", "CREATURES KILLED",
            "LONGEST DISTANCE DUG"};
        const float gap = 12.0f, cw = (rw - gap) / 2.0f, ch = 78.0f, top = ry + 28.0f;
        for (int i = 0; i < 6; i++)
        {
            const float cx = rx + (cw + gap) * (float)(i % 2), cy = top + (ch + gap) * (float)(i / 2);
            if (base)
            {
                um_card(c, st, X(cx), Y(cy), X(cx + cw), Y(cy + ch));
                const float lpx = ui_text_fit(UiF_Body, S(13.0f), S(1.0f), S(cw - 36.0f), world_text(labels[i]));
                ui_text_box(c, UiF_Body, lpx, X(cx + 18.0f), Y(cy + 12.0f), S(cw - 36.0f), S(18.0f), 0, UM_DIM, S(1.0f), false, world_text(labels[i]));
                continue;
            }
            ui_text_box(c, UiF_Head, ui_text_fit(UiF_Head, S(25.0f), 0.0f, S(cw - 36.0f), vals[i]), X(cx + 18.0f), Y(cy + 36.0f),
                S(cw - 36.0f), S(30.0f), 0, UM_BRIGHT, 0.0f, !st->flat, vals[i]);
        }
    }
    /* the Portal Level (Alumni): its card under the profile and the record */
    if (!kp_picking)
    {
        const float py = kp_lay.wide ? 390.0f : 530.0f, px = E, pw = W - 2.0f * E;
        if (base)
        {
            um_card(c, st, X(px), Y(py), X(px + pw), Y(py + KP_PORTAL_H));
        } else
        {
            int pl = 1, have = 0, need = 1, arrive = 1;
            world_misdeeds_portal_level(me, &pl, &have, &need, &arrive);
            char head[64], line[128], left[64], right[96];
            snprintf(head, sizeof(head), world_text("Portal Level %d"), pl);
            snprintf(line, sizeof(line), world_text("New creatures arrive at level %d"), arrive);
            snprintf(left, sizeof(left), world_text("Renown %d / %d"), have, need);
            snprintf(right, sizeof(right), world_text("%d to Portal Level %d"), need - have, pl + 1);
            const float ix = px + 20.0f, iw = pw - 40.0f;
            ui_text_box(c, UiF_Head, S(18.0f), X(ix), Y(py + 10.0f), S(iw), S(22.0f), 0, UM_GOLD_HI, 0.0f, !st->flat, head);
            ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, S(15.0f), 0.0f, S(iw * 0.6f), line), X(ix), Y(py + 10.0f), S(iw),
                S(22.0f), 2, UM_BRIGHT, 0.0f, !st->flat, line);
            um_bar(c, st, X(ix), Y(py + 40.0f), X(ix + iw), Y(py + 52.0f), (float)have / (float)max(need, 1));
            ui_text_box(c, UiF_Body, S(14.0f), X(ix), Y(py + 56.0f), S(iw), S(18.0f), 0, UM_SOFT, 0.0f, !st->flat, left);
            ui_text_box(c, UiF_Body, S(14.0f), X(ix), Y(py + 56.0f), S(iw), S(18.0f), 2, UM_DIM, 0.0f, !st->flat, right);
        }
    }
    /* the foot: Migrate Dungeon, the rank */
foot:
    if (base)
    {
        um_rule(c, st, X(E), Y(H - E - 52.0f - 22.0f), X(W - E));
        const float bw = kp_lay.wide ? 168.0f : 140.0f, bx = W - E - bw, by = H - E - 52.0f;
        if (st->flat)
            ui_stroke_rrect(c, X(bx), Y(by), X(bx + bw), Y(by + 52.0f), 0.0f, 1.0f, UM_GOLD);
        else
        {
            ui_fill_rrect(c, X(bx), Y(by), X(bx + bw), Y(by + 52.0f), S(12.0f), UIC(255, 236, 214, 10), UIC(255, 236, 214, 10), false);
            ui_stroke_rrect(c, X(bx), Y(by), X(bx + bw), Y(by + 52.0f), S(12.0f), 1.0f, UIC(222, 178, 88, 115));
        }
        return;
    }
    if (kp_view == PLAYER_NONE)
    {
        const int mig = world_migrate_state(me);
        const struct KpRect r = kp_rect(KpB_Migrate);
        um_button(c, st, X(r.x), Y(r.y), X(r.x + r.w), Y(r.y + r.h), UmB_Primary, (mig == WMig_Returning || !hh_local_allows(HH_Architect)) ? UmS_Off : kp_state(KpB_Migrate),
            S(19.0f), (mig == WMig_None) ? world_text("Migrate Dungeon") : ((mig == WMig_Going) ? world_text("Cancel Migration") : world_text("Returning Home")));
        /* the "?": the Objective notification's sign on its round button, lit while hovered */
        const struct KpRect q = kp_rect(KpB_MigHelp);
        if (q.w > 0.0f)
            world_side_panel_event_sign(c, u, st->flat, kp_hot(KpB_MigHelp) ? GPS_message_rpanel_msg_questn_act :
                GPS_message_rpanel_msg_questn_std, X(q.x + q.w * 0.5f), Y(q.y + q.h * 0.5f), S(q.w * 0.5f), kp_hot(KpB_MigHelp));
    }
    {
        const float bw = kp_lay.wide ? 168.0f : 140.0f, bx = W - E - bw, by = H - E - 52.0f;
        char rank[16];
        snprintf(rank, sizeof(rank), "#%d", kp_rank(me));
        const float lw = ui_text_width(UiF_Head, S(13.0f), S(2.6f), world_text("RANK")), nw = ui_text_width(UiF_Head, S(32.0f), 0.0f, rank);
        const float gapw = S(12.0f), x0 = X(bx) + (S(bw) - (lw + gapw + nw)) * 0.5f;
        ui_text_box(c, UiF_Head, S(13.0f), x0, Y(by), lw + 2.0f, S(52.0f), 0, UM_GOLD, S(2.6f), !st->flat, world_text("RANK"));
        ui_text_box(c, UiF_Head, S(32.0f), x0 + lw + gapw, Y(by), nw + 2.0f, S(52.0f), 0, UM_GOLD_HI, 0.0f, !st->flat, rank);
    }
#undef X
#undef Y
#undef S
}

static void kpc_background(struct GuiMenu *gmnu);

/* The "?" by Migrate Dungeon (the user, 2026-12-16: "Hovering over it will make a small screen appear above it
   explaining the requirements to Migrate"): what world_migrate.c asks of a new home (wm_start: the floor, the rooms
   near, a way there) and the carry's four Imps, and how. */
static void kp_mig_texts(struct WorldHelpCard *card)
{
    card->title = "Migrate Dungeon";
    char (*out)[WorldHelpLength] = card->lines;
    const size_t size = sizeof(card->lines[0]);
    /* (wm_home_fits, wm_home_lacks, wm_passable; the carry waits for free Imps, so they are no condition; after the move
       the rooms nearer the new home are its own: wm_room_far, 2026-12-16) */
    snprintf(out[0], size, "%s", world_text("Moves your Soul Container to a new home. The new home needs:"));
    snprintf(out[1], size, world_text("- %d by %d slabs of your own claimed floor, with no room on it."), WORLD_MIGRATE_ROOM_SIZE,
        WORLD_MIGRATE_ROOM_SIZE);
    snprintf(out[2], size, world_text("- A Portal of yours within %d slabs of it: your main Portal from then on."), WORLD_MIGRATE_NEED_REACH);
    snprintf(out[3], size, "%s", world_text("- A way there over open floor: no rock, earth, gold, walls or lava, and no doors but your own."));
    snprintf(out[4], size, world_text("After the move your creatures use only the rooms nearer the new home than the old one, within "
        "%d slabs of it. Until it has a Lair, they wait by the Heart."), WORLD_MIGRATE_ROOM_REACH);
    snprintf(out[5], size, "%s", world_text("Four of your Imps carry it there. Press Migrate Dungeon, then click where the new home's middle "
        "goes; a right click calls it off."));
}

static struct UmHost kp_tip_host;

/** The modern look's box: over the window, above the "?" (below it when there is no room above). */
static void kp_mig_tip(void)
{
    const struct KpRect q = kp_rect(KpB_MigHelp);
    if ((q.w <= 0.0f) || !kp_hot(KpB_MigHelp))
        return;
    struct WorldHelpCard card;
    kp_mig_texts(&card);
    const float u = kp_lay.u;
    world_window_help_tip(&card, u, kp_lay.px + (q.x + q.w * 0.5f) * u, kp_lay.py + q.y * u, kp_lay.py + (q.y + q.h) * u);
}

void world_window_help_tip(const struct WorldHelpCard *card, float u, float icx, float itop, float bottom)
{
    const int nt = WorldHelpLines;
    const TbBool flat = um_host_flat();
    const struct UmStyle stv = {u, flat};
    const float pad = 16.0f * u, hpx = 19.0f * u, bpx = 14.0f * u, row = 20.0f * u, gap = 6.0f * u;
    const float tw = min(440.0f * u, (float)MyScreenWidth - 8.0f), iw = tw - 2.0f * pad;
    int nl[WorldHelpLines], lines = 0;
    for (int i = 0; i < nt; i++)
    {
        nl[i] = max(1, kp_wrap(NULL, UiF_Body, bpx, 0.0f, 0.0f, iw, row, UM_TEXT, false, world_text(card->lines[i])));
        lines += nl[i];
    }
    const float th = pad + 26.0f * u + 8.0f * u + (float)lines * row + gap * 2.0f + pad;
    const int m = (int)(um_window_margin(&stv) * 0.5f);
    kp_tip_host.name = "panel_tip";
    kp_tip_host.slot = world_creature_window_open() ? UmSl_Tooltip : UmSl_LibraryTip;
    char key[64];
    snprintf(key, sizeof(key), "%s %.4f %d %.1f", card->title, (double)u, (int)flat, (double)tw);
    if (um_host_begin(&kp_tip_host, (int)(tw + 0.5f) + 2 * m, (int)(th + 0.5f) + 2 * m, key))
    {
        const unsigned long t0 = (unsigned long)LbTimerClock();
        struct UiCanvas *c = &kp_tip_host.canvas;
        const float x0 = (float)m, y0 = (float)m, x1 = (float)m + tw, y1 = (float)m + th;
        if (flat)
        {
            ui_fill_rrect(c, x0, y0, x1, y1, 0.0f, UIC(16, 11, 9, 255), UIC(16, 11, 9, 255), false);
            ui_stroke_rrect(c, x0, y0, x1, y1, 0.0f, 1.0f, UM_GOLD);
        } else
        {
            const float r = 12.0f * u;
            ui_shadow_rrect(c, x0, y0, x1, y1, r, (float)m, 6.0f * u, UIC(0, 0, 0, 170));
            ui_fill_rrect(c, x0, y0, x1, y1, r, UIC(34, 20, 15, 255), UIC(14, 9, 8, 255), false);
            ui_stroke_rrect(c, x0, y0, x1, y1, r, 1.0f, UIC(222, 178, 88, 110));
        }
        float ty = y0 + pad;
        ui_text_box(c, UiF_Head, hpx, x0 + pad, ty, iw, 26.0f * u, 0, UM_GOLD_HI, 0.0f, !flat, world_text(card->title));
        ty += 26.0f * u + 8.0f * u;
        for (int i = 0; i < nt; i++)
        {
            /* (the requirements bright; what it does and how, a gap away, gold) */
            if ((i == 1) || (i == 4))
                ty += gap;
            const UiColour col = ((i == 0) || (i >= 4)) ? UM_GOLD : UM_TEXT;
            kp_wrap(c, UiF_Body, bpx, x0 + pad, ty, iw, row, col, !flat, world_text(card->lines[i]));
            ty += (float)nl[i] * row;
        }
        um_host_painted(&kp_tip_host, t0);
    }
    /* above the "?", its middle over the icon's, kept on the screen */
    int x = (int)(icx - tw * 0.5f), y = (int)(itop - th - 10.0f * u);
    x = max(4, min(x, (int)MyScreenWidth - 4 - (int)tw));
    if (y < 4)
        y = (int)(bottom + 10.0f * u);
    um_host_show(&kp_tip_host, x - m, y - m);
}

static void kp_background(struct GuiMenu *gmnu)
{
    if (kp_hover_test == -2)
    {
        /* (read before the classic look's turn: its "?" by Migrate reads it too) */
        const char *v = getenv("KFX_WORLD_PANELHOVER");
        kp_hover_test = (v != NULL) ? atol(v) : -1;
    }
    if (window_style == WinStyle_Classic)
    {
        kpc_background(gmnu);
        return;
    }
    kp_host.name = "panel";
    /* (over the Social screen's pictures while it shows another player's Profile) */
    kp_host.slot = (kp_view != PLAYER_NONE) ? UmSl_BossTip : UmSl_KeeperPanel;
    kp_drag(gmnu);
    kp_place(gmnu);
    kp_ch_scroll();
    const int cw = kp_lay.pw + 2 * kp_lay.margin, ch = kp_lay.ph + 2 * kp_lay.margin;
    const unsigned long t0 = (unsigned long)LbTimerClock();
    char bkey[96];
    snprintf(bkey, sizeof(bkey), "%d %.4f %d %d %d", (int)kp_lay.wide, (double)kp_lay.u, kp_tab, (int)kp_picking, (int)kp_view);
    TbBool full = um_host_begin(&kp_host, cw, ch, bkey);
    unsigned long base_ms = 0;
    if (um_host_base_begin(&kp_host, bkey))
    {
        char gkey[64];
        snprintf(gkey, sizeof(gkey), "%.4f %d %d %d", (double)kp_lay.u, kp_lay.pw, kp_lay.ph, (int)(kp_view != PLAYER_NONE));
        if (um_host_glass_begin(&kp_host, gkey))
        {
            const struct UmStyle gst = {kp_lay.u, um_host_flat()};
            const float m = (float)kp_lay.margin;
            /* (over the Social screen: on a solid ground, its rows do not show through the glass) */
            if ((kp_view != PLAYER_NONE) && !gst.flat)
                ui_fill_rrect(&kp_host.glass, m, m, m + (float)kp_lay.pw, m + (float)kp_lay.ph, 16.0f * kp_lay.u, UIC(22, 14, 11, 255),
                    UIC(12, 8, 7, 255), false);
            um_window(&kp_host.glass, &gst, m, m, m + (float)kp_lay.pw, m + (float)kp_lay.ph);
        }
        um_host_glass_down(&kp_host);
        kp_paint(true);
        full = true;
        base_ms = (unsigned long)LbTimerClock() - t0;
    }
    struct UmPart parts[UM_PARTS];
    const int np = kp_parts(parts);
    if (um_host_parts(&kp_host, parts, np, full))
    {
        kp_paint(false);
        um_host_parts_end(&kp_host);
        um_host_painted(&kp_host, t0);
        if (full || (kp_host.paints <= 3) || (kp_host.paints % 50 == 0))
            SYNCLOG("World: the Keeper panel painted in %lu ms (base %lu; %dx%d, %s, %s layout, scale %.2f, %s; %lu paintings)",
                kp_host.paint_ms, base_ms, cw, ch, full ? "all" : "a part", kp_lay.wide ? "wide" : "stacked", (double)kp_lay.u,
                um_host_flat() ? "palette" : "true colour", kp_host.paints);
    }
    um_host_show(&kp_host, kp_lay.px - kp_lay.margin, kp_lay.py - kp_lay.margin);
    kp_mig_tip();
}

/******************************************************************************/
/* The classic look (WINDOW_STYLE=CLASSIC): the panel as it was before 2026-11-25, in the creature window's dress (the
   game's ornate frame, its lettering for headings and buttons, the plain font for what is read, the side panel's bars
   and frames), drawn by its buttons. Its code is the old one, renamed kpc_. */

/* The window in its own units (a unit is a side panel's unit where there is room: kp_place). */
#define KPC_W 480
#define KPC_H 352                        /* (280 before 2026-12-12: room for the Portal Level and the Champion page) */
#define KPC_EDGE 24
#define KPC_TAB_Y 12
#define KPC_TAB_H 24
#define KPC_TOP 48                       /* under the tabs */
#define KPC_FOOT_Y (KPC_H - 40)           /* the buttons at the foot */
#define KPC_FOOT_H 26
#define KPC_RIGHT_X 250                  /* the statistics */
#define KPC_VALUE_X 370
#define KPC_VALUE_W (KPC_W - KPC_EDGE - KPC_VALUE_X)
#define KPC_PORTRAIT 84
/* the portrait choice: a grid in the statistics' place (right of the level's bar) */
#define KPC_PICK_X (KPC_W - KPC_EDGE - KPC_PICK_COLS * KPC_PICK_CELL + 4)
#define KPC_PICK_Y 70
#define KPC_PICK_CELL 36
#define KPC_PICK_COLS 6
#define KPC_PICK_ROWS 4
#define KPC_PICKS (KPC_PICK_COLS * KPC_PICK_ROWS)
/* the frame's ornaments past the window's edge (as the creature window's) */
#define KPC_ORN_SIDE 34
#define KPC_ORN_TOP 14
#define KPC_ORN_BOTTOM 30
#define KPC_AIR 2


/** Where button n stood in the classic layout, in its units (x, y, w, h). */
static void kpc_rect(int n, int *r)
{
    r[0] = r[1] = r[2] = r[3] = 0;
    if (n == KpB_Ground)
    {
        r[2] = KPC_W;
        r[3] = KPC_H;
    } else if (((n >= KpB_Tab0) && (n <= KpB_Tab2)) || (n == KpB_TabCh) || (n == KpB_Migrate))
    {
        if (kp_view != PLAYER_NONE)
            return; /* (another player's Profile: no tabs, no Migrate) */
        if ((n == KpB_Migrate) && (kp_tab != KpT_Profile))
            return;
        if (n == KpB_Migrate)
        {
            r[0] = KPC_EDGE;
            r[1] = KPC_FOOT_Y;
            r[2] = 150;
            r[3] = KPC_FOOT_H;
            return;
        }
        const int slot = (n == KpB_Tab0) ? 0 : (n == KpB_TabCh) ? 1 : (n == KpB_Tab1) ? 2 : 3;
        r[0] = KPC_EDGE + 84 * slot; /* (four tabs since 2026-12-12: clear of Close) */
        r[1] = KPC_TAB_Y;
        r[2] = 80;
        r[3] = KPC_TAB_H;
    } else if (n == KpB_Close)
    {
        r[0] = KPC_W - KPC_EDGE - 96;
        r[1] = KPC_TAB_Y;
        r[2] = 96;
        r[3] = KPC_TAB_H;
    } else if ((n >= KpB_ChChoose) && (n <= KpB_ChDown))
    {
        /* the Champion's choice (2026-12-12, the classic window: "Finish it completely then") */
        if ((kp_tab != KpT_Champion) || (kp_view != PLAYER_NONE))
            return;
        const TbBool paged = (kp_ch_n > KP_CH_ROWS);
        if (n == KpB_ChChoose)
        {
            r[0] = KPC_CH_X; r[1] = KPC_CH_Y; r[2] = KPC_CH_W; r[3] = 24;
        } else if (kp_ch_open && (n >= KpB_ChRow0) && (n < KpB_ChRow0 + KP_CH_ROWS))
        {
            const int k = n - KpB_ChRow0;
            if (kp_ch_first + k < kp_ch_n)
            {
                r[0] = KPC_CH_X; r[1] = KPC_CH_Y + 26 + KPC_CH_ROW * k; r[2] = KPC_CH_W - (paged ? 24 : 0); r[3] = KPC_CH_ROW;
            }
        } else if (kp_ch_open && paged && (n == KpB_ChUp))
        {
            r[0] = KPC_CH_X + KPC_CH_W - 20; r[1] = KPC_CH_Y + 28; r[2] = 18; r[3] = KPC_CH_ROW * KP_CH_ROWS - 4;
        }
    } else if (kp_tab != KpT_Profile)
        return; /* (the Profile's portrait, its choice and Migrate: on the Profile only) */
    else if (n == KpB_Portrait)
    {
        r[0] = KPC_EDGE;
        r[1] = KPC_TOP + 26;
        r[2] = r[3] = KPC_PORTRAIT;
    } else if (n == KpB_Migrate)
    {
        r[0] = KPC_EDGE;
        r[1] = KPC_FOOT_Y;
        r[2] = 150;
        r[3] = KPC_FOOT_H;
    } else if (n == KpB_MigHelp)
    {
        if (kp_view != PLAYER_NONE)
            return;
        r[0] = KPC_EDGE + 150 + 8; /* (the "?" beside Migrate, 2026-12-16) */
        r[1] = KPC_FOOT_Y;
        r[2] = r[3] = KPC_FOOT_H;
    } else if ((n >= KpB_Pick0) && (n < KpB_Pick0 + KPC_PICKS))
    {
        const int k = n - KpB_Pick0;
        r[0] = KPC_PICK_X + KPC_PICK_CELL * (k % KPC_PICK_COLS);
        r[1] = KPC_PICK_Y + KPC_PICK_CELL * (k / KPC_PICK_COLS);
        r[2] = r[3] = KPC_PICK_CELL - 4;
    }
}

/** The classic window on the screen as it is now (the old kp_place). */
static void kpc_place(struct GuiMenu *gmnu)
{
    const int sw = MyScreenWidth, sh = MyScreenHeight;
    int upp = sw * 16 * 90 / 100 / (KPC_W + 2 * (KPC_ORN_SIDE + KPC_AIR));
    upp = min(upp, sh * 16 * 86 / 100 / (KPC_H + KPC_ORN_TOP + KPC_ORN_BOTTOM + 2 * KPC_AIR));
    upp = max(upp, 4);
    kpc_upp = upp;
    gmnu->width = KPC_W * upp / 16;
    gmnu->height = KPC_H * upp / 16;
    const int orn_top = KPC_ORN_TOP * upp / 16, orn_bottom = KPC_ORN_BOTTOM * upp / 16;
    int x = (sw - gmnu->width) / 2 + kp_off_x;
    int y = (sh - gmnu->height - orn_top - orn_bottom) / 2 + orn_top + kp_off_y;
    /* (kept on the screen: its body, if not all its ornaments) */
    x = max(0, min(x, sw - gmnu->width));
    y = max(orn_top / 2, min(y, sh - gmnu->height));
    kp_off_x = x - (sw - gmnu->width) / 2;
    kp_off_y = y - ((sh - gmnu->height - orn_top - orn_bottom) / 2 + orn_top);
    gmnu->pos_x = x;
    gmnu->pos_y = y;
    kpc_x = x;
    kpc_y = y;
    kp_lay.u = (float)upp / 16.0f; /* (the drag's threshold) */
    int n = 0;
    memset(kp_btn, 0, sizeof(kp_btn));
    for (int i = 0; (i < ACTIVE_BUTTONS_COUNT) && (gmnu->buttons != NULL) && (n < KpB_Count); i++)
    {
        struct GuiButton *gbtn = &active_buttons[i];
        if (((gbtn->flags & LbBtnF_Active) == 0) || (gbtn->gmenu_idx != gmnu->number))
            continue;
        if (gmnu->buttons[n].gbtype == -1)
            break;
        int r[4];
        kpc_rect(n, r);
        kp_btn[n] = gbtn;
        n++;
        gbtn->scr_pos_x = gmnu->pos_x + r[0] * upp / 16;
        gbtn->scr_pos_y = gmnu->pos_y + r[1] * upp / 16;
        gbtn->pos_x = gbtn->scr_pos_x;
        gbtn->pos_y = gbtn->scr_pos_y;
        gbtn->width = r[2] * upp / 16;
        gbtn->height = r[3] * upp / 16;
    }
}

/** A sunken box for a number: black with a thin rule round it. */
static void kpc_well(int x, int y, int w, int h)
{
    const int lw = max((kpc_upp + 8) / 32, 1);
    LbDrawBox(x, y, w, h, colours[0][0][0]);
    const TbPixel rule = world_window_ink(WwI_Rule);
    LbDrawBox(x, y, w, lw, rule);
    LbDrawBox(x, y + h - lw, w, lw, rule);
    LbDrawBox(x, y, lw, h, rule);
    LbDrawBox(x + w - lw, y, lw, h, rule);
}

/** A creature kind's portrait, sized w x w pixels at (x, y). */
static void kpc_portrait(int x, int y, int w, ThingModel model)
{
    const long spr_idx = get_creature_model_graphics(model, CGI_QuerySymbol);
    if (spr_idx <= 0)
        return;
    const struct TbSprite *spr = get_button_sprite_for_player(spr_idx, my_player_number);
    if ((spr == NULL) || (spr->SWidth == 0))
        return;
    LbSpriteDrawResized(x, y, w * 16 / spr->SWidth, spr);
}

/** The game's bar (draw_bar64k), lit while the mouse is on it or it is chosen, its word on its middle. */
static void kpc_bar(struct GuiButton *gbtn, TbBool lit, const char *word)
{
    world_window_classic_bar(gbtn->scr_pos_x, gbtn->scr_pos_y, gbtn->width, gbtn->height, word, lit, true);
}

/** The drag: a press on the top strip (the tabs' row and the frame over it) takes hold; once the mouse has moved a few
 *  pixels the window follows it until the button is let go, and the click that ends a drag does nothing else. */
static void kpc_drag(const struct GuiMenu *gmnu)
{
    const TbBool down = (lbDisplay.MLeftButton != 0);
    const int mx = GetMouseX(), my = GetMouseY();
    if (down && !kp_was_down)
    {
        kp_dragged = false;
        const int top = gmnu->pos_y - KPC_ORN_TOP * kpc_upp / 16, bottom = gmnu->pos_y + (KPC_TOP - 6) * kpc_upp / 16;
        kp_dragging = (mx >= gmnu->pos_x) && (mx < gmnu->pos_x + gmnu->width) && (my >= top) && (my < bottom);
        kp_grab_mx = mx;
        kp_grab_my = my;
        kp_grab_x = kp_off_x;
        kp_grab_y = kp_off_y;
    }
    if (down && kp_dragging)
    {
        const int dx = mx - kp_grab_mx, dy = my - kp_grab_my;
        if (kp_dragged || (abs(dx) + abs(dy) > max(4, kpc_upp / 8)))
        {
            kp_dragged = true;
            kp_off_x = kp_grab_x + dx;
            kp_off_y = kp_grab_y + dy;
        }
    }
    if (!down)
        kp_dragging = false;
    kp_was_down = down;
}

/** The side panel's long bar (the Profile's level bar) at (bx, by), bw wide: lit to frac, the text on it. */
static void kpc_xpbar(int bx, int by, int bw, float frac, const char *text)
{
    const int pn = bw * 100 / 95; /* (the bar's own measures are 140ths of this: see the creature window's name bar) */
    const struct TbSprite *spr = get_panel_sprite(GPS_rpanel_bar_long_full);
    if ((spr != NULL) && (spr->SWidth > 0))
        draw_gui_panel_sprite_left(bx, by, bw * 16 / spr->SWidth, GPS_rpanel_bar_long_full);
    long lost = 126 - (long)(126.0f * max(0.0f, min(frac, 1.0f)));
    lost = max(0L, min(lost, 126L));
    if (lost > 0)
        LbDrawBox(bx + ((128 - lost) * pn + 70) / 140, by + (4 * pn + 70) / 140, (lost * pn + 70) / 140, (14 * pn + 70) / 140,
            colours[0][0][0]);
    const int cap = max(9 * kpc_upp / 16, world_window_plain_cap());
    world_window_plain(bx, by + (4 * pn + 70) / 140 + ((14 * pn / 140) - cap) / 2, bw * 128 / 133, cap, 1, world_window_ink(WwI_Bright),
        text);
}

/** A gear slot: a diamond, dark inside a gold edge, (cx, cy) its middle, r its half width (pixels). */
static void kpc_diamond(int cx, int cy, int r)
{
    const int lw = max(1, kpc_upp / 16);
    const TbPixel edge = world_window_ink(WwI_Gold), inner = world_window_ink(WwI_Rule);
    for (int dy = -r; dy <= r; dy++)
    {
        const int half = r - abs(dy);
        LbDrawBox(cx - half, cy + dy, 2 * half + 1, 1, colours[0][0][0]);
        LbDrawBox(cx - half, cy + dy, min(lw + 1, half + 1), 1, edge);
        LbDrawBox(cx + half - min(lw, half), cy + dy, min(lw + 1, half + 1), 1, edge);
        const int ih = half - 3 * lw;
        if ((ih > 0) && (abs(dy) <= r - 3 * lw))
        {
            LbDrawBox(cx - ih, cy + dy, 1, 1, inner);
            LbDrawBox(cx + ih, cy + dy, 1, 1, inner);
        }
    }
}

/** The classic window's Champion page (2026-12-12): the Champion's portrait, name, level and bar on the left (as the
 *  Profile's), the gear's slots beside the portrait; the choice, the wait, the record on the right; the rules under
 *  both; the choice's list over the right column while it is open. */
static void kpc_champion(const struct GuiMenu *gmnu)
{
    const int upp = kpc_upp;
#define U(v) ((v) * upp / 16)
    const int gx = gmnu->pos_x, gy = gmnu->pos_y;
    const PlayerNumber me = my_player_number;
    if ((me < 0) || (me >= PLAYERS_MAX))
        return;
    const int cap = max(U(9), world_window_plain_cap());
    const TbBool have = world_champion_named(me); /* (also one frozen with its far ground) */
    const TbBool fallen = have && (game.world_ch_out_until[me] != 0);
    /* the name over the portrait */
    {
        char name[64];
        if (have)
            snprintf(name, sizeof(name), "%s", (game.world_ch_name[me][0] != 0) ? game.world_ch_name[me] :
                kp_kind_name((ThingModel)game.world_ch_model[me]));
        else
            snprintf(name, sizeof(name), "%s", world_text("No Champion"));
        world_window_display(gx + U(KPC_EDGE), gy + U(KPC_TOP + 4), U(KPC_CH_X - KPC_EDGE - 30), U(15), 0, name);
    }
    /* the portrait */
    {
        const int x = gx + U(KPC_EDGE), y = gy + U(KPC_TOP + 26), w = U(KPC_PORTRAIT);
        kpc_well(x, y, w, w);
        if (have)
            kpc_portrait(x, y, w, (ThingModel)game.world_ch_model[me]);
        else
            world_window_display(x, y + w / 4, w, w / 3, 1, "?");
    }
    /* the gear's slots beside it: four diamonds (a later feature) */
    {
        const int x0 = KPC_EDGE + KPC_PORTRAIT + 12, x1 = KPC_CH_X - 30;
        const int cxa = (x0 * 3 + x1) / 4, cxb = (x0 + x1 * 3) / 4;
        const int r = U(17);
        kpc_diamond(gx + U(cxa), gy + U(KPC_TOP + 26 + 20), r);
        kpc_diamond(gx + U(cxb), gy + U(KPC_TOP + 26 + 20), r);
        kpc_diamond(gx + U(cxa), gy + U(KPC_TOP + 26 + 62), r);
        kpc_diamond(gx + U(cxb), gy + U(KPC_TOP + 26 + 62), r);
        world_window_plain(gx + U(x0), gy + U(KPC_TOP + 26 + 84) - cap / 2, U(x1 - x0), cap, 1, world_window_ink(WwI_Dim), world_text("Gear: later"));
    }
    /* its level and bar, as the Profile's */
    {
        char line[96];
        const int ly = gy + U(KPC_TOP + 28 + KPC_PORTRAIT + 10);
        if (!have)
            snprintf(line, sizeof(line), "%s", world_text("CHOOSE A CREATURE"));
        else if (game.world_ch_bonus[me] > 0)
            snprintf(line, sizeof(line), world_text("LEVEL %d (+%d)"), (int)game.world_ch_level[me], (int)game.world_ch_bonus[me]);
        else
            snprintf(line, sizeof(line), world_text("LEVEL %d"), (int)game.world_ch_level[me]);
        world_window_display(gx + U(KPC_EDGE), ly, U(190), U(11), 0, line);
        if (have)
        {
            char t[48];
            snprintf(t, sizeof(t), world_text("%d%% to Level %d"), (int)game.world_ch_xp[me] * 100 / 255, (int)game.world_ch_level[me] + 1);
            kpc_xpbar(gx + U(KPC_EDGE), ly + U(17), U(200), (float)game.world_ch_xp[me] / 255.0f, t);
        }
        if (fallen)
        {
            char t[32], s[96];
            kp_ch_span((long)(GameTurnDelta)(game.world_ch_out_until[me] - game.play_gameturn) / max(1L, (long)turns_per_second), t,
                sizeof(t));
            snprintf(s, sizeof(s), world_text("Fallen: wakes in %s"), t);
            world_window_plain(gx + U(KPC_EDGE), ly + U(42), U(200), cap, 0, world_window_ink(WwI_Gold), s);
        }
    }
    /* the right column: its heading, the record */
    world_window_display(gx + U(KPC_CH_X), gy + U(KPC_TOP + 4), U(KPC_W - KPC_EDGE - KPC_CH_X), U(15), 2, world_text("CHAMPION"));
    {
        char line[256], lines[3][WORLD_WINDOW_LINE];
        const int kind = kp_ch_wait_line(line, sizeof(line));
        const int n = world_window_plain_wrap(line, cap, U(KPC_CH_W), lines, 3);
        for (int i = 0; i < n; i++)
            world_window_plain(gx + U(KPC_CH_X), gy + U(KPC_CH_Y + 30) + i * (cap + U(3)), U(KPC_CH_W), cap, 0,
                world_window_ink((kind == 2) ? WwI_Gold : (kind == 1) ? WwI_Bright : WwI_Dim), lines[i]);
    }
    {
        char vals[4][32];
        kp_count(game.world_ch_heroes[me], vals[0], 32);
        kp_count(game.world_ch_creatures[me], vals[1], 32);
        if (have)
            kp_ch_span((long)(game.play_gameturn - game.world_ch_since[me]) / max(1L, (long)turns_per_second), vals[2], 32);
        else
            snprintf(vals[2], 32, "-");
        kp_count(game.world_ch_felled[me], vals[3], 32);
        static const char *labels[4] = {"HEROES KILLED", "CREATURES KILLED", "TIME AS CHAMPION", "TIMES FELLED"};
        for (int r = 0; r < 4; r++)
        {
            const int ry = gy + U(KPC_CH_Y + 70 + 24 * r);
            world_window_display(gx + U(KPC_RIGHT_X - 20), ry + U(4), U(KPC_VALUE_X - 8 - (KPC_RIGHT_X - 20)), U(9), 2, world_text(labels[r]));
            kpc_well(gx + U(KPC_VALUE_X), ry, U(KPC_VALUE_W), U(17));
            world_window_plain(gx + U(KPC_VALUE_X + 4), ry + (U(17) - cap) / 2, U(KPC_VALUE_W - 8), cap, 2,
                world_window_ink(WwI_Bright), vals[r]);
        }
    }
    /* the rules, under both columns */
    {
        const TbPixel rule = world_window_ink(WwI_Rule);
        const int lw = max((upp + 8) / 32, 1);
        const int top = KPC_CH_Y + 70 + 24 * 4 + 4;
        LbDrawBox(gx + U(KPC_EDGE), gy + U(top), U(KPC_W - 2 * KPC_EDGE), lw, rule);
        static const char *const rules[3] = {
            "Your Champion wears your crown for all to see; press K to possess it. It gains +5% damage, armour, health and speed and "
            "your keeper levels on top of its own (up to your dungeon's age in days), and gives +2% to your creatures within 5 slabs.",
            "It never dies for good: fallen, it sleeps a day in its lair and wakes a level lower. While it lies fallen, or an enemy "
            "holds or turns it, all your creatures deal half damage - until it wakes or you name another.",
            "You may name a new Champion once a week. Given to the Temple, the title ends."};
        int y = gy + U(top + 6);
        const int bottom = gy + U(KPC_H - 12);
        for (int i = 0; i < 3; i++)
        {
            char lines[6][WORLD_WINDOW_LINE];
            const int n = world_window_plain_wrap(world_text(rules[i]), cap, U(KPC_W - 2 * KPC_EDGE), lines, 6);
            for (int k = 0; (k < n) && (y + cap <= bottom); k++)
            {
                world_window_plain(gx + U(KPC_EDGE), y, U(KPC_W - 2 * KPC_EDGE), cap, 0,
                    world_window_ink((i == 1) ? WwI_Gold : WwI_Dim), lines[k]);
                y += cap + U(3);
            }
            y += U(3);
        }
    }
    /* the choice's list over the right column */
    if (kp_ch_open && (kp_ch_blocked() == 0))
    {
        const int rows = min(KP_CH_ROWS, max(1, kp_ch_n - kp_ch_first));
        const int lx = gx + U(KPC_CH_X), ly = gy + U(KPC_CH_Y + 26), lwid = U(KPC_CH_W);
        kpc_well(lx, ly, lwid, U(KPC_CH_ROW) * rows + U(2));
        if (kp_ch_n == 0)
            world_window_plain(lx + U(6), ly + (U(KPC_CH_ROW) - cap) / 2, lwid - U(12), cap, 0, world_window_ink(WwI_Dim),
                world_text("You have no creatures to choose from."));
        const TbBool paged = (kp_ch_n > KP_CH_ROWS);
        for (int k = 0; k < rows; k++)
        {
            if (kp_ch_first + k >= kp_ch_n)
                break;
            const struct Thing *thing = thing_get(kp_ch_list[kp_ch_first + k]);
            if (!thing_exists(thing))
                continue;
            const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
            const int ry = ly + U(1) + U(KPC_CH_ROW) * k, rw = lwid - (paged ? U(24) : 0);
            const struct GuiButton *rb = kp_btn[KpB_ChRow0 + k];
            const TbBool hot = (rb != NULL) && ((rb->flags & LbBtnF_MouseOver) != 0);
            if (hot)
                LbDrawBox(lx + U(2), ry, rw - U(4), U(KPC_CH_ROW) - U(1), world_window_ink(WwI_Rule));
            const char *given = world_misdeeds_shown_name(thing);
            char row[96], lv[16];
            if ((given != NULL) && (given[0] != 0))
                snprintf(row, sizeof(row), "%s, %s", given, kp_kind_name(thing->model));
            else
                snprintf(row, sizeof(row), "%s", kp_kind_name(thing->model));
            snprintf(lv, sizeof(lv), "L%d", creature_control_invalid(cctrl) ? 0 : (int)cctrl->exp_level + 1);
            const TbBool cur = (thing->index == game.world_ch_thing[me]);
            world_window_plain(lx + U(6), ry + (U(KPC_CH_ROW) - cap) / 2, rw - U(46), cap, 0,
                world_window_ink(cur ? WwI_Gold : WwI_Bright), row);
            world_window_plain(lx + rw - U(40), ry + (U(KPC_CH_ROW) - cap) / 2, U(34), cap, 2, world_window_ink(WwI_Dim), lv);
        }
        float b[4], l[4], ty, th;
        if (kp_ch_px(b, l, &ty, &th))
        {
            LbDrawBox((int)b[0], (int)b[1], (int)(b[2] - b[0]), (int)(b[3] - b[1]), world_window_ink(WwI_Rule));
            LbDrawBox((int)b[0] + U(3), (int)ty, (int)(b[2] - b[0]) - U(6), max(2, (int)th), world_window_ink(kp_ch_bar_drag ? WwI_Bright : WwI_Gold));
        }
    }
#undef U
}

static void kpc_background(struct GuiMenu *gmnu)
{
    kpc_drag(gmnu);
    kpc_place(gmnu);
    kp_ch_scroll();
    const int upp = kpc_upp;
#define U(v) ((v) * upp / 16)
    const int gx = gmnu->pos_x, gy = gmnu->pos_y;
    world_window_frame(gx, gy, gmnu->width, gmnu->height, upp);
    const TbPixel rule = world_window_ink(WwI_Rule);
    const int lw = max((upp + 8) / 32, 1);
    LbDrawBox(gx + U(KPC_EDGE), gy + U(KPC_TOP - 6), U(KPC_W - 2 * KPC_EDGE), lw, rule);
    const PlayerNumber me = kp_who();
    if ((kp_tab == KpT_Champion) && (kp_view == PLAYER_NONE))
    {
        kpc_champion(gmnu);
        return;
    }
    if (kp_tab != KpT_Profile)
    {
        const char *what = (kp_tab == KpT_Upgrades) ? world_text("UPGRADES") : world_text("SOCIAL");
        world_window_display(gx + U(KPC_EDGE), gy + U(110), U(KPC_W - 2 * KPC_EDGE), U(18), 1, what);
        world_window_plain(gx + U(KPC_EDGE), gy + U(142), U(KPC_W - 2 * KPC_EDGE), max(U(9), world_window_plain_cap()), 1,
            world_window_ink(WwI_Dim), world_text("Coming soon."));
        return;
    }
    /* the name */
    const struct PlayerInfo *player = get_player(me);
    const char *name = ((player != NULL) && (player->player_name[0] != 0)) ? player->player_name : world_text("Keeper");
    world_window_display(gx + U(KPC_EDGE), gy + U(KPC_TOP + 4), U(KPC_RIGHT_X - KPC_EDGE - 16), U(15), 0, name);
    /* the level and its bar: the XP since this level began, of what the next one needs */
    {
        const int lv = world_player_level(me);
        const uint32_t xp = world_player_xp(me);
        char line[96];
        snprintf(line, sizeof(line), world_text("LEVEL %d"), lv);
        const int ly = gy + U(KPC_TOP + 28 + KPC_PORTRAIT + 10);
        world_window_display(gx + U(KPC_EDGE), ly, U(160), U(11), 0, line);
        const int bw = U(200);
        const int pn = bw * 100 / 95; /* (the bar's own measures are 140ths of this: see the creature window's name bar) */
        const int bx = gx + U(KPC_EDGE), by = ly + U(17);
        const struct TbSprite *spr = get_panel_sprite(GPS_rpanel_bar_long_full);
        if ((spr != NULL) && (spr->SWidth > 0))
            draw_gui_panel_sprite_left(bx, by, bw * 16 / spr->SWidth, GPS_rpanel_bar_long_full);
        long lost = 0;
        if (lv >= WORLD_PLAYER_LEVEL_MAX)
            snprintf(line, sizeof(line), world_text("%lu XP (highest level)"), (unsigned long)xp);
        else
        {
            const uint32_t from = world_player_level_xp(lv), to = world_player_level_xp(lv + 1);
            const uint32_t have = (xp > from) ? (xp - from) : 0, need = (to > from) ? (to - from) : 1;
            lost = 126 - (long)(126.0 * (double)min(have, need) / (double)need);
            snprintf(line, sizeof(line), "%lu / %lu", (unsigned long)xp, (unsigned long)to);
        }
        lost = max(0L, min(lost, 126L));
        if (lost > 0)
            LbDrawBox(bx + ((128 - lost) * pn + 70) / 140, by + (4 * pn + 70) / 140, (lost * pn + 70) / 140, (14 * pn + 70) / 140,
                colours[0][0][0]);
        const int cap = max(U(9), world_window_plain_cap()); /* (as the statistics' numbers) */
        world_window_plain(bx, by + (4 * pn + 70) / 140 + ((14 * pn / 140) - cap) / 2, bw * 128 / 133, cap, 1,
            world_window_ink(WwI_Bright), line);
    }
    /* the Portal Level (2026-12-12, "Add a 'Portal Level' in the Player profile with an experience bar just like the
       Player experience bar. It should also mention what Level new creatures come in"): under the keeper's level */
    if (world_mode_active())
    {
        int pl = 1, have = 0, need = 1, arrive = 1;
        world_misdeeds_portal_level(me, &pl, &have, &need, &arrive);
        char line[96], t[32];
        const int py = gy + U(KPC_TOP + 28 + KPC_PORTRAIT + 10 + 50);
        snprintf(line, sizeof(line), world_text("PORTAL LEVEL %d"), pl);
        world_window_display(gx + U(KPC_EDGE), py, U(190), U(11), 0, line);
        snprintf(t, sizeof(t), "%d / %d", have, max(need, 1));
        kpc_xpbar(gx + U(KPC_EDGE), py + U(17), U(200), (float)have / (float)max(need, 1), t);
        snprintf(line, sizeof(line), world_text("New creatures arrive at level %d"), arrive);
        world_window_plain(gx + U(KPC_EDGE), py + U(42), U(200), max(U(9), world_window_plain_cap()), 0, world_window_ink(WwI_Dim), line);
    }
    /* "Migration in progress" over its button */
    if ((kp_view == PLAYER_NONE) && (world_migrate_state(me) != WMig_None))
    {
        const int cap = max(U(8), world_window_plain_cap());
        world_window_plain(gx + U(KPC_EDGE), gy + U(KPC_FOOT_Y) - cap - U(5), U(150), cap, 1, world_window_ink(WwI_Gold),
            (world_migrate_state(me) == WMig_Going) ? world_text("Migration in progress") : world_text("Returning home"));
    }
    /* the rank */
    {
        char line[64];
        snprintf(line, sizeof(line), world_text("RANK #%d"), kp_rank(me));
        const int rx = gx + U(KPC_W - KPC_EDGE - 128), ry = gy + U(KPC_FOOT_Y - 6);
        kpc_well(rx, ry, U(128), U(KPC_FOOT_H + 10));
        world_window_display(rx, ry + U(9), U(128), U(18), 1, line);
    }
    if (kp_picking)
    {
        /* the choice of portrait over the statistics */
        kp_find_kinds();
        world_window_display(gx + U(KPC_PICK_X), gy + U(KPC_TOP + 4), U(KPC_PICK_COLS * KPC_PICK_CELL), U(13), 1, world_text("CHOOSE A PORTRAIT"));
        if (kp_kinds_n == 0)
            world_window_plain(gx + U(KPC_PICK_X), gy + U(KPC_PICK_Y + 40), U(KPC_PICK_COLS * KPC_PICK_CELL),
                max(U(9), world_window_plain_cap()), 1, world_window_ink(WwI_Dim), world_text("You have no creatures to choose from."));
        return;
    }
    /* the statistics */
    world_window_display(gx + U(KPC_RIGHT_X), gy + U(KPC_TOP + 4), U(KPC_W - KPC_EDGE - KPC_RIGHT_X), U(15), 2, world_text("STATS"));
    const struct WorldPlayerStats *st = world_player_stats(me);
    char vals[6][32];
    kp_time(st->play_turns, vals[0], sizeof(vals[0]));
    snprintf(vals[1], sizeof(vals[1]), "%lu", (unsigned long)st->hearts);
    snprintf(vals[2], sizeof(vals[2]), "%lu", (unsigned long)st->hearts_lost);
    snprintf(vals[3], sizeof(vals[3]), "%lu", (unsigned long)st->heroes_killed);
    snprintf(vals[4], sizeof(vals[4]), "%lu", (unsigned long)st->creatures_killed);
    snprintf(vals[5], sizeof(vals[5]), world_text("%lu slabs"), (unsigned long)st->dug_farthest);
    static const char *labels[6] = {"TIME PLAYED", "KEEPERS DEFEATED", "HEARTS LOST", "HEROES KILLED", "CREATURES KILLED",
        "LONGEST DISTANCE DUG"};
    for (int r = 0; r < 6; r++)
    {
        const int ry = gy + U(KPC_TOP + 30 + 26 * r);
        world_window_display(gx + U(KPC_RIGHT_X - 110), ry + U(4), U(KPC_VALUE_X - 8 - (KPC_RIGHT_X - 110)), U(9), 2, world_text(labels[r]));
        kpc_well(gx + U(KPC_VALUE_X), ry, U(KPC_VALUE_W), U(17));
        const int cap = max(U(9), world_window_plain_cap());
        world_window_plain(gx + U(KPC_VALUE_X + 4), ry + (U(17) - cap) / 2, U(KPC_VALUE_W - 8), cap, 2,
            world_window_ink(WwI_Bright), vals[r]);
    }
#undef U
}

static void kpc_close_draw(struct GuiButton *gbtn)
{
    kpc_bar(gbtn, (gbtn->flags & LbBtnF_MouseOver) != 0, (kp_view != PLAYER_NONE) ? world_text("Exit") : world_text("Close"));
}

static void kpc_tab_draw(struct GuiButton *gbtn)
{
    if (kp_view != PLAYER_NONE)
        return;
    static const char *names[4] = {"Profile", "Upgrades", "Social", "Champion"};
    const int t = gbtn->content.lval;
    kpc_bar(gbtn, (t == kp_tab) || ((gbtn->flags & LbBtnF_MouseOver) != 0), world_text(names[(t >= 0) && (t < 4) ? t : 0]));
}

static void kpc_portrait_draw(struct GuiButton *gbtn)
{
    if (kp_tab != KpT_Profile)
        return;
    const int x = gbtn->scr_pos_x, y = gbtn->scr_pos_y, w = gbtn->width;
    kpc_well(x, y, w, gbtn->height);
    const ThingModel model = world_player_stats(kp_who())->portrait;
    if (model > 0)
        kpc_portrait(x, y, w, model); /* (to the frame's edges: the user, 2026-11-19) */
    else
    {
        world_window_display(x, y + w / 4, w, w / 3, 1, "?");
        world_window_plain(x, y + w * 3 / 4, w, max(w / 9, world_window_plain_cap()), 1, world_window_ink(WwI_Dim), world_text("Choose"));
    }
    if (((gbtn->flags & LbBtnF_MouseOver) != 0) || kp_picking)
    {
        const TbPixel lit = world_window_ink(WwI_Gold);
        const int lw = max((kpc_upp + 8) / 16, 1);
        LbDrawBox(x, y, w, lw, lit);
        LbDrawBox(x, y + gbtn->height - lw, w, lw, lit);
        LbDrawBox(x, y, lw, gbtn->height, lit);
        LbDrawBox(x + w - lw, y, lw, gbtn->height, lit);
    }
}

static void kpc_pick_draw(struct GuiButton *gbtn)
{
    const int k = gbtn->content.lval;
    if ((kp_tab != KpT_Profile) || !kp_picking || (k >= kp_kinds_n))
        return;
    const int x = gbtn->scr_pos_x, y = gbtn->scr_pos_y, w = gbtn->width;
    kpc_well(x, y, w, gbtn->height);
    kpc_portrait(x + w / 10, y + w / 10, w * 8 / 10, kp_kinds[k]);
    if ((gbtn->flags & LbBtnF_MouseOver) != 0)
    {
        const TbPixel lit = world_window_ink(WwI_Gold);
        const int lw = max((kpc_upp + 8) / 16, 1);
        LbDrawBox(x, y, w, lw, lit);
        LbDrawBox(x, y + gbtn->height - lw, w, lw, lit);
        LbDrawBox(x, y, lw, gbtn->height, lit);
        LbDrawBox(x + w - lw, y, lw, gbtn->height, lit);
        /* its name under the grid */
        const struct GuiMenu *gmnu = get_active_menu(gbtn->gmenu_idx);
        if (gmnu != NULL)
            world_window_plain(gmnu->pos_x + KPC_PICK_X * kpc_upp / 16, gmnu->pos_y + (KPC_PICK_Y + KPC_PICK_ROWS * KPC_PICK_CELL + 4) * kpc_upp / 16,
                KPC_PICK_COLS * KPC_PICK_CELL * kpc_upp / 16, max(9 * kpc_upp / 16, world_window_plain_cap()), 1, world_window_ink(WwI_Bright),
                kp_kind_name(kp_kinds[k]));
    }
}

static void kpc_migrate_draw(struct GuiButton *gbtn)
{
    if ((kp_tab != KpT_Profile) || (kp_view != PLAYER_NONE))
        return;
    const int st = world_migrate_state(my_player_number);
    kpc_bar(gbtn, ((gbtn->flags & LbBtnF_MouseOver) != 0) && (st != WMig_Returning) && hh_local_allows(HH_Architect),
        (st == WMig_None) ? world_text("Migrate Dungeon") : world_text("Cancel Migration"));
}

/** The classic look's "?" by Migrate Dungeon: the Objective notification's own button (its "?"), lit while
 *  hovered, and then its box above it in the window's dress (a sunken well, the plain font). */
static void kpc_mig_help_draw(struct GuiButton *gbtn)
{
    if ((kp_tab != KpT_Profile) || (kp_view != PLAYER_NONE))
        return;
    const TbBool hot = ((gbtn->flags & LbBtnF_MouseOver) != 0) || (kp_hover_test == KpB_MigHelp);
    struct WorldHelpCard card;
    kp_mig_texts(&card);
    world_window_classic_help(gbtn, kpc_upp, hot, &card);
}

void world_window_classic_help(struct GuiButton *gbtn, int upp, TbBool hot, const struct WorldHelpCard *card)
{
    const int ps = simple_gui_panel_sprite_height_units_per_px(gbtn, GPS_message_rpanel_msg_questn_act, 100);
    draw_gui_panel_sprite_left(gbtn->scr_pos_x, gbtn->scr_pos_y, ps, hot ? GPS_message_rpanel_msg_questn_act :
        GPS_message_rpanel_msg_questn_std);
    if (!hot)
        return;
#define U(v) ((v) * upp / 16)
    const int nt = WorldHelpLines;
    const int cap = max(U(8), world_window_plain_cap()), row = cap + U(5), pad = U(9), w = U(300), head = U(13);
    char lines[24][WORLD_WINDOW_LINE];
    int first[WorldHelpLines + 1], nl = 0;
    for (int i = 0; i < nt; i++)
    {
        first[i] = nl;
        nl += world_window_plain_wrap(world_text(card->lines[i]), cap, w - 2 * pad, &lines[nl], 24 - nl);
    }
    first[nt] = nl;
    const int h = pad + head + U(8) + nl * row + 2 * U(4) + pad;
    const int sw = MyScreenWidth / pixel_size;
    int x = gbtn->scr_pos_x + gbtn->width / 2 - w / 2, y = gbtn->scr_pos_y - h - U(6);
    x = max(2, min(x, sw - 2 - w));
    if (y < 2)
        y = gbtn->scr_pos_y + gbtn->height + U(6);
    y = max(2, min(y, MyScreenHeight / pixel_size - h - 2));
    kpc_well(x, y, w, h);
    world_window_display(x + pad, y + pad, w - 2 * pad, head, 0, world_text(card->title));
    int ty = y + pad + head + U(8);
    for (int i = 0; i < nt; i++)
    {
        if ((i == 1) || (i == 4))
            ty += U(4);
        const unsigned char ink = world_window_ink(((i == 0) || (i >= 4)) ? WwI_Gold : WwI_Bright);
        for (int k = first[i]; k < first[i + 1]; k++, ty += row)
            world_window_plain(x + pad, ty, w - 2 * pad, cap, 0, ink, lines[k]);
    }
#undef U
}

/** A button's drawing: the classic look draws each; the modern one paints them all with the window. */
static void kp_button_draw(struct GuiButton *gbtn)
{
    if (window_style != WinStyle_Classic)
        return;
    int n = -1;
    for (int b = 0; (b < KpB_Count) && (n < 0); b++)
        if (kp_btn[b] == gbtn)
            n = b;
    if (((n >= KpB_Tab0) && (n <= KpB_Tab2)) || (n == KpB_TabCh))
        kpc_tab_draw(gbtn);
    else if (n == KpB_Close)
        kpc_close_draw(gbtn);
    else if (n == KpB_Portrait)
        kpc_portrait_draw(gbtn);
    else if (n == KpB_Migrate)
        kpc_migrate_draw(gbtn);
    else if (n == KpB_MigHelp)
        kpc_mig_help_draw(gbtn);
    else if ((n >= KpB_Pick0) && (n < KpB_Pick0 + KP_PICKS))
        kpc_pick_draw(gbtn);
    else if ((n == KpB_ChChoose) && (kp_tab == KpT_Champion) && (kp_view == PLAYER_NONE))
    {
        const PlayerNumber me = my_player_number;
        const TbBool blocked = (kp_ch_blocked() != 0);
        char text[64];
        if (blocked)
            snprintf(text, sizeof(text), "%s", world_text("Locked"));
        else if ((me >= 0) && (me < PLAYERS_MAX) && world_champion_named(me))
            snprintf(text, sizeof(text), "%s", world_text("Pass the title"));
        else
            snprintf(text, sizeof(text), "%s", world_text("Choose"));
        kpc_bar(gbtn, !blocked && (((gbtn->flags & LbBtnF_MouseOver) != 0) || kp_ch_open), text);
    }
}

/******************************************************************************/
/* The buttons (painted with the window: they only take the mouse) */

static void kp_ground_rclick(struct GuiButton *gbtn)
{
    (void)gbtn;
    world_keeper_panel_close();
}

static void kp_close_click(struct GuiButton *gbtn)
{
    (void)gbtn;
    if (kp_click_was_drag())
        return;
    world_keeper_panel_close();
}

static void kp_tab_click(struct GuiButton *gbtn)
{
    if (kp_click_was_drag())
        return;
    /* the Pentagram (2026-11-27): Upgrades opens its own screen, away from the game */
    if (gbtn->content.lval == KpT_Upgrades)
    {
        world_keeper_panel_close();
        world_pentagram_screen_show();
        return;
    }
    /* the Social screen (2026-12-01): the same, its own screen */
    if (gbtn->content.lval == KpT_Social)
    {
        world_keeper_panel_close();
        world_social_screen_show();
        return;
    }
    kp_tab = gbtn->content.lval;
    kp_picking = false;
    kp_ch_open = false;
}

static void kp_ch_choose_click(struct GuiButton *gbtn)
{
    (void)gbtn;
    if (kp_click_was_drag() || (kp_tab != KpT_Champion) || (kp_view != PLAYER_NONE) || (kp_ch_blocked() != 0))
        return;
    kp_ch_open = !kp_ch_open;
    if (kp_ch_open)
    {
        kp_ch_first = 0;
        kp_ch_gather();
        SYNCLOG("Champion: the choice opens (%d creatures)", kp_ch_n);
    }
}

static void kp_ch_row_click(struct GuiButton *gbtn)
{
    if (kp_click_was_drag() || !kp_ch_open)
        return;
    const int k = kp_ch_first + (int)gbtn->content.lval;
    if ((k < 0) || (k >= kp_ch_n))
        return;
    kp_ch_open = false;
    SYNCLOG("Champion: this keeper names creature %d", (int)kp_ch_list[k]);
    set_players_packet_action(get_my_player(), PckA_WorldMisdeedPick, kp_ch_list[k], 150, 0, 0);
}

static void kp_ch_page_click(struct GuiButton *gbtn)
{
    if (kp_click_was_drag() || !kp_ch_open)
        return;
    (void)gbtn; /* (the scroll bar is dragged each frame: kp_ch_scroll) */
}

static void kp_portrait_click(struct GuiButton *gbtn)
{
    (void)gbtn;
    if (kp_click_was_drag())
        return;
    if ((kp_tab != KpT_Profile) || (kp_view != PLAYER_NONE))
        return;
    kp_picking = !kp_picking;
}

static void kp_pick_click(struct GuiButton *gbtn)
{
    if (kp_click_was_drag())
        return;
    const int k = gbtn->content.lval;
    if ((kp_tab != KpT_Profile) || !kp_picking || (k >= kp_kinds_n))
        return;
    set_players_packet_action(get_my_player(), PckA_WorldKeeperPanel, ((unsigned long)KpW_Portrait << 28), (unsigned long)kp_kinds[k], 0, 0);
    kp_picking = false;
}

static void kp_migrate_click(struct GuiButton *gbtn)
{
    if (!hh_try_local(HH_Architect)) return;
    (void)gbtn;
    if (kp_click_was_drag())
        return;
    if ((kp_tab != KpT_Profile) || (kp_view != PLAYER_NONE))
        return;
    if (world_migrate_state(my_player_number) == WMig_Going)
    {
        world_migrate_request_cancel();
        return;
    }
    if (world_migrate_state(my_player_number) != WMig_None)
        return; /* (on its way back: nothing to do but wait) */
    if (!thing_exists(get_player_soul_container(my_player_number)))
        return;
    /* the panel closes and the Hand becomes the Soul Container (world_migrate.c) */
    world_keeper_panel_close();
    world_migrate_arm();
}

/* (places and sizes are set every frame by kp_place) */
#define KP_AT 0, 0, 0, 0, 1, 1
#define KP_BTN(click, rclick, n) {LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, click, rclick, NULL, 0, KP_AT, kp_button_draw, 0, GUIStr_Empty, 0, {.lval = (n)}, 0, NULL }
#define KP_PICK(k) KP_BTN(kp_pick_click, NULL, k)

static struct GuiButtonInit world_keeper_panel_buttons[] = {
  /* the window's own ground, under every other button: a right click on it closes the panel */
  KP_BTN(NULL, kp_ground_rclick, 0),
  KP_BTN(kp_tab_click, NULL, KpT_Profile), KP_BTN(kp_tab_click, NULL, KpT_Upgrades), KP_BTN(kp_tab_click, NULL, KpT_Social),
  KP_BTN(kp_close_click, NULL, 0),
  KP_BTN(kp_portrait_click, NULL, 0),
  KP_BTN(kp_migrate_click, NULL, 0),
  KP_PICK(0), KP_PICK(1), KP_PICK(2), KP_PICK(3), KP_PICK(4), KP_PICK(5), KP_PICK(6), KP_PICK(7),
  KP_PICK(8), KP_PICK(9), KP_PICK(10), KP_PICK(11), KP_PICK(12), KP_PICK(13), KP_PICK(14), KP_PICK(15),
  KP_PICK(16), KP_PICK(17), KP_PICK(18), KP_PICK(19), KP_PICK(20), KP_PICK(21), KP_PICK(22), KP_PICK(23),
  /* the Champion's tab and page (2026-12-12) */
  KP_BTN(kp_tab_click, NULL, KpT_Champion),
  KP_BTN(kp_ch_choose_click, NULL, 0),
  KP_BTN(kp_ch_row_click, NULL, 0), KP_BTN(kp_ch_row_click, NULL, 1), KP_BTN(kp_ch_row_click, NULL, 2), KP_BTN(kp_ch_row_click, NULL, 3),
  KP_BTN(kp_ch_row_click, NULL, 4), KP_BTN(kp_ch_row_click, NULL, 5), KP_BTN(kp_ch_row_click, NULL, 6), KP_BTN(kp_ch_row_click, NULL, 7),
  KP_BTN(kp_ch_page_click, NULL, -1), KP_BTN(kp_ch_page_click, NULL, 1),
  /* the "?" by Migrate Dungeon (2026-12-16): hovered, a box above it says what Migrate needs */
  KP_BTN(NULL, NULL, 0),
  {              -1, BID_DEFAULT, 0, 0, NULL, NULL, NULL, 0, 0, 0, 0, 0, 0, 0, NULL, 0, 0, 0, {.lval = 0}, 0, NULL },
};

struct GuiMenu world_keeper_panel_menu =
 { GMnu_KEEPER_PANEL, 0, 1, world_keeper_panel_buttons, POS_GAMECTR, POS_GAMECTR, (int)KP_WIDE_W, (int)KP_WIDE_H, kp_background, 0, NULL, NULL, 0, 0, 0,};

void world_keeper_panel_draw_last(void)
{
    if (!world_keeper_panel_open())
        return;
    const MenuNumber num = menu_id_to_number(GMnu_KEEPER_PANEL);
    if (num < 0)
        return;
    struct GuiMenu *gmnu = get_active_menu(num);
    if ((gmnu == NULL) || (gmnu->visual_state == 0) || !gmnu->is_turned_on)
        return;
    const TbDrawFlagsMask flg_mem = RendererGetDrawFlags();
    const struct TbSpriteSheet *font_mem = lbFontPtr;
    LbTextSetFont(winfont);
    LbTextSetWindow(0, 0, MyScreenWidth / pixel_size, MyScreenHeight / pixel_size);
    if (gmnu->draw_cb != NULL)
        gmnu->draw_cb(gmnu);
    if (gmnu->visual_state == 2)
        draw_menu_buttons(gmnu);
    RendererSetDrawFlags(flg_mem);
    LbTextSetFont(font_mem); /* (audit 2026-11-21: what is drawn after it took this font) */
}

/******************************************************************************/
/** Where the Soul Container's picture stands on the screen (its box: a slab wide and high, objects.cfg Size_XY/Size_Z),
 *  in pixels. False: not on the screen. */
TbBool map_to_screen(struct Coord3d *pos, int32_t *screen_x, int32_t *screen_y); /* engine_render.c */
static TbBool kp_container_on_screen(int *x0, int *y0, int *x1, int *y1)
{
    const struct Thing *heart = get_player_soul_container(my_player_number);
    if (!thing_exists(heart) || (get_local_view_type() != PVT_DungeonTop))
        return false;
    /* (not before the view has been drawn once: its projection is set then - the first frame after a load came here
       first and called an empty one, 2026-11-26) */
    if (rotpers == NULL)
        return false;
    struct Coord3d base = heart->mappos, top = heart->mappos, a = heart->mappos, b = heart->mappos;
    const MapCoordDelta half = COORD_PER_STL * STL_PER_SLB / 2;
    top.z.val += (MapCoordDelta)max((int)heart->clipbox_size_z, (int)(COORD_PER_STL * STL_PER_SLB)) * 11 / 10;
    a.x.val -= half;
    b.x.val += half;
    int32_t bx, by, tx, ty, ax, ay, cx, cy;
    if (!map_to_screen(&base, &bx, &by) || !map_to_screen(&top, &tx, &ty) || !map_to_screen(&a, &ax, &ay) || !map_to_screen(&b, &cx, &cy))
        return false;
    const double slab_px = sqrt((double)(cx - ax) * (cx - ax) + (double)(cy - ay) * (cy - ay));
    const int w = (int)(slab_px * 0.55);
    *x0 = min(bx, tx) - w;
    *x1 = max(bx, tx) + w;
    *y0 = min(by, ty) - (int)(slab_px * 0.35); /* (its glow and crown stand above its box) */
    *y1 = max(by, ty) + (int)(slab_px * 0.3);
    return (*x1 > *x0) && (*y1 > *y0);
}

/** The pointer on the Soul Container's picture, with nothing else under the Hand first (a creature in front keeps it). */
static TbBool kp_container_hovered(void)
{
    if (local_state.local_thing_under_hand != 0)
    {
        const struct Thing *under = thing_get(local_state.local_thing_under_hand);
        if (thing_exists(under) && !object_is_clickable_by_player(under, my_player_number))
            return false;
    }
    int x0, y0, x1, y1;
    if (!kp_container_on_screen(&x0, &y0, &x1, &y1))
        return false;
    const int px = GetMouseX(), py = GetMouseY();
    return (px >= x0) && (px < x1) && (py >= y0) && (py < y1);
}

TbBool world_windows_escape(void)
{
    if (world_keeper_panel_open())
    {
        if (kp_picking)
            kp_picking = false; /* (the portrait choice closes first) */
        else
            world_keeper_panel_close();
        return true;
    }
    if (world_level_window_open())
    {
        world_level_window_close();
        return true;
    }
    if (world_inventory_open())
    {
        if (!world_inventory_cancel()) /* (the Sort list or Destroy's question first) */
            world_inventory_close(); /* (the Keepsakes Inventory, 2026-12-15) */
        return true;
    }
    return false;
}

TbBool world_hand_hover_local(void)
{
    if (!world_uses_endless_rules() || netstate_dedicated() || (get_local_view_type() != PVT_DungeonTop))
        return false;
    if (world_attract_active())
        return false; /* the main menu's scenery: no open Hand over the Soul Container or a book, its pointer is not the
                         player's */
    const struct UserState *ustate = get_local_user_state();
    if (user_state_invalid(ustate) || (ustate->work_state != PSt_CtrlDungeon) || !power_hand_is_empty(get_my_player()))
        return false;
    if (gameplay_cursor_is_over_gui() || world_keeper_panel_open() || world_level_window_open() || menu_is_active(GMnu_CREATURE_WINDOW) ||
        world_social_screen_open() || world_pentagram_screen_open() || world_inventory_open() || world_trade_ui_open())
        return false;
    return world_level_book_hovered() || kp_container_hovered();
}

void world_hand_draw_hover(void)
{
    if (!world_hand_hover_local() || power_hand_is_hovering(get_displayed_user()))
        return; /* (the game's own open Hand is drawn then) */
    const struct PlayerInfo *player = get_my_player();
    int32_t cx, cy;
    if ((player == NULL) || !get_gameplay_cursor_position(&cx, &cy))
        return;
    /* its frame as the game's own Hand steps it (anim_speed 256ths of a frame a turn); the game's Hand object's own frame
       when there is one, so that it goes on smoothly from it */
    const struct PowerHandConfigStats *hcs = &game.conf.power_hand_conf.pwrhnd_cfg_stats[player->hand_idx];
    const long anim = hcs->anim_idx[HndA_Hover];
    const long frames = max((long)keepersprite_frames((unsigned short)anim), 1L);
    long frame = (long)((game.play_gameturn * (unsigned long)max((int)hcs->anim_speed[HndA_Hover], 1)) / 256UL) % frames;
    const struct UserState *ustate = get_local_user_state();
    const struct Thing *handtng = user_state_invalid(ustate) ? INVALID_THING : thing_get(ustate->hand_thing_idx);
    if (thing_exists(handtng) && (handtng->anim_sprite == anim))
        frame = handtng->current_frame;
    RendererSubmitKeeperHandSprite(cx + scale_ui_value(60 * global_hand_scale), cy + scale_ui_value(40 * global_hand_scale),
        anim, 0, (unsigned char)frame, scale_ui_value(64 * global_hand_scale), RendererGetDrawFlags());
}

TbBool world_keeper_panel_inputs(void)
{
    if (world_migrate_inputs())
        return true;
    if (!world_uses_endless_rules() || !left_button_released)
        return false;
    const struct UserState *ustate = get_local_user_state();
    if ((get_local_view_type() != PVT_DungeonTop) || user_state_invalid(ustate) || (ustate->work_state != PSt_CtrlDungeon) ||
        gameplay_cursor_is_over_gui())
        return false;
    const struct Thing *thing = thing_get(local_state.local_thing_under_hand);
    if ((!thing_exists(thing) || !object_is_clickable_by_player(thing, my_player_number)) &&
        !(power_hand_is_empty(get_my_player()) && kp_container_hovered()))
        return false;
    left_button_released = 0;
    left_button_clicked = 0;
    if (world_keeper_panel_open())
        world_keeper_panel_close();
    else
        world_keeper_panel_show();
    return true;
}

void world_keeper_panel_packet(PlayerNumber p, unsigned long par1, unsigned long par2)
{
    if (!world_uses_endless_rules() || netstate_is_client() || (p < 0) || (p >= PLAYERS_COUNT) || !world_player_is_human(p)) /* mp: server */
        return;
    const int what = (int)((uint32_t)par1 >> 28);
    const MapSubtlCoord stl_x = (MapSubtlCoord)(par1 & 0x0FFFFFFFUL);
    switch (what)
    {
    case KpW_Migrate:
        world_migrate_packet(p, 1, stl_x, (MapSubtlCoord)par2);
        break;
    case KpW_Cancel:
        world_migrate_packet(p, 2, 0, 0);
        break;
    case KpW_Portrait:
        world_record_portrait(p, (ThingModel)par2);
        break;
    case WSoA_Place:
        world_residence_place(p,(uint32_t)par1 & 0x0FFFFFFFu,(uint32_t)par2);
        break;
    case WSoA_Request:
    case WSoA_Accept:
    case WSoA_Refuse:
    case WSoA_Remove:
    case WSoA_Decline:
    case WSoA_Invite:
    case WSoA_Relocate:
    case WSoA_Withdraw:
    case WSoA_AcceptToggle:
        world_social_packet(p, what, (long)par2); /* the Social screen's (world_social.c) */
        break;
    case WTrA_Packet:
        world_trade_packet(p, par1, par2); /* the Trading System's (world_trade.c) */
        break;
    case KpW_OldReset:
        /* Reset Dungeon was taken out (the user, 2026-12-09): an older game's request does nothing */
        SYNCLOG("World: player %d asked for a dungeon reset from the Keeper panel: there is none (taken out)", (int)p);
        break;
    default:
        break;
    }
}

/** KFX_WORLD_PANELTEST=turn (see the file's head); KFX_WORLD_CONTAINERHOVER=turn: the pointer on the Soul Container's
 *  picture (its upper part, where the ground under the pointer is not the Container's) from that turn on. */
void world_keeper_panel_turn(void)
{
    static long esc_at = -2;
    if (esc_at == -2)
    {
        const char *v = getenv("KFX_WORLD_PANELESC");
        esc_at = (v != NULL) ? atol(v) : -1;
    }
    if ((esc_at >= 0) && ((long)game.play_gameturn == esc_at))
    {
        lbKeyOn[KC_ESCAPE] = 1;
        SYNCLOG("World: escape test: ESC pressed (Keeper panel open %d, Library window open %d)", (int)world_keeper_panel_open(),
            (int)world_level_window_open());
    }
    if ((esc_at >= 0) && ((long)game.play_gameturn == esc_at + 2))
        SYNCLOG("World: escape test: after ESC: Keeper panel open %d, Library window open %d, pause menu open %d",
            (int)world_keeper_panel_open(), (int)world_level_window_open(), (int)menu_is_active(GMnu_OPTIONS));
    /* test switch KFX_WORLD_PANELTAB=T: TAB is pressed at turn T (and again at T+40); the log says what it did */
    static long tab_at = -2;
    if (tab_at == -2)
    {
        const char *v = getenv("KFX_WORLD_PANELTAB");
        tab_at = (v != NULL) ? atol(v) : -1;
    }
    if ((tab_at >= 0) && (((long)game.play_gameturn == tab_at) || ((long)game.play_gameturn == tab_at + 40)))
    {
        lbKeyOn[KC_TAB] = 1;
        SYNCLOG("World: TAB test: TAB pressed (view %d, UI shown %d, minimap away %d)", (int)get_local_view_type(),
            (int)local_state.show_gui, (int)world_side_minimap_away());
    }
    if ((tab_at >= 0) && (((long)game.play_gameturn == tab_at + 2) || ((long)game.play_gameturn == tab_at + 42)))
        SYNCLOG("World: TAB test: after TAB: view %d, UI shown %d, minimap away %d", (int)get_local_view_type(),
            (int)local_state.show_gui, (int)world_side_minimap_away());
    static long hand_at = -2;
    if (hand_at == -2)
    {
        const char *v = getenv("KFX_WORLD_CONTAINERHOVER");
        hand_at = (v != NULL) ? atol(v) : -1;
    }
    if ((hand_at >= 0) && ((long)game.play_gameturn >= hand_at) && !netstate_dedicated())
    {
        int x0, y0, x1, y1;
        if (kp_container_on_screen(&x0, &y0, &x1, &y1))
        {
            LbMouseSetPosition((x0 + x1) / 2, y0 + (y1 - y0) / 4);
            if ((long)game.play_gameturn == hand_at)
                SYNCLOG("World: container hover test: the pointer on the Soul Container's picture (%d..%d, %d..%d), open Hand %d", x0, x1, y0, y1,
                    (int)world_hand_hover_local());
        }
    }
    static long at = -2;
    if (at == -2)
    {
        const char *v = getenv("KFX_WORLD_PANELTEST");
        at = (v != NULL) ? atol(v) : -1;
        if (at >= 0)
            SYNCLOG("World: test switch KFX_WORLD_PANELTEST=%ld", at);
    }
    if (world_keeper_panel_open() && (get_local_view_type() != PVT_DungeonTop))
        world_keeper_panel_close();
    world_migrate_local_turn();
    world_social_screen_turn();
    world_trade_ui_turn();
    hh_ui_turn();
    {
        /* KFX_WORLD_CHAMPTEST=T (2026-12-12, screenshots; with the rule test "champion" on the world's machine): at T the
           panel opens on the Champion page, +10 its choice opens, +28 it closes, +90 the panel closes and the view goes to
           the Champion (its crown) */
        static long ch_at = -2;
        static TbBool scroll_test;
        if (ch_at == -2)
        {
            const char *v = getenv("KFX_WORLD_CHAMPTEST");
            ch_at = (v != NULL) ? atol(v) : -1;
            scroll_test = v && strstr(v, ",scroll");
        }
        const long ct = (long)game.play_gameturn;
        if ((ch_at >= 0) && !netstate_dedicated())
        {
            struct GuiButton fake;
            memset(&fake, 0, sizeof(fake));
            if (ct == ch_at)
            {
                world_keeper_panel_show();
                kp_tab = KpT_Champion;
                SYNCLOG("Champion test: the Champion page opens");
            } else if (ct == ch_at + 10)
            {
                kp_ch_choose_click(&fake);
                SYNCLOG("Champion test: the choice %s (%d creatures)", kp_ch_open ? "opens" : "stays shut", kp_ch_n);
            } else if (scroll_test && (ct == ch_at + 15 || ct == ch_at + 25))
            {
                float bar[4], list[4], top, height;
                const struct Camera *cam = get_local_active_camera();
                if (cam && kp_ch_px(bar, list, &top, &height))
                {
                    SYNCLOG("Champion scroll test: first row %d, zoom %d", kp_ch_first, (int)cam->zoom);
                    if (ct == ch_at + 15)
                    {
                        struct TbPoint none = {0, 0};
                        LbMouseSetPositionInitial((int)(list[0]+list[2]) / (2*max(1,pixel_size)),
                            (int)(list[1]+list[3]) / (2*max(1,pixel_size)));
                        mouseControl(MActn_WHEELMOVEDOWN, &none);
                    }
                }
            } else if (ct == ch_at + 28)
                kp_ch_open = false;
            else if (ct == ch_at + 40)
            {
                world_keeper_panel_close();
                const struct Thing *champ = thing_get(game.world_ch_thing[my_player_number]);
                if ((game.world_ch_thing[my_player_number] != 0) && thing_exists(champ))
                    world_local_camera_to(champ->mappos.x.val, champ->mappos.y.val);
                SYNCLOG("Champion test: the view on the Champion (index %d)", (int)game.world_ch_thing[my_player_number]);
            } else if ((ct > ch_at + 40) && (ct < ch_at + 70))
                LbMouseSetPosition(MyScreenWidth - 8, MyScreenHeight / 2); /* (the Hand away from it: the crown seen) */
            else if (ct == ch_at + 70)
            {
                world_keeper_panel_show();
                kp_tab = KpT_Champion;
            } else if (ct == ch_at + 90)
                world_keeper_panel_close();
            if ((ct > ch_at) && (ct <= ch_at + 90) && ((ct - ch_at) % 15 == 0))
                SYNCLOG("Champion test: the page: Champion %d (%s), level %d +%d, fallen until %lu, felled %lu, wait %ld s",
                    (int)game.world_ch_thing[my_player_number], game.world_ch_name[my_player_number],
                    (int)game.world_ch_level[my_player_number], (int)game.world_ch_bonus[my_player_number],
                    (unsigned long)game.world_ch_out_until[my_player_number], (unsigned long)game.world_ch_felled[my_player_number],
                    world_champion_wait_seconds(my_player_number));
        }
    }
    if ((at < 0) || netstate_dedicated())
        return;
    const long t = (long)game.play_gameturn;
    if (t == at)
        world_keeper_panel_show();
    else if (t == at + 60)
        kp_picking = true;
    else if (t == at + 100)
    {
        kp_find_kinds();
        SYNCLOG("World: panel test: %d kinds to choose from", kp_kinds_n);
        if (kp_kinds_n > 0)
        {
            struct GuiButton fake;
            memset(&fake, 0, sizeof(fake));
            fake.content.lval = 0;
            kp_pick_click(&fake);
        }
    } else if (t == at + 160)
        kp_tab = KpT_Upgrades;
    else if (t == at + 200)
    {
        kp_tab = KpT_Profile;
        const struct WorldPlayerStats *st = world_player_stats(my_player_number);
        SYNCLOG("World: panel test: level %d, %lu XP, rank %d, played %lu turns, %lu keepers, %lu lost, %lu heroes, "
            "%lu creatures, %lu slabs, portrait %d", world_player_level(my_player_number), (unsigned long)world_player_xp(my_player_number),
            kp_rank(my_player_number), (unsigned long)st->play_turns, (unsigned long)st->hearts, (unsigned long)st->hearts_lost,
            (unsigned long)st->heroes_killed, (unsigned long)st->creatures_killed, (unsigned long)st->dug_farthest, (int)st->portrait);
    } else if (t == at + 240)
    {
        /* Migrate Dungeon pressed: the panel closes and the Hand is the Soul Container with its 5x5 highlight */
        struct GuiButton fake;
        memset(&fake, 0, sizeof(fake));
        kp_migrate_click(&fake);
        /* (the pointer over the view, for the screenshot; with KFX_WORLD_MIGRATEPREP the camera is on its 5x5, 14 slabs
           east of the Heart, so that the press at +280 sets the Soul Container down there) */
        const struct Thing *heart = get_player_soul_container(my_player_number);
        if ((getenv("KFX_WORLD_MIGRATEPREP") != NULL) && thing_exists(heart))
            world_local_camera_to(heart->mappos.x.val + 14 * COORD_PER_SLB, heart->mappos.y.val);
        LbMouseSetPosition(local_state.engine_window_x + local_state.engine_window_width / 2,
            local_state.engine_window_y + local_state.engine_window_height / 2);
        SYNCLOG("World: panel test: Migrate Dungeon pressed, placing %d, panel open %d", (int)world_migrate_armed(),
            (int)world_keeper_panel_open());
    } else if (t == at + 320)
    {
        /* a trap chosen to place, the pointer over the view: its cursor box is a slab's (it once reached up to the
           map's edge on an endless map) */
        world_migrate_disarm();
        set_players_packet_action(get_my_player(), PckA_SetPlyrState, PSt_PlaceTrap, 1, 0, 0);
        LbMouseSetPosition(local_state.engine_window_x + local_state.engine_window_width / 2,
            local_state.engine_window_y + local_state.engine_window_height / 2);
        SYNCLOG("World: panel test: a trap chosen to place");
    } else if ((t == at + 280) || (t == at + 281))
    {
        /* a real mouse's press and release while placing (lbDisplay is what the game reads the mouse from) */
        lbDisplay.MLeftButton = (t == at + 280);
        if (t == at + 280)
            lbDisplay.LeftButton = 1;
        SYNCLOG("World: panel test: left button %s while placing", (t == at + 280) ? "down" : "up");
    }
}
