/******************************************************************************/
// Endless Keeper - the classic side panel's own layout
/******************************************************************************/
/** @file world_classic_panel.c
 *     The game's own side panel (WINDOW_STYLE=CLASSIC) laid out for its screen and UI scale (2026-12-16). The game makes
 *     its panel's menus 140 x 400 of its units and the panel art runs on to the screen's foot (draw_panel_art_to_bottom):
 *     on a screen taller than 400 units (a small UI scale, a tall screen) the room under the menus was empty. Each input
 *     frame (before the GUI's upkeep, as world_side_panel_place does for the modern panel) the buttons are put where they
 *     belong in that room, from their own places in the game's lists (so a frame's placing never builds on the last):
 *       - the event buttons hang from the screen's foot (their column ends as far above it as it ended above the
 *         panel's foot);
 *       - the Creatures tab shows as many rows as fit (6 at least), its down arrow under the last; the Information tab
 *         its keeper rows likewise (4 at least), its Query button and scroll arrows under them;
 *       - the Rooms, Research and Workshop tabs show their second page's kinds after the first's in a scrollable grid
 *         (world_side_tabs_merge puts them in the first page's list).
 *     A button the panel doesn't show is put off the screen (drawn out of sight, never under the pointer).
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_classic_panel.h"

#include <stdlib.h>
#include <string.h>

#include "bflib_basics.h"
#include "bflib_guibtns.h"
#include "bflib_mouse.h"
#include "bflib_video.h"
#include "config_creature.h"
#include "config_keeperfx.h"
#include "config_magic.h"
#include "config_terrain.h"
#include "config_trapdoor.h"
#include "local_camera.h"
#include "front_input.h"
#include "kjm_input.h"
#include "creature_control.h"
#include "creature_states.h"
#include "dungeon_data.h"
#include "frontend.h"
#include "frontmenu_ingame_tabs.h"
#include "game_legacy.h"
#include "gui_frontmenu.h"
#include "keeperfx.hpp"
#include "map_events.h"
#include "world_progress.h"
#include "net_state.h"
#include "player_data.h"
#include "player_utils.h"
#include "room_data.h"
#include "magic_powers.h"
#include "scrcapt.h"
#include "sprites.h"
#include "thing_creature.h"
#include "thing_data.h"
#include "thing_navigate.h"
#include "thing_physics.h"
#include "vidmode.h"
#include "kfx/renderer/RendererManager.h"
#include "post_inc.h"

/* The game's lists' places (its units; frontmenu_ingame_tabs_data.cpp) */
#define CP_PANEL_W 140
#define CP_PANEL_H 400
#define CP_CELL_Y 238       /* the grids' first row */
#define CP_CELL_STEP 38
#define CP_CELL_FRAME 46    /* a cell's frame as drawn (128% of its 36) */
#define CP_CR_ARROW_Y 364   /* the Creatures tab's down arrow under its sixth row */
#define CP_CR_STEP 24
#define CP_Q_BTN_Y 374      /* the Information tab's Query button and arrows under its fourth keeper row */
#define CP_Q_STEP 24
#define CP_FOOT_AIR 4       /* kept clear above the screen's foot */

static int cp_upp = 16;
static int cp_cr_rows = 6, cp_q_rows = 4;

TbBool world_classic_panel_on(void)
{
    return (window_style == WinStyle_Classic) && !netstate_dedicated() && (menu_id_to_number(GMnu_MAIN) >= 0);
}

int world_classic_panel_upp(void)
{
    return world_classic_panel_on() ? cp_upp : 16;
}

/** The units per pixel create_menu gave the panel's menus (the same reckoning), checked against the menu's width. */
static int cp_menu_upp(const struct GuiMenu *gmnu)
{
    int upp = min((int)units_per_pixel, (int)units_per_pixel_min * 16 / 10);
    if (CP_PANEL_W * upp > RendererPhysicalWidth() * 16)
        upp = RendererPhysicalWidth() * 16 / CP_PANEL_W;
    if (CP_PANEL_H * upp > RendererPhysicalHeight() * 16)
        upp = RendererPhysicalHeight() * 16 / CP_PANEL_H;
    if ((CP_PANEL_W * upp + 8) / 16 != gmnu->width) /* (made at another size: its width tells) */
        upp = max(1, (gmnu->width * 16 + CP_PANEL_W / 2) / CP_PANEL_W);
    return max(upp, 1);
}

