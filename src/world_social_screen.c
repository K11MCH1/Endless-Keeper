/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_social_screen.c
 *     Endless worlds: the Social screen (the Keeper panel's Social tab opens it, as Upgrades opens the Pentagram's).
 * @par Purpose:
 *     The user's design, 2026-12-01: a list with columns and rows of the enemy keepers met and the players of an online
 *     world - a small portrait, the name ("(ai)" after a computer keeper's), level, creatures, rooms, spells, traps,
 *     time played and last online (a player's; online now: a green pulsing orb "with a particle effect, not just a
 *     sphere object"). Rows are highlighted by a click; a scroll bar at the right, its thumb dragged with the mouse
 *     held; a right click on a row: Send Message (not made yet), Friend Request (Remove Friend once friends), Profile
 *     (the Keeper panel's Profile of that player over this screen, with only Exit) - greyed out for a computer keeper.
 *     Players first, in the order they first came in, then the keepers in the order met. Under the list: Accept
 *     Friend Requests (off at first) and Requests (a sphere with how many wait) opening a small window of names, each
 *     with Refuse and Accept. A request to a player who does not accept them: "Player cannot receive Friend Request"
 *     fades in under the menu's Friend Request, stays 2.5 seconds and fades out.
 *
 *     Painted in the Molten look with ui_paint.c (true colour on OpenGL/Vulkan, the palette in software) as three
 *     pictures: the screen (its base - background, cards, the columns' heads - and its parts, painted again only where
 *     something changed), the online orbs' strip (the only thing that moves: a narrow picture painted 30 times a
 *     second while an orb is on the screen) and the menu or the Requests window over them. The numbers come from
 *     game.world_social (world_social.c), the same on a thin client.
 *
 * Test hooks: KFX_WORLD_SOCIALTEST=turn opens it that many turns after the first and goes through it (the file's end);
 *     KFX_WORLD_SOCIALFAKE=n adds n made-up players to the list (shown only, to see the scroll bar and the orbs);
 *     KFX_WORLD_SOCIALNET="what@turn,..." (a joined player: turns from its first) does what a player would: open, log,
 *     accept1/accept0 (the switch), menureq:<name> (the menu's Friend Request on that player's row), acceptfrom:<name>,
 *     refusefrom:<name>, remove:<name> (the menu's Remove Friend), eye (the newest Friend Request notice's eye), reqwin.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_text.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "world_social_screen.h"
#include "world_social.h"
#include "player_profile.h"
#include "player_card.h"
#include "world_colours.h"
#include "world_side_panel.h"
#include "gui_frontmenu.h"
#include "gui_frontbtns.h"
#include "dungeon_data.h"
#include "thing_data.h"
#include "world_trade.h"
#include "bflib_basics.h"
#include "bflib_datetm.h"
#include "bflib_mouse.h"
#include "bflib_keybrd.h"
#include "bflib_video.h"
#include "kjm_input.h"
#include "game_legacy.h"
#include "player_data.h"
#include "net_state.h"
#include "packets.h"
#include "frontend.h"
#include "ui_paint.h"
#include "ui_molten.h"
#include "world_stream.h"
#include "world_progress.h"
#include "world_keeper_panel.h"
#include "local_camera.h"
#include "map_events.h"
#include "frontmenu_ingame_evnt.h"
#include "bflib_vidraw.h"
#include "bflib_planar.h"
#include "vidmode.h"
#include "config_keeperfx.h"
#include "kfx/renderer/RendererManager.h"
#include "custom_sprites.h"
#include "creature_graphics.h"
#include "front_simple.h"
#include "gui_draw.h"
#include "sprites.h"
#include "world_creature_window.h"
#include "bflib_guibtns.h"
#include "bflib_sound.h"
#include "config_sounds.h"
#include "world_rules.h"
#include "world_hellhound.h"
#include "post_inc.h"

#define SS_ROWS_MAX (PLAYERS_MAX + WORLD_SOCIAL_SEEN + 64)
#define SS_COLS 10
#define SS_NOTE_IN 250UL
#define SS_NOTE_HOLD 2500UL
#define SS_NOTE_OUT 250UL
#define SS_MENU_ITEMS 5
#define SS_REQ_ROWS 6
#define SS_LAST_PAD 14.0f  /* Last Online's right margin (units) */

enum SsCol { SsC_Face = 0, SsC_Name, SsC_Level, SsC_Creatures, SsC_Rooms, SsC_Spells, SsC_Traps, SsC_Played, SsC_Last, SsC_Ping };
/* the hot spots of the screen (besides the rows) */
enum SsHot { SsH_None = 0, SsH_Back, SsH_Toggle, SsH_Requests, SsH_Bar, SsH_Row };

struct SsRow {
    int key;                /* a player: its seat; a computer keeper: 1000 + world index */
    TbBool human, fake, self;
    PlayerNumber seat;      /* a player's seat (PLAYER_NONE: a keeper) */
    int32_t keeper;         /* a keeper's world index + 1 */
    char name[40];
    uint8_t rgb[3], pixel;
    int portrait;
    int level;              /* -1: not known */
    int creatures, rooms, spells, traps; /* -1: not known */
    long played;            /* turns (-1: not a player) */
    int online;             /* 1 online, 0 not, -1 not a player */
    uint32_t last_online;
    int ping;               /* ms (-1: not known: offline, a computer keeper) */
    TbBool friend_;
    uint32_t order;
};

static struct {
    TbBool open;
    int sw, sh;
    float u;
    TbBool compact;
    /* layout (pixels) */
    float top, pad;
    float card[4], opts[4];         /* the list's card and the options' card */
    float list[4];                  /* where the rows are */
    float bar[4];                   /* the scroll bar */
    float col_x[SS_COLS + 1];       /* the columns' left edges (and the last one's right) */
    float row_h;
    int rows_shown;                 /* rows that fit */
    float career[4], back[4], toggle[4], req[4], close[4], invite[4], confirm[4];
    TbBool inviting;
    PlayerNumber targets[HH_GUESTS];
    int ntargets;
    uint32_t invite_session;
    /* the list */
    struct SsRow rows[SS_ROWS_MAX];
    int nrows;
    int first;                      /* the row at the top */
    int selected;                   /* a row's key (-1: none) */
    /* the bar's drag */
    TbBool bar_drag, was_down, dragged;
    float grab_y;
    int grab_first;
    /* the menu */
    TbBool menu_open;
    int menu_key;
    float menu_x, menu_y;           /* where it was asked for */
    float menu_r[4];                /* where it is (the screen) */
    float item_r[SS_MENU_ITEMS][4];
    TbBool coop_preview;
    int note_item;                  /* the item a note fades in under (-1: none) */
    unsigned long note_at;          /* when it began (ms) */
    char note[80];
    TbBool note_good;
    /* the Requests window */
    TbBool req_open;
    int req_first;
    float req_r[4];
    float req_btn[SS_REQ_ROWS][2][4]; /* Refuse, Accept */
    PlayerNumber req_seat[SS_REQ_ROWS];
    float req_close[4];
    PlayerBitFlags answered;        /* requests answered here, until the server's state says so */
    unsigned long answered_at;
    /* Accept Friend Requests as asked here, until the server's state says so */
    int accept_wish;                /* -1: none */
    unsigned long accept_at;
    unsigned long toggle_anim;      /* when the switch began to slide (ms) */
    int fake;                       /* KFX_WORLD_SOCIALFAKE */
} ss = {.selected = -1, .accept_wish = -1, .note_item = -1, .fake = -1};

static struct UmHost ss_host, ss_orb_host, ss_over_host;

/******************************************************************************/
/* Allied friends' Dungeon Heart teleport tab (middle-right edge of the screen) */

static int fh_strip_box[5]; /* {x, y, w, h, handle_w} */
static TbBool fh_drawer;
static float fh_slide;
static TbClockMSec fh_slide_time;
static PlayerNumber fh_friends[PLAYERS_MAX];
static int fh_friend_count;

static int fh_collect_friends(PlayerNumber *out, int cap)
{
    const PlayerNumber me = my_player_number;
    if (!world_endless_active() || (me < 0) || (me >= PLAYERS_MAX))
        return 0;
    int n = 0;
    for (PlayerNumber p = 0; (p < PLAYERS_MAX) && (n < cap); p++)
    {
        if ((p != me) && world_social_friends(me, p))
            out[n++] = p;
    }
    return n;
}

static TbBool fh_heart_pos(PlayerNumber p, MapCoord *hx, MapCoord *hy)
{
    if ((p < 0) || (p >= PLAYERS_MAX))
        return false;
    const struct Thing *heartng = get_player_soul_container(p);
    if (thing_exists(heartng))
    {
        *hx = heartng->mappos.x.val;
        *hy = heartng->mappos.y.val;
        return true;
    }
    if ((world_social_state()->heart_x[p] != 0) || (world_social_state()->heart_y[p] != 0))
    {
        *hx = (MapCoord)world_social_state()->heart_x[p];
        *hy = (MapCoord)world_social_state()->heart_y[p];
        return true;
    }
    return false;
}

void world_social_view_heart(int seat)
{
    MapCoord x, y;
    if (fh_heart_pos(seat,&x,&y)) jump_local_camera_to_position(x,y);
}

static void fh_strip_click(struct GuiButton *gbtn)
{
    (void)gbtn;
    if (fh_strip_box[2] <= 0 || fh_friend_count <= 0)
        return;
    if (GetMouseX() < fh_strip_box[0] + fh_strip_box[4])
    {
        fh_drawer = !fh_drawer;
        fh_slide_time = LbTimerClock();
        return;
    }
    if (!fh_drawer)
        return;
    const int row = (GetMouseY() - fh_strip_box[1]) * fh_friend_count / max(1, fh_strip_box[3]);
    if ((row < 0) || (row >= fh_friend_count))
        return;
    MapCoord hx = 0, hy = 0;
    if (!fh_heart_pos(fh_friends[row], &hx, &hy))
        return;
    jump_local_camera_to_position(hx, hy);
    fh_drawer = false;
    fh_slide_time = LbTimerClock();
}

static void fh_strip_button(struct GuiButton *gbtn)
{
    (void)gbtn; /* drawn by world_friend_hearts_draw */
}

static void fh_strip_maintain(struct GuiButton *gbtn)
{
    struct GuiMenu *gmnu = get_active_menu(gbtn->gmenu_idx);
    if (fh_strip_box[2] > 0)
    {
        gbtn->scr_pos_x = fh_strip_box[0];
        gbtn->scr_pos_y = fh_strip_box[1];
        gbtn->pos_x = fh_strip_box[0];
        gbtn->pos_y = fh_strip_box[1];
        gbtn->width = fh_strip_box[2];
        gbtn->height = fh_strip_box[3];
        gbtn->flags |= LbBtnF_Visible | LbBtnF_Enabled;
        if (gmnu != NULL)
        {
            gmnu->pos_x = fh_strip_box[0];
            gmnu->pos_y = fh_strip_box[1];
            gmnu->width = fh_strip_box[2];
            gmnu->height = fh_strip_box[3];
        }
    } else
    {
        gbtn->scr_pos_x = -4000;
        gbtn->pos_x = -4000;
        gbtn->flags &= ~(LbBtnF_Visible | LbBtnF_Enabled);
    }
}

static struct GuiButtonInit world_friend_hearts_buttons[] = {
  {LbBtnT_NormalBtn, BID_DEFAULT, 0, 0, fh_strip_click, NULL, NULL, 0, 0, 0, 0, 0, 200, 24, fh_strip_button, 0, GUIStr_Empty, 0, {.lval = 102}, 0, fh_strip_maintain },
  {              -1, BID_DEFAULT, 0, 0, NULL,           NULL, NULL, 0, 0, 0, 0, 0,   0,  0, NULL,            0, 0,            0, {0},           0, NULL },
};

struct GuiMenu world_friend_hearts_menu =
 { GMnu_FRIEND_HEARTS_BAR, 0, 1, world_friend_hearts_buttons, 9999, 200, 200, 24, NULL, 0, NULL, NULL, 0, 0, 0,};

void world_friend_hearts_local_turn(void)
{
    PlayerNumber tmp[PLAYERS_MAX];
    const TbBool want = fh_collect_friends(tmp, PLAYERS_MAX) > 0;
    if (want && !menu_is_active(GMnu_FRIEND_HEARTS_BAR))
        turn_on_menu(GMnu_FRIEND_HEARTS_BAR);
    else if (!want && menu_is_active(GMnu_FRIEND_HEARTS_BAR))
        turn_off_menu(GMnu_FRIEND_HEARTS_BAR);
    if (!want)
    {
        fh_drawer = false;
        fh_slide = 0.f;
        fh_strip_box[2] = 0;
        fh_friend_count = 0;
    }
}

void world_friend_hearts_draw(TbBool hidden)
{
    fh_strip_box[2] = 0;
    if (hidden || !world_endless_active())
        return;
    fh_friend_count = fh_collect_friends(fh_friends, PLAYERS_MAX);
    if (fh_friend_count <= 0)
    {
        fh_drawer = false;
        fh_slide = 0.f;
        return;
    }
    const TbClockMSec now = LbTimerClock();
    const float step = min(1.f, (float)(now - fh_slide_time) / 260.f);
    fh_slide_time = now;
    fh_slide = fh_drawer ? min(1.f, fh_slide + step) : max(0.f, fh_slide - step);
    const float open = fh_slide * fh_slide * (3.f - 2.f * fh_slide);
    char buf[PLAYERS_MAX][96];
    const char *labels[PLAYERS_MAX];
    TbBool enabled[PLAYERS_MAX] = {0};
    for (int k = 0; k < fh_friend_count; k++)
    {
        const PlayerNumber p = fh_friends[k];
        const struct PlayerInfo *player = get_player(p);
        const char *name = ((player != NULL) && (player->player_name[0] != 0)) ? player->player_name : world_text("Keeper");
        snprintf(buf[k], sizeof(buf[k]), world_text("Go to %s's Heart"), name);
        labels[k] = buf[k];
        MapCoord hx = 0, hy = 0;
        if (fh_heart_pos(p, &hx, &hy))
            enabled[k] = true;
    }
    world_side_friend_hearts_strip(labels, fh_friend_count, enabled, open, fh_strip_box);
}

void world_friend_hearts_reset(void)
{
    fh_drawer = false;
    fh_slide = 0.f;
    fh_slide_time = 0;
    fh_friend_count = 0;
    memset(fh_strip_box, 0, sizeof(fh_strip_box));
}

TbBool world_social_screen_open(void)
{
    return ss.open && world_endless_active() && !netstate_dedicated();
}

void world_social_screen_show(void)
{
    if (!world_endless_active() || netstate_dedicated())
        return;
    if (world_keeper_panel_open())
        world_keeper_panel_close();
    if (!ss.open)
    {
        ss.open = true;
        ss.first = 0;
        ss.menu_open = false;
        ss.req_open = false;
        ss.bar_drag = false;
        ss.note_item = -1;
        SYNCLOG("World: the Social screen opens");
    }
}

void world_social_screen_invite(void)
{
    if (!hh_open_slots(get_local_user())) return;
    world_social_screen_show();
    ss.inviting = true;
    ss.invite_session = game.hh_members[get_local_user()].session;
    ss.ntargets = 0;
    ss.selected = -1;
}

void world_social_screen_close(void)
{
    if (!ss.open)
        return;
    if (world_keeper_panel_open())
        world_keeper_panel_close();
    ss.coop_preview = false;
    ss.open = false;
    ss.inviting = false;
    ss.ntargets = 0;
    ss.menu_open = false;
    ss.req_open = false;
    profile_close();
    um_host_forget(&ss_host);
    um_host_forget(&ss_orb_host);
    um_host_forget(&ss_over_host);
    SYNCLOG("World: the Social screen closes");
}

/******************************************************************************/
/* The rows */

static int ss_cmp_order(const void *a, const void *b)
{
    const struct SsRow *x = (const struct SsRow *)a, *y = (const struct SsRow *)b;
    if (x->self != y->self)
        return x->self ? -1 : 1;
    if (x->human != y->human)
        return x->human ? -1 : 1;
    return (x->order < y->order) ? -1 : ((x->order > y->order) ? 1 : 0);
}

static void ss_build_rows(void)
{
    const struct WorldSocial *ws = world_social_state();
    const PlayerNumber me = my_player_number;
    ss.nrows = 0;
    for (PlayerNumber p = 0; (p < PLAYERS_COUNT) && (p < PLAYERS_MAX) && (ss.nrows < SS_ROWS_MAX); p++)
    {
        const struct WorldSocialSeat *s = &ws->seats[p];
        const TbBool is_me = (p == me);
        const struct PlayerInfo *player = get_player(p);
        if (is_me)
        {
            if (!player_exists(player))
                continue;
        }
        else if ((s->kind != WSoK_Human) || (s->joined == 0))
            continue;
        struct SsRow *r = &ss.rows[ss.nrows++];
        memset(r, 0, sizeof(*r));
        r->key = p;
        r->human = true;
        r->self = is_me;
        r->seat = p;
        if (world_display_colour_rgb(p, r->rgb, r->rgb+1, r->rgb+2))
            r->pixel = world_display_flash_colour(p);
        snprintf(r->name, sizeof(r->name), "%s", ((player != NULL) && (player->player_name[0] != 0)) ? player->player_name : world_text("Keeper"));
        r->portrait = world_player_stats(p)->portrait;
        r->level = world_player_level(p);
        const TbBool has_counts = (s->joined != 0) || (s->kind == WSoK_Human);
        r->creatures = has_counts ? s->creatures : -1;
        r->rooms = has_counts ? s->rooms : -1;
        r->spells = has_counts ? s->spells : -1;
        r->traps = has_counts ? s->traps : -1;
        r->played = (long)world_player_stats(p)->play_turns;
        r->online = (is_me || s->online) ? 1 : 0;
        r->last_online = s->last_online;
        r->ping = (r->online && has_counts) ? world_social_ping_ms(s) : -1;
        r->friend_ = !is_me && world_social_friends(me, p);
        r->order = is_me ? 0 : s->joined;
    }
    if ((me >= 0) && (me < PLAYERS_MAX))
    {
        const struct WorldSocialSeat *s = &ws->seats[me];
        for (int i = 0; (i < WORLD_SOCIAL_SEEN) && (ss.nrows < SS_ROWS_MAX); i++)
        {
            if (s->seen[i].keeper == 0)
                continue;
            struct SsRow *r = &ss.rows[ss.nrows++];
            memset(r, 0, sizeof(*r));
            r->key = 1000 + s->seen[i].keeper;
            r->seat = PLAYER_NONE;
            r->keeper = s->seen[i].keeper;
            world_social_keeper_name(r->keeper, r->name, sizeof(r->name));
            r->level = r->creatures = r->rooms = r->spells = r->traps = -1;
            r->played = -1;
            r->online = -1;
            r->ping = -1;
            r->order = s->seen[i].turn;
            TbBool undead = false;
            for (int k = 0; k < WORLD_SOCIAL_KEEPERS; k++)
            {
                const struct WorldSocialKeeper *wk = &ws->keepers[k];
                if (wk->keeper != r->keeper)
                    continue;
                undead = wk->undead;
                r->portrait = wk->portrait;
                r->level = wk->level;
                r->creatures = wk->creatures;
                r->rooms = wk->rooms;
                r->spells = wk->spells;
                r->traps = wk->traps;
                break;
            }
            world_keeper_name_colour(undead ? 0 : r->keeper, r->rgb, &r->pixel);
        }
    }
    /* test switch KFX_WORLD_SOCIALFAKE=n: made-up players (shown only) */
    if (ss.fake < 0)
    {
        const char *v = getenv("KFX_WORLD_SOCIALFAKE");
        ss.fake = (v != NULL) ? max(0, min(atoi(v), 60)) : 0;
    }
    static const char *const fake_names[] = {"Grimbald", "Asheka", "Nyx", "Torvald", "Morgana", "Bramble", "Vexia", "Ulric"};
    static const int fake_faces[] = {5, 13, 21, 9, 15, 2, 20, 11};
    for (int i = 0; (i < ss.fake) && (ss.nrows < SS_ROWS_MAX); i++)
    {
        struct SsRow *r = &ss.rows[ss.nrows++];
        memset(r, 0, sizeof(*r));
        r->key = 5000 + i;
        r->human = true;
        r->fake = true;
        r->seat = PLAYER_NONE;
        snprintf(r->name, sizeof(r->name), "%s %d", fake_names[i % 8], i + 1);
        r->portrait = fake_faces[i % 8];
        r->level = 1 + (i * 7) % 40;
        r->creatures = 3 + (i * 5) % 48;
        r->rooms = 4 + (i * 3) % 30;
        r->spells = 2 + i % 14;
        r->traps = (i * 4) % 25;
        r->played = (long)(i + 1) * 20 * 60 * 37;
        r->online = (i % 3 == 0) ? 1 : 0;
        r->last_online = (ws->now > 0) ? ws->now - (uint32_t)(i * 2900) : 0;
        r->ping = (r->online > 0) ? 18 + (i * 37) % 260 : -1;
        r->friend_ = (i % 4 == 1);
        r->order = 100000 + i;
    }
    /* Lift dark ink on the dark panel without changing hue. */
    for (int i = 0; i < ss.nrows; ++i)
    {
        uint8_t *rgb = ss.rows[i].rgb;
        if (ss.rows[i].pixel && rgb[0] + 2 * rgb[1] + rgb[2] < 560)
            for (int c = 0; c < 3; ++c)
                rgb[c] += (255 - rgb[c]) / 4;
    }
    qsort(ss.rows, (size_t)ss.nrows, sizeof(ss.rows[0]), ss_cmp_order);
}

static const struct SsRow *ss_row_by_key(int key)
{
    for (int i = 0; i < ss.nrows; i++)
        if (ss.rows[i].key == key)
            return &ss.rows[i];
    return NULL;
}

/******************************************************************************/
/* The layout */

static TbBool ssc_on(void);
static void ssc_layout(void);
static int ssc_thumb_len(void);
static int ssc_cap_at(int mx, int my);

static const struct HellhoundMember *ss_group(void)
{
    const NetUserId me = get_local_user();
    return me > 0 && me < MAX_NET_USERS && game.hh_members[me].leader ? &game.hh_members[me] : NULL;
}

static int ss_invite_limit(void)
{
    return ss.invite_session ? hh_open_slots(get_local_user()) : HH_GUESTS;
}

static const char *ss_invite_label(void)
{
    if (ss.inviting && ss.invite_session) return world_text("Cancel");
    const struct HellhoundMember *group = ss_group();
    if (group)
        return world_text(group->state == HH_Playing ? "Hellhound Mode" : "Cancel invitations");
    return world_text("Invite to Hellhound mode");
}

static TbBool ss_can_invite(PlayerNumber p)
{
    if (p < 0 || p >= PLAYERS_COUNT || p == my_player_number)
        return false;
    const struct WorldSocial *ws = world_social_state();
    if (ws->invite[p] || ws->invite[my_player_number])
        return false;
    for (PlayerNumber q = 0; q < PLAYERS_COUNT; ++q)
        if (ws->invite[q] == p+1 || ws->invite[q] == my_player_number+1)
            return false;
    const struct WorldSocialSeat *s = &ws->seats[p];
    const NetUserId u = get_player_primary_user(get_player(p));
    return s->kind == WSoK_Human && s->online && u > 0 && u < MAX_NET_USERS &&
        game.hh_members[u].state == HH_None && !game.hh_dungeon[p] && get_player(p)->victory_state == VicS_Undecided;
}

static int ss_target(PlayerNumber p)
{
    for (int i = 0; i < ss.ntargets; ++i)
        if (ss.targets[i] == p)
            return i;
    return -1;
}

static TbBool ss_selected(const struct SsRow *row)
{
    return ss.inviting ? row->human && ss_target(row->seat) >= 0 : row->key == ss.selected;
}

static void ss_layout(void)
{
    if (ss.inviting && ss.invite_session) {
        if (!ss_group() || ss_group()->session != ss.invite_session || !hh_is_owner(get_local_user())) {
            ss.inviting = false;
            ss.ntargets = 0;
        }
        ss.ntargets = min(ss.ntargets, ss_invite_limit());
    }
    for (int i = ss.ntargets - 1; i >= 0; --i)
        if (!ss_can_invite(ss.targets[i]))
            ss.targets[i] = ss.targets[--ss.ntargets];
    if (ssc_on())
    {
        ssc_layout();
        return;
    }
    ss.sw = (int)MyScreenWidth;
    ss.sh = (int)MyScreenHeight;
    const float scale = ui_scale_percent > 0 ? ui_scale_percent / 100.0f : 1.0f;
    const float limit = min(ss.sw / 1040.0f, ss.sh / 560.0f);
    const float u = max(0.55f, min(limit, min(1.6f, min(ss.sw / 1920.0f, ss.sh / 1080.0f)) * scale));
    ss.u = u;
    ss.compact = (ss.sw < 1100) || (ss.sh < 640);
    ss.top = 84.0f * u;
    ss.pad = (ss.compact ? 14.0f : 28.0f) * u;
    const float maxw = 1560.0f * u;
    const float x0 = max(ss.pad, ((float)ss.sw - maxw) * 0.5f), x1 = (float)ss.sw - x0;
    const float opts_h = 76.0f * u, gap = 14.0f * u;
    ss.card[0] = x0;
    ss.card[1] = ss.top + gap;
    ss.card[2] = x1;
    ss.card[3] = (float)ss.sh - ss.pad - opts_h - gap;
    ss.opts[0] = x0;
    ss.opts[1] = ss.card[3] + gap;
    ss.opts[2] = x1;
    ss.opts[3] = (float)ss.sh - ss.pad;
    const float in = 14.0f * u, head_h = 36.0f * u, bw = 12.0f * u;
    ss.row_h = (ss.compact ? 46.0f : 58.0f) * u;
    ss.list[0] = ss.card[0] + in;
    ss.list[1] = ss.card[1] + in + head_h;
    ss.list[2] = ss.card[2] - in - bw - 10.0f * u;
    ss.list[3] = ss.card[3] - in;
    ss.bar[0] = ss.card[2] - in - bw;
    ss.bar[1] = ss.list[1];
    ss.bar[2] = ss.card[2] - in;
    ss.bar[3] = ss.list[3];
    ss.rows_shown = max(1, (int)floorf((ss.list[3] - ss.list[1]) / ss.row_h));
    /* the columns: fixed widths (units) shrunk to leave the name at least 150 units */
    static const float fixed[SS_COLS] = {64, 0, 84, 112, 88, 88, 84, 132, 178, 84};
    float sum = 0.0f;
    for (int c = 0; c < SS_COLS; c++)
        sum += fixed[c];
    const float avail = ss.list[2] - ss.list[0];
    const float k = min(1.0f, max(0.45f, (avail - 150.0f * u) / (sum * u)));
    const float name_w = max(60.0f * u, avail - sum * u * k);
    float x = ss.list[0];
    for (int c = 0; c < SS_COLS; c++)
    {
        ss.col_x[c] = x;
        x += (c == SsC_Name) ? name_w : fixed[c] * u * k;
    }
    ss.col_x[SS_COLS] = x;
    /* the top strip's Return; the options' switch and Requests */
    const char *back = world_text("Back");
    const float bh = 52.0f * u, by = (ss.top - bh) * 0.5f;
    ss.back[0] = ss.pad;
    ss.back[1] = by;
    ss.back[2] = ss.pad + ui_text_width(UiF_Head, 21.0f * u, 0.0f, back) + 40.0f * u;
    ss.back[3] = by + bh;
    /* Close, at the strip's right (the user, 2026-12-05) */
    ss.close[2] = (float)ss.sw - ss.pad;
    ss.close[0] = ss.close[2] - (ui_text_width(UiF_Head, 21.0f * u, 0.0f, world_text("Close")) + 40.0f * u);
    ss.close[1] = by;
    ss.close[3] = by + bh;
    ss.career[2] = ss.close[0]-14*u;
    ss.career[0] = ss.career[2]-min((ss.close[0]-ss.back[2])*.4f,230*u);
    ss.career[1] = by;
    ss.career[3] = by+bh;
    const float oy = (ss.opts[1] + ss.opts[3]) * 0.5f;
    ss.toggle[0] = ss.opts[0] + 22.0f * u;
    ss.toggle[1] = oy - 15.0f * u;
    ss.toggle[2] = ss.toggle[0] + 56.0f * u + 16.0f * u + ui_text_width(UiF_Body, 17.0f * u, 0.0f, world_text("Accept Friend Requests"));
    ss.toggle[3] = oy + 15.0f * u;
    const float rw = ui_text_width(UiF_Head, 18.0f * u, 0.0f, world_text("Requests")) + 64.0f * u;
    ss.req[2] = ss.opts[2] - 22.0f * u;
    ss.req[0] = ss.req[2] - rw;
    ss.req[1] = oy - 22.0f * u;
    ss.req[3] = oy + 22.0f * u;
    const float left = ss.toggle[2] + 28.0f * u;
    const float room = ss.req[0] - left - 28.0f * u;
    const float width = min(room * 0.67f, 300.0f * u);
    ss.invite[0] = left;
    ss.invite[2] = left + width;
    ss.confirm[0] = ss.invite[2] + 12.0f * u;
    ss.confirm[2] = min(ss.req[0] - 10.0f * u, ss.confirm[0] + 144.0f * u);
    ss.invite[1] = ss.confirm[1] = ss.req[1];
    ss.invite[3] = ss.confirm[3] = ss.req[3];
}

static TbBool ss_in(const float *r, int mx, int my)
{
    return (mx >= r[0]) && (mx < r[2]) && (my >= r[1]) && (my < r[3]);
}

static void ss_clamp_first(void)
{
    ss.first = max(0, min(ss.first, ss.nrows - ss.rows_shown));
}

/** The row under the pointer (index in ss.rows; -1: none). */
static int ss_row_at(int mx, int my)
{
    if ((mx < ss.list[0]) || (mx >= ss.list[2]) || (my < ss.list[1]))
        return -1;
    const int k = (int)floorf(((float)my - ss.list[1]) / ss.row_h);
    if ((k < 0) || (k >= ss.rows_shown))
        return -1;
    const int i = ss.first + k;
    return (i < ss.nrows) ? i : -1;
}

/** The thumb: its top and height (pixels). */
static void ss_thumb(float *ty, float *th)
{
    const float track = ss.bar[3] - ss.bar[1];
    *th = (ss.nrows > ss.rows_shown) ? max(track * (float)ss.rows_shown / (float)ss.nrows, 28.0f * ss.u) : track;
    if (ssc_on())
        *th = fminf(track, (float)ssc_thumb_len()); /* (the classic thumb: the game's, at its own size) */
    const int span = max(1, ss.nrows - ss.rows_shown);
    *ty = ss.bar[1] + (track - *th) * (float)ss.first / (float)span;
}

/******************************************************************************/
/* What a row says */

static void ss_count(int v, char *out, size_t len)
{
    if (v < 0)
        snprintf(out, len, "-");
    else
        snprintf(out, len, "%d", v);
}

static void ss_summary(char *out, size_t len, int players, int keepers)
{
    if (install_info.lang_id == Lang_English)
        snprintf(out, len, "%d player%s, %d keeper%s met", players, players == 1 ? "" : "s", keepers, keepers == 1 ? "" : "s");
    else
        snprintf(out, len, world_text("Players: %d, Keepers met: %d"), players, keepers);
}

static void ss_played(long turns, char *out, size_t len)
{
    if (turns < 0)
    {
        snprintf(out, len, "-");
        return;
    }
    const unsigned long secs = (unsigned long)turns / (unsigned long)max(turns_per_second, 1);
    if (secs >= 3600)
        snprintf(out, len, world_text("%luh %02lum"), secs / 3600, (secs / 60) % 60);
    else
        snprintf(out, len, world_text("%lum"), secs / 60);
}

static void ss_last(const struct SsRow *r, char *out, size_t len)
{
    const uint32_t now = world_social_state()->now;
    if (r->online < 0)
    {
        snprintf(out, len, "-");
        return;
    }
    if (r->online > 0)
    {
        snprintf(out, len, "%s", world_text("Online"));
        return;
    }
    if (r->human && !r->fake && r->seat >= 0 && r->seat < PLAYERS_MAX && world_dormant(r->seat))
    {
        snprintf(out, len, "%s", world_text("Hibernating"));
        return;
    }
    if (r->last_online == 0)
    {
        snprintf(out, len, "-");
        return;
    }
    const unsigned long d = (now > r->last_online) ? (unsigned long)(now - r->last_online) : 0UL;
    if (d < 60)
        snprintf(out, len, "%s", world_text("Just now"));
    else if (d < 3600)
        snprintf(out, len, world_text("%lu min ago"), d / 60);
    else if (d < 86400)
        snprintf(out, len, world_text("%lu h ago"), d / 3600);
    else if (d < 86400UL * 60)
        snprintf(out, len, d / 86400 == 1 ? world_text("%lu day ago") : world_text("%lu days ago"), d / 86400);
    else
        snprintf(out, len, world_text("%lu months ago"), d / (86400UL * 30));
}

/******************************************************************************/
/* The menu */

enum SsItem { SsI_Message = 0, SsI_Friend, SsI_Trade, SsI_Profile, SsI_Move };

static TbBool ss_menu_human(void)
{
    const struct SsRow *r = ss_row_by_key(ss.menu_key);
    return (r != NULL) && r->human && !r->fake;
}

/** The middle item's words and whether it can be clicked. */
static const char *ss_friend_label(TbBool *enabled)
{
    *enabled = false;
    const struct SsRow *r = ss_row_by_key(ss.menu_key);
    if ((r == NULL) || !r->human || r->self)
        return "Friend Request";
    if (r->fake)
        return r->friend_ ? "Remove Friend" : "Friend Request";
    const struct WorldSocial *ws = world_social_state();
    const PlayerNumber me = my_player_number, q = r->seat;
    if (world_social_friends(me, q))
    {
        *enabled = true;
        return "Remove Friend";
    }
    if ((me >= 0) && (me < PLAYERS_MAX) && pmask_has(ws->seats[me].requests, q))
    {
        *enabled = true;
        return "Accept Friend Request";
    }
    if ((q >= 0) && (q < PLAYERS_MAX) && pmask_has(ws->seats[q].requests, me))
        return "Request Sent";
    *enabled = true;
    return "Friend Request";
}

static float ss_note_alpha(unsigned long now)
{
    if (ss.note_item < 0)
        return 0.0f;
    const unsigned long t = now - ss.note_at;
    if (t < SS_NOTE_IN)
        return (float)t / (float)SS_NOTE_IN;
    if (t < SS_NOTE_IN + SS_NOTE_HOLD)
        return 1.0f;
    if (t < SS_NOTE_IN + SS_NOTE_HOLD + SS_NOTE_OUT)
        return 1.0f - (float)(t - SS_NOTE_IN - SS_NOTE_HOLD) / (float)SS_NOTE_OUT;
    ss.note_item = -1;
    return 0.0f;
}

static float ss_ease(float a)
{
    return a * a * (3.0f - 2.0f * a);
}

/* The game's own button sounds: the click for a button that acts, the refusal for one that cannot (the user,
   2026-12-16: "make sure every button or click contain their proper sounds") */
static void ss_snd(TbBool ok)
{
    if (ok)
        do_sound_menu_click();
    else
        play_non_3d_sample_no_overlap(snd_refusal);
}

static void ss_note(int item, const char *text, TbBool good)
{
    ss_snd(good); /* (each note answers a click on the menu) */
    ss.note_item = item;
    ss.note_at = LbTimerClock();
    ss.note_good = good;
    snprintf(ss.note, sizeof(ss.note), "%s", text);
}

/** The menu's place and its items' (the screen): the note's row grows under its item. */
static int ss_relocation_action(const struct SsRow *r);

static void ss_menu_layout(unsigned long now)
{
    const int action = ss_relocation_action(ss_row_by_key(ss.menu_key));
    const float u = ss.u, ih = 42.0f * u, pad = 8.0f * u, note_h = 34.0f * u;
    const float w = action ? min((float)ss.sw - 8.0f, max(250.0f, 342.0f * u)) : 250.0f * u;
    const float grow = ss_ease(ss_note_alpha(now)) * note_h;
    const float h = pad * 2.0f + ih * SS_MENU_ITEMS + grow;
    float x = ss.menu_x, y = ss.menu_y;
    x = max(4.0f, min(x, (float)ss.sw - w - 4.0f));
    y = max(4.0f, min(y, (float)ss.sh - (pad * 2.0f + ih * SS_MENU_ITEMS + note_h) - 4.0f));
    ss.menu_r[0] = x;
    ss.menu_r[1] = y;
    ss.menu_r[2] = x + w;
    ss.menu_r[3] = y + h;
    float yy = y + pad;
    for (int i = 0; i < SS_MENU_ITEMS; i++)
    {
        ss.item_r[i][0] = x + pad;
        ss.item_r[i][1] = yy;
        ss.item_r[i][2] = x + w - pad;
        ss.item_r[i][3] = yy + ih;
        yy += ih;
        if (i == ss.note_item)
            yy += grow;
    }
}

static void ss_menu_open(int key, int mx, int my)
{
    ss.menu_open = true;
    ss.menu_key = key;
    ss.menu_x = (float)mx + 4.0f;
    ss.menu_y = (float)my + 4.0f;
    ss.note_item = -1;
    ss_menu_layout(LbTimerClock());
}

static void ss_send(int what, long target)
{
    set_players_packet_action(get_my_player(), PckA_WorldKeeperPanel, ((unsigned long)what << 28), (unsigned long)target, 0, 0);
}

static int ss_relocation_action(const struct SsRow *r)
{
    if (r && r->fake && getenv("KFX_COOP_PREVIEW")) return WSoA_Invite;
    if (!r || r->fake || r->self || !r->human || r->online <= 0 || !r->friend_ ||
        !world_rule_seats() || r->seat < 0 || r->seat >= PLAYERS_COUNT ||
        my_player_number >= PLAYERS_COUNT) return 0;
    const struct WorldSocial *ws = world_social_state();
    const NetUserId other = get_player_primary_user(get_player(r->seat));
    if (ss_group() || game.hh_dungeon[my_player_number] || game.hh_dungeon[r->seat] ||
        (other > SERVER_ID && other < MAX_NET_USERS && game.hh_members[other].leader))
        return 0;
    if (ws->invite[my_player_number] || !players_are_mutual_allies(my_player_number,r->seat)) return 0;
    if (ws->invite[r->seat] == my_player_number+1) return WSoA_Withdraw;
    return ws->invite[r->seat] ? 0 : WSoA_Invite;
}

static const char *ss_relocation_label(int action)
{
    return action == WSoA_Withdraw ? world_text("Cancel") : world_text("Request Co-op");
}

static void ss_menu_click(int item)
{
    const struct SsRow *r = ss_row_by_key(ss.menu_key);
    if ((r == NULL) || !r->human)
    {
        ss_snd(false);
        return; /* (greyed out for a computer keeper) */
    }
    const PlayerNumber me = my_player_number, q = r->seat;
    if (item == SsI_Move)
    {
        int action = ss_relocation_action(r);
        if (!action || r->fake) { ss_snd(false); return; }
        ss_send(action,q);
        ss_snd(true);
        ss.menu_open = false;
        return;
    }
    if (item == SsI_Message)
    {
        if (r->self)
        {
            ss_snd(false);
            return;
        }
        ss_note(item, "Personal messages are coming soon", false);
        return;
    }
    if (item == SsI_Trade)
    {
        if (!hh_try_local(HH_Overseer)) return;
        if (r->self || r->fake || (r->online <= 0))
        {
            ss_snd(false);
            return;
        }
        world_trade_send_invite(q);
        ss_note(item, "Trade invite sent", true);
        return;
    }
    if (item == SsI_Profile)
    {
        ss_snd(!r->fake);
        if (r->fake)
            return;
        ss.menu_open = false;
        world_keeper_panel_show_player(q);
        return;
    }
    TbBool enabled = false;
    const char *what = ss_friend_label(&enabled);
    if (r->fake)
    {
        ss_note(item, (r->online > 0) ? "Friend Request sent" : "Player cannot receive Friend Request", r->online > 0);
        return;
    }
    if (strcmp(what, "Remove Friend") == 0)
    {
        ss_send(WSoA_Remove, q);
        if (world_social_apart(me, q))
            ss_note(item, "Friend removed", true);
        return;
    }
    if (strcmp(what, "Accept Friend Request") == 0)
    {
        ss_send(WSoA_Accept, q);
        ss_note(item, "You are friends now", true);
        return;
    }
    if (!enabled)
    {
        ss_snd(false);
        return; /* (Request Sent) */
    }
    if ((q < 0) || (q >= PLAYERS_MAX) || !world_social_state()->seats[q].accept)
    {
        ss_note(item, "Player cannot receive Friend Request", false);
        return;
    }
    ss_send(WSoA_Request, q);
    ss_note(item, "Friend Request sent", true);
    (void)me;
}

/******************************************************************************/
/* The Requests window */

static int ss_requests(PlayerNumber *out, int cap)
{
    const PlayerNumber me = my_player_number;
    if ((me < 0) || (me >= PLAYERS_MAX))
        return 0;
    const struct WorldSocial *ws = world_social_state();
    if (LbTimerClock() - ss.answered_at > 4000UL)
        ss.answered = pmask_none();
    int n = 0;
    for (PlayerNumber q = 0; (q < PLAYERS_MAX) && (q < PLAYERS_COUNT); q++)
    {
        if (!pmask_has(ws->seats[me].requests, q) || pmask_has(ss.answered, q))
            continue;
        if ((out != NULL) && (n < cap))
            out[n] = q;
        n++;
    }
    return n;
}

static void ss_req_layout(void)
{
    const float u = ss.u, w = min(480.0f * u, (float)ss.sw - 16.0f), rh = 54.0f * u;
    const int n = ss_requests(NULL, 0);
    const int shown = max(1, min(n, SS_REQ_ROWS));
    const float h = 62.0f * u + rh * (float)shown + 74.0f * u;
    const float x = ((float)ss.sw - w) * 0.5f, y = max(8.0f, ((float)ss.sh - h) * 0.5f);
    ss.req_r[0] = x;
    ss.req_r[1] = y;
    ss.req_r[2] = x + w;
    ss.req_r[3] = y + h;
    PlayerNumber list[PLAYERS_MAX];
    const int got = ss_requests(list, PLAYERS_MAX);
    ss.req_first = max(0, min(ss.req_first, got - SS_REQ_ROWS));
    memset(ss.req_btn, 0, sizeof(ss.req_btn));
    for (int i = 0; i < SS_REQ_ROWS; i++)
    {
        ss.req_seat[i] = PLAYER_NONE;
        const int k = ss.req_first + i;
        if (k >= got)
            continue;
        ss.req_seat[i] = list[k];
        const float ry = y + 62.0f * u + rh * (float)i, by0 = ry + 8.0f * u, by1 = ry + rh - 8.0f * u;
        const float aw = 92.0f * u, fw = 92.0f * u, x1 = x + w - 20.0f * u;
        ss.req_btn[i][1][0] = x1 - aw; ss.req_btn[i][1][1] = by0; ss.req_btn[i][1][2] = x1; ss.req_btn[i][1][3] = by1;
        ss.req_btn[i][0][0] = x1 - aw - 10.0f * u - fw; ss.req_btn[i][0][1] = by0; ss.req_btn[i][0][2] = x1 - aw - 10.0f * u;
        ss.req_btn[i][0][3] = by1;
    }
    const float cw = 120.0f * u;
    ss.req_close[0] = x + (w - cw) * 0.5f;
    ss.req_close[1] = y + h - 58.0f * u;
    ss.req_close[2] = ss.req_close[0] + cw;
    ss.req_close[3] = y + h - 16.0f * u;
}

/******************************************************************************/
/* The painting */

static int ss_accept_shown(void)
{
    const PlayerNumber me = my_player_number;
    const int real = ((me >= 0) && (me < PLAYERS_MAX)) ? world_social_state()->seats[me].accept : 0;
    if ((ss.accept_wish >= 0) && ((ss.accept_wish == real) || (LbTimerClock() - ss.accept_at > 4000UL)))
        ss.accept_wish = -1;
    return (ss.accept_wish >= 0) ? ss.accept_wish : real;
}

static float ss_toggle_pos(unsigned long now)
{
    const float on = (float)ss_accept_shown();
    const unsigned long t = now - ss.toggle_anim;
    if (t >= 160UL)
        return on;
    const float a = ss_ease((float)t / 160.0f);
    return on ? a : 1.0f - a;
}

static void ss_paint_portrait(struct UiCanvas *c, const struct UmStyle *st, int model, float x0, float y0, float s)
{
    const float r = 8.0f * ss.u;
    um_well(c, st, x0, y0, x0 + s, y0 + s, st->flat ? 0.0f : r);
    int fw = 0, fh = 0;
    const unsigned char *face = (model > 0) ? world_keeper_panel_face((ThingModel)model, &fw, &fh) : NULL;
    const int in = (int)max(1.0f, 2.0f * ss.u);
    if (face != NULL)
        ui_image(c, (int)x0 + in, (int)y0 + in, (int)s - 2 * in, (int)s - 2 * in, face, fw, fh, st->flat ? 0.0f : r - (float)in);
    else
        ui_text_box(c, UiF_Head, s * 0.5f, x0, y0, s, s, 1, UM_GOLD, 0.0f, !st->flat, "?");
    um_frame(c, st, x0, y0, x0 + s, y0 + s, st->flat ? 0.0f : r, false);
}

/* Offline players and peers without a shared profile retain the creature icon. */
static const struct PlayerCard *ss_card(const struct SsRow *r)
{
    if (!r->human || r->fake || r->online <= 0 || ss.menu_open || ss.req_open || world_keeper_panel_open()) return NULL;
    return world_player_card(r->seat);
}

static int ss_badges(struct ProfileBadge *list)
{
    int count = 0;
    for (int k = 0; k < ss.rows_shown && ss.first+k < ss.nrows; ++k) {
        const int i = ss.first+k;
        const struct PlayerCard *card = ss_card(&ss.rows[i]);
        if (card) list[count++] = (struct ProfileBadge){card,ss.col_x[SsC_Face]+8*ss.u,
            ss.list[1]+ss.row_h*k+5*ss.u,ss.row_h-14*ss.u,i};
    }
    return count;
}

static TbBool ss_open_portrait(int i, int mx, int my)
{
    if (i < 0 || i >= ss.nrows || !ss.rows[i].human || ss.rows[i].fake) return false;
    struct ProfileBadge list[SS_ROWS_MAX];
    const int count = ss_badges(list);
    if (profile_badge_hit(list,count,mx,my) != i) return false;
    ss_snd(true);
    profile_inspect(false,ss_card(&ss.rows[i]),ss.rows[i].name);
    return true;
}

static void ss_draw_badges(void)
{
    struct ProfileBadge list[SS_ROWS_MAX];
    const int count = ss_badges(list);
    profile_badges_draw(list,count);
}

/** One row (index i of the rows, k-th shown). */
static void ss_paint_row(struct UiCanvas *c, const struct UmStyle *st, int i, int k, TbBool hot)
{
    const struct SsRow *r = &ss.rows[i];
    const float u = ss.u, y0 = ss.list[1] + ss.row_h * (float)k, y1 = y0 + ss.row_h - 4.0f * u;
    const float x0 = ss.list[0], x1 = ss.list[2];
    const TbBool sel = ss_selected(r);
    if (sel)
    {
        ui_fill_rrect(c, x0, y0, x1, y1, st->flat ? 0.0f : 10.0f * u, UIC(255, 120, 40, 46), UIC(255, 90, 24, 30), false);
        ui_stroke_rrect(c, x0, y0, x1, y1, st->flat ? 0.0f : 10.0f * u, max(1.0f, 1.5f * u), UM_EMBER);
    } else if (hot)
        ui_fill_rrect(c, x0, y0, x1, y1, st->flat ? 0.0f : 10.0f * u, UIC(255, 226, 196, 18), UIC(255, 226, 196, 12), false);
    else if ((k % 2) == 1)
        ui_fill_rrect(c, x0, y0, x1, y1, st->flat ? 0.0f : 10.0f * u, UIC(255, 226, 196, 6), UIC(255, 226, 196, 6), false);
    const float cy0 = y0, ch = y1 - y0;
    /* the portrait */
    const float fs = ch - 10.0f * u;
    if (!ss_card(r)) ss_paint_portrait(c, st, r->portrait, ss.col_x[SsC_Face] + 8.0f * u, cy0 + (ch - fs) * 0.5f, fs);
    /* the name, "(ai)", a friend's mark */
    {
        const float nx = ss.col_x[SsC_Name] + 10.0f * u, nw = ss.col_x[SsC_Name + 1] - nx - 10.0f * u;
        const float tag_w = r->human ? 0.0f : ui_text_width(UiF_Body, 15.0f * u, 0.0f, world_text(" (ai)"));
        const float fr_w = r->friend_ ? ui_text_width(UiF_Head, 11.0f * u, 1.6f * u, world_text("FRIEND")) + 18.0f * u + 10.0f * u : 0.0f;
        const float px = ui_text_fit(UiF_Head, (ss.compact ? 17.0f : 20.0f) * u, 0.0f, max(20.0f, nw - tag_w - fr_w), r->name);
        const float w = ui_text_width(UiF_Head, px, 0.0f, r->name);
        ui_text_box(c, UiF_Head, px, nx, cy0, w + 2.0f, ch, 0,
            r->pixel ? UIC(r->rgb[0],r->rgb[1],r->rgb[2],255) : (sel ? UM_LIGHT : UM_BRIGHT), 0.0f, !st->flat, r->name);
        float x = nx + w;
        if (!r->human)
        {
            ui_text_box(c, UiF_Body, 15.0f * u, x, cy0, tag_w + 2.0f, ch, 0, UM_DIM, 0.0f, false, world_text(" (ai)"));
            x += tag_w;
        }
        if (r->friend_)
        {
            const float tx0 = x + 10.0f * u, tx1 = x + fr_w, ty0 = cy0 + ch * 0.5f - 10.0f * u, ty1 = ty0 + 20.0f * u;
            ui_fill_rrect(c, tx0, ty0, tx1, ty1, st->flat ? 0.0f : 10.0f * u, UIC(222, 178, 88, 60), UIC(222, 178, 88, 40), false);
            ui_stroke_rrect(c, tx0, ty0, tx1, ty1, st->flat ? 0.0f : 10.0f * u, 1.0f, UM_GOLD);
            ui_text_box(c, UiF_Head, 11.0f * u, tx0, ty0, tx1 - tx0, ty1 - ty0, 1, UM_GOLD_HI, 1.6f * u, false, world_text("FRIEND"));
        }
    }
    /* the numbers */
    char v[64];
    const int vals[5] = {r->level, r->creatures, r->rooms, r->spells, r->traps};
    for (int n = 0; n < 5; n++)
    {
        const int col = SsC_Level + n;
        ss_count(vals[n], v, sizeof(v));
        const float cx = ss.col_x[col], cw = ss.col_x[col + 1] - cx;
        ui_text_box(c, UiF_Num, ui_text_fit(UiF_Num, 19.0f * u, 0.0f, cw - 8.0f * u, v), cx, cy0, cw, ch, 1,
            (vals[n] < 0) ? UM_DIM : UM_TEXT, 0.0f, false, v);
    }
    ss_played(r->played, v, sizeof(v));
    {
        const float cx = ss.col_x[SsC_Played], cw = ss.col_x[SsC_Played + 1] - cx;
        ui_text_box(c, UiF_Num, ui_text_fit(UiF_Num, 18.0f * u, 0.0f, cw - 8.0f * u, v), cx, cy0, cw, ch, 1,
            (r->played < 0) ? UM_DIM : UM_TEXT, 0.0f, false, v);
    }
    ss_last(r, v, sizeof(v));
    {
        /* to the right (the user, 2026-12-01: "align this column to the right"); online: the orb is its own picture
           (ss_orb_host) just left of the word */
        const float cx = ss.col_x[SsC_Last], cw = ss.col_x[SsC_Last + 1] - cx;
        const float orb = (r->online > 0) ? 40.0f * u : 0.0f;
        ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, 16.0f * u, 0.0f, cw - orb - SS_LAST_PAD * u, v), cx, cy0, cw - SS_LAST_PAD * u, ch,
            2, (r->online > 0) ? UIC(140, 240, 160, 255) : ((r->online < 0) ? UM_DIM : UM_SOFT), 0.0f, false, v);
    }
    /* the ping: green to 100 ms, gold to 250, red beyond */
    if (r->ping < 0)
        snprintf(v, sizeof(v), "-");
    else if (r->ping >= 1280)
        snprintf(v, sizeof(v), "1280+ ms");
    else
        snprintf(v, sizeof(v), "%d ms", r->ping);
    {
        const float cx = ss.col_x[SsC_Ping], cw = ss.col_x[SsC_Ping + 1] - cx;
        const UiColour pc = (r->ping < 0) ? UM_DIM : ((r->ping <= 100) ? UIC(140, 240, 160, 255) :
            ((r->ping <= 250) ? UIC(240, 200, 110, 255) : UIC(240, 120, 100, 255)));
        ui_text_box(c, UiF_Num, ui_text_fit(UiF_Num, 17.0f * u, 0.0f, cw - 8.0f * u, v), cx, cy0, cw, ch, 1, pc, 0.0f, false, v);
    }
}

static void ss_paint_base(struct UiCanvas *c, const struct UmStyle *st)
{
    const float u = ss.u;
    /* the ground: the dungeon's dark, warmer at the top */
    ui_fill_rrect(c, 0, 0, (float)c->w, (float)c->h, 0, UIC(26, 16, 12, 255), UIC(10, 7, 6, 255), false);
    /* the top strip */
    ui_fill_rrect(c, 0, 0, (float)c->w, ss.top, 0, UIC(30, 18, 14, 245), UIC(12, 8, 7, 250), false);
    ui_fill_rrect(c, 0, ss.top - 1.0f, (float)c->w, ss.top, 0, UIC(255, 214, 170, 40), UIC(255, 214, 170, 40), false);
    um_window(c, st, ss.card[0], ss.card[1], ss.card[2], ss.card[3]);
    um_window(c, st, ss.opts[0], ss.opts[1], ss.opts[2], ss.opts[3]);
    /* the columns' heads */
    static const char *const heads[SS_COLS] = {"", "NAME", "LEVEL", "CREATURES", "ROOMS", "SPELLS", "TRAPS", "TIME PLAYED",
        "LAST ONLINE", "PING"};
    const float hy0 = ss.card[1] + 14.0f * u, hh = ss.list[1] - hy0;
    for (int col = 1; col < SS_COLS; col++)
    {
        const float cx = ss.col_x[col], cw = ss.col_x[col + 1] - cx;
        const float sp = 1.8f * u;
        const float px = ui_text_fit(UiF_Head, 12.5f * u, sp, cw - 10.0f * u, world_text(heads[col]));
        ui_text_box(c, UiF_Head, px, (col == SsC_Name) ? cx + 10.0f * u : cx, hy0,
            (col == SsC_Name) ? cw - 10.0f * u : ((col == SsC_Last) ? cw - SS_LAST_PAD * u : cw), hh,
            (col == SsC_Name) ? 0 : ((col == SsC_Last) ? 2 : 1), UM_GOLD, sp, false, world_text(heads[col]));
    }
    um_rule(c, st, ss.list[0], ss.list[1] - 4.0f * u, ss.card[2] - 14.0f * u);
    /* the options' words */
    ui_text_box(c, UiF_Body, 17.0f * u, ss.toggle[0] + 72.0f * u, ss.toggle[1], ss.toggle[2] - ss.toggle[0] - 72.0f * u,
        ss.toggle[3] - ss.toggle[1], 0, UM_TEXT, 0.0f, false, world_text("Accept Friend Requests"));
}

/** The live layer: what changes (buttons' states, the rows, the bar, the switch, the title's counts). */
static void ss_paint_live(struct UiCanvas *c, const struct UmStyle *st, int mx, int my, unsigned long now)
{
    const float u = ss.u;
    const TbBool modal = ss.menu_open || ss.req_open || world_keeper_panel_open();
    um_button(c,st,ss.career[0],ss.career[1],ss.career[2],ss.career[3],UmB_Primary,
        !modal && ss_in(ss.career,mx,my) ? UmS_Hot : UmS_Normal,20*u,world_text("Player Profile"));
    um_button(c, st, ss.back[0], ss.back[1], ss.back[2], ss.back[3], UmB_Normal,
        (!modal && ss_in(ss.back, mx, my)) ? UmS_Hot : UmS_Normal, 21.0f * u, world_text("Back"));
    um_button(c, st, ss.close[0], ss.close[1], ss.close[2], ss.close[3], UmB_Normal,
        (!modal && ss_in(ss.close, mx, my)) ? UmS_Hot : UmS_Normal, 21.0f * u, world_text("Close"));
    {
        int players = 0, keepers = 0;
        for (int i = 0; i < ss.nrows; i++)
        {
            if (ss.rows[i].human)
                players++;
            else
                keepers++;
        }
        char sub[128];
        ss_summary(sub, sizeof(sub), players, keepers);
        const float mid_l = ss.back[2] + 16.0f * u, mid_r = ss.career[0] - 16.0f * u;
        const float tw = ui_text_width(UiF_Head, 15.0f * u, 4.5f * u, world_text("SOCIAL"));
        if (!ss.compact)
            ui_text(c, UiF_Head, 15.0f * u, (mid_l + mid_r - tw) * 0.5f, ss.top * 0.5f - 2.0f * u, UM_GOLD, 4.5f * u, false, world_text("SOCIAL"));
        ui_text_box(c, UiF_Body, 15.0f * u, mid_l, ss.top * 0.5f + (ss.compact ? -10.0f : 6.0f) * u, mid_r - mid_l, 22.0f * u, 1,
            UM_DIM, 0.0f, false, sub);
    }
    /* the rows */
    const int hot_row = modal ? -1 : ss_row_at(mx, my);
    for (int k = 0; k < ss.rows_shown; k++)
    {
        const int i = ss.first + k;
        if (i >= ss.nrows)
            break;
        const float top = ss.list[1] + ss.row_h * (float)k;
        if (top + ss.row_h + 4 >= c->clip_y0 && top - 4 < c->clip_y1 &&
            ss.list[2] + 4 >= c->clip_x0 && ss.list[0] - 4 < c->clip_x1)
            ss_paint_row(c, st, i, k, i == hot_row);
    }
    if (ss.nrows == 0)
        ui_text_box(c, UiF_Body, 17.0f * u, ss.list[0], ss.list[1] + 30.0f * u, ss.list[2] - ss.list[0], 30.0f * u, 1, UM_DIM, 0.0f,
            false, world_text("No keepers met yet. Explore the world to meet them."));
    /* the bar */
    {
        const float x0 = ss.bar[0], x1 = ss.bar[2], a = x1 - x0;
        um_well(c, st, x0, ss.bar[1], x1, ss.bar[3], st->flat ? 0.0f : a * 0.5f);
        if (ss.nrows > ss.rows_shown)
        {
            float ty, th;
            ss_thumb(&ty, &th);
            const TbBool hot = ss.bar_drag || (!modal && (mx >= x0 - 4) && (mx < x1 + 4) && (my >= ty) && (my < ty + th));
            ui_fill_rrect(c, x0 + 2.0f * u, ty, x1 - 2.0f * u, ty + th, st->flat ? 0.0f : (a - 4.0f * u) * 0.5f, hot ? UM_GOLD_HI : UM_GOLD,
                hot ? UIC(222, 160, 70, 255) : UIC(150, 112, 50, 255), false);
        }
    }
    /* Accept Friend Requests: a switch */
    {
        const float sx0 = ss.toggle[0], sy0 = ss.toggle[1], sx1 = sx0 + 56.0f * u, sy1 = ss.toggle[3];
        const float pos = ss_toggle_pos(now), r = (sy1 - sy0) * 0.5f;
        const TbBool hot = !modal && ss_in(ss.toggle, mx, my);
        const UiColour off0 = UIC(60, 44, 36, 255), off1 = UIC(40, 30, 24, 255);
        const UiColour on0 = UIC(255, 150, 70, 255), on1 = UIC(200, 80, 30, 255);
        if (pos > 0.01f)
            ui_fill_rrect(c, sx0, sy0, sx1, sy1, st->flat ? 0.0f : r, on0, on1, false);
        if (pos < 0.99f)
        {
            /* (off, fading as it slides on) */
            const unsigned a = (unsigned)(255.0f * (1.0f - pos));
            ui_fill_rrect(c, sx0, sy0, sx1, sy1, st->flat ? 0.0f : r, (off0 & 0x00FFFFFFu) | (a << 24), (off1 & 0x00FFFFFFu) | (a << 24), false);
        }
        ui_stroke_rrect(c, sx0, sy0, sx1, sy1, st->flat ? 0.0f : r, 1.0f, hot ? UM_GOLD_HI : UIC(255, 214, 170, 70));
        const float kx = sx0 + r + (sx1 - sx0 - 2.0f * r) * pos, kr = r - 3.0f * u;
        if (!st->flat)
            ui_shadow_rrect(c, kx - kr, sy0 + r - kr, kx + kr, sy0 + r + kr, kr, 4.0f * u, 1.0f * u, UIC(0, 0, 0, 120));
        ui_fill_rrect(c, kx - kr, sy0 + r - kr, kx + kr, sy0 + r + kr, st->flat ? 0.0f : kr, UIC(255, 244, 222, 255), UIC(214, 196, 168, 255), false);
    }
    um_button(c, st, ss.invite[0], ss.invite[1], ss.invite[2], ss.invite[3],
        ss.inviting ? UmB_Primary : UmB_Normal, ss.inviting ? UmS_Armed :
        (!modal && ss_in(ss.invite, mx, my) ? UmS_Hot : UmS_Normal), 18.0f * u, ss_invite_label());
    if (ss.ntargets) {
        char label[64];
        snprintf(label, sizeof(label), "%s (%d/%d)", world_text("Confirm"), ss.ntargets, ss_invite_limit());
        um_button(c, st, ss.confirm[0], ss.confirm[1], ss.confirm[2], ss.confirm[3], UmB_Primary,
            !modal && ss_in(ss.confirm, mx, my) ? UmS_Hot : UmS_Normal, 17.0f * u, label);
    }
    /* Requests, and its sphere */
    {
        const int n = ss_requests(NULL, 0);
        um_button(c, st, ss.req[0], ss.req[1], ss.req[2], ss.req[3], UmB_Normal,
            (!modal && ss_in(ss.req, mx, my)) ? UmS_Hot : UmS_Normal, 18.0f * u, world_text("Requests"));
        if (n > 0)
        {
            char t[8];
            snprintf(t, sizeof(t), "%d", min(n, 99));
            const float br = 13.0f * u, bx = ss.req[2] - 4.0f * u, by = ss.req[1] + 4.0f * u;
            if (!st->flat)
                ui_glow_rrect(c, bx - br, by - br, bx + br, by + br, br, 8.0f * u, UIC(255, 80, 30, 120));
            ui_fill_rrect(c, bx - br, by - br, bx + br, by + br, st->flat ? 0.0f : br, UIC(255, 120, 60, 255), UIC(170, 30, 16, 255), false);
            ui_stroke_rrect(c, bx - br, by - br, bx + br, by + br, st->flat ? 0.0f : br, max(1.0f, 1.2f * u), UIC(255, 220, 180, 200));
            ui_text_box(c, UiF_Num, 15.0f * u, bx - br, by - br, 2.0f * br, 2.0f * br, 1, UIC(255, 248, 236, 255), 0.0f, true, t);
        }
    }
}

/** The online orb: a green sphere that beats, a ring that spreads from it and sparks that rise round it. */
static void ss_paint_orb(struct UiCanvas *c, float cx, float cy, float r, unsigned long ms, TbBool flat, int seed)
{
    const float t = (float)ms / 1000.0f + (float)seed * 0.37f;
    const float beat = 0.5f + 0.5f * sinf(t * 6.2831853f / 1.6f);
    if (flat)
    {
        const float rs = r * (0.85f + 0.15f * beat);
        ui_fill_rrect(c, cx - rs, cy - rs, cx + rs, cy + rs, rs, UIC(120, 240, 140, 255), UIC(20, 140, 60, 255), false);
        return;
    }
    ui_glow_rrect(c, cx - r, cy - r, cx + r, cy + r, r, r * (1.0f + 0.9f * beat), UIC(60, 255, 110, (int)(50.0f + 70.0f * beat)));
    {
        const float k = fmodf(t, 1.6f) / 1.6f, rr = r * (1.0f + 1.3f * k);
        ui_stroke_rrect(c, cx - rr, cy - rr, cx + rr, cy + rr, rr, max(1.0f, r * 0.16f), UIC(120, 255, 160, (int)(150.0f * (1.0f - k))));
    }
    /* sparks: each leaves the orb's rim, rises and drifts out, shrinking and fading (each spark's own speed) */
    for (int i = 0; i < 10; i++)
    {
        const float speed = 0.45f + 0.06f * (float)(i % 4);
        const float ph = fmodf(t * speed + (float)i * 0.1f, 1.0f);
        const float ang = (float)i * 2.39996f + floorf(t * speed + (float)i * 0.1f) * 1.7f; /* (a new place each rise) */
        const float sx = cx + cosf(ang) * r * 0.95f, sy = cy + sinf(ang) * r * 0.6f;
        const float px = sx + cosf(ang) * ph * r * 0.9f;
        const float py = sy - ph * r * 2.6f;
        const float sz = r * (0.36f - 0.26f * ph);
        const float a = (1.0f - ph) * ((ph < 0.1f) ? ph / 0.1f : 1.0f);
        ui_glow_rrect(c, px - sz, py - sz, px + sz, py + sz, sz, sz * 2.2f, UIC(90, 255, 140, (int)(150.0f * a)));
        ui_fill_rrect(c, px - sz * 0.55f, py - sz * 0.55f, px + sz * 0.55f, py + sz * 0.55f, sz * 0.55f, UIC(235, 255, 238, (int)(255.0f * a)),
            UIC(170, 255, 200, (int)(255.0f * a)), false);
    }
    const float rs = r * (0.9f + 0.1f * beat);
    ui_fill_rrect(c, cx - rs, cy - rs, cx + rs, cy + rs, rs, UIC(150, 255, 170, 255), UIC(18, 130, 56, 255), false);
    ui_fill_rrect(c, cx - rs * 0.55f, cy - rs * 0.78f, cx + rs * 0.3f, cy - rs * 0.12f, rs * 0.4f, UIC(255, 255, 255, 190),
        UIC(255, 255, 255, 0), false);
    ui_stroke_rrect(c, cx - rs, cy - rs, cx + rs, cy + rs, rs, max(1.0f, r * 0.09f), UIC(10, 80, 30, 210));
}

/** A window over the list: the Molten glass on a solid ground (the glass alone let the rows show through it). */
static void ss_window(struct UiCanvas *c, const struct UmStyle *st, float x0, float y0, float x1, float y1)
{
    if (!st->flat)
        ui_fill_rrect(c, x0, y0, x1, y1, 16.0f * ss.u, UIC(22, 14, 11, 255), UIC(12, 8, 7, 255), false);
    um_window(c, st, x0, y0, x1, y1);
}

static void ss_paint_menu(struct UiCanvas *c, const struct UmStyle *st, float ox, float oy, int mx, int my, unsigned long now)
{
    const float u = ss.u;
    ss_window(c, st, ss.menu_r[0] - ox, ss.menu_r[1] - oy, ss.menu_r[2] - ox, ss.menu_r[3] - oy);
    const TbBool human = ss_menu_human();
    const struct SsRow *r = ss_row_by_key(ss.menu_key);
    const TbBool fake = (r != NULL) && r->fake;
    const TbBool self = (r != NULL) && r->self;
    TbBool fr_on = false;
    const char *fr = world_text(ss_friend_label(&fr_on));
    const int action = ss_relocation_action(r);
    const char *labels[SS_MENU_ITEMS] = {world_text("Send Message"), fr, world_text("Trade"), world_text("Profile"), ss_relocation_label(action)};
    const TbBool trade_on = hh_local_allows(HH_Overseer) && human && !self && (r != NULL) && (r->online > 0);
    const TbBool on[SS_MENU_ITEMS] = {(human && !self) || fake, (human && !self && fr_on) || fake, trade_on || fake, human, action != 0};
    for (int i = 0; i < SS_MENU_ITEMS; i++)
    {
        const float *ir = ss.item_r[i];
        const TbBool hot = on[i] && ss_in(ir, mx, my);
        if (hot)
            ui_fill_rrect(c, ir[0] - ox, ir[1] - oy, ir[2] - ox, ir[3] - oy, st->flat ? 0.0f : 8.0f * u, UIC(255, 150, 70, 60),
                UIC(255, 110, 40, 40), false);
        ui_text_box(c, UiF_Head, ui_text_fit(UiF_Head, 17.0f * u, 0.0f, ir[2] - ir[0] - 20.0f * u, labels[i]), ir[0] - ox + 14.0f * u, ir[1] - oy, ir[2] - ir[0] - 20.0f * u, ir[3] - ir[1], 0,
            on[i] ? (hot ? UM_LIGHT : UM_TEXT) : UIC(120, 106, 92, 255), 0.0f, !st->flat && on[i], labels[i]);
    }
    const float a = ss_note_alpha(now);
    if ((ss.note_item >= 0) && (a > 0.01f))
    {
        const float *ir = ss.item_r[ss.note_item];
        const float y0 = ir[3], h = 34.0f * u * ss_ease(a);
        const unsigned al = (unsigned)(255.0f * a);
        const UiColour col = ss.note_good ? UIC(150, 236, 160, 255) : UIC(255, 170, 120, 255);
        ui_canvas_clip(c, (int)(ss.menu_r[0] - ox), (int)(y0 - oy), (int)(ss.menu_r[2] - ox), (int)(y0 + h - oy) + 1);
        ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, 14.5f * u, 0.0f, ir[2] - ir[0] - 20.0f * u, world_text(ss.note)), ir[0] - ox + 14.0f * u,
            y0 - oy + 2.0f * u, ir[2] - ir[0] - 20.0f * u, 30.0f * u, 0, (col & 0x00FFFFFFu) | (al << 24), 0.0f, false, world_text(ss.note));
        ui_canvas_unclip(c);
    }
}

