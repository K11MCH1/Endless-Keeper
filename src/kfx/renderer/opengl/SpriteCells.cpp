/******************************************************************************/
/** @file SpriteCells.cpp
 *     Endless Keeper (2026-12-03): see SpriteCells.h.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "kfx/renderer/opengl/SpriteCells.h"
#include <algorithm>
#include <SDL3/SDL_timer.h>
#include "post_inc.h"

SpriteCells::Timer::Timer(SpriteCells& cells, Stage stage, bool take)
    : sample(cells.m_profile && take ? &cells.m_stats.stage[stage] : nullptr),
      start(sample ? SDL_GetTicksNS() : 0)
{
}

SpriteCells::Timer::~Timer()
{
    if (!sample) return;
    const uint64_t elapsed = SDL_GetTicksNS() - start;
    ++sample->calls;
    sample->ns += elapsed;
    sample->peak = std::max(sample->peak, elapsed);
}

static inline int32_t first_set_bit(uint64_t v)
{
#if defined(__GNUC__) || defined(__clang__)
    return __builtin_ctzll(v);
#else
    int32_t n = 0;
    while ((v & 1u) == 0u)
    {
        v >>= 1;
        n++;
    }
    return n;
#endif
}

/** Cells col .. col+cols-1 of a row, as a mask. */
static inline uint64_t span_mask(int32_t col, int32_t cols)
{
    const uint64_t run = (cols >= 64) ? ~0ull : ((1ull << cols) - 1ull);
    return run << col;
}

void SpriteCells::clear_page(Page& p) const
{
    /* outside the usable corner (the test hook) counts as taken */
    const uint64_t outside = (m_usable >= k_cells) ? 0ull : ~span_mask(0, m_usable);
    for (int32_t r = 0; r < k_cells; ++r)
        p.busy[r] = (r < m_usable) ? outside : ~0ull;
    p.used = 0;
    std::fill_n(p.failed_height, k_cells, 0);
}

void SpriteCells::Reset(int32_t pages)
{
    m_occupied = 0;
    m_direct.assign((m_features & Direct) && pages > 0 ? k_slots : 0, nullptr);
    m_recent_valid = false;
    m_frames.clear();
    if (m_profile) m_stats.peak_pages = std::max(m_stats.peak_pages, pages);
    m_drop_order.clear();
    m_drop_order_pass = ~0ull;
    m_refused_pass = ~0ull;
    m_pages.assign((size_t)std::max<int32_t>(pages, 0), Page());
    for (Page& p : m_pages)
        clear_page(p);
}

void SpriteCells::Grow(int32_t pages)
{
    const int32_t first = Pages();
    if (pages <= first || pages > m_most_pages) return;
    m_pages.resize(pages);
    for (int32_t i = first; i < pages; ++i) clear_page(m_pages[i]);
    m_refused_pass = ~0ull;
    if (m_profile) m_stats.peak_pages = std::max(m_stats.peak_pages, pages);
}

void SpriteCells::SetMostPages(int32_t pages)
{
    m_most_pages = std::min<int32_t>(std::max<int32_t>(pages, 1), k_most_pages);
}

void SpriteCells::SetUsableTexels(int32_t texels)
{
    m_usable = std::min<int32_t>(std::max<int32_t>(texels / k_cell_texels, 2), k_cells);
    for (Page& p : m_pages)   // (only meant before any frame is stored)
        clear_page(p);
}

double SpriteCells::UsedShare() const
{
    if (m_pages.empty())
        return 0.0;
    int64_t used = 0;
    for (const Page& p : m_pages)
        used += p.used;
    return (double)used / ((double)m_pages.size() * m_usable * m_usable);
}

