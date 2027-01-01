/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file front_main.c
 *     Endless Keeper: the main menu and its pages, one page at a time over a live background (2026-12-07).
 * @par Purpose:
 *     The user's main menu (tools\keeperfx-engine-patch\main-menu-2026-12-07\SPEC.md): "It retains its Molten design.
 *     The panel background needs to be removed so only the buttons are placed", "Place the title that the Launcher uses
 *     in the top right corner" (since 2026-12-08: "Keep the title header in the middle but top of screen", and "move
 *     the main menu to the middle"), the buttons "Singleplayer, Multiplayer, Options, Quit Game", and "Just like minecraft's
 *     main menu, it keeps the background playing it scenery and just loads the content of the menus" (the background:
 *     front_scenery.c). Singleplayer lists the player's worlds (Play Selected World, Create New World, Delete), or opens
 *     Create World when there is none; Multiplayer opens the World List (a world goes online from its pause menu).
 *     Each page is a set of frontend buttons for the mouse, touch and typing, placed every frame from a layout made for
 *     the screen's size, its safe area and UI_SCALE, and painted here together in true colour (the software renderer:
 *     the same, reduced to the palette). WINDOW_STYLE=CLASSIC keeps the old menus.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_text.h"
#include "front_main.h"
#include "front_classic.h"
#include "bflib_vidraw.h"
#include "custom_sprites.h"
#include "sprites.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <spng.h>

#include "globals.h"
#include "bflib_basics.h"
#include "bflib_datetm.h"
#include "bflib_guibtns.h"
#include "bflib_inputctrl.h"
#include "bflib_keybrd.h"
#include "bflib_video.h"
#include "bflib_vidraw.h"
#include "vidfade.h"
#include "world_gen.h"
#include "world_colours.h"
#include "bflib_sndlib.h"
#include "builtin_server.h"
#include "config_keeperfx.h"
#include "config_strings.h"
#include "front_input.h"
#include "front_scenery.h"
#include "world_curtain.h"
#include <SDL3/SDL.h>
#include "frontend.h"
#include "gui_draw.h"
#include "gui_frontbtns.h"
#include "gui_frontmenu.h"
#include "kjm_input.h"
#include "net_state.h"
#include "ui_molten.h"
#include "ui_edit.h"
#include "bflib_string.h"
#include "ui_safe_area.h"
#include "world_menu.h"
#include "frontmenu_saves.h"
#include "kfx/renderer/RendererManager.h"
#include "world_game_menu.h"
#include "world_game_rules.h"
#include "world_dm_arena.h"
#include "gui_parchment.h"
#include "front_simple.h"
#include "dm_lobby.h"
#include "player_profile.h"
#include "player_card.h"
#include "front_network.h"
#include "world_loading.h"
#include "chat_box.h"
#include "config.h"
#include "config_creature.h"
#include "config_magic.h"
#include "config_terrain.h"
#include "config_trapdoor.h"
#include "creature_graphics.h"
#include "world_rules_screen.h"
#ifdef KFX_ANDROID
#include "kfx/save/SaveManager.h" /* (the main menu's Load Game row) */
#include "keeperfx.hpp" /* (continue_game_option_available: its Continue Game row) */
#endif
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif
/******************************************************************************/
/* the launcher's title (launcher/header.png, as the launcher cuts it: front_title_png.c) */
extern const unsigned char front_title_png[];
extern const unsigned int front_title_png_size;
/* the menus' pointer in high resolution (res/menu_cursor.png, the user's picture: front_cursor_png.c) */
extern const unsigned char front_cursor_png[];
extern const unsigned int front_cursor_png_size;
#define FM_TITLE_W 850.0f
#define FM_TITLE_H 311.0f

/* The buttons' hover ids (a button's content.lval, an edit box's btype_value): the main menu's are the old main menu's
   own; the pages' are frontend_button_info's empty entries, so the stock look-ups by them stay inside it. */
enum FmId {
    FmI_None = 0,
    FmI_Single = 118, FmI_Multi = 4, FmI_Profile = 96, FmI_Options = 97, FmI_Quit = 5,
    FmI_Campaign = 2, FmI_Continue = 8, FmI_MapPacks = 106, FmI_Load = 3, FmI_Scores = 104, /* (Android's rows) */
    FmI_Row0 = 41, /* the list's rows: FmI_Row0 .. FmI_Row0 + FM_ROWS - 1 */
    FmI_Play = 49, FmI_New = 50, FmI_Delete = 51, FmI_Back = 52,
    FmI_DelYes = 74, FmI_DelNo = 75,
    FmI_Name = 76, FmI_Seed = 77, FmI_Create = 78, FmI_Cancel = 79,
    FmI_WorldList = 80, FmI_Online = 82, FmI_MpBack = 89,
    FmI_Up = 90, FmI_Down = 91,
    FmI_Discord = 81, FmI_GitHub = 93, FmI_Kofi = 94, /* the icons under Quit Game (2026-12-08) */
    FmI_Rename = 57, FmI_RenName = 58, FmI_RenOk = 59, FmI_RenNo = 60, /* Rename World (2026-12-08) */
    FmI_Version = 95, /* the version line, placed at the screen's foot (2026-12-08) */
    FmI_Faction = 61, FmI_Keeper = 62, FmI_Undead = 63,
    FmI_Type = 107, FmI_Customize = 108,
    FmI_Rules = 105, /* Create World's Game Rules (2026-12-10: world_rules_screen.c) */
    FmI_Deathmatch = 157, FmI_DmSeed, FmI_DmGenerate, /* Multiplayer */
    FmI_Slot = 161, FmI_Pin = FmI_Slot+4*DmMaxRealms,
    FmI_Choice = 20, /* The popup needs its own range below FmI_Row0. */
    FmI_Chat = 119, FmI_ChoiceEnd = FmI_Choice+DmMaxRealms+1, FmI_DmBulk = 248,
    FmI_General, FmI_TeamChat, FmI_Send, FmI_Ready, FmI_MapType, FmI_SelectMap, FmI_Biome,
};
#define FM_ROWS 8
#define FM_IDS 256
_Static_assert(FmI_ChoiceEnd <= FmI_Row0 && FmI_Pin+DmMaxRealms <= FmI_DmBulk && FmI_Biome < FM_IDS,
    "Deathmatch button ranges overlap");

enum FmPageKind { FmP_None = 0, FmP_Main, FmP_Worlds, FmP_Create, FmP_Multi };
enum FmKind { FmK_Button = 0, FmK_Input, FmK_Label, FmK_Heading, FmK_Note, FmK_List, FmK_Row, FmK_Arrow, FmK_Icon, FmK_Difficulty, FmK_DmMap, FmK_DmCard, FmK_DmCell, FmK_DmPin, FmK_DmOption, FmK_DmWarn };

struct FmBox {
    float x0, y0, x1, y1;
};

/** One thing on a page: a button, an input, words, the list and its rows. */
struct FmEl {
    unsigned char kind;
    unsigned char id;      /* its frontend button (0: none: painted only) */
    unsigned char off;     /* greyed */
    unsigned char style;   /* a button: UmB_*; a row: 1 chosen, 2 can't be loaded; an arrow: 0 up, 1 down */
    unsigned char align;   /* words: 0 left, 1 centre, 2 right */
    struct FmBox r;
    float px;              /* the words' size */
    const char *text;
    const char *text2;     /* a row's second line; an input's hint */
};

#define FM_ELS 202
struct FmPage {
    int page;
    float u;               /* the Molten pieces' unit (pixels) */
    struct FmBox title;    /* the main menu's title */
    struct FmBox version;  /* the main menu's version line (its text's line box) */
    int n;
    int first_input;       /* a popup leaves the elements below it painted, but out of the hit test */
    struct FmEl el[FM_ELS];
};

/** A button's state as draw_gui found it this frame (its draw callback). */
struct FmBtnState {
    unsigned char seen, enabled, hot, down;
};

/******************************************************************************/
static struct FmBtnState fm_st[FM_IDS];
static struct FmPage fm_pg;
static unsigned long fm_frame = 1;      /* the page is laid out again when this changes */
static unsigned long fm_built = 0;
static unsigned long fm_draws = 0;      /* frames drawn: the page's own work runs once a frame */
static unsigned long fm_ticked = 0;
static struct UmHost fm_host, fm_title_host;

/* the Singleplayer page */
static int fm_count = 0;                /* the worlds listed */
static int fm_sel = 0;                  /* the chosen one */
static int fm_scroll = 0;
static int fm_vis = 4;                  /* the rows the list shows (the layout's) */
static TbBool fm_confirm = false;       /* Delete asks first */
static TbBool fm_renaming = false;      /* Rename World: the chosen world's new name being typed */
static char fm_rename[33] = "";
static TbClockMSec fm_click_at = 0;     /* a double click plays */
static int fm_click_row = -1;
static char fm_row_name[FM_ROWS][64];
static char fm_row_detail[FM_ROWS][96];
static char fm_confirm_text[192];
/* the Create World page */
static char fm_name[33] = "";
static char fm_seed[33] = "";
static int fm_create_back = FeSt_MAIN_MENU;
static char fm_status[256] = "";        /* a line under the buttons: what it does, why it failed */

static void fm_click(struct GuiButton *gbtn);
static void fm_input_done(struct GuiButton *gbtn);
static void fm_draw(struct GuiButton *gbtn);
static void fm_place(struct GuiButton *gbtn);

/******************************************************************************/

TbBool front_main_modern(void)
{
    return (window_style != WinStyle_Classic) && !netstate_dedicated();
}

TbBool front_main_family(int state)
{
    switch (state)
    {
    case FeSt_MAIN_MENU: case FeSt_FELOAD_GAME: case FeSt_NET_SERVICE: case FeSt_NET_SESSION: case FeSt_NET_START:
    case FeSt_LEVEL_STATS: case FeSt_HIGH_SCORES: case FeSt_UNUSED_STATE1: case FeSt_FEOPTIONS: case FeSt_FEDEFINE_KEYS:
    case FeSt_LEVEL_SELECT: case FeSt_MAPPACK_SELECT: case FeSt_CAMPAIGN_SELECT: case FeSt_SKIRMISH_LOBBY:
    case FeSt_ENDLESS_MENU: case FeSt_ENDLESS_LOAD: case FeSt_WORLD_LIST:
    case FeSt_SP_WORLDS: case FeSt_SP_CREATE: case FeSt_MP_MENU:
        return true;
    default:
        return false;
    }
}

static int fm_page_of(int state)
{
    if (netstate_dedicated() || (!front_main_modern() && (state != FeSt_SP_WORLDS) && (state != FeSt_SP_CREATE)))
        return FmP_None;
    switch (state)
    {
    case FeSt_MAIN_MENU: return FmP_Main;
    case FeSt_SP_WORLDS: return FmP_Worlds;
    case FeSt_SP_CREATE: return FmP_Create;
    case FeSt_MP_MENU: return FmP_Multi;
    default: return FmP_None;
    }
}

/* (the classic look: where the World List was opened from - its Back goes there) */
static int fm_wl_from = 0;

int front_main_redirect(int from, int nstate)
{
    if ((nstate == FeSt_WORLD_LIST) && ((from == FeSt_MP_MENU) || (from == FeSt_ENDLESS_MENU)))
        fm_wl_from = from;
    if (!front_main_modern())
    {
        /* the classic look (the user, 2026-12-16: "The Multiplayer screen should be reworked to the one that the modern
           ui has."): the main menu's Multiplayer opens the World List's page (no Online, LAN or Skirmish), and the
           World List opened from it goes back to it */
        if ((nstate == FeSt_NET_SERVICE) && (from == FeSt_MAIN_MENU))
            return FeSt_MP_MENU;
        if ((nstate == FeSt_ENDLESS_MENU) && (from == FeSt_WORLD_LIST) && (fm_wl_from == FeSt_MP_MENU))
            return FeSt_MP_MENU;
        if (!netstate_dedicated() && ((nstate == FeSt_ENDLESS_MENU) || (nstate == FeSt_ENDLESS_LOAD)))
            return FeSt_SP_WORLDS;
        return nstate;
    }
    switch (nstate)
    {
    case FeSt_ENDLESS_MENU:
        /* the old Endless menu's place: the World List's Back is Multiplayer's; a world left goes to the main menu */
        return (from == FeSt_WORLD_LIST) ? FeSt_MP_MENU : FeSt_MAIN_MENU;
    case FeSt_ENDLESS_LOAD:
        return FeSt_SP_WORLDS;
    case FeSt_MAIN_MENU:
        return (from == FeSt_NET_SERVICE) ? FeSt_MP_MENU : FeSt_MAIN_MENU;
    default:
        return nstate;
    }
}

int front_main_back_state(int state)
{
    switch (state)
    {
    case FeSt_SP_CREATE:
        return fm_create_back;
    case FeSt_SP_WORLDS:
    case FeSt_MP_MENU:
    default:
        return FeSt_MAIN_MENU;
    }
}

/******************************************************************************/
/* The layout */

static int fm_id(const struct GuiButton *gbtn)
{
    const long id = (gbtn->gbtype == LbBtnT_EditBox) ? (long)(gbtn->btype_value & LbBFeF_IntValueMask) : gbtn->content.lval;
    return ((id > 0) && (id < FM_IDS)) ? (int)id : 0;
}

static const char *fm_label(int id)
{
    switch (id)
    {
    case FmI_Single: return world_text("Singleplayer");
    case FmI_Deathmatch: return world_text("Deathmatch");
    case FmI_Multi: return world_text("Multiplayer");
    case FmI_Profile: return world_text("Player Profile");
    case FmI_Options: return world_text("Options");
    case FmI_Quit: return world_text("Quit Game");
    case FmI_Campaign: return get_string(GUIStr_MnuCampaign);
    case FmI_Play: return world_text("Play Selected World");
    case FmI_New: return world_text("Create New World");
    case FmI_Delete: return world_text("Delete");
    case FmI_Back: return world_text("Back");
    case FmI_DelYes: return world_text("Delete");
    case FmI_DelNo: return world_text("Cancel");
    case FmI_Rename: return world_text("Rename World");
    case FmI_RenOk: return world_text("Rename");
    case FmI_RenNo: return world_text("Cancel");
    case FmI_Create: return world_text("Create World");
    case FmI_Cancel: return world_text("Cancel");
    case FmI_Rules: return world_text("Game Rules");
    case FmI_Online: return world_text("My Stats");
    case FmI_WorldList: return world_text("World List");
    case FmI_MpBack: return world_text("Back");
    default:
        return ((id > 0) && (id < FRONTEND_BUTTON_INFO_COUNT)) ? get_string(frontend_button_info[id].capstr_idx) : "";
    }
}

/** Pixels per design unit: a 640x480 screen's pixel, times UI_SCALE. */
static float fm_unit(void)
{
    const float sw = (float)MyScreenWidth, sh = (float)MyScreenHeight;
    const float scale = (ui_scale_percent > 0) ? (float)ui_scale_percent / 100.0f : 1.0f;
    return fmaxf(0.5f, fminf(sh / 480.0f, sw / 640.0f) * scale);
}

static void fm_safe(struct FmBox *s)
{
    s->x0 = (float)ui_safe_left;
    s->y0 = (float)ui_safe_top;
    s->x1 = (float)ui_safe_right_edge();
    s->y1 = (float)ui_safe_bottom_edge();
    if (s->x1 <= s->x0 + 64.0f) { s->x0 = 0.0f; s->x1 = (float)MyScreenWidth; }
    if (s->y1 <= s->y0 + 64.0f) { s->y0 = 0.0f; s->y1 = (float)MyScreenHeight; }
}

