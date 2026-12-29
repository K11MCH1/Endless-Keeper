/******************************************************************************/
/** @file world_keepsake.h
 *     Endless Keeper: the Keepsakes gems (2026-12-14 the diamonds; 2026-12-15 their grades, attributes, drops, each
 *     keeper's Inventory, Grade II, and the gems creatures wear: Attunement).
 */
/******************************************************************************/
#ifndef DK_WORLD_KEEPSAKE_H
#define DK_WORLD_KEEPSAKE_H

#include "bflib_basics.h"
#include "globals.h"

#ifdef __cplusplus
extern "C" {
#endif

struct Thing;
struct Room;
struct Event;
struct Coord3d;
struct CreatureControl;
struct WorldKeepsakeGem;
struct WorldKeepsakeSet;

/** A gem's combat stat (game_legacy.h WorldKeepsakeGem.stat). */
/* Ordinary damage uses (256 - Armour) / 256. Gems leave at least 26/256. */
#define WKS_ARMOUR_CAP 230L

enum WksStat {
    WksS_None = 0, WksS_Health, WksS_Strength, WksS_Armour, WksS_Defence, WksS_Dexterity, WksS_Luck, WksS_Count
};
/** A gem's passive (WorldKeepsakeGem.passive): Grade I rolls the first seven, Grade II the first twelve. */
enum WksPassive {
    WksP_None = 0, WksP_Lifesteal, WksP_AttackSpeed, WksP_FireRes, WksP_ElectricRes, WksP_GasRes, WksP_ArmourPierce,
    WksP_Knockback, WksP_Rupture, WksP_Displacement, WksP_SpellPower, WksP_Destruction, WksP_Hate,
    WksP_Regen, WksP_Retaliate, WksP_Execute, WksP_Frost, WksP_Mana,
    WksP_Critical, WksP_Thorns, WksP_Bloodlust, WksP_Resilience, WksP_Guardian,
    WksP_Cleave, WksP_Vampire, WksP_Echo, WksP_Unyielding, WksP_Corrupt,
    WksP_Chain, WksP_Reflect, WksP_Rage, WksP_Ward, WksP_Crush,
    WksP_Summon, WksP_LastStand, WksP_Siphon, WksP_Focus, WksP_Chill,
    WksP_Storm, WksP_Bulwark, WksP_Rally, WksP_Mark, WksP_Deadly,
    WksP_Phoenix, WksP_Reap, WksP_Whirlwind, WksP_Renew, WksP_Legion,
    WksP_Count
};
#define WKSP_GRADE1_COUNT 7
/** A gem's daily spell (WorldKeepsakeGem.spell; Grade II on): cast so many times a world day. */
enum WksSpell { WksSp_None = 0, WksSp_Fireball, WksSp_Speed, WksSp_Heal, WksSp_Lightning,
    WksSp_Armour, WksSp_Freeze, WksSp_Rebound, WksSp_Missile, WksSp_Drain, WksSp_Breath,
    WksSp_Invisible, WksSp_Word, WksSp_Gravity, WksSp_Disease, WksSp_Resurrection, WksSp_Meteor, WksSp_Count };
enum WksCurse { WksC_None, WksC_Blood, WksC_Ravenous, WksC_Glass, WksC_Immortal, WksC_Berserker, WksC_Greed, WksC_Count };
#define WKSF_Locked 4
#define WKSF_Favourite 8
#define WKS_DROP_MAX 5
#define WKS_COLOURS 10
#define WKS_GRADE2_PASSIVES 12
#define WKSF_New 0x01      /* not seen in the Inventory yet (the starry blink) */
#define WKSF_Equipped 0x02 /* (old saves only: never set now; a worn gem lies in its wearer's set) */
#define WKS_GRADE_CURSED 10
#define WKS_GRADE_MADE 9   /* the highest grade with its own rules so far */
/* a set's flags (WorldKeepsakeSet.flags; 0: a free set) */
#define WKSS_Used 0x01
#define WKSS_Frozen 0x02   /* its creature lies in a frozen chunk's record (the record holds the set's number) */
#define WKSS_Held 0x04     /* its creature fell: held for a Monk's Resurrection */

/* The packet PckA_WorldKeepsake: par2's top byte says what. Destroy, Seen: par1 and par2's low 24 bits hold a slot mask
   (56 bits). Slot: par1 = the creature's thing index | its slot << 16 | its creation turn's low byte << 24; par2's low
   byte the Inventory slot, bits 8-23 the gem's id's low 16 bits. */
enum WksPacket { WksPk_Destroy = 1, WksPk_Seen = 2, WksPk_Slot = 3, WksPk_Lock, WksPk_Favourite, WksPk_ConfirmCurse };

/** The colour of a Keepsakes diamond (0 clear, 1 red, 2 blue, 3 green, 4 yellow, 5 purple, 6 black, 7 orange, 8 cyan, 9 prismatic);
 *  -1 when the thing is no diamond. */
int world_keepsake_diamond_colour(const struct Thing *thing);
/** The model file stem of a diamond colour ("keepsake_diamond_red": fxdata/model_keepsake_diamond_red.dat). */
const char *world_keepsake_model_stem(int colour);
/** How high a diamond's middle hovers over the floor, in map units (KFX_KEEPSAKE_HOVER, default 170). */
double world_keepsake_hover(void);
/** A diamond colour's glow (its motes and its light), 0..1 RGB. */
void world_keepsake_glow_rgb(int colour, float c[3]);
/** World turn (the world's machine): the worn gems' daily spells, the enemy keepers' slotting, the test switches. */
void world_keepsake_turn(void);

/* Grades */
int world_keepsake_capacity(PlayerNumber p);
int world_keepsake_curse(const struct Thing *t, int curse);
long world_keepsake_hit_damage(struct Thing *attacker, struct Thing *target, long damage, TbBool magic);
long world_keepsake_absorb(struct Thing *target, long damage);
long world_keepsake_duration(const struct Thing *t, long duration, SpellKind spell);
int world_keepsake_range(const struct WorldKeepsakeGem *g, int k, int *hi);
const char *world_keepsake_filter_name(int id);
TbBool world_keepsake_matches(const struct WorldKeepsakeGem *g, int id);
#define WKS_FILTER_COUNT (WksS_Count + WksP_Count + WksSp_Count - 2)
void world_keepsake_mark(struct Thing *gem, int grade, int boss);
uint16_t world_keepsake_tag(const struct Thing *gem);
void world_keepsake_restore(struct Thing *gem, uint16_t tag);
/** A grade's diamond colour (Grade I White = the clear diamond, ... Cursed = black). */
int world_keepsake_grade_colour(int grade);
/** "White", "Blue", ... "Black". */
const char *world_keepsake_grade_colour_name(int grade);
/** "Grade I" ... "Grade IX", "Cursed". */
const char *world_keepsake_grade_name(int grade);
/** The grade a gem lying in the world has (1-10; 0: no gem). */
int world_keepsake_gem_grade(const struct Thing *thing);
/** A keeper's team colour as a diamond colour (the Treasury's floating gem). */
int world_keepsake_player_colour(PlayerNumber plyr_idx);

/* A gem's words */
/** Stable English name for logs and simulation. */
void world_keepsake_name(const struct WorldKeepsakeGem *g, char *out, size_t len);
/** Localized Inventory and Attunement name. */
void world_keepsake_display_name(const struct WorldKeepsakeGem *g, char *out, size_t len);
#define WKS_LINE_BYTES 192
/** Its tooltip's lines (attributes); returns how many. */
int world_keepsake_lines(const struct WorldKeepsakeGem *g, char lines[][WKS_LINE_BYTES], int max);
/** How many attributes it gives: its stats, its passive and its spell (the Inventory's Roman numeral). */
int world_keepsake_attr_count(const struct WorldKeepsakeGem *g);
/** A daily spell's name ("Fireball") and its casts a day. */
const char *world_keepsake_spell_name(int spell);
int world_keepsake_spell_casts(int spell);

/* Drops (the world's machine) */
/** Where a drop comes from. */
enum WksSource { WksSrc_Raid = 0, WksSrc_HeroHeart, WksSrc_Cave, WksSrc_KeeperHeart, WksSrc_Wild, WksSrc_Siege, WksSrc_Fortress, WksSrc_Count };
/** The grades a drop from that source gives in that circle, rolled from the seed (the user's tables: the first circle
 *  Grade I only, the second Grade I and II; higher circles have independent rolls). Fills
 *  grades, returns how many (at most WKS_DROP_MAX). */
int world_keepsake_drop_table(int source, int circle, uint64_t seed, int grades[WKS_DROP_MAX]);
/** Encounter gems and research books belong to the targeted keeper until collected. */
void world_reward_assign(struct Thing *item, PlayerNumber target);
PlayerNumber world_reward_owner(const struct Thing *item);
/** Lays a gem of that grade on the floor at or near pos; why for the log. */
struct Thing *world_keepsake_drop(int grade, const struct Coord3d *pos, const char *why);
/** The circle a place lies in (1-9; the test switch KFX_KEEPSAKE_CIRCLE=n says n). */
int world_keepsake_circle_at(const struct Coord3d *pos);
/** A raider of a raid or Siege on a keeper falls (world_daynight.c): where its gem may drop. */
void world_keepsake_raider_fell(PlayerNumber target, const struct Thing *thing);
/** A raid or Siege on a keeper is over: beaten (heroes killed, the Heart stands), its circle's drops. */
void world_keepsake_raid_over(PlayerNumber p, TbBool siege, int made, int killed, TbBool heart_fell);
/** A heart falls: a heroes' heart's or an enemy keeper's drops, by its circle. */
void world_keepsake_site_drop(const struct Thing *at,int source,const char *why);
void world_keepsake_heart_destroyed(const struct Thing *heartng);
/** A gold hoard's cave (a treasury in a special cave) holds gems by its circle, from the world slab of its middle
 *  (world_stream.c lays them): fills grades, returns how many (at most WKS_DROP_MAX). */
int world_keepsake_cave_gems(uint64_t seed, int64_t wx, int64_t wy, int grades[WKS_DROP_MAX]);
/** The object kind of a grade's gem lying in the world (0: none in the config). */
long world_keepsake_object_model(int grade);

/* The Treasury and the Inventory */
/** A thing that is a gem goes to a Treasury (RoRoF_GoldStorage) when rrole asks for one (spdigger_stack.c). */
TbBool world_keepsake_room_item(const struct Thing *thing, unsigned long rrole);
/** The room role an Imp carries this object to: a Treasury for a gem, else a Library (the spellbook flow). */
unsigned long world_keepsake_storage_role(const struct Thing *thing);
/** The keeper's Inventory has a free slot for another gem (counting gems its Imps carry now). */
TbBool world_keepsake_wanted(PlayerNumber plyr_idx);
/** An Imp put a gem down in its keeper's Treasury: into the Inventory (true: the gem object is gone). */
TbBool world_keepsake_take(PlayerNumber p, struct Thing *gem);
TbBool world_keepsake_delivered(struct Thing *creatng, struct Thing *gem, struct Room *room);
/** A room changed hands (claim_enemy_room, take_over_room): the last Treasury of a keeper taken by another keeper
 *  takes every gem of its Inventory along (the gems its creatures wear stay on them). */
void world_keepsake_room_taken(struct Room *room, PlayerNumber oldowner, PlayerNumber newowner);
/** A seat starts again or gets another player: its Inventory is emptied, and the sets of its frozen creatures freed
 *  (world_progress_seat_reset). */
void world_keepsake_seat_reset(PlayerNumber plyr_idx);
/** Gems in a keeper's Inventory. */
int world_keepsake_count(PlayerNumber plyr_idx);
/** Adds a gem of that grade to the Inventory, its attributes rolled now (false: full). */
TbBool world_keepsake_add(PlayerNumber plyr_idx, int grade, uint64_t seed);
/** Rolls a gem of the grade from the seed, as a found one gets (the rule tests count the odds). */
void world_keepsake_roll(struct WorldKeepsakeGem *g, int grade, uint64_t seed);
/** PckA_WorldKeepsake (packets.c). */
void world_keepsake_packet(PlayerNumber plyr_idx, uint32_t par1, uint32_t par2);
/** This machine's keeper slots its Inventory's gem in a creature's slot (sends the packet). */
void world_keepsake_send_slot(int inv_slot, const struct Thing *creatng, int creature_slot);
/** The Information event's words (map_events.c). */
TbBool world_keepsake_event_text(const struct Event *event, char *out, size_t len);

/* Attunement: the gems a creature wears (2026-12-15) */
/** The slots a creature of that level has (levels 1-4 one, 5-9 two, 10-14 three, 15 and on four). */
int world_keepsake_slots_for_level(int level);
/** ... and a creature's. */
int world_keepsake_creature_slots(const struct Thing *creatng);
/** On first deployment only. Circle zero uses the spawn slab. */
void world_keepsake_equip_enemy(struct Thing *t, int circle);
/** Its set (NULL: it wears none). Any machine (the sets are streamed). */
const struct WorldKeepsakeSet *world_keepsake_set_of(const struct Thing *creatng);
/** The line a creature's Attunement page shows for the daily spell of the gem in its slot k: its casts left today, or
 *  that it knows the spell itself (false: no gem there, or no spell). */
TbBool world_keepsake_worn_spell_text(const struct Thing *creatng, int k, char *out, size_t len);
/** A worn gem's daily spell's casts left today, over all its gems with that spell. */
int world_keepsake_spell_left(const struct WorldKeepsakeSet *set, int spell);
/** The world's machine: keeper p slots its Inventory's gem in the creature's slot (the packet's and the enemy
 *  keepers' work); false when it may not be. */
TbBool world_keepsake_slot(PlayerNumber p, int inv_slot, struct Thing *creatng, int creature_slot, const char *who);
/** An enemy keeper slots its best gem in its best creature with room (false: nothing done). */
TbBool world_keepsake_ai_slot(PlayerNumber p);
/** A creature's control goes (creature_control.c delete_control_structure): its set goes with it, unless it is
 *  frozen with its chunk or held for a Monk. */
void world_keepsake_on_delete(struct CreatureControl *cctrl);
/** Its chunk freezes (world_stream.c freeze_thing): the set's number and key for the chunk's record (0: none). */
uint32_t world_keepsake_freeze(const struct Thing *creatng);
/** Its chunk thawed: the creature made again wears its set (frozen: the record's number and key). */
void world_keepsake_thaw(struct Thing *creatng, uint32_t frozen);
/** It fell and a Monk may raise it (world_resurrect.c): its set is held, its number returned (0: none). */
uint16_t world_keepsake_hold(struct Thing *creatng);
/** ... raised: the risen creature wears the set again; or not raised: its gems are lost. */
void world_keepsake_raised(struct Thing *creatng, uint16_t set_id);
void world_keepsake_release(uint16_t set_id);
/** A creature is made again as another (grow-up): the new creature wears its gems, every one of them. */
void world_keepsake_move(struct Thing *from, struct Thing *to);

/* What worn gems give a creature (the test switch KFX_KEEPSAKE_EQUIP=1: every creature of a human keeper also wears
   all of its keeper's Inventory) */
/** A stat with its gems: value + flat + percent (Defence less the Destruction stacks on it too). */
long world_keepsake_stat(const struct Thing *creatng, int stat, long value);
/** Permanent effects only. Short-lived combat debuffs do not change encounter budgets. */
long world_keepsake_equipped_stat(const struct Thing *creatng, int stat, long value);
/** A passive's value on the creature (0: none). */
int world_keepsake_passive(const struct Thing *creatng, int passive);
/** Attack speed: an ability's reset time. */
void world_keepsake_reset_time(const struct Thing *creatng, int32_t *ritime);
/** The damage a shot of that model does to a creature, less its resistance (fire, lightning, gas). */
long world_keepsake_resist_shot(const struct Thing *trgtng, long shot_model, long damage);
/** The same by a shot's code name (an explosion's ShotConfigStats). */
long world_keepsake_resist_named(const struct Thing *trgtng, const char *code_name, long damage);
/** The damage of one kind (WksP_FireRes, WksP_ElectricRes, WksP_GasRes) less the creature's resistance. */
long world_keepsake_resist(const struct Thing *trgtng, int passive, long damage);
/** Armour-piercing: the target's defence as the shooter sees it. */
long world_keepsake_target_defence(const struct Thing *shooter, long defence);
/** A creature's blow by hand was a luck strike (thing_creature.c calculate_melee_damage). */
void world_keepsake_luck_strike(const struct Thing *creatng, TbBool lucky);
/** A blow by hand landed (thing_shots.c): Lifesteal; Knockback and Rupture on a luck strike; Destruction; Hate. */
void world_keepsake_melee_hit(struct Thing *shooter, struct Thing *trgtng, long damage_done);
/** A shot landed on a creature (thing_shots.c): Destruction. */
void world_keepsake_shot_hit(struct Thing *shooter, struct Thing *trgtng, long damage_done, TbBool magic);
/** Displacement: an enemy creature's blow or shot misses the creature. */
TbBool world_keepsake_dodges(struct Thing *trgtng, const struct Thing *shooter);
/** A creature's shot's damage (thing_fire_shot): a gem's Fireball does 50; Spell Power adds to its spells. */
long world_keepsake_shot_damage(const struct Thing *firing, long shot_model, long damage);
/** A creature used an ability (creature_instances.c): a gem's daily spell counts a cast. */
void world_keepsake_instance_used(struct Thing *creatng, long inst_idx);
/** The Destruction stacks on a creature now (0-10). */
int world_keepsake_sunder_stacks(const struct Thing *creatng);

/* The save (the world extra "KSK2"; "KSK1" read too) */
size_t world_keepsake_save_size(void);
void world_keepsake_save(uint8_t *buf);
TbBool world_keepsake_load(const uint8_t *buf, size_t len);
void world_keepsake_reset(void);
/** Test (the rule tests): the world day the daily spells count by (-1: the world's own). */
void world_keepsake_test_day(long day);

#ifdef __cplusplus
}
#endif
#endif
