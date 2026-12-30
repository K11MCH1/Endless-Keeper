/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_game_menu.c
 *     Endless Keeper: the Game Menu and the Options (2026-12-08).
 * @par Purpose:
 *     The user, 2026-12-08: the pause menu "should also be renamed to "Game Menu", since it no longer will be a "Pause
 *     menu" that pauses the game if Online mode is enabled. The current form needs to go and be replaced with a regular
 *     list of buttons: Resume, Options, Quit to main menu, Quit to Desktop. Some space here. And the "Online" toggle."
 *     "We will do the same seamless transition between Game Menu and the Options page, without changing the background.
 *     Like the menus in the main menu." Options opens Game, Video (and its Advanced Graphics), Sound and Mouse &
 *     Keyboard (and Define Keys): the in-game Graphics and Sound options, the frontend's mouse options and the
 *     launcher's tabs. "Every option needs a Tooltip that explains what each option does. Options with multiple choices
 *     should also be explained for each choice. If some of these options require a game restart, do make it clear."
 *     "for the Video and Advanced Graphics options the Player can see the change in the background. So that means
 *     graphics changes should happen realtime." "Also replace the current "Options" content in the Main Menu with this
 *     new form."
 *
 *     One module draws and runs both: in a game it is a screen over the view (world_game_menu_draw / _inputs, the
 *     old pause menu's GMnu_OPTIONS turned into it in turn_on_menu); in the main menu it is the Options state's page
 *     over the live scenery (world_game_menu_front_*). Its pages swap in place, as the main menu's do. The Game Menu
 *     pauses single player's own world while it shows, unless the world is Online (then others play on).
 *
 *     Settings are kept where the launcher keeps them: keeperfx.cfg (config_file_store rewrites the key's line), the
 *     launcher's own file for its GAME_PARAM_* switches (they apply when the launcher next starts the game), and the
 *     game's settings.toml (save_settings) for the original game's options. A live setting is applied at once by
 *     keeperfx.cfg's own parser (config_keeperfx_apply); the renderers read those values every frame, so the view
 *     behind the menu shows the change. In the main menu the scenery is another process: it re-reads the files when they
 *     change (world_game_menu_attract_tick). Marked "Restart": the language, the renderer, the UI style and the
 *     launcher's switches; "Next World": what a world's server reads when it starts.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_text.h"
#include "world_progress.h"
#include "world_game_menu.h"
#include "ui_edit.h"
#include "front_classic.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <SDL3/SDL.h>

#include "bflib_basics.h"
#include "bflib_datetm.h"
#include "bflib_guibtns.h"
#include "bflib_keybrd.h"
#include "bflib_mouse.h"
#include "bflib_planar.h"
#include "bflib_sndlib.h"
#include "bflib_video.h"
#include "builtin_server.h"
#include "config.h"
#include "config_compp.h"
#include "config_keeperfx.h"
#include "config_settings.h"
#include "config_strings.h"
#include "dungeon_data.h"
#include "engine_camera.h"
#include "front_input.h"
#include "frontend.h"
#include "frontmenu_ingame_tabs.h"
#include "frontmenu_options.h"
#include "gui_frontmenu.h"
#include "game_legacy.h"
#include "keeperfx.hpp"
#include "kjm_input.h"
#include "local_camera.h"
#include "net_exchange_common.h"
#include "net_game.h"
#include "net_state.h"
#include "observer.h"
#include "packets.h"
#include "player_computer.h"
#include "player_data.h"
#include "replay.h"
#include "scrcapt.h"
#include "ui_molten.h"
#include "ui_paint.h"
#include "ui_safe_area.h"
#include "user_prefs.h"
#include "vidmode.h"
#include "gui_parchment.h"
#include "gui_draw.h"
#include "custom_sprites.h"
#include "sprites.h"
#include "vidfade.h"
#include "front_simple.h"
#include "bflib_sprfnt.h"
#include "bflib_vidraw.h"
#include "world_creature_window.h"
#include "world_caretaker.h"
#include "world_curtain.h"
#include "world_menu.h"
#include "world_online.h"
#include "world_side_panel.h"
#include "world_touch.h"
#include "world_assist.h"
#include "world_keepsake.h"
#include "world_stream.h"
#include "world_deathmatch.h"
#include "kfx/renderer/RendererManager.h"
#include "kfx/save/SaveManager.h"
#include "bflib_inputctrl.h"
#include "gui_soundmsgs.h"
#include "dm_lobby.h"
#include "post_inc.h"

/******************************************************************************/
/* The options */

enum GmPage { GmP_None = 0, GmP_Menu, GmP_Options, GmP_Game, GmP_Video, GmP_Advanced, GmP_Sound, GmP_Input, GmP_Keys,
    GmP_SaveGame, GmP_LoadGame, GmP_Assist, GmP_Count };
enum GmKind { GmK_Head = 0, GmK_Note, GmK_Toggle, GmK_Choice, GmK_Slider, GmK_Number, GmK_Link };
enum GmStore { GmS_Cfg = CfgF_Main, GmS_Launcher = CfgF_Launcher, GmS_Special };
enum GmWhen { GmW_Live = 0, GmW_Restart, GmW_World, GmW_Launcher };
enum GmSpecial { GmX_None = 0, GmX_Shadows, GmX_ViewDistance, GmX_ViewType, GmX_WallHeight, GmX_Gamma, GmX_DisplayRes,
    GmX_Resolution, GmX_FpsAuto, GmX_FpsMax, GmX_SoundFx, GmX_Voice, GmX_Music, GmX_PossSens, GmX_Invert,
    GmX_AssistPoints, GmX_AssistChampion, GmX_AssistGuard, GmX_AssistLibrary, GmX_AssistWorkshop,
    GmX_AssistGems, GmX_AssistBooks, GmX_AssistPuzzles, GmX_AssistBuild, GmX_AssistTask, GmX_AssistWindow, GmX_AssistAdvice,
    GmX_AssistApply };

struct GmChoice {
    const char *value;  /* as the file writes it */
    const char *label;
    const char *tip;    /* what this choice does (NULL: the label says it) */
};

struct GmOpt {
    unsigned char page, kind, store, when, special;
    const char *label;
    const char *key;    /* the file's key (GmS_Cfg, GmS_Launcher) */
    const char *def;    /* the default, as the file writes it */
    short lo, hi, step; /* a slider's or a number's range */
    const char *unit;   /* after a slider's number */
    const struct GmChoice *ch; /* a toggle's [0] off and [1] on; a choice's choices */
    unsigned char nch;
    unsigned char link; /* GmK_Link: the page it opens */
    TbBool touch_only;
    const char *tip;
};

#define GM_CH(a) (a), (unsigned char)(sizeof(a) / sizeof((a)[0]))

static const struct GmChoice gm_bool[] = {{"FALSE", "Off", NULL}, {"TRUE", "On", NULL}};
static const struct GmChoice gm_nosound[] = {{"TRUE", "Off", NULL}, {"FALSE", "On", NULL}}; /* (GAME_PARAM_NO_SOUND) */
static const struct GmChoice gm_level[] = {
    {"OFF", "Off", "Not drawn; costs nothing."},
    {"LOW", "Low", "A light touch; the cheapest."},
    {"MEDIUM", "Medium", "Stronger."},
    {"HIGH", "High", "The strongest; costs the most."},
};
static const struct GmChoice gm_cores[] = {
    {"OFF", "Off", "One core draws the view, as before."},
    {"AUTO", "Auto", "As many cores as the view needs: more the farther out the camera is."},
    {"FULL", "Full", "Every core the computer has."},
};
static const struct GmChoice gm_language[] = {
    {"ENG", "English", NULL}, {"ITA", "Italian", NULL}, {"FRE", "French", NULL}, {"SPA", "Spanish", NULL},
    {"DUT", "Dutch", NULL}, {"GER", "German", NULL}, {"POL", "Polish", NULL}, {"SWE", "Swedish", NULL},
    {"JPN", "Japanese", NULL}, {"RUS", "Russian", NULL}, {"KOR", "Korean", NULL}, {"CZE", "Czech", NULL},
    {"LAT", "Latin", NULL}, {"UKR", "Ukrainian", NULL}, {"POR", "Portuguese", NULL},
    {"CHI", "Chinese (Simplified)", NULL}, {"CHT", "Chinese (Traditional)", NULL},
};
static const struct GmChoice gm_virtue[] = {
    {"TEXT", "Message Text", "Big text across the screen when a creature earns a virtue, a vice grows, two vices melt "
        "into a sin, or a creature leaves Unfinished Business or Bad Blood."},
    {"INFORMATION", "Information Event", "A dropping icon on the right; click it to read the notice, and its eye "
        "shows where it happened."},
};
static const struct GmChoice gm_shadows[] = {
    {"0", "Off", "Creatures and things cast no shadows."},
    {"1", "Low", "A few shadows, from the nearest lights."},
    {"2", "Medium", "More shadows, from lights farther away."},
    {"3", "High", "The most shadows, from the farthest lights; the most work."},
};
static const struct GmChoice gm_viewdist[] = {
    {"0", "Near", "The least ground drawn round the camera; the fastest."},
    {"1", "Medium", "More ground drawn."},
    {"2", "Far", "Most of the view drawn."},
    {"3", "Farthest", "Everything in view drawn; the most work for the software renderer."},
};
static const struct GmChoice gm_viewtype[] = {
    {"0", "3D, Wavy Walls", "The rotating 3D view, its walls and floors gently uneven: the original look."},
    {"1", "3D, Straight Walls", "The rotating 3D view with straight, even walls."},
    {"2", "Front View", "The flat front view, looking straight down the map (it doesn't rotate)."},
};
static const struct GmChoice gm_wallheight[] = {
    {"0", "High", "Full-height walls, as the game was made."},
    {"1", "Low", "Walls cut down low, so nothing hides behind them."},
};
static const struct GmChoice gm_gamma[] = {
    {"0", "Off", "The colours as they were made."},
    {"1", "Level 1", "The dark tones a little brighter."},
    {"2", "Level 2", "Brighter."},
    {"3", "Level 3", "Much brighter."},
    {"4", "Level 4", "The brightest."},
};
static const struct GmChoice gm_renderer[] = {
    {"VULKAN", "Vulkan", "The fastest, with every effect; for most graphics cards of the last ten years."},
    {"OPENGL", "OpenGL", "Every effect too; for a card or driver without Vulkan."},
    {"SOFTWARE", "Software", "Drawn without the graphics card, as the original game was: none of the Advanced "
        "Graphics."},
};
static const struct GmChoice gm_uistyle[] = {
    {"MODERN", "Modern", "The Molten windows, the bottom bar and these menus."},
    {"CLASSIC", "Classic", "The original game's side panel, windows and menus."},
};
static const struct GmChoice gm_supersampling[] = {
    {"OFF", "Off", "The 3D view drawn at the screen's size."},
    {"150", "1.5x", "Drawn 1.5 times as large (2.25 times the pixels), then scaled down."},
    {"200", "2x", "Drawn twice as large (4 times the pixels): the sharpest and the slowest."},
};
static const struct GmChoice gm_water[] = {
    {"ORIGINAL", "Original", "The game's own water tiles."},
    {"RIPPLED", "Rippled", "Water drawn by a shader: moving ripples in the biome's colour, and splashes where things "
        "fall in."},
};
static const struct GmChoice gm_lava[] = {
    {"ORIGINAL", "Original", "The game's own lava tiles."},
    {"PIXEL", "Pixel", "Flowing lava drawn by a shader, with a pixel look that suits the game."},
    {"SMOOTH", "Smooth", "The flowing lava shader, smooth."},
};
static const struct GmChoice gm_ice[] = {
    {"ORIGINAL", "Original", "Ice drawn with the game's tiles."},
    {"TEXTURED", "Textured", "Ice drawn with its own ice textures."},
};
static const struct GmChoice gm_iceedges[] = {
    {"OFF", "Off", "Ice and snow end at a hard edge."},
    {"ON", "On", "Ice and snow blend out into the floor next to them, up to 3 slabs (with Ice: Textured)."},
};
static const struct GmChoice gm_models[] = {
    {"OFF", "Off", "Creatures drawn as the game's pictures."},
    {"ON", "On", "Creatures that have a 3D model drawn as it in the dungeon view."},
};
static const struct GmChoice gm_sprites[] = {
    {"ORIGINAL", "Original", "The game's own creature and object pictures."},
    {"UPSCALED", "Upscaled", "Pictures upscaled 2x where they are drawn enlarged: crisper creatures and objects."},
};
static const struct GmChoice gm_edges[] = {
    {"OFF", "Off", "Plain enlargement: blocky pixels."},
    {"XBRZ", "xBRZ", "The xBRZ filter: smooth, rounded edges."},
    {"NEURAL", "Neural", "A neural network's enlargement: softer, with more detail."},
    {"CRISP", "Crisp", "Sharp edges without the blockiness."},
};
static const struct GmChoice gm_atmos_freq[] = {
    {"LOW", "Low", "Now and then."},
    {"MEDIUM", "Medium", "Every so often."},
    {"HIGH", "High", "Often."},
};
static const struct GmChoice gm_atmos_vol[] = {
    {"LOW", "Low", "Quiet."},
    {"MEDIUM", "Medium", "Clear."},
    {"HIGH", "High", "Loud."},
};
static const struct GmChoice gm_zoommouse[] = {
    {"ON", "Always", "Zooming, with the keys or the mouse wheel, goes toward the pointer."},
    {"OFF", "Never", "Zooming always goes toward the middle of the view."},
    {"WHEEL", "Mouse Wheel Only", "The mouse wheel zooms toward the pointer; the keys toward the middle."},
};
static const struct GmChoice gm_rotatemouse[] = {
    {"OFF", "Never", "The view turns round its middle."},
    {"ON", "Always", "The view turns round the ground under the pointer."},
    {"MOVEMENT_KEYS", "Movement Keys (With Ctrl)", "Round the pointer when you turn with Ctrl and the movement keys."},
    {"ROTATION_KEYS", "Rotation Keys", "Round the pointer when you turn with the rotation keys."},
};
static const struct GmChoice gm_tagmode[] = {
    {"SINGLE", "Single", "A click marks one slab to dig."},
    {"DRAG", "Drag", "Hold the button and drag to mark a rectangle of slabs."},
    {"REMEMBER", "Remember Last", "Starts in the mode you used last."},
};
static const struct GmChoice gm_possview[] = {
    {"FIRST", "First Person", "Through the creature's eyes."},
    {"THIRD", "Behind", "Just behind the creature."},
    {"THIRD_FAR", "Farther Behind", "Farther back: more of the room in sight."},
    {"THIRD_FARTHEST", "Farthest Behind", "The farthest back, with a dot to aim by."},
};

#define LEVEL GM_CH(gm_level)
#define ADV(L_, K_, T_) {.page = GmP_Advanced, .kind = GmK_Choice, .store = GmS_Cfg, .when = GmW_Live, .label = L_, \
    .key = K_, .def = "OFF", .ch = LEVEL, .tip = T_}

static const struct GmChoice gm_permission[] = {
    {"DEFAULT","Preset","Follow the selected Computer Assist mode."},
    {"MANUAL","Manual","You make this decision."},
    {"RECOMMEND","Recommend","Receive advice and make the decision yourself."},
    {"AUTO","Auto","Let the assistant act on your behalf."},
};
static const struct GmChoice gm_build_paths[] = {
    {"FIRST","First preset","Use the first active preset that considers points."},
    {"AGGRESSIVE","Aggressive",NULL},{"DEFENSIVE","Defensive",NULL},
    {"CONSTRUCTION","Construction",NULL},{"MOVE","Move Only",NULL},
};
#define GM_PERMISSION(S,L,T) {.page=GmP_Assist,.kind=GmK_Choice,.store=GmS_Special,.special=S,.label=L,.ch=GM_CH(gm_permission),.tip=T}

static const struct GmOpt gm_opts[] = {
    {.page=GmP_Assist,.kind=GmK_Head,.label="Current plan"},
    {.page=GmP_Assist,.kind=GmK_Note,.special=GmX_AssistTask,.label="Keeper status"},
    {.page=GmP_Assist,.kind=GmK_Note,.special=GmX_AssistWindow,.label="Attack window"},
    {.page=GmP_Assist,.kind=GmK_Note,.special=GmX_AssistAdvice,.label="Advice"},
    {.page=GmP_Assist,.kind=GmK_Head,.label="Keeper permissions"},
    {.page=GmP_Assist,.kind=GmK_Note,.label="Choose Apply to save. Back discards edits."},
    {.page=GmP_Assist,.kind=GmK_Note,.label="Auto can spend points and slot gems permanently."},
    GM_PERMISSION(GmX_AssistPoints,"Player points","Spend available Pentagram points along the chosen path. Existing points are kept."),
    {.page=GmP_Assist,.kind=GmK_Choice,.store=GmS_Special,.special=GmX_AssistBuild,.label="Pentagram path",
        .ch=GM_CH(gm_build_paths),.tip="This path guides future points across preset changes. Existing upgrades stay in place."},
    GM_PERMISSION(GmX_AssistChampion,"Champion","Auto appoints your first Champion. The real-week restriction applies. Replacements are yours."),
    GM_PERMISSION(GmX_AssistGuard,"Champion care","Support the Champion in battle and bring them back to recover when wounded."),
    GM_PERMISSION(GmX_AssistLibrary,"Library upgrades","Choose the next room or spell level. A manual selection stays pinned through that level."),
    GM_PERMISSION(GmX_AssistWorkshop,"Workshop upgrades","Choose the next trap or door upgrade. Both upgrade switches still apply."),
    GM_PERMISSION(GmX_AssistGems,"Creature gems","Auto permanently slots suitable gems. Protect favourites with !assist lock before you enable it."),
    GM_PERMISSION(GmX_AssistBooks,"Spellbooks","Read reachable research books, choose rewards and inspect revealed Library shelves. Open offers remain yours."),
    GM_PERMISSION(GmX_AssistPuzzles,"Cave puzzles","Use visible clues and solve cave puzzles. Library shelves also need Spellbooks set to Auto."),
    {.page=GmP_Assist,.kind=GmK_Link,.special=GmX_AssistApply,.label="Apply changes",.link=GmP_Assist,
        .tip="Save this Keeper's choices or refresh the current plan."},
    {.page=GmP_Assist,.kind=GmK_Note,.label="Use !assist help in chat to manage locks."},
    /* ---- Game ---- */
    {.page = GmP_Game, .kind = GmK_Head, .label = "Game"},
    {.page = GmP_Game, .kind = GmK_Choice, .store = GmS_Cfg, .when = GmW_Restart, .label = "Language", .key = "LANGUAGE",
        .def = "ENG", .ch = GM_CH(gm_language),
        .tip = "The language of the game's texts, and of the mentor's speech where the game has it."},
    {.page = GmP_Game, .kind = GmK_Toggle, .store = GmS_Cfg, .when = GmW_Live, .label = "Enable Censorship",
        .key = "CENSORSHIP", .def = "FALSE", .ch = GM_CH(gm_bool),
        .tip = "On: the game's gore toned down, as in its censored release - no blood. Off: shown as it was made."},
    {.page = GmP_Game, .kind = GmK_Toggle, .store = GmS_Cfg, .when = GmW_Live, .label = "Enable Delta Time",
        .key = "DELTA_TIME", .def = "TRUE", .ch = GM_CH(gm_bool),
        .tip = "On: the camera, the creatures and their animations move smoothly between the game's turns, at your "
            "screen's frame rate. Off: everything moves in the game's own steps, as in the original game."},
    {.page = GmP_Game, .kind = GmK_Toggle, .store = GmS_Cfg, .when = GmW_Live, .label = "Freeze Game When Not Focused",
        .key = "FREEZE_GAME_ON_FOCUS_LOST", .def = "FALSE", .ch = GM_CH(gm_bool),
        .tip = "On: the game waits while its window isn't the one in front (single player; a world others play in "
            "runs on). Off: it keeps running behind other windows."},
    {.page = GmP_Game, .kind = GmK_Toggle, .store = GmS_Cfg, .when = GmW_World, .label = "Automatically Save Replays",
        .key = "AUTOMATIC_REPLAYS", .def = "TRUE", .ch = GM_CH(gm_bool),
        .tip = "On: each game is recorded in the replays folder, to watch again or to find what went wrong; the oldest "
            "go as new ones come. Off: nothing is recorded."},
    {.page = GmP_Game, .kind = GmK_Slider, .store = GmS_Cfg, .when = GmW_Live, .label = "Max Zoom Distance",
        .key = "MAX_ZOOM_DISTANCE", .def = "60", .lo = 0, .hi = 200, .step = 1,
        .tip = "How far out the camera may zoom (default 60). Higher shows more of the map at once, with everything "
            "smaller; 0 keeps the camera close."},
    {.page = GmP_Game, .kind = GmK_Toggle, .store = GmS_Cfg, .when = GmW_Live, .label = "Extended Camera Tilt",
        .key = "EXTENDED_CAMERA_TILT", .def = "FALSE", .ch = GM_CH(gm_bool),
        .tip = "On: allows tilting the camera much farther than the default, down to just above wall height. "
            "Off: keeps the standard camera tilt limits."},
    {.page = GmP_Game, .kind = GmK_Slider, .store = GmS_Cfg, .when = GmW_Live, .label = "Full Map Max Zoom Distance",
        .key = "FULL_MAP_MAX_ZOOM", .def = "100", .lo = 100, .hi = 200, .step = 1,
        .tip = "How far out the full map may zoom (default 100). 200 shows twice as far across, with every slab "
            "smaller."},
    {.page = GmP_Game, .kind = GmK_Toggle, .store = GmS_Cfg, .when = GmW_Live, .label = "Simpler Far View",
        .key = "SIMPLE_FAR_VIEW", .def = "FALSE", .ch = GM_CH(gm_bool),
        .tip = "On: zoomed out past 100, what lies beyond the old farthest view is drawn a slab at a time, much faster, "
            "a little plainer. Off: every part drawn in full."},
    {.page = GmP_Game, .kind = GmK_Choice, .store = GmS_Cfg, .when = GmW_Live, .label = "Drawing Cores",
        .key = "RENDER_THREADS", .def = "OFF", .ch = GM_CH(gm_cores),
        .tip = "How many of the processor's cores share the view's drawing: Off one, Auto as many as it needs, Full "
            "all of them. Helps most when zoomed far out."},
    {.page = GmP_Game, .kind = GmK_Number, .store = GmS_Cfg, .when = GmW_World, .label = "Gameturns Per Second",
        .key = "TURNS_PER_SECOND", .def = "20", .lo = 1, .hi = 200,
        .tip = "The game's speed: how many turns it plays each second (default 20). Higher makes everything happen "
            "faster. In a world others play in, its host's speed counts."},
    {.page = GmP_Game, .kind = GmK_Head, .label = "Gameplay"},
    {.page = GmP_Game, .kind = GmK_Toggle, .store = GmS_Cfg, .when = GmW_World, .label = "Buy Traps And Doors With Gold",
        .key = "BUY_TRAPS_AND_DOORS", .def = "TRUE", .ch = GM_CH(gm_bool),
        .tip = "On: every trap and door you have unlocked can be placed for its price in gold; the Workshop then builds "
            "its box and an Imp brings it. Off: the Workshop makes boxes ahead and you place the ones it has made, as "
            "in KeeperFX. In a network game the host's choice counts."},
    {.page = GmP_Game, .kind = GmK_Toggle, .store = GmS_Cfg, .when = GmW_Live, .label = "Automatically Enable Flee",
        .key = "FLEE_BUTTON_DEFAULT", .def = "FALSE", .ch = GM_CH(gm_bool),
        .tip = "Sets Flee for new dungeons and your current Endless dungeon. "
            "Wounded creatures retreat to heal. The Information tab changes only this dungeon."},
    {.page = GmP_Game, .kind = GmK_Toggle, .store = GmS_Cfg, .when = GmW_Live, .label = "Automatically Enable Imprison",
        .key = "IMPRISON_BUTTON_DEFAULT", .def = "FALSE", .ch = GM_CH(gm_bool),
        .tip = "Sets Imprison for new dungeons and your current Endless dungeon. "
            "Your creatures knock out enemies for capture. You need a Prison to hold them. "
            "The Information tab changes only this dungeon."},
    {.page = GmP_Game, .kind = GmK_Choice, .store = GmS_Cfg, .when = GmW_World, .label = "Creature Notices",
        .key = "VIRTUE_NOTICES", .def = "TEXT", .ch = GM_CH(gm_virtue),
        .tip = "How you hear of your creatures' virtues, vices, sins, Unfinished Business and Bad Blood. In a network game "
            "the host's choice counts."},
    {.page = GmP_Game, .kind = GmK_Slider, .store = GmS_Cfg, .when = GmW_Live, .label = "Highlight Limit",
        .key = "HIGHLIGHT_LIMIT", .def = "9", .lo = 9, .hi = 100, .step = 1,
        .tip = "Maximum width and height in slabs for rectangular digging highlights (default 9, max 100). CTRL still starts "
            "at 5 or your last adjusted size to prevent accidental huge highlights."},

    {.page = GmP_Game, .kind = GmK_Head, .touch_only = true, .label = "Touch Settings"},
    {.page = GmP_Game, .kind = GmK_Toggle, .touch_only = true, .store = GmS_Cfg, .when = GmW_Live,
        .label = "Show Slap button", .key = "SHOW_SLAP_BUTTON", .def = "TRUE", .ch = GM_CH(gm_bool),
        .tip = "Tap the hand to turn Slap mode on or off. In Slap mode, tap a creature to slap it."},
    {.page = GmP_Game, .kind = GmK_Toggle, .touch_only = true, .store = GmS_Cfg, .when = GmW_Live,
        .label = "Show Go To Heart button", .key = "SHOW_GO_TO_HEART_BUTTON", .def = "TRUE", .ch = GM_CH(gm_bool),
        .tip = "Tap the Heart to move the camera to your Dungeon Heart."},
    {.page = GmP_Game, .kind = GmK_Toggle, .touch_only = true, .store = GmS_Cfg, .when = GmW_Live,
        .label = "Show Possess Champion button", .key = "SHOW_POSSESS_CHAMPION_BUTTON", .def = "TRUE", .ch = GM_CH(gm_bool),
        .tip = "Tap the crown to possess your Champion. You can name a Champion in your Keeper panel."},

    /* ---- Video ---- */
    {.page = GmP_Video, .kind = GmK_Head, .label = "Graphics"},
    {.page = GmP_Video, .kind = GmK_Choice, .store = GmS_Special, .special = GmX_Shadows, .label = "Shadows",
        .ch = GM_CH(gm_shadows), .tip = "The shadows the dungeon's lights cast from creatures and things."},
    {.page = GmP_Video, .kind = GmK_Choice, .store = GmS_Special, .special = GmX_ViewDistance, .label = "View Distance",
        .ch = GM_CH(gm_viewdist), .tip = "How much of the dungeon round the camera is drawn."},
    {.page = GmP_Video, .kind = GmK_Choice, .store = GmS_Special, .special = GmX_ViewType, .label = "View Type",
        .ch = GM_CH(gm_viewtype), .tip = "How the dungeon is seen from above."},
    {.page = GmP_Video, .kind = GmK_Choice, .store = GmS_Special, .special = GmX_WallHeight, .label = "Wall Height",
        .ch = GM_CH(gm_wallheight), .tip = "How tall the walls stand in the 3D view."},
    {.page = GmP_Video, .kind = GmK_Choice, .store = GmS_Special, .special = GmX_Gamma, .label = "Gamma Correction",
        .ch = GM_CH(gm_gamma), .tip = "Brightens the picture's dark tones, for a dark screen or a bright room."},
    {.page = GmP_Video, .kind = GmK_Choice, .store = GmS_Special, .special = GmX_DisplayRes, .label = "Display Resolution",
        .tip = "Goes to the next of the screen modes the game is set to (the launcher's View 1 to 3; Alt+R does the "
            "same in a game). Resolution below sets the first of them."},
    {.page = GmP_Video, .kind = GmK_Head, .label = "Display"},
    {.page = GmP_Video, .kind = GmK_Choice, .store = GmS_Special, .special = GmX_Resolution, .label = "Resolution",
        .tip = "The screen mode of your worlds; a game changes to it at once."},
    {.page = GmP_Video, .kind = GmK_Choice, .store = GmS_Cfg, .when = GmW_Restart, .label = "Rendering Backend",
        .key = "RENDERER", .def = "VULKAN", .ch = GM_CH(gm_renderer), .tip = "How the game draws its picture."},
    {.page = GmP_Video, .kind = GmK_Toggle, .store = GmS_Special, .special = GmX_FpsAuto,
        .label = "Automatically Determine Max FPS", .ch = GM_CH(gm_bool),
        .tip = "On: the game draws as many frames each second as your screen shows (its refresh rate). Off: Max FPS "
            "below is the limit."},
    {.page = GmP_Video, .kind = GmK_Slider, .store = GmS_Special, .special = GmX_FpsMax, .label = "Max FPS",
        .lo = 0, .hi = 360, .step = 1,
        .tip = "The most frames the game draws each second when the automatic choice is off (0 = no limit). Lower "
            "saves power and heat; higher is smoother on a fast screen."},
    {.page = GmP_Video, .kind = GmK_Toggle, .store = GmS_Cfg, .when = GmW_Live, .label = "VSync", .key = "VSYNC",
        .def = "TRUE", .ch = GM_CH(gm_bool),
        .tip = "On: each frame waits for the screen's refresh, so the picture never tears (it can add a little delay). "
            "Off: frames show as soon as they are drawn."},
    {.page = GmP_Video, .kind = GmK_Slider, .store = GmS_Cfg, .when = GmW_Live, .label = "UI Scale", .key = "UI_SCALE",
        .def = "100", .lo = 50, .hi = 300, .step = 5, .unit = "%",
        .tip = "The size of the game's windows, panels and their texts, in percent of their normal size. The 3D view "
            "itself isn't scaled."},
    {.page = GmP_Video, .kind = GmK_Choice, .store = GmS_Cfg, .when = GmW_Restart, .label = "UI Style",
        .key = "WINDOW_STYLE", .def = "MODERN", .ch = GM_CH(gm_uistyle), .tip = "The look of the game's windows and menus."},
    {.page = GmP_Video, .kind = GmK_Link, .label = "Advanced Graphics", .link = GmP_Advanced,
        .tip = "The 3D view's effects: image quality, light and shadow, walls, water and lava, creatures, atmosphere, "
            "and the screen's own effects."},

    /* ---- Advanced Graphics (the launcher's Advanced Graphics, and the rest of its Graphics tab's view options) ---- */
    {.page = GmP_Advanced, .kind = GmK_Note, .label = "OpenGL and Vulkan only. Changes show at once in the view behind."},
    {.page = GmP_Advanced, .kind = GmK_Head, .label = "Image Quality"},
    {.page = GmP_Advanced, .kind = GmK_Toggle, .store = GmS_Cfg, .when = GmW_Live, .label = "Anti-aliasing",
        .key = "ANTI_ALIASING", .def = "FALSE", .ch = GM_CH(gm_bool),
        .tip = "On: the jagged edges of walls and creatures smoothed (FXAA over the 3D view); costs little. Off: sharp, "
            "stepped edges."},
    {.page = GmP_Advanced, .kind = GmK_Choice, .store = GmS_Cfg, .when = GmW_Live, .label = "Supersampling",
        .key = "SUPERSAMPLING", .def = "OFF", .ch = GM_CH(gm_supersampling),
        .tip = "Draws the 3D view larger than the screen, then scales it down: finer, steadier edges, at a large cost."},
    ADV("Sharpen", "SHARPEN", "Sharpens the 3D view after it is scaled down, bringing fine detail back."),
    {.page = GmP_Advanced, .kind = GmK_Head, .label = "Light And Shadow"},
    ADV("Dynamic Lighting", "DYNAMIC_LIGHTING", "Coloured light from torches, lava, fire and spells on the walls and "
        "floors round them; the darkness deeper between the lights."),
    ADV("Ambient Occlusion", "AMBIENT_OCCLUSION", "Shades the corners where the walls meet the floor, so the dungeon's "
        "shapes stand out."),
    ADV("Depth Shadows", "DEPTH_SHADOWS", "Soft shadows at the walls' feet and in gaps, from the walls' true depth."),
    ADV("Soft Shadows", "SOFT_SHADOWS", "Creatures' shadows with soft edges, fading toward their far end."),
    {.page = GmP_Advanced, .kind = GmK_Head, .label = "Walls And Floors"},
    ADV("Relief", "RELIEF", "The walls' and floors' tiles shaded by depth maps (made by an AI), so stone and bricks look "
        "raised."),
    ADV("Rounded Wall Rims", "WALL_RIMS", "The walls' outer edges rounded, catching the light."),
    ADV("Rough Wall Edges", "ROUGH_EDGES", "The walls' edges wavy like worn rock instead of straight."),
    ADV("Wall Sides As Dark Gaps", "DARK_WALL_SIDES", "The walls' sides drawn as soft dark gaps, darker toward their "
        "foot."),
    ADV("Hide The Tile Grid", "HIDE_TILE_GRID", "The seams between the floor's and the walls' tiles blended away."),
    {.page = GmP_Advanced, .kind = GmK_Head, .label = "Water And Lava"},
    {.page = GmP_Advanced, .kind = GmK_Choice, .store = GmS_Cfg, .when = GmW_Live, .label = "Water Surface",
        .key = "WATER_SHADER", .def = "ORIGINAL", .ch = GM_CH(gm_water), .tip = "How water is drawn."},
    ADV("Water Ripples And Glints", "WATER_EFFECTS", "Ripples on water, and glints moving over it."),
    {.page = GmP_Advanced, .kind = GmK_Choice, .store = GmS_Cfg, .when = GmW_Live, .label = "Lava", .key = "LAVA_SHADER",
        .def = "ORIGINAL", .ch = GM_CH(gm_lava), .tip = "How lava is drawn."},
    {.page = GmP_Advanced, .kind = GmK_Choice, .store = GmS_Cfg, .when = GmW_Live, .label = "Ice", .key = "ICE_SHADER",
        .def = "TEXTURED", .ch = GM_CH(gm_ice), .tip = "How the snow biome's ice is drawn."},
    {.page = GmP_Advanced, .kind = GmK_Toggle, .store = GmS_Cfg, .when = GmW_Live, .label = "Ice And Snow Edges",
        .key = "ICE_EDGES", .def = "ON", .ch = GM_CH(gm_iceedges),
        .tip = "On: ice and snow blend out into the floor next to them, up to 3 slabs (with Ice: Textured). Off: they "
            "end at a hard edge."},
    ADV("Heat Shimmer", "HEAT_SHIMMER", "The air over lava wavers."),
    {.page = GmP_Advanced, .kind = GmK_Head, .label = "Creatures And Sprites"},
    {.page = GmP_Advanced, .kind = GmK_Toggle, .store = GmS_Cfg, .when = GmW_Live, .label = "3D Creatures",
        .key = "CREATURE_MODELS", .def = "OFF", .ch = GM_CH(gm_models),
        .tip = "On: creatures that have a 3D model are drawn as it in the dungeon view. Off: all are drawn as the game's "
            "pictures."},
    {.page = GmP_Advanced, .kind = GmK_Choice, .store = GmS_Cfg, .when = GmW_Live, .label = "Sprites",
        .key = "SPRITE_UPSCALING", .def = "ORIGINAL", .ch = GM_CH(gm_sprites),
        .tip = "The pictures creatures and objects are drawn from."},
    {.page = GmP_Advanced, .kind = GmK_Choice, .store = GmS_Cfg, .when = GmW_Live, .label = "Edge Smoothing",
        .key = "EDGE_SMOOTHING", .def = "OFF", .ch = GM_CH(gm_edges),
        .tip = "How the pictures of creatures and objects are filled in where they are drawn enlarged."},
    ADV("Creature Relief", "SPRITE_RELIEF", "Creatures and objects lit by depth maps (made by an AI), so they look "
        "rounded."),
    {.page = GmP_Advanced, .kind = GmK_Head, .label = "Atmosphere"},
    ADV("Particles", "PARTICLES", "Embers off lava, dust where Imps dig, sparks in fights."),
    ADV("Depth Fog", "DEPTH_FOG", "Distant ground fades into the biome's haze."),
    ADV("Volumetric Fog", "VOLUMETRIC_FOG", "Lit mist low over the floors, thicker in graveyards, round portals and "
        "over lava."),
    {.page = GmP_Advanced, .kind = GmK_Head, .label = "Screen Effects"},
    ADV("Bloom", "BLOOM", "Bright things - lava, spells, torches - glow softly."),
    {.page = GmP_Advanced, .kind = GmK_Toggle, .store = GmS_Cfg, .when = GmW_Live, .label = "Colour Grading",
        .key = "COLOUR_GRADING", .def = "FALSE", .ch = GM_CH(gm_bool),
        .tip = "On: each biome gets its own colour mood over the 3D view. Off: the colours as they are."},
    ADV("Vignette", "VIGNETTE", "The 3D view's edges darkened."),
    ADV("Film Grain", "FILM_GRAIN", "A fine moving grain over the 3D view."),
    {.page = GmP_Advanced, .kind = GmK_Head, .label = "Interface"},
    {.page = GmP_Advanced, .kind = GmK_Toggle, .store = GmS_Launcher, .when = GmW_Launcher, .label = "Smoothen Edges",
        .key = "GAME_PARAM_VID_SMOOTH", .def = "FALSE", .ch = GM_CH(gm_bool),
        .tip = "The launcher's Smoothen edges switch (-vidsmooth), kept with the launcher's other settings. This version "
            "of the game no longer uses it: Edge Smoothing above smooths the creatures."},
    {.page = GmP_Advanced, .kind = GmK_Toggle, .store = GmS_Cfg, .when = GmW_Live, .label = "Enable Map Fade Animation",
        .key = "PARCHMENT_MAP_FADE", .def = "TRUE", .ch = GM_CH(gm_bool),
        .tip = "On: the parchment map fades in and out as you open and close it. Off: it shows at once."},
    {.page = GmP_Advanced, .kind = GmK_Slider, .store = GmS_Cfg, .when = GmW_Live, .label = "Creature Flower Size",
        .key = "CREATURE_STATUS_SIZE", .def = "16", .lo = 0, .hi = 64, .step = 1,
        .tip = "The size of the flower over your creatures' heads, that shows their health and level (default 16)."},
    {.page = GmP_Advanced, .kind = GmK_Slider, .store = GmS_Cfg, .when = GmW_Live, .label = "Hand Size",
        .key = "HAND_SIZE", .def = "100", .lo = 25, .hi = 300, .step = 5, .unit = "%",
        .tip = "The size of the Hand of Evil, in percent of its normal size."},
    {.page = GmP_Advanced, .kind = GmK_Slider, .store = GmS_Cfg, .when = GmW_Live, .label = "Ally Hand Size",
        .key = "ALLY_HAND_SIZE", .def = "100", .lo = 25, .hi = 300, .step = 5, .unit = "%",
        .tip = "Adjusts the size of allied Hands on your screen without changing your own."},
    {.page = GmP_Advanced, .kind = GmK_Slider, .store = GmS_Cfg, .when = GmW_Live, .label = "GUI Blink Rate",
        .key = "GUI_BLINK_RATE", .def = "1", .lo = 1, .hi = 60, .step = 1,
        .tip = "How slowly the panel's buttons blink when something calls for you, in game turns (default 1: the "
            "fastest)."},
    {.page = GmP_Advanced, .kind = GmK_Slider, .store = GmS_Cfg, .when = GmW_Live, .label = "Neutral Flash Rate",
        .key = "NEUTRAL_FLASH_RATE", .def = "1", .lo = 1, .hi = 60, .step = 1,
        .tip = "How slowly neutral creatures, rooms and things flash through the keepers' colours, in game turns "
            "(default 1: the fastest)."},

    /* ---- Sound ---- */
    {.page = GmP_Sound, .kind = GmK_Head, .label = "Volume"},
    {.page = GmP_Sound, .kind = GmK_Slider, .store = GmS_Special, .special = GmX_SoundFx, .label = "Sound FX",
        .lo = 0, .hi = 100, .step = 1, .unit = "%", .tip = "The volume of the game's sounds: creatures, rooms, spells."},
    {.page = GmP_Sound, .kind = GmK_Slider, .store = GmS_Special, .special = GmX_Voice, .label = "Voice",
        .lo = 0, .hi = 100, .step = 1, .unit = "%", .tip = "The volume of the mentor's voice."},
    {.page = GmP_Sound, .kind = GmK_Slider, .store = GmS_Special, .special = GmX_Music, .label = "Music",
        .lo = 0, .hi = 100, .step = 1, .unit = "%", .tip = "The volume of the music."},
    {.page = GmP_Sound, .kind = GmK_Head, .label = "Sound"},
    {.page = GmP_Sound, .kind = GmK_Toggle, .store = GmS_Launcher, .when = GmW_Launcher, .label = "Enable Sound",
        .key = "GAME_PARAM_NO_SOUND", .def = "FALSE", .ch = GM_CH(gm_nosound),
        .tip = "On: the game plays its sounds and music. Off: the game starts silent (-nosound)."},
    {.page = GmP_Sound, .kind = GmK_Toggle, .store = GmS_Launcher, .when = GmW_Launcher,
        .label = "Use CD Music Instead Of Local Files", .key = "GAME_PARAM_USE_CD_MUSIC", .def = "FALSE",
        .ch = GM_CH(gm_bool), .tip = "On: the music is played from the game's CD. Off: from the music files in the game's "
            "folder."},
    {.page = GmP_Sound, .kind = GmK_Toggle, .store = GmS_Cfg, .when = GmW_Live, .label = "Mute Audio When Not Focused",
        .key = "MUTE_AUDIO_ON_FOCUS_LOST", .def = "FALSE", .ch = GM_CH(gm_bool),
        .tip = "On: the game goes quiet while its window isn't the one in front. Off: it plays on behind other windows."},
    {.page = GmP_Sound, .kind = GmK_Toggle, .store = GmS_Cfg, .when = GmW_Live, .label = "Pause Music When Game Is Paused",
        .key = "PAUSE_MUSIC_WHEN_GAME_PAUSED", .def = "FALSE", .ch = GM_CH(gm_bool),
        .tip = "On: the music stops while the game is paused (this menu pauses your own world too). Off: it plays on."},
    {.page = GmP_Sound, .kind = GmK_Head, .label = "Atmosphere"},
    {.page = GmP_Sound, .kind = GmK_Toggle, .store = GmS_Cfg, .when = GmW_Live, .label = "Atmospheric Sounds",
        .key = "ATMOSPHERIC_SOUNDS", .def = "TRUE", .ch = GM_CH(gm_bool),
        .tip = "On: the dungeon's own sounds now and then - drips, distant rumbles, the wind. Off: none."},
    {.page = GmP_Sound, .kind = GmK_Choice, .store = GmS_Cfg, .when = GmW_Live, .label = "Frequency",
        .key = "ATMOS_FREQUENCY", .def = "MEDIUM", .ch = GM_CH(gm_atmos_freq),
        .tip = "How often the atmospheric sounds play."},
    {.page = GmP_Sound, .kind = GmK_Choice, .store = GmS_Cfg, .when = GmW_Live, .label = "Volume", .key = "ATMOS_VOLUME",
        .def = "MEDIUM", .ch = GM_CH(gm_atmos_vol), .tip = "How loud the atmospheric sounds are."},

    /* ---- Mouse & Keyboard ---- */
    {.page = GmP_Input, .kind = GmK_Head, .label = "Mouse"},
    {.page = GmP_Input, .kind = GmK_Slider, .store = GmS_Cfg, .when = GmW_Live, .label = "Mouse Sensitivity",
        .key = "POINTER_SENSITIVITY", .def = "0", .lo = 0, .hi = 500, .step = 5, .unit = "%",
        .tip = "How fast the pointer moves, in percent. System (all the way left): as your system moves it."},
    {.page = GmP_Input, .kind = GmK_Slider, .store = GmS_Special, .special = GmX_PossSens,
        .label = "Possessed Sensitivity", .lo = 1, .hi = 8, .step = 1,
        .tip = "How fast the camera turns with the mouse while you possess a creature (default 7)."},
    {.page = GmP_Input, .kind = GmK_Toggle, .store = GmS_Special, .special = GmX_Invert, .label = "Invert Mouse",
        .ch = GM_CH(gm_bool), .tip = "On: in a possessed creature, the mouse moved up looks down, as a flight stick. "
            "Off: up looks up."},
    {.page = GmP_Input, .kind = GmK_Choice, .store = GmS_Cfg, .when = GmW_Live, .label = "Zoom Towards Cursor",
        .key = "ZOOM_TO_MOUSE", .def = "WHEEL", .ch = GM_CH(gm_zoommouse), .tip = "Where the view zooms to."},
    {.page = GmP_Input, .kind = GmK_Choice, .store = GmS_Cfg, .when = GmW_Live, .label = "Rotate Around Cursor",
        .key = "ROTATE_AROUND_MOUSE", .def = "OFF", .ch = GM_CH(gm_rotatemouse), .tip = "What the view turns round."},
    {.page = GmP_Input, .kind = GmK_Choice, .store = GmS_Cfg, .when = GmW_Live, .label = "Default Tag Mode",
        .key = "DEFAULT_TAG_MODE", .def = "SINGLE", .ch = GM_CH(gm_tagmode),
        .tip = "How the Hand marks slabs for your Imps to dig when a world starts."},
    {.page = GmP_Input, .kind = GmK_Toggle, .store = GmS_Cfg, .when = GmW_Live, .label = "Tag Mode Toggle (Right-click)",
        .key = "TAG_MODE_TOGGLING", .def = "FALSE", .ch = GM_CH(gm_bool),
        .tip = "On: a right-click while marking slabs switches between Single and Drag. Off: it doesn't."},
    {.page = GmP_Input, .kind = GmK_Toggle, .store = GmS_Cfg, .when = GmW_Live, .label = "Relative Mouse Mode",
        .key = "RELATIVE_MOUSE_MODE", .def = "TRUE", .ch = GM_CH(gm_bool),
        .tip = "On: the game reads the mouse's own movement (smoother, and it can't slip out of the window). Off: it "
            "follows the system's pointer."},
    {.page = GmP_Input, .kind = GmK_Toggle, .store = GmS_Launcher, .when = GmW_Launcher,
        .label = "Unlock Cursor From Game Window", .key = "GAME_PARAM_ALT_INPUT", .def = "FALSE", .ch = GM_CH(gm_bool),
        .tip = "On: the game starts with its pointer free to leave the window (-altinput). Off: it starts held in it."},
    {.page = GmP_Input, .kind = GmK_Toggle, .store = GmS_Cfg, .when = GmW_Live, .label = "Lock Cursor To The Game Window",
        .key = "CAPTURE_CURSOR", .def = "TRUE", .ch = GM_CH(gm_bool),
        .tip = "On: the pointer can't leave the game's window while you play. Off: it can."},
    {.page = GmP_Input, .kind = GmK_Toggle, .store = GmS_Cfg, .when = GmW_Live,
        .label = "Unlock Cursor When Game Is Paused", .key = "UNLOCK_CURSOR_WHEN_GAME_PAUSED", .def = "TRUE",
        .ch = GM_CH(gm_bool), .tip = "On: the pointer is free to leave the window while the game is paused. Off: it "
            "stays held."},
    {.page = GmP_Input, .kind = GmK_Toggle, .store = GmS_Cfg, .when = GmW_Live, .label = "Lock Cursor In Possession",
        .key = "LOCK_CURSOR_IN_POSSESSION", .def = "TRUE", .ch = GM_CH(gm_bool),
        .tip = "On: in a possessed creature the pointer is held in the window, the mouse turning the view. Off: it "
            "isn't held."},
    {.page = GmP_Input, .kind = GmK_Choice, .store = GmS_Cfg, .when = GmW_Live, .label = "Possession View",
        .key = "POSSESSION_VIEW", .def = "FIRST", .ch = GM_CH(gm_possview),
        .tip = "The view a Possession starts in; C goes round them while you possess."},
    {.page = GmP_Input, .kind = GmK_Toggle, .store = GmS_Cfg, .when = GmW_Live, .label = "Screen Edge Camera Panning",
        .key = "CURSOR_EDGE_CAMERA_PANNING", .def = "TRUE", .ch = GM_CH(gm_bool),
        .tip = "On: the view moves when the pointer touches the screen's edge. Off: only the keys move it."},
    {.page = GmP_Input, .kind = GmK_Head, .label = "Keyboard"},
    {.page = GmP_Input, .kind = GmK_Link, .label = "Define Keys", .link = GmP_Keys,
        .tip = "The keys for every action: click one, then press the key (or a mouse button) for it."},
};
#define GM_OPTS ((int)(sizeof(gm_opts) / sizeof(gm_opts[0])))

static const char *gm_page_title(int page)
{
    switch (page)
    {
    case GmP_Menu: return "Game Menu";
    case GmP_Options: return "Options";
    case GmP_Game: return "Game";
    case GmP_Video: return "Video";
    case GmP_Advanced: return "Advanced Graphics";
    case GmP_Sound: return "Sound";
    case GmP_Input: return "Mouse & Keyboard";
    case GmP_Keys: return "Define Keys";
    case GmP_SaveGame: return "Save Game";
    case GmP_Assist: return "Computer Assist";
    case GmP_LoadGame: return "Load Game";
    default: return "";
    }
}

static int gm_page_parent(int page, TbBool front)
{
    switch (page)
    {
    case GmP_Advanced: return GmP_Video;
    case GmP_Keys: return GmP_Input;
    case GmP_Game: case GmP_Video: case GmP_Sound: case GmP_Input: case GmP_Assist: return GmP_Options;
    case GmP_Options: return front ? GmP_None : GmP_Menu;
    case GmP_SaveGame: case GmP_LoadGame: return GmP_Menu;
    default: return GmP_None;
    }
}

/******************************************************************************/
/* The state */

#define GM_VAL 48
#define GM_ROWS 96
#define GM_HITS 192
#define GM_RES_N 72
#define GM_BTNS 12

struct GmR {
    float x0, y0, x1, y1;
};
enum GmHitKind { GmH_None = 0, GmH_Button, GmH_Row, GmH_Left, GmH_Right, GmH_Value, GmH_Track, GmH_Box, GmH_Link,
    GmH_Key, GmH_Back, GmH_Bar, GmH_Assist, GmH_Slot };
enum GmButton { GmB_None = 0, GmB_Resume, GmB_Options, GmB_QuitMenu, GmB_QuitDesktop, GmB_Online, GmB_Game, GmB_Video,
    GmB_Sound, GmB_Input, GmB_Back, GmB_SaveGame, GmB_LoadGame, GmB_PassToggle, GmB_PassField, GmB_Assist };
struct GmHit {
    struct GmR r;
    unsigned char kind;
    short opt;   /* the option (gm_opts), or -1 */
    short arg;   /* a button (GmB_*), a key (Define Keys) */
};
struct GmRow {
    short opt;   /* the option, or -1: a key of Define Keys */
    short key;   /* that key's id */
    float h;
};
struct GmAct {
    unsigned short action;
    long p1, p2;
};

static struct {
    int page;                       /* GmP_None: closed */
    TbBool front;                   /* the main menu's Options (no game) */
    TbBool paused_by_us;            /* the Game Menu paused single player's world: it ends the pause */
    TbBool unpause_due;
    /* the layout (gm_layout, every frame) */
    float u;
    int sw, sh;
    TbBool compact, button_page;
    struct GmR safe, win, list, bar, back;
    int nrows;
    struct GmRow rows[GM_ROWS];
    int first[GmP_Count];           /* each page's first row shown */
    int shown, max_first;
    int nhit;
    struct GmHit hit[GM_HITS];
    int nbtn;
    int btn[GM_BTNS];
    struct GmR btn_r[GM_BTNS];
    TbBool assist;                  /* the Computer Assist row shown (the Game Menu's page in a game) */
    struct GmR assist_head, assist_r[COMPUTER_ASSIST_TYPES_COUNT];
    int assist_want1;   /* the kind picked (1..4) that the world hasn't taken yet (a paused world: when it runs), or 0 */
    /* the input */
    TbBool was_down;
    struct GmHit press;
    int drag_opt;                   /* a slider dragged (-1: none) */
    TbBool bar_drag, bar_moved;
    float grab_y;
    int grab_first;
    int hot_opt, hot_key;           /* the row the pointer is on (its tooltip) */
    unsigned long hot_since;
    float hot_y0, hot_y1;
    int typing;                     /* a number being typed (-1: none) */
    char typed[8];
    int sl_edit;                    /* Save Game: the slot whose name is being typed (-1: none) */
    char sl_text[SAVE_TEXTNAME_LEN];
    TbBool pw_edit;                 /* the Online password being typed */
    char pw_text[WORLD_ONLINE_PASSWORD_MAX + 1];
    TbBool defining;                /* Define Keys: waiting for the key */
    int defining_key;
    /* the values (keeperfx.cfg's and the launcher's, as their files have them) */
    char val[sizeof(gm_opts) / sizeof(gm_opts[0])][GM_VAL];
    char was[sizeof(gm_opts) / sizeof(gm_opts[0])][GM_VAL];
    TbBool dirty[sizeof(gm_opts) / sizeof(gm_opts[0])];
    char ingame_res[96];
    char fps[32];
    int nres;
    char res_value[GM_RES_N][24];
    char res_label[GM_RES_N][96];
    /* the packets a setting sends (a user preference, the view), one a turn */
    int nact;
    struct GmAct act[10];
} gm = {.page = GmP_None, .drag_opt = -1, .hot_opt = -1, .hot_key = -1, .typing = -1, .sl_edit = -1};

static struct UmHost gm_host, gm_tip_host;
static void gm_pw_edit(void);
static void gm_pw_done(TbBool keep);

/******************************************************************************/
/* The values */

static TbBool gm_eq(const char *a, const char *b)
{
    if ((a == NULL) || (b == NULL))
        return false;
    for (; (*a != '\0') && (*b != '\0'); a++, b++)
        if (toupper((unsigned char)*a) != toupper((unsigned char)*b))
            return false;
    return (*a == '\0') && (*b == '\0');
}

/** 1 true, 0 false, -1 neither (a setting's TRUE/ON/YES/1 or FALSE/OFF/NO/0). */
static int gm_truth(const char *s)
{
    if (gm_eq(s, "TRUE") || gm_eq(s, "ON") || gm_eq(s, "YES") || gm_eq(s, "1"))
        return 1;
    if (gm_eq(s, "FALSE") || gm_eq(s, "OFF") || gm_eq(s, "NO") || gm_eq(s, "0"))
        return 0;
    return -1;
}

static TbBool gm_in_game(void)
{
    return !gm.front && !netstate_dedicated();
}

static const char *gm_assist_off(void);
#include "world_assist_menu.inc"

/** A packet for this machine's user at the next turn (one a turn: the local packet holds one action). */
static void gm_queue(unsigned short action, long p1, long p2)
{
    if (!gm_in_game())
        return;
    const TbBool keyed = (action == PckA_SetUserPref || action == PckA_WorldSetTendency);
    for (int i = 0; i < gm.nact; i++)
    {
        if (gm.act[i].action == action && (!keyed || gm.act[i].p1 == p1))
        {
            gm.act[i].p1 = p1;
            gm.act[i].p2 = p2;
            return;
        }
    }
    if (gm.nact < (int)(sizeof(gm.act) / sizeof(gm.act[0])))
    {
        gm.act[gm.nact].action = action;
        gm.act[gm.nact].p1 = p1;
        gm.act[gm.nact].p2 = p2;
        gm.nact++;
    }
}

static void gm_queue_tick(void)
{
    if (gm.nact <= 0)
        return;
    if (gm.front)
    {
        gm.nact = 0;
        return;
    }
    struct Packet *pckt = get_local_packet();
    if ((pckt == NULL) || (pckt->action != PckA_None))
        return;
    set_packet_action(pckt, gm.act[0].action, gm.act[0].p1, gm.act[0].p2, 0, 0);
    SYNCLOG("Options: packet %d (%ld, %ld) sent", (int)gm.act[0].action, gm.act[0].p1, gm.act[0].p2);
    gm.nact--;
    memmove(&gm.act[0], &gm.act[1], sizeof(gm.act[0]) * (size_t)gm.nact);
}

/** One of this user's preferences (the game's logic keeps them per user: a world's server too). */
static void gm_pref(int pref, long value)
{
    if (!gm_in_game())
        return;
    if (observer_is_active())
    {
        local_observer_user_state.prefs[pref] = value;
        return;
    }
    gm_queue(PckA_SetUserPref, pref, value);
}

static int gm_vol_get(long v)
{
    return (make_audio_slider_linear((int)v) * 100 + 127) / 255;
}

static long gm_vol_set(int percent)
{
    return make_audio_slider_nonlinear(percent * 255 / 100);
}

static TbBool gm_fps_auto(void)
{
    return (strncmp(gm.fps, "AUTO", 4) == 0) || (strncmp(gm.fps, "auto", 4) == 0);
}

static int gm_fps_value(void)
{
    const char *p = gm.fps;
    if (gm_fps_auto())
    {
        p += 4;
        while (*p == ' ')
            p++;
        return (*p != '\0') ? atoi(p) : 60;
    }
    return atoi(p);
}

static void gm_fps_set(TbBool autof, int fps, TbBool final)
{
    snprintf(gm.fps, sizeof(gm.fps), "%s%d", autof ? "AUTO " : "", max(0, fps));
    config_keeperfx_apply("FRAMES_PER_SECOND", gm.fps);
    fps_limit_main = start_params.num_fps_draw_main;
    fps_limit_secondary = start_params.num_fps_draw_secondary;
    if (final)
        config_file_store(CfgF_Main, "FRAMES_PER_SECOND", gm.fps);
}

/** INGAME_RES's first mode (the launcher's View 1). */
static void gm_res_first(char *out, size_t len)
{
    const char *p = gm.ingame_res;
    while (*p == ' ')
        p++;
    size_t n = 0;
    while ((p[n] != '\0') && (p[n] != ' ') && (n + 1 < len))
    {
        out[n] = p[n];
        n++;
    }
    out[n] = '\0';
}

static void gm_res_add(const char *value, const char *label)
{
    if (gm.nres >= GM_RES_N)
        return;
    for (int i = 0; i < gm.nres; i++)
        if (gm_eq(gm.res_value[i], value))
            return;
    snprintf(gm.res_value[gm.nres], sizeof(gm.res_value[0]), "%s", value);
    snprintf(gm.res_label[gm.nres], sizeof(gm.res_label[0]), "%s", label);
    gm.nres++;
}

/** A screen mode as the player reads it: "1920x1080w32" -> "1920x1080, Windowed", "...x32" -> "..., Fullscreen". */
static void gm_mode_label(const char *v, char *out, size_t len)
{
    int w = 0, h = 0;
    char kind = '\0';
    if (gm_eq(v, "DESKTOP"))
        snprintf(out, len, "%s", world_text("Match Desktop"));
    else if (gm_eq(v, "DESKTOP_FULL"))
        snprintf(out, len, "%s", world_text("Fullscreen (Match Desktop)"));
    else if ((sscanf(v, "%dx%d%c", &w, &h, &kind) == 3) && (w > 0) && (h > 0) && ((kind == 'w') || (kind == 'W')))
        snprintf(out, len, world_text("%dx%d, Windowed"), w, h);
    else if ((w > 0) && (h > 0) && ((kind == 'x') || (kind == 'X')))
        snprintf(out, len, world_text("%dx%d, Fullscreen"), w, h);
    else
        snprintf(out, len, "%s", v);
}

/** The screen modes Resolution goes through: the desktop's two, then each of the display's sizes in fullscreen and in
 *  a window (the launcher's list), and the current one if it isn't among them. */
/* The screen's modes, asked once a run: the first asking takes Windows about 260 ms (2026-12-09, the user: "There is
   lag opening and exiting the Game Menu": its first opening stood still that long). The game asks behind its start's
   loading screen: world_game_menu_prewarm. */
static struct {
    TbBool have;
    int n;
    int w[GM_RES_N], h[GM_RES_N];
} gm_modes;

static void gm_modes_fetch(void)
{
    if (gm_modes.have)
        return;
    gm_modes.have = true;
    int count = 0;
    const TbClockMSec asked_at = LbTimerClock();
    const SDL_DisplayID did = SDL_GetPrimaryDisplay();
    SDL_DisplayMode **modes = (did != 0) ? SDL_GetFullscreenDisplayModes(did, &count) : NULL;
    for (int i = 0; (modes != NULL) && (i < count) && (gm_modes.n < GM_RES_N); i++)
    {
        if (modes[i] == NULL)
            continue;
        gm_modes.w[gm_modes.n] = modes[i]->w;
        gm_modes.h[gm_modes.n] = modes[i]->h;
        gm_modes.n++;
    }
    if (modes != NULL)
        SDL_free(modes);
    SYNCLOG("Options: the screen's modes asked, %d in %ld ms", gm_modes.n, (long)(LbTimerClock() - asked_at));
}

void world_game_menu_prewarm(void)
{
    gm_modes_fetch();
}

static void gm_res_list(void)
{
    gm.nres = 0;
    gm_res_add("DESKTOP", world_text("Match Desktop"));
    gm_res_add("DESKTOP_FULL", world_text("Fullscreen (Match Desktop)"));
    gm_modes_fetch();
    for (int i = 0; i < gm_modes.n; i++)
    {
        char v[24], l[96];
        snprintf(v, sizeof(v), "%dx%dx32", gm_modes.w[i], gm_modes.h[i]);
        snprintf(l, sizeof(l), world_text("%dx%d, Fullscreen"), gm_modes.w[i], gm_modes.h[i]);
        gm_res_add(v, l);
        snprintf(v, sizeof(v), "%dx%dw32", gm_modes.w[i], gm_modes.h[i]);
        snprintf(l, sizeof(l), world_text("%dx%d, Windowed"), gm_modes.w[i], gm_modes.h[i]);
        gm_res_add(v, l);
    }
    char cur[24];
    gm_res_first(cur, sizeof(cur));
    if (cur[0] == '\0')
        return;
    for (int i = 0; i < gm.nres; i++)
        if (gm_eq(gm.res_value[i], cur))
            return;
    char l[96];
    gm_mode_label(cur, l, sizeof(l));
    gm_res_add(cur, l);
}

static int gm_res_current(void)
{
    char cur[24];
    gm_res_first(cur, sizeof(cur));
    for (int i = 0; i < gm.nres; i++)
        if (gm_eq(gm.res_value[i], cur))
            return i;
    return 0;
}

static void gm_res_set(int idx)
{
    if ((idx < 0) || (idx >= gm.nres))
        return;
    /* the first mode replaced, the launcher's View 2 and 3 kept */
    const char *rest = gm.ingame_res;
    while (*rest == ' ')
        rest++;
    while ((*rest != '\0') && (*rest != ' '))
        rest++;
    char next[sizeof(gm.ingame_res)];
    snprintf(next, sizeof(next), "%s%s", gm.res_value[idx], rest);
    snprintf(gm.ingame_res, sizeof(gm.ingame_res), "%s", next);
    config_file_store(CfgF_Main, "INGAME_RES", gm.ingame_res);
    SYNCLOG("Options: INGAME_RES = %s", gm.ingame_res);
    const TbScreenMode mode = LbRegisterVideoModeString(gm.res_value[idx]);
    if (mode <= Lb_SCREEN_MODE_INVALID)
    {
        WARNLOG("Options: the mode \"%s\" isn't known", gm.res_value[idx]);
        return;
    }
    /* the game's list of screen modes (the main menu's own mode is another: a world starts in this one) */
    config_keeperfx_apply("INGAME_RES", gm.ingame_res);
    settings.switching_vidmodes_index = 0;
    if (!gm_in_game())
    {
        save_settings();
        return;
    }
    if (reenter_video_mode() != Lb_SCREEN_MODE_INVALID)
    {
        reinit_all_menus();
        save_settings();
    }
}

static void gm_values_load(void)
{
    for (int i = 0; i < GM_OPTS; i++)
    {
        const struct GmOpt *o = &gm_opts[i];
        if (o->touch_only && !world_touch_enabled())
            continue;
        gm.dirty[i] = false;
        gm.val[i][0] = '\0';
        if (((o->store == GmS_Cfg) || (o->store == GmS_Launcher)) && (o->key != NULL))
        {
            if (!config_file_get(o->store, o->key, gm.val[i], GM_VAL))
                snprintf(gm.val[i], GM_VAL, "%s", (o->def != NULL) ? o->def : "");
        }
        memcpy(gm.was[i], gm.val[i], GM_VAL);
    }
    if (!config_file_get(CfgF_Main, "INGAME_RES", gm.ingame_res, sizeof(gm.ingame_res)))
        snprintf(gm.ingame_res, sizeof(gm.ingame_res), "DESKTOP");
    if (!config_file_get(CfgF_Main, "FRAMES_PER_SECOND", gm.fps, sizeof(gm.fps)))
        snprintf(gm.fps, sizeof(gm.fps), "AUTO 60");
    gm_res_list();
}

/** A choice's or a toggle's index (the default's when the file has something else). */
static int gm_choice_of(const struct GmOpt *o, const char *v)
{
    for (int k = 0; k < o->nch; k++)
        if (gm_eq(v, o->ch[k].value))
            return k;
    const int t = gm_truth(v);
    if (t >= 0)
        for (int k = 0; k < o->nch; k++)
            if (gm_truth(o->ch[k].value) == t)
                return k;
    for (int k = 0; k < o->nch; k++)
        if (gm_eq(o->def, o->ch[k].value))
            return k;
    return 0;
}

static int gm_special_get(int sp)
{
    switch (sp)
    {
    /* (4 until a settings file is read, which clamps it to 0-3: the engine's High) */
    case GmX_Shadows: return min(3, (int)settings.video_shadows);
    case GmX_ViewDistance: return settings.view_distance;
    case GmX_ViewType: return settings.video_rotate_mode;
    case GmX_WallHeight: return settings.video_cluedo_mode;
    case GmX_Gamma: return settings.gamma_correction;
    case GmX_DisplayRes: return settings.switching_vidmodes_index;
    case GmX_Resolution: return gm_res_current();
    case GmX_FpsAuto: return gm_fps_auto() ? 1 : 0;
    case GmX_FpsMax: return gm_fps_value();
    case GmX_SoundFx: return gm_vol_get(settings.sound_volume);
    case GmX_Voice: return gm_vol_get(settings.mentor_volume);
    case GmX_Music: return gm_vol_get(settings.music_volume);
    case GmX_PossSens: return settings.first_person_move_sensitivity + 1;
    case GmX_Invert: return settings.first_person_move_invert ? 1 : 0;
    default: return 0;
    }
}

/** The option's value as an index (a toggle, a choice) or a number (a slider, a number). */
static int gm_get(int i)
{
    const struct GmOpt *o = &gm_opts[i];
    if (o->special>=GmX_AssistPoints && o->special<=GmX_AssistBuild)
        return gm_plan.selection[o->special-GmX_AssistPoints];
    if (o->store == GmS_Special)
        return gm_special_get(o->special);
    if ((o->kind == GmK_Toggle) || (o->kind == GmK_Choice))
        return gm_choice_of(o, gm.val[i]);
    return atoi(gm.val[i]);
}

static void gm_special_set(int sp, int v, TbBool final)
{
    switch (sp)
    {
    case GmX_Shadows:
        settings.video_shadows = (unsigned char)v;
        video_shadows = (char)v;
        break;
    case GmX_ViewDistance:
        settings.view_distance = (unsigned char)v;
        video_view_distance_level = (char)v;
        break;
    case GmX_ViewType:
        settings.video_rotate_mode = (unsigned char)v;
        if (gm_in_game())
        {
            if (observer_is_active())
                observer_set_view_mode(settings.video_rotate_mode);
            else
            {
                TbBool front_view;
                TbBool wibble = get_local_user_state()->prefs[UPref_Wibble] != 0;
                rotate_mode_to_dungeon_view(settings.video_rotate_mode, &front_view, &wibble);
                gm_queue(PckA_SwitchView, front_view, wibble);
            }
        }
        break;
    case GmX_WallHeight:
        settings.video_cluedo_mode = (unsigned char)v;
        video_cluedo_mode = (char)v;
        gm_pref(UPref_WallHeight, v);
        break;
    case GmX_Gamma:
        video_gamma_correction = v;
        if (gm_in_game())
            set_gamma((char)v, 1);
        else
            settings.gamma_correction = (unsigned char)v; /* (the main menu has its own palette; its background world
                                                             keeps the default gamma: main.cpp setup_game) */
        break;
    case GmX_DisplayRes:
        if (gm_in_game())
            switch_to_next_video_mode_wrapper();
        break;
    case GmX_Resolution:
        gm_res_set(v);
        break;
    case GmX_FpsAuto:
        gm_fps_set(v != 0, gm_fps_value(), final);
        break;
    case GmX_FpsMax:
        gm_fps_set(gm_fps_auto(), v, final);
        break;
    case GmX_SoundFx:
        settings.sound_volume = (unsigned char)gm_vol_set(v);
        SetSoundMasterVolume(settings.sound_volume);
        if (final)
            do_sound_menu_click();
        break;
    case GmX_Voice:
        settings.mentor_volume = gm_vol_set(v);
        break;
    case GmX_Music:
        settings.music_volume = (unsigned char)gm_vol_set(v);
        set_music_volume(settings.music_volume);
        break;
    case GmX_PossSens:
        settings.first_person_move_sensitivity = (unsigned char)max(0, v - 1);
        break;
    case GmX_Invert:
        settings.first_person_move_invert = (unsigned char)(v != 0);
        break;
    default:
        break;
    }
    if (final && (sp != GmX_FpsAuto) && (sp != GmX_FpsMax) && (sp != GmX_Resolution))
        save_settings();
}

/** A live keeperfx.cfg setting applied as at startup, and what else has to follow it. */
static void gm_cfg_apply(int i, TbBool final)
{
    const struct GmOpt *o = &gm_opts[i];
    if ((o->store != GmS_Cfg) || (o->when != GmW_Live) || (o->key == NULL))
        return;
    const char *k = o->key;
    if ((strcmp(k, "UI_SCALE") == 0) && !final && gm_in_game())
        return; /* (in a game the UI's sizes are worked out again when the slider is let go) */
    config_keeperfx_apply(k, gm.val[i]);
    if (strcmp(k, "POINTER_SENSITIVITY") == 0)
        LbMouseChangeMoveRatio(base_mouse_sensitivity, base_mouse_sensitivity);
    else if (strcmp(k, "UI_SCALE") == 0)
    {
        if (gm_in_game())
        {
            update_screen_mode_data(MyScreenWidth / pixel_size, MyScreenHeight / pixel_size);
            reinit_all_menus();
        }
    } else if (strcmp(k, "CENSORSHIP") == 0)
        gm_pref(UPref_Censorship, local_censorship_enabled());
    else if (strcmp(k, "IMPRISON_BUTTON_DEFAULT") == 0 || strcmp(k, "FLEE_BUTTON_DEFAULT") == 0)
    {
        /* Set only the edited option. The other Information button may
           differ from its startup default, even while this menu is open. */
        if (final && gm_in_game() && world_mode_active() && !observer_is_active())
        {
            const TbBool imprison = strcmp(k, "IMPRISON_BUTTON_DEFAULT") == 0;
            gm_queue(PckA_WorldSetTendency, imprison ? CrTend_Imprison : CrTend_Flee,
                imprison ? IMPRISON_BUTTON_DEFAULT : FLEE_BUTTON_DEFAULT);
        }
    }
    else if (strcmp(k, "MAX_ZOOM_DISTANCE") == 0)
    {
        if (final)
        {
            gm_pref(UPref_MaxZoomIso, zoom_distance_setting);
            gm_pref(UPref_MaxZoomFrontview, frontview_zoom_distance_setting);
        }
    } else if (strcmp(k, "EXTENDED_CAMERA_TILT") == 0)
        gm_pref(UPref_ExtendedCameraTilt, extended_camera_tilt ? 1 : 0);
    else if (strcmp(k, "PARCHMENT_MAP_FADE") == 0)
        gm_pref(UPref_MapFade, min((int)get_parchment_map_fade_turns(), PARCHMENT_MAP_FADE_MAX_TURNS));
}

static void gm_after_set(int i, TbBool final)
{
    const struct GmOpt *o = &gm_opts[i];
    gm_cfg_apply(i, final);
    if (!final)
    {
        gm.dirty[i] = true;
        return;
    }
    gm.dirty[i] = false;
    if (o->key != NULL)
    {
        config_file_store(o->store, o->key, gm.val[i]);
        SYNCLOG("Options: %s = %s%s", o->key, gm.val[i], (o->when == GmW_Live) ? "" : (o->when == GmW_World) ?
            " (the next world)" : " (after a restart)");
    }
}

static void gm_set_index(int i, int idx, TbBool final)
{
    const struct GmOpt *o = &gm_opts[i];
    if (o->store == GmS_Special)
    {
        if (o->special>=GmX_AssistPoints && o->special<=GmX_AssistBuild)
        {
            if (gm_plan.ready && idx>=0 && idx<o->nch)
            {
                gm_plan.selection[o->special-GmX_AssistPoints]=idx;
                gm_plan.dirty=true;
            }
            return;
        }
        gm_special_set(o->special, idx, final);
        SYNCLOG("Options: %s = %d", o->label, idx);
        return;
    }
    if ((idx < 0) || (idx >= o->nch))
        return;
    snprintf(gm.val[i], GM_VAL, "%s", o->ch[idx].value);
    gm_after_set(i, final);
}

static void gm_set_int(int i, int v, TbBool final)
{
    const struct GmOpt *o = &gm_opts[i];
    if (o->hi > o->lo)
    {
        v = max((int)o->lo, min((int)o->hi, v));
        if (o->step > 1)
            v = o->lo + ((v - o->lo + o->step / 2) / o->step) * o->step;
    }
    if (o->store == GmS_Special)
    {
        gm_special_set(o->special, v, final);
        if (final)
            SYNCLOG("Options: %s = %d", o->label, v);
        return;
    }
    snprintf(gm.val[i], GM_VAL, "%d", v);
    gm_after_set(i, final);
}

/** Anything still unwritten (a slider being dragged as the page closes). */
static void gm_flush(void)
{
    for (int i = 0; i < GM_OPTS; i++)
        if (gm.dirty[i])
            gm_after_set(i, true);
    if (gm.drag_opt >= 0)
    {
        if (gm_opts[gm.drag_opt].store == GmS_Special)
            gm_special_set(gm_opts[gm.drag_opt].special, gm_get(gm.drag_opt), true);
        gm.drag_opt = -1;
    }
}

/** Why the option can't be changed now (NULL: it can). */
static const char *gm_off_reason(int i)
{
    const struct GmOpt *o = &gm_opts[i];
    if (o->page==GmP_Assist && o->kind==GmK_Choice && !gm_plan.ready)
        return "Waiting for this Keeper's current permissions.";
    if ((o->special == GmX_DisplayRes) && !gm_in_game())
        return "In a game only: it switches the game's screen modes.";
    if ((o->special == GmX_WallHeight) && gm_in_game() && (get_local_view_type() == PVT_DungeonTop) &&
        (get_local_user_state()->prefs[UPref_FrontView] != 0))
        return "Not in the front view: its walls are always low.";
    return NULL;
}

/** The option needs a restart, or the next world, and was changed since the Options opened. */
static TbBool gm_pending(int i)
{
    const struct GmOpt *o = &gm_opts[i];
    if ((o->when != GmW_Restart) && (o->when != GmW_Launcher))
        return false;
    return !gm_eq(gm.val[i], gm.was[i]);
}

static const char *gm_choice_label(const struct GmOpt *o, int index)
{
    /* The lobby's "Full" means no places left. Here it means all CPU cores. */
    if (o->ch == gm_cores && index == 2 && install_info.lang_id != Lang_English && install_info.lang_id != Lang_Unset)
        return world_text("All cores");
    return world_text(o->ch[index].label);
}

static const char *gm_value_text(int i, char *buf, size_t len)
{
    const struct GmOpt *o = &gm_opts[i];
    const int v = gm_get(i);
    if (o->page==GmP_Assist && !gm_plan.ready) return "...";
    if (o->special>=GmX_AssistPoints && o->special<GmX_AssistBuild && !v && gm_plan.mode>=0)
    {
        const int policy=world_assist_default(gm_plan.mode,o->special-GmX_AssistPoints);
        snprintf(buf, len, world_text("Preset (%s)"), policy == 2 ? world_text("Advice") : world_text(gm_permission[policy].label));
        return buf;
    }
    switch (o->special)
    {
    case GmX_DisplayRes:
        if (!gm_in_game())
            return "-";
        gm_mode_label(get_vidmode_name(LbScreenActiveMode()), buf, len);
        return buf;
    case GmX_Resolution:
        return ((v >= 0) && (v < gm.nres)) ? gm.res_label[v] : "-";
    case GmX_FpsMax:
        if (v <= 0)
            return world_text("No Limit");
        snprintf(buf, len, "%d", v);
        return buf;
    default:
        break;
    }
    if ((o->kind == GmK_Toggle) || (o->kind == GmK_Choice))
        return ((v >= 0) && (v < o->nch)) ? gm_choice_label(o, v) : "-";
    if ((v == 0) && (o->key != NULL) && (strcmp(o->key, "POINTER_SENSITIVITY") == 0))
        return world_text("System");
    snprintf(buf, len, "%d%s", v, (o->unit != NULL) ? o->unit : "");
    return buf;
}

/** The number of choices (Display Resolution and Resolution have their own lists). */
static int gm_nchoices(int i)
{
    const struct GmOpt *o = &gm_opts[i];
    if (o->special == GmX_Resolution)
        return gm.nres;
    if (o->special == GmX_DisplayRes)
        return 2;
    return o->nch;
}

static void gm_step_choice(int i, int dir)
{
    const struct GmOpt *o = &gm_opts[i];
    if (o->special == GmX_DisplayRes)
    {
        gm_set_index(i, 0, true);
        return;
    }
    const int n = gm_nchoices(i);
    if (n <= 0)
        return;
    const int v = gm_get(i);
    gm_set_index(i, ((v + dir) % n + n) % n, true);
}

/******************************************************************************/
/* The layout: one window in the middle for the Game Menu and the Options' buttons, one for a page of settings: along
   the left for Video and its Advanced Graphics (the view beside it shows what they change), in the middle for the
   others; built every frame from the screen's size, its safe area and UI_SCALE */

static struct GmR gm_row_r[GM_ROWS];

static void gm_safe(struct GmR *s)
{
    s->x0 = (float)ui_safe_left;
    s->y0 = (float)ui_safe_top;
    s->x1 = (float)ui_safe_right_edge();
    s->y1 = (float)ui_safe_bottom_edge();
    if (s->x1 <= s->x0 + 64.0f) { s->x0 = 0.0f; s->x1 = (float)MyScreenWidth; }
    if (s->y1 <= s->y0 + 64.0f) { s->y0 = 0.0f; s->y1 = (float)MyScreenHeight; }
}

static TbBool gm_in(const struct GmR *r, float x, float y)
{
    return (x >= r->x0) && (x < r->x1) && (y >= r->y0) && (y < r->y1);
}

static void gm_hit_add(float x0, float y0, float x1, float y1, int kind, int opt, int arg)
{
    if (gm.nhit >= GM_HITS)
        return;
    struct GmHit *h = &gm.hit[gm.nhit++];
    h->r.x0 = x0;
    h->r.y0 = y0;
    h->r.x1 = x1;
    h->r.y1 = y1;
    h->kind = (unsigned char)kind;
    h->opt = (short)opt;
    h->arg = (short)arg;
}

/** The last thing added under the point (a row's control over the row itself). */
static const struct GmHit *gm_hit_at(float x, float y)
{
    for (int i = gm.nhit - 1; i >= 0; i--)
        if (gm_in(&gm.hit[i].r, x, y))
            return &gm.hit[i];
    return NULL;
}

/* Save Game and Load Game (the user, 2026-12-10: "Add a Molten style "Save Game" and "Load Game" button on the Game
   Menu. Android only."): in a game of the campaigns, the custom levels and the Free Play levels - an Endless world is
   its built-in server's, which saves it itself, and a multiplayer game has no saves of its own. Test switch
   KFX_GM_SAVELOAD=1 shows them on the PC too. */
static TbBool gm_saveload_shown(void)
{
#ifndef KFX_ANDROID
    static int test = -1;
    if (test < 0)
        test = (getenv("KFX_GM_SAVELOAD") != NULL) ? 1 : 0;
    if (test == 0)
        return false;
#endif
    return gm_in_game() && !world_mode_active() && !network_is_active();
}

/** A slot the save lists show: every slot but the Endless worlds' saves (those are Singleplayer's worlds list's). */
static TbBool gm_slot_listed(int slot)
{
    const struct CatalogueEntry *centry = SaveManager_Entry(slot);
    if ((centry != NULL) && ((centry->flags & CEF_InUse) != 0) && world_menu_is_endless_save(centry))
        return false;
    return true;
}

static TbBool gm_slot_used(int slot)
{
    const struct CatalogueEntry *centry = SaveManager_Entry(slot);
    return (centry != NULL) && ((centry->flags & CEF_InUse) != 0);
}

static TbBool gm_slot_loadable(int slot)
{
    const struct CatalogueEntry *centry = SaveManager_Entry(slot);
    return gm_slot_used(slot) && ((centry->flags & CEF_Unloadable) == 0);
}

static void gm_buttons(void)
{
    gm.nbtn = 0;
    if (gm.page == GmP_Menu)
    {
        gm.btn[gm.nbtn++] = GmB_Resume;
        gm.btn[gm.nbtn++] = GmB_Options;
        if (gm_saveload_shown())
        {
            gm.btn[gm.nbtn++] = GmB_SaveGame;
            gm.btn[gm.nbtn++] = GmB_LoadGame;
        }
        gm.btn[gm.nbtn++] = GmB_QuitMenu;
        gm.btn[gm.nbtn++] = GmB_QuitDesktop;
        if (world_online_shown())
        {
            gm.btn[gm.nbtn++] = GmB_Online;
            /* (the user, 2026-12-12: "Also integrate Password protection for Online. A toggle to enable password. An
               input for the password that is greyed out when the toggle is not enabled") */
            gm.btn[gm.nbtn++] = GmB_PassToggle;
            gm.btn[gm.nbtn++] = GmB_PassField;
        }
    } else
    {
        gm.btn[gm.nbtn++] = GmB_Game;
        gm.btn[gm.nbtn++] = GmB_Video;
        gm.btn[gm.nbtn++] = GmB_Sound;
        gm.btn[gm.nbtn++] = GmB_Input;
        if (gm_in_game() && world_mode_active() && !gm_assist_off())
            gm.btn[gm.nbtn++] = GmB_Assist;
        gm.btn[gm.nbtn++] = GmB_Back;
    }
}

static const char *gm_button_label(int b)
{
    switch (b)
    {
    case GmB_Resume: return "Resume";
    case GmB_Options: return "Options";
    case GmB_QuitMenu: return "Quit To Main Menu";
    case GmB_QuitDesktop: return "Quit To Desktop";
    case GmB_Online: return "Online";
    case GmB_PassToggle: return "Password";
    case GmB_Game: return "Game";
    case GmB_Video: return "Video";
    case GmB_Sound: return "Sound";
    case GmB_Assist: return "Computer Assist";
    case GmB_Input: return "Mouse & Keyboard";
    case GmB_Back: return "Back";
    case GmB_SaveGame: return "Save Game";
    case GmB_LoadGame: return "Load Game";
    default: return "";
    }
}

/* The Computer Assist row (the user, 2026-12-09: "In the "Game Menu", right under the Online toggle, add a "Computer
   Assist" header and under that the 4 computer icons. They become 'greyed out' when the World is in Online mode."): the
   game's four assistant kinds (keepcompp.cfg's ComputerAssists, the classic Computer Assist panel's radio buttons) with
   their own icons. A click picks the kind as that panel did (gui_set_autopilot); the side panel's assistant button turns
   the assistant on and off. */
static TbBool gm_assist_shown(void)
{
    return (gm.page == GmP_Menu) && gm_in_game();
}

/** Why the icons are greyed, or NULL: they can be clicked. */
static const char *gm_assist_off(void)
{
    if (replay.load_enable)
        return "A replay plays as it was recorded.";
    /* (Online too: the user, 2026-12-09) */
    if (!computer_assistant_allowed())
        return "The computer assistant is turned off in this world.";
    const struct PlayerInfo *player = get_my_player();
    if (!player_exists(player) || (player->victory_state == VicS_LostLevel) || observer_is_active())
        return "Your keeper has no dungeon to look after.";
    return NULL;
}

/** The kind chosen (0..3: the one the keeper's assistant is, else the one last picked), or -1. */
static int gm_assist_slot(void)
{
    const struct UserState *ustate = get_local_user_state();
    const int k = user_state_invalid(ustate) ? 0 : (int)ustate->prefs[UPref_StartingComputerAssistantKind];
    if (gm.assist_want1 > 0)
    {
        if (k != gm.assist_want1)
            return gm.assist_want1 - 1; /* (picked: shown at once, though a paused world takes it when it runs) */
        gm.assist_want1 = 0; /* (taken) */
    }
    const int s = get_active_computer_assist_slot();
    if (s >= 0)
        return s;
    return ((k >= 1) && (k <= COMPUTER_ASSIST_TYPES_COUNT)) ? k - 1 : -1;
}

static const struct ComputerType *gm_assist_type(int k)
{
    return get_computer_type_template(comp_player_conf.computer_assist_types[k]);
}

static void gm_assist_pick(int k)
{
    const int kind = k + 1;
    if (!replay.load_enable)
    {
        settings.computer_assistant_kind = (uint8_t)kind;
        save_settings();
    }
    gm_queue(PckA_SetComputerKind, kind, 0);
    gm.assist_want1 = kind;
    SYNCLOG("Game Menu: Computer Assist %d chosen", kind);
}

/** A row's control, at the row's right. */
struct GmCtl {
    struct GmR c, left, right, mid, track, value, box, sw;
};

static void gm_ctl(struct GmR R, struct GmCtl *k)
{
    const float u = gm.u;
    const float cw = fminf(fmaxf((R.x1 - R.x0) * 0.46f, 200.0f * u), 330.0f * u);
    k->c.x0 = R.x1 - 10.0f * u - cw;
    k->c.y0 = R.y0 + 7.0f * u;
    k->c.x1 = R.x1 - 10.0f * u;
    k->c.y1 = R.y1 - 7.0f * u;
    const float aw = fminf(38.0f * u, (k->c.y1 - k->c.y0) * 1.1f);
    k->left = k->c;
    k->left.x1 = k->c.x0 + aw;
    k->right = k->c;
    k->right.x0 = k->c.x1 - aw;
    k->mid = k->c;
    k->mid.x0 = k->left.x1;
    k->mid.x1 = k->right.x0;
    k->value = k->c;
    k->value.x0 = k->c.x1 - 82.0f * u;
    k->track = k->c;
    k->track.x0 = k->c.x0 + 8.0f * u;
    k->track.x1 = k->value.x0 - 14.0f * u;
    k->box = k->c;
    k->box.x0 = k->c.x1 - 120.0f * u;
    const float sh = fminf(30.0f * u, k->c.y1 - k->c.y0), sw = sh * 2.0f, cy = (k->c.y0 + k->c.y1) * 0.5f;
    k->sw.x0 = k->c.x1 - sw;
    k->sw.x1 = k->c.x1;
    k->sw.y0 = cy - sh * 0.5f;
    k->sw.y1 = cy + sh * 0.5f;
}

static void gm_rows_build(void)
{
    const float u = gm.u;
    gm.nrows = 0;
    if ((gm.page == GmP_SaveGame) || (gm.page == GmP_LoadGame))
    {
        /* the saves, and free slots ("New Save") among them and after them: eight at least */
        int free = 0;
        for (int slot = 0; ((slot < SaveManager_SlotCount()) || (free < 8)) && (slot < SAVE_SLOTS_LIMIT) &&
            (gm.nrows < GM_ROWS); slot++)
        {
            if (!gm_slot_listed(slot))
                continue;
            if (!gm_slot_used(slot))
                free++;
            gm.rows[gm.nrows].opt = -2; /* (a save slot) */
            gm.rows[gm.nrows].key = (short)slot;
            gm.rows[gm.nrows].h = 52.0f * u;
            gm.nrows++;
        }
        return;
    }
    if (gm.page == GmP_Keys)
    {
        for (int k = 0; (k < GAME_KEYS_COUNT) && (gm.nrows < GM_ROWS); k++)
        {
            if (game_key_settings[k].binding_menu_visibility != BMV_Visible)
                continue;
            gm.rows[gm.nrows].opt = -1;
            gm.rows[gm.nrows].key = (short)k;
            gm.rows[gm.nrows].h = 44.0f * u;
            gm.nrows++;
        }
        return;
    }
    for (int i = 0; (i < GM_OPTS) && (gm.nrows < GM_ROWS); i++)
    {
        const struct GmOpt *o = &gm_opts[i];
        if ((o->page != gm.page) || (o->touch_only && !world_touch_enabled()))
            continue;
        gm.rows[gm.nrows].opt = (short)i;
        gm.rows[gm.nrows].key = -1;
        gm.rows[gm.nrows].h = ((o->kind == GmK_Head) ? 50.0f : (o->kind == GmK_Note) ? 40.0f : (o->kind == GmK_Link) ?
            60.0f : 52.0f) * u;
        gm.nrows++;
    }
}

static TbBool gm_classic(void);

/* (Android) how far the menu goes up while its password is typed */
static float gm_pw_lift;

static void gm_layout(void)
{
    gm.sw = (int)MyScreenWidth;
    gm.sh = (int)MyScreenHeight;
    gm_safe(&gm.safe);
    const float SW = gm.safe.x1 - gm.safe.x0, SH = gm.safe.y1 - gm.safe.y0;
    const float scale = (ui_scale_percent > 0) ? (float)ui_scale_percent / 100.0f : 1.0f;
    float u = fmaxf(0.5f, fminf(SW / 1920.0f, SH / 1080.0f) * scale);
    /* Keep a readable floor on phones. The page limits below still reserve the footer. */
    if (!gm.front && gm_classic())
        u = fmaxf(u, fminf(SH / 780.0f, SW / 960.0f));
    if (gm.front && gm_classic())
    {
        /* (the classic main menu's Options at the frontend's own scale: its buttons as tall as its menus' plaques,
           46 of the units create_menu gives a 640 x 480 menu, as the main menu and Multiplayer have them) */
        int fe_upp = min((int)units_per_pixel, (int)units_per_pixel_min * 16 / 10);
        if (640 * fe_upp > RendererPhysicalWidth() * 16)
            fe_upp = RendererPhysicalWidth() * 16 / 640;
        if (480 * fe_upp > RendererPhysicalHeight() * 16)
            fe_upp = RendererPhysicalHeight() * 16 / 480;
        u = fmaxf(0.5f, (46.0f * (float)fe_upp / 16.0f) / 54.0f);
    }
    u = fminf(u, fmaxf(0.5f, SH / 600.0f)); /* (a settings page keeps room for its title, a few rows and Back) */
    u = fminf(u, fmaxf(0.5f, SW / 470.0f));
    gm.u = u;
    gm.nhit = 0;
    gm.button_page = (gm.page == GmP_Menu) || (gm.page == GmP_Options);
    if (gm.button_page)
    {
        gm_buttons();
        gm.assist = gm_assist_shown();
        TbBool online_row = false;
        for (int b = 0; b < gm.nbtn; b++)
            online_row = online_row || (gm.btn[b] == GmB_Online);
        const float pad = 30.0f * u, title = 76.0f * u, extra = 30.0f * u;
        float bh = 54.0f * u, gap = 12.0f * u;
        float a_gap = 18.0f * u, a_head = 42.0f * u, a_h = 92.0f * u; /* (Computer Assist: the space over it, its header, its icons) */
        const float bw = fminf(400.0f * u, SW - 2.0f * pad - 24.0f * u);
#define GM_MENU_H() (2.0f * pad + title + (float)gm.nbtn * bh + (float)(gm.nbtn - 1) * gap + extra + \
    (gm.assist ? a_gap + a_head + a_h : 0.0f))
        float h = GM_MENU_H();
        if (h > SH - 16.0f * u)
        {
            bh = 42.0f * u;
            gap = 6.0f * u;
            a_gap = 10.0f * u;
            a_head = 34.0f * u;
            a_h = 74.0f * u;
            h = GM_MENU_H();
        }
        if (h > SH - 16.0f * u)
        {
            a_head = 28.0f * u;
            a_h = 58.0f * u;
            h = GM_MENU_H();
        }
#undef GM_MENU_H
        const float w = bw + 2.0f * pad;
        gm.win.x0 = floorf(gm.safe.x0 + (SW - w) * 0.5f);
        gm.win.y0 = floorf(gm.safe.y0 + fmaxf(0.0f, (SH - h) * 0.5f) - gm_pw_lift);
        gm.win.x1 = gm.win.x0 + w;
        gm.win.y1 = gm.win.y0 + h;
        float y = gm.win.y0 + pad + title;
        for (int b = 0; b < gm.nbtn; b++)
        {
            if ((gm.btn[b] == GmB_Online) || (gm.btn[b] == GmB_Back))
                y += extra; /* ("Some space here") */
            gm.btn_r[b].x0 = gm.win.x0 + pad;
            gm.btn_r[b].y0 = y;
            gm.btn_r[b].x1 = gm.win.x0 + pad + bw;
            gm.btn_r[b].y1 = y + bh;
            if ((gm.btn[b] != GmB_PassField) || world_online_password_on()) /* (greyed: nothing to click) */
                gm_hit_add(gm.btn_r[b].x0, gm.btn_r[b].y0, gm.btn_r[b].x1, gm.btn_r[b].y1, GmH_Button, -1, gm.btn[b]);
            y += bh + gap;
        }
#ifdef KFX_ANDROID
        /* the password typed: the keyboard covers the screen's lower half, so the menu goes up until its field shows
           above it (as Save Game's slot goes to its list's top); the next frame has it there */
        if (gm.pw_edit)
        {
            for (int b = 0; b < gm.nbtn; b++)
                if (gm.btn[b] == GmB_PassField)
                    gm_pw_lift = fmaxf(0.0f, gm_pw_lift + gm.btn_r[b].y1 - (gm.safe.y0 + SH * 0.42f));
        } else
            gm_pw_lift = 0.0f;
#endif
        if (gm.assist)
        {
            /* (under the Online toggle; without it, in the space that would set the toggle apart) */
            y += a_gap - gap + (online_row ? 0.0f : extra);
            gm.assist_head.x0 = gm.win.x0 + pad;
            gm.assist_head.y0 = y;
            gm.assist_head.x1 = gm.win.x0 + pad + bw;
            gm.assist_head.y1 = y + a_head;
            y += a_head;
            const int na = COMPUTER_ASSIST_TYPES_COUNT;
            const float sg = fminf(14.0f * u, bw * 0.04f), aw = (bw - (float)(na - 1) * sg) / (float)na;
            for (int k = 0; k < na; k++)
            {
                struct GmR *r = &gm.assist_r[k];
                r->x0 = floorf(gm.win.x0 + pad + (float)k * (aw + sg));
                r->y0 = floorf(y);
                r->x1 = floorf(gm.win.x0 + pad + (float)k * (aw + sg) + aw);
                r->y1 = floorf(y + a_h);
                gm_hit_add(r->x0, r->y0, r->x1, r->y1, GmH_Assist, -1, k);
            }
        }
        gm.nrows = 0;
        return;
    }
    const float margin = (!gm.front && gm_classic() ? 46.0f : 24.0f) * u;
    const float pad = 22.0f * u, title = 74.0f * u, foot = 82.0f * u;
    float w = fminf(700.0f * u, SW - 2.0f * margin);
    gm.compact = (SW < 1000.0f * u);
    if (gm.compact)
        w = SW - 2.0f * margin;
    /* (the user, 2026-12-08: "There is no point in placing the Sound, Game and Mouse & Keyboard panels in Options at
       the left side of the screen. Place them in the middle. The only one that stays left is the Video panel") */
    const TbBool beside = (gm.page == GmP_Video) || (gm.page == GmP_Advanced);
    gm.win.x0 = floorf(beside ? gm.safe.x0 + margin : gm.safe.x0 + (SW - w) * 0.5f);
    gm.win.y0 = floorf(gm.safe.y0 + margin);
    gm.win.x1 = gm.win.x0 + floorf(w);
    gm.win.y1 = floorf(gm.safe.y1 - margin);
    if ((gm.page == GmP_SaveGame) || (gm.page == GmP_LoadGame))
    {
        /* Save Game and Load Game (the user, 2026-12-11: "make the interface smaller ... Just make a scroll bar appear
           when more slots appear"): seven slots high; the rest scroll (the bar, the wheel, a swipe) */
        gm.win.y1 = fminf(gm.win.y1, ceilf(gm.win.y0 + title + 7.0f * 52.0f * u + foot) + 1.0f);
        /* (in the middle of the screen: "its too high at the top") */
        const float h = gm.win.y1 - gm.win.y0;
        gm.win.y0 = floorf(gm.safe.y0 + fmaxf(0.0f, (SH - h) * 0.5f));
        gm.win.y1 = gm.win.y0 + h;
    }
    gm.list.x0 = gm.win.x0 + pad;
    gm.list.y0 = gm.win.y0 + title;
    gm.list.x1 = gm.win.x1 - pad - 16.0f * u;
    gm.list.y1 = gm.win.y1 - foot;
    gm.bar.x0 = gm.list.x1 + 6.0f * u;
    gm.bar.y0 = gm.list.y0;
    gm.bar.x1 = gm.list.x1 + 14.0f * u;
    gm.bar.y1 = gm.list.y1;
    gm.back.x0 = gm.win.x0 + pad;
    gm.back.y0 = gm.win.y1 - foot + 18.0f * u;
    gm.back.x1 = gm.back.x0 + fminf(170.0f * u, (gm.win.x1 - gm.win.x0) * 0.4f);
    gm.back.y1 = gm.win.y1 - 20.0f * u;
    gm_hit_add(gm.back.x0, gm.back.y0, gm.back.x1, gm.back.y1, GmH_Back, -1, 0);
    gm_rows_build();
    /* the first row shown, kept so that the last rows fill the list */
    const float lh = gm.list.y1 - gm.list.y0;
    float acc = 0.0f;
    gm.max_first = gm.nrows;
    while (gm.max_first > 0)
    {
        acc += gm.rows[gm.max_first - 1].h;
        if (acc > lh)
            break;
        gm.max_first--;
    }
    int first = max(0, min(gm.first[gm.page], gm.max_first));
    gm.first[gm.page] = first;
    if (gm.max_first > 0)
        gm_hit_add(gm.bar.x0 - 6.0f * u, gm.bar.y0, gm.bar.x1 + 6.0f * u, gm.bar.y1, GmH_Bar, -1, 0);
    gm.shown = 0;
    float y = gm.list.y0;
    for (int r = first; r < gm.nrows; r++)
    {
        const struct GmRow *row = &gm.rows[r];
        if (y + row->h > gm.list.y1 + 0.5f)
            break;
        struct GmR R = {gm.list.x0, y, gm.list.x1, y + row->h};
        gm_row_r[r] = R;
        gm.shown++;
        y += row->h;
        if (row->opt == -2)
        {
            /* a save slot: Save Game takes any; Load Game a save that loads ("New Save" does nothing) */
            if ((gm.page == GmP_SaveGame) || gm_slot_loadable(row->key))
                gm_hit_add(R.x0, R.y0, R.x1, R.y1, GmH_Slot, -1, row->key);
            continue;
        }
        if (row->opt < 0)
        {
            gm_hit_add(R.x0, R.y0, R.x1, R.y1, GmH_Row, -1, row->key);
            gm_hit_add(R.x0, R.y0, R.x1, R.y1, GmH_Key, -1, row->key);
            continue;
        }
        const struct GmOpt *o = &gm_opts[row->opt];
        if ((o->kind == GmK_Head) || (o->kind == GmK_Note))
            continue;
        gm_hit_add(R.x0, R.y0, R.x1, R.y1, GmH_Row, row->opt, 0);
        if (gm_off_reason(row->opt) != NULL)
            continue;
        struct GmCtl k;
        gm_ctl(R, &k);
        switch (o->kind)
        {
        case GmK_Toggle:
            gm_hit_add(o->touch_only ? R.x0 : k.c.x0, k.c.y0, k.c.x1, k.c.y1, GmH_Value, row->opt, 0);
            break;
        case GmK_Choice:
            gm_hit_add(k.mid.x0, k.mid.y0, k.mid.x1, k.mid.y1, GmH_Value, row->opt, 0);
            gm_hit_add(k.left.x0, k.left.y0, k.left.x1, k.left.y1, GmH_Left, row->opt, 0);
            gm_hit_add(k.right.x0, k.right.y0, k.right.x1, k.right.y1, GmH_Right, row->opt, 0);
            break;
        case GmK_Slider:
            gm_hit_add(k.track.x0 - 10.0f * u, k.c.y0, k.track.x1 + 10.0f * u, k.c.y1, GmH_Track, row->opt, 0);
            break;
        case GmK_Number:
            gm_hit_add(k.box.x0, k.box.y0, k.box.x1, k.box.y1, GmH_Box, row->opt, 0);
            break;
        case GmK_Link:
            gm_hit_add(R.x0, R.y0, R.x1, R.y1, GmH_Link, row->opt, o->link);
            break;
        default:
            break;
        }
    }
}

