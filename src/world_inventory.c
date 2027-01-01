/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_inventory.c
 *     Endless Keeper: the Keepsakes Inventory (2026-12-15), the keeper's machine.
 * @par Comment:
 *     The user: "Implement a new panel called "Inventory". This panel is accessible through the treasury ... The panel
 *     contains slots. Each row has 8 slots. Make the slots a simple square with rounded corners ... For a total of 40
 *     slots. Make the panel the size of the Library one. If the slots do not fit all in, include a scroll bar and scroll
 *     wheel function when the mouse is over the list." Filters (sorts): New, Old, Grade, A - Z, Z - A. New gems sparkle
 *     with the World Boss's "ready" stars; gems can be highlighted; a gem's description shows after 1.5 seconds on it;
 *     Destroy (greyed out with none highlighted) and Close. Each gem shows how many attributes it gives in Roman
 *     numerals at its slot's top right (the user: "Give the Gems a greek number based on the amount of attributes it
 *     offers on the top right corner. Only visible on the Inventory panel.").
 *     The gems are the world's state (game.world_keepsakes[keeper][slot], world_keepsake.c, saved with the world): this
 *     draws this machine's keeper's and sends Destroy and "seen" as PckA_WorldKeepsake. Destroy asks first ("Destroy 2
 *     Keepsakes for good?" Confirm / Cancel, as the main menu's Delete asks) and waits for the answer with no time limit
 *     (the user: "Dont set a count. Just confirmation."): a gem is gone for good.
 *     A creature's Attunement page (world_creature_window.c) opens it over the creature window to choose a gem for an
 *     empty slot (the user: "When Player clicks the slot, the treasury inventory opens on top of the current window.
 *     Selecting a Gem here, makes a "Slot" button appear in the bottom."): one gem at a time is highlighted; Slot sends
 *     it (PckA_WorldKeepsake, WksPk_Slot) and closes, Cancel closes. While it chooses, the window under it waits.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_text.h"
#include "world_inventory.h"
#include "world_touch.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bflib_basics.h"
#include "bflib_datetm.h"
#include "bflib_mouse.h"
#include "bflib_keybrd.h"
#include "bflib_planar.h"
#include "bflib_sprite.h"
#include "bflib_video.h"
#include "bflib_vidraw.h"
#include "kjm_input.h"
#include "custom_sprites.h"
#include "sprites.h"
#include "game_legacy.h"
#include "player_data.h"
#include "packets.h"
#include "net_state.h"
#include "local_camera.h"
#include "front_simple.h"
#include "frontend.h"
#include "gui_frontmenu.h"
#include "config.h"
#include "config_keeperfx.h"
#include "engine_redraw.h"
#include "ui_paint.h"
#include "ui_molten.h"
#include "ui_safe_area.h"
#include "world_stream.h"
#include "world_keepsake.h"
#include "world_level_window.h"
#include "world_keeper_panel.h"
#include "world_pentagram_screen.h"
#include "world_social_screen.h"
#include "world_side_panel.h"
#include "world_creature_window.h"
#include "world_game_menu.h"
#include "gui_draw.h"
#include "world_pngsprite.h"
#include "thing_data.h"
#include "thing_stats.h"
#include "keeperfx.hpp"
#include "world_hellhound.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif

/* the panel in its own units: the Library's window's size (world_level_window.c at its usual cell) */
#define IV_W 808.0f
#define IV_H 514.0f
#define IV_COLS 8
#define IV_ROWS (max(IV_VIS,(iv_n+IV_COLS-1)/IV_COLS))
#define IV_VIS 3                         /* rows shown: the rest by the scroll bar and the wheel */
#define IV_S 78.0f                       /* a slot */
#define IV_G 12.0f                       /* between slots */
#define IV_GX 36.0f                      /* the grid's top left */
#define IV_GY 150.0f
#define IV_GW (IV_COLS * IV_S + (IV_COLS - 1) * IV_G)
#define IV_GH (IV_VIS * IV_S + (IV_VIS - 1) * IV_G)
#define IV_BAR_X (IV_GX + IV_GW + 14.0f) /* the scroll bar */
#define IV_BAR_W 14.0f
#define IV_SORT_X 92.0f                  /* the sort drop-down's button */
#define IV_SORT_Y 90.0f
#define IV_SORT_W 190.0f
#define IV_SORT_H 34.0f
#define IV_LIST_Y (IV_SORT_Y + IV_SORT_H + 2.0f) /* its list, over the grid when open */
#define IV_LIST_ROW 32.0f
#define IV_LIST_H (IV_LIST_ROW * (float)IvS_Count)
#define IV_HINT_Y 414.0f
#define IV_BTN_Y 446.0f
#define IV_BTN_W 150.0f
#define IV_BTN_H 44.0f
#define IV_DESTROY_X (IV_W / 2.0f - 10.0f - IV_BTN_W)
#define IV_CLOSE_X (IV_W / 2.0f + 10.0f)
#define IV_TIP_MS (world_touch_enabled() ? 500UL : 1500UL)                   /* the description shows after this long on a gem */

enum IvSort { IvS_New = 0, IvS_Old, IvS_Grade, IvS_Colour, IvS_Attributes, IvS_Favourite, IvS_AZ, IvS_ZA, IvS_Count };
static const char *const iv_sort_label[IvS_Count] = {"New", "Old", "Grade", "Colour", "Attributes", "Favourite", "A - Z", "Z - A"};

/* (the list's rows last: over all else when it is open) */
enum IvBtn { IvB_Panel = 0, IvB_Sort, IvB_Grid, IvB_Bar, IvB_Destroy, IvB_Close, IvB_Prev, IvB_Filter, IvB_Next, IvB_Fav, IvB_Lock, IvB_List, IvB_Row0,
    IvB_RowLast = IvB_Row0 + IvS_Count - 1, IvB_Count };

static TbBool iv_on;
static int iv_filter,iv_anchor=-1;
static const int iv_tool_x[]={292,330,501,540,662};
static const int iv_tool_w[]={34,167,34,116,111};
static int iv_sort = IvS_New;
static TbBool iv_dd_open;                  /* the Sort drop-down's list is open */
static int iv_first;                       /* the top row shown */
static uint32_t iv_sel[WKS_SLOTS];          /* the highlighted gems' ids by their slot (0: none) */
static int iv_rect[IvB_Count][4];          /* on the screen this frame (x, y, w, h; w 0: none) */
static float iv_u = 1.0f;
static int iv_x, iv_y;                     /* the panel's top left on the screen */
static int iv_order[WKS_SLOTS], iv_n;      /* the slots with gems, in the order shown */
static int iv_tip_slot = -1;               /* the slot under the pointer, since when */
static uint32_t iv_tip_id;
static unsigned long iv_tip_since;
static TbBool iv_asking;                   /* Destroy asked "for good?": Confirm / Cancel till answered */
/* choosing a gem for a creature's slot (its Attunement page): over the creature window, Slot and Cancel */
static TbBool iv_pick;
static ThingIndex iv_pick_thing;
static GameTurn iv_pick_born;
static int iv_pick_slot = -1;
static TbBool iv_bar_drag, iv_was_down;
static float iv_grab_y;
static int iv_grab_first;
static struct UmHost iv_host, iv_tip_host, iv_star_host;
static unsigned char *iv_star_px[8];       /* the game's sparkle (its eight frames) as pictures, for the stars' layer */
static int iv_star_w[8], iv_star_h[8];
static TbBool iv_star_tried;
/* the gems' pictures: the floor diamond (the same model and colours) rendered from 18 degrees above its side, by its
   colour (fxdata/ui_icons/Keepsakes/<model stem>.png, cropped), and each shrunk to the size drawn */
static unsigned char *iv_pic_px[WKS_COLOURS], *iv_pic_small[WKS_COLOURS];
static int iv_pic_w[WKS_COLOURS], iv_pic_h[WKS_COLOURS], iv_pic_sw[WKS_COLOURS], iv_pic_sh[WKS_COLOURS];
static TbBool iv_pic_tried[WKS_COLOURS];

/******************************************************************************/

static const struct WorldKeepsakeGem *iv_gems(void)
{
    const PlayerNumber me = my_player_number;
    if ((me < 0) || (me >= PLAYERS_MAX))
        return NULL;
    return game.world_keepsakes[me];
}

static TbBool iv_in(int b)
{
    const int *r = iv_rect[b];
    const int mx = GetMouseX(), my = GetMouseY();
    return (r[2] > 0) && (mx >= r[0]) && (mx < r[0] + r[2]) && (my >= r[1]) && (my < r[1] + r[3]);
}

static void iv_set(int b, float rx, float ry, float rw, float rh)
{
    iv_rect[b][0] = iv_x + (int)(rx * iv_u);
    iv_rect[b][1] = iv_y + (int)(ry * iv_u);
    iv_rect[b][2] = (int)(rw * iv_u);
    iv_rect[b][3] = (int)(rh * iv_u);
}

TbBool world_inventory_open(void)
{
    return iv_on;
}

TbBool world_inventory_mouse_over(void)
{
    return iv_on && (iv_pick || iv_in(IvB_Panel)); /* (choosing a gem: the whole screen is its till it closes) */
}

TbBool world_inventory_list_at(long x, long y)
{
    const int *grid = iv_rect[IvB_Grid];
    return iv_on && !iv_dd_open && !iv_asking && x >= grid[0] && x < grid[0]+grid[2] && y >= grid[1] && y < grid[1]+grid[3];
}

void world_inventory_list_scroll(int rows)
{
    if (iv_on && !iv_dd_open && !iv_asking)
        iv_first = max(0, min(iv_first + rows, IV_ROWS - IV_VIS));
}

void world_inventory_show(void)
{
    if (!world_endless_active() || netstate_dedicated() || (iv_gems() == NULL))
        return;
    /* one window in the middle of the view at a time */
    if (world_level_window_open())
        world_level_window_close();
    if (world_keeper_panel_open())
        world_keeper_panel_close();
    if (menu_is_active(GMnu_CREATURE_WINDOW))
        turn_off_menu(GMnu_CREATURE_WINDOW);
    iv_filter=iv_first=0;
    iv_anchor=-1;
    iv_on = true;
    iv_pick = false;
    iv_pick_slot = -1;
    iv_dd_open = false;
    memset(iv_sel, 0, sizeof(iv_sel));
    iv_tip_slot = -1;
    iv_asking = false;
    iv_bar_drag = false;
    SYNCLOG("Keepsakes: the Inventory opens (%d gems)", world_keepsake_count(my_player_number));
}

void world_inventory_pick(const struct Thing *creatng, int cslot)
{
    if (!world_endless_active() || netstate_dedicated() || (iv_gems() == NULL) || (creatng == NULL) ||
        (creatng->class_id != TCls_Creature) || (cslot < 0) || (cslot >= WKS_WORN_SLOTS))
        return;
    if (world_level_window_open())
        world_level_window_close();
    if (world_keeper_panel_open())
        world_keeper_panel_close();
    iv_filter=iv_first=0;
    iv_anchor=-1;
    iv_on = true;
    iv_pick = true;
    iv_pick_thing = creatng->index;
    iv_pick_born = creatng->creation_turn;
    iv_pick_slot = cslot;
    iv_dd_open = false;
    memset(iv_sel, 0, sizeof(iv_sel));
    iv_tip_slot = -1;
    iv_asking = false;
    iv_bar_drag = false;
    SYNCLOG("Keepsakes: the Inventory opens to choose a gem for %s index %d, slot %d (%d gems)", thing_model_name(creatng),
        (int)creatng->index, cslot + 1, world_keepsake_count(my_player_number));
}

TbBool world_inventory_modal(void)
{
    return iv_on && iv_pick;
}

/** The creature a gem is being chosen for (NULL: none, or it is gone). */
static struct Thing *iv_pick_creature(void)
{
    if (!iv_pick)
        return NULL;
    struct Thing *thing = thing_get(iv_pick_thing);
    if (!thing_exists(thing) || (thing->class_id != TCls_Creature) || (thing->creation_turn != iv_pick_born))
        return NULL;
    return thing;
}

int world_inventory_pick_slot(const struct Thing *creatng)
{
    if (!iv_on || !iv_pick || (creatng == NULL) || (creatng->index != iv_pick_thing) || (creatng->creation_turn != iv_pick_born))
        return -1;
    return iv_pick_slot;
}

void world_inventory_close(void)
{
    if (!iv_on)
        return;
    iv_on = false;
    iv_pick = false;
    iv_pick_slot = -1;
    iv_dd_open = false;
    memset(iv_rect, 0, sizeof(iv_rect));
    iv_tip_slot = -1;
    iv_bar_drag = false;
    /* Slot and Seen share one packet action. Leave Slot intact and remember the
       last gem here so a delivery before the next free packet stays new. */
    if (iv_gems() != NULL)
        local_state.inventory_seen_through = game.world_keepsake_found[my_player_number];
    SYNCLOG("Keepsakes: the Inventory closes");
}

void world_inventory_send_seen(void)
{
    const uint32_t through = local_state.inventory_seen_through;
    local_state.inventory_seen_through = 0;
    const struct WorldKeepsakeGem *gems = iv_gems();
    uint64_t seen = 0;
    for (int i = 0; (gems != NULL) && (i < WKS_SLOTS); i++)
        if ((gems[i].grade != 0) && (gems[i].id <= through) && ((gems[i].flags & WKSF_New) != 0))
            seen |= (uint64_t)1 << i;
    if (seen != 0)
        set_players_packet_action(get_my_player(), PckA_WorldKeepsake, (uint32_t)(seen & 0xFFFFFFFFu),
            ((uint32_t)WksPk_Seen << 24) | (uint32_t)((seen >> 32) & 0xFFFFFFu), 0, 0);
}

/******************************************************************************/
/* The order */

static int iv_sort_mode;
static char iv_names[WKS_SLOTS][192];

static int iv_cmp(const void *a, const void *b)
{
    const struct WorldKeepsakeGem *gems = iv_gems();
    const int i = *(const int *)a, j = *(const int *)b;
    const struct WorldKeepsakeGem *g = &gems[i], *h = &gems[j];
    int r = 0;
    switch (iv_sort_mode)
    {
    case IvS_Old: r = (g->id < h->id) ? -1 : (g->id > h->id) ? 1 : 0; break;
    case IvS_Grade: r = (int)h->grade - (int)g->grade; break;
    case IvS_Attributes: r=world_keepsake_attr_count(h)-world_keepsake_attr_count(g); break;
    case IvS_Favourite: r=(h->flags&WKSF_Favourite)-(g->flags&WKSF_Favourite); break;
    case IvS_Colour: r=strcmp(world_text(world_keepsake_grade_colour_name(g->grade)),world_text(world_keepsake_grade_colour_name(h->grade))); break;
    case IvS_AZ: r = strcmp(iv_names[i], iv_names[j]); break;
    case IvS_ZA: r = strcmp(iv_names[j], iv_names[i]); break;
    default: break;
    }
    if (r == 0)
        r = (g->id > h->id) ? -1 : (g->id < h->id) ? 1 : 0; /* (else the newest first) */
    return r;
}

static void iv_make_order(void)
{
    const struct WorldKeepsakeGem *gems = iv_gems();
    iv_n = 0;
    if (gems == NULL)
        return;
    for (int i = 0; i < WKS_SLOTS; i++)
    {
        if (!world_keepsake_matches(&gems[i],iv_filter))
        {
            iv_sel[i] = 0;
            continue;
        }
        if (iv_sel[i] != gems[i].id)
            iv_sel[i] = 0; /* (another gem in that slot now: not highlighted) */
        world_keepsake_display_name(&gems[i], iv_names[i], sizeof(iv_names[i]));
        iv_order[iv_n++] = i;
    }
    iv_sort_mode = iv_sort;
    qsort(iv_order, (size_t)iv_n, sizeof(iv_order[0]), iv_cmp);
}

static int iv_selected(void)
{
    int n = 0;
    for (int i = 0; i < WKS_SLOTS; i++)
        n += (iv_sel[i] != 0);
    return n;
}

static TbBool iv_locked(void)
{
    if (!hh_local_allows(HH_Overseer)) return true;
    const struct WorldKeepsakeGem *g=iv_gems();
    for (int i=0;g && i<WKS_SLOTS;i++) if (iv_sel[i] && (g[i].flags&WKSF_Locked)) return true;
    return false;
}

static int iv_single(void)
{
    if (iv_selected()==1)
        for (int i=0;i<WKS_SLOTS;i++) if (iv_sel[i]) return i;
    return -1;
}

static const char *iv_tool(int b)
{
    switch (b) {
    case IvB_Prev: return "<";
    case IvB_Next: return ">";
    case IvB_Fav: return world_text("Favourite");
    case IvB_Lock: return iv_single()>=0 && (iv_gems()[iv_single()].flags&WKSF_Locked) ? world_text("Unlock") : world_text("Lock");
    default: return world_keepsake_filter_name(iv_filter);
    }
}

static TbBool iv_tool_lit(int b)
{
    if (b==IvB_Filter) return iv_filter!=0;
    if (b<IvB_Fav || iv_single()<0) return false;
    return (iv_gems()[iv_single()].flags & (b==IvB_Fav ? WKSF_Favourite : WKSF_Locked))!=0;
}

static const char *iv_mark(const struct WorldKeepsakeGem *g)
{
    if (g->flags&WKSF_Locked) return (g->flags&WKSF_Favourite) ? "* #" : "#";
    return (g->flags&WKSF_Favourite) ? "*" : "";
}

static TbBool iv_tool_click(int b)
{
    if (b<IvB_Prev || b>IvB_Lock) return false;
    iv_asking=false;
    if (b>=IvB_Fav) {
        if (!hh_try_local(HH_Overseer)) return true;
        int i=iv_single();
        if (i>=0)
            set_players_packet_action(get_my_player(),PckA_WorldKeepsake,iv_sel[i],
                ((uint32_t)(b==IvB_Fav ? WksPk_Favourite : WksPk_Lock)<<24)|i,0,0);
    } else {
        if (b==IvB_Filter) iv_filter=0;
        else for (int j=0;j<WKS_FILTER_COUNT;j++) {
            iv_filter=(iv_filter+WKS_FILTER_COUNT+(b==IvB_Prev ? -1 : 1))%WKS_FILTER_COUNT;
            if (!iv_filter) break;
            int k=0;
            while (k<WKS_SLOTS && !world_keepsake_matches(&iv_gems()[k],iv_filter)) k++;
            if (k<WKS_SLOTS) break;
        }
        iv_first=0;
        iv_anchor=-1;
        memset(iv_sel,0,sizeof(iv_sel));
    }
    return true;
}

/** The slot of the gem shown at the pointer (-1: none); its place in the grid in *cell. */
static int iv_slot_at_pointer(int *cell)
{
    *cell = -1;
    if (!iv_in(IvB_Grid) || (iv_dd_open && iv_in(IvB_List)))
        return -1;
    const float fx = ((float)(GetMouseX() - iv_x) / iv_u) - IV_GX, fy = ((float)(GetMouseY() - iv_y) / iv_u) - IV_GY;
    const int col = (int)floorf(fx / (IV_S + IV_G)), row = (int)floorf(fy / (IV_S + IV_G));
    if ((col < 0) || (col >= IV_COLS) || (row < 0) || (row >= IV_VIS))
        return -1;
    if ((fx - (float)col * (IV_S + IV_G) > IV_S) || (fy - (float)row * (IV_S + IV_G) > IV_S))
        return -1; /* (between slots) */
    const int k = (iv_first + row) * IV_COLS + col;
    *cell = k;
    return (k < iv_n) ? iv_order[k] : -1;
}

/******************************************************************************/
/* The pictures */

static void iv_stars_load(void)
{
    if (iv_star_tried || (engine_palette == NULL))
        return;
    iv_star_tried = true;
    for (int k = 0; k < 8; k++)
    {
        const struct TbSprite *spr = get_button_sprite(GBS_guisymbols_new_function_1 + k);
        if ((spr == NULL) || (spr->SWidth == 0) || (spr->SHeight == 0))
            continue;
        iv_star_px[k] = (unsigned char *)calloc((size_t)spr->SWidth * spr->SHeight, 4);
        if (iv_star_px[k] == NULL)
            continue;
        ui_sprite_rgba(spr, engine_palette, iv_star_px[k]);
        iv_star_w[k] = spr->SWidth;
        iv_star_h[k] = spr->SHeight;
    }
}

/** The sparkle's frame now (ten a second, the game's own spangle's pace). */
static int iv_star_frame(void)
{
    return (int)((LbTimerClock() / 100) & 7);
}

static UiColour iv_shade(const float rgb[3], float k, int alpha)
{
    float c[3];
    for (int i = 0; i < 3; i++)
    {
        const float v = (k <= 1.0f) ? rgb[i] * k : rgb[i] + (1.0f - rgb[i]) * min(1.0f, (k - 1.0f) * 2.0f);
        c[i] = max(0.0f, min(1.0f, v));
    }
    return UIC((int)(c[0] * 255.0f + 0.5f), (int)(c[1] * 255.0f + 0.5f), (int)(c[2] * 255.0f + 0.5f), alpha);
}

static void iv_facet(struct UiCanvas *c, float cx, float cy, float s, const float *p, int n, UiColour col)
{
    float xy[16];
    for (int i = 0; i < n; i++)
    {
        xy[2 * i] = cx + p[2 * i] * s;
        xy[2 * i + 1] = cy + p[2 * i + 1] * s;
    }
    const int counts[1] = {n};
    ui_fill_path(c, xy, counts, 1, col);
}

/** A cut gem drawn flat, `s` pixels across, in a grade's colour (when its picture is missing). */
static void iv_gem_flat(struct UiCanvas *c, float cx, float cy, float s, int grade)
{
    float rgb[3];
    world_keepsake_glow_rgb(world_keepsake_grade_colour(grade), rgb);
    if (grade == WKS_GRADE_CURSED)
        rgb[0] = 0.22f, rgb[1] = 0.18f, rgb[2] = 0.24f;
    /* the table's ends A B, the girdle's ends D C, the girdle under the table M1 M2, the point P */
    static const float outline[] = {-0.20f, -0.31f, 0.20f, -0.31f, 0.44f, -0.09f, 0.0f, 0.38f, -0.44f, -0.09f};
    static const float crown_l[] = {-0.18f, -0.28f, -0.13f, -0.08f, -0.40f, -0.08f};
    static const float table[] = {-0.18f, -0.28f, 0.18f, -0.28f, 0.13f, -0.08f, -0.13f, -0.08f};
    static const float crown_r[] = {0.18f, -0.28f, 0.40f, -0.08f, 0.13f, -0.08f};
    static const float pav_l[] = {-0.40f, -0.08f, -0.13f, -0.08f, 0.0f, 0.34f};
    static const float pav_m[] = {-0.13f, -0.08f, 0.13f, -0.08f, 0.0f, 0.34f};
    static const float pav_r[] = {0.13f, -0.08f, 0.40f, -0.08f, 0.0f, 0.34f};
    static const float glint[] = {-0.13f, -0.26f, -0.03f, -0.26f, -0.10f, -0.14f};
    iv_facet(c, cx, cy + s * 0.02f, s, outline, 5, UIC(10, 6, 5, 190));
    iv_facet(c, cx, cy, s, crown_l, 3, iv_shade(rgb, 0.85f, 255));
    iv_facet(c, cx, cy, s, table, 4, iv_shade(rgb, 1.25f, 255));
    iv_facet(c, cx, cy, s, crown_r, 3, iv_shade(rgb, 0.70f, 255));
    iv_facet(c, cx, cy, s, pav_l, 3, iv_shade(rgb, 0.60f, 255));
    iv_facet(c, cx, cy, s, pav_m, 3, iv_shade(rgb, 0.88f, 255));
    iv_facet(c, cx, cy, s, pav_r, 3, iv_shade(rgb, 0.45f, 255));
    iv_facet(c, cx, cy, s, glint, 3, UIC(255, 255, 255, 170));
}


/* Load just the colours in use. Grades VIII and IX tint the same cropped
   clear diamond. Keep that source untouched for Grade I and both UIs. */
static void iv_pic_load(int k)
{
    if (iv_pic_tried[k])
        return;
    iv_pic_tried[k] = true;
    if (k < 8)
    {
        char rel[96];
        snprintf(rel, sizeof(rel), "ui_icons/Keepsakes/%s.png", world_keepsake_model_stem(k));
        iv_pic_px[k] = world_png_rgba_read(prepare_file_path(FGrp_FxData, rel), &iv_pic_w[k], &iv_pic_h[k]);
        if (iv_pic_px[k] == NULL)
            SYNCLOG("Keepsakes: no picture fxdata/%s (the Inventory draws that colour flat)", rel);
        return;
    }
    iv_pic_load(0);
    if (!iv_pic_px[0])
        return;
    const int w = iv_pic_w[0], h = iv_pic_h[0];
    unsigned char *out = malloc((size_t)w * h * 4);
    if (!out)
        return;
    memcpy(out, iv_pic_px[0], (size_t)w * h * 4);
    iv_pic_px[k] = out;
    iv_pic_w[k] = w;
    iv_pic_h[k] = h;
    if (k == 8)
    {
        for (int i = 0; i < w*h; ++i)
            out[i*4] = (unsigned char)(out[i*4] * 0.09f);
        return;
    }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            unsigned char *px = out + (y*w+x)*4;
            const float hue = 6.28f * ((float)x / w + 0.3f * y / h);
            for (int j = 0; j < 3; ++j)
                px[j] = (unsigned char)(px[j] * (0.68f + 0.32f * cosf(hue - 2.0944f*j)));
        }
}

/** A picture shrunk to dw x dh by averaging its pixels (weighed by their alpha; straight alpha in and out): ui_image
 *  takes the nearest pixel, which would make a picture a fifth its size jagged. Larger than it is: the nearest. */
static unsigned char *iv_shrink(const unsigned char *src, int sw, int sh, int dw, int dh)
{
    unsigned char *out = (unsigned char *)calloc((size_t)dw * (size_t)dh, 4);
    if (out == NULL)
        return NULL;
    for (int y = 0; y < dh; y++)
    {
        const int sy0 = (int)((int64_t)y * sh / dh), sy1 = max(sy0 + 1, (int)((int64_t)(y + 1) * sh / dh));
        for (int x = 0; x < dw; x++)
        {
            const int sx0 = (int)((int64_t)x * sw / dw), sx1 = max(sx0 + 1, (int)((int64_t)(x + 1) * sw / dw));
            // A 1024px override shrunk to a tiny slot can exceed 32-bit colour sums.
            uint64_t r = 0, g = 0, b = 0;
            uint32_t a = 0, n = 0;
            for (int yy = sy0; yy < min(sy1, sh); yy++)
                for (int xx = sx0; xx < min(sx1, sw); xx++)
                {
                    const unsigned char *q = src + ((size_t)yy * (size_t)sw + (size_t)xx) * 4;
                    r += (uint32_t)q[0] * q[3];
                    g += (uint32_t)q[1] * q[3];
                    b += (uint32_t)q[2] * q[3];
                    a += q[3];
                    n++;
                }
            unsigned char *o = out + ((size_t)y * (size_t)dw + (size_t)x) * 4;
            if ((a == 0) || (n == 0))
                continue;
            o[0] = (unsigned char)(r / a);
            o[1] = (unsigned char)(g / a);
            o[2] = (unsigned char)(b / a);
            o[3] = (unsigned char)(a / n);
        }
    }
    return out;
}

/** A Keepsake's picture in a slot: its diamond as it lies on the floor (the same model in its grade's colour), `s`
 *  pixels across at most, centred on (cx, cy). */
/** How many attributes a gem gives: its stats and its passive. */
static int iv_attr_count(const struct WorldKeepsakeGem *g)
{
    return world_keepsake_attr_count(g); /* (its stats, its passive and its daily spell) */
}

static const char *iv_roman(int n)
{
    static const char *const roman[] = {"", "I", "II", "III", "IV", "V", "VI", "VII", "VIII", "IX", "X"};
    return ((n >= 1) && (n <= 10)) ? roman[n] : "";
}

static void iv_gem(struct UiCanvas *c, float cx, float cy, float s, int grade)
{
    const int k = world_keepsake_grade_colour(grade);
    iv_pic_load(k);
    if ((iv_pic_px[k] == NULL) || (iv_pic_w[k] <= 0) || (iv_pic_h[k] <= 0))
    {
        iv_gem_flat(c, cx, cy, s, grade);
        return;
    }
    const float aspect = (float)iv_pic_h[k] / (float)iv_pic_w[k];
    const int dw = max(1, (int)(s + 0.5f)), dh = max(1, (int)(s * aspect + 0.5f));
    if ((iv_pic_small[k] == NULL) || (iv_pic_sw[k] != dw) || (iv_pic_sh[k] != dh))
    {
        free(iv_pic_small[k]);
        iv_pic_small[k] = iv_shrink(iv_pic_px[k], iv_pic_w[k], iv_pic_h[k], dw, dh);
        iv_pic_sw[k] = dw;
        iv_pic_sh[k] = dh;
    }
    if (iv_pic_small[k] == NULL)
        return;
    ui_image(c, (int)floorf(cx - (float)dw * 0.5f + 0.5f), (int)floorf(cy - (float)dh * 0.5f + 0.5f), dw, dh, iv_pic_small[k], dw, dh,
        0.0f);
}

void world_inventory_gem_picture(struct UiCanvas *c, float cx, float cy, float s, int grade)
{
    iv_gem(c, cx, cy, s, grade);
}

/******************************************************************************/
/* The panel */

static void iv_place(void)
{
    const int vx0 = max((int)ui_safe_left, engine_window_reserved_left()), vy0 = ui_safe_top;
    const int vw = max(64, ui_safe_right_edge() - vx0), vh = max(64, ui_safe_bottom_edge() - vy0);
    float u = min((float)vw * 0.94f / IV_W, (float)vh * 0.94f / IV_H);
#ifndef __ANDROID__
    u = min(u, (float)MyScreenHeight / 720.0f * (float)ui_scale_percent / 100.0f); /* (UI_SCALE) */
#endif
    if (window_style == WinStyle_Classic)
    {
        /* Reserve the ornate corners and keep the bottom controls inside the safe area. */
        const float fit = min((float)vw / (IV_W + 104), (float)vh / (IV_H + 86));
        u = min(fit, max(u, min(0.75f, fit)));
    }
    else if (vh<720) u=max(u,min(0.75f,min(vw*0.94f/IV_W,vh*0.94f/IV_H)));
    iv_u = max(0.4f, u);
    const int pw = (int)(IV_W * iv_u + 0.5f), ph = (int)(IV_H * iv_u + 0.5f);
    iv_x = vx0 + (vw - pw) / 2;
    iv_y = vy0 + (vh - ph) / 2;
    memset(iv_rect, 0, sizeof(iv_rect));
    iv_rect[IvB_Panel][0] = iv_x;
    iv_rect[IvB_Panel][1] = iv_y;
    iv_rect[IvB_Panel][2] = pw;
    iv_rect[IvB_Panel][3] = ph;
    for (int b=IvB_Prev;b<=IvB_Lock;b++)
        iv_set(b,iv_tool_x[b-IvB_Prev],IV_SORT_Y,iv_tool_w[b-IvB_Prev],IV_SORT_H);
    iv_set(IvB_Sort, IV_SORT_X, IV_SORT_Y, IV_SORT_W, IV_SORT_H);
    if (iv_dd_open)
    {
        iv_set(IvB_List, IV_SORT_X, IV_LIST_Y, IV_SORT_W, IV_LIST_H);
        for (int k = 0; k < IvS_Count; k++)
            iv_set(IvB_Row0 + k, IV_SORT_X, IV_LIST_Y + IV_LIST_ROW * (float)k, IV_SORT_W, IV_LIST_ROW);
    }
    iv_set(IvB_Grid, IV_GX, IV_GY, IV_GW, IV_GH);
    iv_set(IvB_Bar, IV_BAR_X - 6.0f, IV_GY, IV_BAR_W + 12.0f, IV_GH);
    if (iv_pick && (iv_selected() == 0))
        iv_set(IvB_Close, (IV_W - IV_BTN_W) * 0.5f, IV_BTN_Y, IV_BTN_W, IV_BTN_H); /* (Cancel alone till a gem is chosen) */
    else
    {
        iv_set(IvB_Destroy, IV_DESTROY_X, IV_BTN_Y, IV_BTN_W, IV_BTN_H); /* (Slot, when choosing) */
        iv_set(IvB_Close, IV_CLOSE_X, IV_BTN_Y, IV_BTN_W, IV_BTN_H);
    }
}

/** The scroll bar's thumb (panel units): its top and height. */
static void iv_thumb(float *ty, float *th)
{
    const int span = IV_ROWS - IV_VIS;
    *th = IV_GH * (float)IV_VIS / (float)IV_ROWS;
    *ty = IV_GY + ((span > 0) ? (IV_GH - *th) * (float)iv_first / (float)span : 0.0f);
}

/** The scroll bar dragged, its track clicked (each frame, as the Keeper panel's list). */
static void iv_scroll(void)
{
    const TbBool down = (lbDisplay.MLeftButton != 0);
    const int span = IV_ROWS - IV_VIS;
    float ty, th;
    iv_thumb(&ty, &th);
    const float my = (float)(GetMouseY() - iv_y) / iv_u;
    const float track = IV_GH - th;
    if (down && !iv_was_down && iv_in(IvB_Bar))
    {
        iv_bar_drag = true;
        if ((track > 1.0f) && ((my < ty) || (my >= ty + th)))
            iv_first = (int)floorf((my - IV_GY - th * 0.5f) / track * (float)span + 0.5f);
        iv_first = max(0, min(iv_first, span));
        iv_grab_y = my;
        iv_grab_first = iv_first;
    }
    if (iv_bar_drag)
    {
        if (track > 1.0f)
            iv_first = iv_grab_first + (int)floorf((my - iv_grab_y) / track * (float)span + 0.5f);
        iv_first = max(0, min(iv_first, span));
        if (!down)
            iv_bar_drag = false;
    }
    iv_was_down = down;
}

static int iv_hot(void)
{
    for (int b = IvB_Count - 1; b > IvB_Panel; b--)
        if ((b != IvB_Grid) && iv_in(b))
            return b;
    return -1;
}

#define RX(v) ((float)m + (v) * u)
#define RS(v) ((v) * u)

/** What is painted: the base (`base`: what changes with the size only) or the live part over it. */
static void iv_paint(struct UiCanvas *c, const struct UmStyle *st, int m, TbBool base, int hot, int hot_cell)
{
    const float u = st->u;
    const TbBool flat = st->flat;
    const float rad = flat ? 0.0f : RS(12.0f);
    if (base)
    {
        ui_text_box(c, UiF_Head, RS(28.0f), RX(20.0f), RX(16.0f), RS(IV_W - 40.0f), RS(36.0f), 1, UM_GOLD_HI, 0.0f, !flat, world_text("Inventory"));
        ui_text_box(c, UiF_Body, RS(15.0f), RX(28.0f), RX(IV_SORT_Y), RS(IV_SORT_X - 36.0f), RS(IV_SORT_H), 0, UM_SOFT, 0.0f, !flat,
            world_text("Sort"));
        um_rule(c, st, RX(28.0f), RX(136.0f), RX(IV_W - 28.0f));
        /* the bar's track */
        ui_fill_rrect(c, RX(IV_BAR_X), RX(IV_GY), RX(IV_BAR_X + IV_BAR_W), RX(IV_GY + IV_GH), flat ? 0.0f : RS(7.0f),
            UIC(10, 7, 6, 200), UIC(18, 12, 10, 200), false);
        return;
    }
    const struct WorldKeepsakeGem *gems = iv_gems();
    if (gems == NULL)
        return;
    const int nsel = iv_selected();
    const TbBool armed = (nsel > 0) && iv_asking;
    char line[256];
    snprintf(line, sizeof(line), world_text("%d of %d Keepsakes"), world_keepsake_count(my_player_number), world_keepsake_capacity(my_player_number));
    ui_text_box(c, UiF_Body, RS(15.0f), RX(20.0f), RX(54.0f), RS(IV_W - 40.0f), RS(20.0f), 1, UM_SOFT, 0.0f, !flat, line);
    /* the Sort drop-down's button: the order chosen, a small arrow */
    {
        const int state = ((hot == IvB_Sort) || iv_dd_open) ? UmS_Hot : UmS_Normal;
        um_button(c, st, RX(IV_SORT_X), RX(IV_SORT_Y), RX(IV_SORT_X + IV_SORT_W), RX(IV_SORT_Y + IV_SORT_H), UmB_Normal, state,
            RS(15.0f), "");
        ui_text_box(c, UiF_Body, RS(15.0f), RX(IV_SORT_X + 14.0f), RX(IV_SORT_Y), RS(IV_SORT_W - 44.0f), RS(IV_SORT_H), 0, UM_LIGHT,
            0.0f, !flat, world_text(iv_sort_label[iv_sort]));
        const float ax = RX(IV_SORT_X + IV_SORT_W - 22.0f), ay = RX(IV_SORT_Y + IV_SORT_H * 0.5f);
        const float up = iv_dd_open ? -1.0f : 1.0f; /* (points up while the list is open) */
        const float xy[6] = {ax - RS(6.0f), ay - up * RS(3.0f), ax + RS(6.0f), ay - up * RS(3.0f), ax, ay + up * RS(4.0f)};
        const int counts[1] = {3};
        ui_fill_path(c, xy, counts, 1, UM_GOLD);
    }
    for (int b=IvB_Prev;b<=IvB_Lock;b++) {
        float x=iv_tool_x[b-IvB_Prev],w=iv_tool_w[b-IvB_Prev];
        const char *label=iv_tool(b);
        um_button(c,st,RX(x),RX(IV_SORT_Y),RX(x+w),RX(IV_SORT_Y+IV_SORT_H),
            iv_tool_lit(b) ? UmB_Primary : UmB_Normal,b>=IvB_Fav && (nsel!=1 || !hh_local_allows(HH_Overseer)) ? UmS_Off : hot==b ? UmS_Hot : UmS_Normal,
            ui_text_fit(UiF_Body,RS(15),0,RS(w-14),label),label);
    }
    /* the slots shown (a New gem's stars are drawn over the window: iv_stars) */
    for (int r = 0; r < IV_VIS; r++)
        for (int col = 0; col < IV_COLS; col++)
        {
            const int k = (iv_first + r) * IV_COLS + col;
            const float x0 = IV_GX + (IV_S + IV_G) * (float)col, y0 = IV_GY + (IV_S + IV_G) * (float)r;
            /* Include the selection glow and frame when culling unchanged cells. */
            if (RX(x0 + IV_S + 10) + 2 <= c->clip_x0 || RX(x0 - 10) - 2 >= c->clip_x1 ||
                RX(y0 + IV_S + 10) + 2 <= c->clip_y0 || RX(y0 - 10) - 2 >= c->clip_y1)
                continue;
            um_well(c, st, RX(x0), RX(y0), RX(x0 + IV_S), RX(y0 + IV_S), rad);
            if (k >= iv_n)
            {
                um_frame(c, st, RX(x0), RX(y0), RX(x0 + IV_S), RX(y0 + IV_S), rad, false);
                continue;
            }
            const int slot = iv_order[k];
            const struct WorldKeepsakeGem *g = &gems[slot];
            const TbBool sel = (iv_sel[slot] != 0), over = (hot_cell == k);
            if (sel && !flat)
                ui_glow_rrect(c, RX(x0), RX(y0), RX(x0 + IV_S), RX(y0 + IV_S), rad, RS(7.0f), UIC(255, 200, 110, 150));
            if (sel)
                ui_fill_rrect(c, RX(x0 + 3.0f), RX(y0 + 3.0f), RX(x0 + IV_S - 3.0f), RX(y0 + IV_S - 3.0f), flat ? 0.0f : RS(9.0f),
                    UIC(110, 70, 28, 150), UIC(60, 36, 16, 150), false);
            iv_gem(c, RX(x0 + IV_S * 0.5f), RX(y0 + IV_S * 0.5f), RS(IV_S * 0.86f), g->grade);
            um_frame(c, st, RX(x0), RX(y0), RX(x0 + IV_S), RX(y0 + IV_S), rad, sel || over);
            if (sel)
                ui_stroke_rrect(c, RX(x0), RX(y0), RX(x0 + IV_S), RX(y0 + IV_S), rad, RS(2.5f), UM_GOLD_HI);
            ui_text_box(c,UiF_Head,RS(16),RX(x0+6),RX(y0+4),RS(34),RS(18),0,UM_GOLD_HI,0,!flat,iv_mark(g));
            /* its attributes' count in Roman numerals at the top right (here only: the user) */
            ui_text_box(c, UiF_Head, RS(15.0f), RX(x0 + IV_S * 0.40f), RX(y0 + 5.0f), RS(IV_S * 0.60f - 9.0f), RS(16.0f), 2,
                UM_GOLD_HI, 0.0f, !flat, iv_roman(iv_attr_count(g)));
        }
    /* the scroll bar's thumb */
    {
        float ty, th;
        iv_thumb(&ty, &th);
        const TbBool lit = iv_bar_drag || (hot == IvB_Bar);
        ui_fill_rrect(c, RX(IV_BAR_X + 2.0f), RX(ty + 2.0f), RX(IV_BAR_X + IV_BAR_W - 2.0f), RX(ty + th - 2.0f), flat ? 0.0f : RS(5.0f),
            lit ? UM_GOLD_HI : UM_GOLD, lit ? UIC(200, 150, 70, 255) : UIC(160, 116, 52, 255), false);
    }
    if (iv_pick)
    {
        /* choosing a gem for a creature's slot: Slot shows once one is highlighted, Cancel closes */
        if (iv_locked()) snprintf(line,sizeof(line),"%s",world_text("Locked"));
        else if (nsel == 0)
            snprintf(line, sizeof(line), (iv_n == 0) ? world_text("No Keepsakes yet: Imps bring the ones they find to your Treasury.") :
                world_text("Choose a Keepsake for this creature's slot %d."), iv_pick_slot + 1);
        else if (armed && iv_single()>=0) {
            char effects[2][WKS_LINE_BYTES];
            if (world_keepsake_lines(&gems[iv_single()],effects,2)==2)
                snprintf(line,sizeof(line),"%s!  %.95s  /  %.95s",world_text("Cursed"),effects[0],effects[1]);
            else snprintf(line,sizeof(line),"%s",world_text("Cursed"));
        } else
            snprintf(line, sizeof(line), world_text("Slot it in slot %d? Gems cannot be removed after slotting."), iv_pick_slot + 1);
        ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, RS(14.0f), 0, RS(IV_W - 40.0f), line), RX(20.0f), RX(IV_HINT_Y), RS(IV_W - 40.0f), RS(20.0f), 1, (nsel > 0) ? UM_EMBER : UM_DIM,
            0.0f, !flat, line);
        const float cx = (nsel == 0) ? (IV_W - IV_BTN_W) * 0.5f : IV_CLOSE_X;
        if (nsel > 0)
            um_button(c, st, RX(IV_DESTROY_X), RX(IV_BTN_Y), RX(IV_DESTROY_X + IV_BTN_W), RX(IV_BTN_Y + IV_BTN_H), UmB_Primary,
                iv_locked() ? UmS_Off : (hot == IvB_Destroy) ? UmS_Hot : UmS_Normal, RS(17.0f), armed ? world_text("Confirm") : world_text("Slot"));
        um_button(c, st, RX(cx), RX(IV_BTN_Y), RX(cx + IV_BTN_W), RX(IV_BTN_Y + IV_BTN_H), UmB_Normal,
            (hot == IvB_Close) ? UmS_Hot : UmS_Normal, RS(17.0f), world_text("Cancel"));
    } else
    {
    if (iv_locked()) snprintf(line,sizeof(line),"%s",world_text("Locked"));
    else if (nsel == 0)
        snprintf(line, sizeof(line), "%s", (iv_n == 0) ? world_text("Imps bring the Keepsakes they find to your Treasury.") :
            world_text("Click Keepsakes to highlight them. Point at one for its description."));
    else if (armed)
        snprintf(line, sizeof(line), (nsel == 1 ? world_text("Destroy %d Keepsake for good?") : world_text("Destroy %d Keepsakes for good?")), nsel);
    else
        snprintf(line, sizeof(line), (nsel == 1 ? world_text("%d Keepsake highlighted.") : world_text("%d Keepsakes highlighted.")), nsel);
    ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, RS(14.0f), 0, RS(IV_W - 40.0f), line), RX(20.0f), RX(IV_HINT_Y), RS(IV_W - 40.0f), RS(20.0f), 1, armed ? UM_EMBER : UM_DIM, 0.0f,
        !flat, line);
    um_button(c, st, RX(IV_DESTROY_X), RX(IV_BTN_Y), RX(IV_DESTROY_X + IV_BTN_W), RX(IV_BTN_Y + IV_BTN_H), UmB_Danger,
        (!nsel || iv_locked()) ? UmS_Off : armed ? UmS_Armed : (hot == IvB_Destroy) ? UmS_Hot : UmS_Normal, RS(17.0f),
        armed ? world_text("Confirm") : world_text("Destroy"));
    um_button(c, st, RX(IV_CLOSE_X), RX(IV_BTN_Y), RX(IV_CLOSE_X + IV_BTN_W), RX(IV_BTN_Y + IV_BTN_H), UmB_Normal,
        (hot == IvB_Close) ? UmS_Hot : UmS_Normal, RS(17.0f), armed ? world_text("Cancel") : world_text("Close"));
    }
    /* the Sort drop-down's open list, over the rest (as the Past Lives window's) */
    if (iv_dd_open)
    {
        const float lx0 = IV_SORT_X, lx1 = IV_SORT_X + IV_SORT_W, ly0 = IV_LIST_Y, ly1 = IV_LIST_Y + IV_LIST_H;
        if (!flat)
            ui_shadow_rrect(c, RX(lx0), RX(ly0), RX(lx1), RX(ly1), RS(8.0f), RS(8.0f), RS(3.0f), UIC(0, 0, 0, 150));
        ui_fill_rrect(c, RX(lx0), RX(ly0), RX(lx1), RX(ly1), flat ? 0.0f : RS(8.0f), UIC(24, 16, 12, 250), UIC(24, 16, 12, 250), false);
        for (int k = 0; k < IvS_Count; k++)
        {
            const float ry0 = ly0 + IV_LIST_ROW * (float)k;
            if (hot == IvB_Row0 + k)
                ui_fill_rrect(c, RX(lx0 + 3.0f), RX(ry0 + 2.0f), RX(lx1 - 3.0f), RX(ry0 + IV_LIST_ROW - 2.0f), flat ? 0.0f : RS(6.0f),
                    UIC(96, 60, 30, 230), UIC(96, 60, 30, 230), false);
            ui_text_box(c, UiF_Body, RS(15.0f), RX(lx0 + 14.0f), RX(ry0), RS(IV_SORT_W - 28.0f), RS(IV_LIST_ROW), 0,
                (iv_sort == k) ? UM_GOLD_HI : UM_LIGHT, 0.0f, !flat, world_text(iv_sort_label[k]));
        }
        ui_stroke_rrect(c, RX(lx0), RX(ly0), RX(lx1), RX(ly1), flat ? 0.0f : RS(8.0f), RS(1.5f), UM_GOLD);
    }
}

