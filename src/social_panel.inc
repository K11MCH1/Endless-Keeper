/** @file social_panel.inc
 * Frontend drawer. Uses account IDs for every action, including a toast that
 * survives sorting or scrolling. No lobby seat is an Online player identity.
 */
enum DrawerPage { SdSocial, SdChats, SdNew, SdChat, SdAdd, SdBlocks };
enum DrawerAction {
    SdTab = 1, SdOptions, SdToggle, SdFriendsTab, SdChatTab, SdPlus, SdFilter,
    SdBack, SdNewChat, SdStart, SdEdit, SdSend, SdScroll, SdLogin,
    SdMessage, SdProfile, SdMore, SdBlock, SdUnblock, SdUnfriend, SdInvite, SdList,
    SdRow = 40, SdYes = 60, SdNo = 80, SdHits = 100, SdToasts = 4,
    SdWidth = 352, SdEdge = 38, SdRowHeight = 57
};
struct DrawerHit { float x,y,w,h; char id[9]; };
struct DrawerToast {
    char id[9], name[20], nonce[17];
    uint64_t since;
    float x,y;
    int height;
};
static struct {
    TbBool open, focus, filtering, more, options, drag, waiting, sending, joining, inviting;
    int page, menu, hot, count, offset, visible, total, first, toast_count;
    unsigned serial;
    float pos, u, x, y, h, top, bar, thumb, grip, context_y;
    uint64_t last, poll, search, notice_until, last_live, avatar_due;
    char user[9], selected[9], target[9], query[21], text[SocialText], draft[SocialText];
    char queued[2048], notice[128];
    struct DrawerHit hit[SdHits];
    struct DrawerToast toasts[SdToasts];
    struct { char id[9], nonce[17]; } alerts[SocialLimit];
    int alerts_n;
} sd;
static struct UmHost sd_surface = {.name="social_drawer",.slot=UmSl_Trade,.gen=0x70100000};
static struct UmHost sd_cards[SdToasts] = {
    {.name="social_toast0",.slot=UmSl_Debug,.gen=0x71000000},
    {.name="social_toast1",.slot=UmSl_DebugTag,.gen=0x72000000},
    {.name="social_toast2",.slot=UmSl_Party,.gen=0x73000000},
    {.name="social_toast3",.slot=UmSl_ChampionInfo,.gen=0x74000000}
};
static float sd_unit(void)
{
    const float h = max(1,ui_safe_bottom_edge()-ui_safe_top);
    const float w = max(1,ui_safe_right_edge()-ui_safe_left);
    const float scale = ui_scale_percent > 0 ? ui_scale_percent*.01f : 1;
    return fminf(fminf(w/(SdWidth+SdEdge+2),h/490),fmaxf(.8f,h/835*fminf(1.35f,fmaxf(.78f,scale))));
}

int social_panel_reserve(void) { return (int)ceilf(SdEdge*sd_unit()); }
TbBool social_panel_active(void) { return sd.open || sd.pos > 0; }

static TbBool sd_screen(void)
{
    return !netstate_dedicated() && !profile_visible() && !world_menu_join_quiet() &&
        (profile_menu_visible() || front_social_lobby());
}

/* Keep notifications above the profile and My Stats too. Account forms,
 * the portrait editor and matchmaking own their input exclusively. */
static TbBool sd_overlay(void)
{
    return sd_screen() || (pp.open && pp.front && !pe.open && !world_menu_join_quiet() &&
        (!pp.online || (!ol_is_form() && ol.page != OlQueue)));
}

static void sd_focus(TbBool focus)
{
    if (sd.focus == focus) return;
    sd.focus = focus;
    if (focus) { LbStartTextInput(); lbInkey = KC_UNASSIGNED; }
    else { LbStopTextInput(); ui_edit_end(); }
    ++sd.serial;
}

static void sd_page(int page)
{
    sd_focus(false);
    sd.menu = sd.more = sd.options = sd.filtering = sd.drag = false;
    sd.page = page;
    sd.offset = sd.total = sd.hot = 0;
    sd.selected[0] = sd.query[0] = sd.text[0] = 0;
    sd.poll = sd.search = 0;
    memset(sd.hit,0,sizeof(sd.hit));
    ++sd.serial;
}

static void sd_close(void)
{
    sd.open = false;
    sd_focus(false);
    sd.menu = sd.options = sd.drag = false;
    ++sd.serial;
}

static void sd_notice(const char *key)
{
    SDL_strlcpy(sd.notice,world_text(key),sizeof(sd.notice));
    sd.notice_until = SDL_GetTicks()+2500;
    ++sd.serial;
}

static const struct SocialContact *sd_find(const char *id)
{
    if (!*id) return NULL;
    for (int group = 0; group < 3; ++group) {
        int n = group == 0 ? social.count : group == 1 ? social.blocks : social.found;
        const struct SocialContact *items = group == 0 ? social.contacts : group == 1 ? social.blocked : social.results;
        for (int i = 0; i < n; ++i)
            if (!strcmp(items[i].id,id)) return items+i;
    }
    return NULL;
}

static void sd_chat(const char *id)
{
    char selected[9];
    SDL_strlcpy(selected,id,sizeof(selected));
    sd_page(SdChat);
    SDL_strlcpy(sd.selected,selected,sizeof(sd.selected));
}

