/* Endless Keeper. One research record per Scavenger Room. Room indices change
 * when ground is paged in, so keep an anchor slab and the keeper's identity. */
#include "pre_inc.h"
#include "world_seek.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "config_creature.h"
#include "config_objects.h"
#include "game_legacy.h"
#include "map_columns.h"
#include "net_state.h"
#include "room_data.h"
#include "thing_list.h"
#include "thing_objects.h"
#include "world_circles.h"
#include "world_stream.h"
#include "replay_rewind.h"
#include "world_rules.h"
#include "world_setpiece.h"
#include "dungeon_data.h"
#include "player_data.h"
#include "map_data.h"
#include "post_inc.h"

#pragma pack(push,1)
struct Search {
    int64_t x, y;
    int32_t owner;
    uint32_t work, duration;
    int16_t dx, dy;
    uint8_t circle;
};
#pragma pack(pop)
static struct Search *searches;
static uint32_t count;
/* One authoritative location per relic. The five bytes stream with the
 * rewindable state. No target coordinates are sent to the joining machine. */
enum KeyState { Key_Unwon, Key_Ground, Key_Slotted, Key_Held = 3 };
kfx_rewindable static uint8_t keys[5];

void world_seek_reset(void)
{
    free(searches);
    searches = NULL;
    count = 0;
    memset(keys,0,sizeof(keys));
}

size_t world_seek_size(void) { return 1 + sizeof(keys) + count * sizeof(struct Search); }
void world_seek_save(uint8_t *buf)
{
    buf[0] = 0x80;
    memcpy(buf+1, keys, sizeof(keys));
    if (count) memcpy(buf+1+sizeof(keys), searches, count * sizeof(struct Search));
}

TbBool world_seek_load(const uint8_t *buf, size_t len)
{
    if (!len) return false;
    uint8_t saved[5] = {0};
    if (buf[0] == 0x80)
    {
        if (len < 1+sizeof(saved)) return false;
        memcpy(saved,buf+1,sizeof(saved));
        for (int i=0;i<5;++i)
            if (saved[i] >= Key_Held+PLAYERS_MAX) return false;
        len -= sizeof(saved);
        buf += sizeof(saved);
    }
    else
    {
        if (buf[0]>31) return false;
        /* Legacy conquests left the keys on the floor, except that the
         * complete set had already unsealed the entrance permanently. */
        for (int i=0;i<5;++i)
            if (buf[0] & (1<<i)) saved[i] = buf[0]==31 ? Key_Slotted : Key_Ground;
    }
    --len;
    if (len % sizeof(struct Search) || len/sizeof(struct Search)>UINT32_MAX) return false;
    struct Search *v = len ? malloc(len) : NULL;
    if (len && !v) return false;
    if (v) memcpy(v,buf+1,len);
    for (size_t i = 0; i < len/sizeof(*v); ++i)
        if (v[i].circle < 4 || v[i].circle > 8 || !v[i].duration || v[i].work > v[i].duration)
        {
            free(v);
            return false;
        }
    world_seek_reset();
    searches = v;
    count = len/sizeof(*v);
    memcpy(keys,saved,sizeof(keys));
    return true;
}

static int seek_centre(const struct Room *r, int64_t *x, int64_t *y)
{
    world_slab_to_world(subtile_slab(r->central_stl_x), subtile_slab(r->central_stl_y), x, y);
    return world_circle_at_world(*x, *y);
}

TbBool world_seek_model(ThingModel model)
{
    return model > 0 && model == get_id(creature_desc, "ARCANALOTH");
}

TbBool world_seek_worker(const struct Thing *t)
{
    return world_mode_active() && world_seek_model(t->model) && world_player_is_human(t->owner);
}

TbBool world_seek_available(const struct Room *r)
{
    if (room_is_invalid(r) || r->kind != RoK_SCAVENGER || r->bearing.progress == 10000) return false;
    /* Thin clients do not hold the server's reserved site coordinates. */
    if (netstate_is_client()) return true; /* mp: server */
    int64_t x, y, tx, ty;
    const int c = seek_centre(r, &x, &y);
    return c >= 4 && c <= 8 && keys[c-4]==Key_Unwon && world_seek_site(c, &tx, &ty);
}

