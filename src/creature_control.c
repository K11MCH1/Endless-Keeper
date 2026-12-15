/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file creature_control.c
 *     CreatureControl structure support functions.
 * @par Purpose:
 *     Functions to use CreatureControl for controlling creatures.
 * @par Comment:
 *     None.
 * @author   Tomasz Lis
 * @date     23 Apr 2009 - 16 May 2009
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "creature_control.h"
#include "globals.h"

#include "bflib_math.h"
#include "bflib_sound.h"
#include "config_creature.h"
#include "creature_states.h"
#include "creature_instances.h"
#include "thing_stats.h"
#include "thing_effects.h"
#include "player_instances.h"
#include "frontend.h"
#include "lens_api.h"
#include "light_data.h"
#include "sounds.h"
#include "bflib_sound.h"
#include "game_legacy.h"
#include "world_misdeeds.h"
#include "world_caretaker.h"
#include "world_keepsake.h"
#include "net_state.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif
/******************************************************************************/

/******************************************************************************/
/**
 * Returns CreatureControl of given index.
 */
struct CreatureControl *creature_control_get(CctrlIndex cctrl_idx)
{
  if ((cctrl_idx < 1) || (cctrl_idx >= CREATURES_COUNT))
    return INVALID_CRTR_CONTROL;
  return &game.cctrl_data[cctrl_idx];
}

/**
 * Returns CreatureControl assigned to given thing.
 * Thing must be a creature.
 */
struct CreatureControl *creature_control_get_from_thing(const struct Thing *thing)
{
  if ((thing->ccontrol_idx < 1) || (thing->ccontrol_idx >= CREATURES_COUNT))
    return INVALID_CRTR_CONTROL;
  return &game.cctrl_data[thing->ccontrol_idx];
}

/**
 * Returns if given CreatureControl pointer is incorrect.
 */
TbBool creature_control_invalid(const struct CreatureControl *cctrl)
{
  if (cctrl == NULL)
    return true;
  return (cctrl <= &game.cctrl_data[0]);
}

TbBool creature_control_exists(const struct CreatureControl *cctrl)
{
  if (creature_control_invalid(cctrl))
      return false;
  if ((cctrl->creature_control_flags & CCFlg_Exists) == 0)
      return false;
  return true;
}

CctrlIndex i_can_allocate_free_control_structure(void)
{
    for (CctrlIndex i = 1; i < CREATURES_COUNT; i++)
    {
        struct CreatureControl* cctrl = &game.cctrl_data[i];
        if (!creature_control_invalid(cctrl))
        {
            if ((cctrl->creature_control_flags & CCFlg_Exists) == 0)
                return i;
        }
  }
  return 0;
}

struct CreatureControl *allocate_free_control_structure(void)
{
    for (long i = 1; i < CREATURES_COUNT; i++)
    {
        struct CreatureControl* cctrl = &game.cctrl_data[i];
        if (!creature_control_invalid(cctrl))
        {
            if ((cctrl->creature_control_flags & CCFlg_Exists) == 0)
            {
                memset(cctrl, 0, sizeof(struct CreatureControl));
                cctrl->creature_control_flags |= CCFlg_Exists;
                cctrl->index = i;
                return cctrl;
            }
      }
    }
    return NULL;
}

void delete_control_structure(struct CreatureControl *cctrl)
{
    world_misdeeds_on_delete(cctrl); /* endless: its Misdeeds record goes with it */
    world_keepsake_on_delete(cctrl); /* endless: the Keepsakes it wears too (unless frozen or held for a Monk) */
    memset(cctrl, 0, sizeof(struct CreatureControl));
}

void delete_all_control_structures(void)
{
    for (long i = 1; i < CREATURES_COUNT; i++)
    {
        struct CreatureControl* cctrl = creature_control_get(i);
        if (!creature_control_invalid(cctrl))
        {
            if ((cctrl->creature_control_flags & CCFlg_Exists) != 0)
                delete_control_structure(cctrl);
      }
    }
}

