/* Hellhound action permissions and automatic dungeon alerts. */
#include "pre_inc.h"
#include "world_hellhound.h"
#include "game_legacy.h"
#include "config_magic.h"
#include "config_players.h"
#include "creature_control.h"
#include "creature_states.h"
#include "map_events.h"
#include "map_data.h"
#include "map_blocks.h"
#include "net_state.h"
#include "packets.h"
#include "player_data.h"
#include "player_instances.h"
#include "player_utils.h"
#include "power_hand.h"
#include "roomspace.h"
#include "thing_creature.h"
#include "thing_data.h"
#include "thing_traps.h"
#include "thing_objects.h"
#include "world_expedition.h"
#include "world_keepsake.h"
#include "world_stream.h"
#include "world_trade.h"
#include "world_keeper_panel.h"
#include "post_inc.h"

#define MEMBERS game.hh_members

static TbBool playing(NetUserId u)
{
    return u > SERVER_ID && u < MAX_NET_USERS && MEMBERS[u].state == HH_Playing;
}

enum HhRole hh_power_role(int power, const struct Thing *t)
{
    switch (power) {
    case PwrK_None: case PwrK_PICKUPGOLD: return HH_Any;
    case PwrK_HAND: case PwrK_PICKUPCRTR: case PwrK_SLAP:
        if (t && thing_is_creature(t))
            return creature_is_for_dungeon_diggers_list(t) ? HH_Architect : HH_Overseer;
        if (power == PwrK_SLAP)
            return t && thing_is_deployed_trap(t) ? HH_Warlord : HH_Overseer;
        if (t && thing_is_object(t) && object_is_mature_food(t))
            return HH_Overseer;
        return HH_Any;
    case PwrK_MKDIGGER: case PwrK_MKTUNNELLER: return HH_Architect;
    case PwrK_DESTRWALLS: return HH_Architect;
    case PwrK_PICKUPFOOD: case PwrK_HEALCRTR: case PwrK_HOLDAUDNC:
    case PwrK_OBEY: case PwrK_SPEEDCRTR:
        return HH_Overseer;
    case PwrK_POSSESS: return HH_Champion;
    case PwrK_CALL2ARMS: return HH_Warlord;
    default: return power == world_expedition_power_kind() ? HH_Architect : HH_Warlord;
    }
}

enum HhRole hh_state_role(int state, int selection)
{
    switch (state) {
    case PSt_BuildRoom: case PSt_PlaceDoor: case PSt_PlaceTrap: case PSt_Sell: return HH_Architect;
    case PSt_MkDigger: case PSt_CreateDigger: return HH_Architect;
    case PSt_OrderCreatr: return HH_Overseer;
    case PSt_CtrlDirect: case PSt_FreeCtrlDirect: return HH_Champion;
    case PSt_CallToArms: return HH_Warlord;
    case PSt_SightOfEvil: return HH_Warlord;
    case PSt_CastPowerOnSubtile: case PST_CastPowerOnTarget: case PST_CastGenericLevelPower:
        return hh_power_role(selection, NULL);
    default: return HH_Any; /* inspecting creatures, the map and rooms stays shared */
    }
}

static uint32_t next_id(void)
{
    static uint32_t serial;
    if (++serial == 0)
        ++serial;
    return serial;
}

static TbBool fresh(uint32_t until)
{
    return (int32_t)(until - game.play_gameturn) > 0;
}

/* Hover and prediction use hh_has_role. Only an attempted action can
   generate an error. Coalesce repeated packets from a held button. */
TbBool hh_require_role(NetUserId u, enum HhRole role)
{
    if (hh_has_role(u, role))
        return true;
    if (netstate_is_server()) {
        struct HellhoundMember *me = &MEMBERS[u];
        if (me->denied_role != role || !fresh(me->denied_until)) {
            me->denied_role = role;
            me->denied_until = game.play_gameturn + 2 * turns_per_second;
        }
    }
    return false;
}

TbBool hh_allow_packet(NetUserId u, const struct Packet *pkt)
{
    if (!playing(u))
        return true;
    enum HhRole role = HH_Any;
    switch (pkt->action) {
    case PckA_SetPlyrState: role = hh_state_role(pkt->actn_par1, pkt->actn_par2); break;
    case PckA_ApplyRoomspaceDigTag: case PckA_UndoDigTag: role = HH_Architect; break;
    case PckA_WorldExpedition: role = HH_Architect; break;
    case PckA_WorldLevelFocus: role = HH_Overseer; break;
    case PckA_WorldPentagramLearn: case PckA_WorldPentagramReset: role = HH_Overseer; break;
    case PckA_WorldKeepsake:
        if (((uint32_t)pkt->actn_par2 >> 24) != WksPk_Seen)
            role = HH_Overseer;
        break;
    case PckA_WorldMisdeedName: case PckA_WorldMisdeedPick:
    case PckA_ToggleTendency: case PckA_WorldSetTendency:
    case PckA_HoldAudience: case PckA_UsePwrObey: case PckA_ResurrectCrtr:
    case PckA_TransferCreatr: role = HH_Overseer; break;
    case PckA_WorldKeeperPanel:
        switch ((uint32_t)pkt->actn_par1 >> 28) {
        case KpW_Migrate: case KpW_Cancel: role = HH_Architect; break;
        case WTrA_Packet: role = HH_Overseer; break;
        }
        break;
    case PckA_WorldWatchfire: case PckA_WorldReaperSummon: case PckA_PwrCTADis: role = HH_Warlord; break;
    case PckA_WorldBossJoin: role = HH_Warlord; break;
    case PckA_UsePwrArmageddon: case PckA_PwrSOEDis: role = HH_Warlord; break;
    case PckA_GenericLevelPower: role = hh_power_role(pkt->actn_par2, NULL); break;
    case PckA_UsePwrHandPick:
        role = hh_power_role(PwrK_HAND, thing_get(pkt->actn_par1));
        break;
    case PckA_UsePwrOnThing:
        role = hh_power_role(pkt->actn_par1, thing_get(pkt->actn_par2));
        break;
    default: break;
    }
    return hh_require_role(u, role);
}

