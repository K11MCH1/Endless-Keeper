/* Endless Keeper: per-archive animation frames. The main thread still owns
 * the JSON, palette, sprite numbers and links. Workers only read ZIP positions
 * with private handles. Disk files contain sized RLE rows, never game pointers. */
#define FR_LIMIT (64u << 20)
struct FrameJob {
    const char *name;
    unz64_file_pos pos;
    unsigned char *pixels;
    uint32_t len;
    uint16_t w, h;
};
static struct {
    struct FrameJob *jobs;
    int n, next;
    const char *path;
    char file[1024];
    uint64_t key;
    SDL_AtomicInt cursor, used;
    TbBool loaded;
} frames;

static uint64_t frame_source_key(const char *path)
{
    FILE *fp = fopen(path, "rb");
    if (!fp) return 0;
    XXH64_state_t state;
    XXH64_reset(&state, 1); /* change when the RLE or quantization changes */
    XXH64_update(&state, rgb_to_pal_table, MAX_COLOR_VALUE * MAX_COLOR_VALUE * MAX_COLOR_VALUE);
    unsigned char buf[16384];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), fp)) != 0)
        XXH64_update(&state, buf, n);
    uint64_t key = ferror(fp) ? 0 : XXH64_digest(&state);
    fclose(fp);
    return key;
}

/* Never expose a corrupt row, invalid width or unterminated sprite to the renderer. */
static TbBool frame_valid(const struct FrameJob *j)
{
    size_t pos = 0;
    for (int y = 0; y < j->h; ++y) {
        int x = 0;
        for (;;) {
            if (pos >= j->len) return false;
            int run = (int8_t)j->pixels[pos++];
            if (!run) break;
            x += abs(run);
            if (x > j->w || run == -128) return false;
            if (run > 0) pos += run;
        }
    }
    return pos == j->len;
}

static TbBool frame_io(FILE *fp, TbBool write_data)
{
    uint64_t key = frames.key;
    XXH64_state_t state;
    XXH64_reset(&state, key);
    if (write_data ? fwrite(&key, 8, 1, fp) != 1 : (fread(&key, 8, 1, fp) != 1 || key != frames.key))
        return false;
    uint32_t left = FR_LIMIT;
    for (int i = 0; i < frames.n; i++) {
        struct FrameJob *j = &frames.jobs[i];
        uint32_t meta[2] = {j->w | ((uint32_t)j->h << 16), j->len};
        if (write_data) {
            if (!j->pixels || fwrite(meta, sizeof(meta), 1, fp) != 1) return false;
        } else {
            if (fread(meta, sizeof(meta), 1, fp) != 1) return false;
            j->w = (uint16_t)meta[0];
            j->h = (uint16_t)(meta[0] >> 16);
            j->len = meta[1];
        }
        if (!j->w || !j->h || j->w >= 255 || j->h >= 255 || !j->len ||
            j->len > (2u * j->w + 1) * j->h || j->len > left) return false;
        left -= j->len;
        if (write_data) {
            if (fwrite(j->pixels, 1, j->len, fp) != j->len) return false;
        } else {
            j->pixels = malloc(j->len);
            if (!j->pixels || fread(j->pixels, 1, j->len, fp) != j->len || !frame_valid(j)) return false;
        }
        XXH64_update(&state, j->name, strlen(j->name) + 1);
        XXH64_update(&state, meta, sizeof(meta));
        XXH64_update(&state, j->pixels, j->len);
    }
    uint64_t digest = XXH64_digest(&state);
    if (write_data) return fwrite(&digest, 8, 1, fp) == 1;
    uint64_t stored;
    return fread(&stored, 8, 1, fp) == 1 && stored == digest && fgetc(fp) == EOF;
}

static void frame_decode(unzFile zip, struct FrameJob *j, unsigned char *rgba)
{
    if (unzGoToFilePos64(zip, &j->pos) != UNZ_OK || unzOpenCurrentFile(zip) != UNZ_OK) return;
    spng_ctx *ctx = spng_ctx_new(0);
    struct spng_ihdr hdr;
    if (ctx) {
        spng_set_crc_action(ctx, SPNG_CRC_USE, SPNG_CRC_USE);
        spng_set_chunk_limits(ctx, 2 << 20, 2 << 20);
        spng_set_png_stream(ctx, zip_read_fn, (void *)zip);
        if (!spng_get_ihdr(ctx, &hdr) && hdr.bit_depth == 8 && hdr.width < 255 && hdr.height < 255 &&
            !spng_decode_image(ctx, rgba, hdr.width * hdr.height * 4, SPNG_FMT_RGBA8, SPNG_DECODE_TRNS)) {
            struct TbHugeSprite pic = {0};
            pic.SWidth = j->w = hdr.width;
            pic.SHeight = j->h = hdr.height;
            pic.Data = malloc((2u * j->w + 1) * j->h);
            if (pic.Data) {
                j->len = compress_raw(&pic, rgba, 0, 0, j->w, j->h, rgb_to_pal_table);
                j->pixels = realloc(pic.Data, j->len);
                if (!j->pixels) j->pixels = pic.Data;
            }
        }
        spng_ctx_free(ctx);
    }
    if (unzCloseCurrentFile(zip) != UNZ_OK) {
        free(j->pixels);
        j->pixels = NULL;
    }
}

