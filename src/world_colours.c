/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_colours.c
 *     Endless world: the colours each machine shows its player (see world_colours.h). Presentation only: nothing
 *     here is game state, so machines in a network game may show the same keeper in different colours.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_text.h"
#include "world_colours.h"
#include "world_deathmatch.h"

#include <string.h>

#include "world_stream.h"
#include "world_social.h"
#include "net_state.h"
#include "player_data.h"
#include "player_instances.h"
#include "dungeon_data.h"
#include "thing_data.h"
#include "thing_list.h"
#include "creature_control.h"
#include "config_cubes.h"
#include "map_data.h"
#include "slab_data.h"
#include "game_legacy.h"
#include "keeperfx.hpp"
#include "config_spritecolors.h"
#include "config_objects.h"
#include "thing_objects.h"
#include "frontmenu_ingame_map.h"
#include "gui_msgs.h"
#include "power_hand.h"
#include "packets.h"
#include "room_data.h"
#include "thing_effects.h"
#include "config_effects.h"
#include "engine_arrays.h"
#include "world_undead.h"
#include "world_crowns.h"
#include "dm_lobby.h"
#include "post_inc.h"

/******************************************************************************/
/* All presentation paths start here. A family selects the matching stock
 * sprites, cubes and indexed palette ramps. RGB surfaces keep the same hue,
 * with lighter and darker shades when those five families repeat. */
enum { COLOUR_RED, COLOUR_BLUE, COLOUR_GREEN, COLOUR_YELLOW, COLOUR_WHITE,
       COLOUR_NEUTRAL, COLOUR_PURPLE, COLOUR_BLACK, COLOUR_ORANGE };
static const uint8_t display_cycle[] = {
    COLOUR_BLUE, COLOUR_GREEN, COLOUR_YELLOW, COLOUR_ORANGE, COLOUR_PURPLE
};
#define DISPLAY_CYCLE_LEN ((int)sizeof(display_cycle))

struct KeeperColour {
    uint8_t family;
    uint8_t rgb[3];
    uint8_t room;
    uint8_t path;
    uint8_t flash;
};

static const uint8_t family_rgb[COLOURS_COUNT][3] = {
    {238,47,38}, {55,113,255}, {52,220,88}, {255,226,43}, {245,245,255},
    {160,160,160}, {190,78,255}, {84,85,108}, {255,139,37}
};
static struct KeeperColour displayed[PLAYERS_MAX];
/* The five authored Keepers retain their own colours on remembered land
 * and in Social as well as while they hold a live player slot. */
static uint8_t crown_family[WORLD_MAX_KEEPERS];
static PlayerNumber last_local_plyr = PLAYER_NONE;
static TbBool table_on;
static int8_t effect_families[EFFECTSELLEMENTS_TYPES_MAX];
static int test_order[PLAYERS_MAX], test_count;

static TbBool colours_active(void)
{
    return world_mode_active() && !netstate_dedicated() && my_player_number < PLAYERS_COUNT &&
        my_player_number != PLAYER_GOOD && my_player_number != game.neutral_player_num;
}

static struct KeeperColour make_colour(int family, int shade)
{
    struct KeeperColour c;
    c.family = family;
    memcpy(c.rgb, family_rgb[family], sizeof(c.rgb));
    c.room = player_room_colours[family];
    c.path = player_path_colours[family];
    c.flash = player_flash_colours[family];
    if (family == COLOUR_WHITE)
        c.room = 31;
    if (family == COLOUR_NEUTRAL)
        c.room = 15; /* stock room colour 5 is red */
    if (shade)
    {
        /* Stay on the same palette ramp. Yellow is already at its top. */
        const int delta = (shade & 1) && family != COLOUR_YELLOW ? 1 : -1;
        c.path += delta;
        c.room += delta;
        const int mix = 64 + (shade / 2 * 37) % 52;
        for (int k = 0; k < 3; ++k)
            c.rgb[k] = (c.rgb[k] * (255-mix) + ((shade & 1) ? 255 : 0) * mix) / 255;
    }
    return c;
}

