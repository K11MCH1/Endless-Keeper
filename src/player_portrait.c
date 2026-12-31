/** @file player_portrait.c
 * Keep the original image and a non-destructive crop together in the active
 * save directory. Only the rendered crop is used for multiplayer thumbnails.
 */
#include "pre_inc.h"
#include "player_portrait.h"
#include "config.h"
#include "bflib_sprite.h"
#include "ui_paint.h"
#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>
#ifdef KFX_ANDROID
#include <jni.h>
#endif
#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "post_inc.h"

#define FACE_FILE "player-portrait.dat"
#define FACE_MAGIC 0x31465045u /* EPF1 */
enum { MaxBytes = 16*1024*1024, MaxPixels = 16*1024*1024, MaxFrames = 512 };
enum ImageKind { Creature, Png, Jpeg, Gif };

struct PortraitFile {
    uint32_t magic, bytes;
    struct PortraitCrop crop;
    uint8_t kind, creature, reserved[2];
    uint32_t crc;
    uint8_t data[];
};
_Static_assert(sizeof(struct PortraitFile) == 32,"Portrait file version 1");
struct Portrait {
    struct PortraitFile *file;
    SDL_Surface *still;
    IMG_Animation *gif;
    int width, height;
    uint32_t period;
};
static struct Portrait *current;

/* The menu normally has only the small GUI sheet and a different palette.
 * Cache the actual QuerySymbol busts with their game palette in either mode. */
static struct Bust {
    int w, h;
    uint8_t *rgba;
} busts[PortraitCreatures];

static void load_busts(void)
{
    static TbBool loaded;
    if (loaded) return;
    loaded = true;
    uint8_t pal[768];
    SDL_IOStream *io = SDL_IOFromFile("data/palette.dat","rb");
    if (!io) return;
    size_t n = SDL_ReadIO(io,pal,sizeof(pal));
    SDL_CloseIO(io);
    if (n != sizeof(pal)) return;
    struct TbSpriteSheet *sheet = load_spritesheet("data/gui1-64.dat","data/gui1-64.tab");
    if (!sheet) return;
    for (int i = 0; i < PortraitCreatures; ++i) {
        /* The original 29 creature portraits are consecutive. Avatar is separate. */
        const struct TbSprite *s = get_sprite(sheet,i == 29 ? 214 : 145+i);
        if (!s || !s->SWidth || !s->SHeight) continue;
        struct Bust *b = &busts[i];
        b->w = s->SWidth;
        b->h = s->SHeight;
        b->rgba = calloc((size_t)b->w*b->h,4);
        if (b->rgba) ui_sprite_rgba(s,pal,b->rgba);
    }
    free_spritesheet(&sheet);
}

static uint32_t face_crc(const struct PortraitFile *file)
{
    return SDL_crc32(SDL_crc32(0,file,offsetof(struct PortraitFile,crc)),file->data,file->bytes);
}

void portrait_release(struct Portrait *p)
{
    if (!p) return;
    if (p->gif) IMG_FreeAnimation(p->gif);
    SDL_DestroySurface(p->still);
    free(p->file);
    free(p);
}

static struct PortraitFile *new_file(int kind, size_t bytes)
{
    if (bytes > MaxBytes) return NULL;
    struct PortraitFile *file = calloc(1,sizeof(*file)+bytes);
    if (!file) return NULL;
    file->magic = FACE_MAGIC;
    file->bytes = bytes;
    file->kind = kind;
    file->crop.zoom = 1;
    return file;
}

/* Bound decompressed memory before giving the input to SDL_image, including
 * every composed GIF canvas, even for animations with tiny delta frames. */
static TbBool dimensions(uint32_t w, uint32_t h)
{
    return w && h && w <= 8192 && h <= 8192 && w*h <= MaxPixels;
}

static uint16_t be16(const uint8_t *b) { return (uint16_t)b[0]*256+b[1]; }
static uint16_t le16(const uint8_t *b) { return (uint16_t)b[1]*256+b[0]; }

