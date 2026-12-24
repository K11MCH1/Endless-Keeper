// Standalone test. Compile with C++17 and run with no KFX_* overrides.
#include "experiments.h"
#include <algorithm>
#include <cassert>
#include <map>
#include <set>

struct Settings {
    std::map<std::string, bool> data;
    bool flag(const char *key, bool fallback) const {
        const auto it = data.find(key);
        return it == data.end() ? fallback : it->second;
    }
    void set(const char *key, std::string value) { data[key] = value == "TRUE"; }
};

int main()
{
    using namespace experiments;
    Settings cfg;
    cfg.set("KFX_BUILTIN_SERVER_ENV", "TRUE");
    cfg.set("KFX_UNLISTED", "TRUE");
    assert(environment(cfg).empty());
    std::set<std::string> keys;
    for (const auto &option : options) {
        assert(keys.insert(option.key).second);
        experiments::select(cfg, option, true);
        const auto env = environment(cfg);
        const auto entry = std::string(option.key) + "=" + option.value;
        assert(std::count(env.begin(), env.end(), entry) == 1);
        assert(std::count(env.begin(), env.end(), "KFX_BUILTIN_SERVER_ENV=" + entry) == option.server);
        experiments::select(cfg, option, false);
        assert(environment(cfg).empty());
    }
    auto choose = [&](std::string key) {
        for (const auto &option : options)
            if (key == option.key) {
                experiments::select(cfg, option, true);
                return;
            }
        assert(false);
    };
    choose("KFX_VK_DIRTY_TERRAIN");
    choose("KFX_VK_GPU_DEPTH");
    assert(environment(cfg).size() == 2);
    choose("KFX_VK_RESIDENT");
    assert(environment(cfg) == std::vector<std::string>{"KFX_VK_RESIDENT=1"});
    choose("KFX_VK_GPU_DEPTH");
    assert(!cfg.flag("KFX_VK_RESIDENT", false));
#ifdef _WIN32
    choose("KFX_ISO_SPAN");
    choose("KFX_ISO_RETAIN");
    assert(!cfg.flag("KFX_ISO_SPAN", false));
#else
    assert(!keys.count("KFX_ISO_SPAN") && !keys.count("KFX_SAVE_WATCH"));
#endif
    choose("KFX_PARALLEL_LOAD");
    choose("KFX_WORLD_GENWORKERS");
    choose("KFX_SPRITE_FAST");
    auto env = environment(cfg);
    assert(std::count(env.begin(), env.end(), "KFX_SPRITE_FAST=7") == 1);
    assert(std::count(env.begin(), env.end(), "KFX_BUILTIN_SERVER_ENV=KFX_PARALLEL_LOAD=1;KFX_WORLD_GENWORKERS=3") == 1);
}
