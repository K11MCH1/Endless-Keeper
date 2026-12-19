/* Local visual pass. The marker is replicated with the chunk and never
 * reveals ground. The viewer must have a live Sight mask on the entrance. */
struct VaultView { int x,y,turn,wide; float lift; };
static struct VaultView vv_lifts[32],vv_sight[32];
static int vv_moving,vv_count;

/* In the overhead views the spell's circle projects to an ellipse. Invert
 * its two projected radii once, so the glow and the wire clip together. */
static struct {
    int x,y,cx,cy,radius,down_x,down_y;
    float xx,xy,yx,yy;
} vv_eye;

static TbBool vault_sight(void)
{
    const struct Dungeon *d=get_my_dungeon();
    if (dungeon_invalid(d) || d->sight_casted_thing_idx<=0) return false;
    const struct Thing *eye=thing_get(d->sight_casted_thing_idx);
    if (!thing_exists(eye) || eye->owner!=my_player_number) return false;
    /* Expansion draws four of 32 particles per turn. The oldest sector
     * of the visible ring trails by seven turns. Closure draws all 32. */
    int age=get_gameturn()-d->sight_casted_gameturn;
    if (age<8) return false;
    int r=power_sight_radius(my_player_number,d->sight_casted_power_level,age);
    int swept=power_sight_radius(my_player_number,d->sight_casted_power_level,age-7);
    r=min(r,swept);
    if (r<=0) return false;
    struct Coord3d p=eye->mappos;
    p.z.val=1408; /* particle ring plane */
    vv_eye.x=p.x.val;
    vv_eye.y=p.y.val;
    vv_eye.radius=r;
    int32_t x=0,y=0,ax=0,ay=0,bx=0,by=0;
    project_unclipped(&p,&x,&y);
    p.x.val+=r;
    project_unclipped(&p,&ax,&ay);
    p.x.val-=r;
    p.y.val+=r;
    project_unclipped(&p,&bx,&by);
    ax-=x; ay-=y; bx-=x; by-=y;
    float det=(float)ax*by-(float)ay*bx;
    if (fabsf(det)<1) return false;
    vv_eye.down_x=ay;
    vv_eye.down_y=by;
    vv_eye.cx=x/pixel_size;
    vv_eye.cy=y/pixel_size;
    vv_eye.xx=by*pixel_size/det;
    vv_eye.xy=-bx*pixel_size/det;
    vv_eye.yx=-ay*pixel_size/det;
    vv_eye.yy=ax*pixel_size/det;
    return true;
}

static float vault_coverage(int x,int y)
{
    x-=vv_eye.cx;
    y-=vv_eye.cy;
    float u=x*vv_eye.xx+y*vv_eye.xy;
    float v=x*vv_eye.yx+y*vv_eye.yy;
    float f=1-u*u-v*v;
    if (f<=0) return 0;
    if (f>=.16f) return 1;
    f/=.16f;
    return f*f*(3-2*f);
}

static void vault_frame(void)
{
    vv_moving=vv_count=0;
    if (!world_mode_active()) return;
    TbBool sight=vault_sight();
    const struct StructureList *objs=get_list_for_thing_class(TCls_Object);
    int guard=0;
    for (ThingIndex id=objs->index;id && ++guard<=THINGS_COUNT;)
    {
        const struct Thing *t=thing_get(id);
        if (!thing_exists(t)) break;
        id=t->next_of_class;
        if (!vault_object(t,VoEntrance)) continue;
        int data=t->valuable.gold_stored,turn=data&3,age=data>>4;
        struct VaultView a={subtile_slab(t->mappos.x.stl.num)+vault_dx(turn,1,0),
            subtile_slab(t->mappos.y.stl.num)+vault_dy(turn,1,0),turn,(data>>2)&3,0};
        if (age && vv_moving<32)
        {
            float f=min(1.0f,(age+interpolate_time)/VAULT_LIFT_TURNS);
            a.lift=f*f*(3-2*f);
            vv_lifts[vv_moving++]=a;
        }
        else if (!age && sight && vv_count<32)
        {
            int reach=vv_eye.radius+384+768*a.wide;
            if (abs(subtile_coord_center(slab_subtile_center(a.x))-vv_eye.x)<=reach &&
                abs(subtile_coord_center(slab_subtile_center(a.y))-vv_eye.y)<=reach)
                vv_sight[vv_count++]=a;
        }
    }
}
static float vault_raise(int x,int y)
{
    for (int i=0;i<vv_moving;i++)
    {
        const struct VaultView *a=&vv_lifts[i];
        int dx=subtile_slab(x)-a->x,dy=subtile_slab(y)-a->y;
        if ((a->turn&1 ? !dy && abs(dx)<=a->wide : !dx && abs(dy)<=a->wide)) return a->lift;
    }
    return 0;
}

