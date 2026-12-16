package org.keeperrecomped.launcher;

import android.content.Context;
import android.content.SharedPreferences;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.util.ArrayList;
import java.util.Iterator;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

/**
 * Every launcher setting, defined once: the WebView renders the Graphics, Gameplay
 * and Advanced tabs from {@link #schema()}, and {@link ConfigWriter} / {@link GameLauncher}
 * turn the stored values into keeperfx.cfg keys, engine arguments and intent extras.
 * Labels follow the KeeperFX launcher's own settings dialog.
 */
final class Settings {
    enum Type { BOOL, INT, SLIDER, TEXT, CHOICE }

    static final class Def {
        final String tab, section, key, label, help;
        final Type type;
        final String def;
        final String[] options; // value|label pairs for CHOICE
        final int min, max, step; // step: SLIDER only

        Def(String tab, String section, String key, Type type, String def, String label, String help,
            String[] options, int min, int max, int step) {
            this.tab = tab; this.section = section; this.key = key; this.type = type; this.def = def;
            this.label = label; this.help = help; this.options = options; this.min = min; this.max = max; this.step = step;
        }
    }

    private static final List<Def> DEFS = new ArrayList<>();
    private static final Map<String, Def> BY_KEY = new LinkedHashMap<>();

    private static void bool(String tab, String section, String key, boolean def, String label, String help) {
        add(new Def(tab, section, key, Type.BOOL, def ? "1" : "0", label, help, null, 0, 1, 1));
    }

    private static void integer(String tab, String section, String key, int def, int min, int max, String label, String help) {
        add(new Def(tab, section, key, Type.INT, Integer.toString(def), label, help, null, min, max, 1));
    }

    /** A whole number set with a slider, in steps of {@code step}. */
    private static void slider(String tab, String section, String key, int def, int min, int max, int step, String label, String help) {
        add(new Def(tab, section, key, Type.SLIDER, Integer.toString(def), label, help, null, min, max, step));
    }

    private static void text(String tab, String section, String key, String def, String label, String help) {
        add(new Def(tab, section, key, Type.TEXT, def, label, help, null, 0, 0, 1));
    }

    private static void choice(String tab, String section, String key, String def, String label, String help, String... options) {
        add(new Def(tab, section, key, Type.CHOICE, def, label, help, options, 0, 0, 1));
    }

    private static void add(Def d) {
        DEFS.add(d);
        BY_KEY.put(d.key, d);
    }

