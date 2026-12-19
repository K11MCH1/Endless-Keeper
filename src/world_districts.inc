/* Generator 13. The Hero sites in one neighbourhood share a deterministic
 * order, even if two different chunks request them first. Compare the briefs
 * of lower colours only. Four colours bound the recursion to three hops.
 * Empty regions have a brief too so site placement never depends on the
 * surrounding exploration, protected structures or the order of a map scan. */
static int sh_colour(int64_t x,int64_t y)
{
    return (int)(((uint64_t)x&1) | (((uint64_t)y&1)<<1));
}

static uint64_t sh_brief(uint64_t world,int64_t x,int64_t y)
{
    const int priority=sh_colour(x,y);
    uint64_t neighbours[8];
    int count=0;
    for (int j=-1;j<=1;j++)
        for (int i=-1;i<=1;i++)
            if (sh_colour(x+i,y+j)<priority)
                neighbours[count++]=sh_brief(world,x+i,y+j);
    uint64_t key=sh_site_seed(world,0,x,y),best=key;
    int score=-1;
    for (int trial=0;trial<8;trial++)
    {
        key=op_mix(key);
        int worst=10;
        for (int i=0;i<count;i++)
        {
            const uint64_t other=neighbours[i],diff=key^other;
            /* Dominant character, axis of the keep, loops, courtyard,
               wing type and distribution of the two sword objectives. */
            const int distance=3*(key%ShCharacters!=other%ShCharacters)+
                2*!!(diff&3)+!!(diff&12)+!!(diff&16)+2*!!(diff&224)+!!(diff&256);
            worst=smaller(worst,distance);
        }
        if (worst>score) { best=key; score=worst; }
        if (score>=9) break;
    }
    return best;
}

struct ShPlot {
    int left,top,right,bottom;
    int x,y,degree,depth;
};

static int sh_soil(const struct ShLand *land,int n,int x,int y)
{
    return land && land->ground ? land->ground[y*n+x] : WgS_Earth;
}

static int sh_cost(const struct ShLand *land,int n,int x,int y)
{
    switch (sh_soil(land,n,x,y))
    {
    case WgS_Gold: case WgS_DenseGold: case WgS_Gems: return 16;
    case WgS_Rock: return 9;
    case WgS_Lava: case WgS_Water: return 6;
    case WgS_Path: return 0;
    default: return 2;
    }
}

static int sh_has(const struct ShLayout *l,int character)
{
    return l->character==character || l->influence==character;
}

/* A plot has its own circulation space around the room. Splits preserve
 * adjacency, so even a site composed entirely of lava has a spanning tree. */
static int sh_subdivide(struct ShPlot *plot,int count,int wanted,uint64_t *s)
{
    while (count<wanted)
    {
        int at=-1,best=0;
        for (int i=0;i<count;i++)
        {
            const int w=plot[i].right-plot[i].left+1,h=plot[i].bottom-plot[i].top+1;
            if (larger(w,h)<10) continue;
            const int score=w*h*(3+draw(s,5));
            if (score>best) { at=i; best=score; }
        }
        if (at<0) break;
        struct ShPlot *a=plot+at,*b=plot+count++;
        *b=*a;
        const int w=a->right-a->left+1,h=a->bottom-a->top+1;
        if (w>=10 && (h<10 || w+(int)draw(s,7)>h+3))
        {
            a->right=a->left+4+draw(s,w-9);
            b->left=a->right+1;
        }
        else
        {
            a->bottom=a->top+4+draw(s,h-9);
            b->top=a->bottom+1;
        }
    }
    return count;
}

static void sh_run(struct ShLayout *l,int x,int y,int u,int v)
{
    box(l,smaller(x,u),smaller(y,v),larger(x,u),larger(y,v),'+');
}

static int sh_adjacent(const struct ShPlot *a,const struct ShPlot *b)
{
    return ((a->right+1==b->left || b->right+1==a->left) &&
        larger(a->top,b->top)<=smaller(a->bottom,b->bottom)) ||
        ((a->bottom+1==b->top || b->bottom+1==a->top) &&
        larger(a->left,b->left)<=smaller(a->right,b->right));
}

