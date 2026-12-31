/******************************************************************************/
// Endless Keeper - a world's Game Rules (Create World's Game Rules screen)
/******************************************************************************/
/** @file world_game_rules.c
 *     Endless world: a world's own Game Rules, chosen on Create World (world_rules_screen.c).
 * @par Purpose:
 *     The user, 2026-12-10: "For the Create New World screen, particularly the "Game Rules", I need you to come up with
 *     10 rules that can be adjusted for the Player. Rules that exists in the game already and can be
 *     changed/disabled/enabled", then the list chosen: day length, safe days, hero raids, Sieges, Wild Packs, World
 *     Bosses, seasons, walls that can be broken, Alarm Bells, the Risen limit, gold gains, hunger, the player's and the
 *     creatures' EXP, and which rooms, spells, doors and traps a keeper gets and how.
 *     - The menu edits a draft; Create World hands it to the world: the built-in server on its command line
 *       (-worldrules, world_game_rules_set_next_text), a world made in this game by world_game_rules_set_next. A new
 *       world takes it at its start (world_game_rules_new_world from world_level_start).
 *     - The world keeps it in its save (GRL1, a world extra); a world saved before has Endless Keeper's own rules.
 *     - The machine that runs the world decides by it; it is copied into the game state each turn
 *       (game.world_game_rules) so a joined game's dial and windows follow the server's days.
 *     - The rules are for human keepers: enemy keepers' rooms and spells, gold, hunger and XP stay Endless Keeper's.
 *     - Every field's 0 is Endless Keeper's own rule. Test switches (KFX_WORLD_*) still win over a world's rule.
 *     - The creature cap and its portals' (2026-12-16) are for every keeper, enemy keepers too: two numbers typed on
 *       the Creatures tab, 1 to 999 and 0 to 999.
 */
/******************************************************************************/
#include "pre_inc.h"
#include <stddef.h>
#include "world_game_rules.h"
#include "world_dm_arena.h"
#include "world_deathmatch.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bflib_basics.h"
#include "creature_control.h"
#include "game_legacy.h"
#include "net_state.h"
#include "thing_data.h"
#include "world_stream.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif
/******************************************************************************/
#define WGR_SLIDER_X {"-x10", "-x8", "-x6", "-x4", "-x2", "Default", "x2", "x4", "x6", "x8", "x10"}

static const struct WgrRuleInfo wgr_info[WgrR_Count] = {
    [WgrR_DayLength] = {WgrT_World, WgrK_Choice, 3, 1, "Day length",
        "How long a day and its night last. Short: a 6-minute day and a 4-minute night; Normal: 12 and 8 minutes; Long: "
        "24 and 16 minutes. Safe days, Sieges and the seasons are counted in days, so they come sooner or later with it.",
        {"Short", "Normal", "Long"}},
    [WgrR_SafeDays] = {WgrT_World, WgrK_Choice, 4, 2, "Safe days",
        "Every few days a day and its night pass with no hero raids and no wild packs, to give you a breather.",
        {"Off", "Every 2nd day", "Every 3rd day", "Every 5th day"}},
    [WgrR_Raids] = {WgrT_World, WgrK_Choice, 4, 2, "Hero raids",
        "Heroes break into your dungeon by day. The day's first raid always comes; each of the others comes half the "
        "time (Normal), a quarter of the time (Fewer) or four times in five (More). Off: no raids (Sieges have their own "
        "rule).",
        {"Off", "Fewer", "Normal", "More"}},
    [WgrR_Sieges] = {WgrT_World, WgrK_Choice, 5, 2, "Sieges",
        "The great hero attack led by the Avatar, warned of the evening before, on every n-th day of your dungeon (not "
        "on a safe day).",
        {"Off", "Every 5th day", "Every 10th day", "Every 15th day", "Every 20th day"}},
    [WgrR_WildPacks] = {WgrT_World, WgrK_Toggle, 2, 1, "Wild Packs",
        "Wild creatures roam the world and attack, more of them at night. Off: none come.",
        {"Off", "On"}},
    [WgrR_Bosses] = {WgrT_World, WgrK_Choice, 4, 2, "World Bosses",
        "How often a World Boss is ready to fight (real time, also while the world is closed). Off: no World Boss.",
        {"Off", "Every 12 hours", "Every 24 hours", "Every 48 hours"}},
    [WgrR_Seasons] = {WgrT_World, WgrK_Toggle, 2, 1, "Seasons",
        "A 28-day year of four seasons - the Thaw, the Swelter, the Rot and the Long Night - each changing hatcheries, "
        "raids, fire, graveyards, nights, portals or wild packs. Off: no season changes anything.",
        {"Off", "On"}},
    [WgrR_WallBreak] = {WgrT_World, WgrK_Choice, 4, 0, "Walls can be broken",
        "Whether raid Tunnellers and wild Beetles break through fortified walls outside your dungeon's reach. Inside it "
        "walls always hold.",
        {"Off", "Tunnellers only", "Beetles only", "Both"}},
    [WgrR_AlarmBells] = {WgrT_World, WgrK_Toggle, 2, 1, "Alarm Bells",
        "Hero fortresses hear you mine gold near them and answer with a warning party, then raiders, at last a column. "
        "Off: the bells stay silent.",
        {"Off", "On"}},
    [WgrR_Gold] = {WgrT_General, WgrK_Slider, 12, 5, "Gold gains",
        "The amount of gold gained from Gold Seams, Dense Gold and Gems. Left of Default is less (-x2: half), right of "
        "it more. Unlimited: x10, and Gold Seams and Dense Gold never run out.",
        {"-x10", "-x8", "-x6", "-x4", "-x2", "Default", "x2", "x4", "x6", "x8", "x10", "Unlimited"}},
    [WgrR_PlayerXp] = {WgrT_General, WgrK_Slider, 11, 5, "Player EXP",
        "How much EXP you gain from all sources. Left of Default is less (-x2: half), right of it more.",
        WGR_SLIDER_X},
    [WgrR_Hunger] = {WgrT_Creatures, WgrK_Slider, 6, 3, "Hunger",
        "Regulates the hunger of your creatures. Left of Default they grow hungry more slowly (-x2: half as fast), right "
        "of it faster. Disabled: they never grow hungry.",
        {"Disabled", "-x4", "-x2", "Default", "x2", "x4"}},
    [WgrR_CreatureXp] = {WgrT_Creatures, WgrK_Slider, 11, 5, "Creatures EXP",
        "How much EXP creatures gain from Training. Left of Default is less (-x2: half), right of it more.",
        WGR_SLIDER_X},
};

