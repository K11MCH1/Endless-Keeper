/* Special caves in the streamed world. Generated floors and loot belong to
 * chunks. Only the mechanism, its guards' trigger and the seal persist here.
 * All coordinates in the save block are world slabs, never Thing indices. */
enum VaultState { VsClosed, VsRising, VsOpen, VsAmbush, VsSpent };
struct VaultSite {
    int64_t x,y;
    uint32_t code;
    uint16_t age,hp[2];
    uint8_t state;
};
static struct VaultSite *vault_sites;
static size_t vault_count,vault_cap;

static void vault_reset(void)
{
    free(vault_sites);
    vault_sites=NULL;
    vault_cap=vault_count=0;
}

static size_t vault_size(void) { return 27*vault_count; }
static void vault_save(uint8_t *buf)
{
    for (size_t i=0;i<vault_count;i++,buf+=27)
    {
        const struct VaultSite *s=&vault_sites[i];
        memcpy(buf,&s->x,8);
        memcpy(buf+8,&s->y,8);
        memcpy(buf+16,&s->code,4);
        memcpy(buf+20,&s->age,2);
        memcpy(buf+22,s->hp,4);
        buf[26]=s->state;
    }
}
static TbBool vault_load(const uint8_t *buf,size_t len)
{
    if (len%27) return false;
    size_t n=len/27;
    struct VaultSite *sites=n ? calloc(n,sizeof(*sites)) : NULL;
    if (n && !sites) return false;
    for (size_t i=0;i<n;i++,buf+=27)
    {
        struct VaultSite *s=&sites[i];
        memcpy(&s->x,buf,8);
        memcpy(&s->y,buf+8,8);
        memcpy(&s->code,buf+16,4);
        memcpy(&s->age,buf+20,2);
        memcpy(s->hp,buf+22,4);
        s->state=buf[26];
        if (!s->code || s->state>VsSpent || s->x < INT32_MIN*(int64_t)WG_CHUNK ||
            s->x > INT32_MAX*(int64_t)WG_CHUNK || s->y < INT32_MIN*(int64_t)WG_CHUNK ||
            s->y > INT32_MAX*(int64_t)WG_CHUNK)
        {
            free(sites);
            return false;
        }
    }
    vault_reset();
    vault_sites=sites;
    vault_count=vault_cap=n;
    return true;
}
/* KFX_RULETEST=vault re-reads a partial lift and a damaged seal. */
TbBool vault_test_reload(void)
{
    size_t n=vault_size();
    uint8_t *buf=n ? malloc(2*n) : NULL;
    if (!buf) return false;
    vault_save(buf);
    TbBool ok=vault_load(buf,n) && vault_size()==n;
    if (ok) {
        vault_save(buf+n);
        ok=!memcmp(buf,buf+n,n);
    }
    free(buf);
    return ok;
}
static void vault_register(const struct WgStructRef *ref)
{
    for (size_t i=0;i<vault_count;i++)
        if (vault_sites[i].x==ref->origin_x && vault_sites[i].y==ref->origin_y) return;
    if (vault_count==vault_cap)
    {
        size_t n=vault_cap ? 2*vault_cap : 32;
        struct VaultSite *v=realloc(vault_sites,n*sizeof(*v));
        if (!v) return;
        vault_sites=v;
        vault_cap=n;
    }
    struct VaultSite *s=&vault_sites[vault_count++];
    memset(s,0,sizeof(*s));
    s->x=ref->origin_x;
    s->y=ref->origin_y;
    s->code=ref->vault;
    s->hp[0]=s->hp[1]=VaultHP;
}

/* Add once, in the chunk containing the spawn. The chunk's freeze record
 * subsequently owns the loot and creatures, including the underwater flag. */
