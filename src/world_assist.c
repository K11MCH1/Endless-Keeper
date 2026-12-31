/** @file world_assist.c
 * Decisions for connected human Keepers. KeeperFX runs the selected preset.
 * This layer owns its own orders, never the player's hand or control flags. */
#include "pre_inc.h"
#include "world_assist.h"
#include <limits.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "config.h"
#include "config_creature.h"
#include "config_terrain.h"
#include "config_trapdoor.h"
#include "creature_battle.h"
#include "creature_states_combt.h"
#include "engine_camera.h"
#include "thing_doors.h"
#include "thing_navigate.h"
#include "thing_traps.h"
#include "thing_shots.h"
#include "world_ice.h"
#include "world_pages.h"
#include "world_keeper_ai.h"
#include "world_outpost.h"
#include "world_vault.h"
#include "config_magic.h"
#include "creature_control.h"
#include "creature_instances.h"
#include "creature_jobs.h"
#include "creature_states.h"
#include "creature_states_mood.h"
#include "creature_states_gardn.h"
#include "creature_states_rsrch.h"
#include "creature_states_wrshp.h"
#include "creature_states_train.h"
#include "dungeon_data.h"
#include "game_legacy.h"
#include "map_data.h"
#include "map_blocks.h"
#include "tasks_list.h"
#include "magic_powers.h"
#include "net_state.h"
#include "player_computer.h"
#include "player_data.h"
#include "player_instances.h"
#include "creature_states_lair.h"
#include "room_list.h"
#include "player_utils.h"
#include "power_hand.h"
#include "power_specials.h"
#include "room_data.h"
#include "room_util.h"
#include "server_admin.h"
#include "slab_data.h"
#include "spdigger_stack.h"
#include "thing_creature.h"
#include "thing_data.h"
#include "thing_list.h"
#include "thing_objects.h"
#include "thing_stats.h"
#include "world_champion.h"
#include "world_truce.h"
#include "world_siegecamp.h"
#include "world_alarm.h"
#include "world_boss.h"
#include "world_daynight.h"
#include "world_expedition.h"
#include "world_game_rules.h"
#include "world_keepsake.h"
#include "world_misdeeds.h"
#include "world_pentagram.h"
#include "world_pentagram_hooks.h"
#include "world_progress.h"
#include "world_stream.h"
#include "world_threat.h"
#include "world_undead.h"
#include "room_entrance.h"
#include "world_workshop.h"
#include "world_wild.h"
#include "post_inc.h"

enum { Points, Champion, Guard, Library, Workshop, Gems, Books, Puzzles, Areas };
enum { Default, Manual, Suggest, Auto };
enum { Unknown, Scout, Question, Portal, Book, Special, Outpost, Fortress, Castle, Recruit, Cleared, Wards, Passage, Ore, Mine, Hostile, Camp, Hoard, Pack };
enum { Sites = 48, Locks = 16, Minute = 1200, Party = 24, CampSpan = 10 };
static const char *const areas[] = {"points","champion","guard","library","workshop","gems","books","puzzles"};
static const char *const choices[] = {"default","manual","recommend","auto"};
static const char *const phases[] = {"Establishing","Expanding","Campaigning","Preparing","Fortifying","Defending","Recovering"};
static const char *const goals[] = {"home","frontier","Expedition mark","Portal","spellbook","special cave",
    "Outpost","Fortress","Castle","neutral creature","cleared site","garnet wards","hidden passage",
    "gold vein","Gems","hostile territory","Siege camp","gold hoard","wild pack"};
static const char *const builds[] = {"aggressive","defensive","construction","move"};
static const char *const bearings[]={"E","SE","S","SW","W","NW","N","NE"};
static const char *const mode_names[] = {"Aggressive","Defensive","Construction Only","Move Only"};
static const uint8_t defaults[KaiA_COUNT][Areas] = {
    {Suggest,Suggest,Auto,Auto,Auto,Suggest,Auto,Auto},
    {Suggest,Suggest,Auto,Auto,Auto,Suggest,Auto,Suggest},
    {Suggest,Manual,Manual,Auto,Auto,Manual,Auto,Manual},
    {Manual,Suggest,Auto,Manual,Manual,Suggest,Manual,Manual},
};

/* WAS1 is a separate fixed-width extra. Never persist a Thing index, a room
 * pointer or engine coordinates. An absent extra grants no new permissions. */
#pragma pack(push,1)
struct Site {
    int64_t x, y;
    uint32_t seen, retry;
    uint8_t kind, force, attempts, priority;
};
/* The approach is saved in world slabs. Fighter and trap locations
 * disappear when pages freeze. Never keep a pointer into a loaded page. */
struct Hazard {
    int32_t x, y;
    uint32_t until;
    uint8_t losses;
};
struct Field {
    int32_t x, y, goal_x, goal_y;
    uint32_t began, progress;
    uint16_t hp[Party];
    uint16_t explored, depth;
    uint8_t stage, observed, finished;
    int32_t centre_x, centre_y;
    struct Hazard hazard[8];
};
struct Puzzle {
    int32_t x, y;
    uint32_t seen;
    uint8_t kind, step;
};
/* Appended to the first field records. The compass tracks the furthest
 * survey sent in each direction. Secondary routes share the twelve
 * marks of the main route. The defence history survives a quiet dawn. */
struct Journey {
    uint32_t sent[8], blocked;
    int32_t origin_x, origin_y;
    uint32_t stalled[2], distance[2];
    uint8_t route[2], dig_route[12], heading, puzzles;
    uint16_t casualties, distance_high;
    uint32_t next_base, next_heal, last_battle;
    int32_t fight_x[8], fight_y[8];
    uint16_t battle_count, first_doors, first_traps, lost_doors, lost_traps;
    uint16_t force[8], shocks[8];
    uint8_t danger, prior, wounds, base_known;
};
struct Plan {
    struct Site site[Sites];
    int64_t front_x, front_y;
    uint32_t last_raid, recover, breaches, next_expedition, last_progress, next_party;
    uint32_t protected_gem[Locks];
    uint16_t protected_rec[Locks], distance, pin[2], level[2];
    uint8_t policy[Books+1], build, target, direction, pressure, ready, in_raid, front;
    uint16_t party[Party];
    int32_t dig_x[12], dig_y[12];
    uint16_t marks;
    uint32_t return_by, last_support;
    uint8_t deployment, committed, withdrawing, first_chosen;
    struct Field field;
    struct Puzzle puzzle[8];
    struct Journey journey;
};
#pragma pack(pop)
static struct Plan plans[PLAYERS_MAX];
struct Status {
    enum AssistPhase phase;
    char tip[Areas][128];
    long deadline, reserve;
    int risk, mode, goal, last_goal, raid_range;
    int reach, stage, routes, heading, distance, fronts, held, casualties, peak_party;
    TbBool under_attack, camp_march, bell_warning, alarm_party, crisis;
    int orders_left, alarms;
    uint16_t posted[Party];
    int8_t post_x[Party],post_y[Party];
    uint8_t sector[Party];
    GameTurn relieved[Party];
    GameTurn next_notice, next_sight, cover_until, screen_until, next_rescue;
    uint32_t last_tip[Areas];
    struct Hazard worker_loss[12];
    struct Hazard interrupted[8];
    GameTurn busy_until;
    int busy_cap, gem_cursor;
    ThingIndex objective;
    int32_t objective_born;
    HitPoints least_health;
    TbBool valid;
};
static struct Status status[PLAYERS_MAX];

void world_assist_forget(PlayerNumber p)
{
    if (p < 0 || p >= PLAYERS_MAX)
        return;
    memset(&plans[p], 0, sizeof(plans[p]));
    memset(&status[p], 0, sizeof(status[p]));
}

void world_assist_reset(void)
{
    memset(plans, 0, sizeof(plans));
    memset(status, 0, sizeof(status));
}

static TbBool has_plan(int p)
{
    static const struct Plan empty;
    return memcmp(&plans[p], &empty, sizeof(empty)) != 0;
}

size_t world_assist_size(void)
{
    size_t bytes = 0;
    for (int p = 0; p < PLAYERS_MAX; ++p)
        if (has_plan(p)) bytes += sizeof(struct Plan)+1;
    return bytes;
}

void world_assist_save(uint8_t *buf)
{
    for (int p = 0; p < PLAYERS_MAX; ++p)
    {
        if (!has_plan(p)) continue;
        *buf++ = (uint8_t)p;
        memcpy(buf,&plans[p],sizeof(struct Plan));
        buf += sizeof(struct Plan);
    }
}

TbBool world_assist_load(const uint8_t *buf, size_t len)
{
    world_assist_reset();
    size_t stride = sizeof(struct Plan)+1;
    /* Accept the two development WAS1 layouts, before the compass
     * and before field orders. The reset supplies the missing tail. */
    if (len % stride) stride = offsetof(struct Plan,journey)+1;
    if (len % stride) stride = offsetof(struct Plan,field)+1;
    if (len % stride || len / stride > PLAYERS_MAX)
        return false;
    int previous = -1;
    for (size_t offset = 0; offset < len; offset += stride)
    {
        const int p = buf[offset];
        if (p <= previous || p >= PLAYERS_MAX)
        {
            world_assist_reset();
            return false;
        }
        previous = p;
        memcpy(&plans[p],buf+offset+1,stride-1);
        const struct Plan *a = &plans[p];
        TbBool bad = a->build > KaiA_COUNT || a->target > Sites || a->deployment > Party ||
            a->committed > Party || a->pressure > 6 || a->journey.puzzles > Auto ||
            a->journey.route[0] > Sites || a->journey.route[1] > Sites ||
            a->journey.prior >= 8 || a->journey.heading >= 8 || (a->marks & ~0xfffu) ||
            a->front_x < INT32_MIN || a->front_x > INT32_MAX || a->front_y < INT32_MIN || a->front_y > INT32_MAX;
        for (int i = 0; i < 12; ++i)
            bad |= a->journey.dig_route[i] > 3;
        for (int i = 0; i <= Books; ++i)
            bad |= a->policy[i] > Auto;
        for (int i = 0; i < Sites; ++i)
            bad |= a->site[i].kind > Pack || a->site[i].x < INT32_MIN || a->site[i].x > INT32_MAX ||
                a->site[i].y < INT32_MIN || a->site[i].y > INT32_MAX;
        if (bad)
        {
            /* A damaged permission or route must not turn into an order. */
            world_assist_reset();
            return false;
        }
    }
    return true;
}

static int setting(const struct Plan *a,int area)
{
    return area==Puzzles ? a->journey.puzzles : a->policy[area];
}

static void set_policy(struct Plan *a,int area,int choice)
{
    if (area==Puzzles) a->journey.puzzles=choice;
    else a->policy[area]=choice;
}

static int policy(const struct Plan *a, int mode, int area)
{
    const int k=setting(a,area);
    return k ? k : defaults[mode][area];
}

void world_assist_pin(PlayerNumber p, int where, int entry, int level)
{
    plans[p].pin[where] = entry + 1;
    plans[p].level[where] = level;
}

TbBool world_assist_locked(const struct Thing *t)
{
    if (!thing_exists(t) || t->owner >= PLAYERS_MAX || !world_endless_active())
        return false;
    const struct CreatureControl *c = creature_control_get_from_thing(t);
    if (creature_control_invalid(c) || !c->misdeed_id)
        return false;
    for (int i = 0; i < Locks; ++i)
        if (plans[t->owner].protected_rec[i] == c->misdeed_id)
            return true;
    return false;
}

static int lookup(const char *word, const char *const *list, int n)
{
    for (int i = 0; i < n; ++i)
        if (!strcasecmp(word, list[i]))
            return i;
    return -1;
}

static void network_reply(int user, const char *str)
{
    if (user >= 0)
        server_admin_notice(user, str);
}

int world_assist_default(int mode,int area)
{
    return mode>=0 && mode<KaiA_COUNT && area>=0 && area<Areas ? defaults[mode][area] : Manual;
}

/* Fixed-width settings, then three short text lines. A client can set
 * only its own permissions. It never supplies a price, target or action. */
TbBool world_assist_panel(PlayerNumber p,const char *edit,char *out,size_t size)
{
    /* mp: server */
    if (netstate_is_client() || !world_endless_active() || p<0 || p>=PLAYERS_COUNT || p>=PLAYERS_MAX ||
        !world_player_is_human(p) || !out || size<128) return false;
    struct Plan *a=&plans[p];
    const struct Status *s=&status[p];
    if (edit && *edit)
    {
        if (strlen(edit)!=ASSIST_PANEL_FIELDS) return false;
        for (int i=0;i<ASSIST_PANEL_FIELDS;i++)
            if (edit[i]<'0' || edit[i]>'0'+(i==Areas ? KaiA_COUNT : Auto)) return false;
        for (int i=0;i<Areas;++i) set_policy(a,i,edit[i]-'0');
        a->build=edit[Areas]-'0';
        SYNCLOG("Computer Assist permissions saved for player %d",(int)p);
    }
    char bits[ASSIST_PANEL_FIELDS+1];
    for (int i=0;i<Areas;++i) bits[i]='0'+setting(a,i);
    bits[Areas]='0'+a->build;
    bits[ASSIST_PANEL_FIELDS]=0;
    const int mode=world_assist_mode(p);
    char task[75]="Assistant off. Use the side panel to switch it on.";
    char window[76]="Settings are saved with this Keeper.";
    char tip[99]="List locks with !assist army or !assist inventory.";
    if (mode>=0 && (!s->valid || mode!=s->mode))
        snprintf(task,sizeof(task),"%s is waiting for the world to resume.",mode_names[mode]);
    if (mode>=0 && s->valid && mode==s->mode)
    {
        snprintf(task,sizeof(task),"%s  /  %s  /  %s",mode_names[mode],phases[s->phase],goals[s->goal]);
        if (s->distance && strlen(task)<49)
        {
            const size_t used=strlen(task);
            snprintf(task+used,sizeof(task)-used," %d %s",s->distance,bearings[s->heading]);
        }
        if (s->under_attack && s->raid_range!=INT_MAX)
            snprintf(window,sizeof(window),"%s on %d approach%s. Nearest raiders %d slabs away.",
                s->alarm_party ? "Alarm party" : s->camp_march ? "Siege camp" : s->risk==3 ? "Siege" : "Raid",s->fronts,s->fronts==1 ? "" : "es",s->raid_range);
        else if (s->bell_warning && s->risk!=3)
            snprintf(window,sizeof(window),"Alarm Bell at a mine. Watch for approaching heroes.");
        else if (s->risk && s->deadline)
            snprintf(window,sizeof(window),"%s window in %ld min %02ld sec.",
                s->risk==3 ? "Siege" : s->risk==2 ? "Raid" : "Possible raid",s->deadline/1200,(s->deadline/20)%60);
        else if (s->risk) snprintf(window,sizeof(window),"The attack window is open.");
        else snprintf(window,sizeof(window),"No attack forecast for this interval.");
        for (int i=0;i<Areas;++i)
            if (s->tip[i][0] && policy(a,mode,i)==Suggest)
            {
                snprintf(tip,sizeof(tip),"Advice  /  %.86s",s->tip[i]);
                break;
            }
        if (s->phase==AsRecover && a->journey.last_battle)
            snprintf(tip,sizeof(tip),"Last attack  /  %d battle losses, %d doors and %d traps lost.",
                s->casualties,a->journey.lost_doors,a->journey.lost_traps);
        else if (s->phase==AsFortify || s->phase==AsDefend || s->phase==AsPrepare)
            snprintf(tip,sizeof(tip),"%d ready at home. %ld gold reserved. %s",s->held,s->reserve,
                s->routes ? "Local work only." : "Exploration on hold.");
        if (s->tip[Guard][0] && policy(a,mode,Guard)!=Manual)
            snprintf(tip,sizeof(tip),"%.96s",s->tip[Guard]);
        if (a->committed)
            snprintf(tip,sizeof(tip),"%s  /  %d of %d deployed",a->withdrawing ? "Recalling party" : "Field party",
                a->committed,a->deployment);
    }
    snprintf(out,size,ASSIST_PANEL_MARK "%s%d%s|%s|%s",bits,mode+1,task,window,tip);
    return true;
}

/* Only the server's authenticated seat is used, never an ID in chat. */
void world_assist_command(int user, PlayerNumber p, const char *args)
{
    world_assist_command_to(user,p,args,network_reply);
}

