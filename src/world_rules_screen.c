/******************************************************************************/
// Endless Keeper - Create World's Game Rules screen
/******************************************************************************/
/** @file world_rules_screen.c
 *     The Game Rules screen of the main menu's Create World (2026-12-10).
 * @par Purpose:
 *     The user, 2026-12-10: "When clicking on "Game Rules" in the "Create New World" screen, a new screen opens up. 3
 *     tabbed screens: General, World, Creatures. General will be the one opened." General has Gold gains, Player EXP
 *     and the "Rooms, Spells, Doors & Traps" button, which opens another page with tabs Rooms, Spells, Doors, Traps at
 *     the top: every room, spell, door and trap with its Availability (a switch) and its Options (a drop-down:
 *     Endless default, Unlocked, Researched); the ones Endless Keeper bans are listed too, switched off. World has
 *     the day, raids, Sieges, Wild Packs, World Bosses, seasons, walls and Alarm Bells; Creatures has Hunger,
 *     Creatures EXP and the Risen limit (a switch and a number for Vampires, Skeletons, Ghosts). Sliders: left of
 *     Default less, right of it more. "Each page should also have a 'Reset' button." "Changes by the Player should be
 *     saved. Canceling the "Create New World" screen resets everything".
 *
 *     It edits Create World's draft (world_game_rules.c), kept while the player goes between the pages and Create
 *     World; front_main.c resets it when Create World opens and on Cancel. A Molten window like the Options'
 *     (world_game_menu.c), hit-tested by itself; it takes the frontend's input while it is open (frontend.cpp).
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_text.h"
#include "world_rules_screen.h"
#include "ui_edit.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bflib_basics.h"
#include "bflib_datetm.h"
#include "bflib_guibtns.h"
#include "bflib_keybrd.h"
#include "bflib_mouse.h"
#include "bflib_sprfnt.h"
#include "bflib_video.h"
#include "config_keeperfx.h"
#include "front_main.h"
#include "front_classic.h"
#include "bflib_vidraw.h"
#include "custom_sprites.h"
#include "sprites.h"
#include "kfx/renderer/RendererManager.h"
#include "frontend.h"
#include "keeperfx.hpp"
#include "kjm_input.h"
#include "scrcapt.h"
#include "ui_molten.h"
#include "ui_paint.h"
#include "ui_safe_area.h"
#include "vidmode.h"
#include "world_game_rules.h"
#include "world_gen.h"
#include "vidfade.h"
#include <SDL3/SDL.h>
#include "post_inc.h"

/******************************************************************************/

struct WrsR { float x0, y0, x1, y1; };

enum WrsHitKind { WH_None = 0, WH_Row, WH_Tab, WH_Left, WH_Right, WH_Value, WH_Switch, WH_Track, WH_Link, WH_Box, WH_Drop,
    WH_DropItem, WH_Bar, WH_Reset, WH_Done, WH_Meter, WH_Action };
enum WrsRowKind { WR_Rule = 0, WR_Link, WR_Head, WR_Risen, WR_Item, WR_Number, WR_Custom };
enum WrsPage { WrsP_Rules = 0, WrsP_Items, WrsP_Custom, WrsP_Types, WrsP_Map };

struct WrsHit {
    struct WrsR r;
    unsigned char kind;
    short row;  /* the row (-1: none) */
    short arg;
};
struct WrsRow {
    unsigned char kind;
    short id;   /* the rule, the Risen kind or the item */
    float h;
};

#define WRS_ROWS 64
#define WRS_HITS 320
#define WRS_HOWS 3
#define WRS_TYPE_NUM 100   /* ws.typing: a number rule's box (2026-12-16: the creature cap, its portals'), this + which */

static const char *const wrs_rules_tabs[3] = {"General", "World", "Creatures"};
static const char *const wrs_item_tabs[WgrI_Count] = {"Rooms", "Spells", "Doors", "Traps", "Creatures"};
static const char *const wrs_hows[WRS_HOWS] = {"Endless default", "Unlocked", "Researched"};
static const char *const wrs_risen_names[WGR_RISEN] = {"Vampires", "Skeletons", "Ghosts"};

static struct {
    TbBool open;
    int page;
    int tab[5];
    int first[5][WgrI_Count];
    float u;
    struct WrsR safe, win, tabs, cols, list, bar, reset, done;
    struct WrsR tab_r[5];
    int ntabs;
    struct WrsRow rows[WRS_ROWS];
    struct WrsR row_r[WRS_ROWS];
    int nrows, shown, max_first;
    struct WrsHit hit[WRS_HITS];
    int nhit;
    struct WrsHit press;
    TbBool was_down;
    int drag_row;           /* a slider being dragged (its row), -1 */
    TbBool bar_drag;
    float grab_y;
    int grab_first;
    int drop_row;           /* the item row whose Options list is open, -1 */
    struct WrsR drop_r, drop_e[WRS_HOWS];
    int typing;             /* the Risen kind whose number is being typed, WRS_TYPE_NUM + a number rule's, -1 */
    char typed[32];
    int tip_kind, tip_id;   /* 0 none, 1 a row, 2 a tab, 3 Reset, 4 Done */
    unsigned long tip_since;
    struct WrsR tip_r;
    int forced_tip_row;     /* test hook */
} ws;

static struct UmHost wrs_host, wrs_tip_host;
static char wrs_shot_name[64];

/******************************************************************************/
/* The draft */

static struct WorldGameRules *dr(void)
{
    return world_game_rules_draft();
}

struct WrsCtl;
#include "world_custom.inc"

static int rule_get(int r)
{
    return world_game_rules_choice_of(dr(), r);
}

static void rule_set(int r, int c)
{
    const int was = rule_get(r);
    world_game_rules_set_choice(dr(), r, c);
    if (rule_get(r) != was)
        SYNCLOG("Game Rules: %s: %s", world_game_rules_info(r)->label, world_game_rules_info(r)->ch[rule_get(r)]);
}

/* The creature list shares the item controls but has its own link and no tab strip. */
static TbBool wrs_creatures(void)
{
    return ws.page == WrsP_Items && ws.tab[1] == WgrI_Creature;
}

static const char *wrs_panel_title(int kind)
{
    return (kind == WgrI_Creature) ? "Creatures availability" : "Rooms, Spells, Doors & Traps";
}

static int wrs_how_count(void)
{
    return is_custom() || wrs_creatures() ? 2 : WRS_HOWS;
}

static const char *wrs_how_label(int how)
{
    if (is_custom()) return gem_choices[how];
    return (wrs_creatures() && how == WgrH_Endless) ? "Endless Default" : wrs_hows[how];
}

static TbBool item_on(int k)
{
    return world_game_rules_item_on_in(dr(), k);
}

static void item_set_on(int k, TbBool on)
{
    const struct WgrItemInfo *it = world_game_rules_item_for(dr(), k);
    if (it == NULL)
        return;
    const TbBool endless_on = !it->banned;
    const int avail = (on == endless_on) ? WgrA_Endless : (on ? WgrA_On : WgrA_Off);
    dr()->item[k] = (uint8_t)((dr()->item[k] & ~3u) | (unsigned)avail);
    SYNCLOG("Game Rules: %s %s", it->label, on ? "available" : "not available");
}

static int item_how(int k)
{
    return world_game_rules_item_how_in(dr(), k);
}

static void item_set_how(int k, int how)
{
    if ((k < 0) || (k >= world_game_rules_item_count()) || (how < 0) || (how >= wrs_how_count()))
        return;
    dr()->item[k] = (uint8_t)((dr()->item[k] & 3u) | ((unsigned)how << 2));
    SYNCLOG("Game Rules: %s: %s", world_game_rules_item_for(dr(), k)->label, wrs_how_label(how));
}

static TbBool risen_limited(int kind)
{
    return dr()->risen_free[kind] == 0;
}

/** The number in the box (also while the limit is switched off: what it comes back to). */
static int risen_number(int kind)
{
    const int cap = WGR_RISEN_DEFAULT + (int)dr()->risen_cap[kind];
    return (cap < 0) ? 0 : (cap > WGR_RISEN_MAX) ? WGR_RISEN_MAX : cap;
}

static void risen_set_number(int kind, int n)
{
    n = (n < 0) ? 0 : (n > WGR_RISEN_MAX) ? WGR_RISEN_MAX : n;
    dr()->risen_cap[kind] = (int8_t)(n - WGR_RISEN_DEFAULT);
    SYNCLOG("Game Rules: %s limit %d", wrs_risen_names[kind], n);
}

/** What ws.typing is while the row's box is being typed in (-1: the row has none). */
static int wrs_row_typing(const struct WrsRow *row)
{
    if (row->kind==WR_Custom) return CUSTOM_EDIT+row->id;
    return (row->kind == WR_Risen) ? row->id : (row->kind == WR_Number) ? WRS_TYPE_NUM + row->id : -1;
}

static void wrs_reset_tab(void)
{
    if (is_custom()) {
        custom.last_action=0;
        custom.change++;
        const int t=ws.tab[WrsP_Custom];
        if (ws.page!=WrsP_Custom) custom_preset(draft_options(),0);
        else for (int i=custom_begin[t]; i<(t==4 ? WoCount : custom_begin[t+1]); i++)
            draft_options()->delta[i]=0;
        custom_map_close();
        return;
    }
    struct WorldGameRules *r = dr();
    if (ws.page == WrsP_Rules)
    {
        for (int i = 0; i < WgrR_Count; i++)
            if (world_game_rules_info(i)->tab == ws.tab[0])
                r->v[i] = 0;
        if (ws.tab[0] == WgrT_Creatures)
        {
            memset(r->risen_free, 0, sizeof(r->risen_free));
            memset(r->risen_cap, 0, sizeof(r->risen_cap));
            memset(r->number, 0, sizeof(r->number));
        }
        SYNCLOG("Game Rules: the %s tab reset", wrs_rules_tabs[ws.tab[0]]);
    } else
    {
        for (int k = 0; k < world_game_rules_item_count(); k++)
            if (world_game_rules_item_for(dr(), k) && world_game_rules_item_for(dr(), k)->kind == ws.tab[1])
                r->item[k] = 0;
        SYNCLOG("Game Rules: the %s tab reset", wrs_item_tabs[ws.tab[1]]);
    }
}

/******************************************************************************/
/* The layout */

static TbBool wrs_in(const struct WrsR *r, float x, float y)
{
    return (x >= r->x0) && (x < r->x1) && (y >= r->y0) && (y < r->y1);
}

static struct WrsR wrs_rect(float x0, float y0, float x1, float y1)
{
    struct WrsR r = {x0, y0, x1, y1};
    return r;
}

static void wrs_hit_add(struct WrsR r, int kind, int row, int arg)
{
    if (ws.nhit >= WRS_HITS)
        return;
    struct WrsHit *h = &ws.hit[ws.nhit++];
    h->r = r;
    h->kind = (unsigned char)kind;
    h->row = (short)row;
    h->arg = (short)arg;
}

static const struct WrsHit *wrs_hit_at(float x, float y)
{
    for (int i = ws.nhit - 1; i >= 0; i--)
        if (wrs_in(&ws.hit[i].r, x, y))
            return &ws.hit[i];
    return NULL;
}

static int *wrs_first(void)
{
    return &ws.first[ws.page][ws.tab[ws.page]];
}

static void wrs_rows_build(void)
{
    const float u = ws.u;
    ws.nrows = 0;
#define WRS_ROW(k, i, hh) do { if (ws.nrows < WRS_ROWS) { ws.rows[ws.nrows].kind = (unsigned char)(k); \
    ws.rows[ws.nrows].id = (short)(i); ws.rows[ws.nrows].h = (hh) * u; ws.nrows++; } } while (0)
    if (ws.page==WrsP_Custom) {
        const int t=ws.tab[ws.page];
        for (int i=custom_begin[t];i<custom_begin[t+1];i++)
            if (i!=WoFirst && i!=WoLast) WRS_ROW(WR_Custom,i,54);
        if (t==4) {
            WRS_ROW(WR_Custom,CaCircles,54);
            if (custom.expanded) {
                for (int i=WoCircle;i<WoCount;i++) WRS_ROW(WR_Custom,i,54);
                WRS_ROW(WR_Custom,CaEndless,54);
            }
        }
    } else if (ws.page==WrsP_Types) {
        if (ws.tab[ws.page]==PresetsTab) custom_presets_layout();
        else for (int i=0;i<10;i++) WRS_ROW(WR_Custom,CaTypes+i,51);
    } else if (ws.page==WrsP_Map) {
        custom_map_layout();
    } else if (ws.page == WrsP_Rules)
    {
        const int tab = ws.tab[0];
        for (int i = 0; i < WgrR_Count; i++)
            if (world_game_rules_info(i)->tab == tab)
                WRS_ROW(WR_Rule, i, 56.0f);
        if (tab == WgrT_General)
            WRS_ROW(WR_Link, WgrI_Room, 66.0f);
        if (tab == WgrT_Creatures)
        {
            for (int k = 0; k < WGR_NUMBERS; k++)
                WRS_ROW(WR_Number, k, 52.0f);
            WRS_ROW(WR_Link, WgrI_Creature, 66.0f);
            WRS_ROW(WR_Head, 0, 50.0f);
            for (int k = 0; k < WGR_RISEN; k++)
                WRS_ROW(WR_Risen, k, 52.0f);
        }
    } else
    {
        for (int k = 0; k < world_game_rules_item_count(); k++)
            if (world_game_rules_item_for(dr(), k) && world_game_rules_item_for(dr(), k)->kind == ws.tab[1])
                WRS_ROW(WR_Item, k, 50.0f);
    }
