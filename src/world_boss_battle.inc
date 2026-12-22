/** @file world_boss_battle.inc
 * Endless world: the two portal parties and the Quakemaster's timed attacks.
 * Included by world_boss.c after the regular boss combat helpers.
 */

enum {
    WB_QUAKESTOMP_RADIUS = 2, WB_QUAKEWAVE_RADIUS = 10,
    WB_QUAKESTOMP_HIT = 14, WB_QUAKEWAVE_LANDING = 24, /* two turns per pose */
    WB_QUAKEWAVE_DURATION = 70, WB_QUAKEWAVE_PERIOD = 30, /* 3.5s and 1.5s at 20 turns/s */
    WB_QUAKESTOMP_DAMAGE = 500, WB_QUAKEWAVE_DAMAGE = 100,
    WB_FRACTURE_TURNS = 100,
};

static int wb_wave_roster(int kind, ThingModel *models)
{
    static const char *const heroes[] = {"MONK", "BARBARIAN", "GIANT", "THIEF", "THIEF"};
    const int count = kind ? 1 : 5;
    for (int k = 0; k < count*2; k++)
    {
        const char *name = kind ? "EARTH_ELEMENTAL" : heroes[k%count];
        const long model = get_id(creature_desc, name);
        if (model <= 0)
        {
            ERRORLOG("World boss: missing reinforcement %s", name);
            return 0;
        }
        models[k] = model;
    }
    return count;
}

/* The whole dungeon's raid budget can buy levels far above the boss.
 * Stop at its level so the picker also uses the capped party's power. */
static int wb_wave_strength(int kind, double budget, int boss_level, double *power)
{
    ThingModel models[10];
    int levels[10];
    int count = wb_wave_roster(kind, models);
    int level = 0;
    if (!count)
        return 0;
    for (int trial = 1; trial <= boss_level; trial++)
    {
        for (int k = 0; k < 2*count; k++)
            levels[k] = trial;
        double value = world_threat_band_power(count*2, models, levels);
        if (trial > 1 && value > budget)
            break;
        level = trial;
        if (power)
            *power = value;
    }
    return level;
}

static void wb_price_wave(int boss_level)
{
    double budget = 0;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
        if (game.world_boss_joined[p] == 1)
            budget += world_raid_budget(p);
    wb.wave_level = wb_wave_strength(game.world_boss_kind,budget,boss_level,NULL);
}

static void wb_portal_wave(int boss_level)
{
    MapSlabCoord x1, y1, x2, y2;
    if (!wb_engine_box(&x1, &y1, &x2, &y2))
        return;
    ThingModel models[10];
    const int count = wb_wave_roster(game.world_boss_kind,models);
    if (!wb.wave_level)
        wb_price_wave(boss_level); /* a save predating the portal parties */
    else if (wb.wave_level > boss_level)
        wb.wave_level = boss_level; /* an in-progress fight saved before the cap */
    int made = 0;
    for (int k = 0; k < 2*count; k++)
    {
        const int gate = wb_gate_x(k/count, x1, x2);
        struct Coord3d at = {0};
        at.x.val = subtile_coord_center(slab_subtile_center(gate)) + (k%count%3-1)*COORD_PER_STL;
        at.y.val = subtile_coord_center(slab_subtile_center(y1+6)) + (k%count/3)*COORD_PER_STL;
        struct Thing *t = create_thing_at_position_then_move_to_valid_and_add_light(&at, TCls_Creature, models[k], PLAYER_GOOD);
        if (!thing_exists(t))
            continue;
        init_creature_level(t, wb.wave_level-1);
        set_start_state(t);
        create_effect(&t->mappos,TngEff_RoomSparkeMedium,PLAYER_GOOD);
        made++;
    }
    SYNCLOG("World boss: wave %d: %d of %d at level %d", wb.waves, made, count*2, wb.wave_level);
}

/* Include resurrected heroes. Never give these heroes a route to a dungeon
 * or let a surviving Monk keep fighting during the loot phase. */
