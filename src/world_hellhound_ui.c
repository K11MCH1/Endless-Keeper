/* Hellhound role lobby and invitation. */
#include "pre_inc.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "world_hellhound.h"
#include "front_input.h"
#include "bflib_datetm.h"
#include "bflib_inputctrl.h"
#include "bflib_keybrd.h"
#include "bflib_mouse.h"
#include "bflib_video.h"
#include "chat_box.h"
#include "builtin_server.h"
#include "frontend.h"
#include "game_legacy.h"
#include "gui_topmsg.h"
#include "config_keeperfx.h"
#include "world_creature_window.h"
#include "kfx/renderer/RendererManager.h"
#include "gui_parchment.h"
#include "bflib_guibtns.h"
#include "gui_msgs.h"
#include "kjm_input.h"
#include "local_camera.h"
#include "net_state.h"
#include "net_exchange_common.h"
#include "packets.h"
#include "player_data.h"
#include "sprites.h"
#include "ui_molten.h"
#include "ui_paint.h"
#include "vidmode.h"
#include "world_game_menu.h"
#include "world_inventory.h"
#include "world_keeper_panel.h"
#include "world_pentagram_screen.h"
#include "world_progress.h"
#include "world_social_screen.h"
#include "world_stream.h"
#include "config_strings.h"
#include "map_events.h"
#include "map_data.h"
#include "world_text.h"
#include "world_trade.h"
#include "creature_control.h"
#include "creature_states.h"
#include "dungeon_data.h"
#include "engine_render.h"
#include "magic_powers.h"
#include "power_hand.h"
#include "thing_data.h"
#include "thing_creature.h"
#include "ui_safe_area.h"
#include "world_threat.h"
#include "post_inc.h"

static const struct {
    const char *name, *tip;
    int icon;
} roles[HH_ROLES] = {
    {"Architect", "Summon and move Imps. Plan tunnels, rooms and traps.", GPS_room_workshop_std_l},
    {"Overseer", "Manage creatures, the Pentagram, Champion gear and trades.", GPS_keepower_sight_std_l},
    {"Warlord", "Rally the army, choose targets and direct attacks.", GPS_keepower_cta_std_l},
    {"Champion", "Possess creatures to scout and fight on the front line.", GPS_crspell_sword_std_l},
    {"Keeper", "The last online player gains full control of the dungeon.", GPS_plyrsym_symbol_player_red_std_a},
};

const char *hh_role_name(int role)
{
    return role > HH_Any && role <= HH_KEEPER ? world_text(roles[role-1].name) : "";
}

void hh_ui_role_error(int role)
{
    if (role <= HH_Any || role >= HH_KEEPER)
        return;
    show_onscreen_msg(2 * turns_per_second, world_text("This action requires the %s role."), hh_role_name(role));
    if (getenv("KFX_HH_TEST"))
        SYNCLOG("Hellhound test: role error %d for user %d, panel %d", role, get_local_user(), hh_ui_open());
}

TbBool hh_local_allows(enum HhRole role)
{
    return !hh_shared(my_player_number) || hh_has_role(get_local_user(), role);
}

TbBool hh_try_local(enum HhRole role)
{
    if (hh_local_allows(role)) return true;
    hh_ui_role_error(role);
    return false;
}

static const char *alert_text(int kind)
{
    if (kind <= 0 || kind >= EVENT_KIND_COUNT)
        return "";
    const struct EventTypeInfo *info = &event_button_info[kind];
    return get_string(info->tooltip_stridx);
}

struct Member {
    char name[80];
    int level, state, role, user, answer, home;
    TbBool syncing;
    TbBool ready, self;
};

struct Lobby {
    struct Member member[HH_TEAM];
    int n, self;
    TbBool invitation, start, playing, owner, late;
    int online;
    int request, proposer, target;
    uint32_t request_id;
    uint32_t session;
    struct HhSignal alert;
};

static struct {
    struct UmHost host;
    int tip, scroll;
    uint32_t session;
    TbBool preview, team;
    uint32_t seen_request, seen_alert, seen_denial;
    uint8_t denied_role;
    int pressed;
    uint32_t press_vote, press_alert;
    TbBool preview_team, preview_party;
    int confirm, pressed_seat;
    char confirm_name[80];
    unsigned char state, role, cover;
    TbBool typing;
    char draft[PLAYER_MP_MESSAGE_LEN];
    char history[40][CHAT_LOBBY_COLS];
    int nlines;
} ui;

static void update_champion_info(const struct HellhoundMember *m);

static void clear_team_chat(void)
{
    if (ui.typing)
        LbStopTextInput();
    ui.typing = false;
    memset(ui.draft, 0, sizeof(ui.draft));
    memset(ui.history, 0, sizeof(ui.history));
    ui.scroll = ui.nlines = 0;
}

void hh_team_receive(NetUserId sender, uint32_t session, const char *message)
{
    const NetUserId self = get_local_user();
    if (!hh_in_team(self) || !hh_in_team(sender) ||
        game.hh_members[self].session != session || game.hh_members[sender].session != session ||
        game.hh_members[self].leader != game.hh_members[sender].leader)
        return;
    const PlayerNumber home = game.hh_members[sender].home;
    if (home < 0 || home >= PLAYERS_COUNT)
        return;
    if (ui.session != session) {
        clear_team_chat();
        ui.session = session;
    }
    const int capacity = sizeof(ui.history) / sizeof(ui.history[0]);
    if (ui.nlines == capacity) {
        memmove(ui.history, ui.history + 1, (capacity - 1) * sizeof(ui.history[0]));
        --ui.nlines;
    }
    snprintf(ui.history[ui.nlines++], CHAT_LOBBY_COLS, "%s: %s", get_player(home)->player_name, message);
    if (game.hh_members[self].state == HH_Playing && sender != self && !ui.team)
        show_onscreen_msg(4 * turns_per_second, "%s · %s", world_text("Team chat"), ui.history[ui.nlines-1]);
    if (getenv("KFX_HH_TEST"))
        SYNCLOG("Hellhound test: private line from user %d received by user %d", sender, self);
}

