/** @file world_stronghold.c
 * Endless world. Plan the approaches and the routes to the objective before adding rooms.
 * The terrain sampler is supplied by the caller. The same plan is rebuilt for each chunk of a site.
 */
#include "world_stronghold.h"
#include "world_gen.h"
#include <stdlib.h>
#include <string.h>

static int smaller(int a, int b) { return a < b ? a : b; }
static int larger(int a, int b) { return a > b ? a : b; }

int sh_layout_size(int fortress, int tier)
{
    static const int sizes[2][5] = {{21, 27, 33, 41, 51}, {31, 39, 47, 59, 71}};
    return sizes[fortress][tier];
}

static unsigned draw(uint64_t *seed, unsigned n)
{
    *seed = *seed * UINT64_C(6364136223846793005) + UINT64_C(1442695040888963407);
    return (unsigned)(*seed >> 32) % n;
}

static void box(struct ShLayout *l, int x1, int y1, int x2, int y2, char c)
{
    for (int y = y1; y <= y2; ++y)
        for (int x = x1; x <= x2; ++x)
            l->cell[y][x] = c;
}

static void frame(struct ShLayout *l, int x1, int y1, int x2, int y2, char c)
{
    box(l,x1,y1,x2,y1,c);
    box(l,x1,y2,x2,y2,c);
    box(l,x1,y1,x1,y2,c);
    box(l,x2,y1,x2,y2,c);
}

/* The mouth of the yard stays on the far bank. No wall pass can subsequently
 * enclose an open yard. The islands are off the line where a bridge can be laid. */
static void approach(struct ShLayout *l, uint64_t *seed, int bridges)
{
    const int c = l->n / 2, t = l->tier, f = l->fortress;
    const int depth = !l->procedural ? (f ? 7 : 5) + t : 2+(f ? t>=1 : t>=3);
    l->half = !l->procedural ? (f ? 4 : 2) + t : depth;
    if (!l->procedural) l->walled = draw(seed, 2);
    int width = draw(seed, 4) ? 1 + 2*t : 0;
    if (width && draw(seed, 4) == 0)
        width = 1 + draw(seed, 2);
    if (l->features&ShF_Peninsula) width=larger(t || f ? 3 : 2,width);
    l->moat = smaller(width, f ? c - depth - 7 - t/2 : l->n - depth - 15 - t/2);
    l->moat = larger(0, l->moat);
    l->bridge = bridges && l->moat >= 3 && draw(seed, 3) != 0;
    l->islands = l->moat >= 5 && draw(seed, 4) != 0;
    l->yard = 2 + l->moat;
    l->door = l->yard + depth;
    const int a = c - l->half, b = c + l->half;
    if (l->procedural)
    {
        /* A three-slab throat opens into two recessed guard bays. The
           shoulders give cover. The uncovered variant has no outside wall. */
        box(l,a-1,l->yard-1,b+1,l->door-1,l->walled ? 'W' : ':');
        box(l,a,l->yard,b,l->door-1,'Y');
        box(l,c-1,l->yard-1,c+1,l->yard-1,'Y');
        box(l,a-1,l->door,b+1,l->door,'W');
        l->cell[l->door][c]='D';
        box(l,c-1,0,c+1,0,':');
        return;
    }
    if (l->moat)
    {
        box(l,0,1,l->n-1,l->moat,'~');
        /* A continuous moat prevents a dry shortcut around the open flanks. */
        for (int k = 0; k < (l->bridge ? 2 : 1); k++)
            frame(l,k,1,l->n-1-k,l->n-1-k,'~');
        if (l->islands)
            l->cell[(l->moat+1)/2][c-3] = l->cell[(l->moat+1)/2][c+3] = 'I';
    }
    box(l,c-1,0,c+1,0,':');
    if (!l->bridge)
        box(l,c,1,c,l->moat,':');
    if (l->walled)
        frame(l,a-1,l->yard-1,b+1,l->door,'W');
    else
        box(l,a-2,l->yard-1,b+2,l->door-1,':');
    box(l,a,l->yard,b,l->door-1,'Y');
    box(l,c-1,l->yard-1,c+1,l->yard-1,'Y');
    box(l,a-1,l->door,b+1,l->door,'W');
    l->cell[l->door][c] = 'D';
}

