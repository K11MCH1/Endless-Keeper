/** @file player_portrait_screen.inc
 * The portrait in the menu, identity column and crop dialog. Each has its own
 * small surface so GIF playback never invalidates the statistics panel.
 */
enum PortraitAction {
    PeUpload = 30, PeEdit, PeApply, PeCancel, PeRotate, PeMirror, PeReset,
    PeReduce, PeEnlarge, PeSlide, PeDrag, PeFirst = 50, PeLimit = PeFirst+PortraitCreatures
};
enum { PeWidth = 456, PeHeight = 492 };
static struct {
    TbBool open;
    struct Portrait *draft;
    struct GmR hit[PeLimit];
    const char *error;
    float x, y, u, start_x, start_y, orig_x, orig_y;
    int hot, drag;
    unsigned revision;
} pe;
static struct UmHost pe_menu = {.name="profile_menu",.slot=UmSl_BossTip,.gen=0x65000000};
static struct UmHost pe_card = {.name="profile_card",.slot=UmSl_GameMenuTip,.gen=0x66000000};
static struct UmHost pe_dialog = {.name="portrait_editor",.slot=UmSl_Edit,.gen=0x67000000};
static unsigned portrait_revision;

/* The native dialog can return on another thread, even after a lobby starts.
 * Only the game thread touches the draft, screen state and saved file. */
static struct {
    SDL_AtomicInt status;
    TbBool abandoned;
    char *path;
} picker;
enum { PickIdle, PickBusy, PickReady, PickError };

static void SDLCALL pe_selected(void *unused, const char *const *files, int filter)
{
    picker.path = files && *files ? SDL_strdup(*files) : NULL;
    SDL_SetAtomicInt(&picker.status,files && (!*files || picker.path) ? PickReady : PickError);
}

static void pe_browse(void)
{
    static const SDL_DialogFileFilter formats[] = {{"JPG, JPEG, PNG, GIF","jpg;jpeg;png;gif"}};
    if (SDL_GetAtomicInt(&picker.status) != PickIdle) return;
    picker.abandoned = false;
    SDL_SetAtomicInt(&picker.status,PickBusy);
    const char *test = getenv("KFX_PORTRAIT_TEST");
    if (test && getenv("KFX_WORLD_MENU")) {
        const char *files[] = { *test ? test : NULL, NULL };
        pe_selected(NULL,files,0);
        return;
    }
    const char *dir = SDL_GetUserFolder(SDL_FOLDER_DOCUMENTS);
    SDL_PathInfo info;
    char *root = NULL;
    if (!dir || !SDL_GetPathInfo(dir,&info) || info.type != SDL_PATHTYPE_DIRECTORY) {
        root = SDL_GetCurrentDirectory(); /* The game data root can differ from the x64 executable's directory. */
        dir = root ? root : SDL_GetBasePath();
    }
    SDL_ShowOpenFileDialog(pe_selected,NULL,SDL_GetKeyboardFocus(),formats,1,dir,false);
    SDL_free(root);
}

static void pe_finish(void)
{
    picker.abandoned = true;
    portrait_release(pe.draft);
    memset(&pe,0,sizeof(pe));
    um_host_forget(&pe_dialog);
}

static void pe_begin_edit(struct Portrait *draft)
{
    if (!draft) { pe.error = "Cannot open image"; return; }
    portrait_release(pe.draft);
    pe.draft = draft;
    pe.drag = 0;
    pe.error = NULL;
    ++pe.revision;
}

static void pe_poll(void)
{
    const int state = SDL_GetAtomicInt(&picker.status);
    if (state < PickReady) return;
    if (pe.open && !picker.abandoned) {
        if (state == PickError) pe.error = "Cannot open image";
        else if (picker.path) pe_begin_edit(portrait_open(picker.path));
        ++pe.revision;
    }
    SDL_free(picker.path);
    picker.path = NULL;
    SDL_SetAtomicInt(&picker.status,PickIdle);
}

