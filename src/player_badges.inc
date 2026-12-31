/** Animated player portraits for the lobby, Social and match report.
 * Keep the strip on its own cached surface so GIFs don't repaint the table. */
static struct UmHost badge_host = {.name="profile_badges",.slot=UmSl_GameMenuTip,.gen=0x68000000};

static void badge_face(struct UiCanvas *c, const struct PlayerCard *card, int frame,
                       float x, float y, float size, TbBool hot)
{
    static uint8_t pixels[CardSide*CardSide*4];
    const int side = max(1,(int)size);
    const float r = side*.5f;
    player_card_pixels(card,frame,pixels);
    ui_fill_rrect(c,x,y,x+side,y+side,r,UIC(88,37,12,255),UIC(25,9,2,255),false);
    ui_image(c,(int)x,(int)y,side,side,pixels,card->side,card->side,r);
    ui_stroke_rrect(c,x,y,x+side,y+side,r,fmaxf(hot ? 2 : 1,side*.019f),hot ? UM_GOLD_HI : UM_GOLD);
}

int profile_badge_hit(const struct ProfileBadge *list, int count, int x, int y)
{
    for (int i = 0; i < count; ++i) {
        const float r = list[i].side*.5f, dx = x-list[i].x-r, dy = y-list[i].y-r;
        if (dx*dx+dy*dy <= r*r) return list[i].key;
    }
    return -1;
}

void profile_badges_draw(const struct ProfileBadge *list, int count)
{
    if (!count) return;
    const int hot = profile_badge_hit(list,count,GetMouseX(),GetMouseY());
    int x = MyScreenWidth, y = MyScreenHeight, right = 0, bottom = 0;
    uint32_t hash = player_card_stamp();
    for (int i = 0; i < count; ++i) {
        const struct ProfileBadge *b = &list[i];
        x = min(x,(int)b->x);
        y = min(y,(int)b->y);
        right = max(right,(int)ceilf(b->x+b->side));
        bottom = max(bottom,(int)ceilf(b->y+b->side));
        hash = hash*16777619u ^ um_hash("%d %d %d %d %u %d",b->key,(int)b->x,(int)b->y,
            (int)b->side,b->card->id,player_card_frame(b->card));
    }
    char key[48];
    snprintf(key,sizeof(key),"%u %d %d",hash,hot,count);
    if (um_host_begin(&badge_host,right-x,bottom-y,key)) {
        for (int i = 0; i < count; ++i) {
            const struct ProfileBadge *b = &list[i];
            badge_face(&badge_host.canvas,b->card,player_card_frame(b->card),b->x-x,b->y-y,b->side,hot == b->key);
        }
        um_host_painted(&badge_host,LbTimerClock());
    }
    um_host_show(&badge_host,x,y);
}