static void cp_put(struct GuiButton *gbtn, const struct GuiMenu *gmnu, const struct GuiButtonInit *init, int dy)
{
    gbtn->scr_pos_x = gmnu->pos_x + (init->scr_pos_x * cp_upp + 8) / 16;
    gbtn->pos_x = gmnu->pos_x + (init->pos_x * cp_upp + 8) / 16;
    gbtn->scr_pos_y = gmnu->pos_y + ((init->scr_pos_y + dy) * cp_upp + 8) / 16;
    gbtn->pos_y = gmnu->pos_y + ((init->pos_y + dy) * cp_upp + 8) / 16;
}

static void cp_away(struct GuiButton *gbtn)
{
    gbtn->scr_pos_x = gbtn->pos_x = -4000;
    gbtn->scr_pos_y = gbtn->pos_y = -4000;
}

static TbBool cp_grid_menu(MenuID ident)
{
    return (ident == GMnu_ROOM) || (ident == GMnu_SPELL) || (ident == GMnu_TRAP);
}

static TbBool cp_is_cell(const struct GuiButtonInit *init)
{
    return (init->width == 32) && (init->height == 36) && (init->scr_pos_y >= CP_CELL_Y);
}

static int cp_cell_row(const struct GuiButtonInit *init)
{
    return (init->scr_pos_y - CP_CELL_Y + CP_CELL_STEP / 2) / CP_CELL_STEP;
}

/** A menu's buttons in the order of its list (each made in the first free place: in order); calls back each with its
 *  init. */
typedef void (*CpEach)(struct GuiMenu *gmnu, struct GuiButton *gbtn, const struct GuiButtonInit *init, int n, void *data);
static void cp_each(struct GuiMenu *gmnu, CpEach fn, void *data)
{
    int n = 0;
    for (int i = 0; i < ACTIVE_BUTTONS_COUNT; i++)
    {
        struct GuiButton *gbtn = &active_buttons[i];
        if (((gbtn->flags & LbBtnF_Active) == 0) || (gbtn->gmenu_idx != gmnu->number))
            continue;
        if ((gmnu->buttons == NULL) || (gmnu->buttons[n].gbtype == -1))
            break;
        fn(gmnu, gbtn, &gmnu->buttons[n], n, data);
        n++;
    }
}

/* the event buttons: as far down as the room under the panel's menu goes */
static void cp_main_btn(struct GuiMenu *gmnu, struct GuiButton *gbtn, const struct GuiButtonInit *init, int n, void *data)
{
    (void)n;
    const int extra = *(const int *)data;
    if ((init->id_num >= BID_MSG_EV01) && (init->id_num <= BID_MSG_EV13))
        cp_put(gbtn, gmnu, init, extra);
}

/* One scroll position per tab. The Query list pins the local keeper, as Creatures pins the Imp. */
struct CpList {
    int top, rows, last;
};
static struct CpList cp_lists[4];

static struct CpList *cp_list(MenuID menu)
{
    switch (menu)
    {
    case GMnu_ROOM: return &cp_lists[0];
    case GMnu_SPELL: return &cp_lists[1];
    case GMnu_TRAP: return &cp_lists[2];
    case GMnu_QUERY: return &cp_lists[3];
    default: return NULL;
    }
}

static void cp_scroll(struct CpList *list, int delta)
{
    list->top = max(0, min(list->last, list->top + delta));
    if (list == cp_list(GMnu_QUERY))
        query_tab_top = list->top;
}

static int cp_direction(const struct GuiButton *gbtn)
{
    return gbtn->sprite_idx == GPS_rpanel_rpanel_btn_up_act ? -1 : 1;
}