static TbBool check_image(const struct PortraitFile *f)
{
    const uint8_t *b = f->data;
    size_t n = f->bytes;
    if (n < 24) return false;
    if (f->kind == Png)
        return !memcmp(b,"\x89PNG\r\n\x1a\n",8) && !memcmp(b+12,"IHDR",4) &&
            !be16(b+16) && !be16(b+20) && dimensions(be16(b+18),be16(b+22));
    if (f->kind == Jpeg && b[0] == 255 && b[1] == 216) {
        size_t i = 2;
        while (i+3 < n && b[i++] == 255) {
            while (i < n && b[i] == 255) ++i;
            if (i+3 > n) break;
            int marker = b[i++];
            size_t len = be16(b+i);
            if (len < 2 || len > n-i || marker == 0xda) break;
            if (marker >= 0xc0 && marker <= 0xcf && marker != 0xc4 && marker != 0xc8 && marker != 0xcc)
                return len >= 8 && dimensions(be16(b+i+5),be16(b+i+3));
            i += len;
        }
        return false;
    }
    if (f->kind != Gif || (memcmp(b,"GIF87a",6) && memcmp(b,"GIF89a",6))) return false;
    uint32_t w = le16(b+6), h = le16(b+8);
    if (!dimensions(w,h)) return false;
    size_t i = 13;
    if (b[10] & 128) i += 6u << (b[10] & 7);
    unsigned frames = 0;
    while (i < n) {
        int tag = b[i++];
        if (tag == 0x3b) return frames > 0;
        if (tag == 0x21) ++i; /* extension label */
        else if (tag == 0x2c && i+9 <= n) {
            if (++frames > MaxFrames || (uint64_t)frames*w*h > 2*MaxPixels ||
                le16(b+i)+le16(b+i+4) > w || le16(b+i+2)+le16(b+i+6) > h) return false;
            uint8_t flags = b[i+8];
            i += 9;
            if (flags & 128) i += 6u << (flags & 7);
            ++i; /* LZW minimum code size */
        } else return false;
        while (i < n && b[i]) i += 1+b[i];
        ++i;
    }
    return false;
}