static void pe_adjust_zoom(float value)
{
    struct PortraitCrop *crop = portrait_crop(pe.draft);
    const float factor = fmaxf(1,fminf(5,value))/crop->zoom;
    crop->x *= factor;
    crop->y *= factor;
    crop->zoom *= factor;
    portrait_clamp(pe.draft);
    ++pe.revision;
}

static void pe_act(int id)
{
    if (SDL_GetAtomicInt(&picker.status) != PickIdle) return;
    pe.error = NULL;
    ++pe.revision;
    if (id == PeCancel) {
        if (!pe.draft) { pe_finish(); return; }
        portrait_release(pe.draft);
        pe.draft = NULL;
        pe.drag = 0;
    } else if (!pe.draft) {
        if (id >= PeFirst && id < PeLimit) pe_begin_edit(portrait_creature(id-PeFirst));
        if (id == PeUpload) pe_browse();
        if (id == PeEdit) pe_begin_edit(portrait_copy_current());
    } else if (id == PeApply) {
        if (!portrait_apply(pe.draft)) { pe.error = "Cannot save portrait"; return; }
        pe.draft = NULL;
        ++portrait_revision;
        player_card_changed();
        pe_finish();
    } else {
        struct PortraitCrop *crop = portrait_crop(pe.draft);
        if (id == PeRotate) {
            float x = crop->x;
            crop->x = -crop->y;
            crop->y = x;
            crop->turns = (crop->turns+(crop->mirror ? 3 : 1))%4;
        } else if (id == PeMirror) {
            crop->mirror = !crop->mirror;
            crop->x = -crop->x;
        } else if (id == PeReset) {
            *crop = (struct PortraitCrop){.zoom=1};
        } else if (id == PeReduce || id == PeEnlarge) {
            pe_adjust_zoom(crop->zoom+(id == PeReduce ? -.2f : .2f));
        }
        portrait_clamp(pe.draft);
    }
}

static int pe_hit(float x, float y)
{
    for (int i = PeUpload; i < PeLimit; ++i)
        if (gm_in(&pe.hit[i],x,y)) return i;
    return 0;
}

static void pe_input(void)
{
    const float x = GetMouseX(), y = GetMouseY();
    const int hit = pe_hit(x,y);
    if (lbKeyOn[KC_ESCAPE] || right_button_clicked) pe_act(PeCancel);
    else if (left_button_clicked && hit) {
        if (pe.draft && (hit == PeSlide || hit == PeDrag)) {
            pe.drag = hit;
            pe.start_x = x;
            pe.start_y = y;
            pe.orig_x = portrait_crop(pe.draft)->x;
            pe.orig_y = portrait_crop(pe.draft)->y;
        } else {
            do_sound_menu_click();
            pe_act(hit);
        }
    }
    if (!pe.draft) return;
    struct PortraitCrop *crop = portrait_crop(pe.draft);
    if (pe.drag == PeSlide) {
        const struct GmR *r = &pe.hit[PeSlide];
        pe_adjust_zoom(1+4*(x-r->x0)/(r->x1-r->x0));
    } else if (pe.drag == PeDrag) {
        const float span = pe.hit[PeDrag].x1-pe.hit[PeDrag].x0;
        crop->x = pe.orig_x+(x-pe.start_x)/span;
        crop->y = pe.orig_y+(y-pe.start_y)/span;
        portrait_clamp(pe.draft);
        ++pe.revision;
    } else if (wheel_scrolled_up || wheel_scrolled_down) {
        pe_adjust_zoom(crop->zoom+(wheel_scrolled_up ? .15f : -.15f));
    }
    if (!lbDisplay.MLeftButton || left_button_released) pe.drag = 0;
}