void world_classic_scroll_click(struct GuiButton *gbtn)
{
    struct CpList *list = cp_list(get_active_menu(gbtn->gmenu_idx)->ident);
    if (list && world_classic_panel_on())
        cp_scroll(list, cp_direction(gbtn));
}

void world_classic_scroll_maintain(struct GuiButton *gbtn)
{
    const struct CpList *list = cp_list(get_active_menu(gbtn->gmenu_idx)->ident);
    gbtn->flags &= ~(LbBtnF_Visible | LbBtnF_Enabled);
    if (!world_classic_panel_on() || !list || !list->last)
        return;
    gbtn->flags |= LbBtnF_Visible;
    if (cp_direction(gbtn) < 0 ? list->top > 0 : list->top < list->last)
        gbtn->flags |= LbBtnF_Enabled;
}

static void cp_arrow(struct GuiMenu *menu, struct GuiButton *gbtn, int x, int y)
{
    if (!cp_list(menu->ident)->last)
    {
        cp_away(gbtn);
        return;
    }
    x += cp_direction(gbtn) > 0 ? 22 : 0;
    gbtn->pos_x = gbtn->scr_pos_x = menu->pos_x + (x * cp_upp + 8) / 16;
    gbtn->pos_y = gbtn->scr_pos_y = menu->pos_y + (y * cp_upp + 8) / 16;
}

static void cp_grid_btn(struct GuiMenu *gmnu, struct GuiButton *gbtn, const struct GuiButtonInit *init, int n, void *data)
{
    (void)n;
    const struct CpList *list = (const struct CpList *)data;
    if (init->click_event == world_classic_scroll_click)
        cp_arrow(gmnu, gbtn, 47, CP_CELL_Y + list->rows * CP_CELL_STEP + 6);
    else if (cp_is_cell(init))
    {
        const int row = cp_cell_row(init) - list->top;
        if (row < 0 || row >= list->rows)
            cp_away(gbtn);
        else
            cp_put(gbtn, gmnu, init, -list->top * CP_CELL_STEP);
    }
    else if (init->scr_pos_x == 78 && init->scr_pos_y == 188 && init->width == 52)
        cp_away(gbtn);
}

/* the Creatures tab */
static void cp_creature_btn(struct GuiMenu *gmnu, struct GuiButton *gbtn, const struct GuiButtonInit *init, int n, void *data)
{
    const int arrow_row = *(const int *)data;
    /* Both scroll arrows sit together under the last visible row. */
    if (n == 3 || n == 4)
    {
        cp_put(gbtn, gmnu, init, CP_CR_STEP * (arrow_row - 6));
        return;
    }
    if (n < 5)
        return;
    if ((int)(init->btype_value & LbBFeF_IntValueMask) >= cp_cr_rows)
        cp_away(gbtn);
    else
        cp_put(gbtn, gmnu, init, 0);
}

/* the Information tab */
static void cp_query_btn(struct GuiMenu *gmnu, struct GuiButton *gbtn, const struct GuiButtonInit *init, int n, void *data)
{
    const int under_row = *(const int *)data;
    const int footer = CP_Q_BTN_Y + CP_Q_STEP * (under_row - 4);
    if (init->click_event == world_classic_scroll_click)
    {
        cp_arrow(gmnu, gbtn, 16, footer - 2);
        return;
    }
    if (n == 1)
    {
        cp_away(gbtn);
        return;
    }
    if (n == 0)
    {
        cp_put(gbtn, gmnu, init, footer - CP_Q_BTN_Y);
        const int x = cp_list(GMnu_QUERY)->last ? 74 : 44;
        gbtn->pos_x = gbtn->scr_pos_x = gmnu->pos_x + (x * cp_upp + 8) / 16;
        return;
    }
    if (n < 7)
        return;
    if (init->content.lval >= cp_q_rows)
        cp_away(gbtn);
    else
        cp_put(gbtn, gmnu, init, 0);
}

static void cp_test_tick(void);

