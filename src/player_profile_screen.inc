/** @file player_profile_screen.inc
 * Shared layout for the frontend, the lobby and Social. Classic uses the
 * appropriate frontend or in-game font set. All hit areas come from this layout.
 */
enum ProfileAction {
    PrNone, PrOverview, PrEndless, PrDeathmatch, PrAchievements, PrStats, PrHistory,
    PrOpponents, PrFormat, PrRules, PrPrev, PrNext, PrBack, PrPortrait, PrOnline, PrRow = 20, PrActions = 96,
    PrRows = 6, PrSidebar = 208, PrWidth = 800+PrSidebar, PrHeight = 516
};
static struct {
    TbBool open, front, history, remote, online, from_stats;
    char name[64];
    int tab, opponents, format, rules, page, detail, sheet, pages, hot;
    float u, x, y;
    struct GmR hit[PrActions];
    struct ProfileTotals worlds, matches;
    int rows[PrRows];
    uint32_t serial;
} pp;
/* Snapshot the card on open. The player's slot can disappear or be reused. */
static struct PlayerCard inspected;
static struct UmHost pp_host = {.name="profile",.slot=UmSl_GameMenu,.gen=0x64000000};
static const char *const pp_results[] = {"Endless","Unresolved","Victory","Defeated","Draw"};

static TbBool pp_accept(const struct CareerEntry *e)
{
    if (pp.tab != PrDeathmatch) return true;
    if (pp.opponents && (pp.opponents == 1) != !!(e->flags & CareerPvp)) return false;
    if (pp.format && (pp.format == 1) != !!(e->flags & CareerTeams)) return false;
    return !pp.rules || (pp.rules == 1) == !!(e->flags & CareerClassic);
}

static void pp_refresh(void)
{
    const struct Career *db = pp.remote ? NULL : profile_read();
    ++pp.serial;
    if (pp.remote) {
        pp.worlds = inspected.worlds;
        pp.matches = inspected.matches;
        pp.pages = 1;
        return;
    }
    pp.worlds = pp.matches = (struct ProfileTotals){0};
    for (int i = 0; i < PrRows; ++i) pp.rows[i] = -1;
    int count = 0;
    if (db) for (uint32_t i = 0; i < db->count; ++i) {
        const struct CareerEntry *e = &db->rows[i];
        const TbBool world = e->result == CareerWorld;
        if (!world && !pp_accept(e)) continue;
        profile_add_totals(world ? &pp.worlds : &pp.matches,e);
        if (world != (pp.tab == PrEndless)) continue;
        int k = count++ - pp.page*PrRows;
        if (k >= 0 && k < PrRows) pp.rows[k] = i;
    }
    pp.pages = pp.history ? max(1,(count+PrRows-1)/PrRows) : 1;
    if (pp.detail >= 0 && db && pp.detail < (int)db->count)
        pp.pages = max(1,(db->rows[pp.detail].count+7)/8);
}

static void pp_date(char *dst, size_t n, uint64_t stamp)
{
    const time_t date = (time_t)stamp;
    const struct tm *parts = localtime(&date);
    if (!parts || !strftime(dst,n,"%Y-%m-%d",parts)) SDL_strlcpy(dst,"-",n);
}

#include "player_badges.inc"
#include "player_portrait_screen.inc"

static void ol_close(void);
static void ol_click(int action);
static void ol_input(void);

void profile_close(void)
{
    if (!pp.open) return;
    if (pp.online || pp.from_stats) ol_close();
    pp.open = false;
    pe_finish();
    um_host_forget(&pe_card);
    um_host_forget(&pp_host);
}

TbBool profile_visible(void) { return pp.open; }

static void pp_open(TbBool frontend, const struct PlayerCard *remote, const char *name)
{
    if (!remote && !frontend) profile_observe(true);
    memset(&pp,0,sizeof(pp));
    pp.front = frontend;
    if (remote) {
        pp.remote = true;
        memcpy(&inspected,remote,player_card_size(remote));
        SDL_strlcpy(pp.name,name,sizeof(pp.name));
        SYNCLOG("Profile: inspecting remote player (%d frames)",inspected.frames);
    }
    pp.open = true;
    pp.tab = PrOverview;
    pp.detail = -1;
    pp_refresh();
}

