#include "palladion/media/hevc_strips.h"

#include "hevc_skip.h"
#include "hevc_syntax.h"

#include <algorithm>
#include <optional>
#include <utility>

namespace palladion::media {

using namespace hevc;

namespace {

using Bytes = std::span<const uint8_t>;
constexpr uint8_t kStartCode[] = {0, 0, 0, 1};

// One session's parameter sets, a video, a sequence and a picture one.
struct Sets {
    std::vector<uint8_t> vps, spsNal, ppsNal;
    Sps sps;
    Pps pps;
    std::array<const Sps*, 16> spsById{};
    std::array<const Pps*, 64> ppsById{};

    const std::vector<uint8_t>* of(uint8_t type) const {
        return type == kVps ? &vps : type == kSps ? &spsNal : type == kPps ? &ppsNal : nullptr;
    }
};

struct Strip {
    uint32_t top = 0;   // in rows of blocks
    uint32_t rows = 0;  // in pixels, as its session codes them
    Sets own;
    SkipSlice skip;
    uint32_t orderLsb = 0;  // its session's number of its last picture
};

void append(std::vector<uint8_t>& out, Bytes b) { out.insert(out.end(), b.begin(), b.end()); }

}  // namespace

struct HevcStrips::Impl {
    Failure failure;
    std::string error;
    Sets whole;
    std::vector<Strip> strips;
    Pps pps;             // the strips', under its number in our stream
    bool ready = false;  // the strips' sessions are open
    std::vector<uint8_t> sets, out;
    bool cut = false;    // the last picture was one of strips
    uint32_t order = 0;  // its number since the key frame

    bool fail(HevcRefusal code, std::string why) { return failure(code, std::move(why)); }

    template <class F>
    Bytes guarded(F call) {
        if (failure.code != HevcRefusal::None) return {};
        Bytes result;
        if (call(result)) return result;
        error = "HEVC strips: " + failure.what;
        return {};
    }

    // Calls `with` for each NAL unit, without the zeros behind it, until it returns false.
    template <class F>
    bool each(Bytes in, F with) {
        size_t at = nextUnit(in, 0);
        if (at == std::string::npos) return fail(HevcRefusal::AccessUnit, "an access unit without a NAL unit");
        while (at != std::string::npos) {
            const size_t next = nextUnit(in, at);
            size_t end = next == std::string::npos ? in.size() : next - 3;
            while (end > at && !in[end - 1]) --end;
            if (end - at < 3) return fail(HevcRefusal::Malformed, "a NAL unit is cut short");
            if (in[at] & 0x81 || in[at + 1] >> 3) return fail(HevcRefusal::Layers, "a NAL unit of another layer");
            if (!with(in.subspan(at, end - at), nalType(in[at]))) return false;
            at = next;
        }
        return true;
    }

    bool open(Bytes in, Sets& s) {
        const bool read = each(in, [&](Bytes nal, uint8_t type) {
            auto* mine = const_cast<std::vector<uint8_t>*>(s.of(type));
            if (!mine) return true;
            if (!mine->empty()) return fail(HevcRefusal::Strips, "a session states two parameter sets of one kind");
            mine->assign(nal.begin(), nal.end());
            return true;
        });
        if (!read) return false;
        if (s.vps.empty() || s.spsNal.empty() || s.ppsNal.empty())
            return fail(HevcRefusal::MissingParameterSet, "a session states no video, sequence or picture parameter set");
        bool timed = false;
        if (!checkVps(s.vps, timed, failure) || !parse(s.spsNal, s.sps, failure) || !parse(s.ppsNal, s.pps, failure)) return false;
        if (s.pps.spsId != s.sps.id)
            return fail(HevcRefusal::MissingParameterSet, "a picture parameter set names one that is not here");
        s.spsById[s.sps.id] = &s.sps;
        s.ppsById[s.pps.id] = &s.pps;
        return true;
    }