static void sd_notifications(uint64_t now)
{
    for (int t = sd.toast_count-1; t >= 0; --t) {
        struct DrawerToast *toast = sd.toasts+t;
        const struct SocialContact *p = sd_find(toast->id);
        if (now < toast->since+10000 && p && (toast->nonce[0] ?
            !strcmp(p->nonce,toast->nonce) : p->relation == OrIncoming)) continue;
        --sd.toast_count;
        memmove(toast,toast+1,(sd.toast_count-t)*sizeof(*toast));
    }
    /* Keep a receipt only for alerts actually shown. A burst larger than
     * the stack waits its turn, while the badge includes every request. */
    int kept = 0;
    for (int j = 0; j < sd.alerts_n; ++j) {
        const struct SocialContact *p = sd_find(sd.alerts[j].id);
        if (p && (*sd.alerts[j].nonce ? !strcmp(p->nonce,sd.alerts[j].nonce) : p->relation == OrIncoming))
            sd.alerts[kept++] = sd.alerts[j];
    }
    sd.alerts_n = kept;
    int n = 0;
    for (int i = 0; i < social.count; ++i) {
        const struct SocialContact *p = social.contacts+i;
        if (p->relation != OrIncoming && !*p->nonce) continue;
        int j = 0;
        while (j < sd.alerts_n && (strcmp(sd.alerts[j].id,p->id) || strcmp(sd.alerts[j].nonce,p->nonce))) ++j;
        if (j == sd.alerts_n && j < SocialLimit && sd.toast_count < SdToasts && social.live) {
            SDL_strlcpy(sd.alerts[j].id,p->id,sizeof(sd.alerts[j].id));
            SDL_strlcpy(sd.alerts[j].nonce,p->nonce,sizeof(sd.alerts[j].nonce));
            ++sd.alerts_n;
            struct DrawerToast *t = sd.toasts+sd.toast_count++;
            memset(t,0,sizeof(*t));
            SDL_strlcpy(t->id,p->id,sizeof(t->id));
            SDL_strlcpy(t->nonce,p->nonce,sizeof(t->nonce));
            SDL_strlcpy(t->name,p->name,sizeof(t->name));
            t->since = now;
            t->y = ui_safe_bottom_edge();
            play_non_3d_sample_no_overlap(snd_chat_message[0]);
        }
        ++n;
    }
    sd.count = n;

}

/* The most recent query and open thread accompany each snapshot. Only one
 * user action can await a reply. Never replay a send after a network error. */
static TbBool sd_request(const char *action, const char *id, const char *extra)
{
    if (*sd.queued || sd.waiting || !online_has_session()) return false;
    char query[128];
    if (!net_json_escape(query,sizeof(query),sd.open && sd.page == SdAdd ? sd.query : "")) return false;
    snprintf(sd.queued,sizeof(sd.queued),"{\"action\":\"%s\",\"id\":\"%.8s\",\"thread\":\"%.8s\",\"query\":\"%s\"%s}",
        action,id,sd.open && sd.page == SdChat ? sd.selected : "",query,extra);
    return true;
}

static void sd_answer(const char *id, const char *nonce, TbBool yes)
{
    char extra[64];
    snprintf(extra,sizeof(extra),",\"nonce\":\"%.16s\"",nonce);
    if (sd_request(*nonce ? (yes ? "join" : "decline") : (yes ? "accept" : "refuse"),id,extra))
        sd.joining = yes && *nonce;
}

static void sd_tick(uint64_t now)
{
    const TbBool reply = social_poll();
    const TbBool logged = online_has_session();
    if ((!logged && *sd.user) || (*sd.user && strcmp(sd.user,social.id))) {
        sd_focus(false);
        online_wipe(&sd,sizeof(sd));
        um_host_forget(&sd_surface);
    }
    if (!logged) return;
    if (reply) {
        if (!*sd.user) SDL_strlcpy(sd.user,social.id,sizeof(sd.user));
        if (social.live && !*social.error) sd.last_live = now;
        if (*social.error) {
            if (sd.waiting || sd.open) sd_notice(!strcmp(social.error,"offline") ? "Offline" :
                !strcmp(social.error,"missing") ? "Player not found" : "Online service unavailable");
            sd.poll = now+12000;
        } else if (sd.waiting) {
            if (sd.inviting) sd_notice("Invited");
            if (sd.sending && !strcmp(sd.selected,social.thread) && !strcmp(sd.draft,sd.text)) {
                sd.text[0] = 0;
                sd.offset = 0;
            }
            if (sd.joining && *social.join && sd_overlay()) {
                if (pp.open) profile_close();
                sd_close();
                sd.pos = 0;
                world_list_accept_lobby(social.join);
            }
            if (sd.page == SdChat && !sd_find(sd.selected)) sd_page(SdChats);
        }
        if (sd.waiting) sd.inviting = sd.sending = sd.joining = sd.waiting = false;
        ++sd.serial;
    }
    if (sd.last_live && now > sd.last_live+30000) social.live = false;
    if (social_busy()) return;
    if (*sd.queued) {
        if (social_call(sd.queued)) {
            sd.waiting = true;
            online_wipe(sd.queued,sizeof(sd.queued));
            sd.poll = now+2000;
        }
        return;
    }
    if (now >= sd.poll && now >= sd.search && !online_busy()) {
        if (sd_request("sync","","") && social_call(sd.queued)) {
            sd.queued[0] = 0;
            sd.poll = now+(sd.open ? 2000 : 5000);
        }
    }
}