static int team_rows(char rows[][CHAT_LOBBY_COLS], float u)
{
    int count = 0, back = ui.scroll;
    for (int i = ui.nlines - 1; i >= 0 && count < 3; --i)
        count += chat_box_wrap_private(ui.history[i], rows + count, 3 - count, &back, 860*u, 17*u);
    if (count < 3 && ui.scroll) {
        ui.scroll = max(0, ui.scroll - back - (3 - count));
        if (ui.nlines)
            return team_rows(rows, u);
    }
    return count;
}

static void send_action(int what, int value)
{
    const NetUserId u = get_local_user();
    if (u <= 0 || u >= MAX_NET_USERS || !game.hh_members[u].leader || ui.preview)
        return;
    set_packet_action(get_local_packet(), PckA_Hellhound,
        (game.hh_members[u].session << 8) | what, value, 0, 0);
}

void hh_ui_team(void)
{
    const NetUserId u = get_local_user();
    if (!hh_in_team(u) || game.hh_members[u].state != HH_Playing ||
        (get_local_user_state()->init_flags & UsrIF_NewMPMessage) || world_trade_ui_open())
        return;
    ui.team = true;
    ui.confirm = 0;
    ui.pressed = 0;
    ui.tip = 0;
    if (world_social_screen_open()) world_social_screen_close();
    if (world_keeper_panel_open()) world_keeper_panel_close();
    if (world_inventory_open()) world_inventory_close();
    if (world_pentagram_screen_open()) world_pentagram_screen_close();
}

TbBool hh_ui_open(void)
{
    const NetUserId u = get_local_user();
    return world_mode_active() && !netstate_dedicated() && u > 0 && u < MAX_NET_USERS &&
        ((ui.team && game.hh_members[u].state == HH_Playing &&
          (get_local_view_type() == PVT_DungeonTop || get_local_view_type() == PVT_CreatureContrl)) ||
         (((ui.preview && !ui.preview_party) || game.hh_members[u].state == HH_Invited || hh_lobby_open(u)) &&
          get_local_view_type() == PVT_DungeonTop)) && get_local_map_fade() == PVT_None &&
        !world_game_menu_open() && !world_trade_ui_open();
}

static void read_lobby(struct Lobby *l)
{
    memset(l, 0, sizeof(*l));
    if (ui.preview) {
        static const char *const names[] = {"Kimchi", "Devwvie", "sewan1533", "Stonewarden"};
        l->n = HH_TEAM;
        for (int i = 0; i < HH_TEAM; ++i) {
            struct Member *p = &l->member[i];
            snprintf(p->name, sizeof(p->name), "%s", names[i]);
            p->level = 1 + i * 3;
            p->self = i == 0;
            p->role = i + 1;
            p->ready = i < 3;
            p->state = ui.preview_team ? (i == 3 ? HH_None : HH_Playing) : HH_Lobby;
            p->syncing = ui.preview_team && i == 2;
            p->home = i;
        }
        l->owner = l->playing = ui.preview_team;
        return;
    }
    const NetUserId u = get_local_user();
    const struct HellhoundMember *me = &game.hh_members[u];
    NetUserId ids[HH_TEAM];
    l->invitation = me->state == HH_Invited;
    l->session = me->session;
    struct HhSeat seats[HH_TEAM];
    l->owner = hh_is_owner(u);
    l->late = me->late;
    const TbBool seated = me->state == HH_Playing || me->late;
    l->online = hh_members(me->leader, ids);
    l->n = seated ? hh_roster(me->leader, seats) : l->online;
    if (seated)
        for (int i = 0; i < l->n; ++i)
            ids[i] = seats[i].user;
    l->start = hh_can_start(u);
    l->playing = me->state == HH_Playing;
    if (l->playing && l->n) {
        const struct HellhoundMember *q = &game.hh_members[me->leader];
        l->request = q->request;
        l->request_id = q->request_id;
        l->proposer = q->proposer;
        l->target = q->target;
        if (!q->request)
            l->alert = me->alert;
    }
    for (int i = 0; i < l->n; ++i) {
        struct Member *p = &l->member[i];
        const struct HellhoundMember *m = &game.hh_members[ids[i]];
        p->home = seated ? seats[i].home : m->home;
        if (p->home < 0 || p->home >= PLAYERS_COUNT) continue;
        snprintf(p->name, sizeof(p->name), "%s", get_player(p->home)->player_name);
        p->level = world_player_level(p->home);
        p->user = ids[i];
        p->answer = m->answer;
        p->state = seated ? seats[i].state : m->state;
        p->syncing = m->syncing;
        p->role = seated && (l->late || p->state != HH_Playing) ? seats[i].role : m->role;
        p->ready = m->ready;
        if ((p->self = ids[i] == u))
            l->self = i;
    }
}

static int assigned(const struct Lobby *l, int role)
{
    for (int i = 0; i < l->n; ++i)
        if (l->member[i].role == role)
            return i;
    return -1;
}

enum HhControl {
    BtnNone, BtnAccept, BtnDecline, BtnReady, BtnStart, BtnClear, BtnCancel, BtnChat,
    BtnInvite, BtnRemove, BtnRole = BtnRemove + HH_TEAM, BtnTip = BtnRole + HH_ROLES, BtnCount = BtnTip + HH_ROLES
};
struct Box { float x, y, w, h; };
struct View {
    struct Lobby lobby;
    struct Box buttons[BtnCount];
    float scale;
    int x, y, w, h, hot, tip;
};