static void ss_paint_requests(struct UiCanvas *c, const struct UmStyle *st, float ox, float oy, int mx, int my)
{
    const float u = ss.u, x0 = ss.req_r[0] - ox, y0 = ss.req_r[1] - oy, x1 = ss.req_r[2] - ox;
    ss_window(c, st, x0, y0, x1, ss.req_r[3] - oy);
    ui_text_box(c, UiF_Head, 22.0f * u, x0 + 22.0f * u, y0 + 10.0f * u, x1 - x0 - 44.0f * u, 40.0f * u, 0, UM_BRIGHT, 0.0f, !st->flat,
        world_text("Friend Requests"));
    um_rule(c, st, x0 + 20.0f * u, y0 + 56.0f * u, x1 - 20.0f * u);
    TbBool any = false;
    for (int i = 0; i < SS_REQ_ROWS; i++)
    {
        const PlayerNumber q = ss.req_seat[i];
        if (q == PLAYER_NONE)
            continue;
        any = true;
        const struct PlayerInfo *player = get_player(q);
        const char *name = ((player != NULL) && (player->player_name[0] != 0)) ? player->player_name : world_text("Keeper");
        const float ry = ss.req_btn[i][0][1], rh = ss.req_btn[i][0][3] - ry;
        const float nw = ss.req_btn[i][0][0] - ss.req_r[0] - 34.0f * u;
        ui_text_box(c, UiF_Head, ui_text_fit(UiF_Head, 19.0f * u, 0.0f, nw, name), x0 + 22.0f * u, ry - oy, nw, rh, 0, UM_TEXT, 0.0f,
            !st->flat, name);
        for (int b = 0; b < 2; b++)
        {
            const float *br = ss.req_btn[i][b];
            um_button(c, st, br[0] - ox, br[1] - oy, br[2] - ox, br[3] - oy, b ? UmB_Primary : UmB_Danger,
                ss_in(br, mx, my) ? UmS_Hot : UmS_Normal, 16.0f * u, b ? world_text("Accept") : world_text("Refuse"));
        }
    }
    if (!any)
        ui_text_box(c, UiF_Body, 16.0f * u, x0, y0 + 62.0f * u, x1 - x0, 54.0f * u, 1, UM_DIM, 0.0f, false, world_text("No Friend Requests."));
    um_button(c, st, ss.req_close[0] - ox, ss.req_close[1] - oy, ss.req_close[2] - ox, ss.req_close[3] - oy, UmB_Normal,
        ss_in(ss.req_close, mx, my) ? UmS_Hot : UmS_Normal, 17.0f * u, world_text("Close"));
}

