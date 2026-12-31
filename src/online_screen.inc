/** @file online_screen.inc
 * Same window, keyboard and scale rules as Player Profile. No network
 * activity for the welcome dialog, offline career, or ordinary lobby.
 */
enum LeaguePage {
    OlWelcome, OlLogin, OlRegister, OlHome, OlPlay, OlBoard, OlFriends, OlRewards,
    OlHistory, OlView, OlQueue, OlAccount
};
enum LeagueButton {
    ObSkip = 30, ObRegister, ObLogin, ObName, ObPassword, ObRemember, ObSubmit,
    ObHome = 40, ObPlay, ObBoard, ObFriends, ObRewards, ObAccount,
    ObSeason, ObOlder, ObNewer, ObWorldHistory = 38, ObMatchHistory,
    ObRanked = 50, ObCasual, ObRefresh, ObRejoin, ObCancel, ObFilter,
    ObFind, ObAdd, ObAccept, ObRemove,
    ObMetric = 60, ObFrame = 65, ObTitle, ObPublish, ObClear, ObRevoke, ObLogout,
    ObRow = 72
};
static struct {
    int page, parent, focus, metric, offset, season;
    TbBool remember, friends, worlds, joining, cancel, from_profile;
    uint64_t poll, started;
    char username[20], password[OnlinePasswordSize], search[20], world[33];
} ol;
static const char *const ol_metrics[] = {"rating","day","keepers","heroes","xp"};
static const char *const ol_labels[] = {"Deathmatch","Highest day","Keepers defeated","Heroes killed","Player EXP"};

static void ol_focus(int next)
{
    if (ol.focus == next) return;
    if (ol.focus) {
        LbStopTextInput();
        ui_edit_end();
    }
    ol.focus = next;
    if (next) {
        LbStartTextInput();
        lbInkey = KC_UNASSIGNED;
    }
    ++pp.serial;
}

static void ol_close(void)
{
    ol_focus(0);
    online_wipe(&ol,sizeof(ol));
    pp.online = false;
}

static void ol_page(int page)
{
    ol_focus(0);
    online_wipe(ol.password,sizeof(ol.password));
    ol.page = page;
    memset(pp.hit,0,sizeof(pp.hit));
    ++pp.serial;
    um_host_forget(&pe_card);
    um_host_forget(&pp_host);
}

static void ol_form(TbBool create)
{
    online.error[0] = 0;
    ol_page(create ? OlRegister : OlLogin);
#ifndef KFX_ANDROID
    ol_focus(*ol.username ? ObPassword : ObName);
#endif
}

static void ol_refresh(void)
{
    ol_focus(0);
    int season = ol.season < 0 ? online.season : ol.season;
    online.count = 0;
    online.more = false;
    ++pp.serial;
    switch (ol.page) {
    case OlHome:
        if (ol.season >= 0) online_call(OcProfile,"{\"season\":%d}",season);
        else online_call(OcProfile,"{}");
        break;
    case OlPlay:
        online_call(OcStatus,"{}");
        break;
    case OlBoard:
        online_call(OcBoard,"{\"metric\":\"%s\",\"friends\":%d,\"season\":%d,\"page\":%d}",
            ol_metrics[ol.metric],(int)ol.friends,season,ol.offset);
        break;
    case OlFriends:
        online_call(OcFriends,"{\"page\":%d}",ol.offset);
        break;
    case OlHistory:
        online_call(OcHistory,"{\"kind\":\"%s\",\"season\":%d,\"page\":%d}",
            ol.worlds ? "world" : "arena",season,ol.offset);
        break;
    case OlQueue:
        ol.poll = SDL_GetTicks()+2500;
        if (*ol.world) online_call(OcJoin,"{\"build\":\"%s\",\"host\":\"%s\"}",online_build(),ol.world);
        else online_call(OcStatus,"{}");
        break;
    case OlRewards: case OlAccount: online_call(OcProfile,"{}"); break;
    default: break;
    }
}

static void ol_begin(TbBool welcome)
{
    const TbBool from_profile = pp.open && !pp.online;
    profile_close();
    memset(&pp,0,sizeof(pp));
    memset(&ol,0,sizeof(ol));
    pp.front = pp.open = pp.online = true;
    ol.from_profile = from_profile;
    ol.season = -1;
    online.phase = OpIdle;
    online.servers = online.count = 0;
    online.more = online.ranked = false;
    online.error[0] = 0;
    if (welcome) ol_page(OlWelcome);
    else if (online_has_session()) {
        ol_page(OlHome);
        ol_refresh();
    } else ol_form(false);
}

void profile_online(void)
{
    if (!netstate_dedicated() && !dm_room.active &&
        (frontend_menu_state == FeSt_MAIN_MENU || frontend_menu_state == FeSt_MP_MENU)) ol_begin(false);
}

void profile_welcome(void)
{
    static TbBool seen;
    if (netstate_dedicated()) return;
    if (online.joined) {
        online.joined = false;
        if (online_has_session()) { ol_begin(false); return; }
    }
    if (seen) return;
    seen = true;
    if (getenv("KFX_WORLD_MENU") && !getenv("KFX_ONLINE_TEST")) return;
    if (profile_first_visit() && !online_has_session()) ol_begin(true);
}

static void ol_connected(void)
{
    const TbBool arena = !online.world_ticket;
    const uint64_t ticket = arena ? online.match.ticket[online.match.self] : online.world_ticket;
    if (!ticket || (arena && !dm_online_open(&online.match,false))) {
        SDL_strlcpy(online.error,"unavailable",sizeof(online.error));
        ol_page(OlPlay);
        return;
    }
    char saved[sizeof(net_player_name)];
    memcpy(saved,net_player_name,sizeof(saved));
    SDL_strlcpy(net_player_name,online.me.name,sizeof(net_player_name));
    profile_close();
    online.joined = true;
    if (!arena) world_loading_start(false);
    world_menu_dm_join(online.address,ticket);
    memcpy(net_player_name,saved,sizeof(saved));
    online_wipe(&online.match,sizeof(online.match));
    online.world_ticket = 0;
    if (!world_loading_on()) {
        online.joined = false;
        frontend_set_state(FeSt_MAIN_MENU);
        ol_begin(false);
    }
}