/******************************************************************************/
/* Painting */

static const char *gm_key_text(int key_id, char *text, size_t len)
{
    text[0] = '\0';
    const unsigned char mods = settings.kbkeys[key_id].mods;
    if (mods & KMod_CONTROL)
        str_appendf(text, len, "%s + ", get_string(GUIStr_KeyControl));
    if (mods & KMod_ALT)
        str_appendf(text, len, "%s + ", get_string(GUIStr_KeyAlt));
    if (mods & KMod_SHIFT)
        str_appendf(text, len, "%s + ", get_string(GUIStr_KeyShift));
    const unsigned char code = settings.kbkeys[key_id].code;
    char chbuf[2];
    char mouse_label[64];
    const char *keytext;
    switch (code)
    {
    case KC_UNASSIGNED:
        keytext = get_string(GUIStr_Empty);
        break;
    case KC_LSHIFT: case KC_RSHIFT:
        keytext = get_string(GUIStr_KeyShift);
        break;
    case KC_LCONTROL: case KC_RCONTROL:
        keytext = get_string(GUIStr_KeyControl);
        break;
    case KC_LALT: case KC_RALT:
        keytext = get_string(GUIStr_KeyAlt);
        break;
    case KC_MOUSE9: case KC_MOUSE8: case KC_MOUSE7: case KC_MOUSE6: case KC_MOUSE5:
    case KC_MOUSE4: case KC_MOUSE3: case KC_MOUSE2: case KC_MOUSE1:
        snprintf(mouse_label, sizeof(mouse_label), "%s %d", get_string(key_to_string[(long)code]), (int)(KC_MOUSE1 + 1 - code));
        keytext = mouse_label;
        break;
    default:
    {
        const long i = key_to_string[code];
        if (i >= 0)
            keytext = get_string(i);
        else
        {
            chbuf[0] = -(char)i;
            chbuf[1] = 0;
            keytext = chbuf;
        }
        break;
    }
    }
    str_append(text, len, keytext);
    return text;
}

