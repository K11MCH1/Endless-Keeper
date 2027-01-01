/** @file front_dm_maps.inc
 * Host's custom map window. Reuse the team sheet's buttons while it is hidden.
 * Only the visible rows need a preview, regardless of the installed pack size.
 */
enum { DmPulseMs = 280, DmPulseMask = 31, DmCardActive = 32, DmStarHot = 64, DmStarSaved = 128 };
static struct DmThumbnail {
    uint32_t checksum;
    int side, target;
    TbBool reveal;
    uint8_t pixels[DmMaxSide*DmMaxSide];
} dm_thumbnails[DmVisibleMaps];

/* The browser uses flat overview colours. The lobby and live Full Map
 * still use the parchment palette and the current players' actual colours. */
enum { DmInkFloor = WgS_COUNT, DmInkHeart = DmInkFloor+DmSeatLimit, DmInkCount = DmInkHeart+DmSeatLimit };
static const uint8_t dm_map_inks[DmInkCount][3] = {
    [WgS_Rock] = {20,18,16}, [WgS_Earth] = {92,66,42}, [WgS_Path] = {150,128,100},
    [WgS_Water] = {40,110,170}, [WgS_Ice] = {140,215,235}, [WgS_Lava] = {255,90,0},
    [WgS_Gold] = {225,185,40}, [WgS_DenseGold] = {255,211,44}, [WgS_Gems] = {0,255,240},
    [WgS_Portal] = {255,0,255},
    // Claimed floor and Heart pairs, including the second set of eight hues.
    [DmInkFloor] = {100,20,15}, {25,40,110}, {20,85,25}, {110,100,20},
        {75,30,95}, {42,41,48}, {127,65,15}, {117,117,117},
        {119,36,62}, {21,82,120}, {54,113,15}, {134,93,12},
        {74,47,121}, {68,65,74}, {126,47,24}, {105,115,132},
    [DmInkHeart] = {200,40,30}, {50,80,220}, {40,170,50}, {220,200,40},
        {150,60,190}, {86,83,99}, {255,130,30}, {235,235,235},
        {247,78,130}, {48,168,247}, {120,225,45}, {255,183,35},
        {162,104,245}, {137,132,149}, {252,94,55}, {204,225,255},
};

static void dm_make_thumbnail(struct DmThumbnail *thumb, const struct DmBoard *board,
    const struct DmMapMetadata *meta)
{
    // Sample the same sealed terrain, Heart clearings and portals as the match.
    struct DmArena arena = {.side = board->side, .left = -DmHome, .top = -DmHome};
    for (int i = 0; i < board->count; ++i)
        arena.seats[i] = (struct DmSpot){board->x[i],board->y[i]};
    wg_dm_preview(board,&arena,board->count,thumb->reveal,thumb->pixels);
    for (int i = 0; i < board->count; ++i) {
        const int colour = meta->start_colour[i] ? meta->start_colour[i]-1 : i;
        const int x = board->x[i]*WG_CHUNK+DmHome, y = board->y[i]*WG_CHUNK+DmHome;
        for (int dy = -2; dy <= 2; ++dy)
            for (int dx = -2; dx <= 2; ++dx) {
                uint8_t *pixel = &thumb->pixels[(y+dy)*board->side+x+dx];
                if (*pixel == WgS_Heart) *pixel = DmInkHeart+colour;
                else if (*pixel == WgS_Claimed) *pixel = DmInkFloor+colour;
            }
    }
    thumb->side = board->side;
}

static int dm_ink_priority(uint8_t ink)
{
    if (ink >= DmInkHeart) return 5;
    if (ink == WgS_Portal || ink == WgS_Gems) return 4;
    if (ink >= DmInkFloor || ink == WgS_Gold || ink == WgS_DenseGold) return 3;
    return ink == WgS_Earth || ink == WgS_Rock ? 1 : 2;
}

/* Retain the downsampled image across hover and selection repaints.
 * Rebuild from the board if the layout or reveal setting changes. */