/******************************************************************************/
/* The classic look (WINDOW_STYLE=CLASSIC, 2026-12-16): the game's own window, bars, tick and lettering drawn straight
   onto the screen, no Molten pictures. The rows, the menu, the Requests window and the input are the Molten screen's:
   ssc_layout only puts them where the classic page has them (the input reads the same places), and ssc_draw paints
   them in the game's look. */

#define SSC_TIP_MS 250UL
static const char *const ssc_heads[SS_COLS] = {"", "Name", "Level", "Creatures", "Rooms", "Spells", "Traps", "Time Played",
    "Last Online", "Ping"};
static const char *ssc_heading(int col)
{
    if (MyScreenWidth < 900)
    {
        if (col == SsC_Played) return world_text("Played");
        if (col == SsC_Creatures) return world_text("Units");
        if (col == SsC_Level) return world_text("Lv");
    }
    return world_text(ssc_heads[col]);
}
#define SSC_ROW_TIP_MS 700UL

static struct {
    int wx, wy, ww, wh, fupp;
    int well[4];            /* the rows' black well (x0, y0, x1, y1) */
    int head_y;             /* the columns' heads */
    int bar_x, bar_w, bar_upp, cap_t, cap_b;
    int bh, cap;            /* the buttons' height and their capitals */
    int tick[4];            /* Accept Friend Requests' tick */
    int tip_key;
    unsigned long tip_since;
} ssc = {.tip_key = -1};

