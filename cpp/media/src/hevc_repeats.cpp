#include "palladion/media/hevc_repeats.h"

#include "hevc_skip.h"
#include "hevc_syntax.h"

#include <algorithm>
#include <array>
#include <cstring>

namespace palladion::media {

using namespace hevc;

const char* name(HevcRefusal r) {
    switch (r) {
        case HevcRefusal::None: return "none";
        case HevcRefusal::BSlices: return "B slices";
        case HevcRefusal::Reordering: return "reordering";
        case HevcRefusal::SeveralReferences: return "several references";
        case HevcRefusal::LongTermReferences: return "long-term references";
        case HevcRefusal::HiddenPicture: return "hidden picture";
        case HevcRefusal::Tiles: return "tiles";
        case HevcRefusal::Extension: return "extension";
        case HevcRefusal::Layers: return "layers";
        case HevcRefusal::HrdParameters: return "HRD parameters";
        case HevcRefusal::FieldPictures: return "field pictures";
        case HevcRefusal::SeparateColourPlanes: return "separate colour planes";
        case HevcRefusal::PictureSize: return "picture size";
        case HevcRefusal::EndOfSequence: return "end of sequence";
        case HevcRefusal::UnknownSlice: return "unknown slice";
        case HevcRefusal::MissingParameterSet: return "missing parameter set";
        case HevcRefusal::MissingReference: return "missing reference";
        case HevcRefusal::Malformed: return "malformed";
        case HevcRefusal::AccessUnit: return "access unit";
        case HevcRefusal::NoKeyFrame: return "no key frame";
        case HevcRefusal::LongestRunNeeded: return "longest run needed";
        case HevcRefusal::UnevenMotion: return "uneven motion";
        case HevcRefusal::RunTooLong: return "run too long";
        case HevcRefusal::OrderBits: return "order bits";
        case HevcRefusal::OrderFollowsTime: return "order follows time";
        case HevcRefusal::PictureBuffer: return "picture buffer";
        case HevcRefusal::Region: return "region";
        case HevcRefusal::Cells: return "cells";
        case HevcRefusal::Output: return "output";
        case HevcRefusal::CallOrder: return "call order";
    }
    return "unknown";
}

void HevcAccessUnit::appendTo(std::vector<uint8_t>& out) const {
    out.reserve(out.size() + bytes);
    for (const auto& p : pieces) out.insert(out.end(), p.begin(), p.end());
}

namespace {

using Bytes = std::span<const uint8_t>;
constexpr uint8_t kStartCode[] = {0, 0, 0, 1};
constexpr int64_t kMaxOrderDistance = 1 << 15;  // a reference picture set's
constexpr uint32_t kSpacedOrderBits = 16;
constexpr size_t kMaxConfigurations = 4;

// Picture order counts as a decoder derives them from the low bits a slice carries (8.3.1).
struct OrderCounter {
    uint32_t bits = 4;
    int64_t anchor = 0;  // the last picture of the lowest temporal layer that others may refer to

    uint32_t low(int64_t order) const { return uint32_t(order & ((int64_t(1) << bits) - 1)); }
    int64_t derive(uint32_t lsb) const {
        const int64_t size = int64_t(1) << bits, last = low(anchor);
        int64_t high = anchor - last;
        if (lsb < last && last - lsb >= size / 2) high += size;
        if (lsb > last && lsb - last > size / 2) high -= size;
        return high + lsb;
    }
};

struct SentSps {
    std::vector<uint8_t> nal;
    Sps sps;
    uint32_t widenedTo = 0;
    std::vector<uint8_t> widened;
};
struct SentPps {
    std::vector<uint8_t> nal;
    Pps pps;
};

// A skip slice and the parameter sets it was built from.
struct Configuration {
    std::vector<uint8_t> sps, pps;
    uint32_t orderBits = 0;
    SkipSlice slice;
};

struct Unit {
    size_t at = 0, end = 0;  // in the access unit; `end` is before any trailing zeros
    uint8_t type = 0;
    size_t slice = 0;  // its header, for a slice
};

// A picture's number in the encoder's stream and in ours.
struct Order {
    int64_t encoder = 0, ours = 0;
    int32_t motion = 0;  // the distance its motion vectors span: 0 without any, kMixed if its slices' differ
};
constexpr int32_t kMixed = 1;

}  // namespace

struct HevcRepeats::Impl {
    explicit Impl(Write w) : write(std::move(w)) {}