/* Availability and Options for both Create World panels. The order is saved: only append. */
static const struct WgrItemInfo wgr_items[] = {
    {WgrI_Room, 1, 0, "TREASURE", "Treasury"},
    {WgrI_Room, 1, 0, "LAIR", "Lair"},
    {WgrI_Room, 1, 0, "GARDEN", "Hatchery"},
    {WgrI_Room, 0, 0, "RESEARCH", "Library"},
    {WgrI_Room, 0, 0, "TRAINING", "Training Room"},
    {WgrI_Room, 0, 0, "WORKSHOP", "Workshop"},
    {WgrI_Room, 0, 0, "BRIDGE", "Bridge"},
    {WgrI_Room, 0, 0, "GUARD_POST", "Guard Post"},
    {WgrI_Room, 0, 0, "BARRACKS", "Barracks"},
    {WgrI_Room, 0, 0, "PRISON", "Prison"},
    {WgrI_Room, 0, 0, "TORTURE", "Torture Chamber"},
    {WgrI_Room, 0, 0, "TEMPLE", "Temple"},
    {WgrI_Room, 0, 0, "GRAVEYARD", "Graveyard"},
    {WgrI_Room, 0, 0, "SCAVENGER", "Scavenger Room"},
    {WgrI_Spell, 1, 0, "POWER_IMP", "Create Imp"},
    {WgrI_Spell, 1, 0, "POWER_POSSESS", "Possess Creature"},
    {WgrI_Spell, 1, 0, "POWER_EXPEDITION", "Expedition"},
    {WgrI_Spell, 0, 0, "POWER_SIGHT", "Sight of Evil"},
    {WgrI_Spell, 0, 0, "POWER_SPEED", "Speed Monster"},
    {WgrI_Spell, 0, 0, "POWER_OBEY", "Must Obey"},
    {WgrI_Spell, 0, 0, "POWER_CALL_TO_ARMS", "Call to Arms"},
    {WgrI_Spell, 0, 0, "POWER_TUNNELLER", "Create Tunneller"},
    {WgrI_Spell, 0, 0, "POWER_HEAL_CREATURE", "Heal"},
    {WgrI_Spell, 0, 0, "POWER_CONCEAL", "Conceal Monster"},
    {WgrI_Spell, 0, 0, "POWER_HOLD_AUDIENCE", "Hold Audience"},
    {WgrI_Spell, 0, 0, "POWER_SLOW", "Slow"},
    {WgrI_Spell, 0, 0, "POWER_FLIGHT", "Flight"},
    {WgrI_Spell, 0, 1, "POWER_VISION", "Vision"},
    {WgrI_Spell, 0, 0, "POWER_FREEZE", "Freeze"},
    {WgrI_Spell, 0, 0, "POWER_LIGHTNING", "Lightning Strike"},
    {WgrI_Spell, 0, 0, "POWER_PROTECT", "Protect Monster"},
    {WgrI_Spell, 0, 0, "POWER_REBOUND", "Rebound"},
    {WgrI_Spell, 0, 0, "POWER_CAVE_IN", "Cave-In"},
    {WgrI_Spell, 0, 1, "POWER_TIME_BOMB", "Time Bomb"},
    {WgrI_Spell, 0, 0, "POWER_CHICKEN", "Chicken"},
    {WgrI_Spell, 0, 1, "POWER_DISEASE", "Disease"},
    {WgrI_Spell, 0, 1, "POWER_DESTROY_WALLS", "Destroy Walls"},
    {WgrI_Spell, 0, 1, "POWER_ARMAGEDDON", "Armageddon"},
    {WgrI_Door, 0, 0, "WOOD", "Wooden Door"},
    {WgrI_Door, 0, 0, "BRACED", "Braced Door"},
    {WgrI_Door, 0, 0, "STEEL", "Iron Door"},
    {WgrI_Door, 0, 0, "MAGIC", "Magic Door"},
    {WgrI_Door, 0, 0, "SECRET", "Secret Door"},
    {WgrI_Door, 0, 0, "MIDAS", "Midas Door"},
    {WgrI_Trap, 0, 0, "ALARM", "Alarm Trap"},
    {WgrI_Trap, 0, 0, "POISON_GAS", "Poison Gas Trap"},
    {WgrI_Trap, 0, 0, "LIGHTNING", "Lightning Trap"},
    {WgrI_Trap, 0, 0, "BOULDER", "Boulder Trap"},
    {WgrI_Trap, 0, 0, "LAVA", "Lava Trap"},
    {WgrI_Trap, 0, 0, "SENTRY", "Sentry Trap"},
    {WgrI_Trap, 0, 0, "WORD_OF_POWER", "Word of Power Trap"},
    {WgrI_Trap, 0, 0, "TNT", "Demolition Trap"},
    {WgrI_Trap, 0, 0, "BALLISTA", "Ballista"},
    /* The Endless portal pool, in map script order. */
    {WgrI_Creature, 0, 0, "FLY", "Fly"},
    {WgrI_Creature, 0, 0, "BUG", "Beetle"},
    {WgrI_Creature, 0, 0, "SPIDER", "Spider"},
    {WgrI_Creature, 0, 0, "DEMONSPAWN", "Demon Spawn"},
    {WgrI_Creature, 0, 0, "TROLL", "Troll"},
    {WgrI_Creature, 0, 0, "ORC", "Orc"},
    {WgrI_Creature, 0, 0, "SORCEROR", "Warlock"},
    {WgrI_Creature, 0, 0, "HELL_HOUND", "Hell Hound"},
    {WgrI_Creature, 0, 0, "DARK_MISTRESS", "Dark Mistress"},
    {WgrI_Creature, 0, 0, "BILE_DEMON", "Bile Demon"},
    {WgrI_Creature, 0, 0, "TENTACLE", "Tentacle"},
    {WgrI_Creature, 0, 0, "VAMPIRE", "Vampire"},
    {WgrI_Creature, 0, 0, "DRAGON", "Dragon"},
};
#define WGR_ITEMS_USED ((int)(sizeof(wgr_items) / sizeof(wgr_items[0])))
typedef char wgr_items_fit[(WGR_ITEMS_USED <= WGR_ITEMS) ? 1 : -1];
typedef char wgr_rules_fit[(WgrR_Count <= WGR_RULES) ? 1 : -1];

