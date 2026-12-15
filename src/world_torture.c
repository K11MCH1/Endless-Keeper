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
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif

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