static void gm_arrow(struct UiCanvas *c, const struct GmR *r, int dir, int state, TbBool flat)
{
    const TbBool lit = (state == UmS_Hot) || (state == UmS_Down);
    const UiColour col = (state == UmS_Off) ? UIC(110, 92, 64, 255) : (lit ? UM_GOLD_HI : UM_GOLD);
    const float cx = (r->x0 + r->x1) * 0.5f, cy = (r->y0 + r->y1) * 0.5f;
    const float hw = (r->x1 - r->x0) * 0.16f, hh = (r->y1 - r->y0) * 0.24f;
    if (!flat && lit)
        ui_fill_rrect(c, r->x0, r->y0, r->x1, r->y1, (r->x1 - r->x0) * 0.5f, UIC(255, 226, 196, 26), UIC(255, 226, 196, 10), false);
    const float pts[6] = {cx - dir * hw, cy - hh, cx - dir * hw, cy + hh, cx + dir * hw, cy};
    const int counts[1] = {3};
    ui_fill_path(c, pts, counts, 1, col);
}

static void gm_switch(struct UiCanvas *c, const struct UmStyle *st, const struct GmR *r, float on, TbBool hot)
{
    const float u = st->u, h = r->y1 - r->y0, rad = h * 0.5f;
    if (st->flat)
    {
        ui_fill_rrect(c, r->x0, r->y0, r->x1, r->y1, 0.0f, (on > 0.5f) ? UIC(150, 104, 40, 255) : UIC(40, 30, 24, 255),
            (on > 0.5f) ? UIC(150, 104, 40, 255) : UIC(40, 30, 24, 255), false);
        ui_stroke_rrect(c, r->x0, r->y0, r->x1, r->y1, 0.0f, 1.0f, UIC(120, 92, 52, 255));
        const float kx = r->x0 + 2.0f + on * (r->x1 - r->x0 - h);
        ui_fill_rrect(c, kx, r->y0 + 2.0f, kx + h - 4.0f, r->y1 - 2.0f, 0.0f, UIC(230, 214, 186, 255), UIC(230, 214, 186, 255), false);
        return;
    }
    if (hot)
        ui_glow_rrect(c, r->x0, r->y0, r->x1, r->y1, rad, 7.0f * u, UIC(255, 190, 110, 70));
    um_well(c, st, r->x0, r->y0, r->x1, r->y1, rad);
    if (on > 0.0f)
    {
        const float x1 = r->x0 + h + on * (r->x1 - r->x0 - h);
        ui_fill_rrect(c, r->x0 + 1.0f, r->y0 + 1.0f, x1 - 1.0f, r->y1 - 1.0f, rad - 1.0f, UIC(246, 188, 96, (int)(255 * on)),
            UIC(190, 112, 42, (int)(255 * on)), false);
    }
    ui_stroke_rrect(c, r->x0, r->y0, r->x1, r->y1, rad, max(1.0f, 1.0f * u), (on > 0.5f) ? UIC(255, 224, 160, 150) :
        UIC(255, 214, 150, 60));
    const float kr = rad - 3.0f * u, kx = r->x0 + rad + on * (r->x1 - r->x0 - h), ky = (r->y0 + r->y1) * 0.5f;
    ui_shadow_rrect(c, kx - kr, ky - kr, kx + kr, ky + kr, kr, 3.0f * u, 1.0f * u, UIC(0, 0, 0, 120));
    ui_fill_rrect(c, kx - kr, ky - kr, kx + kr, ky + kr, kr, UIC(255, 244, 224, 255), UIC(210, 186, 150, 255), false);
}