/** A New gem's stars: the World Boss's "ready" sparkle (the game's own spangle, GBS_guisymbols_new_function_1..8) on
 *  the gem, inside its slot (the user, 2026-12-15: "on the gem icon, inside the square slot"): one on its crown, one on
 *  its point, four frames apart, each slot at its own phase. Not in the window's picture (painting it ten times a
 *  second costs tens of milliseconds at 1440p): on OpenGL/Vulkan a layer of their own over the window (the tooltip goes
 *  over it), small and scaled by the GPU; in software the game's sprites over the window's copy. */
#define IV_STAR_PAD 0.0f
#define IV_STAR_SIZE (IV_S * 0.40f)
static const float iv_star_at[2][2] = {{0.68f, 0.44f}, {0.40f, 0.66f}}; /* (in the slot, of its size; clear of the
                                                                            numeral at the top right) */

/** Whether the cell shown at row r, column col lies under the Sort drop-down's open list. */
static TbBool iv_cell_under_list(int r, int col)
{
    if (!iv_dd_open)
        return false;
    const float x0 = IV_GX + (IV_S + IV_G) * (float)col, y0 = IV_GY + (IV_S + IV_G) * (float)r;
    return (x0 < IV_SORT_X + IV_SORT_W + 10.0f) && (x0 + IV_S > IV_SORT_X - 10.0f) && (y0 < IV_LIST_Y + IV_LIST_H + 10.0f);
}

