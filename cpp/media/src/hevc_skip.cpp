#include "hevc_skip.h"

#include <algorithm>
#include <optional>

namespace palladion::media::hevc {

namespace {

// Table 9-46 (rangeTabLps) and the LPS half of table 9-47 (transIdxLps).
constexpr uint8_t kRangeLps[64][4] = {
    {128, 176, 208, 240}, {128, 167, 197, 227}, {128, 158, 187, 216}, {123, 150, 178, 205}, {116, 142, 169, 195},
    {111, 135, 160, 185}, {105, 128, 152, 175}, {100, 122, 144, 166}, {95, 116, 137, 158},  {90, 110, 130, 150},
    {85, 104, 123, 142},  {81, 99, 117, 135},   {77, 94, 111, 128},   {73, 89, 105, 122},   {69, 85, 100, 116},
    {66, 80, 95, 110},    {62, 76, 90, 104},    {59, 72, 86, 99},     {56, 69, 81, 94},     {53, 65, 77, 89},
    {51, 62, 73, 85},     {48, 59, 69, 80},     {46, 56, 66, 76},     {43, 53, 63, 72},     {41, 50, 59, 69},
    {39, 48, 56, 65},     {37, 45, 54, 62},     {35, 43, 51, 59},     {33, 41, 48, 56},     {32, 39, 46, 53},
    {30, 37, 43, 50},     {29, 35, 41, 48},     {27, 33, 39, 45},     {26, 31, 37, 43},     {24, 30, 35, 41},
    {23, 28, 33, 39},     {22, 27, 32, 37},     {21, 26, 30, 35},     {20, 24, 29, 33},     {19, 23, 27, 31},
    {18, 22, 26, 30},     {17, 21, 25, 28},     {16, 20, 23, 27},     {15, 19, 22, 25},     {14, 18, 21, 24},
    {14, 17, 20, 23},     {13, 16, 19, 22},     {12, 15, 18, 21},     {12, 14, 17, 20},     {11, 14, 16, 19},
    {11, 13, 15, 18},     {10, 12, 15, 17},     {10, 12, 14, 16},     {9, 11, 13, 15},      {9, 11, 12, 14},
    {8, 10, 12, 14},      {8, 9, 11, 13},       {7, 9, 11, 12},       {7, 9, 10, 12},       {7, 8, 10, 11},
    {6, 8, 9, 11},        {6, 7, 9, 10},        {6, 7, 8, 9},         {2, 2, 2, 2}};
constexpr uint8_t kNextLps[64] = {0,  0,  1,  2,  2,  4,  4,  5,  6,  7,  8,  9,  9,  11, 11, 12,
                                  13, 13, 15, 15, 16, 16, 18, 18, 19, 19, 21, 21, 22, 22, 23, 24,
                                  24, 25, 26, 26, 27, 27, 28, 29, 29, 30, 30, 30, 31, 32, 32, 33,
                                  33, 33, 34, 34, 35, 35, 35, 36, 36, 36, 37, 37, 37, 38, 38, 63};

struct Context {
    uint8_t state = 0;
    bool likely = false;
    Context(uint8_t init, int32_t qp) {  // 9.3.2.2
        const int32_t slope = (init >> 4) * 5 - 45, offset = ((init & 15) << 3) - 16;
        const int32_t v = std::clamp(((slope * std::clamp(qp, 0, 51)) >> 4) + offset, 1, 126);
        likely = v > 63;
        state = uint8_t(likely ? v - 64 : 63 - v);
    }
};

// The contexts a skipped block uses, at a P slice's initial values (cabac_init_flag 0).
struct Contexts {
    Context split[3], skip[3], mergeIndex, lossless;
    explicit Contexts(int32_t qp)
        : split{{107, qp}, {139, qp}, {126, qp}}, skip{{197, qp}, {185, qp}, {201, qp}}, mergeIndex(122, qp),
          lossless(154, qp) {}
};

// The arithmetic encoder (9.3.4.4 read backwards; H.264 9.3.4 writes it out). One per substream.
class Cabac {
public:
    explicit Cabac(std::vector<uint8_t>& out) : bits_(out) {}

    void decision(Context& c, bool bit) {
        const uint32_t lps = kRangeLps[c.state][range_ >> 6 & 3];
        range_ -= lps;
        if (bit != c.likely) {
            low_ += range_;
            range_ = lps;
            if (c.state == 0) c.likely = !c.likely;
            c.state = kNextLps[c.state];
        } else if (c.state < 62) {
            ++c.state;
        }
        renormalise();
    }
    void terminate(bool end) {
        range_ -= 2;
        if (end) {
            low_ += range_;
            range_ = 2;
        }
        renormalise();
        if (!end) return;
        put(low_ >> 9 & 1);
        bits_.u(2, (low_ >> 7 & 3) | 1);  // the last bit is the stop bit
        bits_.align();
    }

private:
    void put(bool bit) {
        if (!first_) bits_.flag(bit);
        first_ = false;
        for (; outstanding_; --outstanding_) bits_.flag(!bit);
    }
    void renormalise() {
        for (; range_ < 256; range_ <<= 1, low_ <<= 1) {
            if (low_ < 256) {
                put(false);
            } else if (low_ >= 512) {
                low_ -= 512;
                put(true);
            } else {
                low_ -= 256;
                ++outstanding_;
            }
        }
    }