/** A small tag after an option's name: what its change waits for. */
static float gm_tag(struct UiCanvas *c, const struct UmStyle *st, float x, float cy, int when, TbBool pending, TbBool paint)
{
    const char *text = (when == GmW_World) ? world_text("NEXT WORLD") : world_text("RESTART");
    const float u = st->u, px = 11.0f * u, w = ui_text_width(UiF_Body, px, 0.6f * u, text) + 14.0f * u, h = 19.0f * u;
    if (!paint)
        return w;
    const UiColour col = (when == GmW_World) ? UIC(214, 190, 140, 255) : UM_EMBER;
    if (pending)
        ui_fill_rrect(c, x, cy - h * 0.5f, x + w, cy + h * 0.5f, st->flat ? 0.0f : h * 0.5f, UIC(255, 120, 40, 70),
            UIC(255, 120, 40, 40), false);
    ui_stroke_rrect(c, x, cy - h * 0.5f, x + w, cy + h * 0.5f, st->flat ? 0.0f : h * 0.5f, max(1.0f, 1.0f * u), col);
    ui_text_box(c, UiF_Body, px, x, cy - h * 0.5f, w, h, 1, col, 0.6f * u, false, text);
    return w;
}

static int gm_hit_state(int kind, int opt, int arg, int mx, int my)
{
    const struct GmHit *h = gm_hit_at((float)mx, (float)my);
    const TbBool over = (h != NULL) && (h->kind == kind) && (h->opt == opt) && (h->arg == arg);
    if (!over)
        return UmS_Normal;
    if ((lbDisplay.MLeftButton != 0) && (gm.press.kind == kind) && (gm.press.opt == opt) && (gm.press.arg == arg))
        return UmS_Down;
    return UmS_Hot;
}

static void gm_paint_row(struct UiCanvas *c, const struct UmStyle *st, int r, float ox, float oy, int mx, int my)
{
    const struct GmRow *row = &gm.rows[r];
    const float u = st->u;
    const TbBool flat = st->flat;
    struct GmR R = gm_row_r[r];
    R.x0 -= ox; R.x1 -= ox; R.y0 -= oy; R.y1 -= oy;
    const float rw = R.x1 - R.x0, rh = R.y1 - R.y0;
    char buf[96];
    if (row->opt == -2)
    {
        /* a save slot: its save's name, or "New Save"; the name being typed, with its caret */
        const int slot = row->key;
        const TbBool editing = (gm.sl_edit == slot);
        const TbBool used = gm_slot_used(slot);
        const int s = gm_hit_state(GmH_Slot, -1, slot, mx, my);
        if (editing || (s != UmS_Normal))
            ui_fill_rrect(c, R.x0, R.y0 + 3.0f * u, R.x1, R.y1 - 3.0f * u, flat ? 0.0f : 8.0f * u,
                editing ? UIC(255, 170, 90, 40) : UIC(255, 226, 196, (s == UmS_Down) ? 34 : 20),
                editing ? UIC(255, 170, 90, 16) : UIC(255, 226, 196, 8), false);
        else
            ui_fill_rrect(c, R.x0, R.y0 + 3.0f * u, R.x1, R.y1 - 3.0f * u, flat ? 0.0f : 8.0f * u, UIC(0, 0, 0, 60),
                UIC(0, 0, 0, 30), false);
        const char *text;
        UiColour col;
        if (editing)
        {
            snprintf(buf, sizeof(buf), "%s%s", gm.sl_text, ((LbTimerClock() / 530) & 1) ? "_" : " ");
            text = buf;
            col = UM_GOLD_HI;
        } else if (used)
        {
            const struct CatalogueEntry *centry = SaveManager_Entry(slot);
            text = centry->textname;
            col = ((centry->flags & CEF_Unloadable) != 0) ? UM_DIM : UM_BRIGHT;
        } else
        {
            text = world_text("New Save");
            col = UM_DIM;
        }
        const float tw = rw - 28.0f * u;
        ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, 19.0f * u, 0.0f, tw, text), R.x0 + 14.0f * u, R.y0, tw, rh, 0, col,
            0.0f, !flat, text);
        return;
    }
    if (row->opt < 0)
    {
        /* Define Keys: the action, and its key */
        const TbBool hot = (gm_hit_state(GmH_Key, -1, row->key, mx, my) != UmS_Normal) || (gm.defining && (gm.defining_key == row->key));
        if (hot)
            ui_fill_rrect(c, R.x0, R.y0 + 2.0f * u, R.x1, R.y1 - 2.0f * u, flat ? 0.0f : 7.0f * u, UIC(255, 226, 196, 20),
                UIC(255, 226, 196, 8), false);
        const char *name = get_string(game_key_settings[row->key].string_id);
        const float lw = rw * 0.55f - 14.0f * u;
        ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, 18.0f * u, 0.0f, lw, name), R.x0 + 14.0f * u, R.y0, lw, rh, 0,
            UM_BRIGHT, 0.0f, !flat, name);
        const TbBool waiting = gm.defining && (gm.defining_key == row->key);
        char kt[128];
        const char *v = waiting ? world_text("Press a key (Esc cancels)") : gm_key_text(row->key, kt, sizeof(kt));
        const float vw = rw * 0.45f - 24.0f * u;
        const UiColour vc = waiting ? UM_EMBER : (defined_keys_that_have_been_swapped[row->key] ? UM_GOLD_HI : UM_GOLD);
        ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, 18.0f * u, 0.0f, vw, v), R.x1 - 12.0f * u - vw, R.y0, vw, rh, 2, vc,
            0.0f, !flat, v);
        return;
    }
    const int i = row->opt;
    const struct GmOpt *o = &gm_opts[i];
    if (o->kind == GmK_Head)
    {
        ui_text_box(c, UiF_Head, ui_text_fit(UiF_Head, 21.0f * u, 0.6f * u, rw - 8.0f * u, world_text(o->label)), R.x0 + 4.0f * u,
            R.y0 + 12.0f * u, rw - 8.0f * u, rh - 18.0f * u, 0, UM_GOLD, 0.6f * u, !flat, world_text(o->label));
        if (flat)
            ui_fill_rrect(c, R.x0, R.y1 - 4.0f * u, R.x1, R.y1 - 4.0f * u + 1.0f, 0.0f, UIC(104, 78, 36, 255), UIC(104, 78, 36, 255), false);
        else
            ui_line_fade(c, R.x0, R.y1 - 4.0f * u, R.x1, max(1.0f, 1.2f * u), UIC(255, 214, 170, 70));
        return;
    }
    if (o->kind == GmK_Note)
    {
        ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, 15.0f * u, 0.0f, rw - 8.0f * u, gm_assist_text(o)), R.x0 + 4.0f * u, R.y0,
            rw - 8.0f * u, rh, 0, UM_DIM, 0.0f, false, gm_assist_text(o));
        return;
    }
    if (o->kind == GmK_Link)
    {
        const int s = gm_hit_state(GmH_Link, i, o->link, mx, my);
        um_button(c, st, R.x0 + 4.0f * u, R.y0 + 8.0f * u, R.x1 - 4.0f * u, R.y1 - 8.0f * u, UmB_Normal, s, 19.0f * u, gm_assist_text(o));
        return;
    }
    const char *off = gm_off_reason(i);
    const TbBool hot_row = (gm.hot_opt == i) && (gm.drag_opt < 0);
    if (hot_row || (gm.drag_opt == i) || (gm.typing == i))
        ui_fill_rrect(c, R.x0, R.y0 + 2.0f * u, R.x1, R.y1 - 2.0f * u, flat ? 0.0f : 8.0f * u, UIC(255, 226, 196, 18),
            UIC(255, 226, 196, 7), false);
    struct GmCtl k;
    gm_ctl(R, &k);
    /* the name, and its tag */
    const TbBool tagged = (o->when != GmW_Live);
    const float tagw = tagged ? gm_tag(c, st, 0.0f, 0.0f, o->when, false, false) : 0.0f;
    const float lx = R.x0 + 14.0f * u, lmax = k.c.x0 - lx - 10.0f * u - (tagged ? tagw + 10.0f * u : 0.0f);
    const float lpx = ui_text_fit(UiF_Body, 19.0f * u, 0.0f, fmaxf(10.0f, lmax), world_text(o->label));
    ui_text_box(c, UiF_Body, lpx, lx, R.y0, fmaxf(10.0f, lmax), rh, 0, (off != NULL) ? UM_DIM : UM_BRIGHT, 0.0f, !flat, world_text(o->label));
    if (tagged)
    {
        const float lw = fminf(lmax, ui_text_width(UiF_Body, lpx, 0.0f, world_text(o->label)));
        gm_tag(c, st, lx + lw + 10.0f * u, (R.y0 + R.y1) * 0.5f, o->when, gm_pending(i), true);
    }
    const float cy = (k.c.y0 + k.c.y1) * 0.5f, ch = k.c.y1 - k.c.y0;
    switch (o->kind)
    {
    case GmK_Toggle:
    {
        const TbBool on = (gm_get(i) == 1);
        const int s = gm_hit_state(GmH_Value, i, 0, mx, my);
        gm_switch(c, st, &k.sw, on ? 1.0f : 0.0f, s != UmS_Normal);
        const char *t = on ? gm_choice_label(o, 1) : gm_choice_label(o, 0);
        ui_text_box(c, UiF_Body, 17.0f * u, k.c.x0, k.c.y0, k.sw.x0 - 12.0f * u - k.c.x0, ch, 2, on ? UM_GOLD_HI : UM_DIM,
            0.0f, !flat, t);
        break;
    }
    case GmK_Choice:
    {
        const int sl = (off != NULL) ? UmS_Off : gm_hit_state(GmH_Left, i, 0, mx, my);
        const int sr = (off != NULL) ? UmS_Off : gm_hit_state(GmH_Right, i, 0, mx, my);
        const int sm = (off != NULL) ? UmS_Off : gm_hit_state(GmH_Value, i, 0, mx, my);
        if (!flat)
            um_well(c, st, k.c.x0, k.c.y0, k.c.x1, k.c.y1, 7.0f * u);
        if (sm == UmS_Hot || sm == UmS_Down)
            ui_stroke_rrect(c, k.c.x0, k.c.y0, k.c.x1, k.c.y1, flat ? 0.0f : 7.0f * u, 1.0f, UIC(255, 214, 150, 110));
        gm_arrow(c, &k.left, -1, sl, flat);
        gm_arrow(c, &k.right, 1, sr, flat);
        const char *t = gm_value_text(i, buf, sizeof(buf));
        const float mw = k.mid.x1 - k.mid.x0 - 4.0f * u;
        ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, 17.0f * u, 0.0f, mw, t), k.mid.x0 + 2.0f * u, k.c.y0, mw, ch, 1,
            (off != NULL) ? UM_DIM : UM_LIGHT, 0.0f, !flat, t);
        break;
    }
    case GmK_Slider:
    {
        const int v = gm_get(i);
        const float frac = (o->hi > o->lo) ? fminf(1.0f, fmaxf(0.0f, (float)(v - o->lo) / (float)(o->hi - o->lo))) : 0.0f;
        const float th = 9.0f * u, tx0 = k.track.x0, tx1 = k.track.x1, fx = tx0 + frac * (tx1 - tx0);
        const int s = (gm.drag_opt == i) ? UmS_Down : gm_hit_state(GmH_Track, i, 0, mx, my);
        if (flat)
        {
            ui_fill_rrect(c, tx0, cy - th * 0.5f, tx1, cy + th * 0.5f, 0.0f, UIC(40, 30, 24, 255), UIC(40, 30, 24, 255), false);
            ui_fill_rrect(c, tx0, cy - th * 0.5f, fx, cy + th * 0.5f, 0.0f, UIC(150, 104, 40, 255), UIC(150, 104, 40, 255), false);
            ui_fill_rrect(c, fx - 4.0f * u, cy - 10.0f * u, fx + 4.0f * u, cy + 10.0f * u, 0.0f, UIC(230, 214, 186, 255),
                UIC(230, 214, 186, 255), false);
        } else
        {
            um_well(c, st, tx0, cy - th * 0.5f, tx1, cy + th * 0.5f, th * 0.5f);
            if (fx > tx0 + 1.0f)
                ui_fill_rrect(c, tx0 + 1.0f, cy - th * 0.5f + 1.0f, fx, cy + th * 0.5f - 1.0f, th * 0.5f - 1.0f, UM_GOLD_HI,
                    UIC(196, 120, 46, 255), false);
            const float kr = 11.0f * u;
            if (s != UmS_Normal)
                ui_glow_rrect(c, fx - kr, cy - kr, fx + kr, cy + kr, kr, 8.0f * u, UIC(255, 190, 110, 90));
            ui_shadow_rrect(c, fx - kr, cy - kr, fx + kr, cy + kr, kr, 3.0f * u, 1.5f * u, UIC(0, 0, 0, 130));
            ui_fill_rrect(c, fx - kr, cy - kr, fx + kr, cy + kr, kr, UIC(255, 244, 224, 255), UIC(206, 180, 140, 255), false);
        }
        const char *t = gm_value_text(i, buf, sizeof(buf));
        ui_text_box(c, UiF_Body, ui_text_fit(UiF_Body, 17.0f * u, 0.0f, k.value.x1 - k.value.x0, t), k.value.x0, k.c.y0,
            k.value.x1 - k.value.x0, ch, 2, UM_LIGHT, 0.0f, !flat, t);
        break;
    }
    case GmK_Number:
    {
        const TbBool typing = (gm.typing == i);
        const int s = gm_hit_state(GmH_Box, i, 0, mx, my);
        um_well(c, st, k.box.x0, k.box.y0, k.box.x1, k.box.y1, flat ? 0.0f : 6.0f * u);
        if (typing && ui_edit_all_selected())
            ui_fill_rrect(c,k.box.x0+4*u,k.box.y0+4*u,k.box.x1-4*u,k.box.y1-4*u,3*u,
                UIC(154,83,38,255),UIC(124,65,29,255),false);
        if (typing)
            ui_stroke_rrect(c, k.box.x0, k.box.y0, k.box.x1, k.box.y1, flat ? 0.0f : 6.0f * u, max(1.0f, 1.5f * u), UM_GOLD);
        else if (s != UmS_Normal)
            ui_stroke_rrect(c, k.box.x0, k.box.y0, k.box.x1, k.box.y1, flat ? 0.0f : 6.0f * u, 1.0f, UIC(255, 214, 150, 120));
        const char *t = typing ? gm.typed : gm_value_text(i, buf, sizeof(buf));
        const float pad = 10.0f * u;
        ui_text_box(c, UiF_Body, 17.0f * u, k.box.x0 + pad, k.box.y0, k.box.x1 - k.box.x0 - 2.0f * pad, ch, 0, UM_BRIGHT,
            0.0f, !flat, t);
        if (typing && (((LbTimerClock() / 530) & 1) == 0))
        {
            const float cx = k.box.x0 + pad + ui_text_width(UiF_Body, 17.0f * u, 0.0f, gm.typed) + 1.0f;
            const float cap = ui_text_cap(UiF_Body, 17.0f * u);
            ui_fill_rrect(c, cx, cy - cap * 0.75f, cx + max(1.0f, 1.4f * u), cy + cap * 0.75f, 0.0f, UM_GOLD_HI, UM_GOLD_HI, false);
        }
        break;
    }
    default:
        break;
    }
}

static void gm_restart_list(char *out, size_t len)
{
    out[0] = '\0';
    for (int i = 0; i < GM_OPTS; i++)
    {
        if (!gm_pending(i))
            continue;
        if (out[0] != '\0')
            str_append(out, len, ", ");
        str_append(out, len, world_text(gm_opts[i].label));
    }
}

static void gm_paint_foot(struct UiCanvas *c, const struct UmStyle *st, float ox, float oy, int mx, int my)
{
    const float u = st->u;
    um_button(c, st, gm.back.x0 - ox, gm.back.y0 - oy, gm.back.x1 - ox, gm.back.y1 - oy, UmB_Normal,
        gm_hit_state(GmH_Back, -1, 0, mx, my), 18.0f * u, world_text("Back"));
    char list[400];
    gm_restart_list(list, sizeof(list));
    char text[480];
    UiColour col = UM_DIM;
    if (list[0] != '\0')
    {
        snprintf(text, sizeof(text), world_text("Restart the game to apply: %s"), list);
        col = UM_EMBER;
    } else if (gm.page == GmP_Keys)
        snprintf(text, sizeof(text), "%s", world_text("Click an action, then press its new key."));
    else if (gm.page == GmP_SaveGame)
        snprintf(text, sizeof(text), "%s", (gm.sl_edit >= 0) ? world_text("Type the save's name; Enter saves it.") :
            world_text("Tap a slot to name the save."));
    else if (gm.page == GmP_LoadGame)
        snprintf(text, sizeof(text), "%s", world_text("Tap a save to load it."));
    else
        snprintf(text, sizeof(text), "%s", world_text("Point at an option to read what it does."));
    const float x0 = gm.back.x1 + 16.0f * u - ox, x1 = gm.win.x1 - 22.0f * u - ox, w = fmaxf(10.0f, x1 - x0);
    float px = ui_text_fit(UiF_Body, 15.0f * u, 0.0f, w, text);
    if (px < 10.0f * u)
    {
        /* (too long for one line: the start, cut) */
        px = 10.0f * u;
        size_t n = strlen(text);
        if (n > 3)
            n -= 3;
        while (n && ui_text_width(UiF_Body, px, 0.0f, text) > w)
        {
            do { --n; } while (n && ((unsigned char)text[n] & 0xc0) == 0x80);
            memcpy(text + n, "...", 4);
        }
    }
    ui_text_box(c, UiF_Body, px, x0, gm.back.y0 - oy, w, gm.back.y1 - gm.back.y0, 2, col, 0.0f, !st->flat, text);
}

static void gm_paint_bar(struct UiCanvas *c, const struct UmStyle *st, float ox, float oy, int mx, int my)
{
    if (gm.max_first <= 0)
        return;
    const float u = st->u, H = gm.bar.y1 - gm.bar.y0;
    const float th = fmaxf(30.0f * u, H * (float)gm.shown / (float)max(1, gm.nrows));
    const float ty = gm.bar.y0 + (H - th) * (float)gm.first[gm.page] / (float)gm.max_first;
    const TbBool hot = gm.bar_drag || (gm_hit_state(GmH_Bar, -1, 0, mx, my) != UmS_Normal);
    um_well(c, st, gm.bar.x0 - ox, gm.bar.y0 - oy, gm.bar.x1 - ox, gm.bar.y1 - oy, st->flat ? 0.0f : 4.0f * u);
    ui_fill_rrect(c, gm.bar.x0 - ox + 1.0f, ty - oy, gm.bar.x1 - ox - 1.0f, ty + th - oy, st->flat ? 0.0f : 3.0f * u,
        hot ? UM_GOLD_HI : UM_GOLD, hot ? UIC(214, 150, 70, 255) : UIC(170, 120, 56, 255), false);
}

/** What a main-page button shows besides its pointer state (its picture's key). */
static uint32_t gm_btn_look(int id)
{
    if (id == GmB_Online)
        return (uint32_t)world_online_state();
    if (id == GmB_PassToggle)
        return world_online_password_on() ? 1u : 0u;
    if (id == GmB_PassField)
        return um_hash("%d %d %s %d", (int)world_online_password_on(), (int)gm.pw_edit,
            gm.pw_edit ? gm.pw_text : world_online_password(), gm.pw_edit ? (int)((LbTimerClock() / 530) & 1) : 0);
    return 0;
}

static void gm_paint_button(struct UiCanvas *c, const struct UmStyle *st, int b, float ox, float oy, int mx, int my)
{
    const struct GmR *r = &gm.btn_r[b];
    const float u = st->u;
    const int id = gm.btn[b];
    const int s = gm_hit_state(GmH_Button, -1, id, mx, my);
    if (id == GmB_PassField)
    {
        /* the password's box: stars for it, what is typed while typing; greyed while the toggle is off */
        const TbBool on = world_online_password_on();
        const float rad = st->flat ? 0.0f : 9.0f * u;
        const float x0 = r->x0 - ox, y0 = r->y0 - oy, x1 = r->x1 - ox, y1 = r->y1 - oy;
        um_well(c, st, x0, y0, x1, y1, rad);
        if (on)
            um_frame(c, st, x0, y0, x1, y1, rad, gm.pw_edit || (s != UmS_Normal));
        char t[WORLD_ONLINE_PASSWORD_MAX + 96];
        UiColour col = UM_TEXT;
        const char *pw = world_online_password();
        if (gm.pw_edit)
        {
            snprintf(t, sizeof(t), "%s%s", gm.pw_text, (((LbTimerClock() / 530) & 1) == 0) ? "_" : "");
            col = UM_BRIGHT;
        } else if (!on)
        {
            /* greyed: the switch is off (a password kept from before shows as its stars, faded) */
            const size_t n = min(strlen(pw), sizeof(t) - 1);
            if (n > 0)
            {
                memset(t, '*', n);
                t[n] = '\0';
            } else
                snprintf(t, sizeof(t), "%s", world_text("No password"));
            col = UIC(118, 108, 92, 255);
        } else if (pw[0] == '\0')
        {
#ifdef KFX_ANDROID
            snprintf(t, sizeof(t), "%s", world_text("Tap to type a password"));
#else
            snprintf(t, sizeof(t), "%s", world_text("Click to type a password"));
#endif
            col = UM_DIM;
        } else
        {
            const size_t n = min(strlen(pw), sizeof(t) - 1);
            memset(t, '*', n);
            t[n] = '\0';
        }
        ui_text_box(c, UiF_Body, 17.0f * u, x0 + 16.0f * u, y0, fmaxf(1.0f, (x1 - x0) - 32.0f * u), y1 - y0, 0, col, 0.0f,
            !st->flat, t);
        if (!on)
            ui_fill_rrect(c, x0, y0, x1, y1, rad, UIC(12, 9, 6, 110), UIC(12, 9, 6, 110), false);
        return;
    }
    const int kind = (id == GmB_Resume) ? UmB_Primary : UmB_Normal;
    um_button(c, st, r->x0 - ox, r->y0 - oy, r->x1 - ox, r->y1 - oy, kind, s, 19.0f * u, world_text(gm_button_label(id)));
    if ((id == GmB_Online) || (id == GmB_PassToggle))
    {
        const int os = (id == GmB_Online) ? world_online_state() : (world_online_password_on() ? 2 : 0);
        const float h = fminf(26.0f * u, (r->y1 - r->y0) * 0.5f);
        struct GmR sw = {r->x1 - ox - 20.0f * u - 2.0f * h, (r->y0 + r->y1) * 0.5f - oy - h * 0.5f, r->x1 - ox - 20.0f * u,
            (r->y0 + r->y1) * 0.5f - oy + h * 0.5f};
        float on = (os == 2) ? 1.0f : (os == 1) ? 0.5f : 0.0f;
        gm_switch(c, st, &sw, on, false);
        const char *t = (os == 2) ? world_text("On") : (os == 1) ? "..." : world_text("Off");
        ui_text_box(c, UiF_Body, 15.0f * u, sw.x0 - 70.0f * u, sw.y0, 60.0f * u, h, 2, (os == 2) ? UM_GOLD_HI : UM_DIM, 0.0f,
            !st->flat, t);
    }
}

/** A picture's grey copy (greyed out), made once for each picture. */
static const unsigned char *gm_grey_of(const unsigned char *pic, int iw, int ih)
{
    static const unsigned char *src[8];
    static unsigned char *grey[8];
    for (int i = 0; i < 8; i++)
    {
        if (src[i] == pic)
            return grey[i];
        if (src[i] != NULL)
            continue;
        unsigned char *g = (unsigned char *)malloc((size_t)iw * ih * 4);
        if (g == NULL)
            return pic;
        for (int p = 0; p < iw * ih; p++)
        {
            const unsigned char *s = pic + (size_t)p * 4;
            const unsigned char l = (unsigned char)((s[0] * 3 + s[1] * 6 + s[2]) / 10);
            g[(size_t)p * 4] = g[(size_t)p * 4 + 1] = g[(size_t)p * 4 + 2] = l;
            g[(size_t)p * 4 + 3] = s[3];
        }
        src[i] = pic;
        grey[i] = g;
        return g;
    }
    return pic;
}

/** A Computer Assist icon in a well: the modern menus' picture for it (the user's, without the pedestal; else the game's
 *  sprite without it), the chosen kind's frame lit and the others a little darker; greyed: a grey copy, no frame lit. */
static void gm_paint_assist(struct UiCanvas *c, const struct UmStyle *st, int k, float ox, float oy, int mx, int my)
{
    const struct GmR *r = &gm.assist_r[k];
    const float u = st->u;
    const float x0 = r->x0 - ox, y0 = r->y0 - oy, x1 = r->x1 - ox, y1 = r->y1 - oy;
    const TbBool off = (gm_assist_off() != NULL);
    const int s = off ? UmS_Normal : gm_hit_state(GmH_Assist, -1, k, mx, my);
    const TbBool chosen = (gm_assist_slot() == k);
    const float rad = st->flat ? 0.0f : 9.0f * u;
    um_well(c, st, x0, y0, x1, y1, rad);
    um_frame(c, st, x0, y0, x1, y1, rad, !off && (chosen || (s != UmS_Normal)));
    const float d = (s == UmS_Down) ? 1.0f * u : 0.0f, m = 7.0f * u;
    const float gain = off ? 0.6f : (s == UmS_Hot) ? 1.18f : (s == UmS_Down) ? 0.9f : chosen ? 1.0f : 0.78f;
    const long spr = (long)gm_assist_type(k)->sprite_idx;
    int iw = 0, ih = 0;
    const unsigned char *pic = world_ui_menu_icon(spr, &iw, &ih);
    if ((pic == NULL) || (iw <= 0) || (ih <= 0))
    {
        /* (no picture: the game's own sprite, its "on" frame for the chosen kind) */
        um_icon_draw(c, spr + (chosen ? 0 : 1), x0 + m, y0 + m + d, x1 - m, y1 - m + d, 0.94f, off ? 0.38f : gain);
        return;
    }
    if (off)
        pic = gm_grey_of(pic, iw, ih);
    /* (a whole number of its pixels when near, as the side panel's icons) */
    const float fit_f = fminf((x1 - x0 - 2.0f * m) * 0.94f / (float)iw, (y1 - y0 - 2.0f * m) * 0.94f / (float)ih);
    const int kk = (int)floorf(fit_f);
    const float fit = ((kk >= 1) && ((float)kk >= fit_f * 0.75f)) ? (float)kk : fit_f;
    const int dw = max(1, (int)((float)iw * fit)), dh = max(1, (int)((float)ih * fit));
    ui_image_gain(c, (int)floorf((x0 + x1 - (float)dw) * 0.5f + 0.5f), (int)floorf((y0 + y1 - (float)dh) * 0.5f + d + 0.5f), dw, dh,
        pic, iw, ih, gain);
}

