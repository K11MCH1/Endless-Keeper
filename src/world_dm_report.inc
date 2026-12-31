/* Deathmatch postgame, drawn over every camera like the World Boss report.
 * The clock and selected tab are local. Neither advances the simulation. */
enum { DrGold, DrCreatures, DrRooms, DrStats, DrContinue, DrLegend,
    DrHeight = 660, DrReveal = 5000, DrHold = 3000 };
static const char *const dr_tabs[] = {"Gold", "Creatures", "Rooms", "Stats"};
static const char *const dr_marks[] = {"Defeated","Victory","Disconnected"};
static struct UmHost dr_host = {.name = "match_report", .slot = UmSl_BossWindow, .gen = 0x62000000};
static struct {
    TbBool open, automatic, dragging, test, waiting, frozen, announced, fallback, requested;
    int tab, first, hot, focus, columns, limit, visible, shot, selected, test_step;
    uint8_t events[DmEvents];
    unsigned long started, notice;
    int x, y;
    float w, u;
} dr;

TbBool dm_result_visible(void)
{
    if (replay.load_enable || dm_room.loading || netstate_dedicated()) return false;
    /* Either the replicated elimination or the reliable report may arrive
     * first. Stop showing the live game as soon as either is known. */
    return dm_match_result() >= DmO_Won || (dm_room.active && (dm_summary.samples ||
        (dm_eliminated() & (1u << dm_room.self))));
}

TbBool dm_report_open(void)
{
    return dr.open && dm_result_visible();
}

TbBool dm_report_bar_at(long sx, long sy)
{
    if (!dm_report_open() || dr.waiting || dr.limit <= 0 || dr.u <= 0) return false;
    float x = (sx-dr.x)/dr.u, y = (sy-dr.y)/dr.u;
    return dr.tab == DrStats ? (x >= 277 && x <= dr.w-25 && y >= 563 && y < 596) :
        (x >= dr.w-54 && x <= dr.w-14 && y >= 496 && y < 584);
}

static void dr_layout(void)
{
    int width = max(1,ui_safe_right_edge()-ui_safe_left);
    int height = max(1,ui_safe_bottom_edge()-ui_safe_top);
    dr.u = fminf(width/930.0f,height/(DrHeight+28.0f));
    dr.w = fminf(1290,width/dr.u-28);
    dr.x = ui_safe_left+(width-(int)(dr.w*dr.u))/2;
    dr.y = ui_safe_top+(height-(int)(DrHeight*dr.u))/2;
    dr.columns = min(dm_room.roster.count,(int)((dr.w-302)/142));
}

static void dr_time(char *buf, size_t n, uint32_t turn)
{
    unsigned seconds = turn/max(1u,dm_summary.rate);
    snprintf(buf,n,"%02u:%02u",seconds/60,seconds%60);
}

static void dr_name(char *buf, size_t n, int seat)
{
    const struct DmMember *m = &dm_room.roster.member[seat];
    if (m->bot) snprintf(buf,n,"%s %d",world_text("AI"),m->slot);
    else SDL_strlcpy(buf,m->name,n);
}

static UiColour dr_colour(int seat)
{
    uint8_t rgb[3];
    dm_colour_rgb(dm_room.roster.member[seat].colour,dm_shade(seat),rgb);
    return UIC(rgb[0],rgb[1],rgb[2],255);
}

static void dr_text(struct UiCanvas *c, float x, float y, float w, float h, float px, int align, UiColour col, const char *text)
{
    float u = dr.u;
    float size = ui_text_fit(UiF_Body,px*u,0,w*u,text);
    ui_text_box(c,UiF_Body,size,x*u,y*u,w*u,h*u,align,col,0,true,text);
}

static void dr_rect(struct UiCanvas *c, float x, float y, float w, float h, float radius, UiColour col)
{
    float u = dr.u;
    ui_fill_rrect(c,x*u,y*u,(x+w)*u,(y+h)*u,radius*u,col,col,false);
}

