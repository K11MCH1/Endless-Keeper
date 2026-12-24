/******************************************************************************/
/** @file world_keepsake.c
 *     Endless Keeper: the Keepsakes gems (2026-12-14 the diamonds; 2026-12-15 grades, attributes, drops, the Inventory).
 * @par Purpose:
 *     The user, 2026-12-14: Diamonds will drop in the world for the "Keepsakes" milestone; they "appear in spellbook
 *     size, hovering above ground, rotating and shining", one version in each keeper team colour. The model, its
 *     texture and the shine were made with Meshy and Blender.
 *
 *     - Eight object kinds (levels/endless_cfgs/objects.cfg): KEEPSAKE_DIAMOND (clear: the heroes' white and
 *       neutral) and KEEPSAKE_DIAMOND_RED/_BLUE/_GREEN/_YELLOW/_PURPLE/_BLACK/_ORANGE, DECORATION, immobile.
 *       Their sprite (the spellbook's) is only drawn by the software renderer and keeps the pointer's pick.
 *     - OpenGL and Vulkan draw them as the 3D model fxdata/model_keepsake_diamond_<colour>.dat
 *       (engine_render.c: keepsake_diamond_draw) with the gem shine of the model shader (GLShaders.h, u_shine).
 *
 *     The user, 2026-12-15: the gems' colour is their grade (White I, Blue II, Green III, Yellow IV, Orange V, Red VI,
 *     Purple VII, Black Cursed); Grade I first. A White gem has one Combat stat (5-20 flat or 1-5%), 30% a second, and
 *     10% one passive (Lifesteal, attack speed, fire/electric/gas resistance, Armour-piercing, Knockback). In the first
 *     circle: a beaten raid or Siege 70% a gem, a heroes' heart one and 50% a second, a gold hoard's cave 70%, an enemy
 *     keeper 70% and 50% a second. Imps carry gems to the Treasury, into the keeper's Inventory (40 slots, struct Game
 *     world_keepsakes, saved as the extra "KSK1"); a keeper whose last Treasury is taken loses them all (to the taker,
 *     as far as its Inventory has room). Enemy keepers have the same.
 *     - A gem lying in the world is only its grade (its object kind): its attributes are rolled when it reaches an
 *       Inventory (a chunk freeze makes the object again with a new index: nothing else of it would last).
 *     - Equipping gems on creatures is not made yet: what a gem gives a creature (stats and passives, hooked in the
 *       game's sums) is nothing but with the test switch KFX_KEEPSAKE_EQUIP=1 (every creature of a human keeper wears
 *       all of its keeper's gems).
 *     - Test switches: KFX_KEEPSAKE_TEST=1 one diamond of each colour round each human keeper's Heart (turn 40);
 *       KFX_KEEPSAKE_GIVE=n n Grade I gems straight into each human keeper's Inventory (turn 50; n,2: Grade II).
 *
 *     The user, 2026-12-15 (Grade II): Blue gems drop the same way from the second circle on: one stat 25-40 flat or
 *     6-13%, 30% a second, 10% one of twelve passives (Grade I's seven, stronger, and Rupture, Displacement, Spell Power,
 *     Destruction, Hate), 3% a daily spell (Fireball 3 times a day, Speed twice). The second circle's tables: a beaten raid
 *     or Siege 70% a Grade II and 40% a Grade I; a heroes' heart a sure Grade II, 50% a second, else 50% a Grade I; a
 *     gold hoard's cave 70% a Grade II and 50% a Grade I; an enemy keeper 70% a Grade II, then 50% a second.
 *     Attunement: a creature wears gems in slots (levels 1-4 one, 5-9 two, 10-14 three, 15 on four), slotted from the
 *     Inventory through its creature window (world_creature_window.c, world_inventory.c's pick mode), never taken out
 *     again. A creature's gems are a set in struct Game world_keepsake_sets (its control's keepsake_set): frozen with its
 *     chunk (the record holds the set's number), held while a Monk may raise it, lost when it dies for good. Enemy
 *     keepers slot theirs too (world_keepsake_ai_slot). Hate's threat: world_intimidate.c (the hate list).
 */
/******************************************************************************/
#include "pre_inc.h"
#include "world_text.h"
#include "config_keeperfx.h"
#include "world_keepsake.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "bflib_planar.h"
#include "config_magic.h"
#include "config_objects.h"
#include "config_terrain.h"
#include "creature_control.h"
#include "creature_states.h"
#include "dungeon_data.h"
#include "engine_camera.h"
#include "map_columns.h"
#include "map_data.h"
#include "map_events.h"
#include "net_state.h"
#include "player_data.h"
#include "player_instances.h"
#include "room_data.h"
#include "room_list.h"
#include "slab_data.h"
#include "thing_creature.h"
#include "thing_data.h"
#include "thing_effects.h"
#include "thing_objects.h"
#include "thing_list.h"
#include "thing_stats.h"
#include "config_creature.h"
#include "creature_instances.h"
#include "game_merge.h"
#include "packets.h"
#include "game_legacy.h"
#include "world_circles.h"
#include "world_boss.h"
#include "world_daynight.h"
#include "world_intimidate.h"
#include "world_stream.h"
#include "post_inc.h"

static const char *const keepsake_suffix[8] = { "", "_RED", "_BLUE", "_GREEN", "_YELLOW", "_PURPLE", "_BLACK", "_ORANGE" };
static const char *const keepsake_stem[8] = {
    "keepsake_diamond_clear", "keepsake_diamond_red", "keepsake_diamond_blue", "keepsake_diamond_green",
    "keepsake_diamond_yellow", "keepsake_diamond_purple", "keepsake_diamond_black", "keepsake_diamond_orange" };

/* a grade's diamond colour (index: grade; 0 unused) and back */
static const int grade_colour[9] = { 0, 0, 2, 3, 4, 7, 1, 5, 6 };
static const int colour_grade[8] = { 1, 6, 2, 3, 4, 7, 8, 5 };
static const char *const grade_colour_names[9] = { "", "White", "Blue", "Green", "Yellow", "Orange", "Red", "Purple",
    "Black" };
static const char *const grade_names[9] = { "", "Grade I", "Grade II", "Grade III", "Grade IV", "Grade V", "Grade VI",
    "Grade VII", "Cursed" };
static const char *const stat_names[WksS_Count] = { "", "Health", "Strength", "Armour", "Defence", "Dexterity", "Luck" };
/* a gem's name: "<passive's word> <colour> Keepsake of <its first stat's word>" */
static const char *const stat_words[WksS_Count] = { "", "Vigour", "Might", "Warding", "Guarding", "Finesse", "Fortune" };
static const char *const passive_words[WksP_Count] = { "", "Thirsting", "Swift", "Emberproof", "Stormproof", "Fumeproof",
    "Piercing", "Thundering", "Rending", "Elusive", "Arcane", "Sundering", "Taunting" };
static const char *const spell_names[WksSp_Count] = { "", "Fireball", "Speed" };
static const int spell_casts[WksSp_Count] = { 0, 3, 2 };            /* the user: Fireball 3x a day, Speed 2x */
static const char *const spell_instances[WksSp_Count] = { "", "FIREBALL", "SPEED" };

#define WKS_EVENT_FOUND 0x4B534B46 /* "KSKF": the Information event: gems reached the Treasury */
#define WKS_EVENT_LOST 0x4B534B4C  /* "KSKL": the last Treasury was taken, the gems with it */
#define WKS_KNOCK_SLABS 2
#define WKS_TPS 20                    /* game turns a second */
#define WKS_RUPTURE_SECONDS 30
#define WKS_DISPLACE_PCT 20
#define WKS_SPELLPOWER_PCT 5
#define WKS_SUNDER_MAX 10             /* Destruction: stacks ... */
#define WKS_SUNDER_TURNS (20 * WKS_TPS) /* ... each gone after 20 seconds */
#define WKS_HATE_PCT 50
#define WKS_GEM_FIREBALL_DAMAGE 50
#define WKS_AI_EVERY 200              /* turns between an enemy keeper's slotting */

static uint64_t wks_mix(uint64_t x)
{
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31);
}

/** A roll 0..n-1 from a running hash. */
static int wks_roll(uint64_t *h, int n)
{
    *h = wks_mix(*h);
    return (n > 0) ? (int)((*h >> 16) % (uint64_t)n) : 0;
}

static TbBool wks_player_ok(PlayerNumber p)
{
    return (p >= 0) && (p < PLAYERS_MAX);
}

/******************************************************************************/
/* the diamonds (2026-12-14) */

/* each object kind's diamond colour, looked up once (-1 none; 0: not looked up yet; else colour + 1): the Imps' task
   lists ask it of every object */
#define WKS_MODEL_CACHE 1024
static int8_t wks_model_colour[WKS_MODEL_CACHE];

static int wks_model_colour_of(ThingModel model)
{
    const struct ObjectConfigStats *objst = get_object_model_stats(model);
    if ((objst == NULL) || (strncmp(objst->code_name, "KEEPSAKE_DIAMOND", 16) != 0))
        return -1;
    const char *rest = objst->code_name + 16;
    for (int i = 0; i < 8; i++)
        if (strcmp(rest, keepsake_suffix[i]) == 0)
            return i;
    return -1;
}

int world_keepsake_diamond_colour(const struct Thing *thing)
{
    if ((thing == NULL) || (thing->class_id != TCls_Object))
        return -1;
    if (thing->model >= WKS_MODEL_CACHE)
        return wks_model_colour_of(thing->model);
    int8_t *c = &wks_model_colour[thing->model];
    if (*c == 0)
    {
        const int k = wks_model_colour_of(thing->model);
        *c = (int8_t)((k < 0) ? -1 : k + 1);
    }
    return (*c < 0) ? -1 : *c - 1;
}

const char *world_keepsake_model_stem(int colour)
{
    return ((colour >= 0) && (colour < 8)) ? keepsake_stem[colour] : keepsake_stem[0];
}

double world_keepsake_hover(void)
{
    static double hover = -1.0;
    if (hover < 0.0)
    {
        const char *e = getenv("KFX_KEEPSAKE_HOVER");
        hover = (e != NULL) ? atof(e) : 170.0;
        if (hover < 0.0)
            hover = 0.0;
    }
    return hover;
}

void world_keepsake_glow_rgb(int colour, float c[3])
{
    /* the colour versions' bright ends (tools/make_colours.py), a little toward white; black glows a cold grey */
    static const float glow[8][3] = {
        { 0.85f, 0.92f, 1.00f }, { 1.00f, 0.35f, 0.30f }, { 0.40f, 0.62f, 1.00f }, { 0.40f, 0.95f, 0.48f },
        { 1.00f, 0.90f, 0.35f }, { 0.82f, 0.48f, 1.00f }, { 0.55f, 0.56f, 0.66f }, { 1.00f, 0.62f, 0.28f },
    };
    const int i = ((colour >= 0) && (colour < 8)) ? colour : 0;
    c[0] = glow[i][0];
    c[1] = glow[i][1];
    c[2] = glow[i][2];
}

/******************************************************************************/
/* grades */

