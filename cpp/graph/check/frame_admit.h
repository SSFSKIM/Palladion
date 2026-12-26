// How graph-check and graph-cost wait for room (C12 N3): an admission, a record() placement or a frame's growth that is
// answered "wait" waits for its event and retries, in a loop, until it is served or refused for good, under a
// wall-clock cap. Every admission, record, growth and unit preparation (its stream regions) under cpp/graph/check comes
// through admitWaiting, recordWaiting, growWaiting or prepareWaiting (check_opens.sh refuses any other), and they share
// one round (RoomWait): its cap, its reclaim step, its counters and its figures. Header-only on gpu.h and the graph's
// instance.h, so the libraries that admit (pld_graph_check, pld_graph_calibrate) and the binaries share it.
//
// Why: a frame pool keeps the chunks earlier configs used, idle, until its reclaim step frees them; back-to-back
// configs reach the pool's bound with idle chunks of other sizes, and an admission is refused with a Wait (Bound) that
// the reclaim step answers (R2's first mini run: two KosmicKrisp admissions refused so, and taken as failures); a frame
// lent a larger idle chunk there meets its own loan at record (OwnEvent(LoansEnd)). The loop is N2's contract (gpu.h,
// "Progress"): one retry is not guaranteed to pass, repeated rounds progress. The cap turns a real leak into a red with
// the pool's figures, never a hang or a silent pass.
//
// Every call runs on the arm's own thread, one request at a time, so at most one frame per scope waits while holding
// memory: OwnEvent(AHolderEnds) cannot reach it by contract (gpu.h, Refusal::Action::AHolderEnds), and is failed by name
// as a harness defect if it does. The helper holds that to account per device: a call whose wait is still outstanding
// (it gave up at its cap with its ticket or growth registered) is the device's outstanding wait until its event is
// called, its frame is called again or its frame ends, and any other call on the device that starts before then fails
// by name as a harness defect (RoomWait::busy).
#pragma once
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>

#include "palladion/gpu/gpu.h"
#include "palladion/graph/instance.h"

