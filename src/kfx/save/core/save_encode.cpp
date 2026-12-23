/******************************************************************************/
/** @file save_encode.cpp
 *     Encodes a struct into a record using its field table.
 */
/******************************************************************************/
#include "save_schema.h"
#include "kfx/LocalPerformance.h"
#include "save_internal.h"

#include <array>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <memory>

#include <algorithm>
#include <chrono>
#include <map>
/******************************************************************************/
/** Raw memory that is all zero reads the same in either byte order, so it needs no flag. */
static void note_raw_bytes(struct SaveBuffer *out, const uint8_t *bytes, uint32_t length)
{
    for (uint32_t index = 0; index < length; index++)
    {
        if (bytes[index] != 0)
        {
            out->has_raw_bytes = true;
            return;
        }
    }
}

/* Zero elements (singleplayer pass, 2026-11-28): most of the game's big arrays of structs are unused slots, all zero
 * bytes in memory (8,192 creature controls of 11 KB, 32,767 things). An all-zero element is always written the same
 * way, so its bytes are worked out once per struct and mode (per record, including its nested structs) and
 * copied for every such element. The record is byte for byte what the field walk writes (KFX_SAVE_ENCCHECK=1 builds
 * every record both ways and compares them). KFX_SAVE_ZEROFAST=0: the field walk for every element, as before. */
struct ZeroImage {
    const struct SaveStructDesc *desc;
    int mode;
    bool ok;
    bool blank;
    std::vector<uint8_t> bytes;
};
/* A background save runs on a new thread. Own the cache in the record
 * writer so that every return releases it. Each entry has a stable address
 * while recursive calls add other entries. A null cache forces a full walk. */
struct CopyRun {
    uint32_t bytes = 0;
    uint32_t fields = 0;
};
using CopyPlans = std::map<const SaveStructDesc *, std::map<int, std::vector<CopyRun>>>;

/* Only collapse a nested record when its complete wire image is identical
 * to the in-memory layout. Never cross padding, a selector, a conversion,
 * a raw-flag test or a field omitted by this save mode. */
static bool direct_member(const SaveFieldDesc &f, int depth)
{
    if (!save_field_included(&f, SVM_Save) || (f.flags & SVF_RAW) ||
        f.stored_type == SV_UNION || !f.mem_size) return false;
    const uint32_t count = save_field_count(&f);
    if (!count || f.mem_size % count) return false;
    const uint32_t elem = f.mem_size / count;
    if (f.stored_type != SV_STRUCT) return save_fast_copy_ok(f.stored_type, elem);
    if (depth >= SAVE_MAX_DEPTH || !f.sub || f.sub->size != elem) return false;
    uint32_t at = 0;
    for (uint32_t i = 0; i < f.sub->field_count; ++i)
    {
        const auto &part = f.sub->fields[i];
        if (part.offset != at || part.mem_size > elem - at || !direct_member(part, depth + 1))
            return false;
        at += part.mem_size;
    }
    return at == elem;
}

static const CopyRun *copy_runs(CopyPlans &plans, const SaveStructDesc *desc, int depth)
{
    auto &runs = plans[desc][depth];
    if (!runs.empty()) return runs.data();
    runs.resize(desc->field_count);
    for (uint32_t i = 0; i < desc->field_count;)
    {
        const uint32_t start = desc->fields[i].offset;
        CopyRun &run = runs[i];
        while (i < desc->field_count)
        {
            const auto &f = desc->fields[i];
            if (f.offset != start + run.bytes || f.offset > desc->size ||
                f.mem_size > desc->size - f.offset || !direct_member(f, depth)) break;
            run.bytes += f.mem_size;
            ++run.fields;
            ++i;
        }
        if (!run.fields) ++i;
    }
    return runs.data();
}

struct ZeroImages {
    CopyPlans *plans = nullptr;
    bool bulk_flags = false;
    uint32_t normalized = 0;
    std::vector<std::unique_ptr<ZeroImage>> entries;
    // Only the outer GAME buffer owns the fresh calloc reservation. The
    // recursive temporary buffers must still write every byte themselves.
    SaveBuffer *fresh = nullptr;
    uint32_t zero_end = 0;
    uint32_t skipped = 0;
};

