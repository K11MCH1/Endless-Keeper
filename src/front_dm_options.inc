/* DM edits a private draft. Applying it never changes Create World's rules. */
enum { DmGeneral = 0, DmToggle = 2 * DmStartChoices };
_Static_assert(DmToggle + DmGeneralCount <= DmRows, "General rules need more controls");
static const int dm_groups[DmTabs] = {-1, WgrI_Creature, WgrI_Room, WgrI_Spell, WgrI_Door, WgrI_Trap, WgrI_Count};

static const struct {
    const char *label;
    int icon;
} dm_events[DmE_Count] = {
    {"Day and night", GPS_keepower_sight_std_l},
    {"Earthquake camera shake", GPS_keepower_cavein_std_l},
    {"Seasons", GPS_keepower_lightng_std_l},
    {"Hero raids", GPS_message_rpanel_msg_battle_std},
    {"Avatar sieges", GPS_keepower_dstwall_std_l},
    {"Lord of the Land and bosses", GPS_keepower_armagedn_std_l},
    {"Wild packs and tunnels", GPS_rpanel_tab_crtr_fight_std},
    {"Alarm bells", GPS_trapdoor_trap_alarm_std_l},
};

static const struct WgrItemInfo *dm_entry(int key)
{
    static const struct WgrItemInfo ghost = {WgrI_Creature,0,0,"GHOST","Ghost"};
    if (key < WGR_ITEMS) return world_game_rules_item_info(key);
    static const struct WgrItemInfo reaper = {WgrI_Creature,0,0,"HORNY","Horned Reaper"};
    if (key == WGR_ITEMS+DmReaper) return &reaper;
    return key == WGR_ITEMS+DmGhost ? &ghost : world_faction_item(true,world_undead_rule(key-WGR_ITEMS));
}

static int dm_entries(int *keys)
{
    if (dm.tab == DmGeneral) return 0;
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
    if (dm_groups[dm.tab] == WgrI_Creature)
        for (int i = 0; i <= DmReaper; ++i)
            if (i != Ur_Vampire) keys[n++] = WGR_ITEMS+i; /* Vampire belongs to both factions. */
    return n;
}

enum DmOptState { DmOpt_Off = 0, DmOpt_Researched, DmOpt_Unlocked, DmOpt_Fixed };

static TbBool dm_event_map_locked(int key)
{
    return dm_groups[dm.tab] == WgrI_Count && (unsigned)key < DmE_Count &&
        (dm_room.map_locks & (1u << key)) != 0;
}

static TbBool dm_general_map_locked(int option)
{
    return (dm_room.map_locks & (option == DmFriendlyFire ? DmLockFire : DmLockAssist)) != 0;
}

static void dm_lock_option(struct FmEl *row)
{
    row->style = DmOpt_Off;
    row->off = true;
    row->text2 = world_text("Disabled by map settings");
}

static int dm_row_state(int key)
{
    if (dm_groups[dm.tab] == WgrI_Count)
    {
        if (dm_event_map_locked(key) || dm_event_vetoed(key))
            return DmOpt_Off;
        return dm_event_on(&dm.draft, key) ? DmOpt_Unlocked : DmOpt_Off;
    }
    if (key >= WGR_ITEMS)
        return (dm.draft.item[world_undead_rule(key-WGR_ITEMS)] & DmRecruitOff) ? DmOpt_Off : DmOpt_Unlocked;
    const struct WgrItemInfo *it = world_game_rules_item_info(key);
    if (dm_item_disabled(key))
        return DmOpt_Off;
    if (dm_item_fixed(key))
        return DmOpt_Fixed;
    if (!dm_workshop_on(&dm.draft) && it && (it->kind == WgrI_Trap || it->kind == WgrI_Door))
        return DmOpt_Off;
    if (!world_game_rules_item_on_in(&dm.draft, key))
        return DmOpt_Off;
    if (it && it->kind == WgrI_Creature)
        return DmOpt_Unlocked;
    return world_game_rules_item_how_in(&dm.draft, key) == WgrH_Unlocked ? DmOpt_Unlocked : DmOpt_Researched;
}