static void ol_done(int op)
{
    ++pp.serial;
    if (getenv("KFX_ONLINE_TEST") && online_loopback())
        SYNCLOG("Online test: operation %d, %s, phase %d, rows %d, level %d, rating %d, pictures %d, worlds %u, matches %u, placements %d",
            op,*online.error ? online.error : "ok",online.phase,online.count,online.me.level,online.me.rating,
            online.me.card.frames,online.me.card.worlds.count,online.me.card.matches.count,online.me.placements);
    if (*online.error) {
        if (op == OcLogin || op == OcRegister) {
#ifndef KFX_ANDROID
            ol_focus(!strcmp(online.error,"taken") || !strcmp(online.error,"username") ? ObName : ObPassword);
#endif
        } else if (!online_has_session()) {
            ol.remember = false;
            ol_page(OlLogin);
        } else if (ol.page == OlQueue) {
            ol.joining = ol.cancel = false;
            ol_page(OlPlay);
        }
        return;
    }
    switch (op) {
    case OcLogin: case OcRegister:
        ol.season = -1;
        ol_page(OlHome);
        break;
    case OcLogout:
        ol.remember = false;
        ol_form(false);
        break;
    case OcInspect:
        if (ol.page != OlView) ol.parent = ol.page;
        ol_page(OlView);
        break;
    case OcProfile: case OcPicture: case OcEquip: case OcRevoke:
        um_host_forget(&pe_card);
        break;
    case OcQueue: case OcStatus: case OcCancel: case OcJoin: case OcLeave:
        if (ol.cancel && (online.phase == OpQueued || online.phase == OpWaiting || op == OcJoin)) {
            ol.cancel = false;
            if (*ol.world) online_call(OcLeave,"{\"build\":\"%s\"}",online_build());
            else online_call(OcCancel,"{}");
            break;
        }
        ol.cancel = false;
        if (online.phase == OpIdle) {
            if (ol.page == OlQueue) ol_page(OlPlay);
            ol.joining = false;
            online_call(OcWorlds,"{\"build\":\"%s\",\"page\":%d}",online_build(),ol.offset);
        } else if (online.phase == OpLoading && !ol.joining) {
            /* A referee already claimed the pair. The player can come back
             * with Rejoin while the dedicated process finishes starting. */
            ol_page(OlPlay);
        } else if (online.phase == OpReady || online.phase == OpPlaying) {
            if (ol.joining) ol_connected();
            else ol_page(OlPlay);
        } else {
            if (ol.page != OlQueue) ol_page(OlQueue);
            ol.poll = SDL_GetTicks()+2000;
            if (online.phase == OpQueued && online.waited >= 0 && (uint64_t)online.waited*1000 <= SDL_GetTicks())
                ol.started = SDL_GetTicks()-online.waited*1000;
        }
        break;
    default: break;
    }
}

static void ol_back(void)
{
    if (ol.page == OlQueue) {
        ol.joining = false;
        if (online_busy()) { ol.cancel = true; return; }
        if (*ol.world) online_call(OcLeave,"{\"build\":\"%s\"}",online_build());
        else online_call(OcCancel,"{}");
        return;
    }
    if (online_busy()) return;
    online.error[0] = 0;
    if (ol.page == OlView || ol.page == OlHistory || ol.page == OlAccount) {
        int page = ol.page == OlView ? ol.parent : OlHome;
        if (ol.page != OlView) ol.offset = 0;
        ol_page(page);
        ol_refresh();
    } else {
        const TbBool from_profile = ol.from_profile;
        profile_close();
        if (from_profile) profile_show(true);
    }
}

static int ol_reward_next(int value)
{
    do {
        value = (value+1)%11;
    } while (value > online.me.unlocks && (value < 4 || value > online.me.best+3));
    return value;
}