void world_assist_command_to(int user, PlayerNumber p, const char *args, void (*reply)(int,const char *))
{
    /* mp: server */
    if (netstate_is_client() || !world_endless_active() || p < 0 || p >= PLAYERS_COUNT || p >= PLAYERS_MAX ||
        !world_player_is_human(p))
        return;
    struct Plan *a = &plans[p];
    struct Status *s = &status[p];
    char key[24] = "", value[24] = "", extra[24] = "", junk[2], msg[200];
    const int n = sscanf(args, "%23s %23s %23s %1s", key, value, extra, junk);
    const int mode = world_assist_mode(p);
    const int area = lookup(key, areas, Areas);
    if ((n==1 || n==2) && !strcasecmp(key,"panel"))
    {
        char panel[288];
        if (world_assist_panel(p,value,panel,sizeof(panel))) reply(user,panel);
        return;
    }
    if ((n == 1 || n == 2) && (!strcasecmp(key,"inventory") || !strcasecmp(key,"army")))
    {
        char *end = NULL;
        const long page = n == 1 ? 1 : strtol(value,&end,10);
        if (page < 1 || page > THINGS_COUNT || (end && *end))
        {
            reply(user,"Choose a page number starting at 1.");
            return;
        }
        int count = 0;
        if (!strcasecmp(key,"inventory"))
        {
            for (int j = 0; j < WKS_SLOTS; ++j)
            {
                const struct WorldKeepsakeGem *g = &game.world_keepsakes[p][j];
                if (!g->id || ++count <= (page-1)*4 || count > page*4) continue;
                char name[96];
                world_keepsake_name(g,name,sizeof(name));
                TbBool locked = false;
                for (int k = 0; k < Locks; ++k)
                    locked |= a->protected_gem[k] == g->id;
                snprintf(msg,sizeof(msg),"Gem %d  %s%s",j+1,name,locked ? " (locked)" : "");
                reply(user,msg);
            }
        }
        else
        {
            const struct Dungeon *d = get_players_num_dungeon(p);
            if (dungeon_invalid(d)) return;
            int guard = 0;
            for (ThingIndex i = d->creatr_list_start; i && guard++ < CREATURES_COUNT;)
            {
                const struct Thing *t = thing_get(i);
                const struct CreatureControl *c = creature_control_get_from_thing(t);
                if (thing_is_invalid(t) || creature_control_invalid(c)) break;
                i = c->players_next_creature_idx;
                if (thing_is_creature_digger(t) || ++count <= (page-1)*4 || count > page*4) continue;
                snprintf(msg,sizeof(msg),"Creature %u  %s level %d%s",(unsigned)t->index,thing_model_name(t),
                    c->exp_level+1,world_assist_locked(t) ? " (locked)" : "");
                reply(user,msg);
            }
        }
        snprintf(msg,sizeof(msg),"%s page %ld of %d",key,page,(count+3)/4);
        reply(user,msg);
        return;
    }
    if (n == 2 && !strcasecmp(key, "build"))
    {
        const int build = lookup(value, builds, KaiA_COUNT);
        if (build >= 0)
        {
            a->build = build + 1;
            snprintf(msg, sizeof(msg), "Pentagram path set to %s. Existing points kept.", builds[build]);
            reply(user, msg);
            return;
        }
    }
    if (n == 3 && (!strcasecmp(key, "lock") || !strcasecmp(key, "unlock")))
    {
        const TbBool lock = !strcasecmp(key, "lock");
        char *end;
        const long num = strtol(extra, &end, 10);
        const TbBool gem = !strcasecmp(value, "gem");
        uint32_t id = 0;
        if (!*end && num > 0 && num <= UINT16_MAX)
        {
            if (gem && num <= WKS_SLOTS)
                id = game.world_keepsakes[p][num-1].id;
            if (!strcasecmp(value, "creature") && num < THINGS_COUNT)
            {
                struct Thing *t = thing_get(num);
                if (thing_exists(t) && t->class_id == TCls_Creature && t->owner == p)
                    id = world_misdeeds_record_of(t);
            }
        }
        int slot = -1;
        for (int i = 0; i < Locks && id; ++i)
        {
            const uint32_t here = gem ? a->protected_gem[i] : a->protected_rec[i];
            if (here == id) { slot = i; break; }
            if (!here && lock) slot = i;
        }
        if (slot < 0)
            reply(user, "No matching item, lock or free lock slot.");
        else
        {
            if (gem) a->protected_gem[slot] = lock ? id : 0;
            else a->protected_rec[slot] = lock ? id : 0;
            reply(user, lock ? "Protected from strategic orders." : "Protection removed.");
        }
        return;
    }
    if (n == 2 && area >= 0)
    {
        const int choice = lookup(value, choices, 4);
        if (choice >= 0)
        {
            set_policy(a,area,choice);
            snprintf(msg, sizeof(msg), "Computer Assist %s set to %s.", areas[area], choices[choice]);
            reply(user, msg);
            return;
        }
    }
    if (n <= 0 || (n == 1 && (area >= 0 || !strcasecmp(key, "status"))))
    {
        if (mode < 0 || !s->valid || s->mode != mode)
        {
            if (area>=0)
            {
                snprintf(msg,sizeof(msg),"%s (%s) %s",areas[area],choices[setting(a,area)],
                    mode<0 ? "Computer Assist is off." : "Waiting for the next decision.");
                reply(user,msg);
            }
            else reply(user, "Waiting for an active Computer Assist preset.");
        }
        else
        {
            snprintf(msg, sizeof(msg), "%s. Target %s. Pentagram %s. %s", phases[s->phase], goals[s->goal],
                builds[a->build ? a->build-1 : mode], s->risk == 3 ? "Siege expected." :
                s->risk == 2 ? "Raid expected." : s->risk ? "Possible raid." : "No forecast.");
            reply(user, msg);
            if (area<0)
            {
                char radius[52]="whole world";
                if (s->reach<WP_PAGED_TILES) snprintf(radius,sizeof(radius),"%d slabs",s->reach);
                snprintf(msg,sizeof(msg),"Search limit %s. %d route%s. %ld gold held for wages and emergencies.",
                    radius,s->routes,s->routes==1 ? "" : "s",s->reserve);
                reply(user,msg);
                if (s->distance)
                {
                    snprintf(msg,sizeof(msg),"%s is %d slabs %s of the Heart. %d fighters committed.",
                        goals[s->goal],s->distance,bearings[s->heading],a->committed);
                    reply(user,msg);
                }
            }
            if (s->bell_warning) reply(user,"Alarm Bell at a mine. Watch for approaching heroes.");
            if (s->risk || (s->under_attack && s->raid_range!=INT_MAX))
            {
                if (s->under_attack && s->raid_range!=INT_MAX)
                    snprintf(msg,sizeof(msg),"%s active. Closest raiders %d slabs from the Heart.",
                        s->alarm_party ? "Alarm party" : s->camp_march ? "Siege camp" : s->risk==3 ? "Siege" : "Raid",s->raid_range);
                else if (!s->deadline)
                    snprintf(msg,sizeof(msg),"The attack window is open.");
                else
                    snprintf(msg, sizeof(msg), "Earliest attack window in %ld seconds.", s->deadline / 20);
                reply(user, msg);
            }
            for (int i = 0; i < Areas; ++i)
            {
                const int k = policy(a, mode, i);
                if (area >= 0 ? area != i : k != Suggest || !s->tip[i][0])
                    continue;
                snprintf(msg, sizeof(msg), "%s (%s) %s", areas[i], choices[k], k == Manual ? "" : s->tip[i]);
                reply(user, msg);
            }
        }
        reply(user, "!assist help for controls.");
        return;
    }
    reply(user, "!assist [points|champion|guard|library|workshop|gems|books|puzzles] [manual|recommend|auto|default]");
    reply(user, "!assist build aggressive|defensive|construction|move");
    reply(user, "!assist army [page] or !assist inventory [page] for numbers");
    reply(user, "!assist lock|unlock creature <index> or gem <inventory slot>");
    reply(user, "Auto spends points or gems permanently. Auto Champion selects the first only.");
}

struct Situation {
    PlayerNumber p;
    int mode, healthy, hurt, capped, danger, workers[2], equipment[2][256], pending;
    int reach, stage, seasoned, veterans, doors, traps, enemy_fronts, fighters, largest, corridors;
    long deadline, reserve;
    int64_t hx, hy;
    struct Dungeon *d;
    struct Plan *a;
    struct Status *s;
    struct Thing *champ, *candidate, *wearer;
    int rating, gem_fit, gem, slot, study_choices;
    struct Site mine_pad;
    int gem_route, mine_steps;
    TbBool bought, gem_running;
    double power;
    TbBool disabled, bridge, full, urgent, local_work, raid, siege_warning, refuel, inner, recovering;
    uint8_t castle_checked[PLAYERS_MAX];
};

static TbBool seen(PlayerNumber p, int x, int y)
{
    return world_slab_loaded(x, y) && subtile_revealed(slab_subtile_center(x), slab_subtile_center(y), p);
}

static const struct ShIntel *site_report(int64_t x, int64_t y)
{
    for (int k = 0; k < game.sh_reports && k < SH_INTEL; ++k)
    {
        const struct ShIntel *v = &game.sh_intel[k];
        if (llabs(x-v->x) <= v->half && llabs(y-v->y) <= v->half) return v;
    }
    return NULL;
}

static TbBool hostile_site(int kind)
{
    return (kind >= Outpost && kind <= Castle) || kind==Wards || kind==Camp || kind==Pack;
}

/* A staging tile is useful only if a fighter can reach the entrance.
 * Work backwards from its outside face on explored ground. A closed
 * door can be the objective, never a shortcut through another room. */
static int staging_ground(PlayerNumber p,int x,int y,int *out_x,int *out_y)
{
    enum { R=6, N=2*R+1, Midpoint=N*N/2 };
    const int step[]={1,-1,N,-N};
    uint8_t open[N*N]={0},queue[N*N];
    if (!seen(p,x,y)) return INT_MAX;
    int count=1;
    open[Midpoint]=1;
    queue[0]=Midpoint;
    for (int k=0;k<count;++k)
    {
        const int u=queue[k];
        const int px=x+u%N-R,py=y+u/N-R;
        const struct SlabMap *s=get_slabmap_block(px,py);
        if (slabmap_owner(s)==p && (s->kind==SlbT_CLAIMED || s->kind==SlbT_BRIDGE))
        {
            const int sx=slab_subtile_center(px),sy=slab_subtile_center(py);
            if (can_drop_thing_here_as(sx,sy,p,0,true) && !is_dangerous_drop_subtile(sx,sy))
            {
                if (out_x) *out_x=px;
                if (out_y) *out_y=py;
                return max(abs(px-x),abs(py-y));
            }
        }
        for (int d=0;d<4;++d)
        {
            const int v=u+step[d];
            if (v<0 || v>=N*N || open[v] || abs(v%N-u%N)>1) continue;
            open[v]=1;
            const int xx=x+v%N-R,yy=y+v/N-R;
            if (!seen(p,xx,yy)) continue;
            const struct SlabMap *slb=get_slabmap_block(xx,yy);
            const PlayerNumber owner=slabmap_owner(slb);
            if (owner!=p && owner!=PLAYER_GOOD && owner!=game.neutral_player_num && !undead_keeper(owner)) continue;
            if (slab_kind_is_door(slb->kind))
            {
                if (owner!=p || subtile_has_locked_door(slab_subtile_center(xx),slab_subtile_center(yy))) continue;
            }
            else if (slb->kind!=SlbT_CLAIMED && !slb->room_index && !slab_kind_is_unowned_floor(slb->kind) &&
                slb->kind!=SlbT_WATER) continue;
            queue[count++]=v;
        }
    }
    return INT_MAX;
}

static long range(const struct Situation *b,const struct Site *m);

static void remember(struct Situation *b, int64_t x, int64_t y, int kind, int force, int priority)
{
    struct Plan *a = b->a;
    int oldest=-1,similar=-1,repeated=0;
    /* Question marks and veins are numerous and often rediscovered on
     * the same turn. Keep space for income, threats and new objectives. */
    const int limit=kind==Question ? 12 : kind==Scout ? 5 : kind==Ore ? 6 :
        kind==Hoard || kind==Hostile || kind==Pack ? 4 : kind==Mine ? 5 : Sites;
    for (int i = 0; i < Sites; ++i)
    {
        struct Site *m = &a->site[i];
        const int radius = hostile_site(kind) || kind==Hostile ? 9 :
            kind==Mine ? 0 : kind==Ore || kind==Hoard ? 4 : 1;
        if (m->kind == kind && ((llabs(m->x-x) <= radius && llabs(m->y-y) <= radius) ||
            ((kind == Outpost || kind == Fortress) && site_report(x,y) && site_report(m->x,m->y) == site_report(x,y))))
        {
            if (a->target == i+1 && a->committed)
            {
                if ((x==m->x && y==m->y) || ((kind==Outpost || kind==Fortress) &&
                    site_report(m->x,m->y))) m->seen=game.play_gameturn;
                return;
            }
            if (priority > m->priority || (m->seen != game.play_gameturn && priority == m->priority && (kind==Recruit || kind==Pack)))
            {
                m->x = x;
                m->y = y;
                m->priority = priority;
            }
            m->seen = game.play_gameturn;
            m->force = force;
            return;
        }
        if (a->target==i+1 || a->journey.route[0]==i+1 || a->journey.route[1]==i+1 ||
            ((hostile_site(m->kind) || m->kind==Question) && m->retry>game.play_gameturn)) continue;
        if (m->kind==kind)
        {
            ++repeated;
            if (similar<0 || m->seen<a->site[similar].seen ||
                (m->seen==a->site[similar].seen && range(b,m)>range(b,&a->site[similar]))) similar=i;
        }
        if (limit<Sites && m->kind && m->kind!=kind &&
            m->kind!=Ore && m->kind!=Hoard && m->kind!=Hostile && m->kind!=Pack &&
            m->kind!=Scout && m->kind!=Question) continue;
        /* A large reveal can fill the notebook in a single turn. Keep
         * a staged entrance over incidental floor finds of the same age. */
        if (oldest<0 || !m->kind || (a->site[oldest].kind &&
            (m->seen<a->site[oldest].seen || (m->seen==a->site[oldest].seen && m->priority<a->site[oldest].priority))))
            oldest=i;
    }
    if (repeated>=limit && similar>=0)
    {
        if (a->site[similar].seen==game.play_gameturn &&
            range(b,&a->site[similar])<=max(llabs(x-b->hx),llabs(y-b->hy))) return;
        oldest=similar;
    }
    if (oldest >= 0 && (!a->site[oldest].kind || a->site[oldest].seen!=game.play_gameturn ||
        a->site[oldest].priority<=priority))
        a->site[oldest] = (struct Site){x,y,game.play_gameturn,0,kind,force,0,priority};
}

static void castle_entrance(struct Situation *b, PlayerNumber enemy, int x, int y);

/* Only use reports the keeper can read on a revealed hero slab. An
 * Expedition question mark is deliberately anonymous until seen. */
static void observe(struct Situation *b, MapSubtlCoord sx, MapSubtlCoord sy, int kind)
{
    const MapSlabCoord ex = subtile_slab(sx), ey = subtile_slab(sy);
    if (!kind || !seen(b->p, ex, ey))
        return;
    int64_t x, y;
    world_slab_to_world(ex, ey, &x, &y);
    if (world_apart_slab(x, y))
        return;
    const PlayerNumber owner = slabmap_owner(get_slabmap_block(ex, ey));
    if (owner == b->p || (owner != game.neutral_player_num && world_truce_allied(b->p,owner)))
        return;
    int force = 0;
    int priority = kind == Castle ? 3 : kind == Fortress ? 2 : 1;
    if (kind==Portal && owner==game.neutral_player_num)
    {
        const int biome=world_biome_parent(world_biome_at_engine_slab(ex,ey));
        remember(b,x,y,Portal,biome>=0 && biome<32 ? biome+1 : 0,5);
        return;
    }
    if (kind==Pack)
    {
        remember(b,x,y,kind,3,1);
        return;
    }
    if (kind==Wards && (owner==PLAYER_GOOD || owner==game.neutral_player_num))
        force=3;
    else if (owner == PLAYER_GOOD)
    {
        if (!site_report(x,y))
            for (int j=0; j<Sites; ++j)
            {
                const struct Site *site=&b->a->site[j];
                /* A camp leaves its Lair and Hatchery behind. These
                 * rooms alone do not announce another Outpost. */
                const int span=site->kind==Camp ? CampSpan : site->kind==Cleared ? site->force : -1;
                if (span<0 || llabs(site->x-x)>span || llabs(site->y-y)>span) continue;
                if (kind==Book || kind==Special || kind==Hoard) remember(b,x,y,kind,0,1);
                return;
            }
        kind = Outpost;
        force = 4;
        for (int k = 0; k < game.sh_reports && k < SH_INTEL; ++k)
        {
            const struct ShIntel *v = &game.sh_intel[k];
            if (llabs(x-v->x) > v->half || llabs(y-v->y) > v->half)
                continue;
            kind = v->family ? Fortress : Outpost;
            force = min(255, max(4, v->guards + v->waiting / 2 + v->grade));
            break;
        }
    }
    else if (owner < PLAYERS_MAX && undead_keeper(owner))
    {
        if (!b->castle_checked[owner] && b->mode==KaiA_Aggressive)
        {
            b->castle_checked[owner]=1;
            castle_entrance(b,owner,ex,ey);
        }
        return;
    }
    else if (owner != game.neutral_player_num)
    {
        if (players_are_enemies(b->p,owner)) remember(b,x,y,Hostile,owner,2);
        return;
    }
    if (hostile_site(kind) && staging_ground(b->p,ex,ey,NULL,NULL) <= 6)
        priority += 8;
    remember(b, x, y, kind, force, priority);
}