static void mirror(struct Room *r, const struct Search *s)
{
    r->bearing.circle = s->circle;
    r->bearing.progress = 10000ULL*s->work/s->duration;
    /* Claimed and socketed relics leave no bearing at the old site. */
    const TbBool present=keys[s->circle-4]<=Key_Ground;
    if (!r->bearing.tracking)
    {
        r->bearing.dx = present ? s->dx : 0;
        r->bearing.dy = present ? s->dy : 0;
    }
}

/* Count exactly one turn per worker in the job state. No efficiency, level,
 * gold charge, recruitment, portal boost or enemy scavenging roll. */
TbBool world_seek_work(struct Room *r, const struct Thing *t)
{
    if (!world_seek_worker(t) || room_is_invalid(r) || r->kind != RoK_SCAVENGER || t->owner != r->owner ||
        r->bearing.progress == 10000 || netstate_is_client()) return false; /* mp: server */
    int64_t x, y, tx, ty;
    const int c = seek_centre(r, &x, &y);
    if (c < 4 || c > 8 || keys[c-4]!=Key_Unwon) return false;
    const int32_t owner = world_player_identity(r->owner);
    struct Search *s = NULL;
    for (uint32_t i = 0; i < count; ++i)
    {
        MapSlabCoord sx, sy;
        if (searches[i].owner == owner && searches[i].circle == c &&
            world_engine_slab(searches[i].x, searches[i].y, &sx, &sy) && slab_room_get(sx,sy) == r)
        {
            s = &searches[i];
            break;
        }
    }
    if (!s)
    {
        if (!world_seek_site(c, &tx, &ty)) return false;
        struct Search *v = realloc(searches, (count+1ULL)*sizeof(*s));
        if (!v) return false;
        searches = v;
        s = &searches[count++];
        *s = (struct Search){.x=x, .y=y, .owner=owner, .circle=c,
            .duration=(c-2)*1800u*max(1,turns_per_second)};
    }
    if (s->work < s->duration && ++s->work == s->duration)
    {
        if (!world_seek_site(c, &tx, &ty)) { --s->work; return false; }
        const double scale = 32767.0 / max(1.0, hypot((double)tx-x, (double)ty-y));
        s->dx = lround((tx-x)*scale);
        s->dy = lround((ty-y)*scale);
    }
    mirror(r,s);
    return s->work < s->duration;
}

static uint8_t key_mask(int state)
{
    uint8_t mask=0;
    for (int i=0;i<5;++i)
        if (keys[i]==state) mask |= 1<<i;
    return mask;
}

uint8_t world_seek_keys(PlayerNumber p) { return p>=0 && p<PLAYERS_MAX ? key_mask(Key_Held+p) : 0; }
uint8_t world_seek_slots(void) { return key_mask(Key_Slotted); }

void world_seek_conquer(int c)
{
    if (c>=4 && c<=8 && keys[c-4]==Key_Unwon) keys[c-4]=Key_Ground;
}

/* Private playtest setup. A second grant cannot steal or unslot a key. */
void world_seek_grant(PlayerNumber p, int c)
{
    if (c>=4 && c<=8 && p>=0 && p<PLAYERS_MAX && keys[c-4]==Key_Unwon)
        keys[c-4]=Key_Held+p;
}

void world_seek_release(PlayerNumber p)
{
    if (p<0 || p>=PLAYERS_MAX) return;
    for (int i=0;i<5;++i)
        if (keys[i]==Key_Held+p) keys[i]=Key_Ground;
}

void world_seek_heart(const struct Thing *heart)
{
    if (world_player_is_human(heart->owner))
    {
        if (find_players_dungeon_heart(heart->owner)==heart) world_seek_release(heart->owner);
        return;
    }
    int64_t x,y,tx,ty;
    world_slab_to_world(subtile_slab(heart->mappos.x.stl.num),subtile_slab(heart->mappos.y.stl.num),&x,&y);
    const int c=world_circle_at_world(x,y);
    if (c>=4 && c<=7 && world_seek_site(c,&tx,&ty) && tx==x && ty==y) world_seek_conquer(c);
}

