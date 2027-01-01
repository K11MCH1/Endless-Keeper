/** @file world_boss_rules.inc
 * Endless world: play a complete Circle encounter, sample the actual map,
 * creatures and objects, then take one gem through the Hand.
 */
/* Check the hit timer immediately after a damaging collision. Only these
 * probes bypass dodging and Rebound, leaving the boss's spells intact. */
static int rt_boss_hit(struct Thing *attacker, struct Thing *victim, ThingModel weapon)
{
    HitPoints hp = victim->health;
    struct Coord3d at = victim->mappos;
    struct Thing *shot = create_shot(&at, weapon, attacker->owner);
    if (!thing_exists(shot))
        return -1;
    shot->parent_idx = attacker->index;
    shot->shot.damage = 45;
    shot->shot.hit_type = THit_CrtrsOnlyNotOwn;
    struct ShotConfigStats *stats = get_shot_model_stats(weapon);
    const uint32_t flags = stats->model_flags;
    const int push=stats->push_on_hit;
    const int vx=victim->veloc_push_add.x.val;
    stats->push_on_hit=40;
    shot->velocity.x.val=128;
    stats->model_flags |= ShMF_NeverBlock | ShMF_ReboundImmune;
    shot_hit_creature_at(shot, victim, &at);
    stats->model_flags = flags;
    stats->push_on_hit=push;
    if (thing_exists(shot) && thing_is_shot(shot))
        delete_thing_structure(shot, 0);
    if (world_boss_resists_flinch(victim) && victim->veloc_push_add.x.val!=vx)
        return -2;
    return victim->health < hp ? creature_control_get_from_thing(victim)->frozen_on_hit : -1;
}

static void rt_boss_immunity(PlayerNumber p, struct Thing *boss, struct Thing *reinforcement)
{
    struct Coord3d at = boss->mappos;
    struct Thing *caster = create_creature(&at, get_id(creature_desc,"MONK"), p);
    if (!thing_exists(caster) || !thing_exists(reinforcement))
    {
        rt_check("circle", false, "missing caster or portal hero");
        return;
    }
    init_creature_level(caster, 9);
    move_thing_in_map(reinforcement, &at);
    const int casts = world_consecrate_casts(NULL,NULL);
    world_consecrate_combat_turn(caster, boss);
    const int wasted = world_consecrate_casts(NULL,NULL) - casts;
    struct Coord3d edge=at;
    edge.x.val+=2*COORD_PER_SLB+1;
    move_thing_in_map(reinforcement,&edge);
    world_consecrate_combat_turn(caster,reinforcement);
    const int early=world_consecrate_casts(NULL,NULL)-casts;
    --edge.x.val;
    move_thing_in_map(reinforcement,&edge);
    world_consecrate_combat_turn(caster,reinforcement);
    const int total = world_consecrate_casts(NULL,NULL) - casts;
    const int boundary=world_consecrate_silenced(reinforcement);
    move_thing_in_map(reinforcement,&at);
    const int leader = world_consecrate_blocks_instance(boss, CrInst_FIREBALL);
    const int hero = world_consecrate_blocks_instance(reinforcement, CrInst_FIREBALL);
    ++edge.x.val;
    move_thing_in_map(reinforcement,&edge);
    const int outside=world_consecrate_silenced(reinforcement);
    move_thing_in_map(reinforcement,&at);
    rt_check("radius",!early && !outside && boundary,"early %d at two slabs %d beyond %d",early,boundary,outside);
    rt_check("circle", !wasted && total == 1 && !leader && hero,
        "casts on boss %d total %d, spell blocked on boss %d portal hero %d", wasted,total,leader,hero);
    int melee = rt_boss_hit(caster,boss,ShM_SwingSword);
    int ranged = rt_boss_hit(caster,boss,ShM_Arrow);
    int guard_melee = rt_boss_hit(caster,reinforcement,ShM_SwingSword);
    int guard_arrow = rt_boss_hit(caster,reinforcement,ShM_Arrow);
    int ordinary = rt_boss_hit(reinforcement,caster,ShM_Arrow);
    rt_check("flinch", melee == 0 && ranged == 0 && guard_melee == 0 && guard_arrow == 0 && ordinary > 0,
        "hit timers after damage: sword %d arrow %d guard %d/%d ordinary creature %d (-1 no damage, -2 recoil)",
        melee,ranged,guard_melee,guard_arrow,ordinary);
    world_remove_thing_quietly(caster);
}

/* Hold a Knight's opponent two slabs away behind another fighter. Both
 * are genuine expedition members. Only the near one is in melee reach. */
static void rt_boss_pursuit(struct Thing *boss,PlayerNumber p,int age)
{
    static ThingIndex far_idx,near_idx;
    static struct Coord3d centre;
    static int changed;
    if (age>90 || changed)
        return;
    struct CreatureControl *ctrl=creature_control_get_from_thing(boss);
    if (!age)
    {
        centre=boss->mappos;
        for (ThingIndex i=get_list_for_thing_class(TCls_Creature)->index;i;)
        {
            struct Thing *t=thing_get(i);
            i=t->next_of_class;
            if (t->owner!=p || !world_apart_thing(t))
                continue;
            if (!far_idx)
                far_idx=t->index;
            else
            {
                near_idx=t->index;
                break;
            }
        }
    }
    struct Thing *farther=thing_get(far_idx), *closer=thing_get(near_idx);
    if (!thing_exists(farther) || !thing_exists(closer))
        return;
    if (age && ctrl->combat_flags && ctrl->combat.battle_enemy_idx==near_idx)
        changed=age;
    if (changed || age==90)
    {
        rt_check("pursuit",changed>=40 && changed<=90,"reachable neighbour targeted at turn %d",changed);
        return;
    }
    struct Coord3d pos=centre;
    move_thing_in_map(boss,&pos);
    pos.y.val+=2*COORD_PER_SLB;
    move_thing_in_map(farther,&pos);
    pos.y.val=centre.y.val+(boss->clipbox_size_xy+closer->clipbox_size_xy)/2+80;
    move_thing_in_map(closer,&pos);
    if (!age)
        set_creature_in_combat_to_the_death(boss,farther,AttckT_Melee);
}

/* A full level-25 roster. Cross all three thresholds before the armies
 * meet and inspect the actual creatures from both gates. */
