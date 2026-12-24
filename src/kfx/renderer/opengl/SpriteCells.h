/******************************************************************************/
/** @file SpriteCells.h
 *     Endless Keeper (2026-12-03): where creature sprite frames sit in the sprite pages (an RG8 array texture used
 *     by OpenGL and Vulkan alike).
 *
 *     A page is 1024x1024 texels cut into a 64x64 grid of 16-texel cells; a frame takes the smallest block of cells
 *     it fits in (the first free one, lowest page first), found with one 64-bit mask per cell row. A frame's place is then a single number: its page, cell
 *     row and cell column (page * 4096 + row * 64 + column), carried by every draw where the layer number used to
 *     go, so the shaders and the instance data need nothing new.
 *
 *     When every page is full the frames drawn least lately are dropped one at a time (never one drawn in this
 *     pass) until the new frame fits, so the frames in use stay; the order is worked out once a pass, not once a
 *     frame. The renderer makes more pages only when the frames drawn of late fill them (ShareDrawnSince) or a frame
 *     found no room at all (Tally().refused): pages full of frames nobody draws any more are cheaper to drop from.
 *     Bookkeeping only (no GPU calls); render thread.
 */
/******************************************************************************/
#ifndef KFX_RENDERER_SPRITECELLS_H
#define KFX_RENDERER_SPRITECELLS_H

#include <cstdint>
#include <unordered_map>
#include <vector>

class SpriteCells {
public:
    static const int32_t k_page_texels = 1024;
    static const int32_t k_cell_texels = 16;
    static constexpr int32_t k_cells = k_page_texels / k_cell_texels;   ///< cells along a page's side (64)
    static constexpr int32_t k_most_pages = 128;                         ///< what a place number can name

    /// A frame's place as one number (exact in a float: below 2^19).
    static int32_t PlaceOf(int32_t page, int32_t col, int32_t row) { return (page << 12) | (row << 6) | col; }
    static int32_t PlaceX(int32_t place) { return (place & 63) * k_cell_texels; }
    static int32_t PlaceY(int32_t place) { return ((place >> 6) & 63) * k_cell_texels; }
    static int32_t PlacePage(int32_t place) { return place >> 12; }

    enum class Outcome {
        Stored,       ///< it has a place
        Full,         ///< no room even after dropping every frame not drawn in this pass
        Oversized,    ///< bigger than a page (or than the test hook's corner of one)
    };

    struct Counts {
        uint64_t found = 0;     ///< draws whose frame was already there
        uint64_t stored = 0;    ///< frames decoded into a place
        uint64_t dropped = 0;   ///< frames dropped to make room
        uint64_t refused = 0;   ///< frames with no place (drawn the slow way)
    };

    // KFX_SPRITE_FAST is set before the first Reset. No pointer is shared
    // between renderers. The direct table points into this instance's map.
    enum Feature { Direct = 1, Recent = 2, Packing = 4 };
    SpriteCells() = default;
    SpriteCells(const SpriteCells&) = delete;
    SpriteCells& operator=(const SpriteCells&) = delete;
    void Configure(unsigned features, bool profile) { m_features = features; m_profile = profile; }

    enum Stage { LookupTime, Occupancy, Place, Decode, Upload, Batch, Fallback, StageCount };
    struct Sample { uint64_t calls = 0, ns = 0, peak = 0; };
    struct Stats {
        Sample stage[StageCount];
        uint64_t lookups = 0, direct = 0, scans = 0, visited = 0, searched = 0, skipped = 0;
        uint64_t uploaded = 0, instances = 0, inline_uploads = 0;
        int32_t peak_pages = 0;
    };
    class Timer {
        Sample* sample;
        uint64_t start;
    public:
        Timer(SpriteCells& cells, Stage stage, bool take = true);
        ~Timer();
    };
    bool Profiling() const { return m_profile; }
    Stats& Metrics() { return m_stats; }
    const Stats& Metrics() const { return m_stats; }