/* Displace the actual reinforced wall vertices. Corners are normally
 * shared with the adjoining rock, so only transform private copies.
 * Each course slides up to the lintel and disappears inside it. */
static void vault_displace(struct EngineCol *out,const struct EngineCol *row,int top,float f)
{
    memcpy(out,row,2*sizeof(*out));
    if (top<2 || top>COLUMN_STACK_HEIGHT) return;
    for (int k=0;k<2;k++)
    {
        const struct EngineCoord *cap=&row[k].cors[top];
        for (int j=1;j<top;j++)
        {
            struct EngineCoord *e=&out[k].cors[j];
            float w=min(1.0f,f*(top-1)/(top-j));
            e->view_width+=(long)(w*(cap->view_width-e->view_width));
            e->view_height+=(long)(w*(cap->view_height-e->view_height));
            e->render_distance+=(long)(w*(cap->render_distance-e->render_distance));
            e->z+=(long)(w*(cap->z-e->z));
            if (w>=1) e->clip_flags=cap->clip_flags;
        }
    }
}

/* Shade the projected outer edges. A bright travelling
 * wave rides on a dim blue trace, with a wider translucent halo. */
/* The legacy palette has only a muted violet ramp. The hardware
 * backends can composite blue directly in a small transparent rectangle. */
static struct UiCanvas vv_overlay;
static int vv_left,vv_top,vv_right,vv_bottom;
static int vv_pass;

static void vault_sample(int x,int y,int bright)
{
    float coverage=vault_coverage(x,y);
    if (coverage<=0) return;
    if (vv_pass==0)
    {
        RendererSetDrawFlags(Lb_SPRITE_TRANSPAR4);
        if (coverage>=1 && vault_coverage(x-1,y-1)>0 && vault_coverage(x+1,y-1)>0 &&
            vault_coverage(x-1,y+1)>0 && vault_coverage(x+1,y+1)>0)
            LbDrawBox(x-1,y-1,3,3,colours[0][3][13]);
        RendererSetDrawFlags(0);
        int size=(bright>5 && coverage>=1 && vault_coverage(x+1,y)>0 &&
            vault_coverage(x,y+1)>0 && vault_coverage(x+1,y+1)>0) ? 2 : 1;
        LbDrawBox(x,y,size,size,85+(int)(bright*coverage));
        return;
    }
    if (vv_pass==1) {
        vv_left=min(vv_left,x-4);
        vv_top=min(vv_top,y-4);
        vv_right=max(vv_right,x+5);
        vv_bottom=max(vv_bottom,y+5);
        return;
    }
    x-=vv_left;
    y-=vv_top;
    for (int j=-3;j<=3;j++) for (int i=-3;i<=3;i++) {
        int r=i*i+j*j;
        if (r>10 || x+i<0 || x+i>=vv_overlay.w || y+j<0 || y+j>=vv_overlay.h) continue;
        unsigned char *px=vv_overlay.px+4*((y+j)*vv_overlay.w+x+i);
        int alpha=(int)((130+bright*13)*vault_coverage(vv_left+x+i,vv_top+y+j)/(1+r));
        if (px[3]>=alpha) continue;
        px[0]=(10+bright*7)*alpha/255;
        px[1]=(68+bright*15)*alpha/255;
        px[2]=px[3]=alpha;
    }
}
static void vault_trace(const struct VaultView *a,int u0,int v0,int z0,int u1,int v1,int z1,float phase)
{
    int px=0,py=0;
    TbBool last=false;
    int half=384+768*a->wide;
    int steps=max(24,abs(v1-v0)/32);
    for (int i=0;i<=steps;i++)
    {
        int u=u0+(u1-u0)*i/steps, v=v0+(v1-v0)*i/steps, z=z0+(z1-z0)*i/steps;
        float wave=.5f+.5f*sinf(v*.006f+z*.008f+u*.004f-phase);
        struct Coord3d pt;
        pt.x.val=subtile_coord_center(slab_subtile_center(a->x))+vault_dx(a->turn,u,v);
        pt.y.val=subtile_coord_center(slab_subtile_center(a->y))+vault_dy(a->turn,u,v);
        /* A boundary belongs to the entrance, not the adjacent rock.
         * Break the stroke at every gap in this player's live mask. */
        int du=(u==384)-(u==-384),dv=(v==half)-(v==-half);
        int stl_x=coord_subtile(pt.x.val-vault_dx(a->turn,du,dv));
        int stl_y=coord_subtile(pt.y.val-vault_dy(a->turn,du,dv));
        if (!power_sight_explored(stl_x,stl_y,my_player_number)) { last=false;continue; }
        pt.z.val=z+(int)(36*wave);
        int32_t x,y;
        if (!map_to_screen(&pt,&x,&y)) { last=false;continue; }
        x=(x-local_state.engine_window_x)/pixel_size;
        y=(y-local_state.engine_window_y)/pixel_size;
        if (last)
        {
            int n=min(128,1+max(abs(x-px),abs(y-py)));
            int bright=(int)(9*wave*wave);
            for (int j=0;j<n;j++)
            {
                int sx=px+(x-px)*j/n,sy=py+(y-py)*j/n;
                vault_sample(sx,sy,bright);
            }
        }
        px=x;py=y;last=true;
    }
}
/* Outline the three visible faces. The signs of the projected axes
 * select the near corner as the player rotates the camera. */