static void layout(struct View *v)
{
    memset(v, 0, sizeof(*v));
    read_lobby(&v->lobby);
    if (ui.confirm > 0) {
        TbBool current = false;
        for (int i = 0; i < v->lobby.n; ++i) {
            const struct Member *p = &v->lobby.member[i];
            if (ui.confirm == ((p->user << 8) | (p->home+1)) && !strcmp(p->name, ui.confirm_name)) current = true;
        }
        if (!current || !v->lobby.owner) ui.confirm = ui.pressed = 0;
    }
    const TbBool popup = v->lobby.invitation || ui.confirm;
    const int sw = MyScreenWidth, sh = MyScreenHeight;
    const float w = popup ? 704 : 1100, h = popup ? 246 : v->lobby.late ? 552 : 684;
    const TbBool classic = window_style == WinStyle_Classic;
    const float fit = fminf(sw / (w + (classic ? 106.f : 34.f)), sh / (h + (classic ? 100.f : 34.f)));
    const float scale = ui_scale_percent > 0 ? ui_scale_percent / 100.f : 1.f;
    const float natural = fminf(sw / (popup ? 960.f : 1440.f), sh / (popup ? 760.f : 852.f));
    const float u = v->scale = fminf(fit, fmaxf(0.71f, fminf(natural, 1.75f) * scale));
    v->w = (int)ceilf(w * u);
    v->h = (int)ceilf(h * u);
    v->x = (sw - v->w) / 2;
    v->y = (sh - v->h) / 2;
    struct Box *b = v->buttons;
    if (popup) {
        b[BtnAccept] = (struct Box){58, 160, 282, 54};
        b[BtnDecline] = (struct Box){364, 160, 282, 54};
    } else {
        for (int i = 0; i < HH_ROLES; ++i) {
            b[BtnTip+i] = (struct Box){656, 179 + i * 56, 40, 40};
            if (i + 1 != HH_KEEPER)
                b[BtnRole+i] = (struct Box){723, 179 + i * 56, 212, 40};
        }
        b[BtnReady] = (struct Box){36, 470, 228, 52};
        b[BtnStart] = (struct Box){284, 470, 244, 52};
        b[BtnClear] = (struct Box){548, 470, 268, 52};
        b[BtnCancel] = (struct Box){836, 470, 228, 52};
        if (v->lobby.owner) {
            b[BtnInvite] = (struct Box){36, 27, 288, 40};
            for (int i = 0; i < v->lobby.n; ++i)
                if (!v->lobby.member[i].self)
                    b[BtnRemove+i] = (struct Box){316, 180+i*56, 38, 38};
        }
        if (v->lobby.late) b[BtnStart] = (struct Box){0};
        else b[BtnChat] = (struct Box){36, 614, 1028, 38};
    }
    if (!popup && v->lobby.playing)
        for (int i = 0; i < HH_KEEPER - 1; ++i)
            b[BtnRole+i] = (struct Box){937, 179 + i * 56, 120, 40};
    if (!popup && v->lobby.playing && !v->lobby.request) {
        b[BtnReady] = (struct Box){0};
        b[BtnClear] = (struct Box){36, 470, 268, 52};
        b[BtnStart] = v->lobby.alert.kind ? (struct Box){548, 470, 268, 52} : (struct Box){0};
    }
    const float pointer_x = (GetMouseX() - v->x) / u, pointer_y = (GetMouseY() - v->y) / u;
    for (int i = 1; i < BtnCount; ++i)
        if (pointer_x >= b[i].x && pointer_x < b[i].x+b[i].w && pointer_y >= b[i].y && pointer_y < b[i].y+b[i].h)
            v->hot = i;
    v->tip = v->hot >= BtnTip ? v->hot - BtnTip + 1 : ui.tip;
}

static int tip_y(int tip)
{
    return tip < 4 ? 169 + tip*56 : 55 + tip*56;
}

/* Role tips cover the adjacent row. Never draw or activate its button through the tip. */
static TbBool covered_by_tip(const struct View *v, int id)
{
    if (!v->tip || id < BtnRole || id >= BtnTip)
        return false;
    const struct Box b = v->buttons[id];
    const int y = tip_y(v->tip);
    return b.y < y + 60 && b.y + b.h > y;
}

static TbBool enabled(const struct View *v, int id)
{
    const struct Member *me = &v->lobby.member[v->lobby.self];
    const struct Lobby *l = &v->lobby;
    if (ui.confirm || l->invitation) return id == BtnAccept || id == BtnDecline;
    if (id == BtnChat && l->late) return false;
    if (l->playing) {
        if (id == BtnInvite)
            return l->owner && !l->request && l->n < HH_TEAM && get_local_view_type() == PVT_DungeonTop;
        if (id >= BtnRemove && id < BtnRole)
            return l->owner && !l->request && id-BtnRemove < l->n && !l->member[id-BtnRemove].self;
        if (!l->request && id == BtnStart)
            return l->alert.kind && get_local_view_type() == PVT_DungeonTop &&
                (l->alert.point.x || l->alert.point.y);
        if (id >= BtnRole && id < BtnTip) {
            const int role = id - BtnRole + 1;
            int i = assigned(l, role);
            return !l->request && role != HH_KEEPER && role != me->role && i >= 0 && l->member[i].state == HH_Playing && !l->member[i].syncing;
        }
        if (id == BtnReady || id == BtnStart)
            return l->request && ((!me->answer && (!l->target || l->target == me->user)) ||
                (id == BtnStart && me->user == l->proposer));
        return id == BtnChat || id == BtnClear || id == BtnCancel;
    }
    if (id >= BtnRole && id < BtnTip)
        return id - BtnRole + 1 != HH_KEEPER && !me->ready && assigned(&v->lobby, id - BtnRole + 1) < 0;
    switch (id) {
    case BtnReady: return me->role != 0;
    case BtnStart: return v->lobby.start;
    case BtnClear: return me->role != 0 && !me->ready;
    default: return id != BtnNone;
    }
}

static void visit_point(struct HhPoint p)
{
    if (get_local_view_type() == PVT_DungeonTop &&
        world_local_camera_to(subtile_coord_center(slab_subtile_center(p.x)), subtile_coord_center(slab_subtile_center(p.y))))
        ui.team = false;
}

static int seat_key(const struct Member *p)
{
    return (p->user << 8) | (p->home + 1);
}