static void wb_portal_heroes(TbBool dismiss)
{
    if ((!WB_BLACKGLASS && !wb.waves) || (!dismiss && (game.play_gameturn%10 || (WB_BLACKGLASS && wb.abyss.stage < WB_THRONE))))
        return;
    const struct StructureList *list = get_list_for_thing_class(TCls_Creature);
    for (ThingIndex i = list->index; i; )
    {
        struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        i = t->next_of_class;
        if (t->index == wb_boss_idx || t->owner != PLAYER_GOOD || !world_apart_thing(t))
            continue;
        if (dismiss)
        {
            world_remove_thing_quietly(t);
            continue;
        }
        const struct CreatureControl *ctrl = creature_control_get_from_thing(t);
        if (creature_control_invalid(ctrl) || creature_is_dying(t) || creature_is_being_unconscious(t))
            continue;
        long best = LONG_MAX;
        struct Thing *target = INVALID_THING;
        for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
            for (int j = 0; game.world_boss_joined[p] == 1 && j < wb_pick_n[p]; j++)
            {
                struct Thing *pick;
                if (!wb_pick_alive(p,j,&pick) || creature_is_being_unconscious(pick))
                    continue;
                /* Support and healer Monks and Ghosts often have no combat target.
                 * Let nearby reinforcements trigger their circle. */
                if (!thing_is_picked_up(pick))
                    world_consecrate_combat_turn(pick, t);
                if (ctrl->combat_flags || ctrl->instance_id)
                    continue;
                long d = get_chessboard_distance(&t->mappos, &pick->mappos);
                if (d < best)
                {
                    best = d;
                    target = pick;
                }
            }
        if (thing_exists(target))
            wb_boss_goes_for(t,target);
    }
}

static struct Coord3d wb_radial(const struct Coord3d *from, int angle, int radius)
{
    struct Coord3d at = *from;
    at.x.val += distance_with_angle_to_coord_x(radius, angle);
    at.y.val += distance_with_angle_to_coord_y(radius, angle);
    at.z.val = get_floor_height_at(&at);
    return at;
}

static TbBool wb_floor(const struct Coord3d *at)
{
    const struct SlabMap *slb = get_slabmap_block(subtile_slab(at->x.stl.num), subtile_slab(at->y.stl.num));
    return !world_boss_throne_at(at->x.stl.num,at->y.stl.num) && !slabmap_block_invalid(slb) && (slb->kind == SlbT_PATH || slb->kind == SlbT_CLAIMED);
}

/* A puff expands for seven poses. Chips arc higher and land under
 * gravity. Both use a movable element rather than the sand footprint. */
static void wb_grit(const struct Coord3d *from, int direction, TbBool chip, int seed)
{
    const int anim = get_anim_id_(chip ? "WB_CHIP" : "WB_DUST");
    if (anim <= 0)
        return;
    const int angle = (direction + (seed%129)-64 + DEGREES_360) % DEGREES_360;
    struct Coord3d pos = wb_radial(from, angle, chip ? 150 + seed%175 : 60 + seed%125);
    if (!wb_floor(&pos))
        return;
    pos.z.val += 70 + seed%75;
    struct Thing *fleck = create_effect_element(&pos, TngEffElm_MedRock, PLAYER_GOOD);
    if (!thing_exists(fleck))
        return;
    set_thing_animation(fleck, anim, chip ? 0 : 128);
    fleck->anim_time = 0;
    fleck->current_frame = 0;
    fleck->sprite_size = chip ? 690 + seed%410 : 615 + seed%340;
    fleck->health = chip ? 15 : 13;
    fleck->fall_acceleration = chip ? 24 : 0;
    fleck->rendering_flags |= TRF_Unshaded;
    if (!chip)
        fleck->rendering_flags |= TRF_Transpar_8 | TRF_AnimateOnce;
    const int speed = chip ? 64 + seed%68 : 29 + seed%56;
    fleck->veloc_push_add.x.val = distance_with_angle_to_coord_x(speed, angle);
    fleck->veloc_push_add.y.val = distance_with_angle_to_coord_y(speed, angle);
    fleck->veloc_push_add.z.val = chip ? 127 + seed%63 : 17 + seed%18;
    fleck->state_flags |= TF1_PushAdd;
}

static void wb_eruption(const struct Coord3d *at, TbBool dent, int direction)
{
    const int anim = get_anim_id_(dent ? "WB_DENT" : "WB_SPIRE");
    if (anim <= 0 || !wb_floor(at))
        return;
    struct Thing *e = create_effect_element(at, TngEffElm_TinyRock, PLAYER_GOOD);
    if (thing_exists(e))
    {
        set_thing_animation(e,anim,0);
        e->fall_acceleration = 0;
        /* The streamed dent marks an impact on the floor. Never draw
         * the old camera-facing crater across the surrounding creatures. */
        e->rendering_flags |= dent ? TRF_Invisible : TRF_Unshaded;
        e->move_angle_xy = direction;
        e->health = dent ? WB_FRACTURE_TURNS : 24;
        e->sprite_size = 1;
    }
    if (dent && !direction)
        for (int i = 0; i < 32; i++)
        {
            const int angle = i*DEGREES_360/32;
            struct Coord3d pos = wb_radial(at, angle, WB_SLAB/2 + (i*181)%360);
            wb_grit(&pos, angle, i%2, i*397);
        }
}

