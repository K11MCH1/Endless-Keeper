/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file sounds.c
 *     Sound related functions.
 * @par Purpose:
 *     Routines used for playing game-specific sounds.
 * @par Comment:
 *     None.
 * @author   KeeperFX Team
 * @date     15 Jul 2010 - 05 Nov 2010
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "sounds.h"

#include "globals.h"
#include "bflib_basics.h"
#include "bflib_sound.h"
#include "bflib_sndlib.h"
#include "config_sounds.h"
#include "bflib_math.h"
#include "bflib_planar.h"
#include "engine_render.h"
#include "map_utils.h"
#include "engine_camera.h"
#include "local_camera.h"
#include "local_possession.h"
#include "gui_soundmsgs.h"
#include "player_data.h"
#include "gui_topmsg.h"
#include "front_landview.h"
#include "frontmenu_ingame_evnt.h"
#include "thing_data.h"
#include "thing_list.h"
#include "thing_navigate.h"
#include "thing_physics.h"
#include "config_creature.h"
#include "creature_cube.h"
#include "thing_creature.h"
#include "config_terrain.h"
#include "room_data.h"
#include "config_keeperfx.h"
#include "game_legacy.h"
#include "config_settings.h"
#include "creature_senses.h"
#include "map_data.h"
#include "creature_states.h"
#include "thing_objects.h"
#include "config.h"
#include "lvl_script_commands.h"
#include "game_merge.h"

#include "keeperfx.hpp"
#include "game_heap.h"
#include "net_state.h"
#include "sound_manager.h"
#include "world_stream.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif
/******************************************************************************/
const char foot_down_sound_sample_variant[] = {
   0,  1,  2,  3,  1,  0,  3,  2,  0,  3,  1,  2,  1,  2,  0,  3,
   1,  0,  1,  1,  1,  1,  0,  1,  0,  1, -1,  1, -1,  1, -1,  0,
  -1,  0, -1, -1, -1, -1,  0, -1,  0, -1,  1, -1,  1, -1,  1,  0,
};

char sound_dir[64] = "SOUND";
int atmos_sound_frequency = 800;
static char ambience_timer;
int sdl_flags = 0;
/******************************************************************************/
void thing_play_sample(struct Thing *thing, SoundSmplTblID smptbl_idx, SoundPitch pitch, char repeats, unsigned char ctype, unsigned char flags, long priority, SoundVolume loudness)
{
    /* thin-client play: the clients hear it too (before the local listener's checks) */
    netstate_event_thing_sample(thing->index, smptbl_idx, pitch, repeats, ctype, flags, priority, loudness);
    if (SoundDisabled)
        return;
    if (GetCurrentSoundMasterVolume() <= 0)
        return;
    if (thing_is_invalid(thing))
        return;

    // Apply sound volume setting to current sound's loudness level
    SoundVolume volume_scale = LbLerp(0, FULL_LOUDNESS, (float)settings.sound_volume/127.0); // [0-127] rescaled to [0-256]
    SoundVolume adjusted_loudness = (loudness * volume_scale) / FULL_LOUDNESS;

    // Convert raw sample IDs to unified ID space:
    // - Effect IDs (1..): passed unchanged (all effects including IDs 1000+ live in effects bank)
    // - Custom sound IDs (<0): encoded as -(index+1), convert to custom offset + index
    // NOTE: speech is never played via thing_play_sample; it uses play_speech_sample instead.
    SoundSmplTblID sample_id = smptbl_idx;
    if (smptbl_idx < 0) {
        // Custom sound: negative encoding → unified custom ID
        sample_id = get_custom_offset() + (-smptbl_idx) - 1;
    }

    struct Coord3d rcpos;
    rcpos.x.val = Receiver.pos.val_x;
    rcpos.y.val = Receiver.pos.val_y;
    rcpos.z.val = Receiver.pos.val_z;
    if (get_chessboard_3d_distance(&rcpos, &thing->mappos) < MaxSoundDistance)
    {
        long eidx = thing->snd_emitter_id;
        if (eidx > 0)
        {
            S3DAddSampleToEmitterPri(eidx, sample_id, pitch, adjusted_loudness, repeats, ctype, flags | 0x01, priority);
        } else
        {
            eidx = S3DCreateSoundEmitterPri(thing->mappos.x.val, thing->mappos.y.val, thing->mappos.z.val,
               sample_id, pitch, adjusted_loudness, repeats, flags | 0x01, priority);
           thing->snd_emitter_id = eidx;
        }
    }
}

