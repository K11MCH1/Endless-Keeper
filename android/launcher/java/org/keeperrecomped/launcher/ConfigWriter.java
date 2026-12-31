package org.keeperrecomped.launcher;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;

/**
 * Writes keeperfx.cfg in a game root from the launcher settings. The existing
 * file (or KeeperFX's own _keeperfx.cfg template) is kept line for line: only
 * the keys below are replaced, so comments and keys we do not manage survive.
 *
 * <p>The game's own Options (graphics, Window Style, UI scale, ...) store into the same file. A key the launcher's
 * control has not changed since its last write keeps the file's value, and such a value is taken back into the
 * launcher's settings (Endless Keeper, audit 2026-12-16 GFX-3: every Play wrote the launcher's values over them).
 */
final class ConfigWriter {
    private ConfigWriter() {}

    /** Keys the launcher always writes: what Android needs, whatever the game's Options say. */
    private static final Set<String> FORCED = new HashSet<>(Arrays.asList("INSTALL_PATH", "FRONTEND_RES", "INGAME_RES",
            "DISPLAY_NUMBER", "MUSIC_FROM_DISK", "CAPTURE_CURSOR", "RELATIVE_MOUSE_MODE", "CURSOR_EDGE_CAMERA_PANNING",
            "POINTER_SENSITIVITY"));

    /** keeperfx.cfg keys whose launcher setting has another name (the others: the key in lower case). */
    private static final Map<String, String> SETTING_FOR = new HashMap<>();
    static {
        SETTING_FOR.put("MAX_ZOOM_DISTANCE", "max_zoom");
        SETTING_FOR.put("FREEZE_GAME_ON_FOCUS_LOST", "pause_on_minimize");
        SETTING_FOR.put("PAUSE_MUSIC_WHEN_GAME_PAUSED", "pause_music_when_paused");
        SETTING_FOR.put("MUTE_AUDIO_ON_FOCUS_LOST", "mute_when_unfocused");
        SETTING_FOR.put("FLEE_BUTTON_DEFAULT", "auto_flee");
        SETTING_FOR.put("IMPRISON_BUTTON_DEFAULT", "auto_imprison");
        // made from several settings: never read back (the file's value still stays while they are unchanged)
        SETTING_FOR.put("STARTUP", null);
        SETTING_FOR.put("MAX_REPLAYS", null);
        SETTING_FOR.put("FRAMES_PER_SECOND", null);
        SETTING_FOR.put("MATCHMAKING_SERVER", null);
    }

