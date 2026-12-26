/** World setup actions. Files and clipboard data contain generation settings
 * only. A preset never changes the seed, faction, rules or player identity. */
static const char *custom_path(int slot)
{
    char file[40];
    snprintf(file,sizeof(file),"world-preset-%d.txt",slot+1);
    return prepare_file_path(FGrp_Save,file);
}
static void custom_read_slots(void)
{
    for (int i=0;i<CUSTOM_SLOTS;i++) {
        char *name=custom.names[i];
        FILE *fp=fopen(custom_path(i),"rb");
        name[0]=0;
        custom.occupied[i]=fp!=NULL;
        if (fp) {
            if (fgets(name,sizeof(custom.names[i]),fp)) name[strcspn(name,"\r\n")]=0;
            fclose(fp);
        }
    }
    custom.slots_read=true;
    custom.change++;
}
static void custom_edit_name(void)
{
    char text[128];
    size_t len=strlen(ws.typed);
    if (LbGetTextInput(text,sizeof(text))>0) {
        if (!strpbrk(text,"\r\n") && len+strlen(text)<sizeof(ws.typed)) strcpy(ws.typed+len,text);
    } else if (len && (lbInkey==KC_BACK || lbInkey==KC_DELETE)) {
        do {len--;} while (len && ((unsigned char)ws.typed[len]&192)==128);
        ws.typed[len]=0;
    }
    lbInkey=KC_UNASSIGNED;
}
static TbBool custom_import(const char *s)
{
    struct WorldGameRules r;
    if (!s || strlen(s)!=2+2*sizeof(r) || !world_game_rules_from_text(s,&r)) return false;
    struct WgOptions o={0};
    for (int i=0;i<WoCount;i++) wg_set(&o,i,wg_value(&r.generation,i));
    if (memcmp(&o,&r.generation,sizeof(o))) return false;
    *draft_options()=o;
    return true;
}
static TbBool custom_transfer(int action)
{
    char text[2*sizeof(struct WorldGameRules)+8];
    struct WorldGameRules r={0};
    r.generation=*draft_options();
    world_game_rules_to_text(&r,text,sizeof(text));
    if (action==CaCopy) return SDL_SetClipboardText(text);
    if (action==CaPaste) {
        char *s=SDL_GetClipboardText();
        TbBool ok=custom_import(s);
        SDL_free(s);
        return ok;
    }
    FILE *fp=fopen(custom_path(custom.slot),action==CaSave ? "wb" : "rb");
    if (!fp) return false;
    TbBool ok;
    if (action==CaSave) ok=fprintf(fp,"%s\n%s",custom.names[custom.slot],text)>0;
    else {
        char name[64];
        ok=fgets(name,sizeof(name),fp) && fgets(text,sizeof(text),fp) && custom_import(text);
        if (ok) custom_read_slots();
    }
    return !fclose(fp) && ok;
}
static void custom_map_close(void)
{
    wg_world_destroy(custom.preview);
    custom.preview=NULL;
    custom.drawn=0;
}
static void custom_cancel(void)
{
    wrs_typing_done(false);
    *draft_options()=custom.before;
    front_main_seed_draft(custom.old_seed,true);
    world_rules_screen_close();
}
void world_customize_open(TbBool types)
{
    world_rules_screen_open();
    custom.before=*draft_options();
    front_main_seed_draft(custom.old_seed,false);
    custom.slots_read=false;
    custom.expanded=false;
    custom.map_x=custom.map_y=0;
    custom.layer=7;
    custom.zoom=2;
    ws.tab[WrsP_Custom]=0;
    wrs_go(types ? WrsP_Types : WrsP_Custom,WorldTypesTab);
}
static void custom_click(const struct WrsHit *h)
{
    const int id=h->row>=0 ? ws.rows[h->row].id : -1;
    const int a=h->arg;
    custom.last_action=0;
    custom.change++;
    if (h->kind==WH_Box || (h->kind==WH_Action && a==CaName)) {
        if (ws.typing==CUSTOM_EDIT+a) return;
        ws.typing=CUSTOM_EDIT+a;
        ws.typed[0]=0;
        if (a==CaName) LbStartTextInput();
        else LbStartNumberInput();
        lbInkey=KC_UNASSIGNED;
    } else if (h->kind==WH_Drop) ws.drop_row=ws.drop_row<0 ? h->row : -1;
    else if (h->kind==WH_DropItem) {
        custom_set(WoGemMode,a);
        ws.drop_row=-1;
    } else if (h->kind==WH_Left || h->kind==WH_Right || h->kind==WH_Value)
        custom_set(id,(setting(id)+a+WgB_COUNT+1)%(WgB_COUNT+1));
    else if (h->kind==WH_Action) {
        if (a>=CaTypes && a<CaTypes+10) {
            custom_preset(draft_options(),a-CaTypes);
            wrs_go(WrsP_Custom,ws.tab[WrsP_Custom]);
        } else if (a==CaCancel) custom_cancel();
        else if (a==CaCircles) {
            custom.expanded=!custom.expanded;
            if (custom.expanded) *wrs_first()=h->row;
        } else if (a==CaPresets) {
            custom_map_close();
            wrs_go(WrsP_Types,PresetsTab);
        } else if (a==CaPreview) {
            if (ws.page==WrsP_Map) wrs_back();
            else {custom.previous=ws.page; wrs_go(WrsP_Map,0);}
        } else if (a>=CaSlot && a<CaSave) {
            custom.slot=a-CaSlot;
        } else if (a==CaSave || a==CaLoad || a==CaCopy || a==CaPaste) {
            custom.last_action=a;
            custom.succeeded=custom_transfer(a);
            if (custom.succeeded && a==CaSave) custom.occupied[custom.slot]=true;
            if (custom.succeeded && (a==CaLoad || a==CaPaste))
                wrs_go(WrsP_Custom,ws.tab[WrsP_Custom]);
        } else if (a==CaRandom) {
            uint32_t seed=LbTimerClock();
            custom_preset(draft_options(),0);
            for (int j=0;j<WoCount;j++)
                if (is_percent(j)) {
                    seed=seed*1664525u+1013904223u;
                    custom_set(j,25+5*((seed>>16)%41));
                }
            wrs_go(WrsP_Custom,0);
        } else if (ws.page==WrsP_Map) {
            if (a>=CaBiomes && a<=CaRings) custom.layer^=1<<(a-CaBiomes);
            if (a==CaZoomIn) custom.zoom=max(1,custom.zoom/2);
            if (a==CaZoomOut) custom.zoom=min(8,custom.zoom*2);
            if (a==CaSeed) front_main_preview_seed(true);
            custom.map_x+=48*custom.zoom*((a==CaEast)-(a==CaWest));
            custom.map_y+=48*custom.zoom*((a==CaSouth)-(a==CaNorth));
            custom_map_close();
        }
    }
}

