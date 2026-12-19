/** @file world_castle.h
 * Endless world: pure, seeded floor plans for the Black faction.
 * Also compiled by the standalone reachability test.
 */
#ifndef WORLD_CASTLE_H
#define WORLD_CASTLE_H
#include <stdint.h>
#include <string.h>

enum CastleTile { CtVoid, CtRock, CtFloor, CtVault, CtSchool, CtBarracks, CtGraves,
    CtLibrary, CtLair, CtPool, CtHeart, CtGate1, CtGate2, CtWater, CtWall, CtTorch };
enum { CastleSide=126, CastleRows=4, CastleColumns=6 };
struct CastlePoint { int x, y; };
struct CastlePlan {
    uint8_t tile[CastleSide][CastleSide];
    struct CastlePoint eye[2][4], gate[2][4], heart, entrance;
    struct CastlePoint post[64], trap[16];
    int posts, elite_from, traps, w, h;
    uint32_t rng;
};

static int castle_roll(struct CastlePlan *p, unsigned n)
{
    uint32_t x=p->rng;
    x^=x<<13;
    x^=x>>17;
    x^=x<<5;
    p->rng=x;
    return (int)(x%n);
}

static void castle_rect(struct CastlePlan *p, int x, int y, int rx, int ry, int tile)
{
    for (int j=y-ry; j<=y+ry; j++)
        for (int i=x-rx; i<=x+rx; i++)
            p->tile[j][i]=(uint8_t)tile;
}

/* A stairway of overlapping squares is passable by large walkers at
 * every diagonal turn. Narrow the four thresholds to one slab each. */
static void castle_tunnel(struct CastlePlan *p, struct CastlePoint a, struct CastlePoint b, int width)
{
    int dx=b.x-a.x, dy=b.y-a.y;
    int n=(dx<0?-dx:dx)+(dy<0?-dy:dy);
    if (!n) return;
    for (int i=0; i<=n; i++)
        castle_rect(p,a.x+dx*i/n,a.y+dy*i/n,width,width,CtFloor);
}

#include "world_castle_districts.inc"

/* Keep generator 12's exact RNG sequence and tile hash for SPC2 saves. */
static void castle_layout(struct CastlePlan *p, uint32_t seed, int style)
{
    memset(p,0,sizeof(*p));
    p->rng=seed ? seed : 1;
    /* Four ranks in each of two independent wings. A sloped axis shifts
     * successive halls. In a branching keep the galleries bend back. */
    int split=2+castle_roll(p,2), cols=split+2+castle_roll(p,2);
    int stride=13+castle_roll(p,3), rise=style==1 ? 6+castle_roll(p,3) : 0;
    int pitch=12+castle_roll(p,3);
    int left=11, top=10;
    struct CastlePoint room[CastleColumns][CastleRows];
    for (int i=0; i<cols; i++) {
        int shift=style==2 ? (i%3==1 ? 9 : castle_roll(p,5)) : i*rise;
        for (int j=0; j<4; j++)
            room[i][j]=(struct CastlePoint){left+i*stride+castle_roll(p,3)-1,
                top+shift+j*pitch+castle_roll(p,5)-2};
    }
    int entry=castle_roll(p,4);
    p->entrance=(struct CastlePoint){2,room[0][entry].y};
    castle_tunnel(p,p->entrance,room[0][entry],1);
    const int last=cols-1, spine=left+last*stride+14;
    int hy=(room[last][1].y+room[last][2].y)/2+castle_roll(p,7)-3;
    p->heart=(struct CastlePoint){spine+10,hy};
    p->w=p->heart.x+10;
    p->h=top+3*pitch+(style==2 ? 9 : last*rise)+12;
    for (int wing=0; wing<2; wing++) {
        int first=wing ? split : 0, end=wing ? cols : split;
        /* A random spanning tree, growing from an arbitrary chamber.
         * Every eye is accessible from any entry to its wing. */
        int root=first+castle_roll(p,end-first);
        for (int j=1; j<4; j++)
            castle_tunnel(p,room[root][j-1],room[root][j],1);
        for (int i=first; i<end; i++) {
            if (i==root) continue;
            int parent=i<root ? i+1 : i-1, fork=castle_roll(p,4);
            for (int j=0; j<4; j++) {
                if (j==fork || castle_roll(p,3)==0)
                    castle_tunnel(p,room[i][j],room[parent][j],1);
                else
                    castle_tunnel(p,room[i][j],room[i][j+(j<fork?1:-1)],1);
            }
        }
        for (int j=0; j<4; j++) {
            struct CastlePoint a=room[end-1][j];
            struct CastlePoint b=wing ? (struct CastlePoint){spine,a.y} : room[end][j];
            int gx=left+(end-1)*stride+stride/2;
            int gy=(a.y+b.y)/2;
            struct CastlePoint gate={gx,gy};
            p->gate[wing][j]=gate;
            castle_tunnel(p,a,(struct CastlePoint){gx-3,gy},1);
            castle_tunnel(p,b,(struct CastlePoint){gx+3,gy},1);
            castle_rect(p,gx,gy,2,0,CtFloor);
            if (wing) castle_tunnel(p,b,(struct CastlePoint){spine,hy},1);
        }
    }
    castle_tunnel(p,(struct CastlePoint){spine,hy},p->heart,1);
    for (int wing=0; wing<2; wing++) {
        int first=wing ? split : 0, end=wing ? cols : split;
        if (wing) p->elite_from=p->posts;
        for (int j=0; j<4; j++) {
            int e=first+castle_roll(p,end-first);
            p->eye[wing][j]=room[e][j];
            for (int i=first; i<end; i++) {
                int x=room[i][j].x, y=room[i][j].y;
                int rx=3+castle_roll(p,2), ry=3+castle_roll(p,2);
                castle_rect(p,x,y,rx,ry,CtFloor);
                int type=(i==first && j==0) ? CtVault : CtSchool+castle_roll(p,5);
                castle_rect(p,x,y,rx-1,ry-1,type);
                p->post[p->posts++]=(struct CastlePoint){x-1,y-1};
                if (i==e || castle_roll(p,2))
                    p->post[p->posts++]=(struct CastlePoint){x+1,y+1};
                if (i==e) p->trap[p->traps++]=(struct CastlePoint){x-3,y};
            }
            struct CastlePoint g=p->gate[wing][j];
            castle_rect(p,g.x,g.y,0,2,CtRock);
            p->tile[g.y][g.x]=wing ? CtGate2 : CtGate1;
        }
    }
    castle_rect(p,spine+10,hy,6,7,CtFloor);
    castle_rect(p,spine+10,hy,4,5,CtPool);
    castle_rect(p,spine+10,hy,5,1,CtFloor);
    castle_rect(p,spine+10,hy,1,1,CtHeart);
    /* Closed rock shell prevents a dig around a sealed threshold.
     * Leave the western approach open to the blending ring. */
    for (int y=1; y<p->h-1; y++)
        for (int x=1; x<p->w-1; x++) {
            if (p->tile[y][x]!=CtVoid || (x<=1 && y>=p->entrance.y-1 && y<=p->entrance.y+1)) continue;
            for (int j=y-1; j<=y+1; j++)
                for (int i=x-1; i<=x+1; i++)
                    if (p->tile[j][i]>=CtFloor) p->tile[y][x]=CtRock;
        }
}
#endif