static void gm_paint_base(struct UiCanvas *c, const struct UmStyle *st, float ox, float oy)
{
    const float u = st->u;
    um_window(c, st, gm.win.x0 - ox, gm.win.y0 - oy, gm.win.x1 - ox, gm.win.y1 - oy);
    const char *t = world_text(gm_page_title(gm.page));
    const float w = gm.win.x1 - gm.win.x0, tx = gm.win.x0 - ox + 24.0f * u;
    ui_text_box(c, UiF_Head, ui_text_fit(UiF_Head, 30.0f * u, 0.8f * u, w - 48.0f * u, t), tx, gm.win.y0 - oy + 16.0f * u,
        w - 48.0f * u, 44.0f * u, 1, UM_BRIGHT, 0.8f * u, !st->flat, t);
    um_rule(c, st, gm.win.x0 - ox + 26.0f * u, gm.win.y0 - oy + 66.0f * u, gm.win.x1 - ox - 26.0f * u);
    if (gm.assist && gm.button_page)
    {
        /* the Computer Assist header: its name between two rules */
        const struct GmR *a = &gm.assist_head;
        const char *ht = world_text("Computer Assist");
        const float sp = 0.5f * u, aw = a->x1 - a->x0;
        const float px = ui_text_fit(UiF_Head, fminf(21.0f * u, (a->y1 - a->y0) * 0.56f), sp, aw * 0.7f, ht);
        const float hw = ui_text_width(UiF_Head, px, sp, ht);
        const float cx = (a->x0 + a->x1) * 0.5f - ox, cy = (a->y0 + a->y1) * 0.5f - oy;
        ui_text_box(c, UiF_Head, px, a->x0 - ox, a->y0 - oy, aw, a->y1 - a->y0, 1, UM_GOLD, sp, !st->flat, ht);
        um_rule(c, st, a->x0 - ox + 4.0f * u, cy, cx - hw * 0.5f - 14.0f * u);
        um_rule(c, st, cx + hw * 0.5f + 14.0f * u, cy, a->x1 - ox - 4.0f * u);
    }
}

static void gm_paint(int mx, int my)
{
    const unsigned long now = (unsigned long)LbTimerClock();
    const struct UmStyle st = {gm.u, um_host_flat()};
    const int m = (int)um_window_margin(&st);
    const float ox = gm.win.x0 - (float)m, oy = gm.win.y0 - (float)m;
    const int cw = (int)ceilf(gm.win.x1 - gm.win.x0) + 2 * m, ch = (int)ceilf(gm.win.y1 - gm.win.y0) + 2 * m;
    char bkey[160];
    snprintf(bkey, sizeof(bkey), "%d %.1f %.1f %d %d %.4f %d", gm.page, (double)gm.win.x0, (double)gm.win.y0, cw, ch,
        (double)gm.u, (int)st.flat);
    gm_host.name = "game_menu";
    gm_host.slot = UmSl_GameMenu;
    TbBool full = um_host_begin(&gm_host, cw, ch, bkey);
    if (um_host_base_begin(&gm_host, bkey))
    {
        ui_canvas_clear(&gm_host.base);
        gm_paint_base(&gm_host.base, &st, ox, oy);
        full = true;
    }
    struct UmPart parts[UM_PARTS];
    int np = 0;
    char vb[96];
    if (gm.button_page)
    {
        for (int b = 0; b < gm.nbtn; b++)
        {
            const struct GmR *r = &gm.btn_r[b];
            um_part(parts, &np, 1.0f, 0.0f, r->x0 - ox, r->y0 - oy, r->x1 - r->x0, r->y1 - r->y0, 18.0f * gm.u,
                um_hash("b %d %d %d %u", b, gm.btn[b], gm_hit_state(GmH_Button, -1, gm.btn[b], mx, my),
                    (unsigned)gm_btn_look(gm.btn[b])));
        }
        for (int k = 0; gm.assist && (k < COMPUTER_ASSIST_TYPES_COUNT); k++)
        {
            const struct GmR *r = &gm.assist_r[k];
            um_part(parts, &np, 1.0f, 0.0f, r->x0 - ox, r->y0 - oy, r->x1 - r->x0, r->y1 - r->y0, 12.0f * gm.u,
                um_hash("a %d %d %d %d %d", k, gm_hit_state(GmH_Assist, -1, k, mx, my), (int)(gm_assist_slot() == k),
                    (int)(gm_assist_off() != NULL), (int)gm_assist_type(k)->sprite_idx));
        }
    } else
    {
        for (int k = 0; k < gm.shown; k++)
        {
            const int r = gm.first[gm.page] + k;
            const struct GmRow *row = &gm.rows[r];
            const struct GmR *R = &gm_row_r[r];
            uint32_t h;
            if (row->opt == -2)
            {
                const struct CatalogueEntry *centry = SaveManager_Entry(row->key);
                h = um_hash("s %d %d %s %d %d %s %d", k, row->key, gm_slot_used(row->key) ? centry->textname : "",
                    gm_hit_state(GmH_Slot, -1, row->key, mx, my), (int)(gm.sl_edit == row->key),
                    (gm.sl_edit == row->key) ? gm.sl_text : "", (gm.sl_edit == row->key) ? (int)((LbTimerClock() / 530) & 1) : 0);
            } else if (row->opt < 0)
            {
                char kt[128];
                h = um_hash("k %d %d %s %d %d %d", k, row->key, gm_key_text(row->key, kt, sizeof(kt)),
                    gm_hit_state(GmH_Key, -1, row->key, mx, my), (int)(gm.defining && (gm.defining_key == row->key)),
                    (int)defined_keys_that_have_been_swapped[row->key]);
            } else
            {
                const int i = row->opt;
                const struct GmOpt *o = &gm_opts[i];
                const char *v = ((o->kind == GmK_Head) || (o->kind == GmK_Note) || (o->kind == GmK_Link)) ? gm_assist_text(o) :
                    gm_value_text(i, vb, sizeof(vb));
                int states = 0;
                for (int t = GmH_Row; t <= GmH_Link; t++)
                    states = states * 3 + gm_hit_state(t, i, (t == GmH_Link) ? o->link : 0, mx, my);
                h = um_hash("o %d %d %s %d %d %d %d %d %s %d %d", k, i, v, states, (int)(gm.hot_opt == i), (int)(gm.drag_opt == i),
                    (int)(gm.typing == i), (int)gm_pending(i), (gm.typing == i) ? gm.typed : "",
                    (gm.typing == i) ? (int)((LbTimerClock() / 530) & 1) + 2*ui_edit_all_selected() : 0, (int)(gm_off_reason(i) != NULL));
            }
            um_part(parts, &np, 1.0f, 0.0f, R->x0 - ox, R->y0 - oy, R->x1 - R->x0, R->y1 - R->y0, 12.0f * gm.u, h);
        }
        um_part(parts, &np, 1.0f, 0.0f, gm.bar.x0 - ox - 4.0f, gm.bar.y0 - oy, gm.bar.x1 - gm.bar.x0 + 8.0f,
            gm.bar.y1 - gm.bar.y0, 2.0f, um_hash("bar %d %d %d %d", gm.first[gm.page], gm.max_first, (int)gm.bar_drag,
                gm_hit_state(GmH_Bar, -1, 0, mx, my)));
        char list[400];
        gm_restart_list(list, sizeof(list));
        um_part(parts, &np, 1.0f, 0.0f, gm.back.x0 - ox, gm.back.y0 - oy, gm.win.x1 - gm.back.x0 - 20.0f * gm.u,
            gm.back.y1 - gm.back.y0, 18.0f * gm.u, um_hash("foot %d %s %d %d", gm.page, list, gm_hit_state(GmH_Back, -1, 0, mx, my), (int)(gm.sl_edit >= 0)));
        if (np >= UM_PARTS)
            full = true;
    }
    if (um_host_parts(&gm_host, parts, np, full))
    {
        if (gm.button_page)
        {
            for (int b = 0; b < gm.nbtn; b++)
                gm_paint_button(&gm_host.canvas, &st, b, ox, oy, mx, my);
            for (int k = 0; gm.assist && (k < COMPUTER_ASSIST_TYPES_COUNT); k++)
                gm_paint_assist(&gm_host.canvas, &st, k, ox, oy, mx, my);
        } else
        {
            for (int k = 0; k < gm.shown; k++)
                gm_paint_row(&gm_host.canvas, &st, gm.first[gm.page] + k, ox, oy, mx, my);
            gm_paint_bar(&gm_host.canvas, &st, ox, oy, mx, my);
            gm_paint_foot(&gm_host.canvas, &st, ox, oy, mx, my);
        }
        um_host_parts_end(&gm_host);
        um_host_painted(&gm_host, now);
    }
    um_host_show(&gm_host, (int)ox, (int)oy);
}

/******************************************************************************/
/* The tooltip: what the option under the pointer does, each of its choices, and what its change waits for */

static void gm_test(TbBool ingame);
static void gm_test_shot(void);

static struct {
    int kind;           /* 0 none, 1 an option, 2 a key, 3 a button, 4 a Computer Assist icon */
    int id;
    unsigned long since;
    struct GmR r;       /* what it is about (placed beside it) */
    int forced_opt;     /* test hook: this option's tooltip (-1: none) */
} gm_tipst = {0, 0, 0, {0, 0, 0, 0}, -1};

static void gm_hover(int mx, int my)
{
    int kind = 0, id = 0;
    struct GmR r = {0, 0, 0, 0};
    const struct GmHit *h = gm_hit_at((float)mx, (float)my);
    if ((h != NULL) && (gm.drag_opt < 0) && !gm.bar_drag)
    {
        if (h->kind == GmH_Button)
        {
            kind = 3;
            id = h->arg;
        } else if (h->kind == GmH_Assist)
        {
            kind = 4;
            id = h->arg;
        } else if ((h->opt >= 0) && (h->kind != GmH_Bar) && (h->kind != GmH_Back))
        {
            kind = 1;
            id = h->opt;
        } else if ((h->kind == GmH_Row) || (h->kind == GmH_Key))
        {
            kind = 2;
            id = h->arg;
        }
        if (kind != 0)
        {
            r = h->r;
            /* (an option's row, not just its control) */
            for (int i = 0; i < gm.nhit; i++)
                if ((gm.hit[i].kind == GmH_Row) && (((kind == 1) && (gm.hit[i].opt == id)) || ((kind == 2) && (gm.hit[i].opt < 0) &&
                    (gm.hit[i].arg == id))))
                    r = gm.hit[i].r;
        }
    }
    if (gm_tipst.forced_opt >= 0)
    {
        for (int i = 0; i < gm.nhit; i++)
            if ((gm.hit[i].kind == GmH_Row) && (gm.hit[i].opt == gm_tipst.forced_opt))
            {
                kind = 1;
                id = gm_tipst.forced_opt;
                r = gm.hit[i].r;
                break;
            }
    }
    if ((kind != gm_tipst.kind) || (id != gm_tipst.id))
    {
        gm_tipst.kind = kind;
        gm_tipst.id = id;
        gm_tipst.since = (unsigned long)LbTimerClock() - ((gm_tipst.forced_opt >= 0) ? 1000UL : 0UL);
    }
    gm_tipst.r = r;
    gm.hot_opt = (kind == 1) ? id : -1;
}

static const char *gm_button_tip(int b)
{
    switch (b)
    {
    case GmB_Resume: return "Back to the game.";
    case GmB_Options: return "The game's settings: Game, Video, Sound, and Mouse & Keyboard.";
    case GmB_QuitMenu: return "Leaves this world for the main menu. Your world is saved.";
    case GmB_QuitDesktop: return "Closes the game. Your world is saved.";
    case GmB_Online: return "Opens your world to other players: it is listed on the World List and on your network by "
        "its name. While Online it keeps running when this menu is open, and plays by multiplayer's rules. A world is "
        "offline each time it is loaded.";
    case GmB_PassToggle: return "Players who join your world must type this password. It is kept for every world you "
        "open; the players already in a world stay.";
    case GmB_PassField: return "The password others type to join your world. Enter keeps it.";
    case GmB_Game: return "Language, the game's speed, replays, and the worlds' rules.";
    case GmB_Video: return "The screen, the graphics and the size of the interface. Changes show at once behind the menu.";
    case GmB_Sound: return "Volumes, music and the dungeon's sounds.";
    case GmB_Assist: return "Review the current plan, attack forecast, progression choices and permissions.";
    case GmB_Input: return "The mouse, the cursor, Possession's controls, and the keys.";
    case GmB_Back: return gm.front ? "Back to the main menu." : "Back to the Game Menu.";
    default: return "";
    }
}

/** Lines no wider than w (painted when c is given); the number of lines. */
static int gm_wrap(struct UiCanvas *c, int font, float px, float x, float y, float w, float lh, UiColour col, TbBool shadow,
    const char *text)
{
    char buf[480];
    int lines = 0;
    const char *p = text;
    while (*p != '\0')
    {
        const int best = ui_text_line_bytes(font, px, w, p, buf, sizeof(buf));
        if (best <= 0)
            break;
        if (c != NULL)
            ui_text(c, font, px, x, y + (float)lines * lh + lh * 0.74f, col, 0.0f, shadow, buf);
        lines++;
        p += best;
        while (*p == ' ')
            p++;
    }
    return lines;
}

#define GM_TIP_LINES 24
struct GmTipLine {
    const char *text;
    int font;
    float px, gap;
    UiColour col;
    TbBool dot;
};

/** A Computer Assist kind's text from the game (its name and what it does) without the classic panel's click hint
 *  ("LMB select.") and its bracketed number. */
static const char *gm_assist_desc(int k, char *buf, size_t n)
{
    snprintf(buf, n, "%s", get_string(gm_assist_type(k)->tooltip_stridx));
    char *q = strchr(buf, '[');
    if (q != NULL)
        *q = '\0';
    q = strstr(buf, "LMB");
    if (q != NULL)
        *q = '\0';
    size_t len = strlen(buf);
    while ((len > 0) && ((buf[len - 1] == ' ') || ((unsigned char)buf[len - 1] < 32)))
        buf[--len] = '\0';
    return buf;
}

/** The kind's name for the tip's header and what it does for its body (the user, 2026-12-09: the header said "Computer
 *  Assist" over every icon). The game's text is "<name>: <what it does>" in every language file; without a colon the
 *  header stays "Computer Assist" and the body is the whole text. */
static void gm_assist_head_body(int k, char *head, char *body, size_t n)
{
    char all[320];
    gm_assist_desc(k, all, sizeof(all));
    snprintf(head, n, "%s", world_text("Computer Assist"));
    snprintf(body, n, "%s", all);
    char *colon = strchr(all, ':');
    if ((colon == NULL) || (colon == all) || (colon - all > 80))
        return;
    const char *rest = colon + 1;
    while ((*rest == ' ') || (*rest == '\t'))
        rest++;
    if (*rest == '\0')
        return;
    *colon = '\0';
    size_t hl = strlen(all);
    while ((hl > 0) && (all[hl - 1] == ' '))
        all[--hl] = '\0';
    /* (the user, 2026-12-09: "leave out Assistant": "Aggressive Computer", not "Aggressive Computer Assistant") */
    const char *const word = " Assistant";
    const size_t wl = strlen(word);
    if ((hl > wl) && (strcmp(all + hl - wl, word) == 0))
    {
        hl -= wl;
        all[hl] = '\0';
    }
    snprintf(head, n, "%s", all);
    snprintf(body, n, "%s", rest);
}

const char *world_game_menu_assist_off(void)
{
    return gm_assist_off();
}

TbBool world_game_menu_assist_tip(int k, char *head, char *body, size_t n)
{
    if ((k < 0) || (k >= COMPUTER_ASSIST_TYPES_COUNT) || (n == 0))
        return false;
    gm_assist_head_body(k, head, body, n);
    return true;
}

static int gm_tip_build(struct GmTipLine *L, char (*bufs)[640])
{
    int n = 0, nb = 0;
#define TL(t, f, p, g, c, d) do { if (n < GM_TIP_LINES) { L[n].text = (t); L[n].font = (f); L[n].px = (p); L[n].gap = (g); \
    L[n].col = (c); L[n].dot = (d); n++; } } while (0)
    if (gm_tipst.kind == 3)
    {
        TL(world_text(gm_button_label(gm_tipst.id)), UiF_Head, 19.0f, 0.0f, UM_GOLD, false);
        TL(world_text(gm_button_tip(gm_tipst.id)), UiF_Body, 15.5f, 6.0f, UM_TEXT, false);
        return n;
    }
    if (gm_tipst.kind == 4)
    {
        /* (the kind's own text, as the classic Computer Assist panel's tooltip: its name over what it does) */
        gm_assist_head_body(gm_tipst.id, bufs[nb], bufs[nb + 1], sizeof(bufs[nb]));
        TL(bufs[nb], UiF_Head, 19.0f, 0.0f, UM_GOLD, false);
        TL(bufs[nb + 1], UiF_Body, 15.5f, 6.0f, UM_TEXT, false);
        nb += 2;
        if (gm_plan.ready && gm_plan.mode==gm_tipst.id && gm_assist_slot()==gm_tipst.id && !gm_assist_off())
        {
            TL(gm_plan.task_text, UiF_Body, 15.5f, 8.0f, UM_GOLD, false);
            TL(gm_plan.forecast_text, UiF_Body, 14.5f, 5.0f, UM_TEXT, false);
            TL(gm_plan.advice_text, UiF_Body, 14.5f, 5.0f, UM_DIM, false);
            return n;
        }
        TL(world_text((gm_assist_slot() == gm_tipst.id) ? "The kind your assistant is now. Its button on the side panel turns it on and off." :
            "Click to make your assistant this kind. Its button on the side panel turns it on and off."), UiF_Body, 14.5f, 8.0f,
            UIC(214, 190, 140, 255), false);
        const char *off = gm_assist_off();
        if (off != NULL)
            TL(world_text(off), UiF_Body, 14.5f, 8.0f, UM_DIM, false);
        return n;
    }
    if (gm_tipst.kind == 2)
    {
        TL(get_string(game_key_settings[gm_tipst.id].string_id), UiF_Head, 19.0f, 0.0f, UM_GOLD, false);
        char kt[128];
        snprintf(bufs[nb], sizeof(bufs[nb]), world_text("Now: %s. Click it, then press the new key (with Shift, Ctrl or Alt if you like). Escape "
            "or a right-click cancels. A key another action had is swapped with it."), gm_key_text(gm_tipst.id, kt, sizeof(kt)));
        TL(bufs[nb], UiF_Body, 15.5f, 6.0f, UM_TEXT, false);
        nb++;
        return n;
    }
    const int i = gm_tipst.id;
    const struct GmOpt *o = &gm_opts[i];
    TL(world_text(o->label), UiF_Head, 19.0f, 0.0f, UM_GOLD, false);
    if (o->tip != NULL)
        TL(world_text(o->tip), UiF_Body, 15.5f, 6.0f, UM_TEXT, false);
    const int cur = gm_get(i);
    if (o->special == GmX_Resolution)
    {
        static const char *const kinds[4] = {
            "Match Desktop - a borderless window over the whole screen, at the desktop's size (the default).",
            "Fullscreen (Match Desktop) - the screen given to the game alone, at the desktop's size.",
            "<size>, Fullscreen - the screen given to the game alone, at that size.",
            "<size>, Windowed - a window of that size."};
        const char *v = ((cur >= 0) && (cur < gm.nres)) ? gm.res_value[cur] : "";
        const size_t vl = strlen(v);
        const int ck = gm_eq(v, "DESKTOP") ? 0 : gm_eq(v, "DESKTOP_FULL") ? 1 :
            ((vl > 0) && ((v[vl - 3 < vl ? vl - 3 : 0] == 'w') || (v[vl - 3 < vl ? vl - 3 : 0] == 'W'))) ? 3 : 2;
        for (int k = 0; k < 4; k++)
            TL(world_text(kinds[k]), UiF_Body, 14.5f, (k == 0) ? 8.0f : 2.0f, (k == ck) ? UM_GOLD_HI : UM_SOFT, k == ck);
    } else if ((o->kind == GmK_Choice) && (o->nch > 0) && (o->ch[0].tip != NULL))
    {
        for (int k = 0; (k < o->nch) && (nb < 16); k++)
        {
            snprintf(bufs[nb], sizeof(bufs[nb]), "%s - %s", gm_choice_label(o, k), (o->ch[k].tip != NULL) ? world_text(o->ch[k].tip) : "");
            TL(bufs[nb], UiF_Body, 14.5f, (k == 0) ? 8.0f : 2.0f, (k == cur) ? UM_GOLD_HI : UM_SOFT, k == cur);
            nb++;
        }
    }
    switch (o->when)
    {
    case GmW_Restart:
        TL(world_text("Takes effect after the game is restarted."), UiF_Body, 14.5f, 8.0f, UM_EMBER, false);
        break;
    case GmW_Launcher:
        TL(world_text("Saved with the launcher's settings: takes effect the next time the launcher starts the game."), UiF_Body,
            14.5f, 8.0f, UM_EMBER, false);
        break;
    case GmW_World:
        TL(world_text("Takes effect when a world is next loaded."), UiF_Body, 14.5f, 8.0f, UIC(214, 190, 140, 255), false);
        break;
    default:
        break;
    }
    if ((o->special == GmX_Resolution) && gm.front)
        TL(world_text("Your worlds start in it."), UiF_Body, 14.5f, 8.0f, UIC(214, 190, 140, 255), false);
    const char *off = gm_off_reason(i);
    if (off != NULL)
        TL(world_text(off), UiF_Body, 14.5f, 8.0f, UM_DIM, false);
#undef TL
    return n;
}

static void gm_tip(void)
{
    if ((gm_tipst.kind == 0) || (gm.drag_opt >= 0) || gm.bar_drag || (gm.typing >= 0) || gm.defining)
        return;
    if ((unsigned long)LbTimerClock() - gm_tipst.since < 400UL)
        return;
    struct GmTipLine L[GM_TIP_LINES];
    static char bufs[16][640];
    const int n = gm_tip_build(L, bufs);
    if (n <= 0)
        return;
    const float u = gm.u, pad = 16.0f * u;
    const float SW = gm.safe.x1 - gm.safe.x0;
    const float tw = fminf(fmaxf(300.0f * u, 440.0f * u), SW - 24.0f * u), iw = tw - 2.0f * pad;
    float th = 2.0f * pad;
    for (int k = 0; k < n; k++)
    {
        const float px = L[k].px * u, lh = px * 1.35f, ind = L[k].dot ? 0.0f : 0.0f;
        th += L[k].gap * u + (float)gm_wrap(NULL, L[k].font, px, 0.0f, 0.0f, iw - ind - 12.0f * u * (L[k].px < 15.0f), lh,
            0, false, L[k].text) * lh;
    }
    /* beside the window (or the button), else over the other half of the screen */
    const struct GmR *about = &gm_tipst.r;
    float x, y;
    const float gap = 14.0f * u;
    if (gm.win.x1 + gap + tw <= gm.safe.x1)
        x = gm.win.x1 + gap;
    else if (gm.win.x0 - gap - tw >= gm.safe.x0)
        x = gm.win.x0 - gap - tw;
    else
        x = gm.safe.x0 + (SW - tw) * 0.5f;
    if ((x >= gm.win.x1) || (x + tw <= gm.win.x0))
        y = (about->y0 + about->y1) * 0.5f - th * 0.5f;
    else
        y = ((about->y0 + about->y1) * 0.5f < (gm.safe.y0 + gm.safe.y1) * 0.5f) ? (about->y1 + gap) : (about->y0 - gap - th);
    y = fmaxf(gm.safe.y0 + 8.0f * u, fminf(y, gm.safe.y1 - 8.0f * u - th));
    const struct UmStyle st = {u, um_host_flat()};
    const int m = (int)um_window_margin(&st);
    const int cw = (int)ceilf(tw) + 2 * m, ch = (int)ceilf(th) + 2 * m;
    const float ox = floorf(x) - (float)m, oy = floorf(y) - (float)m;
    char key[200];
    snprintf(key, sizeof(key), "%d %d %d %d %d %.4f %d %s", gm_tipst.kind, gm_tipst.id, (gm_tipst.kind == 1) ? gm_get(gm_tipst.id) :
        (gm_tipst.kind == 4) ? gm_assist_slot() * 2 + (int)(gm_assist_off() != NULL) : 0,
        (gm_tipst.kind == 1) ? (int)gm_pending(gm_tipst.id) : 0, cw * 10000 + ch, (double)u, (int)st.flat,
        (gm_tipst.kind == 1) ? gm.val[gm_tipst.id] : "");
    gm_tip_host.name = "game_menu_tip";
    gm_tip_host.slot = UmSl_GameMenuTip;
    if (um_host_begin(&gm_tip_host, cw, ch, key))
    {
        const unsigned long t0 = (unsigned long)LbTimerClock();
        struct UiCanvas *c = &gm_tip_host.canvas;
        const float x0 = (float)m, y0 = (float)m;
        um_window(c, &st, x0, y0, x0 + tw, y0 + th);
        /* (solid: over the Options window, its rows and scroll bar mustn't show through the tip's text) */
        if (!st.flat)
        {
            ui_fill_rrect(c, x0 + 1.0f, y0 + 1.0f, x0 + tw - 1.0f, y0 + th - 1.0f, 15.0f * u, UIC(30, 18, 14, 255),
                UIC(12, 8, 7, 255), false);
            ui_fill_rrect(c, x0 + 1.0f, y0 + 1.0f, x0 + tw - 1.0f, y0 + 72.0f * u, 15.0f * u, UIC(255, 190, 130, 26),
                UIC(255, 190, 130, 0), false);
        }
        float yy = y0 + pad;
        for (int k = 0; k < n; k++)
        {
            const float px = L[k].px * u, lh = px * 1.35f;
            const float ind = (L[k].px < 15.0f) ? 12.0f * u : 0.0f; /* (a choice: indented, the current one marked) */
            yy += L[k].gap * u;
            if (L[k].dot)
            {
                const float r = 3.0f * u, cy = yy + lh * 0.5f;
                ui_fill_rrect(c, x0 + pad + 2.0f * u, cy - r, x0 + pad + 2.0f * u + 2.0f * r, cy + r, st.flat ? 0.0f : r,
                    UM_GOLD_HI, UM_GOLD_HI, false);
            }
            const int lines = gm_wrap(c, L[k].font, px, x0 + pad + ind, yy, iw - ind, lh, L[k].col, !st.flat, L[k].text);
            yy += (float)lines * lh;
        }
        um_host_painted(&gm_tip_host, t0);
    }
    um_host_show(&gm_tip_host, (int)ox, (int)oy);
}

/******************************************************************************/
/* The classic look (WINDOW_STYLE=CLASSIC; the user, 2026-12-16: "Rework the Game Menu/Pause menu. It is missing options
   that the modern menu has. Add "Options" with its content, "Quit to Main Menu", "Quit to Desktop", The password toggle
   and its input box. The remove the original icons." and "Options in the Main Menu should be reworked into the one that
   the Modern UI has." - "Do it all using the original game's ui textures and design to keep the vanilla feel."): the
   same pages, places, clicks and tooltips, drawn into the game's palette screen with its own sprites and lettering. In a
   game in the side panel's dress (the ornate frame, the gold bars lit under the pointer, the slider and its jewel, the
   Options' ticks, the Load and Save scroll bar, the message box for the tooltips); in the main menu in the frontend's
   (its plaques, its scroll box, its slider and scroll bar, its fonts). */

void draw_slider64k(long scr_x, long scr_y, int units_per_px, long width); /* (frontend.cpp) */

static TbBool gm_classic(void)
{
    return (window_style == WinStyle_Classic);
}

static TbBool cg_front; /* (the frontend's dress: the main menu's Options) */

/** The palette's colour nearest (r, g, b): the frontend's palette there, else the game's. */
static TbPixel cg_rgb(int r, int g, int b)
{
    static const unsigned char *pal_of = NULL;
    static uint32_t key[40];
    static TbPixel val[40];
    static int n = 0;
    const unsigned char *pal = (cg_front || (ui_blit_palette == frontend_palette)) ? frontend_palette : engine_palette;
    if (pal == NULL)
        return 0;
    if (pal != pal_of)
    {
        pal_of = pal;
        n = 0;
    }
    const uint32_t k = ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
    for (int i = 0; i < n; i++)
        if (key[i] == k)
            return val[i];
    int best = 0;
    long bd = 0x7fffffffL;
    for (int i = 0; i < 256; i++)
    {
        const long dr = pal[i * 3] * 4 - r, dg = pal[i * 3 + 1] * 4 - g, db = pal[i * 3 + 2] * 4 - b;
        const long d = dr * dr * 3 + dg * dg * 4 + db * db * 2;
        if (d < bd)
        {
            bd = d;
            best = i;
        }
    }
    if (n < 40)
    {
        key[n] = k;
        val[n] = (TbPixel)best;
        n++;
    }
    return (TbPixel)best;
}

enum CgInk { CgI_Bright = 0, CgI_Dim, CgI_Gold, CgI_Hot, CgI_Ember, CgI_Grey };

static TbPixel cg_ink(int ink)
{
    switch (ink)
    {
    case CgI_Dim: return cg_front ? cg_rgb(150, 122, 92) : world_window_ink(WwI_Dim);
    case CgI_Gold: return cg_front ? cg_rgb(232, 182, 82) : world_window_ink(WwI_Gold);
    case CgI_Hot: return cg_rgb(255, 228, 128);
    case CgI_Ember: return cg_rgb(255, 122, 50);
    case CgI_Grey: return cg_rgb(108, 98, 84);
    default: return cg_front ? cg_rgb(238, 222, 192) : world_window_ink(WwI_Bright);
    }
}

/** The frontend's font for an ink: 1 its red, 2 its lit, 3 its dark. */
static int cg_font_of(int ink)
{
    switch (ink)
    {
    case CgI_Hot: case CgI_Gold: return 2;
    case CgI_Dim: case CgI_Grey: return 3;
    default: return 1;
    }
}

/** The frontend's font `font` with its lines px high, made smaller to fit w; returns its units per pixel. */
static int cgf_font(int font, float px, float w, const char *text)
{
    if (frontend_font[font] == NULL)
        return 0;
    LbTextSetFont(frontend_font[font]);
    const int lh = max(1, LbTextLineHeight());
    int upp = max(1, (int)(px * 16.0f / (float)lh + 0.5f));
    const int tw = (text != NULL) ? LbTextStringWidthM(text, upp) : 0;
    if ((tw > (int)w) && (w > 4.0f))
        upp = max(1, upp * (int)w / tw);
    return upp;
}

void cgf_text(int font, float x, float y, float w, float h, int align, float px, const char *text)
{
    if ((text == NULL) || (text[0] == '\0') || (w < 4.0f))
        return;
    const int upp = cgf_font(font, px, w, text);
    if (upp <= 0)
        return;
    const int dh = LbTextLineHeight() * upp / 16;
    const unsigned short flg = RendererGetDrawFlags();
    RendererSetDrawFlags((align == 1) ? Lb_TEXT_HALIGN_CENTER : (align == 2) ? Lb_TEXT_HALIGN_RIGHT : Lb_TEXT_HALIGN_LEFT);
    LbTextSetWindow((int)x, (int)(y + (h - (float)dh) * 0.5f), (int)w, dh);
    LbTextDrawResized(0, 0, upp, text);
    RendererSetDrawFlags(flg);
    LbTextSetWindow(0, 0, MyScreenWidth, MyScreenHeight);
}

/** The plain capitals for a line px high (the modern look's sizes: TrueType ems). */
static int cg_cap(float px)
{
    return max(world_window_plain_cap(), (int)(px * 0.76f + 0.5f));
}

/** Text to be read, on the middle of (x, y, w, h): in a game the plain font in one colour; in the frontend its fonts. */
static void cg_text(float x, float y, float w, float h, int align, int ink, float px, const char *text)
{
    if ((text == NULL) || (text[0] == '\0') || (w < 4.0f))
        return;
    if (cg_front)
    {
        cgf_text(cg_font_of(ink), x, y, w, h, align, px * 1.32f, text);
        return;
    }
    const int cap = cg_cap(px);
    world_window_plain((int)x, (int)(y + (h - (float)cap) * 0.5f), (int)w, cap, align, cg_ink(ink), text);
}

static float cg_text_w(int ink, float px, const char *text)
{
    if (cg_front)
    {
        const int upp = cgf_font(cg_font_of(ink), px * 1.32f, 0.0f, NULL);
        return (upp > 0) ? (float)LbTextStringWidthM(text, upp) : 0.0f;
    }
    return (float)world_window_plain_width(text, cg_cap(px));
}

/** Headings and buttons' words: in a game the game's own gold capitals; in the frontend its fonts (lit: its lit one). */
static void cg_display(float x, float y, float w, float h, int align, float px, TbBool lit, const char *text)
{
    if ((text == NULL) || (text[0] == '\0') || (w < 4.0f))
        return;
    if (cg_front)
    {
        cgf_text(lit ? 2 : 1, x, y, w, h, align, px * 1.25f, text);
        return;
    }
    const int cap = max(8, (int)(px * 0.78f + 0.5f));
    world_window_display((int)x, (int)(y + (h - (float)cap) * 0.5f), (int)w, cap, align, text);
}

static float cg_display_w(float px, const char *text)
{
    if (cg_front)
    {
        const int upp = cgf_font(1, px * 1.25f, 0.0f, NULL);
        return (upp > 0) ? (float)LbTextStringWidthM(text, upp) : 0.0f;
    }
    return (float)world_window_display_width(text, max(8, (int)(px * 0.78f + 0.5f)));
}

/** Splits text at its spaces into lines no wider than w (the last takes what is left). */
static int cg_wrap(int ink, float px, float w, const char *text, char lines[][WORLD_WINDOW_LINE], int max_lines)
{
    if (!cg_front)
        return world_window_plain_wrap(text, cg_cap(px), (int)w, lines, max_lines);
    int n = 0;
    const char *p = text;
    while ((p != NULL) && (*p != '\0') && (n < max_lines))
    {
        while (*p == ' ')
            p++;
        if (*p == '\0')
            break;
        char line[WORLD_WINDOW_LINE] = "";
        size_t len = 0;
        const char *q = p;
        while (*q != '\0')
        {
            const char *e = q;
            while ((*e != '\0') && (*e != ' '))
                e++;
            char cand[WORLD_WINDOW_LINE];
            const size_t wl = (size_t)(e - q);
            if (len + (len ? 1 : 0) + wl >= sizeof(cand))
                break;
            memcpy(cand, line, len);
            size_t cl = len;
            if (cl > 0)
                cand[cl++] = ' ';
            memcpy(cand + cl, q, wl);
            cl += wl;
            cand[cl] = '\0';
            if ((len > 0) && (cg_text_w(ink, px, cand) > w) && (n < max_lines - 1))
                break;
            memcpy(line, cand, cl + 1);
            len = cl;
            q = e;
            while (*q == ' ')
                q++;
        }
        if (len == 0)
            break;
        snprintf(lines[n++], WORLD_WINDOW_LINE, "%s", line);
        p = q;
    }
    return n;
}