static void survey_sight(struct Situation *b,const struct Thing *marker);
static TbBool statue_solved(struct Situation *b,const struct Thing *t);

static void survey(struct Situation *b)
{
    const PlayerNumber p = b->p;
    for (int i = 0; i < WORLD_EXPEDITION_MARKS; ++i)
    {
        const struct WorldExpeditionMark *m = &game.world_expedition_mark[p][i];
        if (m->used)
            remember(b, m->x, m->y, Question, 0, 0);
    }
    /* The camp's location is usable only after the entrance comes into view. */
    const int camps = world_siegecamp_count(p);
    for (int j = 0; j < camps; ++j)
    {
        MapSlabCoord x,y;
        if (world_siegecamp_seen_gate(p,j,&x,&y))
        {
            int64_t wx,wy;
            world_slab_to_world(x,y,&wx,&wy);
            remember(b,wx,wy,Camp,6,7);
        }
    }
    for (struct Room *r = start_rooms; r < end_rooms; ++r)
        if (room_exists(r) && r->owner != p)
        {
            const int kind = room_role_matches(r->kind, RoRoF_CrPoolSpawn) ? Portal :
                r->owner == PLAYER_GOOD ? Outpost : undead_keeper(r->owner) ? Castle :
                r->owner != game.neutral_player_num ? Hostile : Unknown;
            observe(b, r->central_stl_x, r->central_stl_y, kind);
        }
    const int classes[] = {TCls_Object,TCls_Door,TCls_Trap,TCls_Creature};
    for (int c = 0; c < 4; ++c)
    {
        const struct StructureList *list = get_list_for_thing_class(classes[c]);
        int guard = 0;
        for (ThingIndex i = list->index; i && guard++ < THINGS_COUNT;)
        {
            struct Thing *t = thing_get(i);
            if (thing_is_invalid(t)) break;
            i = t->next_of_class;
            int kind = Unknown;
            if (c == 0 && !thing_is_dragged_or_pulled(t) && !thing_is_picked_up(t))
                kind = world_progress_is_book(t) || thing_is_spellbook(t) ? Book : thing_is_special_box(t) ? Special :
                    t->owner==game.neutral_player_num && (thing_is_gold_hoard(t) || object_is_gold_pile(t)) ? Hoard : Unknown;
            if (!c && b->d->sight_casted_thing_idx>0 && vault_object(t,VoEntrance)) survey_sight(b,t);
            if (!c && vault_object(t,VoWard) && t->health>0) kind=Wards;
            if (!c && (vault_object(t,VoCold) || (vault_object(t,VoStatue) && !statue_solved(b,t)))) kind=Special;
            if (!c && t->owner == PLAYER_GOOD && (t->flags & TAF_ShObjective) &&
                !(t->flags & TAF_ShSealed) && t->health > 0)
                kind = Outpost;
            if (!c && (t->owner == PLAYER_GOOD || undead_keeper(t->owner)) &&
                (undead_eye(t) || (thing_is_dungeon_heart(t) && !undead_heart_guarded(t))))
                kind = Castle; /* objective ahead of entry door, classified by revealed owner */
            if (c == 1 || c == 2)
            {
                if (t->owner == p && t->model < 256)
                {
                    b->equipment[c == 1][t->model]++;
                    b->doors+=c==1 && !world_door_is_plan(t);
                    b->traps+=c==2 && t->trap.num_shots>0;
                    if (c==2 && (b->corridors<8))
                    {
                        int x=subtile_slab(t->mappos.x.stl.num),y=subtile_slab(t->mappos.y.stl.num);
                        const int span=(get_slabmap_block(x-1,y)->kind==SlbT_CLAIMED &&
                            get_slabmap_block(x+1,y)->kind==SlbT_CLAIMED) +
                            (get_slabmap_block(x,y-1)->kind==SlbT_CLAIMED && get_slabmap_block(x,y+1)->kind==SlbT_CLAIMED);
                        b->corridors+=span==1;
                    }
                    if (c == 1 ? world_door_is_plan(t) : t->trap.num_shots == 0)
                        b->pending++;
                }
                else if ((t->owner == PLAYER_GOOD || undead_keeper(t->owner)) &&
                    (c == 1 || t->trap.revealed || !get_trap_model_stats(t->model)->hidden))
                    kind = c == 1 ? (door_is_hidden_to_player(t,p) ? Unknown :
                        t->owner==PLAYER_GOOD && undead_sealed(t) ? Wards : Fortress) : Outpost;
            }
            if (c == 3 && t->owner == game.neutral_player_num && !thing_is_picked_up(t))
                kind = Recruit;
            if (c==3 && t->owner==PLAYER_GOOD && world_wild_creature(t) && !thing_is_picked_up(t) &&
                !creature_is_dying(t) && !creature_is_kept_in_custody(t)) kind=Pack;
            if (kind && (c!=3 || !creature_is_invisible(t)))
                observe(b, t->mappos.x.stl.num, t->mappos.y.stl.num, kind);
        }
    }
    /* A missing thing on frozen ground tells us nothing. */
    for (int i = 0; i < Sites; ++i)
    {
        struct Site *m = &b->a->site[i];
        MapSlabCoord x, y;
        if (m->kind==Camp && m->seen!=game.play_gameturn && world_engine_slab(m->x,m->y,&x,&y) && seen(p,x,y))
        {
            /* The gate is still scouted and the garrison is gone. */
            if (b->a->committed && b->a->target==i+1)
            {
                struct Field *f=&b->a->field;
                f->finished=1;
                f->centre_x=m->x;
                f->centre_y=m->y;
                f->observed=CampSpan;
                b->a->withdrawing=1;
            }
            else
            {
                m->kind=Cleared;
                m->force=CampSpan;
                m->seen=game.play_gameturn;
            }
            continue;
        }
        if (b->a->committed && b->a->target == i+1) continue; /* a breached gate is still our way home */
        if (!m->kind || m->kind == Cleared || m->seen == game.play_gameturn || !world_engine_slab(m->x,m->y,&x,&y) || !seen(p,x,y))
            continue;
        /* The gate may have fallen even though its garrison is still
         * fighting. Keep the accessible breach for the next attempt.
         * An interior door behind the wall is a poor staging point. */
        if ((m->kind==Outpost || m->kind==Fortress) && site_report(m->x,m->y) &&
            staging_ground(p,x,y,NULL,NULL)<=6)
        {
            m->seen=game.play_gameturn;
            continue;
        }
        if ((m->kind==Mine && get_slabmap_block(x,y)->kind==SlbT_GEMS) ||
            (m->kind==Ore && (get_slabmap_block(x,y)->kind==SlbT_GOLD || get_slabmap_block(x,y)->kind==SlbT_DENSEGOLD)))
        {
            m->seen=game.play_gameturn;
            continue;
        }
        if (m->kind==Passage && vault_dirt(get_slabmap_block(x,y)->kind))
        {
            m->seen=game.play_gameturn;
            continue;
        }
        memset(m, 0, sizeof(*m));
        if (b->a->target == i+1) b->a->target = 0;
    }
}

static TbBool available(const struct Thing *t)
{
    const struct CreatureControl *c = creature_control_get_from_thing(t);
    if (creature_control_invalid(c) || c->unsummon_turn || c->summoner_idx || c->timebomb_countdown)
        return false;
    return !(t->alloc_flags & TAlF_IsControlled) && !thing_is_picked_up(t) && !creature_is_being_dropped(t) &&
        !creature_is_dying(t) && !creature_is_being_unconscious(t) && !creature_is_kept_in_prison(t) &&
        !creature_is_being_tortured(t) && !world_apart_thing(t) && !world_assist_locked(t);
}

/* Use a bounded score for each category. The threat model grows with
 * health times strength. Left unbounded it drowns out every other
 * consideration once the dungeon enters the deeper Circles. */
static int champion_rating(const struct Situation *b,const struct Thing *t,int level,int worn)
{
    const struct CreatureControl *c=creature_control_get_from_thing(t);
    const double power=world_threat_power(t->model,level);
    const long armour=calculate_correct_creature_armour(t);
    const long defence=calculate_correct_creature_defense(t);
    const TbBool healer=creature_instance_is_available(t,CrInst_HEAL);
    const TbBool armour_spell=creature_instance_is_available(t,CrInst_ARMOUR);
    const TbBool sustain=creature_instance_is_available(t,CrInst_DRAIN) ||
        world_keepsake_passive(t,WksP_Lifesteal)>0;
    const int durability=150.0*c->max_health/(c->max_health+900.0)+min(90L,armour/2)+min(60L,defence/2);
    const int skills=min(150,65*healer+40*armour_spell+55*sustain+35*creature_instance_is_available(t,CrInst_REBOUND)+
        25*creature_instance_is_available(t,CrInst_SPEED));
    const int fit=40*creature_has_ranged_weapon(t)+
        (b->mode==KaiA_Defensive || b->urgent || b->a->pressure ?
            min(60,durability/3) : min(60,(int)(power/3)));
    return durability+(int)(200*power/(power+90.0))+min(150,level*10)+skills+min(100,worn*30)+fit;
}

static TbBool spell_damage(const struct Thing *t)
{
    static const CrInstance shots[]={CrInst_FIREBALL,CrInst_FIRE_BOMB,CrInst_FLAME_BREATH,CrInst_MISSILE,
        CrInst_NAVIGATING_MISSILE,CrInst_HAILSTORM,CrInst_LIGHTNING,CrInst_WORD_OF_POWER,CrInst_DRAIN,
        CrInst_POISON_CLOUD};
    for (size_t i=0;i<sizeof(shots)/sizeof(shots[0]);++i)
        if (creature_instance_is_available(t,shots[i])) return true;
    return false;
}

static int match(const struct Thing *t, const struct WorldKeepsakeGem *g, int level, int hp)
{
    const struct CreatureModelConfig *cfg = creature_stats_get_from_thing(t);
    const TbBool ranged = cfg->attack_preference == AttckT_Ranged;
    const TbBool tank = !ranged && (cfg->armour >= 50 || hp >= 1000);
    const int passive = g->passive;
    if ((g->flags & (WKSF_Locked|WKSF_Favourite)) || g->grade >= WKS_GRADE_CURSED || level < 5 || (g->grade >= 2 && level < 10) ||
        (passive == WksP_Hate && !tank) || (passive == WksP_SpellPower && !spell_damage(t)))
        return 0;
    if ((passive == WksP_Hate || passive == WksP_Rupture || passive == WksP_Knockback ||
        passive == WksP_Displacement || passive == WksP_SpellPower) && world_keepsake_passive(t, passive))
        return 0;
    int score = g->passive2 ? 10 : 0;
    for (int i = 0; i < 3; ++i)
    {
        long value = 0, weight = 1;
        switch (g->stat[i])
        {
        case WksS_Health: value = hp; weight = tank || world_champion_is(t) ? 3 : 2; break;
        case WksS_Strength: value = calculate_correct_creature_strength(t); weight = ranged ? 0 : 3; break;
        case WksS_Armour: value = calculate_correct_creature_armour(t); weight = tank ? 3 : 2; break;
        case WksS_Defence: value = calculate_correct_creature_defense(t); weight = 2; break;
        case WksS_Dexterity: value = calculate_correct_creature_dexterity(t); break;
        case WksS_Luck:
            value=world_champion_stat(t,world_keepsake_stat(t,WksS_Luck,cfg->luck),255);
            weight=passive==WksP_Rupture ? 3 : 1;
            break;
        default: continue;
        }
        long gain = g->pct & (1 << i) ? value * g->val[i] / 100 : g->val[i];
        if (g->stat[i]==WksS_Armour || g->stat[i]==WksS_Defence ||
            g->stat[i]==WksS_Dexterity || g->stat[i]==WksS_Luck)
            gain = min(gain, (g->stat[i]==WksS_Armour ? WKS_ARMOUR_CAP : 255) - value);
        if (gain > 0)
            score += weight * min(16L, 2 + gain * 100 / max(1L,value));
    }
    if (passive == WksP_Hate || passive == WksP_SpellPower || passive == WksP_Displacement)
        score += 26;
    else if (passive==WksP_Lifesteal || passive==WksP_Destruction || passive==WksP_ArmourPierce)
        score+=ranged ? 0 : (creature_instance_is_available(t,CrInst_SPEED) ? 26 : 22);
    else if (passive==WksP_AttackSpeed) score+=ranged ? 10 : 19;
    else if (passive==WksP_Rupture) score+=ranged ? 22 : 12;
    else if (passive && !(passive==WksP_ElectricRes && creature_is_immune_to_spell_effect(t,CSAfF_Electricity))) score+=10;
    if (g->spell==WksSp_Speed && !creature_instance_is_available(t,CrInst_SPEED)) score+=10;
    if (g->spell==WksSp_Fireball && !creature_instance_is_available(t,CrInst_FIREBALL)) score+=ranged ? 12 : 6;
    if (g->spell>WksSp_Speed) score+=12;
    return score;
}

static void evaluate_army(struct Situation *b)
{
    int guard = 0;
    const int cap = world_creature_level_cap(b->p);
    for (ThingIndex i = b->d->creatr_list_start; i && guard++ < CREATURES_COUNT;)
    {
        struct Thing *t = thing_get(i);
        const struct CreatureControl *c = creature_control_get_from_thing(t);
        if (thing_is_invalid(t) || creature_control_invalid(c)) break;
        i = c->players_next_creature_idx;
        if (thing_is_creature_digger(t) || !available(t)) continue;
        const int level = c->exp_level + 1;
        b->capped += level >= cap;
        b->fighters++;
        b->seasoned += level>=3;
        b->veterans += level>=6;
        if (world_champion_is(t)) b->champ = t;
        if (get_creature_health_permil(t) < 700) { b->hurt++; continue; }
        if (c->combat_flags || c->paydays_owed || anger_is_creature_angry(t) || creature_is_called_to_arms(t)) continue;
        b->healthy++;
        b->power += world_threat_power(t->model,level);
        int slot = -1, worn = 0;
        const struct WorldKeepsakeSet *set = world_keepsake_set_of(t);
        for (int j = world_keepsake_creature_slots(t)-1; j >= 0; --j)
        {
            if (set && set->gem[j].id) worn++;
            else slot = j;
        }
        const int rating=champion_rating(b,t,level,worn);
        if (rating > b->rating && level >= 5 && !world_champion_is(t))
        {
            b->candidate = t;
            b->rating = rating;
        }
        if (slot < 0 || policy(b->a,b->mode,Gems) == Manual) continue;
        for (int k = 0; k < WKS_SLOTS; ++k)
        {
            const struct WorldKeepsakeGem *g = &game.world_keepsakes[b->p][k];
            if (!g->id) continue;
            TbBool locked = false;
            for (int l = 0; l < Locks; ++l)
                locked |= g->id == b->a->protected_gem[l];
            if (locked) continue;
            const int fit = match(t, g, level, c->max_health);
            if (fit < (b->urgent ? 20 : 25) + (worn && g->grade == 1 ? 15 : 0)) continue;
            const TbBool sturdy=g->stat[0]==WksS_Health || g->stat[1]==WksS_Health ||
                g->stat[2]==WksS_Health || g->stat[0]==WksS_Armour || g->stat[1]==WksS_Armour || g->stat[2]==WksS_Armour ||
                g->passive==WksP_Displacement || g->passive2==WksP_Displacement;
            const int rank=fit+min(20,level)+(world_champion_is(t) ? 10 : 0)+
                (sturdy && (b->a->pressure || b->urgent || b->siege_warning) ? 12 : 0);
            if (rank > b->gem_fit)
            {
                b->gem_fit = rank;
                b->gem = k;
                b->wearer = t;
                b->slot = slot;
            }
        }
    }
}