/* Grow overlapping coves from the actual outline, after the wall pass.
 * Sample a coarse grid so neighbouring slabs share a bank. Never use
 * newly placed water as a source or flood the space inside a gallery. */
static void banks(struct ShLayout *l, uint64_t seed)
{
    const int n=l->n, c=n/2;
    if (!l->moat) return;
    unsigned char exterior[SH_SIDE][SH_SIDE]={{0}};
    int queue[SH_SIDE*SH_SIDE], tail=0;
    for (int y=0; y<n; ++y)
        for (int x=0; x<n; ++x)
            if (!l->cell[y][x] && (!x || !y || x==n-1 || y==n-1))
            {
                exterior[y][x]=1;
                queue[tail++]=y*n+x;
            }
    static const int dx[]={1,0,-1,0}, dy[]={0,1,0,-1};
    for (int i=0; i<tail; ++i)
        for (int d=0; d<4; ++d)
        {
            const int x=queue[i]%n+dx[d], y=queue[i]/n+dy[d];
            if (x<0 || y<0 || x>=n || y>=n || exterior[y][x] || l->cell[y][x]) continue;
            exterior[y][x]=1;
            queue[tail++]=y*n+x;
        }
    for (int y=l->yard-1; y<n; ++y)
        for (int x=0; x<n; ++x)
        {
            const char ch=l->cell[y][x];
            if (ch!='W' && ch!=':' && ch!='Y') continue;
            const int radius=1+l->bridge+(int)(op_mix(seed ^ ((uint64_t)(x/4)<<32) ^ (y/4)) % (2+l->tier/2));
            for (int j=larger(0,y-radius); j<=smaller(n-1,y+radius); ++j)
                for (int i=larger(0,x-radius); i<=smaller(n-1,x+radius); ++i)
                    if (exterior[j][i] && (j-y)*(j-y)+(i-x)*(i-x)<=radius*radius+1)
                        l->cell[j][i]='~';
        }
    /* Bell-shaped inlet at the landing. The crossing and the two sentry
       islands stay clear of the variable banks, even at minimum width. */
    for (int y=1; y<=l->moat; ++y)
    {
        const int reach=2+smaller(y,l->moat+1-y);
        const int bias=(int)draw(&seed,3)-1;
        box(l,c-reach+smaller(0,bias),y,c+reach+larger(0,bias),y,'~');
        if (!l->bridge) l->cell[y][c]=':';
    }
    if (l->islands)
        l->cell[(l->moat+1)/2][c-3]=l->cell[(l->moat+1)/2][c+3]='I';
}

/* Rooms are linked to galleries by short necks. Cut corners according to
 * the local theme, leaving an intact centre line through every doorway. */
static void chamber(struct ShLayout *l, int x, int y, int w, int h, int role, int shape)
{
    struct ShChamber *r = &l->room[l->rooms++];
    *r = (struct ShChamber){x,y,w,h,role};
    for (int j = -h; j <= h; j++)
        for (int i = -w; i <= w; i++)
        {
            if (shape == 1 && abs(i)+abs(j) > larger(w,h)+smaller(w,h)/2) continue;
            if (shape == 2 && abs(i)*h + abs(j)*w > w*h) continue;
            if (shape == 3 && abs(i) > w/2 && abs(j) > h/2) continue;
            if (shape == 4 && i*i*h*h + j*j*w*w > w*w*h*h + w*h) continue;
            l->cell[y+j][x+i] = 'R';
        }
}