void world_classic_panel_place(void)
{
    if (!world_classic_panel_on())
        return;
    struct GuiMenu *mm = get_active_menu(menu_id_to_number(GMnu_MAIN));
    cp_upp = cp_menu_upp(mm);
    /* the room from the panel's top to the screen's foot, in its units */
    const int room = (int)(((long)MyScreenHeight - mm->pos_y) * 16 / cp_upp);
    const int extra = max(0, room - CP_PANEL_H);
    cp_cr_rows = max(6, min(CREATURE_TAB_ROWS_MAX, 6 + (room - CP_FOOT_AIR - (CP_CR_ARROW_Y + CP_CR_STEP)) / CP_CR_STEP));
    cp_q_rows = max(4, min(QUERY_TAB_ROWS_MAX, 4 + (room - CP_FOOT_AIR - (CP_Q_BTN_Y + 20)) / CP_Q_STEP));
    creature_tab_rows = cp_cr_rows;
    query_tab_rows = cp_q_rows;
    cp_each(mm, cp_main_btn, (void *)&extra);
    for (int k = 0; k < ACTIVE_MENUS_COUNT; k++)
    {
        struct GuiMenu *gmnu = &active_menus[k];
        if ((gmnu->visual_state == 0) || (gmnu->buttons == NULL) || (gmnu->ident == GMnu_MAIN))
            continue;
        if (cp_grid_menu(gmnu->ident))
        {
            int total = 0;
            for (const struct GuiButtonInit *b = gmnu->buttons; b->gbtype != -1; ++b)
                if (cp_is_cell(b))
                    total = max(total, cp_cell_row(b) + 1);
            struct CpList *list = cp_list(gmnu->ident);
            const int space = room - CP_CELL_Y - (CP_CELL_FRAME - CP_CELL_STEP);
            list->rows = total <= space / CP_CELL_STEP ? total : max(1, (space - 24 - CP_FOOT_AIR) / CP_CELL_STEP);
            list->last = max(0, total - list->rows);
            cp_scroll(list, 0);
            cp_each(gmnu, cp_grid_btn, list);
        } else if (gmnu->ident == GMnu_CREATURE)
        {
            const int arrow_row = max(6, min(cp_cr_rows, (int)no_of_breeds_owned));
            cp_each(gmnu, cp_creature_btn, (void *)&arrow_row);
        } else if (gmnu->ident == GMnu_QUERY)
        {
            struct CpList *list = cp_list(GMnu_QUERY);
            const int keepers = world_info_panel_keepers();
            list->rows = cp_q_rows;
            list->last = max(0, keepers - cp_q_rows);
            cp_scroll(list, 0);
            const int under_row = max(4, min(cp_q_rows, keepers));
            cp_each(gmnu, cp_query_btn, (void *)&under_row);
        }
    }
    if ((wheel_scrolled_up || wheel_scrolled_down) && !menu_is_active(GMnu_CREATURE) &&
        world_classic_panel_list_at(GetMouseX(), GetMouseY()))
    {
        world_classic_panel_list_scroll(wheel_scrolled_down ? 1 : -1);
        wheel_scrolled_up = wheel_scrolled_down = false;
    }
    cp_test_tick();
}

static const struct GuiMenu *cp_scrollable(void)
{
    if (!world_classic_panel_on() || !local_state.show_gui || get_local_view_type() != PVT_DungeonTop ||
        a_menu_window_is_active())
        return NULL;
    for (int k = 0; k < ACTIVE_MENUS_COUNT; ++k)
    {
        const struct GuiMenu *m = &active_menus[k];
        if (!menu_is_shown(m) || m->visual_state != 2)
            continue;
        const struct CpList *list = cp_list(m->ident);
        if ((list && list->last) || (m->ident == GMnu_CREATURE && no_of_breeds_owned > cp_cr_rows))
            return m;
    }
    return NULL;
}