static void sd_action(int action, const char *id, float y, TbBool context)
{
    const struct SocialContact *p = sd_find(id);
    sd.options = false;
    sd.menu = 0;
    ++sd.serial;
    if (action == SdTab) {
        if (sd.open) sd_close();
        else {
            if (game_is_busy_doing_gui_string_input()) kill_button_area_input();
            sd.open = true;
            sd_page(SdSocial);
        }
    } else if (action == SdLogin) {
        sd_close();
        ol_begin(false);
    } else if (action == SdToggle) {
        sd_request("toggle","",social.invites ? ",\"enabled\":0" : ",\"enabled\":1");
    } else if (action == SdFriendsTab) sd_page(SdSocial);
    else if (action == SdChatTab) sd_page(SdChats);
    else if (action == SdOptions) sd.options = true;
    else if (action == SdList) sd_page(SdBlocks);
    else if (action == SdPlus) { sd_page(SdAdd); sd_focus(true); }
    else if (action == SdFilter) {
        sd.filtering = !sd.filtering;
        sd.offset = 0;
        sd.query[0] = 0;
        sd_focus(sd.filtering);
    } else if (action == SdNewChat) sd_page(SdNew);
    else if (action == SdStart && *sd.selected) sd_chat(sd.selected);
    else if (action == SdBack) sd_page(sd.page == SdChat || sd.page == SdNew ? SdChats : SdSocial);
    else if (action == SdEdit) sd_focus(true);
    else if (action == SdSend && *sd.text && sd.page == SdChat) {
        char text[SocialText*6], extra[sizeof(text)+24];
        if (net_json_escape(text,sizeof(text),sd.text)) {
            snprintf(extra,sizeof(extra),",\"text\":\"%s\"",text);
            if (sd_request("send",sd.selected,extra)) {
                sd.sending = true;
                SDL_strlcpy(sd.draft,sd.text,sizeof(sd.draft));
            }
        }
    } else if (action >= SdRow && p) {
        if (action >= SdYes) {
            if (sd.page == SdAdd && p->relation == OrNone) sd_request("add",p->id,"");
            else if (p->relation == OrSent) sd_request("remove",p->id,"");
            else sd_answer(p->id,p->nonce,action < SdNo);
        } else if (sd.page == SdNew) {
            if (!strcmp(sd.selected,id)) sd.selected[0] = 0;
            else SDL_strlcpy(sd.selected,id,sizeof(sd.selected));
        } else if (sd.page == SdBlocks || (p->relation == OrFriends && (context || sd.page == SdSocial))) {
            SDL_strlcpy(sd.target,id,sizeof(sd.target));
            sd.menu = 1;
            sd.more = false;
            sd.context_y = y;
        } else if (p->relation == OrFriends) sd_chat(id);
        else if (sd.page == SdAdd && p->relation == OrNone) sd_request("add",id,"");
    } else if (action == SdMore) { sd.menu = 1; sd.more = !sd.more; }
    else if (p && action == SdMessage) sd_chat(id);
    else if (p && action == SdUnfriend) sd_request("remove",id,"");
    else if (p && action == SdBlock) sd_request("block",id,"");
    else if (p && action == SdUnblock) sd_request("unblock",id,"");
    else if (p && action == SdInvite && p->available && p->invites) {
        char code[11], extra[40];
        if (front_social_lobby() && dm_invite_code(code)) {
            snprintf(extra,sizeof(extra),",\"lobby\":\"%s\"",code);
            if (sd_request("invite",id,extra)) sd.inviting = true;
        }
    } else if (p && action == SdProfile && !online_busy()) {
        if (online_call(OcInspect,"{\"id\":\"%s\"}",id)) {
            sd_close();
            memset(&pp,0,sizeof(pp));
            memset(&ol,0,sizeof(ol));
            pp.front = pp.open = pp.online = true;
            ol.season = -1;
            ol_page(OlHome);
        }
    }
}

static int sd_hit(float x, float y)
{
    for (int i = SdHits-1; i > 0; --i) {
        const struct DrawerHit *r = &sd.hit[i];
        if (x < r->x || y < r->y || x >= r->x+r->w || y >= r->y+r->h) continue;
        if ((sd.menu || sd.options) && (i < SdMessage || i > SdList) && i != SdTab) continue;
        return i;
    }
    return 0;
}

static void sd_consume(void)
{
    left_button_clicked = left_button_released = right_button_clicked = right_button_released = 0;
    wheel_scrolled_up = wheel_scrolled_down = false;
    lbKeyOn[KC_RETURN] = lbKeyOn[KC_NUMPADENTER] = lbKeyOn[KC_ESCAPE] = 0;
}

static void sd_type(void)
{
    const TbBool chat = sd.page == SdChat;
    char *input = chat ? sd.text : sd.query;
    size_t size = chat ? sizeof(sd.text) : sizeof(sd.query);
    char previous[SocialText];
    SDL_strlcpy(previous,input,sizeof(previous));
    const int result = ui_edit_input(input,size,EditText) ? 0 : gm_text_typing(input,size);
    if (strcmp(previous,input)) {
        // Don't cut through a UTF-8 character at the byte limit.
        char clean[SocialText];
        SDL_utf8strlcpy(clean,input,size);
        SDL_strlcpy(input,clean,size);
        ++sd.serial;
        if (!chat) {
            sd.offset = 0;
            sd.search = SDL_GetTicks()+260;
            sd.poll = 0;
        }
    }
    if (result < 0) sd_focus(false);
    else if (result == 1) {
        if (chat) sd_action(SdSend,"",0,false);
        else { sd.search = sd.poll = 0; sd_focus(false); }
    }
}

