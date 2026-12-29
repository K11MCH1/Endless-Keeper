/* Hold Space to aim a private signal. Capture motion, not the world cursor:
 * the map point and the possession camera stay fixed while choosing. */
#include "pre_inc.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "world_ping.h"
#include "bflib_datetm.h"
#include "bflib_inputctrl.h"
#include "bflib_keybrd.h"
#include "bflib_mouse.h"
#include "bflib_video.h"
#include "bflib_vidraw.h"
#include "config.h"
#include "config_keeperfx.h"
#include "bflib_sprite.h"
#include "world_pngsprite.h"
#include "engine_render.h"
#include "front_input.h"
#include "frontend.h"
#include "game_legacy.h"
#include "gui_boxmenu.h"
#include "gui_parchment.h"
#include "keeperfx.hpp"
#include "kjm_input.h"
#include "local_camera.h"
#include "map_columns.h"
#include "net_state.h"
#include "observer.h"
#include "packets.h"
#include "player_data.h"
#include "sprites.h"
#include "thing_data.h"
#include "thing_creature.h"
#include "ui_molten.h"
#include "ui_safe_area.h"
#include "vidmode.h"
#include "world_curtain.h"
#include "world_game_menu.h"
#include "world_hellhound.h"
#include "world_inventory.h"
#include "world_keeper_panel.h"
#include "world_migrate.h"
#include "world_pentagram_screen.h"
#include "world_side_panel.h"
#include "world_social_screen.h"
#include "world_stream.h"
#include "world_text.h"
#include "world_trade.h"
#include "kfx/renderer/RendererManager.h"
#include "post_inc.h"

static const struct {
    const char *label;
    int icon;
    UiColour colour;
} commands[Ping_Count] = {
    {"P I N G",    GPS_crspell_arrow_std,               UIC(255,173,56,255)},
    {"DANGER",     GPS_message_rpanel_msg_exclam_act,   UIC(255,54,32,255)},
    {"DIG HERE",   GPS_room_workshop_std_l,             UIC(255,211,94,255)},
    {"ON MY WAY",  GPS_keepower_speed_std_l,            UIC(255,126,36,255)},
    {"ATTACK",     GPS_crspell_sword_std_l,             UIC(249,64,120,255)},
    {"FORTIFY",    GPS_keepower_cta_std_l,              UIC(56,234,133,255)},
    {"ASSIST ME",  GPS_message_rpanel_msg_exclam2_act,  UIC(226,107,255,255)},
    {"MISSING?",   GPS_message_rpanel_msg_questn_act,   UIC(255,242,129,255)},
    {"SCOUT",      GPS_keepower_sight_std_l,            UIC(110,191,255,255)},
    {"HEAL ME",    GPS_keepower_heal_std_l,             UIC(65,247,218,255)},
    {"BUFF ME",    GPS_keepower_armor_std_l,            UIC(157,132,255,255)}
};

static struct {
    TbBool open, held, swallowing, grabbed;
    int x, y, dx, dy, size, slice;
    ThingIndex creature;
    GameTurn creation;
    struct WorldPing ping;
} wheel;

TbBool world_ping_open(void)
{
    return wheel.open;
}

TbBool world_ping_motion(int dx, int dy)
{
    if (!wheel.open) return false;
    const int limit = max(1,wheel.size/3);
    const float x = wheel.dx + (float)dx, y = wheel.dy + (float)dy;
    const float length = sqrtf(x*x+y*y);
    const float gain = limit / max((float)limit,length);
    wheel.dx = (int)roundf(x*gain);
    wheel.dy = (int)roundf(y*gain);
    wheel.slice = world_ping_slice(wheel.dx,wheel.dy,max(6,wheel.size/24));
    return true;
}

static int wheel_size(void)
{
    const int bound = min(ui_safe_right_edge()-ui_safe_left,ui_safe_bottom_edge()-ui_safe_top);
    return min(bound,max(332,min(scale_ui_value(334),bound*7/10)));
}