static void rt_lord_high(void)
{
    const PlayerNumber p = rt_human();
    if (p < 0)
        return;
    if (game.play_gameturn == 50)
    {
        for (int i=0; i<5; ++i)
            rt_give(p,"ORC",5,25);
        rt_give(p,"DARK_MISTRESS",5,25);
    }
    if (game.world_boss_phase != WBP_Fight || !game.world_boss_thing)
        return;
    struct Thing *boss = thing_get(game.world_boss_thing);
    if (!thing_exists(boss))
        return;
    int fighters=0, heroes=0, wrong=0, highest=0;
    for (ThingIndex i=get_list_for_thing_class(TCls_Creature)->index; i; )
    {
        struct Thing *c=thing_get(i);
        i=c->next_of_class;
        if (c==boss || !world_apart_thing(c))
            continue;
        const int level=creature_control_get_from_thing(c)->exp_level+1;
        if (c->owner==p && level==25)
            fighters++;
        if (c->owner==PLAYER_GOOD)
        {
            heroes++;
            /* Thieves keep their own lower growth limit. */
            wrong += level != min(20,creature_levels_count(c));
            highest=max(highest,level);
        }
    }
    if (!heroes)
    {
        boss->health=creature_control_get_from_thing(boss)->max_health/12;
        return;
    }
    const int leader=creature_control_get_from_thing(boss)->exp_level+1;
    rt_check("levels",fighters==30 && leader==20 && heroes==30 && !wrong && highest==20,
        "%d level-25 fighters, boss %d, %d heroes up to level %d, %d wrong",fighters,leader,heroes,highest,wrong);
    rt_done();
}

