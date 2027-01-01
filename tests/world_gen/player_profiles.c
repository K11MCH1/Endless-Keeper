/* Standalone profile regression test. Use the real report outcome rules and
 * file handling, with a disposable save folder and no network or game loop. */
#include "../../src/player_profile.c"
#include <assert.h>
#include <unistd.h>

struct DmRoom dm_room;
struct DmReport dm_report, dm_summary;
void player_card_changed(void) {}
static char folder[] = "/tmp/player-profiles-XXXXXX";
const char *save_folder_file(const char *name, char *buf, size_t size)
{
    snprintf(buf,size,"%s/%s",folder,name);
    return buf;
}
void netsec_random(void *buf,size_t size) { memset(buf,42,size); }
GameTurn get_gameturn(void) { return 0; }
int LbWarnLog(const char *format,...) { return 0; }
int LbSyncLog(const char *format,...) { return 0; }

static void restart(void)
{
    flush();
    assert(!profile_save_failed() && !dirty);
    free(career);
    career = NULL;
}

int main(void)
{
    assert(mkdtemp(folder));
    const struct Career *db = profile_read();
    assert(db && !db->count && db->id);
    const uint64_t owner = db->id;
    struct DmRoster *r = &dm_room.roster;
    r->session = 71;
    r->revision = 42;
    r->count = 3;
    r->member[0].team = r->member[1].team = 1;
    r->member[1].slot = 7;
    r->member[1].bot = 1;
    r->member[2].team = 2;
    strcpy(r->member[0].name,"Original");
    dm_set_classic(&dm_room.rules,true);

    /* A frozen elimination screen is not the final result for a team. */
    dm_summary.samples = 1;
    dm_summary.sample[0].turn = 80;
    dm_summary.rate = 20;
    dm_summary.eliminated = 1;
    observe_round();
    assert(career->count == 1 && career->rows[0].result == CareerPending);
    assert(career->rows[0].seconds == 4);
    restart();
    ++r->epoch;
    dm_report = dm_summary;
    dm_report.sample[0].turn = 600;
    dm_report.eliminated = 5; /* Our teammate remains. */
    dm_report.finished = 1;
    dm_report.totals[0].killed = 17;
    dm_report.events = 2;
    dm_report.mark[0] = (struct DmMark){.kind=DmDisconnect,.seat=0};
    dm_report.mark[1] = (struct DmMark){.kind=DmDisconnect,.seat=2};
    observe_round();
    observe_round();
    const struct CareerEntry *e = &career->rows[0];
    assert(career->count == 1 && e->result == CareerWin && e->seconds == 30);
    assert(e->seats[0].killed == 17 && e->seats[1].bot == 7 && e->disconnects == 1);
    assert(e->flags == (CareerClassic | CareerTeams | CareerPvp));
    restart();

    /* Same map, new revision. A renamed keeper keeps the original history. */
    ++r->revision;
    strcpy(r->member[0].name,"Renamed");
    dm_room.leaving = true;
    dm_report.eliminated = 3;
    observe_round();
    assert(career->rows[0].result == CareerLoss && (career->rows[0].flags & CareerForfeit));
    ++r->revision;
    dm_room.leaving = false;
    dm_report.eliminated = 7;
    observe_round();
    assert(career->count == 3 && career->rows[0].result == CareerDraw);
    assert(!strcmp(career->rows[2].seats[0].name,"Original"));
    assert(!strcmp(career->rows[0].seats[0].name,"Renamed"));
    uint64_t same_id = career->rows[0].id;
    entry(same_id,true,0)->world.hearts = 4;
    restart();
    assert(profile_read()->id == owner && career->count == 4);
    assert(entry(same_id,true,0)->world.hearts == 4 && career->count == 4);
    restart();

    /* Last human out, two bot teams remain. A final report settles a draw
     * for the ally's team, even after a frozen early elimination report. */
    ++r->revision;
    dm_room.humans = 1;
    r->member[2].bot = 1;
    r->member[2].slot = 8;
    dm_report.eliminated = 1;
    dm_report.finished = 0;
    observe_round();
    assert(career->rows[0].result == CareerPending);
    dm_report.finished = 1;
    observe_round();
    assert(career->rows[0].result == CareerDraw);
    restart();
    assert(profile_read()->rows[0].result == CareerDraw);
    ++r->revision;
    r->member[1].team = 3; /* Both remaining teams are opponents. */
    observe_round();
    assert(career->rows[0].result == CareerLoss);
    restart();

    /* Reject truncated or damaged records without replacing the player's file. */
    char path[DISKPATH_SIZE];
    size_t size;
    struct Career *file = SDL_LoadFile(save_folder_file(PROFILE_FILE,path,sizeof(path)),&size);
    assert(file && valid(file,size) && !valid(file,size-1));
    file->rows[0].world.hearts++;
    assert(!valid(file,size) && SDL_SaveFile(path,file,size));
    assert(!profile_read() && profile_save_failed());
    observe_round();
    flush();
    size_t saved;
    void *copy = SDL_LoadFile(path,&saved);
    assert(copy && saved == size && !memcmp(copy,file,size));
    SDL_free(copy);
    SDL_free(file);
    assert(!unlink(path) && !rmdir(folder));
    puts("Player profiles passed");
    return 0;
}
