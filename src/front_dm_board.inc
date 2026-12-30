/** @file front_dm_board.inc
 * Endless Keeper: Deathmatch team sheet, map and channels. Shares front_main's layout and hit testing.
 */
static const char *dm_biome_label(int i)
{
    static const char *const keys[] = {"Random","earthen","rocky","volcanic","flooded","frozen","sandstone","crystal","ruins",
        "Lava Ocean","Water Ocean","Lava Rivers","Water Rivers","Dead Man's Land","Dark Forest"};
    _Static_assert(sizeof(keys)/sizeof(keys[0]) == WgB_COUNT+1, "Missing Deathmatch biome");
    return world_text(keys[i >= 0 && i <= WgB_COUNT ? i : 0]);
}

static const char *dm_resource_label(int i)
{
    return world_text(i == DmGoldOnly ? "Gold" : i == DmGemsOnly ? "Gems" : "Mixed");
}

static const char *dm_role(int i)
{
    return i == DmS_Aggressive ? world_text("Aggressive") : i == DmS_Defensive ? world_text("Defensive") : world_text("Mixed");
}

static void dm_error(const char *key)
{
    snprintf(dm.info,sizeof(dm.info),"%s",world_text(key));
}

/* Use Create World's numeric seed range. Never turn invalid input into a
 * different map by hashing or truncating it. */
static unsigned dm_seed_value(void)
{
    if (strlen(dm.seed) > 8) return 0;
    unsigned value = 0;
    for (const char *s = dm.seed; *s; ++s) {
        if (*s < '0' || *s > '9') return 0;
        value = 10*value + (*s-'0');
    }
    return value;
}

static TbBool dm_map_ready(void)
{
    const struct DmRoster *r = &dm_room.roster;
    return dm.map_type == r->map_type &&
        (dm.map_type != DmMapSeed || !dm_room.host || dm_seed_value() == r->seed);
}

static void dm_commit_seed(void)
{
    if (!dm_room.host || dm.map_type != DmMapSeed) return;
    const unsigned seed = dm_seed_value();
    const struct DmBoard *b = &dm_room.board;
    if (seed && seed != dm_room.roster.seed && !dm_generate_board(b->side,b->biome,seed))
        dm_error("Lobby unavailable");
    else if (!seed && dm_room.roster.member[dm_room.self].ready)
        dm_command(DmcReady,dm_room.self,false);
}

static void dm_choose(int i)
{
    const int menu = dm.dropdown;
    dm.dropdown = 0;
    const int seat = dm_slot(dm.popup_slot);
    struct DmRoster *r = &dm_room.roster;
    const struct DmBoard *b = &dm_room.board;
    switch (menu) {
    case DropRuleset: if (dm.editing && dm_room.host) dm_set_classic(&dm.draft,i == 0); break;
    case DropBulk: dm.dropdown = DropOpenCount+i; break;
    case DropOpenCount: {
        int ai = min(dm.ai,dm.free-i);
        dm_set_slots(ai,dm.free-ai-i);
        break;
    }
    case DropAICount: dm_set_slots(i,min(dm.empty,dm.free-i)); break;
    case DropEmptyCount: dm_set_slots(min(dm.ai,dm.free-i),i); break;
    case DropSlot: dm_command(DmcSlot,dm.popup_slot,i); break;
    case DropColour: dm_command(DmcColour,seat,i); break;
    case DropFaction: dm_command(DmcFaction,seat,i); break;
    case DropTeam: dm_command(DmcTeam,seat,i+1); break;
    case DropType:
        dm.map_type = i;
        if (i == r->map_type) break;
        if (i == DmMapCustom) {
            if (dm_default_board()) {
                dm.category = DmCatalogDeathmatch;
                return;
            }
            dm.map_type = r->map_type;
            dm_error(dm_list_maps() ? "Not enough starting points" : "No compatible maps");
        } else {
            /* Seed locks the current generator settings. A custom board has
             * no generator settings, so return to the lobby defaults first. */
            if (r->map_type == DmMapCustom && !dm_generate_board(DmDefaultSide,0,r->seed)) {
                dm.map_type = r->map_type;
                dm_error("Lobby unavailable");
                break;
            }
            if (i == DmMapSeed) dm.seed[0] = 0;
            r->map_type = i;
            dm_changed(false);
        }
        break;
    case DropResources: {
        if (!dm_room.host || r->map_type != DmMapProcedural || (unsigned)i >= DmResourcesCount) break;
        struct WgOptions *opts = &dm_room.rules.generation;
        if ((int)dm_resources(opts) == i) break;
        const struct WgOptions previous = *opts;
        wg_set(opts,WoGold,i == DmGemsOnly ? 0 : 100);
        wg_set(opts,WoGems,i == DmGoldOnly ? 0 : 100);
        if (!dm_generate_board(b->side,b->biome,r->seed)) {
            *opts = previous;
            dm_error("Lobby unavailable");
        }
        break;
    }
    case DropBiome: dm_generate_board(b->side,i,r->seed); break;
    case DropAI: r->style = i; dm_changed(false); break;
    case DropMaps: {
        const int index = i + (dm.category == DmCatalogClassic ? dm.native_count : 0);
        const struct DmMapInfo *info = dm_map_info(index);
        if (!info || info->category != dm.category || info->players < r->count) {
            dm_error("Not enough starting points");
            dm.dropdown = DropMaps;
        } else if (!dm_select_map(index)) {
            dm_error("No compatible maps");
        }
        break;
    }
    }
}

static void dm_action(int id)
{
    struct DmRoster *r = &dm_room.roster;
    dm.info[0] = 0;
    if (id == FmI_DmBack) {
        if (dm.dropdown) { dm.dropdown = 0; return; }
        dm_close_home();
        return;
    }
    if (id >= FmI_Choice && id < FmI_ChoiceEnd) {
        const int choice = dm.offset + id-FmI_Choice;
        dm.offset = 0;
        dm_choose(choice);
        return;
    }
    dm.offset = 0;
    if (id == FmI_DmNative || id == FmI_DmClassic) {
        if (dm.dropdown == DropMaps) dm.category = id == FmI_DmNative ? DmCatalogDeathmatch : DmCatalogClassic;
        return;
    }
    if (id == FmI_DmBulk) { dm.dropdown = DropBulk; return; }
    if (id >= FmI_Pin && id < FmI_Pin+DmMaxRealms) {
        dm_command(DmcHeart,dm_spot_target(id-FmI_Pin+1),id-FmI_Pin+1);
        return;
    }
    if (id >= FmI_Slot && id < FmI_Pin) {
        dm.popup_slot = (id-FmI_Slot)/4;
        dm.dropdown = DropSlot+(id-FmI_Slot)%4;
        return;
    }
    switch (id) {
    case FmI_DmRole: dm.dropdown = DropAI; break;
    case FmI_DmResources: dm.dropdown = DropResources; break;
    case FmI_Biome: dm.dropdown = DropBiome; break;
    case FmI_MapType: dm.dropdown = DropType; break;
    case FmI_DmInfo:
        if (dm_has_credits(&dm_room.credits)) dm.dropdown = DropMapInfo;
        break;
    case FmI_SelectMap:
        dm.map_count = dm_list_maps();
        dm.native_count = 0;
        while (dm.native_count < dm.map_count && dm_map_info(dm.native_count)->category == DmCatalogDeathmatch)
            ++dm.native_count;
        if (!dm.native_count) dm.category = DmCatalogClassic;
        else if (dm.native_count == dm.map_count) dm.category = DmCatalogDeathmatch;
        if (dm.map_count) dm.dropdown = DropMaps;
        else dm_error("No compatible maps");
        break;
    case FmI_DmGenerate: dm_commit_seed(); break;
    case FmI_DmRoll:
        dm_generate_board(dm_room.board.side,dm_room.board.biome,10000000u+SDL_rand(90000000));
        break;
    case FmI_General: case FmI_TeamChat:
        dm.tab_chat = id == FmI_TeamChat; dm.scroll = 0;
        break;
    case FmI_Send:
        dm_chat(dm.tab_chat,dm.line); dm.line[0] = 0; dm.scroll = 0;
        break;
    case FmI_Ready: dm_command(DmcReady,dm_room.self,!r->member[dm_room.self].ready); break;
    }
}

