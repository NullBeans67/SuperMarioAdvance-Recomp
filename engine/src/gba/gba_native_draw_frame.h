#pragma once
#include "gba_draw_memory.h"
#include <memory>
#include <mutex>
#include <stdexcept>

namespace gba {

// Owned rendering input, never guest/snapshot state. Capture may evaluate
// presentation providers; consumers may not call providers or read live memory.
class GbaNativeDrawFrame {
public:
    static constexpr unsigned kWidth = 240, kLines = 160;
    struct Geometry {
        unsigned width = kWidth, height = kLines;
        unsigned left = 0, top = 0, scale = 1;
        bool native_crop = false; // The host shows only the native picture.
        bool native_crop_edges = false; // Its side columns continue to the window edge.
        bool expanded() const { return width != kWidth || height != kLines || left || top; }
    };
    enum BackgroundFlags : std::uint32_t {
        BgSuppress = 1u << 0,
        BgRemapped = 1u << 1,
        BgXYRemapped = 1u << 2,
        BgTileOverride = 1u << 3,
        BgAuthoredMargin = 1u << 4,
        BgForeignHud = 1u << 5,
    };
    struct BackgroundSample {
        // Native-relative source coordinates, BEFORE BG scroll/mosaic.
        // Empty background policy means identity (x-native_left, native_y).
        std::int32_t x = 0, y = 0;
        std::uint32_t flags = 0;
        std::uint32_t tile_entry = 0; // 16 bits used; the row has no padding.
    };
    // The samples of a background whose row is one straight run, with one
    // answer for each tile outside the native picture. Stands for a full row
    // of BackgroundSample in 1/25 of the memory; at() gives the same values.
    struct BackgroundRun {
        static constexpr unsigned kTiles = 46;
        static constexpr std::uint32_t kReplace = 1u << 16, kHide = 2u << 16;
        bool used = false, suppressed = false, tiled = false;
        bool edge_everywhere = false; // edge_flags also on the native columns
        std::uint8_t phase = 0;       // horizontal scroll inside a tile
        std::int32_t width = 0, left = 0, y = 0, first_x = 0, source_y = 0;
        std::uint32_t flags = 0, edge_flags = 0;
        std::array<std::uint32_t, kTiles> tiles{}; // map entry | kReplace | kHide
        bool operator==(const BackgroundRun&) const = default;
        // Everything but the tiles: equal runs agree on the native columns.
        bool same_line(const BackgroundRun& o) const {
            return used == o.used && suppressed == o.suppressed && tiled == o.tiled &&
                edge_everywhere == o.edge_everywhere && width == o.width && left == o.left &&
                y == o.y && first_x == o.first_x && source_y == o.source_y &&
                flags == o.flags && edge_flags == o.edge_flags;
        }
        BackgroundSample at(int x, std::uint32_t tile) const {
            const int hx = x - left;
            std::uint32_t f = flags | (edge_everywhere || hx < 0 || hx >= 240 ? edge_flags : 0u);
            if (suppressed) return {hx, y, f, 0};
            if (tile & kReplace) f |= BgTileOverride;
            if (tile & kHide) f |= BgSuppress;
            return {first_x + x, source_y, f, tile & 0xffffu};
        }
        // fn(first column, end column, tile index) for each tile outside the
        // native picture. Returns the count; stops when fn returns false.
        template <class Fn> unsigned each_tile(Fn&& fn) const {
            if (!tiled || suppressed) return 0;
            const bool outside = source_y < 0 || source_y >= 160;
            const int end = first_x + width;
            unsigned index = 0;
            for (int sx = first_x; sx < end;) {
                if (!outside && sx >= 0 && sx < 240) { sx = 240; continue; }
                int stop = sx + 8 - int((unsigned(sx) + phase) & 7u);
                if (stop > end) stop = end;
                if (sx < 0 && stop > 0) stop = 0;
                else if (sx >= 0 && sx < 240 && stop > 240) stop = 240;
                if (!fn(sx - first_x, stop - first_x, index++)) break;
                sx = stop;
            }
            return index;
        }
        void expand(BackgroundSample* out) const {
            for (int x = 0; x < width; ++x) out[x] = at(x, 0);
            each_tile([&](int x, int stop, unsigned index) {
                for (; x < stop; ++x) out[x] = at(x, tiles[index]);
                return true;
            });
        }
    };
    struct WindowSample {
        // Rectangular and native OBJ-stencil coordinates are independent.
        std::int32_t rectangle_x = 0, object_x = 0;
    };
    struct ObjectPlacement {
        // Capture resolves title remaps/foreign focus into final geometry.
        // No sprite texel decoding or hardware composition occurs in capture.
        std::int32_t x = 0, y = 0;
        std::uint16_t scale_q8 = 256;
        bool captured = false, enabled = true, authored_y = false;
        bool repeat_native_x = false;
        bool repeat_x256 = false; // Drawn at x + 256k for every k.
        bool screen_space = false; // Exempt from the row's world bounds.
    };
    struct PixelPrimitive {
        std::uint16_t color = 0;
        std::int32_t key = 0;
        std::uint8_t layer = 0;
        bool valid = false, target1 = false, target2 = false;
        bool bypass_window = false;
        bool semi = false;  // semi-transparent OBJ (gba_blend.h)
    };
    struct OverlayPixel {
        // Native authored overlay over composed BGs, before hardware OBJs.
        std::uint16_t color = 0;
        std::uint8_t alpha_q4 = 0;
    };
    struct AffineSampling {
        // Same fixed-point coefficient/inter-row interpolation units as the
        // existing HD affine job; zero deltas mean the captured row is fixed.
        bool high_resolution = false, filter = false, high_resolution_filter = false;
        std::int64_t x = 0, v = 0, pa = 0, pc = 0;
        std::int64_t dx = 0, dv = 0, dpa = 0, dpc = 0;
    };
    struct RowPolicy {
        unsigned native_left = 0;
        bool authoritative_windows = false;
        bool has_tilemap_provider = false, authored_margin_layers = false;
        bool native_obj_clip = false;
        // A semi-transparent OBJ is on screen and the title wants it mixed
        // with what is behind it when BLDCNT names no 2nd target.
        bool mixed_objects = false;
        // The OBJ-window stencil covers every output column, not just 240.
        bool wide_obj_window = false;
        // OAM Y fields from here up are negative positions of that stencil.
        std::int32_t obj_window_first_negative_y = 160;
        // Margin dots of world objects outside [left, right) are not drawn.
        bool world_bounds = false;
        std::int32_t world_left = 0, world_right = 0;
        bool black_row = false;
        bool pillarbox = false, pillarbox_left = false, pillarbox_right = false;
        // Each vector is either empty (identity/no primitive), or exactly
        // geometry.width elements. The row remains independent of callbacks.
        std::array<std::vector<BackgroundSample>, 4> backgrounds;
        // runs[i].used replaces backgrounds[i], which is then empty.
        std::array<BackgroundRun, 4> runs{};
        std::vector<WindowSample> windows;
        std::array<ObjectPlacement, 128> objects{};
        std::array<AffineSampling, 2> affine{};
        std::vector<PixelPrimitive> margin_objects, ui;
        std::vector<OverlayPixel> overlay;
        // Authored foreign framebuffer is a BG primitive, not a precomposited
        // hardware row. Hardware HUD texels/OBJs still belong to the backend.
        bool foreign_background = false;
        std::vector<std::uint16_t> foreign_pixels;
    };
    struct Line {
        // Output row is native_y + geometry.top. Rows are ordered by capture,
        // not screen position: authored vertical margins are captured at y=0.
        std::int32_t native_y = 0;
        std::uint16_t dispcnt = 0;
        std::array<std::uint8_t, 0x60> io{};
        std::array<std::uint8_t, 1024> oam{}, palette{};
        GbaDrawMemory::Delta memory;
        RowPolicy policy;
    };
    const Geometry& geometry() const { return geometry_; }
    unsigned width() const { return geometry_.width; }
    unsigned height() const { return geometry_.height; }
    unsigned scale() const { return geometry_.scale; }
    unsigned sampled_width() const { return width() * scale(); }
    unsigned sampled_height() const { return height() * scale(); }
    std::span<const Line> lines() const { return lines_; }
    std::size_t payload_bytes() const {
        std::size_t result = 0;
        for (const auto& line : lines_) result += line.memory.payload.size();
        return result;
    }
private:
    friend class GbaNativeDrawBuilder;
    GbaNativeDrawFrame() = default;
    Geometry geometry_;
    std::vector<Line> lines_;
};

class GbaNativeDrawBuilder {
public:
    void configure(GbaNativeDrawFrame::Geometry geometry) {
        if (geometry.width < GbaNativeDrawFrame::kWidth ||
            geometry.height < GbaNativeDrawFrame::kLines || !geometry.scale ||
            geometry.left + GbaNativeDrawFrame::kWidth > geometry.width ||
            geometry.top + GbaNativeDrawFrame::kLines > geometry.height)
            throw std::invalid_argument("invalid native frame geometry");
        reset(); geometry_ = geometry;
    }
    bool capture_row(int native_y, std::uint16_t dispcnt,
                 std::span<const std::uint8_t> io,
                 std::span<const std::uint8_t> oam,
                 std::span<const std::uint8_t> palette,
                 std::span<const std::uint8_t> vram,
                 GbaDrawMemory& memory,
                 GbaNativeDrawFrame::RowPolicy policy = {}) {
        if (native_y < -int(geometry_.top) ||
            native_y >= int(geometry_.height - geometry_.top) ||
            io.size() < 0x60 || oam.size() != 1024 || palette.size() != 1024 ||
            vram.size() != GbaDrawMemory::kVramBytes) return false;
        for (const auto& row : lines_) if (row.native_y == native_y) return false;
        if (lines_.empty()) {
            if (!lines_.capacity()) lines_ = recycled().take();
            lines_.reserve(geometry_.height);
            memory.invalidate(); // Every retained frame is self-contained.
        }
        GbaNativeDrawFrame::Line line;
        line.native_y = native_y;
        line.dispcnt = dispcnt;
        std::copy_n(io.begin(), line.io.size(), line.io.begin());
        if (policy.mixed_objects && !(line.io[0x51] & 0x3f)) {
            // Only this copy: every layer behind, 10/16 sprite and 6/16 background. Bit 15
            // of BLDALPHA is unused by the hardware and tells the compositor
            // that a fade still applies to the mixed color.
            line.io[0x51] |= 0x3f; line.io[0x52] = 10; line.io[0x53] = 0x86;
        }
        std::copy(oam.begin(), oam.end(), line.oam.begin());
        std::copy(palette.begin(), palette.end(), line.palette.begin());
        line.memory = memory.publish(vram);
        line.policy = std::move(policy);
        lines_.push_back(std::move(line));
        if (native_y >= 0 && native_y < int(GbaNativeDrawFrame::kLines)) ++native_rows_;
        return true;
    }
    bool capture(unsigned y, std::uint16_t dispcnt,
                 std::span<const std::uint8_t> io,
                 std::span<const std::uint8_t> oam,
                 std::span<const std::uint8_t> palette,
                 std::span<const std::uint8_t> vram,
                 GbaDrawMemory& memory) {
        if (!y && !lines_.empty()) reset();
        return capture_row(int(y), dispcnt, io, oam, palette, vram, memory);
    }
    std::shared_ptr<const GbaNativeDrawFrame> snapshot() const {
        auto frame = std::shared_ptr<GbaNativeDrawFrame>(new GbaNativeDrawFrame);
        frame->geometry_ = geometry_; frame->lines_ = lines_; return frame;
    }
    std::shared_ptr<const GbaNativeDrawFrame> finish() {
        if (native_rows_ != GbaNativeDrawFrame::kLines || lines_.size() != geometry_.height) return {};
        auto frame = std::shared_ptr<GbaNativeDrawFrame>(new GbaNativeDrawFrame,
            [](GbaNativeDrawFrame* done) {
                recycled().give(std::move(done->lines_));
                delete done;
            });
        frame->geometry_ = geometry_;
        frame->lines_ = std::move(lines_);
        lines_ = {};
        native_rows_ = 0;
        return frame;
    }
    void reset() { lines_.clear(); native_rows_ = 0; }
    const GbaNativeDrawFrame::Geometry& geometry() const { return geometry_; }
    std::span<const GbaNativeDrawFrame::Line> lines() const { return lines_; }
private:
    // A frame holds about 1 MB of rows. Asking the system for it 60 times a
    // second means hundreds of page faults per frame, so finished frames hand
    // their storage to the next ones. Frames may end on another thread.
    struct Recycled {
        std::mutex lock;
        std::vector<std::vector<GbaNativeDrawFrame::Line>> spare;
        std::vector<GbaNativeDrawFrame::Line> take() {
            std::lock_guard guard(lock);
            if (spare.empty()) return {};
            auto rows = std::move(spare.back());
            spare.pop_back();
            return rows;
        }
        void give(std::vector<GbaNativeDrawFrame::Line>&& rows) {
            rows.clear();
            std::lock_guard guard(lock);
            if (spare.size() < 4) spare.push_back(std::move(rows));
        }
    };
    static Recycled& recycled() {
        static auto* pool = new Recycled; // Outlives every frame at exit.
        return *pool;
    }
    GbaNativeDrawFrame::Geometry geometry_;
    std::vector<GbaNativeDrawFrame::Line> lines_;
    unsigned native_rows_ = 0;
};

} // namespace gba