/* Route each link through an actual shared boundary. There is always at
 * least one legal crossing. Prefer dry ground in an uneven stretch. */
static void sh_connect(struct ShLayout *l,const struct ShPlot *a,const struct ShPlot *b,
    const struct ShLand *land,uint64_t *s)
{
    const int along=a->right+1==b->left || b->right+1==a->left;
    const int lo=along ? larger(a->top,b->top) : larger(a->left,b->left);
    const int hi=along ? smaller(a->bottom,b->bottom) : smaller(a->right,b->right);
    const int cut=along ? smaller(a->right,b->right) : smaller(a->bottom,b->bottom);
    int cross=lo,best=1000;
    for (int z=lo;z<=hi;z++)
    {
        const int score=sh_cost(land,l->n,along?cut:z,along?z:cut)+
            sh_cost(land,l->n,along?cut+1:z,along?z:cut+1)+draw(s,7)+
            abs(z-(along?a->y:a->x))+abs(z-(along?b->y:b->x));
        if (score<best) { cross=z; best=score; }
    }
    for (int i=0;i<2;i++)
    {
        const struct ShPlot *p=i?b:a;
        if (along)
        {
            int edge=p->right==cut ? cut : cut+1;
            sh_run(l,p->x,p->y,edge,p->y);
            sh_run(l,edge,p->y,edge,cross);
        }
        else
        {
            int edge=p->bottom==cut ? cut : cut+1;
            sh_run(l,p->x,p->y,p->x,edge);
            sh_run(l,p->x,edge,cross,edge);
        }
    }
}

/* Grow the assault routes from the gate, choosing between extending a
 * branch and forking near a defended junction. Keep optional loops separate
 * from the tree. They can never be needed to reach a sword. */
static void sh_network(struct ShLayout *l,struct ShPlot *a,int n,int root,
    const struct ShLand *land,uint64_t *s)
{
    int linked[SH_ROOMS]={0};
    int weight[SH_ROOMS][SH_ROOMS]={{0}};
    for (int i=0;i<n;i++)
        for (int j=0;j<i;j++)
            if (sh_adjacent(a+i,a+j))
                weight[i][j]=weight[j][i]=1+draw(s,55)+abs(a[i].x-a[j].x)+abs(a[i].y-a[j].y);
    linked[root]=1;
    const int extra=(int)((l->design>>2)&3);
    for (int step=1;step<n+extra;step++)
    {
        int from=-1,to=-1,best=10000;
        for (int i=0;i<n;i++) if (linked[i])
            for (int j=0;j<n;j++)
            {
                if (!weight[i][j] || linked[j]!=(step>=n)) continue;
                int score=weight[i][j];
                if (step<n) score+=sh_has(l,ShParanoid) ? -9*a[i].depth : 5*a[i].degree;
                if (score<best) { best=score; from=i; to=j; }
            }
        if (to<0) break;
        weight[from][to]=weight[to][from]=0;
        sh_connect(l,a+from,a+to,land,s);
        if (step<n) a[to].depth=a[from].depth+1;
        else ++l->loops;
        linked[to]=1;
        ++a[from].degree;
        ++a[to].degree;
    }
    for (int i=0;i<n;i++) l->branches+=a[i].degree>2;
}

static int sh_in_plot(const struct ShPlot *p,int x,int y)
{
    return x>=p->left && x<=p->right && y>=p->top && y<=p->bottom;
}

/* Keep the objective chamber out of every split. A single door on its
 * northern wall is the only connection, even when both flanks wrap round. */
