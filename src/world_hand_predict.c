/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_hand_predict.c
 *     A joined game: the Hand picks up and drops creatures at once on the player's own screen.
 * @par Purpose:
 *     See world_hand_predict.h.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_hand_predict.h"

#include <stdlib.h>
#include <string.h>

#include "bflib_datetm.h"
#include "bflib_video.h"
#include "creature_graphics.h"
#include "dungeon_data.h"
#include "engine_arrays.h"
#include "game_legacy.h"
#include "local_camera.h"
#include "map_data.h"
#include "net_state.h"
#include "packets.h"
#include "player_data.h"
#include "power_hand.h"
#include "scrcapt.h"
#include "observer.h"
#include <math.h>
#include "thing_creature.h"
#include "thing_data.h"
#include "thing_list.h"
#include "thing_objects.h"
#include "thing_physics.h"
#include "world_seek.h"
#include "world_hand.h"
#include "keeperfx.hpp"
#include "creature_control.h"
#include "engine_lenses.h"
#include "player_instances.h"
#include "config_powerhands.h"
#include "room_data.h"
#include "slab_data.h"
#include "map_utils.h"
#include "kjm_input.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif
/******************************************************************************/
#define HP_TIMEOUT_MS 1500 /* no word from the server by then: the pick or drop was refused, draw the real state */
#define HP_TIMEOUT_MIN_MS 400

struct HpEntry {
    ThingIndex idx;
    GameTurn created;     /* the thing's creation turn (an index reused meanwhile is not this thing) */
    GameTurn sequence;    /* the input number, compared only to the applied acknowledgement */
    TbClockMSec at;       /* when the input went out */
    struct Coord3d pos;   /* a drop: where */
    TbBool confirmed;     /* a pick: the server has it in the Hand (still drawn here until its Hand looks the same) */
    TbClockMSec confirmed_at;
    TbBool ghost_logged;  /* a drop: logged once per predicted drop instead of every frame when 2+ drops overlap */
};

static struct HpEntry hp_pick[WORLD_HAND_PREDICT_MAX];
static int hp_npick;
static struct HpEntry hp_drop[WORLD_HAND_PREDICT_MAX];
static int hp_ndrop;
static TbClockMSec hp_last_at;
static long hp_confirm_ms; /* the server's confirmations lately (ms, smoothed; 0: none yet) */

/** How long to wait for the server's word: three times its usual answer (a refused drop was drawn for 1.5 s, then
 *  jumped back into the Hand, 2026-12-06), 0.4 s at least, 1.5 s at most. */
static long hp_timeout_ms(void)
{
    if (hp_confirm_ms <= 0)
        return HP_TIMEOUT_MS;
    return min(max(3 * hp_confirm_ms, (long)HP_TIMEOUT_MIN_MS), (long)HP_TIMEOUT_MS);
}

static void hp_note_confirm(long age)
{
    hp_confirm_ms = (hp_confirm_ms <= 0) ? age : (3 * hp_confirm_ms + age) / 4;
}

void world_hand_predict_reset(void)
{
    hp_npick = 0;
    hp_ndrop = 0;
}

static TbBool hp_active(void)
{
    return netstate_is_client() && (my_player_number < PLAYERS_COUNT); /* mp: D23 */
}

static int hp_find(const struct HpEntry *list, int n, const struct Thing *thing);

static void hp_remove(struct HpEntry *list, int *n, int i)
{
    memmove(&list[i], &list[i + 1], (size_t)(*n - i - 1) * sizeof(list[0]));
    (*n)--;
}