static TbBool can_choose(void)
{
    const struct UserState *u = get_local_user_state();
    return world_mode_active() && !netstate_dedicated() && !game.lion_scene && !observer_is_active() &&
        !replay.load_enable && !(game.mode_flags & MFlg_IsDemoMode) && LbIsActive() &&
        (get_local_view_type() == PVT_DungeonTop || get_local_view_type() == PVT_CreatureContrl) &&
        get_local_map_fade() == PVT_None && !world_curtain_up() && !world_game_menu_open() &&
        !(u->init_flags & (UsrIF_MouseInputDisabled|UsrIF_KeyboardInputDisabled|UsrIF_NewMPMessage)) &&
        !game_is_busy_doing_gui_string_input() && !hh_ui_open() && !cheat_menu_is_active() &&
        !a_menu_window_is_active() && !world_social_screen_open() && !world_trade_ui_open() &&
        !world_keeper_panel_open() && !world_inventory_open() && !world_pentagram_screen_open() &&
        !world_migrate_armed() && !world_migrate_coop_placing() && !world_coop_prompt_open() && world_ping_available(get_local_user());
}

static void begin_wheel(TbBool possession)
{
    const struct UserState *u = get_local_user_state();
    const struct HellhoundMember *m = &game.hh_members[get_local_user()];
    wheel.ping = (struct WorldPing){.keeper=my_player_number, .possessed=possession,
        .session=m->state == HH_Playing ? m->session : 0};
    if (!possession) {
        wheel.ping.x = subtile_coord_center(block_pointed_at_x);
        wheel.ping.y = subtile_coord_center(block_pointed_at_y);
    }
    wheel.creature = u->controlled_thing_idx;
    wheel.creation = u->controlled_thing_creatrn;
    wheel.x = GetMouseX();
    wheel.y = GetMouseY();
    wheel.size = wheel_size();
    wheel.dx = wheel.dy = 0;
    wheel.slice = -1;
    wheel.open = true;
    wheel.grabbed = !lbMouseGrabbed;
    if (wheel.grabbed) LbSetMouseGrab(true);
}

static void close_wheel(void)
{
    wheel.open = false;
    LbMouseSetPositionInitial(wheel.x/pixel_size,wheel.y/pixel_size);
    if (wheel.grabbed) LbSetMouseGrab(false);
    wheel.swallowing = true;
}

TbBool world_ping_input(void)
{
    const TbBool down = lbKeyOn[KC_SPACE] != 0;
    const TbBool press = down && !wheel.held;
    wheel.held = down;
    if (!wheel.open && !wheel.swallowing && (!press || !world_mode_active())) return false;
    const TbBool possession = get_local_view_type() == PVT_CreatureContrl;
    if (!wheel.open && !wheel.swallowing) {
        if (!can_choose() || left_button_held || right_button_held) return false;
        if (!possession && (gameplay_cursor_is_over_gui() || block_pointed_at_x < 0 || block_pointed_at_y < 0 ||
            block_pointed_at_x >= game.map_subtiles_x || block_pointed_at_y >= game.map_subtiles_y)) return false;
        begin_wheel(possession);
    }
    const struct UserState *u = get_local_user_state();
    if (wheel.open) {
        if (!down || !can_choose() || right_button_clicked || right_button_released ||
            possession != wheel.ping.possessed || my_player_number != wheel.ping.keeper ||
            (possession && (wheel.creature != u->controlled_thing_idx || wheel.creation != u->controlled_thing_creatrn))) {
            close_wheel();
        } else if (left_button_clicked) {
            wheel.ping.kind = world_ping_kind(wheel.slice,possession);
            world_ping_send(&wheel.ping);
            close_wheel();
        }
    }
    /* No click or release from the wheel may reach a Hand or creature spell.
     * Possession packets must still contain a direction, even while stationary. */
    if (possession) {
        struct Thing *creature = thing_get(u->controlled_thing_idx);
        if (thing_exists(creature))
            set_players_packet_position(get_local_packet(),creature->move_angle_xy,creature->move_angle_z,0);
    }
    if (!left_button_held && !right_button_held && !left_button_clicked && !right_button_clicked)
        wheel.swallowing = false;
    left_button_clicked = right_button_clicked = left_button_released = right_button_released = 0;
    wheel_scrolled_up = wheel_scrolled_down = false;
    return true;
}