/* Preview is incremental. Generate the real chunks in a private world, and
 * preserve ore and sites when reducing a block of slabs to one pixel. */
static float map_side(void)
{
    return floorf(fminf(ws.list.y1-ws.list.y0, (ws.list.x1-ws.list.x0)*.65f));
}
static void custom_map_layout(void)
{
    float left=ws.list.x0+map_side()+12*ws.u;
    float w=ws.list.x1-left, dy=(ws.list.y1-ws.list.y0)/10;
    static const int buttons[]={CaSeed,CaBiomes,CaOre,CaSites,CaRings,CaZoomIn,CaZoomOut,CaWest,CaEast,CaNorth,CaSouth};
    for (int i=0;i<11;i++) {
        float y=ws.list.y0+dy*(i<5 ? 2+i : 7+(i-5)/2);
        float x=left+(i>=5 && !(i%2) ? w/2 : 0);
        wrs_hit_add(wrs_rect(x,y,x+(i<5 ? w : w/2)-4*ws.u,y+.9f*dy),WH_Action,-1,buttons[i]);
    }
}
static void custom_preview_step(void)
{
    if (!custom.preview) {
        custom.seed=front_main_preview_seed(false);
        custom.preview=wg_world_custom(custom.seed,WG_GENERATOR_LATEST,draft_options());
        memset(custom.pixels,0,sizeof(custom.pixels));
        if (!custom.preview) return;
    }
    int z=custom.zoom, n=8*z;
    unsigned long now=LbTimerClock();
    for (int i=0;i<64 && custom.drawn<n*n;i++) {
        int cx=custom.drawn%n,cy=custom.drawn/n;
        int wx=cx-n/2+custom.map_x/16,wy=cy-n/2+custom.map_y/16;
        struct WgChunk chunk;
        custom.drawn++;
        if (wg_generate_chunk(custom.preview,wx,wy,&chunk)) continue;
        for (int j=0;j<256;j++) {
            int x=j%16,y=j/16,s=chunk.slabs[j];
            int k=(cy*16+y)/z*128+(cx*16+x)/z;
            unsigned char v=(custom.layer&1) ? 1+chunk.biomes[j] : 1;
            if (s==WgS_Rock) v=15;
            if (s==WgS_Water) v=16;
            if (s==WgS_Lava) v=17;
            if ((custom.layer&2) && (s==WgS_Gold || s==WgS_DenseGold || s==WgS_Gems)) v=s==WgS_Gems ? 19 : 18;
            if ((custom.layer&4) && s>=WgS_Portal && s<=WgS_Library) v=s==WgS_Heart ? 21 : 20;
            if ((custom.layer&8) && !(j%z) && !(y%z)) {
                double dist=hypot(wx*16+x-8,wy*16+y-8);
                if (wg_circle(draft_options(),dist)!=wg_circle(draft_options(),dist+z)) v=22;
            }
            if (custom.pixels[k]<18 || v>custom.pixels[k]) custom.pixels[k]=v;
        }
        if (LbTimerClock()-now>=9) break;
    }
}
static void custom_paint_map(struct UiCanvas *c,const struct UmStyle *st,float ox,float oy,int mx,int my)
{
    static const unsigned char rgb[][3]={{25,18,15},{126,85,52},{85,84,89},{115,46,38},{51,100,110},{150,184,201},
        {183,134,80},{101,71,143},{111,102,89},{153,49,25},{30,69,140},{140,62,21},{46,111,158},{88,83,72},
        {45,86,50},{49,44,43},{31,117,188},{224,64,12},{255,202,42},{51,255,232},{245,232,181},{255,68,117},{255,255,255}};
    const struct WrsR area=moved(ws.list,ox,oy);
    float step=map_side()/128,dy=(area.y1-area.y0)/10;
    TbPixel pal[23];
    if (!c) for (int i=0;i<23;i++) pal[i]=LbPaletteFindColour(frontend_palette,rgb[i][0]/4,rgb[i][1]/4,rgb[i][2]/4);
    for (int y=0;y<128;y++) for (int x=0;x<128;) {
        int v=custom.pixels[y*128+x],end=x+1;
        while (end<128 && custom.pixels[y*128+end]==v) end++;
        int x0=(int)(area.x0+x*step),y0=(int)(area.y0+y*step),x1=(int)(area.x0+end*step),y1=(int)(area.y0+(y+1)*step);
        if (c) {
            UiColour ink=UIC(rgb[v][0],rgb[v][1],rgb[v][2],255);
            ui_fill_rrect(c,x0,y0,x1,y1,0,ink,ink,false);
        } else LbDrawBox(x0,y0,x1-x0,y1-y0,pal[v]);
        x=end;
    }
    char line[128];
    float x=area.x0+map_side()+12*ws.u;
    snprintf(line,sizeof(line),"%s   %lu",world_text("Seed"),custom.seed);
    custom_text(c,wrs_rect(x,area.y0,area.x1,area.y0+dy),line,1,19*ws.u,UM_GOLD_HI);
    snprintf(line,sizeof(line),"%d, %d   /   %dx%d   %d%%",custom.map_x,custom.map_y,128*custom.zoom,128*custom.zoom,
        custom.drawn*100/(64*custom.zoom*custom.zoom));
    custom_text(c,wrs_rect(x,area.y0+dy,area.x1,area.y0+2*dy),line,1,16*ws.u,UM_LIGHT);
}
