/** @file world_undead.c
 * Endless world: a Black castle has a keeper and working creatures, but no building or battle planner.
 */
#include "pre_inc.h"
#include "world_undead.h"
#include <string.h>
#include <stdlib.h>
#include "game_legacy.h"
#include "keeperfx.hpp"
#include "config_creature.h"
#include "config_objects.h"
#include "config_keeperfx.h"
#include "custom_sprites.h"
#include "creature_states_combt.h"
#include "dungeon_data.h"
#include "player_data.h"
#include "player_instances.h"
#include "room_data.h"
#include "slab_data.h"
#include "map_data.h"
#include "engine_camera.h"
#include "replay_rewind.h"
#include "map_columns.h"
#include "map_utils.h"
#include "thing_data.h"
#include "thing_creature.h"
#include "light_data.h"
#include "thing_objects.h"
#include "thing_list.h"
#include "thing_effects.h"
#include "creature_control.h"
#include "creature_jobs.h"
#include "creature_states.h"
#include "thing_navigate.h"
#include "thing_physics.h"
#include "ariadne.h"
#include "bflib_math.h"
#include "thing_stats.h"
#include "world_circles.h"
#include "world_outpost.h"
#include "world_pools.h"
#include "world_progress.h"
#include "world_setpiece.h"
#include "world_stream.h"
#include "world_gen.h"
#include "world_vault.h"
#include "world_boss.h"
#include "world_game_rules.h"
#include "power_hand.h"
#include "post_inc.h"

/* UND1 is indexed by the persistent world keeper, never by a reusable player/thing slot.
 * Save coordinates, not a reference into the currently installed set-piece catalogue. */
struct Castle {
    int64_t x, y;
    struct WardPlan plan;
    uint8_t present, lord;
    uint8_t hp[UD_POINTS];
    uint8_t found_level; /* formerly reserved in UND1 */
    uint16_t reserved[UD_POINTS]; /* former shield timers, preserve the UND1 layout */
    uint32_t heart_open; /* permanently released, formerly zero padding in UND1 */
};
static struct Castle castles[256];
static int slots[PLAYERS_MAX]; /* keeper index + 1 */
kfx_rewindable static uint8_t black[PLAYERS_MAX];
static ThingIndex targets[THINGS_COUNT];
static int ntargets;

void undead_track_ward(const struct Thing *t)
{
    if (ntargets<THINGS_COUNT) targets[ntargets++]=t->index;
}

void undead_reset(void)
{
    memset(castles, 0, sizeof(castles));
    memset(slots, 0, sizeof(slots));
    memset(black, 0, sizeof(black));
    ntargets = 0;
}
size_t undead_save_size(void)
{
    size_t n = 0;
    for (int k = 0; k < 256; k++)
        if (castles[k].present) n += 1 + sizeof(struct Castle);
    return n;
}
void undead_save(uint8_t *buf)
{
    for (int k = 0; k < 256; k++)
        if (castles[k].present)
        {
            *buf++ = k;
            memcpy(buf, &castles[k], sizeof(struct Castle));
            buf += sizeof(struct Castle);
        }
}
TbBool undead_load(const uint8_t *buf, size_t len)
{
    undead_reset();
    if (len % (1 + sizeof(struct Castle))) return false;
    while (len)
    {
        struct Castle *a = &castles[*buf++];
        memcpy(a, buf, sizeof(*a));
        if (a->plan.count > UD_POINTS) return false;
        buf += sizeof(*a);
        len -= 1 + sizeof(*a);
    }
    return true;
}
void undead_register(int k, const struct SetPieceKeeper *sk)
{
    struct Castle *a = &castles[k];
    if (a->present) return;
    a->present = 1;
    a->x = sk->origin_x;
    a->y = sk->origin_y;
    a->plan = *sk->undead;
    a->found_level = min(255, world_stronghold_finder_level(sk->heart_x, sk->heart_y,
        sk->bbox_x1, sk->bbox_y1, sk->bbox_x2, sk->bbox_y2));
    memset(a->hp, UD_EYE_HP, sizeof(a->hp));
}
int undead_guard_level(int k, int roll)
{
    const int level = castles[k].found_level + roll - 1;
    return max(1, min(level, creature_max_levels_for_owner(PLAYER_GOOD)));
}