static void vault_add(struct WorldChunkData *cd,const struct WgStructRef *ref,
    int u,int v,int cls,int model,int flags)
{
    if (model<=0 || cd->thing_count>=WORLD_MAX_THINGS_PER_CHUNK) return;
    int turn=vault_plan(ref->vault).turn;
    int64_t x=ref->origin_x+vault_dx(turn,u,v)-(int64_t)cd->cx*WG_CHUNK;
    int64_t y=ref->origin_y+vault_dy(turn,u,v)-(int64_t)cd->cy*WG_CHUNK;
    if (x<0 || y<0 || x>=WG_CHUNK || y>=WG_CHUNK) return;
    int slab=cd->kind[y*WG_CHUNK+x];
    if (flags && slab!=SlbT_WATER) return;
    if (!flags && slab!=SlbT_PATH && slab!=SlbT_CLAIMED && slab!=SlbT_TREASURE && slab!=SlbT_LIBRARY) return;
    struct WorldThing *t=&cd->things[cd->thing_count++];
    memset(t,0,sizeof(*t));
    t->owner=cls==TCls_Object ? WOwn_Neutral : WOwn_Heroes;
    t->oclass=cls;
    t->model=model;
    t->flags=flags;
    t->level=cls==TCls_Creature ? 1 : 0;
    t->extra=cls==TCls_Trap;
    t->x=subtile_coord_center(slab_subtile_center(x));
    t->y=subtile_coord_center(slab_subtile_center(y));
    t->health=t->z=-1;
}

static void vault_populate(struct WorldChunkData *cd,const struct WgStructRef *ref,const char *const decor[3])
{
    struct VaultPlan p=vault_plan(ref->vault);
    if (world_setpiece_in_box(ref->bbox_x1,ref->bbox_y1,ref->bbox_x2,ref->bbox_y2))
    {
        /* An authored site can replace the trigger on the next chunk.
         * Leave any surviving part of the room accessible. */
        for (int j=-p.wide;j<=p.wide;j++)
        {
            int64_t x=ref->origin_x+vault_dx(p.turn,2,p.shift+j)-(int64_t)cd->cx*WG_CHUNK;
            int64_t y=ref->origin_y+vault_dy(p.turn,2,p.shift+j)-(int64_t)cd->cy*WG_CHUNK;
            if (x<0 || y<0 || x>=WG_CHUNK || y>=WG_CHUNK) continue;
            int i=(int)(y*WG_CHUNK+x);
            cd->wall[i]=cd->door[i]=0;
            cd->kind[i]=SlbT_PATH;
            cd->owner[i]=WOwn_Neutral;
        }
        return;
    }
    vault_register(ref);
    const int bend=p.side*(1+(int)((ref->vault>>28)%3));
    const int circle=world_circle_at_world(ref->origin_x,ref->origin_y);
    if (p.guard<=1)
    {
        const char *name=p.guard && circle>=2 ? "EARTH_ELEMENTAL" : "SKELETON";
        vault_add(cd,ref,-6,bend,TCls_Creature,get_id(creature_desc,name),0);
        if (!p.guard && (ref->vault&16)) vault_add(cd,ref,-5,bend,TCls_Creature,get_id(creature_desc,name),0);
    }
    if (p.water) vault_add(cd,ref,-7,bend+1,TCls_Creature,get_id(creature_desc,"SAHUAGIN"),WTF_WaterAmbush);
    if (p.kind==VkDecoy && p.trap==VtPool)
        for (int i=-1;i<=1;i+=2)
            vault_add(cd,ref,5,p.shift+i,TCls_Creature,get_id(creature_desc,"SAHUAGIN"),WTF_WaterAmbush);
    if (p.kind==VkDecoy && p.trap==VtCube)
        vault_add(cd,ref,4,p.shift,TCls_Trap,get_id(trap_desc,"GELATINOUS_CUBE_TRAP"),0);
    if (p.kind==VkStatue || p.kind==VkBrazier || p.gem || p.second)
    {
        const int dy=p.second ? (p.shift>0 ? -5 : 5) : 0;
        if (p.kind!=VkLibrary)
        {
            int before=cd->thing_count;
            int grade=max(1,min(9,circle));
            vault_add(cd,ref,5,p.shift+dy,TCls_Object,world_keepsake_object_model(grade),0);
            if (grade>=8 && cd->thing_count>before) cd->things[before].extra=0x4b00 | grade;
        }
    }
    for (int i=0;i<2;i++)
    {
        int dir=i ? 1 : -1;
        vault_add(cd,ref,p.arm[i]-1,5*dir,TCls_Object,get_id(object_desc,decor[(ref->vault+i)%3]),0);
        if (p.kind!=VkLibrary) vault_add(cd,ref,-2,2*dir,TCls_Object,get_id(object_desc,decor[(ref->vault+i+1)%3]),0);
    }
}

static TbBool vault_at(const struct VaultSite *s,int u,int v,MapSlabCoord *x,MapSlabCoord *y)
{
    int turn=vault_plan(s->code).turn;
    return world_engine_slab(s->x+vault_dx(turn,u,v),s->y+vault_dy(turn,u,v),x,y);
}

