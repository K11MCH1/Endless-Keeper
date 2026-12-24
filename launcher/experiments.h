#pragma once

#include <cstdlib>
#include <string>
#include <vector>

// Player opt-ins only. Both the UI and the child environment use this list.
// Never pass arbitrary launcher config text to the game or its built-in server.
namespace experiments {
enum Group { Sprites, Terrain, Vulkan, Saves, Loading };
// Options sharing a bit are mutually exclusive.
enum { Fog = 1, Upload = 2, Depth = 4 };
enum { Cores = 1, Relief = 2, Direct = 4 };
struct Option {
    Group group;
    const char *key, *label, *help;
    const char *value = "1";
    bool server = false;
    unsigned conflicts = 0, requires_settings = 0;
};

inline constexpr Option options[] = {
    {Sprites, "KFX_SPRITE_GROW", "Keep sprites in video memory", "Copy existing sprites when the texture cache grows. This can briefly use more video memory."},
    {Sprites, "KFX_SPRITE_WARM", "Preload creature relief", "Start reading depth maps before creatures appear. Requires drawing cores and creature relief.", "1", false, 0, Cores | Relief},
    {Sprites, "KFX_SPRITE_ASYNC", "Prepare sprites in the background", "Decode new frames on a worker. Requires drawing cores.", "1", false, 0, Cores},
    {Sprites, "KFX_SPRITE_FAST", "Speed up sprite lookups", "Cache recent frames and skip texture pages that cannot fit the next sprite.", "7"},
    {Sprites, "KFX_SPRITE_ARCHIVE", "Unpack sprites in one buffer", "Use an indexed buffer for relief and high-resolution sprite data."},
    {Sprites, "KFX_FRAME_DIR", "Cache decoded sprites on disk", "Store reusable frames in sprite-cache in the game folder. Delete that folder with the game closed to reclaim space.", "sprite-cache"},
    {Terrain, "KFX_ISO_EXPAND", "Reuse terrain vertices", "Reuse unchanged triangles in large dungeon views. Requires direct single player and drawing cores.", "1", false, 0, Cores | Direct},
#ifdef _WIN32
    {Terrain, "KFX_ISO_SPAN", "Simplify distant fog", "For direct single player with the standard isometric camera and ambient occlusion off. Replaces cached fog.", "1", false, Fog, Direct},
#endif
    {Terrain, "KFX_ISO_RETAIN", "Cache fog geometry", "Use extra memory for hidden terrain in direct single player. Only one fog method can be active.", "1", false, Fog, Direct},
    {Terrain, "KFX_VIEW_FAST", "Cache terrain lookups", "Skip repeated forest and projectile checks in the isometric view."},
    {Vulkan, "KFX_VK_RESIDENT", "Keep terrain on the GPU", "Reuse large terrain buffers. Uses up to 48 MiB more video memory per frame slot. Incompatible with GPU depth draws.", "1", false, Upload | Depth},
    {Vulkan, "KFX_VK_DIRTY_TERRAIN", "Upload changed terrain only", "Update changed pages where supported. Replaces keeping terrain on the GPU.", "1", false, Upload},
    {Vulkan, "KFX_VK_DEPTH_BATCH", "Group depth draws", "Combine adjacent terrain draws when rendering depth."},
    {Vulkan, "KFX_VK_GPU_DEPTH", "Use GPU depth draws", "Requires compute and indirect draw support. Can be slower. Turns off keeping terrain on the GPU.", "1", false, Depth},
    {Vulkan, "KFX_VK_PRESENT_NOW", "Present frames immediately", "With VSync off, prefer immediate display when available. May cause screen tearing."},
    {Saves, "KFX_SAVE_EARLY_ZERO", "Find empty blocks early", "Check for empty blocks before compressing a full game record with Zstd.", "1", true},
    {Saves, "KFX_SAVE_ZERO_RUNS", "Group empty save records", "Combine consecutive empty records when writing to a fresh save buffer.", "1", true},
    {Saves, "KFX_SAVE_HANDOFF", "Let terrain draw before saving", "In direct single player, delay background saving by up to 25 ms after a heavy frame.", "1", false, 0, Direct},
#ifdef _WIN32
    {Saves, "KFX_SAVE_WATCH", "Track changed memory pages", "In direct single player, use the rewind tracker between saves when available.", "1", false, 0, Direct},
#endif
    {Loading, "KFX_PARALLEL_LOAD", "Load saves in parallel", "Unpack large Zstd game records while loading the rest of the save.", "1", true},
    {Loading, "KFX_CONFIG_READS", "Cache configuration files", "Reuse configuration data during loading. Uses up to 8 MiB per process.", "1", true},
    {Loading, "KFX_WORLD_GENWORKERS", "Use three terrain workers", "Generate upcoming chunks with three workers instead of one. Uses more CPU and memory.", "3", true},
    {Loading, "KFX_NET_PAGEPLAN", "Share network page lists", "Reuse the list of world pages across parallel network updates on the local host.", "1", true},
};

template<class Config>
void select(Config &cfg, const Option &option, bool enabled)
{
    if (enabled && option.conflicts)
        for (const auto &other : options)
            if ((option.conflicts & other.conflicts) && &option != &other && cfg.flag(other.key, false))
                cfg.set(other.key, "FALSE");
    cfg.set(option.key, enabled ? "TRUE" : "FALSE");
}

// Keep inherited overrides (including explicit zeroes) and use deterministic
// table order for conflicting hand-edited settings. Disabled keys stay absent.
template<class Config>
std::vector<std::string> environment(const Config &cfg)
{
    std::vector<std::string> result;
    unsigned selected = 0;
    std::string server;
    auto add = [&](const char *key, const char *value) {
        if (!std::getenv(key)) result.push_back(std::string(key) + "=" + value);
    };
    for (const auto &option : options) {
        if (!cfg.flag(option.key, false) || std::getenv(option.key)) continue;
        if (selected & option.conflicts) continue;
        selected |= option.conflicts;
        result.push_back(std::string(option.key) + "=" + option.value);
        if (option.server) {
            if (!server.empty()) server += ';';
            server += result.back();
        }
    }
    if (!server.empty()) add("KFX_BUILTIN_SERVER_ENV", server.c_str());
#ifndef _WIN32
    // Windows supplies these prerequisites through the local performance profile.
    const bool fog = cfg.flag("KFX_ISO_RETAIN", false);
    if (fog || cfg.flag("KFX_ISO_EXPAND", false)) add("KFX_TILE_TEMPLATE", "1");
    if (fog) {
        add("KFX_ISO_ROWS", "1");
        add("KFX_ISO_FOG", "1");
    }
    if (cfg.flag("KFX_SAVE_HANDOFF", false)) {
        add("KFX_SAVE_INCREMENTAL", "1");
        add("KFX_SAVE_PACK_WORKER", "1");
    }
#endif
    return result;
}
} // namespace experiments