/* The chunk record already stores a 16-bit hero objective. For authored Black defenders
 * it carries the home post instead. The live cache is only read for marked creatures. */
static uint16_t posts[CREATURES_COUNT];
void undead_post_set(struct Thing *t, uint16_t post)
{
    if (t->ccontrol_idx >= CREATURES_COUNT) return;
    posts[t->ccontrol_idx] = post;
    t->flags |= TAF_UndeadPost;
}

uint16_t undead_post(const struct Thing *t)
{
    return (t->flags & TAF_UndeadPost) && t->ccontrol_idx < CREATURES_COUNT ? posts[t->ccontrol_idx] : 0;
}

TbBool undead_patrol(struct Thing *t)
{
    if (!(t->flags & TAF_UndeadPost) || !undead_keeper(t->owner) || !slots[t->owner]) return false;
    const uint16_t post = undead_post(t);
    const struct Castle *a = &castles[slots[t->owner]-1];
    MapSlabCoord sx, sy;
    if (!world_engine_slab(a->x + (post & 127), a->y + ((post >> 7) & 127), &sx, &sy)) return false;
    const MapSubtlCoord x = slab_subtile_center(sx), y = slab_subtile_center(sy);
    struct SlabMap *slb = get_slabmap_block(sx, sy);
    if (slabmap_owner(slb) != t->owner) return false;
    /* These are idle choices. Combat and healing can still interrupt them. */
    if ((get_gameturn() + t->index) % 12 != 0) return true;
    struct Room *room = slab_room_get(sx, sy);
    CreatureJob job = Job_NULL;
    if (room_exists(room) && room->owner == t->owner)
    {
        switch (room->kind)
        {
        case RoK_LIBRARY: job = Job_RESEARCH; break;
        case RoK_TRAINING: job = Job_TRAIN; break;
        case RoK_BARRACKS: job = Job_BARRACK; break;
        case RoK_GUARDPOST: job = Job_GUARD; break;
        default: break;
        }
    }
    if (job && creature_can_do_job_near_position(t, x, y, job, 0) &&
        send_creature_to_job_near_position(t, x, y, job)) return true;

    /* Graveyards and treasuries have no work job. Stay on their floor, likewise
     * when a job is full, finished, refused or temporarily unavailable. */
    for (int attempt = 0; attempt < 5; attempt++)
    {
        MapSubtlCoord tx = x + (int)THING_RANDOM(t, 9) - 4;
        MapSubtlCoord ty = y + (int)THING_RANDOM(t, 9) - 4;
        if (tx < 1 || ty < 1 || tx >= game.map_subtiles_x || ty >= game.map_subtiles_y) continue;
        struct SlabMap *dest = get_slabmap_block(subtile_slab(tx),subtile_slab(ty));
        if (slabmap_owner(dest) != t->owner || dest->kind != slb->kind) continue;
        if (room_exists(room) && subtile_room_get(tx,ty) != room) continue;
        if (setup_person_move_to_position(t, tx, ty, NavRtF_Default))
        {
            t->continue_state = CrSt_CreatureDoingNothing;
            return true;
        }
    }
    /* The post may be isolated behind a newly sealed passage. Keep
     * patrolling reachable ground until the next attempt at the post. */
    if (creature_choose_random_destination_on_valid_adjacent_slab(t))
        t->continue_state = CrSt_CreatureDoingNothing;
    return true;
}

void undead_bind(int k, PlayerNumber p)
{
    black[p] = k >= 0 && castles[k].present;
    slots[p] = black[p] ? k + 1 : 0;
}
TbBool undead_keeper(PlayerNumber p)
{
    return p >= 0 && p < PLAYERS_MAX && black[p] && world_endless_active();
}

/* A living captive can still use the Lair after conversion. Castle
 * garrisons keep their own rules for wages, hunger and rebirth. */
static TbBool undead_model(ThingModel m)
{
    return m > 0 && (undead_room(m) != RoK_NONE || m == get_id(creature_desc,"LICH") ||
        m == get_id(creature_desc,"CRAWLING_HAND") || m == get_id(creature_desc,"VAMPIRE") ||
        m == get_id(creature_desc,"VAMPIRE_LORD"));
}