static void ol_act(int id)
{
    /* An outage must not trap the user on a refresh loop. Back dismisses
     * an error without making another request, even with a saved login. */
    if (id == PrBack && *online.error && ol.page > OlHome && online.me.id[0]) {
        online.error[0] = 0;
        if (ol.page == OlFriends) ++pp.serial;
        else {
            ol.season = online.me.selected == online.season ? -1 : online.me.selected;
            ol.offset = 0;
            ol_page(OlHome);
        }
        return;
    }
    if (id == PrBack || id == ObCancel || id == ObSkip) { ol_back(); return; }
    if (online_busy()) return;
    online.error[0] = 0;
    ++pp.serial;
    if (id == ObName || id == ObPassword) { ol_focus(id); return; }
    ol_focus(0);
    if (id == ObLogin || id == ObRegister) ol_form(id == ObRegister);
    else if (id == ObRemember) ol.remember = !ol.remember;
    else if (id == ObSubmit) {
        if (!online_auth(ol.page == OlRegister,ol.username,ol.password,ol.remember)) {
#ifndef KFX_ANDROID
            ol_focus(!strcmp(online.error,"username") ? ObName : ObPassword);
#endif
        }
        online_wipe(ol.password,sizeof(ol.password));
    } else if (id >= ObHome && id <= ObRewards) {
        ol.offset = 0;
        ol.joining = false;
        ol.world[0] = 0;
        ol_page(OlHome+id-ObHome);
        ol_refresh();
    } else if (id == ObAccount) {
        ol_page(OlAccount);
        ol_refresh();
    } else if (id == ObSeason || id == ObOlder || id == ObNewer) {
        int s = ol.season < 0 ? online.season : ol.season;
        if (id == ObSeason) s = s ? 0 : online.season;
        else if (id == ObOlder) s -= s%10 == 1 ? 7 : 1;
        else s += s%10 == 4 ? 7 : 1;
        ol.season = !s ? 0 : s == online.season ? -1 : s;
        ol.offset = 0;
        ol_refresh();
    } else if (id == ObWorldHistory || id == ObMatchHistory) {
        ol.worlds = id == ObWorldHistory;
        ol.offset = 0;
        ol_page(OlHistory);
        ol_refresh();
    } else if (id == ObRanked || id == ObCasual || id == ObRejoin) {
        ol.joining = true;
        if (id != ObRejoin) online.ranked = id == ObRanked;
        ol.started = SDL_GetTicks();
        ol.world[0] = 0;
        ol_page(OlQueue);
        if (id == ObRejoin) ol_refresh();
        else online_call(OcQueue,"{\"kind\":\"%s\",\"build\":\"%s\"}",
            id == ObRanked ? "ranked" : "casual",online_build());
    } else if (id == ObRefresh) {
        if (ol.page == OlView) online_call(OcInspect,"{\"id\":\"%s\",\"season\":%d}",
            online.viewed.id,online.viewed.selected);
        else ol_refresh();
    }
    else if (id >= ObMetric && id < ObMetric+5) {
        ol.metric = id-ObMetric;
        ol.offset = 0;
        ol_refresh();
    } else if (id == ObFilter) {
        ol.friends = !ol.friends;
        ol.offset = 0;
        ol_refresh();
    } else if (id == ObFind) {
        if (strlen(ol.search) >= 3 && strspn(ol.search,"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 _.-") == strlen(ol.search))
            online_call(OcInspect,"{\"name\":\"%s\"}",ol.search);
        else SDL_strlcpy(online.error,"username",sizeof(online.error));
    } else if (id == ObAdd || id == ObAccept || id == ObRemove) {
        online_call(id == ObAdd ? OcAdd : id == ObAccept ? OcAccept : OcRemove,
            "{\"id\":\"%s\"}",online.viewed.id);
    } else if (id == ObRevoke) online_call(OcRevoke,"{}");
    else if (id == ObLogout) online_call(OcLogout,"{}");
    else if (id == ObFrame || id == ObTitle) {
        int next = ol_reward_next(id == ObFrame ? online.me.frame : online.me.title);
        online_call(OcEquip,"{\"%s\":%d}",id == ObFrame ? "frame" : "title",next);
    } else if (id == ObPublish || id == ObClear) {
        if (!online_picture(id == ObClear)) SDL_strlcpy(online.error,"invalid",sizeof(online.error));
    } else if (id == PrPrev || id == PrNext) {
        ol.offset = max(0,min(9999,ol.offset+(id == PrNext ? 1 : -1)));
        ol_refresh();
    } else if (id >= ObRow && id < ObRow+online.count) {
        const struct OnlineRow *row = &online.row[id-ObRow];
        if (ol.page == OlPlay) {
            SDL_strlcpy(ol.world,row->id,sizeof(ol.world));
            ol.joining = true;
            ol.started = SDL_GetTicks();
            ol_page(OlQueue);
            ol_refresh();
        } else {
            int s = ol.season < 0 ? online.season : ol.season;
            online_call(OcInspect,"{\"id\":\"%s\",\"season\":%d}",row->id,s);
        }
    }
}

/* The automated form drives the same controls and network as a player. Its
 * disposable password never appears in environment variables, arguments or logs. */
static void ol_click(int action)
{
    if (action == 90 && online_loopback() && getenv("KFX_ONLINE_TEST")) {
        static char temporary[33];
        if (!temporary[0]) {
            uint8_t random[32];
            netsec_random(random,sizeof(random));
            for (int i = 0; i < 32; ++i) temporary[i] = 'a'+random[i]%26;
            online_wipe(random,sizeof(random));
        }
        const char *user = getenv("KFX_ONLINE_TEST");
        if (ol.page == OlFriends) SDL_strlcpy(ol.search,user,sizeof(ol.search));
        else if (ol.page == OlLogin || ol.page == OlRegister) {
            SDL_strlcpy(ol.username,user,sizeof(ol.username));
            SDL_strlcpy(ol.password,temporary,sizeof(ol.password));
        }
        ++pp.serial;
        return;
    }
    if (action < 1 || action >= PrActions) return;
    const struct GmR r = pp.hit[action];
    int hit = pp_hit((r.x0+r.x1)*.5f,(r.y0+r.y1)*.5f);
    SYNCLOG("Online test: page %d, action %d hit %d, busy %d",ol.page,action,hit,online_busy());
    if (hit == action) ol_act(action);
}

static int ol_typing(void)
{
    if (!ol.focus) return 0;
    char *field = ol.focus == ObPassword ? ol.password : ol.page == OlFriends ? ol.search : ol.username;
    size_t size = ol.focus == ObPassword ? sizeof(ol.password) : sizeof(ol.username);
    if (ui_edit_input(field,size,ol.focus == ObPassword ? EditSecret : EditText)) {
        ++pp.serial;
        return 0;
    }
    if (lbKeyOn[KC_TAB] && ol.page != OlFriends) {
        clear_key_pressed(KC_TAB);
        ol_focus(ol.focus == ObPassword ? ObName : ObPassword);
        return 0;
    }
    int action = gm_text_typing(field,size);
    if (action || lbInkey != KC_UNASSIGNED) ++pp.serial;
    if (action < 0) ol_focus(0);
    else if (action == 1) {
        if (ol.page == OlFriends) return ObFind;
        if (ol.focus == ObName) ol_focus(ObPassword);
        else return ObSubmit;
    }
    return 0;
}

static void ol_input(void)
{
    const int op = online_poll();
    if (op) ol_done(op);
    if (!pp.open || !pp.online) return;
    if (!online_busy() && ol.page == OlQueue && SDL_GetTicks() >= ol.poll) ol_refresh();
    int id = 0;
    const TbBool editing = ol.focus != 0;
    if (editing) id = ol_typing();
    if (!editing && (lbKeyOn[KC_ESCAPE] || right_button_clicked)) id = PrBack;
    else if (left_button_clicked) {
        id = pp_hit(GetMouseX(),GetMouseY());
        if (!id) ol_focus(0);
    } else if (!editing && (lbKeyOn[KC_RETURN] || lbKeyOn[KC_NUMPADENTER]))
        id = ol.page == OlWelcome ? ObSkip : ol.page == OlLogin || ol.page == OlRegister ? ObSubmit : 0;
    else if (!editing && wheel_scrolled_down) id = PrNext;
    else if (!editing && wheel_scrolled_up) id = PrPrev;
    left_button_clicked = left_button_released = right_button_clicked = right_button_released = 0;
    wheel_scrolled_up = wheel_scrolled_down = false;
    lbKeyOn[KC_RETURN] = lbKeyOn[KC_NUMPADENTER] = lbKeyOn[KC_ESCAPE] = 0;
    if (id == PrBack || (id && pp.hit[id].x1 > pp.hit[id].x0)) {
        do_sound_menu_click();
        ol_act(id);
    }
}

