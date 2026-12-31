/** @file dm_report.h
 * Match history is owned by the simulation and travels on the lobby channel.
 * No pointers, translated strings or local clock values cross the wire.
 */
#ifndef DK_DM_REPORT_H
#define DK_DM_REPORT_H
#include "world_deathmatch.h"
#ifdef __cplusplus
extern "C" {
#endif

enum { DmSamples = 601, DmEvents = 256, DmFinishNotice = 0x444d454e };
enum DmMarkKind { DmDefeat, DmVictory, DmDisconnect };
struct DmMark {
    uint32_t turn;
    uint8_t seat, kind, team, reserved;
};
struct DmPoint {
    int32_t gold;
    uint16_t creatures, rooms;
};
struct DmSample {
    uint32_t turn;
    struct DmPoint point[DmMaxRealms];
};
struct DmTotals {
    uint32_t attracted, lost, killed, converted, temple, favorite;
    uint32_t placed, rooms_lost, destroyed, captured, gathered;
};
struct DmReport {
    uint32_t rate, interval, samples, events, eliminated, absent, finished;
    struct DmTotals totals[DmMaxRealms];
    struct DmMark mark[DmEvents];
    struct DmSample sample[DmSamples];
};
extern struct DmReport dm_report; /* live history, or standby checkpoint */
extern struct DmReport dm_summary; /* local, sealed when this seat stops playing */
void dm_publish_report(unsigned newly);
TbBool dm_finish_text(char *text, size_t size);
void dm_report_turn(void);
struct Thing;
void dm_creature_lost(const struct Thing *creature, int killer);
void dm_room_placed(int owner);
void dm_room_taken(int owner, int captor);
void dm_room_destroyed(int owner, int attacker);
#ifdef __cplusplus
}
#endif
#endif
