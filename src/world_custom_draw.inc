/** @file world_custom_draw.inc
 * Shared layout for the Classic and Molten world generation controls. */
static struct WrsR moved(struct WrsR r,float x,float y)
{
    return wrs_rect(r.x0-x,r.y0-y,r.x1-x,r.y1-y);
}
static void custom_text(struct UiCanvas *c,struct WrsR r,const char *s,int align,float px,UiColour ink)
{
    float w=r.x1-r.x0, h=r.y1-r.y0;
    if (!c) cgf_text(ink==UM_GOLD_HI ? 2 : ink==UM_DIM ? 3 : 1,r.x0,r.y0,w,h,align,px*1.35f,s);
    else ui_text_box(c,UiF_Body,ui_text_fit(UiF_Body,px,0,w,s),r.x0,r.y0,w,h,align,ink,0,!um_host_flat(),s);
}
static void custom_button(struct UiCanvas *c,const struct UmStyle *st,struct WrsR r,int state,const char *s)
{
    if (!c) cgf_button(r.x0,r.y0,r.x1,r.y1,state,(r.y1-r.y0)*0.58f,s);
    else um_button(c,st,r.x0,r.y0,r.x1,r.y1,UmB_Normal,state,16*ws.u,s);
}
static float mark=50;
static void advance_meter(void)
{
    static unsigned long last;
    const unsigned long now=LbTimerClock();
    const float target=world_difficulty_score();
    if (!last || now-last>400 || fabsf(target-mark)<0.12f) mark=target;
    else mark+=(target-mark)*(1-expf(-(float)(now-last)/85));
    last=now;
}
void world_difficulty_bar(struct UiCanvas *c,const struct UmStyle *st,float x,float y,float w,float h)
{
    const int n=world_difficulty_score(), band=min(4,n/20);
    const float pad=h*0.28f, span=w-2*pad, cy=y+0.74f*h;
    static const unsigned char rgb[5][3]={{117,202,120},{183,205,94},{250,195,79},{255,131,59},{249,81,60}};
    if (c) um_well(c,st,x,y,x+w,y+h,h*0.13f);
    else cgf_well(x,y,x+w,y+h,false,h/48);
    char line[144];
    snprintf(line,sizeof(line),"%s   %d / 100",world_text(danger_names[band]),n);
    custom_text(c,wrs_rect(x+pad,y,x+w*0.51f,y+h*0.55f),world_text("Estimated difficulty"),0,h*0.34f,UM_LIGHT);
    custom_text(c,wrs_rect(x+w*0.52f,y,x+w-pad,y+h*0.55f),line,2,h*0.34f,UM_GOLD_HI);
    for (int k=0;k<5;k++) {
        const float left=x+pad+span*k/5, right=x+pad+span*(k+1)/5-max(1,h*0.04f);
        const unsigned char *v=rgb[k];
        if (c) {
            UiColour col=UIC(v[0],v[1],v[2],255);
            ui_fill_rrect(c,left,cy-h*.095f,right,cy+h*.095f,h*.03f,col,UIC(v[0]*3/4,v[1]*3/4,v[2]*3/4,255),false);
        } else LbDrawBox(left,cy-h*.095f,right-left,max(2,(int)(h*.19f)),LbPaletteFindColour(frontend_palette,v[0]/4,v[1]/4,v[2]/4));
    }
    float px=x+pad+span*(ws.open ? mark : n)/100;
    for (int j=0;j<2;j++) {
        float a=h*(j ? .08f : .13f), b=h*(j ? .15f : .21f);
        if (c) {
            const int count=4;
            float p[]={px,cy-b,px+a,cy,px,cy+b,px-a,cy};
            ui_fill_path(c,p,&count,1,j ? UM_GOLD_HI : UIC(16,9,0,255));
        } else {
            TbPixel col=LbPaletteFindColour(frontend_palette,j?63:4,j?55:3,j?28:2);
            for (int i=-(int)b;i<=(int)b;i++) {
                int half=(int)(a*(1-abs(i)/b));
                LbDrawBox((int)px-half,(int)cy+i,2*half+1,1,col);
            }
        }
    }
}
void world_difficulty_hover(float x,float y,float w,float h)
{
    custom.meter=wrs_rect(x,y,x+w,y+h);
}
static void custom_controls(int id,struct WrsR R,struct WrsCtl *k)
{
    float u=ws.u, w=R.x1-R.x0;
    k->c.x0=R.x0+w*(id==WoGemMode ? .35f : .44f);
    k->track.x0=k->c.x0+12*u;
    k->value.x0=k->c.x1-82*u;
    k->track.x1=k->value.x0-18*u;
    k->box=k->value;
    if (id==WoGemMode) {
        float dx=(k->c.x1-k->c.x0)/10;
        k->drop=wrs_rect(k->c.x0,k->c.y0,k->c.x0+3.1f*dx,k->c.y1);
        k->left=wrs_rect(k->c.x0+5.3f*dx,k->c.y0,k->c.x0+6.6f*dx,k->c.y1);
        k->right=wrs_rect(k->c.x1-1.3f*dx,k->c.y0,k->c.x1,k->c.y1);
    }
    if (id==WoHome || id==WoSingle) {
        k->left.x0=k->c.x0; k->left.x1=k->c.x0+36*u; k->mid.x0=k->left.x1;
    }
}
static void custom_hit_row(int r,struct WrsR R,struct WrsCtl *k)
{
    const int id=ws.rows[r].id;
    if (id>=WoCount) {
        if (id!=CaEndless) wrs_hit_add(wrs_rect(R.x0+4*ws.u,k->c.y0,R.x1-4*ws.u,k->c.y1),WH_Action,r,id);
    } else if (id==WoGemMode) {
        wrs_hit_add(k->drop,WH_Drop,r,0);
        if (setting(id)) {
            wrs_hit_add(k->left,WH_Box,r,WoFirst);
            wrs_hit_add(k->right,WH_Box,r,WoLast);
        }
    } else if (id==WoSingle || id==WoHome) {
        wrs_hit_add(k->left,WH_Left,r,-1);
        wrs_hit_add(k->right,WH_Right,r,1);
        wrs_hit_add(k->mid,WH_Value,r,1);
    } else {
        if (is_percent(id)) wrs_hit_add(wrs_rect(k->c.x0,k->c.y0,k->value.x0-4*ws.u,k->c.y1),WH_Track,r,0);
        wrs_hit_add(k->box,WH_Box,r,id);
    }
}
/* Preset slots are choices. Keep file and clipboard actions in their own
 * rows below the grid, outside the scrolling list of world types. */
