/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file room_entrance.c
 *     Entrance maintain functions.
 * @par Purpose:
 *     Functions to create and use entrances.
 * @par Comment:
 *     None.
 * @author   Tomasz Lis
 * @date     07 Apr 2011 - 19 Nov 2012
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "room_entrance.h"
#include "keeperfx.hpp"
#include "globals.h"
#include "bflib_basics.h"
#include "bflib_math.h"
#include "room_data.h"
#include "room_lair.h"
#include "player_data.h"
#include "dungeon_data.h"
#include "dungeon_stats.h"
#include "player_utils.h"
#include "thing_data.h"
#include "thing_navigate.h"
#include "creature_states.h"
#include "config_creature.h"
#include "config_terrain.h"
#include "gui_soundmsgs.h"
#include "game_legacy.h"
#include "world_misdeeds.h"
#include "world_keepsake.h"
#include "world_rivals.h"
#include "world_pools.h"
#include "world_seasons.h"
#include "world_seek.h"
#include "world_stream.h"
#include "world_torture.h"
#include "world_pentagram_hooks.h"
#include "world_undead.h"
#include "world_game_rules.h"
#include "world_progress.h"
#include "creature_control.h"
#include "thing_creature.h"
#include "power_hand.h"
#include "world_risen.h"
#include "net_state.h"
#include "post_inc.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/******************************************************************************/
/******************************************************************************/
#ifdef __cplusplus
}
#endif
/******************************************************************************/
struct Thing *create_creature_at_entrance(struct Room * room, ThingModel crkind)
{
    /* Direct Portal arrivals (including rival reinforcements) bypass the generation timer. */
    if (!world_can_recruit(room->owner))
        return INVALID_THING;
    struct Coord3d pos;
    pos.x.val = subtile_coord_center(room->central_stl_x);
    pos.y.val = subtile_coord_center(room->central_stl_y);
    pos.z.val = get_floor_height_at(&pos);
    struct Thing* creatng = create_creature(&pos, crkind, room->owner);
    if (thing_is_invalid(creatng)) {
        ERRORLOG("Cannot create creature %s for player %d entrance",creature_code_name(crkind),(int)room->owner);
        return INVALID_THING;
    }
    struct Dungeon* dungeon = get_dungeon(room->owner);
    if (!dungeon_invalid(dungeon))
    {
        if (dungeon->creature_entrance_level > 0)
        {
            set_creature_level(creatng, dungeon->creature_entrance_level);
        }
    }
    world_keepsake_equip_enemy(creatng, 0);
    mark_creature_joined_dungeon(creatng);
    world_misdeeds_attracted(creatng); /* endless: Bad Blood */
    world_pentagram_portal_arrival(creatng); /* endless: Legion, Patron of the Damned */
    if (room->owner != game.neutral_player_num)
    {
        dungeon->lvstats.creatures_attracted++;
    }
    struct Thing* heartng = get_player_soul_container(room->owner);
    TRACE_THING(heartng);
    if (thing_exists(heartng))
    {
        if (setup_person_move_to_position(creatng, heartng->mappos.x.stl.num, heartng->mappos.y.stl.num, 0)) {
            creatng->continue_state = CrSt_CreaturePresentToDungeonHeart;
        } else {
            heartng = INVALID_THING;
        }
    }
    if (!thing_exists(heartng))
    {
        set_start_state(creatng);
    }
    return creatng;
}

/* Endless world: Undead recruitment shares the Portal clock and population
 * limit, but does not draw from the script's living creature pool. */
static int grave_recruit(ThingModel model)
{
    const char *name = creature_code_name(model);
    for (int i = 0; i < Ur_Count; ++i)
    {
        const struct WgrItemInfo *it = world_faction_item(true, world_undead_rule(i));
        if (it && !strcmp(name, it->name)) return i;
    }
    return -1;
}

/* Energy from a level 1 corpse is 10, +2 per level up to level 11.
 * One affinity doubles that share. Each arrival adds 25% of its base
 * price, up to four times base. Keep overflow, even while queued. */
static int grave_cost(int i, int raised)
{
    static const int base[Ur_Count] = {
        [Ur_Zombie] = 20, [Ur_Lich] = 80, [Ur_Wight] = 40,
        [Ur_Vampire] = 100, [Ur_Skeleton] = 20, [Ur_Lord] = 200
    };
    return base[i] * (4 + min(raised, 12)) / 4;
}

