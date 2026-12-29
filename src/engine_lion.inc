/* The Last Eclipse. Included by engine_redraw.c. No combatants or effects
 * here are Things: the server is holding the finished death turn still. */
static float lion_ease(float a,float b,float t)
{
    float u=clamp((t-a)/(b-a),0.f,1.f);
    return u*u*(3.f-2.f*u);
}

static void lion_box(struct UiCanvas *c,float x,float y,float w,float h,UiColour col)
{
    ui_fill_rrect(c,x,y,x+w,y+h,0,col,col,false);
}

/* The rift and weapon share the dungeon palette. Paint hard-edged pixels
 * on a grid tied to the actors, including when the camera zooms. */
static UiColour lion_colour(int i)
{
    if (i>=SILVER_FIRST && i<SILVER_FIRST+SILVER_COUNT) {
        const int s=sprite_silver_levels[i-SILVER_FIRST];
        return UIC(s,s,s,255);
    }
    const unsigned char *p=engine_palette+i*3;
    return UIC(p[0]*4,p[1]*4,p[2]*4,255);
}

static void lion_pixel(struct UiCanvas *c,int x,int y,UiColour ink,int alpha)
{
    unsigned char *p=c->px+4*((size_t)y*c->w+x);
    const int inv=255-alpha;
    p[0]=(((ink>>16)&255)*alpha+p[0]*inv)/255;
    p[1]=(((ink>>8)&255)*alpha+p[1]*inv)/255;
    p[2]=((ink&255)*alpha+p[2]*inv)/255;
    p[3]=alpha+p[3]*inv/255;
}

static void lion_span(struct UiCanvas *c,int x0,int y0,int x1,int y1,UiColour ink,int alpha)
{
    for (int y=max(0,y0); y<min(c->h,y1); ++y)
        for (int x=max(0,x0); x<min(c->w,x1); ++x)
            lion_pixel(c,x,y,ink,alpha);
}

static void lion_tear(struct UiCanvas *c,float cx,float cy,float size,float t,float phase)
{
    if (t<6.6f || size<1) return;
    const float rise=lion_ease(6.6f,6.84f,t);
    const float open=lion_ease(7.86f,9.f,t);
    const float shut=lion_ease(48.55f,50.12f,t);
    const float hit=lion_ease(49.95f,50.05f,t)*(1-lion_ease(50.05f,50.56f,t));
    const float unit=max(1.f,size/96.f);
    const int half=max(1,(int)roundf(size*rise*(.018f+.482f*lion_ease(6.84f,7.86f,t))/unit));
    const float radius=size*(.006f+.172f*open-.057f*shut+.017f*hit)/unit;
    const float tick=floorf(phase*12.f)/12.f;
    const int a=(int)(255*rise);
    const UiColour white=UIC(255,255,255,255), cream=lion_colour(143);
    const UiColour gold=lion_colour(139), copper=lion_colour(136), ember=lion_colour(116);
    /* Broken, travelling rings. Step the edge and particles at the same
       cadence as the wing sprites. The core and blade never shimmer. */
    for (int i=-half;i<half;++i) {
        const float v=(i+.5f)/half;
        /* Fold every layer into the same pointed end. A constant-width
           rim around a vanishing core makes a flat cap at the last row. */
        const float tip=min(1.f,(1.f-fabsf(v))/.26f);
        const float arc=sqrtf(max(0.f,1-v*v))*(1-.54f*v*v)*sqrtf(tip);
        const int y0=roundf(cy+unit*i),y1=roundf(cy+unit*(i+1));
        if (tip<.10f && half>8) {
            lion_span(c,roundf(cx-unit*.5f),y0,roundf(cx+unit*.5f),y1,cream,a);
            continue;
        }
        for (int side=-1;side<=1;side+=2) {
            const float p=side*2.13f+tick*4.f;
            const float curl=sinf(v*11+p)+.54f*sinf(v*22-p*1.6f)+.34f*sinf(v*45+p*2);
            const int width=max(1,(int)roundf(radius*arc+1.45f*open*curl*arc));
            const float wave=sinf(14*v+p)+.5f*sinf(31*v+p*2);
            const int rim=(int)roundf(open*tip*(2+arc*2+wave));
            const int flare=(int)roundf(open*tip*(6+2*curl+wave*2));
            const int extent=width+max(rim,flare)+(int)ceilf(tip*4);
            for (int j=0;j<extent;++j) {
                const int k=j-width;
                UiColour col=white;
                int alpha=a;
                if (k>=0 && k<rim) {
                    col=k<1+wave ? cream : (k==rim-1 ? copper : gold);
                } else if (k>=rim) {
                    if (tip>.4f && open>.2f && k==flare && wave>-.45f) col=wave>.72f ? cream : gold;
                    else {
                        col=k==rim ? ember : copper;
                        alpha=(int)(a*tip*open*(k==rim?.86f:k<=rim+2?.42f:.17f));
                    }
                }
                const int x=side<0 ? -j-1 : j;
                lion_span(c,roundf(cx+x*unit),y0,roundf(cx+(x+1)*unit),y1,col,alpha);
            }
        }
    }
    for (int i=0;i<52;i++) {
        const float q=tick*(.33f+.037f*(i%7))+i*.618034f;
        const float age=q-floorf(q), power=4*age*(1-age)*rise;
        const float v=sinf(i*28.617f)*.94f;
        const int dx=(i%2?1:-1)*(int)(radius*sqrtf(1-v*v)+age*size*(.07f+.021f*(i%9))/unit);
        const int dy=(int)(half*v-age*age*size*.21f/unit+1.5f*sinf(q*8));
        const int x=roundf(cx+dx*unit),y=roundf(cy+dy*unit),r=max(1,(int)roundf(unit));
        if (power<.21f) continue;
        const int alpha=(int)(255*power);
        if (i%8==0 && power>.81f) {
            lion_span(c,x-r,y,x+2*r,y+r,cream,alpha);
            lion_span(c,x,y-r,x+r,y+2*r,cream,alpha);
        }
        lion_span(c,x,y,x+r,y+r,i%3?white:gold,alpha);
    }
}

