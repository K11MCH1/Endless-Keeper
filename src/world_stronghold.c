/** @file world_stronghold.c
 * Endless world. Plan the approaches and the routes to the objective before adding rooms.
 * No game state or terrain reads here. The same plan is rebuilt for each chunk of a site.
 */
#include "world_stronghold.h"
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
    const int depth = (f ? 7 : 5) + t;
    l->half = (f ? 4 : 2) + t;
    l->walled = draw(seed, 2);
    int width = draw(seed, 4) ? 1 + 2*t : 0;
    if (width && draw(seed, 4) == 0)
        width = 1 + draw(seed, 2);
    l->moat = smaller(width, f ? c - depth - 7 - t/2 : l->n - depth - 15 - t/2);
    l->moat = larger(0, l->moat);
    l->bridge = bridges && l->moat >= 3 && draw(seed, 3) != 0;
    l->islands = l->moat >= 5 && draw(seed, 4) != 0;
    l->yard = 2 + l->moat;
    l->door = l->yard + depth;
    const int a = c - l->half, b = c + l->half;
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

int sh_layout_valid(const struct ShLayout *l)
{
    const int n = l->n;
    if (l->rooms < 2 || l->rooms > SH_ROOMS || l->cell[l->door][n/2] != 'D') return 0;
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

int sh_layout_make(struct ShLayout *l, int f, int t, uint64_t seed, int bridges)
{
    memset(l,0,sizeof(*l));
    l->fortress=f;
    l->tier=t;
    l->n=sh_layout_size(f,t);
    l->theme=draw(&seed,4);
    approach(l,&seed,bridges);
    const int margin=l->bridge ? 2 : !!l->moat;
    if (f) fortress(l,&seed,margin);
    else outpost(l,&seed,margin);
    for (int y=l->door; y<l->n; y++)
        for (int x=0; x<l->n; x++)
        {
            if (l->cell[y][x]) continue;
            for (int j=larger(0,y-1); j<=smaller(l->n-1,y+1); j++)
                for (int i=larger(0,x-1); i<=smaller(l->n-1,x+1); i++)
                    if (l->cell[j][i] && strchr("H+.RD",l->cell[j][i])) l->cell[y][x]='W';
        }
    return sh_layout_valid(l);
}
