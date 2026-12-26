/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file local_ui.c
 *     This machine's menus, panels, palette and mouse for what game logic did.
 * @par Purpose:
 *     The layer split's stage 4 (2026-12-07). Game logic changes state only; where a user's screen should do something
 *     it leaves a cue in the user's state (UserState ui_cues, ui_pain, ui_rumbles; Game ui_tab_changes). This file
 *     looks at the state of the user shown on this machine and reacts: a change of view, an instance's start, steps and
 *     end, the cues, the event box, the lightning and flash palettes. Single player and a joined client run it from
 *     game_update.cpp, so a joined client gets what single player gets; until stage 4 this code sat inside game logic
 *     (player_instances.c, player_data.c, thing_creature.c and others), which a joined client never runs.
 * @par Comment:
 *     What it does is what game logic did, in the same order: single player looks once a turn, inside the turn where
 *     the player instances and the game's own palette work had it (before PaletteFadePlayer); a joined client looks
 *     once for the server's turns it played.
 * @date     07 Dec 2026
 * @par  Copying and copyrights:
 *     This program is free software; you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation; either version 2 of the License, or
 *     (at your option) any later version.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "local_ui.h"
#include "world_stream.h"
#include "world_social.h"

#include <string.h>
#include "globals.h"
#include "bflib_basics.h"
#include "bflib_video.h"
#include "bflib_inputctrl.h"
#include "bflib_joyst.h"
#include "bflib_planar.h"
#include "config_effects.h"
#include "config_magic.h"
#include "config_settings.h"
#include "engine_redraw.h"
#include "frontend.h"
#include "frontmenu_ingame_evnt.h"
#include "frontmenu_ingame_tabs.h"
#include "front_simple.h"
#include "game_legacy.h"
#include "game_merge.h"
#include "gui_frontmenu.h"
#include "local_camera.h"
#include "map_events.h"
#include "net_state.h"
#include "player_data.h"
#include "player_instances.h"
#include "player_utils.h"
#include "power_specials.h"
#include "thing_creature.h"
#include "thing_data.h"
#include "thing_effects.h"
#include "thing_list.h"
#include "thing_shots.h"
#include "vidfade.h"
#include "world_creature_window.h"
#include "keeperfx.hpp"
#include "kfx/renderer/RendererManager.h"
#include "world_game_rules.h"
#include "post_inc.h"

