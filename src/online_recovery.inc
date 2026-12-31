/** @file online_recovery.inc
 * Display and user-initiated export of a single Online recovery code.
 * The native dialog may finish off-thread, even after leaving Online.
 */
static void SDLCALL ol_selected(void *unused, const char *const *files, int filter)
{
    ol_export.path = files && *files ? SDL_strdup(*files) : NULL;
    SDL_SetAtomicInt(&ol_export.state,files && (!*files || ol_export.path) ? PickReady : PickError);
}

static void ol_save_dialog(void)
{
    static const SDL_DialogFileFilter formats[] = {{"TXT","txt"}};
    ol_export.abandoned = false;
    SDL_SetAtomicInt(&ol_export.state,PickBusy);
    if (online_loopback() && getenv("KFX_ONLINE_TEST") && getenv("KFX_WORLD_MENU")) {
        char path[DISKPATH_SIZE];
        save_folder_file("recovery-test.txt",path,sizeof(path));
        const char *files[] = {path,NULL};
        ol_selected(NULL,files,0);
        return;
    }
    SDL_ShowSaveFileDialog(ol_selected,NULL,SDL_GetKeyboardFocus(),formats,1,"Endless-Keeper-Recovery.txt");
}

static void ol_save_poll(void)
{
    const int state = SDL_GetAtomicInt(&ol_export.state);
    if (state < PickReady) return;
    if (!ol_export.abandoned && ol.page == OlIssued && (ol_export.path || state == PickError)) {
        char code[40], text[1536];
        online_format_code(online.recovery.code,code);
        const int n = snprintf(text,sizeof(text),"Endless Keeper\r\n%s\r\n%s\r\n\r\n%s\r\n%s\r\n\r\n%s\r\n%s %s\r\n",
            world_text("Username"),online.recovery.name,world_text("One-use recovery code"),code,
            world_text("Anyone with this code can reset your password."),
            world_text("If you lose both your password and this code,"),
            world_text("you cannot recover your account."));
        ol.saved = ol_export.path && n > 0 && (size_t)n < sizeof(text) && online_save_recovery(ol_export.path,text);
        online_wipe(code,sizeof(code));
        online_wipe(text,sizeof(text));
        if (!ol.saved) SDL_strlcpy(online.error,"savecode",sizeof(online.error));
        ++pp.serial;
    }
    SDL_free(ol_export.path);
    ol_export.path = NULL;
    SDL_SetAtomicInt(&ol_export.state,PickIdle);
}

static void ol_issued(struct UiCanvas *c)
{
    const float x = -PrSidebar, w = OlFormWidth;
    char code[40];
    online_format_code(online.recovery.code,code);
    pp_text(c,x+34,98,w-68,37,1,21,CgI_Hot,online.recovery.name);
    const struct GmR box = pp_rect(ObSelectCode,x+42,142,431,53);
    const TbBool hot = pp.hot == ObSelectCode;
    if (c) {
        const float u = pp.u;
        const UiColour ink = ol.selected ? UIC(148,58,16,255) : UIC(15,8,4,215);
        ui_fill_rrect(c,42*u,142*u,473*u,195*u,6*u,ink,ink,false);
        ui_stroke_rrect(c,42*u,142*u,473*u,195*u,6*u,fmaxf(1,u),ol.selected || hot ? UM_GOLD_HI : UM_DIM);
    } else {
        LbDrawBox(box.x0,box.y0,box.x1-box.x0,box.y1-box.y0,cg_ink(ol.selected || hot ? CgI_Gold : CgI_Dim));
        LbDrawBox(box.x0+2,box.y0+2,box.x1-box.x0-4,box.y1-box.y0-4,
            ol.selected ? cg_rgb(128,46,12) : cg_rgb(10,5,2));
    }
    pp_text(c,x+51,142,413,53,1,21,c && !ol.selected ? CgI_Bright : CgI_Hot,code);
    pp_button(c,ObCopy,x+485,142,155,53,world_text(ol.copied ? "Copied" : "Copy"),false);
    online_wipe(code,sizeof(code));
    if (ol.copy_menu) {
        char label[128];
        snprintf(label,sizeof(label),"%s     Ctrl+C",world_text("Copy"));
        pp_button(c,ObMenuCopy,x+fminf(ol.copy_x,w-244),198,210,44,label,false);
    } else {
        pp_text(c,x+30,205,w-60,35,1,17,c ? CgI_Bright : CgI_Hot,world_text("Anyone with this code can reset your password."));
    }
    pp_text(c,x+30,244,w-60,32,1,18,CgI_Gold,world_text("If you lose both your password and this code,"));
    pp_text(c,x+30,274,w-60,32,1,18,CgI_Gold,world_text("you cannot recover your account."));
    const char *notice = *online.error ? ol_notice() : ol.saved ? world_text("Recovery file saved") :
        world_text("Save this code now. It is only shown once.");
    pp_text(c,x+30,316,w-60,34,1,17,*online.error ? CgI_Ember : CgI_Hot,notice);
    pp_button(c,ObSave,x+42,369,350,48,world_text("Save recovery file"),!ol.saved);
    pp_button(c,ObDone,x+404,369,236,48,world_text("Done"),ol.saved);
}

static void ol_recovery_prompt(struct UiCanvas *c)
{
    const float x = -PrSidebar, w = OlFormWidth;
    const TbBool lookup = ol.page == OlLookup;
    pp_text(c,x+36,107,w-72,42,1,19,CgI_Gold,world_text(lookup ?
        "Enter your code to find your username." : "A new code invalidates the old one."));
    if (lookup) ol_field(c,ObCode,x+52,170,w-104,"Recovery code",ol.code);
    else {
        pp_text(c,x+42,170,154,44,0,18,CgI_Gold,world_text("Password"));
        ol_field(c,ObPassword,x+206,170,434,"Password",ol.password);
    }
    pp_text(c,x+36,243,w-72,38,1,17,*online.error ? CgI_Ember : CgI_Dim,
        online_busy() ? world_text("Loading...") : ol_notice());
    pp_button(c,PrBack,x+42,313,215,48,world_text("Back"),false);
    pp_button(c,ObSubmit,x+270,313,370,48,world_text(lookup ? "Continue" : "Create new code"),true);
}
