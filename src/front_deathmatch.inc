#include "world_deathmatch.h"

enum { FmI_DmLess = 120, FmI_DmMore, FmI_DmRole, FmI_DmSize, FmI_DmRoll, FmI_DmBack, FmI_DmStart = 127,
    FmI_DmOptions, FmI_DmApply, FmI_DmCancel, FmI_DmAll, FmI_DmNone, FmI_DmReset, FmI_DmPrev, FmI_DmNext,
    FmI_DmTab, FmI_DmRow = FmI_DmTab + 7, FmI_DmEnd = FmI_DmRow + 14 };
enum { DmRows = FmI_DmEnd - FmI_DmRow, DmTabs = FmI_DmRow - FmI_DmTab };
_Static_assert((int)FmI_DmEnd <= (int)FmI_Deathmatch && (int)FmI_DmHomeBack < (int)FM_IDS, "DM controls overlap the home IDs");
/* The lobby owns its setup independently of the Create World draft. */
static struct {
    int open, home, tab_chat, dropdown, map_count, offset, scroll;
    int free, ai, empty, chat_rows;
    struct FmBox chat_area;
    char chat_rows_text[32][DmChatLen+24], bulk[3][64];
    int slot_order[DmMaxRealms], popup_slot;
    TbBool custom;
    struct DmSetup setup;
    char name[20], address[64], line[DmChatLen], title[96], size[64], info[112];
    char names[DmMaxRealms][64], team[DmMaxRealms][8], order[DmMaxRealms][8];
    char amounts_label[3][48];
    uint8_t swatches[DmMaxRealms+DmFamilies][3];
    uint32_t revision;
    TbBool editing;
    int tab, page;
    struct WorldGameRules draft;
    char summary[64];
    char amounts[2][DmStartChoices][12], computer[2][64];
    int icons[DmRows];
} dm;

static void dm_open_lobby(const char *name, const char *address)
{
    dm_leave();
    memset(&dm,0,sizeof(dm));
    dm_setup_defaults(&dm.setup);
    SDL_strlcpy(dm.name,*name ? name : world_text("Keeper"),sizeof(dm.name));
    SDL_strlcpy(net_player_name,dm.name,sizeof(net_player_name));
    SDL_strlcpy(tmp_net_player_name,dm.name,sizeof(tmp_net_player_name));
    fm_create_back = address ? FeSt_WORLD_LIST : FeSt_MP_MENU;
    if (address) {
        SDL_strlcpy(dm.address,address,sizeof(dm.address));
        dm.open = dm_connect(dm.name,dm.address);
    } else {
        dm.open = dm_host(dm.name,getenv("KFX_DM_OFFLINE") != NULL);
        if (!dm.open) {
            /* A second process on the same machine can still play against computers. */
            dm.open = dm_host(dm.name,true);
            SDL_strlcpy(dm.info,world_text("offline"),sizeof(dm.info));
        }
    }
    if (!dm.open) { create_frontend_error_box(world_text("Lobby unavailable")); return; }
    dm.home = 1;
    frontend_set_state(FeSt_SP_CREATE);
}

void front_dm_join(const char *name, const char *address)
{
    dm_open_lobby(name,address);
}

static void dm_close_home(void)
{
    dm_leave();
    dm.home = dm.open = dm.editing = 0;
    frontend_set_state(fm_create_back);
}

static void dm_start_match(void)
{
    if (!dm_can_start() || dm.custom != dm_room.roster.custom) return;
    dm.setup.seed = dm_room.roster.seed;
    dm.setup.opponents = dm_room.roster.count-1;
    dm.setup.style = dm_room.roster.style;
    dm.setup.rules.world = dm_room.rules;
    dm.setup.rules.world.faction = dm_room.roster.member[0].faction;
    struct WorldGameRules *draft = world_game_rules_draft();
    const struct WorldGameRules saved = *draft;
    dm_match_rules(&dm.setup,draft);
    char seed[16];
    snprintf(seed,sizeof(seed),"%u",dm.setup.seed);
    dm_launch();
    world_loading_frame();
    const TbBool started = world_menu_create_world("Deathmatch",seed);
    *draft = saved;
    if (!started) {
        world_loading_stop("Deathmatch failed");
        dm_leave();
        dm.open = 0;
        create_frontend_error_box(world_text("The world could not start: see keeperfx.log"));
    }
}

static const unsigned char dm_colors[][3] = {
    {101,71,48}, {39,33,39}, {31,92,127}, {188,60,23}, {216,162,62}, {142,105,70},
    {21,15,19}, {248,202,109}, {255,245,215}, {38,26,26}, {53,37,34}, {96,61,39},
    {115,211,118}, {143,203,223}, {221,189,145}, {30,21,22}
};

enum { DmSeatBase = sizeof(dm_colors) / sizeof(dm_colors[0]) };

static const uint8_t *dm_colour(int index)
{
    return index < DmSeatBase ? dm_colors[index] : dm.swatches[index - DmSeatBase];
}

#include "front_dm_options.inc"

#include "front_dm_board.inc"