#ifdef __cplusplus
extern "C" {
#endif
/******************************************************************************/
/* the user shown on this machine (its own, or the one an observer follows) and what was seen of it last */
static NetUserId shown_watch = -1;
static unsigned short shown_view_last = PVT_None; /* PVT_None: the view as it is is taken, with nothing done */
static unsigned char shown_inst_last = PI_Unset;
static uint32_t shown_remain_last = 0; /* the turns its instance had left */
/* the cue rings taken: this machine's user (menus, panels) and the user shown (palettes); the same user unless an
   observer follows another. `user` -1: the next look takes the ring as it is */
struct UiRingWatch {
    NetUserId user;
    uint16_t last;    /* the cues taken so far (UserState ui_cue_count) */
    uint16_t pain;    /* the pain taken so far (UserState ui_pain) */
    uint16_t rumbles; /* the pad's rumbles taken so far (UserState ui_rumbles) */
};
static struct UiRingWatch ring_mine = {-1, 0, 0, 0};
static struct UiRingWatch ring_shown = {-1, 0, 0, 0};
/* the panel's tabs rebuilt so far (Game ui_tab_changes: rooms, traps and doors, powers); not taken yet: false */
static uint8_t tabs_seen[3];
static TbBool tabs_watch = false;
/* a joined game's keyframes seen (netstate_keyframes): a keyframe's state is taken as it is */
static uint32_t keyframes_seen = 0;
/* a keyframe was taken: the next look resumes what its view and instance keep up on this screen (ui_resume) */
static TbBool resume_pending = false;
/* the panel's tab when this look began: a creature turning between controlled and passenger puts it back
   (set_thing_spell_flags_f, clear_thing_spell_flags_f took it before the change) */
static MenuID panel_menu_before = 0;
/* a flash effect (effect generation type 4) had the palette last turn */
static TbBool flash_palette_active = false;
/* the time of the next panel button flash (UiC_FlashTurns, then UiC_FlashButton; D72) */
static unsigned short flash_turns_cued = 0;
/******************************************************************************/

void init_local_player_ui(void)
{
    init_local_player_state();
    setup_engine_window(0, 0, MyScreenWidth, MyScreenHeight);
    local_state.main_palette = engine_palette;
    if (default_tag_mode != 3)
    {
        settings.highlight_mode = default_tag_mode - 1;
    }
    local_state.show_panel = true;
    set_gui_visible(true);
    init_gui();
    turn_on_menu(GMnu_MAIN);
    turn_on_menu(GMnu_ROOM);
}

void local_ui_adopt(void)
{
    shown_watch = -1;
    ring_mine.user = -1;
    ring_shown.user = -1;
    tabs_watch = false;
    flash_palette_active = false;
}

/* a ring taken as it is */
static void ring_adopt(struct UiRingWatch *watch, NetUserId user)
{
    const struct UserState *ustate = get_user_state(user);
    if (user_state_invalid(ustate))
    {
        watch->user = -1;
        return;
    }
    watch->user = user;
    watch->last = ustate->ui_cue_count;
    watch->pain = ustate->ui_pain;
    watch->rumbles = ustate->ui_rumbles;
}

void local_ui_level_start(void)
{
    world_friend_hearts_reset();
    /* The first live buttons are copied before the first turn. */
    update_room_tab_to_config();
    /* init_player did this for this machine's keeper, in the middle of the keeper's start; nothing between there and
       here reads it */
    if (player_exists(get_my_player()))
        init_local_player_ui();
    local_ui_adopt();
    resume_pending = false;
    /* the heart zoom fades to white (its start fills it again; a joined screen may never see that start: the audit,
       2026-12-07, finding 1) */
    LbPaletteDataFillWhite(zoom_to_heart_palette);
    /* the state taken now, not at the first look: what the game gives before the first turn (the heart zoom, set by
       the game loop) is then seen beginning, as its start callback had it (its white fade, the panel put away) */
    const NetUserId mine = get_my_user();
    const NetUserId shown = get_displayed_user();
    const struct UserState *ustate = get_user_state(shown);
    if (!user_state_invalid(ustate))
    {
        shown_watch = shown;
        shown_view_last = ustate->view_type;
        shown_inst_last = ustate->instance_num;
        shown_remain_last = ustate->instance_remain_turns;
    }
    ring_adopt(&ring_mine, mine);
    if (shown != mine)
        ring_adopt(&ring_shown, shown);
    memcpy(tabs_seen, game.ui_tab_changes, sizeof(tabs_seen));
    tabs_watch = !world_mode_active(); /* rebind the live room buttons on first world snapshot */
}

/* the creature query panel for a creature asked about (query_creature): its page as it was, or the first */
static void local_query_creature_menu(TbBool reset)
{
    MenuID menu = GMnu_CREATURE_QUERY1;
    if (!reset)
    {
        if (menu_is_active(GMnu_CREATURE_QUERY1))
            menu = GMnu_CREATURE_QUERY1;
        else if (menu_is_active(GMnu_CREATURE_QUERY2))
            menu = GMnu_CREATURE_QUERY2;
        else if (menu_is_active(GMnu_CREATURE_QUERY3))
            menu = GMnu_CREATURE_QUERY3;
        else if (menu_is_active(GMnu_CREATURE_QUERY4))
            menu = GMnu_CREATURE_QUERY4;
        else if (menu_is_active(GMnu_CREATURE_QUERY5))
            menu = GMnu_CREATURE_QUERY5;
    }
    menu = world_creature_window_panel_menu(menu); /* endless: the creature window has what the pages had */
    turn_off_all_panel_menus();
    initialise_tab_tags_and_menu(menu);
    turn_on_menu(menu);
}

/* a change of this machine's own view (set_user_view_type's part for the local user; and control_creature_as_*'s,
   taking a creature over) */
static void ui_view_changed(unsigned short nview)
{
    if (local_state.view_type == nview)
        local_state.view_type = PVT_None;
    /* GameUI::IsActiveForCurrentView() decides fresh each frame whether to submit sidebar content based on view_type,
       but a transition that also kicks off a palette fade (e.g. entering/leaving the parchment map) can have its
       now-correct submission get stuck behind a fade-preserve window that keeps replaying the last frame. Force one
       real flip so the change actually lands on the read-side buffer before any such window starts. */
    RendererForceUIFlipNextFrame();
    game.view_mode_flags &= ~GNFldD_CreaturePasngr;
    game.view_mode_flags |= GNFldD_CreatureViewMode;
    stop_all_things_playing_samples();
    switch (nview)
    {
    case PVT_DungeonTop:
        if (local_state.view_type == PVT_None)
            toggle_status_menu(local_state.show_panel);
        setup_engine_window(0, 0, MyScreenWidth, MyScreenHeight);
        break;
    case PVT_CreatureContrl:
    case PVT_CreaturePasngr:
        toggle_status_menu(0);
        turn_off_roaming_menus();
        game.view_mode_flags &= ~GNFldD_CreatureViewMode;
        setup_engine_window(0, 0, MyScreenWidth, MyScreenHeight);
        break;
    case PVT_MapScreen:
        if (local_state.view_type == PVT_None)
            toggle_status_menu(0);
        break;
    default:
        break;
    }
}

/* an instance's first turn seen here (its start callback's part for the screen); `mine`: the user shown is this
   machine's own (menus, mouse), else only the palette is the screen's */
static void ui_instance_started(NetUserId user, const struct UserState *ustate, unsigned char inum, TbBool mine)
{
    switch (inum)
    {
    case PI_DirctCtrl:
    case PI_PsngrCtrl:
        local_state.palette_fade_step_possession = 1;
        if (mine)
        {
            turn_off_all_window_menus();
            turn_off_menu(GMnu_CREATURE_QUERY1);
            turn_off_menu(GMnu_CREATURE_QUERY2);
            if ((inum == PI_DirctCtrl) && thing_can_be_controlled_as_controller(thing_get(ustate->influenced_thing_idx)))
                LbGrabMouseCheck(MG_OnPossessionEnter);
        }
        break;
    case PI_DirctCtLeave:
    case PI_PsngrCtLeave:
        PaletteSetUserPalette(user, engine_palette);
        local_state.palette_fade_step_possession = 11;
        if (mine)
        {
            const TbBool was_hidden = !local_state.show_gui;
            /* TAB in possession only hides the possession HUD: reset show_gui on exit so the dungeon panel
               is visible and the HUD is back the next time the player enters possession. */
            local_state.show_gui = true;
            turn_off_all_window_menus();
            turn_off_query_menus();
            if (inum == PI_PsngrCtLeave)
                turn_off_all_panel_menus();
            turn_on_main_panel_menu();
            local_state.show_panel = local_state.show_gui;
            if (was_hidden)
                set_gui_visible(true);
            if (inum == PI_DirctCtLeave)
                LbGrabMouseCheck(MG_OnPossessionLeave);
        }
        break;
    case PI_HeartZoom:
        LbPaletteDataFillWhite(zoom_to_heart_palette);
        /* (the heart's spectator creature: its view is no possession, for the mouse grab) */
        if (mine && (ustate->view_type == PVT_CreatureContrl))
            game.view_mode_flags |= GNFldD_CreaturePasngr;
        break;
    default:
        break;
    }
}

/* A joined game's keyframe taken as it is (the audit, 2026-12-07, findings 1 and 4): what its view and instance keep up on
   this screen, whose starts this machine never saw - the heart zoom a joiner arrives in (its white fade, the panel put
   away, the spectator's flag), a view changed in the keyframe's gap (its panel, window and flags). */
static void ui_resume(NetUserId shown, const struct UserState *ustate, unsigned short view_before)
{
    const TbBool mine = (shown == get_my_user());
    if ((shown == get_local_user()) && (ustate->view_type != PVT_None) && (ustate->view_type != view_before))
        ui_view_changed(ustate->view_type);
    if (ustate->instance_num == PI_HeartZoom)
        ui_instance_started(shown, ustate, PI_HeartZoom, mine);
}

/* the end of an instance seen here (its end callback's part for the screen) */
static void ui_instance_ended(NetUserId user, const struct UserState *ustate, unsigned char ended, TbBool mine)
{
    switch (ended)
    {
    case PI_DirctCtrl:
    case PI_PsngrCtrl:
    {
        const struct Thing *thing = thing_get(ustate->controlled_thing_idx);
        const unsigned char view = ustate->view_type;
        if (((view != PVT_CreatureContrl) && (view != PVT_CreaturePasngr)) || !thing_exists(thing))
        {
            /* the creature was gone (dead, dying) before the end: nothing was taken over */
            PaletteSetUserPalette(user, engine_palette);
            break;
        }
        if (mine && ((ended == PI_PsngrCtrl) || (thing->class_id == TCls_Creature)))
            load_swipe_graphic_for_creature(thing);
        if ((ended == PI_DirctCtrl) && (thing->class_id == TCls_Creature) && creature_under_spell_effect(thing, CSAfF_Freeze))
            PaletteSetUserPalette(user, blue_palette);
        if (mine && ((ended == PI_DirctCtrl) || (thing->class_id == TCls_Creature)))
            turn_on_menu(GMnu_CREATURE_QUERY1);
        break;
    }
    case PI_CrCtrlFade:
        PaletteSetUserPalette(user, local_state.freeze_palette_active ? blue_palette : engine_palette);
        break;
    case PI_DirctCtLeave:
    case PI_PsngrCtLeave:
        PaletteSetUserPalette(user, engine_palette);
        break;
    case PI_HeartZoom:
        LbPaletteStopOpenFade();
        break;
    case PI_HeartZoomOut:
        if (mine)
            game.view_mode_flags &= ~GNFldD_CreaturePasngr;
        LbPaletteStopOpenFade();
        PaletteSetUserPalette(user, engine_palette);
        break;
    default:
        break;
    }
}

/* one of an instance's turns (its maintain callback's part for the screen): `remain`, its turns left after that turn */
static void ui_instance_step(unsigned char inum, uint32_t remain)
{
    if ((inum == PI_HeartZoom) && (remain <= 8))
        LbPaletteFade(zoom_to_heart_palette, 8, Lb_PALETTE_FADE_OPEN);
    else if ((inum == PI_HeartZoomOut) && (remain >= 8))
        LbPaletteFade(engine_palette, 8, Lb_PALETTE_FADE_OPEN);
}

/* D73: the objective's event button opens its box now (maintain_event_button's part when new_objective is set) */
static void ui_open_new_objective(void)
{
    for (int i = EVENT_BUTTONS_COUNT; i >= 0; i--)
    {
        const EventIndex k = get_my_event_button_index(i);
        if ((k != 0) && (game.event[k].kind == EvKind_Objective))
        {
            activate_event_box(k);
            return;
        }
    }
}

static void ui_take_cue(const struct UserUiCue *cue, NetUserId user, TbBool mine, TbBool shown)
{
    switch (cue->cue)
    {
    case UiC_InitPlayer:
        if (mine)
            init_local_player_ui();
        break;
    case UiC_AllMenusOff:
        if (mine)
            turn_off_all_menus();
        break;
    case UiC_QueryMenusOff:
        if (mine)
        {
            turn_off_query_menus();
            turn_on_main_panel_menu();
        }
        break;
    case UiC_QueryCreature:
        if (mine)
            local_query_creature_menu(cue->arg != 0);
        break;
    case UiC_CreatureWindow:
        if (mine)
        {
            turn_off_all_panel_menus();
            turn_on_menu(world_creature_window_panel_menu(GMnu_CREATURE_QUERY1)); /* endless: the creature window */
        }
        break;
    case UiC_PanelMenu:
        if (mine)
        {
            turn_off_all_panel_menus();
            turn_on_menu(panel_menu_before);
        }
        break;
    case UiC_CreatureDied:
        if (mine)
        {
            const TbBool was_hidden = !local_state.show_gui;
            local_state.show_gui = true;
            turn_off_all_window_menus();
            turn_off_query_menus();
            turn_on_main_panel_menu();
            local_state.show_panel = local_state.show_gui;
            if (was_hidden)
                set_gui_visible(true);
        }
        if (shown)
        {
            PaletteSetUserPalette(user, engine_palette);
            local_state.palette_fade_step_possession = 11;
        }
        break;
    case UiC_TransferDialog:
    case UiC_ResurrectDialog:
        if (mine)
        {
            dungeon_special_selected = cue->arg;
            if (cue->cue == UiC_TransferDialog)
                transfer_creature_scroll_offset = 0;
            else
                resurrect_creature_scroll_offset = 0;
            turn_off_menu(GMnu_DUNGEON_SPECIAL);
            turn_on_menu((cue->cue == UiC_TransferDialog) ? GMnu_TRANSFER_CREATURE : GMnu_RESURRECT_CREATURE);
        }
        break;
    case UiC_EnginePalette:
        if (mine)
            RendererPaletteSet(engine_palette);
        break;
    case UiC_NewObjective:
        if (mine)
        {
            new_objective = 1; /* the objective's event button opens its box (frontmenu_ingame_tabs.c) */
            /* (D73: the panel's buttons are not looked after while the keeper zooms out of its heart, the input off; a
               joined keeper's start objective comes as its zoom in ends, just after the one look then: opened now, as
               single player's opens as its zoom in ends) */
            const struct UserState *us = get_user_state(user);
            if (!user_state_invalid(us) && (us->instance_num == PI_HeartZoomOut))
                ui_open_new_objective();
        }
        if (getenv("KFX_UI_TRACE") != NULL)
            SYNCLOG("UI trace: a new objective cue taken (user %d, mine %d)", (int)user, (int)mine);
        break;
    case UiC_FlashTurns:
        flash_turns_cued = cue->arg;
        break;
    case UiC_FlashButton:
        if (mine)
        {
            /* a script's flashing panel button (D72; game logic set it here until 2026-12-07) */
            gui_set_button_flashing(cue->arg, flash_turns_cued);
            if (netstate_event_log_on())
                SYNCLOG("Event test: panel button %d flashes for %d turns", (int)cue->arg, (int)flash_turns_cued);
        }
        flash_turns_cued = 0;
        break;
    default:
        break;
    }
}

/* a user's cues, pain and rumbles since the last look: `mine`, the menus and pad are this machine's; `shown`, the
   palette is */
static void ring_take(struct UiRingWatch *watch, NetUserId user, TbBool mine, TbBool shown)
{
    const struct UserState *ustate = get_user_state(user);
    if (user_state_invalid(ustate))
        return;
    if (watch->user != user)
    {
        ring_adopt(watch, user);
        return;
    }
    const uint16_t pain = (uint16_t)(ustate->ui_pain - watch->pain);
    watch->pain = ustate->ui_pain;
    if ((pain > 0) && (pain < 0x8000))
    {
        /* the creature this user has selected was hurt (apply_damage_to_creature): the red flash, and the pad's rumble */
        if (shown)
            PaletteApplyPainToPlayer(get_user_player(user), pain);
        if (mine)
            controller_rumble(100);
    }
    const uint16_t rumbles = (uint16_t)(ustate->ui_rumbles - watch->rumbles);
    watch->rumbles = ustate->ui_rumbles;
    /* the heart under attack (one rumble for all the hits since the last look) */
    if (mine && (rumbles > 0) && (rumbles < 0x8000))
        controller_rumble(50);
    const uint16_t count = ustate->ui_cue_count;
    const uint16_t ahead = (uint16_t)(count - watch->last);
    if (ahead >= 0x8000)
    {
        /* the count went back (a replay's rewind): taken as it is */
        watch->last = count;
        return;
    }
    if (ahead > USER_UI_CUES)
    {
        WARNLOG("User %d: %d screen cues in one look, the last %d taken", (int)user, (int)ahead, (int)USER_UI_CUES);
        watch->last = (uint16_t)(count - USER_UI_CUES);
    }
    while (watch->last != count)
    {
        ui_take_cue(&ustate->ui_cues[watch->last % USER_UI_CUES], user, mine, shown);
        watch->last++;
    }
}

/* the panel's tabs rebuilt from this machine's configuration when a script, Lua or a cheat changed it (once for all
   the changes since the last look; the powers' also redraws the spell page) */
static void local_tabs_take(void)
{
    static TbBool undead_tabs;
    if ((!tabs_watch && world_mode_active()) || undead_tabs != world_undead_faction())
    {
        undead_tabs = world_undead_faction();
        update_room_tab_to_config();
    }
    if (!tabs_watch)
    {
        memcpy(tabs_seen, game.ui_tab_changes, sizeof(tabs_seen));
        tabs_watch = true;
        return;
    }
    if (tabs_seen[0] != game.ui_tab_changes[0])
        update_room_tab_to_config();
    if (tabs_seen[1] != game.ui_tab_changes[1])
        update_trap_tab_to_config();
    if (tabs_seen[2] != game.ui_tab_changes[2])
    {
        update_powers_tab_to_config();
        if (get_user_view_type(get_my_user()) == PVT_DungeonTop)
        {
            if (menu_is_active(GMnu_SPELL))
            {
                turn_off_menu(GMnu_SPELL);
                turn_on_menu(GMnu_SPELL);
            }
            else if (menu_is_active(GMnu_SPELL2))
            {
                turn_off_menu(GMnu_SPELL2);
                turn_on_menu(GMnu_SPELL2);
            }
        }
    }
    memcpy(tabs_seen, game.ui_tab_changes, sizeof(tabs_seen));
}

/* the lightning's flicker (moved from power_process.c with the lightning scan below) */
static void lightning_modify_palette(struct Thing *thing)
{
    struct Camera* camera = get_local_active_camera();

    if (thing->health == 0)
    {
      PaletteSetUserPalette(get_local_user(), engine_palette);
      local_state.lightning_palette_active = false;
      return;
    }
    if (camera == NULL)
    {
        ERRORLOG("No active camera");
        return;
    }
    if (((thing->health % 8) != 7) && (thing->health != 1) && (UNSYNC_RANDOM(4) != 0))
    {
        if (local_state.lightning_palette_active)
        {
            if (get_chessboard_distance(&camera->mappos, &thing->mappos) < 11520)
            {
                PaletteSetUserPalette(get_local_user(), engine_palette);
                local_state.lightning_palette_active = false;
            }
        }
        return;
    }
    if (get_local_view_type() != PVT_MapScreen)
    {
        if (!local_state.lightning_palette_active)
        {
            if (get_chessboard_distance(&camera->mappos, &thing->mappos) < 11520)
            {
              PaletteSetUserPalette(get_local_user(), lightning_palette);
              local_state.lightning_palette_active = true;
            }
        }
    }
}

/* the lightning palettes (update_shot, update_god_lightning_ball and detonate_shot had them): a lightning shot of the
   creature this machine's user controls flashes the screen; a god lightning flickers it near the view. When no such
   shot is left, the palette is put back */
static void local_lightning_turn(void)
{
    const struct Camera *camera = get_local_active_camera();
    const struct UserState *mine = get_local_user_state();
    TbBool kept = false;
    const struct StructureList *slist = get_list_for_thing_class(TCls_Shot);
    unsigned long k = 0;
    ThingIndex i = slist->index;
    while (i != 0)
    {
        struct Thing *thing = thing_get(i);
        if (thing_is_invalid(thing))
            break;
        i = thing->next_of_class;
        const struct ShotConfigStats *shotst = get_shot_model_stats(thing->model);
        const TbBool near = (camera != NULL) && (get_chessboard_distance(&camera->mappos, &thing->mappos) < 11520);
        switch (shotst->update_logic)
        {
        case ShUL_Lightning:
            if ((camera != NULL) && (get_chessboard_distance(&camera->mappos, &thing->mappos) < subtile_coord(45,0)) &&
                is_my_player_number(thing->owner) && (thing->parent_idx > 0) && !user_state_invalid(mine) &&
                (mine->controlled_thing_idx == thing->parent_idx))
            {
                PaletteSetUserPalette(get_local_user(), lightning_palette);
                local_state.lightning_palette_active = true;
                kept = true;
            }
            break;
        case ShUL_GodLightning:
            lightning_modify_palette(thing);
            kept |= near;
            break;
        case ShUL_GodLightBall:
            if (thing->health <= 0)
                lightning_modify_palette(thing);
            kept |= near;
            break;
        default:
            break;
        }
        k++;
        if (k > THINGS_COUNT)
        {
            ERRORLOG("Infinite loop detected when sweeping things list");
            break;
        }
    }
    if (!kept && local_state.lightning_palette_active)
    {
        PaletteSetUserPalette(get_local_user(), engine_palette);
        local_state.lightning_palette_active = false;
    }
}

/* the white flash of effects of generation type 4 (effect_generate_effect_elements had it): white at the start, fading
   to white and back to the normal palette, by the effect's health. The game lowered the health after its elements, so
   the turn's step is at health + 1 */
static void local_flash_turn(void)
{
    TbBool seen = false;
    const struct StructureList *slist = get_list_for_thing_class(TCls_Effect);
    unsigned long k = 0;
    ThingIndex i = slist->index;
    while (i != 0)
    {
        struct Thing *thing = thing_get(i);
        if (thing_is_invalid(thing))
            break;
        i = thing->next_of_class;
        k++;
        if (k > THINGS_COUNT)
        {
            ERRORLOG("Infinite loop detected when sweeping things list");
            break;
        }
        const struct EffectConfigStats *effcst = get_effect_model_stats(thing->model);
        if (effcst->generation_type != 4)
            continue;
        if (!effcst->always_generate && !any_player_close_enough_to_see(&thing->mappos))
            continue;
        const HitPoints health = thing->health + 1;
        if (health > effcst->start_health)
            continue; /* (made this turn: its first step is the next turn's) */
        seen = true;
        const HitPoints half = effcst->start_health / 2;
        if (health == effcst->start_health)
        {
            memset(temp_pal, 63, PALETTE_SIZE);
        } else
        if (health > half)
        {
            LbPaletteFade(temp_pal, half, Lb_PALETTE_FADE_OPEN);
        } else
        if (health == half)
        {
            LbPaletteStopOpenFade();
            RendererPaletteSet(temp_pal);
        } else
        if (health > 0)
        {
            LbPaletteFade(engine_palette, 8, Lb_PALETTE_FADE_OPEN);
        } else
        {
            PaletteSetUserPalette(get_local_user(), engine_palette);
            LbPaletteStopOpenFade();
        }
    }
    if (!seen && flash_palette_active)
    {
        /* the effect is gone: the normal palette, the fade ended */
        PaletteSetUserPalette(get_local_user(), engine_palette);
        LbPaletteStopOpenFade();
    }
    flash_palette_active = seen;
}

static TbBool view_is_creature(unsigned short view)
{
    return (view == PVT_CreatureContrl) || (view == PVT_CreaturePasngr);
}

/* the view and the instance of the user shown, over `turns` game turns */
static void local_instance_look(NetUserId shown, const struct UserState *ustate, int turns)
{
    const TbBool mine = (shown == get_my_user());
    const unsigned short view = ustate->view_type;
    const unsigned char inum = ustate->instance_num;
    const uint32_t remain = ustate->instance_remain_turns;
    const unsigned char inst_before = shown_inst_last;
    const TbBool view_changed = (view != shown_view_last);
    const TbBool inst_changed = (inum != inst_before);
    const TbBool own_view = (shown_view_last != PVT_None) && (shown == get_local_user());
    if (inst_changed && (inst_before != PI_Unset) && (shown_remain_last <= (uint32_t)turns))
    {
        /* the instance before ran out here: its last turns (the heart zoom's last fade step) */
        for (uint32_t r = shown_remain_last; r-- > 0;)
            ui_instance_step(inst_before, r);
    }
    /* a leave's start put the menus and the panel's show flag back before it left the creature (pinstfs_*_leave_*);
       every other view change came first (taking a creature over at the possession's end, the heart zoom's start) */
    const TbBool leave_first = inst_changed && ((inum == PI_DirctCtLeave) || (inum == PI_PsngrCtLeave));
    if (leave_first)
    {
        ui_instance_ended(shown, ustate, inst_before, mine);
        ui_instance_started(shown, ustate, inum, mine);
    }
    if (view_changed && own_view)
    {
        if (view_is_creature(shown_view_last) && (view == PVT_DungeonTop) && !local_state.show_gui)
        {
            local_state.show_gui = true;
            local_state.show_panel = true;
            set_gui_visible(true);
        }
        ui_view_changed(view);
    }
    if (inst_changed && !leave_first)
    {
        ui_instance_ended(shown, ustate, inst_before, mine);
        ui_instance_started(shown, ustate, inum, mine);
    }
    if ((turns > 1) && view_changed && view_is_creature(view) && !view_is_creature(shown_view_last))
    {
        /* a possession whose whole instance fell between two looks (a joined game's turns in one burst): its start's
           and end's screen work all the same */
        const unsigned char taken = (view == PVT_CreaturePasngr) ? PI_PsngrCtrl : PI_DirctCtrl;
        if ((inst_before != taken) && (inum != taken) && (inst_before != PI_HeartZoom) && (inum != PI_HeartZoom))
        {
            ui_instance_started(shown, ustate, taken, mine);
            ui_instance_ended(shown, ustate, taken, mine);
        }
    }
    /* the instance's steps so far: none if it began after this turn's instances were run */
    int steps = turns;
    if (inst_changed)
    {
        const uint32_t length = player_instance_info[inum % PLAYER_INSTANCES_COUNT].length_turns;
        const int done = (remain <= length) ? (int)(length - remain) : 0;
        if (steps > done)
            steps = done;
    }
    for (int k = steps - 1; k >= 0; k--)
        ui_instance_step(inum, remain + (uint32_t)k);
    shown_view_last = view;
    shown_inst_last = inum;
    shown_remain_last = remain;
}

/* the cue rings, and the tabs */
static void local_cues_look(void)
{
    const NetUserId mine = get_my_user();
    const NetUserId shown = get_displayed_user();
    if (mine == shown)
    {
        ring_take(&ring_mine, mine, true, true);
    } else
    {
        ring_take(&ring_mine, mine, true, false);
        ring_take(&ring_shown, shown, false, true);
    }
    local_tabs_take();
}

/* A client can resume in a creature after the entry zoom, or receive the
 * view before the creature. Repair a missing page once the target arrives.
 * Leave TAB and any page the keeper selected alone. */
static void ui_possession_page(NetUserId shown, const struct UserState *us)
{
    if (!world_mode_active() || shown != get_my_user() || user_state_invalid(us) ||
        us->view_type != PVT_CreatureContrl || !local_state.show_gui ||
        us->instance_num == PI_HeartZoom || us->instance_num == PI_HeartZoomOut ||
        us->instance_num == PI_DirctCtLeave || !us->controlled_thing_idx)
        return;
    const struct Thing *thing = thing_get(us->controlled_thing_idx);
    if (!thing_is_creature(thing) || !user_controls_thing(shown, thing, UCT_Direct) ||
        menu_is_active(GMnu_CREATURE_QUERY2) || menu_is_active(GMnu_CREATURE_QUERY3) ||
        menu_is_active(GMnu_CREATURE_QUERY4) || menu_is_active(GMnu_CREATURE_QUERY5))
        return;
    if (!menu_is_active(GMnu_CREATURE_QUERY1))
        turn_on_menu(GMnu_CREATURE_QUERY1);
    else if (!menu_is_shown(get_active_menu(menu_id_to_number(GMnu_CREATURE_QUERY1))))
        set_menu_visible_on(GMnu_CREATURE_QUERY1);
}

void local_ui_turns(int turns)
{
    const uint32_t keyframes = netstate_keyframes();
    if (keyframes != keyframes_seen)
    {
        /* a joined game's keyframe: its state is taken as it is (what came before it is not acted on), and what its view
           and instance keep up on the screen is resumed (ui_resume) */
        keyframes_seen = keyframes;
        local_ui_adopt();
        resume_pending = true;
    }
    const NetUserId shown = get_displayed_user();
    panel_menu_before = game.active_panel_mnu_idx;
    const struct UserState *ustate = get_user_state(shown);
    if (!user_state_invalid(ustate))
    {
        if (shown_watch != shown)
        {
            const unsigned short view_before = shown_view_last;
            shown_watch = shown;
            shown_view_last = ustate->view_type;
            shown_inst_last = ustate->instance_num;
            shown_remain_last = ustate->instance_remain_turns;
            if (resume_pending)
                ui_resume(shown, ustate, view_before);
            resume_pending = false;
        } else
        if (turns > 0)
        {
            local_instance_look(shown, ustate, turns);
        }
    }
    local_cues_look();
    ui_possession_page(shown, ustate);
    /* the event box of an event that is gone (event_delete_event and the events' expiry closed it) */
    if ((my_visible_event_idx > 0) && (my_visible_event_idx < EVENTS_COUNT) && (game.event[my_visible_event_idx].kind == 0))
        turn_off_event_box_if_necessary(my_player_number, my_visible_event_idx);
    if ((game.operation_flags & GOF_Paused) != 0)
    {
        /* (the pause packet put the palette back) */
        if (local_state.lightning_palette_active)
        {
            PaletteSetUserPalette(get_local_user(), engine_palette);
            local_state.lightning_palette_active = false;
        }
    } else
    if (turns > 0)
    {
        local_lightning_turn();
        local_flash_turn();
    }
}

/* Single player: the view and instance changes world code made this turn (after the turn's first look), seen now as a
   joined client sees them in the same look (the audit, 2026-12-07, finding 5) */
void local_ui_world_look(void)
{
    const NetUserId shown = get_displayed_user();
    const struct UserState *ustate = get_user_state(shown);
    if (!user_state_invalid(ustate) && (shown_watch == shown))
        local_instance_look(shown, ustate, 0);
}

void local_ui_cues(void)
{
    panel_menu_before = game.active_panel_mnu_idx;
    local_cues_look();
}
/******************************************************************************/
#ifdef __cplusplus
}
#endif