static const char *ol_notice(void)
{
    const char *e = online.error;
    if (!*e) return online.save_failed ? world_text("Could not save login") : "";
    if (!strcmp(e,"username")) return world_text("Use 3-19 characters. Start with a letter or number.");
    if (!strcmp(e,"password")) return world_text("Use at least 8 characters.");
    if (!strcmp(e,"credentials")) return world_text("Incorrect username or password");
    if (!strcmp(e,"taken")) return world_text("Username already taken");
    if (!strcmp(e,"unauthorized")) return world_text("Please log in again");
    if (!strcmp(e,"slow")) return world_text("Too many attempts. Try again later.");
    if (!strcmp(e,"full")) return world_text("Game is full");
    if (!strcmp(e,"busy")) return world_text("Match in progress");
    if (!strcmp(e,"offline")) return world_text("No Deathmatch servers available");
    if (!strcmp(e,"missing")) return world_text("Player not found");
    if (!strcmp(e,"locked")) return world_text("Locked");
    return world_text("Online service unavailable");
}

static void ol_field(struct UiCanvas *c, int id, float x, float y, float w, const char *label, const char *value)
{
    const TbBool focus = ol.focus == id;
    struct GmR r = pp_rect(id,x,y,w,44);
    const float u = pp.u;
    const float left = (x+PrSidebar)*u;
    if (c) {
        const UiColour ink = UIC(8,4,2,202);
        ui_fill_rrect(c,left,y*u,left+w*u,(y+44)*u,6*u,ink,ink,false);
        ui_stroke_rrect(c,left,y*u,left+w*u,(y+44)*u,6*u,fmaxf(1,u),focus ? UM_GOLD_HI : UM_DIM);
        if (focus && ui_edit_all_selected())
            ui_fill_rrect(c,left+6*u,(y+5)*u,left+(w-6)*u,(y+39)*u,3*u,UM_DIM,UM_DIM,false);
    } else {
        LbDrawBox(r.x0,r.y0,r.x1-r.x0,r.y1-r.y0,cg_ink(focus ? CgI_Gold : CgI_Dim));
        LbDrawBox(r.x0+2,r.y0+2,r.x1-r.x0-4,r.y1-r.y0-4,cg_rgb(10,5,2));
    }
    const TbBool blink = focus && (SDL_GetTicks()/530)%2 == 0;
    char text[64];
    if (id == ObPassword) {
        size_t n = min(28,SDL_utf8strlen(value));
        memset(text,'*',n);
        text[n] = 0;
    } else SDL_strlcpy(text,value,sizeof(text));
    if (blink) SDL_strlcat(text,"|",sizeof(text));
    const TbBool hint = !*value && !focus;
    pp_text(c,x+14,y,w-28,44,0,18,hint ? CgI_Dim : CgI_Bright,hint ? world_text(label) : text);
}

static void ol_tick_box(struct UiCanvas *c, float x, float y)
{
    const float u = pp.u;
    const float l = (x+PrSidebar)*u, t = (y+6)*u;
    const TbBool hot = pp.hot == ObRemember;
    const int ink = hot || ol.remember ? CgI_Hot : CgI_Gold;
    pp_rect(ObRemember,x,y,366,36);
    if (c) {
        ui_fill_rrect(c,l,t,l+24*u,t+24*u,4*u,UIC(35,14,6,255),UIC(12,7,3,255),false);
        ui_stroke_rrect(c,l,t,l+24*u,t+24*u,4*u,fmaxf(1,1.5f*u),hot ? UM_GOLD_HI : UM_GOLD);
        if (ol.remember) {
            const float path[] = {l+4*u,t+12*u,l+7*u,t+9*u,l+10*u,t+13*u,
                l+18*u,t+5*u,l+21*u,t+8*u,l+10*u,t+19*u};
            int n = 6;
            ui_fill_path(c,path,&n,1,UM_GOLD_HI);
        }
    } else {
        LbDrawBox(pp.x+l,pp.y+t,24*u,24*u,cg_ink(ink));
        LbDrawBox(pp.x+l+2,pp.y+t+2,24*u-4,24*u-4,cg_rgb(18,5,3));
        if (ol.remember) pp_text(c,x,y,24,36,1,18,CgI_Hot,"X");
    }
    pp_text(c,x+35,y,318,36,0,17,ink,world_text("Remember login"));
}

enum { OlFormWidth = 684, OlFormHeight = 394 };

