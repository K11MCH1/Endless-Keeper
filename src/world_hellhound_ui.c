/* Hellhound role lobby and invitation. */
#include "pre_inc.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "world_hellhound.h"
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

/* Only these short instructions travel between teammates, as numeric
   job IDs. The labels are translated independently on each client. */
static const char *const jobs[Hj_Count] = {
    "", "Build here", "Dig here", "Send Imps", "Move the Heart", "Manage creatures", "Research",
    "Trade", "THE PENTAGRAM", "Defend here", "Spells", "World Boss", "Scout here",
};

static const char *job_name(int job)
{
    return job > 0 && job < Hj_Count ? world_text(jobs[job]) : "";
}

const char *hh_job_role_name(int job)
{
    const int role = hh_job_role(job);
    return role ? world_text(roles[role-1].name) : "";
}

static const char *job_status(int progress)
{
    switch (progress) {
    case Hh_Taken: return world_text("Accepted");
    case Hh_Finished: return world_text("Done");
    case Hh_Declined: return world_text("Dismissed");
    case Hh_Expired: return world_text("Expired");
    default: return world_text("Request Sent");
    }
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
    int level, state, role, user, answer;
    TbBool ready, self;
};

struct Lobby {
    struct Member member[HH_TEAM];
    int n, self;
    TbBool invitation, start, playing;
    int request, proposer, target;
    uint32_t request_id;
    uint32_t session;
    struct HhOrder order;
    int from, count, compose;
    uint32_t next;
    TbBool busy;
    struct HhSignal alert, hint;
};