static void cg_rule(float x0, float y, float x1)
{
    if (x1 - x0 < 2.0f)
        return;
    LbDrawBox((int)x0, (int)y, (int)(x1 - x0), max(1, (int)(gm.u * 1.4f + 0.5f)),
        cg_front ? cg_rgb(150, 100, 40) : world_window_ink(WwI_Rule));
}

/** A black well with a thin rule round it (lit: the rule bright). */
static void cg_draw_well(float x0, float y0, float x1, float y1, TbBool lit, TbBool front, float unit)
{
    const int x = (int)x0, y = (int)y0, w = (int)(x1 - x0), h = (int)(y1 - y0);
    if ((w <= 2) || (h <= 2))
        return;
    const int lw = max(1, (int)(unit * 1.2f + 0.5f));
    LbDrawBox(x, y, w, h, cg_rgb(front ? 14 : 0, front ? 8 : 0, front ? 4 : 0));
    const TbPixel rule = lit ? cg_ink(CgI_Hot) : (front ? cg_rgb(120, 82, 36) : world_window_ink(WwI_Rule));
    LbDrawBox(x, y, w, lw, rule);
    LbDrawBox(x, y + h - lw, w, lw, rule);
    LbDrawBox(x, y, lw, h, rule);
    LbDrawBox(x + w - lw, y, lw, h, rule);
}

static void cg_well(float x0, float y0, float x1, float y1, TbBool lit)
{
    cg_draw_well(x0, y0, x1, y1, lit, cg_front, gm.u);
}

void cgf_well(float x0, float y0, float x1, float y1, TbBool lit, float unit)
{
    cg_draw_well(x0, y0, x1, y1, lit, true, unit);
}

void cgf_input(float x0, float y0, float x1, float y1, int state, const char *text, const char *hint, int caret)
{
    const float h = y1 - y0, pad = h * 0.28f, w = x1 - x0 - 2.0f * pad;
    cgf_well(x0, y0, x1, y1, caret >= 0 || state == UmS_Hot, h / 40.0f);
    const TbBool empty = (caret < 0) && !*text && (hint != NULL);
    const float px = h * 0.65f;
    cgf_text(empty || state == UmS_Off ? 3 : 1, x0 + pad, y0, w, h, 0, px, empty ? hint : text);
    if ((caret >= 0) && (((LbTimerClock() / 530) & 1) == 0))
    {
        char prefix[64];
        snprintf(prefix, sizeof(prefix), "%.*s", caret, text);
        const int upp = cgf_font(1, px, w, text);
        if (upp > 0)
            LbDrawBox((int)(x0 + pad) + LbTextStringWidthM(prefix, upp), (int)(y0 + h * 0.2f),
                max(1, (int)(h * 0.04f)), (int)(h * 0.6f), cg_ink(CgI_Hot));
    }
}

/** A choice's arrow: a gold triangle with a dark rim, pointing left (dir < 0) or right. */
void cgf_arrow(float x0, float y0, float x1, float y1, int dir, int state, float unit)
{
    const float cx = (x0 + x1) * 0.5f, cy = (y0 + y1) * 0.5f;
    const float hh = (y1 - y0) * 0.27f, hw = hh * 0.78f;
    const TbPixel col = (state == UmS_Off) ? cg_ink(CgI_Grey) : ((state == UmS_Hot) || (state == UmS_Down)) ?
        cg_ink(CgI_Hot) : cg_rgb(204, 150, 60);
    const float o = fmaxf(1.0f, unit * 1.3f);
    for (int pass = 0; pass < 2; pass++)
    {
        const float g = pass ? 0.0f : o, H = hh + g, W = 2.0f * hw + 2.0f * g;
        const float base = (dir < 0) ? (cx + hw + g) : (cx - hw - g);
        for (int y = (int)floorf(cy - H); y < (int)ceilf(cy + H); y++)
        {
            const float t = 1.0f - fabsf(((float)y + 0.5f - cy) / H);
            if (t <= 0.0f)
                continue;
            const float len = W * t;
            const float xa = (dir < 0) ? base - len : base, xb = (dir < 0) ? base : base + len;
            if (xb - xa >= 0.5f)
                LbDrawBox((int)xa, y, max(1, (int)(xb - xa + 0.5f)), 1, pass ? col : cg_rgb(0, 0, 0));
        }
    }
}

/* the frontend's plaques: huge (left, middles, right; 46 high) for long ones, large (left, right; 40) for short ones */
void cgf_button(float x0, float y0, float x1, float y1, int state, float px, const char *label)
{
    static const int anim[8] = {0, 1, 2, 3, 4, 3, 2, 1};
    const float W = x1 - x0, H = y1 - y0;
    const TbBool off = (state == UmS_Off);
    const TbBool hot = !off && ((state == UmS_Hot) || (state == UmS_Down));
    const int fr = hot ? anim[(LbTimerClock() / 100) & 7] : 4;
    const TbBool huge = (W >= H * 5.0f);
    const long l = huge ? GFS_hugebutton_a01l + 3 * fr : GFS_largebutton_a01l + 2 * fr;
    const long c = huge ? l + 1 : 0, rr = huge ? l + 2 : l + 1;
    const struct TbSprite *sl = get_frontend_sprite(l), *sr = get_frontend_sprite(rr);
    const struct TbSprite *sc = (c != 0) ? get_frontend_sprite(c) : NULL;
    if ((sl == NULL) || (sr == NULL) || (sl->SHeight == 0))
        return;
    /* Fit the sprite pieces to the actual hit rectangle. Rounding the number of middle
       pieces alone can push the end caps into the adjacent button. */
    const int x = (int)x0, y = (int)y0, w = (int)x1 - x, h = (int)y1 - y;
    if ((w < 2) || (h < 1))
        return;
    const float scale = H / (float)sl->SHeight;
    const int ends = sl->SWidth + sr->SWidth;
    const int n = ((sc != NULL) && (sc->SWidth > 0)) ?
        max(0, (int)((W / scale - (float)ends) / (float)sc->SWidth + 0.5f)) : 0;
    const int total = max(1, ends + (n ? n * sc->SWidth : 0));
    int at = w * sl->SWidth / total;
    LbSpriteDrawScaled(x, y, sl, at, h);
    for (int i = 1; i <= n; i++)
    {
        const int next = w * (sl->SWidth + i * sc->SWidth) / total;
        LbSpriteDrawScaled(x + at, y, sc, next - at, h);
        at = next;
    }
    LbSpriteDrawScaled(x + at, y, sr, w - at, h);
    const float d = (state == UmS_Down) ? fmaxf(1.0f, H / 44.0f) : 0.0f;
    const float pad = fminf(0.15f * W, H * 0.48f);
    cgf_text(off ? 3 : hot ? 2 : 1, x0 + pad, y0 + d, W - 2.0f * pad, H, 1, px, label);
}

static void cgf_plaque(const struct GmR *r, int state, TbBool off, float px, const char *label)
{
    cgf_button(r->x0, r->y0, r->x1, r->y1, off ? UmS_Off : state, px, label);
}

/** A button: in a game the side panel's gold bar (lit under the pointer) with its word in the game's capitals; in the
 *  frontend its plaque. Returns the room for its word (x0, x1). */
static void cg_button(const struct GmR *r, int state, TbBool off, int align, const char *label)
{
    const float H = r->y1 - r->y0;
    if (cg_front)
    {
        cgf_plaque(r, state, off, H * 0.56f, label);
        return;
    }
    const struct TbSprite *spr = get_button_sprite(GBS_frontend_button_std_c);
    if ((spr == NULL) || (spr->SHeight == 0))
        return;
    const int x = (int)r->x0, y = (int)r->y0, w = (int)(r->x1 - r->x0);
    const int bu = max(1, (int)(H * 16.0f / (float)spr->SHeight));
    if (w < 72 * bu / 16)
        return;
    draw_bar64k(x, y, bu, w);
    if (!off && ((state == UmS_Hot) || (state == UmS_Down)))
    {
        const int rim = 6 * bu / 16;
        draw_lit_bar64k(x - rim, y - rim, bu, w + rim);
    }
    const float d = (state == UmS_Down) ? fmaxf(1.0f, gm.u) : 0.0f;
    cg_display(r->x0 + H * 0.55f, r->y0 + d, (r->x1 - r->x0) - H * 1.1f, H, align, H * 0.67f, false, label);
}

/** The frontend's scroll box (its textured area and thin rim) over (x0, y0, x1, y1): a row of corner, middles and corner
 *  for its top, as many of its thin rows as its height takes, and its bottom; each piece stretched a little to fit. */
static void cgf_box_row(long first, float x0, float y, float x1, int h, int upp)
{
    const struct TbSprite *l = get_frontend_sprite(first), *r = get_frontend_sprite(first + 5);
    const struct TbSprite *c = get_frontend_sprite(first + 1);
    if ((l == NULL) || (r == NULL) || (c == NULL) || (c->SWidth == 0) || (h <= 0))
        return;
    const int lw = max(1, l->SWidth * upp / 16), rw = max(1, r->SWidth * upp / 16);
    LbSpriteDrawScaled((int)x0, (int)y, l, lw, h);
    const float span = (x1 - x0) - (float)(lw + rw);
    const int n = max(1, (int)(span / ((float)c->SWidth * (float)upp / 16.0f) + 0.5f));
    for (int i = 0; i < n; i++)
    {
        const int xa = (int)(x0 + (float)lw + span * (float)i / (float)n);
        const int xb = (int)(x0 + (float)lw + span * (float)(i + 1) / (float)n);
        if (xb > xa)
            LbSpriteDrawScaled(xa, (int)y, get_frontend_sprite(first + 1 + (i & 3)), xb - xa, h);
    }
    LbSpriteDrawScaled((int)(x1 - (float)rw), (int)y, r, rw, h);
}

void cgf_box(float x0, float y0, float x1, float y1, float unit)
{
    const int upp = max(4, (int)(unit * 20.0f + 0.5f));
    const struct TbSprite *tl = get_frontend_sprite(GFS_hugearea_thn_cor_tl), *ml = get_frontend_sprite(GFS_hugearea_thn_cor_ml);
    const struct TbSprite *bl = get_frontend_sprite(GFS_hugearea_thn_cor_bl);
    if ((tl == NULL) || (ml == NULL) || (bl == NULL) || (ml->SHeight == 0))
        return;
    const int th = max(1, tl->SHeight * upp / 16), bh = max(1, bl->SHeight * upp / 16);
    const float mh = (float)ml->SHeight * (float)upp / 16.0f;
    cgf_box_row(GFS_hugearea_thn_cor_tl, x0, y0, x1, th, upp);
    const float span = (y1 - y0) - (float)(th + bh);
    const int n = max(1, (int)(span / mh + 0.5f));
    for (int i = 0; i < n; i++)
    {
        const int ya = (int)(y0 + (float)th + span * (float)i / (float)n), yb = (int)(y0 + (float)th + span * (float)(i + 1) / (float)n);
        cgf_box_row(GFS_hugearea_thn_cor_ml, x0, (float)ya, x1, yb - ya, upp);
    }
    cgf_box_row(GFS_hugearea_thn_cor_bl, x0, y1 - (float)bh, x1, bh, upp);
}

/** An Options' tick in a square (r): in a game the Options' own tick lit for on, the dull cross for off; in the frontend its
 *  square marker, lit for on. */
static void cg_tick(const struct GmR *r, TbBool on, TbBool hot)
{
    const float side = r->y1 - r->y0;
    const struct TbSprite *spr = cg_front ? get_frontend_sprite(on ? GFS_slidrect_indicator_act : GFS_slidrect_indicator_std0) :
        get_button_sprite(on ? GBS_options_button_sma_yes : GBS_options_button_smd_no);
    if ((spr == NULL) || (spr->SHeight == 0))
        return;
    const int upp = max(1, (int)(side * 16.0f / (float)spr->SHeight));
    const int x = (int)(r->x1 - (float)(spr->SWidth * upp / 16)), y = (int)r->y0;
    if (hot)
        LbSpriteDrawResizedRemap(x, y, upp, spr, &pixmap.fade_tables[40 * 256]);
    else
        LbSpriteDrawResized(x, y, upp, spr);
}

/** A slider over the control's track: in a game the panel's slider and its jewel, in the frontend its own. */
void cgf_slider(float x0t, float x1t, float cy, float height, float frac, TbBool hot, float unit)
{
    const float fx = x0t + frac * (x1t - x0t);
    const struct TbSprite *sc = get_frontend_sprite(GFS_slider_horiz_c);
    const struct TbSprite *sl = get_frontend_sprite(GFS_slider_horiz_l), *sr = get_frontend_sprite(GFS_slider_horiz_r);
    if ((sc == NULL) || (sl == NULL) || (sr == NULL) || (sc->SHeight == 0))
        return;
    const float h = fminf(height, 24.0f * unit);
    const int upp = max(1, (int)(h * 16.0f / (float)sc->SHeight + 0.5f));
    const int lw = sl->SWidth * upp / 16, rw = sr->SWidth * upp / 16, ih = sc->SHeight * upp / 16;
    const float pad = 14.0f * (float)upp / 16.0f;
    const int x0 = (int)(x0t - pad), x1 = (int)(x1t + pad), y = (int)(cy - (float)ih * 0.5f);
    LbSpriteDrawResized(x0, y, upp, sl);
    const int span = x1 - x0 - lw - rw, n = max(1, (int)((float)span / ((float)sc->SWidth * (float)upp / 16.0f) + 0.5f));
    for (int i = 0; i < n; i++)
    {
        const int xa = x0 + lw + span * i / n, xb = x0 + lw + span * (i + 1) / n;
        LbSpriteDrawScaled(xa, y, sc, xb - xa, ih);
    }
    LbSpriteDrawResized(x1 - rw, y, upp, sr);
    const struct TbSprite *ind = get_frontend_sprite(hot ? GFS_slider_indicator_act : GFS_slider_indicator_std);
    if (ind != NULL)
        LbSpriteDrawResized((int)(fx - (float)(ind->SWidth * upp / 32)), (int)(cy - (float)(ind->SHeight * upp / 32)), upp, ind);
}

static void cg_slider(const struct GmCtl *k, float frac, int state, TbBool off)
{
    const float cy = (k->c.y0 + k->c.y1) * 0.5f, tw = k->track.x1 - k->track.x0, fx = k->track.x0 + frac * tw;
    const TbBool hot = !off && (state != UmS_Normal);
    if (cg_front)
    {
        cgf_slider(k->track.x0, k->track.x1, cy, k->c.y1 - k->c.y0, frac, hot, gm.u);
        return;
    }
    const struct TbSprite *bar = get_button_sprite(GBS_frontend_button_std_c);
    if ((bar == NULL) || (bar->SHeight == 0))
        return;
    const float h = fminf(k->c.y1 - k->c.y0, 34.0f * gm.u);
    const int bu = max(1, (int)(h * 16.0f / (float)bar->SHeight));
    const int bx = (int)(k->track.x0 - 35.0f * (float)bu / 16.0f), bw = (int)(tw + 64.0f * (float)bu / 16.0f);
    const int by = (int)(cy - (float)(bar->SHeight * bu / 16) * 0.5f);
    if (bw < 72 * bu / 16)
        return;
    draw_slider64k(bx, by, bu, bw);
    const struct TbSprite *jw = get_button_sprite(off ? GBS_guisymbols_jewel_off : GBS_guisymbols_jewel_on);
    if (jw == NULL)
        return;
    const int jx = (int)(fx - (float)(jw->SWidth * bu / 32)), jy = by + 6 * bu / 16;
    if (hot)
        LbSpriteDrawResizedRemap(jx, jy, bu, jw, &pixmap.fade_tables[44 * 256]);
    else
        LbSpriteDrawResized(jx, jy, bu, jw);
}

/* The frontend slider's pieces stood upright for the main menu Options' scroll bar (the user, 2026-12-16: the bar was
   "very odd" - the slider's design instead): each mirrored along its diagonal, so its light still falls from the top
   left. Made once and kept: the frontend's sprites are the same file every time it loads. */
enum { CgV_Top, CgV_Mid, CgV_Bottom, CgV_Knob, CgV_KnobLit, CgV_N };
static struct TbSprite cg_vspr[CgV_N];
static signed char cg_vspr_state; /* 0 not made yet, 1 made, -1 could not be made */
static int cg_vclear_top, cg_vclear_foot; /* (the ends' clear rows outside: room for a slider's knob to stand over) */

/** How many of a sprite's rows are clear at its top (or at its foot). */
static int cg_clear_rows(const struct TbSprite *spr, TbBool foot)
{
    const unsigned char *d = spr->Data;
    int first = -1, last = -1;
    for (int y = 0; y < spr->SHeight; y++)
    {
        TbBool any = false;
        for (;;)
        {
            const signed char cmd = (signed char)*d++;
            if (cmd == 0)
                break;
            if (cmd > 0)
            {
                any = true;
                d += cmd;
            }
        }
        if (any)
        {
            if (first < 0)
                first = y;
            last = y;
        }
    }
    if (first < 0)
        return 0;
    return foot ? (spr->SHeight - 1 - last) : first;
}

static TbBool cg_transpose(const struct TbSprite *src, struct TbSprite *dst)
{
    if ((src == NULL) || (src->Data == NULL) || (src->SWidth == 0) || (src->SHeight == 0))
        return false;
    const int w = src->SWidth, h = src->SHeight;
    unsigned char *px = calloc((size_t)w * (size_t)h, 1), *on = calloc((size_t)w * (size_t)h, 1);
    unsigned char *out = malloc((size_t)w * (size_t)(2 * h + 2)); /* (the most a row can take: a pixel and its count each) */
    if ((px == NULL) || (on == NULL) || (out == NULL))
    {
        free(px);
        free(on);
        free(out);
        return false;
    }
    /* the game's rows: a positive count of pixels that follow, a negative count of clear ones, 0 ends the row */
    const unsigned char *d = src->Data;
    for (int y = 0; y < h; y++)
    {
        int x = 0;
        for (;;)
        {
            const signed char cmd = (signed char)*d++;
            if (cmd == 0)
                break;
            if (cmd < 0)
            {
                x -= cmd;
                continue;
            }
            for (int i = 0; i < cmd; i++, x++, d++)
                if (x < w)
                {
                    px[y * w + x] = *d;
                    on[y * w + x] = 1;
                }
        }
    }
    unsigned char *o = out;
    for (int y = 0; y < w; y++) /* (the upright sprite's row y is the old column y) */
    {
        int x = 0;
        while (x < h)
        {
            int n = 0;
            while ((x + n < h) && !on[(x + n) * w + y] && (n < 127))
                n++;
            if (n > 0)
            {
                if (x + n >= h)
                    break;
                *o++ = (unsigned char)(signed char)(-n);
                x += n;
                continue;
            }
            while ((x + n < h) && on[(x + n) * w + y] && (n < 127))
                n++;
            *o++ = (unsigned char)n;
            for (int i = 0; i < n; i++)
                *o++ = px[(x + i) * w + y];
            x += n;
        }
        *o++ = 0;
    }
    free(px);
    free(on);
    dst->Data = out;
    dst->SWidth = h;
    dst->SHeight = w;
    return true;
}

static TbBool cg_vspr_ready(void)
{
    if (cg_vspr_state == 0)
    {
        static const long from[CgV_N] = {GFS_slider_horiz_l, GFS_slider_horiz_c, GFS_slider_horiz_r, GFS_slider_indicator_std,
            GFS_slider_indicator_act};
        TbBool ok = true;
        for (int i = 0; (i < CgV_N) && ok; i++)
        {
            const struct TbSprite *spr = get_frontend_sprite(from[i]);
            ok = (spr != NULL) && (spr->SWidth > 0) && (spr->SHeight > 0) && cg_transpose(spr, &cg_vspr[i]);
        }
        cg_vspr_state = ok ? 1 : -1; /* (not made: the frontend's own bar is drawn instead) */
        if (ok)
        {
            cg_vclear_top = cg_clear_rows(&cg_vspr[CgV_Top], false);
            cg_vclear_foot = cg_clear_rows(&cg_vspr[CgV_Bottom], true);
        }
    }
    return (cg_vspr_state > 0);
}

/** The upright slider's scale: about as thick as the Options' sliders are high. */
static int cg_vbar_upp(void)
{
    return max(1, (int)(22.0f * gm.u * 16.0f / (float)max(1, cg_vspr[CgV_Mid].SWidth) + 0.5f));
}

/** The list's scroll bar's thumb as drawn and as grabbed, in each look: its top and length, and how far it travels from
 *  the list's first row to its last. */
static void gm_bar_thumb(float *ty, float *th, float *travel)
{
    const float y0 = gm.bar.y0, y1 = gm.bar.y1, H = y1 - y0, at = (float)gm.first[gm.page] / (float)max(1, gm.max_first);
    if (gm_classic() && gm.front && cg_vspr_ready())
    {
        /* the slider's knob, kept inside the bar's ends (a slider's knob may stand over them; this one would reach
           the rows above and below) */
        const int upp = cg_vbar_upp();
        const float kl = (float)(cg_vspr[CgV_Knob].SHeight * upp / 16);
        const float e = kl * 0.5f + 3.0f * (float)upp / 16.0f;
        *travel = fmaxf(0.0f, H - 2.0f * e);
        *th = kl;
        *ty = y0 + e + *travel * at - kl * 0.5f;
        return;
    }
    if (gm_classic() && !gm.front)
    {
        /* between the Load and Save bar's capped ends, as long as the share of the list shown (its own length at least) */
        const struct TbSprite *top = get_button_sprite(GBS_vscroll_cap_top_std), *bot = get_button_sprite(GBS_vscroll_cap_bottom_std);
        const struct TbSprite *thb = get_button_sprite(GBS_vscroll_thumb);
        if ((top != NULL) && (bot != NULL) && (thb != NULL) && (top->SWidth > 0))
        {
            const int upp = max(1, (int)(18.0f * gm.u * 16.0f / (float)top->SWidth + 0.5f));
            const float t0 = y0 + (float)(top->SHeight * upp / 16), t1 = y1 - (float)(bot->SHeight * upp / 16);
            const float len = fmaxf((float)(thb->SHeight * upp / 16), (t1 - t0) * (float)gm.shown / (float)max(1, gm.nrows));
            *travel = fmaxf(0.0f, t1 - t0 - len);
            *th = len;
            *ty = t0 + *travel * at;
            return;
        }
    }
    *th = fmaxf(30.0f * gm.u, H * (float)gm.shown / (float)max(1, gm.nrows));
    *travel = H - *th;
    *ty = y0 + *travel * at;
}

/** The list's scroll bar: in a game the Load and Save one (its capped ends, its track, its thumb), in the frontend the
 *  Options' slider stood upright; the thumb where the list is. */
static void cg_vscroll(int mx, int my)
{
    if (gm.max_first <= 0)
        return;
    const float u = gm.u, cx = (gm.bar.x0 + gm.bar.x1) * 0.5f, bw = 18.0f * u;
    const TbBool hot = gm.bar_drag || (gm_hit_state(GmH_Bar, -1, 0, mx, my) != UmS_Normal);
    float ty, th, travel;
    gm_bar_thumb(&ty, &th, &travel);
    if (cg_front && cg_vspr_ready())
    {
        const struct TbSprite *top = &cg_vspr[CgV_Top], *mid = &cg_vspr[CgV_Mid], *bot = &cg_vspr[CgV_Bottom];
        const struct TbSprite *knob = &cg_vspr[hot ? CgV_KnobLit : CgV_Knob];
        const int upp = cg_vbar_upp();
        const int w = mid->SWidth * upp / 16, x = (int)(cx - (float)w * 0.5f);
        /* (the ends' clear rows stand outside the bar's place: its frame from the list's top to its foot) */
        const int y0 = (int)gm.bar.y0 - cg_vclear_top * upp / 16, y1 = (int)gm.bar.y1 + cg_vclear_foot * upp / 16;
        const int tl = top->SHeight * upp / 16, bl = bot->SHeight * upp / 16;
        const int span = y1 - y0 - tl - bl;
        if (span > 0)
        {
            const int n = max(1, (int)((float)span / ((float)mid->SHeight * (float)upp / 16.0f) + 0.5f));
            for (int i = 0; i < n; i++)
            {
                const int ya = y0 + tl + span * i / n, yb = y0 + tl + span * (i + 1) / n;
                if (yb > ya)
                    LbSpriteDrawScaled(x, ya, mid, w, yb - ya);
            }
        }
        /* (the ends lined up with the middle along one edge, as the slider lies its pieces) */
        LbSpriteDrawResized(x, y0, upp, top);
        LbSpriteDrawResized(x, y1 - bl, upp, bot);
        LbSpriteDrawResized((int)(cx - (float)(knob->SWidth * upp / 32)), (int)ty, upp, knob);
        return;
    }
    const struct TbSprite *top = cg_front ? get_frontend_sprite(GFS_scrollbar_toparrow_std) : get_button_sprite(GBS_vscroll_cap_top_std);
    const struct TbSprite *trk = cg_front ? get_frontend_sprite(GFS_scrollbar_vert_ct_long) : get_button_sprite(GBS_vscroll_track);
    const struct TbSprite *bot = cg_front ? get_frontend_sprite(GFS_scrollbar_btmarrow_std) : get_button_sprite(GBS_vscroll_cap_bottom_std);
    const struct TbSprite *thb = cg_front ? get_frontend_sprite(hot ? GFS_scrollbar_indicator_act : GFS_scrollbar_indicator_std) :
        get_button_sprite(GBS_vscroll_thumb);
    if ((top == NULL) || (trk == NULL) || (bot == NULL) || (thb == NULL) || (top->SWidth == 0) || (trk->SHeight == 0))
        return;
    const int upp = max(1, (int)(bw * 16.0f / (float)top->SWidth + 0.5f));
    const int x = (int)(cx - bw * 0.5f), w = top->SWidth * upp / 16;
    const int y0 = (int)gm.bar.y0, y1 = (int)gm.bar.y1;
    const int tth = top->SHeight * upp / 16, bh = bot->SHeight * upp / 16;
    const int t0 = y0 + tth, t1 = y1 - bh;
    const int n = max(1, (int)((float)(t1 - t0) / ((float)trk->SHeight * (float)upp / 16.0f) + 0.5f));
    for (int i = 0; i < n; i++)
    {
        const int ya = t0 + (t1 - t0) * i / n, yb = t0 + (t1 - t0) * (i + 1) / n;
        if (yb > ya)
            LbSpriteDrawScaled(x, ya, trk, trk->SWidth * upp / 16, yb - ya);
    }
    LbSpriteDrawResized(x, y0, upp, top);
    LbSpriteDrawResized(x, t1, upp, bot);
    const int tx = x + (w - thb->SWidth * upp / 16) / 2;
    if (hot && !cg_front)
        LbSpriteDrawScaledRemap(tx, (int)ty, thb, thb->SWidth * upp / 16, (int)th, &pixmap.fade_tables[44 * 256]);
    else
        LbSpriteDrawScaled(tx, (int)ty, thb, thb->SWidth * upp / 16, (int)th);
}

/** A window: in a game the ornate frame of the creature window and the Keeper panel; in the frontend its scroll box. */
static void cg_window(const struct GmR *w)
{
    if (cg_front)
    {
        cgf_box(w->x0, w->y0, w->x1, w->y1, gm.u);
        return;
    }
    world_window_frame((int)w->x0, (int)w->y0, (int)(w->x1 - w->x0), (int)(w->y1 - w->y0), max(8, (int)(gm.u * 22.0f + 0.5f)));
}

/** A small mark after an option's name: what its change waits for. */
static float cg_tag(float x, float y0, float y1, int when, TbBool pending, TbBool paint)
{
    const char *text = (when == GmW_World) ? world_text("Next World") : world_text("Restart");
    const float u = gm.u, px = 13.0f * u;
    const float w = cg_text_w(CgI_Ember, px, text) + 12.0f * u, h = fminf(22.0f * u, y1 - y0);
    if (!paint)
        return w;
    const float cy = (y0 + y1) * 0.5f;
    cg_well(x, cy - h * 0.5f, x + w, cy + h * 0.5f, pending);
    cg_text(x + 6.0f * u, cy - h * 0.5f, w - 12.0f * u, h, 1, (when == GmW_World) ? CgI_Gold : CgI_Ember, px, text);
    return w;
}

static void gm_classic_row(int r, int mx, int my)
{
    const struct GmRow *row = &gm.rows[r];
    const float u = gm.u;
    const struct GmR R = gm_row_r[r];
    const float rw = R.x1 - R.x0, rh = R.y1 - R.y0;
    char buf[96];
    if (row->opt == -2)
    {
        /* a save slot: its save's name, or "New Save"; the name being typed, with its caret */
        const int slot = row->key;
        const TbBool editing = (gm.sl_edit == slot);
        const int s = gm_hit_state(GmH_Slot, -1, slot, mx, my);
        cg_well(R.x0, R.y0 + 4.0f * u, R.x1, R.y1 - 4.0f * u, editing || (s != UmS_Normal));
        const char *text;
        int ink;
        if (editing)
        {
            snprintf(buf, sizeof(buf), "%s%s", gm.sl_text, ((LbTimerClock() / 530) & 1) ? "_" : " ");
            text = buf;
            ink = CgI_Hot;
        } else if (gm_slot_used(slot))
        {
            const struct CatalogueEntry *centry = SaveManager_Entry(slot);
            text = centry->textname;
            ink = ((centry->flags & CEF_Unloadable) != 0) ? CgI_Dim : (s != UmS_Normal) ? CgI_Hot : CgI_Bright;
        } else
        {
            text = world_text("New Save");
            ink = (s != UmS_Normal) ? CgI_Gold : CgI_Dim;
        }
        cg_text(R.x0 + 14.0f * u, R.y0, rw - 28.0f * u, rh, 0, ink, 19.0f * u, text);
        return;
    }
    if (row->opt < 0)
    {
        /* Define Keys: the action, and its key */
        const TbBool waiting = gm.defining && (gm.defining_key == row->key);
        const TbBool hot = (gm_hit_state(GmH_Key, -1, row->key, mx, my) != UmS_Normal) || waiting;
        cg_text(R.x0 + 14.0f * u, R.y0, rw * 0.55f - 14.0f * u, rh, 0, hot ? CgI_Hot : CgI_Bright, 18.0f * u,
            get_string(game_key_settings[row->key].string_id));
        char kt[128];
        const char *v = waiting ? world_text("Press a key (Esc cancels)") : gm_key_text(row->key, kt, sizeof(kt));
        const float vw = rw * 0.45f - 24.0f * u;
        cg_text(R.x1 - 12.0f * u - vw, R.y0, vw, rh, 2, waiting ? CgI_Ember : CgI_Gold, 18.0f * u, v);
        cg_rule(R.x0 + 8.0f * u, R.y1 - 1.0f, R.x1 - 8.0f * u);
        return;
    }
    const int i = row->opt;
    const struct GmOpt *o = &gm_opts[i];
    if (o->kind == GmK_Head)
    {
        cg_display(R.x0 + 4.0f * u, R.y0 + 10.0f * u, rw - 8.0f * u, rh - 16.0f * u, 0, 28.0f * u, true, world_text(o->label));
        cg_rule(R.x0, R.y1 - 5.0f * u, R.x1);
        return;
    }
    if (o->kind == GmK_Note)
    {
        cg_text(R.x0 + 4.0f * u, R.y0, rw - 8.0f * u, rh, 0, CgI_Dim, 15.0f * u, gm_assist_text(o));
        return;
    }
    if (o->kind == GmK_Link)
    {
        const struct GmR b = {R.x0 + 4.0f * u, R.y0 + 8.0f * u, R.x1 - 4.0f * u, R.y1 - 8.0f * u};
        cg_button(&b, gm_hit_state(GmH_Link, i, o->link, mx, my), false, 1, gm_assist_text(o));
        return;
    }
    const char *off = gm_off_reason(i);
    const TbBool hot_row = ((gm.hot_opt == i) && (gm.drag_opt < 0)) || (gm.drag_opt == i) || (gm.typing == i);
    struct GmCtl k;
    gm_ctl(R, &k);
    /* the name, and its mark */
    const TbBool tagged = (o->when != GmW_Live);
    const float tagw = tagged ? cg_tag(0.0f, 0.0f, 1.0f, o->when, false, false) : 0.0f;
    const float lx = R.x0 + 14.0f * u;
    const float label_end = o->touch_only ? k.sw.x0 - 60.0f * u : k.c.x0;
    const float lmax = fmaxf(10.0f, label_end - lx - 10.0f * u - (tagged ? tagw + 10.0f * u : 0.0f));
    cg_text(lx, R.y0, lmax, rh, 0, (off != NULL) ? CgI_Dim : hot_row ? CgI_Hot : CgI_Bright, 19.0f * u, world_text(o->label));
    if (tagged)
        cg_tag(lx + fminf(lmax, cg_text_w(CgI_Bright, 19.0f * u, world_text(o->label))) + 10.0f * u, R.y0, R.y1, o->when, gm_pending(i), true);
    const float ch = k.c.y1 - k.c.y0;
    switch (o->kind)
    {
    case GmK_Toggle:
    {
        const TbBool on = (gm_get(i) == 1);
        const int s = (off != NULL) ? UmS_Off : gm_hit_state(GmH_Value, i, 0, mx, my);
        const float side = fminf(ch * 1.15f, 46.0f * u);
        const struct GmR tk = {k.c.x1 - side * 1.1f, (k.c.y0 + k.c.y1 - side) * 0.5f, k.c.x1, (k.c.y0 + k.c.y1 + side) * 0.5f};
        cg_tick(&tk, on, (s == UmS_Hot) || (s == UmS_Down));
        cg_text(k.c.x0, k.c.y0, tk.x0 - 12.0f * u - side * 0.3f - k.c.x0, ch, 2, (off != NULL) ? CgI_Dim : on ? CgI_Gold : CgI_Dim,
            17.0f * u, on ? gm_choice_label(o, 1) : gm_choice_label(o, 0));
        break;
    }
    case GmK_Choice:
    {
        const int sl = (off != NULL) ? UmS_Off : gm_hit_state(GmH_Left, i, 0, mx, my);
        const int sr = (off != NULL) ? UmS_Off : gm_hit_state(GmH_Right, i, 0, mx, my);
        const int sm = (off != NULL) ? UmS_Off : gm_hit_state(GmH_Value, i, 0, mx, my);
        cg_well(k.c.x0, k.c.y0, k.c.x1, k.c.y1, (sm == UmS_Hot) || (sm == UmS_Down));
        cgf_arrow(k.left.x0, k.left.y0, k.left.x1, k.left.y1, -1, sl, gm.u);
        cgf_arrow(k.right.x0, k.right.y0, k.right.x1, k.right.y1, 1, sr, gm.u);
        cg_text(k.mid.x0 + 2.0f * u, k.c.y0, k.mid.x1 - k.mid.x0 - 4.0f * u, ch, 1, (off != NULL) ? CgI_Dim : CgI_Bright, 17.0f * u,
            gm_value_text(i, buf, sizeof(buf)));
        break;
    }
    case GmK_Slider:
    {
        const int v = gm_get(i);
        const float frac = (o->hi > o->lo) ? fminf(1.0f, fmaxf(0.0f, (float)(v - o->lo) / (float)(o->hi - o->lo))) : 0.0f;
        const int s = (gm.drag_opt == i) ? UmS_Down : gm_hit_state(GmH_Track, i, 0, mx, my);
        cg_slider(&k, frac, s, off != NULL);
        cg_text(k.value.x0, k.c.y0, k.value.x1 - k.value.x0, ch, 2, CgI_Bright, 17.0f * u, gm_value_text(i, buf, sizeof(buf)));
        break;
    }
    case GmK_Number:
    {
        const TbBool typing = (gm.typing == i);
        const int s = gm_hit_state(GmH_Box, i, 0, mx, my);
        cg_well(k.box.x0, k.box.y0, k.box.x1, k.box.y1, typing || (s != UmS_Normal));
        char t[24];
        if (typing)
            snprintf(t, sizeof(t), "%s%s", gm.typed, (((LbTimerClock() / 530) & 1) == 0) ? "_" : "");
        cg_text(k.box.x0 + 10.0f * u, k.box.y0, k.box.x1 - k.box.x0 - 20.0f * u, ch, 0, typing ? CgI_Hot : CgI_Bright, 17.0f * u,
            typing ? t : gm_value_text(i, buf, sizeof(buf)));
        break;
    }
    default:
        break;
    }
}