#undef WRS_ROW
}

/** A row's controls. */
struct WrsCtl {
    struct WrsR c, left, right, mid, track, value, sw, box, drop;
};

static void wrs_ctl(const struct WrsRow *row, struct WrsR R, struct WrsCtl *k)
{
    const float u = ws.u, rw = R.x1 - R.x0;
    memset(k, 0, sizeof(*k));
    const float cw = fminf(fmaxf(rw * 0.5f, 240.0f * u), 390.0f * u);
    k->c = wrs_rect(R.x1 - 10.0f * u - cw, R.y0 + 8.0f * u, R.x1 - 10.0f * u, R.y1 - 8.0f * u);
    const float ch = k->c.y1 - k->c.y0, cy = (k->c.y0 + k->c.y1) * 0.5f;
    const float aw = fminf(38.0f * u, ch * 1.1f);
    k->left = wrs_rect(k->c.x0, k->c.y0, k->c.x0 + aw, k->c.y1);
    k->right = wrs_rect(k->c.x1 - aw, k->c.y0, k->c.x1, k->c.y1);
    k->mid = wrs_rect(k->left.x1, k->c.y0, k->right.x0, k->c.y1);
    k->value = wrs_rect(k->c.x1 - 92.0f * u, k->c.y0, k->c.x1, k->c.y1);
    k->track = wrs_rect(k->c.x0 + 12.0f * u, k->c.y0, k->value.x0 - 18.0f * u, k->c.y1);
    const float sh = fminf(28.0f * u, ch), sw = sh * 2.0f;
    if (row->kind==WR_Custom) {
        custom_controls(row->id,R,k);
        return;
    }
    if (row->kind == WR_Item)
    {
        /* two columns: Availability (a switch), Options (a drop-down) */
        const float dw = fminf(230.0f * u, rw * 0.36f);
        k->drop = wrs_rect(R.x1 - 10.0f * u - dw, R.y0 + 8.0f * u, R.x1 - 10.0f * u, R.y1 - 8.0f * u);
        const float scx = k->drop.x0 - 24.0f * u - 60.0f * u;
        k->sw = wrs_rect(scx - sw * 0.5f, cy - sh * 0.5f, scx + sw * 0.5f, cy + sh * 0.5f);
    } else if (row->kind == WR_Number)
        k->box = wrs_rect(k->c.x1 - 90.0f * u, k->c.y0, k->c.x1, k->c.y1);
    else if (row->kind == WR_Risen)
    {
        k->box = wrs_rect(k->c.x1 - 90.0f * u, k->c.y0, k->c.x1, k->c.y1);
        k->sw = wrs_rect(k->box.x0 - 22.0f * u - sw, cy - sh * 0.5f, k->box.x0 - 22.0f * u, cy + sh * 0.5f);
    } else
        k->sw = wrs_rect(k->c.x1 - sw, cy - sh * 0.5f, k->c.x1, cy + sh * 0.5f);
}

static void wrs_layout(void)
{
    ws.safe = wrs_rect((float)ui_safe_left, (float)ui_safe_top, (float)ui_safe_right_edge(), (float)ui_safe_bottom_edge());
    if (ws.safe.x1 <= ws.safe.x0 + 64.0f) { ws.safe.x0 = 0.0f; ws.safe.x1 = (float)MyScreenWidth; }
    if (ws.safe.y1 <= ws.safe.y0 + 64.0f) { ws.safe.y0 = 0.0f; ws.safe.y1 = (float)MyScreenHeight; }
    const float SW = ws.safe.x1 - ws.safe.x0, SH = ws.safe.y1 - ws.safe.y0;
    const float scale = (ui_scale_percent > 0) ? (float)ui_scale_percent / 100.0f : 1.0f;
    /* The Classic sprite font needs more height than a TrueType em. Keep the
       tabs and footer stable as the player switches between lists. */
    const TbBool classic = !front_main_modern();
    const float base = fminf(SW / 1920.0f, SH / 1080.0f) * scale;
    float u = classic ? fmaxf(0.58f, base * 1.4f) : fmaxf(0.5f, base*(is_custom() ? 1.32f : 1));
    u = fminf(u, fmaxf(0.5f, SH / 640.0f)); /* (room for the title, the tabs, a few rows and the foot) */
    u = fminf(u, fmaxf(0.5f, SW / 560.0f));
    ws.u = u;
    ws.nhit = 0;
    const float margin = 24.0f * u, pad = 22.0f * u, title = 70.0f * u, foot = 82.0f * u;
    ws.ntabs = ws.page==WrsP_Types ? TypeTabCount : ws.page==WrsP_Custom ? 5 :
        ws.page==WrsP_Map || wrs_creatures() ? 0 : ws.page==WrsP_Rules ? 3 : 4;
    const float tabs_h = ws.ntabs ? 42.0f * u : 0.0f;
    const float w = fminf((is_custom() ? 930.0f : 800.0f) * u, SW - 2.0f * margin);
    const float max_h = ((ws.page != WrsP_Rules) ? 1000.0f : (ws.tab[0] == WgrT_Creatures) ? 786.0f : 746.0f) * u;
    const float desired = ws.page==WrsP_Types ? 790*u : ws.page==WrsP_Custom ? 850*u : max_h;
    const float inset = (classic || is_custom()) ? fmaxf(margin, (SH - desired) * 0.5f) : margin;
    ws.win = wrs_rect(floorf(ws.safe.x0 + (SW - w) * 0.5f), floorf(ws.safe.y0 + inset), 0.0f, floorf(ws.safe.y1 - inset));
    ws.win.x1 = ws.win.x0 + floorf(w);
    /* the tabs, at the top */
    const float tw = fminf(180.0f * u, (w - 2.0f * pad - (float)(ws.ntabs - 1) * 8.0f * u) / (float)max(1, ws.ntabs));
    const float tx0 = ws.win.x0 + (w - ((float)ws.ntabs * tw + (float)(ws.ntabs - 1) * 8.0f * u)) * 0.5f;
    ws.tabs = wrs_rect(ws.win.x0 + pad, ws.win.y0 + title + 6.0f * u, ws.win.x1 - pad, ws.win.y0 + title + 6.0f * u + tabs_h);
    for (int t = 0; t < ws.ntabs; t++)
    {
        ws.tab_r[t] = wrs_rect(floorf(tx0 + (float)t * (tw + 8.0f * u)), ws.tabs.y0, floorf(tx0 + (float)t * (tw + 8.0f * u) + tw),
            ws.tabs.y1);
        wrs_hit_add(ws.tab_r[t], WH_Tab, -1, t);
    }
    float ly0 = ws.tabs.y1 + 12.0f * u;
    if (ws.page == WrsP_Items)
    {
        ws.cols = wrs_rect(ws.win.x0 + pad, ly0, ws.win.x1 - pad - 16.0f * u, ly0 + 30.0f * u);
        ly0 = ws.cols.y1 + 4.0f * u;
    }
    ws.list = wrs_rect(ws.win.x0 + pad, ly0, ws.win.x1 - pad - 16.0f * u, ws.win.y1 - foot - 60*u);
    ws.bar = wrs_rect(ws.list.x1 + 6.0f * u, ws.list.y0, ws.list.x1 + 14.0f * u, ws.list.y1);
    const float bw = fminf(170.0f * u, (ws.win.x1 - ws.win.x0) * (is_custom() ? .18f : .3f));
    ws.reset = wrs_rect(ws.win.x0 + pad, ws.win.y1 - foot + 18.0f * u, ws.win.x0 + pad + bw, ws.win.y1 - 20.0f * u);
    ws.done = wrs_rect(ws.win.x1 - pad - bw, ws.reset.y0, ws.win.x1 - pad, ws.reset.y1);
    wrs_hit_add(ws.reset, WH_Reset, -1, 0);
    wrs_hit_add(ws.done, WH_Done, -1, 0);
    custom_footer();
    wrs_rows_build();
    const float lh = ws.list.y1 - ws.list.y0;
    float acc = 0.0f;
    ws.max_first = ws.nrows;
    while (ws.max_first > 0)
    {
        acc += ws.rows[ws.max_first - 1].h;
        if (acc > lh)
            break;
        ws.max_first--;
    }
    int *first = wrs_first();
    *first = max(0, min(*first, ws.max_first));
    if (ws.max_first > 0)
        wrs_hit_add(wrs_rect(ws.bar.x0 - 6.0f * u, ws.bar.y0, ws.bar.x1 + 6.0f * u, ws.bar.y1), WH_Bar, -1, 0);
    ws.shown = 0;
    float y = ws.list.y0;
    for (int r = *first; r < ws.nrows; r++)
    {
        const struct WrsRow *row = &ws.rows[r];
        if (y + row->h > ws.list.y1 + 0.5f)
            break;
        const struct WrsR R = wrs_rect(ws.list.x0, y, ws.list.x1, y + row->h);
        ws.row_r[r] = R;
        ws.shown++;
        y += row->h;
        wrs_hit_add(R, WH_Row, r, 0);
        struct WrsCtl k;
        wrs_ctl(row, R, &k);
        switch (row->kind)
        {
        case WR_Custom: custom_hit_row(r,R,&k); break;
        case WR_Rule:
        {
            const struct WgrRuleInfo *in = world_game_rules_info(row->id);
            if (in->kind == WgrK_Toggle)
                wrs_hit_add(k.c, WH_Value, r, 0);
            else if (in->kind == WgrK_Choice)
            {
                wrs_hit_add(k.mid, WH_Value, r, 0);
                wrs_hit_add(k.left, WH_Left, r, 0);
                wrs_hit_add(k.right, WH_Right, r, 0);
            } else
                wrs_hit_add(wrs_rect(k.track.x0 - 12.0f * u, k.c.y0, k.track.x1 + 12.0f * u, k.c.y1), WH_Track, r, 0);
            break;
        }
        case WR_Link:
            wrs_hit_add(wrs_rect(R.x0 + 4.0f * u, R.y0 + 10.0f * u, R.x1 - 4.0f * u, R.y1 - 10.0f * u), WH_Link, r, 0);
            break;
        case WR_Number:
            wrs_hit_add(k.box, WH_Box, r, 0);
            break;
        case WR_Risen:
            wrs_hit_add(wrs_rect(k.sw.x0 - 6.0f * u, k.c.y0, k.sw.x1 + 6.0f * u, k.c.y1), WH_Switch, r, 0);
            if (risen_limited(row->id))
                wrs_hit_add(k.box, WH_Box, r, 0);
            break;
        case WR_Item:
            wrs_hit_add(wrs_rect(k.sw.x0 - 6.0f * u, k.drop.y0, k.sw.x1 + 6.0f * u, k.drop.y1), WH_Switch, r, 0);
            if (item_on(row->id))
                wrs_hit_add(k.drop, WH_Drop, r, 0);
            break;
        default:
            break;
        }
    }
    /* an open Options list: over everything (its entries found first) */
    if ((ws.drop_row >= ws.nrows) || ((ws.drop_row >= 0) && ((ws.drop_row < *first) || (ws.drop_row >= *first + ws.shown))))
        ws.drop_row = -1;
    if (ws.drop_row >= 0)
    {
        struct WrsCtl k;
        wrs_ctl(&ws.rows[ws.drop_row], ws.row_r[ws.drop_row], &k);
        const float eh = 38.0f * u, lh2 = eh * (float)wrs_how_count() + 8.0f * u;
        float y0 = k.drop.y1 + 4.0f * u;
        if (y0 + lh2 > ws.list.y1)
            y0 = k.drop.y0 - 4.0f * u - lh2;
        ws.drop_r = wrs_rect(k.drop.x0, y0, k.drop.x1, y0 + lh2);
        for (int e = 0; e < wrs_how_count(); e++)
        {
            ws.drop_e[e] = wrs_rect(k.drop.x0 + 4.0f * u, y0 + 4.0f * u + (float)e * eh, k.drop.x1 - 4.0f * u,
                y0 + 4.0f * u + (float)(e + 1) * eh);
            wrs_hit_add(ws.drop_e[e], WH_DropItem, ws.drop_row, e);
        }
    }
}

/******************************************************************************/
/* Painting */

static int wrs_state(int kind, int row, int arg, int mx, int my)
{
    const struct WrsHit *h = wrs_hit_at((float)mx, (float)my);
    if ((ws.drop_row >= 0) && (kind != WH_DropItem) && (kind != WH_Drop))
        return UmS_Normal; /* (an open list: only it is lit) */
    if ((h == NULL) || (h->kind != kind) || (h->row != row) || (h->arg != arg))
        return UmS_Normal;
    if ((lbDisplay.MLeftButton != 0) && (ws.press.kind == kind) && (ws.press.row == row) && (ws.press.arg == arg))
        return UmS_Down;
    return UmS_Hot;
}