static struct KeeperColour cycle_colour(int order)
{
    return make_colour(display_cycle[order % DISPLAY_CYCLE_LEN], order / DISPLAY_CYCLE_LEN);
}

static struct KeeperColour dm_colour_for(int colour, int shade)
{
    static const uint8_t family[DmFamilies] = {COLOUR_RED, COLOUR_BLUE, COLOUR_GREEN,
        COLOUR_YELLOW, COLOUR_ORANGE, COLOUR_PURPLE, COLOUR_WHITE, COLOUR_BLACK};
    int base = family[colour % DmFamilies];
    struct KeeperColour c = make_colour(base,shade);
    /* White has no brighter tint. Spread its repeats down the grey ramp. */
    if (base == COLOUR_WHITE && shade > 0) {
        const int value = 205 - 11*(shade-1);
        c.rgb[0] = c.rgb[1] = c.rgb[2] = value;
        c.room = 31 - shade;
    }
    return c;
}

uint8_t dm_seat_palette(int seat, TbBool path)
{
    const struct KeeperColour c = dm_colour_for(dm_room.roster.member[seat].colour,dm_shade(seat));
    return path ? c.path : c.room;
}

void dm_colour_rgb(int family, int shade, uint8_t rgb[3])
{
    const struct KeeperColour c = dm_colour_for(family,shade);
    memcpy(rgb,c.rgb,sizeof(c.rgb));
}

static struct KeeperColour keeper_colour(int32_t id)
{
    if (id >= 1000 && dm_match_active() && id - 1000 < dm_live_realms() - 1)
    {
        int k = id-1000;
        if (dm_room.active)
            for (int i = 1; i < dm_room.roster.count; ++i)
                if (dm_room.roster.member[i].bot && k-- == 0)
                    return dm_colour_for(dm_room.roster.member[i].colour,dm_shade(i));
        return cycle_colour(id-1000);
    }
    if (id >= 1000 && id < 1000 + WORLD_MAX_KEEPERS && crown_family[id-1000])
        return make_colour(crown_family[id-1000],0);
    int order = world_social_team_index(my_player_number, id);
    /* A newly occupied seat can arrive before its first Social update. */
    if (order < 0)
        order = id >= 1000 ? id - 1000 : id - (id > my_player_number);
    return cycle_colour(order);
}

static struct KeeperColour resolve_colour(PlayerNumber p)
{
    if (dm_room.active) {
        int seat = dm_seat(p);
        if (seat >= 0) return dm_colour_for(dm_room.roster.member[seat].colour,dm_shade(seat));
    }
    if (p == my_player_number) return make_colour(COLOUR_RED,0);
    if (p == PLAYER_GOOD) return make_colour(COLOUR_WHITE,0);
    if (p == PLAYER_NEUTRAL || p == game.neutral_player_num) return make_colour(COLOUR_NEUTRAL,0);
    const int crown = world_crown_colour(p);
    if (crown) return make_colour(crown,0);
    if (undead_keeper(p)) return make_colour(COLOUR_BLACK,0);
    if (test_count && test_order[p])
        return cycle_colour(test_order[p] - 1);
    return keeper_colour(world_player_identity(p));
}

static void refresh_table(void)
{
    const TbBool active = colours_active();
    TbBool changed = table_on != active || last_local_plyr != my_player_number;
    table_on = active;
    last_local_plyr = my_player_number;
    if (active)
    {
        for (PlayerNumber p = 0; p < PLAYERS_COUNT; ++p)
        {
            const int crown = world_crown_colour(p);
            if (crown)
            {
                const int32_t id = world_player_identity(p);
                if (id >= 1000 && id < 1000 + WORLD_MAX_KEEPERS)
                    crown_family[id-1000] = crown;
            }
            const struct KeeperColour c = resolve_colour(p);
            if (memcmp(&displayed[p], &c, sizeof(c)) != 0)
            {
                displayed[p] = c;
                changed = true;
            }
        }
    }
    if (changed)
        setup_panel_colors();
}