#include "lion_scythe.inc"

/* Drow Spin uses two silver and violet ribbons, each narrowing through
 * 2.23 radians. Here the outer edge follows the moving tip and the shorter
 * ribbon follows the counterweight. Sample by phase, never by frame count. */
static void lion_ribbon(struct UiCanvas *c,float x,float y,float scale,float angle,
    float reach,float wind,float rise,float strength,TbBool blade)
{
    enum { Pieces=25, Points=2*(Pieces+1) };
    float strip[2*Points];
    const float width=blade?5.2f:3.2f;
    for (int band=0;band<3;band++) {
        const float cut=band==0?1.f:band==1?.90f:.61f;
        for (int k=0;k<=Pieces;k++) {
            const float f=(float)k/Pieces;
            const float q=cut*f;
            const float sweep=q*(blade?2.23f:1.79f);
            const float a=angle-sweep;
            const float dx=cosf(a)*scale,dy=sinf(a)*scale;
            const float thick=width*powf(1-f,.7f);
            const float r=reach+(band==0?.65f:band==1?0.f:-1.f);
            const float inner=r-thick*(band==0?1.26f:band==1?1.f:.43f);
            const float sx=x-wind*sweep,sy=y+rise*sweep;
            strip[k*2]=sx+dx*r;
            strip[k*2+1]=sy+dy*r;
            strip[2*(Points-1-k)]=sx+dx*inner;
            strip[2*(Points-1-k)+1]=sy+dy*inner;
        }
        const int n=Points;
        const int alpha=(int)(strength*(blade?1.f:.76f)*(band==0?168:band==1?212:246));
        const UiColour col=band==0?UIC(45,30,84,alpha):band==1?UIC(165,148,216,alpha):UIC(226,244,255,alpha);
        ui_fill_path(c,strip,&n,1,col);
    }
}

/* Deterministic flecks on the metal and worn grip. The grain turns with
 * the sprite. The white core leaves only very faint highlights at rest. */
static UiColour lion_steel(int index,int sx,int sy,float backlight)
{
    unsigned seed=(unsigned)sx*0x93715u+(unsigned)sy*0x775b57u;
    seed=(seed^(seed>>11))*0x459f3bu;
    const int grain=(int)((seed>>16)&63)-31;
    const int nick=(seed&15)==0 ? 35 : 0;
    const UiColour col=lion_colour(index);
    const int wear=sy<32 ? grain+nick : grain*2/3+nick/2;
    const int tint=index==0 ? 0 : wear;
    const float light=1.f-.89f*backlight;
    const int red=clamp((int)((col>>16)&255)+tint,0,255);
    const int green=clamp((int)((col>>8)&255)+tint,0,255);
    const int blue=clamp((int)(col&255)+tint,0,255);
    return UIC((int)(red*light+5*backlight),(int)(green*light+4*backlight),
        (int)(blue*light+9*backlight),255);
}

/* Cast the same mask from the rift onto the floor. Higher points of the
 * crescent project farther downstage, with a slightly wider penumbra. */