static void custom_presets_layout(void)
{
    const float x=ws.list.x0, width=ws.done.x1-x, gap=12*ws.u;
    const float step=(ws.list.y1-ws.list.y0)/8;
    for (int row=0;row<6;row++) {
        const int count=row==4 ? 3 : 2;
        const int first=row<4 ? CaSlot+row*2 : row==4 ? CaSave : CaCopy;
        const float dx=(width+gap)/count;
        const float y=ws.list.y0+step*(row+1+(row>=4 ? .55f : 0));
        for (int i=0;i<count;i++)
            wrs_hit_add(wrs_rect(x+i*dx,y,x+(i+1)*dx-gap,y+step*.80f),WH_Action,-1,first+i);
    }
}
static void custom_footer(void)
{
    const float u=ws.u;
    custom.meter=wrs_rect(ws.list.x0,ws.list.y1+6*u,ws.win.x1-22*u,ws.reset.y0-10*u);
    wrs_hit_add(custom.meter,WH_Meter,-1,0);
    if (!is_custom()) return;
    const float x=ws.reset.x1+6*u, w=(ws.done.x0-x)/3;
    const int a[3]={ws.page==WrsP_Types ? CaRandom : CaPresets,CaPreview,CaCancel};
    for (int i=0;i<3;i++)
        wrs_hit_add(wrs_rect(x+i*w,ws.reset.y0,x+(i+1)*w-6*u,ws.done.y1),WH_Action,-1,a[i]);
}
static const char *action_label(int id)
{
    if (id>=CaTypes) return world_text(custom_types[id-CaTypes]);
    switch (id) {
    case CaCircles: return world_text("Circle Width");
    case CaPresets: return world_text("Presets");
    case CaPreview: return world_text(ws.page==WrsP_Map ? "Back" : "Preview");
    case CaCancel: return world_text("Cancel");
    case CaName: return world_text("Rename");
    case CaRandom: return world_text("Random");
    case CaSave: return world_text("Save");
    case CaLoad: return world_text("Load");
    case CaCopy: return world_text("Export");
    case CaPaste: return world_text("Import");
    case CaBiomes: return world_text("Biomes");
    case CaSites: return world_text("Structures");
    case CaOre: return world_text("Resources");
    case CaRings: return world_text("Circles");
    case CaSeed: return world_text("Random");
    case CaZoomIn: return "+";
    case CaZoomOut: return "-";
    case CaEast: return ">";
    case CaWest: return "<";
    case CaNorth: return "^";
    case CaSouth: return "v";
    default: return "";
    }
}
static void custom_box(struct UiCanvas *c,const struct UmStyle *st,struct WrsR b,int id,TbBool enabled)
{
    char buf[64];
    const int v=enabled ? setting(id) : wg_range(id).def;
    const TbBool editing=ws.typing==CUSTOM_EDIT+id;
    if (editing) snprintf(buf,sizeof(buf),"%s|",ws.typed);
    else if (is_percent(id)) snprintf(buf,sizeof(buf),"%d%%",v);
    else if (id==WoDungeon || (id==WoTreasury && v)) {
        int side=id==WoDungeon ? v*2+1 : v;
        snprintf(buf,sizeof(buf),"%dx%d",side,side);
    } else if (id==WoPortalDist && !v) snprintf(buf,sizeof(buf),"%d-14",setting(WoDungeon)+5);
    else snprintf(buf,sizeof(buf),"%d",v);
    if (c) {
        um_well(c,st,b.x0,b.y0,b.x1,b.y1,5*ws.u);
        if (editing) ui_stroke_rrect(c,b.x0,b.y0,b.x1,b.y1,5*ws.u,1,UM_GOLD_HI);
    } else cgf_well(b.x0,b.y0,b.x1,b.y1,editing,ws.u);
    if (!enabled && !c) {
        const unsigned char previous=RendererGetDrawColour();
        RendererSetDrawColour(LbPaletteFindColour(frontend_palette,35,35,35));
        snprintf(buf,sizeof(buf),"%c%d%c",DKChr_Modifier_OneColor,v,DKChr_Modifier_OneColor);
        custom_text(NULL,b,buf,1,17*ws.u,UM_LIGHT);
        RendererSetDrawColour(previous);
    } else custom_text(c,b,buf,1,17*ws.u,!enabled ? UIC(145,145,145,255) :
        editing || v!=wg_range(id).def ? UM_GOLD_HI : UM_LIGHT);
}
static void custom_row(struct UiCanvas *c,const struct UmStyle *st,int r,struct WrsR R,struct WrsCtl k,int mx,int my)
{
    const int id=ws.rows[r].id;
    const float u=ws.u;
    char buf[240];
    if (id==CaEndless) {
        snprintf(buf,sizeof(buf),"%s 9      %d +",world_text("Circle"),wg_circle_end(draft_options(),8));
        custom_text(c,R,buf,1,17*u,UM_GOLD_HI);
        return;
    }
    if (id>=WoCount) {
        const char *s=action_label(id);
        if (id==CaCircles) {
            snprintf(buf,sizeof(buf),"%s   %s",custom.expanded ? "-" : "+",s);
            s=buf;
        }
        custom_button(c,st,wrs_rect(R.x0+4*u,k.c.y0,R.x1-4*u,k.c.y1),
            id>=CaTypes && preset_index()==id-CaTypes ? UmS_Down : wrs_state(WH_Action,r,id,mx,my),s);
        return;
    }
    const int v=setting(id);
    if (id>=WoCircle) {
        const int circle=id-WoCircle+1, start=wg_circle_end(draft_options(),circle-1),end=wg_circle_end(draft_options(),circle);
        char slabs[72];
        snprintf(slabs,sizeof(slabs),world_text("%lu slabs"),(unsigned long)(end-start));
        snprintf(buf,sizeof(buf),"%s %d   %s   (%d-%d)",world_text("Circle"),circle,slabs,start,end-1);
    } else snprintf(buf,sizeof(buf),"%s",world_text(custom_labels[id]));
    custom_text(c,wrs_rect(R.x0+10*u,R.y0,k.c.x0-6*u,R.y1),buf,0,18*u,UM_LIGHT);
    if (id==WoGemMode) {
        snprintf(buf,sizeof(buf),"%s  v",world_text(gem_choices[v]));
        custom_button(c,st,k.drop,wrs_state(WH_Drop,r,0,mx,my),buf);
        custom_text(c,wrs_rect(k.drop.x1+3*u,R.y0,k.left.x0-3*u,R.y1),world_text("Starting"),1,15*u,UM_LIGHT);
        snprintf(buf,sizeof(buf),"- %s",world_text("End"));
        custom_text(c,wrs_rect(k.left.x1+3*u,R.y0,k.right.x0-3*u,R.y1),buf,1,15*u,UM_LIGHT);
        custom_box(c,st,k.left,WoFirst,v);
        custom_box(c,st,k.right,WoLast,v);
    } else if (id==WoHome || id==WoSingle) {
        if (c) {
            wrs_arrow(c,&k.left,-1,wrs_state(WH_Left,r,-1,mx,my),st->flat);
            wrs_arrow(c,&k.right,1,wrs_state(WH_Right,r,1,mx,my),st->flat);
        } else {
            cgf_arrow(k.left.x0,k.left.y0,k.left.x1,k.left.y1,-1,wrs_state(WH_Left,r,-1,mx,my),u);
            cgf_arrow(k.right.x0,k.right.y0,k.right.x1,k.right.y1,1,wrs_state(WH_Right,r,1,mx,my),u);
        }
        custom_text(c,k.mid,world_text(v ? custom_labels[WoBiome+v-1] : "Default"),1,17*u,UM_GOLD_HI);
    } else {
        if (is_percent(id)) {
            struct WgRange range=wg_range(id);
            int state=wrs_state(WH_Track,r,0,mx,my);
            if (c) wrs_slider(c,st,&k,range.high-range.low+1,range.def-range.low,v-range.low,state);
            else {
                const float cy=(R.y0+R.y1)/2, span=k.track.x1-k.track.x0;
                cgf_slider(k.track.x0,k.track.x1,cy,k.c.y1-k.c.y0,(float)(v-range.low)/(range.high-range.low),state!=UmS_Normal,u);
                LbDrawBox(k.track.x0+span*(range.def-range.low)/(range.high-range.low),cy+9*u,max(1,(int)(2*u)),max(2,(int)(8*u)),LbPaletteFindColour(frontend_palette,63,50,18));
            }
        }
        custom_box(c,st,k.box,id,true);
    }
}
static void custom_paint_map(struct UiCanvas *c,const struct UmStyle *st,float ox,float oy,int mx,int my);
static void custom_presets_heading(struct UiCanvas *c,const struct UmStyle *st,float ox,float oy)
{
    const float step=(ws.list.y1-ws.list.y0)/8;
    const float left=ws.list.x0-ox,right=ws.done.x1-ox,top=ws.list.y0-oy;
    const float mid=(left+right)*.5f;
    custom_text(c,wrs_rect(left,top,mid,top+.8f*step),world_type_label(),0,18*ws.u,UM_LIGHT);
    char status[160];
    if (custom.last_action)
        snprintf(status,sizeof(status),"%s   /   %s",action_label(custom.last_action),
            custom.succeeded ? world_text("Done") : world_text("Failed"));
    else snprintf(status,sizeof(status),"%s %d",world_text("Preset"),custom.slot+1);
    custom_text(c,wrs_rect(mid,top,right,top+.8f*step),status,2,18*ws.u,UM_GOLD_HI);
    const float line=top+5.17f*step;
    if (c) um_rule(c,st,left,line,right);
    else LbDrawBox(left,line,right-left,max(1,(int)ws.u),LbPaletteFindColour(frontend_palette,32,23,10));
}
static void custom_paint_footer(struct UiCanvas *c,const struct UmStyle *st,float ox,float oy,int mx,int my)
{
    struct WrsR m=moved(custom.meter,ox,oy);
    world_difficulty_bar(c,st,m.x0,m.y0,m.x1-m.x0,m.y1-m.y0);
    if (!is_custom()) return;
    if (ws.page==WrsP_Map) custom_paint_map(c,st,ox,oy,mx,my);
    if (ws.page==WrsP_Types && ws.tab[ws.page]==PresetsTab) custom_presets_heading(c,st,ox,oy);
    for (int hit=0;hit<ws.nhit;hit++) {
        const struct WrsHit *h=&ws.hit[hit];
        if (h->kind==WH_Action && h->row==-1) {
            int state=wrs_state(WH_Action,-1,h->arg,mx,my);
            if (h->arg>=CaBiomes && h->arg<=CaRings && (custom.layer & (1<<(h->arg-CaBiomes)))) state=UmS_Down;
            const char *label=action_label(h->arg);
            char slot[160];
            if (h->arg>=CaSlot && h->arg<CaSave) {
                const int i=h->arg-CaSlot;
                const TbBool editing=i==custom.slot && ws.typing==CUSTOM_EDIT+CaName;
                const char *name=editing ? ws.typed : custom.names[i];
                if (!editing && !name[0] && !custom.occupied[i]) name=world_text("Empty slot");
                snprintf(slot,sizeof(slot),"%s %d   %s%s",world_text("Preset"),i+1,name,editing ? "|" : "");
                if (i==custom.slot) state=UmS_Down;
                label=slot;
            }
            custom_button(c,st,moved(h->r,ox,oy),state,label);
        }
    }
}