static void click(const struct View *v, int id)
{
    const struct Member *me = &v->lobby.member[v->lobby.self];
    if (id >= BtnTip) {
        const int role = id - BtnTip + 1;
        ui.tip = ui.tip == role ? 0 : role;
        return;
    }
    ui.tip = 0;
    if (!enabled(v, id) || covered_by_tip(v, id))
        return;
    do_sound_menu_click();
    const struct Lobby *l = &v->lobby;
    if (ui.confirm) {
        if (id == BtnAccept) {
            if (ui.confirm < 0) {
                send_action(HH_Leave, 0);
                ui.team = false;
            } else send_action(HH_Remove, ui.confirm);
        }
        ui.confirm = 0;
        return;
    }
    if (l->playing && id != BtnChat) {
        if (id == BtnInvite) {
            ui.team = false;
            world_social_screen_invite();
            return;
        }
        if (id >= BtnRemove && id < BtnRole) {
            const struct Member *p = &l->member[id-BtnRemove];
            ui.confirm = seat_key(p);
            snprintf(ui.confirm_name, sizeof(ui.confirm_name), "%s", p->name);
            return;
        }
        if (id == BtnCancel) {
            ui.team = false;
            return;
        }
        if (!l->request && id == BtnStart) {
            visit_point(l->alert.point);
            return;
        }
        switch (id) {
        case BtnReady: send_action(HH_Yes, v->lobby.request_id); break;
        case BtnStart: send_action(HH_No, v->lobby.request_id); break;
        case BtnClear: ui.confirm = -1; break;
        default: send_action(HH_Swap, id - BtnRole + 1); break;
        }
        return;
    }
    switch (id) {
    case BtnAccept: send_action(HH_Accept, 0); break;
    case BtnCancel:
    case BtnDecline: send_action(HH_Leave, 0); break;
    case BtnReady: send_action(me->ready ? HH_Unready : HH_Ready, 0); break;
    case BtnStart: send_action(HH_Start, 0); break;
    case BtnClear: send_action(HH_Clear, 0); break;
    case BtnChat:
        ui.typing = true;
        LbStartTextInput();
        ui.scroll = 0;
        break;
    default:
        if (id >= BtnRole)
            send_action(HH_Select, id - BtnRole + 1);
        break;
    }
}

/* Never put private text in mp_message_text or its Up-arrow history.
 * A lobby closing while Enter is held cannot turn a draft into a public line. */
static void end_typing(const struct View *v, TbBool send)
{
    if (send && !ui.preview)
        send_hellhound_chat(v->lobby.session, ui.draft);
    memset(ui.draft, 0, sizeof(ui.draft));
    ui.typing = false;
    LbStopTextInput();
}

static void team_input(const struct View *v)
{
    if (lbKeyOn[KC_RETURN] || lbKeyOn[KC_NUMPADENTER] || lbKeyOn[KC_ESCAPE]) {
        end_typing(v, !lbKeyOn[KC_ESCAPE]);
        clear_key_pressed(KC_RETURN);
        clear_key_pressed(KC_NUMPADENTER);
        clear_key_pressed(KC_ESCAPE);
    } else if (lbKeyOn[KC_BACK]) {
        int n = (int)strlen(ui.draft);
        if (n) {
            do --n; while (n > 0 && (ui.draft[n] & 0xc0) == 0x80);
            ui.draft[n] = 0;
        }
        clear_key_pressed(KC_BACK);
    } else {
        add_input_text_to_message(ui.draft, sizeof(ui.draft), winfont, 0x3fffffff);
    }
}

TbBool hh_ui_inputs(void)
{
    struct View v;
    layout(&v);
    if (ui.typing) {
        team_input(&v);
    } else if (!ui.confirm && !v.lobby.late && !v.lobby.invitation && (lbKeyOn[KC_RETURN] || lbKeyOn[KC_NUMPADENTER])) {
        clear_key_pressed(KC_RETURN);
        clear_key_pressed(KC_NUMPADENTER);
        click(&v, BtnChat);
    } else if (lbKeyOn[KC_ESCAPE]) {
        clear_key_pressed(KC_ESCAPE);
        if (ui.confirm)
            ui.confirm = 0;
        else if (ui.tip)
            ui.tip = 0;
        else if (v.lobby.playing)
            ui.team = false;
        else
            send_action(HH_Leave, 0);
    }
    if (wheel_scrolled_up || wheel_scrolled_down)
        ui.scroll = max(0, ui.scroll + (wheel_scrolled_up ? 1 : -1));
    const struct Lobby *l = &v.lobby;
    if (left_button_clicked) {
        ui.pressed = ui.typing ? BtnNone : v.hot;
        if (v.hot >= BtnRemove && v.hot < BtnRole)
            ui.pressed_seat = seat_key(&l->member[v.hot-BtnRemove]);
        ui.press_vote = l->request_id;
        ui.press_alert = l->alert.id;
    }
    if (left_button_released) {
        if (!ui.typing && ui.pressed && ui.pressed == v.hot && ui.press_vote == l->request_id &&
            (v.hot < BtnRemove || v.hot >= BtnRole || ui.pressed_seat == seat_key(&l->member[v.hot-BtnRemove])) &&
            (v.hot != BtnStart || ui.press_alert == l->alert.id))
            click(&v, v.hot);
        ui.pressed = BtnNone;
    }
    left_button_clicked = left_button_released = 0;
    right_button_clicked = right_button_released = 0;
    wheel_scrolled_up = wheel_scrolled_down = false;
    return true;
}

/* KFX_HH_TEST: drive the actual controls in separate, isolated clients.
 * The preview is paint-only. It never puts fake users into Game. */