#include "world_shatter.inc"

/* Ease each stone up and back into the floor. */
void world_boss_stone_turn(struct Thing *e)
{
    if (e->anim_speed)
        return;
    if (e->model != TngEffElm_TinyRock)
    {
        const char *name = get_effect_element_model_stats(e->model)->code_name;
        const int age = game.play_gameturn - e->creation_turn;
        if (!strcmp(name,"EFFECTELEMENT_SHATTER_FISSURE"))
            shatter_row(e,age);
        else if (!strcmp(name,"EFFECTELEMENT_SHATTER_SPIRE"))
            shatter_spire(e,age);
        return;
    }
    if (!world_mode_active() || !world_apart_thing(e))
        return;
    if (e->anim_sprite != get_anim_id_("WB_SPIRE"))
        return;
    const int age = game.play_gameturn - e->creation_turn;
    /* One travelling ring, measured from the original footfall. Its
     * outward-leaning facets reach full height at one slab, sink at two. */
    struct Coord3d pos = wb_radial(&wb.origin,e->move_angle_xy,WB_QUAKESTOMP_RADIUS*WB_SLAB*age/24);
    if (!wb_floor(&pos))
    {
        e->health = 0;
        return;
    }
    move_thing_in_map(e,&pos);
    /* Stagger emissions around the moving rim. Dust trails behind
     * the rock while chips fly out beyond it. */
    const int spoke = (e->move_angle_xy*24 + DEGREES_360/2)/DEGREES_360;
    const int seed = spoke*397 + age*193;
    if (age >= 4 && age <= 21 && (age + spoke*5)%9 == 0)
        wb_grit(&pos, e->move_angle_xy, false, seed);
    if (age >= 5 && age <= 18 && (age + spoke*3)%7 == 0)
        wb_grit(&pos, e->move_angle_xy, true, seed);
    const int t = max(0,100-abs(12-age)*100/12);
    /* The grainy rocks are baked at 56 rather than 128 pixels. */
    const int peak = 1200;
    e->sprite_size = max(1, (int)((int64_t)peak*t*t*(300-2*t)/1000000));
    if (t < 50)
        e->rendering_flags |= TRF_Transpar_4;
    else
        e->rendering_flags &= ~TRF_Transpar_Flags;
}

TbBool world_boss_cast_animation(struct Thing *t)
{
    if (WB_BLACKGLASS && wb.abyss.defeated && world_boss_is_active(t))
    {
        t->rendering_flags |= TRF_Invisible;
        return true;
    }
    if (!wb.cast || !world_mode_active() || game.world_boss_phase != WBP_Fight ||
        t->index != game.world_boss_thing || t->health < 0 || creature_is_dying(t))
        return false;
    const int id = get_anim_id_(WB_BLACKGLASS ? "WB_MORPH" : wb.cast == 2 ? "WB_QUAKE" : "WB_STOMP");
    if (id <= 0)
        return false;
    if (t->anim_sprite != id)
        set_thing_animation(t,id,0);
    const int frame = (game.play_gameturn-wb.begin)/2;
    t->current_frame = min(frame, (int)t->max_frames-1);
    t->anim_time = t->current_frame*256;
    return true;
}

/* The marker and its creation turn travel with the arena to clients. The
 * next cast is at least 150 turns away, so the two decals never overlap. */
int world_boss_fracture(struct Coord3d *origin, int *age)
{
    if (game.world_boss_kind != 1 || game.world_boss_phase != WBP_Fight || !world_mode_active())
        return 0;
    const int dent = get_anim_id_("WB_DENT");
    for (ThingIndex i = get_list_for_thing_class(TCls_EffectElem)->index; i; )
    {
        const struct Thing *e = thing_get(i);
        if (thing_is_invalid(e))
            break;
        i = e->next_of_class;
        if (e->model != TngEffElm_TinyRock || e->anim_sprite != dent || !world_apart_thing(e))
            continue;
        *origin = e->mappos;
        *age = game.play_gameturn - e->creation_turn;
        if (*age >= 0 && *age < WB_FRACTURE_TURNS)
            return e->move_angle_xy ? WB_QUAKESTOMP_RADIUS : WB_QUAKEWAVE_RADIUS;
    }
    return 0;
}