    Write write;
    Failure failure;
    std::string error;
    Stats stats;

    // The session's: kept across parts, so a part with the parameter sets of the one before parses and builds nothing.
    std::array<std::unique_ptr<SentSps>, 16> spsStore;
    std::array<std::unique_ptr<SentPps>, 64> ppsStore;
    std::vector<std::shared_ptr<const Configuration>> configurations;  // the newest last

    // The part's.
    bool open = false, opened = false;  // opened: it has a picture
    HevcRepeatPart part;
    int64_t spacing = 0;  // 0: pictures after a run move up; otherwise what every distance is multiplied by
    std::array<const Sps*, 16> sps{};
    std::array<const Pps*, 64> pps{};
    uint32_t encoderBits = 0, orderBits = 0;  // the picture order field's width in the encoder's stream and in ours
    OrderCounter encoderCounter, ourCounter;
    int64_t gap = 1;             // the last distance between two of the encoder's pictures
    std::vector<Order> kept;     // the decoded picture buffer behind the last picture: what the next may refer to

    // The last encoded picture, whose repeats wait for the next one.
    struct Held {
        std::shared_ptr<const Configuration> configuration;  // null while nothing repeats it
        uint32_t pps = 0;
        bool reference = false;  // later pictures can refer to it
        uint32_t repeats = 0;
        Order order;
        uint8_t temporalId = 0;
        bool delimiter = false;
        uint32_t pictureBuffer = 0;
    } held;

    // Reused from one access unit to the next.
    std::vector<Unit> units;
    std::vector<SliceHeader> slices;
    std::vector<uint8_t> made;
    struct Piece {
        const uint8_t* data;  // null: in `made`
        size_t at, size;
    };
    std::vector<Piece> pieces;
    std::vector<Bytes> spans;

    bool fail(HevcRefusal code, std::string why) { return failure(code, std::move(why)); }

    bool failTiles() {
        return fail(HevcRefusal::Tiles, "the pictures are coded in tiles, and no parameters without them are stated");
    }
    bool failOrderFollowsTime() {
        return fail(HevcRefusal::OrderFollowsTime,
                    "the stream declares its picture order proportional to time, which spacing it would break");
    }

    // -- reading

    bool readSps(Bytes nal) {
        const auto keep = [&](std::unique_ptr<SentSps> sent) {
            const uint32_t id = sent->sps.id;
            spsStore[id] = std::move(sent);
            return id;
        };
        uint32_t id = 16;
        for (uint32_t i = 0; i < 16; ++i)
            if (spsStore[i] && std::ranges::equal(spsStore[i]->nal, nal)) id = i;
        if (id == 16) {
            auto sent = std::make_unique<SentSps>();
            if (!parse(nal, sent->sps, failure)) return false;
            sent->nal.assign(nal.begin(), nal.end());
            sps[sent->sps.id] = nullptr;
            id = keep(std::move(sent));
        }
        SentSps& s = *spsStore[id];
        sps[id] = &s.sps;
        if (!orderBits) {
            encoderBits = s.sps.orderBits;
            const uint32_t asked = part.orderBits ? part.orderBits : spacing ? kSpacedOrderBits : 0;
            orderBits = std::max(encoderBits, asked);
            encoderCounter.bits = encoderBits;
            ourCounter.bits = orderBits;
        } else if (s.sps.orderBits != encoderBits) {
            return fail(HevcRefusal::OrderBits, "the picture order field changes its width within a part");
        }
        if (spacing && s.sps.orderFollowsTime) return failOrderFollowsTime();
        if (orderBits != encoderBits && s.widenedTo != orderBits) {
            if (s.sps.longTermSets)
                return fail(HevcRefusal::LongTermReferences,
                            "the sequence parameter set lists long-term reference pictures");
            s.widened.clear();
            widenOrderBits(nal, s.sps, orderBits, s.widened);
            s.widenedTo = orderBits;
        }
        return true;
    }