/* Accessors are read-only. The renderer can ask for a colour before the first
 * local turn after a load, or just as the viewport changes seats. */
static struct KeeperColour displayed_colour(PlayerNumber p)
{
    if (p < 0 || p >= PLAYERS_COUNT)
        return make_colour(COLOUR_NEUTRAL,0);
    if (colours_active())
        return (table_on && last_local_plyr == my_player_number) ? displayed[p] : resolve_colour(p);
    unsigned char family = undead_keeper(p) ? COLOUR_BLACK : get_player_color_idx(p);
    if (family >= COLOURS_COUNT) family = COLOUR_NEUTRAL;
    struct KeeperColour c = make_colour(family,0);
    c.room = player_room_colours[family];
    return c;
}

unsigned char world_display_colour(PlayerNumber p)
{
    return displayed_colour(p).family;
}

TbBool world_display_colour_rgb(PlayerNumber p, uint8_t *r, uint8_t *g, uint8_t *b)
{
    if (!colours_active()) return false;
    const struct KeeperColour c = displayed_colour(p);
    if (c.family == COLOUR_NEUTRAL) return false;
    *r = c.rgb[0]; *g = c.rgb[1]; *b = c.rgb[2];
    return true;
}

unsigned char world_display_palette_colour(PlayerNumber p)
{
    return displayed_colour(p).room;
}

unsigned char world_display_path_colour(PlayerNumber p)
{
    return displayed_colour(p).path;
}

unsigned char world_display_flash_colour(PlayerNumber p)
{
    return displayed_colour(p).flash;
}

/* Ordinary dots pulse in the owner's palette ramp. Heroes and neutrals
 * have their own rules. Keep the stock blink in campaign games. */
unsigned char world_display_dot_colour(PlayerNumber p, TbBool bright)
{
    return bright && world_mode_active() ? world_display_flash_colour(p) : world_display_palette_colour(p);
}

unsigned char world_display_remembered_colour(int32_t keeper, TbBool path)
{
    if (keeper < 0 || keeper > WORLD_MAX_KEEPERS) return 0;
    const struct KeeperColour c = keeper ? keeper_colour(1000 + keeper - 1) : make_colour(COLOUR_BLACK,0);
    return path ? c.path : c.room;
}

/* The Social list also includes computer keepers which no longer have a seat. */
TbBool world_keeper_name_colour(int32_t keeper, uint8_t rgb[3], uint8_t *pixel)
{
    if (!colours_active() || keeper < 0 || keeper > WORLD_MAX_KEEPERS) return false;
    const struct KeeperColour c = keeper ? keeper_colour(1000 + keeper - 1) : make_colour(COLOUR_BLACK,0);
    *pixel = c.flash;
    memcpy(rgb,c.rgb,3);
    return true;
}

/** The keeper a party made the local player's ally: allied both ways and locked (the server's doing). */
static PlayerNumber find_coop_ally(void)
{
    const PlayerNumber me = my_player_number;
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
    {
        if ((p == me) || (p == PLAYER_GOOD) || (p == PLAYER_NEUTRAL) || (p == game.neutral_player_num))
            continue;
        if (players_are_mutual_allies(me, p) && is_player_ally_locked(me, p) && is_player_ally_locked(p, me))
            return p;
    }
    return PLAYER_NONE;
}

/* the turn each keeper was first seen defeated (0: not defeated), for the player panel */
static GameTurn defeated_turn[PLAYERS_MAX];
#define PANEL_DEFEATED_TURNS 2400 /* a defeated keeper leaves the player panel 2 minutes after its defeat */
#define DEFEAT_WATCH_TURNS 64     /* the defeats a machine sees in its first turns of a world (a load, a join) are old */
static int defeat_watch;