static void dm_reduce_thumbnail(struct DmThumbnail *thumb)
{
    const int n = thumb->side;
    const int size = thumb->target;
    if (size >= n) return;
    // Subpixel veins and starts must survive even the smallest view.
    uint8_t reduced[DmMaxSide*DmMaxSide];
    for (int row = 0; row < size; ++row)
        for (int col = 0; col < size; ++col) {
            uint8_t ink = thumb->pixels[((2*row+1)*n/(2*size))*n+(2*col+1)*n/(2*size)];
            for (int j = row*n/size; j < (row+1)*n/size; ++j)
                for (int i = col*n/size; i < (col+1)*n/size; ++i) {
                    const uint8_t slab = thumb->pixels[j*n+i];
                    if (dm_ink_priority(slab) > dm_ink_priority(ink)) ink = slab;
                }
            reduced[row*size+col] = ink;
        }
    memcpy(thumb->pixels,reduced,size*size);
    thumb->side = size;
}

static float dm_thumbnail_side(const struct FmEl *e)
{
    const float w = e->r.x1-e->r.x0, h = e->r.y1-e->r.y0, u = e->px;
    if (dm.picker.view > DmvSmall) return h-10*u;
    return min(w-10*u,h-min(h*.23f,24*u)-min(h*.20f,21*u));
}

static int dm_map_compare(const void *lhs, const void *rhs)
{
    const struct DmMapInfo *a = dm_map_info(*(const int *)lhs);
    const struct DmMapInfo *b = dm_map_info(*(const int *)rhs);
    int cmp = 0;
    switch (dm.picker.sort) {
    case DmsPlayers: cmp = a->players-b->players; break;
    case DmsAuthor: cmp = SDL_strcasecmp(a->meta.author,b->meta.author); break;
    case DmsDate: cmp = strcmp(a->meta.created,b->meta.created); break;
    }
    if (!cmp) cmp = SDL_strcasecmp(a->name,b->name);
    if (!cmp) cmp = (a->checksum > b->checksum) - (a->checksum < b->checksum);
    return dm.picker.reverse ? -cmp : cmp;
}

static void dm_picker_list(void)
{
    struct DmPicker *q = &dm.picker;
    memset(q->totals,0,sizeof(q->totals));
    q->count = 0;
    for (int i = 0; i < dm.map_count; ++i) {
        const struct DmMapInfo *m = dm_map_info(i);
        ++q->totals[m->group];
        if (m->favorite) ++q->totals[DmFavorites];
        if (q->group == m->group || (q->group == DmFavorites && m->favorite))
            q->indices[q->count++] = i;
    }
    qsort(q->indices,q->count,sizeof(q->indices[0]),dm_map_compare);
}

static void dm_picker_open(void)
{
    if (!dm_room.host || dm_room.loading) return;
    struct DmPicker *q = &dm.picker;
    dm.info[0] = 0;
    dm.map_count = dm_browse_maps();
    q->open = true;
    q->selected = -1;
    q->current = SDL_crc32(0,&dm_room.board,sizeof(dm_room.board));
    dm_picker_list();
    if (!q->count && q->group != DmFavorites && dm.map_count) {
        q->group = dm_room.map_group;
        q->first = 0;
        dm_picker_list();
    }
}

static void dm_picker_close(void)
{
    dm.picker.open = false;
    dm.dropdown = dm.offset = 0;
    dm.list = (struct DmList){0};
    dm.dragging = false;
}

static void dm_picker_sort(int choice)
{
    struct DmPicker *q = &dm.picker;
    if (!q->open || choice < 0 || choice >= DmsCount) return;
    q->reverse = q->sort == choice && !q->reverse;
    q->sort = choice;
    dm_picker_list();
    q->first = 0;
}

/* The top right of a card is a separate target, even on an undersized map. */
static float dm_star_size(const struct FmEl *e)
{
    const float h = e->r.y1-e->r.y0;
    return min(27*e->px,h*(dm.picker.view <= DmvSmall ? .24f : .57f));
}