    bool readPps(Bytes nal) {
        for (const auto& p : ppsStore)
            if (p && std::ranges::equal(p->nal, nal)) {
                pps[p->pps.id] = &p->pps;
                return true;
            }
        auto sent = std::make_unique<SentPps>();
        if (!parse(nal, sent->pps, failure)) return false;
        sent->nal.assign(nal.begin(), nal.end());
        const uint32_t id = sent->pps.id;
        pps[id] = &sent->pps;
        ppsStore[id] = std::move(sent);
        return true;
    }

    // Splits one access unit and reads its parameter sets and, unless `setsOnly`, its slice headers: `units`, `slices`.
    bool read(Bytes in, bool& delimiter, bool setsOnly = false) {
        units.clear();
        slices.clear();
        size_t at = nextUnit(in, 0);
        if (at == std::string::npos) return fail(HevcRefusal::AccessUnit, "an access unit without a NAL unit");
        if (std::any_of(in.begin(), in.begin() + ptrdiff_t(at - 1), [](uint8_t b) { return b != 0; }))
            return fail(HevcRefusal::Malformed, "an access unit does not begin with a start code");
        while (at != std::string::npos) {
            const size_t next = nextUnit(in, at);
            size_t end = next == std::string::npos ? in.size() : next - 3;
            while (end > at && !in[end - 1]) --end;
            const Bytes nal = in.subspan(at, end - at);
            if (nal.size() < 3 && !(nal.size() == 2 && nalType(nal[0]) >= kEos))
                return fail(HevcRefusal::Malformed, "a NAL unit is cut short");
            if (nal[0] & 0x80 || !(nal[1] & 7)) return fail(HevcRefusal::Malformed, "a NAL unit's header is invalid");
            if (nal[0] & 1 || nal[1] >> 3) return fail(HevcRefusal::Layers, "a NAL unit of another layer");
            Unit u{at, end, nalType(nal[0]), 0};
            if (isSlice(u.type)) {
                if (setsOnly) return true;
                u.slice = slices.size();
                if (!readSlice(nal, u.type)) return false;
            } else if (!readOther(nal, u.type)) {
                return false;
            }
            delimiter |= u.type == kAud;
            units.push_back(u);
            at = next;
        }
        return setsOnly || !slices.empty() || fail(HevcRefusal::AccessUnit, "an access unit without a picture");
    }

    bool readOther(Bytes nal, uint8_t type) {
        if (type == kEos || type == kEob)
            return fail(HevcRefusal::EndOfSequence, "the stream ends its sequence inside a part");
        // What may only stand before a picture would open the next access unit (7.4.2.4.4).
        const bool opens = (type >= kVps && type <= kAud) || type == kPrefixSei || (type >= 41 && type <= 44) ||
                           (type >= 48 && type <= 55);
        if (opens && !slices.empty())
            return fail(HevcRefusal::AccessUnit, "more than one access unit was given as one frame");
        if (type == kVps) {
            bool orderFollowsTime = false;
            if (!checkVps(nal, orderFollowsTime, failure)) return false;
            return !(spacing && orderFollowsTime) || failOrderFollowsTime();
        }
        if (type == kSps) return readSps(nal);
        if (type == kPps) return readPps(nal);
        return true;
    }

    bool readSlice(Bytes nal, uint8_t type) {
        if (type >= kRadlN && type <= kRaslR)
            return fail(HevcRefusal::Reordering, "a leading picture: the pictures must be in output order");
        if (type > kRaslR && !isKeyFrame(type))
            return fail(HevcRefusal::UnknownSlice, "a slice of the reserved type " + std::to_string(type));
        SliceHeader& h = slices.emplace_back();
        if (!parse(nal, {sps, pps}, h, failure)) return false;
        if (h.first != (slices.size() == 1))
            return fail(HevcRefusal::AccessUnit, h.first ? "more than one picture was given as one frame"
                                                         : "a picture without its first slice");
        if (h.first) return true;
        const SliceHeader &one = slices.front(), &before = slices[slices.size() - 2];
        // In tiles, which are coded one after another, a slice may stand above the one before it.
        if ((h.address <= before.address && !pps[h.ppsId]->tiles) || h.type != one.type || h.temporalId != one.temporalId ||
            h.ppsId != one.ppsId || (!h.dependent && (h.orderLsb != one.orderLsb || h.refs != one.refs)))
            return fail(HevcRefusal::Malformed, "the slices of a picture disagree");
        return true;
    }