/* All nine cutouts use a common 1024-square canvas. Cache the fixed glass
 * and bezel, plus the one movable segment. Rotate around the true centre. */
static struct UiCanvas backing, highlight;

static TbBool layer(struct UiCanvas *canvas, const char *name)
{
    int w,h;
    char path[148];
    snprintf(path,sizeof(path),"ui_icons/Pings/%s.png",name);
    unsigned char *pixels = world_png_canvas_read(prepare_file_path(FGrp_FxData,path),&w,&h);
    if (!pixels) return false;
    ui_image(canvas,0,0,canvas->w,canvas->h,pixels,w,h,0);
    free(pixels);
    return true;
}

static void spoke(struct UiCanvas *c, float angle, float start, float end, float width, UiColour colour)
{
    const float x = sinf(angle), y = -cosf(angle), r = c->w*.5f;
    const float xy[] = {r+x*start-y*width,r+y*start+x*width, r+x*end-y*width,r+y*end+x*width,
                        r+x*end+y*width,r+y*end-x*width, r+x*start+y*width,r+y*start-x*width};
    const int n = 4;
    ui_fill_path(c,xy,&n,1,colour);
}

#define PING_OCTANT .7853981634f
static TbBool load_wheel(void)
{
    static int status;
    if (status) return status > 0;
    status = -1;
    if (!ui_canvas_size(&backing,1024,1024) || !ui_canvas_size(&highlight,1024,1024)) return false;
    if (!layer(&backing,"01_wheel_glass_ring") || !layer(&backing,"02_radial_dividers") ||
        !layer(&backing,"03_outer_bezel_frame") || !layer(&backing,"04_center_hub") ||
        !layer(&highlight,"05_active_slice_N") || !layer(&highlight,"06_hub_pointer_N")) {
        WARNLOG("Ping wheel art unavailable, using the classic wheel");
        return false;
    }
    for (int i=0;i<64;i++)
        spoke(&backing,i*PING_OCTANT/8, i%8 ? 423 : 410,433,i%8 ? .85f : 1.3f,UIC(238,181,87,135));
    layer(&backing,"07_bezel_ember_cracks");
    layer(&backing,"08_floating_embers");
    layer(&backing,"09_hub_divider_rule");
    status = 1;
    return true;
}

/* Sample premultiplied RGBA. Filtering keeps the thin gold rims intact
 * even at the smallest UI scales. Only run on a size or selection change. */
static void wheel_layer(struct UiCanvas *c, const struct UiCanvas *src, int rotation)
{
    const float angle = rotation*PING_OCTANT;
    const float scale = (float)src->w/c->w, cs = cosf(angle)*scale, sn = sinf(angle)*scale;
    const float r = (c->w-1)*.5f, centre = (src->w-1)*.5f;
    for (int y=0;y<c->h;y++) {
        unsigned char *dst = c->px+y*c->w*4;
        for (int x=0;x<c->w;x++,dst+=4) {
            const float sx = centre + (x-r)*cs + (y-r)*sn;
            const float sy = centre + (y-r)*cs - (x-r)*sn;
            if (sx<0 || sy<0 || sx>=src->w-1 || sy>=src->h-1) continue;
            const int px = (int)sx, py = (int)sy, pitch = 4*src->w;
            const unsigned char *p = src->px + py*pitch + px*4;
            if (!(p[3] | p[7] | p[pitch+3] | p[pitch+7])) continue;
            const float u = sx-px, v = sy-py;
            float keep = 1;
            for (int k=3;k>=0;k--) {
                const float a = p[k]*(1-u) + p[k+4]*u;
                const float b = p[k+pitch]*(1-u) + p[k+pitch+4]*u;
                const float value = a*(1-v)+b*v;
                if (k==3) keep = 1-value/255.f;
                dst[k] = (unsigned char)min(255.f,value+dst[k]*keep+.5f);
            }
        }
    }
}

