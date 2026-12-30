/* Research shares the original Library buttons with the upgrade view.
 * Buttons 2..12 hold the largest tier (11 items), 13..17 browse tiers. */
enum { DmlWidth = 760, DmlHeight = 530, DmlCards = 14, DmlPrev = 16, DmlNext = 17, DmlTab = 18,
    DmlTierFirst = DmlTab - DmTierCount, DmlSlots = DmlTierFirst - 2 };
static const char *const dml_roman[DmTierCount] = {"I","II","III","IV","V"};
static int dml_page;
static TbBool dml_upgrades;

static TbBool dml_active(void)
{
    return lw_mode != LB_GRAVE && dm_match_active();
}

static int dml_unlock(const struct Dungeon *d, const struct WorldLevelEntry *e)
{
    const int category = e->kind_class == 0 ? RsCat_Room : e->kind_class == 1 ? RsCat_Power :
        e->kind_class == 2 ? RsCat_Trap : RsCat_Door;
    for (int i = 0; i < d->research_num; ++i)
        if (d->research[i].rtyp == category && d->research[i].rkind == e->kind)
            return i;
    return -1;
}

static int dml_levels(struct WorldLevelEntry *items)
{
    int n = world_level_entries(my_player_number, lw_mode ? 2 : 0, items, LW_ROOMS);
    n += world_level_entries(my_player_number, lw_mode ? 3 : 1, items + n, LW_SPELLS);
    const struct Dungeon *d = get_players_num_dungeon(my_player_number);
    int kept = 0;
    for (int i = 0; i < n; ++i)
        if (items[i].owned || dml_unlock(d, &items[i]) >= 0)
            items[kept++] = items[i];
    return kept;
}

/* The host stores entries in tier order. Keep the Roman numerals stable
 * when a lobby removes an entire tier. */
struct DmlPage {
    struct DmTiers tiers;
    int pages, first, count, level;
};

static struct DmlPage dml_catalog(const struct Dungeon *d, int page)
{
    struct DmlPage result = {0};
    if (dungeon_invalid(d)) { result.pages = 1; return result; }
    world_dm_research_tiers(d,&result.tiers);
    if (dml_upgrades)
    {
        struct WorldLevelEntry items[LW_ROOMS + LW_SPELLS];
        result.pages = max(1,(dml_levels(items) + DmlCards - 1) / DmlCards);
        result.first = page * DmlCards;
        return result;
    }
    result.pages = DmTierCount;
    result.level = min(page + 1,DmTierCount);
    for (int i = 1; i < result.level; ++i) result.first += result.tiers.total[i];
    result.count = min(DmlSlots,result.tiers.total[result.level]);
    return result;
}

static int dml_current_page(const struct Dungeon *d)
{
    if (dungeon_invalid(d)) return 0;
    if (d->current_research_idx >= 0 && d->current_research_idx < d->research_num)
    {
        const struct DmResearchInfo *info = world_dm_research_info(&d->research[d->current_research_idx]);
        if (info) return info->level - 1;
    }
    const struct DmlPage catalog = dml_catalog(d,0);
    for (int i = 1; i <= DmTierCount; ++i)
        if (catalog.tiers.total[i]) return i - 1;
    return 0;
}

