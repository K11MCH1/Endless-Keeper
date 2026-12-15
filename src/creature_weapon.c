/******************************************************************************/
// Endless Keeper (private): summoned weapon.
/******************************************************************************/
/** @file creature_weapon.c
 *     A creature that carries its weapon only while it fights (property SUMMONED_WEAPON; the Vampire Lord's
 *     blood-red sword).
 * @par Purpose:
 *     Out of battle the creature shows its normal Stand / Ambulate sprites, without the weapon. When a fight
 *     starts the weapon forms in its hand (CREATURE_WEAPON_CHANGE_TURNS long), then it stands and walks with the
 *     armed set (StandArmed / AmbulateArmed). CREATURE_WEAPON_HOLD_TURNS after its last fighting turn the weapon
 *     fades away again. Nothing pops: both changes are animations, and world_particles.c adds motes round the
 *     hand while they play.
 *
 *     The changes happen while the creature goes on with what it does (2026-12-14, the user: the fading "should
 *     happen while walking"): standing it shows DrawWeapon, walking it shows WalkDrawWeapon, which holds a whole
 *     walk cycle for every step of the change. Both sprites hold the forming steps and then the same steps
 *     backwards (the fading). The frame is set here every turn (animation speed 0): step = turns into the change,
 *     walk frame = where its walk cycle is, carried from and to the plain walking sprites.
 *
 *     Looks only: nothing here changes what the creature does. The phase is kept in a table by thing index that
 *     is not saved: after a load a creature in a fight starts armed, any other starts unarmed.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "creature_weapon.h"

#include "config_creature.h"
#include "creature_control.h"
#include "creature_graphics.h"
#include "creature_instances.h"
#include "engine_arrays.h"
#include "game_legacy.h"
#include "thing_data.h"
#include "thing_creature.h"
#include "thing_physics.h"
#include "post_inc.h"

struct WeaponState {
    int32_t born;        /* the thing's creation turn: tells a new thing in a reused slot */
    uint32_t seen;       /* game turn of the last update */
    uint32_t since;      /* game turn the phase started */
    uint32_t fought;     /* last game turn it was fighting */
    uint32_t walk_seen;  /* game turn walk_time was read or set */
    int32_t walk_time;   /* where its walk cycle is, in 1/256 of a walk frame */
    unsigned char phase;
};
static struct WeaponState weapon_state[THINGS_COUNT];

static TbBool creature_is_fighting_now(const struct Thing *thing, const struct CreatureControl *cctrl)
{
    if (cctrl->combat_flags != 0)
        return true;
    // an attack outside a fight (a possessed creature swinging, a prisoner hit): the weapon shows in the swing
    if (cctrl->instance_id != CrInst_NULL)
    {
        const struct InstanceInfo *inst_inf = creature_instance_info_get(cctrl->instance_id);
        if ((inst_inf->graphics_idx == CGI_Attack) || (inst_inf->graphics_idx == CGI_RangedAttack))
            return true;
    }
    return false;
}

/** Is the thing showing this entry of its model's sprite set? */
static TbBool weapon_sprite_is(const struct Thing *thing, int cgi)
{
    const int32_t anim = get_creature_model_graphics(thing->model, cgi);
    return (anim > 0) && (get_td_animation_sprite(anim) == thing->anim_sprite);
}

/** Frames in the model's walk cycle (0: none). */
static int weapon_walk_frames(const struct Thing *thing)
{
    const int32_t anim = get_creature_model_graphics(thing->model, CGI_Ambulate);
    return (anim > 0) ? (int)keepersprite_frames(get_td_animation_sprite(anim)) : 0;
}

int creature_weapon_update(struct Thing *thing, const struct CreatureControl *cctrl)
{
    if (!creature_weapon_changes(thing))
        return WpnPh_None;
    if ((thing->index <= 0) || (thing->index >= THINGS_COUNT))
        return WpnPh_Away;
    struct WeaponState *ws = &weapon_state[thing->index];
    const uint32_t turn = (uint32_t)game.play_gameturn;
    const TbBool fighting = creature_is_fighting_now(thing, cctrl);
    if ((ws->phase == WpnPh_None) || (ws->born != (int32_t)thing->creation_turn) || (turn < ws->seen) || (turn - ws->seen > 40))
    {
        // first sight of this creature (or after a load, or after a long gap in the hand): no animation
        ws->born = (int32_t)thing->creation_turn;
        ws->phase = fighting ? WpnPh_Out : WpnPh_Away;
        ws->since = turn;
        ws->fought = turn;
    }
    if (ws->seen != turn)
    {
        ws->seen = turn;
        if (fighting)
            ws->fought = turn;
        /* where its walk cycle is, read from the walking sprite it showed last turn */
        if (weapon_sprite_is(thing, CGI_Ambulate) || weapon_sprite_is(thing, CGI_AmbulateArmed)
         || weapon_sprite_is(thing, CGI_WalkDrawWeapon))
        {
            const int wf = weapon_walk_frames(thing);
            if (wf > 0)
            {
                ws->walk_time = thing->anim_time % (wf << 8);
                ws->walk_seen = turn;
            }
        }
        switch (ws->phase)
        {
        case WpnPh_Away:
            if (fighting) { ws->phase = WpnPh_Drawing; ws->since = turn; }
            break;
        case WpnPh_Drawing:
            if (turn - ws->since >= CREATURE_WEAPON_CHANGE_TURNS) { ws->phase = WpnPh_Out; ws->since = turn; }
            break;
        case WpnPh_Out:
            if (!fighting && (turn - ws->fought >= CREATURE_WEAPON_HOLD_TURNS)) { ws->phase = WpnPh_Sheathing; ws->since = turn; }
            break;
        default: /* WpnPh_Sheathing */
            if (turn - ws->since >= CREATURE_WEAPON_CHANGE_TURNS) { ws->phase = fighting ? WpnPh_Drawing : WpnPh_Away; ws->since = turn; }
            break;
        }
    }
    return ws->phase;
}

