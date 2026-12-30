/* One focused field. Clipboard actions and the touch menu share the same
 * bounds, filtering and selection. Never copy a password to the clipboard. */
static struct {
    char *field;
    /* Only the active chat draft has history, cleared by LbStopTextInput. */
    char history[16][PLAYER_MP_MESSAGE_LEN], draft[PLAYER_MP_MESSAGE_LEN];
    unsigned undo, next;
    TbBool chat, touch_menu;
    TbBool all, menu, secret, wait_release, holding;
    int x, y, w, row, tx, ty;
    uint32_t since;
} edit;
static struct UmHost edit_menu;
static int context_x, context_y, context_bottom;
TbBool ui_edit_menu_open(void) { return edit.menu; }
void ui_edit_context_at(int x, int y, int bottom)
{
    context_x = x;
    context_y = y;
    context_bottom = bottom;
}

TbBool ui_edit_all_selected(void) { return edit.all; }

void ui_edit_end(void)
{
    memset(&edit,0,sizeof(edit));
}

static int edit_rows(void) { return edit.chat ? 5 : 4; }

static int edit_hover(void)
{
    int x=GetMouseX()-edit.x, y=GetMouseY()-edit.y;
    return x>=0 && x<edit.w && y>=0 && y<edit_rows()*edit.row ? y/edit.row : -1;
}

void ui_edit_draw(void)
{
    if (!edit.menu || !LbIsTextInputActive()) return;
    /* The Android keyboard can finish sliding in after the long press. */
    if (edit.chat || edit.touch_menu) {
        const int bottom = max(1,MyScreenHeight-chat_keyboard_height(true));
        edit.row = min(edit.row,max(1,bottom/edit_rows()));
        edit.y = max(0,min(edit.y,bottom-edit_rows()*edit.row));
    }
    int hover=edit_hover();
    char key[32];
    snprintf(key,sizeof(key),"%d/%d/%d/%d/%d/%d",hover,edit.secret,edit.all,edit.chat,edit.undo,(int)install_info.lang_id);
    edit_menu.name="editmenu";
    edit_menu.slot=UmSl_Edit;
    if (um_host_begin(&edit_menu,edit.w,edit_rows()*edit.row,key))
    {
        struct UiCanvas *c=&edit_menu.canvas;
        float u=edit.row/38.0f;
        ui_fill_rrect(c,0,0,c->w,c->h,8*u,UIC(51,35,27,255),UIC(20,14,13,255),false);
        ui_stroke_rrect(c,0,0,c->w,c->h,8*u,u,UM_GOLD_HI);
        static const char *const names[]={"Select all","Copy","Cut","Paste","Undo"};
        static const char *const keys[]={"Ctrl+A","Ctrl+C","Ctrl+X","Ctrl+V","Ctrl+Z"};
        for (int i=0;i<edit_rows();i++)
        {
            float y=i*edit.row;
            TbBool off=(edit.secret && (i==1 || i==2)) || (i==4 && !edit.undo);
            if (hover==i && !off) ui_fill_rrect(c,3*u,y+2*u,c->w-3*u,y+edit.row-2*u,5*u,
                UIC(162,58,22,255),UIC(99,32,17,255),false);
            const char *label=world_text(names[i]);
            const float width=c->w-24*u;
            float room=width;
#ifndef KFX_ANDROID
            room-=ui_text_width(UiF_Body,14*u,0,keys[i])+8*u;
#endif
            ui_text_box(c,UiF_Body,ui_text_fit(UiF_Body,17*u,0,room,label),12*u,y,width,edit.row,0,off?UM_DIM:UM_BRIGHT,0,false,label);
#ifndef KFX_ANDROID
            ui_text_box(c,UiF_Body,14*u,12*u,y,c->w-24*u,edit.row,2,off?UM_DIM:UM_GOLD_HI,0,false,keys[i]);
#endif
        }
        um_host_painted(&edit_menu,LbTimerClock());
    }
    um_host_show(&edit_menu,edit.x,edit.y);
}

