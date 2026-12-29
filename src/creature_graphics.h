/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file creature_graphics.h
 *     Header file for creature_graphics.c.
 * @par Purpose:
 *     Creature graphics support functions.
 * @par Comment:
 *     Just a header file - #defines, typedefs, function prototypes etc.
 * @author   Tomasz Lis
 * @date     11 Mar 2010 - 23 May 2010
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#ifndef DK_CRTRGRAPHICS_H
#define DK_CRTRGRAPHICS_H

#include "globals.h"
#include "bflib_basics.h"

#ifdef __cplusplus
extern "C" {
#endif

// note - this is temporary value; not correct
#define CREATURE_FRAMELIST_LENGTH    982
#define CREATURE_GRAPHICS_INSTANCES   35

enum CreatureGraphicsInstances {
    CGI_Stand        =  0,
    CGI_Ambulate     =  1,
    CGI_Drag         =  2,
    CGI_Attack       =  3,
    CGI_Dig          =  4,
    CGI_Smoke        =  5,
    CGI_Relax        =  6,
    CGI_PrettyDance  =  7,
    CGI_GotHit       =  8,
    CGI_PowerGrab    =  9,
    CGI_GotSlapped   = 10,
    CGI_Celebrate    = 11,
    CGI_Sleep        = 12,
    CGI_EatChicken   = 13,
    CGI_Torture      = 14,
    CGI_Scream       = 15,
    CGI_DropDead     = 16,
    CGI_DeadSplat    = 17,
    CGI_Roar         = 18, // Was previously GFX18.
    CGI_QuerySymbol  = 19, // Icon, not a sprite
    CGI_HandSymbol   = 20, // Icon, not a sprite
    CGI_Piss         = 21, // Was previously GFX21.
    CGI_CastSpell    = 22,
    CGI_RangedAttack = 23,
    CGI_Custom       = 24,
    /* Endless: the animations of its own creatures' abilities. Until 2026-12-16 each of these borrowed an entry
     * above; a creature file written then still works (creature_model_old_graphics in config_crtrmodel.c). */
    CGI_GoToSleep      = 25, // LAIR_ANIMATIONS: lying down in its lair
    CGI_WakeUp         = 26, // LAIR_ANIMATIONS: getting up from it
    CGI_StandArmed     = 27, // SUMMONED_WEAPON / BATTLE_STANCE: standing with the weapon
    CGI_AmbulateArmed  = 28, // ...walking with it
    CGI_DrawWeapon     = 29, // ...the weapon forming in the hand, standing
    CGI_WalkDrawWeapon = 30, // ...the same, walking
    CGI_CastArmed      = 31, // ...a spell cast with the weapon in the hand
    CGI_Jump           = 32, // SUBMERGE (the Sahuagin): its leap out of the water, arms spread
    CGI_Dive           = 33, // SUBMERGE: its dive into the water
    CGI_WaterDrag      = 34, // SUBMERGE: seizing prey and pulling it under
};
/* Summoned weapon (SUMMONED_WEAPON, the Vampire Lord's sword; BATTLE_STANCE, the Sahuagin's spear): the creature
 * carries its weapon only while it fights. Such a creature drags with its walk and relaxes where others piss.
 * DrawWeapon and WalkDrawWeapon each hold both ways: the forming steps, then the same steps backwards (the fading).
 * WalkDrawWeapon holds a whole walk cycle for every step, so the walk goes on unbroken while the weapon forms or
 * fades (frame = step x walk frames + walk frame). creature_weapon.c picks the frame; creature_submerge.c picks
 * the Dive's. */
/******************************************************************************/
#pragma pack(1)

struct Thing;
struct CreatureControl;

/**
 * Enhanced TbSprite structure, with additional fields for thing animation sprites.
 */
enum FrameFlags {
    FFL_NoShadows = 1,
};

struct KeeperSprite {
  uint32_t DataOffset;

  unsigned short SWidth;
  unsigned short SHeight;
  unsigned short FrameWidth;
  unsigned short FrameHeight;
  unsigned char Rotable;
  unsigned char FramesCount;
  short FrameOffsW;
  short FrameOffsH;

  short offset_x;
  short offset_y;

  short shadow_offset;
  short frame_flags;
};

struct KeeperSpriteDisk {
    uint32_t DataOffset;
    unsigned char SWidth;
    unsigned char SHeight;
    unsigned char FrameWidth;
    unsigned char FrameHeight;
    unsigned char Rotable;
    unsigned char FramesCount;
    unsigned char FrameOffsW;
    unsigned char FrameOffsH;
    short offset_x;
    short offset_y;
};

/******************************************************************************/
//extern unsigned short creature_graphics[][22];
extern struct KeeperSprite *creature_table;
extern struct KeeperSprite creature_table_add[];
extern size_t creature_table_length;
/******************************************************************************/

#pragma pack()
/******************************************************************************/
struct PickedUpOffset *get_creature_picked_up_offset(struct Thing *thing);

unsigned long keepersprite_index(unsigned short n);
struct KeeperSprite * keepersprite_array(unsigned short n);
unsigned char keepersprite_frames(unsigned short n); // This returns number of frames in animation
unsigned char keepersprite_rotable(unsigned short n);
void get_keepsprite_unscaled_dimensions(long kspr_anim, long angle, long frame, short *orig_w, short *orig_h, short *unsc_w, short *unsc_h);
long get_lifespan_of_animation(long ani, long speed);
int32_t get_creature_anim(struct Thing *thing, unsigned short frame);
TbBool update_creature_anim(struct Thing *thing, long speed, long seq_idx);
int32_t get_creature_model_graphics(long crmodel, unsigned short frame);
void set_creature_model_graphics(long crmodel, unsigned short frame, unsigned long val);
void set_creature_graphic(struct Thing *thing);
void update_creature_graphic_anim(struct Thing *thing, const struct CreatureControl *cctrl);
void update_creature_rendering_flags(struct Thing *thing);
unsigned char creature_display_tint(const struct Thing *thing);

size_t creature_table_load_get_size(size_t disk_size);
void creature_table_load_unpack(unsigned char *src, size_t disk_size);
/******************************************************************************/
#ifdef __cplusplus
}
#endif
#endif