/* Slots keep their identity across map paging, saves and creature pack changes. */
static const char *const models[3][5]={
    {"ENDGAME_KEY_4","ENDGAME_KEY_5","ENDGAME_KEY_6","ENDGAME_KEY_7","ENDGAME_KEY_8"},
    {"LECTERN_4","LECTERN_5","LECTERN_6","LECTERN_7","LECTERN_8"},
    {"FILLED_LECTERN_4","FILLED_LECTERN_5","FILLED_LECTERN_6","FILLED_LECTERN_7","FILLED_LECTERN_8"}
};

TbBool world_seek_item(const struct Thing *t)
{
    if (t->class_id!=TCls_Object) return false;
    const char *name=object_code_name(t->model);
    return !strncmp(name,"ENDGAME_KEY_",12) || !strncmp(name,"LECTERN_",8) || !strncmp(name,"FILLED_LECTERN_",15);
}

const char *world_seek_hint(const struct Thing *t)
{
    if (!world_mode_active() || !world_seek_item(t)) return NULL;
    static const char *const names[3][5]={
        {"Thornbound Eye", "Solar Sigil", "Crimson Reliquary", "Emberheart", "Crown of Dominion"},
        {"Slot the Thornbound Eye", "Slot the Solar Sigil", "Slot the Crimson Reliquary", "Slot the Emberheart", "Slot the Crown of Dominion"},
        {"Thornbound Eye secured", "Solar Sigil secured", "Crimson Reliquary secured", "Emberheart secured", "Crown of Dominion secured"}
    };
    for (int k=0;k<3;++k)
        for (int i=0;i<5;++i)
            if (!strcmp(object_code_name(t->model),models[k][i])) return names[k][i];
    return NULL;
}

static void lectern(int i, int64_t x0, int64_t y0)
{
    MapSlabCoord x,y;
    if (!world_engine_slab(x0+142+4*i,y0+282+abs(i-2),&x,&y)) return;
    const int slot=keys[i]==Key_Slotted ? 2 : 1;
    const long model=get_id(object_desc,models[slot][i]);
    const long old=get_id(object_desc,models[3-slot][i]);
    if (model<=0 || old<=0) return;
    const MapSubtlCoord u=slab_subtile_center(x),v=slab_subtile_center(y);
    struct Thing *t=get_object_at_subtile_of_model_and_owned_by(u,v,old,-1);
    if (thing_exists(t)) delete_thing_structure(t,0);
    if (thing_exists(get_object_at_subtile_of_model_and_owned_by(u,v,model,-1))) return;
    struct Coord3d pos={0};
    pos.x.val=subtile_coord_center(u);
    pos.y.val=subtile_coord_center(v);
    pos.z.val=get_floor_height_at(&pos);
    create_object(&pos,model,game.neutral_player_num,-1);
}

void world_seek_lecterns(int64_t x0, int64_t y0)
{
    for (int i=0;i<5;++i) lectern(i,x0,y0);
}

/* The regular Hand dispatch has already checked reveal and power. Validate
 * the authored location and the player's exact key again on the server. */
TbBool world_seek_click(PlayerNumber p, struct Thing *t)
{
    if (netstate_is_client() || !world_player_is_human(p) || !thing_exists(t) || /* mp: server */
        !world_seek_item(t) || !thing_revealed(t,p)) return false;
    int64_t x,y,tx,ty;
    world_slab_to_world(subtile_slab(t->mappos.x.stl.num),subtile_slab(t->mappos.y.stl.num),&x,&y);
    for (int i=0;i<5;++i)
    {
        if (keys[i]==Key_Ground && t->model==get_id(object_desc,models[0][i]) &&
            world_seek_site(i+4,&tx,&ty) && x==tx && y==ty)
        {
            keys[i]=Key_Held+p;
            delete_thing_structure(t,0);
            return true;
        }
        if (keys[i]==Key_Held+p && t->model==get_id(object_desc,models[1][i]) &&
            world_setpiece_hero_ward_info("Citadel_of_the_Last_Eclipse",&tx,&ty,NULL,NULL,NULL,NULL) &&
            x==tx+142+4*i && y==ty+282+abs(i-2))
        {
            keys[i]=Key_Slotted;
            lectern(i,tx,ty);
            return true;
        }
    }
    return false;
}