static void wrs_arrow(struct UiCanvas *c, const struct WrsR *r, int dir, int state, TbBool flat)
{
    const TbBool lit = (state == UmS_Hot) || (state == UmS_Down);
    const UiColour col = lit ? UM_GOLD_HI : UM_GOLD;
    const float cx = (r->x0 + r->x1) * 0.5f, cy = (r->y0 + r->y1) * 0.5f;
    const float hw = (r->x1 - r->x0) * 0.16f, hh = (r->y1 - r->y0) * 0.24f;
    if (!flat && lit)
        ui_fill_rrect(c, r->x0, r->y0, r->x1, r->y1, (r->x1 - r->x0) * 0.5f, UIC(255, 226, 196, 26), UIC(255, 226, 196, 10), false);
    const float pts[6] = {cx - (float)dir * hw, cy - hh, cx - (float)dir * hw, cy + hh, cx + (float)dir * hw, cy};
    const int counts[1] = {3};
    ui_fill_path(c, pts, counts, 1, col);
}

/** A small arrow pointing down (a drop-down's). */
static void wrs_down_arrow(struct UiCanvas *c, float cx, float cy, float s, UiColour col)
{
    const float pts[6] = {cx - s, cy - s * 0.5f, cx + s, cy - s * 0.5f, cx, cy + s * 0.6f};
    const int counts[1] = {3};
    ui_fill_path(c, pts, counts, 1, col);
}

static void wrs_switch(struct UiCanvas *c, const struct UmStyle *st, const struct WrsR *r, TbBool on, TbBool hot)
{
    const float u = st->u, h = r->y1 - r->y0, rad = h * 0.5f, f = on ? 1.0f : 0.0f;
    if (st->flat)
    {
        const UiColour g = on ? UIC(150, 104, 40, 255) : UIC(40, 30, 24, 255);
        ui_fill_rrect(c, r->x0, r->y0, r->x1, r->y1, 0.0f, g, g, false);
        ui_stroke_rrect(c, r->x0, r->y0, r->x1, r->y1, 0.0f, 1.0f, UIC(120, 92, 52, 255));
        const float kx = r->x0 + 2.0f + f * (r->x1 - r->x0 - h);
        ui_fill_rrect(c, kx, r->y0 + 2.0f, kx + h - 4.0f, r->y1 - 2.0f, 0.0f, UIC(230, 214, 186, 255), UIC(230, 214, 186, 255), false);
        return;
    }
    if (hot)
        ui_glow_rrect(c, r->x0, r->y0, r->x1, r->y1, rad, 7.0f * u, UIC(255, 190, 110, 70));
    um_well(c, st, r->x0, r->y0, r->x1, r->y1, rad);
    if (on)
        ui_fill_rrect(c, r->x0 + 1.0f, r->y0 + 1.0f, r->x1 - 1.0f, r->y1 - 1.0f, rad - 1.0f, UIC(246, 188, 96, 255),
            UIC(190, 112, 42, 255), false);
    ui_stroke_rrect(c, r->x0, r->y0, r->x1, r->y1, rad, fmaxf(1.0f, 1.0f * u), on ? UIC(255, 224, 160, 150) : UIC(255, 214, 150, 60));
    const float kr = rad - 3.0f * u, kx = r->x0 + rad + f * (r->x1 - r->x0 - h), ky = (r->y0 + r->y1) * 0.5f;
    ui_shadow_rrect(c, kx - kr, ky - kr, kx + kr, ky + kr, kr, 3.0f * u, 1.0f * u, UIC(0, 0, 0, 120));
    ui_fill_rrect(c, kx - kr, ky - kr, kx + kr, ky + kr, kr, UIC(255, 244, 224, 255), UIC(210, 186, 150, 255), false);
}

static void wrs_slider(struct UiCanvas *c, const struct UmStyle *st, const struct WrsCtl *k, int nch, int def, int v, int s)
{
    const float u = st->u, cy = (k->c.y0 + k->c.y1) * 0.5f, th = 8.0f * u;
    const float tx0 = k->track.x0, tx1 = k->track.x1;
    const float step = (nch > 1) ? (tx1 - tx0) / (float)(nch - 1) : 0.0f;
    const float fx = tx0 + step * (float)v, dx = tx0 + step * (float)def;
    if (st->flat)
    {
        ui_fill_rrect(c, tx0, cy - th * 0.5f, tx1, cy + th * 0.5f, 0.0f, UIC(40, 30, 24, 255), UIC(40, 30, 24, 255), false);
        ui_fill_rrect(c, fminf(fx, dx), cy - th * 0.5f, fmaxf(fx, dx), cy + th * 0.5f, 0.0f, UIC(150, 104, 40, 255),
            UIC(150, 104, 40, 255), false);
    } else
    {
        um_well(c, st, tx0, cy - th * 0.5f, tx1, cy + th * 0.5f, th * 0.5f);
        if (fabsf(fx - dx) > 1.0f) /* (lit from Default to the choice: less to the left, more to the right) */
            ui_fill_rrect(c, fminf(fx, dx), cy - th * 0.5f + 1.0f, fmaxf(fx, dx), cy + th * 0.5f - 1.0f, th * 0.5f - 1.0f,
                UM_GOLD_HI, UIC(196, 120, 46, 255), false);
    }
    for (int i = 0; i < nch; i++)
    {
        if (nch>20 && i!=def) continue;
        /* the steps: Default's taller */
        const float x = tx0 + step * (float)i, hh = (i == def) ? 9.0f * u : 5.0f * u;
        const UiColour col = (i == def) ? UM_GOLD : UIC(150, 120, 80, 200);
        ui_fill_rrect(c, x - fmaxf(1.0f, 1.0f * u), cy + th * 0.5f + 3.0f * u, x + fmaxf(1.0f, 1.0f * u),
            cy + th * 0.5f + 3.0f * u + hh, 0.0f, col, col, false);
    }
    const float kr = 10.0f * u;
    if (st->flat)
        ui_fill_rrect(c, fx - 4.0f * u, cy - kr, fx + 4.0f * u, cy + kr, 0.0f, UIC(230, 214, 186, 255), UIC(230, 214, 186, 255), false);
    else
    {
        if (s != UmS_Normal)
            ui_glow_rrect(c, fx - kr, cy - kr, fx + kr, cy + kr, kr, 8.0f * u, UIC(255, 190, 110, 90));
        ui_shadow_rrect(c, fx - kr, cy - kr, fx + kr, cy + kr, kr, 3.0f * u, 1.5f * u, UIC(0, 0, 0, 130));
        ui_fill_rrect(c, fx - kr, cy - kr, fx + kr, cy + kr, kr, UIC(255, 244, 224, 255), UIC(206, 180, 140, 255), false);
    }
}

#include "world_custom_draw.inc"

static void wrs_label(struct UiCanvas *c, const struct UmStyle *st, struct WrsR R, float x1, const char *text, UiColour col)
{
    const float u = st->u, lx = R.x0 + 14.0f * u, lw = fmaxf(10.0f, x1 - lx - 10.0f * u);
    ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, 19.0f * u, 0.0f, lw, text), lx, R.y0, lw, R.y1 - R.y0, 0, col, 0.0f,
        !st->flat, text);
}