static struct FmEl *fm_add(struct FmPage *p, int kind, int id, float x0, float y0, float x1, float y1, float px,
    const char *text)
{
    if (p->n >= FM_ELS)
        return NULL;
    struct FmEl *e = &p->el[p->n++];
    memset(e, 0, sizeof(*e));
    e->kind = (unsigned char)kind;
    e->id = (unsigned char)id;
    e->r.x0 = floorf(x0 + 0.5f);
    e->r.y0 = floorf(y0 + 0.5f);
    e->r.x1 = floorf(x1 + 0.5f);
    e->r.y1 = floorf(y1 + 0.5f);
    e->px = px;
    e->text = text;
    e->align = 1;
    return e;
}

#ifdef KFX_ANDROID
/* Android (the user, 2026-12-10: "The main menu needs to contain the same buttons as the PC version, including what it
   has now like the Campaign, custom levels etc and remove the buttons that we don't have now"): the PC's rows with the
   campaigns and the map packs (Free Play Levels) among them; Continue Game and Load Game only while there is something
   to continue or load (a grey row was a button that did nothing); no High Score Table (the PC has none). Before: the
   rows the user chose on 2026-11-19, nine of them, grey ones too. */
static const int fm_main_ids[] = {FmI_Single, FmI_Campaign, FmI_Continue, FmI_MapPacks, FmI_Load, FmI_Multi, FmI_Options,
    FmI_Quit};
#else
/* Continue Game back on the PC (the user, 2026-12-10: "Re-add Continue to the PC version as well, make it work for
   Endless"): the newest Endless save, opened in single player's built-in server as the worlds list's Play does; shown
   only while there is one */
static const int fm_main_ids[] = {FmI_Single, FmI_Continue, FmI_Multi, FmI_Options, FmI_Quit};
#endif
#define FM_MAIN_MAX ((int)(sizeof(fm_main_ids) / sizeof(fm_main_ids[0])))

/** The main menu's rows now (Android: Continue and Load only when they have something). */
static int fm_main_rows(int *ids)
{
    int n = 0;
    for (int i = 0; i < FM_MAIN_MAX; i++)
    {
#ifdef KFX_ANDROID
        if ((fm_main_ids[i] == FmI_Continue) && (continue_game_option_available == 0))
            continue;
        if ((fm_main_ids[i] == FmI_Load) && (frontend_load_listed_count() <= 0))
            continue;
#else
        if ((fm_main_ids[i] == FmI_Continue) && !world_menu_can_continue())
            continue;
#endif
        ids[n++] = fm_main_ids[i];
    }
    return n;
}

/* The icons' pages (2026-12-08). An icon whose address is empty is shown greyed and does nothing. */
#define FM_LINK_DISCORD "https://discord.gg/y8T9DCNnxQ"
#define FM_LINK_GITHUB "https://github.com/K11MCH1/Endless-Keeper"
#define FM_LINK_KOFI "https://ko-fi.com/V7V5FV1VE"

static const char *fm_link(int id)
{
    switch (id)
    {
    case FmI_Discord: return FM_LINK_DISCORD;
    case FmI_GitHub: return FM_LINK_GITHUB;
    case FmI_Kofi: return FM_LINK_KOFI;
    default: return "";
    }
}

/** An icon's page opened in the browser. Test switch KFX_URL_LOG: logged only (docs/test-settings.md). */
static void fm_open_link(int id)
{
    const char *url = fm_link(id);
    if (url[0] == '\0')
        return;
    if (getenv("KFX_URL_LOG") != NULL)
    {
        SYNCLOG("Main menu: the link %s (KFX_URL_LOG: not opened)", url);
        return;
    }
    SYNCLOG("Main menu: opening %s", url);
    if (!SDL_OpenURL(url))
        WARNLOG("Main menu: couldn't open %s: %s", url, SDL_GetError());
}

/** The main menu: the title at the top in the middle, the buttons and icons in the middle of the screen (lower when
 *  the title would be in the way), no panel. */
static void fm_layout_main(struct FmPage *p, float b)
{
    struct FmBox s;
    fm_safe(&s);
    const float m = fmaxf(6.0f, 14.0f * b);
    float th = 122.0f * b, tw = th * FM_TITLE_W / FM_TITLE_H;
    const float maxw = 0.48f * (s.x1 - s.x0);
    if (tw > maxw)
    {
        tw = maxw;
        th = tw * FM_TITLE_H / FM_TITLE_W;
    }
    int rows[FM_MAIN_MAX];
    const int nrows = fm_main_rows(rows);
    float bw = fmaxf(tw * 0.66f, 190.0f * b), bh = ((nrows > 5) ? 26.0f : 30.0f) * b;
    float gap = ((nrows > 5) ? 6.0f : 9.0f) * b, after = 14.0f * b;
    /* the social icons' row under Quit Game (the user, 2026-12-08: "a Discord, Github and Kofi icons") */
    float isz = bh * 1.1f, igap = bh * 0.42f, ibefore = gap * 2.2f;
    /* the version line at the screen's foot on the left, at every UI scale (the user, 2026-12-08: "It needs to always
       be at the bottom no matter the adjustment"); its room is kept clear of the buttons */
    const float vh = 26.0f * b, vres = vh + 4.0f; /* (its canvas: world_ui_front_flush) */
    const float total = th + after + (float)nrows * bh + (float)(nrows - 1) * gap + ibefore + isz;
    const float avail = (s.y1 - s.y0) - 2.0f * m - vres;
    float f = 1.0f;
    if ((total > avail) && (avail > 0.0f))
    {
        /* too tall (a wide, low screen, or a large UI_SCALE): all of it smaller alike */
        f = avail / total;
        th *= f; tw *= f; bw *= f; bh *= f; gap *= f; after *= f; isz *= f; igap *= f; ibefore *= f;
    }
    bw = fminf(bw, (s.x1 - s.x0) - 2.0f * m);
    p->u = b * f * (2.0f / 3.0f);
    p->title.x0 = (s.x0 + s.x1 - tw) * 0.5f;
    p->title.x1 = p->title.x0 + tw;
    p->title.y0 = s.y0 + m;
    p->title.y1 = p->title.y0 + th;
    const float bx0 = (s.x0 + s.x1 - bw) * 0.5f, bx1 = bx0 + bw;
    /* the buttons with the icons' row centred on the screen; never over the title (the sizes above fit it all) */
    const float block = (float)nrows * bh + (float)(nrows - 1) * gap + ibefore + isz;
    float y = fmaxf((s.y0 + s.y1 - block) * 0.5f, p->title.y1 + after);
    y = fminf(y, s.y1 - m - vres - block);
    p->version.x0 = s.x0 + fmaxf(6.0f, 4.0f * b);
    p->version.x1 = p->version.x0 + 0.5f * (s.x1 - s.x0);
    p->version.y0 = s.y1 - 0.25f * m - vres;
    p->version.y1 = p->version.y0 + vh;
    for (int i = 0; i < nrows; i++)
    {
        fm_add(p, FmK_Button, rows[i], bx0, y, bx1, y + bh, bh * 0.46f, fm_label(rows[i]));
        y += bh + gap;
    }
    static const int icons[3] = {FmI_Discord, FmI_GitHub, FmI_Kofi};
    const float iy = y - gap + ibefore;
    float ix = (bx0 + bx1 - (3.0f * isz + 2.0f * igap)) * 0.5f;
    for (int k = 0; k < 3; k++)
    {
        struct FmEl *e = fm_add(p, FmK_Icon, icons[k], ix, iy, ix + isz, iy + isz, 0.0f, NULL);
        if (e != NULL)
            e->off = (fm_link(icons[k])[0] == '\0'); /* (no address yet: shown greyed) */
        ix += isz + igap;
    }
}

/** The column a page lays itself in: `cw` design units wide (narrower on a narrow screen), `ch` tall, centred; the
 *  unit made smaller when it doesn't fit. */
static float fm_column(struct FmBox *col, float b, float cw, float ch)
{
    struct FmBox s;
    fm_safe(&s);
    const float m = fmaxf(6.0f, 14.0f * b);
    float u = b;
    const float availh = (s.y1 - s.y0) - 2.0f * m, availw = (s.x1 - s.x0) - 2.0f * m;
    if ((ch * u > availh) && (availh > 0.0f))
        u = availh / ch;
    float w = fminf(cw * u, availw);
    col->x0 = (s.x0 + s.x1 - w) * 0.5f;
    col->x1 = col->x0 + w;
    col->y0 = (s.y0 + s.y1 - ch * u) * 0.5f;
    col->y1 = col->y0 + ch * u;
    return u;
}

/** Singleplayer: the worlds, newest first; Play, Create New, Rename, Delete, Back (Delete asks first; Rename puts the
 *  name in a box with Rename / Cancel under it). */
static void fm_layout_worlds(struct FmPage *p, float b)
{
    struct FmBox s;
    fm_safe(&s);
    const float m = fmaxf(6.0f, 14.0f * b);
    /* design units */
    const float head = 34.0f, g1 = 8.0f, rowh = 40.0f, pad = 6.0f, g2 = 14.0f, bh = 30.0f, bg = 8.0f, note = 20.0f;
    const float fixed = head + g1 + 2.0f * pad + g2 + 2.0f * bh + bg + note;
    int fit = (int)floorf((((s.y1 - s.y0) - 2.0f * m) / b - fixed) / rowh);
    fit = max(3, min(fit, FM_ROWS));
    const int vis = max(3, min(fit, max(fm_count, 3)));
    fm_vis = vis;
    if (fm_scroll > fm_count - vis)
        fm_scroll = fm_count - vis;
    if (fm_scroll < 0)
        fm_scroll = 0;
    struct FmBox c;
    const float u = fm_column(&c, b, 460.0f, fixed + (float)vis * rowh);
    p->u = u * (2.0f / 3.0f);
    float y = c.y0;
    fm_add(p, FmK_Heading, 0, c.x0, y, c.x1, y + head * u, 24.0f * u, fm_label(FmI_Single));
    y += (head + g1) * u;
    const float lx0 = c.x0, lx1 = c.x1, ly0 = y, ly1 = y + (2.0f * pad + (float)vis * rowh) * u;
    fm_add(p, FmK_List, 0, lx0, ly0, lx1, ly1, 0.0f, NULL);
    const TbBool arrows = (fm_count > vis);
    const float rx1 = arrows ? lx1 - (pad + 26.0f) * u : lx1 - pad * u;
    if (arrows)
    {
        struct FmEl *e = fm_add(p, FmK_Arrow, FmI_Up, lx1 - (pad + 22.0f) * u, ly0 + pad * u, lx1 - pad * u, ly0 + (pad + 22.0f) * u, 0.0f, NULL);
        if (e != NULL) { e->style = 0; e->off = (fm_scroll <= 0); }
        e = fm_add(p, FmK_Arrow, FmI_Down, lx1 - (pad + 22.0f) * u, ly1 - (pad + 22.0f) * u, lx1 - pad * u, ly1 - pad * u, 0.0f, NULL);
        if (e != NULL) { e->style = 1; e->off = (fm_scroll >= fm_count - vis); }
    }
    for (int i = 0; i < vis; i++)
    {
        const int idx = fm_scroll + i;
        if (idx >= fm_count)
            break;
        TbBool bad = false;
        world_menu_worlds_entry(idx, fm_row_name[i], sizeof(fm_row_name[i]), fm_row_detail[i], sizeof(fm_row_detail[i]), &bad);
        const float ry0 = ly0 + (pad + (float)i * rowh) * u;
        struct FmEl *e = fm_add(p, FmK_Row, FmI_Row0 + i, lx0 + pad * u, ry0, rx1, ry0 + (rowh - 3.0f) * u, 15.0f * u, fm_row_name[i]);
        if (e != NULL)
        {
            e->text2 = fm_row_detail[i];
            e->style = (unsigned char)(((idx == fm_sel) ? 1 : 0) | (bad ? 2 : 0));
            e->align = 0;
        }
    }
    if (fm_count == 0)
        fm_add(p, FmK_Note, 0, lx0, ly0, lx1, ly1, 14.0f * u, world_text("No worlds yet: create one"));
    y = ly1 + g2 * u;
    const float half = (c.x1 - c.x0 - 10.0f * u) * 0.5f;
    const TbBool starting = builtin_server_starting();
    const TbBool chosen = (fm_sel >= 0) && (fm_sel < fm_count);
    if (fm_renaming && chosen)
    {
        struct FmEl *e = fm_add(p, FmK_Input, FmI_RenName, c.x0, y, c.x1, y + bh * u, 15.0f * u, fm_rename);
        if (e != NULL)
        {
            e->text2 = world_text("The world's new name");
            e->off = starting;
        }
        y += (bh + bg) * u;
        e = fm_add(p, FmK_Button, FmI_RenOk, c.x0, y, c.x0 + half, y + bh * u, 14.0f * u, fm_label(FmI_RenOk));
        if (e != NULL)
            e->off = starting;
        fm_add(p, FmK_Button, FmI_RenNo, c.x1 - half, y, c.x1, y + bh * u, 14.0f * u, fm_label(FmI_RenNo));
    } else
    if (fm_confirm && chosen)
    {
        struct FmEl *e = fm_add(p, FmK_Note, 0, c.x0, y, c.x1, y + bh * u, 14.0f * u, fm_confirm_text);
        if (e != NULL)
            e->text2 = world_text("It goes from this list.");
        y += (bh + bg) * u;
        e = fm_add(p, FmK_Button, FmI_DelYes, c.x0, y, c.x0 + half, y + bh * u, 14.0f * u, fm_label(FmI_DelYes));
        if (e != NULL)
            e->style = UmB_Danger;
        fm_add(p, FmK_Button, FmI_DelNo, c.x1 - half, y, c.x1, y + bh * u, 14.0f * u, fm_label(FmI_DelNo));
    } else
    {
        struct FmEl *e = fm_add(p, FmK_Button, FmI_Play, c.x0, y, c.x0 + half, y + bh * u, 14.0f * u, fm_label(FmI_Play));
        if (e != NULL)
            e->off = !chosen || starting;
        e = fm_add(p, FmK_Button, FmI_New, c.x1 - half, y, c.x1, y + bh * u, 14.0f * u, fm_label(FmI_New));
        if (e != NULL)
            e->off = starting;
        y += (bh + bg) * u;
        const float third = (c.x1 - c.x0 - 20.0f * u) / 3.0f;
        e = fm_add(p, FmK_Button, FmI_Rename, c.x0, y, c.x0 + third, y + bh * u, 14.0f * u, fm_label(FmI_Rename));
        if (e != NULL)
            e->off = !chosen || starting;
        e = fm_add(p, FmK_Button, FmI_Delete, c.x0 + third + 10.0f * u, y, c.x1 - third - 10.0f * u, y + bh * u, 14.0f * u,
            fm_label(FmI_Delete));
        if (e != NULL)
            e->off = !chosen || starting;
        e = fm_add(p, FmK_Button, FmI_Back, c.x1 - third, y, c.x1, y + bh * u, 14.0f * u, fm_label(FmI_Back));
        if (e != NULL)
            e->off = starting;
    }
    y += bh * u;
    const char *status = starting ? world_text("Starting the world...") : fm_status;
    if (status[0] != '\0')
        fm_add(p, FmK_Note, 0, c.x0, y, c.x1, y + note * u, 13.0f * u, status);
}

static void fm_focus(int id);
static void fm_changed(void);
static TbBool fm_input_is_mine(void);
static const struct FmPage *fm_page(void);
static const struct FmEl *fm_find(const struct FmPage *p, int id);
static void dm_rect(struct UiCanvas *c, float x0, float y0, float x1, float y1, int index);
#include "front_deathmatch.inc"

static void dm_rect(struct UiCanvas *c, float x0, float y0, float x1, float y1, int index)
{
    const unsigned char *rgb = dm_colour(index);
    const int l = (int)roundf(x0), t = (int)roundf(y0), r = (int)roundf(x1), b = (int)roundf(y1);
    if (c) {
        const UiColour col = UIC(rgb[0],rgb[1],rgb[2],255);
        ui_fill_rrect(c,l,t,r,b,0,col,col,false);
    } else {
        LbDrawBox(l,t,r-l,b-t,LbPaletteFindColour(frontend_palette,rgb[0]/4,rgb[1]/4,rgb[2]/4));
    }
}