static TbBool ssc_on(void)
{
    return (window_style == WinStyle_Classic);
}

static TbPixel ssc_rgb(int r, int g, int b)
{
    static unsigned char made[32768 / 8];
    static TbPixel table[32768];
    static const unsigned char *pal_of = NULL;
    if (engine_palette == NULL)
        return 0;
    if (pal_of != engine_palette)
    {
        memset(made, 0, sizeof(made));
        pal_of = engine_palette;
    }
    r = max(0, min(r, 255));
    g = max(0, min(g, 255));
    b = max(0, min(b, 255));
    const int k = ((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3);
    if ((made[k >> 3] & (1 << (k & 7))) == 0)
    {
        table[k] = LbPaletteFindColour(engine_palette, (unsigned char)((((r >> 3) << 3) | 4) >> 2),
            (unsigned char)((((g >> 3) << 3) | 4) >> 2), (unsigned char)((((b >> 3) << 3) | 4) >> 2));
        made[k >> 3] |= (unsigned char)(1 << (k & 7));
    }
    return table[k];
}

/** The plain lettering's height for a share of the page's unit. */
static int ssc_plain(float units)
{
    return max(world_window_plain_cap(), (int)(units * ss.u + 0.5f));
}

/** world_text("Requests"), or "Requests (n)" while some wait. */
static void ssc_req_label(char *out, size_t len)
{
    const int n = ss_requests(NULL, 0);
    if (n > 0)
        snprintf(out, len, world_text("Requests (%d)"), min(n, 99));
    else
        snprintf(out, len, "%s", world_text("Requests"));
}

static void ssc_layout(void)
{
    ss.sw = (int)MyScreenWidth;
    ss.sh = (int)MyScreenHeight;
    const float SW = (float)ss.sw, SH = (float)ss.sh;
    const float scale = (ui_scale_percent > 0) ? (float)ui_scale_percent / 100.0f : 1.0f;
    float u = fmaxf(0.45f, fminf(SW / 1920.0f, SH / 1080.0f) * scale);
    u = fminf(u, fmaxf(0.45f, SH / 560.0f)); /* (room for the title, a few rows and the buttons) */
    u = fminf(u, fmaxf(0.45f, SW / 760.0f)); /* (room for the columns) */
    ss.u = u;
    ssc.fupp = max(8, (int)(u * 22.0f + 0.5f));
    ss_build_rows();
    /* (the frame's ornaments stand out of the window: room for them) */
    const int side = (int)(48.0f * u) + 6, top = (int)(20.0f * u) + 6, bottom = (int)(44.0f * u) + 6;
    const float extra = fmaxf(26.0f, 36.0f * u) + 10.0f * u;
    const float pad = 22.0f * u, title_h = 84.0f * u, head_h = 30.0f * u, foot_h = extra + fmaxf(66.0f * u, (float)max(26, (int)(36.0f * u)) + 18.0f), in = 4.0f * u;
    ss.row_h = floorf(46.0f * u);
    const int wh_max = (int)SH - top - bottom;
    const int ww = min((int)SW - 2 * side, (int)(1480.0f * u));
    const int rows_want = max(8, min(ss.nrows, 40));
    const int wh = min(wh_max, (int)(title_h + head_h + 2.0f * in + ss.row_h * (float)rows_want + foot_h) + 2);
    ssc.ww = ww;
    ssc.wh = wh;
    ssc.wx = ((int)SW - ww) / 2;
    ssc.wy = top + (wh_max - wh) / 2;
    ss.compact = (ww < (int)(1000.0f * u));
    /* the scroll bar: the Load and Save windows' own, its caps outside the track the input pages along */
    const struct TbSprite *bt = get_button_sprite(GBS_vscroll_cap_top_std), *bb = get_button_sprite(GBS_vscroll_cap_bottom_std);
    const int bar_w = (int)(28.0f * u), bar_gap = (int)(8.0f * u);
    ssc.bar_upp = ((bt != NULL) && (bt->SWidth > 0)) ? max(1, bar_w * 16 / bt->SWidth) : 16;
    ssc.bar_w = ((bt != NULL) && (bt->SWidth > 0)) ? bt->SWidth * ssc.bar_upp / 16 : bar_w;
    ssc.cap_t = (bt != NULL) ? bt->SHeight * ssc.bar_upp / 16 : 0;
    ssc.cap_b = (bb != NULL) ? bb->SHeight * ssc.bar_upp / 16 : 0;
    ssc.well[0] = ssc.wx + (int)pad;
    ssc.well[2] = ssc.wx + ww - (int)pad - ssc.bar_w - bar_gap;
    ssc.well[1] = ssc.wy + (int)(title_h + head_h);
    ssc.well[3] = ssc.wy + wh - (int)foot_h;
    ssc.head_y = ssc.wy + (int)title_h;
    ssc.bar_x = ssc.well[2] + bar_gap;
    ss.list[0] = (float)ssc.well[0] + in;
    ss.list[1] = (float)ssc.well[1] + in;
    ss.list[2] = (float)ssc.well[2] - in;
    ss.list[3] = (float)ssc.well[3] - in;
    ss.rows_shown = max(1, (int)floorf((ss.list[3] - ss.list[1]) / ss.row_h));
    ss.bar[0] = (float)ssc.bar_x;
    ss.bar[2] = (float)(ssc.bar_x + ssc.bar_w);
    ss.bar[1] = (float)(ssc.well[1] + ssc.cap_t);
    ss.bar[3] = (float)(ssc.well[3] - ssc.cap_b);
    /* the columns: each as wide as its head and its widest value need (the lettering has a smallest size, the units
       none), the name the rest; on a screen too narrow for that, all but the name narrowed alike */
    static const float fixed[SS_COLS] = {0, 0, 70, 100, 76, 76, 70, 116, 150, 82};
    static const char *const sample[SS_COLS] = {"", "", "888", "888", "888", "888", "888", "88h 88m", "88 min ago", "1280+ ms"};
    const int hcap = ssc_plain(12.0f), vcap = ssc_plain(14.0f);
    float need[SS_COLS], sum = 0.0f;
    for (int c = 0; c < SS_COLS; c++)
    {
        if (c == SsC_Name)
            need[c] = 0.0f;
        else if (c == SsC_Face)
            need[c] = ss.row_h - 8.0f * u + 16.0f * u;
        else
            need[c] = fmaxf(fixed[c] * u, (float)max(world_window_plain_width(ssc_heading(c), hcap),
                world_window_plain_width(sample[c], vcap)) + ((c == SsC_Last) ? SS_LAST_PAD : 12.0f) * u + 8.0f * u);
        sum += need[c];
    }
    const float avail = ss.list[2] - ss.list[0];
    const float k = fminf(1.0f, (avail - 110.0f * u) / fmaxf(1.0f, sum));
    const float name_w = avail - sum * k;
    float x = ss.list[0];
    for (int c = 0; c < SS_COLS; c++)
    {
        ss.col_x[c] = x;
        x += (c == SsC_Name) ? name_w : need[c] * k;
    }
    ss.col_x[SS_COLS] = x;
    /* the foot: Back and Accept Friend Requests on the left, Requests and Close on the right */
    ssc.bh = max(26, (int)(36.0f * u)); /* (the capitals readable on a small screen) */
    ssc.cap = max(max(4, (int)((float)ssc.bh * 0.42f)), min(world_window_plain_cap() + 2, (int)((float)ssc.bh * 0.55f)));
    const int by = ssc.wy + wh - (int)((foot_h - extra) * 0.5f) - ssc.bh / 2 - (int)(4.0f * u);
    const int bgap = (int)(12.0f * u), grow = (int)(ssc.bh * 1.3f);
    const char *back = world_text("Back");
    ss.back[0] = (float)(ssc.well[0] + (int)(10.0f * u));
    ss.back[1] = (float)by;
    ss.back[2] = ss.back[0] + (float)(world_window_display_width(back, ssc.cap) + grow);
    ss.back[3] = (float)(by + ssc.bh);
    ss.close[2] = (float)(ssc.wx + ww - (int)pad - (int)(10.0f * u));
    ss.close[0] = ss.close[2] - (float)(world_window_display_width(world_text("Close"), ssc.cap) + grow);
    ss.close[1] = (float)by;
    ss.close[3] = (float)(by + ssc.bh);
    ss.career[0] = ssc.wx+ww*.68f;
    ss.career[2] = ssc.wx+ww-24*u;
    ss.career[1] = ssc.wy+18*u;
    ss.career[3] = ss.career[1]+ssc.bh;
    char req[64];
    ssc_req_label(req, sizeof(req));
    ss.req[2] = ss.close[0] - (float)bgap;
    ss.req[0] = ss.req[2] - (float)(world_window_display_width(req, ssc.cap) + grow);
    ss.req[1] = (float)by;
    ss.req[3] = (float)(by + ssc.bh);
    {
        const int side_t = (int)(ssc.bh * 0.78f), pcap = ssc_plain(13.0f);
        const char *label = ss.compact ? world_text("Accept Requests") : world_text("Accept Friend Requests");
        const int tx = (int)ss.back[0], fy = by - (int)extra;
        ss.invite[1] = ss.confirm[1] = fy;
        ss.invite[3] = ss.confirm[3] = fy + ssc.bh;
        ss.confirm[2] = ss.close[2];
        ss.confirm[0] = ss.confirm[2] - 0.20f * ww;
        ss.invite[2] = ss.confirm[0] - bgap;
        ss.invite[0] = ss.invite[2] - 0.43f * ww;
        ssc.tick[0] = tx;
        ssc.tick[1] = fy + (ssc.bh - side_t) / 2;
        ssc.tick[2] = tx + side_t;
        ssc.tick[3] = ssc.tick[1] + side_t;
        ss.toggle[0] = (float)tx;
        ss.toggle[1] = (float)fy;
        ss.toggle[2] = (float)(ssc.tick[2] + (int)(10.0f * u) + world_window_plain_width(label, pcap));
        ss.toggle[3] = (float)(fy + ssc.bh);
        if (ss.toggle[2] > ss.invite[0] - (float)bgap)
            ss.toggle[2] = ss.invite[0] - (float)bgap;
    }
}

/** A button: the side panel's gold bar, lit under the pointer, its word in the game's capitals (off: dim plain). */
static void ssc_button(const float *rf, int mx, int my, TbBool off, TbBool modal, const char *label)
{
    world_window_classic_bar((int)rf[0], (int)rf[1], (int)(rf[2]-rf[0]), (int)(rf[3]-rf[1]), label,
        !modal && ss_in(rf, mx, my), !off);
}

/** A thin rule round a box. */
static void ssc_outline(int x, int y, int w, int h, int lw, TbPixel col)
{
    LbDrawBox(x, y, w, lw, col);
    LbDrawBox(x, y + h - lw, w, lw, col);
    LbDrawBox(x, y, lw, h, col);
    LbDrawBox(x + w - lw, y, lw, h, col);
}

/** A round dot (filled spans). */
static void ssc_dot(int cx, int cy, int r, TbPixel col)
{
    for (int dy = -r; dy <= r; dy++)
    {
        const int half = (int)sqrtf((float)(r * r - dy * dy) + 0.25f);
        LbDrawBox(cx - half, cy + dy, 2 * half + 1, 1, col);
    }
}

/** A ring (its outline only). */
static void ssc_ring(int cx, int cy, int r, TbPixel col)
{
    const int n = max(12, r * 6);
    for (int i = 0; i < n; i++)
    {
        const float a = (float)i * 6.2831853f / (float)n;
        LbDrawBox(cx + (int)lroundf(cosf(a) * (float)r), cy + (int)lroundf(sinf(a) * (float)r), 1, 1, col);
    }
}

/** Online: a green light that beats, a ring spreading from it. */
static void ssc_online(int cx, int cy, int r, unsigned long ms, int seed)
{
    const float t = (float)ms / 1000.0f + (float)seed * 0.37f;
    const float beat = 0.5f + 0.5f * sinf(t * 6.2831853f / 1.6f);
    const float k = fmodf(t, 1.6f) / 1.6f;
    const int rr = r + (int)((float)r * 1.3f * k);
    const float fade = 1.0f - k;
    ssc_ring(cx, cy, rr, ssc_rgb((int)(40.0f + 80.0f * fade), (int)(60.0f + 190.0f * fade), (int)(30.0f + 90.0f * fade)));
    ssc_dot(cx, cy, r, ssc_rgb(10, 90, 36));
    ssc_dot(cx, cy, max(1, r - 1), ssc_rgb((int)(60.0f + 60.0f * beat), (int)(190.0f + 60.0f * beat), (int)(80.0f + 60.0f * beat)));
    ssc_dot(cx - r / 3, cy - r / 3, max(1, r / 3), ssc_rgb(230, 255, 230));
}

static void ssc_portrait(int model, int x, int y, int s)
{
    LbDrawBox(x, y, s, s, ssc_rgb(0, 0, 0));
    const long spr_idx = (model > 0) && (model < CREATURE_TYPES_MAX) ? get_creature_model_graphics(model, CGI_QuerySymbol) : 0;
    const struct TbSprite *spr = (spr_idx > 0) ? get_button_sprite_for_player(spr_idx, my_player_number) : NULL;
    if ((spr != NULL) && (spr->SWidth > 0) && (spr->SHeight > 0))
    {
        const int side = max(spr->SWidth, spr->SHeight);
        const int upp = max(1, (s - 2) * 16 / side);
        LbSpriteDrawResized(x + (s - spr->SWidth * upp / 16) / 2, y + (s - spr->SHeight * upp / 16) / 2, upp, spr);
    } else
        world_window_display(x, y + s / 4, s, s / 2, 1, "?");
    ssc_outline(x, y, s, s, max(1, (int)(ss.u * 1.2f + 0.5f)), world_window_ink(WwI_Rule));
}

/** One row (index i of the rows, k-th shown). */
static void ssc_row(int i, int k, TbBool hot, unsigned long now)
{
    const struct SsRow *r = &ss.rows[i];
    const float u = ss.u;
    const int x0 = (int)ss.list[0], x1 = (int)ss.list[2];
    const int y0 = (int)(ss.list[1] + ss.row_h * (float)k), h = (int)ss.row_h - max(1, (int)(3.0f * u));
    const TbBool sel = ss_selected(r);
    if (sel)
    {
        LbDrawBox(x0, y0, x1 - x0, h, ssc_rgb(74, 42, 18));
        ssc_outline(x0, y0, x1 - x0, h, max(1, (int)(u * 1.4f + 0.5f)), world_window_ink(WwI_Gold));
    } else if (hot)
        LbDrawBox(x0, y0, x1 - x0, h, ssc_rgb(44, 29, 18));
    else if ((k % 2) == 1)
        LbDrawBox(x0, y0, x1 - x0, h, ssc_rgb(18, 13, 9));
    const int cap = ssc_plain(14.0f), ty = y0 + (h - cap) / 2;
    /* the portrait */
    {
        const int s = h - (int)(8.0f * u);
        if (!ss_card(r)) ssc_portrait(r->portrait, (int)ss.col_x[SsC_Face] + (int)(8.0f * u), y0 + (h - s) / 2, s);
    }
    /* the name, "(ai)", a friend's mark */
    {
        const int nx = (int)ss.col_x[SsC_Name] + (int)(10.0f * u), nw = (int)ss.col_x[SsC_Name + 1] - nx - (int)(10.0f * u);
        const int tag_w = r->human ? 0 : world_window_plain_width(world_text(" (ai)"), cap);
        const int fcap = ssc_plain(11.0f);
        const int fr_w = r->friend_ ? world_window_plain_width(world_text("Friend"), fcap) + (int)(22.0f * u) : 0;
        const int name_room = max(20, nw - tag_w - fr_w);
        const int w = min(name_room, world_window_plain_width(r->name, cap));
        world_window_plain(nx, ty, name_room, cap, 0, r->pixel ? r->pixel : (sel ? ssc_rgb(255, 236, 190) : world_window_ink(WwI_Bright)), r->name);
        int x = nx + w;
        if (!r->human)
        {
            world_window_plain(x, ty, tag_w, cap, 0, world_window_ink(WwI_Dim), world_text(" (ai)"));
            x += tag_w;
        }
        if (r->friend_)
        {
            const int bx = x + (int)(10.0f * u), bw = fr_w - (int)(10.0f * u), bh = fcap + (int)(8.0f * u);
            const int byy = y0 + (h - bh) / 2;
            LbDrawBox(bx, byy, bw, bh, ssc_rgb(22, 40, 18));
            ssc_outline(bx, byy, bw, bh, max(1, (int)(u + 0.5f)), world_window_ink(WwI_Green));
            world_window_plain(bx, byy + (bh - fcap) / 2, bw, fcap, 1, world_window_ink(WwI_Green), world_text("Friend"));
        }
    }
    /* the numbers */
    char v[64];
    const int vals[5] = {r->level, r->creatures, r->rooms, r->spells, r->traps};
    for (int n = 0; n < 5; n++)
    {
        const int col = SsC_Level + n;
        ss_count(vals[n], v, sizeof(v));
        world_window_plain((int)ss.col_x[col], ty, (int)(ss.col_x[col + 1] - ss.col_x[col]), cap, 1,
            world_window_ink((vals[n] < 0) ? WwI_Dim : WwI_Bright), v);
    }
    ss_played(r->played, v, sizeof(v));
    world_window_plain((int)ss.col_x[SsC_Played], ty, (int)(ss.col_x[SsC_Played + 1] - ss.col_x[SsC_Played]), cap, 1,
        world_window_ink((r->played < 0) ? WwI_Dim : WwI_Bright), v);
    /* Last Online, to the right; online: the green light left of the word */
    ss_last(r, v, sizeof(v));
    {
        const int cx = (int)ss.col_x[SsC_Last], cw = (int)(ss.col_x[SsC_Last + 1] - ss.col_x[SsC_Last]) - (int)(SS_LAST_PAD * u);
        const TbPixel col = (r->online > 0) ? world_window_ink(WwI_Green) : world_window_ink((r->online < 0) ? WwI_Dim : WwI_Bright);
        world_window_plain(cx, ty, cw, cap, 2, col, v);
        if (r->online > 0)
        {
            const int tw = world_window_plain_width(v, cap), rad = max(2, (int)(5.0f * u));
            ssc_online(cx + cw - tw - (int)(12.0f * u), y0 + h / 2, rad, now, i);
        }
    }
    /* the ping: green to 100 ms, gold to 250, red beyond */
    if (r->ping < 0)
        snprintf(v, sizeof(v), "-");
    else if (r->ping >= 1280)
        snprintf(v, sizeof(v), "1280+ ms");
    else
        snprintf(v, sizeof(v), "%d ms", r->ping);
    {
        const TbPixel pc = (r->ping < 0) ? world_window_ink(WwI_Dim) : ((r->ping <= 100) ? world_window_ink(WwI_Green) :
            ((r->ping <= 250) ? world_window_ink(WwI_Gold) : ssc_rgb(240, 110, 90)));
        world_window_plain((int)ss.col_x[SsC_Ping], ty, (int)(ss.col_x[SsC_Ping + 1] - ss.col_x[SsC_Ping]), cap, 1, pc, v);
    }
}

/** The thumb's own height (pixels). */
static int ssc_thumb_len(void)
{
    const struct TbSprite *thb = get_button_sprite(GBS_vscroll_thumb);
    return (thb != NULL) ? max(4, thb->SHeight * ssc.bar_upp / 16) : (int)(28.0f * ss.u);
}

/** The bar's caps under the pointer: -1 the top one, 1 the bottom one, 0 neither. */
static int ssc_cap_at(int mx, int my)
{
    if ((mx < ssc.bar_x) || (mx >= ssc.bar_x + ssc.bar_w))
        return 0;
    if ((my >= (int)ss.bar[1] - ssc.cap_t) && (my < (int)ss.bar[1]))
        return -1;
    if ((my >= (int)ss.bar[3]) && (my < (int)ss.bar[3] + ssc.cap_b))
        return 1;
    return 0;
}

static void ssc_draw_bar(int mx, int my, TbBool modal)
{
    const struct TbSprite *top = get_button_sprite(GBS_vscroll_cap_top_std), *trk = get_button_sprite(GBS_vscroll_track);
    const struct TbSprite *bot = get_button_sprite(GBS_vscroll_cap_bottom_std), *thb = get_button_sprite(GBS_vscroll_thumb);
    if ((top == NULL) || (trk == NULL) || (bot == NULL) || (thb == NULL) || (trk->SHeight == 0))
        return;
    const int upp = ssc.bar_upp, x = ssc.bar_x, w = ssc.bar_w;
    const int t0 = (int)ss.bar[1], t1 = (int)ss.bar[3];
    const int n = max(1, (int)((float)(t1 - t0) / ((float)trk->SHeight * (float)upp / 16.0f) + 0.5f));
    for (int i = 0; i < n; i++)
    {
        const int ya = t0 + (t1 - t0) * i / n, yb = t0 + (t1 - t0) * (i + 1) / n;
        if (yb > ya)
            LbSpriteDrawScaled(x, ya, trk, trk->SWidth * upp / 16, yb - ya);
    }
    const int cap = modal ? 0 : ssc_cap_at(mx, my);
    const struct TbSprite *top_lit = get_button_sprite(GBS_vscroll_cap_top_act), *bot_lit = get_button_sprite(GBS_vscroll_cap_bottom_act);
    LbSpriteDrawResized(x, t0 - ssc.cap_t, upp, ((cap < 0) && (ss.first > 0) && (top_lit != NULL)) ? top_lit : top);
    LbSpriteDrawResized(x, t1, upp, ((cap > 0) && (ss.first < ss.nrows - ss.rows_shown) && (bot_lit != NULL)) ? bot_lit : bot);
    if (ss.nrows <= ss.rows_shown)
        return;
    float ty, th;
    ss_thumb(&ty, &th);
    const int tx = x + (w - thb->SWidth * upp / 16) / 2;
    const TbBool hot = ss.bar_drag || (!modal && (mx >= x - 4) && (mx < x + w + 4) && (my >= ty) && (my < ty + th));
    if (hot)
        LbSpriteDrawResizedRemap(tx, (int)ty, upp, thb, &pixmap.fade_tables[44 * 256]);
    else
        LbSpriteDrawResized(tx, (int)ty, upp, thb);
}

/** Accept Friend Requests: the in-game options' own tick, and its words. */
static void ssc_draw_toggle(int mx, int my, TbBool modal)
{
    const TbBool on = (ss_accept_shown() != 0);
    const TbBool hot = !modal && ss_in(ss.toggle, mx, my);
    const struct TbSprite *spr = get_button_sprite(on ? GBS_options_button_sma_yes : GBS_options_button_smd_no);
    const int side_t = ssc.tick[3] - ssc.tick[1];
    if ((spr != NULL) && (spr->SHeight > 0))
    {
        const int upp = max(1, side_t * 16 / spr->SHeight);
        if (hot)
            LbSpriteDrawResizedRemap(ssc.tick[0], ssc.tick[1], upp, spr, &pixmap.fade_tables[40 * 256]);
        else
            LbSpriteDrawResized(ssc.tick[0], ssc.tick[1], upp, spr);
    }
    const int pcap = ssc_plain(13.0f);
    const int lx = ssc.tick[2] + (int)(10.0f * ss.u);
    world_window_plain(lx, (int)ss.toggle[1] + ((int)(ss.toggle[3] - ss.toggle[1]) - pcap) / 2, (int)ss.toggle[2] - lx, pcap, 0,
        hot ? ssc_rgb(255, 228, 128) : world_window_ink(WwI_Bright), ss.compact ? world_text("Accept Requests") : world_text("Accept Friend Requests"));
}

/** The right click's menu, in the game's message box. */
static void ssc_draw_menu(int mx, int my, unsigned long now)
{
    ss_menu_layout(now);
    const float u = ss.u;
    const float *m = ss.menu_r;
    draw_round_slab64k((int)m[0], (int)m[1], max(8, (int)(u * 16.0f)), (int)(m[2] - m[0]), (int)(m[3] - m[1]), ROUNDSLAB64K_DARKER);
    const TbBool human = ss_menu_human();
    const struct SsRow *r = ss_row_by_key(ss.menu_key);
    const TbBool fake = (r != NULL) && r->fake;
    const TbBool self = (r != NULL) && r->self;
    TbBool fr_on = false;
    const char *fr = world_text(ss_friend_label(&fr_on));
    const int action = ss_relocation_action(r);
    const char *labels[SS_MENU_ITEMS] = {world_text("Send Message"), fr, world_text("Trade"), world_text("Profile"), ss_relocation_label(action)};
    const TbBool trade_on = hh_local_allows(HH_Overseer) && human && !self && (r != NULL) && (r->online > 0);
    const TbBool on[SS_MENU_ITEMS] = {(human && !self) || fake, (human && !self && fr_on) || fake, trade_on || fake, human, action != 0};
    const int cap = ssc_plain(15.0f);
    for (int i = 0; i < SS_MENU_ITEMS; i++)
    {
        const float *ir = ss.item_r[i];
        const TbBool hot = on[i] && ss_in(ir, mx, my);
        const int x = (int)ir[0], y = (int)ir[1], w = (int)(ir[2] - ir[0]), h = (int)(ir[3] - ir[1]);
        if (hot)
        {
            LbDrawBox(x, y, w, h, ssc_rgb(74, 42, 18));
            ssc_outline(x, y, w, h, max(1, (int)(u + 0.5f)), world_window_ink(WwI_Gold));
        }
        world_window_plain(x + (int)(12.0f * u), y + (h - cap) / 2, w - (int)(20.0f * u), cap, 0,
            on[i] ? (hot ? ssc_rgb(255, 228, 128) : world_window_ink(WwI_Bright)) : ssc_rgb(108, 98, 84), labels[i]);
    }
    const float a = ss_note_alpha(now);
    if ((ss.note_item >= 0) && (a > 0.35f))
    {
        const float *ir = ss.item_r[ss.note_item];
        const int ncap = ssc_plain(12.0f);
        world_window_plain((int)ir[0] + (int)(12.0f * u), (int)ir[3] + (int)(34.0f * u * ss_ease(a)) / 2 - ncap / 2,
            (int)(ir[2] - ir[0]) - (int)(20.0f * u), ncap, 0, ss.note_good ? world_window_ink(WwI_Green) : ssc_rgb(255, 150, 100), world_text(ss.note));
    }
}

/** The Friend Requests window: the game's window, a name and Refuse / Accept for each. */
static void ssc_draw_requests(int mx, int my)
{
    ss_req_layout();
    const float u = ss.u;
    const int x0 = (int)ss.req_r[0], y0 = (int)ss.req_r[1], x1 = (int)ss.req_r[2], y1 = (int)ss.req_r[3];
    world_window_frame(x0, y0, x1 - x0, y1 - y0, ssc.fupp);
    world_window_display(x0 + (int)(22.0f * u), y0 + (int)(18.0f * u), x1 - x0 - (int)(44.0f * u), max(world_window_plain_cap() + 4, (int)(18.0f * u)), 1,
        world_text("Friend Requests"));
    LbDrawBox(x0 + (int)(20.0f * u), y0 + (int)(56.0f * u), x1 - x0 - (int)(40.0f * u), max(1, (int)(u * 1.4f + 0.5f)),
        world_window_ink(WwI_Rule));
    TbBool any = false;
    const int cap = ssc_plain(15.0f);
    for (int i = 0; i < SS_REQ_ROWS; i++)
    {
        const PlayerNumber q = ss.req_seat[i];
        if (q == PLAYER_NONE)
            continue;
        any = true;
        const struct PlayerInfo *player = get_player(q);
        const char *name = ((player != NULL) && (player->player_name[0] != 0)) ? player->player_name : world_text("Keeper");
        const int ry = (int)ss.req_btn[i][0][1], rh = (int)(ss.req_btn[i][0][3] - ss.req_btn[i][0][1]);
        const int nw = (int)ss.req_btn[i][0][0] - x0 - (int)(34.0f * u);
        world_window_plain(x0 + (int)(22.0f * u), ry + (rh - cap) / 2, nw, cap, 0, world_window_ink(WwI_Bright), name);
        for (int b = 0; b < 2; b++)
            ssc_button(ss.req_btn[i][b], mx, my, false, false, b ? world_text("Accept") : world_text("Refuse"));
    }
    if (!any)
        world_window_plain(x0, y0 + (int)(76.0f * u), x1 - x0, cap, 1, world_window_ink(WwI_Dim), world_text("No Friend Requests."));
    ssc_button(ss.req_close, mx, my, false, false, world_text("Close"));
    (void)y1;
}

/** A tooltip in the game's message box, after the pointer has rested a moment: the switch's, Requests', a row's. */
static void ssc_tip(int mx, int my, TbBool modal)
{
    int key = -1;
    if (!modal && !ss.bar_drag)
    {
        if (ss_in(ss.toggle, mx, my))
            key = 1;
        else if (ss_in(ss.req, mx, my))
            key = 2;
        else
        {
            const int i = ss_row_at(mx, my);
            if (i >= 0)
                key = 100 + ss.rows[i].key;
        }
    }
    if (key != ssc.tip_key)
    {
        ssc.tip_key = key;
        ssc.tip_since = LbTimerClock();
    }
    if (key < 0)
        return;
    if ((unsigned long)LbTimerClock() - ssc.tip_since < ((key >= 100) ? SSC_ROW_TIP_MS : SSC_TIP_MS))
        return;
    enum { SSC_TIP_ROWS = 10 };
    static char rows[SSC_TIP_ROWS][WORLD_WINDOW_LINE];
    int ink[SSC_TIP_ROWS];
    TbBool head[SSC_TIP_ROWS];
    int nr = 0;
    const float u = ss.u;
    const int tw = (int)fminf(400.0f * u, (float)MyScreenWidth - 24.0f * u), pad = (int)(16.0f * u);
    const int cap = ssc_plain(10.0f), hcap = max(cap + 4, (int)(14.0f * u));
    const int iw = tw - 2 * pad;
#define SSC_HEAD(text_) do { snprintf(rows[nr], WORLD_WINDOW_LINE, "%s", (text_)); head[nr] = true; ink[nr] = WwI_Gold; nr++; } while (0)
#define SSC_ADD(text_, ink_) do { const int got_ = world_window_plain_wrap((text_), cap, iw, &rows[nr], SSC_TIP_ROWS - nr); \
        for (int q_ = 0; q_ < got_; q_++) { ink[nr + q_] = (ink_); head[nr + q_] = false; } nr += got_; } while (0)
    char line[160];
    if (key == 1)
    {
        SSC_HEAD(world_text("Accept Friend Requests"));
        SSC_ADD(world_text("On: other players can send you a Friend Request. Off: nobody can."), WwI_Bright);
    } else if (key == 2)
    {
        const int n = ss_requests(NULL, 0);
        SSC_HEAD(world_text("Friend Requests"));
        SSC_ADD(world_text("Requests from other players, each to Accept or Refuse. Friends are allied."), WwI_Bright);
        snprintf(line, sizeof(line), world_text("%d waiting."), n);
        SSC_ADD(line, n > 0 ? WwI_Gold : WwI_Dim);
    } else
    {
        const struct SsRow *r = ss_row_by_key(key - 100);
        if (r == NULL)
            return;
        SSC_HEAD(r->name);
        if (r->human)
        {
            SSC_ADD(r->friend_ ? world_text("A player, your friend.") : world_text("A player of this world."), WwI_Bright);
            SSC_ADD(world_text("Right-click: Send Message, Friend Request, Profile."), WwI_Gold);
        } else
            SSC_ADD(world_text("A computer keeper you have met."), WwI_Bright);
    }
#undef SSC_HEAD
#undef SSC_ADD
    if (nr <= 0)
        return;
    const int lh = cap * 17 / 10, hh = hcap * 19 / 10;
    int th = 2 * pad;
    for (int k = 0; k < nr; k++)
        th += head[k] ? hh : lh;
    const int gap = (int)(14.0f * u);
    int x, y;
    if (key >= 100)
    {
        x = mx + gap;
        y = my + gap;
    } else
    {
        const float *r = (key == 1) ? ss.toggle : ss.req;
        x = (int)((r[0] + r[2]) * 0.5f) - tw / 2;
        y = (int)r[1] - gap - th;
    }
    x = max(4, min(x, (int)MyScreenWidth - 4 - tw));
    y = max(4, min(y, (int)MyScreenHeight - 4 - th));
    draw_round_slab64k(x, y, max(8, (int)(u * 16.0f)), tw, th, ROUNDSLAB64K_DARKER);
    int yy = y + pad;
    for (int k = 0; k < nr; k++)
    {
        if (head[k])
        {
            world_window_display(x + pad, yy + (hh - hcap) / 2, iw, hcap, 0, rows[k]);
            yy += hh;
            continue;
        }
        world_window_plain(x + pad, yy + (lh - cap) / 2, iw, cap, 0, world_window_ink(ink[k]), rows[k]);
        yy += lh;
    }
}