void play_player_sample(PlayerNumber plyr_idx, SoundSmplTblID smptbl_idx)
{
    netstate_event_player_sample(plyr_idx, smptbl_idx);
    if (!is_my_player_number(plyr_idx)) {
        return;
    }
    play_non_3d_sample(smptbl_idx);
}

void play_sound_if_close_to_receiver(struct Coord3d *soundpos, SoundSmplTblID smptbl_idx)
{
    if (SoundDisabled)
        return;
    if (GetCurrentSoundMasterVolume() <= 0)
        return;
    struct Coord3d rcpos;
    rcpos.x.val = Receiver.pos.val_x;
    rcpos.y.val = Receiver.pos.val_y;
    rcpos.z.val = Receiver.pos.val_z;
    if (get_chessboard_3d_distance(&rcpos, soundpos) < MaxSoundDistance)
    {
        play_non_3d_sample(smptbl_idx);
    }
}

/* The mixer starts a given sample only once per tick. When cubes fold
 * together, use an unused take before repeating one. Local audio only. */
static int gel_stride_variant(int preferred)
{
    static GameTurn last_turn;
    static unsigned used;
    const GameTurn now = get_gameturn();
    if (last_turn != now) {
        last_turn = now;
        used = 0;
    }
    for (int i = 0; i < 4; ++i) {
        const int variant = (preferred + i) % 4;
        if (!(used & (1u << variant))) {
            used |= 1u << variant;
            return variant;
        }
    }
    return preferred;
}

/* Local audio only. A separate shuffled set for each height keeps a run of
 * footsteps varied, even when just one creature is walking. */
enum { ForestStepCount = 4 };
struct ForestSteps {
    SoundSmplTblID ids[ForestStepCount];
    int count;
    int left;
};
static struct ForestSteps forest_steps[2];
static TbBool forest_step_test;

void forest_load_steps(void)
{
    forest_step_test = getenv("KFX_FOREST_STEPS") != NULL;
    for (int i = 0; i < 2; ++i) {
        struct ForestSteps *set = &forest_steps[i];
        set->count = set->left = 0;
        for (int v = 1; v <= ForestStepCount; ++v) {
            char file[48];
            snprintf(file, sizeof(file), "forest_%s_%d.wav", i ? "rustle" : "step", v);
            SoundSmplTblID id = sound_manager_load_named_sound(file, file, 1);
            if (id > 0) set->ids[set->count++] = id;
        }
        set->left = set->count;
    }
}

enum { IceCrackSoundMax = 3, IceBreakSoundMax = 2 };
static struct ForestSteps ice_sounds[2]; /* 0: crack (ICE -> CRACKED_ICE), 1: break (CRACKED_ICE -> WATER) */

void ice_load_sounds(void)
{
    static const char *const prefixes[2] = { "ice_crack", "ice_break" };
    static const int counts[2] = { IceCrackSoundMax, IceBreakSoundMax };
    for (int i = 0; i < 2; ++i) {
        struct ForestSteps *set = &ice_sounds[i];
        set->count = set->left = 0;
        for (int v = 1; v <= counts[i]; ++v) {
            char file[48];
            snprintf(file, sizeof(file), "%s_%d.wav", prefixes[i], v);
            SoundSmplTblID id = sound_manager_load_named_sound(file, file, 1);
            if (id > 0) set->ids[set->count++] = id;
        }
        set->left = set->count;
    }
}

SoundSmplTblID ice_next_crack_sound(TbBool breaking)
{
    struct ForestSteps *set = &ice_sounds[breaking ? 1 : 0];
    if (set->count == 0)
        set = &ice_sounds[0];
    if (set->count == 0)
        return 0;
    if (set->count == 1)
        return set->ids[0];
    int pick;
    if (set->left == 0) {
        set->left = set->count;
        pick = 1 + SOUND_RANDOM(set->count - 1);
    } else {
        pick = SOUND_RANDOM(set->left);
    }
    SoundSmplTblID id = set->ids[pick];
    --set->left;
    set->ids[pick] = set->ids[set->left];
    set->ids[set->left] = id;
    return id;
}

