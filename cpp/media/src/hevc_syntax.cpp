#include "hevc_syntax.h"

#include <algorithm>
#include <cstring>

namespace palladion::media::hevc {

namespace {

using enum HevcRefusal;

constexpr uint32_t kMaxLumaSamples = 35651584, kMaxLumaSide = 16888;  // level 6.2
constexpr int32_t kMaxOrderDistance = 1 << 15;                        // a reference set's

constexpr const char* kHrd = "the stream carries buffer timing (HRD), which repeats would break";

bool cutShort(const char* what, Failure& fail) { return fail(Malformed, std::string(what) + " is cut short"); }

bool readRefSet(BitReader& r, uint32_t index, uint32_t count, const std::vector<RefSet>& sets, RefSet& out,
                Failure& fail) {
    out = {};
    bool fits = true;
    const auto add = [&](int32_t delta, bool used) {
        auto& side = delta < 0 ? out.before : out.after;
        uint32_t& n = delta < 0 ? out.nBefore : out.nAfter;
        // Each lies farther away than the one before it, which write() relies on.
        fits = fits && delta >= -kMaxOrderDistance && delta <= kMaxOrderDistance && out.nBefore + out.nAfter < 16 &&
               (!n || (delta < 0 ? delta < side[n - 1].delta : delta > side[n - 1].delta));
        if (fits) side[n++] = {delta, used};
    };
    if (index != 0 && r.flag()) {  // predicted from an earlier set
        const uint32_t back = index == count ? r.ue() : 0;
        if (back >= index) return fail(Malformed, "a reference picture set is predicted from one that does not exist");
        const RefSet& from = sets[index - back - 1];
        const bool down = r.flag();
        const uint32_t distance = r.ue();
        if (distance >= uint32_t(kMaxOrderDistance)) return fail(Malformed, "a reference picture is out of range");
        const int32_t shift = down ? -int32_t(distance + 1) : int32_t(distance + 1);
        const uint32_t n = from.nBefore + from.nAfter;
        std::array<bool, 17> used{}, kept{};
        for (uint32_t i = 0; i <= n; ++i) {
            used[i] = r.flag();
            kept[i] = used[i] || r.flag();
        }
        const auto take = [&](const RefSet::Ref& ref, uint32_t i, bool before) {
            const int32_t d = ref.delta + shift;
            if (kept[i] && (before ? d < 0 : d > 0)) add(d, used[i]);
        };
        const RefSet::Ref itself{};
        for (uint32_t i = from.nAfter; i-- > 0;) take(from.after[i], from.nBefore + i, true);
        take(itself, n, true);
        for (uint32_t i = 0; i < from.nBefore; ++i) take(from.before[i], i, true);
        for (uint32_t i = from.nBefore; i-- > 0;) take(from.before[i], i, false);
        take(itself, n, false);
        for (uint32_t i = 0; i < from.nAfter; ++i) take(from.after[i], from.nBefore + i, false);
    } else {
        const uint32_t before = r.ue(), after = r.ue();
        if (before > 16 || after > 16 - before) return fail(Malformed, "a reference picture set is too large");
        int32_t at = 0;
        for (uint32_t i = 0; i < before && fits; ++i) {
            const uint32_t step = std::min(r.ue(), uint32_t(kMaxOrderDistance));
            at -= int32_t(step) + 1;
            add(at, r.flag());
        }
        at = 0;
        for (uint32_t i = 0; i < after && fits; ++i) {
            const uint32_t step = std::min(r.ue(), uint32_t(kMaxOrderDistance));
            at += int32_t(step) + 1;
            add(at, r.flag());
        }
    }
    if (!r.ok()) return cutShort("a reference picture set", fail);
    return fits || fail(Malformed, "a reference picture set is out of range");
}

void skipProfileTierLevel(BitReader& r, uint32_t subLayers) {  // profilePresentFlag = 1
    const auto profile = [&] { r.u(32), r.u(32), r.u(24); };
    profile();
    r.u(8);
    std::array<bool, 8> hasProfile{}, hasLevel{};
    for (uint32_t i = 0; i < subLayers; ++i) hasProfile[i] = r.flag(), hasLevel[i] = r.flag();
    if (subLayers) r.u(2 * (8 - subLayers));
    for (uint32_t i = 0; i < subLayers; ++i) {
        if (hasProfile[i]) profile();
        if (hasLevel[i]) r.u(8);
    }
}

void skipScalingLists(BitReader& r) {
    for (uint32_t size = 0; size < 4; ++size)
        for (uint32_t matrix = 0; matrix < 6; matrix += size == 3 ? 3 : 1) {
            if (!r.flag()) {
                r.ue();
                continue;
            }
            if (size > 1) r.se();
            const uint32_t n = std::min(64u, 1u << (4 + 2 * size));
            for (uint32_t i = 0; i < n; ++i) r.se();
        }
}

// The four extension flags and the four reserved bits behind them, equal in both parameter sets.
bool noExtensions(BitReader& r, const char* where, Failure& fail) {
    if (!r.flag()) return true;
    static constexpr const char* kNames[] = {"range", "multilayer", "3D", "screen content"};
    for (const char* extension : kNames)
        if (r.flag()) return fail(Extension, std::string(where) + " has the " + extension + " extension");
    if (r.u(4)) return fail(Extension, std::string(where) + " has an unknown extension");
    return true;
}

// The stop bit and the zeros behind it: a parameter set read wrongly rarely ends where it should.
bool ends(BitReader& r, const char* what, Failure& fail) {
    bool stop = r.flag();
    while (!r.aligned()) stop &= !r.flag();
    if (!r.ok()) return cutShort(what, fail);
    return stop || fail(Malformed, std::string(what) + " does not end where it should");
}

bool readVui(BitReader& r, Sps& s, Failure& fail) {
    if (r.flag() && r.u(8) == 255) r.u(32);  // sample aspect ratio
    if (r.flag()) r.flag();                  // overscan
    if (r.flag()) {                          // video signal type
        r.u(4);
        if (r.flag()) r.u(24);
    }
    if (r.flag()) r.ue(), r.ue();  // chroma sample location
    r.flag();                      // neutral chroma
    if (r.flag()) return fail(FieldPictures, "the pictures are fields");
    r.flag();                                              // frame_field_info_present_flag
    if (r.flag()) r.ue(), r.ue(), r.ue(), r.ue();          // default display window
    if (r.flag()) {                                        // timing
        r.u(32), r.u(32);
        s.orderFollowsTime = r.flag();
        if (s.orderFollowsTime) r.ue();
        if (r.flag()) return fail(HrdParameters, kHrd);
    }
    if (r.flag()) {  // bitstream restrictions
        r.u(3);
        for (int i = 0; i < 5; ++i) r.ue();
    }
    return true;
}

void skipWeights(BitReader& r, bool chroma, uint32_t references) {
    r.ue();
    if (chroma) r.se();
    std::array<bool, 16> luma{}, colour{};
    for (uint32_t i = 0; i < references; ++i) luma[i] = r.flag();
    if (chroma)
        for (uint32_t i = 0; i < references; ++i) colour[i] = r.flag();
    for (uint32_t i = 0; i < references; ++i) {
        if (luma[i]) r.se(), r.se();
        if (colour[i])
            for (int k = 0; k < 4; ++k) r.se();
    }
}

}  // namespace

bool checkVps(std::span<const uint8_t> nal, bool& orderFollowsTime, Failure& fail) {
    orderFollowsTime = false;
    BitReader r(nal);
    r.u(16);
    r.u(12);  // number, base layer flags, layers
    const uint32_t subLayers = r.u(3);
    r.u(17);
    if (subLayers > 6) return fail(Malformed, "the video parameter set has too many temporal layers");
    skipProfileTierLevel(r, subLayers);
    for (uint32_t i = r.flag() ? 0 : subLayers; i <= subLayers; ++i) r.ue(), r.ue(), r.ue();
    const uint32_t layers = r.u(6) + 1, sets = r.ue();
    if (sets > 1023) return fail(Malformed, "the video parameter set has too many layer sets");
    for (uint32_t i = 0; i < sets * layers; ++i) r.flag();
    if (r.flag()) {
        r.u(32), r.u(32);
        orderFollowsTime = r.flag();
        if (orderFollowsTime) r.ue();
        if (r.ue()) return fail(HrdParameters, kHrd);
    }
    return r.ok() || cutShort("the video parameter set", fail);
}

uint32_t ceilLog2(uint32_t v) { return v > 1 ? uint32_t(std::bit_width(v - 1)) : 0; }

bool RefSet::operator==(const RefSet& o) const {
    return nBefore == o.nBefore && nAfter == o.nAfter &&
           std::equal(before.begin(), before.begin() + nBefore, o.before.begin()) &&
           std::equal(after.begin(), after.begin() + nAfter, o.after.begin());
}

void write(BitWriter& w, const RefSet& s, uint32_t index) {
    if (index) w.flag(false);  // not predicted from another set
    w.ue(s.nBefore);
    w.ue(s.nAfter);
    int32_t at = 0;
    for (uint32_t i = 0; i < s.nBefore; ++i) {
        w.ue(uint32_t(at - s.before[i].delta - 1));
        w.flag(s.before[i].used);
        at = s.before[i].delta;
    }
    at = 0;
    for (uint32_t i = 0; i < s.nAfter; ++i) {
        w.ue(uint32_t(s.after[i].delta - at - 1));
        w.flag(s.after[i].used);
        at = s.after[i].delta;
    }
}

bool parse(std::span<const uint8_t> nal, Sps& s, Failure& fail) {
    s = {};
    BitReader r(nal);
    r.u(16);
    r.u(4);
    const uint32_t subLayers = r.u(3);
    r.u(1);
    if (subLayers > 6) return fail(Malformed, "the sequence parameter set has too many temporal layers");
    skipProfileTierLevel(r, subLayers);
    s.id = r.ue();
    if (s.id > 15) return fail(Malformed, "a sequence parameter set's number is out of range");
    s.chromaFormat = r.ue();
    if (s.chromaFormat > 3) return fail(Malformed, "the chroma format is out of range");
    if (s.chromaFormat == 3 && r.flag()) return fail(SeparateColourPlanes, "the colour planes are coded separately");
    s.sizeAt = r.bits();
    s.width = r.ue();
    s.height = r.ue();
    if (r.flag())
        for (int i = 0; i < 4; ++i) r.ue();  // conformance window
    s.sizeEnd = r.bits();
    r.ue(), r.ue();                          // bit depths
    s.orderBitsAt = r.bits();
    s.orderBits = r.ue() + 4;
    s.orderBitsEnd = r.bits();
    if (s.orderBits < 4 || s.orderBits > 16) return fail(Malformed, "the picture order field's width is out of range");
    const bool each = r.flag();
    for (uint32_t i = each ? 0 : subLayers; i <= subLayers; ++i) {
        s.pictureBuffer = r.ue();
        r.ue(), r.ue();
    }
    if (s.pictureBuffer > 15) return fail(Malformed, "the decoded picture buffer's size is out of range");
    ++s.pictureBuffer;
    const uint32_t minBlock = r.ue(), ctb = r.ue();
    if (minBlock > 3 || ctb > 3 || minBlock + 3 + ctb < 4 || minBlock + 3 + ctb > 6)
        return fail(Malformed, "the coding block sizes are out of range");
    s.log2MinBlock = minBlock + 3;
    s.log2Ctb = s.log2MinBlock + ctb;
    const uint32_t mask = (1u << s.log2MinBlock) - 1;
    if (!s.width || !s.height || s.width > kMaxLumaSide || s.height > kMaxLumaSide ||
        s.width * s.height > kMaxLumaSamples || (s.width & mask) || (s.height & mask))
        return fail(PictureSize, "a picture of " + std::to_string(s.width) + "x" + std::to_string(s.height) +
                                     " is beyond level 6.2 or not whole coding blocks");
    r.ue(), r.ue(), r.ue(), r.ue();  // transform block sizes and depths
    if (r.flag() && r.flag()) skipScalingLists(r);
    r.flag();  // asymmetric partitions
    s.sao = r.flag();
    if (r.flag()) r.u(8), r.ue(), r.ue(), r.u(1);  // PCM
    const uint32_t sets = r.ue();
    if (sets > 64) return fail(Malformed, "too many reference picture sets");
    s.refSets.reserve(sets);
    for (uint32_t i = 0; i < sets; ++i) {
        RefSet set;
        if (!readRefSet(r, i, sets, s.refSets, set, fail)) return false;
        s.refSets.push_back(set);
    }
    s.longTerm = r.flag();
    if (s.longTerm) {
        s.longTermSets = r.ue();
        if (s.longTermSets > 32) return fail(Malformed, "too many long-term reference pictures");
        for (uint32_t i = 0; i < s.longTermSets; ++i) r.u(s.orderBits), r.flag();
    }
    s.temporalMv = r.flag();
    r.flag();  // strong intra smoothing
    if (r.flag() && !readVui(r, s, fail)) return false;
    return noExtensions(r, "the sequence parameter set", fail) && ends(r, "the sequence parameter set", fail);
}

namespace {

// The payload's bits up to its stop bit: read to the end once, then step back over the trailing zeros.
uint64_t payloadBits(std::span<const uint8_t> nal) {
    BitReader r(nal);
    uint64_t stop = 0;
    for (;;) {
        const uint32_t b = r.u(8);
        if (!r.ok()) break;
        if (b) stop = r.bits() - 1 - uint32_t(std::countr_zero(b));
    }
    return stop;
}

BitReader readerAt(std::span<const uint8_t> nal, uint64_t bit) {
    BitReader r(nal);
    for (uint64_t i = 0; i < bit; i += 32) r.u(uint32_t(std::min<uint64_t>(32, bit - i)));
    return r;
}

}  // namespace

void widenOrderBits(std::span<const uint8_t> nal, const Sps& s, uint32_t bits, std::vector<uint8_t>& out) {
    BitWriter w(out);
    w.copy(BitReader(nal), s.orderBitsAt);
    w.ue(bits - 4);
    w.copy(readerAt(nal, s.orderBitsEnd), payloadBits(nal) - s.orderBitsEnd);
    w.trailing();
}

void forCells(std::span<const uint8_t> nal, const Pps& p, uint32_t id, uint32_t column, std::vector<uint8_t>& out) {
    constexpr uint64_t kHeader = 16;
    const uint64_t end = kHeader + 2 * uint32_t(std::bit_width(p.id + 1)) - 1;
    BitWriter w(out);
    w.copy(BitReader(nal), kHeader);
    w.ue(id);
    w.copy(readerAt(nal, end), p.tilesAt - end);
    w.flag(column != 0);
    w.flag(p.wavefront);
    if (column) {
        w.ue(1), w.ue(0);  // two columns, one row
        w.flag(false);     // the columns are not even
        w.ue(column - 1);
        w.flag(false);  // no filter across tiles
    }
    w.flag(false);      // nor across slices: each session predicts from its own unjoined pixels
    w.copy(readerAt(nal, p.filterAcrossAt + 1), payloadBits(nal) - p.filterAcrossAt - 1);
    w.trailing();
}

bool sameButSize(std::span<const uint8_t> a, const Sps& s, std::span<const uint8_t> b, const Sps& t) {
    // The level is the last byte of the general profile, behind the NAL unit's header, a byte and eleven of the profile.
    constexpr uint64_t kLevel = 16 + 8 + 88, kLevelEnd = kLevel + 8;
    const auto equal = [&](uint64_t fromA, uint64_t endA, uint64_t fromB, uint64_t endB) {
        if (endA - fromA != endB - fromB) return false;
        BitReader x = readerAt(a, fromA), y = readerAt(b, fromB);
        for (uint64_t left = endA - fromA; left;) {
            const uint32_t n = uint32_t(std::min<uint64_t>(32, left));
            if (x.u(n) != y.u(n)) return false;
            left -= n;
        }
        return true;
    };
    return equal(0, kLevel, 0, kLevel) && equal(kLevelEnd, s.sizeAt, kLevelEnd, t.sizeAt) &&
           equal(s.sizeEnd, payloadBits(a), t.sizeEnd, payloadBits(b));
}

uint32_t withPictureBuffer(std::span<const uint8_t> nal, uint32_t pictures, std::vector<uint8_t>& out) {
    if (nal.size() < 3) return 0;
    uint64_t at = 0;
    if (nalType(nal[0]) == kSps) {
        Sps s;
        Failure ignored;
        if (nal[2] >> 1 & 7 || !parse(nal, s, ignored)) return 0;
        at = s.orderBitsEnd + 1;
    } else if (nalType(nal[0]) == kVps) {
        BitReader r(nal);
        r.u(28);
        if (r.u(3)) return 0;
        r.u(17);
        skipProfileTierLevel(r, 0);
        at = r.bits() + 1;
    } else {
        return 0;
    }
    BitReader field = readerAt(nal, at);
    const uint32_t stated = field.ue() + 1;
    const uint64_t end = payloadBits(nal);
    if (!field.ok() || field.bits() > end || stated > 16) return 0;
    BitWriter w(out);
    w.copy(BitReader(nal), at);
    w.ue(pictures - 1);
    w.copy(field, end - field.bits());
    w.trailing();
    return stated;
}

size_t nextUnit(std::span<const uint8_t> b, size_t from) {
    for (size_t at = from + 2; at < b.size(); ++at) {
        const void* one = std::memchr(b.data() + at, 1, b.size() - at);
        if (!one) break;
        at = size_t(static_cast<const uint8_t*>(one) - b.data());
        if (!b[at - 1] && !b[at - 2]) return at + 1;
    }
    return std::string::npos;
}

bool parse(std::span<const uint8_t> nal, Pps& p, Failure& fail) {
    p = {};
    BitReader r(nal);
    r.u(16);
    p.id = r.ue();
    p.spsId = r.ue();
    if (p.id > 63 || p.spsId > 15) return fail(Malformed, "a picture parameter set's number is out of range");
    p.dependentSlices = r.flag();
    p.outputFlag = r.flag();
    p.extraBits = r.u(3);
    r.flag();  // sign data hiding
    p.cabacInit = r.flag();
    p.references = r.ue();
    if (p.references > 14 || r.ue() > 14) return fail(Malformed, "the default reference count is out of range");
    ++p.references;
    const int32_t qp = r.se();
    if (qp < -74 || qp > 25) return fail(Malformed, "the initial quantiser is out of range");
    p.initQp = 26 + qp;
    r.u(2);  // constrained intra prediction, transform skip
    if (r.flag()) r.ue();
    r.se(), r.se();  // chroma quantiser offsets
    p.sliceChromaQp = r.flag();
    p.weighted = r.flag();
    r.flag();  // weighted biprediction
    p.losslessBlocks = r.flag();
    p.tilesAt = r.bits();
    p.tiles = r.flag();
    p.wavefront = r.flag();
    if (p.tiles) {
        const uint32_t columns = r.ue(), rows = r.ue();
        if (columns > 19 || rows > 21 || !(columns + rows)) return fail(Malformed, "the count of tiles is out of range");
        if (!r.flag())
            for (uint32_t i = 0; i < columns + rows; ++i) r.ue();
        r.flag();  // filtering across tiles
    }
    p.filterAcrossAt = r.bits();
    p.filterAcrossSlices = r.flag();
    if (r.flag()) {  // deblocking control
        p.deblockOverride = r.flag();
        p.deblockOff = r.flag();
        if (!p.deblockOff) r.se(), r.se();
    }
    if (r.flag()) skipScalingLists(r);
    p.listModification = r.flag();
    const uint32_t merge = r.ue();
    if (merge > 4) return fail(Malformed, "the parallel merge level is out of range");
    p.log2MergeLevel = merge + 2;
    p.headerExtension = r.flag();
    return noExtensions(r, "the picture parameter set", fail) && ends(r, "the picture parameter set", fail);
}

bool parse(std::span<const uint8_t> nal, const ParameterSets& sets, SliceHeader& h, Failure& fail) {
    h = {};
    BitReader r(nal);
    r.u(1);
    h.type = uint8_t(r.u(6));
    r.u(6);
    const uint32_t temporal = r.u(3);
    if (!temporal) return fail(Malformed, "a slice's temporal layer is out of range");
    h.temporalId = uint8_t(temporal - 1);
    if (isKeyFrame(h.type) && h.temporalId) return fail(Malformed, "a key frame in a higher temporal layer");
    h.first = r.flag();
    if (h.type >= 16 && h.type <= 23) r.flag();  // no_output_of_prior_pics_flag
    h.ppsId = r.ue();
    if (!r.ok()) return cutShort("a slice header", fail);
    const Pps* p = h.ppsId < 64 ? sets.pps[h.ppsId] : nullptr;
    const Sps* s = p ? sets.sps[p->spsId] : nullptr;
    if (!s) return fail(MissingParameterSet, "a slice names a parameter set the stream has not sent");
    if (!h.first) {
        if (p->dependentSlices) h.dependent = r.flag();
        h.address = r.u(ceilLog2(s->ctbs()));
        if (h.address >= s->ctbs()) return fail(Malformed, "a slice starts outside the picture");
    }
    if (!h.dependent) {
        r.u(p->extraBits);
        const uint32_t type = r.ue();
        if (type == 0) return fail(BSlices, "a B slice: the pictures must be I and P only");
        if (type > 2) return fail(Malformed, "a slice's type is out of range");
        h.p = type == 1;
        if (p->outputFlag && !r.flag()) return fail(HiddenPicture, "a picture is not shown, so it cannot be a frame");
        uint32_t current = 0;  // NumPicTotalCurr: the references this picture may use
        if (!isIdr(h.type)) {
            h.orderAt = r;
            h.orderLsb = r.u(s->orderBits);
            const uint32_t count = uint32_t(s->refSets.size());
            if (!r.flag()) {
                if (!readRefSet(r, count, count, s->refSets, h.refs, fail)) return false;
            } else {
                const uint32_t index = r.u(ceilLog2(count));
                if (index >= count) return fail(Malformed, "a slice names a reference picture set that does not exist");
                h.refs = s->refSets[index];
            }
            h.refsEnd = r;
            for (uint32_t i = 0; i < h.refs.nBefore; ++i) current += h.refs.before[i].used;
            for (uint32_t i = 0; i < h.refs.nAfter; ++i) current += h.refs.after[i].used;
            if (s->longTerm && ((s->longTermSets && r.ue()) || r.ue()))
                return fail(LongTermReferences, "a long-term reference picture is in use");
            if (s->temporalMv) h.temporalMv = r.flag();
        }
        bool sao = false;
        if (s->sao) {
            sao = r.flag();
            if (s->chromaFormat) sao |= r.flag();
        }
        if (h.p) {
            if (isKeyFrame(h.type)) return fail(Malformed, "a key frame has a P slice");
            if (!current) return fail(Malformed, "a P slice has no reference picture");
            uint32_t references = p->references;
            if (r.flag()) {
                references = r.ue();
                if (references > 14) return fail(Malformed, "a slice's reference count is out of range");
                ++references;
            }
            // Vector prediction scales by the distances between pictures when candidates point at different ones, and
            // the rounding is not the same after pictures are inserted.
            if (current > 1 && references > 1)
                return fail(SeveralReferences, "a P slice uses more than one reference picture: encode with one");
            uint32_t which = 0;  // one entry only: more than one reference picture has one active
            if (p->listModification && current > 1 && r.flag()) which = r.u(ceilLog2(current));
            for (uint32_t i = 0, used = 0; i < h.refs.nBefore; ++i)
                if (h.refs.before[i].used && used++ == which) h.reference = h.refs.before[i].delta;
            if (p->cabacInit) r.flag();
            if (h.temporalMv && references > 1) r.ue();  // the collocated picture
            if (p->weighted) skipWeights(r, s->chromaFormat != 0, references);
            r.ue();  // merge candidates
        }
        r.se();  // the quantiser
        if (p->sliceChromaQp) r.se(), r.se();
        bool deblockOff = p->deblockOff;
        if (p->deblockOverride && r.flag()) {
            deblockOff = r.flag();
            if (!deblockOff) r.se(), r.se();
        }
        if (p->filterAcrossSlices && (sao || !deblockOff)) r.flag();
    }
    h.entriesAt = r;
    if (p->wavefront || p->tiles) {
        const uint32_t rows = r.ue();
        if (rows >= (p->tiles ? s->ctbs() : s->ctbRows())) {
            if (r.ok()) return fail(Malformed, "a slice has more entry points than coding tree rows");
        } else if (rows) {
            const uint32_t width = r.ue() + 1;
            if (width > 32) return fail(Malformed, "a slice's entry points are out of range");
            for (uint32_t i = 0; i < rows; ++i) r.u(width);
        }
    }
    if (p->headerExtension) {
        const uint32_t bytes = r.ue();
        if (bytes > 256) return fail(Malformed, "a slice header's extension is out of range");
        for (uint32_t i = 0; i < bytes; ++i) r.u(8);
    }
    h.end = r.bits();
    if (!ends(r, "a slice header", fail)) return false;
    h.data = r.offset();
    return true;
}

}  // namespace palladion::media::hevc