/* Historical layouts for worlds generated before 13. */
static void wings(struct ShLayout *l, uint64_t *seed, int left, int right, int top, int bottom, int margin)
{
    const int c = l->n/2;
    for (int d = -1; d <= 1; d += 2)
    {
        const int spine = d < 0 ? left : right;
        const int roomEdge = c - margin - 1 - abs(spine-c);
        const int rows = smaller(2+l->tier, (bottom-top+2)/4);
        for (int k = 0; k < rows; k++)
        {
            const int from = top + k*(bottom-top+2)/rows;
            const int until = top + (k+1)*(bottom-top+2)/rows - 2;
            const int y = (from+until)/2;
            const int h = smaller((until-from)/2, 2+l->tier/2);
            const int w = smaller((roomEdge-3)/2, 2+(int)draw(seed, 2)+l->tier/2);
            if (w < 1 || h < 1) continue;
            const int slack = roomEdge - 3 - 2*w;
            const int neck = 1 + (int)draw(seed, slack+1);
            const int x = spine + d*(neck+2+w);
            for (int j = 1; j <= neck; ++j)
                l->cell[y][spine+d*j] = '+';
            l->cell[y][spine+d*(neck+1)] = 'D';
            const int shape = (l->theme == 1 && k == 0) ? 4 : (int)draw(seed,5);
            chamber(l,x,y,w,h,k*2+(d>0),shape);
        }
    }
}

static void fortress(struct ShLayout *l, uint64_t *seed, int margin)
{
    const int c = l->n/2, r = 2+l->tier/2;
    l->hx = l->hy = c;
    const int sally = l->theme == 1 && !l->bridge;
    const int top = l->door+1, end = l->n-larger(margin,sally)-2;
    const int a = r+3 + (int)draw(seed,2);
    const int left = c-a, right = c+a;
    const int north = c-r-2, south = c+r+2;
    /* Inner keep. The two galleries always meet on both sides of it. */
    box(l,c,top,c,north,'+');
    box(l,left,north,right,south,'.');
    frame(l,c-r-1,c-r-1,c+r+1,c+r+1,'W');
    l->cell[c+(l->theme==0 ? -r-1 : r+1)][c] = 'D';
    if (l->theme==1) l->cell[c][c-r-1] = 'D';
    if (l->tier >= 3 && l->moat && draw(seed,2))
    {
        l->inner = 1;
        frame(l,left,south+1,right,end,'+');
        box(l,left+1,south+1,right-1,south+2,'~');
        l->cell[south+1][c] = l->cell[south+2][c] = '+';
    }
    box(l,left,top,left,end,'+');
    box(l,right,top,right,end,'+');
    if (l->theme != 0) box(l,left,top,right,top,'+');
    box(l,left,end,right,end,'+');
    if (l->theme == 2 || l->theme == 3)
        box(l,c,south+1,c,end,'+');
    if (sally)
    {
        l->cell[end+1][c] = 'D';
        l->cell[end+2][c] = ':';
    }
    wings(l,seed,left,right,top+1,end-1,margin);
    /* An inner ward beyond the keep, separated from the surrounding gallery. */
    const int h = smaller(4,(end-south-6)/2);
    if (h >= 1)
    {
        chamber(l,c,south+4+h,a-2,h,12,l->theme);
        l->cell[south+3][c] = 'D';
        if (!l->inner) box(l,c,south+1,c,south+2,'+');
        if (l->theme >= 2) l->cell[south+5+2*h][c] = 'D';
    }
}

static void outpost(struct ShLayout *l, uint64_t *seed, int margin)
{
    const int c = l->n/2, r = 2 + l->tier/2;
    const int top = l->door+1;
    const int y = l->n-margin-r-2;
    const int shift = l->tier && l->theme ? (int)draw(seed,5)-2 : 0;
    const int x = c+shift, end = y-r-2;
    l->hx = x;
    l->hy = y;
    const int bend = (top+end)/2;
    box(l,c,top,c,bend,'+');
    box(l,smaller(c,x),bend,larger(c,x),bend,'+');
    box(l,x,bend,x,end,'+');
    /* A dogleg or a parallel passage through the trap galleries. */
    const int left = smaller(x,c), right = larger(x,c);
    if (left != right)
        frame(l,left,top,right,end,'+');
    wings(l,seed,left,right,top+1,end,margin);
    box(l,x-r,y-r,x+r,y+r,'.');
    box(l,x-1,y-1,x+1,y+1,'H');
    l->cell[y-r-1][x] = 'D';
}