/* Slab graphics are rebuilt on chunk load and when a neighbour changes.
 * Identify a concealed slab by its world coordinates, even before its
 * entrance marker exists. The second decoy uses a perpendicular wall. */
TbBool vault_false_wall(MapSlabCoord x,MapSlabCoord y)
{
    if (!vault_count || !world_mode_active()) return false;
    int64_t wx,wy;
    world_slab_to_world(x,y,&wx,&wy);
    for (size_t i=0;i<vault_count;i++) {
        const struct VaultSite *s=&vault_sites[i];
        int64_t dx=wx-s->x,dy=wy-s->y;
        if (dx < -5 || dx > 5 || dy < -5 || dy > 5) continue;
        struct VaultPlan p=vault_plan(s->code);
        if (p.kind!=VkDirt && p.kind!=VkDecoy) continue;
        if (dx==vault_dx(p.turn,2,p.shift) && dy==vault_dy(p.turn,2,p.shift)) return true;
        if (p.second) {
            int v=p.shift+(p.shift>0 ? -3 : 3);
            if (dx==vault_dx(p.turn,5,v) && dy==vault_dy(p.turn,5,v)) return true;
        }
    }
    return false;
}

TbBool vault_object(const struct Thing *t,int type)
{
    return t && t->class_id==TCls_Object && (t->flags&TAF_Vault) && t->valuable.unusedparam==type;
}
const char *vault_hint(const struct Thing *t)
{
    if (!t || !(t->flags&TAF_Vault)) return NULL;
    switch (t->valuable.unusedparam)
    {
    case VoStatue: return "Ancient statue. Slap the bronze guardian to lift the fortified wall.";
    case VoCold: return "Cold brazier. Strike it with Lightning or possess a creature and use Fireball, Meteor or Flame Breath.";
    case VoLit: return "Lit brazier. The seal has been released.";
    case VoWard: return "Door ward. Destroy both garnets to break the shield on the door.";
    default: return NULL;
    }
}
static TbBool vault_matches(const struct VaultSite *s,int u,int v,const struct Thing *t)
{
    MapSlabCoord x,y;
    return vault_at(s,u,v,&x,&y) && x==subtile_slab(t->mappos.x.stl.num) && y==subtile_slab(t->mappos.y.stl.num);
}
TbBool vault_use(struct Thing *t,int type)
{
    if (!vault_object(t,type)) return false;
    for (size_t i=0;i<vault_count;i++)
    {
        struct VaultSite *s=&vault_sites[i];
        if (s->state!=VsClosed) continue;
        struct VaultPlan p=vault_plan(s->code);
        if (type!=(p.kind==VkStatue ? VoStatue : p.kind==VkBrazier ? VoCold : -1)) continue;
        if (!vault_matches(s,-1,p.side,t)) continue;
        s->state=VsRising;
        s->age=0;
        return true;
    }
    return false;
}
/* Library shelves are the original slab columns. The secret is only a
 * coordinate in the room, with no special sprite, light or cursor. */
TbBool vault_shelf(PlayerNumber player,MapSubtlCoord x,MapSubtlCoord y)
{
    if (!vault_count || subtile_coords_invalid(x,y) || !subtile_revealed(x,y,player) ||
        get_slabmap_block(subtile_slab(x),subtile_slab(y))->kind!=SlbT_LIBRARY) return false;
    for (size_t i=0;i<vault_count;i++) {
        struct VaultSite *s=&vault_sites[i];
        struct VaultPlan p=vault_plan(s->code);
        MapSlabCoord a,b;
        if (s->state==VsClosed && p.kind==VkLibrary && vault_at(s,p.shelf_u,p.shelf_v,&a,&b) &&
            a==subtile_slab(x) && b==subtile_slab(y)) {
            s->state=VsRising;
            s->age=0;
            return true;
        }
    }
    return false;
}
static struct Thing *vault_brazier(MapSubtlCoord x,MapSubtlCoord y)
{
    if (!vault_count || subtile_coords_invalid(x,y)) return INVALID_THING;
    return get_object_at_subtile_of_model_and_owned_by(slab_subtile_center(subtile_slab(x)),
        slab_subtile_center(subtile_slab(y)),get_id(object_desc,"STATUE2"),-1);
}
TbBool vault_cold_at(MapSubtlCoord x,MapSubtlCoord y)
{
    return vault_object(vault_brazier(x,y),VoCold);
}
TbBool vault_bolt(MapSubtlCoord x,MapSubtlCoord y)
{
    return vault_use(vault_brazier(x,y),VoCold);
}