/** Ends what the server has confirmed (or never will). */
static void hp_update(void)
{
    if (!hp_active())
    {
        world_hand_predict_reset();
        return;
    }
    const TbClockMSec now = LbTimerClock();
    for (int i = hp_npick - 1; i >= 0; i--)
    {
        struct Thing *thing = thing_get(hp_pick[i].idx);
        const TbBool same = thing_exists(thing) && (thing->creation_turn == hp_pick[i].created);
        const long age = (long)(now - hp_pick[i].at);
        if (same && thing_is_in_power_hand_list(thing, my_player_number))
        {
            if (!hp_pick[i].confirmed)
            {
                SYNCLOG("Hand prediction: the server confirmed the pick-up of %s %d after %ld ms (shown at once here)",
                    thing_model_name(thing), (int)thing->index, age);
                hp_note_confirm(age);
                hp_pick[i].confirmed = true;
                hp_pick[i].confirmed_at = now;
            }
            /* drawn as predicted until the server's Hand has played its grab too and holds it (it is ~a round trip
               behind: handed over at once, its grab began again, 2026-12-06; and a turn's hover over a creature next
               to it showed the open Hand for a frame), or a drop of it was predicted, or 0.4 s after its word */
            const struct UserState *ustate = get_local_user_state();
            const TbBool holds = (ustate->instance_num != PI_Grab)
                && ((ustate->hand_animationId == HndA_Hold) || (ustate->hand_animationId == HndA_HoldGold));
            if (!holds && (hp_find(hp_drop, hp_ndrop, thing) < 0) && ((long)(now - hp_pick[i].confirmed_at) < 400))
                continue;
        }
        else if (!same)
            SYNCLOG("Hand prediction: the picked thing %d is gone", (int)hp_pick[i].idx);
        else if (hp_pick[i].confirmed)
            SYNCLOG("Hand prediction: %s %d left the Hand before the server's grab was over", thing_model_name(thing),
                (int)thing->index); /* (dropped or taken meanwhile) */
        else if (age > hp_timeout_ms() || (netstate_remote_play() && hp_pick[i].sequence &&
            netstate_input_ack() >= hp_pick[i].sequence && get_local_user_state()->instance_num != PI_Grab &&
            age >= HP_TIMEOUT_MIN_MS))
            SYNCLOG("Hand prediction: no pick-up of %s %d from the server in %ld ms: drawn where it is again",
                thing_model_name(thing), (int)thing->index, age);
        else
            continue;
        hp_remove(hp_pick, &hp_npick, i);
    }
    for (int i = hp_ndrop - 1; i >= 0; i--)
    {
        struct Thing *thing = thing_get(hp_drop[i].idx);
        const TbBool same = thing_exists(thing) && (thing->creation_turn == hp_drop[i].created);
        const long age = (long)(now - hp_drop[i].at);
        if (same && !thing_is_in_power_hand_list(thing, my_player_number))
        {
            SYNCLOG("Hand prediction: the server confirmed the drop of %s %d after %ld ms (shown at once here)",
                thing_model_name(thing), (int)thing->index, age);
            hp_note_confirm(age);
        }
        else if (!same)
            SYNCLOG("Hand prediction: the dropped thing %d is gone", (int)hp_drop[i].idx);
        else if (age > hp_timeout_ms() || (netstate_remote_play() && hp_drop[i].sequence &&
            netstate_input_ack() >= hp_drop[i].sequence && age >= HP_TIMEOUT_MIN_MS))
            SYNCLOG("Hand prediction: no drop of %s %d from the server in %ld ms: back in the Hand",
                thing_model_name(thing), (int)thing->index, age);
        else
            continue;
        hp_remove(hp_drop, &hp_ndrop, i);
    }
}

static int hp_find(const struct HpEntry *list, int n, const struct Thing *thing)
{
    for (int i = 0; i < n; i++)
    {
        if ((list[i].idx == thing->index) && (list[i].created == thing->creation_turn))
            return i;
    }
    return -1;
}

/** Picks the server hasn't confirmed yet (the confirmed ones are in the dungeon's Hand already). */
static int hp_unconfirmed_picks(void)
{
    int n = 0;
    for (int i = 0; i < hp_npick; i++)
        n += hp_pick[i].confirmed ? 0 : 1;
    return n;
}

/** A pick-up this machine sends: the server will do it if it can (the same checks as there, on this machine's state). */
static void hp_predict_pick(const struct Packet *pckt)
{
    struct Thing *thing = thing_get(pckt->actn_par1);
    if (!thing_exists(thing) || !(thing_is_creature(thing) || thing_is_object(thing)) || thing_is_picked_up(thing))
        return;
    if (thing_is_creature(thing) && (thing->owner != my_player_number))
        return;
    /* Key and lectern clicks consume inventory directly. Neither goes in the Hand. */
    if (world_seek_item(thing)) return;
    if (!can_thing_be_picked_up_by_player(thing, my_player_number) || (hp_find(hp_pick, hp_npick, thing) >= 0))
        return;
    const struct Dungeon *dungeon = get_dungeon(my_player_number);
    if (dungeon->num_things_in_hand + hp_unconfirmed_picks() - hp_ndrop
        >= world_hand_capacity(my_player_number, game.conf.rules[my_player_number].gameplay.max_things_in_hand))
        return;
    if (hp_npick >= WORLD_HAND_PREDICT_MAX)
        return;
    struct HpEntry *e = &hp_pick[hp_npick++];
    memset(e, 0, sizeof(*e));
    e->idx = thing->index;
    e->sequence = pckt->turn;
    e->created = thing->creation_turn;
    e->at = LbTimerClock();
    hp_last_at = e->at;
    SYNCLOG("Hand prediction: %s %d picked up here at once (the server confirms it later)", thing_model_name(thing),
        (int)thing->index);
}

/** A drop this machine sends (the right button let go over the map with something in the Hand). */
static void hp_predict_drop(const struct Packet *pckt)
{
    if (((pckt->control_flags & PCtr_RBtnRelease) == 0) || ((pckt->control_flags & PCtr_MapCoordsValid) == 0)
        || ((pckt->control_flags & (PCtr_Gui | PCtr_RBtnHeld)) != 0))
        return; /* (held again with the release: the server takes no release then) */
    if ((hp_unconfirmed_picks() > 0) || (hp_ndrop >= WORLD_HAND_PREDICT_MAX) || (get_local_view_type() != PVT_DungeonTop))
        return; /* (a pick still on its way: the server may drop either; draw what it does) */
    const struct UserState *ustate = get_local_user_state_prediction();
    if ((ustate->work_state != PSt_CtrlDungeon) || ustate->one_click_lock_cursor || ustate->ignore_next_PCtr_RBtnRelease)
        return;
    const struct Dungeon *dungeon = get_dungeon(my_player_number);
    if (hp_ndrop >= dungeon->num_things_in_hand)
        return;
    struct Thing *thing = thing_get(dungeon->things_in_hand[hp_ndrop]); /* the server drops the first; each drop shifts */
    if (!thing_exists(thing))
        return;
    const MapSubtlCoord stl_x = coord_subtile(pckt->pos_x), stl_y = coord_subtile(pckt->pos_y);
    if (!can_drop_thing_here(stl_x, stl_y, my_player_number, is_creature_droppable_on_path(thing)))
        return;
    struct Coord3d pos;
    pos.x.val = subtile_coord_center(stl_x);
    pos.y.val = subtile_coord_center(stl_y);
    pos.z.val = get_thing_height_at(thing, &pos);
    if (thing_in_wall_at(thing, &pos))
        return;
    struct HpEntry *e = &hp_drop[hp_ndrop++];
    memset(e, 0, sizeof(*e));
    e->idx = thing->index;
    e->sequence = pckt->turn;
    e->created = thing->creation_turn;
    e->at = LbTimerClock();
    e->pos = pos;
    hp_last_at = e->at;
    SYNCLOG("Hand prediction: %s %d dropped here at once at (%d,%d) (the server confirms it later)",
        thing_model_name(thing), (int)thing->index, (int)stl_x, (int)stl_y);
}

