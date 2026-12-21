/* Earth Elemental. The attack and cooldown belong to the creature instance.
 * A stationary effect records the struck ground and direction for all views.
 * Visual effects may be culled, so combat never depends on allocating one. */
TbBool earth_shatter_animation(struct Thing *caster)
{
    const struct CreatureControl *cc = creature_control_get_from_thing(caster);
    if (creature_instances_func_list[creature_instance_info_get(cc->instance_id)->func_idx] != earth_shatter)
        return false;
    const int anim = get_anim_id_("ELEM_SLAM");
    if (anim <= 0)
        return false;
    if (caster->anim_sprite != anim)
        set_thing_animation(caster, anim, 0);
    const int elapsed = cc->inst_turn - cc->inst_action_turns;
    /* Eight windup poses, fist planted until the outermost spires crest,
     * then three poses pulling the arm out of the ground. */
    const int frame = elapsed < 0 ? cc->inst_turn * 8 / max(1,cc->inst_action_turns)
        : 8 + max(0,elapsed - SHATTER_PEAK + 1) / 2;
    caster->current_frame = min(frame, (int)caster->max_frames-1);
    caster->anim_time = caster->current_frame * 256;
    return true;
}

static TbBool shatter_reaches(const struct Coord3d *origin, const struct Coord3d *target)
{
    const int reach = SHATTER_SLABS * WB_SLAB;
    return get_chessboard_distance(origin,target) <= reach &&
        get_2d_distance_squared(origin,target) <= reach*reach;
}

/* Combat distance subtracts the fighters' sizes. Shatter measures from
 * centre to centre. With no current opponent, keep the caller's range test. */
TbBool earth_shatter_in_range(const struct Thing *caster)
{
    const struct CreatureControl *cc = creature_control_get_from_thing(caster);
    const struct Thing *enemy = thing_get(cc->combat.battle_enemy_idx);
    return !thing_is_creature(enemy) || shatter_reaches(&caster->mappos,&enemy->mappos);
}

long earth_shatter(struct Thing *caster, int32_t *params)
{
    struct CreatureControl *cc = creature_control_get_from_thing(caster);
    cc->instance_use_turn[cc->instance_id] = get_gameturn();
    struct Coord3d origin = caster->mappos;
    origin.z.val = get_floor_height_at(&origin);
    const int facing = caster->move_angle_xy;
    const SoundSmplTblID smash = sound_manager_get_id("EARTH_SMASH");
    if (smash > 0)
        thing_play_sample(caster, smash, NORMAL_PITCH, 0, 3, 0, 4, FULL_LOUDNESS);
    const int mark = get_id(effectelem_desc,"EFFECTELEMENT_SHATTER_FISSURE");
    if (mark > 0)
    {
        struct Thing *e = create_effect_element(&origin,mark,caster->owner);
        if (thing_exists(e))
        {
            e->rendering_flags |= TRF_Invisible;
            e->move_angle_xy = facing;
        }
    }
    /* Resolve the whole strike once, against enemies only. A moving target
     * crossing two rows of the fan cannot take the same hit twice. */
    long guard = 0;
    for (ThingIndex i = get_list_for_thing_class(TCls_Creature)->index; i && ++guard <= CREATURES_COUNT; )
    {
        struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        i = t->next_of_class;
        if (t == caster || t->health < 0 || creature_is_dying(t) || thing_is_picked_up(t) ||
            world_apart_thing(t) != world_apart_thing(caster) ||
            !shatter_reaches(&origin,&t->mappos) ||
            get_angle_difference(facing,get_angle_xy_to(&origin,&t->mappos)) > DEGREES_30)
            continue;
        if (!players_are_enemies(caster->owner,t->owner) || world_boss_spares(t,caster->owner))
            continue;
        if (apply_fixed_spell_damage(t,1500,caster->owner) > 0)
        {
            t->creature.health_bar_turns = 12;
            struct Coord3d at = t->mappos;
            at.z.val += t->clipbox_size_z/2;
            create_effect_element(&at,TngEffElm_TinyFlash1,caster->owner);
        }
    }
    return 0;
}

static void shatter_row(const struct Thing *mark, int age)
{
    if (age < 1 || age > SHATTER_TRAVEL || (age & 1))
        return;
    const int spire = get_id(effectelem_desc,"EFFECTELEMENT_SHATTER_SPIRE");
    const int anim = get_anim_id_("WB_SPIRE");
    if (spire <= 0 || anim <= 0)
        return;
    const int row = age/2;
    const int count = row;
    /* A widening fan with jittered bearings, uneven spacing and taller tips.
     * Derive the variation from the impact, without advancing the game RNG. */
    for (int k=0; k<count; ++k)
    {
        const unsigned seed = (mark->creation_turn*7919u + mark->index*23u + k*151u + row*73u) & 65535;
        const int offset = ((2*k+1-count)*DEGREES_30 + (int)(seed%151)-75)/count;
        const int angle = (mark->move_angle_xy+offset) & ANGLE_MASK;
        const int distance = row*SHATTER_SLABS*WB_SLAB/SHATTER_ROWS - 24 - (int)(seed%94);
        struct Coord3d pos = wb_radial(&mark->mappos,angle,distance);
        if (pos.z.val > mark->mappos.z.val + COORD_PER_STL)
            continue;
        struct Thing *rock = create_effect_element(&pos,spire,mark->owner);
        if (!thing_exists(rock))
            continue;
        set_thing_animation(rock,anim,0);
        rock->move_angle_xy = angle;
        rock->parent_idx = mark->index;
        rock->sprite_size = 1;
        wb_grit(&pos,angle,k%2,seed);
    }
}

static void shatter_spire(struct Thing *rock, int age)
{
    const struct Thing *mark = thing_get(rock->parent_idx);
    if (!thing_exists(mark) || mark->class_id != TCls_EffectElem || mark->creation_turn > rock->creation_turn)
    {
        rock->health = 0;
        return;
    }
    const int row = min(SHATTER_ROWS,(int)(rock->creation_turn-mark->creation_turn)/2);
    const int peak = 200 + row*182 + rock->index*67%115;
    const int t = clamp(min(age*25, (22-age)*10),0,100);
    rock->sprite_size = max(1,(int)((int64_t)peak*t*t*(300-2*t)/1000000));
    if (age == 3)
        wb_grit(&rock->mappos,rock->move_angle_xy,true,rock->index*31);
}

/* Windup and recovery travel in the normal creature state. Never shake a
 * distant keeper's camera, or add the amplitudes of overlapping strikes. */
static int shatter_tremble(const struct Coord3d *camera)
{
    if (!camera)
        return 0;
    const int slam = get_id(instance_desc,"SHATTER");
    if (slam <= 0)
        return 0;
    int strength = 0;
    long guard = 0;
    for (ThingIndex i = get_list_for_thing_class(TCls_Creature)->index; i && ++guard <= CREATURES_COUNT; )
    {
        const struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        i = t->next_of_class;
        if (get_chessboard_distance(camera,&t->mappos) > 10*WB_SLAB || thing_is_picked_up(t))
            continue;
        const struct CreatureControl *cc = creature_control_get_from_thing(t);
        if (cc->instance_id != slam)
            continue;
        int age = cc->inst_turn-cc->inst_action_turns;
        const int amount = age < 0 ? 6+cc->inst_turn : max(8,64-3*age);
        strength = max(strength,amount);
    }
    return strength;
}