/* Swept test also covers a Flame Breath beam, whose Thing only exists at
 * the far endpoint. Keeper lightning is handled at its paid impact. */
void vault_fire(const struct Thing *caster,ThingModel shot,const struct Coord3d *a,const struct Coord3d *b)
{
    if (!vault_count || !thing_exists(caster) || caster->class_id!=TCls_Creature ||
        !(caster->alloc_flags&TAlF_IsControlled) ||
        (shot!=ShM_Fireball && shot!=ShM_Firebomb && shot!=ShM_FlameBreathe && shot!=ShM_Lightning)) return;
    int dx=b->x.val-a->x.val,dy=b->y.val-a->y.val;
    int n=1+max(abs(dx),abs(dy))/128;
    for (int i=0;i<=n;i++)
    {
        int x=coord_subtile(a->x.val+(int64_t)i*dx/n),y=coord_subtile(a->y.val+(int64_t)i*dy/n);
        if (subtile_coords_invalid(x,y) || (get_map_block_at(x,y)->flags&SlbAtFlg_Blocking)) break;
        vault_bolt(x,y);
    }
}

static void vault_break_ward(struct Thing *t)
{
    if (t->light_id) {
        light_delete_light(t->light_id);
        t->light_id=0;
    }
    t->flags|=TAF_Eyestalk;
    t->valuable.unusedparam=VoBroken;
    t->health=0;
    t->clipbox_size_xy=t->solid_size_xy=0;
    t->clipbox_size_z=t->solid_size_z=0;
    int anim=get_anim_id_("VAULT_BROKEN");
    if (anim>0) set_thing_animation(t,anim,0);
    t->anim_time=t->current_frame=0;
}
void vault_ward_hit(struct Thing *t)
{
    for (size_t i=0;i<vault_count;i++)
    {
        struct VaultSite *s=&vault_sites[i];
        struct VaultPlan p=vault_plan(s->code);
        if (p.kind!=VkWards) continue;
        for (int j=0;j<2;j++) if (vault_matches(s,p.arm[j],j?5:-5,t))
        {
            s->hp[j]=max(0,t->health);
            if (!s->hp[j]) {
                /* Play smash.wav on the lethal hit only. Thawing debris also calls vault_break_ward. */
                thing_play_sample(t,970,NORMAL_PITCH,0,3,0,2,FULL_LOUDNESS);
                create_effect(&t->mappos,TngEff_RockChips,t->owner);
                vault_break_ward(t);
            }
            return;
        }
    }
}

/* Mechanisms use the same immobile object base as stronghold objectives.
 * Markers carry the local rendering data to joined players too. */
