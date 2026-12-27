/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file world_boss.h
 *     Endless world: World Bosses (2026-11-13; the user's own idea).
 * @par Purpose:
 *     The right-edge drawer lists encounters for breached Circles. A shared real-time timer starts when
 *     the world begins and restarts after victory. Defeat allows another attempt immediately.
 *     Players send their selected teams to a separate courtyard. During combat the Hand is restricted.
 *     Each winning keeper can take personal rewards from the north wall and gems scattered by the boss.
 *     Uncollected rewards follow the team home to the Heart.
 */
/******************************************************************************/
#ifndef DK_WORLD_BOSS_H
#define DK_WORLD_BOSS_H

#include "bflib_basics.h"
#include "globals.h"

struct Thing;
struct Coord3d;
struct GuiMenu;

#ifdef __cplusplus
extern "C" {
#endif

struct WorldCombatStats {
    int32_t health;
    uint16_t strength;
    uint8_t armour, dexterity, defense, luck, base_speed;
};
struct WorldCombatStats world_combat_stats(const struct Thing *thing);
TbBool world_ritual_avatar(const struct Thing *thing);
int world_boss_wolf_anim(const struct Thing *t,int seq);
TbBool world_boss_escape(struct Thing *t);
TbBool world_boss_breaching(const struct Thing *thing);
void world_boss_eye_fell(const struct Thing *eye);
TbBool world_boss_seal_at(const struct Coord3d *at);
GameTurn world_boss_mist(struct Coord3d *from,struct Coord3d *to,int *width,int *height);
TbBool world_boss_throne_at(int x, int y);
TbBool world_boss_throne_blocks(const struct Thing *thing, const struct Coord3d *pos);
TbBool world_boss_is_throne(const struct Thing *thing);
TbBool world_boss_cast_animation(struct Thing *thing);
/* Radius in slabs and elapsed turns of the current ground fracture. */
int world_boss_fracture(struct Coord3d *origin, int *age);
int world_boss_tremble(const struct Coord3d *camera);
void world_boss_stone_turn(struct Thing *e);
/* Keep the five waves in sync with the held slam regardless of range. */
enum { SHATTER_SLABS = 3, SHATTER_ROWS = 5, SHATTER_TRAVEL = 2 * SHATTER_ROWS,
       SHATTER_PEAK = SHATTER_TRAVEL + 4, SHATTER_FADE = 42 };
TbBool earth_shatter_in_range(const struct Thing *caster);
long earth_shatter(struct Thing *caster, int32_t *params);
TbBool earth_shatter_animation(struct Thing *caster);
/** Replace the walk step during a Quakemaster throw. Normal collision still applies. */
TbBool world_boss_push_step(const struct Thing *thing, int32_t *vx, int32_t *vy);

enum WorldBossPhase {
    WBP_Waiting = 0,     /* counting down to the next fight */
    WBP_Open,            /* players may join */
    WBP_Fight,           /* the fight is on */
    WBP_Loot,            /* the boss fell: 30 seconds, then home */
};

/** The simulation's turn of an endless world. */
void world_boss_turn(void);
/** A replay being played back: the recording's real-time countdown came due on this turn (replay.c, LTK_WorldBossDue). */
void world_boss_replay_due(uint32_t turn, int kind);
/** The debug menu (cheats on): the countdown ends now (the fight opens to join at the next turn). */
void world_boss_debug_now(void);
/** A piece of a player's join request (the packet): three of their creatures' thing indexes, the piece's place in the
 *  list and the list's length (see world_boss.c). */
void world_boss_packet_join(PlayerNumber plyr_idx, uint32_t par1, uint32_t par2, uint16_t par3);
/** The combat role (enum WorldBossRole, world_boss_roles.h) of a creature on a team at the fight; none outside one. */
int world_boss_role_of(const struct Thing *thing);
/** Resurrection at the fight (world_resurrect.c, 2026-12-15): may the creature that was thing `was` (made at `born`) be
 *  raised there - on its keeper's team, the keeper not Defeated; raised: the new thing takes its place on the team;
 *  on_team: is this creature one of a team at the fight, standing (tests). */
TbBool world_boss_may_raise(PlayerNumber plyr_idx, ThingIndex was, GameTurn born);
void world_boss_raised(struct Thing *thing, ThingIndex was, GameTurn born);
TbBool world_boss_on_team(const struct Thing *thing);
/** Is this player's dungeon away at a fight (no raids come for it meanwhile)? */
TbBool world_boss_player_away(PlayerNumber plyr_idx);
TbBool world_boss_local_away(void);
/** A keeper whose creatures at the World Boss have all fallen (on its Defeated prompt, or spectating): no powers. */
TbBool world_boss_keeper_defeated(PlayerNumber plyr_idx);
/** The mouse is over the classic join window's Players list (drawn beside the window). */
TbBool world_boss_panel_mouse_over(void);
int world_boss_classic_place(struct GuiMenu *menu, int upp);
TbBool world_boss_overlay_mouse_over(void);
/** Touch: the World Boss picker's scroll bar at the point: a finger there drags it. */
TbBool world_boss_bar_at(long x, long y);
long world_boss_health_bar_bottom(void);
/** A creature of a keeper at a World Boss fight: no hunger, starving, needs or mood (2026-11-29). */
TbBool world_boss_holds_needs(const struct Thing *thing);
/** An idle creature of a keeper at the fight, in the arena: true, and it seeks no Lair, sleep or job; after a win it
 *  walks about the arena (2026-11-30). False: the game's own idling. */
TbBool world_boss_idle_wander(struct Thing *creatng);
/** A blow by hand on a World Boss: its chance of landing out of 256 (-1: the game's own roll). */
long world_boss_blow_chance(const struct Thing *target);
/** The percent of a World Boss's armour that counts (100 for any other creature). */
long world_boss_armour_percent(const struct Thing *thing);
/** Harm the boss's side deals a creature at the fight, turned down to keep the pace of the team (2026-11-29). */
void world_boss_note_harm(const struct Thing *victim, HitPoints dmg, PlayerNumber from);
/** Harm the boss takes, turned up to keep the pace of its fall (2026-11-29). */
/** A creature paused while a keeper is at a fight: its own outside the arena, and any other round its dungeon (its
 *  Heart's surroundings or its ground). Not updated, not harmed (2026-11-29). */
TbBool world_boss_thing_paused(const struct Thing *thing);
/** The timer strip on the screen as last drawn (x, y, w, h; w 0: not drawn). */
void world_boss_strip_rect(int *r);
/** Can the strip be clicked now (the event open to join)? */
TbBool world_boss_strip_clickable(void);
/** A World Boss's blows: this percent of the creature's own (100 for anything else). */
long world_boss_damage_percent(const struct Thing *thing);
/** The same for its blows by hand (its weapon), which have a percent of their own. */
long world_dodge_bypass_percent(const struct Thing *attacker);
/** Is this creature in a World Boss's arena while its fight is on? Nothing there is too scared to fight (the boss
 *  draws every creature as an enemy's Dungeon Heart does, and stands its own ground). */
/* An authored encounter shares the arena's size and team health rules without joining its event. */
int32_t world_boss_prepare_guard(struct Thing *boss, int64_t team, long strongest, int32_t saved_max);
TbBool world_boss_no_fear(const struct Thing *thing);
/** Are these two creatures of different keepers who are both at a World Boss fight, both in its arena? They leave
 *  each other alone there (keepers who are not allied are enemies everywhere else): they came for the boss. */
TbBool world_boss_truce(const struct Thing *thing1, const struct Thing *thing2);
/** The event's truce, for everything a keeper can do to another keeper's creature at the fight (the user,
 *  2026-11-14: "Players are truced here so they cant hurt eachother"): is this a creature of a keeper at the fight,
 *  in the arena, and `from` (the owner of a blow, a shot, an area effect or a keeper's spell) any keeper but its own?
 *  The boss (the heroes' player) is not held off. What the truce stops is the world's (world_truce.c: friendly fire). */
TbBool world_boss_spares(const struct Thing *victim, PlayerNumber from);
/** Is this creature a World Boss in its fight? It takes every attacker at once: the game gives a creature four
 *  places for attackers hand to hand and four for shooters, and the others wait for one; at a World Boss the
 *  attackers past those eight fight without a place (the user, 2026-11-14: "There shouldnt be a limit here"). */
TbBool world_boss_takes_all(const struct Thing *victim);
TbBool world_boss_fighters_left(void);
/** The spell flags the World Boss is immune to besides its kind's own (Slow and Freeze), 0 for any other thing
 *  (creature_is_immune_to_spell_effect). */
unsigned long world_boss_immune_flags(const struct Thing *thing);
/** Tanks a keeper's team of this many creatures may have: 1 a 10 creatures (1-10: 1, 11-20: 2; the user, 2026-12-11). */
int world_boss_tank_limit(int creatures);
/** A World Boss's fight ends (it turns on another creature, or falls): its attackers without a place are let go,
 *  as those with a place are (melee: the hand-to-hand ones, else the shooters). Returns how many. */
long world_boss_release_attackers(struct Thing *victim, TbBool melee);
/** A creature waiting for a place in the fight against a World Boss (CmbtF_Waiting, waiting_combat_move) keeps out of
 *  the boss's reach: its combat distance is set to between *near_d and *far_d (left as they are for any other fight). */
void world_boss_waiting_distance(const struct Thing *fighter, const struct Thing *enemy, long *near_d, long *far_d);
/** The chance that a blow lands, in percent of the game's own, by the blow (a shot thing): a World Boss's blows land
 *  less often (100 for any other creature's). */
long world_boss_hit_percent(const struct Thing *shotng);
/** The turns one of a creature's abilities takes to come back: a World Boss's take twice as long (anything else:
 *  the turns given). */
long world_boss_reset_turns(const struct Thing *thing, int inst_idx, long turns);
/* True only for the active boss itself, on the server and thin clients.
 * Portal creatures can share its model, team and position. */
TbBool world_boss_is_active(const struct Thing *thing);
/* Hit reactions only. Reinforcements do not inherit the boss's spell immunities. */
TbBool world_boss_resists_flinch(const struct Thing *thing);
/** The size a World Boss's body is drawn at when it falls: its death and its corpse are as big as it was alive (the
 *  user, 2026-11-14). 0: not a World Boss in its fight, and the body has the game's own size. */
long world_boss_corpse_size(const struct Thing *thing);
/** A World Boss's Word of Power: it reaches further (map units added to the spell's reach; 0 for any other caster) ... */
MapCoordDelta world_boss_wop_reach(const struct Thing *caster);
/** ... its flames fly as much further (percent of the speed an effect's pieces are thrown out with; 100 for any other
 *  effect) ... */
long world_boss_effect_spread_percent(const struct Thing *efftng);
/** ... and it throws the keepers' creatures within that reach three slabs further back than the spell itself does.
 *  Called when the spell goes off (`reach` in map units, from `pos`). */
void world_boss_wop_cast(struct Thing *caster, const struct Coord3d *pos, MapCoordDelta reach);
/** Cleave, the Avatar's own: half of its blows by hand also throw back, by two slabs, every creature of the keepers
 *  in front of it, and strike up to three more of them (the nearest in front of it): they are put in struck (at most
 *  max_struck), for the caller to deal the blow's damage to; how many. Called at each blow by hand that reaches its
 *  target. */
int world_boss_cleave(struct Thing *shooter, struct Thing *shotng, const struct Thing *target, struct Thing **struck,
    int max_struck);
/** This machine's keeper is at a World Boss fight: its camera stays inside this box (map coordinates) ... */
TbBool world_boss_view_box(MapCoord *x1, MapCoord *y1, MapCoord *x2, MapCoord *y2);
/** ... and its full-screen map stays on the arena (world slabs); only the map's zoom works. */
TbBool world_boss_map_locked(int64_t *wx, int64_t *wy);
/** The Hand can't pick up anything in the arena but its own player's loot. */
TbBool world_boss_blocks_pickup(const struct Thing *thing, PlayerNumber plyr_idx);
/** A World Boss's loot lying in the arena: whose (PLAYER_NONE: not loot); hidden from every other player; taken by
 *  its player's Hand (true: collected, it goes to the storage at home). */
PlayerNumber world_boss_loot_owner(const struct Thing *thing);
/** The Hand of a keeper takes its share's gold pile: the gold goes straight to that keeper's gold (the counter), not
 *  into the Hand (true: taken). There is no Treasury in the arena to drop it in. */
TbBool world_boss_take_gold(struct Thing *thing, PlayerNumber plyr_idx);
TbBool world_boss_loot_hidden(const struct Thing *thing);
TbBool world_boss_collect(struct Thing *thing, PlayerNumber plyr_idx);
/** The chunk manager: the arena's chunks stay loaded during a fight. */
void world_boss_want_chunks(void (*want)(int64_t wx, int64_t wy, int r));
/** This machine: the timer under the dial (at x, y; w wide), the join button and the camera. */
void world_boss_draw(int x, int y, int w);
void world_boss_local_turn(void);

extern struct GuiMenu world_boss_bar_menu;
extern struct GuiMenu world_boss_pick_menu;

void world_boss_reset(void);
size_t world_boss_save_size(void);
void world_boss_save(uint8_t *buf);
TbBool world_boss_load(const uint8_t *buf, size_t len);

/** Final creature deaths during the fight, including those later raised. */
void world_boss_note_death(const struct Thing *thing);
/** apply_damage_to_thing: harm done at a World Boss fight, counted for the Battle Report (the world's machine). */
void world_boss_on_damage(const struct Thing *victim, HitPoints dmg, PlayerNumber from);
/** The World Boss's screens over the view: the Battle Report, Defeated. A click taken by them: true. */
TbBool world_boss_overlay_inputs(void);

#ifdef __cplusplus
}
#endif
#endif