void profile_show(TbBool frontend)
{
    pp_open(frontend,NULL,NULL);
}

void profile_inspect(TbBool frontend, const struct PlayerCard *card, const char *name)
{
    /* No profile for an AI, empty seat or peer without a card. Never substitute ours. */
    if (!card || !card->version) return;
    if (card == player_card_local()) profile_show(frontend);
    else pp_open(frontend,card,name);
}

static void pp_act(int action)
{
    if (action <= PrNone || action >= PrRow+PrRows) return;
    if (pp.remote && action > PrAchievements && action != PrBack) return;
    /* My Stats can stay on its current page while the local portrait is
     * being edited. The two windows share one surface and hit map. */
    if (pp.from_stats && (action == PrOnline || (action == PrBack && pp.detail < 0))) {
        pp.from_stats = false;
        profile_close();
        memset(&pp,0,sizeof(pp));
        pp.front = pp.open = pp.online = true;
        return;
    }
    if (action == PrOnline && pp.front) { profile_online(); return; }
    if (action == PrPortrait) { pe.open = true; return; }
    if (action >= PrRow) {
        pp.detail = pp.rows[action-PrRow];
        pp.sheet = 0;
    } else if (action == PrBack) {
        if (pp.detail < 0) { profile_close(); return; }
        pp.detail = -1;
    } else if (action == PrPrev || action == PrNext) {
        int *page = pp.detail < 0 ? &pp.page : &pp.sheet;
        *page = max(0,min(pp.pages-1,*page+(action == PrNext ? 1 : -1)));
    } else {
        pp.detail = -1;
        pp.page = 0;
        if (action <= PrAchievements) {
            pp.tab = action;
            pp.history = false;
        }
        if (action == PrHistory || action == PrStats) pp.history = action == PrHistory;
        if (action == PrOpponents) pp.opponents = (pp.opponents+1)%3;
        if (action == PrFormat) pp.format = (pp.format+1)%3;
        if (action == PrRules) pp.rules = (pp.rules+1)%3;
    }
    pp_refresh();
}

static int pp_hit(float x, float y)
{
    for (int i = 1; i < PrActions; ++i)
        if (pp.hit[i].x1 > pp.hit[i].x0 && gm_in(&pp.hit[i],x,y)) return i;
    return PrNone;
}

void profile_test_click(int action)
{
    if (pp.open && pp.online) { ol_click(action); return; }
    if (pp.open && pe.open) { pe_test_click(action); return; }
    if (!pp.open || action < 1 || action >= PrRow+PrRows) return;
    struct GmR r = pp.hit[action];
    int hit = pp_hit((r.x0+r.x1)*.5f,(r.y0+r.y1)*.5f);
    SYNCLOG("Profile: action %d hit %d, tab %d, history %d, worlds %u, matches %u, wins %u, pending %u",
        action,hit,pp.tab,(int)pp.history,pp.worlds.count,pp.matches.count,pp.matches.wins,pp.matches.pending);
    if (hit == action) pp_act(action);
}

TbBool profile_input(void)
{
    if (!pp.open) return false;
    if (pp.online) { ol_input(); return true; }
    pe_poll();
    int a = 0;
    if (pe.open) pe_input();
    else if (lbKeyOn[KC_ESCAPE] || right_button_clicked) a = PrBack;
    else if (left_button_clicked) a = pp_hit(GetMouseX(),GetMouseY());
    else if (wheel_scrolled_down || lbKeyOn[KC_RIGHT]) a = PrNext;
    else if (wheel_scrolled_up || lbKeyOn[KC_LEFT]) a = PrPrev;
    left_button_clicked = left_button_released = right_button_clicked = right_button_released = 0;
    wheel_scrolled_up = wheel_scrolled_down = false;
    lbKeyOn[KC_ESCAPE] = lbKeyOn[KC_LEFT] = lbKeyOn[KC_RIGHT] = 0;
    if (a && pp.hit[a].x1 > pp.hit[a].x0) {
        do_sound_menu_click();
        pp_act(a);
    }
    return true;
}