static int benefit(struct Situation *b, const char *label, TbBool equipment)
{
    const struct Journey *j=&b->a->journey;
    const TbBool recent=j->last_battle && game.play_gameturn-j->last_battle<15*Minute;
    const int defence=b->urgent ? 45 : b->siege_warning ? 32 : b->mode==KaiA_Defensive ? 20 : 0;
    const int losses=recent ? min(50,10*(int)j->casualties+2*j->wounds) : 0;
    if (equipment)
    {
        /* Leave room for gear that can actually go on a supply road. */
        if (!strcmp(label,"Demolition Trap") || !strcmp(label,"Lava Trap") || !strcmp(label,"Boulder Trap"))
            return 1;
        if (!b->d->room_list_start[RoK_WORKSHOP]) return 5;
        int score=45+defence;
        if (strstr(label,"Door")) return score+(recent ? min(42,j->lost_doors*14) : 0);
        if (!strcmp(label,"Poison Gas Trap")) score+=min(32,b->corridors*9);
        else if (!strcmp(label,"Alarm Trap")) score+=b->enemy_fronts>=2 || b->siege_warning ? 35 : 0;
        else if (!strcmp(label,"Word of Power Trap")) score+=min(48,b->largest*7);
        else if (!strcmp(label,"Lightning Trap")) score+=b->mode==KaiA_Defensive ? 10 : 0;
        return score+(recent ? min(32,j->lost_traps*8) : 0);
    }
    if (!strcmp(label,"Training Room")) return 55+min(60,b->capped*12)+losses/3;
    if (!strcmp(label,"Workshop")) return 55+(b->pending ? 30 : 0)+defence;
    if (!strcmp(label,"Library")) return 56+(b->mode==KaiA_Build ? 20 : 0);
    if (!strcmp(label,"Bridge")) return b->bridge ? 130 : 35;
    if (!strcmp(label,"Heal")) return 52+defence+min(40,b->hurt*10)+losses;
    if (!strncmp(label,"Protect",7)) return 53+defence+losses;
    if (!strcmp(label,"Call to Arms")) return 53+defence+min(32,b->enemy_fronts*10);
    if (!strncmp(label,"Lightning",9)) return (b->mode==KaiA_Aggressive ? 65 : 43)+min(30,b->largest*5);
    if (!strcmp(label,"Sight of Evil") || !strcmp(label,"Speed Monster"))
        return b->s->goal==Question || b->s->goal==Scout ? 78 : b->s->goal ? 60 : 38;
    if (!strcmp(label,"Create Imp")) return b->d->num_active_diggers<6 ? 80 : 32;
    if (!strcmp(label,"Treasury") && world_gold_capped(b->p)) return 110;
    if (!strcmp(label,"Lair") || !strcmp(label,"Hatchery")) return b->full ? 55 : 39;
    return 25;
}

static void focus(struct Situation *b, int where)
{
    const PlayerNumber p = b->p;
    struct Plan *a = b->a;
    const int key = where ? Workshop : Library;
    const int access = policy(a,b->mode,key);
    const int speed = world_pentagram_level_speed(p, where, world_level_speed(p,where,&b->workers[where]));
    if (access == Manual || !world_leveling_on(p,where))
        return;
    int best = INT_MIN;
    struct WorldLevelEntry pick = {0};
    for (int k = where*2; k < where*2+2; ++k)
    {
        struct WorldLevelEntry list[16];
        const int n = world_level_entries(p,k,list,16);
        for (int j = 0; j < n; ++j)
        {
            const struct WorldLevelEntry e = list[j];
            if (a->pin[where] == e.entry + 1)
            {
                if (e.owned && e.level < e.top && e.level == a->level[where] && e.chosen)
                    return;
                a->pin[where] = 0;
            }
            if (!e.owned || e.level >= e.top || e.need <= 0) continue;
            int score = benefit(b,e.label,where);
            if (!where && score>=50) ++b->study_choices;
            if (where && e.kind > 0 && e.kind < 256)
                score += min(64, 8 * b->equipment[k-2][e.kind]) + (k == 3 ? 6 * a->pressure : 0);
            if (!k && get_room_kind_used_capacity_fraction(p,e.kind) >= 230)
                score += 35;
            score += (int)(45.0 * e.bar / e.need) + (e.chosen ? 10 : 0) - min(35,e.level * 4);
            /* The bar advances once per four turns. Allow a second
             * for the staff to change jobs before giving a deadline bonus. */
            const int step=4*speed/10;
            if (b->danger && b->deadline<=8*Minute && step>0 && b->d->total_money_owned>b->reserve &&
                4.0*(e.need-e.bar+step-1)/step+20<b->deadline)
                score+=b->urgent ? 65 : 25;
            if (score > best) { best = score; pick = e; }
        }
    }
    if (best == INT_MIN) return;
    char *advice=b->s->tip[key];
    if (where && (pick.kind_class==2 || pick.kind_class==3) && pick.kind>0 && pick.kind<256 &&
        b->equipment[pick.kind_class-2][pick.kind])
        snprintf(advice,128,"%s. %d already placed, including plans.",pick.label,b->equipment[pick.kind_class-2][pick.kind]);
    else if (!where && b->capped && !strcmp(pick.label,"Training Room"))
        snprintf(advice,128,"Training Room. %d of %d fighters at their level cap.",b->capped,b->fighters);
    else if (where && b->pending)
        snprintf(advice,128,"%s. %d Workshop orders waiting.",pick.label,b->pending);
    else if (!pick.kind_class && get_room_kind_used_capacity_fraction(p,pick.kind)>=230)
        snprintf(advice,128,"%s is nearly full.",pick.label);
    else
        snprintf(advice,128,"%s for %s. %d%% complete.",pick.label,
            b->urgent ? "defence" : where ? "the approaches" : "growth",(int)(100.0*pick.bar/pick.need));
    if (access == Auto && !pick.chosen)
    {
        world_level_focus_packet(p,pick.entry);
        a->pin[where] = 0; /* only a keeper's selection pins a level */
    }
}

static TbBool readable(struct Thing *t, PlayerNumber p)
{
    return !thing_is_dragged_or_pulled(t) && !thing_is_picked_up(t) && can_thing_be_picked_up_by_player(t,p);
}

static void books(struct Situation *b)
{
    const PlayerNumber p = b->p;
    const int access = policy(b->a,b->mode,Books);
    if (access == Manual) return;
    struct AssistBook options[3];
    int n = world_assist_offers(p,options);
    TbBool opened = false;
    if (!n)
    {
        int guard = 0;
        for (ThingIndex i = get_list_for_thing_class(TCls_Object)->index; i && guard++ < THINGS_COUNT;)
        {
            struct Thing *t = thing_get(i);
            if (thing_is_invalid(t)) break;
            i = t->next_of_class;
            if (!world_assist_research_book(p,t) || !readable(t,p)) continue;
            snprintf(b->s->tip[Books],128,"Read the available research book.");
            if (access == Auto)
            {
                activate_dungeon_special(t,get_player(p));
                n = world_assist_offers(p,options);
                opened = n>0;
            }
            break;
        }
    }
    if (!n) return;
    int best = 0, high = -1;
    for (int j = 0; j < n; ++j)
    {
        if (opened && !readable(options[j].thing,p)) continue;
        const int score = benefit(b,options[j].label,options[j].equipment) + (options[j].upgrade ? 0 : 1000);
        if (score > high) { best = j; high = score; }
    }
    const char *label=options[best].label;
    if (!strcmp(label,"Bridge") && b->bridge)
        snprintf(b->s->tip[Books],128,"Bridge. Water or lava blocks the current route.");
    else if (!strcmp(label,"Training Room") && b->capped)
        snprintf(b->s->tip[Books],128,"Training Room. %d fighters have reached their cap.",b->capped);
    else if (!strcmp(label,"Heal") && b->hurt)
        snprintf(b->s->tip[Books],128,"Heal. %d fighters are hurt.",b->hurt);
    else
        snprintf(b->s->tip[Books],128,"%s for %s.",label,b->urgent || options[best].equipment ? "defence" : "expansion");
    /* Only act on the offer just opened by this decision. Pending lore
     * from a human click, a mode change or a reload stays theirs. */
    if (opened && high>=0)
    {
        SYNCLOG("Assist player %d chooses %s from %d book options",(int)p,options[best].label,n);
        activate_dungeon_special(options[best].thing,get_player(p));
    }
}

#include "world_assist_vault.inc"

static void advance(struct Situation *b)
{
    const PlayerNumber p = b->p;
    struct Plan *a = b->a;
    struct Status *s = b->s;
    focus(b,0);
    focus(b,1);
    books(b);
    /* Ordinary jobs can plateau at half the stack. Remember the demand
     * briefly through a stack rebuild or a recall. A cap increase must
     * be filled and earn its own backlog before requesting another. */
    const int cap=world_pentagram_imp_cap(p,world_imp_cap_base(p));
    const TbBool full=world_imp_count(p)>=cap;
    if (full && b->d->digger_stack_length>=(unsigned)min(2*cap,DIGGER_TASK_MAX_COUNT/2))
    {
        s->busy_cap=cap;
        s->busy_until=game.play_gameturn+Minute/2;
    }
    if (policy(a,b->mode,Points) != Manual && world_pentagram_free(p) > 0)
    {
        const char *name = NULL;
        /* Swarm is immediately usable. Do not spend the only point on
         * a long prerequisite path just because it arrived during a raid. */
        const TbBool busy=full && s->busy_cap==cap && game.play_gameturn<s->busy_until &&
            world_pentagram_fx(p,WFX_IMP_CAP)<12; /* all three Swarm ranks add twelve */
        const TbBool breach=a->pressure>=2 && world_pentagram_group_pick(p,7)<0;
        const int preferred = busy ? WFX_IMP_CAP : breach ? WFX_FORTIFIER :
            b->workers[0]>=2 && b->study_choices>=3 && world_pentagram_group_pick(p,0)<0 ? WFX_ACADEMY :
            b->workers[0] && b->workers[1] ? WFX_LIBRARY_PCT :
            s->risk && !world_pentagram_fx(p,WFX_OMEN) && b->mode == KaiA_Defensive ? WFX_OMEN :
            s->goal == Scout && b->mode == KaiA_Aggressive ? WFX_KEEN_EYES : -1;
        const int next = world_pentagram_assist(p,a->build-1,preferred,&name);
        if (next >= 0)
        {
            snprintf(s->tip[Points],128,"%s on the %s path.",name,builds[a->build-1]);
            if (policy(a,b->mode,Points) == Auto)
            {
                if (world_keeper_ai_trace())
                    SYNCLOG("Assist player %d point, Imps %d of %d, queued %u, busy %d, pressure %d, risk %d",
                        (int)p,world_imp_count(p),cap,(unsigned)b->d->digger_stack_length,busy,a->pressure,s->risk);
                const uint8_t node = next;
                world_pentagram_packet_learn(p,&node,1);
            }
        }
    }
    if (world_champion_named(p) || game.world_ch_lost[p]) a->first_chosen = 1;
    if (b->candidate && policy(a,b->mode,Champion) != Manual)
    {
        struct Thing *t = b->candidate;
        snprintf(s->tip[Champion],128,"%s%s #%u for durability and combat strength.",
            a->first_chosen ? "Future candidate " : "",thing_model_name(t),(unsigned)t->index);
        if (policy(a,b->mode,Champion) == Auto && !a->first_chosen && !world_champion_named(p) && !b->disabled &&
            !world_champion_wait_seconds(p) && !world_raid_on(p))
            world_champion_packet_choose(p,t->index);
        if (world_champion_named(p)) a->first_chosen = 1;
    }
    if (b->wearer)
    {
        char gem_name[64];
        world_keepsake_name(&game.world_keepsakes[p][b->gem],gem_name,sizeof(gem_name));
        snprintf(s->tip[Gems],128,"Gem %d (%.48s) suits %.30s #%u.",b->gem+1,gem_name,thing_model_name(b->wearer),(unsigned)b->wearer->index);
        if (policy(a,b->mode,Gems) == Auto)
            world_keepsake_slot(p,b->gem,b->wearer,b->slot,"Computer Assist");
    }
}

/* One quiet recommendation at a time. Further advice is on demand.
 * The chat notice goes to the keeper alone, including a connected client. */
static void suggest(struct Situation *b)
{
    struct Status *s = b->s;
    if (game.play_gameturn < s->next_notice || s->phase == AsDefend) return;
    for (int i = 0; i < Areas; ++i)
    {
        if (policy(b->a,b->mode,i) != Suggest || !s->tip[i][0]) continue;
        uint32_t hash = 0;
        for (const char *c = s->tip[i]; *c; ++c)
            hash = hash*31u+(unsigned char)*c;
        if (s->last_tip[i] == hash) continue;
        char msg[196];
        snprintf(msg,sizeof(msg),"Assist suggests %s  (!assist %s)",s->tip[i],areas[i]);
        world_misdeeds_tell(b->p,msg);
        s->last_tip[i] = hash;
        s->next_notice = game.play_gameturn+3*Minute;
        return;
    }
}

static void staff(struct Situation *b, struct Computer2 *comp)
{
    if (b->mode == KaiA_Build || b->d->total_money_owned < b->reserve || b->s->phase == AsDefend || b->s->phase == AsCampaign ||
        is_task_in_progress_using_hand(comp) || is_task_in_progress(comp,CTT_MoveCreatureToPos))
        return;
    int guard = 0;
    for (ThingIndex i = b->d->creatr_list_start; i && guard++ < CREATURES_COUNT;)
    {
        struct Thing *t = thing_get(i);
        const struct CreatureControl *c = creature_control_get_from_thing(t);
        if (thing_is_invalid(t) || creature_control_invalid(c)) break;
        i = c->players_next_creature_idx;
        if (thing_is_creature_digger(t) || !available(t) || c->combat_flags || c->paydays_owed ||
            world_champion_is(t) || hunger_is_creature_hungry(t) || anger_is_creature_angry(t) ||
            get_creature_state_type(t) != CrStTyp_Idle || get_creature_health_permil(t) < 950 ||
            !can_thing_be_picked_up_by_player(t,b->p))
            continue;
        const TbBool workshop = b->workers[1] < (b->pending ? 3 : 1) && creature_can_do_manufacturing(t) &&
            world_workshop_has_work(b->p) && b->d->room_list_start[RoK_WORKSHOP];
        const TbBool library = !workshop && b->workers[0] < 2 && creature_can_do_research(t) && b->d->room_list_start[RoK_LIBRARY];
        if (!workshop && !library && ((b->urgent && !b->local_work) || !creature_can_be_trained(t) ||
            !world_assist_can_train(t))) continue;
        const CreatureJob job = workshop ? Job_MANUFACTURE : library ? Job_RESEARCH : Job_TRAIN;
        const RoomKind kind = workshop ? RoK_WORKSHOP : library ? RoK_LIBRARY : RoK_TRAINING;
        struct Coord3d pos;
        if (!creature_can_do_job_for_player(t,b->p,job,JobChk_None)) continue;
        int rguard = 0;
        for (RoomIndex r = b->d->room_list_start[kind]; r && rguard++ < ROOMS_COUNT; r = room_get(r)->next_of_owner)
            if (get_drop_position_for_creature_job_in_room(&pos,room_get(r),job,t) &&
                create_task_move_creature_to_pos(comp,t,pos,workshop ? CrSt_Manufacturing : library ? CrSt_Researching : CrSt_Training))
                return;
    }
}

static long range(const struct Situation *b, const struct Site *m)
{
    return max(llabs(m->x-b->hx),llabs(m->y-b->hy));
}

static int strength_required(const struct Site *m)
{
    if (m->kind == Wards || m->kind==Pack) return 3;
    if (m->kind == Camp) return 6;
    if (m->kind == Castle) return max(12,m->force);
    if (m->kind == Fortress) return max(8,m->force);
    if (m->kind == Outpost) return max(4,m->force);
    return 0;
}

static long payroll(const struct Dungeon *d,TbBool urgent,TbBool warned,TbBool siege)
{
    const long pay=max(2000L,(long)d->creatures_total_pay*((urgent || warned) ? 2 : 1)+1000);
    long arrival=0;
    if (world_undead_player(d->owner))
    {
        int order=Ur_Count;
        for (int i=Ur_Zombie;i<Ur_Count;++i)
        {
            const struct GraveStatus s=grave_status(d,i);
            if (s.gate==Gr_Open && s.order && s.order<order)
            {
                arrival=s.wage;
                order=s.order;
            }
        }
    }
    return pay+arrival+((warned || siege) && d->num_active_creatrs ? 1000 : 0);
}

/* Respect the coming payday while laying down rooms one slab at a
 * time. An empty dungeon must still be able to store gold and feed its
 * first creatures. The stock budget applies outside Computer Assist. */