static void pe_test_click(int id)
{
    if (id < PeUpload || id >= PeLimit) return;
    struct GmR r = pe.hit[id];
    int hit = pe_hit((r.x0+r.x1)*.5f,(r.y0+r.y1)*.5f);
    SYNCLOG("Portrait: action %d hit %d, editing %d, error %d",id,hit,pe.draft != NULL,pe.error != NULL);
    if (hit != id) return;
    if (id == PeSlide || id == PeDrag) {
        int x = (int)((r.x0+r.x1)*.5f), y = (int)((r.y0+r.y1)*.5f);
        LbMouseSetPositionInitial(x/max(1,pixel_size),y/max(1,pixel_size));
        left_button_clicked = 1;
        pe_input();
        left_button_clicked = 0;
        if (id == PeDrag) {
            pe.drag = PeDrag;
            LbMouseSetPositionInitial((x+(int)((r.x1-r.x0)*.2f))/max(1,pixel_size),y/max(1,pixel_size));
            pe_input();
        }
        pe.drag = 0;
    } else pe_act(id);
}

static void pe_text(struct UiCanvas *c, float u, float x, float y, float w, float h,
                    int font, float px, UiColour col, const char *label)
{
    ui_text_box(c,font,ui_text_fit(font,px*u,0,w*u,label),x*u,y*u,w*u,h*u,1,col,0,true,label);
}

/* The same crop is used in the preview, on the main menu and in both styles. */
static void pe_face(struct UiCanvas *c, const struct Portrait *p, int frame, float x, float y, float size,
                    TbBool hot, TbBool preview)
{
    const int side = max(1,(int)size);
    const float radius = side*.5f;
    UiColour rim = hot ? UM_GOLD_HI : UM_GOLD;
    if (hot) ui_glow_rrect(c,x,y,x+side,y+side,radius,side*.07f,UIC(253,154,36,170));
    ui_fill_rrect(c,x,y,x+side,y+side,preview ? 4 : radius,UIC(88,37,12,255),UIC(25,9,2,255),false);
    if (p) {
        uint8_t *pixels = malloc((size_t)side*side*4);
        if (pixels) {
            portrait_pixels(p,frame,pixels,side);
            if (preview) {
                for (int j = 0; j < side; ++j)
                    for (int i = 0; i < side; ++i) {
                        float dx = i+.5f-radius, dy = j+.5f-radius;
                        if (dx*dx+dy*dy > radius*radius) {
                            uint8_t *a = pixels+4*(j*side+i);
                            for (int k = 0; k < 3; ++k) a[k] /= 3;
                        }
                    }
            }
            ui_image(c,(int)x,(int)y,side,side,pixels,side,side,preview ? 4 : radius);
            free(pixels);
        }
    }
    ui_stroke_rrect(c,x,y,x+side,y+side,radius,fmaxf(1.3f,side*(hot ? .028f : .016f)),preview ? UM_BRIGHT : rim);
}

static void pe_pencil(struct UiCanvas *c, float x, float y, float r, TbBool hot)
{
    ui_fill_rrect(c,x-r,y-r,x+r,y+r,r,hot ? UIC(184,77,8,255) : UIC(74,30,6,255),UIC(36,13,2,255),false);
    ui_stroke_rrect(c,x-r,y-r,x+r,y+r,r,fmaxf(1,r*.08f),UM_GOLD);
    const float tip[] = {x-.54f*r,y+.54f*r,x-.45f*r,y+.21f*r,x+.23f*r,y-.47f*r,
        x+.47f*r,y-.23f*r,x-.21f*r,y+.45f*r};
    const float cap[] = {x+.3f*r,y-.54f*r,x+.46f*r,y-.7f*r,x+.7f*r,y-.46f*r,x+.54f*r,y-.3f*r};
    int count = 5;
    ui_fill_path(c,tip,&count,1,UM_BRIGHT);
    count = 4;
    ui_fill_path(c,cap,&count,1,UM_BRIGHT);
}

static struct GmR pe_menu_rect(void)
{
    float side = fminf(ui_safe_right_edge()-ui_safe_left,ui_safe_bottom_edge()-ui_safe_top)*.128f;
    side = floorf(fmaxf(side,40));
    if (!pp.open && (frontend_menu_state == FeSt_WORLD_LIST || frontend_menu_state == FeSt_SP_WORLDS)) {
        const float h = ui_safe_bottom_edge()-ui_safe_top;
        float gutter = (ui_safe_right_edge()-ui_safe_left-h*1.34f)/2;
        side = floorf(fminf(side,fmaxf(fmaxf(30,h*.076f),gutter*.7f)));
    }
    int margin = (int)fmaxf(8,side*.22f);
    float x = ui_safe_left+margin, y = ui_safe_top+margin;
    return (struct GmR){x,y,x+side,y+side};
}