int world_keepsake_grade_colour(int grade)
{
    return ((grade >= 1) && (grade <= WKS_GRADE_CURSED)) ? grade_colour[grade] : 0;
}

const char *world_keepsake_grade_colour_name(int grade)
{
    return ((grade >= 1) && (grade <= WKS_GRADE_CURSED)) ? grade_colour_names[grade] : "";
}

const char *world_keepsake_grade_name(int grade)
{
    return ((grade >= 1) && (grade <= WKS_GRADE_CURSED)) ? grade_names[grade] : "";
}

int world_keepsake_gem_grade(const struct Thing *thing)
{
    const int c = world_keepsake_diamond_colour(thing);
    return (c >= 0) ? colour_grade[c] : 0;
}

int world_keepsake_player_colour(PlayerNumber plyr_idx)
{
    /* get_player_color_idx: 0 red, 1 blue, 2 green, 3 yellow, 4 white, 5 purple, 6 black, 7 orange */
    static const int by_player_colour[8] = { 1, 2, 3, 4, 0, 5, 6, 7 };
    if (!wks_player_ok(plyr_idx) || (plyr_idx == game.neutral_player_num))
        return 0;
    const int c = (int)get_player_color_idx(plyr_idx);
    return ((c >= 0) && (c < 8)) ? by_player_colour[c] : 0;
}

static long models[9];
static TbBool models_looked = false;

long world_keepsake_object_model(int grade)
{
    if (!models_looked)
    {
        models_looked = true;
        for (int g = 1; g <= WKS_GRADE_CURSED; g++)
        {
            char name[COMMAND_WORD_LEN];
            snprintf(name, sizeof(name), "KEEPSAKE_DIAMOND%s", keepsake_suffix[grade_colour[g]]);
            models[g] = get_id(object_desc, name);
            if (models[g] <= 0)
            {
                WARNLOG("Keepsakes: no %s object (levels/endless_cfgs/objects.cfg): %s gems can't lie in the world", name,
                    grade_names[g]);
                models[g] = 0;
            }
        }
    }
    return ((grade >= 1) && (grade <= WKS_GRADE_CURSED)) ? models[grade] : 0;
}

/******************************************************************************/
/* a gem's attributes and words */

/** Rolls a gem's attributes: Grade I and Grade II as the user set them (2026-12-15); the grades above the second the
 *  second's until they have their own rules. (Grade I's rolls run as they did before Grade II: the same seed gives the
 *  same White gem.) */
static void wks_roll_gem(struct WorldKeepsakeGem *g, int grade, uint64_t seed)
{
    uint64_t h = wks_mix(seed ^ 0x4B53524FULL);
    const TbBool g2 = (grade >= 2) && (grade != WKS_GRADE_CURSED);
    g->grade = (uint8_t)grade;
    g->stat[0] = g->stat[1] = 0;
    g->val[0] = g->val[1] = 0;
    g->pct = 0;
    g->passive = 0;
    g->pval = 0;
    g->spell = 0;
    const int nstats = (wks_roll(&h, 100) < 30) ? 2 : 1;
    for (int k = 0; k < nstats; k++)
    {
        int s;
        do
            s = 1 + wks_roll(&h, WksS_Count - 1);
        while ((k > 0) && (s == g->stat[0]));
        g->stat[k] = (uint8_t)s;
        if (wks_roll(&h, 2) == 0)
            g->val[k] = (uint8_t)(g2 ? 25 + wks_roll(&h, 16) : 5 + wks_roll(&h, 16)); /* 25 to 40 / 5 to 20 flat */
        else
        {
            g->val[k] = (uint8_t)(g2 ? 6 + wks_roll(&h, 8) : 1 + wks_roll(&h, 5));    /* 6 to 13 / 1 to 5 percent */
            g->pct |= (uint8_t)(1u << k);
        }
    }
    if (wks_roll(&h, 100) < 10)
    {
        const int p = 1 + wks_roll(&h, g2 ? WksP_Count - 1 : WKSP_GRADE1_COUNT);
        g->passive = (uint8_t)p;
        switch (p)
        {
        case WksP_Lifesteal:    g->pval = (uint8_t)(g2 ? 15 + wks_roll(&h, 16) : 5 + wks_roll(&h, 6)); break; /* health a blow */
        case WksP_AttackSpeed:  g->pval = (uint8_t)(g2 ? 7 + wks_roll(&h, 6) : 1 + wks_roll(&h, 6)); break;  /* percent */
        case WksP_FireRes:
        case WksP_ElectricRes:
        case WksP_GasRes:       g->pval = (uint8_t)(g2 ? 25 + wks_roll(&h, 16) : 10 + wks_roll(&h, 11)); break; /* less damage */
        case WksP_ArmourPierce: g->pval = (uint8_t)(g2 ? 12 + wks_roll(&h, 6) : 5 + wks_roll(&h, 6)); break; /* Defence */
        case WksP_Knockback:    g->pval = WKS_KNOCK_SLABS; break;     /* 2 slabs */
        case WksP_Rupture:      g->pval = WKS_RUPTURE_SECONDS; break; /* slowed 30 seconds */
        case WksP_Displacement: g->pval = WKS_DISPLACE_PCT; break;    /* 20% miss it */
        case WksP_SpellPower:   g->pval = WKS_SPELLPOWER_PCT; break;  /* 5% more spell damage */
        case WksP_Destruction:  g->pval = 1; break;                   /* -1 Defence a stack */
        default:                g->pval = WKS_HATE_PCT; break;        /* Hate: 50% */
        }
    }
    if (g2 && (wks_roll(&h, 100) < 3))
        g->spell = (uint8_t)(1 + wks_roll(&h, WksSp_Count - 1)); /* 3%: Fireball or Speed */
}

const char *world_keepsake_spell_name(int spell)
{
    return ((spell > 0) && (spell < WksSp_Count)) ? spell_names[spell] : "";
}

int world_keepsake_spell_casts(int spell)
{
    return ((spell > 0) && (spell < WksSp_Count)) ? spell_casts[spell] : 0;
}

int world_keepsake_attr_count(const struct WorldKeepsakeGem *g)
{
    if ((g == NULL) || (g->id == 0))
        return 0;
    return (g->stat[0] != 0) + (g->stat[1] != 0) + (g->passive != 0) + (g->spell != 0);
}

void world_keepsake_name(const struct WorldKeepsakeGem *g, char *out, size_t len)
{
    if ((g == NULL) || (g->id == 0) || (len == 0))
    {
        if (len > 0)
            out[0] = '\0';
        return;
    }
    const char *colour = world_keepsake_grade_colour_name(g->grade);
    const char *pre = (g->passive < WksP_Count) ? passive_words[g->passive] : "";
    const char *of = (g->stat[0] < WksS_Count) ? stat_words[g->stat[0]] : "";
    const char *spell = world_keepsake_spell_name(g->spell);
    if (g->grade == WKS_GRADE_CURSED)
        colour = "Cursed";
    snprintf(out, len, "%s%s%s Keepsake%s%s%s%s", pre, (pre[0] != '\0') ? " " : "", colour, (of[0] != '\0') ? " of " : "", of,
        (spell[0] != '\0') ? " with " : "", spell);
}

void world_keepsake_display_name(const struct WorldKeepsakeGem *g, char *out, size_t len)
{
    if (!g || !g->id || install_info.lang_id == Lang_English)
    {
        world_keepsake_name(g, out, len);
        return;
    }
    /* Use independent terms so optional attributes do not require adjective agreement. */
    const char *colour = g->grade == WKS_GRADE_CURSED ? "Cursed" : world_keepsake_grade_colour_name(g->grade);
    const char *passive = g->passive < WksP_Count ? passive_words[g->passive] : "";
    const char *stat = g->stat[0] < WksS_Count ? stat_words[g->stat[0]] : "";
    const char *spell = world_keepsake_spell_name(g->spell);
    snprintf(out, len, "%s: %s%s%s%s%s%s%s", world_text("Keepsake"), world_text(colour),
        *passive ? " / " : "", world_text(passive), *stat ? " / " : "", world_text(stat),
        *spell ? " / " : "", world_text(spell));
}

int world_keepsake_lines(const struct WorldKeepsakeGem *g, char lines[][WKS_LINE_BYTES], int max)
{
    int n = 0;
    if ((g == NULL) || (g->id == 0))
        return 0;
    for (int k = 0; (k < 2) && (n < max); k++)
    {
        if ((g->stat[k] == 0) || (g->stat[k] >= WksS_Count))
            continue;
        if (g->pct & (1u << k))
            snprintf(lines[n++], WKS_LINE_BYTES, "+%d%% %s", (int)g->val[k], world_text(stat_names[g->stat[k]]));
        else
            snprintf(lines[n++], WKS_LINE_BYTES, "+%d %s", (int)g->val[k], world_text(stat_names[g->stat[k]]));
    }
    if ((g->passive != 0) && (n < max))
    {
        const int v = g->pval;
        switch (g->passive)
        {
        case WksP_Lifesteal:
            snprintf(lines[n++], WKS_LINE_BYTES, world_text("Lifesteal: steals %d health with each blow by hand"), v);
            break;
        case WksP_AttackSpeed:
            snprintf(lines[n++], WKS_LINE_BYTES, world_text("Attacks %d%% faster"), v);
            break;
        case WksP_FireRes:
            snprintf(lines[n++], WKS_LINE_BYTES, world_text("Fire resistance: %d less damage from fire and lava"), v);
            break;
        case WksP_ElectricRes:
            snprintf(lines[n++], WKS_LINE_BYTES, world_text("Electric resistance: %d less damage from lightning"), v);
            break;
        case WksP_GasRes:
            snprintf(lines[n++], WKS_LINE_BYTES, world_text("Gas resistance: %d less damage from gas"), v);
            break;
        case WksP_ArmourPierce:
            snprintf(lines[n++], WKS_LINE_BYTES, world_text("Armour-piercing: ignores %d of the target's Defence"), v);
            break;
        case WksP_Knockback:
            snprintf(lines[n++], WKS_LINE_BYTES, world_text("Knockback: a Luck strike throws the target back %d slabs"), v);
            break;
        case WksP_Rupture:
            snprintf(lines[n++], WKS_LINE_BYTES, world_text("Rupture: a Luck strike slows the target for %d s"), v);
            break;
        case WksP_Displacement:
            snprintf(lines[n++], WKS_LINE_BYTES, world_text("Displacement: enemies miss it %d%% of the time"), v);
            break;
        case WksP_SpellPower:
            snprintf(lines[n++], WKS_LINE_BYTES, world_text("Spell Power: its spells do %d%% more damage"), v);
            break;
        case WksP_Destruction:
            snprintf(lines[n++], WKS_LINE_BYTES, world_text("Destruction: -%d Defence a hit (stacks %d, %d s each)"), v, WKS_SUNDER_MAX,
                WKS_SUNDER_TURNS / WKS_TPS);
            break;
        case WksP_Hate:
            snprintf(lines[n++], WKS_LINE_BYTES, world_text("Hate: %d%% chance a blow by hand draws its target"), v);
            break;
        default:
            break;
        }
    }
    if ((g->spell == WksSp_Fireball) && (n < max))
        snprintf(lines[n++], WKS_LINE_BYTES, world_text("Fireball: %d damage, %d times a day"), WKS_GEM_FIREBALL_DAMAGE, spell_casts[WksSp_Fireball]);
    else if ((g->spell == WksSp_Speed) && (n < max))
        snprintf(lines[n++], WKS_LINE_BYTES, world_text("Speed: casts Speed, %d times a day"), spell_casts[WksSp_Speed]);
    return n;
}