/** A cell's sparkle phase (the i-th cell shown): neighbours apart across and down. */
static int iv_star_phase(int i)
{
    return ((i % IV_COLS) * 3 + (i / IV_COLS) * 5) & 7;
}

static void iv_stars(void)
{
    const struct WorldKeepsakeGem *gems = iv_gems();
    if (gems == NULL)
        return;
    const int frame = iv_star_frame();
    uint64_t shown = 0;
    for (int k = iv_first * IV_COLS; (k < (iv_first + IV_VIS) * IV_COLS) && (k < iv_n); k++)
    {
        const int i = k - iv_first * IV_COLS;
        if (((gems[iv_order[k]].flags & WKSF_New) != 0) && !iv_cell_under_list(i / IV_COLS, i % IV_COLS))
            shown |= (uint64_t)1 << i;
    }
    if (shown == 0)
        return;
    const float gx0 = IV_GX - IV_STAR_PAD, gy0 = IV_GY - IV_STAR_PAD;
    const float gw = IV_COLS * (IV_S + IV_G) - IV_G + 2.0f * IV_STAR_PAD, gh = IV_VIS * (IV_S + IV_G) - IV_G + 2.0f * IV_STAR_PAD;
    /* Classic paints its tooltip on the palette layer, above the sparkles. */
    if (window_style != WinStyle_Classic && !um_host_flat())
    {
        iv_stars_load();
        const float su = min(iv_u, 1.0f); /* (the layer's own scale: the GPU makes it the window's) */
        const int cw = (int)ceilf(gw * su), ch = (int)ceilf(gh * su);
        char key[96];
        snprintf(key, sizeof(key), "stars %.3f %d %llx %d", (double)su, frame, (unsigned long long)shown, (int)iv_pick);
        iv_star_host.name = "inventory_stars";
        iv_star_host.slot = iv_pick ? UmSl_BossTip : UmSl_LibraryTip; /* (over the window; the tooltip over it) */
        if (iv_star_host.gen < 0x71000000u)
            iv_star_host.gen = 0x71000000u; /* (its own numbers: the slots are other windows' at other times) */
        const unsigned long t0 = (unsigned long)LbTimerClock();
        if (um_host_begin(&iv_star_host, cw, ch, key))
        {
            struct UiCanvas *c = &iv_star_host.canvas;
            ui_canvas_clear(c);
            for (int i = 0; i < IV_VIS * IV_COLS; i++)
            {
                if ((shown & ((uint64_t)1 << i)) == 0)
                    continue;
                const float x0 = IV_STAR_PAD + (IV_S + IV_G) * (float)(i % IV_COLS), y0 = IV_STAR_PAD + (IV_S + IV_G) * (float)(i / IV_COLS);
                for (int s = 0; s < 2; s++)
                {
                    const int f = (frame + 4 * s + iv_star_phase(i)) & 7;
                    if (iv_star_px[f] == NULL)
                        continue;
                    const float sh = IV_STAR_SIZE, sw = sh * (float)iv_star_w[f] / (float)max(1, iv_star_h[f]);
                    const float cx = x0 + IV_S * iv_star_at[s][0], cy = y0 + IV_S * iv_star_at[s][1];
                    ui_image(c, (int)((cx - sw * 0.5f) * su), (int)((cy - sh * 0.5f) * su), (int)(sw * su), (int)(sh * su),
                        iv_star_px[f], iv_star_w[f], iv_star_h[f], 0.0f);
                }
            }
            um_host_painted(&iv_star_host, t0);
        }
        um_host_show_sized(&iv_star_host, iv_x + (int)(gx0 * iv_u), iv_y + (int)(gy0 * iv_u), (int)(gw * iv_u + 0.5f),
            (int)(gh * iv_u + 0.5f));
        return;
    }
    const struct TbSprite *first = get_button_sprite(GBS_guisymbols_new_function_1);
    if ((first == NULL) || (first->SHeight <= 0))
        return;
    const int units = max((int)(IV_STAR_SIZE * iv_u * 16.0f / (float)first->SHeight + 0.5f), 1);
    for (int i = 0; i < IV_VIS * IV_COLS; i++)
    {
        if ((shown & ((uint64_t)1 << i)) == 0)
            continue;
        const float x0 = IV_GX + (IV_S + IV_G) * (float)(i % IV_COLS), y0 = IV_GY + (IV_S + IV_G) * (float)(i / IV_COLS);
        for (int s = 0; s < 2; s++)
        {
            const struct TbSprite *spr = get_button_sprite(GBS_guisymbols_new_function_1 + ((frame + 4 * s + iv_star_phase(i)) & 7));
            if (spr == NULL)
                continue;
            const int sw = spr->SWidth * units / 16, sh = spr->SHeight * units / 16;
            const float cx = x0 + IV_S * iv_star_at[s][0], cy = y0 + IV_S * iv_star_at[s][1];
            LbSpriteDrawResized(iv_x + (int)(cx * iv_u) - sw / 2, iv_y + (int)(cy * iv_u) - sh / 2, units, spr);
        }
    }
}