static void edit_insert(char *buf,size_t cap,int flags,const char *src)
{
    size_t len=strlen(buf), at=len;
    if ((flags&EditButton) && !edit.all)
        at=min(len,(size_t)LbLocTextPosToLength(buf,input_field_pos));
    while (src && *src)
    {
        Uint32 ch=SDL_StepUTF8(&src,NULL);
        if (ch<32 || ch==127 || ch==0xfffd || ((flags&EditNumber) && (ch<'0' || ch>'9'))) continue;
        char utf8[5];
        size_t n=SDL_UCS4ToUTF8(ch,utf8)-utf8;
        if (edit.all || ((flags&EditNumber) && len==1 && buf[0]=='0'))
        {
            if (n>=cap) continue;
            edit.all=false;
            buf[0]=0;
            len=at=0;
        }
        if (len+n>=cap) break;
        memmove(buf+at+n,buf+at,len-at+1);
        memcpy(buf+at,utf8,n);
        len+=n;
        at+=n;
        if ((flags&EditChat) && chat_box_draws_typing() && !chat_box_typed_fits(buf))
        {
            buf[len-n]=0; /* chat only appends complete UTF-8 characters */
            break;
        }
    }
    if (flags&EditButton)
    {
        char saved=buf[at];
        buf[at]=0;
        input_field_pos=LbLocTextStringLength(buf);
        buf[at]=saved;
    }
}

static void edit_consume(void)
{
    char junk[64];
    LbGetTextInput(junk,sizeof(junk));
    if (lbInkey!=KC_UNASSIGNED) clear_key_pressed(lbInkey);
    lbInkey=KC_UNASSIGNED;
}