static void pp_text(struct UiCanvas *c, float x, float y, float w, float h, int align, float px,
                    int ink, const char *text)
{
    float u = pp.u;
    x += PrSidebar;
    if (!c) {
        if (pp.online && (ink == CgI_Dim || ink == CgI_Ember)) ink = CgI_Gold;
        cg_text(pp.x+x*u,pp.y+y*u,w*u,h*u,align,ink,px*u,text);
        return;
    }
    const UiColour color = ink == CgI_Hot ? UM_GOLD_HI : ink == CgI_Gold ? UM_GOLD :
        ink == CgI_Dim ? UM_SOFT : ink == CgI_Ember ? UIC(240,137,93,255) : UM_BRIGHT;
    const int font = px >= 22 ? UiF_Head : UiF_Body;
    ui_text_box(c,font,ui_text_fit(font,px*u,0,w*u,text),x*u,y*u,w*u,h*u,align,color,0,true,text);
}

static struct GmR pp_rect(int id, float x, float y, float w, float h)
{
    x += PrSidebar;
    struct GmR r = {pp.x+x*pp.u,pp.y+y*pp.u,pp.x+(x+w)*pp.u,pp.y+(y+h)*pp.u};
    pp.hit[id] = r;
    return r;
}

static void pp_button(struct UiCanvas *c, int id, float x, float y, float w, float h, const char *label, TbBool on)
{
    struct GmR r = pp_rect(id,x,y,w,h);
    const int state = pp.hot == id ? UmS_Hot : UmS_Normal;
    if (!c) {
        cg_button(&r,on ? UmS_Hot : state,false,1,label);
        return;
    }
    float u = pp.u;
    const struct UmStyle st = {u,um_host_flat()};
    x += PrSidebar;
    um_button(c,&st,x*u,y*u,(x+w)*u,(y+h)*u,on ? UmB_Primary : UmB_Normal,state,17*u,label);
}

static void pp_band(struct UiCanvas *c, float x, float y, float w, float h, TbBool hot)
{
    if (!c) return;
    float u = pp.u;
    x += PrSidebar;
    UiColour col = hot ? UIC(161,82,29,122) : UIC(245,184,118,14);
    ui_fill_rrect(c,x*u,y*u,(x+w)*u,(y+h)*u,3*u,col,col,false);
}

static void pp_time(char *dst, size_t n, uint64_t seconds)
{
    snprintf(dst,n,"%llu:%02u:%02u",(unsigned long long)(seconds/3600),
        (unsigned)(seconds/60%60),(unsigned)(seconds%60));
}

static void pp_pair(struct UiCanvas *c, int col, int row, const char *label, const char *value)
{
    float x = 31+col*378, y = 169+row*44;
    if (!(row%2)) pp_band(c,x,y,360,42,false);
    pp_text(c,x+12,y,226,42,0,17,CgI_Bright,world_text(label));
    pp_text(c,x+242,y,106,42,2,18,CgI_Hot,value);
}

static void pp_number(struct UiCanvas *c, int col, int row, const char *label, uint64_t value)
{
    char buf[32];
    snprintf(buf,sizeof(buf),"%llu",(unsigned long long)value);
    pp_pair(c,col,row,label,buf);
}

static void pp_time_pair(struct UiCanvas *c, int col, int row, const char *label, uint64_t seconds)
{
    char buf[32];
    pp_time(buf,sizeof(buf),seconds);
    pp_pair(c,col,row,label,buf);
}

static const char *pp_faction(TbBool undead)
{
    return undead ? world_text("Undead") : world_text("Keeper");
}

