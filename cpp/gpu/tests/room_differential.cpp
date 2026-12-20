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
constexpr uint64_t unit = 256 * 1024;

Reply placement(const Refusal& r) {
    if (!r) return Ok;
    if (r.never()) return Never;
    if (r.action() == Refusal::Action::AHolderEnds) return HolderEnds;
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
    std::thread maker;
    Park point = Park::Made;
    Reply finished = Invalid;
    Refusal pending;

    explicit Driver(const Program& program) : p(program) {
        DeviceOptions o;
        o.budgets.frame = unit * (p.child ? 64 : p.limit);
        o.reclaimThread = false;
        trace = trace::TraceDevice::create(DeviceClass::VulkanCore, o);
        Budget& root = trace->device().frameBudget();
        budget = p.child ? root.child("calls", unit * p.limit) : &root;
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
        if (p.record || p.textures) r.textures = unit * n;
        else r.scratch = unit * n;
        auto a = trace->device().admit(*budget, r);
        frames[i] = a.frame;
        return bool(a.frame);
    }
    Reply place(int i, int n, bool record, Refusal& refusal) {
        if (record) {
            testing::Builder b;
            b.compute({{b.scratch(unit * n), testing::W, kStageCompute}});
            auto r = trace->device().record(frames[i], b.build());
            if (!r) return Invalid;
            refusal = r->refused();
            if (bool(refusal) != (r->state() == RecordingState::Refused)) return Invalid;
        } else {
            const auto s = frames[i]->stream(1, unit * n);
            refusal = s.refused;
            if (bool(refusal) != s.bytes.empty()) return Invalid;
        }
        return placement(refusal);
    }
    Reply drive(int id) {
        const auto [op, i, n, after] = p.steps[id];
        auto& f = frames[i];
        switch (op) {
            case Admit: return admit(i, n) ? Ok : Invalid;
            case Release: f->release(); return Ok;
            case Cut: budget->setLimit(unit * n); return Ok;
            case Register:
                return budget->whenRoom(refusals[n].ticket(), [this, id] { callbacks[id] += Called; })
                           ? Ok : NotRegistered;
            case GrowBytes: {
                const auto g = f->grow(kWholeFrame, unit * n, [this, id](bool granted, const std::string&) {
                    callbacks[id] += granted ? GrantedLater : RefusedLater;
                });
                return g == Grow::Granted ? Granted : g == Grow::Waiting ? Waiting : Refused;
            }
            case Stream: case Record: return place(i, n, op == Record, refusals[id]);
            case ParkMade: case ParkReserved:
                point = op == ParkMade ? Park::Made : Park::Reserved;
                core().armPark(point);
                maker = std::thread([this, i, n] { finished = place(i, n, p.record, pending); });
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
        for (int j : h.order)
            ASSERT_EQ(int(expected.callbacks[j]), d.callbacks[j].load())
                << p.name << " step " << k << " callback for " << name(p.steps[j].op) << char('A' + p.steps[j].owner)
                << ": expected " << int(expected.callbacks[j]) << ", got " << d.callbacks[j].load();
        ASSERT_EQ(unit * expected.used, d.budget->used()) << p.name << " step " << k << " budget after "
                                                        << name(p.steps[id].op);
    }
}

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
TEST(RoomDifferential, D14) { sample("D14"); }
TEST(RoomDifferential, Read5A) { sample("read 5 A"); }
TEST(RoomDifferential, Read5B) { sample("read 5 B"); }
TEST(RoomDifferential, Read1Finding2) { sample("read 1 #2"); }
TEST(RoomDifferential, GrowWhileTold) { sample("grow while told"); }
TEST(RoomDifferential, EndDuringOwnCall) { sample("end during own call"); }
TEST(RoomDifferential, SecondRequest) { sample("second request"); }

}  // namespace
}  // namespace palladion::gpu::roomcalls