    // -- writing

    void untouched(Bytes b) {
        if (b.empty()) return;
        pieces.push_back({b.data(), 0, b.size()});
        stats.encoderBytes += b.size();
    }
    void madeSince(size_t start) { pieces.push_back({nullptr, start, made.size() - start}); }

    bool emit(bool repeat) {
        spans.clear();
        size_t bytes = 0;
        for (const Piece& p : pieces) {
            spans.push_back({p.data ? p.data : made.data() + p.at, p.size});
            bytes += p.size;
        }
        stats.writtenBytes += made.size();
        (repeat ? stats.repeats : stats.coded) += 1;
        return write({spans, bytes, repeat}) || fail(HevcRefusal::Output, "the output refused an access unit");
    }

    // The parameters of the slice that repeats a picture of `p`: its own, or without tiles, which a slice over the whole
    // picture would have to say the beginnings of. Null: the stream has none, and frame() refused it.
    const Pps* repeating(const Pps& p) const {
        if (!p.tiles) return &p;
        for (const Pps* other : pps)
            if (other && !other->tiles && other->spsId == p.spsId) return other;
        return nullptr;
    }

    std::shared_ptr<const Configuration> configurationOf(const Pps& coded) {
        const Pps& p = *repeating(coded);
        const std::vector<uint8_t>&spsNal = spsStore[p.spsId]->nal, &ppsNal = ppsStore[p.id]->nal;
        for (const auto& c : configurations)
            if (c->orderBits == orderBits && c->sps == spsNal && c->pps == ppsNal) return c;
        auto c = std::make_shared<Configuration>();
        c->sps = spsNal;
        c->pps = ppsNal;
        c->orderBits = orderBits;
        const Sps& s = spsStore[p.spsId]->sps;
        if (!c->slice.build(s, p, CtbRegion::whole(s), orderBits, failure)) return nullptr;
        ++stats.skipSlices;
        if (configurations.size() == kMaxConfigurations) configurations.erase(configurations.begin());
        configurations.push_back(c);
        return c;
    }

    // The held picture's repeats, `step` apart. `next`: the reference set of the encoder's next picture, which names
    // the pictures the repeats must keep; null at a key frame and at the part's end.
    bool writeRun(int64_t step, const RefSet* next) {
        if (!held.repeats) return true;
        std::array<int64_t, 16> keep{};
        uint32_t n = 0;
        if (next)
            for (uint32_t i = 0; i < next->nBefore; ++i) {
                const Order& o = *find(held.order.encoder + gap + next->before[i].delta);
                if (o.encoder != held.order.encoder) keep[n++] = o.ours;
            }
        if (n + 2 > held.pictureBuffer)
            return fail(HevcRefusal::PictureBuffer, "a repeat needs " + std::to_string(n + 2) +
                                                        " pictures in a decoded picture buffer of " +
                                                        std::to_string(held.pictureBuffer));
        const int64_t oldest = n ? keep[n - 1] : held.order.ours;
        RefSet refs;
        refs.nBefore = n + 1;
        const SkipSlice& slice = held.configuration->slice;
        for (uint32_t k = 1; k <= held.repeats; ++k) {
            const int64_t order = held.order.ours + k * step;
            if (order - oldest > kMaxOrderDistance)
                return fail(HevcRefusal::RunTooLong, "a run of " + std::to_string(held.repeats) +
                                                         " repeats is longer than a reference can reach: start a new "
                                                         "key frame inside it");
            const uint32_t low = ourCounter.low(order);
            if (!derives(low, order)) return false;
            if (held.temporalId == 0) ourCounter.anchor = order;
            refs.before[0] = {int32_t(held.order.ours - order), true};
            for (uint32_t i = 0; i < n; ++i) refs.before[i + 1] = {int32_t(keep[i] - order), false};
            made.clear();
            pieces.clear();
            if (held.delimiter) {
                made.insert(made.end(), std::begin(kStartCode), std::end(kStartCode));
                made.insert(made.end(), {uint8_t(kAud << 1), uint8_t(held.temporalId + 1), 0x30});  // I and P slices
            }
            made.insert(made.end(), std::begin(kStartCode), std::end(kStartCode));
            slice.writeHeader(made, low, refs, held.temporalId);
            madeSince(0);
            pieces.push_back({slice.data().data(), 0, slice.data().size()});
            if (!emit(true)) return false;
        }
        return true;
    }