static void dml_rect(int n, int count, int *rect)
{
    int x = 0, y = 0, w = DmlWidth, h = DmlHeight;
    if (n == 1) { x = 636; y = 14; w = 102; h = 30; }
    else if (!dml_upgrades && n >= DmlTierFirst && n < DmlTab)
    {
        x = 65 + (n - DmlTierFirst) * 128;
        y = 53; w = 118; h = 36;
    }
    else if (!dml_upgrades && n >= 2 && n < DmlTierFirst)
    {
        const int slot = n - 2, row = slot / 6;
        const int columns = min(6,count - row * 6);
        x = (DmlWidth - columns * 108) / 2 + (slot % 6) * 108 + 12;
        y = count <= 6 ? 145 : 98 + row * 96;
        w = slot < count ? 84 : 0;
        h = slot < count ? 88 : 0;
    }
    else if (n >= 2 && n < DmlPrev)
    {
        x = 22 + (n - 2) % 2 * 362;
        y = 86 + (n - 2) / 2 * 50;
        w = 354;
        h = 46;
    }
    else if (n == DmlPrev || n == DmlNext)
    {
        x = n == DmlPrev ? 570 : 696;
        y = 51; w = 42; h = 26;
    }
    else if (n == DmlTab) { x = 22; y = 14; w = lw_mode ? 0 : 156; h = 30; }
    else if (n == LW_SWITCH) { x = 22; y = 51; w = dml_upgrades ? 156 : 0; h = 26; }
    rect[0] = x; rect[1] = y; rect[2] = w; rect[3] = h;
}

static void dml_click(struct GuiButton *button)
{
    const struct Dungeon *d = get_players_num_dungeon(my_player_number);
    if (dungeon_invalid(d)) return;
    int n = 2;
    while (n <= DmlTab && lw_btn[n] != button) ++n;
    if (n == DmlTab && !lw_mode)
    {
        dml_upgrades = !dml_upgrades;
        dml_page = dml_upgrades ? 0 : dml_current_page(d);
        return;
    }
    if (!dml_upgrades && n >= DmlTierFirst && n < DmlTab)
    {
        const int tier = n - DmlTierFirst;
        if (dml_catalog(d,tier).count) dml_page = tier;
        return;
    }
    if (n == DmlPrev || n == DmlNext)
    {
        const int pages = dml_catalog(d,dml_page).pages;
        dml_page = (dml_page + pages + (n == DmlPrev ? -1 : 1)) % pages;
        return;
    }
    if (n >= DmlPrev || !hh_try_local(HH_Overseer)) return;
    const struct DmlPage page = dml_catalog(d,dml_page);
    if (!dml_upgrades && n - 2 >= page.count) return;
    const int index = page.first + n - 2;
    int action;
    if (dml_upgrades)
    {
        struct WorldLevelEntry items[LW_ROOMS + LW_SPELLS];
        if (index >= dml_levels(items)) return;
        if (!items[index].owned)
        {
            const int unlock = dml_unlock(d, &items[index]);
            if (!world_dm_can_research(d,unlock)) return;
            action = WRL_DM_RESEARCH + unlock;
        }
        else
        {
            if (items[index].level >= items[index].top) return;
            action = items[index].entry;
        }
    }
    else
    {
        if (!world_dm_can_research(d,index)) return;
        action = WRL_DM_RESEARCH + index;
    }
    set_players_packet_action(get_my_player(), PckA_WorldLevelFocus, action, 0, 0, 0);
}

static TbBool dml_item(const struct Dungeon *d, int index, struct WorldLevelEntry *e)
{
    if (index < 0 || index >= d->research_num) return false;
    const struct ResearchVal *rv = &d->research[index];
    const struct DmResearchInfo *info = world_dm_research_info(rv);
    if (!info) return false;
    e->kind_class = rv->rtyp == RsCat_Room ? 0 : rv->rtyp == RsCat_Power ? 1 : rv->rtyp == RsCat_Trap ? 2 : 3;
    e->kind = rv->rkind;
    const struct WgrItemInfo *item = world_game_rules_item_info(world_game_rules_item_find(info->kind, info->name));
    if (!item) return false;
    e->label = item->label;
    e->level = info->level;
    e->owned = !research_needed(rv, d);
    e->focus = !e->owned && d->current_research_idx == index;
    e->chosen = !e->owned && d->dm_research_priority == index + 1;
    e->need = rv->req_amount;
    e->bar = e->focus ? d->research_progress >> 8 : 0;
    return true;
}

/* Draw in the same frame and font as the classic Library. */
#define DU(v) ((v) * lwc_upp / 16)
#define DT(es_text,en_text) (es ? (es_text) : (en_text))