TbBool ui_edit_input(char *buf,size_t cap,int flags)
{
    if (edit.field!=buf)
    {
        ui_edit_end();
        edit.field=buf;
        edit.chat=(flags&EditChat)!=0;
        if (edit.chat) snprintf(edit.draft,sizeof(edit.draft),"%s",buf);
    }
    if (edit.chat && strcmp(edit.draft,buf))
    {
        /* Also record typing, backspace, recall and completion from front_input. */
        memcpy(edit.history[edit.next],edit.draft,sizeof(edit.draft));
        edit.next=(edit.next+1)%16;
        if (edit.undo<16) ++edit.undo;
        snprintf(edit.draft,sizeof(edit.draft),"%s",buf);
    }
    edit.secret=(flags&EditSecret)!=0;
    TbBool show=right_button_clicked || context_bottom;
#ifdef KFX_ANDROID
    if (!lbDisplay.MLeftButton) edit.holding=false;
    else if (left_button_clicked && !edit.menu)
    {
        edit.tx=GetMouseX(); edit.ty=GetMouseY();
        edit.since=LbTimerClock(); edit.holding=true;
    }
    if (edit.holding && (abs(GetMouseX()-edit.tx)>14 || abs(GetMouseY()-edit.ty)>14)) edit.holding=false;
    if (edit.holding && (uint32_t)LbTimerClock()-edit.since>480)
    {
        edit.holding=false;
        show=true;
        edit.wait_release=true;
    }
#endif
    if (show)
    {
        right_button_clicked=right_button_released=0;
        edit.menu=true;
        edit.touch_menu = context_bottom > 0;
        edit.row=max(26,min(66,MyScreenHeight/19));
        edit.w=min(MyScreenWidth,edit.row*5);
        const int bottom = context_bottom ? context_bottom : MyScreenHeight;
        edit.row = min(edit.row,max(1,bottom/edit_rows()));
        edit.x=max(0,min(context_bottom ? context_x : GetMouseX(),MyScreenWidth-edit.w));
        edit.y=max(0,min(context_bottom ? context_y : GetMouseY(),bottom-edit_rows()*edit.row));
        context_bottom=0;
        return true;
    }
    int action=-1;
    if (edit.menu)
    {
        right_button_released=0;
        if (lbKeyOn[KC_ESCAPE]) { clear_key_pressed(KC_ESCAPE); edit.menu=false; }
        if (!lbDisplay.MLeftButton && (left_button_released || edit.wait_release))
        {
            if (!edit.wait_release) { action=edit_hover(); edit.menu=false; }
            edit.wait_release=false;
        }
        left_button_clicked=left_button_released=0;
        if (action<0) { edit_consume(); return true; }
    }
    if ((key_modifiers&KMod_CONTROL) || lbKeyOn[KC_LCONTROL] || lbKeyOn[KC_RCONTROL])
    {
        static const TbKeyCode keys[]={KC_A,KC_C,KC_X,KC_V,KC_Z};
        for (int i=0;i<edit_rows();i++) if (lbInkey==keys[i] || lbKeyOn[keys[i]])
        {
            action=i;
            clear_key_pressed(keys[i]);
            break;
        }
    }
    if (action>=0)
    {
        edit_consume();
        if (action==0) edit.all=buf[0]!=0;
        if ((action==1 || action==2) && !edit.secret && *buf && SDL_SetClipboardText(buf) && action==2)
        {
            buf[0]=0; edit.all=false;
            if (flags&EditButton) input_field_pos=0;
        }
        if (action==4 && edit.chat && edit.undo)
        {
            --edit.undo;
            edit.next=(edit.next+15)%16;
            memcpy(edit.draft,edit.history[edit.next],sizeof(edit.draft));
            snprintf(buf,cap,"%s",edit.draft);
            edit.all=false;
        }
        if (action==3)
        {
            char *text=SDL_GetClipboardText();
            edit_insert(buf,cap,flags,text);
            SDL_free(text);
        }
        return true;
    }
    if (edit.all)
    {
        if (lbInkey==KC_BACK || lbInkey==KC_DELETE)
        {
            buf[0]=0; edit.all=false;
            if (flags&EditButton) input_field_pos=0;
            edit_consume();
            return true;
        }
        if (left_button_clicked || lbInkey==KC_HOME || lbInkey==KC_END || lbInkey==KC_LEFT || lbInkey==KC_RIGHT)
            edit.all=false;
        else
        {
            char text[256];
            if (LbGetTextInput(text,sizeof(text))>0)
            {
                edit_insert(buf,cap,flags,text);
                edit_consume();
                return true;
            }
        }
    }
    return false;
}

void ui_edit_number(char *buf,size_t digits)
{
    char text[128];
    if (LbGetTextInput(text,sizeof(text))>0)
        edit_insert(buf,digits+1,EditNumber,text);
    else if (lbInkey==KC_BACK || lbInkey==KC_DELETE)
    {
        size_t n=strlen(buf);
        if (n) buf[n-1]=0;
    }
    else if (lbInkey!=KC_UNASSIGNED)
    {
        static const TbKeyCode pad[]={KC_NUMPAD0,KC_NUMPAD1,KC_NUMPAD2,KC_NUMPAD3,KC_NUMPAD4,
                                     KC_NUMPAD5,KC_NUMPAD6,KC_NUMPAD7,KC_NUMPAD8,KC_NUMPAD9};
        for (int i=0;i<10;i++)
            if (lbInkey==pad[i] || lbInkey==(i ? KC_1+i-1 : KC_0))
            {
                char digit[2]={(char)('0'+i),0};
                edit_insert(buf,digits+1,EditNumber,digit);
                break;
            }
    }
    edit_consume();
}

/* Rule-test client only. The dummy driver has an in-memory clipboard.
 * Refuse to exercise clipboard mutations on a desktop or phone. */