static void pp_stats(struct UiCanvas *c)
{
    const struct ProfileTotals *w = &pp.worlds, *m = &pp.matches;
    char buf[48];
    const unsigned complete = m->count-m->pending;
    if (pp.tab == PrOverview) {
        pp_text(c,43,119,333,42,0,22,CgI_Gold,world_text("Endless"));
        pp_text(c,421,119,333,42,0,22,CgI_Gold,world_text("Deathmatch"));
        pp_number(c,0,0,"Worlds",w->count);
        pp_time_pair(c,0,1,"Time played",w->seconds);
        pp_number(c,0,2,"Keepers defeated",w->hearts);
        pp_number(c,0,3,"Heroes killed",w->heroes);
        pp_number(c,0,4,"Creatures killed",w->kills);
        pp_number(c,0,5,"Gold gathered (total)",w->gold);
        pp_number(c,1,0,"Matches",complete);
        pp_time_pair(c,1,1,"Time played",m->seconds);
        pp_number(c,1,2,"Wins",m->wins);
        pp_number(c,1,3,"Losses",m->losses);
        pp_number(c,1,4,"Draws",m->draws);
        pp_number(c,1,5,"Unresolved",m->pending);
        pp_time(buf,sizeof(buf),w->seconds+m->seconds);
        pp_text(c,44,449,215,40,0,18,CgI_Bright,world_text("Time played"));
        pp_text(c,255,449,151,40,2,20,CgI_Hot,buf);
    } else if (pp.tab == PrEndless) {
        pp_number(c,0,0,"Worlds",w->count);
        pp_time_pair(c,0,1,"Time played",w->seconds);
        pp_number(c,0,2,"Keepers defeated",w->hearts);
        pp_number(c,0,3,"Hearts lost",w->lost);
        pp_number(c,0,4,"Heroes killed",w->heroes);
        pp_number(c,0,5,"Creatures killed",w->kills);
        pp_number(c,1,0,"Gold gathered (total)",w->gold);
        pp_number(c,1,1,"Outposts",w->outposts);
        pp_number(c,1,2,"Portals captured",w->portals);
        pp_number(c,1,3,"Longest distance dug",w->distance);
        pp_number(c,1,4,"Highest level",w->level);
        pp_number(c,1,5,"Highest day",w->day);
    } else {
        pp_number(c,0,0,"Matches",complete);
        pp_number(c,0,1,"Wins",m->wins);
        pp_number(c,0,2,"Losses",m->losses);
        pp_number(c,0,3,"Draws",m->draws);
        if (complete) snprintf(buf,sizeof(buf),"%.1f%%",100.0*m->wins/complete);
        else SDL_strlcpy(buf,"-",sizeof(buf));
        pp_pair(c,0,4,"Win rate",buf);
        pp_number(c,0,5,"Best win streak",m->best);
        pp_time_pair(c,1,0,"Time played",m->seconds);
        pp_time_pair(c,1,1,"Average duration",complete ? m->seconds/complete : 0);
        pp_number(c,1,2,"Creatures killed",m->kills);
        pp_number(c,1,3,"Creatures lost",m->lost);
        pp_number(c,1,4,"Disconnects",m->drops);
        pp_number(c,1,5,"Forfeits",m->departures);
        snprintf(buf,sizeof(buf),"%s  %u     %s  %u     %s  %u",pp_faction(false),complete-m->undead,
            pp_faction(true),m->undead,world_text("Unresolved"),m->pending);
        pp_text(c,40,451,512,35,0,17,CgI_Gold,buf);
    }
}

/* Keep progress legible in the paletted Classic menus, including the
 * frontend, which uses a different palette from an active game. */
static void pp_meter(struct UiCanvas *c, float x, float y, float w, float progress)
{
    const float u = pp.u;
    x = (x+PrSidebar)*u;
    y *= u;
    w *= u;
    const float h = fmaxf(2,4*u);
    if (!c) {
        LbDrawBox(pp.x+x,pp.y+y,w,h,cg_rgb(82,55,26));
        if (progress > 0) LbDrawBox(pp.x+x,pp.y+y,fmaxf(1,w*progress),h,cg_ink(CgI_Gold));
        return;
    }
    ui_fill_rrect(c,x,y,x+w,y+h,u,UM_DIM,UM_DIM,false);
    if (progress > 0) ui_fill_rrect(c,x,y,x+fmaxf(1,w*progress),y+h,u,UM_GOLD_HI,UM_GOLD,false);
}