#define WGR_SAVE_MAGIC_VERSION 2
#define WGR_TEXT_PREFIX "1:"

/* Creature option bytes have a faction-specific interpretation. The Keeper
 * roster and all pre-faction games keep their original indices. */
static const struct WgrItemInfo recruits[Ur_Count] = {
    {WgrI_Creature, 0, 0, "WILL_O_WISP", "Will-O-Wisp"},
    {WgrI_Creature, 0, 0, "SHADOW", "Shadow"},
    {WgrI_Creature, 0, 0, "ZOMBIE", "Zombie"},
    {WgrI_Creature, 0, 0, "LICH", "Lich"},
    {WgrI_Creature, 0, 0, "WIGHT", "Wight"},
    {WgrI_Creature, 0, 0, "VAMPIRE", "Vampire"},
    {WgrI_Creature, 0, 0, "SKELETON", "Skeleton"},
    {WgrI_Creature, 0, 0, "VAMPIRE_LORD", "Vampire Lord"},
};
int world_undead_gate(int i)
{
    return i == Ur_Lord ? 4 : i == Ur_Vampire ? 3 : i == Ur_Skeleton ? 1 : 0;
}

int world_undead_rule(int recruit)
{
    static int first = -1;
    if (first < 0) first = world_game_rules_item_find(WgrI_Creature, "FLY");
    return first + recruit;
}

const struct WgrItemInfo *world_game_rules_item_for(const struct WorldGameRules *r, int k)
{
    return world_faction_item(r && r->faction == WgrF_Undead, k);
}

const struct WgrItemInfo *world_faction_item(TbBool undead, int k)
{
    const struct WgrItemInfo *it = world_game_rules_item_info(k);
    if (!it || !undead) return it;
    if (it->kind == WgrI_Creature)
    {
        /* Use the first spare faction byte so existing saves retain every option. */
        static const struct WgrItemInfo pool = {WgrI_Room, 1, 0, "BLOODY_POOL", "Bloody Pool"};
        int i = k - world_undead_rule(0);
        if (i == Ur_Count) return &pool;
        return (i >= 0 && i < Ur_Count) ? &recruits[i] : NULL;
    }
    static const struct WgrItemInfo garden = {WgrI_Room, 0, 0, "GARDEN", "Hatchery"};
    if (!strcmp(it->name, garden.name)) return &garden;
    static const struct WgrItemInfo grave = {WgrI_Room, 1, 0, "GRAVEYARD", "Graveyard"};
    static const struct WgrItemInfo lair = {WgrI_Room, 0, 0, "LAIR", "Lair"};
    static const struct WgrItemInfo hand = {WgrI_Spell, 1, 0, "POWER_IMP", "Create Crawling Hand"};
    if (!strcmp(it->name, grave.name)) return &grave;
    if (!strcmp(it->name, lair.name)) return &lair;
    if (!strcmp(it->name, hand.name)) return &hand;
    return it;
}

static struct WorldGameRules wgr_other;
static struct WorldGameRules wgr_draft;  /* Create World's */
static struct WorldGameRules wgr_next;   /* the next new world's */
static TbBool wgr_next_set;
/* Preserve the original two groups of seven elimination bits in GRL1.
 * The spare high bits of those bytes hold seats 14 and 15 respectively. */
_Static_assert(DmMaxRealms <= 16 && DmDuelTag + (DmMaxRealms-1)*DmProfiles <= 256, "DM profile overflow");
enum { DmOutIndex = WGR_RULES - 3, DmOutHighIndex, DmResultIndex };
_Static_assert((int)WgrR_Count <= (int)DmOutIndex, "DM overlaps a world rule");
_Static_assert((int)DmMaxRealms == (int)DmSeatLimit && (int)DmS_Count == (int)DmProfiles, "DM profile layout");

