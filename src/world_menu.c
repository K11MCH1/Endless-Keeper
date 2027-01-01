/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_menu.c
 *     Endless Mode: the main-menu button, its menu (Continue, New Run, Load Game, Return to Main Menu), the
 *     list of endless saves, and autosaving endless runs.
 * @par Purpose:
 *     Endless Mode plays the hidden map pack levels/endless.cfg, whose one level is a stub that the engine
 *     replaces with a generated world (ENDLESS_WORLD script command, world_stream.c). New Run gives that level
 *     a fresh random seed. A save made while that map pack is loaded is an endless save: those are the ones
 *     Continue (the newest) and Load Game (all of them) offer. Each run has one autosave slot, named
 *     "Endless <seed> d<day> (auto)", written at every dawn and when the player quits to the menu. A second world
 *     of a seed (Create World, 2026-12-09) has its own key "<seed>#<c>" and autosave "World <seed>#<c> d<day> (auto)".
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_text.h"
#include "ui_front.h"
#include "kfx/renderer/RendererManager.h"
#include "world_menu.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#endif

#include "globals.h"
#include "bflib_basics.h"
#include "bflib_datetm.h"
#include "bflib_guibtns.h"
#include "bflib_keybrd.h"
#include "bflib_sprite.h"
#include "bflib_sprfnt.h"
#include "config.h"
#include "config_campaigns.h"
#include "config_strings.h"
#include "frontend.h"
#include "front_input.h"
#include "game_legacy.h"
#include "gui_draw.h"
#include "gui_frontbtns.h"
#include "gui_frontmenu.h"
#include "kjm_input.h"
#include "player_data.h"
#include "replay.h"
#include "world_daynight.h"
#include "world_stream.h"
#include "world_deathmatch.h"
#include "world_pages.h"
#include "kfx/save/SaveManager.h"
#include "net_game.h"
#include "keeperfx.hpp"
#include "front_network.h"
#include "frontmenu_net.h"
#include "world_net.h"
#include "net_lobby.h"
#include "scrcapt.h"
#include "vidfade.h"
#include "bflib_video.h"
#include "custom_sprites.h"
#include "bflib_vidraw.h"
#include "sprites.h"
#include "bflib_inputctrl.h"
#include "config_settings.h"
#include "server_admin.h"
#include "net_state.h"
#include "packets.h"
#include "observer.h"
#include "gui_parchment.h"
#include "frontmenu_ingame_tabs.h"
#include "local_camera.h"
#include "world_attract.h"
#include "chat_box.h"
#include "net_matchmaking.h"
#include "bflib_mouse.h"
#include "builtin_server.h"
#include "world_rules.h"
#include "world_ruletest.h"
#include "front_main.h"
#include "front_classic.h"
#include "world_loading.h"
#include "world_game_rules.h"
#include "world_online.h"
#include "world_pentagram_screen.h"
#include "world_social_screen.h"
#include "world_keeper_panel.h"
#include "world_inventory.h"
#include "world_hellhound.h"
#include "gui_topmsg.h"
#include "dm_lobby.h"
#include "dm_report.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif
/******************************************************************************/
#define WM_SAVE_FNAME "fx1g%04d.sav"
#define WM_ROWS 6
#define WM_ROW_CONTENT 45

/** All Endless slots, independent of the visible page. Cache timestamps with this catalogue snapshot. */
static int wm_saves[SAVE_SLOTS_LIMIT];
static time_t wm_saved_at[SAVE_SLOTS_LIMIT];
static Uint64 wm_listed_at;
static TbBool wm_listed;
static int wm_saves_count;
static int wm_scroll;

static TbBool wm_is_endless_fname(const char *fname)
{
    if (fname == NULL)
        return false;
    const char *base = fname;
    for (const char *p = fname; *p != '\0'; p++)
    {
        if ((*p == '/') || (*p == '\\'))
            base = p + 1;
    }
    return (strcasecmp(base, ENDLESS_MAPPACK_FNAME) == 0);
}

TbBool world_menu_endless_campaign_loaded(void)
{
    return wm_is_endless_fname(campaign.fname);
}

static time_t wm_slot_mtime(int slot)
{
    struct stat st;
    const char *fname = prepare_file_fmtpath(FGrp_Save, WM_SAVE_FNAME, slot);
    if ((fname == NULL) || (stat(fname, &st) != 0))
        return 0;
    return st.st_mtime;
}

static int wm_newest_first(const void *left, const void *right)
{
    const int a = *(const int *)left, b = *(const int *)right;
    if (wm_saved_at[a] != wm_saved_at[b])
        return (wm_saved_at[a] > wm_saved_at[b]) ? -1 : 1;
    return a - b; /* Keep the old ascending slot order on equal times. */
}

/** Re-reads the save catalogue and lists the endless saves, newest file first. */
static void wm_list_saves(void)
{
    wm_saves_count = 0;
    SaveManager_LoadCatalogue();
    const int slots = SaveManager_SlotCount();
    for (int slot = 0; slot < slots; slot++)
    {
        const struct CatalogueEntry *centry = SaveManager_Entry(slot);
        if ((centry == NULL) || ((centry->flags & CEF_InUse) == 0) || !wm_is_endless_fname(centry->campaign_fname))
            continue;
        wm_saved_at[slot] = wm_slot_mtime(slot);
        wm_saves[wm_saves_count++] = slot;
    }
    qsort(wm_saves, wm_saves_count, sizeof(wm_saves[0]), wm_newest_first);
    wm_listed_at = SDL_GetTicks();
    wm_listed = true;
    if (wm_scroll > wm_saves_count - WM_ROWS)
        wm_scroll = wm_saves_count - WM_ROWS;
    if (wm_scroll < 0)
        wm_scroll = 0;
}

/** A dedicated server's autosave ("Server <seed> dN (auto)"): the player's Continue leaves it alone. */
static TbBool wm_is_server_save(const struct CatalogueEntry *centry)
{
    return (centry != NULL) && (strncmp(centry->textname, "Server ", 7) == 0);
}

/** The newest endless save that isn't known to be unloadable, or -1. The player's Continue skips a dedicated
 *  server's autosaves (they share the save folder: Continue opened the server's world as its first joiner, and the
 *  single-player copy overwrote the server's slot; audit 2026-11-09); a server's own takes its newest one first. */
static int wm_continue_slot_for(TbBool server)
{
    for (int pass = 0; pass < 2; pass++)
    {
        for (int i = 0; i < wm_saves_count; i++)
        {
            const struct CatalogueEntry *centry = SaveManager_Entry(wm_saves[i]);
            if ((centry == NULL) || ((centry->flags & CEF_Unloadable) != 0))
                continue;
            if (!server && wm_is_server_save(centry))
                continue;
            if (server && (pass == 0) && !wm_is_server_save(centry))
                continue;
            return wm_saves[i];
        }
        if (!server)
            break;
    }
    return -1;
}

static int wm_continue_slot(void)
{
    return wm_continue_slot_for(false);
}

/** Starts loading a save from the frontend, the way the stock Load Game menu does. */
static void wm_load_slot(int slot)
{
    enum SaveCheckResult chk = SaveManager_Check(slot, NULL, 0);
    if (chk == SvChk_Loadable)
    {
        world_set_next_seed(NULL);
        if (builtin_server_wanted())
        {
            /* single player's built-in server (Option B): it loads the save; the Endless menu waits for it */
            SYNCLOG("Endless Mode: loading save slot %d in the built-in server", slot);
            /* (2026-12-09: the world's loading screen at once, with its bar, until the world is shown: world_loading.c) */
            world_loading_start(false);
            world_loading_frame();
            if (builtin_server_start(NULL, slot))
            {
                /* (the new main menu waits on its own page: front_main.c) */
                if (!front_main_modern() && (frontend_menu_state != FeSt_SP_WORLDS))
                    frontend_set_state(FeSt_ENDLESS_MENU);
            }
            else
            {
                world_loading_stop("the built-in server could not start");
                create_frontend_error_box(world_text("The world could not start: see keeperfx.log"));
            }
            return;
        }
        SYNCLOG("Endless Mode: loading save slot %d", slot);
        frontend_start_load_game(slot);
    } else
    if (chk == SvChk_Missing)
    {
        SaveManager_DisableSlot(slot);
        wm_list_saves();
    } else
    {
        set_flag(SaveManager_Entry(slot)->flags, CEF_Unloadable);
        create_frontend_error_box(get_string(SaveManager_CheckMessage(chk)));
    }
}

TbBool world_menu_load_endless_save(int slot)
{
    const struct CatalogueEntry *centry = SaveManager_Entry(slot);
    if ((centry == NULL) || ((centry->flags & CEF_InUse) == 0) || !wm_is_endless_fname(centry->campaign_fname)
     || !builtin_server_wanted())
        return false;
    wm_load_slot(slot);
    return true;
}

static void wm_continue(struct GuiButton *gbtn);
static void wm_new_run(struct GuiButton *gbtn);
static TbBool wm_new_key(char *key, size_t len, const char *seed);
static TbBool wm_hosting = false; /* wm_new_run for Host: the game hosts the world itself (no built-in server) */
static TbBool wm_run_started = false; /* the last New Run got as far as starting the level */
static char wm_seed_given[16] = ""; /* the next New Run's seed (the main menu's Create World), else a fresh one */
static void wl_join_server(int i);
static void wl_join(const char *address);
static TbBool wl_join_plain;
static uint64_t wl_follow_key;
static const char *wl_player_name(void);
static void wl_test_scroll(int delta);
static TbBool wl_test_offline = false;
static void wl_set_name(const char *name);
static void wl_server_apply(void);
static void wm_host(struct GuiButton *gbtn);
static void wm_join(struct GuiButton *gbtn);
static void wp_answer(TbBool accept);
static char wl_server[WNET_URL_MAX] = "";  /* the Server box: the hub's address as shown (host, host:port or a URL) */
/* the Direct IP box (2026-12-07): an address to join (Connect) or to keep in the list (Add World); kept while the game
   runs, as Minecraft's Direct Connect keeps the last one */
static char wl_direct[80] = "";
static void wl_choose_row(int i);
static void wl_connect_click(struct GuiButton *gbtn);
static void wl_add_click(struct GuiButton *gbtn);
static void wl_delete_click(struct GuiButton *gbtn);
static void wl_refresh_click(struct GuiButton *gbtn);
static void wl_join_click(struct GuiButton *gbtn);
static char wp_text[WNET_NAME_MAX + 128] = ""; /* the invite box's question */
/* the password box (wpw_open) */
static char wpw_text[192] = "";
static char wpw_password[WORLD_ONLINE_PASSWORD_MAX + 1] = "";
static char wpw_addr[80] = "";
static uint64_t wpw_party = 0;
static TbBool wpw_retry = false;     /* the next wl_join is the box's Join: its password goes along */
static TbBool wpw_join_due = false;  /* Join (or Enter) clicked: joined at the box's next frame */
static TbBool wpw_focus_due = false; /* the box opened: its line takes the typing (a phone's keyboard comes up) */
static TbBool wl_in_join = false;

/** The player chose Host Network Game: the lobby's Start begins the endless world. */
TbBool world_menu_mp_host = false;

/** Test hook: KFX_WORLD_MENU="E,N" presses the Endless Mode buttons by themselves, one step every 2.5 s
 *  while one of the menus (main, Endless Mode, endless saves, World List) is up: E Endless Mode, M main menu,
 *  L Load Game, N New Run, C Continue, R<n> the n-th row of the save list (0 = newest), H Host (a new run
 *  open to the network), J Join (the World List), W the World List, P<n> a screenshot of the frame, G<n> join the n-th
 *  world of the list, A join 127.0.0.1:5556, X<port> join 127.0.0.1:<port> (a failed join), D<n>/U<n> scroll the list,
 *  K<n> the name becomes Tester<n>, s<n> any frontend screen by its state number, o<n> the mouse over the n-th
 *  clickable button, Y accept a party invite, Z refuse it, h<port> the Server box becomes 127.0.0.1:<port> (h0: empty,
 *  the default hub); the World List's Direct IP row (2026-12-07): i<port> the box becomes 127.0.0.1:<port> (i0:
 *  KFX_WORLD_BOXTEXT as typed), n Connect, a Add World, r<n> choose the n-th row (as a first click), j Join (the chosen
 *  row), e Delete (the chosen row); anything else waits. The steps carry on after a game, so one string can drive a
 *  whole session. */
void world_menu_test_tick(void)
{
    static int interval = 2500;
    static const char *steps = NULL;
    static TbBool read = false;
    static TbClockMSec next = 0;
    if (!read)
    {
        steps = getenv("KFX_WORLD_MENU");
        read = true;
    }
    if ((steps == NULL) || (*steps == '\0'))
        return;
    /* A guest's launch comes from the host, not a local button. A scripted
     * rematch can wait for both sides to finish independently. */
    if (*steps == '@' && (!dm_report.finished || dm_room.active || dm_room.roster.starting)) return;
    TbClockMSec now = LbTimerClock();
    if (next == 0)
        next = now + 2500;
    if (now < next)
        return;
    next = now + interval;
    /* (2026-12-13: a world load that the steps did not start - the player clicked Continue in a play session before
       the steps' own click - ends the steps: a second Continue while the first world loaded left the game waiting for
       good. One the steps started is waited out, so steps after it still run.) */
    static TbBool steps_load = false;
    if (world_loading_on())
    {
        if (!steps_load)
        {
            SYNCLOG("Endless Mode test: a world is loading that the steps did not start: the steps left (%s) are dropped",
                steps);
            steps = "";
        }
        return;
    }
    steps_load = false;
    char cmd = *steps;
    int arg = atoi(steps + 1);
    const char *comma = strchr(steps, ',');
    steps = (comma != NULL) ? comma + 1 : "";
    SYNCLOG("Endless Mode test: step %c%d", cmd, arg);
    switch (cmd)
    {
    case '@': break; /* lobby restored */
    case 'E': frontend_set_state(FeSt_ENDLESS_MENU); break;
    case 'M': frontend_set_state(FeSt_MAIN_MENU); break;
    case 'L': frontend_set_state(FeSt_ENDLESS_LOAD); break;
    case 'N': wm_new_run(NULL); break;
    case 'H': wm_host(NULL); break;
    case 'J': wm_join(NULL); break;
    case 't': /* menu screenshot sweeps */
        interval = max(100, min(arg, 10000));
        next = now + interval;
        break;
    case 'F': /* the populated World List without a hub connection or discovery pings */
        frontend_set_state(FeSt_WORLD_LIST);
        wl_test_offline = true;
        wnet_menu_test_feed();
        break;
    case 'W': frontend_set_state(FeSt_WORLD_LIST); break;
    case 'o':
    {
        /* the mouse over the arg-th clickable button on the screen (no click): the Molten screens' hover test */
        int k = 0;
        for (int i = 0; i < ACTIVE_BUTTONS_COUNT; i++)
        {
            const struct GuiButton *b = &active_buttons[i];
            if (((b->flags & LbBtnF_Active) == 0) || (b->click_event == NULL) || ((b->flags & LbBtnF_Visible) == 0))
                continue;
            if (k++ == arg)
            {
                LbMouseSetPositionInitial((b->scr_pos_x + b->width / 2) / max((int)pixel_size, 1), (b->scr_pos_y + b->height / 2) / max((int)pixel_size, 1));
                SYNCLOG("Endless Mode test: the mouse over button %d at (%d,%d)", arg, b->scr_pos_x + b->width / 2, b->scr_pos_y + b->height / 2);
                break;
            }
        }
        break;
    }
    case 's': frontend_set_state(arg); break; /* (any frontend screen by its number: the Molten screens' tests) */
    case 'P':
    {
        /* the frame as drawn (no desktop capture) */
        char fname[64];
        snprintf(fname, sizeof(fname), "scrshots/menu_%d_%d.png", arg, (int)LbTimerClock() % 100000);
        take_screenshot(fname);
        break;
    }
    case 'G': wl_join_server(arg); break;
    case 'A': wl_join("127.0.0.1:5556"); break;
    case 'X':
    {
        /* a join that fails (nothing listens on that port): its box must come up over the list */
        /* (KFX_WORLD_MENU_HOST=<address>: that machine instead, e.g. a phone joining a test server on a PC) */
        const char *host = getenv("KFX_WORLD_MENU_HOST");
        char addr[80];
        snprintf(addr, sizeof(addr), "%s:%d", ((host != NULL) && (*host != '\0')) ? host : "127.0.0.1", (arg > 0) ? arg : 5599);
        wl_join(addr);
        break;
    }
    case 'D': wl_test_scroll(max(arg, 1)); break;
    case 'f': wnet_menu_test_feed(); break; /* (the World List with test content: worlds) */
    case 'U': wl_test_scroll(-max(arg, 1)); break;
    case 'K':
    {
        char name[24];
        snprintf(name, sizeof(name), "Tester%d", arg);
        wl_set_name(name);
        break;
    }
    case 'Y': wp_answer(true); break;
    case 'T':
    {
        /* the password box: the n-th of KFX_WORLD_MENU_PASSWORD's "a|b|..." typed (default "test"), then Join */
        static int nth = 0;
        const char *pw = getenv("KFX_WORLD_MENU_PASSWORD");
        char one[WORLD_ONLINE_PASSWORD_MAX + 1] = "test";
        for (int k = 0; (pw != NULL) && (*pw != '\0'); k++)
        {
            const char *bar = strchr(pw, '|');
            const size_t n = (bar != NULL) ? (size_t)(bar - pw) : strlen(pw);
            snprintf(one, sizeof(one), "%.*s", (int)min(n, sizeof(one) - 1), pw);
            if ((k >= nth) || (bar == NULL))
                break;
            pw = bar + 1;
        }
        nth++;
        snprintf(wpw_password, sizeof(wpw_password), "%s", one);
        if (input_button != NULL)
        {
            input_button = NULL;
            LbStopTextInput();
        }
        SYNCLOG("Endless Mode test: the password box %s", (menu_id_to_number(GMnu_FEPASSWORD) >= 0) ? "is open: Join" : "is not open");
        if (menu_id_to_number(GMnu_FEPASSWORD) >= 0)
            wpw_join_due = true;
        break;
    }
    case 'Z': wp_answer(false); break;
    case 'i':
    {
        /* the Direct IP box: 127.0.0.1:<port>, or (i0) KFX_WORLD_BOXTEXT as typed */
        const char *t = getenv("KFX_WORLD_BOXTEXT");
        if (arg > 0)
            snprintf(wl_direct, sizeof(wl_direct), "127.0.0.1:%d", arg);
        else
            snprintf(wl_direct, sizeof(wl_direct), "%s", (t != NULL) ? t : "");
        break;
    }
    case 'n': wl_connect_click(NULL); break;
    case 'a': wl_add_click(NULL); break;
    case 'r': wl_choose_row(arg); break;
    case 'j': wl_join_click(NULL); break;
    case 'e': wl_delete_click(NULL); break;
    case 'V': wl_refresh_click(NULL); break;
    case 'h':
        if (arg > 0)
            snprintf(wl_server, sizeof(wl_server), "127.0.0.1:%d", arg);
        else
            wl_server[0] = '\0';
        wl_server_apply();
        break;
    case 'w':
    {
        /* the Server box typed with KFX_WORLD_BOXTEXT (any text: a host, a URL) */
        const char *t = getenv("KFX_WORLD_BOXTEXT");
        snprintf(wl_server, sizeof(wl_server), "%s", (t != NULL) ? t : "");
        wl_server_apply();
        break;
    }
    case 'O':
        /* the network service screen: online service and a new session, as -server does */
        matchmaking_endless_session = true;
        if (setup_network_service(FrontendNetSvc_Online))
        {
            frontnet_service_setup();
            frontnet_session_setup();
            frontnet_session_create(NULL);
            frontend_set_state(FeSt_NET_START);
        }
        break;
    case 'S': set_packet_start(NULL); break;
    case 'C': world_menu_main_continue(NULL); break; /* (the list read first, as the main menu's Continue does: the new
        look's main menu never lists the saves, and C did nothing there; 2026-12-09) */
    case 'R':
        if ((arg >= 0) && (arg < wm_saves_count))
            wm_load_slot(wm_saves[arg]);
        break;
    default:
        front_main_test_step(cmd, arg); /* (the main menu's pages: k<n> clicks a button, y<n> fills Create World, c its
                                           Create, m<n> Rename World's box, q<n> presses key n, p Play Selected World) */
        break;
    }
    steps_load = world_loading_on(); /* (a world load this step started) */
}