namespace palladion::graph::check {

// The cap on one call's waiting, every round of it (a LoansEnd redo's readmission included): the reclaim step answers
// a Bound wait in milliseconds under pressure (its idle trim waits minutes, reclaimIdleMs), so 10 s is far past any
// legitimate wait and short against any job's timeout.
inline constexpr std::chrono::milliseconds kAdmissionWait{10'000};

// A device's waits so far: printed as the device closes (graph_open.h), a nonzero count on a quiet host being a
// finding about idle buildup.
struct RoomWaits {
  std::uint64_t waits = 0;         // rounds waited on a ticket or a growth
  std::uint64_t calls = 0;         // admissions, records and grows that waited at least once
  std::uint64_t loan_redos = 0;    // OwnEvent(LoansEnd) answered by a readmission without loans
  std::uint64_t freed_rounds = 0;  // rounds whose reclaim step freed (Reclaimed::freed() > 0)
  double ms = 0;
};
inline std::mutex& roomWaitsLock() {
  static std::mutex m;
  return m;
}
inline std::map<const gpu::Device*, RoomWaits>& roomWaitsTable() {
  static std::map<const gpu::Device*, RoomWaits> t;
  return t;
}
// A device's outstanding wait: the call whose round registered on an event that has not been called yet. `frame` is
// the frame it waits for (a placement's or a growth's); an admission's has none, and only its ticket resolves it.
struct OutstandingWait {
  std::uint64_t round = 0;  // the round's token: a late event clears only its own entry
  bool has_frame = false;
  std::weak_ptr<gpu::Frame> frame;
  std::string what;  // the call's text and the request it waits with
};
inline std::map<const gpu::Device*, OutstandingWait>& outstandingTable() {  // under roomWaitsLock
  static std::map<const gpu::Device*, OutstandingWait> t;
  return t;
}
// The device's waits, taken out of the table (so a later device at the same address starts at zero), with its
// outstanding wait (the device is closing).
inline RoomWaits takeRoomWaits(const gpu::Device& d) {
  std::lock_guard<std::mutex> l(roomWaitsLock());
  RoomWaits w;
  if (auto it = roomWaitsTable().find(&d); it != roomWaitsTable().end()) {
    w = it->second;
    roomWaitsTable().erase(it);
  }
  outstandingTable().erase(&d);
  return w;
}
// The other frames an arm holds in the frame root while one request of its waits: a wait they starve cannot be served
// by anything but their end, which the arm will not do (a carried frame keeps what the next unit continues; a measured
// or filler frame is the measurement). Its timeout says so (RoomWait::failure), and is the harness's budget to fix.
struct HeldOthers {
  std::uint64_t frames = 0, bytes = 0;  // bytes: their reservations (Frame::reserved)
};

// A diagnostic: its time is the elapsed room-handling time of the helper calls (RoomWait::ms, from each helper's
// construction: its waits and the retried call after them), never work time.
inline std::string roomWaitsLine(const RoomWaits& w) {
  char b[240];
  std::snprintf(b, sizeof b,
                "[graph-check] room waits %llu (%llu calls), LoansEnd redos %llu, reclaim rounds that freed %llu, "
                "%.1f ms of elapsed room-handling time in all (a diagnostic, not work time)",
                (unsigned long long)w.waits, (unsigned long long)w.calls, (unsigned long long)w.loan_redos,
                (unsigned long long)w.freed_rounds, w.ms);
  return b;
}

// The slots of the process's recordings that shared memory with another (gpu.h, Recording::sharedSlots).
inline std::atomic<std::uint64_t>& slotsThatShared() {
  static std::atomic<std::uint64_t> n{0};
  return n;
}

inline const char* obstacleName(gpu::RoomObstacle o) {
  switch (o) {
    case gpu::RoomObstacle::None: return "none";
    case gpu::RoomObstacle::Bound: return "Bound";
    case gpu::RoomObstacle::Budget: return "Budget";
    case gpu::RoomObstacle::Device: return "Device";
    case gpu::RoomObstacle::Gate: return "Gate";
    case gpu::RoomObstacle::Surface: return "Surface";
    case gpu::RoomObstacle::Growth: return "Growth";
    case gpu::RoomObstacle::Frame: return "Frame";
  }
  return "?";
}

// What the device's frame root holds at a moment: the figures a timed-out call reports. held is not readable today:
// `held >= used + idle` is a lower bound (the pool's held also counts retiring chunks and a lent chunk's extra), never a
// total. The one seam: when Budget::pool() lands (N2's form 2 row), held and retiring fill here, and nothing else
// changes. Read on the arm's thread only: outstanding() takes the device's lock.
struct PoolReading {
  std::uint64_t limit = 0, used = 0, idle = 0, pending_frees = 0;
};
inline PoolReading readPool(gpu::Device& d, gpu::Budget& b) {
  PoolReading p;
  p.limit = b.limit(), p.used = b.used();
  const gpu::Outstanding o = d.outstanding();  // idleBytes sums every root's; only the frame root has frame chunks
  p.idle = o.idleBytes, p.pending_frees = o.pendingFrees;
  return p;
}

// One call's waiting: its cap, its rounds and its figures. A round registers on its event (a refusal's ticket, or a
// growth's done), runs the reclaim step where the device has no reclaim thread, and blocks on this call's own condition
// variable until the event is called or the cap passes. The event's callback only signals: it may run before the
// registration returns, or on another thread, never under the layer's lock.
class RoomWait {
 public:
  RoomWait(gpu::Device& d, std::string what, std::chrono::milliseconds cap, HeldOthers others = {})
      : d_(d), what_(std::move(what)), cap_(cap), others_(others), t0_(clock::now()) {}
  RoomWait(const RoomWait&) = delete;
  RoomWait& operator=(const RoomWait&) = delete;
  // The device's counters take this call's rounds as it ends.
  ~RoomWait() {
    if (!rounds_ && !redos_) return;
    std::lock_guard<std::mutex> l(roomWaitsLock());
    RoomWaits& w = roomWaitsTable()[&d_];
    w.waits += rounds_, ++w.calls, w.loan_redos += redos_, w.freed_rounds += freed_rounds_, w.ms += ms();
  }

  gpu::Device& device() const { return d_; }
  const std::string& what() const { return what_; }
  std::uint64_t rounds() const { return rounds_; }
  std::uint64_t redos() const { return redos_; }
  double ms() const { return std::chrono::duration<double, std::milli>(clock::now() - t0_).count(); }
  double waited_ms() const { return rounds_ ? ms() : 0; }

  // "" when the call may start on its device; else the harness defect by name: another call's wait on the device is
  // still outstanding. `own` is the frame this call works on (null for an admission): its next call resolves its own
  // frame's outstanding wait, and an ended frame's resolves too.
  std::string busy(const gpu::Frame* own) const {
    std::lock_guard<std::mutex> l(roomWaitsLock());
    auto it = outstandingTable().find(&d_);
    if (it == outstandingTable().end()) return {};
    const OutstandingWait& o = it->second;
    if (o.has_frame) {
      const std::shared_ptr<gpu::Frame> f = o.frame.lock();
      if (!f || f.get() == own) {
        outstandingTable().erase(it);
        return {};
      }
    }
    return what_ + " began while " + o.what +
           " is still outstanding on this device (its event not called, its frame neither called again nor ended): "
           "a harness defect (one outstanding wait per device)";
  }

  // A LoansEnd redo (recordWaiting): one round, under the same cap.
  void redo() { ++redos_, ++rounds_; }

  // The one gate every layer call of the helper passes (an admission, a record, a growth, a unit's stream regions, a
  // whenRoom, the reclaim step, a readmitted frame's stream data, and an ended frame's release before its
  // readmission): the call's absolute deadline (its start plus the cap) is checked BEFORE the layer is called, whatever
  // answered before it, so no call reaches the layer past the cap and no retry loop outlives it. "" with `call` made,
  // or the timeout (with `request`, the latest refusal's figures and the pool's) with nothing called.
  template <class Call>
  std::string step(gpu::Budget& b, const std::string& request, Call&& call) {
    if (clock::now() >= t0_ + cap_) return timeout(b, last_, request);
    std::forward<Call>(call)();
    return {};
  }

  // The cap's failure: the pool's figures, and the arm's other frames where it holds some (a wait they starve).
  std::string timeout(gpu::Budget& b, const gpu::Refusal& r, const std::string& refused) const {
    const std::string cap = "was not served within " + std::to_string(cap_.count()) + " ms";
    if (!others_.frames) return failure(b, r, refused, cap);
    return failure(b, r, refused,
                   cap + ": the arm holds " + std::to_string(others_.frames) + " other frames in this root (" +
                       std::to_string(others_.bytes) +
                       " bytes) while its request waits: the harness needs more budget");
  }

  // Waits on a refusal's ticket, `refused` its entry's text: "" when it is called (retry now), else why not (the cap,
  // with the pool's figures, or a defect).
  // `frame` is the frame whose placement waits (null for an admission).
  std::string onTicket(gpu::Budget& b, const gpu::Refusal& r, const std::string& refused,
                       const std::shared_ptr<gpu::Frame>& frame = nullptr) {
    last_ = r;
    auto s = pend(frame, refused);
    bool registered = false;
    if (std::string e = step(b, refused, [&] { registered = b.whenRoom(r.ticket(), [s] { s->fire(true, {}); }); });
        !e.empty()) {
      s->settle();
      return e;
    }
    if (!registered) {
      s->settle();
      return failure(b, r, refused, "was refused with a ticket its budget does not wait on (a harness defect)");
    }
    return block(b, r, refused, s);
  }

  // Grows `frame` with `grow` (one of Frame::grow's two forms, given the done to pass) and waits on its answer:
  // Granted, "" at once; Refused, why; Waiting, its done's answer under the cap.
  template <class GrowCall>
  std::string onGrow(const std::shared_ptr<gpu::Frame>& frame, std::uint64_t bytes, GrowCall grow) {
    gpu::Budget& b = d_.frameBudget();
    const std::string asked = "a growth of " + std::to_string(bytes) + " bytes";
    auto s = pend(frame, asked);
    gpu::Grow g = gpu::Grow::Refused;
    const auto fire = [s](bool granted, const std::string& why) { s->fire(granted, why); };
    if (std::string e = step(b, asked, [&] { g = grow(fire); }); !e.empty()) {
      s->settle();
      return e;
    }
    if (g != gpu::Grow::Waiting) s->settle();
    if (g == gpu::Grow::Granted) return granted(b, asked);
    if (g == gpu::Grow::Refused) return failure(b, {}, asked, "was refused at once (larger than its budget can ever hold)");
    if (std::string e = block(b, {}, asked, s); !e.empty()) return e;
    if (!s->granted)
      return failure(b, {}, asked, "was refused: " + s->why + " (done(false): the frame is to end, never retried)");
    return granted(b, asked);
  }

  // A growth's grant, judged against the deadline itself: a standalone growth (growWaiting) has no next call to pass
  // the gate, so a grant answered past the cap (at once, or by a done fired after it) is the timeout, as the gate's.
  std::string granted(gpu::Budget& b, const std::string& asked) {
    return step(b, asked, [] {});
  }

  // The figures of a call that failed after waiting, or a defect's: the pool, the refusal's obstacle and bytes, the time
  // and the rounds.
  std::string failure(gpu::Budget& b, const gpu::Refusal& r, const std::string& refused, const std::string& why) const {
    const PoolReading p = readPool(d_, b);
    char f[512];
    std::snprintf(f, sizeof f,
                  " (limit %llu, used %llu, held >= used + idle = %llu, idle %llu, pending frees %llu; obstacle %s, "
                  "ticket %llu bytes; %.1f ms of elapsed room-handling time over %llu rounds, a diagnostic, not work time)",
                  (unsigned long long)p.limit, (unsigned long long)p.used, (unsigned long long)(p.used + p.idle),
                  (unsigned long long)p.idle, (unsigned long long)p.pending_frees, obstacleName(r.obstacle()),
                  (unsigned long long)r.bytes(), ms(), (unsigned long long)rounds_);
    return what_ + " " + why + ": " + refused + f;
  }

  // The wait's own state, shared with its event's callback: fire() is the event (it clears the device's outstanding
  // wait if it is still this round's, then wakes the call), settle() clears it where no event was registered.
  struct Signal {
    const gpu::Device* d = nullptr;
    std::uint64_t round = 0;
    std::mutex m;
    std::condition_variable cv;
    bool set = false, granted = true;
    std::string why;
    void settle() {
      std::lock_guard<std::mutex> l(roomWaitsLock());
      auto it = outstandingTable().find(d);
      if (it != outstandingTable().end() && it->second.round == round) outstandingTable().erase(it);
    }
    void fire(bool g, std::string w) {
      settle();
      {
        std::lock_guard<std::mutex> l(m);
        set = true, granted = g, why = std::move(w);
      }
      cv.notify_all();
    }
  };

 private:
  using clock = std::chrono::steady_clock;

  // A round's signal, registered as the device's outstanding wait before its event is: the event may be called before
  // the registration returns.
  std::shared_ptr<Signal> pend(const std::shared_ptr<gpu::Frame>& frame, const std::string& request) {
    static std::atomic<std::uint64_t> next{0};
    auto s = std::make_shared<Signal>();
    s->d = &d_, s->round = ++next;
    OutstandingWait o;
    o.round = s->round, o.has_frame = frame != nullptr, o.frame = frame, o.what = what_ + " (" + request + ")";
    std::lock_guard<std::mutex> l(roomWaitsLock());
    outstandingTable()[&d_] = std::move(o);
    return s;
  }

  // One round: the reclaim step, then a block until `s` fires or the cap passes.
  std::string block(gpu::Budget& b, const gpu::Refusal& r, const std::string& refused, const std::shared_ptr<Signal>& s) {
    ++rounds_;
    if (!d_.options().reclaimThread) {
      // Reclaimed is read exactly as the frame loop's port reads it (its "freed" is `allowed && freed() > 0`):
      //  - allowed false is a harness defect (reclaim refused on a frame-path thread; this runs on the arm's own
      //    thread, outside every hook), failed by name and never retried;
      //  - a round progressed only when freed() > 0: the non-speculative bytes whose release this step completed.
      //    Speculative bytes, deferred frees and pressure only just started are not progress, so a loop of refuse,
      //    make and free never looks like it. Either way the wait stays on the event, under the same cap.
      std::optional<gpu::Reclaimed> reclaimed;
      if (std::string e = step(b, refused, [&] { reclaimed = d_.reclaim(); }); !e.empty()) return e;
      const gpu::Reclaimed& rc = *reclaimed;
      if (!rc.allowed) return failure(b, r, refused, "could not run the reclaim step (refused on a frame-path thread: a harness defect)");
      if (rc.freed() > 0) ++freed_rounds_;
    }
    std::unique_lock<std::mutex> l(s->m);
    const bool set = s->cv.wait_until(l, t0_ + cap_, [&] { return s->set; });
    l.unlock();
    // A predicate wait answers "set" past the deadline too (an event called before the wait began, at once): what the
    // caller calls next passes the gate (step), so no event that keeps answering at once retries past the cap; a
    // growth, which may have no next call, judges its grant itself (granted).
    return set ? std::string() : timeout(b, r, refused);
  }

  gpu::Device& d_;
  std::string what_;
  std::chrono::milliseconds cap_;
  HeldOthers others_;
  gpu::Refusal last_;  // the latest refusal waited on: a timeout's figures
  clock::time_point t0_;
  std::uint64_t rounds_ = 0, redos_ = 0, freed_rounds_ = 0;
};

// The frames the helper admitted with Reservation::noLoan (a LoansEnd redo's, recycle_arm's), by the frame: the state
// carried with the frame through every later call on it, so a LoansEnd on it is a contract violation at any stage
// (prepare, record), never a second redo. Under roomWaitsLock; an ended frame's entry is pruned.
inline std::map<const gpu::Frame*, std::weak_ptr<gpu::Frame>>& noLoanTable() {
  static std::map<const gpu::Frame*, std::weak_ptr<gpu::Frame>> t;
  return t;
}
inline void markAdmittedWithoutLoans(const std::shared_ptr<gpu::Frame>& f) {
  std::lock_guard<std::mutex> l(roomWaitsLock());
  for (auto it = noLoanTable().begin(); it != noLoanTable().end();)
    it = it->second.expired() ? noLoanTable().erase(it) : std::next(it);
  noLoanTable()[f.get()] = f;
}
inline bool admittedWithoutLoans(const std::shared_ptr<gpu::Frame>& f) {
  std::lock_guard<std::mutex> l(roomWaitsLock());
  const auto it = noLoanTable().find(f.get());
  return it != noLoanTable().end() && it->second.lock() == f;
}

// The one admission (check_opens.sh's single exception): admits `r` on `b`, waiting while the answer is a Wait and
// retrying with the latest refusal's lineage, until a frame or a Never. Null with `error` otherwise.
inline std::shared_ptr<gpu::Frame> admitWith(RoomWait& w, gpu::Budget& b, gpu::Reservation r, std::string& error) {
  const std::string asked = "a frame of " + std::to_string(r.total()) + " bytes";
  for (;;) {
    gpu::Admission a;
    if (std::string e = w.step(b, asked, [&] {
          a = w.device().admit(b, r);
        });
        !e.empty()) {
      error = e;
      return nullptr;
    }
    if (a.frame) {
      if (r.noLoan) markAdmittedWithoutLoans(a.frame);
      return std::move(a.frame);
    }
    if (!a.refused.waits()) {
      error = w.what() + ": a frame of " + std::to_string(r.total()) + " bytes was refused for good: " + a.what;
      return nullptr;
    }
    if (std::string e = w.onTicket(b, a.refused, "a frame of " + std::to_string(r.total()) + " bytes: " + a.what);
        !e.empty()) {
      error = e;
      return nullptr;
    }
    r.retryOf = a.refused.lineage();  // a retry presents its refusal's lineage (Reservation::retryOf)
  }
}

struct Admitted {
  std::shared_ptr<gpu::Frame> frame;  // null: `error` says why
  std::string error;
  std::uint64_t waits = 0;  // the rounds it waited
  double waited_ms = 0;
};

// Admits `r` on `b` (admitWith), under `cap`. `others`: the frames the arm holds in the root meanwhile.
inline Admitted admitWaiting(gpu::Device& d, gpu::Budget& b, const gpu::Reservation& r, const std::string& what,
                             HeldOthers others = {}, std::chrono::milliseconds cap = kAdmissionWait) {
  RoomWait w(d, what, cap, others);
  Admitted out;
  out.error = w.busy(nullptr);
  if (out.error.empty()) out.frame = admitWith(w, b, r, out.error);
  out.waits = w.rounds(), out.waited_ms = w.waited_ms();
  return out;
}

// A unit's preparation (graph::prepare): its instance, unit and context.
struct PrepareUnit {
  const Instance* instance = nullptr;
  std::uint32_t unit = 0;
  const InstanceContext* ctx = nullptr;
};

// How a LoansEnd redo readmits its frame: the frame's budget and reservation, and what the frame needs before it is
// recorded: a unit's preparation (waited out under the same round), or the caller's own stream data (`stream`), or
// nothing. None for a frame admitted with Reservation::noLoan from the start (one that may be continued with what an
// earlier recording kept, where readmitting would lose those slots): it holds no loan, so a LoansEnd on it breaks the
// layer's contract and fails by name.
struct Readmit {
  gpu::Budget* budget = nullptr;
  gpu::Reservation reservation;
  const PrepareUnit* unit = nullptr;
  std::function<void(gpu::Frame&)> stream;  // may be empty
};

inline std::string prepareWith(RoomWait& w, std::shared_ptr<gpu::Frame>& frame, const PrepareUnit& p,
                               const Readmit* readmit);

// OwnEvent(LoansEnd) met by a placement (`where`, its text `text`): the frame's own loans are the obstacle (gpu.h,
// Refusal::Action::LoansEnd: "a redo admitted without loans (Reservation::noLoan) does not meet it"). The frame ends and
// is readmitted through the same admission with noLoan, as a new arrival (retryOf empty: LoansEnd is no admission
// refusal, so it hands back no lineage; a Wait of the readmission retries on that admission's own), then prepared
// again; the caller then retries what met it. Once, under the same round and cap: a LoansEnd with no readmission (a
// frame admitted noLoan) or a second one breaks the layer's contract and fails by name. "" or why it failed.
inline std::string redoWithoutLoans(RoomWait& w, std::shared_ptr<gpu::Frame>& frame, const Readmit* readmit,
                                    const std::string& where, const std::string& text) {
  if (!readmit || admittedWithoutLoans(frame))
    return w.what() + ": CONTRACT VIOLATION: " + where + " was answered OwnEvent(LoansEnd) on a frame admitted "
           "without loans (Reservation::noLoan), which a redo without loans does not meet (gpu.h, "
           "Refusal::Action::LoansEnd): " + text;
  if (w.redos())
    return w.what() + ": CONTRACT VIOLATION: the frame readmitted without loans (Reservation::noLoan) met "
           "OwnEvent(LoansEnd) again at " + where + ", which a redo without loans does not meet (gpu.h, "
           "Refusal::Action::LoansEnd): " + text;
  // The ended frame is released through the gate, and stays the caller's until its readmission is served: past the
  // deadline it is not released at all, and a readmission refused (a Never, the cap) leaves the caller the ended
  // frame, never a null one (releasing it again changes nothing).
  std::shared_ptr<gpu::Frame> ended;
  if (std::string e = w.step(*readmit->budget, where + ", answered OwnEvent(LoansEnd)", [&] {
        w.redo();
        ended = std::move(frame);
        ended->release();
      });
      !e.empty())
    return e;
  gpu::Reservation again = readmit->reservation;
  again.noLoan = true;
  again.retryOf = {};
  std::string e;
  frame = admitWith(w, *readmit->budget, again, e);
  if (!frame) {
    frame = std::move(ended);
    return w.what() + ": the frame ended for its loans (OwnEvent(LoansEnd) at " + where + ") was not readmitted: " + e;
  }
  if (readmit->unit) return prepareWith(w, frame, *readmit->unit, readmit);
  if (readmit->stream)
    return w.step(*readmit->budget, "the readmitted frame's stream data", [&] { readmit->stream(*frame); });
  return {};
}

// Prepares the unit on `frame` (graph::prepare), waiting while a stream region is answered "wait", until it is prepared
// or refused for good, under the round `w`:
//  - Wait on a Frame ticket (the frame's own reservation cannot hold the region): Frame::grow of the region's key and
//    bytes, then prepare again;
//  - Wait on any other ticket: whenRoom on it, then prepare again (Frame::stream takes no lineage: the layer keeps the
//    frame's placement lineage, keyed by the request, so the retry is the same request);
//  - OwnEvent(LoansEnd): redoWithoutLoans, after which the readmitted frame is prepared;
//  - OwnEvent(AHolderEnds): a harness defect, failed by name;
//  - Never, or a failure that is no refusal (L5.read, a retry's region at another size): failed, with its text.
// "" or why it failed; `frame` is the frame prepared at the end (a redo replaces it).
inline std::string prepareWith(RoomWait& w, std::shared_ptr<gpu::Frame>& frame, const PrepareUnit& p,
                               const Readmit* readmit) {
  for (;;) {
    std::string e;
    PrepareRefusal pr;
    bool prepared = false;
    if (std::string gate = w.step(w.device().frameBudget(), "the unit's stream regions", [&] {
          prepared = graph::prepare(*p.instance, p.unit, *frame, *p.ctx, &e, PrepareOptions{&pr});
        });
        !gate.empty())
      return gate;
    if (prepared) return {};
    const gpu::Refusal& r = pr.refusal;
    const std::string region = "the stream region of " + std::to_string(pr.bytes) + " bytes (key " +
                               std::to_string(pr.key) + ")";
    switch (r.state()) {
      case gpu::Refusal::State::Wait: {
        std::string err;
        if (r.obstacle() == gpu::RoomObstacle::Frame) {
          err = w.onGrow(frame, pr.bytes, [&](auto fire) { return frame->grow(pr.key, pr.bytes, std::move(fire)); });
        } else {
          err = w.onTicket(w.device().frameBudget(), r, region + ": " + e, frame);
        }
        if (!err.empty()) return err;
        continue;
      }
      case gpu::Refusal::State::OwnEvent:
        if (r.action() == gpu::Refusal::Action::AHolderEnds)
          return w.what() + ": " + region + " was answered OwnEvent(AHolderEnds), which a caller with one waiting " +
                 "frame per scope cannot receive (a harness defect): " + e;
        if (r.action() == gpu::Refusal::Action::LoansEnd) return redoWithoutLoans(w, frame, readmit, region, e);
        return w.what() + ": " + region + " was answered an own event no placement answers: " + e;
      case gpu::Refusal::State::Never: return w.what() + ": " + region + " was refused: " + e;
      case gpu::Refusal::State::None: break;
    }
    return w.what() + ": the unit could not be prepared: " + e;
  }
}

struct Prepared {
  bool prepared = false;  // false: `error` says why
  std::string error;
  std::uint64_t waits = 0, redos = 0;
};

// Prepares unit `p` on `frame` (prepareWith), under `cap`: the one place under cpp/graph/check that calls
// graph::prepare, which check_opens.sh holds it to.
inline Prepared prepareWaiting(gpu::Device& d, std::shared_ptr<gpu::Frame>& frame, const PrepareUnit& p,
                               const std::string& what, const Readmit* readmit, HeldOthers others = {},
                               std::chrono::milliseconds cap = kAdmissionWait) {
  RoomWait w(d, what, cap, others);
  Prepared out;
  out.error = w.busy(frame.get());
  if (out.error.empty()) out.error = prepareWith(w, frame, p, readmit);
  out.prepared = out.error.empty();
  out.waits = w.rounds(), out.redos = w.redos();
  return out;
}

struct Recorded {
  std::shared_ptr<gpu::Recording> rec;  // Recording, or null: `error` says why
  std::string error;
  std::uint64_t waits = 0, redos = 0;
};

// Records `g` on `frame`, waiting while the placement is answered "wait", until it records or is refused for good:
//  - Wait on a Frame ticket (the frame's own reservation cannot hold it): Frame::grow(graph), then record again;
//  - Wait on any other ticket: whenRoom on it, then record again (the same graph and bindings on the same frame: the
//    layer keys the frame's placement lineage by the request, so the retry is the same request; record takes none);
//  - OwnEvent(LoansEnd), the frame's own loans in the way: redoWithoutLoans, then recorded again;
//  - OwnEvent(AHolderEnds): a harness defect (one waiting frame per scope cannot receive it), failed by name;
//  - Never: failed, with its text.
// `frame` is the frame recorded on at the end (a redo replaces it).
inline Recorded recordWaiting(gpu::Device& d, std::shared_ptr<gpu::Frame>& frame, const gpu::PassGraph& g,
                              const gpu::Bindings& bindings, const gpu::GraphLabels& labels, const std::string& what,
                              const Readmit* readmit, HeldOthers others = {},
                              std::chrono::milliseconds cap = kAdmissionWait) {
  RoomWait w(d, what, cap, others);
  Recorded out;
  const auto done = [&](std::string error) {
    out.error = std::move(error);
    out.waits = w.rounds(), out.redos = w.redos();
    if (!out.error.empty()) out.rec.reset();
    return std::move(out);
  };
  if (std::string e = w.busy(frame.get()); !e.empty()) return done(e);
  for (;;) {
    if (std::string e = w.step(d.frameBudget(), "the graph's placement", [&] {
          out.rec = d.record(frame, g, bindings, labels);
        });
        !e.empty())
      return done(e);
    if (out.rec->state() == gpu::RecordingState::Recording) {
      slotsThatShared() += out.rec->sharedSlots();
      return done({});
    }
    const gpu::Refusal r = out.rec->refused();
    const std::string text = out.rec->refusal();
    out.rec.reset();  // the refused recording goes before the next call
    switch (r.state()) {
      case gpu::Refusal::State::Wait: {
        std::string e;
        if (r.obstacle() == gpu::RoomObstacle::Frame) {
          std::uint64_t ask = 0;
          e = w.step(d.frameBudget(), "the graph's shortfall", [&] { ask = frame->shortfall(g); });
          if (e.empty()) e = w.onGrow(frame, ask, [&](auto fire) { return frame->grow(g, std::move(fire)); });
        } else {
          e = w.onTicket(d.frameBudget(), r, "the graph's placement: " + text, frame);
        }
        if (!e.empty()) return done(e);
        continue;
      }
      case gpu::Refusal::State::OwnEvent:
        if (r.action() == gpu::Refusal::Action::AHolderEnds)
          return done(what + ": the graph's placement was answered OwnEvent(AHolderEnds), which a caller with one waiting "
                             "frame per scope cannot receive (a harness defect): " + text);
        if (r.action() == gpu::Refusal::Action::LoansEnd) {
          if (std::string e = redoWithoutLoans(w, frame, readmit, "the graph's placement", text); !e.empty())
            return done(e);
          continue;
        }
        return done(what + ": the graph's placement was answered an own event no placement answers: " + text);
      case gpu::Refusal::State::Never:
      case gpu::Refusal::State::None: break;
    }
    return done(what + " was refused: " + text);
  }
}

struct Grown {
  bool granted = false;  // false: `error` says why
  std::string error;
  std::uint64_t waits = 0;
};

// Grows `frame` by `bytes` for `key`, waiting while the growth waits, until it is granted or refused (a done(false) is
// the layer's "end this frame", never retried).
inline Grown growWaiting(gpu::Device& d, const std::shared_ptr<gpu::Frame>& frame, std::uint32_t key,
                         std::uint64_t bytes, const std::string& what, HeldOthers others = {},
                         std::chrono::milliseconds cap = kAdmissionWait) {
  RoomWait w(d, what, cap, others);
  Grown out;
  out.error = w.busy(frame.get());
  if (out.error.empty())
    out.error = w.onGrow(frame, bytes, [&](auto fire) { return frame->grow(key, bytes, std::move(fire)); });
  out.granted = out.error.empty();
  out.waits = w.rounds();
  return out;
}

}  // namespace palladion::graph::check