static TbBool dm_over_star(const struct FmEl *e, int x, int y)
{
    const float s = dm_star_size(e);
    return dm_contains(e->r,x,y) && x >= e->r.x1-s && y < e->r.y0+s;
}

static void dm_picker_click(int id, int x, int y)
{
    struct DmPicker *q = &dm.picker;
    if (!dm_room.host || q->selected >= 0) return;
    dm.info[0] = 0;
    if (id == FmI_DmBack) { dm_picker_close(); return; }
    const struct FmEl *e = fm_find(fm_page(),id);
    if (!e || e->off) return;
    if (dm.dropdown) { dm_action(id); return; }
    if (id == FmI_DmRole) {
        dm.offset = 0;
        dm.dropdown = DropSort;
    } else if (id >= FmI_DmTab && id < FmI_DmTab+DmMapTabs) {
        q->group = id-FmI_DmTab;
        q->first = 0;
        dm_picker_list();
    } else if (e->kind == FmK_DmCard) {
        const int index = q->visible[id-FmI_Slot];
        if (dm_over_star(e,x,y)) {
            if (!dm_toggle_favorite(index)) dm_error("Could not save favorites");
            dm_picker_list();
        } else if (dm_map_info(index)->players < dm_room.roster.count) {
            dm_error("Not enough starting points");
        } else {
            q->clicked = LbTimerClock();
            q->selected = index;
        }
    }
}

static void dm_picker_tick(void)
{
    struct DmPicker *q = &dm.picker;
    if (LbTimerClock()-q->clicked >= DmPulseMs) {
        // The roster may have grown while the host was browsing.
        if (dm_map_info(q->selected)->players < dm_room.roster.count)
            dm_error("Not enough starting points");
        else if (dm_select_map(q->selected)) {
            dm.map_type = DmMapCustom;
            dm_picker_close();
        } else dm_error("Map unavailable");
        q->selected = -1;
    }
    fm_changed();
}