static void lion_cast_shadow(struct UiCanvas *c,float cx,float cy,float size,float t)
{
    if (t<49.94f || size<8) return;
    const float contact=lion_ease(49.94f,50.08f,t);
    const float floor_y=cy+size*.57f;
    const float dx=size*.0083f,dy=size*.00455f;
    /* Light the floor continuously under the weapon. A UI glow leaves
       its interior unlit, which would cast a second, capsule-shaped shadow. */
    const float rx=size*.39f,ry=size*.19f;
    const float light_y=cy+size*.535f;
    for (int y=max(0,(int)(light_y-ry));y<min(c->h,light_y+ry);++y) {
        const float v=(y+.5f-light_y)/ry;
        for (int x=max(0,(int)(cx-rx));x<min(c->w,cx+rx);++x) {
            const float u=(x+.5f-cx)/rx;
            const float light=1.f-u*u-v*v;
            if (light>0)
                lion_pixel(c,x,y,UIC(255,184,72,255),(int)(48*contact*light*light));
        }
    }
    for (int y=max(0,(int)(floor_y-dy*9));y<min(c->h,floor_y+dy*41);y++) {
        const float z=(y+.5f-floor_y)/dy;
        const int sy=(int)floorf(36.5f-z);
        for (int x=max(0,(int)(cx-36*dx));x<min(c->w,cx+44*dx);x++) {
            const int sx=(int)floorf(33+(x+.5f-cx)/(dx*(1+.004f*z))-.18f*z);
            int covered=0;
            for (int j=sy-1;j<=sy+1;j++)
                for (int i=sx-1;i<=sx+1;i++)
                    if (i>=0 && i<66 && j>=0 && j<42 && lion_blade[j][i]!=255)
                        covered+=(i==sx?2:1)*(j==sy?2:1);
            if (covered) lion_pixel(c,x,y,UIC(8,4,11,255),(int)(contact*covered*12));
        }
    }
}

/* A short white-hot strike, then streaming embers falling from both jaws.
 * Reconstruct each trajectory from elapsed time so a slow frame never
 * changes the path, and the permanent landmark cannot repeat the burst. */
static void lion_strike(struct UiCanvas *c,float cx,float cy,float size,float age)
{
    if (age<0 || age>1.65f) return;
    const int dot=max(1,(int)roundf(size/102.f));
    for (int side=-1;side<=1;side+=2) {
        const float lip=cx+side*.12f*size;
        const float flash=1-lion_ease(.027f,.23f,age);
        if (flash>0) {
            const int rad=max(1,(int)(size*.067f*flash));
            ui_glow_rrect(c,lip-rad,cy-rad,lip+rad,cy+rad,rad,rad*2.f,UIC(255,168,28,(int)(235*flash)));
            lion_span(c,lip-2*rad,cy-dot,lip+2*rad,cy+dot,UIC(255,244,158,255),(int)(246*flash));
            lion_span(c,lip-dot,cy-rad,lip+dot,cy+rad,UIC(255,255,240,255),(int)(245*flash));
        }
        for (int i=0;i<35;i++) {
            const unsigned seed=(i+1)*7919u+(side>0?329u:0u);
            const float delay=i<16 ? 0.f : .009f*(i-15);
            const float s=age-delay;
            const float lifetime=.45f+(seed%97)*.0105f;
            if (s<0 || s>=lifetime) continue;
            const float vx=.09f+((seed*41u)%113)*.0062f;
            const float vy=-1.02f+((seed*13u)%109)*.0127f;
            const float gravity=1.02f+((seed*23u)%31)*.012f;
            const float fade=1-lion_ease(.38f*lifetime,lifetime,s);
            const float drop=vy*s+gravity*s*s;
            if (drop>.77f) continue;
            const int r=i%5==0 ? dot+1 : dot;
            const int len=clamp((int)(size*.042f*(vx+fabsf(vy+2*gravity*s))),2,28);
            for (int j=len;j>=0;j--) {
                const float tail=(float)j/len;
                const float step=max(0.f,s-tail*.039f);
                const int px=roundf(lip+side*size*vx*step);
                const int py=roundf(cy+size*step*(vy+gravity*step));
                const int width=j==0?r:max(1,r-1);
                const UiColour col=j==0 && s<.33f ? UIC(255,255,216,255) :
                    (tail+s*.78f<.65f ? UIC(255,200,55,255) : UIC(244,92,14,255));
                lion_span(c,px,py,px+width,py+width,col,(int)(255*fade*(1-.9f*tail)));
            }
        }
    }
}

static void lion_scythe(struct UiCanvas *c,float cx,float cy,float size,float t)
{
    if (t<48.86f || size<1) return;
    /* Reaper/flight_sound.py places a transient at each half-turn pose,
       297.5 ms apart. The final angle and the metal strike coincide. */
    const float age=t-50.05f;
    const float f=clamp(1.f+age/1.19f,0.f,1.f);
    const float recoil=sinf(age*46)*lion_ease(0,.025f,age)*(1-lion_ease(.025f,.42f,age));
    const float turn=4.f*6.2831853f;
    const float a=(f-1)*turn+.091f*recoil;
    const float scale=size*.00535f;
    const float u=cosf(a)/scale,v=sinf(a)/scale;
    const float travel=c->h-cy+size*.25f;
    const float x=cx-size*.13f*(1-f),y=cy+travel*(1-f)-size*.027f*recoil;
    const float backlight=lion_ease(-.21f,-.012f,age);
    if (age<0) {
        const float strength=1-lion_ease(-.06f,0,age);
        /* Follow part of the translation to keep the arc readable even
           when the counterweight is sweeping opposite to the throw. */
        const float wind=size*.13f*.4f/turn,rise=travel*.4f/turn;
        lion_ribbon(c,x,y,scale,a-1.185f,34.f,wind,rise,strength,true);
        lion_ribbon(c,x,y,scale,a+3.14159f,31.f,wind,rise,strength,false);
    }
    const float bounds=scale*50;
    for (int j=max(0,(int)(y-bounds));j<min(c->h,y+bounds);j++) {
        for (int i=max(0,(int)(x-bounds));i<min(c->w,x+bounds);i++) {
            const float dx=i+.5f-x,dy=j+.5f-y;
            const int sx=(int)floorf(33+dx*u+dy*v),sy=(int)floorf(36.5f+dy*u-dx*v);
            if (sx<0 || sx>=66 || sy<0 || sy>=42) continue;
            const int index=lion_blade[sy][sx];
            if (index!=255) lion_pixel(c,i,j,lion_steel(index,sx,sy,backlight),255);
        }
    }
    lion_strike(c,cx,cy,size,age);
}

