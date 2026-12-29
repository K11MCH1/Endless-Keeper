/* Shared by the input checks and the team panel. The server owns requests,
   their destinations and assignments. No free text goes in game state. */
#include "pre_inc.h"
#include <string.h>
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

int hh_job_role(int job)
{
    switch (job) {
    case Hj_Build: case Hj_Dig: case Hj_Imps: case Hj_Move: return HH_Architect;
    case Hj_Care: case Hj_Research: case Hj_Trade: case Hj_Tree: return HH_Overseer;
    case Hj_Defend: case Hj_Spell: case Hj_Boss: return HH_Warlord;
    case Hj_Scout: return HH_Champion;
    default: return 0;
    }
}

TbBool hh_job_allowed(NetUserId u, int job)
{
    if (!playing(u) || job == Hj_None)
        return true;
    const int role = hh_job_role(job);
    return role && hh_has_role(u, (enum HhRole)role);
}

int hh_power_job(int power, const struct Thing *t)
{
    switch (power) {
    case PwrK_None: case PwrK_PICKUPGOLD: return Hj_None;
    case PwrK_HAND: case PwrK_PICKUPCRTR: case PwrK_SLAP:
        if (t && thing_is_creature(t))
            return creature_is_for_dungeon_diggers_list(t) ? Hj_Imps : Hj_Care;
        if (power == PwrK_SLAP)
            return t && thing_is_deployed_trap(t) ? Hj_Defend : Hj_Care;
        if (t && thing_is_object(t) && object_is_mature_food(t))
            return Hj_Care;
        return Hj_None;
    case PwrK_MKDIGGER: case PwrK_MKTUNNELLER: return Hj_Imps;
    case PwrK_DESTRWALLS: return Hj_Dig;
    case PwrK_PICKUPFOOD: case PwrK_HEALCRTR: case PwrK_HOLDAUDNC:
    case PwrK_OBEY: case PwrK_SPEEDCRTR:
        return Hj_Care;
    case PwrK_POSSESS: return Hj_Scout;
    case PwrK_CALL2ARMS: return Hj_Defend;
    default: return power == world_expedition_power_kind() ? Hj_Imps : Hj_Spell;
    }
}