static SoundSmplTblID forest_next_step(int cover, SoundSmplTblID fallback)
{
    struct ForestSteps *set = &forest_steps[cover - 1];
    if (set->count == 0) return fallback;
    if (set->count == 1) return set->ids[0];
    int pick;
    if (set->left == 0) {
        /* The last draw landed at index zero. Exclude it across the boundary. */
        set->left = set->count;
        pick = 1 + SOUND_RANDOM(set->count - 1);
    } else {
        pick = SOUND_RANDOM(set->left);
    }
    SoundSmplTblID id = set->ids[pick];
    --set->left;
    set->ids[pick] = set->ids[set->left];
    set->ids[set->left] = id;
    return id;
}

void play_creature_footstep(struct Thing *thing, SoundVolume loudness)
{
    struct CreatureSound* crsound = get_creature_sound(thing, CrSnd_Foot);
    if ((crsound->index == 0) || flag_is_set(get_creature_model_flags(thing), CMF_IsSpectator)) {
        return;
    }
    struct CreatureControl* cctrl = creature_control_get_from_thing(thing);
    const int smpl_variant = foot_down_sound_sample_variant[4 * cctrl->footstep_variant + cctrl->footstep_counter];
    /* Keep the distinctive stone and gel sounds on every surface. */
    const TbBool gel = is_gelatinous_cube(thing);
    const TbBool earth = is_earth_elemental(thing);
    SoundSmplTblID smpl_idx;
    if (earth) {
        smpl_idx = creature_sound_unified_id(crsound, 0);
    } else if (gel && crsound->count == 4) {
        smpl_idx = creature_sound_unified_id(crsound, gel_stride_variant(smpl_variant));
    } else if (!gel && flag_is_set(thing->movement_flags, TMvF_IsOnSnow)) {
        smpl_idx = snd_foot_snow + smpl_variant;
    } else {
        smpl_idx = creature_sound_unified_id(crsound, smpl_variant % max(1, crsound->count));
        if (forest_steps[0].count || forest_steps[1].count || forest_step_test) {
            int sx = coord_slab(thing->mappos.x.val), sy = coord_slab(thing->mappos.y.val);
            int cover = forest_grass_slab(sx,sy) ? forest_cover(sx,sy) : 0;
            SoundSmplTblID original = smpl_idx;
            if (cover && !flag_is_set(thing->movement_flags, TMvF_IsOnWater))
                smpl_idx = forest_next_step(cover, original);
            if (forest_step_test && game.play_gameturn == 30)
                SYNCLOG("FOREST step cover=%d id=%d original=%d", cover, (int)smpl_idx, (int)original);
        }
    }
    cctrl->footstep_counter++;
    if (cctrl->footstep_counter >= 4) {
        cctrl->footstep_variant = UNSYNC_RANDOM(4);
        cctrl->footstep_counter = 0;
    }
    const struct CreatureModelConfig* crconf = creature_stats_get(thing->model);
    /* The stone thump is mixed below the other Elemental sounds. Keep it
     * above routine movement and below the priority 4 Shatter impact. */
    const int priority = earth ? 3 : (gel ? 2 : 1);
    thing_play_sample(thing, smpl_idx, crconf->footstep_pitch, 0, 3, 3,
        priority, earth ? FULL_LOUDNESS : loudness);
    if (!gel && flag_is_set(thing->movement_flags, TMvF_IsOnWater)) {
        thing_play_sample(thing, snd_foot_wet + SOUND_RANDOM(snd_foot_wet_count), 90 + SOUND_RANDOM(20), 0, 3, 3, 1, FULL_LOUDNESS);
    }
}