/* Use the same TD rotation selection, cropped frame and foot anchor as the
 * dungeon. The two Devas fly at 12 fps even when no game turn advances. */
static void lion_actor(struct UiCanvas *c,const char *name,int angle,int frame,
                       float x,float y,float scale,float presence)
{
    if (presence<=.01f) return;
    const int id=get_anim_id_(name);
    if (id<=0) return;
    const int spr=get_td_animation_sprite(id);
    const unsigned char *data;
    const struct KeeperSprite *ks;
    int32_t idx;
    int w,h;
    if (!resolve_keepersprite_draw_data(spr,angle,frame,&idx,&data,&w,&h,&ks) ||
        w<1 || h<1 || w>512 || h>512) return;
    static unsigned char pixels[512*512*4];
    struct TbSprite image={(TbSpriteData)data,w,h};
    /* Silver sprites reserve 200..211 for neutral tones. The ordinary
       palette puts pinks there, which discolour the wing shadows. */
    unsigned char pal[768];
    memcpy(pal,engine_palette,sizeof(pal));
    if (custom_sprite_uses_silver(idx))
        for (int i=0;i<SILVER_COUNT;i++)
            memset(pal+3*(SILVER_FIRST+i),sprite_silver_levels[i]>>2,3);
    ui_sprite_rgba(&image,pal,pixels);
    const struct KeeperSprite *base=keepersprite_array(spr);
    const int flip=angle>1151 && angle<1919;
    const int dx=base->offset_x+ks->FrameOffsW,dy=base->offset_y+ks->FrameOffsH;
    scale*=.55f+.45f*presence;
    for (int j=0;j<h;j++) {
        unsigned char *row=&pixels[j*w*4];
        if (flip) {
            for(int i=0;i<w/2;i++) {
                unsigned char tmp[4];
                memcpy(tmp,row+4*i,4);
                memcpy(row+4*i,row+4*(w-i-1),4);
                memcpy(row+4*(w-i-1),tmp,4);
            }
        }
        if (presence<1)
            for(int i=0;i<w;i++) if (row[4*i+3])
                row[4*i+3]=(unsigned char)(255*presence);
    }
    ui_image_gain(c,x+scale*(flip?-w-dx:dx),y+scale*dy,w*scale,h*scale,pixels,w,h,1.07f);
}

struct LionLine { float from,to; int side; const char *text; const char *voice; };
static const struct LionLine lion_script[]={
    {13,14.9f,1,"How troublesome.","deva_troublesome"},
    {15.9f,18.1f,-1,"This realm is doomed.","deva_doomed"},
    {20.1f,21.55f,-1,"What now?","deva_what_now"},
    {24.55f,25.85f,1,"...",NULL},
    {27.85f,30.25f,-1,"They will grow stronger...","deva_stronger"},
    {30.25f,31.65f,1,"I know.","deva_know"},
    {32.65f,35.95f,1,"All we can do is report to the Planetars.","deva_planetars"},
    {37.95f,41.65f,-1,"Let's hurry back. The Time Stop is running out.","deva_time_stop"}
};

static void lion_words(struct UiCanvas *c,const char *text,float cx,float y,float progress,float opacity)
{
    const float px=ui_text_fit(UiF_Dialogue,c->h*.021f,0,c->w*.35f,text);
    const float w=ui_text_width(UiF_Dialogue,px,0,text);
    const float x=clamp(cx-w*.5f,px,c->w-w-px);
    const float end=x+(w+px)*progress;
    ui_canvas_clip(c,0,0,(int)end,c->h);
    UiColour ink=UIC(12,6,21,(int)(170*opacity));
    ui_glow_rrect(c,x-px*.25f,y-px*.58f,x+w+px*.25f,y+px*.58f,px*.38f,px*.5f,ink);
    ui_fill_rrect(c,x-px*.25f,y-px*.58f,x+w+px*.25f,y+px*.58f,px*.38f,ink,ink,false);
    ui_text_box(c,UiF_Dialogue,px,x,y-px,w,2*px,1,(UM_TEXT&0xffffffu)|((UiColour)(255*opacity)<<24),0,true,text);
    ui_canvas_unclip(c);
}