static TbBool rgba_surface(SDL_Surface **slot)
{
    SDL_Surface *s = *slot;
    if (!s || !dimensions(s->w,s->h)) return false;
    if (s->format == SDL_PIXELFORMAT_RGBA32) return true;
    *slot = SDL_ConvertSurface(s,SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(s);
    return *slot != NULL;
}

static TbBool decode(struct Portrait *p)
{
    const struct PortraitFile *f = p->file;
    if (f->kind == Creature) {
        if (f->bytes || f->creature >= PortraitCreatures) return false;
        load_busts();
        struct Bust *b = &busts[f->creature];
        p->width = b->w;
        p->height = b->h;
        return b->rgba != NULL;
    }
    if (!check_image(f)) return false;
    SDL_IOStream *io = SDL_IOFromConstMem(f->data,f->bytes);
    if (!io) return false;
    if (f->kind == Gif) p->gif = IMG_LoadGIFAnimation_IO(io);
    else p->still = f->kind == Png ? IMG_LoadPNG_IO(io) : IMG_LoadJPG_IO(io);
    SDL_CloseIO(io);
    if (p->gif) {
        if (p->gif->count < 1 || p->gif->count > MaxFrames) return false;
        for (int i = 0; i < p->gif->count; ++i) {
            if (!rgba_surface(&p->gif->frames[i]) || p->gif->frames[i]->w != p->gif->w ||
                p->gif->frames[i]->h != p->gif->h) return false;
            if (p->gif->delays[i] < 20) p->gif->delays[i] = 100;
            p->period += p->gif->delays[i];
        }
        p->width = p->gif->w;
        p->height = p->gif->h;
    } else {
        if (!rgba_surface(&p->still)) return false;
        p->width = p->still->w;
        p->height = p->still->h;
    }
    return true;
}

static struct Portrait *from_file(struct PortraitFile *file)
{
    if (!file) return NULL;
    struct Portrait *p = calloc(1,sizeof(*p));
    if (!p) { free(file); return NULL; }
    p->file = file;
    if (!decode(p)) { portrait_release(p); return NULL; }
    portrait_clamp(p);
    return p;
}

struct Portrait *portrait_creature(int index)
{
    if (index < 0 || index >= PortraitCreatures) return NULL;
    struct PortraitFile *file = new_file(Creature,0);
    if (file) file->creature = index;
    return from_file(file);
}

static int portrait_kind(const char *name)
{
    const char *ext = SDL_strrchr(name,'.');
    if (!ext) return 0;
    return !SDL_strcasecmp(ext,".gif") ? Gif : !SDL_strcasecmp(ext,".png") ? Png :
        (!SDL_strcasecmp(ext,".jpg") || !SDL_strcasecmp(ext,".jpeg")) ? Jpeg : 0;
}

#ifdef KFX_ANDROID
/* Android's document picker gives SDL a content URI, often just a number.
 * Check the provider's display name and still open the original URI via SDL. */
static int document_kind(const char *path)
{
    JNIEnv *env = SDL_GetAndroidJNIEnv();
    if (!env || (*env)->PushLocalFrame(env,16) < 0) return 0;
    int kind = 0;
    jobject cursor = NULL;
    jobject activity = SDL_GetAndroidActivity();
    if (!activity) goto done;
    jclass cls = (*env)->GetObjectClass(env,activity);
    jmethodID resolver_id = (*env)->GetMethodID(env,cls,"getContentResolver","()Landroid/content/ContentResolver;");
    if (!resolver_id) goto done;
    jobject resolver = (*env)->CallObjectMethod(env,activity,resolver_id);
    if (!resolver || (*env)->ExceptionCheck(env)) goto done;
    jclass uri_type = (*env)->FindClass(env,"android/net/Uri");
    if (!uri_type) goto done;
    jmethodID parse = (*env)->GetStaticMethodID(env,uri_type,"parse","(Ljava/lang/String;)Landroid/net/Uri;");
    if (!parse) goto done;
    jstring text = (*env)->NewStringUTF(env,path);
    if (!text) goto done;
    jobject uri = (*env)->CallStaticObjectMethod(env,uri_type,parse,text);
    if (!uri || (*env)->ExceptionCheck(env)) goto done;
    jclass resolver_type = (*env)->GetObjectClass(env,resolver);
    jmethodID query = (*env)->GetMethodID(env,resolver_type,"query",
        "(Landroid/net/Uri;[Ljava/lang/String;Ljava/lang/String;[Ljava/lang/String;Ljava/lang/String;)Landroid/database/Cursor;");
    if (!query) goto done;
    cursor = (*env)->CallObjectMethod(env,resolver,query,uri,NULL,NULL,NULL,NULL);
    if (!cursor || (*env)->ExceptionCheck(env)) goto done;
    jclass cur = (*env)->FindClass(env,"android/database/Cursor");
    if (!cur) goto done;
    jmethodID close = (*env)->GetMethodID(env,cur,"close","()V");
    if (!close) goto done;
    jmethodID first = (*env)->GetMethodID(env,cur,"moveToFirst","()Z");
    if (!first || !(*env)->CallBooleanMethod(env,cursor,first) || (*env)->ExceptionCheck(env)) goto release;
    jmethodID index = (*env)->GetMethodID(env,cur,"getColumnIndex","(Ljava/lang/String;)I");
    if (!index) goto release;
    jstring column = (*env)->NewStringUTF(env,"_display_name");
    if (!column) goto release;
    jint col = (*env)->CallIntMethod(env,cursor,index,column);
    if (col < 0 || (*env)->ExceptionCheck(env)) goto release;
    jmethodID get = (*env)->GetMethodID(env,cur,"getString","(I)Ljava/lang/String;");
    if (!get) goto release;
    jstring name = (*env)->CallObjectMethod(env,cursor,get,col);
    if (name && !(*env)->ExceptionCheck(env)) {
        const char *s = (*env)->GetStringUTFChars(env,name,NULL);
        if (s) {
            kind = portrait_kind(s);
            (*env)->ReleaseStringUTFChars(env,name,s);
        }
    }
release:
    (*env)->ExceptionClear(env);
    (*env)->CallVoidMethod(env,cursor,close);
done:
    (*env)->ExceptionClear(env);
    (*env)->PopLocalFrame(env,NULL);
    return kind;
}
#endif

struct Portrait *portrait_open(const char *path)
{
    int kind = portrait_kind(path);
#ifdef KFX_ANDROID
    if (!SDL_strncmp(path,"content://",10)) kind = document_kind(path);
#endif
    if (!kind) return NULL;
    SDL_IOStream *io = SDL_IOFromFile(path,"rb");
    if (!io) return NULL;
    Sint64 size = SDL_GetIOSize(io);
    struct PortraitFile *file = size > 0 && size <= MaxBytes ? new_file(kind,(size_t)size) : NULL;
    if (file && SDL_ReadIO(io,file->data,file->bytes) != file->bytes) { free(file); file = NULL; }
    SDL_CloseIO(io);
    return from_file(file);
}

static struct Portrait *load_portrait(void)
{
    char path[DISKPATH_SIZE];
    SDL_IOStream *io = SDL_IOFromFile(save_folder_file(FACE_FILE,path,sizeof(path)),"rb");
    if (!io) return NULL;
    struct PortraitFile header;
    struct PortraitFile *file = NULL;
    if (SDL_ReadIO(io,&header,sizeof(header)) == sizeof(header) && header.magic == FACE_MAGIC &&
        header.bytes <= MaxBytes && (Sint64)(sizeof(header)+header.bytes) == SDL_GetIOSize(io)) {
        file = malloc(sizeof(header)+header.bytes);
        if (file) {
            *file = header;
            if (SDL_ReadIO(io,file->data,file->bytes) != file->bytes || file->crc != face_crc(file)) {
                free(file);
                file = NULL;
            }
        }
    }
    SDL_CloseIO(io);
    return from_file(file);
}

const struct Portrait *portrait_current(void)
{
    if (!current) {
        current = load_portrait();
        if (!current) current = portrait_creature(0);
    }
    return current;
}

struct Portrait *portrait_copy_current(void)
{
    if (!portrait_current()) return NULL;
    size_t len = sizeof(*current->file)+current->file->bytes;
    struct PortraitFile *file = malloc(len);
    if (file) memcpy(file,current->file,len);
    return from_file(file);
}

TbBool portrait_apply(struct Portrait *p)
{
    if (!p) return false;
    char path[DISKPATH_SIZE], tmp[DISKPATH_SIZE];
    save_folder_file(FACE_FILE,path,sizeof(path));
    save_folder_file(FACE_FILE ".tmp",tmp,sizeof(tmp));
    p->file->crc = face_crc(p->file);
    if (!SDL_SaveFile(tmp,p->file,sizeof(*p->file)+p->file->bytes) || !SDL_RenamePath(tmp,path)) {
        WARNLOG("Unable to save player portrait: %s",SDL_GetError());
        return false;
    }
    portrait_release(current);
    current = p;
    return true;
}

int portrait_index(const struct Portrait *p)
{
    return p && p->file->kind == Creature ? p->file->creature : -1;
}

int portrait_frame(const struct Portrait *p)
{
    return portrait_frame_at(p,(uint32_t)SDL_GetTicks());
}

int portrait_frames(const struct Portrait *p, uint32_t *period)
{
    *period = p ? p->period : 0;
    return p && p->gif ? p->gif->count : 1;
}

uint32_t portrait_frame_delay(const struct Portrait *p, int frame)
{
    return p && p->gif && frame >= 0 && frame < p->gif->count ? p->gif->delays[frame] : 0;
}

int portrait_frame_at(const struct Portrait *p, uint32_t time_ms)
{
    if (!p || !p->gif || !p->period) return 0;
    uint32_t t = time_ms%p->period;
    for (int i = 0; i < p->gif->count; ++i) {
        if (t < (unsigned)p->gif->delays[i]) return i;
        t -= p->gif->delays[i];
    }
    return 0;
}

struct PortraitCrop *portrait_crop(struct Portrait *p) { return &p->file->crop; }

void portrait_clamp(struct Portrait *p)
{
    struct PortraitCrop *c = portrait_crop(p);
    c->turns %= 4;
    c->mirror = !!c->mirror;
    c->zoom = fmaxf(1,fminf(5,c->zoom));
    float scale = c->zoom/min(p->width,p->height);
    float dx = ((c->turns%2 ? p->height : p->width)*scale-1)*.5f;
    float dy = ((c->turns%2 ? p->width : p->height)*scale-1)*.5f;
    c->x = fmaxf(-dx,fminf(dx,c->x));
    c->y = fmaxf(-dy,fminf(dy,c->y));
}

/* Inverse-map the square once per changed frame, at its displayed size.
 * Keep the original pixel-art sampling for the game portraits. */
void portrait_pixels(const struct Portrait *p, int frame, uint8_t *rgba, int side)
{
    const struct PortraitCrop *c = &p->file->crop;
    int w = p->width, h = p->height;
    SDL_Surface *s = p->gif ? p->gif->frames[frame] : p->still;
    const uint8_t *src = s ? s->pixels : busts[p->file->creature].rgba;
    int stride = s ? s->pitch : w*4;
    float span = min(w,h)/c->zoom;
    for (int y = 0; y < side; ++y) {
        for (int x = 0; x < side; ++x,rgba+=4) {
            float u = ((x+.5f)/side-.5f-c->x)*span;
            float v = ((y+.5f)/side-.5f-c->y)*span;
            if (c->mirror) u = -u;
            float sx = (c->turns&1) ? v : u, sy = (c->turns&1) ? -u : v;
            if (c->turns&2) { sx = -sx; sy = -sy; }
            sx = fmaxf(0,fminf(w-1,sx+(w-1)*.5f));
            sy = fmaxf(0,fminf(h-1,sy+(h-1)*.5f));
            if (!s) {
                memcpy(rgba,src+(int)(sy+.5f)*stride+(int)(sx+.5f)*4,4);
                continue;
            }
            int ix = (int)sx, iy = (int)sy;
            float fx = sx-ix, fy = sy-iy;
            const uint8_t *a = src+iy*stride+ix*4;
            const uint8_t *b = a+(ix+1<w ? 4 : 0);
            const uint8_t *d = a+(iy+1<h ? stride : 0);
            const uint8_t *e = d+(ix+1<w ? 4 : 0);
            for (int k = 0; k < 4; ++k)
                rgba[k] = (uint8_t)(((1-fx)*a[k]+fx*b[k])*(1-fy)+((1-fx)*d[k]+fx*e[k])*fy+.5f);
        }
    }
}