TbBool undead_player_creature(const struct Thing *thing)
{
    return world_undead_player(thing->owner) && undead_model(thing->model);
}

/* Resolve per cast or lookup. A released castle slot can belong to another faction. */
ThingModel undead_digger(PlayerNumber p, ThingModel configured)
{
    if ((!undead_keeper(p) && !world_undead_player(p)) || configured != get_id(creature_desc,"IMP"))
        return configured;
    const int hand = get_id(creature_desc,"CRAWLING_HAND");
    return hand > 0 ? hand : configured;
}

/* Use the same room and centre as the renderer. The entire footprint is
 * inside the winning 5x5, so movement needs only the local slab lookup. */
static const struct Room *fountain_near(MapSubtlCoord x, MapSubtlCoord y)
{
    if (!world_endless_active()) return NULL;
    const struct SlabMap *slb = get_slabmap_for_subtile(x,y);
    if (slabmap_block_invalid(slb) || slb->kind != SlbT_BLOODY_POOL) return NULL;
    const struct Room *room = room_get(slb->room_index);
    if (!room_exists(room) || abs(x-room->central_stl_x)>4 || abs(y-room->central_stl_y)>4)
        return NULL;
    return bloody_fountain_fits(room,subtile_slab(room->central_stl_x),subtile_slab(room->central_stl_y)) ? room : NULL;
}

TbBool bloody_fountain_at(MapSubtlCoord x, MapSubtlCoord y)
{
    const struct Room *room = fountain_near(x,y);
    if (!room) return false;
    // Block cells cut by the round rim but leave the four corners open.
    return abs(x-room->central_stl_x)<=2 && abs(y-room->central_stl_y)<=2 &&
        abs(x-room->central_stl_x)+abs(y-room->central_stl_y)<4;
}

TbBool bloody_fountain_overlaps(const struct Coord3d *pos, long radius)
{
    const struct Room *room = fountain_near(pos->x.stl.num,pos->y.stl.num);
    if (!room) return false;
    const int dx=pos->x.val-subtile_coord_center(room->central_stl_x);
    const int dy=pos->y.val-subtile_coord_center(room->central_stl_y);
    const int limit=BLOODY_FOUNTAIN_RADIUS+radius;
    return dx*dx+dy*dy < limit*limit;
}

/* Project an inward step onto the rim, retaining tangential motion and
 * gravity. MAX_VELOCITY is one subtile, less than the radius of the bowl. */
void bloody_fountain_clip_move(const struct Thing *thing, struct Coord3d *pos)
{
    const struct Room *room = fountain_near(pos->x.stl.num,pos->y.stl.num);
    if (!room) return;
    const int x=subtile_coord_center(room->central_stl_x);
    const int y=subtile_coord_center(room->central_stl_y);
    const int dx=pos->x.val-x, dy=pos->y.val-y;
    const int limit=BLOODY_FOUNTAIN_RADIUS+thing_nav_sizexy(thing)/2;
    const int length2=dx*dx+dy*dy;
    if (length2>=limit*limit) return;
    const int length=LbSqrL(length2);
    if (length>0) {
        pos->x.val=x+dx*(limit+2)/length;
        pos->y.val=y+dy*(limit+2)/length;
    } else {
        pos->x.val=thing->mappos.x.val;
        pos->y.val=thing->mappos.y.val;
    }
}

TbBool bloody_pool_at(MapSubtlCoord x, MapSubtlCoord y)
{
    if (!world_endless_active()) return false;
    struct SlabMap *slb = get_slabmap_for_subtile(x,y);
    if (slabmap_block_invalid(slb)) return false;
    if (slb->kind == SlbT_BLOODY_POOL) return true;
    if (slb->kind == SlbT_TEMPLE && world_undead_player(slabmap_owner(slb)))
        return subtile_has_sacrificial_on_top(x,y);
    return slb->kind == SlbT_WATER &&
        ((*slab_ext_ptr(get_slab_number(subtile_slab(x),subtile_slab(y)))) & 0x1F) == BLOODY_POOL_SET;
}

TbBool undead_castle_vampire(const struct Thing *t)
{
    return undead_keeper(t->owner) && (t->model == get_id(creature_desc,"VAMPIRE") ||
        t->model == get_id(creature_desc,"VAMPIRE_LORD"));
}