static void dr_icon(struct UiCanvas *c, int kind, float x, float y, float size)
{
    float u = dr.u;
    if (kind == DmDefeat) {
        um_icon_draw(c,GPS_plyrsym_symbol_player_any_dead,x*u,y*u,(x+size)*u,(y+size)*u,1,1.3f);
    } else if (kind == DmVictory) {
        /* A five-point gold crown. */
        const float pts[] = {0,2, 3,5, 5,0, 7,5, 10,2, 9,8, 1,8};
        float xy[14];
        for (int i = 0; i < 14; ++i) xy[i] = ((i%2 ? y : x)+pts[i]*size/10)*u;
        const int count = 7;
        ui_fill_path(c,xy,&count,1,UM_GOLD_HI);
        dr_rect(c,x+size*.1f,y+size*.9f,size*.8f,size*.1f,0,UM_GOLD);
    } else {
        UiColour red = UIC(255,108,77,255);
        ui_stroke_rrect(c,x*u,y*u,(x+size)*u,(y+size)*u,size*u*.5f,size*u*.13f,red);
        float xy[] = {(x+size*.81f)*u,(y+size*.11f)*u,(x+size*.9f)*u,(y+size*.2f)*u,
            (x+size*.2f)*u,(y+size*.9f)*u,(x+size*.11f)*u,(y+size*.81f)*u};
        const int count = 4;
        ui_fill_path(c,xy,&count,1,red);
    }
}

static int dr_value(int seat, int index)
{
    const struct DmPoint *p = &dm_summary.sample[index].point[seat];
    if (dr.tab == DrGold) return p->gold;
    return dr.tab == DrCreatures ? p->creatures : p->rooms;
}

static float dr_row_height(void)
{
    return fminf(38,340.0f/dm_room.roster.count);
}

static float dr_badge_side(void)
{
    return dr.tab == DrStats ? 28 : fminf(28,dr_row_height()-2);
}

static int dr_badges(struct ProfileBadge *list)
{
    const TbBool stats = dr.tab == DrStats;
    const float row = dr_row_height(), side = dr_badge_side();
    int count = 0;
    for (int i = 0; i < (stats ? dr.columns : dm_room.roster.count); ++i) {
        const int seat = stats ? dr.first+i : i;
        const struct PlayerCard *card = dm_player_card(seat);
        if (!card) continue;
        float x = 59;
        if (stats) {
            char name[64];
            dr_name(name,sizeof(name),seat);
            const float w = (dr.w-302)/dr.columns;
            const float text = fminf(w-14-side-4,ui_text_width(UiF_Body,20*dr.u,0,name)/dr.u);
            x = 277+i*w+(w-text-side-4)*.5f;
        }
        float y = stats ? 124 : 133+i*row+(row-side)*.5f;
        list[count++] = (struct ProfileBadge){card,dr.x+x*dr.u,dr.y+y*dr.u,side*dr.u,seat};
    }
    return count;
}

static int dr_event_cols(void)
{
    return dr.w >= 1060 ? 3 : 2;
}

static TbBool dr_matches(const struct DmMark *m)
{
    if (dr.selected < 0) return false;
    return m->team ? m->team == dm_room.roster.member[dr.selected].team : m->seat == dr.selected;
}

static void dr_filter_events(float fraction)
{
    /* A pinned selection takes priority over hover. Include the team's
     * markers and move even the last seat's events into view. */
    int selected = dr.focus >= 0 ? dr.focus : dr.hot >= DrLegend ? dr.hot-DrLegend : -1;
    if (selected != dr.selected) dr.first = 0;
    dr.selected = selected;
    double turn = fraction*(double)dm_summary.sample[dm_summary.samples-1].turn;
    dr.visible = 0;
    for (int highlight = selected >= 0; highlight >= 0; --highlight) {
        for (unsigned i = 0; i < dm_summary.events; ++i) {
            const struct DmMark *m = &dm_summary.mark[i];
            if (m->turn > turn) break;
            if (dr_matches(m) == highlight) dr.events[dr.visible++] = i;
        }
    }
    int cols = dr_event_cols();
    dr.limit = max(0,(dr.visible+cols-1)/cols-2);
    dr.first = min(dr.first,dr.limit);
}