/******************************************************************************/
/* Drawing: the stock large button, with a literal caption */

static void wm_draw_caption(struct GuiButton *gbtn, const char *text)
{
    frontend_draw_button(gbtn, 1, text, Lb_TEXT_HALIGN_CENTER);
}

void world_menu_draw_endless_button(struct GuiButton *gbtn)
{
    wm_draw_caption(gbtn, world_text("Endless Mode"));
}

void world_menu_endless_maintain(struct GuiButton *gbtn)
{
    world_menu_test_tick();
}

static void wm_title_maintain(struct GuiButton *gbtn)
{
    world_menu_test_tick();
    builtin_server_frontend_tick(); /* single player's built-in server starting (Option B) */
}

static void wm_draw_title(struct GuiButton *gbtn)
{
    wm_draw_caption(gbtn, builtin_server_starting() ? world_text("Starting the world...") : world_text("Endless Mode"));
}

void world_menu_dm_join(const char *address, uint64_t ticket)
{
    wl_join_plain = false;
    net_party_key = ticket;
    wl_join(address);
    net_party_key = 0;
    wl_join_plain = true;
    if (!world_loading_on()) dm_leave(); /* Failed before reaching the game loop. */
}

/** Single player's built-in server is ready (Option B): this game joins it like any world. */
void world_menu_builtin_join(unsigned short port)
{
    char addr[32];
    snprintf(addr, sizeof(addr), "127.0.0.1:%u", (unsigned)port);
    world_loading_step(0.55f, 0.60f, WlW_Join);
    world_loading_frame(); /* (the join waits for the server's answer: its line shows first) */
    wl_join_plain = true;
    wl_join(addr);
}

/** Single player's built-in server failed to start (Option B): why, on the Endless menu. */
void world_menu_builtin_failed(const char *why)
{
    world_loading_stop(why);
    create_frontend_error_box(why);
}

static void wm_draw_load_title(struct GuiButton *gbtn)
{
    wm_draw_caption(gbtn, world_text("Endless Saves"));
}

static void wm_draw_continue(struct GuiButton *gbtn)
{
    wm_draw_caption(gbtn, world_text("Continue"));
}

static void wm_draw_new_run(struct GuiButton *gbtn)
{
    wm_draw_caption(gbtn, world_text("New Run"));
}

static void wm_draw_load_game(struct GuiButton *gbtn)
{
    wm_draw_caption(gbtn, world_text("Load Game"));
}

static void wm_draw_host(struct GuiButton *gbtn)
{
    wm_draw_caption(gbtn, world_text("Host Network Game"));
}

static void wm_draw_join(struct GuiButton *gbtn)
{
    wm_draw_caption(gbtn, world_text("Join Network Game"));
}

static void wm_draw_return(struct GuiButton *gbtn)
{
    wm_draw_caption(gbtn, world_text("Return to Main Menu"));
}

static void wm_draw_back(struct GuiButton *gbtn)
{
    wm_draw_caption(gbtn, world_text("Back"));
}

/******************************************************************************/
/* The Endless Mode menu */

static void wm_continue_maintain(struct GuiButton *gbtn)
{
    if (wm_continue_slot() >= 0)
        gbtn->flags |= LbBtnF_Enabled;
    else
        gbtn->flags &= ~LbBtnF_Enabled;
}

static void wm_remember_slot(int slot);

static void wm_continue(struct GuiButton *gbtn)
{
    int slot = wm_continue_slot();
    if (slot >= 0) {
        wm_remember_slot(slot);
        wm_load_slot(slot);
    }
}

static void wm_load_game_maintain(struct GuiButton *gbtn)
{
    if (wm_saves_count > 0)
        gbtn->flags |= LbBtnF_Enabled;
    else
        gbtn->flags &= ~LbBtnF_Enabled;
}

/** A seed nobody has played: wall clock and timer mixed, 1..99999999 (so it fits the autosave name). */
static void wm_fresh_seed(char *seed, size_t len)
{
    {
        /* test switch KFX_WORLD_SEED=<n>: a new run's world has that seed (to compare two runs or two builds) */
        const char *test_seed = getenv("KFX_WORLD_SEED");
        if ((test_seed != NULL) && (atol(test_seed) > 0))
        {
            snprintf(seed, len, "%lu", (unsigned long)atol(test_seed) % 99999999UL);
            return;
        }
    }
    uint64_t x = ((uint64_t)time(NULL) << 20) ^ (uint64_t)LbTimerClock() ^ ((uint64_t)rand() << 40);
    x ^= x >> 33;
    x *= 0xff51afd7ed558ccdULL;
    x ^= x >> 33;
    snprintf(seed, len, "%lu", (unsigned long)(x % 99999999ULL) + 1);
}

void world_menu_fresh_seed(char *seed, size_t len)
{
    wm_fresh_seed(seed, len);
}

/** Both Continue controls may be queried in the same frame, including tick zero. */
static void wm_refresh_saves(void)
{
    if (!wm_listed || (SDL_GetTicks() - wm_listed_at >= 2000))
        wm_list_saves();
}

/* The main menu's Continue (Endless Keeper, 2026-11-10): the newest Endless Mode save. */
void world_menu_main_continue_maintain(struct GuiButton *gbtn)
{
    builtin_server_frontend_tick(); /* (a built-in server that ended: its save is listed now; Option B) */
    wm_refresh_saves();
    wm_continue_maintain(gbtn);
}

TbBool world_menu_is_endless_save(const struct CatalogueEntry *centry)
{
    return (centry != NULL) && wm_is_endless_fname(centry->campaign_fname);
}

TbBool world_menu_can_continue(void)
{
    wm_refresh_saves();
    return (wm_continue_slot() >= 0);
}

void world_menu_main_continue(struct GuiButton *gbtn)
{
    wm_list_saves();
    wm_continue(gbtn);
}

int world_menu_newest_endless_slot(void)
{
    wm_list_saves();
    return wm_continue_slot_for(true); /* -loadslot continue: a dedicated server's own world */
}

static void wm_host(struct GuiButton *gbtn)
{
    /* a new run that opens to the network at once: others join it from the world list (no lobby) */
    SYNCLOG("Endless Mode: hosting a network run");
    wm_hosting = true; /* (this game hosts it itself: no built-in server) */
    wm_new_run(NULL);
    wm_hosting = false;
    world_menu_open_on_start = wm_run_started; /* a run that never started doesn't open the next one (audit) */
}

static void wm_join(struct GuiButton *gbtn)
{
    world_menu_mp_host = false;
    SYNCLOG("Endless Mode: joining a network run");
    frontend_set_state(FeSt_WORLD_LIST);
}

TbBool world_menu_lobby_start(void)
{
    if (!world_menu_mp_host)
        return false;
    world_menu_mp_host = false;
    /* as the command-line autostart: the start chat, which the host sends and every client follows */
    snprintf(local_state.mp_message_text, PLAYER_MP_MESSAGE_LEN, "levels/endless:1");
    lbInkey = KC_RETURN;
    SYNCLOG("Endless Mode: the lobby starts the endless world");
    return true;
}

static void wm_new_run(struct GuiButton *gbtn)
{
    wm_run_started = false;
    /* (change_campaign falls back to the original campaign when levels/endless.cfg is missing or has no level, and
       still says it loaded: an Android install without Endless Keeper's files said "the map pack has no level") */
    if (!change_campaign(CampgnT_Mappack, ENDLESS_MAPPACK_FNAME) || !world_menu_endless_campaign_loaded())
    {
        ERRORLOG("Endless Mode: can't load the map pack levels/%s", ENDLESS_MAPPACK_FNAME);
        char err[256];
        snprintf(err, sizeof(err), world_text("Endless Mode needs levels/%s and levels/endless: update the game"), ENDLESS_MAPPACK_FNAME);
        create_frontend_error_box(err);
        return;
    }
    if ((campaign.freeplay_levels_count < 1) || (campaign.freeplay_levels[0] <= 0))
    {
        ERRORLOG("Endless Mode: the map pack has no level");
        create_frontend_error_box(world_text("Endless Mode: the map pack has no level"));
        return;
    }
    char seed[16];
    if (wm_seed_given[0] != '\0')
        snprintf(seed, sizeof(seed), "%s", wm_seed_given); /* (Create World's) */
    else
    {
        if (!wm_new_key(seed, sizeof(seed), NULL))
            return;
        world_game_rules_draft_reset(); /* (Game Rules are Create World's: any other new run has Endless Keeper's) */
    }
    world_set_next_seed(seed);
    world_menu_mp_host = false;
    if (!dm_room.active && builtin_server_wanted() && !wm_hosting)
    {
        /* single player's built-in server (Option B): it makes the world; the Endless menu waits for it */
        world_set_next_seed(NULL);
        SYNCLOG("Endless Mode: new run, seed %s, in the built-in server", seed);
        wm_run_started = true;
        /* (2026-12-09, the user: "After clicking "Create World" just transition to a loading screen with the red disc
           right away": it is up from this frame until the world is shown, with its bar: world_loading.c) */
        world_loading_start(true);
        world_loading_frame();
        if (!builtin_server_start(seed, -1))
        {
            world_loading_stop("the built-in server could not start");
            create_frontend_error_box(world_text("The world could not start: see keeperfx.log"));
        }
        return;
    }
    SYNCLOG("Endless Mode: new run, seed %s", seed);
    world_game_rules_set_next(world_game_rules_draft()); /* (the world made in this game: Create World's Game Rules) */
    game.selected_level_number = campaign.freeplay_levels[0];
    wm_run_started = true;
    frontend_set_state(FeSt_START_KPRLEVEL);
}

static struct GuiButtonInit wm_menu_buttons[] = {
  { LbBtnT_NormalBtn, BID_MENU_TITLE, 0, 0, NULL,                  NULL, NULL,                 0, 999,  26, 999,  26, 371, 46, wm_draw_title,     0, GUIStr_Empty, 0, {1}, 0, wm_title_maintain },
  { LbBtnT_NormalBtn, BID_DEFAULT,    0, 0, wm_continue,           NULL, frontend_over_button, 0, 999,  92, 999,  92, 371, 46, wm_draw_continue,  0, GUIStr_Empty, 0, {8}, 0, wm_continue_maintain },
  { LbBtnT_NormalBtn, BID_DEFAULT,    0, 0, wm_new_run,            NULL, frontend_over_button, 0, 999, 138, 999, 138, 371, 46, wm_draw_new_run,   0, GUIStr_Empty, 0, {2}, 0, NULL },
  { LbBtnT_NormalBtn, BID_DEFAULT,    0, 0, frontend_change_state, NULL, frontend_over_button, FeSt_ENDLESS_LOAD, 999, 184, 999, 184, 371, 46, wm_draw_load_game, 0, GUIStr_Empty, 0, {3}, 0, wm_load_game_maintain },
  { LbBtnT_NormalBtn, BID_DEFAULT,    0, 0, wm_host,               NULL, frontend_over_button, 0, 999, 250, 999, 250, 371, 46, wm_draw_host,      0, GUIStr_Empty, 0, {4}, 0, NULL },
  { LbBtnT_NormalBtn, BID_DEFAULT,    0, 0, wm_join,               NULL, frontend_over_button, 0, 999, 296, 999, 296, 371, 46, wm_draw_join,      0, GUIStr_Empty, 0, {5}, 0, NULL },
  { LbBtnT_NormalBtn, BID_DEFAULT,    0, 0, frontend_change_state, NULL, frontend_over_button, FeSt_MAIN_MENU, 999, 404, 999, 404, 371, 46, wm_draw_return, 0, GUIStr_Empty, 0, {6}, 0, NULL },
  {-1, BID_DEFAULT, 0, 0, NULL, NULL, NULL, 0, 0, 0, 0, 0, 0, 0, NULL, 0, GUIStr_Empty, 0, {0}, 0, NULL },
};

struct GuiMenu world_endless_menu =
 { GMnu_FEENDLESS, 0, 1, wm_menu_buttons, POS_SCRCTR, POS_SCRCTR, 640, 480, NULL, 0, NULL, NULL, 0, 0, 0,};

void world_menu_setup(void)
{
    wm_list_saves();
    SYNCLOG("Endless Mode: %d endless saves, continue slot %d", wm_saves_count, wm_continue_slot());
}

/******************************************************************************/
/* The list of endless saves: the stock frontend Load Game list, over the endless saves only */

static int wm_row_index(const struct GuiButton *gbtn)
{
    return wm_scroll + (int)gbtn->content.lval - WM_ROW_CONTENT;
}

static void wm_row_maintain(struct GuiButton *gbtn)
{
    int i = wm_row_index(gbtn);
    if ((i >= 0) && (i < wm_saves_count))
        gbtn->flags |= LbBtnF_Enabled;
    else
        gbtn->flags &= ~LbBtnF_Enabled;
}

static void wm_row_click(struct GuiButton *gbtn)
{
    int i = wm_row_index(gbtn);
    if ((i >= 0) && (i < wm_saves_count))
        wm_load_slot(wm_saves[i]);
}

