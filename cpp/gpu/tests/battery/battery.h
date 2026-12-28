// What the battery's cases share: the CPU's twin of the kernels' mix, the pipelines of a device, and one way to run a
// graph (admit its frame, record its lists, submit its segments in order, wait, read back).
#pragma once

#include "palladion/gpu/gpu.h"
#include "palladion/gpu/testkit.h"
#include "palladion/shaders/pld_gpu_battery_shaders.h"

#include "../builder.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace palladion::gpu::battery {

using namespace palladion::gpu::testing;
using testkit::Captures;

// shaders/gpu/battery/common.slang's pldMix and pldBusy, on the CPU.
inline uint32_t mix(uint32_t a, uint32_t b, uint32_t salt, uint32_t i) {
    uint32_t x = a * 0x9E3779B1u ^ (b + salt) ^ (i * 0x85EBCA77u);
    x ^= x >> 15;
    x *= 0x2C1B3C6Du;
    x ^= x >> 12;
    return x;
}
inline uint32_t busy(uint32_t v, uint32_t iters) {
    for (uint32_t k = 0; k < iters; ++k) v = v * 1664525u + 1013904223u;
    return v;
}

// The battery's pushed blocks, as the kernels declare them (the shader tool checked their layouts across targets).
struct WritePush {
    uint64_t dst = 0, src = 0;
    uint32_t n = 0, salt = 0, scale = 0, iters = 0;
};
struct PointerPush {
    uint64_t nodes = 0, table = 0;
    uint32_t n = 0, tableIndex = 0, width = 0, pad = 0;
};
struct Node {
    uint32_t value = 0, pad = 0;
    uint64_t target = 0;
};
struct BumpPush {
    uint64_t counter = 0, pool = 0;
    uint32_t n = 0, form = 0;  // form: 0 the unguarded add, 1 the take-back form, 2 the guarded add (forms.slang)
};
struct DrawPush {
    uint64_t add = 0;
    uint32_t value = 0, flags = 0;
};
struct DiffPush {
    uint64_t dst = 0, src0 = 0, src1 = 0;
    uint32_t n = 0, width = 0, salt = 0, flags = 0, iters = 0, depth = 0;
    uint64_t texIn = 0, texOut = 0;
};
// Each mirror against the tool's record of its block (push::<module>::<block>: the padded size, the alignment, the
// fields' offsets), so a block that moves fails the build here.
#define PLD_MIRRORS(T, B)                                                                                         \
    static_assert(sizeof(T) == B::size && alignof(T) == B::alignment, #T " is not " #B " as the tool records it")
PLD_MIRRORS(WritePush, push::basics::gWrite);
PLD_MIRRORS(DrawPush, push::basics::gDraw);
PLD_MIRRORS(PointerPush, push::forms::gPointer);
PLD_MIRRORS(BumpPush, push::forms::gBump);
PLD_MIRRORS(DiffPush, push::differential::gDiff);
#undef PLD_MIRRORS
static_assert(offsetof(WritePush, iters) == push::basics::gWrite::offset::iters);
static_assert(offsetof(DrawPush, flags) == push::basics::gDraw::offset::flags);
static_assert(offsetof(PointerPush, pad) == push::forms::gPointer::offset::pad);
static_assert(offsetof(BumpPush, form) == push::forms::gBump::offset::form);
static_assert(offsetof(DiffPush, iters) == push::differential::gDiff::offset::iters &&
              offsetof(DiffPush, texIn) == push::differential::gDiff::offset::texIn &&
              offsetof(DiffPush, texOut) == push::differential::gDiff::offset::texOut);
enum DiffFlags : uint32_t {
    kReadSrc0 = 1, kReadSrc1 = 2, kWriteDst = 4, kReadTex = 8, kWriteTex = 16, kVertexWrite = 32, kFragmentWrite = 64,
    kDegenerate = 128, kNoVertices = 256,
};

// A device's pipelines of the battery's modules, made on first use.
struct Kernels {
    explicit Kernels(Device& d) : d(d) {}
    Device& d;
    std::shared_ptr<Pipeline> compute(const std::shared_ptr<const ShaderModule>& m, const std::string& entry) {
        auto p = d.computePipeline({m, entry, entry});
        EXPECT_TRUE(p) << "compute pipeline " << entry;
        return p;
    }
    std::shared_ptr<Pipeline> render(const std::shared_ptr<const ShaderModule>& m, const std::string& vs,
                                     const std::string& fs, Format color, Format depth = Format::Undefined,
                                     CompareOp cmp = CompareOp::Always, bool depthWrite = false) {
        RenderPipelineDesc r;
        r.module = m, r.vertex = vs, r.fragment = fs, r.label = vs + "/" + fs;
        r.colors.push_back({color});
        r.depth = depth, r.depthCompare = cmp, r.depthWrite = depthWrite;
        auto p = d.renderPipeline(r);
        EXPECT_TRUE(p) << "render pipeline " << r.label;
        return p;
    }
};

// The bytes of a recording's Readback slots, copied in its onSegment hooks. A Readback slot is readable only in the hook
// of the segment holding its last write, on the thread running it (gpu.h, Recording::readback), so a case that waits and
// then reads reads nothing. Each hook copies every slot not yet copied that is readable, then runs `also` (an owner's verdict).
// The hook holds the recording by pointer: the device holds it while a segment of it is in flight.
class Captured {
public:
    static std::shared_ptr<Captured> on(const std::shared_ptr<Recording>& r, std::vector<uint32_t> slots,
                                        std::function<void(SegmentEvent&)> also = {}) {
        auto c = std::make_shared<Captured>();
        c->slots_ = std::move(slots);
        c->bytes_.resize(c->slots_.size());
        Recording* rec = r.get();
        r->onSegment([c, rec, also](SegmentEvent& e) {
            c->take(*rec);
            if (also) also(e);
        });
        return c;
    }
    // Copies what is readable now (a case may also call it itself, inside a hook of its own).
    void take(Recording& r) {
        std::lock_guard<std::mutex> l(m_);
        for (size_t i = 0; i < slots_.size(); ++i) {
            if (!bytes_[i].empty()) continue;
            auto b = r.readback(slots_[i]);
            bytes_[i].assign(reinterpret_cast<const uint8_t*>(b.data()), reinterpret_cast<const uint8_t*>(b.data()) + b.size());
        }
    }
    // What was copied, in the order of `slots` (an empty capture: never readable).
    Captures get() const {
        std::lock_guard<std::mutex> l(m_);
        return bytes_;
    }

private:
    mutable std::mutex m_;
    std::vector<uint32_t> slots_;
    Captures bytes_;
};

// Records one pass of a list: the case's own calls. False refuses.
using RecordFn = std::function<bool(List&, uint32_t pass, Frame&)>;

struct RunOptions {
    bool threads = false;      // each list on a thread of its own
    Completion* last = nullptr;  // the last submission's completion, when given
    bool mayBeLost = false;  // a submission the device loses is an answer, in `last`, and no test failure
    std::vector<uint64_t>* stamps = nullptr;  // the graph's Timestamp passes' values, in pass order (0: none), when given
    // Called on the recording before any of its lists is recorded, when given; a non-empty answer fails the run.
    std::function<std::string(Recording&)> prepare = {};
    Bindings bindings = {};
    GraphLabels labels = {};
};

// Runs `g` alone in a frame of its own: records every list (on threads when asked), submits each segment as it is
// recorded, waits for the last, and reads back `slots` (each a Readback slot). Empty captures on a refusal (with a
// test failure).
inline Captures runGraph(Device& d, const PassGraph& g, const RecordFn& record, const std::vector<uint32_t>& slots,
                         RunOptions o = {}, const std::function<void(Frame&)>& before = {}) {
    std::shared_ptr<Frame> f = testkit::admit(d, g);
    if (!f) return {};
    if (before) before(*f);
    std::shared_ptr<Recording> r = d.record(f, g, o.bindings, o.labels);
    if (r->state() != RecordingState::Recording) {
        ADD_FAILURE() << "record refused: " << r->refusal();
        return {};
    }
    if (o.prepare)
        if (const std::string why = o.prepare(*r); !why.empty()) {
            ADD_FAILURE() << "the recording's preparation was refused: " << why;
            return {};
        }
    auto captured = Captured::on(r, slots);
    Serial last = 0;
    for (uint32_t s = 0; s < g.segments.size(); ++s) {
        const SegmentDecl& sd = g.segments[s];
        std::vector<bool> ok(sd.listCount, true);
        auto recordList = [&](uint32_t l) {
            List* list = r->list(l);
            for (uint32_t p = g.lists[l].firstPass; p < g.lists[l].firstPass + g.lists[l].passCount; ++p)
                if (!record(*list, p, *f)) {
                    ok[l - sd.firstList] = false;
                    return;
                }
            ok[l - sd.firstList] = list->end();
        };
        if (o.threads && sd.listCount > 1) {
            std::vector<std::thread> ts;
            for (uint32_t l = sd.firstList; l < sd.firstList + sd.listCount; ++l) ts.emplace_back(recordList, l);
            for (auto& t : ts) t.join();
        } else {
            for (uint32_t l = sd.firstList; l < sd.firstList + sd.listCount; ++l) recordList(l);
        }
        for (bool b : ok)
            if (!b) {
                ADD_FAILURE() << "a pass or list was refused: " << r->refusal();
                return {};
            }
        const SegmentRef ref{r, s};
        last = d.submit({&ref, 1});
        if (!last) {
            ADD_FAILURE() << "submit refused: " << r->refusal();
            return {};
        }
    }
    try {
        const Completion c = d.wait(last);
        if (o.last) *o.last = c;
        if (o.stamps)
            for (uint32_t p = 0; p < g.passes.size(); ++p)
                if (g.passes[p].kind == PassKind::Timestamp) o.stamps->push_back(r->timestamp(p).value_or(0));
    } catch (const SubmissionFailed& e) {
        if (o.mayBeLost && o.last) {
            o.last->outcome = e.outcome;
            return {};
        }
        ADD_FAILURE() << "submission " << e.serial << " " << outcomeName(e.outcome) << ": " << e.what();
        return {};
    }
    f->release();
    Captures out = captured->get();
    // A capture never readable would make every comparison of it pass: each must hold its slot's bytes.
    for (size_t i = 0; i < slots.size(); ++i)
        if (out[i].size() != g.slots[slots[i]].bytes) {
            ADD_FAILURE() << "capture of slot " << slots[i] << ": " << out[i].size() << " bytes, the slot has "
                          << g.slots[slots[i]].bytes;
            return {};  // as every other failure: callers stop at their size check
        }
    return out;
}

inline std::vector<uint32_t> words(const std::vector<uint8_t>& b) {
    std::vector<uint32_t> w(b.size() / 4);
    if (!w.empty()) std::memcpy(w.data(), b.data(), w.size() * 4);
    return w;
}

// A pass's uses' index of slot `slot` (the use argument PassEncoder takes).
inline uint32_t useOf(const PassGraph& g, uint32_t pass, uint32_t slot) {
    const PassDecl& p = g.passes[pass];
    for (uint32_t i = 0; i < p.useCount; ++i)
        if (g.uses[p.firstUse + i].slot == slot) return i;
    ADD_FAILURE() << "pass " << pass << " has no use of slot " << slot;
    return 0;
}

}  // namespace palladion::gpu::battery