static enum SaveResult encode_struct(struct SaveBuffer *out, const struct SaveStructDesc *desc, const uint8_t *src,
    enum SaveMode mode, struct SaveError *err, int depth, ZeroImages *images);

/** The bytes of a union that its member in use doesn't cover. They are stored as they are in memory, and only
 *  when something is in them, so the bytes of a member that was picked wrongly are not lost. */
static enum SaveResult encode_member_tail(struct SaveBuffer *out, const struct SaveFieldDesc *field,
    const struct SaveStructDesc *member_table, const uint8_t *src, struct SaveError *err)
{
    const uint32_t region_end = field->offset + field->mem_size;
    uint32_t tail_start = save_struct_extent(member_table);
    tail_start = std::max(tail_start, field->offset);
    tail_start = std::min(tail_start, region_end);
    uint32_t tail_length = region_end - tail_start;
    bool has_bytes = false;
    for (uint32_t index = 0; index < tail_length; index++)
        has_bytes = has_bytes || (src[tail_start + index] != 0);
    if (has_bytes && (tail_length > 0xFFFF))
        return save_fail(err, SVR_Unsupported, "%s: the bytes of a union past its member don't fit", field->name);
    if (!has_bytes)
        tail_length = 0;
    int failed = save_buf_u16(out, static_cast<uint16_t>(tail_length));
    if (tail_length > 0)
    {
        failed |= save_buf_u16(out, static_cast<uint16_t>(tail_start - field->offset));
        failed |= save_buf_append(out, src + tail_start, tail_length);
        out->has_raw_bytes = true;
    }
    return failed ? save_fail(err, SVR_NoMemory, "out of memory") : SVR_Ok;
}

static enum SaveResult encode_union(struct SaveBuffer *out, const struct SaveStructDesc *desc, const struct SaveFieldDesc *field,
    const uint8_t *src, enum SaveMode mode, struct SaveError *err, int depth, ZeroImages *images)
{
    const struct SaveUnionDesc *union_desc = field->uni;
    int pick = -1;
    enum SaveResult result = save_union_pick(desc, field, src, &pick, err);
    if (result != SVR_Ok)
        return result;
    if ((pick >= 0) && (union_desc->members[pick].sub == nullptr) && (union_desc->members[pick].raw_size == 0))
        pick = -1;
    if (save_buf_u8(out, static_cast<uint8_t>(pick + 1)) != 0)
        return save_fail(err, SVR_NoMemory, "out of memory");
    if (pick < 0)
        return SVR_Ok;
    if (union_desc->members[pick].sub != nullptr)
    {
        result = encode_struct(out, union_desc->members[pick].sub, src, mode, err, depth + 1, images);
        if (result != SVR_Ok)
            return result;
        return encode_member_tail(out, field, union_desc->members[pick].sub, src, err);
    }
    note_raw_bytes(out, src + field->offset, union_desc->members[pick].raw_size);
    if (save_buf_append(out, src + field->offset, union_desc->members[pick].raw_size) != 0)
        return save_fail(err, SVR_NoMemory, "out of memory");
    return SVR_Ok;
}

static bool zero_fast_on(void)
{
    static const bool enabled = [] {
        const char *v = getenv("KFX_SAVE_ZEROFAST");
        return (v == nullptr) || (strcmp(v, "0") != 0);
    }();
    return enabled;
}

static bool bytes_all_zero(const uint8_t *p, size_t n)
{
    size_t i = 0;
    for (; (i < n) && ((reinterpret_cast<uintptr_t>(p + i) & 7) != 0); i++)
        if (p[i] != 0)
            return false;
    for (; i + 32 <= n; i += 32)
    {
        uint64_t a, b, c, d;
        memcpy(&a, p + i, 8); memcpy(&b, p + i + 8, 8); memcpy(&c, p + i + 16, 8); memcpy(&d, p + i + 24, 8);
        if ((a | b | c | d) != 0)
            return false;
    }
    for (; i < n; i++)
        if (p[i] != 0)
            return false;
    return true;
}