static TbBool hp_test_move(void)
{
    static int on = -1;
    if (on < 0)
        on = (getenv("KFX_HANDPREDICT_TEST_MOVE") != NULL) ? 1 : 0;
    return on != 0;
}

/* KFX_HANDPREDICT_TEST: what the Hand is drawn from while the creature is held (logged), and screenshots
   scrshots/hp_<what>_<turns>.png of the frame */
static void hp_test_look(const char *what, GameTurn since)
{
    const struct PlayerInfo *player = get_my_player();
    const struct UserState *ustate = get_user_state_prediction(get_my_user());
    const struct Thing *hand = thing_get(ustate->hand_thing_idx);
    const struct Thing *held = get_first_thing_in_power_hand(get_my_player());
    SYNCLOG("Hand prediction test: %s +%d: mouse (%ld,%ld)%s, hand thing %d (%s, anim %d frame %d), work state %d, flags 0x%x, instance %d, "
        "hand anim %d until %ld (turn %ld), hovering %d, held %d (rendering 0x%x, anim %d), %d in the hand, predicted picks %d drops %d",
        what, (int)since, (long)lbDisplay.MMouseX, (long)lbDisplay.MMouseY, gameplay_cursor_is_over_gui() ? " over the GUI" : "",
        (int)ustate->hand_thing_idx, thing_exists(hand) ? "exists" : "MISSING", thing_exists(hand) ? (int)hand->anim_sprite : -1,
        thing_exists(hand) ? (int)hand->current_frame : -1, (int)ustate->work_state, (unsigned)ustate->additional_flags,
        (int)ustate->instance_num, (int)ustate->hand_animationId, (long)ustate->hand_animation_until_turn, (long)get_gameturn(),
        (int)power_hand_is_hovering(get_my_user()), thing_exists(held) ? (int)held->index : 0,
        thing_exists(held) ? (unsigned)held->rendering_flags : 0u, thing_exists(held) ? (int)held->anim_sprite : -1,
        (int)get_dungeon(player->id_number)->num_things_in_hand, hp_npick, hp_ndrop);
    char fname[64];
    snprintf(fname, sizeof(fname), "scrshots/hp_%s_%d.png", what, (int)since);
    take_screenshot(fname);
}

/* Test switch KFX_HANDPREDICT_TEST=<turn>: from that game turn this player picks up its first creature, holds it 40
   turns once the server has it in the Hand, and drops it back where it stood (the real packets, as the mouse would). */
