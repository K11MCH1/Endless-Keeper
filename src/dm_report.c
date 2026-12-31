/** @file dm_report.c
 * Deathmatch accounting. Only the host samples live dungeons, including AI.
 */
#include "pre_inc.h"
#include "dm_report.h"
#include "dm_lobby.h"
#include "game_legacy.h"
#include "config_creature.h"
#include "config_terrain.h"
#include "dungeon_data.h"
#include "player_data.h"
#include "map_events.h"
#include "thing_creature.h"
#include "creature_control.h"
#include "post_inc.h"

static struct DmTotals *playing(int owner)
{
    if (!dm_room.active || !dm_room.host || dm_room.loading || dm_report.finished) return NULL;
    int seat = dm_seat(owner);
    return seat < 0 ? NULL : &dm_report.totals[seat];
}

/* Count army losses at final death, conversion and departure. Standard
 * battle counters also include knockouts and Vampires that get back up. */
void dm_creature_lost(const struct Thing *creature, int killer)
{
    if (!dm_room.active || !dm_room.host || dm_room.loading || dm_report.finished) return;
    const struct CreatureControl *ctrl = creature_control_get_from_thing(creature);
    if (creature_control_invalid(ctrl) || creature_is_for_dungeon_diggers_list(creature) ||
        (ctrl->creature_state_flags & (TF2_Spectator | TF2_SummonedCreature))) return;
    struct DmTotals *owner = playing(creature->owner), *attacker = playing(killer);
    if (owner) ++owner->lost;
    if (attacker && attacker != owner) ++attacker->killed;
}

void dm_room_placed(int owner)
{
    struct DmTotals *t = playing(owner);
    if (t) ++t->placed;
}

void dm_room_taken(int owner, int captor)
{
    struct DmTotals *old = playing(owner), *next = playing(captor);
    if (old) ++old->rooms_lost;
    if (next) ++next->captured;
}

void dm_room_destroyed(int owner, int attacker)
{
    struct DmTotals *old = playing(owner), *next = playing(attacker);
    if (old) ++old->rooms_lost;
    if (old && next && old != next) ++next->destroyed;
}

static void finish_notice(int player)
{
    struct Event *e = event_create_event(0,0,EvKind_Information,player,DmFinishNotice);
    if (event_is_invalid(e)) return;
    /* Events normally enter at the top and drop a slot each turn. The
     * final turn freezes immediately, with the top slot reserved for chat. */
    struct Dungeon *d = get_dungeon(player);
    for (int i = 1; i <= EVENT_BUTTONS_COUNT; ++i) {
        if (d->event_button_index[i] != e->index) continue;
        d->event_button_index[i] = d->event_button_index[0];
        d->event_button_index[0] = e->index;
        break;
    }
    e->flags &= ~(EvF_BtnFirstFall | EvF_BtnFalling);
}

static void mark(int seat, int kind, int team)
{
    /* Leave room for every individual and team result even under reconnect churn. */
    if (dm_report.events >= DmEvents ||
        (kind == DmDisconnect && dm_report.events >= DmEvents - 3*DmMaxRealms)) return;
    dm_report.mark[dm_report.events++] = (struct DmMark){game.play_gameturn,seat,kind,team,0};
}

static void sample(void)
{
    struct DmReport *r = &dm_report;
    if (r->samples == DmSamples) {
        /* Keep the start and the entire time span, doubling the interval. */
        for (unsigned i = 2; i < DmSamples; i += 2) r->sample[i/2] = r->sample[i];
        r->samples = DmSamples/2+1;
        r->interval *= 2;
    }
    struct DmSample *s = &r->sample[r->samples++];
    s->turn = game.play_gameturn;
    for (int i = 0; i < dm_room.roster.count; ++i) {
        const struct Dungeon *d = get_dungeon(dm_player(i));
        if (dungeon_invalid(d)) continue;
        struct DmPoint *p = &s->point[i];
        p->gold = d->total_money_owned;
        p->creatures = d->num_active_creatrs;
        p->rooms = 0;
        for (int k = 1; k < game.conf.slab_conf.room_types_count; ++k)
            if (room_is_counted(k)) p->rooms += d->room_discrete_count[k];
        struct DmTotals *t = &r->totals[i];
        t->attracted = d->lvstats.creatures_attracted;
        t->converted = d->lvstats.skeletons_raised + d->lvstats.ghosts_raised + d->lvstats.creatures_converted;
        /* Exclude hostile heroes sent as punishment for a sacrifice. */
        t->temple = 0;
        for (int k = 1; k < CREATURE_TYPES_MAX; ++k) t->temple += d->creature_awarded[k];
        t->gathered = d->lvstats.gold_mined;
        if (r->finished || r->eliminated) {
            int most = 0;
            for (int k = 1; k < CREATURE_TYPES_MAX; ++k) {
                if (d->creature_models_joined[k] <= most ||
                    (creature_stats_get(k)->model_flags & (CMF_IsSpecDigger | CMF_IsSpectator))) continue;
                most = d->creature_models_joined[k];
                t->favorite = k;
            }
        }
    }
}

void dm_report_turn(void)
{
    struct DmReport *r = &dm_report;
    if (!dm_room.active || !dm_room.host || dm_room.loading || r->finished) return;
    const struct DmRoster *lobby = &dm_room.roster;
    if (!r->rate) r->interval = r->rate = turns_per_second > 0 ? turns_per_second : 20;
    const unsigned out = dm_eliminated(), newly = out & ~r->eliminated;
    unsigned teams[DmMaxRealms+1] = {0};
    r->finished = dm_match_result() >= DmO_Won;
    for (int i = 0; i < lobby->count; ++i) {
        unsigned bit = 1u << i;
        teams[lobby->member[i].team] |= bit;
        if (!lobby->member[i].bot && get_player_primary_user(get_player(dm_player(i))) < 0) {
            if (!(r->absent & bit)) mark(i,DmDisconnect,0);
            r->absent |= bit;
        } else r->absent &= ~bit;
        if (newly & bit) mark(i,DmDefeat,0);
        if ((newly & bit) || (r->finished && !(out & bit))) {
            if (!(out & bit) && dm_match_result() != DmO_Draw) mark(i,DmVictory,0);
            if (!lobby->member[i].bot)
                finish_notice(dm_player(i));
        }
    }
    for (int team = 1; team <= DmMaxRealms; ++team) {
        unsigned seats = teams[team];
        if (!(seats & (seats-1))) continue;
        if (!(seats & ~out) && (seats & newly)) mark(0,DmDefeat,team);
        if (r->finished && dm_match_result() != DmO_Draw && (seats & ~out)) mark(0,DmVictory,team);
    }
    r->eliminated = out;
    if (!r->samples || r->finished || newly || game.play_gameturn - r->sample[r->samples-1].turn >= r->interval)
        sample();
    if (newly || r->finished) dm_publish_report(newly);
}