TbBool ui_edit_test(void)
{
    const char *driver=SDL_GetCurrentVideoDriver();
    if (!driver || strcmp(driver,"dummy") || input_button || LbIsTextInputActive()) return false;
    char seed[32]="357",number[4]="12";
    LbStartTextInput();
    keyboardControl(KActn_KEYDOWN,KC_C,KMod_CONTROL,0);
    ui_edit_input(seed,sizeof(seed),EditText);
    keyboardControl(KActn_KEYUP,KC_C,KMod_NONE,0);
    keyboardControl(KActn_KEYDOWN,KC_X,KMod_CONTROL,0);
    ui_edit_input(seed,sizeof(seed),EditText);
    keyboardControl(KActn_KEYUP,KC_X,KMod_NONE,0);
    TbBool ok=!seed[0] && SDL_HasClipboardText();
    keyboardControl(KActn_KEYDOWN,KC_V,KMod_CONTROL,0);
    ui_edit_input(seed,sizeof(seed),EditText);
    keyboardControl(KActn_KEYUP,KC_V,KMod_NONE,0);
    ok=ok && !strcmp(seed,"357");
    LbStartNumberInput();
    keyboardControl(KActn_KEYDOWN,KC_A,KMod_CONTROL,0);
    ui_edit_input(number,sizeof(number),EditNumber);
    keyboardControl(KActn_KEYUP,KC_A,KMod_NONE,0);
    right_button_clicked=1;
    ui_edit_input(number,sizeof(number),EditNumber);
    ok=ok && edit.menu && edit.all && LbIsTextInputActive();
    SDL_SetClipboardText("4q5678");
    edit.x=GetMouseX();
    edit.y=GetMouseY()-3*edit.row;
    left_button_released=1;
    ui_edit_input(number,sizeof(number),EditNumber);
    ok=ok && !edit.menu && !strcmp(number,"456");
    LbStopTextInput();
    return ok;
}

/* Exercise the game chat handler with the dummy driver's private clipboard. */
static void edit_chat_control(TbKeyCode key)
{
    keyboardControl(KActn_KEYDOWN,key,KMod_CONTROL,0);
    get_players_message_inputs();
    keyboardControl(KActn_KEYUP,key,KMod_NONE,0);
}

TbBool ui_chat_edit_test(void)
{
    const char *driver=SDL_GetCurrentVideoDriver();
    if (!driver || strcmp(driver,"dummy") || input_button || LbIsTextInputActive()) return false;
    struct UserState *us=get_local_user_state();
    char *msg=local_state.mp_message_text;
    us->init_flags|=UsrIF_NewMPMessage;
    LbStartTextInput();
    snprintf(msg,PLAYER_MP_MESSAGE_LEN,"Hello");
    edit_chat_control(KC_A);
    TbBool ok=edit.all;
    edit_chat_control(KC_C);
    char *copied=SDL_GetClipboardText();
    ok=ok && copied && !strcmp(copied,"Hello");
    SDL_free(copied);
    edit_chat_control(KC_X);
    ok=ok && !*msg;
    edit_chat_control(KC_V);
    ok=ok && !strcmp(msg,"Hello");
    edit_chat_control(KC_Z);
    ok=ok && !*msg;
    right_button_clicked=1;
    get_players_message_inputs();
    ok=ok && edit.menu && edit_rows()==5;
    edit.x=GetMouseX();
    edit.y=GetMouseY()-4*edit.row;
    left_button_released=1;
    get_players_message_inputs();
    ok=ok && !edit.menu && !strcmp(msg,"Hello");
    const int action=get_local_packet()->action;
    SYNCLOG("Chat edit test: clipboard and context %d",ok);
    keyboardControl(KActn_KEYDOWN,KC_M,KMod_NONE,0);
    keyboardControl(KActn_KEYDOWN,KC_T,KMod_NONE,0);
    input();
    keyboardControl(KActn_KEYUP,KC_T,KMod_NONE,0);
    ok=ok && !lbKeyOn[KC_M] && get_local_packet()->action==action && get_local_view_type()==PVT_DungeonTop;
    keyboardControl(KActn_KEYUP,KC_M,KMod_NONE,0);
    us->init_flags&=~UsrIF_NewMPMessage;
    *msg=0;
    LbStopTextInput();
    return ok && !edit.field && !edit.all && !edit.undo;
}
