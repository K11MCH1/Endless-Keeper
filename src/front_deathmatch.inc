#include "world_deathmatch.h"

enum { FmI_DmRole = 122, FmI_DmSize, FmI_DmRoll, FmI_DmBack, FmI_DmStart = 127,
    FmI_DmOptions, FmI_DmApply, FmI_DmCancel, FmI_DmAll, FmI_DmNone, FmI_DmReset, FmI_DmRuleset, FmI_DmReveal,
    FmI_DmTab = 136, FmI_DmRow = FmI_DmTab + 7, FmI_DmEnd = FmI_DmRow + 14 };
enum { DmRows = FmI_DmEnd - FmI_DmRow, DmTabs = FmI_DmRow - FmI_DmTab };
_Static_assert((int)FmI_DmEnd <= (int)FmI_Deathmatch && (int)FmI_DmGenerate < (int)FmI_Slot, "DM controls overlap the home IDs");
/* Only the foremost list receives wheel, drag and swipe input. */
struct DmList {
    struct FmBox area, track;
    float row, thumb, travel;
    int first, limit;
};
static void dm_scrollbar(struct FmPage *p, struct FmBox area, float width, float row, int total, int visible, int first);
static float dm_corner(void);
static TbBool dm_map_ready(void);

enum DmView { DmvExtra, DmvLarge, DmvMedium, DmvSmall, DmvList, DmvDetails, DmvTiles, DmvContent, DmvCount };
enum DmSort { DmsPlayers, DmsName, DmsAuthor, DmsDate, DmsCount };
enum { DmVisibleMaps = 4*DmMaxRealms };
static const char *const dm_views[] = {
    "Extra large icons","Large icons","Medium icons","Small icons","List","Details","Tiles","Content"
};
static const char *const dm_sorts[] = {"Players","Name","Author","Date"};
struct DmPicker {
    TbBool open, reverse;
    int group, view, sort, first, count, selected;
    unsigned long clicked;
    int indices[DmMapLimit], totals[DmMapTabs], visible[DmVisibleMaps];
    uint8_t cache[DmVisibleMaps];
    uint32_t current;
    char tabs[DmMapTabs][96], players[DmSeatLimit+1][64], sort_label[96], view_label[96];
};
static void dm_picker_open(void);
static void dm_picker_click(int id, int x, int y);
static void dm_picker_tick(void);
static void dm_picker_sort(int choice);

/* The lobby owns its setup independently of the Create World draft. */
static struct {
    int open, home, tab_chat, dropdown, map_count, offset, scroll;
    int free, ai, empty, chat_rows;
    struct DmList list;
    struct DmPicker picker;
    TbBool dragging;
    float grip;
    char chat_rows_text[32][DmChatLen+24];
    int slot_order[DmMaxRealms], popup_slot;
    enum DmMapType map_type;
    char seed[9]; /* DM_ENTRY uses the buffer size for typing and paste. */
    struct DmSetup setup;
    char name[20], address[64], line[DmChatLen], title[96], size[64], info[112];
    char names[DmMaxRealms][64], team[DmMaxRealms][8], order[DmMaxRealms][8];
    char side_label[48];
    int slider_side;
    TbBool sizing;
    uint8_t swatches[DmMaxRealms+DmFamilies][3];
    uint32_t revision;
    TbBool editing;
    int tab;
    struct WorldGameRules draft;
    char summary[64];
    char amounts[2][DmStartChoices][12], computer[2][64];
    int icons[DmRows];
} dm;

static void dm_open_lobby(const char *name, const char *address, int port)
{
    dm_leave();
    memset(&dm,0,sizeof(dm));
    dm.picker.view = DmvLarge;
    dm_setup_defaults(&dm.setup);
    SDL_strlcpy(dm.name,*name ? name : world_text("Keeper"),sizeof(dm.name));
    SDL_strlcpy(net_player_name,dm.name,sizeof(net_player_name));
    SDL_strlcpy(tmp_net_player_name,dm.name,sizeof(tmp_net_player_name));
    fm_create_back = address ? FeSt_WORLD_LIST : FeSt_MP_MENU;
    if (address) {
        SDL_strlcpy(dm.address,address,sizeof(dm.address));
        dm.open = dm_connect(dm.name,dm.address,port);
    } else {
        dm.open = dm_host(dm.name,getenv("KFX_DM_OFFLINE") != NULL);
        if (!dm.open) {
            /* A second process on the same machine can still play against computers. */
            dm.open = dm_host(dm.name,true);
            SDL_strlcpy(dm.info,world_text("offline"),sizeof(dm.info));
        }
    }
    if (!dm.open) { create_frontend_error_box(world_text("Lobby unavailable")); return; }
    dm.map_type = dm_room.roster.map_type;
    if (dm.map_type == DmMapSeed)
        snprintf(dm.seed,sizeof(dm.seed),"%u",(unsigned)dm_room.roster.seed);
    dm.home = 1;
    frontend_set_state(FeSt_SP_CREATE);
}

void front_dm_resume(void)
{
    dm_return_to_lobby();
    memset(&dm,0,sizeof(dm));
    dm_setup_defaults(&dm.setup);
    dm.picker.view = DmvLarge;
    dm.home = dm.open = 1;
    fm_create_back = dm_room.host ? FeSt_MP_MENU : FeSt_WORLD_LIST;
    dm.map_type = dm_room.roster.map_type;
    if (dm.map_type == DmMapSeed)
        snprintf(dm.seed,sizeof(dm.seed),"%u",(unsigned)dm_room.roster.seed);
    SDL_strlcpy(dm.name,dm_room.roster.member[dm_room.self].name,sizeof(dm.name));
}

void front_dm_join(const char *name, const char *address, int port)
{
    dm_open_lobby(name,address,port);
}

static void dm_close_home(void)
{
    dm_leave();
    dm.home = dm.open = dm.editing = 0;
    frontend_set_state(fm_create_back);
}

static void dm_start_match(void)
{
    if (!dm_can_start() || !dm_map_ready()) return;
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
    {115,211,118}, {143,203,223}, {221,189,145}, {30,21,22}, {147,140,135}
};

enum { DmDisabled = 16, DmSeatBase = sizeof(dm_colors) / sizeof(dm_colors[0]) };

static const uint8_t *dm_colour(int index)
{
    return index < DmSeatBase ? dm_colors[index] : dm.swatches[index - DmSeatBase];
}

enum DmDrop { DropSlot = 1, DropColour, DropFaction, DropTeam, DropType, DropBiome, DropSort, DropAI, DropBulk, DropOpenCount, DropAICount, DropEmptyCount, DropRuleset };

enum DmCellStyle { DmCell_Frame, DmCell_Line, DmCell_Row, DmCell_Own, DmCell_Header, DmCell_Choice, DmCell_Popup,
    DmCell_Track, DmCell_Thumb, DmCell_Swatch = 16 };

#include "front_dm_options.inc"

#include "front_dm_board.inc"