static int grave_affinity(ThingModel model)
{
    static const struct { const char *name; int recruit; } kinds[] = {
        {"ORC",Ur_Zombie}, {"BILE_DEMON",Ur_Zombie}, {"GIANT",Ur_Zombie}, {"BARBARIAN",Ur_Zombie},
        {"ARCHER",Ur_Skeleton}, {"THIEF",Ur_Skeleton}, {"TUNNELLER",Ur_Skeleton}, {"DWARFA",Ur_Skeleton},
        {"KNIGHT",Ur_Wight}, {"SAMURAI",Ur_Wight}, {"TROLL",Ur_Wight},
        {"WIZARD",Ur_Lich}, {"WITCH",Ur_Lich}, {"SORCEROR",Ur_Lich}, {"TIME_MAGE",Ur_Lich}, {"DRUID",Ur_Lich},
        {"MONK",Ur_Vampire}, {"FAIRY",Ur_Vampire}, {"DARK_MISTRESS",Ur_Vampire},
        {"AVATAR",Ur_Lord}, {"HORNY",Ur_Lord}, {"DRAGON",Ur_Lord}
    };
    const char *name = creature_code_name(model);
    for (size_t k = 0; k < sizeof(kinds)/sizeof(kinds[0]); ++k)
        if (!strcmp(name, kinds[k].name)) return kinds[k].recruit;
    return -1;
}

static enum GraveGate grave_gate(const struct Dungeon *d, int i, ThingModel model)
{
    const PlayerNumber p = d->owner;
    if (!model || !world_rules_item_on(world_undead_rule(i))) return Gr_Disabled;
    if (!d->creature_allowed[model]) return Gr_Circle;
    if (!get_room_slabs_count(p, RoK_GRAVEYARD)) return Gr_Graveyard;
    if ((i == Ur_Shadow || i == Ur_Zombie) && !get_room_slabs_count(p, RoK_TREASURE)) return Gr_Treasury;
    if (i == Ur_Zombie && !get_room_slabs_count(p, RoK_TRAINING)) return Gr_Training;
    if (i == Ur_Lich && get_room_slabs_count(p, RoK_LIBRARY) < 9) return Gr_Library;
    if (i == Ur_Wight && !get_room_slabs_count(p, RoK_WORKSHOP)) return Gr_Workshop;
    if (i == Ur_Lord && !get_room_slabs_count(p, RoK_TEMPLE)) return Gr_Temple;
    if (i == Ur_Vampire || i == Ur_Skeleton)
    {
        const int limit = world_rules_risen_cap(i == Ur_Vampire ? WRis_Vampire : WRis_Skeleton);
        if (limit >= 0 && d->owned_creatures_of_model[model] >= limit) return Gr_Limit;
    }
    return Gr_Open;
}

struct GraveStatus grave_status(const struct Dungeon *d, int i)
{
    struct GraveStatus s = { .gate = Gr_Disabled };
    if (dungeon_invalid(d) || !world_undead_player(d->owner) || i < 0 || i >= Ur_Count) return s;
    const struct WgrItemInfo *it = world_faction_item(true, world_undead_rule(i));
    const long model = get_id(creature_desc, it->name);
    if (model <= 0 || model >= game.conf.crtr_conf.model_count) return s;
    const struct GraveAttraction *bar = &game.grave_attraction[d->owner][i];
    s.model = model;
    s.gate = grave_gate(d,i,model);
    s.energy = bar->energy;
    s.cost = grave_cost(i,bar->raised);
    s.order = bar->order;
    s.wage = 2 * creature_stats_get(model)->pay;
    return s;
}

/* Queue each kind once. Blocked entries keep their place without holding
 * up others. A second fully charged copy goes to the back. */
static void grave_enqueue(struct GraveAttraction *bars, int i)
{
    if (bars[i].order || bars[i].energy < grave_cost(i,bars[i].raised)) return;
    int tail = 0;
    for (int k = Ur_Zombie; k < Ur_Count; ++k)
        tail = max(tail, bars[k].order);
    bars[i].order = tail + 1;
}

static int grave_share(PlayerNumber p,const struct Thing *corpse,int i,int affinity)
{
    const int value=10+2*min(10,(int)corpse->corpse.exp_level);
    return value*(1+(i==affinity))+(i==Ur_Vampire ? world_room_bonus(p,WRB_GraveyardCorpses) : 0);
}