/******************************************************************************/
/* the Inventory */

int world_keepsake_count(PlayerNumber plyr_idx)
{
    if (!wks_player_ok(plyr_idx))
        return 0;
    int n = 0;
    for (int i = 0; i < WKS_SLOTS; i++)
        n += (game.world_keepsakes[plyr_idx][i].id != 0) ? 1 : 0;
    return n;
}

/** Adds a gem whose attributes are known (a taken Inventory's): false when full. */
static TbBool wks_put(PlayerNumber p, const struct WorldKeepsakeGem *src)
{
    for (int i = 0; i < WKS_SLOTS; i++)
    {
        struct WorldKeepsakeGem *g = &game.world_keepsakes[p][i];
        if (g->id != 0)
            continue;
        *g = *src;
        g->id = ++game.world_keepsake_found[p];
        g->flags = (uint8_t)((g->flags & ~WKSF_Equipped) | WKSF_New);
        g->holder = 0;
        return true;
    }
    return false;
}

/** The Information event that tells the keeper gems reached its Treasury: one at a time (it counts the new gems). */
static void wks_notice(PlayerNumber p, int32_t mark)
{
    if (!wks_player_ok(p) || (p >= PLAYERS_COUNT) || !world_player_is_human(p))
        return;
    for (EventIndex e = 1; e < EVENTS_COUNT; e++)
    {
        const struct Event *ev = &game.event[e];
        if (((ev->flags & EvF_Exists) != 0) && (ev->kind == EvKind_Information) && (ev->owner == p) &&
            ((uint32_t)ev->target == (uint32_t)mark))
            return;
    }
    event_create_event(0, 0, EvKind_Information, p, mark);
}

void world_keepsake_roll(struct WorldKeepsakeGem *g, int grade, uint64_t seed)
{
    memset(g, 0, sizeof(*g));
    wks_roll_gem(g, grade, seed);
}

TbBool world_keepsake_add(PlayerNumber plyr_idx, int grade, uint64_t seed)
{
    if (!wks_player_ok(plyr_idx) || (grade < 1) || (grade > WKS_GRADE_CURSED))
        return false;
    struct WorldKeepsakeGem g;
    memset(&g, 0, sizeof(g));
    wks_roll_gem(&g, grade, seed);
    g.found_day = (uint16_t)min(65535L, max(0L, world_day_number()));
    if (!wks_put(plyr_idx, &g))
        return false;
    char name[64];
    g.id = 1; /* (a name for the log: the slot's copy has its own id) */
    world_keepsake_name(&g, name, sizeof(name));
    SYNCLOG("Keepsakes: keeper %d's Inventory gets a %s (%s; %d of %d slots)", (int)plyr_idx, name, grade_names[grade],
        world_keepsake_count(plyr_idx), WKS_SLOTS);
    return true;
}

TbBool world_keepsake_wanted(PlayerNumber plyr_idx)
{
    return world_mode_active() && (world_keepsake_count(plyr_idx) < WKS_SLOTS);
}

TbBool world_keepsake_room_item(const struct Thing *thing, unsigned long rrole)
{
    return ((rrole & RoRoF_GoldStorage) != 0) && (world_keepsake_gem_grade(thing) > 0);
}

unsigned long world_keepsake_storage_role(const struct Thing *thing)
{
    return (world_keepsake_gem_grade(thing) > 0) ? RoRoF_GoldStorage : RoRoF_PowersStorage;
}

TbBool world_keepsake_delivered(struct Thing *creatng, struct Thing *gem, struct Room *room)
{
    if (!thing_exists(gem) || room_is_invalid(room) || netstate_is_client()) /* mp: server */
        return false;
    const int grade = world_keepsake_gem_grade(gem);
    const PlayerNumber p = room->owner;
    if ((grade <= 0) || !wks_player_ok(p) || !room_role_matches(room->kind, RoRoF_GoldStorage))
        return false;
    (void)creatng;
    return world_keepsake_take(p, gem);
}

TbBool world_keepsake_take(PlayerNumber p, struct Thing *gem)
{
    if (!world_mode_active() || !wks_player_ok(p) || !thing_exists(gem) || netstate_is_client()) /* mp: server */
        return false;
    const int grade = world_keepsake_gem_grade(gem);
    if (grade <= 0)
        return false;
    const uint64_t seed = world_seed() ^ ((uint64_t)p << 56) ^ ((uint64_t)game.world_keepsake_found[p] << 24) ^
        (uint64_t)game.play_gameturn ^ ((uint64_t)gem->index << 40);
    if (!world_keepsake_add(p, grade, seed))
    {
        SYNCLOG("Keepsakes: keeper %d's Inventory is full: the %s gem stays on the ground", (int)p,
            grade_colour_names[grade]);
        return false;
    }
    struct Coord3d pos = gem->mappos;
    delete_thing_structure(gem, 0);
    create_effect(&pos, TngEff_ResearchComplete, p);
    wks_notice(p, WKS_EVENT_FOUND);
    return true;
}

void world_keepsake_room_taken(struct Room *room, PlayerNumber oldowner, PlayerNumber newowner)
{
    if (!world_mode_active() || room_is_invalid(room) || netstate_is_client() || !wks_player_ok(oldowner) || /* mp: server */
        (oldowner == game.neutral_player_num) || (oldowner == newowner) || !room_role_matches(room->kind, RoRoF_GoldStorage))
        return;
    if (player_has_room_of_role(oldowner, RoRoF_GoldStorage) || (world_keepsake_count(oldowner) == 0))
        return; /* (another Treasury still holds them) */
    /* the user, 2026-12-15: all of them, but for those on creatures (a creature's gems are its set: never in the
       Inventory) */
    int lost = 0, taken = 0;
    const TbBool taker = wks_player_ok(newowner) && (newowner != game.neutral_player_num);
    for (int i = 0; i < WKS_SLOTS; i++)
    {
        struct WorldKeepsakeGem *g = &game.world_keepsakes[oldowner][i];
        if (g->id == 0)
            continue;
        if (taker && wks_put(newowner, g))
            taken++;
        memset(g, 0, sizeof(*g));
        lost++;
    }
    SYNCLOG("Keepsakes: keeper %d's last Treasury taken by %d: %d gems lost, %d to the taker", (int)oldowner, (int)newowner,
        lost, taken);
    if (lost > 0)
        wks_notice(oldowner, WKS_EVENT_LOST);
    if (taken > 0)
        wks_notice(newowner, WKS_EVENT_FOUND);
}

static void wks_set_free(struct WorldKeepsakeSet *s);

void world_keepsake_seat_reset(PlayerNumber plyr_idx)
{
    if (!wks_player_ok(plyr_idx))
        return;
    memset(game.world_keepsakes[plyr_idx], 0, sizeof(game.world_keepsakes[plyr_idx]));
    /* its creatures frozen in chunks' records leave the records with the seat (world_stream.c): their sets too */
    for (int i = 0; i < WKS_SETS; i++)
    {
        struct WorldKeepsakeSet *s = &game.world_keepsake_sets[i];
        if (((s->flags & WKSS_Used) != 0) && ((s->flags & WKSS_Frozen) != 0) && (s->owner == (uint8_t)plyr_idx))
            wks_set_free(s);
    }
}

void world_keepsake_packet(PlayerNumber plyr_idx, uint32_t par1, uint32_t par2)
{
    if (!wks_player_ok(plyr_idx) || !world_mode_active())
        return;
    const int what = (int)(par2 >> 24);
    if (what == WksPk_Slot)
    {
        /* Attunement: the gem in Inventory slot (par2's low byte) into the creature's slot; the gem's id and the
           creature's creation turn must still be the ones the keeper picked */
        const int inv_slot = (int)(par2 & 0xFFu), cslot = (int)((par1 >> 16) & 0xFFu);
        struct Thing *creatng = thing_get((long)(par1 & 0xFFFFu));
        if ((inv_slot >= WKS_SLOTS) || !thing_is_creature(creatng) ||
            ((uint32_t)(creatng->creation_turn & 0xFF) != (par1 >> 24)) ||
            ((game.world_keepsakes[plyr_idx][inv_slot].id & 0xFFFFu) != ((par2 >> 8) & 0xFFFFu)) ||
            !world_keepsake_slot(plyr_idx, inv_slot, creatng, cslot, "its keeper's choice"))
            SYNCLOG("Keepsakes: keeper %d's slotting (Inventory slot %d, creature %u slot %d) is not done", (int)plyr_idx,
                inv_slot, (unsigned)(par1 & 0xFFFFu), cslot);
        return;
    }
    const uint64_t mask = (uint64_t)par1 | ((uint64_t)(par2 & 0xFFu) << 32);
    int n = 0;
    for (int i = 0; i < WKS_SLOTS; i++)
    {
        if ((mask & ((uint64_t)1 << i)) == 0)
            continue;
        struct WorldKeepsakeGem *g = &game.world_keepsakes[plyr_idx][i];
        if (g->id == 0)
            continue;
        if (what == WksPk_Destroy)
        {
            char name[64];
            world_keepsake_name(g, name, sizeof(name));
            SYNCLOG("Keepsakes: keeper %d destroys its %s (slot %d)", (int)plyr_idx, name, i);
            memset(g, 0, sizeof(*g));
            n++;
        } else if (what == WksPk_Seen)
            g->flags &= (uint8_t)~WKSF_New;
    }
    (void)n;
}

TbBool world_keepsake_event_text(const struct Event *event, char *out, size_t len)
{
    if ((event == NULL) || (event->kind != EvKind_Information) || !world_mode_active())
        return false;
    if ((uint32_t)event->target == (uint32_t)WKS_EVENT_FOUND)
    {
        int fresh = 0;
        const PlayerNumber p = event->owner;
        if (wks_player_ok(p))
            for (int i = 0; i < WKS_SLOTS; i++)
                fresh += ((game.world_keepsakes[p][i].id != 0) && (game.world_keepsakes[p][i].flags & WKSF_New)) ? 1 : 0;
        if (fresh > 1)
            snprintf(out, len, world_text("%d new Keepsakes lie in your Treasury. Point at a Treasury and click its gem to open the Inventory."), fresh);
        else
            snprintf(out, len, "%s", world_text("A Keepsake was brought to your Treasury. Point at a Treasury and click its gem to open the Inventory."));
        return true;
    }
    if ((uint32_t)event->target == (uint32_t)WKS_EVENT_LOST)
    {
        snprintf(out, len, "%s", world_text("Your last Treasury has fallen to the enemy, and the Keepsakes of your Inventory with it."));
        return true;
    }
    return false;
}

/******************************************************************************/
/* drops */

