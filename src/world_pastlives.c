/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_pastlives.c
 *     Endless Keeper: Past Lives' panel and petals (2026-12-12), the keeper's machine.
 * @par Comment:
 *     Query marks creatures from level 30. The wings show that the Temple will offer Reincarnate or Sacrifice.
 *     The world's machine holds the creature and keeps the offer in the game state
 *     (world_misdeeds.c, game.world_pl_*); this draws it for the keeper whose creature waits and sends its clicks as
 *     Misdeeds picks of 100 and more. On its 4th and last life the panel warns and offers Cancel and Sacrifice.
 *     The petals: "Each Past life, the creature receives an elongated petal on his health sprite" - the user's drawings
 *     (fxdata/ui_icons/Petals/<colour>_pl<n>_<k>.png: 8 colours, 4 past lives, 8 health stages, 23x23) made palette
 *     sprites when first needed, drawn in the health flower's place (engine_render.c) for any keeper's or hero's
 *     creature that has past lives (the world's machine lists them in game.world_pl_petal_*).
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_text.h"
#include "world_pastlives.h"

#include <math.h>
#include <string.h>
#include <stdio.h>

#include "bflib_basics.h"
#include "bflib_mouse.h"
#include "bflib_datetm.h"
#include "bflib_sprite.h"
#include "bflib_video.h"
#include "bflib_vidraw.h"
#include "kfx/renderer/RendererManager.h"
#include "kjm_input.h"
#include "game_legacy.h"
#include "player_data.h"
#include "dungeon_data.h"
#include "thing_data.h"
#include "thing_list.h"
#include "creature_control.h"
#include "thing_creature.h"
#include "config_creature.h"
#include "packets.h"
#include "net_state.h"
#include "vidmode.h"
#include "ui_paint.h"
#include "ui_molten.h"
#include "ui_safe_area.h"
#include "config_keeperfx.h"
#include "engine_redraw.h"
#include "world_stream.h"
#include "world_misdeeds.h"
#include "world_keeper_panel.h"
#include "world_pngsprite.h"
#include "keeperfx.hpp"
#include "gui_frontmenu.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PL_LIVES_MAX 4
#define PL_REROLLS 3

/* the panel's buttons, their places on the screen this frame (x, y, w, h; w 0: none) */
enum PlBtn { PlB_Panel = 0, PlB_Cand0, PlB_Cand1, PlB_Cand2, PlB_Reroll, PlB_Spell, PlB_Vice, PlB_Row0, PlB_Row1, PlB_Row2,
    PlB_Row3, PlB_Reincarnate, PlB_Sacrifice, PlB_Cancel, PlB_Count };
static int pl_rect[PlB_Count][4];
static int pl_open;                 /* the dropdown open: 0 none, 1 Creature Spell, 2 Vice */
static ThingIndex pl_for;           /* the creature the panel was last drawn for */
static ThingIndex pl_answered;      /* the creature this machine answered for (the panel stays away until the offer ends) */
static struct UmHost pl_host;

static struct TbSprite pl_petal[8][PL_LIVES_MAX][8];
static unsigned char pl_petal_tried[8][PL_LIVES_MAX][8];

/******************************************************************************/
/* 32 frames, 100 ms each at normal speed. Follow the simulation through pause and fast forward. */
void world_pastlives_wings(int x, int bottom, int height)
{
    static struct TbSprite wings[32], glow[32];
    static TbBool tried;
    if (!tried)
    {
        tried = true;
        if (!world_png_animation("ui_icons/HUD/angel_wings.png", 8, 4, wings, glow))
            WARNLOG("Past Lives: could not load ui_icons/HUD/angel_wings.png");
    }
    const int frame = (game.play_gameturn / 2) % 32;
    if ((height <= 0) || (wings[frame].Data == NULL))
        return;
    const int width = max(1, (height * 21 + 8) / 17);
    const unsigned short flags = RendererGetDrawFlags();
    RendererSetDrawFlags(Lb_SPRITE_TRANSPAR4);
    LbSpriteDrawScaled(x - width / 2, bottom - height, &glow[frame], width, height);
    RendererSetDrawFlags(0);
    LbSpriteDrawScaled(x - width / 2, bottom - height, &wings[frame], width, height);
    RendererSetDrawFlags(flags);
}

/* The petals */

const struct TbSprite *world_pastlives_flower(const struct Thing *thing, int colour)
{
    const int lives = world_misdeeds_petal_lives(thing);
    if (lives <= 0)
        return NULL;
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    if (creature_control_invalid(cctrl))
        return NULL;
    /* (choose_health_sprite's stages: the full flower at full health, one petal less a lost eighth) */
    const HitPoints health = thing->health, maxhealth = cctrl->max_health;
    int s;
    if ((maxhealth <= 0) || (health <= 0))
        s = 0;
    else if (health >= maxhealth)
        s = 7;
    else
        s = (int)(8 * (int64_t)health / maxhealth);
    s = max(0, min(s, 7));
    /* There are nine player slots but only eight petal sets. Neutral has
       no set between white and purple. It normally cycles through 0..3. */
    static const unsigned char petal_set[COLOURS_COUNT] = {0, 1, 2, 3, 4, 4, 5, 6, 7};
    colour = (colour >= 0 && colour < COLOURS_COUNT) ? petal_set[colour] : 4;
    const int n = min(lives, PL_LIVES_MAX) - 1;
    struct TbSprite *spr = &pl_petal[colour][n][s];
    if (!pl_petal_tried[colour][n][s])
    {
        static const char *const names[8] = {"red", "blue", "green", "yellow", "white", "purple", "black", "orange"};
        char rel[96];
        snprintf(rel, sizeof(rel), "ui_icons/Petals/%s_pl%d_%d.png", names[colour], n + 1, s + 1);
        pl_petal_tried[colour][n][s] = 1;
        if (!world_png_sprite(rel, spr))
            WARNLOG("Past Lives: %s not found in fxdata", rel);
    }
    return (spr->Data != NULL) ? spr : NULL;
}

/******************************************************************************/
/* The panel */

static TbBool pl_in(int b)
{
    const int *r = pl_rect[b];
    const int mx = GetMouseX(), my = GetMouseY();
    return (r[2] > 0) && (mx >= r[0]) && (mx < r[0] + r[2]) && (my >= r[1]) && (my < r[1] + r[3]);
}

void world_pastlives_hide(void)
{
    memset(pl_rect, 0, sizeof(pl_rect));
}

TbBool world_pastlives_mouse_over(void)
{
    if (pl_in(PlB_Panel))
        return true;
    for (int k = 0; (k < 4) && (pl_open != 0); k++)
        if (pl_in(PlB_Row0 + k))
            return true;
    return false;
}

static long pl_price(int rerolls)
{
    return min(100000L + 100000L * rerolls, 300000L);
}

static void pl_gold(long v, char *out, size_t size)
{
    if (v >= 1000)
        snprintf(out, size, "%ld,%03ld", v / 1000, v % 1000);
    else
        snprintf(out, size, "%ld", v);
}

/** The offer this machine's keeper has to answer (NULL: none). */
static struct Thing *pl_offer(PlayerNumber me)
{
    if (!world_mode_active() || netstate_dedicated() || (me < 0) || (me >= PLAYERS_MAX))
        return NULL;
    if ((game.world_pl_thing[me] == 0) || (game.world_pl_answer[me] != 0))
        return NULL;
    struct Thing *thing = thing_get(game.world_pl_thing[me]);
    if (!thing_exists(thing) || (thing->class_id != TCls_Creature) || (thing->owner != me))
        return NULL;
    if (pl_answered == thing->index)
        return NULL;
    return thing;
}

static void pl_send(ThingIndex idx, int choice)
{
    set_players_packet_action(get_my_player(), PckA_WorldMisdeedPick, idx, (unsigned long)choice, 0, 0);
}

/** The scale: as the World Boss's report (the view's safe area, no larger than the screen's height / 720 a unit on a
 *  computer). */
static float pl_scale(float w, float h, int *vx0, int *vy0, int *vw, int *vh)
{
    *vx0 = max((int)ui_safe_left, engine_window_reserved_left());
    *vy0 = ui_safe_top;
    *vw = max(64, ui_safe_right_edge() - *vx0);
    *vh = max(64, ui_safe_bottom_edge() - *vy0);
    float u = min((float)*vw * 0.94f / w, (float)*vh * 0.94f / h);
#ifndef __ANDROID__
    u = min(u, (float)MyScreenHeight / 720.0f * (float)ui_scale_percent / 100.0f);
#endif
    return max(0.4f, u);
}

static void pl_set(int b, int x, int y, float u, float rx, float ry, float rw, float rh)
{
    pl_rect[b][0] = x + (int)(rx * u);
    pl_rect[b][1] = y + (int)(ry * u);
    pl_rect[b][2] = (int)(rw * u);
    pl_rect[b][3] = (int)(rh * u);
}

/** Lines no wider than w, each centred in it (the first line's top at y). */
static void pl_wrap_centred(struct UiCanvas *c, int font, float px, float x, float y, float w, float lh, UiColour col,
    TbBool shadow, const char *text)
{
    char buf[480];
    int lines = 0;
    const char *p = text;
    while ((*p != '\0') && (lines < 8))
    {
        const int best = ui_text_line_bytes(font, px, w, p, buf, sizeof(buf));
        if (best <= 0)
            break;
        const float tw = ui_text_width(font, px, 0.0f, buf);
        ui_text(c, font, px, x + (w - tw) * 0.5f, y + (float)lines * lh + lh * 0.74f, col, 0.0f, shadow, buf);
        lines++;
        p += best;
        while (*p == ' ')
            p++;
    }
}

/** A dropdown's button: its choice (or "Choose...") with a small arrow. */
static void pl_dropdown(struct UiCanvas *c, const struct UmStyle *st, float x0, float y0, float x1, float y1, int state,
    float u, const char *text)
{
    um_button(c, st, x0, y0, x1, y1, UmB_Normal, state, 15.0f * u, "");
    ui_text_box(c, UiF_Body, 15.0f * u, x0 + 14.0f * u, y0, x1 - x0 - 44.0f * u, y1 - y0, 0, (state == UmS_Off) ? UM_DIM : UM_LIGHT,
        0.0f, !st->flat, text);
    const float ax = x1 - 22.0f * u, ay = (y0 + y1) * 0.5f;
    const float xy[6] = {ax - 6.0f * u, ay - 3.0f * u, ax + 6.0f * u, ay - 3.0f * u, ax, ay + 4.0f * u};
    const int counts[1] = {3};
    ui_fill_path(c, xy, counts, 1, (state == UmS_Off) ? UM_DIM : UM_GOLD);
}

/** KFX_WORLD_PLPETALS=T (screenshots, 2026-12-12): from turn T, 200 turns, every creature with past lives shows its flower
 *  (its petals) and at T the view goes to the first; with the rule test "pastlives" on the world's machine. */
static void pl_petals_test(void)
{
    static long at = -2;
    if (at == -2)
    {
        const char *v = getenv("KFX_WORLD_PLPETALS");
        at = (v != NULL) ? atol(v) : -1;
    }
    const long t = (long)game.play_gameturn;
    if ((at < 0) || (t < at) || (t >= at + 200))
        return;
    for (int i = 0; i < 128; i++)
    {
        if ((game.world_pl_petal_thing[i] == 0) || (game.world_pl_petal_lives[i] == 0))
            continue;
        struct Thing *c = thing_get(game.world_pl_petal_thing[i]);
        if (!thing_exists(c) || !thing_is_creature(c))
            continue;
        struct CreatureControl *cc = creature_control_get_from_thing(c);
        if (!creature_control_invalid(cc))
            cc->force_health_flower_displayed = true;
        if (t == at)
        {
            world_local_camera_to(c->mappos.x.val, c->mappos.y.val);
            SYNCLOG("Past Lives test: the view on index %d (%d past lives)", (int)c->index, (int)game.world_pl_petal_lives[i]);
            at = t; /* (the first only) */
            break;
        }
    }
}

void world_pastlives_draw(void)
{
    world_pastlives_hide();
    pl_petals_test();
    const PlayerNumber me = my_player_number;
    struct Thing *thing = pl_offer(me);
    if (thing == NULL)
    {
        pl_open = 0;
        if ((me >= 0) && (me < PLAYERS_MAX) && (game.world_pl_thing[me] != pl_answered))
            pl_answered = 0; /* (the offer has ended: the next one shows) */
        return;
    }
    {
        /* KFX_WORLD_PLOPEN=T[,n] (screenshots, 2026-12-12): at turn T dropdown n (1 Creature Spell, 2 Vice) opens */
        static long open_at = -2;
        static int open_which = 1;
        if (open_at == -2)
        {
            const char *v = getenv("KFX_WORLD_PLOPEN");
            open_at = (v != NULL) ? atol(v) : -1;
            if ((v != NULL) && (strchr(v, ',') != NULL))
                open_which = atoi(strchr(v, ',') + 1);
        }
        if ((open_at >= 0) && ((long)game.play_gameturn == open_at))
        {
            pl_open = open_which;
            SYNCLOG("Past Lives test: dropdown %d opens", open_which);
        }
    }
    if (pl_for != thing->index)
    {
        pl_for = thing->index;
        pl_open = 0;
        SYNCLOG("Past Lives: this keeper's panel opens for %s (index %d)", thing_model_name(thing), (int)thing->index);
    }
    const TbBool last = (game.world_pl_lives[me] >= PL_LIVES_MAX);
    const float PW = 600.0f, PH = last ? 270.0f : 500.0f;
    int vx0, vy0, vw, vh;
    float u = pl_scale(PW, PH, &vx0, &vy0, &vw, &vh);
    {
        /* (above the level's message box while it shows: Reincarnate and Sacrifice never under it) */
        const MenuNumber mn = menu_id_to_number(GMnu_TEXT_INFO);
        const struct GuiMenu *bm = (mn >= 0) ? get_active_menu(mn) : NULL;
        if ((bm != NULL) && bm->is_turned_on && (bm->pos_y > vy0 + 160) && (bm->pos_y - 6 - vy0 < vh))
        {
            vh = bm->pos_y - 6 - vy0;
            u = max(0.4f, min(u, (float)vh * 0.98f / PH));
        }
    }
    const TbBool flat = um_host_flat();
    const struct UmStyle stv = {u, flat};
    const struct UmStyle *st = &stv;
    const int m = flat ? 0 : (int)ceilf(um_window_margin(st));
    const int pw = (int)(PW * u + 0.5f), ph = (int)(PH * u + 0.5f);
    const int x = vx0 + (vw - pw) / 2, y = vy0 + (vh - ph) / 2;
    pl_rect[PlB_Panel][0] = x; pl_rect[PlB_Panel][1] = y; pl_rect[PlB_Panel][2] = pw; pl_rect[PlB_Panel][3] = ph;
    /* what it shows */
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    const char *given = world_misdeeds_shown_name(thing);
    const char *kind = world_misdeeds_kind_name(thing->model);
    char sub[320], labelled[192];
    const TbBool named = given && given[0];
    /* English uses an article before the species. Other languages supply
       the complete inflected caption through the format. */
    if (install_info.lang_id == Lang_English)
    {
        const TbBool vowel = strchr("AEIOUaeiou", kind[0]) != NULL;
        snprintf(labelled, sizeof(labelled), "%s %s", named ? (vowel ? "an" : "a") : (vowel ? "An" : "A"), kind);
        kind = labelled;
    }
    const int level = creature_control_invalid(cctrl) ? 0 : (int)cctrl->exp_level + 1;
    const int lives = (int)game.world_pl_lives[me];
    if (named)
        snprintf(sub, sizeof(sub), world_text("%s, %s of level %d. Past lives: %d of %d."), given, kind, level, lives, PL_LIVES_MAX);
    else
        snprintf(sub, sizeof(sub), world_text("%s of level %d. Past lives: %d of %d."), kind, level, lives, PL_LIVES_MAX);
    const int rerolls = game.world_pl_rerolls[me];
    const long price = pl_price(rerolls);
    const struct Dungeon *dungeon = get_players_num_dungeon(me);
    const TbBool can_pay = !dungeon_invalid(dungeon) && (dungeon->total_money_owned >= price);
    const TbBool can_reroll = !last && (rerolls < PL_REROLLS) && can_pay;
    const int sp = game.world_pl_spell[me], vc = game.world_pl_vice[me], pick = game.world_pl_pick[me];
    const TbBool ready = !last && (pick != 0) && (sp != 0) && (vc != 0);
    char spell_text[160], vice_text[160];
    if (sp == 255)
        snprintf(spell_text, sizeof(spell_text), "%s", world_text("None to take"));
    else if ((sp >= 1) && (sp <= 4) && (game.world_pl_spells[me][sp - 1] != 0))
        snprintf(spell_text, sizeof(spell_text), "%s", world_misdeeds_ability_name(game.world_pl_spells[me][sp - 1]));
    else
        snprintf(spell_text, sizeof(spell_text), "%s", world_text("Choose..."));
    if (vc == 255)
        snprintf(vice_text, sizeof(vice_text), "%s", world_text("No vices"));
    else if ((vc >= 1) && (vc <= 4) && (game.world_pl_vices[me][vc - 1] != 0))
        snprintf(vice_text, sizeof(vice_text), "%s", world_text(world_misdeeds_vice_name(game.world_pl_vices[me][vc - 1])));
    else
        snprintf(vice_text, sizeof(vice_text), "%s", world_text("Choose..."));
    if ((pl_open == 1) && (sp == 255))
        pl_open = 0;
    if ((pl_open == 2) && (vc == 255))
        pl_open = 0;
    /* the buttons' places (design units) */
    const float cx0 = 24.0f, cy0 = 118.0f, cw = 118.0f, chh = 136.0f, cgap = 12.0f;
    const float ddy = 318.0f, ddh = 40.0f, ddw = 264.0f, rowh = 36.0f;
    const float by = last ? 206.0f : 434.0f, bh = 44.0f;
    if (!last)
    {
        for (int k = 0; k < 3; k++)
            if (game.world_pl_cand[me][k] != 0)
                pl_set(PlB_Cand0 + k, x, y, u, cx0 + (cw + cgap) * (float)k, cy0, cw, chh);
        pl_set(PlB_Reroll, x, y, u, 432.0f, 140.0f, 144.0f, 44.0f);
        pl_set(PlB_Spell, x, y, u, 24.0f, ddy, ddw, ddh);
        pl_set(PlB_Vice, x, y, u, 312.0f, ddy, ddw, ddh);
        pl_set(PlB_Reincarnate, x, y, u, 140.0f, by, 150.0f, bh);
        pl_set(PlB_Sacrifice, x, y, u, 310.0f, by, 150.0f, bh);
        if (pl_open != 0)
        {
            const float lx = (pl_open == 1) ? 24.0f : 312.0f;
            for (int k = 0; k < 4; k++)
            {
                const TbBool have = (pl_open == 1) ? (game.world_pl_spells[me][k] != 0) : (game.world_pl_vices[me][k] != 0);
                if (have)
                    pl_set(PlB_Row0 + k, x, y, u, lx, ddy + ddh + 2.0f + rowh * (float)k, ddw, rowh);
            }
        }
    } else
    {
        pl_set(PlB_Cancel, x, y, u, 140.0f, by, 150.0f, bh);
        pl_set(PlB_Sacrifice, x, y, u, 310.0f, by, 150.0f, bh);
    }
    int hot = -1;
    for (int b = PlB_Count - 1; (b > PlB_Panel) && (hot < 0); b--)
        if (pl_in(b))
            hot = b;
    if ((pl_open != 0) && (hot > PlB_Panel) && ((hot < PlB_Row0) || (hot > PlB_Row3)) && (hot != PlB_Spell) && (hot != PlB_Vice))
    {
        /* (an open list lies over what is under it) */
        const int *r0 = pl_rect[PlB_Row0];
        if ((r0[2] > 0) && (GetMouseY() >= r0[1]) && (GetMouseX() >= r0[0]) && (GetMouseX() < r0[0] + r0[2]))
            hot = -1;
    }
    char key[768];
    snprintf(key, sizeof(key), "pl %.4f %d %d|%d %s|%d %d %d %d|%d %d %d %d|%d %d %d %d|%d %d %d|%d %d %d %ld %d|%d %d", (double)u,
        pw, ph, (int)thing->index, sub, (int)game.world_pl_cand[me][0], (int)game.world_pl_cand[me][1],
        (int)game.world_pl_cand[me][2], pick, (int)game.world_pl_spells[me][0], (int)game.world_pl_spells[me][1],
        (int)game.world_pl_spells[me][2], (int)game.world_pl_spells[me][3], (int)game.world_pl_vices[me][0],
        (int)game.world_pl_vices[me][1], (int)game.world_pl_vices[me][2], (int)game.world_pl_vices[me][3], sp, vc, pl_open,
        rerolls, (int)can_reroll, (int)last, price, hot, (int)flat, (int)ready);
    pl_host.name = "past_lives";
    pl_host.slot = UmSl_BossWindow;
    #define RX(v) ((float)m + (v) * u)
    #define RS(v) ((v) * u)
    if (um_host_begin(&pl_host, pw + 2 * m, ph + 2 * m, key))
    {
        const unsigned long t0 = (unsigned long)LbTimerClock();
        struct UiCanvas *c = &pl_host.canvas;
        ui_canvas_clear(c);
        um_window(c, st, (float)m, (float)m, (float)(m + pw), (float)(m + ph));
        ui_text_box(c, UiF_Head, ui_text_fit(UiF_Head, RS(28.0f), 0.0f, RS(PW - 40.0f), world_text("Reincarnate or Sacrifice")), RX(20.0f), RX(18.0f), RS(PW - 40.0f), RS(36.0f), 1, UM_GOLD_HI, 0.0f, !flat,
            world_text("Reincarnate or Sacrifice"));
        ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, RS(15.0f), 0.0f, RS(PW - 40.0f), sub), RX(20.0f), RX(58.0f), RS(PW - 40.0f), RS(20.0f), 1, UM_SOFT, 0.0f, !flat, sub);
        um_rule(c, st, RX(24.0f), RX(88.0f), RX(PW - 24.0f));
        if (last)
        {
            pl_wrap_centred(c, UiF_Body, RS(16.0f), RX(36.0f), RX(108.0f), RS(PW - 72.0f), RS(22.0f), UM_EMBER, !flat,
                world_text("This creature has lived all four of its lives: it cannot be reincarnated again. Sacrifice it to the "
                "Temple, or Cancel and the Temple throws it back out."));
            um_button(c, st, RX(140.0f), RX(by), RX(290.0f), RX(by + bh), UmB_Normal, (hot == PlB_Cancel) ? UmS_Hot : UmS_Normal,
                RS(17.0f), world_text("Cancel"));
            um_button(c, st, RX(310.0f), RX(by), RX(460.0f), RX(by + bh), UmB_Danger, (hot == PlB_Sacrifice) ? UmS_Hot : UmS_Normal,
                RS(17.0f), world_text("Sacrifice"));
        } else
        {
            um_heading(c, st, RX(24.0f), RX(96.0f), RS(18.0f), RS(15.0f), world_text("Reborn as"));
            for (int k = 0; k < 3; k++)
            {
                const float qx = cx0 + (cw + cgap) * (float)k;
                const ThingModel model = (ThingModel)game.world_pl_cand[me][k];
                const float wx0 = qx + (cw - 96.0f) * 0.5f, wy0 = cy0;
                const float rad = flat ? 0.0f : RS(12.0f);
                um_well(c, st, RX(wx0), RX(wy0), RX(wx0 + 96.0f), RX(wy0 + 96.0f), rad);
                if (model != 0)
                {
                    int fw = 0, fh = 0;
                    const unsigned char *face = world_keeper_panel_face(model, &fw, &fh);
                    if (face != NULL)
                        ui_image(c, (int)RX(wx0 + 8.0f), (int)RX(wy0 + 8.0f), (int)RS(80.0f), (int)RS(80.0f), face, fw, fh, 0.0f);
                    const TbBool chosen = (pick == k + 1);
                    um_frame(c, st, RX(wx0), RX(wy0), RX(wx0 + 96.0f), RX(wy0 + 96.0f), rad, chosen || (hot == PlB_Cand0 + k));
                    const char *kn = world_misdeeds_kind_name(model);
                    ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, RS(15.0f), 0.0f, RS(cw), kn), RX(qx), RX(wy0 + 102.0f), RS(cw),
                        RS(22.0f), 1, chosen ? UM_GOLD_HI : UM_SOFT, 0.0f, !flat, kn);
                } else
                {
                    ui_text_box(c, UiF_Head, RS(34.0f), RX(wx0), RX(wy0), RS(96.0f), RS(96.0f), 1, UM_DIM, 0.0f, !flat, "?");
                    um_frame(c, st, RX(wx0), RX(wy0), RX(wx0 + 96.0f), RX(wy0 + 96.0f), rad, false);
                }
            }
            /* Reroll, its price, the rerolls left */
            {
                char price_text[48], left_text[128];
                pl_gold(price, price_text, sizeof(price_text));
                um_button(c, st, RX(432.0f), RX(140.0f), RX(576.0f), RX(184.0f), UmB_Primary,
                    !can_reroll ? UmS_Off : (hot == PlB_Reroll) ? UmS_Hot : UmS_Normal, RS(17.0f), world_text("Reroll"));
                char line[64];
                if (rerolls >= PL_REROLLS)
                    snprintf(line, sizeof(line), "%s", world_text("No rerolls left"));
                else
                    snprintf(line, sizeof(line), world_text("%s gold"), price_text);
                ui_text_box(c, UiF_Head, ui_text_fit(UiF_Head, RS(16.0f), 0.0f, RS(144.0f), line), RX(432.0f), RX(190.0f), RS(144.0f), RS(22.0f), 1,
                    (rerolls < PL_REROLLS) && !can_pay ? UM_EMBER : UM_GOLD, 0.0f, !flat, line);
                snprintf(left_text, sizeof(left_text), world_text("%d of %d rerolls left"), PL_REROLLS - min(rerolls, PL_REROLLS), PL_REROLLS);
                ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, RS(13.0f), 0.0f, RS(144.0f), left_text), RX(432.0f), RX(214.0f), RS(144.0f), RS(18.0f), 1, UM_DIM, 0.0f, !flat, left_text);
            }
            um_heading(c, st, RX(24.0f), RX(270.0f), RS(18.0f), RS(15.0f), world_text("Takes along"));
            ui_text_box(c, UiF_Body, RS(14.0f), RX(24.0f), RX(294.0f), RS(ddw), RS(20.0f), 0, UM_SOFT, 0.0f, !flat, world_text("Creature Spell"));
            ui_text_box(c, UiF_Body, RS(14.0f), RX(312.0f), RX(294.0f), RS(ddw), RS(20.0f), 0, UM_SOFT, 0.0f, !flat, world_text("Vice"));
            pl_dropdown(c, st, RX(24.0f), RX(ddy), RX(24.0f + ddw), RX(ddy + ddh),
                (sp == 255) ? UmS_Off : ((hot == PlB_Spell) || (pl_open == 1)) ? UmS_Hot : UmS_Normal, u, spell_text);
            pl_dropdown(c, st, RX(312.0f), RX(ddy), RX(312.0f + ddw), RX(ddy + ddh),
                (vc == 255) ? UmS_Off : ((hot == PlB_Vice) || (pl_open == 2)) ? UmS_Hot : UmS_Normal, u, vice_text);
            um_button(c, st, RX(140.0f), RX(by), RX(290.0f), RX(by + bh), UmB_Primary,
                !ready ? UmS_Off : (hot == PlB_Reincarnate) ? UmS_Hot : UmS_Normal, RS(17.0f), world_text("Reincarnate"));
            um_button(c, st, RX(310.0f), RX(by), RX(460.0f), RX(by + bh), UmB_Danger, (hot == PlB_Sacrifice) ? UmS_Hot : UmS_Normal,
                RS(17.0f), world_text("Sacrifice"));
            if (!ready)
                ui_text_box(c, UiF_Body, RS(13.0f), RX(24.0f), RX(by - 26.0f), RS(PW - 48.0f), RS(18.0f), 1, UM_DIM, 0.0f, !flat,
                    world_text("Pick what it is reborn as, its Creature Spell and its Vice to Reincarnate."));
            /* the open list, over the rest */
            if (pl_open != 0)
            {
                const float lx = (pl_open == 1) ? 24.0f : 312.0f;
                int n = 0;
                for (int k = 0; k < 4; k++)
                    if (pl_rect[PlB_Row0 + k][2] > 0)
                        n = k + 1;
                const float ly0 = ddy + ddh + 2.0f, ly1 = ly0 + rowh * (float)n;
                ui_fill_rrect(c, RX(lx), RX(ly0), RX(lx + ddw), RX(ly1), flat ? 0.0f : RS(8.0f), UIC(24, 16, 12, 250),
                    UIC(24, 16, 12, 250), false);
                for (int k = 0; k < n; k++)
                {
                    const float ry0 = ly0 + rowh * (float)k;
                    const TbBool row_hot = (hot == PlB_Row0 + k);
                    const TbBool row_on = (pl_open == 1) ? (sp == k + 1) : (vc == k + 1);
                    if (row_hot)
                        ui_fill_rrect(c, RX(lx + 3.0f), RX(ry0 + 2.0f), RX(lx + ddw - 3.0f), RX(ry0 + rowh - 2.0f),
                            flat ? 0.0f : RS(6.0f), UIC(96, 60, 30, 230), UIC(96, 60, 30, 230), false);
                    const char *t = (pl_open == 1) ? world_misdeeds_ability_name(game.world_pl_spells[me][k]) :
                        world_text(world_misdeeds_vice_name(game.world_pl_vices[me][k]));
                    ui_text_box(c, UiF_Body, RS(15.0f), RX(lx + 14.0f), RX(ry0), RS(ddw - 28.0f), RS(rowh), 0,
                        row_on ? UM_GOLD_HI : UM_LIGHT, 0.0f, !flat, t);
                }
                ui_stroke_rrect(c, RX(lx), RX(ly0), RX(lx + ddw), RX(ly1), flat ? 0.0f : RS(8.0f), RS(1.5f), UM_GOLD);
            }
        }
        um_host_painted(&pl_host, t0);
    }
    #undef RX
    #undef RS
    um_host_show(&pl_host, x - m, y - m);
}