void grave_harvest(PlayerNumber owner, const struct Thing *corpse)
{
    if (!world_undead_player(owner) || netstate_is_client() || !players_are_enemies(owner, corpse->owner)) return; /* mp: server */
    const struct Dungeon *d = get_dungeon(owner);
    if (dungeon_invalid(d)) return;
    const int affinity = grave_affinity(corpse->model);
    struct GraveAttraction *bars = game.grave_attraction[owner];
    for (int i = Ur_Zombie; i < Ur_Count; ++i)
    {
        if (grave_status(d,i).gate != Gr_Open) continue;
        bars[i].energy = min(65535, bars[i].energy + grave_share(owner,corpse,i,affinity));
        grave_enqueue(bars,i);
    }
}

static void grave_arrived(PlayerNumber p, int i)
{
    if (i < Ur_Zombie || netstate_is_client()) return; /* mp: server */
    struct GraveAttraction *bars = game.grave_attraction[p];
    struct GraveAttraction *b = &bars[i];
    b->energy -= grave_cost(i,b->raised);
    if (b->raised < 12) ++b->raised;
    for (int k = Ur_Zombie; k < Ur_Count; ++k)
        if (bars[k].order > b->order) --bars[k].order;
    b->order = 0;
    grave_enqueue(bars,i);
}

static TbBool grave_eligible(const struct Dungeon *d, int i, ThingModel model)
{
    if (i < 0 || grave_gate(d,i,model) != Gr_Open) return false;
    const struct GraveAttraction *b = &game.grave_attraction[d->owner][i];
    return b->energy >= grave_cost(i,b->raised);
}

/* The server keeps souls in death order. The target uses the stable recruit index,
 * never a mod-dependent creature number. A Monk can take either of two forms. */
enum { Soul_Monk = Ur_Count };
struct GraveSoul {
    uint8_t form;
    char name[CREATURE_NAME_MAX];
};
static struct {
    uint8_t count;
    struct GraveSoul list[UINT8_MAX];
} souls[PLAYERS_MAX];

static int soul_form(ThingModel model)
{
    static const struct { const char *name; int form; } kinds[] = {
        {"DWARFA",Ur_Wisp}, {"IMP",Ur_Wisp}, {"BUG",Ur_Wisp}, {"FLY",Ur_Wisp},
        {"THIEF",Ur_Shadow}, {"DEMONSPAWN",Ur_Shadow}, {"SPIDER",Ur_Shadow},
        {"ARCHER",Ur_Lich}, {"SORCEROR",Ur_Lich}, {"TROLL",Ur_Lich},
        {"GIANT",Ur_Skeleton}, {"BILE_DEMON",Ur_Skeleton}, {"BARBARIAN",Ur_Skeleton}, {"HELL_HOUND",Ur_Skeleton},
        {"ORC",Ur_Wight}, {"DRAGON",Ur_Wight}, {"MONK",Soul_Monk},
        {"WIZARD",Ur_Vampire}, {"KNIGHT",Ur_Vampire}, {"FAIRY",Ur_Vampire},
        {"WITCH",Ur_Lord}, {"SAMURAI",Ur_Lord}, {"DARK_MISTRESS",Ur_Lord}, {"TENTACLE",Ur_Lord}
    };
    const char *name = creature_code_name(model);
    for (size_t k = 0; k < sizeof(kinds)/sizeof(kinds[0]); ++k)
        if (!strcmp(name, kinds[k].name)) return kinds[k].form;
    return -1;
}

TbBool grave_claim_soul(const struct Thing *dying)
{
    const PlayerNumber p = dying->owner;
    if (!world_undead_player(p) || netstate_is_client() || souls[p].count == UINT8_MAX) return false; /* mp: server */
    const int form = soul_form(dying->model);
    if (form < 0) return false;
    const struct CreatureControl *cc = creature_control_get_from_thing(dying);
    if (creature_control_invalid(cc) || cc->unsummon_turn) return false;
    const struct Dungeon *d = get_dungeon(p);
    /* A disabled or missing model can never arrive. Leave normal remains instead. */
    if (form == Soul_Monk ? (grave_status(d, Ur_Vampire).gate == Gr_Disabled &&
                             grave_status(d, Ur_Wight).gate == Gr_Disabled)
                          : grave_status(d, form).gate == Gr_Disabled) return false;
    struct GraveSoul *s = &souls[p].list[souls[p].count++];
    memset(s, 0, sizeof(*s));
    s->form = form;
    snprintf(s->name, sizeof(s->name), "%s", cc->creature_name);
    return true;
}

void grave_souls_reset(PlayerNumber p)
{
    if (p == PLAYER_NONE) memset(souls, 0, sizeof(souls));
    else if (p >= 0 && p < PLAYERS_MAX) souls[p].count = 0;
}

