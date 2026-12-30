/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_progress.h
 *     Endless world: progression by research books.
 * @par Purpose:
 *     A human keeper starts with the Treasury, Lair and Hatchery, Summon Imp and Possession (the engine adds Hand and
 *     Slap). Everything else is learnt from research books found in reward caves and hero fortresses, dropped by
 *     destroyed keepers and carried by raid parties. Each book keeps its source Circle.
 *     Library and Training Room come first. The next books roll two distinct lore choices, each a new
 *     research opportunity or progress towards a specific upgrade. Exhausted pools give a boon.
 * @par Turned on by:
 *     ENDLESS_PROGRESSION(1) in the level script (2: books teach their first option at once), for new runs. A save
 *     without the progression section plays as before.
 */
/******************************************************************************/
#ifndef DK_WORLD_PROGRESS_H
#define DK_WORLD_PROGRESS_H

#include "bflib_basics.h"
#include "globals.h"
#include "world_keeper_record.h"

#ifdef __cplusplus
extern "C" {
#endif

struct Thing;
struct PlayerInfo;
struct WgStructRef;

#define WORLD_BOOK_KIND_FIRST 136   /* 128 + 8 * grade + biome: grades 1-5, biomes 0-7 */
#define WORLD_LORE_KIND_FIRST 200   /* 200 + item */
#define WORLD_HERO_BOOK_FIRST 176   /* five outpost cover colours */
#define WORLD_OUTPOST_BOOK_KIND 180 /* a heroes' spellbook, from an outpost's heart */
#define WORLD_LEVELUP_KIND_FIRST 184 /* 184 + entry: a lore book that raises a room's or a spell's level (to 195) */

/** ENDLESS_PROGRESSION(mode): mode 1 draft (choose 1 of 2), 2 automatic. For the level being loaded. */
void world_progress_request(int mode);
void world_progress_level_start(void);
void world_progress_level_end(void);
TbBool world_progress_active(void);
/** Endless-only part of progression: research books, lore, raid books and AI copying. False in Deathmatch. */
TbBool world_progress_books_active(void);
/** May a spell book teach this keeper its spell (taken from another keeper, or in a claimed Library)? Not a human keeper
 *  with the progression on who hasn't learnt it by research books (2026-11-18). */
TbBool world_progress_book_teaches(PlayerNumber plyr_idx, PowerKind pwkind);
/** Endless: a keeper whose Library is captured keeps a spell whose last book it held there (2026-12-12). */
TbBool world_progress_keeps_captured_spell(PlayerNumber plyr_idx, PowerKind pwkind);
/** The first world turn of a new run: every human keeper gets the starting kit; book tooltips. */
void world_progress_first_turn(void);
/** A player joined the running world: the starting kit, unless that seat had it. */
void world_progress_new_player(PlayerNumber plyr_idx);
/** Allows world_progress_new_player() to re-apply the starting kit after a multiplayer faction pick. */
void world_progress_reapply_kit(PlayerNumber plyr_idx);
/** Each world turn (server or single player): test hooks. */
void world_progress_turn(void);
/** A computer keeper just set up: its rooms, spells, traps and doors are the nearest human keeper's. */
void world_progress_keeper_set_up(PlayerNumber plyr_idx);
/** An enemy keeper's rooms, spells, traps and doors at least human h's levels + all_levels (+ grow_levels for its
 *  Training Room, spells and traps), each at most its top; how many were raised. */
int world_progress_keeper_raise(PlayerNumber c, PlayerNumber h, int all_levels, int grow_levels);
/** A thin client's turn: its test hook (reading books goes through packets). */
void world_progress_client_turn(void);

/** Placement in a fresh chunk: how many books a structure holds (0-2) and their kind. Seeded by the world seed and
 *  the structure, so a seed always places the same books. `guaranteed`: one of the two reward caves nearest the
 *  start (always one book). */
int world_progress_books_of(const struct WgStructRef *ref, uint64_t world_seed, TbBool guaranteed, uint8_t *box_kind);
/** The object model of a research book (0 when the map pack doesn't have it). */
ThingModel world_progress_book_model(void);
/** Is it a research or lore book (read by a click: world_progress_activate)? */
TbBool world_progress_is_book(const struct Thing *thing);
/** Format a localized Endless book tooltip for the viewer, or use the game's default if false. */
TbBool world_progress_book_tip(const struct Thing *thing, char *out, size_t size);
/** Registers the built-in icons (custom_sprites.c, with the other built-in icons). */
void world_progress_register_icons(void);
/** The full map's icon for this thing when it differs from its object's MapIcon (a level-up lore book: its own icon,
 *  not the Special box's), else 0. */
long world_progress_map_icon(const struct Thing *thing);
/** Does this power or room stay off in endless worlds (Destroy Walls, Armageddon, Disease, the Scavenger Room)? */
TbBool world_progress_power_banned(PowerKind pwkind);
TbBool world_progress_room_banned(RoomKind rkind);
/** Endless research books are drawn in their grade's colour (1 white, 2 green, 3 blue, 4 red, 5 purple), lore books
 *  in the colour of the tier of what they teach (the user, 2026-11-20: to tell them from ordinary spellbooks). The
 *  remap table to draw the thing with, with the light `shade` (0-31, rounded to 4 levels; 32 or more: none) on it, or
 *  NULL. The tables are kept: the same few are handed out every time (OpenGL keeps each as a row of a 128-row table). */
const unsigned char *world_book_draw_remap(const struct Thing *thing, int shade);
/** A research book's kind for a grade and biome. */
uint8_t world_progress_book_kind(int grade, int biome);
/** A special box was clicked: reads it when it is a research or lore book (true: handled). */
TbBool world_progress_activate(struct Thing *thing, struct PlayerInfo *player);
/** Books dropped on the map (a destroyed keeper's grimoires). */
void world_progress_drop_books(MapSubtlCoord stl_x, MapSubtlCoord stl_y, int circle, int biome, int count);
/** A heroes outpost's heart fell: its spellbook lies there. */
void world_progress_drop_outpost_book(MapSubtlCoord stl_x, MapSubtlCoord stl_y);
struct Room;
/** Endless worlds: an Increase Level or Steal Hero box an imp puts in a Library fuses with one of the same kind
 *  there (up to WORLD_BOX_MAX_UPGRADES upgrades, then a second box starts). */
#define WORLD_BOX_MAX_UPGRADES 10

/** Levels earned by work and duplicate lore. */
enum WorldRoomBonus {
    WRB_LairHeal = 0,
    WRB_HatcheryHunger,
    WRB_HatcheryHeal,
    WRB_TrainingXp,
    WRB_LibraryResearch,
    /* Amenity Mastery (2026-11-11) */
    WRB_TreasuryPay,       /* percent less pay */
    WRB_WorkshopSpeed,     /* percent more manufacture */
    WRB_PrisonSkeleton,    /* percent sooner a prisoner starves */
    WRB_TortureConvert,    /* percent sooner a tortured creature converts */
    WRB_GraveyardCorpses,  /* corpses fewer for a vampire */
    WRB_BarracksMixed,     /* 1: creatures that dislike each other group; 2: the Horned Reaper groups with anyone */
    WRB_COUNT
};
/** Amenity Mastery: a keeper's level of a trap (1 for a trap without levels), and what the level gives. */
enum WorldTrapBonus {
    WTB_DamagePercent = 0,
    WTB_Shots,
    WTB_AreaPercent,
    WTB_Special,           /* the trap's own extra */
};
int world_trap_level(PlayerNumber plyr_idx, int trap_kind);
int world_trap_bonus(PlayerNumber plyr_idx, int trap_kind, enum WorldTrapBonus what);
/** The Barracks' level. In endless worlds a Barracks party (made when its leader is possessed) does not mix lair
 *  enemies, and the Horned Reaper only joins his own kind, until the room's level allows it. */
TbBool world_barracks_may_group(const struct Thing *a, const struct Thing *b);
/** A gas cloud hurt a creature: a Poison Gas Trap of a high enough level leaves a lasting poison. */
void world_trap_gas_hit(const struct Thing *efftng, struct Thing *creatng, HitPoints damage);
/** The Lightning Trap's bolt struck `first`: the extra bolts its level gives. */
void world_trap_lightning_extras(struct Thing *shotng, struct Thing *first, HitPoints damage, long range, long spacing, long effect_id);
/** The Workshop's work goes into a trap's next level (true while it does). */
TbBool world_trap_level_manufacture(PlayerNumber plyr_idx);
/** Levels by time (2026-11-22): the speed the Library (where 0) or the Workshop (1) works at now, in hundredths (100 =
 *  1x, 0: nobody working), and how many work there. */
int world_level_speed(PlayerNumber plyr_idx, int where, int *workers);
/** Test hooks: `seconds` of 1x work into the entry the Library levels now. */
void world_level_test_time(PlayerNumber plyr_idx, long seconds);
/** The same for the Workshop: into the trap or door it levels now. */
void world_workshop_test_time(PlayerNumber plyr_idx, long seconds);
/** The entry the Library's research levels now (the keeper's choice, else the Training Room, else the first that can
 *  still grow); -1 none. */
int world_level_focus(PlayerNumber plyr_idx);
/** Game state: what a keeper's Library levels (a computer keeper's choice); false if the entry can't grow now. */
TbBool world_level_set_focus(PlayerNumber plyr_idx, int entry);
/** Game state: the keeper chose the entry the Library levels (packets.c, PckA_WorldLevelFocus); or, from
 *  WRL_LEVEL_SWITCH + where * 2 + on, switched the Library's (where 0) or the Workshop's (1) upgrading on or off. */
void world_level_focus_packet(PlayerNumber plyr_idx, int entry);
#define WRL_LEVEL_SWITCH 200
#define WRL_DM_RESEARCH 300
struct ResearchVal;
const struct DmResearchInfo *world_dm_research_info(const struct ResearchVal *rv);
/** The most gold a keeper holds in an endless world (the user, 2026-12-05). */
#define WORLD_GOLD_CAP 999999
/** How much more gold the keeper's treasury may take (a large number outside endless worlds or for non-keepers). */
GoldAmount world_gold_room_left(PlayerNumber plyr_idx);
/** The keeper holds WORLD_GOLD_CAP: its Imps neither dig gold nor bring gold to its Treasury until it holds less. */
TbBool world_gold_capped(PlayerNumber plyr_idx);
/** The keeper's Library (where 0) or Workshop (1) upgrades (the windows' switch, on at first; 2026-12-05). Off: its
 *  workers ignore the leveling job and only research or manufacture, which stay free. */
TbBool world_leveling_on(PlayerNumber plyr_idx, int where);
/** The trap or door the Workshop's work levels now (the keeper's choice in the Workshop's window, else the one it
 *  makes); -1 none. */
int world_workshop_focus(PlayerNumber plyr_idx);
/** Active upgrade shared by the keeper's libraries or workshops. -1 when idle. */
int dm_upgrade_percent(PlayerNumber player, TbBool workshop);
/** Deathmatch: has the current Library research's gold cost been paid? */
TbBool world_dm_research_is_paid(PlayerNumber plyr_idx);
/** Deathmatch: charge the current Library research's gold cost once; false if it cannot be paid. */
TbBool world_dm_research_pay(PlayerNumber plyr_idx);
/** Deathmatch: localized name of the object the Library researches now (empty when none). */
const char *world_dm_research_name(PlayerNumber plyr_idx, char *buf, size_t size);
/** A trap's or door's Workshop level for its keeper (1 when it has no levels or outside endless worlds). */
int world_trapdoor_level(PlayerNumber plyr_idx, ThingClass cls, ThingModel model);
/** A door's health at its keeper's level of that door (the Workshop's levels, 2026-12-01). */
HitPoints world_door_level_health(PlayerNumber plyr_idx, int door_kind, HitPoints base);
/** The Alarm Trap's levels: an intruder set it off (activate_trap); the seconds it slows at a level, how much farther
 *  (percent) the alarm calls at a level and at its keeper's level. */
struct Thing;
void world_trap_alarm_caught(const struct Thing *traptng, struct Thing *creatng);
int world_alarm_slow_seconds_at(int level);
int world_alarm_reach_at(int level);
int world_alarm_reach_percent(PlayerNumber plyr_idx);
/** The leveling windows (world_level_window.c): the Library's rooms (which 0) or spells (1), the Workshop's traps (2)
 *  or doors (3), with levels. */
struct WorldLevelEntry {
    int entry;       /* the Amenity Mastery entry */
    int kind_class;  /* 0 a room, 1 a spell, 2 a trap, 3 a door */
    int kind;        /* its room or power kind */
    const char *label;
    TbBool owned;
    int level, top;
    long bar, need;  /* the bar towards the next level (need 0 at the top) */
    TbBool focus;    /* the Library's research (the Workshop's work) levels it now */
    TbBool chosen;   /* the keeper chose it */
};
int world_level_entries(PlayerNumber plyr_idx, int which, struct WorldLevelEntry *out, int max_entries);
/** An English research label received in a client-side recommendation. */
const char *world_progress_display_label(const char *label);
const char *world_level_entry_label(const struct WorldLevelEntry *entry);
#define WORLD_LEVEL_LINE 256
/** What each level of an entry gives, a line each (line i is level i + 2, but for the Training Room's two lines). */
int world_level_entry_lines(PlayerNumber plyr_idx, int entry, char (*lines)[WORLD_LEVEL_LINE], int max_lines);
/** The creature levels a keeper's creatures may reach: 5 x the Training Room's level, up to 100. */
int world_creature_level_cap(PlayerNumber plyr_idx);
/** A room's (class 0), spell's (1) or trap's (2) mastery bar for the panel: false when it has none to show. */
TbBool world_amenity_bar(PlayerNumber plyr_idx, int kind_class, int kind, int *xp, int *need);
/** A book came out of a frozen chunk: it is stamped with the circle it lies in, if it has none. */
void world_progress_book_thawed(struct Thing *thing);
/** The mastery bars, kept in the world save's extras (AMX1). */
void world_amenity_reset(void);
size_t world_amenity_save_size(void);
void world_amenity_save(uint8_t *buf);
TbBool world_amenity_load(const uint8_t *buf, size_t len);
/** The percent a keeper's room level adds (0 outside endless worlds). */
int world_room_bonus(PlayerNumber plyr_idx, enum WorldRoomBonus what);
/** Spell levels, from duplicate books like the rooms'. Disease is off in endless worlds. */
enum WorldPowerBonus {
    WPB_ImpLevels = 0,  /* levels the new imp gets on top */
    WPB_SightRadius,    /* percent */
    WPB_SpeedEffect,    /* percent */
    WPB_ConcealTurns,   /* game turns */
    WPB_HealTop,        /* the strongest cast's healing (0: as configured) */
    WPB_LightningDamage,/* percent */
    WPB_ProtectArmour,  /* percent */
    WPB_ProtectTurns,   /* game turns */
    WPB_COUNT
};
int world_power_bonus(PlayerNumber plyr_idx, enum WorldPowerBonus what);
/** Lightning Strike's damage multiplier from its level, in thousandths (matched to creature levels, 2026-12-14). */
long world_lightning_level_permille(PlayerNumber plyr_idx);
/** For the rule test "curve": the multipliers (thousandths) of the trap (0), door (1) and Lightning (2) levels. */
long world_level_curve_test_mult(int what, int level);
int world_level_curve_test_top(int what);
/** The keeper whose power is being cast right now (-1 otherwise): Heal and the longer Conceal and Protect count only
 *  for a keeper's own casts, not for creatures casting the same spells. */
extern PlayerNumber world_power_caster;
/** Extra game turns a keeper's spell level gives a spell cast with that keeper's power (Conceal, Protect). */
int world_spell_extra_turns(PlayerNumber plyr_idx, int spell_idx);
/** Heal: the healing of a cast at power_level, as the keeper's Heal level has it. */
long world_heal_amount(PlayerNumber plyr_idx, long configured, const int32_t *strengths, int count);
/** The Temple's "complete research": finishes the room or spell level the Library researches, if any. */
TbBool world_room_level_sacrifice(PlayerNumber plyr_idx);
/** The number on a spell's panel icon (as world_room_level_badge). */
TbBool world_power_level_badge(PlayerNumber plyr_idx, int pwkind, int *number, TbBool *reached);
/** The number on a trap's panel icon (as world_room_level_badge; grey: the Workshop builds it next). */
TbBool world_trap_level_badge(PlayerNumber plyr_idx, int trkind, int *number, TbBool *reached);
/** The number on a room's panel icon: the next level, grey (allowed, not researched yet), or the level reached, white
 *  (the last one allowed). False: no number. */
TbBool world_room_level_badge(PlayerNumber plyr_idx, int rkind, int *number, TbBool *reached);
/** The Library working on a room's next level (next in line after the research in progress): true while it does,
 *  and the research of that turn is the level's. */
TbBool world_room_level_research(PlayerNumber plyr_idx);
/** The Library's research bar while it researches a room's level (false: none). */
TbBool world_room_level_research_bar(PlayerNumber plyr_idx, int *required, int *progress);
void world_progress_box_shelved(struct Thing *thing, struct Room *room);
/** How many times a box works: 1 + its upgrades (endless worlds' Increase Level and Steal Hero boxes), else 1. */
int world_progress_box_power(const struct Thing *thing);
/** A raid or Siege carries a book with the Circle that determined its difficulty. */
void world_progress_raid(PlayerNumber plyr_idx, long day, int raid_idx, int circle);
/** A raid on a player is over (its heroes dead or gone): a book it still carried is gone with it. */
void world_progress_raid_over(PlayerNumber plyr_idx);
/** A creature died: a raid hero drops its party's book. */
void world_progress_creature_died(struct Thing *creatng);

/** The progression's state for the world save ("PRG1" section): size, write, read. */
size_t world_progress_save_size(void);
void world_progress_save(uint8_t *buf);
TbBool world_progress_load(const uint8_t *buf, size_t len);

/* Player levels (endless worlds): 1000 XP for every keeper or heroes heart a player destroys; level 10 at most. */
#define WORLD_PLAYER_LEVEL_MAX 262 /* (2026-11-27: the Pentagram, world_pentagram.c: the whole web at 261, the Heart at 262) */
/** A heart took damage from a player (shots, explosions): who hit it last gets it when it goes. */
void world_heart_hit(const struct Thing *heartng, PlayerNumber by);
/** A heart is destroyed: who hit it last gets the XP. */
void world_heart_destroyed(const struct Thing *heartng);
uint32_t world_player_xp(PlayerNumber plyr_idx);
void world_set_player_xp(PlayerNumber plyr_idx, uint32_t xp);
int world_player_level(PlayerNumber plyr_idx);
/** Every machine's turn (presentation): level-ups and creatures unlocked are announced. */
void world_progress_present(void);
/** Hold an earned Demon Spawn evolution until the Dragon gate opens. */
TbBool world_progress_growth_waits(const struct Thing *thing);
/** A new world, a load, the end: no XP, nothing seen yet. */
void world_levels_reset(void);
/* A player's record kept with the world: struct WorldPlayerStats (world_keeper_record.h, in struct Game). */
const struct WorldPlayerStats *world_player_stats(PlayerNumber plyr_idx);
void world_set_player_stats(PlayerNumber plyr_idx, const struct WorldPlayerStats *st);
void world_player_played_turn(PlayerNumber plyr_idx);
/** The XP at which a player level begins (level 1: 0). */
uint32_t world_player_level_xp(int level);
/* The Keeper panel's statistics (struct WorldPlayerStats), counted on the simulating machine. */
void world_record_heart_lost(const struct Thing *heartng);
/** A creature died: a human keeper's kill counts as a hero or a creature killed. */
void world_record_kill(const struct Thing *victim, PlayerNumber killer);
/** A keeper's imps dug or mined out a slab: the farthest from its Heart is kept. */
void world_record_dug(PlayerNumber plyr_idx, MapSlabCoord slb_x, MapSlabCoord slb_y);
/** The Profile's portrait (a creature kind; the panel's packet). */
void world_record_portrait(PlayerNumber plyr_idx, ThingModel model);
/** Whether a keeper has ever had a creature of the kind (its portrait can be chosen). */
TbBool world_record_kind_seen(PlayerNumber plyr_idx, ThingModel model);
void world_record_turn(void);
size_t world_record_save_size(void);
void world_record_save(uint8_t *buf);
TbBool world_record_load(const uint8_t *buf, size_t len);
void world_record_reset(void);
/** XP from the server's admin (give <name> XP <amount>): levels follow. */
void world_add_player_xp(PlayerNumber plyr_idx, uint32_t xp);
void world_player_portal_captured(PlayerNumber plyr_idx, int biome);
/** Start again: the seat's research-book progression from zero, and with keep_record false (another player takes the
 *  seat) its XP (player level) and records too; the kit is given again when the seat next starts. */
void world_progress_seat_reset(PlayerNumber plyr_idx, TbBool keep_record);

/* Passive upgrades from levelling up (the rogue-like part, to come): kept by player (the seat's owner, its reconnect
   token; 0 in a single-player run), not by seat, so a player keeps them through "Start again". None exist yet: the
   store, its save section (PRK1) and the hooks are ready for them. */
#define WORLD_PERK_SLOTS 32
struct WorldPerks {
    uint64_t token;                   /* whose (0: the single-player keeper) */
    uint8_t level[WORLD_PERK_SLOTS];  /* each upgrade's level (0: not had) */
};
/** A player's upgrades (NULL when there are none and create is false). */
struct WorldPerks *world_perks_of(uint64_t token, TbBool create);
/** A seat starts (joins, or starts again): its player's upgrades take effect on its dungeon. */
void world_perks_seat_started(PlayerNumber plyr_idx);
/** A seat's player reached a level: where an upgrade will be given. */
void world_perks_level_reached(PlayerNumber plyr_idx, int level);
int world_perks_count(void);
/** A save from before worlds had keys: the upgrades' tokens become the world's (how many). */
int world_perks_tokens_to_key(void);
const struct WorldPerks *world_perks_entry(int i);
void world_perks_reset(void);

/** Endless worlds (the user, 2026-11-15): a creature's wage and what a room charges it (training, scavenging) grow by
 *  a percentage with every level, each level on the one before: base * (1 + percent/100)^exp_level (exp_level 0 is
 *  level 1). Wages and scavenging 2% a level; training 3% a level (the user, 2026-11-27: the Training Room's fee
 *  1% more a level than before). */
#define WORLD_PAY_PERCENT_A_LEVEL      2
#define WORLD_TRAINING_PERCENT_A_LEVEL 3
GoldAmount world_level_scaled_gold(GoldAmount base, int exp_level, int percent_a_level);

/* Imps (2026-11-15): a keeper has at most WORLD_MAX_IMPS; Create Imp is refused at that many. */
#define WORLD_MAX_IMPS 13
#define WORLD_MAX_IMPS_KEEPER 16 /* an enemy keeper's (the user, 2026-12-10: "16 Imps instead of 13") */
/** A player's Imp limit before the Pentagram's Swarm: WORLD_MAX_IMPS_KEEPER for an enemy keeper of a world, else
 *  WORLD_MAX_IMPS. */
int world_imp_cap_base(PlayerNumber plyr_idx);
/** The keeper's Imps now (its special diggers, as the dungeon counts them). */
int world_imp_count(PlayerNumber plyr_idx);
/** Create Imp, cast by this keeper: true when it is refused (the keeper has WORLD_MAX_IMPS); the keeper is told in its
 *  notifications (on a server: its own machine, by a notice). */
TbBool world_imp_cap_refuses(PlayerNumber plyr_idx, int power_kind);
/** A server's notice to this machine: true when it was the Imp cap's (shown here, not as chat). */
TbBool world_imp_net_notice(const char *text);

#ifdef __cplusplus
}
#endif
#endif