static TbBool dm_contains(struct FmBox r, int x, int y)
{
    return x >= r.x0 && x < r.x1 && y >= r.y0 && y < r.y1;
}

static void dm_scroll_to(int first)
{
    first = max(0,min(first,dm.list.limit));
    if (first == dm.list.first) return;
    dm.list.first = first;
    if (dm.editing || dm.dropdown) dm.offset = first;
    else dm.scroll = dm.list.limit-first; /* Chat is anchored to the newest line. */
    fm_changed();
}

static void dm_drag(int y, float grip)
{
    if (dm.list.travel > 0)
        dm_scroll_to((int)roundf((y-dm.list.track.y0-grip)*dm.list.limit/dm.list.travel));
}

static float dm_grip(int y)
{
    const float h = dm.list.track.y1-dm.list.track.y0-dm.list.travel;
    const float dist = y-dm.list.thumb;
    return dist < 0 || dist > h ? h/2 : dist;
}

/* One geometry for mouse, finger and painting. Defer regeneration until
 * release so dragging does not repeatedly reset spawns or send boards. */
static void dm_slide_size(const struct FmEl *e, int x, TbBool release)
{
    if (!e || e->off || dm.dropdown || dm.editing || !dm_room.host || dm.map_type != DmMapProcedural) {
        dm.slider_side = 0;
        return;
    }
    const float inset = e->px*.65f;
    const float width = max(1.f,e->r.x1-e->r.x0-2*inset);
    const float fraction = max(0.f,min(1.f,(x-e->r.x0-inset)/width));
    dm.slider_side = DmMinSide + (int)roundf(fraction*(DmMaxSide-DmMinSide));
    if (release) {
        if (dm.slider_side != dm_room.board.side)
            dm_generate_board(dm.slider_side,dm_room.board.biome,dm_room.roster.seed);
        dm.slider_side = 0;
    }
    fm_changed();
}

/* Use the exact visible cell on finger-down. The synthetic mouse release used
 * by other menus can land on a different row when the dropdown opens. */
static struct {
    int id, x, y, first, pending;
    TbBool track, swipe;
    float grip;
    TbClockMSec down;
    TbBool active, moved, held;
} dm_touch;

TbBool front_dm_touch(int phase, int x, int y)
{
    if (phase < 0) { dm.slider_side = 0; memset(&dm_touch,0,sizeof(dm_touch)); return false; }
    if (!dm.home || !dm.open || dm_room.active || frontend_menu_state != FeSt_SP_CREATE) return false;
    if (phase == 0) {
        if (ui_edit_menu_open() || front_main_holding()) return false;
        const struct FmPage *p = fm_page();
        memset(&dm_touch,0,sizeof(dm_touch));
        dm_touch.active = true;
        dm_touch.x = x; dm_touch.y = y; dm_touch.down = LbTimerClock();
        dm_touch.first = dm.list.first;
        dm_touch.swipe = dm.list.limit && dm_contains(dm.list.area,x,y);
        dm_touch.track = dm.list.limit && dm_contains(dm.list.track,x,y);
        if (dm_touch.track) {
            dm_touch.grip = dm_grip(y);
            dm_drag(y,dm_touch.grip);
            return true;
        }
        for (int i = p->n-1; i >= p->first_input; --i) {
            const struct FmEl *e = &p->el[i];
            if (e->off || !e->id || x < e->r.x0 || x >= e->r.x1 || y < e->r.y0 || y >= e->r.y1) continue;
            dm_touch.id = e->id;
            if (dm_touch.id == FmI_DmSize) dm_slide_size(e,x,false);
            break;
        }
    } else if (dm_touch.active) {
        if (dm_touch.id == FmI_DmSize) {
            dm_slide_size(fm_find(fm_page(),FmI_DmSize),x,phase == 2);
            if (phase == 2) dm_touch.active = false;
            return true;
        }
        const int slop = max(6,MyScreenHeight/55);
        const int dy = dm_touch.y-y;
        if (abs(dy) > slop || abs(x-dm_touch.x) > slop) dm_touch.moved = true;
        if (dm_touch.track) dm_drag(y,dm_touch.grip);
        else if (dm_touch.swipe && dm_touch.moved && dm.list.row > 0)
            dm_scroll_to(dm_touch.first+(int)roundf(dy/dm.list.row));
        if (phase == 2) {
            dm_touch.active = false;
            if (!dm_touch.held && !dm_touch.moved && !dm_touch.track) dm_touch.pending = 1;
        }
    } else return false;
    return true;
}

static void dm_process_touch(void)
{
    const TbBool field = dm_touch.id == FmI_Chat || dm_touch.id == FmI_DmSeed;
    if (field && !dm_touch.moved && !dm_touch.held &&
        (dm_touch.active || dm_touch.pending) && LbTimerClock()-dm_touch.down >= 480) {
        if (fm_input_is_mine() && fm_id(input_button) != dm_touch.id) finish_button_area_input();
        if (!fm_input_is_mine()) fm_focus(dm_touch.id);
        ui_edit_context_at(dm_touch.x,dm_touch.y,min(MyScreenHeight-chat_keyboard_height(true),dm_touch.y));
        dm_touch.held = true;
        dm_touch.pending = 0;
        return;
    }
    if (!dm_touch.pending) return;
    dm_touch.pending = 0;
    if (fm_input_is_mine() && fm_id(input_button) != dm_touch.id) finish_button_area_input();
    if (field) {
        if (!fm_input_is_mine()) fm_focus(dm_touch.id);
        return;
    }
    const struct FmPage *p = fm_page();
    if (!dm_touch.id) {
        /* As with a mouse press, ignore gaps inside the list. An outside
         * tap dismisses it without triggering the control underneath. */
        if (dm.dropdown && p->first_input && !dm_contains(p->el[p->first_input].r,dm_touch.x,dm_touch.y)) {
            dm.dropdown = 0;
            fm_changed();
        }
        return;
    }
    for (int i = p->n-1; i >= p->first_input; --i) {
        const struct FmEl *e = &p->el[i];
        if (e->id != dm_touch.id || e->off) continue;
        struct GuiButton fake = {0};
        fake.content.lval = e->id;
        fm_click(&fake);
        break;
    }
}