    static Map<String, String> values(Settings s) {
        Map<String, String> v = new LinkedHashMap<>();
        v.put("INSTALL_PATH", "./");
        v.put("LANGUAGE", s.get("language"));
        // The Android window is always the whole screen; the engine scales to it.
        v.put("FRONTEND_RES", "DESKTOP DESKTOP DESKTOP");
        v.put("INGAME_RES", "DESKTOP");
        v.put("DISPLAY_NUMBER", "1");
        v.put("VSYNC", onOff(s.bool("vsync")));
        // Vulkan: the engine draws the game on the graphics chip (it falls back to its software drawing where
        // Vulkan cannot run). OpenGL ES: the software drawing, shown through OpenGL ES (intent extra "renderer").
        v.put("RENDERER", "gles".equals(s.get("renderer")) ? "SOFTWARE" : "VULKAN");
        v.put("VIEWPORT_MODE", s.get("viewport_mode"));
        v.put("RESIZE_MOVIES", s.get("resize_movies"));
        v.put("FREEZE_GAME_ON_FOCUS_LOST", onOff(s.bool("pause_on_minimize")));
        v.put("PAUSE_MUSIC_WHEN_GAME_PAUSED", onOff(s.bool("pause_music_when_paused")));
        v.put("MUTE_AUDIO_ON_FOCUS_LOST", onOff(s.bool("mute_when_unfocused")));
        v.put("ATMOSPHERIC_SOUNDS", onOff(s.bool("atmospheric_sounds")));
        v.put("ATMOS_VOLUME", s.get("atmos_volume"));
        v.put("ATMOS_FREQUENCY", s.get("atmos_frequency"));
        v.put("MUSIC_FROM_DISK", "ON");
        // Touch: absolute pointer, no capture, no edge panning under a resting finger.
        v.put("CAPTURE_CURSOR", "OFF");
        v.put("RELATIVE_MOUSE_MODE", "OFF");
        v.put("CURSOR_EDGE_CAMERA_PANNING", "OFF");
        v.put("POINTER_SENSITIVITY", "0");
        v.put("SCREENSHOT", s.get("screenshot"));
        v.put("DELTA_TIME", onOff(s.bool("delta_time")));
        v.put("TURNS_PER_SECOND", Integer.toString(s.integer("turns_per_second")));
        int fps = s.integer("fps_cap");
        // Not AUTO: the engine would lock to whatever refresh the display reports at
        // start-up (often 60 Hz on Android), and the OS then keeps the panel at 60.
        int cap = fps > 0 ? fps : s.displayMaxHz;
        v.put("FRAMES_PER_SECOND", cap > 0 ? Integer.toString(cap) : "0");
        v.put("MAX_ZOOM_DISTANCE", Integer.toString(s.integer("max_zoom")));
        v.put("PARCHMENT_MAP_FADE", onOff(s.bool("parchment_map_fade")));
        v.put("CENSORSHIP", onOff(s.bool("censorship")));
        v.put("OFFICIAL_SET_PIECES", onOff(s.bool("official_set_pieces")));
        v.put("FLEE_BUTTON_DEFAULT", onOff(s.bool("auto_flee")));
        v.put("IMPRISON_BUTTON_DEFAULT", onOff(s.bool("auto_imprison")));
        StringBuilder startup = new StringBuilder();
        if (s.bool("play_splash"))
            startup.append("LEGAL FX");
        if (s.bool("play_intro"))
            startup.append(startup.length() > 0 ? " " : "").append("INTRO");
        v.put("STARTUP", startup.toString());
        v.put("CREATURE_STATUS_SIZE", Integer.toString(s.integer("creature_status_size")));
        v.put("HEAT_SHIMMER", s.get("heat_shimmer"));
        v.put("DYNAMIC_LIGHTING", s.get("dynamic_lighting"));
        v.put("DEPTH_SHADOWS", s.get("depth_shadows"));
        v.put("WALL_RIMS", s.get("wall_rims"));
        v.put("ROUGH_EDGES", s.get("rough_edges"));
        v.put("HIDE_TILE_GRID", s.get("hide_tile_grid"));
        v.put("DARK_WALL_SIDES", s.get("dark_wall_sides"));
        v.put("LAVA_SHADER", s.get("lava_shader"));
        v.put("WATER_SHADER", s.get("water_shader"));
        v.put("ICE_SHADER", s.get("ice_shader"));
        v.put("ICE_EDGES", s.get("ice_edges"));
        v.put("VOLUMETRIC_FOG", s.get("volumetric_fog"));
        v.put("CREATURE_MODELS", s.get("creature_models"));
        v.put("SPRITE_UPSCALING", "UPSCALED".equals(s.get("sprite_upscaling")) ? "UPSCALED" : "ORIGINAL");
        v.put("WINDOW_STYLE", "CLASSIC".equals(s.get("window_style")) ? "CLASSIC" : "MODERN");
        v.put("UI_SCALE", Integer.toString(s.integer("ui_scale")));
        v.put("HAND_SIZE", Integer.toString(s.integer("hand_size")));
        v.put("LINE_BOX_SIZE", Integer.toString(s.integer("line_box_size")));
        v.put("GUI_BLINK_RATE", Integer.toString(s.integer("gui_blink_rate")));
        v.put("NEUTRAL_FLASH_RATE", Integer.toString(s.integer("neutral_flash_rate")));
        v.put("AUTOMATIC_REPLAYS", onOff(s.bool("automatic_replays")));
        v.put("MAX_REPLAYS", s.integer("max_replays_campaign") + " " + s.integer("max_replays_freeplay") + " "
                + s.integer("max_replays_multiplayer"));
        v.put("REPLAY_MAX_SIZE", Integer.toString(s.integer("replay_max_size")));
        v.put("API_ENABLED", s.bool("api_enabled") ? "TRUE" : "FALSE");
        v.put("API_PORT", Integer.toString(s.integer("api_port")));
        String server = s.get("matchmaking_server");
        v.put("MATCHMAKING_SERVER", s.bool("matchmaking") && !server.isEmpty() ? server : "OFF");
        v.put("MULTIPLAYER_PORT", Integer.toString(s.integer("multiplayer_port")));
        v.put("EXIT_ON_LUA_ERROR", s.bool("exit_on_lua_error") ? "TRUE" : "FALSE");
        return v;
    }

    /** keeperfx.cfg's keys and values (the first of a key; comments left out). */
    private static Map<String, String> fileValues(File cfg) {
        Map<String, String> v = new LinkedHashMap<>();
        if (!cfg.isFile())
            return v;
        try {
            for (String line : Files.readAllLines(cfg.toPath(), StandardCharsets.UTF_8)) {
                String trimmed = line.trim();
                int eq = trimmed.indexOf('=');
                if (trimmed.startsWith(";") || eq <= 0)
                    continue;
                String key = trimmed.substring(0, eq).trim().toUpperCase(Locale.ROOT);
                if (!v.containsKey(key))
                    v.put(key, trimmed.substring(eq + 1).trim());
            }
        } catch (IOException ignored) {
        }
        return v;
    }