static void pp_achievements(struct UiCanvas *c)
{
    const struct ProfileTotals *w = &pp.worlds, *m = &pp.matches;
    const struct { const char *label; uint64_t value, goal; } list[] = {
        {"Keepers defeated",w->hearts,100}, {"Heroes killed",w->heroes,1000},
        {"Portals captured",w->portals,10}, {"Highest day",w->day,30},
        {"Wins",m->wins,1}, {"Best win streak",m->best,10},
        {"Creatures killed",m->kills,500}, {"Matches",m->count-m->pending,100},
    };
    int unlocked[2] = {0};
    char buf[48];
    for (int i = 0; i < 8; ++i) {
        const int x = 31+(i/4)*378, y = 169+(i%4)*66;
        const TbBool done = list[i].value >= list[i].goal;
        unlocked[i/4] += done;
        pp_band(c,x,y,360,58,done);
        pp_text(c,x+12,y+4,215,42,0,17,done ? CgI_Hot : CgI_Bright,world_text(list[i].label));
        snprintf(buf,sizeof(buf),"%llu / %llu",(unsigned long long)min(list[i].value,list[i].goal),
            (unsigned long long)list[i].goal);
        pp_text(c,x+228,y+4,120,42,2,17,CgI_Gold,done ? world_text("Unlocked") : buf);
        pp_meter(c,x+12,y+46,336,fminf(1,(float)list[i].value/list[i].goal));
    }
    for (int mode = 0; mode < 2; ++mode) {
        int x = 43+mode*378;
        pp_text(c,x,119,244,42,0,22,CgI_Gold,world_text(mode ? "Deathmatch" : "Endless"));
        snprintf(buf,sizeof(buf),"%d / 4",unlocked[mode]);
        pp_text(c,x+250,119,86,42,2,18,CgI_Hot,buf);
    }
    snprintf(buf,sizeof(buf),"%s   %d / 8",world_text("Unlocked"),unlocked[0]+unlocked[1]);
    pp_text(c,44,449,400,40,0,18,CgI_Gold,buf);
}

static void pp_history(struct UiCanvas *c, const struct Career *db)
{
    if (pp.rows[0] < 0) {
        pp_text(c,56,228,688,70,1,20,CgI_Dim,world_text("No record: a clean sheet."));
        return;
    }
    for (int i = 0; i < PrRows && pp.rows[i] >= 0; ++i) {
        const struct CareerEntry *e = &db->rows[pp.rows[i]];
        char date[24], duration[36], details[96];
        pp_date(date,sizeof(date),e->updated);
        pp_time(duration,sizeof(duration),e->seconds);
        int y = 169+i*44;
        int ink = pp.hot == PrRow+i ? CgI_Hot : CgI_Bright;
        pp_rect(PrRow+i,31,y,738,41);
        pp_band(c,31,y,738,41,ink == CgI_Hot);
        pp_text(c,41,y,103,41,0,16,ink,date);
        pp_text(c,154,y,204,41,0,18,ink,*e->title ? e->title : world_text("World"));
        if (e->result == CareerWorld) {
            snprintf(details,sizeof(details),world_text("Day %ld"),(long)e->world.day);
            pp_text(c,371,y,136,41,0,17,CgI_Gold,details);
            pp_text(c,511,y,106,41,1,17,ink,pp_faction(e->world.faction));
        } else {
            snprintf(details,sizeof(details),"%s  %s",e->flags & CareerPvp ? world_text("PvP") : world_text("AI"),
                world_text(e->flags & CareerClassic ? "Classic" : "Endless"));
            pp_text(c,371,y,136,41,0,16,ink,details);
            pp_text(c,511,y,106,41,1,17,e->result == CareerLoss ? CgI_Ember : CgI_Gold,world_text(pp_results[e->result]));
        }
        pp_text(c,625,y,104,41,2,17,ink,duration);
        pp_text(c,737,y,22,41,1,19,CgI_Hot,">");
    }
}