static void ui_test(const char *script, unsigned state)
{
    static unsigned last;
    static GameTurn since;
    static int step;
    if (state != last || !last)
        LbMouseSetPosition(MyScreenWidth - 8, MyScreenHeight / 2);
    ui.preview_party = strcmp(script, "party") == 0;
    if (strcmp(script, "preview") == 0 || strcmp(script, "team") == 0 || ui.preview_party) {
        ui.preview_team = ui.preview_party || strcmp(script, "team") == 0;
        if (!ui.preview) {
            ui.preview = true;
            snprintf(ui.history[0], CHAT_LOBBY_COLS, "Devwvie: I'll train the Imps.");
            snprintf(ui.history[1], CHAT_LOBBY_COLS, "sewan1533: I'll watch the eastern tunnel.");
            snprintf(ui.history[2], CHAT_LOBBY_COLS, "Stonewarden: I'll scout ahead.");
            ui.nlines = 3;
        }
        return;
    }
    if (state != last) {
        last = state;
        since = game.play_gameturn;
        step = 0;
    }
    const int age = (int)(game.play_gameturn - since);
    if (*script == 'o' && state == HH_None) {
        /* Out-of-team client: a matching session alone grants no access. */
        static uint32_t tried;
        for (int i = 1; i < MAX_NET_USERS; ++i)
            if (hh_lobby_open(i) && tried != game.hh_members[i].session) {
                tried = game.hh_members[i].session;
                send_hellhound_chat(tried, "Outsider test");
                SYNCLOG("Hellhound test: nonmember attempted team send");
                break;
            }
    }
    if (state == HH_Playing && strchr(script, 'h') && !hh_ui_open()) {
        LbMouseSetPosition(MyScreenWidth*5/8, MyScreenHeight/2);
    }
    if (state == HH_Playing && age >= 35 && step == 0 && strchr(script, 'b')) {
        set_packet_action(get_local_packet(), PckA_SetPlyrState, PSt_CreateDigger, 0, 0, 0);
        step++;
    }
    if (state == HH_Playing && strchr(script, 'd')) {
        if (age >= 42 && step == 0) {
            hh_ui_team();
            struct View v;
            layout(&v);
            click(&v, BtnClear);
            step++;
        } else if (age >= 72 && step == 1) {
            struct View v;
            layout(&v);
            click(&v, BtnDecline);
            SYNCLOG("Hellhound test: cancelled leave, still in team %d", hh_in_team(get_local_user()) && !ui.confirm);
            click(&v, BtnClear);
            step++;
        } else if (age >= 150 && step == 2 && ui.confirm) {
            struct View v;
            layout(&v);
            click(&v, BtnAccept);
            step++;
        }
        return;
    }
    if (state == HH_Playing && strchr(script, 't')) {
        if (age >= 30 && !step) {
            hh_ui_team();
            send_hellhound_chat(game.hh_members[get_local_user()].session, "Ready for pickup.");
            step++;
        }
        if (age >= 150 && step == 1) {
            if (strchr(script, 'w') && builtin_server_save_ask(7, "Hellhound test"))
                SYNCLOG("Hellhound test: requested a roster save");
            ui.team = false;
            step++;
        }
        return;
    }
    if (state == HH_Playing && age >= 80 && step == 0 && strchr(script, 'q')) {
        set_packet_action(get_local_packet(), PckA_QuitToMainMenu, 0, 0, 0, 0);
        step++;
    }
    if (state == HH_Playing && age >= 90 && step == 0 && strchr(script, 'x')) {
        send_action(HH_Leave, 0);
        step++;
    }
    if (!hh_ui_open())
        return;
    struct View v;
    layout(&v);
    if (v.lobby.invitation && age >= 80 && !step) {
        click(&v, *script == 'd' ? BtnDecline : BtnAccept);
        step++;
    } else if (!v.lobby.invitation && state == HH_Lobby) {
        const int role = atoi(script);
        if (!step && role >= 1 && role < HH_KEEPER && age >= 105) {
            click(&v, BtnRole + role - 1);
            step++;
        } else if (step == 1 && age >= 165 && enabled(&v, BtnReady)) {
            click(&v, BtnReady);
            static const char *const lines[] = {"I'll build the Treasury.", "I'll train the Imps.",
                "I'll watch the eastern tunnel.", "I'll scout ahead."};
            if (!v.lobby.late && role >= 1 && role <= HH_TEAM) {
                click(&v, BtnChat);
                snprintf(ui.draft, sizeof(ui.draft), "%s", lines[role-1]);
                end_typing(&v, true);
            }
            step++;
        } else if (step == 2 && v.lobby.start && strchr(script, 's')) {
            since = game.play_gameturn;
            step++;
        } else if (step == 3 && age >= 100) {
            click(&v, BtnStart);
            step++;
        }
    }
}

static void notify_member(const struct HellhoundMember *me)
{
    const TbBool urgent = me->alert.kind == EvKind_HeartAttacked;
    if (me->denied_role && (me->denied_until != ui.seen_denial || me->denied_role != ui.denied_role)) {
        ui.seen_denial = me->denied_until;
        ui.denied_role = me->denied_role;
        hh_ui_role_error(me->denied_role);
    }
    if (me->alert.id && ui.seen_alert != me->alert.id) {
        ui.seen_alert = me->alert.id;
        show_onscreen_msg((urgent ? 6 : 4) * turns_per_second, "%s · Shift + Enter", alert_text(me->alert.kind));
    }
}

void hh_ui_turn(void)
{
    const NetUserId u = get_local_user();
    if (netstate_dedicated() || u <= 0 || u >= MAX_NET_USERS)
        return;
    const struct HellhoundMember *m = &game.hh_members[u];
    if (m->state != ui.state || m->session != ui.session) {
        if (m->state == HH_None)
            um_host_forget(&ui.host);
        if (m->state == HH_Playing)
            show_onscreen_msg(3 * turns_per_second, "%s", world_text("Hellhound active. You share one dungeon."));
        else if (ui.state == HH_Playing)
            show_onscreen_msg(3 * turns_per_second, "%s", world_text("Hellhound ended. You control your own dungeon."));
        if (m->session != ui.session || (m->state != HH_Lobby && m->state != HH_Playing)) {
            clear_team_chat();
        } else if (ui.typing) {
            LbStopTextInput();
            ui.typing = false;
            memset(ui.draft, 0, sizeof(ui.draft));
        }
        ui.team = false;
        ui.confirm = 0;
        ui.pressed = 0;
        ui.seen_request = ui.seen_alert = ui.seen_denial = 0;
        ui.denied_role = HH_Any;
        ui.tip = ui.scroll = 0;
        ui.session = m->session;
        ui.state = m->state;
    }
    if (m->state == HH_Playing && m->role == HH_KEEPER && ui.role != HH_KEEPER)
        show_onscreen_msg(5 * turns_per_second, "%s", world_text("You are the last player online. You now have full control as Keeper."));
    else if (m->state == HH_Playing && m->role && m->role < HH_KEEPER && ui.role == HH_KEEPER)
        show_onscreen_msg(4 * turns_per_second, world_text("Teammate back online. Your role is %s."), world_text(roles[m->role-1].name));
    else if (m->state == HH_Playing && m->role && m->role < HH_KEEPER && ui.role && ui.role != m->role)
        show_onscreen_msg(4 * turns_per_second, "%s · %s", world_text("Hellhound Mode"), world_text(roles[m->role-1].name));
    unsigned char cover = 0;
    if (m->state == HH_Playing && m->role && m->role < HH_KEEPER) {
        for (int r = HH_Architect; r < HH_KEEPER; ++r)
            if (r != m->role && hh_has_role(u, (enum HhRole)r)) {
                cover = r;
                break;
            }
        if (cover != ui.cover && ui.role == m->role)
            show_onscreen_msg(4 * turns_per_second, "%s · %s", world_text(roles[m->role-1].name),
                cover ? world_text(roles[cover-1].name) : world_text("Hellhound Mode"));
    }
    ui.cover = cover;
    update_champion_info(m);
    ui.role = m->role;
    if (m->state == HH_Playing && m->leader && m->leader < MAX_NET_USERS) {
        const struct HellhoundMember *q = &game.hh_members[m->leader];
        if (q->request_id != ui.seen_request && q->request) {
            if (q->request != HH_Exchange || q->target == u)
                show_onscreen_msg(6 * turns_per_second, "%s · Shift + Enter", world_text(
                    q->request == HH_Exchange ? "Swap roles" : q->request == HH_Delete ? "Delete dungeon?" : "Start again?"));
            /* Never steal input from a player fighting in possession. */
            if (q->request != HH_Exchange && get_local_view_type() == PVT_DungeonTop)
                hh_ui_team();
        }
        ui.seen_request = q->request_id;
        notify_member(m);
    }
    if (hh_ui_open() && (get_local_user_state()->init_flags & UsrIF_NewMPMessage)) {
        /* Do not carry an unfinished public message into Team chat. */
        get_local_user_state()->init_flags &= ~UsrIF_NewMPMessage;
        LbStopTextInput();
    }
    if (hh_lobby_open(u)) {
        if (world_social_screen_open()) world_social_screen_close();
        if (world_keeper_panel_open()) world_keeper_panel_close();
        if (world_inventory_open()) world_inventory_close();
        if (world_pentagram_screen_open()) world_pentagram_screen_close();
    }
    const char *test = getenv("KFX_HH_TEST");
    if (test)
        ui_test(test, m->state);
}