static void lion_deva(struct UiCanvas *c,int side,float x,float y,float size,float t)
{
    const int priest=side<0;
    const float start=priest?9.f:10.35f,leave=priest?43.4f:41.8f;
    const float arrived=lion_ease(start,start+1.8f,t);
    const float back=lion_ease(leave,leave+1.5f,t);
    const float reach=arrived-back;
    const float gone=priest?48.55f:43.35f;
    const float presence=lion_ease(start,start+.52f,t)*(1-lion_ease(gone-.46f,gone,t));
    if (presence<=0) return;
    const float hover=sinf(3.14159f*(t-start))*size*.012f;
    const float tx=x+side*size*.78f*reach,ty=y+size*(.105f+.515f*reach-.11f*sinf(3.14159f*reach))+hover;
    int angle=ANGLE_SOUTH;
    int moving=arrived<1 || (back>0 && back<1) || t>=gone-.45f;
    if (arrived<.92f) angle=priest?ANGLE_SOUTHWEST:ANGLE_SOUTHEAST;
    if (t>=(priest?15.62f:12.65f)) angle=priest?ANGLE_SOUTHEAST:ANGLE_SOUTHWEST;
    if (!priest && t>=21.55f && t<24.35f) {
        const int scan[]={ANGLE_WEST,ANGLE_EAST,ANGLE_SOUTHWEST,ANGLE_SOUTHEAST};
        angle=scan[min(3,(int)((t-21.55f)/.7f))];
    }
    if (t>=leave) angle=priest?ANGLE_NORTHEAST:ANGLE_NORTHWEST;
    if (priest && t>=44.9f) {
        const int scan[]={ANGLE_EAST,ANGLE_SOUTHEAST,ANGLE_SOUTH,ANGLE_SOUTHWEST,ANGLE_WEST};
        angle=t>=47.9f?ANGLE_NORTH:scan[min(4,(int)((t-44.9f)/.6f))];
    }
    if (!priest && back>.86f) angle=ANGLE_NORTH;
    const char *anim=priest?(moving?"DEVAP_MOVE":"DEVAP_IDLE"):(moving?"DEVA_MOVE":"DEVA_IDLE");
    ui_glow_rrect(c,tx-size*.066f,ty+size*.047f,tx+size*.066f,ty+size*.064f,
        size*.01f,size*.06f,UIC(7,5,12,(int)(170*presence)));
    lion_actor(c,anim,angle,(int)((t-start)*12)%(moving?16:24),tx,ty,size*.00535f,presence);
    for (unsigned i=0;i<sizeof(lion_script)/sizeof(*lion_script);i++) {
        const struct LionLine *l=&lion_script[i];
        if (side==l->side && t>=l->from && t<l->to)
        {
            const float a=1-lion_ease(l->to-.18f,l->to,t);
            const float top=ty-size*.81f;
            const char *words=world_text(l->text);
            char first[256];
            int split=ui_text_line_bytes(UiF_Dialogue,c->h*.021f,c->w*.327f,words,first,sizeof(first));
            if (split>0 && words[split]) {
                while (words[split]==' ') ++split;
                lion_words(c,first,tx,top-c->h*.027f,lion_ease(l->from,l->from+.44f,t),a);
                lion_words(c,words+split,tx,top,lion_ease(l->from+.36f,l->from+.82f,t),a);
            } else lion_words(c,words,tx,top,lion_ease(l->from,l->from+.52f,t),a);
        }
    }
}

/* Use a disposable camera for every viewer, including a keeper looking at
 * the map or possessing a creature. No camera packet or stored pose changes. */
static struct UmHost lion_film={.name="last-eclipse",.slot=UmSl_Loading};
static struct UmHost lion_gate={.name="lion-rift",.slot=UmSl_Vault};
static TbBool lion_said;
static int lion_hit_x,lion_hit_y,lion_hit_size;

TbBool lion_rift_hover(void)
{
    if (!game.lion_rift || game.lion_scene || !lion_hit_size) return false;
    const float x=(GetMouseX()-lion_hit_x)/(lion_hit_size*.12f);
    const float y=(GetMouseY()-lion_hit_y)/(lion_hit_size*.50f);
    return x*x+y*y<1;
}

static float lion_project(float *x,float *y)
{
    long sx,sy,q,ax,ay,bx,by;
    const long wx=game.lion_x,wy=game.lion_y,wz=game.lion_z;
    if (!engine_project_point_margin(wx,wy,wz,MyScreenHeight,&sx,&sy,&q) ||
        !engine_project_point_margin(wx+COORD_PER_SLB,wy,wz,MyScreenHeight,&ax,&ay,&q) ||
        !engine_project_point_margin(wx,wy+COORD_PER_SLB,wz,MyScreenHeight,&bx,&by,&q)) return 0;
    *x=sx+local_state.engine_window_x;
    *y=sy+local_state.engine_window_y;
    return hypotf(ax-sx,bx-sx);
}