    bool derives(uint32_t low, int64_t order) {
        if (order < INT32_MAX && ourCounter.derive(low) == order) return true;
        return fail(HevcRefusal::OrderBits, "a picture order field of " + std::to_string(orderBits) +
                                                " bits is too narrow for this part: ask for more");
    }

    const Order* find(int64_t encoderOrder) const {
        const auto at = std::ranges::find(kept, encoderOrder, &Order::encoder);
        return at == kept.end() ? nullptr : &*at;
    }

    void writeSlice(const SliceHeader& h, Bytes nal, Order order, bool renumber, bool reference) {
        const uint8_t type = uint8_t(h.type + reference);
        const size_t start = made.size();
        if (!renumber || h.dependent) {
            made.push_back(uint8_t(type << 1));
            madeSince(start);
            untouched(nal.subspan(1));
            return;
        }
        const Sps& s = *sps[pps[h.ppsId]->spsId];
        RefSet refs = h.refs;
        for (uint32_t i = 0; i < refs.nBefore; ++i)
            refs.before[i].delta = int32_t(find(order.encoder + refs.before[i].delta)->ours - order.ours);
        BitWriter w(made);
        w.u(8, uint32_t(type) << 1);
        BitReader from(nal);
        from.u(8);
        w.copy(from, h.orderAt.bits() - 8);
        w.u(orderBits, ourCounter.low(order.ours));
        const auto same = std::ranges::find(s.refSets, refs);
        w.flag(same != s.refSets.end());
        if (same != s.refSets.end())
            w.u(ceilLog2(uint32_t(s.refSets.size())), uint32_t(same - s.refSets.begin()));
        else
            hevc::write(w, refs, uint32_t(s.refSets.size()));
        w.copy(h.refsEnd, h.end - h.refsEnd.bits());
        w.trailing();
        // The header ends in a byte that is not zero, so the slice data's emulation prevention bytes stand as they are.
        madeSince(start);
        untouched(nal.subspan(h.data));
        ++stats.rewrittenSlices;
    }

    // -- the stream