/* Restore unclaimed drops after Heart cleanup or paging. */
static void show_key(int c)
{
    int64_t x,y;
    MapSlabCoord sx,sy;
    if (!world_seek_site(c,&x,&y) || !world_engine_slab(x,y,&sx,&sy)) return;
    const long model = get_id(object_desc,models[0][c-4]);
    const MapSubtlCoord u = slab_subtile_center(sx), v = slab_subtile_center(sy);
    if (model <= 0 || thing_exists(get_object_at_subtile_of_model_and_owned_by(u,v,model,-1))) return;
    struct Coord3d pos = {0};
    pos.x.val = subtile_coord_center(u);
    pos.y.val = subtile_coord_center(v);
    pos.z.val = get_floor_height_at(&pos) + COORD_PER_STL;
    create_object(&pos,model,game.neutral_player_num,-1);
}

/* A shared world's live target temporarily overrides research. Prefer the
 * native relic, then the lowest numbered foreign one in the same circle.
 * A migrated Heart immediately stops broadcasting in its former circle. */
void world_seek_track(struct Room *r)
{
    int64_t x,y;
    const int circle=seek_centre(r,&x,&y);
    const int first=circle>=4 && circle<=8 ? circle-4 : 0;
    for (int n=0;n<5;++n)
    {
        const int i=n==0 ? first : (n<=first ? n-1 : n);
        if (keys[i]<Key_Held) continue;
        const PlayerNumber p=keys[i]-Key_Held;
        if (p==r->owner || !world_player_is_human(p)) continue;
        const struct Thing *heart=find_players_dungeon_heart(p);
        if (!thing_exists(heart) || heart->health<=0) continue;
        int64_t tx,ty;
        world_slab_to_world(subtile_slab(heart->mappos.x.stl.num),subtile_slab(heart->mappos.y.stl.num),&tx,&ty);
        if (world_circle_at_world(tx,ty)!=circle) continue;
        const double scale=32767.0/max(1.0,hypot((double)tx-x,(double)ty-y));
        r->bearing.dx=lround((tx-x)*scale);
        r->bearing.dy=lround((ty-y)*scale);
        r->bearing.tracking=1;
        return;
    }
    if (r->bearing.tracking)
    {
        r->bearing.tracking=0;
        r->bearing.dx=r->bearing.dy=0;
    }
}

static void track_carriers(void)
{
    for (PlayerNumber p=0;p<PLAYERS_COUNT;++p)
    {
        const struct Dungeon *d=get_players_num_dungeon(p);
        if (dungeon_invalid(d) || !d->room_list_start[RoK_SCAVENGER] || !world_player_is_human(p)) continue;
        int limit=0;
        for (RoomIndex id=d->room_list_start[RoK_SCAVENGER];id && limit++<ROOMS_COUNT;)
        {
            struct Room *r=room_get(id);
            if (room_is_invalid(r) || r->kind!=RoK_SCAVENGER || r->owner!=p) break;
            world_seek_track(r);
            id=r->next_of_owner;
        }
    }
}

void world_seek_turn(void)
{
    if (netstate_is_client() || game.play_gameturn%8) return; /* mp: server */
    for (int c=4; c<=8; ++c)
        if (keys[c-4]==Key_Ground) show_key(c);
    if (world_rules_shared()) track_carriers();
    for (uint32_t i = 0; i < count;)
    {
        struct Search *s = &searches[i];
        MapSlabCoord sx,sy;
        if (!world_engine_slab(s->x,s->y,&sx,&sy)) { ++i; continue; }
        struct Room *r = slab_room_get(sx,sy);
        int64_t x,y;
        if (room_is_invalid(r) || r->kind != RoK_SCAVENGER || world_player_identity(r->owner) != s->owner ||
            seek_centre(r,&x,&y) != s->circle)
        {
            if (!room_is_invalid(r) && r->kind == RoK_SCAVENGER && r->bearing.circle == s->circle)
                memset(&r->bearing, 0, sizeof(r->bearing));
            *s = searches[--count];
            continue;
        }
        mirror(r,s);
        ++i;
    }
}
