/* Standalone portrait test. Run with SDL_image's test/ folder as argv[1]. */
#include "../../src/player_portrait.c"
#include "../../src/player_card.c"
#include <assert.h>
#include <unistd.h>

static const struct Career empty = {.id=123, .created=1705320000};
const struct Career *profile_read(void) { return &empty; }
void profile_add_totals(struct ProfileTotals *t, const struct CareerEntry *e) { assert(0); }

static void check_card(const struct Portrait *gif)
{
    const struct PlayerCard *local = player_card_local();
    assert(local && local->id == 123 && local->date/100 == 202401 && local->frames == 6);
    assert(local->side == 64 && player_card_size(local) <= sizeof(*local));
    const size_t len = player_card_size(local);
    uint8_t unaligned[sizeof(*local)+1], pixels[64*64*4], original[sizeof(pixels)];
    memcpy(unaligned+1,local,len);
    struct PlayerCard remote;
    assert(player_card_receive(&remote,unaligned+1,len,7) && remote.slot == 7);
    for (int i = 0; i < remote.frames; ++i) {
        assert(remote.duration[i] == portrait_frame_delay(gif,i));
        player_card_pixels(&remote,i,pixels);
        portrait_pixels(gif,i,original,64);
        for (int j = 0; j < 64*64; ++j) {
            int dx=2*(j%64)-63, dy=2*(j/64)-63;
            if (dx*dx+dy*dy > 64*64) assert(!remote.pixels[i*64*64+j]);
            else if (original[4*j+3] == 255) {
                assert(pixels[4*j+3] == 255);
                for (int k=0; k<3; ++k) assert(abs(pixels[4*j+k]-original[4*j+k]) <= 8);
            }
        }
    }
    const unsigned stamp = player_card_stamp();
    assert(!player_card_receive(&remote,local,len-1,4));
    assert(!player_card_receive(&remote,local,len+1,4));
    assert(!player_card_receive(&remote,local,0,4));
    struct PlayerCard bad = *local;
    bad.duration[1] = 0;
    assert(!player_card_receive(&remote,&bad,len,4));
    bad = *local;
    bad.frames = 0;
    assert(!player_card_receive(&remote,&bad,len,4));
    bad = *local;
    bad.date = 20251301;
    assert(!player_card_receive(&remote,&bad,len,4));
    bad = *local;
    bad.matches.pending = 1;
    assert(!player_card_receive(&remote,&bad,len,4));
    assert(player_card_stamp() == stamp && remote.slot == 7);
    player_card_changed();
    assert(player_card_stamp() != stamp);
}

static char folder[] = "/tmp/portraits-XXXXXX";
const char *save_folder_file(const char *name, char *buf, size_t size)
{
    snprintf(buf,size,"%s/%s",folder,name);
    return buf;
}
GameTurn get_gameturn(void) { return 0; }
int LbWarnLog(const char *format,...) { return 0; }
struct TbSpriteSheet *load_spritesheet(const char *data,const char *index) { return NULL; }
const struct TbSprite *get_sprite(const struct TbSpriteSheet *sheet,long index) { return NULL; }
void free_spritesheet(struct TbSpriteSheet **sheet) {}
void ui_sprite_rgba(const struct TbSprite *spr,const unsigned char *pal,unsigned char *out) {}

static struct Portrait *fixture(const char *base,const char *name,const char *alias)
{
    char src[512], dest[512];
    snprintf(src,sizeof(src),"%s/%s",base,name);
    snprintf(dest,sizeof(dest),"%s/%s",folder,alias);
    size_t size;
    void *data = SDL_LoadFile(src,&size);
    assert(data && SDL_SaveFile(dest,data,size));
    SDL_free(data);
    struct Portrait *p = portrait_open(dest);
    assert(!unlink(dest)); /* A stored portrait must survive loss of the source. */
    return p;
}

int main(int argc,char **argv)
{
    assert(argc == 2 && mkdtemp(folder));
    const char *base = argv[1];
    assert(!fixture(base,"sample.jpg","fake.png"));
    assert(!fixture(base,"sample.png","bad.bmp"));
    assert(!fixture(base,"sample.png","noextension"));
    const char *names[] = {"test.jpg","test.JPEG","test.Png"};
    uint8_t a[64*64*4], b[sizeof(a)];
    for (int i = 0; i < 3; ++i) {
        struct Portrait *p = fixture(base,i == 2 ? "sample.png" : "sample.jpg",names[i]);
        assert(p && portrait_index(p) == -1 && portrait_frame(p) == 0);
        portrait_pixels(p,0,a,64);
        struct PortraitCrop *crop = portrait_crop(p);
        crop->mirror = 1;
        portrait_pixels(p,0,b,64);
        assert(memcmp(a,b,sizeof(a)));
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x)
                assert(!memcmp(a+4*(64*y+x),b+4*(64*y+63-x),4));
        crop->mirror = 0;
        crop->turns = 1;
        portrait_pixels(p,0,b,64);
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x)
                assert(!memcmp(a+4*(64*y+x),b+4*(64*x+63-y),4));
        crop->zoom = 8;
        crop->x = crop->y = 10;
        portrait_clamp(p);
        assert(crop->zoom == 5 && fminf(crop->x,crop->y) == 2);
        portrait_release(p);
    }

    struct Portrait *gif = fixture(base,"rgbrgb.gif","test.GIF");
    assert(gif && gif->gif && gif->gif->count == 6 && gif->period > 0);
    *portrait_crop(gif) = (struct PortraitCrop){.zoom=2,.x=.2f,.turns=3,.mirror=1};
    portrait_pixels(gif,0,a,64);
    portrait_pixels(gif,1,b,64);
    assert(memcmp(a,b,sizeof(a)));
    assert(portrait_apply(gif));
    portrait_release(current);
    current = NULL;
    const struct Portrait *saved = portrait_current();
    assert(saved && saved->gif && saved->gif->count == 6 && saved->file->crop.turns == 3);
    struct Portrait *draft = portrait_copy_current();
    assert(draft && portrait_crop(draft)->zoom == 2 && portrait_crop(draft)->mirror);
    portrait_crop(draft)->zoom = 4;
    portrait_release(draft);
    assert(saved->file->crop.zoom == 2);
    portrait_pixels(saved,0,b,64);
    assert(!memcmp(a,b,sizeof(a)));

    check_card(saved);
    char path[512];
    save_folder_file(FACE_FILE,path,sizeof(path));
    struct PortraitFile *f = current->file;
    f->crop.zoom = 3;
    assert(SDL_SaveFile(path,f,sizeof(*f)+f->bytes) && !load_portrait());
    f->data[6] = f->data[7] = 255;
    assert(!check_image(f)); /* huge logical screen */
    f->bytes = 18;
    assert(!check_image(f));
    portrait_release(current);
    assert(!unlink(path) && !rmdir(folder));
    puts("Player portraits passed");
    return 0;
}
