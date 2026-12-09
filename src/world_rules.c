/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_rules.c
 *     Endless Keeper: the world's rule set, single player's or multiplayer's (2026-12-07). See world_rules.h.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_rules.h"

#include "game_legacy.h"
#include "net_state.h"
#include "net_game.h"
#include "replay.h"
#include "builtin_server.h"
#include "post_inc.h"

/** The world's machine decides: a replay as it was recorded (PSHF_MultiGame), else a network world is shared unless it
 *  is single player's own built-in server - and that one too while it is Online (its pause menu, 2026-12-07) */
/** This machine loaded its level's configs and sprites with the mods (world_rules_level_loading); checked against its
 *  world's machine at the first keyframe */
static TbBool level_mods;
static TbBool level_mods_checked;
/** What the server this game joined said in its login reply about its level (2026-12-08): -1 nothing (a player's
 *  login, a server older than this, or no join), 0 it loaded the level without the mods, 1 with them */
static signed char joined_mods = -1;

/** This machine joined another's world: also while it loads the level, before thin mode starts (netstate_is_client
 *  needs world_mode_active, set at the level's start) */
static TbBool joined_machine(void)
{
    return network_is_active() && !network_is_host();
}

static TbBool rules_decided_here(void)
{
    if (replay.load_enable)
        return flag_is_set(replay.head.flags, PSHF_MultiGame);
    return network_is_active() && (!builtin_server_child() || builtin_server_online());
}

TbBool world_rules_shared(void)
{
    /* a joined machine takes the rule its server set; it doesn't decide it */
    if (netstate_is_client()) /* mp: net */
    {
        if (flag_is_set(game.operation_flags, GOF_RulesSet))
            return flag_is_set(game.operation_flags, GOF_SharedWorld);
        return !builtin_server_playing(); /* (before its server's state has come) */
    }
    return rules_decided_here();
}

void world_rules_turn(void)
{
    if (netstate_is_client()) /* mp: net */
        return;
    set_flag(game.operation_flags, GOF_RulesSet);
    set_flag_value(game.operation_flags, GOF_SharedWorld, rules_decided_here());
    set_flag_value(game.operation_flags, GOF_WorldMods, level_mods);
}

void world_rules_level_loading(void)
{
    level_mods = world_rule_mods();
    level_mods_checked = false;
    SYNCLOG("World rules: the level loads %s the mods (%s%s%s)", level_mods ? "with" : "without",
        joined_machine() ? "a joined game" : "the world's machine", builtin_server_running() ? ", its own built-in server" : "",
        (joined_machine() && (joined_mods >= 0)) ? ", as its server said at the login" : "");
    if (!netstate_is_client()) /* mp: net */
        set_flag_value(game.operation_flags, GOF_WorldMods, level_mods);
}

void world_rules_keyframe(void)
{
    if (level_mods_checked || !netstate_is_client()) /* mp: net */
        return;
    level_mods_checked = true;
    const TbBool world_mods = flag_is_set(game.operation_flags, GOF_WorldMods);
    if (world_mods != level_mods)
        WARNLOG("World rules: the world's machine loaded the level %s the mods, this game %s: what they add (the Zombie)"
            " isn't drawn here", world_mods ? "with" : "without", level_mods ? "with them" : "without them");
}

void world_rules_leave(void)
{
    clear_flag(game.operation_flags, GOF_RulesSet | GOF_SharedWorld | GOF_WorldMods);
    joined_mods = -1;
}

TbBool world_rules_level_mods(void)
{
    return level_mods;
}

void world_rules_joined_login(int mods)
{
    joined_mods = (mods < 0) ? -1 : (mods != 0) ? 1 : 0;
    if (mods >= 0)
        SYNCLOG("World rules: the server's level is loaded %s the mods (its login reply)", (mods != 0) ? "with" : "without");
}

void world_rules_level_start(void)
{
    clear_flag(game.operation_flags, GOF_RulesSet | GOF_SharedWorld);
    world_rules_turn();
}

TbBool world_rule_chat_box(void)            { return world_rules_shared(); }
TbBool world_rule_chat_limits(void)         { return world_rules_shared(); }
TbBool world_rule_solo_commands(void)       { return !world_rules_shared(); }
TbBool world_rule_seats(void)               { return world_rules_shared(); }
TbBool world_rule_replay_chat(void)         { return !world_rules_shared(); }
TbBool world_rule_heart_zoom_skippable(void) { return !world_rules_shared(); }
TbBool world_rule_focus_freeze(void)        { return !world_rules_shared(); }
TbBool world_rule_finish_level(void)        { return !world_rules_shared(); }
TbBool world_rule_seat_keeper_numbers(void) { return world_rules_shared(); }
TbBool world_rule_boss_team_capped(void)    { return world_rules_shared(); }
/* The mods: single player's own built-in server loads its level with them (its world always starts offline), so this
   game loads it with them as well. The other rules guess "shared" until the join is complete, and the mods went
   with them: the level loaded without them here and the wild packs' Zombie was invisible (2026-12-08). Only the
   mods' decision changed: the other rules' guess during the join is left as it was (changing it left the joined
   game in a first-person menu without its side panel at some sizes).
   A friend joining a world its owner set Online guessed "shared: no mods" the same way, and a world is always loaded
   offline, with them (2026-12-08). So a joined game follows its world's machine: what that loaded its level with,
   from the game's state once it has come (GOF_WorldMods; the mods are also read after the load: tile sets on first
   draw, sounds), before that from the server's login reply. A server that says nothing (older) leaves the old guess. */
TbBool world_rule_mods(void)
{
    if (builtin_server_running() && !builtin_server_child())
        return true;
    if (netstate_is_client() && flag_is_set(game.operation_flags, GOF_RulesSet)) /* mp: net */
        return flag_is_set(game.operation_flags, GOF_WorldMods);
    if (joined_machine() && (joined_mods >= 0))
        return (joined_mods != 0);
    return !world_rules_shared();
}
TbBool world_rule_roles(void)               { return world_rules_shared(); }
TbBool world_rule_solo_cheats(void)         { return !world_rules_shared(); }
TbBool world_rule_all_taunts(void)          { return !world_rules_shared(); }
TbBool world_rule_keeper_runs_world(void)   { return !world_rules_shared(); }
TbBool world_rule_stock_multiplayer(void)   { return world_rules_shared(); }