TbBool social_panel_input(void)
{
    const uint64_t now = SDL_GetTicks();
    if (netstate_dedicated()) return false;
    const float dt = sd.last && now >= sd.last ? fminf(.08f,(now-sd.last)*.001f) : .016f;
    sd.last = now;
    if (!sd_screen() && (sd.open || sd.pos)) { sd_close(); sd.pos = 0; }
    if (!sd_overlay()) return false;
    if (!online_busy() || !sd.joining) sd_tick(now);
    if (!sd_overlay()) return true;
    sd_notifications(now);
    sd.pos = fmaxf(0,fminf(1,sd.pos+dt*(sd.open ? 4.7f : -5.4f)));
    const float u = sd_unit(), mx = GetMouseX(), my = GetMouseY();
    const float anim = sd.pos*sd.pos*(3-2*sd.pos);
    sd.u = u;
    sd.x = floorf(ui_safe_right_edge()-(SdEdge+SdWidth*anim)*u);
    sd.y = ui_safe_top;
    sd.h = (ui_safe_bottom_edge()-sd.y)/u;
    const float x = (mx-sd.x)/u-SdEdge, y = (my-sd.y)/u;
    for (int t = 0; t < sd.toast_count; ++t) {
        struct DrawerToast *toast = sd.toasts+t;
        const float goal = ui_safe_bottom_edge()-(sd.toast_count-t)*102*u;
        toast->y += (goal-toast->y)*fminf(1,dt*15);
        toast->x = ui_safe_right_edge()-((356+SdWidth*anim)*u);
        toast->x = fmaxf(ui_safe_left,toast->x);
        const float slide = fminf(1,fminf(now-toast->since,(toast->since+10000)-now)/220.f);
        toast->x += (ui_safe_right_edge()-toast->x)*(1-slide)*(1-slide);
        float dx = (mx-toast->x)/u, dy = (my-toast->y)/u;
        if (dx >= 0 && dx < 344 && dy >= 0 && dy < 94 && left_button_clicked) {
            if (dy >= 47 && dy <= 83 && dx >= 14 && dx <= 330 && (dx < 168 || dx >= 176)) {
                sd_answer(toast->id,toast->nonce,dx < 168);
                do_sound_menu_click();
            }
            sd_consume();
            return true;
        }
    }
    if (!sd_screen()) return false;
    sd.hot = sd_hit(x,y);
    if (!sd.open && !sd.pos && !(sd.hot == SdTab && left_button_clicked)) return false;
    if (sd.open && sd.focus) sd_type();
    if (sd.open && lbKeyOn[KC_ESCAPE]) {
        if (sd.menu || sd.options) { sd.menu = sd.options = false; ++sd.serial; }
        else if (sd.page >= SdNew) sd_action(SdBack,"",0,false);
        else sd_close();
    } else if (sd.open && !sd.menu && !sd.options && (wheel_scrolled_down || wheel_scrolled_up)) {
        const int delta = (wheel_scrolled_down ? 1 : -1)*(sd.page == SdChat ? -2 : 2);
        sd.offset = max(0,min(sd.offset+delta,sd.total-sd.visible));
    } else if (sd.open && sd.drag) {
        float f = (y-sd.top-sd.grip)/fmaxf(1,sd.bar-sd.thumb);
        if (sd.page == SdChat) f = 1-f;
        sd.offset = (int)roundf(fminf(1,fmaxf(0,f))*(sd.total-sd.visible));
        if (left_button_released || !lbDisplay.MLeftButton) sd.drag = false;
    } else if ((left_button_clicked || right_button_clicked) && (sd.open || sd.hot == SdTab)) {
        const int hit = sd.hot;
        if (hit != SdEdit && hit != SdScroll) sd_focus(false);
        if (hit == SdScroll) {
            sd.drag = true;
            sd.grip = sd.thumb/2;
        } else if (hit && (!right_button_clicked || hit >= SdRow)) {
            char id[9];
            SDL_strlcpy(id,sd.hit[hit].id,sizeof(id));
            sd_action(hit,id,y,right_button_clicked);
            do_sound_menu_click();
        } else if (sd.menu || sd.options) {
            sd.menu = sd.options = false;
            ++sd.serial;
        } else if (x < 0 || right_button_clicked) sd_close();
    }
    sd_consume();
    return true;
}

/* The handle travels with the drawer. All coordinates below share the same
 * safe-area scale and origin as the mouse and touch hit areas. */
static const UiColour sd_ink = UIC(20,12,8,255), sd_soft = UIC(197,174,146,255);
static const UiColour sd_line = UIC(110,75,42,220), sd_lit = UIC(248,190,82,255);
static void sd_box(struct UiCanvas *c,float x,float y,float w,float h,float r,UiColour fill,UiColour stroke)
{
    const float u = sd.u;
    x += SdEdge;
    if (fill) ui_fill_rrect(c,x*u,y*u,(x+w)*u,(y+h)*u,r*u,fill,fill,false);
    if (stroke) ui_stroke_rrect(c,x*u,y*u,(x+w)*u,(y+h)*u,r*u,fmaxf(1,u),stroke);
}

static void sd_label(struct UiCanvas *c,float x,float y,float w,float h,int align,float px,UiColour ink,const char *text)
{
    const float u = sd.u;
    const int font = px >= 21 ? UiF_Head : UiF_Body;
    const float size = ui_text_fit(font,px*u,0,w*u,text);
    ui_text_box(c,font,size,(x+SdEdge)*u,y*u,w*u,h*u,align,ink,0,true,text);
}

static void sd_area(int id,float x,float y,float w,float h,const char *player)
{
    if (!id) return;
    struct DrawerHit *r = sd.hit+id;
    r->x = x; r->y = y; r->w = w; r->h = h;
    SDL_strlcpy(r->id,player ? player : "",sizeof(r->id));
}

static void sd_button(struct UiCanvas *c,int id,float x,float y,float w,float h,const char *text,TbBool primary,const char *player)
{
    const TbBool hot = id && sd.hot == id;
    sd_area(id,x,y,w,h,player);
    sd_box(c,x,y,w,h,7,primary ? UIC(132,43,14,255) : hot ? UIC(76,47,24,255) : UIC(48,31,20,255),
        hot ? UM_GOLD_HI : primary ? UIC(224,115,53,255) : sd_line);
    sd_label(c,x+6,y,w-12,h,1,16,id ? hot ? UM_GOLD_HI : UM_BRIGHT : sd_soft,text);
}

static void sd_person(struct UiCanvas *c,float x,float y,float size,UiColour ink)
{
    sd_box(c,x-size*.22f,y-size*.44f,size*.44f,size*.44f,size*.22f,ink,0);
    sd_box(c,x-size*.42f,y+size*.08f,size*.84f,size*.40f,size*.18f,ink,0);
}