    /**
     * Takes into the launcher's settings what the game's Options changed in a root's keeperfx.cfg since the launcher
     * last wrote it, where the launcher's own control is unchanged since (a change made in the launcher wins).
     */
    static void readBack(File gameRoot, Settings s) {
        Map<String, String> last = s.lastWritten(gameRoot.getPath());
        if (last.isEmpty())
            return; // never written by this launcher (or by one before it kept a record): nothing to compare
        Map<String, String> now = values(s);
        for (Map.Entry<String, String> e : fileValues(new File(gameRoot, "keeperfx.cfg")).entrySet()) {
            String key = e.getKey();
            String was = last.get(key);
            if (was == null || was.equals(e.getValue()) || FORCED.contains(key) || !was.equals(now.get(key)))
                continue;
            takeBack(s, key, e.getValue());
            // Acknowledge an in-game language change once. Otherwise selecting the original
            // language again looks unchanged and the next schema refresh undoes the choice.
            if ("LANGUAGE".equals(key) && e.getValue().equals(s.get("language"))) {
                last.put(key, e.getValue());
                s.setLastWritten(gameRoot.getPath(), last);
            }
        }
    }

    private static void takeBack(Settings s, String key, String value) {
        if ("RENDERER".equals(key)) {
            // Vulkan, or the software drawing shown through OpenGL ES (the game's OPENGL is the software one here)
            s.set("renderer", "VULKAN".equalsIgnoreCase(value) ? "vulkan" : "gles");
            return;
        }
        String setting = SETTING_FOR.containsKey(key) ? SETTING_FOR.get(key) : key.toLowerCase(Locale.ROOT);
        Settings.Type type = (setting != null) ? Settings.typeOf(setting) : null;
        if (type == null || type == Settings.Type.TEXT)
            return;
        if (type == Settings.Type.BOOL) {
            String v = value.toUpperCase(Locale.ROOT);
            if (v.equals("ON") || v.equals("TRUE") || v.equals("1"))
                s.set(setting, "1");
            else if (v.equals("OFF") || v.equals("FALSE") || v.equals("0"))
                s.set(setting, "0");
            return;
        }
        s.set(setting, value); // (checked there: a value the launcher doesn't offer is left out)
    }

    static void write(File gameRoot, Settings settings) throws IOException {
        File target = new File(gameRoot, "keeperfx.cfg");
        File template = new File(gameRoot, "_keeperfx.cfg");
        readBack(gameRoot, settings);
        List<String> lines = new ArrayList<>();
        if (target.isFile())
            lines.addAll(Files.readAllLines(target.toPath(), StandardCharsets.UTF_8));
        else if (template.isFile())
            lines.addAll(Files.readAllLines(template.toPath(), StandardCharsets.UTF_8));
        Map<String, String> values = values(settings);
        Map<String, String> last = settings.lastWritten(gameRoot.getPath());
        Map<String, Boolean> written = new LinkedHashMap<>();
        for (int i = 0; i < lines.size(); i++) {
            String line = lines.get(i);
            String trimmed = line.trim();
            int eq = trimmed.indexOf('=');
            if (trimmed.startsWith(";") || eq <= 0)
                continue;
            String key = trimmed.substring(0, eq).trim().toUpperCase(Locale.ROOT);
            if (values.containsKey(key)) {
                // unchanged in the launcher since its last write: the file's value stays (the game's Options)
                if (!FORCED.contains(key) && values.get(key).equals(last.get(key))) {
                    written.put(key, true);
                    continue;
                }
                lines.set(i, key + "=" + values.get(key));
                written.put(key, true);
            }
        }
        boolean header = false;
        for (Map.Entry<String, String> e : values.entrySet()) {
            if (written.containsKey(e.getKey()))
                continue;
            if (!header) {
                lines.add("");
                lines.add("; Written by the Keeper Recomped launcher");
                header = true;
            }
            lines.add(e.getKey() + "=" + e.getValue());
        }
        File tmp = new File(gameRoot, "keeperfx.cfg.tmp");
        Files.write(tmp.toPath(), (String.join("\r\n", lines) + "\r\n").getBytes(StandardCharsets.UTF_8));
        if (!tmp.renameTo(target))
            throw new IOException("Cannot replace " + target);
        settings.setLastWritten(gameRoot.getPath(), values);
    }

    private static String onOff(boolean b) { return b ? "ON" : "OFF"; }
}
