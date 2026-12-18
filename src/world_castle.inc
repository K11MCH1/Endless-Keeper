/* Endless world: compile a pure CastlePlan into the same overlay used for
 * Blackglass and Gloamspire. One stable slot per design keeps SPC2 saves
 * independent of the order chunks are explored. */
#include "world_castle.h"

static TbBool sp_black(const struct SpPiece *p)
{
    for (int i=0; i<p->nkeepers; ++i)
        if (p->keepers[i].player==7) return true;
    return false;
}

static TbBool castle_piece(struct SpPiece *p, int number)
{
    static const char *const styles[]={"Citadel","Spire","Catacombs"};
    static const uint8_t kinds[]={SlbT_ROCK,SlbT_ROCK,SlbT_CLAIMED,SlbT_TREASURE,
        SlbT_TRAINING,SlbT_BARRACKS,SlbT_GRAVEYARD,SlbT_LIBRARY,SlbT_LAIR,
        SlbT_WATER,SlbT_DUNGHEART,SlbT_CLAIMED,SlbT_CLAIMED};
    const uint64_t seed=sp_mix(wg_world_seed(world_generator())^UINT64_C(0x636173746c650000)^number);
    struct CastlePlan plan;
    castle_layout(&plan,(uint32_t)seed,number%3);
    const int w=plan.w, h=plan.h, size=w*h;
    memset(p,0,sizeof(*p));
    snprintf(p->name,sizeof(p->name),"Black %s %02d",styles[number%3],1+number/3);
    p->hash=sp_fnv(2166136261u,(const uint8_t *)p->name,strlen(p->name));
    p->hash=sp_fnv(p->hash,&plan.tile[0][0],sizeof(plan.tile));
    if (!p->hash) p->hash=1;
    p->cmin=2;
    p->cmax=9;
    p->chance=100;
    p->weight=1;
    p->w=w;
    p->h=h;
    p->kind=malloc(size);
    p->tex=malloc(size);
    p->owner=malloc(size);
    p->door=calloc(size,1);
    p->mask=calloc(size,1);
    p->dist=calloc((w+2*SP_FRINGE)*(h+2*SP_FRINGE),1);
    p->things=calloc(plan.posts+plan.traps,sizeof(*p->things));
    if (!p->kind || !p->tex || !p->owner || !p->door || !p->mask || !p->dist || !p->things) {
        sp_free_piece(p);
        return false;
    }
    int door=get_id(door_desc,"MAGIC");
    for (int y=0; y<h; y++)
        for (int x=0; x<w; x++) {
            int t=plan.tile[y][x], i=y*w+x;
            p->kind[i]=kinds[t];
            p->tex[i]=t==CtPool ? BLOODY_POOL_SET : 2;
            /* Keep the outer shell during the fringe flood, then give rock
             * back to neutral. Only the uncarved void blends with the land. */
            p->owner[i]=(t==CtVoid || t==CtPool) ? SPO_Neutral : SPO_Keeper0;
            if (t==CtGate1 || t==CtGate2) p->door[i]=door>0 ? door : 2;
        }
    sp_blend(p);
    for (int i=0; i<size; ++i)
        if (p->kind[i]==SlbT_ROCK) p->owner[i]=SPO_Neutral;
    p->nkeepers=1;
    p->keepers[0]=(struct SpKeeper){7,plan.heart.x,plan.heart.y,p->cx1,p->cy1,p->cx2,p->cy2};
    for (int group=0; group<2; group++)
        for (int is_gate=0; is_gate<=1; is_gate++)
            for (int j=0; j<4; j++) {
                struct CastlePoint a=is_gate ? plan.gate[group][j] : plan.eye[group][j];
                p->wards.point[p->wards.count++]=(struct WardPoint){a.x,a.y,group+1,is_gate};
            }
    p->trap_cycle[0]=get_id(trap_desc,"LIGHTNING");
    p->trap_cycle[1]=get_id(trap_desc,"POISON_GAS");
    p->trap_cycle[2]=get_id(trap_desc,"WORD_OF_POWER");
    const int scale=COORD_PER_STL*STL_PER_SLB;
    for (int i=0; i<plan.posts; i++) {
        struct CastlePoint a=plan.post[i];
        int post=UD_POST | (i>=plan.elite_from ? UD_ELITE : 0) | (a.y<<7) | a.x;
        p->things[p->nthings++]=(struct SpThing){a.x*scale+scale/2,a.y*scale+scale/2,
            TCls_Creature,SPO_Keeper0,1,get_id(creature_desc,"SKELETON"),post,0};
    }
    for (int i=0; i<plan.traps; i++) {
        struct CastlePoint a=plan.trap[i];
        p->things[p->nthings++]=(struct SpThing){a.x*scale+scale/2,a.y*scale+scale/2,
            TCls_Trap,SPO_Keeper0,0,p->trap_cycle[0],i,0};
    }
    return true;
}

/* Distance to the nearest start is 1-Lipschitz. Reject an entire
 * footprint if any part could cross the Circle 1 boundary. */
static TbBool castle_outside_first(const struct SpPiece *p, int64_t x0, int64_t y0)
{
    const int x=(p->cx1+p->cx2)/2, y=(p->cy1+p->cy2)/2;
    double radius=hypot(p->cx2-x,p->cy2-y);
    return world_circle_of_distance(world_circles_distance(x0+x,y0+y)-radius)>=2;
}