static void dm_front_tick(void)
{
    if (dm.open) {
        dm_poll();
        if (dm_room.failed) {
            const char *message = world_text(dm_room.full ? "Game is full" : "Lobby unavailable");
            dm_close_home();
            create_frontend_error_box(message);
            fm_changed();
            return;
        }
        if (dm.revision != dm_room.roster.revision) {
            dm.revision = dm_room.roster.revision;
            if (!dm_room.host) {
                dm.map_type = dm_room.roster.map_type;
                if (dm.map_type == DmMapSeed)
                    snprintf(dm.seed,sizeof(dm.seed),"%u",(unsigned)dm_room.roster.seed);
                if (dm.editing) dm.draft = dm_room.rules;
                /* Sorting never changes the slot the player is editing. */
                if (dm.dropdown && dm_slot(dm.popup_slot) != dm_room.self) dm.dropdown = 0;
            }
        }
    }
    dm_process_touch();
    if (!dm.home || dm_room.active) return;
    const int x = GetMouseX(), y = GetMouseY();
    if (wheel_scrolled_up || wheel_scrolled_down) {
        if (dm.list.limit && (dm.dropdown || dm.editing || dm_contains(dm.list.area,x,y)))
            dm_scroll_to(dm.list.first+(wheel_scrolled_up ? -1 : 1));
        wheel_scrolled_up = wheel_scrolled_down = false;
    }
    if (dm.sizing || (left_button_clicked && !dm.dropdown && !dm.editing && !dm_touch.active)) {
        const struct FmEl *e = fm_find(fm_page(),FmI_DmSize);
        if (dm.sizing || (e && !e->off && dm_contains(e->r,x,y))) {
            if (fm_input_is_mine()) finish_button_area_input();
            dm.sizing = !left_button_released && (lbDisplay.MLeftButton || left_button_held);
            dm_slide_size(e,x,!dm.sizing);
            left_button_clicked = left_button_released = 0;
            return;
        }
    }
    if (left_button_clicked && dm.list.limit && dm_contains(dm.list.track,x,y)) {
        dm.grip = dm_grip(y);
        dm.dragging = true;
    }
    if (dm.dragging) {
        dm_drag(y,dm.grip);
        if (left_button_released || (!lbDisplay.MLeftButton && !left_button_held)) dm.dragging = false;
        left_button_clicked = left_button_released = 0;
        return;
    }
    if (fm_input_is_mine()) return;
    if (dm.dropdown && left_button_clicked) {
        const struct FmPage *p = fm_page();
        if (p->first_input) {
            const struct FmBox *popup = &p->el[p->first_input].r;
            if (!dm_contains(*popup,x,y)) {
                left_button_clicked = left_button_released = 0;
                dm.dropdown = 0;
                fm_changed();
                return;
            }
        }
    }
    if (lbKeyOn[KC_ESCAPE] || right_button_clicked) {
        lbKeyOn[KC_ESCAPE] = right_button_clicked = 0;
        if (dm.dropdown) dm.dropdown = 0;
        else if (dm.editing) dm_option_action(FmI_DmCancel);
        else if (dm.open) dm_action(FmI_DmBack);
        else dm_close_home();
        fm_changed();
        return;
    }
    if (dm.open && !dm.editing && !dm.dropdown && dm_room.roster.count) {
        if (lbKeyOn[KC_RETURN] || lbKeyOn[KC_NUMPADENTER]) {
            lbKeyOn[KC_RETURN] = lbKeyOn[KC_NUMPADENTER] = 0;
            fm_focus(FmI_Chat);
        }
        if (lbKeyOn[KC_PGUP]) { dm.scroll += 3; lbKeyOn[KC_PGUP] = 0; }
        if (lbKeyOn[KC_PGDOWN]) { dm.scroll -= 3; lbKeyOn[KC_PGDOWN] = 0; }
    }
}

/* The title strip's shallow corners, shared even by controls of different heights. */
static float dm_corner(void)
{
    return max(2.0f,roundf(MyScreenHeight/240.0f));
}

static void dm_well(struct UiCanvas *c, const struct UmStyle *st, float x0, float y0, float x1, float y1)
{
    if (st->flat)
        ui_fill_rrect(c,x0,y0,x1,y1,dm_corner(),UIC(12,9,8,255),UIC(12,9,8,255),false);
    else
        um_well(c,st,x0,y0,x1,y1,dm_corner());
}

static void dm_paint(struct UiCanvas *c, float x, float y, float side)
{
    const struct DmBoard *b = &dm_room.board;
    const float unit = side / max(1,b->side);
    if (c) {
        const float radius = dm_corner(), edge = ceilf(radius*.4f);
        ui_fill_rrect(c,x-edge,y-edge,x+side+edge,y+side+edge,radius,UM_GOLD,UM_GOLD,false);
    } else dm_rect(c,x-1,y-1,x+side+1,y+side+1,7);
    struct DmArena arena;
    if (!dm_preview_layout(&arena) || !engine_palette) return;
    static uint8_t pixels[DmMaxSide*DmMaxSide];
    parchment_dm_preview(&arena,pixels);
    UiColour rgba[256] = {0};
    TbPixel indexed[256];
    for (int row = 0; row < b->side; ++row) {
        const uint8_t *line = pixels+row*b->side;
        const int top = roundf(y+row*unit), bottom = roundf(y+(row+1)*unit);
        for (int i = 0, j; i < b->side; i = j) {
            const uint8_t col = line[i];
            for (j = i+1; j < b->side && line[j] == col; ++j) {}
            const int left = roundf(x+i*unit), right = roundf(x+j*unit);
            if (left >= right || top >= bottom) continue;
            if (!rgba[col]) {
                const uint8_t *rgb = engine_palette+3*col;
                rgba[col] = UIC(rgb[0]*255/63,rgb[1]*255/63,rgb[2]*255/63,255);
                if (!c) indexed[col] = LbPaletteFindColour(frontend_palette,rgb[0],rgb[1],rgb[2]);
            }
            if (c) ui_fill_rrect(c,left,top,right,bottom,0,rgba[col],rgba[col],false);
            else LbDrawBox(left,top,right-left,bottom-top,indexed[col]);
        }
    }
}

static void dm_disc(struct UiCanvas *c, float x, float y, float radius, int index)
{
    if (c) {
        const uint8_t *p = dm_colour(index);
        UiColour col = UIC(p[0],p[1],p[2],255);
        ui_fill_rrect(c,x-radius,y-radius,x+radius,y+radius,radius,col,col,false);
    } else {
        int r = max(1,(int)roundf(radius));
        for (int i = -r; i <= r; ++i) {
            int dx = (int)sqrtf(r*r-i*i);
            dm_rect(NULL,x-dx,y+i,x+dx+1,y+i+1,index);
        }
    }
}


static void dm_scrollbar(struct FmPage *p, struct FmBox area, float width, float row, int total, int visible, int first)
{
    dm.list = (struct DmList){0};
    if (total <= visible || visible <= 0) return;
    const float h = area.y1-area.y0;
    const float thumb_h = min(h*.85f,max(width*1.4f,h*visible/total));
    dm.list.area = area;
    dm.list.track = (struct FmBox){area.x1-width,area.y0,area.x1,area.y1};
    dm.list.row = row;
    dm.list.limit = total-visible;
    dm.list.first = first;
    dm.list.travel = h-thumb_h;
    dm.list.thumb = area.y0+dm.list.travel*first/dm.list.limit;
    const float inset = width*.17f;
    fm_add(p,FmK_DmCell,0,area.x1-width,area.y0,area.x1,area.y1,0,NULL)->style = DmCell_Track;
    fm_add(p,FmK_DmCell,0,area.x1-width+inset,dm.list.thumb,area.x1-inset,dm.list.thumb+thumb_h,0,NULL)->style = DmCell_Thumb;
}

static void dm_arrow(struct UiCanvas *c, float x, float y, float h)
{
    const float a = max(1.0f,h*.065f);
    if (c) {
        const float cx = x-5.5f*a, cy = y+h*.5f;
        const float pts[] = {cx-2.5f*a,cy-1.25f*a, cx+2.5f*a,cy-1.25f*a, cx,cy+1.75f*a};
        const int count = 3;
        ui_fill_path(c,pts,&count,1,UM_GOLD_HI);
    } else {
        for (int j = 0; j < 3; ++j)
            dm_rect(NULL,x-(8-j)*a,y+h*.44f+j*a,x-(3+j)*a,y+h*.44f+(j+1)*a,7);
    }
}

static void dm_cell_text(struct UiCanvas *c, float x, float y, float w, float h, float px,
    int align, int ink, const char *text)
{
    if (!text || !text[0]) return;
    if (c) {
        const uint8_t *col = dm_colour(ink);
        ui_text_box(c,UiF_Body,ui_text_fit(UiF_Body,px,0,w,text),x,y,w,h,align,
            UIC(col[0],col[1],col[2],255),0,false,text);
    } else cgf_text(ink == DmDisabled ? 3 : ink == 7 ? 2 : 1,x,y,w,h,align,px*1.24f,text);
}

