/* Generator 13. Room coordinates and tunnel endpoints are local to one
 * ward. Only the four keyholes in each divider may cross its boundary. */
enum CastleCharacter {
    CcOssuary, CcArchive, CcArsenal, CcTreasury, CcCistern, CcCloister, CcBastion, CcCourt
};
enum { CastleRanks=5, CastleNodes=3*CastleRanks };
struct CastleHall {
    struct CastlePoint at;
    int col,degree,depth;
};

static int castle_distance(int n) { return n<0 ? -n : n; }

/* Choose a crossing independently for each link. Mostly diagonal tunnels
 * in a spire, doglegs in the catacombs. Never leave the two endpoints'
 * bounding box, including at a concave bend in the ridge. */
static void castle_passage(struct CastlePlan *p,struct CastlePoint a,struct CastlePoint b,int type)
{
    const int bend=castle_roll(p,6);
    if (bend<(type==1 ? 4 : type==0 ? 2 : 1))
        castle_tunnel(p,a,b,1);
    else
    {
        const int across=castle_roll(p,2);
        const int t=1+castle_roll(p,3);
        const int x=a.x+(b.x-a.x)*t/4,y=a.y+(b.y-a.y)*t/4;
        const struct CastlePoint u={across?x:a.x,across?a.y:y};
        const struct CastlePoint v={across?x:b.x,across?b.y:y};
        castle_tunnel(p,a,u,1);
        castle_tunnel(p,u,v,1);
        castle_tunnel(p,v,b,1);
    }
}

/* Construct a tree through the scattered halls, starting at the approach.
 * Optional cross-links form local circuits. Terminal chambers and the
 * longest routes are preferred for the Eyes. */
static void castle_links(struct CastlePlan *p,struct CastleHall *hall,int n,int root,int type,int profile)
{
    int weight[CastleNodes][CastleNodes]={{0}}, reached[CastleNodes]={0};
    for (int i=0;i<n;i++) for (int j=0;j<i;j++)
    {
        const int gap=hall[i].col-hall[j].col;
        if (gap>1 || (!gap && i!=j+1)) continue;
        const int dx=castle_distance(hall[i].at.x-hall[j].at.x);
        const int dy=castle_distance(hall[i].at.y-hall[j].at.y);
        weight[i][j]=weight[j][i]=1+dx+dy+castle_roll(p,23);
    }
    reached[root]=1;
    const int loops=castle_roll(p,profile==CcCloister ? 5 : 3);
    for (int k=1;k<n+loops;k++)
    {
        int best=10000,a=-1,b=-1;
        for (int i=0;i<n;i++) if (reached[i])
            for (int j=0;j<n;j++)
            {
                if (!weight[i][j] || reached[j]!=(k>=n)) continue;
                int cost=weight[i][j];
                if (type==2 && k<n) cost-=hall[i].depth*4;
                if (cost<best) { a=i; b=j; best=cost; }
            }
        if (a<0) break;
        castle_passage(p,hall[a].at,hall[b].at,type);
        weight[a][b]=weight[b][a]=0;
        if (k<n) hall[b].depth=hall[a].depth+1;
        ++hall[a].degree;
        ++hall[b].degree;
        reached[b]=1;
    }
}

/* Functional rooms keep a rectangular working area and a clear aisle.
 * The enclosing chamber may have alcoves, cut corners or a pool with
 * dry axial crossings. Posts are always on solid ground. */
static void castle_hall(struct CastlePlan *p,struct CastlePoint a,int kind,int profile,int eye)
{
    const int x=a.x,y=a.y,rx=3+castle_roll(p,2),ry=3+castle_roll(p,2);
    const int shape=castle_roll(p,4);
    for (int j=-ry;j<=ry;j++) for (int i=-rx;i<=rx;i++)
    {
        int dx=castle_distance(i),dy=castle_distance(j);
        if (shape==1 && dx+dy>=rx+ry-1) continue;
        if (shape==2 && dx>=rx-1 && dy>=ry-1) continue;
        if (shape==3 && dx*dx+dy*dy>rx*rx+ry) continue;
        p->tile[y+j][x+i]=CtFloor;
    }
    if (profile==CcCistern && !eye && kind!=CtVault && castle_roll(p,2))
    {
        for (int j=-ry+1;j<ry;j++) for (int i=-rx+1;i<rx;i++)
            if (castle_distance(i)>1 && castle_distance(j)>1)
                p->tile[y+j][x+i]=CtPool;
    }
    else
        castle_rect(p,x,y,rx-1,ry-1,kind);
    p->post[p->posts++]=(struct CastlePoint){x-1,y-1};
    if (eye || castle_roll(p,3)==0)
        p->post[p->posts++]=(struct CastlePoint){x+1,y+1};
    if (eye) p->trap[p->traps++]=(struct CastlePoint){x-3,y};
}