// spawns and possesses a creature, for start-of-level heart zoom and post-defeat spectres
struct Thing *create_and_control_creature_as_controller(NetUserId user, ThingModel crmodel, struct Coord3d *pos)
{
    struct PlayerInfo *player = get_user_player(user);
    SYNCDBG(6,"Request for model %d (%s) at (%d,%d,%d)",
        crmodel, creature_code_name(crmodel),(int)pos->x.val,(int)pos->y.val,(int)pos->z.val);
    struct Thing* thing = create_creature(pos, crmodel, player->id_number);
    if (thing_is_invalid(thing))
      return INVALID_THING;
    // Do not count the spectator creature as real creature
    struct Dungeon* dungeon = get_dungeon(thing->owner);
    dungeon->num_active_creatrs--;
    dungeon->owned_creatures_of_model[thing->model]--;
    /* (this machine's status panel and roaming menus for the view: local_ui.c) */
    set_selected_creature(get_user_state(user), thing);
    thing->alloc_flags |= TAlF_IsControlled;
    thing->rendering_flags |= TRF_Invisible;
    struct CreatureControl* cctrl = creature_control_get_from_thing(thing);
    cctrl->creature_state_flags |= TF2_Spectator;
    cctrl->max_speed = calculate_correct_creature_maxspeed(thing);
    set_user_view_type(user, PVT_CreatureContrl);
    set_start_state(thing);
    // Preparing light object
    struct InitLight ilght;
    memset(&ilght, 0, sizeof(struct InitLight));
    ilght.mappos.x.val = thing->mappos.x.val;
    ilght.mappos.y.val = thing->mappos.y.val;
    ilght.mappos.z.val = thing->mappos.z.val;
    ilght.intensity = 36;
    ilght.flags = 1;
    ilght.is_dynamic = 1;
    ilght.radius = 10 * COORD_PER_STL;
    thing->light_id = light_create_light(&ilght);
    if (thing->light_id != 0)
    {
        light_set_light_never_cache(thing->light_id);
    } else
    {
        ERRORLOG("Cannot allocate light to new hero");
    }
    if (thing->class_id == TCls_Creature) {
        struct CreatureModelConfig* crconf = creature_stats_get_from_thing(thing);
        SYNCDBG(7,"Possessing creature '%s', eye_effect=%d", crconf->name, crconf->eye_effect);
        set_player_lens(player->id_number, crconf->eye_effect);
    }
    return thing;
}

void clear_creature_instance(struct Thing *thing)
{
    struct CreatureControl* cctrl = creature_control_get_from_thing(thing);
    cctrl->instance_id = CrInst_NULL;
    cctrl->inst_turn = 0;
}

struct Thing *get_group_last_member(struct Thing *thing)
{
    struct Thing* ctng = thing;
    struct CreatureControl* cctrl = creature_control_get_from_thing(ctng);
    long k = 0;
    while (cctrl->next_in_group > 0)
    {
        ctng = thing_get(cctrl->next_in_group);
        cctrl = creature_control_get_from_thing(ctng);
        k++;
        if (k > CREATURES_COUNT)
        {
          ERRORLOG("Infinite loop detected when sweeping creatures group");
          break;
        }
    }
    return ctng;
}

TbBool disband_creatures_group(struct Thing *thing)
{
    // Disband the group, removing creatures from end
    SYNCDBG(3,"Removing %s index %d owned by player %d",thing_model_name(thing),(int)thing->index,(int)thing->owner);
    return perform_action_on_all_creatures_in_group(thing, remove_creature_from_group_without_leader_consideration);
}

struct CreatureSound *get_creature_sound(struct Thing *thing, long snd_idx)
{
    ThingModel cmodel = thing->model;
    if ((cmodel < 1) || (cmodel >= game.conf.crtr_conf.model_count))
    {
        ERRORLOG("Trying to get sound for undefined creature type %d",(int)cmodel);
        // Return dummy element
        return &game.conf.crtr_conf.creature_sounds[0].foot;
    }
    switch (snd_idx)
    {
    case CrSnd_Hit:
        return &game.conf.crtr_conf.creature_sounds[cmodel].hit;
    case CrSnd_Happy:
        return &game.conf.crtr_conf.creature_sounds[cmodel].happy;
    case CrSnd_Sad:
        return &game.conf.crtr_conf.creature_sounds[cmodel].sad;
    case CrSnd_Hang:
        return &game.conf.crtr_conf.creature_sounds[cmodel].hang;
    case CrSnd_Drop:
        return &game.conf.crtr_conf.creature_sounds[cmodel].drop;
    case CrSnd_Torture:
        return &game.conf.crtr_conf.creature_sounds[cmodel].torture;
    case CrSnd_Slap:
        return &game.conf.crtr_conf.creature_sounds[cmodel].slap;
    case CrSnd_Die:
        return &game.conf.crtr_conf.creature_sounds[cmodel].die;
    case CrSnd_Foot:
        return &game.conf.crtr_conf.creature_sounds[cmodel].foot;
    case CrSnd_Fight:
        return &game.conf.crtr_conf.creature_sounds[cmodel].fight;
    case CrSnd_Piss:
        return &game.conf.crtr_conf.creature_sounds[cmodel].piss;
    default:
        // Return dummy element
        return &game.conf.crtr_conf.creature_sounds[0].foot;
    }
}