/* Optional AMX1 suffix after the old G bars. A NULL buffer only measures. */
size_t grave_souls_save(uint8_t *buf)
{
    size_t n = 2;
    if (buf) { buf[0] = 'S'; buf[1] = PLAYERS_COUNT; }
    for (int p = 0; p < PLAYERS_COUNT; ++p)
    {
        const size_t bytes = souls[p].count * sizeof(struct GraveSoul);
        if (buf)
        {
            buf[n] = souls[p].count;
            memcpy(buf + n + 1, souls[p].list, bytes);
        }
        n += 1 + bytes;
    }
    return n;
}

TbBool grave_souls_load(const uint8_t *buf, size_t len)
{
    if (!len || buf[0] != 'S') return true;
    if (len < 2 || buf[1] > PLAYERS_MAX) return false;
    size_t n = 2;
    for (int p = 0; p < buf[1]; ++p)
    {
        if (n >= len) return false;
        const int count = buf[n++];
        const size_t bytes = count * sizeof(struct GraveSoul);
        if (bytes > len - n) return false;
        for (int j = 0; j < count; ++j)
        {
            const struct GraveSoul *s = &souls[p].list[j];
            memcpy(&souls[p].list[j], buf + n, sizeof(*s));
            if (s->form > Soul_Monk || s->form == Ur_Zombie || s->name[sizeof(s->name)-1]) return false;
            n += sizeof(*s);
        }
        souls[p].count = count;
    }
    return true;
}

static TbBool first_wisp(const struct Dungeon *d)
{
    if (d->lvstats.creatures_attracted != 0 || !world_undead_player(d->owner)) return false;
    const long model = get_id(creature_desc, "WILL_O_WISP");
    return model > 0 && grave_eligible(d, Ur_Wisp, model);
}

TbBool generation_due_for_dungeon(struct Dungeon * dungeon)
{
    if (!creature_count_below_map_limit(0))
    {
        SYNCDBG(9, "At map limit");
        return false;
    }

    if ( (game.armageddon_cast_turn == 0) || (game.conf.rules[game.armageddon_caster_idx].magic.armageddon_count_down + game.armageddon_cast_turn > get_gameturn()) )
    {
        if (dungeon->turns_between_entrance_generation != -1 && first_wisp(dungeon))
            return true;
        if ( (dungeon->turns_between_entrance_generation != -1) &&
             (get_gameturn() - dungeon->last_entrance_generation_gameturn >=
              world_pentagram_portal_wait(dungeon->owner, world_misdeeds_entrance_wait(dungeon->owner, dungeon->turns_between_entrance_generation
                * (100 + world_season_portal_pct(dungeon->owner)) / 100))) ) { /* endless: the Long Night, then Alumni, then Gatekeeper */
            SYNCDBG(9,"Due confirmed");
            return true;
        }
    }
    SYNCDBG(9,"Due negative");
    return false;
}

TbBool generation_available_to_dungeon(const struct Dungeon * dungeon)
{
    SYNCDBG(9,"Starting");
    if (world_undead_player(dungeon->owner) ? !get_room_slabs_count(dungeon->owner, RoK_GRAVEYARD) :
        !dungeon_has_room_of_role(dungeon, RoRoF_CrPoolSpawn))
        return false;
    if (((game.conf.rules[game.armageddon_caster_idx].magic.armageddon_count_down + game.armageddon_cast_turn) > get_gameturn()) && (game.armageddon_cast_turn > 0)) //No new creatures during armageddon
        return false;
    if (world_mode_active())
        return !world_dormant(dungeon->owner) && world_can_recruit(dungeon->owner);
    return ((long)dungeon->num_active_creatrs < (long)dungeon->max_creatures_attracted);
}

long calculate_attractive_room_quantity(RoomKind room_kind, PlayerNumber plyr_idx, int crmodel)
{
    struct Dungeon* dungeon = get_dungeon(plyr_idx);
    long slabs_count = get_room_slabs_count(plyr_idx, room_kind);
    long used_fraction;
    switch (room_kind)
    {
    case RoK_LAIR:
        // Add one attractiveness per 2 unused slabs in the room
        used_fraction = get_room_kind_used_capacity_fraction(plyr_idx, room_kind);
        return (slabs_count * (256-used_fraction)) / 256 / 2 - (long)dungeon->owned_creatures_of_model[crmodel];
    case RoK_DUNGHEART:
    case RoK_BRIDGE:
        // Add one attractiveness per 9 slabs of such room
        return slabs_count / 9 - (long)dungeon->owned_creatures_of_model[crmodel];
    case RoK_ENTRANCE:
    case RoK_LIBRARY:
    case RoK_PRISON:
    case RoK_TORTURE:
    case RoK_TRAINING:
    case RoK_SCAVENGER:
    case RoK_TEMPLE:
    case RoK_GRAVEYARD:
    case RoK_BARRACKS:
    case RoK_GUARDPOST:
        // Add one attractiveness per 3 slabs of such room
        return slabs_count / 3 - (long)dungeon->owned_creatures_of_model[crmodel];
    case RoK_WORKSHOP:
    case RoK_GARDEN:
        // Add one attractiveness per 4 slabs of such room
        return slabs_count / 4 - (long)dungeon->owned_creatures_of_model[crmodel];
    case RoK_TREASURE:
        // Add one attractiveness per 3 used slabs in the room
        used_fraction = get_room_kind_used_capacity_fraction(plyr_idx, room_kind);
        return (slabs_count * used_fraction) / 256 / 3;
    case RoK_NONE:
    default:
        return 0;
    }
}

