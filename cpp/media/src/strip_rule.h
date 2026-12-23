// Which pictures of a stream are encoded in strips, and which strips of them (C12 N4,
// docs/doperpowers/plans/2026-12-22-c12-n4-strips.md, "Strips or whole pictures"). It reads the pictures' row hashes
// and nothing else, so the choice is the same under any load.
#pragma once

#include "palladion/render/loop/sink.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <utility>
#include <vector>

namespace palladion::media {

// `T`: what the caller keeps for a picture. Pictures come and go in the stream's order.
template <class T>
class StripRule {
public:
    using Rows = std::shared_ptr<const render::loop::RowHashes>;
    struct Planned {
        T picture;
        bool key = false, strips = false;
        uint32_t changed = 0;  // of a picture of strips: a bit for each strip to encode, the top one's lowest
    };

    // `cut`: the strips' heights from the top down. `ahead`: how many pictures behind a key frame the choice looks at,
    // which is also the most it holds back beside the key frame. `under`: strips are chosen where they cost less than so
    // many tenths of whole pictures.
    StripRule(uint32_t width, uint32_t height, const std::vector<uint32_t>& cut, uint32_t ahead, uint32_t under)
        : bands_((height + render::loop::kRowBand - 1) / render::loop::kRowBand), ahead_(ahead), under_(under), wholeCost_(cost(width, height)) {
        for (uint32_t top = 0; const uint32_t rows : cut) {
            strips_.push_back({top / render::loop::kRowBand, (top + rows + render::loop::kRowBand - 1) / render::loop::kRowBand, cost(width, rows)});
            top += rows;
            allCost_ += strips_.back().cost;
        }
    }

    // Whether the next picture must be a key frame although none is due: a part of strips in which nearly everything
    // has begun to move.
    bool restarts() const { return strips() && full_ >= kFull; }

    // The next picture, a key frame or not. `ends`: nothing after it belongs to its part, so there is no use in waiting.
    // What is decided by then is appended to `out`.
    void add(T picture, Rows rows, bool key, bool ends, std::vector<Planned>& out) {
        if (rows && rows->size() != bands_) rows = nullptr;
        if (key) decide(out), tell();
        const uint32_t changed = key ? all() : changes(rows.get());
        const uint64_t c = costOf(changed);
        if (!key && c) partStrips_ += c, partWhole_ += wholeCost_, ++partMoves_;
        full_ = key ? 0 : 4 * c > 3 * allCost_ ? full_ + 1 : c ? 0 : full_;
        const bool known = bool(rows);
        last_ = std::move(rows);
        if (key) {
            choosing_ = known && !refused_;  // without hashes nothing can speak for strips
            inStrips_ = false;
            seenStrips_ = seenWhole_ = 0;
        } else if (choosing_) {
            seenStrips_ += c;
            seenWhole_ += c ? wholeCost_ : 0;
        }
        held_.push_back({std::move(picture), key, false, changed});
        if (!choosing_ || ends || held_.size() > ahead_) decide(out);
    }
    // Whether the pictures seen since the key frame speak for strips so far: time to have their sessions opened, which
    // takes longer than the choice. It opens none for a video whose pictures all move everywhere, and decides nothing.
    bool leans() const { return choosing_ && !refused_ && speak(); }
    // From now on every picture is whole, those still held included.
    void refuse() { refused_ = true, inStrips_ = false; }
    // Decides over what there is: at the stream's end.
    void decide(std::vector<Planned>& out) {
        if (std::exchange(choosing_, false)) inStrips_ = !refused_ && speak();
        for (Planned& p : held_) {
            p.strips = inStrips_;
            out.push_back(std::move(p));
        }
        held_.clear();
    }
    // The trial's (spikes/quality): what each part cost as strips and as whole pictures, and what was chosen for it.
    void tell() {
        if (std::getenv("PLD_RULE_LOG") && partWhole_)
            std::fprintf(stderr, "rule: %u moved, strips at %.0f%% of whole pictures, seen at %.0f%%, chose %s\n", partMoves_, 100.0 * partStrips_ / partWhole_,
                         seenWhole_ ? 100.0 * seenStrips_ / seenWhole_ : 0.0, inStrips_ ? "strips" : "whole");
        partStrips_ = partWhole_ = 0, partMoves_ = 0;
    }
    ~StripRule() { tell(); }
    StripRule(const StripRule&) = delete;
    size_t held() const { return held_.size(); }
    // The newest picture while it is held: equal ones after it can join it. Null: it is decided.
    T* newest() { return held_.empty() ? nullptr : &held_.back().picture; }

private:
    struct Strip {
        uint32_t from, to;  // in bands of rows
        uint64_t cost;
    };
    static constexpr uint32_t kFull = 8;
    // What a picture costs an encoder engine, in pixels: its own and a fixed share. Measured on the L4 at both widths:
    // 0.076 and 0.078 ms beside 2.09 and 2.04 million pixels a millisecond.
    static uint64_t cost(uint32_t width, uint32_t rows) { return 160000 + uint64_t(width) * rows; }

    bool strips() const { return inStrips_ && !choosing_; }
    bool speak() const { return 10 * seenStrips_ < under_ * seenWhole_; }
    uint32_t all() const { return (1u << strips_.size()) - 1; }
    uint32_t changes(const render::loop::RowHashes* rows) const {
        if (!rows || !last_) return all();
        uint32_t changed = 0;
        for (size_t i = 0; i < strips_.size(); ++i)
            for (uint32_t b = strips_[i].from; b < strips_[i].to; ++b)
                if ((*rows)[b] != (*last_)[b]) changed |= 1u << i;
        return changed;
    }
    uint64_t costOf(uint32_t changed) const {
        uint64_t c = 0;
        for (size_t i = 0; i < strips_.size(); ++i) c += changed >> i & 1 ? strips_[i].cost : 0;
        return c;
    }

    std::vector<Strip> strips_;
    const uint32_t bands_, ahead_, under_;
    const uint64_t wholeCost_;
    uint64_t allCost_ = 0;
    Rows last_;  // the last picture's
    std::vector<Planned> held_;
    bool choosing_ = false, inStrips_ = false, refused_ = false;
    uint64_t seenStrips_ = 0, seenWhole_ = 0;
    uint64_t partStrips_ = 0, partWhole_ = 0;
    uint32_t partMoves_ = 0;
    uint32_t full_ = 0;  // pictures in a row that changed nearly everything
};

}  // namespace palladion::media