/* Build walls only around the interior. A yard or an island never attracts
 * walls. The side opposite every door must be walkable, with two solid jambs. */
static int floor_cell(char ch) { return ch != 0 && strchr("HY+.R:D",ch) != NULL; }

#include "world_districts.inc"

int sh_layout_valid(const struct ShLayout *l)
{
    const int n = l->n;
    if (l->rooms < 2 || l->rooms > SH_ROOMS || l->cell[l->door][n/2] != 'D') return 0;
    /* The closed keep must have exactly one threshold. All nine core
       cells stay behind it. A secret passage cannot breach this ring. */
    if (l->procedural)
    {
        const int r=3+l->tier/2;
        for (int j=-r;j<=r;j++)
            for (int i=-r;i<=r;i++)
                if (abs(i)==r || abs(j)==r)
                {
                    const char want=(i==0 && j==-r) ? 'D' : 'W';
                    if (l->cell[l->hy+j][l->hx+i]!=want) return 0;
                }
        for (int i=0;i<l->rooms;i++)
            if (l->cell[l->room[i].y][l->room[i].x]!='R') return 0;
    }
    unsigned char seen[SH_SIDE][SH_SIDE] = {{0}};
    int queue[SH_SIDE*SH_SIDE], count = 1;
    queue[0] = n/2;
    seen[0][n/2] = 1;
    for (int i = 0; i < count; ++i)
    {
        const int x = queue[i]%n, y = queue[i]/n;
        static const int dx[] = {0,1,0,-1}, dy[] = {-1,0,1,0};
        for (int k = 0; k < 4; k++)
        {
            const int u = x+dx[k], v = y+dy[k];
            if (u<0 || u>=n || v<0 || v>=n || seen[v][u]) continue;
            const char ch = l->cell[v][u];
            if (!floor_cell(ch) && !(l->bridge && u==n/2 && v<=l->moat && ch=='~')) continue;
            seen[v][u] = 1;
            queue[count++] = v*n+u;
        }
    }
    for (int y=0; y<n; y++)
        for (int x=0; x<n; x++)
        {
            char ch = l->cell[y][x];
            if (floor_cell(ch) && !seen[y][x]) return 0;
            if (ch != 'D') continue;
            if (x==0 || y==0 || x==n-1 || y==n-1) return 0;
            char a=l->cell[y][x-1], b=l->cell[y][x+1], u=l->cell[y-1][x], v=l->cell[y+1][x];
            if (!(a=='W' && b=='W' && floor_cell(u) && floor_cell(v)) &&
                !(u=='W' && v=='W' && floor_cell(a) && floor_cell(b))) return 0;
        }
    return seen[l->hy][l->hx];
}

static int sh_make(struct ShLayout *l, int f, int t, uint64_t seed, int bridges, int version, const struct ShLand *land)
{
    memset(l,0,sizeof(*l));
    l->fortress=f;
    l->tier=t;
    l->n=sh_layout_size(f,t);
    l->procedural=version>=WG_BLEND_VERSION;
    if (l->procedural) sh_character(l,seed,land);
    l->theme=draw(&seed,4);
    approach(l,&seed,bridges);
    const int margin=l->bridge ? 2 : !!l->moat;
    if (l->procedural)
    {
        seed=op_mix(seed^l->design);
        sh_districts(l,&seed,land,margin);
    }
    else if (f) fortress(l,&seed,margin);
    else outpost(l,&seed,margin);
    for (int y=l->door; y<l->n; y++)
        for (int x=0; x<l->n; x++)
        {
            if (l->cell[y][x]) continue;
            for (int j=larger(0,y-1); j<=smaller(l->n-1,y+1); j++)
                for (int i=larger(0,x-1); i<=smaller(l->n-1,x+1); i++)
                    if (l->cell[j][i] && strchr("H+.RD",l->cell[j][i])) l->cell[y][x]='W';
        }
    if (l->procedural)
    {
        sh_details(l,&seed,land);
        banks(l,seed);
    }
    return sh_layout_valid(l);
}