/* Check the slab below, not the water contact flag. An airborne creature
 * has not touched the pool yet. This is independent of its keeper. */
TbBool bloody_pool_blocks_flight(const struct Thing *t)
{
    return t->class_id == TCls_Creature && bloody_pool_at(t->mappos.x.stl.num,t->mappos.y.stl.num) &&
        (t->model == get_id(creature_desc,"VAMPIRE") || t->model == get_id(creature_desc,"VAMPIRE_LORD"));
}

TbBool bloody_pool_protects(const struct Thing *t)
{
    /* Test the actual position, not last turn's movement flags. Aggro,
     * movement and targeting stay enabled even when damage is absorbed. */
    return t->class_id == TCls_Creature && bloody_pool_at(t->mappos.x.stl.num,t->mappos.y.stl.num) &&
        t->model == get_id(creature_desc,"VAMPIRE_LORD") && thing_touching_floor(t);
}

TbBool undead_heart_guarded(const struct Thing *t)
{
    return t->class_id == TCls_Object && (t->flags & TAF_HeartShield) != 0;
}

TbBool water_splash_model(ThingModel model)
{
    return model == TngEffElm_Drip1 || model == TngEffElm_Drip2 || model == TngEffElm_Drip3 ||
        model == TngEffElm_Waterdrop || model == TngEffElm_Splash ||
        (model > 0 && !strcmp(get_effect_element_model_stats(model)->code_name, "EFFECTELEMENT_SAHUAGIN_SPRAY"));
}

/* One world pulse every two seconds, independent of movement, armour,
 * ownership or keeper bonuses. Only creatures actually in the water qualify. */
void bloody_pool_tick(struct Thing *t)
{
    if (!world_endless_active() || (get_gameturn() % (2 * max(1, turns_per_second))) != 0) return;
    t->flags &= ~TAF_BloodyHeal;
    /* A built pool is a sanctuary, distinct from Blackglass water
     * and the Temple. Hovering Wisps can bathe, too. */
    if (get_slabmap_for_subtile(t->mappos.x.stl.num,t->mappos.y.stl.num)->kind == SlbT_BLOODY_POOL)
    {
        const struct Room *r = get_room_thing_is_on(t);
        if (!room_exists(r) || r->owner != t->owner || !undead_player_creature(t) ||
            t->health <= 0 || thing_is_picked_up(t) || creature_is_kept_in_custody(t)) return;
        struct CreatureControl *cc = creature_control_get_from_thing(t);
        if (t->health < cc->max_health)
        {
            t->health += min(100,cc->max_health - t->health);
            t->creature.health_bar_turns = 8;
            t->flags |= TAF_BloodyHeal;
        }
        return;
    }
    if (t->health <= 0 || (!(t->movement_flags & TMvF_IsOnWater) && !thing_touching_floor(t)) ||
        !bloody_pool_at(t->mappos.x.stl.num,t->mappos.y.stl.num)) return;
    const ThingModel m = t->model;
    if (m == get_id(creature_desc,"VAMPIRE") || m == get_id(creature_desc,"VAMPIRE_LORD"))
    {
        struct CreatureControl *cc = creature_control_get_from_thing(t);
        if (t->health < cc->max_health)
        {
            t->health += min(100,cc->max_health - t->health);
            t->creature.health_bar_turns = 8;
            t->flags |= TAF_BloodyHeal;
        }
    }
    else if (!undead_model(m))
        remove_health_from_thing_and_display_health(t,100);
}

TbBool undead_eye(const struct Thing *t)
{
    return t->class_id == TCls_Object && (t->flags & TAF_Eyestalk) != 0;
}
TbBool undead_sealed(const struct Thing *t)
{
    return t->class_id == TCls_Door && (t->flags & TAF_Sealed) != 0;
}
RoomKind undead_room(ThingModel m)
{
    if (m <= 0) return RoK_NONE;
    if (m == get_id(creature_desc, "GHOST")) return RoK_LIBRARY;
    if (m == get_id(creature_desc, "SKELETON")) return RoK_TRAINING;
    if (m == get_id(creature_desc, "WIGHT")) return RoK_WORKSHOP;
    if (m == get_id(creature_desc, "WILL_O_WISP")) return RoK_LAIR;
    if (m == get_id(creature_desc, "ZOMBIE") || m == get_id(creature_desc, "SHADOW")) return RoK_LAIR;
    return RoK_NONE;
}
/* Older saves can contain either the original glow or a full-sized light
 * from a Hand drop. Leave held creatures without a light until dropped. */
