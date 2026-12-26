/* Included by world_keepsake.c. Secondary damage goes through normal defences,
 * never through the weapon callbacks, so reflections and chains cannot recurse. */
static void wks_heal(struct Thing *t,long gain)
{
    if (gain<=0 || t->health<=0) return;
    const struct CreatureControl *c=creature_control_get_from_thing(t);
    if (!creature_control_invalid(c) && t->health<c->max_health)
        t->health=min(c->max_health,t->health+gain);
}

static TbBool wks_charge(struct WorldKeepsakeSet *s,int spell)
{
    if (!s || !world_keepsake_spell_left(s,spell)) return false;
    const uint16_t today=wks_today();
    for (int k=0;k<WKS_WORN_SLOTS;k++) {
        if (!s->gem[k].id || s->gem[k].spell!=spell) continue;
        if (s->use_day[k]!=today) {
            s->use_day[k]=today;
            s->uses[k]=0;
        }
        if (s->uses[k]<spell_casts[spell]) {
            s->uses[k]++;
            return true;
        }
    }
    return false;
}

long world_keepsake_duration(const struct Thing *t,long duration,SpellKind spell)
{
    if (duration<=0 || !wks_set_of_mut(t)) return duration;
    const unsigned harmful=CSAfF_Slow|CSAfF_Freeze|CSAfF_Disease|CSAfF_Chicken|CSAfF_PoisonCloud|CSAfF_Fear;
    if (!(get_spell_config(spell)->spell_flags & harmful)) return duration;
    return max(1L,duration*(100-world_keepsake_passive(t,WksP_Resilience))/100);
}

static TbBool wks_enemy(const struct Thing *a,const struct Thing *t)
{
    return thing_exists(a) && thing_exists(t) && thing_is_creature(a) && thing_is_creature(t) && players_are_enemies(a->owner,t->owner) &&
        !world_truce_no_harm(t,1,a->owner);
}

static TbBool wks_chance(struct Thing *t,int passive)
{
    int chance=world_keepsake_passive(t,passive);
    return chance>0 && (int)THING_RANDOM(t,100)<chance;
}

static TbBool wks_low(const struct Thing *t)
{
    const struct CreatureControl *c=creature_control_get_from_thing(t);
    return !creature_control_invalid(c) && t->health<c->max_health/4;
}

long world_keepsake_hit_damage(struct Thing *a,struct Thing *t,long damage,TbBool magic)
{
    if (damage<=0 || !world_mode_active() || netstate_is_client() || !wks_enemy(a,t)) return damage; /* mp: server */
    int bonus=wks_debuff(t,true);
    if (wks_set_of_mut(a)) {
        if (wks_low(t)) bonus+=world_keepsake_passive(a,WksP_Execute)+world_keepsake_passive(a,WksP_Reap);
        if (wks_low(a)) bonus+=world_keepsake_passive(a,WksP_Rage);
        if (world_keepsake_curse(a,WksC_Blood)) bonus+=50;
        if (magic) {
            bonus+=world_keepsake_passive(a,WksP_Focus)+100*world_keepsake_curse(a,WksC_Glass);
            if (wks_chance(a,WksP_Echo)) bonus+=100;
        }
        int deadly=world_keepsake_passive(a,WksP_Deadly);
        if (wks_chance(a,WksP_Critical) || (deadly && THING_RANDOM(a,100)<15)) bonus+=50+deadly;
    }
    int reduction=0;
    if (wks_set_of_mut(t)) {
        reduction=world_keepsake_passive(t,magic ? WksP_Ward : WksP_Bulwark);
        if (wks_low(t)) reduction+=world_keepsake_passive(t,WksP_LastStand);
        reduction=reduction*(100-wks_debuff(t,false))/100;
    }
    return max(1L,(long)((int64_t)damage*(100+bonus)*(100-min(90,reduction))/10000));
}

/* Keep a short list of active Guardians instead of searching the map on
 * every damage tick. Recheck each wearer in case it died, moved or changed sides. */
