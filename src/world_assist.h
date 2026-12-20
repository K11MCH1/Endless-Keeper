#ifndef DK_WORLD_ASSIST_H
#define DK_WORLD_ASSIST_H
#include "bflib_basics.h"
#include "globals.h"
#ifdef __cplusplus
extern "C" {
#endif
struct Thing;
struct Computer2;
struct Coord3d;
struct AssistBook {
    struct Thing *thing;
    const char *label;
    TbBool equipment;
    TbBool upgrade;
};
int world_assist_offers(PlayerNumber p, struct AssistBook *books);
TbBool world_assist_research_book(PlayerNumber p, const struct Thing *t);
enum AssistMode { KaiA_Aggressive, KaiA_Defensive, KaiA_Build, KaiA_Move, KaiA_COUNT };
enum AssistPhase { AsEstablish, AsExpand, AsCampaign, AsPrepare, AsFortify, AsDefend, AsRecover };
struct AssistBranch {
    int64_t x, y, edge_x, edge_y;
    int site;
};
struct AssistOrders {
    enum AssistPhase phase;
    long reserve;
    int party, reach;
    int step_x,step_y;
    int branches;
    struct AssistBranch extra[2];
    TbBool dig, fortify, first, local_work, passage, mine, prospect, split, urgent, exit_wall;
    int64_t x, y, edge_x, edge_y, front_x, front_y;
};
struct AssistOrders world_assist_plan(PlayerNumber p, int mode, struct Computer2 *comp,
    const struct Coord3d *heart, const struct Coord3d *intruder);
void world_assist_route(struct Computer2 *comp, PlayerNumber p, const struct AssistOrders *o);
void world_assist_route_blocked(PlayerNumber p,TbBool blocked,TbBool idle);
void world_assist_watch(PlayerNumber p);
void world_assist_stand_down(PlayerNumber p);
void world_assist_clean(PlayerNumber p,TbBool stop);
void world_assist_release_mark(PlayerNumber p, int64_t wx, int64_t wy);
void world_assist_pin(PlayerNumber p, int where, int entry, int level);
/* Eight policies and the preferred Pentagram path. The menu edits a
 * draft until Apply, then receives the validated snapshot privately. */
#define ASSIST_PANEL_MARK "\x01WA"
#define ASSIST_PANEL_FIELDS 9
TbBool world_assist_panel(PlayerNumber p, const char *edit, char *out, size_t size);
int world_assist_default(int mode, int area);
void world_assist_command(int user, PlayerNumber p, const char *args);
void world_assist_command_to(int user, PlayerNumber p, const char *args, void (*reply)(int,const char *));
int world_assist_mark_space(PlayerNumber p);
void world_assist_mark(PlayerNumber p, MapSlabCoord x, MapSlabCoord y, int branch);
TbBool world_assist_safe_route(PlayerNumber p, MapSlabCoord x, MapSlabCoord y, int64_t tx, int64_t ty);
TbBool world_assist_work_face(PlayerNumber p, MapSlabCoord x, MapSlabCoord y);
TbBool world_assist_gem_side(PlayerNumber p,MapSlabCoord gx,MapSlabCoord gy,MapSlabCoord x,MapSlabCoord y);
void world_assist_unmark(PlayerNumber p, MapSlabCoord x, MapSlabCoord y);
void world_assist_forget(PlayerNumber p);
void world_assist_reset(void);
size_t world_assist_size(void);
void world_assist_save(uint8_t *buf);
TbBool world_assist_load(const uint8_t *buf, size_t len);
TbBool world_assist_locked(const struct Thing *t);
TbBool world_assist_on_duty(const struct Thing *t);
TbBool world_assist_can_carry_to_lair(const struct Thing *t,const struct Thing *bed);
TbBool world_assist_holds_reserve(PlayerNumber p, const struct Coord3d *target);
void world_assist_lost_worker(const struct Thing *worker);
TbBool world_assist_worker_at_risk(const struct Thing *worker);
void world_assist_delay_job(const struct Thing *worker);
TbBool world_assist_unsafe_claim(PlayerNumber p,MapSlabCoord x,MapSlabCoord y);
TbBool world_assist_can_place(PlayerNumber p,ThingClass cls,ThingModel model);
void world_assist_order_placed(PlayerNumber p);
ThingModel world_assist_pick_trap(PlayerNumber p);
long world_assist_reserve(PlayerNumber p,RoomKind kind);
TbBool world_assist_can_train(const struct Thing *t);
long world_assist_study_reserve(PlayerNumber p,int where);
int world_assist_mode(PlayerNumber p);
#ifdef __cplusplus
}
#endif
#endif