double SpriteCells::ShareDrawnSince(uint64_t pass) const
{
    if (m_pages.empty())
        return 0.0;
    // Between window changes only a store, a drop or a draw crossing
    // the threshold changes the numerator. A different window (including
    // the longer shrink window) always starts from a fresh count.
    if (!m_recent_valid || m_since != pass)
    {
        m_recent = 0;
        for (const auto& kv : m_frames)
            if (kv.second.pass >= pass)
                m_recent += (int64_t)kv.second.cols * kv.second.rows;
        m_since = pass;
        m_recent_valid = (m_features & Recent) != 0;
        if (m_profile) { ++m_stats.scans; m_stats.visited += m_frames.size(); }
    }
    return (double)m_recent / ((double)m_pages.size() * m_usable * m_usable);
}

bool SpriteCells::Lookup(int32_t sprite_id, uint64_t pass, int32_t& place, bool& darkens)
{
    // Sample one lookup in 64. Clock reads on every cache hit can
    // cost more than the lookup itself.
    Timer timing(*this, LookupTime, m_profile && ((m_stats.lookups++ & 63) == 0));
    // The map owns the entries. Rehash preserves pointers, erase and
    // Reset invalidate them explicitly. Collisions always check the full ID.
    Entry* entry = m_direct.empty() ? nullptr : m_direct[slot(sprite_id)];
    if (!entry || entry->first != sprite_id)
    {
        auto it = m_frames.find(sprite_id);
        if (it == m_frames.end()) return false;
        entry = &*it;
        if (!m_direct.empty()) m_direct[slot(sprite_id)] = entry;
    }
    else if (m_profile) ++m_stats.direct;
    Frame& f = entry->second;
    if (m_recent_valid && (f.pass >= m_since) != (pass >= m_since))
        m_recent += (pass >= m_since ? 1 : -1) * f.cols * f.rows;
    f.pass = pass;
    place = PlaceOf(f.page, f.col, f.row);
    darkens = f.darkens;
    m_counts.found++;
    return true;
}

bool SpriteCells::fit(Page& p, int32_t cols, int32_t rows, int32_t& col, int32_t& row)
{
    if (m_features & Packing)
    {
        const int32_t failed = p.failed_height[cols - 1];
        if ((failed && rows >= failed) || m_usable * m_usable - p.used < cols * rows)
        {
            if (m_profile) ++m_stats.skipped;
            return false;
        }
    }
    if (m_profile) ++m_stats.searched;
    if (find_block(p, cols, rows, col, row)) return true;
    if (m_features & Packing) p.failed_height[cols - 1] = static_cast<uint8_t>(rows);
    return false;
}

bool SpriteCells::find_block(const Page& p, int32_t cols, int32_t rows, int32_t& col, int32_t& row)
{
    // starts[r]: bit c is set when cells c .. c+cols-1 of row r are all free (shifting brings in taken-looking
    // zeros from the top, so a block never runs past the page's edge)
    uint64_t starts[k_cells];
    for (int32_t r = 0; r < k_cells; ++r)
    {
        const uint64_t free_cells = ~p.busy[r];
        uint64_t s = free_cells;
        for (int32_t k = 1; (k < cols) && (s != 0u); ++k)
            s &= free_cells >> k;
        starts[r] = s;
    }
    for (int32_t r = 0; r + rows <= k_cells; ++r)
    {
        uint64_t s = starts[r];
        for (int32_t k = 1; (k < rows) && (s != 0u); ++k)
            s &= starts[r + k];
        if (s != 0u)
        {
            col = first_set_bit(s);
            row = r;
            return true;
        }
    }
    return false;
}

void SpriteCells::mark(Page& p, const Frame& f, bool taken)
{
    const uint64_t m = span_mask(f.col, f.cols);
    for (int32_t r = f.row; r < f.row + f.rows; ++r)
        p.busy[r] = taken ? (p.busy[r] | m) : (p.busy[r] & ~m);
    p.used += (taken ? 1 : -1) * f.cols * f.rows;
}