void play_thing_walking(struct Thing *thing)
{
    struct Camera* cam = get_local_active_camera();
    { // Skip the thing if its distance to camera is too big
        MapSubtlDelta dist_x = coord_subtile(abs(cam->mappos.x.val - (MapCoordDelta)thing->mappos.x.val));
        MapSubtlDelta dist_y = coord_subtile(abs(cam->mappos.y.val - (MapCoordDelta)thing->mappos.y.val));
        if (dist_x <= dist_y)
          dist_x = dist_y;
        /* Stone and gel carry to the normal 3D sound limit. */
        if (dist_x >= 10 && !is_gelatinous_cube(thing) && !is_earth_elemental(thing)) {
            return;
        }
    }
    if ((get_creature_model_flags(thing) & CMF_IsSpectator) != 0) {
        // Spectators don't do sounds
        return;
    }
    long loudness = ((get_user_view_type(get_my_user()) == PVT_CreatureContrl) || (get_user_view_type(get_my_user()) == PVT_CreaturePasngr)) ? (FULL_LOUDNESS) : (FULL_LOUDNESS / 5);
    if (((thing->movement_flags & TMvF_Flying) != 0) && !thing_touching_floor(thing))
    {
        // Flying diptera has a buzzing noise sound
        if (get_creature_model_flags(thing) & CMF_IsDiptera)
        {
            if (!S3DEmitterIsPlayingSample(thing->snd_emitter_id, 25))
            {
                thing_play_sample(thing, snd_insect_fly, 100, -1, 2, 0, 2, loudness);
            }
        }
    }
    else
    {
        if ( S3DEmitterIsPlayingSample(thing->snd_emitter_id, snd_insect_fly) ) {
            S3DDeleteSampleFromEmitter(thing->snd_emitter_id, snd_insect_fly);
        }
        struct CreatureControl* cctrl = creature_control_get_from_thing(thing);
        if (thing_touching_floor(thing) && (cctrl->distance_to_destination != 0) && (get_foot_creature_has_down(thing, cctrl) != 0) && !local_possession_sounded_footstep(thing)) {
            play_creature_footstep(thing, loudness);
        }
    }
}

/* A world played over the network (single player's built-in server too): the room ambience is this machine's own
   sound. The game plays it from a thing, and a joined machine's things are the server's: the stream wrote over that
   thing and dropped it, its emitter went, and the next frame started the loop again - the Graveyard's bell rang on
   and on (players' report, 2026-12-11). */
static SoundEmitterID room_ambient_emitter = 0;

static void set_room_playing_ambient_sound_local(struct Coord3d *pos, long sample_idx)
{
    if (sample_idx == 0)
    {
        if (room_ambient_emitter != 0)
            S3DDestroySoundEmitterAndSamples(room_ambient_emitter);
        room_ambient_emitter = 0;
        return;
    }
    if ((room_ambient_emitter != 0) && S3DEmitterIsPlayingSample(room_ambient_emitter, sample_idx))
    {
        S3DMoveSoundEmitterTo(room_ambient_emitter, pos->x.val, pos->y.val, pos->z.val);
        return;
    }
    if (room_ambient_emitter != 0)
        S3DDestroySoundEmitterAndSamples(room_ambient_emitter);
    const SoundVolume volume_scale = LbLerp(0, FULL_LOUDNESS, (float)settings.sound_volume / 127.0);
    room_ambient_emitter = S3DCreateSoundEmitterPri(pos->x.val, pos->y.val, pos->z.val, sample_idx, NORMAL_PITCH,
        volume_scale, -1, 0x01, 6);
    if (room_ambient_emitter < 0)
        room_ambient_emitter = 0;
}

void set_room_playing_ambient_sound(struct Coord3d *pos, long sample_idx)
{
    long i;
    if (netstate_thin_mode())
    {
        set_room_playing_ambient_sound_local(pos, sample_idx);
        return;
    }
    if (room_ambient_emitter != 0)
        set_room_playing_ambient_sound_local(NULL, 0);
    if (game.ambient_sound_thing_idx == 0)
    {
        ERRORLOG("No room ambient sound object");
        return;
    }
    struct Thing* thing = thing_get(game.ambient_sound_thing_idx);
    if ( thing_is_invalid(thing) )
    {
        ERRORLOG("Invalid room ambient sound object");
        return;
    }
    if (sample_idx != 0)
    {
        thing->mappos = *pos;
        thing->previous_mappos = *pos;
        i = thing->snd_emitter_id;
        if (i != 0)
        {
            if ( !S3DEmitterIsPlayingSample(i, sample_idx) )
            {
                S3DDeleteAllSamplesFromEmitter(thing->snd_emitter_id);
                thing_play_sample(thing, sample_idx, NORMAL_PITCH, -1, 3, 0, 6, FULL_LOUDNESS);
            }
        } else
        {
            thing_play_sample(thing, sample_idx, NORMAL_PITCH, -1, 3, 0, 6, FULL_LOUDNESS);
        }
    } else
    {
        i = thing->snd_emitter_id;
        if (i != 0)
        {
            S3DDestroySoundEmitterAndSamples(i);
            thing->snd_emitter_id = 0;
        }
    }
}