static void dml_button(int n, const char *label, TbBool enabled)
{
    const struct GuiButton *b = lw_btn[n];
    if (b && b->width > 0)
        world_window_classic_bar(b->scr_pos_x, b->scr_pos_y, b->width, b->height, label, lw_hot(n), enabled);
}

static void dml_icon(const struct WorldLevelEntry *e, int x, int y, int size, TbBool dim)
{
    const long sprite = lw_icon_sprite(e);
    const struct TbSprite *icon = get_panel_sprite(sprite);
    if (!icon || !icon->SWidth || !icon->SHeight) return;
    const int scale = max(1,size * 16 / max(icon->SWidth,icon->SHeight));
    x += (size - icon->SWidth * scale / 16) / 2;
    y += (size - icon->SHeight * scale / 16) / 2;
    if (dim) draw_gui_panel_sprite_rmleft(x,y,scale,sprite,12);
    else draw_gui_panel_sprite_left(x,y,scale,sprite);
}

static void dml_tip(const struct WorldLevelEntry *e, const char *detail, const char *requirement)
{
    const TbBool es = install_info.lang_id == Lang_Spanish;
    char lines[22][WORLD_WINDOW_LINE];
    const int cap = max(DU(11), world_window_plain_cap()), row = cap + DU(5);
    const int w = min(MyScreenWidth - 8, DU(390)), pad = DU(12);
    int count = 0;
    if (dml_upgrades && e->owned)
        count = world_level_entry_lines(my_player_number, e->entry, lines, 20);
    else
    {
        const int id = e->kind_class == 0 ? get_room_kind_stats(e->kind)->tooltip_stridx :
            e->kind_class == 1 ? get_power_model_stats(e->kind)->tooltip_stridx :
            e->kind_class == 2 ? get_trap_model_stats(e->kind)->tooltip_stridx : get_door_model_stats(e->kind)->tooltip_stridx;
        if (id > 0)
            count = world_window_plain_wrap(get_string(id), cap, w - 2 * pad, lines, 12);
        snprintf(lines[count++], sizeof(lines[0]), DT("%ld puntos de investigación", "%ld research points"), e->need);
        if (e->kind_class >= 2)
            snprintf(lines[count++], sizeof(lines[0]), "%s", DT("El Taller fabrica y mejora este objeto.", "The Workshop makes and upgrades this item."));
    }
    const char *hint = requirement[0] ? requirement : dml_upgrades && e->owned ?
        (e->level >= e->top ? DT("Nivel máximo", "Maximum level") : DT("Clic para priorizar la mejora.", "Click to prioritize this upgrade.")) :
        e->owned ? DT("Investigación terminada", "Research complete") :
        e->focus ? DT("Investigación actual", "Current research") :
        e->chosen ? DT("Clic para volver al orden automático.", "Click to restore automatic order.") :
        DT("Clic para dar prioridad.", "Click to prioritize.");
    count = min(count, max(0, (MyScreenHeight - 8 - 2 * pad) / row - 3));
    const int h = 2 * pad + (count + 3) * row;
    int x = GetMouseX() + DU(18);
    if (x + w > MyScreenWidth - 4) x = max(4, GetMouseX() - w - DU(12));
    int y = max(4, min(GetMouseY(), MyScreenHeight - h - 4));
    lwc_box(x, y, w, h, colours[1][1][1], world_window_ink(WwI_Gold));
    y += pad;
    for (int i = -2; i <= count; ++i, y += row)
    {
        const char *line = i == -2 ? world_level_entry_label(e) : i == -1 ? detail : i == count ? hint : lines[i];
        world_window_plain(x + pad, y, w - 2 * pad, cap, 0, world_window_ink(i == count || i == -2 ? WwI_Gold : WwI_Bright), line);
    }
}

