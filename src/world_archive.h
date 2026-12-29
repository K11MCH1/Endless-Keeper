/** @file world_archive.h
 * Read-only file backing for groups of frozen chunks. The normal world
 * save still includes every byte and can be restored without these files. */
#ifndef EK_WORLD_ARCHIVE_H
#define EK_WORLD_ARCHIVE_H
#include <stdint.h>
struct WorldArchive;
struct WorldArchive *world_archive_create(const uint8_t *data, uint32_t size);
uint8_t *world_archive_retain(struct WorldArchive *archive, uint32_t offset);
void world_archive_release(struct WorldArchive *archive);
#endif
