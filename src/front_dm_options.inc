/* DM edits a private draft. Applying it never changes Create World's rules. */
static const int dm_groups[DmTabs] = {WgrI_Creature, WgrI_Room, WgrI_Spell, WgrI_Door, WgrI_Trap, WgrI_Count};

static const struct {
    const char *en, *es;
    int icon;
} dm_events[DmE_Count] = {
    {"Day and night", "Día y noche", GPS_keepower_sight_std_l},
    {"Earthquake camera shake", "Terremotos de cámara", GPS_keepower_cavein_std_l},
    {"Seasons", "Estaciones", GPS_keepower_lightng_std_l},
    {"Hero raids", "Incursiones de héroes", GPS_message_rpanel_msg_battle_std},
    {"Avatar sieges", "Asedios del Avatar", GPS_keepower_dstwall_std_l},
    {"Lord of the Land and bosses", "Señor de la Tierra y jefes", GPS_keepower_armagedn_std_l},
    {"Wild packs and tunnels", "Manadas y túneles", GPS_rpanel_tab_crtr_fight_std},
    {"Alarm bells", "Campanas de alarma", GPS_trapdoor_trap_alarm_std_l},
};

static int dm_entries(int *keys)
{
    int n = 0;
    if (dm_groups[dm.tab] == WgrI_Count)
    {
        for (int i = 0; i < DmE_Count; ++i)
            keys[n++] = i;
        return n;
    }
    for (int i = 0; i < world_game_rules_item_count(); ++i)
    {
        const struct WgrItemInfo *it = world_game_rules_item_info(i);
        if (it->kind == dm_groups[dm.tab] && strcmp(it->name, "POWER_EXPEDITION") != 0)
            keys[n++] = i;
    }
    return n;
}

static TbBool dm_checked(int key)
{
    return dm_groups[dm.tab] == WgrI_Count ? dm_event_on(&dm.draft, key) : world_game_rules_item_on_in(&dm.draft, key);
}

static void dm_check(int key, TbBool on)
{
    if (dm_groups[dm.tab] == WgrI_Count)
        dm_set_event(&dm.draft, key, on);
    else
        dm.draft.item[key] = on ? WgrA_On | (WgrH_Unlocked << 2) : WgrA_Off;
}

static void dm_option_action(int id)
{
    if (id == FmI_DmOptions)
    {
        dm.editing = true;
        dm.tab = dm.page = 0;
        dm.draft = dm.setup.rules.world;
        return;
    }
    if (!dm.editing) return;
    int keys[WGR_ITEMS];
    const int n = dm_entries(keys);
    if (id == FmI_DmApply || id == FmI_DmCancel)
    {
        if (id == FmI_DmApply) dm.setup.rules.world = dm.draft;
        dm.editing = false;
    }
    else if (id == FmI_DmReset)
    {
        struct DmSetup defaults;
        dm_setup_defaults(&defaults);
        dm.draft = defaults.rules.world;
    }
    else if (id >= FmI_DmTab && id < FmI_DmRow)
    {
        dm.tab = id - FmI_DmTab;
        dm.page = 0;
    }
    else if (id == FmI_DmAll || id == FmI_DmNone)
    {
        for (int i = 0; i < n; ++i)
            dm_check(keys[i], id == FmI_DmAll);
    }
    else if (id == FmI_DmPrev && dm.page > 0) --dm.page;
    else if (id == FmI_DmNext && (dm.page + 1) * DmRows < n) ++dm.page;
    else if (id >= FmI_DmRow)
    {
        const int row = dm.page * DmRows + id - FmI_DmRow;
        if (row < n) dm_check(keys[row], !dm_checked(keys[row]));
    }
}

static int dm_item_icon(const struct WgrItemInfo *it)
{
    const struct NamedCommand *descs[] = {room_desc, power_desc, door_desc, trap_desc, creature_desc};
    const long k = get_id(descs[it->kind], it->name);
    if (k <= 0) return 0;
    switch (it->kind)
    {
    case WgrI_Creature: return get_creature_model_graphics(k, CGI_HandSymbol);
    case WgrI_Spell: return get_power_model_stats(k)->medsym_sprite_idx;
    case WgrI_Trap: return get_trap_model_stats(k)->medsym_sprite_idx;
    case WgrI_Door: return get_door_model_stats(k)->medsym_sprite_idx;
    default: return get_room_kind_stats(k)->medsym_sprite_idx;
    }
}