    BitWriter bits_;
    uint32_t low_ = 0, range_ = 510, outstanding_ = 0;
    bool first_ = true;
};

// The blocks of a picture, or of a part as if it were one: each the largest that fits, skipped, merging with a neighbour's zero motion.
class Picture {
public:
    Picture(const Sps& s, const Pps& p)
        : s_(s), p_(p), columns_((s.width >> s.log2MinBlock) + 1),
          depth_(size_t(columns_) * ((s.height >> s.log2MinBlock) + 1)) {}

    void write(std::vector<uint8_t>& data, std::vector<uint32_t>& entryPoints) {
        const uint32_t columns = s_.ctbColumns(), rows = s_.ctbRows();
        const Contexts initial(p_.initQp);
        Contexts now = initial, above = initial;
        std::optional<Cabac> cabac(data);
        size_t start = data.size();
        for (uint32_t row = 0; row < rows; ++row) {
            if (row && p_.wavefront) {
                cabac.emplace(data);
                now = above;  // as they were behind the second block of the row above; the initial ones without one
            }
            for (uint32_t column = 0; column < columns; ++column) {
                block(*cabac, now, column << s_.log2Ctb, row << s_.log2Ctb, s_.log2Ctb, 0);
                if (column == 1) above = now;
                const bool last = row == rows - 1 && column == columns - 1;
                cabac->terminate(last);  // end_of_slice_segment_flag
                if (!last && p_.wavefront && column == columns - 1) {
                    cabac->terminate(true);  // end_of_subset_one_bit
                    entryPoints.push_back(uint32_t(data.size() - start));
                    start = data.size();
                }
            }
        }
    }

private:
    bool inside(int32_t x, int32_t y) const {
        return x >= 0 && y >= 0 && uint32_t(x) < s_.width && uint32_t(y) < s_.height;
    }
    static uint32_t zOrder(uint32_t x, uint32_t y) {
        uint32_t z = 0;
        for (uint32_t i = 0; i < 6; ++i) z |= (x >> i & 1) << (2 * i) | (y >> i & 1) << (2 * i + 1);
        return z;
    }
    // Whether (nx, ny) comes before the block at (x, y) in coding order (6.4.1, for one slice without tiles).
    bool codedBefore(uint32_t x, uint32_t y, int32_t nx, int32_t ny) const {
        if (!inside(nx, ny)) return false;
        const auto ctb = [&](uint32_t px, uint32_t py) {
            return (py >> s_.log2Ctb) * s_.ctbColumns() + (px >> s_.log2Ctb);
        };
        const uint32_t here = ctb(x, y), there = ctb(uint32_t(nx), uint32_t(ny)), mask = (1u << s_.log2Ctb) - 1;
        if (here != there) return there < here;
        return zOrder(uint32_t(nx) & mask, uint32_t(ny) & mask) < zOrder(x & mask, y & mask);
    }
    bool hasMergeNeighbour(uint32_t x, uint32_t y, uint32_t size) const {
        const int32_t l = int32_t(x) - 1, r = int32_t(x + size), t = int32_t(y) - 1, b = int32_t(y + size);
        const int32_t at[5][2] = {{l, b - 1}, {r - 1, t}, {r, t}, {l, b}, {l, t}};
        const uint32_t level = p_.log2MergeLevel;
        for (const auto& [nx, ny] : at) {
            if (int32_t(x >> level) == nx >> level && int32_t(y >> level) == ny >> level) continue;
            if (codedBefore(x, y, nx, ny)) return true;
        }
        return false;
    }
    uint8_t& depthAt(uint32_t x, uint32_t y) {
        return depth_[size_t(y >> s_.log2MinBlock) * columns_ + (x >> s_.log2MinBlock)];
    }

    void block(Cabac& cabac, Contexts& c, uint32_t x, uint32_t y, uint32_t log2Size, uint8_t depth) {
        const uint32_t size = 1u << log2Size;
        bool split = log2Size > s_.log2MinBlock;
        if (split && x + size <= s_.width && y + size <= s_.height) {
            const uint32_t deeper = uint32_t(x && depthAt(x - 1, y) > depth) + uint32_t(y && depthAt(x, y - 1) > depth);
            cabac.decision(c.split[deeper], false);
            split = false;
        }
        if (split) {
            const uint32_t half = size / 2;
            for (uint32_t dy : {0u, half})
                for (uint32_t dx : {0u, half})
                    if (x + dx < s_.width && y + dy < s_.height)
                        block(cabac, c, x + dx, y + dy, log2Size - 1, uint8_t(depth + 1));
            return;
        }
        const uint32_t step = 1u << s_.log2MinBlock;
        for (uint32_t py = y; py < y + size; py += step)
            for (uint32_t px = x; px < x + size; px += step) depthAt(px, py) = depth;
        if (p_.losslessBlocks) cabac.decision(c.lossless, false);
        cabac.decision(c.skip[uint32_t(x > 0) + uint32_t(y > 0)], true);
        // Candidate 0 is a neighbour's motion, zero like every block's. Without one, candidate 0 can be the temporal
        // one, so the block takes candidate 1 of the two, which is then always zero motion.
        cabac.decision(c.mergeIndex, !hasMergeNeighbour(x, y, size));
    }