TbBool world_classic_panel_list_at(long x, long y)
{
    const struct GuiMenu *m = cp_scrollable();
    if (!m || x < m->pos_x || x >= m->pos_x + m->width)
        return false;
    const struct CpList *list = cp_list(m->ident);
    const TbBool grid = cp_grid_menu(m->ident);
    const int first = grid ? CP_CELL_Y + 4 : list ? m->buttons[7].pos_y : m->buttons[5].pos_y;
    const int end = first + (list ? list->rows : cp_cr_rows) * (grid ? CP_CELL_STEP : CP_CR_STEP);
    return y >= m->pos_y + (first * cp_upp + 8) / 16 && y < m->pos_y + (end * cp_upp + 8) / 16;
}

void world_classic_panel_list_scroll(int rows)
{
    const struct GuiMenu *m = cp_scrollable();
    if (!m)
        return;
    struct CpList *list = cp_list(m->ident);
    if (list)
        cp_scroll(list, rows);
    else
        top_of_breed_list = (char)max(0, min((int)no_of_breeds_owned - cp_cr_rows, top_of_breed_list + rows));
}

TbBool world_classic_panel_mouse_over(void)
{
    if (!world_classic_panel_on() || !local_state.show_gui || (get_local_view_type() != PVT_DungeonTop))
        return false;
    const struct GuiMenu *mm = get_active_menu(menu_id_to_number(GMnu_MAIN));
    if (!menu_is_shown(mm))
        return false;
    const long mx = GetMouseX(), my = GetMouseY();
    return (mx >= mm->pos_x) && (mx < mm->pos_x + mm->width) && (my >= mm->pos_y + mm->height) && (my < (long)MyScreenHeight);
}

/******************************************************************************/
/* Test hook KFX_CLASSIC_TEST=L (single player, the classic style; 2026-12-16): at turn 60 every room and power is given,
   one creature of each kind made on the heart and ten events of the player's raised; at turn 110 a screenshot
   (scrshots/classic_base.png); from turn 150 every 50 turns Rooms, Research, Workshop, Creatures and Information are
   opened and 25 turns later logged ("Classic panel test": rows, the page button, the lowest button's foot against the
   screen's, the event buttons' y range, the UI scale) and saved as scrshots/classic_<tab>.png. */

static void cp_test_log(const char *what)
{
    int foot = -1, ev_top = 99999, ev_foot = -1, page = 0;
    for (int i = 0; i < ACTIVE_BUTTONS_COUNT; i++)
    {
        const struct GuiButton *gbtn = &active_buttons[i];
        if (((gbtn->flags & LbBtnF_Active) == 0) || (gbtn->scr_pos_y < -1000))
            continue;
        const struct GuiMenu *gmnu = get_active_menu(gbtn->gmenu_idx);
        if (!menu_is_shown(gmnu))
            continue;
        if ((gbtn->id_num >= BID_MSG_EV01) && (gbtn->id_num <= BID_MSG_EV13))
        {
            ev_top = min(ev_top, (int)gbtn->scr_pos_y);
            ev_foot = max(ev_foot, (int)(gbtn->scr_pos_y + gbtn->height));
            continue;
        }
        if (gmnu->ident == GMnu_MAIN)
            continue;
        if ((gbtn->flags & LbBtnF_Visible) != 0)
            foot = max(foot, (int)(gbtn->scr_pos_y + gbtn->height));
        if (((gbtn->id_num == BID_ROOM_NXPG) || (gbtn->id_num == BID_POWER_NXPG) || (gbtn->id_num == BID_MNFCT_NXPG)) &&
            ((gbtn->flags & LbBtnF_Visible) != 0))
            page = 1;
    }
    SYNCLOG("Classic panel test: %s: creature rows %d, keeper rows %d, page button %s, lowest button's foot %d of %d, "
        "event buttons y %d..%d, panel %dx%d at units x%d, UI scale %d%%", what, cp_cr_rows, cp_q_rows, page ? "shown" : "none",
        foot, (int)MyScreenHeight, ev_top, ev_foot, (int)get_active_menu(menu_id_to_number(GMnu_MAIN))->width,
        (int)get_active_menu(menu_id_to_number(GMnu_MAIN))->height, cp_upp, ui_scale_percent);
}