/** Create World: everything centred; what can't be chosen yet greyed. */
static TbBool fm_faction_open;
static void fm_layout_create(struct FmPage *p, float b)
{
    if (dm.home) {
        dm_layout(p);
        return;
    }
    if (world_rules_screen_is_open())
        return; /* (the Game Rules screen is over it: no page, its buttons put away) */
    const float head = 34.0f, lab = 17.0f, inh = 28.0f, bh = 28.0f, cbh = 30.0f, note = 20.0f;
    const float ch = head + 12.0f + lab + inh + 10.0f + bh + 8.0f + bh + 12.0f + lab + bh + 8.0f + lab + inh + 10.0f + bh + 8.0f + bh + 16.0f + cbh + note;
    struct FmBox c;
    const float u = fm_column(&c, b, 330.0f, ch);
    p->u = u * (2.0f / 3.0f);
    const TbBool starting = builtin_server_starting();
    float y = c.y0;
    struct FmEl *e;
    fm_add(p, FmK_Heading, 0, c.x0, y, c.x1, y + head * u, 24.0f * u, world_text("Create World"));
    y += (head + 12.0f) * u;
    fm_add(p, FmK_Label, 0, c.x0, y, c.x1, y + lab * u, 13.0f * u, world_text("World Name"));
    y += lab * u;
    e = fm_add(p, FmK_Input, FmI_Name, c.x0, y, c.x1, y + inh * u, 15.0f * u, fm_name);
    if (e != NULL)
        e->off = starting;
    y += (inh + 10.0f) * u;
    e = fm_add(p, FmK_Button, 0, c.x0, y, c.x1, y + bh * u, 14.0f * u, world_text("Game Mode: Survival"));
    if (e != NULL)
        e->off = true;
    y += (bh + 8.0f) * u;
    e = fm_add(p, FmK_Difficulty, 0, c.x0, y, c.x1, y + bh * u, 14.0f * u, NULL);
    if (e) e->style = world_difficulty_score();
    world_difficulty_hover(c.x0,y,c.x1-c.x0,bh*u);
    y += (bh + 12.0f) * u;
    fm_add(p, FmK_Label, 0, c.x0, y, c.x1, y + lab * u, 13.0f * u, world_text("World Settings"));
    y += lab * u;
    const float wt = (c.x1 - c.x0 - 8.0f * u) * 0.62f;
    e = fm_add(p, FmK_Button, FmI_Type, c.x0, y, c.x0 + wt, y + bh * u, 14.0f * u, world_type_label());
    if (e) e->off = starting;
    e = fm_add(p, FmK_Button, FmI_Customize, c.x0 + wt + 8.0f * u, y, c.x1, y + bh * u, 14.0f * u, world_text("Customize"));
    if (e) e->off = starting;
    y += (bh + 8.0f) * u;
    fm_add(p, FmK_Label, 0, c.x0, y, c.x1, y + lab * u, 13.0f * u, world_text("Seed"));
    y += lab * u;
    e = fm_add(p, FmK_Input, FmI_Seed, c.x0, y, c.x1, y + inh * u, 15.0f * u, fm_seed);
    if (e != NULL)
    {
        e->text2 = world_text("Leave blank for a random seed");
        e->off = starting;
    }
    y += (inh + 10.0f) * u;
    e = fm_add(p, FmK_Button, FmI_Faction, c.x0, y, c.x1, y + bh*u, 14*u,
        world_game_rules_draft()->faction == WgrF_Undead ? world_text("Faction: Undead (Experimental)") : world_text("Faction: Keeper"));
    if (e) e->off = starting;
    e = fm_add(p, FmK_Arrow, 0, c.x1 - 22*u, y + 7*u, c.x1 - 8*u, y + 21*u, 0, NULL);
    if (e) e->style = !fm_faction_open;
    if (fm_faction_open)
    {
        y += (bh + 3.0f) * u;
        fm_add(p, FmK_Button, FmI_Keeper, c.x0, y, c.x1, y + bh*u, 14*u, world_text("Keeper"));
        y += (bh + 2.0f) * u;
        fm_add(p, FmK_Button, FmI_Undead, c.x0, y, c.x1, y + bh*u, 14*u, world_text("Undead"));
        /* The list covers the actions below it. They must not receive clicks. */
        return;
    }
    y += (bh + 8.0f) * u;
    e = fm_add(p, FmK_Button, FmI_Rules, c.x0, y, c.x1, y + bh * u, 14.0f * u,
        world_game_rules_default_options(world_game_rules_draft()) ? world_text("Game Rules: Default") : world_text("Game Rules: Custom"));
    if (e != NULL)
        e->off = starting;
    y += (bh + 16.0f) * u;
    const float half = (c.x1 - c.x0 - 10.0f * u) * 0.5f;
    e = fm_add(p, FmK_Button, FmI_Create, c.x0, y, c.x0 + half, y + cbh * u, 14.0f * u, fm_label(FmI_Create));
    if (e != NULL)
        e->off = starting;
    e = fm_add(p, FmK_Button, FmI_Cancel, c.x1 - half, y, c.x1, y + cbh * u, 14.0f * u, fm_label(FmI_Cancel));
    if (e != NULL)
        e->off = starting;
    y += cbh * u;
    const char *status = starting ? world_text("Starting the world...") : fm_status;
    if (status[0] != '\0')
        fm_add(p, FmK_Note, 0, c.x0, y, c.x1, y + note * u, 13.0f * u, status);
}

/** Multiplayer: the World List, Back. (The user, 2026-12-07: hosting is Minecraft's - a world is made or loaded in
 *  Singleplayer and set Online from its pause menu - so Host a World and LAN / Direct IP went; the World List finds
 *  worlds on this network by itself and joins any address from its Direct IP box.) */
static void fm_layout_multi(struct FmPage *p, float b)
{
    const float head = 34.0f, bh = 30.0f;
    const float ch = head + 10.0f + 2*bh + (bh + 8.0f) + bh + 18.0f + bh;
    struct FmBox c;
    const float u = fm_column(&c, b, 280.0f, ch);
    p->u = u * (2.0f / 3.0f);
    float y = c.y0;
    fm_add(p, FmK_Heading, 0, c.x0, y, c.x1, y + head * u, 24.0f * u, fm_label(FmI_Multi));
    y += (head + 10.0f) * u;
    fm_add(p, FmK_Button, FmI_Online, c.x0, y, c.x1, y + bh * u, 14.0f * u, fm_label(FmI_Online));
    y += 2 * bh * u;
    fm_add(p, FmK_Button, FmI_WorldList, c.x0, y, c.x1, y + bh * u, 14.0f * u, fm_label(FmI_WorldList));
    y += (bh + 8.0f) * u;
    fm_add(p, FmK_Button, FmI_Deathmatch, c.x0, y, c.x1, y + bh * u, 14.0f * u, fm_label(FmI_Deathmatch));
    y += (bh + 18.0f) * u;
    fm_add(p, FmK_Button, FmI_MpBack, c.x0, y, c.x1, y + bh * u, 14.0f * u, fm_label(FmI_MpBack));
}

static void fm_build(struct FmPage *p)
{
    p->n = p->first_input = 0;
    p->page = fm_page_of(frontend_menu_state);
    memset(&p->title, 0, sizeof(p->title));
    memset(&p->version, 0, sizeof(p->version));
    const float b = front_main_modern() ? fm_unit() : fmaxf(0.8f, fm_unit());
    p->u = b * (2.0f / 3.0f);
    switch (p->page)
    {
    case FmP_Main: fm_layout_main(p, b); break;
    case FmP_Worlds: fm_layout_worlds(p, b); break;
    case FmP_Create: fm_layout_create(p, b); break;
    case FmP_Multi: fm_layout_multi(p, b); break;
    default: break;
    }
}

static const struct FmPage *fm_page(void)
{
    if (fm_built != fm_frame)
    {
        fm_build(&fm_pg);
        fm_built = fm_frame;
    }
    return &fm_pg;
}

static void fm_changed(void)
{
    fm_frame++;
}

static const struct FmEl *fm_find(const struct FmPage *p, int id)
{
    if (id <= 0)
        return NULL;
    for (int i = p->first_input; i < p->n; i++)
    {
        if (p->el[i].id == id)
            return &p->el[i];
    }
    return NULL;
}

/******************************************************************************/
/* What the buttons do */

static void fm_scroll_to_sel(void)
{
    if (fm_sel < fm_scroll)
        fm_scroll = fm_sel;
    if (fm_sel >= fm_scroll + fm_vis)
        fm_scroll = fm_sel - fm_vis + 1;
    if (fm_scroll < 0)
        fm_scroll = 0;
}

static void fm_relist(void)
{
    fm_count = world_menu_worlds_count(true);
    if (fm_sel >= fm_count)
        fm_sel = fm_count - 1;
    if (fm_sel < 0)
        fm_sel = (fm_count > 0) ? 0 : -1;
    fm_scroll_to_sel();
    fm_changed();
}

static void fm_open_create(int back)
{
    /* (the user, 2026-12-10: "Canceling the "Create New World" screen resets everything so everything is back to
       default when they click "Create New World" again") */
    world_rules_screen_close();
    world_game_rules_draft_reset();
    fm_faction_open = false;
    dm.home = 0;
    dm.open = 0;
    fm_create_back = back;
    snprintf(fm_name, sizeof(fm_name), "%s", world_text("New World"));
    fm_seed[0] = '\0';
    fm_status[0] = '\0';
    frontend_set_state(FeSt_SP_CREATE);
}

void front_main_open_create_world(void)
{
    fm_open_create(FeSt_MAIN_MENU);
}

static void fm_singleplayer(void)
{
    /* the user: "this depends on whether the Player already had created worlds" */
    fm_count = world_menu_worlds_count(true);
    fm_sel = 0;
    fm_scroll = 0;
    if (fm_count > 0)
        frontend_set_state(FeSt_SP_WORLDS);
    else
        fm_open_create(FeSt_MAIN_MENU);
}

static void fm_play(void)
{
    if (builtin_server_starting() || (fm_sel < 0) || (fm_sel >= fm_count))
        return;
    fm_status[0] = '\0';
    const int state = frontend_menu_state;
    SYNCLOG("Main menu: playing world %d of %d", fm_sel, fm_count);
    world_menu_play_world(fm_sel);
    if ((frontend_menu_state == state) && !builtin_server_starting())
        fm_relist(); /* (it didn't start: a save gone or broken is shown as it is now) */
    fm_changed();
}

/** A seed from what was typed: digits as they are (1..99999999), other text hashed into that range. */
static void fm_seed_of(const char *typed, char *seed, size_t len)
{
    char t[sizeof(fm_seed)];
    size_t n = 0;
    while ((*typed == ' ') || (*typed == '\t'))
        typed++;
    for (; (*typed != '\0') && (n < sizeof(t) - 1); typed++)
        t[n++] = *typed;
    while ((n > 0) && ((t[n - 1] == ' ') || (t[n - 1] == '\t')))
        n--;
    t[n] = '\0';
    seed[0] = '\0';
    if (n == 0)
        return;
    TbBool digits = true;
    for (size_t i = 0; i < n; i++)
    {
        if ((t[i] < '0') || (t[i] > '9'))
            digits = false;
    }
    unsigned long long v = 0;
    if (digits && (n <= 8))
        v = strtoull(t, NULL, 10);
    if ((v == 0) || (v > 99999999ULL))
    {
        uint64_t h = 1469598103934665603ULL;
        for (size_t i = 0; i < n; i++)
        {
            h ^= (unsigned char)t[i];
            h *= 1099511628211ULL;
        }
        v = (h % 99999999ULL) + 1;
    }
    snprintf(seed, len, "%llu", v);
}

void front_main_seed_draft(char *saved, TbBool restore)
{
    if (restore) snprintf(fm_seed,sizeof(fm_seed),"%s",saved);
    else snprintf(saved,sizeof(fm_seed),"%s",fm_seed);
}
unsigned long front_main_preview_seed(TbBool reroll)
{
    char seed[16];
    fm_seed_of(fm_seed,seed,sizeof(seed));
    if (reroll || !seed[0])
    {
        const unsigned long n = 1UL + ((unsigned long)LbTimerClock()*2654435761UL % 99999999UL);
        snprintf(fm_seed,sizeof(fm_seed),"%lu",n);
        fm_changed();
        return n;
    }
    return strtoul(seed,NULL,10);
}

static void fm_create(void)
{
    if (dm.open || builtin_server_starting())
        return;
    char name[sizeof(fm_name)];
    const char *s = fm_name;
    while (*s == ' ')
        s++;
    snprintf(name, sizeof(name), "%s", s);
    size_t n = strlen(name);
    while ((n > 0) && (name[n - 1] == ' '))
        name[--n] = '\0';
    if (n == 0)
        snprintf(name, sizeof(name), "%s", world_text("New World"));
    char seed[16];
    fm_seed_of(fm_seed, seed, sizeof(seed));
    fm_status[0] = '\0';
    /* (a seed the list has a world of already makes a second world of it, as Minecraft does: the user, 2026-12-09. It
       gets its own key, "<seed>#<c>", for its autosaves and its name: world_menu_create_world. Audit 12-F2's refusal
       is gone: a second world of a seed renamed the first and wrote over its save while both went by the seed.) */
    SYNCLOG("Main menu: creating the world \"%s\", seed %s", name, (seed[0] != '\0') ? seed : "random");
    const int state = frontend_menu_state;
    if (!world_menu_create_world(name, (seed[0] != '\0') ? seed : NULL) && (frontend_menu_state == state))
        snprintf(fm_status, sizeof(fm_status), "%s", world_text("The world could not start: see keeperfx.log"));
    fm_changed();
}

static void fm_focus(int id)
{
    for (int i = 0; i < ACTIVE_BUTTONS_COUNT; i++)
    {
        struct GuiButton *b = &active_buttons[i];
        if (((b->flags & LbBtnF_Active) == 0) || (b->gbtype != LbBtnT_EditBox) || (b->maintain_call != fm_place) || (fm_id(b) != id))
            continue;
        input_button = b;
        LbStartTextInput();
        setup_input_field(b, get_string(GUIStr_MnuUnused));
        return;
    }
}

static TbBool fm_input_is_mine(void)
{
    return (input_button != NULL) && (input_button->maintain_call == fm_place);
}

/** Rename World ends: the typing stopped, the buttons back. */
static void fm_rename_stop(void)
{
    if (fm_input_is_mine())
    {
        input_button = NULL;
        LbStopTextInput();
    }
    fm_renaming = false;
    fm_changed();
}

/** Rename World's Rename (or Enter): the chosen world takes the typed name (an empty one changes nothing). */
static void fm_rename_apply(void)
{
    if (!fm_renaming || builtin_server_starting())
        return;
    char name[sizeof(fm_rename)];
    const char *s = fm_rename;
    while (*s == ' ')
        s++;
    snprintf(name, sizeof(name), "%s", s);
    size_t n = strlen(name);
    while ((n > 0) && (name[n - 1] == ' '))
        name[--n] = '\0';
    if ((n > 0) && (fm_sel >= 0) && (fm_sel < fm_count))
    {
        SYNCLOG("Main menu: renaming world %d \"%s\"", fm_sel, name);
        if (!world_menu_rename_world(fm_sel, name))
            snprintf(fm_status, sizeof(fm_status), "%s", world_text("The world could not be renamed: see keeperfx.log"));
        else
            fm_status[0] = '\0';
    }
    fm_rename_stop();
    fm_relist();
}