static void ol_form_paint(struct UiCanvas *c)
{
    const float x = -PrSidebar, w = OlFormWidth;
    const TbBool create = ol.page == OlRegister;
    const TbBool welcome = ol.page == OlWelcome;
    pp_text(c,x+28,24,w-56,48,1,29,CgI_Gold,world_text(welcome ? "Welcome to Endless Keeper" :
        create ? "Register" : "Log in"));
    if (c) {
        const float u = pp.u;
        ui_line_fade(c,62*u,85*u,(w-62)*u,1.2f*u,UM_DIM);
        const float mid = w*u*.5f;
        const float path[] = {mid,78*u,mid+7*u,85*u,mid,92*u,mid-7*u,85*u};
        int n = 4;
        ui_fill_path(c,path,&n,1,UM_GOLD);
    }
    if (welcome) {
        pp_text(c,x+34,98,w-68,46,1,21,CgI_Hot,world_text("Register to join the Online community and compete on the leaderboards."));
        pp_text(c,x+36,154,w-72,36,1,18,c ? CgI_Bright : CgI_Hot,world_text("Registration is optional. Your profile is only for leaderboards,"));
        pp_text(c,x+36,185,w-72,34,1,18,c ? CgI_Bright : CgI_Hot,world_text("leveling and tracking your stats."));
        pp_text(c,x+34,222,w-68,33,1,17,CgI_Gold,world_text("No personal information is requested."));
        pp_text(c,x+34,263,w-68,31,1,16,CgI_Dim,world_text("To register later, choose Online in Player Profile or Multiplayer."));
        pp_button(c,ObSkip,x+88,313,242,49,world_text("Skip"),false);
        pp_button(c,ObRegister,x+354,313,242,49,world_text("Register"),true);
        return;
    }
    pp_text(c,x+42,109,156,44,0,18,CgI_Gold,world_text("Username"));
    pp_text(c,x+42,165,156,44,0,18,CgI_Gold,world_text("Password"));
    ol_field(c,ObName,x+206,109,434,"Username",ol.username);
    ol_field(c,ObPassword,x+206,165,434,"Use at least 8 characters.",ol.password);
    ol_tick_box(c,x+206,219);
    const char *notice = online_busy() ? world_text("Loading...") : ol_notice();
    if (!*notice && create) notice = world_text("No personal information is requested.");
    pp_text(c,x+40,261,w-80,38,1,17,*online.error ? CgI_Ember : CgI_Dim,notice);
    pp_button(c,PrBack,x+42,313,163,48,world_text("Back"),false);
    pp_button(c,create ? ObLogin : ObRegister,x+217,313,195,48,world_text(create ? "Log in" : "Register"),false);
    pp_button(c,ObSubmit,x+424,313,216,48,world_text(create ? "Register" : "Log in"),true);
}

static const char *ol_rank(int tier)
{
    static const char *const ranks[] = {"Unranked","Imp","Goblin","Troll","Warlock",
        "Dark Knight","Dragon","Horned Reaper"};
    return world_text(ranks[tier < 0 || tier > 7 ? 0 : tier]);
}

static const char *ol_title(int choice)
{
    static const char *const titles[] = {"Keeper","Warlock","Dark Knight","Horned Reaper"};
    return choice >= 4 ? ol_rank(choice-3) : world_text(titles[choice >= 0 ? choice : 0]);
}

static void ol_portrait(const struct OnlinePlayer *p)
{
    if (!p->id[0]) return;
    static const UiColour rims[] = {UIC(166,118,63,255),UIC(219,131,74,255),UIC(193,215,228,255),
        UIC(255,202,71,255),UIC(150,115,99,255),UIC(153,209,102,255),UIC(91,194,178,255),
        UIC(114,159,255,255),UIC(196,138,251,255),UIC(245,108,58,255),UIC(255,221,101,255)};
    const struct PlayerCard *card = &p->card;
    int frame = card->version ? player_card_frame(card) : 0;
    float u = pp.u;
    char tag[64];
    snprintf(tag,sizeof(tag),"%s %u %d %d %d",p->id,player_card_stamp(),frame,p->frame,pp.hot == ObAccount);
    const int side = max(1,(int)ceilf(168*u));
    if (um_host_begin(&pe_card,side,side,tag)) {
        struct UiCanvas *c = &pe_card.canvas;
        if (card->version) badge_face(c,card,frame,12*u,12*u,144*u,false);
        else {
            struct Portrait *fallback = portrait_creature((int)(card->id%PortraitCreatures));
            pe_face(c,fallback,0,12*u,12*u,144*u,false,false);
            portrait_release(fallback);
        }
        const UiColour rim = rims[p->frame];
        ui_stroke_rrect(c,9*u,9*u,159*u,159*u,75*u,2*u,rim);
        if (p->frame) {
            ui_stroke_rrect(c,5*u,5*u,163*u,163*u,79*u,u,rim);
            const int gems = p->frame < 4 ? 2*p->frame : 2*(p->frame-3);
            for (int i = 0; i < gems; ++i) {
                const float angle = 6.2831853f*i/gems;
                const float x = (84+77*sinf(angle))*u, y = (84-77*cosf(angle))*u;
                const float path[] = {x-5*u,y,x,y-6*u,x+5*u,y,x,y+6*u};
                int n = 4;
                ui_fill_path(c,path,&n,1,rim);
            }
        }
        um_host_painted(&pe_card,LbTimerClock());
    }
    um_host_show(&pe_card,(int)(pp.x+20*u),(int)(pp.y+17*u));
}

static void ol_sidebar(struct UiCanvas *c, const struct OnlinePlayer *p)
{
    const float x = 16-PrSidebar, w = PrSidebar-32;
    if (c) {
        float u = pp.u;
        ui_fill_rrect(c,16*u,16*u,(PrSidebar-1)*u,(PrHeight-16)*u,3*u,UIC(90,39,2,65),UIC(30,15,1,54),false);
        ui_fill_rrect(c,(PrSidebar-1)*u,21*u,PrSidebar*u,(PrHeight-21)*u,0,UM_GOLD,UM_DIM,false);
    }
    if (!*p->id) return;
    char buf[96];
    pp_text(c,x,184,w,32,1,23,CgI_Hot,p->name);
    pp_text(c,x,218,w,23,1,16,CgI_Gold,ol_title(p->title));
    snprintf(buf,sizeof(buf),world_text("Level %d"),p->level);
    pp_text(c,x,254,w,31,1,19,CgI_Bright,buf);
    const uint64_t floor = (uint64_t)(p->level-1)*(p->level-1)*100;
    pp_meter(c,x+12,291,w-24,p->xp >= floor && p->next > floor ? fminf(1,(float)(p->xp-floor)/(p->next-floor)) : 0);
    snprintf(buf,sizeof(buf),"%llu / %llu XP",(unsigned long long)p->xp,(unsigned long long)p->next);
    pp_text(c,x,297,w,28,1,15,CgI_Hot,buf);
    pp_text(c,x,339,w,34,1,20,CgI_Gold,ol_rank(p->tier));
    if (p->tier) snprintf(buf,sizeof(buf),"%d Elo",p->rating);
    else snprintf(buf,sizeof(buf),"%s  %d / %d",world_text("Placements"),p->placements,p->required);
    pp_text(c,x,371,w,27,1,16,CgI_Bright,buf);
    snprintf(buf,sizeof(buf),"#%s",p->id);
    pp_text(c,x,407,w,28,1,16,CgI_Dim,buf);
    if (ol.page != OlView && ol.page != OlQueue && !*online.error)
        pp_button(c,ObAccount,x+10,447,w-20,41,world_text("Account"),ol.page == OlAccount);
    else if (ol.page == OlView) {
        pp_date(buf,sizeof(buf),p->created);
        pp_text(c,x,444,w,22,1,14,CgI_Gold,world_text("Profile created"));
        pp_text(c,x,465,w,23,1,16,CgI_Bright,buf);
    }
}

