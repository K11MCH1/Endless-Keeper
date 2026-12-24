/* Local estimate for one keeper. Only the counts and roles of other
 * keepers are public. Never invent stats for their creatures. */
struct WbDifficulty {
    int mark; /* 0..99, or -1 if no eligible creatures */
    char detail[160], compact[80];
};

static const char *const wb_danger[] = {"Low","Manageable","Challenging","Hard","Extreme"};

static struct WbDifficulty wb_difficulty(TbBool display)
{
    struct WbDifficulty d = {-1,"No available creatures","No team"};
    const PlayerNumber p = my_player_number;
    const int limit = wb_team_limit();
    const TbBool preview = !wb_ticked();
    ThingModel models[WB_TEAM_MAX];
    int levels[WB_TEAM_MAX];
    int count = 0;
    int64_t health = 0;
    double exposure = 0;
    for (int k=0; k<wb_list_n && count<limit; ++k)
    {
        if (!preview && !wb_list_on[k])
            continue;
        const struct Thing *t = thing_get(wb_list_thing[k]);
        if (!wb_may_go(t,p))
            continue;
        const struct CreatureControl *ctrl = creature_control_get_from_thing(t);
        if (creature_control_invalid(ctrl))
            continue;
        models[count] = t->model;
        levels[count++] = (int)ctrl->exp_level+1;
        health += ctrl->max_health;
        /* One full cycle. Assume all are close enough for Quakewave, only
         * the front line for Quakestomp. Ignore healing and player spells. */
        if (wb_selected == 1)
        {
            const TbBool close = wb_list_role[k] == WBR_Close || wb_list_role[k] == WBR_Tank;
            const int pulses = (WB_QUAKEWAVE_DURATION+WB_QUAKEWAVE_PERIOD-1)/WB_QUAKEWAVE_PERIOD;
            exposure += (double)(pulses*WB_QUAKEWAVE_DAMAGE + (close ? WB_QUAKESTOMP_DAMAGE : 0))/max(1,ctrl->max_health);
        }
    }
    if (!count)
    {
        if (display)
        {
            snprintf(d.detail, sizeof(d.detail), "%s", world_text("No available creatures"));
            snprintf(d.compact, sizeof(d.compact), "%s", world_text("No team"));
        }
        return d;
    }
    /* The army and raid budget only change on a simulation turn. Reuse
     * their sorted rosters across redraws, but always respond to a click. */
    static GameTurn turn;
    static int keeper = -1, kind = -1, level, wave;
    static long top;
    static double wave_power;
    if (turn != game.play_gameturn || p != keeper || wb_selected != kind)
    {
        turn = game.play_gameturn;
        keeper = p;
        kind = wb_selected;
        top = wb_keeper_top_health(p);
        level = wb_keeper_boss_level(kind,p,world_keeper_top_level(p));
        wave_power = 0;
        if (kind == WB_ABYSS)
        {
            const ThingModel vampire = get_id(creature_desc,"VAMPIRE");
            ThingModel group[7] = {vampire,vampire,vampire,vampire,vampire,vampire,vampire};
            wave = level/2+3;
            int guards[7] = {wave,wave,wave,wave,wave,wave,wave};
            wave_power = world_threat_band_power(7,group,guards);
        }
        else
            wave = wb_wave_strength(kind,world_raid_budget(p),level,&wave_power);
    }
    const double team = world_threat_band_power(count,models,levels);
    if (team <= 0 || !wave || kind < 0 || kind >= WORLD_BOSS_COUNT)
    {
        snprintf(d.detail, sizeof(d.detail), "%s", display ? world_text("Estimate unavailable") : "Estimate unavailable");
        snprintf(d.compact, sizeof(d.compact), "%s", world_text("Unavailable"));
        return d;
    }
    const double hp = wb_health_measure(health,top) * (wb_team_percent()/100.0);
    double strike = compute_creature_max_strength(wb_combat[kind].strength,level-1);
    strike *= (WB_HARM_PERCENT/100.0) * (WB_HIT_PERCENT/100.0) / WB_SLOW_TIMES;
    if (!kind)
        strike *= 1.0 + min(count-1,WB_CLEAVE_HITS)*WB_CLEAVE_PERCENT/100.0;
    /* Same HP x strength units as raids. Discount a single attacker for
     * focus fire, allowing for limited melee space. Count one live wave
     * plus a quarter of each other wave for carry-over between thresholds. */
    const double boss = hp*strike/1000.0/sqrt((double)count);
    const double pressure = (boss + 1.5*wave_power)/team + exposure/count;
    /* Equal pressure places the pointer halfway along the scale. */
    d.mark = min(99,(int)(100*pressure/(1+pressure)));
    const char *selection = preview ? "Best" : "Selected";
    snprintf(d.detail, sizeof(d.detail), display ? world_text("%s %d   /   Boss Lv %d   /   Waves Lv %d") :
        "%s %d   /   Boss Lv %d   /   Waves Lv %d", display ? world_text(selection) : selection, count, level, wave);
    snprintf(d.compact, sizeof(d.compact), world_text("Boss %d   /   Waves %d"), level, wave);
    return d;
}