static void rt_encounter(void)
{
    static GameTurn start, loot;
    static TbBool stomp, jump, dent, stone;
    static ThingIndex spare;
    static int rise, peak, sink, outer, puffs, chips;
    static int pulses, quake_turns;
    static TbBool stomp_damage, unexpected;
    static int push[2][2];
    static int start_radius[2][2];
    static ThingIndex sample[2][2];
    static struct Coord3d stomp_at;
    static int initial;
    const TbBool high_army = strcmp(rt_scen()->name,"quakehigh") == 0;
    const int second = high_army || strcmp(rt_scen()->name,"quake") == 0;
    const PlayerNumber p = rt_human();
    if (p < 0)
        return;
    const GameTurn now = game.play_gameturn;
    if (now == 50)
    {
        const int level = second && !high_army ? 6 : 25;
        rt_give(p,"ORC",second ? 3 : 4,level);
        if (second)
            rt_give(p,"BILE_DEMON",1,level);
    }
    if (now > 7000)
    {
        rt_check("finished", false, "timeout, phase %d", game.world_boss_phase);
        rt_done();
        return;
    }
    if (game.world_boss_phase == WBP_Fight && game.world_boss_thing)
    {
        struct Thing *t = thing_get(game.world_boss_thing);
        if (!thing_exists(t))
            return;
        if (!start)
            start = now;
        int age = now-start;
        const int x = subtile_slab(t->mappos.x.stl.num), y = subtile_slab(t->mappos.y.stl.num);
        if (!age)
        {
            int area=0, gates=0, south=0, sides=0;
            int lv = creature_control_get_from_thing(t)->exp_level+1;
            rt_check("leader", t->model == get_id(creature_desc,second ? "GIANT" : "KNIGHT") && lv == (high_army ? 25 : 20) &&
                t->sprite_size == game.conf.crtr_conf.sprite_size*350/100, "%s level %d size %d",thing_model_name(t),lv,t->sprite_size);
            rt_check("combat", calculate_correct_creature_strength(t) == compute_creature_max_strength(second ? 100 : 150, lv-1) &&
                world_boss_damage_percent(t) == 50, "strength %ld, damage %d%%",
                calculate_correct_creature_strength(t), (int)world_boss_damage_percent(t));
            for (int j=-16; j<=16; j++)
                for (int i=-16; i<=16; i++)
                {
                    const struct SlabMap *sl = get_slabmap_block(x+i,y+j);
                    if (sl->kind == SlbT_PATH || sl->kind == SlbT_CLAIMED)
                    {
                        area++;
                        if (second && j > -15 ? sl->kind != SlbT_PATH : slabmap_owner(sl) != PLAYER_GOOD)
                            area = -2000;
                    }
                }
            for (ThingIndex i=get_list_for_thing_class(TCls_Object)->index; i; )
            {
                struct Thing *o=thing_get(i);
                i=o->next_of_class;
                if (o->model==get_id(object_desc,"HERO_GATE") && world_apart_thing(o) &&
                    (int)subtile_slab(o->mappos.y.stl.num)==y-10 && abs((int)subtile_slab(o->mappos.x.stl.num)-x)==10)
                    gates++;
            }
            rt_check("court",area>=961 && area<1089 && gates==2,"%d floor slabs and %d gates",area,gates);
            for (ThingIndex i=get_list_for_thing_class(TCls_Creature)->index; i; )
            {
                struct Thing *c=thing_get(i);
                i=c->next_of_class;
                if (c->owner==p && world_apart_thing(c) && (int)subtile_slab(c->mappos.y.stl.num)>=y+10)
                {
                    int dx=(int)subtile_slab(c->mappos.x.stl.num)-x;
                    sides|=1<<((dx>0)*2+(abs(dx)>6));
                    south++;
                }
            }
            rt_check("south",south==4 && sides==15,"%d arrivals, groups %d",south,sides);
        }
        if (!second)
            rt_boss_pursuit(t,p,age);
        /* Hold a long fight while sampling the animations. Then skip
         * across two thresholds and heal past both before the final hit. */
        if (age < 520)
            t->health = 1000000;
        if (age == 520)
            t->health = 390000;
        if (age == 522)
            t->health = 850000;
        if (age == 523)
            t->health = 90000;
        struct Coord3d impact;
        int elapsed = -1;
        const int radius = second ? world_boss_fracture(&impact,&elapsed) : 0;
        if (radius == 10)
        {
            quake_turns++;
            dent |= !elapsed && t->anim_sprite == get_anim_id_("WB_QUAKE") &&
                t->current_frame >= 11 && t->current_frame <= 12;
        }
        struct Thing *reinforcement = INVALID_THING;
        int counts[5]={0};
        /* Put one of each weight on opposite sides just before contact.
         * Measure map positions after movement and collision resolution. */
        const int cast = t->anim_sprite == get_anim_id_("WB_QUAKE");
        const TbBool line_up = second && !radius && (cast ? t->current_frame == 10 :
            t->anim_sprite == get_anim_id_("WB_STOMP") && t->current_frame == 5);
        int placed = 0;
        const char *const kinds[]={"MONK","BARBARIAN","GIANT","THIEF","EARTH_ELEMENTAL"};
        for (ThingIndex i=get_list_for_thing_class(TCls_Creature)->index; i; )
        {
            struct Thing *c=thing_get(i);
            i=c->next_of_class;
            if (!world_apart_thing(c) || c==t)
                continue;
            if (c->owner==p)
            {
                const int heavy = c->model == get_id(creature_desc,"BILE_DEMON");
                if (line_up && !(placed & (1<<heavy)) && !start_radius[cast][heavy])
                {
                    struct Coord3d pos = t->mappos;
                    pos.x.val += heavy ? COORD_PER_SLB : -COORD_PER_SLB;
                    pos.z.val = get_floor_height_at(&pos);
                    move_thing_in_map(c,&pos);
                    sample[cast][heavy] = c->index;
                    placed |= 1<<heavy;
                }
                const int wave = radius == 10;
                if (radius && sample[wave][heavy] == c->index)
                {
                    const int r = get_2d_distance(&impact,&c->mappos);
                    if (!elapsed)
                        start_radius[wave][heavy] = r;
                    if (elapsed > 0 && elapsed <= (wave && !heavy ? 32 : 10))
                        push[wave][heavy] = max(push[wave][heavy],r-(heavy ? start_radius[wave][heavy] : 0));
                }
                const HitPoints full = creature_control_get_from_thing(c)->max_health;
                /* We heal every turn, so measure a real loss on this turn
                 * before restoring the fixture. Check the two radii too. */
                if (radius == 2 && !elapsed && full-c->health == 500)
                    stomp_damage = true;
                if (radius == 10 && full-c->health == 100)
                {
                    if (elapsed == 0 || elapsed == 30 || elapsed == 60)
                        pulses |= 1 << (elapsed/30);
                    else
                        unexpected = true;
                }
                c->health = full;
            }
            else if (c->owner==PLAYER_GOOD)
            {
                reinforcement = c;
                for (int j=0;j<5;j++)
                    counts[j]+=c->model==get_id(creature_desc,kinds[j]);
            }
        }
        if (second)
        {
            stomp |= t->anim_sprite==get_anim_id_("WB_STOMP") && t->current_frame>=4;
            jump |= t->anim_sprite==get_anim_id_("WB_QUAKE") && t->current_frame>=7;
            int cloud_count = 0, chip_count = 0;
            const int dust_id = get_anim_id_("WB_DUST"), chip_id = get_anim_id_("WB_CHIP");
            for (ThingIndex i=get_list_for_thing_class(TCls_EffectElem)->index; i; )
            {
                const struct Thing *e=thing_get(i);
                i=e->next_of_class;
                if (e->model == TngEffElm_TinyRock && e->anim_sprite == get_anim_id_("WB_SPIRE"))
                {
                    int ticks = now - e->creation_turn;
                    if (ticks <= 1)
                        stomp_at = t->mappos;
                    if (ticks == 5)
                        rise = max(rise, (int)e->sprite_size);
                    if (ticks == 12)
                        peak = max(peak, (int)e->sprite_size);
                    if (ticks == 20)
                    {
                        sink = max(sink, (int)e->sprite_size);
                        int r = get_2d_distance(&e->mappos,&stomp_at);
                        if (r >= COORD_PER_SLB*3/2 && r <= 2*COORD_PER_SLB)
                            outer |= 1 << ((e->mappos.x.val > stomp_at.x.val) + 2*(e->mappos.y.val > stomp_at.y.val));
                    }
                }
                if (stomp && !jump && e->model == TngEffElm_MedRock &&
                    e->mappos.z.val > get_floor_height_at(&e->mappos) + COORD_PER_STL &&
                    get_2d_distance(&e->mappos, &stomp_at) > COORD_PER_SLB)
                {
                    cloud_count += e->anim_sprite == dust_id && e->current_frame >= 1;
                    chip_count += e->anim_sprite == chip_id;
                }
                if (e->sprite_size > 200 && world_apart_thing(e))
                    stone |= e->anim_sprite==get_anim_id_("WB_SPIRE");
            }
            puffs = max(puffs,cloud_count);
            chips = max(chips,chip_count);
        }
        if (age==525)
        {
            rt_check("waves",second ? counts[4]==6 :
                counts[0]==6 && counts[1]==6 && counts[2]==6 && counts[3]==12,
                "monks %d barbarians %d giants %d thieves %d elementals %d",counts[0],counts[1],counts[2],counts[3],counts[4]);
            if (second)
                rt_check("impacts",stomp_damage && pulses == 7 && !unexpected && quake_turns == 100,
                    "500 at stomp %d, 100 at landing, +30, +60 mask %d, offbeat %d, fissure turns %d",
                    stomp_damage,pulses,unexpected,quake_turns);
            if (second)
                rt_check("knockback",push[0][0] >= COORD_PER_SLB*13/10 && push[0][0] < 3*COORD_PER_SLB &&
                    push[1][0] >= 5*COORD_PER_SLB && push[1][0] <= 11*COORD_PER_SLB &&
                    abs(push[0][1]-2*COORD_PER_SLB) <= COORD_PER_SLB/2 &&
                    abs(push[1][1]-2*COORD_PER_SLB) <= COORD_PER_SLB/2,
                    "Quakestomp / Quakewave, Orc radius %d / %d, Bile Demon travel %d / %d, slab %d",
                    push[0][0],push[1][0],push[0][1],push[1][1],COORD_PER_SLB);
            if (second)
                rt_check("casts",stomp && jump && stone && dent,"stomp %d jump %d outward rocks %d dent %d",stomp,jump,stone,dent);
            if (second)
                rt_check("ring",rise > 0 && sink > 0 && peak > 2*rise && peak > 2*sink && outer == 15,
                    "rock sizes %d -> %d -> %d, outer quadrants %d", rise, peak, sink, outer);
            if (second)
                rt_check("debris",puffs >= 6 && chips >= 6,"airborne beyond first slab: %d dust puffs, %d chips",puffs,chips);
            rt_boss_immunity(p,t,reinforcement);
            kill_creature(t,INVALID_THING,p,CrDed_NoUnconscious);
        }
    }
    if (game.world_boss_phase == WBP_Loot)
    {
        if (!loot)
        {
            loot=now;
            initial=world_keepsake_count(p);
            game.world_boss_rep_closed[p]=1;
        }
        if (now-loot==10)
        {
            int n=0, high=0, books=0;
            struct Thing *first=INVALID_THING;
            for (ThingIndex i=get_list_for_thing_class(TCls_Object)->index; i; )
            {
                struct Thing *obj=thing_get(i);
                i=obj->next_of_class;
                if (world_boss_loot_owner(obj)!=p)
                    continue;
                if (obj->model==world_progress_book_model() && obj->custom_box.box_circle==second+1)
                    books++;
                if (world_keepsake_gem_grade(obj)!=second+1)
                    continue;
                if (!n)
                    first=obj;
                else
                    spare=obj->index;
                n++;
                high+=obj->mappos.z.val-get_floor_height_at(&obj->mappos)>300;
            }
            rt_check("loot",n>=2 && n<=4 && n==high && books>0,"%d gems, %d airborne, %d matching books",n,high,books);
            if (thing_exists(first))
                use_power_hand(p,first->mappos.x.stl.num,first->mappos.y.stl.num,first->index);
            rt_check("hand",world_keepsake_count(p)==initial+1,"inventory %d -> %d",initial,world_keepsake_count(p));
        }
    }
    if (loot && game.world_boss_phase < WBP_Fight)
    {
        struct Thing *g=thing_get(spare), *heart=find_players_dungeon_heart(p);
        int d=thing_exists(g) && thing_exists(heart) ? get_chessboard_distance(&g->mappos,&heart->mappos) : -1;
        rt_check("finished",d>=0 && d<=3*COORD_PER_STL && world_keepsake_gem_grade(g)==second+1,"untaken gem at distance %d from Heart",d);
        int before = world_keepsake_count(p);
        TbBool reachable = false;
        if (thing_exists(g) && d >= 0)
        {
            struct Thing *target = get_nearest_thing_for_hand_or_slap(p, g->mappos.x.val, g->mappos.y.val);
            reachable = target == g && can_thing_be_picked_up_by_player(g,p);
            if (reachable)
                use_power_hand(p,g->mappos.x.stl.num,g->mappos.y.stl.num,g->index);
        }
        rt_check("loose", reachable && world_keepsake_count(p) == before+1,
            "ground target %d inventory %d -> %d", reachable, before, world_keepsake_count(p));
        rt_done();
    }
}

