// Which pictures of a stream are encoded in cells, and in which (C12 N4, docs/doperpowers/plans/2026-12-25-c12-n4-cells.md).
// It reads what the pictures change and nothing else, so the choice is the same under any load.
#pragma once

#include "cell_fit.h"

#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace palladion::media {

// `T`: what the caller keeps for a picture. Pictures come and go in the stream's order.
template <class T>
class CellRule {
public:
    using Rows = std::shared_ptr<const render::loop::RowHashes>;
    using Cells = std::shared_ptr<const std::vector<HevcCell>>;
    struct Planned {
        T picture;
        bool key = false;
        Cells cells;           // those of its part; null: a whole picture
        uint32_t changed = 0;  // of a picture of cells: a bit for each one to encode, the first one's lowest
        bool halves = false;   // its cells are the picture's halves: no cells were chosen
    };

    // `most` cells a picture. `ahead`: how many pictures behind a key frame the choice looks at, up to 31, which is also the
    // most it holds back beside the key frame. `under`: cells are chosen where they cost less than so many tenths of whole
    // pictures. `halves`: a part for which none are chosen is made of the picture's upper and lower half in place of whole
    // pictures, so that two engines share each picture.
    CellRule(uint32_t width, uint32_t height, uint32_t most, uint32_t ahead, uint32_t under, bool halves = false)
        : fit_(width, height, most), ahead_(ahead), under_(under), wholeCost_(encodingCost(width, height)) {
        const uint32_t upper = (height / 2 + CellFit::kBlock - 1) / CellFit::kBlock * CellFit::kBlock;
        if (halves) halves_ = std::make_shared<const std::vector<HevcCell>>(std::vector<HevcCell>{{0, 0, width, upper}, {0, upper, width, height - upper}});
    }

    // Whether the next picture must be a key frame although none is due: a part of cells in which nearly everything has
    // begun to move.
    bool restarts() const { return cells_ && cells_ != halves_ && full_ >= kFull; }

    // The next picture, a key frame or not. `ends`: nothing after it belongs to its part, so there is no use in waiting.
    // What is decided by then is appended to `out`.
    void add(T picture, Rows rows, bool key, bool ends, std::vector<Planned>& out) {
        if (key) decide(out);
        Moved moved = fit_.moved(key ? nullptr : last_.get(), rows.get());
        const bool known = bool(rows);
        last_ = std::move(rows);
        if (key) {
            choosing_ = known && !refused_;  // without hashes nothing can speak for cells
            cells_ = halves_;
            full_ = 0;
        }
        held_.push_back({{std::move(picture), key, nullptr, 0}, {}});
        if (!key && choosing_) seen_.push_back(moved);
        held_.back().moved = std::move(moved);
        if (!choosing_ || ends || seen_.size() >= ahead_) decide(out);
    }
    // How many cells the pictures seen since the key frame speak for so far, 0 for whole ones: time to have the sessions
    // opened, which takes longer than the choice. It opens none for a video whose pictures all move everywhere, and decides
    // nothing.
    uint32_t leans() const {
        const Cells c = choosing_ && !refused_ ? fitted() : nullptr;
        return c ? uint32_t(c->size()) : halves_ && !refused_ ? 2 : 0;
    }
    // From now on every picture is whole, those still held included.
    void refuse() { refused_ = true, cells_ = halves_ = nullptr; }
    // Decides over what there is: at the stream's end.
    void decide(std::vector<Planned>& out) {
        if (std::exchange(choosing_, false) && !refused_)
            if (Cells c = fitted()) cells_ = std::move(c);
        seen_.clear();
        for (Held& h : held_) {
            if (cells_) {
                h.planned.cells = cells_;
                h.planned.halves = cells_ == halves_;
                h.planned.changed = fit_.changed(h.moved, *cells_);
                if (!h.planned.halves) count(h.planned);
            }
            out.push_back(std::move(h.planned));
        }
        held_.clear();
    }
    size_t held() const { return held_.size(); }
    // The newest picture while it is held: equal ones after it can join it. Null: it is decided.
    T* newest() { return held_.empty() ? nullptr : &held_.back().planned.picture; }

private:
    struct Held {
        Planned planned;
        Moved moved;
    };
    static constexpr uint32_t kFull = 8;

    // The cells for the pictures seen, if they cost less than the limit's share of whole ones.
    Cells fitted() const {
        uint64_t whole = 0, least = 0;
        for (const Moved& m : seen_)
            if (const uint64_t c = fit_.least(m)) whole += wholeCost_, least += c;
        if (10 * least >= under_ * whole) return nullptr;  // whatever the cells are
        auto cells = std::make_shared<std::vector<HevcCell>>(fit_.cells(seen_));
        uint64_t cost = 0;
        for (const Moved& m : seen_) cost += costOf(fit_.changed(m, *cells), *cells);
        return 10 * cost < under_ * whole ? cells : nullptr;
    }
    static uint64_t costOf(uint32_t changed, const std::vector<HevcCell>& cells) {
        uint64_t c = 0;
        for (size_t i = 0; i < cells.size(); ++i) c += changed >> i & 1 ? encodingCost(cells[i].width, cells[i].height) : 0;
        return c;
    }
    // Pictures in a row that change nearly everything; one that changes nothing is passed over.
    void count(const Planned& p) {
        const uint64_t c = costOf(p.changed, *cells_), all = costOf(~0u, *cells_);
        full_ = p.key ? 0 : 4 * c > 3 * all ? full_ + 1 : c ? 0 : full_;
    }

    const CellFit fit_;
    const uint32_t ahead_, under_;
    const uint64_t wholeCost_;
    Rows last_;  // the last picture's
    std::vector<Held> held_;
    std::vector<Moved> seen_;  // of the pictures behind the key frame, while the choice is open
    Cells halves_;             // the picture's, or null: then a part without cells is of whole pictures
    Cells cells_;              // the part's, once chosen
    bool choosing_ = false, refused_ = false;
    uint32_t full_ = 0;
};

}  // namespace palladion::media