static void dm_picker_layout(struct FmPage *p, struct FmBox box)
{
    struct DmPicker *q = &dm.picker;
    const float w = box.x1-box.x0, h = box.y1-box.y0;
    const float u = min(w/700,h/540);
    p->u = u*.65f;
    const float l = box.x0+18*u, r = box.x1-18*u, t = box.y0+16*u;
    const float gap = 7*u, bar = 32*u;
    fm_add(p,FmK_DmCell,0,l-10*u,t-9*u,r+10*u,box.y1-7*u,0,NULL)->style = DmCell_Frame;
    fm_add(p,FmK_Button,FmI_DmBack,l,t,l+88*u,t+bar,13*u,world_text("Back"));
    fm_add(p,FmK_Heading,0,l+96*u,t,r-264*u,t+bar,(dm.info[0] ? 14 : 22)*u,
        dm.info[0] ? dm.info : world_text("Select map"));
    snprintf(q->sort_label,sizeof(q->sort_label),"%s  %s",world_text("Sort"),world_text(dm_sorts[q->sort]));
    // "Content" on its own names a creature mood in the translation table.
    if (q->view == DmvContent)
        SDL_strlcpy(q->view_label,world_text("View  Content"),sizeof(q->view_label));
    else snprintf(q->view_label,sizeof(q->view_label),"%s  %s",world_text("View"),world_text(dm_views[q->view]));
    fm_add(p,FmK_DmCell,FmI_DmRole,r-258*u,t,r-147*u,t+bar,12*u,q->sort_label)->style = DmCell_Choice;
    fm_add(p,FmK_DmCell,FmI_DmSize,r-140*u,t,r,t+bar,12*u,q->view_label)->style = DmCell_Choice;
    const char *const tabs[] = {"Classic Maps","Community Maps","Developer's Maps","Favorites"};
    const float tw = (r-l+gap)/DmMapTabs;
    for (int i = 0; i < DmMapTabs; ++i) {
        snprintf(q->tabs[i],sizeof(q->tabs[i]),"%s   %d",world_text(tabs[i]),q->totals[i]);
        struct FmEl *tab = fm_add(p,FmK_Button,FmI_DmTab+i,l+i*tw,t+bar+gap,
            l+(i+1)*tw-gap,t+2*bar+gap,13*u,q->tabs[i]);
        if (i == q->group) tab->style = UmB_Primary;
    }
    const float y = t+2*bar+2.5f*gap, bottom = box.y1-17*u;
    if (!q->count) {
        fm_add(p,FmK_Note,0,l,y,r,bottom,16*u,world_text(q->group == DmFavorites ?
            "Select a star to add a map to Favorites" : "No compatible maps"));
        return;
    }
    const int rows_by_view[] = {2,3,4,5,9,4,4,3};
    const int rows = rows_by_view[q->view];
    const float pitch = (bottom-y+gap)/rows;
    const float width = r-l-18*u;
    const TbBool grid = q->view <= DmvSmall;
    const float grid_pitch = max(80.f,pitch*(q->view == DmvSmall ? 1.f : .84f));
    const int cols = grid ? min(DmVisibleMaps/rows,max(1,(int)roundf(width/grid_pitch))) :
        q->view == DmvTiles ? (width > 1000*u ? 3 : 2) : 1;
    const int total = (q->count+cols-1)/cols;
    q->first = min(q->first,max(0,total-rows));
    const float step = (width+gap)/cols;
    struct FmBox area = {l,y,r,bottom};
    dm_scrollbar(p,area,12*u,pitch,total,rows,q->first);
    for (int i = 0; i < cols*rows && q->first*cols+i < q->count; ++i) {
        const int index = q->indices[q->first*cols+i];
        q->visible[i] = index;
        const struct DmMapInfo *m = dm_map_info(index);
        const float x0 = l+(i%cols)*step, y0 = y+(i/cols)*pitch;
        struct FmEl *card = fm_add(p,FmK_DmCard,FmI_Slot+i,x0,y0,x0+step-gap,y0+pitch-gap,u,m->name);
        snprintf(q->players[m->players],sizeof(q->players[0]),world_text("%d Players"),m->players);
        card->text2 = q->players[m->players];
        if (index == q->selected) {
            const float age = min(1.f,(LbTimerClock()-q->clicked)/(float)DmPulseMs);
            card->style = 1+(int)(30*sinf(3.141593f*age));
        }
        if (m->favorite) card->style |= DmStarSaved;
        if (!dm.dropdown && dm_over_star(card,GetMouseX(),GetMouseY())) card->style |= DmStarHot;
        if (m->group == dm_room.map_group && m->checksum == q->current && !strcmp(m->name,dm_room.roster.map))
            card->style |= DmCardActive;
        card->align = m->players < dm_room.roster.count;
        // A scroll by one row should read only the newly exposed cards.
        q->cache[i] = (q->first*cols+i)%DmVisibleMaps;
        struct DmThumbnail *thumb = &dm_thumbnails[q->cache[i]];
        const uint32_t key = SDL_crc32(m->checksum,m->meta.start_colour,sizeof(m->meta.start_colour));
        const TbBool reveal = dm_resources_shown(&dm_room.rules);
        const int target = max(1,(int)dm_thumbnail_side(card));
        if (!thumb->side || thumb->checksum != key || thumb->reveal != reveal || thumb->target != target) {
            struct DmBoard b;
            thumb->side = 0;
            if (dm_read_board(index,&b)) {
                thumb->reveal = reveal;
                thumb->target = target;
                dm_make_thumbnail(thumb,&b,&m->meta);
                dm_reduce_thumbnail(thumb);
                thumb->checksum = key;
            }
        }
    }
}

