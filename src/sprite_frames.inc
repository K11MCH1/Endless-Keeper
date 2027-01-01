/* Endless Keeper: per-archive animation frames. The main thread still owns
 * the JSON, palette, sprite numbers and links. Workers only read ZIP positions
 * with private handles. Disk files contain sized RLE rows, never game pointers. */
#define FR_LIMIT (64u << 20)
struct FrameJob {
    const char *name;
    const uint8_t *conversion;
    unz64_file_pos pos;
    const struct FrameJob *repeat;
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
    TbBool loaded, night, silver;
} frames;

static uint64_t frame_source_key(const char *path)
{
    const uint64_t zip = sc_archive_digest(path);
    if (!zip) return 0;
    const size_t size = MAX_COLOR_VALUE * MAX_COLOR_VALUE * MAX_COLOR_VALUE;
    uint64_t key = XXH64(rgb_to_pal_table, size, zip);
    if (frames.night) key = XXH64(night_conversion(), size, key);
    if (frames.silver) key = XXH64(silver_conversion(), size, key);
    return key;
}

/* A different map or mod order requires rebuilding the sprite tables, but
 * unchanged ZIPs can pass their pixels directly to their new sprite IDs.
 * Only the currently displayed set owns pixels between loads. At a reload
 * retain at most FR_LIMIT bytes and free unmatched batches before returning. */
struct FrameBatch {
    struct FrameBatch *next;
    uint64_t key;
    int first, n;
    struct {
        unsigned char *pixels;
        uint32_t len;
        uint16_t w, h;
    } item[];
};
static struct FrameBatch *current_batches, *retired_batches;
static uint32_t retained_bytes;

static void frames_remember(void)
{
    const char *cache = getenv("KFX_SPRITE_CACHE");
    if (!frames.n || frames.next != frames.n || (cache && !strcmp(cache, "0"))) return;
    uint32_t bytes = 0;
    for (int i = 0; i < frames.n; ++i) {
        if (frames.jobs[i].len > FR_LIMIT - retained_bytes - bytes) return;
        bytes += frames.jobs[i].len;
    }
    struct FrameBatch *batch = malloc(sizeof(*batch) + frames.n * sizeof(batch->item[0]));
    if (!batch) return;
    batch->first = next_free_sprite - frames.n;
    batch->n = frames.n;
    batch->key = frames.key;
    for (int i = 0; i < frames.n; ++i) {
        batch->item[i].len = frames.jobs[i].len;
        batch->item[i].w = frames.jobs[i].w;
        batch->item[i].h = frames.jobs[i].h;
    }
    batch->next = current_batches;
    current_batches = batch;
    retained_bytes += bytes;
}

static void frames_retire(void)
{
    retired_batches = current_batches;
    current_batches = NULL;
    retained_bytes = 0;
    for (struct FrameBatch *b = retired_batches; b; b = b->next) {
        for (int i = 0; i < b->n; ++i) {
            b->item[i].pixels = keepersprite_add[b->first + i];
            keepersprite_add[b->first + i] = NULL;
        }
    }
}

static void frames_release_retired(void)
{
    while (retired_batches) {
        struct FrameBatch *b = retired_batches;
        retired_batches = b->next;
        for (int i = 0; i < b->n; ++i) free(b->item[i].pixels);
        free(b);
    }
}

static TbBool frames_reuse(void)
{
    for (struct FrameBatch *b = retired_batches; b; b = b->next) {
        if (b->key != frames.key || b->n != frames.n || !b->item[0].pixels) continue;
        for (int i = 0; i < b->n; ++i) {
            struct FrameJob *j = &frames.jobs[i];
            j->pixels = b->item[i].pixels;
            j->len = b->item[i].len;
            j->w = b->item[i].w;
            j->h = b->item[i].h;
            b->item[i].pixels = NULL;
        }
        return true;
    }
    return false;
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
                j->len = compress_raw(&pic, rgba, 0, 0, j->w, j->h, j->conversion);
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

/* One reader per active range. The atomic cursor distributes the more
 * expensive frames dynamically. Returning late workers need no ZIP handle. */
static void frame_worker(uint32_t start, uint32_t end, uint32_t thread, void *args)
{
    (void)start;
    (void)end;
    (void)thread;
    (void)args;
    if (SDL_GetAtomicInt(&frames.cursor) >= frames.n) return;
    unzFile zip = fastUnzOpen(frames.path);
    if (!zip) return;
    unsigned char *rgba = malloc(256 * 256 * 4);
    if (rgba) {
        int i;
        while ((i = SDL_AddAtomicInt(&frames.cursor, 1)) < frames.n) {
            struct FrameJob *j = &frames.jobs[i];
            if (j->repeat) continue;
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
        /* Resolve read-only palette data before starting any worker. */
        const uint8_t *conversion = rgb_to_pal_table;
        if (value_bool(value_dict_get(node, "night_ramp")) > 0) {
            conversion = night_conversion();
            frames.night = true;
        } else if (value_bool(value_dict_get(node, "silver_ramp")) > 0) {
            conversion = silver_conversion();
            frames.silver = true;
        }
        if (!conversion) return false;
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
                    j->conversion = conversion;
                }
            }
        }
    }
    return frames.n > 0 && frames.n <= KEEPERSPRITE_ADD_NUM - next_free_sprite;
}

