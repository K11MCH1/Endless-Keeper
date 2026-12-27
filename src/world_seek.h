#ifndef DK_WORLD_SEEK_H
#define DK_WORLD_SEEK_H
#include "globals.h"
#include "bflib_basics.h"
#ifdef __cplusplus
extern "C" {
#endif
struct Thing;
struct Room;
TbBool world_seek_model(ThingModel model);
TbBool world_seek_worker(const struct Thing *t);
TbBool world_seek_available(const struct Room *r);
TbBool world_seek_work(struct Room *r, const struct Thing *t);
void world_seek_track(struct Room *r);
void world_seek_turn(void);
void world_seek_heart(const struct Thing *t);
uint8_t world_seek_keys(PlayerNumber p);
uint8_t world_seek_slots(void);
void world_seek_grant(PlayerNumber p, int circle);
void world_seek_release(PlayerNumber p);
const char *world_seek_hint(const struct Thing *t);
TbBool world_seek_item(const struct Thing *t);
TbBool world_seek_click(PlayerNumber p, struct Thing *t);
void world_seek_lecterns(int64_t x0, int64_t y0);
void world_seek_draw(int right, int centre_y, int size);
void world_seek_conquer(int circle);
TbBool world_seek_site(int circle, int64_t *x, int64_t *y);
size_t world_seek_size(void);
void world_seek_save(uint8_t *buf);
TbBool world_seek_load(const uint8_t *buf, size_t len);
void world_seek_reset(void);
#ifdef __cplusplus
}
#endif
#endif