static long calculate_excess_attraction_for_creature(ThingModel crmodel, PlayerNumber plyr_idx)
{
    SYNCDBG(11, "Starting");

    struct CreatureModelConfig* stats = creature_stats_get(crmodel);
    long excess_attraction = 0;
    for (int i = 0; i < ENTRANCE_ROOMS_COUNT; i++)
    {
        RoomKind room_kind = stats->entrance_rooms[i];
        if ((room_kind != RoK_NONE) && (stats->entrance_slabs_req[i] > 0)) {
            // First room adds fully to attraction, second adds only 1/2, third adds 1/3
            excess_attraction += calculate_attractive_room_quantity(room_kind, plyr_idx, crmodel) / (i+1);
        }
    }
    return excess_attraction;
}

long count_player_available_creatures_of_model(PlayerNumber plyr_idx, ThingModel crmodel)
{
    struct Dungeon *dungeon = get_dungeon(plyr_idx);
    long count = 0;
    for (ThingModel i = 0; i < CREATURE_TYPES_MAX; i++)
    {
        if (!creature_model_matches_model(i, plyr_idx, crmodel))
            continue;

        if (creature_will_generate_for_dungeon(dungeon, i))
        {
            count+= creature_pool_count(dungeon->owner, i);
        }
    }
    return min(count, dungeon->max_creatures_attracted - (long)dungeon->num_active_creatrs);
}

TbBool creature_will_generate_for_dungeon(const struct Dungeon * dungeon, ThingModel crmodel)
{
    SYNCDBG(11, "Starting for creature model %s", creature_code_name(crmodel));

    if (world_mode_active() && (world_seek_model(crmodel) || crmodel==get_id(creature_desc,"LIONHEART")))
        return false; /* Only the hidden fortress libraries supply them. */
    if (world_undead_player(dungeon->owner))
        return grave_eligible(dungeon, grave_recruit(crmodel), crmodel);
    if (creature_pool_count(dungeon->owner, crmodel) <= 0) {
        SYNCDBG(11, "The %s is not in pool", creature_code_name(crmodel));
        return false;
    }

    if (!world_rivals_may_attract(dungeon->owner, crmodel))
        return false; /* endless: a rival pair's keeper has two Dragons at most */
    // Not allowed creatures can never be attracted
    if (!dungeon->creature_allowed[crmodel]) {
        SYNCDBG(11, "The %s is not allowed for player %d", creature_code_name(crmodel),(int)dungeon->owner);
        return false;
    }

    if (undead_keeper(dungeon->owner))
    {
        RoomKind room = undead_room(crmodel);
        if (room != RoK_NONE)
            return get_room_slabs_count(dungeon->owner, room) > 0;
        if (crmodel != get_id(creature_desc, "VAMPIRE"))
            return false;
    }
    // Enabled creatures don't need additional conditions to be met
    if (dungeon->creature_force_enabled[crmodel] > dungeon->creature_models_joined[crmodel]) {
        SYNCDBG(11, "The %s is forced for player %d", creature_code_name(crmodel),(int)dungeon->owner);
        return true;
    }

    // Typical way is to allow creatures which meet attraction conditions
    struct CreatureModelConfig* stats = creature_stats_get(crmodel);

    // Check if we've got rooms of enough size for attraction
    for (int i = 0; i < ENTRANCE_ROOMS_COUNT; ++i)
    {
        RoomKind room_kind = stats->entrance_rooms[i];

        if (room_kind != RoK_NONE) {
            int slabs_count = get_room_slabs_count(dungeon->owner, room_kind);

            if (slabs_count < stats->entrance_slabs_req[i]) {
                SYNCDBG(11, "The %s needs more %s space for player %d", creature_code_name(crmodel),room_code_name(room_kind),(int)dungeon->owner);
                return false;
            }
        }
    }

    return true;
}