static void ssc_draw(void)
{
    const int mx = GetMouseX(), my = GetMouseY();
    const unsigned long now = LbTimerClock();
    const float u = ss.u;
    const TbBool modal = ss.menu_open || ss.req_open || world_keeper_panel_open();
    const unsigned short flg = RendererGetDrawFlags();
    RendererSetDrawFlags(0);
    world_window_frame(ssc.wx, ssc.wy, ssc.ww, ssc.wh, ssc.fupp);
    /* the title and who is in the list */
    {
        int players = 0, keepers = 0;
        for (int i = 0; i < ss.nrows; i++)
        {
            if (ss.rows[i].human)
                players++;
            else
                keepers++;
        }
        char sub[128];
        ss_summary(sub, sizeof(sub), players, keepers);
        world_window_display(ssc.wx + (int)(24.0f * u), ssc.wy + (int)(16.0f * u), ssc.ww - (int)(48.0f * u), max(world_window_plain_cap() + 6, (int)(20.0f * u)),
            1, world_text("Social"));
        world_window_plain(ssc.wx + (int)(24.0f * u), ssc.wy + (int)(48.0f * u), ssc.ww - (int)(48.0f * u), ssc_plain(12.0f), 1,
            world_window_ink(WwI_Dim), sub);
    }
    /* the columns' heads */
    {
        const int hcap = ssc_plain(12.0f), hy = ssc.head_y + ((ssc.well[1] - ssc.head_y) - hcap) / 2 - (int)(2.0f * u);
        for (int col = 1; col < SS_COLS; col++)
        {
            const int cx = (int)ss.col_x[col], cw = (int)(ss.col_x[col + 1] - ss.col_x[col]);
            if (col == SsC_Name)
                world_window_plain(cx + (int)(10.0f * u), hy, cw - (int)(10.0f * u), hcap, 0, world_window_ink(WwI_Gold), ssc_heading(col));
            else if (col == SsC_Last)
                world_window_plain(cx, hy, cw - (int)(SS_LAST_PAD * u), hcap, 2, world_window_ink(WwI_Gold), ssc_heading(col));
            else
                world_window_plain(cx + (int)(2.0f * u), hy, cw - (int)(4.0f * u), hcap, 1, world_window_ink(WwI_Gold), ssc_heading(col));
        }
    }
    /* the rows' well */
    {
        const int lw = max(1, (int)(u * 1.2f + 0.5f));
        const int x = ssc.well[0] - lw, y = ssc.well[1] - lw, w = ssc.well[2] - ssc.well[0] + 2 * lw, h = ssc.well[3] - ssc.well[1] + 2 * lw;
        LbDrawBox(x, y, w, h, ssc_rgb(0, 0, 0));
        ssc_outline(x, y, w, h, lw, world_window_ink(WwI_Rule));
    }
    const int hot_row = modal ? -1 : ss_row_at(mx, my);
    for (int k = 0; k < ss.rows_shown; k++)
    {
        const int i = ss.first + k;
        if (i >= ss.nrows)
            break;
        ssc_row(i, k, i == hot_row, now);
    }
    if (ss.nrows == 0)
        world_window_plain((int)ss.list[0], (int)ss.list[1] + (int)(30.0f * u), (int)(ss.list[2] - ss.list[0]), ssc_plain(14.0f), 1,
            world_window_ink(WwI_Dim), world_text("No keepers met yet. Explore the world to meet them."));
    ssc_draw_bar(mx, my, modal);
    /* the foot */
    {
        char req[64];
        ssc_req_label(req, sizeof(req));
        ssc_button(ss.career,mx,my,false,modal,world_text("Player Profile"));
        ssc_button(ss.back, mx, my, false, modal, world_text("Back"));
        ssc_draw_toggle(mx, my, modal);
        ssc_button(ss.invite, ss.inviting ? (int)ss.invite[0]+1 : mx, ss.inviting ? (int)ss.invite[1]+1 : my,
            false, modal, ss_invite_label());
        if (ss.ntargets)
            ssc_button(ss.confirm, mx, my, false, modal, world_text("Confirm"));
        ssc_button(ss.req, mx, my, false, modal, req);
        ssc_button(ss.close, mx, my, false, modal, world_text("Close"));
    }
    if (ss.menu_open)
        ssc_draw_menu(mx, my, now);
    else if (ss.req_open)
        ssc_draw_requests(mx, my);
    ssc_tip(mx, my, modal);
    RendererSetDrawFlags(flg);
}

