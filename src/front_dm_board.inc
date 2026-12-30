/** @file front_dm_board.inc
 * Endless Keeper: Deathmatch team sheet, map and channels. Shares front_main's layout and hit testing.
 */
enum DmDrop { DropSlot = 1, DropColour, DropFaction, DropTeam, DropType, DropSize, DropBiome, DropMaps, DropAI, DropBulk, DropOpenCount, DropAICount, DropEmptyCount };
static const char *dm_biome_label(int i)
{
    static const char *const keys[] = {"Random","earthen","rocky","volcanic","flooded","frozen","sandstone","crystal","ruins",
        "Lava Ocean","Water Ocean","Lava Rivers","Water Rivers","Dead Man's Land","Dark Forest"};
    _Static_assert(sizeof(keys)/sizeof(keys[0]) == WgB_COUNT+1, "Missing Deathmatch biome");
    return world_text(keys[i >= 0 && i <= WgB_COUNT ? i : 0]);
}

static const char *dm_role(int i)
{
    return i == DmS_Aggressive ? world_text("Aggressive") : i == DmS_Defensive ? world_text("Defensive") : world_text("Mixed");
}

static const char *dm_side_label(int i)
{
    snprintf(dm.amounts_label[i],sizeof(dm.amounts_label[i]),world_text("%lu slabs"),(unsigned long)(96+i*32));
    return dm.amounts_label[i];
}

static void dm_error(const char *key)
{
    snprintf(dm.info,sizeof(dm.info),"%s",world_text(key));
}