static void dr_events(struct UiCanvas *c)
{
    char time[24], name[64];
    int cols = dr_event_cols();
    float w = (dr.w-64)/cols;
    for (int i = 0; i < cols*2 && i+dr.first*cols < dr.visible; ++i) {
        const struct DmMark *m = &dm_summary.mark[dr.events[i+dr.first*cols]];
        float x = 28 + i%cols*w, y = 504 + i/cols*36;
        TbBool highlighted = dr_matches(m);
        dr_rect(c,x,y,w-8,31,4,highlighted ? UIC(250,189,74,46) : UIC(10,6,7,152));
        dr_time(time,sizeof(time),m->turn);
        if (m->team) snprintf(name,sizeof(name),"%s %d",world_text("Team"),m->team);
        else dr_name(name,sizeof(name),m->seat);
        dr_text(c,x+7,y,54,31,16,1,UM_SOFT,time);
        if (highlighted) dr_rect(c,x+61,y+1,29,29,14,UIC(237,173,60,93));
        dr_icon(c,m->kind,x+66,y+6,19);
        dr_text(c,x+95,y,(w-113)*.53f,31,17,0,m->team ? UM_LIGHT : dr_colour(m->seat),name);
        dr_text(c,x+95+(w-113)*.53f,y,(w-113)*.47f,31,16,2,UM_BRIGHT,world_text(dr_marks[m->kind]));
        if (dr.selected >= 0 && !highlighted) dr_rect(c,x,y,w-8,31,4,UIC(8,5,4,112));
    }
    if (dr.limit > 0) {
        float h = fmaxf(10,134.0f/(dr.limit+2));
        dr_rect(c,dr.w-33,504,7,67,3,UIC(0,0,0,170));
        dr_rect(c,dr.w-33,504+(67-h)*dr.first/dr.limit,7,h,3,UM_GOLD);
    }
}