/* The existing result byte is shared by lobby snapshots and the live game.
 * Bits 0-2 are the outcome, 3 selects Classic, 4 and 5 disable day/night
 * and quakes. Older boards have bit 3 clear and keep their Endless rules. */
enum { DmOutcomeMask = 7, DmClassic = 8, DmFireOn = 64, DmAssistOff = 128 };
_Static_assert((int)DmO_Draw <= (int)DmOutcomeMask, "Deathmatch result overlaps ruleset");

TbBool dm_rules_classic(const struct WorldGameRules *rules)
{
    return (rules->v[DmResultIndex] & DmClassic) != 0;
}

void dm_set_classic(struct WorldGameRules *rules, TbBool classic)
{
    if (classic) rules->v[DmResultIndex] |= DmClassic;
    else rules->v[DmResultIndex] &= ~DmClassic;
}

static const int dm_event_rule[DmE_Count] = {
    [DmE_DayNight] = -1, [DmE_Quakes] = -1,
    [DmE_Seasons] = WgrR_Seasons, [DmE_Raids] = WgrR_Raids,
    [DmE_Sieges] = WgrR_Sieges, [DmE_Bosses] = WgrR_Bosses,
    [DmE_Wild] = WgrR_WildPacks, [DmE_Alarms] = WgrR_AlarmBells,
};

TbBool dm_event_on(const struct WorldGameRules *rules, enum DmEvent event)
{
    if ((unsigned)event >= DmE_Count || dm_rules_classic(rules))
        return false;
    const int rule = dm_event_rule[event];
    if (rule >= 0)
        return world_game_rules_choice_of(rules, rule) != 0;
    return !(rules->v[DmResultIndex] & (16 << event));
}

void dm_set_event(struct WorldGameRules *rules, enum DmEvent event, TbBool enabled)
{
    if ((unsigned)event >= DmE_Count)
        return;
    if (dm_event_vetoed(event))
        enabled = false;
    const int rule = dm_event_rule[event];
    if (rule >= 0)
        world_game_rules_set_choice(rules, rule, enabled ? max(1, wgr_info[rule].def) : 0);
    else if (enabled)
        rules->v[DmResultIndex] &= ~(16 << event);
    else
        rules->v[DmResultIndex] |= 16 << event;
}

/* Keep old host presets usable without carrying their unlimited seams or zero starts forward. */
void dm_normalize_economy(struct WorldGameRules *rules)
{
    rules->v[WgrR_Gold] = 0; /* offset from KeeperFX gains */
    if (dm_start_resource(&rules->generation, WoMoney, 0) == 0)
        wg_set(&rules->generation, WoMoney, 4000);
}

void dm_match_rules(const struct DmSetup *setup, struct WorldGameRules *rules)
{
    *rules = setup->rules.world;
    dm_normalize_economy(rules);
    // Deathmatch maps have no MAX_CREATURES script. Use the KeeperFX default for every Classic seat.
    if (dm_rules_classic(rules))
    {
        world_game_rules_set_number(rules, WgrN_CreatureCap, 200);
        rules->v[WgrR_CreatureXp] = 0;
    }
    rules->reserved = DmDuelTag + (setup->opponents - 1) * DmProfiles + setup->style;
    rules->v[DmOutIndex] = rules->v[DmOutHighIndex] = 0;
}

static struct WorldGameRules wgr_live;   /* the world's (on the machine that runs it) */

/******************************************************************************/

const struct WgrRuleInfo *world_game_rules_info(int rule)
{
    return ((rule >= 0) && (rule < WgrR_Count)) ? &wgr_info[rule] : NULL;
}

int world_game_rules_item_count(void)
{
    return WGR_ITEMS_USED;
}

const struct WgrItemInfo *world_game_rules_item_info(int k)
{
    return ((k >= 0) && (k < WGR_ITEMS_USED)) ? &wgr_items[k] : NULL;
}

int world_game_rules_item_find(int kind, const char *name)
{
    if (name == NULL)
        return -1;
    for (int k = 0; k < WGR_ITEMS_USED; k++)
        if ((wgr_items[k].kind == kind) && (strcmp(wgr_items[k].name, name) == 0))
            return k;
    return -1;
}

struct WorldGameRules *world_game_rules_draft(void)
{
    return &wgr_draft;
}

void world_game_rules_draft_reset(void)
{
    memset(&wgr_draft, 0, sizeof(wgr_draft));
    memset(&wgr_other, 0, sizeof(wgr_other));
    wgr_other.faction = WgrF_Undead;
}

void world_game_rules_faction(int faction)
{
    if (faction != wgr_other.faction) return;
    const struct WorldGameRules tmp = wgr_draft;
    wgr_draft = wgr_other;
    wgr_draft.generation = tmp.generation;
    wgr_other = tmp;
}

TbBool world_game_rules_default_options(const struct WorldGameRules *r)
{
    struct WorldGameRules options = *r;
    options.faction = WgrF_Keeper;
    memset(&options.generation, 0, sizeof(options.generation));
    return world_game_rules_is_default(&options);
}

int world_game_rules_choice_of(const struct WorldGameRules *r, int rule)
{
    const struct WgrRuleInfo *in = world_game_rules_info(rule);
    if ((in == NULL) || (r == NULL))
        return 0;
    const int c = (int)in->def + (int)r->v[rule];
    return (c < 0) ? 0 : (c >= in->nch) ? in->nch - 1 : c;
}