static void sd_group(struct UiCanvas *c,float x,float y,UiColour ink)
{
    sd_person(c,x+6,y+1,15,sd_soft);
    sd_person(c,x-4,y,20,ink);
}

static void sd_icon(struct UiCanvas *c,int id,float x,float y)
{
    const UiColour ink = sd.hot == id ? UM_GOLD_HI : UM_BRIGHT;
    sd_area(id,x,y,36,36,NULL);
    sd_box(c,x,y,36,36,8,sd.hot == id ? UIC(81,46,23,255) : UIC(49,32,20,255),sd_line);
    x += 18; y += 18;
    if (id == SdOptions) {
        for (int j = -1; j <= 1; ++j) sd_box(c,x+7*j-2,y-2,4,4,2,ink,0);
    } else if (id == SdPlus) {
        sd_person(c,x-4,y,18,ink);
        sd_box(c,x+3,y-4,10,2,1,ink,0);
        sd_box(c,x+7,y-8,2,10,1,ink,0);
    } else if (id == SdFilter) {
        sd_box(c,x-10,y-10,17,17,9,ink,0);
        sd_box(c,x-8,y-8,13,13,7,sd_ink,0);
        for (int i = 0; i < 6; ++i) sd_box(c,x+3+i,y+3+i,3,3,1.5f,ink,0);
    } else {
        for (int i = 0; i < 9; ++i) {
            sd_box(c,x-5+i,y-1-i,3,3,1.5f,ink,0);
            sd_box(c,x-5+i,y-1+i,3,3,1.5f,ink,0);
        }
    }
}

static void sd_face(struct UiCanvas *c,const struct SocialContact *p,float x,float y,float side)
{
    const float u = sd.u, l = (x+SdEdge)*u, top = y*u;
    if (!p) {
        const struct Portrait *mine = portrait_current();
        pe_face(c,mine,portrait_frame(mine),l,top,side*u,false,false);
    } else {
        const struct PlayerCard *card = social_face(p,false);
        if (card) badge_face(c,card,player_card_frame(card),l,top,side*u,false);
        else {
            struct Portrait *fallback = portrait_creature((int)(strtoul(p->id,NULL,16)%PortraitCreatures));
            pe_face(c,fallback,0,l,top,side*u,false,false);
            portrait_release(fallback);
        }
    }
    const TbBool live = social.live && (!p || p->available);
    const float dot = side*.34f;
    sd_box(c,x+side-dot,y+side-dot,dot,dot,dot*.5f,sd_ink,0);
    sd_box(c,x+side-dot+2,y+side-dot+2,dot-4,dot-4,dot*.5f,
        live ? UIC(93,212,119,255) : UIC(136,128,119,255),0);
}

static void sd_field(struct UiCanvas *c,float x,float y,float w,const char *value,const char *hint)
{
    char text[SocialText+2];
    SDL_strlcpy(text,value,sizeof(text));
    if (sd.focus && SDL_GetTicks()/520%2 == 0) SDL_strlcat(text,"|",sizeof(text));
    const char *shown = text;
    while (*shown && ui_text_width(UiF_Body,16*sd.u,0,shown) > (w-24)*sd.u) {
        ++shown;
        while (((uint8_t)*shown&0xc0)==0x80) ++shown;
    }
    sd_area(SdEdit,x,y,w,40,NULL);
    sd_box(c,x,y,w,40,8,UIC(13,8,5,255),sd.focus ? UM_GOLD_HI : sd_line);
    if (sd.focus && ui_edit_all_selected()) sd_box(c,x+6,y+4,w-12,32,4,sd_line,0);
    const TbBool empty = !sd.focus && !*value;
    sd_label(c,x+12,y,w-24,40,0,16,empty ? sd_soft : UM_BRIGHT,empty ? world_text(hint) : shown);
}

static void sd_scroll(struct UiCanvas *c,float top,float height,int total,int visible)
{
    sd.top = top;
    sd.bar = height;
    sd.total = total;
    sd.visible = visible;
    sd.offset = max(0,min(sd.offset,total-visible));
    if (total <= visible) return;
    sd.thumb = fmaxf(24,height*visible/total);
    float fraction = (float)sd.offset/(total-visible);
    if (sd.page == SdChat) fraction = 1-fraction;
    sd_box(c,340,top,5,height,2,sd_line,0);
    sd_box(c,340,top+fraction*(height-sd.thumb),5,sd.thumb,2,sd.hot==SdScroll ? UM_GOLD_HI : UM_GOLD,0);
    sd_area(SdScroll,334,top,17,height,NULL);
}