static void castle_district(struct CastlePlan *p,int wing,int first,int end,int *axis,int *rise,
    int type,int profile,struct CastlePoint terminal[2][4])
{
    static const uint8_t focus[]={CtGraves,CtLibrary,CtSchool,CtVault,CtLair,CtGraves,CtBarracks,CtLair};
    struct CastleHall hall[CastleNodes]={0};
    int n=0,root=0;
    for (int i=first;i<end;i++)
    {
        const int edge=(i==end-1 || (wing && i==first));
        const int rows=edge ? 4 : 2+castle_roll(p,4);
        const int pitch=11+castle_roll(p,4);
        const int offset=rise[i]+(CastleRanks-rows)*pitch/2;
        for (int j=0;j<rows;j++)
        {
            struct CastlePoint a;
            a.x=axis[i]+castle_roll(p,3)-1;
            a.y=offset+j*pitch+castle_roll(p,3)-1;
            if (i==first && j==0) root=castle_roll(p,rows);
            if (i==first && wing) terminal[0][j]=a;
            if (i==end-1) terminal[1][j]=a;
            hall[n++]=(struct CastleHall){a,i,0,0};
            if (a.y+9>p->h) p->h=a.y+9;
        }
    }
    if (!wing)
    {
        p->entrance=(struct CastlePoint){1,hall[root].at.y};
        castle_tunnel(p,p->entrance,hall[root].at,1);
        /* Plain water at the mouth, with a dry causeway between the banks. */
        for (int side=-1;side<=1;side+=2)
            for (int x=2;x<=6;x++)
            {
                int width=2+castle_roll(p,3);
                for (int j=2;j<=width;j++)
                    p->tile[p->entrance.y+side*j][x]=CtWater;
            }
    }
    else p->elite_from=p->posts;
    castle_links(p,hall,n,root,type,profile);
    int marked[CastleNodes]={0};
    for (int j=0;j<4;j++)
    {
        int best=-1,at=0;
        for (int i=0;i<n;i++) if (!marked[i] && i!=root)
        {
            int separation=90;
            for (int k=0;k<j;k++)
            {
                const struct CastlePoint a=p->eye[wing][k];
                int d=castle_distance(a.x-hall[i].at.x)+castle_distance(a.y-hall[i].at.y);
                if (d<separation) separation=d;
            }
            int score=separation+hall[i].depth*3+6*(hall[i].degree==1)+castle_roll(p,8);
            if (score>best) { at=i; best=score; }
        }
        marked[at]=1;
        p->eye[wing][j]=hall[at].at;
    }
    for (int i=0;i<n;i++)
    {
        int kind=i==root ? CtVault : (castle_roll(p,3) ? CtSchool+castle_roll(p,5) : focus[profile]);
        castle_hall(p,hall[i].at,kind,profile,marked[i]);
    }
}

/* Protect the inside with Black masonry and a continuous hard-rock
 * backing. Keep the two gate planes hard even if a wall is dug out. */
static void castle_shell(struct CastlePlan *p)
{
    int a=p->gate[0][0].x,b=p->gate[1][0].x;
    for (int y=1;y<p->h-1;y++) for (int x=1;x<p->w-1;x++)
    {
        if (p->tile[y][x]!=CtVoid || x<4 || castle_distance(x-a)<=1 || castle_distance(x-b)<=1) continue;
        int near=0;
        for (int d=-1;d<=1;d+=2)
        {
            const int t=p->tile[y+d][x],u=p->tile[y][x+d];
            near|=(t>=CtFloor && t<=CtLair) || (u>=CtFloor && u<=CtLair);
        }
        if (near) p->tile[y][x]=castle_roll(p,11) ? CtWall : CtTorch;
    }
    for (int y=1;y<p->h-1;y++) for (int x=1;x<p->w-1;x++)
    {
        if (p->tile[y][x]!=CtVoid) continue;
        for (int j=y-1;j<=y+1;j++) for (int i=x-1;i<=x+1;i++)
            if (p->tile[j][i]>=CtFloor) p->tile[y][x]=CtRock;
    }
}