static TbBool dm_row_locked(int key)
{
    if (dm_groups[dm.tab] == WgrI_Count)
        return dm_event_map_locked(key) || dm_rules_classic(&dm.draft) || dm_event_vetoed(key);
    if (key >= WGR_ITEMS) return false;
    if (dm_item_disabled(key) || dm_item_fixed(key))
        return true;
    const struct WgrItemInfo *it = world_game_rules_item_info(key);
    return !dm_workshop_on(&dm.draft) && it && (it->kind == WgrI_Trap || it->kind == WgrI_Door);
}

static void dm_set_row_state(int key, int state)
{
    if (dm_row_locked(key))
        return;
    if (dm_groups[dm.tab] == WgrI_Count)
    {
        dm_set_event(&dm.draft, key, state != DmOpt_Off);
        return;
    }
    if (key >= WGR_ITEMS) {
        uint8_t *item = &dm.draft.item[world_undead_rule(key-WGR_ITEMS)];
        if (state == DmOpt_Off) *item |= DmRecruitOff;
        else *item &= ~DmRecruitOff;
        return;
    }
    const struct WgrItemInfo *it = world_game_rules_item_info(key);
    const unsigned recruit = dm.draft.item[key] & DmRecruitOff;
    if (state == DmOpt_Off)
    {
        dm.draft.item[key] = recruit | WgrA_Off;
        if (it && it->kind == WgrI_Room && strcmp(it->name, "WORKSHOP") == 0)
            dm_enforce_workshop(&dm.draft);
    }
    else if (it && it->kind == WgrI_Creature)
        dm.draft.item[key] = recruit | WgrA_On | (WgrH_Unlocked << 2);
    else if (state == DmOpt_Unlocked)
        dm.draft.item[key] = WgrA_On | (WgrH_Unlocked << 2);
    else
        dm.draft.item[key] = WgrA_On | (WgrH_Researched << 2);
}

static void dm_cycle_row(int key)
{
    if (dm_row_locked(key))
        return;
    const int cur = dm_row_state(key);
    if (dm_groups[dm.tab] == WgrI_Count || dm_groups[dm.tab] == WgrI_Creature)
        dm_set_row_state(key, cur == DmOpt_Off ? DmOpt_Unlocked : DmOpt_Off);
    else
        dm_set_row_state(key, (cur + 1) % 3);
}

static void dm_option_action(int id)
{
    if (id == FmI_DmOptions)
    {
        dm.editing = true;
        dm.tab = dm.offset = 0;
        dm.draft = dm_room.rules;
        return;
    }
    if (!dm.editing) return;
    int keys[WGR_ITEMS];
    const int n = dm_entries(keys);
    if (id == FmI_DmApply || id == FmI_DmCancel)
    {
        if (id == FmI_DmApply)
        {
            dm_enforce_workshop(&dm.draft);
            dm.setup.rules.world = dm.draft;
        }
        dm.editing = false;
    }
    else if (id == FmI_DmReset)
    {
        struct DmSetup defaults;
        dm_setup_defaults(&defaults);
        dm.draft = defaults.rules.world;
        /* Reset match rules without changing the already generated board. */
        wg_set(&dm.draft.generation,WoGold,wg_value(&dm_room.rules.generation,WoGold));
        wg_set(&dm.draft.generation,WoGems,wg_value(&dm_room.rules.generation,WoGems));
    }
    else if (id >= FmI_DmTab && id < FmI_DmRow)
    {
        dm.tab = id - FmI_DmTab;
        dm.offset = 0;
    }
    else if (id == FmI_DmRuleset)
        dm.dropdown = DropRuleset;
    else if (id == FmI_DmReveal) {
        if (!(dm_room.map_locks & DmLockReveal))
            dm_set_resources_shown(&dm.draft,!dm_resources_shown(&dm.draft));
    }
    else if (dm.tab == DmGeneral)
    {
        const int slot = id - FmI_DmRow;
        if (slot >= DmToggle && slot < DmToggle + DmGeneralCount) {
            const enum DmGeneralRule option = slot - DmToggle;
            if (!dm_general_map_locked(option)) dm_set_general(&dm.draft,option,!dm_general_on(&dm.draft,option));
        } else if (slot >= 0 && slot < DmToggle)
            dm_set_start_choice(&dm.draft.generation, slot < DmStartChoices ? WoMoney : WoImps, slot % DmStartChoices);
    }
    else if (id == FmI_DmAll || id == FmI_DmNone)
    {
        const int target = (id == FmI_DmNone) ? DmOpt_Off :
            ((dm_groups[dm.tab] == WgrI_Count || dm_groups[dm.tab] == WgrI_Creature) ? DmOpt_Unlocked : DmOpt_Researched);
        for (int i = 0; i < n; ++i)
            dm_set_row_state(keys[i], target);
    }
    else if (id >= FmI_DmRow)
    {
        const int row = dm.offset * 2 + id - FmI_DmRow;
        if (row < n) dm_cycle_row(keys[row]);
    }
}