static void dm_new_badge(struct UiCanvas *c, float x, float y, float w, float h, float px)
{
    /* Only the dot pulses. Keep the label steady and readable. */
    const float pulse = .5f + .5f*cosf((SDL_GetTicks()%1600)*.003926991f);
    const float radius = h*(.105f+.05f*pulse);
    if (c) {
        ui_fill_rrect(c,x,y,x+w,y+h,h*.45f,UIC(21,40,27,255),UIC(10,23,16,255),false);
        const UiColour green = UIC(118,245,140,(int)(75+180*pulse));
        ui_fill_rrect(c,x+h*.5f-radius,y+h*.5f-radius,x+h*.5f+radius,y+h*.5f+radius,radius,green,green,false);
    } else {
        dm_rect(NULL,x,y,x+w,y+h,6);
        dm_disc(NULL,x+h*.5f,y+h*.5f,radius,pulse > .35f ? 12 : 6);
    }
    dm_cell_text(c,x+h*.85f,y,w-h*1.15f,h,px,1,7,world_text("New map"));
}

static void dm_cell(struct UiCanvas *c, const struct FmEl *e, float x, float y, int state)
{
    float w = e->r.x1-e->r.x0, h = e->r.y1-e->r.y0;
    TbBool hot = state == UmS_Hot || state == UmS_Down;
    int ink = 8;
    const struct UmStyle st = {max(.4f,h/26),um_host_flat()};
    if (e->style == DmCell_Info && e->kind == FmK_DmCell) {
        const float r = min(w,h)*.44f;
        dm_disc(c,x+w/2,y+h/2,r,hot ? 8 : 7);
        dm_disc(c,x+w/2,y+h/2,r*.84f,6);
        dm_cell_text(c,x,y,w,h,e->px,1,hot ? 8 : 7,"i");
        return;
    }
    if (e->style == DmCell_NewMap && e->kind == FmK_DmCell) {
        dm_new_badge(c,x,y,w,h,e->px);
        return;
    }
    if (e->id == FmI_Ready) {
        /* Both lines belong to a single button, including its press offset. */
        const struct UmStyle button = {e->px/21,st.flat};
        const float pad = h*.38f, width = w-2*pad;
        const float dy = state == UmS_Down && (!c || !st.flat) ? button.u : 0;
        if (c) {
            um_button_radius(c,&button,x,y,x+w,y+h,e->style,state,0,"",dm_corner());
            const UiColour label = e->off ? UM_DIM : hot ? UM_GOLD_HI : e->style == UmB_Primary ? UM_LIGHT : UM_GOLD;
            ui_text_box(c,UiF_Head,ui_text_fit(UiF_Head,e->px,0,width,e->text),x+pad,y+dy,width,h*.59f,
                1,label,0,!st.flat,e->text);
        } else {
            cgf_button(x,y,x+w,y+h,state,0,"");
            cgf_text(e->off ? 3 : hot ? 2 : 1,x+pad,y+dy,width,h*.59f,1,e->px*1.24f,e->text);
        }
        dm_cell_text(c,x+pad,y+dy+h*.52f,width,h*.36f,h*.26f,1,8,e->text2);
        return;
    }
    if (e->kind == FmK_DmPin) {
        /* Keep the original hit box, but leave nearby terrain visible. */
        const float r = e->px*.98f;
        dm_disc(c,x+w/2,y+h/2,r,6);
        dm_disc(c,x+w/2,y+h/2,r*.87f,hot ? 8 : e->style);
        dm_disc(c,x+w/2,y+h/2,r*.63f,6);
    } else {
        if (e->style == DmCell_Track || e->style == DmCell_Thumb) {
            const TbBool thumb = e->style == DmCell_Thumb;
            if (c) ui_fill_rrect(c,x,y,x+w,y+h,min(dm_corner(),w/2),
                thumb ? UM_GOLD_HI : UIC(10,7,6,255),thumb ? UM_GOLD : UIC(27,18,13,255),false);
            else dm_rect(NULL,x,y,x+w,y+h,thumb ? 7 : 6);
            return;
        }
        if (e->style == DmCell_Line) {
            if (c) ui_line_fade(c,x,y,x+w,max(1.f,h*.75f),UIC(245,182,104,142));
            else dm_rect(c,x,y,x+w,y+h,7);
            return;
        }
        const float radius = dm_corner();
        if (e->style == DmCell_Popup || e->style == DmCell_Frame) {
            if (!c) {
                dm_rect(NULL,x,y,x+w,y+h,11);
                dm_rect(NULL,x+1,y+1,x+w-1,y+h-1,6);
            } else if (e->style == DmCell_Popup) {
                if (!st.flat) ui_shadow_rrect(c,x,y,x+w,y+h,radius,5*radius,radius,UIC(0,0,0,185));
                ui_fill_rrect(c,x,y,x+w,y+h,radius,UIC(48,30,22,255),UIC(18,12,9,255),false);
                ui_stroke_rrect(c,x,y,x+w,y+h,radius,max(1.f,radius*.3f),UM_GOLD);
            } else if (st.flat) {
                ui_fill_rrect(c,x,y,x+w,y+h,radius,UIC(30,22,17,255),UIC(30,22,17,255),false);
                ui_stroke_rrect(c,x,y,x+w,y+h,radius,1,UIC(64,46,26,255));
            } else {
                /* Darken the scenery behind the translucent Molten card. */
                const struct UmStyle panel = {radius/12,st.flat};
                ui_fill_rrect(c,x,y,x+w,y+h,radius,UIC(30,18,14,220),UIC(10,7,6,236),false);
                um_card(c,&panel,x,y,x+w,y+h);
            }
            return;
        }
        int bg = hot ? 11 : e->style == DmCell_Own ? 11 : e->style == DmCell_Header ? 15 :
            e->style == DmCell_Choice ? 10 : 9;
        if (!c) dm_rect(NULL,x,y,x+w,y+h,bg);
        else if (e->id && !e->off) {
            um_button_radius(c,&st,x,y,x+w,y+h,e->style == DmCell_Own ? UmB_Primary : UmB_Normal,state,0,"",radius);
        } else dm_well(c,&st,x,y,x+w,y+h);
        const TbBool slot = e->id >= FmI_Slot && e->id < FmI_Pin;
        const TbBool option = e->id >= FmI_Choice && e->id < FmI_ChoiceEnd;
        const float inset = roundf(e->px*(option ? .85f : .56f));
        const float arrow = max(1.f,h*.065f)*10;
        if (e->id == FmI_DmSize) {
            const float l = x+e->px*.65f, r = x+w-e->px*.65f;
            const int side = dm.slider_side ? dm.slider_side : dm_room.board.side;
            const float t = max(0.f,min(1.f,(float)(side-DmMinSide)/(DmMaxSide-DmMinSide)));
            const float handle = l+(r-l)*t, line = y+h*.78f, thick = max(1.f,h*.025f);
            const int colour = e->off ? DmDisabled : 7;
            dm_cell_text(c,l,y,r-l,h*.62f,min(e->px,h*.46f),1,e->off ? DmDisabled : ink,e->text);
            dm_rect(c,l,line-thick,r,line+thick,5);
            dm_rect(c,l,line-thick,handle,line+thick,colour);
            dm_disc(c,handle,line,h*.125f,colour);
            return;
        }
        if (!e->off && e->id && !option) dm_arrow(c,x+w,y,h);
        if (e->style >= DmCell_Swatch) {
            const int index = DmSeatBase+e->style-DmCell_Swatch;
            float l = x+inset, right = x+w-(option ? inset : arrow);
            if (c) {
                const uint8_t *col = dm_colour(index);
                const UiColour fill = UIC(col[0],col[1],col[2],255);
                ui_fill_rrect(c,l,y+h*.23f,right,y+h*.77f,radius,fill,fill,false);
            } else dm_rect(NULL,l,y+h*.23f,right,y+h*.77f,index);
            return;
        }
        if (e->id == FmI_DmBulk || (slot && (e->id-FmI_Slot)%4 == 0)) {
            /* Reserve the same status column for every name, even without a dot. */
            const float gutter = roundf(e->px*1.55f);
            const int seat = slot ? dm_slot((e->id-FmI_Slot)/4) : -1;
            if (seat >= 0)
                dm_disc(c,x+gutter*.5f,y+h*.5f,gutter*.20f,dm_room.roster.member[seat].ready ? 12 : 5);
            x += gutter;
            w -= gutter + arrow;
        } else if (slot || (e->style == DmCell_Choice && !option)) {
            x += inset;
            w -= inset+arrow;
        } else {
            x += inset;
            w -= 2*inset;
        }
        if ((e->style == DmCell_Header && !e->id) || e->style == DmCell_Own) ink = 7;
        if (e->off && e->style == DmCell_Choice) ink = DmDisabled;
    }
    if (e->text2 && dm.dropdown == DropMaps && e->id >= FmI_Choice && e->id < FmI_ChoiceEnd) {
        const float badge = 6*e->px;
        dm_new_badge(c,x+w-badge,y+h*.175f,badge,h*.65f,e->px*.82f);
        w -= badge+e->px*.5f;
    } else if (e->text2) {
        /* Keep the counts in a separate column, including when a translated label has to shrink. */
        const float digits = roundf(e->px*1.55f);
        dm_cell_text(c,x+w-digits,y,digits,h,e->px,2,7,e->text2);
        w -= digits+e->px*.6f;
    }
    dm_cell_text(c,x,y,w,h,e->px,e->align,ink,e->text);
}