static void fm_click(struct GuiButton *gbtn)
{
    const int id = fm_id(gbtn);
    if (dm.home && dm.dropdown && !fm_find(fm_page(), id))
        return;
    fm_changed();
    if (dm.home && dm.picker.open) {
        dm_picker_click(id,GetMouseX(),GetMouseY());
        return;
    }
    if (id >= FmI_DmOptions && id < FmI_DmEnd)
    {
        if (!dm_room.host && id != FmI_DmCancel && id != FmI_DmOptions &&
            !(id >= FmI_DmTab && id < FmI_DmRow)) return;
        dm_option_action(id);
        if (id == FmI_DmApply) {
            dm_room.rules = dm.setup.rules.world;
            dm_changed(false);
        }
        return;
    }
    if (id >= FmI_Slot || (id >= FmI_Choice && id < FmI_ChoiceEnd)) {
        if (fm_input_is_mine()) { input_button = NULL; LbStopTextInput(); }
        dm_action(id);
        return;
    }
    switch (id)
    {
    case FmI_DmStart:
        dm_start_match();
        break;
    case FmI_Deathmatch:
        dm_open_lobby(*net_player_name ? net_player_name : net_config_info.net_player_name,NULL,0);
        break;
    case FmI_DmBack: case FmI_DmGenerate:
    case FmI_DmRole: case FmI_DmSize: case FmI_DmRoll:
        if (fm_input_is_mine()) {
            input_button = NULL;
            LbStopTextInput();
        }
        fm_faction_open = false;
        dm_action(id);
        break;
    case FmI_Single: fm_singleplayer(); break;
    case FmI_Profile:
        if (fm_input_is_mine()) finish_button_area_input();
        profile_show(true);
        break;
    case FmI_Multi: frontend_set_state(FeSt_MP_MENU); break;
    case FmI_Options: frontend_set_state(FeSt_FEOPTIONS); break;
    case FmI_Quit: frontend_set_state(FeSt_QUIT_GAME); break;
    case FmI_Play: fm_play(); break;
    case FmI_New: fm_open_create(FeSt_SP_WORLDS); break;
    case FmI_Delete:
        if ((fm_sel >= 0) && (fm_sel < fm_count) && !builtin_server_starting())
        {
            char name[64], detail[96];
            TbBool bad = false;
            world_menu_worlds_entry(fm_sel, name, sizeof(name), detail, sizeof(detail), &bad);
            snprintf(fm_confirm_text, sizeof(fm_confirm_text), world_text("Delete \"%s\"?"), name);
            fm_confirm = true;
        }
        break;
    case FmI_DelYes:
        if (fm_confirm && (fm_sel >= 0) && (fm_sel < fm_count))
        {
            if (!world_menu_delete_world(fm_sel))
                snprintf(fm_status, sizeof(fm_status), "%s", world_text("The world could not be deleted: see keeperfx.log"));
            else
                fm_status[0] = '\0';
        }
        fm_confirm = false;
        fm_relist();
        break;
    case FmI_DelNo: fm_confirm = false; break;
    case FmI_Rename:
        if ((fm_sel >= 0) && (fm_sel < fm_count) && !builtin_server_starting())
        {
            char name[64], detail[96];
            TbBool bad = false;
            world_menu_worlds_entry(fm_sel, name, sizeof(name), detail, sizeof(detail), &bad);
            SDL_utf8strlcpy(fm_rename, name, sizeof(fm_rename));
            fm_confirm = false;
            fm_renaming = true;
#ifndef KFX_ANDROID
            fm_focus(FmI_RenName); /* (the name typed over at once; on a phone a tap opens the keyboard) */
#endif
        }
        break;
    case FmI_RenOk: fm_rename_apply(); break;
    case FmI_RenNo: fm_rename_stop(); break;
    case FmI_Back: frontend_set_state(FeSt_MAIN_MENU); break;
    case FmI_Up:
        if (fm_scroll > 0)
            fm_scroll--;
        break;
    case FmI_Down:
        if (fm_scroll < fm_count - fm_vis)
            fm_scroll++;
        break;
    case FmI_Faction:
        if (fm_input_is_mine())
        {
            input_button = NULL;
            LbStopTextInput();
        }
        fm_faction_open = !fm_faction_open;
        break;
    case FmI_Keeper:
    case FmI_Undead:
        world_game_rules_faction(id == FmI_Undead ? WgrF_Undead : WgrF_Keeper);
        fm_faction_open = false;
        break;
    case FmI_Create: fm_faction_open = false; fm_create(); break;
    case FmI_Cancel:
        world_rules_screen_close();
        world_game_rules_draft_reset();
        frontend_set_state(fm_create_back);
        break;
    case FmI_Type: case FmI_Customize:
        fm_faction_open = false;
        world_customize_open(id == FmI_Type);
        break;
    case FmI_Rules: fm_faction_open = false; world_rules_screen_open(); break;
    case FmI_Online: profile_online(); break;
    case FmI_WorldList: frontend_set_state(FeSt_WORLD_LIST); break;
    case FmI_MpBack: frontend_set_state(FeSt_MAIN_MENU); break;
    case FmI_Discord:
    case FmI_GitHub:
    case FmI_Kofi:
        fm_open_link(id);
        break;
    default:
        if ((id >= FmI_Row0) && (id < FmI_Row0 + FM_ROWS))
        {
            const int idx = fm_scroll + (id - FmI_Row0);
            if ((idx >= 0) && (idx < fm_count) && !fm_confirm && !fm_renaming)
            {
                const TbClockMSec now = LbTimerClock();
                const TbBool again = (idx == fm_sel) && (fm_click_row == idx) && (now - fm_click_at < 450);
                fm_sel = idx;
                fm_click_row = idx;
                fm_click_at = now;
                if (again)
                    fm_play();
            }
        }
        break;
    }
}

/** An input's Enter (also called when a click elsewhere ends the typing: then nothing more). */
static void fm_input_done(struct GuiButton *gbtn)
{
    if (dm.home && (lbKeyOn[KC_RETURN] || lbKeyOn[KC_NUMPADENTER])) {
        lbKeyOn[KC_RETURN] = lbKeyOn[KC_NUMPADENTER] = 0;
        if (fm_id(gbtn) == FmI_Chat) dm_action(FmI_Send);
        if (fm_id(gbtn) == FmI_DmSeed) dm_action(FmI_DmGenerate);
        fm_changed();
        return;
    }
    if ((frontend_menu_state == FeSt_SP_WORLDS) && fm_renaming && (lbKeyOn[KC_RETURN] || lbKeyOn[KC_NUMPADENTER]))
    {
        lbKeyOn[KC_RETURN] = 0;
        lbKeyOn[KC_NUMPADENTER] = 0;
        fm_rename_apply();
    }
    if ((frontend_menu_state == FeSt_SP_CREATE) && !dm.home && (lbKeyOn[KC_RETURN] || lbKeyOn[KC_NUMPADENTER]))
    {
        lbKeyOn[KC_RETURN] = 0;
        lbKeyOn[KC_NUMPADENTER] = 0;
        fm_create();
    }
    fm_changed();
}

/** Once a frame, from the first button's maintain: the built-in server's start, the list's keys and wheel. */
static void fm_tick(void)
{
    builtin_server_frontend_tick(); /* single player's built-in server starting (Option B): joins it when it is ready */
    const int page = fm_page_of(frontend_menu_state);
    if (builtin_server_starting())
    {
        /* (no leaving the page while the world starts: it joins from here) */
        lbKeyOn[KC_ESCAPE] = 0;
        right_button_clicked = 0;
    }
    if (menu_is_active(GMnu_FEERROR_BOX))
        return;
    if (page == FmP_Worlds)
    {
        if (fm_renaming)
        {
            /* (the list's keys wait: Delete, the arrows and Enter are the typing's) */
            if (lbKeyOn[KC_ESCAPE] || right_button_clicked)
            {
                lbKeyOn[KC_ESCAPE] = 0;
                right_button_clicked = 0;
                fm_rename_stop();
            } else
            if ((lbKeyOn[KC_RETURN] || lbKeyOn[KC_NUMPADENTER]) && !fm_input_is_mine())
            {
                lbKeyOn[KC_RETURN] = 0;
                lbKeyOn[KC_NUMPADENTER] = 0;
                fm_rename_apply();
            }
            return;
        }
        if (fm_confirm)
        {
            if (lbKeyOn[KC_ESCAPE] || right_button_clicked)
            {
                lbKeyOn[KC_ESCAPE] = 0;
                right_button_clicked = 0;
                fm_confirm = false;
                fm_changed();
            }
            return;
        }
        if (wheel_scrolled_up && (fm_scroll > 0))
        {
            fm_scroll--;
            fm_changed();
        }
        if (wheel_scrolled_down && (fm_scroll < fm_count - fm_vis))
        {
            fm_scroll++;
            fm_changed();
        }
        if (fm_count > 0)
        {
            if (lbKeyOn[KC_UP])
            {
                lbKeyOn[KC_UP] = 0;
                fm_sel = max(0, fm_sel - 1);
                fm_scroll_to_sel();
                fm_changed();
            }
            if (lbKeyOn[KC_DOWN])
            {
                lbKeyOn[KC_DOWN] = 0;
                fm_sel = min(fm_count - 1, fm_sel + 1);
                fm_scroll_to_sel();
                fm_changed();
            }
            if (lbKeyOn[KC_RETURN])
            {
                lbKeyOn[KC_RETURN] = 0;
                fm_play();
            }
            if (lbKeyOn[KC_DELETE] && !builtin_server_starting())
            {
                lbKeyOn[KC_DELETE] = 0;
                struct GuiButton fake;
                memset(&fake, 0, sizeof(fake));
                fake.content.lval = FmI_Delete;
                fm_click(&fake);
            }
        }
    } else
    if (page == FmP_Create)
    {
        if (dm.home) {
            dm_front_tick();
            return;
        }
        if (fm_faction_open && (lbKeyOn[KC_ESCAPE] || right_button_clicked || fm_input_is_mine()))
        {
            lbKeyOn[KC_ESCAPE] = right_button_clicked = 0;
            fm_faction_open = false;
            fm_changed();
            return;
        }
        if (lbKeyOn[KC_TAB] && fm_input_is_mine())
        {
            /* Tab: the other input */
            lbKeyOn[KC_TAB] = 0;
            const int next = (fm_id(input_button) == FmI_Name) ? FmI_Seed : FmI_Name;
            input_button = NULL;
            LbStopTextInput();
            fm_focus(next);
            fm_changed();
        } else
        if (lbKeyOn[KC_RETURN] && !fm_input_is_mine() && !fm_faction_open)
        {
            lbKeyOn[KC_RETURN] = 0;
            fm_create();
        }
    }
}

/** Every frame for each button: where the layout puts it (out of the way when this page has none). */
static void fm_place(struct GuiButton *gbtn)
{
    if (fm_ticked != fm_draws)
    {
        fm_ticked = fm_draws;
        fm_tick();
    }
    const int id = fm_id(gbtn);
    if (id == FmI_Version)
    {
        /* the version line: only its place (fm_layout_main), nothing to click */
        const struct FmBox *v = &fm_page()->version;
        const TbBool none = (v->y1 <= v->y0);
        gbtn->scr_pos_x = gbtn->pos_x = none ? -200 : (short)v->x0;
        gbtn->scr_pos_y = gbtn->pos_y = none ? -200 : (short)v->y0;
        gbtn->width = none ? 0 : (short)max(1.0f, v->x1 - v->x0);
        gbtn->height = none ? 0 : (short)max(1.0f, v->y1 - v->y0);
        return;
    }
    const struct FmEl *e = fm_find(fm_page(), id);
    if (e == NULL)
    {
        gbtn->scr_pos_x = gbtn->pos_x = -200;
        gbtn->scr_pos_y = gbtn->pos_y = -200;
        gbtn->width = gbtn->height = 0;
        gbtn->flags &= ~LbBtnF_Enabled;
        return;
    }
    gbtn->scr_pos_x = gbtn->pos_x = (short)e->r.x0;
    gbtn->scr_pos_y = gbtn->pos_y = (short)e->r.y0;
    gbtn->width = (short)max(1.0f, e->r.x1 - e->r.x0);
    gbtn->height = (short)max(1.0f, e->r.y1 - e->r.y0);
    if (e->off)
        gbtn->flags &= ~LbBtnF_Enabled;
    else
        gbtn->flags |= LbBtnF_Enabled;
    switch (id)
    {
#ifdef KFX_ANDROID
    /* (Android's stock rows keep their own rules) */
    case FmI_Campaign: frontend_campaign_menu_button_maintain(gbtn); break;
    case FmI_Continue: frontend_continue_game_maintain(gbtn); break;
    case FmI_MapPacks: frontend_mappacks_maintain(gbtn); break;
    case FmI_Load: frontend_main_menu_load_game_maintain(gbtn); break;
#else
    case FmI_Continue:
        if (!world_menu_can_continue())
            gbtn->flags &= ~LbBtnF_Enabled;
        break;
#endif
    default: break;
    }
}

/** Draw: nothing of its own; what draw_gui found (enabled, under the mouse, pressed) is kept for the painting. */
static void fm_draw(struct GuiButton *gbtn)
{
    const int id = fm_id(gbtn);
    if (id <= 0 || gbtn->width <= 0)
        return;
    struct FmBtnState *s = &fm_st[id];
    s->seen = 1;
    s->enabled = ((gbtn->flags & LbBtnF_Enabled) != 0);
    /* (while an input of the page is typed in, the game gives no button the mouse: the page still shows where a click
       goes - that click ends the typing and presses the button in the same frame) */
    const TbBool under = fm_input_is_mine() && (input_button != gbtn) && ((gbtn->flags & LbBtnF_Visible) != 0)
        && check_if_pos_is_over_button(gbtn, GetMouseX(), GetMouseY());
    s->hot = s->enabled && (((gbtn->flags & LbBtnF_MouseOver) != 0) || (frontend_mouse_over_button == id) || under);
    s->down = s->hot && (gbtn->button_state_left_pressed != 0);
}

/******************************************************************************/
/* Painting */

static uint32_t fm_hash_add(uint32_t h, const void *data, size_t n)
{
    const unsigned char *d = (const unsigned char *)data;
    for (size_t i = 0; i < n; i++)
    {
        h ^= d[i];
        h *= 16777619u;
    }
    return h;
}

static uint32_t fm_hash_str(uint32_t h, const char *s)
{
    if (s == NULL)
        return fm_hash_add(h, "\x01", 1);
    return fm_hash_add(h, s, strlen(s) + 1);
}

static int fm_el_state(const struct FmPage *p, const struct FmEl *e)
{
    if (e->off)
        return UmS_Off;
    if (e->id == 0 || e < p->el + p->first_input)
        return UmS_Normal;
    const struct FmBtnState *s = &fm_st[e->id];
    if (s->seen && !s->enabled)
        return UmS_Off;
    if (s->down)
        return UmS_Down;
    if (s->hot)
        return UmS_Hot;
    return UmS_Normal;
}

/** The input being typed in, if it is this one. */
static TbBool fm_el_typing(const struct FmEl *e)
{
    return fm_input_is_mine() && (fm_id(input_button) == e->id);
}

/* The social icons' shapes: outlines in a 24-unit box, filled even-odd (an outline inside another is a hole) */
#define FMP_PTS 720
struct FmPath {
    float xy[2 * FMP_PTS];
    int counts[8];
    int n, np;
    float ox, oy, s;
};

static void fmp_init(struct FmPath *p, float cx, float cy, float size)
{
    p->n = 0;
    p->np = 0;
    p->s = size / 24.0f;
    p->ox = cx - 12.0f * p->s;
    p->oy = cy - 12.0f * p->s;
}

static void fmp_move(struct FmPath *p)
{
    if (p->n < 8)
        p->counts[p->n++] = 0;
}

static void fmp_pt(struct FmPath *p, float x, float y)
{
    if ((p->n <= 0) || (p->np >= FMP_PTS))
        return;
    p->xy[2 * p->np] = p->ox + x * p->s;
    p->xy[2 * p->np + 1] = p->oy + y * p->s;
    p->np++;
    p->counts[p->n - 1]++;
}