TbBool playing_creature_sound(struct Thing *thing, long snd_idx)
{
    struct CreatureSound* crsound = get_creature_sound(thing, snd_idx);
    for (long i = 0; i < crsound->count; i++)
    {
        if (S3DEmitterIsPlayingSample(thing->snd_emitter_id, creature_sound_unified_id(crsound, i)))
          return true;
    }
    return false;
}

void stop_creature_sound(struct Thing *thing, long snd_idx)
{
    struct CreatureSound* crsound = get_creature_sound(thing, snd_idx);
    if (crsound->index == 0) {
        SYNCDBG(19,"No sample %ld for creature %d",snd_idx,thing->model);
        return;
    }

    for (int i = 0; i < crsound->count; i++)
    {
        SoundSmplTblID uid = creature_sound_unified_id(crsound, i);
        if (S3DEmitterIsPlayingSample(thing->snd_emitter_id, uid))
        {
            S3DDeleteSampleFromEmitter(thing->snd_emitter_id, uid);
        }
    }
}

/* [model][sound]: index 0 the whole voice's (the Pitch line's first value), the others a sound's own (its name and
 * value after it); 0 = not set */
static unsigned short creature_voice_pitch_pct[CREATURE_TYPES_MAX][CrSnd_VoicePitch];

void creature_voice_pitch_set(long model, long snd_idx, int percent)
{
    if ((model < 0) || (model >= CREATURE_TYPES_MAX) || (snd_idx < 0) || (snd_idx >= CrSnd_VoicePitch))
        return;
    if ((snd_idx == 0) && (percent == 0))
    {
        memset(creature_voice_pitch_pct[model], 0, sizeof(creature_voice_pitch_pct[model]));
        return;
    }
    creature_voice_pitch_pct[model][snd_idx] = (unsigned short)max(0, min(400, percent));
}

long creature_voice_pitch(const struct Thing *thing, long snd_idx)
{
    if (thing_is_invalid(thing) || ((thing->class_id != TCls_Creature) && (thing->class_id != TCls_DeadCreature)) ||
        (snd_idx == CrSnd_Foot) || (snd_idx == CrSnd_Piss) || (snd_idx <= 0) || (snd_idx >= CrSnd_VoicePitch))
        return NORMAL_PITCH;
    if ((thing->model < 0) || (thing->model >= CREATURE_TYPES_MAX))
        return NORMAL_PITCH;
    const unsigned short pct = creature_voice_pitch_pct[thing->model][snd_idx] ? creature_voice_pitch_pct[thing->model][snd_idx]
        : creature_voice_pitch_pct[thing->model][0];
    return pct ? ((long)NORMAL_PITCH * pct / 100) : NORMAL_PITCH;
}