static uint16_t guardians[WKS_SETS];
static int guardian_count;

long world_keepsake_absorb(struct Thing *t,long damage)
{
    if (!world_mode_active() || damage<=0 || t->health<=0 || netstate_is_client()) return damage; /* mp: server */
    for (int i=0;i<guardian_count;i++) {
        const struct Thing *ally=thing_get(guardians[i]);
        if (ally==t || !thing_is_creature(ally) || ally->owner!=t->owner || ally->health<=0 ||
            abs(ally->mappos.x.val-t->mappos.x.val)>5*COORD_PER_STL ||
            abs(ally->mappos.y.val-t->mappos.y.val)>5*COORD_PER_STL) continue;
        int shield=world_keepsake_passive(ally,WksP_Guardian);
        if (shield) {
            damage-=damage*shield/100;
            break;
        }
    }
    struct WorldKeepsakeSet *s=wks_set_of_mut(t);
    if (!s) return damage;
    int mana=world_keepsake_passive(t,WksP_Mana);
    if (mana && wks_player_ok(t->owner)) {
        /* Each keeper shares 100 points, replenishing one every four turns. */
        uint32_t *until=&shield_debt_until[t->owner], now=game.play_gameturn;
        int debt=*until>now ? min(100u,(*until-now+3)/4) : 0;
        int spend=min(100-debt,damage*mana/100);
        *until=max(now,*until)+4*spend;
        damage-=spend;
    }
    if (damage<t->health || s->rescue_day==(uint32_t)wks_today()+1) return damage;
    int pct=world_keepsake_passive(t,WksP_Phoenix);
    if (world_keepsake_curse(t,WksC_Immortal)) pct=100;
    if (!pct && wks_charge(s,WksSp_Resurrection)) pct=50;
    if (!pct && !world_keepsake_passive(t,WksP_Unyielding)) return damage;
    s->rescue_day=(uint32_t)wks_today()+1;
    t->health=max(1,creature_control_get_from_thing(t)->max_health*pct/100);
    create_effect(&t->mappos,TngEff_ResearchComplete,t->owner);
    return 0;
}

static long wks_leech(struct Thing *a,long damage,TbBool magic)
{
    int pct=world_keepsake_passive(a,magic ? WksP_Siphon : WksP_Vampire);
    if (!magic) pct+=25*world_keepsake_curse(a,WksC_Ravenous);
    return damage*min(50,pct)/100;
}

static void wks_splash(struct Thing *a,struct Thing *t,long damage,int count,int radius,int rally)
{
    if (damage<=0 && !rally) return;
    int cx=t->mappos.x.stl.num,cy=t->mappos.y.stl.num;
    /* Resolve nearest rings first. Cap secondary targets and never hit the primary twice. */
    for (int r=0;r<=radius;r++)
    for (int y=cy-r;y<=cy+r;y++)
    for (int x=cx-r;x<=cx+r;x++) {
        if (max(abs(x-cx),abs(y-cy))!=r || x<0 || y<0 || x>=game.map_subtiles_x || y>=game.map_subtiles_y) continue;
        ThingIndex idx=get_mapwho_thing_index(get_map_block_at(x,y));
        for (int guard=0;idx && guard<THINGS_COUNT;guard++) {
            struct Thing *other=thing_get(idx);
            if (!thing_exists(other)) break;
            idx=other->next_on_mapblk;
            if (other==t || other->health<=0 || !thing_is_creature(other)) continue;
            if (rally && other->owner==a->owner) {
                if (other==a) continue;
                wks_heal(other,creature_control_get_from_thing(other)->max_health*rally/100);
            } else if (!rally && wks_enemy(a,other)) {
                apply_spell_damage_and_display_health(other,damage,a->owner);
            } else continue;
            if (--count==0) return;
        }
    }
}