static void lion_landmark(void)
{
    if (!game.lion_rift || !world_mode_active() ||
        !subtile_revealed(game.lion_x/COORD_PER_STL,game.lion_y/COORD_PER_STL,my_player_number)) return;
    float x,y;
    const TbBool front=get_local_active_camera()->view_mode==PVM_FrontView;
    const float slab=front ? (float)camera_zoom*COORD_PER_SLB/524288.f : lion_project(&x,&y);
    if (slab<1) return;
    /* Same northern footing as the cutscene, including on camera rotation. */
    struct Coord3d foot={0};
    foot.x.val=game.lion_x;
    foot.y.val=game.lion_y-COORD_PER_SLB*27/20;
    foot.z.val=game.lion_z;
    int32_t cx,cy;
    if (front) {
        if (!map_to_screen(&foot,&cx,&cy)) return;
    } else {
        long px,py,b;
        if (!engine_project_point_margin(foot.x.val,foot.y.val,foot.z.val,MyScreenHeight,&px,&py,&b)) return;
        cx=px+local_state.engine_window_x;
        cy=py+local_state.engine_window_y;
    }
    const int size=max(12,(int)(2.55f*slab));
    cy-=size*.39f;
    if (cx+size/2<0 || cx-size/2>MyScreenWidth || cy+size<0 || cy-size>MyScreenHeight) return;
    lion_hit_x=cx;
    lion_hit_y=cy;
    lion_hit_size=size;
    if (!game.lion_scene && getenv("KFX_LION_SHOTS")) {
        static int frames;
        if (frames<6) LbMouseSetPosition(cx,cy);
        if (++frames==5) {
            JUSTLOG("Lion landmark at %d,%d span %d hover %d",cx,cy,size,(int)lion_rift_hover());
            RendererScheduleScreenshot("scrshots/lion-after.png",1);
        }
    }
    const unsigned long ms=LbTimerClock();
    char key[48];
    snprintf(key,sizeof(key),"%lu",ms/42);
    const int d=um_host_flat()?size:min(384,size);
    if (um_host_begin(&lion_gate,d,d*3/2,key)) {
        struct UiCanvas *c=&lion_gate.canvas;
        lion_cast_shadow(c,d*.5f,c->h*.5f,d,55);
        lion_tear(c,d*.5f,c->h*.5f,d,55,(ms%120000)*.001f);
        lion_scythe(c,d*.5f,c->h*.5f,d,55);
        um_host_painted(&lion_gate,ms);
    }
    if (!um_host_show_sized(&lion_gate,cx-size/2,cy-size*3/4,size,size*3/2))
        um_host_show(&lion_gate,cx-d/2,cy-d*3/4);
}

/* Offscreen layout probe. Exercise both actors, every subtitle and all
 * supported aspect ratios with the actual sprite anchors and font metrics. */
enum { LION_ZOOM=4750 };

static void lion_layout_test(void)
{
    static const int sizes[][2]={{640,400},{640,480},{800,600},{1024,768},{1280,720},
        {1280,800},{1280,1024},{1920,1080},{1920,1200},{2560,1080},{2560,1440},
        {3440,1440},{3840,2160},{2400,1080}};
    static unsigned next;
    if (next>=sizeof(sizes)/sizeof(*sizes)) return;
    int sw=sizes[next][0],sh=sizes[next++][1];
    const float ratio=um_host_flat()?1.f:min(1.f,960.f/sh);
    const int w=sw*ratio,h=sh*ratio;
    struct UiCanvas probe={0};
    if (!ui_canvas_size(&probe,w,h)) return;
    float slab=min(sw/40,sh/25)*((float)LION_ZOOM*COORD_PER_SLB/(16*131072.f))*ratio;
    float size=min(min(slab*2.55f,h*.5f),w*.409f);
    float y=.5f*h+slab*1.462f;
    for (unsigned i=0;i<sizeof(lion_script)/sizeof(*lion_script);i++) {
        const float t=lion_script[i].from+.94f;
        lion_deva(&probe,-1,.5f*w,y-size*.77f,size,t);
        lion_deva(&probe,1,.5f*w,y-size*.77f,size,t);
    }
    lion_actor(&probe,"HK_FALLEN",ANGLE_SOUTH,0,w*.5f,y,size*.00455f,1);
    int top=h,bottom=0,left=w,right=0;
    for (int j=0;j<h;j++) for (int i=0;i<w;i++) {
        if (probe.px[(j*w+i)*4+3]<100) continue;
        top=min(top,j); bottom=max(bottom,j);
        left=min(left,i); right=max(right,i);
    }
    JUSTLOG("Lion layout %dx%d %s: margins %d %d %d %d",sw,sh,
        left>0 && right<w-1 && top>h*.092f && bottom<h*.908f && bottom>top?"PASS":"FAIL",
        left,w-right-1,top-(int)(h*.092f),h-bottom-1-(int)(h*.092f));
    ui_canvas_free(&probe);
}

/* Play these through each viewer's local effect channel, independently
 * of frozen simulation turns and speech. No retrospective cues on join. */