/* Both callers supply a row large enough for the whole message. Keep
 * complete UTF-8 characters together and prefer breaks between words. */
static const char *dm_wrap_line(const char *s, char *row, size_t size, float width, float px)
{
    SDL_strlcpy(row,s,size);
    const size_t len = strlen(row);
    size_t end = len;
    if (ui_text_width(UiF_Body,px,0,row) > width) {
        size_t lo = 0, hi = len;
        while (lo+1 < hi) {
            size_t mid = (lo+hi)/2;
            while (mid > lo && (s[mid]&0xc0) == 0x80) --mid;
            if (mid == lo) break;
            char c = row[mid]; row[mid] = 0;
            if (ui_text_width(UiF_Body,px,0,row) <= width) lo = mid;
            else hi = mid;
            row[mid] = c;
        }
        end = max(1,lo);
        while (end < len && (s[end]&0xc0) == 0x80) ++end;
        for (size_t j = end; j > end/2; --j)
            if (s[j] == ' ') { end = j; break; }
        row[end] = 0;
    }
    s += end;
    while (*s == ' ') ++s;
    return s;
}

static int dm_wrap(int n, float width, float px)
{
    int lines = 0;
    for (int i = max(0,n-DmLines); i < n; ++i) {
        const char *s = dm_room.chat[dm.tab_chat][i%DmLines];
        while (*s)
            s = dm_wrap_line(s,dm.chat_rows_text[lines++%32],sizeof(dm.chat_rows_text[0]),width,px);
    }
    return lines;
}

static void dm_seed_controls(struct FmPage *p, float x, float y, float width, float height, float u)
{
    const float split = x + width*.6f;
    struct FmEl *input = fm_add(p,FmK_Input,FmI_DmSeed,x,y,split-2*u,y+height,12*u,dm.seed);
    input->off = !dm_room.host;
    input->text2 = world_text("Type a seed");
    struct FmEl *generate = fm_add(p,FmK_Button,FmI_DmGenerate,split+2*u,y,x+width,y+height,12*u,world_text("Generate"));
    generate->off = !dm_room.host || !dm_seed_value();
}

static void dm_dropdown_layout(struct FmPage *p, struct FmBox box);