static TbBool pe_menu_hot(const struct GmR *r, float x, float y)
{
    float dx = x-(r->x0+r->x1)/2, dy = y-(r->y0+r->y1)/2;
    float radius = (r->x1-r->x0)*.5f;
    return dx*dx+dy*dy <= radius*radius;
}

void profile_menu_draw(void)
{
    pe_poll();
    const struct Portrait *p = portrait_current();
    struct GmR r = pe_menu_rect();
    int side = (int)(r.x1-r.x0), pad = max(3,side/12);
    int frame = portrait_frame(p);
    TbBool hot = pe_menu_hot(&r,GetMouseX(),GetMouseY());
    char key[64];
    snprintf(key,sizeof(key),"%u %d %d",portrait_revision,frame,(int)hot);
    if (um_host_begin(&pe_menu,side+2*pad,side+2*pad,key)) {
        pe_face(&pe_menu.canvas,p,frame,pad,pad,side,hot,false);
        um_host_painted(&pe_menu,LbTimerClock());
    }
    um_host_show(&pe_menu,(int)r.x0-pad,(int)r.y0-pad);
}

TbBool profile_menu_input(void)
{
    struct GmR r = pe_menu_rect();
    if (!left_button_clicked || !pe_menu_hot(&r,GetMouseX(),GetMouseY())) return false;
    left_button_clicked = left_button_released = 0;
    if (pp.open && online_busy()) return true;
    if (game_is_busy_doing_gui_string_input()) kill_button_area_input();
    do_sound_menu_click();
    const TbBool from_stats = pp.open && pp.online;
    if (from_stats) pp.online = false;
    if (pp.open) profile_close();
    profile_show(true);
    pp.from_stats = from_stats;
    return true;
}

void profile_menu_test(void)
{
    struct GmR r = pe_menu_rect();
    LbMouseSetPositionInitial((int)(r.x0+r.x1)/(2*max(1,pixel_size)),(int)(r.y0+r.y1)/(2*max(1,pixel_size)));
    left_button_clicked = 1;
    TbBool hit = profile_menu_input();
    left_button_clicked = 0;
    SYNCLOG("Profile: main portrait hit %d",hit);
}