static struct {
    struct UmHost host;
    int tip, scroll;
    uint32_t session;
    TbBool preview, team;
    uint32_t seen_request, seen_alert, seen_hint, focus, seen_order[HH_TEAM];
    uint8_t seen_status[HH_TEAM];
    int compose;
    /* Buttons are reused when a task finishes or a vote starts. */
    int pressed, press_task, press_status;
    uint32_t press_order, press_vote;
    TbBool preview_orders;
    unsigned char state, role, cover;
    TbBool typing;
    char draft[PLAYER_MP_MESSAGE_LEN];
    char history[40][CHAT_LOBBY_COLS];
    int nlines;
} ui;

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
    ui.pressed = 0;
    ui.tip = 0;
    ui.focus = 0;
    ui.compose = 0;
    NetUserId ids[HH_TEAM];
    const int n = hh_members(game.hh_members[u].leader, ids);
    for (int i = 0; i < n; ++i) {
        const struct HhOrder *o = &game.hh_members[ids[i]].order;
        if (o->id && o->assignee == u && o->progress < Hh_Finished) {
            ui.focus = o->id;
            if (o->progress == Hh_Waiting)
                break;
        }
    }
    const struct HellhoundMember *me = &game.hh_members[u];
    if (!ui.focus && me->hint.kind && !me->order.id)
        ui.compose = me->hint.kind;
    if (!ui.focus && !ui.compose)
        ui.focus = me->order.id;
    if (me->alert.kind == EvKind_HeartAttacked)
        ui.focus = ui.compose = 0;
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
         ((ui.preview || game.hh_members[u].state == HH_Invited || hh_lobby_open(u)) &&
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
            p->state = HH_Lobby;
        }
        if (ui.preview_orders) {
            l->playing = true;
            l->member[0].user = 1;
            l->count = 3;
            l->next = 2;
            l->from = 3;
            l->order = (struct HhOrder){{12345, 67890}, 1, 0, Hj_Dig, 1, Hh_Waiting};
        }
        return;
    }
    const NetUserId u = get_local_user();
    const struct HellhoundMember *me = &game.hh_members[u];
    NetUserId ids[HH_TEAM];
    l->invitation = me->state == HH_Invited;
    l->session = me->session;
    l->n = hh_members(me->leader, ids);
    l->start = hh_can_start(u);
    l->playing = me->state == HH_Playing;
    if (l->playing && l->n) {
        const struct HellhoundMember *q = &game.hh_members[me->leader];
        l->request = q->request;
        l->request_id = q->request_id;
        l->proposer = q->proposer;
        l->target = q->target;
        if (!q->request) {
            l->busy = me->order.id != 0 || (me->next_ask && (int32_t)(me->next_ask - game.play_gameturn) > 0);
            l->hint = me->hint;
            l->alert = me->alert;
            if (!l->busy && ui.compose > 0 && ui.compose < Hj_Count && !hh_job_allowed(u, ui.compose))
                l->compose = ui.compose;
            uint32_t tasks[HH_TEAM] = {0};
            int page = -1;
            for (int i = 0; i < l->n; ++i) {
                const struct HhOrder *o = &game.hh_members[ids[i]].order;
                if (!o->id || (ids[i] != u && o->assignee != u))
                    continue;
                if (o->id == ui.focus && !l->compose) {
                    page = l->count;
                    l->from = i;
                    l->order = *o;
                }
                tasks[l->count++] = o->id;
            }
            if (l->count)
                l->next = tasks[(page+1) % l->count];
        }
    }
    for (int i = 0; i < l->n; ++i) {
        struct Member *p = &l->member[i];
        const struct HellhoundMember *m = &game.hh_members[ids[i]];
        if (m->home < 0 || m->home >= PLAYERS_COUNT)
            continue;
        snprintf(p->name, sizeof(p->name), "%s", get_player(m->home)->player_name);
        p->level = world_player_level(m->home);
        p->user = ids[i];
        p->answer = m->answer;
        p->state = m->state;
        p->role = m->role;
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
    BtnQueue, BtnBack, BtnRole, BtnTip = BtnRole + HH_ROLES, BtnCount = BtnTip + HH_ROLES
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
    const TbBool popup = v->lobby.invitation;
    const int sw = MyScreenWidth, sh = MyScreenHeight;
    const float w = popup ? 704 : 1100, h = popup ? 246 : 684;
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
        b[BtnChat] = (struct Box){36, 614, 1028, 38};
    }
    if (v->lobby.playing)
        for (int i = 0; i < HH_KEEPER - 1; ++i)
            b[BtnRole+i] = (struct Box){937, 179 + i * 56, 120, 40};
    if (v->lobby.playing && !v->lobby.request) {
        if (v->lobby.count && (!v->lobby.order.id || v->lobby.count > 1))
            b[BtnQueue] = (struct Box){854, 27, 210, 38};
        if (v->lobby.order.id || v->lobby.compose)
            b[BtnBack] = (struct Box){36, 27, 156, 38};
    }
    const float mx = (GetMouseX() - v->x) / u, my = (GetMouseY() - v->y) / u;
    for (int i = 1; i < BtnCount; ++i)
        if (mx >= b[i].x && mx < b[i].x+b[i].w && my >= b[i].y && my < b[i].y+b[i].h)
            v->hot = i;
    v->tip = v->hot >= BtnTip ? v->hot - BtnTip + 1 : ui.tip;
}

