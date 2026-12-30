/** @file world_imp_heal.c
 *  Endless worlds: Imps heal at their keeper's Dungeon Heart (the user, 2026-12-11: "when Imps have their health drop
 *  to half or lower, they drop their task and head to the Heart. There, the Imp will play its idle/smoking animation
 *  and start healing. It resumes its tasks at full health. This does not apply when Imps are in combat ... But after
 *  combat or fleeing, it should head for the Heart to heal up if its HP is at half or lower. Players should also be
 *  able to make them heal up by dropping them at the Heart.").
 *
 *  KeeperFX's own "toking" (CrSt_CreatureGoingToSafetyForToking, then CrSt_ImpToking: smoking and relaxing, each smoke
 *  giving back the kind's TokingRecovery) is what they do there; this file only says when, and where: imp.cfg's
 *  HealRequirement 20 of 256 sent an Imp only at about 8% health, to a flee place, and it went back to work at its
 *  HealThreshold (78%). In endless worlds: at half health, to its Heart, until whole. Elsewhere KeeperFX's rules stay.
 */
#include "pre_inc.h"
#include "world_imp_heal.h"
#include "world_undead.h"
#include "globals.h"

#include "creature_control.h"
#include "creature_states.h"
#include "creature_states_lair.h"
#include "thing_creature.h"
#include "thing_list.h"
#include "thing_navigate.h"
#include "thing_data.h"
#include "power_hand.h"
#include "player_data.h"
#include "world_stream.h"
#include "game_legacy.h"
#include "map_data.h"
#include "bflib_planar.h"
#include "thing_stats.h"
#include "post_inc.h"

/* dropped this close to its Heart (subtiles, the Heart's middle to the Imp), a hurt Imp heals */
#define WIH_DROP_REACH 12

TbBool world_imp_heal_applies(const struct Thing *thing)
{
    if (!world_uses_endless_rules() || !thing_is_creature_digger(thing))
        return false;
    if (is_hero_thing(thing) || is_neutral_thing(thing) || !player_is_keeper(thing->owner))
        return false;
    return thing_exists(find_players_dungeon_heart(thing->owner));
}

static TbBool wih_busy_fighting(const struct Thing *thing)
{
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    if (cctrl->combat_flags != 0)
        return true;
    const CrtrStateId st = get_creature_state_besides_interruptions(thing);
    return (st == CrSt_CreatureInCombat) || (st == CrSt_CreatureCombatFlee) || creature_is_fleeing_combat(thing);
}

TbBool world_imp_heal_due(const struct Thing *thing)
{
    if (!world_imp_heal_applies(thing))
        return false;
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    if ((cctrl->max_health <= 0) || ((int64_t)thing->health * 2 > (int64_t)cctrl->max_health))
        return false; /* (above half) */
    if (creature_is_doing_toking(thing) || wih_busy_fighting(thing) || thing_is_picked_up(thing)
        || creature_is_being_dropped(thing) || creature_is_kept_in_custody(thing) || creature_is_called_to_arms(thing)
        || creature_affected_by_slap(thing) || ((thing->alloc_flags & TAlF_IsControlled) != 0))
        return false;
    if (!can_change_from_state_to(thing, thing->active_state, CrSt_CreatureGoingToSafetyForToking))
        return false;
    return true;
}

TbBool world_imp_heal_needs(struct Thing *thing)
{
    if (!world_imp_heal_due(thing)) return false;
    if (undead_player_creature(thing)) return creature_seek_bloody_pool(thing, false);
    if (!external_set_thing_state(thing, CrSt_CreatureGoingToSafetyForToking))
        return false;
    thing->continue_state = CrSt_ImpDoingNothing;
    return true;
}

TbBool world_imp_heal_go_to_heart(struct Thing *thing)
{
    if (!world_imp_heal_applies(thing) || undead_player_creature(thing))
        return false;
    const struct Thing *heartng = find_players_dungeon_heart(thing->owner);
    if (!thing_exists(heartng))
        return false;
    if (get_chessboard_distance(&thing->mappos, &heartng->mappos) <= subtile_coord(4, 0))
    {
        internal_set_thing_state(thing, CrSt_ImpToking); /* (there already) */
        return true;
    }
    if (!setup_person_move_close_to_position(thing, heartng->mappos.x.stl.num, heartng->mappos.y.stl.num, NavRtF_Default))
        return false; /* (no way there: KeeperFX's flee place) */
    thing->continue_state = CrSt_ImpToking;
    return true;
}

TbBool world_imp_heal_on_drop(struct Thing *thing)
{
    if (!world_imp_heal_applies(thing))
        return false;
    const struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    if (thing->health >= cctrl->max_health)
        return false;
    if (undead_player_creature(thing)) return creature_seek_bloody_pool(thing, true);
    const struct Thing *heartng = find_players_dungeon_heart(thing->owner);
    if (!thing_exists(heartng) || (get_chessboard_distance(&thing->mappos, &heartng->mappos) > subtile_coord(WIH_DROP_REACH, 0)))
        return false;
    if (!external_set_thing_state(thing, CrSt_CreatureGoingToSafetyForToking))
        return false;
    thing->continue_state = CrSt_ImpDoingNothing;
    return true;
}