static void dm_choose(int i)
{
    const int menu = dm.dropdown;
    dm.dropdown = 0;
    const int seat = dm_slot(dm.popup_slot);
    struct DmRoster *r = &dm_room.roster;
    const struct DmBoard *b = &dm_room.board;
    switch (menu) {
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
        dm.custom = i;
        if (!i && r->custom) dm_generate_board(128,0,r->seed);
        if (i && !r->custom) {
            dm.map_count = dm_list_maps();
            if (dm.map_count) {
                for (int k = 0; k < dm.map_count; ++k)
                    if (dm_select_map(k)) return;
            }
            dm_error(dm.map_count ? "Not enough starting points" : "No compatible maps");
        }
        break;
    case DropSize: dm_generate_board(96+32*i,b->biome,r->seed); break;
    case DropBiome: dm_generate_board(b->side,i,r->seed); break;
    case DropAI: r->style = i; dm_changed(false); break;
    case DropMaps:
        if (!dm_select_map(dm.offset+i)) dm_error("Not enough starting points");
        break;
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
    if (id == FmI_DmBulk) { dm.dropdown = DropBulk; return; }
    if (id >= FmI_Choice && id < FmI_ChoiceEnd) { dm_choose(id-FmI_Choice); return; }
    if (id >= FmI_Pin && id < FmI_Choice) {
        dm_command(DmcHeart,dm_spot_target(id-FmI_Pin+1),id-FmI_Pin+1);
        return;
    }
    if (id >= FmI_Slot && id < FmI_Pin) {
        dm.popup_slot = (id-FmI_Slot)/4;
        dm.dropdown = DropSlot+(id-FmI_Slot)%4;
        return;
    }
    switch (id) {
    case FmI_DmLess: dm.offset = max(0,dm.offset-10); break;
    case FmI_DmMore: if (dm.offset+10 < dm.map_count) dm.offset += 10; break;
    case FmI_DmSize: dm.dropdown = DropSize; break;
    case FmI_DmRole: dm.dropdown = DropAI; break;
    case FmI_Biome: dm.dropdown = DropBiome; break;
    case FmI_MapType: dm.dropdown = DropType; break;
    case FmI_SelectMap:
        dm.map_count = dm_list_maps();
        dm.offset = 0;
        if (dm.map_count) dm.dropdown = DropMaps;
        else dm_error("No compatible maps");
        break;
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

static void dm_scroll_list(int x, int y, int delta)
{
    if (!delta) return;
    if (dm.editing) dm_option_action(delta > 0 ? FmI_DmNext : FmI_DmPrev);
    else if (dm.dropdown == DropMaps) dm_action(delta > 0 ? FmI_DmMore : FmI_DmLess);
    else if (!dm.dropdown && x >= dm.chat_area.x0 && x < dm.chat_area.x1 &&
        y >= dm.chat_area.y0 && y < dm.chat_area.y1) dm.scroll -= delta;
    fm_changed();
}

/* Use the exact visible cell on finger-down. The synthetic mouse release used
 * by other menus can land on a different row when the dropdown opens. */
static struct {
    int id, x, y, dy, pending;
    TbClockMSec down;
    TbBool active, moved, held;
} dm_touch;

TbBool front_dm_touch(int phase, int x, int y)
{
    if (phase < 0) { memset(&dm_touch,0,sizeof(dm_touch)); return false; }
    if (!dm.home || !dm.open || dm_room.active || frontend_menu_state != FeSt_SP_CREATE) return false;
    if (phase == 0) {
        if (ui_edit_menu_open() || front_main_holding()) return false;
        const struct FmPage *p = fm_page();
        memset(&dm_touch,0,sizeof(dm_touch));
        dm_touch.active = true;
        dm_touch.x = x; dm_touch.y = y; dm_touch.down = LbTimerClock();
        for (int i = p->n-1; i >= 0; --i) {
            const struct FmEl *e = &p->el[i];
            if (e->off || !e->id || x < e->r.x0 || x >= e->r.x1 || y < e->r.y0-1 || y >= e->r.y1+1) continue;
            dm_touch.id = e->id;
            break;
        }
    } else if (dm_touch.active) {
        const int slop = max(6,MyScreenHeight/55);
        dm_touch.dy = y-dm_touch.y;
        if (abs(dm_touch.dy) > slop || abs(x-dm_touch.x) > slop) dm_touch.moved = true;
        if (phase == 2) {
            dm_touch.active = false;
            if (!dm_touch.held) dm_touch.pending = 1;
        }
    } else return false;
    return true;
}

static void dm_process_touch(void)
{
    if (dm_touch.id == FmI_Chat && !dm_touch.moved && !dm_touch.held &&
        (dm_touch.active || dm_touch.pending) && LbTimerClock()-dm_touch.down >= 480) {
        if (!fm_input_is_mine()) fm_focus(FmI_Chat);
        ui_edit_context_at(dm_touch.x,dm_touch.y,min(MyScreenHeight-chat_keyboard_height(true),dm_touch.y));
        dm_touch.held = true;
        dm_touch.pending = 0;
        return;
    }
    if (!dm_touch.pending) return;
    dm_touch.pending = 0;
    if (dm_touch.moved) {
        if (abs(dm_touch.dy) > max(6,MyScreenHeight/55)) {
            int rows = max(1,abs(dm_touch.dy)*23/max(1,MyScreenHeight));
            dm_scroll_list(dm_touch.x,dm_touch.y,dm_touch.dy < 0 ? rows : -rows);
        }
        return;
    }
    if (dm_touch.id == FmI_Chat) {
        if (!fm_input_is_mine()) fm_focus(FmI_Chat);
        return;
    }
    if (!dm_touch.id) {
        if (fm_input_is_mine()) { input_button = NULL; LbStopTextInput(); }
        dm.dropdown = 0;
        fm_changed();
        return;
    }
    const struct FmPage *p = fm_page();
    for (int i = p->n-1; i >= 0; --i) {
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
                dm.custom = dm_room.roster.custom;
                if (dm.editing) dm.draft = dm_room.rules;
                /* Sorting never changes the slot the player is editing. */
                if (dm.dropdown && dm_slot(dm.popup_slot) != dm_room.self) dm.dropdown = 0;
            }
        }
    }
    dm_process_touch();
    if (!dm.home || dm_room.active) return;
    if (wheel_scrolled_up || wheel_scrolled_down) {
        dm_scroll_list(GetMouseX(),GetMouseY(),wheel_scrolled_up ? -2 : 2);
        wheel_scrolled_up = wheel_scrolled_down = false;
    }
    if (fm_input_is_mine()) return;
    if (lbKeyOn[KC_ESCAPE] || right_button_clicked) {
        lbKeyOn[KC_ESCAPE] = right_button_clicked = 0;
        if (dm.editing) dm_option_action(FmI_DmCancel);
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

static void dm_paint(struct UiCanvas *c, float x, float y, float side)
{
    const struct DmBoard *b = &dm_room.board;
    const float unit = side / max(1,b->side);
    dm_rect(c,x-2,y-2,x+side+2,y+side+2,7);
    for (int row = 0; row < b->side; ++row)
        for (int i = 0, j; i < b->side; i = j) {
            int offset = row*b->side;
            int t = b->ground[offset+i];
            for (j = i+1; j < b->side && b->ground[offset+j] == t; ++j) {}
            int color = t == WgS_Rock ? 1 : t == WgS_Water ? 2 : t == WgS_Ice ? 13 :
                t == WgS_Lava ? 3 : t == WgS_Gold || t == WgS_DenseGold || t == WgS_Gems ? 4 :
                t == WgS_Path ? 5 : 0;
            dm_rect(c,x+i*unit,y+row*unit,x+j*unit,y+(row+1)*unit,color);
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

enum DmCellStyle { DmCell_Frame, DmCell_Line, DmCell_Row, DmCell_Own, DmCell_Header, DmCell_Choice, DmCell_Popup, DmCell_Swatch = 16 };
static void dm_arrow(struct UiCanvas *c, float x, float y, float h)
{
    const float a = max(1.0f,h*.065f);
    for (int j = 0; j < 3; ++j)
        dm_rect(c,x-(7-j)*a,y+h*.44f+j*a,x-(2+j)*a,y+h*.44f+(j+1)*a,7);
}

static void dm_cell(struct UiCanvas *c, const struct FmEl *e, float x, float y, int state)
{
    float w = e->r.x1-e->r.x0, h = e->r.y1-e->r.y0;
    TbBool hot = state == UmS_Hot || state == UmS_Down;
    int ink = 8;
    const struct UmStyle st = {max(.4f,h/26),um_host_flat()};
    if (e->kind == FmK_DmPin) {
        float r = min(w,h)*.49f;
        dm_disc(c,x+w/2,y+h/2,r,6);
        dm_disc(c,x+w/2,y+h/2,r*.87f,hot ? 8 : e->style);
        dm_disc(c,x+w/2,y+h/2,r*.63f,6);
    } else {
        if (e->style == DmCell_Line) {
            if (c) um_rule(c,&(struct UmStyle){max(.5f,h*.55f),st.flat},x,y,x+w);
            else dm_rect(c,x,y,x+w,y+h,7);
            return;
        }
        if (e->style == DmCell_Popup) {
            dm_rect(c,x,y,x+w,y+h,6);
            if (c) um_window(c,&(struct UmStyle){max(.5f,w/260),st.flat},x,y,x+w,y+h);
            return;
        }
        if (e->style == DmCell_Frame) {
            if (c) {
                /* The true-colour Molten card is translucent. Shade the animated
                 * background so the chat and headings stay readable. */
                const struct UmStyle panel = {max(.45f,min(w,h)/130),st.flat};
                if (!st.flat) ui_fill_rrect(c,x,y,x+w,y+h,12*panel.u,UIC(30,18,14,220),UIC(10,7,6,236),false);
                um_card(c,&panel,x,y,x+w,y+h);
            } else { dm_rect(c,x,y,x+w,y+h,11); dm_rect(c,x+1,y+1,x+w-1,y+h-1,6); }
            return;
        }
        int bg = hot ? 11 : e->style == DmCell_Own ? 11 : e->style == DmCell_Header ? 15 :
            e->style == DmCell_Choice ? 10 : 9;
        if (!c) dm_rect(NULL,x,y,x+w,y+h,bg);
        else if (e->id && !e->off) {
            um_button(c,&st,x,y,x+w,y+h,e->style == DmCell_Own ? UmB_Primary : UmB_Normal,state,0,"");
        } else um_well(c,&st,x,y,x+w,y+h,3*st.u);
        if (e->style >= DmCell_Swatch) {
            dm_rect(c,x+w*.16f,y+h*.22f,x+w*.84f,y+h*.78f,DmSeatBase+e->style-DmCell_Swatch);
            if (!e->off && e->id >= FmI_Slot && e->id < FmI_Pin) dm_arrow(c,x+w,y,h);
            return;
        }
        if (e->id >= FmI_Slot && e->id < FmI_Pin && (e->id-FmI_Slot)%4 == 0) {
            int seat = dm_slot((e->id-FmI_Slot)/4);
            if (seat >= 0) {
                dm_disc(c,x+h*.49f,y+h*.5f,h*.20f,dm_room.roster.member[seat].ready ? 12 : 5);
                x += h*.68f; w -= h*.68f;
            }
        }
        if (!e->off && e->id && (e->style != DmCell_Choice || e->id < FmI_Choice || e->id >= FmI_ChoiceEnd)) {
            dm_arrow(c,x+w,y,h);
            w -= max(1.0f,h*.065f)*9;
        }
        if ((e->style == DmCell_Header && !e->id) || e->style == DmCell_Own) ink = 7;
        if (e->off && e->style == DmCell_Choice) ink = 5;
        x += 2; w -= 4;
    }
    if (!e->text || !e->text[0]) return;
    if (c) {
        const uint8_t *col = dm_colour(ink);
        ui_text_box(c,UiF_Body,ui_text_fit(UiF_Body,e->px,0,w,e->text),x,y,w,h,e->align,
            UIC(col[0],col[1],col[2],255),0,false,e->text);
    } else cgf_text(ink == 7 ? 2 : 1,x,y,w,h,e->align,e->px*1.24f,e->text);
}

/* Wrap before laying out the history. Never split an encoded character or
 * shrink an entire message to fit a single line on a narrow phone. */
static int dm_wrap(int n, float width, float px)
{
    int lines = 0;
    for (int i = max(0,n-DmLines); i < n; ++i) {
        const char *s = dm_room.chat[dm.tab_chat][i%DmLines];
        while (*s) {
            char *row = dm.chat_rows_text[lines++%32];
            size_t len = strlen(s), end = len;
            SDL_strlcpy(row,s,sizeof(dm.chat_rows_text[0]));
            if (ui_text_width(UiF_Body,px,0,row) > width) {
                size_t lo = 0, hi = len;
                while (lo+1 < hi) {
                    size_t mid = (lo+hi)/2;
                    char c = row[mid]; row[mid] = 0;
                    if (ui_text_width(UiF_Body,px,0,row) <= width) lo = mid;
                    else hi = mid;
                    row[mid] = c;
                }
                end = max(1,lo);
                while (end > 1 && (s[end]&0xc0) == 0x80) --end;
                for (size_t j = end; j > end/2; --j)
                    if (s[j] == ' ') { end = j; break; }
                row[end] = 0;
            }
            s += end;
            while (*s == ' ') ++s;
        }
    }
    return lines;
}

static void dm_layout(struct FmPage *p, float b)
{
    struct FmBox box;
    const struct DmRoster *r = &dm_room.roster;
    const struct DmBoard *board = &dm_room.board;
    if (dm.editing) {
        float a = fm_column(&box,b,540,344);
        a = fminf(a,(box.x1-box.x0)/540);
        p->u = a*2/3;
        const float top = (box.y0+box.y1-344*a)/2;
        struct FmEl *panel = fm_add(p,FmK_DmCell,0,box.x0-3*a,top-2*a,box.x0+543*a,top+345*a,0,NULL);
        if (panel) panel->style = DmCell_Frame;
        dm_options_layout(p,box.x0,top,a);
        if (!dm_room.host)
            for (int i = 0; i < p->n; ++i) {
                int id = p->el[i].id;
                if (id && id != FmI_DmCancel && id != FmI_DmNext && id != FmI_DmPrev &&
                    (id < FmI_DmTab || id >= FmI_DmRow)) p->el[i].off = true;
            }
        return;
    }
    fm_safe(&box);
    const float sw = box.x1-box.x0, sh = box.y1-box.y0;
    float width = max(700.f,min(960.f,448*sw/sh));
    float u = fminf(fmaxf(.8f,b*1.12f),fminf((sw-12)/width,(sh-12)/448));
    const float x = box.x0+(sw-width*u)/2, y = box.y0+(sh-448*u)/2;
    const float mapx = width-218, tx = mapx-344, chatw = tx-6;
    p->u = u*2/3;
#define ADD(k,id,l,t,w,h,px,txt) fm_add(p,k,id,x+(l)*u,y+(t)*u,x+((l)+(w))*u,y+((t)+(h))*u,(px)*u,txt)
#define CELL(id,l,t,w,h,px,txt,st) (ADD(FmK_DmCell,id,l,t,w,h,px,txt)->style=(st))
#define BTN(id,l,t,w,h,txt) ADD(FmK_Button,id,l,t,w,h,12,txt)
    if (!r->count) {
        snprintf(dm.title,sizeof(dm.title),world_text("Connecting to %s..."),dm.address);
        ADD(FmK_Heading,0,0,173,width,34,19,dm.title);
        BTN(FmI_DmBack,width/2-100,230,200,27,world_text("Cancel"));
        return;
    }
    const struct DmMember *mine = &r->member[dm_room.self];
    const TbBool host = dm_room.host;
    int ready = 0;
    dm.ai = dm.empty = 0;
    for (int i = 0; i < DmMaxRealms; ++i) dm.empty += !!(r->closed & (1u<<i));
    for (int i = 0; i < r->count; ++i) {
        if (r->member[i].ready) ++ready;
        dm.ai += r->member[i].bot;
        dm_colour_rgb(r->member[i].colour,dm_shade(i),dm.swatches[i]);
    }
    dm.free = DmMaxRealms-r->count+dm.ai;
    snprintf(dm.title,sizeof(dm.title),world_text("Players ready: %d of %d"),ready,(int)r->count);
    CELL(0,0,0,width,34,0,NULL,DmCell_Frame);
    ADD(FmK_Heading,0,0,0,width,34,23,world_text("Deathmatch"));
    ADD(FmK_Note,0,6,4,205,25,13,dm.title);
    if (*dm.info) ADD(FmK_Note,0,mapx,4,216,25,12,dm.info);
    else if (r->custom) ADD(FmK_Note,0,mapx,4,216,25,12,r->map);
    else {
        snprintf(dm.size,sizeof(dm.size),"%s  %u",world_text("Seed"),(unsigned)r->seed);
        ADD(FmK_Note,0,mapx,4,216,25,12,dm.size);
    }
    const float left[] = {tx+3,tx+144,tx+199,tx+286,tx+335};
    const char *cols[] = {world_text("Player name"),world_text("Colour"),world_text("Faction"),world_text("Team")};
    CELL(0,tx,39,338,332,0,NULL,DmCell_Frame);
    for (int j = 0; j < 4; ++j)
        CELL(!j && host ? FmI_DmBulk : 0,left[j],42,left[j+1]-left[j]-1,26,12,cols[j],DmCell_Header);
    int row = 0;
    for (int team = 1; team <= DmMaxRealms; ++team)
        for (int i = 0; i < r->count; ++i)
            if (r->member[i].team == team) dm.slot_order[row++] = r->member[i].slot;
    for (int i = 0; i < DmMaxRealms; ++i)
        if (dm_slot(i) < 0) dm.slot_order[row++] = i;
    int previous = -1, popup_y = 0;
    for (row = 0; row < DmMaxRealms; ++row) {
        const int slot = dm.slot_order[row], idx = dm_slot(slot);
        const struct DmMember *m = idx < 0 ? NULL : &r->member[idx];
        const int team = m ? m->team : 0, top = 72+row*21;
        if (team != previous && row) CELL(0,tx+3,top-1.7f,332,1.2f,0,NULL,DmCell_Line);
        previous = team;
        if (slot == dm.popup_slot) popup_y = top;
        const int style = idx == dm_room.self ? DmCell_Own : row%2 ? DmCell_Row : DmCell_Header;
        const TbBool edit = m && (idx == dm_room.self || (host && m->bot));
        const int id = FmI_Slot+4*slot;
        char *label = dm.names[row];
        if (!m) snprintf(label,sizeof(dm.names[row]),"%s",world_text((r->closed & (1u<<slot)) ? "Empty" : "Open"));
        else {
            char name[48];
            if (m->bot) snprintf(name,sizeof(name),"%s %d",world_text("AI"),slot);
            else SDL_strlcpy(name,m->name,sizeof(name));
            if (m->order) snprintf(label,sizeof(dm.names[row]),"%s   #%d",name,m->order);
            else SDL_strlcpy(label,name,sizeof(dm.names[row]));
        }
        struct FmEl *cell = ADD(FmK_DmCell,id,left[0],top,140,19,11.5f,label);
        cell->style = style; cell->off = !host || slot == 0;
        if (m) snprintf(dm.team[row],sizeof(dm.team[row]),"%d",team);
        for (int j = 1; j < 4; ++j) {
            const char *text = !m || j == 1 ? NULL : j == 3 ? dm.team[row] :
                m->faction ? world_text("Undead") : world_text("Keeper");
            cell = ADD(FmK_DmCell,id+j,left[j],top,left[j+1]-left[j]-1,19,11.5f,text);
            cell->style = (m && j == 1) ? DmCell_Swatch+idx : style;
            cell->off = !edit;
        }
    }
    BTN(FmI_DmOptions,tx,376,132,29,world_text("Game Rules"));
    CELL(0,tx+136,376,85,29,0,NULL,DmCell_Frame);
    ADD(FmK_Label,0,tx+136,376,85,29,12,world_text("AI style"));
    BTN(FmI_DmRole,tx+223,376,115,29,dm_role(r->style))->off = !host;
    const float mx = mapx, my = 39, side = 218;
    ADD(FmK_DmMap,0,mx,my,side,side,0,NULL);
    for (int i = 0; i < board->count; ++i) {
        const int who = dm_occupant(i+1);
        const float cx = mx+side*(board->x[i]*16+8.5f)/board->side;
        const float cy = my+side*(board->y[i]*16+8.5f)/board->side;
        if (who >= 0) snprintf(dm.order[i],sizeof(dm.order[i]),"%d",r->member[who].order);
        struct FmEl *pin = ADD(FmK_DmPin,FmI_Pin+i,cx-10.5f,cy-10.5f,21,21,10.5f,who >= 0 ? dm.order[i] : NULL);
        pin->style = who < 0 ? 7 : DmSeatBase+who;
        pin->off = dm_spot_target(i+1) < 0;
    }
    CELL(0,mapx,262,218,143,0,NULL,DmCell_Frame);
    ADD(FmK_Label,0,mapx+3,266,80,30,12,world_text("Map Type"));
    CELL(FmI_MapType,mapx+84,266,130,30,12,dm.custom ? world_text("Custom") : world_text("Procedural"),DmCell_Choice);
    p->el[p->n-1].off = !host;
    if (dm.custom) {
        BTN(FmI_SelectMap,mapx+4,307,210,35,world_text("Select map"))->off = !host;
        ADD(FmK_Label,0,mapx+4,351,210,35,13,r->map);
    } else {
        ADD(FmK_Label,0,mapx+3,301,80,30,12,world_text("Map size"));
        CELL(FmI_DmSize,mapx+84,301,130,30,12,dm_side_label(max(0,min(2,(board->side-96)/32))),DmCell_Choice);
        p->el[p->n-1].off = !host;
        ADD(FmK_Label,0,mapx+3,336,80,30,12,world_text("Biome"));
        CELL(FmI_Biome,mapx+84,336,130,30,12,dm_biome_label(board->biome),DmCell_Choice);
        p->el[p->n-1].off = !host;
        BTN(FmI_DmRoll,mapx+4,371,210,30,world_text("New seed"))->off = !host;
    }
    BTN(FmI_Ready,0,413,chatw,32,mine->ready ? world_text("Unready") : world_text("Ready"))->style = mine->ready ? 0 : UmB_Primary;
    BTN(FmI_DmBack,tx,413,338,32,world_text("Back"));
    struct FmEl *start = BTN(FmI_DmStart,mapx,413,218,32,world_text("Start match"));
    start->off = !dm_can_start() || dm.custom != r->custom;
    if (!start->off) start->style = UmB_Primary;
    /* When the IME appears, give chat all of the unobscured space. */
    float top = 39, bottom = 405, cw = chatw;
    const int ime = fm_input_is_mine() ? chat_keyboard_height(true) : 0;
    if (ime > 0) {
        p->n = 0;
        top = (box.y0+4-y)/u;
        bottom = (min(box.y1,MyScreenHeight-ime)-5-y)/u;
        cw = width;
    }
    const float bar = min(30.f,(bottom-top)*.30f);
    const float send = min(109.f,cw*.38f);
    CELL(0,0,top,cw,bottom-top,0,NULL,DmCell_Frame);
    dm.chat_area = p->el[p->n-1].r;
    BTN(FmI_General,3,top+3,cw/2-4,bar,world_text("General"))->style = !dm.tab_chat ? UmB_Primary : 0;
    BTN(FmI_TeamChat,cw/2+1,top+3,cw/2-4,bar,world_text("Team"))->style = dm.tab_chat ? UmB_Primary : 0;
    dm.chat_rows = max(1,(int)((bottom-top-bar*2-15)/17));
    int n = dm_wrap(dm_room.lines[dm.tab_chat],(cw-14)*u,12*u);
    dm.scroll = max(0,min(dm.scroll,min(n,32)-dm.chat_rows));
    for (int i = 0; i < dm.chat_rows; ++i) {
        int index = n-1-i-dm.scroll;
        if (index < max(0,n-32)) break;
        ADD(FmK_Label,0,6,bottom-bar-24-i*17,cw-12,17,12,dm.chat_rows_text[index%32])->align = 0;
    }
    ADD(FmK_Input,FmI_Chat,3,bottom-bar-3,cw-send-7,bar,13,dm.line)->text2 = world_text("Type a message");
    BTN(FmI_Send,cw-send-2,bottom-bar-3,send,bar,world_text("Send Message"));
    if (!dm.dropdown) return;
    /* The menu temporarily owns input, including hit rectangles in the rows underneath. */
    for (int i = 0; i < p->n; ++i) if (p->el[i].id) p->el[i].off = true;
    const char *items[DmMaxRealms+1] = {0};
    static char digits[DmMaxRealms][4];
    int count = 0;
    float px = mapx, py = 298, pw = 218;
    if (dm.dropdown <= DropTeam) {
        px = left[dm.dropdown-1]; py = popup_y+21; pw = 174;
    }
    switch (dm.dropdown) {
    case DropBulk: {
        const char *labels[] = {world_text("Open"),world_text("AI"),world_text("Empty")};
        const int totals[] = {dm.free-dm.ai-dm.empty,dm.ai,dm.empty};
        for (int i = 0; i < 3; ++i) {
            snprintf(dm.bulk[i],sizeof(dm.bulk[i]),"%s   %d",labels[i],totals[i]);
            items[count++] = dm.bulk[i];
        }
        px = tx+3; py = 70; pw = 190;
        break;
    }
    case DropAICount: case DropOpenCount: case DropEmptyCount: {
        const int cap = dm.dropdown == DropAICount ? board->count-r->count+dm.ai : dm.free;
        for (int i = 0; i <= cap; ++i) {
            snprintf(digits[i],sizeof(digits[i]),"%d",i);
            items[count++] = digits[i];
        }
        px = tx+3; py = 70; pw = 190;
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
    case DropType: items[count++] = world_text("Procedural"); items[count++] = world_text("Custom"); break;
    case DropSize: for (int i = 0; i < 3; ++i) items[count++] = dm_side_label(i); py = 272; break;
    case DropBiome: for (int i = 0; i <= WgB_COUNT; ++i) items[count++] = dm_biome_label(i); py = 293; break;
    case DropAI: for (int i = 0; i < 3; ++i) items[count++] = dm_role(i); px = tx+120; py = 374; break;
    case DropMaps:
        px = width-336; pw = 335; py = 60;
        for (int i = 0; i < 10 && i+dm.offset < dm.map_count; ++i) items[count++] = dm_map_name(i+dm.offset);
        break;
    }
    const float item_h = count > 12 ? 26 : 32;
    px = min(px,width-pw-3);
    py = min(py,410-count*item_h);
    CELL(0,px-3,py-3,pw+6,count*item_h+38,0,NULL,DmCell_Popup);
    for (int i = 0; i < count; ++i) {
        struct FmEl *option = ADD(FmK_DmCell,FmI_Choice+i,px,py+i*item_h,pw,item_h-1,14,items[i]);
        option->style = dm.dropdown == DropColour ? DmCell_Swatch+DmMaxRealms+i : DmCell_Choice;
        option->off = dm.dropdown == DropSlot && i == 1 && dm_slot(dm.popup_slot) < 0 && r->count >= board->count;
    }
    py += count*item_h;
    if (dm.dropdown == DropMaps) {
        BTN(FmI_DmLess,px,py,52,30,"<")->off = !dm.offset;
        BTN(FmI_DmMore,px+pw-52,py,52,30,">")->off = dm.offset+10 >= dm.map_count;
        px += 55; pw -= 110;
    }
    BTN(FmI_DmHomeBack,px,py,pw,30,world_text("Cancel"));
#undef CELL
#undef ADD
#undef BTN
}
