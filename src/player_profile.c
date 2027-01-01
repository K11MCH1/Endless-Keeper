/** @file player_profile.c
 * Local player history. Sample the local keeper after applying game state.
 * In particular, built-in servers and spectators never write the player's file.
 */
#include "pre_inc.h"
#include "player_profile.h"
#include "player_card.h"
#include "config.h"
#include "dm_lobby.h"
#include "dm_report.h"
#include "dungeon_data.h"
#include "game_legacy.h"
#include "net_secure.h"
#include "net_state.h"
#include "player_data.h"
#include "player_utils.h"
#include "replay.h"
#include "world_attract.h"
#include "world_daynight.h"
#include "world_menu.h"
#include "world_progress.h"
#include "world_stream.h"
#include <SDL3/SDL.h>
#include <errno.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "post_inc.h"

#define PROFILE_MAGIC 0x31435045u /* EPC1 */
#define PROFILE_FILE "player-profile.dat"
#define PROFILE_LIMIT (64u*1024u*1024u)
_Static_assert((int)DmMaxRealms == (int)ProfileSeats,"Update the profile format for a larger match");
_Static_assert(sizeof(struct CareerEntry) == 672,"Keep the version 1 record layout");
static struct Career *career;
static TbBool blocked, dirty, failed;

static uint32_t checksum(const struct Career *db)
{
    uint32_t crc = SDL_crc32(0,db,offsetof(struct Career,checksum));
    return SDL_crc32(crc,db->rows,db->count*sizeof(*db->rows));
}

static TbBool valid(const struct Career *db, size_t size)
{
    if (size < sizeof(*db) || db->magic != PROFILE_MAGIC || db->version != 1 ||
        db->size != size || !db->id || db->count != (size-sizeof(*db))/sizeof(*db->rows) ||
        sizeof(*db)+db->count*sizeof(*db->rows) != size || db->checksum != checksum(db)) return false;
    for (uint32_t i = 0; i < db->count; ++i) {
        const struct CareerEntry *e = &db->rows[i];
        if (!e->id || e->result > CareerDraw || e->title[sizeof(e->title)-1]) return false;
        if (e->result == CareerWorld) {
            if (e->count) return false;
            continue;
        }
        if (e->count < 2 || e->count > ProfileSeats || e->self >= e->count) return false;
        for (int j = 0; j < e->count; ++j)
            if (e->seats[j].name[sizeof(e->seats[j].name)-1]) return false;
    }
    return true;
}

static void flush(void)
{
    if (!dirty || !career || blocked) return;
    char path[DISKPATH_SIZE], temp[DISKPATH_SIZE];
    save_folder_file(PROFILE_FILE,path,sizeof(path));
    save_folder_file(PROFILE_FILE ".tmp",temp,sizeof(temp));
    career->checksum = checksum(career);
    if (SDL_SaveFile(temp,career,career->size) && SDL_RenamePath(temp,path)) {
        failed = dirty = false;
    } else {
        if (!failed) WARNLOG("Could not save player profile: %s",SDL_GetError());
        failed = true;
    }
}

TbBool profile_save_failed(void)
{
    return blocked || failed;
}

static TbBool first_visit;
TbBool profile_first_visit(void) { return first_visit; }

const struct Career *profile_read(void)
{
    if (career || blocked) return career;
    char path[DISKPATH_SIZE];
    FILE *f = fopen(save_folder_file(PROFILE_FILE,path,sizeof(path)),"rb");
    if (f) {
        long len = fseek(f,0,SEEK_END) ? -1 : ftell(f);
        if (len >= (long)sizeof(*career) && len <= (long)PROFILE_LIMIT && !fseek(f,0,SEEK_SET)) {
            struct Career *data = malloc(len);
            if (data && fread(data,1,len,f) == (size_t)len && valid(data,len)) career = data;
            else free(data);
        }
        fclose(f);
    } else if (errno == ENOENT) {
        career = calloc(1,sizeof(*career));
        if (career) {
            first_visit = true;
            career->magic = PROFILE_MAGIC;
            career->version = 1;
            career->size = sizeof(*career);
            career->created = time(NULL);
            netsec_random(&career->id,sizeof(career->id));
            if (!career->id) career->id = 1;
            dirty = true;
            flush();
        }
    }
    if (!career) {
        blocked = true;
        WARNLOG("Player profile unreadable or unsupported. Preserving original file.");
    }
    return career;
}