static const ZeroImage *zero_image_of(const struct SaveStructDesc *desc, uint32_t elem, enum SaveMode mode, int depth, ZeroImages &images)
{
    for (const auto &zp : images.entries)
        if ((zp->desc == desc) && (zp->mode == static_cast<int>(mode)))
            return zp->ok ? zp.get() : nullptr;
    auto holder = std::make_unique<ZeroImage>();
    ZeroImage &z = *holder;
    z.desc = desc;
    z.mode = static_cast<int>(mode);
    z.ok = false;
    std::vector<uint8_t> zeros(std::max<uint32_t>(elem, desc->size), 0);
    struct SaveBuffer tmp;
    memset(&tmp, 0, sizeof(tmp));
    struct SaveError e;
    if ((encode_struct(&tmp, desc, zeros.data(), mode, &e, depth, &images) == SVR_Ok) && !tmp.has_raw_bytes)
    {
        z.bytes.assign(tmp.data, tmp.data + tmp.len);
        z.blank = bytes_all_zero(tmp.data, tmp.len);
        z.ok = true;
    }
    save_buf_free(&tmp);
    const ZeroImage *made = z.ok ? holder.get() : nullptr;
    images.entries.push_back(std::move(holder));
    return made;
}

static enum SaveResult encode_struct(struct SaveBuffer *out, const struct SaveStructDesc *desc, const uint8_t *src,
    enum SaveMode mode, struct SaveError *err, int depth, ZeroImages *images)
{
    if (depth > SAVE_MAX_DEPTH)
        return save_fail(err, SVR_Unsupported, "%s: structs nest too deeply", desc->name);
    // The depth-zero descriptor for an indexed group is temporary. Never
    // cache its address. Nested descriptors are stable for the entire walk.
    const CopyRun *runs = images && images->plans && depth > 0
        ? copy_runs(*images->plans, desc, depth) : nullptr;
    for (uint32_t field_index = 0; field_index < desc->field_count; field_index++)
    {
        const struct SaveFieldDesc *field = &desc->fields[field_index];
        if (runs && runs[field_index].fields)
        {
            const CopyRun &run = runs[field_index];
            if (save_buf_append(out, src + field->offset, run.bytes) != 0)
                return save_fail(err, SVR_NoMemory, "out of memory");
            field_index += run.fields - 1;
            continue;
        }
        if (!save_field_included(field, mode))
            continue;
        const uint32_t count = save_field_count(field);
        const uint32_t elem = field->mem_size / count;
        const uint8_t *bytes = src + field->offset;
        if (field->flags & SVF_RAW)
            note_raw_bytes(out, bytes, field->mem_size);
        if (field->stored_type == SV_UNION)
        {
            const enum SaveResult result = encode_union(out, desc, field, src, mode, err, depth, images);
            if (result != SVR_Ok)
                return result;
            continue;
        }
        if (field->stored_type == SV_STRUCT)
        {
            const ZeroImage *zi = ((count >= 4) && (images != nullptr))
                ? zero_image_of(field->sub, elem, mode, depth + 1, *images) : nullptr;
            for (uint32_t index = 0; index < count; index++)
            {
                const uint8_t *eb = bytes + (static_cast<size_t>(index) * elem);
                // Only skip complete, known-zero images. A zero in-memory
                // object can encode to nonzero selector bytes. Keep that walk.
                if (zi && zi->blank && images->fresh == out && elem && elem <= 65536 &&
                    out->len < images->zero_end && !zi->bytes.empty())
                {
                    const uint32_t width = static_cast<uint32_t>(zi->bytes.size());
                    const uint32_t room = (images->zero_end - out->len) / width;
                    const uint32_t batch = std::min({count - index, room, 65536u / elem});
                    if (batch && bytes_all_zero(eb, batch * elem))
                    {
                        const uint32_t bytes_written = batch * width;
                        out->len += bytes_written;
                        images->skipped += bytes_written;
                        index += batch - 1;
                        continue;
                    }
                }
                if ((zi != nullptr) && bytes_all_zero(eb, elem))
                {
                    if (save_buf_append(out, zi->bytes.data(), static_cast<uint32_t>(zi->bytes.size())) != 0)
                        return save_fail(err, SVR_NoMemory, "out of memory");
                    continue;
                }
                const enum SaveResult result = encode_struct(out, field->sub, eb, mode, err, depth + 1, images);
                if (result != SVR_Ok)
                    return result;
            }
            continue;
        }
        // CreatureControl contains 2,000 such flags. Reserve the output
        // once, retaining the canonical zero/nonzero conversion even for
        // values other than 0 and 1. Short buffers use the growing writer.
        if (images && images->bulk_flags && field->stored_type == SV_BOOL8 &&
            elem == 1 && count >= 16 && out->len <= out->cap && count <= out->cap - out->len)
        {
            uint8_t *dst = out->data + out->len;
            for (uint32_t i = 0; i < count; ++i)
                dst[i] = bytes[i] != 0;
            out->len += count;
            if (depth == 1) images->normalized += count;
            continue;
        }
        if (save_fast_copy_ok(field->stored_type, elem))
        {
            if (save_buf_append(out, bytes, count * elem) != 0)
                return save_fail(err, SVR_NoMemory, "out of memory");
            continue;
        }
        const uint32_t stored_size = save_stored_size(field->stored_type);
        for (uint32_t index = 0; index < count; index++)
        {
            struct SaveValue value;
            std::array<uint8_t, 8> tmp;
            if (save_value_load_mem(bytes + (static_cast<size_t>(index) * elem), elem, field->stored_type, &value) != 0)
                return save_fail(err, SVR_Unsupported, "%s.%s: can't read a %u byte member as %s", desc->name, field->name,
                    static_cast<unsigned>(elem), save_stored_name(field->stored_type));
            if (save_value_store_le(tmp.data(), field->stored_type, &value, (field->flags & SVF_CLAMP) != 0) < 0)
                return save_fail(err, SVR_Unsupported, "%s.%s: value doesn't fit %s", desc->name, field->name,
                    save_stored_name(field->stored_type));
            if (save_buf_append(out, tmp.data(), stored_size) != 0)
                return save_fail(err, SVR_NoMemory, "out of memory");
        }
    }
    return SVR_Ok;
}