static void pp_detail(struct UiCanvas *c, const struct CareerEntry *e)
{
    char buf[160], duration[32], date[20];
    pp_date(date,sizeof(date),e->updated);
    pp_time(duration,sizeof(duration),e->seconds);
    pp_text(c,36,68,374,44,0,22,CgI_Hot,*e->title ? e->title : world_text("World"));
    snprintf(buf,sizeof(buf),"%s    %s    %s",date,duration,world_text(pp_results[e->result]));
    pp_text(c,418,68,345,44,2,18,CgI_Gold,buf);
    if (e->result == CareerWorld) {
        pp_text(c,42,115,335,44,0,20,CgI_Gold,pp_faction(e->world.faction));
        pp_number(c,0,0,"Highest day",e->world.day);
        pp_number(c,0,1,"Highest level",e->world.level);
        pp_number(c,0,2,"Keepers defeated",e->world.hearts);
        pp_number(c,0,3,"Hearts lost",e->world.losses);
        pp_number(c,0,4,"Heroes killed",e->world.heroes);
        pp_number(c,1,0,"Creatures killed",e->world.creatures);
        pp_number(c,1,1,"Gold gathered (total)",e->world.gold);
        pp_number(c,1,2,"Outposts",e->world.outposts);
        pp_number(c,1,3,"Portals captured",e->world.portals);
        pp_number(c,1,4,"Longest distance dug",e->world.distance);
        return;
    }
    snprintf(buf,sizeof(buf),"%s    %s    %s    %s %u    %s %u%s%s",
        world_text(e->flags & CareerClassic ? "Classic" : "Endless"),e->flags & CareerPvp ? world_text("PvP") : world_text("AI"),
        world_text(e->flags & CareerTeams ? "Teams" : "Free for all"),world_text("Players"),e->count,
        world_text("Disconnects"),e->disconnects,e->flags & CareerForfeit ? "   " : "",
        e->flags & CareerForfeit ? world_text("Forfeit") : "");
    pp_text(c,36,109,730,30,0,17,CgI_Bright,buf);
    const char *const labels[] = {"Player","Team","Faction","Creatures killed","Creatures lost","Gold"};
    const int pos[] = {40,240,317,434,547,660,762};
    for (int j = 0; j < 6; ++j)
        pp_text(c,pos[j],143,pos[j+1]-pos[j]-9,30,j==0 ? 0 : 2,15,CgI_Gold,world_text(labels[j]));
    for (int i = pp.sheet*8; i < e->count && i < (pp.sheet+1)*8; ++i) {
        const struct CareerSeat *s = &e->seats[i];
        int y = 175+(i%8)*32;
        int ink = i == e->self ? CgI_Hot : CgI_Bright;
        if (i == e->self || !(i%2)) pp_band(c,31,y,738,31,i == e->self);
        if (s->bot) snprintf(buf,sizeof(buf),"%s %d",world_text("AI"),s->bot);
        else snprintf(buf,sizeof(buf),"%s%s",i == e->self ? "> " : "",s->name);
        pp_text(c,pos[0],y,193,31,0,16,ink,buf);
        const unsigned vals[] = {0,s->team,0,s->killed,s->lost,s->gold};
        for (int j = 1; j < 6; ++j) {
            snprintf(buf,sizeof(buf),"%u",vals[j]);
            const char *v = j == 2 ? pp_faction(s->faction) : j >= 3 && e->result == CareerPending ? "-" : buf;
            pp_text(c,pos[j],y,pos[j+1]-pos[j]-9,31,2,16,ink,v);
        }
    }
}