    bool frame(Bytes in, uint32_t repeats) {
        if (!open) return fail(HevcRefusal::CallOrder, "a frame outside a part");
        if (repeats > kMaxOrderDistance)
            return fail(HevcRefusal::RunTooLong, "a run of " + std::to_string(repeats) +
                                                     " repeats is longer than a reference can reach: start a new key "
                                                     "frame inside it");
        if (part.longestRun && repeats > *part.longestRun)
            return fail(HevcRefusal::RunTooLong, "a run of " + std::to_string(repeats) +
                                                     " repeats in a part opened for runs of up to " +
                                                     std::to_string(*part.longestRun));
        bool delimiter = false;
        if (!read(in, delimiter)) return false;
        const SliceHeader& h = slices.front();
        const Pps& p = *pps[h.ppsId];
        const Sps& s = *sps[p.spsId];
        if (!repeating(p)) return failTiles();
        if (!opened && !isKeyFrame(h.type)) return fail(HevcRefusal::NoKeyFrame, "the part opens without a key frame");
        for (const SliceHeader& slice : slices)
            if (slice.temporalMv && !spacing)
                return fail(HevcRefusal::LongestRunNeeded,
                            "a slice predicts motion from another picture's: open the part with its longest run, or "
                            "encode without temporal motion prediction");
        const bool fresh = !opened || isIdr(h.type) || (h.type >= kBlaFirst && h.type <= kBlaLast);
        Order order;
        if (fresh) {
            order.encoder = h.orderLsb;
        } else {
            order.encoder = encoderCounter.derive(h.orderLsb);
            if (order.encoder <= held.order.encoder)
                return fail(HevcRefusal::Reordering, "the picture order does not rise: the pictures must be in output "
                                                     "order");
        }
        if (h.refs.nAfter) return fail(HevcRefusal::Reordering, "a picture refers to a later one");
        for (uint32_t i = 0; i < h.refs.nBefore; ++i)
            if (fresh || !find(order.encoder + h.refs.before[i].delta))
                return fail(HevcRefusal::MissingReference, "a picture refers to one that was not kept");
        for (const SliceHeader& slice : slices) {
            if (!slice.p) continue;
            order.motion = !order.motion || order.motion == slice.reference ? slice.reference : kMixed;
            // Motion taken from the reference picture is scaled by the ratio of the two distances unless they are
            // equal, and the scale is rounded and clipped, so it is not the same for spaced distances (8.5.3.2.8).
            const int32_t taken = find(order.encoder + slice.reference)->motion;
            if (spacing > 1 && slice.temporalMv && taken && taken != slice.reference)
                return fail(HevcRefusal::UnevenMotion, "a slice predicts motion across a different distance than the "
                                                       "picture it takes it from: encode without temporal motion "
                                                       "prediction");
        }

        if (!fresh) gap = order.encoder - held.order.encoder;
        if (!writeRun(spacing ? 1 : gap, fresh ? nullptr : &h.refs)) return false;
        if (fresh) {
            // A key frame's number is its low bits alone, which only matter as the start the later ones count from.
            order.ours = ourCounter.low(order.encoder * std::max<int64_t>(spacing, 1));
        } else {
            order.ours = held.order.ours + gap * (spacing ? spacing : int64_t(held.repeats) + 1);
            if (h.refs.nBefore) {
                const Order& oldest = *find(order.encoder + h.refs.before[h.refs.nBefore - 1].delta);
                if (order.ours - oldest.ours > kMaxOrderDistance)
                    return fail(HevcRefusal::RunTooLong, "a picture after a run refers to one farther back than a "
                                                         "reference can reach: start a new key frame inside the run");
            }
            if (!derives(ourCounter.low(order.ours), order.ours)) return false;
        }

        std::shared_ptr<const Configuration> configuration;
        if (repeats && !(configuration = configurationOf(p))) return false;
        // Its repeats refer to it, so it must be a reference picture.
        const bool reference = repeats && isSubLayerNonReference(h.type);
        // Behind a key frame that does not start at 0 a spaced number can equal the encoder's; the distances never do.
        const bool renumber =
            order.ours != order.encoder || orderBits != encoderBits || (spacing > 1 && order.encoder != 0);
        made.clear();
        pieces.clear();
        size_t from = 0;
        for (const Unit& u : units) {
            const bool widen = u.type == kSps && orderBits != encoderBits;
            const bool slice = isSlice(u.type) && (reference || (renumber && !isIdr(u.type)));
            if (!widen && !slice) continue;
            const Bytes nal = in.subspan(u.at, u.end - u.at);
            if (slice && !reference && slices[u.slice].dependent) continue;
            untouched(in.subspan(from, u.at - from));
            if (widen) {
                const auto sent = std::ranges::find_if(
                    spsStore, [&](const auto& s) { return s && std::ranges::equal(s->nal, nal); });
                if (sent == spsStore.end())
                    return fail(HevcRefusal::Malformed, "an access unit has two different sequence parameter sets of "
                                                        "one number");
                const size_t start = made.size();
                made.insert(made.end(), (*sent)->widened.begin(), (*sent)->widened.end());
                madeSince(start);
            } else {
                writeSlice(slices[u.slice], nal, order, renumber, reference);
            }
            from = u.end;
        }
        untouched(in.subspan(from));

        if (!fresh)
            std::erase_if(kept, [&](const Order& o) {
                const auto& b = h.refs.before;
                return std::none_of(b.begin(), b.begin() + h.refs.nBefore,
                                    [&](const RefSet::Ref& r) { return order.encoder + r.delta == o.encoder; });
            });
        else
            kept.clear();
        kept.push_back(order);
        if (h.temporalId == 0) {
            if (!isSubLayerNonReference(h.type)) encoderCounter.anchor = order.encoder;
            if (!isSubLayerNonReference(h.type) || reference) ourCounter.anchor = order.ours;
        }
        held = {std::move(configuration), h.ppsId, reference || !isSubLayerNonReference(h.type), repeats, order, h.temporalId, delimiter, s.pictureBuffer};
        opened = true;
        return emit(false);
    }