    /// Forgets every frame; @p pages pages of free cells.
    void Reset(int32_t pages);
    // Called only after the GPU copy has been recorded. Existing coordinates,
    // recent counts, frame pointers and per-page search results stay valid.
    void Grow(int32_t pages);
    int32_t UsableTexels() const { return m_usable * k_cell_texels; }
    bool Contains(int32_t id) const { return m_frames.find(id) != m_frames.end(); }
    /// The most pages the texture may have (driver limit, setting); at least 1, at most k_most_pages.
    void SetMostPages(int32_t pages);
    /// Test hook (KFX_GL_KSPR_PACK, in texels): only the top-left corner of each page is used, so a few frames fill one.
    void SetUsableTexels(int32_t texels);

    int32_t Pages() const { return (int32_t)m_pages.size(); }
    int32_t MostPages() const { return m_most_pages; }
    size_t Frames() const { return m_frames.size(); }
    /// Share of the usable cells in use, 0..1.
    double UsedShare() const;
    /// Share of the usable cells taken by frames drawn in @p pass or later, 0..1.
    double ShareDrawnSince(uint64_t pass) const;
    /// The pass in which a frame was last dropped (its cells may hold a new frame since).
    uint64_t LastDropPass() const { return m_drop_pass; }
    const Counts& Tally() const { return m_counts; }
    int32_t OccupiedPages() const { return m_occupied; }
    int32_t PeakPages() const { return m_peak; }
    void ClearTally() { m_counts = Counts(); m_peak = m_occupied; m_stats = Stats(); m_stats.peak_pages = Pages(); }

    /// @p sprite_id already has a place: sets @p place and @p darkens and notes it drawn in @p pass.
    bool Lookup(int32_t sprite_id, uint64_t pass, int32_t& place, bool& darkens);
    /// Finds a place for a w x h frame (see Outcome).
    Outcome Store(int32_t sprite_id, int32_t w, int32_t h, uint64_t pass, bool darkens, int32_t& place);

private:
    struct Page {
        uint64_t busy[k_cells];   ///< bit c of row r: cell (c, r) is taken
        // A failed width/height stays impossible until a frame leaves this page.
        uint8_t failed_height[k_cells] = {};
        int32_t used = 0;         ///< cells taken (of the usable ones)
    };
    struct Frame {
        int32_t page, col, row, cols, rows;
        uint64_t pass;            ///< last drawn
        bool darkens;
    };
    std::vector<Page> m_pages;
    using FramesById = std::unordered_map<int32_t, Frame>;
    FramesById m_frames;
    using Entry = FramesById::value_type;
    static constexpr unsigned k_slots = 4096;
    std::vector<Entry*> m_direct;
    static unsigned slot(int32_t id) {
        const uint32_t u = static_cast<uint32_t>(id);
        return (u ^ (u >> 12) ^ (u >> 24)) & (k_slots - 1);
    }
    unsigned m_features = 0;
    bool m_profile = false;
    mutable Stats m_stats;
    mutable bool m_recent_valid = false;
    mutable uint64_t m_since = 0;
    mutable int64_t m_recent = 0;
    bool fit(Page& p, int32_t cols, int32_t rows, int32_t& col, int32_t& row);
    int32_t m_most_pages = 1;
    int32_t m_usable = k_cells;   ///< cells along the used corner's side
    uint64_t m_drop_pass = 0;
    Counts m_counts;
    int32_t m_occupied = 0, m_peak = 0;
    /* the frames not drawn in a pass, least lately drawn first: sorted once a pass, used up as frames are dropped */
    std::vector<std::pair<uint64_t, int32_t>> m_drop_order;
    size_t m_drop_next = 0;
    uint64_t m_drop_order_pass = ~0ull;   ///< the pass m_drop_order was made for (~0: none)
    /* a frame refused in a pass: within that pass no cells come free any more, so a frame at least as wide and as
       tall is refused at once (without searching full pages again) */
    uint64_t m_refused_pass = ~0ull;
    int32_t m_refused_cols = 0, m_refused_rows = 0;

    void clear_page(Page& p) const;
    static bool find_block(const Page& p, int32_t cols, int32_t rows, int32_t& col, int32_t& row);
    static void mark(Page& p, const Frame& f, bool taken);
    bool drop_for(int32_t cols, int32_t rows, uint64_t pass, int32_t& page, int32_t& col, int32_t& row);
    int32_t settle(int32_t sprite_id, int32_t page, int32_t col, int32_t row, int32_t cols, int32_t rows,
                   uint64_t pass, bool darkens);
};

#endif