/** The live parts (their count never changes: else all is painted again). */
static int iv_parts(struct UmPart *pt, int m, int hot, int hot_cell)
{
    const float u = iv_u;
    const struct WorldKeepsakeGem *gems = iv_gems();
    const int nsel = iv_selected();
    const TbBool armed = (nsel > 0) && iv_asking;
    int n = 0;
    um_part(pt, &n, u, (float)m, 20.0f, 54.0f, IV_W - 40.0f, 20.0f, 2.0f, um_hash("count %d %d", world_keepsake_count(my_player_number),world_keepsake_capacity(my_player_number)));
    um_part(pt,&n,u,(float)m,290,IV_SORT_Y,486,IV_SORT_H,4,
        um_hash("tools %d %d %d %d %d %d",hh_local_allows(HH_Overseer),hot,iv_filter,iv_single(),iv_tool_lit(IvB_Fav),iv_tool_lit(IvB_Lock)));
    um_part(pt, &n, u, (float)m, IV_SORT_X, IV_SORT_Y, IV_SORT_W, IV_SORT_H, 10.0f,
        um_hash("sort %d %d %d", iv_sort, (int)iv_dd_open, (int)(hot == IvB_Sort)));
    /* the open list's place (with its shadow): painted again over the slots when it opens, closes or its row lights */
    um_part(pt, &n, u, (float)m, IV_SORT_X, IV_LIST_Y, IV_SORT_W, IV_LIST_H, 14.0f,
        iv_dd_open ? um_hash("list %d %d", iv_sort, ((hot >= IvB_Row0) && (hot <= IvB_RowLast)) ? hot - IvB_Row0 : -1) : um_hash("shut"));
    for (int r = 0; r < IV_VIS; r++)
        for (int col = 0; col < IV_COLS; col++)
        {
            const int k = (iv_first + r) * IV_COLS + col;
            uint32_t h;
            if ((k >= iv_n) || (gems == NULL))
                h = um_hash("empty");
            else
            {
                const struct WorldKeepsakeGem *g = &gems[iv_order[k]];
                const int fresh = g->flags;
                h = um_hash("gem %u %d %d %d %d", (unsigned)g->id, (int)g->grade, (int)(iv_sel[iv_order[k]] != 0),
                    (int)(hot_cell == k), (int)fresh);
            }
            um_part(pt, &n, u, (float)m, IV_GX + (IV_S + IV_G) * (float)col, IV_GY + (IV_S + IV_G) * (float)r, IV_S, IV_S, 10.0f, h);
        }
    um_part(pt, &n, u, (float)m, IV_BAR_X, IV_GY, IV_BAR_W, IV_GH, 2.0f,
        um_hash("bar %d %d %d", IV_ROWS, iv_first, (int)(iv_bar_drag || (hot == IvB_Bar))));
    um_part(pt, &n, u, (float)m, 20.0f, IV_HINT_Y, IV_W - 40.0f, 20.0f, 2.0f,
        um_hash("hint %d %d %d %d %d %d",iv_locked(), nsel, (int)armed, iv_n, (int)iv_pick, iv_pick_slot));
    um_part(pt, &n, u, (float)m, IV_DESTROY_X, IV_BTN_Y, IV_CLOSE_X + IV_BTN_W - IV_DESTROY_X, IV_BTN_H, 14.0f,
        um_hash("buttons %d %d %d %d %d %d",iv_locked(), (int)(nsel > 0), (int)armed, (int)iv_pick, (int)(hot == IvB_Destroy), (int)(hot == IvB_Close)));
    return n;
}

