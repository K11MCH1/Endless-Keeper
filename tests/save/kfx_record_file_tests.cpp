/******************************************************************************/
/** @file kfx_record_file_tests.cpp
 *     Standalone tests for the files of records (high scores, continue files)
 *     and the whole-file helpers, against an in-memory file system.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "config_campaigns.h"
#include "game_merge.h"
#include "kfx/save/SaveTypes.h"
#include "post_inc.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "MemoryFileSystem.h"
#include "kfx/save/SaveManager_Internal.h"
#include "kfx/save/core/save_game_probe.h"
#include "kfx/save/core/schema/save_tables_decl.h"

// The save manager logs through these; the tests don't need the lines.
extern "C" int LbJustLog(const char *, ...) { return 0; }
extern "C" int LbWarnLog(const char *, ...) { return 0; }
extern "C" int LbErrorLog(const char *, ...) { return 0; }

static int checks;
static int fails;

static void expect(const char *what, bool cond)
{
    checks++;
    if (!cond) {
        printf("FAIL %s\n", what);
        fails++;
    }
}

static void test_high_scores()
{
    MemoryFileSystem fs;
    SaveError err;
    HighScore hs[5];
    memset(hs, 0, sizeof(hs));
    for (int i = 0; i < 5; i++) {
        hs[i].score = 1000 * (i + 1);
        snprintf(hs[i].name, sizeof(hs[i].name), "player%d", i);
    }
    std::vector<HighScore> back;
    expect("high scores written", savefile::WriteRecords(fs, "scr.dat", hs, 5));
    expect("high scores read", (savefile::ReadRecords(fs, "scr.dat", back, &err) == SVR_Ok) && (back.size() == 5));
    expect("high scores equal", (back.size() == 5) && (memcmp(hs, back.data(), sizeof(hs)) == 0));

    expect("empty table written", savefile::WriteRecords(fs, "scr0.dat", hs, 0));
    expect("empty table read", (savefile::ReadRecords(fs, "scr0.dat", back, &err) == SVR_Ok) && back.empty());

    std::vector<uint8_t> flipped = fs.files["scr.dat"];
    flipped[flipped.size() / 2] ^= 0x40;
    fs.files["bad.dat"] = flipped;
    expect("damaged high scores refused", (savefile::ReadRecords(fs, "bad.dat", back, &err) == SVR_Damaged) && back.empty());

    fs.files["half.dat"] = std::vector<uint8_t>(flipped.begin(), flipped.begin() + flipped.size() / 2);
    expect("half a high score file refused", (savefile::ReadRecords(fs, "half.dat", back, &err) != SVR_Ok) && back.empty());

    ContinueData cd;
    expect("a high score file is not a link", savefile::ReadRecord(fs, "scr.dat", cd, &err) == SVR_Damaged);
}

static void test_continue_files()
{
    MemoryFileSystem fs;
    SaveError err;
    static IntralevelData il, il2;
    ContinueData cd, cd2;
    memset(&il, 0, sizeof(il));
    memset(&il2, 0x55, sizeof(il2));
    il.continue_level = 7;
    il.levels_completed[2] = 9;
    expect("progress written", savefile::WriteRecord(fs, "p.cid", il));
    expect("progress read", savefile::ReadRecord(fs, "p.cid", il2, &err) == SVR_Ok);
    expect("progress equal", memcmp(&il, &il2, sizeof(il)) == 0);

    memset(&cd, 0, sizeof(cd));
    memset(&cd2, 0, sizeof(cd2));
    strcpy(cd.link_fname, "fx1g0003.sav");
    expect("link written", savefile::WriteRecord(fs, "last.sav", cd));
    expect("link read", (savefile::ReadRecord(fs, "last.sav", cd2, &err) == SVR_Ok)
        && (strcmp(cd2.link_fname, "fx1g0003.sav") == 0));
    expect("a progress file is not a link", savefile::ReadRecord(fs, "p.cid", cd2, &err) != SVR_Ok);
}

static void test_whole_files()
{
    MemoryFileSystem fs;
    SaveError err;
    std::vector<uint8_t> data;
    const char text[] = "abc";
    expect("whole file written", savefile::WriteFile(fs, "a.bin", text, 3));
    expect("whole file read", (savefile::ReadFile(fs, "a.bin", data, &err) == SVR_Ok) && (data.size() == 3) && (memcmp(data.data(), text, 3) == 0));
    expect("rewrite replaces", savefile::WriteFile(fs, "a.bin", text, 1) && (savefile::ReadFile(fs, "a.bin", data, &err) == SVR_Ok) && (data.size() == 1));
    expect("zero-length file reads as empty", savefile::WriteFile(fs, "z.bin", nullptr, 0) && (savefile::ReadFile(fs, "z.bin", data, &err) == SVR_Ok) && data.empty());
    expect("missing whole file is NotFound", savefile::ReadFile(fs, "none.bin", data, &err) == SVR_NotFound);
    fs.fail_writes = true;
    expect("whole file write failure reported", !savefile::WriteFile(fs, "b.bin", text, 3));
}

static void test_keep_unreadable()
{
    MemoryFileSystem fs;
    fs.files["scr.dat"] = std::vector<uint8_t>{1, 2, 3};
    expect("an unreadable file is kept", savefile::KeepUnreadable(fs, "scr.dat"));
    expect("the unreadable file moved to .bak", !fs.Exists("scr.dat") && fs.Exists("scr.dat.bak"));
    expect("a missing file is not kept", !savefile::KeepUnreadable(fs, "none.dat"));

    // A campaign with no high score file configured resolves it to the save folder itself.
    fs.directories.insert("save");
    fs.files["save/fx1g0001.sav"] = std::vector<uint8_t>{4, 5, 6};
    expect("a folder is never renamed", !savefile::KeepUnreadable(fs, "save"));
    expect("the folder and its saves are untouched", fs.IsDirectory("save") && !fs.Exists("save.bak") && fs.Exists("save/fx1g0001.sav"));
}

// Exercise the real chunk reader on a shifted prefix, a changed group,
// a skipped generation and the next clean save. No decoder-side cache.
static void test_game_frames()
{
    if (save_codec_choice() != SCC_Zstd) return;
    auto cache = std::make_unique<SaveFrameCache>();
    auto index = std::make_unique<SaveRecordIndex>();
    index->frames = cache.get();
    constexpr uint32_t block = 256u << 10;
    cache->target = block;
    std::vector<uint8_t> data(3 * block + 19, 0);
    for (unsigned run = 0; run < 6; ++run)
    {
        if (run == 1) data.insert(data.begin(), 5, 0x42);
        if (run == 2 || run == 3) data[block + 53] ^= 7;
        const uint32_t prefix = run == 0 ? 8 : 13;
        index->length = static_cast<uint32_t>(data.size());
        index->count = 3;
        for (unsigned i = 0; i < 3; ++i)
            index->spans[i] = {prefix + i * block, block, false, run != 0 && !(i == 1 && (run == 2 || run == 3))};
        if (run == 3) index->spans[2].start = index->length + 1; // force fallback
        SaveGameProbe probe{};
        probe.index = index.get();
        probe.early = run == 5;
        SaveBuffer input{};
        input.data = data.data();
        input.len = input.cap = index->length;
        input.has_raw_bytes = true;
        SaveBufferOwner out;
        expect("write independent GAME", save_game_chunk(&out, &input, &probe) == 0);
        const unsigned hits[] = {0, 3, 2, 0, 0, 3};
        expect("reuse only clean groups", probe.reused_frames == hits[run] && probe.reused_bytes == hits[run] * block);
        expect("invalid plan uses ordinary writer", probe.frames == (run == 3 ? 0u : 5u));
        if (out.len < SAVE_CHUNK_HEADER_SIZE) { expect("GAME header", false); return; }
        SaveError err{};
        SaveChunk ch{};
        expect("read GAME header", save_chunk_head(out.data, out.len - SAVE_CHUNK_HEADER_SIZE, &ch, &err) == SVR_Ok &&
            ch.id == SCID_Game && (ch.flags & SCF_Zstd) && (ch.flags & SCF_RawBytes));
        ch.body = out.data + SAVE_CHUNK_HEADER_SIZE;
        uint8_t *decoded = nullptr;
        uint32_t len = 0;
        expect("identical GAME with combined CRC", save_chunk_unpack(&ch, &decoded, &len, &err) == SVR_Ok &&
            len == data.size() && !memcmp(decoded, data.data(), len));
        free(decoded);
        decoded = nullptr;
        --ch.stored_len;
        expect("reject truncated final frame", save_chunk_unpack(&ch, &decoded, &len, &err) == SVR_Damaged);
        free(decoded);
    }
}

// A variable prefix grows into an indexed record. The first group is
// damaged, later groups must survive a right shift and a later contraction.
static void test_indexed_prefix(bool local_defaults)
{
    const SaveUnionMember member = {"value", nullptr, 4, false, 1, {1}};
    const SaveUnionDesc choice = {"kind", nullptr, 1, &member};
    const SaveFieldDesc header[] = {
        {"kind", 0, 1, {}, SV_U8},
        {"optional", 1, 4, {}, SV_UNION, 0, nullptr, &choice},
    };
    const SaveStructDesc prefix = {"Prefix", 5, 2, header};
    const SaveFieldDesc members[] = {
        {"x", 0, 4, {}, SV_U32}, {"y", 4, 4, {}, SV_U32},
        {"skip", 8, 2, {}, SV_U16, SVF_RUNTIME},
        {"active", 10, 1, {}, SV_BOOL8}, {"raw", 11, 5, {5}, SV_U8, SVF_RAW},
    };
    const SaveStructDesc cell = {"Cell", 16, 5, members};
    const SaveFieldDesc fields[] = {
        {"header", 0, 5, {}, SV_STRUCT, 0, &prefix},
        {"cells", 4096, 131072, {8192}, SV_STRUCT, 0, &cell},
    };
    const SaveStructDesc root = {"Root", 4096 + 131072, 2, fields};
    std::vector<uint8_t> src(root.size, 0);
    for (size_t i = 4096; i < src.size(); ++i) src[i] = static_cast<uint8_t>(i % 251);
    auto index = std::make_unique<SaveRecordIndex>();
    index->local_defaults = local_defaults;
    uint8_t changed[33]{};
    index->changed = changed;
    SaveBufferOwner out;
    out.cap = 1u << 18;
    out.data = static_cast<uint8_t *>(malloc(out.cap));
    if (!out.data) { expect("allocate indexed buffer", false); return; }
    for (int pass = 0; pass < 6; ++pass)
    {
        src[0] = pass == 1 || pass == 2 || pass == 4;
        changed[0] = 1;
        changed[20] = pass == 1;
        if (changed[20]) src[20 * 4096 + 1] ^= 55;
        // The last growth has no spare room. It must take the fallback.
        if (pass == 4) out.cap = out.len;
        out.len = 0;
        out.has_raw_bytes = false;
        SaveBufferOwner walk;
        SaveError err{};
        expect("encode changing prefix", save_encode_indexed(&out, &root, src.data(), &err, index.get()) == SVR_Ok);
        expect("canonical prefix", save_encode_record_walk(&walk, &root, src.data(), SVM_Save, &err) == SVR_Ok);
        expect("same bytes and raw flags", walk.len == out.len && walk.has_raw_bytes && out.has_raw_bytes &&
            !memcmp(walk.data, out.data, walk.len));
        const char *shift = getenv("KFX_SAVE_SHIFT");
        if (!shift && local_defaults) shift = "1";
        if (pass == 1 && shift && !strcmp(shift, "1") && index->count)
            expect("reuse intact suffix around a dirty group", index->shifted && index->reused == 2 * 2048 * 14);
        if (pass == 4) expect("no slack fallback", index->shifted == 0);
    }
}

static void test_available_flags(bool local_defaults)
{
    const SaveFieldDesc flags[] = {{"available", 0, 2000, {2000}, SV_BOOL8}};
    const SaveStructDesc creature = {"Creature", 2000, 1, flags};
    const SaveFieldDesc field[] = {{"creature", 0, 2000, {}, SV_STRUCT, 0, &creature}};
    const SaveStructDesc root = {"Root", 2000, 1, field};
    std::vector<uint8_t> values(2000);
    for (size_t i = 0; i < values.size(); ++i) values[i] = static_cast<uint8_t>(i);
    for (unsigned cap : {16u, 2000u})
    {
        auto index = std::make_unique<SaveRecordIndex>();
        index->local_defaults = local_defaults;
        SaveBufferOwner out;
        out.cap = cap;
        out.data = static_cast<uint8_t *>(malloc(out.cap));
        if (!out.data) { expect("allocate flag buffer", false); return; }
        SaveError err{};
        expect("encode flags", save_encode_indexed(&out, &root, values.data(), &err, index.get()) == SVR_Ok);
        const char *bulk = getenv("KFX_SAVE_BOOL");
        if (!bulk && local_defaults) bulk = "1";
        const bool fast = bulk && !strcmp(bulk, "1") && cap == values.size();
        expect("bulk flags only with space", index->normalized == (fast ? values.size() : 0));
        bool same = out.len == values.size() && !out.has_raw_bytes;
        for (size_t i = 0; same && i < values.size(); ++i) same = out.data[i] == (values[i] != 0);
        expect("canonical boolean array", same);
    }
}

// Same owner bytes, different selection from external object settings.
static int64_t selected_member;
static int64_t test_select(const void *owner)
{
    return static_cast<const uint8_t *>(owner)[0] == 99 ? 2 : selected_member;
}

static void test_thing_groups(bool local_defaults)
{
    const SaveUnionMember arms[] = {
        {"short", nullptr, 1, false, 1, {1}},
        {"long", nullptr, 2, true, 1, {2}},
    };
    const SaveUnionDesc choice = {nullptr, "thing_arm", 2, arms};
    const SaveFieldDesc member[] = {{"payload", 0, 2, {}, SV_UNION, 0, nullptr, &choice}};
    const SaveStructDesc thing = {"Thing", 256, 1, member};
    const SaveFieldDesc tail[] = {{"data", 0, 1, {}, SV_U8}};
    const SaveStructDesc cell = {"Cell", 256, 1, tail};
    const SaveFieldDesc array[] = {
        {"things_data", 0, 65536, {256}, SV_STRUCT, 0, &thing},
        {"cells", 65536, 131072, {512}, SV_STRUCT, 0, &cell},
    };
    const SaveStructDesc root = {"Root", 196608, 2, array};
    std::vector<uint8_t> input(root.size, 33);
    auto index = std::make_unique<SaveRecordIndex>();
    index->local_defaults = local_defaults;
    uint8_t dirty[48]{};
    index->changed = dirty;
    SaveBufferOwner out;
    out.cap = 4096;
    out.data = static_cast<uint8_t *>(malloc(out.cap));
    if (!out.data) { expect("allocate Thing buffer", false); return; }
    save_register_union_selector("thing_arm", test_select);
    const char *mode = getenv("KFX_SAVE_THINGS");
    if (!mode && local_defaults) mode = "1";
    const bool enabled = mode && (!strcmp(mode, "1") || !strcmp(mode, "2"));
    int pass = 0;
    for (int key : {1, 1, 2, 2, 2, 255, 255, -1, 1, 1, 1, 1})
    {
        selected_member = key;
        dirty[0] = pass == 4 || pass >= 9;
        if (pass == 4) input[0] ^= 17;
        if (pass >= 9) input[0] = pass == 10 ? 33 : 99;
        if (pass == 11) out.cap = out.len + 1; // no space for the archive

        SaveError err{};
        SaveBufferOwner walk;
        out.len = 0;
        out.has_raw_bytes = false;
        expect("indexed Thing selection", save_encode_indexed(&out, &root, input.data(), &err, index.get()) == SVR_Ok);
        expect("Thing reference", save_encode_record_walk(&walk, &root, input.data(), SVM_Save, &err) == SVR_Ok);
        expect("Thing bytes and flags", walk.len == out.len && walk.has_raw_bytes == out.has_raw_bytes &&
            !memcmp(walk.data, out.data, out.len));
        if (enabled && pass == 9)
            expect("first group grew, retain intact suffix", index->thing_reused + 2 == index->thing_checked);
        else if (pass >= 9)
            expect("changed length and bounded scratch", index->thing_reused < index->thing_checked || !enabled);
        else if (!enabled || (pass != 1 && pass != 3 && pass != 4))
            expect("invalidate changed or unrepresentable selector", !index->thing_reused);
        else
            expect("reuse only clean Thing groups", index->thing_checked > 1 &&
                index->thing_reused == index->thing_checked - dirty[0]);
        ++pass;
    }
}

int main()
{
    // Exercise both standalone encoding and the local autosave defaults.
    for (bool local : {false, true})
    {
        test_available_flags(local);
        test_indexed_prefix(local);
    }
    test_game_frames();
    test_high_scores();
    test_continue_files();
    test_whole_files();
    test_keep_unreadable();
    test_thing_groups(false);
    test_thing_groups(true);
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