static void sd_thread(struct UiCanvas *c,float top)
{
    const float bottom = sd.h-70, height = bottom-top;
    sd_field(c,16,sd.h-55,235,sd.text,"Send Message");
    sd_button(c,*sd.text && !sd.sending ? SdSend : 0,258,sd.h-55,78,40,world_text("Send"),true,NULL);
    if (strcmp(sd.selected,social.thread)) return;
    // Measure complete wrapped bubbles before choosing the pixel scroll range.
    int starts[SocialLines][SocialText], rows[SocialLines] = {0};
    char part[SocialText];
    int total = 0;
    for (int i = 0; i < social.messages; ++i) {
        const char *s = social.lines[i].text;
        for (int at = 0; s[at] && rows[i] < SocialText-1;) {
            starts[i][rows[i]++] = at;
            const int n = ui_text_line_bytes(UiF_Body,16*sd.u,242*sd.u,s+at,part,sizeof(part));
            if (n <= 0) break;
            at += n;
            while (s[at]==' ') ++at;
        }
        starts[i][rows[i]] = (int)strlen(s);
        total += rows[i]*21+25;
    }
    const int step = 16;
    sd_scroll(c,top,height,(int)ceilf(total/(float)step),(int)(height/step));
    float y = bottom+sd.offset*step;
    ui_canvas_clip(c,0,(int)(top*sd.u),(int)((SdEdge+334)*sd.u),(int)(bottom*sd.u));
    for (int i = 0; i < social.messages && y > top; ++i) {
        const struct SocialLine *line = &social.lines[i];
        const float h = 21*rows[i]+16;
        y -= h+9;
        if (y >= bottom) continue;
        float width = 50;
        for (int j = 0; j < rows[i]; ++j) {
            int n = starts[i][j+1]-starts[i][j];
            memcpy(part,line->text+starts[i][j],n);
            part[n] = 0;
            width = fmaxf(width,24+ui_text_width(UiF_Body,16*sd.u,0,part)/sd.u);
        }
        width = fminf(width,272);
        float x = line->mine ? 325-width : 16;
        sd_box(c,x,y,width,h,11,line->mine ? UIC(105,45,17,255) : UIC(55,37,26,255),0);
        for (int j = 0; j < rows[i]; ++j) {
            int n = starts[i][j+1]-starts[i][j];
            memcpy(part,line->text+starts[i][j],n);
            part[n] = 0;
            sd_label(c,x+12,y+8+21*j,width-24,21,0,16,UM_BRIGHT,part);
        }
    }
    ui_canvas_unclip(c);
}

static int sd_list(const struct SocialContact **rows)
{
    int n = 0;
    if (sd.page == SdAdd && strcmp(sd.query,social.query)) return 0;
    const int count = sd.page == SdBlocks ? social.blocks : sd.page == SdAdd ? social.found : social.count;
    for (int i = 0; i < count; ++i) {
        const struct SocialContact *p = sd.page == SdBlocks ? social.blocked+i :
            sd.page == SdAdd ? social.results+i : social.contacts+i;
        if ((sd.page == SdNew || sd.page == SdChats) && p->relation != OrFriends) continue;
        if (sd.page == SdChats && !p->seq) continue;
        if (sd.page != SdAdd && *sd.query && !SDL_strcasestr(p->name,sd.query) &&
            !SDL_strcasestr(p->id,sd.query+(*sd.query=='#'))) continue;
        int at = n++;
        if (sd.page == SdChats)
            while (at && rows[at-1]->seq < p->seq) { rows[at] = rows[at-1]; --at; }
        rows[at] = p;
    }
    return n;
}

static void sd_people(struct UiCanvas *c,float y,float bottom)
{
    const struct SocialContact *rows[SocialLimit];
    const int count = sd_list(rows);
    const int visible = max(1,min(19,(int)((bottom-y)/SdRowHeight)));
    sd_scroll(c,y,bottom-y,count,visible);
    if (!count) {
        const char *key = sd.page == SdAdd && !*sd.query ? "Username or ID" :
            sd.page == SdAdd && strcmp(sd.query,social.query) ? "Loading..." :
            sd.page == SdChats ? "No messages" : sd.page == SdBlocks ? "Empty" : "No players found";
        sd_label(c,20,y+12,312,36,1,16,sd_soft,world_text(key));
    }
    for (int i = 0; i < visible && i+sd.offset < count; ++i,y += SdRowHeight) {
        const struct SocialContact *p = rows[i+sd.offset];
        const TbBool selected = !strcmp(sd.selected,p->id) || (sd.menu && !strcmp(sd.target,p->id));
        const TbBool hot = sd.hot == SdRow+i;
        const TbBool ask = (sd.page == SdSocial || sd.page == SdAdd) && (p->relation == OrIncoming || *p->nonce);
        const TbBool sent = p->relation == OrSent;
        const TbBool add = sd.page == SdAdd && p->relation == OrNone;
        sd_area(SdRow+i,12,y,320,53,p->id);
        if (selected || hot) sd_box(c,12,y,320,53,8,selected ? UIC(82,43,21,255) : UIC(61,38,22,255),
            selected ? sd_lit : 0);
        sd_face(c,p,20,y+6,41);
        float w = ask ? 133 : sent ? 164 : add || sd.page == SdNew ? 199 : 244;
        sd_label(c,72,y+4,w,24,0,17,selected ? UM_GOLD_HI : UM_BRIGHT,p->name);
        const char *note = world_text(p->available && social.live ? "Online" : "Offline");
        char preview[SocialText];
        if (sd.page == SdChats) {
            ui_text_line_bytes(UiF_Body,14*sd.u,w*sd.u,p->preview,preview,sizeof(preview));
            note = preview;
        } else if (sd.page == SdAdd || sd.page == SdBlocks) {
            snprintf(preview,sizeof(preview),"#%s",p->id);
            note = preview;
        } else if (ask) note = world_text(*p->nonce ? "Deathmatch" : "Friend Request");
        else if (sent) note = world_text("Friend Request sent");
        sd_label(c,72,y+27,w,21,0,14,ask || p->unread ? UM_GOLD_HI : sd_soft,note);
        if (ask) {
            sd_button(c,SdYes+i,210,y+9,56,35,world_text("Accept"),true,p->id);
            sd_button(c,SdNo+i,270,y+9,56,35,world_text("Refuse"),false,p->id);
        } else if (sent) sd_button(c,SdNo+i,244,y+9,82,35,world_text("Cancel"),false,p->id);
        else if (add) sd_button(c,SdYes+i,286,y+8,38,36,"+",false,p->id);
        else if (sd.page == SdNew) {
            sd_box(c,294,y+15,23,23,5,selected ? sd_lit : sd_ink,sd_line);
            if (selected) sd_box(c,300,y+21,11,11,2,sd_ink,0);
        } else if (p->unread) sd_box(c,314,y+22,9,9,5,sd_lit,0);
    }
}