static void hp_test(struct Packet *pckt)
{
    static int start = -2, phase = 0;
    static ThingIndex tidx = 0;
    static MapCoord tx, ty;
    static GameTurn mark, sent, looked = 0;
    if ((start >= 0) && (phase >= 1) && (get_gameturn() != looked))
    {
        /* each turn once: the picture while it is on its way, held, and after the drop */
        looked = get_gameturn();
        if ((phase == 1) && ((looked - sent == 1) || (looked - sent == 2)))
            hp_test_look("picking", looked - sent);
        if ((phase == 2) && (((looked - mark) % (hp_test_move() ? 4 : 8)) == 2))
            hp_test_look("held", looked - mark);
        if ((phase == 4) && ((looked - sent == 1) || (looked - sent == 2) || (looked - sent == 12)))
            hp_test_look("dropped", looked - sent);
    }
    if (start == -2)
    {
        const char *v = getenv("KFX_HANDPREDICT_TEST");
        start = (v != NULL) ? atoi(v) : -1;
    }
    if ((start < 0) || (get_gameturn() < (GameTurn)start))
        return;
    if (get_gameturn() < (GameTurn)start + 200)
    {
        /* the mouse mid-screen, so the Hand is drawn there (for KFX_WORLD_SHOTS) */
        lbDisplay.MMouseX = lbDisplay.MouseX = (long)lbDisplay.PhysicalScreenWidth / 2;
        lbDisplay.MMouseY = lbDisplay.MouseY = (long)lbDisplay.PhysicalScreenHeight / 2;
    }
    if ((phase >= 4) || (pckt->action != PckA_None))
        return;
    const struct Dungeon *dungeon = get_dungeon(my_player_number);
    switch (phase)
    {
    case 0:
    {
        struct Thing *thing = thing_get(dungeon->digger_list_start);
        if (!thing_is_creature(thing) || !can_thing_be_picked_up_by_player(thing, my_player_number))
            return;
        tidx = thing->index;
        tx = thing->mappos.x.val;
        ty = thing->mappos.y.val;
        set_packet_action(pckt, PckA_UsePwrHandPick, tidx, 0, 0, 0);
        pckt->control_flags |= PCtr_MapCoordsValid;
        pckt->pos_x = tx;
        pckt->pos_y = ty;
        SYNCLOG("Hand prediction test: picking up creature %d", (int)tidx);
        sent = get_gameturn();
        phase = 1;
        break;
    }
    case 1:
        if (thing_is_in_power_hand_list(thing_get(tidx), my_player_number))
        {
            mark = get_gameturn();
            phase = 2;
        }
        break;
    case 2:
        if (hp_test_move() && (get_gameturn() < mark + 120))
        {
            /* KFX_HANDPREDICT_TEST_MOVE=1: the mouse goes round the middle of the screen while the creature is held
               (over floor, walls and the heart, as a player carries it somewhere) */
            const double a = (double)(get_gameturn() - mark) * 6.2831853 / 40.0;
            const long r = (long)lbDisplay.PhysicalScreenHeight * 3 / 10;
            lbDisplay.MMouseX = lbDisplay.MouseX = (long)lbDisplay.PhysicalScreenWidth / 2 + (long)(r * cos(a));
            lbDisplay.MMouseY = lbDisplay.MouseY = (long)lbDisplay.PhysicalScreenHeight / 2 + (long)(r * sin(a));
            break;
        }
        if (get_gameturn() < mark + 40)
            break;
        /* dropped under the Hand (the mouse mid-screen), or where it stood if the cursor isn't on the map */
        if ((pckt->control_flags & PCtr_MapCoordsValid) != 0)
        {
            tx = pckt->pos_x;
            ty = pckt->pos_y;
        }
        pckt->control_flags |= PCtr_MapCoordsValid | PCtr_RBtnClick | PCtr_RBtnHeld;
        pckt->pos_x = tx;
        pckt->pos_y = ty;
        phase = 3;
        break;
    case 3:
        pckt->control_flags |= PCtr_MapCoordsValid | PCtr_RBtnRelease;
        pckt->control_flags &= ~PCtr_RBtnHeld;
        pckt->pos_x = tx;
        pckt->pos_y = ty;
        SYNCLOG("Hand prediction test: dropping creature %d", (int)tidx);
        sent = get_gameturn();
        phase = 4;
        break;
    }
}

void world_hand_predict_input(struct Packet *pckt)
{
    hp_update();
    if (!hp_active())
        return;
    hp_test(pckt);
    static int off = -1; /* test switch KFX_HANDPREDICT_OFF=1: nothing predicted (as before 2026-12-06), for comparing */
    if (off < 0)
        off = (getenv("KFX_HANDPREDICT_OFF") != NULL) ? 1 : 0;
    if (off)
        return;
    if (pckt->action == PckA_UsePwrHandPick)
        hp_predict_pick(pckt);
    hp_predict_drop(pckt);
}

TbBool world_hand_predict_hidden(const struct Thing *thing)
{
    if ((hp_npick == 0) || !thing_exists(thing))
        return false;
    const int i = hp_find(hp_pick, hp_npick, thing);
    /* (as in single player it stays on the floor while the Hand closes over it, then is gone into it) */
    return (i >= 0) && ((long)(LbTimerClock() - hp_pick[i].at) >= WORLD_HAND_PREDICT_GRAB_MS * 3 / 4);
}

TbBool world_hand_predict_hand(struct Thing **held, long *anim_sprite, long *frame, long *age_ms)
{
    hp_update();
    *held = NULL;
    *anim_sprite = 0;
    *frame = 0;
    *age_ms = (long)(LbTimerClock() - hp_last_at);
    struct Thing *thing = NULL;
    if ((hp_npick > 0) && (hp_ndrop == 0))
    {
        /* the newest pick: the Hand's grab, then it hangs in the Hand, as the server will have it (the stock look) */
        thing = thing_get(hp_pick[hp_npick - 1].idx);
        *age_ms = (long)(LbTimerClock() - hp_pick[hp_npick - 1].at);
        const long spr = thing_is_creature(thing)
            ? get_td_animation_sprite(get_creature_anim(thing, CGI_PowerGrab))
            : thing->anim_sprite;
        const int frames = keepersprite_frames((unsigned short)spr);
        *anim_sprite = spr;
        *frame = (frames > 0) ? (*age_ms / 50) % frames : 0;
        *held = thing;
        return true;
    }
    if (hp_ndrop > 0)
    {
        /* the next thing held, as it is (or an empty Hand) */
        const struct Dungeon *dungeon = get_dungeon(my_player_number);
        if (hp_ndrop < dungeon->num_things_in_hand)
            thing = thing_get(dungeon->things_in_hand[hp_ndrop]);
        if (thing_exists(thing))
        {
            *held = thing;
            *anim_sprite = thing->anim_sprite;
            *frame = thing->current_frame;
        }
        return true;
    }
    return false;
}