static void ol_navigation(struct UiCanvas *c)
{
    pp_text(c,32,16,302,43,0,25,CgI_Gold,world_text(ol.page == OlView ? "Player Profile" : "Online"));
    const int s = ol.season < 0 ? online.season : ol.season;
    if (ol.page == OlHome || ol.page == OlBoard || ol.page == OlHistory) {
        char buf[96];
        if (s) snprintf(buf,sizeof(buf),"%s  %d  Q%d",world_text("Season"),s/10,s%10);
        else SDL_strlcpy(buf,world_text("All time"),sizeof(buf));
        if (s > 20261) pp_button(c,ObOlder,471,19,42,34,"<",false);
        pp_button(c,ObSeason,519,19,202,34,buf,false);
        if (s && s < online.season) pp_button(c,ObNewer,727,19,42,34,">",false);
    } else if (ol.page == OlAccount || ol.page == OlView || ol.page == OlQueue) {
        pp_text(c,370,16,394,43,2,18,CgI_Hot,world_text(ol.page == OlAccount ? "Account" :
            ol.page == OlView ? "Online" : "Matchmaking"));
    }
    static const char *const tabs[] = {"Profile","Play","Leaderboards","Friends","Rewards"};
    for (int i = 0; i < 5; ++i) {
        const int page = ol.page == OlHistory ? OlHome : ol.page;
        pp_button(c,ObHome+i,31+149*i,66,142,42,world_text(tabs[i]),page == OlHome+i);
    }
}

static void ol_overview(struct UiCanvas *c, const struct OnlinePlayer *p)
{
    char buf[64];
    const struct ProfileTotals *w = &p->card.worlds, *m = &p->card.matches;
    pp_text(c,43,119,202,42,0,22,CgI_Gold,world_text("Endless"));
    pp_text(c,421,119,202,42,0,22,CgI_Gold,world_text("Deathmatch"));
    pp_time(buf,sizeof(buf),w->seconds);
    pp_text(c,248,119,130,42,2,16,CgI_Bright,buf);
    pp_time(buf,sizeof(buf),m->seconds);
    pp_text(c,626,119,130,42,2,16,CgI_Bright,buf);
    pp_number(c,0,0,"Worlds",w->count);
    pp_number(c,0,1,"Highest day",w->day);
    pp_number(c,0,2,"Keepers defeated",w->hearts);
    pp_number(c,0,3,"Heroes killed",w->heroes);
    pp_number(c,0,4,"Creatures killed",w->kills);
    pp_number(c,0,5,"Gold gathered (total)",w->gold);
    pp_number(c,1,0,"Matches",m->count);
    pp_number(c,1,1,"Wins",m->wins);
    pp_number(c,1,2,"Losses",m->losses);
    pp_number(c,1,3,"Draws",m->draws);
    pp_number(c,1,4,"Disconnects",m->drops);
    pp_number(c,1,5,"Forfeits",m->departures);
    if (ol.page == OlHome) {
        snprintf(buf,sizeof(buf),"%s   /   %s",world_text("Endless"),world_text("History"));
        pp_button(c,ObWorldHistory,31,446,253,43,buf,false);
        snprintf(buf,sizeof(buf),"%s   /   %s",world_text("Deathmatch"),world_text("History"));
        pp_button(c,ObMatchHistory,294,446,274,43,buf,false);
    } else if (p->relation == OrIncoming) {
        pp_button(c,ObAccept,31,446,264,43,world_text("Accept Friend Request"),true);
        pp_button(c,ObRemove,304,446,179,43,world_text("Decline"),false);
    } else if (p->relation == OrNone) {
        pp_button(c,ObAdd,31,446,255,43,world_text("Friend Request"),true);
    } else if (p->relation != OrSelf) {
        pp_button(c,ObRemove,31,446,255,43,world_text(p->relation == OrSent ? "Cancel" : "Remove Friend"),false);
        if (p->relation == OrSent) pp_text(c,299,446,239,43,0,16,CgI_Gold,world_text("Request Sent"));
    }
}

static void ol_account(struct UiCanvas *c)
{
    char buf[80];
    const struct OnlinePlayer *me = &online.me;
    pp_text(c,42,123,358,42,0,21,CgI_Gold,world_text("Account"));
    pp_text(c,415,123,340,42,0,21,CgI_Gold,world_text("Player Profile"));
    pp_pair(c,0,0,"Username",me->name);
    pp_date(buf,sizeof(buf),me->created);
    pp_pair(c,0,1,"Profile created",buf);
    pp_number(c,0,2,"Devices",me->devices);
    pp_text(c,420,168,338,41,0,17,CgI_Bright,world_text("Only your cropped portrait is shared."));
    pp_button(c,ObPublish,412,219,354,42,world_text("Use my local portrait"),true);
    if (me->shared) pp_button(c,ObClear,412,268,354,41,world_text("Reset portrait"),false);
    if (me->devices > 1) pp_button(c,ObRevoke,32,334,354,44,world_text("Log out other devices"),false);
    pp_button(c,ObLogout,412,334,354,44,world_text("Log out"),false);
}