static void wrs_paint_row(struct UiCanvas *c, const struct UmStyle *st, int r, float ox, float oy, int mx, int my)
{
    const struct WrsRow *row = &ws.rows[r];
    const float u = st->u;
    const TbBool flat = st->flat;
    struct WrsR R = ws.row_r[r];
    struct WrsCtl k;
    wrs_ctl(row, R, &k);
    /* to the canvas */
#define WRS_OFF(q) do { (q).x0 -= ox; (q).x1 -= ox; (q).y0 -= oy; (q).y1 -= oy; } while (0)
    WRS_OFF(R); WRS_OFF(k.c); WRS_OFF(k.left); WRS_OFF(k.right); WRS_OFF(k.mid); WRS_OFF(k.track); WRS_OFF(k.value);
    WRS_OFF(k.sw); WRS_OFF(k.box); WRS_OFF(k.drop);
#undef WRS_OFF
    if (row->kind==WR_Custom) {custom_row(c,st,r,R,k,mx,my); return;}
    const float rw = R.x1 - R.x0, ch = k.c.y1 - k.c.y0;
    const TbBool hot_row = (ws.tip_kind == 1) && (ws.tip_id == r) && (ws.drag_row < 0) && (ws.drop_row < 0);
    if ((row->kind != WR_Head) && (row->kind != WR_Link) && (hot_row || (ws.drag_row == r) || (ws.drop_row == r) ||
        ((ws.typing >= 0) && (wrs_row_typing(row) == ws.typing))))
        ui_fill_rrect(c, R.x0, R.y0 + 2.0f * u, R.x1, R.y1 - 2.0f * u, flat ? 0.0f : 8.0f * u, UIC(255, 226, 196, 18),
            UIC(255, 226, 196, 7), false);
    switch (row->kind)
    {
    case WR_Rule:
    {
        const struct WgrRuleInfo *in = world_game_rules_info(row->id);
        const int v = rule_get(row->id);
        const TbBool changed = (v != in->def);
        wrs_label(c, st, R, k.c.x0, world_text(in->label), UM_BRIGHT);
        const UiColour vc = changed ? UM_GOLD_HI : UM_LIGHT;
        if (in->kind == WgrK_Toggle)
        {
            const int s = wrs_state(WH_Value, r, 0, mx, my);
            wrs_switch(c, st, &k.sw, v != 0, s != UmS_Normal);
            ui_text_box(c, UiF_Body, 17.0f * u, k.c.x0, k.c.y0, k.sw.x0 - 12.0f * u - k.c.x0, ch, 2, (v != 0) ? UM_GOLD_HI : UM_DIM,
                0.0f, !flat, world_text(in->ch[v]));
        } else if (in->kind == WgrK_Choice)
        {
            const int sm = wrs_state(WH_Value, r, 0, mx, my);
            if (!flat)
                um_well(c, st, k.c.x0, k.c.y0, k.c.x1, k.c.y1, 7.0f * u);
            if ((sm == UmS_Hot) || (sm == UmS_Down))
                ui_stroke_rrect(c, k.c.x0, k.c.y0, k.c.x1, k.c.y1, flat ? 0.0f : 7.0f * u, 1.0f, UIC(255, 214, 150, 110));
            wrs_arrow(c, &k.left, -1, wrs_state(WH_Left, r, 0, mx, my), flat);
            wrs_arrow(c, &k.right, 1, wrs_state(WH_Right, r, 0, mx, my), flat);
            const float mw = k.mid.x1 - k.mid.x0 - 4.0f * u;
            ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, 17.0f * u, 0.0f, mw, world_text(in->ch[v])), k.mid.x0 + 2.0f * u, k.c.y0, mw, ch, 1,
                vc, 0.0f, !flat, world_text(in->ch[v]));
        } else
        {
            const int s = (ws.drag_row == r) ? UmS_Down : wrs_state(WH_Track, r, 0, mx, my);
            wrs_slider(c, st, &k, in->nch, in->def, v, s);
            const float vw = k.value.x1 - k.value.x0;
            ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, 17.0f * u, 0.0f, vw, world_text(in->ch[v])), k.value.x0, k.c.y0, vw, ch, 2, vc,
                0.0f, !flat, world_text(in->ch[v]));
        }
        break;
    }
    case WR_Link:
    {
        const int s = wrs_state(WH_Link, r, 0, mx, my);
        um_button(c, st, R.x0 + 4.0f * u, R.y0 + 10.0f * u, R.x1 - 4.0f * u, R.y1 - 10.0f * u, UmB_Normal, s, 19.0f * u,
            world_text(wrs_panel_title(row->id)));
        break;
    }
    case WR_Head:
    {
        const char *t = world_text("Risen Limit");
        ui_text_box(c, UiF_Head, ui_text_fit(UiF_Head, 21.0f * u, 0.6f * u, rw - 8.0f * u, t), R.x0 + 4.0f * u, R.y0 + 12.0f * u,
            rw - 8.0f * u, R.y1 - R.y0 - 18.0f * u, 0, UM_GOLD, 0.6f * u, !flat, t);
        if (flat)
            ui_fill_rrect(c, R.x0, R.y1 - 4.0f * u, R.x1, R.y1 - 4.0f * u + 1.0f, 0.0f, UIC(104, 78, 36, 255), UIC(104, 78, 36, 255), false);
        else
            ui_line_fade(c, R.x0, R.y1 - 4.0f * u, R.x1, fmaxf(1.0f, 1.2f * u), UIC(255, 214, 170, 70));
        break;
    }
    case WR_Number:
    {
        /* a number typed in a box (2026-12-16: the creature cap, its portals') */
        const int which = row->id;
        const int n = world_game_rules_number_in(dr(), which);
        const TbBool typing = (ws.typing == WRS_TYPE_NUM + which);
        wrs_label(c, st, R, k.box.x0 - 12.0f * u, world_text(world_game_rules_number_label(which)), UM_BRIGHT);
        um_well(c, st, k.box.x0, k.box.y0, k.box.x1, k.box.y1, flat ? 0.0f : 6.0f * u);
        if (typing && ui_edit_all_selected())
            ui_fill_rrect(c,k.box.x0+4*u,k.box.y0+4*u,k.box.x1-4*u,k.box.y1-4*u,3*u,
                UIC(154,83,38,255),UIC(124,65,29,255),false);
        if (typing)
            ui_stroke_rrect(c, k.box.x0, k.box.y0, k.box.x1, k.box.y1, flat ? 0.0f : 6.0f * u, fmaxf(1.0f, 1.5f * u), UM_GOLD);
        else if (wrs_state(WH_Box, r, 0, mx, my) != UmS_Normal)
            ui_stroke_rrect(c, k.box.x0, k.box.y0, k.box.x1, k.box.y1, flat ? 0.0f : 6.0f * u, 1.0f, UIC(255, 214, 150, 120));
        char nb[8];
        snprintf(nb, sizeof(nb), "%d", n);
        const char *t = typing ? ws.typed : nb;
        const float bp = 10.0f * u, cy = (k.box.y0 + k.box.y1) * 0.5f;
        ui_text_box(c, UiF_Body, 17.0f * u, k.box.x0 + bp, k.box.y0, k.box.x1 - k.box.x0 - 2.0f * bp, k.box.y1 - k.box.y0, 0,
            (n != world_game_rules_number_default(which)) ? UM_GOLD_HI : UM_BRIGHT, 0.0f, !flat, t);
        if (typing && (((LbTimerClock() / 530) & 1) == 0))
        {
            const float cx = k.box.x0 + bp + ui_text_width(UiF_Body, 17.0f * u, 0.0f, ws.typed) + 1.0f;
            const float cap = ui_text_cap(UiF_Body, 17.0f * u);
            ui_fill_rrect(c, cx, cy - cap * 0.75f, cx + fmaxf(1.0f, 1.4f * u), cy + cap * 0.75f, 0.0f, UM_GOLD_HI, UM_GOLD_HI, false);
        }
        break;
    }
    case WR_Risen:
    {
        const int kind = row->id;
        const TbBool lim = risen_limited(kind);
        wrs_label(c, st, R, k.sw.x0 - 70.0f * u, world_text(wrs_risen_names[kind]), UM_BRIGHT);
        ui_text_box(c, UiF_Body, 15.0f * u, k.sw.x0 - 80.0f * u, k.c.y0, 70.0f * u, ch, 2, lim ? UM_GOLD_HI : UM_DIM, 0.0f, !flat,
            lim ? world_text("Limit") : world_text("No limit"));
        wrs_switch(c, st, &k.sw, lim, wrs_state(WH_Switch, r, 0, mx, my) != UmS_Normal);
        const TbBool typing = (ws.typing == kind);
        um_well(c, st, k.box.x0, k.box.y0, k.box.x1, k.box.y1, flat ? 0.0f : 6.0f * u);
        if (typing && ui_edit_all_selected())
            ui_fill_rrect(c,k.box.x0+4*u,k.box.y0+4*u,k.box.x1-4*u,k.box.y1-4*u,3*u,
                UIC(154,83,38,255),UIC(124,65,29,255),false);
        if (typing)
            ui_stroke_rrect(c, k.box.x0, k.box.y0, k.box.x1, k.box.y1, flat ? 0.0f : 6.0f * u, fmaxf(1.0f, 1.5f * u), UM_GOLD);
        else if (wrs_state(WH_Box, r, 0, mx, my) != UmS_Normal)
            ui_stroke_rrect(c, k.box.x0, k.box.y0, k.box.x1, k.box.y1, flat ? 0.0f : 6.0f * u, 1.0f, UIC(255, 214, 150, 120));
        char nb[8];
        snprintf(nb, sizeof(nb), "%d", risen_number(kind));
        const char *t = typing ? ws.typed : nb;
        const float bp = 10.0f * u, cy = (k.box.y0 + k.box.y1) * 0.5f;
        ui_text_box(c, UiF_Body, 17.0f * u, k.box.x0 + bp, k.box.y0, k.box.x1 - k.box.x0 - 2.0f * bp, k.box.y1 - k.box.y0, 0,
            lim ? ((risen_number(kind) != WGR_RISEN_DEFAULT) ? UM_GOLD_HI : UM_BRIGHT) : UM_DIM, 0.0f, !flat, t);
        if (typing && (((LbTimerClock() / 530) & 1) == 0))
        {
            const float cx = k.box.x0 + bp + ui_text_width(UiF_Body, 17.0f * u, 0.0f, ws.typed) + 1.0f;
            const float cap = ui_text_cap(UiF_Body, 17.0f * u);
            ui_fill_rrect(c, cx, cy - cap * 0.75f, cx + fmaxf(1.0f, 1.4f * u), cy + cap * 0.75f, 0.0f, UM_GOLD_HI, UM_GOLD_HI, false);
        }
        break;
    }
    case WR_Item:
    {
        const struct WgrItemInfo *it = world_game_rules_item_for(dr(), row->id);
        const TbBool on = item_on(row->id);
        const float lx1 = k.sw.x0 - 20.0f * u;
        wrs_label(c, st, R, it->banned ? lx1 - 120.0f * u : lx1, world_text(it->label), on ? UM_BRIGHT : UM_DIM);
        if (it->banned)
        {
            /* (off in Endless Keeper: the player may switch it on) */
            const char *tag = world_text("OFF IN ENDLESS");
            const float px = 11.0f * u, tw = ui_text_width(UiF_Body, px, 0.6f * u, tag) + 14.0f * u, th = 19.0f * u;
            const float tx = lx1 - tw, cy = (R.y0 + R.y1) * 0.5f;
            ui_stroke_rrect(c, tx, cy - th * 0.5f, tx + tw, cy + th * 0.5f, flat ? 0.0f : th * 0.5f, fmaxf(1.0f, 1.0f * u),
                UIC(214, 190, 140, 255));
            ui_text_box(c, UiF_Body, px, tx, cy - th * 0.5f, tw, th, 1, UIC(214, 190, 140, 255), 0.6f * u, false, tag);
        }
        wrs_switch(c, st, &k.sw, on, wrs_state(WH_Switch, r, 0, mx, my) != UmS_Normal);
        const int how = item_how(row->id);
        const int s = on ? wrs_state(WH_Drop, r, 0, mx, my) : UmS_Off;
        um_well(c, st, k.drop.x0, k.drop.y0, k.drop.x1, k.drop.y1, flat ? 0.0f : 7.0f * u);
        if ((s == UmS_Hot) || (s == UmS_Down) || (ws.drop_row == r))
            ui_stroke_rrect(c, k.drop.x0, k.drop.y0, k.drop.x1, k.drop.y1, flat ? 0.0f : 7.0f * u, 1.0f, UIC(255, 214, 150, 130));
        const float dh = k.drop.y1 - k.drop.y0, aw = 26.0f * u, tw = k.drop.x1 - k.drop.x0 - aw - 14.0f * u;
        ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, 16.0f * u, 0.0f, tw, world_text(wrs_how_label(how))), k.drop.x0 + 12.0f * u, k.drop.y0, tw,
            dh, 0, !on ? UIC(110, 92, 64, 255) : (how != WgrH_Endless) ? UM_GOLD_HI : UM_LIGHT, 0.0f, !flat, world_text(wrs_how_label(how)));
        wrs_down_arrow(c, k.drop.x1 - aw * 0.5f - 4.0f * u, (k.drop.y0 + k.drop.y1) * 0.5f, 5.0f * u,
            on ? ((s != UmS_Normal) ? UM_GOLD_HI : UM_GOLD) : UIC(110, 92, 64, 255));
        break;
    }
    default:
        break;
    }
}

static void wrs_paint_drop(struct UiCanvas *c, const struct UmStyle *st, float ox, float oy, int mx, int my)
{
    if (ws.drop_row < 0)
        return;
    const float u = st->u;
    const struct WrsR d = wrs_rect(ws.drop_r.x0 - ox, ws.drop_r.y0 - oy, ws.drop_r.x1 - ox, ws.drop_r.y1 - oy);
    const float rad = st->flat ? 0.0f : 8.0f * u;
    if (!st->flat)
        ui_shadow_rrect(c, d.x0, d.y0, d.x1, d.y1, rad, 10.0f * u, 3.0f * u, UIC(0, 0, 0, 170));
    ui_fill_rrect(c, d.x0, d.y0, d.x1, d.y1, rad, UIC(40, 26, 20, 255), UIC(22, 14, 11, 255), false);
    ui_stroke_rrect(c, d.x0, d.y0, d.x1, d.y1, rad, fmaxf(1.0f, 1.0f * u), UIC(255, 214, 150, 120));
    const int k = ws.rows[ws.drop_row].id, cur = is_custom() ? setting(WoGemMode) : item_how(k);
    for (int e = 0; e < wrs_how_count(); e++)
    {
        const struct WrsR r = wrs_rect(ws.drop_e[e].x0 - ox, ws.drop_e[e].y0 - oy, ws.drop_e[e].x1 - ox, ws.drop_e[e].y1 - oy);
        const int s = wrs_state(WH_DropItem, ws.drop_row, e, mx, my);
        if (s != UmS_Normal)
            ui_fill_rrect(c, r.x0, r.y0, r.x1, r.y1, st->flat ? 0.0f : 6.0f * u, UIC(255, 200, 130, 50), UIC(255, 200, 130, 30), false);
        if (e == cur)
            ui_fill_rrect(c, r.x0 + 8.0f * u, (r.y0 + r.y1) * 0.5f - 3.0f * u, r.x0 + 14.0f * u, (r.y0 + r.y1) * 0.5f + 3.0f * u,
                st->flat ? 0.0f : 3.0f * u, UM_GOLD_HI, UM_GOLD_HI, false);
        ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, 16.0f * u, 0.0f, r.x1 - r.x0 - 30.0f * u, world_text(wrs_how_label(e))), r.x0 + 22.0f * u,
            r.y0, r.x1 - r.x0 - 30.0f * u, r.y1 - r.y0, 0, (e == cur) ? UM_GOLD_HI : UM_LIGHT, 0.0f, !st->flat, world_text(wrs_how_label(e)));
    }
}

static uint32_t wrs_fnv(uint32_t h, const void *p, size_t n)
{
    const unsigned char *b = (const unsigned char *)p;
    for (size_t i = 0; i < n; i++)
        h = (h ^ b[i]) * 16777619u;
    return h;
}

static void wrs_classic_text(struct WrsR r, int font, int align, const char *text)
{
    const float pad = 6.0f * ws.u;
    cgf_text(font, r.x0 + pad, r.y0, r.x1 - r.x0 - 2.0f * pad, r.y1 - r.y0, align, 25.0f * ws.u, text);
}

static void wrs_classic_button(struct WrsR r, int state, const char *label)
{
    cgf_button(r.x0, r.y0, r.x1, r.y1, state, (r.y1 - r.y0) * 0.57f, label);
}

static void wrs_classic_switch(struct WrsR r, TbBool on, int state)
{
    const float h = r.y1 - r.y0;
    cgf_well(r.x0, r.y0, r.x1, r.y1, state != UmS_Normal, ws.u);
    const int id = on ? GFS_slidrect_indicator_act : GFS_slidrect_indicator_std0;
    LbSpriteDrawScaled((int)(on ? r.x1 - h : r.x0), (int)r.y0, get_frontend_sprite(id), (int)h, (int)h);
}