void restore_wisp_lights(void)
{
    const int model = get_id(creature_desc, "WILL_O_WISP");
    if (model <= 0) return;
    const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
    int left = list->count;
    for (ThingIndex id = list->index; id && left-- > 0;)
    {
        struct Thing *t = thing_get(id);
        if (!thing_is_creature(t)) break;
        if (t->model == model && light_is_light_allocated(t->light_id))
            illuminate_creature(t);
        id = t->next_of_class;
    }
}

void undead_setup(PlayerNumber p)
{
    struct Dungeon *d = get_dungeon(p);
    world_pools_seat_started(p);
    int32_t *pool = world_pool_for(p);
    for (int m = 1; m < game.conf.crtr_conf.model_count; m++)
    {
        if (undead_room(m) != RoK_NONE)
        {
            d->creature_allowed[m] = 1;
            pool[m] = max(pool[m], d->max_creatures_attracted);
        }
        else if (m != get_id(creature_desc, "VAMPIRE"))
        {
            d->creature_allowed[m] = 0;
            pool[m] = 0;
        }
    }
}

/* Leave real hoards to loot. Release the reserve before filling, since the ordinary hoard
 * routines honour the same gold ceiling as deposits by Imps. */
static void treasury(struct Dungeon *d)
{
    d->total_money_owned -= d->offmap_money_owned;
    d->offmap_money_owned = 0;
    RoomIndex r = d->room_list_start[RoK_TREASURE];
    while (r)
    {
        struct Room *room = room_get(r);
        if (room_is_invalid(room)) break;
        SlabCodedCoords s = room->slabs_list;
        for (unsigned i = 0; s && i < room->slabs_count; i++, s = get_next_slab_number_in_room(s))
        {
            struct Coord3d pos;
            pos.x.val = subtile_coord_center(slab_subtile_center(slb_num_decode_x(s)));
            pos.y.val = subtile_coord_center(slab_subtile_center(slb_num_decode_y(s)));
            pos.z.val = get_floor_height_at(&pos);
            struct Thing *gold = find_gold_hoarde_at(pos.x.stl.num, pos.y.stl.num);
            if (thing_is_invalid(gold))
                create_gold_hoarde(room, &pos, WORLD_GOLD_CAP);
            else
                add_gold_to_hoarde(gold, room, WORLD_GOLD_CAP);
        }
        r = room->next_of_owner;
    }
}
static int tps(void) { return max(1, (int)turns_per_second); }

/* Only unexpired remains need a clock. Keep it separate from the permanent
 * zero HP in UND1 and VLT1, so a page thaw cannot revive a fallen ward.
 * Bind to the world location, never a temporary keeper or Thing slot. */
struct WardRemains {
    int64_t x, y;
    uint32_t fell;
    uint16_t lifetime;
};
static struct WardRemains *remains;
static size_t remains_count, remains_capacity;

void ward_remains_reset(void)
{
    free(remains);
    remains = NULL;
    remains_capacity = remains_count = 0;
}

int ward_remains_age(int64_t x, int64_t y)
{
    for (size_t i = 0; i < remains_count; ++i)
        if (remains[i].x == x && remains[i].y == y)
            return (int)((uint32_t)get_gameturn() - remains[i].fell);
    return -1;
}

static void ward_fell(const struct Thing *t)
{
    if (remains_count == remains_capacity) {
        size_t n = remains_capacity ? 2 * remains_capacity : 16;
        struct WardRemains *buf = realloc(remains, n * sizeof(*remains));
        if (!buf) return;
        remains = buf;
        remains_capacity = n;
    }
    struct WardRemains *r = &remains[remains_count++];
    world_slab_to_world(subtile_slab(t->mappos.x.stl.num), subtile_slab(t->mappos.y.stl.num), &r->x, &r->y);
    r->fell = get_gameturn();
    r->lifetime = game.conf.rules[t->owner].creature.body_remains_for;
}

