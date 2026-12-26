#include "palladion/media/hevc_cells.h"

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
constexpr uint32_t kNarrowest = 256;  // a column of tiles (H.265 A.3)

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

struct Cell {
    HevcCell place;
    uint32_t address = 0;   // its first block's, in the picture's
    Sets own;               // its session's, from the last key frame
    SkipSlice skip;
    uint32_t orderLsb = 0;  // its session's number of its last picture
};

// The picture parameters of a cut: pictures of cells without one (`at` 0), or with a tile's edge so many pixels from the left.
struct Cut {
    uint32_t at = 0;
    Pps pps;
    std::vector<uint8_t> nal;
};

void append(std::vector<uint8_t>& out, Bytes b) { out.insert(out.end(), b.begin(), b.end()); }

}  // namespace

struct HevcCells::Impl {
    Failure failure;
    std::string error;
    Sets whole;
    bool across = false;    // the decoder filters across the cells' edges
    std::vector<Cut> cuts;  // the first is none
    std::vector<HevcCell> places;
    std::vector<Cell> cells;   // of the last picture of cells
    const Cut* cut = nullptr;  // theirs
    std::vector<uint8_t> sets, out;
    bool inCells = false;  // the last picture was one of cells
    uint32_t order = 0;    // its number since the key frame

    bool fail(HevcRefusal code, std::string why) { return failure(code, std::move(why)); }

