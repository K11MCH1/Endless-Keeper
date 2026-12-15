/******************************************************************************/
// Endless Keeper (private): moving underwater.
/******************************************************************************/
/** @file creature_submerge.c
 *     Creature property SUBMERGE (the Sahuagin, the user's design of 2026-12-15): a wild creature of this kind waits
 *     under the water, unseen, and drags down what walks over it.
 * @par Purpose:
 *     The user's rules: it can be under water, still, the surface showing bubbles popping and its shadow; it moves
 *     about under water; while under water it cannot be seen, so nothing goes after it. When a creature or hero steps
 *     on its slab it jumps up out of the water, grabs it and drags it under for 3 seconds, hurting it by its own
 *     Strength; the one dragged is seen going down through the water; then both jump out and fight. The grab is a
 *     chance: always when the other is its level or lower, 10% less for each level above its own. (A failed grab:
 *     it jumps out alone and fights.)
 *
 *     Only wild ones (the heroes' or nobody's) go under: a keeper's Sahuagin lives as any creature does. A wild one
 *     goes under where it stands on water and has not fought for a while (and at once when a pack brings it, for some
 *     of a pack: world_wild.c).
 *
 *     While it is under or dragging, the creature is blocked like a teleporting one (CCSpl_Submerged), cannot be hit
 *     and is not fought (creature_submerge_untouchable); the one dragged is blocked too (CCSpl_Dragged). The phase is
 *     kept in cctrl->teleport_x and the other one's thing index in cctrl->teleport_y (teleporting creatures are
 *     blocked otherwise, so the two never meet), and the depth in the Temple pool's sinking (TMvF_BeingSacrificed with
 *     cctrl->sacrifice: the renderer cuts the sprite off at the water line and lowers it). All of that is in the save
 *     and on every machine, so a joined game draws the same; only the timing of a phase is the server's own, and
 *     after a load a phase that was under way ends (under water it stays under).
 *     Its bubbles and shadow are effect elements of the mod (EFFECTELEMENT_SAHUAGIN_BUBBLE, _SHADOW), made by the
 *     server, so every machine sees them.
 *     Choices of mine, to be shown to the user: the drag never kills (it leaves the one dragged at 1 health at least);
 *     the hurt is a blow by hand at its Strength each second.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "creature_submerge.h"

#include <string.h>
#include "bflib_datetm.h"
#include "bflib_math.h"
#include "config_keeperfx.h"
#include "engine_camera.h"
#include "engine_render.h"
#include "kfx/renderer/RendererManager.h"
#include "config_creature.h"
#include "config_effects.h"
#include "creature_control.h"
#include "creature_graphics.h"
#include "creature_states.h"
#include "creature_states_combt.h"
#include "game_legacy.h"
#include "map_data.h"
#include "net_state.h"
#include "player_data.h"
#include "player_instances.h"
#include "slab_data.h"
#include "thing_creature.h"
#include "thing_data.h"
#include "thing_effects.h"
#include "thing_list.h"
#include "thing_navigate.h"
#include "thing_physics.h"
#include "thing_stats.h"
#include "world_wild.h"
#include "game_merge.h"
#include "sound_manager.h"
#include "sounds.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The phase, in cctrl->teleport_x of the creature that goes under. */
enum SubmergePhases {
    SubPh_None = 0,
    SubPh_Under,     /* under water: unseen, still or moving slowly, waiting */
    SubPh_Dive,      /* going under */
    SubPh_Grab,      /* jumping out at the one on its slab */
    SubPh_Drag,      /* dragging it under */
    SubPh_Leap,      /* both jump out */
    SubPh_Surface,   /* the grab failed: it jumps out alone */
};

#define SUB_DEPTH 16             /* the sinking's length (cctrl->sacrifice.animation_duration): 0 = deepest, 16 = up */
#define SUB_DIVE_TURNS 20
#define SUB_DIVE_AIR 10          /* (2026-12-15, the user: "give it a dive animation instead of just sinking in the
                                  * water") the first turns of the dive are the leap in the air, the Dive sprites
                                  * played through at full height; then in, head first: the splash, and the depth cut
                                  * takes the last frame down over the rest of the dive */
#define SUB_GRAB_TURNS 12
#define SUB_DRAG_TURNS 60        /* the user: 3 seconds */
#define SUB_DRAG_SINK 16         /* turns the two take to go down */
#define SUB_HURT_EVERY 20        /* a blow a second while dragging */
#define SUB_LEAP_TURNS 12
#define SUB_QUIET_TURNS 100      /* a wild one goes under after this long without fighting */
#define SUB_ROLL_AGAIN 200       /* the same creature is not tried again for this long after a failed grab */
#define SUB_WANDER_SLABS 5       /* how far from where it went under it moves about */
#define SUB_GLIDE_SPEED 16       /* map units a turn under water (a slab in 48 turns) */
#define SUB_SHADOW_LIFE 3
#define SUB_LEVEL_STEP 10        /* the user: 10% less a level above its own */
#define SUB_SURFACE_Z 40         /* the water's drawn surface over the floor: the signs stand on it (lower, they are cut off) */

static unsigned char submerge_models[CREATURE_TYPES_MAX];