/** The description of the gem under the pointer, after IV_TIP_MS on it. */
static void iv_tooltip(int slot)
{
    const struct WorldKeepsakeGem *gems = iv_gems();
    const unsigned long now = LbTimerClock();
    if ((slot < 0) || (gems == NULL) || iv_bar_drag || (iv_pick && world_game_menu_open()))
    {
        iv_tip_slot = -1;
        return;
    }
    const struct WorldKeepsakeGem *g = &gems[slot];
    if ((slot != iv_tip_slot) || (g->id != iv_tip_id))
    {
        iv_tip_slot = slot;
        iv_tip_id = g->id;
        iv_tip_since = now;
        return;
    }
    if (now - iv_tip_since < IV_TIP_MS)
        return;
    char name[192], grade_line[64], foot[96];
    char lines[17][WKS_LINE_BYTES];
    world_keepsake_display_name(g, name, sizeof(name));
    int n = world_keepsake_lines(g, lines, 8);
    int ref=iv_single();
    if (ref>=0 && ref!=slot) {
        const struct WorldKeepsakeGem *other=&iv_gems()[ref];
        char label[WKS_LINE_BYTES];
        world_keepsake_display_name(other,label,sizeof(label));
        snprintf(lines[n++],WKS_LINE_BYTES,"--- %s %s  %.142s",other->grade==WKS_GRADE_CURSED ?
            world_text("Cursed") : world_text("Grade"),other->grade==WKS_GRADE_CURSED ? "" : iv_roman(other->grade),label);
        n+=world_keepsake_lines(other,lines+n,8);
    }
    if (g->grade == WKS_GRADE_CURSED)
        snprintf(grade_line, sizeof(grade_line), "%s, %s", world_text("Cursed"), world_text(world_keepsake_grade_colour_name(g->grade)));
    else
        snprintf(grade_line, sizeof(grade_line), "%s %s, %s", world_text("Grade"), iv_roman(g->grade),
            world_text(world_keepsake_grade_colour_name(g->grade)));
    snprintf(foot, sizeof(foot), world_text("Found on day %d."), (int)g->found_day); /* (a slotted gem leaves the Inventory) */
    if (window_style == WinStyle_Classic)
    {
        const int cap = min(max(world_window_plain_cap(), (int)(14*iv_u)),(ui_safe_bottom_edge()-ui_safe_top-16)*10/((n+3)*17+20));
        const int pad = cap, step = cap*17/10;
        int w = max(world_window_plain_width(name, cap), world_window_plain_width(grade_line, cap));
        w = max(w, world_window_plain_width(foot, cap));
        for (int i = 0; i < n; ++i)
            w = max(w, world_window_plain_width(lines[i], cap));
        w = min(w + 2*pad, ui_safe_right_edge()-ui_safe_left-12);
        const int h = (n+3)*step + 2*pad;
        const int x = max(ui_safe_left+6, min(GetMouseX()+pad, ui_safe_right_edge()-w-6));
        const int y = max(ui_safe_top+6, min(GetMouseY()-h/2, ui_safe_bottom_edge()-h-6));
        world_window_tip_frame(x, y, w, h, cap);
        for (int i = 0; i < n+3; ++i)
            world_window_plain(x+pad, y+pad+i*step, w-2*pad, cap, 0, world_window_ink(i < 2 ? WwI_Gold : WwI_Bright),
                i == 0 ? name : i == 1 ? grade_line : i == n+2 ? foot : lines[i-2]);
        return;
    }
    const float u = iv_u;
    const TbBool flat = um_host_flat();
    const struct UmStyle stv = {u, flat};
    const float pad = 16.0f * u, hpx = 19.0f * u, bpx = 14.0f * u, row = 21.0f * u;
    float w = ui_text_width(UiF_Head, hpx, 0.0f, name);
    w = max(w, ui_text_width(UiF_Body, bpx, 0.0f, grade_line));
    for (int i = 0; i < n; i++)
        w = max(w, ui_text_width(UiF_Body, bpx, 0.0f, lines[i]));
    w = max(w, ui_text_width(UiF_Body, bpx, 0.0f, foot));
    const int tw = min((int)(w + 2.0f * pad + 0.5f), (int)MyScreenWidth - 8);
    const int th = (int)(pad + 26.0f * u + row + 8.0f * u + (float)n * row + 8.0f * u + row + pad + 0.5f);
    const int m = (int)(um_window_margin(&stv) * 0.5f);
    float rgb[3];
    world_keepsake_glow_rgb(world_keepsake_grade_colour(g->grade), rgb);
    const UiColour gcol = iv_shade(rgb, 1.1f, 255);
    char key[sizeof(iv_tip_host.key) - 64];
    snprintf(key, sizeof(key), "%u %d %d %d %d %.3f %d %u", (unsigned)g->id, (int)g->flags, (int)g->grade, n, tw, (double)u, (int)iv_pick,ref<0 ? 0u : (unsigned)iv_sel[ref]);
    iv_tip_host.name = "inventory_tip";
    iv_tip_host.slot = iv_pick ? UmSl_GameMenuTip : UmSl_BossTip; /* (over the window and its stars' layer) */
    if (iv_tip_host.gen < 0x72000000u)
        iv_tip_host.gen = 0x72000000u;
    if (um_host_begin(&iv_tip_host, tw + 2 * m, th + 2 * m, key))
    {
        const unsigned long t0 = (unsigned long)LbTimerClock();
        struct UiCanvas *c = &iv_tip_host.canvas;
        const float x0 = (float)m, y0 = (float)m, x1 = (float)(m + tw), y1 = (float)(m + th);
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
        ui_text_box(c, UiF_Head, hpx, x0 + pad, ty, (float)tw - 2.0f * pad, 26.0f * u, 0, UM_GOLD_HI, 0.0f, !flat, name);
        ty += 26.0f * u;
        ui_text_box(c, UiF_Body, bpx, x0 + pad, ty, (float)tw - 2.0f * pad, row, 0, gcol, 0.0f, !flat, grade_line);
        ty += row + 8.0f * u;
        for (int i = 0; i < n; i++)
        {
            ui_text_box(c, UiF_Body, bpx, x0 + pad, ty, (float)tw - 2.0f * pad, row, 0, UM_TEXT, 0.0f, !flat, lines[i]);
            ty += row;
        }
        ty += 8.0f * u;
        ui_text_box(c, UiF_Body, bpx, x0 + pad, ty, (float)tw - 2.0f * pad, row, 0, UM_DIM, 0.0f, !flat, foot);
        um_host_painted(&iv_tip_host, t0);
    }
    int x = GetMouseX() + (int)(18.0f * u), y = GetMouseY() + (int)(10.0f * u);
    if (x + tw > (int)MyScreenWidth - 4)
        x = max(4, GetMouseX() - tw - (int)(10.0f * u));
    if (y + th > (int)MyScreenHeight - 4)
        y = max(4, (int)MyScreenHeight - 4 - th);
    um_host_show(&iv_tip_host, x - m, y - m);
}