/* The request is a modal on the guest's machine, including when Social
 * is closed. Never put the destructive placement on the Accept button. */
static PlayerNumber ss_coop_host(void)
{
    if (ss.coop_preview) return 0;
    const PlayerNumber me = my_player_number;
    if (!world_endless_active() || netstate_dedicated() || me < 0 || me >= PLAYERS_COUNT ||
        get_local_view_type() != PVT_DungeonTop || world_trade_ui_open() || world_keeper_panel_open())
        return PLAYER_NONE;
    const struct WorldSocial *ws = world_social_state();
    const int host = ws->invite[me];
    return host > 0 && host <= PLAYERS_COUNT && !ws->placement[me].host ? host-1 : PLAYER_NONE;
}

TbBool world_coop_prompt_open(void)
{
    return ss_coop_host() != PLAYER_NONE;
}

struct CoopDialog {
    float u, x, y, w, h, buttons[2][4];
};

static void ss_coop_layout(struct CoopDialog *d)
{
    ss_layout();
    d->u = min(2.0f,min((ss.sw-60)/720.0f,(ss.sh-40)/410.0f));
    const float u = d->u;
    d->w = 720*u;
    d->h = 410*u;
    d->x = (ss.sw-d->w)*0.5f;
    d->y = (ss.sh-d->h)*0.5f;
    for (int i = 0; i < 2; i++)
    {
        float *b = d->buttons[i];
        b[0] = d->x+(122+i*246)*u;
        b[1] = d->y+326*u;
        b[2] = b[0]+230*u;
        b[3] = b[1]+52*u;
    }
}