/* Some animations repeat a frame across views. Never merge two palette
   conversions. A hash collision only loses a reuse opportunity. The list
   no longer grows after this point, so the pointers survive the workers. */
static TbBool frames_locate(void)
{
    uint16_t by_entry[4096] = {0};
    for (int i = 0; i < frames.n; ++i) {
        struct FrameJob *j = &frames.jobs[i];
        if (fastUnzGetFilePos(j->name, &j->pos) != UNZ_OK) return false;
        uint16_t *slot = &by_entry[j->pos.num_of_file % 4096];
        if (*slot) {
            const struct FrameJob *src = &frames.jobs[*slot - 1];
            if (src->pos.num_of_file == j->pos.num_of_file &&
                src->pos.pos_in_zip_directory == j->pos.pos_in_zip_directory &&
                src->conversion == j->conversion) {
                j->repeat = src;
                continue;
            }
        }
        *slot = (uint16_t)(i + 1);
    }
    return true;
}

/* Each sprite keeps its own allocation. Check the same byte limit for copies
   as for decoded frames, and abandon the whole batch on any failure. */
static TbBool frames_finish(void)
{
    uint32_t used = (uint32_t)SDL_GetAtomicInt(&frames.used);
    for (int i = 0; i < frames.n; ++i) {
        struct FrameJob *j = &frames.jobs[i];
        const struct FrameJob *src = j->repeat;
        if (src) {
            if (!src->pixels || used > FR_LIMIT || src->len > FR_LIMIT - used) return false;
            j->pixels = malloc(src->len);
            if (!j->pixels) return false;
            memcpy(j->pixels, src->pixels, src->len);
            j->w = src->w;
            j->h = src->h;
            j->len = src->len;
            used += src->len;
        } else if (!j->pixels) return false;
    }
    return true;
}

static void frames_begin(const char *path, VALUE *root)
{
    const char *dir = getenv("KFX_FRAME_DIR");
    const char *enabled = getenv("KFX_FRAME_CACHE");
    if (enabled && atoi(enabled) == 0) return;
    load_rgb_to_pal_table();
    if (!rgb_to_pal_table || !frames_list(root)) { frames_end(); return; }
    frames.path = path;
    if (!(frames.key = frame_source_key(path))) { frames_end(); return; }
    if (frames_reuse()) {
        if (getenv("KFX_SPRITE_TIMING"))
            JUSTLOG("Frame cache: reused %d frames %s", frames.n, path);
        return;
    }
    /* Disk caching stays opt-in. The worker path needs no writable files. */
    if (dir && *dir) {
        int n = snprintf(frames.file, sizeof(frames.file), "%s/%016llx.ekf", dir, (unsigned long long)frames.key);
        if (n < 0 || (size_t)n >= sizeof(frames.file)) frames.file[0] = 0;
    }
    FILE *f = frames.file[0] ? fopen(frames.file, "rb") : NULL;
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
        if (!frames_locate()) { frames_end(); return; }
        const char *count = getenv("KFX_FRAME_WORKERS");
        int jobs = count ? atoi(count) : SDL_GetNumLogicalCPUCores();
        /* Reuse the game workers across archives. All readers finish before
           the main thread publishes pixels, closes the ZIP or changes palette. */
        if (jobs > 8) jobs = 8;
        if (jobs > 4 && frames.n < 512) jobs = 4;
        if (frames.n < 64) jobs = 1;
        SDL_SetAtomicInt(&frames.cursor, 0);
        SDL_SetAtomicInt(&frames.used, 0);
        if (jobs > 1 && SDL_IsMainThread())
            kfx_parallel_for(jobs, 1, frame_worker, NULL);
        else
            frame_worker(0, 1, 0, NULL);
        if (!frames_finish()) { frames_end(); return; }
        /* A partial file cannot pass the length, row and end checksum tests. */
        f = frames.file[0] ? fopen(frames.file, "wb") : NULL;
        if (f) { frame_io(f, true); fclose(f); }
    }
    if (getenv("KFX_SPRITE_TIMING"))
        JUSTLOG("Frame cache: %s %d frames %s", frames.loaded ? "hit" : "built", frames.n, path);
}
