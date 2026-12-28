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
    };

    // `most` cells a picture. `ahead`: how many pictures behind a key frame the choice looks at, up to 31, which is also the
    // most it holds back beside the key frame. `under`: cells are chosen where they cost less than so many tenths of whole
    // pictures.
    CellRule(uint32_t width, uint32_t height, uint32_t most, uint32_t ahead, uint32_t under)
        : fit_(width, height, most), ahead_(ahead), under_(under), wholeCost_(encodingCost(width, height)), available_(most) {}

    // The next picture, a key frame or not. `ends`: nothing after it belongs to its part, so there is no use in waiting.
    // Appends what is decided to `out`. Returns whether this picture is a key frame, including an early cut.
    bool add(T picture, Rows rows, bool key, bool ends, std::vector<Planned>& out) {
        Moved moved = fit_.moved(key ? nullptr : last_.get(), rows.get());
        // The lookahead already excludes every border place. From then on, cut *before* encoding a change there.
        // If the layout lasted barely longer than the lookahead, give the next part whole pictures rather than
        // repeatedly paying for new key frames.
        bool tooSoon = false;
        if (!key && cells_) {
            for (size_t i = 0; i < moved.size(); ++i)
                if (moved[i] & borders_[i]) {
                    tooSoon = length_ < 4 * ahead_;
                    key = true;
                    moved = fit_.moved(nullptr, nullptr);
                    break;
                }
        }
        if (key) decide(out);
        const bool known = bool(rows);
        last_ = std::move(rows);
        if (key) {
            choosing_ = known && !tooSoon;  // without hashes nothing can speak for cells
            cells_.reset();
            length_ = 0;
        }
        ++length_;
        held_.push_back({{std::move(picture), key, nullptr, 0}, {}});
        if (!key && choosing_) seen_.push_back(moved);
        held_.back().moved = std::move(moved);
        if (!choosing_ || ends || seen_.size() >= ahead_) decide(out);
        return key;
    }
    // How many cells the pictures seen since the key frame speak for so far, 0 for whole ones: time to have the sessions
    // opened, which takes longer than the choice. It opens none for a video whose pictures all move everywhere, and decides
    // nothing.
    uint32_t leans() const {
        const Cells c = choosing_ ? fitted() : nullptr;
        return c ? uint32_t(c->size()) : 0;
    }
    // An opening failed. Only layouts that need more sessions than opened must fall back. Keep the same
    // lookahead even then: when we release a held picture affects whether we know it will stand.
    void limit(size_t available) {
        available_ = available;
        if (cells_ && cells_->size() > available_) cells_.reset();
    }
    // Decides over what there is: at the stream's end.
    void decide(std::vector<Planned>& out) {
        if (std::exchange(choosing_, false))
            if (Cells c = fitted()) {
                cells_ = std::move(c);
                borders_ = fit_.borders(*cells_);
            }
        seen_.clear();
        for (Held& h : held_) {
            if (cells_) {
                h.planned.cells = cells_;
                h.planned.changed = fit_.changed(h.moved, *cells_);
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

    // The cells for the pictures seen, if they cost less than the limit's share of whole ones.
    Cells fitted() const {
        uint64_t whole = 0, least = 0;
        for (const Moved& m : seen_)
            if (const uint64_t c = fit_.least(m)) whole += wholeCost_, least += c;
        if (10 * least >= under_ * whole) return nullptr;  // whatever the cells are
        auto cells = std::make_shared<std::vector<HevcCell>>(fit_.cells(seen_));
        if (cells->size() > available_) return nullptr;
        uint64_t cost = 0;
        for (const Moved& m : seen_) cost += costOf(fit_.changed(m, *cells), *cells);
        return 10 * cost < under_ * whole ? cells : nullptr;
    }
    static uint64_t costOf(uint32_t changed, const std::vector<HevcCell>& cells) {
        uint64_t c = 0;
        for (size_t i = 0; i < cells.size(); ++i) c += changed >> i & 1 ? encodingCost(cells[i].width, cells[i].height) : 0;
        return c;
    }
    const CellFit fit_;
    const uint32_t ahead_, under_;
    const uint64_t wholeCost_;
    Rows last_;  // the last picture's
    std::vector<Held> held_;
    std::vector<Moved> seen_;  // of the pictures behind the key frame, while the choice is open
    Moved borders_;            // where a change ends this part
    Cells cells_;              // the part's, once chosen
    size_t available_;
    bool choosing_ = false;
    uint32_t length_ = 0;
};

}  // namespace palladion::media