long world_assist_reserve(PlayerNumber p,RoomKind kind)
{
    const struct Dungeon *d=get_players_num_dungeon(p);
    const struct Status *s=&status[p];
    TbBool hold=s->under_attack || s->phase==AsPrepare || s->phase==AsFortify || s->phase==AsDefend;
    long reserve=s->reserve;
    /* The stock room check can place a slab between switching on and
     * the first strategic decision. Forecast the same payroll then. */
    if (!s->valid)
    {
        int risk=0;
        const long time=world_assist_deadline(p,plans[p].last_raid,&risk);
        const TbBool warned=world_siege_dial(p)==1;
        hold=world_raid_on(p) || (risk && time<=(risk==3 ? 4*Minute : Minute));
        reserve=payroll(d,hold,warned,risk==3);
    }
    if (!hold && (kind==RoK_TREASURE || kind==RoK_GARDEN || kind==RoK_LAIR ||
        (world_undead_player(p) && (kind==RoK_BLOODY_POOL || kind==RoK_GRAVEYARD))) &&
        get_room_slabs_count(p,kind)<4) return d->creatures_total_pay;
    return max(2000L,reserve);
}

/* Budget the next few charges when assigning a new trainee. This
 * never cancels a training order the player has given. */
TbBool world_assist_can_train(const struct Thing *t)
{
    const long charge=calculate_correct_creature_training_cost(t);
    return charge<=0 || get_players_num_dungeon(t->owner)->total_money_owned >=
        world_assist_reserve(t->owner,0)+max(500L,6*charge);
}

long world_assist_study_reserve(PlayerNumber p,int where)
{
    const int mode=world_assist_mode(p);
    if (mode<0 || (unsigned)where>=2 || !status[p].valid || plans[p].pin[where] ||
        policy(&plans[p],mode,where ? Workshop : Library)!=Auto) return 0;
    return status[p].reserve;
}

/* The assistant owns only the next twelve exploration marks. A player
 * taking one off releases it immediately, even if they tag it again. */
void world_assist_release_mark(PlayerNumber p, int64_t wx, int64_t wy)
{
    struct Plan *a = &plans[p];
    if (!a->marks) return;
    for (int i = 0; i < 12; ++i)
        if (a->dig_x[i] == wx && a->dig_y[i] == wy)
            a->marks &= ~(1u<<i);
}

int world_assist_mark_space(PlayerNumber p)
{
    const struct Plan *a = &plans[p];
    int left = 12;
    for (int i = 0; i < 12; ++i)
    {
        if (!(a->marks & (1u<<i))) continue;
        MapSlabCoord x, y;
        if (world_engine_slab(a->dig_x[i],a->dig_y[i],&x,&y) ? find_from_task_list_by_slab(p,x,y) < 0 :
            !world_engine_slab_unloaded(a->dig_x[i],a->dig_y[i],&x,&y) || !world_dig_mark_held(x,y,p))
            plans[p].marks &= ~(1u<<i);
        else
            left--;
    }
    return left;
}

void world_assist_mark(PlayerNumber p, MapSlabCoord x, MapSlabCoord y, int branch)
{
    struct Plan *a = &plans[p];
    for (int i = 0; i < 12; ++i)
        if (!(a->marks & (1u<<i)))
        {
            int64_t wx,wy;
            world_slab_to_world(x,y,&wx,&wy);
            a->dig_x[i] = wx;
            a->dig_y[i] = wy;
            a->journey.dig_route[i] = branch;
            a->marks |= 1u<<i;
            return;
        }
}

static void clear_mark(PlayerNumber p,int i)
{
    struct Plan *a=&plans[p];
    a->marks &= ~(1u<<i);
    MapSlabCoord x,y;
    if (world_engine_slab(a->dig_x[i],a->dig_y[i],&x,&y))
    {
        if (find_from_task_list_by_slab(p,x,y)<0) return;
    }
    else if (!world_engine_slab_unloaded(a->dig_x[i],a->dig_y[i],&x,&y) || !world_dig_mark_held(x,y,p))
        return;
    untag_blocks_for_digging_in_area(slab_subtile(x,0),slab_subtile(y,0),p);
}

static void clear_route(PlayerNumber p,int branch)
{
    struct Plan *a = &plans[p];
    for (int i = 0; i < 12; ++i)
    {
        if (!(a->marks & (1u<<i)) || (branch>=0 && a->journey.dig_route[i]!=branch) ||
            (branch==-2 && a->journey.dig_route[i]==3)) continue;
        clear_mark(p,i);
    }
}

/* A completely blocked step is different from waiting for an Imp.
 * Leave time for a bridge or an opening, then try another objective. */
void world_assist_route_blocked(PlayerNumber p,TbBool blocked,TbBool idle)
{
    struct Plan *a=&plans[p];
    const GameTurn now=game.play_gameturn;
    /* An open floor can lead directly to a question mark with no work
     * an Imp can do. Give the claimant time to arrive, then try a side
     * entrance. A queued order across sleeping pages still counts. */
    if (idle && a->target && a->site[a->target-1].kind==Question &&
        now-a->last_progress>=Minute/2) blocked=true;
    if (!blocked || !a->target) { a->journey.blocked=0; return; }
    if (!a->journey.blocked) a->journey.blocked=now;
    else if (now-a->journey.blocked>=Minute/2)
    {
        struct Site *m=&a->site[a->target-1];
        m->retry=now+(hostile_site(m->kind) ? 5 : 2)*Minute;
        if (m->kind==Question && m->attempts<2) ++m->attempts;
        a->target=0;
        a->journey.blocked=0;
        clear_route(p,0);
    }
}

static void world_assist_pause_route(PlayerNumber p)
{
    clear_route(p,-1);
}

/* The player can take command mid-march. Stop issuing orders without
 * dragging the fighters out of their hands or erasing the learned map. */
static void release_party(struct Plan *a)
{
    a->target = 0;
    a->committed = a->deployment = a->withdrawing = 0;
    memset(a->party,0,sizeof(a->party));
}

void world_assist_stand_down(PlayerNumber p)
{
    /* mp: server */
    if (p<0 || p>=PLAYERS_MAX || netstate_is_client()) return;
    world_assist_pause_route(p);
    world_assist_clean(p,true);
    /* Changing models replaces Computer2. Hand the creature back and
     * return this computer's task chain to the shared pool first. */
    struct Computer2 *comp=get_computer_player(p);
    if (!computer_player_invalid(comp) && !dungeon_invalid(comp->dungeon) && comp->dungeon->owner==p)
    {
        if (comp->held_thing_idx)
            computer_force_dump_held_things_on_map(comp,&comp->dungeon->essential_pos);
        for (int i=0;comp->task_idx && i<COMPUTER_TASKS_COUNT;++i)
        {
            struct ComputerTask *head=get_computer_task(comp->task_idx);
            if (computer_task_invalid(head) || !remove_task(comp,head)) break;
        }
    }
    release_party(&plans[p]);
    memset(&status[p],0,sizeof(status[p]));
}

/* During an open window stay close to the Heart. Once the raid dots
 * appear, do not open a fresh tunnel facing the approaching party. */
static TbBool local_target(const struct Situation *b, int64_t x, int64_t y)
{
    const int64_t dx=x-b->hx, dy=y-b->hy;
    if (b->refuel && !b->recovering && !b->urgent && !b->raid)
        return max(llabs(dx),llabs(dy))<=max(60,b->reach);
    if (max(llabs(dx),llabs(dy))>32) return false;
    if (!b->raid || !b->a->front) return true;
    return dx*(b->a->front_x-b->hx)+dy*(b->a->front_y-b->hy)<=0;
}

#include "world_assist_routes.inc"
#include "world_assist_mining.inc"

/* Compare only unfinished ground and the kind of fighting ahead. A
 * claimed road leading to a distant entrance is already paid for. */
static TbBool operation_fits(const struct Situation *b,const struct Site *m,int need)
{
    if (!b->danger) return true;
    struct AssistOrders tmp={0};
    int remaining=road_end(b,m,&tmp);
    MapSlabCoord x,y;
    if (world_engine_slab(m->x,m->y,&x,&y) && seen(b->p,x,y) &&
        staging_ground(b->p,x,y,NULL,NULL)<=6) remaining=0;
    const int minutes=m->kind==Castle ? 6 : m->kind==Fortress ? 4 : m->kind==Outpost ? 2 : 1;
    const long work=(minutes+1)*Minute+min(100000,remaining)*32L+min(12,need)*64L;
    if (b->deadline>work) return true;
    /* With a second full garrison we can risk a short sortie before
     * an uncertain raid. A Siege always requires time to withdraw. */
    return b->danger==1 && !b->siege_warning && b->deadline>2*Minute &&
        b->healthy>=2*need+5 && !b->a->pressure && minutes<=2 && remaining<12;
}

static int choose_target(struct Situation *b)
{
    struct Plan *a = b->a;
    const long reach = b->reach;
    const int reserve = max(3,b->healthy / 3);
    int best = -1, score = INT_MIN;
    for (int i = 0; i < Sites; ++i)
    {
        const struct Site *m = &a->site[i];
        if ((m->kind==Wards || m->kind==Passage) && policy(a,b->mode,Puzzles)!=Auto) continue;
        if (!m->kind || m->kind==Hostile || m->kind==Cleared || m->retry>game.play_gameturn || range(b,m)>reach) continue;
        if (m->kind==Scout && (m->attempts || game.play_gameturn-m->seen>4*Minute)) continue;
        const int need = strength_required(m);
        if (b->d->total_money_owned<b->reserve && m->kind!=Ore && m->kind!=Mine &&
            m->kind!=Hoard && m->kind!=Scout && m->kind!=Portal) continue;
        if (b->local_work && (need || !local_target(b,m->x,m->y))) continue;
        if (b->recovering && m->kind!=Mine && m->kind!=Ore && m->kind!=Hoard) continue;
        if (b->refuel && m->kind!=Ore && m->kind!=Hoard && m->kind!=Mine && range(b,m)>32) continue;
        if (need && (need > Party || b->mode != KaiA_Aggressive || b->healthy - reserve < need ||
            b->disabled || !operation_fits(b,m,need)))
            continue;
        int priority = 20;
        switch (m->kind)
        {
        case Portal:
            priority = !world_undead_player(b->p) && !b->d->num_active_creatrs &&
                !b->d->room_list_start[RoK_ENTRANCE] ? 600 : b->full ? 195 : 96;
            if (m->force && m->force<=32 && b->d->room_list_start[RoK_ENTRANCE] &&
                !world_player_owns_portal_in(b->p,1u<<(m->force-1))) priority+=55;
            if (!safe_destination(b,m)) continue;
            priority+=portal_neighbours(b,m);
            break;
        case Mine:
            /* The first safe source of renewable income is worth a
             * road even when well supplied. Discount unfinished work. */
            if (i+1!=b->gem_route) continue;
            priority=410-min(240,b->mine_steps*3);
            break;
        case Ore: case Hoard:
            if (b->d->total_money_owned>=b->reserve+12000) continue;
            if (m->kind==Ore && (mining(b,m) || active_faces(a)>=face_limit(b))) continue;
            priority=b->d->total_money_owned<b->reserve ? 290 : 120;
            if (m->kind==Ore && (active_faces(a)>=2 || b->d->total_money_owned>=b->reserve+6000))
                priority-=90;
            if (b->d->total_money_owned<b->reserve+4000)
            {
                struct AssistOrders tmp={0};
                const int distance=road_end(b,m,&tmp);
                priority+=min(100L,range(b,m)/3)+65-min(28,distance)*5;
            }
            break;
        case Camp: priority=220; break;
        case Pack: priority=range(b,m)<28 ? 150 : 58; break;
        case Special: priority = 110; break;
        case Passage: priority = 255; break;
        case Book: priority = !b->d->room_list_start[RoK_LIBRARY] || !b->d->room_list_start[RoK_TRAINING] ? 220 : 145; break;
        case Question: priority = 90; break;
        case Recruit: priority = b->healthy < 8 ? 125 : 55; break;
        case Wards:
            priority = m->priority>=8 ? 320 : 145;
            break;
        case Outpost: case Fortress: case Castle:
            priority = 176 - (m->kind-Outpost)*8 - need;
            if (!b->d->room_list_start[RoK_LIBRARY] || !b->d->room_list_start[RoK_TRAINING])
                priority+=m->kind==Outpost ? 35 : 10;
            /* A ready staging point makes this a short raid. */
            if (m->seen == game.play_gameturn)
            {
                MapSlabCoord x,y;
                if (world_engine_slab(m->x,m->y,&x,&y) && staging_ground(b->p,x,y,NULL,NULL) <= 6)
                    priority += 110;
            }
            break;
        }
        if (!need && m->kind!=Portal && !safe_destination(b,m)) continue;
        priority -= min(110L,range(b,m)/3) + 18*m->attempts;
        if (a->target == i+1) priority += 35;
        if (m->kind==Castle && m->priority>=12) priority+=85;
        if (priority > score) { score = priority; best = i; }
    }
    if (best >= 0) return best;
    return !b->recovering && world_stream_can_scout() ? frontier(b,reach) : -1;
}

static void dispatch(struct Situation *b, struct AssistOrders *o)
{
    struct Plan *a = b->a;
    const GameTurn now = game.play_gameturn;
    if (!a->committed)
    {
        if (world_assist_mark_space(b->p)<7 && b->local_work) clear_route(b->p,-2);
        survey_mines(b);
    }
    const int i = a->committed && a->target ? a->target - 1 : choose_target(b);
    if (i < 0)
    {
        clear_route(b->p,-2);
        work_faces(b);
        a->target=0;
        return;
    }
    struct Site *m = &a->site[i];
    if (a->target != i+1)
    {
        /* Leave a working gem face tagged when another route opens.
         * Stand-down, threats or a full reserve release it normally. */
        clear_route(b->p,-2);
        a->target = i+1;
        a->last_progress = now;
        a->distance = a->journey.distance_high = UINT16_MAX;
        a->journey.blocked=0;
    }
    const int need = strength_required(m);
    const struct Site *way=m->kind==Mine ? &b->mine_pad : m;
    o->x = way->x;
    o->y = way->y;
    b->s->goal = m->kind;
    b->s->distance=range(b,m);
    b->s->heading=heading_of(m->x-b->hx,m->y-b->hy);
    o->local_work=b->local_work;
    if (o->phase == AsPrepare && (need || range(b,m) > 32))
    {
        world_assist_pause_route(b->p);
        return;
    }
    if (need) o->phase = AsCampaign;
    int remaining = a->committed ? 0 : road_end(b,way,o);
    int staging=INT_MAX;
    if (need && !a->committed)
    {
        MapSlabCoord x,y;
        if (world_engine_slab(m->x,m->y,&x,&y))
            staging=staging_ground(b->p,x,y,NULL,NULL);
        remaining=min(remaining,staging);
    }
    for (int k=1; !a->committed && k<=min(remaining,20); ++k)
    {
        MapSlabCoord x,y;
        if (!world_engine_slab(o->edge_x+(way->x-o->edge_x)*k/remaining,
            o->edge_y+(way->y-o->edge_y)*k/remaining,&x,&y) || !seen(b->p,x,y)) continue;
        const SlabKind kind=get_slabmap_block(x,y)->kind;
        if (kind==SlbT_LAVA || kind==SlbT_WATER) { b->bridge=true; break; }
    }
    if ((uint32_t)remaining < (a->distance | (uint32_t)a->journey.distance_high<<16))
    {
        a->distance = remaining & UINT16_MAX;
        a->journey.distance_high = (uint32_t)remaining>>16;
        a->last_progress = now;
    }
    if (!a->committed && (now - a->last_progress > 3*Minute || m->attempts >= 3))
    {
        world_assist_pause_route(b->p);
        m->retry = now + (need ? 10 : 4)*Minute;
        m->attempts = m->kind==Question ? 2 : 0;
        a->target = 0;
        return;
    }
    if (need && staging <= 6 && !a->committed && now >= a->next_party && m->seen == now)
    {
        o->party = min(Party,min(b->healthy-max(3,b->healthy/3),need+2));
        a->next_party = now + Minute;
        m->attempts++;
    }
    o->passage = m->kind == Passage;
    o->mine = m->kind == Mine;
    o->exit_wall = !b->urgent && !b->raid && !b->local_work && b->healthy>=5 &&
        b->mode==KaiA_Aggressive && !a->pressure && m->kind!=Scout;
    o->prospect = b->d->total_money_owned < b->reserve+2500 && !b->raid && !b->urgent &&
        (m->kind==Ore || m->kind==Mine || m->kind==Scout);
    o->first = m->kind == Portal && !world_undead_player(b->p) && !b->d->room_list_start[RoK_ENTRANCE];
    if (!o->first && !o->party && !a->committed) work_faces(b);
    /* A freshly assigned adjacent gold face is already connected.
     * Keep it when the next thought selects a different vein, otherwise
     * two jobs can cancel each other before an Imp reaches either. */
    if (m->kind==Ore && remaining==1)
    {
        if (active_faces(a)<face_limit(b)) o->mine=true;
        else remaining=0;
    }
    if (!o->first && !o->prospect &&
        (b->d->num_active_diggers < 4 || (!o->mine && b->d->digger_stack_length > 3*b->d->num_active_diggers))) return;
    o->dig = !a->committed && !o->party && remaining > (need ? 1 : 0);
    if (o->dig)
    {
        b->s->routes=1;
        alternate_approach(b,remaining,o);
        secondary_routes(b,o,m);
    }
    else for (int k=1; k<=2; ++k) clear_route(b->p,k);
    if (!need && !b->local_work && !b->urgent && (m->kind==Scout || b->stage>=2)) launch_survey(b);
}