/* the test switch KFX_INVENTORY_TEST="T[,mark[,tip[,list[,pick]]]]" (this machine): the panel opens at turn T, the gem in
   slot `mark` highlighted, the tooltip of slot `tip` shown as if hovered, the Sort drop-down's list open when `list` is 1
   (Destroy asking when 2); `pick` 1 to 4: it opens to choose a gem for that slot of the creature the creature window
   shows (screenshots) */
static int ivt_at = -2, ivt_mark = -1, ivt_tip = -1, ivt_list = 0, ivt_pick = 0;
static TbBool ivt_opened;

static void iv_test_open(void)
{
    if (ivt_at == -2)
    {
        const char *e = getenv("KFX_INVENTORY_TEST");
        ivt_at = -1;
        if ((e != NULL) && (*e != '\0') && (sscanf(e, "%d,%d,%d,%d,%d", &ivt_at, &ivt_mark, &ivt_tip, &ivt_list, &ivt_pick) < 1))
            ivt_at = -1;
    }
    if ((ivt_at < 0) || ivt_opened || (game.play_gameturn < (GameTurn)ivt_at) || (iv_gems() == NULL))
        return;
    if (ivt_pick > 0)
    {
        struct Thing *creatng = world_creature_window_thing();
        if (thing_is_invalid(creatng))
            return; /* (waits for the window) */
        ivt_opened = true;
        world_inventory_pick(creatng, ivt_pick - 1);
    } else
    {
        ivt_opened = true;
        world_inventory_show();
    }
    if ((ivt_mark >= 0) && (ivt_mark < WKS_SLOTS) && (iv_gems()[ivt_mark].id != 0))
        iv_sel[ivt_mark] = iv_gems()[ivt_mark].id;
    iv_dd_open = (ivt_list == 1);
    iv_asking = (ivt_list == 2) && (iv_selected() > 0);
    SYNCLOG("Keepsakes test: the Inventory opened at turn %lu (slot %d highlighted, slot %d's tooltip, the Sort list %s%s)",
        (unsigned long)game.play_gameturn, ivt_mark, ivt_tip, iv_dd_open ? "open" : "shut",
        iv_asking ? ", Destroy asking" : "");
}

