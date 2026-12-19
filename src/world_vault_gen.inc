/* Small dungeons have a changing axis, off-centre vault, branch rooms
 * and an optional return loop. No adjacent chunk needs to have run first. */
static void vault_set(struct Builder *b,const struct VaultPlan *p,int u,int v,int kind)
{
    b_set(b,b->ox+vault_dx(p->turn,u,v),b->oy+vault_dy(p->turn,u,v),kind,
        (kind==WgS_Wall || kind==WgS_DoorBrace) ? WgO_Heroes : WgO_Neutral);
}

static void vault_room(struct Builder *b,const struct VaultPlan *p,int u,int v,int rx,int ry,int kind,int cut)
{
    for (int y=-ry;y<=ry;y++) for (int x=-rx;x<=rx;x++)
        if (!cut || abs(x)+abs(y)<rx+ry) vault_set(b,p,u+x,v+y,kind);
}

static void vault_item(struct Builder *b,const struct VaultPlan *p,int u,int v,const char *model)
{
    b_obj(b,model,b->ox+vault_dx(p->turn,u,v),b->oy+vault_dy(p->turn,u,v),WgO_Neutral);
}

static void build_vault(struct Builder *b)
{
    const uint32_t code=(uint32_t)(b->seed>>24) | 0x80000000u;
    const struct VaultPlan p=vault_plan(code);
    struct WgStructRef *ref=&b->lay->ref;
    ref->vault=code;
    ref->reward=WgR_SpecialBox;
    const int books=p.kind==VkLibrary,d=p.shift;
    /* Dirt apron. A band of rock behind the masonry prevents side entry
       into the prize rooms, including at diagonally touching corners. */
    for (int y=-8;y<=8;y++) for (int x=-8;x<=8;x++)
    {
        if (x>=2 && y>=d-3 && y<=d+3) vault_set(b,&p,x,y,WgS_Rock);
        else b_soft(b,b->ox+vault_dx(p.turn,x,y),b->oy+vault_dy(p.turn,x,y));
    }
    const int bend=p.side*(1+(int)((code>>28)%3));
    vault_room(b,&p,-6,bend,1,1,WgS_Path,0);
    vault_set(b,&p,-8,bend,WgS_Path);
    for (int y=-abs(bend);y<=abs(bend);y++) vault_set(b,&p,-5,y,WgS_Path);
    for (int x=-5;x<=-2;x++) vault_set(b,&p,x,0,WgS_Path);
    if (p.water)
        for (int j=-1;j<=1;j+=2)
            for (int i=0;i<2+(int)((code>>(j+3))&1);i++)
                vault_set(b,&p,-7+i,bend+j,WgS_Water);
    if (p.water) for (int k=0;k<=abs(bend);k++) vault_set(b,&p,-4,k*p.side,WgS_Path);
    for (int i=0;i<2;i++)
    {
        const int dir=i ? 1 : -1, x=p.arm[i], y=5*dir;
        if (p.kind!=VkWards && i && rng_chance(&b->rng,0.32)) continue;
        const int elbow=(int)rng_randint(&b->rng,-4,0);
        for (int k=0;k<=3;k++) vault_set(b,&p,elbow,k*dir,WgS_Path);
        for (int k=min64(x,elbow);k<=max64(x,elbow);k++) vault_set(b,&p,k,3*dir,WgS_Path);
        vault_set(b,&p,x,4*dir,WgS_Path);
        vault_room(b,&p,x,y,1+(x<0 && (code>>(i+17)&1)),1+((code>>(i+19))&1),WgS_Path,code>>(i+15)&1);
        if (rng_chance(&b->rng,0.46))
        {
            for (int k=-6;k<=x;k++) vault_set(b,&p,k,y,WgS_Path);
            for (int k=0;k<5;k++) vault_set(b,&p,-6,k*dir,WgS_Path);
        }
    }
    vault_room(b,&p,-1,0,2,2,books ? WgS_Library : WgS_Path,!books && (code&1));
    for (int v=d-p.wide;v<=d+p.wide;v++) vault_set(b,&p,1,v,books ? WgS_Library : WgS_Path);
    /* The two wall returns are hard rock, even if the entrance hall is mined. */
    for (int v=-3;v<=3;v++) vault_set(b,&p,2,d+v,WgS_Rock);
    int barrier=p.kind==VkWards ? WgS_DoorBrace :
        (p.kind==VkDirt || p.kind==VkDecoy) ? WgS_Earth : WgS_Wall;
    for (int j=-p.wide;j<=p.wide;j++) vault_set(b,&p,2,d+j,barrier);
    const int pool=p.kind==VkDecoy && p.trap==VtPool;
    vault_room(b,&p,5,d,2,books || pool ? 2 : p.reach,books ? WgS_Library : WgS_Claimed,!books && (code&2));
    if (pool) for (int j=-1;j<=1;j+=2)
        for (int x=4;x<=6;x++) vault_set(b,&p,x,d+j,WgS_Water);
    if (p.second)
    {
        const int s=d>0 ? -1 : 1;
        for (int k=4;k<=7;k++) for (int x=3;x<=7;x++) vault_set(b,&p,x,d+k*s,WgS_Rock);
        if (pool) vault_set(b,&p,4,d+s,WgS_Claimed);
        vault_set(b,&p,5,d+2*s,WgS_Claimed);
        vault_set(b,&p,5,d+3*s,WgS_Earth);
        vault_room(b,&p,5,d+5*s,1,1,WgS_Treasury,0);
        vault_item(b,&p,5,d+5*s,"GOLD_CHEST");
    }
    if (books)
    {
        static const char *const spells[]={"SPELLBOOK_SOE","SPELLBOOK_CTA","SPELLBOOK_CAVI","SPELLBOOK_HEAL",
            "SPELLBOOK_LIGHTN","SPELLBOOK_SPDC","SPELLBOOK_PROT","SPELLBOOK_CONCL","SPELLBOOK_DISEASE","SPELLBOOK_CHKN"};
        int first=(int)rng_randint(&b->rng,0,9);
        for (int j=0;j<p.books;j++)
            vault_item(b,&p,3+4*(j&1),d+(j<2 ? -1 : 1),spells[(first+3*j)%10]);
    }
    else
    {
        static const char *const boxes[]={"SPECBOX_INCLEV","SPECBOX_STEALHR","SPECBOX_MULTPLY","SPECBOX_MKSAFE","SPECBOX_HEALALL"};
        const char *box=boxes[rng_randint(&b->rng,0,4)];
        vault_item(b,&p,6,d,box);
        strncpy(ref->box,box,WG_NAME_LEN-1);
    }
}