static void wm_row_draw(struct GuiButton *gbtn)
{
    int i = wm_row_index(gbtn);
    if ((i < 0) || (i >= wm_saves_count))
        return;
    const struct CatalogueEntry *centry = SaveManager_Entry(wm_saves[i]);
    if (centry == NULL)
        return;
    int font_idx = frontend_button_caption_font(gbtn, frontend_mouse_over_button);
    if ((centry->flags & CEF_Unloadable) != 0)
        font_idx = 3; /* the grey font */
    LbTextSetFont(frontend_font[font_idx]);
    RendererSetDrawFlags(Lb_TEXT_HALIGN_LEFT);
    int tx_units_per_px = (gbtn->height * 13 / 11) * 16 / LbTextLineHeight();
    int height = LbTextLineHeight() * tx_units_per_px / 16;
    LbTextSetWindow(gbtn->scr_pos_x, gbtn->scr_pos_y, gbtn->width, height);
    LbTextDrawResized(0, 0, tx_units_per_px, centry->textname);
}

static void wm_up_maintain(struct GuiButton *gbtn)
{
    if (wm_scroll > 0)
        gbtn->flags |= LbBtnF_Enabled;
    else
        gbtn->flags &= ~LbBtnF_Enabled;
    if ((wheel_scrolled_up || is_key_pressed(KC_UP, KMod_NONE)) && (wm_scroll > 0))
        wm_scroll--;
}

static void wm_down_maintain(struct GuiButton *gbtn)
{
    if (wm_scroll < wm_saves_count - WM_ROWS)
        gbtn->flags |= LbBtnF_Enabled;
    else
        gbtn->flags &= ~LbBtnF_Enabled;
    if ((wheel_scrolled_down || is_key_pressed(KC_DOWN, KMod_NONE)) && (wm_scroll < wm_saves_count - WM_ROWS))
        wm_scroll++;
}

static void wm_up(struct GuiButton *gbtn)
{
    if (wm_scroll > 0)
        wm_scroll--;
}

static void wm_down(struct GuiButton *gbtn)
{
    if (wm_scroll < wm_saves_count - WM_ROWS)
        wm_scroll++;
}

static void wm_scroll_drag(struct GuiButton *gbtn)
{
    wm_scroll = frontend_scroll_tab_to_offset(gbtn, GetMouseY(), WM_ROWS - 2, wm_saves_count);
    if (wm_scroll > wm_saves_count - WM_ROWS)
        wm_scroll = wm_saves_count - WM_ROWS;
    if (wm_scroll < 0)
        wm_scroll = 0;
}

static void wm_scroll_draw(struct GuiButton *gbtn)
{
    frontend_draw_scroll_tab(gbtn, wm_scroll, WM_ROWS - 2, wm_saves_count);
}

static struct GuiButtonInit wm_load_buttons[] = {
  { LbBtnT_NormalBtn,   BID_MENU_TITLE, 0, 0, NULL,           NULL, NULL,                 0, 999,  30, 999,  30, 371,  46, wm_draw_load_title,           0, GUIStr_Empty, 0, {7},  0, wm_title_maintain },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, NULL,           NULL, NULL,                 0,  82, 124,  82, 124, 220,  26, frontend_draw_scroll_box_tab, 0, GUIStr_Empty, 0, {28}, 0, NULL },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, NULL,           NULL, NULL,                 0,  82, 150,  82, 150, 450, 182, frontend_draw_scroll_box,     0, GUIStr_Empty, 0, {26}, 0, NULL },
  { LbBtnT_HoldableBtn, BID_DEFAULT,    0, 0, wm_up,          NULL, frontend_over_button, 0, 532, 149, 532, 149,  26,  14, frontend_draw_slider_button,  0, GUIStr_Empty, 0, {17}, 0, wm_up_maintain },
  { LbBtnT_HoldableBtn, BID_DEFAULT,    0, 0, wm_down,        NULL, frontend_over_button, 0, 532, 317, 532, 317,  26,  14, frontend_draw_slider_button,  0, GUIStr_Empty, 0, {18}, 0, wm_down_maintain },
  { LbBtnT_DraggableBtn,BID_DEFAULT,    0, 0, wm_scroll_drag, NULL, NULL,                 0, 536, 163, 534, 163,  20, 154, wm_scroll_draw,               0, GUIStr_Empty, 0, {40}, 0, NULL },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, NULL,           NULL, NULL,                 0, 102, 125, 102, 125, 220,  26, frontend_draw_text,           0, GUIStr_Empty, 0, {30}, 0, NULL },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, wm_row_click,   NULL, frontend_over_button, 0,  95, 157,  95, 157, 424,  22, wm_row_draw,                  0, GUIStr_Empty, 0, {45}, 0, wm_row_maintain },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, wm_row_click,   NULL, frontend_over_button, 0,  95, 185,  95, 185, 424,  22, wm_row_draw,                  0, GUIStr_Empty, 0, {46}, 0, wm_row_maintain },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, wm_row_click,   NULL, frontend_over_button, 0,  95, 213,  95, 213, 424,  22, wm_row_draw,                  0, GUIStr_Empty, 0, {47}, 0, wm_row_maintain },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, wm_row_click,   NULL, frontend_over_button, 0,  95, 241,  95, 241, 424,  22, wm_row_draw,                  0, GUIStr_Empty, 0, {48}, 0, wm_row_maintain },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, wm_row_click,   NULL, frontend_over_button, 0,  95, 269,  95, 269, 424,  22, wm_row_draw,                  0, GUIStr_Empty, 0, {49}, 0, wm_row_maintain },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, wm_row_click,   NULL, frontend_over_button, 0,  95, 297,  95, 297, 424,  22, wm_row_draw,                  0, GUIStr_Empty, 0, {50}, 0, wm_row_maintain },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, frontend_change_state, NULL, frontend_over_button, FeSt_ENDLESS_MENU, 999, 404, 999, 404, 371, 46, wm_draw_back, 0, GUIStr_Empty, 0, {6}, 0, NULL },
  {-1, BID_DEFAULT, 0, 0, NULL, NULL, NULL, 0, 0, 0, 0, 0, 0, 0, NULL, 0, GUIStr_Empty, 0, {0}, 0, NULL },
};

struct GuiMenu world_endless_load_menu =
 { GMnu_FEENDLESS_LOAD, 0, 1, wm_load_buttons, POS_SCRCTR, POS_SCRCTR, 640, 480, NULL, 0, NULL, NULL, 0, 0, 0,};

void world_menu_load_setup(void)
{
    wm_scroll = 0;
    wm_list_saves();
}

/******************************************************************************/
/* The main menu's Singleplayer page (front_main.c, 2026-12-07): the player's worlds, newest first (a dedicated
   server's own left out, as Continue leaves them), each shown by the name the player gave it when it was made
   (save/world_names.txt, "<seed>\t<name>" lines, the newest line of a seed counting: the save's own name holds only
   the seed and the day).
   2026-12-08, the user: "Introduce a Rename World button": a new name is one more line (a save that is not a world's
   autosave is named by "save:<its save name>"); and a world's second line is its day, seed and save time apart
   (left, middle, right: the detail is "<left>\t<middle>\t<right>"). */

#define WM_NAMES_FNAME "world_names.txt"
#define WM_WORLD_NAME_LEN 48

struct WmWorld {
    int slot;
    TbBool bad;
    char key[40];          /* its name's key in world_names.txt: the seed, or "save:<the save's name>" */
    char name[64];
    char detail[96];
};
static struct WmWorld *wm_worlds;
static int wm_worlds_cap;
static TbBool wm_key_used(const char *key);
static int wm_worlds_count = 0;

struct WmName {
    char seed[40];             /* (the key: a seed, or "save:<the save's name>") */
    char name[WM_WORLD_NAME_LEN];
};
static struct WmName *wm_names = NULL;
static int wm_names_count = 0, wm_names_cap = 0;

static void wm_copy(char *dst, size_t size, const char *src)
{
    if (size == 0)
        return;
    size_t n = (src != NULL) ? strlen(src) : 0;
    if (n >= size)
        n = size - 1;
    if (n > 0)
        memcpy(dst, src, n);
    dst[n] = '\0';
}

static void wm_names_load(void)
{
    wm_names_count = 0;
    char path[320];
    FILE *f = fopen(save_folder_file(WM_NAMES_FNAME, path, sizeof(path)), "r");
    if (f == NULL)
        return;
    char line[160];
    while (fgets(line, sizeof(line), f) != NULL)
    {
        char *tab = strchr(line, '\t');
        if ((line[0] == '#') || (tab == NULL))
            continue;
        *tab = '\0';
        char *name = tab + 1;
        name[strcspn(name, "\r\n")] = '\0';
        if ((line[0] == '\0') || (name[0] == '\0'))
            continue;
        if (wm_names_count >= wm_names_cap)
        {
            const int cap = (wm_names_cap > 0) ? wm_names_cap * 2 : 32;
            struct WmName *grown = (struct WmName *)realloc(wm_names, (size_t)cap * sizeof(*grown));
            if (grown == NULL)
                break;
            wm_names = grown;
            wm_names_cap = cap;
        }
        struct WmName *n = &wm_names[wm_names_count++];
        wm_copy(n->seed, sizeof(n->seed), line);
        wm_copy(n->name, sizeof(n->name), name);
    }
    fclose(f);
}

static const char *wm_name_of(const char *seed)
{
    for (int i = wm_names_count - 1; i >= 0; i--)
    {
        if (strcmp(wm_names[i].seed, seed) == 0)
            return wm_names[i].name;
    }
    return NULL;
}

static void wm_name_remember(const char *seed, const char *name)
{
    char path[320], clean[WM_WORLD_NAME_LEN];
    size_t n = 0;
    for (const char *p = name; (*p != '\0') && (n < sizeof(clean) - 1); p++)
        clean[n++] = ((unsigned char)*p < 0x20) ? ' ' : *p;
    clean[n] = '\0';
    save_folder_file(WM_NAMES_FNAME, path, sizeof(path));
    FILE *f = fopen(path, "a");
    if (f == NULL)
    {
        /* (a new install has no save folder yet) */
        char dir[300];
        wm_copy(dir, sizeof(dir), (save_dir_override[0] != '\0') ? save_dir_override : "save");
#ifdef _WIN32
        _mkdir(dir);
#else
        mkdir(dir, 0755);
#endif
        f = fopen(path, "a");
    }
    if (f == NULL)
    {
        WARNLOG("Endless Mode: can't write %s: the world's name is not kept", path);
        return;
    }
    fprintf(f, "%s\t%s\n", seed, clean);
    fclose(f);
    wm_names_load();
}

static void wm_worlds_make(void)
{
    wm_names_load();
    wm_worlds_count = 0;
    if (wm_saves_count > wm_worlds_cap)
    {
        struct WmWorld *grown = (struct WmWorld *)realloc(wm_worlds, (size_t)wm_saves_count * sizeof(*grown));
        if (grown == NULL)
        {
            WARNLOG("Endless Mode: cannot list %d worlds", wm_saves_count);
            return;
        }
        wm_worlds = grown;
        wm_worlds_cap = wm_saves_count;
    }
    for (int i = 0; i < wm_saves_count; i++)
    {
        const struct CatalogueEntry *centry = SaveManager_Entry(wm_saves[i]);
        if ((centry == NULL) || wm_is_server_save(centry))
            continue;
        struct WmWorld *w = &wm_worlds[wm_worlds_count++];
        w->slot = wm_saves[i];
        w->bad = ((centry->flags & CEF_Unloadable) != 0);
        char seed[16] = "", plain[16] = "";
        char copy = 0;
        long day = 0;
        /* the player's autosaves: "Endless <seed> d<day> (auto)", a same-seed world's "World <seed>#<c> d<day> (auto)" */
        const TbBool autosave = (((sscanf(centry->textname, "Endless %15s d%ld", seed, &day) >= 1) && (strchr(seed, '#') == NULL)) ||
            ((sscanf(centry->textname, "World %15s d%ld", seed, &day) >= 1) && (strchr(seed, '#') != NULL))) &&
            (seed[0] >= '0') && (seed[0] <= '9') && world_key_split(seed, plain, sizeof(plain), &copy);
        if (autosave)
            wm_copy(w->key, sizeof(w->key), seed);
        else
        {
            snprintf(w->key, sizeof(w->key), "save:%.30s", centry->textname);
            for (char *k = w->key; *k != '\0'; k++)
            {
                if ((unsigned char)*k < 0x20)
                    *k = ' '; /* (no tab or line end in the names file's key) */
            }
        }
        const char *given = wm_name_of(w->key);
        if (given != NULL)
            wm_copy(w->name, sizeof(w->name), given);
        else if (autosave && (copy != 0))
            snprintf(w->name, sizeof(w->name), world_text("World %s (%c)"), plain, copy);
        else if (autosave)
            snprintf(w->name, sizeof(w->name), world_text("World %s"), plain);
        else
            wm_copy(w->name, sizeof(w->name), centry->textname);
        char when[32] = "";
        const time_t mt = wm_saved_at[w->slot];
        const struct tm *tmv = (mt != 0) ? localtime(&mt) : NULL;
        if (tmv != NULL)
            strftime(when, sizeof(when), "%Y-%m-%d %H:%M", tmv);
        if (w->bad)
            snprintf(w->detail, sizeof(w->detail), world_text("Can't be loaded\t\t%s"), when);
        else if (autosave)
            snprintf(w->detail, sizeof(w->detail), world_text("Day %ld\tSeed %s\t%s"), day, plain, when);
        else
            snprintf(w->detail, sizeof(w->detail), world_text("Saved game\t\t%s"), when);
    }
}

int world_menu_worlds_count(TbBool relist)
{
    if (relist)
    {
        wm_list_saves();
        wm_worlds_make();
    }
    return wm_worlds_count;
}

void world_menu_worlds_entry(int i, char *name, size_t name_len, char *detail, size_t detail_len, TbBool *unloadable)
{
    const TbBool ok = (i >= 0) && (i < wm_worlds_count);
    wm_copy(name, name_len, ok ? wm_worlds[i].name : "");
    wm_copy(detail, detail_len, ok ? wm_worlds[i].detail : "");
    if (unloadable != NULL)
        *unloadable = ok ? wm_worlds[i].bad : true;
}

/* the name of the world this game plays, as the Singleplayer page shows it ("" when it isn't known: the old menus) */
static char wm_playing_name[64] = "";

static void wm_remember_slot(int slot)
{
    wm_playing_name[0] = 0;
    wm_worlds_make();
    for (int i = 0; i < wm_worlds_count; ++i)
        if (wm_worlds[i].slot == slot)
            wm_copy(wm_playing_name,sizeof(wm_playing_name),wm_worlds[i].name);
}

const char *world_menu_playing_name(void)
{
    return wm_playing_name;
}

void world_menu_play_world(int i)
{
    if ((i >= 0) && (i < wm_worlds_count))
    {
        world_game_rules_set_next(NULL); /* (a saved world has its own rules in its save) */
        wm_copy(wm_playing_name, sizeof(wm_playing_name), wm_worlds[i].name);
        wm_load_slot(wm_worlds[i].slot);
    }
}

/** A genuinely free slot in the current catalogue, or -1 if a new world cannot be saved. */
static int wm_free_slot(void)
{
    const int slots = SaveManager_SlotCount();
    for (int s = 0; s < slots; ++s)
    {
        const struct CatalogueEntry *centry = SaveManager_Entry(s);
        if ((centry == NULL) || ((centry->flags & CEF_InUse) != 0))
            continue;
        /* A failed directory scan or an unreadable file is not permission to replace it. */
        struct stat st;
        const char *fname = prepare_file_fmtpath(FGrp_Save, WM_SAVE_FNAME, s);
        if ((fname != NULL) && (stat(fname, &st) != 0) && (errno == ENOENT))
            return s;
    }
    return -1;
}

/** Give even a random seed its own key. A test seed or a clock collision may produce the same value repeatedly. */
static TbBool wm_new_key(char *key, size_t len, const char *seed)
{
    char random_seed[16];
    if ((seed == NULL) || (seed[0] == '\0'))
    {
        wm_fresh_seed(random_seed, sizeof(random_seed));
        seed = random_seed;
    }
    wm_list_saves();
    if (wm_free_slot() < 0)
    {
        WARNLOG("Endless Mode: no free save slot for a new world");
        return false;
    }
    wm_copy(key, len, seed);
    static const char tags[] = "23456789abcdefghijklmnopqrstuvwxyz";
    for (const char *c = tags; wm_key_used(key); c++)
    {
        if (*c == '\0')
        {
            WARNLOG("Endless Mode: %d worlds of seed %s already: no more", (int)sizeof(tags), seed);
            return false;
        }
        snprintf(key, len, "%.8s#%c", seed, *c);
    }
    if (strcmp(key, seed) != 0)
        SYNCLOG("Endless Mode: seed %s has a world already: the new one is its copy %s", seed, key);
    return true;
}