static void sh_districts(struct ShLayout *l,uint64_t *s,const struct ShLand *land,int margin)
{
    const int n=l->n,c=n/2,r=2+l->tier/2;
    const int left=1+margin,right=n-2-margin,top=l->door+1;
    const int rear=l->fortress && !l->bridge && draw(s,4)==0;
    const int bottom=right-rear;
    const int limit=larger(c+1,top+6+r);
    const int high=bottom-r-2*rear;
    const int span=larger(0,smaller(high-limit,2+l->tier*2));
    l->hy=high-(int)draw(s,span+1);
    const int spread=c-left-r-1;
    const int side=(l->design&1)?1:-1;
    l->hx=c+side*((l->design&2) ? 1+(int)draw(s,spread) : (int)draw(s,spread/2+1));
    const int hx=l->hx,hy=l->hy,front=hy-r-2;
    struct ShPlot p[SH_ROOMS]={{.left=left,.top=top,.right=right,.bottom=front}};
    int count=1;
    if (hx-r-2-left>=4)
        p[count++]=(struct ShPlot){.left=left,.top=front+1,.right=hx-r-2,.bottom=bottom};
    if (right-hx-r-2>=4)
        p[count++]=(struct ShPlot){.left=hx+r+2,.top=front+1,.right=right,.bottom=bottom};
    const int target=4+2*l->tier+l->fortress+(int)draw(s,3+l->fortress);
    count=sh_subdivide(p,count,smaller(target,SH_ROOMS),s);

    int root=0,end=0;
    for (int i=0;i<count;i++)
    {
        struct ShPlot *a=p+i;
        int best=10000;
        for (int k=0;k<7;k++)
        {
            const int x=a->left+2+draw(s,a->right-a->left-3);
            const int y=a->top+2+draw(s,a->bottom-a->top-3);
            int cost=abs(2*x-a->left-a->right)+abs(2*y-a->top-a->bottom)+draw(s,6);
            for (int d=-1;d<=1;d++)
                cost+=sh_cost(land,n,x+d,y)+sh_cost(land,n,x,y+d);
            if (cost<best) { a->x=x; a->y=y; best=cost; }
        }
        if (sh_in_plot(a,c,top)) root=i;
        if (sh_in_plot(a,hx,front)) end=i;
    }
    sh_network(l,p,count,root,land,s);
    /* A straight first stretch is a firing lane. An off-axis room
       makes the intruder turn before the first defended doorway. */
    sh_run(l,c,top,c,p[root].y);
    sh_run(l,c,p[root].y,p[root].x,p[root].y);
    sh_run(l,hx,front,hx,p[end].y);
    sh_run(l,hx,p[end].y,p[end].x,p[end].y);
    if (rear)
    {
        const int flank=hx>=c ? left : right;
        for (int i=0;i<count;i++) if (sh_in_plot(p+i,flank,bottom))
        {
            sh_run(l,p[i].x,p[i].y,p[i].x,bottom);
            sh_run(l,p[i].x,bottom,c,bottom);
            sh_run(l,c,bottom,c,n-2);
            l->cell[n-1][c]=':';
        }
    }
    /* A blade belongs in a distant wing. Place a second across the site,
       or in a different deep branch for a more concentrated defence. */
    for (int k=0;k<2;k++)
    {
        int best=-1;
        for (int i=0;i<count;i++)
        {
            if (k && i==l->sword[0]) continue;
            int score=4*p[i].depth+3*(p[i].degree==1)+draw(s,4);
            if (k && (l->design&256))
                score+=abs(p[i].x-p[l->sword[0]].x)+abs(p[i].y-p[l->sword[0]].y);
            if (score>best) { best=score; l->sword[k]=i; }
        }
    }
    /* The mix changes room function as well as the graph, independently
       of threat. A jail can be a separate objective wing. */
    static const int roles[ShCharacters][5]={
        {2,0,3,2,3},{4,4,1,7,3},{7,1,7,2,0},{5,6,3,5,2},{8,4,0,2,3},{7,8,1,5,4}
    };
    l->prison=-1;
    const int twin=count>=6 && ((l->design>>5)&7)==1;
    const int gallery=((l->design>>5)&7)==3;
    const int tower=((l->design>>5)&7)==4;
    const int jail=sh_has(l,ShParanoid) || ((l->design>>5)&7)==2;
    for (int i=0;i<count;i++)
    {
        const struct ShPlot *a=p+i;
        const int mx=smaller(a->x-a->left,a->right-a->x)-1;
        const int my=smaller(a->y-a->top,a->bottom-a->y)-1;
        int w=smaller(mx,2+l->tier/2+(int)draw(s,2));
        int h=smaller(my,2+l->tier/2+(int)draw(s,2));
        const int character=draw(s,3) ? l->character : l->influence;
        int role=roles[character][draw(s,5)],shape=draw(s,5);
        if (a->degree==1 && i!=root && i!=end && (tower || draw(s,4)==0))
        {
            role=3;
            w=smaller(w,2);
            h=smaller(h,2);
            shape=1;
            l->features|=ShF_Tower;
        }
        if (jail && i!=root && l->prison<0) role=5;
        if (twin && (i==l->sword[0] || i==l->sword[1]))
        {
            role=2;
            shape=1;
            l->features|=ShF_Twins;
        }
        if (i==root && (l->theme==(l->fortress ? 2 : 3) || sh_has(l,ShDevout)))
        {
            role=7;
            shape=0;
        }
        if (gallery && (mx>=4 || my>=4))
        {
            if (mx>my) w=smaller(mx,7);
            else h=smaller(my,7);
            role=7;
            shape=0;
            l->features|=ShF_Avenue;
        }
        if (i==root && (w>=4 || h>=4))
        {
            shape=0;
            l->features|=ShF_Avenue;
        }
        if (i==root && a->y-h-top>=3) l->features|=ShF_Ambush;
        if (role==5 && l->prison<0)
        {
            l->prison=i;
            if (jail) l->features|=ShF_Prison;
        }
        /* Thin diamond rooms otherwise consist almost entirely of one
           row of slabs, unsuitable for furnishing a working room. */
        if (w==1 || h==1) shape=0;
        chamber(l,a->x,a->y,w,h,role,shape);
    }
    box(l,hx-r,hy-r,hx+r,hy+r,'.');
    box(l,hx-1,hy-1,hx+1,hy+1,'H');
    l->cell[hy-r-1][hx]='D';
    if (p[end].depth>=3) l->features|=ShF_Sanctuary;
    if (l->bridge) l->features|=ShF_Sunken;
}