/** A cubic curve on from the outline's last point. */
static void fmp_cubic(struct FmPath *p, float x1, float y1, float x2, float y2, float x3, float y3)
{
    if ((p->n <= 0) || (p->counts[p->n - 1] <= 0))
        return;
    const float x0 = (p->xy[2 * (p->np - 1)] - p->ox) / p->s, y0 = (p->xy[2 * (p->np - 1) + 1] - p->oy) / p->s;
    for (int i = 1; i <= 12; i++)
    {
        const float t = (float)i / 12.0f, mt = 1.0f - t;
        const float a = mt * mt * mt, b = 3.0f * mt * mt * t, c = 3.0f * mt * t * t, d = t * t * t;
        fmp_pt(p, a * x0 + b * x1 + c * x2 + d * x3, a * y0 + b * y1 + c * y2 + d * y3);
    }
}

/** An arc of the circle (cx, cy, r) from angle a0 to a1 (radians, y down), its ends included. */
static void fmp_arc(struct FmPath *p, float cx, float cy, float r, float a0, float a1, int steps)
{
    for (int i = 0; i <= steps; i++)
    {
        const float a = a0 + (a1 - a0) * (float)i / (float)steps;
        fmp_pt(p, cx + r * cosf(a), cy + r * sinf(a));
    }
}

static void fmp_ellipse(struct FmPath *p, float cx, float cy, float rx, float ry)
{
    fmp_move(p);
    for (int i = 0; i < 32; i++)
    {
        const float a = (float)i * 6.2831853f / 32.0f;
        fmp_pt(p, cx + rx * cosf(a), cy + ry * sinf(a));
    }
}

/** A box with round corners (each its own radius: top left, top right, bottom right, bottom left). */
static void fmp_rbox(struct FmPath *p, float x0, float y0, float x1, float y1, float r0, float r1, float r2, float r3)
{
    const float hp = 1.5707963f;
    fmp_move(p);
    fmp_arc(p, x0 + r0, y0 + r0, r0, 2.0f * hp, 3.0f * hp, 6);
    fmp_arc(p, x1 - r1, y0 + r1, r1, 3.0f * hp, 4.0f * hp, 6);
    fmp_arc(p, x1 - r2, y1 - r2, r2, 0.0f, hp, 6);
    fmp_arc(p, x0 + r3, y1 - r3, r3, hp, 2.0f * hp, 6);
}

/** The icon of the page (its shape drawn in col, centred at cx, cy, size pixels across). */
static void fm_paint_icon(struct UiCanvas *c, int id, float cx, float cy, float size, UiColour col)
{
    static struct FmPath p;
    fmp_init(&p, cx, cy, size);
    switch (id)
    {
    case FmI_Discord:
        /* the round-shouldered face with its two eyes */
        fmp_move(&p);
        fmp_pt(&p, 6.5f, 5.0f);
        fmp_cubic(&p, 9.5f, 6.4f, 14.5f, 6.4f, 17.5f, 5.0f);
        fmp_cubic(&p, 20.5f, 9.5f, 21.6f, 14.0f, 21.2f, 16.9f);
        fmp_cubic(&p, 20.6f, 17.6f, 19.7f, 18.4f, 18.7f, 18.9f);
        fmp_cubic(&p, 15.5f, 17.4f, 8.5f, 17.4f, 5.3f, 18.9f);
        fmp_cubic(&p, 4.3f, 18.4f, 3.4f, 17.6f, 2.8f, 16.9f);
        fmp_cubic(&p, 2.4f, 14.0f, 3.5f, 9.5f, 6.4f, 5.05f);
        fmp_ellipse(&p, 8.9f, 12.6f, 1.75f, 1.95f);
        fmp_ellipse(&p, 15.1f, 12.6f, 1.75f, 1.95f);
        ui_fill_path(c, p.xy, p.counts, p.n, col);
        break;
    case FmI_GitHub:
    {
        /* the round badge with the cat's head, its ears and its tail cut out of it */
        const float ar = atan2f(11.2f, 2.6f);
        fmp_move(&p);
        fmp_arc(&p, 12.0f, 12.0f, 11.5f, ar, -3.1415927f - ar, 48);
        fmp_pt(&p, 9.4f, 20.6f);
        fmp_cubic(&p, 8.4f, 20.6f, 7.6f, 20.1f, 7.0f, 19.3f);
        fmp_cubic(&p, 6.6f, 18.8f, 6.4f, 18.0f, 5.9f, 17.7f);
        fmp_pt(&p, 7.4f, 17.9f);
        fmp_cubic(&p, 8.0f, 18.3f, 8.5f, 19.0f, 9.4f, 19.1f);
        fmp_pt(&p, 9.4f, 16.4f);
        fmp_cubic(&p, 8.0f, 15.9f, 6.6f, 14.6f, 6.5f, 11.6f);
        fmp_cubic(&p, 6.4f, 10.0f, 6.9f, 9.0f, 7.5f, 8.4f);
        fmp_pt(&p, 7.4f, 5.6f);
        fmp_pt(&p, 9.6f, 6.9f);
        fmp_cubic(&p, 11.2f, 6.5f, 12.8f, 6.5f, 14.4f, 6.9f);
        fmp_pt(&p, 16.6f, 5.6f);
        fmp_pt(&p, 16.5f, 8.4f);
        fmp_cubic(&p, 17.1f, 9.0f, 17.6f, 10.0f, 17.5f, 11.6f);
        fmp_cubic(&p, 17.4f, 14.6f, 16.0f, 15.9f, 14.6f, 16.4f);
        ui_fill_path(c, p.xy, p.counts, p.n, col);
        break;
    }
    case FmI_Kofi:
        /* the cup with a heart on it, and its handle */
        fmp_rbox(&p, 2.5f, 6.5f, 16.5f, 19.5f, 1.0f, 1.0f, 4.0f, 4.0f);
        fmp_move(&p);
        fmp_pt(&p, 9.5f, 16.0f);
        fmp_cubic(&p, 7.0f, 14.2f, 5.6f, 12.6f, 5.9f, 11.0f);
        fmp_cubic(&p, 6.2f, 9.4f, 8.3f, 8.9f, 9.5f, 10.4f);
        fmp_cubic(&p, 10.7f, 8.9f, 12.8f, 9.4f, 13.1f, 11.0f);
        fmp_cubic(&p, 13.4f, 12.6f, 12.0f, 14.2f, 9.5f, 15.95f);
        ui_fill_path(c, p.xy, p.counts, p.n, col);
        fmp_init(&p, cx, cy, size);
        fmp_rbox(&p, 15.5f, 8.0f, 22.0f, 16.0f, 3.2f, 3.2f, 3.2f, 3.2f);
        fmp_rbox(&p, 16.5f, 10.0f, 19.6f, 14.0f, 1.5f, 1.5f, 1.5f, 1.5f);
        ui_fill_path(c, p.xy, p.counts, p.n, col);
        break;
    default:
        break;
    }
}

static int fm_row_parts(const char *s, char part[3][64])
{
    int np = 0;
    while (np < 3)
    {
        const size_t n = strcspn(s, "\t");
        snprintf(part[np], sizeof(part[np]), "%.*s", (int)min(n, sizeof(part[np]) - 1), s);
        np++;
        if (s[n] != '\t')
            break;
        s += n + 1;
    }
    return np;
}

/* Use the same measured rectangles, focus, selection and enabled states as Modern. */
static void fm_paint_classic(const struct FmPage *p)
{
    const unsigned short flags = RendererGetDrawFlags();
    RendererSetDrawFlags(0);
    const float u = p->u;
    for (int i = 0; i < p->n; i++)
    {
        const struct FmEl *e = &p->el[i];
        const float x = e->r.x0, y = e->r.y0, x1 = e->r.x1, y1 = e->r.y1;
        const float w = x1 - x, h = y1 - y;
        const int state = fm_el_state(p, e);
        const TbBool hot = (state == UmS_Hot) || (state == UmS_Down);
        switch (e->kind)
        {
        case FmK_DmCell: case FmK_DmPin: dm_cell(NULL,e,x,y,state); break;
        case FmK_DmCard: dm_paint_card(NULL,e,x,y,state); break;
        case FmK_DmMap: dm_paint(NULL,x,y,w); break;
        case FmK_DmOption: dm_paint_option(NULL,e,x,y,state); break;
        case FmK_DmWarn: dm_paint_warn(NULL,e,x,y); break;
        case FmK_Difficulty: world_difficulty_bar(NULL,NULL,x,y,w,h); break;
        case FmK_Heading:
        {
            const float pad = fmaxf(0.0f, (w - h * 10.0f) * 0.5f);
            cgf_button(x + pad, y, x1 - pad, y1, state, e->px, e->text);
            break;
        }
        case FmK_List:
            cgf_box(x, y, x1, y1, u);
            break;
        case FmK_Row:
        {
            const TbBool selected = (e->style & 1) != 0, bad = (e->style & 2) != 0;
            const float pad = 9.0f * u, width = w - 2.0f * pad;
            if (selected || hot)
                cgf_well(x, y, x1, y1, selected, u);
            cgf_text(bad ? 3 : selected || hot ? 2 : 1, x + pad, y, width, h * 0.52f, 0, e->px * 1.25f, e->text);
            char part[3][64];
            const int n = fm_row_parts(e->text2, part);
            const float col = (n == 1) ? width : width / 3.0f;
            for (int k = 0; k < n; k++)
                cgf_text(bad ? 3 : 1, x + pad + (float)k * col, y + h * 0.52f, col, h * 0.44f, k, e->px * 1.06f, part[k]);
            break;
        }
        case FmK_Arrow:
        {
            const int sprite = e->style ? GFS_scrollbar_btmarrow_std : GFS_scrollbar_toparrow_std;
            LbSpriteDrawScaled((int)x, (int)(y + h * 0.2f), get_frontend_sprite(sprite + hot), (int)w, (int)(h * 0.6f));
            break;
        }
        case FmK_Button:
            cgf_button(x, y, x1, y1, state, h * 0.68f, e->text);
            break;
        case FmK_Input:
            cgf_input(x, y, x1, y1, state, e->text, e->text2, fm_el_typing(e) ? max(0, input_field_pos) : -1);
            break;
        case FmK_Label:
        case FmK_Note:
            if (e->text2 != NULL)
            {
                cgf_text(2, x, y, w, h * 0.5f, 1, h * 0.49f, e->text);
                cgf_text(1, x, y + h * 0.5f, w, h * 0.5f, 1, h * 0.45f, e->text2);
            }
            else
                cgf_text(e->off ? 3 : 2, x, y, w, h, e->align, e->px * 1.25f, e->text);
            break;
        }
    }
    RendererSetDrawFlags(flags);
}

static void fm_paint_el(struct UiCanvas *c, const struct UmStyle *st, const struct FmPage *p,
    const struct FmEl *e, float ox, float oy)
{
    const float x0 = e->r.x0 - ox, y0 = e->r.y0 - oy, x1 = e->r.x1 - ox, y1 = e->r.y1 - oy;
    const float u = st->u;
    const TbBool flat = st->flat;
    const int state = fm_el_state(p, e);
    switch (e->kind)
    {
    case FmK_DmCell: case FmK_DmPin: dm_cell(c,e,x0,y0,state); break;
    case FmK_DmCard: dm_paint_card(c,e,x0,y0,state); break;
    case FmK_DmMap: dm_paint(c,x0,y0,x1-x0); break;
    case FmK_DmOption: dm_paint_option(c,e,x0,y0,state); break;
    case FmK_DmWarn: dm_paint_warn(c,e,x0,y0); break;
    case FmK_Difficulty: world_difficulty_bar(c,st,x0,y0,x1-x0,y1-y0); break;
    case FmK_Heading:
        ui_text_box(c, UiF_Head, ui_text_fit(UiF_Head, e->px, 0.6f * u, x1 - x0, e->text), x0, y0, x1 - x0, y1 - y0, 1,
            UM_BRIGHT, 0.6f * u, !flat, e->text);
        break;
    case FmK_Label:
        ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, e->px, 0.0f, x1 - x0, e->text), x0, y0, x1 - x0, y1 - y0, e->align,
            e->off ? UM_DIM : UM_SOFT, 0.0f, !flat, e->text);
        break;
    case FmK_Note:
        if (e->text2 != NULL)
        {
            const float hh = (y1 - y0) * 0.5f;
            ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, e->px, 0.0f, x1 - x0, e->text), x0, y0, x1 - x0, hh, 1, UM_BRIGHT,
                0.0f, !flat, e->text);
            ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, e->px * 0.9f, 0.0f, x1 - x0, e->text2), x0, y0 + hh, x1 - x0, hh,
                1, UM_DIM, 0.0f, !flat, e->text2);
        } else
            ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, e->px, 0.0f, x1 - x0, e->text), x0, y0, x1 - x0, y1 - y0, 1,
                UM_SOFT, 0.0f, !flat, e->text);
        break;
    case FmK_Button:
        if (dm.home)
            um_button_radius(c, st, x0, y0, x1, y1, e->style, state, e->px, e->text, dm_corner());
        else
            um_button(c, st, x0, y0, x1, y1, e->style, state, e->px, e->text);
        break;
    case FmK_List:
        um_well(c, st, x0, y0, x1, y1, flat ? 0.0f : 9.0f * u);
        break;
    case FmK_Icon:
    {
        um_button(c, st, x0, y0, x1, y1, UmB_Normal, state, e->px, "");
        const TbBool lit = (state == UmS_Hot) || (state == UmS_Down);
        const UiColour col = (state == UmS_Off) ? UIC(110, 92, 64, 255) : (lit ? UM_GOLD_HI : UM_GOLD);
        fm_paint_icon(c, e->id, (x0 + x1) * 0.5f, (y0 + y1) * 0.5f + ((state == UmS_Down) ? 1.0f : 0.0f), (y1 - y0) * 0.62f,
            col);
        break;
    }
    case FmK_Row:
    {
        const TbBool chosen = ((e->style & 1) != 0), bad = ((e->style & 2) != 0);
        const float r = flat ? 0.0f : 6.0f * u;
        if (chosen)
        {
            if (flat)
                ui_fill_rrect(c, x0, y0, x1, y1, 0.0f, UIC(66, 44, 24, 255), UIC(66, 44, 24, 255), false);
            else
                ui_fill_rrect(c, x0, y0, x1, y1, r, UIC(255, 196, 120, 46), UIC(255, 170, 90, 22), false);
            ui_stroke_rrect(c, x0, y0, x1, y1, r, max(1.0f, 1.5f * u), UM_GOLD);
        } else
        if (state == UmS_Hot || state == UmS_Down)
        {
            if (flat)
                ui_stroke_rrect(c, x0, y0, x1, y1, 0.0f, 1.0f, UIC(120, 92, 52, 255));
            else
                ui_fill_rrect(c, x0, y0, x1, y1, r, UIC(255, 226, 196, 20), UIC(255, 226, 196, 8), false);
        }
        const float pad = 10.0f * u, h = y1 - y0;
        ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, e->px, 0.0f, x1 - x0 - 2.0f * pad, e->text), x0 + pad, y0 + h * 0.06f,
            x1 - x0 - 2.0f * pad, h * 0.5f, 0, bad ? UM_DIM : (chosen ? UM_LIGHT : UM_BRIGHT), 0.0f, !flat, e->text);
        if (e->text2 != NULL)
        {
            /* the second line, "<left>\t<middle>\t<right>" (the day, the seed, when it was saved: the user, 2026-12-08,
               "move the Date and time to the far right and the Seed to the middle of the row"), one size for all three */
            char part[3][64];
            const int np = fm_row_parts(e->text2, part);
            const float lw = x1 - x0 - 2.0f * pad, ly = y0 + h * 0.5f, lh = h * 0.42f;
            const UiColour dc = bad ? UIC(190, 110, 90, 255) : UM_DIM;
            if (np == 1)
                ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, e->px * 0.78f, 0.0f, lw, part[0]), x0 + pad, ly, lw, lh, 0, dc,
                    0.0f, !flat, part[0]);
            else
            {
                const float third = lw / 3.0f, gap = 4.0f * u;
                float px = e->px * 0.78f;
                for (int k = 0; k < np; k++)
                    px = fminf(px, ui_text_fit(UiF_Body, px, 0.0f, third - gap, part[k]));
                for (int k = 0; k < np; k++)
                {
                    if (part[k][0] != '\0')
                        ui_text_box(c, UiF_Body, px, x0 + pad + (float)k * third, ly, third, lh, k, dc, 0.0f, !flat, part[k]);
                }
            }
        }
        break;
    }
    case FmK_Arrow:
    {
        const TbBool lit = (state == UmS_Hot) || (state == UmS_Down);
        const UiColour col = (state == UmS_Off) ? UIC(110, 92, 64, 255) : (lit ? UM_GOLD_HI : UM_GOLD);
        const float cx = (x0 + x1) * 0.5f, cy = (y0 + y1) * 0.5f, w = (x1 - x0) * 0.32f, hh = (y1 - y0) * 0.2f;
        const float dir = (e->style == 0) ? -1.0f : 1.0f;
        if (!flat && lit)
            ui_fill_rrect(c, x0, y0, x1, y1, (x1 - x0) * 0.5f, UIC(255, 226, 196, 26), UIC(255, 226, 196, 10), false);
        const float pts[6] = {cx - w, cy - dir * hh, cx + w, cy - dir * hh, cx, cy + dir * hh};
        const int counts[1] = {3};
        ui_fill_path(c, pts, counts, 1, col);
        break;
    }
    case FmK_Input:
    {
        const TbBool typing = fm_el_typing(e);
        const float r = dm.home ? dm_corner() : flat ? 0.0f : 6.0f * u;
        if (dm.home)
            dm_well(c, st, x0, y0, x1, y1);
        else
            um_well(c, st, x0, y0, x1, y1, r);
        if (typing)
            ui_stroke_rrect(c, x0, y0, x1, y1, r, max(1.0f, 1.5f * u), UM_GOLD);
        else
        if ((state == UmS_Hot) && !flat)
            ui_stroke_rrect(c, x0, y0, x1, y1, r, 1.0f, UIC(255, 214, 150, 120));
        const float pad = 8.0f * u, w = x1 - x0 - 2.0f * pad;
        const char *text = (e->text != NULL) ? e->text : "";
        if ((text[0] == '\0') && !typing && (e->text2 != NULL))
        {
            ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, e->px * 0.9f, 0.0f, w, e->text2), x0 + pad, y0, w, y1 - y0, 0,
                UM_DIM, 0.0f, false, e->text2);
            break;
        }
        /* the end of a line longer than the box (what is being typed stays in sight) */
        const char *shown = text;
        while ((shown[0] != '\0') && (ui_text_width(UiF_Body, e->px, 0.0f, shown) > w - 3.0f * u))
            shown++;
        if (typing && ui_edit_all_selected())
            ui_fill_rrect(c,x0+pad,y0+4*u,x0+pad+ui_text_width(UiF_Body,e->px,0,shown),y1-4*u,2*u,UIC(154,83,38,255),UIC(154,83,38,255),false);
        ui_text_box(c, UiF_Body, e->px, x0 + pad, y0, w, y1 - y0, 0, (state == UmS_Off) ? UM_DIM : UM_BRIGHT, 0.0f, !flat, shown);
        if (typing && (((LbTimerClock() / 530) & 1) == 0))
        {
            /* the caret, where typing goes (input_field_pos) */
            char before[sizeof(fm_seed) + sizeof(fm_name)];
            const size_t skip = (size_t)(shown - text);
            size_t pos = (input_field_pos > 0) ? (size_t)input_field_pos : 0;
            if (pos > strlen(text))
                pos = strlen(text);
            if (pos < skip)
                pos = skip;
            snprintf(before, sizeof(before), "%.*s", (int)(pos - skip), shown);
            const float cx = x0 + pad + ui_text_width(UiF_Body, e->px, 0.0f, before) + 1.0f;
            const float cap = ui_text_cap(UiF_Body, e->px);
            const float cy = (y0 + y1) * 0.5f;
            ui_fill_rrect(c, cx, cy - cap * 0.75f, cx + max(1.0f, 1.4f * u), cy + cap * 0.75f, 0.0f, UM_GOLD_HI, UM_GOLD_HI, false);
        }
        break;
    }
    default:
        break;
    }
}