    bool create(Bytes in, std::span<const uint32_t> rows) {
        if (rows.size() < 2) return fail(HevcRefusal::Strips, "a picture of strips has two or more");
        if (!open(in, whole)) return false;
        if (whole.sps.pictureBuffer < 2)
            return fail(HevcRefusal::PictureBuffer, "the decoded picture buffer holds one picture, and a strip that is "
                                                    "not encoded needs two");
        const uint32_t id = whole.pps.id == 0 ? 1 : 0;
        std::vector<uint8_t> own;
        unfiltered(whole.ppsNal, whole.pps, id, own);
        pps = whole.pps;
        pps.id = id;
        pps.filterAcrossSlices = false;
        for (const std::vector<uint8_t>& nal : {whole.vps, whole.spsNal, whole.ppsNal, own}) append(sets, kStartCode), append(sets, nal);
        strips = std::vector<Strip>(rows.size());
        const uint32_t block = 1u << whole.sps.log2Ctb, columns = whole.sps.ctbColumns();
        for (uint32_t i = 0, at = 0; i < rows.size(); at += rows[i++]) {
            Strip& s = strips[i];
            const bool last = i + 1 == rows.size();
            // The session rounds the last strip's rows up as the whole picture's does.
            s.rows = last ? whole.sps.height - std::min(at, whole.sps.height) : rows[i];
            if (!rows[i] || (last ? rows[i] > s.rows || s.rows - rows[i] >= block : rows[i] % block || at + rows[i] >= whole.sps.height))
                return fail(HevcRefusal::Strips, "strip " + std::to_string(i) + " of " + std::to_string(rows[i]) + " rows is not whole rows of " +
                                                     std::to_string(block) + " pixels in a picture of " + std::to_string(whole.sps.height));
            s.top = at / block;
            const CtbRegion region{s.top * columns, (s.rows + block - 1) / block * columns};
            if (!s.skip.build(whole.sps, pps, region, whole.sps.orderBits, failure)) return false;
        }
        return true;
    }

    bool openStrips(std::span<const Bytes> given) {
        if (given.size() != strips.size())
            return fail(HevcRefusal::Strips, std::to_string(given.size()) + " sessions for " + std::to_string(strips.size()) + " strips");
        for (size_t i = 0; i < strips.size(); ++i) {
            Sets& own = strips[i].own;
            own = {};
            if (!open(given[i], own)) return false;
            const std::string name = "strip " + std::to_string(i);
            if (own.sps.width != whole.sps.width || own.sps.height != strips[i].rows)
                return fail(HevcRefusal::Strips, name + "'s session has pictures of " + std::to_string(own.sps.width) + "x" +
                                                     std::to_string(own.sps.height) + " and not " + std::to_string(whole.sps.width) + "x" +
                                                     std::to_string(strips[i].rows));
            if (!sameButSize(whole.spsNal, whole.sps, own.spsNal, own.sps))
                return fail(HevcRefusal::Strips, name + "'s sequence parameters are not the whole picture's");
            std::vector<uint8_t> renamed;
            unfiltered(own.ppsNal, own.pps, pps.id, renamed);
            if (own.pps.filterAcrossSlices) return fail(HevcRefusal::Strips, name + " is filtered across its edges");
            if (renamed.size() > sets.size() || !std::ranges::equal(Bytes(sets).last(renamed.size()), renamed))
                return fail(HevcRefusal::Strips, name + "'s picture parameters are not the whole picture's");
        }
        ready = true;
        return true;
    }

    bool sameSets(const Sets& s, Bytes nal, uint8_t type) {
        const std::vector<uint8_t>* mine = s.of(type);
        return !mine || std::ranges::equal(*mine, nal) || fail(HevcRefusal::Strips, "a session changed its parameter sets");
    }

    bool wholePicture(Bytes in, Bytes& result) {
        bool key = false, first = true;
        const bool read = each(in, [&](Bytes nal, uint8_t type) {
            if (!isSlice(type)) return sameSets(whole, nal, type);
            if (std::exchange(first, false)) key = isIdr(type);
            return true;
        });
        if (!read) return false;
        if (first) return fail(HevcRefusal::AccessUnit, "an access unit without a picture");
        if (cut && !key) return fail(HevcRefusal::NoKeyFrame, "whole pictures begin after strips without a key frame");
        cut = false;
        if (!key) {
            result = in;
            return true;
        }
        out.assign(sets.begin(), sets.end());
        each(in, [&](Bytes nal, uint8_t type) {
            if (type >= kVps && type <= kPps) return true;
            append(out, kStartCode), append(out, nal);
            return true;
        });
        result = out;
        return true;
    }

    bool picture(std::span<const Bytes> in, Bytes& result) {
        if (!ready) return fail(HevcRefusal::CallOrder, "a picture of strips before their sessions");
        if (in.size() != strips.size())
            return fail(HevcRefusal::Strips, std::to_string(in.size()) + " strips were given for a picture of " +
                                                 std::to_string(strips.size()));
        out.clear();
        std::optional<bool> key;
        for (size_t i = 0; i < in.size(); ++i) {
            if (in[i].empty()) {
                if (!cut || key.value_or(false))
                    return fail(HevcRefusal::NoKeyFrame, "strip " + std::to_string(i) + " has no picture to repeat");
                key = false;
                continue;
            }
            bool any = false;
            const bool read = each(in[i], [&](Bytes nal, uint8_t type) {
                if (!isSlice(type)) return sameSets(strips[i].own, nal, type);
                if (std::exchange(any, true)) return fail(HevcRefusal::Strips, "a strip's picture has more than one slice");
                if (key && *key != isIdr(type)) return fail(HevcRefusal::NoKeyFrame, "some strips have a key frame and some not");
                key = isIdr(type);
                return *key || cut || fail(HevcRefusal::NoKeyFrame, "strips begin without a key frame");
            });
            if (!read) return false;
            if (!any) return fail(HevcRefusal::AccessUnit, "an access unit without a picture");
        }
        order = *key ? 0 : order + 1;
        if (*key) append(out, sets);
        for (size_t i = 0; i < in.size(); ++i) {
            if (in[i].empty()) {
                append(out, kStartCode);
                strips[i].skip.writeHeader(out, orderLsb(), refs(), 0);
                append(out, strips[i].skip.data());
                continue;
            }
            if (!each(in[i], [&](Bytes nal, uint8_t type) { return !isSlice(type) || slice(strips[i], nal); })) return false;
        }
        cut = true;
        result = out;
        return true;
    }