static void ol_rewards(struct UiCanvas *c)
{
    static const char *const goals[] = {"Wins","Ranked","Wins","Keepers defeated","Heroes killed","Time played"};
    static const char *const amounts[] = {"1","5","25","1","100","1:00:00"};
    const struct OnlinePlayer *me = &online.me;
    char buf[96];
    for (int col = 0; col < 2; ++col) {
        const int x = 31+378*col;
        pp_text(c,x+12,116,206,38,0,21,CgI_Gold,world_text(col ? "Endless" : "Deathmatch"));
        pp_text(c,x+226,116,120,38,2,16,CgI_Dim,"+50 XP");
        for (int j = 0; j < 3; ++j) {
            const int i = 3*col+j, y = 160+46*j;
            TbBool unlocked = !!(me->milestones & (1u<<i));
            pp_band(c,x,y,360,41,unlocked);
            snprintf(buf,sizeof(buf),"%s   %s",world_text(goals[i]),amounts[i]);
            pp_text(c,x+12,y,224,41,0,17,CgI_Bright,buf);
            pp_text(c,x+235,y,113,41,2,15,unlocked ? CgI_Hot : CgI_Dim,world_text(unlocked ? "Unlocked" : "Locked"));
        }
    }
    pp_text(c,35,306,725,35,1,17,CgI_Gold,world_text("Unlock frames and titles at levels 2, 5 and 10 and at season end."));
    snprintf(buf,sizeof(buf),"%s   /   %s",world_text("Frame"),ol_title(me->frame));
    pp_button(c,ObFrame,31,353,360,43,buf,false);
    snprintf(buf,sizeof(buf),"%s   /   %s",world_text("Title"),ol_title(me->title));
    pp_button(c,ObTitle,409,353,360,43,buf,false);
    snprintf(buf,sizeof(buf),"%s   %s",world_text("Best season"),ol_rank(me->best));
    pp_text(c,43,446,515,43,0,17,CgI_Gold,buf);
}

static void ol_list(struct UiCanvas *c)
{
    char left[112], middle[128], right[88], text[192];
    if (ol.page == OlBoard) {
        for (int i = 0; i < 5; ++i)
            pp_button(c,ObMetric+i,31+149*i,120,142,37,world_text(ol_labels[i]),ol.metric == i);
    } else if (ol.page == OlFriends) {
        ol_field(c,ObName,31,117,336,"Username",ol.search);
        pp_button(c,ObFind,377,118,155,42,world_text("Search"),true);
        snprintf(text,sizeof(text),world_text("Requests (%d)"),online.me.pending);
        pp_text(c,543,118,215,42,2,17,CgI_Gold,text);
    } else if (ol.page == OlPlay) {
        if (online.phase == OpReady || online.phase == OpPlaying || online.phase == OpLoading) {
            pp_text(c,45,176,707,52,1,23,CgI_Gold,world_text("Match in progress"));
            pp_button(c,ObRejoin,197,247,406,48,world_text("Rejoin"),true);
            return;
        }
        if (!online_busy() && online.servers) {
            pp_button(c,ObRanked,31,119,236,42,world_text("Ranked"),true);
            pp_button(c,ObCasual,279,119,236,42,world_text("Casual"),false);
            pp_text(c,527,119,226,42,2,17,CgI_Gold,"1 vs 1");
        } else if (!online_busy()) {
            pp_band(c,31,119,738,42,false);
            pp_text(c,43,119,710,42,0,17,CgI_Dim,world_text("No Deathmatch servers available"));
        }
        pp_text(c,42,164,710,34,0,18,CgI_Gold,world_text("Endless"));
    } else {
        snprintf(text,sizeof(text),"%s   /   %s",world_text(ol.worlds ? "Endless" : "Deathmatch"),world_text("History"));
        pp_text(c,44,118,676,42,0,21,CgI_Gold,text);
    }
    if (!online.count && !online_busy() && !*online.error)
        pp_text(c,40,234,720,60,1,20,CgI_Dim,world_text(ol.page == OlPlay ? "No worlds available" : "No entries yet"));
    for (int i = 0; i < online.count; ++i) {
        const struct OnlineRow *r = &online.row[i];
        float y = ol.page == OlPlay ? 201+38*i : 169+44*i;
        float h = ol.page == OlPlay ? 35 : 41;
        TbBool can_open = true;
        if (ol.page == OlBoard) {
            snprintf(left,sizeof(left),"#%d    %s",r->position,r->name);
            if (ol.metric == 0) SDL_strlcpy(middle,ol_rank(r->tier),sizeof(middle));
            else snprintf(middle,sizeof(middle),world_text("Level %d"),r->level);
            snprintf(right,sizeof(right),"%llu%s",(unsigned long long)r->score,ol.metric == 0 ? " Elo" : ol.metric == 4 ? " XP" : "");
        } else if (ol.page == OlFriends) {
            SDL_strlcpy(left,r->name,sizeof(left));
            snprintf(middle,sizeof(middle),"#%s",r->id);
            SDL_strlcpy(right,world_text(r->relation == OrIncoming ? "Friend Request" :
                r->relation == OrSent ? "Request Sent" : "Friend"),sizeof(right));
        } else if (ol.page == OlPlay) {
            SDL_strlcpy(left,r->name,sizeof(left));
            snprintf(middle,sizeof(middle),"%s  %d",world_text("Free seats"),r->free);
            can_open = r->mine || r->free > 0;
            SDL_strlcpy(right,world_text(r->mine ? "Rejoin" : r->free ? "Connect" : "Full"),sizeof(right));
        } else {
            char date[24], duration[32];
            pp_date(date,sizeof(date),r->ended);
            pp_time(duration,sizeof(duration),r->seconds);
            snprintf(left,sizeof(left),"%s   %s",date,ol.worlds ? r->host : r->name);
            if (ol.worlds) {
                snprintf(middle,sizeof(middle),"%s  %llu   /   %s",world_text("Highest day"),(unsigned long long)r->day,duration);
                snprintf(right,sizeof(right),"+%llu XP",(unsigned long long)r->xp);
                can_open = false;
            } else {
                const char *result = !strcmp(r->result,"win") ? "Victory" : !strcmp(r->result,"loss") ? "Defeated" : "Draw";
                const char *why = !strcmp(r->reason,"disconnect") ? "Disconnected" :
                    !strcmp(r->reason,"forfeit") ? "Forfeit" : !strcmp(r->kind,"ranked") ? "Ranked" : "Casual";
                snprintf(middle,sizeof(middle),"%s   /   %s   /   %s",world_text(result),world_text(why),duration);
                if (!strcmp(r->kind,"ranked"))
                    snprintf(right,sizeof(right),"%+d Elo   +%llu XP",r->delta,(unsigned long long)r->xp);
                else snprintf(right,sizeof(right),"+%llu XP",(unsigned long long)r->xp);
            }
        }
        if (can_open) pp_rect(ObRow+i,31,y,738,h);
        const TbBool hot = can_open && pp.hot == ObRow+i;
        if (hot || i%2 == 0) pp_band(c,31,y,738,h,hot);
        const int ink = hot || !strcmp(r->id,online.me.id) ? CgI_Hot : CgI_Bright;
        pp_text(c,44,y,248,h,0,17,ink,left);
        pp_text(c,300,y,276,h,1,16,CgI_Dim,middle);
        pp_text(c,582,y,170,h,2,17,CgI_Gold,right);
    }
    if (ol.offset) pp_button(c,PrPrev,31,446,69,43,"<",false);
    if (online.more || ol.offset) {
        snprintf(text,sizeof(text),"%d",ol.offset+1);
        pp_text(c,104,446,78,43,1,18,CgI_Gold,text);
    }
    if (online.more) pp_button(c,PrNext,186,446,69,43,">",false);
    if (ol.page == OlBoard)
        pp_button(c,ObFilter,282,446,282,43,world_text(ol.friends ? "Friends" : "Global"),ol.friends);
    else pp_button(c,ObRefresh,340,446,224,43,world_text("Refresh"),false);
}