/* A newly claimed spot may already have been assigned to that player in
 * the preview. In that case only its numbered pin changes. Recompute the
 * projected seats only when an input to dm_preview_layout has changed. */
static uint32_t fm_hash_dm_map(uint32_t h)
{
    static struct DmBoard board;
    static struct DmArena layout;
    static uint32_t board_version;
    static int previous_count = -1;
    static uint8_t spots[DmMaxRealms];
    const struct DmRoster *r = &dm_room.roster;
    const int count = min(r->count, DmMaxRealms);
    TbBool changed = count != previous_count;
    if (memcmp(&board, &dm_room.board, sizeof(board))) {
        board = dm_room.board;
        ++board_version;
        changed = true;
    }
    for (int j = 0; j < count; ++j) {
        const struct DmMember *member = &r->member[j];
        if (spots[j] != member->spot) {
            spots[j] = member->spot;
            changed = true;
        }
        /* The ordered colours determine the shade of every repeated colour. */
        h = fm_hash_add(h, &member->colour, sizeof(member->colour));
    }
    if (changed) {
        previous_count = count;
        if (!dm_preview_layout(&layout))
            memset(&layout, 0, sizeof(layout));
    }
    h = fm_hash_add(h, &board_version, sizeof(board_version));
    h = fm_hash_add(h, &r->count, sizeof(r->count));
    h = fm_hash_add(h, &layout, sizeof(layout));
    return fm_hash_add(h, &dm_room.detailed, sizeof(dm_room.detailed));
}

/** One transparent canvas. Repaint intersecting elements in their original z order. */
static void fm_paint(const struct FmPage *p)
{
    if (p->n <= 0)
        return;
    const TbBool flat = um_host_flat();
    const struct UmStyle st = {p->u, flat};
    float bx0 = p->el[0].r.x0, by0 = p->el[0].r.y0, bx1 = p->el[0].r.x1, by1 = p->el[0].r.y1;
    for (int i = 1; i < p->n; i++)
    {
        bx0 = fminf(bx0, p->el[i].r.x0);
        by0 = fminf(by0, p->el[i].r.y0);
        bx1 = fmaxf(bx1, p->el[i].r.x1);
        by1 = fmaxf(by1, p->el[i].r.y1);
    }
    const int m = flat ? 2 : (int)ceilf(18.0f * p->u) + 2; /* (room for a lit button's glow) */
    const int x0 = max(0, (int)floorf(bx0) - m), y0 = max(0, (int)floorf(by0) - m);
    const int x1 = min((int)MyScreenWidth, (int)ceilf(bx1) + m), y1 = min((int)MyScreenHeight, (int)ceilf(by1) + m);
    const int cw = x1 - x0, ch = y1 - y0;
    if ((cw <= 0) || (ch <= 0))
        return;
    _Static_assert(FM_ELS <= UM_PARTS, "Each page element needs a dirty rectangle");
    struct UmPart parts[FM_ELS];
    int count = 0;
    for (int i = 0; i < p->n; i++)
    {
        uint32_t h = 2166136261u;
        const struct FmEl *e = &p->el[i];
        const int state = fm_el_state(p, e);
        const TbBool typing = (e->kind == FmK_Input) && fm_el_typing(e);
        const int caret = typing ? (int)(((LbTimerClock() / 530) & 1) | ((input_field_pos & 0xff) << 1) | (ui_edit_all_selected()<<9)) : -1;
        h = fm_hash_add(h, e, offsetof(struct FmEl, text));
        h = fm_hash_add(h, &state, sizeof(state));
        h = fm_hash_add(h, &caret, sizeof(caret));
        if (e->kind == FmK_DmMap || e->kind == FmK_DmCard) {
            const TbBool reveal = dm_resources_shown(&dm_room.rules);
            h = fm_hash_add(h,&reveal,sizeof(reveal));
        }
        if (e->kind == FmK_DmMap)
            h = fm_hash_dm_map(h);
        if (dm.picker.open && e->id == FmI_DmRole)
            h = fm_hash_add(h,&dm.picker.reverse,sizeof(dm.picker.reverse));
        if (e->kind == FmK_DmCard) {
            const int map = dm.picker.visible[e->id-FmI_Slot];
            h = fm_hash_add(h,&map,sizeof(map));
        }
        h = fm_hash_str(h, e->text);
        h = fm_hash_str(h, e->text2);
        if (e->kind == FmK_DmPin)
            h = fm_hash_add(h, dm_colour(e->style), sizeof(dm.swatches[0]));
        if (e->kind == FmK_DmCell) {
            /* Include the same extra data as dm_cell. A progress packet or
             * a spot assignment does not change the four cells of a row. */
            if (e->style >= DmCell_Swatch)
                h = fm_hash_add(h, dm_colour(DmSeatBase+e->style-DmCell_Swatch), sizeof(dm.swatches[0]));
            if (e->id >= FmI_Slot && e->id < FmI_Pin && (e->id-FmI_Slot)%4 == 0) {
                const int seat = dm_slot((e->id-FmI_Slot)/4);
                const struct DmMember *member = seat >= 0 ? &dm_room.roster.member[seat] : NULL;
                const uint8_t status = member ? 1 + !!member->ready + 2*!!member->bot : 0;
                h = fm_hash_add(h, &status, sizeof(status));
            }
        }
        if (dm.home && e->id == FmI_DmSize)
            h ^= um_hash("%d %d %d",dm.slider_side,dm_room.board.side,dm.picker.view);
        float room = dm.home ? fmaxf(6*dm_corner(),m) : m;
        /* Include the glow and press offset in the old and new dirty bounds.
           Ready and the lobby cells use their own scale in dm_cell. */
        if (!flat && e->kind == FmK_Button && e->style == UmB_Primary)
            room = fmaxf(room,35*p->u);
        if (!flat && e->kind == FmK_DmCell && e->id) {
            const float scale = e->id == FmI_Ready ? e->px/21 : fmaxf(.4f,(e->r.y1-e->r.y0)/26);
            room = fmaxf(room,(e->id == FmI_Ready || e->style == DmCell_Own ? 35 : 19)*scale);
        }
        um_part(parts,&count,1,0,e->r.x0-x0,e->r.y0-y0,e->r.x1-e->r.x0,e->r.y1-e->r.y0,room,h);
    }
    char key[96];
    snprintf(key, sizeof(key), "%d %d %d %d %d %d %.4f", p->page, x0, y0, cw, ch, (int)dm.home, (double)p->u);
    fm_host.name = "front_main";
    fm_host.slot = UmSl_Menu;
    const TbBool full = um_host_begin(&fm_host, cw, ch, key);
    if (fm_host.canvas.w != cw || fm_host.canvas.h != ch)
        return;
    struct UmRegions regions;
    const int changed = um_host_overlay_parts(&fm_host, parts, count, full, &regions);
    for (int j = 0; j < changed; ++j)
    {
        const int *d = regions.box[j];
        ui_canvas_clip(&fm_host.canvas, d[0], d[1], d[2], d[3]);
        for (int i = 0; i < p->n; i++) {
            const struct UmPart *b = &parts[i];
            if (b->x1 > d[0] && b->x0 < d[2] && b->y1 > d[1] && b->y0 < d[3])
                fm_paint_el(&fm_host.canvas, &st, p, &p->el[i], (float)x0, (float)y0);
        }
    }
    if (changed) {
        um_host_parts_end(&fm_host);
        um_host_painted(&fm_host, 0);
        if (getenv("KFX_UI_REPAINT_CHECK")) {
            /* Compare against this exact page, including its current map and
               animation state. A different run can have different content. */
            struct UiCanvas check = {0};
            if (ui_canvas_size(&check, cw, ch)) {
                for (int i = 0; i < p->n; ++i)
                    fm_paint_el(&check, &st, p, &p->el[i], (float)x0, (float)y0);
                if (memcmp(check.px, fm_host.canvas.px, (size_t)cw * ch * 4))
                    ERRORLOG("Molten repaint differs on page %d, %d regions", p->page, changed);
                else
                    SYNCLOG("Molten repaint matches page %d, %d regions", p->page, changed);
                ui_canvas_free(&check);
            }
        }
    }
    um_host_show(&fm_host, x0, y0);
}

/* Eliminated players may return before the last team wins. Show their
 * actual lobby, read-only until the simulation releases all the seats. */
void front_dm_waiting(void)
{
    static struct FmPage p;
    p.n = p.first_input = 0;
    p.page = FmP_Create;
    dm.home = 1;
    SDL_strlcpy(dm.info,world_text("Match in progress"),sizeof(dm.info));
    dm_layout(&p);
    for (int i = 0; i < p.n; ++i)
        if (p.el[i].id) p.el[i].off = true;
    fm_paint(&p);
    dm.home = 0;
}

/* the title as decoded: premultiplied RGBA */
static unsigned char *fm_title_px = NULL;
static int fm_title_w = 0, fm_title_h = 0;
static TbBool fm_title_tried = false;

/** A PNG decoded to premultiplied RGBA (malloc'd), or NULL. */
static unsigned char *fm_png_decode(const unsigned char *png, unsigned int png_size, int *out_w, int *out_h)
{
    spng_ctx *ctx = spng_ctx_new(0);
    if (ctx == NULL)
        return NULL;
    struct spng_ihdr ihdr;
    size_t size = 0;
    unsigned char *px = NULL;
    if ((spng_set_png_buffer(ctx, png, png_size) == 0) && (spng_get_ihdr(ctx, &ihdr) == 0)
        && (spng_decoded_image_size(ctx, SPNG_FMT_RGBA8, &size) == 0) && (size == (size_t)ihdr.width * ihdr.height * 4u))
    {
        px = (unsigned char *)malloc(size);
        if ((px != NULL) && (spng_decode_image(ctx, px, size, SPNG_FMT_RGBA8, SPNG_DECODE_TRNS) != 0))
        {
            free(px);
            px = NULL;
        }
    }
    spng_ctx_free(ctx);
    if (px == NULL)
        return NULL;
    for (size_t i = 0; i < size; i += 4)
    {
        const unsigned a = px[i + 3];
        px[i + 0] = (unsigned char)((px[i + 0] * a + 127) / 255);
        px[i + 1] = (unsigned char)((px[i + 1] * a + 127) / 255);
        px[i + 2] = (unsigned char)((px[i + 2] * a + 127) / 255);
    }
    *out_w = (int)ihdr.width;
    *out_h = (int)ihdr.height;
    return px;
}

static TbBool fm_title_load(void)
{
    if (fm_title_px != NULL)
        return true;
    if (fm_title_tried)
        return false;
    fm_title_tried = true;
    fm_title_px = fm_png_decode(front_title_png, front_title_png_size, &fm_title_w, &fm_title_h);
    if (fm_title_px == NULL)
    {
        ERRORLOG("Main menu: the title picture could not be decoded");
        return false;
    }
    return true;
}

/* The menus' pointer (2026-12-07, the user: "swap the main menu cursor to this high resolution one"): their picture,
   decoded once. OpenGL and Vulkan draw it in place of the old pointer sprite (52 x 40), as wide, with its left horn's
   tip on the spot that clicks (RendererSetPointerPicture). The software renderer and WINDOW_STYLE=CLASSIC keep the
   sprite. */
#define FM_CURSOR_UNITS_W 52
static unsigned char *fm_cursor_px = NULL;
static int fm_cursor_w = 0, fm_cursor_h = 0, fm_cursor_hot_x = 0, fm_cursor_hot_y = 0;
static TbBool fm_cursor_tried = false;