static void dm_options_layout(struct FmPage *p, float x, float y, float u)
{
    const char *tabs[] = {dm_text("Creatures","Criaturas"),dm_text("Rooms","Salas"),dm_text("Spells","Hechizos"),
        dm_text("Doors","Puertas"),dm_text("Traps","Trampas"),dm_text("Events","Eventos")};
    int keys[WGR_ITEMS], selected = 0;
    const int n = dm_entries(keys);
    const int pages = (n + DmRows - 1) / DmRows;
    for (int i = 0; i < n; ++i) selected += !!dm_checked(keys[i]);
    snprintf(dm.summary, sizeof(dm.summary), "%s   %d/%d", tabs[dm.tab], selected, n);
#define DM_ADD(k,id,l,t,w,h,px,txt) fm_add(p,k,id,x+(l)*u,y+(t)*u,x+((l)+(w))*u,y+((t)+(h))*u,(px)*u,txt)
    DM_ADD(FmK_Heading,0,0,0,540,30,20,dm_text("Deathmatch rules","Reglas de Deathmatch"));
    for (int i = 0; i < DmTabs; ++i)
    {
        struct FmEl *tab = DM_ADD(FmK_Button,FmI_DmTab+i,90*i,34,88,25,12,tabs[i]);
        if (tab && i == dm.tab) tab->style = UmB_Primary;
    }
    DM_ADD(FmK_Label,0,0,62,152,25,14,dm.summary);
    DM_ADD(FmK_Button,FmI_DmAll,156,62,144,25,12,dm_text("Select all","Seleccionar todo"));
    DM_ADD(FmK_Button,FmI_DmNone,304,62,126,25,12,dm_text("Clear all","Quitar todo"));
    if (pages > 1)
    {
        struct FmEl *prev = DM_ADD(FmK_Button,FmI_DmPrev,436,62,50,25,14,"<");
        struct FmEl *next = DM_ADD(FmK_Button,FmI_DmNext,490,62,50,25,14,">");
        if (prev) prev->off = dm.page == 0;
        if (next) next->off = dm.page + 1 >= pages;
    }
    for (int i = 0; i < DmRows && dm.page * DmRows + i < n; ++i)
    {
        const int key = keys[dm.page * DmRows + i];
        const TbBool event = dm_groups[dm.tab] == WgrI_Count;
        const struct WgrItemInfo *it = event ? NULL : world_game_rules_item_info(key);
        const char *label = event ? dm_text(dm_events[key].en, dm_events[key].es) : world_text(it->label);
        dm.icons[i] = event ? dm_events[key].icon : dm_item_icon(it);
        struct FmEl *row = DM_ADD(FmK_DmOption,FmI_DmRow+i,(i%2)*273,93+(i/2)*30,267,28,13,label);
        if (row) row->style = dm_checked(key);
    }
    DM_ADD(FmK_Button,FmI_DmCancel,0,312,148,30,14,dm_text("Cancel","Cancelar"));
    DM_ADD(FmK_Button,FmI_DmReset,152,312,212,30,14,dm_text("Restore defaults","Restaurar valores"));
    DM_ADD(FmK_Button,FmI_DmApply,368,312,172,30,14,dm_text("Apply","Aplicar"));
#undef DM_ADD
}

static void dm_paint_option(struct UiCanvas *c, const struct FmEl *e, float x, float y, int state)
{
    const float w = e->r.x1-e->r.x0, h = e->r.y1-e->r.y0, u = h/28.0f;
    const TbBool hot = state == UmS_Hot || state == UmS_Down;
    const int icon = dm.icons[e->id - FmI_DmRow];
    dm_rect(c,x,y,x+w,y+h,hot ? 5 : 6);
    dm_rect(c,x+u,y+u,x+w-u,y+h-u,hot ? 0 : 1);
    if (c)
    {
        if (icon > 0) um_icon_draw(c,icon,x+2*u,y,x+32*u,y+h,0.92f,e->style ? 1.0f : 0.5f);
        ui_text_box(c,UiF_Head,ui_text_fit(UiF_Head,e->px,0,w-68*u,e->text),x+36*u,y,w-68*u,h,0,
            e->style ? UM_BRIGHT : UM_DIM,0,false,e->text);
    }
    else
    {
        const struct TbSprite *spr = icon > 0 ? get_panel_sprite(icon) : NULL;
        if (spr && spr->Data && spr->SWidth && spr->SHeight)
        {
            const float scale = 24*u / max(spr->SWidth,spr->SHeight);
            const int sw = spr->SWidth*scale, sh = spr->SHeight*scale;
            LbSpriteDrawScaled(x+17*u-sw/2,y+(h-sh)/2,spr,sw,sh);
        }
        cgf_text(e->style ? 1 : 3,x+36*u,y,w-68*u,h,0,e->px*1.22f,e->text);
    }
    const float bx = x+w-23*u, by = y+6*u;
    dm_rect(c,bx,by,bx+16*u,by+16*u,e->style || hot ? 7 : 5);
    dm_rect(c,bx+u,by+u,bx+15*u,by+15*u,6);
    if (e->style)
        for (int i = 0; i < 10; ++i)
        {
            const float t = by + (i < 3 ? 7+i : 13-i)*u;
            dm_rect(c,bx+(2+i)*u,t,bx+(4+i)*u,t+3*u,7);
        }
}