static void label(struct UiCanvas *c, float u, int font, float size, float x, float y, float w,
    float h, int align, UiColour ink, const char *s)
{
    const float px = ui_text_fit(font, size*u, 0, w*u, s);
    ui_text_box(c, font, px, x*u, y*u, w*u, h*u, align, ink, 0, true, s);
}

static void button(const struct View *v, int id, const char *caption, int kind)
{
    if (covered_by_tip(v, id))
        return;
    const struct Box b = v->buttons[id];
    const float u = v->scale;
    const struct UmStyle st = {u, um_host_flat()};
    const int state = !enabled(v, id) ? UmS_Off : v->hot != id ? UmS_Normal :
        lbDisplay.MLeftButton ? UmS_Down : UmS_Hot;
    const char *text = world_text(caption);
    /* Keep the narrow role controls on the same canvas as the roster text.
       Classic sprite labels become illegible at small row widths. */
    if (window_style == WinStyle_Classic && id < BtnRole) {
        world_window_classic_bar(v->x + (int)(b.x*u), v->y + (int)(b.y*u), (int)(b.w*u), (int)(b.h*u),
            text, v->hot == id, state != UmS_Off);
        return;
    }
    um_button(&ui.host.canvas, &st, b.x*u, b.y*u, (b.x+b.w)*u, (b.y+b.h)*u,
        state == UmS_Off ? UmB_Normal : kind, state,
        (id >= BtnRole ? 19 : 22)*u, text);
}

static void invitation(const struct View *v, struct UiCanvas *c, const struct UmStyle *st)
{
    const float u = v->scale;
    char msg[256];
    const char *note = v->lobby.late ? "Select a role and press Ready to join." : "Accept to choose a role. Only the inviter can start.";
    if (ui.confirm > 0) {
        snprintf(msg, sizeof(msg), world_text("Remove %s from the team?"), ui.confirm_name);
        note = "";
    } else if (ui.confirm < 0) {
        snprintf(msg, sizeof(msg), "%s", world_text(v->lobby.owner ? "Disband the team?" : "Leave Hellhound?"));
        note = v->lobby.owner ? "Everyone returns to their own dungeon." : "Return to your own dungeon.";
    } else {
        snprintf(msg, sizeof(msg), world_text("%s wants to invite you into Hellhound Mode."), v->lobby.member[0].name);
    }

    label(c, u, UiF_Head, 28, 25, 19, 654, 48, 1, UM_GOLD_HI, world_text("Hellhound Mode"));
    um_rule(c, st, 44*u, 70*u, 660*u);
    label(c, u, UiF_Body, 22, 32, 77, 640, 37, 1, UM_BRIGHT, msg);
    if (*note) label(c, u, UiF_Body, 18, 32, 113, 640, 30, 1, UM_SOFT, world_text(note));

}

static void spinner(struct UiCanvas *c, float u, int x, int y, int phase);