static void vault_outline(void)
{
    float phase=(get_gameturn()%120+interpolate_time)*.26179939f;
    for (int i=0;i<vv_count;i++)
    {
        const struct VaultView *a=&vv_sight[i];
        int half=384+768*a->wide;
        int u=(vault_dx(a->turn,1,0)*vv_eye.down_x+vault_dy(a->turn,1,0)*vv_eye.down_y>0) ? -384 : 384;
        int v=(vault_dx(a->turn,0,1)*vv_eye.down_x+vault_dy(a->turn,0,1)*vv_eye.down_y>0) ? -half : half;
        vault_trace(a,-u, v,1280, u, v,1280,phase);
        vault_trace(a, u, v,1280, u,-v,1280,phase);
        vault_trace(a, u,-v,1280,-u,-v,1280,phase);
        vault_trace(a,-u,-v,1280,-u, v,1280,phase);
        vault_trace(a,-u,-v,1280,-u,-v,256,phase);
        vault_trace(a, u,-v,1280, u,-v,256,phase);
        vault_trace(a, u,-v,256,-u,-v,256,phase);
        vault_trace(a,-u,-v,256,-u, v,256,phase);
        vault_trace(a,-u, v,256,-u, v,1280,phase);
    }
}
static void vault_wires(void)
{
    if (!vv_count) return;
    if (RendererIsGPUBackend()) {
        static uint32_t revision;
        vv_pass=1;
        vv_left=vv_top=INT_MAX;
        vv_right=vv_bottom=INT_MIN;
        vault_outline();
        if (vv_right<=vv_left || vv_bottom<=vv_top) return;
        if (ui_canvas_size(&vv_overlay,vv_right-vv_left,vv_bottom-vv_top)) {
            vv_pass=2;
            vault_outline();
            if (RendererSubmitUIImageSized(UmSl_Vault,local_state.engine_window_x+pixel_size*vv_left,
                local_state.engine_window_y+pixel_size*vv_top,vv_overlay.w,vv_overlay.h,vv_overlay.px,
                ++revision,pixel_size*vv_overlay.w,pixel_size*vv_overlay.h)) return;
        }
    }
    int saved=RendererGetDrawFlags();
    vv_pass=0;
    vault_outline();
    RendererSetDrawFlags(saved);
}