    bool more(uint32_t repeats) {
        if (!open || !opened) return fail(HevcRefusal::CallOrder, "repeats of no picture");
        if (!repeats) return true;
        const uint64_t all = uint64_t(held.repeats) + repeats;
        if (const uint64_t most = part.longestRun ? *part.longestRun : uint64_t(kMaxOrderDistance); all > most)
            return fail(HevcRefusal::RunTooLong, "a run of " + std::to_string(all) + " repeats, where " + std::to_string(most) + " is the most");
        // Its header went out as one that nothing refers to.
        if (!held.reference) return fail(HevcRefusal::MissingReference, "repeats of a picture that was written as no reference");
        if (!held.configuration && !(held.configuration = configurationOf(*pps[held.pps]))) return false;
        held.repeats = uint32_t(all);
        return true;
    }

    bool beginPart(const HevcRepeatPart& p) {
        if (open) return fail(HevcRefusal::CallOrder, "a part opened inside another");
        if (p.orderBits && (p.orderBits < 4 || p.orderBits > 16))
            return fail(HevcRefusal::OrderBits, "a picture order field has 4 to 16 bits");
        if (p.longestRun && *p.longestRun >= kMaxOrderDistance - 1)
            return fail(HevcRefusal::RunTooLong, "a part's longest run is at most " +
                                                     std::to_string(kMaxOrderDistance - 2) + " repeats");
        part = p;
        spacing = p.longestRun ? int64_t(*p.longestRun) + 1 : 0;
        sps.fill(nullptr);
        pps.fill(nullptr);
        encoderBits = orderBits = 0;
        gap = 1;
        kept.clear();
        held = {};
        opened = false;
        open = true;
        return true;
    }

    bool check(Bytes in, const HevcRepeatPart& p) {
        bool delimiter = false;
        if (!beginPart(p) || !read(in, delimiter, true)) return false;
        bool any = false;
        for (const Pps* sent : pps) {
            if (!sent) continue;
            const Sps* s = sps[sent->spsId];
            if (!s) return fail(HevcRefusal::MissingParameterSet, "a picture parameter set names one that is not here");
            if (s->pictureBuffer < 2)
                return fail(HevcRefusal::PictureBuffer, "the decoded picture buffer holds one picture, and a repeat "
                                                        "needs two");
            if (!repeating(*sent)) return failTiles();
            any = true;
        }
        return any || fail(HevcRefusal::MissingParameterSet, "no picture parameter set");
    }

    bool endPart() {
        if (!open) return fail(HevcRefusal::CallOrder, "a part closed before it was opened");
        open = false;
        const bool ok = writeRun(spacing ? 1 : gap, nullptr);
        held = {};
        return ok;
    }

    template <class F>
    bool guarded(F call) {
        if (failure.code != HevcRefusal::None) return false;
        if (call()) return true;
        error = std::string("HEVC repeats: ") + failure.what;
        return false;
    }
};

HevcRefusal HevcRepeats::check(std::span<const uint8_t> annexB, const HevcRepeatPart& part, std::string* why) {
    Impl impl({});
    impl.guarded([&] { return impl.check(annexB, part); });
    if (why) *why = impl.error;
    return impl.failure.code;
}

HevcRepeats::HevcRepeats(Write write) : impl_(std::make_unique<Impl>(std::move(write))) {}
HevcRepeats::~HevcRepeats() = default;

bool HevcRepeats::beginPart(const HevcRepeatPart& p) {
    return impl_->guarded([&] { return impl_->beginPart(p); });
}
bool HevcRepeats::frame(std::span<const uint8_t> annexB, uint32_t repeats) {
    return impl_->guarded([&] { return impl_->frame(annexB, repeats); });
}
bool HevcRepeats::more(uint32_t repeats) {
    return impl_->guarded([&] { return impl_->more(repeats); });
}
bool HevcRepeats::endPart() {
    return impl_->guarded([&] { return impl_->endPart(); });
}
HevcRefusal HevcRepeats::refusal() const { return impl_->failure.code; }
const std::string& HevcRepeats::error() const { return impl_->error; }
const HevcRepeats::Stats& HevcRepeats::stats() const { return impl_->stats; }

}  // namespace palladion::media