static void ward_remains_turn(void)
{
    for (size_t i = remains_count; i-- > 0; ) {
        const struct WardRemains *r = &remains[i];
        /* Same strict age comparison as a corpse on the dungeon floor. */
        if ((uint32_t)(get_gameturn() - r->fell) <= r->lifetime) continue;
        MapSlabCoord x, y;
        if (world_engine_slab(r->x, r->y, &x, &y)) {
            struct Map *block = get_map_block_at(slab_subtile_center(x), slab_subtile_center(y));
            int guard = 0;
            for (ThingIndex n = get_mapwho_thing_index(block); n && ++guard <= THINGS_COUNT; ) {
                struct Thing *t = thing_get(n);
                if (!thing_exists(t)) break;
                n = t->next_on_mapblk;
                if (undead_eye(t) && !t->health) delete_thing_structure(t, 0);
            }
        }
        remains[i] = remains[--remains_count];
    }
}

enum { WardRecordSize = 22 };
size_t ward_remains_size(void) { return WardRecordSize * remains_count; }

void ward_remains_save(uint8_t *buf)
{
    for (size_t i = 0; i < remains_count; ++i, buf += WardRecordSize) {
        const struct WardRemains *r = &remains[i];
        memcpy(buf, &r->x, 8);
        memcpy(buf + 8, &r->y, 8);
        memcpy(buf + 16, &r->fell, 4);
        memcpy(buf + 20, &r->lifetime, 2);
    }
}

TbBool ward_remains_load(const uint8_t *buf, size_t len)
{
    if (len % WardRecordSize) return false;
    size_t n = len / WardRecordSize;
    struct WardRemains *list = n ? calloc(n, sizeof(*list)) : NULL;
    if (n && !list) return false;
    for (size_t i = 0; i < n; ++i, buf += WardRecordSize) {
        struct WardRemains *r = &list[i];
        memcpy(&r->x, buf, 8);
        memcpy(&r->y, buf + 8, 8);
        memcpy(&r->fell, buf + 16, 4);
        memcpy(&r->lifetime, buf + 20, 2);
        if (r->x < (int64_t)INT32_MIN * WG_CHUNK || r->x > (int64_t)INT32_MAX * WG_CHUNK ||
            r->y < (int64_t)INT32_MIN * WG_CHUNK || r->y > (int64_t)INT32_MAX * WG_CHUNK) {
            free(list);
            return false;
        }
    }
    ward_remains_reset();
    remains = list;
    remains_count = remains_capacity = n;
    return true;
}

/* Keep the group test independent of corpse age and of which rooms are loaded. */
static void castle_seals(const struct Castle *a, PlayerNumber p)
{
    TbBool alive[256] = {false};
    for (int i=0; i<a->plan.count; ++i)
    {
        const struct WardPoint *q=&a->plan.point[i];
        if (!q->door && a->hp[i]) alive[q->group]=true;
    }
    for (int i=0; i<a->plan.count; ++i)
    {
        const struct WardPoint *q=&a->plan.point[i];
        MapSlabCoord sx,sy;
        if (!q->door || !world_engine_slab(a->x+q->x,a->y+q->y,&sx,&sy)) continue;
        struct Thing *door=get_door_for_position(slab_subtile_center(sx),slab_subtile_center(sy));
        if (!thing_exists(door) || door->owner!=p) continue;
        if (alive[q->group]) door->flags |= TAF_Sealed;
        else door->flags &= ~TAF_Sealed;
    }
}

void undead_hit(struct Thing *t)
{
    t->health = max(t->health, 0); /* keep the body in the object list through its death */
    if (!t->health) {
        t->solid_size_xy = t->clipbox_size_xy = 0;
        t->solid_size_z = t->clipbox_size_z = 0;
        /* Only persistent sites need a record for a frozen world page.
         * Arena positions are reused by later expeditions. */
        if (world_apart_thing(t)) world_boss_eye_fell(t);
        else ward_fell(t);
    }
    if (t->owner == PLAYER_GOOD && !world_apart_thing(t)) world_archive_hit(t);
    if (t->flags&TAF_Vault) { vault_ward_hit(t); return; }
    if (!world_apart_thing(t) && t->owner < PLAYERS_MAX && slots[t->owner])
    {
        struct Castle *a = &castles[slots[t->owner]-1];
        int i = t->valuable.unusedparam;
        if (i >= 0 && i < a->plan.count)
        {
            a->hp[i] = t->health;
            if (!t->health) castle_seals(a,t->owner);
        }
    }
    int anim = get_anim_id_(t->health ? "WARD_HIT" : "WARD_DYING");
    set_thing_animation(t, anim > 0 ? anim : 130, t->health ? 256 : 384);
}