static void roster(const struct View *v, struct UiCanvas *c, const struct UmStyle *st)
{
    const struct Lobby *l = &v->lobby;
    const float u = v->scale;
    char line[192];

    label(c, u, UiF_Head, 33, 36, 19, 1028, 50, 1, UM_GOLD_HI,
        world_text("Hellhound Mode"));
    if (l->playing && l->n && l->member[l->self].role > 0 && l->member[l->self].role <= HH_KEEPER) {
        const char *question = l->request == HH_Exchange ? "Swap roles" : l->request == HH_Delete ? "Delete dungeon?" :
            l->request == HH_Restart ? "Start again?" : "Team chat";
        const char *from = "", *to = "";
        int yes = 0;
        for (int i = 0; i < l->n; ++i) {
            if (l->member[i].user == l->proposer) from = l->member[i].name;
            if (l->member[i].user == l->target) to = l->member[i].name;
            yes += l->member[i].answer == HH_Yes;
        }
        if (l->request == HH_Exchange)
            snprintf(line, sizeof(line), "%s   %s  <>  %s", world_text(question), from, to);
        else if (l->request)
            snprintf(line, sizeof(line), "%s   %s   %d / %d", world_text(question), world_text("Yes"), yes, l->online/2+1);
        else if (l->alert.kind)
            snprintf(line, sizeof(line), "%s", alert_text(l->alert.kind));
        else
            snprintf(line, sizeof(line), "%s   ·   Shift + Enter", world_text(question));
        label(c, u, UiF_Body, 21, 36, 68, 1028, 29, 1, UM_BRIGHT, line);
        if (l->request == HH_Delete)
            snprintf(line, sizeof(line), "%s", world_text("!delete dungeon: the dungeon you play goes for good, and its ground is made again."));
        else
            snprintf(line, sizeof(line), "%s   ·   %s", l->member[l->self].name, world_text(roles[l->member[l->self].role-1].name));
    } else {
        label(c, u, UiF_Body, 20, 36, 68, 1028, 29, 1, UM_BRIGHT,
            world_text(l->late ? "Select a role and press Ready to join." : "Choose a role and click Ready. The inviter can start once everyone is ready."));
        snprintf(line, sizeof(line), world_text("Everyone controls %s's dungeon and gold. Other dungeons remain active."), l->member[0].name);
    }
    label(c, u, UiF_Body, 18, 36, 97, 1028, 26, 1, UM_EMBER, line);
    if (window_style == WinStyle_Classic) {
        um_well(c, st, 36*u, 132*u, 367*u, 454*u, 0);
        um_well(c, st, 383*u, 132*u, 1064*u, 454*u, 0);
    } else {
        um_card(c, st, 36*u, 132*u, 367*u, 454*u);
        um_card(c, st, 383*u, 132*u, 1064*u, 454*u);
    }
    label(c, u, UiF_Head, 18, 54, 134, 190, 36, 0, UM_GOLD, world_text("Player"));
    label(c, u, UiF_Head, 18, 250, 134, 64, 36, 1, UM_GOLD, world_text("Level"));
    label(c, u, UiF_Head, 18, 403, 134, 200, 36, 0, UM_GOLD, world_text("Roles"));
    label(c, u, UiF_Head, 18, 723, 134, 212, 36, 1, UM_GOLD, world_text("Player"));
    label(c, u, UiF_Head, 18, 941, 134, 112, 36, 1, UM_GOLD, world_text("Status"));
    um_rule(c, st, 50*u, 171*u, 353*u);
    um_rule(c, st, 396*u, 171*u, 1050*u);
    for (int i = 0; i < l->n; ++i) {
        const struct Member *p = &l->member[i];
        const int y = 171 + i*56;
        if (p->self)
            ui_fill_rrect(c, 44*u, (y+4)*u, 359*u, (y+53)*u, 6*u, UIC(220,132,42,46), UIC(188,92,30,38), false);
        const TbBool offline = p->state == HH_None;
        const char *status = p->state == HH_Invited || (l->playing && p->state == HH_Lobby) ? "Invited" :
            i == 0 && !l->playing ? "Inviter" : p->self ? "You" : "";
        if (offline)
            snprintf(line, sizeof(line), "%s · %s", world_text("Offline"), hh_role_name(p->role));
        else
            snprintf(line, sizeof(line), "%s", *status ? world_text(status) : "");
        if (p->syncing) spinner(c, u, 231, y+28, (LbTimerClock()/100)%8);
        label(c, u, UiF_Head, 21, 54, y, p->syncing ? 157 : 190, *line ? 36 : 56, 0, offline ? UM_DIM : p->self ? UM_GOLD_HI : UM_BRIGHT, p->name);
        if (*line)
            label(c, u, UiF_Body, 16, 54, y+30, 190, 19, 0, offline ? UM_DIM : UM_EMBER, line);
        snprintf(line, sizeof(line), "%d", p->level);
        label(c, u, UiF_Head, 21, 250, y, 64, 56, 1, offline ? UM_DIM : UM_LIGHT, line);
    }
    for (int i = 0; i < HH_ROLES; ++i) {
        const int y = 171 + i*56, owner = assigned(l, i+1);
        if (i)
            um_rule(c, st, 396*u, y*u, 1050*u);
        um_icon_draw(c, roles[i].icon, 400*u, (y+6)*u, 444*u, (y+50)*u, 0.94f, 1.0f);
        label(c, u, UiF_Head, 22, 453, y, 197, 56, 0, UM_BRIGHT, world_text(roles[i].name));
        const UiColour ink = v->tip == i+1 ? UM_GOLD_HI : UM_GOLD;
        ui_stroke_rrect(c, 661*u, (y+13)*u, 691*u, (y+43)*u, 15*u, max(1.f, 1.5f*u), ink);
        label(c, u, UiF_Head, 20, 661, y, 30, 56, 1, ink, "?");
        if (l->playing) {
            const struct Member *p = owner >= 0 ? &l->member[owner] : NULL;
            if (!p && i+1 != HH_KEEPER)
                for (int j = 0; j < l->n; ++j)
                    if (l->member[j].state == HH_Playing && hh_has_role(l->member[j].user, (enum HhRole)(i+1))) {
                        p = &l->member[j];
                        break;
                    }
            label(c, u, UiF_Head, 20, 723, y, 212, 56, 1, owner < 0 || p->state != HH_Playing ? UM_DIM : p->self ? UM_GOLD_HI : UM_TEXT,
                p ? p->name : world_text("Reserved"));
            if (enabled(v, BtnRole+i))
                button(v, BtnRole+i, "Swap roles", UmB_Normal);
            else if (l->request && owner >= 0)
                label(c, u, UiF_Body, 16, 941, y, 112, 56, 1, p->answer == HH_Yes ? UM_LIGHT : UM_SOFT,
                    p->answer == HH_Yes ? world_text("Yes") : p->answer == HH_No ? world_text("No") : "-");
        } else if (i + 1 == HH_KEEPER) {
            label(c, u, UiF_Body, 17, 723, y, 212, 56, 1, UM_SOFT, world_text("Last player online"));
            label(c, u, UiF_Body, 16, 941, y, 112, 56, 1, UM_DIM, world_text("Reserved"));
        } else if (owner < 0) {
            button(v, BtnRole+i, "Select Role", UmB_Normal);
            label(c, u, UiF_Body, 20, 941, y, 112, 56, 1, UM_DIM, "-");
        } else {
            const struct Member *p = &l->member[owner];
            label(c, u, UiF_Head, 21, 723, y, 212, 56, 1, p->self ? UM_GOLD_HI : UM_TEXT, p->name);
            if (p->ready) {
                ui_fill_rrect(c, 979*u, (y+10)*u, 1015*u, (y+46)*u, 18*u, UIC(66,145,76,235), UIC(30,84,48,235), false);
                um_tick(c, 997*u, (y+28)*u, 23*u, true, false);
            } else {
                label(c, u, UiF_Body, 16, 941, y, 112, 56, 1, UM_SOFT, world_text("Not ready"));
            }
        }
    }
    if (v->tip) {
        const int y = tip_y(v->tip);
        ui_fill_rrect(c, 398*u, y*u, 1050*u, (y+60)*u, 8*u, UIC(57,39,20,255), UIC(29,17,10,255), false);
        ui_stroke_rrect(c, 398*u, y*u, 1050*u, (y+60)*u, 8*u, max(1.f, 1.5f*u), UM_GOLD);
        label(c, u, UiF_Body, 19, 414, y, 620, 60, 1, UM_LIGHT, world_text(roles[v->tip-1].tip));
    }
}