    uint32_t orderLsb() const { return order & ((1u << whole.sps.orderBits) - 1); }
    // Every slice names the picture before and no other, which is where a strip that is not encoded has its rows.
    static RefSet refs() {
        RefSet r;
        r.nBefore = 1;
        r.before[0] = {-1, true};
        return r;
    }

    // A strip's picture as the slice of ours that starts where the strip does.
    bool slice(Strip& s, Bytes nal) {
        SliceHeader h;
        if (!parse(nal, {s.own.spsById, s.own.ppsById}, h, failure)) return false;
        const bool idr = isIdr(h.type);
        if (!h.first || (!idr && h.type != kTrailR) || h.temporalId)
            return fail(HevcRefusal::Strips, "a strip's slice is not a whole picture of one layer that others may refer to");
        if (h.temporalMv) return fail(HevcRefusal::Strips, "a strip takes motion from the picture before, where another strip may lie");
        const uint32_t since = (h.orderLsb - s.orderLsb) & ((1u << s.own.sps.orderBits) - 1);
        if (!idr && h.p && h.reference != -int32_t(since))
            return fail(HevcRefusal::MissingReference, "a strip refers to another picture than its last one");
        s.orderLsb = h.orderLsb;

        append(out, kStartCode);
        const bool first = s.top == 0;
        BitWriter w(out);
        BitReader from(nal);
        w.u(16, from.u(16));
        from.flag();
        w.flag(first);
        if (idr) w.flag(from.flag());  // no_output_of_prior_pics_flag
        from.ue();
        w.ue(pps.id);
        if (!first) {
            if (pps.dependentSlices) w.flag(false);
            w.u(ceilLog2(whole.sps.ctbs()), s.top * whole.sps.ctbColumns());
        }
        if (idr) {
            w.copy(from, h.end - from.bits());
        } else {
            w.copy(from, h.orderAt.bits() - from.bits());
            w.u(whole.sps.orderBits, orderLsb());
            const RefSet r = refs();
            const auto& sent = whole.sps.refSets;
            const auto same = std::ranges::find(sent, r);
            w.flag(same != sent.end());
            if (same != sent.end()) w.u(ceilLog2(uint32_t(sent.size())), uint32_t(same - sent.begin()));
            else hevc::write(w, r, uint32_t(sent.size()));
            w.copy(h.refsEnd, h.end - h.refsEnd.bits());
        }
        w.trailing();
        // The header ends in a byte that is not zero, so the slice data's emulation prevention bytes stand as they are.
        append(out, nal.subspan(h.data));
        return true;
    }
};

std::unique_ptr<HevcStrips> HevcStrips::create(std::span<const uint8_t> whole, std::span<const uint32_t> rows,
                                               std::string* why) {
    auto impl = std::make_unique<Impl>();
    impl->guarded([&](Bytes&) { return impl->create(whole, rows); });
    if (why) *why = impl->error;
    if (impl->failure.code != HevcRefusal::None) return nullptr;
    return std::unique_ptr<HevcStrips>(new HevcStrips(std::move(impl)));
}

HevcStrips::HevcStrips(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
HevcStrips::~HevcStrips() = default;

std::string HevcStrips::open(std::span<const std::span<const uint8_t>> sets) {
    if (impl_->failure.code != HevcRefusal::None) return impl_->error;
    const bool ok = impl_->openStrips(sets);
    const std::string why = std::exchange(impl_->failure, {}).what;
    return ok ? std::string() : "HEVC strips: " + why;
}

std::span<const uint8_t> HevcStrips::parameterSets() const { return impl_->sets; }
std::span<const uint8_t> HevcStrips::whole(std::span<const uint8_t> annexB) {
    return impl_->guarded([&](Bytes& result) { return impl_->wholePicture(annexB, result); });
}
std::span<const uint8_t> HevcStrips::picture(std::span<const std::span<const uint8_t>> strips) {
    return impl_->guarded([&](Bytes& result) { return impl_->picture(strips, result); });
}
HevcRefusal HevcStrips::refusal() const { return impl_->failure.code; }
const std::string& HevcStrips::error() const { return impl_->error; }

}  // namespace palladion::media
