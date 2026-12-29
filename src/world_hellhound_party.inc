/* Local-only overlays. The modal panel and the strip use the same seat list. */
#include "kfx/renderer/SpriteScale.h"
#include "world_side_panel.h"

static struct {
    struct UmHost strip, info;
    int x, y, dx, dy, pressed;
    TbBool placed, collapsed;
    uint32_t session;
    GameTurn sampled;
    double best;
    unsigned long shown;
    char creature[128];
} party;

static TbBool party_visible(void)
{
    const NetUserId u = get_local_user();
    return world_mode_active() && !netstate_dedicated() && u > SERVER_ID && u < MAX_NET_USERS &&
        (ui.preview_party || game.hh_members[u].state == HH_Playing) &&
        (get_local_view_type() == PVT_DungeonTop || get_local_view_type() == PVT_CreatureContrl) &&
        get_local_map_fade() == PVT_None && !hh_ui_open() && !world_game_menu_open() &&
        !world_trade_ui_open() && !world_inventory_open() && !world_social_screen_open() &&
        !world_keeper_panel_open() && !world_pentagram_screen_open() &&
        (get_local_view_type() == PVT_CreatureContrl || !a_menu_window_is_active());
}

static void party_caption(int x, int y, int cap, const char *text)
{
    const int w = min(MyScreenWidth/3, world_window_plain_width(text, cap)+4);
    if (x < 0 || x >= MyScreenWidth || y < 0 || y+cap >= MyScreenHeight) return;
    world_window_plain(clamp(x-w/2, 0, MyScreenWidth-w), y, w, cap, 1, world_window_ink(WwI_Gold), text);
}

void hh_hand_label(NetUserId user, int x, int y, int size, int anim, int frame)
{
    if (!party_visible()) return;
    /* The fingertip is inside the sprite. Use the drawn frame's bounds, including
     * its hotspot, so the cursor layer cannot cover the name when the pose changes. */
    struct SpriteScale box;
    int32_t idx;
    const unsigned char *data;
    int w, h;
    if (!resolve_keepersprite_cursor_geometry(x, y, anim, 0, frame, size, &box, &idx, &data, &w, &h)) return;
    struct SpriteScaleAxis ax, ay;
    sprite_scale_axis(box.frame_x, box.frame_src_w, box.frame_dst_w, box.window_w, box.content_x, w, &ax);
    sprite_scale_axis(box.frame_y, box.frame_src_h, box.frame_dst_h, box.window_h, box.content_y, h, &ay);
    if (!ax.dst_len || !ay.dst_len) return;
    const int center = ax.dst_start + ax.dst_len/2;
    const struct HellhoundMember *m = &game.hh_members[user];
    const int cap = max(world_window_plain_cap(), min(size/5, MyScreenHeight/42));
    const struct Dungeon *d = get_dungeon(my_player_number);
    const int count = hh_guest(user) ? game.hh_count[user] : d->num_things_in_hand;
    const ThingIndex *items = hh_guest(user) ? game.hh_items[user] : d->things_in_hand;
    char line[256];
    const char *name = get_player(m->home)->player_name;
    snprintf(line, sizeof(line), "%s · %s", name, hh_role_name(m->role));
    const int top = ay.dst_start - 3*cap/2;
    const TbBool above = top >= (count ? 2*cap : 0);
    const int base = above ? top : ay.dst_start+ay.dst_len+cap/2;
    party_caption(center, base, cap, line);
    for (int i=0; i<count && i<MAX_THINGS_IN_HAND; ++i) {
        const struct Thing *t = thing_get(items[i]);
        if (!thing_exists(t) || !thing_is_creature(t)) continue;
        snprintf(line, sizeof(line), "%s +%d", get_string(creature_stats_get(t->model)->namestr_idx), count-1);
        party_caption(center, base+(above?-1:1)*3*cap/2, cap, count == 1 ? get_string(creature_stats_get(t->model)->namestr_idx) : line);
        break;
    }
}

static const struct Thing *rider_creature(NetUserId user)
{
    const struct UserState *s = get_user_state(user);
    if (s->view_type != PVT_CreatureContrl || !s->controlled_thing_idx) return NULL;
    const struct Thing *t = thing_get(s->controlled_thing_idx);
    return thing_exists(t) && thing_is_creature(t) && t->creation_turn == s->controlled_thing_creatrn &&
        (t->alloc_flags & TAlF_IsControlled) ? t : NULL;
}