static void pe_identity(void)
{
    const struct Career *db = pp.remote ? NULL : profile_read();
    const struct Portrait *p = pp.remote ? NULL : portrait_current();
    const float u = pp.u;
    const int frame = pp.remote ? player_card_frame(&inspected) : portrait_frame(p);
    const TbBool hot = pp.hot == PrPortrait && !pe.open;
    const char *name = *net_player_name ? net_player_name : net_config_info.net_player_name;
    if (pp.remote) name = pp.name;
    if (!*name) name = world_text("Keeper");
    const float mid = PrSidebar*.5f;
    char key[120];
    snprintf(key,sizeof(key),"%u %d %d %s",portrait_revision,frame,(int)hot,name);
    if (!um_host_begin(&pe_card,(int)ceilf(PrSidebar*u),(int)ceilf(PrHeight*u),key)) {
        um_host_show(&pe_card,(int)pp.x,(int)pp.y);
        return;
    }
    TbBool full = um_host_base_begin(&pe_card,name);
    if (full) {
        struct UiCanvas *c = &pe_card.base;
        ui_canvas_clear(c);
        const float x = mid*u, y = 262*u, r = 34*u;
        ui_fill_rrect(c,16*u,16*u,(PrSidebar-1)*u,(PrHeight-16)*u,3*u,UIC(90,39,2,60),UIC(30,15,1,46),false);
        ui_fill_rrect(c,(PrSidebar-1)*u,21*u,PrSidebar*u,(PrHeight-21)*u,0,UM_GOLD,UM_DIM,false);
        pe_text(c,u,18,181,PrSidebar-36,43,UiF_Head,22,UM_GOLD_HI,name);
        /* Empty medallion reserved for a future rank. */
        ui_stroke_rrect(c,x-r,y-r,x+r,y+r,r,1.5f*u,UM_GOLD);
        ui_stroke_rrect(c,x-r+4*u,y-r+4*u,x+r-4*u,y+r-4*u,r-4*u,u,UM_DIM);
        ui_line_fade(c,24*u,y,x-r-7*u,1.2f*u,UM_DIM);
        ui_line_fade(c,x+r+7*u,y,(PrSidebar-24)*u,1.2f*u,UM_DIM);
        if (db || pp.remote) {
            char text[48];
            snprintf(text,sizeof(text),"#%08X",pp.remote ? inspected.id : (unsigned)db->id);
            pe_text(c,u,16,310,PrSidebar-32,24,UiF_Body,14,UM_GOLD,world_text("Player ID"));
            pe_text(c,u,16,334,PrSidebar-32,29,UiF_Body,17,UM_BRIGHT,text);
            if (!pp.remote) pp_date(text,sizeof(text),db->created);
            else if (inspected.date) snprintf(text,sizeof(text),"%04u-%02u-%02u",
                inspected.date/10000,inspected.date/100%100,inspected.date%100);
            else SDL_strlcpy(text,"-",sizeof(text));
            pe_text(c,u,16,424,PrSidebar-32,23,UiF_Body,14,UM_GOLD,world_text("Profile created"));
            pe_text(c,u,16,447,PrSidebar-32,28,UiF_Body,17,UM_BRIGHT,text);
        }
    }
    struct UmPart part;
    int count = 0;
    um_part(&part,&count,u,0,mid-72,36,144,144,14,um_hash("%d %d %u",frame,hot,portrait_revision));
    if (um_host_parts(&pe_card,&part,count,full)) {
        struct UiCanvas *c = &pe_card.canvas;
        if (pp.remote) badge_face(c,&inspected,frame,(mid-72)*u,36*u,144*u,false);
        else {
            pe_face(c,p,frame,(mid-72)*u,36*u,144*u,hot,false);
            pe_pencil(c,(mid+58)*u,53*u,17*u,hot);
        }
        um_host_parts_end(&pe_card);
        um_host_painted(&pe_card,LbTimerClock());
    }
    um_host_show(&pe_card,(int)pp.x,(int)pp.y);
}

static void pe_box(int id, float x, float y, float w, float h)
{
    pe.hit[id] = (struct GmR){pe.x+x*pe.u,pe.y+y*pe.u,pe.x+(x+w)*pe.u,pe.y+(y+h)*pe.u};
}

static void pe_button(int id, float x, float y, float w, float h, const char *text, TbBool primary)
{
    const float u = pe.u;
    struct UmStyle st = {u,um_host_flat()};
    pe_box(id,x,y,w,h);
    um_button(&pe_dialog.base,&st,x*u,y*u,(x+w)*u,(y+h)*u,primary ? UmB_Primary : UmB_Normal,
              id == pe.hot ? UmS_Hot : UmS_Normal,17*u,text);
}

static void pe_gallery(struct UiCanvas *c, float u)
{
    pe_text(c,u,20,13,416,43,UiF_Head,23,UM_GOLD,world_text("Choose portrait"));
    const int selected = portrait_index(portrait_current());
    for (int i = 0; i < PortraitCreatures; ++i) {
        float x = 37+(i%6)*65, y = 63+(i/6)*63;
        int id = PeFirst+i;
        pe_box(id,x,y,57,57);
        struct Portrait *p = portrait_creature(i);
        pe_face(c,p,0,x*u,y*u,57*u,pe.hot == id || selected == i,false);
        portrait_release(p);
    }
    const char *hint = pe.error ? world_text(pe.error) : "JPG   JPEG   PNG   GIF";
    pe_text(c,u,25,381,406,30,UiF_Body,15,pe.error ? UIC(255,143,85,255) : UM_SOFT,hint);
    pe_button(PeCancel,23,426,105,43,world_text("Cancel"),false);
    pe_button(PeEdit,137,426,138,43,world_text("Edit current"),false);
    pe_button(PeUpload,284,426,149,43,world_text("Upload image"),true);
}