/* Exercise the southern barrier before either ward can fall, including
 * movement and projectiles which would normally ignore an enemy door. */
static void rt_keep_seal(PlayerNumber p,int cx,int cy)
{
    struct Thing *door=get_door_for_position(slab_subtile_center(cx),slab_subtile_center(cy+45));
    if (!thing_exists(door) || !undead_sealed(door))
    {
        rt_check("seal",false,"no sealed south entrance");
        return;
    }
    const HitPoints hp=door->health;
    struct Coord3d at=door->mappos, next;
    at.y.val+=COORD_PER_SLB/2+32;
    at.z.val=get_floor_height_at(&at);
    struct Thing *probe=create_creature(&at,get_id(creature_desc,"ORC"),p);
    TbBool stopped=false, rejected=false, absorbed=false;
    if (thing_exists(probe))
    {
        probe->movement_flags|=TMvF_GoThroughWalls;
        probe->velocity.y.val=-180;
        stopped=!get_creature_move_position(probe,&next,true);
        rejected=!set_creature_door_combat(probe,door);
        world_remove_thing_quietly(probe);
    }
    at.z.val+=160;
    struct Thing *shot=create_shot(&at,ShM_Arrow,p);
    if (thing_exists(shot))
    {
        shot->movement_flags|=TMvF_GoThroughWalls;
        shot->velocity.y.val=shot->veloc_base.y.val=-180;
        shot->health=30;
        absorbed=update_shot(shot)==TUFRet_Deleted;
        if (!absorbed && thing_exists(shot))
            delete_thing_structure(shot,0);
    }
    apply_damage_to_thing(door,hp+100,p);
    destroy_door(door);
    rt_check("seal",stopped && rejected && absorbed && thing_exists(door) && door->health==hp && undead_sealed(door),
        "movement blocked %d attack rejected %d shot absorbed %d HP %d -> %d",stopped,rejected,absorbed,hp,door->health);
}

static int rt_mist_cell(const struct Coord3d *pos,const struct Coord3d *origin,int w,int h)
{
    int x=subtile_slab(pos->x.stl.num)-subtile_slab(origin->x.stl.num);
    int y=subtile_slab(pos->y.stl.num)-subtile_slab(origin->y.stl.num);
    return x>=0 && y>=0 && x<w && y<h ? x+w*y : -1;
}

/* Move staged creatures between rooms as instantly as wb_move_to does.
 * The client must not draw a walk across the intervening walls. */
static void rt_abyss_place(struct Thing *t,const struct Coord3d *pos)
{
    move_thing_in_map(t,pos);
    reset_interpolation_of_thing(t);
}

static void rt_abyss_view(const struct Coord3d *view)
{
    int user=builtin_server_owner_user();
    if (user<0)
        return;
    struct UserState *u=get_user_state(user);
    u->dungeon_camera.x=view->x.val;
    u->dungeon_camera.y=view->y.val;
    user_camera_jump(user,CJmp_Pose);
}

/* Drive the real routes. The rule fixture keeps the expedition alive and
 * removes extra Lord HP only after watching a full form and all three waves. */
