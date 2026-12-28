#include "cell_fit.h"

#include <algorithm>
#include <bit>
#include <limits>

namespace palladion::media {

using render::loop::kPlaceWidth, render::loop::kRowBand;

namespace {

constexpr uint64_t kNever = std::numeric_limits<uint64_t>::max() / 2;
// How many pictures more a cell of the whole picture's size is counted to change in, and a smaller one by its share: rows in
// which nothing has moved yet are then kept apart from those that move. Measured over 23 shots: 2, 8 and 16 differ by 2%.
constexpr uint64_t kPrior = 8;
constexpr uint32_t kLeastRows = 2;

uint64_t bits(uint32_t from, uint32_t to) {  // places, to > from
    return (to - from == 64 ? ~uint64_t(0) : (uint64_t(1) << (to - from)) - 1) << from;
}

}  // namespace

CellFit::CellFit(uint32_t width, uint32_t height, uint32_t most) : width_(width), height_(height), most_(most) {}

std::vector<uint32_t> CellFit::cuts(uint32_t width) {
    std::vector<uint32_t> out;
    const uint32_t step = width > 2560 ? 2 * kPlaceWidth : kPlaceWidth;
    for (uint32_t at = kNarrowest; at + kNarrowest <= width; at += step) out.push_back(at);
    return out;
}

Moved CellFit::moved(const render::loop::RowHashes* before, const render::loop::RowHashes* now) const {
    const size_t across = places(), bands = render::loop::row_bands(height_);
    if (!before || !now || before->size() != across * bands || now->size() != across * bands) return Moved(rows(), bits(0, uint32_t(across)));
    Moved out(rows());
    for (size_t b = 0; b < bands; ++b) {
        const uint64_t *was = before->data() + b * across, *is = now->data() + b * across;
        uint64_t row = 0;
        for (size_t x = 0; x < across; ++x) row |= uint64_t(was[x] != is[x]) << x;
        out[b / (kBlock / kRowBand)] |= row;
    }
    return out;
}

// One side of a cut in 1 to `most` rows of cells: what each number of them costs down to a row of blocks, and where the last
// one of them then begins.
struct CellFit::Side {
    uint32_t rows = 0;
    std::vector<uint64_t> cost;
    std::vector<uint8_t> from;
    uint64_t of(uint32_t cells) const { return cost[cells * (rows + 1) + rows]; }
};

CellFit::Side CellFit::side(std::span<const Moved> pictures, uint32_t left, uint32_t right, uint32_t most) const {
    const uint32_t n = rows();
    const uint64_t in = bits(left / kPlaceWidth, (right + kPlaceWidth - 1) / kPlaceWidth), all = uint64_t(width_) * height_;
    std::vector<uint32_t> moves(n);  // a bit for each picture that changes the row here; the lowest is the key frame
    for (uint32_t y = 0; y < n; ++y) {
        moves[y] = 1;
        for (size_t p = 0; p < pictures.size(); ++p) moves[y] |= uint32_t((pictures[p][y] & in) != 0) << (p + 1);
    }
    Side out{n, std::vector<uint64_t>((most + 1) * (n + 1), kNever), std::vector<uint8_t>((most + 1) * (n + 1))};
    out.cost[0] = 0;
    std::vector<uint64_t> last(n);
    for (uint32_t to = kLeastRows; to <= n; ++to) {
        // Leave room for motion beyond the lookahead: about 1/16 of the picture above and below. On a later
        // picture only the last block on either side must stay quiet. Without the extra room the next block
        // of motion forces a key frame and often a whole part without cells.
        if (to < n) {
            const uint32_t space = std::max(1u, n / 16);
            const auto a = moves.begin() + (to - std::min(to, space)), b = moves.begin() + std::min(n, to + space);
            if (std::any_of(a, b, [](uint32_t m) { return m != 1; })) continue;
        }
        const uint32_t end = to - kLeastRows + 1;
        uint32_t which = 0;
        for (uint32_t from = to; from-- > 0;) {
            which |= moves[from];
            const uint32_t height = std::min(to * kBlock, height_) - from * kBlock;
            const uint64_t area = uint64_t(right - left) * height, c = encodingCost(right - left, height);
            last[from] = uint64_t(std::popcount(which)) * c + kPrior * area * c / all;
        }
        for (uint32_t m = 1; m <= most; ++m) {
            const uint64_t* before = out.cost.data() + (m - 1) * (n + 1);
            uint64_t best = kNever;
            uint32_t at = 0;
            for (uint32_t from = 0; from < end; ++from)
                if (const uint64_t c = before[from] + last[from]; c < best) best = c, at = from;
            out.cost[m * (n + 1) + to] = best, out.from[m * (n + 1) + to] = uint8_t(at);
        }
    }
    return out;
}

std::vector<HevcCell> CellFit::cells(std::span<const Moved> pictures) const {
    uint64_t best = kNever;
    uint32_t cut = 0, first = 0, second = 0;  // cells of either side
    Side left, right;
    {
        Side whole = side(pictures, 0, width_, most_);
        for (uint32_t m = 1; m <= most_; ++m)
            if (whole.of(m) < best) best = whole.of(m), first = m;
        left = std::move(whole);
    }
    uint64_t moving = 0;
    for (const Moved& picture : pictures)
        for (uint64_t row : picture) moving |= row;
    for (const uint32_t at : cuts(width_)) {
        const uint32_t x = at / kPlaceWidth;
        // Across, places are 128 px wide and cuts at 4K are every two. Leave two places then, one at 1080p.
        const uint32_t space = std::max(1u, places() / 12);
        if (moving & bits(x - std::min(x, space), std::min(x + space, places()))) continue;
        Side a = side(pictures, 0, at, most_ - 1), b = side(pictures, at, width_, most_ - 1);
        bool better = false;
        for (uint32_t m = 1; m < most_; ++m)
            for (uint32_t k = 1; m + k <= most_; ++k)
                if (const uint64_t c = a.of(m) + b.of(k); c < best) best = c, cut = at, first = m, second = k, better = true;
        if (better) left = std::move(a), right = std::move(b);
    }
    std::vector<HevcCell> out(first + second);
    const auto place = [&](const Side& s, uint32_t count, uint32_t x, uint32_t width, HevcCell* to) {
        for (uint32_t m = count, end = s.rows; m; --m) {
            const uint32_t from = s.from[m * (s.rows + 1) + end];
            to[m - 1] = {x, from * kBlock, width, std::min(end * kBlock, height_) - from * kBlock};
            end = from;
        }
    };
    place(left, first, 0, cut ? cut : width_, out.data());
    if (cut) place(right, second, cut, width_ - cut, out.data() + first);
    return out;
}

uint32_t CellFit::changed(const Moved& moved, std::span<const HevcCell> cells) const {
    uint32_t out = 0;
    for (size_t i = 0; i < cells.size(); ++i) {
        const HevcCell& c = cells[i];
        const uint64_t in = bits(c.left / kPlaceWidth, (c.left + c.width + kPlaceWidth - 1) / kPlaceWidth);
        uint64_t any = 0;
        for (uint32_t y = c.top / kBlock; y < (c.top + c.height + kBlock - 1) / kBlock; ++y) any |= moved[y] & in;
        out |= uint32_t(any != 0) << i;
    }
    return out;
}

Moved CellFit::borders(std::span<const HevcCell> cells) const {
    Moved out(rows());
    for (const HevcCell& c : cells) {
        const uint32_t x = c.left / kPlaceWidth, y = c.top / kBlock;
        if (x && !y)
            for (uint64_t& row : out) row |= bits(x - 1, x + 1);
        if (y) {
            const uint64_t in = bits(x, (c.left + c.width + kPlaceWidth - 1) / kPlaceWidth);
            out[y - 1] |= in;
            out[y] |= in;
        }
    }
    return out;
}

uint64_t CellFit::least(const Moved& moved) const {
    uint64_t area = 0;
    const uint32_t end = places() * kPlaceWidth - width_;  // what the last place has beyond the picture
    for (uint32_t y = 0; y < rows(); ++y) {
        const uint64_t across = uint64_t(std::popcount(moved[y])) * kPlaceWidth - (moved[y] >> (places() - 1) & 1) * end;
        area += across * (std::min((y + 1) * kBlock, height_) - y * kBlock);
    }
    return area ? encodingCost(0, 0) + area : 0;
}

}  // namespace palladion::media