void play_creature_sound(struct Thing *thing, long snd_idx, long priority, long use_flags)
{
    SYNCDBG(8,"Starting");
    if (playing_creature_sound(thing, snd_idx)) {
      return;
    }
    struct CreatureSound* crsound = get_creature_sound(thing, snd_idx);
    if (crsound->index == 0) {
        SYNCDBG(19,"No sample %ld for creature %d",snd_idx,thing->model);
        return;
    }
    long i = SOUND_RANDOM(crsound->count);

    // Handle negative indices (custom sounds) differently
    // For custom sounds: -1, -2, -3, etc. represent sequential custom bank samples
    // We subtract the offset to keep them negative
    SoundSmplTblID sample_idx;
    if (crsound->index < 0) {
        sample_idx = crsound->index - i;  // -1, -2, -3, etc.
    } else {
        sample_idx = crsound->index + i;  // Regular positive indices
    }

    SYNCDBG(18,"Playing sample %d (sound type %ld, index %d) for creature %d",
            sample_idx, snd_idx, crsound->index, thing->model);

    const SoundPitch pitch = (SoundPitch)creature_voice_pitch(thing, snd_idx);
    if ( use_flags ) {
        thing_play_sample(thing, sample_idx, pitch, 0, 3, 8, priority, FULL_LOUDNESS);
    } else {
        thing_play_sample(thing, sample_idx, pitch, 0, 3, 0, priority, FULL_LOUDNESS);
    }
}

/** A creature's own sound for one keeper's ears: the Hand's pick-up and drop voices, the abyss cry (D26, 2026-12-07).
 *  Played here, as before, when that keeper is this machine's (left out of a host's stream: it reached every client
 *  that had the creature, the keeper's rivals too); a thin-client server sends that keeper's machine the sample the
 *  creature chose, to play from the creature. restart: the call site stopped the kind's samples here first, and that
 *  machine does too. */
void play_player_creature_sound(PlayerNumber plyr_idx, struct Thing *thing, long snd_idx, long priority, long use_flags,
    TbBool restart)
{
    if (is_my_player_number(plyr_idx) && !netstate_dedicated())
    {
        netstate_events_suppress(true);
        play_creature_sound(thing, snd_idx, priority, use_flags);
        netstate_events_suppress(false);
        return;
    }
    if (!netstate_player_gets_events(plyr_idx))
        return;
    struct CreatureSound* crsound = get_creature_sound(thing, snd_idx);
    if (crsound->index == 0)
        return;
    const long i = SOUND_RANDOM(crsound->count);
    const SoundSmplTblID sample_idx = (crsound->index < 0) ? (SoundSmplTblID)(crsound->index - i) :
        (SoundSmplTblID)(crsound->index + i);
    netstate_event_player_thing_sample(plyr_idx, thing, (unsigned char)snd_idx, sample_idx, use_flags ? 8 : 0, priority,
        restart);
}

void play_creature_sound_and_create_sound_thing(struct Thing *thing, long snd_idx, long sound_priority)
{
    if (playing_creature_sound(thing, snd_idx)) {
        return;
    }
    struct CreatureSound* crsound = get_creature_sound(thing, snd_idx);
    if (crsound->index == 0) {
        SYNCDBG(14,"No sample %ld for creature %d",snd_idx,thing->model);
        return;
    }
    long i = SOUND_RANDOM(crsound->count);
    struct Thing* efftng = create_effect(&thing->mappos, TngEff_Dummy, thing->owner);
    if (!thing_is_invalid(efftng)) {
        thing_play_sample(efftng, (SoundSmplTblID)(crsound->index < 0 ? crsound->index - i : crsound->index + i),
            (SoundPitch)creature_voice_pitch(thing, snd_idx), 0, 3, 0, sound_priority, FULL_LOUDNESS);
    }
}

TbBool creature_can_gain_experience(const struct Thing *thing)
{
    /* endless worlds: while the caretaker keeps a dungeon (its player is away), its creatures gain no experience of
       any kind (the user, 2026-11-13) */
    if (world_creature_growth_frozen(thing))
        return false;
    struct Dungeon* dungeon = get_dungeon(thing->owner);
    struct CreatureControl* cctrl = creature_control_get_from_thing(thing);
    // Creatures which reached players max level can't be trained
    if (cctrl->exp_level >= dungeon->creature_max_level[thing->model])
        return false;
    if (creature_at_level_cap(thing))
        return false; /* endless: the Training Room's level sets the cap (thing_stats.c) */
    // Creatures which reached absolute max level and have no grow up creature
    struct CreatureModelConfig* crconf = creature_stats_get_from_thing(thing);
    if ((cctrl->exp_level >= (creature_levels_count(thing)-1)) && (crconf->grow_up == 0))
        return false;
    return true;
}

/******************************************************************************/
#ifdef __cplusplus
}
#endif