/* Native event buttons remain available to the whole dungeon. Only the
   specialist on duty receives the additional location and alert. */
static int event_role(int kind)
{
    switch (kind) {
    case EvKind_HeartAttacked: return HH_KEEPER;
    case EvKind_TreasureRoomFull: case EvKind_NeedTreasureRoom: case EvKind_NoMoreLivingSet:
    case EvKind_WorkRoomUnreachable: case EvKind_StorageRoomUnreachable: case EvKind_RoomLost:
    case EvKind_NewDoor: case EvKind_NewTrap: return HH_Architect;
    case EvKind_CreatrHungry: case EvKind_PrisonerStarving: case EvKind_TorturedHurt:
    case EvKind_CreatrIsAnnoyed: case EvKind_CreatrScavenged: case EvKind_NewCreature:
    case EvKind_NewRoomResrch: case EvKind_NewSpellResrch: return HH_Overseer;
    case EvKind_Breach: case EvKind_EnemyFight: case EvKind_RoomUnderAttack:
    case EvKind_AlarmTriggered: return HH_Warlord;
    case EvKind_AreaDiscovered: case EvKind_SecretDoorDiscovered:
    case EvKind_SecretDoorSpotted: case EvKind_DnSpecialFound: return HH_Champion;
    default: return 0;
    }
}

void hh_dungeon_event(PlayerNumber p, int kind, MapCoord x, MapCoord y)
{
    if (!hh_shared(p) || !netstate_is_server())
        return;
    const int role = event_role(kind);
    if (!role)
        return;
    NetUserId ids[HH_TEAM];
    const int n = hh_members(game.hh_owner[p], ids);
    for (int i = 0; i < n; ++i) {
        const NetUserId u = ids[i];
        if (!playing(u) || (role != HH_KEEPER && !hh_has_role(u, (enum HhRole)role)))
            continue;
        struct HhSignal *s = &MEMBERS[u].alert;
        if (s->kind && fresh(s->until)) {
            if (s->kind == kind || (role != HH_KEEPER &&
                (s->kind == EvKind_HeartAttacked || s->until - game.play_gameturn > 9u * turns_per_second)))
                continue;
        }
        *s = (struct HhSignal){{coord_slab(x), coord_slab(y)}, next_id(),
            game.play_gameturn + 12 * turns_per_second, kind};
    }
}

void hh_change_duties(NetUserId u)
{
    if (!playing(u))
        return;
    struct UserState *s = get_user_state(u);
    struct HellhoundMember *m = &MEMBERS[u];
    if (m->alert.kind && event_role(m->alert.kind) != HH_KEEPER &&
        !hh_has_role(u, (enum HhRole)event_role(m->alert.kind)))
        m->alert = (struct HhSignal){0};
    if (!hh_has_role(u, HH_Architect))
        user_build_queue(u)->is_active = false;
    if (!hh_has_role(u, HH_Champion)) {
        if (s->instance_num == PI_DirctCtrl) {
            /* The entry zoom has already paused the creature, but the user
               does not become its controller until the final turn. */
            struct Thing *t = thing_get(s->influenced_thing_idx);
            if (thing_exists(t) && t->creation_turn == s->influenced_thing_creation &&
                t->active_state == CrSt_ManualControl && !(t->alloc_flags & TAlF_IsControlled))
                set_start_state(t);
            s->influenced_thing_idx = s->influenced_thing_creation = 0;
            s->init_flags &= ~(UsrIF_KeyboardInputDisabled | UsrIF_MouseInputDisabled);
            set_user_instance(u, PI_Unset, true);
        } else if (get_user_view_type(u) == PVT_CreatureContrl) {
            world_user_leaves_creature(u);
        }
    }
    if (!hh_has_role(u, hh_state_role(s->work_state, s->chosen_power_kind))) {
        set_user_work_state(u, PSt_CtrlDungeon, 0);
        s->one_click_lock_cursor = false;
        s->cursor_button_down = 0;
    }
    const NetUserId previous = set_acting_user(u);
    for (int i = 0; i < power_hand_count(s->player_id); ++i) {
        const struct Thing *t = thing_get(power_hand_item(s->player_id, i));
        if (!hh_has_role(u, hh_power_role(PwrK_HAND, t))) {
            if (hh_guest(u))
                release_partner_hand(u);
            else
                release_hellhound_owner_hand(s->player_id);
            break;
        }
    }
    set_acting_user(previous);
    if (m->denied_role && hh_has_role(u, (enum HhRole)m->denied_role))
        m->denied_role = HH_Any;
}