static int iv_test_tip(int slot)
{
    if (!ivt_opened || (ivt_tip < 0) || (ivt_tip >= WKS_SLOTS) || (iv_gems()[ivt_tip].id == 0))
        return slot;
    if ((iv_tip_slot != ivt_tip) || (iv_tip_id != iv_gems()[ivt_tip].id))
    {
        iv_tip_slot = ivt_tip;
        iv_tip_id = iv_gems()[ivt_tip].id;
        iv_tip_since = (unsigned long)LbTimerClock() - IV_TIP_MS - 1;
    }
    return ivt_tip;
}

/* The same Keepsake pictures as Modern, through the game's palette sprite path. */
void world_inventory_classic_gem(int x, int y, int size, int grade)
{
    static struct TbSprite gems[WKS_COLOURS];
    static TbBool tried[WKS_COLOURS];
    const int k = world_keepsake_grade_colour(grade);
    struct TbSprite *spr = &gems[k];
    if (!tried[k])
    {
        /* The 256px source is one pixel wider than an 8-bit sprite can store. */
        iv_pic_load(k);
        tried[k] = true;
        if (iv_pic_px[k])
        {
            unsigned char *px = iv_shrink(iv_pic_px[k], iv_pic_w[k], iv_pic_h[k], 128, 128);
            world_rgba_sprite(px, 128, 128, spr);
            free(px);
        }
    }
    if (spr->SWidth > 0 && spr->SHeight > 0)
    {
        const int side = max(spr->SWidth, spr->SHeight);
        const int w = size*spr->SWidth/side, h = size*spr->SHeight/side;
        LbSpriteDrawScaled(x+(size-w)/2, y+(size-h)/2, spr, w, h);
    }
}

static void iv_classic_button(int b, int hot, const char *label, TbBool lit, TbBool enabled)
{
    const int *r = iv_rect[b];
    world_window_classic_bar(r[0], r[1], r[2], r[3], label, lit || hot == b, enabled);
}

static void iv_classic(int hot, int cell)
{
#define U(v) ((int)((v)*iv_u))
    const int w = iv_rect[IvB_Panel][2], h = iv_rect[IvB_Panel][3];
    const int cap = max(world_window_plain_cap(), U(15));
    const int upp = max(6, U(22));
    const int selected = iv_selected();
    const TbBool armed = selected > 0 && iv_asking;
    const struct WorldKeepsakeGem *gems = iv_gems();
    char text[256];
    world_window_frame(iv_x, iv_y, w, h, upp);
    world_window_display(iv_x, iv_y+U(20), w, U(28), 1, world_text("Inventory"));
    snprintf(text, sizeof(text), world_text("%d of %d Keepsakes"), world_keepsake_count(my_player_number), world_keepsake_capacity(my_player_number));
    world_window_plain(iv_x, iv_y+U(59), w, cap, 1, world_window_ink(WwI_Bright), text);
    world_window_display(iv_x+U(26), iv_y+U(98), U(60), U(17), 1, world_text("Sort"));
    iv_classic_button(IvB_Sort, hot, world_text(iv_sort_label[iv_sort]), iv_dd_open, true);
    for (int b=IvB_Prev;b<=IvB_Lock;b++) iv_classic_button(b,hot,iv_tool(b),iv_tool_lit(b),b<IvB_Fav || (selected==1 && hh_local_allows(HH_Overseer)));
    const int arrow = iv_dd_open ? GPS_rpanel_rpanel_btn_up_act : GPS_rpanel_rpanel_btn_down_act;
    LbSpriteDrawScaled(iv_x+U(IV_SORT_X+IV_SORT_W-34), iv_y+U(IV_SORT_Y+6), get_panel_sprite(arrow+1), U(20), U(22));
    const int side = U(IV_S), thick = max(1, U(3));
    for (int r = 0; r < IV_VIS; ++r)
        for (int col = 0; col < IV_COLS; ++col)
        {
            const int k = (iv_first+r)*IV_COLS+col;
            const int x = iv_x+U(IV_GX+col*(IV_S+IV_G)), y = iv_y+U(IV_GY+r*(IV_S+IV_G));
            const int slot = k < iv_n ? iv_order[k] : -1;
            const TbBool chosen = slot >= 0 && iv_sel[slot];
            const TbPixel edge = world_window_ink(chosen ? WwI_Gold : cell == k ? WwI_Bright : WwI_Rule);
            LbDrawBox(x, y, side, side, edge);
            draw_round_slab64k(x+thick, y+thick, upp, side-2*thick, side-2*thick, chosen ? ROUNDSLAB64K_LIGHT : ROUNDSLAB64K_DARKER);
            if (slot < 0)
                continue;
            const struct WorldKeepsakeGem *gem = &gems[slot];
            world_inventory_classic_gem(x+U(8), y+U(10), side-U(16), gem->grade);
            world_window_plain(x+U(6),y+U(6),side/2,max(7,U(13)),0,world_window_ink(WwI_Gold),iv_mark(gem));
            world_window_plain(x+thick, y+U(6), side-U(10), max(7,U(13)), 2, world_window_ink(WwI_Gold), iv_roman(iv_attr_count(gem)));
        }
    float ty, th;
    iv_thumb(&ty, &th);
    const int bx = iv_x+U(IV_BAR_X);
    LbDrawBox(bx, iv_y+U(IV_GY), U(IV_BAR_W), U(IV_GH), world_window_ink(WwI_Rule));
    LbDrawBox(bx, iv_y+U(ty), U(IV_BAR_W), U(th), world_window_ink(hot == IvB_Bar || iv_bar_drag ? WwI_Bright : WwI_Gold));
    if (iv_locked()) snprintf(text,sizeof(text),"%s",world_text("Locked"));
    else if (iv_pick && armed && iv_single()>=0) {
        char effects[2][WKS_LINE_BYTES]={{0}};
        world_keepsake_lines(&gems[iv_single()],effects,2);
        snprintf(text,sizeof(text),"%s!  %.95s  /  %.95s",world_text("Cursed"),effects[0],effects[1]);
    } else if (iv_pick)
        snprintf(text, sizeof(text), selected ? world_text("Slot this gem permanently in slot %d?") : world_text("Choose a gem for slot %d."), iv_pick_slot+1);
    else if (selected)
        snprintf(text, sizeof(text), armed
            ? (selected == 1 ? world_text("Destroy %d Keepsake for good?") : world_text("Destroy %d Keepsakes for good?"))
            : (selected == 1 ? world_text("%d Keepsake selected.") : world_text("%d Keepsakes selected.")), selected);
    else
        snprintf(text, sizeof(text), "%s", iv_n ? world_text("Select Keepsakes or hover for details.") : world_text("Imps bring Keepsakes to your Treasury."));
    world_window_plain(iv_x+U(18), iv_y+U(IV_HINT_Y), w-U(36), cap, 1, world_window_ink(armed || (iv_pick && selected) ? WwI_Gold : WwI_Bright), text);
    if (!iv_pick || selected)
        iv_classic_button(IvB_Destroy, hot, armed ? world_text("Confirm") : iv_pick ? world_text("Slot") : world_text("Destroy"), armed, selected > 0 && !iv_locked());
    iv_classic_button(IvB_Close, hot, iv_pick || armed ? world_text("Cancel") : world_text("Close"), false, true);
    if (iv_dd_open)
    {
        const int *r = iv_rect[IvB_List];
        draw_slab64k_background(r[0], r[1], r[2], r[3]);
        for (int i = 0; i < IvS_Count; ++i)
            iv_classic_button(IvB_Row0+i, hot, world_text(iv_sort_label[i]), iv_sort == i, true);
    }
#undef U
}

