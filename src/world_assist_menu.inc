/* Game Menu draft. Applying the nine values is one authenticated
 * command. The client's copy is never a source of world state. */
static struct {
    int selection[ASSIST_PANEL_FIELDS], mode;
    char task[80], forecast[80], advice[104];
    char task_text[512], forecast_text[512], advice_text[512];
    TbBool ready, dirty, saving;
} gm_plan;

/* The server sends short English plan fields to all clients. Expand only these
 * known reports at the receiving end. Never use a received line as a format.
 * Unknown reports (including those from another version) stay readable. */
static const char *const gm_reports[] = {
    "%s is waiting for the world to resume.",
    "%s window in %s min %s sec.",
    "%s on %s approaches. Nearest raiders %s slabs away.",
    "Last attack  /  %s battle losses, %s doors and %s traps lost.",
    "%s ready at home. %s gold reserved. %s",
    "%s  /  %s of %s deployed",
    "%s Army at half damage. Campaigns suspended.",
    "%s. %s already placed, including plans.",
    "Training Room. %s of %s fighters at their level cap.",
    "%s. %s Workshop orders waiting.",
    "%s is nearly full.",
    "Training Room. %s fighters have reached their cap.",
    "Heal. %s fighters are hurt.",
    "%s on the %s path.",
    "Future candidate %s #%s for durability and combat strength.",
    "%s #%s for durability and combat strength.",
    "%s for %s.",
};

/* Only use the local inventory when the displayed slot still describes
 * the same gem. A message can be older than the current inventory. */
static const char *gm_assist_gem(const char *number, const char *name, char *out, size_t n)
{
    const PlayerNumber me = my_player_number;
    if (me < 0 || me >= PLAYERS_MAX || strspn(number, "0123456789") != strlen(number))
        return name;
    const long slot = strtol(number, NULL, 10);
    if (slot < 1 || slot > WKS_SLOTS)
        return name;
    const struct WorldKeepsakeGem *gem = &game.world_keepsakes[me][slot - 1];
    char english[96];
    world_keepsake_name(gem, english, sizeof(english));
    if (!gem->id || strcmp(english, name))
        return name;
    world_keepsake_display_name(gem, out, n);
    return out;
}

static void gm_report_body(char *out, size_t n, const char *line)
{
    if (install_info.lang_id != Lang_English)
    {
        char v[4][WORLD_TEXT_FIELD] = {{0}};
        if (world_text_fields(line, "%s  /  %s  /  %s", v, 4))
        {
            char *direction = strrchr(v[2], ' ');
            char *distance = NULL;
            if (direction)
            {
                *direction++ = 0;
                char *space = strrchr(v[2], ' ');
                if (space && space[1] && strspn(space + 1, "0123456789") == strlen(space + 1))
                {
                    *space = 0;
                    distance = space + 1;
                }
                else
                    direction[-1] = ' ';
            }
            snprintf(out, n, "%s  /  %s  /  %s%s%s%s%s", world_text(v[0]), world_text(v[1]), world_text(v[2]),
                distance ? " " : "", distance ? distance : "", distance ? " " : "", distance ? world_text(direction) : "");
            return;
        }
        if (world_text_fields(line, "%s on %s approach. Nearest raiders %s slabs away.", v, 4))
        {
            snprintf(out, n, world_text("%s on %s approaches. Nearest raiders %s slabs away."),
                world_text(v[0]), v[1], v[2]);
            return;
        }
        if (world_text_fields(line, "%s for %s. %s% complete.", v, 4))
        {
            snprintf(out, n, world_text("%s for %s. %s%% complete."), world_progress_display_label(v[0]), world_text(v[1]), v[2]);
            return;
        }
        if (world_text_fields(line, "Gem %s (%s) suits %s #%s.", v, 4))
        {
            char gem[256];
            snprintf(out, n, world_text("Gem %s (%s) suits %s #%s."), v[0],
                gm_assist_gem(v[0], v[1], gem, sizeof(gem)), world_text(v[2]), v[3]);
            return;
        }
        for (size_t i = 0; i < sizeof(gm_reports) / sizeof(gm_reports[0]); ++i)
        {
            if (world_text_fields(line, gm_reports[i], v, 4))
            {
                snprintf(out, n, world_text(gm_reports[i]), world_progress_display_label(v[0]), world_text(v[1]), world_text(v[2]), v[3]);
                return;
            }
        }
    }
    snprintf(out, n, "%s", world_text(line));
}

static void gm_report_text(char *out, size_t n, const char *line)
{
    const char prefix[] = "Advice  /  ";
    if (install_info.lang_id != Lang_English && !strncmp(line, prefix, sizeof(prefix) - 1))
    {
        char body[512];
        gm_report_body(body, sizeof(body), line + sizeof(prefix) - 1);
        snprintf(out, n, "%s  /  %s", world_text("Advice"), body);
    }
    else
        gm_report_body(out, n, line);
}