static void dr_chart(struct UiCanvas *c, const struct UmStyle *st, float fraction)
{
    const float u = dr.u, l = 342, r = dr.w-52, top = 157, bottom = 445;
    const float row = dr_row_height();
    const int n = dm_room.roster.count, last = (int)dm_summary.samples-1;
    const uint32_t duration = max(1u,dm_summary.sample[last].turn);
    const double now = fraction*(double)duration;
    char buf[48];
    um_well(c,st,24*u,119*u,(dr.w-24)*u,488*u,7*u);
    int current = 0;
    while (current < last && dm_summary.sample[current+1].turn <= now) ++current;
    double hi = 1, lo = 0;
    for (int i = 0; i < n; ++i) {
        float y = 133 + i*row;
        UiColour colour = dr_colour(i);
        if (dr.selected == i) {
            dr_rect(c,32,y,206,row,4,UIC(245,204,118,57));
            dr_rect(c,32,y+1,3,row-2,1,UM_GOLD_HI);
        }
        dr_rect(c,41,y+row*.5f-5,10,10,2,colour);
        dr_name(buf,sizeof(buf),i);
        const float space = dm_player_card(i) ? dr_badge_side()+4 : 0;
        dr_text(c,60+space,y,105-space,row,17,0,dr.selected == i ? UM_GOLD_HI : UM_BRIGHT,buf);
        snprintf(buf,sizeof(buf),"%d",dr_value(i,current));
        dr_text(c,170,y,62,row,17,2,colour,buf);
        for (int j = 0; j <= last; ++j) {
            int value = dr_value(i,j);
            hi = fmax(hi,value);
            lo = fmin(lo,value);
        }
    }
    dr_rect(c,245,130,1,347,0,UIC(230,183,98,82));
    /* Integral steps on sparse charts, round steps for large gold values. */
    double step = pow(10.0,floor(log10((hi-lo)/5)));
    double factor = (hi-lo)/(step*5);
    step = fmax(1,step*(factor <= 1 ? 1 : factor <= 2 ? 2 : factor <= 5 ? 5 : 10));
    hi = ceil(hi/step)*step;
    lo = floor(lo/step)*step;
    float scale = (float)((bottom-top)/(hi-lo));
    for (double value = lo; value <= hi; value += step) {
        float y = bottom-(float)(value-lo)*scale;
        dr_rect(c,l,y,r-l,1,0,UIC(252,220,168,47));
        snprintf(buf,sizeof(buf),"%.0f",value);
        dr_text(c,250,y-12,l-260,24,16,2,UM_SOFT,buf);
    }
    const int ticks = min(7u,max(1u,duration/dm_summary.rate));
    for (int i = 0; i <= ticks; ++i) {
        float x = l + (r-l)*i/ticks;
        dr_rect(c,x,top,1,bottom-top,0,UIC(252,220,168,29));
        dr_time(buf,sizeof(buf),(uint32_t)((uint64_t)duration*i/ticks));
        dr_text(c,x-29,bottom+5,58,28,16,1,UM_SOFT,buf);
    }
    float front = l+(r-l)*fraction;
    if (fraction < 1) dr_rect(c,front,top,1.4f,bottom-top,0,UM_GOLD);
    /* Paint the highlighted series last, even if all balances coincide. */
    for (int pass = 0; pass <= n; ++pass) {
        int i = pass == n ? dr.selected : pass;
        if (i < 0 || (i == dr.selected && pass != n)) continue;
        const TbBool selected = dr.selected == i;
        UiColour colour = dr_colour(i);
        if (!selected && dr.selected >= 0) colour = (colour & 0xffffffu) | 0x49000000u;
        float width = selected ? 3.8f : 2;
        float x = l, y = bottom-(float)(dr_value(i,0)-lo)*scale;
        for (int j = 1; j <= current; ++j) {
            if (dr_value(i,j) == dr_value(i,j-1)) continue;
            float xx = l+(r-l)*dm_summary.sample[j].turn/duration;
            float yy = bottom-(float)(dr_value(i,j)-lo)*scale;
            dr_rect(c,x-width/2,y-width/2,xx-x+width,width,width/2,colour);
            dr_rect(c,xx-width/2,fminf(y,yy)-width/2,width,fabsf(y-yy)+width,width/2,colour);
            x = xx; y = yy;
        }
        dr_rect(c,x-width/2,y-width/2,front-x+width,width,width/2,colour);
        if (selected) dr_rect(c,front-6,y-6,12,12,6,UM_LIGHT);
        dr_rect(c,front-3.5f,y-3.5f,7,7,3.5f,colour);
    }
    /* Cluster simultaneous events by kind. The log below retains every
     * timestamp and name, even when the last two teams finish together. */
    float previous = -100;
    unsigned kinds = 0;
    for (int i = 0; i < dr.visible; ++i) {
        const struct DmMark *m = &dm_summary.mark[dr.events[i]];
        if (dr.selected >= 0 && !dr_matches(m)) break;
        float x = l+(r-l)*m->turn/duration;
        if (x-previous >= 23) {
            previous = x;
            kinds = 0;
            dr_rect(c,x,top,1,bottom-top,0,UIC(255,183,81,87));
        }
        if (kinds & (1u << m->kind)) continue;
        if (kinds) {
            int offset = (kinds & (kinds-1)) ? 44 : 22;
            x = previous + (previous > r-45 ? -offset : offset);
        }
        kinds |= 1u << m->kind;
        if (dr.selected >= 0) {
            dr_rect(c,x-13,top-30,26,26,13,UIC(237,173,60,83));
            dr_icon(c,m->kind,x-10,top-27,20);
        } else dr_icon(c,m->kind,x-9,top-26,18);
    }
    dr_events(c);
}