static int SDLCALL frame_worker(void *unused)
{
    (void)unused;
    unzFile zip = unzOpen(frames.path);
    if (!zip) return 0;
    unsigned char *rgba = malloc(256 * 256 * 4);
    if (rgba) {
        int i;
        while ((i = SDL_AddAtomicInt(&frames.cursor, 1)) < frames.n) {
            struct FrameJob *j = &frames.jobs[i];
            frame_decode(zip, j, rgba);
            if (!j->pixels || (unsigned)SDL_AddAtomicInt(&frames.used, (int)j->len) + j->len > FR_LIMIT) {
                free(j->pixels);
                j->pixels = NULL; /* fall back to the serial loader for this archive */
                break;
            }
        }
        free(rgba);
    }
    unzClose(zip);
    return 0;
}

static void frames_end(void)
{
    for (int i = 0; i < frames.n; i++) free(frames.jobs[i].pixels);
    free(frames.jobs);
    memset(&frames, 0, sizeof(frames));
}

/* Only explicit frame lists. Blender metadata, invalid manifests, very large
 * packs and unsupported PNGs go through the regular loader. */
static TbBool frames_list(VALUE *root)
{
    int cap = 0;
    for (int i = 0; i < value_array_size(root); i++) {
        VALUE *node = value_array_get(root, i);
        /* The regular loader applies per-animation colours before packing. */
        if (value_bool(value_dict_get(node, "night_ramp")) > 0 ||
            value_bool(value_dict_get(node, "silver_ramp")) > 0) return false;
        if (value_type(value_dict_get(node, "blender_scene")) == VALUE_STRING) return false;
        int views = value_bool(value_dict_get(node, "rotatable")) > 0 ? 5 : 1;
        for (int fp = 0; fp < 2; fp++) {
            VALUE *ud = value_dict_get(node, fp ? "fp" : "td");
            for (int d = 0; d < views; d++) {
                VALUE *list = value_array_get(ud, d);
                for (int k = 0; k < value_array_size(list); ++k) {
                    const char *name = value_string(value_dict_get(value_array_get(list, k), "file"));
                    if (!name || frames.n >= 4096) return false;
                    if (frames.n == cap) {
                        cap = cap ? cap * 2 : 64;
                        struct FrameJob *p = realloc(frames.jobs, sizeof(*p) * cap);
                        if (!p) return false;
                        frames.jobs = p;
                    }
                    struct FrameJob *j = &frames.jobs[frames.n++];
                    memset(j, 0, sizeof(*j));
                    j->name = name;
                }
            }
        }
    }
    return frames.n > 0 && frames.n <= KEEPERSPRITE_ADD_NUM - next_free_sprite;
}

static void frames_begin(const char *path, unzFile zip, VALUE *root)
{
    const char *dir = getenv("KFX_FRAME_DIR");
    const char *enabled = getenv("KFX_FRAME_CACHE");
    if (!dir || !*dir || (enabled && atoi(enabled) == 0)) return;
    if (!frames_list(root)) { frames_end(); return; }
    load_rgb_to_pal_table();
    frames.path = path;
    if (!rgb_to_pal_table || !(frames.key = frame_source_key(path))) { frames_end(); return; }
    int n = snprintf(frames.file, sizeof(frames.file), "%s/%016llx.ekf", dir, (unsigned long long)frames.key);
    if (n < 0 || (size_t)n >= sizeof(frames.file)) { frames_end(); return; }
    FILE *f = fopen(frames.file, "rb");
    if (f) {
        frames.loaded = frame_io(f, false);
        fclose(f);
        if (!frames.loaded) {
            for (int i = 0; i < frames.n; i++) {
                free(frames.jobs[i].pixels);
                frames.jobs[i].pixels = NULL;
            }
        }
    }
    if (!frames.loaded) {
        for (int i = 0; i < frames.n; i++) {
            struct FrameJob *j = &frames.jobs[i];
            if (fastUnzLocateFile(zip, j->name, 0) || unzGetFilePos64(zip, &j->pos) != UNZ_OK) {
                frames_end();
                return;
            }
        }
        const char *count = getenv("KFX_FRAME_WORKERS");
        int jobs = count ? atoi(count) : 2;
        if (jobs > 4) jobs = 4;
        if (frames.n < 64) jobs = 1;
        SDL_Thread *threads[3] = {NULL};
        SDL_SetAtomicInt(&frames.cursor, 0);
        SDL_SetAtomicInt(&frames.used, 0);
        for (int t = 1; t < jobs; t++) threads[t-1] = SDL_CreateThread(frame_worker, "png", NULL);
        frame_worker(NULL);
        for (int t = 1; t < jobs; t++) if (threads[t-1]) SDL_WaitThread(threads[t-1], NULL);
        for (int i = 0; i < frames.n; i++) {
            if (!frames.jobs[i].pixels) { frames_end(); return; }
        }
        /* A partial file cannot pass the length, row and end checksum tests. */
        f = fopen(frames.file, "wb");
        if (f) { frame_io(f, true); fclose(f); }
    }
    if (getenv("KFX_SPRITE_TIMING"))
        JUSTLOG("Frame cache: %s %d frames %s", frames.loaded ? "hit" : "built", frames.n, path);
}