static void eye_turn(struct Castle *a, int i, PlayerNumber p, MapSubtlCoord x, MapSubtlCoord y)
{
    ThingModel model = get_id(object_desc, "SCAVENGE_EYE");
    struct Thing *t = get_object_at_subtile_of_model_and_owned_by(x, y, model, p);
    if (thing_is_invalid(t))
    {
        struct Coord3d pos;
        pos.x.val = subtile_coord_center(x);
        pos.y.val = subtile_coord_center(y);
        pos.z.val = get_floor_height_at(&pos);
        t = create_object(&pos, model, p, -1);
        if (thing_is_invalid(t)) return;
        if (!a->hp[i])
        {
            const struct WardPoint *q = &a->plan.point[i];
            const int age = ward_remains_age(a->x+q->x,a->y+q->y);
            t->last_turn_damaged = get_gameturn()+1-max(0,age);
        }
    }
    t->flags |= TAF_Eyestalk;
    t->valuable.unusedparam = i;
    t->health = a->hp[i];
    t->solid_size_xy = t->clipbox_size_xy = t->health ? 176 : 0;
    t->solid_size_z = t->clipbox_size_z = t->health ? 384 : 0;
    if (t->health)
        undead_track_ward(t);
}

/* Use the same eight damage frames as a creature health flower. */
int undead_eye_petals(const struct Thing *t)
{
    /* The arena carries its own maximum. Castle plan indices and vault
     * prop types occupy the same slot and are below the stock 200 HP. */
    const int full=max(UD_EYE_HP, t->valuable.unusedparam);
    return min(7, 8*max(0,t->health)/full);
}

/* The Eyestalk owns the whole sequence, even after its room ceases to be
 * the current objective. Use the same strict age comparison as corpses. */
TbBool undead_eye_update(struct Thing *t)
{
    if (!t->last_turn_damaged && !t->health)
        t->last_turn_damaged=get_gameturn()+1;
    const uint32_t elapsed=(uint32_t)(get_gameturn()+1-t->last_turn_damaged);
    if (!t->health && elapsed > game.conf.rules[t->owner].creature.body_remains_for)
    {
        delete_thing_structure(t,0);
        return false;
    }
    const int age = t->health ? (t->last_turn_damaged && elapsed < 2u*tps()) : (int)elapsed;
    if (t->health)
    {
        if (age && t->anim_speed != 256)
        {
            int anim = get_anim_id_("WARD_HIT");
            if (anim > 0) set_thing_animation(t, anim, 256);
        }
        if (!age && t->anim_speed != 128)
            set_thing_animation(t, 130, 128);
        t->anim_speed = age ? 256 : 128;
    }
    else if (age < 3*tps())
    {
        if (t->anim_speed != 384)
        {
            int anim = get_anim_id_("WARD_DYING");
            if (anim > 0) set_thing_animation(t, anim, 384);
        }
        t->anim_speed = 384;
        if (age % max(1, tps()/5) == 0)
        {
            struct Coord3d pos = t->mappos;
            pos.z.val += 288;
            create_effect(&pos, TngEff_Blood4, t->owner);
        }
    }
    else
    {
        int frame = min(7, (age - 3*tps()) * 16 / tps());
        if (t->anim_speed || t->max_frames != 8)
        {
            int id = get_anim_id_("WARD_FALL");
            if (id > 0) set_thing_animation(t, id, 0);
            t->anim_speed = 0;
        }
        t->current_frame = frame;
        t->anim_time = frame * 256;
    }
    return true;
}

static void wards(struct Castle *a, PlayerNumber p)
{
    castle_seals(a,p);
    for (int i = 0; i < a->plan.count; i++)
    {
        const struct WardPoint *q = &a->plan.point[i];
        MapSlabCoord sx, sy;
        if (q->door || !world_engine_slab(a->x+q->x, a->y+q->y, &sx, &sy)) continue;
        if (a->hp[i] || ward_remains_age(a->x+q->x, a->y+q->y) >= 0)
            eye_turn(a, i, p, slab_subtile_center(sx), slab_subtile_center(sy));
    }
}