static void dr_stats(struct UiCanvas *c, const struct UmStyle *st)
{
    const char *const row[] = {"Match length","Creatures attracted","Creatures lost","Creatures killed",
        "Creatures converted","Temple creatures","Favorite creature","Rooms placed","Rooms lost","Rooms destroyed",
        "Rooms captured","Avg gold income per minute","Gold gathered (total)"};
    const float u = dr.u, w = (dr.w-302)/dr.columns;
    const uint32_t duration = dm_summary.sample[dm_summary.samples-1].turn;
    um_well(c,st,24*u,119*u,(dr.w-24)*u,566*u,6*u);
    for (int k = 0; k < 13; ++k) {
        float y = 156+k*31;
        if (!(k%2)) dr_rect(c,29,y,dr.w-58,31,2,UIC(220,185,154,21));
        dr_text(c,42,y,228,31,18,0,UM_LIGHT,world_text(row[k]));
    }
    for (int col = 0; col < dr.columns; ++col) {
        int seat = col+dr.first;
        const struct DmTotals *t = &dm_summary.totals[seat];
        uint32_t values[] = {0,t->attracted,t->lost,t->killed,t->converted,t->temple,0,t->placed,t->rooms_lost,
            t->destroyed,t->captured,0,t->gathered};
        float x = 277+col*w;
        char buf[64];
        dr_name(buf,sizeof(buf),seat);
        dr_rect(c,x,125,1,434,0,UIC(244,197,121,58));
        const float space = dm_player_card(seat) ? dr_badge_side()+4 : 0;
        dr_text(c,x+7+space,120,w-14-space,36,20,1,dr_colour(seat),buf);
        for (int k = 0; k < 13; ++k) {
            const char *text = buf;
            if (!k) dr_time(buf,sizeof(buf),duration);
            else if (k == 6) text = t->favorite && t->favorite < CREATURE_TYPES_MAX ?
                get_string(creature_stats_get(t->favorite)->namestr_idx) : "-";
            else if (k == 11) snprintf(buf,sizeof(buf),"%.2f",t->gathered*60.0*dm_summary.rate/max(1u,duration));
            else snprintf(buf,sizeof(buf),"%u",values[k]);
            dr_text(c,x+6,156+k*31,w-12,31,18,1,UM_BRIGHT,text);
        }
    }
    if (dr.limit > 0) {
        float bar = (dr.w-302)/dm_room.roster.count;
        dr_rect(c,277,574,dr.w-302,8,4,UIC(0,0,0,170));
        dr_rect(c,277+bar*dr.first,574,bar*dr.columns,8,4,UM_GOLD);
    }
}

static TbBool dr_defeated(void)
{
    if (!dm_room.active) return dm_match_result() == DmO_Lost;
    unsigned eliminated = dm_summary.samples ? dm_summary.eliminated : dm_eliminated();
    return (eliminated & (1u << dm_room.self)) != 0;
}

TbBool dm_finish_text(char *text, size_t size)
{
    if (!dm_result_visible()) return false;
    const char *result = dr_defeated() ? "You've been defeated." :
        (dm_match_result() == DmO_Draw ? "Draw" : "Victory");
    const char *action = world_touch_enabled() ? get_string(GUIStr_FinishLevel) : world_text("Hit SPACE to leave.");
    snprintf(text,size,"%s\n%s",world_text(result),action);
    return true;
}

static void dr_notice(void)
{
    dr.announced = true;
    dr.notice = LbTimerClock();
    dr.test = (getenv("KFX_DM_REPORT_TEST") && getenv("KFX_RULETEST") &&
        !strcmp(getenv("KFX_RULETEST"),"deathmatch")) ||
        (dm_room.online && online_loopback() && getenv("KFX_ONLINE_TEST"));
    dr.shot = -2;
    world_game_menu_close();
    world_pentagram_screen_close();
    world_social_screen_close();
    world_keeper_panel_close();
    world_inventory_close();
    world_level_window_close();
    turn_off_menu(GMnu_CREATURE_WINDOW);
    turn_off_menu(GMnu_WORLD_BOSS_PICK);
    if (dr_defeated() && !dm_room.leaving) {
        silence_dungeon_messages();
        clear_messages();
        output_message(SMsg_LevelFailed,0);
    }
    /* This is a local window. Never insert events into a thin client's world.
     * A reliable report may reach it before the last game frame. */
    dr.fallback = get_local_view_type() != PVT_DungeonTop || get_local_map_fade() != PVT_None || !local_state.show_gui;
    if (!dr.fallback) {
        for (int i = 1; i < EVENTS_COUNT; ++i) {
            const struct Event *e = &game.event[i];
            if ((e->flags & EvF_Exists) && e->owner == my_player_number &&
                e->kind == EvKind_Information && e->target == DmFinishNotice) {
                activate_event_box(i);
                int menu = menu_id_to_number(GMnu_TEXT_INFO);
                if (menu < 0) break;
                /* The first visible frame is also the last. Finish the fade
                 * now or the frozen dialog will have no text. */
                set_menu_visible_on(GMnu_TEXT_INFO);
                active_menus[menu].visual_state = 2;
                SYNCLOG("Deathmatch: information %d, defeated %d",i,(int)dr_defeated());
                return;
            }
        }
        dr.fallback = true;
    }
}