/* the just-dropped creatures as they were before the map's drawing moved them (world_hand_predict_ghosts_begin) */
static struct Thing hp_saved[WORLD_HAND_PREDICT_MAX];
static int hp_nsaved;

int world_hand_predict_ghosts_begin(struct Thing **out, int max)
{
    hp_nsaved = 0;
    if (hp_ndrop == 0)
        return 0;
    hp_update();
    const TbClockMSec now = LbTimerClock();
    for (int i = 0; (i < hp_ndrop) && (hp_nsaved < max) && (hp_nsaved < WORLD_HAND_PREDICT_MAX); i++)
    {
        struct Thing *thing = thing_get(hp_drop[i].idx);
        if (!thing_is_creature(thing))
            continue; /* (gold or food: it simply leaves the Hand) */
        hp_saved[hp_nsaved] = *thing;
        /* the real creature (still in the Hand here, hidden there), for this drawing only: where it was dropped,
           standing; world_hand_predict_ghosts_end puts everything back */
        thing->mappos = hp_drop[i].pos;
        thing->previous_mappos = hp_drop[i].pos;
        thing->floor_height = hp_drop[i].pos.z.val;
        thing->previous_floor_height = thing->floor_height;
        thing->alloc_flags &= ~TAlF_IsInLimbo;
        thing->rendering_flags &= ~TRF_Invisible;
        set_thing_draw(thing, get_creature_anim(thing, CGI_Stand), 256, -1, -1, 0, ODC_Default);
        if (thing->max_frames > 0)
        {
            thing->current_frame = (unsigned char)(((long)(now - hp_drop[i].at) / 50) % thing->max_frames);
            thing->anim_time = thing->current_frame << 8;
        }
        out[hp_nsaved++] = thing;
        if (!hp_drop[i].ghost_logged)
        {
            hp_drop[i].ghost_logged = true;
            SYNCLOG("Hand prediction: %s %d drawn where it was dropped until the server has it there",
                thing_model_name(thing), (int)thing->index);
        }
    }
    return hp_nsaved;
}

void world_hand_predict_ghosts_end(void)
{
    for (int i = 0; i < hp_nsaved; i++)
        *thing_get(hp_saved[i].index) = hp_saved[i];
    hp_nsaved = 0;
}

/******************************************************************************/
/* Test switch KFX_HANDPREDICT_MOUSETEST=<turn>[,<cycles>]: from that game turn the mouse itself picks up an Imp and
   drops it again, through the real mouse path (lbDisplay's buttons, as SDL sets them, read by input()): the cursor on
   the Imp, the left button pressed and let go, held a while (the times vary), the right button pressed and let go where
   it was picked up. Each step's time is logged ("Hand mouse test"), with the prediction's part on a thin client; in
   single player the same, for comparing. */
static struct {
    int start, cycles, cycle, phase;
    ThingIndex idx;
    GameTurn created;
    struct Coord3d at;
    TbClockMSec t0, t_rel;
    TbBool predicted;
    int shots;
    int picks, picks_pred, picks_done, drops, drops_pred, drops_done, drops_lost;
    long pick_pred_ms, pick_done_ms, drop_pred_ms, drop_done_ms;
} mt;
static int mt_read = 0; /* (mt.start read from the switch) */

/** The mouse on the screen place of the map point `target` (the view as last drawn): false if it isn't in the view. */
TbBool map_to_screen(struct Coord3d *pos, int32_t *screen_x, int32_t *screen_y); /* engine_render.c */
static TbBool hp_mouse_aim(const struct Coord3d *target)
{
    if ((get_local_view_type() != PVT_DungeonTop) || (rotpers == NULL))
        return false;
    struct Coord3d pos = *target;
    pos.z.val += COORD_PER_STL / 2; /* (a creature's body, not its feet) */
    int32_t sx, sy;
    if (!map_to_screen(&pos, &sx, &sy))
        return false;
    const long ps = max((long)pixel_size, 1L);
    lbDisplay.MMouseX = lbDisplay.MouseX = sx / ps;
    lbDisplay.MMouseY = lbDisplay.MouseY = sy / ps;
    return true;
}

static void hp_mouse_summary(void)
{
    SYNCLOG("Hand mouse test: done, %s: picks %d, predicted %d (avg %ld ms), in the Hand %d (avg %ld ms); drops %d, "
        "predicted %d (avg %ld ms), done %d (avg %ld ms), not done %d", hp_active() ? "joined" : "single player",
        mt.picks, mt.picks_pred, mt.pick_pred_ms / max(mt.picks_pred, 1), mt.picks_done, mt.pick_done_ms / max(mt.picks_done, 1),
        mt.drops, mt.drops_pred, mt.drop_pred_ms / max(mt.drops_pred, 1), mt.drops_done, mt.drop_done_ms / max(mt.drops_done, 1),
        mt.drops_lost);
}

/* Test switch KFX_HANDPREDICT_ROOMTEST=<turn>: from that game turn the mouse itself builds a Treasury by a drag (the
   room tool's drag mode): 3x2 of this player's claimed floor by the heart, the left button held from one corner to the
   other over 0.6 s and let go there. Logged ("Room drag test"): the green box drawn here while the button is held (its
   slabs; it grows with the drag in single player), screenshots scrshots/hr_drag_<ms>.png, and what the server built. */