void find_nearest_rooms_for_ambient_sound(void)
{
    SYNCDBG(8,"Starting");
    if ((SoundDisabled) || (GetCurrentSoundMasterVolume() <= 0))
        return;
    struct PlayerInfo* player = get_my_player();
    struct Camera* cam = get_local_active_camera();
    if (cam == NULL || LbIsFrozenOrPaused())
    {
        if (cam == NULL)
        {
            ERRORLOG("No active camera");
        }
        set_room_playing_ambient_sound(NULL, 0);
        return;
    }
    long slb_x = subtile_slab(cam->mappos.x.stl.num);
    long slb_y = subtile_slab(cam->mappos.y.stl.num);
    for (long i = 0; i < 11 * 11; i++)
    {
        struct MapOffset* sstep = &spiral_step[i];
        MapSubtlCoord stl_x = slab_subtile_center(slb_x + sstep->h);
        MapSubtlCoord stl_y = slab_subtile_center(slb_y + sstep->v);
        if (subtile_is_player_room(player->id_number,stl_x,stl_y))
        {
            struct Room* room = subtile_room_get(stl_x, stl_y);
            if (room_is_invalid(room))
                continue;
            struct RoomConfigStats* roomst = get_room_kind_stats(room->kind);
            long k = roomst->ambient_snd_smp_id;
            if (room->kind == RoK_BLOODY_POOL && world_mode_active())
            {
                // Only the actual fountain emits. Skip the surrounding pool
                // tiles so distance and direction follow the sculpture.
                if (stl_x != room->central_stl_x || stl_y != room->central_stl_y ||
                    !bloody_fountain_fits(room, subtile_slab(stl_x), subtile_slab(stl_y)))
                    continue;
                k = get_sound_id("BLOODY_FOUNTAIN");
            }
            if (k > 0)
            {
                SYNCDBG(8,"Playing ambient for %s at (%d,%d)",room_code_name(room->kind),(int)stl_x,(int)stl_y);
                struct Coord3d pos;
                pos.x.val = subtile_coord_center(stl_x);
                pos.y.val = subtile_coord_center(stl_y);
                pos.z.val = subtile_coord(1,0);
                set_room_playing_ambient_sound(&pos, k);
                return;
            }
        }
    }
    set_room_playing_ambient_sound(NULL, 0);
}

TbBool update_3d_sound_receiver(struct PlayerInfo* player)
{
    SYNCDBG(7, "Starting");
    struct Camera* cam = get_local_active_camera();
    if (cam == NULL)
        return false;
    S3DSetSoundReceiverPosition(cam->mappos.x.val, cam->mappos.y.val, cam->mappos.z.val);
    S3DSetSoundReceiverOrientation(cam->rotation_angle_x, cam->rotation_angle_y, cam->rotation_angle_z);
    if (
        cam->view_mode == PVM_IsoWibbleView ||
        cam->view_mode == PVM_FrontView ||
        cam->view_mode == PVM_IsoStraightView
    ) {
        // Distance from center of camera that you can hear a sound
        S3DSetMaximumSoundDistance(LbLerp(5120, 27648, 1.0-hud_scale));
        // Quieten sounds when zoomed out
        float upper_range_only = min(hud_scale*2.0, 1.0);
        float rescale_audio = max(min(fastPow(upper_range_only, 1.25), 1.0), 0.0);
        S3DSetSoundReceiverSensitivity(LbLerp(2, 64, rescale_audio));
    } else {
        S3DSetMaximumSoundDistance(5120);
        S3DSetSoundReceiverSensitivity(64);
    }
    return true;
}

/* A joined machine plays the level script's music as the server's state has it (D39, 2026-12-07): after a keyframe
   the music of then (a joiner comes after the script set it; a track already playing goes on), then each change.
   Single player's script plays it itself. KFX_NET_EVENTLOG=1 logs it, and the script displays (flags_gui) it takes. */