struct SubmergeRec {
    int32_t born;                /* the thing's creation turn: tells a new thing in a reused slot */
    unsigned char known;
    uint32_t since;              /* game turn the phase began */
    MapSlabCoord home_x, home_y; /* where it went under */
    struct Coord3d glide_from, glide_to;
    uint32_t glide_since, glide_turns, next_glide;
    uint32_t next_bubble;
    uint32_t last_fight;         /* game turn it last fought (or was hurt) */
    ThingIndex shadow;
    ThingIndex rolled;           /* the last one its grab failed on, and when */
    int32_t rolled_born;
    uint32_t rolled_turn;
};
static struct SubmergeRec submerge_recs[THINGS_COUNT];

static uint32_t sub_hash(uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

static uint32_t sub_turn(void)
{
    return (uint32_t)game.play_gameturn;
}

void creature_submerge_set_model(long model, TbBool on)
{
    if ((model >= 0) && (model < CREATURE_TYPES_MAX))
        submerge_models[model] = on ? 1 : 0;
}

TbBool creature_submerge_model(long model)
{
    return (model >= 0) && (model < CREATURE_TYPES_MAX) && (submerge_models[model] != 0);
}

static struct CreatureControl *sub_cctrl(const struct Thing *thing)
{
    if (!thing_exists(thing) || !thing_is_creature(thing))
        return NULL;
    struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    return creature_control_invalid(cctrl) ? NULL : cctrl;
}

TbBool creature_is_submerged(const struct Thing *thing)
{
    const struct CreatureControl *cctrl = sub_cctrl(thing);
    return (cctrl != NULL) && flag_is_set(cctrl->stateblock_flags, CCSpl_Submerged);
}

TbBool creature_submerge_untouchable(const struct Thing *thing)
{
    const struct CreatureControl *cctrl = sub_cctrl(thing);
    return (cctrl != NULL) && ((cctrl->stateblock_flags & (CCSpl_Submerged | CCSpl_Dragged)) != 0);
}

int creature_submerge_phase(const struct Thing *thing)
{
    const struct CreatureControl *cctrl = sub_cctrl(thing);
    if ((cctrl == NULL) || !flag_is_set(cctrl->stateblock_flags, CCSpl_Submerged))
        return SubPh_None;
    return (int)cctrl->teleport_x;
}

int creature_submerge_look(const struct Thing *thing)
{
    const struct CreatureControl *cctrl = sub_cctrl(thing);
    if (cctrl == NULL)
        return SubLook_Solid;
    if (flag_is_set(cctrl->stateblock_flags, CCSpl_Submerged))
    {
        if (cctrl->teleport_x == SubPh_Under)
            return SubLook_Hidden;
        /* deep in the water: seen through it */
        return (cctrl->sacrifice.animation_counter < SUB_DEPTH / 2) ? SubLook_Faded : SubLook_Solid;
    }
    if (flag_is_set(cctrl->stateblock_flags, CCSpl_Dragged))
        return (cctrl->sacrifice.animation_counter < SUB_DEPTH / 2) ? SubLook_Faded : SubLook_Solid;
    return SubLook_Solid;
}

TbBool creature_submerge_anim(const struct Thing *thing, unsigned short *gfx, long *speed)
{
    const struct CreatureControl *cctrl = sub_cctrl(thing);
    if (cctrl == NULL)
        return false;
    if (flag_is_set(cctrl->stateblock_flags, CCSpl_Submerged))
    {
        switch (cctrl->teleport_x)
        {
        case SubPh_Grab:
        case SubPh_Leap:
        case SubPh_Surface:
            *gfx = CGI_Jump;
            *speed = 256;
            return true;
        case SubPh_Drag:
            *gfx = CGI_Attack;
            *speed = 128;
            return true;
        case SubPh_Dive:
            /* its dive, if it has one (a creature without plays its standing sprite and only sinks) */
            if (game.conf.crtr_conf.creature_graphics[thing->model][CGI_Dive] != ANIMATION_NONE)
            {
                *gfx = CGI_Dive;
                *speed = 0;
                return true;
            }
            *gfx = CGI_Stand;
            *speed = 128;
            return true;
        default:
            *gfx = CGI_Stand;
            *speed = 128;
            return true;
        }
    }
    if (flag_is_set(cctrl->stateblock_flags, CCSpl_Dragged))
    {
        *gfx = CGI_GotHit;
        *speed = 256;
        return true;
    }
    return false;
}

static struct SubmergeRec *sub_rec(const struct Thing *thing);

int creature_submerge_anim_frame(const struct Thing *thing, int max_frames)
{
    const struct CreatureControl *cctrl = sub_cctrl(thing);
    if ((cctrl == NULL) || (max_frames <= 0) || !flag_is_set(cctrl->stateblock_flags, CCSpl_Submerged)
        || (cctrl->teleport_x != SubPh_Dive)
        || (game.conf.crtr_conf.creature_graphics[thing->model][CGI_Dive] == ANIMATION_NONE))
        return -1;
    const struct SubmergeRec *r = sub_rec(thing);
    if ((r == NULL) || (r->since == 0))
        return 0;
    /* the frames through the leap, the last held while it sinks */
    const long t = (long)(sub_turn() - r->since);
    if (t >= SUB_DIVE_AIR)
        return max_frames - 1;
    return (int)(t * max_frames / SUB_DIVE_AIR);
}

static struct SubmergeRec *sub_rec(const struct Thing *thing)
{
    if ((thing->index <= 0) || (thing->index >= THINGS_COUNT))
        return NULL;
    struct SubmergeRec *r = &submerge_recs[thing->index];
    if (!r->known || (r->born != (int32_t)thing->creation_turn))
    {
        memset(r, 0, sizeof(*r));
        r->known = 1;
        r->born = (int32_t)thing->creation_turn;
        r->home_x = subtile_slab(thing->mappos.x.stl.num);
        r->home_y = subtile_slab(thing->mappos.y.stl.num);
        r->last_fight = sub_turn();
    }
    return r;
}

static TbBool sub_water_slab(MapSlabCoord slb_x, MapSlabCoord slb_y)
{
    struct SlabMap *slb = get_slabmap_block(slb_x, slb_y);
    return !slabmap_block_invalid(slb) && (slb->kind == SlbT_WATER);
}

static TbBool sub_on_water(const struct Thing *thing)
{
    return sub_water_slab(subtile_slab(thing->mappos.x.stl.num), subtile_slab(thing->mappos.y.stl.num));
}

/** A wild one: the heroes' (wild packs) or nobody's. A keeper's Sahuagin lives as any creature does. */
static TbBool sub_wild(const struct Thing *thing)
{
    return (thing->owner == PLAYER_GOOD) || (thing->owner == game.neutral_player_num);
}

static void sub_set_depth(struct CreatureControl *cctrl, int depth)
{
    if (depth < 0) depth = 0;
    if (depth > SUB_DEPTH) depth = SUB_DEPTH;
    cctrl->sacrifice.animation_duration = SUB_DEPTH;
    cctrl->sacrifice.animation_counter = (short)depth;
}

static void sub_stop(struct Thing *thing)
{
    thing->veloc_base.x.val = 0;
    thing->veloc_base.y.val = 0;
    thing->veloc_base.z.val = 0;
    thing->velocity.x.val = 0;
    thing->velocity.y.val = 0;
    thing->velocity.z.val = 0;
    struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    if (!creature_control_invalid(cctrl))
    {
        cctrl->moveaccel.x.val = 0;
        cctrl->moveaccel.y.val = 0;
        cctrl->moveaccel.z.val = 0;
        cctrl->move_speed = 0;
    }
}

static void sub_drop_what_it_drags(struct Thing *thing)
{
    if (!creature_is_dragging_something(thing))
        return;
    struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    struct Thing *droptng = thing_get(cctrl->dragtng_idx);
    if (droptng->class_id == TCls_Creature)
        stop_creature_being_dragged_by(droptng, thing);
    else
        creature_drop_dragged_object(thing, droptng);
}

static void sub_set_phase(struct Thing *thing, struct CreatureControl *cctrl, int phase)
{
    cctrl->teleport_x = (MapSubtlCoord)phase;
    struct SubmergeRec *r = sub_rec(thing);
    if (r != NULL)
        r->since = sub_turn();
}

/** A splash in the colour of the water (the drips a creature walking in water throws up, world_splash.c), bigger:
 *  a few of them round it. */
static void sub_splash(const struct Thing *thing)
{
    static const int ox[5] = {0, 70, -70, 40, -40}, oy[5] = {0, 40, 30, -60, -50};
    static const ThingModel kinds[5] = {TngEff_Drip3, TngEff_Drip2, TngEff_Drip2, TngEff_Drip1, TngEff_Drip1};
    for (int i = 0; i < 5; i++)
    {
        struct Coord3d pos = thing->mappos;
        pos.x.val += ox[i];
        pos.y.val += oy[i];
        create_effect(&pos, kinds[i], thing->owner);
    }
}

/* The splash sounds (the user, 2026-12-15: the dive and the leap out of the water onto prey, each "in 3 different
 * ways which will be played randomly"): sounds.cfg names of the Sahuagin mod, SAHUAGIN_DIVE and SAHUAGIN_LEAP, each
 * a run of files of which one is played at random. No such name: no sound. */
#define SUB_SOUND_DIVE "SAHUAGIN_DIVE"
#define SUB_SOUND_LEAP "SAHUAGIN_LEAP"

static void sub_sound(struct Thing *thing, const char *name)
{
    const SoundSmplTblID first = sound_manager_get_id(name);
    if (first <= 0)
        return;
    int count = sound_manager_get_count(name);
    if (count < 1)
        count = 1;
    const int k = (int)SOUND_RANDOM(count);
    thing_play_sample(thing, first + k, NORMAL_PITCH, 0, 3, 0, 3, FULL_LOUDNESS);
    SYNCLOG("Submerge: %s %d sound %s file %d of %d", thing_model_name(thing), (int)thing->index, name, k + 1, count);
}

TbBool creature_submerge_begin(struct Thing *thing, TbBool at_once)
{
    struct CreatureControl *cctrl = sub_cctrl(thing);
    if ((cctrl == NULL) || (cctrl->stateblock_flags != 0) || !creature_submerge_model(thing->model))
        return false;
    if (!sub_on_water(thing) || creature_is_dying(thing) || thing_is_picked_up(thing)
        || flag_is_set(thing->alloc_flags, TAlF_IsControlled))
        return false;
    sub_drop_what_it_drags(thing);
    struct SubmergeRec *r = sub_rec(thing);
    if (r == NULL)
        return false;
    r->home_x = subtile_slab(thing->mappos.x.stl.num);
    r->home_y = subtile_slab(thing->mappos.y.stl.num);
    r->glide_turns = 0;
    r->next_glide = sub_turn() + 60 + sub_hash(thing->index * 977u + sub_turn()) % 120;
    r->next_bubble = sub_turn() + 4;
    set_flag(cctrl->stateblock_flags, CCSpl_Submerged);
    thing->movement_flags |= TMvF_BeingSacrificed;
    sub_stop(thing);
    if (at_once)
    {
        sub_set_depth(cctrl, 0);
        sub_set_phase(thing, cctrl, SubPh_Under);
    } else
    {
        sub_set_depth(cctrl, SUB_DEPTH);
        sub_set_phase(thing, cctrl, SubPh_Dive);   /* (the splash when it goes in: sub_turn_creature) */
    }
    cctrl->teleport_y = 0;
    SYNCDBG(7, "Submerge: %s %d goes under at slab (%d,%d)%s", thing_model_name(thing), (int)thing->index,
        (int)r->home_x, (int)r->home_y, at_once ? " (at once)" : "");
    return true;
}

/** Back on its feet: both the creature that went under and the one it dragged. */
static void sub_release(struct Thing *thing)
{
    struct CreatureControl *cctrl = sub_cctrl(thing);
    if (cctrl == NULL)
        return;
    clear_flag(cctrl->stateblock_flags, CCSpl_Submerged | CCSpl_Dragged);
    thing->movement_flags &= ~TMvF_BeingSacrificed;
    cctrl->sacrifice.animation_counter = 0;
    cctrl->sacrifice.animation_duration = 0;
    cctrl->teleport_x = 0;
    cctrl->teleport_y = 0;
    struct Coord3d pos = thing->mappos;
    pos.z.val = get_floor_height_at(&pos);
    move_thing_in_map(thing, &pos);
    sub_stop(thing);
    struct SubmergeRec *r = sub_rec(thing);
    if (r != NULL)
    {
        r->last_fight = sub_turn();
        struct Thing *shadow = thing_get(r->shadow);
        if (thing_exists(shadow) && (shadow->class_id == TCls_EffectElem) && (shadow->parent_idx == thing->index))
            shadow->health = 1;
        r->shadow = 0;
    }
}

/** Into the fight with the other (each against the other, if it can). */
static void sub_fight(struct Thing *thing, struct Thing *enemy)
{
    if (!thing_exists(enemy) || !thing_is_creature(enemy) || creature_is_dying(enemy) || creature_is_dying(thing))
        return;
    struct CreatureControl *cctrl = creature_control_get_from_thing(thing);
    if (cctrl->combat_flags == 0)
        set_creature_in_combat_to_the_death(thing, enemy, AttckT_Melee);
    struct CreatureControl *ectrl = creature_control_get_from_thing(enemy);
    if (!creature_control_invalid(ectrl) && (ectrl->combat_flags == 0) && players_are_enemies(enemy->owner, thing->owner))
        set_creature_in_combat_to_the_death(enemy, thing, AttckT_Melee);
}

static ThingModel sub_effect_model(const char *name)
{
    const long m = get_id(effectelem_desc, name);
    return (m > 0) ? (ThingModel)m : 0;
}

/** Under water: its shadow on the floor and, now and then, a bubble popping at the surface. */
static void sub_surface_signs(struct Thing *thing, struct SubmergeRec *r)
{
    const ThingModel shmodel = sub_effect_model("EFFECTELEMENT_SAHUAGIN_SHADOW");
    struct Coord3d pos = thing->mappos;
    pos.z.val = get_floor_height_at(&pos) + SUB_SURFACE_Z;
    if (shmodel > 0)
    {
        struct Thing *shadow = thing_get(r->shadow);
        if (!thing_exists(shadow) || (shadow->class_id != TCls_EffectElem) || (shadow->model != shmodel)
            || (shadow->parent_idx != thing->index))
        {
            shadow = create_effect_element(&pos, shmodel, thing->owner);
            r->shadow = thing_is_invalid(shadow) ? 0 : shadow->index;
            if (!thing_is_invalid(shadow))
                shadow->parent_idx = thing->index;
        } else
        {
            move_thing_in_map(shadow, &pos);
        }
        if (!thing_is_invalid(shadow))
        {
            shadow->veloc_base.x.val = 0;
            shadow->veloc_base.y.val = 0;
            shadow->veloc_base.z.val = 0;
            shadow->health = SUB_SHADOW_LIFE;
        }
    }
    const ThingModel bmodel = sub_effect_model("EFFECTELEMENT_SAHUAGIN_BUBBLE");
    if ((bmodel > 0) && ((int32_t)(sub_turn() - r->next_bubble) >= 0))
    {
        const uint32_t h = sub_hash((uint32_t)thing->index * 7919u ^ sub_turn());
        struct Coord3d bpos = pos;
        bpos.x.val += (MapCoord)((int)(h & 127) - 64);
        bpos.y.val += (MapCoord)((int)((h >> 7) & 127) - 64);
        struct Thing *bubble = create_effect_element(&bpos, bmodel, thing->owner);
        if (!thing_is_invalid(bubble))
        {
            bubble->veloc_base.x.val = 0;
            bubble->veloc_base.y.val = 0;
            bubble->veloc_base.z.val = 0;
        }
        /* a bubble or two a second, unevenly; a few close together now and then */
        r->next_bubble = sub_turn() + (((h >> 14) & 3) == 0 ? 3 : 10 + ((h >> 16) % 24));
    }
}

/******************************************************************************/
/* WATER_SHADER (the user, 2026-12-15: "the shadow in the water and the bubbles do not match the water's color ... try
 * doing it as a shader"): with the water drawn by the shader on a graphics card, the shadow and the bubbles are drawn
 * in it - the shadow darkens the water it is under, a bubble is a lighter shade of it - and their sprites are not.
 * The effect elements stay what the server makes (so every machine has them, whatever its settings); only how they
 * are drawn is this machine's. Each frame the ones near the camera are given to the shader, eased in and out by the
 * clock: a shadow fades in and out over SUB_MARK_FADE_MS, a bubble lives SUB_BUBBLE_MS. */
#define SUB_MARK_MAX 16
#define SUB_MARK_FADE_MS 600
#define SUB_BUBBLE_MS 1100
#define SUB_MARK_REACH (24 * STL_PER_SLB * COORD_PER_STL)
struct SubMark {
    ThingIndex idx;         /* the effect element (0: a free place) */
    unsigned char kind;     /* 1 a shadow, 2 a bubble */
    TbBool seen;            /* still there this frame */
    TbClockMSec born, gone; /* when first seen; when it went (0: still there) */
    MapCoord x, y;
};
static struct SubMark sub_marks[SUB_MARK_MAX];

TbBool creature_submerge_sign_in_water(const struct Thing *thing)
{
    if ((water_shader_level == 0) || (thing == NULL) || (thing->class_id != TCls_EffectElem) || !RendererIsGPUBackend())
        return false;
    const ThingModel m = thing->model;
    return (m > 0) && ((m == sub_effect_model("EFFECTELEMENT_SAHUAGIN_SHADOW"))
        || (m == sub_effect_model("EFFECTELEMENT_SAHUAGIN_BUBBLE")));
}

static struct SubMark *sub_mark_for(ThingIndex idx, unsigned char kind, TbClockMSec now)
{
    struct SubMark *free_one = NULL;
    for (int i = 0; i < SUB_MARK_MAX; i++)
    {
        struct SubMark *m = &sub_marks[i];
        if ((m->idx == idx) && (m->kind == kind))
            return m;
        if ((m->idx == 0) && (free_one == NULL))
            free_one = m;
    }
    if (free_one != NULL)
    {
        free_one->idx = idx;
        free_one->kind = kind;
        free_one->born = now;
        free_one->gone = 0;
    }
    return free_one;
}

void creature_submerge_water_marks(const struct Camera *cam, double base_x, double base_y)
{
    float out[8 * 4];
    int n = 0;
    if ((water_shader_level == 0) || (cam == NULL) || !RendererIsGPUBackend())
    {
        memset(sub_marks, 0, sizeof(sub_marks));
        RendererSetWaterMarks(NULL, 0);
        return;
    }
    const ThingModel shm = sub_effect_model("EFFECTELEMENT_SAHUAGIN_SHADOW");
    const ThingModel bm = sub_effect_model("EFFECTELEMENT_SAHUAGIN_BUBBLE");
    TbClockMSec now = LbTimerClock();
    if (now == 0)
        now = 1;
    for (int i = 0; i < SUB_MARK_MAX; i++)
        sub_marks[i].seen = false;
    if ((shm > 0) || (bm > 0))
    {
        const struct StructureList *slist = get_list_for_thing_class(TCls_EffectElem);
        long k = 0;
        for (ThingIndex i = (slist != NULL) ? slist->index : 0; (i != 0) && (k < THINGS_COUNT); k++)
        {
            const struct Thing *t = thing_get(i);
            if (thing_is_invalid(t))
                break;
            i = t->next_of_class;
            const unsigned char kind = (t->model == shm) ? 1 : ((t->model == bm) ? 2 : 0);
            if ((kind == 0) || (labs((long)(t->mappos.x.val - cam->mappos.x.val)) > SUB_MARK_REACH)
                || (labs((long)(t->mappos.y.val - cam->mappos.y.val)) > SUB_MARK_REACH))
                continue;
            struct SubMark *m = sub_mark_for(t->index, kind, now);
            if (m == NULL)
                continue;
            m->seen = true;
            m->gone = 0;
            m->x = t->mappos.x.val;
            m->y = t->mappos.y.val;
        }
    }
    /* shadows first (a bubble left out for a frame is hardly seen; a shadow would blink) */
    for (int pass = 1; pass <= 2; pass++)
        for (int i = 0; i < SUB_MARK_MAX; i++)
        {
            struct SubMark *m = &sub_marks[i];
            if ((m->idx == 0) || (m->kind != pass))
                continue;
            if (!m->seen && (m->gone == 0))
                m->gone = now;
            float z;
            if (m->kind == 1)
            {
                float fin = (float)(now - m->born) / SUB_MARK_FADE_MS;
                float fout = (m->gone != 0) ? 1.0f - (float)(now - m->gone) / SUB_MARK_FADE_MS : 1.0f;
                if (fout <= 0.0f)
                {
                    m->idx = 0;
                    continue;
                }
                float s = (fin < fout) ? fin : fout;
                s = (s > 1.0f) ? 1.0f : ((s < 0.0f) ? 0.0f : s);
                z = s * s * (3.0f - 2.0f * s);
                if (z < 0.001f)
                    continue;
            } else
            {
                const float a = (float)(now - m->born) / SUB_BUBBLE_MS;
                if (a >= 1.0f)
                {
                    m->idx = 0;
                    continue;
                }
                z = -((a > 0.001f) ? a : 0.001f);
            }
            if (n >= 8)
                continue;
            out[4 * n + 0] = (float)((double)m->x / 8.0 - base_x);
            out[4 * n + 1] = (float)((double)m->y / 8.0 - base_y);
            out[4 * n + 2] = z;
            out[4 * n + 3] = (float)(m->idx % 97) * 0.37f;
            n++;
        }
    RendererSetWaterMarks(out, n);
}

/** Is this one on its slab one it can grab? */
static TbBool sub_prey(const struct Thing *thing, const struct Thing *prey)
{
    if ((prey == thing) || !thing_is_creature(prey) || !players_are_enemies(thing->owner, prey->owner))
        return false;
    const struct CreatureControl *pctrl = creature_control_get_from_thing(prey);
    if (creature_control_invalid(pctrl) || (pctrl->stateblock_flags != 0))
        return false;
    if (creature_is_dying(prey) || creature_is_being_unconscious(prey) || thing_is_picked_up(prey)
        || thing_is_dragged_or_pulled(prey) || creature_is_kept_in_custody(prey) || creature_is_being_dropped(prey))
        return false;
    if ((get_creature_model_flags(prey) & CMF_IsSpectator) != 0)
        return false;
    const struct CreatureModelConfig *crconf = creature_stats_get_from_thing(prey);
    if (crconf->flying || flag_is_set(prey->movement_flags, TMvF_Flying))
        return false; /* it doesn't step on the water */
    if (prey->mappos.z.val > get_floor_height_at(&prey->mappos) + 64)
        return false;
    return true;
}

static struct Thing *sub_find_prey(struct Thing *thing)
{
    const MapSlabCoord sx = subtile_slab(thing->mappos.x.stl.num), sy = subtile_slab(thing->mappos.y.stl.num);
    for (int dy = 0; dy < STL_PER_SLB; dy++)
        for (int dx = 0; dx < STL_PER_SLB; dx++)
        {
            const struct Map *mapblk = get_map_block_at(slab_subtile(sx, dx), slab_subtile(sy, dy));
            if (map_block_invalid(mapblk))
                continue;
            ThingIndex i = get_mapwho_thing_index(mapblk);
            for (int guard = 0; (i > 0) && (guard < THINGS_COUNT); guard++)
            {
                struct Thing *t = thing_get(i);
                if (thing_is_invalid(t))
                    break;
                i = t->next_on_mapblk;
                if (sub_prey(thing, t))
                    return t;
            }
        }
    return INVALID_THING;
}

int creature_submerge_grab_chance(int own_level, int prey_level)
{
    if (prey_level <= own_level)
        return 100;
    const int chance = 100 - SUB_LEVEL_STEP * (prey_level - own_level);
    return (chance > 0) ? chance : 0;
}

/** Under water: it moves about slowly, near where it went under. */
static void sub_glide(struct Thing *thing, struct SubmergeRec *r)
{
    const uint32_t now = sub_turn();
    if (r->glide_turns > 0)
    {
        const uint32_t t = now - r->glide_since;
        struct Coord3d pos = r->glide_to;
        if (t < r->glide_turns)
        {
            pos.x.val = r->glide_from.x.val + (MapCoord)(((int64_t)(r->glide_to.x.val - r->glide_from.x.val) * t) / r->glide_turns);
            pos.y.val = r->glide_from.y.val + (MapCoord)(((int64_t)(r->glide_to.y.val - r->glide_from.y.val) * t) / r->glide_turns);
        } else
            r->glide_turns = 0;
        pos.z.val = get_floor_height_at(&pos);
        move_thing_in_map(thing, &pos);
        return;
    }
    if ((int32_t)(now - r->next_glide) < 0)
        return;
    const uint32_t h = sub_hash((uint32_t)thing->index * 2654435761u ^ now);
    r->next_glide = now + 80 + (h % 160);
    const MapSlabCoord sx = subtile_slab(thing->mappos.x.stl.num), sy = subtile_slab(thing->mappos.y.stl.num);
    /* a neighbouring water slab, not too far from home; a few tries */
    for (int k = 0; k < 8; k++)
    {
        const int dir = (int)((h >> (k * 3)) & 7);
        static const int ddx[8] = {1, 1, 0, -1, -1, -1, 0, 1};
        static const int ddy[8] = {0, 1, 1, 1, 0, -1, -1, -1};
        const MapSlabCoord nx = sx + ddx[dir], ny = sy + ddy[dir];
        if ((nx - r->home_x > SUB_WANDER_SLABS) || (r->home_x - nx > SUB_WANDER_SLABS)
            || (ny - r->home_y > SUB_WANDER_SLABS) || (r->home_y - ny > SUB_WANDER_SLABS))
            continue;
        if (!sub_water_slab(nx, ny) || !sub_water_slab(sx + ddx[dir], sy) || !sub_water_slab(sx, sy + ddy[dir]))
            continue;
        r->glide_from = thing->mappos;
        r->glide_to.x.val = subtile_coord_center(slab_subtile_center(nx)) + (MapCoord)((int)((h >> 20) & 127) - 64);
        r->glide_to.y.val = subtile_coord_center(slab_subtile_center(ny)) + (MapCoord)((int)((h >> 25) & 127) - 64);
        r->glide_to.z.val = 0;
        const MapCoordDelta dist = get_2d_distance(&r->glide_from, &r->glide_to);
        r->glide_turns = (uint32_t)(dist / SUB_GLIDE_SPEED) + 1;
        r->glide_since = now;
        thing->move_angle_xy = get_angle_xy_to(&r->glide_from, &r->glide_to);
        return;
    }
}

/** The grab: out of the water at the one on its slab. A failed roll: it jumps out alone and fights it. */
static void sub_ambush(struct Thing *thing, struct CreatureControl *cctrl, struct SubmergeRec *r, struct Thing *prey)
{
    struct CreatureControl *pctrl = creature_control_get_from_thing(prey);
    const int chance = creature_submerge_grab_chance((int)cctrl->exp_level, (int)pctrl->exp_level);
    const uint32_t roll = sub_hash((uint32_t)thing->index * 40503u ^ (uint32_t)prey->index * 9176u ^ sub_turn()) % 100;
    r->glide_turns = 0;
    thing->move_angle_xy = get_angle_xy_to(&thing->mappos, &prey->mappos);
    /* up beside it, facing it */
    struct Coord3d pos = prey->mappos;
    pos.x.val -= (MapCoord)((48 * LbSinL(thing->move_angle_xy)) >> 16);
    pos.y.val += (MapCoord)((48 * LbCosL(thing->move_angle_xy)) >> 16);
    pos.z.val = get_floor_height_at(&pos);
    if (!thing_in_wall_at(thing, &pos))
        move_thing_in_map(thing, &pos);
    sub_splash(thing);
    sub_sound(thing, SUB_SOUND_LEAP);
    if ((int)roll >= chance)
    {
        r->rolled = prey->index;
        r->rolled_born = (int32_t)prey->creation_turn;
        r->rolled_turn = sub_turn();
        cctrl->teleport_y = prey->index;
        sub_set_phase(thing, cctrl, SubPh_Surface);
        SYNCLOG("Submerge: %s %d (level %d) jumps out at %s %d (level %d): grab failed (%d%%)", thing_model_name(thing),
            (int)thing->index, (int)cctrl->exp_level + 1, thing_model_name(prey), (int)prey->index, (int)pctrl->exp_level + 1, chance);
        return;
    }
    sub_drop_what_it_drags(prey);
    set_flag(pctrl->stateblock_flags, CCSpl_Dragged);
    pctrl->teleport_y = thing->index;
    prey->movement_flags |= TMvF_BeingSacrificed;
    sub_set_depth(pctrl, SUB_DEPTH);
    sub_stop(prey);
    prey->move_angle_xy = get_angle_xy_to(&prey->mappos, &thing->mappos);
    cctrl->teleport_y = prey->index;
    sub_set_phase(thing, cctrl, SubPh_Grab);
    SYNCLOG("Submerge: %s %d (level %d) grabs %s %d (level %d, %d%%)", thing_model_name(thing), (int)thing->index,
        (int)cctrl->exp_level + 1, thing_model_name(prey), (int)prey->index, (int)pctrl->exp_level + 1, chance);
}

/** The one it holds, if it still holds it. */
static struct Thing *sub_victim(const struct Thing *thing, const struct CreatureControl *cctrl)
{
    struct Thing *prey = thing_get(cctrl->teleport_y);
    const struct CreatureControl *pctrl = sub_cctrl(prey);
    if ((pctrl == NULL) || !flag_is_set(pctrl->stateblock_flags, CCSpl_Dragged) || (pctrl->teleport_y != thing->index))
        return INVALID_THING;
    return prey;
}

static void sub_hurt(struct Thing *thing, struct Thing *prey)
{
    HitPoints dmg = (HitPoints)calculate_melee_damage(thing, 0);
    if (dmg < 1)
        dmg = 1;
    if (dmg > prey->health - 1)
        dmg = prey->health - 1; /* (mine) the drag never kills */
    if (dmg > 0)
        apply_damage_to_thing_and_display_health(prey, dmg, thing->owner);
}

static void sub_turn_creature(struct Thing *thing, struct CreatureControl *cctrl)
{
    struct SubmergeRec *r = sub_rec(thing);
    if (r == NULL)
        return;
    const uint32_t now = sub_turn();
    const uint32_t t = now - r->since;
    const int phase = (int)cctrl->teleport_x;
    /* a phase under way when the game was saved: the timing is not in the save */
    const TbBool fresh = (r->since == 0);
    if (fresh && (phase != SubPh_Under))
    {
        if ((phase == SubPh_Dive) && sub_on_water(thing))
        {
            sub_set_depth(cctrl, 0);
            sub_set_phase(thing, cctrl, SubPh_Under);
            return;
        }
        struct Thing *prey = sub_victim(thing, cctrl);
        if (!thing_is_invalid(prey))
            sub_release(prey);
        sub_release(thing);
        return;
    }
    if (fresh)
        r->since = now;
    sub_stop(thing);
    struct Thing *prey = sub_victim(thing, cctrl);
    switch (phase)
    {
    case SubPh_Dive:
        if (t < SUB_DIVE_AIR)
            sub_set_depth(cctrl, SUB_DEPTH);
        else
            sub_set_depth(cctrl, SUB_DEPTH - (int)((t - SUB_DIVE_AIR) * SUB_DEPTH / (SUB_DIVE_TURNS - SUB_DIVE_AIR)));
        if (t == SUB_DIVE_AIR)
        {
            sub_splash(thing);
            sub_sound(thing, SUB_SOUND_DIVE);
        }
        if (t >= SUB_DIVE_TURNS)
        {
            sub_set_depth(cctrl, 0);
            sub_set_phase(thing, cctrl, SubPh_Under);
        }
        break;
    case SubPh_Under:
    {
        sub_glide(thing, r);
        sub_surface_signs(thing, r);
        struct Thing *found = sub_find_prey(thing);
        if (!thing_is_invalid(found))
        {
            if ((found->index == r->rolled) && ((int32_t)found->creation_turn == r->rolled_born)
                && (now - r->rolled_turn < SUB_ROLL_AGAIN))
                break;
            struct Thing *shadow = thing_get(r->shadow);
            if (thing_exists(shadow) && (shadow->class_id == TCls_EffectElem) && (shadow->parent_idx == thing->index))
                shadow->health = 1;
            r->shadow = 0;
            sub_ambush(thing, cctrl, r, found);
        }
        break;
    }
    case SubPh_Grab:
        /* out of the water, arms spread; the other stands on the water's edge of it, struck */
        sub_set_depth(cctrl, (int)(t * SUB_DEPTH * 2 / SUB_GRAB_TURNS));
        if (thing_is_invalid(prey))
        {
            sub_set_phase(thing, cctrl, SubPh_Surface);
            break;
        }
        if (t >= SUB_GRAB_TURNS)
            sub_set_phase(thing, cctrl, SubPh_Drag);
        break;
    case SubPh_Drag:
    {
        if (thing_is_invalid(prey))
        {
            sub_set_phase(thing, cctrl, SubPh_Leap);
            break;
        }
        const int depth = SUB_DEPTH - (int)((t < SUB_DRAG_SINK ? t : SUB_DRAG_SINK) * SUB_DEPTH / SUB_DRAG_SINK);
        sub_set_depth(cctrl, depth);
        struct CreatureControl *pctrl = creature_control_get_from_thing(prey);
        sub_set_depth(pctrl, depth);
        sub_stop(prey);
        if ((t > 0) && (t % SUB_HURT_EVERY == 0))
            sub_hurt(thing, prey);
        if (t >= SUB_DRAG_TURNS)
        {
            sub_set_phase(thing, cctrl, SubPh_Leap);
            sub_splash(thing);
        }
        break;
    }
    case SubPh_Leap:
    case SubPh_Surface:
    {
        const int depth = (int)(t * SUB_DEPTH * 2 / SUB_LEAP_TURNS);
        sub_set_depth(cctrl, depth);
        if (!thing_is_invalid(prey) && (phase == SubPh_Leap))
        {
            sub_set_depth(creature_control_get_from_thing(prey), depth);
            sub_stop(prey);
        }
        if (t >= SUB_LEAP_TURNS)
        {
            struct Thing *enemy = thing_get(cctrl->teleport_y);
            if (!thing_is_invalid(prey))
                sub_release(prey);
            sub_release(thing);
            sub_fight(thing, enemy);
        }
        break;
    }
    default:
        sub_release(thing);
        break;
    }
}

void creature_submerge_after_move(struct Thing *thing)
{
    if (netstate_is_client())
        return;
    struct CreatureControl *cctrl = sub_cctrl(thing);
    if (cctrl == NULL)
        return;
    if (flag_is_set(cctrl->stateblock_flags, CCSpl_Submerged))
    {
        if (creature_is_dying(thing))
        {
            struct Thing *prey = sub_victim(thing, cctrl);
            if (!thing_is_invalid(prey))
                sub_release(prey);
            sub_release(thing);
            return;
        }
        sub_turn_creature(thing, cctrl);
        return;
    }
    if (flag_is_set(cctrl->stateblock_flags, CCSpl_Dragged))
    {
        /* held: still held by one that is dragging it? */
        struct Thing *holder = thing_get(cctrl->teleport_y);
        const int hp = creature_submerge_phase(holder);
        const struct CreatureControl *hctrl = sub_cctrl(holder);
        const struct SubmergeRec *hr = (hctrl != NULL) ? sub_rec(holder) : NULL;
        if ((hctrl == NULL) || (hr == NULL) || ((hp != SubPh_Grab) && (hp != SubPh_Drag) && (hp != SubPh_Leap))
            || (hctrl->teleport_y != thing->index) || (hr->since == 0))
        {
            sub_release(thing);
            if (hctrl != NULL)
                sub_fight(thing, holder);
        }
        else
            sub_stop(thing);
        return;
    }
    /* a wild one goes under where it stands on water, when it has not fought for a while */
    if (!creature_submerge_model(thing->model) || !sub_wild(thing))
        return;
    struct SubmergeRec *r = sub_rec(thing);
    if (r == NULL)
        return;
    const uint32_t now = sub_turn();
    if ((cctrl->combat_flags != 0) || (thing->active_state == CrSt_CreatureInCombat) || (cctrl->stateblock_flags != 0))
    {
        r->last_fight = now;
        return;
    }
    if (((now + thing->index) % 10) != 0)
        return;
    if ((now - r->last_fight >= SUB_QUIET_TURNS) && sub_on_water(thing))
        creature_submerge_begin(thing, false);
}

#ifdef __cplusplus
}
#endif