static int dm_item_icon(const struct WgrItemInfo *it)
{
    const struct NamedCommand *descs[] = {room_desc, power_desc, door_desc, trap_desc, creature_desc};
    const long k = get_id(descs[it->kind], it->name);
    /* Custom Undead sprites may only be registered at level start. */
    if (k <= 0) return it->kind == WgrI_Creature ? GPS_room_graveyard_std_l : 0;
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
    const char *tabs[] = {world_text("General"),world_text("Creatures"),world_text("Rooms"),world_text("Spells"),
        world_text("Doors"),world_text("Traps"),world_text("Events")};
    int keys[WGR_ITEMS], selected = 0;
    const int n = dm_entries(keys);
    const int rows = (n+1)/2;
    dm.offset = min(dm.offset,max(0,rows-DmRows/2));
    for (int i = 0; i < n; ++i) selected += dm_row_state(keys[i]) != DmOpt_Off;
    snprintf(dm.summary, sizeof(dm.summary), "%s   %d/%d", tabs[dm.tab], selected, n);
    const TbBool workshop_off = !dm_workshop_on(&dm.draft);
    const TbBool workshop_tab = dm_groups[dm.tab] == WgrI_Door || dm_groups[dm.tab] == WgrI_Trap;
#define DM_ADD(k,id,l,t,w,h,px,txt) fm_add(p,k,id,x+(l)*u,y+(t)*u,x+((l)+(w))*u,y+((t)+(h))*u,(px)*u,txt)
    DM_ADD(FmK_Heading,0,0,0,580,25,19,world_text("Deathmatch rules"));
    const float tab_w = (580-6.f*(DmTabs-1))/DmTabs;
    for (int i = 0; i < DmTabs; ++i)
    {
        struct FmEl *tab = DM_ADD(FmK_Button,FmI_DmTab+i,(tab_w+6)*i,30,tab_w,24,11,tabs[i]);
        if (tab && i == dm.tab) tab->style = UmB_Primary;
    }
    if (dm.tab == DmGeneral)
    {
        DM_ADD(FmK_Label,0,0,64,104,28,13,world_text("Ruleset"));
        struct FmEl *field = DM_ADD(FmK_DmCell,FmI_DmRuleset,110,64,176,28,13,
            dm_rules_classic(&dm.draft) ? world_text("Classic") : world_text("Endless"));
        if (field) field->style = DmCell_Choice;
        struct FmEl *reveal = DM_ADD(FmK_DmOption,FmI_DmReveal,294,64,286,28,13,world_text("Show Resources and Portals"));
        if (reveal && (dm_room.map_locks & DmLockReveal)) dm_lock_option(reveal);
        else if (reveal) reveal->style = dm_resources_shown(&dm.draft) ? DmOpt_Unlocked : DmOpt_Off;
        const char *labels[] = {world_text("Friendly Fire"),world_text("Allow Computer Assist")};
        for (int i = 0; i < DmGeneralCount; ++i) {
            dm.icons[DmToggle+i] = 0;
            struct FmEl *toggle = DM_ADD(FmK_DmOption,FmI_DmRow+DmToggle+i,i*294,99,286,28,13,labels[i]);
            if (toggle && dm_general_map_locked(i)) dm_lock_option(toggle);
            else if (toggle) toggle->style = dm_general_on(&dm.draft,i) ? DmOpt_Unlocked : DmOpt_Off;
        }
        DM_ADD(FmK_Heading,0,0,132,580,22,15,world_text("Economy and resources"));
        for (int row = 0; row < 2; ++row)
        {
            const int setting = row ? WoImps : WoMoney;
            const int current = dm_start_resource(&dm.draft.generation, setting, 0);
            const int top = 156 + row * 66;
            const char *label = row ? world_text("Starting imps") : world_text("Starting gold");
            DM_ADD(FmK_Label,0,0,top,286,22,14,label);
            snprintf(dm.computer[row], sizeof(dm.computer[row]), world_text("Each AI   %d"),
                dm_start_resource(&dm.draft.generation, setting, 1));
            DM_ADD(FmK_Label,0,294,top,286,22,14,dm.computer[row]);
            const float pitch = 586.f/DmStartChoices;
            for (int i = 0; i < DmStartChoices; ++i)
            {
                const int value = dm_start_choice(setting, i);
                snprintf(dm.amounts[row][i], sizeof(dm.amounts[row][i]), "%d", value);
                struct FmEl *choice = DM_ADD(FmK_Button,FmI_DmRow+row*DmStartChoices+i,pitch*i,top+24,pitch-6,29,14,dm.amounts[row][i]);
                if (choice && value == current) choice->style = UmB_Primary;
            }
        }
        DM_ADD(FmK_Note,0,0,289,580,22,11,world_text("Each AI starts with twice your gold and imps."));
    }
    else
    {
        DM_ADD(FmK_Label,0,0,61,210,24,13,dm.summary);
        struct FmEl *all_btn = DM_ADD(FmK_Button,FmI_DmAll,218,61,178,24,12,world_text("Select all"));
        struct FmEl *none_btn = DM_ADD(FmK_Button,FmI_DmNone,402,61,178,24,12,world_text("Clear all"));
        if ((workshop_off && workshop_tab) || (dm_groups[dm.tab] == WgrI_Count && dm_rules_classic(&dm.draft)))
        {
            if (all_btn) all_btn->off = 1;
            if (none_btn) none_btn->off = 1;
        }
        const float column = rows > DmRows/2 ? 278 : 286;
        const struct FmBox list = {x,y+92*u,x+580*u,y+297*u};
        dm_scrollbar(p,list,11*u,30*u,rows,DmRows/2,dm.offset);
        for (int i = 0; i < DmRows && dm.offset * 2 + i < n; ++i)
        {
            const int key = keys[dm.offset * 2 + i];
            const TbBool event = dm_groups[dm.tab] == WgrI_Count;
            const struct WgrItemInfo *it = event ? NULL : dm_entry(key);
            const char *label = event ? world_text(dm_events[key].label) : world_text(it->label);
            dm.icons[i] = event ? dm_events[key].icon : dm_item_icon(it);
            struct FmEl *row = DM_ADD(FmK_DmOption,FmI_DmRow+i,(i%2)*(column+8),92+(i/2)*30,column,25,12,label);
            if (row)
            {
                row->style = (unsigned char)dm_row_state(key);
                row->off = dm_row_locked(key) ? 1 : 0;
                if (dm_event_map_locked(key)) dm_lock_option(row);
            }
        }
        if (workshop_off)
            DM_ADD(FmK_DmWarn,0,0,300,580,19,11,world_text("Workshop off: Traps and Doors are disabled"));
        else if (dm_groups[dm.tab] != WgrI_Creature && dm_groups[dm.tab] != WgrI_Count)
            DM_ADD(FmK_Note,0,0,300,580,19,10,world_text("? = Library research   /   Check = Unlocked at start"));
    }
    DM_ADD(FmK_Button,FmI_DmCancel,0,323,168,27,13,world_text("Cancel"));
    DM_ADD(FmK_Button,FmI_DmReset,176,323,228,27,13,world_text("Restore defaults"));
    DM_ADD(FmK_Button,FmI_DmApply,412,323,168,27,13,world_text("Apply"));
#undef DM_ADD
}

