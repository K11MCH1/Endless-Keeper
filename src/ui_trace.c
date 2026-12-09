/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file ui_trace.c
 *     Test switch KFX_UI_TRACE=1: at the end of every turn single player plays, a log line with this machine's menus,
 *     panel, palette and event box ("UI trace: ..."), for comparing two builds turn by turn (the layer split's retest,
 *     2026-12-07: the menus and palette moved out of game logic in stage 4).
 */
/******************************************************************************/
#include "pre_inc.h"
#include "ui_trace.h"

#include <stdio.h>
#include <stdlib.h>
#include "bflib_basics.h"
#include "bflib_guibtns.h"
#include "bflib_video.h"
#include "frontmenu_ingame_evnt.h"
#include "game_legacy.h"
#include "gui_frontmenu.h"
#include "frontend.h"
#include "map_events.h"
#include "player_data.h"
#include "power_specials.h"
#include "post_inc.h"

extern unsigned long ui_trace_event_calls; /* (frontmenu_ingame_tabs.c) */

void ui_trace_turn(void)
{
    static int on = -1;
    if (on < 0)
        on = (getenv("KFX_UI_TRACE") != NULL) ? 1 : 0;
    if (on == 0)
        return;
    /* the menus shown, sorted by their id (the slots they sit in may differ) */
    int ids[ACTIVE_MENUS_COUNT];
    int n = 0;
    for (int i = 0; i < ACTIVE_MENUS_COUNT; i++)
        if (active_menus[i].visual_state != 0)
            ids[n++] = (int)active_menus[i].ident;
    for (int i = 1; i < n; i++)
        for (int j = i; (j > 0) && (ids[j - 1] > ids[j]); j--)
        {
            const int t = ids[j];
            ids[j] = ids[j - 1];
            ids[j - 1] = t;
        }
    char menus[ACTIVE_MENUS_COUNT * 5 + 1];
    int len = 0;
    menus[0] = 0;
    for (int i = 0; i < n; i++)
        len += snprintf(menus + len, sizeof(menus) - (size_t)len, "%d,", ids[i]);
    /* the palette as last set (FNV-1a) */
    uint32_t pal = 2166136261u;
    const unsigned char *p = LbPaletteGetReadonly();
    if (p != NULL)
        for (int i = 0; i < PALETTE_SIZE; i++)
            pal = (pal ^ p[i]) * 16777619u;
    /* the objective's event button, if one is shown */
    int objbtn = 0;
    for (unsigned int i = 0; i <= EVENT_BUTTONS_COUNT; i++)
    {
        const EventIndex k = get_my_event_button_index(i);
        if ((k != 0) && (game.event[k].kind == EvKind_Objective))
            objbtn = (int)k;
    }
    SYNCLOG("UI trace: turn %lu menus %s panel %d show %d/%d flags 0x%lx pal %08lx fade %d lightning %d freeze %d event %d special %d newobj %d evcalls %lu objbtn %d",
        (unsigned long)game.play_gameturn, (n > 0) ? menus : "-", (int)game.active_panel_mnu_idx, (int)local_state.show_panel,
        (int)local_state.show_gui, (unsigned long)game.view_mode_flags, (unsigned long)pal,
        (int)local_state.palette_fade_step_possession, (int)local_state.lightning_palette_active,
        (int)local_state.freeze_palette_active, (int)my_visible_event_idx, (int)dungeon_special_selected, (int)new_objective,
        ui_trace_event_calls, objbtn);
    ui_trace_event_calls = 0;
}