static struct Thing *vault_prop(const struct VaultSite *s,int u,int v,int type,int hp)
{
    static const char *const art[]={"","","VAULT_BRAZIER","VAULT_LIT",
        "VAULT_WARD","","VAULT_BROKEN"};
    MapSlabCoord x,y;
    if (!vault_at(s,u,v,&x,&y)) return INVALID_THING;
    int model=get_id(object_desc,"STATUE2");
    if (model<=0) return INVALID_THING;
    struct Thing *t=get_object_at_subtile_of_model_and_owned_by(slab_subtile_center(x),slab_subtile_center(y),model,-1);
    if (thing_exists(t) && !(t->flags&TAF_Vault)) return INVALID_THING;
    if (!hp && type!=VoBroken) {
        if (thing_exists(t)) t->health=-1;
        return INVALID_THING;
    }
    if (!thing_exists(t))
    {
        struct Coord3d pos;
        set_coords_to_slab_center(&pos,x,y);
        pos.z.val=get_floor_height_at(&pos);
        t=create_object(&pos,model,(type==VoWard || type==VoBroken) ? PLAYER_GOOD : game.neutral_player_num,-1);
        if (thing_is_invalid(t)) return INVALID_THING;
    }
    if (!vault_object(t,type))
    {
        t->flags|=TAF_Vault;
        t->valuable.unusedparam=type;
        t->movement_flags|=TMvF_Immobile;
        if (type==VoEntrance) t->rendering_flags|=TRF_Invisible;
        /* The ancient statue keeps the original STATUE2 in both views. */
        else if (type!=VoStatue)
        {
            t->sprite_size=300;
            if (type==VoBroken) {
                vault_break_ward(t);
                return t;
            }
            int anim=get_anim_id_(art[type]);
            if (anim>0) set_thing_animation(t,anim,142);
            if ((type==VoLit || type==VoWard) && !t->light_id) {
                struct InitLight light={0};
                light.mappos=t->mappos;
                light.mappos.z.val+=(type==VoWard ? 2 : 1)*COORD_PER_STL;
                light.flags=1;
                light.intensity=type==VoWard ? 43 : 31;
                light.radius=(type==VoWard ? 6 : 5)*COORD_PER_STL;
                light.is_dynamic=1;
                t->light_id=light_create_light(&light);
            }
        }
        if (type==VoWard)
        {
            t->flags|=TAF_Eyestalk;
            t->clipbox_size_xy=t->solid_size_xy=176;
            t->clipbox_size_z=t->solid_size_z=384;
        }
    }
    t->health=hp;
    return t;
}
static void vault_marker(struct VaultSite *s,int u,int v,int turn,int width,int age,TbBool show)
{
    struct Thing *t=vault_prop(s,u,v,VoEntrance,show);
    if (thing_exists(t)) t->valuable.gold_stored=turn+4*width+16*age;
}
static TbBool vault_occupied(MapSlabCoord x,MapSlabCoord y,TbBool intruder)
{
    for (int j=-1;j<=1;j++) for (int i=-1;i<=1;i++)
    {
        struct Map *b=get_map_block_at(slab_subtile_center(x)+i,slab_subtile_center(y)+j);
        int guard=0;
        for (ThingIndex n=get_mapwho_thing_index(b);n && ++guard<THINGS_COUNT;)
        {
            struct Thing *t=thing_get(n);
            if (!thing_exists(t)) break;
            if (t->class_id==TCls_Creature && (!intruder ||
                (t->owner!=PLAYER_GOOD && t->owner!=game.neutral_player_num))) return true;
            n=t->next_on_mapblk;
        }
    }
    return false;
}
static void vault_ambush(struct VaultSite *s,struct VaultPlan p,MapSlabCoord x,MapSlabCoord y)
{
    if (s->state==VsAmbush)
    {
        struct Thing *door=get_door_for_position(slab_subtile_center(x),slab_subtile_center(y));
        if (!thing_exists(door) || door->owner!=PLAYER_GOOD) { s->state=VsSpent; return; }
        door->flags|=TAF_Sealed;
        if (++s->age>=8*max(1,turns_per_second))
        {
            door->flags&=~TAF_Sealed;
            destroy_door(door);
            s->state=VsSpent;
        }
        return;
    }
    MapSlabCoord a,b;
    if (!vault_at(s,5,p.shift,&a,&b)) return;
    TbBool entered=false;
    for (int u=3;u<=6 && !entered;u++)
        for (int v=-1;v<=1;v++)
            if (vault_at(s,u,p.shift+v,&a,&b) && vault_occupied(a,b,true)) { entered=true; break; }
    if (!entered) return;
    s->state=VsSpent;
    /* Cubes and submerged ambushers are placed as real traps on generation. */
    if (p.trap==VtBones || p.trap==VtStone ||
        (p.trap==VtPool && vault_at(s,5,p.shift+1,&a,&b) && get_slabmap_block(a,b)->kind==SlbT_ICE))
    {
        TbBool stone=p.trap==VtStone && world_circle_at_world(s->x,s->y)>=2;
        int model=get_id(creature_desc,stone ? "EARTH_ELEMENTAL" : "SKELETON");
        if (model<=0) model=get_id(creature_desc,"SKELETON");
        for (int j=-1;j<=1;j+=2)
        {
            if (!vault_at(s,5,p.shift+j,&a,&b) || vault_occupied(a,b,false) || slab_is_wall(a,b)) continue;
            struct Coord3d pos;
            set_coords_to_slab_center(&pos,a,b);
            pos.z.val=get_floor_height_at(&pos);
            struct Thing *t=create_creature(&pos,model,PLAYER_GOOD);
            if (!thing_exists(t)) continue;
            init_creature_level(t,world_circles_level_at_world(s->x,s->y,1,NULL)-1);
            create_effect(&pos,TngEff_DirtRubbleBig,PLAYER_GOOD);
            if (stone) break;
        }
    }
    if (p.seal && !vault_occupied(x,y,false) && get_slabmap_block(x,y)->kind==SlbT_PATH)
    {
        int model=get_id(door_desc,"MAGIC");
        if (model>0 && world_place_door(x,y,PLAYER_GOOD,model)) {
            s->state=VsAmbush;
            s->age=0;
            struct Thing *door=get_door_for_position(slab_subtile_center(x),slab_subtile_center(y));
            if (thing_exists(door)) door->flags|=TAF_Sealed;
        }
    }
}