static void controls(const struct View *v)
{
    const struct Lobby *l = &v->lobby;
    if (l->invitation || ui.confirm) {
        button(v, BtnAccept, ui.confirm ? "Confirm" : "Accept", UmB_Primary);
        button(v, BtnDecline, ui.confirm ? "Cancel" : "Decline", UmB_Normal);
        return;
    }
    if (l->playing) {
        if (l->owner) {
            button(v, BtnInvite, "Invite to Hellhound mode", UmB_Normal);
            for (int i = 0; i < l->n; ++i)
                if (!l->member[i].self) button(v, BtnRemove+i, "×", UmB_Normal);
        }
        if (l->request) {
            button(v, BtnReady, "Accept", UmB_Primary);
            button(v, BtnStart, l->proposer == l->member[l->self].user ? "Cancel" : "Decline", UmB_Normal);
        } else if (l->alert.kind) {
            button(v, BtnStart, "Go to location", UmB_Normal);
        }
        button(v, BtnClear, l->owner ? "Disband team" : "Leave Hellhound", UmB_Normal);
        button(v, BtnCancel, "Close", UmB_Primary);
        return;
    }
    button(v, BtnReady, l->member[l->self].ready ? "Unready" : "Ready", UmB_Primary);
    if (!l->late) button(v, BtnStart, "Start", UmB_Primary);
    button(v, BtnClear, "Unselect Role", UmB_Normal);
    button(v, BtnCancel, "Cancel", UmB_Normal);
}

void hh_ui_draw(void)
{
    struct View v;
    layout(&v);
    const float u = v.scale;
    const struct UmStyle st = {u, um_host_flat()};
    const TbBool classic = window_style == WinStyle_Classic;
    const TbBool typing = ui.typing;
    char rows[3][CHAT_LOBBY_COLS];
    const int lines = team_rows(rows, u);
    const char *input = typing ? ui.draft : world_text("Press Enter or click here to chat with your team");
    unsigned hash = um_hash("%d %d %d %d %d %s", v.hot, v.tip, (int)typing, v.lobby.start, (int)lbDisplay.MLeftButton, input);
    hash = um_hash("%u %d %d %d", hash, ui.confirm, v.lobby.owner, v.lobby.late);
    hash = um_hash("%u %u %d %d", hash, v.lobby.request_id, v.lobby.target, v.lobby.request);
    hash = um_hash("%u %d %u %d", hash, v.lobby.playing, v.lobby.alert.id, (int)get_local_view_type());
    for (int i = 0; i < v.lobby.n; ++i) {
        const struct Member *p = &v.lobby.member[i];
        hash = um_hash("%u %d %d", hash, p->answer, p->syncing ? (int)((LbTimerClock()/100)%8)+1 : 0);
        hash = um_hash("%u %d %s %d %d %d %d", hash, (int)p->self, p->name, p->level, p->state, p->role, p->ready);
    }
    for (int i = 0; i < lines; ++i)
        hash = um_hash("%u %s", hash, rows[i]);
    char key[96];
    snprintf(key, sizeof(key), "%u %d %d %d %d", hash, v.w, v.h, (int)st.flat + 2 * (int)classic, (int)v.lobby.invitation);
    ui.host.name = "hellhound";
    ui.host.slot = UmSl_Trade;
    if (classic) {
        /* The classic frame and footer are native sprites outside the cached roster. */
        const unsigned short flags = RendererGetDrawFlags();
        RendererSetDrawFlags(0);
        world_window_frame(v.x, v.y, v.w, v.h, max(8, (int)(u*18)));
        controls(&v);
        RendererSetDrawFlags(flags);
    }
    if (um_host_begin(&ui.host, v.w, v.h, key)) {
        const unsigned long t0 = LbTimerClock();
        struct UiCanvas *c = &ui.host.canvas;
        ui_canvas_clear(c);
        if (!classic) {
            ui_fill_rrect(c, 10*u, 10*u, v.w - 10*u, v.h - 10*u, 15*u, UIC(20,11,5,226), UIC(13,8,4,240), false);
            um_window(c, &st, 8*u, 8*u, v.w - 8*u, v.h - 8*u);
        }
        if (v.lobby.invitation || ui.confirm)
            invitation(&v, c, &st);
        else
            roster(&v, c, &st);
        if (!v.lobby.invitation && !ui.confirm && !v.lobby.late) {
            um_rule(c, &st, 36*u, 535*u, 1064*u);
            label(c, u, UiF_Head, 18, 40, 539, 134, 67, 0, UM_GOLD, world_text("Team chat"));
            for (int i = 0; i < lines; ++i)
                label(c, u, UiF_Body, 17, 188, 584-i*22, 860, 22, 0, UM_TEXT, rows[i]);
            um_well(c, &st, 36*u, 614*u, 1064*u, 652*u, 6*u);
            if (typing || v.hot == BtnChat)
                ui_stroke_rrect(c, 36*u, 614*u, 1064*u, 652*u, 6*u, max(1.f, u), UM_GOLD);
            char buf[PLAYER_MP_MESSAGE_LEN+4];
            snprintf(buf, sizeof(buf), "%s%s", input, typing ? "|" : "");
            const char *visible = buf;
            while (*visible && ui_text_width(UiF_Body, 17*u, 0, visible) > 998*u) {
                do ++visible; while ((*visible & 0xc0) == 0x80);
            }
            label(c, u, UiF_Body, 17, 50, 614, 998, 38, 0, typing ? UM_BRIGHT : UM_SOFT, visible);
        }
        if (!classic) controls(&v);
        um_host_painted(&ui.host, t0);
    }
    um_host_show(&ui.host, v.x, v.y);
}

#include "world_hellhound_party.inc"