static void dr_fallback_notice(void)
{
    /* Hidden HUD, possession, parchment, or no free event slot. */
    char text[384];
    dm_finish_text(text,sizeof(text));
    char *next = strchr(text,'\n');
    if (next) *next++ = '\0';
    float u = fminf(MyScreenWidth/600.0f,MyScreenHeight/450.0f);
    struct UmStyle st = {u,um_host_flat()};
    if (um_host_begin(&dr_host,(int)(348*u),(int)(90*u),text)) {
        struct UiCanvas *c = &dr_host.canvas;
        const unsigned long now = LbTimerClock();
        um_window(c,&st,6*u,6*u,342*u,84*u);
        um_icon_draw(c,event_button_info[EvKind_Information].bttn_sprite,15*u,20*u,65*u,70*u,1,1);
        ui_text_box(c,UiF_Head,ui_text_fit(UiF_Head,18*u,0,256*u,text),70*u,14*u,256*u,31*u,0,UM_GOLD_HI,0,true,text);
        if (next) ui_text_box(c,UiF_Body,ui_text_fit(UiF_Body,17*u,0,256*u,next),70*u,45*u,256*u,29*u,0,UM_LIGHT,0,true,next);
        um_host_painted(&dr_host,now);
    }
    um_host_show(&dr_host,(MyScreenWidth-(int)(348*u))/2,ui_safe_bottom_edge()-(int)(103*u));
}

static void dr_tab(int tab)
{
    dr.started = LbTimerClock();
    dr.tab = tab;
    dr.first = dr.visible = dr.limit = 0;
    dr.dragging = false;
    SYNCLOG("Deathmatch: report tab %d, %u samples, %u events, %u turns",tab,
        dm_summary.samples,dm_summary.events,dm_summary.sample[dm_summary.samples-1].turn);
}

static int dr_hit(float x, float y)
{
    if (y >= 602 && y < 645 && fabsf(x-dr.w*.5f) < 113) return DrContinue;
    if (y >= 61 && y < 105 && x >= 24 && x < dr.w-24) {
        float w = (dr.w-40)*.25f;
        int index = (int)((x-24)/w);
        if (x < 24+(index+1)*w-8) return index;
    }
    if (dr.tab != DrStats && x >= 32 && x <= 238 && y >= 133 && y < 133+dr_row_height()*dm_room.roster.count)
        return DrLegend+(int)((y-133)/dr_row_height());
    return -1;
}

static void dr_continue(void)
{
    um_host_forget(&dr_host);
    dr.waiting = true;
    if (!dm_room.active) {
        gui_quit_game(NULL);
        return;
    }
    if (dm_report.finished) {
        dm_room.returning = true;
        quit_game = true;
    }
}