static void ss_coop_dialog(PlayerNumber host)
{
    struct CoopDialog d;
    ss_coop_layout(&d);
    const int mx = GetMouseX(), my = GetMouseY();
    const float u = d.u;
    const char *name = ss.coop_preview ? "Grimbald" : get_player(host)->player_name;
    const char *lines[] = {
        world_text("Co-op request"), name,
        world_text("Accept to view your ally's Heart and choose a new home."),
        world_text("Place on 5 x 5 unclaimed dirt. Dig to your new Portal."),
        world_text("Your Heart, creatures and Imps move together."),
        world_text("You keep your level, spells, gold and inventory."),
        world_text("You lose your old land, rooms, traps, doors and portals."),
        world_text("Left click to move. Right click to cancel and return.")
    };
    const char *buttons[] = {world_text("Accept"),world_text("Decline")};
    const int offsets[] = {30,72,122,152,196,226,256,289};
    const int n = sizeof(lines)/sizeof(lines[0]);
    if (ssc_on())
    {
        world_window_frame((int)d.x,(int)d.y,(int)d.w,(int)d.h,ssc.fupp);
        world_window_display((int)(d.x+40*u),(int)(d.y+27*u),(int)(640*u),(int)(33*u),1,lines[0]);
        for (int i = 1; i < n; i++)
        {
            const int cap = max(world_window_plain_cap(),(int)((i == 1 ? 20 : 15)*u));
            world_window_plain((int)(d.x+32*u),(int)(d.y+offsets[i]*u),(int)(656*u),cap,1,
                i == 6 ? ssc_rgb(255,138,80) : world_window_ink(i == 1 ? WwI_Gold : WwI_Bright),lines[i]);
        }
        for (int i = 0; i < 2; i++)
            ssc_button(d.buttons[i],mx,my,false,false,buttons[i]);
        return;
    }
    static struct UmHost dialog;
    dialog.name = "coop_request";
    dialog.slot = UmSl_Compass;
    const struct UmStyle st = {u,um_host_flat()};
    const int pad = (int)(12*u);
    const int ox = (int)d.x-pad, oy = (int)d.y-pad;
    char key[180];
    snprintf(key,sizeof(key),"coop %d %d %d %d %d %s",ss.sw,ss.sh,st.flat,
        (int)ss_in(d.buttons[0],mx,my),(int)ss_in(d.buttons[1],mx,my),name);
    if (um_host_begin(&dialog,(int)d.w+2*pad,(int)d.h+2*pad,key))
    {
        struct UiCanvas *c = &dialog.canvas;
        ui_canvas_clear(c);
        um_window(c,&st,pad,pad,pad+d.w,pad+d.h);
        um_rule(c,&st,pad+42*u,pad+105*u,pad+678*u);
        for (int i = 0; i < n; i++)
        {
            const int font = i < 2 ? UiF_Head : UiF_Body;
            const float size = (i == 0 ? 29 : i == 1 ? 21 : 18)*u;
            const UiColour ink = i == 6 ? UIC(255,148,96,255) : i < 2 ? UM_BRIGHT : UM_TEXT;
            ui_text_box(c,font,ui_text_fit(font,size,0,656*u,lines[i]),pad+32*u,pad+offsets[i]*u,
                656*u,27*u,1,ink,0,false,lines[i]);
        }
        for (int i = 0; i < 2; i++)
        {
            const float *b = d.buttons[i];
            um_button(c,&st,b[0]-ox,b[1]-oy,b[2]-ox,b[3]-oy,i ? UmB_Normal : UmB_Primary,
                ss_in(b,mx,my) ? UmS_Hot : UmS_Normal,18*u,buttons[i]);
        }
        um_host_painted(&dialog,LbTimerClock());
    }
    um_host_show(&dialog,ox,oy);
}

static void ss_coop_answer(PlayerNumber host, TbBool accept)
{
    if (ss.coop_preview) { ss.coop_preview = false; return; }
    ss_send(accept ? WSoA_Relocate : WSoA_Decline,host);
    ss_snd(true);
    if (accept) world_social_screen_close();
    SYNCLOG("Co-op: request from keeper %d %s",(int)host,accept ? "accepted" : "declined");
}

static TbBool ss_coop_inputs(PlayerNumber host)
{
    struct CoopDialog d;
    ss_coop_layout(&d);
    if (right_button_released || lbKeyOn[KC_ESCAPE])
    {
        clear_key_pressed(KC_ESCAPE);
        ss_coop_answer(host,false);
    }
    else if (left_button_released)
    {
        for (int i = 0; i < 2; i++)
            if (ss_in(d.buttons[i],GetMouseX(),GetMouseY())) ss_coop_answer(host,i == 0);
    }
    left_button_clicked = left_button_released = right_button_clicked = right_button_released = 0;
    return true;
}

void world_social_screen_draw(void)
{
    const PlayerNumber host = ss_coop_host();
    if (host != PLAYER_NONE) { ss_coop_dialog(host); return; }
    if (!world_social_screen_open())
        return;
    if (profile_visible()) { profile_draw(); return; }
    ss_layout();
    ss_build_rows();
    ss_clamp_first();
    if (ssc_on())
    {
        ssc_draw();
        ss_draw_badges();
        return;
    }
    const int mx = GetMouseX(), my = GetMouseY();
    const unsigned long now = LbTimerClock();
    const struct UmStyle st = {ss.u, um_host_flat()};
    /* the screen: base and parts */
    {
        ss_host.name = "social";
        ss_host.slot = UmSl_Library;
        char bkey[128];
        snprintf(bkey, sizeof(bkey), "%dx%d %.4f %d %d", ss.sw, ss.sh, (double)ss.u, (int)st.flat, (int)ss.compact);
        TbBool full = um_host_begin(&ss_host, ss.sw, ss.sh, bkey);
        if (um_host_base_begin(&ss_host, bkey))
        {
            ss_paint_base(&ss_host.base, &st);
            full = true;
        }
        const TbBool modal = ss.menu_open || ss.req_open || world_keeper_panel_open();
        struct UmPart parts[UM_PARTS];
        int np = 0;
        um_part(parts, &np, 1.0f, 0.0f, ss.back[0], ss.back[1], ss.back[2] - ss.back[0], ss.back[3] - ss.back[1], 16.0f * ss.u,
            um_hash("back %d", (int)(!modal && ss_in(ss.back, mx, my))));
        int players = 0;
        for (int i = 0; i < ss.nrows; i++)
            players += ss.rows[i].human ? 1 : 0;
        um_part(parts, &np, 1.0f, 0.0f, ss.back[2], 0.0f, (float)ss.sw - ss.back[2], ss.top - 2.0f, 0.0f,
            um_hash("title %d %d %d %d", players, ss.nrows - players, (int)(!modal && ss_in(ss.career,mx,my)), (int)(!modal && ss_in(ss.close, mx, my))));
        const int hot_row = modal ? -1 : ss_row_at(mx, my);
        const uint32_t now_min = world_social_state()->now / 30;
        for (int k = 0; k < ss.rows_shown; k++)
        {
            const int i = ss.first + k;
            uint32_t h = um_hash("row %d none", k);
            if (i < ss.nrows)
            {
                const struct SsRow *r = &ss.rows[i];
                h = um_hash("row %d %d %s %d %d %d %d %d %d %ld %d %u %d %d %d %d %u", k, r->key, r->name, r->portrait, r->level,
                    r->creatures, r->rooms, r->spells, r->traps, r->played / 1200, r->online, (unsigned)(r->last_online / 30), r->ping,
                    (int)r->friend_, (int)ss_selected(r), (int)(i == hot_row), (unsigned)now_min);
                h ^= ((uint32_t)r->rgb[0] << 16) | ((uint32_t)r->rgb[1] << 8) | r->rgb[2];
                if (ss_card(r)) h ^= 0x20000000u;
                if (r->human && !r->fake && world_dormant(r->seat)) h ^= 0x10000000u;
            }
            um_part(parts, &np, 1.0f, 0.0f, ss.list[0], ss.list[1] + ss.row_h * (float)k, ss.list[2] - ss.list[0], ss.row_h, 2.0f, h);
        }
        um_part(parts, &np, 1.0f, 0.0f, ss.list[0], ss.list[1], ss.list[2] - ss.list[0], 60.0f * ss.u, 0.0f, um_hash("empty %d", (int)(ss.nrows == 0)));
        {
            float ty, th;
            ss_thumb(&ty, &th);
            const TbBool hot = ss.bar_drag || (!modal && (mx >= ss.bar[0] - 4) && (mx < ss.bar[2] + 4) && (my >= ty) && (my < ty + th));
            um_part(parts, &np, 1.0f, 0.0f, ss.bar[0], ss.bar[1], ss.bar[2] - ss.bar[0], ss.bar[3] - ss.bar[1], 4.0f,
                um_hash("bar %d %d %d %d", ss.first, ss.nrows, ss.rows_shown, (int)hot));
        }
        um_part(parts, &np, 1.0f, 0.0f, ss.toggle[0], ss.toggle[1], 56.0f * ss.u, ss.toggle[3] - ss.toggle[1], 8.0f * ss.u,
            um_hash("toggle %.3f %d", (double)ss_toggle_pos(now), (int)(!modal && ss_in(ss.toggle, mx, my))));
        um_part(parts, &np, 1.0f, 0.0f, ss.invite[0], ss.invite[1], ss.confirm[2] - ss.invite[0],
            ss.invite[3] - ss.invite[1], 8.0f * ss.u, um_hash("hellhound %s %d %d %d %d", ss_invite_label(),
                (int)ss.inviting, ss.ntargets, (int)(!modal && ss_in(ss.invite,mx,my)),
                (int)(!modal && ss_in(ss.confirm,mx,my))));
        um_part(parts, &np, 1.0f, 0.0f, ss.req[0], ss.req[1], ss.req[2] - ss.req[0], ss.req[3] - ss.req[1], 22.0f * ss.u,
            um_hash("req %d %d", ss_requests(NULL, 0), (int)(!modal && ss_in(ss.req, mx, my))));
        if (um_host_parts(&ss_host, parts, np, full))
        {
            ss_paint_live(&ss_host.canvas, &st, mx, my, now);
            um_host_parts_end(&ss_host);
            um_host_painted(&ss_host, now);
        }
        um_host_show(&ss_host, 0, 0);
        ss_draw_badges();
    }
    /* the online orbs: a narrow strip over the Last Online column, painted 30 times a second while one shows */
    {
        int online_k[64];
        int no = 0;
        for (int k = 0; (k < ss.rows_shown) && (no < 64); k++)
        {
            const int i = ss.first + k;
            if ((i < ss.nrows) && (ss.rows[i].online > 0))
                online_k[no++] = k;
        }
        if (no > 0)
        {
            /* (the orb's middle 20 units right of sx: just left of the right-aligned world_text("Online")) */
            const float online_w = ui_text_width(UiF_Body, ui_text_fit(UiF_Body, 16.0f * ss.u, 0.0f,
                ss.col_x[SsC_Last + 1] - ss.col_x[SsC_Last] - 40.0f * ss.u - SS_LAST_PAD * ss.u, world_text("Online")), 0.0f, world_text("Online"));
            const float sx = ss.col_x[SsC_Last + 1] - SS_LAST_PAD * ss.u - online_w - 13.0f * ss.u - 9.5f * ss.u - 20.0f * ss.u;
            const float sw = 44.0f * ss.u, sy = ss.list[1];
            const int cw = (int)ceilf(sw + 32.0f * ss.u), ch = (int)ceilf(ss.list[3] - sy + 40.0f * ss.u);
            const int ox = (int)floorf(sx - 16.0f * ss.u), oy = (int)floorf(sy - 28.0f * ss.u);
            ss_orb_host.name = "social_orbs";
            ss_orb_host.slot = UmSl_LibraryTip;
            char okey[200];
            int len = snprintf(okey, sizeof(okey), "%d %d %d %d %lu %d", cw, ch, ox, oy, st.flat ? 0UL : now / 33UL, (int)st.flat);
            for (int j = 0; (j < no) && (len < (int)sizeof(okey) - 8); j++)
                len += snprintf(okey + len, sizeof(okey) - (size_t)len, " %d", online_k[j]);
            if (um_host_begin(&ss_orb_host, cw, ch, okey))
            {
                for (int j = 0; j < no; j++)
                {
                    const int k = online_k[j];
                    const float cy = ss.list[1] + ss.row_h * (float)k + (ss.row_h - 4.0f * ss.u) * 0.5f - (float)oy;
                    ss_paint_orb(&ss_orb_host.canvas, sx + 20.0f * ss.u - (float)ox, cy, 9.5f * ss.u, now, st.flat, ss.first + k);
                }
                um_host_painted(&ss_orb_host, now);
            }
            um_host_show(&ss_orb_host, ox, oy);
        }
    }
    /* the menu or the Requests window */
    if (ss.menu_open || ss.req_open)
    {
        float r[4];
        if (ss.menu_open)
        {
            ss_menu_layout(now);
            memcpy(r, ss.menu_r, sizeof(r));
        } else
        {
            ss_req_layout();
            memcpy(r, ss.req_r, sizeof(r));
        }
        const int m = (int)um_window_margin(&st);
        const float ox = r[0] - (float)m, oy = r[1] - (float)m;
        const int cw = (int)ceilf(r[2] - r[0]) + 2 * m, ch = (int)ceilf(r[3] - r[1]) + 2 * m;
        ss_over_host.name = "social_over";
        ss_over_host.slot = UmSl_Compass;
        char key[256];
        TbBool fr_on = false;
        const char *fr = ss_friend_label(&fr_on);
        int hot = -1;
        if (ss.menu_open)
            for (int i = 0; i < SS_MENU_ITEMS; i++)
                if (ss_in(ss.item_r[i], mx, my))
                    hot = i;
        snprintf(key, sizeof(key), "%d %d %d %d %.1f %.1f %d %s %d %d %.3f %s %d %u %d %d", (int)ss.menu_open, cw, ch, (int)st.flat,
            (double)ox, (double)oy, ss.menu_key, fr, (int)fr_on, hot, (double)ss_note_alpha(now), ss.note, ss.req_first,
            (unsigned)um_hash("%d %d %d %d", ss_requests(NULL, 0), mx, my, ss_relocation_action(ss_row_by_key(ss.menu_key))), (int)ss.req_open, (int)ss_menu_human());
        if (um_host_begin(&ss_over_host, cw, ch, key))
        {
            if (ss.menu_open)
                ss_paint_menu(&ss_over_host.canvas, &st, ox, oy, mx, my, now);
            else
                ss_paint_requests(&ss_over_host.canvas, &st, ox, oy, mx, my);
            um_host_painted(&ss_over_host, now);
        }
        um_host_show(&ss_over_host, (int)ox, (int)oy);
    }
}

/******************************************************************************/
/* Input: everything goes to the screen while it is open, but a Profile over it */

static void ss_toggle_click(void)
{
    const int want = ss_accept_shown() ? 0 : 1;
    ss.accept_wish = want;
    ss.accept_at = LbTimerClock();
    ss.toggle_anim = ss.accept_at;
    ss_send(WSoA_AcceptToggle, want);
}

static void ss_invite_click(void)
{
    if (ss.inviting && ss.invite_session) {
        ss.inviting = false;
        ss.ntargets = 0;
        hh_ui_team();
        return;
    }
    ss.invite_session = 0;
    const struct HellhoundMember *group = ss_group();
    if (group && group->state == HH_Playing) {
        hh_ui_team();
        return;
    }
    if (group) {
        set_packet_action(get_local_packet(), PckA_Hellhound, (group->session << 8) | HH_Leave, 0, 0, 0);
        return;
    }
    ss.inviting = !ss.inviting;
    ss.ntargets = 0;
    ss.selected = -1;
}

static void ss_invite_toggle(const struct SsRow *r)
{
    if (!r->human || !ss_can_invite(r->seat)) {
        ss_snd(false);
        return;
    }
    const int i = ss_target(r->seat);
    if (i >= 0)
        ss.targets[i] = ss.targets[--ss.ntargets];
    else if (ss.ntargets < ss_invite_limit())
        ss.targets[ss.ntargets++] = r->seat;
    else {
        ss_snd(false);
        return;
    }
    ss_snd(true);
}

static void ss_confirm(void)
{
    if (ss.ntargets && ss.inviting)
    {
        uint32_t targets = 0;
        for (int i = 0; i < ss.ntargets; ++i)
            targets |= (uint32_t)(ss.targets[i] + 1) << (i * 8);
        set_packet_action(get_local_packet(), PckA_Hellhound, HH_Invite | (ss.invite_session << 8), targets, 0, 0);
        if (ss.invite_session) hh_ui_team();
    }
    ss.inviting = false;
    ss.ntargets = 0;
}