static void pp_paint(struct UiCanvas *c)
{
    const struct Career *db = pp.remote ? NULL : profile_read();
    memset(pp.hit,0,sizeof(pp.hit));
    if (!pp.remote) pp_rect(PrPortrait,-PrSidebar+32,34,148,148);
    pp_text(c,170,16,460,44,1,22,CgI_Gold,world_text("Player Profile"));
    if (!pp.remote && profile_save_failed()) {
        pp_text(c,40,195,720,66,1,18,CgI_Ember,world_text("Profile unavailable"));
    } else if (db && pp.detail >= 0 && pp.detail < (int)db->count) {
        pp_detail(c,&db->rows[pp.detail]);
    } else if (db || pp.remote) {
        const char *tabs[] = {"Overview","Endless","Deathmatch","Achievements"};
        for (int i = 0; i < 4; ++i)
            pp_button(c,PrOverview+i,30+187*i,67,179,42,world_text(tabs[i]),pp.tab == PrOverview+i);
        if (pp.remote && (pp.tab == PrEndless || pp.tab == PrDeathmatch)) {
            pp_text(c,30,119,740,38,1,20,CgI_Gold,world_text("Stats"));
        } else if (pp.tab == PrEndless || pp.tab == PrDeathmatch) {
            pp_button(c,PrStats,30,119,134,38,world_text("Stats"),!pp.history);
            pp_button(c,PrHistory,171,119,134,38,world_text("History"),pp.history);
            if (pp.tab == PrDeathmatch) {
                const char *opponents[] = {world_text("Opponents"),world_text("PvP"),world_text("AI")};
                const char *format[] = {"Format","Teams","Free for all"};
                const char *rules[] = {"Ruleset","Classic","Endless"};
                pp_button(c,PrOpponents,344,119,137,38,opponents[pp.opponents],pp.opponents!=0);
                pp_button(c,PrFormat,488,119,137,38,world_text(format[pp.format]),pp.format!=0);
                pp_button(c,PrRules,632,119,137,38,world_text(rules[pp.rules]),pp.rules!=0);
            }
        }
        if (pp.history) pp_history(c,db);
        else if (pp.tab == PrAchievements) pp_achievements(c);
        else pp_stats(c);
    }
    int page = pp.detail >= 0 ? pp.sheet : pp.page;
    if (pp.pages > 1) {
        char value[40];
        if (page) pp_button(c,PrPrev,32,446,100,43,"<",false);
        if (page+1 < pp.pages) pp_button(c,PrNext,268,446,100,43,">",false);
        snprintf(value,sizeof(value),"%d / %d",page+1,pp.pages);
        pp_text(c,137,446,126,43,1,17,CgI_Gold,value);
    }
    if (pp.front && !pp.remote && pp.tab == PrOverview && !front_social_lobby())
        pp_button(c,PrOnline,422,446,151,43,world_text("Online"),false);
    pp_button(c,PrBack,584,446,184,43,world_text(pp.detail < 0 ? "Close" : "Back"),false);
}

#include "online_screen.inc"

void profile_draw(void)
{
    if (!pp.open) return;
    if (pp.online) { ol_draw(); return; }
    const int w = max(1,ui_safe_right_edge()-ui_safe_left), h = max(1,ui_safe_bottom_edge()-ui_safe_top);
    const float fit = fminf(w/(PrWidth+18.f),h/(PrHeight+18.f));
    float scale = ui_scale_percent > 0 ? ui_scale_percent/100.f : 1;
    pp.u = fminf(fit,fmaxf(.74f,fit*.88f*scale));
    const float width = PrWidth*pp.u, height = PrHeight*pp.u;
    pp.x = floorf(ui_safe_left+(w-width)/2);
    pp.y = floorf(ui_safe_top+(h-height)/2);
    pp.hot = pe.open ? 0 : pp_hit(GetMouseX(),GetMouseY());
    if (window_style == WinStyle_Classic) {
        const TbBool previous = cg_front;
        const unsigned short flags = RendererGetDrawFlags();
        RendererSetDrawFlags(0);
        cg_front = pp.front;
        if (pp.front) cgf_box(pp.x,pp.y,pp.x+width,pp.y+height,pp.u);
        else world_window_frame(pp.x,pp.y,width,height,max(8,(int)(22*pp.u)));
        pp_paint(NULL);
        cg_front = previous;
        RendererSetDrawFlags(flags);
    } else {
        char key[96];
        snprintf(key,sizeof(key),"%u %d %d %d",pp.serial,pp.hot,(int)profile_save_failed(),(int)pe.open);
        if (um_host_begin(&pp_host,(int)ceilf(width),(int)ceilf(height),key)) {
            struct UmStyle st = {pp.u,um_host_flat()};
            um_window(&pp_host.canvas,&st,0,0,width,height);
            pp_paint(&pp_host.canvas);
            if (pe.open) {
                UiColour shade = UIC(7,3,1,155);
                ui_fill_rrect(&pp_host.canvas,PrSidebar*pp.u,0,width,height,0,shade,shade,false);
            }
            um_host_painted(&pp_host,LbTimerClock());
        }
        um_host_show(&pp_host,pp.x,pp.y);
    }
    pe_identity();
    if (pe.open) pe_draw();
}