static struct {
    int start, phase;
    MapSlabCoord x, y;
    TbClockMSec t0;
    int logged;
} rt;
static int rt_read = 0;

static TbBool rt_find(void)
{
    const struct Dungeon *dungeon = get_dungeon(my_player_number);
    const struct Thing *heart = thing_get(dungeon->dnheart_idx);
    if (!thing_exists(heart))
        return false;
    const MapSlabCoord hx = subtile_slab(heart->mappos.x.stl.num), hy = subtile_slab(heart->mappos.y.stl.num);
    for (int r = 2; r <= 8; r++)
        for (int dy = -r; dy <= r; dy++)
            for (int dx = -r; dx <= r; dx++)
            {
                TbBool ok = true;
                for (int k = 0; (k < 6) && ok; k++)
                {
                    const MapSlabCoord x = hx + dx + (k % 3), y = hy + dy + (k / 3);
                    const struct SlabMap *slb = get_slabmap_block(x, y);
                    ok = !slab_coords_invalid(x, y) && (slb->kind == SlbT_CLAIMED) && (slabmap_owner(slb) == my_player_number)
                        && can_build_room_at_slab(my_player_number, RoK_TREASURE, x, y);
                }
                if (ok)
                {
                    rt.x = hx + dx;
                    rt.y = hy + dy;
                    return true;
                }
            }
    return false;
}

static long rt_corr_x, rt_corr_y; /* the aim's error, learnt while the cursor stays on the first corner */

/** The cursor on slab (sx,sy)'s middle (fractions between slabs); `learn`: correct the aim by where the last drawn frame
 *  says the cursor points (map_to_screen of the floor isn't exactly the pointer's pick). */
static TbBool rt_aim(double sx, double sy, TbBool learn)
{
    struct Coord3d want;
    want.x.val = (MapCoord)(sx * COORD_PER_STL * STL_PER_SLB) + COORD_PER_STL * STL_PER_SLB / 2;
    want.y.val = (MapCoord)(sy * COORD_PER_STL * STL_PER_SLB) + COORD_PER_STL * STL_PER_SLB / 2;
    if (learn)
    {
        struct Coord3d at;
        if (screen_to_map(get_local_active_camera(), GetMouseX(), GetMouseY(), &at))
        {
            rt_corr_x += ((long)want.x.val - (long)at.x.val) / 2;
            rt_corr_y += ((long)want.y.val - (long)at.y.val) / 2;
        }
    }
    struct Coord3d pos = want;
    pos.x.val = (MapCoord)((long)pos.x.val + rt_corr_x);
    pos.y.val = (MapCoord)((long)pos.y.val + rt_corr_y);
    pos.z.val = get_floor_height_at(&want) - COORD_PER_STL / 2; /* (hp_mouse_aim lifts it half a subtile) */
    return hp_mouse_aim(&pos);
}

static void rt_log_box(const char *when, long ms)
{
    const struct UserState *ps = get_local_user_state_prediction();
    const struct RoomSpace *rs = &ps->render_roomspace;
    SYNCLOG("Room drag test: %s +%ld ms: the box drawn here %d slabs (%dx%d, left %d top %d), drag %d from (%d,%d); work state %d, mode %d",
        when, ms, (int)rs->slab_count, (int)rs->width, (int)rs->height, (int)(rs->left - rt.x), (int)(rs->top - rt.y),
        (int)rs->drag_mode, (int)(rs->drag_start_x - rt.x), (int)(rs->drag_start_y - rt.y), (int)ps->work_state,
        (int)ps->roomspace_mode);
}

