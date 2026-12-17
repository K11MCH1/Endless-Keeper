/* Classic frontend drawing shared by Options, Singleplayer, Game Rules and World List.
 * Implemented in world_game_menu.c. Coordinates are screen pixels, states are UmS_*. */
#ifndef FRONT_CLASSIC_H
#define FRONT_CLASSIC_H

#include "bflib_basics.h"
#include "ui_molten.h"

void cgf_text(int font, float x, float y, float w, float h, int align, float px, const char *text);
void cgf_well(float x0, float y0, float x1, float y1, TbBool lit, float unit);
void cgf_input(float x0, float y0, float x1, float y1, int state, const char *text, const char *hint, int caret);
void cgf_arrow(float x0, float y0, float x1, float y1, int dir, int state, float unit);
void cgf_button(float x0, float y0, float x1, float y1, int state, float px, const char *label);
void cgf_box(float x0, float y0, float x1, float y1, float unit);
void cgf_slider(float x0t, float x1t, float cy, float height, float frac, TbBool hot, float unit);

#endif