static void client_script_music_turn(void)
{
    static uint32_t keyframes_seen;
    static uint16_t changes_seen;
    static unsigned char flags_seen;
    if (!netstate_is_client()) /* mp: D39 */
        return;
    if (netstate_event_log_on() && (game.flags_gui != flags_seen))
    {
        SYNCLOG("Event test: script displays (flags_gui) 0x%02x", (unsigned)game.flags_gui);
        flags_seen = game.flags_gui;
    }
    TbBool play = false;
    const uint32_t keyframes = netstate_keyframes();
    if (keyframes != keyframes_seen)
    {
        keyframes_seen = keyframes;
        play = (game.script_music_changes != 0);
    } else
    {
        play = (game.script_music_changes != changes_seen);
    }
    changes_seen = game.script_music_changes;
    if (!play)
        return;
    if (game.script_music_track == 0)
        stop_music(true);
    else if (game.script_music_track > 0)
        play_music_track(game.script_music_track);
    else if (game.script_music_name[0] != '\0')
        play_music_fgroup(FGrp_CmpgMedia, game.script_music_name);
    if (netstate_event_log_on())
        SYNCLOG("Event test: script music track %d %s", (int)game.script_music_track, game.script_music_name);
}

void update_player_sounds(void)
{
    SYNCDBG(7,"Starting");
    if ((game.operation_flags & GOF_Paused) == 0)
    {
        struct PlayerInfo* player = get_my_player();
        process_messages();
        if (!SoundDisabled)
        {
            update_3d_sound_receiver(player);
        }
    }
    find_nearest_rooms_for_ambient_sound();
    client_script_music_turn();
    process_3d_sounds();
    int k = (game.bonus_time - get_gameturn()) / 2;
    if (bonus_timer_enabled())
    {
        if ((game.bonus_time == get_gameturn()) ||
            ((game.bonus_time > get_gameturn()) &&
            (   ((k <= 100)  && ((k % 10) == 0)) ||
                ((k <= 300)  && ((k % 50) == 0)) ||
                ((k <= 5000) && ((k % 250) == 0)) ||
                                ((k % 5000) == 0)    )  ))
        play_non_3d_sample(snd_buzzer);
    }
    if (get_gameturn() != 0)
    {
        // Easter Egg Speeches

        // Interval for easter egg speeches. Original DK value was 20000 (16.6 minutes)
        if (game.conf.rules[0].gameplay.easter_egg_speech_interval != 0 && (get_gameturn() % game.conf.rules[0].gameplay.easter_egg_speech_interval) == 0)
        {
            // The chance for the easter egg speech to trigger. Original DK value was 1/2000
            if (game.conf.rules[0].gameplay.easter_egg_speech_chance != 0 && SOUND_RANDOM(game.conf.rules[0].gameplay.easter_egg_speech_chance) == 0)
            {
                // Select a random Easter egg speech
                k = SOUND_RANDOM(10);
                SYNCDBG(9,"Rare message condition met, selected %d",(int)k);

                if (k == 7)
                {
                    // Replace SMsg_Glaagh with SMsg_PantsTooTight
                    // Most likely because 'Glaagh' is a bit negative in this scenario
                    output_message(SMsg_PantsTooTight, 0);
                }
                else
                {
                    // Play one of the speeches
                    output_message(SMsg_FunnyMessages+k, 0);
                }
            }

        }
        else
        {
            // Atmospheric background sound, replaces AWE soundfont
            if ( atmos_sounds_enabled() )
            {
                //Plays a sound on repeat, default sound sample 1013(water drops), with a small chance of a random other sound from the range.
                k = SOUND_RANDOM(atmos_sound_frequency);
                if (k == 1)
                {
                    // No atmos sounds the first 3 minutes
                    if (get_gameturn() > 3600)
                    {
                        play_atmos_sound(AtmosStart + SOUND_RANDOM((AtmosEnd + 1) - AtmosStart));
                    }
                } else
                {
                    // No atmos drops the first 30 seconds
                    if (get_gameturn() > 600)
                    {
                        // Roughly every 2 seconds drops sound
                        if ((k % 40) == 0)
                        {
                            play_atmos_sound(AtmosRepeat);
                        }
                    }
                }
            }
        }
    }

    // Music and sound control
    if ( !SoundDisabled ) {
        if ( (replay.turns_fastforward == 0) && (!replay.loading_in_progress) ) {
            MonitorStreamedSoundTrack();
        }
    }
    SYNCDBG(9,"Finished");
}