void front_main_pointer_picture(const struct TbSprite *spr)
{
    if (!fm_cursor_tried)
    {
        fm_cursor_tried = true;
        fm_cursor_px = fm_png_decode(front_cursor_png, front_cursor_png_size, &fm_cursor_w, &fm_cursor_h);
        if (fm_cursor_px == NULL)
            ERRORLOG("Main menu: the pointer's picture could not be decoded");
        else
        {
            /* the spot that clicks: the picture's top-left-most solid pixel (the left horn's tip) */
            int best = 1 << 30;
            for (int y = 0; y < fm_cursor_h; y++)
                for (int x = 0; x < fm_cursor_w; x++)
                    if ((fm_cursor_px[((size_t)y * fm_cursor_w + x) * 4 + 3] >= 128) && (x + y < best))
                    {
                        best = x + y;
                        fm_cursor_hot_x = x;
                        fm_cursor_hot_y = y;
                    }
        }
    }
    if ((spr == NULL) || (fm_cursor_px == NULL) || !front_main_modern())
        RendererSetPointerPicture(NULL, NULL, 0, 0, 0, 0, 0);
    else
        RendererSetPointerPicture(spr, fm_cursor_px, fm_cursor_w, fm_cursor_h, fm_cursor_hot_x, fm_cursor_hot_y,
            FM_CURSOR_UNITS_W);
}

#include "front_title.inc"

/** The launcher's title in the top right: scaled smoothly on the CPU to its size on this screen (sampled several
 *  times a pixel when smaller), with a soft dark shadow down and to the right as the launcher shows it. */
static void fm_paint_title(const struct FmPage *p, TbBool show)
{
    const int tw = (int)floorf(p->title.x1 - p->title.x0 + 0.5f), th = (int)floorf(p->title.y1 - p->title.y0 + 0.5f);
    if ((tw < 8) || (th < 4) || !fm_title_load())
        return;
    const float ut = (float)th / 122.0f;
    const int dx = max(1, (int)floorf(2.5f * ut + 0.5f)), dy = max(1, (int)floorf(3.5f * ut + 0.5f));
    const int r = max(1, (int)floorf(2.5f * ut + 0.5f));
    const int cw = tw + dx + r + 1, ch = th + dy + r + 1;
    const TbBool flat = um_host_flat();
    char key[64];
    snprintf(key, sizeof(key), "title %d %d %d", tw, th, (int)flat);
    fm_title_host.name = "front_title";
    fm_title_host.slot = UmSl_Library;
    if (um_host_begin(&fm_title_host, cw, ch, key))
    {
        const unsigned long t0 = (unsigned long)LbTimerClock();
        struct UiCanvas *c = &fm_title_host.canvas;
        fm_render_title(c, tw, th, dx, dy, r, flat);
        um_host_painted(&fm_title_host, t0);
    }
    if (show)
        um_host_show(&fm_title_host, (int)floorf(p->title.x0 + 0.5f), (int)floorf(p->title.y0 + 0.5f));
}

/* The menus' music. The user, 2026-12-08: "make keeper02.ogg, keeper04.ogg and keeper05.ogg play randomly when
   entering the Main Menu", and "If you stay in the menu it should rotate between tracks". Picked by the clock, not
   the game's random numbers (those are the world's). */
static const char *const fm_music[] = {"keeper02.ogg", "keeper04.ogg", "keeper05.ogg"};
static int fm_music_last = -1;   /* the last one picked (-1: none yet) */
static TbBool fm_music_on;       /* the menus' music is the one playing */
static TbBool fm_music_failed;   /* the last one didn't play (no sound, no file): no more tries until the next time */
static TbClockMSec fm_music_from; /* when the one playing started */

static void fm_music_play(const char *why)
{
    static uint32_t rng = 0;
    const int n = (int)(sizeof(fm_music) / sizeof(fm_music[0]));
    if (rng == 0)
        rng = (uint32_t)SDL_GetPerformanceCounter() | 1u;
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    int pick = (int)(rng % (uint32_t)((fm_music_last < 0) ? n : n - 1));
    if ((fm_music_last >= 0) && (pick >= fm_music_last))
        pick++; /* (never the same one twice running) */
    fm_music_last = pick;
    fm_music_on = true;
    fm_music_from = LbTimerClock();
    const TbBool played = play_music_fgroup_once(FGrp_Music, fm_music[pick]);
    fm_music_failed = !played;
    SYNCLOG("Main menu: music %s (%s)%s", fm_music[pick], why, played ? "" : ": not playing (no sound, or no such file)");
}

void front_main_music_start(void)
{
    fm_music_play("the menus came up");
}

void front_main_music_tick(void)
{
    if (!fm_music_on || fm_music_failed)
        return;
    /* test hook KFX_MENU_MUSIC_CUT=<ms>: each one stopped after that long, as if it had ended (the rotation seen
       without waiting minutes) */
    static const char *cut = NULL;
    static TbBool cut_read = false;
    if (!cut_read)
    {
        cut = getenv("KFX_MENU_MUSIC_CUT");
        cut_read = true;
    }
    if ((cut != NULL) && (LbTimerClock() - fm_music_from > (TbClockMSec)atoi(cut)) && !music_ended())
        stop_music(false);
    if (music_ended())
        fm_music_play("the one before ended");
}

void front_main_music_leave(void)
{
    if (!fm_music_on)
        return;
    fm_music_on = false;
    stop_music(true);
}

void front_main_prepare_title(void)
{
    if (fm_page_of(frontend_menu_state) == FmP_Main && front_main_modern())
    {
        fm_changed();
        fm_paint_title(fm_page(), false);
    }
}

TbBool front_main_holding(void)
{
    return front_main_modern() && front_main_family(frontend_menu_state) && world_curtain_picture_ready() &&
        front_scenery_holding();
}

TbBool front_main_background(void)
{
    if (!front_main_modern() || !front_main_family(frontend_menu_state))
        return false;
    /* the pages behind the main menu darken it a little, so their words stay easy to read (the frontend's own
       picture too, when there is no live background) */
    /* (2026-12-08: none behind the Options' Video pages: the scenery shows their changes) */
    /* (2026-12-11, the user: the main menu's menus don't dim their background any more) */
    const float veil = 0.0f;
    if (front_scenery_draw(veil))
        return true;
    front_scenery_veil(veil);
    return false;
}

TbBool front_social_lobby(void)
{
    return frontend_menu_state == FeSt_SP_CREATE && dm.home && dm.open && !dm_room.active &&
        !dm.editing && !dm.picker.open && !dm.dropdown;
}

void front_profile_poll(void)
{
    /* Do not stall a guest's reliable lobby channel while the modal owns input. */
    if (dm.home && dm.open) {
        dm_front_tick();
        if (dm_room.active || !dm.open) profile_close();
    }
}

void front_main_draw(void)
{
    fm_draws++;
    const int page = fm_page_of(frontend_menu_state);
    if (page != FmP_None)
    {
        fm_changed();
        const struct FmPage *p = fm_page();
        if (page == FmP_Main)
            fm_paint_title(p, true);
        if (front_main_modern())
            fm_paint(p);
        else
            fm_paint_classic(p);
        if (dm.home && dm.open) {
            struct ProfileBadge list[DmMaxRealms];
            const int count = dm_badges(p,list);
            profile_badges_draw(list,count);
        }
    }
    memset(fm_st, 0, sizeof(fm_st));
    fm_changed();
}

/******************************************************************************/
/* The pages' frontend states */

static void fm_multi_pick(void);

void front_main_setup(int state)
{
    fm_confirm = false;
    fm_renaming = false;
    switch (state)
    {
    case FeSt_SP_WORLDS:
        fm_status[0] = '\0';
        fm_relist();
        turn_on_menu(GMnu_FESP_WORLDS);
        break;
    case FeSt_SP_CREATE:
        turn_on_menu(GMnu_FESP_CREATE);
#ifndef KFX_ANDROID
        if (!dm.home)
            fm_focus(FmI_Name); /* (typing goes into the name at once; on a phone a tap opens the keyboard) */
#endif
        break;
    case FeSt_MP_MENU:
        fm_status[0] = '\0';
        fm_multi_pick();
        turn_on_menu(GMnu_FEMP_MENU);
        break;
    default:
        break;
    }
    fm_changed();
}

void front_main_shutdown(int state)
{
    profile_close();
    if (fm_input_is_mine())
    {
        input_button = NULL;
        LbStopTextInput();
    }
    switch (state)
    {
    case FeSt_SP_WORLDS: turn_off_menu(GMnu_FESP_WORLDS); break;
    case FeSt_SP_CREATE: front_dm_touch(-1,0,0); if (dm.open && !dm_room.active) dm_leave(); dm.home = dm.open = dm.editing = 0; world_rules_screen_close(); turn_off_menu(GMnu_FESP_CREATE); break;
    case FeSt_MP_MENU: turn_off_menu(GMnu_FEMP_MENU); break;
    default: break;
    }
    fm_confirm = false;
    fm_renaming = false;
    fm_changed();
}

TbBool front_main_test_step(char cmd, int arg)
{
    switch (cmd)
    {
    case 'z':
        if (arg >= 200) { social_panel_test(arg-200); return true; }
        if (arg >= 100 && arg < 100+DmMaxRealms && dm.home && dm.open) {
            const struct FmPage *p = fm_page();
            int seat = arg-100;
            if (seat < dm_room.roster.count) {
                const struct FmEl *e = fm_find(p,FmI_Slot+4*dm_room.roster.member[seat].slot);
                if (e) dm_open_portrait(p,e->r.x0+roundf(e->px*1.55f)+(e->r.y1-e->r.y0)*.5f,
                                        (e->r.y0+e->r.y1)*.5f);
            }
            SYNCLOG("Profile: lobby seat %d hit %d",arg-100,profile_visible());
        } else profile_test_click(arg);
        return true;
    case 'b':
        if (arg == FmI_Profile && profile_menu_visible()) {
            profile_menu_test();
            return true;
        }
        /* fall through */
        /* KFX_WORLD_MENU: click a specific placed button, also on sorted team sheets. */
    case 'k':
    {
        /* the arg-th clickable button that is on the screen, clicked (as the mouse would) */
        int k = 0;
        for (int i = 0; i < ACTIVE_BUTTONS_COUNT; i++)
        {
            struct GuiButton *b = &active_buttons[i];
            if (((b->flags & LbBtnF_Active) == 0) || ((b->flags & LbBtnF_Enabled) == 0) || (b->click_event == NULL)
                || (b->width <= 0) || (b->height <= 0))
                continue;
            if ((cmd == 'b' ? fm_id(b) : k++) != arg)
                continue;
            SYNCLOG("Main menu test: clicking button %d (hover id %d), hit %d", arg, fm_id(b),
                check_if_pos_is_over_button(b, b->scr_pos_x + b->width/2, b->scr_pos_y + b->height/2));
            if (b->gbtype == LbBtnT_EditBox)
            {
                input_button = b;
                LbStartTextInput();
                setup_input_field(b, get_string(GUIStr_MnuUnused));
            } else
                b->click_event(b);
            fm_changed();
            return true;
        }
        SYNCLOG("Main menu test: no button %d to click", arg);
        return true;
    }
    case 'v': /* Deathmatch fixtures: no socket is opened by filling the roster. */
        if (arg == 0) {
            const char *nick = getenv("KFX_DM_GUEST");
            front_dm_join(nick && *nick ? nick : "Guest","127.0.0.1",DmPort);
            return true;
        }
        if (!dm.home) return false;
        if ((arg == 19 || arg == 20) && dm.picker.open) {
            const struct FmEl *e = fm_find(fm_page(),FmI_Slot);
            if (e) {
                const float star = dm_star_size(e);
                lbDisplay.MMouseX = (arg == 19 ? e->r.x1-star/2 : (e->r.x0+e->r.x1)/2)/pixel_size;
                lbDisplay.MMouseY = (e->r.y0+star/2)/pixel_size;
            }
        } else if (arg == 17 && dm.picker.open) {
            const struct FmEl *e = fm_find(fm_page(),FmI_Slot);
            if (e) {
                int x = e->r.x1-dm_star_size(e)/2, y = e->r.y0+dm_star_size(e)/2;
                front_dm_touch(0,x,y);
                front_dm_touch(2,x,y);
            }
        } else if (arg == 18) {
            SYNCLOG("Map picker: open %d, tab %d, view %d, sort %d, reversed %d, count %d, favorites %d, first %d, board %s",
                dm.picker.open,dm.picker.group,dm.picker.view,dm.picker.sort,dm.picker.reverse,dm.picker.count,
                dm.picker.totals[DmFavorites],dm.picker.first,dm_room.roster.map);
        } else if (arg >= 30 && arg < 30+DmvCount && dm.picker.open) {
            const struct FmEl *e = fm_find(fm_page(),FmI_DmSize);
            if (e) {
                const float pad = e->px*.65f;
                const int x = e->r.x0+pad+(e->r.x1-e->r.x0-2*pad)*(arg-30)/(DmvCount-1);
                const int y = (e->r.y0+e->r.y1)/2;
                front_dm_touch(0,(e->r.x0+e->r.x1)/2,y);
                front_dm_touch(1,x,y);
                front_dm_touch(2,x,y);
            }
        } else if (arg == 5) { /* exercise a real long press, including keyboard avoidance */
            const struct FmEl *chat = fm_find(fm_page(),FmI_Chat);
            if (chat) {
                front_dm_touch(0,chat->r.x0+5,chat->r.y0+4);
                dm_touch.down -= 550;
                front_dm_touch(2,chat->r.x0+5,chat->r.y0+4);
            }
        } else if (arg == 6) {
            for (int j=0; j<24; ++j) dm_chat(0,"Choose a team and a starting Heart, then press Ready.");
        } else if (arg == 7 || arg == 9) {
            const struct DmList *list = &dm.list;
            const int x = (list->area.x0+list->track.x0)/2, y = list->area.y1-3;
            if (arg == 7 && list->limit) {
                front_dm_touch(0,x,y);
                front_dm_touch(1,x,y-2*list->row);
                front_dm_touch(2,x,y-2*list->row);
            } else if (arg == 9) wheel_scrolled_down = true;
            SYNCLOG("Deathmatch test: list offset %d, limit %d",dm.offset,list->limit);
        } else if ((arg == 8 || arg == 10) && fm_input_is_mine() && fm_id(input_button) == FmI_DmSeed) {
            /* Exercise the editor's actual capacity, including a ninth keystroke. */
            dm.seed[0] = '\0';
            input_field_pos = 0;
            for (char digit[2] = "1"; digit[0] <= (arg == 8 ? '8' : '9'); ++digit[0]) {
                if (LbLocTextStringInsert(dm.seed,digit,input_field_pos,input_button->maxval))
                    ++input_field_pos;
            }
        } else if (arg == 15 && dm.dropdown) {
            /* Tap outside a popup, directly over a background control. */
            const struct FmPage *p = fm_page();
            for (int i = 0; i < p->first_input; ++i) {
                const struct FmEl *e = &p->el[i];
                if (e->id != (dm.editing ? FmI_DmReveal : FmI_Ready)) continue;
                const int x = (e->r.x0+e->r.x1)/2, y = (e->r.y0+e->r.y1)/2;
                front_dm_touch(0,x,y);
                front_dm_touch(2,x,y);
                break;
            }
        } else if (arg == 12 || arg == 13) {
            const struct FmEl *e = fm_find(fm_page(),FmI_DmSize);
            if (e) {
                int x = arg == 12 ? e->r.x0 : e->r.x1, y = (e->r.y0+e->r.y1)/2;
                front_dm_touch(0,(e->r.x0+e->r.x1)/2,y);
                front_dm_touch(1,x,y);
                front_dm_touch(2,x,y);
            }
        } else if (arg == 11 && dm.list.limit) {
            const int x = (dm.list.track.x0+dm.list.track.x1)/2;
            front_dm_touch(0,x,dm.list.thumb+1);
            front_dm_touch(1,x,dm.list.track.y1);
            front_dm_touch(2,x,dm.list.track.y1);
            SYNCLOG("Deathmatch test: dragged to row %d, limit %d",dm.list.first,dm.list.limit);
        } else if (arg >= 100 && arg < 100+FM_IDS) {
            const struct FmEl *e = fm_find(fm_page(),arg-100);
            if (e) {
                int x = (e->r.x0+e->r.x1)/2, y = (e->r.y0+e->r.y1)/2;
                front_dm_touch(0,x,y);
                front_dm_touch(2,x,y+1);
            }
        } else if ((arg == 14 || arg == DmMaxRealms) && dm_room.host) {
            dm_set_slots(arg-1,0);
        } else if (arg == 1 || arg == 2) {
            dm_chat(arg-1,arg == 1 ? "General test" : "Team test");
        } else if (arg == 3) {
            const struct WorldGameRules *rules = dm.editing ? &dm.draft : &dm_room.rules;
            SYNCLOG("Deathmatch test: classic %d, reveal %d, dropdown %d",dm_rules_classic(rules),dm_resources_shown(rules),dm.dropdown);
            SYNCLOG("Deathmatch test: members %d, self %d, general %d, team %d, can start %d",
                dm_room.roster.count,dm_room.self,dm_room.lines[0],dm_room.lines[1],dm_can_start() && dm_map_ready());
            SYNCLOG("Deathmatch test: side %d, biome %d, starts %d",dm_room.board.side,dm_room.board.biome,dm_room.board.count);
            SYNCLOG("Deathmatch test: seed %u, type %d, board ready %d, fire %d, assist %d",
                (unsigned)dm_room.roster.seed,(int)dm_room.roster.map_type,(int)dm_map_ready(),
                (int)dm_general_on(&dm_room.rules,DmFriendlyFire),(int)dm_general_on(&dm_room.rules,DmAllowAssist));
        }
        fm_changed();
        return true;
    case 'q':
        /* a key pressed, as the keyboard would (its KC_ code: 28 Enter, 1 Escape) */
        if ((arg > 0) && (arg < KC_LIST_END))
        {
            lbKeyOn[arg] = 1;
            lbInkey = (TbKeyCode)arg;
        }
        return true;
    case 'm':
        /* Rename World's box: "Renamed World <n>" */
        snprintf(fm_rename, sizeof(fm_rename), "Renamed World %d", arg);
        fm_changed();
        return true;
    case 'y':
        snprintf(fm_name, sizeof(fm_name), "Test World %d", arg);
        if (arg > 0)
            snprintf(fm_seed, sizeof(fm_seed), "%d", arg);
        else
            fm_seed[0] = '\0';
        fm_changed();
        return true;
    case 'c':
        /* Create World's Create button (after y<n> filled it; the rule tests' same-seed worlds) */
        SYNCLOG("Main menu test: Create (\"%s\", seed \"%s\")", fm_name, fm_seed);
        fm_create();
        return true;
    case 'p':
        /* Singleplayer's "Play Selected World" (the newest world is chosen when the page opens; the rule tests' load) */
        fm_relist();
        SYNCLOG("Main menu test: Play Selected World (world %d of %d)", fm_sel, fm_count);
        fm_play();
        return true;
    default:
        return false;
    }
}