/* Dress only *unused* ground. A collapsed passage is soft earth in a
 * partition wall. Leaving the plugs intact keeps the original route valid.
 * No cuts are made through the keep or its sealed entrance. */
static void sh_details(struct ShLayout *l,uint64_t *s,const struct ShLand *land)
{
    const int n=l->n,r=2+l->tier/2;
    const int forest=land && land->biome==WgB_DarkForest;
    const int rubble=forest || sh_has(l,ShAncient);
    const int mine=sh_has(l,ShExpedition) || sh_has(l,ShWealthy);
    int plugs=0,pools=0,ore=0,doors=0;
    /* Let rock and flooded ground remain visible between outlying
       guard towers and the main garrison. Keep their causeways intact. */
    for (int i=0;i<l->rooms;i++)
    {
        const struct ShChamber *a=&l->room[i];
        if (a->role!=3 || !(l->features&ShF_Tower)) continue;
        for (int y=larger(l->door+2,a->y-a->h-3);y<=smaller(n-2,a->y+a->h+3);y++)
            for (int x=larger(1,a->x-a->w-3);x<=smaller(n-2,a->x+a->w+3);x++)
                if (!l->cell[y][x] && (l->moat || (l->features&ShF_Peninsula)))
                    l->cell[y][x]='~';
    }
    for (int y=l->door+2;y<n-2;y++)
        for (int x=2;x<n-2;x++)
        {
            if (abs(x-l->hx)<=r+1 && abs(y-l->hy)<=r+1) continue;
            const int slab=sh_soil(land,n,x,y);
            if (l->cell[y][x]=='W')
            {
                const int east=l->cell[y][x+1]=='+',west=l->cell[y][x-1]=='+';
                const int north=l->cell[y-1][x]=='+',south=l->cell[y+1][x]=='+';
                if (!plugs && ((east && west) || (north && south)) && draw(s,3))
                {
                    l->cell[y][x]='E';
                    l->features|=ShF_Secret;
                    ++plugs;
                }
                else if (mine && ore<3 && (slab==WgS_Gold || slab==WgS_DenseGold || slab==WgS_Gems) &&
                    (east || west || north || south))
                {
                    /* Preserve the actual seam at the end of a gallery. */
                    l->cell[y][x]=0;
                    l->features|=ShF_Mine;
                    ++ore;
                }
                else if (rubble && (east || west || north || south) && draw(s,28)==0)
                {
                    l->cell[y][x]='E';
                    l->features|=ShF_Ruins;
                }
            }
            if (l->cell[y][x]!='+' || doors>=52) continue;
            const char a=l->cell[y][x-1],b=l->cell[y][x+1],u=l->cell[y-1][x],v=l->cell[y+1][x];
            const int horizontal=u=='W' && v=='W' && floor_cell(a) && floor_cell(b);
            const int vertical=a=='W' && b=='W' && floor_cell(u) && floor_cell(v);
            if (!horizontal && !vertical) continue;
            if (a=='D' || b=='D' || u=='D' || v=='D') continue;
            if (a=='R' || b=='R' || u=='R' || v=='R' || !draw(s,sh_has(l,ShParanoid)?4:15))
            {
                l->cell[y][x]='D';
                ++doors;
            }
        }
    /* Retain jambs beside each new opening. A later excavation may
       have removed the supporting wall of an optional door. */
    for (int y=l->door+2;y<n-2;y++)
        for (int x=2;x<n-2;x++)
        {
            if (l->cell[y][x]!='D' || (x==l->hx && y==l->hy-r-1)) continue;
            if (!(l->cell[y][x-1]=='W' && l->cell[y][x+1]=='W') &&
                !(l->cell[y-1][x]=='W' && l->cell[y+1][x]=='W')) l->cell[y][x]='+';
        }
    /* Scoop out basins beside the route, without removing a single
       navigable slab. In the forest leave open ground for the tree cover. */
    if (forest || (!l->moat && draw(s,3))) return;
    for (int y=l->door+3;y<n-3;y++)
        for (int x=3;x<n-3;x++)
        {
            if (abs(x-l->hx)<=r+3 && abs(y-l->hy)<=r+3) continue;
            if (l->cell[y][x] || draw(s,17)) continue;
            if (l->cell[y][x+2]!='+' && l->cell[y][x-2]!='+' &&
                l->cell[y+2][x]!='+' && l->cell[y-2][x]!='+') continue;
            int area=0;
            for (int j=-2;j<=2;j++) for (int i=-2;i<=2;i++)
            {
                int v=y+j,u=x+i;
                if (i*i+j*j>5 || (l->cell[v][u] && l->cell[v][u]!='W')) continue;
                if (l->cell[v][u+1]=='D' || l->cell[v][u-1]=='D' ||
                    l->cell[v+1][u]=='D' || l->cell[v-1][u]=='D') continue;
                l->cell[v][u]='~';
                ++area;
            }
            if (area) { l->inner=1; l->features|=ShF_Pool; }
            if (++pools>l->tier/2) return;
        }
}