static void ol_paint(struct UiCanvas *c)
{
    memset(pp.hit,0,sizeof(pp.hit));
    if (ol.page <= OlRegister) { ol_form_paint(c); return; }
    const struct OnlinePlayer *p = ol.page == OlView ? &online.viewed : &online.me;
    ol_sidebar(c,p);
    if (ol.page == OlQueue) {
        const char *label = *ol.world ? "Endless" : online.ranked ? "Ranked" : "Casual";
        char text[48];
        pp_text(c,46,78,708,53,1,28,CgI_Gold,world_text(label));
        const char *state = online.phase != OpQueued ? "Loading..." :
            online.servers == 1 ? "Waiting for a server..." : "Finding an opponent...";
        pp_text(c,46,159,708,51,1,21,CgI_Hot,world_text(state));
        pp_time(text,sizeof(text),(SDL_GetTicks()-ol.started)/1000);
        pp_text(c,46,217,708,53,1,22,CgI_Bright,text);
        pp_button(c,ObCancel,256,359,288,45,world_text("Cancel"),false);
        return;
    }
    if (!*p->id || *online.error) {
        pp_text(c,43,88,714,52,1,26,CgI_Gold,world_text("Online"));
        pp_text(c,43,181,714,62,1,19,CgI_Ember,online_busy() ? world_text("Loading...") : ol_notice());
        if (!online_busy()) {
            pp_button(c,ObRefresh,68,316,255,44,world_text("Retry connection"),false);
            pp_button(c,ObLogout,336,316,188,44,world_text("Log out"),false);
            pp_button(c,PrBack,537,316,188,44,world_text("Back"),false);
        }
        return;
    }
    ol_navigation(c);
    if (ol.page == OlHome || ol.page == OlView) ol_overview(c,p);
    else if (ol.page == OlRewards) ol_rewards(c);
    else if (ol.page == OlAccount) ol_account(c);
    else ol_list(c);
    if (online_busy() || online.save_failed)
        pp_text(c,343,18,124,38,1,14,CgI_Ember,online_busy() ? world_text("Loading...") : ol_notice());
    pp_button(c,PrBack,584,446,184,43,
        world_text(ol.page == OlView || ol.page == OlHistory || ol.page == OlAccount ? "Back" : "Close"),false);
}

static void ol_draw(void)
{
    const TbBool form = ol.page <= OlRegister;
    const int w = max(1,ui_safe_right_edge()-ui_safe_left), h = max(1,ui_safe_bottom_edge()-ui_safe_top);
    const int pw = form ? OlFormWidth : PrWidth, ph = form ? OlFormHeight : PrHeight;
    const float fit = fminf(w/(pw+18.f),h/(ph+18.f));
    const float base = fminf(w/(PrWidth+18.f),h/(PrHeight+18.f));
    const float scale = ui_scale_percent > 0 ? ui_scale_percent/100.f : 1;
    pp.u = fminf(fit,fmaxf(.74f,base*.88f*scale));
    const float width = pw*pp.u, height = ph*pp.u;
    pp.x = floorf(ui_safe_left+(w-width)/2);
    pp.y = floorf(ui_safe_top+(h-height)/2);
    pp.hot = pp_hit(GetMouseX(),GetMouseY());
    if (window_style == WinStyle_Classic) {
        const TbBool previous = cg_front;
        const unsigned short flags = RendererGetDrawFlags();
        RendererSetDrawFlags(0);
        cg_front = true;
        cgf_box(pp.x,pp.y,pp.x+width,pp.y+height,pp.u);
        ol_paint(NULL);
        cg_front = previous;
        RendererSetDrawFlags(flags);
    } else {
        char key[128];
        /* Never put a password in a texture key, including during typing. */
        snprintf(key,sizeof(key),"%u %d %d %d %d %u %u %s",pp.serial,pp.hot,ol.page,ol.focus,
            online_busy(),(unsigned)SDL_utf8strlen(ol.password),
            (unsigned)(ol.focus ? SDL_GetTicks()/530 : ol.page == OlQueue ? (SDL_GetTicks()-ol.started)/1000 : 0),
            ol.page == OlFriends ? ol.search : ol.username);
        if (um_host_begin(&pp_host,(int)ceilf(width),(int)ceilf(height),key)) {
            struct UmStyle st = {pp.u,um_host_flat()};
            um_window(&pp_host.canvas,&st,0,0,width,height);
            ol_paint(&pp_host.canvas);
            um_host_painted(&pp_host,LbTimerClock());
        }
        um_host_show(&pp_host,pp.x,pp.y);
    }
    if (!form) ol_portrait(ol.page == OlView ? &online.viewed : &online.me);
    ui_edit_draw();
}