/** The creatures of a kind in the pool a keeper's portals draw from: its own in an endless world, else the world's. */
int32_t creature_pool_count(PlayerNumber plyr_idx, ThingModel crmodel)
{
    const int32_t *own = world_pool_for(plyr_idx);
    return (own != NULL) ? own[crmodel] : game.pool.crtr_kind[crmodel];
}

TbBool remove_creature_from_generate_pool(ThingModel crmodel, PlayerNumber plyr_idx)
{
    int32_t *own = world_pool_for(plyr_idx);
    int32_t *count = (own != NULL) ? &own[crmodel] : &game.pool.crtr_kind[crmodel];
    if (*count > INT32_MIN)
    {
        (*count)--;
        return true;
    }
    WARNLOG("Could not remove creature %s from the creature pool", creature_code_name(crmodel));
    return false;
}

static int calculate_creature_to_generate_for_dungeon(const struct Dungeon * dungeon)
{
    //cumulative frequency
    long crmodel;

    SYNCDBG(9,"Starting");

    long cum_freq = 0;
    long gen_count = 0;
    const TbBool grave = world_undead_player(dungeon->owner);
    if (grave && first_wisp(dungeon)) return get_id(creature_desc, "WILL_O_WISP");
    if (grave)
    {
        int first = 256;
        ThingModel next = 0;
        for (int i = Ur_Zombie; i < Ur_Count; ++i)
        {
            const struct GraveStatus s = grave_status(dungeon,i);
            if (s.gate == Gr_Open && s.order && s.order < first && s.energy >= s.cost && s.wage <= dungeon->total_money_owned)
            {
                first = s.order;
                next = s.model;
            }
        }
        if (next) return next;
    }
    long crtr_freq[CREATURE_TYPES_MAX];
    crtr_freq[0] = 0;
    for (crmodel = 1; crmodel < game.conf.crtr_conf.model_count; crmodel++)
    {
        if (creature_will_generate_for_dungeon(dungeon, crmodel) && (!grave ||
            (grave_recruit(crmodel) < Ur_Zombie && 2 * creature_stats_get(crmodel)->pay <= dungeon->total_money_owned)))
        {
            struct CreatureModelConfig* crconf = creature_stats_get(crmodel);

            gen_count += 1;

            RoomKind room = undead_keeper(dungeon->owner) ? undead_room(crmodel) : RoK_NONE;
            long score = grave ? 10 : room != RoK_NONE ? 10 + calculate_attractive_room_quantity(room, dungeon->owner, crmodel) :
                (long)crconf->entrance_score + calculate_excess_attraction_for_creature(crmodel, dungeon->owner);
            if (score < 1) {
                score = 1;
            }
            cum_freq += score;
            crtr_freq[crmodel] = cum_freq;
        } else
        {
            crtr_freq[crmodel] = 0;
        }
    }

    SYNCDBG(19,"Getting random out of %d creature models",(int)gen_count);
    // Select a creature kind to generate based on score we've got for every kind
    // Scores define a chance of being generated.
    if (gen_count > 0)
    {
        if (cum_freq > 0)
        {
            long rnd = PLAYER_RANDOM(dungeon->owner, cum_freq);

            crmodel = 1;
            while (rnd >= crtr_freq[crmodel])
            {
                crmodel++;
                if (crmodel >= game.conf.crtr_conf.model_count) {
                    ERRORLOG("Internal problem; got outside of cummulative range.");
                    return 0;
                }
            }

            return crmodel;
        } else
        {
            ERRORLOG("Bad configuration; creature available but no scores for randomization.");
        }
    }

    return 0;
}

/* Oldest affordable soul first. A locked form must not block other souls or ordinary recruits. */
static int grave_next_soul(const struct Dungeon *d, ThingModel *model)
{
    const PlayerNumber p = d->owner;
    if (!souls[p].count || first_wisp(d)) return -1;
    ThingModel ready[Ur_Count] = {0};
    for (int i = 0; i < Ur_Count; ++i)
    {
        const struct GraveStatus s = grave_status(d, i);
        if (s.gate == Gr_Open && s.energy >= s.cost && s.wage <= d->total_money_owned)
            ready[i] = s.model;
    }
    for (int j = 0; j < souls[p].count; ++j)
    {
        int form = souls[p].list[j].form;
        if (form == Soul_Monk) form = ready[Ur_Vampire] ? Ur_Vampire : Ur_Wight;
        if (!ready[form]) continue;
        *model = ready[form];
        return j;
    }
    return -1;
}