    const Sps& s_;
    const Pps& p_;
    uint32_t columns_;
    std::vector<uint8_t> depth_;
};

}  // namespace

bool SkipSlice::build(const Sps& s, const Pps& p, CtbRegion region, uint32_t orderBits, Failure& fail) {
    const auto& [left, top, columns, rows] = region;
    const auto within = [](uint32_t from, uint32_t count, uint32_t all) { return count && from < all && count <= all - from; };
    if (!within(left, columns, s.ctbColumns()) || !within(top, rows, s.ctbRows()) || (columns != s.ctbColumns() && !p.tiles))
        return fail(HevcRefusal::Region, "a skip slice of " + std::to_string(columns) + "x" + std::to_string(rows) + " blocks from " +
                                             std::to_string(left) + "," + std::to_string(top) + " is not whole rows of a picture of " +
                                             std::to_string(s.ctbColumns()) + "x" + std::to_string(s.ctbRows()) + " or of its tile");
    Sps part = s;
    part.width = std::min(columns << s.log2Ctb, s.width - (left << s.log2Ctb));
    part.height = std::min(rows << s.log2Ctb, s.height - (top << s.log2Ctb));
    data_.clear();
    ending_.clear();
    ppsId_ = p.id;
    extraBits_ = p.extraBits;
    outputFlag_ = p.outputFlag;
    orderBits_ = orderBits;
    refSets_ = uint32_t(s.refSets.size());
    address_ = top * s.ctbColumns() + left;
    addressBits_ = ceilLog2(s.ctbs());
    dependentSlices_ = p.dependentSlices;
    std::vector<uint32_t> entryPoints;
    Picture(part, p).write(data_, entryPoints);

    const bool chroma = s.chromaFormat != 0;
    BitWriter w(ending_);
    uint64_t bits = 0;
    const auto u = [&](uint32_t n, uint32_t v) { w.u(n, v), bits += n; };
    const auto ue = [&](uint32_t v) { w.ue(v), bits += 2 * uint32_t(std::bit_width(v + 1)) - 1; };
    if (s.longTerm) {
        if (s.longTermSets) ue(0);
        ue(0);
    }
    // On where the stream allows it: a picture with it off would keep the encoder's later ones from the motion of
    // pictures before it (7.4.7.1).
    if (s.temporalMv) u(1, 1);
    if (s.sao) u(chroma ? 2 : 1, 0);
    u(1, p.references != 1);
    if (p.references != 1) ue(0);
    if (p.cabacInit) u(1, 0);
    if (p.weighted) {  // no weights
        ue(0);
        if (chroma) ue(0);
        u(chroma ? 2 : 1, 0);
    }
    ue(3);  // two merge candidates
    ue(0);  // the picture parameter set's quantiser
    if (p.sliceChromaQp) ue(0), ue(0);
    // Deblocking changes nothing in a picture that repeats another. Over a part of one, the edges to what has changed
    // around it are filtered, where the stream asks for that.
    const bool joins = p.filterAcrossSlices && columns * rows != s.ctbs();
    bool deblockOff = p.deblockOff;
    if (p.deblockOverride) {
        if (joins) u(1, 0);
        else u(2, 3), deblockOff = true;
    }
    if (p.filterAcrossSlices && !deblockOff) u(1, 1);
    if (p.wavefront) {
        ue(uint32_t(entryPoints.size()));
        if (!entryPoints.empty()) {
            const uint32_t longest = *std::max_element(entryPoints.begin(), entryPoints.end());
            const uint32_t width = std::max(1u, uint32_t(std::bit_width(longest - 1)));
            ue(width - 1);
            for (uint32_t bytes : entryPoints) u(width, bytes - 1);
        }
    } else if (p.tiles) {
        ue(0);
    }
    if (p.headerExtension) ue(0);
    endingBits_ = bits;
    w.trailing();
    return true;
}

void SkipSlice::writeHeader(std::vector<uint8_t>& out, uint32_t orderLsb, const RefSet& refs,
                            uint8_t temporalId) const {
    BitWriter w(out);
    w.u(16, uint32_t(kTrailR) << 9 | (temporalId + 1u));
    w.flag(address_ == 0);  // the picture's first slice
    w.ue(ppsId_);
    if (address_) {
        if (dependentSlices_) w.flag(false);
        w.u(addressBits_, address_);
    }
    w.u(extraBits_, 0);
    w.ue(1);  // P
    if (outputFlag_) w.flag(true);
    w.u(orderBits_, orderLsb);
    w.flag(false);  // the reference set is written out
    write(w, refs, refSets_);
    w.copy(BitReader(ending_), endingBits_);
    w.trailing();
}

}  // namespace palladion::media::hevc