    static {
        // Graphics
        choice("graphics", "Display", "renderer", "vulkan", "Rendering Backend",
                "Vulkan draws the game on the graphics chip. OpenGL ES draws it the original way, on the processor.", "vulkan|Vulkan", "gles|OpenGL ES");
        choice("graphics", "Display", "fps_cap", "0", "Max. FPS",
                "Presentation cap. Display maximum follows the screen's highest refresh rate.",
                "0|Display maximum", "60|60", "90|90", "120|120", "144|144", "165|165");
        bool("graphics", "Display", "vsync", true, "Enable VSync", "Present in step with the display; prevents tearing.");
        choice("graphics", "Display", "render_scale", "0", "Resolution",
                "Internal rendering size, scaled to fill the screen. Auto keeps the screen's shape at up to 1280 pixels "
                        + "wide on any device; 100% draws every screen pixel (sharper, heavier).",
                "0|Auto", "1.0|100% (native)", "0.75|75%", "0.5|50%");
        choice("graphics", "Display", "viewport_mode", "FULL", "Viewport mode",
                "How the in-game view shares the screen with the sidebar. Full (the default): the view runs under the "
                        + "sidebar, so its cut corners show the game, not black.",
                "ORIGINAL|Original", "FULL|Full", "FULL_LETTERBOX|Full (letterbox)");
        choice("graphics", "Display", "resize_movies", "FIT", "Resize Movies", null,
                "FIT|Fit", "STRETCH|Stretch", "CROP|Crop", "PIXELPERFECT|Pixel perfect", "4BY3|4:3", "4BY3PP|4:3 pixel perfect", "OFF|Off");
        choice("graphics", "Display", "sprite_upscaling", "ORIGINAL", "Sprites",
                "Upscaled: the Imp, the Dungeon Heart and the Treasury gold are drawn from AI-upscaled frames (twice the detail) when you zoom in "
                        + "or possess a creature. Original: the game's own frames.",
                "ORIGINAL|Original", "UPSCALED|Upscaled");
        bool("graphics", "Display", "show_fps", false, "Show FPS counter", "Android overlay with the measured frame rate.");
        bool("graphics", "Display", "second_screen_map", true, "Map on second screen",
                "On devices with a second built-in screen (Retroid Pocket Duo): the level map shows there; touch it to move the camera.");
        choice("graphics", "Effects", "heat_shimmer", "OFF", "Heat shimmer",
                "The air above lava wavers.",
                "OFF|Off", "LOW|Low", "MEDIUM|Medium", "HIGH|High");
        choice("graphics", "Effects", "dynamic_lighting", "OFF", "Dynamic lighting",
                "Coloured lights from torches, spells and lava (lava then lights its walls).",
                "OFF|Off", "LOW|Low", "MEDIUM|Medium", "HIGH|High");
        choice("graphics", "Effects", "depth_shadows", "OFF", "Depth shadows",
                "Shadows at the feet of walls and in gaps.",
                "OFF|Off", "LOW|Low", "MEDIUM|Medium", "HIGH|High");
        choice("graphics", "Effects", "wall_rims", "OFF", "Rounded wall rims",
                "Lit, rounded edges on wall tops.",
                "OFF|Off", "LOW|Low", "MEDIUM|Medium", "HIGH|High");
        choice("graphics", "Effects", "rough_edges", "OFF", "Rough wall edges",
                "Worn, uneven rock edges.",
                "OFF|Off", "LOW|Low", "MEDIUM|Medium", "HIGH|High");
        choice("graphics", "Effects", "hide_tile_grid", "OFF", "Hide the tile grid",
                "Softens the seams between wall tiles.",
                "OFF|Off", "LOW|Low", "MEDIUM|Medium", "HIGH|High");
        choice("graphics", "Effects", "dark_wall_sides", "OFF", "Wall sides as dark gaps",
                "Darkens the sides of walls.",
                "OFF|Off", "LOW|Low", "MEDIUM|Medium", "HIGH|High");
        choice("graphics", "Effects", "lava_shader", "ORIGINAL", "Lava",
                "Shader: lava drawn as a flowing molten surface (pixel keeps the tiles' pixel size).",
                "ORIGINAL|Original", "PIXEL|Shader (pixel)", "SMOOTH|Shader (smooth)");
        choice("graphics", "Effects", "water_shader", "ORIGINAL", "Water surface",
                "Rippled: water drawn as a rippling surface, and splashes take the water's colour.",
                "ORIGINAL|Original", "RIPPLED|Rippled");
        choice("graphics", "Effects", "ice_shader", "TEXTURED", "Ice",
                "Textured: the Ice slab drawn as frosted ice, told apart from snow. Original: the game's own tiles.",
                "TEXTURED|Textured", "ORIGINAL|Original");
        choice("graphics", "Effects", "ice_edges", "ON", "Ice and snow edges",
                "Ice and snow blend into the floors next to them (needs Ice: Textured).",
                "ON|On", "OFF|Off");
        choice("graphics", "Effects", "volumetric_fog", "OFF", "Volumetric fog",
                "Lit mist: portals swirl with glowing mist, graveyards and lava steam, torches light the air.",
                "OFF|Off", "LOW|Low", "MEDIUM|Medium", "HIGH|High");
        choice("graphics", "Effects", "creature_models", "OFF", "3D creatures",
                "On: creatures that have a 3D model (so far the Imp) are drawn as it, animated. Off: the game's own sprites.",
                "OFF|Off", "ON|On");
        choice("graphics", "Interface", "safe_area", "auto", "Screen safe area",
                "Keeps the side panel, the minimap, the clock and the other buttons clear of rounded screen corners and "
                        + "the camera hole. The 3D view still fills the whole screen.",
                "auto|Auto (corners and camera)", "manual|Manual margin", "off|Off (edge to edge)");
        integer("graphics", "Interface", "safe_area_margin", 16, 0, 96, "Manual safe margin (dp)",
                "Used when Screen safe area is Manual: the same margin on every side.");
        bool("graphics", "Interface", "safe_bars", false, "Black bars at the screen edges",
                "Draws the whole game inside the rounded screen corners and the camera hole, with black bars beside it, "
                        + "so nothing is cut off. Screen safe area is not needed then.");
        choice("graphics", "Interface", "window_style", "MODERN", "Window style",
                "Modern: the side panel, menus and windows in the new look. Classic: the original look everywhere.",
                "MODERN|Modern", "CLASSIC|Classic");
        integer("graphics", "Interface", "ui_scale", 100, 50, 300, "UI scale (%)",
                "Size of the in-game side panel, menus, messages and windows. Larger is easier to read and tap on a phone; "
                        + "the 3D view and the main menu keep their size.");
        integer("graphics", "Interface", "creature_status_size", 16, 4, 64, "Creature flower size (px)", null);
        integer("graphics", "Interface", "hand_size", 100, 25, 400, "Hand size (%)", null);
        integer("graphics", "Interface", "line_box_size", 150, 25, 400, "Select box line size (%)", null);
        integer("graphics", "Interface", "gui_blink_rate", 1, 0, 10, "GUI blink rate", "Default 1.");
        integer("graphics", "Interface", "neutral_flash_rate", 1, 0, 10, "Neutral flash rate", "Default 1.");
        bool("graphics", "Interface", "parchment_map_fade", true, "Enable map fade animation", null);

        // Gameplay
        choice("gameplay", "Game", "language", "ENG", "Game language", null,
                "ENG|English", "CHI|Chinese (Simplified)", "CHT|Chinese (Traditional)", "CZE|Czech", "DUT|Dutch",
                "FRE|French", "GER|German", "ITA|Italian", "JPN|Japanese", "KOR|Korean", "LAT|Latin", "POL|Polish",
                "POR|Portuguese", "RUS|Russian", "SPA|Spanish", "SWE|Swedish", "UKR|Ukrainian");
        bool("gameplay", "Game", "play_intro", true, "Play intro", "The intro movie on start-up.");
        bool("gameplay", "Game", "play_splash", true, "Play splash screens", "Legal and KeeperFX splash screens.");
        bool("gameplay", "Game", "pause_on_minimize", true, "Pause game when minimized",
                "Freeze the game while another app is in front.");
        bool("gameplay", "Game", "cheats", false, "Enable Cheats",
                "Engine -alex option. Cheat menu and console commands need a keyboard for now.");
        bool("gameplay", "Game", "censorship", false, "Enable Censorship", null);
        bool("gameplay", "Endless Keeper", "official_set_pieces", false, "Download and use the creator's set pieces",
                "Maps the creator places in endless worlds. Off by default; when on, they come with each update. Download fetches them now.");
        bool("gameplay", "Game", "auto_flee", false, "Automatically enable flee", null);
        bool("gameplay", "Game", "auto_imprison", false, "Automatically enable imprison", null);
        integer("gameplay", "Game", "max_zoom", 60, 0, 120, "Max. zoom distance", "Default 60.");
        integer("gameplay", "Game", "turns_per_second", 20, 1, 200, "Gameturns per second", "Default 20.");
        bool("gameplay", "Game", "delta_time", true, "Enable delta time", "Smooth motion between game turns.");
        choice("gameplay", "Game", "screenshot", "PNG", "Screenshot type", null, "PNG|PNG", "BMP|BMP");
        bool("gameplay", "Game", "exit_on_lua_error", false, "Exit on LUA error", null);
        text("gameplay", "Game", "launch_options", "", "Game launch options", "Extra engine command-line options.");
        bool("gameplay", "Replays", "automatic_replays", true, "Automatically save replays", null);
        integer("gameplay", "Replays", "max_replays_campaign", 5, 0, 100, "Campaign max. replays", null);
        integer("gameplay", "Replays", "max_replays_freeplay", 5, 0, 100, "Freeplay max. replays", null);
        integer("gameplay", "Replays", "max_replays_multiplayer", 10, 0, 100, "Multiplayer max. replays", null);
        integer("gameplay", "Replays", "replay_max_size", 32768, 0, 1048576, "Replay max. filesize (KiB)", "0 = unlimited.");
        bool("gameplay", "Sound", "sound", true, "Enable sound", null);
        bool("gameplay", "Sound", "atmospheric_sounds", true, "Enable atmospheric sounds", null);
        choice("gameplay", "Sound", "atmos_volume", "MEDIUM", "Atmosphere volume", null, "LOW|Low", "MEDIUM|Medium", "HIGH|High");
        choice("gameplay", "Sound", "atmos_frequency", "MEDIUM", "Atmosphere frequency", null, "LOW|Low", "MEDIUM|Medium", "HIGH|High");
        bool("gameplay", "Sound", "pause_music_when_paused", false, "Pause music when game is paused", null);
        bool("gameplay", "Sound", "mute_when_unfocused", true, "Mute audio when game is not focused", null);

        // Advanced: Multiplayer, API and Launcher, as in the KeeperFX launcher's tabs
        bool("advanced", "Multiplayer", "matchmaking", true, "Enable matchmaking", null);
        text("advanced", "Multiplayer", "matchmaking_server", "matchmaking.keeperfx.workers.dev", "Matchmaking server", null);
        integer("advanced", "Multiplayer", "multiplayer_port", 5556, 1, 65535, "Multiplayer port", null);
        bool("advanced", "API", "api_enabled", false, "Enable API", "Local scripting API for tools.");
        integer("advanced", "API", "api_port", 5599, 1, 65535, "API port", null);
        bool("advanced", "Launcher", "check_updates", true, "Automatically check for KeeperFX updates", null);
        integer("advanced", "Launcher", "update_interval_days", 0, 0, 365, "Update check interval in days", "0 = always check.");
        bool("advanced", "Launcher", "auto_update", false, "Update automatically", "Apply a new KeeperFX stable release when the launcher opens.");
        bool("advanced", "Launcher", "backup_saves", true, "Backup savefiles during update", null);
        bool("advanced", "Launcher", "website_integration", true, "Enable website integration", "Fetch News and Workshop from keeperfx.net.");
        // Also shown, reversed, under Play → Game version as "Delete downloaded patches after install."
        bool("advanced", "Launcher", "keep_downloads", false, "Keep downloaded archives", "Otherwise they are deleted after installing.");
        choice("advanced", "Launcher", "download_server", "keeperfx.net", "Download Server", null, "keeperfx.net|keeperfx.net");
        slider("controls", "Camera", "touch_pan_sensitivity_pct", 100, 25, 300, 5, "Camera movement sensitivity (%)",
                "How fast the view follows a drag in the dungeon and on the map. Higher moves farther for the same drag.");
        bool("controls", "Camera", "touch_rotate_with_fingers", true, "Twist turns the view with your fingers",
                "Two-finger rotation: the map turns the way your fingers twist. Off turns it the other way.");
        integer("controls", "Camera", "touch_rotate_deadzone_deg", 8, 5, 45, "Rotate dead zone (degrees)",
                "Twist needed before a two-finger gesture rotates. Lower rotates sooner.");
        integer("controls", "Camera", "touch_pinch_deadzone_pct", 12, 2, 30, "Pinch dead zone (%)",
                "Change in finger spacing needed before a two-finger gesture zooms. Higher keeps twists from zooming.");
    }