/* Move a resumed world or round to the front only once, on entering it.
 * Always look it up by identity, never by name, time or map. */
static struct CareerEntry *entry(uint64_t id, TbBool world, int self)
{
    if (!profile_read()) return NULL;
    uint32_t i = 0;
    while (i < career->count) {
        const struct CareerEntry *e = &career->rows[i];
        if (e->id == id && e->self == self && (e->result == CareerWorld) == world) break;
        ++i;
    }
    if (i == career->count) {
        size_t n = career->size + sizeof(struct CareerEntry);
        struct Career *data = n <= PROFILE_LIMIT ? realloc(career,n) : NULL;
        if (!data) {
            if (!failed) WARNLOG("No space for a player profile entry");
            failed = true;
            return NULL;
        }
        career = data;
        career->size = n;
        ++career->count;
        struct CareerEntry *e = &career->rows[i];
        memset(e,0,sizeof(*e));
        e->id = id;
        e->result = world ? CareerWorld : CareerPending;
        if (world) player_card_changed();
        e->self = self;
        dirty = true;
    }
    if (i) {
        struct CareerEntry current = career->rows[i];
        memmove(career->rows+1,career->rows,i*sizeof(current));
        career->rows[0] = current;
        dirty = true;
    }
    return &career->rows[0];
}

static TbBool observe_world(void)
{
    const PlayerNumber p = my_player_number;
    if (!world_career_id() || p < 0 || p >= PLAYERS_MAX || !player_exists(get_player(p)) ||
        player_is_placeholder(get_player(p)) || !world_player_is_human(p)) return false;
    const struct WorldPlayerStats *s = world_player_stats(p);
    if (!s->play_turns) return false;
    struct CareerEntry *e = entry(world_career_id(),true,p);
    if (!e) return true;
    const char *title = world_menu_playing_name();
    if (title && *title) SDL_strlcpy(e->title,title,sizeof(e->title));
    /* A restored save may have older counters. Only increase a personal best,
     * never add the full snapshot to a total on each load. */
    e->seconds = max(e->seconds,s->play_turns/(uint32_t)max(1,turns_per_second));
    e->world.hearts = max(e->world.hearts,s->hearts);
    e->world.losses = max(e->world.losses,s->hearts_lost);
    e->world.heroes = max(e->world.heroes,s->heroes_killed);
    e->world.creatures = max(e->world.creatures,s->creatures_killed);
    e->world.distance = max(e->world.distance,s->dug_farthest);
    e->world.portals = max(e->world.portals,s->portals);
    e->world.outposts = max(e->world.outposts,s->outposts);
    e->world.level = max(e->world.level,(uint32_t)world_player_level(p));
    e->world.day = max(e->world.day,(uint32_t)max(0L,world_seat_day(p)));
    e->world.faction = world_undead_player(p);
    const struct Dungeon *d = get_dungeon(p);
    if (!dungeon_invalid(d)) e->world.gold = max(e->world.gold,(uint32_t)d->lvstats.gold_mined);
    e->updated = time(NULL);
    dirty = true;
    return true;
}