static void heart_ward(struct Castle *a, PlayerNumber p, const struct Dungeon *d, int k)
{
    struct Thing *heart = get_player_soul_container(p);
    if (!thing_exists(heart)) return;
    if (!a->heart_open && a->lord)
    {
        int v = get_id(creature_desc,"VAMPIRE"), lord = get_id(creature_desc,"VAMPIRE_LORD");
        /* Rebirth keeps the creature in the owner's roster, including the
         * bat animation. Only final removal counts. No other castle shares p. */
        if (v > 0 && lord > 0 && !d->owned_creatures_of_model[v] &&
            !d->owned_creatures_of_model[lord] && world_castle_loaded(k))
            a->heart_open = 1;
    }
    if (a->heart_open) heart->flags &= ~TAF_HeartShield;
    else heart->flags |= TAF_HeartShield;
}

void undead_turn(void)
{
    ward_remains_turn();
    ntargets = 0;
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
    {
        if (!slots[p]) continue;
        struct Castle *a = &castles[slots[p]-1];
        struct WorldKeeperInfo info;
        if (!world_keeper_of_player(p, &info)) continue;
        wards(a, p);
        if (!info.set_up) continue;
        struct Dungeon *d = get_dungeon(p);
        if (dungeon_invalid(d)) continue;
        if (!a->lord)
        {
            struct Thing *heart = find_players_dungeon_heart(p);
            long m = get_id(creature_desc, "VAMPIRE_LORD");
            if (m > 0 && thing_exists(heart))
            {
                struct Coord3d pos = heart->mappos;
                pos.y.val += COORD_PER_STL * 2;
                pos.z.val = get_floor_height_at(&pos);
                struct Thing *lord = create_creature(&pos, m, p);
                a->lord = thing_exists(lord);
                if (a->lord)
                {
                    int level = world_circles_level_at_world(info.heart_x, info.heart_y, max(1, a->found_level), NULL);
                    level += world_coop_level_bonus_at(info.heart_x, info.heart_y) + 3;
                    init_creature_level(lord, min(level, creature_levels_count(lord)) - 1);
                    int dx = info.heart_x - a->x, dy = info.heart_y - a->y;
                    if (dx >= 0 && dx < 128 && dy >= 0 && dy < 128)
                        undead_post_set(lord, UD_POST | (dy << 7) | dx);
                }
            }
        }
        heart_ward(a,p,d,info.index);
        if ((game.play_gameturn % 20) == 0 || d->total_money_owned < WORLD_GOLD_CAP)
            treasury(d);
        GoldAmount delta = WORLD_GOLD_CAP - d->total_money_owned;
        d->offmap_money_owned += delta;
        d->total_money_owned += delta;
    }
}

TbBool undead_castle_wards_alive(PlayerNumber p)
{
    if (p < 0 || p >= PLAYERS_MAX || !slots[p])
        return false;
    const struct Castle *a = &castles[slots[p] - 1];
    for (int i = 0; i < a->plan.count; i++)
        if (!a->plan.point[i].door && a->hp[i] > 0)
            return true;
    return false;
}

TbBool undead_castle_finish_wards(PlayerNumber p)
{
    if (p < 0 || p >= PLAYERS_MAX || !slots[p])
        return false;
    struct Castle *a = &castles[slots[p] - 1];
    for (int i = 0; i < a->plan.count; i++)
        if (!a->plan.point[i].door)
            a->hp[i] = 0;
    castle_seals(a, p);
    return true;
}

struct Thing *undead_target(struct Thing *c)
{
    struct Thing *best = INVALID_THING;
    long distance = 12 * COORD_PER_STL;
    for (int i = 0; i < ntargets; i++)
    {
        struct Thing *t = thing_get(targets[i]);
        if (!thing_exists(t) || !undead_eye(t) || !t->health || !players_are_enemies(c->owner, t->owner)) continue;
        long d = get_2d_distance(&c->mappos, &t->mappos);
        if (d < distance && creature_can_have_combat_with_object(c, t, d, 1, 0) != AttckT_Unset)
        {
            best = t;
            distance = d;
        }
    }
    return best;
}
