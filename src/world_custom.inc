/** @file world_custom.inc
 * World Type and Customize share the Game Rules draft and its input handling.
 * The five tabs use generator IDs, never the order of the visible rows. */
#define CUSTOM_EDIT 200
enum { WorldTypesTab, PresetsTab, TypeTabCount };
#define CUSTOM_SLOTS 8
enum CustomAction { CaCircles=WoCount, CaEndless, CaPresets, CaPreview, CaCancel, CaRandom,
    CaSlot, CaSave=CaSlot+CUSTOM_SLOTS, CaLoad, CaName, CaCopy, CaPaste, CaZoomIn, CaZoomOut, CaNorth, CaSouth,
    CaEast, CaWest, CaBiomes, CaOre, CaSites, CaRings, CaSeed, CaTypes };
static const char *const custom_tabs[]={"Terrain","Biomes","Resources","Structures","Start"};
static const int custom_begin[]={WoSize,WoSingle,WoGold,WoPortal,WoHome,WoCircle};
static const char *const custom_types[]={"Default","Large Biomes","Archipelago","Inferno","Frozen World",
    "Dark Forest","Rich World","Wasteland","Kingdoms","Custom"};
static const char *const custom_labels[]={
    "Biome Size","Solid Rock","Open Caverns","Water Lakes","Lava Lakes","Water Rivers","Lava Rivers","River Width",
    "Oceans","Islands","Single Biome",
    "earthen","rocky","volcanic","flooded","frozen","sandstone","crystal","ruins",
    "Lava Ocean","Water Ocean","Lava Rivers","Water Rivers","Dead Man's Land","Dark Forest",
    "Gold Seams","Seam Size","Dense Gold","Gems","Gem Cluster Size","Gems Generate From","Starting","End",
    "Starting Gold Seams","Portal","Reward Caves","Outpost","Fortress","Enemy Keepers","Rival Pairs",
    "Undead Castles","Special Dungeons","Custom Maps","Starting Biome","Portal Distance","Dungeon Size",
    "Treasury","Starting Gold","Starting Imps","Enemy Distance","Fortress Distance","Player Separation"
};
static const char *const danger_names[]={"Low","Manageable","Challenging","Hard","Extreme"};
static const char *const gem_choices[]={"Default","Custom"};
static struct {
    struct WgOptions before;
    TbBool expanded;
    struct WrsR meter;
    int slot, previous;
    char names[CUSTOM_SLOTS][32], old_seed[33];
    TbBool occupied[CUSTOM_SLOTS], slots_read, succeeded;
    int last_action;
    int map_x, map_y, zoom, layer, drawn;
    struct WgWorld *preview;
    unsigned long seed;
    unsigned char pixels[128*128];
    int change;
} custom;
static struct WgOptions *draft_options(void) { return &dr()->generation; }
static int setting(int id) { return wg_value(draft_options(),id); }
static TbBool is_custom(void) { return ws.page>=WrsP_Custom; }
static TbBool is_percent(int id)
{
    return (id>=0 && id<=WoGems && id!=WoSingle) || (id>=WoStartSeams && id<WoHome) ||
        (id>=WoCircle && id<WoCount);
}
static void custom_preset(struct WgOptions *o, int k)
{
    if (k==9) return;
    memset(o,0,sizeof(*o));
    switch (k) {
    case 1: wg_set(o,WoSize,250); break;
    case 2:
        wg_set(o,WoSingle,1+WgB_FloodedOcean);
        wg_set(o,WoSize,25);
        wg_set(o,WoIslands,50);
        /* Keep the ocean mix if the player switches Single Biome back to Default. */
        wg_set(o,WoOcean,500);
        wg_set(o,WoBiome+WgB_LavaOcean,0);
        wg_set(o,WoBiome+WgB_FloodedOcean,175);
        break;
    case 3: wg_set(o,WoBiome+WgB_Volcanic,500); wg_set(o,WoLava,250); wg_set(o,WoLavaRiver,250);
        wg_set(o,WoBiome+WgB_LavaOcean,300); break;
    case 4: wg_set(o,WoSingle,1+WgB_Frozen); wg_set(o,WoWater,180); break;
    case 5: wg_set(o,WoSingle,1+WgB_DarkForest); wg_set(o,WoSize,200); break;
    case 6: wg_set(o,WoGold,200); wg_set(o,WoDense,200); wg_set(o,WoGems,300); break;
    case 7: wg_set(o,WoGold,35); wg_set(o,WoGems,25); wg_set(o,WoReward,45);
        wg_set(o,WoBiome+WgB_DeadMans,500); wg_set(o,WoPortal,50); break;
    case 8: wg_set(o,WoKeeper,220); wg_set(o,WoRival,240); wg_set(o,WoFort,180); wg_set(o,WoPost,150); break;
    }
}
static int preset_index(void)
{
    struct WgOptions o, active=*draft_options();
    if (!setting(WoGemMode)) active.delta[WoFirst]=active.delta[WoLast]=0;
    for (int k=0;k<9;k++) {
        custom_preset(&o,k);
        if (!memcmp(&o,&active,sizeof(o))) return k;
    }
    return 9;
}
const char *world_type_label(void)
{
    static char label[192];
    snprintf(label,sizeof(label),world_text("World Type: %s"),world_text(custom_types[preset_index()]));
    return label;
}