void world_game_rules_set_choice(struct WorldGameRules *r, int rule, int choice)
{
    const struct WgrRuleInfo *in = world_game_rules_info(rule);
    if ((in == NULL) || (r == NULL))
        return;
    choice = (choice < 0) ? 0 : (choice >= in->nch) ? in->nch - 1 : choice;
    r->v[rule] = (int8_t)(choice - (int)in->def);
}

TbBool world_game_rules_item_on_in(const struct WorldGameRules *r, int k)
{
    const struct WgrItemInfo *it = world_game_rules_item_info(k);
    if ((it == NULL) || (r == NULL))
        return false;
    switch (r->item[k] & 3)
    {
    case WgrA_On: return true;
    case WgrA_Off: return false;
    default: return !it->banned;
    }
}

int world_game_rules_item_how_in(const struct WorldGameRules *r, int k)
{
    if ((r == NULL) || (k < 0) || (k >= WGR_ITEMS_USED))
        return WgrH_Endless;
    const int h = (r->item[k] >> 2) & 3;
    const int last = (wgr_items[k].kind == WgrI_Creature) ? WgrH_Unlocked : WgrH_Researched;
    return (h > last) ? WgrH_Endless : h;
}

int world_game_rules_risen_cap_in(const struct WorldGameRules *r, int kind)
{
    if ((r == NULL) || (kind < 0) || (kind >= WGR_RISEN))
        return WGR_RISEN_DEFAULT;
    if (r->risen_free[kind])
        return -1;
    const int cap = WGR_RISEN_DEFAULT + (int)r->risen_cap[kind];
    return (cap < 0) ? 0 : (cap > WGR_RISEN_MAX) ? WGR_RISEN_MAX : cap;
}

/* The number rules (2026-12-16): typed in a box, kept as steps from their defaults */
static const struct {
    int def, min;
    const char *label, *tip;
} wgr_numbers[WGR_NUMBERS] = {
    {WGR_CAP_DEFAULT, WGR_CAP_MIN, "Creature Cap",
        "The most creatures a keeper can have, enemy keepers too. Imps don't count. You start with room for 10, and "
        "captured Portals add more until this cap. 1 to 999."},
    {WGR_PER_PORTAL_DEFAULT, 0, "Creatures per Portal",
        "How much room for creatures each Portal a keeper captures after its first adds, until the Creature Cap."},
};

int world_game_rules_number_default(int which)
{
    return ((which < 0) || (which >= WGR_NUMBERS)) ? 0 : wgr_numbers[which].def;
}

int world_game_rules_number_min(int which)
{
    return ((which < 0) || (which >= WGR_NUMBERS)) ? 0 : wgr_numbers[which].min;
}

const char *world_game_rules_number_label(int which)
{
    return ((which < 0) || (which >= WGR_NUMBERS)) ? "" : wgr_numbers[which].label;
}

const char *world_game_rules_number_tip(int which)
{
    return ((which < 0) || (which >= WGR_NUMBERS)) ? "" : wgr_numbers[which].tip;
}

int world_game_rules_number_in(const struct WorldGameRules *r, int which)
{
    if ((which < 0) || (which >= WGR_NUMBERS))
        return 0;
    const int n = wgr_numbers[which].def + ((r != NULL) ? (int)r->number[which] : 0);
    return (n < wgr_numbers[which].min) ? wgr_numbers[which].min : (n > WGR_CAP_MAX) ? WGR_CAP_MAX : n;
}

void world_game_rules_set_number(struct WorldGameRules *r, int which, int n)
{
    if ((r == NULL) || (which < 0) || (which >= WGR_NUMBERS))
        return;
    n = (n < wgr_numbers[which].min) ? wgr_numbers[which].min : (n > WGR_CAP_MAX) ? WGR_CAP_MAX : n;
    r->number[which] = (int16_t)(n - wgr_numbers[which].def);
}

TbBool world_game_rules_is_default(const struct WorldGameRules *r)
{
    static const struct WorldGameRules zero;
    return (r == NULL) || (memcmp(r, &zero, sizeof(zero)) == 0);
}

void world_game_rules_to_text(const struct WorldGameRules *r, char *buf, size_t len)
{
    static const char hex[] = "0123456789abcdef";
    const unsigned char *b = (const unsigned char *)r;
    size_t n = (size_t)snprintf(buf, len, "%s", WGR_TEXT_PREFIX);
    for (size_t i = 0; (i < sizeof(*r)) && (n + 2 < len); i++)
    {
        buf[n++] = hex[b[i] >> 4];
        buf[n++] = hex[b[i] & 15];
    }
    if (n < len)
        buf[n] = '\0';
}

static int wgr_hexval(char c)
{
    if ((c >= '0') && (c <= '9'))
        return c - '0';
    if ((c >= 'a') && (c <= 'f'))
        return c - 'a' + 10;
    if ((c >= 'A') && (c <= 'F'))
        return c - 'A' + 10;
    return -1;
}

TbBool world_game_rules_from_text(const char *s, struct WorldGameRules *r)
{
    memset(r, 0, sizeof(*r));
    if ((s == NULL) || (strncmp(s, WGR_TEXT_PREFIX, strlen(WGR_TEXT_PREFIX)) != 0))
        return false;
    s += strlen(WGR_TEXT_PREFIX);
    unsigned char *b = (unsigned char *)r;
    for (size_t i = 0; (i < sizeof(*r)) && (s[0] != '\0') && (s[1] != '\0'); i++, s += 2)
    {
        const int hi = wgr_hexval(s[0]), lo = wgr_hexval(s[1]);
        if ((hi < 0) || (lo < 0))
        {
            memset(r, 0, sizeof(*r));
            return false;
        }
        b[i] = (unsigned char)(hi * 16 + lo);
    }
    return true;
}

