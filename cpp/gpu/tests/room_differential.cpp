// Replay paths of the exhaustive room model through real calls; no wait-book or ticket-table inspection.
// Exclusions from replay:
//  - A ParkPoint is global to the device, not per thread: no two simultaneous makers at the same stop.
//  - Only holds with a public operation or named park can be split. No scheduling inside the decision pass,
//    between a callback's detach and its invocation, or inside the backend's free/ack batch.
//  - No exact replay of the abstract byte family's loans, aggregate readbacks, readmissions or creations:
//    real size classes, arena packing, non-atomic readmission and asynchronous retirement change those schedules.
// None of these exclusions suppresses a disagreement on a replayed schedule.
#include "room_calls.h"

#include "builder.h"
#include "palladion/gpu/trace.h"
#include "../src/core.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <thread>

namespace palladion::gpu::roomcalls {
namespace {
using Park = detail::Core::ParkPoint;

Reply placement(const Refusal& r) {
    if (!r) return Ok;
    if (r.never()) return Never;
    if (r.action() == Refusal::Action::AHolderEnds) return HolderEnds;
    if (r.action() == Refusal::Action::EndThisFrame) return EndThisFrame;
    if (!r.waits() || !r.ticket()) return Invalid;
    switch (r.obstacle()) {
        case RoomObstacle::Budget: return WaitBudget;
        case RoomObstacle::Growth: return WaitGrowth;
        case RoomObstacle::Device: return WaitDevice;
        case RoomObstacle::Bound: return WaitBound;
        case RoomObstacle::Frame: return WaitFrame;
        default: return Invalid;
    }
}

// A timeout on waitParked alone cannot bound a join, a call made while parked, or teardown. Keep the whole
// path covered. A deadlock must end the process: there is no safe way to abandon a thread using the test's stack.
struct Deadline {
    std::mutex mutex;
    std::condition_variable cv;
    bool done = false;
    std::thread worker;
    explicit Deadline(const std::string& path) : worker([&, path] {
        std::unique_lock lock(mutex);
        if (!cv.wait_for(lock, std::chrono::seconds(20), [&] { return done; })) {
            std::fprintf(stderr, "room differential: timeout driving %s\n", path.c_str());
            std::fflush(stderr);
            std::abort();
        }
    }) {}
    ~Deadline() {
        {
            std::lock_guard lock(mutex);
            done = true;
        }
        cv.notify_one();
        worker.join();
    }
};

struct Driver {
    const Program& p;
    std::array<std::atomic<int>, kSteps> callbacks{};
    std::unique_ptr<trace::TraceDevice> trace;
    Budget* budget;
    std::array<std::shared_ptr<Frame>, kOwners> frames;
    std::array<Refusal, kSteps> refusals;
    std::shared_ptr<Recording> kept;
    std::thread maker;
    Park point = Park::Made;
    Reply finished = Invalid;
    Refusal pending;
    bool freshPassChunk = false;
    // Driver mutant 76: hide a real wake. A tolerant comparison must still catch its loss.
    bool dropWake = false;