static void wks_after_hit(struct Thing *a,struct Thing *t,long damage,TbBool magic,TbBool ranged)
{
    if (damage<=0 || !world_mode_active() || netstate_is_client() || !wks_enemy(a,t)) return; /* mp: server */
    if (!ranged && wks_set_of_mut(t) && a->health>0) {
        int reflect=world_keepsake_passive(t,magic ? WksP_Reflect : WksP_Retaliate);
        long back=damage*reflect/100 + (magic ? 0 : world_keepsake_passive(t,WksP_Thorns));
        if (back && !world_truce_no_harm(a,back,t->owner)) apply_spell_damage_and_display_health(a,back,t->owner);
        if (a->health>0 && wks_chance(t,WksP_Chill)) wks_rupture(t,a,3);
    }
    struct WorldKeepsakeSet *s=wks_set_of_mut(a);
    if (!s || a->health<=0) return;
    if (!ranged) wks_heal(a,wks_leech(a,damage,magic));
    if (t->health<=0) {
        if (world_keepsake_passive(a,WksP_Bloodlust)) s->frenzy_until=game.play_gameturn+8*WKS_TPS;
        wks_heal(a,creature_control_get_from_thing(a)->max_health*world_keepsake_passive(a,WksP_Renew)/100);
        wks_splash(a,a,0,6,5,world_keepsake_passive(a,WksP_Rally));
    } else {
        int corrupt=world_keepsake_passive(a,WksP_Corrupt), mark=world_keepsake_passive(a,WksP_Mark);
        if (corrupt || mark) {
            struct WksHex *h=&wks_hex[t->index];
            *h=(struct WksHex){t->creation_turn,game.play_gameturn+6*WKS_TPS,
                max(mark,wks_debuff(t,true)),max(corrupt,wks_debuff(t,false))};
        }
        if (!world_boss_resists_flinch(t)) {
            if (wks_chance(a,WksP_Frost)) wks_rupture(a,t,4);
            if (!magic && !ranged && wks_chance(a,WksP_Crush)) {
                wks_sunder_add(t,5);
                wks_rupture(a,t,2);
            }
            if (wks_charge(s,WksSp_Gravity)) {
                t->veloc_push_add.x.val+=max(-256,min(256,(a->mappos.x.val-t->mappos.x.val)/4));
                t->veloc_push_add.y.val+=max(-256,min(256,(a->mappos.y.val-t->mappos.y.val)/4));
                t->state_flags|=TF1_PushAdd;
                wks_rupture(a,t,5);
            }
        }
    }
    int storm=world_keepsake_passive(a,WksP_Storm);
    int chain=world_keepsake_passive(a,WksP_Chain);
    if (storm || chain) wks_splash(a,t,damage*max(storm,chain)/100,storm ? 4 : 2,6,0);
    if (!magic && !ranged) {
        int spin=world_keepsake_passive(a,WksP_Whirlwind);
        int cleave=world_keepsake_passive(a,WksP_Cleave);
        if (spin || cleave) wks_splash(a,t,damage*max(spin,cleave)/100,spin ? 8 : 3,3,0);
    }
    if (wks_charge(s,WksSp_Meteor)) {
        create_effect(&t->mappos,TngEff_ResearchComplete,a->owner);
        wks_splash(a,t,120,8,5,0); /* Meteor: splash is 60% of the primary strike. */
        if (t->health>0) apply_spell_damage_and_display_health(t,200,a->owner);
    }
    if (s->summon_until<=game.play_gameturn) {
        int count=world_keepsake_passive(a,WksP_Legion);
        if (!count) count=world_keepsake_passive(a,WksP_Summon);
        if (count) {
            long model=get_id(creature_desc,"SPIDERLING"),spell=get_id(spell_desc,"SPELL_SUMMON_SPIDERLING");
            if (model>0 && spell>0) thing_summon_temporary_creature(a,model,0,count,12*WKS_TPS,spell);
            s->summon_until=game.play_gameturn+45*WKS_TPS;
        }
    }
}