static void dm_paint_warn(struct UiCanvas *c, const struct FmEl *e, float x, float y)
{
    const float w = e->r.x1-e->r.x0, h = e->r.y1-e->r.y0, u = h/22.0f;
    dm_rect(c,x,y,x+w,y+h,3);
    dm_rect(c,x+u,y+u,x+w-u,y+h-u,6);
    if (c)
        ui_text_box(c,UiF_Head,ui_text_fit(UiF_Head,e->px,0,w-16*u,e->text),x+8*u,y,w-16*u,h,1,UM_EMBER,0,false,e->text);
    else
        cgf_text(2,x+8*u,y,w-16*u,h,1,e->px*1.22f,e->text);
}

static void dm_paint_option(struct UiCanvas *c, const struct FmEl *e, float x, float y, int state)
{
    const float w = e->r.x1-e->r.x0, h = e->r.y1-e->r.y0, u = h/27.0f;
    const TbBool hot = !e->off && (state == UmS_Hot || state == UmS_Down);
    const TbBool active = e->style != DmOpt_Off;
    const TbBool fixed = e->style == DmOpt_Fixed;
    const int icon = e->id == FmI_DmReveal ? 0 : dm.icons[e->id - FmI_DmRow];
    const float inset = (icon > 0 ? 36 : 10)*u;
    const float lw = w - inset - (fixed ? 50*u : 32*u);
    const float title_h = e->text2 ? h*.54f : h;
    if (c)
    {
        const struct UmStyle st = {u,um_host_flat()};
        if (e->off) um_well(c,&st,x,y,x+w,y+h,dm_corner());
        else um_button_radius(c,&st,x,y,x+w,y+h,UmB_Normal,state,0,"",dm_corner());
        const float alpha = active ? 1.0f : (e->off ? 0.35f : 0.5f);
        if (icon > 0) um_icon_draw(c,icon,x+2*u,y,x+32*u,y+h,0.92f,alpha);
        ui_text_box(c,UiF_Head,ui_text_fit(UiF_Head,e->px,0,lw,e->text),x+inset,y,lw,title_h,0,
            active ? UM_BRIGHT : UM_DIM,0,false,e->text);
    }
    else
    {
        dm_rect(NULL,x,y,x+w,y+h,hot ? 5 : 6);
        dm_rect(NULL,x+u,y+u,x+w-u,y+h-u,hot ? 0 : (e->off && !fixed ? 6 : 1));
        const struct TbSprite *spr = icon > 0 ? get_panel_sprite(icon) : NULL;
        if (spr && spr->Data && spr->SWidth && spr->SHeight)
        {
            const float scale = 23*u / max(spr->SWidth,spr->SHeight);
            const int sw = spr->SWidth*scale, sh = spr->SHeight*scale;
            LbSpriteDrawScaled(x+17*u-sw/2,y+(h-sh)/2,spr,sw,sh);
        }
        cgf_text(active ? (fixed ? 2 : 1) : 3,x+inset,y,lw,title_h,0,e->px*1.22f,e->text);
    }
    if (e->text2) {
        if (c) ui_text_box(c,UiF_Body,ui_text_fit(UiF_Body,10*u,0,lw,e->text2),
            x+inset,y+title_h,lw,h-title_h,0,UM_GOLD,0,false,e->text2);
        else cgf_text(2,x+inset,y+title_h,lw,h-title_h,0,11*u,e->text2);
    }
    if (fixed)
    {
        const float bx = x+w-45*u, by = y+4*u, bw = 39*u, bh = h-8*u;
        dm_rect(c,bx,by,bx+bw,by+bh,4);
        dm_rect(c,bx+u,by+u,bx+bw-u,by+bh-u,6);
        const char *tag = world_text("Fixed");
        if (c)
            ui_text_box(c,UiF_Head,ui_text_fit(UiF_Head,10.5f*u,0,bw-4*u,tag),bx+2*u,by,bw-4*u,bh,1,UM_GOLD,0,false,tag);
        else
            cgf_text(2,bx+2*u,by,bw-4*u,bh,1,11.0f*u,tag);
        return;
    }
    const float bx = x+w-23*u, by = y+(h-16*u)*0.5f;
    const int border = e->style == DmOpt_Unlocked || hot ? 7 : (e->style == DmOpt_Researched ? 4 : (e->off ? 6 : 5));
    dm_rect(c,bx,by,bx+16*u,by+16*u,border);
    dm_rect(c,bx+u,by+u,bx+15*u,by+15*u,6);
    if (e->style == DmOpt_Unlocked)
    {
        if (c) {
            um_tick(c,bx+8*u,by+8*u,13*u,hot,state == UmS_Down);
            return;
        }
        for (int i = 0; i < 10; ++i)
        {
            const float t = by + (i < 3 ? 7+i : 13-i)*u;
            dm_rect(c,bx+(2+i)*u,t,bx+(4+i)*u,t+3*u,7);
        }
    }
    else if (e->style == DmOpt_Researched)
    {
        if (c)
            ui_text_box(c,UiF_Head,12.0f*u,bx,by,16*u,16*u,1,UM_GOLD_HI,0,false,"?");
        else
            cgf_text(2,bx,by,16*u,16*u,1,13.0f*u,"?");
    }
    else if (e->off)
        dm_rect(c,bx+4*u,by+7*u,bx+12*u,by+9*u,5);
}