/** The title: in a game the game's capitals over a rule, in the frontend a plaque. */
static void cg_title(const char *t)
{
    const float u = gm.u, w = gm.win.x1 - gm.win.x0;
    if (cg_front)
    {
        const float pw = fminf(w - 40.0f * u, fmaxf(360.0f * u, cg_display_w(30.0f * u, t) + 140.0f * u));
        const struct GmR p = {gm.win.x0 + (w - pw) * 0.5f, gm.win.y0 + 4.0f * u, gm.win.x0 + (w + pw) * 0.5f,
            gm.win.y0 + 66.0f * u};
        cgf_plaque(&p, UmS_Normal, false, 44.0f * u, t);
        return;
    }
    cg_display(gm.win.x0 + 24.0f * u, gm.win.y0 + 14.0f * u, w - 48.0f * u, 48.0f * u, 1, 44.0f * u, true, t);
    cg_rule(gm.win.x0 + 26.0f * u, gm.win.y0 + 66.0f * u, gm.win.x1 - 26.0f * u);
}

/** A main page's button: its bar (or plaque); Online and Password with their tick and state at the right; the
 *  password's box. */
static void gm_classic_button(int b, int mx, int my)
{
    const struct GmR *r = &gm.btn_r[b];
    const float u = gm.u, H = r->y1 - r->y0;
    const int id = gm.btn[b];
    const int s = gm_hit_state(GmH_Button, -1, id, mx, my);
    if (id == GmB_PassField)
    {
        /* the password's box: stars for it, what is typed while typing; greyed while the toggle is off */
        const TbBool on = world_online_password_on();
        cg_well(r->x0, r->y0, r->x1, r->y1, on && (gm.pw_edit || (s != UmS_Normal)));
        char t[WORLD_ONLINE_PASSWORD_MAX + 96];
        int ink = CgI_Bright;
        const char *pw = world_online_password();
        const size_t n = min(strlen(pw), sizeof(t) - 1);
        if (gm.pw_edit)
        {
            snprintf(t, sizeof(t), "%s%s", gm.pw_text, (((LbTimerClock() / 530) & 1) == 0) ? "_" : "");
            ink = CgI_Hot;
        } else if (n > 0)
        {
            memset(t, '*', n);
            t[n] = '\0';
            ink = on ? CgI_Bright : CgI_Grey;
        } else
        {
            snprintf(t, sizeof(t), "%s", !on ? world_text("No password") : world_text("Click to type a password"));
            ink = on ? CgI_Dim : CgI_Grey;
        }
        cg_text(r->x0 + 16.0f * u, r->y0, (r->x1 - r->x0) - 32.0f * u, H, 0, ink, 17.0f * u, t);
        return;
    }
    const TbBool toggle = (id == GmB_Online) || (id == GmB_PassToggle);
    if (!toggle)
    {
        cg_button(r, s, false, 1, world_text(gm_button_label(id)));
        return;
    }
    /* (the toggle's word at the left, its state and tick at the right) */
    const int os = (id == GmB_Online) ? world_online_state() : (world_online_password_on() ? 2 : 0);
    const float side = H * 0.80f;
    const struct GmR tk = {r->x1 - H * 0.55f - side, r->y0 + (H - side) * 0.5f, r->x1 - H * 0.55f, r->y0 + (H + side) * 0.5f};
    if (cg_front)
    {
        cgf_plaque(r, s, false, H * 0.56f, world_text(gm_button_label(id)));
    } else
    {
        cg_button(r, s, false, 0, "");
        cg_display(r->x0 + H * 0.55f, r->y0 + ((s == UmS_Down) ? fmaxf(1.0f, u) : 0.0f), (r->x1 - r->x0) * 0.6f, H, 0, H * 0.62f,
            false, world_text(gm_button_label(id)));
    }
    cg_tick(&tk, os == 2, false);
    cg_text(tk.x0 - 90.0f * u, r->y0, 80.0f * u, H, 2, (os == 2) ? CgI_Hot : CgI_Dim, 16.0f * u,
        (os == 2) ? world_text("On") : (os == 1) ? "..." : world_text("Off"));
}

/** A Computer Assist icon: the game's own sprite, its lit frame for the kind chosen (and under the pointer); dimmed
 *  when the world is Online. */
static void gm_classic_assist(int k, int mx, int my)
{
    const struct GmR *r = &gm.assist_r[k];
    const TbBool off = (gm_assist_off() != NULL);
    const int s = off ? UmS_Normal : gm_hit_state(GmH_Assist, -1, k, mx, my);
    const TbBool chosen = (gm_assist_slot() == k);
    const long idx = (long)gm_assist_type(k)->sprite_idx + ((!off && (chosen || (s != UmS_Normal))) ? 0 : 1);
    const struct TbSprite *spr = get_panel_sprite((short)idx);
    if ((spr == NULL) || (spr->SWidth == 0) || (spr->SHeight == 0))
        return;
    const float fit = fminf((r->x1 - r->x0) / (float)spr->SWidth, (r->y1 - r->y0) / (float)spr->SHeight);
    const int upp = max(1, (int)(fit * 16.0f));
    const int w = spr->SWidth * upp / 16, h = spr->SHeight * upp / 16;
    const int x = (int)((r->x0 + r->x1 - (float)w) * 0.5f), y = (int)((r->y0 + r->y1 - (float)h) * 0.5f) + ((s == UmS_Down) ? 1 : 0);
    if (off)
        LbSpriteDrawResizedRemap(x, y, upp, spr, &pixmap.fade_tables[14 * 256]);
    else if (s == UmS_Hot)
        LbSpriteDrawResizedRemap(x, y, upp, spr, &pixmap.fade_tables[40 * 256]);
    else
        LbSpriteDrawResized(x, y, upp, spr);
}

static void gm_classic_paint(int mx, int my)
{
    cg_front = gm.front;
    const unsigned short flg = RendererGetDrawFlags();
    RendererSetDrawFlags(0);
    const float u = gm.u;
    if (gm.button_page)
    {
        /* (the frontend's Options page: its plaques on the scenery, as the main menu's; in a game: in the window) */
        if (!cg_front)
            cg_window(&gm.win);
        cg_title(world_text(gm_page_title(gm.page)));
        for (int b = 0; b < gm.nbtn; b++)
            gm_classic_button(b, mx, my);
        if (gm.assist)
        {
            const struct GmR *a = &gm.assist_head;
            const char *ht = world_text("Computer Assist");
            const float px = fminf(28.0f * u, (a->y1 - a->y0) * 0.66f), hw = cg_display_w(px, ht);
            const float cx = (a->x0 + a->x1) * 0.5f, cy = (a->y0 + a->y1) * 0.5f;
            cg_display(a->x0, a->y0, a->x1 - a->x0, a->y1 - a->y0, 1, px, true, ht);
            cg_rule(a->x0 + 4.0f * u, cy, cx - hw * 0.5f - 14.0f * u);
            cg_rule(cx + hw * 0.5f + 14.0f * u, cy, a->x1 - 4.0f * u);
            for (int k = 0; k < COMPUTER_ASSIST_TYPES_COUNT; k++)
                gm_classic_assist(k, mx, my);
        }
    } else
    {
        if (cg_front)
            cgf_box(gm.win.x0, gm.win.y0 + 70.0f * u, gm.win.x1, gm.win.y1, gm.u);
        else
            cg_window(&gm.win);
        cg_title(world_text(gm_page_title(gm.page)));
        for (int k = 0; k < gm.shown; k++)
            gm_classic_row(gm.first[gm.page] + k, mx, my);
        cg_vscroll(mx, my);
        cg_button(&gm.back, gm_hit_state(GmH_Back, -1, 0, mx, my), false, 1, world_text("Back"));
        char list[400];
        gm_restart_list(list, sizeof(list));
        char text[480];
        int ink = CgI_Dim;
        if (list[0] != '\0')
        {
            snprintf(text, sizeof(text), world_text("Restart the game to apply: %s"), list);
            ink = CgI_Ember;
        } else if (gm.page == GmP_Keys)
            snprintf(text, sizeof(text), "%s", world_text("Click an action, then press its new key."));
        else if (gm.page == GmP_SaveGame)
            snprintf(text, sizeof(text), "%s", (gm.sl_edit >= 0) ? world_text("Type the save's name; Enter saves it.") :
                world_text("Click a slot to name the save."));
        else if (gm.page == GmP_LoadGame)
            snprintf(text, sizeof(text), "%s", world_text("Click a save to load it."));
        else
            snprintf(text, sizeof(text), "%s", world_text("Point at an option to read what it does."));
        cg_text(gm.back.x1 + 16.0f * u, gm.back.y0, fmaxf(10.0f, gm.win.x1 - 22.0f * u - gm.back.x1 - 16.0f * u),
            gm.back.y1 - gm.back.y0, 2, ink, 15.0f * u, text);
    }
    RendererSetDrawFlags(flg);
}

/** The tooltip in the game's message box (in the frontend its scroll box): the same lines as the modern one's. */
static void gm_classic_tip(void)
{
    if ((gm_tipst.kind == 0) || (gm.drag_opt >= 0) || gm.bar_drag || (gm.typing >= 0) || gm.defining)
        return;
    if ((unsigned long)LbTimerClock() - gm_tipst.since < 400UL)
        return;
    struct GmTipLine L[GM_TIP_LINES];
    static char bufs[16][640];
    const int n = gm_tip_build(L, bufs);
    if (n <= 0)
        return;
    cg_front = gm.front;
    const float u = gm.u, pad = 18.0f * u;
    const float SW = gm.safe.x1 - gm.safe.x0;
    const float tw = fminf((gm.button_page ? 364.0f : 460.0f) * u, SW - 24.0f * u), iw = tw - 2.0f * pad;
    /* the lines, wrapped */
    enum { CG_TIP_ROWS = 48 };
    static char rows[CG_TIP_ROWS][WORLD_WINDOW_LINE];
    int row_of[GM_TIP_LINES], nrow[GM_TIP_LINES], ink[GM_TIP_LINES];
    int nr = 0;
    float th = 2.0f * pad;
    for (int k = 0; k < n; k++)
    {
        const UiColour c = L[k].col;
        ink[k] = (c == UM_EMBER) ? CgI_Ember : ((c == UM_DIM) || (c == UM_SOFT)) ? CgI_Dim : ((c == UM_GOLD) || (c == UM_GOLD_HI)) ?
            CgI_Gold : CgI_Bright;
        const float px = L[k].px * u, ind = (L[k].dot || (L[k].px < 15.0f)) ? 14.0f * u : 0.0f;
        row_of[k] = nr;
        if (L[k].font == UiF_Head)
        {
            nrow[k] = (nr < CG_TIP_ROWS) ? 1 : 0;
            if (nrow[k] > 0)
                snprintf(rows[nr], WORLD_WINDOW_LINE, "%s", L[k].text);
        } else
            nrow[k] = cg_wrap(ink[k], px, iw - ind, L[k].text, rows + nr, CG_TIP_ROWS - nr);
        nr += nrow[k];
        th += L[k].gap * u + (float)nrow[k] * px * 1.3f;
    }
    /* beside the window (or the button), else over the other half of the screen (as the modern one) */
    const struct GmR *about = &gm_tipst.r;
    float x, y;
    const float gap = 14.0f * u;
    if (gm.win.x1 + gap + tw <= gm.safe.x1)
        x = gm.win.x1 + gap;
    else if (gm.win.x0 - gap - tw >= gm.safe.x0)
        x = gm.win.x0 - gap - tw;
    else
        x = gm.safe.x0 + (SW - tw) * 0.5f;
    if ((x >= gm.win.x1) || (x + tw <= gm.win.x0))
        y = (about->y0 + about->y1) * 0.5f - th * 0.5f;
    else
        y = ((about->y0 + about->y1) * 0.5f < (gm.safe.y0 + gm.safe.y1) * 0.5f) ? (about->y1 + gap) : (about->y0 - gap - th);
    y = fmaxf(gm.safe.y0 + 8.0f * u, fminf(y, gm.safe.y1 - 8.0f * u - th));
    x = floorf(x);
    y = floorf(y);
    const unsigned short flg = RendererGetDrawFlags();
    RendererSetDrawFlags(0);
    if (cg_front)
    {
        cgf_box(x, y, x + tw, y + th, gm.u);
    } else
    {
        draw_round_slab64k((long)x, (long)y, max(8, (int)(gm.u * 16.0f)), (long)tw, (long)th, ROUNDSLAB64K_DARKER);
    }
    float yy = y + pad;
    for (int k = 0; k < n; k++)
    {
        const float px = L[k].px * u, lh = px * 1.3f;
        const float ind = (L[k].dot || (L[k].px < 15.0f)) ? 14.0f * u : 0.0f;
        yy += L[k].gap * u;
        if (L[k].dot)
        {
            const float d = fmaxf(2.0f, 5.0f * u);
            LbDrawBox((int)(x + pad + 2.0f * u), (int)(yy + (lh - d) * 0.5f), (int)d, (int)d, cg_ink(CgI_Hot));
        }
        for (int q = 0; q < nrow[k]; q++)
        {
            if (L[k].font == UiF_Head)
                cg_display(x + pad, yy, iw, lh, 0, px, true, rows[row_of[k] + q]);
            else
                cg_text(x + pad + ind, yy, iw - ind, lh, 0, ink[k], px, rows[row_of[k] + q]);
            yy += lh;
        }
    }
    RendererSetDrawFlags(flg);
}

/******************************************************************************/
/* Pages, the pause, quitting */

static struct {
    TbBool asked;           /* the pause was asked for (the packet's turn hasn't come yet) */
    unsigned long asked_at;
    TbBool due;             /* the pause is wanted (the menu opened) but not sent yet: a toggle couldn't go through */
    unsigned long check_at; /* the pause's end was sent: still paused then (and nobody toggled since), sent once more */
    unsigned long sent_mark;
} gm_pause;

/* packets_misc.c: while networked (the built-in server's own game is), set_packet_pause_toggle() drops a toggle that
 * comes within 500 ms of the one before; the menu's toggles wait for that instead (an Escape pressed twice quickly left
 * the world paused) */
extern unsigned long last_pause_toggle_time;
#define GM_TOGGLE_GAP_MS 550UL

static TbBool gm_toggle_ready(void)
{
    if (network_is_active() && ((unsigned long)LbTimerClock() - last_pause_toggle_time < GM_TOGGLE_GAP_MS))
        return false;
    struct Packet *pckt = get_local_packet();
    return (pckt == NULL) || (pckt->action == PckA_None);
}

static TbBool gm_should_pause(void)
{
    if (replay.load_enable || netstate_dedicated())
        return false;
    if (builtin_server_playing())
        return (builtin_server_online_state() == 0); /* (an Online world runs on: others play in it) */
    return !network_is_active();
}

static void gm_pause_forget(void)
{
    gm.paused_by_us = false;
    gm.unpause_due = false;
    gm_pause.asked = false;
    gm_pause.due = false;
    gm_pause.check_at = 0;
}

/** The menu's pause, and its end, sent once a toggle can go through (each frame, from the input and the drawing; a
 *  toggle draws a frame itself, which comes back here: what is due is cleared before it). */
static void gm_pause_tick(void)
{
    const TbBool paused = flag_is_set(game.operation_flags, GOF_Paused);
    const unsigned long now = (unsigned long)LbTimerClock();
    if (paused)
        gm_pause.asked = false;
    if (gm.paused_by_us && !gm_should_pause())
    {
        gm.paused_by_us = false; /* (gone Online: the world runs on) */
        if (gm_pause.due)
            gm_pause.due = false; /* (its pause never went: nothing to end) */
        else if (!builtin_server_playing())
            gm.unpause_due = true; /* (no built-in server, Android: this game opened its own world, and nothing else
                                      ends the menu's pause; a built-in server ends it itself when it goes online.
                                      2026-12-08: a PC that joined a phone's world stood still under its Game Menu) */
    }
    if (gm_pause.due)
    {
        if (!gm.paused_by_us || paused)
            gm_pause.due = false;
        else if (gm_toggle_ready())
        {
            gm_pause.due = false;
            gm_pause.asked = true;
            gm_pause.asked_at = now;
            set_packet_pause_toggle();
        }
        return;
    }
    if (gm_pause.check_at != 0)
    {
        if (!paused || (gm.page != GmP_None) || (last_pause_toggle_time != gm_pause.sent_mark))
            gm_pause.check_at = 0;
        else if ((now >= gm_pause.check_at) && gm_toggle_ready())
        {
            gm_pause.check_at = 0;
            SYNCLOG("Game Menu: the world is still paused: its end asked again");
            set_packet_pause_toggle();
        }
    }
    if (!gm.unpause_due)
        return;
    if (!paused)
    {
        /* (the pause asked for may still be on its way: its end waits for it) */
        if (gm_pause.asked && (now - gm_pause.asked_at < 2000UL))
            return;
        gm.unpause_due = false;
        return;
    }
    if (!gm_toggle_ready())
        return;
    gm.unpause_due = false;
    set_packet_pause_toggle();
    gm_pause.sent_mark = last_pause_toggle_time;
    gm_pause.check_at = network_is_active() ? now + 2000UL : 0;
    SYNCLOG("Game Menu: the world's pause ended");
}

static void gm_reset_input(void)
{
    gm.press.kind = GmH_None;
    gm.press.opt = -1;
    gm.press.arg = 0;
    gm.was_down = (lbDisplay.MLeftButton != 0);
    gm.drag_opt = -1;
    gm.bar_drag = false;
    if (gm.typing>=0) LbStopTextInput();
    gm.typing = -1;
    if (gm.sl_edit >= 0)
    {
        gm.sl_edit = -1;
        LbStopTextInput();
    }
    if (gm.pw_edit)
    {
        gm.pw_edit = false;
        LbStopTextInput();
    }
    if (gm.defining)
        defining_a_key = 0;
    gm.defining = false;
    gm_tipst.kind = 0;
    gm_tipst.forced_opt = -1;
}

static void gm_go(int page)
{
    gm_flush();
    gm_reset_input();
    gm.page = page;
    if (page==GmP_Assist || (page==GmP_Menu && get_active_computer_assist_slot()>=0)) gm_assist_exchange(false);
    SYNCLOG("Game Menu: %s", gm_page_title(page));
}

static void gm_forget(void)
{
    um_host_forget(&gm_host);
    um_host_forget(&gm_tip_host);
}

static void gm_back(void)
{
    const int parent = gm_page_parent(gm.page, gm.front);
    if (parent != GmP_None)
    {
        gm_go(parent);
        return;
    }
    if (gm.front)
        frontend_set_state(FeSt_MAIN_MENU);
    else
        world_game_menu_close();
}

static void gm_quit(TbBool desktop)
{
    gm_flush();
    gm_reset_input();
    gm.page = GmP_None;
    gm_pause_forget(); /* (the world is left: its pause goes with it) */
    gm_forget();
    SYNCLOG("Game Menu: quit to %s", desktop ? "the desktop" : "the main menu");
    if (!desktop)
    {
        gui_quit_game(NULL);
        return;
    }
    if (replay.load_enable)
    {
        exit_keeper = 1;
        return;
    }
    if (world_local_input_lost())
    {
        world_autosave("quit");
        exit_keeper = 1;
        return;
    }
    set_players_packet_action(get_my_player(), PckA_ForceApplicationClose, 0, 0, 0, 0);
}

static void gm_button(int b)
{
    switch (b)
    {
    case GmB_Resume: world_game_menu_close(); break;
    case GmB_Options: gm_go(GmP_Options); break;
    case GmB_QuitMenu: gm_quit(false); break;
    case GmB_QuitDesktop: gm_quit(true); break;
    case GmB_Online: world_online_click(NULL); break;
    case GmB_PassToggle:
        if (gm.pw_edit)
            gm_pw_done(true);
        world_online_password_set(!world_online_password_on(), world_online_password());
        save_settings();
        if (world_online_password_on() && (world_online_password()[0] == '\0'))
            gm_pw_edit(); /* (on, with none yet: straight to typing it) */
        break;
    case GmB_PassField:
        if (world_online_password_on() && !gm.pw_edit)
            gm_pw_edit();
        break;
    case GmB_Game: gm_go(GmP_Game); break;
    case GmB_Video: gm_go(GmP_Video); break;
    case GmB_Sound: gm_go(GmP_Sound); break;
    case GmB_Assist: gm_go(GmP_Assist); break;
    case GmB_Input: gm_go(GmP_Input); break;
    case GmB_Back: gm_back(); break;
    case GmB_SaveGame:
    case GmB_LoadGame:
        SaveManager_LoadCatalogue();
        gm.first[(b == GmB_SaveGame) ? GmP_SaveGame : GmP_LoadGame] = 0;
        gm_go((b == GmB_SaveGame) ? GmP_SaveGame : GmP_LoadGame);
        break;
    default: break;
    }
}

/** Save Game: a slot tapped: its name wiped, the typing on, the keyboard up; the slot moved to the list's top (the
 *  keyboard covers the screen's lower half). */
static void gm_slot_edit(int slot)
{
    gm.sl_edit = slot;
    gm.sl_text[0] = '\0';
    LbStartTextInput();
    lbInkey = KC_UNASSIGNED;
    for (int r = 0; r < gm.nrows; r++)
    {
        if ((gm.rows[r].opt == -2) && (gm.rows[r].key == slot))
            gm.first[gm.page] = r;
    }
    SYNCLOG("Game Menu: naming a save in slot %d", slot);
}

/** The typing ends: kept (the game saved under the name) or not (an edge swipe, Escape: nothing saved). */
static void gm_slot_edit_done(TbBool keep)
{
    const int slot = gm.sl_edit;
    char name[SAVE_TEXTNAME_LEN];
    snprintf(name, sizeof(name), "%s", gm.sl_text);
    gm.sl_edit = -1;
    LbStopTextInput();
    if (!keep || (slot < 0) || (name[0] == '\0'))
    {
        SYNCLOG("Game Menu: the save's name not typed: nothing saved");
        return;
    }
    SaveManager_FillSlot(slot, name);
    if (SaveManager_Save(slot))
    {
        SYNCLOG("Game Menu: saved in slot %d as \"%s\"", slot, name);
        output_message(SMsg_GameSaved, 0);
    } else
    {
        WARNLOG("Game Menu: the save in slot %d failed", slot);
        create_error_box(GUIStr_ErrorSaving);
    }
    SaveManager_LoadCatalogue();
}

/** The Online password: its box clicked (or the toggle turned on with none): what it is, to be changed; the keyboard up. */
static void gm_pw_edit(void)
{
    gm.pw_edit = true;
    snprintf(gm.pw_text, sizeof(gm.pw_text), "%s", world_online_password());
    LbStartTextInput();
    lbInkey = KC_UNASSIGNED;
    SYNCLOG("Game Menu: typing the Online password");
}

/** The password's typing ends: Enter (or a click elsewhere) keeps it, Back (an edge swipe) or Escape doesn't. */
static void gm_pw_done(TbBool keep)
{
    gm.pw_edit = false;
    LbStopTextInput();
    if (!keep)
    {
        SYNCLOG("Game Menu: the Online password not changed");
        return;
    }
    world_online_password_set(world_online_password_on(), gm.pw_text);
    save_settings();
}

/** Load Game: a save tapped: it loads, and the menu closes (its pause ended). */
static void gm_slot_load(int slot)
{
    struct PlayerInfo *player = get_my_player();
    SYNCLOG("Game Menu: loading slot %d", slot);
    enum SaveCheckResult why;
    const enum SaveLoadOutcome outcome = SaveManager_Load(slot, &why);
    if (outcome == SvLoad_Refused)
    {
        /* (nothing changed: the game and its menu stay) */
        create_error_box(SaveManager_CheckMessage(why));
        return;
    }
    if (outcome == SvLoad_Done)
    {
        network_after_save_loaded();
        world_game_menu_close();
        return;
    }
    /* (part of the save was applied: the game can't go on - as the game's own Load menu does) */
    gm_flush();
    gm_reset_input();
    gm.page = GmP_None;
    gm_pause_forget();
    gm_forget();
    set_players_packet_action(player, PckA_TogglePause, 0, 0, 0, 0);
    frontend_queue_message(GUIStr_SaveLoadFailed);
    quit_game = 1;
}

/******************************************************************************/
/* Input */

/** A name or a password typed (Save Game's slot, the Online password): 1 Enter, -1 Escape (Android's Back, its edge
 *  swipe), -2 the keyboard put away, 0 still typing. A phone keyboard's Enter comes as its press and release in one
 *  frame (never seen held: the last key, or a new line in the text). */
static int gm_text_typing(char *buf, size_t size)
{
    if (lbKeyOn[KC_ESCAPE])
    {
        clear_key_pressed(KC_ESCAPE);
        return -1;
    }
    if (!LbIsTextInputActive())
        return -2;
    if (lbKeyOn[KC_RETURN] || lbKeyOn[KC_NUMPADENTER])
    {
        clear_key_pressed(KC_RETURN);
        clear_key_pressed(KC_NUMPADENTER);
        return 1;
    }
    if ((lbInkey == KC_RETURN) || (lbInkey == KC_NUMPADENTER))
    {
        clear_key_pressed(lbInkey);
        lbInkey = KC_UNASSIGNED;
        return 1;
    }
    char in[64];
    if (LbGetTextInput(in, sizeof(in)) > 0)
    {
        for (const char *p = in; *p != '\0'; p++)
        {
            if ((*p == '\n') || (*p == '\r'))
                return 1;
            const size_t n = strlen(buf);
            if (((unsigned char)*p >= 32) && (*p != 127) && (n + 1 < size))
            {
                buf[n] = *p;
                buf[n + 1] = '\0';
            }
        }
    }
    if (lbInkey != KC_UNASSIGNED)
    {
        if ((lbInkey == KC_BACK) || (lbInkey == KC_DELETE))
        {
            size_t n = strlen(buf);
            while ((n > 0) && (((unsigned char)buf[n - 1] & 0xC0) == 0x80))
                n--; /* (a whole UTF-8 letter) */
            if (n > 0)
                n--;
            buf[n] = '\0';
        }
        clear_key_pressed(lbInkey);
        lbInkey = KC_UNASSIGNED;
    }
    return 0;
}


static void gm_typing_done(TbBool keep)
{
    const int i = gm.typing;
    if (i>=0) LbStopTextInput();
    gm.typing = -1;
    if (!keep || (i < 0) || (gm.typed[0] == '\0'))
        return;
    gm_set_int(i, atoi(gm.typed), true);
}

/* endless (2026-12-10, Android): the finger's distance from the knob when it took it: the knob keeps it, so it moves
   by the finger's moves and never jumps to where the finger landed (the user: "unable to do gradual slider movements
   ... It kinda teleports") */
static int gm_drag_dx;

/** The slider's knob on the screen (pixels; -1: its row isn't shown). */
static inline int gm_knob_x(int i) /* (Android only) */
{
    for (int k = 0; k < gm.shown; k++)
    {
        const int r = gm.first[gm.page] + k;
        if (gm.rows[r].opt != i)
            continue;
        struct GmCtl c;
        gm_ctl(gm_row_r[r], &c);
        const struct GmOpt *o = &gm_opts[i];
        const float w = fmaxf(1.0f, c.track.x1 - c.track.x0);
        const float frac = (o->hi > o->lo) ? (float)(gm_get(i) - o->lo) / (float)(o->hi - o->lo) : 0.0f;
        return (int)(c.track.x0 + fminf(1.0f, fmaxf(0.0f, frac)) * w + 0.5f);
    }
    return -1;
}

static void gm_slider_to(int i, int mx, TbBool final)
{
    for (int k = 0; k < gm.shown; k++)
    {
        const int r = gm.first[gm.page] + k;
        if (gm.rows[r].opt != i)
            continue;
        struct GmCtl c;
        gm_ctl(gm_row_r[r], &c);
        const struct GmOpt *o = &gm_opts[i];
        const float w = fmaxf(1.0f, c.track.x1 - c.track.x0);
        const float frac = fminf(1.0f, fmaxf(0.0f, ((float)mx - c.track.x0) / w));
        const int v = o->lo + (int)floorf(frac * (float)(o->hi - o->lo) + 0.5f);
        if (final || (v != gm_get(i)))
            gm_set_int(i, v, final);
        return;
    }
}

static void gm_click(const struct GmHit *h)
{
    if ((h->opt >= 0) && (gm_off_reason(h->opt) != NULL) && (h->kind != GmH_Link))
        return; /* (greyed: its tooltip says why) */
    if ((h->kind == GmH_Assist) && (gm_assist_off() != NULL))
        return;
    /* every click clicks, as the game's own buttons do (the user, 2026-12-08: "the "Back" buttons do not have the
       click sound"; none of this menu's buttons had it) */
    do_sound_menu_click();
    switch (h->kind)
    {
    case GmH_Button:
        gm_button(h->arg);
        break;
    case GmH_Back:
        gm_back();
        break;
    case GmH_Assist:
        gm_assist_pick(h->arg);
        break;
    case GmH_Left:
        gm_step_choice(h->opt, -1);
        break;
    case GmH_Right:
        gm_step_choice(h->opt, 1);
        break;
    case GmH_Value:
        if (gm_opts[h->opt].kind == GmK_Toggle)
            gm_set_index(h->opt, (gm_get(h->opt) == 1) ? 0 : 1, true);
        else
            gm_step_choice(h->opt, 1);
        break;
    case GmH_Box:
        gm.typing = h->opt;
        LbStartNumberInput();
        snprintf(gm.typed, sizeof(gm.typed), "%d", gm_get(h->opt));
        lbInkey = KC_UNASSIGNED;
        break;
    case GmH_Link:
        if (gm.page==GmP_Assist && h->arg==GmP_Assist) gm_assist_exchange(true);
        else gm_go(h->arg);
        break;
    case GmH_Slot:
        if (gm.page == GmP_SaveGame)
            gm_slot_edit(h->arg);
        else if (gm_slot_loadable(h->arg))
            gm_slot_load(h->arg);
        break;
    case GmH_Key:
        gm.defining = true;
        gm.defining_key = h->arg;
        defining_a_key = 1;
        defining_a_key_id = h->arg;
        lbInkey = KC_UNASSIGNED;
        SYNCLOG("Game Menu: defining the key for action %d", (int)h->arg);
        break;
    default:
        break;
    }
}

static int gm_t_downs, gm_t_ups, gm_t_calls; /* (presses, lets-go and input calls the menu saw: the test's log) */