static void sd_popup(struct UiCanvas *c)
{
    if (sd.options) {
        sd_box(c,139,59,201,52,9,sd_ink,sd_line);
        sd_button(c,SdList,146,66,187,38,world_text("Block List"),false,NULL);
        return;
    }
    const struct SocialContact *p = sd_find(sd.target);
    if (!sd.menu || !p) return;
    const TbBool blocked = sd.page == SdBlocks, lobby = front_social_lobby();
    const int rows = blocked ? 1 : 3+lobby+2*sd.more;
    const float h = rows*39+14;
    float y = fminf(sd.h-h-12,fmaxf(12,sd.context_y));
    sd_box(c,114,y,224,h,10,sd_ink,sd_line);
    y += 7;
    if (blocked) {
        sd_button(c,SdUnblock,121,y,210,37,world_text("Unblock"),false,p->id);
        return;
    }
    sd_button(c,SdMessage,121,y,210,37,world_text("Send Message"),false,p->id);
    y += 39;
    sd_button(c,SdProfile,121,y,210,37,world_text("View Profile"),false,p->id);
    y += 39;
    if (lobby) {
        char code[11];
        const TbBool ok = social.live && p->available && p->invites && dm_invite_code(code);
        if (ok) sd_button(c,SdInvite,121,y,210,37,world_text("Invite to Lobby"),false,p->id);
        else sd_label(c,130,y,192,37,1,16,UIC(135,127,120,255),world_text("Invite to Lobby"));
        y += 39;
    }
    sd_button(c,SdMore,121,y,210,37,world_text("More"),sd.more,p->id);
    sd_label(c,302,y,18,37,1,15,UM_GOLD,sd.more ? "-" : "+");
    if (sd.more) {
        sd_button(c,SdBlock,121,y+39,210,37,world_text("Block"),false,p->id);
        sd_button(c,SdUnfriend,121,y+78,210,37,world_text("Unfriend"),false,p->id);
    }
}

static void sd_paint(struct UiCanvas *c)
{
    memset(sd.hit,0,sizeof(sd.hit));
    const TbBool classic = window_style == WinStyle_Classic;
    const float tab = floorf(sd.h*.5f-39);
    sd_area(SdTab,-SdEdge,tab,SdEdge,78,NULL);
    const TbBool hot = sd.hot == SdTab;
    sd_box(c,-SdEdge,tab,SdEdge+10,78,10,hot ? UIC(99,42,14,255) : UIC(38,19,8,255),hot ? UM_GOLD_HI : sd_line);
    sd_group(c,-SdEdge*.5f,tab+35,UM_GOLD_HI);
    sd_label(c,-SdEdge,tab+48,SdEdge,20,1,16,UM_GOLD,sd.open ? ">" : "<");
    if (sd.count) {
        char badge[8];
        snprintf(badge,sizeof(badge),"%u",(unsigned)min(sd.count,SocialLimit));
        sd_box(c,-31,tab-9,27,24,12,UIC(168,39,13,255),UM_GOLD);
        sd_label(c,-29,tab-9,23,24,1,15,UM_BRIGHT,badge);
    }
    if (!sd.open && sd.pos == 0) return;
    const UiColour top = classic ? UIC(44,28,9,255) : UIC(60,33,19,255);
    ui_fill_rrect(c,SdEdge*sd.u,0,c->w,sd.h*sd.u,0,top,sd_ink,false);
    sd_box(c,0,0,SdWidth,sd.h,0,classic ? UIC(20,13,2,255) : UIC(20,10,6,140),sd_line);
    sd_face(c,NULL,16,15,50);
    const char *name = *social.name ? social.name : *online.me.name ? online.me.name : net_player_name;
    sd_label(c,77,15,112,26,0,18,UM_BRIGHT,*name ? name : world_text("Keeper"));
    sd_label(c,77,41,110,21,0,14,sd_soft,world_text(social.live ? "Online" : "Offline"));
    if (!online_has_session() || !*social.id) {
        sd_label(c,22,105,308,42,1,22,UM_GOLD,world_text("Social"));
        if (!online_has_session()) sd_button(c,SdLogin,30,166,292,45,world_text("Log in"),true,NULL);
        else sd_label(c,20,169,312,40,1,16,sd_soft,world_text(*social.error ? "Online service unavailable" : "Loading..."));
        return;
    }
    sd_area(SdToggle,189,12,108,56,NULL);
    sd_label(c,191,12,104,24,1,14,sd.hot == SdToggle ? UM_GOLD_HI : UM_BRIGHT,world_text("Accept Invites"));
    sd_box(c,222,39,42,21,11,social.invites ? UIC(159,66,18,255) : sd_ink,sd.hot == SdToggle ? UM_GOLD_HI : sd_line);
    sd_box(c,social.invites ? 245 : 225,42,15,15,8,social.invites ? UM_GOLD_HI : sd_soft,0);
    sd_icon(c,SdOptions,300,22);
    float y;
    if (sd.page == SdSocial || sd.page == SdChats) {
        for (int i = 0; i < 2; ++i) {
            const int id = i ? SdChatTab : SdFriendsTab;
            const float x = 16+i*160;
            const UiColour ink = sd.page==i || sd.hot==id ? UM_GOLD_HI : sd_soft;
            sd_area(id,x,80,160,44,NULL);
            if (!i) sd_group(c,x+42,101,ink);
            else {
                sd_box(c,x+32,93,21,15,5,ink,0);
                sd_box(c,x+35,102,6,10,1,ink,0);
                for (int j = 0; j < social.count; ++j)
                    if (social.contacts[j].unread) { sd_box(c,x+135,97,8,8,4,sd_lit,0); break; }
            }
            sd_label(c,x+57,79,83,44,1,18,ink,world_text(i ? "Chat" : "Social"));
        }
        sd_box(c,16,123,320,1,0,sd_line,0);
        sd_box(c,16+sd.page*160,121,160,3,1,sd_lit,0);
        if (sd.page == SdSocial) {
            sd_label(c,19,135,208,43,0,23,UM_GOLD,world_text("Friends"));
            sd_icon(c,SdPlus,256,138);
            sd_icon(c,SdFilter,300,138);
            y = 186;
            if (sd.filtering) { sd_field(c,16,y,320,sd.query,"Search friends"); y += 49; }
        } else {
            sd_button(c,SdNewChat,16,140,320,41,world_text("New Chat"),false,NULL);
            y = 193;
        }
    } else {
        const struct SocialContact *p = sd_find(sd.selected);
        const char *title = sd.page == SdChat && p ? p->name : world_text(sd.page == SdBlocks ? "Block List" :
            sd.page == SdNew ? "New chat" : sd.page == SdAdd ? "Add Friend" : "Chat");
        sd_box(c,16,79,320,1,0,sd_line,0);
        sd_icon(c,SdBack,16,94);
        sd_label(c,66,91,268,42,0,22,UM_GOLD,title);
        y = 145;
        if (sd.page == SdNew || sd.page == SdAdd) {
            sd_field(c,16,y,320,sd.query,sd.page == SdNew ? "Search friends" : "Username or ID");
            y += 51;
        }
    }
    if (sd.page == SdChat) sd_thread(c,y);
    else {
        TbBool start = sd.page == SdNew && *sd.selected;
        sd_people(c,y,sd.h-(start ? 64 : 14));
        if (start) sd_button(c,SdStart,16,sd.h-56,320,41,world_text("Chat"),true,NULL);
    }
    if (sd.notice_until > SDL_GetTicks()) {
        sd_box(c,21,sd.h-107,310,42,8,sd_ink,sd_line);
        sd_label(c,31,sd.h-107,290,42,1,16,UM_GOLD_HI,sd.notice);
    }
    sd_popup(c);
}