int sh_layout_make(struct ShLayout *l, int f, int t, uint64_t seed, int bridges)
{
    return sh_make(l,f,t,seed,bridges,WG_GENERATOR_LATEST,NULL);
}

void sh_rotate(int n, int dir, int x, int y, int *rx, int *ry)
{
    switch (dir & 3)
    {
    case 1: *rx = n - 1 - y; *ry = x; break;
    case 2: *rx = n - 1 - x; *ry = n - 1 - y; break;
    case 3: *rx = y; *ry = n - 1 - x; break;
    default: *rx = x; *ry = y; break;
    }
}


uint64_t sh_site_seed(uint64_t seed, int family, int64_t rx, int64_t ry)
{
    return op_mix(seed ^ op_mix((uint64_t)rx) ^ op_mix((uint64_t)ry + 0x51275ULL) ^ ((uint64_t)family << 61));
}

int sh_site_layout(struct ShLayout *layout, int fort, int tier, uint64_t seed, int bridges, int version,
    int *dir, int *mirror, struct OpRng *rng)
{
    sh_orientation(tier,seed,dir,mirror,rng);
    return sh_land_layout(layout,fort,tier,seed,bridges,version,NULL);
}

void sh_orientation(int tier,uint64_t seed,int *dir,int *mirror,struct OpRng *rng)
{
    rng->s=op_mix(seed ^ ((uint64_t)tier<<40));
    *dir=op_rand(rng,4);
    *mirror=op_rand(rng,2);
}

int sh_land_layout(struct ShLayout *layout,int fort,int tier,uint64_t seed,int bridges,int version,
    const struct ShLand *land)
{
    if (tier<0 || tier>=ShT_COUNT) return 0;
    return sh_make(layout,fort,tier,op_mix(seed ^ ((uint64_t)tier<<40)),bridges,version,land);
}

const char *sh_yard_prop(const struct ShLayout *l, int x, int y)
{
    if (!l->procedural) return NULL;
    const int side=abs(x-l->n/2);
    if (y==l->door-1 && side==l->half) return "BARREL";
    if (y==l->yard-1 && side==1 && l->walled) return "LANTERN_PST";
    return NULL;
}

int sh_room_role(const struct ShLayout *layout, int index)
{
    /* Barracks, twin guard towers, Hall of Champions or treasury. Outposts
       emphasise training, prison, mining or displays of golden armour. */
    static const uint8_t roles[2][4][5] = {
        {{0,2,3,8,4},{5,6,3,2,5},{4,3,4,8,2},{7,1,3,7,8}},
        {{2,0,3,4,8},{3,3,2,0,4},{7,1,7,8,3},{4,3,5,4,1}}
    };
    if (layout->procedural) return layout->room[index].role;
    return roles[layout->fortress][layout->theme][layout->room[index].role%5];
}

int sh_region_rate(uint64_t seed, int64_t rx, int64_t ry, struct OpRng *rng, int pct)
{
    rng->s = seed ^ op_mix((uint64_t)rx * 0x51ED27F1ULL) ^ op_mix((uint64_t)ry * 0x2545F491ULL + 0x4F555450ULL);
    return op_rand(rng, 100) * 100 < OP_CHANCE * pct;
}

int sh_region_rng(uint64_t seed, int64_t rx, int64_t ry, struct OpRng *rng)
{
    return sh_region_rate(seed,rx,ry,rng,100);
}

int sh_outpost_origin(struct OpRng *rng, int64_t rx, int64_t ry, int64_t *mx0, int64_t *my0, uint64_t *seed)
{
    rng->s ^= 0x53495A4553ULL; /* "SIZES": a stream of its own */
    const int span = OP_REGION - SH_OLD_MAX - 2 * (OP_PATH + 2);
    *mx0 = rx * OP_REGION + OP_PATH + 2 + op_rand(rng, span);
    *my0 = ry * OP_REGION + OP_PATH + 2 + op_rand(rng, span);
    const int64_t cx = *mx0 + SH_OLD_MAX / 2 - 8, cy = *my0 + SH_OLD_MAX / 2 - 8;
    if (llabs(cx)<OP_START_DIST && llabs(cy)<OP_START_DIST && cx * cx + cy * cy < (int64_t)OP_START_DIST * OP_START_DIST)
        return 0;
    *seed = op_mix(rng->s);
    return 1;
}