const char *world_game_menu_assist_suggestion(const char *line, char *out, size_t n)
{
    const char prefix[] = "Assist suggests ";
    if (install_info.lang_id == Lang_English || strncmp(line, prefix, sizeof(prefix) - 1))
        return line;
    const char *start = line + sizeof(prefix) - 1;
    const char *end = strstr(start, "  (!assist ");
    if (!end || end == start || end - start >= 128)
        return line;
    const char *cmd = end + sizeof("  (!assist ") - 1;
    const size_t len = strspn(cmd, "abcdefghijklmnopqrstuvwxyz");
    if (!len || len >= 16 || strcmp(cmd + len, ")"))
        return line;
    char tip[128], body[512], key[16];
    memcpy(tip, start, end - start);
    tip[end - start] = 0;
    memcpy(key, cmd, len);
    key[len] = 0;
    gm_report_body(body, sizeof(body), tip);
    const int used = snprintf(out, n, world_text("Assist suggests %s  (!assist %s)"), body, key);
    return used >= 0 && (size_t)used < n ? out : line;
}

/* Keep command tokens and player input unchanged. Translate the area and
 * policy only in the human-readable replies, using the panel's own labels. */
static const char *gm_assist_command_label(const char *token)
{
    static const char *const keys[] = {"points", "champion", "guard", "library", "workshop", "gems", "books", "puzzles"};
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i)
        if (!strcmp(token, keys[i]))
            for (int j = 0; j < GM_OPTS; ++j)
                if (gm_opts[j].special == (int)GmX_AssistPoints + (int)i)
                    return world_text(gm_opts[j].label);
    for (size_t i = 0; i < sizeof(gm_permission) / sizeof(gm_permission[0]); ++i)
        if (gm_eq(token, gm_permission[i].value))
            return world_text(gm_permission[i].label);
    return NULL;
}

const char *world_game_menu_notice_text(const char *line, char *out, size_t n)
{
    if (!line || !*line || install_info.lang_id == Lang_English)
        return line;
    const char *suggestion = world_game_menu_assist_suggestion(line, out, n);
    if (suggestion != line)
        return suggestion;

    char v[4][WORLD_TEXT_FIELD] = {{0}};
    int used = -1;
    if (world_text_fields(line, "Computer Assist %s set to %s.", v, 4))
    {
        const char *area = gm_assist_command_label(v[0]), *policy = gm_assist_command_label(v[1]);
        if (area && policy)
            used = snprintf(out, n, world_text("Computer Assist %s set to %s."), area, policy);
    }
    else if (world_text_fields(line, "%s (%s) %s", v, 4) || world_text_fields(line, "%s (%s) ", v, 4))
    {
        const char *area = gm_assist_command_label(v[0]), *policy = gm_assist_command_label(v[1]);
        if (area && policy)
        {
            char tip[512];
            gm_report_body(tip, sizeof(tip), v[2]);
            used = snprintf(out, n, "%s (%s) %s", area, policy, tip);
        }
    }
    else if (world_text_fields(line, "Gem %s  %s (locked)", v, 4) || world_text_fields(line, "Gem %s  %s", v, 4))
    {
        char gem[256];
        used = snprintf(out, n, world_text("Gem %s  %s"), v[0], gm_assist_gem(v[0], v[1], gem, sizeof(gem)));
    }
    else if (world_text_fields(line, "Creature %s  %s level %s (locked)", v, 4) ||
             world_text_fields(line, "Creature %s  %s level %s", v, 4))
        used = snprintf(out, n, world_text("Creature %s  %s level %s"), v[0], world_text(v[1]), v[2]);
    else if (world_text_fields(line, "Search limit %s. %s routes. %s gold held for wages and emergencies.", v, 4) ||
             world_text_fields(line, "Search limit %s. %s route. %s gold held for wages and emergencies.", v, 4))
    {
        char distance[WORLD_TEXT_FIELD], count[1][WORLD_TEXT_FIELD];
        const char *range = world_text(v[0]);
        if (world_text_fields(v[0], "%s slabs", count, 1))
        {
            snprintf(distance, sizeof(distance), world_text("%s slabs"), count[0]);
            range = distance;
        }
        used = snprintf(out, n, world_text("Search limit %s. %s routes. %s gold held for wages and emergencies."),
            range, v[1], v[2]);
    }
    if (used < 0)
        return world_notice_display(line, out, n);
    if ((size_t)used >= n)
        return line;
    const char *suffix = " (locked)";
    if (strlen(line) >= strlen(suffix) && !strcmp(line + strlen(line) - strlen(suffix), suffix))
    {
        const char *locked = world_text(" (locked)");
        if (strlen(locked) >= n - used)
            return line;
        memcpy(out + used, locked, strlen(locked) + 1);
    }
    return out;
}

static const char *gm_assist_text(const struct GmOpt *o)
{
    switch (o->special)
    {
    case GmX_AssistTask: return gm_plan.task_text;
    case GmX_AssistWindow: return gm_plan.forecast_text;
    case GmX_AssistAdvice: return gm_plan.advice_text;
    case GmX_AssistApply: return world_text(gm_plan.saving ? "Saving..." : gm_plan.dirty ? "Apply changes" :
        gm_plan.ready ? "Refresh status" : "Retry connection");
    default: return world_text(o->label);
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
    gm_report_text(gm_plan.task_text, sizeof(gm_plan.task_text), gm_plan.task);
    gm_report_text(gm_plan.forecast_text, sizeof(gm_plan.forecast_text), gm_plan.forecast);
    gm_report_text(gm_plan.advice_text, sizeof(gm_plan.advice_text), gm_plan.advice);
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
    gm_report_text(gm_plan.task_text, sizeof(gm_plan.task_text), gm_plan.task);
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