void world_game_rules_set_next(const struct WorldGameRules *r)
{
    wgr_next_set = (r != NULL);
    if (r != NULL)
        wgr_next = *r;
    else
        memset(&wgr_next, 0, sizeof(wgr_next));
}

void world_game_rules_set_next_text(const char *s)
{
    struct WorldGameRules r;
    if (!world_game_rules_from_text(s, &r))
    {
        WARNLOG("World rules: \"%.40s\" is no rules text: the world keeps Endless Keeper's own", (s != NULL) ? s : "");
        world_game_rules_set_next(NULL);
        return;
    }
    world_game_rules_set_next(&r);
}

/******************************************************************************/
/* The world's */

static void wgr_log(const struct WorldGameRules *r)
{
    char line[512];
    size_t n = 0;
    for (int i = 0; (i < WgrR_Count) && (n < sizeof(line) - 64); i++)
        n += (size_t)snprintf(line + n, sizeof(line) - n, "%s%s %s", (i > 0) ? ", " : "", wgr_info[i].label,
            wgr_info[i].ch[world_game_rules_choice_of(r, i)]);
    SYNCLOG("World rules: %s", line);
    SYNCLOG("World rules: risen limits %d/%d/%d (-1: none)", world_game_rules_risen_cap_in(r, 0),
        world_game_rules_risen_cap_in(r, 1), world_game_rules_risen_cap_in(r, 2));
    SYNCLOG("World rules: creature cap %d (a player starts at %d, %d more for each portal after the first)",
        world_game_rules_number_in(r, WgrN_CreatureCap), WGR_CAP_START, world_game_rules_number_in(r, WgrN_PerPortal));
    for (int k = 0; k < WGR_ITEMS_USED; k++)
    {
        const struct WgrItemInfo *item = world_game_rules_item_for(r,k);
        if (!item || r->item[k] == 0)
            continue;
        static const char *const how[3] = {"Endless default", "Unlocked", "Researched"};
        SYNCLOG("World rules: %s %s, %s", item->label, world_game_rules_item_on_in(r, k) ? "available" : "not available",
            how[world_game_rules_item_how_in(r, k)]);
    }
}

void world_game_rules_new_world(void)
{
    if (!wgr_next_set)
        return; /* (a world loaded from its save: the save's) */
    wgr_live = wgr_next;
    if (dm_is_match(wgr_live.reserved))
    {
        wgr_live.v[DmOutIndex] = wgr_live.v[DmOutHighIndex] = 0;
        wgr_live.v[DmResultIndex] &= ~DmOutcomeMask;
    }
    wgr_next_set = false;
    memset(&wgr_next, 0, sizeof(wgr_next));
    if (world_game_rules_is_default(&wgr_live))
        SYNCLOG("World rules: the new world plays by Endless Keeper's own rules");
    else
    {
        SYNCLOG("World rules: the new world has its own rules");
        wgr_log(&wgr_live);
    }
    game.world_game_rules = wgr_live;
}

void world_game_rules_turn(void)
{
    if (netstate_is_client()) /* mp: server */ /* (a joined game has the server's, streamed in the game state) */
        return;
    game.world_game_rules = wgr_live;
}

static TbBool wgr_has_player_factions(void)
{
    for (int p = 0; p < PLAYERS_MAX; p++)
        if (game.world_player_faction[p] != 0)
            return true;
    return false;
}

size_t world_game_rules_save_size(void)
{
    if (wgr_has_player_factions())
        return 1 + sizeof(wgr_live) + sizeof(game.world_player_faction);
    return world_game_rules_is_default(&wgr_live) ? 0 : 1 + sizeof(wgr_live);
}

void world_game_rules_save(uint8_t *buf)
{
    buf[0] = WGR_SAVE_MAGIC_VERSION;
    memcpy(buf + 1, &wgr_live, sizeof(wgr_live));
    if (wgr_has_player_factions())
        memcpy(buf + 1 + sizeof(wgr_live), game.world_player_faction, sizeof(game.world_player_faction));
}

TbBool world_game_rules_load(const uint8_t *buf, size_t len)
{
    memset(&wgr_live, 0, sizeof(wgr_live));
    memset(game.world_player_faction, 0, sizeof(game.world_player_faction));
    if (len < 1 || (buf[0] != 1 && buf[0] != WGR_SAVE_MAGIC_VERSION))
        return false;
    /* v1 placed the per-seat faction bytes immediately after the old rules. */
    const size_t bytes = buf[0] == 1 ? offsetof(struct WorldGameRules,generation) : sizeof(wgr_live);
    memcpy(&wgr_live, buf + 1, min(len - 1, bytes));
    if (len >= 1 + bytes + sizeof(game.world_player_faction))
        memcpy(game.world_player_faction, buf + 1 + bytes, sizeof(game.world_player_faction));
    wgr_next_set = false;
    game.world_game_rules = wgr_live;
    wgr_log(&wgr_live);
    return true;
}

void world_game_rules_reset(void)
{
    memset(&wgr_live, 0, sizeof(wgr_live));
    memset(game.world_player_faction, 0, sizeof(game.world_player_faction));
    game.world_game_rules = wgr_live;
}

/** The world's rules: this machine's when it runs the world, else the server's from the game state. */
static const struct WorldGameRules *wgr(void)
{
    if (netstate_is_client()) /* mp: net */ /* (the server's rules, streamed) */
        return &game.world_game_rules;
    return &wgr_live;
}