/* Use the portrait well and highlight from the original room panel. */
static void dml_well(int x, int y, const struct WorldLevelEntry *e, TbBool hot, TbBool locked)
{
    const int size = DU(76);
    const struct TbSprite *frame = get_panel_sprite(GPS_rpanel_frame_portrt_empty);
    const TbPixel gold = world_window_ink(WwI_Gold);
    const TbBool pulse = e->focus && (get_gameturn() / max(1,gui_blink_rate)) % 2;
    if (frame && frame->SWidth && frame->SHeight)
    {
        int scale = max(1,size * 16 / max(frame->SWidth,frame->SHeight));
        int fx = x + (size - frame->SWidth * scale / 16) / 2;
        int fy = y + (size - frame->SHeight * scale / 16) / 2;
        draw_gui_panel_sprite_left(fx,fy,scale,GPS_rpanel_frame_portrt_empty);
        if (hot || pulse || e->chosen)
            draw_gui_panel_sprite_left(fx,fy,scale,GPS_rpanel_frame_portrt_light);
    }
    dml_icon(e,x + DU(9),y + DU(9),DU(58),locked);
    if (hot || pulse || e->chosen)
    {
        const int edge = max(1,DU(2));
        const TbPixel ink = locked ? world_window_ink(WwI_Dim) : gold;
        LbDrawBox(x,y,size,edge,ink);
        LbDrawBox(x,y+size-edge,size,edge,ink);
        LbDrawBox(x,y,edge,size,ink);
        LbDrawBox(x+size-edge,y,edge,size,ink);
    }
    if (e->focus) lwc_bar(x,y+DU(79),size,max(3,DU(7)),e->bar,e->need);
    if (!locked && !e->owned && !e->chosen) return;
    const int u = max(1,DU(2)), bx = x+size-10*u, by = y+size-10*u;
    lwc_box(bx,by,10*u,10*u,colours[1][1][1],world_window_ink(WwI_Rule));
    if (locked)
    {
        LbDrawBox(bx+3*u,by+u,4*u,5*u,gold);
        LbDrawBox(bx+4*u,by+2*u,2*u,3*u,colours[1][1][1]);
        LbDrawBox(bx+2*u,by+4*u,6*u,4*u,gold);
        LbDrawBox(bx+4*u,by+5*u,u,2*u,colours[1][1][1]);
    }
    else if (e->owned)
    {
        for (int i = 0; i < 7; ++i)
            LbDrawBox(bx+(1+i)*u,by+(i < 2 ? 4+i : 8-i)*u,2*u,2*u,world_window_ink(WwI_Green));
    }
    else world_window_plain(bx,by+u,10*u,7*u,1,gold,"1");
}