/* Use the same level-adjusted fighting power as raids. The initial sample
 * establishes a baseline. A carried rider still counts as the current choice. */
static void update_champion_info(const struct HellhoundMember *m)
{
    if (m->state != HH_Playing || m->role != HH_Champion) {
        party.session = 0;
        party.shown = 0;
        return;
    }
    const TbBool baseline = party.session != m->session;
    if (!baseline && (GameTurnDelta)(game.play_gameturn-party.sampled) < turns_per_second) return;
    const struct Dungeon *d = get_dungeon(my_player_number);
    if (dungeon_invalid(d)) return;
    const struct Thing *current = rider_creature(get_local_user()), *stronger = NULL;
    double best = 0;
    int guard = 0;
    for (ThingIndex i=d->creatr_list_start; i && ++guard<=CREATURES_COUNT;) {
        struct Thing *t = thing_get(i);
        if (!thing_exists(t) || !thing_is_creature(t)) return;
        const struct CreatureControl *cc = creature_control_get_from_thing(t);
        if (creature_control_invalid(cc)) return;
        i = cc->players_next_creature_idx;
        if (cc->creature_state_flags & TF2_Spectator || t->owner != my_player_number || t->health <= 0 ||
            creature_is_being_unconscious(t) || creature_is_dying(t) ||
            (t != current && (thing_is_picked_up(t) || !can_cast_power_on_thing(my_player_number, t, PwrK_POSSESS)))) continue;
        const double power = world_threat_power(t->model, cc->exp_level+1);
        if (power > best || (power == best && t == current)) {
            stronger = t;
            best = power;
        }
    }
    if (!baseline && stronger && current != stronger && best > party.best) {
        snprintf(party.creature, sizeof(party.creature), "%s · %s %d",
            get_string(creature_stats_get(stronger->model)->namestr_idx), world_text("Level"),
            creature_control_get_from_thing(stronger)->exp_level+1);
        party.shown = LbTimerClock();
    }
    party.sampled = game.play_gameturn;
    party.session = m->session;
    party.best = best;
}

static void champion_info(float u)
{
    const unsigned long now = LbTimerClock(), age = now-party.shown;
    if (!party.shown || age >= 6000) return;
    const int w = (int)ceilf(300*u), h = (int)ceilf(66*u);
    struct UmHost *host = &party.info;
    host->slot = UmSl_ChampionInfo;
    host->name = "hellhound champion";
    char key[160];
    snprintf(key, sizeof(key), "%d %s", w, party.creature);
    if (um_host_begin(host, w, h, key)) {
        struct UiCanvas *c = &host->canvas;
        ui_canvas_clear(c);
        ui_fill_rrect(c, 0, 0, w, h, 12*u, UIC(64,34,17,245), UIC(23,12,7,242), false);
        ui_stroke_rrect(c, u, u, w-u, h-u, 11*u, u, UM_GOLD);
        ui_stroke_rrect(c, 12*u, 13*u, 52*u, 53*u, 20*u, 2*u, UM_GOLD);
        label(c,u,UiF_Head,29,12,10,40,42,1,UM_GOLD_HI,"i");
        label(c,u,UiF_Head,18,64,7,224,26,0,UM_GOLD_HI,world_text("Stronger creature available"));
        label(c,u,UiF_Body,17,64,33,224,24,0,UM_BRIGHT,party.creature);
        um_host_painted(host, now);
    }
    const float t = 1.f - fminf(1.f, age/460.f);
    /* Possession hides the day dial. In dungeon view allow for its independent HUD scale. */
    const TbBool dial = get_local_view_type() == PVT_DungeonTop;
    const int margin = (int)ceilf(16*u);
    const int inset = dial ? (int)ceilf(fmaxf(92*u, 118*world_side_hud_unit())) : margin;
    const int x = max(ui_safe_left, ui_safe_right_edge()-inset-w);
    /* Classic possession puts buffs below messages, outside the top row. */
    const int y = dial || world_side_panel_on() ? max(ui_safe_top, world_side_buffs_top()) : ui_safe_top+margin;
    um_host_show(host, x, y-(int)((h+y)*t*t));
}