TbBool world_social_screen_inputs(void)
{
    const PlayerNumber host = ss_coop_host();
    if (host != PLAYER_NONE) return ss_coop_inputs(host);
    if (profile_input()) return true;
    if (!world_social_screen_open())
        return false;
    ss_layout();
    ss_build_rows();
    ss_clamp_first();
    const int mx = GetMouseX(), my = GetMouseY();
    /* a player's Profile over the screen: its window takes the mouse over it (the game's buttons); a click beside it,
       or Escape, closes it */
    if (world_keeper_panel_open())
    {
        if (lbKeyOn[KC_ESCAPE])
        {
            clear_key_pressed(KC_ESCAPE);
            world_keeper_panel_close();
            return true;
        }
        if (world_keeper_panel_over(mx, my))
            return false;
        if (left_button_released || right_button_released)
        {
            left_button_released = right_button_released = 0;
            left_button_clicked = right_button_clicked = 0;
            world_keeper_panel_close();
        }
        ss.was_down = (lbDisplay.MLeftButton != 0);
        return true;
    }
    if (lbKeyOn[KC_ESCAPE])
    {
        clear_key_pressed(KC_ESCAPE);
        if (ss.menu_open)
            ss.menu_open = false;
        else if (ss.req_open)
            ss.req_open = false;
        else if (ss.inviting)
            ss_invite_click();
        else
            world_social_screen_close();
        return true;
    }
    if (wheel_scrolled_up || wheel_scrolled_down)
    {
        if (ss.req_open)
            ss.req_first += wheel_scrolled_down ? 1 : -1;
        else if (!ss.menu_open)
        {
            ss.first += wheel_scrolled_down ? 1 : -1;
            ss_clamp_first();
        }
        wheel_scrolled_up = wheel_scrolled_down = false;
    }
    /* the bar's thumb dragged with the button held */
    const TbBool down = (lbDisplay.MLeftButton != 0);
    if (down && !ss.was_down && !ss.menu_open && !ss.req_open && (ss.nrows > ss.rows_shown))
    {
        float ty, th;
        ss_thumb(&ty, &th);
        if ((mx >= ss.bar[0] - 4) && (mx < ss.bar[2] + 4) && (my >= ty) && (my < ty + th))
        {
            ss.bar_drag = true;
            ss.dragged = false;
            ss.grab_y = (float)my;
            ss.grab_first = ss.first;
        }
    }
    if (ss.bar_drag)
    {
        float ty, th;
        ss_thumb(&ty, &th);
        const float track = (ss.bar[3] - ss.bar[1]) - th;
        const int span = max(1, ss.nrows - ss.rows_shown);
        if (fabsf((float)my - ss.grab_y) > 2.0f)
            ss.dragged = true;
        if (track > 1.0f)
            ss.first = ss.grab_first + (int)floorf(((float)my - ss.grab_y) / track * (float)span + 0.5f);
        ss_clamp_first();
        if (!down)
            ss.bar_drag = false;
    }
    ss.was_down = down;
    if (left_button_released)
    {
        left_button_released = 0;
        left_button_clicked = 0;
        if (ss.dragged)
        {
            ss.dragged = false;
            return true;
        }
        if (ss.menu_open)
        {
            ss_menu_layout(LbTimerClock());
            int item = -1;
            for (int i = 0; i < SS_MENU_ITEMS; i++)
                if (ss_in(ss.item_r[i], mx, my))
                    item = i;
            if (item >= 0)
                ss_menu_click(item);
            else if (!ss_in(ss.menu_r, mx, my))
            {
                ss.menu_open = false;
                const int i = ss_row_at(mx, my);
                if (i >= 0)
                {
                    ss_snd(true);
                    ss.selected = ss.rows[i].key;
                }
            }
            return true;
        }
        if (ss.req_open)
        {
            ss_req_layout();
            if (ss_in(ss.req_close, mx, my) || !ss_in(ss.req_r, mx, my))
            {
                if (ss_in(ss.req_close, mx, my))
                    ss_snd(true);
                ss.req_open = false;
                return true;
            }
            for (int i = 0; i < SS_REQ_ROWS; i++)
            {
                if (ss.req_seat[i] == PLAYER_NONE)
                    continue;
                for (int b = 0; b < 2; b++)
                    if (ss_in(ss.req_btn[i][b], mx, my))
                    {
                        ss_snd(true);
                        ss_send(b ? WSoA_Accept : WSoA_Refuse, ss.req_seat[i]);
                        pmask_add(&ss.answered, ss.req_seat[i]);
                        ss.answered_at = LbTimerClock();
                        SYNCLOG("World: Social screen: %s player %d's Friend Request", b ? "accepted" : "refused", (int)ss.req_seat[i]);
                    }
            }
            return true;
        }
        if (ss_in(ss.career,mx,my)) {
            ss_snd(true);
            profile_show(false);
            return true;
        }
        if (ss_in(ss.back, mx, my))
        {
            ss_snd(true);
            world_social_screen_close();
            world_keeper_panel_show();
            return true;
        }
        if (ss_in(ss.close, mx, my))
        {
            ss_snd(true);
            world_social_screen_close();
            return true;
        }
        if (ss_in(ss.invite, mx, my) || (ss.ntargets && ss_in(ss.confirm, mx, my))) {
            ss_snd(true);
            if (ss_in(ss.invite, mx, my))
                ss_invite_click();
            else
                ss_confirm();
            return true;
        }
        if (ss_in(ss.toggle, mx, my))
        {
            ss_snd(true);
            ss_toggle_click();
            return true;
        }
        if (ss_in(ss.req, mx, my))
        {
            ss_snd(true);
            ss.req_open = true;
            ss.req_first = 0;
            return true;
        }
        if (ssc_on() && (ssc_cap_at(mx, my) != 0))
        {
            /* the classic bar's caps: a row up or down */
            ss_snd(true);
            ss.first += ssc_cap_at(mx, my);
            ss_clamp_first();
            return true;
        }
        if ((mx >= ss.bar[0] - 4) && (mx < ss.bar[2] + 4) && (my >= ss.bar[1]) && (my < ss.bar[3]) && (ss.nrows > ss.rows_shown))
        {
            float ty, th;
            ss_thumb(&ty, &th);
            if ((my < ty) || (my >= ty + th))
                ss_snd(true);
            if (my < ty)
                ss.first -= ss.rows_shown;
            else if (my >= ty + th)
                ss.first += ss.rows_shown;
            ss_clamp_first();
            return true;
        }
        const int i = ss_row_at(mx, my);
        if (i >= 0)
        {
            if (ss.inviting) {
                ss_invite_toggle(&ss.rows[i]);
                return true;
            }
            if (ss_open_portrait(i,mx,my)) return true;
#ifdef __ANDROID__
            /* (touch has no right button: a tap on the highlighted row opens its menu) */
            if (ss.rows[i].key == ss.selected)
            {
                ss_snd(true);
                ss_menu_open(ss.rows[i].key, mx, my);
                return true;
            }
#endif
            ss_snd(true);
            ss.selected = ss.rows[i].key;
        }
        return true;
    }
    if (right_button_released)
    {
        right_button_released = 0;
        right_button_clicked = 0;
        if (ss.req_open || ss.inviting)
            return true;
        const int i = ss_row_at(mx, my);
        if (i >= 0)
        {
            ss_snd(true);
            ss.selected = ss.rows[i].key;
            ss_menu_open(ss.rows[i].key, mx, my);
        } else
            ss.menu_open = false;
    }
    return true;
}

/******************************************************************************/
static int ss_row_named(const char *name)
{
    if (!strcmp(name,"other") && getenv("KFX_TEST_LOOPBACK"))
        for (int i = 0; i < ss.nrows; i++)
            if (ss.rows[i].human && !ss.rows[i].fake && !ss.rows[i].self && ss.rows[i].online > 0)
                return i;
    for (int i = 0; i < ss.nrows; i++)
        if (ss.rows[i].human && !ss.rows[i].fake && (strcmp(ss.rows[i].name, name) == 0))
            return i;
    return -1;
}

static void ss_net_log(void)
{
    const PlayerNumber me = my_player_number;
    const struct WorldSocial *ws = world_social_state();
    SYNCLOG("World: social net test: I am player %d, accept %d, %d rows, %d requests waiting", (int)me,
        ((me >= 0) && (me < PLAYERS_MAX)) ? (int)ws->seats[me].accept : -1, ss.nrows, ss_requests(NULL, 0));
    for (int i = 0; i < ss.nrows; i++)
    {
        const struct SsRow *r = &ss.rows[i];
        SYNCLOG("World: social net test: row %d: %s%s seat %d, level %d, creatures %d, rooms %d, spells %d, traps %d, online %d, "
            "friend %d, allied %d", i, r->name, r->human ? "" : " (ai)", (int)r->seat, r->level, r->creatures, r->rooms, r->spells,
            r->traps, r->online, (int)r->friend_, (r->seat != PLAYER_NONE) ? (int)players_are_mutual_allies(me, r->seat) : -1);
    }
}

/** KFX_WORLD_SOCIALNET (see the file's head). */
static void ss_net_test(long t)
{
    static char script[512];
    static int loaded = -1;
    if (loaded < 0)
    {
        const char *v = getenv("KFX_WORLD_SOCIALNET");
        loaded = (v != NULL) ? 1 : 0;
        snprintf(script, sizeof(script), "%s", (v != NULL) ? v : "");
    }
    if (loaded != 1)
        return;
    char buf[512];
    snprintf(buf, sizeof(buf), "%s", script);
    for (char *tok = strtok(buf, ","); tok != NULL; tok = strtok(NULL, ","))
    {
        char *at = strchr(tok, '@');
        if ((at == NULL) || (atol(at + 1) != t))
            continue;
        *at = 0;
        ss_layout();
        ss_build_rows();
        char *arg = strchr(tok, ':');
        if (arg != NULL)
            *arg++ = 0;
        const int i = (arg != NULL) ? ss_row_named(arg) : -1;
        if (strcmp(tok, "open") == 0)
            world_social_screen_show();
        else if (strcmp(tok, "log") == 0)
            ss_net_log();
        else if (!strcmp(tok,"profile") && i >= 0 && world_social_screen_open()) {
            const float side = ss.row_h-14*ss.u;
            ss_open_portrait(i,ss.col_x[SsC_Face]+8*ss.u+side/2,ss.list[1]+(i-ss.first)*ss.row_h+5*ss.u+side/2);
            SYNCLOG("Social test: portrait row %d hit %d",i,profile_visible());
        }
        else if (strcmp(tok, "invite") == 0)
            ss_invite_click();
        else if (strcmp(tok, "pick") == 0 && i >= 0)
            ss_invite_toggle(&ss.rows[i]);
        else if (strcmp(tok, "confirm") == 0)
            ss_confirm();
        else if ((strcmp(tok, "accept1") == 0) || (strcmp(tok, "accept0") == 0))
        {
            if (ss_accept_shown() != (tok[6] == '1'))
                ss_toggle_click();
        } else if (getenv("KFX_TEST_LOOPBACK") && i >= 0 && !strcmp(tok,"invite"))
        {
            world_social_screen_show();
            ss_menu_open(ss.rows[i].key,(int)ss.col_x[SsC_Name],(int)ss.list[1]);
            ss_menu_click(SsI_Move);
            world_social_screen_close();
        } else if (getenv("KFX_TEST_LOOPBACK") && !strcmp(tok,"agree") && ss_coop_host() != PLAYER_NONE)
        {
            ss_coop_answer(ss_coop_host(),true);
        } else if (((strcmp(tok, "menureq") == 0) || (strcmp(tok, "remove") == 0)) && (i >= 0))
        {
            world_social_screen_show();
            ss_menu_open(ss.rows[i].key, (int)(ss.col_x[SsC_Name] + 100.0f * ss.u), (int)(ss.list[1] + ss.row_h * 0.5f));
            TbBool on = false;
            const char *label = ss_friend_label(&on);
            ss_menu_click(SsI_Friend);
            SYNCLOG("World: social net test: %s on %s: the item said \"%s\" (%s), the note \"%s\"", tok, arg, label, on ? "on" : "off",
                (ss.note_item >= 0) ? ss.note : "");
        } else if (((strcmp(tok, "acceptfrom") == 0) || (strcmp(tok, "refusefrom") == 0)) && (i >= 0))
        {
            ss_send((tok[0] == 'a') ? WSoA_Accept : WSoA_Refuse, ss.rows[i].seat);
            SYNCLOG("World: social net test: %s %s sent", tok, arg);
        } else if (strcmp(tok, "reqwin") == 0)
        {
            world_social_screen_show();
            ss.req_open = true;
            SYNCLOG("World: social net test: Requests window open (%d waiting)", ss_requests(NULL, 0));
        } else if (strcmp(tok, "eye") == 0)
        {
            const struct Event *found = NULL;
            for (EventIndex e = 1; e < EVENTS_COUNT; e++)
                if (((game.event[e].flags & EvF_Exists) != 0) && (game.event[e].owner == my_player_number) &&
                    world_social_is_event(&game.event[e]))
                    found = &game.event[e];
            char text[128] = "";
            if (found != NULL)
                world_social_event_text(found, text, sizeof(text));
            SYNCLOG("World: social net test: newest Friend Request notice: %s (\"%s\", icon %d)", (found != NULL) ? "found" : "none", text,
                (found != NULL) ? (int)found->icon_idx : -1);
            if (found != NULL)
            {
                activate_event_box(found->index);
                SYNCLOG("World: social net test: its box says \"%s\"", game.evntbox_scroll_window.text);
                world_social_event_eye(found);
                SYNCLOG("World: social net test: the eye pressed: Social screen open %d", (int)world_social_screen_open());
            }
        } else
            SYNCLOG("World: social net test: \"%s\" not done (no row named %s)", tok, (arg != NULL) ? arg : "-");
    }
}

/** Test switch KFX_WORLD_SOCIALTEST=turn: the screen opens at that turn; +40 the first row is highlighted; +60 its menu
 *  (a right click); +100 its Friend Request is pressed; +160 the menu closes and Accept Friend Requests is switched;
 *  +200 Requests opens; +240 it closes, and the bar's thumb is dragged down (+240 press, +250 moved, +260 let go);
 *  +280 the first player's Profile opens over it (if there is a player); +320 it closes; +340 the screen closes. */
void world_social_screen_turn(void)
{
    if (world_social_screen_open() && (get_local_view_type() != PVT_DungeonTop))
        world_social_screen_close();
    static long at = -2;
    static TbBool test_profile;
    if (at == -2)
    {
        const char *v = getenv("KFX_WORLD_SOCIALTEST");
        test_profile = v && strchr(v,'p');
        at = (v != NULL) ? atol(v) : -1;
        if (at >= 0)
            SYNCLOG("World: test switch KFX_WORLD_SOCIALTEST=%ld", at);
    }
    if (netstate_dedicated())
        return;
    /* (counted from the first turn seen here: a loaded world's turns go on from its save) */
    static long first = -1;
    if (first < 0)
        first = (long)game.play_gameturn;
    const long t = (long)game.play_gameturn - first;
    ss_net_test(t);
    /* Isolated multiplayer runs: use the same row toggles and confirmation as a mouse click. */
    const char *test = getenv("KFX_HH_TEST");
    if (test && test[0] && test[1] == 's' && test[2] >= '1' && test[2] <= '0' + HH_GUESTS) {
        static long picked = -1;
        const int want = test[2] - '0';
        if (picked == 0 && strchr(test+3, 'l') && hh_open_slots(get_local_user()) && !ss.inviting) {
            ss_build_rows();
            for (int i = 0; i < ss.nrows; ++i)
                if (ss.rows[i].human && ss_can_invite(ss.rows[i].seat)) {
                    world_social_screen_invite();
                    ss_invite_toggle(&ss.rows[i]);
                    ss_confirm();
                    SYNCLOG("Hellhound test: owner sent a late invitation");
                    picked = -2;
                    break;
                }
        }
        if (picked == -1 && t > 80 && get_local_view_type() == PVT_DungeonTop) {
            ss_build_rows();
            int n = 0;
            for (int i = 0; i < ss.nrows; ++i)
                if (ss.rows[i].human && ss_can_invite(ss.rows[i].seat))
                    ++n;
            if (n >= want) {
                world_social_screen_show();
                ss_invite_click();
                for (int i = 0; i < ss.nrows && ss.ntargets < want; ++i)
                    if (ss.rows[i].human && ss_can_invite(ss.rows[i].seat))
                        ss_invite_toggle(&ss.rows[i]);
                SYNCLOG("Hellhound test: selected %d at %lu", ss.ntargets, (unsigned long)game.play_gameturn);
                picked = t;
            }
        } else if (picked > 0 && t >= picked + 80) {
            ss_confirm();
            picked = 0;
        }
    }
    if (at < 0)
        return;
    if ((t < at) || (t > at + 400))
        return;
    ss_layout();
    ss_build_rows();
    static int profile_step;
    if (test_profile ? profile_step == 0 : t == at)
    {
        if (test_profile) profile_step = 1;
        world_social_screen_show();
        SYNCLOG("World: social test: the screen is open, %d rows (%d fit)", ss.nrows, ss.rows_shown);
        for (int i = 0; i < ss.nrows; i++)
            SYNCLOG("World: social test: row %d: %s%s, level %d, %d creatures, %d rooms, %d spells, %d traps, played %ld, online %d",
                i, ss.rows[i].name, ss.rows[i].human ? "" : " (ai)", ss.rows[i].level, ss.rows[i].creatures, ss.rows[i].rooms,
                ss.rows[i].spells, ss.rows[i].traps, ss.rows[i].played, ss.rows[i].online);
    } else if (test_profile) {
        /* Joined games can receive several turns in one frame. */
        if (profile_step == 1 && t >= at+12) {
            profile_step = 2;
            int x = (int)(ss.career[0]+ss.career[2])/2;
            int y = (int)(ss.career[1]+ss.career[3])/2;
            LbMouseSetPositionInitial(x/max(1,pixel_size),y/max(1,pixel_size));
            left_button_released = 1;
            world_social_screen_inputs();
            SYNCLOG("Social test: Player Profile hit %d",profile_visible());
        }
        if (profile_step == 2 && t >= at+72) { profile_close(); profile_step = 3; }
        if (profile_step == 3 && t >= at+90) { world_social_screen_close(); profile_step = 4; }
    } else if ((t == at + 40) && (ss.nrows > 0))
        ss.selected = ss.rows[0].key;
    else if ((t == at + 60) && (ss.nrows > 0))
    {
        const int mx = (int)(ss.col_x[SsC_Name] + 120.0f * ss.u), my = (int)(ss.list[1] + ss.row_h * 0.5f);
        if (ss.fake && getenv("KFX_COOP_PREVIEW"))
        {
            ss_menu_open(5000, mx, my);
            ss.coop_preview = atoi(getenv("KFX_COOP_PREVIEW")) == 1;
        }
        else
        {
            LbMouseSetPosition(mx, my);
            ss_menu_open(ss.rows[0].key, mx, my);
        }
        TbBool on = false;
        SYNCLOG("World: social test: the menu of %s: middle item \"%s\" (%s)", ss.rows[0].name, ss_friend_label(&on), on ? "on" : "off");
    } else if ((t == at + 100) && ss.menu_open)
    {
        ss.coop_preview = false;
        ss_menu_click(SsI_Friend);
        SYNCLOG("World: social test: Friend Request pressed: note \"%s\"", (ss.note_item >= 0) ? ss.note : "");
    } else if (t == at + 160)
    {
        ss.menu_open = false;
        ss_toggle_click();
        SYNCLOG("World: social test: Accept Friend Requests switched to %d", ss.accept_wish);
    } else if (t == at + 200)
    {
        ss.req_open = true;
        SYNCLOG("World: social test: Requests opens (%d waiting; accept %d)", ss_requests(NULL, 0), ss_accept_shown());
    } else if (t == at + 240)
    {
        ss.req_open = false;
        float ty, th;
        ss_thumb(&ty, &th);
        LbMouseSetPosition((int)((ss.bar[0] + ss.bar[2]) * 0.5f), (int)(ty + th * 0.5f));
        lbDisplay.MLeftButton = 1;
        SYNCLOG("World: social test: the thumb pressed (first row %d of %d, %d fit)", ss.first, ss.nrows, ss.rows_shown);
    } else if (t == at + 250)
    {
        float ty, th;
        ss_thumb(&ty, &th);
        LbMouseSetPosition((int)((ss.bar[0] + ss.bar[2]) * 0.5f), (int)(ss.bar[3] - th * 0.4f));
    } else if (t == at + 260)
    {
        lbDisplay.MLeftButton = 0;
        SYNCLOG("World: social test: the thumb let go: first row %d (dragged %d)", ss.first, (int)ss.dragged);
    } else if (t == at + 280)
    {
        PlayerNumber who = PLAYER_NONE;
        for (int i = 0; (i < ss.nrows) && (who == PLAYER_NONE); i++)
            if (ss.rows[i].human && !ss.rows[i].fake)
                who = ss.rows[i].seat;
        if (who == PLAYER_NONE)
            who = my_player_number; /* (alone: the view-only Profile of one's own, to see it) */
        world_keeper_panel_show_player(who);
        SYNCLOG("World: social test: player %d's Profile opens over the screen (panel open %d)", (int)who, (int)world_keeper_panel_open());
    } else if (t == at + 320)
        world_keeper_panel_close();
    else if (t == at + 340)
        world_social_screen_close();
}

/** Touch (Android, 2026-12-10): the list's scroll bar at the point (screen pixels): a finger there drags it. */
TbBool world_social_screen_bar_at(long x, long y)
{
    if (!world_social_screen_open() || (ss.bar[2] <= ss.bar[0]))
        return false;
    const float pad = 10.0f;
    return ((float)x >= ss.bar[0] - pad) && ((float)x < ss.bar[2] + pad) && ((float)y >= ss.bar[1]) && ((float)y < ss.bar[3]);
}