enum SaveResult save_encode_record(struct SaveBuffer *out, const struct SaveStructDesc *desc, const void *src,
    enum SaveMode mode, struct SaveError *err)
{
    ZeroImages images;
    return encode_struct(out, desc, static_cast<const uint8_t *>(src), mode, err, 0, zero_fast_on() ? &images : nullptr);
}

/* A selector may consult live configuration (e.g. the Thing object genre).
 * Only index records whose output depends entirely on the copied bytes. */
static bool self_contained(const SaveStructDesc *desc, int depth)
{
    if (depth > SAVE_MAX_DEPTH)
        return false;
    for (uint32_t i = 0; i < desc->field_count; ++i)
    {
        const SaveFieldDesc &field = desc->fields[i];
        if (!save_field_included(&field, SVM_Save)) continue;
        if (field.stored_type == SV_STRUCT && !self_contained(field.sub, depth + 1))
            return false;
        if (field.stored_type != SV_UNION) continue;
        if (field.uni->selector) return false;
        for (uint32_t m = 0; m < field.uni->member_count; ++m)
        {
            const SaveStructDesc *sub = field.uni->members[m].sub;
            if (sub && !self_contained(sub, depth + 1)) return false;
        }
    }
    return true;
}

// Allow precisely one top-level selector on Thing. If the schema gains
// another external dependency, keep walking the complete array.
static SaveUnionSelector thing_selector(const SaveStructDesc *desc)
{
    SaveUnionSelector select = nullptr;
    for (uint32_t i = 0; i < desc->field_count; ++i)
    {
        const auto &f = desc->fields[i];
        if (!save_field_included(&f, SVM_Save)) continue;
        if (f.stored_type == SV_STRUCT && !self_contained(f.sub, 2)) return nullptr;
        if (f.stored_type != SV_UNION) continue;
        if (select || !f.uni->selector || strcmp(f.uni->selector, "thing_arm")) return nullptr;
        select = save_find_union_selector(f.uni->selector);
        if (!select) return nullptr;
        for (uint32_t m = 0; m < f.uni->member_count; ++m)
        {
            const auto *sub = f.uni->members[m].sub;
            if (sub && !self_contained(sub, 2)) return nullptr;
        }
    }
    return select;
}