TbBool dm_result_inputs(void)
{
    if (!dm_result_visible()) {
        if (dr.announced) {
            if (dr.open) profile_close();
            um_host_forget(&dr_host);
            memset(&dr,0,sizeof(dr));
        }
        if (dm_room.leaving && dm_room.active) {
            gm_pause_tick();
            return true;
        }
        return false;
    }
    dm_result_prepare();
    if (dr.open && profile_input()) return true;
    unsigned long now = LbTimerClock();
    if (dr.test && !dr.open && now-dr.notice >= 1000) {
        if (world_touch_enabled()) world_touch_test_finish();
        else lbKeyOn[KC_SPACE] = 1;
    }
    const TbBool finish = world_touch_finish_pressed() || is_game_key_pressed(Gkey_FinishLevel,true,false) ||
        is_key_pressed(KC_SPACE,KMod_DONTCARE);
    TbBool click = left_button_clicked, down = left_button_held;
    left_button_clicked = left_button_released = right_button_clicked = right_button_released = 0;
    wheel_scrolled_up = wheel_scrolled_up && dr.open;
    wheel_scrolled_down = wheel_scrolled_down && dr.open;
    clear_key_pressed(KC_SPACE);
    if (dr.waiting) {
        if (dm_report.finished) dr_continue();
        return true;
    }
    if (!dr.open) {
        if (finish || dm_room.leaving) dr.requested = true;
        if (dr.requested && (!dm_room.active || dm_summary.samples)) {
            if (dm_room.active) {
                dr.open = dr.automatic = true;
                dr.focus = dr.hot = -1;
                dr_tab(DrGold);
            } else dr_continue();
        }
        return true;
    }
    dr_layout();
    float x = (GetMouseX()-dr.x)/dr.u, y = (GetMouseY()-dr.y)/dr.u;
    if (dr.test && dr.tab == DrGold && now-dr.started >= DrReveal) {
        /* Exercise the real legend hit boxes, pin, move off and clear. */
        unsigned long age = now-dr.started-DrReveal;
        if (dr.test_step == 0) {
            x = 114;
            y = 133 + (dm_room.roster.count-.5f)*dr_row_height();
            if (age >= 200) {
                click = true;
                dr.test_step = 1;
            }
        } else if (dr.test_step == 1) {
            x = 430;
            y = 230;
            if (age >= 1300) {
                SYNCLOG("Deathmatch: pinned seat %d, highlighted %d",dr.focus,dr.selected);
                x = 10;
                click = true;
                dr.test_step = 2;
            }
        } else if (dr.test_step == 2) {
            SYNCLOG("Deathmatch: outside click, pinned seat %d",dr.focus);
            dr.test_step = 3;
        }
    }
    if (click) {
        struct ProfileBadge list[DmMaxRealms];
        const int count = dr_badges(list);
        int seat = profile_badge_hit(list,count,dr.x+x*dr.u,dr.y+y*dr.u);
        if (seat >= 0) {
            dr.automatic = false;
            profile_inspect(false,dm_player_card(seat),dm_room.roster.member[seat].name);
            return true;
        }
    }
    dr.hot = dr_hit(x,y);
    if (world_touch_enabled() && !click && !down) dr.hot = -1;
    if ((click && dr.hot == DrContinue) || is_key_pressed(KC_RETURN,KMod_DONTCARE) ||
        (dr.test && dr.tab == DrStats && now-dr.started >= 1400)) {
        clear_key_pressed(KC_RETURN);
        dr_continue();
        return true;
    }
    if (click && (x < 24 || x >= dr.w-24 || y < 119 || y >= 488)) dr.focus = -1;
    if (click && dr.hot >= 0 && dr.hot <= DrStats) {
        dr.automatic = false;
        dr_tab(dr.hot);
    } else if (click && dr.hot >= DrLegend) {
        int seat = dr.hot-DrLegend;
        dr.focus = seat;
    }
    if (dr.limit) {
        if (wheel_scrolled_down || wheel_scrolled_up) {
            dr.first += wheel_scrolled_down ? 1 : -1;
            dr.automatic = false;
        }
        TbBool stats = dr.tab == DrStats;
        if (click && dm_report_bar_at(GetMouseX(),GetMouseY())) dr.dragging = true;
        if (dr.dragging) {
            float pos = stats ? (x-277)/(dr.w-302) : (y-504)/67;
            int window = stats ? dr.columns : 2;
            dr.first = (int)roundf(pos*(dr.limit+window)-window*.5f);
            dr.dragging = down;
            dr.automatic = false;
        }
        dr.first = clamp(dr.first,0,dr.limit);
    }
    wheel_scrolled_up = wheel_scrolled_down = false;
    return true;
}