static TbBool gm_input(void)
{
    gm_t_calls++;
    gm_layout();
    const int mx = GetMouseX(), my = GetMouseY();
    if (gm.defining)
    {
        define_key_input();
        if (!defining_a_key)
        {
            gm.defining = false;
            save_settings();
            SYNCLOG("Game Menu: the key for action %d is set", gm.defining_key);
        }
        left_button_released = left_button_clicked = 0;
        right_button_released = right_button_clicked = 0;
        gm.was_down = (lbDisplay.MLeftButton != 0);
        return true;
    }
    if (right_button_clicked && gm.sl_edit<0 && !gm.pw_edit)
    {
        const struct GmHit *h=gm_hit_at(mx,my);
        if (h && ((h->kind==GmH_Box && h->opt!=gm.typing) ||
            (h->kind==GmH_Button && h->arg==GmB_PassField) ||
            (h->kind==GmH_Slot && gm.page==GmP_SaveGame)))
        {
            gm_typing_done(true);
            gm_click(h);
        }
    }
    if ((gm.sl_edit>=0 && ui_edit_input(gm.sl_text,sizeof(gm.sl_text),EditText)) ||
        (gm.pw_edit && ui_edit_input(gm.pw_text,sizeof(gm.pw_text),EditSecret)) ||
        (gm.typing>=0 && ui_edit_input(gm.typed,5,EditNumber))) return true;
    if (gm.sl_edit >= 0)
    {
        /* the save's name: Enter saves; Escape (Android's Back, its edge swipe) or the keyboard put away cancels */
        const int t = gm_text_typing(gm.sl_text, sizeof(gm.sl_text));
        if (t != 0)
        {
            if (t == -1)
                SYNCLOG("Game Menu: the save's name cancelled (Back)");
            else if (t == -2)
                SYNCLOG("Game Menu: the save's name cancelled (the keyboard put away)");
            gm_slot_edit_done(t > 0);
            return true;
        }
    }
    if (gm.pw_edit)
    {
        /* the Online password: as a save's name */
        const int t = gm_text_typing(gm.pw_text, sizeof(gm.pw_text));
        if (t != 0)
        {
            gm_pw_done(t > 0);
            return true;
        }
    }
    if (gm.typing >= 0)
    {
        if (lbKeyOn[KC_ESCAPE])
        {
            clear_key_pressed(KC_ESCAPE);
            gm_typing_done(false);
            return true;
        }
        if (lbKeyOn[KC_RETURN] || lbKeyOn[KC_NUMPADENTER])
        {
            clear_key_pressed(KC_RETURN);
            clear_key_pressed(KC_NUMPADENTER);
            gm_typing_done(true);
            return true;
        }
        ui_edit_number(gm.typed,4);
    }
    if (lbKeyOn[KC_ESCAPE])
    {
        clear_key_pressed(KC_ESCAPE);
        gm_back();
        return true;
    }
    if (gm.front && right_button_clicked)
    {
        /* (the main menu's screens: a right-click goes back, as Escape does) */
        right_button_clicked = right_button_released = 0;
        gm_back();
        return true;
    }
    if ((wheel_scrolled_up || wheel_scrolled_down) && !gm.button_page)
    {
        gm.first[gm.page] = max(0, min(gm.max_first, gm.first[gm.page] + (wheel_scrolled_down ? 2 : -2)));
        wheel_scrolled_up = wheel_scrolled_down = false;
        gm_layout();
    }
    const TbBool down = (lbDisplay.MLeftButton != 0);
    if (down && !gm.was_down)
    {
        gm_t_downs++;
        const struct GmHit *h = gm_hit_at((float)mx, (float)my);
        if (h != NULL)
            gm.press = *h;
        else
            gm.press.kind = GmH_None;
        if ((gm.typing >= 0) && ((h == NULL) || (h->kind != GmH_Box) || (h->opt != gm.typing)))
            gm_typing_done(true);
        if (gm.pw_edit && ((h == NULL) || (h->kind != GmH_Button) || (h->arg != GmB_PassField)))
            gm_pw_done(true);
        if ((h != NULL) && (h->kind == GmH_Track))
        {
            gm.drag_opt = h->opt;
#ifdef KFX_ANDROID
            {
                const int kx = gm_knob_x(h->opt);
                gm_drag_dx = (kx >= 0) ? kx - mx : 0;
            }
#else
            gm_drag_dx = 0;
#endif
            gm_slider_to(h->opt, mx + gm_drag_dx, false);
        } else if ((h != NULL) && (h->kind == GmH_Bar))
        {
            float ty, th, travel;
            gm_bar_thumb(&ty, &th, &travel); /* (the thumb as this look draws it) */
            if (((float)my < ty) || ((float)my >= ty + th))
            {
                /* (beside the thumb: a page on, with the click) */
                do_sound_menu_click();
                gm.first[gm.page] = max(0, min(gm.max_first, gm.first[gm.page] + (((float)my < ty) ? -gm.shown : gm.shown)));
            } else
            {
                gm.bar_drag = true;
                gm.grab_y = (float)my;
                gm.grab_first = gm.first[gm.page];
            }
        }
    }
    if (gm.drag_opt >= 0)
    {
        if (down)
            gm_slider_to(gm.drag_opt, mx + gm_drag_dx, false);
        else
        {
            gm_slider_to(gm.drag_opt, mx + gm_drag_dx, true);
            if (gm.drag_opt >= 0)
                gm_after_set(gm.drag_opt, true);
            gm.drag_opt = -1;
            gm.press.kind = GmH_None;
        }
    }
    if (gm.bar_drag)
    {
        float ty, th, track;
        gm_bar_thumb(&ty, &th, &track);
        if (track > 1.0f)
            gm.first[gm.page] = max(0, min(gm.max_first, gm.grab_first + (int)floorf(((float)my - gm.grab_y) / track *
                (float)gm.max_first + 0.5f)));
        if (!down)
        {
            gm.bar_drag = false;
            gm.press.kind = GmH_None;
        }
    }
    gm.was_down = down;
    if (left_button_released)
    {
        gm_t_ups++;
        left_button_released = 0;
        const struct GmHit *h = gm_hit_at((float)mx, (float)my);
        if ((h != NULL) && (gm.press.kind == h->kind) && (gm.press.opt == h->opt) && (gm.press.arg == h->arg) &&
            (h->kind != GmH_Track) && (h->kind != GmH_Bar) && (h->kind != GmH_Row))
            gm_click(h);
        gm.press.kind = GmH_None;
    }
    left_button_clicked = 0;
    right_button_released = right_button_clicked = 0;
    return true;
}

/******************************************************************************/
/* In a game */

TbBool world_game_menu_modern(void)
{
    /* (both looks since 2026-12-16: the classic one is drawn with the game's own sprites, gm_classic_paint) */
    return !netstate_dedicated();
}

TbBool world_game_menu_open(void)
{
    return (gm.page != GmP_None) && !gm.front;
}

void world_game_menu_show(void)
{
    if (gm.page != GmP_None)
        return;
    gm.front = false;
    gm_values_load();
    gm_reset_input();
    gm.page = GmP_Menu;
    gm_pause.check_at = 0;
    gm_plan.ready=false;
    if (world_mode_active() && get_active_computer_assist_slot()>=0) gm_assist_exchange(false);
    if (gm.unpause_due)
    {
        gm.unpause_due = false; /* (opened again before the pause's end went: it is still the menu's pause) */
        gm.paused_by_us = true;
    } else if (gm_should_pause() && !flag_is_set(game.operation_flags, GOF_Paused))
    {
        gm.paused_by_us = true;
        gm_pause.due = true;
        gm_pause_tick(); /* (at once if a toggle can go through) */
    }
    SYNCLOG("Game Menu: opened%s", gm.paused_by_us ? " (the world paused while it shows)" : "");
}

void world_game_menu_close(void)
{
    if ((gm.page == GmP_None) || gm.front)
        return;
    gm_flush();
    gm_reset_input();
    gm.page = GmP_None;
    gm_forget();
    if (gm.paused_by_us)
    {
        gm.paused_by_us = false;
        if (gm_pause.due)
            gm_pause.due = false; /* (its pause never went: nothing to end) */
        else
            gm.unpause_due = true;
    }
    SYNCLOG("Game Menu: closed");
}

void world_game_menu_draw(void)
{
    gm_test(true);
    if (!gm.front)
    {
        gm_pause_tick();
        gm_queue_tick();
    }
    if ((gm.page == GmP_None) || gm.front)
        return;
    gm_layout();
    const int mx = GetMouseX(), my = GetMouseY();
    gm_hover(mx, my);
    if (gm_classic())
    {
        gm_classic_paint(mx, my);
        gm_classic_tip();
    } else
    {
        gm_paint(mx, my);
        gm_tip();
    }
    gm_test_shot();
}

TbBool world_game_menu_swipe_at(long x, long y)
{
    if ((gm.page == GmP_None) || gm.button_page) /* (in a world or the main menu's Options) */
        return false;
    const struct GmHit *h = gm_hit_at((float)x, (float)y);
    return (h == NULL) || ((h->kind != GmH_Track) && (h->kind != GmH_Bar)); /* (a slider and the bar drag) */
}

TbBool world_game_menu_drag_at(long x, long y)
{
    if (gm.page == GmP_None) /* (in a world or the main menu's Options) */
        return false;
    const struct GmHit *h = gm_hit_at((float)x, (float)y);
    return (h != NULL) && ((h->kind == GmH_Track) || (h->kind == GmH_Bar));
}

/* A match ends for the local player even in possession or on the parchment map. */
static struct GmR dm_return_button(float unit)
{
    const float cx = MyScreenWidth * 0.5f, cy = MyScreenHeight * 0.5f;
    return (struct GmR){cx - 138 * unit, cy + 8 * unit, cx + 138 * unit, cy + 52 * unit};
}

static float dm_result_scale(void)
{
    return fminf(MyScreenWidth / 640.0f, MyScreenHeight / 480.0f);
}

TbBool dm_result_visible(void)
{
    return !replay.load_enable && dm_match_result() >= DmO_Won;
}

void dm_result_draw(void)
{
    if (!dm_result_visible())
        return;
    enum DmOutcome result = dm_match_result();
    if (dm_room.active && result != DmO_Draw) {
        struct DmSetup board = { .opponents = dm_room.roster.count-1 };
        for (int i = 0; i < dm_room.roster.count; ++i) board.teams[i] = dm_room.roster.member[i].team;
        result = dm_outcome(&board,dm_room.self,dm_eliminated());
    }
    const TbBool spanish = install_info.lang_id == Lang_Spanish;
    const char *title = result == DmO_Won ? (spanish ? "Victoria" : "Victory") :
        result == DmO_Lost ? (spanish ? "Derrota" : "Defeat") : (spanish ? "Empate" : "Draw");
    const float u = dm_result_scale();
    const float x = MyScreenWidth * 0.5f - 192 * u, y = MyScreenHeight * 0.5f - 84 * u;
    const struct GmR button = dm_return_button(u);
    const TbBool hot = gm_in(&button, GetMouseX(), GetMouseY());
    const unsigned short flags = RendererGetDrawFlags();
    RendererSetDrawFlags(0);
    const TbBool was_front = cg_front;
    cg_front = false;
    world_window_frame((int)x, (int)y, (int)(384 * u), (int)(168 * u), max(8, (int)(22 * u)));
    cg_display(x, y + 23 * u, 384 * u, 54 * u, 1, 38 * u, true, title);
    cg_button(&button, hot ? UmS_Hot : UmS_Normal, false, 1, spanish ? "Volver al men\u00fa" : "Main menu");
    cg_front = was_front;
    RendererSetDrawFlags(flags);
    set_pointer_graphic_menu();
}

TbBool dm_result_inputs(void)
{
    if (!dm_result_visible())
        return false;
    const struct GmR button = dm_return_button(dm_result_scale());
    const TbBool clicked = left_button_clicked && gm_in(&button, GetMouseX(), GetMouseY());
    left_button_clicked = left_button_released = 0;
    if (clicked || is_key_pressed(KC_RETURN, KMod_DONTCARE) || is_key_pressed(KC_ESCAPE, KMod_DONTCARE))
    {
        clear_key_pressed(KC_RETURN);
        clear_key_pressed(KC_ESCAPE);
        /* Use the regular exit packet so the built-in host shuts down too. */
        if (gm.page != GmP_None)
            gm_quit(false);
        else
            gui_quit_game(NULL);
    }
    return true;
}

TbBool world_game_menu_inputs(void)
{
    if (!gm.front)
        gm_pause_tick(); /* (the drawing does it too; a view that draws no panel still gets it) */
    if ((gm.page == GmP_None) || gm.front)
        return false;
    return gm_input();
}

/******************************************************************************/
/* In the main menu */

TbBool world_game_menu_front_open(void)
{
    return (gm.page != GmP_None) && gm.front;
}

void world_game_menu_front_show(void)
{
    if (world_game_menu_open())
        world_game_menu_close();
    gm.front = true;
    gm.nact = 0;
    gm_pause_forget(); /* (a world's pause is that world's: it is gone) */
    gm_values_load();
    gm_reset_input();
    gm.page = GmP_Options;
    SYNCLOG("Game Menu: the main menu's Options opened");
}

void world_game_menu_front_close(void)
{
    if (!gm.front)
        return;
    gm_flush();
    gm_reset_input();
    gm.page = GmP_None;
    gm.front = false;
    gm_forget();
}

void world_game_menu_front_draw(void)
{
    if (!world_game_menu_front_open())
        return;
    gm_layout();
    const int mx = GetMouseX(), my = GetMouseY();
    gm_hover(mx, my);
    if (gm_classic())
    {
        gm_classic_paint(mx, my);
        gm_classic_tip();
    } else
    {
        gm_paint(mx, my);
        gm_tip();
    }
    gm_test_shot();
}

TbBool world_game_menu_front_input(void)
{
    if (!world_game_menu_front_open())
        return false;
    return gm_input();
}

TbBool world_game_menu_clear_view(void)
{
    return world_game_menu_front_open() && ((gm.page == GmP_Video) || (gm.page == GmP_Advanced));
}

/******************************************************************************/
/* The main menu's scenery copy: what the Options changed, re-read */

static const char *const gm_view_keys[] = {
    "ANTI_ALIASING", "SUPERSAMPLING", "SHARPEN", "DYNAMIC_LIGHTING", "AMBIENT_OCCLUSION", "DEPTH_SHADOWS", "SOFT_SHADOWS",
    "RELIEF", "WALL_RIMS", "ROUGH_EDGES", "DARK_WALL_SIDES", "HIDE_TILE_GRID", "WATER_SHADER", "WATER_EFFECTS",
    "LAVA_SHADER", "ICE_SHADER", "ICE_EDGES", "HEAT_SHIMMER", "CREATURE_MODELS", "SPRITE_UPSCALING", "EDGE_SMOOTHING",
    "SPRITE_RELIEF", "PARTICLES", "DEPTH_FOG", "VOLUMETRIC_FOG", "BLOOM", "COLOUR_GRADING", "VIGNETTE", "FILM_GRAIN",
    "CREATURE_STATUS_SIZE", "GUI_BLINK_RATE", "NEUTRAL_FLASH_RATE", "CENSORSHIP",
};

/** A hash of settings.toml (0: none): a change seen even within the same second. */
static unsigned long gm_settings_stamp(void)
{
    const char *fname = prepare_file_path(FGrp_Save, "settings.toml");
    FILE *f = (fname != NULL) ? fopen(fname, "rb") : NULL;
    if (f == NULL)
        return 0;
    uint32_t h = 2166136261u;
    unsigned char buf[4096];
    size_t got;
    while ((got = fread(buf, 1, sizeof(buf), f)) > 0)
        for (size_t i = 0; i < got; i++)
        {
            h ^= buf[i];
            h *= 16777619u;
        }
    fclose(f);
    return (unsigned long)h | 1UL;
}

void world_game_menu_attract_tick(void)
{
    static unsigned long checked_at = 0, cfg_stamp = 0, set_stamp = 0;
    static TbBool started = false;
    const unsigned long now = (unsigned long)LbTimerClock();
    if (started && (now - checked_at < 400UL))
        return;
    checked_at = now;
    const unsigned long cfg = config_keeperfx_stamp(), set = gm_settings_stamp();
    if (!started)
    {
        started = true;
        cfg_stamp = cfg;
        set_stamp = set;
        return;
    }
    if (cfg != cfg_stamp)
    {
        cfg_stamp = cfg;
        const int n = config_keeperfx_reload_keys(gm_view_keys, (int)(sizeof(gm_view_keys) / sizeof(gm_view_keys[0])));
        SYNCLOG("Menu scenery: keeperfx.cfg changed: %d of its view settings read again", n);
    }
    if (set != set_stamp)
    {
        set_stamp = set;
        load_settings();
        /* the background world stays at the game's default gamma (main.cpp, 2026-12-08); the player's own setting is
           read again but not used here (audit 2026-12-09: saving any Options change in the main menu made the
           background lighter again) */
        const unsigned short own_gamma = settings.gamma_correction;
        set_gamma(0, 1);
        settings.gamma_correction = own_gamma;
        struct UserState *ustate = get_local_user_state();
        if (!user_state_invalid(ustate))
            ustate->prefs[UPref_WallHeight] = settings.video_cluedo_mode;
        SYNCLOG("Menu scenery: settings.toml changed: shadows %d, view distance %d, gamma %d, wall height %d read again",
            (int)settings.video_shadows, (int)settings.view_distance, (int)settings.gamma_correction,
            (int)settings.video_cluedo_mode);
    }
}

/******************************************************************************/
/* Test hook KFX_GAME_MENU="<step>,<step>,...": one step every 700 ms (w<ms> waits longer), in a game and in the main
   menu's Options. m opens the Game Menu (as Escape does: turn_on_menu(GMnu_OPTIONS)); g<page> goes to a page (2 Options,
   3 Game, 4 Video, 5 Advanced, 6 Sound, 7 Mouse & Keyboard, 8 Define Keys); k<n> clicks the button page's n-th button;
   s<KEY>=<value> sets an option as the menu does (a choice's value or label, a number); t<KEY> shows that option's
   tooltip (until the next page); d<n> scrolls the list to its n-th row; p a screenshot (scrshots/gamemenu_<n>.png);
   x Escape; c closes it; o clicks Online; through the mouse: h<n> puts the pointer on the n-th Computer Assist icon,
   a<n> does and presses the left button there, b<n> does that on the page's n-th button, r lets go; l logs the
   Computer Assist row's state. */

static int gm_opt_by_key(const char *key, size_t n)
{
    for (int i = 0; i < GM_OPTS; i++)
    {
        if (gm_opts[i].touch_only && !world_touch_enabled())
            continue;
        const char *k = (gm_opts[i].key != NULL) ? gm_opts[i].key : gm_opts[i].label;
        if ((strlen(k) == n) && (strncmp(k, key, n) == 0))
            return i;
    }
    return -1;
}

static void gm_test_set(const char *arg)
{
    const char *eq = strchr(arg, '=');
    if (eq == NULL)
        return;
    const int i = gm_opt_by_key(arg, (size_t)(eq - arg));
    if (i < 0)
    {
        SYNCLOG("Game Menu test: no option %.*s", (int)(eq - arg), arg);
        return;
    }
    char v[64];
    snprintf(v, sizeof(v), "%s", eq + 1);
    char *end = strchr(v, ',');
    if (end != NULL)
        *end = '\0';
    const struct GmOpt *o = &gm_opts[i];
    if ((o->kind == GmK_Toggle) || (o->kind == GmK_Choice))
    {
        int idx = -1;
        for (int k = 0; k < o->nch; k++)
            if (gm_eq(v, o->ch[k].value) || gm_eq(v, o->ch[k].label))
                idx = k;
        if ((idx < 0) && (o->special != GmX_None))
            idx = atoi(v);
        if ((idx < 0) && (o->kind == GmK_Toggle))
            idx = (gm_truth(v) > 0) ? 1 : 0;
        if (idx >= 0)
            gm_set_index(i, idx, true);
    } else
        gm_set_int(i, atoi(v), true);
    SYNCLOG("Game Menu test: %s set to %s", (o->key != NULL) ? o->key : o->label, v);
}

/* Test step A[<page>] (2026-12-10, "every option, toggle, slider working"): every option of the Options pages (or of
   one page) set to each of its values - a slider or a number to its ends and middle - and read back (the game's own
   value, and the settings file's for a filed option); then set back to the player's. One option a frame.
   Not the screen modes (Display Resolution, Resolution): they switch the screen; their own tests do that. */
static struct { int i, page, options, values, wrong; } gm_sweep = {-1, 0, 0, 0, 0};

static TbBool gm_sweep_check(int i, int want, const char *want_text)
{
    const struct GmOpt *o = &gm_opts[i];
    const int got = gm_get(i);
    TbBool ok = ((o->special == GmX_SoundFx) || (o->special == GmX_Voice) || (o->special == GmX_Music)) ?
        (abs(got - want) <= 1) : (got == want); /* (a volume is kept as 0-127: a percent comes back within 1) */
    char filed[GM_VAL] = "";
    if (ok && (want_text != NULL) && (o->key != NULL) && ((o->store == GmS_Cfg) || (o->store == GmS_Launcher)))
        ok = config_file_get(o->store, o->key, filed, sizeof(filed)) && gm_eq(filed, want_text);
    gm_sweep.values++;
    if (!ok)
    {
        gm_sweep.wrong++;
        SYNCLOG("Options sweep: %s set to %d (%s) reads back %d (the file: '%s'): WRONG", o->label, want,
            (want_text != NULL) ? want_text : "-", got, filed);
    }
    return ok;
}

static void gm_sweep_one(int i)
{
    const struct GmOpt *o = &gm_opts[i];
    if ((o->special == GmX_DisplayRes) || (o->special == GmX_Resolution) || (gm_off_reason(i) != NULL))
    {
        SYNCLOG("Options sweep: %s left alone (%s)", o->label, (gm_off_reason(i) != NULL) ? gm_off_reason(i) : "screen modes");
        return;
    }
    const int was = gm_get(i);
    char was_text[GM_VAL];
    snprintf(was_text, sizeof(was_text), "%s", gm.val[i]);
    const int before = gm_sweep.wrong;
    int n = 0;
    if ((o->kind == GmK_Toggle) || (o->kind == GmK_Choice))
    {
        const int nch = gm_nchoices(i);
        for (int k = 0; k < nch; k++, n++)
        {
            gm_set_index(i, k, true);
            gm_sweep_check(i, k, (o->store == GmS_Special) ? NULL : o->ch[k].value);
        }
        gm_set_index(i, was, true);
    } else
    {
        int lo = o->lo, hi = o->hi;
        if (hi <= lo)
        {
            lo = was;
            hi = was;
        }
        const int vals[3] = {lo, lo + ((hi - lo) / 2 / max((int)o->step, 1)) * max((int)o->step, 1), hi};
        for (int k = 0; k < 3; k++, n++)
        {
            gm_set_int(i, vals[k], true);
            char t[16];
            snprintf(t, sizeof(t), "%d", vals[k]);
            gm_sweep_check(i, vals[k], (o->store == GmS_Special) ? NULL : t);
        }
        if (o->store == GmS_Special)
            gm_set_int(i, was, true);
    }
    if (o->store != GmS_Special)
    {
        snprintf(gm.val[i], GM_VAL, "%s", was_text);
        gm_after_set(i, true); /* (the player's own value, as it was written) */
    }
    gm_sweep.options++;
    SYNCLOG("Options sweep: %s (%s page %s): %d values %s; back to %d", o->label,
        (o->when == GmW_Live) ? "live" : (o->when == GmW_World) ? "next world" : (o->when == GmW_Restart) ? "restart" : "launcher",
        gm_page_title(o->page), n, (gm_sweep.wrong == before) ? "read back" : "NOT all read back", gm_get(i));
}

/* one option a frame; true while the sweep runs */
static TbBool gm_sweep_tick(void)
{
    if (gm_sweep.i < 0)
        return false;
    while (gm_sweep.i < GM_OPTS)
    {
        const int i = gm_sweep.i++;
        const struct GmOpt *o = &gm_opts[i];
        if ((o->kind != GmK_Toggle) && (o->kind != GmK_Choice) && (o->kind != GmK_Slider) && (o->kind != GmK_Number))
            continue;
        if (o->touch_only && !world_touch_enabled())
            continue;
        if ((gm_sweep.page != 0) && (o->page != gm_sweep.page))
            continue;
        gm_sweep_one(i);
        return true;
    }
    SYNCLOG("Options sweep: done: %d options, %d values, %d wrong", gm_sweep.options, gm_sweep.values, gm_sweep.wrong);
    gm_sweep.i = -1;
    return false;
}

/** ingame: called from a game's frame (world_game_menu_draw), else from the main menu's (front_main_draw). */
/* the test's screenshot, taken once the menu is drawn (the software renderer saves the screen at once) */
static char gm_shot_name[64];

static void gm_test_shot(void)
{
    if (gm_shot_name[0] == '\0')
        return;
    take_screenshot(gm_shot_name);
    gm_shot_name[0] = '\0';
}

static void gm_test(TbBool ingame)
{
    static const char *steps = NULL;
    static TbBool read = false;
    static unsigned long next_at = 0;
    static int shots = 0;
    if (!read)
    {
        steps = getenv("KFX_GAME_MENU");
        read = true;
        next_at = (unsigned long)LbTimerClock() + 1500UL;
    }
    if ((steps == NULL) || (*steps == '\0'))
    {
        gm_sweep_tick();
        return;
    }
    const unsigned long now = (unsigned long)LbTimerClock();
    if (gm_sweep_tick())
    {
        next_at = now + 700UL;
        return;
    }
    if (now < next_at)
        return;
    const char op = *steps;
    /* (a step waits for its place: m for a game, f for the main menu, the others for an open menu) */
    if (op == 'm')
    {
        if (!ingame || (gm.page != GmP_None))
            return;
    } else if (op == 'f')
    {
        if (ingame || (frontend_menu_state != FeSt_MAIN_MENU))
            return;
    } else if ((op != 'w') && ((gm.page == GmP_None) || (ingame == gm.front)))
        return;
    const char *arg = steps + 1;
    const char *comma = strchr(steps, ',');
    char a[96];
    snprintf(a, sizeof(a), "%.*s", (int)((comma != NULL) ? (size_t)(comma - arg) : strlen(arg)), arg);
    steps = (comma != NULL) ? comma + 1 : "";
    next_at = now + 700UL;
    SYNCLOG("Game Menu test: step %c%s (page %s)", op, a, gm_page_title(gm.page));
    switch (op)
    {
    case 'm':
        turn_on_menu(GMnu_OPTIONS);
        break;
    case 'f':
        frontend_set_state(FeSt_FEOPTIONS);
        break;
    case 'g':
        gm_go(atoi(a));
        break;
    case 'k':
    {
        gm_layout();
        const int n = atoi(a);
        if ((n >= 0) && (n < gm.nbtn))
            gm_button(gm.btn[n]);
        break;
    }
    case 'u':
        /* Park the test pointer clear of the rows before a screenshot. */
        LbMouseSetPositionInitial(3, 3);
        break;
    case 'y':
        if (gm.page==GmP_Assist) gm_assist_exchange(true);
        break;
    case 's':
        gm_test_set(a);
        break;
    case 'A':
        gm_sweep.i = 0;
        gm_sweep.page = atoi(a);
        gm_sweep.options = gm_sweep.values = gm_sweep.wrong = 0;
        SYNCLOG("Options sweep: every option%s", (gm_sweep.page != 0) ? " of one page" : "");
        break;
    case 't':
        gm_tipst.forced_opt = gm_opt_by_key(a, strlen(a));
        break;
    case 'd':
        gm.first[gm.page] = atoi(a);
        break;
    case 'p':
        gm_test_shot(); /* (one still waiting: the menu wasn't drawn since) */
        snprintf(gm_shot_name, sizeof(gm_shot_name), "scrshots/gamemenu_%d.png", shots++);
        break;
    case 'x':
        gm_back();
        break;
    case 'c':
        if (gm.front)
            frontend_set_state(FeSt_MAIN_MENU);
        else
            world_game_menu_close();
        break;
    case 'o':
        world_online_click(NULL);
        break;
    case 'h':
    case 'a':
    {
        gm_layout();
        const int n = atoi(a);
        if (gm.assist && (n >= 0) && (n < COMPUTER_ASSIST_TYPES_COUNT))
        {
            const struct GmR *r = &gm.assist_r[n];
            const int ps = max((int)pixel_size, 1);
            LbMouseSetPositionInitial((long)((r->x0 + r->x1) * 0.5f) / ps, (long)((r->y0 + r->y1) * 0.5f) / ps);
            if (op == 'a')
            {
                static struct TbPoint none = {0, 0};
                mouseControl(MActn_LBUTTONDOWN, &none);
            }
            SYNCLOG("Game Menu test: the pointer on Computer Assist icon %d at (%d,%d)-(%d,%d)%s", n, (int)r->x0, (int)r->y0,
                (int)r->x1, (int)r->y1, (op == 'a') ? ", the left button pressed" : "");
        } else
            SYNCLOG("Game Menu test: no Computer Assist icon %d (row shown %d)", n, (int)gm.assist);
        break;
    }
    case 'b': /* (the pointer on the page's n-th button, the left button pressed; r lets go: a click by the mouse) */
    {
        gm_layout();
        const int n = atoi(a);
        for (int i = 0; (n >= 0) && (n < gm.nbtn) && (i < gm.nhit); i++)
        {
            const struct GmHit *h = &gm.hit[i];
            if ((h->kind != GmH_Button) || (h->arg != gm.btn[n]))
                continue;
            const int ps = max((int)pixel_size, 1);
            LbMouseSetPositionInitial((long)((h->r.x0 + h->r.x1) * 0.5f) / ps, (long)((h->r.y0 + h->r.y1) * 0.5f) / ps);
            static struct TbPoint none = {0, 0};
            mouseControl(MActn_LBUTTONDOWN, &none);
            SYNCLOG("Game Menu test: the pointer on button %d at (%d,%d)-(%d,%d), the left button pressed", n, (int)h->r.x0,
                (int)h->r.y0, (int)h->r.x1, (int)h->r.y1);
            break;
        }
        break;
    }
    case 'r':
    {
        SYNCLOG("Game Menu test: letting go: pressed on %d/%d/%d; the menu saw %d presses, %d lets-go; the pointer at (%d,%d), "
            "the button %d; input calls %d, curtain %d, paused %d, mouse off %d, fade %d, input held %d", (int)gm.press.kind,
            (int)gm.press.opt, (int)gm.press.arg, gm_t_downs, gm_t_ups, GetMouseX(), GetMouseY(), (int)lbDisplay.MLeftButton,
            gm_t_calls, (int)world_curtain_up(), (int)flag_is_set(game.operation_flags, GOF_Paused),
            (int)((get_local_user_state()->init_flags & UsrIF_MouseInputDisabled) != 0), (int)get_local_map_fade(),
            (int)builtin_server_direct_holds_input());
        static struct TbPoint none = {0, 0};
        mouseControl(MActn_LBUTTONUP, &none);
        break;
    }
    case 'l':
    {
        const struct Computer2 *comp = get_computer_player(my_player_number);
        const struct UserState *ustate = get_local_user_state();
        const char *off = gm_assist_off();
        SYNCLOG("Game Menu test: Computer Assist: row shown %d, chosen %d (the keeper's assistant: model %d, its slot %d, on %d; "
            "the kind setting %d, the user's kind %d), greyed: %s; Online %d", (int)gm.assist, gm_assist_slot(),
            computer_player_invalid(comp) ? -1 : (int)comp->model, get_active_computer_assist_slot(),
            (int)(get_my_dungeon()->computer_enabled & 0x01), (int)settings.computer_assistant_kind,
            user_state_invalid(ustate) ? -1 : (int)ustate->prefs[UPref_StartingComputerAssistantKind], (off != NULL) ? off : "no",
            world_online_state());
        break;
    }
    case 'w':
        next_at = now + (unsigned long)max(0, atoi(a));
        break;
    case 'S':
        /* S<n>: the n-th slot of Save Game / Load Game tapped (n from 0: the list's own order) */
        gm_layout();
        for (int r = 0, k = 0; r < gm.nrows; r++)
        {
            if (gm.rows[r].opt != -2)
                continue;
            if (k++ != atoi(a))
                continue;
            const struct GmHit hit = {{0, 0, 0, 0}, GmH_Slot, -1, gm.rows[r].key};
            SYNCLOG("Game Menu test: slot %d tapped (row %d of %d)", gm.rows[r].key, r, gm.nrows);
            if ((gm.page == GmP_SaveGame) || gm_slot_loadable(gm.rows[r].key))
                gm_click(&hit);
            else
                SYNCLOG("Game Menu test: slot %d has no save: nothing", gm.rows[r].key);
            break;
        }
        break;
    case 'T':
        /* T<text>: the text typed into the save's name; Te: Enter; Tx: the keyboard put away */
        if (strcmp(a, "e") == 0)
            lbKeyOn[KC_RETURN] = 1;
        else if (strcmp(a, "x") == 0)
            LbStopTextInput();
        else if (gm.sl_edit >= 0)
            snprintf(gm.sl_text + strlen(gm.sl_text), sizeof(gm.sl_text) - strlen(gm.sl_text), "%s", a);
        break;
    case 'v':
    {
        char line[400];
        size_t n = 0;
        line[0] = '\0';
        for (int r = 0; r < gm.nrows; r++)
        {
            if (gm.rows[r].opt != -2)
                continue;
            const int slot = gm.rows[r].key;
            n += (size_t)snprintf(line + n, (n < sizeof(line)) ? sizeof(line) - n : 0, "%s%d:%s", (n > 0) ? ", " : "", slot,
                gm_slot_used(slot) ? SaveManager_Entry(slot)->textname : "New Save");
            if (n >= sizeof(line))
                break;
        }
        SYNCLOG("Game Menu test: %s lists %d slots: %s", gm_page_title(gm.page), gm.nrows, line);
        break;
    }
    default:
        break;
    }
}

void world_game_menu_test_tick(void)
{
    gm_test(false);
}