enum SaveResult save_encode_indexed(SaveBuffer *out, const SaveStructDesc *desc, const void *src,
    SaveError *err, SaveRecordIndex *index)
{
    const char *things = kfx_perf_option("KFX_SAVE_THINGS", "1", index->local_defaults);
    const uint32_t target = things && !strcmp(things, "1") ? 4096u :
        things && !strcmp(things, "2") ? 32768u : 0u;
    const uint32_t prior_group = index->thing_group;
    index->thing_group = index->thing_checked = index->thing_reused = 0;
    uint32_t previous = index->count <= sizeof(index->spans) / sizeof(index->spans[0]) ? index->count : 0;
    index->count = index->reused = index->moved = index->shifted = index->normalized = 0;
    if (!zero_fast_on() || !out->data || out->len || index->length > out->cap)
        return save_encode_record(out, desc, src, SVM_Save, err);
    // A top-level union must retain access to its full discriminator table.
    for (uint32_t i = 0; i < desc->field_count; ++i)
        if (desc->fields[i].stored_type == SV_UNION)
            return save_encode_record(out, desc, src, SVM_Save, err);
    ZeroImages images;
    CopyPlans plans;
    const char *fast = kfx_perf_option("KFX_SAVE_RUNS", "1", index->local_defaults);
    if (fast && !strcmp(fast, "1")) images.plans = &plans;
    const char *flags = kfx_perf_option("KFX_SAVE_BOOL", "1", index->local_defaults);
    images.bulk_flags = flags && !strcmp(flags, "1");
    const char *shift = kfx_perf_option("KFX_SAVE_SHIFT", "1", index->local_defaults);
    const bool allow_shift = shift && !strcmp(shift, "1");
    using Clock = std::chrono::steady_clock;
    uint32_t slot = 0;
    for (uint32_t i = 0; i < desc->field_count; ++i)
    {
        const SaveFieldDesc &field = desc->fields[i];
        if (!save_field_included(&field, SVM_Save)) continue;
        const auto begin = index->profile ? Clock::now() : Clock::time_point{};
        const uint32_t initial = out->len, reused = index->reused;
        const uint32_t count = save_field_count(&field);
        const uint32_t elem = field.mem_size / count;
        const bool array = field.stored_type == SV_STRUCT && field.mem_size >= 4096 &&
            elem && elem * count == field.mem_size && field.sub->size <= elem;
        SaveUnionSelector select = nullptr;
        if (array && !strcmp(field.name, "things_data"))
        {
            if (target && count <= sizeof(index->thing_keys) && !strcmp(field.sub->name, "Thing"))
                select = thing_selector(field.sub);
            index->thing_group = select ? target : 0;
            // A different grouping changes all following span indices.
            if (prior_group != index->thing_group) previous = 0;
        }
        const bool cache = array && (select || self_contained(field.sub, 1));
        // Keep at least four slots together so the cold walk still uses
        // zero images for the large, mostly empty creature control array.
        const uint32_t group = cache ? std::max(4u, (select ? target : 32768u) / elem) : count;
        // A growing Thing can overtake the next group repeatedly. Keep
        // the surviving Thing bytes in unused output capacity, leaving
        // the one full suffix shift for the map after the last Thing.
        uint32_t archived = 0, archive_end = 0;
        const uint32_t groups = count / group + (count % group != 0);
        const uint32_t after = slot + groups;
        for (uint32_t first = 0; first < count; first += group)
        {
            SaveFieldDesc part = field;
            if (group < count)
            {
                part.offset += first * elem;
                part.dims[0] = std::min(group, count - first);
                part.dims[1] = part.dims[2] = 0;
                part.mem_size = part.dims[0] * elem;
            }
            SaveRecordSpan *span = cache && slot < sizeof(index->spans)/sizeof(index->spans[0])
                ? &index->spans[slot++] : nullptr;
            const uint32_t start = out->len;
            const bool earlier_raw = out->has_raw_bytes;
            out->has_raw_bytes = false;
            // A variable-width prefix may have overwritten this group's
            // first bytes. Rewrite this group, but protect the intact suffix
            // before the rewrite reaches it. At most one right shift per
            // record. Insufficient headroom simply keeps the original walk.
            if (select && span && !archived && slot < after && after <= previous &&
                start > span->start && start <= index->length && index->length <= out->cap)
            {
                const auto &last = index->spans[after - 1];
                const uint32_t next = index->spans[slot].start;
                if (start <= next && next <= last.start && last.start <= index->length &&
                    last.size <= index->length - last.start)
                {
                    const uint32_t end = last.start + last.size;
                    if (end - next <= out->cap - index->length)
                    {
                        memcpy(out->data + index->length, out->data + next, end - next);
                        archived = next;
                        archive_end = end;
                    }
                }
            }
            if (!select && allow_shift && !index->shifted && span && slot < previous && start > span->start)
            {
                const uint32_t growth = start - span->start;
                const uint32_t next = index->spans[slot].start;
                if (start <= next && next < index->length && growth <= out->cap - index->length)
                {
                    bool ordered = true;
                    for (uint32_t k = slot; k < previous && ordered; ++k)
                    {
                        const auto &s = index->spans[k];
                        ordered = s.start >= next && s.start <= index->length && s.size <= index->length - s.start;
                    }
                    if (ordered)
                    {
                        index->shifted = index->length - next;
                        memmove(out->data + next + growth, out->data + next, index->shifted);
                        for (uint32_t k = slot; k < previous; ++k)
                            index->spans[k].start += growth;
                        index->length += growth;
                    }
                }
            }
            bool same_selection = true;
            if (select)
            {
                const auto *bytes = static_cast<const uint8_t *>(src) + field.offset;
                for (uint32_t k = first; k < std::min(count, first + group); ++k)
                {
                    const int64_t key = select(bytes + static_cast<size_t>(k) * elem);
                    // 255 is uncacheable, even on consecutive out-of-range results.
                    if (key < 0 || key >= 255 || key != index->thing_keys[k]) same_selection = false;
                    index->thing_keys[k] = key >= 0 && key < 255 ? static_cast<uint8_t>(key) : 255;
                }
                ++index->thing_checked;
            }
            const bool unchanged = same_selection && span && slot <= previous && span->start <= index->length &&
                span->size <= index->length - span->start &&
                !memchr(index->changed + part.offset / 4096, 1,
                    (part.offset + part.mem_size - 1) / 4096 - part.offset / 4096 + 1);
            // Never trust archived bytes after output growth reaches
            // the scratch area. The regular encoder is always available.
            const bool from_archive = unchanged && archived && span->start >= archived &&
                span->start <= archive_end && span->size <= archive_end - span->start &&
                start <= index->length && span->size <= index->length - start;
            if (unchanged && (start <= span->start || from_archive))
            {
                const uint32_t source = from_archive ? index->length + (span->start - archived) : span->start;
                if (start != source)
                {
                    memmove(out->data + start, out->data + source, span->size);
                    index->moved += span->size;
                }
                out->len += span->size;
                index->reused += span->size;
                if (select) ++index->thing_reused;
                out->has_raw_bytes = span->raw;
            }
            else
            {
                const SaveStructDesc single = {desc->name, desc->size, 1, &part};
                const auto result = encode_struct(out, &single, static_cast<const uint8_t *>(src),
                    SVM_Save, err, 0, &images);
                if (result != SVR_Ok) return result;
            }
            if (span)
            {
                const uint32_t size = out->len - start;
                *span = {start, size, out->has_raw_bytes, unchanged && size == span->size};
            }
            out->has_raw_bytes |= earlier_raw;
        }
        if (index->profile)
        {
            const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - begin).count();
            index->profile(field.name, out->len - initial, index->reused - reused, ns);
        }
    }
    index->normalized = images.normalized;
    index->count = slot;
    index->length = out->len;
    return SVR_Ok;
}

enum SaveResult save_encode_reserved(struct SaveBuffer *out, const struct SaveStructDesc *desc, const void *src,
    enum SaveMode mode, struct SaveError *err, uint32_t *skipped)
{
    *skipped = 0;
    if (!zero_fast_on() || out->data || out->len || out->cap)
        return save_encode_record(out, desc, src, mode, err);
    ZeroImages images;
    const uint32_t reserve = 128u << 20;
    out->data = static_cast<uint8_t *>(calloc(1, reserve));
    if (out->data)
    {
        out->cap = reserve;
        images.fresh = out;
        images.zero_end = reserve;
    }
    const auto result = encode_struct(out, desc, static_cast<const uint8_t *>(src), mode, err, 0, &images);
    *skipped = images.skipped;
    return result;
}

enum SaveResult save_encode_record_walk(struct SaveBuffer *out, const struct SaveStructDesc *desc, const void *src,
    enum SaveMode mode, struct SaveError *err)
{
    return encode_struct(out, desc, static_cast<const uint8_t *>(src), mode, err, 0, nullptr);
}