void process_3d_sounds(void)
{
    SYNCDBG(9,"Starting");
    increment_sample_times();
    process_sound_samples();
    process_sound_emitters();
}

TbBool init_sound(void)
{
    SYNCDBG(8,"Starting");
    if (SoundDisabled)
      return false;
    struct SoundSettings* snd_settng = &game.sound_settings;
    snd_settng->flags = SndSetting_Sound;
    snd_settng->sound_type = 1622;
    snd_settng->sound_data_path = sound_dir;
    snd_settng->dir3 = sound_dir;
    snd_settng->sound_buffer_enable = 1;
    snd_settng->stereo = 1;
    snd_settng->max_number_of_samples = 100;
    snd_settng->danger_music = 0;
    snd_settng->no_load_music = 1;
    snd_settng->no_load_sounds = 1;
    snd_settng->sound_debug_mode = 0;
    snd_settng->audio_device_enable = 1;
    snd_settng->redbook_enable = ((features_enabled & Ft_NoCdMusic) == 0);
    snd_settng->sound_system = 0;
    InitAudio(snd_settng);
    sdl_flags = InitialiseSDLAudio();
    if (!GetSoundInstalled())
    {
      SoundDisabled = 1;
      return false;
    }
    S3DInit();
    S3DSetNumberOfSounds(snd_settng->max_number_of_samples);
    S3DSetMaximumSoundDistance(5120);
    return true;
}

struct Thing *create_ambient_sound(const struct Coord3d *pos, ThingModel model, PlayerNumber owner)
{
    if ( !i_can_allocate_free_thing_structure(TCls_AmbientSnd) )
    {
        ERRORDBG(3,"Cannot create ambient sound %d for player %d. There are too many things allocated.",(int)model,(int)owner);
        erstat_inc(ESE_NoFreeThings);
        return INVALID_THING;
    }
    struct Thing* thing = allocate_free_thing_structure(TCls_AmbientSnd);
    if (thing->index == 0) {
        ERRORDBG(3,"Should be able to allocate ambient sound %d for player %d, but failed.",(int)model,(int)owner);
        erstat_inc(ESE_NoFreeThings);
        return INVALID_THING;
    }
    thing->class_id = TCls_AmbientSnd;
    thing->model = model;
    thing->parent_idx = thing->index;
    memcpy(&thing->mappos,pos,sizeof(struct Coord3d));
    thing->owner = owner;
    thing->rendering_flags |= TRF_Invisible;
    add_thing_to_its_class_list(thing);
    return thing;
}

TbBool ambient_sound_prepare(void)
{
    room_ambient_emitter = 0; /* (a new level: the sound system's emitters were all let go) */
    struct Coord3d pos;
    memset(&pos,0,sizeof(struct Coord3d)); // ambient sound position
    struct Thing* thing = create_ambient_sound(&pos, 1, game.neutral_player_num);
    if (thing_is_invalid(thing))
    {
        game.ambient_sound_thing_idx = 0;
        ERRORLOG("Could not create ambient sound object");
        return false;
    }
    game.ambient_sound_thing_idx = thing->index;
    return true;
}

TbBool ambient_sound_stop(void)
{
    if (room_ambient_emitter != 0)
        set_room_playing_ambient_sound_local(NULL, 0);
    struct Thing* thing = thing_get(game.ambient_sound_thing_idx);
    if (thing_is_invalid(thing))
    {
        return false;
    }
    if (thing->snd_emitter_id != 0)
    {
        S3DDestroySoundEmitterAndSamples(thing->snd_emitter_id);
        thing->snd_emitter_id = 0;
    }
    return true;
}