TbBool world_menu_create_world(const char *name, const char *seed)
{
    char s[16];
    if (dm_room.active) {
        wm_copy(wm_seed_given, sizeof(wm_seed_given), seed);
        wm_new_run(NULL);
        wm_seed_given[0] = 0;
        return wm_run_started;
    }
    if (!wm_new_key(s, sizeof(s), seed))
        return false;
    if ((name != NULL) && (name[0] != '\0'))
        wm_name_remember(s, name);
    wm_copy(wm_playing_name, sizeof(wm_playing_name), (name != NULL) ? name : "");
    wm_copy(wm_seed_given, sizeof(wm_seed_given), s);
    wm_new_run(NULL);
    wm_seed_given[0] = '\0';
    return wm_run_started;
}

/** Rename World: the i-th world's new name kept (world_names.txt) and the list made again. */
TbBool world_menu_rename_world(int i, const char *name)
{
    if ((i < 0) || (i >= wm_worlds_count) || (name == NULL) || (name[0] == '\0') || (wm_worlds[i].key[0] == '\0'))
        return false;
    char key[sizeof(wm_worlds[i].key)];
    wm_copy(key, sizeof(key), wm_worlds[i].key);
    wm_name_remember(key, name);
    wm_worlds_make();
    const TbBool kept = (i < wm_worlds_count) && (strncmp(wm_worlds[i].name, name, WM_WORLD_NAME_LEN - 1) == 0);
    if (kept)
        SYNCLOG("Endless Mode: the world in save slot %d renamed \"%s\"", wm_worlds[i].slot, wm_worlds[i].name);
    else
        WARNLOG("Endless Mode: the world %d could not be renamed", i);
    return kept;
}

TbBool world_menu_delete_world(int i)
{
    if ((i < 0) || (i >= wm_worlds_count))
        return false;
    const int slot = wm_worlds[i].slot;
    char from[2048], to[2112];
    wm_copy(from, sizeof(from), prepare_file_fmtpath(FGrp_Save, WM_SAVE_FNAME, slot));
    snprintf(to, sizeof(to), "%s.%lld.deleted", from, (long long)time(NULL));
    if (rename(from, to) != 0)
    {
        WARNLOG("Endless Mode: can't delete the world in %s", from);
        return false;
    }
    SYNCLOG("Endless Mode: the world in save slot %d deleted (its file kept as %s)", slot, to);
    SaveManager_DisableSlot(slot);
    world_menu_worlds_count(true);
    return true;
}

/******************************************************************************/
/* The World List (stage 3.5): the worlds the player added by address, the worlds on this network (found by themselves)
   and the hub's (title, players, ping). Joining is the -connect way: a running world takes the joiner as a spectator
   and then gives it a seat.
   2026-12-07, the user: hosting is Minecraft's (a world goes Online from its pause menu: world_online.c), and "remove
   the Chat box in World List and use the new space for the List itself": the menu chat, the names box and the party
   buttons went (the hub's chat and parties stay in world_net.c, unused); below the list a Direct IP row - an address
   box, Connect, and Add World (a world kept by its address: "Unknown World" until it has been seen online, greyed
   while offline, "World offline" when joined then) - and Join / Delete (a world added by hand) / Back. */
/* (2026-12-05, the user: "scale everything down further so it fits more text and objects": the screen is laid out on
   800x600 instead of 640x480, so all of it is drawn 4/5 the size, and the room won goes to more rows and lines) */
#define WL_ROWS        15
#define WL_ROW_CONTENT 38  /* the rows' content values 38-52 (their hover ids; frontend_button_info's empty ones) */
/** Co-op is off for now (the user, 2026-11-17): "Invite to party" is greyed and does nothing, and an invite that
 *  still comes in (an older game) is refused, so no party is made and no co-op dungeon starts. 1 brings it back. */
#define WL_COOP_ENABLED 0
/* a thin client left its world: the menu after the game is the World List, with why (empty: it chose to leave) */
static TbBool wl_return_pending = false;
static char wl_return_message[640] = "";
static int wl_scroll = 0;
static int wl_selected = -1;
static char wl_selected_key[WNET_HOST_MAX + 16];
static char wl_name[sizeof(net_player_name)] = "";
TbBool world_menu_open_on_start = false;

void world_menu_return_to_list(const char *message)
{
    wl_return_pending = true;
    snprintf(wl_return_message, sizeof(wl_return_message), "%s", (message != NULL) ? message : "");
    if (wl_return_message[0] != 0)
        SYNCLOG("World list: back with \"%s\"", wl_return_message);
}

TbBool world_menu_take_return_to_list(void)
{
    const TbBool pending = wl_return_pending;
    wl_return_pending = false;
    return pending;
}

/** Text in a part of a button: x and w in thousandths of its width, one line of its height. */
static void wl_text_in(const struct GuiButton *gbtn, int x1000, int w1000, int y, int h, int font_idx, unsigned int align, const char *text)
{
    LbTextSetFont(frontend_font[font_idx]);
    RendererSetDrawFlags(align);
    const int units = min((h * 13 / 11) * 16 / LbTextLineHeight(),
        max(1,(gbtn->width*w1000/1000-3)*16/max(1,LbTextStringWidthM(text,16))));
    LbTextSetWindow(gbtn->scr_pos_x + gbtn->width * x1000 / 1000, y, gbtn->width * w1000 / 1000, LbTextLineHeight() * units / 16);
    LbTextDrawResized(0, 0, units, text);
}

/** The name in the menu: -nick's (or the last network game's), else the one in the settings. */
static const char *wl_player_name(void)
{
    if (net_player_name[0] != '\0')
        return net_player_name;
    return net_config_info.net_player_name;
}

static void wl_key_of(const struct WnetServer *sv, char *key, size_t size)
{
    snprintf(key, size, "%s:%d", sv->host, sv->port);
}

static void wl_draw_title(struct GuiButton *gbtn)
{
    wm_draw_caption(gbtn, world_text("World List"));
}

/* Resolve only through discovery, including LAN and the configured World
 * List. No arbitrary host supplied by a chat partner is ever dialled. */
static char wl_invited[11];
static uint64_t wl_invited_until;

void world_list_accept_lobby(const char *code)
{
    if (strlen(code) != 10 || strspn(code,"0123456789abcdef") != 10) return;
    if (frontend_menu_state != FeSt_WORLD_LIST) frontend_set_state(FeSt_WORLD_LIST);
    SDL_strlcpy(wl_invited,code,sizeof(wl_invited));
    wl_invited_until = SDL_GetTicks()+12000;
}

static void wl_title_maintain(struct GuiButton *gbtn)
{
    if (wl_return_message[0] != '\0')
    {
        /* why the last world ended; opened once the list is up, so it is drawn on top of it */
        create_frontend_error_box(wl_return_message);
        wl_return_message[0] = '\0';
    }
    if (!wl_test_offline)
        wnet_menu_poll();
    if (*wl_invited) {
        for (int i = 0; i < wnet_menu_server_count(); ++i) {
            const struct WnetServer *sv = wnet_menu_server(i);
            if (!sv->offline && dm_world_title(sv->title) && !memcmp(sv->title+3,wl_invited,10)) {
                wl_invited[0] = 0;
                wl_join_server(i);
                return;
            }
        }
        if (SDL_GetTicks() >= wl_invited_until) {
            wl_invited[0] = 0;
            create_frontend_error_box(world_text("Lobby unavailable"));
        }
    }
    for (int i = 0; i < wnet_menu_server_count(); ++i)
        if (dm_follow_world(wnet_menu_server(i)->title)) { wl_join_server(i); return; }
    /* an invite: "Join <name> to party?" over the list until it is answered (or ends) */
    const char *from = wnet_menu_invite_from();
    if (!WL_COOP_ENABLED && (from[0] != '\0'))
    {
        wnet_menu_party_answer(false); /* co-op is off for now: an older game's invite is refused, not asked about */
    }
    else if ((from[0] != '\0') && (menu_id_to_number(GMnu_FEPARTY_INVITE) < 0))
    {
        snprintf(wp_text, sizeof(wp_text), world_text("Join %s to party?"), from);
        if (game_is_busy_doing_gui_string_input())
            kill_button_area_input();
        turn_on_menu(GMnu_FEPARTY_INVITE);
    } else if ((from[0] == '\0') && (menu_id_to_number(GMnu_FEPARTY_INVITE) >= 0))
        turn_off_menu(GMnu_FEPARTY_INVITE);
    /* the selection follows its world when the list changes */
    wl_selected = -1;
    for (int i = 0; (i < wnet_menu_server_count()) && (wl_selected_key[0] != '\0'); i++)
    {
        char key[WNET_HOST_MAX + 16];
        wl_key_of(wnet_menu_server(i), key, sizeof(key));
        if (strcmp(key, wl_selected_key) == 0)
            wl_selected = i;
    }
    const int max_scroll = max(0, wnet_menu_server_count() - WL_ROWS);
    if (wl_scroll > max_scroll)
        wl_scroll = max_scroll;
    {
        /* co-op: the partner entered a world: this game follows it there */
        uint64_t key = 0;
        const int row = wnet_menu_party_follow(&key);
        if (row >= 0)
        {
            if (game_is_busy_doing_gui_string_input())
                kill_button_area_input();
            if (menu_id_to_number(GMnu_FEPARTY_INVITE) >= 0)
                turn_off_menu(GMnu_FEPARTY_INVITE);
            wl_follow_key = key;
            wl_join_server(row);
            return;
        }
    }
    world_menu_test_tick();
}

/** A Cloudflare Worker's host (like the public hub's): it is reached only over wss:// on the usual port, so the
 *  Server box shows it without "wss://" and "/hub", and takes it back that way. */
static TbBool wl_is_workers_host(const char *host, size_t len)
{
    static const char suffix[] = ".workers.dev";
    const size_t sn = sizeof(suffix) - 1;
    if ((len <= sn) || (memchr(host, ':', len) != NULL) || (memchr(host, '/', len) != NULL))
        return false;
    return (SDL_strncasecmp(host + len - sn, suffix, sn) == 0);
}

/** The hub's URL for what was typed in the Server box: "host" or "host:port" (port 5560 when none; IPv6 in [ ]),
 *  a *.workers.dev host (wss://host/hub), or a ws:// / wss:// address as it is. "" for an empty box. */
static void wl_hub_url_of(const char *typed, char *url, size_t size)
{
    char t[WNET_URL_MAX];
    while (*typed == ' ')
        typed++;
    snprintf(t, sizeof(t), "%s", typed);
    for (size_t n = strlen(t); (n > 0) && (t[n - 1] == ' '); n--)
        t[n - 1] = '\0';
    const char *first_colon = strchr(t, ':');
    if (t[0] == '\0')
        url[0] = '\0';
    else if ((strncmp(t, "ws://", 5) == 0) || (strncmp(t, "wss://", 6) == 0))
        snprintf(url, size, "%s", t);
    else if (t[0] == '[')
        snprintf(url, size, (strstr(t, "]:") != NULL) ? "ws://%s/hub" : "ws://%s:5560/hub", t);
    else if (wl_is_workers_host(t, strlen(t)))
        snprintf(url, size, "wss://%s/hub", t);
    else if (first_colon == NULL)
        snprintf(url, size, "ws://%s:%d/hub", t, WNET_HUB_PORT);
    else if (strchr(first_colon + 1, ':') == NULL)
        snprintf(url, size, "ws://%s/hub", t); /* host:port */
    else
        snprintf(url, size, "ws://[%s]:%d/hub", t, WNET_HUB_PORT); /* a bare IPv6 address */
}

/** What the Server box shows for a hub's URL: the host (with :port when it isn't 5560), a *.workers.dev host alone,
 *  else the whole URL. */
static void wl_hub_short(const char *url, char *out, size_t size)
{
    const size_t n = strlen(url);
    if ((strncmp(url, "wss://", 6) == 0) && (n > 10) && (strcmp(url + n - 4, "/hub") == 0) &&
        wl_is_workers_host(url + 6, n - 10))
    {
        snprintf(out, size, "%.*s", (int)(n - 10), url + 6);
        return;
    }
    if ((strncmp(url, "ws://", 5) == 0) && (n > 9) && (strcmp(url + n - 4, "/hub") == 0))
    {
        char core[WNET_URL_MAX];
        snprintf(core, sizeof(core), "%.*s", (int)(n - 9), url + 5);
        const size_t c = strlen(core);
        if ((c > 5) && (strcmp(core + c - 5, ":5560") == 0))
            core[c - 5] = '\0';
        snprintf(out, size, "%s", core);
    } else
        snprintf(out, size, "%s", url);
}

/** The Server box's address becomes the World List's hub (kept in the settings), and the menu connects to it. */
static void wl_server_apply(void)
{
    char url[WNET_URL_MAX];
    wl_hub_url_of(wl_server, url, sizeof(url));
    const char *now = wnet_menu_hub();
    const char *next = (url[0] != '\0') ? url : world_list_server;
    const TbBool moved = (strcmp(now, next) != 0);
    /* an emptied box forgets the address even when it is the default's: a later default then applies */
    if (moved || (strcmp(wnet_menu_hub_setting(), url) != 0))
    {
        wnet_menu_set_hub(url);
        save_settings();
        if (moved)
        {
            SYNCLOG("World list: the hub is now %s", next);
            wnet_menu_close();
            wnet_menu_open(wl_name);
        }
    }
    wl_hub_short(wnet_menu_hub(), wl_server, sizeof(wl_server));
}

static void wl_server_done(struct GuiButton *gbtn)
{
    wl_server_apply();
}

/** A label beside an entry box, on the box's row and as tall as it: its text the size and height of the box's
 *  (frontnet_draw_scroll_selection_box), so the two line up. */
static void wl_draw_box_label(struct GuiButton *gbtn, const char *text)
{
    LbTextSetFont(frontend_font[1]);
    RendererSetDrawFlags(Lb_TEXT_HALIGN_LEFT);
    const int units = (gbtn->height * 13 / 14) * 16 / LbTextLineHeight();
    LbTextSetWindow(gbtn->scr_pos_x, gbtn->scr_pos_y, gbtn->width, LbTextLineHeight() * units / 16);
    LbTextDrawResized(0, 0, units, text);
}

static void wl_draw_server_label(struct GuiButton *gbtn)
{
    wl_draw_box_label(gbtn, world_text("Server:"));
}


/* the columns, in thousandths of a row: the world's name, players in the middle, and the ping on the right (the
   user, 2026-11-10: the address column went, the ping took its place) */
#define WL_COL_TYPE    342
#define WL_COL_PLAYERS 600
#define WL_COL_PING    830

static void wl_draw_header(struct GuiButton *gbtn)
{
    wl_text_in(gbtn, WL_COL_TYPE, WL_COL_PLAYERS - WL_COL_TYPE, gbtn->scr_pos_y, gbtn->height, 3, Lb_TEXT_HALIGN_CENTER, world_text("Type"));
    wl_text_in(gbtn, 0, WL_COL_TYPE, gbtn->scr_pos_y, gbtn->height, 3, Lb_TEXT_HALIGN_LEFT, world_text("World"));
    wl_text_in(gbtn, WL_COL_PLAYERS, WL_COL_PING - WL_COL_PLAYERS, gbtn->scr_pos_y, gbtn->height, 3, Lb_TEXT_HALIGN_CENTER, world_text("Players"));
    wl_text_in(gbtn, WL_COL_PING, 1000 - WL_COL_PING, gbtn->scr_pos_y, gbtn->height, 3, Lb_TEXT_HALIGN_RIGHT, world_text("Ping"));
}

static int wl_row_index(const struct GuiButton *gbtn)
{
    return wl_scroll + (int)gbtn->content.lval - WL_ROW_CONTENT;
}

/** The font in use: below its line's top, the row under the '0' glyph's last visible row (the digits' bottom, in the
 *  font's own pixels; kept per font). Glyphs are drawn from the line's top (bflib_sprfnt.c), their sprites' runs: > 0
 *  that many pixels, < 0 that many skipped, 0 the row's end. The glyph's dark shadow under it doesn't count (a row is
 *  seen when a pixel of it is at least half as bright as the glyph's brightest, in the palette in use). */
static int wl_digit_bottom_rows(void)
{
    static const struct TbSpriteSheet *font = NULL;
    static int rows = -1;
    if ((font == lbFontPtr) && (rows >= 0))
        return rows;
    const struct TbSprite *spr = LbFontCharSprite(lbFontPtr, '0');
    const unsigned char *pal = LbPaletteGetReadonly();
    int last = -1;
    if ((spr != NULL) && (spr->Data != NULL) && (pal != NULL))
    {
        int bright[256];
        int top = 0;
        for (int pass = 0; pass < 2; pass++)
        {
            const signed char *sp = (const signed char *)spr->Data;
            for (int y = 0; (y < spr->SHeight) && (y < 256); y++)
            {
                if (pass == 0)
                    bright[y] = 0;
                for (int guard = 0; guard < 4096; guard++)
                {
                    const signed char c = *sp;
                    if (c == 0)
                    {
                        sp++;
                        break;
                    }
                    if (c < 0)
                    {
                        sp++;
                        continue;
                    }
                    for (int k = 0; (pass == 0) && (k < c); k++)
                    {
                        const unsigned char *rgb = pal + 3 * (unsigned char)sp[1 + k];
                        const int v = rgb[0] + rgb[1] + rgb[2];
                        if (v > bright[y])
                            bright[y] = v;
                        if (v > top)
                            top = v;
                    }
                    sp += c + 1;
                }
                if ((pass == 1) && (top > 0) && (bright[y] * 2 >= top))
                    last = y;
            }
        }
    }
    font = lbFontPtr;
    rows = (last >= 0) ? last + 1 : LbTextLineHeight();
    return rows;
}

