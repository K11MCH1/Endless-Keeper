/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_online.c
 *     Endless Keeper: the pause menu's Online button (2026-12-07, the user: "We will do hosting like Minecraft. Users
 *     Create/Load their world and advertise being Online through a toggle in the Pause Menu").
 *
 *     The player's own world plays on its built-in server (builtin_server.c), on 127.0.0.1. Online asks that server to
 *     move to the public game port (5556, or the next free of 5556-5559), to be listed on the World List and this
 *     network's lists by the world's name, and to ask the router for the port; Off lets the others go and moves it
 *     back. While Online the world runs on (the pause menu no longer pauses it) and plays by multiplayer's rules.
 *     A world is offline each time it is loaded.
 *
 *     Without a built-in server (it is turned off, or on Android) this game itself opens to the network
 *     (network_open_running_game): that can't be undone while the world plays, so the button then says so.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_text.h"
#include "world_online.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bflib_guibtns.h"
#include "builtin_server.h"
#include "game_legacy.h"
#include "gui_frontmenu.h"
#include "gui_msgs.h"
#include "packets.h"
#include "player_data.h"
#include "scrcapt.h"
#include "net_game.h"
#include "net_state.h"
#include "net_lobby.h"
#include "net_main.h"
#include "replay.h"
#include "world_menu.h"
#include "world_net.h"
#include "world_pages.h"
#include "world_stream.h"
#include "room_data.h"
#include "dungeon_data.h"
#include "frontmenu_ingame_tabs.h"
#include "thing_data.h"
#include "local_camera.h"
#include "post_inc.h"

char world_online_label[40] = "Online: Off";

static TbBool pw_on, pw_on_saved;
static char pw_text[WORLD_ONLINE_PASSWORD_MAX + 1], pw_text_saved[WORLD_ONLINE_PASSWORD_MAX + 1];

/** No built-in server: this game may open its endless world to the network itself */
static TbBool fallback_can_open(void)
{
    return !network_is_active() && world_mode_active() && world_paged;
}

/** No built-in server: this game opened its endless world (it hosts it) */
static TbBool fallback_open(void)
{
    return network_is_active() && network_is_host() && !netstate_dedicated() && !builtin_server_playing()
        && world_mode_active() && world_paged;
}

TbBool world_online_shown(void)
{
    if (replay.load_enable)
        return false;
    return builtin_server_playing() || fallback_can_open() || fallback_open();
}

int world_online_state(void)
{
    if (!world_online_shown())
        return -1;
    if (builtin_server_playing())
    {
        switch (builtin_server_online_state())
        {
        case 2: return 2;
        case 1: case 3: return 1;
        default: return 0;
        }
    }
    return fallback_open() ? 2 : 0;
}

void world_online_click(struct GuiButton *gbtn)
{
    (void)gbtn;
    if (builtin_server_playing())
    {
        const int state = builtin_server_online_state();
        if ((state == 1) || (state == 3))
            return; /* (asked: the server answers at its next turn) */
        builtin_server_online_ask(state == 0, world_menu_playing_name());
        return;
    }
    if (fallback_open())
    {
        message_add(MsgType_Blank, 0, world_text("The world stays online until you leave it."));
        return;
    }
    if (!fallback_can_open())
        return;
    /* the World List and this network's lists show the world by its name (world_list_open) */
    const char *name = world_menu_playing_name();
    if ((name != NULL) && (name[0] != '\0'))
        snprintf(wnet_title, sizeof(wnet_title), "%s", name);
    else if (wnet_title[0] == '\0')
        snprintf(wnet_title, sizeof(wnet_title), "World %s", world_seed_text()); /* (a built-in server's world is listed
                                                                                    so too: not "<player>'s world") */
    if (!network_open_running_game())
        message_add(MsgType_Blank, 0, world_text("The world couldn't go online (is UDP port 5556 in use?)."));
    else
    {
            snprintf(netstate.password, sizeof(netstate.password), "%s", world_online_password_effective());
            wnet_server_set_locked(netstate.password[0] != '\0');
    }
}

/******************************************************************************/
/* The Online password */

TbBool world_online_password_on(void)
{
    return pw_on;
}

const char *world_online_password(void)
{
    return pw_text;
}

const char *world_online_password_effective(void)
{
    return (pw_on && (pw_text[0] != '\0')) ? pw_text : "";
}

void world_online_password_set(TbBool on, const char *text)
{
    pw_on = on;
    snprintf(pw_text, sizeof(pw_text), "%s", (text != NULL) ? text : "");
    SYNCLOG("Online: the password is %s%s", pw_on ? "on" : "off", (pw_on && (pw_text[0] == '\0')) ? " (none typed: anyone may join)" : "");
    /* an open world takes it for the next joins (the players in it stay) */
    if (builtin_server_playing())
        builtin_server_password_ask(world_online_password_effective());
    else if (fallback_open())
    {
            snprintf(netstate.password, sizeof(netstate.password), "%s", world_online_password_effective());
            wnet_server_set_locked(netstate.password[0] != '\0');
    }
}