static void cp_test_tick(void)
{
    static int mode = -1;
    if (mode < 0)
    {
        const char *v = getenv("KFX_CLASSIC_TEST");
        mode = !v ? 0 : v[0] == 'S' ? 2 : v[0] == 'L' ? 1 : 0;
    }
    if (!mode)
        return;
    static GameTurn last = 0;
    const GameTurn t = game.play_gameturn;
    if (t == last)
        return;
    last = t;
    if (t == 60)
    {
        make_all_rooms_researchable(my_player_number);
        make_available_all_researchable_rooms(my_player_number);
        make_all_powers_researchable(my_player_number);
        make_available_all_researchable_powers(my_player_number);
        if (mode == 2)
        {
            make_available_all_traps(my_player_number);
            make_available_all_doors(my_player_number);
        }
        int made = 0, events = 0;
        const struct Thing *heart = get_player_soul_container(my_player_number);
        for (ThingModel cm = 1; thing_exists(heart) && (cm < game.conf.crtr_conf.model_count); cm++)
        {
            if ((creature_stats_get(cm)->model_flags & CMF_IsSpectator) != 0)
                continue;
            struct Coord3d pos = heart->mappos;
            struct Thing *crt = create_creature(&pos, cm, my_player_number);
            if (!thing_exists(crt))
                continue;
            pos.z.val = get_thing_height_at(crt, &pos);
            move_thing_in_map(crt, &pos);
            if (thing_in_wall_at(crt, &crt->mappos))
                move_creature_to_nearest_valid_position(crt);
            made++;
        }
        static const EventKind kinds[10] = {EvKind_NewCreature, EvKind_CreatrIsAnnoyed, EvKind_CreatrHungry,
            EvKind_AreaDiscovered, EvKind_TreasureRoomFull, EvKind_NeedTreasureRoom, EvKind_NoMoreLivingSet,
            EvKind_CreaturePayday, EvKind_RoomLost, EvKind_WorkRoomUnreachable};
        for (int k = 0; (k < 10) && thing_exists(heart); k++)
            events += !event_is_invalid(event_create_event(heart->mappos.x.val + (k - 5) * 256, heart->mappos.y.val,
                kinds[k], my_player_number, 0));
        /* (levels on the rooms, powers and traps: their badges, one and two digits) */
        for (int r = 0; r < 27; r++) /* (world_progress.c's WRL_ROOMS) */
            game.world_room_level[my_player_number][r] = (unsigned char)(2 + (r * 5) % 13);
        SYNCLOG("Classic panel test: every room and power given, %d creatures made, %d events raised", made, events);
    }
    if (t == 110)
    {
        cp_test_log("base");
        take_screenshot("scrshots/classic_base.png");
    }
    static const MenuID tabs[5] = {GMnu_ROOM, GMnu_SPELL, GMnu_TRAP, GMnu_CREATURE, GMnu_QUERY};
    static const char *names[5] = {"rooms", "research", "workshop", "creatures", "info"};
    for (int i = 0; i < 5; i++)
    {
        const GameTurn at = 150 + 50 * (GameTurn)i;
        if (t == at)
            set_menu_mode(tabs[i]);
        if (t == at + 25)
        {
            cp_test_log(names[i]);
            char fname[64];
            snprintf(fname, sizeof(fname), "scrshots/classic_%s.png", names[i]);
            take_screenshot(fname);
        }
        if (mode == 2 && t == at + 30)
        {
            const struct GuiMenu *m = cp_scrollable();
            if (m && world_classic_panel_list_at(m->pos_x + m->width / 2, m->pos_y + 310 * cp_upp / 16))
                world_classic_panel_list_scroll(1000);
        }
        if (mode == 2 && t == at + 40)
        {
            const struct CpList *list = cp_list(tabs[i]);
            SYNCLOG("Classic scroll test: %s at %d of %d", names[i], list ? list->top : top_of_breed_list,
                list ? list->last : max(0, (int)no_of_breeds_owned - cp_cr_rows));
            char fname[64];
            snprintf(fname, sizeof(fname), "scrshots/classic_%s_end.png", names[i]);
            take_screenshot(fname);
        }
    }
    if (t > 400)
        mode = 0;
}