/** A world that needs a password (2026-12-12, the user: "Add a lock icon for when a World is protected by password in
 *  the World List"): a padlock just after its name (before the Players column): a gold body with its keyhole and the
 *  shackle over it, drawn in boxes at the row's own size (any screen, any scale). Its foot is on the name's digits'
 *  bottom (the user: "can you line the padlock with the bottom of the numbers"). */
static void wl_draw_padlock(const struct GuiButton *gbtn, const char *title, int font_idx)
{
    LbTextSetFont(frontend_font[font_idx]);
    const int h = gbtn->height;
    const int units = (h * 13 / 11) * 16 / max(1, (int)LbTextLineHeight());
    const int text_w = LbTextStringWidthM(title, units);
    const int lh = max(7, h * 62 / 100);          /* the padlock's height */
    const int lw = max(6, lh * 78 / 100);         /* its width */
    const int t = max(1, lw / 6);                 /* the shackle's thickness */
    const int col_end = gbtn->scr_pos_x + gbtn->width * WL_COL_TYPE / 1000;
    int x = gbtn->scr_pos_x + text_w + max(4, h / 3);
    if (x + lw > col_end - 2)
        x = col_end - 2 - lw; /* (a long name: at the column's end) */
    /* (the text's line starts at the row's top: wl_text_in) */
    int y = gbtn->scr_pos_y + wl_digit_bottom_rows() * units / 16 - lh;
    if (y < gbtn->scr_pos_y)
        y = gbtn->scr_pos_y;
    const int body_y = y + lh * 45 / 100;
    const TbPixel gold = colours[13][10][4], dark = colours[2][1][0];
    /* the shackle: an arch of three bars over the body */
    const int sx0 = x + lw / 6, sx1 = x + lw - lw / 6 - t;
    LbDrawBox(sx0, y, t, body_y - y, gold);
    LbDrawBox(sx1, y, t, body_y - y, gold);
    LbDrawBox(sx0, y, sx1 + t - sx0, t, gold);
    /* the body and its keyhole */
    LbDrawBox(x, body_y, lw, y + lh - body_y, gold);
    const int kh = max(2, (y + lh - body_y) / 2);
    LbDrawBox(x + (lw - t) / 2, body_y + (y + lh - body_y - kh) / 2, t, kh, dark);
}

static void wl_row_draw(struct GuiButton *gbtn)
{
    const int i = wl_row_index(gbtn);
    const struct WnetServer *sv = wnet_menu_server(i);
    if (sv == NULL)
        return;
    int font_idx = frontend_button_caption_font(gbtn, frontend_mouse_over_button);
    if (sv->offline && (font_idx != 2))
        font_idx = 3; /* a world added by hand that doesn't answer: greyed, still chosen with a click */
    if (i == wl_selected)
        font_idx = 2;
    const char *title = dm_world_title(sv->title);
    char players[80], ping[64];
    if (sv->offline || ((sv->fav > 0) && (sv->max <= 0)))
        snprintf(players, sizeof(players), "-"); /* (a world added by hand before its first answer: not known yet) */
    else
        snprintf(players, sizeof(players), "%d/%d", sv->players, sv->max);
    if (sv->offline)
        snprintf(ping, sizeof(ping), "%s", world_text("offline"));
    else if (sv->ping_ms >= 0)
        snprintf(ping, sizeof(ping), "%d ms", sv->ping_ms);
    else
        snprintf(ping, sizeof(ping), "-");
    if (title && sv->absent)
        snprintf(players,sizeof(players),world_text("%d/%d (%d away)"),sv->players,sv->max,sv->absent);
    wl_text_in(gbtn, 0, WL_COL_TYPE - (sv->locked ? 35 : 0), gbtn->scr_pos_y, gbtn->height, font_idx, Lb_TEXT_HALIGN_LEFT, title ? title : sv->title);
    wl_text_in(gbtn, WL_COL_TYPE, WL_COL_PLAYERS-WL_COL_TYPE, gbtn->scr_pos_y,gbtn->height,font_idx,Lb_TEXT_HALIGN_CENTER,
        title ? world_text("Deathmatch") : world_text("Endless"));
    if (sv->locked && !sv->offline)
        wl_draw_padlock(gbtn, title ? title : sv->title, font_idx);
    wl_text_in(gbtn, WL_COL_PLAYERS, WL_COL_PING - WL_COL_PLAYERS, gbtn->scr_pos_y, gbtn->height, font_idx, Lb_TEXT_HALIGN_CENTER, players);
    wl_text_in(gbtn, WL_COL_PING, 1000 - WL_COL_PING, gbtn->scr_pos_y, gbtn->height, font_idx, Lb_TEXT_HALIGN_RIGHT, ping);
}

static void wl_row_maintain(struct GuiButton *gbtn)
{
    if (wnet_menu_server(wl_row_index(gbtn)) != NULL)
        gbtn->flags |= LbBtnF_Enabled;
    else
        gbtn->flags &= ~LbBtnF_Enabled;
}

/** Back to the World List after a join that didn't work. The join's own error box ("Unable to join game") was
 *  opened before the list's menu, which would then be drawn over it: it is closed, and opened again on top once the
 *  list is up (wl_title_maintain, as for a world that ended). */
static void wl_back_to_list(void)
{
    if (menu_id_to_number(GMnu_FEERROR_BOX) >= 0)
    {
        snprintf(wl_return_message, sizeof(wl_return_message), "%s", gui_message_text);
        frontend_close_error_box(NULL);
    }
    frontend_set_state(FeSt_WORLD_LIST);
}

/** Joins the world at host[:port], the -connect way. */
/* A world being joined from the new menus (2026-12-07): the Online Lobbies screen the join goes through is not drawn
   (the user: "This menu appears every time a World is loaded for a split second. Remove it."). 1: a world elsewhere
   (its "Attempting to join" box still shows over the background), 2: this computer's own (the built-in server: the
   background alone). */
static int wl_join_quiet = 0;

int world_menu_join_quiet(void)
{
    return (frontend_menu_state == FeSt_NET_SESSION) ? wl_join_quiet : 0;
}

/* (the user, 2026-12-12: "Players who try to join a password protected World need to input the same password. So
   design a prompt for it.") A world that refused a join for its password: a box over the World List with the
   password's line, Join and Cancel; Enter joins, Escape (Android's Back, its edge swipe) cancels. The world's
   refusal says only "password": the box says "Wrong password" when one was sent. */

TbBool world_menu_join_asks_password(void)
{
    return wl_in_join;
}

static void wpw_open(const char *addr, uint64_t party, TbBool wrong)
{
    snprintf(wpw_addr, sizeof(wpw_addr), "%s", addr);
    wpw_party = party;
    snprintf(wpw_text, sizeof(wpw_text), "%s", wrong ? world_text("Wrong password. Try again.") : world_text("This world needs a password."));
    wpw_password[0] = '\0';
    wpw_join_due = false;
    if (game_is_busy_doing_gui_string_input())
        kill_button_area_input();
    if (menu_id_to_number(GMnu_FEPASSWORD) < 0)
        turn_on_menu(GMnu_FEPASSWORD);
    wpw_focus_due = true;
    SYNCLOG("World list: %s asks for its password (%s)", addr, wrong ? "the one sent was wrong" : "none was sent");
}

static void wpw_close(void)
{
    if ((input_button != NULL) && (input_button->gmenu_idx == menu_id_to_number(GMnu_FEPASSWORD)))
    {
        input_button = NULL;
        LbStopTextInput();
    }
    if (menu_id_to_number(GMnu_FEPASSWORD) >= 0)
        turn_off_menu(GMnu_FEPASSWORD);
    wpw_focus_due = false;
    wpw_join_due = false;
}

static void wl_join(const char *address)
{
    if ((address == NULL) || (address[0] == '\0'))
        return;
    /* a join of its own sends no password; the password box's Join sends what was typed */
    const TbBool retry = wpw_retry;
    wpw_retry = false;
    if (!retry)
        net_join_password[0] = '\0';
    if (wl_join_plain)
        net_party_key = 0; /* a join by address: no party goes along */
    char addr[80];
    if ((strchr(address, ':') == NULL) || ((address[0] == '[') && (strstr(address, "]:") == NULL)))
        snprintf(addr, sizeof(addr), "%s:5556", address);
    else
        snprintf(addr, sizeof(addr), "%s", address);
    SYNCLOG("World list: joining %s", addr);
    const TbBool single = (frontend_menu_state == FeSt_SP_CREATE) || (frontend_menu_state == FeSt_SP_WORLDS);
    wl_join_quiet = (front_main_modern() || single) ? ((strncmp(addr, "127.0.0.1:", 10) == 0) ? 2 : 1) : 0;
    wnet_menu_close();
    LbNetwork_ClearCmdLineSessions();
    LbNetwork_InitSessionsFromCmdLine(addr);
    matchmaking_endless_session = true; /* Endless Mode's own hub: KeeperFX's lobby server is left alone */
    if (!setup_network_service(FrontendNetSvc_Online))
    {
        wl_join_quiet = 0;
        world_loading_stop("the network could not start");
        wl_back_to_list();
        return;
    }
    frontnet_service_setup();
    frontnet_session_setup();
    net_number_of_sessions = 0;
    memset(net_session, 0, sizeof(net_session));
    const uint64_t party = net_party_key;
    if (LbNetwork_EnumerateSessions(enum_sessions_callback, 0) == 0)
    {
        net_session_index_active = 0;
        wl_in_join = true;
        frontnet_session_join(NULL);
        wl_in_join = false;
    }
    wl_join_quiet = 0;
    /* still on the session screen: the join didn't work (its message box says why); back to the list */
    if (frontend_menu_state == FeSt_NET_SESSION)
    {
        const TbBool password = (net_join_rejection == NetJoin_Password);
        const TbBool sent = (net_join_password[0] != '\0');
        world_loading_stop("the join failed");
        LbNetwork_Stop();
        wl_back_to_list();
        if (password)
            wpw_open(addr, party, sent);
    }
}

/* the party's key for the join about to be made (the partner's "go" gave it; 0: this player's own click) */
static uint64_t wl_follow_key = 0;
static TbBool wl_join_plain = true; /* wl_join called on its own (not for a row of the list) */

static void wl_join_server(int i)
{
    const struct WnetServer *sv = wnet_menu_server(i);
    if (sv == NULL)
        return;
    if (sv->offline)
    {
        /* a world added by hand that doesn't answer (the user: "If the user attempt to connect to it, it should show a
           popup saying "World offline" with an 'ok' button") */
        SYNCLOG("World list: \"%s\" (%s:%d) is offline: not joined", sv->title, sv->host, sv->port);
        create_frontend_error_box(world_text("World offline"));
        return;
    }
    if (dm_world_title(sv->title)) {
        char host[WNET_HOST_MAX];
        snprintf(host,sizeof(host),"%s",*sv->lan_host ? sv->lan_host : sv->host);
        wl_follow_key = net_party_key = 0;
        front_dm_join(wl_name,host,sv->port);
        return;
    }
    wm_copy(wm_playing_name,sizeof(wm_playing_name),sv->title);
    /* co-op: in a party, the partner follows into the same world, and both logins carry the party's key */
    net_party_key = (wl_follow_key != 0) ? wl_follow_key : wnet_menu_party_go(sv->id);
    wl_follow_key = 0;
    if (net_party_key != 0)
        SYNCLOG("World list: joining \"%s\" with the party", sv->title);
    /* a world that is on this network too is joined here, not by its internet address */
    const char *host = (sv->lan_host[0] != '\0') ? sv->lan_host : sv->host;
    if (host != sv->host)
        SYNCLOG("World list: \"%s\" is on this network: joining it there", sv->title);
    char addr[WNET_HOST_MAX + 16];
    if (strchr(host, ':') != NULL)
        snprintf(addr, sizeof(addr), "[%s]:%d", host, sv->port);
    else
        snprintf(addr, sizeof(addr), "%s:%d", host, sv->port);
    wl_join_plain = false;
    wl_join(addr);
    wl_join_plain = true;
}

/** The i-th world becomes the chosen one (a first click on its row, or the test step r<n>). */
static void wl_choose_row(int i)
{
    const struct WnetServer *sv = wnet_menu_server(i);
    if (sv == NULL)
        return;
    wl_selected = i;
    wl_key_of(sv, wl_selected_key, sizeof(wl_selected_key));
}

static void wl_row_click(struct GuiButton *gbtn)
{
    const int i = wl_row_index(gbtn);
    if (wnet_menu_server(i) == NULL)
        return;
    if (i == wl_selected)
    {
        wl_join_server(i); /* a second click on the chosen world joins it */
        return;
    }
    wl_choose_row(i);
}

static void wl_up_maintain(struct GuiButton *gbtn)
{
    if (wl_scroll > 0)
        gbtn->flags |= LbBtnF_Enabled;
    else
        gbtn->flags &= ~LbBtnF_Enabled;
    if ((input_button == NULL) && (wheel_scrolled_up || is_key_pressed(KC_UP, KMod_NONE)) && (wl_scroll > 0))
        wl_scroll--;
}

static void wl_down_maintain(struct GuiButton *gbtn)
{
    const int max_scroll = wnet_menu_server_count() - WL_ROWS;
    if (wl_scroll < max_scroll)
        gbtn->flags |= LbBtnF_Enabled;
    else
        gbtn->flags &= ~LbBtnF_Enabled;
    if ((input_button == NULL) && (wheel_scrolled_down || is_key_pressed(KC_DOWN, KMod_NONE)) && (wl_scroll < max_scroll))
        wl_scroll++;
}

static void wl_up(struct GuiButton *gbtn)
{
    if (wl_scroll > 0)
        wl_scroll--;
}

static void wl_down(struct GuiButton *gbtn)
{
    if (wl_scroll < wnet_menu_server_count() - WL_ROWS)
        wl_scroll++;
}

static void wl_test_scroll(int delta)
{
    wl_scroll = max(0, min(wl_scroll + delta, wnet_menu_server_count() - WL_ROWS));
}

/** A list's scroll tab in its track: at the top for offset 0, at the bottom for max_offset. */
static void wl_draw_tab(struct GuiButton *gbtn, int offset, int max_offset)
{
    const int units_per_px = simple_frontend_sprite_width_units_per_px(gbtn, GFS_slider_indicator_std, 100);
    const struct TbSprite *spr = get_frontend_sprite(GFS_slider_indicator_std);
    const int room = gbtn->height - spr->SHeight * units_per_px / 16;
    const int y = (max_offset > 0) ? (int)((long)max(0, min(offset, max_offset)) * room / max_offset) : 0;
    if (uf_thumb(gbtn->scr_pos_x, gbtn->scr_pos_y, gbtn->width, gbtn->height, gbtn->scr_pos_y + y, spr->SHeight * units_per_px / 16,
        gbtn->button_state_left_pressed != 0)) /* endless, the Molten look */
        return;
    LbSpriteDrawResized(gbtn->scr_pos_x, gbtn->scr_pos_y + y, units_per_px, spr);
}

/** The offset (0..max_offset) for the tab dragged to the mouse. */
static int wl_tab_offset(struct GuiButton *gbtn, int max_offset)
{
    const int units_per_px = simple_frontend_sprite_width_units_per_px(gbtn, GFS_slider_indicator_std, 100);
    const struct TbSprite *spr = get_frontend_sprite(GFS_slider_indicator_std);
    const int tab_h = spr->SHeight * units_per_px / 16;
    const int room = gbtn->height - tab_h;
    if ((max_offset <= 0) || (room <= 0))
        return 0;
    const int rel = max(0, min(GetMouseY() - gbtn->scr_pos_y - tab_h / 2, room));
    return (rel * max_offset + room / 2) / room;
}

static void wl_scroll_drag(struct GuiButton *gbtn)
{
    wl_scroll = wl_tab_offset(gbtn, max(0, wnet_menu_server_count() - WL_ROWS));
}

static void wl_scroll_draw(struct GuiButton *gbtn)
{
    wl_draw_tab(gbtn, wl_scroll, max(0, wnet_menu_server_count() - WL_ROWS));
}