static TbBool generate_creature_at_random_entrance(struct Dungeon *dungeon, ThingModel crmodel, int soul)
{
    SYNCDBG(9,"Starting");

    const TbBool grave = world_undead_player(dungeon->owner);
    if (grave && !creature_will_generate_for_dungeon(dungeon, crmodel)) return false;
    struct Room* room = grave ? pick_random_room_of_role(dungeon->owner, RoRoF_DeadStorage) : world_spawn_portal(dungeon->owner); /* endless worlds: the keeper's first portal (world_stream.c) */
    if (!grave && room_is_invalid(room))
        room = pick_random_room_of_role(dungeon->owner, RoRoF_CrPoolSpawn);
    if (room_is_invalid(room))
    {
        ERRORLOG("Could not get a random entrance for player %d",(int)dungeon->owner);
        return false;
    }
    struct Thing* creatng = create_creature_at_entrance(room, crmodel);
    if (thing_is_invalid(creatng)) {
        return false;
    }
    if (grave)
    {
        const PlayerNumber p = dungeon->owner;
        grave_arrived(p, grave_recruit(crmodel));
        if (soul >= 0)
        {
            struct GraveSoul *entry = &souls[p].list[soul];
            if (entry->name[0])
                memcpy(creature_control_get_from_thing(creatng)->creature_name, entry->name, sizeof(entry->name));
            --souls[p].count;
            memmove(entry, entry + 1, (souls[p].count - soul) * sizeof(*entry));
        }
    }
    else
        remove_creature_from_generate_pool(crmodel, dungeon->owner);
    return true;
}

/* The final vacancy can wait for one ordinary draw. Never reserve two
 * slots or hold back an affordable raised creature. A missing or stuck
 * carrier cannot renew the wait on the following draw. */
static TbBool grave_in_transit(const struct Dungeon *d)
{
    if (d->num_active_creatrs+1!=min(d->max_creatures_attracted,world_rules_creature_cap())) return false;
    int guard=0;
    for (ThingIndex n=d->digger_list_start;n && guard++<CREATURES_COUNT;)
    {
        const struct Thing *hand=thing_get(n);
        const struct CreatureControl *cc=creature_control_get_from_thing(hand);
        if (creature_control_invalid(cc)) break;
        n=cc->players_next_creature_idx;
        if (!cc->dragtng_idx || thing_is_picked_up(hand) || hand->health<=0) continue;
        const struct Thing *body=thing_get(cc->dragtng_idx);
        if (!thing_exists(body) || !thing_is_dead_creature(body) || body->corpse.laid_to_rest ||
            !players_are_enemies(d->owner,body->owner)) continue;
        const int affinity=grave_affinity(body->model);
        for (int i=Ur_Zombie;i<Ur_Count;++i)
        {
            const struct GraveStatus s=grave_status(d,i);
            if (s.gate==Gr_Open && !s.order && s.wage<=d->total_money_owned &&
                s.energy+grave_share(d->owner,body,i,affinity)>=s.cost) return true;
        }
    }
    return false;
}