static void lion_audio(unsigned long ms)
{
    static const struct { unsigned long at; const char *name; } cues[]={
        {6600, "LION_RIFT_OPEN"},
        {7860, "LION_RIFT_SWELL"},
        {48600, "LION_SCYTHE_FLIGHT"},
        {50050, "LION_SCYTHE_STRIKE"},
    };
    static unsigned next, next_line;
    static float duck_from, duck_until, depth, last_depth;
    static TbBool music, fading;
    if (!lion_said) {
        next=next_line=0;
        depth=duck_until=0;
        music=fading=false;
    }
    if (!music && ms>=2600 && ms<51400) {
        music=true;
        cutscene_music_begin("horned reaper.mp3",ms-2600);
    }
    /* Speech follows the subtitles on the local scene clock. Never queue
     * lines behind a paused turn or replay missed dialogue on a late join. */
    const float t=.001f*ms;
    while (next_line<sizeof(lion_script)/sizeof(*lion_script) && t>=lion_script[next_line].from) {
        const struct LionLine *line=&lion_script[next_line++];
        if (!line->voice || t-line->from>.20f || SoundDisabled || settings.mentor_volume<=0) continue;
        const char *file=prepare_file_fmtpath(FGrp_Main,"mods/lionheart/sound/%s.wav",line->voice);
        if (file && LbFileExists(file) && play_streamed_sample(file,settings.mentor_volume)) {
            last_depth=depth;
            duck_from=t;
            duck_until=line->to;
            SYNCLOG("Last Eclipse: voice %s at %lu ms",line->voice,ms);
        }
    }
    if (duck_until>0) {
        depth=last_depth+(1-last_depth)*lion_ease(duck_from,duck_from+.16f,t);
        depth*=1-lion_ease(duck_until,duck_until+1.8f,t);
        cutscene_music_gain(1-.64f*depth);
        if (t>=duck_until+1.8f) duck_until=0;
    }
    if (music && !fading && ms>=51400) {
        fading=true;
        cutscene_music_fade(ms<54000 ? 54000-ms : 0);
    }
    while (next<sizeof(cues)/sizeof(cues[0]) && ms>=cues[next].at) {
        const unsigned i=next++;
        if ((!lion_said && ms-cues[i].at>200) || ms-cues[i].at>750) continue;
        const SoundSmplTblID sample=get_sound_id(cues[i].name);
        if (sample>0) play_non_3d_sample(sample);
        SYNCLOG("Last Eclipse: %s sample %d at %lu ms",cues[i].name,(int)sample,ms);
    }
}