static void dm_paint_star(struct UiCanvas *c, float x, float y, float radius, TbBool filled)
{
    float xy[40];
    const int contours[] = {10,10};
    for (int i = 0; i < 20; ++i) {
        const float angle = (i%10)*.62831853f;
        const float r = radius*(i%2 ? .48f : 1.f)*(i < 10 ? 1.f : .64f);
        xy[2*i] = x+sinf(angle)*r;
        xy[2*i+1] = y-cosf(angle)*r;
    }
    if (c) {
        ui_fill_path(c,xy,contours,filled ? 1 : 2,filled ? UIC(255,214,38,255) : UM_SOFT);
        return;
    }
    // The indexed renderer uses the same even-odd contours.
    const TbPixel col = LbPaletteFindColour(frontend_palette,filled ? 63 : 53,filled ? 54 : 48,filled ? 8 : 40);
    for (int row = (int)(y-radius); row < y+radius; ++row) {
        int ends[20], n = 0;
        for (int i = 0; i < (filled ? 10 : 20); ++i) {
            const int j = (i%10 == 9) ? i-9 : i+1;
            const float a = xy[2*i+1], b = xy[2*j+1];
            if ((a > row) == (b > row)) continue;
            const int at = roundf(xy[2*i]+(row-a)*(xy[2*j]-xy[2*i])/(b-a));
            int k = n++;
            while (k && ends[k-1] > at) { ends[k] = ends[k-1]; --k; }
            ends[k] = at;
        }
        for (int j = 1; j < n; j += 2)
            LbDrawBox(ends[j-1],row,max(1,ends[j]-ends[j-1]),1,col);
    }
}

static void dm_card_description(struct UiCanvas *c, const struct DmMapMetadata *meta,
    float l, float t, float width, float h, float px)
{
    const char *s = dm_map_description(meta,get_language_lwrstr(install_info.lang_id));
    if (!*s) s = world_text("No description");
    else if (!strcmp(s,"Dungeon Keeper multiplayer level") || !strcmp(s,"Original Dungeon Keeper multiplayer level"))
        s = world_text("Dungeon Keeper multiplayer level");
    const int rows = max(1,(int)(h/(px*1.22f)));
    for (int i = 0; *s && i < rows; ++i) {
        char row[320];
        const int used = ui_text_line_bytes(UiF_Body,px,width,s,row,sizeof(row));
        if (!used) break;
        dm_cell_text(c,l,t+px*1.22f*i,width,px*1.22f,px,0,8,i+1 == rows ? s : row);
        s += used;
        while (*s == ' ') ++s;
    }
}

static void dm_card_details(struct UiCanvas *c, const struct DmMapMetadata *meta, float l, float t,
    float width, float h, float u)
{
    const char *values[] = {meta->author,meta->version,meta->created,meta->updated};
    const char *labels[] = {"Author","Version","Date","Updated"};
    const float fields[] = {0,.32f,.49f,.74f,1};
    const float line = h*.25f;
    for (int i = 0; i < 4; ++i) {
        char field[160];
        snprintf(field,sizeof(field),"%s  %s",world_text(labels[i]),*values[i] ? values[i] : "-");
        dm_cell_text(c,l+width*fields[i],t,width*(fields[i+1]-fields[i])-5*u,line,12*u,0,7,field);
    }
    dm_card_description(c,meta,l,t+line,width,h-line,12*u);
}

