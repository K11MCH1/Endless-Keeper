/* Game Menu draft. Applying the nine values is one authenticated
 * command. The client's copy is never a source of world state. */
static struct {
    int selection[ASSIST_PANEL_FIELDS], mode;
    char task[80], forecast[80], advice[104];
    TbBool ready, dirty, saving;
} gm_plan;

static const char *gm_assist_text(const struct GmOpt *o)
{
    switch (o->special)
    {
    case GmX_AssistTask: return gm_plan.task;
    case GmX_AssistWindow: return gm_plan.forecast;
    case GmX_AssistAdvice: return gm_plan.advice;
    case GmX_AssistApply: return gm_plan.saving ? "Saving..." : gm_plan.dirty ? "Apply changes" :
        gm_plan.ready ? "Refresh status" : "Retry connection";
    default: return o->label;
    }
}

TbBool world_game_menu_assist_notice(const char *text)
{
    if (!text || strncmp(text,ASSIST_PANEL_MARK,3)) return false;
    if ((gm.page!=GmP_Assist && gm.page!=GmP_Menu) || (gm_plan.dirty && !gm_plan.saving)) return true;
    const char *bits=text+3;
    if (strlen(bits)<=ASSIST_PANEL_FIELDS+1) return true;
    for (int i=0;i<=ASSIST_PANEL_FIELDS;++i)
        if (bits[i]<'0' || bits[i]>(i<ASSIST_PANEL_FIELDS-1 ? '3' : '4')) return true;
    const char *task=bits+ASSIST_PANEL_FIELDS+1;
    const char *window=strchr(task,'|');
    const char *advice=window ? strchr(window+1,'|') : NULL;
    if (!advice || window-task>=(int)sizeof(gm_plan.task) || advice-window>(int)sizeof(gm_plan.forecast)) return true;
    for (int i=0;i<ASSIST_PANEL_FIELDS;++i)
        gm_plan.selection[i]=bits[i]-'0';
    gm_plan.mode=bits[ASSIST_PANEL_FIELDS]-'1';
    snprintf(gm_plan.task,sizeof(gm_plan.task),"%.*s",(int)(window-task),task);
    snprintf(gm_plan.forecast,sizeof(gm_plan.forecast),"%.*s",(int)(advice-window-1),window+1);
    snprintf(gm_plan.advice,sizeof(gm_plan.advice),"%s",advice+1);
    if (gm_plan.saving) snprintf(gm_plan.advice,sizeof(gm_plan.advice),"Saved. These permissions follow your Keeper.");
    gm_plan.ready=true;
    gm_plan.dirty=gm_plan.saving=false;
    if (getenv("KFX_GAME_MENU"))
        SYNCLOG("Game Menu test: assist choices %.*s, mode %d, %s",ASSIST_PANEL_FIELDS,bits,gm_plan.mode,gm_plan.task);
    return true;
}

static void gm_assist_exchange(TbBool apply)
{
    if ((gm.page!=GmP_Assist && (apply || gm.page!=GmP_Menu)) || !gm_in_game() ||
        !world_mode_active() || gm_assist_off()) return;
    char edit[ASSIST_PANEL_FIELDS+1]={0};
    if (apply && gm_plan.ready && gm_plan.dirty)
    {
        for (int i=0;i<ASSIST_PANEL_FIELDS;++i)
            edit[i]='0'+gm_plan.selection[i];
    }
    memset(&gm_plan,0,sizeof(gm_plan));
    gm_plan.mode=-1;
    gm_plan.saving=edit[0]!=0;
    snprintf(gm_plan.task,sizeof(gm_plan.task),"%s",gm_plan.saving ? "Saving permissions..." : "Requesting Keeper status...");
    /* mp: client */
    if (netstate_is_client())
    {
        char command[48];
        snprintf(command,sizeof(command),"%cassist panel %s",cmd_char,edit);
        send_network_chat_message(netstate.my_id,command);
    }
    else
    {
        char result[288];
        if (world_assist_panel(my_player_number,edit,result,sizeof(result)))
            world_game_menu_assist_notice(result);
    }
}