static void dm_layout(struct FmPage *p)
{
    struct FmBox box;
    const struct DmRoster *r = &dm_room.roster;
    const struct DmBoard *board = &dm_room.board;
    fm_safe(&box);
    const float sw = box.x1-box.x0, sh = box.y1-box.y0;
    dm.list = (struct DmList){0};
    if (dm.editing) {
        /* 600 by 370 with a ten-unit inset. Use more of small screens. */
        const float a = min(min(sw/620,sh/390),max(1.45f,min(sw/930,sh/525)));
        p->u = a*2/3;
        const float l = (box.x0+box.x1-600*a)/2, t = (box.y0+box.y1-370*a)/2;
        struct FmEl *panel = fm_add(p,FmK_DmCell,0,l,t,l+600*a,t+370*a,0,NULL);
        if (panel) panel->style = DmCell_Frame;
        dm_options_layout(p,l+10*a,t+10*a,a);
        if (dm.dropdown) dm_dropdown_layout(p,box);
        if (!dm_room.host)
            for (int i = 0; i < p->n; ++i) {
                int id = p->el[i].id;
                if (id && id != FmI_DmCancel && (id < FmI_DmTab || id >= FmI_DmRow)) p->el[i].off = true;
            }
        return;
    }
    /* Fit the grid to the safe area, independently of the menu column scale.
     * Extra width goes to chat and the roster once the square map is height-limited. */
    const float u = fminf(sw/700,sh/540);
    const float margin = 10, gap = 7, pad = 6, space = 4;
    const float x = box.x0+margin*u, y = box.y0+margin*u;
    const float width = sw/u-2*margin, height = sh/u-2*margin;
    const float header = 36, footer = 42, bar = 29;
    const float panel_top = header+gap, panel_end = height-footer-gap;
    const float inner = panel_top+pad, actions = panel_end-pad-bar;
    const float columns = width-2*gap;
    const float mapw = min(columns*.31f,actions-inner-3*bar-4*space+2*pad);
    const float mapx = width-mapw, chatw = (columns-mapw)*.40f;
    const float tx = chatw+gap, tw = mapx-gap-tx;
    p->u = u*2/3;
#define ADD(k,id,l,t,w,h,px,txt) fm_add(p,k,id,x+(l)*u,y+(t)*u,x+((l)+(w))*u,y+((t)+(h))*u,(px)*u,txt)
#define CELL(id,l,t,w,h,px,txt,st) (ADD(FmK_DmCell,id,l,t,w,h,px,txt)->style=(st))
#define BTN(id,l,t,w,h,txt) ADD(FmK_Button,id,l,t,w,h,12.5f,txt)
    if (!r->count) {
        snprintf(dm.title,sizeof(dm.title),world_text("Connecting to %s..."),dm.address);
        ADD(FmK_Heading,0,0,height/2-44,width,34,19,dm.title);
        BTN(FmI_DmBack,width/2-100,height/2+10,200,bar,world_text("Cancel"));
        return;
    }
    const struct DmMember *mine = &r->member[dm_room.self];
    const TbBool host = dm_room.host;
    int ready = 0;
    dm.ai = dm.empty = 0;
    for (int i = 0; i < board->count; ++i) dm.empty += !!(r->closed & (1u<<i));
    for (int i = 0; i < r->count; ++i) {
        if (r->member[i].ready) ++ready;
        dm.ai += r->member[i].bot;
        dm_colour_rgb(r->member[i].colour,dm_shade(i),dm.swatches[i]);
    }
    dm.free = board->count-r->count+dm.ai;
    snprintf(dm.title,sizeof(dm.title),world_text("Players ready: %d of %d"),ready,(int)r->count);
    CELL(0,0,0,width,header,0,NULL,DmCell_Frame);
    ADD(FmK_Heading,0,width*.30f,0,width*.40f,header,21,world_text("Deathmatch"));
    snprintf(dm.size,sizeof(dm.size),"%s  %u",world_text("Seed"),(unsigned)r->seed);
    if (*dm.info) ADD(FmK_Note,0,mapx+pad,0,mapw-2*pad,header,12,dm.info);

    const float roster = tw-2*pad, available = roster-3*space;
    const float left[] = {tx+pad,tx+pad+available*.40f+space,tx+pad+available*.57f+2*space,
        tx+pad+available*.83f+3*space,tx+pad+roster+space};
    const char *cols[] = {host ? world_text("Edit Slots") : world_text("Player name"),
        world_text("Colour"),world_text("Faction"),world_text("Team")};
    CELL(0,tx,panel_top,tw,panel_end-panel_top,0,NULL,DmCell_Frame);
    for (int j = 0; j < 4; ++j) {
        struct FmEl *head = ADD(FmK_DmCell,!j ? FmI_DmBulk : 0,left[j],inner,left[j+1]-left[j]-space,bar,12,cols[j]);
        head->style = DmCell_Header;
        head->align = j == 1;
        head->off = !j && (!host || !dm.free);
    }
    const float first = inner+bar+space, row_gap = 3;
    const float pitch = (actions-space-first+row_gap)/DmMaxRealms, row_h = pitch-row_gap;
    int row = 0;
    for (int team = 1; team <= DmMaxRealms; ++team)
        for (int i = 0; i < r->count; ++i)
            if (r->member[i].team == team) dm.slot_order[row++] = r->member[i].slot;
    for (int i = 0; i < board->count && row < board->count; ++i)
        if (dm_slot(i) < 0) dm.slot_order[row++] = i;
    int previous = -1;
    for (row = 0; row < board->count; ++row) {
        const int slot = dm.slot_order[row], idx = dm_slot(slot);
        const struct DmMember *m = idx < 0 ? NULL : &r->member[idx];
        const int team = m ? m->team : 0;
        const float top = first+row*pitch;
        if (team != previous && row) CELL(0,left[0],top-2,roster,1,0,NULL,DmCell_Line);
        previous = team;
        const int style = idx == dm_room.self ? DmCell_Own : DmCell_Row;
        const TbBool edit = m && (idx == dm_room.self || (host && m->bot));
        const int id = FmI_Slot+4*slot;
        char *label = dm.names[row];
        if (!m) snprintf(label,sizeof(dm.names[row]),"%s",world_text((r->closed & (1u<<slot)) ? "Empty" : "Open"));
        else if (m->bot) snprintf(label,sizeof(dm.names[row]),"%s %d",world_text("AI"),slot);
        else SDL_strlcpy(label,m->name,sizeof(dm.names[row]));
        struct FmEl *cell = ADD(FmK_DmCell,id,left[0],top,left[1]-left[0]-space,row_h,12,label);
        cell->align = 0;
        cell->style = style; cell->off = !host || slot == 0;
        if (m) snprintf(dm.team[row],sizeof(dm.team[row]),"%d",team);
        for (int j = 1; j < 4; ++j) {
            const char *text = !m || j == 1 ? NULL : j == 3 ? dm.team[row] :
                m->faction ? world_text("Undead") : world_text("Keeper");
            cell = ADD(FmK_DmCell,id+j,left[j],top,left[j+1]-left[j]-space,row_h,12,text);
            cell->align = 0;
            cell->style = (m && j == 1) ? DmCell_Swatch+idx : style;
            cell->off = !edit;
        }
    }
    /* The last row inside each panel shares a baseline with the chat composer. */
    const float rulesw = roster*.39f, rolew = roster*.35f;
    BTN(FmI_DmOptions,left[0],actions,rulesw,bar,world_text("Game Rules"));
    ADD(FmK_Label,0,left[0]+rulesw+space,actions,roster-rulesw-rolew-2*space,bar,12,world_text("AI style"));
    BTN(FmI_DmRole,left[0]+roster-rolew,actions,rolew,bar,dm_role(r->style))->off = !host;

    CELL(0,mapx,panel_top,mapw,panel_end-panel_top,0,NULL,DmCell_Frame);
    const float border = ceilf(dm_corner()*.4f)/u, controls = mapw-2*pad;
    const TbBool custom = dm.map_type == DmMapCustom, seeded = dm.map_type == DmMapSeed;
    const int fields = custom ? 3 : 4;
    const float caption = 23, preview = min(controls,actions-inner-fields*bar-(fields+1)*space-caption);
    const float side = preview-2*border, mx = mapx+(mapw-side)/2, my = inner+border;
    ADD(FmK_DmMap,0,mx,my,side,side,0,NULL);
    const float pin_size = min(22.f,side*15/max(1,board->side));
    const float marker = min(pin_size,max(10.f,side*8/max(1,board->side)));
    for (int i = 0; i < board->count; ++i) {
        const int who = dm_occupant(i+1);
        const float cx = mx+side*(board->inset+board->x[i]*WG_CHUNK+8.5f)/board->side;
        const float cy = my+side*(board->inset+board->y[i]*WG_CHUNK+8.5f)/board->side;
        if (who >= 0) snprintf(dm.order[i],sizeof(dm.order[i]),"%d",r->member[who].order);
        struct FmEl *pin = ADD(FmK_DmPin,FmI_Pin+i,cx-pin_size/2,cy-pin_size/2,pin_size,pin_size,marker*.50f,who >= 0 ? dm.order[i] : NULL);
        pin->style = who < 0 ? 7 : DmSeatBase+who;
        pin->off = dm_spot_target(i+1) < 0;
    }
    const float settings = inner+preview+caption;
    const char *caption_text = custom ? r->map : dm.size;
    if (seeded && host && *dm.seed && !dm_seed_value()) caption_text = world_text("Enter a number from 1 to 99999999");
    const float badge = custom && !strcmp(r->map,"The Forgotten Temple") ? 73 : 0;
    const float info_w = custom && dm_has_credits(&dm_room.credits) ? caption : 0;
    ADD(FmK_Note,0,mapx+pad,inner+preview,controls-badge-info_w,caption,12,caption_text);
    if (info_w) CELL(FmI_DmInfo,mapx+pad+controls-badge-info_w,inner+preview,info_w,caption,13,"i",DmCell_Info);
    if (badge) CELL(0,mapx+pad+controls-badge,inner+preview+3,badge,caption-6,10,world_text("New map"),DmCell_NewMap);
    const float field_h = min(bar*1.35f,(actions-settings-(fields+1)*space)/fields);
    const float step = (actions-settings+field_h)/(fields+1);
    const float labelw = controls*.36f, fieldx = mapx+pad+labelw+space;
    const char *map_labels[] = {world_text("Map Type"),world_text("Map size"),world_text(custom ? "Players" : "Biome"),world_text("Resources")};
    if (custom) {
        snprintf(dm.side_label,sizeof(dm.side_label),"%d x %d",board->side,board->side);
        snprintf(dm.capacity,sizeof(dm.capacity),"%d / %d",r->count,board->count);
    } else snprintf(dm.side_label,sizeof(dm.side_label),world_text("%lu slabs"),
        (unsigned long)(dm.slider_side ? dm.slider_side : board->side));
    const char *values[] = {custom ? world_text("Custom") : seeded ? world_text("Seed") : world_text("Procedural"),
        dm.side_label,custom ? dm.capacity : dm_biome_label(board->biome),dm_resource_label(dm_resources(&dm_room.rules.generation))};
    const int ids[] = {FmI_MapType,FmI_DmSize,FmI_Biome,FmI_DmResources};
    for (int i = 0; i < fields; ++i) {
        const float fieldy = settings+(i+1)*step-field_h;
        struct FmEl *label = ADD(FmK_Label,0,mapx+pad+space,fieldy,labelw-space,field_h,12,map_labels[i]);
        label->align = 0;
        if (custom && i) {
            ADD(FmK_Label,0,fieldx,fieldy,controls-labelw-space,field_h,12,values[i])->align = 0;
            continue;
        }
        label->off = seeded && i != 0;
        struct FmEl *field = ADD(FmK_DmCell,ids[i],fieldx,fieldy,controls-labelw-space,field_h,12,values[i]);
        field->style = DmCell_Choice;
        field->align = 0;
        field->off = !host || label->off;
    }
    if (custom) {
        BTN(FmI_SelectMap,mapx+pad,actions,controls,bar,world_text("Select map"))->off = !host;
    } else if (seeded) {
        dm_seed_controls(p,x+(mapx+pad)*u,y+actions*u,controls*u,bar*u,u);
    } else {
        BTN(FmI_DmRoll,mapx+pad,actions,controls,bar,world_text("New seed"))->off = !host;
    }
    struct FmEl *ready_button = ADD(FmK_DmCell,FmI_Ready,0,height-footer,chatw,footer,14,
        mine->ready ? world_text("Unready") : world_text("Ready"));
    ready_button->text2 = dm.title;
    ready_button->off = !dm_map_ready() && !mine->ready;
    ready_button->style = mine->ready || ready_button->off ? UmB_Normal : UmB_Primary;
    BTN(FmI_DmBack,tx,height-footer,tw,footer,world_text("Back"));
    struct FmEl *start = BTN(FmI_DmStart,mapx,height-footer,mapw,footer,world_text("Start match"));
    start->off = !dm_can_start() || !dm_map_ready();
    if (!start->off) start->style = UmB_Primary;
    /* When the IME appears, give chat all of the unobscured space. */
    float top = panel_top, bottom = panel_end, cw = chatw;
    const int ime = fm_input_is_mine() ? chat_keyboard_height(true) : 0;
    if (ime > 0) {
        p->n = 0;
        top = (box.y0+4-y)/u;
        bottom = (min(box.y1,MyScreenHeight-ime)-5-y)/u;
        cw = width;
        if (fm_id(input_button) == FmI_DmSeed) {
            const float middle = (top+bottom)/2, w = min(420.f,cw-2*pad), l = (cw-w)/2;
            CELL(0,l-pad,middle-bar-pad,w+2*pad,2*(bar+pad),0,NULL,DmCell_Frame);
            ADD(FmK_Label,0,l,middle-bar,w,bar,13,world_text("Enter a number from 1 to 99999999"));
            dm_seed_controls(p,x+l*u,y+middle*u,w*u,bar*u,u);
            return;
        }
    }
    const float chat_bar = min(bar,(bottom-top-2*pad)*.30f);
    const float line = bottom-pad-chat_bar, chat_inner = cw-2*pad;
    const float send = min(109.f,chat_inner*.42f);
    CELL(0,0,top,cw,bottom-top,0,NULL,DmCell_Frame);
    BTN(FmI_General,pad,top+pad,(chat_inner-space)/2,chat_bar,world_text("General"))->style = !dm.tab_chat ? UmB_Primary : 0;
    BTN(FmI_TeamChat,(cw+space)/2,top+pad,(chat_inner-space)/2,chat_bar,world_text("Team"))->style = dm.tab_chat ? UmB_Primary : 0;
    dm.chat_rows = max(0,(int)((line-top-pad-chat_bar-2*space)/17));
    const float text_w = chat_inner-2*space;
    int n = dm_wrap(dm_room.lines[dm.tab_chat],text_w*u,12*u);
    const float gutter = n > dm.chat_rows ? 13 : 0;
    if (gutter) n = dm_wrap(dm_room.lines[dm.tab_chat],(text_w-gutter)*u,12*u);
    dm.scroll = max(0,min(dm.scroll,min(n,32)-dm.chat_rows));
    const struct FmBox history = {x+pad*u,y+(top+pad+chat_bar+space)*u,x+(cw-pad)*u,y+(line-space)*u};
    dm_scrollbar(p,history,10*u,17*u,min(n,32),dm.chat_rows,min(n,32)-dm.chat_rows-dm.scroll);
    for (int i = 0; i < dm.chat_rows; ++i) {
        int index = n-1-i-dm.scroll;
        if (index < max(0,n-32)) break;
        ADD(FmK_Label,0,pad+space,line-space-(i+1)*17,text_w-gutter,17,12,dm.chat_rows_text[index%32])->align = 0;
    }
    ADD(FmK_Input,FmI_Chat,pad,line,chat_inner-send-space,chat_bar,12,dm.line)->text2 = world_text("Type a message");
    BTN(FmI_Send,cw-pad-send,line,send,chat_bar,world_text("Send Message"));
    if (dm.dropdown) dm_dropdown_layout(p,box);
}