/* The controls use wrs_layout's hits, including the scroll offset and open Options list. */
static void wrs_classic_row(int r, int mx, int my)
{
    const struct WrsRow *row = &ws.rows[r];
    const int id = row->id;
    const float u = ws.u;
    const struct WrsR R = ws.row_r[r];
    struct WrsCtl k;
    wrs_ctl(row, R, &k);
    if (row->kind==WR_Custom) {custom_row(NULL,NULL,r,R,k,mx,my); return;}
    struct WrsR label = R;
    const int font = ((ws.tip_kind == 1) && (ws.tip_id == r)) ? 2 : 1;
    switch (row->kind)
    {
    case WR_Rule:
    {
        const struct WgrRuleInfo *in = world_game_rules_info(id);
        const int v = rule_get(id), value = wrs_state(WH_Value, r, 0, mx, my);
        label.x1 = k.c.x0;
        wrs_classic_text(label, font, 0, world_text(in->label));
        if (in->kind == WgrK_Toggle)
        {
            wrs_classic_switch(k.sw, v != 0, value);
            k.c.x1 = k.sw.x0 - 6.0f * u;
            wrs_classic_text(k.c, v ? 2 : 1, 2, world_text(in->ch[v]));
        }
        else if (in->kind == WgrK_Choice)
        {
            cgf_well(k.c.x0, k.c.y0, k.c.x1, k.c.y1, value != UmS_Normal, u);
            cgf_arrow(k.left.x0, k.left.y0, k.left.x1, k.left.y1, -1, wrs_state(WH_Left, r, 0, mx, my), u);
            cgf_arrow(k.right.x0, k.right.y0, k.right.x1, k.right.y1, 1, wrs_state(WH_Right, r, 0, mx, my), u);
            wrs_classic_text(k.mid, v != in->def ? 2 : 1, 1, world_text(in->ch[v]));
        }
        else
        {
            const TbBool hot = (ws.drag_row == r) || (wrs_state(WH_Track, r, 0, mx, my) != UmS_Normal);
            cgf_slider(k.track.x0, k.track.x1, (R.y0 + R.y1) * 0.5f, k.c.y1 - k.c.y0, (float)v / (float)max(1, in->nch - 1), hot, u);
            wrs_classic_text(k.value, v != in->def ? 2 : 1, 2, world_text(in->ch[v]));
        }
        break;
    }
    case WR_Link:
        wrs_classic_button(wrs_rect(R.x0 + 4.0f * u, R.y0 + 10.0f * u, R.x1 - 4.0f * u, R.y1 - 10.0f * u),
            wrs_state(WH_Link, r, 0, mx, my), world_text(wrs_panel_title(row->id)));
        break;
    case WR_Head:
        wrs_classic_text(R, 2, 0, world_text("Risen Limit"));
        break;
    case WR_Number:
    case WR_Risen:
    {
        const TbBool risen = (row->kind == WR_Risen), enabled = !risen || risen_limited(id);
        label.x1 = risen ? k.sw.x0 - 110.0f * u : k.box.x0;
        wrs_classic_text(label, font, 0, risen ? world_text(wrs_risen_names[id]) : world_text(world_game_rules_number_label(id)));
        if (risen)
        {
            wrs_classic_switch(k.sw, enabled, wrs_state(WH_Switch, r, 0, mx, my));
            wrs_classic_text(wrs_rect(label.x1, R.y0, k.sw.x0, R.y1), enabled ? 2 : 1, 2, enabled ? world_text("Limit") : world_text("No limit"));
        }
        char number[16];
        snprintf(number, sizeof(number), "%d", risen ? risen_number(id) : world_game_rules_number_in(dr(), id));
        const TbBool typing = (ws.typing == wrs_row_typing(row));
        cgf_input(k.box.x0, k.box.y0, k.box.x1, k.box.y1, enabled ? wrs_state(WH_Box, r, 0, mx, my) : UmS_Off,
            typing ? ws.typed : number, NULL, typing ? (int)strlen(ws.typed) : -1);
        break;
    }
    case WR_Item:
    {
        const struct WgrItemInfo *it = world_game_rules_item_for(dr(), id);
        const TbBool on = item_on(id);
        label.x1 = k.sw.x0 - (it->banned ? 150.0f : 12.0f) * u;
        wrs_classic_text(label, on ? font : 3, 0, world_text(it->label));
        if (it->banned)
            wrs_classic_text(wrs_rect(label.x1, R.y0, k.sw.x0, R.y1), 1, 1, world_text("OFF IN ENDLESS"));
        wrs_classic_switch(k.sw, on, wrs_state(WH_Switch, r, 0, mx, my));
        const int state = on ? wrs_state(WH_Drop, r, 0, mx, my) : UmS_Off;
        const TbBool hot = (ws.drop_row == r) || (on && state != UmS_Normal);
        cgf_well(k.drop.x0, k.drop.y0, k.drop.x1, k.drop.y1, hot, u);
        k.drop.x1 -= 30.0f * u;
        wrs_classic_text(k.drop, !on ? 3 : hot ? 2 : 1, 0, world_text(wrs_how_label(item_how(id))));
        LbSpriteDrawScaled((int)k.drop.x1, (int)(k.drop.y0 + 10.0f * u),
            get_frontend_sprite(GFS_scrollbar_btmarrow_std + hot), (int)(24.0f * u), (int)(14.0f * u));
        break;
    }
    }
}

static void wrs_classic(int mx, int my)
{
    const float u = ws.u;
    const TbBool items = (ws.page == WrsP_Items);
    const float mid = (ws.win.x0 + ws.win.x1) * 0.5f;
    const float half = fminf(mid - ws.win.x0, (items ? 320.0f : 190.0f) * u);
    cgf_button(mid - half, ws.win.y0 + 4.0f * u, mid + half, ws.win.y0 + 66.0f * u, UmS_Normal, 42.0f * u,
        is_custom() ? custom_title() : items ? world_text(wrs_panel_title(ws.tab[1])) : world_text("Game Rules"));
    cgf_box(ws.win.x0, ws.win.y0 + 70.0f * u, ws.win.x1, ws.win.y1, u);
    for (int i = 0; i < ws.ntabs; i++)
    {
        const int state = (ws.tab[ws.page] == i) ? UmS_Down : wrs_state(WH_Tab, -1, i, mx, my);
        wrs_classic_button(ws.tab_r[i], state, is_custom() ? custom_tab_label(i) : items ? world_text(wrs_item_tabs[i]) : world_text(wrs_rules_tabs[i]));
    }
    if (items)
    {
        const struct WrsRow fake = {WR_Item, 0, ws.cols.y1 - ws.cols.y0};
        struct WrsCtl k;
        wrs_ctl(&fake, ws.cols, &k);
        const float split = (k.sw.x0 + k.sw.x1) * 0.5f - 80.0f * u;
        wrs_classic_text(wrs_rect(ws.cols.x0, ws.cols.y0, split, ws.cols.y1), 2, 0, world_text(wrs_item_tabs[ws.tab[1]]));
        wrs_classic_text(wrs_rect(split, ws.cols.y0, k.drop.x0, ws.cols.y1), 2, 1, world_text("Availability"));
        wrs_classic_text(wrs_rect(k.drop.x0, ws.cols.y0, k.drop.x1, ws.cols.y1), 2, 1, world_text("Options"));
    }
    for (int i = 0; i < ws.shown; i++)
        wrs_classic_row(*wrs_first() + i, mx, my);
    if (ws.max_first > 0)
    {
        const float h = ws.bar.y1 - ws.bar.y0;
        const float th = fmaxf(30.0f * u, h * (float)ws.shown / (float)max(1, ws.nrows));
        const float y = ws.bar.y0 + (h - th) * (float)*wrs_first() / (float)ws.max_first;
        const TbBool hot = ws.bar_drag || wrs_state(WH_Bar, -1, 0, mx, my) != UmS_Normal;
        cgf_well(ws.bar.x0, ws.bar.y0, ws.bar.x1, ws.bar.y1, false, u);
        LbSpriteDrawScaled((int)ws.bar.x0, (int)y, get_frontend_sprite(hot ? GFS_slider_indicator_act : GFS_slider_indicator_std),
            (int)(ws.bar.x1 - ws.bar.x0), (int)th);
    }
    wrs_classic_button(ws.reset, wrs_state(WH_Reset, -1, 0, mx, my), wrs_reset_label());
    wrs_classic_button(ws.done, wrs_state(WH_Done, -1, 0, mx, my), is_custom() ? world_text("Apply") : items ? world_text("Back") : world_text("Done"));
    custom_paint_footer(NULL,NULL,0,0,mx,my);
    if (!is_custom()) wrs_classic_text(wrs_rect(ws.reset.x1, ws.reset.y0, ws.done.x0, ws.reset.y1), 1, 1,
        world_game_rules_default_options(dr()) ? (dr()->faction == WgrF_Undead ? world_text("Undead defaults.") : world_text("Endless Keeper's own rules.")) : world_text("This world has its own rules."));
    if (ws.drop_row >= 0)
    {
        cgf_well(ws.drop_r.x0, ws.drop_r.y0, ws.drop_r.x1, ws.drop_r.y1, true, u);
        const int current = is_custom() ? setting(WoGemMode) : item_how(ws.rows[ws.drop_row].id);
        for (int i = 0; i < wrs_how_count(); i++)
        {
            const struct WrsR e = ws.drop_e[i];
            if (wrs_state(WH_DropItem, ws.drop_row, i, mx, my) != UmS_Normal)
                cgf_well(e.x0, e.y0, e.x1, e.y1, true, u);
            wrs_classic_text(e, i == current ? 2 : 1, 0, world_text(wrs_how_label(i)));
        }
    }
}

static void wrs_paint(int mx, int my)
{
    const unsigned long now = (unsigned long)LbTimerClock();
    const struct UmStyle st = {ws.u, um_host_flat()};
    const int m = (int)um_window_margin(&st);
    const float ox = ws.win.x0 - (float)m, oy = ws.win.y0 - (float)m;
    const int cw = (int)ceilf(ws.win.x1 - ws.win.x0) + 2 * m, ch = (int)ceilf(ws.win.y1 - ws.win.y0) + 2 * m;
    /* all that it shows */
    uint32_t h = 2166136261u;
    const int sv[] = {ws.tab[ws.page],custom.change,custom.drawn,(int)(mark*10),ws.page, ws.tab[0], ws.tab[1], *wrs_first(), ws.drag_row, (int)ws.bar_drag, ws.drop_row, ws.typing,
        (ws.typing >= 0) ? (int)((LbTimerClock() / 530) & 1) : 0, (int)st.flat, ws.tip_kind * 1000 + ws.tip_id, ws.nrows};
    h = wrs_fnv(h, sv, sizeof(sv));
    h = wrs_fnv(h, dr(), sizeof(*dr()));
    h = wrs_fnv(h, ws.typed, sizeof(ws.typed));
    if (ws.typing>=0 && ui_edit_all_selected()) h ^= 0x80000000u;
    const struct WrsHit *hh = wrs_hit_at((float)mx, (float)my);
    const int hv[5] = {(hh != NULL) ? hh->kind : 0, (hh != NULL) ? hh->row : -2, (hh != NULL) ? hh->arg : 0,
        (int)(lbDisplay.MLeftButton != 0), ws.press.kind * 100000 + ws.press.row * 100 + ws.press.arg};
    h = wrs_fnv(h, hv, sizeof(hv));
    char key[160];
    snprintf(key, sizeof(key), "%08x %d %d %.1f %.1f %.4f", (unsigned)h, cw, ch, (double)ws.win.x0, (double)ws.win.y0, (double)ws.u);
    wrs_host.name = "game_rules";
    wrs_host.slot = UmSl_GameMenu;
    if (um_host_begin(&wrs_host, cw, ch, key))
    {
        struct UiCanvas *c = &wrs_host.canvas;
        const float u = ws.u;
        ui_canvas_clear(c);
        um_window(c, &st, ws.win.x0 - ox, ws.win.y0 - oy, ws.win.x1 - ox, ws.win.y1 - oy);
        const char *t = is_custom() ? custom_title() : (ws.page == WrsP_Rules) ? world_text("Game Rules") : world_text(wrs_panel_title(ws.tab[1]));
        const float w = ws.win.x1 - ws.win.x0;
        ui_text_box(c, UiF_Head, ui_text_fit(UiF_Head, 30.0f * u, 0.8f * u, w - 48.0f * u, t), ws.win.x0 - ox + 24.0f * u,
            ws.win.y0 - oy + 14.0f * u, w - 48.0f * u, 44.0f * u, 1, UM_BRIGHT, 0.8f * u, !st.flat, t);
        um_rule(c, &st, ws.win.x0 - ox + 26.0f * u, ws.win.y0 - oy + 64.0f * u, ws.win.x1 - ox - 26.0f * u);
        for (int i = 0; i < ws.ntabs; i++)
        {
            const struct WrsR *r = &ws.tab_r[i];
            const char *tl = is_custom() ? custom_tab_label(i) : (ws.page == WrsP_Rules) ? world_text(wrs_rules_tabs[i]) : world_text(wrs_item_tabs[i]);
            um_tab(c, &st, r->x0 - ox, r->y0 - oy, r->x1 - ox, r->y1 - oy, ws.tab[ws.page] == i,
                wrs_state(WH_Tab, -1, i, mx, my) != UmS_Normal, 17.0f * u, tl);
        }
        if (ws.page == WrsP_Items)
        {
            /* the columns' names, over the switches and the drop-downs */
            struct WrsRow fake = {WR_Item, 0, ws.cols.y1 - ws.cols.y0};
            struct WrsCtl k;
            wrs_ctl(&fake, ws.cols, &k);
            const float cy0 = ws.cols.y0 - oy, chh = ws.cols.y1 - ws.cols.y0;
            const float sc = (k.sw.x0 + k.sw.x1) * 0.5f - ox;
            ui_text_box(c, UiF_Head, 15.0f * u, sc - 80.0f * u, cy0, 160.0f * u, chh, 1, UM_GOLD, 0.4f * u, !st.flat, world_text("Availability"));
            ui_text_box(c, UiF_Head, 15.0f * u, k.drop.x0 - ox, cy0, k.drop.x1 - k.drop.x0, chh, 1, UM_GOLD, 0.4f * u, !st.flat, world_text("Options"));
            ui_text_box(c, UiF_Head, 15.0f * u, ws.cols.x0 - ox + 14.0f * u, cy0, 200.0f * u, chh, 0, UM_GOLD, 0.4f * u, !st.flat,
                world_text(wrs_item_tabs[ws.tab[1]]));
            um_rule(c, &st, ws.cols.x0 - ox, ws.cols.y1 - oy, ws.cols.x1 - ox);
        }
        for (int k = 0; k < ws.shown; k++)
            wrs_paint_row(c, &st, *wrs_first() + k, ox, oy, mx, my);
        if (ws.max_first > 0)
        {
            const float H = ws.bar.y1 - ws.bar.y0;
            const float th = fmaxf(30.0f * u, H * (float)ws.shown / (float)max(1, ws.nrows));
            const float ty = ws.bar.y0 + (H - th) * (float)*wrs_first() / (float)ws.max_first;
            const TbBool hot = ws.bar_drag || (wrs_state(WH_Bar, -1, 0, mx, my) != UmS_Normal);
            um_well(c, &st, ws.bar.x0 - ox, ws.bar.y0 - oy, ws.bar.x1 - ox, ws.bar.y1 - oy, st.flat ? 0.0f : 4.0f * u);
            ui_fill_rrect(c, ws.bar.x0 - ox + 1.0f, ty - oy, ws.bar.x1 - ox - 1.0f, ty + th - oy, st.flat ? 0.0f : 3.0f * u,
                hot ? UM_GOLD_HI : UM_GOLD, hot ? UIC(214, 150, 70, 255) : UIC(170, 120, 56, 255), false);
        }
        um_button(c, &st, ws.reset.x0 - ox, ws.reset.y0 - oy, ws.reset.x1 - ox, ws.reset.y1 - oy, UmB_Normal,
            wrs_state(WH_Reset, -1, 0, mx, my), 18.0f * u, wrs_reset_label());
        um_button(c, &st, ws.done.x0 - ox, ws.done.y0 - oy, ws.done.x1 - ox, ws.done.y1 - oy, UmB_Primary,
            wrs_state(WH_Done, -1, 0, mx, my), 18.0f * u, is_custom() ? world_text("Apply") : (ws.page == WrsP_Rules) ? world_text("Done") : world_text("Back"));
        const char *note = world_game_rules_default_options(dr()) ? (dr()->faction == WgrF_Undead ? world_text("Undead defaults.") : world_text("Endless Keeper's own rules.")) : world_text("This world has its own rules.");
        const float nx0 = ws.reset.x1 + 16.0f * u, nw = ws.done.x0 - 16.0f * u - nx0;
        if (!is_custom() && nw > 60.0f * u)
            ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, 15.0f * u, 0.0f, nw, note), nx0 - ox, ws.reset.y0 - oy, nw,
                ws.reset.y1 - ws.reset.y0, 1, world_game_rules_default_options(dr()) ? UM_DIM : UM_GOLD, 0.0f, !st.flat, note);
        custom_paint_footer(c,&st,ox,oy,mx,my);
        wrs_paint_drop(c, &st, ox, oy, mx, my);
        um_host_painted(&wrs_host, now);
    }
    um_host_show(&wrs_host, (int)ox, (int)oy);
}