static void hp_room_test(void)
{
    if (!rt_read)
    {
        rt_read = 1;
        const char *v = getenv("KFX_HANDPREDICT_ROOMTEST");
        rt.start = (v != NULL) ? atoi(v) : -1;
    }
    if ((rt.start < 0) || (get_gameturn() < (GameTurn)rt.start) || (rt.phase > 7) || (my_player_number >= PLAYERS_COUNT))
        return;
    const TbClockMSec now = LbTimerClock();
    struct Packet *pckt = get_local_packet();
    switch (rt.phase)
    {
    case 0: /* the place, the view on it, the room tool's drag mode */
    {
        if (!rt_find())
        {
            SYNCLOG("Room drag test: no 3x2 of claimed floor by the heart");
            rt.phase = 8;
            return;
        }
        struct UserState *ustate = get_user_state(get_my_user());
        struct DungeonCamera pose = ustate->dungeon_camera;
        pose.x = subtile_coord_center(slab_subtile_center(rt.x + 1));
        pose.y = subtile_coord_center(slab_subtile_center(rt.y));
        sync_local_camera_pose(get_my_user(), &pose);
        if (pckt->action != PckA_None)
            return;
        set_packet_action(pckt, PckA_SetRoomspaceDrag, 0, 0, 0, 0);
        SYNCLOG("Room drag test: a Treasury on slabs (%d..%d,%d..%d)", (int)rt.x, (int)rt.x + 2, (int)rt.y, (int)rt.y + 1);
        rt.t0 = now;
        rt.phase = 1;
        return;
    }
    case 1: /* (a packet later) the Treasury chosen */
        if ((now - rt.t0 < 150) || (pckt->action != PckA_None))
            return;
        set_packet_action(pckt, PckA_SetPlyrState, PSt_BuildRoom, RoK_TREASURE, 0, 0);
        rt.t0 = now;
        rt.phase = 2;
        return;
    case 2: /* the cursor on the first corner (the tool on the server too) */
        rt_aim(rt.x, rt.y, (now - rt.t0 > 200));
        if (now - rt.t0 < 600)
            return;
        rt_log_box("hovering", 0);
        lbDisplay.LeftButton = 1;
        lbDisplay.MLeftButton = 1;
        rt.t0 = now;
        rt.logged = 0;
        rt.phase = 3;
        return;
    case 3: /* held, the cursor to the far corner over 0.6 s, then still there 0.3 s */
    {
        const long ms = (long)(now - rt.t0);
        const double f = min(1.0, (double)ms / 600.0);
        rt_aim(rt.x + 2.0 * f, rt.y + 1.0 * f, false);
        if (ms >= rt.logged * 100)
        {
            rt.logged = ms / 100 + 1;
            rt_log_box("held", ms);
            if ((ms >= 250 && ms < 350) || (ms >= 650 && ms < 750))
            {
                char fname[64];
                snprintf(fname, sizeof(fname), "scrshots/hr_drag_%03ld.png", ms);
                take_screenshot(fname);
            }
        }
        if (ms < 900)
            return;
        lbDisplay.MLeftButton = 0;
        rt.t0 = now;
        rt.phase = 4;
        return;
    }
    case 4: /* what the server built */
    {
        rt_aim(rt.x + 2.0, rt.y + 1.0, false);
        if (now - rt.t0 < 1500)
            return;
        int built = 0;
        for (int k = 0; k < 6; k++)
        {
            const struct Room *room = slab_room_get(rt.x + (k % 3), rt.y + (k / 3));
            built += (room_exists(room) && (room->kind == RoK_TREASURE) && (room->owner == my_player_number)) ? 1 : 0;
        }
        SYNCLOG("Room drag test: done, %s: the server built %d of 6 Treasury slabs", hp_active() ? "joined" : "single player", built);
        rt.phase = 8;
        return;
    }
    }
}