void world_colours_reset(void)
{
    memset(crown_family, 0, sizeof(crown_family));
    memset(defeated_turn, 0, sizeof(defeated_turn));
    defeat_watch = 0;
    memset(effect_families, 0, sizeof(effect_families));
    test_count = 0;
    memset(test_order, 0, sizeof(test_order));
    table_on = false;
    last_local_plyr = PLAYER_NONE;
}

unsigned short world_display_cube(unsigned short cube_id, MapSubtlCoord x, MapSubtlCoord y)
{
    if (!table_on)
        return cube_id;
    const struct CubeConfigStats *cube = get_cube_model_stats(cube_id);
    if ((cube->ownershipGroup == 0) || (cube->ownershipGroup >= CUBE_OWNERSHIP_GROUPS) || (cube->owner < 0) ||
        (cube->owner >= COLOURS_COUNT))
        return cube_id;
    /* The slab identifies the keeper even when many dungeons share a
       source colour. Leave decorative cubes on unowned ground alone. */
    const PlayerNumber owner = slabmap_owner(get_slabmap_for_subtile(x, y));
    if (owner < 0 || owner >= PLAYERS_COUNT || owner == game.neutral_player_num)
        return cube_id;
    const unsigned char shown = displayed[owner].family;
    if (shown == (unsigned char)cube->owner)
        return cube_id;
    const unsigned short other = game.conf.cube_conf.cube_bits[cube->ownershipGroup][shown];
    return (other != 0) ? other : cube_id;
}

/** Is this keeper in the player panel? A defeated one leaves it 2 minutes after its defeat (endless worlds). */
TbBool world_player_listed(PlayerNumber plyr_idx)
{
    if (!world_mode_active() || (plyr_idx < 0) || (plyr_idx >= PLAYERS_MAX) || (plyr_idx == my_player_number))
        return true;
    return (defeated_turn[plyr_idx] == 0) || ((GameTurnDelta)(game.play_gameturn - defeated_turn[plyr_idx]) < PANEL_DEFEATED_TURNS);
}

/** A keeper's defeat, on every machine (2026-11-07): the dead face, then "<nickname> was defeated!". */
static void announce_defeat(PlayerNumber plyr_idx)
{
    if ((plyr_idx == PLAYER_GOOD) || (plyr_idx == PLAYER_NEUTRAL) || (plyr_idx == game.neutral_player_num) || !player_is_keeper(plyr_idx))
        return;
    const struct PlayerInfo *player = get_player(plyr_idx);
    if (player->player_name[0] != '\0')
        message_add_fmt(MsgType_Player, plyr_idx, world_text("%s was defeated!"), player->player_name);
    else
        message_add_fmt(MsgType_Player, plyr_idx, world_text("Keeper %d was defeated!"), (int)plyr_idx + 1);
}

static void track_defeats(void)
{
    const TbBool news = (defeat_watch >= DEFEAT_WATCH_TURNS);
    if (!news)
        defeat_watch++;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
    {
        /* only the players this world has (9, or 16 with players 10-15) */
        const TbBool defeated = (p < PLAYERS_COUNT) && player_exists(get_player(p)) && (get_player(p)->victory_state == VicS_LostLevel);
        if (!defeated)
            defeated_turn[p] = 0;
        else if (defeated_turn[p] == 0)
        {
            defeated_turn[p] = (game.play_gameturn != 0) ? game.play_gameturn : 1;
            if (news)
                announce_defeat(p);
        }
    }
}

void world_colours_turn(void)
{
    if (world_mode_active())
        track_defeats();
    if (world_mode_active() || table_on)
        refresh_table();
}

/** Test hook (KFX_NET_TESTSAY "#drop"): on this machine, can the local player drop a creature on its ally's floor (the
 *  hand's box is green there)? */