/* the test switch KFX_KEEPSAKE_CIRCLE=n: every drop counts as in circle n */
static int wks_test_circle(void)
{
    static int c = -1;
    if (c < 0)
    {
        const char *e = getenv("KFX_KEEPSAKE_CIRCLE");
        c = (e != NULL) ? max(0, min(9, atoi(e))) : 0;
    }
    return c;
}

int world_keepsake_circle_at(const struct Coord3d *pos)
{
    if (wks_test_circle() > 0)
        return wks_test_circle();
    if (pos == NULL)
        return 1;
    return max(1, world_circle_at_engine_slab(subtile_slab(pos->x.stl.num), subtile_slab(pos->y.stl.num)));
}

/** A raid's circle: the keeper's own (as the raids' strength counts it, world_daynight.c dn_circle): the farthest it has
 *  breached, or its Heart's. */
static int wks_raid_circle(PlayerNumber p)
{
    if (wks_test_circle() > 0)
        return wks_test_circle();
    int c = world_circles_breached(p);
    const struct Thing *heartng = find_players_dungeon_heart(p);
    if (thing_exists(heartng))
        c = max(c, world_keepsake_circle_at(&heartng->mappos));
    return max(1, c);
}

int world_keepsake_drop_table(int source, int circle, uint64_t seed, int grades[2])
{
    uint64_t h = wks_mix(seed ^ 0x4B534454ULL ^ ((uint64_t)source << 40));
    int n = 0;
    if (circle <= 1)
    {
        /* the first circle: Grade I only */
        switch (source)
        {
        case WksSrc_Wild:
        case WksSrc_Raid:
        case WksSrc_Cave:
            if (wks_roll(&h, 100) < (source == WksSrc_Wild ? 56 : 70))
                grades[n++] = 1;
            break;
        case WksSrc_HeroHeart:
            grades[n++] = 1;
            if (wks_roll(&h, 100) < 50)
                grades[n++] = 1;
            break;
        default: /* an enemy keeper */
            if (wks_roll(&h, 100) < 70)
            {
                grades[n++] = 1;
                if (wks_roll(&h, 100) < 50)
                    grades[n++] = 1;
            }
            break;
        }
        return n;
    }
    /* the second circle (and beyond, until their grades are made): Grade I and II */
    switch (source)
    {
    case WksSrc_Wild:
    case WksSrc_Raid:
        if (wks_roll(&h, 100) < (source == WksSrc_Wild ? 56 : 70))
            grades[n++] = 2;
        if (wks_roll(&h, 100) < (source == WksSrc_Wild ? 32 : 40))
            grades[n++] = 1;
        break;
    case WksSrc_Cave:
        if (wks_roll(&h, 100) < 70)
            grades[n++] = 2;
        if (wks_roll(&h, 100) < 50)
            grades[n++] = 1;
        break;
    case WksSrc_HeroHeart:
        grades[n++] = 2;
        if (wks_roll(&h, 100) < 50)
            grades[n++] = 2;
        else if (wks_roll(&h, 100) < 50)
            grades[n++] = 1; /* (the second failed: the same chance of a Grade I) */
        break;
    default: /* an enemy keeper */
        if (wks_roll(&h, 100) < 70)
        {
            grades[n++] = 2;
            if (wks_roll(&h, 100) < 50)
                grades[n++] = 2;
        }
        break;
    }
    return n;
}

struct Thing *world_keepsake_drop(int grade, const struct Coord3d *pos, const char *why)
{
    if (!world_mode_active() || netstate_is_client() || (pos == NULL)) /* mp: server */
        return INVALID_THING;
    const long model = world_keepsake_object_model(grade);
    if (model <= 0)
        return INVALID_THING;
    struct Coord3d at = *pos;
    at.z.val = 0;
    at.z.val = get_floor_height_at(&at);
    struct Thing *t = create_object(&at, (ThingModel)model, game.neutral_player_num, -1);
    SYNCLOG("Keepsakes: a %s gem (%s) lies at subtile (%d,%d): %s", grade_colour_names[grade], grade_names[grade],
        (int)at.x.stl.num, (int)at.y.stl.num, thing_is_invalid(t) ? "FAILED" : ((why != NULL) ? why : "dropped"));
    return t;
}

/* where the last raider of a raid on each keeper fell: its gem drops there (the Heart if that ground is gone) */
static struct Coord3d wks_fall[PLAYERS_MAX];
static GameTurn wks_fall_turn[PLAYERS_MAX];

void world_keepsake_raider_fell(PlayerNumber target, const struct Thing *thing)
{
    if (!wks_player_ok(target) || !thing_exists(thing))
        return;
    wks_fall[target] = thing->mappos;
    wks_fall_turn[target] = game.play_gameturn;
}

void world_keepsake_raid_over(PlayerNumber p, TbBool siege, int made, int killed, TbBool heart_fell)
{
    if (!world_mode_active() || netstate_is_client() || !wks_player_ok(p)) /* mp: server */
        return;
    const TbBool fell_seen = (wks_fall_turn[p] != 0);
    struct Coord3d pos = wks_fall[p];
    wks_fall_turn[p] = 0;
    if ((made <= 0) || (killed <= 0) || heart_fell)
        return;
    const int circle = wks_raid_circle(p);
    int grades[2];
    const int n = world_keepsake_drop_table(WksSrc_Raid, circle, world_seed() ^ ((uint64_t)p << 48) ^
        (uint64_t)game.play_gameturn ^ 0x4B535244ULL, grades);
    if (n == 0)
    {
        SYNCLOG("Keepsakes: the beaten %s on keeper %d (circle %d) drops no gem", siege ? "Siege" : "raid", (int)p, circle);
        return;
    }
    if (!fell_seen || !world_slab_loaded(subtile_slab(pos.x.stl.num), subtile_slab(pos.y.stl.num)))
    {
        const struct Thing *heart = get_player_soul_container(p);
        if (!thing_exists(heart))
            return;
        pos = heart->mappos;
        pos.x.val += COORD_PER_STL * 2;
    }
    for (int k = 0; k < n; k++)
    {
        struct Coord3d at = pos;
        at.y.val += (MapCoord)(k * COORD_PER_STL);
        world_keepsake_drop(grades[k], &at, siege ? "a beaten Siege's" : "a beaten raid's");
    }
}

void world_keepsake_heart_destroyed(const struct Thing *heartng)
{
    if (!world_mode_active() || netstate_is_client() || !thing_exists(heartng)) /* mp: server */
        return;
    const PlayerNumber victim = heartng->owner;
    int source;
    const char *why;
    if (victim == PLAYER_GOOD)
    {
        source = WksSrc_HeroHeart; /* a heroes' heart (an outpost's, a fortress's) */
        why = "a heroes' heart's";
    } else if (wks_player_ok(victim) && (victim < PLAYERS_COUNT) && world_player_is_keeper(victim) &&
        !world_player_is_human(victim))
    {
        source = WksSrc_KeeperHeart;
        why = "an enemy keeper's heart's";
    } else
        return;
    const int circle = world_keepsake_circle_at(&heartng->mappos);
    int grades[2];
    const int n = world_keepsake_drop_table(source, circle, world_seed() ^ ((uint64_t)heartng->index << 32) ^
        (uint64_t)game.play_gameturn ^ ((uint64_t)(uint8_t)victim << 56) ^ 0x4B534854ULL, grades);
    if (n == 0)
    {
        SYNCLOG("Keepsakes: %s heart (circle %d) drops no gem", why, circle);
        return;
    }
    struct Coord3d pos = heartng->mappos;
    pos.x.val -= COORD_PER_STL;
    for (int k = 0; k < n; k++)
    {
        world_keepsake_drop(grades[k], &pos, why);
        pos.x.val += 2 * COORD_PER_STL;
    }
}

int world_keepsake_cave_gems(uint64_t seed, int64_t wx, int64_t wy, int grades[2])
{
    const int circle = (wks_test_circle() > 0) ? wks_test_circle() : max(1, world_circle_at_world(wx, wy));
    return world_keepsake_drop_table(WksSrc_Cave, circle, seed ^ ((uint64_t)wx * 0x9E3779B97F4A7C15ULL) ^
        ((uint64_t)wy * 0xC2B2AE3D27D4EB4FULL) ^ 0x4B534356ULL, grades);
}

/******************************************************************************/
/* Attunement: the sets of gems creatures wear (2026-12-15) */

int world_keepsake_slots_for_level(int level)
{
    /* the user: "Level 1 to 5 creatures have 1 slot. Level 5 to 10 have 2 slots and so on. Increase slots per 5 levels
       till a max 4 slots." (a fifth level opens the next slot) */
    if (level < 1)
        level = 1;
    return min(WKS_WORN_SLOTS, 1 + level / 5);
}

int world_keepsake_creature_slots(const struct Thing *creatng)
{
    if (!thing_is_creature(creatng))
        return 0;
    const struct CreatureControl *cctrl = creature_control_get_from_thing(creatng);
    if (creature_control_invalid(cctrl))
        return 0;
    return world_keepsake_slots_for_level((int)cctrl->exp_level + 1);
}

static struct WorldKeepsakeSet *wks_set(uint16_t id)
{
    return ((id >= 1) && (id <= WKS_SETS)) ? &game.world_keepsake_sets[id - 1] : NULL;
}

static uint16_t wks_set_id(const struct WorldKeepsakeSet *s)
{
    return (uint16_t)(s - game.world_keepsake_sets + 1);
}

static struct WorldKeepsakeSet *wks_set_of_mut(const struct Thing *creatng)
{
    if ((creatng == NULL) || (creatng->class_id != TCls_Creature))
        return NULL;
    const struct CreatureControl *cctrl = creature_control_get_from_thing(creatng);
    if (creature_control_invalid(cctrl))
        return NULL;
    struct WorldKeepsakeSet *s = wks_set(cctrl->keepsake_set);
    if ((s == NULL) || ((s->flags & WKSS_Used) == 0) || (s->thing != creatng->index))
        return NULL;
    return s;
}

const struct WorldKeepsakeSet *world_keepsake_set_of(const struct Thing *creatng)
{
    return wks_set_of_mut(creatng);
}

static void wks_set_free(struct WorldKeepsakeSet *s)
{
    const uint16_t key = s->key;
    memset(s, 0, sizeof(*s));
    s->key = key; /* (counts on: a stale frozen record never fits the next creature's set) */
}

static int wks_set_gems(const struct WorldKeepsakeSet *s)
{
    int n = 0;
    for (int k = 0; k < WKS_WORN_SLOTS; k++)
        n += (s->gem[k].id != 0) ? 1 : 0;
    return n;
}

/** The creature's max health again (a Health gem changes it). */
static void wks_refresh_health(struct Thing *creatng)
{
    struct CreatureControl *cctrl = creature_control_get_from_thing(creatng);
    if (creature_control_invalid(cctrl))
        return;
    cctrl->max_health = calculate_correct_creature_max_health(creatng);
    if (creatng->health > cctrl->max_health)
        creatng->health = cctrl->max_health;
}