static void sd_draw_toasts(void)
{
    const float u = sd.u;
    for (int i = 0; i < sd.toast_count; ++i) {
        const struct DrawerToast *t = sd.toasts+i;
        struct UmHost *h = sd_cards+i;
        char key[96];
        snprintf(key,sizeof(key),"%s %s %llu",t->id,t->nonce,(unsigned long long)t->since);
        if (um_host_begin(h,(int)ceilf(344*u),(int)ceilf(94*u),key)) {
            struct UiCanvas *c = &h->canvas;
            sd_box(c,-SdEdge,0,344,94,13,UIC(36,19,10,255),sd_lit);
            char message[256];
            snprintf(message,sizeof(message),world_text(*t->nonce ? "%s invites you to a deathmatch!" :
                "%s wants to be friends!"),t->name);
            sd_label(c,12-SdEdge,4,320,40,1,17,UM_BRIGHT,message);
            for (int j = 0; j < 2; ++j) {
                const float x = 14+j*162-SdEdge;
                sd_box(c,x,47,154,36,7,j ? UIC(55,37,24,255) : UIC(131,44,12,255),j ? sd_line : sd_lit);
                sd_label(c,x+5,47,144,36,1,16,UM_BRIGHT,world_text(j ? "Refuse" : "Accept"));
            }
            um_host_painted(h,LbTimerClock());
        }
        um_host_show(h,(int)t->x,(int)t->y);
    }
}

void social_panel_draw(void)
{
    if (!sd_overlay() || sd.u <= 0) return;
    if (!sd_screen()) { sd_draw_toasts(); return; }
    const uint64_t now = SDL_GetTicks();
    unsigned frames = 0;
    if (social_panel_active()) {
        frames = player_card_stamp() + (unsigned)portrait_frame(portrait_current());
        const struct SocialContact *rows[SocialLimit];
        if (sd.page != SdChat) {
            const int n = sd_list(rows);
            for (int i = sd.offset; i < n && i < sd.offset+max(sd.visible,1); ++i) {
                const struct PlayerCard *pic = social_face(rows[i],sd.open && social.live &&
                    now >= sd.avatar_due && !*sd.queued && !sd.waiting);
                if (pic) frames = frames*16777619u ^ (unsigned)player_card_frame(pic);
            }
        }
    }
    char key[120];
    snprintf(key,sizeof(key),"%u %d %d %d %u %u %u %d %d %d %d",sd.serial,sd.hot,sd.offset,
        sd.count,sd.open ? social.revision : 0,frames,sd.focus ? (unsigned)(now/520) : 0,
        (int)(now < sd.notice_until),(int)social.live,(int)social_panel_active(),window_style);
    const int width = (int)ceilf((SdEdge+(social_panel_active() ? SdWidth : 0))*sd.u);
    if (um_host_begin(&sd_surface,width,(int)ceilf(sd.h*sd.u),key)) {
        sd_paint(&sd_surface.canvas);
        um_host_painted(&sd_surface,LbTimerClock());
    }
    um_host_show(&sd_surface,(int)sd.x,(int)sd.y);
    sd_draw_toasts();
}

/* Menu automation dispatches the same hit targets as a player. */
void social_panel_test(int action)
{
    if (!online_loopback() || !getenv("KFX_WORLD_MENU")) return;
    if (action == 0) action = SdTab;
    if (action == 120) { SDL_strlcpy(sd.query,"Keeper",sizeof(sd.query)); sd.poll = 0; ++sd.serial; return; }
    if (action == 121) { SDL_strlcpy(sd.text,"Hello, Keeper!",sizeof(sd.text)); ++sd.serial; return; }
    if (action <= 0 || action >= SdHits || !sd.hit[action].w) return;
    struct DrawerHit r = sd.hit[action];
    sd_action(action,r.id,r.y+r.h/2,action >= SdRow && sd.page == SdSocial);
    SYNCLOG("Social test: action %d page %d rows %d alerts %d",action,sd.page,sd.total,sd.count);
}