void world_colours_test_drop(void)
{
    const PlayerNumber coop_ally = find_coop_ally();
    const struct Thing *heartng = find_players_dungeon_heart(coop_ally);
    if ((coop_ally == PLAYER_NONE) || !thing_exists(heartng))
    {
        SYNCLOG("World co-op test (this machine): player %d has no ally's heart in sight (ally %d)", (int)my_player_number, (int)coop_ally);
        return;
    }
    const MapSlabCoord sx = subtile_slab(heartng->mappos.x.stl.num) - 3, sy = subtile_slab(heartng->mappos.y.stl.num);
    const struct Thing *held = get_first_thing_in_power_hand(get_my_player());
    SYNCLOG("World co-op test (this machine): player %d sees ally %d's floor: %d; with %s in the hand the box there is %s",
        (int)my_player_number, (int)coop_ally, (int)subtile_revealed(slab_subtile_center(sx), slab_subtile_center(sy), my_player_number),
        thing_is_creature(held) ? "a creature" : (thing_exists(held) ? "a thing" : "nothing"),
        can_drop_thing_here(slab_subtile_center(sx), slab_subtile_center(sy), my_player_number, 0) ? "green" : "red");
}

void world_colours_test_meet(PlayerNumber plyr_idx)
{
    if (plyr_idx >= 0 && plyr_idx < PLAYERS_COUNT && !test_order[plyr_idx])
        test_order[plyr_idx] = ++test_count;
    refresh_table();
}

/** Test hook (KFX_NET_TESTSAY "#grab"): the local player picks up its first imp. */
void world_colours_test_grab(void)
{
    const struct Dungeon *dungeon = get_players_num_dungeon(my_player_number);
    const struct Thing *imp = dungeon_invalid(dungeon) ? INVALID_THING : thing_get(dungeon->digger_list_start);
    if (!thing_exists(imp))
    {
        SYNCLOG("World co-op test (this machine): player %d has no imp to pick up", (int)my_player_number);
        return;
    }
    set_players_packet_action(get_my_player(), PckA_UsePwrHandPick, imp->index, 0, 0, 0);
    SYNCLOG("World co-op test (this machine): player %d picks up its imp %d", (int)my_player_number, (int)imp->index);
}

/* (2026-12-12, a joined game: "their dungeon aura is shown in the colours of join order", then "the claiming tile
   effect that is in the wrong color") effect elements that come one a keeper colour (a room's edge flames, an Imp's
   claiming and reinforcing sparkles, a new Imp's puff, the ball puffs, the Heart's twinkles and lightning) are made by
   the world's machine in their keeper's own colour; here they show in the colour this machine shows that keeper in,
   as its rooms' flags do. The colour comes from the element's own model (its place in its family). */
#define WC_FX_COLOURS 9

/** The element a colour's effect makes (an effect that makes a single kind), or TngEffElm_None. */
static ThingModel wc_effect_element(ThingModel effmodel)
{
    if (effmodel <= 0)
        return TngEffElm_None;
    const struct EffectConfigStats *est = get_effect_model_stats(effmodel);
    if ((est == NULL) || (est->kind_min <= 0) || (est->kind_min != est->kind_max))
        return TngEffElm_None;
    return est->kind_min;
}

/** Family f's element of colour c (TngEffElm_None: none). */
static ThingModel wc_family_element(int f, int c)
{
    switch (f)
    {
    case 0: return room_effect_elements[c];
    case 1: return birth_effect_element[c];
    case 2: return twinkle_eff_elements[c];
    case 3: return lightning_spangles[c];
    case 4: return wc_effect_element(imp_spangle_effects[c]);
    case 5: return wc_effect_element(ball_puff_effects[c]);
    default: return TngEffElm_None;
    }
}
#define WC_FX_FAMILIES 6

/* Elements are common enough that scanning all effect tables for every
 * particle in every render pass is expensive. Cache by model, never owner. */