void generate_creature_for_dungeon(struct Dungeon * dungeon)
{
    SYNCDBG(9,"Starting");
    ThingModel crmodel = 0;
    const int soul = world_undead_player(dungeon->owner) ? grave_next_soul(dungeon, &crmodel) : -1;
    if (soul < 0) crmodel = calculate_creature_to_generate_for_dungeon(dungeon);
    if (world_undead_player(dungeon->owner))
    {
        const PlayerNumber p=dungeon->owner;
        const TbBool waited=game.grave_deferred[p];
        game.grave_deferred[p]=0;
        if (soul < 0 && !waited && crmodel>0 && grave_recruit(crmodel)<Ur_Zombie && !first_wisp(dungeon) &&
            grave_in_transit(dungeon))
        {
            game.grave_deferred[p]=1;
            SYNCLOG("Graveyard player %d holds the last vacancy for one delivery cycle",(int)p);
            return;
        }
    }

    if (crmodel > 0)
    {
        struct CreatureModelConfig* crconf = creature_stats_get(crmodel);
        const TbBool grave = world_undead_player(dungeon->owner);
        long lair_space = grave ? 1 : calculate_free_lair_space(dungeon);

        // Creature cannot enter dungeon unless player has enough gold
        if ((long)crconf->pay * (grave ? 2 : 1) > dungeon->total_money_owned && !first_wisp(dungeon))
        {
            SYNCDBG(8,"The %s will not come as player %d has less than %d gold",creature_code_name(crmodel),(int)dungeon->owner,(int)crconf->pay);
            output_player_message(dungeon->owner, SMsg_GoldLow, MESSAGE_DURATION_TREASURY);
        }
        else if (lair_space >= 0)
        {
            // Creatures can only enter the dungeon if your Lair has space for them. But one homeless creature is also allowed.
            if (lair_space > 0) {
                SYNCDBG(8,"The %s will come to player %d",creature_code_name(crmodel),(int)dungeon->owner);
            } else {
                SYNCDBG(8,"The %s will come to player %d even though lair is full",creature_code_name(crmodel),(int)dungeon->owner);
            }
            generate_creature_at_random_entrance(dungeon, crmodel, soul);
        }
        else
        {
            // Lair is over capacity
            SYNCDBG(8,"The %s will not come as player %d has lair capacity exceeded",creature_code_name(crmodel),(int)dungeon->owner);
        }
        // Notify player they're out of lair space and play important EvKind_NoMoreLivingSet event for Computer Player.
        if (lair_space <= 0)
        {
            RoomKind rkind = find_first_available_roomkind_with_role(dungeon->owner, RoRoF_LairStorage);
            if (rkind == RoK_NONE) {
                rkind = find_first_roomkind_with_role(RoRoF_LairStorage);
            }
            if (dungeon_has_room_of_role(dungeon, RoRoF_LairStorage)) {
                event_create_event_or_update_nearby_existing_event(0, 0, EvKind_NoMoreLivingSet, dungeon->owner, 0);
                output_room_message(dungeon->owner, rkind, OMsg_RoomTooSmall);
            } else {
                output_room_message(dungeon->owner, rkind, OMsg_RoomNeeded);
            }
        }
    }
    else
    {
        SYNCDBG(9,"There is no creature for player %d",(int)dungeon->owner);
    }
}

void process_entrance_generation(void)
{
    SYNCDBG(8,"Starting");
    TbBool due = false;
    for (long i = 0; i < PLAYERS_COUNT; i++)
    {
        struct PlayerInfo* plyr = get_player(i);
        if (!player_exists(plyr)) {
            continue;
        }
        struct Dungeon* dungeon = get_players_dungeon(plyr);
        if (!dungeon_invalid(dungeon))
        {
            if (generation_due_for_dungeon(dungeon))
            {
                due = true;
                if (is_active_keeper(plyr) && (plyr->victory_state != VicS_LostLevel) )
                {
                    if (generation_available_to_dungeon(dungeon)) {
                        generate_creature_for_dungeon(dungeon);
                    } else if (world_undead_player(i)) game.grave_deferred[i]=0;
                    dungeon->last_entrance_generation_gameturn = get_gameturn();
                    dungeon->portal_scavenge_boost = 0;
                }
            }
        }
    }
    if (due)
    {
        if (game.armageddon_cast_turn == 0)
        {
            update_dungeons_scores();
            update_dungeon_generation_speeds();
        }
    }
}
/******************************************************************************/
TbBool update_creature_pool_state(void)
{
    int i;
    game.pool.is_empty = true;
    for (i=1; i < game.conf.crtr_conf.model_count; i++)
    {
        if (game.pool.crtr_kind[i] > 0)
        { game.pool.is_empty = false; break; }
    }
    return true;
}

void add_creature_to_pool_of(PlayerNumber plyr_idx, ThingModel kind, int32_t amount)
{
    int32_t *own = world_pool_for(plyr_idx);
    if (own == NULL)
    {
        add_creature_to_pool(kind, amount);
        return;
    }
    kind %= game.conf.crtr_conf.model_count;
    const int64_t v = (int64_t)own[kind] + amount;
    own[kind] = (int32_t)((v > INT32_MAX) ? INT32_MAX : ((v < INT32_MIN) ? INT32_MIN : v));
}

void add_creature_to_pool(ThingModel kind, int32_t amount)
{
    kind %= game.conf.crtr_conf.model_count;

    if (amount > 0 && game.pool.crtr_kind[kind] > INT32_MAX - amount)
    {
        game.pool.crtr_kind[kind] = INT32_MAX;
    }
    else if (amount < 0 && game.pool.crtr_kind[kind] < INT32_MIN - amount)
    {
        game.pool.crtr_kind[kind] = INT32_MIN;
    }
    else
    {
        game.pool.crtr_kind[kind] += amount;
    }
}

void clear_creature_pool(void)
{
    memset(&game.pool,0,sizeof(struct CreaturePool));
    game.pool.is_empty = true;
}