    private final SharedPreferences prefs;
    /** What ConfigWriter last wrote into each game root's keeperfx.cfg: root path -> JSON of key -> value */
    private final SharedPreferences written;

    /** Highest refresh rate the built-in screen supports (0 if unknown), for "Display maximum". */
    final int displayMaxHz;

    Settings(Context context) {
        prefs = context.getSharedPreferences("settings", Context.MODE_PRIVATE);
        written = context.getSharedPreferences("cfg_written", Context.MODE_PRIVATE);
        int hz = 0;
        try {
            android.view.Display d = context.getSystemService(android.hardware.display.DisplayManager.class)
                    .getDisplay(android.view.Display.DEFAULT_DISPLAY);
            for (android.view.Display.Mode m : d.getSupportedModes())
                hz = Math.max(hz, Math.round(m.getRefreshRate()));
        } catch (RuntimeException ignored) {
        }
        displayMaxHz = hz;
    }

    String get(String key) {
        // Endless Keeper (2026-11-22): its engine is built on KeeperFX's stable release, so the game data is always
        // the stable release; KeeperFX's alpha patches (Keeper Recomped's default channel) brought data newer than
        // the engine, and the launcher then asked for a "Rebuild game" that would compile plain KeeperFX.
        if ("release_channel".equals(key))
            return "STABLE";
        Def d = BY_KEY.get(key);
        if (d == null)
            throw new IllegalArgumentException("Unknown setting " + key);
        return prefs.getString(key, d.def);
    }