void world_hand_predict_mouse_test(void)
{
    hp_room_test();
    if (!mt_read)
    {
        mt_read = 1;
        const char *v = getenv("KFX_HANDPREDICT_MOUSETEST");
        mt.start = (v != NULL) ? atoi(v) : -1;
        const char *c = (v != NULL) ? strchr(v, ',') : NULL;
        mt.cycles = (c != NULL) ? atoi(c + 1) : 8;
    }
    if ((mt.start < 0) || (get_gameturn() < (GameTurn)mt.start) || (mt.cycle >= mt.cycles) || (my_player_number >= PLAYERS_COUNT))
        return;
    static const long hold_ms[] = {120, 300, 700, 1500};
    const TbClockMSec now = LbTimerClock();
    struct Thing *thing = thing_get(mt.idx);
    const TbBool same = (mt.idx != 0) && thing_exists(thing) && (thing->creation_turn == mt.created);
    const TbBool in_hand = same && thing_is_in_power_hand_list(thing, my_player_number);
    if ((mt.cycle == 3) && ((mt.phase == 3) || (mt.phase == 4) || (mt.phase == 6)) && (now - mt.t_rel <= 900) && (mt.shots < 60))
    {
        /* the fourth cycle (held 1.5 s): every frame's picture for 0.6 s after each button came up (scrshots/hm_<pick|drop>_<ms>.png) */
        char fname[64];
        snprintf(fname, sizeof(fname), "scrshots/hm_%s_%03ld.png", (mt.phase == 6) ? "drop" : "pick", (long)(now - mt.t_rel));
        take_screenshot(fname);
        const struct UserState *us = get_local_user_state();
        const struct Thing *held = get_first_thing_in_power_hand(get_my_player());
        SYNCLOG("Hand mouse test: %s: real hand anim %d until %ld (turn %ld), instance %d, under the hand %d, held %d (rendering 0x%x), "
            "flags 0x%x; predicted picks %d drops %d", fname, (int)us->hand_animationId, (long)us->hand_animation_until_turn,
            (long)get_gameturn(), (int)us->instance_num, (int)us->thing_under_hand, thing_exists(held) ? (int)held->index : 0,
            thing_exists(held) ? (unsigned)held->rendering_flags : 0u, (unsigned)us->additional_flags, hp_npick, hp_ndrop);
        mt.shots++;
    }
    switch (mt.phase)
    {
    case 0: /* (a pause, then) an Imp of this player's on the screen */
    {
        if (now < mt.t0)
            return;
        const struct Dungeon *dungeon = get_dungeon(my_player_number);
        long k = 0;
        for (ThingIndex i = dungeon->digger_list_start; (i != 0) && (k++ < 200);)
        {
            struct Thing *imp = thing_get(i);
            if (!thing_is_creature(imp))
                break;
            i = creature_control_get_from_thing(imp)->players_next_creature_idx;
            if (thing_is_picked_up(imp) || !can_thing_be_picked_up_by_player(imp, my_player_number))
                continue;
            /* the view on it, as a player looks at what it picks up */
            struct UserState *ustate = get_user_state(get_my_user());
            struct DungeonCamera pose = ustate->dungeon_camera;
            pose.x = imp->mappos.x.val;
            pose.y = imp->mappos.y.val;
            sync_local_camera_pose(get_my_user(), &pose);
            mt.idx = imp->index;
            mt.created = imp->creation_turn;
            mt.at = imp->mappos;
            mt.t0 = now;
            mt.predicted = false;
            mt.phase = 1;
            return;
        }
        return;
    }
    case 1: /* the cursor on it, until it is the thing under the Hand (400 ms at least): the left button down */
        if (!same || (now - mt.t0 > 3000))
        {
            SYNCLOG("Hand mouse test: cycle %d: couldn't point at Imp %d (under the Hand %d); another", mt.cycle,
                (int)mt.idx, (int)local_state.local_thing_under_hand);
            mt.phase = 0;
            mt.t0 = now + 300;
            return;
        }
        if (!hp_mouse_aim(&thing->mappos))
            return;
        mt.at = thing->mappos;
        if ((now - mt.t0 >= 400) && (local_state.local_thing_under_hand == mt.idx))
        {
            lbDisplay.LeftButton = 1;
            lbDisplay.MLeftButton = 1;
            mt.t0 = now;
            mt.phase = 2;
        }
        return;
    case 2: /* held 80 ms, let go */
        if (same)
            hp_mouse_aim(&thing->mappos);
        if (now - mt.t0 < 80)
            return;
        lbDisplay.MLeftButton = 0;
        mt.t_rel = now;
        mt.picks++;
        mt.phase = 3;
        return;
    case 3: /* until the server has it in the Hand */
        hp_mouse_aim(&mt.at);
        if (!mt.predicted && same && world_hand_predict_hidden(thing))
        {
            mt.predicted = true;
            mt.picks_pred++;
            mt.pick_pred_ms += (long)(now - mt.t_rel);
            SYNCLOG("Hand mouse test: cycle %d: pick of Imp %d predicted %ld ms after the button came up", mt.cycle,
                (int)mt.idx, (long)(now - mt.t_rel));
        }
        if (in_hand)
        {
            mt.picks_done++;
            mt.pick_done_ms += (long)(now - mt.t_rel);
            SYNCLOG("Hand mouse test: cycle %d: Imp %d in the Hand %ld ms after the button came up%s", mt.cycle, (int)mt.idx,
                (long)(now - mt.t_rel), mt.predicted ? "" : " (no prediction)");
            mt.phase = 4;
            return;
        }
        if (now - mt.t_rel > 3000)
        {
            SYNCLOG("Hand mouse test: cycle %d: Imp %d not in the Hand 3 s after the click (under the Hand %d)", mt.cycle,
                (int)mt.idx, (int)local_state.local_thing_under_hand);
            mt.cycle++;
            mt.phase = 0;
            mt.t0 = now + 500;
        }
        return;
    case 4: /* held a while (from the click), the cursor where it was picked up: the right button down */
        hp_mouse_aim(&mt.at);
        if (now - mt.t_rel < hold_ms[mt.cycle % 4])
            return;
        lbDisplay.RightButton = 1;
        lbDisplay.MRightButton = 1;
        mt.t0 = now;
        mt.predicted = false;
        mt.phase = 5;
        return;
    case 5:
        hp_mouse_aim(&mt.at);
        if (now - mt.t0 < 80)
            return;
        lbDisplay.MRightButton = 0;
        mt.t_rel = now;
        mt.drops++;
        mt.phase = 6;
        return;
    case 6: /* until the server has it out of the Hand */
        if (!mt.predicted && (hp_find(hp_drop, hp_ndrop, thing) >= 0))
        {
            mt.predicted = true;
            mt.drops_pred++;
            mt.drop_pred_ms += (long)(now - mt.t_rel);
            SYNCLOG("Hand mouse test: cycle %d: drop of Imp %d predicted %ld ms after the button came up", mt.cycle,
                (int)mt.idx, (long)(now - mt.t_rel));
        }
        if (!in_hand)
        {
            mt.drops_done++;
            mt.drop_done_ms += (long)(now - mt.t_rel);
            SYNCLOG("Hand mouse test: cycle %d: Imp %d out of the Hand %ld ms after the button came up (held %ld ms)%s",
                mt.cycle, (int)mt.idx, (long)(now - mt.t_rel), hold_ms[mt.cycle % 4], mt.predicted ? "" : " (no prediction)");
            mt.cycle++;
            mt.phase = 0;
            mt.t0 = now + 600;
        }
        else if (now - mt.t_rel > 3000)
        {
            const struct UserState *us = get_local_user_state();
            SYNCLOG("Hand mouse test: cycle %d: Imp %d still in the Hand 3 s after the right click (held %ld ms; streamed "
                "state: button down %d, lock %d, ignore release %d, work state %d)", mt.cycle, (int)mt.idx,
                hold_ms[mt.cycle % 4], (int)us->cursor_button_down, (int)us->one_click_lock_cursor,
                (int)us->ignore_next_PCtr_RBtnRelease, (int)us->work_state);
            mt.drops_lost++;
            mt.cycle++;
            mt.t_rel = now - 100000; /* (the next drop at once) */
            mt.phase = 4;
        }
        if (mt.cycle >= mt.cycles)
            hp_mouse_summary();
        return;
    }
}

/******************************************************************************/
#ifdef __cplusplus
}
#endif