    explicit Driver(const Program& program) : p(program) {
        if (const char* mut = std::getenv("PALLADION_ROOM_DIFFERENTIAL_MUT")) dropWake = std::atoi(mut) == 76;
        DeviceOptions o;
        o.budgets.frame = p.unit * (p.child ? p.rootLimit : p.limit);
        o.reclaimThread = false;
        trace = trace::TraceDevice::create(DeviceClass::VulkanCore, o);
        Budget& root = trace->device().frameBudget();
        budget = p.child ? root.child("calls", p.unit * p.limit) : &root;
    }
    detail::Core& core() { return detail::coreOf(trace->device()); }
    void join() {
        if (!maker.joinable()) return;
        core().releasePark(point);
        maker.join();
    }
    ~Driver() {
        join();
        for (auto& f : frames)
            if (f) f->release();
    }
    bool admit(int i, int n) {
        Reservation r;
        if (p.record || p.textures) r.textures = p.unit * n;
        else r.scratch = p.unit * n;
        auto a = trace->device().admit(i == p.rootOnly ? trace->device().frameBudget() : *budget, r);
        frames[i] = a.frame;
        return bool(a.frame);
    }
    Reply place(int i, int n, bool record, Refusal& refusal, OnRefusal mode) {
        if (record) {
            testing::Builder b;
            b.compute({{b.scratch(p.unit * n), testing::W, kStageCompute}});
            auto r = trace->device().record(frames[i], b.build(), {}, {}, mode);
            if (!r) return Invalid;
            refusal = r->refused();
            if (bool(refusal) != (r->state() == RecordingState::Refused)) return Invalid;
        } else {
            const auto s = frames[i]->stream(1, p.unit * n, mode);
            refusal = s.refused;
            if (bool(refusal) != s.bytes.empty()) return Invalid;
        }
        return placement(refusal);
    }
    Reply drive(int id) {
        const auto [op, i, n, after, yield] = p.steps[id];
        const auto mode = yield ? OnRefusal::Yield : OnRefusal::Wait;
        auto& f = frames[i];
        switch (op) {
            case Admit: return admit(i, n) ? Ok : Invalid;
            case Release: f->release(); return Ok;
            case Cut: budget->setLimit(p.unit * n); return Ok;
            case Register: {
                const bool accepted = budget->whenRoom(refusals[n].ticket(), [this, id] {
                    if (!dropWake) callbacks[id] += Called;
                });
                return accepted ? Ok : NotRegistered;
            }
            case GrowBytes: {
                const auto g = f->grow(kWholeFrame, p.unit * n, [this, id](bool granted, const std::string&) {
                    callbacks[id] += granted ? GrantedLater : RefusedLater;
                });
                return g == Grow::Granted ? Granted : g == Grow::Waiting ? Waiting : Refused;
            }
            case Stream: case Record: return place(i, n, op == Record, refusals[id], mode);
            case Drop: kept.reset(); return Ok;
            case Hold: case Pass: {
                testing::Builder b;
                b.compute({{b.scratch(p.unit * n), testing::W, kStageCompute}});
                const uint64_t made = trace->framePool().made;
                auto r = trace->device().record(f, b.build(), {}, {}, mode);
                if (!r || r->state() != RecordingState::Recording) return Invalid;
                if (op == Hold) {
                    kept = std::move(r);
                    return Ok;
                }
                // P1: the first retry alone must actually have made a fresh chunk. A different
                // arena layout that silently lost this premise would otherwise test another lineage.
                const bool fresh = kept && !freshPassChunk;
                if (trace->framePool().made != made + unsigned(fresh)) return Invalid;
                freshPassChunk |= fresh;
                trace->refusePassOpensAfter(0);
                auto* list = r->list(0);
                if (!list || list->compute(0)) return Invalid;
                trace->refusePassOpensAfter(~uint64_t(0));
                refusals[id] = r->refused();
                return placement(refusals[id]);
            }
            case ParkMade: case ParkReserved:
                point = op == ParkMade ? Park::Made : Park::Reserved;
                core().armPark(point);
                maker = std::thread([this, i, n, mode] { finished = place(i, n, p.record, pending, mode); });
                if (core().waitParked(point, 5000)) return Ok;
                ADD_FAILURE() << "room differential: timeout at " << name(op) << " in " << p.name;
                join();
                return Invalid;
            case Finish:
                join();
                refusals[id] = pending;
                return finished;
        }
        return Invalid;
    }
};

}  // namespace

void replay(const Program& p, const History& h) {
    std::string path = p.name + ":";
    for (int j : h.order) path += " " + std::string(name(p.steps[j].op)) + char('A' + p.steps[j].owner);
    SCOPED_TRACE(path);
    Deadline timeout(path);
    Driver d(p);
    ASSERT_NE(d.budget, nullptr);
    for (int i = 0; i < kOwners; ++i)
        if (p.initial[i] >= 0) ASSERT_TRUE(d.admit(i, p.initial[i]));
    if (p.capped) d.trace->capMemory(d.trace->liveBytes());
    for (size_t k = 0; k < h.order.size(); ++k) {
        const int id = h.order[k];
        const Observation& expected = h.observed[k];
        const Reply got = d.drive(id);
        ASSERT_EQ(expected.reply, got) << p.name << " step " << k << " " << name(p.steps[id].op)
                                       << ": expected " << name(expected.reply) << ", got " << name(got);
        for (int j : h.order) {
            const int delivered = d.callbacks[j].load();
            ASSERT_TRUE(expected.accepts(j, delivered))
                << p.name << " step " << k << " callback for " << name(p.steps[j].op) << char('A' + p.steps[j].owner)
                << ": expected " << int(expected.callbacks[j]) << ", got " << delivered
                << (expected.callbacks[j] == Called && !delivered ? " (missed required wake)" : "");
        }
        ASSERT_EQ(p.unit * expected.used, d.trace->device().frameBudget().used())
            << p.name << " step " << k << " budget after " << name(p.steps[id].op);
    }
}

namespace {
void sample(const std::string& prefix) {
    int coverage = 0;
    for (const Program& p : programs()) {
        if (!p.name.starts_with(prefix)) continue;
        const Result r = explore(p, [&](const History& h, uint64_t serial) {
            if (serial % 37 && prefix == "second request") return;
            if (!::testing::Test::HasFailure()) replay(p, h);
            ++coverage;
        });
        ASSERT_TRUE(r.failure.empty()) << r.failure;
    }
    ASSERT_GT(coverage, 0);
}
TEST(RoomDifferential, DirectGrowsAtChildCut) { sample("Y8 direct"); }
TEST(RoomDifferential, GatedRecoveries) {
    // Exercise the optional side of whenRoom too: the extra calls mutation 2 makes are observable
    // (the model's policy control), but not a breach. Compare both schedules against the same obligations.
    for (const Program& p : programs()) {
        if (p.name != "gated recoveries") continue;
        const Result r = explore(p, [&](const History& required, uint64_t) {
            replay(p, required);
            auto extra = explore(p, [&](const History& early, uint64_t) {
                ASSERT_EQ(required.order, early.order);
                for (size_t k = 0; k < early.order.size(); ++k) {
                    ASSERT_EQ(early.observed[k].gatedMakes, required.observed[k].gatedMakes);
                    for (int j : early.order)
                        ASSERT_TRUE(required.observed[k].accepts(j, early.observed[k].callbacks[j]));
                }
            }, 2);
            ASSERT_TRUE(extra.failure.empty()) << extra.failure;
            EXPECT_GT(extra.extraCalls, 0u);
            std::printf("[room-diff] mutation 2: %llu extra calls, %u gated makes in both histories\n",
                        (unsigned long long)extra.extraCalls, required.observed.back().gatedMakes);
        });
        EXPECT_TRUE(r.failure.empty()) << r.failure;
        return;
    }
    FAIL() << "no gated recovery schedule";
}
TEST(RoomDifferential, InheritedCircle) { sample("inherited circle"); }
TEST(RoomDifferential, InheritedObstacle) { sample("inherited obstacle"); }
TEST(RoomDifferential, TwoParkedYieldingHolders) { sample("two parked"); }
TEST(RoomDifferential, YoungerWaitDoesNotDisplaceYield) { sample("mixed park"); }
TEST(RoomDifferential, ReportRefusesGrowth) { sample("park with growth"); }
TEST(RoomDifferential, StaleYieldTicket) { sample("stale park"); }
TEST(RoomDifferential, UnparkedYield) { sample("unparked holder"); }
TEST(RoomDifferential, YieldLoneImpossible) { sample("lone impossible"); }
TEST(RoomDifferential, D14) { sample("D14"); }
TEST(RoomDifferential, Read5A) { sample("read 5 A"); }
TEST(RoomDifferential, Read5B) { sample("read 5 B"); }
TEST(RoomDifferential, Read1Finding2) { sample("read 1 #2"); }
TEST(RoomDifferential, GrowWhileTold) { sample("grow while told"); }
TEST(RoomDifferential, EndDuringOwnCall) { sample("end during own call"); }
TEST(RoomDifferential, SecondRequest) { sample("second request"); }

}  // namespace
}  // namespace palladion::gpu::roomcalls