static int party_member(const struct Plan *a, uint16_t rec)
{
    if (rec)
        for (int i = 0; i < Party; ++i)
            if (a->party[i] == rec) return i;
    return -1;
}

/* Leave a posted guard in place long enough to meet the approaching
 * party. The same creature may be in an adjoining octant on a bend. */
static int guard_post(const struct Status *s,uint16_t rec)
{
    if (rec && s->phase==AsDefend)
        for (int i=0;i<Party;++i)
            if (s->posted[i]==rec && s->relieved[i]>game.play_gameturn) return i;
    return -1;
}

/* The stock room check puts every creature without a lair to bed.
 * Do not pull a fit fighter off a sortie to pick a new bed or job.
 * Injuries, hunger, pay and anger still need attention. */
TbBool world_assist_on_duty(const struct Thing *t)
{
    const struct CreatureControl *c=creature_control_get_from_thing(t);
    return !creature_control_invalid(c) && t->owner<PLAYERS_MAX &&
        (party_member(&plans[t->owner],c->misdeed_id)>=0 || guard_post(&status[t->owner],c->misdeed_id)>=0) &&
        get_creature_health_permil(t)>=600 &&
        !c->paydays_owed && !hunger_is_creature_hungry(t) && !anger_is_creature_angry(t);
}

static int slabs(const struct Coord3d *x, const struct Coord3d *y)
{
    return max(abs(x->x.stl.num-y->x.stl.num),abs(x->y.stl.num-y->y.stl.num))/STL_PER_SLB;
}

/* Vanilla battle events can react to a party's own fights by dropping
 * the rest of the army at the gate. Keep those events local while the
 * planner owns a sortie. Defending the Heart always takes precedence. */
TbBool world_assist_holds_reserve(PlayerNumber p, const struct Coord3d *target)
{
    const int mode=world_assist_mode(p);
    if (mode!=KaiA_Aggressive && mode!=KaiA_Move) return false;
    const struct Plan *a=&plans[p];
    const struct Status *s=&status[p];
    const TbBool split=s->phase==AsDefend && s->fronts>1;
    /* An Imp can meet the raid long before it gets close enough
     * for AsDefend. Keep stock battle events from taking the entire
     * guard to a distant road, even before the next planner tick. */
    const TbBool home=s->under_attack || world_raid_on(p) || s->phase==AsPrepare;
    const TbBool field=a->committed || a->withdrawing || s->phase==AsCampaign || s->phase==AsFortify;
    if (!split && !field && !home) return false;
    const struct Thing *heart=find_players_dungeon_heart(p);
    return thing_exists(heart) && slabs(target,&heart->mappos)>(split ? 6 : field ? 12 : 20);
}

/* Judge the defenders we can see at the objective. No generator queries
 * or targeting by stale Thing indexes. */
static double opposition(PlayerNumber p, const struct Coord3d *at)
{
    double power = 0;
    int guard = 0;
    for (ThingIndex i = get_list_for_thing_class(TCls_Creature)->index; i && guard++ < CREATURES_COUNT;)
    {
        const struct Thing *t = thing_get(i);
        if (thing_is_invalid(t)) break;
        i = t->next_of_class;
        if ((t->owner != PLAYER_GOOD && !undead_keeper(t->owner)) || slabs(&t->mappos,at) > 10 ||
            !thing_revealed(t,p) || thing_is_picked_up(t) || creature_is_dying(t) || creature_is_invisible(t) ||
            creature_is_being_unconscious(t) || creature_is_kept_in_custody(t))
            continue;
        const struct CreatureControl *c = creature_control_get_from_thing(t);
        if (!creature_control_invalid(c))
            power += world_threat_power(t->model,c->exp_level+1) * max(0,get_creature_health_permil(t)) / 1000.0;
    }
    return power;
}

#include "world_assist_field.inc"

/* A destination can be safe but only reachable through a trap. Do
 * not keep sending replacements to the same job. Only interrupt the
 * outward leg of ordinary work, never a rescue, delivery or Expedition. */
static TbBool worker_outbound(const struct Thing *worker)
{
    if (worker->active_state!=CrSt_MoveToPosition || (worker->alloc_flags&TAlF_IsControlled)) return false;
    switch (worker->continue_state)
    {
    case CrSt_ImpArrivesAtDigDirt:
    case CrSt_ImpArrivesAtMineGold:
    case CrSt_ImpArrivesAtConvertDungeon:
    case CrSt_ImpArrivesAtImproveDungeon:
    case CrSt_ImpArrivesAtReinforce:
    case CrSt_ImpPicksUpGoldPile:
        return true;
    default: return false;
    }
}

void world_assist_delay_job(const struct Thing *worker)
{
    if (netstate_is_client() || !worker_outbound(worker)) return; /* mp: server */
    const PlayerNumber p=worker->owner;
    const struct CreatureControl *c=creature_control_get_from_thing(worker);
    const struct Thing *heart=find_players_dungeon_heart(p);
    if (creature_control_invalid(c) || !thing_exists(heart) || slabs(&c->moveto_pos,&heart->mappos)<=5) return;
    const MapSlabCoord sx=subtile_slab(c->moveto_pos.x.stl.num),sy=subtile_slab(c->moveto_pos.y.stl.num);
    if (!seen(p,sx,sy)) return;
    int64_t x,y;
    world_slab_to_world(sx,sy,&x,&y);
    struct Hazard *list=status[p].interrupted,*slot=list;
    for (int i=0;i<8;++i)
    {
        if (list[i].x==x && list[i].y==y) { slot=&list[i]; break; }
        if (list[i].until<slot->until) slot=&list[i];
    }
    *slot=(struct Hazard){.x=x,.y=y,.until=game.play_gameturn+3*Minute};
}

/* A job can remain on the stack after a trap, a spell or a collapsing
 * passage has just killed its worker. Remember a local loss even when
 * the cause was hidden. Never inspect an unrevealed trap for advice. */
void world_assist_lost_worker(const struct Thing *worker)
{
    const PlayerNumber p=worker->owner;
    if (netstate_is_client() || world_assist_mode(p)<0 || world_apart_thing(worker)) return; /* mp: server */
    const struct Thing *heart=find_players_dungeon_heart(p);
    if (!thing_exists(heart) || slabs(&worker->mappos,&heart->mappos)<=5) return;
    world_assist_delay_job(worker);
    int64_t x,y;
    world_slab_to_world(subtile_slab(worker->mappos.x.stl.num),subtile_slab(worker->mappos.y.stl.num),&x,&y);
    struct Hazard *list=status[p].worker_loss,*slot=list;
    const GameTurn now=game.play_gameturn;
    TbBool repeat=false;
    for (int i=0;i<12;++i)
    {
        if (list[i].until<slot->until) slot=&list[i];
        if (list[i].until>now && llabs(list[i].x-x)<=10 && llabs(list[i].y-y)<=10)
        {
            repeat=true;
            list[i].losses=2;
            list[i].until=now+10*Minute;
            if (list[i].x==x && list[i].y==y) return;
        }
    }
    *slot=(struct Hazard){.x=x,.y=y,.losses=repeat ? 2 : 1,.until=now+(repeat ? 10 : 3)*Minute};
}

static TbBool worker_danger(PlayerNumber p,MapSlabCoord x,MapSlabCoord y)
{
    if (netstate_is_client() || !seen(p,x,y)) return false; /* mp: server */
    if (field_trap(p,x,y)) return true;
    const struct Hazard *list=status[p].worker_loss;
    if (!list[0].until) return false;
    int64_t wx,wy;
    world_slab_to_world(x,y,&wx,&wy);
    for (int i=0;i<12;++i)
    {
        const int r=list[i].losses>1 ? 10 : 4;
        if (list[i].until>game.play_gameturn && llabs(list[i].x-wx)<=r && llabs(list[i].y-wy)<=r) return true;
    }
    return false;
}

TbBool world_assist_worker_at_risk(const struct Thing *worker)
{
    return worker_outbound(worker) && worker_danger(worker->owner,
        subtile_slab(worker->mappos.x.stl.num),subtile_slab(worker->mappos.y.stl.num));
}

TbBool world_assist_unsafe_claim(PlayerNumber p,MapSlabCoord x,MapSlabCoord y)
{
    if (netstate_is_client()) return false; /* mp: server */
    if (worker_danger(p,x,y)) return true;
    const struct Hazard *list=status[p].interrupted;
    if (!list[0].until) return false;
    int64_t wx,wy;
    world_slab_to_world(x,y,&wx,&wy);
    for (int i=0;i<8;++i)
        if (list[i].until>game.play_gameturn && llabs(list[i].x-wx)<=2 && llabs(list[i].y-wy)<=2)
            return true;
    return false;
}

/* Stage a bounded group on owned ground, one movement per thought. The
 * generic defend task can select the same creature twice and cannot tell
 * which troops should be recalled after the mission. */
/* Physical headcount and combat strength are separate constraints. A
 * single veteran can account for more than half a young army's power. */
static int home_percent(const struct Situation *b)
{
    if (b->raid || b->disabled) return 100;
    if (b->danger==3 && b->deadline<=6*Minute) return 90;
    if (b->danger && b->deadline<=2*Minute) return 60;
    if (world_safe_day() || world_pentagram_rest_on(b->p,world_day_number()) || !b->danger) return 20;
    return 35+min(15,3*b->a->pressure);
}

/* Include chip damage from traps between fights. The weakest party
 * member gets the next affordable Heal. No empty
 * casts, and keep the same wage reserve in the faster combat loop. */
static void support_party(struct Situation *b,struct Computer2 *comp,struct Thing **team,int n)
{
    struct Journey *j=&b->a->journey;
    const GameTurn now=game.play_gameturn;
    if (now<j->next_heal || !computer_able_to_use_power(comp,PwrK_HEALCRTR,0,1) ||
        b->d->total_money_owned-compute_power_price(b->p,PwrK_HEALCRTR,0)<b->reserve) return;
    struct Thing *pick=NULL;
    int weakest=700;
    for (int k=0;k<n;k++)
    {
        struct Thing *t=team[k];
        const int hp=get_creature_health_permil(t);
        if (hp<weakest && !creature_is_sleeping(t) &&
            (creature_control_get_from_thing(t)->combat_flags || world_assist_on_duty(t) || hp<600) &&
            subtile_revealed(t->mappos.x.stl.num,t->mappos.y.stl.num,b->p))
        {
            pick=t;
            weakest=hp;
        }
    }
    if (!pick) return;
    j->next_heal=now+80;
    if (magic_use_available_power_on_thing(b->p,PwrK_HEALCRTR,0,pick->mappos.x.stl.num,pick->mappos.y.stl.num,
        pick,PwMod_Default)==Lb_SUCCESS)
        j->next_heal=now+160;
}

/* Prefer an equally strong fighter who can stay out through the
 * assault. Keep the real combat power for all reserve calculations. */
static double field_stamina(const struct Thing *t)
{
    const struct CreatureControl *c=creature_control_get_from_thing(t);
    const int hunger=creature_stats_get_from_thing(t)->hunger_rate;
    if (!hunger || c->hunger_level<=0) return 1.0;
    const int rate=world_game_rule(WgrR_Hunger);
    if (!rate) return 1.0;
    const int ahead=rate==1 ? Minute/2 : rate==2 ? Minute : rate==4 ? 4*Minute : rate==5 ? 8*Minute : 2*Minute;
    return 0.65+0.35*max(0,min(ahead,hunger-c->hunger_level))/ahead;
}