int hh_state_job(int state, int selection)
{
    switch (state) {
    case PSt_BuildRoom: case PSt_PlaceDoor: case PSt_PlaceTrap: case PSt_Sell: return Hj_Build;
    case PSt_MkDigger: case PSt_CreateDigger: return Hj_Imps;
    case PSt_OrderCreatr: return Hj_Care;
    case PSt_CtrlDirect: case PSt_FreeCtrlDirect: return Hj_Scout;
    case PSt_CallToArms: return Hj_Defend;
    case PSt_SightOfEvil: return Hj_Spell;
    case PSt_CastPowerOnSubtile: case PST_CastPowerOnTarget: case PST_CastGenericLevelPower:
        return hh_power_job(selection, NULL);
    default: return Hj_None; /* inspecting creatures, the map and rooms stays shared */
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

static struct HhPoint view_point(NetUserId u)
{
    MapSlabCoord x = 0, y = 0;
    world_user_view_slab(u, &x, &y);
    return (struct HhPoint){x, y};
}

static struct HhPoint action_point(NetUserId u, const struct Thing *target)
{
    const struct Packet *pkt = get_packet(u);
    if (target && thing_exists(target) && target->owner == get_net_user_player_number(u))
        return (struct HhPoint){coord_slab(target->mappos.x.val), coord_slab(target->mappos.y.val)};
    if ((pkt->control_flags & (PCtr_MapCoordsValid | PCtr_Gui)) == PCtr_MapCoordsValid &&
        get_user_view_type(u) == PVT_DungeonTop && pkt->pos_x >= 0 && pkt->pos_y >= 0 &&
        coord_subtile(pkt->pos_x) < game.map_subtiles_x && coord_subtile(pkt->pos_y) < game.map_subtiles_y)
        return (struct HhPoint){coord_slab(pkt->pos_x), coord_slab(pkt->pos_y)};
    return view_point(u);
}

/* A denied action offers a request to its sender only. Hover checks and
   predictions use hh_job_allowed and never generate requests or notices. */
TbBool hh_require_job(NetUserId u, int job, const struct Thing *target)
{
    if (hh_job_allowed(u, job))
        return true;
    if (netstate_is_server()) {
        struct HhSignal *s = &MEMBERS[u].hint;
        if (s->kind != job || !fresh(s->until) || s->until - game.play_gameturn < 10u * turns_per_second)
            *s = (struct HhSignal){action_point(u, target), next_id(), game.play_gameturn + 15 * turns_per_second, job};
    }
    return false;
}

TbBool hh_allow_packet(NetUserId u, const struct Packet *pkt)
{
    if (!playing(u))
        return true;
    int job = Hj_None;
    const struct Thing *t = NULL;
    switch (pkt->action) {
    case PckA_SetPlyrState: job = hh_state_job(pkt->actn_par1, pkt->actn_par2); break;
    case PckA_ApplyRoomspaceDigTag: case PckA_UndoDigTag: job = Hj_Dig; break;
    case PckA_WorldExpedition: job = Hj_Imps; break;
    case PckA_WorldLevelFocus: job = Hj_Research; break;
    case PckA_WorldPentagramLearn: case PckA_WorldPentagramReset: job = Hj_Tree; break;
    case PckA_WorldKeepsake:
        if (((uint32_t)pkt->actn_par2 >> 24) != WksPk_Seen)
            job = Hj_Care;
        break;
    case PckA_WorldMisdeedName: case PckA_WorldMisdeedPick: case PckA_ToggleTendency:
    case PckA_HoldAudience: case PckA_UsePwrObey: case PckA_ResurrectCrtr:
    case PckA_TransferCreatr: job = Hj_Care; break;
    case PckA_WorldKeeperPanel:
        switch ((uint32_t)pkt->actn_par1 >> 28) {
        case KpW_Migrate: case KpW_Cancel: job = Hj_Move; break;
        case WTrA_Packet: job = Hj_Trade; break;
        }
        break;
    case PckA_WorldWatchfire: case PckA_WorldReaperSummon: case PckA_PwrCTADis: job = Hj_Defend; break;
    case PckA_WorldBossJoin: job = Hj_Boss; break;
    case PckA_UsePwrArmageddon: case PckA_PwrSOEDis: job = Hj_Spell; break;
    case PckA_GenericLevelPower: job = hh_power_job(pkt->actn_par2, NULL); break;
    case PckA_UsePwrHandPick:
        t = thing_get(pkt->actn_par1);
        job = hh_power_job(PwrK_HAND, t);
        break;
    case PckA_UsePwrOnThing:
        t = thing_get(pkt->actn_par2);
        job = hh_power_job(pkt->actn_par1, t);
        break;
    default: break;
    }
    return hh_require_job(u, job, t);
}

/* An order follows a duty, even when the specialist has gone offline.
   An acknowledgement always belongs to one specific person. */
static NetUserId handler(NetUserId u, int job)
{
    NetUserId ids[HH_TEAM];
    const int n = hh_members(MEMBERS[u].leader, ids);
    for (int i = 0; i < n; ++i)
        if (playing(ids[i]) && MEMBERS[ids[i]].session == MEMBERS[u].session && hh_job_allowed(ids[i], job))
            return ids[i];
    return 0;
}

static void finish(struct HhOrder *o, unsigned result)
{
    o->progress = result;
    o->expires = game.play_gameturn + 5 * turns_per_second;
}

void hh_update_orders(NetUserId u)
{
    struct HellhoundMember *me = &MEMBERS[u];
    if (me->hint.kind && (!fresh(me->hint.until) || hh_job_allowed(u, me->hint.kind)))
        me->hint = (struct HhSignal){0};
    if (me->alert.kind && !fresh(me->alert.until))
        me->alert = (struct HhSignal){0};
    struct HhOrder *o = &me->order;
    if (!o->id)
        return;
    if (o->progress >= Hh_Finished) {
        if (!fresh(o->expires))
            *o = (struct HhOrder){0};
        return;
    }
    if (!fresh(o->expires)) {
        finish(o, Hh_Expired);
        return;
    }
    const NetUserId to = handler(u, o->job);
    if (to == u || !to) {
        finish(o, Hh_Declined);
    } else if (to != o->assignee) {
        o->assignee = to;
        o->progress = Hh_Waiting;
        o->id = next_id();
    }
}

void hh_order_packet(NetUserId u, unsigned action, uint32_t value)
{
    if (!netstate_is_server() || !playing(u))
        return;
    struct HellhoundMember *me = &MEMBERS[u];
    if (action == HH_Ask) {
        if (!value || value >= Hj_Count || (me->order.id && me->order.progress < Hh_Finished) ||
            (me->next_ask && fresh(me->next_ask)))
            return;
        const NetUserId to = handler(u, value);
        if (!to || to == u)
            return;
        struct HhPoint point = view_point(u);
        if (me->hint.kind == value && fresh(me->hint.until))
            point = me->hint.point;
        me->order = (struct HhOrder){point, next_id(), game.play_gameturn + 90 * turns_per_second, value, to, Hh_Waiting};
        me->next_ask = game.play_gameturn + 5 * turns_per_second;
        me->hint = (struct HhSignal){0};
        return;
    }
    NetUserId ids[HH_TEAM];
    const int n = hh_members(me->leader, ids);
    for (int i = 0; i < n; ++i) {
        const NetUserId from = ids[i];
        struct HhOrder *o = &MEMBERS[from].order;
        if (o->id != value || !value || o->progress >= Hh_Finished || !fresh(o->expires) ||
            !playing(from) || me->session != MEMBERS[from].session)
            continue;
        if (action == HH_Dismiss && (u == from || u == o->assignee))
            finish(o, Hh_Declined);
        else if (u == o->assignee && u == handler(from, o->job)) {
            if (action == HH_Take && o->progress == Hh_Waiting)
                o->progress = Hh_Taken;
            else if (action == HH_Done && o->progress == Hh_Taken)
                finish(o, Hh_Finished);
        }
        return;
    }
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
    if (!hh_job_allowed(u, hh_state_job(s->work_state, s->chosen_power_kind))) {
        set_user_work_state(u, PSt_CtrlDungeon, 0);
        s->one_click_lock_cursor = false;
        s->cursor_button_down = 0;
    }
    const NetUserId previous = set_acting_user(u);
    for (int i = 0; i < power_hand_count(s->player_id); ++i) {
        const struct Thing *t = thing_get(power_hand_item(s->player_id, i));
        if (!hh_job_allowed(u, hh_power_job(PwrK_HAND, t))) {
            if (hh_guest(u))
                release_partner_hand(u);
            else
                release_hellhound_owner_hand(s->player_id);
            break;
        }
    }
    set_acting_user(previous);
    hh_update_orders(u);
}