void world_inventory_draw(void)
{
    iv_test_open();
    if (!iv_on)
        return;
    /* closed when the view is no keeper's view, or another window takes the middle of it */
    TbBool gone;
    if (iv_pick)
    {
        struct Thing *shown = world_creature_window_thing();
        gone = (iv_pick_creature() == NULL) || thing_is_invalid(shown) || (shown->index != iv_pick_thing) ||
            (iv_pick_slot >= world_keepsake_creature_slots(shown));
    } else
        gone = menu_is_active(GMnu_CREATURE_WINDOW);
    if (!world_endless_active() || netstate_dedicated() || (iv_gems() == NULL) || (get_local_view_type() != PVT_DungeonTop) ||
        world_level_window_open() || world_keeper_panel_open() || gone ||
        world_pentagram_screen_open() || world_social_screen_open())
    {
        world_inventory_close();
        return;
    }
    iv_make_order();
    iv_place();
    iv_first = max(0, min(iv_first, IV_ROWS - IV_VIS));
    iv_scroll();
    if (iv_asking && (!iv_selected() || iv_locked()))
        iv_asking = false; /* (its gems went: lost with the last Treasury) */
    int hot_cell = -1;
    const int tip_slot = iv_test_tip(iv_slot_at_pointer(&hot_cell));
    if (tip_slot < 0)
        hot_cell = -1;
    const int hot = iv_hot();
    if (window_style == WinStyle_Classic)
    {
        iv_classic(hot, hot_cell);
        iv_stars();
        iv_tooltip(tip_slot);
        return;
    }
    const TbBool flat = um_host_flat();
    const struct UmStyle stv = {iv_u, flat};
    const int m = flat ? 0 : (int)ceilf(um_window_margin(&stv));
    const int pw = iv_rect[IvB_Panel][2], ph = iv_rect[IvB_Panel][3];
    iv_host.name = "inventory";
    /* (the Library's window's slot: never open with it; choosing a gem, the World Boss window's, over the creature
       window's) */
    iv_host.slot = iv_pick ? UmSl_BossWindow : UmSl_Library;
    if (iv_host.gen < 0x70000000u)
        iv_host.gen = 0x70000000u; /* (its own numbers: those slots are other windows' at other times) */
    const unsigned long t0 = (unsigned long)LbTimerClock();
    char bkey[64];
    snprintf(bkey, sizeof(bkey), "inv %.4f %d %d %d", (double)iv_u, pw, ph, (int)iv_pick);
    TbBool full = um_host_begin(&iv_host, pw + 2 * m, ph + 2 * m, bkey);
    if (um_host_base_begin(&iv_host, bkey))
    {
        if (um_host_glass_begin(&iv_host, bkey))
        {
            /* (choosing a gem it lies over the creature window: a solid ground under the see-through glass, so the
               window's text does not show through between the slots) */
            if (iv_pick && !flat)
                ui_fill_rrect(&iv_host.glass, (float)m, (float)m, (float)(m + pw), (float)(m + ph), 16.0f * iv_u,
                    UIC(26, 16, 12, 255), UIC(10, 7, 6, 255), false);
            um_window(&iv_host.glass, &stv, (float)m, (float)m, (float)(m + pw), (float)(m + ph));
        }
        um_host_glass_down(&iv_host);
        iv_paint(&iv_host.base, &stv, m, true, hot, hot_cell);
        full = true;
    }
    struct UmPart parts[UM_PARTS];
    const int np = iv_parts(parts, m, hot, hot_cell);
    if (um_host_parts(&iv_host, parts, np, full))
    {
        iv_paint(&iv_host.canvas, &stv, m, false, hot, hot_cell);
        um_host_parts_end(&iv_host);
        um_host_painted(&iv_host, t0);
        if ((iv_host.paints <= 3) || (iv_host.paints % 100 == 0))
            SYNCLOG("Keepsakes: the Inventory painted in %lu ms (%dx%d, %s, scale %.2f, %s; %lu paintings)", iv_host.paint_ms,
                pw + 2 * m, ph + 2 * m, full ? "all" : "a part", (double)iv_u, flat ? "palette" : "true colour", iv_host.paints);
    }
    um_host_show(&iv_host, iv_x - m, iv_y - m);
    iv_stars();
    iv_tooltip(tip_slot);
}

#undef RX
#undef RS

TbBool world_inventory_cancel(void)
{
    if (!iv_on)
        return false;
    if (iv_dd_open)
    {
        iv_dd_open = false;
        return true;
    }
    if (iv_asking)
    {
        iv_asking = false;
        return true;
    }
    return false;
}

/* KFX_WORLD_RAPMOUSE=T,attuneslot with KFX_KEEPSAKE_GIVE: follow the click through the
   picker and check the worn gem after the close action has reached the game. */
void world_inventory_attune_mouse_test(long t)
{
    static uint32_t picked;
    struct TbPoint none = {0, 0};
    if (t == 80)
    {
        picked = 0;
        if (!world_inventory_modal() || iv_first * IV_COLS >= iv_n || !iv_rect[IvB_Grid][2])
            return;
        const struct WorldKeepsakeGem *g = &iv_gems()[iv_order[iv_first * IV_COLS]];
        picked = g->id;
        SYNCLOG("Attunement test: picking gem %u new %d", (unsigned)picked, !!(g->flags & WKSF_New));
        LbMouseSetPositionInitial((iv_x + (int)((IV_GX + IV_S/2) * iv_u)) / max(1, pixel_size),
            (iv_y + (int)((IV_GY + IV_S/2) * iv_u)) / max(1, pixel_size));
        mouseControl(MActn_LBUTTONDOWN, &none);
    }
    if (!picked)
        return;
    if (t == 83 || t == 93)
        mouseControl(MActn_LBUTTONUP, &none);
    if (t == 90 && world_inventory_modal() && iv_rect[IvB_Destroy][2])
    {
        const int *r = iv_rect[IvB_Destroy];
        LbMouseSetPositionInitial((r[0] + r[2]/2) / max(1, pixel_size), (r[1] + r[3]/2) / max(1, pixel_size));
        mouseControl(MActn_LBUTTONDOWN, &none);
    }
    if (t == 100)
    {
        const struct WorldKeepsakeSet *set = world_keepsake_set_of(world_creature_window_thing());
        const uint32_t worn = set ? set->gem[0].id : 0;
        const struct WorldKeepsakeGem *gems = iv_gems();
        int fresh = 0, left = 0;
        for (int i = 0; i < WKS_SLOTS; ++i)
        {
            fresh += !!(gems[i].flags & WKSF_New);
            left += gems[i].id == picked;
        }
        SYNCLOG("Attunement test: worn %u still in inventory %d new %d %s", (unsigned)worn, left, fresh,
            worn == picked && !left && !fresh && !iv_on ? "PASS" : "FAIL");
    }
}

TbBool world_inventory_inputs(void)
{
    if (!iv_on || (iv_rect[IvB_Panel][2] == 0))
        return false;
    const TbBool over = iv_in(IvB_Panel) || iv_pick; /* (choosing a gem: the creature window under it waits) */
    if ((wheel_scrolled_up || wheel_scrolled_down) && over)
    {
        if ((iv_in(IvB_Grid) || iv_in(IvB_Bar)) && !iv_dd_open)
            world_inventory_list_scroll(wheel_scrolled_down ? 1 : -1);
        wheel_scrolled_up = wheel_scrolled_down = false; /* (no zoom under the panel) */
    }
    if (right_button_released && over)
    {
        right_button_released = 0;
        right_button_clicked = 0;
        if (!world_inventory_cancel()) /* (the open list or Destroy's question first) */
            world_inventory_close();
        return true;
    }
    if (!left_button_released || !over)
        return false; /* (the map's own clicks under it are kept away by game_is_busy_doing_gui) */
    left_button_released = 0;
    left_button_clicked = 0;
    if (iv_pick && !iv_in(IvB_Panel) && !iv_dd_open)
        return true; /* (a click beside it while choosing: nothing) */
    /* the Sort drop-down: its button opens and shuts its list; while it is open a click takes the row under it, and any
       click shuts it */
    if (iv_dd_open)
    {
        const int b = iv_hot();
        if ((b >= IvB_Row0) && (b <= IvB_RowLast) && (iv_sort != b - IvB_Row0))
        {
            iv_sort = b - IvB_Row0;
            iv_first = 0;
            SYNCLOG("Keepsakes: the Inventory sorted by %s", iv_sort_label[iv_sort]);
        }
        iv_dd_open = false;
        return true;
    }
    if (iv_tool_click(iv_hot())) return true;
    if (iv_hot() == IvB_Sort)
    {
        iv_dd_open = true;
        return true;
    }
    int cell = -1;
    const int slot = iv_slot_at_pointer(&cell);
    if (slot >= 0)
    {
        const struct WorldKeepsakeGem *gems = iv_gems();
        if (gems != NULL)
        {
            const uint32_t was = iv_sel[slot];
            if (iv_pick)
                memset(iv_sel, 0, sizeof(iv_sel)); /* (choosing: one gem at a time) */
            if (!iv_pick && iv_anchor>=0 && iv_sel[iv_anchor] && (lbKeyOn[KC_LSHIFT] || lbKeyOn[KC_RSHIFT])) {
                int start=0;
                while (start<iv_n && iv_order[start]!=iv_anchor) start++;
                if (start<iv_n) for (int k=min(start,cell);k<=max(start,cell);k++)
                    iv_sel[iv_order[k]]=gems[iv_order[k]].id;
            } else iv_sel[slot] = was ? 0 : gems[slot].id;
            iv_anchor=slot;
        }
        iv_asking = false;
        return true;
    }
    const int hot = iv_hot();
    if (iv_pick)
    {
        if ((hot == IvB_Destroy) && (iv_selected() > 0))
        {
            /* Slot: the gem goes to the creature's slot (the server checks it is all still so) */
            struct Thing *creatng = iv_pick_creature();
            int slot_k = -1;
            for (int i = 0; i < WKS_SLOTS; i++)
                if (iv_sel[i] != 0)
                    slot_k = i;
            if ((creatng != NULL) && (slot_k >= 0))
            {
                if (iv_gems()[slot_k].flags&WKSF_Locked) return true;
                if (iv_gems()[slot_k].grade==WKS_GRADE_CURSED && !iv_asking) {
                    iv_asking=true;
                    return true;
                }
                world_keepsake_send_slot(slot_k, creatng, iv_pick_slot);
                SYNCLOG("Keepsakes: this keeper requests slotting gem %u (Inventory slot %d) in %s index %d, slot %d", (unsigned)iv_sel[slot_k],
                    slot_k, thing_model_name(creatng), (int)creatng->index, iv_pick_slot + 1);
            }
            world_inventory_close();
        } else if (hot == IvB_Close) world_inventory_cancel();
        return true;
    }
    switch (hot)
    {
    case IvB_Destroy:
    {
        const int nsel = iv_selected();
        if (nsel == 0) break;
        for (int k=0;k<WKS_SLOTS;k++) if (iv_sel[k] && (iv_gems()[k].flags&WKSF_Locked)) return true;
        if (!iv_asking)
        {
            iv_asking = true; /* (asks first: Confirm / Cancel) */
            break;
        }
        uint64_t mask = 0;
        for (int i = 0; i < WKS_SLOTS; i++)
            if (iv_sel[i] != 0)
                mask |= (uint64_t)1 << i;
        set_players_packet_action(get_my_player(), PckA_WorldKeepsake, (uint32_t)(mask & 0xFFFFFFFFu),
            ((uint32_t)WksPk_Destroy << 24) | (uint32_t)((mask >> 32) & 0xFFFFFFu), 0, 0);
        SYNCLOG("Keepsakes: this keeper destroys %d Keepsake%s", nsel, (nsel == 1) ? "" : "s");
        memset(iv_sel, 0, sizeof(iv_sel));
        iv_asking = false;
        break;
    }
    case IvB_Close:
        if (iv_asking && (iv_selected() > 0))
            iv_asking = false; /* (Cancel) */
        else
            world_inventory_close();
        break;
    default:
        break;
    }
    return true;
}

#ifdef __cplusplus
}
#endif