static void classic_wheel(struct UiCanvas *c)
{
    const float s = c->w, a = s*.066f, b = s*.29f;
    ui_fill_rrect(c,a,a,s-a,s-a,s*.44f,UIC(73,66,63,246),UIC(20,16,17,251),false);
    ui_stroke_rrect(c,a,a,s-a,s-a,s*.44f,3,UIC(173,140,89,255));
    ui_stroke_rrect(c,a+4,a+4,s-a-4,s-a-4,s*.44f,2,UIC(36,29,22,255));
    for (int i=0;i<8;i++) spoke(c,(i+.5f)*PING_OCTANT,s*.2f,s*.42f,1,UM_DIM);
    ui_fill_rrect(c,b,b,s-b,s-b,s*.21f,UIC(45,32,21,255),UIC(11,10,13,255),false);
    ui_stroke_rrect(c,b,b,s-b,s-b,s*.21f,2,UM_GOLD);
}

static void diamond(struct UiCanvas *c, float x, float y, float r, UiColour colour)
{
    const float xy[] = {x,y-r,x+r*.72f,y,x,y+r,x-r*.72f,y};
    const int n = 4;
    ui_fill_path(c,xy,&n,1,colour);
}

static void icon(struct UiCanvas *c, int kind, float x, float y, float w, TbBool hot)
{
    const UiColour tint = commands[kind].colour;
    const float r = w*.5f;
    ui_glow_rrect(c,x-r*.57f,y-r*.57f,x+r*.57f,y+r*.57f,r,r*.88f,
        (tint&0xffffffu) | (hot ? 0x9c000000u : 0x50000000u));
    if (kind == Ping_Here) {
        /* Gold compass pointer from the hub of the reference wheel. */
        const float shape[] = {x,y-r,x+r*.88f,y+r*.3f,x,y+r*.08f,x-r*.88f,y+r*.3f};
        const int n = 4;
        ui_fill_path(c,shape,&n,1,UM_GOLD_HI);
        diamond(c,x,y+r*.17f,r*.78f,UIC(255,138,40,255));
        diamond(c,x,y+r*.12f,r*.44f,UIC(42,17,8,255));
        diamond(c,x,y+r*.12f,r*.21f,UM_LIGHT);
        return;
    }
    if (kind == Ping_Danger) {
        const float outer[] = {x,y-r,x+r,y+r*.82f,x-r,y+r*.82f};
        const float inner[] = {x,y-r*.58f,x+r*.66f,y+r*.61f,x-r*.66f,y+r*.61f};
        const int n = 3;
        ui_fill_path(c,outer,&n,1,tint);
        ui_fill_path(c,inner,&n,1,UIC(78,19,12,255));
        y += r*.18f;
        w *= .44f;
    }
    /* Use cropped event glyphs, not their square panel pedestals. */
    static struct { int w,h; unsigned char *image; TbBool loaded; } cache[Ping_Count];
    if (!cache[kind].loaded) {
        cache[kind].loaded = true;
        int *iw = &cache[kind].w, *ih = &cache[kind].h;
        if (kind==Ping_Danger || kind==Ping_Missing)
            cache[kind].image = world_ui_icon_override(3,commands[kind].icon,iw,ih);
        else if (kind==Ping_Assist)
            cache[kind].image = world_png_rgba_read(prepare_file_path(FGrp_FxData,"ui_icons/HUD/soul_container_icon.png"),iw,ih);
        else if (kind==Ping_Way) {
            /* Point the game's speed arrow down at the designated spot. */
            const unsigned char *up = um_icon(commands[kind].icon,iw,ih);
            if (up) {
                const int row = 4 * *iw;
                cache[kind].image = malloc((size_t)row * *ih);
                if (cache[kind].image)
                    for (int j=0;j<*ih;j++)
                        memcpy(cache[kind].image+j*row,up+(*ih-1-j)*row,row);
            }
        }
    }
    if (cache[kind].image) {
        const int iw=cache[kind].w, ih=cache[kind].h;
        const float fit = w/max(iw,ih);
        ui_image_gain(c,(int)(x-iw*fit/2),(int)(y-ih*fit/2),max(1,(int)(iw*fit)),max(1,(int)(ih*fit)),
            cache[kind].image,iw,ih,hot ? 1.25f : 1.04f);
    } else {
        um_icon_draw(c,commands[kind].icon,x-w/2,y-w/2,x+w/2,y+w/2,1,hot ? 1.26f : 1.04f);
    }
}