/** A new name from the Name box (or a test): kept in the settings, and the hub hears it at once. */
static void wl_set_name(const char *name)
{
    if ((name == NULL) || (name[0] == '\0') || (strcmp(name, wl_player_name()) == 0))
    {
        snprintf(wl_name, sizeof(wl_name), "%s", wl_player_name());
        return;
    }
    snprintf(net_player_name, sizeof(net_player_name), "%s", name);
    snprintf(tmp_net_player_name, sizeof(tmp_net_player_name), "%s", name);
    snprintf(net_config_info.net_player_name, sizeof(net_config_info.net_player_name), "%s", name);
    save_settings();
    snprintf(wl_name, sizeof(wl_name), "%s", net_player_name);
    SYNCLOG("World list: the name is now %s", wl_name);
    wnet_menu_close();
    wnet_menu_open(wl_name);
}

static void wl_name_done(struct GuiButton *gbtn)
{
    char name[sizeof(wl_name)];
    snprintf(name, sizeof(name), "%s", wl_name);
    wl_set_name(name);
}

static void wl_draw_name_label(struct GuiButton *gbtn)
{
    wl_draw_box_label(gbtn, world_text("Name:"));
}

/** An entry box on the stock text bar: its text with a blinking cursor while typing, else a hint when empty. */
static void wl_draw_entry(struct GuiButton *gbtn)
{
    char text[WNET_TEXT_MAX + 96];
    int font_idx = 1;
    if (gbtn == input_button)
    {
        font_idx = 2;
        /* (the caret's off half is a space, not nothing: in the Molten look an empty line drew no text, and the
           typing line's lit bar went with it, so the World List's chat line flashed red with the caret) */
        snprintf(text, sizeof(text), "%s%s", gbtn->content.str, ((LbTimerClock() / 200) & 1) ? "_" : " ");
    } else if (gbtn->content.str == wl_server)
    {
        /* the hub's address, and whether the World List reached it */
        const int state = wnet_menu_state();
        font_idx = (state == 1) ? 1 : 3;
        snprintf(text, sizeof(text), "%s%s", gbtn->content.str, (state == 1) ? "" : (state == 0) ? world_text("  (connecting...)") : world_text("  (can't reach)"));
    } else if (gbtn->content.str[0] == '\0')
    {
        font_idx = 3;
        snprintf(text, sizeof(text), "%s", (gbtn->content.str == wl_direct) ? world_text("IP:port") : world_text("your name"));
    } else
    {
        snprintf(text, sizeof(text), "%s", gbtn->content.str);
    }
    /* a long line shows its end, where the typing is */
    const size_t keep = (gbtn->content.str == wl_direct) ? 36 : (gbtn->content.str == wl_server) ? 44 : 22;
    const size_t len = strlen(text);
    frontnet_draw_scroll_selection_box(gbtn, font_idx, (len > keep) ? text + (len - keep) : text);
}

static void wl_draw_direct_label(struct GuiButton *gbtn)
{
    wl_draw_box_label(gbtn, world_text("Direct IP:"));
}

/** The Direct IP box's address without the spaces round it ("" for none). */
static const char *wl_direct_address(void)
{
    static char a[sizeof(wl_direct)];
    const char *p = wl_direct;
    while (*p == ' ')
        p++;
    snprintf(a, sizeof(a), "%s", p);
    for (size_t n = strlen(a); (n > 0) && (a[n - 1] == ' '); n--)
        a[n - 1] = '\0';
    return a;
}

static void wl_direct_done(struct GuiButton *gbtn)
{
    snprintf(wl_direct, sizeof(wl_direct), "%s", wl_direct_address());
}

/** Connect and Add World: there is an address to use. */
static void wl_direct_maintain(struct GuiButton *gbtn)
{
    if (wl_direct_address()[0] != '\0')
        gbtn->flags |= LbBtnF_Enabled;
    else
        gbtn->flags &= ~LbBtnF_Enabled;
}

static void wl_action_button(struct GuiButton *gbtn, const char *label)
{
    if (front_main_modern())
    {
        frontend_draw_button(gbtn, 0, label, Lb_TEXT_HALIGN_CENTER);
        return;
    }
    const int state = !(gbtn->flags & LbBtnF_Enabled) ? UmS_Off : gbtn->button_state_left_pressed ? UmS_Down :
        (gbtn->flags & LbBtnF_MouseOver) ? UmS_Hot : UmS_Normal;
    const float x = (float)gbtn->scr_pos_x, y = (float)gbtn->scr_pos_y, h = (float)gbtn->height;
    const unsigned short flags = RendererGetDrawFlags();
    RendererSetDrawFlags(0);
    cgf_button(x, y, x + (float)gbtn->width, y + h, state, h * 0.56f, label);
    RendererSetDrawFlags(flags);
}

static void wl_draw_connect(struct GuiButton *gbtn)
{
    wl_action_button(gbtn, world_text("Connect"));
}

/** Connect: joins the address in the Direct IP box (port 5556 when it gives none). */
static void wl_connect_click(struct GuiButton *gbtn)
{
    char address[sizeof(wl_direct)];
    snprintf(address, sizeof(address), "%s", wl_direct_address());
    if (address[0] == '\0')
        return;
    if (game_is_busy_doing_gui_string_input())
        kill_button_area_input();
    wl_join_plain = true;
    wl_join(address);
}

static void wl_draw_add(struct GuiButton *gbtn)
{
    wl_action_button(gbtn, world_text("Add World"));
}

/** Add World: the address in the Direct IP box stays in the list (the save folder's favourite_worlds.txt), chosen; a
 *  world already there is chosen. */
static void wl_add_click(struct GuiButton *gbtn)
{
    if (wl_direct_address()[0] == '\0')
        return;
    if (game_is_busy_doing_gui_string_input())
        kill_button_area_input();
    const int fav = wnet_menu_favourite_add(wl_direct_address());
    for (int i = 0; (i < wnet_menu_server_count()) && (fav > 0); i++)
    {
        if (wnet_menu_server(i)->fav != fav)
            continue;
        wl_choose_row(i);
        if (i < wl_scroll)
            wl_scroll = i;
        else if (i >= wl_scroll + WL_ROWS)
            wl_scroll = i - WL_ROWS + 1;
        break;
    }
}

static void wl_draw_delete(struct GuiButton *gbtn)
{
    wl_action_button(gbtn, world_text("Delete"));
}

/** Delete: the chosen world leaves the list - only one the player added (the user: "delete only manually added
 *  Worlds"). */
static void wl_delete_click(struct GuiButton *gbtn)
{
    const struct WnetServer *sv = wnet_menu_server(wl_selected);
    if ((sv == NULL) || (sv->fav <= 0))
        return;
    wnet_menu_favourite_remove(sv->fav);
    wl_selected = -1;
    wl_selected_key[0] = '\0';
}

static void wl_delete_maintain(struct GuiButton *gbtn)
{
    const struct WnetServer *sv = wnet_menu_server(wl_selected);
    if ((sv != NULL) && (sv->fav > 0))
        gbtn->flags |= LbBtnF_Enabled;
    else
        gbtn->flags &= ~LbBtnF_Enabled;
}

static void wl_draw_join(struct GuiButton *gbtn)
{
    wl_action_button(gbtn, world_text("Join"));
}

static void wl_join_click(struct GuiButton *gbtn)
{
    if (wl_selected >= 0)
        wl_join_server(wl_selected);
}

static void wl_join_maintain(struct GuiButton *gbtn)
{
    if (wl_selected >= 0)
        gbtn->flags |= LbBtnF_Enabled;
    else
        gbtn->flags &= ~LbBtnF_Enabled;
}

static void wl_draw_refresh(struct GuiButton *gbtn)
{
    wl_action_button(gbtn, world_text("Refresh"));
}

static void wl_refresh_click(struct GuiButton *gbtn)
{
    wnet_menu_refresh();
}

static void wl_draw_back(struct GuiButton *gbtn)
{
    wl_action_button(gbtn, world_text("Back"));
}

/* (laid out on 800x600 since 2026-12-05: see WL_ROWS; the chat's room went to the list on 2026-12-07) */
static struct GuiButtonInit wl_buttons[] = {
  { LbBtnT_NormalBtn,   BID_MENU_TITLE, 0, 0, NULL,           NULL, NULL,                 0, 999,   4, 999,   4, 371,  46, wl_draw_title,          0, GUIStr_Empty, 0, {1},  0, wl_title_maintain },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, NULL,           NULL, NULL,                 0,  14,  54,  14,  54,  66,  24, wl_draw_server_label,   0, GUIStr_Empty, 0, {0},  0, NULL },
  { LbBtnT_EditBox,     BID_DEFAULT,    0, 0, wl_server_done, NULL, frontend_over_button, 0,  82,  54,  82,  54, 420,  24, wl_draw_entry,          0, GUIStr_Empty, 0, {.str = wl_server}, sizeof(wl_server) - 1, NULL },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, NULL,           NULL, NULL,                 0, 516,  54, 516,  54,  56,  24, wl_draw_name_label,     0, GUIStr_Empty, 0, {0},  0, NULL },
  { LbBtnT_EditBox,     BID_DEFAULT,    0, 0, wl_name_done,   NULL, frontend_over_button, 0, 574,  54, 574,  54, 212,  24, wl_draw_entry,          0, GUIStr_Empty, 0, {.str = wl_name}, sizeof(wl_name) - 1, NULL },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, NULL,           NULL, NULL,                 0,  10,  82,  10,  82, 750, 376, frontnet_draw_lobby_panel, 0, GUIStr_Empty, 0, {0},  0, NULL },
  { LbBtnT_HoldableBtn, BID_DEFAULT,    0, 0, wl_up,          NULL, frontend_over_button, 0, 760,  81, 760,  81,  26,  14, frontend_draw_slider_button, 0, GUIStr_Empty, 0, {17}, 0, wl_up_maintain },
  { LbBtnT_HoldableBtn, BID_DEFAULT,    0, 0, wl_down,        NULL, frontend_over_button, 0, 760, 444, 760, 444,  26,  14, frontend_draw_slider_button, 0, GUIStr_Empty, 0, {18}, 0, wl_down_maintain },
  { LbBtnT_DraggableBtn,BID_DEFAULT,    0, 0, wl_scroll_drag, NULL, NULL,                 0, 764,  95, 764,  95,  20, 349, wl_scroll_draw,         0, GUIStr_Empty, 0, {0},  0, NULL },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, NULL,           NULL, NULL,                 0,  22,  85,  22,  85, 726,  21, wl_draw_header,         0, GUIStr_Empty, 0, {0},  0, NULL },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, wl_row_click,   NULL, frontend_over_button, 0,  22, 107,  22, 107, 726,  22, wl_row_draw,            0, GUIStr_Empty, 0, {38}, 0, wl_row_maintain },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, wl_row_click,   NULL, frontend_over_button, 0,  22, 130,  22, 130, 726,  22, wl_row_draw,            0, GUIStr_Empty, 0, {39}, 0, wl_row_maintain },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, wl_row_click,   NULL, frontend_over_button, 0,  22, 153,  22, 153, 726,  22, wl_row_draw,            0, GUIStr_Empty, 0, {40}, 0, wl_row_maintain },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, wl_row_click,   NULL, frontend_over_button, 0,  22, 176,  22, 176, 726,  22, wl_row_draw,            0, GUIStr_Empty, 0, {41}, 0, wl_row_maintain },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, wl_row_click,   NULL, frontend_over_button, 0,  22, 199,  22, 199, 726,  22, wl_row_draw,            0, GUIStr_Empty, 0, {42}, 0, wl_row_maintain },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, wl_row_click,   NULL, frontend_over_button, 0,  22, 222,  22, 222, 726,  22, wl_row_draw,            0, GUIStr_Empty, 0, {43}, 0, wl_row_maintain },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, wl_row_click,   NULL, frontend_over_button, 0,  22, 245,  22, 245, 726,  22, wl_row_draw,            0, GUIStr_Empty, 0, {44}, 0, wl_row_maintain },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, wl_row_click,   NULL, frontend_over_button, 0,  22, 268,  22, 268, 726,  22, wl_row_draw,            0, GUIStr_Empty, 0, {45}, 0, wl_row_maintain },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, wl_row_click,   NULL, frontend_over_button, 0,  22, 291,  22, 291, 726,  22, wl_row_draw,            0, GUIStr_Empty, 0, {46}, 0, wl_row_maintain },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, wl_row_click,   NULL, frontend_over_button, 0,  22, 314,  22, 314, 726,  22, wl_row_draw,            0, GUIStr_Empty, 0, {47}, 0, wl_row_maintain },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, wl_row_click,   NULL, frontend_over_button, 0,  22, 337,  22, 337, 726,  22, wl_row_draw,            0, GUIStr_Empty, 0, {48}, 0, wl_row_maintain },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, wl_row_click,   NULL, frontend_over_button, 0,  22, 360,  22, 360, 726,  22, wl_row_draw,            0, GUIStr_Empty, 0, {49}, 0, wl_row_maintain },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, wl_row_click,   NULL, frontend_over_button, 0,  22, 383,  22, 383, 726,  22, wl_row_draw,            0, GUIStr_Empty, 0, {50}, 0, wl_row_maintain },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, wl_row_click,   NULL, frontend_over_button, 0,  22, 406,  22, 406, 726,  22, wl_row_draw,            0, GUIStr_Empty, 0, {51}, 0, wl_row_maintain },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, wl_row_click,   NULL, frontend_over_button, 0,  22, 429,  22, 429, 726,  22, wl_row_draw,            0, GUIStr_Empty, 0, {52}, 0, wl_row_maintain },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, NULL,           NULL, NULL,                 0,  14, 484,  14, 484, 106,  26, wl_draw_direct_label,   0, GUIStr_Empty, 0, {0},  0, NULL },
  { LbBtnT_EditBox,     BID_DEFAULT,    0, 0, wl_direct_done, NULL, frontend_over_button, 0, 122, 484, 122, 484, 342,  26, wl_draw_entry,          0, GUIStr_Empty, 0, {.str = wl_direct}, sizeof(wl_direct) - 1, NULL },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, wl_connect_click, NULL, frontend_over_button, 0, 476, 482, 476, 482, 150, 30, wl_draw_connect,      0, GUIStr_Empty, 0, {2},  0, wl_direct_maintain },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, wl_add_click,   NULL, frontend_over_button, 0, 636, 482, 636, 482, 150,  30, wl_draw_add,            0, GUIStr_Empty, 0, {4},  0, wl_direct_maintain },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, wl_join_click,  NULL, frontend_over_button, 0,  14, 534,  14, 534, 184,  46, wl_draw_join,           0, GUIStr_Empty, 0, {5},  0, wl_join_maintain },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, wl_refresh_click,NULL, frontend_over_button, 0, 210, 534, 210, 534, 184,  46, wl_draw_refresh,        0, GUIStr_Empty, 0, {7},  0, NULL },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, wl_delete_click,NULL, frontend_over_button, 0, 406, 534, 406, 534, 184,  46, wl_draw_delete,         0, GUIStr_Empty, 0, {3},  0, wl_delete_maintain },
  { LbBtnT_NormalBtn,   BID_DEFAULT,    0, 0, frontend_change_state, NULL, frontend_over_button, FeSt_ENDLESS_MENU, 602, 534, 602, 534, 184, 46, wl_draw_back, 0, GUIStr_Empty, 0, {6}, 0, NULL },
  {-1, BID_DEFAULT, 0, 0, NULL, NULL, NULL, 0, 0, 0, 0, 0, 0, 0, NULL, 0, GUIStr_Empty, 0, {0}, 0, NULL },
};

struct GuiMenu world_list_menu =
 { GMnu_FEWORLD_LIST, 0, 1, wl_buttons, POS_SCRCTR, POS_SCRCTR, 800, 600, NULL, 0, NULL, NULL, 0, 0, 0,};

/* "Join <name> to party?": opened over the World List while an invite waits for this player's answer, on the error
   box's scroll (it takes all the clicks until answered). Escape refuses. */
static void wp_answer(TbBool accept)
{
    wnet_menu_party_answer(accept);
    if (menu_id_to_number(GMnu_FEPARTY_INVITE) >= 0)
        turn_off_menu(GMnu_FEPARTY_INVITE);
}

static void wp_accept(struct GuiButton *gbtn)
{
    wp_answer(true);
}

static void wp_refuse(struct GuiButton *gbtn)
{
    wp_answer(false);
}

static void wp_draw_accept(struct GuiButton *gbtn)
{
    frontend_draw_button(gbtn, 0, world_text("Accept"), Lb_TEXT_HALIGN_CENTER);
}

static void wp_draw_refuse(struct GuiButton *gbtn)
{
    frontend_draw_button(gbtn, 0, world_text("Refuse"), Lb_TEXT_HALIGN_CENTER);
}

static void wp_maintain(struct GuiButton *gbtn)
{
    if (is_key_pressed(KC_ESCAPE, KMod_DONTCARE))
    {
        clear_key_pressed(KC_ESCAPE);
        wp_answer(false);
    }
}

