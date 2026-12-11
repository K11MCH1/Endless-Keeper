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
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "world_social_screen.h"
#include "world_social.h"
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
#include "post_inc.h"

#define SS_ROWS_MAX (PLAYERS_MAX + WORLD_SOCIAL_SEEN + 64)
#define SS_COLS 10
#define SS_NOTE_IN 250UL
#define SS_NOTE_HOLD 2500UL
#define SS_NOTE_OUT 250UL
#define SS_MENU_ITEMS 3
#define SS_REQ_ROWS 6
#define SS_LAST_PAD 14.0f  /* Last Online's right margin (units) */

enum SsCol { SsC_Face = 0, SsC_Name, SsC_Level, SsC_Creatures, SsC_Rooms, SsC_Spells, SsC_Traps, SsC_Played, SsC_Last, SsC_Ping };
/* the hot spots of the screen (besides the rows) */
enum SsHot { SsH_None = 0, SsH_Back, SsH_Toggle, SsH_Requests, SsH_Bar, SsH_Row };

struct SsRow {
    int key;                /* a player: its seat; a computer keeper: 1000 + world index */
    TbBool human, fake;
    PlayerNumber seat;      /* a player's seat (PLAYER_NONE: a keeper) */
    int32_t keeper;         /* a keeper's world index + 1 */
    char name[40];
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
    float back[4], toggle[4], req[4], close[4];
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
TbBool world_social_screen_open(void)
{
    return ss.open && world_mode_active() && !netstate_dedicated();
}

void world_social_screen_show(void)
{
    if (!world_mode_active() || netstate_dedicated())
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

void world_social_screen_close(void)
{
    if (!ss.open)
        return;
    if (world_keeper_panel_open())
        world_keeper_panel_close();
    ss.open = false;
    ss.menu_open = false;
    ss.req_open = false;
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
        if ((p == me) || (s->kind != WSoK_Human) || (s->joined == 0))
            continue;
        struct SsRow *r = &ss.rows[ss.nrows++];
        memset(r, 0, sizeof(*r));
        r->key = p;
        r->human = true;
        r->seat = p;
        const struct PlayerInfo *player = get_player(p);
        snprintf(r->name, sizeof(r->name), "%s", ((player != NULL) && (player->player_name[0] != 0)) ? player->player_name : "Keeper");
        r->portrait = world_player_stats(p)->portrait;
        r->level = world_player_level(p);
        r->creatures = s->creatures;
        r->rooms = s->rooms;
        r->spells = s->spells;
        r->traps = s->traps;
        r->played = (long)world_player_stats(p)->play_turns;
        r->online = s->online ? 1 : 0;
        r->last_online = s->last_online;
        r->ping = r->online ? world_social_ping_ms(s) : -1;
        r->friend_ = world_social_friends(me, p);
        r->order = s->joined;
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
            for (int k = 0; k < WORLD_SOCIAL_KEEPERS; k++)
            {
                const struct WorldSocialKeeper *wk = &ws->keepers[k];
                if (wk->keeper != r->keeper)
                    continue;
                r->portrait = wk->portrait;
                r->level = wk->level;
                r->creatures = wk->creatures;
                r->rooms = wk->rooms;
                r->spells = wk->spells;
                r->traps = wk->traps;
                break;
            }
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

static void ss_layout(void)
{
    ss.sw = (int)MyScreenWidth;
    ss.sh = (int)MyScreenHeight;
    const float u = max(0.55f, min(1.6f, min((float)ss.sw / 1920.0f, (float)ss.sh / 1080.0f)));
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
    const char *back = ss.compact ? "< Profile" : "< Return to Profile";
    const float bh = 52.0f * u, by = (ss.top - bh) * 0.5f;
    ss.back[0] = ss.pad;
    ss.back[1] = by;
    ss.back[2] = ss.pad + ui_text_width(UiF_Head, 21.0f * u, 0.0f, back) + 40.0f * u;
    ss.back[3] = by + bh;
    /* Close, at the strip's right (the user, 2026-12-05) */
    ss.close[2] = (float)ss.sw - ss.pad;
    ss.close[0] = ss.close[2] - (ui_text_width(UiF_Head, 21.0f * u, 0.0f, "Close") + 40.0f * u);
    ss.close[1] = by;
    ss.close[3] = by + bh;
    const float oy = (ss.opts[1] + ss.opts[3]) * 0.5f;
    ss.toggle[0] = ss.opts[0] + 22.0f * u;
    ss.toggle[1] = oy - 15.0f * u;
    ss.toggle[2] = ss.toggle[0] + 56.0f * u + 16.0f * u + ui_text_width(UiF_Body, 17.0f * u, 0.0f, "Accept Friend Requests");
    ss.toggle[3] = oy + 15.0f * u;
    const float rw = ui_text_width(UiF_Head, 18.0f * u, 0.0f, "Requests") + 64.0f * u;
    ss.req[2] = ss.opts[2] - 22.0f * u;
    ss.req[0] = ss.req[2] - rw;
    ss.req[1] = oy - 22.0f * u;
    ss.req[3] = oy + 22.0f * u;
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

static void ss_played(long turns, char *out, size_t len)
{
    if (turns < 0)
    {
        snprintf(out, len, "-");
        return;
    }
    const unsigned long secs = (unsigned long)turns / (unsigned long)max(turns_per_second, 1);
    if (secs >= 3600)
        snprintf(out, len, "%luh %02lum", secs / 3600, (secs / 60) % 60);
    else
        snprintf(out, len, "%lum", secs / 60);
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
        snprintf(out, len, "Online");
        return;
    }
    if (r->last_online == 0)
    {
        snprintf(out, len, "-");
        return;
    }
    const unsigned long d = (now > r->last_online) ? (unsigned long)(now - r->last_online) : 0UL;
    if (d < 60)
        snprintf(out, len, "Just now");
    else if (d < 3600)
        snprintf(out, len, "%lu min ago", d / 60);
    else if (d < 86400)
        snprintf(out, len, "%lu h ago", d / 3600);
    else if (d < 86400UL * 60)
        snprintf(out, len, "%lu day%s ago", d / 86400, (d / 86400 == 1) ? "" : "s");
    else
        snprintf(out, len, "%lu months ago", d / (86400UL * 30));
}

/******************************************************************************/
/* The menu */

enum SsItem { SsI_Message = 0, SsI_Friend, SsI_Profile };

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
    if ((r == NULL) || !r->human)
        return "Friend Request";
    if (r->fake)
        return r->friend_ ? "Remove Friend" : "Friend Request";
    const struct WorldSocial *ws = world_social_state();
    const PlayerNumber me = my_player_number, q = r->seat;
    if (world_social_friends(me, q))
    {
        *enabled = world_social_apart(me, q);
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

static void ss_note(int item, const char *text, TbBool good)
{
    ss.note_item = item;
    ss.note_at = LbTimerClock();
    ss.note_good = good;
    snprintf(ss.note, sizeof(ss.note), "%s", text);
}

/** The menu's place and its items' (the screen): the note's row grows under its item. */
static void ss_menu_layout(unsigned long now)
{
    const float u = ss.u, w = 250.0f * u, ih = 42.0f * u, pad = 8.0f * u, note_h = 34.0f * u;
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

static void ss_menu_click(int item)
{
    const struct SsRow *r = ss_row_by_key(ss.menu_key);
    if ((r == NULL) || !r->human)
        return; /* (greyed out for a computer keeper) */
    const PlayerNumber me = my_player_number, q = r->seat;
    if (item == SsI_Message)
    {
        ss_note(item, "Personal messages are coming soon", false);
        return;
    }
    if (item == SsI_Profile)
    {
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
        if (!enabled)
        {
            ss_note(item, "Your creatures must leave each other's land", false);
            return;
        }
        ss_send(WSoA_Remove, q);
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
        return; /* (Request Sent) */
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

/** One row (index i of the rows, k-th shown). */
static void ss_paint_row(struct UiCanvas *c, const struct UmStyle *st, int i, int k, TbBool hot)
{
    const struct SsRow *r = &ss.rows[i];
    const float u = ss.u, y0 = ss.list[1] + ss.row_h * (float)k, y1 = y0 + ss.row_h - 4.0f * u;
    const float x0 = ss.list[0], x1 = ss.list[2];
    const TbBool sel = (r->key == ss.selected);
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
    ss_paint_portrait(c, st, r->portrait, ss.col_x[SsC_Face] + 8.0f * u, cy0 + (ch - fs) * 0.5f, fs);
    /* the name, "(ai)", a friend's mark */
    {
        const float nx = ss.col_x[SsC_Name] + 10.0f * u, nw = ss.col_x[SsC_Name + 1] - nx - 10.0f * u;
        const float tag_w = r->human ? 0.0f : ui_text_width(UiF_Body, 15.0f * u, 0.0f, " (ai)");
        const float fr_w = r->friend_ ? ui_text_width(UiF_Head, 11.0f * u, 1.6f * u, "FRIEND") + 18.0f * u + 10.0f * u : 0.0f;
        const float px = ui_text_fit(UiF_Head, (ss.compact ? 17.0f : 20.0f) * u, 0.0f, max(20.0f, nw - tag_w - fr_w), r->name);
        const float w = ui_text_width(UiF_Head, px, 0.0f, r->name);
        ui_text_box(c, UiF_Head, px, nx, cy0, w + 2.0f, ch, 0, sel ? UM_LIGHT : UM_BRIGHT, 0.0f, !st->flat, r->name);
        float x = nx + w;
        if (!r->human)
        {
            ui_text_box(c, UiF_Body, 15.0f * u, x, cy0, tag_w + 2.0f, ch, 0, UM_DIM, 0.0f, false, " (ai)");
            x += tag_w;
        }
        if (r->friend_)
        {
            const float tx0 = x + 10.0f * u, tx1 = x + fr_w, ty0 = cy0 + ch * 0.5f - 10.0f * u, ty1 = ty0 + 20.0f * u;
            ui_fill_rrect(c, tx0, ty0, tx1, ty1, st->flat ? 0.0f : 10.0f * u, UIC(222, 178, 88, 60), UIC(222, 178, 88, 40), false);
            ui_stroke_rrect(c, tx0, ty0, tx1, ty1, st->flat ? 0.0f : 10.0f * u, 1.0f, UM_GOLD);
            ui_text_box(c, UiF_Head, 11.0f * u, tx0, ty0, tx1 - tx0, ty1 - ty0, 1, UM_GOLD_HI, 1.6f * u, false, "FRIEND");
        }
    }
    /* the numbers */
    char v[32];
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
        const float px = ui_text_fit(UiF_Head, 12.5f * u, sp, cw - 10.0f * u, heads[col]);
        ui_text_box(c, UiF_Head, px, (col == SsC_Name) ? cx + 10.0f * u : cx, hy0,
            (col == SsC_Name) ? cw - 10.0f * u : ((col == SsC_Last) ? cw - SS_LAST_PAD * u : cw), hh,
            (col == SsC_Name) ? 0 : ((col == SsC_Last) ? 2 : 1), UM_GOLD, sp, false, heads[col]);
    }
    um_rule(c, st, ss.list[0], ss.list[1] - 4.0f * u, ss.card[2] - 14.0f * u);
    /* the options' words */
    ui_text_box(c, UiF_Body, 17.0f * u, ss.toggle[0] + 72.0f * u, ss.toggle[1], ss.toggle[2] - ss.toggle[0] - 72.0f * u,
        ss.toggle[3] - ss.toggle[1], 0, UM_TEXT, 0.0f, false, "Accept Friend Requests");
}

/** The live layer: what changes (buttons' states, the rows, the bar, the switch, the title's counts). */
static void ss_paint_live(struct UiCanvas *c, const struct UmStyle *st, int mx, int my, unsigned long now)
{
    const float u = ss.u;
    const TbBool modal = ss.menu_open || ss.req_open || world_keeper_panel_open();
    um_button(c, st, ss.back[0], ss.back[1], ss.back[2], ss.back[3], UmB_Normal,
        (!modal && ss_in(ss.back, mx, my)) ? UmS_Hot : UmS_Normal, 21.0f * u, ss.compact ? "< Profile" : "< Return to Profile");
    um_button(c, st, ss.close[0], ss.close[1], ss.close[2], ss.close[3], UmB_Normal,
        (!modal && ss_in(ss.close, mx, my)) ? UmS_Hot : UmS_Normal, 21.0f * u, "Close");
    {
        int players = 0, keepers = 0;
        for (int i = 0; i < ss.nrows; i++)
        {
            if (ss.rows[i].human)
                players++;
            else
                keepers++;
        }
        char sub[96];
        snprintf(sub, sizeof(sub), "%d player%s, %d keeper%s met", players, (players == 1) ? "" : "s", keepers,
            (keepers == 1) ? "" : "s");
        const float mid_l = ss.back[2] + 16.0f * u, mid_r = ss.close[0] - 16.0f * u;
        const float tw = ui_text_width(UiF_Head, 15.0f * u, 4.5f * u, "SOCIAL");
        if (!ss.compact)
            ui_text(c, UiF_Head, 15.0f * u, (mid_l + mid_r - tw) * 0.5f, ss.top * 0.5f - 2.0f * u, UM_GOLD, 4.5f * u, false, "SOCIAL");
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
        ss_paint_row(c, st, i, k, i == hot_row);
    }
    if (ss.nrows == 0)
        ui_text_box(c, UiF_Body, 17.0f * u, ss.list[0], ss.list[1] + 30.0f * u, ss.list[2] - ss.list[0], 30.0f * u, 1, UM_DIM, 0.0f,
            false, "No keepers met yet. Explore the world to meet them.");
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
    /* Requests, and its sphere */
    {
        const int n = ss_requests(NULL, 0);
        um_button(c, st, ss.req[0], ss.req[1], ss.req[2], ss.req[3], UmB_Normal,
            (!modal && ss_in(ss.req, mx, my)) ? UmS_Hot : UmS_Normal, 18.0f * u, "Requests");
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
    TbBool fr_on = false;
    const char *fr = ss_friend_label(&fr_on);
    const char *labels[SS_MENU_ITEMS] = {"Send Message", fr, "Profile"};
    const TbBool on[SS_MENU_ITEMS] = {human || fake, (human && fr_on) || fake, human};
    for (int i = 0; i < SS_MENU_ITEMS; i++)
    {
        const float *ir = ss.item_r[i];
        const TbBool hot = on[i] && ss_in(ir, mx, my);
        if (hot)
            ui_fill_rrect(c, ir[0] - ox, ir[1] - oy, ir[2] - ox, ir[3] - oy, st->flat ? 0.0f : 8.0f * u, UIC(255, 150, 70, 60),
                UIC(255, 110, 40, 40), false);
        ui_text_box(c, UiF_Head, 17.0f * u, ir[0] - ox + 14.0f * u, ir[1] - oy, ir[2] - ir[0] - 20.0f * u, ir[3] - ir[1], 0,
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
        ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, 14.5f * u, 0.0f, ir[2] - ir[0] - 20.0f * u, ss.note), ir[0] - ox + 14.0f * u,
            y0 - oy + 2.0f * u, ir[2] - ir[0] - 20.0f * u, 30.0f * u, 0, (col & 0x00FFFFFFu) | (al << 24), 0.0f, false, ss.note);
        ui_canvas_unclip(c);
    }
}

static void ss_paint_requests(struct UiCanvas *c, const struct UmStyle *st, float ox, float oy, int mx, int my)
{
    const float u = ss.u, x0 = ss.req_r[0] - ox, y0 = ss.req_r[1] - oy, x1 = ss.req_r[2] - ox;
    ss_window(c, st, x0, y0, x1, ss.req_r[3] - oy);
    ui_text_box(c, UiF_Head, 22.0f * u, x0 + 22.0f * u, y0 + 10.0f * u, x1 - x0 - 44.0f * u, 40.0f * u, 0, UM_BRIGHT, 0.0f, !st->flat,
        "Friend Requests");
    um_rule(c, st, x0 + 20.0f * u, y0 + 56.0f * u, x1 - 20.0f * u);
    TbBool any = false;
    for (int i = 0; i < SS_REQ_ROWS; i++)
    {
        const PlayerNumber q = ss.req_seat[i];
        if (q == PLAYER_NONE)
            continue;
        any = true;
        const struct PlayerInfo *player = get_player(q);
        const char *name = ((player != NULL) && (player->player_name[0] != 0)) ? player->player_name : "Keeper";
        const float ry = ss.req_btn[i][0][1], rh = ss.req_btn[i][0][3] - ry;
        const float nw = ss.req_btn[i][0][0] - ss.req_r[0] - 34.0f * u;
        ui_text_box(c, UiF_Head, ui_text_fit(UiF_Head, 19.0f * u, 0.0f, nw, name), x0 + 22.0f * u, ry - oy, nw, rh, 0, UM_TEXT, 0.0f,
            !st->flat, name);
        for (int b = 0; b < 2; b++)
        {
            const float *br = ss.req_btn[i][b];
            um_button(c, st, br[0] - ox, br[1] - oy, br[2] - ox, br[3] - oy, b ? UmB_Primary : UmB_Danger,
                ss_in(br, mx, my) ? UmS_Hot : UmS_Normal, 16.0f * u, b ? "Accept" : "Refuse");
        }
    }
    if (!any)
        ui_text_box(c, UiF_Body, 16.0f * u, x0, y0 + 62.0f * u, x1 - x0, 54.0f * u, 1, UM_DIM, 0.0f, false, "No Friend Requests.");
    um_button(c, st, ss.req_close[0] - ox, ss.req_close[1] - oy, ss.req_close[2] - ox, ss.req_close[3] - oy, UmB_Normal,
        ss_in(ss.req_close, mx, my) ? UmS_Hot : UmS_Normal, 17.0f * u, "Close");
}

void world_social_screen_draw(void)
{
    if (!world_social_screen_open())
        return;
    ss_layout();
    ss_build_rows();
    ss_clamp_first();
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
            um_hash("title %d %d %d", players, ss.nrows - players, (int)(!modal && ss_in(ss.close, mx, my))));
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
                    (int)r->friend_, (int)(r->key == ss.selected), (int)(i == hot_row), (unsigned)now_min);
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
        um_part(parts, &np, 1.0f, 0.0f, ss.req[0], ss.req[1], ss.req[2] - ss.req[0], ss.req[3] - ss.req[1], 22.0f * ss.u,
            um_hash("req %d %d", ss_requests(NULL, 0), (int)(!modal && ss_in(ss.req, mx, my))));
        if (um_host_parts(&ss_host, parts, np, full))
        {
            ss_paint_live(&ss_host.canvas, &st, mx, my, now);
            um_host_parts_end(&ss_host);
            um_host_painted(&ss_host, now);
        }
        um_host_show(&ss_host, 0, 0);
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
            /* (the orb's middle 20 units right of sx: just left of the right-aligned "Online") */
            const float online_w = ui_text_width(UiF_Body, ui_text_fit(UiF_Body, 16.0f * ss.u, 0.0f,
                ss.col_x[SsC_Last + 1] - ss.col_x[SsC_Last] - 40.0f * ss.u - SS_LAST_PAD * ss.u, "Online"), 0.0f, "Online");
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
            (unsigned)um_hash("%d %d %d", ss_requests(NULL, 0), mx, my), (int)ss.req_open, (int)ss_menu_human());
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

TbBool world_social_screen_inputs(void)
{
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
                    ss.selected = ss.rows[i].key;
            }
            return true;
        }
        if (ss.req_open)
        {
            ss_req_layout();
            if (ss_in(ss.req_close, mx, my) || !ss_in(ss.req_r, mx, my))
            {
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
                        ss_send(b ? WSoA_Accept : WSoA_Refuse, ss.req_seat[i]);
                        pmask_add(&ss.answered, ss.req_seat[i]);
                        ss.answered_at = LbTimerClock();
                        SYNCLOG("World: Social screen: %s player %d's Friend Request", b ? "accepted" : "refused", (int)ss.req_seat[i]);
                    }
            }
            return true;
        }
        if (ss_in(ss.back, mx, my))
        {
            world_social_screen_close();
            world_keeper_panel_show();
            return true;
        }
        if (ss_in(ss.close, mx, my))
        {
            world_social_screen_close();
            return true;
        }
        if (ss_in(ss.toggle, mx, my))
        {
            ss_toggle_click();
            return true;
        }
        if (ss_in(ss.req, mx, my))
        {
            ss.req_open = true;
            ss.req_first = 0;
            return true;
        }
        if ((mx >= ss.bar[0] - 4) && (mx < ss.bar[2] + 4) && (my >= ss.bar[1]) && (my < ss.bar[3]) && (ss.nrows > ss.rows_shown))
        {
            float ty, th;
            ss_thumb(&ty, &th);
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
#ifdef __ANDROID__
            /* (touch has no right button: a tap on the highlighted row opens its menu) */
            if (ss.rows[i].key == ss.selected)
            {
                ss_menu_open(ss.rows[i].key, mx, my);
                return true;
            }
#endif
            ss.selected = ss.rows[i].key;
        }
        return true;
    }
    if (right_button_released)
    {
        right_button_released = 0;
        right_button_clicked = 0;
        if (ss.req_open)
            return true;
        const int i = ss_row_at(mx, my);
        if (i >= 0)
        {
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
        else if ((strcmp(tok, "accept1") == 0) || (strcmp(tok, "accept0") == 0))
        {
            if (ss_accept_shown() != (tok[6] == '1'))
                ss_toggle_click();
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
    if (at == -2)
    {
        const char *v = getenv("KFX_WORLD_SOCIALTEST");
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
    if (at < 0)
        return;
    if ((t < at) || (t > at + 400))
        return;
    ss_layout();
    ss_build_rows();
    if (t == at)
    {
        world_social_screen_show();
        SYNCLOG("World: social test: the screen is open, %d rows (%d fit)", ss.nrows, ss.rows_shown);
        for (int i = 0; i < ss.nrows; i++)
            SYNCLOG("World: social test: row %d: %s%s, level %d, %d creatures, %d rooms, %d spells, %d traps, played %ld, online %d",
                i, ss.rows[i].name, ss.rows[i].human ? "" : " (ai)", ss.rows[i].level, ss.rows[i].creatures, ss.rows[i].rooms,
                ss.rows[i].spells, ss.rows[i].traps, ss.rows[i].played, ss.rows[i].online);
    } else if ((t == at + 40) && (ss.nrows > 0))
        ss.selected = ss.rows[0].key;
    else if ((t == at + 60) && (ss.nrows > 0))
    {
        const int mx = (int)(ss.col_x[SsC_Name] + 120.0f * ss.u), my = (int)(ss.list[1] + ss.row_h * 0.5f);
        LbMouseSetPosition(mx, my);
        ss_menu_open(ss.rows[0].key, mx, my);
        TbBool on = false;
        SYNCLOG("World: social test: the menu of %s: middle item \"%s\" (%s)", ss.rows[0].name, ss_friend_label(&on), on ? "on" : "off");
    } else if ((t == at + 100) && ss.menu_open)
    {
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
