/** @file forest_elf_trap.h
 * Endless world: wild archer trigger and rendering.
 */
#pragma once
#include "globals.h"
struct Thing;
struct Coord3d;
TbBool forest_elf_wait(struct Thing *elf);
int forest_elf_shadow_strength(int x, int y);
void forest_elf_drop_pose(const struct Thing *t, struct Coord3d *pose);