static struct GuiButtonInit world_party_buttons[] = {
  { LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, NULL,      NULL, NULL,                 0, 999, 172, 999, 172, 450, 136, frontend_draw_error_text_box, 0, GUIStr_Empty, 0, {.str = wp_text}, 0, wp_maintain },
  { LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, wp_accept, NULL, frontend_over_button, 0, 110, 258, 110, 258, 204,  38, wp_draw_accept, 0, GUIStr_Empty, 0, {8}, 0, NULL },
  { LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, wp_refuse, NULL, frontend_over_button, 0, 326, 258, 326, 258, 204,  38, wp_draw_refuse, 0, GUIStr_Empty, 0, {9}, 0, NULL },
  {-1, BID_DEFAULT, 0, 0, NULL, NULL, NULL, 0, 0, 0, 0, 0, 0, 0, NULL, 0, GUIStr_Empty, 0, {0}, 0, NULL },
};

struct GuiMenu world_party_menu =
 { GMnu_FEPARTY_INVITE, 0, 1, world_party_buttons, POS_SCRCTR, POS_SCRCTR, 640, 480, NULL, 0, NULL, NULL, 0, 1, 0,};

/* the password box (see wpw_open) */
static void wpw_join_now(void)
{
    char addr[sizeof(wpw_addr)];
    snprintf(addr, sizeof(addr), "%s", wpw_addr);
    snprintf(net_join_password, sizeof(net_join_password), "%s", wpw_password);
    const uint64_t party = wpw_party;
    wpw_close();
    SYNCLOG("World list: joining %s with a password", addr);
    wpw_retry = true;
    const TbBool plain = wl_join_plain;
    wl_join_plain = false;
    net_party_key = party;
    wl_join(addr);
    wl_join_plain = plain;
}

static void wpw_join_click(struct GuiButton *gbtn)
{
    if (wpw_password[0] != '\0')
        wpw_join_due = true; /* (next frame: the join changes the screens under the button) */
}

static void wpw_cancel(struct GuiButton *gbtn)
{
    SYNCLOG("World list: the password box cancelled");
    wpw_close();
}

static void wpw_draw_join(struct GuiButton *gbtn)
{
    frontend_draw_button(gbtn, 0, world_text("Join"), Lb_TEXT_HALIGN_CENTER);
}

static void wpw_draw_cancel(struct GuiButton *gbtn)
{
    frontend_draw_button(gbtn, 0, world_text("Cancel"), Lb_TEXT_HALIGN_CENTER);
}

/** The password's line: a star a letter (what is typed shows only as stars), with the caret while typing. */
static void wpw_draw_entry(struct GuiButton *gbtn)
{
    char text[WORLD_ONLINE_PASSWORD_MAX + 128];
    const size_t n = min(strlen(wpw_password), (size_t)WORLD_ONLINE_PASSWORD_MAX);
    int font_idx = 1;
    memset(text, '*', n);
    text[n] = '\0';
    if (gbtn == input_button)
    {
        font_idx = 2;
        snprintf(text + n, sizeof(text) - n, "%s", ((LbTimerClock() / 200) & 1) ? "_" : " ");
    } else if (n == 0)
    {
        font_idx = 3;
#ifdef KFX_ANDROID
        snprintf(text, sizeof(text), "%s", world_text("tap to type the password"));
#else
        snprintf(text, sizeof(text), "%s", world_text("type the password"));
#endif
    }
    frontnet_draw_scroll_selection_box(gbtn, font_idx, text);
}

static void wpw_entry_maintain(struct GuiButton *gbtn)
{
    if (wpw_focus_due)
    {
        wpw_focus_due = false;
        input_button = gbtn;
        LbStartTextInput();
        setup_input_field(gbtn, NULL);
    }
}

static void wpw_join_maintain(struct GuiButton *gbtn)
{
    if (wpw_password[0] != '\0')
        gbtn->flags |= LbBtnF_Enabled;
    else
        gbtn->flags &= ~LbBtnF_Enabled;
}

static void wpw_maintain(struct GuiButton *gbtn)
{
    if (wpw_join_due)
    {
        wpw_join_due = false;
        wpw_join_now();
        return;
    }
    if ((input_button == NULL) && is_key_pressed(KC_ESCAPE, KMod_DONTCARE))
    {
        clear_key_pressed(KC_ESCAPE);
        wpw_cancel(gbtn);
    }
}

static struct GuiButtonInit world_password_buttons[] = {
  { LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, NULL,           NULL, NULL,                 0, 999,  90, 999,  90, 450, 176, frontend_draw_error_text_box, 0, GUIStr_Empty, 0, {.str = wpw_text}, 0, wpw_maintain },
  { LbBtnT_EditBox,   BID_DEFAULT, 0, 0, wpw_join_click, NULL, frontend_over_button, 0, 155, 170, 155, 170, 330,  26, wpw_draw_entry, 0, GUIStr_Empty, 0, {.str = wpw_password}, sizeof(wpw_password) - 1, wpw_entry_maintain },
  { LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, wpw_join_click, NULL, frontend_over_button, 0, 110, 214, 110, 214, 204,  38, wpw_draw_join, 0, GUIStr_Empty, 0, {8}, 0, wpw_join_maintain },
  { LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, wpw_cancel,     NULL, frontend_over_button, 0, 326, 214, 326, 214, 204,  38, wpw_draw_cancel, 0, GUIStr_Empty, 0, {9}, 0, NULL },
  {-1, BID_DEFAULT, 0, 0, NULL, NULL, NULL, 0, 0, 0, 0, 0, 0, 0, NULL, 0, GUIStr_Empty, 0, {0}, 0, NULL },
};

struct GuiMenu world_password_menu =
 { GMnu_FEPASSWORD, 0, 1, world_password_buttons, POS_SCRCTR, POS_SCRCTR, 640, 480, NULL, 0, NULL, NULL, 0, 1, 0,};

void world_list_menu_setup(void)
{
    wl_scroll = 0;
    wl_selected = -1;
    wl_selected_key[0] = '\0';
    /* as the stock network screens do: a name of its own for a player who never set one, kept in the settings */
    if ((net_config_info.net_player_name[0] == '\0') || (strcmp(net_config_info.net_player_name, get_string(GUIStr_MnuNoName)) == 0))
    {
        snprintf(net_config_info.net_player_name, sizeof(net_config_info.net_player_name), "Keeper%03d", rand() % NET_DEFAULT_NAME_NUMBER_RANGE);
        save_settings();
    }
    if (net_player_name[0] == '\0')
    {
        snprintf(net_player_name, sizeof(net_player_name), "%s", net_config_info.net_player_name);
        snprintf(tmp_net_player_name, sizeof(tmp_net_player_name), "%s", net_config_info.net_player_name);
    }
    snprintf(wl_name, sizeof(wl_name), "%s", wl_player_name());
    wl_hub_short(wnet_menu_hub(), wl_server, sizeof(wl_server));
    wnet_menu_open(wl_name);
}

void world_list_menu_close(void)
{
    wl_invited[0] = 0;
    dm_follow_world(NULL);
    wl_test_offline = false;
    if (menu_id_to_number(GMnu_FEPARTY_INVITE) >= 0)
        turn_off_menu(GMnu_FEPARTY_INVITE);
    if ((menu_id_to_number(GMnu_FEPASSWORD) >= 0) && !wpw_join_due)
        wpw_close();
    wnet_menu_close();
}

/******************************************************************************/
/* Autosave */

static TbBool wm_autosave_name_matches(const char *textname, const char *prefix)
{
    const size_t np = strlen(prefix);
    if (strncmp(textname, prefix, np) != 0)
        return false;
    const char *day = textname + np;
    const size_t digits = strspn(day, "0123456789");
    if ((digits == 0) || (digits > 4))
        return false;
    const char *suffix = day + digits;
    if (strcmp(suffix, " (auto)") == 0)
        return true;
    /* Only a max-length server copy on day 1000+ needed an extra byte. Accept its old missing ')' too. */
    return (digits == 4) && (np == 19) && (strncmp(prefix, "Server ", 7) == 0) && (prefix[15] == '#')
        && ((strcmp(suffix, "(auto)") == 0) || (strcmp(suffix, " (auto") == 0));
}

/** Keep the usual title wherever it fits. The fourth day digit on a long server title uses the space before '('. */
static TbBool wm_autosave_name(char *name, size_t len, const char *prefix, long day)
{
    if (day < 0)
        day = 0;
    if (day > 9999)
        day = 9999;
    int written = snprintf(name, len, "%s%ld (auto)", prefix, day);
    if ((written >= 0) && ((size_t)written >= len))
        written = snprintf(name, len, "%s%ld(auto)", prefix, day);
    return (written > 0) && ((size_t)written < len);
}

/** The start of a world's autosave names, "<kind> <key> d" (the day and " (auto)" follow): a dedicated server's own
 *  "Server", the player's "Endless", a same-seed world's copy "World" (2026-12-09: "World 12345678#2 d9999 (auto)" is
 *  29 characters, the most a save's name holds; "Endless" would not fit). Keys of 8 characters at most as before. */
static void wm_autosave_prefix(char *buf, size_t len, TbBool server, const char *key)
{
    const TbBool copy = (strchr(key, '#') != NULL);
    snprintf(buf, len, copy ? "%s %.10s d" : "%s %.8s d", server ? "Server" : copy ? "World" : "Endless", key);
}

/** Is a world's key taken: an autosave of it (loadable or not) in the save folder? */
static TbBool wm_key_used(const char *key)
{
    for (int kind = 0; kind < 2; kind++)
    {
        char prefix[SAVE_TEXTNAME_LEN];
        wm_autosave_prefix(prefix, sizeof(prefix), (kind == 0), key);
        for (int i = 0; i < wm_saves_count; i++)
        {
            const struct CatalogueEntry *centry = SaveManager_Entry(wm_saves[i]);
            if ((centry != NULL) && wm_autosave_name_matches(centry->textname, prefix))
                return true;
        }
    }
    return false;
}

/** The newest loadable autosave of a seed (or a world's key), or -1. A dedicated server's own ("Server <seed> d<day>
 *  (auto)") first, else the player's ("Endless <seed> d<day> (auto)"): a server that looked for the player's only lost
 *  its own play at every start (2026-11-09 to 2026-11-10). */
int world_menu_slot_for_seed(const char *seed)
{
    if ((seed == NULL) || (seed[0] == '\0'))
        return -1;
    wm_list_saves();
    for (int kind = (netstate_dedicated() && !builtin_server_child()) ? 0 : 1; kind < 2; kind++)
    {
        char prefix[SAVE_TEXTNAME_LEN];
        wm_autosave_prefix(prefix, sizeof(prefix), (kind == 0), seed);
        for (int i = 0; i < wm_saves_count; i++)
        {
            const struct CatalogueEntry *centry = SaveManager_Entry(wm_saves[i]);
            if ((centry != NULL) && ((centry->flags & CEF_Unloadable) == 0) && wm_autosave_name_matches(centry->textname, prefix))
                return wm_saves[i];
        }
    }
    return -1;
}

/** -loadseed with no save of the seed: a new world with it (the seed is set). Its frontend state. */
int world_menu_new_world_state(void)
{
    if (!change_campaign(CampgnT_Mappack, ENDLESS_MAPPACK_FNAME) || !world_menu_endless_campaign_loaded()
        || (campaign.freeplay_levels_count < 1)
        || (campaign.freeplay_levels[0] <= 0))
    {
        ERRORLOG("Endless Mode: can't load the map pack levels/%s", ENDLESS_MAPPACK_FNAME);
        server_admin_log("error", "The endless map pack levels/%s is missing", ENDLESS_MAPPACK_FNAME);
        return FeSt_MAIN_MENU;
    }
    world_menu_mp_host = false;
    game.selected_level_number = campaign.freeplay_levels[0];
    return FeSt_START_KPRLEVEL;
}

/** save/endless_worlds.txt: the endless saves (slot, seed, day, saved at, name), for keeperserver.exe's world list. */
void world_menu_write_index(void)
{
    wm_list_saves();
    char index_file[300];
    FILE *f = fopen(save_folder_file("endless_worlds.txt", index_file, sizeof(index_file)), "w");
    if (f == NULL)
        return;
    fprintf(f, "# slot\tseed\tday\tsaved (unix time)\tname: written by KeeperFX, read by keeperserver.exe\n");
    for (int i = 0; i < wm_saves_count; i++)
    {
        const struct CatalogueEntry *centry = SaveManager_Entry(wm_saves[i]);
        if (centry == NULL)
            continue;
        char seed[16] = "-";
        long day = 0;
        /* the player's autosaves and a dedicated server's own (their seeds and days too: Keeper Server goes by them) */
        if ((sscanf(centry->textname, "Endless %15s d%ld", seed, &day) < 1) && (sscanf(centry->textname, "Server %15s d%ld", seed, &day) < 1) &&
            ((sscanf(centry->textname, "World %15s d%ld", seed, &day) < 1) || (strchr(seed, '#') == NULL)))
            snprintf(seed, sizeof(seed), "-"); /* (a same-seed world's key "<seed>#<c>" is its -loadseed, 2026-12-09) */
        fprintf(f, "%d\t%s\t%ld\t%lld\t%s\n", wm_saves[i], seed, day, (long long)wm_saved_at[wm_saves[i]], centry->textname);
    }
    fclose(f);
}

/* The dawn autosave is written on its own thread (SaveManager_SaveInBackground: built in the turn, it held every
   player's game up for most of a second, 2026-11-13). What is said of it waits here until it is written. */
static struct {
    TbBool pending;
    char why[16];
    char name[SAVE_TEXTNAME_LEN];
    int slot;
} wm_autosave_bg;

static void wm_autosave_said(TbBool saved, const char *why, const char *name, int slot)
{
    if (!saved)
    {
        WARNLOG("Endless Mode: autosave (%s) to slot %d failed", why, slot);
        server_admin_log("error", "Saving the world (%s) to slot %d failed", why, slot);
        return;
    }
    SaveManager_SetWorldSlot(slot);
    wm_listed = false;
    SYNCLOG("Endless Mode: autosaved (%s) as \"%s\" in slot %d", why, name, slot);
    server_admin_log("save", "The world is saved (%s): \"%s\" in slot %d", why, name, slot);
    if (netstate_dedicated())
        world_menu_write_index();
}

void world_autosave_poll(void)
{
    if (!wm_autosave_bg.pending)
        return;
    const enum SaveBackgroundState state = SaveManager_BackgroundPoll();
    if (state == SBg_Busy)
        return;
    wm_autosave_bg.pending = false;
    wm_autosave_said(state != SBg_Failed, wm_autosave_bg.why, wm_autosave_bg.name, wm_autosave_bg.slot);
}

void world_autosave_finish(void)
{
    if (!wm_autosave_bg.pending)
        return;
    SaveManager_BackgroundWait();
    world_autosave_poll();
}

/** May this autosave be written on its own thread? Only the dawn's and the timed one's: the others come as the world or the game ends,
 *  or at an admin's word, and are done when the call returns. KFX_SAVE_SYNC=1 writes every save in the turn, as
 *  before. */
static TbBool wm_autosave_in_background(const char *why)
{
    static int sync = -1;
    if (sync < 0)
        sync = ((getenv("KFX_SAVE_SYNC") != NULL) && (atoi(getenv("KFX_SAVE_SYNC")) > 0)) ? 1 : 0;
    return !sync && ((strcmp(why, "dawn") == 0) || (strcmp(why, "timed") == 0));
}

/** A whole file, malloc'd (NULL: it can't be read). */
static uint8_t *wm_read_whole(const char *fname, long *len)
{
    *len = 0;
    FILE *f = (fname != NULL) ? fopen(fname, "rb") : NULL;
    if (f == NULL)
        return NULL;
    uint8_t *data = NULL;
    if ((fseek(f, 0, SEEK_END) == 0) && ((*len = ftell(f)) > 0) && (fseek(f, 0, SEEK_SET) == 0))
    {
        data = (uint8_t *)malloc((size_t)*len);
        if ((data != NULL) && (fread(data, 1, (size_t)*len, f) != (size_t)*len))
        {
            free(data);
            data = NULL;
        }
    }
    fclose(f);
    return data;
}

/** Test hook KFX_SAVE_BGCHECK=1: the autosave just begun on its own thread is waited for, the same moment is saved
 *  again in the turn, as every save was before, and the two files are compared byte for byte. */