int world_boss_tremble(const struct Coord3d *camera)
{
    struct Coord3d at;
    int age;
    const int slam = shatter_tremble(camera);
    if (!camera || !wb_me_at_fight() || world_boss_fracture(&at,&age) != WB_QUAKEWAVE_RADIUS ||
        age >= WB_QUAKEWAVE_DURATION || get_2d_distance(camera,&at) > WB_QUAKEWAVE_RADIUS*WB_SLAB)
        return slam;
    /* Heavy landing, sustained rumble, then release over the last 0.3s. */
    return max(slam,(46 + max(0, 36-age*4)) * min(6, WB_QUAKEWAVE_DURATION-age) / 6);
}

static TbBool wb_quaking(void)
{
    return wb.quakewave && game.play_gameturn - wb.quakewave < WB_QUAKEWAVE_DURATION;
}

/* The visible outer split in each 22.5 degree sector, clockwise from
 * north, as a percentage of the spell radius. Measured on wb_make_crust
 * at cavity >= 100/255. Keep simulation independent of shaders and floats. */
static void wb_begin_push(struct Thing *t, int k, int radius)
{
    static const uint8_t tips[16] = {60,93,80,76,71,91,84,85,76,66,85,70,67,80,81,72};
    const int r = get_2d_distance(&wb.origin,&t->mappos);
    const int angle = r ? get_angle_xy_to(&wb.origin,&t->mappos) : (t->index*791)&ANGLE_MASK;
    const int sector = ((angle + DEGREES_360/32) & ANGLE_MASK)/(DEGREES_360/16);
    const int target = world_creature_is_heavy(t) ? r+2*WB_SLAB :
        min(radius,max(r+COORD_PER_STL,radius*tips[sector]/100));
    if (target <= r)
        return;
    wb.push_to[t->owner][k] = target;
    t->pushed_by_player = PLAYER_GOOD;
    t->last_turn_pushed = game.play_gameturn;
}

/* Slide outward at most one subtile a turn, easing into the last slab.
 * Only the horizontal step changes. The usual wall and door checks run
 * after this, and a stopped throw cannot keep reapplying on later pulses. */
TbBool world_boss_push_step(const struct Thing *thing, int32_t *vx, int32_t *vy)
{
    if (!wb.impact_turn || game.world_boss_phase != WBP_Fight ||
        game.play_gameturn-wb.impact_turn > 36 || netstate_is_client()) /* mp: server */
        return false;
    const PlayerNumber p = thing->owner;
    const int k = wb_pick_of(p,thing->index,thing->creation_turn);
    if (k < 0 || !wb.push_to[p][k])
        return false;
    const int r = get_2d_distance(&wb.origin,&thing->mappos);
    const int left = wb.push_to[p][k]-r;
    if (left <= 0 || thing->health < 0 || creature_is_being_unconscious(thing) || !world_apart_thing(thing))
    {
        wb.push_to[p][k] = 0;
        return false;
    }
    const int speed = min(left,min(MAX_VELOCITY,80+left/4));
    const int angle = r ? get_angle_xy_to(&wb.origin,&thing->mappos) : (thing->index*791)&ANGLE_MASK;
    *vx = distance_with_angle_to_coord_x(speed,angle);
    *vy = distance_with_angle_to_coord_y(speed,angle);
    if (speed == left)
        wb.push_to[p][k] = 0;
    return true;
}

/* Pulses are anchored to the landing. A creature crossing the edge flees
 * immediately but can only take damage on the same beats as the others. */
