#include "world_deathmatch.h"

enum { FmI_DM = 109, FmI_DmLess, FmI_DmMore, FmI_DmRole, FmI_DmSize, FmI_DmRoll, FmI_DmBack, FmI_DmColours, FmI_DmStart };
/* The lobby owns its setup independently of the Create World draft. */
enum { DmGrid = DmArenaSide };
static struct {
    int open;
    struct DmSetup setup;
    char roster[80], seed_label[64], scale[48];
    unsigned char terrain[DmGrid][DmGrid];
    unsigned cached_seed;
    enum DmSize cached_size;
} dm;

static const char *dm_text(const char *en, const char *es)
{
    return install_info.lang_id == Lang_Spanish ? es : en;
}

static int dm_span(void)
{
    return dm_map_span(&dm.setup);
}

/* Shuffle once, outside painting. Adding a seat keeps the existing assignments. */
static void dm_shuffle_colours(void)
{
    if (dm.setup.opponents == 1) {
        world_preview_colour_rgb(0, dm.setup.colours[0]);
        world_preview_colour_rgb(1, dm.setup.colours[1]);
        return;
    }
    uint8_t order[DmMaxAI];
    for (int i = 0; i < DmMaxAI; ++i)
        order[i] = i + 1;
    world_preview_colour_rgb(0, dm.setup.colours[0]);
    for (int i = 0; i < DmMaxAI; ++i)
    {
        int j = i + SDL_rand(DmMaxAI - i);
        world_preview_colour_rgb(order[j], dm.setup.colours[i + 1]);
        order[j] = order[i];
    }
}

static void dm_action(int id)
{
    switch (id) {
    case FmI_DM:
        if (!dm.setup.seed)
            dm_setup_defaults(&dm.setup);
        dm.open = 1;
        dm_shuffle_colours();
        break;
    case FmI_DmColours:
        dm_shuffle_colours();
        break;
    case FmI_DmBack: dm.open = 0; break;
    case FmI_DmLess: if (dm.setup.opponents > 1) --dm.setup.opponents; break;
    case FmI_DmMore: if (dm.setup.opponents < DmMaxAI) ++dm.setup.opponents; break;
    case FmI_DmRole: dm.setup.style = (dm.setup.style + 1) % DmS_Count; break;
    case FmI_DmSize: dm.setup.size = (dm.setup.size + 1) % DmZ_Count; break;
    case FmI_DmRoll: dm.setup.seed = dm.setup.seed * 1664525u + 1013904223u;
        dm.setup.seed = 10000000u + dm.setup.seed % 90000000u;
        break;
    }
}

/* The built-in server serializes the draft synchronously during creation. */
static void dm_start_duel(void)
{
    if (!dm.open || builtin_server_starting() || dm.setup.opponents != 1 || dm.setup.size != DmZ_Compact)
        return;
    struct WorldGameRules *draft = world_game_rules_draft();
    const struct WorldGameRules saved = *draft;
    *draft = dm.setup.rules.world;
    draft->reserved = DmDuelTag + dm.setup.style;
    char seed[16];
    snprintf(seed, sizeof(seed), "%u", dm.setup.seed);
    const TbBool started = world_menu_create_world("DM 1v1", seed);
    *draft = saved;
    if (!started)
        create_frontend_error_box(world_text("The world could not start: see keeperfx.log"));
}

static int dm_sample(void)
{
    if (dm.cached_seed == dm.setup.seed && dm.cached_size == dm.setup.size)
        return 1;
    struct WgWorld *world = wg_world_custom(dm.setup.seed, WG_GENERATOR_LATEST, &dm.setup.rules.world.generation);
    if (!world) return 0;
    wg_enable_duel(world);
    const int step = dm_span() / DmGrid;
    for (int y = 0; y < DmGrid; ++y)
        for (int x = 0; x < DmGrid; ++x) {
            const int tile = wg_terrain_at(world, 8 + (x - DmGrid/2)*step, 8 + DmEnemyChunk * WG_CHUNK / 2 + (y - DmGrid/2)*step);
            int index = 0;
            switch (tile) {
            case WgS_Rock: index = 1; break;
            case WgS_Water: case WgS_Ice: index = 2; break;
            case WgS_Lava: index = 3; break;
            case WgS_Gold: case WgS_DenseGold: case WgS_Gems: index = 4; break;
            case WgS_Path: index = 5; break;
            }
            dm.terrain[y][x] = index;
        }
    wg_world_destroy(world);
    dm.cached_seed = dm.setup.seed;
    dm.cached_size = dm.setup.size;
    return 1;
}

static const unsigned char dm_colors[][3] = {
    {101,71,48}, {39,33,39}, {31,92,127}, {188,60,23}, {216,162,62}, {142,105,70},
    {21,15,19}, {248,202,109}, {255,245,215}
};

enum { DmSeatBase = sizeof(dm_colors) / sizeof(dm_colors[0]) };

static const uint8_t *dm_colour(int index)
{
    return index < DmSeatBase ? dm_colors[index] : dm.setup.colours[index - DmSeatBase];
}