    boolean bool(String key) { return "1".equals(get(key)); }

    /** A setting's type, or null when there is no such setting. */
    static Type typeOf(String key) {
        Def d = BY_KEY.get(key);
        return d == null ? null : d.type;
    }

    /** The keeperfx.cfg values ConfigWriter last wrote into a game root (empty: none recorded). */
    Map<String, String> lastWritten(String root) {
        Map<String, String> m = new LinkedHashMap<>();
        try {
            JSONObject o = new JSONObject(written.getString(root, "{}"));
            for (Iterator<String> it = o.keys(); it.hasNext(); ) {
                String k = it.next();
                m.put(k, o.getString(k));
            }
        } catch (JSONException ignored) {
        }
        return m;
    }

    void setLastWritten(String root, Map<String, String> values) {
        written.edit().putString(root, new JSONObject(values).toString()).apply();
    }

    int integer(String key) {
        try {
            return Integer.parseInt(get(key).trim());
        } catch (NumberFormatException e) {
            return Integer.parseInt(BY_KEY.get(key).def);
        }
    }

    /** @return null when accepted, else why not */
    String set(String key, String value) {
        Def d = BY_KEY.get(key);
        if (d == null)
            return "Unknown setting";
        value = value == null ? "" : value.trim();
        switch (d.type) {
            case BOOL:
                value = ("1".equals(value) || "true".equals(value)) ? "1" : "0";
                break;
            case INT:
            case SLIDER:
                try {
                    int v = Integer.parseInt(value);
                    if (v < d.min || v > d.max)
                        return d.label + ": " + d.min + "-" + d.max;
                    value = Integer.toString(v);
                } catch (NumberFormatException e) {
                    return d.label + ": a whole number";
                }
                break;
            case CHOICE:
                boolean known = false;
                for (String o : d.options)
                    known |= o.substring(0, o.indexOf('|')).equals(value);
                if (!known)
                    return d.label + ": unknown option";
                break;
            case TEXT:
                if (value.indexOf('\n') >= 0 || value.indexOf('\r') >= 0)
                    return d.label + ": one line";
                break;
        }
        prefs.edit().putString(key, value).apply();
        return null;
    }

    void resetAll() {
        prefs.edit().clear().apply();
        written.edit().clear().apply(); // (the next write puts every default in)
    }

    /** Definitions and current values for the WebView. */
    JSONObject schema() throws JSONException {
        JSONArray defs = new JSONArray();
        for (Def d : DEFS) {
            JSONObject o = new JSONObject();
            o.put("tab", d.tab).put("section", d.section).put("key", d.key).put("type", d.type.name().toLowerCase())
                    .put("label", d.label).put("value", get(d.key)).put("default", d.def);
            if (d.help != null)
                o.put("help", d.help);
            if (d.type == Type.INT || d.type == Type.SLIDER)
                o.put("min", d.min).put("max", d.max);
            if (d.type == Type.SLIDER)
                o.put("step", d.step);
            if (d.options != null) {
                JSONArray opts = new JSONArray();
                for (String opt : d.options) {
                    int bar = opt.indexOf('|');
                    opts.put(new JSONArray().put(opt.substring(0, bar)).put(opt.substring(bar + 1)));
                }
                o.put("options", opts);
            }
            defs.put(o);
        }
        return new JSONObject().put("settings", defs);
    }
}