static void castle_turn_point(struct CastlePoint *a,int w,int h,int turn)
{
    if (turn&1) a->x=w-1-a->x;
    if (turn&2) a->y=h-1-a->y;
    if (turn&4) { int x=a->x; a->x=a->y; a->y=x; }
}

static void castle_turn(struct CastlePlan *p,int turn)
{
    if (!turn) return;
    uint8_t tile[CastleSide][CastleSide]={{0}};
    const int w=p->w,h=p->h;
    for (int j=0;j<h;j++) for (int i=0;i<w;i++)
    {
        struct CastlePoint a={i,j};
        castle_turn_point(&a,w,h,turn);
        tile[a.y][a.x]=p->tile[j][i];
    }
    memcpy(p->tile,tile,sizeof(tile));
    for (int wing=0;wing<2;wing++) for (int i=0;i<4;i++)
    {
        castle_turn_point(&p->eye[wing][i],w,h,turn);
        castle_turn_point(&p->gate[wing][i],w,h,turn);
    }
    for (int i=0;i<p->posts;i++) castle_turn_point(&p->post[i],w,h,turn);
    for (int i=0;i<p->traps;i++) castle_turn_point(&p->trap[i],w,h,turn);
    castle_turn_point(&p->heart,w,h,turn);
    castle_turn_point(&p->entrance,w,h,turn);
    if (turn&4) { p->w=h; p->h=w; }
}

static void castle_generate(struct CastlePlan *p,uint32_t seed,int type,int profile)
{
    memset(p,0,sizeof(*p));
    p->rng=seed ? seed : 1;
    int split=2+castle_roll(p,2),n=split+2+castle_roll(p,2);
    int axis[CastleColumns],rise[CastleColumns];
    int slope=type==1 ? 5+castle_roll(p,3) : castle_roll(p,3);
    for (int i=0;i<n;i++)
    {
        axis[i]=i ? axis[i-1]+13+castle_roll(p,3) : 12;
        rise[i]=11+i*slope+castle_roll(p,4);
        if (type==2) rise[i]+=castle_roll(p,3)*8;
    }
    struct CastlePoint outer[2][4],inner[2][4];
    castle_district(p,0,0,split,axis,rise,type,profile,outer);
    castle_district(p,1,split,n,axis,rise,type,(profile+1+castle_roll(p,7))%8,inner);
    const int spine=axis[n-1]+14;
    int hy=inner[1][castle_roll(p,4)].y;
    p->heart=(struct CastlePoint){spine+11,hy};
    p->w=p->heart.x+11;
    if (hy+12>p->h) p->h=hy+12;
    for (int wing=0;wing<2;wing++)
    {
        const int x=wing ? spine-7 : (axis[split-1]+axis[split])/2;
        for (int j=0;j<4;j++)
        {
            const struct CastlePoint a=wing ? inner[1][j] : outer[1][j];
            const struct CastlePoint b=wing ? (struct CastlePoint){spine,a.y} : inner[0][j];
            const int y=(a.y+b.y)/2;
            p->gate[wing][j]=(struct CastlePoint){x,y};
            castle_tunnel(p,a,(struct CastlePoint){x-3,y},1);
            castle_tunnel(p,b,(struct CastlePoint){x+3,y},1);
            castle_rect(p,x,y,2,0,CtFloor);
            if (wing) castle_tunnel(p,b,(struct CastlePoint){spine,hy},1);
        }
        for (int j=0;j<4;j++)
        {
            const int y=p->gate[wing][j].y;
            castle_rect(p,x,y,0,2,CtRock);
            p->tile[y][x]=wing ? CtGate2 : CtGate1;
        }
    }
    /* The Lord has a dry approach and a varying blood moat. Ordinary
       water is confined to the outer inlet and never gains pool powers. */
    const int hx=p->heart.x;
    const int rx=4+castle_roll(p,2),ry=4+castle_roll(p,3);
    castle_tunnel(p,(struct CastlePoint){spine,hy},p->heart,1);
    castle_rect(p,hx,hy,rx+2,ry+2,CtFloor);
    castle_rect(p,hx,hy,rx,ry,CtPool);
    castle_rect(p,hx,hy,rx+1,1,CtFloor);
    if (castle_roll(p,2)) castle_rect(p,hx,hy,1,ry+1,CtFloor);
    castle_rect(p,hx,hy,1,1,CtHeart);
    castle_shell(p);
    castle_turn(p,castle_roll(p,8));
}