    template <class F>
    Bytes guarded(F call) {
        if (failure.code != HevcRefusal::None) return {};
        Bytes result;
        if (call(result)) return result;
        error = "HEVC cells: " + failure.what;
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
            if (!mine->empty()) return fail(HevcRefusal::Cells, "a session states two parameter sets of one kind");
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

    uint32_t block() const { return 1u << whole.sps.log2Ctb; }

    bool create(Bytes in, std::span<const uint32_t> at) {
        if (!open(in, whole)) return false;
        if (whole.sps.pictureBuffer < 2)
            return fail(HevcRefusal::PictureBuffer, "the decoded picture buffer holds one picture, and a cell that is not "
                                                    "encoded needs two");
        if (at.size() > 62) return fail(HevcRefusal::Cells, "more cuts than a stream has numbers for");
        if (whole.pps.tiles || (whole.pps.wavefront && !at.empty()))
            return fail(HevcRefusal::Cells, "the whole pictures are coded in tiles or wavefronts, which leave no room for a cut");
        for (const std::vector<uint8_t>& nal : {whole.vps, whole.spsNal, whole.ppsNal}) append(sets, kStartCode), append(sets, nal);
        cuts.resize(1 + at.size());
        for (uint32_t i = 0; i < cuts.size(); ++i) {
            Cut& c = cuts[i];
            c.at = i ? at[i - 1] : 0;
            if (i && (c.at % block() || c.at < kNarrowest || c.at + kNarrowest > whole.sps.width || c.at <= cuts[i - 1].at))
                return fail(HevcRefusal::Cells, "a cut at " + std::to_string(c.at) + " in a picture of " + std::to_string(whole.sps.width));
            const uint32_t id = i + (i >= whole.pps.id);
            forCells(whole.ppsNal, whole.pps, id, c.at / block(), across, c.nal);
            if (!parse(c.nal, c.pps, failure)) return false;
            append(sets, kStartCode), append(sets, c.nal);
        }
        return true;
    }

    // Whether a session states the whole pictures' parameters but for the size, the level and filtering across slices.
    bool alike(const Sets& own, const std::string& name) {
        if (!sameButSize(whole.spsNal, whole.sps, own.spsNal, own.sps))
            return fail(HevcRefusal::Cells, name + "'s sequence parameters are not the whole pictures'");
        if (own.pps.filterAcrossSlices || own.pps.tiles) return fail(HevcRefusal::Cells, name + " is filtered across its edges, or in tiles");
        std::vector<uint8_t> renamed;
        forCells(own.ppsNal, own.pps, cuts[0].pps.id, 0, across, renamed);
        return renamed == cuts[0].nal || fail(HevcRefusal::Cells, name + "'s picture parameters are not the whole pictures'");
    }

    // Takes other cells, if they make one picture.
    bool lay(std::span<const HevcCell> given) {
        const auto wrong = [&](size_t i, const char* what) {
            const HevcCell& c = given[i];
            return fail(HevcRefusal::Cells, "cell " + std::to_string(i) + " of " + std::to_string(c.width) + "x" + std::to_string(c.height) + " at " +
                                                std::to_string(c.left) + "," + std::to_string(c.top) + " " + what);
        };
        // A picture's coded size is its own, rounded up to whole small blocks.
        const uint32_t width = whole.sps.width, height = whole.sps.height;
        const auto ends = [&](uint32_t end, uint32_t all) { return end <= all && all - end < block(); };
        places.clear(), cells.clear();
        cut = nullptr;
        for (const Cut& c : cuts)
            if (!given.empty() && c.at == (ends(given[0].width, width) ? 0 : given[0].width)) cut = &c;
        if (!cut) return fail(HevcRefusal::Cells, "a picture whose first cell is neither as wide as it nor as one of its cuts");
        std::vector<Cell> made(given.size());
        uint32_t x = 0, y = 0;  // where the next one begins
        bool all = false;
        for (size_t i = 0; i < given.size(); ++i) {
            const HevcCell& c = given[i];
            const bool side = cut->at && !x;  // the left one of two
            if (all || c.left != x || c.top != y || (side ? c.width != cut->at : !ends(x + c.width, width)))
                return wrong(i, "does not lie where the one before it ends");
            const bool last = ends(y + c.height, height);
            if (!c.height || (!last && (c.height % block() || y + c.height > height))) return wrong(i, "is not whole rows of blocks");
            made[i].place = {x, y, side ? c.width : width - x, last ? height - y : c.height};
            const uint32_t log2 = whole.sps.log2Ctb;
            const auto blocks = [&](uint32_t pixels) { return (pixels + block() - 1) >> log2; };
            made[i].address = (y >> log2) * whole.sps.ctbColumns() + (x >> log2);
            const CtbRegion region{x >> log2, y >> log2, blocks(made[i].place.width), blocks(made[i].place.height)};
            if (!made[i].skip.build(whole.sps, cut->pps, region, whole.sps.orderBits, failure)) return false;
            y = last ? 0 : y + c.height;
            if (last) all = !side, x = cut->at;
        }
        if (!all) return wrong(given.size() - 1, "is the last one, and the picture goes on");
        places.assign(given.begin(), given.end());
        cells = std::move(made);
        return true;
    }

    // A cell's session states its sets with each key frame.
    bool restate(size_t i, Bytes in) {
        const HevcCell& place = cells[i].place;
        Sets& own = cells[i].own;
        own = {};
        if (!open(in, own)) return false;
        const std::string name = "cell " + std::to_string(i);
        if (own.sps.width != place.width || own.sps.height != place.height)
            return fail(HevcRefusal::Cells, name + "'s session has pictures of " + std::to_string(own.sps.width) + "x" + std::to_string(own.sps.height) +
                                                " and not " + std::to_string(place.width) + "x" + std::to_string(place.height));
        return alike(own, name);
    }

    bool sameSets(const Sets& s, Bytes nal, uint8_t type) {
        const std::vector<uint8_t>* mine = s.of(type);
        return !mine || std::ranges::equal(*mine, nal) || fail(HevcRefusal::Cells, "a session changed its parameter sets");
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
        if (inCells && !key) return fail(HevcRefusal::NoKeyFrame, "whole pictures begin after cells without a key frame");
        inCells = false;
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

    bool picture(std::span<const HevcCell> at, std::span<const Bytes> in, Bytes& result) {
        if (in.size() != at.size())
            return fail(HevcRefusal::Cells, std::to_string(in.size()) + " sessions' pictures for " + std::to_string(at.size()) + " cells");
        std::optional<bool> key;
        for (size_t i = 0; i < in.size(); ++i) {
            if (in[i].empty()) {
                if (!inCells || key.value_or(false))
                    return fail(HevcRefusal::NoKeyFrame, "cell " + std::to_string(i) + " has no picture to repeat");
                key = false;
                continue;
            }
            bool any = false;
            const bool read = each(in[i], [&](Bytes, uint8_t type) {
                if (!isSlice(type)) return true;
                if (std::exchange(any, true)) return fail(HevcRefusal::Cells, "a cell's picture has more than one slice");
                if (key && *key != isIdr(type)) return fail(HevcRefusal::NoKeyFrame, "some cells have a key frame and some not");
                key = isIdr(type);
                return *key || inCells || fail(HevcRefusal::NoKeyFrame, "cells begin without a key frame");
            });
            if (!read) return false;
            if (!any) return fail(HevcRefusal::AccessUnit, "an access unit without a picture");
        }
        const bool begins = key.value_or(true);
        if (!cut || !std::ranges::equal(at, places)) {
            if (!begins) return fail(HevcRefusal::NoKeyFrame, "the cells change without a key frame");
            if (!lay(at)) return false;
        }
        for (size_t i = 0; begins && i < in.size(); ++i)
            if (!restate(i, in[i])) return false;
        order = begins ? 0 : order + 1;
        out.clear();
        if (begins) append(out, sets);
        for (size_t i = 0; i < in.size(); ++i) {
            if (in[i].empty()) {
                append(out, kStartCode);
                cells[i].skip.writeHeader(out, orderLsb(), refs(), 0);
                append(out, cells[i].skip.data());
                continue;
            }
            const bool read = each(in[i], [&](Bytes nal, uint8_t type) {
                return isSlice(type) ? slice(cells[i], nal) : sameSets(cells[i].own, nal, type);
            });
            if (!read) return false;
        }
        inCells = true;
        result = out;
        return true;
    }

    uint32_t orderLsb() const { return order & ((1u << whole.sps.orderBits) - 1); }
    // Every slice names the picture before and no other, which is where a cell that is not encoded has its pixels.
    static RefSet refs() {
        RefSet r;
        r.nBefore = 1;
        r.before[0] = {-1, true};
        return r;
    }

    // A cell's picture as the slice of ours that starts where the cell does.
    bool slice(Cell& s, Bytes nal) {
        SliceHeader h;
        if (!parse(nal, {s.own.spsById, s.own.ppsById}, h, failure)) return false;
        const bool idr = isIdr(h.type);
        if (!h.first || (!idr && h.type != kTrailR) || h.temporalId)
            return fail(HevcRefusal::Cells, "a cell's slice is not a whole picture of one layer that others may refer to");
        if (h.temporalMv) return fail(HevcRefusal::Cells, "a cell takes motion from the picture before, where another cell may lie");
        const uint32_t since = (h.orderLsb - s.orderLsb) & ((1u << s.own.sps.orderBits) - 1);
        if (!idr && h.p && h.reference != -int32_t(since))
            return fail(HevcRefusal::MissingReference, "a cell refers to another picture than its last one");
        s.orderLsb = h.orderLsb;

        append(out, kStartCode);
        const bool first = s.address == 0;
        BitWriter w(out);
        BitReader from(nal);
        w.u(16, from.u(16));
        from.flag();
        w.flag(first);
        if (idr) w.flag(from.flag());  // no_output_of_prior_pics_flag
        from.ue();
        w.ue(cut->pps.id);
        if (!first) {
            if (cut->pps.dependentSlices) w.flag(false);
            w.u(ceilLog2(whole.sps.ctbs()), s.address);
        }
        if (!idr) {
            w.copy(from, h.orderAt.bits() - from.bits());
            w.u(whole.sps.orderBits, orderLsb());
            const RefSet r = refs();
            const auto& sent = whole.sps.refSets;
            const auto same = std::ranges::find(sent, r);
            w.flag(same != sent.end());
            if (same != sent.end()) w.u(ceilLog2(uint32_t(sent.size())), uint32_t(same - sent.begin()));
            else hevc::write(w, r, uint32_t(sent.size()));
            from = h.refsEnd;
        }
        w.copy(from, h.entriesAt.bits() - from.bits());
        if (across && h.filtered) w.flag(true);  // across this slice's edges too
        if (cut->at) w.ue(0);  // no entry point: the slice lies in one tile
        w.copy(h.entriesAt, h.end - h.entriesAt.bits());
        w.trailing();
        // The header ends in a byte that is not zero, so the slice data's emulation prevention bytes stand as they are.
        append(out, nal.subspan(h.data));
        return true;
    }
};

std::unique_ptr<HevcCells> HevcCells::create(std::span<const uint8_t> whole, std::span<const uint32_t> cuts, bool across, std::string* why) {
    auto impl = std::make_unique<Impl>();
    impl->across = across;
    impl->guarded([&](Bytes&) { return impl->create(whole, cuts); });
    if (why) *why = impl->error;
    if (impl->failure.code != HevcRefusal::None) return nullptr;
    return std::unique_ptr<HevcCells>(new HevcCells(std::move(impl)));
}

HevcCells::HevcCells(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
HevcCells::~HevcCells() = default;

std::string HevcCells::takes(std::span<const uint8_t> sets) const {
    Impl& i = *impl_;
    const Failure before = std::exchange(i.failure, {});
    Sets own;
    const bool ok = i.open(sets, own) && i.alike(own, "a cell");
    const std::string why = std::exchange(i.failure, before).what;
    return ok ? std::string() : "HEVC cells: " + why;
}

std::span<const uint8_t> HevcCells::parameterSets() const { return impl_->sets; }
std::span<const uint8_t> HevcCells::whole(std::span<const uint8_t> annexB) {
    return impl_->guarded([&](Bytes& result) { return impl_->wholePicture(annexB, result); });
}
std::span<const uint8_t> HevcCells::picture(std::span<const HevcCell> cells, std::span<const std::span<const uint8_t>> coded) {
    return impl_->guarded([&](Bytes& result) { return impl_->picture(cells, coded, result); });
}
HevcRefusal HevcCells::refusal() const { return impl_->failure.code; }
const std::string& HevcCells::error() const { return impl_->error; }

}  // namespace palladion::media