int32_t SpriteCells::settle(int32_t sprite_id, int32_t page, int32_t col, int32_t row, int32_t cols, int32_t rows,
                            uint64_t pass, bool darkens)
{
    const Frame f = { page, col, row, cols, rows, pass, darkens };
    if (!m_pages[page].used)
        m_peak = std::max(m_peak, ++m_occupied);
    mark(m_pages[page], f, true);
    // Store is called after a lookup miss.
    auto it = m_frames.insert_or_assign(sprite_id, f).first;
    if (!m_direct.empty()) m_direct[slot(sprite_id)] = &*it;
    if (m_recent_valid && pass >= m_since) m_recent += cols * rows;
    m_counts.stored++;
    return PlaceOf(page, col, row);
}

bool SpriteCells::drop_for(int32_t cols, int32_t rows, uint64_t pass, int32_t& page, int32_t& col, int32_t& row)
{
    // the frames not drawn in this pass, least lately drawn first (made at the first drop of a pass; a frame drawn
    // or stored since has this pass's number and is passed over, one dropped already is gone)
    if (m_drop_order_pass != pass)
    {
        m_drop_order.clear();
        m_drop_order.reserve(m_frames.size());
        for (const auto& kv : m_frames)
            if (kv.second.pass < pass)
                m_drop_order.emplace_back(kv.second.pass, kv.first);
        std::sort(m_drop_order.begin(), m_drop_order.end());
        m_drop_next = 0;
        m_drop_order_pass = pass;
    }
    while (m_drop_next < m_drop_order.size())
    {
        const int32_t id = m_drop_order[m_drop_next++].second;
        auto it = m_frames.find(id);
        if ((it == m_frames.end()) || (it->second.pass >= pass))
            continue;
        const int32_t pg = it->second.page;
        mark(m_pages[pg], it->second, false);
        if (!m_pages[pg].used)
            --m_occupied;
        if (m_features & Packing) std::fill_n(m_pages[pg].failed_height, k_cells, 0);
        if (m_recent_valid && it->second.pass >= m_since)
            m_recent -= it->second.cols * it->second.rows;
        if (!m_direct.empty() && m_direct[slot(id)] == &*it)
            m_direct[slot(id)] = nullptr;
        m_frames.erase(it);
        m_counts.dropped++;
        m_drop_pass = pass;
        if (fit(m_pages[pg], cols, rows, col, row))
        {
            page = pg;
            return true;
        }
    }
    return false;
}

SpriteCells::Outcome SpriteCells::Store(int32_t sprite_id, int32_t w, int32_t h, uint64_t pass, bool darkens,
                                        int32_t& place)
{
    Timer timing(*this, Place);
    if (w <= 0 || h <= 0 || w > k_page_texels || h > k_page_texels) return Outcome::Oversized;
    const int32_t cols = (w + k_cell_texels - 1) / k_cell_texels;
    const int32_t rows = (h + k_cell_texels - 1) / k_cell_texels;
    if ((cols > m_usable) || (rows > m_usable))
        return Outcome::Oversized;
    if ((m_refused_pass == pass) && (cols >= m_refused_cols) && (rows >= m_refused_rows))
    {
        m_counts.refused++;
        return Outcome::Full;
    }
    int32_t col = 0, row = 0;
    // the first page with room: the early pages fill up and the later ones stay free, for a smaller texture later
    for (int32_t pg = 0; pg < (int32_t)m_pages.size(); ++pg)
        if (fit(m_pages[pg], cols, rows, col, row))
        {
            place = settle(sprite_id, pg, col, row, cols, rows, pass, darkens);
            return Outcome::Stored;
        }
    int32_t pg = 0;
    if (drop_for(cols, rows, pass, pg, col, row))
    {
        place = settle(sprite_id, pg, col, row, cols, rows, pass, darkens);
        return Outcome::Stored;
    }
    m_counts.refused++;
    if ((m_refused_pass != pass) || ((cols <= m_refused_cols) && (rows <= m_refused_rows)))
    {
        m_refused_pass = pass;   // (the smallest refused so far stands for the rest of the pass)
        m_refused_cols = cols;
        m_refused_rows = rows;
    }
    return Outcome::Full;
}