enum { StripW=202, HeaderH=32, RowH=41, DragStrip=-1, ToggleStrip=-2 };
struct Strip {
    struct Lobby lobby;
    float u;
    int w, h, hot;
};

static void strip_layout(struct Strip *v)
{
    read_lobby(&v->lobby);
    int n = 0;
    for (int i=0; i<v->lobby.n; ++i) {
        struct Member p = v->lobby.member[i];
        if (p.state == HH_Playing || p.state == HH_None)
            v->lobby.member[n++] = p;
    }
    v->lobby.n = n;
    const float natural = fminf(MyScreenWidth/1440.f, MyScreenHeight/852.f);
    const float u = v->u = fminf(2.f, fmaxf(.65f, natural*(ui_scale_percent > 0 ? ui_scale_percent/100.f : 1.f)));
    v->w = (int)ceilf(StripW*u);
    v->h = (int)ceilf((HeaderH+4+(party.collapsed ? 0 : n*RowH))*u);
    if (!party.placed) {
        party.x = ui_safe_right_edge()-v->w-(int)(92*u);
        party.y = ui_safe_top+(int)(152*u);
    }
    if (party.pressed == DragStrip) {
        party.x = GetMouseX()-party.dx;
        party.y = GetMouseY()-party.dy;
    }
    party.x = clamp(party.x,ui_safe_left,max(ui_safe_left,ui_safe_right_edge()-v->w));
    party.y = clamp(party.y,ui_safe_top,max(ui_safe_top,ui_safe_bottom_edge()-v->h));
    const int x = GetMouseX()-party.x, y = GetMouseY()-party.y;
    v->hot = 0;
    if ((get_local_view_type() != PVT_DungeonTop && !possession_cursor_active()) || x<0 || y<0 || x>=v->w || y>=v->h) return;
    if (y<HeaderH*u)
        v->hot = x>=(StripW-36)*u ? ToggleStrip : DragStrip;
    else if (!party.collapsed && y<(HeaderH+n*RowH)*u)
        v->hot = 1+(int)((y/u-HeaderH)/RowH);
}

static void visit_member(const struct Member *p)
{
    if (ui.preview || p->state != HH_Playing || p->syncing || !p->user) return;
    if (p->self || possession_cursor_active()) {
        /* Keep the camera attached to the creature. */
        hh_ui_team();
        return;
    }
    const struct HellhoundMember *m = &game.hh_members[p->user];
    const struct UserState *s = get_user_state(p->user);
    const struct Thing *t = rider_creature(p->user);
    if (m->carrier) jump_local_camera_to_position(m->hand_x, m->hand_y);
    else if (t) jump_local_camera_to_position(t->mappos.x.val, t->mappos.y.val);
    else jump_local_camera_to_position(s->dungeon_camera.x, s->dungeon_camera.y);
}

TbBool hh_party_inputs(void)
{
    if (!party_visible() || (get_local_view_type() != PVT_DungeonTop && !possession_cursor_active()) ||
        (get_local_user_state()->init_flags & UsrIF_NewMPMessage)) {
        party.pressed = 0;
        return false;
    }
    struct Strip v;
    strip_layout(&v);
    if (!party.pressed && (!left_button_clicked || !v.hot)) return false;
    if (left_button_clicked) {
        party.pressed = v.hot > 0 ? seat_key(&v.lobby.member[v.hot-1]) : v.hot;
        if (v.hot == DragStrip) {
            party.dx = GetMouseX()-party.x;
            party.dy = GetMouseY()-party.y;
            party.placed = true;
        }
    }
    if (left_button_released || (!lbDisplay.MLeftButton && !left_button_clicked)) {
        if (left_button_released && v.hot == ToggleStrip && party.pressed == ToggleStrip)
            party.collapsed = !party.collapsed;
        if (left_button_released && v.hot > 0 && party.pressed == seat_key(&v.lobby.member[v.hot-1]))
            visit_member(&v.lobby.member[v.hot-1]);
        party.pressed = 0;
    }
    left_button_clicked = left_button_released = 0;
    return true;
}

static void spinner(struct UiCanvas *c, float u, int x, int y, int phase)
{
    for (int i=0; i<8; ++i) {
        const float a = (i+phase)*.78539816f;
        const float px = x+8*cosf(a), py = y+8*sinf(a);
        ui_fill_rrect(c,(px-2)*u,(py-2)*u,(px+2)*u,(py+2)*u,2*u,
            UIC(255,210,117,45+30*i),UIC(240,170,68,45+30*i),false);
    }
}