static int wc_element_family(ThingModel model)
{
    if (model <= 0 || model >= EFFECTSELLEMENTS_TYPES_MAX) return -1;
    if (!effect_families[model])
    {
        effect_families[model] = -1;
        for (int f = 0; f < WC_FX_FAMILIES; ++f)
            for (int c = 0; c < WC_FX_COLOURS; ++c)
                if (model == wc_family_element(f,c))
                {
                    effect_families[model] = f+1;
                    return f;
                }
    }
    return effect_families[model] > 0 ? effect_families[model] - 1 : -1;
}

TbBool world_team_effect(const struct Thing *thing)
{
    if (thing->class_id == TCls_EffectElem)
        return wc_element_family(thing->model) >= 0;
    if (thing->class_id == TCls_Effect && thing->model > 0)
        for (int i = 0; i < WC_FX_COLOURS; ++i)
            if (thing->model == imp_spangle_effects[i] || thing->model == ball_puff_effects[i])
                return true;
    return false;
}

static unsigned short world_colour_effect_element_sprite(const struct Thing *thing)
{
    if (thing->owner == game.neutral_player_num || thing->owner >= PLAYERS_COUNT || thing->owner == PLAYER_GOOD)
        return thing->anim_sprite;
    const int family = wc_element_family(thing->model);
    if (family < 0) return thing->anim_sprite;
    const ThingModel to = wc_family_element(family,world_display_colour(thing->owner));
    if (to == TngEffElm_None || to == thing->model) return thing->anim_sprite;
    const struct EffectElementConfigStats *stats = get_effect_element_model_stats(to);
    return (stats && stats->sprite_idx) ? (unsigned short)get_td_animation_sprite(stats->sprite_idx) : thing->anim_sprite;
}

unsigned short world_display_thing_sprite(const struct Thing *thing)
{
    if (!table_on)
        return thing->anim_sprite;
    if (thing->class_id == TCls_EffectElem)
        return world_colour_effect_element_sprite(thing);
    if (thing->class_id != TCls_Object)
        return thing->anim_sprite;
    if (thing->owner >= PLAYERS_COUNT)
        return thing->anim_sprite;
    if (thing->model == ObjMdl_CTAEnsign)
    {
        /* The banner changes animation as it appears, waves and leaves. */
        const unsigned char source = get_player_color_idx(thing->owner);
        const unsigned char shown = world_display_colour(thing->owner);
        if (source >= COLOURS_COUNT || shown >= COLOURS_COUNT || source == shown)
            return thing->anim_sprite;
        const struct CallToArmsGraphics *from = &call_to_arms_graphics[source];
        const struct CallToArmsGraphics *to = &call_to_arms_graphics[shown];
        int anim = 0;
        if (thing->anim_sprite == get_td_animation_sprite(from->birth_anim_idx))
            anim = to->birth_anim_idx;
        else if (thing->anim_sprite == get_td_animation_sprite(from->alive_anim_idx))
            anim = to->alive_anim_idx;
        else if (thing->anim_sprite == get_td_animation_sprite(from->leave_anim_idx))
            anim = to->leave_anim_idx;
        return anim > 0 ? get_td_animation_sprite(anim) : thing->anim_sprite;
    }
    const ThingModel base = get_coloured_object_base_model(thing->model);
    if (base == 0)
        return thing->anim_sprite;
    const unsigned char shown = world_display_colour(thing->owner);
    if (shown >= COLOURS_COUNT)
        return thing->anim_sprite;
    const ThingModel model = get_coloured_object_model_for_colour(base, shown);
    if ((model <= 0) || (model == thing->model))
        return thing->anim_sprite;
    const struct ObjectConfigStats *objst = get_object_model_stats(model);
    return (objst->sprite_anim_idx != 0) ? get_td_animation_sprite(objst->sprite_anim_idx) : thing->anim_sprite;
}