static void wks_attach(struct WorldKeepsakeSet *s, struct Thing *creatng)
{
    struct CreatureControl *cctrl = creature_control_get_from_thing(creatng);
    s->thing = creatng->index;
    s->born = (int32_t)creatng->creation_turn;
    s->owner = (uint8_t)creatng->owner;
    s->lent = 0; /* (a creature made again has its own abilities: the daily spells are lent again) */
    cctrl->keepsake_set = wks_set_id(s);
    wks_refresh_health(creatng);
}

TbBool world_keepsake_slot(PlayerNumber p, int inv_slot, struct Thing *creatng, int creature_slot, const char *who)
{
    if (!world_mode_active() || netstate_is_client() || !wks_player_ok(p) || (inv_slot < 0) || (inv_slot >= WKS_SLOTS)) /* mp: server */
        return false;
    if (!thing_is_creature(creatng) || (creatng->owner != p) || (creatng->health <= 0) || creature_is_dying(creatng))
        return false;
    struct CreatureControl *cctrl = creature_control_get_from_thing(creatng);
    if (creature_control_invalid(cctrl) || (creature_slot < 0) || (creature_slot >= world_keepsake_creature_slots(creatng)))
        return false;
    struct WorldKeepsakeGem *g = &game.world_keepsakes[p][inv_slot];
    if (g->id == 0)
        return false;
    struct WorldKeepsakeSet *s = wks_set_of_mut(creatng);
    if ((s != NULL) && (s->gem[creature_slot].id != 0))
        return false; /* (a slotted gem is never taken out: the slot is full) */
    if (s == NULL)
    {
        for (int i = 0; i < WKS_SETS; i++)
            if (game.world_keepsake_sets[i].flags == 0)
            {
                s = &game.world_keepsake_sets[i];
                break;
            }
        if (s == NULL)
        {
            WARNLOG("Keepsakes: no free set for a creature's gems (%d sets)", WKS_SETS);
            return false;
        }
        wks_set_free(s);
        s->key = (uint16_t)(s->key + 1);
        if (s->key == 0)
            s->key = 1;
        s->flags = WKSS_Used;
    }
    char name[80];
    world_keepsake_name(g, name, sizeof(name));
    s->gem[creature_slot] = *g;
    s->gem[creature_slot].flags = 0;
    s->gem[creature_slot].holder = 0;
    s->uses[creature_slot] = 0;
    s->use_day[creature_slot] = 0;
    memset(g, 0, sizeof(*g));
    wks_attach(s, creatng);
    SYNCLOG("Keepsakes: keeper %d slots its %s in %s index %d (level %d), slot %d of %d (%s)", (int)p, name,
        thing_model_name(creatng), (int)creatng->index, (int)cctrl->exp_level + 1, creature_slot + 1,
        world_keepsake_creature_slots(creatng), (who != NULL) ? who : "");
    return true;
}

void world_keepsake_send_slot(int inv_slot, const struct Thing *creatng, int creature_slot)
{
    struct PlayerInfo *player = get_my_player();
    if (!thing_is_creature(creatng) || (inv_slot < 0) || (inv_slot >= WKS_SLOTS) || (creature_slot < 0) ||
        (creature_slot >= WKS_WORN_SLOTS) || !wks_player_ok(player->id_number))
        return;
    const struct WorldKeepsakeGem *g = &game.world_keepsakes[player->id_number][inv_slot];
    const uint32_t par1 = (uint32_t)creatng->index | ((uint32_t)creature_slot << 16) |
        ((uint32_t)(creatng->creation_turn & 0xFF) << 24);
    const uint32_t par2 = (uint32_t)inv_slot | ((g->id & 0xFFFFu) << 8) | ((uint32_t)WksPk_Slot << 24);
    set_players_packet_action(player, PckA_WorldKeepsake, par1, par2, 0, 0);
}

/** The worth of a gem to an enemy keeper: its grade first, then its attributes. */
static int wks_gem_worth(const struct WorldKeepsakeGem *g)
{
    return (g->grade == WKS_GRADE_CURSED) ? 0 : g->grade * 16 + world_keepsake_attr_count(g);
}

TbBool world_keepsake_ai_slot(PlayerNumber p)
{
    if (!world_mode_active() || netstate_is_client() || !wks_player_ok(p) || (p >= PLAYERS_COUNT)) /* mp: server */
        return false;
    int best_gem = -1;
    for (int i = 0; i < WKS_SLOTS; i++)
    {
        const struct WorldKeepsakeGem *g = &game.world_keepsakes[p][i];
        if ((g->id != 0) && (g->grade != WKS_GRADE_CURSED) &&
            ((best_gem < 0) || (wks_gem_worth(g) > wks_gem_worth(&game.world_keepsakes[p][best_gem]))))
            best_gem = i;
    }
    if (best_gem < 0)
        return false;
    /* its strongest creature with a free slot (never an Imp, a prisoner or one on the rack) */
    struct Dungeon *dungeon = get_players_num_dungeon(p);
    if (dungeon_invalid(dungeon))
        return false;
    struct Thing *best = NULL;
    int best_slot = -1, best_level = -1;
    long i = dungeon->creatr_list_start;
    for (long n = 0; (i > 0) && (n < CREATURES_COUNT); n++)
    {
        struct Thing *t = thing_get(i);
        if (thing_is_invalid(t))
            break;
        struct CreatureControl *c = creature_control_get_from_thing(t);
        if (creature_control_invalid(c))
            break;
        i = c->players_next_creature_idx;
        if (thing_is_creature_digger(t) || creature_is_dying(t) || creature_is_kept_in_custody(t) || (t->health <= 0))
            continue;
        const int slots = world_keepsake_creature_slots(t);
        const struct WorldKeepsakeSet *s = wks_set_of_mut(t);
        int free_slot = -1;
        for (int k = 0; k < slots; k++)
            if ((s == NULL) || (s->gem[k].id == 0))
            {
                free_slot = k;
                break;
            }
        if ((free_slot >= 0) && ((int)c->exp_level > best_level))
        {
            best = t;
            best_slot = free_slot;
            best_level = c->exp_level;
        }
    }
    if (best == NULL)
        return false;
    return world_keepsake_slot(p, best_gem, best, best_slot, "an enemy keeper's choice");
}

void world_keepsake_on_delete(struct CreatureControl *cctrl)
{
    if ((cctrl == NULL) || (cctrl->keepsake_set == 0))
        return;
    struct WorldKeepsakeSet *s = wks_set(cctrl->keepsake_set);
    cctrl->keepsake_set = 0;
    if ((s == NULL) || ((s->flags & WKSS_Used) == 0) || netstate_is_client()) /* mp: server */
        return;
    if ((s->flags & (WKSS_Frozen | WKSS_Held)) != 0)
    {
        s->thing = 0; /* (its chunk's record, or the Monk's, has it) */
        return;
    }
    SYNCLOG("Keepsakes: %d gems are lost with their creature (keeper %d's)", wks_set_gems(s), (int)s->owner);
    wks_set_free(s);
}

uint32_t world_keepsake_freeze(const struct Thing *creatng)
{
    struct WorldKeepsakeSet *s = wks_set_of_mut(creatng);
    if (s == NULL)
        return 0;
    s->flags |= WKSS_Frozen; /* its creature is deleted next (or lives on: world_keepsake_turn clears this) */
    s->owner = (uint8_t)creatng->owner;
    return (uint32_t)wks_set_id(s) | ((uint32_t)s->key << 16);
}

void world_keepsake_thaw(struct Thing *creatng, uint32_t frozen)
{
    if ((frozen == 0) || !thing_is_creature(creatng) || netstate_is_client()) /* mp: server */
        return;
    struct WorldKeepsakeSet *s = wks_set((uint16_t)(frozen & 0xFFFFu));
    if ((s == NULL) || ((s->flags & (WKSS_Used | WKSS_Frozen)) != (WKSS_Used | WKSS_Frozen)) ||
        (s->key != (uint16_t)(frozen >> 16)))
    {
        WARNLOG("Keepsakes: %s index %d thawed with set %u, which isn't its any more: its gems are gone",
            thing_model_name(creatng), (int)creatng->index, (unsigned)(frozen & 0xFFFFu));
        return;
    }
    s->flags &= ~WKSS_Frozen;
    wks_attach(s, creatng);
}

uint16_t world_keepsake_hold(struct Thing *creatng)
{
    struct WorldKeepsakeSet *s = wks_set_of_mut(creatng);
    if ((s == NULL) || netstate_is_client()) /* mp: server */
        return 0;
    s->flags |= WKSS_Held;
    return wks_set_id(s);
}

void world_keepsake_raised(struct Thing *creatng, uint16_t set_id)
{
    struct WorldKeepsakeSet *s = wks_set(set_id);
    if ((s == NULL) || ((s->flags & WKSS_Held) == 0))
        return;
    s->flags &= ~WKSS_Held;
    if (!thing_is_creature(creatng))
    {
        wks_set_free(s);
        return;
    }
    wks_attach(s, creatng);
    SYNCLOG("Keepsakes: risen %s index %d wears its %d gems again", thing_model_name(creatng), (int)creatng->index,
        wks_set_gems(s));
}

void world_keepsake_release(uint16_t set_id)
{
    struct WorldKeepsakeSet *s = wks_set(set_id);
    if ((s == NULL) || ((s->flags & WKSS_Held) == 0))
        return;
    SYNCLOG("Keepsakes: %d gems are lost with their creature (keeper %d's; no Monk raised it)", wks_set_gems(s), (int)s->owner);
    wks_set_free(s);
}

void world_keepsake_move(struct Thing *from, struct Thing *to)
{
    /* (audit 2026-12-16 RUL-2: a grown-up creature lost its worn gems; the user's rule: worn gems are lost only on
       death. Every gem goes, also past a smaller creature's open slots: a slotted gem is never taken out.) */
    if (!world_mode_active() || netstate_is_client() || !thing_is_creature(from) || !thing_is_creature(to)) /* mp: server */
        return;
    struct CreatureControl *fctrl = creature_control_get_from_thing(from);
    struct CreatureControl *tctrl = creature_control_get_from_thing(to);
    if (creature_control_invalid(fctrl) || creature_control_invalid(tctrl) || (fctrl->keepsake_set == 0))
        return;
    struct WorldKeepsakeSet *s = wks_set(fctrl->keepsake_set);
    fctrl->keepsake_set = 0; /* (the old creature's deletion leaves the set be) */
    if ((s == NULL) || ((s->flags & WKSS_Used) == 0))
        return;
    world_keepsake_on_delete(tctrl); /* (a set the new creature had: none, it is new) */
    wks_attach(s, to);
    SYNCLOG("Keepsakes: %s index %d is made again as %s index %d and wears its %d gems", thing_model_name(from), (int)from->index,
        thing_model_name(to), (int)to->index, wks_set_gems(s));
}

/** The world day the daily spells count by (the rule tests set it). */
static long wks_day_override = -1;

void world_keepsake_test_day(long day)
{
    wks_day_override = day;
}

static long wks_today(void)
{
    return (wks_day_override >= 0) ? wks_day_override : world_day_number();
}