static void pe_preview(struct UiCanvas *c, float u)
{
    const struct PortraitCrop *crop = portrait_crop(pe.draft);
    pe_text(c,u,20,8,416,38,UiF_Head,23,UM_GOLD,world_text("Edit portrait"));
    pe_text(c,u,20,45,416,23,UiF_Body,14,pe.error ? UIC(255,143,85,255) : UM_SOFT,
            world_text(pe.error ? pe.error : "Drag to reposition"));
    pe_box(PeDrag,103,77,250,250);
    pe_button(PeReduce,41,335,35,33,"-",false);
    pe_button(PeEnlarge,380,335,35,33,"+",false);
    pe_box(PeSlide,88,335,280,33);
    const float end = (88+70*(crop->zoom-1))*u;
    ui_fill_rrect(c,88*u,349*u,368*u,354*u,2*u,UM_DIM,UM_DIM,false);
    ui_fill_rrect(c,88*u,349*u,end,354*u,2*u,UM_GOLD,UM_GOLD,false);
    ui_fill_rrect(c,end-8*u,343.5f*u,end+8*u,359.5f*u,8*u,UM_GOLD_HI,UM_GOLD,false);
    pe_button(PeRotate,40,378,120,36,world_text("Rotate"),false);
    pe_button(PeMirror,168,378,120,36,world_text("Mirror"),false);
    pe_button(PeReset,296,378,120,36,world_text("Reset"),false);
    pe_button(PeCancel,40,430,181,41,world_text("Cancel"),false);
    pe_button(PeApply,235,430,181,41,world_text("Apply"),true);
}

static void pe_draw(void)
{
    float fit = fminf((ui_safe_right_edge()-ui_safe_left)/(PeWidth+24.f),
                      (ui_safe_bottom_edge()-ui_safe_top)/(PeHeight+24.f));
    pe.u = fminf(fit,fmaxf(.8f,pp.u*.90f));
    int w = (int)ceilf(pe.u*PeWidth), h = (int)ceilf(pe.u*PeHeight);
    pe.x = floorf((ui_safe_left+ui_safe_right_edge()-w)*.5f);
    pe.y = floorf((ui_safe_top+ui_safe_bottom_edge()-h)*.5f);
    pe.hot = pe_hit(GetMouseX(),GetMouseY());
    int frame = portrait_frame(pe.draft);
    char key[80];
    snprintf(key,sizeof(key),"%u %d %d",pe.revision,pe.hot,frame);
    if (um_host_begin(&pe_dialog,w,h,key)) {
        snprintf(key,sizeof(key),"%u %d",pe.revision,pe.hot);
        const TbBool full = um_host_base_begin(&pe_dialog,key);
        if (full) {
            struct UmStyle st = {pe.u,um_host_flat()};
            memset(pe.hit,0,sizeof(pe.hit));
            struct UiCanvas *c = &pe_dialog.base;
            ui_canvas_clear(c);
            if (!st.flat)
                ui_fill_rrect(c,0,0,w,h,16*pe.u,UIC(24,13,4,255),UIC(15,9,4,255),false);
            um_window(c,&st,0,0,w,h);
            ui_stroke_rrect(c,1,1,w-1,h-1,(st.flat ? 3 : 16)*pe.u,2*pe.u,UM_GOLD);
            if (pe.draft) pe_preview(c,pe.u);
            else pe_gallery(c,pe.u);
        }
        struct UmPart part;
        int count = 0;
        um_part(&part,&count,pe.u,0,103,77,250,250,2,frame);
        if (um_host_parts(&pe_dialog,&part,count,full)) {
            if (pe.draft) pe_face(&pe_dialog.canvas,pe.draft,frame,103*pe.u,77*pe.u,250*pe.u,false,true);
            um_host_parts_end(&pe_dialog);
            um_host_painted(&pe_dialog,LbTimerClock());
        }
    }
    um_host_show(&pe_dialog,(int)pe.x,(int)pe.y);
}