static void dml_tree(const struct Dungeon *d, const struct DmlPage *page, int x, int y, int cap)
{
    const TbBool es = install_info.lang_id == Lang_Spanish;
    const TbPixel gold = world_window_ink(WwI_Gold), bright = world_window_ink(WwI_Bright);
    const int blocked = dm_tier_blocker(&page->tiers,page->level);
    char line[256];
    for (int i = 0; i < DmTierCount; ++i)
    {
        const int n = DmlTierFirst+i;
        const struct GuiButton *b = lw_btn[n];
        if (!b) continue;
        const int total = page->tiers.total[i+1];
        world_window_classic_bar(b->scr_pos_x,b->scr_pos_y,b->width,b->height,dml_roman[i],
            i == dml_page || lw_hot(n), total > 0);
        if (total)
            lwc_bar(b->scr_pos_x+DU(18),b->scr_pos_y+DU(34),b->width-DU(36),max(3,DU(4)),
                page->tiers.done[i+1],total);
    }
    int selected = -1, fallback = -1;
    for (int i = 0; i < page->count; ++i)
    {
        const struct GuiButton *b = lw_btn[i+2];
        struct WorldLevelEntry e = {0};
        const int index = page->first + i;
        if (!b || !dml_item(d,index,&e)) continue;
        const TbBool hot = lw_hot(i+2);
        dml_well(b->scr_pos_x+DU(4),b->scr_pos_y,&e,hot,blocked && !e.owned);
        if (hot) selected = index;
        if (fallback < 0 || e.focus || (e.chosen && fallback != d->current_research_idx)) fallback = index;
    }
    if (selected < 0) selected = fallback;
    if (blocked)
        snprintf(line,sizeof(line),DT("Completa %d investigaciones del nivel %s  (%d/%d)",
            "Complete %d technologies in tier %s  (%d/%d)"),dm_tier_quota(&page->tiers,blocked),
            dml_roman[blocked-1],page->tiers.done[blocked],dm_tier_quota(&page->tiers,blocked));
    else if (dm_tier_blocker(&page->tiers,DmTierCount) == page->level)
        snprintf(line,sizeof(line),DT("Para avanzar al siguiente nivel  %d/%d","Progress to next tier  %d/%d"),
            page->tiers.done[page->level],dm_tier_quota(&page->tiers,page->level));
    else
        snprintf(line,sizeof(line),DT("Nivel %s   %d/%d completadas","Tier %s   %d/%d complete"),
            dml_roman[page->level-1],page->tiers.done[page->level],page->tiers.total[page->level]);
    world_window_plain(x+DU(22),y+DU(290),DU(716),cap,1,gold,line);
    struct WorldLevelEntry e = {0};
    if (!dml_item(d,selected,&e))
    {
        world_window_plain(x+DU(22),y+DU(168),DU(716),cap,1,bright,DT("Sin investigaciones","No research available"));
        return;
    }
    const struct DmResearchInfo *info = world_dm_research_info(&d->research[selected]);
    lwc_box(x+DU(22),y+DU(314),DU(716),DU(116),colours[1][1][1],world_window_ink(WwI_Rule));
    const char *category = e.kind_class == 0 ? DT("Sala","Room") : e.kind_class == 1 ? DT("Hechizo","Spell") :
        e.kind_class == 2 ? DT("Trampa","Trap") : DT("Puerta","Door");
    world_window_display(x+DU(36),y+DU(323),DU(370),DU(19),0,world_level_entry_label(&e));
    snprintf(line,sizeof(line),DT("%s   %d oro   ~%ld s","%s   %d gold   ~%ld s"),category,info->gold,(e.need+80L)/160L);
    world_window_plain(x+DU(410),y+DU(327),DU(312),cap,2,gold,line);
    const int id = e.kind_class == 0 ? get_room_kind_stats(e.kind)->tooltip_stridx :
        e.kind_class == 1 ? get_power_model_stats(e.kind)->tooltip_stridx :
        e.kind_class == 2 ? get_trap_model_stats(e.kind)->tooltip_stridx : get_door_model_stats(e.kind)->tooltip_stridx;
    char lines[3][WORLD_WINDOW_LINE];
    const int row = cap + max(1,DU(3));
    const int rows = id > 0 ? world_window_plain_wrap(get_string(id),cap,DU(686),lines,min(3,DU(55)/row)) : 0;
    for (int i = 0; i < rows; ++i)
        world_window_plain(x+DU(36),y+DU(350)+i*row,DU(686),cap,0,bright,lines[i]);
    const char *hint = e.owned ? DT("Investigación terminada","Research complete") :
        blocked ? DT("Bloqueado","Locked") : e.focus ? DT("Investigando","Researching") :
        e.chosen ? DT("Siguiente. Clic para cancelar la prioridad.","Next. Click to cancel priority.") :
        DT("Clic para dar prioridad.","Click to prioritize.");
    world_window_plain(x+DU(36),y+DU(407),DU(686),cap,0,e.owned ? world_window_ink(WwI_Green) : gold,hint);
}