/******************************************************************************/
/* The tooltip */

static void wrs_hover(int mx, int my)
{
    int kind = 0, id = 0;
    struct WrsR r = {0, 0, 0, 0};
    const struct WrsHit *h = wrs_hit_at((float)mx, (float)my);
    if ((h != NULL) && (ws.drag_row < 0) && !ws.bar_drag && (ws.drop_row < 0))
    {
        if (h->kind==WH_Meter) {kind=5; r=h->r;}
        else if (h->kind == WH_Tab)
        {
            kind = 2;
            id = h->arg;
            r = h->r;
        } else if (h->kind == WH_Reset)
        {
            kind = 3;
            r = h->r;
        } else if (h->kind == WH_Done)
        {
            kind = 4;
            r = h->r;
        } else if ((h->row >= 0) && (h->kind != WH_Bar))
        {
            kind = 1;
            id = h->row;
            r = ws.row_r[h->row];
        }
    }
    if (ws.forced_tip_row==-2) {kind=5; r=custom.meter;}
    if ((ws.forced_tip_row >= 0) && (ws.forced_tip_row < ws.nrows))
    {
        kind = 1;
        id = ws.forced_tip_row;
        r = ws.row_r[id];
    }
    if ((kind != ws.tip_kind) || (id != ws.tip_id))
    {
        ws.tip_kind = kind;
        ws.tip_id = id;
        ws.tip_since = (unsigned long)LbTimerClock() - ((ws.forced_tip_row != -1) ? 1000UL : 0UL);
    }
    ws.tip_r = r;
}

static const char *const wrs_risen_tip = "Limit the Vampires, Skeletons and Ghosts that rise from their rooms: Vampires "
    "from the Graveyard, Skeletons from the Prison, Ghosts from the Torture Chamber. Switched on, the number is the most "
    "of that kind you may have (0: none rise); switched off, there is no limit. Endless Keeper's: 4 of each.";

/** The tip's heading and text. */
static TbBool wrs_tip_text(char *head, size_t hn, char *body, size_t bn)
{
    if (ws.tip_kind==5) {difficulty_tip(head,hn,body,bn); return true;}
    if (is_custom()) return custom_tip(head,hn,body,bn);
    head[0] = body[0] = '\0';
    switch (ws.tip_kind)
    {
    case 1:
    {
        if ((ws.tip_id < 0) || (ws.tip_id >= ws.nrows))
            return false;
        const struct WrsRow *row = &ws.rows[ws.tip_id];
        switch (row->kind)
        {
        case WR_Rule:
        {
            const struct WgrRuleInfo *in = world_game_rules_info(row->id);
            snprintf(head, hn, "%s", world_text(in->label));
            snprintf(body, bn, world_text("%s Endless Keeper's: %s."), world_text(in->tip), world_text(in->ch[in->def]));
            return true;
        }
        case WR_Link:
            snprintf(head, hn, "%s", world_text(wrs_panel_title(row->id)));
            if (row->id == WgrI_Creature)
            {
                if (dr()->faction == WgrF_Undead)
                    snprintf(body, bn, "%s", world_text("Choose which creatures can rise in your Graveyard. Only Will-O-Wisps and Shadows can rise without an enemy corpse."));
                else snprintf(body, bn, "%s", world_text("Choose which creatures can enter through your portals and whether they need a "
                    "particular Circle. You still need to build the rooms that attract them."));
                return true;
            }
            snprintf(body, bn, "%s", world_text("Which rooms, spells, doors and traps your keeper can have in this world, and how each "
                "comes: from the research books as usual, from the start, or ready to research from the start. Those "
                "Endless Keeper switches off can be switched on there."));
            return true;
        case WR_Number:
            snprintf(head, hn, "%s", world_text(world_game_rules_number_label(row->id)));
            snprintf(body, bn, world_text("%s Endless Keeper's: %d."), world_text(world_game_rules_number_tip(row->id)),
                world_game_rules_number_default(row->id));
            return true;
        case WR_Head:
        case WR_Risen:
            snprintf(head, hn, "%s", world_text("Risen Limit"));
            snprintf(body, bn, "%s", world_text(wrs_risen_tip));
            return true;
        case WR_Item:
        {
            const struct WgrItemInfo *it = world_game_rules_item_for(dr(), row->id);
            if (it->kind == WgrI_Creature)
            {
                snprintf(head, hn, "%s", world_text(it->label));
                if (dr()->faction == WgrF_Undead)
                {
                    static const char *const needs[Ur_Count] = {
                        "No corpse or additional room.", "One Treasury slab. No corpse.",
                        "One Treasury and one Training Room slab.", "Nine Library slabs.",
                        "One Workshop slab.", "Circle 3.", "Circle 1.", "Circle 4 and one Temple slab."
                    };
                    snprintf(body, bn, world_text("Requires a Graveyard. %s %sUnlocked skips only Circle requirements."),
                        world_text(needs[row->id - world_undead_rule(0)]), row->id >= world_undead_rule(Ur_Zombie) ? world_text("Consumes an enemy corpse. ") : "");
                    return true;
                }
                snprintf(body, bn, "%s", world_text("Switch off to prevent portal arrivals. Endless Default requires Circle 2 for "
                    "Bile Demons and Circle 3 for Dragons. Unlocked skips those limits. Build the usual rooms either way."));
                return true;
            }
            const char *what = (it->kind == WgrI_Room) ? world_text("room") : (it->kind == WgrI_Spell) ? world_text("spell") :
                (it->kind == WgrI_Door) ? world_text("door") : world_text("trap");
            const char *res = ((it->kind == WgrI_Room) || (it->kind == WgrI_Spell)) ? world_text("your Library can research it") :
                world_text("your Workshop can make it");
            snprintf(head, hn, "%s", world_text(it->label));
            snprintf(body, bn, world_text("Availability: whether your keeper can have this %s in this world at all (%s). Options: "
                "Endless default - %s; Unlocked - yours from the start; Researched - %s from the start."), what,
                it->banned ? world_text("Endless Keeper switches it off") : (it->kit ? world_text("Endless Keeper gives it from the start") :
                world_text("Endless Keeper has it")), it->kit ? world_text("yours from the start") : world_text("learnt from research books as usual"), res);
            return true;
        }
        default:
            return false;
        }
    }
    case 2:
        if (ws.page == WrsP_Rules)
        {
            static const char *const t[3] = {"Gold, your EXP, and the rooms, spells, doors and traps you can have.",
                "Days and nights, raids, Sieges, wild creatures, World Bosses, seasons, walls and Alarm Bells.",
                "Hunger, Training, creature limits and portal arrivals."};
            snprintf(head, hn, "%s", world_text(wrs_rules_tabs[ws.tip_id % 3]));
            snprintf(body, bn, "%s", world_text(t[ws.tip_id % 3]));
        } else
        {
            snprintf(head, hn, "%s", world_text(wrs_item_tabs[ws.tip_id & 3]));
            snprintf(body, bn, world_text("Every %s of the game, with its Availability and how it comes."),
                (ws.tip_id == 0) ? world_text("room") : (ws.tip_id == 1) ? world_text("spell") : (ws.tip_id == 2) ? world_text("door") : world_text("trap"));
        }
        return true;
    case 3:
        snprintf(head, hn, "%s", world_text("Reset"));
        snprintf(body, bn, world_text("Puts the %s tab back to Endless Keeper's own rules."), (ws.page == WrsP_Rules) ?
            world_text(wrs_rules_tabs[ws.tab[0] % 3]) : world_text(wrs_item_tabs[ws.tab[1]]));
        return true;
    case 4:
        snprintf(head, hn, "%s", (ws.page == WrsP_Rules) ? world_text("Done") : world_text("Back"));
        snprintf(body, bn, "%s", (ws.page == WrsP_Rules) ? world_text("Keeps these rules for the new world and goes back to Create "
            "World. Cancel there forgets them.") : world_text("Back to the Game Rules."));
        return true;
    default:
        return false;
    }
}

static int wrs_wrap(TbBool classic, struct UiCanvas *c, int font, float px, float x, float y, float w, float lh, UiColour col, TbBool shadow,
    const char *text)
{
    char buf[480];
    int lines = 0;
    const char *p = text;
    while (*p != '\0')
    {
        const int best = ui_text_line_bytes(font, px, w, p, buf, sizeof(buf));
        if (best <= 0)
            break;
        if ((c != NULL) || classic)
        {
            if (classic)
                cgf_text(font == UiF_Head ? 2 : 1, x, y + (float)lines * lh, w, lh, 0, px * 1.25f, buf);
            else
                ui_text(c, font, px, x, y + (float)lines * lh + lh * 0.74f, col, 0.0f, shadow, buf);
        }
        lines++;
        p += best;
        while (*p == ' ')
            p++;
    }
    return lines;
}