/* Search every legal centre at the chosen size in concentric square rings.
 * The region edge and a displaced anchor cannot quietly downgrade the plan.
 * A fortress keeps its reservation inside the walls of its planning box.
 * Outposts stay within their own region, including the two entrance slabs. */
static int sh_full_site(struct ShSite *site, const struct WgStructRef *fort, int tier,
    int64_t ax, int64_t ay, int64_t x1, int64_t y1, int64_t x2, int64_t y2, ShClear clear, void *ctx)
{
    const int radius = sh_layout_size(fort!=NULL,tier)/2 + 2;
    if (ax<x1) ax=x1;
    if (ay<y1) ay=y1;
    if (ax>x2) ax=x2;
    if (ay>y2) ay=y2;
    const int end = larger((int)(x2-x1),(int)(y2-y1));
    for (int d=0; d<=end; ++d)
        for (int j=-d; j<=d; ++j)
        {
            const int64_t y=ay+j;
            if (y<y1 || y>y2) continue;
            for (int i=-d; i<=d; i+=(abs(j)==d ? 1 : 2*d))
            {
                const int64_t x=ax+i;
                if (x<x1 || x>x2) continue;
                if (!fort && llabs(x-8)<OP_START_DIST && llabs(y-8)<OP_START_DIST &&
                    (x-8)*(x-8)+(y-8)*(y-8)<OP_START_DIST*OP_START_DIST) continue;
                if (!clear(ctx,fort,x,y,radius)) continue;
                *site=(struct ShSite){x,y,tier};
                return 1;
            }
        }
    return 0;
}
int sh_select_outpost(struct ShSite *site, int64_t rx, int64_t ry, int64_t mx, int64_t my, uint64_t seed,
    int preferred, int version, ShClear clear, void *ctx)
{
    static const int sh_dx[4] = {0,1,0,-1}, sh_dy[4] = {-1,0,1,0};
    const int64_t ax = mx+SH_OLD_MAX/2, ay = my+SH_OLD_MAX/2;
    if (version>=WG_BLEND_VERSION)
    {
        const int pad=sh_layout_size(0,preferred)/2+2;
        return sh_full_site(site,NULL,preferred,ax,ay,rx*OP_REGION+pad,ry*OP_REGION+pad,
            (rx+1)*OP_REGION-pad-1,(ry+1)*OP_REGION-pad-1,clear,ctx);
    }
    /* Keep the original placement sequence for v11 and v12. */
    for (int t=preferred; t>=0; --t)
    {
        const int half=sh_layout_size(0,t)/2, pad=half+OP_MARGIN;
        for (int i=0; i<5; ++i)
        {
            int64_t x=ax, y=ay;
            if (i)
            {
                const int dir=(i+(int)(seed&3))&3;
                x+=12*sh_dx[dir];
                y+=12*sh_dy[dir];
            }
            if (x<rx*OP_REGION+pad || x>=(rx+1)*OP_REGION-pad ||
                y<ry*OP_REGION+pad || y>=(ry+1)*OP_REGION-pad) continue;
            if ((x-8)*(x-8)+(y-8)*(y-8) < OP_START_DIST*OP_START_DIST) continue;
            const int a=half+2;
            if (!clear(ctx,NULL,x,y,a)) continue;
            *site = (struct ShSite){x,y,t};
            return 1;
        }
    }
    return 0;
}