int world_keepsake_spell_left(const struct WorldKeepsakeSet *set, int spell)
{
    if ((set == NULL) || (spell <= 0) || (spell >= WksSp_Count))
        return 0;
    const uint16_t today = (uint16_t)wks_today();
    int left = 0;
    for (int k = 0; k < WKS_WORN_SLOTS; k++)
        if ((set->gem[k].id != 0) && (set->gem[k].spell == spell))
            left += spell_casts[spell] - ((set->use_day[k] == today) ? set->uses[k] : 0);
    return max(0, left);
}

/******************************************************************************/
/* what gems give a creature */

static int wks_equip_test(void)
{
    static int on = -1;
    if (on < 0)
    {
        const char *e = getenv("KFX_KEEPSAKE_EQUIP");
        on = ((e != NULL) && (atoi(e) > 0)) ? 1 : 0;
    }
    return on;
}

/** The gems a creature wears: its set's (and with the test switch all of its human keeper's Inventory). */
static int wks_worn(const struct Thing *creatng, const struct WorldKeepsakeGem **out, int max)
{
    if ((creatng == NULL) || (creatng->class_id != TCls_Creature) || !world_mode_active())
        return 0;
    int n = 0;
    const struct WorldKeepsakeSet *s = wks_set_of_mut(creatng);
    if (s != NULL)
        for (int k = 0; (k < WKS_WORN_SLOTS) && (n < max); k++)
            if (s->gem[k].id != 0)
                out[n++] = &s->gem[k];
    if (wks_equip_test() && wks_player_ok(creatng->owner) && (creatng->owner < PLAYERS_COUNT) &&
        world_player_is_human(creatng->owner))
        for (int i = 0; (i < WKS_SLOTS) && (n < max); i++)
            if (game.world_keepsakes[creatng->owner][i].id != 0)
                out[n++] = &game.world_keepsakes[creatng->owner][i];
    return n;
}

/* Destruction's stacks on creatures (the world's machine; a few seconds' state, not saved) */
#define WKS_SUNDER 256
struct WksSunder {
    ThingIndex idx;
    int32_t born;
    GameTurn until[WKS_SUNDER_MAX];
};
static struct WksSunder wks_sunder[WKS_SUNDER];
static uint16_t wks_sunder_at[THINGS_COUNT]; /* by thing index: its entry + 1 */
static int wks_sunder_live;

int world_keepsake_sunder_stacks(const struct Thing *creatng)
{
    if ((wks_sunder_live == 0) || (creatng == NULL) || (creatng->index <= 0) || (creatng->index >= THINGS_COUNT))
        return 0;
    const int e = (int)wks_sunder_at[creatng->index] - 1;
    if ((e < 0) || (wks_sunder[e].idx != creatng->index) || (wks_sunder[e].born != (int32_t)creatng->creation_turn))
        return 0;
    int n = 0;
    for (int k = 0; k < WKS_SUNDER_MAX; k++)
        n += (wks_sunder[e].until[k] > game.play_gameturn) ? 1 : 0;
    return n;
}

static void wks_sunder_add(struct Thing *trgtng, int stacks)
{
    if ((trgtng->index <= 0) || (trgtng->index >= THINGS_COUNT) || (stacks <= 0))
        return;
    int e = (int)wks_sunder_at[trgtng->index] - 1;
    if ((e < 0) || (wks_sunder[e].idx != trgtng->index) || (wks_sunder[e].born != (int32_t)trgtng->creation_turn))
    {
        /* a free entry: one whose stacks are all gone */
        e = -1;
        for (int i = 0; (i < WKS_SUNDER) && (e < 0); i++)
        {
            GameTurn last = 0;
            for (int k = 0; k < WKS_SUNDER_MAX; k++)
                last = max(last, wks_sunder[i].until[k]);
            if (last <= game.play_gameturn)
                e = i;
        }
        if (e < 0)
            return;
        memset(&wks_sunder[e], 0, sizeof(wks_sunder[e]));
        wks_sunder[e].idx = trgtng->index;
        wks_sunder[e].born = (int32_t)trgtng->creation_turn;
        wks_sunder_at[trgtng->index] = (uint16_t)(e + 1);
        wks_sunder_live = 1;
    }
    for (int s = 0; s < stacks; s++)
    {
        /* a new stack, or the one nearest its end begins again (at ten) */
        int k_min = 0;
        for (int k = 1; k < WKS_SUNDER_MAX; k++)
            if (wks_sunder[e].until[k] < wks_sunder[e].until[k_min])
                k_min = k;
        wks_sunder[e].until[k_min] = game.play_gameturn + WKS_SUNDER_TURNS;
    }
}

long world_keepsake_stat(const struct Thing *creatng, int stat, long value)
{
    if ((stat == WksS_Defence) && (wks_sunder_live != 0))
        value = max(0L, value - world_keepsake_sunder_stacks(creatng)); /* Destruction's stacks on it */
    const struct WorldKeepsakeGem *worn[WKS_SLOTS + WKS_WORN_SLOTS];
    const int n = wks_worn(creatng, worn, WKS_SLOTS + WKS_WORN_SLOTS);
    if (n == 0)
        return value;
    long flat = 0, pct = 0;
    for (int i = 0; i < n; i++)
        for (int k = 0; k < 2; k++)
            if (worn[i]->stat[k] == stat)
            {
                if (worn[i]->pct & (1u << k))
                    pct += worn[i]->val[k];
                else
                    flat += worn[i]->val[k];
            }
    return value + flat + value * pct / 100;
}

int world_keepsake_passive(const struct Thing *creatng, int passive)
{
    const struct WorldKeepsakeGem *worn[WKS_SLOTS + WKS_WORN_SLOTS];
    const int n = wks_worn(creatng, worn, WKS_SLOTS + WKS_WORN_SLOTS);
    int v = 0;
    for (int i = 0; i < n; i++)
        if (worn[i]->passive == passive)
        {
            /* chances and set effects: the best counts (two Displacements don't make 40%); amounts add up */
            const TbBool best_only = (passive == WksP_Knockback) || (passive == WksP_Rupture) ||
                (passive == WksP_Displacement) || (passive == WksP_Hate) || (passive == WksP_SpellPower);
            v = best_only ? max(v, (int)worn[i]->pval) : v + worn[i]->pval;
        }
    return v;
}

void world_keepsake_reset_time(const struct Thing *creatng, int32_t *ritime)
{
    const int pct = world_keepsake_passive(creatng, WksP_AttackSpeed);
    if ((pct <= 0) || (*ritime <= 1))
        return;
    *ritime = (int32_t)max(1L, (long)*ritime * 100L / (100L + pct));
}

/** Which resistance a shot's damage meets (its code name: the game's flags don't tell fire from the rest). */
static int wks_shot_kind(const char *code)
{
    if (code == NULL)
        return 0;
    if (strstr(code, "LIGHTNING") != NULL)
        return WksP_ElectricRes;
    if ((strstr(code, "POISON") != NULL) || (strstr(code, "GAS") != NULL))
        return WksP_GasRes;
    if ((strstr(code, "FIRE") != NULL) || (strstr(code, "FLAME") != NULL) || (strstr(code, "METEOR") != NULL) ||
        (strstr(code, "LAVA") != NULL))
        return WksP_FireRes;
    return 0;
}

long world_keepsake_resist(const struct Thing *trgtng, int passive, long damage)
{
    if ((damage <= 0) || (passive == 0) || (trgtng == NULL) || (trgtng->class_id != TCls_Creature))
        return damage;
    if (passive == WksP_ElectricRes && creature_is_immune_to_spell_effect(trgtng, CSAfF_Electricity))
        return 0;
    const int r = world_keepsake_passive(trgtng, passive);
    if (r <= 0)
        return damage;
    return max(1L, damage - r); /* (a blow still lands: at least 1) */
}

long world_keepsake_resist_shot(const struct Thing *trgtng, long shot_model, long damage)
{
    if ((damage <= 0) || (trgtng == NULL) || (trgtng->class_id != TCls_Creature))
        return damage;
    const struct ShotConfigStats *shotst = get_shot_model_stats((ThingModel)shot_model);
    return (shotst != NULL) ? world_keepsake_resist(trgtng, wks_shot_kind(shotst->code_name), damage) : damage;
}

long world_keepsake_resist_named(const struct Thing *trgtng, const char *code_name, long damage)
{
    if ((damage <= 0) || (trgtng == NULL) || (trgtng->class_id != TCls_Creature))
        return damage;
    return world_keepsake_resist(trgtng, wks_shot_kind(code_name), damage);
}

long world_keepsake_target_defence(const struct Thing *shooter, long defence)
{
    const int pierce = world_keepsake_passive(shooter, WksP_ArmourPierce);
    return (pierce > 0) ? max(0L, defence - pierce) : defence;
}

/* the creatures whose last blow by hand was a luck strike (calculate_melee_damage, then the blow lands) */
#define WKS_LUCKY 16
static struct { ThingIndex idx; GameTurn turn; } wks_lucky[WKS_LUCKY];

void world_keepsake_luck_strike(const struct Thing *creatng, TbBool lucky)
{
    if ((creatng == NULL) || ((world_keepsake_passive(creatng, WksP_Knockback) <= 0) &&
        (world_keepsake_passive(creatng, WksP_Rupture) <= 0)))
        return;
    int free_i = -1;
    for (int i = 0; i < WKS_LUCKY; i++)
    {
        if (wks_lucky[i].idx == creatng->index)
        {
            if (lucky)
                wks_lucky[i].turn = game.play_gameturn;
            else
                wks_lucky[i].idx = 0;
            return;
        }
        if ((free_i < 0) && ((wks_lucky[i].idx == 0) || (wks_lucky[i].turn + 64 < game.play_gameturn)))
            free_i = i;
    }
    if (lucky && (free_i >= 0))
    {
        wks_lucky[free_i].idx = creatng->index;
        wks_lucky[free_i].turn = game.play_gameturn;
    }
}

static TbBool wks_was_lucky(const struct Thing *creatng)
{
    for (int i = 0; i < WKS_LUCKY; i++)
        if ((wks_lucky[i].idx == creatng->index) && (wks_lucky[i].turn + 64 >= game.play_gameturn))
        {
            wks_lucky[i].idx = 0;
            return true;
        }
    return false;
}

/** Rupture: the target slowed for its seconds (the Slow spell, its time set to the gem's). */
static void wks_rupture(struct Thing *shooter, struct Thing *trgtng, int seconds)
{
    static long slow = -2;
    if (slow == -2)
        slow = get_id(spell_desc, "SPELL_SLOW");
    if (slow <= 0)
        return;
    const struct CreatureControl *scctrl = creature_control_get_from_thing(shooter);
    apply_spell_effect_to_thing(trgtng, (SpellKind)slow, creature_control_invalid(scctrl) ? 0 : scctrl->exp_level,
        shooter->owner);
    struct CreatureControl *tcctrl = creature_control_get_from_thing(trgtng);
    if (creature_control_invalid(tcctrl))
        return;
    for (int i = 0; i < CREATURE_MAX_SPELLS_CASTED_AT; i++)
        if (tcctrl->casted_spells[i].spkind == (SpellKind)slow)
            tcctrl->casted_spells[i].duration = (GameTurnDelta)(seconds * WKS_TPS);
}