static void wb_shock_targets(TbBool quakewave)
{
    const int age = quakewave ? game.play_gameturn - wb.quakewave : 0;
    const int radius = (quakewave ? WB_QUAKEWAVE_RADIUS : WB_QUAKESTOMP_RADIUS)*WB_SLAB;
    int struck = 0;
    int lost = 0;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
        for (int k = 0; game.world_boss_joined[p] == 1 && k < wb_pick_n[p]; k++)
        {
            struct Thing *t;
            if (!wb_pick_alive(p,k,&t) || creature_is_being_unconscious(t) ||
                get_2d_distance(&t->mappos,&wb.origin) > radius)
                continue;
            const int bit = 1 << (k%8);
            uint8_t *hit = &wb.quakewave_hit[p][k/8];
            const TbBool fresh = !quakewave || !(*hit & bit);
            if (quakewave)
                *hit |= bit;
            if (age % WB_QUAKEWAVE_PERIOD == 0)
            {
                const HitPoints dealt = apply_unarmoured_damage_to_creature(t,
                    quakewave ? WB_QUAKEWAVE_DAMAGE : WB_QUAKESTOMP_DAMAGE, PLAYER_GOOD);
                if (dealt > 0)
                {
                    if (!age && t->health >= 0)
                        wb_begin_push(t,k,radius);
                    struck++;
                    lost += dealt;
                    t->creature.health_bar_turns = 12;
                    /* The impact follows a damaged creature's position, even
                     * at the edge. A blocked pulse produces no hit flash. */
                    struct Coord3d hit_at = t->mappos;
                    hit_at.z.val += t->clipbox_size_z/2;
                    create_effect_element(&hit_at,TngEffElm_TinyFlash1,PLAYER_GOOD);
                }
            }
            if (!quakewave || t->health < 0 || (!fresh && age%10))
                continue;
            if (!(t->alloc_flags & TAlF_IsControlled) &&
                get_creature_state_besides_interruptions(t) != CrSt_CreatureEscapingDeath &&
                cleanup_current_thing_state(t) && setup_move_out_of_cave_in(t))
                t->continue_state = CrSt_CreatureEscapingDeath;
            wb_grit(&t->mappos, k*DEGREES_45 % DEGREES_360, false, k*397);
        }
    if (age % WB_QUAKEWAVE_PERIOD == 0)
        SYNCLOG("World boss: %s hits %d at +%d, %d HP lost",quakewave ? "Quakewave" : "Quakestomp",struck,age,lost);
}

/* Lift small clods and dust along the moving front, with smaller
 * aftershocks kicking grit back up out of the ruptured earth. */
static void wb_quakewave_debris(int age)
{
    const int beat = age % WB_QUAKEWAVE_PERIOD;
    if (beat >= 10)
        return;
    const int spokes = age < WB_QUAKEWAVE_PERIOD ? 10 : 5;
    for (int i=0; i<spokes; ++i)
    {
        const int seed = (i+1)*913 + age*271;
        const int angle = (i*DEGREES_360/spokes + age*137 + seed%131) % DEGREES_360;
        const int dist = WB_QUAKEWAVE_RADIUS*WB_SLAB*(beat*10+seed%9+1)/100;
        struct Coord3d at = wb_radial(&wb.origin,angle,dist);
        if (wb_floor(&at))
            wb_grit(&at,angle,(i+beat)%3 == 0,seed);
    }
}

static void wb_slam(struct Thing *boss, TbBool quakewave)
{
    wb.impact_turn = game.play_gameturn;
    memset(wb.push_to,0,sizeof(wb.push_to));
    wb.origin = boss->mappos;
    wb.origin.z.val = get_floor_height_at(&wb.origin);
    wb_eruption(&wb.origin,true,quakewave ? 0 : DEGREES_180);
    if (quakewave)
    {
        wb.quakewave = game.play_gameturn;
        memset(wb.quakewave_hit, 0, sizeof(wb.quakewave_hit));
        thing_play_sample(boss, get_power_model_stats(PwrK_CAVEIN)->select_sound_idx, 25, 0, 3, 0, 2, FULL_LOUDNESS);
    }
    wb_shock_targets(quakewave);
}

static TbBool wb_quakemaster_turn(struct Thing *boss, long distance)
{
    if (game.world_boss_kind != 1)
        return false;
    if (!wb.cast)
    {
        if ((GameTurnDelta)(game.play_gameturn-wb.next) < 0 ||
            creature_control_get_from_thing(boss)->instance_id || distance > (wb.next_cast ? WB_QUAKEWAVE_RADIUS : WB_QUAKESTOMP_RADIUS)*WB_SLAB)
            return false;
        wb.cast = wb.next_cast ? 2 : 1;
        wb.next_cast = !wb.next_cast;
        wb.begin = game.play_gameturn;
        wb.next = wb.begin + 160;
    }
    const int age = game.play_gameturn - wb.begin;
    const TbBool jump = wb.cast == 2;
    if (age == (jump ? WB_QUAKEWAVE_LANDING : WB_QUAKESTOMP_HIT))
        wb_slam(boss,jump);
    if (!jump && age == WB_QUAKESTOMP_HIT)
        for (int i = 0; i < 24; i++)
            wb_eruption(&wb.origin,false, DEGREES_360*i/24);
    if (age >= (jump ? 35 : 25))
        wb.cast = 0;
    return true;
}