int sh_select_fortress(struct ShSite *site, const struct WgStructRef *ref, int preferred, int version, ShClear clear, void *ctx)
{
    if (version>=WG_BLEND_VERSION)
    {
        const int shift=smaller(SH_SHIFT,sh_layout_size(1,preferred)/2-SH_SHIFT);
        return sh_full_site(site,ref,preferred,ref->origin_x,ref->origin_y,
            ref->origin_x-shift,ref->origin_y-shift,ref->origin_x+shift,ref->origin_y+shift,clear,ctx);
    }
    /* In dense regions a reward cave can be just inside the proposed
       perimeter. Try the space on the opposite side first. The entire
       original fortress must remain inside the new plan. */
    static const int dx[]={0,0,1,0,-1,1,1,-1,-1};
    static const int dy[]={0,-1,0,1,0,-1,1,1,-1};
    for (int t=preferred; t>=0; --t)
    for (int trial=0; trial<9; ++trial)
    {
        const int r=sh_layout_size(1,t)/2, a=r+2;
        const int shift=smaller(SH_SHIFT,r-SH_SHIFT);
        const int64_t x=ref->origin_x+dx[trial]*shift, y=ref->origin_y+dy[trial]*shift;
        if (x-r>ref->bbox_x1 || x+r<ref->bbox_x2 || y-r>ref->bbox_y1 || y+r<ref->bbox_y2) continue;
        if (!clear(ctx,ref,x,y,a)) continue;
        *site = (struct ShSite){x,y,t};
        return 1;
    }
    return 0;
}

/* Reserve objective slabs before rolling loot. A missing optional mod must
 * never change the room sequence or the permanent objective indices. */
static void sh_add_goal(struct ShObjectives *p, int kind, int x, int y)
{
    if (kind==ShO_Bell) p->bell=1;
    if (p->goals<SH_GOALS)
        p->goal[p->goals++]=(struct ShGoal){kind,x,y};
}

static void sh_in_wing(struct ShObjectives *p, const struct ShLayout *l, const uint8_t reserved[SH_SIDE][SH_SIDE], int kind, int start)
{
    /* Prefer clear silhouettes. Only share a neighbouring slab in a
       crowded wing if no room in this site has a more distant vacancy. */
    for (int separation=2; separation>=1; --separation)
    for (int j=0; j<l->rooms; ++j)
    {
        const struct ShChamber *r=&l->room[(start+j)%l->rooms];
        for (int d=0; d<=r->w+r->h; ++d)
            for (int y=r->y-r->h; y<=r->y+r->h; ++y)
                for (int x=r->x-r->w; x<=r->x+r->w; ++x)
                {
                    if (abs(x-r->x)+abs(y-r->y)!=d || l->cell[y][x]!='R' || reserved[y][x]) continue;
                    int near=0;
                    for (int i=0; i<p->goals; ++i)
                        if (abs(p->goal[i].x-x)+abs(p->goal[i].y-y)<separation) near=1;
                    if (near) continue;
                    sh_add_goal(p,kind,x,y);
                    return;
                }
    }
}

void sh_plan_objectives(struct ShObjectives *p, const struct ShLayout *l, uint64_t seed,
    int fixture, const uint8_t reserved[SH_SIDE][SH_SIDE])
{
    struct OpRng r={op_mix(seed^0x564F5753ULL)};
    memset(p,0,sizeof(*p));
    p->ritual=fixture ? l->fortress : op_rand(&r,100)<(l->fortress ? 55 : 30);
    p->commander=fixture ? ShL_Mage : 1+op_rand(&r,5);
    if (!fixture && l->procedural)
    {
        if (l->features&ShF_Ambush) p->commander=ShL_Archer;
        else if (l->character==ShDevout) p->commander=ShL_Priest;
        else if (l->character==ShMilitary) p->commander=ShL_Knight;
    }
    if (p->ritual) sh_add_goal(p,ShO_Altar,l->hx,l->hy);
    int room=op_rand(&r,l->rooms);
    for (int i=0;i<1+(l->tier>=2);i++)
    {
        sh_in_wing(p,l,reserved,ShO_Sword,!l->procedural ? room : l->sword[i]);
        ++room;
    }
    if (!p->ritual) sh_in_wing(p,l,reserved,ShO_Altar,room++);
    int sign=op_rand(&r,2) ? 1 : -1;
    const int y=l->door-2;
    if ((fixture || op_rand(&r,4)) && l->cell[y][l->n/2+2*sign]=='Y')
        sh_add_goal(p,ShO_Bell,l->n/2+2*sign,y);
    /* One release event per stronghold. The prison replaces the yard cage. */
    if (!fixture && l->procedural && (l->features&ShF_Prison) && l->prison>=0)
        sh_in_wing(p,l,reserved,ShO_Cage,l->prison);
    else if ((fixture || op_rand(&r,2)) && l->cell[y][l->n/2-2*sign]=='Y')
        sh_add_goal(p,ShO_Cage,l->n/2-2*sign,y);
    if (l->rooms>0 && (fixture || op_rand(&r,4))) sh_in_wing(p,l,reserved,ShO_Standard,room++);
    int racks=fixture ? 2 : op_rand(&r,2+l->tier/2);
    for (int i=0; i<racks; ++i) sh_in_wing(p,l,reserved,ShO_Rack,room++);
    if (fixture || op_rand(&r,2)) sh_in_wing(p,l,reserved,ShO_Fountain,room++);
    p->cube=fixture || !op_rand(&r,4);
    p->first_room=room;
}