TbBool world_pastlives_inputs(void)
{
    if ((pl_rect[PlB_Panel][2] == 0) || !left_button_released)
        return false;
    const PlayerNumber me = my_player_number;
    struct Thing *thing = pl_offer(me);
    if (thing == NULL)
        return false;
    /* the open list first (it lies over the rest) */
    int hit = -1;
    for (int k = 0; (k < 4) && (pl_open != 0); k++)
        if (pl_in(PlB_Row0 + k))
            hit = PlB_Row0 + k;
    for (int b = PlB_Count - 1; (b > PlB_Panel) && (hit < 0); b--)
        if ((b < PlB_Row0) || (b > PlB_Row3))
            if (pl_in(b))
                hit = b;
    if ((hit < 0) && !pl_in(PlB_Panel))
    {
        if (pl_open != 0)
        {
            pl_open = 0;
            left_button_released = 0;
            left_button_clicked = 0;
            return true;
        }
        return false;
    }
    left_button_released = 0;
    left_button_clicked = 0;
    const TbBool last = (game.world_pl_lives[me] >= PL_LIVES_MAX);
    const int was_open = pl_open;
    pl_open = 0;
    if ((hit >= PlB_Row0) && (hit <= PlB_Row3))
    {
        pl_send(thing->index, ((was_open == 1) ? 120 : 130) + (hit - PlB_Row0));
        return true;
    }
    switch (hit)
    {
    case PlB_Cand0: case PlB_Cand1: case PlB_Cand2:
        pl_send(thing->index, 110 + (hit - PlB_Cand0));
        break;
    case PlB_Reroll:
        if (!last && (game.world_pl_rerolls[me] < PL_REROLLS))
            pl_send(thing->index, 100);
        break;
    case PlB_Spell:
        if (game.world_pl_spell[me] != 255)
            pl_open = (was_open == 1) ? 0 : 1;
        break;
    case PlB_Vice:
        if (game.world_pl_vice[me] != 255)
            pl_open = (was_open == 2) ? 0 : 2;
        break;
    case PlB_Reincarnate:
        if (!last && (game.world_pl_pick[me] != 0) && (game.world_pl_spell[me] != 0) && (game.world_pl_vice[me] != 0))
        {
            pl_send(thing->index, 140);
            pl_answered = thing->index;
            SYNCLOG("Past Lives: this keeper answers Reincarnate");
        }
        break;
    case PlB_Sacrifice:
        pl_send(thing->index, 141);
        pl_answered = thing->index;
        SYNCLOG("Past Lives: this keeper answers Sacrifice");
        break;
    case PlB_Cancel:
        if (last)
        {
            pl_send(thing->index, 142);
            pl_answered = thing->index;
            SYNCLOG("Past Lives: this keeper answers Cancel");
        }
        break;
    default:
        break;
    }
    return true;
}

#ifdef __cplusplus
}
#endif