static void dm_paint_card(struct UiCanvas *c, const struct FmEl *e, float x, float y, int state)
{
    const int slot = e->id-FmI_Slot;
    const struct DmThumbnail *thumb = &dm_thumbnails[dm.picker.cache[slot]];
    const struct DmMapInfo *m = dm_map_info(dm.picker.visible[slot]);
    const float w = e->r.x1-e->r.x0, h = e->r.y1-e->r.y0, u = e->px;
    const int view = dm.picker.view;
    const TbBool grid = view <= DmvSmall;
    const TbBool hot = state == UmS_Hot || state == UmS_Down;
    const TbBool active = (e->style & DmCardActive) != 0;
    const float pulse = (float)(e->style & DmPulseMask)/DmPulseMask;
    const float r = dm_corner(), edge = max(1.f,u*(.7f+(hot || active ? .7f : 0)+pulse*2.f));
    const float pad = 5*u;
    const int ink = e->align ? DmDisabled : 8;
    if (c) {
        UiColour top = hot ? UIC(112,42,21,255) : UIC(54,36,27,245);
        UiColour rim = pulse > 0 ? UM_GOLD_HI : hot ? UIC(255,128,46,255) : active ? UM_GOLD : UIC(114,79,51,225);
        ui_fill_rrect(c,x,y,x+w,y+h,r,top,UIC(19,12,10,248),false);
        ui_stroke_rrect(c,x,y,x+w,y+h,r,edge,rim);
    } else {
        dm_rect(NULL,x,y,x+w,y+h,hot || active || pulse ? 7 : 5);
        dm_rect(NULL,x+edge,y+edge,x+w-edge,y+h-edge,hot ? 11 : 9);
    }
    const float s = dm_star_size(e);
    const float title = min(h*.23f,24*u), foot = min(h*.20f,21*u);
    const float side = dm_thumbnail_side(e);
    const float left = grid ? x+(w-side)/2 : x+pad;
    const float top = grid ? y+title+(h-title-foot-side)*.5f : y+pad;
    dm_rect(c,left-u,top-u,left+side+u,top+side+u,hot ? 7 : 6);
    dm_paint_pixels(c,left,top,side,thumb->side,thumb->pixels,dm_map_inks);
    if (grid) {
        dm_cell_text(c,x+pad,y,w-pad-s,title,min(13*u,title*.64f),0,ink,e->text);
        dm_cell_text(c,x+pad,y+h-foot,w-2*pad,foot,min(11*u,foot*.67f),1,e->align ? DmDisabled : 7,e->text2);
    } else {
        const float l = left+side+10*u, width = x+w-l-s-pad;
        if (view == DmvList) {
            dm_cell_text(c,l,y,width*.72f,h,14*u,0,ink,e->text);
            dm_cell_text(c,l+width*.72f,y,width*.28f,h,12*u,2,7,e->text2);
        } else if (view == DmvTiles) {
            dm_cell_text(c,l,y+h*.1f,width,h*.3f,15*u,0,ink,e->text);
            dm_cell_text(c,l,y+h*.4f,width,h*.23f,12*u,0,7,e->text2);
            dm_cell_text(c,l,y+h*.63f,width,h*.23f,11*u,0,14,m->meta.author);
        } else if (view == DmvContent) {
            // Content gives the description more room than the Details columns.
            dm_cell_text(c,l,y+5*u,width*.67f,27*u,18*u,0,ink,e->text);
            dm_cell_text(c,l+width*.69f,y+5*u,width*.31f,27*u,13*u,2,7,e->text2);
            dm_cell_text(c,l,y+32*u,width*.67f,20*u,13*u,0,7,m->meta.author);
            dm_cell_text(c,l+width*.69f,y+32*u,width*.31f,20*u,12*u,2,14,
                m->meta.updated[0] ? m->meta.updated : m->meta.created);
            dm_card_description(c,&m->meta,l,y+57*u,width,h-61*u,14*u);
        } else {
            dm_cell_text(c,l,y+2*u,width*.73f,24*u,16*u,0,ink,e->text);
            dm_cell_text(c,l+width*.73f,y+2*u,width*.27f,24*u,12*u,2,7,e->text2);
            dm_card_details(c,&m->meta,l,y+27*u,width,h-30*u,u);
        }
    }
    dm_paint_star(c,x+w-s*.5f,y+s*.46f,s*.335f,e->style & (DmStarSaved|DmStarHot));
    if (c && pulse > 0)
        ui_fill_rrect(c,x,y,x+w,y+h,r,UIC(255,197,67,(int)(pulse*91)),UIC(255,116,26,(int)(pulse*65)),false);
}