/******************************************************************************/
/* The buttons */

#define FM_BTN(click, btype, id, maintain) \
  { LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, click, NULL, frontend_over_button, btype, 999, 100, 999, 100, 371, 46, fm_draw, 0, GUIStr_Empty, 0, {id}, 0, maintain }
#define FM_END \
  {-1, BID_DEFAULT, 0, 0, NULL, NULL, NULL, 0, 0, 0, 0, 0, 0, 0, NULL, 0, GUIStr_Empty, 0, {0}, 0, NULL }

struct GuiButtonInit front_main_buttons[] = {
  FM_BTN(fm_click, 0, FmI_Single, fm_place),
#ifdef KFX_ANDROID
  FM_BTN(frontend_start_new_game, 3, FmI_Campaign, fm_place),
  FM_BTN(frontend_load_continue_game, 0, FmI_Continue, fm_place),
  FM_BTN(frontend_load_mappacks, 34, FmI_MapPacks, fm_place),
  FM_BTN(frontend_change_state, FeSt_FELOAD_GAME, FmI_Load, fm_place),
#else
  FM_BTN(world_menu_main_continue, 0, FmI_Continue, fm_place),
#endif
  FM_BTN(fm_click, 0, FmI_Multi, fm_place),
  FM_BTN(fm_click, 0, FmI_Options, fm_place),
  FM_BTN(fm_click, 0, FmI_Quit, fm_place),
  FM_BTN(fm_click, 0, FmI_Discord, fm_place),
  FM_BTN(fm_click, 0, FmI_GitHub, fm_place),
  FM_BTN(fm_click, 0, FmI_Kofi, fm_place),
  /* the version line, bottom left at the screen's foot (fm_place: FmI_Version; drawn by world_ui_front_version) */
  { LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, NULL, NULL, NULL, 0, 0, 455, 0, 455, 371, 46, frontend_draw_product_version, 0, GUIStr_Empty, 0, {FmI_Version}, 0, fm_place },
  FM_END,
};

static struct GuiButtonInit fm_worlds_buttons[] = {
  FM_BTN(fm_click, 0, FmI_Row0 + 0, fm_place),
  FM_BTN(fm_click, 0, FmI_Row0 + 1, fm_place),
  FM_BTN(fm_click, 0, FmI_Row0 + 2, fm_place),
  FM_BTN(fm_click, 0, FmI_Row0 + 3, fm_place),
  FM_BTN(fm_click, 0, FmI_Row0 + 4, fm_place),
  FM_BTN(fm_click, 0, FmI_Row0 + 5, fm_place),
  FM_BTN(fm_click, 0, FmI_Row0 + 6, fm_place),
  FM_BTN(fm_click, 0, FmI_Row0 + 7, fm_place),
  FM_BTN(fm_click, 0, FmI_Up, fm_place),
  FM_BTN(fm_click, 0, FmI_Down, fm_place),
  FM_BTN(fm_click, 0, FmI_Play, fm_place),
  FM_BTN(fm_click, 0, FmI_New, fm_place),
  FM_BTN(fm_click, 0, FmI_Rename, fm_place),
  FM_BTN(fm_click, 0, FmI_Delete, fm_place),
  FM_BTN(fm_click, 0, FmI_Back, fm_place),
  FM_BTN(fm_click, 0, FmI_DelYes, fm_place),
  FM_BTN(fm_click, 0, FmI_DelNo, fm_place),
  { LbBtnT_EditBox, -3, 0, 0, fm_input_done, NULL, frontend_over_button, FmI_RenName, 999, 100, 999, 100, 300, 28, fm_draw, 0, GUIStr_Empty, 0, {.str = fm_rename}, sizeof(fm_rename) - 1, fm_place },
  FM_BTN(fm_click, 0, FmI_RenOk, fm_place),
  FM_BTN(fm_click, 0, FmI_RenNo, fm_place),
  FM_END,
};

/* (an input's Enter may be empty: id_num -3, get_button_area_input) */
static struct GuiButtonInit fm_create_buttons[] = {
  { LbBtnT_EditBox, -3, 0, 0, fm_input_done, NULL, frontend_over_button, FmI_Name, 999, 100, 999, 100, 300, 28, fm_draw, 0, GUIStr_Empty, 0, {.str = fm_name}, sizeof(fm_name) - 1, fm_place },
  { LbBtnT_EditBox, -3, 0, 0, fm_input_done, NULL, frontend_over_button, FmI_Seed, 999, 140, 999, 140, 300, 28, fm_draw, 0, GUIStr_Empty, 0, {.str = fm_seed}, sizeof(fm_seed) - 1, fm_place },
  FM_BTN(fm_click, 0, FmI_Rules, fm_place),
  FM_BTN(fm_click, 0, FmI_Create, fm_place),
  FM_BTN(fm_click, 0, FmI_Cancel, fm_place),
  FM_BTN(fm_click, 0, FmI_Faction, fm_place),
  FM_BTN(fm_click, 0, FmI_Keeper, fm_place),
  FM_BTN(fm_click, 0, FmI_Undead, fm_place),
  FM_BTN(fm_click, 0, FmI_Type, fm_place),
  FM_BTN(fm_click, 0, FmI_Customize, fm_place),
  FM_BTN(fm_click, 0, FmI_DmRole, fm_place),
  FM_BTN(fm_click, 0, FmI_DmSize, fm_place),
  FM_BTN(fm_click, 0, FmI_DmRoll, fm_place),
  FM_BTN(fm_click, 0, FmI_DmBack, fm_place),
  FM_BTN(fm_click, 0, FmI_Profile, fm_place),
  FM_BTN(fm_click, 0, FmI_DmStart, fm_place),
#define DM_CONTROL(id) FM_BTN(fm_click, 0, id, fm_place)
  DM_CONTROL(FmI_DmOptions), DM_CONTROL(FmI_DmApply), DM_CONTROL(FmI_DmCancel),
  DM_CONTROL(FmI_DmAll), DM_CONTROL(FmI_DmNone), DM_CONTROL(FmI_DmReset),
  DM_CONTROL(FmI_DmRuleset), DM_CONTROL(FmI_DmReveal),
  DM_CONTROL(FmI_DmTab + 0), DM_CONTROL(FmI_DmTab + 1), DM_CONTROL(FmI_DmTab + 2),
  DM_CONTROL(FmI_DmTab + 3), DM_CONTROL(FmI_DmTab + 4), DM_CONTROL(FmI_DmTab + 5),
  DM_CONTROL(FmI_DmTab + 6),
  DM_CONTROL(FmI_DmRow + 0), DM_CONTROL(FmI_DmRow + 1), DM_CONTROL(FmI_DmRow + 2),
  DM_CONTROL(FmI_DmRow + 3), DM_CONTROL(FmI_DmRow + 4), DM_CONTROL(FmI_DmRow + 5),
  DM_CONTROL(FmI_DmRow + 6), DM_CONTROL(FmI_DmRow + 7), DM_CONTROL(FmI_DmRow + 8),
  DM_CONTROL(FmI_DmRow + 9), DM_CONTROL(FmI_DmRow + 10), DM_CONTROL(FmI_DmRow + 11),
  DM_CONTROL(FmI_DmRow + 12), DM_CONTROL(FmI_DmRow + 13),
#define DM_FOUR(id) DM_CONTROL(id), DM_CONTROL((id)+1), DM_CONTROL((id)+2), DM_CONTROL((id)+3)
#define DM_ROW(n) DM_FOUR(FmI_Slot+4*(n)), DM_CONTROL(FmI_Pin+(n)), DM_CONTROL(FmI_Choice+(n))
  DM_ROW(0), DM_ROW(1), DM_ROW(2), DM_ROW(3), DM_ROW(4), DM_ROW(5), DM_ROW(6),
  DM_ROW(7), DM_ROW(8), DM_ROW(9), DM_ROW(10), DM_ROW(11), DM_ROW(12), DM_ROW(13), DM_ROW(14), DM_ROW(15),
  DM_CONTROL(FmI_Choice+DmMaxRealms), DM_CONTROL(FmI_DmBulk), DM_CONTROL(FmI_General), DM_CONTROL(FmI_TeamChat), DM_CONTROL(FmI_Send),
  DM_CONTROL(FmI_Ready), DM_CONTROL(FmI_MapType), DM_CONTROL(FmI_SelectMap), DM_CONTROL(FmI_Biome),
#define DM_ENTRY(id, field) { LbBtnT_EditBox, -3, 0, 0, fm_input_done, NULL, frontend_over_button, id, 999, 100, 999, 100, 300, 28, fm_draw, 0, GUIStr_Empty, 0, {.str = field}, sizeof(field), fm_place }
  DM_ENTRY(FmI_Chat,dm.line), DM_ENTRY(FmI_DmSeed,dm.seed), DM_CONTROL(FmI_DmGenerate),
#undef DM_ENTRY
#undef DM_ROW
#undef DM_FOUR
#undef DM_CONTROL
  FM_END,
};

static struct GuiButtonInit fm_multi_buttons[] = {
  FM_BTN(fm_click, 0, FmI_Online, fm_place),
  FM_BTN(fm_click, 0, FmI_Deathmatch, fm_place),
  FM_BTN(fm_click, 0, FmI_WorldList, fm_place),
  FM_BTN(fm_click, 0, FmI_MpBack, fm_place),
  FM_END,
};

/* The classic look's Multiplayer (2026-12-16): the modern page's World List and Back as the frontend's own plaques, under
   its title plaque, where the game's Multiplayer menu had its title and its Return to Main Menu. */
static void fmc_draw_title(struct GuiButton *gbtn)
{
    frontend_draw_button(gbtn, 1, world_text("Multiplayer"), Lb_TEXT_HALIGN_CENTER);
}

static void fmc_draw_online(struct GuiButton *gbtn)
{
    frontend_draw_button(gbtn, 1, world_text("My Stats"), Lb_TEXT_HALIGN_CENTER);
}

static void fmc_draw_worldlist(struct GuiButton *gbtn)
{
    frontend_draw_button(gbtn, 1, world_text("World List"), Lb_TEXT_HALIGN_CENTER);
}

static void fmc_draw_deathmatch(struct GuiButton *gbtn)
{
    frontend_draw_button(gbtn, 1, world_text("Deathmatch"), Lb_TEXT_HALIGN_CENTER);
}

static void fmc_draw_back(struct GuiButton *gbtn)
{
    frontend_draw_button(gbtn, 1, world_text("Return to Main Menu"), Lb_TEXT_HALIGN_CENTER);
}

static struct GuiButtonInit fm_multi_classic_buttons[] = {
  { LbBtnT_NormalBtn, BID_MENU_TITLE, 0, 0, NULL, NULL, NULL, 0, 999, 30, 999, 30, 371, 46, fmc_draw_title, 0, GUIStr_Empty, 0, {10}, 0, NULL },
  { LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, fm_click, NULL, frontend_over_button, 0, 999, 96, 999, 96, 371, 46, fmc_draw_online, 0, GUIStr_Empty, 0, {FmI_Online}, 0, NULL },
  { LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, frontend_change_state, NULL, frontend_over_button, FeSt_WORLD_LIST, 999, 188, 999, 188, 371, 46, fmc_draw_worldlist, 0, GUIStr_Empty, 0, {4}, 0, NULL },
  { LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, fm_click, NULL, frontend_over_button, 0, 999, 252, 999, 252, 371, 46, fmc_draw_deathmatch, 0, GUIStr_Empty, 0, {FmI_Deathmatch}, 0, NULL },
  { LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, frontend_change_state, NULL, frontend_over_button, FeSt_MAIN_MENU, 999, 404, 999, 404, 371, 46, fmc_draw_back, 0, GUIStr_Empty, 0, {6}, 0, NULL },
  FM_END,
};

struct GuiMenu front_sp_worlds_menu =
 { GMnu_FESP_WORLDS, 0, 1, fm_worlds_buttons, POS_SCRCTR, POS_SCRCTR, 640, 480, NULL, 0, NULL, NULL, 0, 0, 0,};
struct GuiMenu front_sp_create_menu =
 { GMnu_FESP_CREATE, 0, 1, fm_create_buttons, POS_SCRCTR, POS_SCRCTR, 640, 480, NULL, 0, NULL, NULL, 0, 0, 0,};
struct GuiMenu front_mp_menu =
 { GMnu_FEMP_MENU, 0, 1, fm_multi_buttons, POS_SCRCTR, POS_SCRCTR, 640, 480, NULL, 0, NULL, NULL, 0, 0, 0,};

/** Multiplayer's buttons for the look: the modern page's, or the classic plaques. */
static void fm_multi_pick(void)
{
    front_mp_menu.buttons = front_main_modern() ? fm_multi_buttons : fm_multi_classic_buttons;
}

/******************************************************************************/
#ifdef __cplusplus
}
#endif