static void wrs_tip(void)
{
    if ((ws.tip_kind == 0) || (ws.drag_row >= 0) || ws.bar_drag || (ws.typing >= 0) || (ws.drop_row >= 0))
        return;
    if ((unsigned long)LbTimerClock() - ws.tip_since < 400UL)
        return;
    char head[192], body[1024];
    if (!wrs_tip_text(head, sizeof(head), body, sizeof(body)))
        return;
    const float u = ws.u, pad = 16.0f * u;
    const float SW = ws.safe.x1 - ws.safe.x0;
    const float tw = fminf(440.0f * u, SW - 24.0f * u), iw = tw - 2.0f * pad;
    const float hpx = 19.0f * u, hlh = hpx * 1.35f, bpx = 15.0f * u, blh = bpx * 1.35f;
    const int hl = wrs_wrap(false, NULL, UiF_Head, hpx, 0.0f, 0.0f, iw, hlh, 0, false, head);
    const int bl = wrs_wrap(false, NULL, UiF_Body, bpx, 0.0f, 0.0f, iw, blh, 0, false, body);
    const float th = 2.0f * pad + (float)hl * hlh + 6.0f * u + (float)bl * blh;
    const struct WrsR *about = &ws.tip_r;
    const float gap = 14.0f * u;
    float x, y;
    if (ws.win.x1 + gap + tw <= ws.safe.x1)
        x = ws.win.x1 + gap;
    else if (ws.win.x0 - gap - tw >= ws.safe.x0)
        x = ws.win.x0 - gap - tw;
    else
        x = ws.safe.x0 + (SW - tw) * 0.5f;
    if ((x >= ws.win.x1) || (x + tw <= ws.win.x0))
        y = (about->y0 + about->y1) * 0.5f - th * 0.5f;
    else
        y = ((about->y0 + about->y1) * 0.5f < (ws.safe.y0 + ws.safe.y1) * 0.5f) ? (about->y1 + gap) : (about->y0 - gap - th);
    y = fmaxf(ws.safe.y0 + 8.0f * u, fminf(y, ws.safe.y1 - 8.0f * u - th));
    if (!front_main_modern())
    {
        cgf_well(x, y, x + tw, y + th, true, u);
        wrs_wrap(true, NULL, UiF_Head, hpx, x + pad, y + pad, iw, hlh, 0, false, head);
        wrs_wrap(true, NULL, UiF_Body, bpx, x + pad, y + pad + (float)hl * hlh + 6.0f * u, iw, blh, 0, false, body);
        return;
    }
    const struct UmStyle st = {u, um_host_flat()};
    const int m = (int)um_window_margin(&st);
    const int cw = (int)ceilf(tw) + 2 * m, ch = (int)ceilf(th) + 2 * m;
    const float ox = floorf(x) - (float)m, oy = floorf(y) - (float)m;
    char key[200];
    snprintf(key, sizeof(key), "%d %d %d %.4f %d %08x", ws.tip_kind, ws.tip_id, cw * 10000 + ch, (double)u, (int)st.flat,
        (unsigned)wrs_fnv(wrs_fnv(2166136261u, head, strlen(head)), body, strlen(body)));
    wrs_tip_host.name = "game_rules_tip";
    wrs_tip_host.slot = UmSl_GameMenuTip;
    if (um_host_begin(&wrs_tip_host, cw, ch, key))
    {
        const unsigned long t0 = (unsigned long)LbTimerClock();
        struct UiCanvas *c = &wrs_tip_host.canvas;
        ui_canvas_clear(c);
        const float x0 = (float)m, y0 = (float)m;
        um_window(c, &st, x0, y0, x0 + tw, y0 + th);
        if (!st.flat)
        {
            ui_fill_rrect(c, x0 + 1.0f, y0 + 1.0f, x0 + tw - 1.0f, y0 + th - 1.0f, 15.0f * u, UIC(30, 18, 14, 255),
                UIC(12, 8, 7, 255), false);
            ui_fill_rrect(c, x0 + 1.0f, y0 + 1.0f, x0 + tw - 1.0f, y0 + 72.0f * u, 15.0f * u, UIC(255, 190, 130, 26),
                UIC(255, 190, 130, 0), false);
        }
        float yy = y0 + pad;
        yy += (float)wrs_wrap(false, c, UiF_Head, hpx, x0 + pad, yy, iw, hlh, UM_GOLD, !st.flat, head) * hlh + 6.0f * u;
        wrs_wrap(false, c, UiF_Body, bpx, x0 + pad, yy, iw, blh, UM_TEXT, !st.flat, body);
        um_host_painted(&wrs_tip_host, t0);
    }
    um_host_show(&wrs_tip_host, (int)ox, (int)oy);
}

/******************************************************************************/
/* Input */

static void wrs_reset_input(void)
{
    ws.press.kind = WH_None;
    ws.press.row = -1;
    ws.press.arg = 0;
    ws.was_down = (lbDisplay.MLeftButton != 0);
    ws.drag_row = -1;
    ws.bar_drag = false;
    ws.drop_row = -1;
    ws.typing = -1;
    ws.tip_kind = 0;
}

static void wrs_typing_done(TbBool keep)
{
    const int k = ws.typing;
    if (k>=0) { LbStopTextInput(); ui_edit_end(); }
    ws.typing = -1;
    if (k>=CUSTOM_EDIT) {
        if (keep && ws.typed[0]) {
            const int id=k-CUSTOM_EDIT;
            if (id==CaName) snprintf(custom.names[custom.slot],sizeof(custom.names[0]),"%s",ws.typed);
            else custom_set(id,atoi(ws.typed));
            custom.change++;
        }
        return;
    }
    if (keep && (k >= WRS_TYPE_NUM) && (ws.typed[0] != '\0'))
    {
        world_game_rules_set_number(dr(), k - WRS_TYPE_NUM, atoi(ws.typed));
        SYNCLOG("Game Rules: %s %d", world_game_rules_number_label(k - WRS_TYPE_NUM),
            world_game_rules_number_in(dr(), k - WRS_TYPE_NUM));
    } else if (keep && (k >= 0) && (ws.typed[0] != '\0'))
        risen_set_number(k, atoi(ws.typed));
}

static void wrs_go(int page, int tab)
{
    wrs_typing_done(true);
    wrs_reset_input();
    ws.page = page;
    const int count=page==WrsP_Rules ? 3 : page==WrsP_Types ? TypeTabCount : WgrI_Count;
    ws.tab[page] = (tab>=0 && tab<count) ? tab : 0;
    custom.last_action=0;
    if (page==WrsP_Types && ws.tab[page]==PresetsTab && !custom.slots_read) custom_read_slots();
}

static void wrs_back(void)
{
    if (ws.page==WrsP_Map) {custom_map_close(); wrs_go(custom.previous,ws.tab[custom.previous]); return;}
    if (is_custom()) {custom_cancel(); return;}
    if (ws.page == WrsP_Items)
        wrs_go(WrsP_Rules, wrs_creatures() ? WgrT_Creatures : WgrT_General);
    else
        world_rules_screen_close();
}


/* endless (2026-12-10, Android): the finger's distance from the knob when it took it (as the Game Menu's gm_drag_dx) */
static int wrs_drag_dx;

/** The rule's knob on the screen (pixels; -1: not a rule row). */
static inline int wrs_knob_x(int r) /* (Android only) */
{
    if ((r < 0) || (r >= ws.nrows) || (ws.rows[r].kind != WR_Rule))
        return -1;
    struct WrsCtl k;
    wrs_ctl(&ws.rows[r], ws.row_r[r], &k);
    const struct WgrRuleInfo *in = world_game_rules_info(ws.rows[r].id);
    const float w = fmaxf(1.0f, k.track.x1 - k.track.x0);
    const float frac = (in->nch > 1) ? (float)rule_get(ws.rows[r].id) / (float)(in->nch - 1) : 0.0f;
    return (int)(k.track.x0 + fminf(1.0f, fmaxf(0.0f, frac)) * w + 0.5f);
}

static void wrs_slider_to(int r, int mx)
{
    if (r>=0 && r<ws.nrows && ws.rows[r].kind==WR_Custom) {
        struct WrsCtl k;
        wrs_ctl(&ws.rows[r],ws.row_r[r],&k);
        const int id=ws.rows[r].id;
        const struct WgRange range=wg_range(id);
        const float step=fmaxf(1,k.track.x1-k.track.x0)/(range.high-range.low);
        int value=range.low+(int)roundf((mx-k.track.x0)/step);
        if (fabsf((value-range.def)*step)<3*ws.u) value=range.def;
        custom_set(id,value);
        return;
    }
    if ((r < 0) || (r >= ws.nrows) || (ws.rows[r].kind != WR_Rule))
        return;
    struct WrsCtl k;
    wrs_ctl(&ws.rows[r], ws.row_r[r], &k);
    const struct WgrRuleInfo *in = world_game_rules_info(ws.rows[r].id);
    const float w = fmaxf(1.0f, k.track.x1 - k.track.x0);
    const float frac = fminf(1.0f, fmaxf(0.0f, ((float)mx - k.track.x0) / w));
    const int v = (int)floorf(frac * (float)(in->nch - 1) + 0.5f);
    if (v != rule_get(ws.rows[r].id))
        rule_set(ws.rows[r].id, v);
}

#include "world_custom_input.inc"

static void wrs_click(const struct WrsHit *h)
{
    do_sound_menu_click();
    if (is_custom() && h->kind!=WH_Tab && h->kind!=WH_Reset) {
        if (h->kind==WH_Done) world_rules_screen_close();
        else custom_click(h);
        return;
    }
    const struct WrsRow *row = ((h->row >= 0) && (h->row < ws.nrows)) ? &ws.rows[h->row] : NULL;
    switch (h->kind)
    {
    case WH_Tab:
        if (ws.tab[ws.page] != h->arg)
            wrs_go(ws.page, h->arg);
        break;
    case WH_Left:
    case WH_Right:
        if (row != NULL)
        {
            const struct WgrRuleInfo *in = world_game_rules_info(row->id);
            const int v = rule_get(row->id) + ((h->kind == WH_Left) ? -1 : 1);
            rule_set(row->id, (v < 0) ? in->nch - 1 : (v >= in->nch) ? 0 : v);
        }
        break;
    case WH_Value:
        if (row != NULL)
        {
            const struct WgrRuleInfo *in = world_game_rules_info(row->id);
            rule_set(row->id, (rule_get(row->id) + 1) % in->nch);
        }
        break;
    case WH_Link:
        if (row != NULL)
            wrs_go(WrsP_Items, row->id);
        break;
    case WH_Switch:
        if ((row != NULL) && (row->kind == WR_Item))
            item_set_on(row->id, !item_on(row->id));
        else if ((row != NULL) && (row->kind == WR_Risen))
        {
            dr()->risen_free[row->id] = risen_limited(row->id) ? 1 : 0;
            SYNCLOG("Game Rules: %s %s", wrs_risen_names[row->id], risen_limited(row->id) ? "limited" : "not limited");
        }
        break;
    case WH_Box:
        if (row != NULL)
        {
            ws.typing = wrs_row_typing(row);
            LbStartNumberInput();
            snprintf(ws.typed, sizeof(ws.typed), "%d", (row->kind == WR_Number) ?
                world_game_rules_number_in(dr(), row->id) : risen_number(row->id));
            lbInkey = KC_UNASSIGNED;
        }
        break;
    case WH_Drop:
        ws.drop_row = (ws.drop_row == h->row) ? -1 : h->row;
        break;
    case WH_DropItem:
        if (row != NULL)
            item_set_how(row->id, h->arg);
        ws.drop_row = -1;
        break;
    case WH_Reset:
        wrs_typing_done(false);
        wrs_reset_tab();
        break;
    case WH_Done:
        wrs_back();
        break;
    default:
        break;
    }
}

TbBool world_rules_screen_input(void)
{
    if (!ws.open)
        return false;
    wrs_layout();
    const int mx = GetMouseX(), my = GetMouseY();
    if (right_button_clicked)
    {
        const struct WrsHit *h=wrs_hit_at(mx,my);
        if (h && h->kind==WH_Box && (is_custom() ? CUSTOM_EDIT+h->arg : wrs_row_typing(&ws.rows[h->row]))!=ws.typing)
        {
            wrs_typing_done(true);
            wrs_click(h);
        }
    }
    if (ws.typing >= 0)
    {
        const TbBool name=ws.typing==CUSTOM_EDIT+CaName;
        const int capacity=name ? sizeof(ws.typed) : ws.typing>=CUSTOM_EDIT ? 6 : ws.typing>=WRS_TYPE_NUM ? 4 : 3;
        if (ui_edit_input(ws.typed,capacity,name ? EditText : EditNumber)) return true;
        if (lbKeyOn[KC_ESCAPE])
        {
            clear_key_pressed(KC_ESCAPE);
            wrs_typing_done(false);
            return true;
        }
        if (lbKeyOn[KC_RETURN] || lbKeyOn[KC_NUMPADENTER])
        {
            clear_key_pressed(KC_RETURN);
            clear_key_pressed(KC_NUMPADENTER);
            wrs_typing_done(true);
            return true;
        }
        if (name) custom_edit_name();
        else ui_edit_number(ws.typed,capacity-1);
    }
    if (lbKeyOn[KC_ESCAPE] || right_button_clicked)
    {
        clear_key_pressed(KC_ESCAPE);
        right_button_clicked = right_button_released = 0;
        if (ws.drop_row >= 0)
            ws.drop_row = -1;
        else
            wrs_back();
        return true;
    }
    if ((wheel_scrolled_up || wheel_scrolled_down) && (ws.drop_row < 0))
    {
        int *first = wrs_first();
        const struct WrsHit *hover=wrs_hit_at(mx,my);
        if (is_custom() && hover && hover->kind==WH_Track) {
            int id=ws.rows[hover->row].id;
            wrs_typing_done(true);
            custom_set(id,setting(id)+(wheel_scrolled_down ? -5 : 5));
        } else *first = max(0, min(ws.max_first, *first + (wheel_scrolled_down ? 1 : -1)));
        wheel_scrolled_up = wheel_scrolled_down = false;
        wrs_layout();
    }
    const TbBool down = (lbDisplay.MLeftButton != 0);
    if (down && !ws.was_down)
    {
        const struct WrsHit *h = wrs_hit_at((float)mx, (float)my);
        if ((ws.drop_row >= 0) && ((h == NULL) || ((h->kind != WH_DropItem) && (h->kind != WH_Drop))))
        {
            /* (a click beside an open list closes it, and does nothing else) */
            ws.drop_row = -1;
            ws.press.kind = WH_None;
            ws.was_down = down;
            left_button_released = left_button_clicked = 0;
            return true;
        }
        if (h != NULL)
            ws.press = *h;
        else
            ws.press.kind = WH_None;
        if ((ws.typing >= 0) && ((h == NULL) || (h->kind != WH_Box) || (h->row < 0) ||
            ((is_custom() ? CUSTOM_EDIT+h->arg : wrs_row_typing(&ws.rows[h->row])) != ws.typing)))
            wrs_typing_done(true);
        if ((h != NULL) && (h->kind == WH_Track))
        {
            ws.drag_row = h->row;
#ifdef KFX_ANDROID
            {
                const int kx = wrs_knob_x(h->row);
                wrs_drag_dx = (kx >= 0) ? kx - mx : 0;
            }
#else
            wrs_drag_dx = 0;
#endif
            wrs_slider_to(h->row, mx + wrs_drag_dx);
        } else if ((h != NULL) && (h->kind == WH_Bar))
        {
            int *first = wrs_first();
            const float H = ws.bar.y1 - ws.bar.y0;
            const float th = fmaxf(30.0f * ws.u, H * (float)ws.shown / (float)max(1, ws.nrows));
            const float ty = ws.bar.y0 + (H - th) * (float)*first / (float)max(1, ws.max_first);
            if (((float)my < ty) || ((float)my >= ty + th))
                *first = max(0, min(ws.max_first, *first + (((float)my < ty) ? -ws.shown : ws.shown)));
            else
            {
                ws.bar_drag = true;
                ws.grab_y = (float)my;
                ws.grab_first = *first;
            }
        }
    }
    if (ws.drag_row >= 0)
    {
        wrs_slider_to(ws.drag_row, mx + wrs_drag_dx);
        if (!down)
        {
            ws.drag_row = -1;
            ws.press.kind = WH_None;
        }
    }
    if (ws.bar_drag)
    {
        const float H = ws.bar.y1 - ws.bar.y0;
        const float th = fmaxf(30.0f * ws.u, H * (float)ws.shown / (float)max(1, ws.nrows));
        const float track = H - th;
        if (track > 1.0f)
            *wrs_first() = max(0, min(ws.max_first, ws.grab_first + (int)floorf(((float)my - ws.grab_y) / track *
                (float)ws.max_first + 0.5f)));
        if (!down)
        {
            ws.bar_drag = false;
            ws.press.kind = WH_None;
        }
    }
    ws.was_down = down;
    if (left_button_released)
    {
        left_button_released = 0;
        const struct WrsHit *h = wrs_hit_at((float)mx, (float)my);
        if ((h != NULL) && (ws.press.kind == h->kind) && (ws.press.row == h->row) && (ws.press.arg == h->arg) &&
            (h->kind != WH_Track) && (h->kind != WH_Bar) && (h->kind != WH_Row))
            wrs_click(h);
        ws.press.kind = WH_None;
    }
    left_button_clicked = 0;
    right_button_released = right_button_clicked = 0;
    return true;
}