static void dml_draw(struct GuiMenu *menu)
{
    lwc_place(menu);
    const struct Dungeon *d = get_players_num_dungeon(my_player_number);
    if (dungeon_invalid(d)) return;
    const TbBool es = install_info.lang_id == Lang_Spanish;
    const int x = menu->pos_x, y = menu->pos_y, cap = max(DU(11), world_window_plain_cap());
    struct DmlPage page = dml_catalog(d,dml_page);
    const int pages = page.pages;
    if (dml_page >= pages) {
        dml_page = pages - 1;
        page = dml_catalog(d,dml_page);
    }
    const TbPixel gold = world_window_ink(WwI_Gold), bright = world_window_ink(WwI_Bright);
    char line[256], tip[160], requirement[128] = "";
    struct WorldLevelEntry hover = {0}, levels[LW_ROOMS + LW_SPELLS], current = {0};
    const int count = dml_levels(levels);
    world_window_frame(x, y, menu->width, menu->height, lwc_upp);
    world_window_display(x + DU(185), y + DU(19), DU(390), DU(19), 1,
        lw_mode ? world_text("Workshop Upgrades") : dml_upgrades ? world_text("Library Upgrades") : DT("Investigación", "Research"));
    dml_button(1, world_text("Close"), true);
    if (!lw_mode) dml_button(DmlTab, dml_upgrades ? DT("Investigación", "Research") : DT("Mejoras", "Upgrades"), true);
    if (dml_upgrades)
        dml_button(LW_SWITCH, world_leveling_on(my_player_number, lw_mode) ?
            DT("Pausar mejoras", "Pause upgrades") : DT("Activar mejoras", "Enable upgrades"), true);
    if (!dml_upgrades)
        dml_tree(d,&page,x,y,cap);
    else
    {
        dml_button(DmlPrev, "<", pages > 1);
        dml_button(DmlNext, ">", pages > 1);
        snprintf(line,sizeof(line),"%d / %d",dml_page+1,pages);
        world_window_plain(x+DU(612),y+DU(58),DU(84),cap,1,bright,line);
        world_window_plain(x+DU(188),y+DU(58),DU(370),cap,0,bright,
            lw_mode ? DT("La Biblioteca desbloquea. El Taller fabrica y mejora.", "Research in the Library. Build and upgrade here.") :
            DT("Las mejoras esperan a que termine la investigación.", "Upgrades follow research."));
    }
    for (int slot = 0; dml_upgrades && slot < DmlCards; ++slot)
    {
        const int idx = page.first + slot;
        int blocked = 0;
        const struct GuiButton *b = lw_btn[slot + 2];
        if (!b) continue;
        struct WorldLevelEntry e = {0};
        if (idx >= count) break;
        if (levels[idx].owned)
        {
            e = levels[idx];
            snprintf(line, sizeof(line), DT("Nivel %d / %d", "Level %d / %d"), e.level, e.top);
        }
        else
        {
            const int unlock = dml_unlock(d, &levels[idx]);
            if (!dml_item(d, unlock, &e)) continue;
            const struct DmResearchInfo *info = world_dm_research_info(&d->research[unlock]);
            if (!e.owned) blocked = dm_tier_blocker(&page.tiers,e.level);
            const char *category = e.kind_class == 0 ? DT("Sala","Room") : e.kind_class == 1 ? DT("Hechizo","Spell") :
                e.kind_class == 2 ? DT("Trampa","Trap") : DT("Puerta","Door");
            if (blocked)
                snprintf(line,sizeof(line),DT("Requiere nivel %d (%d/%d)", "Requires tier %d (%d/%d)"),
                    blocked,page.tiers.done[blocked],dm_tier_quota(&page.tiers,blocked));
            else if (e.owned)
                snprintf(line,sizeof(line),"%s",category);
            else
                snprintf(line,sizeof(line),DT("%s  %d oro  ~%lds", "%s  %d gold  ~%lds"),
                    category,info->gold,(e.need + 80L) / 160L);
        }
        const int bx = b->scr_pos_x, by = b->scr_pos_y;
        const TbBool hot = lw_hot(slot + 2);
        const TbPixel border = hot || e.focus ? gold : e.chosen ? bright : world_window_ink(WwI_Rule);
        lwc_box(bx, by, b->width, b->height,
            blocked ? colours[1][1][1] : hot ? colours[4][3][2] : colours[2][1][1], border);
        dml_icon(&e,bx + DU(6),by + DU(5),DU(36),blocked != 0);
        world_window_plain(bx + DU(49), by + DU(6), DU(217), cap, 0,
            blocked ? world_window_ink(WwI_Dim) : bright, world_level_entry_label(&e));
        world_window_plain(bx + DU(49), by + DU(25), DU(210), cap, 0, blocked ? bright : gold, line);
        char progress[16];
        if (e.focus && e.need > 0)
            snprintf(progress,sizeof(progress),"%d%%",(int)(100LL * min(e.bar,e.need) / e.need));
        const char *status = blocked ? DT("Bloqueado","Locked") :
            e.focus && e.need > 0 ? progress : e.chosen ? DT("Siguiente", "Next") :
            !e.owned ? DT("Elegir","Select") : e.level >= e.top ? "MAX" : "";
        world_window_plain(bx + DU(266), by + DU(15), DU(80), cap, 1,
            blocked ? world_window_ink(WwI_Dim) : gold, status);
        if (e.need > 0 && (e.focus || (dml_upgrades && e.owned)))
            lwc_bar(bx + DU(48), by + DU(39), DU(293), max(3, DU(5)), e.bar, e.need);
        if (hot)
        {
            hover = e;
            if (blocked)
                snprintf(requirement,sizeof(requirement),DT("Completa %d del nivel %d para avanzar.", "Complete %d in tier %d to advance."),
                    dm_tier_quota(&page.tiers,blocked),blocked);
            snprintf(tip, sizeof(tip), "%.150s", line);
        }
    }
    TbBool researching = !lw_mode && dml_item(d, d->current_research_idx, &current) && current.focus;
    if (!researching)
    {
        current = (struct WorldLevelEntry){0};
        for (int i = 0; i < count; ++i)
            if (levels[i].focus) current = levels[i];
    }
    if (current.focus)
    {
        const int pct = current.need > 0 ? (int)(100LL * min(current.bar, current.need) / current.need) : 0;
        const char *verb = researching ? DT("Investigando", "Researching") : DT("Mejorando", "Upgrading");
        if (researching && !world_dm_research_is_paid(my_player_number))
            verb = DT("Esperando pago", "Awaiting payment");
        snprintf(line, sizeof(line), "%s  %s   %d%%", verb, world_level_entry_label(&current), pct);
    }
    else snprintf(line, sizeof(line), "%s", lw_mode ? DT("Taller sin mejoras activas", "No active Workshop upgrade") :
        DT("Investigación completa. Sin mejoras activas.", "Research complete. No active upgrades."));
    if (current.focus) dml_icon(&current,x + DU(22),y + DU(438),DU(40),false);
    const int left = current.focus ? 70 : 22;
    world_window_plain(x + DU(left), y + DU(446), DU(738-left), cap, 0, bright, line);
    lwc_bar(x + DU(left), y + DU(466), DU(738-left), DU(12), current.bar, current.need);
    struct WorldLevelEntry next = {0};
    if (researching && dml_item(d, d->dm_research_priority - 1, &next) && !next.focus && !next.owned)
        snprintf(line, sizeof(line), DT("Siguiente  %s", "Next  %s"), world_level_entry_label(&next));
    else if (lw_mode || !researching)
        snprintf(line, sizeof(line), "%s", DT("Las mejoras consumen oro mientras hay trabajadores.", "Upgrades cost gold while staffed."));
    else
        snprintf(line, sizeof(line), "%s", DT("Elige la siguiente tarea. El tiempo estimado depende de los investigadores.", "Select the next task. Research time depends on your workers."));
    world_window_plain(x + DU(22), y + DU(489), DU(716), cap, 0, gold, line);
    if (hover.label) dml_tip(&hover, tip, requirement);
}
#undef DT
#undef DU