static int sh_shore(int slab)
{
    return slab!=WgS_Rock && slab!=WgS_Water && slab!=WgS_Lava;
}

/* Match the moat to the shoreline. In rock or liquid, put a landing outside
 * the gate and turn along the bank to the nearest diggable or open slab.
 * Nothing crosses an intentional bridge gap inside the plan. */
void sh_approach(struct ShApproach *edge, struct WgWorld *w,
    int (*ground)(struct WgWorld *,int64_t,int64_t), int64_t cx, int64_t cy, int n, int dir, int biome)
{
    const int c=n/2;
    int water=0, lava=0, turn=0, nearest=n;
    edge->count=0;
    for (int i=-c; i<=c; ++i)
    {
        int u,v;
        sh_rotate(n,dir,c+i,-1,&u,&v);
        const int a=ground(w,cx+u-c,cy+v-c);
        water+=a==WgS_Water;
        lava+=a==WgS_Lava;
        sh_rotate(n,dir,c+i,-2,&u,&v);
        const int b=ground(w,cx+u-c,cy+v-c);
        if (abs(i)<nearest && (sh_shore(a) || sh_shore(b)))
        {
            nearest=abs(i);
            turn=i;
        }
    }
    int volcanic=biome==WgB_Volcanic || biome==WgB_LavaOcean || biome==WgB_LavaRivers;
    edge->liquid=(lava==water ? volcanic : lava>water) ? WgS_Lava : WgS_Water;
    for (int i=smaller(-1,turn); i<=larger(1,turn); ++i)
    {
        int u,v;
        sh_rotate(n,dir,c+i,-1,&u,&v);
        if (sh_shore(ground(w,cx+u-c,cy+v-c))) continue;
        edge->x[edge->count]=(int8_t)(u-c);
        edge->y[edge->count++]=(int8_t)(v-c);
    }
    if (nearest==n)
    {
        /* In deep water the landing is a bridge destination. In a ridge
         * expose the second row as well so it can be approached from outside. */
        int u,v;
        sh_rotate(n,dir,c,-2,&u,&v);
        edge->x[edge->count]=(int8_t)(u-c);
        edge->y[edge->count++]=(int8_t)(v-c);
    }
}

/* Keep displaced content in its source chunk so it is created exactly once,
 * irrespective of which neighbouring page was streamed first. A cave may open
 * onto a gallery. Minerals can only continue through unoccupied earth. */
int sh_relocate(uint8_t *space, int from, int mineral)
{
    int best=-1, score=1000;
    for (int i=0; i<WG_CHUNK_CELLS; ++i)
    {
        if (!space[i] || (mineral && space[i]!=ShSpace_Soil)) continue;
        int d=abs(i%WG_CHUNK-from%WG_CHUNK)+abs(i/WG_CHUNK-from/WG_CHUNK);
        if (space[i]==ShSpace_Soil) d+=4;
        if (space[i]==ShSpace_Gallery) d+=12;
        if (d<score) { score=d; best=i; }
    }
    if (best>=0) space[best]=ShSpace_Blocked;
    return best;
}