void world_keepsake_melee_hit(struct Thing *shooter, struct Thing *trgtng, long damage_done)
{
    if (!world_mode_active() || !thing_exists(shooter) || (shooter->class_id != TCls_Creature) || !thing_exists(trgtng))
        return;
    const int steal = world_keepsake_passive(shooter, WksP_Lifesteal);
    if ((steal > 0) && (damage_done > 0) && (shooter->health > 0))
    {
        const struct CreatureControl *cctrl = creature_control_get_from_thing(shooter);
        const long gain = min((long)steal, damage_done);
        if (!creature_control_invalid(cctrl))
            shooter->health = (HitPoints)min((long)cctrl->max_health, (long)shooter->health + gain);
    }
    const int knock = world_keepsake_passive(shooter, WksP_Knockback);
    const int rupture = world_keepsake_passive(shooter, WksP_Rupture);
    const TbBool lucky = ((knock > 0) || (rupture > 0)) && wks_was_lucky(shooter);
    if ((knock > 0) && lucky && !world_boss_resists_flinch(trgtng) && (trgtng->class_id == TCls_Creature) && (trgtng->health > 0))
    {
        /* as the World Boss's Cleave throws back (world_boss.c wb_throw_back: five thirds of the sliding's push) */
        const long dist = (long)knock * STL_PER_SLB * COORD_PER_STL;
        const TbBool in_air = (trgtng->mappos.z.val > trgtng->floor_height);
        const long inertia = max(1L, (long)(in_air ? trgtng->inertia_air : trgtng->inertia_floor));
        const long speed = max(1L, dist * inertia * 5 / (256 * 3));
        const long angle = get_angle_xy_to(&shooter->mappos, &trgtng->mappos);
        trgtng->veloc_push_add.x.val += distance_with_angle_to_coord_x(speed, angle);
        trgtng->veloc_push_add.y.val += distance_with_angle_to_coord_y(speed, angle);
        trgtng->state_flags |= TF1_PushAdd;
        trgtng->pushed_by_player = shooter->owner;
        trgtng->last_turn_pushed = game.play_gameturn;
    }
    if ((rupture > 0) && lucky && (trgtng->class_id == TCls_Creature) && (trgtng->health > 0))
        wks_rupture(shooter, trgtng, rupture);
    if ((trgtng->class_id != TCls_Creature) || (trgtng->health <= 0) || !players_are_enemies(shooter->owner, trgtng->owner))
        return;
    const int sunder = world_keepsake_passive(shooter, WksP_Destruction);
    if ((sunder > 0) && (damage_done > 0))
        wks_sunder_add(trgtng, sunder);
    const int hate = world_keepsake_passive(shooter, WksP_Hate);
    if ((hate > 0) && ((int)THING_RANDOM(shooter, 100) < hate))
        world_intimidate_hate(trgtng, shooter); /* Hate: the blow draws the enemy onto it */
}

void world_keepsake_shot_hit(struct Thing *shooter, struct Thing *trgtng, long damage_done)
{
    if (!world_mode_active() || !thing_exists(shooter) || (shooter->class_id != TCls_Creature) || !thing_exists(trgtng) ||
        (trgtng->class_id != TCls_Creature) || (trgtng->health <= 0) || (damage_done <= 0) ||
        !players_are_enemies(shooter->owner, trgtng->owner))
        return;
    const int sunder = world_keepsake_passive(shooter, WksP_Destruction);
    if (sunder > 0)
        wks_sunder_add(trgtng, sunder);
}

TbBool world_keepsake_dodges(struct Thing *trgtng, const struct Thing *shooter)
{
    if (!world_mode_active() || (trgtng == NULL) || (trgtng->class_id != TCls_Creature) || !thing_exists(shooter) ||
        (shooter->class_id != TCls_Creature) || !players_are_enemies(shooter->owner, trgtng->owner))
        return false;
    const int pct = world_keepsake_passive(trgtng, WksP_Displacement);
    return (pct > 0) && ((int)THING_RANDOM(trgtng, 100) < pct);
}

/** A daily spell's ability (its instance; 0: none in the config). */
static long wks_spell_instance(int spell)
{
    static long inst[WksSp_Count] = { 0, -2, -2 };
    if ((spell <= 0) || (spell >= WksSp_Count))
        return 0;
    if (inst[spell] == -2)
    {
        inst[spell] = get_id(instance_desc, spell_instances[spell]);
        if ((inst[spell] <= 0) || (inst[spell] >= INSTANCE_TYPES_MAX))
            inst[spell] = 0;
    }
    return inst[spell];
}

long world_keepsake_shot_damage(const struct Thing *firing, long shot_model, long damage)
{
    if (!world_mode_active() || (firing == NULL) || (firing->class_id != TCls_Creature))
        return damage;
    const struct WorldKeepsakeSet *s = wks_set_of_mut(firing);
    if ((s != NULL) && ((s->lent & (1u << WksSp_Fireball)) != 0))
    {
        /* the gem's Fireball: 50 damage */
        const long inst = wks_spell_instance(WksSp_Fireball);
        if ((inst > 0) && (creature_instance_info_get(inst)->func_params[0] == shot_model))
            damage = WKS_GEM_FIREBALL_DAMAGE;
    }
    const int power = world_keepsake_passive(firing, WksP_SpellPower);
    if (power > 0 && damage > 0 && world_is_spell_shot((ThingModel)shot_model))
        damage += max(1L, damage * power / 100);
    return damage;
}

void world_keepsake_instance_used(struct Thing *creatng, long inst_idx)
{
    struct WorldKeepsakeSet *s = wks_set_of_mut(creatng);
    if ((s == NULL) || (s->lent == 0) || netstate_is_client()) /* mp: server */
        return;
    const uint16_t today = (uint16_t)wks_today();
    for (int sp = 1; sp < WksSp_Count; sp++)
    {
        if (((s->lent & (1u << sp)) == 0) || (wks_spell_instance(sp) != inst_idx))
            continue;
        for (int k = 0; k < WKS_WORN_SLOTS; k++)
        {
            if ((s->gem[k].id == 0) || (s->gem[k].spell != sp))
                continue;
            if (s->use_day[k] != today)
            {
                s->use_day[k] = today;
                s->uses[k] = 0;
            }
            if (s->uses[k] < spell_casts[sp])
            {
                s->uses[k]++;
                SYNCLOG("Keepsakes: %s index %d of keeper %d casts its gem's %s (%d left today)", thing_model_name(creatng),
                    (int)creatng->index, (int)creatng->owner, spell_names[sp], world_keepsake_spell_left(s, sp));
                break;
            }
        }
    }
}

/** A set's daily spells: lent while casts are left today, given back when none are (a creature that knows the spell
 *  itself gets nothing from its gem). */
static void wks_spells_tend(struct WorldKeepsakeSet *s, struct Thing *creatng)
{
    struct CreatureControl *cctrl = creature_control_get_from_thing(creatng);
    if (creature_control_invalid(cctrl))
        return;
    const uint16_t today = (uint16_t)wks_today();
    for (int k = 0; k < WKS_WORN_SLOTS; k++)
        if ((s->gem[k].id != 0) && (s->gem[k].spell != 0) && (s->use_day[k] != today))
        {
            s->use_day[k] = today; /* a new day: its casts again */
            s->uses[k] = 0;
        }
    for (int sp = 1; sp < WksSp_Count; sp++)
    {
        const long inst = wks_spell_instance(sp);
        if (inst <= 0)
            continue;
        const TbBool lent = (s->lent & (1u << sp)) != 0;
        const int left = world_keepsake_spell_left(s, sp);
        if ((left > 0) && !lent && !cctrl->instance_available[inst])
        {
            cctrl->instance_available[inst] = true;
            s->lent |= (uint8_t)(1u << sp);
            SYNCLOG("Keepsakes: %s index %d of keeper %d can cast its gem's %s (%d times today)", thing_model_name(creatng),
                (int)creatng->index, (int)creatng->owner, spell_names[sp], left);
        } else if ((left > 0) && lent && !cctrl->instance_available[inst])
        {
            cctrl->instance_available[inst] = true; /* (its abilities were made anew: a level, a thaw) */
        } else if ((left <= 0) && lent)
        {
            s->lent &= (uint8_t)~(1u << sp);
            cctrl->instance_available[inst] = false;
            creature_increase_available_instances(creatng); /* (it keeps the spell if it has learnt it itself) */
            SYNCLOG("Keepsakes: %s index %d of keeper %d has cast its gem's %s all its times today",
                thing_model_name(creatng), (int)creatng->index, (int)creatng->owner, spell_names[sp]);
        }
    }
}

TbBool world_keepsake_worn_spell_text(const struct Thing *creatng, int k, char *out, size_t len)
{
    const struct WorldKeepsakeSet *s = wks_set_of_mut(creatng);
    if ((s == NULL) || (k < 0) || (k >= WKS_WORN_SLOTS) || (s->gem[k].id == 0))
        return false;
    const int sp = s->gem[k].spell;
    if ((sp <= 0) || (sp >= WksSp_Count))
        return false;
    const struct CreatureControl *cctrl = creature_control_get_from_thing(creatng);
    const long inst = wks_spell_instance(sp);
    const TbBool lent = (s->lent & (1u << sp)) != 0;
    const char *what = (sp == WksSp_Fireball) ? world_text("Fireball (50 damage)") : world_text(spell_names[sp]);
    if (!lent && (inst > 0) && !creature_control_invalid(cctrl) && cctrl->instance_available[inst])
    {
        snprintf(out, len, world_text("%s: it knows it already"), what); /* (its own: the gem gives no more) */
        return true;
    }
    const uint16_t today = (uint16_t)wks_today();
    const int left = max(0, spell_casts[sp] - ((s->use_day[k] == today) ? (int)s->uses[k] : 0));
    snprintf(out, len, world_text("%s: %d of %d left today"), what, left, spell_casts[sp]);
    return true;
}

/** Every set now and then (the world's machine): its creature's keeper, a frozen one that lived on, a lost one, its
 *  spells. */
static void wks_sets_tend(void)
{
    for (int i = 0; i < WKS_SETS; i++)
    {
        struct WorldKeepsakeSet *s = &game.world_keepsake_sets[i];
        if (((s->flags & WKSS_Used) == 0) || ((s->flags & WKSS_Held) != 0))
            continue;
        struct Thing *t = (s->thing != 0) ? thing_get(s->thing) : NULL;
        const struct CreatureControl *cctrl = thing_is_creature(t) ? creature_control_get_from_thing(t) : NULL;
        const TbBool alive = (cctrl != NULL) && !creature_control_invalid(cctrl) && thing_exists(t) &&
            ((int32_t)t->creation_turn == s->born) && (cctrl->keepsake_set == (uint16_t)(i + 1));
        if ((s->flags & WKSS_Frozen) != 0)
        {
            if (alive)
                s->flags &= ~WKSS_Frozen; /* (its chunk's record was made, but it lives on) */
            else
                continue;
        }
        if (!alive)
        {
            WARNLOG("Keepsakes: set %d's creature (index %d) is gone without a word: its %d gems with it", i + 1,
                (int)s->thing, wks_set_gems(s));
            wks_set_free(s);
            continue;
        }
        s->owner = (uint8_t)t->owner;
        wks_spells_tend(s, t);
    }
}