static void dm_dropdown_layout(struct FmPage *p, struct FmBox box)
{
    const struct DmRoster *r = &dm_room.roster;
    const struct DmBoard *board = &dm_room.board;
    const float sw = box.x1-box.x0, sh = box.y1-box.y0;
    const float u = fminf(sw/700,sh/540), margin = 10, pad = 6, space = 4;
    const float x = box.x0+margin*u, y = box.y0+margin*u;
    const float width = sw/u-2*margin, height = sh/u-2*margin;
    const char *items[DmMaxRealms+1] = {0};
    static char digits[DmMaxRealms][4];
    int count = 0;
    int anchor = FmI_MapType;
    if (dm.dropdown <= DropTeam) anchor = FmI_Slot+dm.popup_slot*4+dm.dropdown-DropSlot;
    switch (dm.dropdown) {
    case DropRuleset:
        anchor = FmI_DmRuleset;
        items[count++] = world_text("Classic");
        items[count++] = world_text("Endless");
        break;
    case DropBulk: {
        const char *labels[] = {world_text("Open"),world_text("AI"),world_text("Empty")};
        const int totals[] = {dm.free-dm.ai-dm.empty,dm.ai,dm.empty};
        for (int i = 0; i < 3; ++i) {
            snprintf(digits[i],sizeof(digits[i]),"%d",totals[i]);
            items[count++] = labels[i];
        }
        anchor = FmI_DmBulk;
        break;
    }
    case DropAICount: case DropOpenCount: case DropEmptyCount: {
        for (int i = 0; i <= dm.free; ++i) {
            snprintf(digits[i],sizeof(digits[i]),"%d",i);
            items[count++] = digits[i];
        }
        anchor = FmI_DmBulk;
        break;
    }
    case DropSlot:
        items[count++] = world_text("Open"); items[count++] = world_text("AI"); items[count++] = world_text("Empty"); break;
    case DropColour:
        count = DmFamilies;
        for (int i = 0; i < count; ++i) dm_colour_rgb(i,0,dm.swatches[DmMaxRealms+i]);
        break;
    case DropFaction: items[count++] = world_text("Keeper"); items[count++] = world_text("Undead"); break;
    case DropTeam:
        for (int i = 0; i < DmMaxRealms; ++i) {
            snprintf(digits[i],sizeof(digits[i]),"%d",i+1); items[count++] = digits[i];
        }
        break;
    case DropType: items[count++] = world_text("Procedural"); items[count++] = world_text("Custom"); items[count++] = world_text("Seed"); break;
    case DropResources:
        anchor = FmI_DmResources;
        for (int i = 0; i < DmResourcesCount; ++i) items[count++] = dm_resource_label(i);
        break;
    case DropBiome: for (int i = 0; i <= WgB_COUNT; ++i) items[count++] = dm_biome_label(i); anchor = FmI_Biome; break;
    case DropAI: for (int i = 0; i < 3; ++i) items[count++] = dm_role(i); anchor = FmI_DmRole; break;
    case DropMapInfo: {
        const struct FmEl *button = fm_find(p,FmI_DmInfo);
        if (!button) { dm.dropdown = 0; return; }
        const struct DmMapCredits *c = &dm_room.credits;
        const char *labels[] = {"Author","Version","Created","Updated","Date"};
        const char *values[] = {c->author,c->version,c->created,c->updated,c->date};
        for (size_t i = 0; i < SDL_arraysize(values); ++i) count += values[i][0] != 0;
        const char *description = install_info.lang_id == Lang_Spanish && c->description_es[0] ?
            c->description_es : c->description;
        if (!*description) description = c->description_es;
        const float w = *description ? 316 : 254, line = 23, leading = 16;
        int rows = 0;
        while (*description && rows < (int)SDL_arraysize(dm.description_rows)) {
            char *row = dm.description_rows[rows++];
            if (rows == (int)SDL_arraysize(dm.description_rows)) {
                SDL_strlcpy(row,description,sizeof(dm.description_rows[0]));
                break;
            }
            description = dm_wrap_line(description,row,sizeof(dm.description_rows[0]),(w-2*pad-6)*u,11*u);
        }
        const float h = 2*pad+line*(count+1)+space+(rows ? rows*leading+2*space : 0);
        const float l = width-w-pad, t = max(0.f,(button->r.y0-y)/u-h-space);
        p->first_input = p->n;
        dm.list = (struct DmList){0};
        CELL(0,l,t,w,h,0,NULL,DmCell_Popup);
        ADD(FmK_Heading,0,l+pad,t+pad,w-2*pad,line,14,r->map);
        CELL(0,l+pad,t+pad+line,w-2*pad,1,0,NULL,DmCell_Line);
        float top = t+pad+line+space;
        for (size_t i = 0; i < SDL_arraysize(values); ++i) {
            if (!values[i][0]) continue;
            ADD(FmK_Note,0,l+pad,top,86,line,11,world_text(labels[i]))->align = 0;
            ADD(FmK_Label,0,l+pad+90,top,w-2*pad-90,line,12,values[i])->align = 2;
            top += line;
        }
        if (rows) {
            if (count) CELL(0,l+pad,top+space,w-2*pad,1,0,NULL,DmCell_Line);
            top += 2*space;
            for (int i = 0; i < rows; ++i)
                ADD(FmK_Label,0,l+pad+3,top+i*leading,w-2*pad-6,leading,11,dm.description_rows[i])->align = 0;
        }
        return;
    }
    case DropMaps: {
        /* Keep the preview visible and use the height above the bottom buttons. */
        const struct FmEl *button = fm_find(p,FmI_SelectMap);
        if (!button) { dm.dropdown = 0; return; }
        const int start = dm.category == DmCatalogClassic ? dm.native_count : 0;
        count = dm.category == DmCatalogClassic ? dm.map_count-start : dm.native_count;
        const int visible = min(count,12);
        dm.offset = max(0,min(dm.offset,count-visible));
        const float w = 362, row = 30, gap = 3, tab = 31;
        const float h = 2*pad+tab+visible*(row+gap);
        const float l = max(0.f,(button->r.x0-x)/u-w-2*pad);
        const float t = (button->r.y1-y)/u-h;
        p->first_input = p->n;
        CELL(0,l,t,w,h,0,NULL,DmCell_Popup);
        const float half = (w-2*pad-space)/2;
        struct FmEl *native = BTN(FmI_DmNative,l+pad,t+pad,half,tab,world_text("Deathmatch"));
        struct FmEl *classic = BTN(FmI_DmClassic,l+pad+half+space,t+pad,half,tab,world_text("Classic"));
        native->off = !dm.native_count;
        classic->off = dm.map_count == dm.native_count;
        (dm.category == DmCatalogClassic ? classic : native)->style = UmB_Primary;
        const float top = t+pad+tab+gap;
        const struct FmBox area = {x+(l+pad)*u,y+top*u,x+(l+w-pad)*u,y+(t+h-pad)*u};
        dm_scrollbar(p,area,14*u,(row+gap)*u,count,visible,dm.offset);
        for (int i = 0; i < visible; ++i) {
            const int index = start+dm.offset+i;
            const struct DmMapInfo *info = dm_map_info(index);
            snprintf(dm.map_rows[i],sizeof(dm.map_rows[i]),"%s    %d x %d    %s %d",
                info->title,info->side,info->side,world_text("Players"),info->players);
            const float row_width = w-2*pad-(count > visible ? 18 : 0);
            const float row_y = top+i*(row+gap);
            const TbBool featured = info->category == DmCatalogDeathmatch && !strcmp(info->title,"The Forgotten Temple");
            struct FmEl *option = ADD(FmK_DmCell,FmI_Choice+i,l+pad,row_y,row_width,row,12,dm.map_rows[i]);
            if (featured && info->players >= r->count) {
                option->text2 = world_text("New map");
            }
            option->off = info->players < r->count;
            option->style = !option->off && !strcmp(dm_room.map_key,dm_map_key(index)) ? DmCell_Own : DmCell_Choice;
            option->align = 0;
        }
        return;
    }
    }
    const struct FmEl *trigger = fm_find(p,anchor);
    if (!trigger || count <= 0) { dm.dropdown = 0; return; }
    /* Only the popup registers buttons. Disabled buttons still intercept mouse
     * hits in the engine, and changing off would also restyle the whole page. */
    p->first_input = p->n;
    /* The trigger never moves. Clip to whole options in the space BELOW it.
     * Half-size rows at desktop scale, with a legible floor on small screens. */
    const float scale = max(.5f,.60f/u), inset = pad*scale, sep = space*scale;
    const float item_h = 32*scale, stride = item_h+sep;
    const float top_y = (trigger->r.y1-y)/u+sep;
    const float room = height+margin-2-top_y-2*inset;
    const int capacity = (int)((room+sep)/stride);
    const int visible = max(1,min(count,min(capacity,FmI_ChoiceEnd-FmI_Choice)));
    dm.offset = min(dm.offset,count-visible);
    const float list_h = visible*stride-sep;
    const float popup_h = 2*inset+list_h;
    const float gutter_w = visible < count ? 20*scale : 0;
    const float pw = max(124.f,(trigger->r.x1-trigger->r.x0)/u-2*pad)*scale;
    const float full_w = pw+2*inset+gutter_w;
    const float px = min((trigger->r.x0-x)/u,width-full_w)+inset, py = top_y+inset;
    CELL(0,px-inset,top_y,full_w,popup_h,0,NULL,DmCell_Popup);
    const struct FmBox list = {x+px*u,y+py*u,x+(px+pw+gutter_w)*u,y+(py+list_h)*u};
    dm_scrollbar(p,list,16*scale*u,stride*u,count,visible,dm.offset);
    for (int i = 0; i < visible; ++i) {
        const int index = dm.offset+i;
        const char *label = items[index];
        struct FmEl *option = ADD(FmK_DmCell,FmI_Choice+i,px,py+i*stride,pw,item_h,14*scale,label);
        option->style = dm.dropdown == DropColour ? DmCell_Swatch+DmMaxRealms+index : DmCell_Choice;
        option->align = dm.dropdown == DropTeam || dm.dropdown >= DropOpenCount;
        if (dm.dropdown == DropBulk) option->text2 = digits[index];
        option->off = dm.dropdown == DropSlot && index == 1 && dm_slot(dm.popup_slot) < 0 && r->count >= board->count;
    }
#undef CELL
#undef ADD
#undef BTN
}