static void hub_line(struct UiCanvas *c, const char *label, float y, float px, float width, int face, UiColour tint)
{
    const float w = c->w;
    float tracking = w*.0016f;
    const float size = ui_text_fit(face,px*w,tracking,width*w,label);
    ui_text_box(c,face,size,0,(y-.035f)*w,w,.07f*w,1,tint,tracking,true,label);
}

void world_ping_draw(void)
{
    if (!wheel.open) return;
    static struct UmHost host;
    host.name = "pingwheel";
    host.slot = UmSl_Ping;
    const int w = wheel.size = wheel_size(), slice = wheel.slice;
    const int kind = world_ping_kind(slice,wheel.ping.possessed);
    const TbBool molten = window_style != WinStyle_Classic && load_wheel();
    char key[112];
    snprintf(key,sizeof(key),"%d %d %d %d %d",w,slice,wheel.ping.possessed,molten,install_info.lang_id);
    if (um_host_begin(&host,w,w,key)) {
        const unsigned long start = LbTimerClock();
        struct UiCanvas *c = &host.canvas;
        if (um_host_base_begin(&host,molten ? "glass" : "stone")) {
            ui_canvas_clear(&host.base);
            if (molten) wheel_layer(&host.base,&backing,0);
            else classic_wheel(&host.base);
        }
        um_host_base_down(&host);
        if (slice >= 0) {
            if (molten) wheel_layer(c,&highlight,slice);
            else {
                const float angle = slice*PING_OCTANT;
                for (int i=-22;i<=22;i++)
                    spoke(c,angle+i*PING_OCTANT/46,w*.214f,w*.418f,w*.0036f,UIC(167,43,13,228));
            }
        }
        for (int i=0;i<8;i++) {
            const float angle = i*PING_OCTANT;
            icon(c,world_ping_kind(i,wheel.ping.possessed),w*(.5f+.31875f*sinf(angle)),w*(.5f-.31875f*cosf(angle)),
                w*(slice==i ? .118f : .096f),slice==i);
        }
        icon(c,kind,w*.5f,w*.421f,w*.084f,true);
        hub_line(c,world_text(commands[kind].label),.505f,.048f,.359f,UiF_Head,UM_LIGHT);
        hub_line(c,world_text("KEEPER COMMAND"),.551f,.0205f,.32f,UiF_Body,UM_GOLD);
        hub_line(c,world_text("Release Space to cancel"),.614f,.021f,.287f,UiF_Body,UM_SOFT);
        um_host_painted(&host,start);
    }
    /* A moved wheel near a screen edge must not move the world target. */
    const int x = clamp(wheel.x-w/2,ui_safe_left,ui_safe_right_edge()-w);
    const int y = clamp(wheel.y-w/2,ui_safe_top,ui_safe_bottom_edge()-w);
    um_host_show(&host,x,y);
}

static void ring_segment(int x0, int y0, int x1, int y1, int weight, TbPixel colour)
{
    const int dx = x1-x0, dy = y1-y0;
    const int steps = max(abs(dx),abs(dy));
    if (steps > MyScreenWidth/4) return;
    for (int i=0;i<steps;i++) {
        const int x = x0+dx*i/steps, y = y0+dy*i/steps;
        LbDrawBox(x-weight/2,y-weight/2,weight,weight,colour);
    }
}