static void lion_show(void)
{
    unsigned long ms=lion_scene_ms();
    float t=.001f*ms;
    lion_audio(ms);
    if (!lion_said) {
        lion_said=true;
        if (ms<2300) {
            long played=play_speech_sample(SMsg_LevelWon);
            SYNCLOG("Last Eclipse: conquest speech %d started %ld",SMsg_LevelWon,played);
        }
        SYNCLOG("Last Eclipse: camera at %ld,%ld on turn %lu (+%lu ms)",(long)game.lion_x,
            (long)game.lion_y,(unsigned long)game.play_gameturn,ms);
    }
    set_pointer_graphic_none();
    const int sw=MyScreenWidth,sh=MyScreenHeight;
    TbGraphicsWindow old;
    store_engine_window(&old,1);
    const int saved_lens=lens_mode;
    local_state.engine_window_x=local_state.engine_window_y=0;
    local_state.engine_window_width=sw;
    local_state.engine_window_height=sh;
    /* Local viewers ease out of their own pose. Hide a long teleport or
       projection change under a dip to black instead of panning over fog. */
    const unsigned char view=get_local_view_type();
    struct Camera camera=view==PVT_MapScreen ? local_state.camera.current[CamIV_Isometric] : *get_local_active_camera();
    const int32_t target_y=game.lion_y-COORD_PER_SLB*2;
    const TbBool nearby=view!=PVT_MapScreen && (camera.view_mode==PVM_IsoStraightView ||
        camera.view_mode==PVM_IsoWibbleView) &&
        abs(camera.mappos.x.val-game.lion_x)<8*COORD_PER_SLB &&
        abs(camera.mappos.y.val-target_y)<8*COORD_PER_SLB;
    const TbBool restore=t>=54.2f;
    const TbBool throne=t>=3.6f && !restore;
    lens_mode=0;
    if (throne) {
        const float move=lion_ease(3.6f,6.55f,t);
        const int32_t zoom=nearby ? camera.zoom : 3100;
        camera.view_mode=PVM_IsoStraightView;
        camera.zoom=zoom+(int)roundf((LION_ZOOM-zoom)*move);
        const float left=nearby ? 1.f-move : 0.f;
        camera.mappos.x.val=game.lion_x+(int)roundf((camera.mappos.x.val-game.lion_x)*left);
        camera.mappos.y.val=target_y+(int)roundf((camera.mappos.y.val-target_y)*left);
        camera.mappos.z.val=game.lion_z+(int)roundf((camera.mappos.z.val-game.lion_z)*left);
        /* Local interpolation stores tilt modulo 2048 (1782 == -266).
           Take the short arc so the view never rotates below the floor. */
        const int tilt=((camera.rotation_angle_y-CAMERA_TILT_DEFAULT+1024)&ANGLE_MASK)-1024;
        const int roll=((camera.rotation_angle_z+1024)&ANGLE_MASK)-1024;
        const int yaw=((camera.rotation_angle_x+1024)&ANGLE_MASK)-1024;
        camera.rotation_angle_x=((int)roundf(yaw*left))&ANGLE_MASK;
        camera.rotation_angle_y=CAMERA_TILT_DEFAULT+(int)roundf(tilt*left);
        camera.rotation_angle_z=(int)roundf(roll*left);
    } else if (view==PVT_CreatureContrl || view==PVT_CreaturePasngr) {
        lens_mode=2;
    }

    if (!lens_mode && camera.view_mode==PVM_FrontView) draw_frontview_engine(&camera);
    else engine(get_my_player(),&camera);
    if (restore && !lens_mode && get_local_view_type()!=PVT_MapScreen) lion_landmark();
    const float ratio=um_host_flat()?1.f:min(1.f,960.f/sh);
    const int w=(int)(sw*ratio),h=(int)(sh*ratio);
    float x=sw*.5f,y=sh*.72f;
    const TbBool see_body=throne || (!restore && !lens_mode && camera.view_mode!=PVM_FrontView &&
        abs(camera.mappos.x.val-game.lion_x)<64*COORD_PER_SLB &&
        abs(camera.mappos.y.val-game.lion_y)<64*COORD_PER_SLB &&
        subtile_revealed(game.lion_x/COORD_PER_STL,game.lion_y/COORD_PER_STL,my_player_number));
    float slab=see_body?lion_project(&x,&y):0;
    x*=ratio; y*=ratio;
    const float size=min(min(slab*2.55f*ratio,h*.5f),w*.409f);
    char key[48];
    snprintf(key,sizeof(key),"%lu",ms/16);
    if (um_host_begin(&lion_film,w,h,key)) {
        struct UiCanvas *c=&lion_film.canvas;
        if (!restore) {
            const float cy=y-size*.77f;
            const float shade=lion_ease(2.6f,3.6f,t);
            if (shade>0) lion_box(c,0,0,w,h,UIC(10,6,24,(int)(76*shade)));
            if (size>0) {
                lion_cast_shadow(c,x,cy,size,t);
                lion_tear(c,x,cy,size,t,t);
                ui_glow_rrect(c,x-size*.14f,y-size*.035f,x+size*.14f,y+size*.045f,
                    size*.03f,size*.074f,UIC(5,2,11,214));
                lion_actor(c,"HK_FALLEN",ANGLE_SOUTH,0,x,y,size*.00455f,1);
                lion_deva(c,-1,x,cy,size,t);
                lion_deva(c,1,x,cy,size,t);
                lion_scythe(c,x,cy,size,t);
            }
            int bar=(int)(h*.092f*shade);
            lion_box(c,0,0,w,bar,UIC(0,0,0,255));
            lion_box(c,0,h-bar,w,bar,UIC(0,0,0,255));
        }
        float fade=lion_ease(51.4f,54.f,t)*(1-lion_ease(54.28f,55.5f,t));
        if (!nearby && t<4.3f)
            fade=lion_ease(2.92f,3.57f,t)*(1-lion_ease(3.63f,4.3f,t));
        if (fade>0) lion_box(c,0,0,w,h,UIC(0,0,0,(int)(255*fade)));
        um_host_painted(&lion_film,LbTimerClock());
    }
    if (!um_host_show_sized(&lion_film,0,0,sw,sh)) um_host_show(&lion_film,0,0);
    lens_mode=saved_lens;
    load_engine_window(&old);

    /* Test hook KFX_LION_SHOTS. Capture the composed game frame, not a
       separate mock-up. Times in ms, independent of the frozen turn. */
    if (getenv("KFX_LION_SHOTS")) {
        if (t>9 && !strcmp(getenv("KFX_LION_SHOTS"),"sweep")) lion_layout_test();
        static const unsigned long at[]={1500,3250,3650,4600,5100,5500,6500,7550,8520,11600,14100,16900,23000,34000,39700,46100,49240,49400,49650,49800,50055,50250,50500,50900,51200,53900,55100};
        static unsigned n;
        if (n<sizeof(at)/sizeof(*at) && ms>=at[n]) {
            char file[80];
            snprintf(file,sizeof(file),"scrshots/lion-%05lu.png",at[n++]);
            RendererScheduleScreenshot(file,1);
            JUSTLOG("Lion shot %s at %lu ms, body %d,%d slab %d size %d zoom %d",file,ms,(int)x,(int)y,(int)slab,(int)size,(int)camera.zoom);
        }
    }
}