TbBool dm_general_on(const struct WorldGameRules *rules, enum DmGeneralRule option)
{
    const uint8_t flags = (rules ? rules : wgr())->v[DmResultIndex];
    return option == DmFriendlyFire ? (flags & DmFireOn) != 0 : (flags & DmAssistOff) == 0;
}

void dm_set_general(struct WorldGameRules *rules, enum DmGeneralRule option, TbBool enabled)
{
    const uint8_t mask = option == DmFriendlyFire ? DmFireOn : DmAssistOff;
    uint8_t flags = rules->v[DmResultIndex];
    if (option == DmFriendlyFire ? enabled : !enabled) flags |= mask;
    else flags &= ~mask;
    rules->v[DmResultIndex] = (int8_t)flags;
}

unsigned dm_live_profile(void)
{
    return wgr()->reserved;
}

TbBool dm_event_disabled(enum DmEvent event)
{
    return dm_match_active() && !dm_event_on(wgr(), event);
}

int dm_live_realms(void)
{
    return dm_realm_count(dm_live_profile());
}

unsigned dm_eliminated(void)
{
    const uint8_t lo = wgr()->v[DmOutIndex], hi = wgr()->v[DmOutHighIndex];
    return (lo & 0x7fu) | ((hi & 0x7fu) << 7) | ((lo & 0x80u) << 7) | ((hi & 0x80u) << 8);
}

void dm_record_eliminations(unsigned mask)
{
    /* mp: server */
    if (!dm_match_active() || netstate_is_client())
        return;
    mask |= dm_eliminated();
    wgr_live.v[DmOutIndex] = (int8_t)((mask & 0x7fu) | ((mask >> 7) & 0x80u));
    wgr_live.v[DmOutHighIndex] = (int8_t)(((mask >> 7) & 0x7fu) | ((mask >> 8) & 0x80u));
    game.world_game_rules = wgr_live;
}

TbBool dm_match_active(void)
{
    return world_mode_active() && dm_is_match(dm_live_profile());
}

/* The fixed Treasury entry uses only its low nibble. Keep the GRL1
 * layout and use an opt-out bit so older setups show resources. */
enum { DmTreasury = 0, DmHideResources = 0x40 };

TbBool dm_resources_shown(const struct WorldGameRules *rules)
{
    return !((rules ? rules : wgr())->item[DmTreasury] & DmHideResources);
}

void dm_set_resources_shown(struct WorldGameRules *rules, TbBool shown)
{
    if (shown) rules->item[DmTreasury] &= ~DmHideResources;
    else rules->item[DmTreasury] |= DmHideResources;
}

TbBool world_uses_endless_rules(void)
{
    return world_mode_active() && !dm_classic_active();
}

TbBool dm_classic_active(void)
{
    return dm_match_active() && dm_rules_classic(wgr());
}

TbBool dm_endless_active(void)
{
    return dm_match_active() && !dm_rules_classic(wgr());
}

enum DmOutcome dm_match_result(void)
{
    if (!dm_match_active())
        return DmO_Invalid;
    const int result = wgr()->v[DmResultIndex] & DmOutcomeMask;
    return (result >= DmO_Won && result <= DmO_Draw) ? result : DmO_Playing;
}

void dm_match_finish(enum DmOutcome outcome)
{
    /* mp: server */
    if (outcome < DmO_Won || outcome > DmO_Draw || dm_match_result() != DmO_Playing || netstate_is_client())
        return;
    wgr_live.v[DmResultIndex] = (wgr_live.v[DmResultIndex] & ~DmOutcomeMask) | outcome;
    game.world_game_rules = wgr_live;
    SYNCLOG("Deathmatch: match ended, player zero outcome %d", (int)outcome);
}

const struct WgOptions *world_generation_options(void)
{
    return &wgr()->generation;
}

void world_set_player_faction(PlayerNumber p, int faction)
{
    if ((p < 0) || (p >= PLAYERS_MAX))
        return;
    game.world_player_faction[p] = (uint8_t)((faction == WgrF_Undead) ? (WgrF_Undead + 1) : (WgrF_Keeper + 1));
}

TbBool world_undead_faction(void)
{
    if (!world_mode_active())
        return false;
    if (!netstate_dedicated() && (my_player_number < PLAYERS_MAX) &&
        (game.world_player_faction[my_player_number] != 0))
        return (game.world_player_faction[my_player_number] == (uint8_t)(WgrF_Undead + 1));
    return wgr()->faction == WgrF_Undead;
}

TbBool world_undead_player(PlayerNumber p)
{
    if (!world_mode_active() || (p < 0) || (p >= PLAYERS_MAX) || (!dm_match_active() && !world_player_is_human(p)))
        return false;
    if (game.world_player_faction[p] != 0)
        return (game.world_player_faction[p] == (uint8_t)(WgrF_Undead + 1));
    return wgr()->faction == WgrF_Undead;
}

TbBool world_any_undead_player(void)
{
    if (!world_mode_active())
        return false;
    if (wgr()->faction == WgrF_Undead)
        return true;
    for (PlayerNumber p = 0; p < PLAYERS_MAX; p++)
        if (game.world_player_faction[p] == (uint8_t)(WgrF_Undead + 1))
            return true;
    return false;
}

int world_game_rule(int rule)
{
    if (dm_classic_active() && (rule == WgrR_Seasons || rule == WgrR_WallBreak)) return 0;
    return world_game_rules_choice_of(wgr(), rule);
}

/******************************************************************************/
/* What the systems ask */

long world_rules_day_pct(void)
{
    static const long pct[3] = {50, 100, 200};
    return pct[world_game_rule(WgrR_DayLength)];
}