/* The same layout feeds the classic and modern frontends. */
static void dm_layout(struct FmPage *p, float b)
{
    struct FmBox box;
    float u = fm_column(&box,b,540,344);
    u = fminf(u, (box.x1-box.x0)/540);
    const float x = box.x0, y = (box.y0+box.y1-344*u)*0.5f;
    p->u = u * (2.0f/3.0f);
    const char *roles[] = {dm_text("Mixed   >","Mixto   >"), dm_text("Aggressive   >","Agresivo   >"), dm_text("Defensive   >","Defensivo   >")};
    const char *sizes[] = {dm_text("Compact","Compacto"), dm_text("Medium","Mediano"), dm_text("Large","Grande")};
    snprintf(dm.roster,sizeof(dm.roster),dm_text("1 player  +  %d AI","1 jugador  +  %d IA"),dm.setup.opponents);
    snprintf(dm.seed_label,sizeof(dm.seed_label),dm_text("Seed  %u","Semilla  %u"),dm.setup.seed);
    snprintf(dm.scale,sizeof(dm.scale),"%s   %d x %d",sizes[dm.setup.size],dm_span(),dm_span());
#define DM_EL(kind,id,l,t,w,h,font,txt) fm_add(p,kind,id,x+(l)*u,y+(t)*u,x+((l)+(w))*u,y+((t)+(h))*u,(font)*u,txt)
    DM_EL(FmK_Heading,0,0,0,540,33,24,"Deathmatch");
    DM_EL(FmK_Note,0,0,33,540,20,13,dm_text("Offline   /   Free for all   /   Fog of war","Individual   /   Todos contra todos   /   Niebla de guerra"));
    DM_EL(FmK_Label,0,0,65,252,18,13,dm_text("Rival kingdoms","Reinos rivales"));
    struct FmEl *less = DM_EL(FmK_Button,FmI_DmLess,0,85,40,30,18,"-");
    if (less) less->off = dm.setup.opponents == 1;
    DM_EL(FmK_Label,0,40,85,172,30,16,dm.roster);
    struct FmEl *more = DM_EL(FmK_Button,FmI_DmMore,212,85,40,30,18,"+");
    if (more) more->off = 1;
    DM_EL(FmK_Label,0,0,122,252,18,13,dm_text("AI style","Estilo de IA"));
    DM_EL(FmK_Button,FmI_DmRole,0,142,252,30,15,roles[dm.setup.style]);
    DM_EL(FmK_Label,0,0,179,252,18,13,dm_text("Map size","Tamaño del mapa"));
    DM_EL(FmK_Label,0,0,199,252,30,15,dm.scale);
    DM_EL(FmK_Label,0,0,236,252,18,13,dm.seed_label);
    DM_EL(FmK_Button,FmI_DmRoll,0,256,252,30,14,dm_text("New seed","Otra semilla"));
    if (dm_sample())
        DM_EL(FmK_DmMap,0,302,60,222,222,0,NULL);
    else
        DM_EL(FmK_Note,0,300,150,226,40,14,dm_text("Preview unavailable","Vista no disponible"));
    DM_EL(FmK_Note,0,276,286,100,22,12,dm_text("You in red","Tú en rojo"));
    DM_EL(FmK_Note,0,378,286,162,23,12,dm_text("AI in blue","IA en azul"));
    DM_EL(FmK_Button,FmI_DmBack,0,313,252,30,15,dm_text("Back","Volver"));
    struct FmEl *start = DM_EL(FmK_Button,FmI_DmStart,278,313,262,30,14,dm_text("Start 1v1","Iniciar partida (próximamente)"));
    if (start) start->off = builtin_server_starting();
#undef DM_EL
}

static void dm_paint(struct UiCanvas *c, float x, float y, float side)
{
    const float unit = side / DmGrid;
    dm_rect(c,x-2,y-2,x+side+2,y+side+2,7);
    for (int row = 0; row < DmGrid; ++row) {
        for (int i = 0, j; i < DmGrid; i = j) {
            const int color = dm.terrain[row][i];
            for (j = i+1; j < DmGrid && dm.terrain[row][j] == color; ++j) {}
            dm_rect(c,x+i*unit,y+row*unit,x+j*unit,y+(row+1)*unit,color);
        }
    }
    for (int i = 0; i <= dm.setup.opponents; ++i) {
        const float angle = 6.2831853f*i/(dm.setup.opponents+1);
        const float cx = x+side*(0.5f+0.37f*sinf(angle));
        const float cy = y+side*(0.5f+0.25f*cosf(angle));
        const float r = side*0.031f;
        dm_rect(c,cx-r*1.35f,cy-r*1.35f,cx+r*1.35f,cy+r*1.35f,6);
        dm_rect(c,cx-r,cy-r,cx+r,cy+r,DmSeatBase + i);
        dm_rect(c,cx-r*.4f,cy-r*.4f,cx+r*.4f,cy+r*.4f,8);
    }
}