int creature_weapon_phase(const struct Thing *thing)
{
    if (thing_is_invalid(thing) || (thing->index <= 0) || (thing->index >= THINGS_COUNT))
        return WpnPh_None;
    if (!creature_weapon_changes(thing))
        return WpnPh_None;
    const struct WeaponState *ws = &weapon_state[thing->index];
    return (ws->born == (int32_t)thing->creation_turn) ? ws->phase : WpnPh_Away;
}

void creature_weapon_show_change(struct Thing *thing, const struct CreatureControl *cctrl, int phase)
{
    if ((thing->index <= 0) || (thing->index >= THINGS_COUNT))
        return;
    struct WeaponState *ws = &weapon_state[thing->index];
    const uint32_t turn = (uint32_t)game.play_gameturn;
    const int back = (phase == WpnPh_Sheathing) ? 1 : 0;
    const uint32_t into = (turn >= ws->since) ? (turn - ws->since) : 0;
    const int wf = weapon_walk_frames(thing);
    const int32_t walk_anim = get_creature_model_graphics(thing->model, CGI_WalkDrawWeapon);
    const int walk_steps = ((walk_anim > 0) && (wf > 0)) ? (int)keepersprite_frames(get_td_animation_sprite(walk_anim)) / (2 * wf) : 0;
    if ((cctrl->distance_to_destination != 0) && thing_touching_floor(thing) && (walk_steps > 0))
    {
        const struct CreatureModelConfig *crconf = creature_stats_get_from_thing(thing);
        int32_t at = (ws->walk_seen == turn) ? ws->walk_time : 0;
        /* a plain walking sprite was moved on by the game already; this one stands still by itself */
        if (weapon_sprite_is(thing, CGI_WalkDrawWeapon))
            at += (((long)cctrl->distance_to_destination) << 8) / (crconf->walking_anim_speed + 1);
        at %= (wf << 8);
        int step = (int)(into * (uint32_t)walk_steps / CREATURE_WEAPON_CHANGE_TURNS);
        if (step > walk_steps - 1) step = walk_steps - 1;
        update_creature_anim(thing, 0, CGI_WalkDrawWeapon);
        thing->anim_speed = 0;
        thing->anim_time = (((back * walk_steps + step) * wf) << 8) + at;
        thing->current_frame = thing->anim_time >> 8;
        ws->walk_time = at;
        ws->walk_seen = turn;
        return;
    }
    const int32_t anim = get_creature_model_graphics(thing->model, CGI_DrawWeapon);
    int steps = (anim > 0) ? (int)keepersprite_frames(get_td_animation_sprite(anim)) / 2 : 0;
    update_creature_anim(thing, 0, CGI_DrawWeapon);
    thing->anim_speed = 0;
    if (steps < 1)
    {
        thing->anim_time = 0;       /* a sprite of one frame, or none */
    } else
    {
        int step = (int)(into * (uint32_t)steps / CREATURE_WEAPON_CHANGE_TURNS);
        if (step > steps - 1) step = steps - 1;
        thing->anim_time = (back * steps + step) << 8;
    }
    thing->current_frame = thing->anim_time >> 8;
}

void creature_weapon_keep_walk(struct Thing *thing, unsigned short sprite_before)
{
    if ((thing->anim_sprite == sprite_before) || (thing->index <= 0) || (thing->index >= THINGS_COUNT))
        return;
    const struct WeaponState *ws = &weapon_state[thing->index];
    if ((ws->born != (int32_t)thing->creation_turn) || (ws->walk_seen != (uint32_t)game.play_gameturn) || (thing->max_frames == 0))
        return;
    thing->anim_time = ws->walk_time % ((int32_t)thing->max_frames << 8);
    thing->current_frame = thing->anim_time >> 8;
}

TbBool creature_weapon_changes(const struct Thing *thing)
{
    return (get_creature_model_flags(thing) & (CMF_SummonedWeapon | CMF_BattleStance)) != 0;
}

int creature_weapon_change_shown(const struct Thing *thing, float *progress)
{
    if (thing_is_invalid(thing) || !thing_is_creature(thing))
        return 0;
    if (!flag_is_set(get_creature_model_flags(thing), CMF_SummonedWeapon))
        return 0;
    /* frames one step of the change takes in the sprite it shows */
    int per = 0;
    if (weapon_sprite_is(thing, CGI_DrawWeapon))
        per = 1;
    else if (weapon_sprite_is(thing, CGI_WalkDrawWeapon))
        per = weapon_walk_frames(thing);
    if (per <= 0)
        return 0;
    const int steps = (int)thing->max_frames / (2 * per);
    const int at = (int)(thing->anim_time >> 8) / per;
    if ((steps <= 0) || (at < 0) || (at >= 2 * steps))
        return 0;
    if (progress != NULL)
        *progress = ((float)(at % steps) + 0.5f) / (float)steps;
    return (at >= steps) ? 2 : 1;
}