int world_rules_safe_every(void)
{
    static const int every[4] = {0, 2, 3, 5};
    return every[world_game_rule(WgrR_SafeDays)];
}

int world_rules_raid_chance(void)
{
    static const int chance[4] = {0, 25, 50, 80};
    return chance[world_game_rule(WgrR_Raids)];
}

int world_rules_siege_every(void)
{
    static const int every[5] = {0, 5, 10, 15, 20};
    return every[world_game_rule(WgrR_Sieges)];
}

TbBool world_rules_wild_packs(void)
{
    return world_game_rule(WgrR_WildPacks) != 0;
}

long world_rules_boss_pct(void)
{
    static const long pct[4] = {0, 50, 100, 200};
    return pct[world_game_rule(WgrR_Bosses)];
}

TbBool world_rules_seasons(void)
{
    return world_game_rule(WgrR_Seasons) != 0;
}

TbBool world_rules_raid_walls(void)
{
    const int c = world_game_rule(WgrR_WallBreak);
    return (c == 1) || (c == 3);
}

TbBool world_rules_beetle_walls(void)
{
    const int c = world_game_rule(WgrR_WallBreak);
    return (c == 2) || (c == 3);
}

TbBool world_rules_alarm_bells(void)
{
    return world_game_rule(WgrR_AlarmBells) != 0;
}

/** A slider's factor: x2..x10 right of Default, a half..a tenth left of it (num / den). */
static void wgr_factor(int rule, long *num, long *den)
{
    const int steps = world_game_rule(rule) - (int)wgr_info[rule].def;
    *num = 1;
    *den = 1;
    if (steps > 0)
        *num = 2L * (long)min(steps, 5);
    else if (steps < 0)
        *den = 2L * (long)min(-steps, 5);
}

static long wgr_scaled(int rule, long value)
{
    long num, den;
    wgr_factor(rule, &num, &den);
    if ((num == 1) && (den == 1))
        return value;
    const long v = value * num / den;
    return ((v <= 0) && (value > 0)) ? 1 : v;
}

long world_rules_gold(PlayerNumber plyr_idx, long gold)
{
    if (!world_endless_active() || (gold <= 0) || !world_player_is_human(plyr_idx))
        return gold;
    if (world_rules_gold_unlimited(plyr_idx))
        return gold * 10;
    return wgr_scaled(WgrR_Gold, gold);
}

TbBool world_rules_gold_unlimited(PlayerNumber plyr_idx)
{
    return world_endless_active() && world_player_is_human(plyr_idx) &&
        (world_game_rule(WgrR_Gold) == wgr_info[WgrR_Gold].nch - 1);
}

int world_rules_hunger_step(const struct Thing *creatng)
{
    if (!world_uses_endless_rules() || !world_player_is_human(creatng->owner))
        return 1;
    switch (world_game_rule(WgrR_Hunger))
    {
    case 0: return 0;                                                         /* Disabled */
    case 1: return ((game.play_gameturn + creatng->index) % 4 == 0) ? 1 : 0;  /* -x4 */
    case 2: return ((game.play_gameturn + creatng->index) % 2 == 0) ? 1 : 0;  /* -x2 */
    case 4: return 2;
    case 5: return 4;
    default: return 1;
    }
}

long world_rules_player_xp(PlayerNumber plyr_idx, long xp)
{
    if (!world_uses_endless_rules() || !world_player_is_human(plyr_idx))
        return xp;
    return wgr_scaled(WgrR_PlayerXp, xp);
}

long world_rules_train_xp(PlayerNumber plyr_idx, long xp)
{
    if (!world_uses_endless_rules() || !world_player_is_human(plyr_idx))
        return xp;
    return wgr_scaled(WgrR_CreatureXp, xp);
}

int world_rules_risen_cap(int kind)
{
    return world_game_rules_risen_cap_in(wgr(), kind);
}

int world_rules_creature_cap(void)
{
    return world_game_rules_number_in(wgr(), WgrN_CreatureCap);
}

int world_rules_creatures_per_portal(void)
{
    return world_game_rules_number_in(wgr(), WgrN_PerPortal);
}

int world_rules_creature_start(void)
{
    if (dm_is_match(dm_live_profile())) return world_rules_creature_cap();
    return min(WGR_CAP_START, world_rules_creature_cap());
}

int world_rules_creature_cap_with_in(const struct WorldGameRules *r, int portals)
{
    const long cap = world_game_rules_number_in(r, WgrN_CreatureCap);
    if (r && dm_is_match(r->reserved)) return (int)cap;
    const long n = (long)WGR_CAP_START + (long)world_game_rules_number_in(r, WgrN_PerPortal) * (long)max(portals - 1, 0);
    return (int)min(n, cap);
}

int world_rules_creature_cap_with(int portals)
{
    return world_rules_creature_cap_with_in(wgr(), portals);
}

TbBool world_recruit_on(int recruit)
{
    if (recruit < 0 || recruit > DmReaper) return false;
    if (!dm_match_active())
        return recruit >= Ur_Count || world_rules_item_on(world_undead_rule(recruit));
    if (recruit == Ur_Vampire)
        return world_rules_item_on(world_game_rules_item_find(WgrI_Creature,"VAMPIRE"));
    return !(wgr()->item[world_undead_rule(recruit)] & DmRecruitOff);
}

TbBool world_rules_item_on(int k)
{
    return world_game_rules_item_on_in(wgr(), k);
}

int world_rules_item_how(int k)
{
    return world_game_rules_item_how_in(wgr(), k);
}

/******************************************************************************/
#ifdef __cplusplus
}
#endif