void world_online_password_load(TbBool on, const char *text)
{
    pw_on = pw_on_saved = on;
    snprintf(pw_text, sizeof(pw_text), "%s", (text != NULL) ? text : "");
    snprintf(pw_text_saved, sizeof(pw_text_saved), "%s", pw_text);
}

TbBool world_online_password_changed(void)
{
    return (pw_on != pw_on_saved) || (strcmp(pw_text, pw_text_saved) != 0);
}

void world_online_password_saved(void)
{
    pw_on_saved = pw_on;
    snprintf(pw_text_saved, sizeof(pw_text_saved), "%s", pw_text);
}

/** The Online label as things stand (world_online_label): the old pause menu's button draws it, the test hook logs it */
static void world_online_label_update(void)
{
    const char *label;
    if (builtin_server_playing())
    {
        switch (builtin_server_online_state())
        {
        case 2:
            label = "Online: On";
            break;
        case 1:
        case 3:
            label = "Online: ...";
            break;
        default:
            label = "Online: Off";
            break;
        }
    } else
    {
        label = fallback_open() ? "Online: On" : "Online: Off";
    }
    snprintf(world_online_label, sizeof(world_online_label), "%s", world_text(label));
}

void world_online_maintain(struct GuiButton *gbtn)
{
    if (!world_online_shown())
    {
        gbtn->flags &= ~(LbBtnF_Visible | LbBtnF_Enabled);
        return;
    }
    /* (Enabled while the server answers too: gui_area_text draws nothing for a disabled button; a click then waits) */
    gbtn->flags |= (LbBtnF_Visible | LbBtnF_Enabled);
    world_online_label_update();
}

/** Test hook KFX_WORLD_ONLINE="<turn><op>,...": at that game turn (or the first one after it), one step a turn: m opens
 *  the pause menu (as Escape does), o clicks its Online button, c closes the pause menu, p a screenshot of the frame
 *  (scrshots/online_<turn>.png), q quits to the main menu. Each turn of this machine's world (world_client_turn).
 *  Since the Game Menu (2026-12-08) m opens it, and offline it pauses the world: no later step comes then.
 *  Each step's log line gives the Online label worked out then (the Game Menu doesn't draw the old button's). */
void world_online_test_turn(void)
{
    static const char *steps = NULL;
    static TbBool read = false;
    if (!read)
    {
        steps = getenv("KFX_WORLD_ONLINE");
        read = true;
    }
    if ((steps == NULL) || (*steps == '\0'))
        return;
    const long at = atol(steps);
    if ((GameTurn)at > game.play_gameturn)
        return;
    const char *p = steps;
    while ((*p >= '0') && (*p <= '9'))
        p++;
    const char op = *p;
    const char *comma = strchr(steps, ',');
    steps = (comma != NULL) ? comma + 1 : "";
    world_online_label_update();
    SYNCLOG("Online test: step %c (turn %ld, now %lu): the button %s, \"%s\"", op, at, (unsigned long)game.play_gameturn,
        world_online_shown() ? "shown" : "not shown", world_online_label);
    switch (op)
    {
    case 'm':
        turn_on_menu(GMnu_OPTIONS);
        break;
    case 'o':
        world_online_click(NULL);
        break;
    case 'c':
        turn_off_menu(GMnu_OPTIONS);
        break;
    case 'p':
    {
        char fname[64];
        snprintf(fname, sizeof(fname), "scrshots/online_%ld.png", at);
        take_screenshot(fname);
        break;
    }
    case 'q':
        set_players_packet_action(get_my_player(), PckA_QuitToMainMenu, 0, 0, 0, 0);
        break;
    case 'h':
    {
        /* the Heart's key (H) as front_input presses it; where the view went, the Heart, the keeper's Heart rooms */
        /* (the view is logged before the press: the next step's line shows where this press took it) */
        const struct Camera *cam = get_local_active_camera();
        const struct Thing *heartng = get_player_soul_container(my_player_number);
        const struct Dungeon *dungeon = get_my_dungeon();
        int rooms = 0;
        for (RoomIndex i = dungeon->room_list_start[RoK_DUNGHEART]; (i > 0) && (rooms < 32); rooms++)
            i = room_get(i)->next_of_owner;
        SYNCLOG("Online test: H pressed: the view was at subtile (%d,%d), the Heart at (%d,%d), %d Heart room(s)",
            (cam != NULL) ? (int)cam->mappos.x.stl.num : -1, (cam != NULL) ? (int)cam->mappos.y.stl.num : -1,
            thing_exists(heartng) ? (int)heartng->mappos.x.stl.num : -1, thing_exists(heartng) ? (int)heartng->mappos.y.stl.num : -1,
            rooms);
        go_to_my_next_room_of_type(RoK_DUNGHEART);
        break;
    }
    default:
        break;
    }
}

void world_online_options_create(struct GuiMenu *amnu)
{
    if ((amnu == NULL) || (amnu->menu_init == NULL) || (amnu->menu_init->height <= 0) || !world_online_shown())
        return;
    /* one 32-high row more (at y 110 of the menu's 800x600 base), the menu kept centred */
    const int add = amnu->height * 32 / amnu->menu_init->height;
    amnu->pos_y -= add / 2;
    amnu->height += add;
}