static void rt_abyss(void)
{
    static int stages, doors_ok=1, mid, morph, wolf, wave, guards, level, leader, throne;
    static int start_x,start_y;
    static GameTurn arrival;
    static int hidden,waiting,early_attack;
    static GameTurn final_room,first_morph,second_morph;
    static int opened, attacked, seen_gate, decayed, overdue, teleported;
    static GameTurn fell[7];
    static int petals, checked, released, full_health;
    static int clouds, escape_level, distant;
    static ThingIndex escape;
    static GameTurn escape_end;
    static struct Coord3d escape_pos, departure;
    static int dying,fall,approached,defenders,ghosts,zombies,undead,breached;
    static TbBool lord_returned;
    static ThingIndex victim;
    static int original_level, full_hp, casts;
    static TbBool drained_before_expiry;
    static struct { ThingIndex index; int level,hp,cheers; } base[24];
    static int samples;
    static struct Coord3d dest;
    static GameTurn warp;
    static GameTurn loot;
    PlayerNumber p=rt_human();
    if (p<0)
        return;
    GameTurn now=game.play_gameturn;
    if (now==50)
    {
        game.conf.rules[PLAYER_GOOD].creature.body_remains_for=100;
        rt_give(p,"ORC",12,75);
        rt_give(p,"BILE_DEMON",6,75);
        rt_give(p,"DARK_MISTRESS",6,75);
        rt_check("bands",world_threat_equivalent_level(p,20,40)==40 &&
            world_threat_equivalent_level(p,40,60)==60,"75 army, caps 40 and 60");
    }
    if (now>9500)
    {
        rt_check("finished",false,"timeout phase %d stages %d wolf %d",game.world_boss_phase,stages,wolf);
        rt_done();
        return;
    }
    if (game.world_boss_phase==WBP_Fight && game.world_boss_thing)
    {
        struct Thing *boss=thing_get(game.world_boss_thing);
        if (!thing_exists(boss))
            return;
        int stage=(int)game.world_boss_health-101;
        if (!leader)
        {
            stage=0;
            leader=boss->index;
            start_x=subtile_slab(boss->mappos.x.stl.num);
            start_y=subtile_slab(boss->mappos.y.stl.num)+4;
            arrival=now;
            hidden=!subtile_revealed(boss->mappos.x.stl.num,boss->mappos.y.stl.num,p);
            level=creature_control_get_from_thing(boss)->exp_level+1;
            rt_check("leader",boss->model==get_id(creature_desc,"VAMPIRE_LORD") && level==60,
                "model %s level %d",thing_model_name(boss),level);
        }
        if (stages==63 && stage<0 && !final_room)
            final_room=now;
        int vampires=0, skeletons=0, wave_ghosts=0;
        static int final_pair;
        struct Thing *escort=INVALID_THING;
        if (stage==6)
        {
            /* The objectives are gone but a door should still be standing. */
            if (!seen_gate && game.world_boss_hp>0)
                ++opened;
            seen_gate=1;
        }
        else
            seen_gate=0;
        for (ThingIndex i=get_list_for_thing_class(TCls_Creature)->index;i;)
        {
            struct Thing *t=thing_get(i);
            i=t->next_of_class;
            if (!world_apart_thing(t) || creature_is_dying(t))
                continue;
            struct CreatureControl *ctrl=creature_control_get_from_thing(t);
            if (t->owner==PLAYER_GOOD && t!=boss && t->creation_turn==now && now==arrival)
            {
                ++defenders;
                ghosts+=t->model==get_id(creature_desc,"GHOST");
                zombies+=t->model==get_id(creature_desc,"ZOMBIE");
                undead+=t->model==get_id(creature_desc,"VAMPIRE");
                if (t->model==get_id(creature_desc,"VAMPIRE") && subtile_slab(t->mappos.y.stl.num)<start_y+5)
                    ++guards;
            }
            if (t->owner==p)
            {
                t->health=ctrl->max_health;
                if (stage==7 && ctrl->combat_flags && ctrl->combat.battle_enemy_idx==boss->index)
                    early_attack=1;
                if (now==final_room && samples<24)
                {
                    base[samples].index=t->index;
                    base[samples].level=ctrl->exp_level;
                    base[samples++].hp=ctrl->max_health;
                }
                if (stage==6 && opened>0 && opened<=5 && (ctrl->combat_flags&CmbtF_DoorFight))
                {
                    const struct Thing *gate=thing_get(ctrl->combat.battle_enemy_idx);
                    if (thing_exists(gate) && gate->class_id==TCls_Door && !undead_sealed(gate))
                        attacked|=1<<(opened-1);
                }
                if (stage==0 && ctrl->instance_id==CrInst_TELEPORT && t->model==get_id(creature_desc,"DARK_MISTRESS"))
                    teleported=1;
                const int x=subtile_slab(t->mappos.x.stl.num)-start_x;
                const int y=subtile_slab(t->mappos.y.stl.num)-start_y+6;
                /* The inner keep is octagonal. Its four outer corners
                 * are open courtyard tiles on the way to the north wards. */
                const int dx=abs(x),dy=abs(y-38);
                const TbBool inside=dx<=5 && dy<=5 && dx+dy<=8;
                if (world_boss_seal_at(&t->mappos) || (stage==0 && y<=51) || (stage==1 && inside) ||
                    (stage>=0 && stage<=3 && y<=25) || (stage==4 && y<=18) || (stage==5 && y<=11) ||
                    ((ctrl->combat_flags&CmbtF_DoorFight) && undead_sealed(thing_get(ctrl->combat.battle_enemy_idx))))
                {
                    if (!breached)
                        SYNCLOG("Blackglass: premature entry or seal attack, stage %d, %s at %d,%d combat %d",
                            stage,thing_model_name(t),x+19,y,(int)ctrl->combat_flags);
                    ++breached;
                }
                if (stage>=0 && stage<4)
                {
                    static const int eyes[][2]={{-10,57},{10,57},{-13,46},{13,46},{-13,30},{13,30},{0,38}};
                    for (int j=0;j<7;++j)
                        if (abs(x-eyes[j][0])<=2 && abs(y-eyes[j][1])<=2)
                            approached|=1<<j;
                }
            }
            else if (final_room && (t->creation_turn>=final_room || subtile_slab(t->mappos.y.stl.num)<start_y+5) && t->owner==PLAYER_GOOD && t->model==get_id(creature_desc,"VAMPIRE") && ctrl->exp_level+1==level/2+3)
            {
                ++vampires;
                escort=t;
                t->health=ctrl->max_health;
            }
            else if (final_room && t->creation_turn==now && t->owner==PLAYER_GOOD &&
                t->model==get_id(creature_desc,"GHOST") && ctrl->exp_level+1==level/2+3)
                ++wave_ghosts;
            else if (final_room && t->creation_turn>=final_room && t->owner==PLAYER_GOOD &&
                t->model==get_id(creature_desc,"SKELETON") && t->sprite_size==game.conf.crtr_conf.sprite_size*350/200)
                ++skeletons;
            else if ((stage==4 || stage==5) && t->sprite_size==game.conf.crtr_conf.sprite_size*350/200 &&
                t->model==get_id(creature_desc,stage==4?"SKELETON":"ZOMBIE"))
                mid|=1<<(stage-4);
        }
        if (stage==7)
        {
            ++waiting;
            if (boss->anim_sprite!=get_anim_id_("VLORD_SLEEP") || !world_boss_thing_paused(boss) ||
                subtile_slab(boss->mappos.y.stl.num)!=start_y-4)
                early_attack=1;
            return;
        }
        if (stage>=0 && stage<=6)
        {
            int present=0;
            if (!stages)
                rt_keep_seal(p,start_x,start_y);
            for (ThingIndex i=get_list_for_thing_class(TCls_Object)->index;i;)
            {
                struct Thing *eye=thing_get(i);
                i=eye->next_of_class;
                if (!undead_eye(eye) || !world_apart_thing(eye))
                    continue;
                const int y=subtile_slab(eye->mappos.y.stl.num)-start_y+6;
                const int right=subtile_slab(eye->mappos.x.stl.num)>start_x;
                const int j=y==57 ? right : y==46 ? 2+right : y==30 ? 4+right : 6;
                const int bit=1<<j;
                if (eye->health>0)
                {
                    if (!(checked&bit))
                    {
                        checked|=bit;
                        struct Thing sample=*eye;
                        const int full=2000;
                        if (eye->health==full) full_health|=bit;
                        int frames=0;
                        for (int k=0;k<8;++k)
                        {
                            sample.health=full*(2*k+1)/16;
                            frames+=undead_eye_petals(&sample)==k;
                        }
                        if (frames==8) petals|=bit;
                    }
                    continue;
                }
                present|=bit;
                if (!fell[j])
                    fell[j]=eye->last_turn_damaged-1;
                if (now-fell[j]>101)
                    overdue|=bit;
                if (eye->anim_sprite==get_anim_id_("WARD_DYING"))
                    dying|=bit;
                if (eye->anim_sprite==get_anim_id_("WARD_FALL") && eye->current_frame==7)
                    fall|=bit;
            }
            for (int j=0;j<7;++j)
                if (fell[j] && !(present&(1<<j)) && now-fell[j]>=100)
                    decayed|=1<<j;
            /* Inspect all linked doors on the first observation of the last
             * lethal hit, even while the old objective is still on the HUD. */
            static const int gates[][3]={{0,0,51},{1,0,44},{1,-6,38},{1,6,38},{1,0,32},{2,0,25}};
            static const int groups[]={3,60,64};
            for (int g=0;g<3;++g)
            {
                int missing=0;
                GameTurn last=0;
                for (int j=0;j<7;++j)
                    if (groups[g]&(1<<j))
                    {
                        missing+=!fell[j];
                        last=max(last,fell[j]);
                    }
                if (missing || now-last>1) continue;
                for (int k=0;k<6;++k)
                    if (gates[k][0]==g)
                    {
                        struct Thing *gate=get_door_for_position(slab_subtile_center(start_x+gates[k][1]),
                            slab_subtile_center(start_y+gates[k][2]-6));
                        if (thing_exists(gate) && gate->health>0 && !undead_sealed(gate)) released|=1<<k;
                    }
            }
            if (stage==6)
                return;
            if (!(stages&(1<<stage)))
            {
                const int sealed[]={8,7,3,3,2,1};
                int count=0;
                for (ThingIndex i=get_list_for_thing_class(TCls_Door)->index;i;)
                {
                    struct Thing *door=thing_get(i);
                    i=door->next_of_class;
                    count+=world_apart_thing(door) && undead_sealed(door);
                }
                if (count!=sealed[stage])
                    doors_ok=0;
                stages|=1<<stage;
            }
            return;
        }
        if (stages!=63)
            return;
        ++throne;
        struct Coord3d src, target;
        static int w=2,h=2;
        GameTurn end=world_boss_mist(&src,&target,&w,&h);
        const int mask=(1<<(w*h*2))-1;
        if (end)
        {
            if (subtile_slab(target.y.stl.num)>start_y+5) distant=1;
            /* Fog particles are culled outside the player's view. Visit
             * both ends during the first cast, including remote rooms. */
            if (clouds!=mask)
                rt_abyss_view(end-now>30 ? &src : &target);
        }
        if (end && now%3==0 && clouds!=mask)
        {
            for (ThingIndex i=get_list_for_thing_class(TCls_EffectElem)->index;i;)
            {
                struct Thing *fx=thing_get(i);
                i=fx->next_of_class;
                if (fx->creation_turn!=now || fx->model!=TngEffElm_EntranceMist) continue;
                int start=rt_mist_cell(&fx->mappos,&src,w,h), finish=rt_mist_cell(&fx->mappos,&target,w,h);
                if (start>=0) clouds|=1<<start;
                if (finish>=0) clouds|=1<<(w*h+finish);
            }
        }
        if (end==now+60 && (!casts || (casts==1 && (now>warp+1500 || !escape))))
        {
            for (ThingIndex i=get_list_for_thing_class(TCls_Creature)->index;i;)
            {
                struct Thing *t=thing_get(i);
                i=t->next_of_class;
                if (t->owner!=p || !world_apart_thing(t) || creature_is_dying(t))
                    continue;
                if (casts==1 && now<=warp+1500)
                {
                    /* Stage a second survivor inside for the first half. A
                     * wall can move the entire cloud off the target. */
                    if (t->index==victim || creature_control_get_from_thing(t)->exp_level!=original_level) continue;
                    escape=t->index;
                    escape_end=end;
                    escape_level=creature_control_get_from_thing(t)->exp_level;
                    escape_pos=target;
                    apply_spell_effect_to_thing(t,(SpellKind)get_id(spell_desc,"SPELL_FREEZE"),8,game.neutral_player_num);
                    break;
                }
                const int cell=rt_mist_cell(&t->mappos,&src,w,h);
                if (casts ? cell<0 : cell>=0) continue;
                victim=t->index;
                dest=target;
                warp=end;
                ++casts;
                /* A shorter Wolf form allows other Mists before this
                 * sample. The -2 refreshes without stacking. */
                for (int j=0;j<samples;++j)
                    if (base[j].index==victim)
                    {
                        original_level=base[j].level;
                        full_hp=base[j].hp;
                        break;
                    }
                rt_abyss_place(t,&src);
                apply_spell_effect_to_thing(t,(SpellKind)get_id(spell_desc,"SPELL_FREEZE"),8,game.neutral_player_num);
                break;
            }
        }
        if (escape && now<escape_end)
            rt_abyss_place(thing_get(escape),now<escape_end-30 ? &src : &escape_pos);
        if (escape && now==escape_end)
        {
            struct Thing *t=thing_get(escape);
            rt_check("mist_escape",get_2d_distance(&t->mappos,&escape_pos)<COORD_PER_STL &&
                creature_control_get_from_thing(t)->exp_level==escape_level,
                "left before resolution, level %d",creature_control_get_from_thing(t)->exp_level+1);
        }
        if (victim && casts==1 && now<warp)
        {
            /* Enter halfway through the spell and cross all six slabs. */
            int corner=max(0,(int)(now+30)-(int)warp)*w*h/30;
            struct Coord3d at=src;
            dest=target;
            at.x.val+=(corner%w)*COORD_PER_SLB;
            at.y.val+=(corner/w)*COORD_PER_SLB;
            dest.x.val+=(corner%w)*COORD_PER_SLB;
            dest.y.val+=(corner/w)*COORD_PER_SLB;
            rt_abyss_place(thing_get(victim),now+30<warp ? &target : &at);
            if (now+1==warp)
                rt_check("mist_rect",w*h==6 && clouds==mask,"fog %d x %d, mask %d of %d",w,h,clouds,mask);
        }
        if (victim && (now==warp || now==warp+1200))
        {
            struct Thing *t=thing_get(victim);
            struct CreatureControl *ctrl=creature_control_get_from_thing(t);
            if (now==warp)
                rt_check(casts==1?"mist":"recast",get_2d_distance(&t->mappos,&dest)<COORD_PER_STL &&
                    ctrl->exp_level==original_level-2 && ctrl->max_health<full_hp,
                    "distance %d level %d -> %d HP %d -> %d",get_2d_distance(&t->mappos,&dest),
                    original_level+1,ctrl->exp_level+1,full_hp,ctrl->max_health);
            else
                rt_check("expiry",drained_before_expiry && ctrl->exp_level==original_level && ctrl->max_health==full_hp,
                    "drained on previous turn %d, level %d hp %d",drained_before_expiry,ctrl->exp_level+1,ctrl->max_health);
        }
        if (victim && casts==1 && now>warp && now<warp+1200)
        {
            // Keep this sample out of subsequent Mists. Another hit refreshes
            // the timer. The current landing area is outside the source cloud.
            struct Thing *t=thing_get(victim);
            if (end==now+60)
                apply_spell_effect_to_thing(t,(SpellKind)get_id(spell_desc,"SPELL_FREEZE"),8,game.neutral_player_num);
            rt_abyss_place(t,end ? &target : &dest);
            if (now+1==warp+1200)
            {
                const struct CreatureControl *ctrl=creature_control_get_from_thing(t);
                drained_before_expiry=ctrl->exp_level==original_level-2 && ctrl->max_health<full_hp;
            }
        }
        /* Stage the repeat sample on clear floor. Near a pillar the six
         * slabs may legitimately slide off the intended victim. */
        if (victim && casts==1 && now>warp+1500 && !end && thing_exists(thing_get(victim)))
        {
            struct Coord3d pos={0};
            pos.x.val=subtile_coord_center(slab_subtile_center(start_x));
            pos.y.val=subtile_coord_center(slab_subtile_center(start_y));
            pos.z.val=get_floor_height_at(&pos);
            rt_abyss_place(boss,&pos);
            rt_abyss_place(thing_get(victim),&pos);
        }
        if (throne==32)
        {
            TbBool chair=false;
            for (ThingIndex i=get_list_for_thing_class(TCls_Object)->index;i;)
            {
                struct Thing *obj=thing_get(i);
                i=obj->next_of_class;
                if (obj->model==get_id(object_desc,"LAIR_VAMPIRE_LORD") &&
                    subtile_slab(obj->mappos.x.stl.num)==start_x && subtile_slab(obj->mappos.y.stl.num)==start_y-4)
                {
                    struct Coord3d at=obj->mappos, next;
                    at.y.val+=COORD_PER_SLB/2+128;
                    struct Thing *probe=create_creature(&at,get_id(creature_desc,"ORC"),p);
                    if (thing_exists(probe))
                    {
                        probe->movement_flags|=TMvF_GoThroughWalls;
                        probe->velocity.y.val=-180;
                        chair=world_boss_is_throne(obj) && obj->sprite_size==game.conf.crtr_conf.sprite_size*350/100 &&
                            !world_boss_throne_blocks(boss,&boss->mappos) && !get_creature_move_position(probe,&next,true);
                        world_remove_thing_quietly(probe);
                    }
                }
            }
            rt_check("throne",chair && waiting>0 && !early_attack && !world_boss_thing_paused(boss),
                "guard turns %d, early movement or targeting %d",waiting,early_attack);
        }
        if (throne==1)
        {
            rt_check("eye_hp",full_health==127,"2000 initial HP for eye mask %d of 127",full_health);
            rt_check("petals",petals==127,"eight damage frames for eye mask %d of 127",petals);
            rt_check("release",released==63,"intact gates unsealed at zero HP, mask %d of 63",released);
            rt_check("doors",opened==5 && attacked==31,"breach phases %d door combats %d",opened,attacked);
            rt_check("decay",decayed==127 && !overdue,"removed %d overdue %d, corpse rule 100 turns",decayed,overdue);
            SYNCLOG("Blackglass: Dark Mistress used Teleport on southern approach %d",teleported);

            rt_check("eyestalks",dying==127 && fall==127 && approached==127 && !breached,
                "room visits %d dying %d landed %d early crossings or seal attacks %d",approached,dying,fall,breached);
            rt_check("fog",hidden && subtile_revealed(slab_subtile_center(start_x),slab_subtile_center(start_y+32),p),
                "throne hidden on arrival %d, explored central shrine",hidden);
            rt_check("garrison",defenders==62 && ghosts==15 && zombies==16 && undead==15,
                "%d defenders incl %d Ghosts %d Zombies %d Vampires",defenders,ghosts,zombies,undead);
            rt_check("route",doors_ok && mid==3 && guards==4,"stages %d doors %d mid %d guards %d",stages,doors_ok,mid,guards);
        }
        if (boss->anim_sprite==get_anim_id_("WB_MORPH"))
        {
            if (!first_morph) first_morph=now;
            if (wolf && !second_morph) second_morph=now;
            if (!second_morph) ++morph;
        }
        if (world_boss_wolf_anim(boss,0)>0 && !creature_instance_is_available(boss,get_id(instance_desc,"DRAIN")) &&
            creature_instance_is_available(boss,get_id(instance_desc,"SWING_WEAPON_FIST")))
            ++wolf;
        if (wolf==600 && !world_boss_wolf_anim(boss,0) &&
            (boss->anim_sprite==get_anim_id_("VLORD_STAND") || boss->anim_sprite==get_anim_id_("VLORD_ATTACK") ||
             boss->anim_sprite==get_anim_id_("VLORD_STANDARMED") || boss->anim_sprite==get_anim_id_("VLORD_AMBULATE") ||
             boss->anim_sprite==get_anim_id_("VLORD_CAST") || boss->anim_sprite==get_anim_id_("VLORD_CASTARMED")))
            lord_returned=true;
        HitPoints full=creature_control_get_from_thing(boss)->max_health;
        if (wave<3 && vampires>=(wave+1)*3)
        {
            ++wave;
            if (wave==1) rt_boss_immunity(p,boss,escort);
            if (skeletons!=(wave==3 ? 2 : 0) || wave_ghosts!=(wave<3 ? 2 : 0))
                final_pair=-1;
            else if (wave==3 && final_pair==0)
                final_pair=skeletons;
        }
        boss->health=(HitPoints)((int64_t)full*(wave<3 ? 69-wave*30 : 8)/100);
        /* Reproduce a killing blow eleven turns into the second howl. */
        const TbBool wolf_finish = getenv("KFX_RULETEST_ABYSS_WOLF") != NULL;
        /* The first cast can be delayed by the guards. Measure the cooldown
         * and the full second windup from that cast, not from room entry. */
        const TbBool timed_out = first_morph ? now-first_morph>2600 : throne>3200;
        /* Give the joined camera time to follow the Lord. A packet already
         * on its way may otherwise restore the last remote view on death. */
        if (first_morph && now-first_morph>=2360)
            rt_abyss_view(&boss->mappos);
        if ((second_morph && (!wolf_finish || now >= second_morph + 51)) || timed_out)
        {
            rt_check("mist_dungeon",distant,"destination beyond the throne room %d",distant);
            rt_check("cooldown",second_morph && second_morph-first_morph>=2400 && second_morph-first_morph<=2520,
                "morph interval %lu",(unsigned long)(second_morph-first_morph));
            rt_check("wolf",lord_returned && morph>=39 && morph<=41 &&
                (wolf_finish ? wolf>600 && world_boss_wolf_anim(boss,0)>0 :
                wolf==600 && creature_instance_is_available(boss,get_id(instance_desc,"DRAIN"))),"morph %d wolf %d",morph,wolf);
            rt_check("waves",wave==3 && final_pair==2,"Vampire trios %d, final mid-size Skeletons %d",wave,final_pair);
            /* Leave the Wolf run flawless and lose one of 24 on the Lord run. */
            for (int j=0; !wolf_finish && j<samples; ++j)
            {
                struct Thing *ally=thing_get(base[j].index);
                if (thing_exists(ally) && thing_is_creature(ally) && ally->owner==p && ally->index!=victim)
                {
                    kill_creature(ally,INVALID_THING,PLAYER_GOOD,CrDed_NoUnconscious|CrDed_NoRebirth);
                    break;
                }
            }
            departure=boss->mappos;
            kill_creature(boss,INVALID_THING,p,CrDed_NoUnconscious);
        }
    }
    if (!loot && game.world_boss_phase==WBP_Loot)
    {
        loot=now;
        const int deaths=getenv("KFX_RULETEST_ABYSS_WOLF") ? 0 : 1;
        rt_check("report",game.world_boss_rep_deaths[p]==deaths && game.world_boss_rep_grade[p]-1==(deaths ? 98 : 100),
            "deaths %d rating %d",game.world_boss_rep_deaths[p],game.world_boss_rep_grade[p]-1);
        if (victim)
        {
            struct CreatureControl *ctrl=creature_control_get_from_thing(thing_get(victim));
            rt_check("dispel",ctrl->exp_level==original_level && ctrl->max_health==full_hp,
                "level %d hp %d",ctrl->exp_level+1,ctrl->max_health);
        }
        int bats=0, bodies=0;
        const int bat_model=-effect_or_effect_element_id("EFFECTELEMENT_VLORD_BAT");
        for (ThingIndex i=get_list_for_thing_class(TCls_EffectElem)->index; i; )
        {
            const struct Thing *e=thing_get(i);
            i=e->next_of_class;
            bats+=e->model==bat_model && e->parent_idx==0 && e->creation_turn>=now-1;
        }
        for (ThingIndex i=get_list_for_thing_class(TCls_DeadCreature)->index; i; )
        {
            const struct Thing *body=thing_get(i);
            i=body->next_of_class;
            bodies+=body->model==get_id(creature_desc,"VAMPIRE_LORD") && body->owner==PLAYER_GOOD;
        }
        rt_check("escape",creature_batform_flocks()>0 && bats==BATFORM_BOSS_BATS && !bodies,
            "scattered %d bats, %d Lord bodies, in view %d, free slots %d",bats,bodies,
            any_player_close_enough_to_see(&departure),(int)game.unsynced_free_things_count);
        int gems=0, books=0;
        for (ThingIndex i=get_list_for_thing_class(TCls_Object)->index;i;)
        {
            struct Thing *obj=thing_get(i);
            i=obj->next_of_class;
            if (world_boss_loot_owner(obj)!=p)
                continue;
            gems+=world_keepsake_gem_grade(obj)==3;
            books+=obj->model==world_progress_book_model() && obj->custom_box.box_circle==3 &&
                abs(subtile_slab(obj->mappos.x.stl.num)-start_x)<=2 &&
                abs(subtile_slab(obj->mappos.y.stl.num)-start_y)<=1;
        }
        rt_check("loot",gems>=2 && gems<=4 && books>0,"%d gems and %d throne books",gems,books);
        /* Take one of each non-Gem reward, leaving the rest for packet pickup. */
        int effects=0;
        for (int k=0;k<8;++k)
        {
            if (!game.world_boss_loot[p][k]) continue;
            struct Thing *obj=thing_get(game.world_boss_loot[p][k]);
            const int bit=object_is_gold_pile(obj) ? 1 : obj->model==world_progress_book_model() ? 2 : 4;
            if (effects&bit) continue;
            const struct Coord3d pos=obj->mappos;
            const TbBool taken=bit==1 ? world_boss_take_gold(obj,p) : world_boss_collect(obj,p);
            const struct Thing *fx=thing_get(get_list_for_thing_class(TCls_Effect)->index);
            if (taken && thing_exists(fx) && fx->model==TngEff_ResearchComplete && fx->owner==p &&
                fx->mappos.x.val==pos.x.val && fx->mappos.y.val==pos.y.val && fx->mappos.z.val==pos.z.val)
                effects|=bit;
        }
        rt_check("pickups",effects==7,"Gem effect on gold, book, special mask %d",effects);
    }
    if (loot && game.world_boss_phase==WBP_Loot)
        for (int j=0;j<samples;++j)
        {
            const struct Thing *t=thing_get(base[j].index);
            if (!thing_exists(t) || !thing_is_creature(t) || t->owner!=p || creature_is_dying(t)) continue;
            const struct CreatureControl *ctrl=creature_control_get_from_thing(t);
            if (ctrl->instance_id==CrInst_CELEBRATE_SHORT && ctrl->inst_turn==1)
                ++base[j].cheers;
        }
    if (loot && now==loot+BATFORM_SCATTER_TURNS+5*20)
    {
        int three=0, excess=0;
        for (int j=0;j<samples;++j)
        {
            three+=base[j].cheers==3;
            excess+=base[j].cheers>3;
        }
        rt_check("cheers",three==samples-game.world_boss_rep_deaths[p] && !excess,
            "three celebrations %d of %d survivors, extra %d",three,samples-game.world_boss_rep_deaths[p],excess);
        const int left=(GameTurnDelta)(game.world_boss_until-now);
        rt_check("cleared",left==30*20 && !game.world_boss_rep_closed[p] && !creature_batform_flocks(),
            "report after %lu turns, %d loot turns left",(unsigned long)(now-loot),left);
        game.world_boss_rep_closed[p]=1;
    }
    if (loot && game.world_boss_phase<WBP_Fight)
    {
        rt_check("finished",!world_boss_player_away(p),"returned after %lu turns",(unsigned long)(now-loot));
        const TbBool separate=!game.world_boss_cooldown[0] && !game.world_boss_cooldown[1] && game.world_boss_cooldown[2];
        const size_t size=world_boss_save_size();
        uint8_t *buf=size ? malloc(size) : NULL;
        if (buf) world_boss_save(buf);
        const TbBool restored=buf && world_boss_load(buf,size) && !game.world_boss_cooldown[0] &&
            !game.world_boss_cooldown[1] && game.world_boss_cooldown[2];
        free(buf);
        rt_check("clocks",separate && restored,"only Blackglass cooling down %d, persisted %d",separate,restored);
        rt_done();
    }
}