void hh_party_draw(void)
{
    if (!party_visible()) return;
    struct Strip v;
    strip_layout(&v);
    const float u = v.u;
    const int cap = max(world_window_plain_cap(), (int)(13*u));
    const NetUserId carrier = game.hh_members[get_local_user()].carrier;
    if (carrier > SERVER_ID && carrier < MAX_NET_USERS && game.hh_members[carrier].state == HH_Playing) {
        char text[160];
        snprintf(text, sizeof(text), world_text("Held by %s"), get_player(game.hh_members[carrier].home)->player_name);
        party_caption(MyScreenWidth/2, ui_safe_top+(int)(32*u), cap*3/2, text);
    }
    champion_info(u);
    unsigned hash = um_hash("%d %d %d %d", v.w, v.h, v.hot, party.collapsed);
    const int phase = (LbTimerClock()/100)%8;
    for (int i=0; i<v.lobby.n; ++i) {
        const struct Member *p = &v.lobby.member[i];
        hash = um_hash("%u %s %d %d %d %d", hash, p->name, p->role, p->state, p->self, p->syncing ? phase+1 : 0);
        if (p->self || !p->user || get_local_view_type() != PVT_DungeonTop) continue;
        const struct Thing *t = rider_creature(p->user);
        if (!t || thing_is_picked_up(t)) continue;
        struct Coord3d pos = t->mappos;
        pos.z.val += t->clipbox_size_z;
        int32_t x,y;
        if (map_to_screen(&pos,&x,&y))
            party_caption(x,y-3*cap,cap,p->name);
    }
    struct UmHost *host = &party.strip;
    host->slot = UmSl_Party;
    host->name = "hellhound party";
    char key[32];
    snprintf(key,sizeof(key),"%u",hash);
    if (um_host_begin(host,v.w,v.h,key)) {
        const unsigned long start = LbTimerClock();
        struct UiCanvas *c = &host->canvas;
        ui_canvas_clear(c);
        ui_fill_rrect(c,0,0,v.w,v.h,10*u,UIC(57,29,17,235),UIC(17,10,7,218),false);
        ui_stroke_rrect(c,u,u,v.w-u,v.h-u,9*u,max(1.f,u),UIC(172,118,57,222));
        for (int i=0; i<3; ++i)
            ui_fill_rrect(c,11*u,(12+4*i)*u,24*u,(13+4*i)*u,0,UM_DIM,UM_DIM,false);
        label(c,u,UiF_Head,16,28,2,138,29,1,v.hot==DragStrip?UM_GOLD_HI:UM_GOLD,world_text("Hellhound Mode"));
        label(c,u,UiF_Head,22,166,1,32,30,1,v.hot==ToggleStrip?UM_BRIGHT:UM_GOLD,party.collapsed?"+":"−");
        for (int i=0; !party.collapsed && i<v.lobby.n; ++i) {
            const struct Member *p = &v.lobby.member[i];
            const TbBool offline = p->state == HH_None, hot = v.hot == i+1 && !offline;
            const int y = HeaderH+i*RowH;
            const UiColour tint = offline ? UIC(72,70,70,140) : hot ? UIC(170,82,30,220) :
                p->self ? UIC(129,50,25,215) : UIC(94,40,25,198);
            ui_fill_rrect(c,6*u,y*u,196*u,(y+38)*u,6*u,tint,UIC(18,10,8,204),false);
            ui_stroke_rrect(c,8*u,(y+2)*u,42*u,(y+36)*u,17*u,u,offline?UM_DIM:UM_GOLD);
            if (p->role>0 && p->role<=HH_KEEPER)
                um_icon_draw(c,roles[p->role-1].icon,10*u,(y+4)*u,40*u,(y+34)*u,.91f,offline?.42f:1.f);
            label(c,u,UiF_Head,18,50,y,p->syncing?112:139,37,0,
                offline?UIC(157,154,151,255):p->self||hot?UM_GOLD_HI:UM_BRIGHT,p->name);
            if (p->syncing) spinner(c,u,178,y+19,phase);
        }
        um_host_painted(host,start);
    }
    um_host_show(host,party.x,party.y);
}