static void assist_campaign(struct Situation *b, struct Computer2 *comp, const struct Coord3d *heart, struct AssistOrders *o)
{
    struct Plan *a = b->a;
    const GameTurn now = game.play_gameturn;
    const PlayerNumber p = b->p;
    if (!a->committed && !o->party) return;
    if (b->mode == KaiA_Build) { release_party(a); return; }
    MapSlabCoord x = 0, y = 0;
    const TbBool active = o->phase == AsCampaign && a->target &&
        world_engine_slab(o->x,o->y,&x,&y) && seen(p,x,y);
    struct Coord3d at = *heart;
    if (active)
    {
        at.x.val = subtile_coord_center(slab_subtile_center(x));
        at.y.val = subtile_coord_center(slab_subtile_center(y));
    }
    if (!a->committed && o->party && active)
    {
        field_start(&a->field,o->x,o->y);
        const double required=1.5*opposition(p,&at);
        b->s->objective=0;
        const int limit=min(Party,b->healthy-max(3,b->healthy/3));
        a->deployment=o->party;
        while (a->deployment<limit && b->power*a->deployment/max(1,b->healthy)<required)
            ++a->deployment;
        b->s->peak_party=0;
        a->return_by = now + 2*Minute;
        a->withdrawing = 0;
        if (b->power*a->deployment/max(1,b->healthy)<required)
        {
            a->site[a->target-1].retry = now+4*Minute;
            a->target = 0;
            o->dig = false;
            return;
        }
    }
    if (!active || now >= a->return_by || b->disabled || b->urgent)
        a->withdrawing = 1;
    const TbBool busy = is_task_in_progress_using_hand(comp) || is_task_in_progress(comp,CTT_MoveCreatureToPos);
    struct Thing *team[Party];
    int guard = 0, live = 0, ready = 0, ranged=0;
    double power=0,strongest=0,missile=0,home=0,leader=0;
    struct Thing *tank=NULL;
    struct Thing *shooter=NULL;
    struct Thing *next = NULL, *recall = NULL;
    for (ThingIndex i = b->d->creatr_list_start; i && guard++ < CREATURES_COUNT;)
    {
        struct Thing *t = thing_get(i);
        const struct CreatureControl *c = creature_control_get_from_thing(t);
        if (thing_is_invalid(t) || creature_control_invalid(c)) break;
        i = c->players_next_creature_idx;
        if (thing_is_creature_digger(t) || world_assist_locked(t)) continue;
        const int idx = party_member(a,c->misdeed_id);
        const double strength = world_threat_power(t->model,c->exp_level+1);
        if (idx >= 0)
        {
            if (!available(t)) continue;
            /* A fighter on a long march home to eat, heal or collect
             * wages should not count as fighting strength for minutes.
             * Wait until they have actually left the site and moved
             * towards home. Deep castle rooms stay part of the fight. */
            const int home_distance=slabs(&t->mappos,heart);
            const int gate_distance=slabs(&t->mappos,&at);
            const TbBool near_home=home_distance<=20 && gate_distance>home_distance+4;
            const TbBool leaving=active && a->field.observed && gate_distance>12 &&
                home_distance+6<slabs(&at,heart) && t->active_state==CrSt_MoveToPosition &&
                (t->continue_state==CrSt_CreatureArrivedAtGarden ||
                 t->continue_state==CrSt_CreatureTakeSalary || t->continue_state==CrSt_AtLairToSleep) &&
                max(llabs(a->field.centre_x-o->x),llabs(a->field.centre_y-o->y))+a->field.observed<gate_distance;
            if (active && !a->withdrawing && idx<a->committed && !c->combat_flags && (near_home || leaving) &&
                (hunger_is_creature_hungry(t) || c->paydays_owed || creature_is_sleeping(t) ||
                 get_creature_health_permil(t)<600 || home_distance<6))
            {
                field_relieve(a,idx);
                if (world_keeper_ai_trace())
                    SYNCLOG("Assist player %d relieves %s back at home, %d still assigned",(int)p,thing_model_name(t),a->committed);
                continue;
            }
            if (live>=Party) break;
            field_injury(&a->field,t,idx);
            team[live++]=t;
            if (creature_has_ranged_weapon(t) && creature_stats_get_from_thing(t)->attack_preference==AttckT_Ranged)
                ranged++;
            power += strength * get_creature_health_permil(t) / 1000.0;
            if (slabs(&t->mappos,heart) < 6 && a->withdrawing)
                a->party[idx] = 0;
            else if (can_thing_be_picked_up_by_player(t,p) && (!recall || t->health < recall->health))
                recall = t;
            continue;
        }
        if (!available(t) || c->combat_flags || c->paydays_owed || get_creature_health_permil(t) < 850 ||
            creature_is_called_to_arms(t) || anger_is_creature_angry(t) || hunger_is_creature_hungry(t) ||
            !can_thing_be_picked_up_by_player(t,p) || world_champion_is(t)) continue;
        ++ready;
        home+=strength;
        const double rating=strength*field_stamina(t);
        if (!live && creature_stats_get_from_thing(t)->attack_preference!=AttckT_Ranged)
        {
            const double rank=rating*(1.0+min(200L,calculate_correct_creature_armour(t))/255.0)+
                min(4000,c->max_health)/60.0;
            if (rank>leader) { leader=rank; tank=t; }
        }
        if (creature_has_ranged_weapon(t) && creature_stats_get_from_thing(t)->attack_preference==AttckT_Ranged &&
            rating>missile) { shooter=t; missile=rating; }
        if (rating > strongest) { next = t; strongest = rating; }
    }
    /* Send a front line first. Behind it, prefer one ranged fighter
     * in three if the best one can keep up with the group. */
    if (live>0 && 3*ranged<live && shooter && missile*2>=strongest)
        next=shooter;
    if (!live && tank && leader>=strongest*0.7) next=tank;
    if (next)
    {
        const double away=world_threat_power(next->model,creature_control_get_from_thing(next)->exp_level+1);
        const int share=home_percent(b);
        if ((home-away)*100<(home+power)*share)
        {
            /* Try a lighter escort before leaving the strongest at home. */
            next=NULL;
            guard=0;
            double best=0;
            for (ThingIndex i=b->d->creatr_list_start;i && guard++<CREATURES_COUNT;)
            {
                struct Thing *u=thing_get(i);
                const struct CreatureControl *c=creature_control_get_from_thing(u);
                if (thing_is_invalid(u) || creature_control_invalid(c)) break;
                i=c->players_next_creature_idx;
                if (party_member(a,c->misdeed_id)>=0 || !available(u) || thing_is_creature_digger(u) ||
                    world_champion_is(u) || c->combat_flags || c->paydays_owed || get_creature_health_permil(u)<850 ||
                    creature_is_called_to_arms(u) || anger_is_creature_angry(u) || hunger_is_creature_hungry(u) ||
                    !can_thing_be_picked_up_by_player(u,p)) continue;
                const double strength=world_threat_power(u->model,c->exp_level+1);
                if (strength>best && (home-strength)*100>=(home+power)*share) { best=strength; next=u; }
            }
        }
    }
    const int reserve = max(3,(ready+a->committed+2)/3);
    if (!a->committed && active && !a->withdrawing)
    {
        /* The strategic count includes wounded and hungry creatures,
         * the Champion and fighters temporarily unavailable to the hand.
         * Defer a sortie that cannot actually leave a guard behind. */
        struct Site *site=&a->site[a->target-1];
        if (!next || ready-reserve<strength_required(site) ||
            home*(100-home_percent(b))<150*opposition(p,&at))
        {
            if (site->attempts) --site->attempts;
            site->retry=now+Minute/2;
            a->next_party=site->retry;
            a->deployment=0;
            a->target=0;
            o->party=0;
            return;
        }
        a->deployment=min(a->deployment,ready-reserve);
    }
    if (active && !a->withdrawing)
    {
        const struct ShIntel *v=site_report(o->x,o->y);
        /* A ritual can finish in 36 seconds. Use the remaining assault
         * allowance when the warning appears. Never take the home guard. */
        if (v && (v->ritual==3 || (v->ritual==2 && v->seconds)))
            a->deployment=max(a->deployment,min(Party,a->committed+ready-reserve));
    }
    const double enemy = active && a->committed >= 3 ? opposition(p,&at) : 0;
    /* Take losses as a fraction of the force actually sent. The hand
     * may just have pulled most of the party out of a boulder's way. */
    b->s->peak_party=max(b->s->peak_party,a->committed);
    if ((b->s->peak_party>=3 && 2*(a->committed-live)>b->s->peak_party) ||
        (a->committed>=3 && a->committed==a->deployment && power<enemy))
        a->withdrawing=1;
    if (world_keeper_ai_trace() && now%320==0)
        SYNCLOG("Assist sortie %d, active %d, field %d/%d, ready %d, strength %d/%d, retreat %d",
            (int)p, active,live,a->committed,ready,(int)power,(int)enemy,a->withdrawing);
    /* Let a rolling boulder pass before sending the next rank. Normal
     * withdrawal still has priority over holding at the gate. */
    if (active && !a->withdrawing && now<b->s->cover_until) return;
    if (active && !a->withdrawing && live)
    {
        if (!a->field.began) field_start(&a->field,o->x,o->y);
        support_party(b,comp,team,live);
        field_advance(b,team,live,a->site[a->target-1].kind);
    }
    if (busy || is_task_in_progress(comp,CTT_MoveCreatureToPos)) return;
    if (a->withdrawing)
    {
        o->dig = false;
        if (recall)
        {
            if (create_task_move_creature_to_pos(comp,recall,*heart,CrSt_CreatureDoingNothing))
            {
                const int idx = party_member(a,creature_control_get_from_thing(recall)->misdeed_id);
                if (idx >= 0) a->party[idx] = 0;
            }
            return;
        }
        if (a->target && a->field.finished)
        {
            const struct Field *f=&a->field;
            for (int j=0; j<Sites; ++j)
            {
                struct Site *m=&a->site[j];
                if (hostile_site(m->kind) && llabs(m->x-f->centre_x)<=f->observed && llabs(m->y-f->centre_y)<=f->observed)
                    memset(m,0,sizeof(*m));
            }
            a->site[a->target-1]=(struct Site){.x=f->centre_x,.y=f->centre_y,.kind=Cleared,.seen=now,.force=f->observed};
        }
        else if (a->target && strength_required(&a->site[a->target-1]))
        {
            struct Site *site=&a->site[a->target-1];
            if (b->urgent && site->attempts) site->attempts--; /* an interrupted sortie */
            /* Do not abandon a breached position for five minutes just
             * because the first wave needed food or healing. A fresh
             * deployment still has to pass readiness and strength checks. */
            const TbBool close_gate=a->field.observed && a->field.depth>=6 && now<a->field.progress+Minute;
            const TbBool deep_castle=site->kind==Castle && a->field.depth>=24 &&
                now<a->field.progress+3*Minute;
            const TbBool foothold=(close_gate || deep_castle) && site->attempts<3;
            site->retry=now+(b->urgent || foothold ? 1 : 3+2*site->attempts)*Minute;
        }
        release_party(a);
        a->recover = max(a->recover,now+Minute/2);
        return;
    }
    if (!next || a->committed >= a->deployment || ready <= reserve ||
        b->d->total_money_owned < b->reserve) return;
    int sx,sy;
    if (staging_ground(p,x,y,&sx,&sy) <= 6)
    {
        const uint16_t rec = world_misdeeds_record_of(next);
        if (rec && create_task_move_creature_to_subtile(comp,next,slab_subtile_center(sx),slab_subtile_center(sy),CrSt_CreatureDoingNothing))
        {
            a->party[a->committed++] = rec;
            SYNCLOG("Assist player %d stages %d of %d for %s (%s)",(int)p,a->committed,a->deployment,goals[b->s->goal],thing_model_name(next));
        }
    }
}

static void defence_watch(PlayerNumber p);

/* A guard, gate or trapped corridor can change in less than one
 * economic tick. Only active battles need the faster combat cadence. */
void world_assist_watch(PlayerNumber p)
{
    struct Plan *a=&plans[p];
    if (!a->committed || !a->target)
    {
        if (status[p].valid && status[p].phase==AsDefend && (game.play_gameturn+(GameTurn)p*7)%16==0)
            defence_watch(p);
        return;
    }
    /* mp: server */
    if (netstate_is_client() || world_assist_mode(p)!=KaiA_Aggressive || world_boss_player_away(p)) return;
    struct Computer2 *comp=get_computer_player(p);
    const struct Thing *heart=find_players_dungeon_heart(p);
    if (computer_player_invalid(comp) || dungeon_invalid(comp->dungeon) || !thing_exists(heart)) return;
    struct Situation b={.p=p,.mode=KaiA_Aggressive,.a=a,.s=&status[p],.d=comp->dungeon};
    const unsigned step=(game.play_gameturn+(GameTurn)p*7)%16;
    if (!a->withdrawing && b.s->phase==AsCampaign)
        field_take_cover(&b,comp,&heart->mappos);
    if (step) return;
    b.disabled=world_champion_debuff(p);
    b.urgent=world_raid_on(p) || b.s->under_attack || b.d->times_broken_into>a->breaches;
    b.reserve=b.s->reserve;
    b.danger=b.s->risk;
    b.raid=b.urgent;
    b.deadline=b.s->deadline;
    const struct Site *m=&a->site[a->target-1];
    struct AssistOrders o={.phase=b.s->phase,.x=m->x,.y=m->y};
    assist_campaign(&b,comp,&heart->mappos,&o);
}

static void champion_support(struct Situation *b, struct Computer2 *comp, const struct Coord3d *heart)
{
    struct Thing *t = b->champ;
    if (!t || policy(b->a,b->mode,Guard) != Auto || b->disabled || creature_is_called_to_arms(t)) return;
    const PlayerNumber p = b->p;
    struct Plan *a = b->a;
    const struct CreatureControl *c = creature_control_get_from_thing(t);
    const int hp = get_creature_health_permil(t);
    if (game.play_gameturn < a->last_support + 200) return;
    if (c->combat_flags && hp >= 400)
    {
        const PowerKind spell = hp < 800 ? PwrK_HEALCRTR : PwrK_PROTECT;
        if ((spell != PwrK_PROTECT || !creature_under_spell_effect(t,CSAfF_Armour)) &&
            computer_able_to_use_power(comp,spell,0,1) && b->d->total_money_owned-compute_power_price(p,spell,0) >= b->reserve &&
            magic_use_available_power_on_thing(p,spell,0,t->mappos.x.stl.num,t->mappos.y.stl.num,t,PwMod_Default) == Lb_SUCCESS)
            a->last_support = game.play_gameturn;
    }
    if (hp < 800 || c->combat_flags || creature_is_sleeping(t) || !can_thing_be_picked_up_by_player(t,p) ||
        is_task_in_progress_using_hand(comp) || is_task_in_progress(comp,CTT_MoveCreatureToPos)) return;
    if (b->s->phase == AsCampaign ? a->committed < 3 : b->s->phase != AsDefend) return;
    if (b->mode == KaiA_Defensive || b->mode == KaiA_Build) return; /* no rally drops */
    /* No group may be left to support. With automatic care, bring
     * the last fit Champion to the Heart when a raider gets through. */
    if (b->s->phase==AsDefend && b->inner && b->fighters-b->hurt<=2)
    {
        const MapSubtlCoord x=heart->x.stl.num,y=heart->y.stl.num;
        if (slabs(&t->mappos,heart)>5 && !c->paydays_owed && !hunger_is_creature_hungry(t) &&
            !anger_is_creature_angry(t) && !creature_is_fleeing_combat(t) && can_drop_thing_here_as(x,y,p,0,true) &&
            !is_dangerous_drop_subtile(x,y) && create_task_move_creature_to_pos(comp,t,*heart,CrSt_CreatureDoingNothing))
        {
            a->last_support=game.play_gameturn;
            SYNCLOG("Assist player %d brings the Champion to its threatened Heart",(int)p);
        }
        return;
    }
    /* Stand slightly behind an engaged group, never at an unseen objective. */
    struct Coord3d group=*heart;
    struct Coord3d engaged[64];
    int n=0, guard=0, count=0;
    for (ThingIndex i = b->d->creatr_list_start; i && guard++ < CREATURES_COUNT;)
    {
        const struct Thing *u = thing_get(i);
        const struct CreatureControl *cc = creature_control_get_from_thing(u);
        if (thing_is_invalid(u) || creature_control_invalid(cc)) break;
        i = cc->players_next_creature_idx;
        if (!cc->combat_flags || thing_is_creature_digger(u) || !available(u)) continue;
        if (b->s->phase == AsDefend ? slabs(&u->mappos,heart) > 20 : party_member(a,cc->misdeed_id) < 0) continue;
        engaged[count++]=u->mappos;
        if (count==64) break;
    }
    /* One isolated skirmisher is not the centre of a Siege. Centre
     * the five-slab aura behind the densest group on the line. */
    for (int i=0;i<count;++i)
    {
        int neighbours=0;
        for (int k=0;k<count;++k) neighbours+=slabs(&engaged[i],&engaged[k])<=4;
        if (neighbours>n) { n=neighbours; group=engaged[i]; }
    }
    if (n<2 || slabs(&t->mappos,&group)<=5) return;
    const int x = subtile_slab(group.x.stl.num), y = subtile_slab(group.y.stl.num);
    int best = INT_MAX, bx = 0, by = 0;
    for (int dy = -3; dy <= 3; ++dy)
        for (int dx = -3; dx <= 3; ++dx)
        {
            if (!seen(p,x+dx,y+dy)) continue;
            const MapSubtlCoord sx = slab_subtile_center(x+dx), sy = slab_subtile_center(y+dy);
            if (!can_drop_thing_here_as(sx,sy,p,0,true) || is_dangerous_drop_subtile(sx,sy)) continue;
            int covered=0;
            for (int k=0;k<count;++k)
                covered+=max(abs(sx-engaged[k].x.stl.num),abs(sy-engaged[k].y.stl.num))<=5*STL_PER_SLB;
            const int dist=abs(sx-heart->x.stl.num)+abs(sy-heart->y.stl.num)-covered*64;
            if (covered>=2 && dist<best) { best=dist; bx=sx; by=sy; }
        }
    if (best < INT_MAX && create_task_move_creature_to_subtile(comp,t,bx,by,CrSt_CreatureDoingNothing))
        a->last_support = game.play_gameturn;
}

/* A retreat should not put the casualty in a second fight. Check
 * visible hostiles, including rival Keepers, at the destination. */
static TbBool shelter(PlayerNumber p,const struct Coord3d *pos)
{
    const MapSubtlCoord x=pos->x.stl.num,y=pos->y.stl.num;
    if (!seen(p,subtile_slab(x),subtile_slab(y)) || !can_drop_thing_here_as(x,y,p,0,true) ||
        is_dangerous_drop_subtile(x,y)) return false;
    int guard=0;
    for (ThingIndex i=get_list_for_thing_class(TCls_Creature)->index;i && guard++<CREATURES_COUNT;)
    {
        const struct Thing *t=thing_get(i);
        if (thing_is_invalid(t)) return false;
        i=t->next_of_class;
        if (slabs(&t->mappos,pos)<=5 && players_are_enemies(p,t->owner) && !thing_is_picked_up(t) &&
            !creature_is_invisible(t) && !creature_is_dying(t) && !creature_is_being_unconscious(t) &&
            !creature_is_kept_in_custody(t) && thing_revealed(t,p)) return false;
    }
    return true;
}

/* A rest order should free the hand once the fighter is already at
 * the lair. Reject stale totem slots and a bed on a breached approach. */
TbBool world_assist_can_carry_to_lair(const struct Thing *t,const struct Thing *bed)
{
    if (!available(t) || !thing_exists(bed) || bed->class_id!=TCls_Object || bed->owner!=t->owner ||
        bed->lair.belongs_to!=t->index || !creature_has_lair_room(t) ||
        slabs(&t->mappos,&bed->mappos)<=4 || !can_thing_be_picked_up_by_player(t,t->owner)) return false;
    const struct Room *room=subtile_room_get(bed->mappos.x.stl.num,bed->mappos.y.stl.num);
    return room_exists(room) && room->owner==t->owner && room->index==creature_control_get_from_thing(t)->lair_room_id &&
        shelter(t->owner,&bed->mappos);
}

/* Keep the fight at the Heart manned. Outside it, a badly wounded
 * defender can be taken out of combat or helped on the way back.
 * Campaign parties already have their own support and recall orders. */
static TbBool rescue_fighter(struct Situation *b,struct Computer2 *comp,const struct Coord3d *heart)
{
    if (!b->hurt || b->mode==KaiA_Build || b->a->committed || game.play_gameturn<b->s->next_rescue) return false;
    int guard=0,lowest=300;
    struct Thing *pick=NULL;
    for (ThingIndex i=b->d->creatr_list_start;i && guard++<CREATURES_COUNT;)
    {
        struct Thing *t=thing_get(i);
        const struct CreatureControl *c=creature_control_get_from_thing(t);
        if (thing_is_invalid(t) || creature_control_invalid(c)) break;
        i=c->players_next_creature_idx;
        if (!available(t) || thing_is_creature_digger(t) || world_champion_is(t) || creature_is_sleeping(t) ||
            slabs(&t->mappos,heart)<=6 || (!c->combat_flags && !creature_is_fleeing_combat(t)) ||
            !can_thing_be_picked_up_by_player(t,b->p)) continue;
        const int hp=get_creature_health_permil(t);
        if (hp<lowest) { lowest=hp; pick=t; }
    }
    if (!pick) return false;
    const struct Thing *bed=thing_get(creature_control_get_from_thing(pick)->lairtng_idx);
    const TbBool home=world_assist_can_carry_to_lair(pick,bed);
    if (!home && !shelter(b->p,heart)) return false;
    if (!create_task_move_creature_to_pos(comp,pick,home ? bed->mappos : *heart,
        home ? CrSt_CreatureGoingHomeToSleep : CrSt_CreatureDoingNothing)) return false;
    b->s->next_rescue=game.play_gameturn+(b->s->phase==AsDefend ? 40 : 160);
    SYNCLOG("Assist player %d sends wounded %s to the %s at %d per mille health",
        (int)b->p,thing_model_name(pick),home ? "lair" : "Heart",lowest);
    return true;
}