static void observe_round(void)
{
    const struct DmRoster *r = &dm_room.roster;
    int self = dm_room.self;
    if (dm_room.loading || self < 0 || self >= r->count || r->count < 2 ||
        r->count > ProfileSeats || r->member[self].bot) return;
    /* The session survives host migration. Revision freezes for this round,
     * then advances on the lobby reset, even on an identical rematch. */
    uint64_t id = ((uint64_t)r->session << 32) | r->revision;
    struct CareerEntry *e = entry(id ? id : 1,false,self);
    if (!e || e->result != CareerPending) return;
    e->count = r->count;
    e->seed = r->seed;
    SDL_strlcpy(e->title,r->map,sizeof(e->title));
    if (dm_rules_classic(&dm_room.rules)) e->flags |= CareerClassic;
    if (dm_room.leaving) e->flags |= CareerForfeit;
    struct DmSetup setup = {.opponents = r->count-1};
    const struct DmReport *report = &dm_report;
    /* The early report is a frozen personal view. Only a final host report
     * settles a team win, including for a player eliminated earlier. */
    if (!report->finished && dm_summary.samples) report = &dm_summary;
    for (int i = 0; i < r->count; ++i) {
        const struct DmMember *m = &r->member[i];
        struct CareerSeat *s = &e->seats[i];
        if (!m->bot) SDL_strlcpy(s->name,m->name,sizeof(s->name));
        s->bot = m->bot ? m->slot : 0; /* Lobby AI numbers follow slots, not roster order. */
        s->faction = m->faction;
        s->team = setup.teams[i] = m->team;
        if (i != self && !m->bot && m->team != r->member[self].team) e->flags |= CareerPvp;
        for (int j = 0; j < i; ++j)
            if (setup.teams[j] == m->team) e->flags |= CareerTeams;
        if (!report->samples) continue;
        s->eliminated = (report->eliminated >> i) & 1;
        s->killed = report->totals[i].killed;
        s->lost = report->totals[i].lost;
        s->gold = report->totals[i].gathered;
    }
    if (report->samples && report->rate) {
        e->seconds = report->sample[report->samples-1].turn/report->rate;
        e->disconnects = 0;
        for (unsigned k = 0; k < report->events; ++k)
            if (report->mark[k].kind == DmDisconnect && report->mark[k].seat == self) ++e->disconnects;
        if (report->finished) {
            enum DmOutcome result = dm_outcome(&setup,self,report->eliminated);
            /* With multiple teams surviving, only a final report can tell
             * us the last human is out. Their surviving teams draw. Teams
             * already eliminated keep their losses. */
            if (result == DmO_Playing) result = DmO_Draw;
            if (result == DmO_Won) e->result = CareerWin;
            if (result == DmO_Lost) e->result = CareerLoss;
            if (result == DmO_Draw) e->result = CareerDraw;
            player_card_changed();
            SYNCLOG("Profile: final Deathmatch result %d, %u rounds and worlds",e->result,career->count);
        }
    }
    e->updated = time(NULL);
    dirty = true;
}

void profile_add_totals(struct ProfileTotals *t, const struct CareerEntry *e)
{
    t->count++;
    if (e->result == CareerWorld) {
        t->seconds += e->seconds;
        t->kills += e->world.creatures;
        t->gold += e->world.gold;
        t->hearts += e->world.hearts;
        t->lost += e->world.losses;
        t->heroes += e->world.heroes;
        t->outposts += e->world.outposts;
        t->portals += e->world.portals;
        t->distance = max(t->distance,e->world.distance);
        t->day = max(t->day,e->world.day);
        t->level = max(t->level,e->world.level);
        t->undead += !!e->world.faction;
        return;
    }
    t->drops += e->disconnects;
    t->departures += !!(e->flags & CareerForfeit);
    if (e->result == CareerPending) { ++t->pending; return; }
    const struct CareerSeat *me = &e->seats[e->self];
    t->seconds += e->seconds;
    t->kills += me->killed;
    t->lost += me->lost;
    t->gold += me->gold;
    t->undead += !!me->faction;
    t->wins += e->result == CareerWin;
    t->losses += e->result == CareerLoss;
    t->draws += e->result == CareerDraw;
    t->streak = e->result == CareerWin ? t->streak+1 : 0;
    t->best = max(t->best,t->streak);
}

void profile_observe(TbBool ending)
{
    static uint64_t next;
    static TbBool finished;
    if (ending) next = finished = 0;
    if (netstate_dedicated() || world_attract_active() || replay.load_enable ||
        game.lion_scene || !world_mode_active() || game.play_gameturn < 3) return;
    const TbBool final = dm_room.active && dm_report.finished;
    uint64_t now = SDL_GetTicks();
    if (!ending && now < next && (!final || finished)) return;
    next = ending ? 0 : now+15000;
    finished = !ending && final;
    if (dm_room.active) observe_round();
    else if (world_endless_active() && !observe_world() && !ending)
        next = now+1000; /* The first snapshot can arrive before this client has a keeper. */
    flush();
}