/* Project the pulse in the plane of the floor, including in first person. */
static void pulse(const struct Coord3d *at, int radius, int weight, TbPixel colour)
{
    int32_t x0 = 0, y0 = 0;
    TbBool last = false;
    for (int i=0;i<=48;i++) {
        const float a = i*PING_OCTANT/6;
        struct Coord3d p = *at;
        p.x.val += (int)(cosf(a)*radius);
        p.y.val += (int)(sinf(a)*radius);
        int32_t x = 0,y = 0;
        const TbBool show = (!lens_mode || engine_view_depth(p.x.val,p.y.val,p.z.val)>64) &&
            map_to_screen(&p,&x,&y);
        if (show && last) ring_segment(x0,y0,x,y,weight,colour);
        x0=x;
        y0=y;
        last=show;
    }
}

static void draw_mark(const struct PingMark *mark, uint32_t age)
{
    struct Coord3d point = {0};
    point.x.val = mark->ping.x;
    point.y.val = mark->ping.y;
    const struct Camera *cam = get_local_active_camera();
    if (!cam || abs(point.x.val-cam->mappos.x.val) > COORD_PER_SLB*128 ||
        abs(point.y.val-cam->mappos.y.val) > COORD_PER_SLB*128) return;
    point.z.val = get_floor_height_at(&point)+24;
    const int k = mark->ping.kind;
    const UiColour rgb = commands[k].colour;
    const TbPixel ink = LbPaletteFindColour(engine_palette,(rgb>>18)&63,(rgb>>10)&63,(rgb>>2)&63);
    const int weight = max(1,scale_ui_value(2));
    const float t = (age%1330)/1330.f;
    pulse(&point,(int)((.24f+1.9f*t)*COORD_PER_SLB),weight,ink);
    pulse(&point,COORD_PER_SLB/4,weight,ink);
    int32_t x,y;
    const int r = max(12,scale_ui_value(19));
    if (lens_mode && abs(point.x.val-cam->mappos.x.val)<COORD_PER_STL &&
        abs(point.y.val-cam->mappos.y.val)<COORD_PER_STL) {
        /* The point directly under a possessor is outside the view frustum. */
        x = local_state.engine_window_x+local_state.engine_window_width/2;
        y = local_state.engine_window_y+local_state.engine_window_height*2/3;
    } else {
        if (lens_mode && engine_view_depth(point.x.val,point.y.val,point.z.val) <= 64) return;
        if (!map_to_screen(&point,&x,&y)) return;
    }
    y -= (int)((2.35f+.28f*sinf(age*.0055f))*r);
    const int size = 2*r;
    x = clamp(x,local_state.engine_window_x+r,local_state.engine_window_x+local_state.engine_window_width-r);
    y = max(local_state.engine_window_y+r,y);
    /* Submit a sprite to the same overlay as the rings. Direct writes
     * to WScreen would be lost on the hardware renderers. */
    static struct TbSprite badges[Ping_Count];
    if (!badges[k].Data) {
        struct UiCanvas badge = {0};
        if (!ui_canvas_size(&badge,96,96)) return;
        ui_fill_rrect(&badge,0,0,96,96,48,UIC(56,30,17,255),UIC(15,9,6,255),false);
        icon(&badge,k,48,48,66,false);
        ui_stroke_rrect(&badge,0,0,96,96,48,5,rgb);
        world_rgba_sprite(badge.px,96,96,&badges[k]);
        ui_canvas_free(&badge);
    }
    if (badges[k].Data) LbSpriteDrawScaled(x-r,y-r,&badges[k],size,size);
}

void world_ping_draw_marks(void)
{
    if (!world_mode_active() || observer_is_active() || game.lion_scene || !engine_palette ||
        (get_local_view_type()!=PVT_DungeonTop && get_local_view_type()!=PVT_CreatureContrl)) return;
    const uint32_t now = LbTimerClock();
    int count;
    const struct PingMark *list = world_ping_marks(now,&count);
    if (!count) return;
    const TbDrawFlagsMask flags = RendererGetDrawFlags();
    RendererSetDrawFlags(0);
    for (int i=0; i<count; ++i)
        draw_mark(&list[i],now-list[i].started);
    RendererSetDrawFlags(flags);
}
