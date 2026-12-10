/******************************************************************************/
// Endless Keeper - a world's Game Rules (Create World's Game Rules screen)
/******************************************************************************/
/** @file world_game_rules.h
 *     A world's own Game Rules (2026-12-10, the user: Create World's "Game Rules" with General, World and Creatures
 *     tabs and a Rooms, Spells, Doors & Traps page): chosen on Create World, kept in the world's save (GRL1) and
 *     decided by the machine that runs the world, so an Online world plays by its creator's rules.
 */
/******************************************************************************/
#ifndef WORLD_GAME_RULES_H
#define WORLD_GAME_RULES_H

#include "bflib_basics.h"
#include "globals.h"

#ifdef __cplusplus
extern "C" {
#endif

struct Thing;

#define WGR_RULES 16
#define WGR_ITEMS 64
#define WGR_RISEN 3
#define WGR_RISEN_DEFAULT 4
#define WGR_RISEN_MAX 99
#define WGR_CHOICES 12

/** A world's rules. Every field's 0 is Endless Keeper's own rule (a world saved before the rules, or a zeroed game
 *  state, plays as before). */
struct WorldGameRules {
    int8_t v[WGR_RULES];            /* each rule's choice, as steps from its default (enum WgrRule) */
    uint8_t risen_free[WGR_RISEN];  /* 1: that kind has no limit (Vampires, Skeletons, Ghosts) */
    int8_t risen_cap[WGR_RISEN];    /* the limit, as steps from WGR_RISEN_DEFAULT */
    uint8_t item[WGR_ITEMS];        /* bits 0-1: availability (WgrA_*), bits 2-3: how it comes (WgrH_*) */
    uint8_t spare[2];
};

enum WgrRule {
    WgrR_DayLength = 0, WgrR_SafeDays, WgrR_Raids, WgrR_Sieges, WgrR_WildPacks, WgrR_Bosses, WgrR_Seasons,
    WgrR_WallBreak, WgrR_AlarmBells, WgrR_Gold, WgrR_PlayerXp, WgrR_Hunger, WgrR_CreatureXp,
    WgrR_Count
};
enum WgrTab { WgrT_General = 0, WgrT_World, WgrT_Creatures };
enum WgrKind { WgrK_Choice = 0, WgrK_Toggle, WgrK_Slider };
enum WgrAvail { WgrA_Endless = 0, WgrA_On, WgrA_Off };
enum WgrHow { WgrH_Endless = 0, WgrH_Unlocked, WgrH_Researched };
enum WgrItemKind { WgrI_Room = 0, WgrI_Spell, WgrI_Door, WgrI_Trap };

struct WgrRuleInfo {
    uint8_t tab, kind, nch, def;
    const char *label;
    const char *tip;
    const char *ch[WGR_CHOICES];
};

struct WgrItemInfo {
    uint8_t kind;        /* enum WgrItemKind */
    uint8_t kit;         /* Endless Keeper gives it at the start */
    uint8_t banned;      /* off in Endless Keeper (no book teaches it) */
    const char *name;    /* its config name */
    const char *label;
};

const struct WgrRuleInfo *world_game_rules_info(int rule);
int world_game_rules_item_count(void);
const struct WgrItemInfo *world_game_rules_item_info(int k);
/** The item of that kind and config name (-1: none). */
int world_game_rules_item_find(int kind, const char *name);

/* the rules being chosen on Create World (the menu's own) */
struct WorldGameRules *world_game_rules_draft(void);
void world_game_rules_draft_reset(void);
int world_game_rules_choice_of(const struct WorldGameRules *r, int rule);
void world_game_rules_set_choice(struct WorldGameRules *r, int rule, int choice);
TbBool world_game_rules_item_on_in(const struct WorldGameRules *r, int k);
int world_game_rules_item_how_in(const struct WorldGameRules *r, int k);
int world_game_rules_risen_cap_in(const struct WorldGameRules *r, int kind); /* -1: no limit */
TbBool world_game_rules_is_default(const struct WorldGameRules *r);
/** As text for the built-in server's command line (-worldrules), and back. */
void world_game_rules_to_text(const struct WorldGameRules *r, char *buf, size_t len);
TbBool world_game_rules_from_text(const char *s, struct WorldGameRules *r);
/** The next new world's rules (NULL: Endless Keeper's own); -worldrules gives them as text. */
void world_game_rules_set_next(const struct WorldGameRules *r);
void world_game_rules_set_next_text(const char *s);

/* the world's rules (on the machine that runs it; a joined game reads the server's from the game state) */
void world_game_rules_new_world(void);
void world_game_rules_turn(void);
size_t world_game_rules_save_size(void);
void world_game_rules_save(uint8_t *buf);
TbBool world_game_rules_load(const uint8_t *buf, size_t len);
void world_game_rules_reset(void);
int world_game_rule(int rule);   /* the world's choice (an index into its info's ch[]) */

/* what the systems ask */
long world_rules_day_pct(void);           /* the day's and the night's length in percent of Endless Keeper's */
int world_rules_safe_every(void);         /* every n-th day is a safe day (0: never) */
int world_rules_raid_chance(void);        /* percent */
int world_rules_siege_every(void);        /* 0: never */
TbBool world_rules_wild_packs(void);
long world_rules_boss_pct(void);          /* the World Boss's countdown in percent of 24 hours (0: no World Boss) */
TbBool world_rules_seasons(void);
TbBool world_rules_raid_walls(void);
TbBool world_rules_beetle_walls(void);
TbBool world_rules_alarm_bells(void);
long world_rules_gold(PlayerNumber plyr_idx, long gold);   /* gold mined, by the world's rule */
TbBool world_rules_gold_unlimited(PlayerNumber plyr_idx);  /* gold seams never run out */
int world_rules_hunger_step(const struct Thing *creatng);  /* how much its hunger grows this turn */
long world_rules_player_xp(PlayerNumber plyr_idx, long xp);
long world_rules_train_xp(PlayerNumber plyr_idx, long xp);
int world_rules_risen_cap(int kind);      /* -1: no limit */
TbBool world_rules_item_on(int k);
int world_rules_item_how(int k);

#ifdef __cplusplus
}
#endif
#endif
