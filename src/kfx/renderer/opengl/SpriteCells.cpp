/******************************************************************************/
/** @file SpriteCells.cpp
 *     Endless Keeper (2026-12-03): see SpriteCells.h.
 */
/******************************************************************************/
#include "pre_inc.h"
#include "kfx/renderer/opengl/SpriteCells.h"
#include <algorithm>
#include "post_inc.h"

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
}

void SpriteCells::Reset(int32_t pages)
{
    m_frames.clear();
    m_drop_order.clear();
    m_drop_order_pass = ~0ull;
    m_refused_pass = ~0ull;
    m_pages.assign((size_t)std::max<int32_t>(pages, 0), Page());
    for (Page& p : m_pages)
        clear_page(p);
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
    int64_t cells = 0;
    for (const auto& kv : m_frames)
        if (kv.second.pass >= pass)
            cells += (int64_t)kv.second.cols * kv.second.rows;
    return (double)cells / ((double)m_pages.size() * m_usable * m_usable);
}

bool SpriteCells::Lookup(int32_t sprite_id, uint64_t pass, int32_t& place, bool& darkens)
{
    auto it = m_frames.find(sprite_id);
    if (it == m_frames.end())
        return false;
    Frame& f = it->second;
    f.pass = pass;
    place = PlaceOf(f.page, f.col, f.row);
    darkens = f.darkens;
    m_counts.found++;
    return true;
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
    mark(m_pages[page], f, true);
    m_frames[sprite_id] = f;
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
        m_frames.erase(it);
        m_counts.dropped++;
        m_drop_pass = pass;
        if (find_block(m_pages[pg], cols, rows, col, row))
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
    const int32_t cols = (w + k_cell_texels - 1) / k_cell_texels;
    const int32_t rows = (h + k_cell_texels - 1) / k_cell_texels;
    if ((w <= 0) || (h <= 0) || (cols > m_usable) || (rows > m_usable))
        return Outcome::Oversized;
    if ((m_refused_pass == pass) && (cols >= m_refused_cols) && (rows >= m_refused_rows))
    {
        m_counts.refused++;
        return Outcome::Full;
    }
    int32_t col = 0, row = 0;
    // the first page with room: the early pages fill up and the later ones stay free, for a smaller texture later
    for (int32_t pg = 0; pg < (int32_t)m_pages.size(); ++pg)
        if (find_block(m_pages[pg], cols, rows, col, row))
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