/* Signed contributions relative to the shipped game. This is a settings
 * estimate, not a promise about the terrain of any particular seed. */
struct DifficultyFactors { int total, points[5]; const char *labels[5]; };
static void difficulty_add(struct DifficultyFactors *f, const char *label, int points)
{
    f->total+=points;
    for (int i=0; i<5 && points; i++)
        if (abs(points)>abs(f->points[i])) {
            int next=f->points[i];
            const char *old=f->labels[i];
            f->labels[i]=label; f->points[i]=points;
            label=old; points=next;
        }
}
static struct DifficultyFactors difficulty_factors(void)
{
    struct DifficultyFactors f={.total=50};
    static const struct { int id, weight; } weights[]={
        {WoGold,-24},{WoDense,-5},{WoSeam,-9},{WoGems,-9},{WoPortal,-16},{WoReward,-14},
        {WoKeeper,10},{WoRival,5},{WoCastle,5},{WoFort,8},{WoPost,5},{WoRock,8},
        {WoLava,5},{WoLavaRiver,5},{WoWater,2},{WoOcean,4},{WoStartSeams,-8},{WoEnemyDist,-5},
        {WoFortDist,-4},{WoMoney,-12},{WoImps,-10},{WoDungeon,-3},{WoCluster,-3}
    };
    for (size_t i=0;i<sizeof(weights)/sizeof(weights[0]);i++) {
        const int id=weights[i].id;
        if ((!setting(WoGold) && (id==WoDense || id==WoSeam || id==WoStartSeams)) ||
            (!setting(WoGems) && id==WoCluster) || (!setting(WoKeeper) && id==WoEnemyDist) ||
            (!setting(WoFort) && id==WoFortDist)) continue;
        const int def=wg_range(id).def;
        const double delta=(double)(setting(id)-def)/def;
        difficulty_add(&f,custom_labels[id],(int)round(weights[i].weight*delta/(delta>0 ? 1+delta*0.5 : 1)));
    }
    if (setting(WoTreasury)) difficulty_add(&f,custom_labels[WoTreasury],-setting(WoTreasury));
    const int biome=setting(WoHome) ? setting(WoHome) : setting(WoSingle);
    if (biome) {
        static const int bias[WgB_COUNT]={-2,3,8,4,3,-1,-5,2,15,10,10,6,18,5};
        difficulty_add(&f,custom_labels[WoBiome+biome-1],bias[biome-1]);
    }
    if (setting(WoGemMode) && setting(WoGems))
        difficulty_add(&f,custom_labels[WoGemMode],2*(setting(WoFirst)-4)+(9-setting(WoLast)));
    if (setting(WoPortalDist)) difficulty_add(&f,custom_labels[WoPortalDist],(setting(WoPortalDist)-11)/2);
    int width=0;
    for (int i=0;i<8;i++) width+=100-setting(WoCircle+i);
    difficulty_add(&f,"Circle Width",max(-10,width/70));
    const struct WorldGameRules *r=dr();
    static const int points[WgrR_Count]={-3,3,6,0,6,0,2,2,4,-3,-2,3,-2};
    static const int siege[]={-12,7,0,-3,-5};
    for (int i=0;i<WgrR_Count;i++) {
        const struct WgrRuleInfo *info=world_game_rules_info(i);
        const int v=world_game_rules_choice_of(r,i);
        int change=points[i]*(v-info->def);
        if (i==WgrR_SafeDays) change=v==0 ? 5 : 3*(v-2);
        if (i==WgrR_Bosses) change=v==0 ? -4 : 2*(2-v);
        if (i==WgrR_Sieges) change=siege[v];
        if (i==WgrR_Gold && v==11) change=-30;
        difficulty_add(&f,info->label,change);
    }
    for (int i=0;i<WGR_NUMBERS;i++) {
        int n=world_game_rules_number_in(r,i);
        difficulty_add(&f,world_game_rules_number_label(i),max(-8,(world_game_rules_number_default(i)-n)/(i ? 1 : 5)));
    }
    return f;
}
int world_difficulty_score(void)
{
    int score=difficulty_factors().total;
    return max(0,min(100,score));
}
static void difficulty_tip(char *head,size_t hn,char *body,size_t bn)
{
    const struct DifficultyFactors f=difficulty_factors();
    snprintf(head,hn,"%s   %d / 100",world_text("Estimated difficulty"),max(0,min(f.total,100)));
    snprintf(body,bn,"%s 50",world_text("Default"));
    for (int i=0;i<5 && f.points[i];i++)
        snprintf(body+strlen(body),bn-strlen(body),"   /   %s %+d",world_text(f.labels[i]),f.points[i]);
}
static void wrs_go(int page,int tab);
static void wrs_typing_done(TbBool keep);
static void custom_hit_row(int r, struct WrsR R, struct WrsCtl *k);
static void custom_footer(void);
static void custom_controls(int id,struct WrsR R,struct WrsCtl *k);
static void custom_click(const struct WrsHit *h);
static void custom_preview_step(void);
static void custom_read_slots(void);
static void custom_presets_layout(void);
static void custom_map_close(void);
static void custom_map_layout(void);
static void custom_cancel(void);
static void custom_edit_name(void);
static const char *custom_title(void)
{
    if (ws.page==WrsP_Types) return world_text("World Settings");
    return ws.page==WrsP_Map ? world_text("Preview") : world_text("Customize");
}
static const char *custom_tab_label(int index)
{
    if (ws.page==WrsP_Types)
        return index==PresetsTab ? world_text("Presets") : world_text("World Type");
    return world_text(custom_tabs[index]);
}
static const char *wrs_reset_label(void)
{
    return ws.page==WrsP_Types || ws.page==WrsP_Map ? world_text("Reset All") : world_text("Reset");
}
static void custom_set(int id,int n)
{
    if (id==WoDungeon) n=n/2;
    wg_set(draft_options(),id,n);
    if ((id==WoPortalDist || id==WoDungeon) && setting(WoPortalDist))
        wg_set(draft_options(),WoPortalDist,max(setting(WoPortalDist),setting(WoDungeon)+5));
}
static TbBool custom_tip(char *head,size_t hn,char *body,size_t bn)
{
    if (ws.tip_kind!=1) return false;
    int id=ws.rows[ws.tip_id].id;
    if (id>=WoCount || id==WoHome || id==WoSingle) return false;
    struct WgRange r=wg_range(id);
    if (id==WoDungeon) {r.low=r.def=7; r.high=13;}
    snprintf(head,hn,"%s",world_text(id>=WoCircle ? "Circle Width" : custom_labels[id]));
    const char *pct=is_percent(id) ? "%" : "";
    if (id==WoGemMode) snprintf(body,bn,"%s 4 - 9    /    %s 1 - 9",world_text("Default"),world_text("Custom"));
    else if (id==WoPortalDist) snprintf(body,bn,"%s 8 - 14    /    %d - 26",world_text("Default"),setting(WoDungeon)+5);
    else snprintf(body,bn,"%s %d%s    /    %d%s - %d%s",world_text("Default"),r.def,pct,r.low,pct,r.high,pct);
    return true;
}