static TbBool enabled(const struct View *v, int id)
{
    const struct Member *me = &v->lobby.member[v->lobby.self];
    const struct Lobby *l = &v->lobby;
    if (l->playing) {
        if (id == BtnBack || id == BtnQueue)
            return v->buttons[id].w > 0;
        if (l->order.id) {
            if (id == BtnReady)
                return l->from != l->self && l->order.progress < Hh_Finished;
            if (id == BtnStart)
                return l->order.progress < Hh_Finished;
            if (id == BtnClear)
                return get_local_view_type() == PVT_DungeonTop;
            return id == BtnCancel || id == BtnChat;
        }
        if (l->compose) {
            if (id >= BtnRole && id < BtnTip)
                return id - BtnRole + 1 < HH_KEEPER && !hh_has_role(me->user, (enum HhRole)(id - BtnRole + 1));
            if (id == BtnStart)
                return hh_job_role(l->compose) != HH_Champion;
            return id == BtnReady || id == BtnClear || id == BtnCancel || id == BtnChat;
        }
        if (!l->request && id == BtnReady)
            return !l->busy && l->n > 1;
        if (!l->request && id == BtnStart)
            return l->alert.kind && get_local_view_type() == PVT_DungeonTop &&
                (l->alert.point.x || l->alert.point.y);
        if (id >= BtnRole && id < BtnTip) {
            const int role = id - BtnRole + 1;
            return !l->request && role != HH_KEEPER && role != me->role && assigned(l, role) >= 0;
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

static int first_job(NetUserId u, int role, int hint)
{
    if (hint && (!role || hh_job_role(hint) == role) && !hh_job_allowed(u, hint))
        return hint;
    for (int j = 1; j < Hj_Count; ++j)
        if ((!role || hh_job_role(j) == role) && !hh_job_allowed(u, j))
            return j;
    return 0;
}

static void visit_point(struct HhPoint p)
{
    if (get_local_view_type() == PVT_DungeonTop &&
        world_local_camera_to(subtile_coord_center(slab_subtile_center(p.x)), subtile_coord_center(slab_subtile_center(p.y))))
        ui.team = false;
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
    if (!enabled(v, id))
        return;
    do_sound_menu_click();
    const struct Lobby *l = &v->lobby;
    if (l->playing && id != BtnChat) {
        if (id == BtnQueue || id == BtnBack) {
            ui.focus = id == BtnQueue ? l->next : 0;
            ui.compose = 0;
            return;
        }
        if (id == BtnCancel) {
            ui.team = false;
            return;
        }
        if (l->order.id) {
            if (id == BtnReady)
                send_action(l->order.progress == Hh_Taken ? HH_Done : HH_Take, l->order.id);
            if (id == BtnStart)
                send_action(HH_Dismiss, l->order.id);
            if (id == BtnClear)
                visit_point(l->order.point);
            return;
        }
        if (l->compose) {
            if (id >= BtnRole) {
                ui.compose = first_job(me->user, id - BtnRole + 1, l->hint.kind);
            } else if (id == BtnReady) {
                send_action(HH_Ask, l->compose);
                ui.compose = 0;
            } else if (id == BtnStart) {
                int next = l->compose + 1;
                if (hh_job_role(next) != hh_job_role(l->compose))
                    next = first_job(me->user, hh_job_role(l->compose), 0);
                ui.compose = next;
            } else if (id == BtnClear) {
                ui.compose = 0;
            }
            return;
        }
        if (!l->request && id == BtnReady) {
            ui.compose = first_job(me->user, 0, l->hint.kind);
            return;
        }
        if (!l->request && id == BtnStart) {
            visit_point(l->alert.point);
            return;
        }
        switch (id) {
        case BtnReady: send_action(HH_Yes, v->lobby.request_id); break;
        case BtnStart: send_action(HH_No, v->lobby.request_id); break;
        case BtnClear: send_action(HH_Leave, 0); break;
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
    } else if (!v.lobby.invitation && (lbKeyOn[KC_RETURN] || lbKeyOn[KC_NUMPADENTER])) {
        clear_key_pressed(KC_RETURN);
        clear_key_pressed(KC_NUMPADENTER);
        click(&v, BtnChat);
    } else if (v.lobby.playing && v.lobby.count && lbKeyOn[KC_TAB]) {
        clear_key_pressed(KC_TAB);
        click(&v, BtnQueue);
    } else if (v.lobby.order.id && (lbKeyOn[KC_Y] || lbKeyOn[KC_N])) {
        /* The pointer is captured during possession. These keys answer
           tasks only, never role changes or a destructive vote. */
        const int id = lbKeyOn[KC_Y] ? BtnReady : BtnStart;
        clear_key_pressed(KC_Y);
        clear_key_pressed(KC_N);
        click(&v, id);
    } else if (lbKeyOn[KC_ESCAPE]) {
        clear_key_pressed(KC_ESCAPE);
        if (ui.tip)
            ui.tip = 0;
        else if (v.lobby.playing) {
            if (v.lobby.order.id || v.lobby.compose) {
                ui.focus = ui.compose = 0;
            } else {
                ui.team = false;
            }
        }
        else
            send_action(HH_Leave, 0);
    }
    if (wheel_scrolled_up || wheel_scrolled_down)
        ui.scroll = max(0, ui.scroll + (wheel_scrolled_up ? 1 : -1));
    const struct Lobby *l = &v.lobby;
    if (left_button_clicked) {
        ui.pressed = ui.typing ? BtnNone : v.hot;
        ui.press_vote = l->request_id;
        ui.press_order = l->order.id;
        ui.press_status = l->order.progress;
        ui.press_task = l->compose;
    }
    if (left_button_released) {
        if (!ui.typing && ui.pressed && ui.pressed == v.hot && ui.press_vote == l->request_id &&
            ui.press_order == l->order.id && ui.press_status == l->order.progress && ui.press_task == l->compose)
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
    if (strcmp(script, "preview") == 0 || strcmp(script, "orders") == 0) {
        ui.preview_orders = strcmp(script, "orders") == 0;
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
    if (state == HH_Playing && strchr(script, 'j')) {
        if (age >= 20 && !step && *script == '4' && strchr(script, 'c')) {
            set_packet_action(get_local_packet(), PckA_SetPlyrState, PSt_CreateDigger, 0, 0, 0);
            step = -1;
        }
        if (age >= 35 && step <= 0) {
            if (step < 0 && game.hh_members[get_local_user()].hint.kind != Hj_Imps)
                return;
            hh_ui_team();
            step = step < 0 ? 2 : 1;
        }
        if (!ui.team)
            return;
        struct View view;
        layout(&view);
        if (step == 1 && age >= 55 && *script == '4') {
            click(&view, BtnReady);
            step++;
        } else if (step == 2 && age >= 80 && *script == '4' && view.lobby.compose) {
            click(&view, BtnReady);
            step++;
        } else if (step == 1 && age >= 100 && *script == '1' && view.lobby.count) {
            click(&view, BtnQueue);
            step++;
        } else if (*script == '1' && ((step == 2 && age >= 180 && view.lobby.order.id) ||
                   (step == 3 && age >= 255 && view.lobby.order.progress == Hh_Taken))) {
            if (strchr(script, 'k'))
                lbKeyOn[KC_Y] = 1;
            else
                click(&view, BtnReady);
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
            if (role >= 1 && role <= HH_TEAM) {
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

static void notify_jobs(NetUserId u, const struct HellhoundMember *me)
{
    NetUserId ids[HH_TEAM];
    const int n = hh_members(me->leader, ids);
    const TbBool urgent = me->alert.kind == EvKind_HeartAttacked;
    /* Reserve the first six seconds of a Heart warning for the emergency.
       Other requests remain accessible from the panel in the meantime. */
    const TbBool priority = urgent && (int32_t)(me->alert.until - game.play_gameturn) > 6 * turns_per_second;
    for (int i = 0; i < n; ++i) {
        const struct HellhoundMember *from = &game.hh_members[ids[i]];
        const struct HhOrder *o = &from->order;
        if (!o->id || (ids[i] != u && o->assignee != u) || from->home < 0 || from->home >= PLAYERS_COUNT ||
            (ui.seen_order[i] == o->id && ui.seen_status[i] == o->progress))
            continue;
        ui.seen_order[i] = o->id;
        ui.seen_status[i] = o->progress;
        if (ui.team && ids[i] == u && o->progress == Hh_Waiting)
            ui.focus = o->id;
        if (!priority && (!ui.team || ui.focus != o->id)) {
            const char *tag = ids[i] == u || o->progress != Hh_Waiting ?
                job_status(o->progress) : get_player(from->home)->player_name;
            show_onscreen_msg(5 * turns_per_second, "%s · %s · Shift + Enter", tag, job_name(o->job));
        }
        if (getenv("KFX_HH_TEST"))
            SYNCLOG("Hellhound test: order %u job %d from %d to %d status %d on user %d", (unsigned)o->id,
                o->job, ids[i], o->assignee, o->progress, u);
    }
    if (me->hint.id && ui.seen_hint != me->hint.id && !priority) {
        ui.seen_hint = me->hint.id;
        show_onscreen_msg(4 * turns_per_second, "%s · %s · Shift + Enter",
            hh_job_role_name(me->hint.kind), job_name(me->hint.kind));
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
        ui.pressed = 0;
        ui.seen_request = ui.seen_alert = ui.seen_hint = ui.focus = 0;
        ui.compose = 0;
        memset(ui.seen_order, 0, sizeof(ui.seen_order));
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
        notify_jobs(u, m);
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
    const struct Box b = v->buttons[id];
    const float u = v->scale;
    const struct UmStyle st = {u, um_host_flat()};
    const int state = !enabled(v, id) ? UmS_Off : v->hot != id ? UmS_Normal :
        lbDisplay.MLeftButton ? UmS_Down : UmS_Hot;
    const char *text = world_text(caption);
    char shortcut[128];
    if (v->lobby.order.id && state != UmS_Off) {
        const char *key = id == BtnReady ? "Y" : id == BtnStart ? "N" : id == BtnQueue ? "Tab" : NULL;
        if (key) {
            snprintf(shortcut, sizeof(shortcut), "%s [%s]", text, key);
            text = shortcut;
        }
    }
    if (window_style == WinStyle_Classic) {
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
    snprintf(msg, sizeof(msg), world_text("%s wants to invite you into Hellhound Mode."), v->lobby.member[0].name);

    label(c, u, UiF_Head, 28, 25, 19, 654, 48, 1, UM_GOLD_HI, world_text("Hellhound Mode"));
    um_rule(c, st, 44*u, 70*u, 660*u);
    label(c, u, UiF_Body, 22, 32, 77, 640, 37, 1, UM_BRIGHT, msg);
    label(c, u, UiF_Body, 18, 32, 113, 640, 30, 1, UM_SOFT, world_text("Accept to choose a role. Only the inviter can start."));

}

static void roster(const struct View *v, struct UiCanvas *c, const struct UmStyle *st)
{
    const struct Lobby *l = &v->lobby;
    const float u = v->scale;
    char line[192];

    label(c, u, UiF_Head, 33, l->playing ? 258 : 36, 19, l->playing ? 584 : 1028, 50, 1, UM_GOLD_HI,
        world_text("Hellhound Mode"));
    if (l->playing && (l->compose || l->order.id)) {
        const int job = l->compose ? l->compose : l->order.job;
        const int role = hh_job_role(job);
        const char *recipient = "";
        for (int i = 0; i < l->n; ++i)
            if (l->order.id ? l->member[i].user == l->order.assignee :
                hh_has_role(l->member[i].user, (enum HhRole)role))
                recipient = l->member[i].name;
        if (l->compose)
            snprintf(line, sizeof(line), "%s   ·   %s   ·   %s", world_text(roles[role-1].name), recipient, job_name(job));
        else
            snprintf(line, sizeof(line), "%s   >   %s   ·   %s   ·   %s", l->member[l->from].name, recipient,
                job_name(job), job_status(l->order.progress));
        label(c, u, UiF_Head, 21, 36, 68, 1028, 29, 1, UM_BRIGHT, line);
        struct HhPoint point = l->order.point;
        if (l->compose) {
            if (l->hint.kind == job)
                point = l->hint.point;
            else
                world_user_view_slab(get_local_user(), &point.x, &point.y);
        }
        int64_t wx = 0, wy = 0;
        world_slab_to_world(point.x, point.y, &wx, &wy);
        snprintf(line, sizeof(line), "%s    ( %lld, %lld )", world_text(roles[role-1].name),
            (long long)wx, (long long)wy);
    } else if (l->playing && l->n && l->member[l->self].role > 0 && l->member[l->self].role <= HH_KEEPER) {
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
            snprintf(line, sizeof(line), "%s   %s   %d / %d", world_text(question), world_text("Yes"), yes, l->n/2+1);
        else if (l->alert.kind)
            snprintf(line, sizeof(line), "%s", alert_text(l->alert.kind));
        else if (l->hint.kind)
            snprintf(line, sizeof(line), "%s   ·   %s", world_text(roles[hh_job_role(l->hint.kind)-1].name),
                job_name(l->hint.kind));
        else
            snprintf(line, sizeof(line), "%s   ·   Shift + Enter", world_text(question));
        label(c, u, UiF_Body, 21, 36, 68, 1028, 29, 1, UM_BRIGHT, line);
        if (l->request == HH_Delete)
            snprintf(line, sizeof(line), "%s", world_text("!delete dungeon: the dungeon you play goes for good, and its ground is made again."));
        else
            snprintf(line, sizeof(line), "%s   ·   %s", l->member[l->self].name, world_text(roles[l->member[l->self].role-1].name));
    } else {
        label(c, u, UiF_Body, 20, 36, 68, 1028, 29, 1, UM_BRIGHT,
            world_text("Choose a role and click Ready. The inviter can start once everyone is ready."));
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
    label(c, u, UiF_Head, 18, 266, 134, 86, 36, 1, UM_GOLD, world_text("Level"));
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
        const char *status = p->state == HH_Invited ? "Invited" : i == 0 && !l->playing ? "Inviter" : p->self ? "You" : "";
        label(c, u, UiF_Head, 21, 54, y, 202, status[0] ? 36 : 56, 0, p->self ? UM_GOLD_HI : UM_BRIGHT, p->name);
        if (*status)
            label(c, u, UiF_Body, 16, 54, y+30, 202, 19, 0, p->state == HH_Invited ? UM_DIM : UM_EMBER, world_text(status));
        snprintf(line, sizeof(line), "%d", p->level);
        label(c, u, UiF_Head, 21, 266, y, 86, 56, 1, UM_LIGHT, line);
    }
    for (int i = 0; i < HH_ROLES; ++i) {
        const int y = 171 + i*56, owner = assigned(l, i+1);
        if (i)
            um_rule(c, st, 396*u, y*u, 1050*u);
        um_icon_draw(c, roles[i].icon, 400*u, (y+6)*u, 444*u, (y+50)*u, 0.94f, 1.0f);
        const int active_role = hh_job_role(l->compose ? l->compose : l->order.job);
        label(c, u, UiF_Head, 22, 453, y, 197, 56, 0, active_role == i+1 ? UM_GOLD_HI : UM_BRIGHT, world_text(roles[i].name));
        const UiColour ink = v->tip == i+1 ? UM_GOLD_HI : UM_GOLD;
        ui_stroke_rrect(c, 661*u, (y+13)*u, 691*u, (y+43)*u, 15*u, max(1.f, 1.5f*u), ink);
        label(c, u, UiF_Head, 20, 661, y, 30, 56, 1, ink, "?");
        if (l->playing) {
            const struct Member *p = owner >= 0 ? &l->member[owner] : NULL;
            if (!p && i+1 != HH_KEEPER)
                for (int j = 0; j < l->n; ++j)
                    if (hh_has_role(l->member[j].user, (enum HhRole)(i+1))) {
                        p = &l->member[j];
                        break;
                    }
            label(c, u, UiF_Head, 20, 723, y, 212, 56, 1, owner < 0 ? UM_DIM : p->self ? UM_GOLD_HI : UM_TEXT,
                p ? p->name : world_text("Reserved"));
            if (l->request && owner >= 0)
                label(c, u, UiF_Body, 16, 941, y, 112, 56, 1, p->answer == HH_Yes ? UM_LIGHT : UM_SOFT,
                    p->answer == HH_Yes ? world_text("Yes") : p->answer == HH_No ? world_text("No") : "-");
        } else if (i + 1 == HH_KEEPER) {
            label(c, u, UiF_Body, 17, 723, y, 212, 56, 1, UM_SOFT, world_text("Last player online"));
            label(c, u, UiF_Body, 16, 941, y, 112, 56, 1, UM_DIM, world_text("Reserved"));
        } else if (owner < 0) {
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
        const int y = v->tip < 4 ? 169 + v->tip*56 : 55 + v->tip*56;
        ui_fill_rrect(c, 398*u, y*u, 1050*u, (y+60)*u, 8*u, UIC(57,39,20,255), UIC(29,17,10,255), false);
        ui_stroke_rrect(c, 398*u, y*u, 1050*u, (y+60)*u, 8*u, max(1.f, 1.5f*u), UM_GOLD);
        label(c, u, UiF_Body, 19, 414, y, 620, 60, 1, UM_LIGHT, world_text(roles[v->tip-1].tip));
    }
}

static void controls(const struct View *v)
{
    const struct Lobby *l = &v->lobby;
    if (l->invitation) {
        button(v, BtnAccept, "Accept", UmB_Primary);
        button(v, BtnDecline, "Decline", UmB_Normal);
        return;
    }
    if (l->playing) {
        if (enabled(v, BtnQueue))
            button(v, BtnQueue, l->order.id ? "Next request" : "Requests", UmB_Normal);
        if (enabled(v, BtnBack))
            button(v, BtnBack, "Back", UmB_Normal);
        if (l->order.id || l->compose) {
            if (l->compose) {
                for (int i = 0; i < HH_KEEPER-1; ++i)
                    if (enabled(v, BtnRole+i))
                        button(v, BtnRole+i, "Choose", hh_job_role(l->compose) == i+1 ? UmB_Primary : UmB_Normal);
                button(v, BtnReady, "Send request", UmB_Primary);
                button(v, BtnStart, "Next task", UmB_Normal);
                button(v, BtnClear, "Cancel", UmB_Normal);
            } else {
                if (l->from != l->self)
                    button(v, BtnReady, l->order.progress == Hh_Taken ? "Done" : "Accept", UmB_Primary);
                button(v, BtnStart, l->from == l->self ? "Cancel" : "Decline", UmB_Normal);
                button(v, BtnClear, "Go to location", UmB_Normal);
            }
            button(v, BtnCancel, "Close", UmB_Normal);
            return;
        }
        if (l->request) {
            button(v, BtnReady, "Accept", UmB_Primary);
            button(v, BtnStart, l->proposer == l->member[l->self].user ? "Cancel" : "Decline", UmB_Normal);
        } else {
            button(v, BtnReady, "Request help", UmB_Primary);
            if (l->alert.kind)
                button(v, BtnStart, "Go to location", UmB_Normal);
            for (int i = 0; i < HH_KEEPER - 1; ++i)
                if (enabled(v, BtnRole+i))
                    button(v, BtnRole+i, "Swap roles", UmB_Normal);
        }
        button(v, BtnClear, "Leave Hellhound", UmB_Normal);
        button(v, BtnCancel, "Close", UmB_Primary);
        return;
    }
    for (int i = 0; i < HH_ROLES; ++i)
        if (i + 1 != HH_KEEPER && assigned(l, i+1) < 0)
            button(v, BtnRole+i, "Select Role", UmB_Normal);
    button(v, BtnReady, l->member[l->self].ready ? "Unready" : "Ready", UmB_Primary);
    button(v, BtnStart, "Start", UmB_Primary);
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
    hash = um_hash("%u %u %d %d", hash, v.lobby.request_id, v.lobby.target, v.lobby.request);
    hash = um_hash("%u %d %u %d %d %d %d %u %u %d", hash, v.lobby.compose, v.lobby.order.id,
        v.lobby.order.progress, v.lobby.count, v.lobby.from, (int)v.lobby.busy, v.lobby.hint.id, v.lobby.alert.id,
        (int)get_local_view_type());
    for (int i = 0; i < v.lobby.n; ++i) {
        const struct Member *p = &v.lobby.member[i];
        hash = um_hash("%u %d", hash, p->answer);
        hash = um_hash("%u %d %s %d %d %d %d", hash, (int)p->self, p->name, p->level, p->state, p->role, p->ready);
    }
    for (int i = 0; i < lines; ++i)
        hash = um_hash("%u %s", hash, rows[i]);
    char key[96];
    snprintf(key, sizeof(key), "%u %d %d %d %d", hash, v.w, v.h, (int)st.flat + 2 * (int)classic, (int)v.lobby.invitation);
    ui.host.name = "hellhound";
    ui.host.slot = UmSl_Trade;
    if (classic) {
        /* Native frame and gold bars must be redrawn under the cached text,
           original role icons and ticks, including on the software renderer. */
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
            controls(&v);
        }
        if (v.lobby.invitation)
            invitation(&v, c, &st);
        else {
            roster(&v, c, &st);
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
        um_host_painted(&ui.host, t0);
    }
    um_host_show(&ui.host, v.x, v.y);
}