static void vault_lift(struct VaultSite *s,struct VaultPlan p)
{
    MapSlabCoord x[5],y[5];
    for (int j=0;j<=2*p.wide;j++)
        if (!vault_at(s,2,p.shift-p.wide+j,&x[j],&y[j])) return;
    if (++s->age<VAULT_LIFT_TURNS)
    {
        if (!(s->age%3))
        {
            int j=(s->age/3)%(2*p.wide+1);
            struct Coord3d pos;
            set_coords_to_slab_center(&pos,x[j],y[j]);
            pos.x.val-=vault_dx(p.turn,425,0);
            pos.y.val-=vault_dy(p.turn,425,0);
            pos.z.val=400+12*s->age;
            create_effect(&pos,s->age%2 ? TngEff_RockChips : TngEff_DirtRubble,game.neutral_player_num);
            pos.z.val=COORD_PER_STL+32;
            create_effect_element(&pos,TngEffElm_Cloud1,game.neutral_player_num);
        }
        return;
    }
    for (int j=0;j<=2*p.wide;j++)
    {
        if (!slab_is_wall(x[j],y[j])) continue;
        place_slab_type_on_map(SlbT_PATH,slab_subtile_center(x[j]),slab_subtile_center(y[j]),game.neutral_player_num,0);
        do_slab_efficiency_alteration(x[j],y[j]);
    }
    s->state=VsOpen;
}
static void vault_turn(void)
{
    for (size_t i=0;i<vault_count;i++)
    {
        struct VaultSite *s=&vault_sites[i];
        struct VaultPlan p=vault_plan(s->code);
        MapSlabCoord x,y;
        TbBool gate=vault_at(s,2,p.shift,&x,&y);
        if (p.kind==VkWards)
        {
            for (int j=0;j<2;j++)
            {
                int u=p.arm[j],v=j ? 5 : -5;
                if (s->hp[j]) {
                    struct Thing *t=vault_prop(s,u,v,VoWard,s->hp[j]);
                    if (thing_exists(t)) undead_track_ward(t);
                } else {
                    /* One frame per turn, held on the rubble. The saved death
                     * turn also resumes a break in progress after a thaw. */
                    int age=ward_remains_age(s->x+vault_dx(p.turn,u,v),s->y+vault_dy(p.turn,u,v));
                    if (age<0) continue;
                    struct Thing *t=vault_prop(s,u,v,VoBroken,0);
                    if (thing_exists(t) && t->max_frames) {
                        t->current_frame=min(age,t->max_frames-1);
                        t->anim_time=t->current_frame*256;
                    }
                }
            }
            if (!gate) continue;
            struct Thing *door=get_door_for_position(slab_subtile_center(x),slab_subtile_center(y));
            if (!thing_exists(door) || door->owner!=PLAYER_GOOD) continue;
            if (s->hp[0] || s->hp[1]) door->flags|=TAF_Sealed;
            else door->flags&=~TAF_Sealed;
            continue;
        }
        if (p.kind==VkDirt || p.kind==VkDecoy)
        {
            if (!gate) continue;
            TbBool hidden=vault_dirt(get_slabmap_block(x,y)->kind);
            vault_marker(s,1,p.shift,p.turn,0,0,hidden);
            if (!hidden && p.kind==VkDecoy && s->state!=VsSpent) vault_ambush(s,p,x,y);
            if (p.second)
            {
                int side=p.shift>0 ? -1 : 1;
                if (vault_at(s,5,p.shift+3*side,&x,&y))
                    vault_marker(s,5,p.shift+2*side,(p.turn+4+side)&3,0,0,vault_dirt(get_slabmap_block(x,y)->kind));
            }
            continue;
        }
        if (p.kind==VkBrazier) vault_prop(s,-1,p.side,s->state==VsClosed ? VoCold : VoLit,1);
        else if (p.kind==VkStatue) vault_prop(s,-1,p.side,VoStatue,1);
        if (s->state==VsRising) vault_lift(s,p);
        vault_marker(s,1,p.shift,p.turn,p.wide,s->age,s->state!=VsOpen);
    }
}
