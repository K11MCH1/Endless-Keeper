/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file config.h
 *     Header file for config.c.
 * @par Purpose:
 *     Configuration and campaign files support.
 * @par Comment:
 *     Just a header file - #defines, typedefs, function prototypes etc.
 * @author   Tomasz Lis
 * @date     30 Jan 2009 - 11 Feb 2009
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/

#ifndef DK_CONFIG_KEEPERFX_H
#define DK_CONFIG_KEEPERFX_H

#include "bflib_basics.h"
#include "globals.h"
#include "config.h"

#ifdef __cplusplus
extern "C" {
#endif
/******************************************************************************/
struct CreditsItem;
struct GameCampaign;
/******************************************************************************/


enum TbFeature {
    Ft_EyeLens      =  0x0001,
    Ft_HiResVideo   =  0x0002,
    Ft_BigPointer   =  0x0004,
    Ft_HiResCreatr  =  0x0008,
    Ft_AdvAmbSound  =  0x0010,
    Ft_Censorship   =  0x0020,
    Ft_Atmossounds  =  0x0040,
    Ft_Resizemovies =  0x0080,
    Ft_FreezeOnLoseFocus            = 0x0400,
    Ft_UnlockCursorOnPause          = 0x0800,
    Ft_LockCursorInPossession       = 0x1000,
    Ft_PauseMusicOnGamePause        = 0x2000,
    Ft_MuteAudioOnLoseFocus         = 0x4000,
    Ft_SkipHeartZoom                = 0x8000,
    Ft_SkipSplashScreens            = 0x10000, // no longer used
    Ft_DisableCursorCameraPanning   = 0x20000,
    Ft_DeltaTime                    = 0x40000,
    Ft_NoCdMusic                    = 0x80000,
    Ft_RelativeMouseMode            = 0x100000,
};

#define PARCHMENT_MAP_FADE_ORIGINAL_TURNS 8
#define PARCHMENT_MAP_FADE_FAST_TURNS 3
#define PARCHMENT_MAP_FADE_MAX_TURNS 20

enum TbLanguage {
    Lang_Unset    =  0,
    Lang_English,
    Lang_French,
    Lang_German,
    Lang_Italian,
    Lang_Spanish,
    Lang_Swedish,
    Lang_Polish,
    Lang_Dutch,
    Lang_Hungarian,
    Lang_Korean,
    Lang_Danish,
    Lang_Norwegian,
    Lang_Czech,
    Lang_Arabic,
    Lang_Russian,
    Lang_Japanese,
    Lang_ChineseInt,
    Lang_ChineseTra,
    Lang_Portuguese,
    Lang_Hindi,
    Lang_Bengali,
    Lang_Javanese,
    Lang_Latin,
    Lang_Ukrainian,
};

enum ViewportMode {
    VpMode_Original = 1,  /**< The world view leaves the sidebar's column free. */
    VpMode_Full,          /**< The world view spans the screen, sidebar drawn over it. */
    VpMode_FullLetterbox, /**< As Full, with the sidebar's column filled black. */
};

enum StartupFlags {
    SFlg_Legal        =  0x01,
    SFlg_FX           =  0x02,
    SFlg_Bullfrog     =  0x04,
    SFlg_EA           =  0x08,
    SFlg_Intro        =  0x10,
};


#pragma pack(1)


/******************************************************************************/

struct InstallInfo {
  char inst_path[150];
  int lang_id;
};

extern unsigned short AtmosRepeat;
extern unsigned short AtmosStart;
extern unsigned short AtmosEnd;
extern TbBool AssignCpuKeepers;

extern unsigned int vid_scale_flags;
/******************************************************************************/
extern struct InstallInfo install_info;
extern char keeper_runtime_directory[152];

#pragma pack()
/******************************************************************************/
extern unsigned long features_enabled;
extern unsigned char viewport_mode;
/** Endless Keeper: how its own windows look (the Keeper panel, the Library's window): WINDOW_STYLE (2026-11-25). */
enum WindowStyle { WinStyle_Modern = 1, WinStyle_Classic = 2 };
extern unsigned char window_style;
/** Endless Keeper: the in-game UI's size in percent of its normal size, UI_SCALE (the user, 2026-11-26: "the ui is too
 *  small on the phone"). It scales the game's UI units (side panel, menus, messages, the Endless windows), not the 3D
 *  view, the creatures' flowers or the main menu. */
#define UI_SCALE_PERCENT_MIN 50
#define UI_SCALE_PERCENT_MAX 300
extern unsigned short ui_scale_percent;
extern TbBool show_slap_button;
extern TbBool show_go_to_heart_button;
extern TbBool show_possess_champion_button;
/** Endless Keeper: the 3D view's anti-aliasing and supersampling (the user, 2026-12-02; the launcher's Graphics page),
 *  OpenGL and Vulkan only. ANTI_ALIASING=ON smooths its edges with FXAA before the UI is drawn over it; SUPERSAMPLING=150
 *  or 200 draws it at that percent of the screen's size and scales it down (sharper distant ground, no shimmer);
 *  OFF = 100. The UI is never scaled. */
#define SUPERSAMPLING_PERCENT_MIN 100
#define SUPERSAMPLING_PERCENT_MAX 200
extern unsigned char anti_aliasing_on;
extern unsigned short supersampling_percent;
/** Endless Keeper: BLOOM, the soft glow round bright things in the 3D view (2026-12-02): 0 off, 1 low, 2 medium,
 *  3 high. OpenGL and Vulkan; drawn after the anti-aliasing, before the UI. */
extern unsigned char bloom_level;
/** Endless Keeper (2026-12-02): COLOUR_GRADING (each biome's mood, world_grade.c), VIGNETTE and FILM_GRAIN (0 off,
 *  1 low, 2 medium, 3 high) over the 3D view, after the bloom. OpenGL and Vulkan. */
extern unsigned char colour_grading_on;
extern unsigned char vignette_level;
extern unsigned char film_grain_level;
/** Endless Keeper (2026-12-02): DEPTH_FOG (0 off .. 3 high): distant ground fades into the biome's haze, before the
 *  anti-aliasing. OpenGL and Vulkan. */
extern unsigned char depth_fog_level;
/** Endless Keeper (2026-12-02): HEAT_SHIMMER (0 off .. 3 high): the air over lava wavers. OpenGL and Vulkan. */
extern unsigned char heat_shimmer_level;
/** Endless Keeper (2026-12-02): PARTICLES (0 off .. 3 high): embers, dig dust, sparks (world_particles.c). */
extern unsigned char particles_level;
/** Endless Keeper (2026-12-02): DYNAMIC_LIGHTING (0 off .. 3 high): coloured lights (world_dynlight.c), and the
 *  tiles' darkness a multiply instead of the palette's fade tables. */
extern unsigned char dynamic_light_level;
/** Endless Keeper (2026-12-02): RELIEF (0 off .. 3 high): tiles shaded by their AI-made depth maps
 *  (fxdata/tiledepth.dat, kfx/renderer/TileDepth.cpp). */
extern unsigned char relief_level;
/** Endless Keeper (2026-12-02): AMBIENT_OCCLUSION (0 off .. 3 high): grid corners darkened by the cubes round them
 *  (engine_ao_shade in engine_render.c), on every renderer. */
extern unsigned char ambient_occlusion_level;
/** Endless Keeper (2026-12-02): SOFT_SHADOWS (0 off .. 3 high): creatures' shadows blurred, sharp at the feet and
 *  softer and fainter further out (SHADOW_FRAGMENT_SHADER; OpenGL and Vulkan). */
extern unsigned char soft_shadows_level;
/** Endless Keeper (2026-12-02): WATER_EFFECTS (0 off .. 3 high): water tiles (cubes.cfg water) ripple and catch
 *  moving glints in the world shader (OpenGL and Vulkan). */
extern unsigned char water_effects_level;
/** Endless Keeper (2026-12-04): DEPTH_SHADOWS (0 off .. 3 high): soft, wide shadows where walls meet the floor and in
 *  narrow gaps, worked out per pixel from the walls' true depth (the world-position target: GLWorldViewRenderer
 *  ApplyDepthFx; the corners' places come from engine_render.c). OpenGL and Vulkan, the dungeon view. */
extern unsigned char depth_shadows_level;
/** Endless Keeper (2026-12-04): WALL_RIMS (0 off .. 3 high): the walls' outer edges (where a top meets a side, or two
 *  sides meet) rounded off and lit, from the same world-position target as DEPTH_SHADOWS (ApplyDepthFx). */
extern unsigned char wall_rims_level;
/** Endless Keeper (2026-12-04): ROUGH_EDGES (0 off .. 3 high): every edge between faces (a wall's top against the floor
 *  below, a top against its side, a wall's foot) drawn wavy, as worn rock, from the world-position target (ApplyDepthFx);
 *  the waves are fixed to the world (engine_world_ox/oy). */
extern unsigned char rough_edges_level;
/** Endless Keeper (2026-12-04): HIDE_TILE_GRID (0 off .. 3 high): the borders of each subtile's texture (the grid on
 *  the walls' tops and sides; floors keep their patterns) replaced by the tiles' insides, meeting along a wavy line, and a slow world-fixed tint over the
 *  faces against the repeats; from the world-position target (ApplyDepthFx). */
extern unsigned char hide_tile_grid_level;
/** Endless Keeper (2026-12-04): DARK_WALL_SIDES (0 off .. 3 high): the walls' sides drawn as soft dark gaps between
 *  the floor and the tops (darker toward the foot, their texture's contrast eased), from the world-position target. */
extern unsigned char dark_wall_sides_level;
/** Endless Keeper (2026-12-02): EDGE_SMOOTHING (0 off, 1 XBRZ, 2 NEURAL, 3 CRISP): sprites drawn enlarged get their
 *  stair-steps rounded, or are enlarged by a small network trained on the game's sprites, or (CRISP, 2026-12-03) keep
 *  every source pixel sharp with only a one-screen-pixel blend where two meet (KSPR_SMOOTH_GLSL, KsprNeural.h;
 *  OpenGL and Vulkan). */
extern unsigned char edge_smoothing_mode;
/** Endless Keeper (2026-12-03): SHARPEN (0 off .. 3 high): the 3D view sharpened by local contrast after it is scaled
 *  down (supersampling) and before the UI, less where it is already sharp (POST_GRADE_FRAGMENT_SHADER; OpenGL and
 *  Vulkan). */
extern unsigned char sharpen_level;
/** Endless Keeper (2026-12-03): SPRITE_UPSCALING (0 ORIGINAL, 1 UPSCALED): creature and object frames found in
 *  fxdata/spritehd.dat (waifu2x 2x on the game palette, tools/sprite-hd) are drawn from their upscaled version where
 *  they are drawn enlarged (SpriteHd.h; OpenGL and Vulkan). */
extern unsigned char sprite_upscaling_on;
/** Endless Keeper (2026-12-05): LAVA_SHADER (0 ORIGINAL, 1 PIXEL, 2 SMOOTH): lava drawn by the world shader instead
 *  of its tiles (own look and slow flow, laid on the world through the ground map; PIXEL keeps the tiles' texel size).
 *  OpenGL and Vulkan; the software renderer keeps the tiles. */
extern unsigned char lava_shader_level;
/** Endless Keeper (2026-12-05): WATER_SHADER (0 ORIGINAL, 1 RIPPLED): water drawn by the world shader with the sums and
 *  textures of #NVJOB Simple Water Shaders (MIT; fxdata/watertex.dat): drifting normal maps on a slowly turning current,
 *  lit as a glossy surface. OpenGL and Vulkan; the software renderer keeps the tiles. */
extern unsigned char water_shader_level;
/** Endless Keeper (2026-12-04): CREATURE_MODELS (0 OFF, 1 ON): creatures with a 3D model (fxdata/model_<name>.dat, made
 *  by tools/creature-models/export_model.py) are drawn as it in the dungeon view while standing or walking (OpenGL and
 *  Vulkan; CreatureModel.h). */
extern unsigned char creature_models_on;
/* Endless Keeper (2026-12-05): ICE_SHADER, 0 ORIGINAL (the tiles), 1 TEXTURED (default): the Ice slab drawn by the
   world shader from the user's ice textures (colour, height, normal, roughness, occlusion; fxdata/icetex.dat) in true
   colour, OpenGL and Vulkan */
extern unsigned char ice_shader_level;
extern unsigned char ice_edges_level;
/** Endless Keeper (2026-12-06): VOLUMETRIC_FOG (0 off .. 3 high): mist that hangs low over the dungeon view's floors, lit
 *  by the lights round it and shadowed by the walls, thicker in graveyards, swirling up round portals, a haze over lava
 *  and water (world_fog.c, OpenGL and Vulkan; the dungeon view only). */
extern unsigned char volumetric_fog_level;
/** Endless Keeper (2026-12-02): SPRITE_RELIEF (0 off .. 3 high): creatures and objects get AI-made height maps
 *  (fxdata/spritedepth.dat, SpriteDepth.cpp) and are shaded by the direction of their nearby lights (engine_render.c
 *  sprite_relief_light, KSPR_RELIEF_GLSL; OpenGL and Vulkan). */
extern unsigned char sprite_relief_level;
/** u_srelief for the sprite shaders: 0 off, else how strongly the lights shape the sprites. */
float sprite_relief_uniform(void);
/** u_smooth for the sprite shaders: 0 off, 1 on, 2 on with the rounded corners shown (test switch KFX_EDGE_DEBUG),
 *  3 the neural upscaler, 4 crisp. */
float edge_smoothing_uniform(void);
/** Endless Keeper: POSSESSION_VIEW=THIRD (or THIRD_FAR, farther back, or THIRD_FARTHEST, farther still) starts every
 *  Possession behind the creature (the user, 2026-11-28); the C key goes round first person, behind, farther behind and
 *  farthest behind. enum PossessionView. */
extern unsigned char possession_third_person_default;
extern const struct NamedCommand lang_type[];
extern const struct NamedCommand scrshot_type[];
extern char cmd_char;
extern short api_enabled;
extern TbBool lua_bytecode_in_saves;
extern uint16_t api_port;
extern TbBool exit_on_lua_error;
extern uint32_t packetsave_max_kb;
enum ReplayTypes {
    ReplTyp_Campaign = 0,
    ReplTyp_Freeplay,
    ReplTyp_Multiplayer,
    ReplTyp_Count,
};
extern TbBool replays_enabled;
extern uint32_t max_replays[ReplTyp_Count];
extern uint32_t replay_rewind_buffer_kb;
extern TbBool FLEE_BUTTON_DEFAULT;
extern TbBool IMPRISON_BUTTON_DEFAULT;
/******************************************************************************/
void load_configuration_for_mod_all(void);
short load_configuration(void);
void process_cmdline_overrides(void);
int parse_draw_fps_config_val(const char *arg, int32_t *fps_draw_main, int32_t *fps_draw_secondary);
/******************************************************************************/
TbBool is_feature_on(unsigned long feature);
void set_skip_heart_zoom_feature(TbBool enable);
TbBool get_skip_heart_zoom_feature(void);
TbBool local_censorship_enabled(void);
TbBool atmos_sounds_enabled(void);
TbBool resize_movies_enabled(void);
TbBool freeze_game_on_focus_lost(void);
TbBool unlock_cursor_when_game_paused(void);
TbBool lock_cursor_in_possession(void);
TbBool use_relative_mouse_mode(void);
TbBool pause_music_when_game_paused(void);
TbBool mute_audio_on_focus_lost(void);
unsigned char get_parchment_map_fade_turns(void);
extern int full_map_max_zoom; /* FULL_MAP_MAX_ZOOM: 100-200, how far out the endless world's full map zooms */
extern TbBool simple_far_view; /* SIMPLE_FAR_VIEW: past zoom 100, beyond the old farthest view a slab to a cell */
extern int highlight_limit; /* HIGHLIGHT_LIMIT: 9-100, max slab width/height for rectangular digging highlights */
extern TbBool extended_camera_tilt; /* EXTENDED_CAMERA_TILT: allow tilting camera farther than default */
/******************************************************************************/
const char *get_language_lwrstr(int lang_id);
/******************************************************************************/

/* The Game Menu's Options (world_game_menu.c, 2026-12-08): the settings' files read and rewritten a line at a time */
enum ConfigFileKind { CfgF_Main = 0, CfgF_Launcher = 1 };
/** A key's value in keeperfx.cfg (CfgF_Main: the -config file if given) or the launcher's endlesskeeper-launcher.cfg. */
TbBool config_file_get(int file, const char *key, char *out, size_t len);
/** The key's line rewritten (or added at the end), the rest of the file as it was. */
TbBool config_file_store(int file, const char *key, const char *value);
/** One keeperfx.cfg setting applied now, by the parser that reads the file at startup. */
void config_keeperfx_apply(const char *key, const char *value);
/** keeperfx.cfg's time and size (0: none), to see that it changed. */
unsigned long config_keeperfx_stamp(void);
/** These keys' lines of keeperfx.cfg applied again; how many. */
int config_keeperfx_reload_keys(const char *const *keys, int nkeys);

#ifdef __cplusplus
}
#endif
#endif
