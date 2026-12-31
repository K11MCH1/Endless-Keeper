/* Deathmatch uses the Library/Workshop menu's existing buttons in two columns.
 * The page and tab are local. Only the host changes the owner's research. */
enum { DmlWidth = 760, DmlHeight = 530, DmlCards = 14, DmlPrev = 16, DmlNext = 17, DmlTab = 18 };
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

static int dml_pages(const struct Dungeon *d)
{
    struct WorldLevelEntry items[LW_ROOMS + LW_SPELLS];
    int count = dml_upgrades ? dml_levels(items) : d->research_num;
    return max(1, (count + DmlCards - 1) / DmlCards);
}

static void dml_rect(int n, int *rect)
{
    int x = 0, y = 0, w = DmlWidth, h = DmlHeight;
    if (n == 1) { x = 636; y = 14; w = 102; h = 30; }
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
        dml_page = 0;
        return;
    }
    if (n == DmlPrev || n == DmlNext)
    {
        const int pages = dml_pages(d);
        dml_page = (dml_page + pages + (n == DmlPrev ? -1 : 1)) % pages;
        return;
    }
    if (n >= DmlPrev || !hh_try_local(HH_Overseer)) return;
    const int index = dml_page * DmlCards + n - 2;
    int action;
    if (dml_upgrades)
    {
        struct WorldLevelEntry items[LW_ROOMS + LW_SPELLS];
        if (index >= dml_levels(items)) return;
        if (!items[index].owned)
        {
            const int unlock = dml_unlock(d, &items[index]);
            if (unlock < 0) return;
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
        if (index >= d->research_num || !research_needed(&d->research[index], d)) return;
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

static void dml_tip(const struct WorldLevelEntry *e, const char *detail)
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
    const char *hint = dml_upgrades && e->owned ?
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

static void dml_draw(struct GuiMenu *menu)
{
    lwc_place(menu);
    const struct Dungeon *d = get_players_num_dungeon(my_player_number);
    if (dungeon_invalid(d)) return;
    const TbBool es = install_info.lang_id == Lang_Spanish;
    const int x = menu->pos_x, y = menu->pos_y, cap = max(DU(11), world_window_plain_cap());
    const int pages = dml_pages(d);
    dml_page = min(dml_page, pages - 1);
    const TbPixel gold = world_window_ink(WwI_Gold), bright = world_window_ink(WwI_Bright);
    char line[256], tip[160];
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
    dml_button(DmlPrev, "<", pages > 1);
    dml_button(DmlNext, ">", pages > 1);
    snprintf(line, sizeof(line), "%d / %d", dml_page + 1, pages);
    world_window_plain(x + DU(612), y + DU(58), DU(84), cap, 1, bright, line);
    world_window_plain(x + DU(dml_upgrades ? 188 : 22), y + DU(58), DU(dml_upgrades ? 370 : 535), cap, 0, bright,
        lw_mode ? DT("La Biblioteca desbloquea. El Taller fabrica y mejora.", "Research in the Library. Build and upgrade here.") :
        dml_upgrades ? DT("Las mejoras esperan a que termine la investigación.", "Upgrades follow research.") :
        DT("Haz clic en «?» para dar prioridad. La tarea pagada se termina primero.", "Click ? to prioritize. Paid research finishes first."));
    for (int slot = 0; slot < DmlCards; ++slot)
    {
        const int idx = dml_page * DmlCards + slot;
        const struct GuiButton *b = lw_btn[slot + 2];
        if (!b) continue;
        struct WorldLevelEntry e = {0};
        if (dml_upgrades && idx >= count) break;
        if (dml_upgrades && levels[idx].owned)
        {
            e = levels[idx];
            snprintf(line, sizeof(line), DT("Nivel %d / %d", "Level %d / %d"), e.level, e.top);
        }
        else
        {
            const int unlock = dml_upgrades ? dml_unlock(d, &levels[idx]) : idx;
            if (!dml_item(d, unlock, &e)) continue;
            const struct DmResearchInfo *info = world_dm_research_info(&d->research[unlock]);
            snprintf(line, sizeof(line), DT("Nivel %d   •   %d oro", "Tier %d   •   %d gold"), e.level, info->gold);
        }
        const int bx = b->scr_pos_x, by = b->scr_pos_y;
        const TbBool hot = lw_hot(slot + 2);
        const TbPixel border = hot || e.focus ? gold : e.chosen ? bright : world_window_ink(WwI_Rule);
        lwc_box(bx, by, b->width, b->height, hot ? colours[4][3][2] : colours[2][1][1], border);
        const long sprite = lw_icon_sprite(&e);
        const struct TbSprite *icon = get_panel_sprite(sprite);
        if (icon && icon->SWidth && icon->SHeight)
            draw_gui_panel_sprite_left(bx + DU(6), by + DU(5), max(1, DU(36) * 16 / max(icon->SWidth, icon->SHeight)), sprite);
        world_window_plain(bx + DU(49), by + DU(6), DU(217), cap, 0, bright, world_level_entry_label(&e));
        world_window_plain(bx + DU(49), by + DU(25), DU(210), cap, 0, gold, line);
        const char *status = e.focus ? DT("Actual", "Active") : e.chosen ? DT("Siguiente", "Next") :
            !e.owned ? "?" : dml_upgrades ? (e.level >= e.top ? "MAX" : "") : DT("Listo", "Done");
        world_window_plain(bx + DU(266), by + DU(15), DU(80), cap, 1,
            e.owned && !dml_upgrades ? world_window_ink(WwI_Green) : gold, status);
        if (e.need > 0 && (e.focus || (dml_upgrades && e.owned)))
            lwc_bar(bx + DU(48), by + DU(39), DU(293), max(3, DU(5)), e.bar, e.need);
        if (hot)
        {
            hover = e;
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
    world_window_plain(x + DU(22), y + DU(446), DU(716), cap, 0, bright, line);
    lwc_bar(x + DU(22), y + DU(466), DU(716), DU(12), current.bar, current.need);
    struct WorldLevelEntry next = {0};
    if (researching && dml_item(d, d->dm_research_priority - 1, &next) && !next.focus && !next.owned)
        snprintf(line, sizeof(line), DT("Siguiente  %s", "Next  %s"), world_level_entry_label(&next));
    else if (lw_mode || !researching)
        snprintf(line, sizeof(line), "%s", DT("Las mejoras consumen oro mientras hay trabajadores.", "Upgrades cost gold while staffed."));
    else
        snprintf(line, sizeof(line), "%s", DT("Todos los bibliotecarios investigan juntos. Después mejoran salas y hechizos.", "All researchers work together, then upgrade rooms and spells."));
    world_window_plain(x + DU(22), y + DU(489), DU(716), cap, 0, gold, line);
    if (hover.label) dml_tip(&hover, tip);
}
#undef DT
#undef DU