/******************************************************************************/
/* the world's turn */

void world_keepsake_turn(void)
{
    static int test = -1, give = -1, give_grade = 1;
    static TbBool laid = false, given = false;
    if (test < 0)
    {
        const char *e = getenv("KFX_KEEPSAKE_TEST");
        test = ((e != NULL) && (atoi(e) > 0)) ? 1 : 0;
        e = getenv("KFX_KEEPSAKE_GIVE");
        give = (e != NULL) ? max(0, min(WKS_SLOTS, atoi(e))) : 0;
        const char *comma = (e != NULL) ? strchr(e, ',') : NULL;
        give_grade = (comma != NULL) ? max(1, min(WKS_GRADE_MADE, atoi(comma + 1))) : 1;
    }
    if (!world_mode_active() || netstate_is_client()) /* mp: server */
        return;
    if ((give > 0) && !given && (game.play_gameturn >= 50))
    {
        given = true;
        for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
        {
            if (!world_player_is_human(p))
                continue;
            for (int i = 0; i < give; i++)
                world_keepsake_add(p, (i % 2 == 0) ? give_grade : 1, world_seed() ^ ((uint64_t)p << 48) ^ ((uint64_t)i << 8) ^
                    0x4B534756ULL);
            wks_notice(p, WKS_EVENT_FOUND);
        }
    }
    if ((game.play_gameturn & 15) == 0)
        wks_sets_tend();
    if ((game.play_gameturn % WKS_AI_EVERY) == 7)
    {
        /* the enemy keepers slot their gems as the user's own keeper does (the same packet's work) */
        for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
            if (world_player_is_keeper(p) && !world_player_is_human(p) && (world_keepsake_count(p) > 0))
                world_keepsake_ai_slot(p);
    }
    if (!test || laid || (game.play_gameturn < 40))
        return;
    /* round every human keeper's Heart (the machine that plays the world: single player's built-in server too) */
    for (PlayerNumber p = 0; p < PLAYERS_COUNT; p++)
    {
        if (!world_player_is_human(p))
            continue;
        const struct Thing *heart = get_player_soul_container(p);
        if (!thing_exists(heart))
            continue;
        laid = true;
        /* a ring two slabs round the Heart: its room's floor */
        for (int i = 0; i < 8; i++)
        {
            char name[COMMAND_WORD_LEN];
            snprintf(name, sizeof(name), "KEEPSAKE_DIAMOND%s", keepsake_suffix[i]);
            const long model = get_id(object_desc, name);
            if (model <= 0)
            {
                WARNLOG("Keepsakes: no %s object (levels/endless_cfgs/objects.cfg)", name);
                continue;
            }
            const double a = (double)i * 2.0 * 3.14159265358979 / 8.0;
            struct Coord3d pos;
            pos.x.val = heart->mappos.x.val + (MapCoord)lround(2.0 * COORD_PER_STL * 3 * cos(a));
            pos.y.val = heart->mappos.y.val + (MapCoord)lround(2.0 * COORD_PER_STL * 3 * sin(a));
            pos.z.val = 0;
            pos.z.val = get_floor_height_at(&pos);
            struct Thing *t = create_object(&pos, (ThingModel)model, game.neutral_player_num, -1);
            SYNCLOG("Keepsakes test: %s by keeper %d at (%ld,%ld,%ld) %s", name, (int)p, (long)pos.x.val,
                    (long)pos.y.val, (long)pos.z.val, thing_is_invalid(t) ? "FAILED" : "laid");
        }
    }
}

/******************************************************************************/
/* the save: "KSK2" = { magic, gems, players, sets, a set's bytes }, each player's count of gems found, then each gem
   { player, slot, id(4), grade, flags, stat x2, val x2, pct, passive, pval, found_day(2), holder(2), spell }, then each
   used set { its number (2), struct WorldKeepsakeSet }. "KSK1" (before Grade II): 12 bytes' head, gems of 19 bytes, no
   sets. */
#define WKS_SAVE_MAGIC1 0x314B534Bu /* "KSK1" */
#define WKS_SAVE_MAGIC 0x324B534Bu  /* "KSK2" */
#define WKS_REC_BYTES1 19
#define WKS_REC_BYTES 20
#define WKS_HEAD_BYTES 20

static int wks_used_sets(void)
{
    int n = 0;
    for (int i = 0; i < WKS_SETS; i++)
        n += ((game.world_keepsake_sets[i].flags & WKSS_Used) != 0) ? 1 : 0;
    return n;
}

size_t world_keepsake_save_size(void)
{
    if (!world_mode_active())
        return 0;
    size_t n = 0;
    TbBool any = false;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
    {
        any = any || (game.world_keepsake_found[p] != 0);
        n += (size_t)world_keepsake_count(p);
    }
    const size_t sets = (size_t)wks_used_sets();
    return (!any && (n == 0) && (sets == 0)) ? 0 : WKS_HEAD_BYTES + (size_t)PLAYERS_MAX * 4 + n * WKS_REC_BYTES +
        sets * (2 + sizeof(struct WorldKeepsakeSet));
}

void world_keepsake_save(uint8_t *buf)
{
    uint32_t head[5] = {WKS_SAVE_MAGIC, 0, PLAYERS_MAX, 0, (uint32_t)sizeof(struct WorldKeepsakeSet)};
    uint8_t *at = buf + WKS_HEAD_BYTES;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++, at += 4)
        memcpy(at, &game.world_keepsake_found[p], 4);
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
        for (int i = 0; i < WKS_SLOTS; i++)
        {
            const struct WorldKeepsakeGem *g = &game.world_keepsakes[p][i];
            if (g->id == 0)
                continue;
            at[0] = (uint8_t)p;
            at[1] = (uint8_t)i;
            memcpy(at + 2, &g->id, 4);
            at[6] = g->grade;
            at[7] = g->flags;
            at[8] = g->stat[0];
            at[9] = g->stat[1];
            at[10] = g->val[0];
            at[11] = g->val[1];
            at[12] = g->pct;
            at[13] = g->passive;
            at[14] = g->pval;
            memcpy(at + 15, &g->found_day, 2);
            memcpy(at + 17, &g->holder, 2);
            at[19] = g->spell;
            at += WKS_REC_BYTES;
            head[1]++;
        }
    for (int i = 0; i < WKS_SETS; i++)
    {
        const struct WorldKeepsakeSet *s = &game.world_keepsake_sets[i];
        if ((s->flags & WKSS_Used) == 0)
            continue;
        const uint16_t id = (uint16_t)(i + 1);
        memcpy(at, &id, 2);
        memcpy(at + 2, s, sizeof(*s));
        at += 2 + sizeof(*s);
        head[3]++;
    }
    memcpy(buf, head, WKS_HEAD_BYTES);
    if ((head[1] > 0) || (head[3] > 0))
        SYNCLOG("Keepsakes: %lu gems in the keepers' Inventories and %lu creatures' sets saved", (unsigned long)head[1],
            (unsigned long)head[3]);
}

void world_keepsake_reset(void)
{
    memset(game.world_keepsakes, 0, sizeof(game.world_keepsakes));
    memset(game.world_keepsake_found, 0, sizeof(game.world_keepsake_found));
    memset(game.world_keepsake_sets, 0, sizeof(game.world_keepsake_sets));
    memset(wks_fall_turn, 0, sizeof(wks_fall_turn));
    memset(wks_lucky, 0, sizeof(wks_lucky));
    memset(wks_sunder, 0, sizeof(wks_sunder));
    memset(wks_sunder_at, 0, sizeof(wks_sunder_at));
    wks_sunder_live = 0;
    wks_day_override = -1;
    memset(wks_model_colour, 0, sizeof(wks_model_colour)); /* (the objects' config may have changed: looked up again) */
    models_looked = false;
}

TbBool world_keepsake_load(const uint8_t *buf, size_t len)
{
    world_keepsake_reset();
    uint32_t head[5] = {0, 0, 0, 0, 0};
    if (len < 12)
        return false;
    memcpy(head, buf, 12);
    const TbBool v1 = (head[0] == WKS_SAVE_MAGIC1);
    if (!v1 && ((head[0] != WKS_SAVE_MAGIC) || (len < WKS_HEAD_BYTES)))
        return false;
    if (!v1)
        memcpy(head, buf, WKS_HEAD_BYTES);
    const size_t head_bytes = v1 ? 12 : WKS_HEAD_BYTES, rec_bytes = v1 ? WKS_REC_BYTES1 : WKS_REC_BYTES;
    if ((head[2] == 0) || (head[2] > 255) || (len < head_bytes + (size_t)head[2] * 4 + (size_t)head[1] * rec_bytes))
        return false;
    if (!v1 && ((head[4] != sizeof(struct WorldKeepsakeSet)) ||
        (len < head_bytes + (size_t)head[2] * 4 + (size_t)head[1] * rec_bytes + (size_t)head[3] * (2 + head[4]))))
    {
        WARNLOG("Keepsakes: the saved creatures' sets don't fit this game (%lu bytes a set): the Inventories only",
            (unsigned long)head[4]);
        head[3] = 0;
    }
    const uint8_t *at = buf + head_bytes;
    for (uint32_t p = 0; p < head[2]; p++, at += 4)
        if (p < PLAYERS_MAX)
            memcpy(&game.world_keepsake_found[p], at, 4);
    for (uint32_t r = 0; r < head[1]; r++, at += rec_bytes)
    {
        const int p = at[0], i = at[1];
        if ((p >= PLAYERS_MAX) || (i >= WKS_SLOTS))
            continue;
        struct WorldKeepsakeGem *g = &game.world_keepsakes[p][i];
        memcpy(&g->id, at + 2, 4);
        g->grade = at[6];
        g->flags = at[7];
        g->stat[0] = at[8];
        g->stat[1] = at[9];
        g->val[0] = at[10];
        g->val[1] = at[11];
        g->pct = at[12];
        g->passive = at[13];
        g->pval = at[14];
        memcpy(&g->found_day, at + 15, 2);
        memcpy(&g->holder, at + 17, 2);
        g->spell = v1 ? 0 : at[19];
        g->flags &= (uint8_t)~WKSF_Equipped;
        g->holder = 0;
        if ((g->grade < 1) || (g->grade > WKS_GRADE_CURSED))
            memset(g, 0, sizeof(*g));
    }
    for (uint32_t r = 0; r < head[3]; r++, at += 2 + sizeof(struct WorldKeepsakeSet))
    {
        uint16_t id;
        memcpy(&id, at, 2);
        if ((id < 1) || (id > WKS_SETS))
            continue;
        struct WorldKeepsakeSet *s = &game.world_keepsake_sets[id - 1];
        memcpy(s, at + 2, sizeof(*s));
        if ((s->flags & WKSS_Held) != 0)
            wks_set_free(s); /* (its creature lay dead for a Monk: the Monks' waiting isn't saved, so it stays dead) */
    }
    SYNCLOG("Keepsakes: %lu gems read back into the keepers' Inventories, %lu creatures' sets", (unsigned long)head[1],
        (unsigned long)head[3]);
    return true;
}