static void wm_autosave_check(int slot)
{
    static int check = -1;
    if (check < 0)
        check = ((getenv("KFX_SAVE_BGCHECK") != NULL) && (atoi(getenv("KFX_SAVE_BGCHECK")) > 0)) ? 1 : 0;
    if (!check)
        return;
    SaveManager_BackgroundWait();
    long alen = 0, blen = 0;
    uint8_t *a = wm_read_whole(prepare_file_fmtpath(FGrp_Save, WM_SAVE_FNAME, slot), &alen);
    const TbBool saved = SaveManager_Save(slot);
    uint8_t *b = wm_read_whole(prepare_file_fmtpath(FGrp_Save, WM_SAVE_FNAME, slot), &blen);
    long differ = -1;
    for (long i = 0; (i < alen) && (i < blen) && (differ < 0); i++)
        if (a[i] != b[i])
            differ = i;
    if ((a == NULL) || (b == NULL) || !saved)
        SYNCLOG("Save check: slot %d could not be compared (on its own thread %ld bytes, in the turn %ld bytes%s)", slot, alen,
            blen, saved ? "" : ", which failed");
    else if ((differ < 0) && (alen == blen))
        SYNCLOG("Save check: slot %d written on its own thread and written in the turn are the same file, byte for byte "
            "(%ld bytes)", slot, alen);
    else
        SYNCLOG("Save check: slot %d DIFFERS: on its own thread %ld bytes, in the turn %ld bytes, first difference at "
            "byte %ld", slot, alen, blen, differ);
    free(a);
    free(b);
}

/** Only the loaded slot or a slot successfully written by this run can belong to it. Validate the on-disk
 *  campaign, key and server role before reuse. Never guess between duplicates by title or overwrite a manual save. */
static int wm_autosave_slot(const char *prefix)
{
    struct CatalogueEntry entry = {0};
    const int own = SaveManager_ReadWorldSlot(&entry);
    if ((own >= 0) && wm_is_endless_fname(entry.campaign_fname) && wm_autosave_name_matches(entry.textname, prefix))
        return own;

    SaveManager_LoadCatalogue();
    return wm_free_slot();
}

void world_autosave(const char *why)
{
    const int64_t began = get_time_tick_ns();
    world_autosave_finish(); /* (the last one, if it is still being written: this one comes after it) */
    if (dm_match_active())
        return; /* DM: no autosave in the first version; never mixed into the Endless world list */
    if (!world_mode_active() || !world_menu_endless_campaign_loaded() || replay.load_enable)
        return;
    if (dm_match_result() >= DmO_Won)
        return;
    if (world_attract_active())
        return; /* the launcher's background keeps nothing */
    /* a network game: only the host keeps the run (every machine shares the save folder when tested on one PC) */
    if (network_is_active() && !network_is_host())
        return;
    /* the run's keeper: this machine's, or its owner's on a built-in server (Option B) */
    const int owner = builtin_server_owner_user();
    /* During shutdown the owner's connection may already have released its seat. */
    struct PlayerInfo *player = (owner < 0) ? get_my_player() :
        (user_present((NetUserId)owner) ? get_user_player((NetUserId)owner) : INVALID_PLAYER);
    if (!player_invalid(player) && (player->victory_state == VicS_LostLevel) && !world_rules_shared())
        return; /* a lost single-player run; a defeated host still keeps the others' world (audit 2026-11-09) */
    const char *key = world_key_text(); /* (the seed, or a same-seed world's "<seed>#<c>") */
    char prefix[SAVE_TEXTNAME_LEN];
    char name[SAVE_TEXTNAME_LEN];
    /* a dedicated server's saves have their own name: the player's Continue leaves them alone (a built-in server's are
       single player's: Option B) */
    wm_autosave_prefix(prefix, sizeof(prefix), netstate_dedicated() && !builtin_server_child(), key);
    const int slot = wm_autosave_slot(prefix);
    if (!wm_autosave_name(name, sizeof(name), prefix, world_day_number()) || (slot < 0) || !SaveManager_FillSlot(slot, name))
    {
        wm_autosave_said(false, why, name, slot);
        return;
    }
    world_ruletest_autosave(slot, why); /* (test hook KFX_RULETEST=save: what the save holds) */
    if (wm_autosave_in_background(why) && SaveManager_SaveInBackground(slot))
    {
        wm_autosave_bg.pending = true;
        snprintf(wm_autosave_bg.why, sizeof(wm_autosave_bg.why), "%s", why);
        snprintf(wm_autosave_bg.name, sizeof(wm_autosave_bg.name), "%s", name);
        wm_autosave_bg.slot = slot;
        SYNCLOG("Endless Mode: autosave (%s) to slot %d is being written on its own thread; it held the game %.1f ms", why,
            slot, (double)(get_time_tick_ns() - began) / 1e6);
        wm_autosave_check(slot);
        return; /* (world_autosave_poll says how it went, a second or so from now) */
    }
    wm_autosave_said(SaveManager_Save(slot), why, name, slot);
}

/******************************************************************************/
#ifdef __cplusplus
}
#endif

/******************************************************************************/
/* Start again (2026-11-08): 5 seconds after this machine's keeper is defeated in an endless world, a box asks
   "Start again" (the seat is freed and the player gets a new start dungeon at the next spawn point: the start's gold
   and kit, level 1) or "Quit". The request goes to the server as a packet; the box comes back if nothing happened
   after a while (no place for a new start, a lost packet). */
#define WR_PROMPT_MS 5000   /* after the defeat */
#define WR_RETRY_MS 15000   /* asked again when the keeper hasn't started again by then */
static Uint64 wr_defeat_seen = 0;   /* when this machine saw its keeper defeated (0: it isn't) */
static Uint64 wr_asked_at = 0;      /* when "Start again" was clicked (0: not yet) */
static TbBool wr_shown = false;     /* the box was shown for this defeat */
static Uint64 wr_camera_until = 0;  /* started again: the camera goes to the new heart once it is here (until then) */
/* The full-screen Endless screens (not GUI menus, so the defeat's menus-off cue leaves them) go when the keeper is
   defeated: a defeated keeper's inputs stop before theirs and the game skips draw_gui while one is open, so the
   Upgrades or Social screen froze and hid the "Start again" box (audit 2026-12-16 UI-1) */
static void wr_close_screens(void)
{
    world_pentagram_screen_close();
    world_social_screen_close();
    world_keeper_panel_close();
    world_inventory_close();
}
static char wr_title[128];
static char wr_again[128];
static char wr_quit_text[128];

static void wr_start_again(struct GuiButton *gbtn)
{
    (void)gbtn;
    struct PlayerInfo *player = get_my_player();
    SYNCLOG("World: this keeper asks to start again");
    wr_asked_at = SDL_GetTicks();
    set_players_packet_action(player, PckA_WorldRespawn, 0, 0, 0, 0);
}

static void wr_quit(struct GuiButton *gbtn)
{
    SYNCLOG("World: this defeated keeper quits");
    gui_quit_game(gbtn);
}

static struct GuiButtonInit world_respawn_buttons[] = {
  {LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, NULL,           NULL, NULL, 0, 999, 12, 999, 12, 260, 32, gui_area_text, 2, GUIStr_Empty, 0, {.str = wr_title},     0, NULL },
  {LbBtnT_NormalBtn, BID_DEFAULT, 0, 1, wr_start_again, NULL, NULL, 0,  18, 58,  18, 58, 140, 32, gui_area_text, 1, GUIStr_Empty, 0, {.str = wr_again},     0, NULL },
  {LbBtnT_NormalBtn, BID_DEFAULT, 0, 1, wr_quit,        NULL, NULL, 0, 172, 58, 172, 58, 110, 32, gui_area_text, 1, GUIStr_Empty, 0, {.str = wr_quit_text}, 0, NULL },
  {              -1, BID_DEFAULT, 0, 0, NULL,           NULL, NULL, 0,   0,  0,   0,  0,   0,  0, NULL,          0, 0,            0, {0},                 0, NULL },
};

struct GuiMenu world_respawn_menu =
 { GMnu_WORLD_RESPAWN, 0, 1, world_respawn_buttons, POS_GAMECTR, POS_GAMECTR, 300, 104, gui_pretty_background, 0, NULL, NULL, 0, 1, 0,};

/* !delete dungeon (party dungeons, the user, 2026-11-10): typed in the chat of an online endless world, it opens this
   box here (the line isn't sent); Yes sends the request to the server as a packet, which deletes the dungeon this
   player plays (solo or co-op: its ground is made again) and sends the player back to the World List. */
static char wd_title[128];
static char wd_yes[128];
static char wd_no[128];

static Uint64 wd_asked_at = 0; /* when this player said Yes (0: not) */

TbBool world_delete_just_asked(void)
{
    const TbBool asked = (wd_asked_at != 0) && (SDL_GetTicks() - wd_asked_at < 30000);
    wd_asked_at = 0;
    return asked;
}

static void wd_yes_click(struct GuiButton *gbtn)
{
    (void)gbtn;
    SYNCLOG("World: this player deletes its dungeon");
    wd_asked_at = SDL_GetTicks();
    turn_off_menu(GMnu_WORLD_DELETE);
    set_players_packet_action(get_my_player(), PckA_WorldDelete, 0, 0, 0, 0);
    if (chat_box_active() && !hh_shared(my_player_number))
        chat_box_add(-1, world_text("Deleting your dungeon..."));
}

static void wd_no_click(struct GuiButton *gbtn)
{
    (void)gbtn;
    turn_off_menu(GMnu_WORLD_DELETE);
}

static struct GuiButtonInit world_delete_buttons[] = {
  {LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, NULL,         NULL, NULL, 0, 999, 12, 999, 12, 260, 32, gui_area_text, 2, GUIStr_Empty, 0, {.str = wd_title}, 0, NULL },
  {LbBtnT_NormalBtn, BID_DEFAULT, 0, 1, wd_yes_click, NULL, NULL, 0,  30, 58,  30, 58, 110, 32, gui_area_text, 1, GUIStr_Empty, 0, {.str = wd_yes},   0, NULL },
  {LbBtnT_NormalBtn, BID_DEFAULT, 0, 1, wd_no_click,  NULL, NULL, 0, 160, 58, 160, 58, 110, 32, gui_area_text, 1, GUIStr_Empty, 0, {.str = wd_no},    0, NULL },
  {              -1, BID_DEFAULT, 0, 0, NULL,         NULL, NULL, 0,   0,  0,   0,  0,   0,  0, NULL,          0, 0,            0, {0},              0, NULL },
};

struct GuiMenu world_delete_menu =
 { GMnu_WORLD_DELETE, 0, 1, world_delete_buttons, POS_GAMECTR, POS_GAMECTR, 300, 104, gui_pretty_background, 0, NULL, NULL, 0, 1, 0,};

TbBool world_delete_command(const char *text)
{
    if ((text == NULL) || !world_mode_active() || ((text[0] != '!') && (text[0] != '/')))
        return false;
    const char *s = text + 1;
    while (*s == ' ')
        s++;
    if (strncasecmp(s, "delete", 6) != 0)
        return false;
    s += 6;
    while (*s == ' ')
        s++;
    if (strncasecmp(s, "dungeon", 7) != 0)
        return false;
    s += 7;
    while (*s == ' ')
        s++;
    if (*s != '\0')
        return false;
    if (hh_guest(get_local_user())) {
        show_onscreen_msg(4 * turns_per_second, "%s", world_text("Hellhound active. You share one dungeon."));
        return true;
    }
    if (!world_rule_seats()) /* (D6, a rule) */
    {
        const char *say = world_text("!delete dungeon works when you play in someone's world (a server), not in your own.");
        if (chat_box_active())
            chat_box_add(-1, say);
        else
            message_add(MsgType_Blank, 0, say);
        return true;
    }
    SYNCLOG("World: !delete dungeon: asking first");
    if (chat_box_active())
        chat_box_add(-1, world_text("!delete dungeon: the dungeon you play goes for good, and its ground is made again."));
    if (get_local_view_type() == PVT_MapScreen)
        zoom_from_parchment_map(); /* the box's buttons get no clicks on the full-screen map */
    snprintf(wd_title, sizeof(wd_title), "%s", world_text("Are you sure?"));
    snprintf(wd_yes, sizeof(wd_yes), "%s", world_text("Yes"));
    snprintf(wd_no, sizeof(wd_no), "%s", world_text("No"));
    turn_on_menu(GMnu_WORLD_DELETE);
    return true;
}

static void wd_yes_click(struct GuiButton *gbtn);

void world_respawn_prompt_turn(void)
{
    if (dm_match_active())
        return;
    if (!world_mode_active() || netstate_dedicated() || replay.load_enable || observer_is_active())
        return;
    {
        /* test hook KFX_WORLD_DELETEYES=<ms>: !delete dungeon's box answers Yes itself that long after it came up */
        static Uint64 delete_box_at = 0;
        const char *yes_ms = getenv("KFX_WORLD_DELETEYES");
        if ((yes_ms != NULL) && menu_is_active(GMnu_WORLD_DELETE))
        {
            if (delete_box_at == 0)
                delete_box_at = SDL_GetTicks();
            else if (SDL_GetTicks() - delete_box_at >= (Uint64)atoi(yes_ms))
            {
                SYNCLOG("World test: !delete dungeon's Yes clicks itself");
                delete_box_at = 0;
                wd_yes_click(NULL);
            }
        }
    }
    struct PlayerInfo *player = get_my_player();
    {
        /* test hook KFX_WORLD_QUITAFTER=<s>: this client leaves the world (as the Quit button) that long after its keeper
           is in it; <s>r (2026-12-07): every world it comes into, not only the first (returns to the menu) */
        static Uint64 quit_from = 0, quit_seen = 0;
        static TbBool quit_done = false;
        const char *quit_after = getenv("KFX_WORLD_QUITAFTER");
        if ((quit_after != NULL) && !quit_done && player_exists(player) && (player->victory_state != VicS_LostLevel))
        {
            const Uint64 now = SDL_GetTicks();
            if ((quit_from != 0) && (now - quit_seen > 3000))
                quit_from = 0; /* (a while away: another world, its own count) */
            quit_seen = now;
            if (quit_from == 0)
                quit_from = now;
            else if (now - quit_from >= (Uint64)atoi(quit_after) * 1000)
            {
                quit_done = (strchr(quit_after, 'r') == NULL);
                quit_from = 0;
                SYNCLOG("World test: this client leaves the world");
                gui_quit_game(NULL);
                return;
            }
        }
    }
    const TbBool lost = player_exists(player) && (player->victory_state == VicS_LostLevel);
    const Uint64 now = SDL_GetTicks();
    if (!lost)
    {
        if (wr_defeat_seen != 0)
        {
            /* started again (or a load): the box goes, the panel comes back */
            if (menu_is_active(GMnu_WORLD_RESPAWN))
                turn_off_menu(GMnu_WORLD_RESPAWN);
            if (wr_shown)
            {
                SYNCLOG("World: this keeper has started again");
                set_gui_visible(true);
                turn_off_all_panel_menus(); /* the lost player's spell panel goes */
                turn_on_menu(GMnu_MAIN);
                turn_on_menu(GMnu_ROOM);
                wr_camera_until = now + 10000;
            }
        }
        wr_defeat_seen = 0;
        wr_asked_at = 0;
        wr_shown = false;
        /* the new heart may come a turn or two after the news (a thin client): the camera goes when it is here */
        if ((wr_camera_until != 0) && ((now > wr_camera_until) || world_local_camera_to_heart()))
            wr_camera_until = 0;
        return;
    }
    if (wr_defeat_seen == 0)
    {
        wr_defeat_seen = now;
        wr_close_screens();
    }
    if (menu_is_active(GMnu_WORLD_RESPAWN))
    {
        /* test hook KFX_WORLD_RESPAWN=<ms>: "Start again" clicks itself that long after the box came up */
        static Uint64 shown_at = 0;
        const char *auto_ms = getenv("KFX_WORLD_RESPAWN");
        if (shown_at == 0)
            shown_at = now;
        if ((auto_ms != NULL) && (now - shown_at >= (Uint64)atoi(auto_ms)) && (wr_asked_at == 0))
        {
            SYNCLOG("World test: \"Start again\" clicks itself");
            shown_at = 0;
            turn_off_menu(GMnu_WORLD_RESPAWN);
            wr_start_again(NULL);
        }
        return;
    }
    if (now - wr_defeat_seen < WR_PROMPT_MS)
        return;
    if ((wr_asked_at != 0) && (now - wr_asked_at < WR_RETRY_MS))
        return; /* waiting for the server */
    if (wr_asked_at != 0)
        SYNCLOG("World: still defeated %d s after asking to start again: asking again", (int)((now - wr_asked_at) / 1000));
    else
        SYNCLOG("World: this keeper was defeated: \"Start again\" or \"Quit\"");
    wr_asked_at = 0;
    wr_shown = true;
    /* on the full-screen map the box's buttons get no clicks (a click there zooms): back to the dungeon first */
    if (get_local_view_type() == PVT_MapScreen)
        zoom_from_parchment_map();
    wr_close_screens();
    snprintf(wr_title, sizeof(wr_title), "%s", world_text("You have been defeated"));
    snprintf(wr_again, sizeof(wr_again), "%s", world_text("Start again"));
    snprintf(wr_quit_text, sizeof(wr_quit_text), "%s", world_text("Quit"));
    turn_on_menu(GMnu_WORLD_RESPAWN);
}
/******************************************************************************/