/******************************************************************************/

void world_rules_screen_open(void)
{
    memset(ws.first, 0, sizeof(ws.first));
    ws.page = WrsP_Rules;
    ws.tab[0] = WgrT_General;
    ws.tab[1] = 0;
    ws.forced_tip_row = -1;
    wrs_reset_input();
    ws.open = true;
    SYNCLOG("Game Rules: opened (%s)", world_game_rules_is_default(dr()) ? "Endless Keeper's own" : "changed");
}

void world_rules_screen_close(void)
{
    if (!ws.open)
        return;
    wrs_typing_done(true);
    wrs_reset_input();
    custom_map_close();
    ws.open = false;
    um_host_forget(&wrs_host);
    um_host_forget(&wrs_tip_host);
    char text[2 * sizeof(struct WorldGameRules) + 8];
    world_game_rules_to_text(dr(), text, sizeof(text));
    SYNCLOG("Game Rules: closed (%s)", world_game_rules_is_default(dr()) ? "Endless Keeper's own" : text);
}

TbBool world_rules_screen_is_open(void)
{
    return ws.open;
}

TbBool world_rules_screen_swipe_at(long x, long y)
{
    if (!ws.open || (ws.drop_row >= 0))
        return false;
    const struct WrsHit *h = wrs_hit_at((float)x, (float)y);
    return (h == NULL) || ((h->kind != WH_Track) && (h->kind != WH_Bar)); /* (a slider and the bar drag) */
}

void world_rules_screen_draw(void)
{
    if (ws.open)
    {
        wrs_layout();
        const int mx = GetMouseX(), my = GetMouseY();
        advance_meter();
        if (ws.page==WrsP_Map) custom_preview_step();
        wrs_hover(mx, my);
        const unsigned short flags = RendererGetDrawFlags();
        if (front_main_modern())
            wrs_paint(mx, my);
        else
        {
            RendererSetDrawFlags(0);
            wrs_classic(mx, my);
        }
        wrs_tip();
        RendererSetDrawFlags(flags);
    } else if (frontend_menu_state==FeSt_SP_CREATE && wrs_in(&custom.meter,GetMouseX(),GetMouseY())) {
        if (ws.tip_kind!=5) {
            wrs_reset_input();
            ws.tip_kind=5;
            ws.tip_since=LbTimerClock();
        }
        ws.tip_r=custom.meter;
        ws.u=fmaxf(.55f,fminf(MyScreenWidth/1920.f,MyScreenHeight/1080.f));
        ws.safe=ws.win=wrs_rect(0,0,MyScreenWidth,MyScreenHeight);
        wrs_tip();
    } else ws.tip_kind=0;
    if (wrs_shot_name[0] != '\0')
    {
        take_screenshot(wrs_shot_name);
        wrs_shot_name[0] = '\0';
    }
}

/******************************************************************************/
/* Test hook KFX_RULES_SCREEN: steps one every 0.7 s from the main menu (docs/test-settings.md) */

void world_rules_screen_test_tick(void)
{
    static const char *steps = NULL;
    static TbBool read = false;
    static unsigned long next_at = 0;
    static int shots = 0;
    static TbBool fast=false;
    if (!read)
    {
        steps = getenv("KFX_RULES_SCREEN");
        if (steps && *steps=='!') {fast=true; steps++;}
        read = true;
        next_at = (unsigned long)LbTimerClock() + 1500UL;
    }
    if ((steps == NULL) || (*steps == '\0'))
        return;
    const unsigned long now = (unsigned long)LbTimerClock();
    if (now < next_at)
        return;
    const char op = *steps;
    if ((op == 'f') && (frontend_menu_state != FeSt_MAIN_MENU))
        return;
    if ((op != 'f') && (op != 'w') && (op != 'q') && (op != 'k') && (op != 'v') && (op != 'p') && (op != 'P') && !ws.open && (op != 'o'))
        return;
    if ((op == 'o') && (frontend_menu_state != FeSt_SP_CREATE))
        return;
    const char *arg = steps + 1;
    const char *comma = strchr(steps, ',');
    char a[64];
    snprintf(a, sizeof(a), "%.*s", (int)((comma != NULL) ? (size_t)(comma - arg) : strlen(arg)), arg);
    steps = (comma != NULL) ? comma + 1 : "";
    next_at = now + (fast ? 70UL : 700UL);
    SYNCLOG("Game Rules test: step %c%s", op, a);
    if (ws.open)
        wrs_layout();
    switch (op)
    {
    case 'f':
        front_main_open_create_world();
        break;
    case 'o':
        world_rules_screen_open();
        break;
    case 'g':
    {
        /* g<page>.<tab> */
        const int pg = atoi(a);
        const char *dot = strchr(a, '.');
        if (pg>=WrsP_Custom && pg<=WrsP_Map && !is_custom()) world_customize_open(false);
        if (pg==WrsP_Map && ws.page!=WrsP_Map) custom.previous=ws.page;
        else custom_map_close();
        wrs_go((pg>=0 && pg<=WrsP_Map) ? pg : WrsP_Rules, (dot != NULL) ? atoi(dot + 1) : 0);
        break;
    }
    case 't':
        ws.forced_tip_row = (a[0] != '\0') ? atoi(a) : -1;
        break;
    case 'd':
        *wrs_first() = atoi(a);
        break;
    case 'l':
        ws.drop_row = atoi(a);
        break;
    case 'c':
    {
        /* c<row>: open a link or flip the row's switch (a rule's toggle or choice: the next choice; the Risen: limited or not; an
           item: available or not), whether or not the row is in view */
        const int r = atoi(a);
        if (ws.page==WrsP_Types && ws.tab[ws.page]==PresetsTab) {
            /* Exercise the actual preset buttons by their visible order. */
            for (int i=0;i<ws.nhit;i++)
                if (ws.hit[i].kind==WH_Action && ws.hit[i].arg>=CaSlot &&
                    ws.hit[i].arg<=CaPaste && ws.hit[i].arg-CaSlot==r) {
                    wrs_click(&ws.hit[i]);
                    break;
                }
            break;
        }
        if ((r < 0) || (r >= ws.nrows))
            break;
        struct WrsHit h = {{0, 0, 0, 0}, WH_None, (short)r, 0};
        if (is_custom()) {
            h.arg=ws.rows[r].id;
            if (h.arg==WoGemMode) {h.kind=WH_DropItem; h.arg=!setting(WoGemMode);}
            else h.kind=WH_Action;
            wrs_click(&h);
            break;
        }
        h.kind = (ws.rows[r].kind == WR_Rule) ? WH_Value : (ws.rows[r].kind == WR_Link) ? WH_Link : WH_Switch;
        if ((ws.rows[r].kind == WR_Rule) && (world_game_rules_info(ws.rows[r].id)->kind == WgrK_Slider))
            rule_set(ws.rows[r].id, rule_get(ws.rows[r].id) + 1);
        else
            wrs_click(&h);
        break;
    }
    case 'h':
    {
        /* h<row>=<how>: an item's Options (0 Endless default, 1 Unlocked, 2 Researched) */
        const int r = atoi(a);
        const char *eq = strchr(a, '=');
        if ((eq != NULL) && (r >= 0) && (r < ws.nrows) && (ws.rows[r].kind == WR_Item))
            item_set_how(ws.rows[r].id, atoi(eq + 1));
        break;
    }
    case 'n':
    {
        /* n<row>=<number>: a Risen limit's number, or a number rule's (the creature cap, its portals') */
        const int r = atoi(a);
        const char *eq = strchr(a, '=');
        if (eq && r>=0 && r<ws.nrows && ws.rows[r].kind==WR_Custom && ws.rows[r].id<WoCount) {
            custom_set(ws.rows[r].id,atoi(eq+1));
            if (ws.rows[r].id==WoGemMode && strchr(eq,'.')) {
                custom_set(WoFirst,atoi(eq+1));
                custom_set(WoLast,atoi(strchr(eq,'.')+1));
            }
        } else if ((eq != NULL) && (r >= 0) && (r < ws.nrows) && (ws.rows[r].kind == WR_Risen))
            risen_set_number(ws.rows[r].id, atoi(eq + 1));
        else if ((eq != NULL) && (r >= 0) && (r < ws.nrows) && (ws.rows[r].kind == WR_Number))
        {
            world_game_rules_set_number(dr(), ws.rows[r].id, atoi(eq + 1));
            SYNCLOG("Game Rules: %s %d", world_game_rules_number_label(ws.rows[r].id),
                world_game_rules_number_in(dr(), ws.rows[r].id));
        }
        break;
    }
    case 'k':
        /* k<n>: Create World's n-th button clicked (front_main_test_step; the screen closed first: 'x') */
        front_main_test_step('k', atoi(a));
        break;
    case 's':
    {
        /* s<row>=<choice>: a rule's choice (a slider's step) */
        const int r = atoi(a);
        const char *eq = strchr(a, '=');
        if ((eq != NULL) && (r >= 0) && (r < ws.nrows) && (ws.rows[r].kind == WR_Rule))
            rule_set(ws.rows[r].id, atoi(eq + 1));
        break;
    }
    case 'r':
        wrs_reset_tab();
        break;
    case 'a': world_rules_screen_close(); break;
    case 'P':
        snprintf(wrs_shot_name,sizeof(wrs_shot_name),"scrshots/world_setup_%d.png",shots++);
        break;
    case 'p':
        snprintf(wrs_shot_name, sizeof(wrs_shot_name), "scrshots/gamerules_%d.png", shots++);
        break;
    case 'x':
        wrs_back();
        break;
    case 'v':
    {
        SYNCLOG("World setup test: difficulty %d",world_difficulty_score());
        char text[2 * sizeof(struct WorldGameRules) + 8];
        world_game_rules_to_text(dr(), text, sizeof(text));
        SYNCLOG("Game Rules test: the draft %s (%s)", text, world_game_rules_is_default(dr()) ? "default" : "changed");
        break;
    }
    case 'w':
        next_at = now + (unsigned long)max(0, atoi(a));
        break;
    case 'q':
        quit_game = 1;
        exit_keeper = 1;
        break;
    default:
        break;
    }
}

/** Touch: a slider or the scroll bar at the point (world_rules_screen.h). */
TbBool world_rules_screen_drag_at(long x, long y)
{
    if (!ws.open || (ws.drop_row >= 0))
        return false;
    const struct WrsHit *h = wrs_hit_at((float)x, (float)y);
    return (h != NULL) && ((h->kind == WH_Track) || (h->kind == WH_Bar));
}