static void wbm_difficulty(struct UiCanvas *c, const struct UmStyle *st, float x, float y, float u,
    const struct WbDifficulty *d)
{
    static const UiColour tone[] = {UIC(117,202,120,255),UIC(183,205,94,255),UIC(250,195,79,255),
        UIC(255,131,59,255),UIC(249,81,60,255)};
    const float w = WBM_PL_IW*u, pad = 12*u;
    const int band = d->mark/20;
    const TbBool flat = st->flat;
    um_well(c,st,x,y,x+w,y+90*u,flat ? 0 : 8*u);
    ui_text_box(c,UiF_Body,ui_text_fit(UiF_Body,max(9.0f,15*u),0,w/2-pad,world_text("Your difficulty")),x+pad,y+6*u,w/2-pad,25*u,0,UM_LIGHT,0,!flat,world_text("Your difficulty"));
    if (d->mark >= 0)
        ui_text_box(c,UiF_Body,max(9.0f,16*u),x+w/2,y+6*u,w/2-pad,25*u,2,tone[band],0,!flat,world_text(wb_danger[band]));
    const float span = w-2*pad, mid = y+44*u;
    for (int k=0; k<5; ++k)
    {
        const float a = x+pad+k*span/5, b = x+pad+(k+1)*span/5-2*u;
        UiColour ink = d->mark < 0 ? UM_DIM : tone[k];
        ui_fill_rrect(c,a,mid-5*u,b,mid+5*u,flat ? 0 : 2*u,ink,
            (ink & 0xff000000u) | ((ink >> 1) & 0x007f7f7fu),false);
    }
    if (d->mark >= 0)
    {
        const float px = x+pad+span*(d->mark+0.5f)/100;
        for (int i=0; i<2; ++i)
        {
            const float a=(7-2*i)*u, b=(12-3*i)*u;
            const float diamond[] = {px,mid-b,px+a,mid,px,mid+b,px-a,mid};
            const int n = 4;
            ui_fill_path(c,diamond,&n,1,i ? UM_GOLD_HI : UIC(22,12,6,255));
        }
    }
    ui_text_box(c,UiF_Body,ui_text_fit(UiF_Body,max(8.0f,13*u),0,span,d->detail),x+pad,y+57*u,span,24*u,1,UM_SOFT,0,!flat,d->detail);
}

static void wbc_difficulty(int x, int y, float u, const struct WbDifficulty *d)
{
    const int w = (int)(WBM_PL_IW*u), cap = max(8,(int)(16*u));
    const TbPixel bright = world_window_ink(WwI_Bright);
    const TbPixel tone[] = {world_window_ink(WwI_Green),colours[10][13][4],colours[15][12][3],
        colours[15][7][1],colours[14][2][1]};
    /* Never squeeze the original eight-pixel font below its native size. */
    const char *label = world_window_plain_width(world_text("Your difficulty"),cap) <= w/2 ? world_text("Your difficulty") : world_text("Difficulty");
    world_window_plain(x,y,w/2,cap,0,bright,label);
    if (d->mark >= 0)
        world_window_plain(x+w/2,y,w/2,cap,2,tone[d->mark/20],world_text(wb_danger[d->mark/20]));
    const int mid = y+(int)(36*u);
    for (int k=0; k<5; ++k)
        LbDrawBox(x+k*w/5,mid-(int)(6*u),w/5-max(1,(int)(2*u)),max(2,(int)(12*u)),
            d->mark < 0 ? world_window_ink(WwI_Rule) : tone[k]);
    if (d->mark >= 0)
    {
        const int px = x+(2*d->mark+1)*w/200;
        for (int i=-8; i<=8; ++i)
        {
            const int half = (int)((8-abs(i))*u);
            LbDrawBox(px-half,mid+(int)(i*1.5f*u),2*half+1,max(1,(int)ceilf(1.5f*u)),bright);
        }
    }
    const int font = max(8,(int)(14*u));
    const char *detail = world_window_plain_width(d->detail,font) <= w ? d->detail : d->compact;
    world_window_plain(x,y+(int)(57*u),w,font,1,bright,detail);
}