static void protect(struct Situation *b, struct Computer2 *comp, const struct Coord3d *heart)
{
    const TbBool retreat = b->disabled || b->s->phase == AsPrepare || b->s->phase == AsFortify ||
        b->s->phase == AsDefend || b->s->phase == AsRecover;
    const PlayerNumber p = b->p;
    if (is_task_in_progress_using_hand(comp) || is_task_in_progress(comp,CTT_MoveCreatureToPos)) return;
    if (b->disabled && policy(b->a,b->mode,Guard)!=Manual)
    {
        struct Thing *t=thing_get(game.world_ch_thing[p]);
        const TbBool held=game.world_ch_lost[p] && thing_exists(t) && t->owner==p;
        snprintf(b->s->tip[Guard],128,"%s Army at half damage. Campaigns suspended.",
            held ? "Champion captured." : game.world_ch_lost[p] ? "Champion lost." : "Champion recovering.");
        /* Attempt extraction only if the ordinary Hand permits it.
         * A prison, possession or an unrevealed tile is never bypassed. */
        if (held && b->mode!=KaiA_Build && policy(b->a,b->mode,Guard)==Auto && world_champion_is(t) &&
            !(t->alloc_flags&TAlF_IsControlled) && !world_assist_locked(t) && !thing_is_picked_up(t) &&
            subtile_revealed(t->mappos.x.stl.num,t->mappos.y.stl.num,p) && can_thing_be_picked_up_by_player(t,p) &&
            create_task_move_creature_to_pos(comp,t,*heart,CrSt_CreatureDoingNothing)) return;
    }
    if (!b->disabled && b->champ && policy(b->a,b->mode,Guard) != Manual)
    {
        struct Thing *t = b->champ;
        const TbBool hurt = get_creature_health_permil(t) < 580;
        const struct CreatureControl *c = creature_control_get_from_thing(t);
        const struct Thing *lair = thing_get(c->lairtng_idx);
        if (hurt && (thing_exists(lair) || slabs(&t->mappos,heart)>6) && !creature_is_sleeping(t) &&
            get_creature_state_besides_interruptions(t) != CrSt_CreatureGoingHomeToSleep)
        {
            snprintf(b->s->tip[Guard],128,"Withdraw the wounded Champion to %s.",thing_exists(lair) ? "its lair" : "the Heart");
            const TbBool bed=world_assist_can_carry_to_lair(t,lair);
            if (b->mode!=KaiA_Build && policy(b->a,b->mode,Guard)==Auto && can_thing_be_picked_up_by_player(t,p) &&
                (bed || (slabs(&t->mappos,heart)>6 && shelter(p,heart))) &&
                create_task_move_creature_to_pos(comp,t,bed ? lair->mappos : *heart,
                    bed ? CrSt_CreatureGoingHomeToSleep : CrSt_CreatureDoingNothing)) return;
        }
    }
    if (rescue_fighter(b,comp,heart)) return;
    if (!retreat || b->mode == KaiA_Build || b->mode == KaiA_Defensive || b->a->committed) return;
    int guard = 0;
    for (ThingIndex i = b->d->creatr_list_start; i && guard++ < CREATURES_COUNT;)
    {
        struct Thing *t = thing_get(i);
        const struct CreatureControl *c = creature_control_get_from_thing(t);
        if (thing_is_invalid(t) || creature_control_invalid(c)) break;
        i = c->players_next_creature_idx;
        if (thing_is_creature_digger(t) || !available(t) || creature_is_called_to_arms(t) || c->combat_flags ||
            creature_is_sleeping(t) || c->paydays_owed || hunger_is_creature_hungry(t) ||
            (world_champion_is(t) && (b->disabled || policy(b->a,b->mode,Guard) != Auto)) ||
            !can_thing_be_picked_up_by_player(t,p)) continue;
        if (max(abs(t->mappos.x.stl.num-heart->x.stl.num),abs(t->mappos.y.stl.num-heart->y.stl.num)) > 60 &&
            get_creature_state_besides_interruptions(t) == CrSt_CreatureDoingNothing)
        {
            create_task_move_creature_to_pos(comp,t,*heart,CrSt_CreatureDoingNothing);
            return;
        }
    }
}

#include "world_assist_defence.inc"

/* Even a slow raid can keep the attack window open through several
 * paydays. A well staffed Keeper can reopen one existing Gem job on
 * the far side. No construction or new tunnel is authorised here.
 * Check every public approach and the actual road back to the Heart. */
static const struct Site *sheltered_mine(struct Situation *b,const struct Approach *front)
{
    const struct Site *best=NULL;
    int distance=81;
    for (int i=0;i<Sites;++i)
    {
        const struct Site *m=&b->a->site[i];
        if (m->kind!=Mine || range(b,m)>min(64,b->reach) || !safe_destination(b,m)) continue;
        const int dx=m->x-b->hx,dy=m->y-b->hy;
        TbBool exposed=false;
        for (int k=0;k<8;++k)
            if (front[k].size && dx*(front[k].x-b->hx)+dy*(front[k].y-b->hy)>0) exposed=true;
        MapSlabCoord gx,gy;
        if (exposed || !world_engine_slab(m->x,m->y,&gx,&gy) || !seen(b->p,gx,gy) ||
            get_slabmap_block(gx,gy)->kind!=SlbT_GEMS || !safe_mine(b,gx,gy)) continue;
        for (int k=0;k<4;++k)
        {
            int j=road_index(dx+mine_dx[k],dy+mine_dy[k]);
            if (j<0 || !mine_treasury(b->p,gx+mine_dx[k],gy+mine_dy[k])) continue;
            int walk=0;
            while (j && walk<distance)
            {
                MapSlabCoord x,y;
                const struct Site tile={.x=b->hx+roads.dx[j],.y=b->hy+roads.dy[j]};
                if (!world_engine_slab(tile.x,tile.y,&x,&y) || !safe_mine(b,x,y) || !safe_destination(b,&tile)) break;
                ++walk;
                j=roads.parent[j];
            }
            if (!j && walk<distance) { best=m; distance=walk; }
        }
    }
    return best;
}

struct AssistOrders world_assist_plan(PlayerNumber p, int mode, struct Computer2 *comp,
    const struct Coord3d *heart, const struct Coord3d *intruder)
{
    struct AssistOrders o = {0};
    /* mp: server */
    if (!world_endless_active() || netstate_is_client() || mode < 0 || mode >= KaiA_COUNT ||
        world_assist_mode(p) != mode || world_boss_player_away(p)) return o;
    const GameTurn now = game.play_gameturn;
    struct Plan *a = &plans[p];
    struct Status *s = &status[p];
    struct Dungeon *d = comp->dungeon;
    struct Situation b = {.p=p,.mode=mode,.d=d,.a=a,.s=s};
    world_slab_to_world(subtile_slab(heart->x.stl.num),subtile_slab(heart->y.stl.num),&b.hx,&b.hy);
    if (!a->build && policy(a,mode,Points) != Manual) a->build = mode+1;
    const TbBool breach=a->ready && a->breaches < d->times_broken_into;
    if (breach)
    {
        a->pressure = min(6,a->pressure+2);
        a->recover = now + Minute;
    }
    a->breaches = d->times_broken_into;
    a->ready = 1;
    const TbBool invasion=world_raid_on(p);
    const TbBool previously_scheduled=a->in_raid && !s->camp_march && !s->alarm_party;
    b.raid=invasion;
    s->bell_warning=mine_warning(p);
    struct Approach front[8]={0};
    s->raid_range=approaches(&b,front,intruder);
    b.inner=s->raid_range<=4 || (intruder && slabs(intruder,heart)<=4);
    const TbBool raid=b.raid;
    s->under_attack=raid;
    b.siege_warning=world_siege_dial(p)==1;
    if (invasion && !previously_scheduled) a->last_raid=now;
    s->camp_march=raid && !invasion && !s->alarm_party;
    if (a->in_raid && !raid)
    {
        if (a->pressure && now > a->recover) a->pressure--;
        a->recover=max(a->recover,now+Minute/2);
    }
    a->in_raid=raid;
    if (intruder) a->recover=max(a->recover,now+Minute/2);
    b.deadline = world_assist_deadline(p,a->last_raid,&b.danger);
    if (raid)
    {
        b.danger=world_siege_dial(p)==2 ? 3 : 2;
        b.deadline=0;
    }
    b.urgent = s->bell_warning || (b.danger && b.deadline <= (b.danger == 3 ? 4*Minute : Minute));
    o.urgent=b.urgent || raid || intruder;
    b.reserve=payroll(d,o.urgent,b.siege_warning,b.danger==3);
    b.disabled = world_champion_debuff(p);
    b.full = d->num_active_creatrs >= d->max_creatures_attracted;
    evaluate_army(&b);
    assess_reach(&b);
    survey(&b);
    if (mode!=KaiA_Move) survey_gems(&b);
    after_action(&b,front,breach);
    o.reach=b.reach;
    s->reserve = o.reserve = b.reserve;
    const TbBool crisis = b.disabled || (b.hurt >= 2 && b.hurt*2 >= b.healthy);
    /* A fighter alternating between resting and battle should not
     * restart and cancel a tunnel every planning turn. */
    if (crisis && !s->crisis) a->recover=max(a->recover,now+Minute/4);
    s->crisis=crisis;
    const TbBool siege = b.danger == 3;
    const TbBool opening = !d->num_active_creatrs && d->num_active_diggers &&
        !d->room_list_start[world_undead_player(p) ? RoK_GRAVEYARD : RoK_ENTRANCE];
    /* Keep the full reserve for spending and new deployments. A party
     * making progress can finish a fight through a small fluctuation
     * while the next payroll and a safety margin are covered. */
    const TbBool funded=mode==KaiA_Aggressive && a->committed>=3 && a->target && !a->withdrawing &&
        now<a->field.progress+Minute && !raid && !b.urgent &&
        d->total_money_owned>=max(1000L,(long)d->creatures_total_pay+500);
    /* A guaranteed day raid can arrive at any point in its interval.
     * Stop distant business but keep a local crew productive. A Siege
     * has a definite time and merits the full preparation period. */
    if (intruder || (raid && (siege || s->raid_range<=(s->phase==AsDefend ? 36 : 28))))
        o.phase = AsDefend;
    else if (opening && !siege && !raid && !b.disabled) o.phase = AsExpand;
    else if (b.urgent && b.danger>=2 && (siege ? b.deadline<=2*Minute :
        b.deadline>0 && b.deadline<=Minute/3)) o.phase = AsFortify;
    else if (crisis || a->recover > now) o.phase = AsRecover;
    else if (b.urgent) o.phase = AsPrepare;
    else if (d->num_active_diggers < 4 || (!funded && d->total_money_owned < b.reserve)) o.phase = AsEstablish;
    else o.phase = AsExpand;
    s->goal = Unknown;
    if (world_keeper_ai_trace() && now%1280==256)
    {
        int known=0;
        for (int j=0;j<Sites;++j)
        {
            struct Site *site=&a->site[j];
            if (site->kind) ++known;
            if (hostile_site(site->kind))
                SYNCLOG("Assist contact %d %s at (%ld,%ld) force %u, priority %u, age %lu",(int)p,goals[site->kind],
                    (long)site->x,(long)site->y,site->force,site->priority,(unsigned long)(now-site->seen));
        }
        SYNCLOG("Assist player %d knows %d sites",(int)p,known);
    }
    /* Wounds hold back the army, not the entire economy. Keep the
     * search local and never scout or launch a party while recovering. */
    b.recovering=o.phase==AsRecover;
    const TbBool local_window=!s->bell_warning && !siege && (b.danger==1 || !b.deadline);
    const TbBool safe_recovery=b.recovering && !raid && (!b.urgent || local_window) && !intruder &&
        !b.siege_warning && !a->committed && d->num_active_diggers;
    b.refuel=(o.phase==AsEstablish || safe_recovery) && d->total_money_owned<b.reserve && d->num_active_diggers;
    b.local_work = safe_recovery ||
        (o.phase==AsPrepare && local_window) ||
        b.refuel;
    const TbBool act=(o.phase==AsExpand || (b.local_work && !a->committed)) &&
        mode!=KaiA_Move && (!a->committed || (mode==KaiA_Aggressive && a->target));
    const TbBool keep_income=mode!=KaiA_Move && o.phase!=AsDefend && (!crisis || safe_recovery) && !s->bell_warning;
    const TbBool check_supply=mode!=KaiA_Move && !crisis && !intruder && !siege && !b.siege_warning &&
        !s->camp_march && !s->alarm_party && !s->bell_warning && !a->committed &&
        d->num_active_diggers>=7 && b.healthy>=4 &&
        (!raid || (b.enemy_fronts && s->raid_range>16)) && d->total_money_owned<b.reserve+12000 &&
        (o.phase==AsPrepare || o.phase==AsRecover || o.phase==AsDefend);
    const struct Site *shelter=NULL;
    if ((act && !a->committed) || (keep_income && a->marks) || check_supply)
    {
        map_roads(&b);
        world_assist_mark_space(p);
        if (check_supply) shelter=sheltered_mine(&b,front);
        check_faces(&b,!act,shelter);
        if (shelter && !b.gem_running && d->total_money_owned<b.reserve+6000)
            open_gem(&b,shelter);
    }
    if (act)
    {
        if (!a->committed) secure_gems(&b,comp);
        dispatch(&b,&o);
        if (o.phase==AsExpand && !a->committed && !o.party)
        {
            grow_mine_store(&b,comp);
            shorten_hauls(&b,comp);
            if (!b.bought) supply_point(&b,comp);
        }
    }
    else
    {
        a->last_progress = now;
        a->journey.blocked=0;
        clear_route(p,keep_income || shelter ? -2 : -1);
    }
    o.fortify = mode != KaiA_Move && d->total_money_owned > b.reserve &&
        (o.urgent || b.siege_warning || a->pressure || (mode == KaiA_Defensive && a->front));
    defence_line(&b,front,&o);
    s->held=max(0,b.healthy-a->committed);
    if (world_keeper_ai_trace() && (o.phase!=s->phase || !(now%640)))
        SYNCLOG("Assist economy p=%d hurt=%d healthy=%d disabled=%d crisis=%d recovery=%d local=%d raid=%d urgent=%d pool=%d gold=%ld reserve=%ld",
            (int)p,b.hurt,b.healthy,b.disabled,crisis,b.recovering,b.local_work,raid,o.urgent,
            get_room_slabs_count(p,RoK_BLOODY_POOL)>0,(long)d->total_money_owned,b.reserve);
    if (!s->valid || s->phase != o.phase || s->mode != mode || s->last_goal != s->goal)
        SYNCLOG("Assist player %d %s %s, healthy %d, risk %d, goal %s",(int)p,builds[mode],phases[o.phase],b.healthy,b.danger,goals[s->goal]);
    s->last_goal = s->goal;
    s->valid = true;
    s->mode = mode;
    if (o.phase!=AsDefend && s->phase==AsDefend) memset(s->relieved,0,sizeof(s->relieved));
    s->phase = o.phase;
    s->deadline = b.deadline;
    s->risk = b.danger;
    memset(s->tip,0,sizeof(s->tip));
    advance(&b);
    /* Delivery crews prefer the newest plan. Finish a pair before
     * issuing more in the same lane. A multi-front battle can justify
     * simultaneous orders if the Workshop has enough hands. */
    const int capacity=min(6,min(2+b.workers[1],max(2,b.enemy_fronts*2)));
    s->orders_left=b.pending && capacity==2 ? 0 : max(0,capacity-b.pending);
    const int alarm=get_id(trap_desc,"ALARM");
    s->alarms=alarm>0 && alarm<256 && b.equipment[0][alarm];
    inspect_vaults(&b);
    protect(&b,comp,heart);
    assist_campaign(&b,comp,heart,&o);
    send_guards(&b,comp,front,&o);
    champion_support(&b,comp,heart);
    suggest(&b);
    staff(&b,comp);
    return o;
}
