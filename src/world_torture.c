/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_torture.c
 *     Endless worlds: torture converts by the torturer's level (2026-12-15).
 * @par Comment:
 *     The user: "I want the conversion of enemies to be based on the Player's Level. If the enemy creature/hero is the
 *     same level or lower of the Player's Level, then it has a 100% chance to convert. For each level above the Player's
 *     level, incur a -10% for conversion. Failure of conversion releases the prisoner from torture. They won't go
 *     straight for the heart this time, instead they will wander around and destroy rooms they can find, attack
 *     creatures on sight. If its a creature of an enemy keeper there's a chance the Keeper can take it back to its
 *     dungeon (without new logic, just the usual ai behavior moving creatures around)."
 *     The stock timing stays (when a victim breaks, and the chance it dies of it: creature_states_tortr.c); only what
 *     happens to a broken victim that lives is this. The freed victim's rampage is the game's own: a keeper's creature
 *     heads for the nearest room it can wreck (CrSt_CreatureAttackRooms, the room after it while there is one next to
 *     it), then goes on as its keeper's creature does; a hero's objective becomes Attack Rooms of the torturer (the
 *     heroes' own room wrecking, room after room). Both fight what they meet, as they always do.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_torture.h"

#include "bflib_basics.h"
#include "creature_control.h"
#include "creature_states.h"
#include "creature_states_hero.h"
#include "game_legacy.h"
#include "game_merge.h"
#include "player_instances.h"
#include "room_data.h"
#include "room_jobs.h"
#include "room_list.h"
#include "room_util.h"
#include "thing_creature.h"
#include "thing_data.h"
#include "thing_navigate.h"
#include "thing_stats.h"
#include "world_progress.h"
#include "config_terrain.h"
#include "dungeon_data.h"
#include "world_game_rules.h"
#include "world_misdeeds.h"
#include "world_stream.h"
#include <stdio.h>
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Look only at occupied torture rooms. The flag belongs to the captive, so normal job
 * cleanup cancels the reservation and a save needs no new table of thing indices. */
TbBool world_torture_pending(PlayerNumber p)
{
    const struct Dungeon *d = get_players_num_dungeon(p);
    if (dungeon_invalid(d))
        return false;
    for (RoomKind kind = 1; kind < game.conf.slab_conf.room_types_count; kind++)
    {
        if (!d->room_list_start[kind] || !room_role_matches(kind, RoRoF_Torture))
            continue;
        int rooms = 0;
        for (RoomIndex ri = d->room_list_start[kind]; ri && rooms++ < ROOMS_COUNT;)
        {
            const struct Room *room = room_get(ri);
            if (!room_exists(room) || room->owner != p)
                break;
            ri = room->next_of_owner;
            int workers = 0;
            for (ThingIndex i = room->creatures_list; i && workers++ < CREATURES_COUNT;)
            {
                const struct Thing *t = thing_get(i);
                const struct CreatureControl *cc = creature_control_get_from_thing(t);
                if (creature_control_invalid(cc))
                    break;
                if (cc->creature_control_flags & CCFlg_AwaitingConversion)
                    return true;
                i = cc->next_in_room;
            }
        }
    }
    return false;
}

static int army_limit(const struct Dungeon *d)
{
    /* Older saves can carry an attraction limit above the world's maximum. */
    return min(d->max_creatures_attracted, world_rules_creature_cap());
}

TbBool world_army_has_space(PlayerNumber p)
{
    const struct Dungeon *d = get_players_num_dungeon(p);
    return !dungeon_invalid(d) && d->num_active_creatrs < army_limit(d);
}

TbBool world_can_recruit(PlayerNumber p)
{
    if (!world_mode_active())
        return true;
    const struct Dungeon *d = get_players_num_dungeon(p);
    if (dungeon_invalid(d))
        return false;
    const int free_slots = army_limit(d) - (int)d->num_active_creatrs;
    return free_slots > 1 || (free_slots == 1 && !world_torture_pending(p));
}

void world_torture_wait(struct Thing *victim, PlayerNumber p)
{
    struct CreatureControl *cc = creature_control_get_from_thing(victim);
    cc->creature_control_flags |= CCFlg_AwaitingConversion;
    if (!world_player_is_human(p))
        return;
    const struct Dungeon *d = get_players_num_dungeon(p);
    const int cap = army_limit(d);
    char msg[192];
    const char *action = (cap < world_rules_creature_cap() && world_rules_creatures_per_portal() > 0) ?
        "Claim another Portal or dismiss a creature." : "Dismiss a creature to make room.";
    snprintf(msg, sizeof(msg), "Dungeon full (%d/%d). Level %d %s awaits a place in your army. %s",
        (int)d->num_active_creatrs, cap, (int)cc->exp_level + 1, world_misdeeds_kind_name(victim->model), action);
    world_misdeeds_tell(p, msg);
}

int world_torture_convert_chance(const struct Thing *creatng, PlayerNumber torturer)
{
    const struct CreatureControl *cctrl = creature_control_get_from_thing(creatng);
    const int level = creature_control_invalid(cctrl) ? 1 : (int)cctrl->exp_level + 1;
    const int keeper = world_player_level(torturer);
    return max(0, min(100, 100 - 10 * max(0, level - keeper)));
}

TbBool world_torture_converts(struct Thing *creatng, PlayerNumber torturer)
{
    const int chance = world_torture_convert_chance(creatng, torturer);
    const TbBool yes = (THING_RANDOM(creatng, 100) < chance);
    if (yes)
        SYNCLOG("World: torture's victim %s index %d converts to player %d (chance %d%%)", thing_model_name(creatng),
            (int)creatng->index, (int)torturer, chance);
    return yes;
}

TbBool world_torture_release(struct Thing *creatng, PlayerNumber torturer)
{
    struct CreatureControl *cctrl = creature_control_get_from_thing(creatng);
    if (creature_control_invalid(cctrl))
        return false;
    /* out of the Torture Chamber as when it can no longer be tortured there (torturing()) */
    remove_creature_from_work_room(creatng);
    set_start_state(creatng);
    const TbBool hero = is_hero_thing(creatng);
    if (hero)
    {
        cctrl->party.objective = CHeroTsk_AttackRooms;
        cctrl->party.target_plyr_idx = torturer;
    }
    TbBool wrecking = false;
    struct Room *room = find_nearest_room_to_vandalise(creatng, torturer, NavRtF_Default);
    struct Coord3d pos;
    if (!room_is_invalid(room) && find_random_valid_position_for_thing_in_room(creatng, room, &pos))
        wrecking = attempt_to_destroy_enemy_room(creatng, pos.x.stl.num, pos.y.stl.num);
    SYNCLOG("World: torture's victim %s index %d (level %d, player %d) did not convert to player %d (level %d): freed, %s",
        thing_model_name(creatng), (int)creatng->index, (int)cctrl->exp_level + 1, (int)creatng->owner, (int)torturer,
        world_player_level(torturer), wrecking ? "it goes for a room to wreck" : "no room it can reach to wreck");
    return wrecking;
}

#ifdef __cplusplus
}
#endif
