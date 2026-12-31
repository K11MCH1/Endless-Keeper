/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_captives.c
 *     Endless worlds: a computer keeper's captives, each one's fate chosen by what it is worth now.
 * @par Purpose:
 *     The user, 2026-12-01: "Enemy Keeper torturing to either get ghosts or converting enemies to their side needs to be
 *     carefully thought. We have to make them calculate whichever would be the most beneficial in the moment. I dont want
 *     vampires, skeleton, ghosts or converts not to have preference over the other. There needs to be a system." (An enemy
 *     keeper carried prisoners starved to 1 health to its Torture Chamber, where they died within 400 turns: no convert,
 *     and at 4 Ghosts no Ghost either.)
 *
 *     What a captive can become, as the game makes it:
 *     - a convert: tortured until it breaks; each break converts it (TortureConvertChance) or starts the breaking again from
 *       half way. It must live that long, and torture takes health every GameTurnsPerTortureHealthLoss: Heal keeps it alive.
 *     - a Ghost: it dies under torture and the keeper's Ghost events reach (its Ghosts + 1) in the last day and night
 *       (world_risen.c, at most 4). A death under torture that raises no Ghost leaves a corpse:
 *     - a Vampire: corpses rotted in its Graveyard reach (its Vampires + 1) x the corpses a Vampire takes (at most 4).
 *     - a Skeleton: a humanoid starves to death in its Prison (hungry first, then health lost every
 *       GameTurnsPerHungerHealthLoss) and its Skeleton events reach (its Skeletons + 1); no corpse either way.
 *
 *     The ledger: on each thought every captive is valued for three things the keeper can do with it, in one unit, the
 *     fighting power of what it gets (world_threat_power: health times strength at the creature's level):
 *     - convert: torture with Heal. Its chance to convert before it dies (the breaks counted against how long its health
 *       lasts with the Heals its spare gold pays for: the fewest Heals giving nine tenths of what all of them would) times
 *       the captive's own power; should it die all the same, what that death gives.
 *     - death under torture: torture without Heal (a quick breaker may convert first). A death completing the Ghost events
 *       is worth a Ghost at the captive's level; one that does not is worth its share of the next Ghost and its corpse's
 *       share of the next Vampire (each share only as far as the other captives and the corpses coming in can finish it
 *       within the day). The deaths are handed out in turn down the list of captives: the 1st Ghost or Skeleton takes one
 *       death, the 2nd two more and so on, so the deaths given to the captives before one count first (five captives
 *       starving with no Skeleton do not each count on raising the 1st one).
 *     - starving: left in the Prison until it dies (humanoids only): a Skeleton, or its share of the next one.
 *     Each value is divided by how long it takes to pay off: 1 + turns / (half a world day), or / 1,500 turns when the
 *     keeper is under attack or defending, so in danger a quick result is worth more. Nothing rises at the creature
 *     limit or at 4 of a kind. No kind is preferred over another and no personality changes it. A captive's choice changes
 *     only when another is worth a quarter more (no back and forth); every choice is logged with all the values.
 *
 *     Acting: a captive to convert or to die under torture is carried to the Torture Chamber when one has a place (never
 *     into a full one), one a thought; one to starve is carried back to the Prison; a victim to convert is healed when its
 *     health would not last the next torture loss and a half, from gold above the keeper's reserve. A player's assistant
 *     uses the same ledger but never spends its player's gold on Heal. KeeperFX's own prisoner events stand aside.
 *
 *     Game state: the simulating machine (lockstep machines alike: no randomness, only the game's state). The choices are
 *     not saved: after a load they are made again (the first ones logged again).
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_captives.h"

#include <string.h>
#include <stdlib.h>

#include "bflib_basics.h"
#include "config_creature.h"
#include "config_magic.h"
#include "config_terrain.h"
#include "creature_control.h"
#include "creature_states.h"
#include "creature_states_combt.h"
#include "creature_states_gardn.h"
#include "dungeon_data.h"
#include "game_legacy.h"
#include "magic_powers.h"
#include "player_computer.h"
#include "power_hand.h"
#include "room_data.h"
#include "thing_creature.h"
#include "thing_data.h"
#include "thing_list.h"
#include "thing_stats.h"
#include "world_daynight.h"
#include "world_pentagram_hooks.h"
#include "world_progress.h"
#include "world_risen.h"
#include "world_stream.h"
#include "world_torture.h"
#include "world_threat.h"
#include "creature_states_prisn.h"
#include "player_instances.h"
#include "thing_navigate.h"
#include "thing_physics.h"
#include "player_utils.h"
#include "map_data.h"
#include "slab_data.h"
#include "room_util.h"
#include "player_utils.h"
#include "post_inc.h"

#define WC_MAX 48              /* captives a keeper weighs */
#define WC_SWITCH_PCT 125      /* another choice must be worth this % of the current one */
#define WC_THREAT_TAU 1500.0   /* turns: how fast a result loses worth when the keeper is under attack */
#define WC_HEALS_MAX 16        /* Heals planned for one victim at most */
#define WC_OWNED_TURNS 4000    /* the ledger decides a keeper's captives this long after its last thought */

enum WcAct { WcA_None = 0, WcA_Convert, WcA_Death, WcA_Starve, WcA_COUNT };
static const char *const wc_act_names[WcA_COUNT] = {"-", "convert", "death under torture", "starving"};

struct WcMem {
    ThingIndex idx;
    GameTurn born;     /* (its creation turn: another creature in the same slot is another captive) */
    uint8_t act;
    uint8_t noted;     /* (its "nothing to gain" logged) */
};
static struct WcMem wc_mem[PLAYERS_MAX][WC_MAX];
static GameTurn wc_last[PLAYERS_MAX];
static GameTurn wc_threat_until[PLAYERS_MAX]; /* (threatened this recently counts: the stance flickers) */
#define WC_THREAT_HOLD 2400

/** What one captive was found worth. */
struct WcVal {
    const struct Thing *t;
    TbBool in_torture, in_prison;
    double v[WcA_COUNT];
    double ghost, vampire, skeleton;  /* (the parts, for the log) */
    double conv_part;                 /* death under torture: the part a quick break converting gives */
    double p_conv, t_conv;            /* convert: its chance and when */
    int heals, heal_level;            /* convert: Heals planned, at that power level */
    const char *heal_note;            /* (why none) */
    long heal_price;
    uint8_t act;
};

/** The keeper's look at its rooms and rising creatures, once a thought. */
struct WcKeeper {
    PlayerNumber p;
    RoomKind torture_kind, prison_kind, grave_kind;
    int torture_eff;                  /* the best Torture Chamber's efficiency (0..256) */
    double tau;
    TbBool below_limit;
    int kept[WRis_Count], owned[WRis_Count], cap;
    ThingModel model[WRis_Count];     /* (the Graveyard's Vampire; the Ghost and Skeleton models by captive) */
    int bodies;                       /* corpses a Vampire takes */
    int deaths_planned, starves_planned; /* the choices of the captives before it on the list (they die first) */
    int later;                        /* captives after it on the list (they may finish a Ghost, Vampire, Skeleton) */
};

static double wc_power(ThingModel model, int exp_level)
{
    if ((model <= 0) || (model >= CREATURE_TYPES_MAX))
        return 0.0;
    return world_threat_power(model, exp_level + 1);
}

static double wc_disc(const struct WcKeeper *k, double turns)
{
    return 1.0 / (1.0 + ((turns > 0.0) ? turns : 0.0) / k->tau);
}

/** The first room kind with the role the keeper has a room of (0: none). */
static RoomKind wc_kind_of_role(const struct Dungeon *dungeon, RoomRole role)
{
    for (RoomKind rk = 1; rk < game.conf.slab_conf.room_types_count; rk++)
        if (room_role_matches(rk, role) && (dungeon->room_list_start[rk] > 0))
            return rk;
    return 0;
}

/** Turns from reaching the break time to a break: the game's chance each turn is (points over it) / 64 + 1 in 100. */
static double wc_break_wait(double rate)
{
    double s = 1.0, mean = 0.0;
    for (int u = 0; (u < 20000) && (s > 1e-4); u++)
    {
        mean += s;
        double h = ((double)u * rate / 64.0 + 1.0) / 100.0;
        if (h > 1.0)
            h = 1.0;
        s *= (1.0 - h);
    }
    return mean;
}

/** The chance a victim converts before it dies (runway turns from now) and when, on average. ct0: its torture points
 *  now (in the game's convert-time turns), tt its break time, rate the points a turn. */
static void wc_convert_odds(double ct0, double tt, double rate, double wait, double conv, double death, double runway,
    double *p_conv, double *t_conv)
{
    *p_conv = 0.0;
    *t_conv = 0.0;
    if ((rate <= 0.0) || (tt <= 0.0))
        return;
    const double t1 = (tt > ct0) ? (tt - ct0) / rate : 0.0;
    const double t2 = (tt / 2.0) / rate; /* (a break without converting starts it again from half way) */
    double stay = 1.0, p = 0.0, tw = 0.0;
    for (int k = 1; (k <= 64) && (stay > 1e-4); k++)
    {
        const double at = t1 + wait + (double)(k - 1) * (t2 + wait);
        if (at > runway)
            break;
        const double pc = stay * (1.0 - death) * conv;
        p += pc;
        tw += pc * at;
        stay *= (1.0 - death) * (1.0 - conv);
    }
    *p_conv = p;
    *t_conv = (p > 0.0) ? tw / p : 0.0;
}

/** This event's part of the next creature that rises (world_risen.c): events (kept, and the ones the captives before it
 *  on the list were given) raise owned + 1, owned + 2... at (owned + 1) x base each, used up, up to cap. 1 when this event
 *  completes one (completes set); else its share of the next, as far as potential more events (the captives after it,
 *  corpses coming in) can finish it; 0 at the cap. */
static double wc_tier(int events, int owned, int cap, int base, int potential, TbBool *completes)
{
    *completes = false;
    base = (base > 0) ? base : 1;
    while ((owned < cap) && (events >= (owned + 1) * base))
    {
        events -= (owned + 1) * base;
        owned++;
    }
    if (owned >= cap)
        return 0.0;
    const int rem = (owned + 1) * base - events; /* events still wanted, this one among them */
    if (rem <= 1)
    {
        *completes = true;
        return 1.0;
    }
    double reach = (double)(1 + potential) / (double)rem;
    if (reach > 1.0)
        reach = 1.0;
    return reach / (double)rem;
}

/** What a death under torture at turns from now is worth (a Ghost, or shares of the next Ghost and Vampire). */
static double wc_death_worth(const struct WcKeeper *k, const struct Thing *t, int exp_level, double turns, double *ghost,
    double *vampire)
{
    *ghost = *vampire = 0.0;
    if (!k->below_limit || (k->torture_kind <= 0))
        return 0.0;
    const struct CreatureModelConfig *crconf = creature_stats_get_from_thing(t);
    ThingModel gm = crconf->torture_kind;
    if ((gm <= 0) || (gm > game.conf.crtr_conf.model_count))
        gm = get_room_create_creature_model(k->torture_kind);
    int kept = 0, owned = 0;
    world_risen_state(k->p, WRis_Ghost, gm, &kept, &owned);
    TbBool completes = false;
    const double part = wc_tier(kept + k->deaths_planned, owned, k->cap, 1, k->later, &completes);
    if (completes)
    {
        *ghost = wc_power(gm, exp_level) * wc_disc(k, turns);
        return *ghost; /* (a Ghost rises: no corpse) */
    }
    *ghost = wc_power(gm, exp_level) * part * wc_disc(k, turns);
    /* its corpse, carried to the Graveyard and rotted (corpses keep coming besides: as many as the last day brought) */
    if (k->grave_kind > 0)
    {
        TbBool full = false;
        const double vpart = wc_tier(k->kept[WRis_Vampire] + k->deaths_planned, k->owned[WRis_Vampire], k->cap, k->bodies,
            k->later + k->kept[WRis_Vampire], &full);
        const double rot = (double)game.conf.rules[k->p].rooms.graveyard_convert_time + 400.0;
        *vampire = wc_power(k->model[WRis_Vampire], 0) * vpart * wc_disc(k, turns + rot);
    }
    return *ghost + *vampire;
}

/** What starving in the Prison is worth (a Skeleton or its share); 0 for one that can't become a Skeleton. */
static double wc_starve_worth(const struct WcKeeper *k, const struct Thing *t, double *skeleton)
{
    *skeleton = 0.0;
    const struct CreatureModelConfig *crconf = creature_stats_get_from_thing(t);
    const struct CreatureControl *cctrl = creature_control_get_from_thing(t);
    const TbBool own_kind = (crconf->prison_kind > 0) && (crconf->prison_kind <= game.conf.crtr_conf.model_count);
    if (!k->below_limit || (k->prison_kind <= 0) || (!crconf->humanoid_creature && !own_kind) || (crconf->hunger_rate == 0))
        return 0.0;
    const struct HealthRulesConfig *hc = &game.conf.rules[k->p].health;
    long every = hc->turns_per_hunger_health_loss;
    const long loss = hc->hunger_health_loss;
    if ((every <= 0) || (loss <= 0))
        return 0.0;
    every = world_pentagram_prison_hunger(k->p, max(1L, every * 100 / (100 + world_room_bonus(k->p, WRB_PrisonSkeleton))));
    const ThingModel sm = own_kind ? crconf->prison_kind : get_room_create_creature_model(k->prison_kind);
    int kept = 0, owned = 0;
    world_risen_state(k->p, WRis_Skeleton, sm, &kept, &owned);
    if (owned >= k->cap)
        return 0.0;
    const double until_hungry = (cctrl->hunger_level < crconf->hunger_rate) ? (double)(crconf->hunger_rate - cctrl->hunger_level) : 0.0;
    const double turns = until_hungry + (double)((t->health > 0) ? t->health / loss + 1 : 1) * (double)every;
    TbBool completes = false;
    const double part = wc_tier(kept + k->starves_planned, owned, k->cap, 1, k->later, &completes);
    *skeleton = wc_power(sm, (int)cctrl->exp_level) * part * wc_disc(k, turns);
    return *skeleton;
}

/** One captive valued for each thing the keeper can do with it. budget: gold for its Heals. */
static void wc_value(const struct WcKeeper *k, struct WcVal *w, TbBool may_heal, long budget)
{
    const struct Thing *t = w->t;
    const struct CreatureControl *cctrl = creature_control_get_from_thing(t);
    const struct CreatureModelConfig *crconf = creature_stats_get_from_thing(t);
    const struct HealthRulesConfig *hc = &game.conf.rules[k->p].health;
    const struct RoomRulesConfig *rc = &game.conf.rules[k->p].rooms;
    const int lv = (int)cctrl->exp_level;
    memset(w->v, 0, sizeof(w->v));
    w->ghost = w->vampire = w->skeleton = 0.0;
    w->p_conv = w->t_conv = 0.0;
    w->heals = 0;
    w->heal_level = 0;
    w->heal_price = 0;
    w->heal_note = !may_heal ? "no Heal: its player's gold" : !is_power_available(k->p, PwrK_HEALCRTR) ? "no Heal spell" :
        (budget <= 0) ? "no gold above its reserve" : "";
    /* torture: the victim's room (or its best Torture Chamber), its pace, the health it loses */
    int eff = k->torture_eff;
    double ct0 = 0.0;
    const double bonus = (double)(100 + world_room_bonus(k->p, WRB_TortureConvert)) / 100.0;
    if (w->in_torture)
    {
        const struct Room *room = get_room_thing_is_on(t);
        if (!room_is_invalid(room))
            eff = room->efficiency;
        ct0 = (double)cctrl->tortured.accumulated_torture_points / (double)(TORTURE_ACCUM_FAC * ROOM_EFFICIENCY_MAX) * bonus;
    }
    if ((k->torture_kind > 0) || w->in_torture)
    {
        const double pace = (double)world_pentagram_torture(k->p, 3000) / 3000.0; /* (Chains) */
        const double rate = (double)eff / (double)ROOM_EFFICIENCY_MAX * pace * bonus;
        const double tt = (double)crconf->torture_break_time;
        const double wait = wc_break_wait(rate);
        const double conv = (double)rc->torture_convert_chance / 100.0;
        const double death = (double)rc->torture_death_chance / 100.0;
        const long tick = max(1L, (long)hc->turns_per_torture_health_loss);
        const long loss = max(1L, (long)compute_creature_max_health(hc->torture_health_loss, cctrl->exp_level));
        const long ticks0 = ((t->health > 0) ? t->health / loss : 0) + 1;
        const double runway0 = (double)(ticks0 * tick);
        const double conv_power = wc_power(t->model, lv);
        double g, vp;
        /* death under torture: no Heal (a quick breaker may still convert first) */
        double p0, t0;
        wc_convert_odds(ct0, tt, rate, wait, conv, death, runway0, &p0, &t0);
        const double dw0 = wc_death_worth(k, t, lv, runway0, &g, &vp);
        w->conv_part = p0 * conv_power * wc_disc(k, t0);
        w->v[WcA_Death] = w->conv_part + (1.0 - p0) * dw0;
        w->ghost = g * (1.0 - p0);
        w->vampire = vp * (1.0 - p0);
        /* convert: torture with Heal, the cheapest Heal level for the torture losses it covers */
        int best_level = -1;
        long best_ticks = 0, best_price = 0;
        if (may_heal && is_power_available(k->p, PwrK_HEALCRTR))
        {
            const struct PowerConfigStats *pw = get_power_model_stats(PwrK_HEALCRTR);
            double best_ratio = 0.0;
            for (int lvl = 0; lvl <= POWER_MAX_LEVEL; lvl++)
            {
                const long price = compute_power_price(k->p, PwrK_HEALCRTR, lvl);
                const long amount = creature_heal_spell_adjust(t, world_heal_amount(k->p, pw->strength[lvl], pw->strength,
                    POWER_MAX_LEVEL + 1));
                const long room_left = (long)cctrl->max_health - loss;
                const long ticks = ((amount < room_left) ? amount : room_left) / loss;
                if ((ticks <= 0) || (price > budget))
                    continue;
                const double ratio = (double)ticks / (double)max(1L, price);
                if (ratio > best_ratio)
                {
                    best_ratio = ratio;
                    best_level = lvl;
                    best_ticks = ticks;
                    best_price = max(1L, price);
                }
            }
        }
        double pc = p0, tc = t0, runway = runway0;
        int heals = 0;
        if (best_level >= 0)
        {
            const int kmax = (int)min((long)WC_HEALS_MAX, budget / best_price);
            double pmax, tmax;
            wc_convert_odds(ct0, tt, rate, wait, conv, death, (double)((ticks0 + kmax * best_ticks) * tick), &pmax, &tmax);
            for (int h = 0; h <= kmax; h++)
            {
                const double rw = (double)((ticks0 + h * best_ticks) * tick);
                double ph, th;
                wc_convert_odds(ct0, tt, rate, wait, conv, death, rw, &ph, &th);
                if (ph >= 0.9 * pmax)
                {
                    pc = ph;
                    tc = th;
                    runway = rw;
                    heals = h;
                    break;
                }
            }
        }
        const double dw = wc_death_worth(k, t, lv, runway, &g, &vp);
        /* (with no Heal it is the same as death under torture: only that one is weighed) */
        w->v[WcA_Convert] = (heals > 0) ? pc * conv_power * wc_disc(k, tc) + (1.0 - pc) * dw : 0.0;
        w->p_conv = pc;
        w->t_conv = tc;
        w->heals = heals;
        w->heal_level = (heals > 0) ? best_level : 0;
        w->heal_price = (heals > 0) ? best_price : 0;
        if ((heals == 0) && (w->heal_note[0] == '\0'))
            w->heal_note = (best_level < 0) ? "no Heal it can pay" : "no Heal needed";
        if (heals == 0)
        {
            w->p_conv = p0;
            w->t_conv = t0;
        }
    }
    /* starving in the Prison (from the Torture Chamber it is carried back first) */
    if (w->in_prison || (k->prison_kind > 0))
        w->v[WcA_Starve] = wc_starve_worth(k, t, &w->skeleton);
}

static struct WcMem *wc_memory(PlayerNumber p, const struct Thing *t, TbBool make)
{
    struct WcMem *free_slot = NULL;
    for (int i = 0; i < WC_MAX; i++)
    {
        struct WcMem *m = &wc_mem[p][i];
        if ((m->idx == t->index) && (m->born == t->creation_turn))
            return m;
        if ((free_slot == NULL) && (m->idx == 0))
            free_slot = m;
    }
    if (!make || (free_slot == NULL))
        return NULL;
    free_slot->idx = t->index;
    free_slot->born = t->creation_turn;
    free_slot->act = WcA_None;
    return free_slot;
}

void world_captives_think(struct Computer2 *comp, PlayerNumber p, TbBool threatened, TbBool may_heal, long spare_gold)
{
    if (!world_endless_active() || (p < 0) || (p >= PLAYERS_MAX) || computer_player_invalid(comp))
        return;
    struct Dungeon *dungeon = comp->dungeon;
    if (dungeon_invalid(dungeon))
        return;
    wc_last[p] = game.play_gameturn;
    if (threatened)
        wc_threat_until[p] = game.play_gameturn + WC_THREAT_HOLD;
    threatened = (wc_threat_until[p] != 0) && (game.play_gameturn < wc_threat_until[p]) &&
        (wc_threat_until[p] - game.play_gameturn <= WC_THREAT_HOLD);
    struct WcKeeper k;
    memset(&k, 0, sizeof(k));
    k.p = p;
    k.torture_kind = wc_kind_of_role(dungeon, RoRoF_Torture);
    k.prison_kind = wc_kind_of_role(dungeon, RoRoF_Prison);
    k.grave_kind = wc_kind_of_role(dungeon, RoRoF_DeadStorage);
    k.tau = threatened ? WC_THREAT_TAU : (double)max(2000L, world_day_turns() / 2);
    /* A waiting convert already has the next place. Leave the devices and the Heal budget alone. */
    if (world_torture_pending(p))
        return;
    k.below_limit = creature_count_below_map_limit(0) && world_army_has_space(p);
    k.cap = world_risen_cap();
    k.bodies = max(1, (int)game.conf.rules[p].rooms.bodies_for_vampire - world_room_bonus(p, WRB_GraveyardCorpses));
    if (k.grave_kind > 0)
    {
        k.model[WRis_Vampire] = get_room_create_creature_model(k.grave_kind);
        world_risen_state(p, WRis_Vampire, k.model[WRis_Vampire], &k.kept[WRis_Vampire], &k.owned[WRis_Vampire]);
    }
    for (RoomKind rk = 1; rk < game.conf.slab_conf.room_types_count; rk++)
    {
        if (!room_role_matches(rk, RoRoF_Torture))
            continue;
        long guard = 0;
        for (long ri = dungeon->room_list_start[rk]; (ri > 0) && (guard++ < ROOMS_COUNT);)
        {
            const struct Room *room = room_get(ri);
            if (room_is_invalid(room))
                break;
            ri = room->next_of_owner;
            if (room->efficiency > k.torture_eff)
                k.torture_eff = room->efficiency;
        }
    }
    /* its captives */
    static struct WcVal vals[WC_MAX];
    int n = 0;
    const struct StructureList *slist = get_list_for_thing_class(TCls_Creature);
    long guard = 0;
    for (ThingIndex i = slist->index; (i > 0) && (guard++ < CREATURES_COUNT) && (n < WC_MAX);)
    {
        const struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        i = t->next_of_class;
        if ((t->owner == p) || thing_is_picked_up(t))
            continue;
        const struct Room *room = get_room_thing_is_on(t);
        if (room_is_invalid(room) || (room->owner != p))
            continue;
        const TbBool prison = creature_is_kept_in_prison(t) && room_role_matches(room->kind, RoRoF_Prison);
        const TbBool torture = creature_is_being_tortured(t) && room_role_matches(room->kind, RoRoF_Torture);
        if (!prison && !torture)
            continue;
        memset(&vals[n], 0, sizeof(vals[n]));
        vals[n].t = t;
        vals[n].in_prison = prison;
        vals[n].in_torture = torture;
        struct WcMem *m = wc_memory(p, t, true);
        vals[n].act = (m != NULL) ? m->act : WcA_None;
        n++;
    }
    /* forget the ones gone */
    for (int j = 0; j < WC_MAX; j++)
    {
        struct WcMem *m = &wc_mem[p][j];
        if (m->idx == 0)
            continue;
        TbBool here = false;
        for (int q = 0; (q < n) && !here; q++)
            here = (vals[q].t->index == m->idx) && (vals[q].t->creation_turn == m->born);
        if (!here)
            memset(m, 0, sizeof(*m));
    }
    /* each one valued and its choice made, in turn: the deaths given to the ones before it on the list come first (the
       1st Ghost or Skeleton takes one death, the 2nd two more...), the ones after it may finish what it starts */
    long budget = (may_heal && (spare_gold > 0)) ? spare_gold : 0;
    for (int q = 0; q < n; q++)
    {
        struct WcVal *w = &vals[q];
        k.later = n - q - 1;
        wc_value(&k, w, may_heal, budget);
        int best = WcA_None;
        for (int a = WcA_Convert; a < WcA_COUNT; a++)
            if ((w->v[a] > 0.0) && ((best == WcA_None) || (w->v[a] > w->v[best])))
                best = a;
        const int cur = w->act;
        TbBool change = (best != WcA_None) && (best != cur) &&
            ((cur == WcA_None) || (w->v[cur] <= 0.0) || (w->v[best] * 100.0 > w->v[cur] * (double)WC_SWITCH_PCT));
        if (change)
        {
            const struct CreatureControl *cctrl = creature_control_get_from_thing(w->t);
            const char *what = (best == WcA_Convert) ? "a convert" : (best == WcA_Starve) ? "a Skeleton" :
                ((w->conv_part >= w->ghost) && (w->conv_part >= w->vampire)) ? "a convert (a quick break)" :
                (w->ghost >= w->vampire) ? "a Ghost" : "a Vampire's corpse";
            SYNCLOG("Keeper AI: player %d's captive %s index %d (level %d, health %ld/%ld, in its %s): %s, for %s - convert %.1f "
                "(%.0f%% in %.0f turns, %d Heals at level %d%s%s), death under torture %.1f (Ghost %.1f, Vampire %.1f), starving "
                "%.1f (Skeleton)%s", (int)p, thing_model_name(w->t), (int)w->t->index, (int)cctrl->exp_level + 1,
                (long)w->t->health, (long)cctrl->max_health, w->in_torture ? "Torture Chamber" : "Prison", wc_act_names[best],
                what, w->v[WcA_Convert], w->p_conv * 100.0, w->t_conv, w->heals, w->heal_level + 1, (w->heal_note[0] != '\0') ? ": " : "", w->heal_note, w->v[WcA_Death], w->ghost,
                w->vampire, w->v[WcA_Starve], threatened ? " (under attack: quick results first)" : "");
            w->act = (uint8_t)best;
            struct WcMem *m = wc_memory(p, w->t, true);
            if (m != NULL)
                m->act = w->act;
        }
        if (w->act == WcA_Death)
            k.deaths_planned++;
        else if (w->act == WcA_Starve)
            k.starves_planned++;
        if ((best == WcA_None) && (w->act == WcA_None))
        {
            /* nothing to gain: logged once, it stays where it is */
            struct WcMem *m = wc_memory(p, w->t, true);
            if ((m != NULL) && !m->noted)
            {
                m->noted = 1;
                int gk = 0, go = 0, sk = 0, so = 0;
                world_risen_state(p, WRis_Ghost, (k.torture_kind > 0) ? get_room_create_creature_model(k.torture_kind) : 0, &gk, &go);
                world_risen_state(p, WRis_Skeleton, (k.prison_kind > 0) ? get_room_create_creature_model(k.prison_kind) : 0, &sk, &so);
                SYNCLOG("Keeper AI: player %d's captive %s index %d: nothing to gain, it stays where it is (%s; Ghosts %d of %d, "
                    "Skeletons %d of %d, %s%s)", (int)p, thing_model_name(w->t), (int)w->t->index,
                    (w->heal_note[0] != '\0') ? w->heal_note : "Heal", go, k.cap, so, k.cap,
                    (k.grave_kind > 0) ? "a Graveyard" : "no Graveyard", k.below_limit ? "" : ", at the creature limit");
            }
        }
        if (w->act == WcA_Convert)
            budget -= (long)w->heals * w->heal_price;
        if (budget < 0)
            budget = 0;
    }
    /* Heal: a victim to convert whose health would not last the next torture loss and a half */
    long gold = (may_heal && (spare_gold > 0)) ? spare_gold : 0;
    for (int q = 0; (q < n) && (gold > 0); q++)
    {
        struct WcVal *w = &vals[q];
        if (!w->in_torture || (w->act != WcA_Convert) || (w->heals <= 0))
            continue;
        const struct CreatureControl *cctrl = creature_control_get_from_thing(w->t);
        const long loss = max(1L, (long)compute_creature_max_health(game.conf.rules[p].health.torture_health_loss, cctrl->exp_level));
        if ((w->t->health > loss + loss / 2) || (w->heal_price > gold))
            continue;
        if (!computer_able_to_use_power(comp, PwrK_HEALCRTR, w->heal_level, 1))
            continue;
        const long before = (long)w->t->health;
        if (magic_use_available_power_on_thing(p, PwrK_HEALCRTR, w->heal_level, w->t->mappos.x.stl.num, w->t->mappos.y.stl.num,
                (struct Thing *)w->t, PwMod_Default) == Lb_SUCCESS)
        {
            gold -= w->heal_price;
            SYNCLOG("Keeper AI: player %d heals its torture victim %s index %d to convert it: health %ld -> %ld (level %d Heal, %ld "
                "gold)", (int)p, thing_model_name(w->t), (int)w->t->index, before, (long)w->t->health, w->heal_level + 1,
                w->heal_price);
        }
    }
    /* carrying, one a thought: to the Torture Chamber (only one with a place) or back to the Prison */
    if (is_task_in_progress_using_hand(comp) || is_task_in_progress(comp, CTT_MoveCreatureToPos) ||
        !computer_able_to_use_power(comp, PwrK_HAND, 1, 1))
        return;
    int pick = -1;
    struct Room *to = NULL;
    CrtrStateId state = CrSt_Unused;
    struct Room *torture_room = (k.torture_kind > 0) ? find_room_of_role_with_spare_capacity(p, RoRoF_Torture, 1) : INVALID_ROOM;
    struct Room *prison_room = (k.prison_kind > 0) ? find_room_of_role_with_spare_capacity(p, RoRoF_Prison, 1) : INVALID_ROOM;
    for (int q = 0; q < n; q++)
    {
        const struct WcVal *w = &vals[q];
        if (!can_thing_be_picked_up_by_player(w->t, p))
            continue;
        if (w->in_prison && ((w->act == WcA_Convert) || (w->act == WcA_Death)) && !room_is_invalid(torture_room))
        {
            if ((pick < 0) || (w->v[w->act] > vals[pick].v[vals[pick].act]))
            {
                pick = q;
                to = torture_room;
                state = CrSt_Torturing;
            }
        } else if (w->in_torture && (w->act == WcA_Starve) && !room_is_invalid(prison_room))
        {
            if ((pick < 0) || (w->v[w->act] > vals[pick].v[vals[pick].act]))
            {
                pick = q;
                to = prison_room;
                state = CrSt_CreatureInPrison;
            }
        }
    }
    if ((pick >= 0) && create_task_move_creature_to_subtile(comp, (struct Thing *)vals[pick].t, to->central_stl_x,
            to->central_stl_y, state))
        SYNCLOG("Keeper AI: player %d carries its captive %s index %d to its %s (%s)", (int)p, thing_model_name(vals[pick].t),
            (int)vals[pick].t->index, (state == CrSt_Torturing) ? "Torture Chamber" : "Prison", wc_act_names[vals[pick].act]);
}

/******************************************************************************/
/* Test switch KFX_WORLD_CAPTEST=T: T turns after the first world turn, the first computer keeper with a Prison (or
   KFX_WORLD_CAPTEST_PLAYER) gets prisoners at 1 health in it, KFX_WORLD_CAPTEST_SET ("DWARFA:5,THIEF:4": kind and level;
   heroes), KFX_WORLD_CAPTEST_GOLD more gold, KFX_WORLD_CAPTEST_HEAL=1 the Heal spell, and KFX_WORLD_CAPTEST_CLEAR
   ("GHOST,SKELETON,VAMPIRE") loses the creatures of those kinds it has (their limits open). */
void world_captives_test_turn(void)
{
    static long at = -2;
    static GameTurn first = 0;
    if (at == -2)
    {
        const char *v = getenv("KFX_WORLD_CAPTEST");
        at = (v != NULL) ? atol(v) : -1;
    }
    if ((at < 0) || !world_endless_active())
        return;
    if (first == 0)
        first = game.play_gameturn;
    if (game.play_gameturn != first + (GameTurn)at)
        return;
    at = -1;
    PlayerNumber p = -1;
    const char *pv = getenv("KFX_WORLD_CAPTEST_PLAYER");
    struct Room *prison = INVALID_ROOM;
    for (PlayerNumber q = 0; q < PLAYERS_COUNT; q++)
    {
        if ((pv != NULL) ? (q != (PlayerNumber)atoi(pv)) : !world_keeper_of_player(q, NULL))
            continue;
        struct Room *r = find_room_of_role_with_spare_capacity(q, RoRoF_Prison, 1);
        if (!room_is_invalid(r))
        {
            p = q;
            prison = r;
            break;
        }
    }
    if (p < 0)
    {
        SYNCLOG("Captive test: no computer keeper with a Prison with a place");
        return;
    }
    struct Dungeon *dungeon = get_players_num_dungeon(p);
    const char *gv = getenv("KFX_WORLD_CAPTEST_GOLD");
    if (gv != NULL)
        player_add_offmap_gold(p, atol(gv));
    const char *hv = getenv("KFX_WORLD_CAPTEST_HEAL");
    if (hv != NULL) /* 1: all get Heal, 0: none has it (computer keepers copy the nearest human's spells) */
        for (PlayerNumber q = 0; q < PLAYERS_COUNT; q++)
            if (player_exists(get_player(q)) && !dungeon_invalid(get_players_num_dungeon(q)))
                set_power_available(q, PwrK_HEALCRTR, atoi(hv) ? 1 : 0, atoi(hv) ? 1 : 0);
    const char *yv = getenv("KFX_WORLD_CAPTEST_GRAVE");
    const RoomKind grave = (RoomKind)get_id(room_desc, "GRAVEYARD");
    const struct Thing *heart = find_players_dungeon_heart(p);
    if ((yv != NULL) && (atoi(yv) != 0) && (grave > 0) && thing_exists(heart))
    {
        /* a 3x3 Graveyard on its own claimed floor, the nearest block of nine to its Heart */
        const MapSlabCoord hx = subtile_slab(heart->mappos.x.stl.num), hy = subtile_slab(heart->mappos.y.stl.num);
        TbBool built = false;
        for (int r = 3; (r <= 30) && !built; r++)
            for (int dy = -r; (dy <= r) && !built; dy++)
                for (int dx = -r; (dx <= r) && !built; dx++)
                {
                    if ((abs(dx) != r) && (abs(dy) != r))
                        continue;
                    TbBool ok = true;
                    for (int y = 0; (y < 3) && ok; y++)
                        for (int x = 0; (x < 3) && ok; x++)
                        {
                            const MapSlabCoord ax = hx + dx + x, ay = hy + dy + y;
                            if ((ax < 1) || (ay < 1) || (ax >= game.map_tiles_x - 1) || (ay >= game.map_tiles_y - 1))
                            {
                                ok = false;
                                break;
                            }
                            const struct SlabMap *slb = get_slabmap_block(ax, ay);
                            ok = !slabmap_block_invalid(slb) && (slb->kind == SlbT_CLAIMED) && (slabmap_owner(slb) == p) &&
                                (slb->room_index == 0);
                        }
                    if (!ok)
                        continue;
                    for (int y = 0; y < 3; y++)
                        for (int x = 0; x < 3; x++)
                            replace_slab_from_script(hx + dx + x, hy + dy + y, get_room_kind_stats(grave)->assigned_slab);
                    built = true;
                    SYNCLOG("Captive test: player %d gets a Graveyard at engine slab (%d,%d)", (int)p, (int)(hx + dx), (int)(hy + dy));
                }
        if (!built)
            SYNCLOG("Captive test: no room for a Graveyard near player %d's Heart", (int)p);
    }
    const char *cv = getenv("KFX_WORLD_CAPTEST_CLEAR");
    if (cv != NULL)
    {
        char buf[128];
        snprintf(buf, sizeof(buf), "%s", cv);
        for (char *tok = strtok(buf, ","); tok != NULL; tok = strtok(NULL, ","))
        {
            const long model = get_id(creature_desc, tok);
            if (model <= 0)
                continue;
            int lost = 0;
            long guard = 0;
            for (ThingIndex i = dungeon->creatr_list_start; (i > 0) && (guard++ < CREATURES_COUNT);)
            {
                struct Thing *t = thing_get(i);
                struct CreatureControl *cctrl = creature_control_get_from_thing(t);
                if (thing_is_invalid(t) || creature_control_invalid(cctrl))
                    break;
                i = cctrl->players_next_creature_idx;
                if (t->model == model)
                {
                    kill_creature(t, INVALID_THING, -1, CrDed_NoEffects);
                    lost++;
                }
            }
            SYNCLOG("Captive test: player %d loses its %d %s", (int)p, lost, tok);
        }
    }
    const char *sv = getenv("KFX_WORLD_CAPTEST_SET");
    char set[256];
    snprintf(set, sizeof(set), "%s", (sv != NULL) ? sv : "DWARFA:5,THIEF:4,TUNNELLER:6,FLY:5");
    SlabCodedCoords sn = prison->slabs_list;
    for (char *tok = strtok(set, ","); tok != NULL; tok = strtok(NULL, ","))
    {
        char *colon = strchr(tok, ':');
        const int level = (colon != NULL) ? atoi(colon + 1) : 1;
        if (colon != NULL)
            *colon = '\0';
        const long model = get_id(creature_desc, tok);
        if ((model <= 0) || (sn == 0))
            continue;
        struct Coord3d pos;
        pos.x.val = subtile_coord_center(slab_subtile_center(slb_num_decode_x(sn)));
        pos.y.val = subtile_coord_center(slab_subtile_center(slb_num_decode_y(sn)));
        pos.z.val = 0;
        sn = get_next_slab_number_in_room(sn);
        struct Thing *t = create_creature(&pos, model, PLAYER_GOOD);
        if (thing_is_invalid(t))
            continue;
        init_creature_level(t, max(0, level - 1));
        t->health = 1;
        pos.z.val = get_thing_height_at(t, &pos);
        move_thing_in_map(t, &pos);
        const short ok = creature_arrived_at_prison(t);
        SYNCLOG("Captive test: player %d's prisoner %s index %d (level %d)%s", (int)p, thing_model_name(t), (int)t->index, level,
            ok ? "" : ": not held");
    }
    SYNCLOG("Captive test: player %d has %ld gold, Heal %s", (int)p, (long)dungeon->total_money_owned,
        is_power_available(p, PwrK_HEALCRTR) ? "yes" : "no");
}

TbBool world_captives_owned(PlayerNumber p)
{
    if ((p < 0) || (p >= PLAYERS_MAX) || !world_endless_active() || (wc_last[p] == 0))
        return false;
    return (game.play_gameturn >= wc_last[p]) && ((GameTurnDelta)(game.play_gameturn - wc_last[p]) < WC_OWNED_TURNS);
}

void world_captives_reset(void)
{
    memset(wc_mem, 0, sizeof(wc_mem));
    memset(wc_last, 0, sizeof(wc_last));
    memset(wc_threat_until, 0, sizeof(wc_threat_until));
}