static void sh_character(struct ShLayout *l,uint64_t seed,const struct ShLand *land)
{
    uint64_t design=op_mix(seed);
    if (land)
    {
        const int span=l->fortress ? 144 : OP_REGION;
        const int64_t rx=land->cx/span-(land->cx%span<0),ry=land->cy/span-(land->cy%span<0);
        design=sh_brief(land->world ^ (l->fortress ? UINT64_C(0x48414c4c) : 0),rx,ry);
    }
    l->design=design;
    l->character=design%ShCharacters;
    l->influence=(l->character+1+(int)(seed%(ShCharacters-1)))%ShCharacters;
    if (land && land->biome==WgB_DarkForest) l->influence=ShAncient;
    if (land && land->biome==WgB_Rocky) l->influence=ShExpedition;
    l->walled=!!(design&16);
    if (land && land->ground)
    {
        int liquid=0,ore=0;
        for (int i=0;i<l->n*l->n;i++)
        {
            const int g=land->ground[i];
            liquid+=g==WgS_Water || g==WgS_Lava;
            ore+=g==WgS_Gold || g==WgS_DenseGold || g==WgS_Gems;
        }
        if (liquid>l->n*l->n/5) l->features|=ShF_Peninsula;
        if (ore>l->n) l->influence=ShExpedition;
    }
}