void sound_reinit_after_load(void)
{
    stop_all_things_playing_samples();
    if (SpeechEmitter != 0)
    {
        S3DDestroySoundEmitterAndSamples(SpeechEmitter);
        SpeechEmitter = 0;
    }
    if (Non3DEmitter != 0)
    {
        S3DDestroySoundEmitterAndSamples(Non3DEmitter);
        Non3DEmitter = 0;
    }
    ambient_sound_stop();
    stop_streamed_samples();
    clear_messages();
    if (game.music_track < 0 && strlen(game.music_fname) > 0) {
        // Play the saved custom music. play_music() itself will skip restarting it if
        // this exact file is already playing
        if (!play_music(game.music_fname)) {
            WARNLOG("Custom music '%s' unavailable, falling back to default track", game.music_fname);
            LevelNumber lvnum = get_loaded_level_number();
            long safe_lvnum = (lvnum > 0) ? lvnum : 1; // guard against (lvnum - 1) % 4 going negative
            play_music_track(3 + (int)((safe_lvnum - 1) % 4)); // tracks 3..6
        }
    } else if (game.music_track > 0) {
        play_music_track(game.music_track);
    }
}

void stop_thing_playing_sample(struct Thing *thing, SoundSmplTblID smpl_idx)
{
    unsigned char eidx = thing->snd_emitter_id;
    if (eidx > 0)
    {
        if (S3DEmitterIsPlayingSample(eidx, smpl_idx)) {
            S3DDeleteSampleFromEmitter(eidx, smpl_idx);
        }
    }
}

void mute_audio(TbBool mute)
{
    if (!SoundDisabled)
    {
        if (mute)
        {
            SetSoundMasterVolume(0);
            set_music_volume(0);
            pause_music(); // volume seems to have no effect on CD audio, so just pause/resume it
        }
        else
        {
            set_music_volume(settings.music_volume);
            SetSoundMasterVolume(settings.sound_volume);
            resume_music();
        }
    }
}

void update_first_person_object_ambience(struct Thing *thing)
{
      if (thing_is_invalid(thing))
        return;
    struct Thing *objtng;
    MapCoordDelta new_distance;
    struct Thing *audtng;
    ThingIndex nearest_sounds[3];
    MapCoordDelta sound_distances[3];
    long hearing_range;
    struct ObjectConfigStats* objst;
    if (thing->class_id == TCls_Creature)
    {
        struct CreatureModelConfig* crconf = creature_stats_get(thing->model);
        hearing_range = (long)subtile_coord(crconf->hearing, 0) / 2;
    }
    else
    {
        hearing_range = 2560;
    }
    sound_distances[0] = hearing_range;
    sound_distances[1] = hearing_range;
    sound_distances[2] = hearing_range;
    int i;
    if (ambience_timer)
    {
        memset(nearest_sounds, 0, sizeof(nearest_sounds));
        for (objtng = thing_get(get_list_for_thing_class(TCls_Object)->index);
             !thing_is_invalid(objtng);
             objtng = thing_get(objtng->next_of_class))
        {
            objst = get_object_model_stats(objtng->model);
            if ((objst->fp_smpl_idx != 0) && !thing_is_picked_up(objtng))
            {
                new_distance = get_chessboard_distance(&thing->mappos, &objtng->mappos);
                if (new_distance <= hearing_range)
                {
                    if (new_distance <= sound_distances[0])
                    {
                        for (i = 2; i > 0; i --)
                        {
                            MapCoordDelta dist = sound_distances[i-1];
                            nearest_sounds[i] = nearest_sounds[i-1];
                            sound_distances[i] = dist;
                        }
                        sound_distances[0] = new_distance;
                        nearest_sounds[0] = objtng->index;
                    }
                }
                else
                {
                    stop_thing_playing_sample(objtng, objst->fp_smpl_idx);
                }
            }
        }
        for (i = 0; i < (sizeof(nearest_sounds) / sizeof(nearest_sounds[0])); i++)
        {
            audtng = thing_get(nearest_sounds[i]);
            if (!thing_is_invalid(audtng))
            {
                objst = get_object_model_stats(audtng->model);
                if (!S3DEmitterIsPlayingSample(audtng->snd_emitter_id, objst->fp_smpl_idx))
                {
                    long volume = line_of_sight_2d(&thing->mappos, &audtng->mappos) ? FULL_LOUDNESS : 128;
                    thing_play_sample(audtng, objst->fp_smpl_idx, NORMAL_PITCH, -1, 3, 1, 2, volume);
                }
            }
        }
    }
    ambience_timer = (ambience_timer + 1) % 4;
}

/******************************************************************************/
#ifdef __cplusplus
}
#endif
