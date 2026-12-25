// The HEVC syntax the repeat writer reads: parameter sets and slice headers, as far as a skip slice and a renumbered
// header depend on them (H.265 7.3). Every count and index is checked, so a stream that is cut short or damaged is
// refused and never read past its end.
#pragma once

#include "hevc_bits.h"
#include "palladion/media/hevc_repeats.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace palladion::media::hevc {

enum NalType : uint8_t {
    kTrailR = 1,
    kRadlN = 6,
    kRaslR = 9,
    kBlaFirst = 16,
    kBlaLast = 18,
    kIdrWRadl = 19,
    kIdrNLp = 20,
    kCra = 21,
    kVps = 32,
    kSps = 33,
    kPps = 34,
    kAud = 35,
    kEos = 36,
    kEob = 37,
    kPrefixSei = 39,
    kSuffixSei = 40,
};
inline uint8_t nalType(uint8_t firstByte) { return firstByte >> 1 & 0x3F; }
inline bool isSlice(uint8_t t) { return t < kVps; }
inline bool isIdr(uint8_t t) { return t == kIdrWRadl || t == kIdrNLp; }
inline bool isKeyFrame(uint8_t t) { return t >= kBlaFirst && t <= kCra; }
inline bool isSubLayerNonReference(uint8_t t) { return t <= 14 && t % 2 == 0; }

struct Failure {
    HevcRefusal code = HevcRefusal::None;
    std::string what;
    bool operator()(HevcRefusal c, std::string why) {  // returns false, for the caller to return
        code = c;
        what = std::move(why);
        return false;
    }
};

// A short-term reference picture set: distances to the current picture, the closest first.
struct RefSet {
    struct Ref {
        int32_t delta = 0;
        bool used = false;
        bool operator==(const Ref&) const = default;
    };
    std::array<Ref, 16> before{}, after{};
    uint32_t nBefore = 0, nAfter = 0;
    bool operator==(const RefSet&) const;
};
void write(BitWriter&, const RefSet&, uint32_t index);  // explicit, as set `index` of the SPS or behind its last

struct Sps {
    uint32_t id = 0;
    uint32_t chromaFormat = 0;  // chroma_format_idc: 0 has no chroma
    uint32_t width = 0, height = 0;
    uint32_t orderBits = 0;  // the picture order count's low bits in a slice header
    uint32_t pictureBuffer = 0;
    uint32_t log2MinBlock = 0, log2Ctb = 0;
    std::vector<RefSet> refSets;
    bool sao = false, longTerm = false, temporalMv = false, orderFollowsTime = false;
    uint32_t longTermSets = 0;
    uint64_t orderBitsAt = 0, orderBitsEnd = 0;  // where the field that sets orderBits is, in payload bits
    uint64_t sizeAt = 0, sizeEnd = 0;            // the width to the end of the conformance window

    uint32_t ctbColumns() const { return (width + (1u << log2Ctb) - 1) >> log2Ctb; }
    uint32_t ctbRows() const { return (height + (1u << log2Ctb) - 1) >> log2Ctb; }
    uint32_t ctbs() const { return ctbColumns() * ctbRows(); }
};

struct Pps {
    uint32_t id = 0, spsId = 0;
    bool dependentSlices = false, outputFlag = false, cabacInit = false, sliceChromaQp = false, weighted = false;
    bool losslessBlocks = false, wavefront = false, filterAcrossSlices = false, deblockOverride = false;
    bool deblockOff = false, listModification = false, headerExtension = false, tiles = false;
    uint32_t extraBits = 0, references = 1;
    int32_t initQp = 26;
    uint32_t log2MergeLevel = 2;
    uint64_t tilesAt = 0, filterAcrossAt = 0;  // the flags' places, in payload bits
};

struct SliceHeader {
    uint8_t type = 0;  // the NAL unit's
    uint8_t temporalId = 0;
    bool first = false, dependent = false;
    bool p = false;
    bool temporalMv = false;
    uint32_t ppsId = 0, address = 0;
    uint32_t orderLsb = 0;
    RefSet refs;
    int32_t reference = 0;  // the distance to the one picture a P slice predicts from; 0 in an I slice
    BitReader orderAt, refsEnd;  // before the picture order field, and behind the reference set; unset for an IDR
    BitReader entriesAt;         // where a header in tiles counts its entry points
    uint64_t end = 0;            // the header's payload bits, without its alignment
    bool filtered = false;       // by deblocking or by sample adaptive offset
    size_t data = 0;             // the NAL unit's first byte of slice data
};

// A video parameter set matters only for the timing it can declare.
bool checkVps(std::span<const uint8_t> nal, bool& orderFollowsTime, Failure&);
bool parse(std::span<const uint8_t> nal, Sps&, Failure&);
bool parse(std::span<const uint8_t> nal, Pps&, Failure&);
// The caller's look-up of a parameter set: null when the stream has not sent it.
struct ParameterSets {
    std::span<const Sps* const, 16> sps;
    std::span<const Pps* const, 64> pps;
};
bool parse(std::span<const uint8_t> nal, const ParameterSets&, SliceHeader&, Failure&);

// Appends the SPS NAL unit with a picture order field of `bits`, everything else as it was.
void widenOrderBits(std::span<const uint8_t> nal, const Sps&, uint32_t bits, std::vector<uint8_t>& out);

// Appends the PPS NAL unit, which has no tiles, under another number and with filtering `across` slices or without. With
// `column`, the pictures have two tiles side by side, the left one so many blocks wide, and across those it is the same.
void forCells(std::span<const uint8_t> nal, const Pps&, uint32_t id, uint32_t column, bool across, std::vector<uint8_t>& out);
// Whether two SPS NAL units differ in nothing but the size and the level.
bool sameButSize(std::span<const uint8_t> a, const Sps&, std::span<const uint8_t> b, const Sps&);

// Appends the VPS or SPS NAL unit with room for `pictures` in the decoder's buffer, everything else as it was, and returns
// the room it stated. 0, and nothing appended, for another unit, a damaged one, or one with temporal layers.
uint32_t withPictureBuffer(std::span<const uint8_t> nal, uint32_t pictures, std::vector<uint8_t>& out);

// The first NAL unit behind a start code at or after `from`; npos without one.
size_t nextUnit(std::span<const uint8_t> annexB, size_t from);

uint32_t ceilLog2(uint32_t);

}  // namespace palladion::media::hevc