void dm_result_prepare(void)
{
    if (dm_result_visible() && !dr.announced) dr_notice();
}

TbBool dm_hold_frame(void)
{
    return dm_result_visible() && dr.frozen && !dr.open;
}

static void dr_test_capture(int tab)
{
    if (!dr.test || tab <= dr.shot) return;
    dr.shot = tab;
    char path[96];
    snprintf(path,sizeof(path),"scrshots/dm_report_%d.png",tab+1);
    take_screenshot(path);
}

void dm_result_draw(void)
{
    if (!dm_result_visible()) return;
    set_pointer_graphic_menu();
    if (dr.open && profile_visible()) { profile_draw(); return; }
    if (!dr.open) {
        if (dr.fallback) dr_fallback_notice();
        if (world_touch_enabled()) world_touch_draw(true);
        dr_test_capture(-1);
        dr.frozen = true;
        SYNCLOG("Deathmatch: frame held for result at turn %lu, fallback %d",(unsigned long)game.play_gameturn,(int)dr.fallback);
        return;
    }
    if (dr.waiting) {
        front_dm_waiting();
        dr_test_capture(DrStats+1);
        return;
    }
    dr_layout();
    unsigned long now = LbTimerClock(), age = now-dr.started;
    if (dr.automatic && dr.tab < DrStats && age >= DrReveal+DrHold) {
        dr_tab(dr.tab+1);
        age = 0;
    }
    float fraction = fminf(1,age/(float)DrReveal);
    if (dr.tab == DrStats) dr.limit = dm_room.roster.count-dr.columns;
    else dr_filter_events(fraction);
    const float u = dr.u;
    struct UmStyle st = {u,um_host_flat()};
    char key[128], time[32];
    snprintf(key,sizeof(key),"%d %d %d %d %d %u",dr.tab,dr.hot,dr.focus,dr.first,dr.visible,
        dr.tab == DrStats ? 0 : (unsigned)(fraction*150));
    if (um_host_begin(&dr_host,(int)ceilf(dr.w*u),(int)ceilf(DrHeight*u),key)) {
        struct UiCanvas *c = &dr_host.canvas;
        um_window(c,&st,0,0,dr.w*u,DrHeight*u);
        dr_time(time,sizeof(time),dm_summary.sample[dm_summary.samples-1].turn);
        dr_text(c,28,9,230,45,18,0,UM_SOFT,dm_room.roster.map);
        dr_text(c,dr.w-228,9,200,45,20,2,UM_GOLD_HI,time);
        ui_text_box(c,UiF_Head,29*u,dr.w*.25f*u,7*u,dr.w*.5f*u,46*u,1,UM_LIGHT,.5f*u,true,world_text("Match Report"));
        for (int i = 0; i <= DrStats; ++i) {
            float x = 24+i*(dr.w-40)*.25f;
            um_button(c,&st,x*u,61*u,(x+(dr.w-40)*.25f-8)*u,105*u,i == dr.tab ? UmB_Primary : UmB_Normal,
                i == dr.hot ? UmS_Hot : UmS_Normal,19*u,world_text(dr_tabs[i]));
        }
        if (dr.tab == DrStats) dr_stats(c,&st);
        else dr_chart(c,&st,fraction);
        um_rule(c,&st,24*u,589*u,(dr.w-24)*u);
        um_button(c,&st,(dr.w*.5f-113)*u,602*u,(dr.w*.5f+113)*u,645*u,UmB_Primary,
            dr.hot == DrContinue ? UmS_Hot : UmS_Normal,21*u,world_text("Continue"));
        um_host_painted(&dr_host,now);
    }
    um_host_show(&dr_host,dr.x,dr.y);
    struct ProfileBadge list[DmMaxRealms];
    const int count = dr_badges(list);
    profile_badges_draw(list,count);
    if (dr.tab == DrStats || (fraction == 1 && age >= DrReveal+300)) dr_test_capture(dr.tab);
}
