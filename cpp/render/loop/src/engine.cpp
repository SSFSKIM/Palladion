// The frame loop's production driver: engine.h.
#include "palladion/render/loop/engine.h"

#include "capacities.h"
#include "residents.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <numeric>
#include <optional>
#include <set>
#if defined(__linux__)
#include <sched.h>
#endif

#include "palladion/graph/key.h"
#include "palladion/render/coverage2d/cpu.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/regions/worker.h"
#include "palladion/render/tier0/strips.h"
#include "palladion/render/view3d/prepare.h"

namespace palladion::render::loop {

namespace {
// S1: a pool task returns even on a refusal. Blocking here can consume the
// last worker needed for a room event; name the defect in every build.
thread_local bool inPoolTask = false;
struct PoolTaskScope {
  PoolTaskScope() { inPoolTask = true; }
  ~PoolTaskScope() { inPoolTask = false; }
};
void requireNonWorker(const char* site) {
  if (!inPoolTask) return;
  std::fprintf(stderr, "frame loop: a pool task must not block (%s)\n", site);
  std::abort();
}

// S12: the preparation scratch of the thread that asks, made at its first preparation and kept for the thread's life, so
// no two threads share one and none is locked. The strip builder's pool is the calling thread alone: a tier0::ThreadPool
// takes one call at a time, so one shared by the engine's threads would have a pool task wait on another's build, and a
// wider one per thread would multiply the machine's threads. The engine's pool is where frames run in parallel. An edit is
// one frame, which has the machine to itself: it may have the engine's one wide builder of 2D coverage (Engine::Wide).
struct Builders {
  tier0::ThreadPool self{1};
  tier0::StripBuilder strips{self};
  view3d::ShapeCache shapes;
  coverage2d::CpuExecutor coverage;  // one thread of its own too; a job's stores come with its frames
};
Builders& builders() {
  thread_local Builders b;
  return b;
}

// #455 form B compatibility boundary. Replace the two forwarding calls with their OnRefusal overloads
// when N2 exposes the option on record and N3 forwards it to every Frame::stream in prepare. Until then
// this layer has no Yield and only the model can exercise the form-B stall guarantee.
struct PlacementCalls {
  enum class OnRefusal { Wait, Yield };
  OnRefusal policy;

  explicit PlacementCalls(const Effect& e) : policy(e.waitOnRefusal ? OnRefusal::Wait : OnRefusal::Yield) {}
  std::shared_ptr<gpu::Recording> record(gpu::Device& dev, const std::shared_ptr<gpu::Frame>& frame,
                                         const graph::Unit& u) const {
    return dev.record(frame, u.graph, u.bindings, u.labels);
  }
  bool prepare(const graph::Instance& inst, std::uint32_t unit, gpu::Frame& frame,
               const graph::InstanceContext& ctx, std::string* err) const {
    return graph::prepare(inst, unit, frame, ctx, err);
  }
};

// Keep layer tickets out of the core. Only a Bound or Budget placement carries a whole
// frame request for the joint root check. Device (including no new charge) has its own test.
Obstacle obstacle(gpu::RoomObstacle kind) {
  switch (kind) {
    case gpu::RoomObstacle::None: return Obstacle::None;
    case gpu::RoomObstacle::Frame: return Obstacle::Frame;
    case gpu::RoomObstacle::Device: return Obstacle::Device;
    case gpu::RoomObstacle::Gate: return Obstacle::Gate;
    case gpu::RoomObstacle::Bound:
    case gpu::RoomObstacle::Budget: return Obstacle::Root;
    case gpu::RoomObstacle::Surface:
    case gpu::RoomObstacle::Growth: return Obstacle::Other;
  }
  std::abort();
}

constexpr std::uint64_t kNoSurface = ~std::uint64_t(0);
Core::PositionKey pk(JobId j, std::uint32_t s, std::uint32_t p) { return Core::positionKey(j, s, p); }
Outcome outcomeOf(gpu::Outcome o) { return Outcome(std::uint8_t(o)); }  // the same three values, in the same order
// A refusal the layer's contract excludes at an entry that answers only None, Wait or Never (an admission, a resident
// range, a staged copy: gpu.h, Refusal), or a wait whose ticket the budget would not keep (those tickets are
// root-scoped and always kept): the job ends by name rather than wait on nothing.
std::string contractBreach(const char* entry, const gpu::Refusal& why, const std::string& text) {
  std::string s = entry;
  if (why.waits())
    s += " waits on a ticket the budget would not keep";
  else if (why.state() == gpu::Refusal::State::OwnEvent)
    s += " was answered with an own event";
  else
    s += " was refused with no refusal state";
  s += ", which gpu.h does not allow there";
  if (!text.empty()) s += ": " + text;
  return s;
}
}  // namespace

// ---- The inbox ------------------------------------------------------------------------------------------------------

// Where every event goes, shared with every callback: the scheduler takes events from it in order. An event of a
// submission waits until the core has heard of the submission (announce); once closed, nothing more is taken.
struct Engine::Inbox {
  std::mutex m;
  std::condition_variable cv;
  std::deque<Event> q;
  // A judgement after a reclaim can register the same ticket again. Its first callback wins, and even a
  // synchronous callback waits for Recorded, Instantiated or Admitted. Erasing and queuing are one FIFO operation: a second
  // callback cannot see a delivery claimed but not yet posted and let Reclaimed overtake it.
  struct Placement {
    gpu::RoomTicket ticket;
    bool recorded = false, due = false;
    std::shared_ptr<TicketCounts> product;
  };
  std::map<Req, Placement> placements;
  void queueRoom(Req req) {  // under m
    Event room;
    room.kind = Event::Kind::Room;
    room.req = req;
    room.ns = now();
    q.push_back(std::move(room));
    if (auto& counts = placements.at(req).product) counts->called.fetch_add(1);
    placements.erase(req);
  }
  void placementDue(Req req) {
    {
      std::lock_guard l(m);
      auto it = placements.find(req);
      if (closed || it == placements.end()) return;
      if (!it->second.recorded) {
        it->second.due = true;
        return;
      }
      queueRoom(req);
    }
    cv.notify_one();
  }
  std::set<gpu::Serial> announced;
  std::map<gpu::Serial, std::vector<Event>> early;
  bool closed = false;
  std::atomic<std::int64_t> callbacks{0};  // layer callbacks registered that run exactly once, not yet run
  std::uint32_t lettingGo = 0;             // under m: LettingGo's now
  std::condition_variable letGo;
  std::atomic<std::int64_t> postTakesUs{0}, letGoTakesUs{0}, roomTakesUs{0};  // testing (Engine::slowThreads)
  std::uint32_t stepping = 0;              // under m: an event taken and its step's effects not yet dispatched
  std::chrono::steady_clock::time_point start;

  void posted() {  // under no lock of the inbox's
    cv.notify_one();
    holdUp(postTakesUs);
  }
  static void holdUp(const std::atomic<std::int64_t>& us) {
    if (const std::int64_t n = us.load(std::memory_order_relaxed)) std::this_thread::sleep_for(std::chrono::microseconds(n));
  }
  std::uint64_t now() const {
    return std::uint64_t(
               std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count()) +
           1;
  }
  void post(Event e) {
    if (!e.ns) e.ns = now();
    {
      std::lock_guard l(m);
      if (closed) return;
      q.push_back(std::move(e));
      const auto& answer = q.back();
      if ((answer.kind == Event::Kind::Recorded && answer.flag) ||
          (answer.kind == Event::Kind::Instantiated && answer.answer == Answer::Wait) ||
          (answer.kind == Event::Kind::Admitted && answer.answer == Answer::Wait) ||
          (answer.kind == Event::Kind::Loaded && answer.obstacle == Obstacle::Device)) {
        auto& placement = placements.at(answer.req);
        placement.recorded = true;
        if (placement.due) queueRoom(answer.req);
      }
    }
    posted();
  }
  // A layer event of submission `serial`: held until the core has heard of the submission. Its final completion is the
  // last of its events (the layer delivers every hook of a submission before its onComplete).
  void postSerial(gpu::Serial serial, Event e) {
    if (!e.ns) e.ns = now();
    {
      std::lock_guard l(m);
      if (closed) return;
      if (serial && !announced.count(serial)) {
        early[serial].push_back(std::move(e));
        return;
      }
      const bool last = e.kind == Event::Kind::SerialFinal;
      q.push_back(std::move(e));
      if (last) announced.erase(serial);
    }
    posted();
  }
  void announce(gpu::Serial serial, Event submitted) {
    if (!submitted.ns) submitted.ns = now();
    {
      std::lock_guard l(m);
      if (closed) return;
      q.push_back(std::move(submitted));
      announced.insert(serial);
      if (auto it = early.find(serial); it != early.end()) {
        for (Event& x : it->second) {
          const bool last = x.kind == Event::Kind::SerialFinal;
          q.push_back(std::move(x));
          if (last) announced.erase(serial);
        }
        early.erase(it);
      }
    }
    posted();
  }
  bool inFlight() {  // a submission the core has heard of, its last completion not yet posted
    std::lock_guard l(m);
    return !announced.empty();
  }
  bool idle() {
    std::lock_guard l(m);
    return q.empty() && early.empty() && stepping == 0;
  }
};

// Held by a pool task that posts an event while it still has a handle of the attempt's instance: from that event on the
// core may count the attempt gone, and a product the instance names stays pinned until the thread is done. Nobody hears of
// that, so an eviction waits for it (evictProducts). Made before the handle, so that it goes after it; begun just before
// the post. A recording's hooks need none: their submission's last event comes after them, on the same thread.
class Engine::LettingGo {
 public:
  explicit LettingGo(std::shared_ptr<Inbox> in) : in_(std::move(in)) {}
  ~LettingGo() {
    if (!begun_) return;
    std::lock_guard l(in_->m);
    if (!--in_->lettingGo) in_->letGo.notify_all();
  }
  LettingGo(const LettingGo&) = delete;
  LettingGo& operator=(const LettingGo&) = delete;
  void begin() {
    if (std::exchange(begun_, true)) return;
    std::lock_guard l(in_->m);
    ++in_->lettingGo;
  }

 private:
  const std::shared_ptr<Inbox> in_;
  bool begun_ = false;
};

// ---- State --------------------------------------------------------------------------------------------------------

// One unit's recording in one round: what its hooks write and post.
struct Engine::UnitTrack {
  std::mutex m;
  AttemptId att = 0;
  JobId job = 0;
  std::uint32_t pos = 0, unit = 0, round = 0;
  std::shared_ptr<const graph::Instance> inst;  // held until the recording is done (its hooks judge with it)
  std::shared_ptr<gpu::Recording> rec;
  graph::UnitOutcome out;            // per segment, for the retry
  std::set<gpu::Serial> errorsSent;  // a submission's errors go with its first segment event only
  Estimates::Key key;                // its shape, for the estimate its completion teaches (S6)
  bool recordedPosted = false;
  std::vector<std::pair<gpu::Serial, Event>> held;  // events made before its Recorded was posted
  // Its output slots, and the readback holds its hooks took of them (S2), kept until its frame's release moves them to
  // the engine (kept_), or the commit or DiscardHold takes them.
  std::vector<OutputSlot> outputs;
  std::vector<Held> holds;
  std::shared_ptr<const FoldedRows> rows;  // of the surface it wrote, where its pass said them (outputs.h, RowCells)
  std::vector<std::byte> told;            // the words of its nodes for the position's source (graph::kToldPoint)
  FrameId frame = 0;
  bool noLoan = false;               // its frame was admitted without a loan
  bool frameReleased = false;        // no hook takes a hold from then: nothing would account it
  bool again = false;                // a segment asked for a retry or was rejected: the round makes the output again
};

namespace {
// The hashes and means of a surface's places, from the cells its writer left in this segment.
// Null: not known, so its picture is taken as changed everywhere.
std::shared_ptr<const FoldedRows> rowsOf(const graph::Instance& inst, std::uint32_t unit, std::uint32_t segment,
                                        const gpu::Recording& rec) {
  for (const graph::JudgedSegment& j : inst.units[unit].judged) {
    const graph::Work& w = inst.works[j.work];
    const auto* of = std::ranges::find_if(kRowCells, [&](const RowCells& c) { return w.fragment->judged[j.point].name == c.point; });
    if (j.segment != segment || of == std::end(kRowCells)) continue;
    const auto cells = rec.readback(j.readbacks.at(0));  // none where the layer has a reason; a hook may not throw
    if (cells.size() < row_cells_bytes(*of, w.width, w.height)) return nullptr;
    return std::make_shared<const FoldedRows>(fold_row_cells(*of, cells, w.width, w.height));
  }
  return nullptr;
}

// The words in this segment for who asked for the frame.
std::span<const std::byte> toldIn(const graph::Instance& inst, std::uint32_t unit, std::uint32_t segment, const gpu::Recording& rec) {
  for (const graph::JudgedSegment& j : inst.units[unit].judged)
    if (j.segment == segment && inst.works[j.work].fragment->judged[j.point].name == graph::kToldPoint) return rec.readback(j.readbacks.at(0));
  return {};
}

// A recording's event: held until its Recorded is posted, then posted (with a serial, once that submission is heard
// of). Decided and posted under the track's lock, which the Recorded's handoff holds too, so no event of a submission
// can overtake it.
template <class Track, class In>
void postAfterRecorded(Track& t, In& in, gpu::Serial serial, Event e) {
  std::lock_guard l(t.m);
  if (!t.recordedPosted) {
    t.held.emplace_back(serial, std::move(e));
    return;
  }
  in.postSerial(serial, std::move(e));
}
}  // namespace

namespace {
// How many shutter steps' views a member of a group holds at once: "<id>.views<N>" says it, any other holds one.
std::uint32_t viewsOf(std::string_view member) {
  constexpr std::string_view mark = ".views";
  const auto at = member.rfind(mark);
  std::uint32_t n = 0;
  if (at == member.npos) return 1;
  const char* end = member.data() + member.size();
  const auto [to, error] = std::from_chars(member.data() + at + mark.size(), end, n);
  return error == std::errc{} && to == end && n ? n : 1;
}

bool severalSteps(const graph::InstanceContext& c) {
  const auto* s = c.preset ? c.preset->table.settings.get() : nullptr;
  return s && s->shutter_steps > 1;
}
}  // namespace

// An attempt's picks, the same in each of its rounds. Of members that differ in how many steps' views they hold at once,
// the one with the most up to `limit`; of any others, and at one step, the first registered.
class Engine::ViewsChooser final : public graph::Chooser {
 public:
  explicit ViewsChooser(bool steps) : steps_(steps) {}
  std::uint32_t choose(std::string_view, std::string_view, std::span<const std::string> members) override {
    if (!steps_) return 0;
    std::uint32_t pick = 0, views = 0;
    for (std::uint32_t m = 0; m < members.size(); ++m) {
      const std::uint32_t v = viewsOf(members[m]);
      offered_.insert(v);
      // One above the limit only where none is at or below it, and then the lowest.
      if (!views || (views > limit ? v < views : v <= limit && v > views)) pick = m, views = v;
    }
    picked = std::max(picked, views);
    return pick;
  }
  void restart(std::uint32_t to) { limit = to, picked = 1; }
  // The most views a member has below the ones picked, 0 for none.
  std::uint32_t fewer() const {
    const auto at = offered_.lower_bound(picked);
    return at == offered_.begin() ? 0 : *std::prev(at);
  }

  static constexpr std::uint32_t kMost = ~0u;
  std::uint32_t limit = kMost, picked = 1;

 private:
  const bool steps_;
  std::set<std::uint32_t> offered_;
};

struct Engine::AttRt {
  JobId job = 0;
  std::uint32_t stream = 0, pos = 0;
  Where frame;                                 // it is made for: itself, but for one that makes products ahead of a frame
  std::vector<Key> makes;                      // ... these, in order, and no picture
  std::int32_t surface = -1;                   // of its stream's ring
  std::shared_ptr<const Described> described;  // its frame context, held from the attempt's start (S11)
  graph::InstanceContext ctx;
  std::unique_ptr<Resolver> resolver;
  std::unique_ptr<ViewsChooser> chooser;
  // Only while replacing what a unit publishes after a pass-open refusal. The old handles are dropped before
  // asking the derived budget again; an allocation Wait keeps the requests not served yet and the now-empty binding sites.
  struct Replacement {
    struct Failed {
      graph::ProductRequest request;
      std::vector<std::pair<std::uint32_t, std::uint32_t>> sites;
      std::uint32_t answer = 0;
    };
    std::shared_ptr<graph::Instance> instance;
    std::vector<Failed> failed;
  };
  std::unique_ptr<Replacement> replacement;
  std::vector<std::shared_ptr<const graph::Instance>> rounds;
  std::shared_ptr<const FixedCapacities> sizes;  // what the first round's instance was sized with
  std::map<std::pair<std::uint32_t, std::uint32_t>, std::shared_ptr<UnitTrack>> tracks;  // (round, unit)
  std::map<std::pair<std::uint32_t, std::uint32_t>, FrameId> frames;                    // (round, unit)
  std::set<FrameId> noLoan;  // of those, the ones admitted without a loan
};

// A job let go of (reapJob) leaves its JobRt, empty but for its lock and marks: a late effect can still name it.
struct Engine::JobRt {
  EngineJob job;
  bool ended = false;  // under eM_: every stream of it has finished
  std::uint32_t describing = 0;  // under eM_: pool tasks inside its source, which it must outlive
  std::size_t dropping = 0;      // under eM_: of it, what was taken out (Over) and is not destroyed yet
  std::uint32_t firstStream = 0;
  // By the core's stream index and the position: two streams of a job describe the same positions.
  std::map<std::pair<std::uint32_t, std::uint32_t>, std::shared_ptr<const Described>> described;
  // What each described position chose for its products, and which keys it put in wants_; both go with its description.
  struct Picks {
    struct Pick {
      bool keep = false;
      bool under = false;  // its nearest one above is stored: so is this one, as good as
      bool stored() const { return !keep || under; }
    };
    std::map<Key, Pick> keep;
    bool all = false;  // publish everything that fits the store, whatever was chosen
    Sized sized;
    std::uint32_t views = 0;  // of its last instance (Views::views)
    std::vector<Key> wants;
    std::vector<std::pair<Key, std::uint32_t>> ahead;  // of them, those of forms that are made ahead, and which product of the plan each is
    std::shared_ptr<const HashedKeys> names;  // ... by their hashes
    std::map<Key, std::string> forms;  // where its frames may host products: the form of each
    bool apart = false;                // a unit for each product: its frame does not fit with them in it
    std::optional<bool> hosts;         // it hosts all it may, seen before or not, or nothing; else as mayHost says
  };
  std::map<std::pair<std::uint32_t, std::uint32_t>, Picks> picks;
  bool ownSizes = false;  // under eM_: an earlier job's sizes kept a frame of it from being made, or from its views
  KeptAsks keptAsks;  // under eM_
  std::size_t asks = 0;  // under eM_: the most products that one of its positions can ask for
  // Under eM_, by the plan's hash: how many steps' views the composite holds at once in this shape of frame. It only
  // ever goes down.
  struct Views {
    std::uint32_t views = 0;
    bool timed = false;      // judged with the frame's measured times
    bool leave = false;      // memory was refused for good at them: the next instance needs less
    std::uint32_t era = 0;   // up as the choice begins anew (Beside::crowded): one made before that says nothing of this
  };
  std::map<std::uint64_t, Views> views;
  // Under eM_: the pool's processor time for each position that is not committed yet, and for a whole one, as the last few took
  // (0: none has been committed).
  struct Work {
    std::uint64_t described = 0, made = 0, ahead = 0;  // `made`: by its latest attempt; `ahead`: what makes products ahead of it
    AttemptId att = 0;
  };
  std::map<std::pair<std::uint32_t, std::uint32_t>, Work> working;
  std::uint64_t workNs = 0;
  // Under eM_, by the plan's hash: Event::enough of a shape of frame. Down at once, up only where some in a row ask for more,
  // since a frame too many costs memory that is made and freed, and one too few hardly anything.
  struct Enough {
    std::uint32_t told = 0, asked = 0, least = 0;
  };
  std::map<std::uint64_t, Enough> enough;
  // Under eM_: of late, how many frames were instantiated and how many attempts that make products ahead of them, and how long the
  // GPU takes for all of those.
  struct Packs {
    double frames = 0, packs = 0, ns = 0;
    double each() const { return packs / std::max(frames, 1.0); }  // to a frame
  } packs;
  // Under eM_, by the plan's hash: of the attempts that made products ahead of a shape of frame, how many there were and what the last
  // asks for; and whether such frames leave no room beside them for more: then nothing more is made ahead of them.
  struct Beside {
    std::uint32_t packs = 0;
    Asks last{};
    bool crowded = false;
  };
  std::map<std::uint64_t, Beside> beside;
  // The commit check's state, under the job's lock (S7): written by the scheduler's Guard and Stop effects.
  std::mutex lock;
  bool stopped = false;
  std::map<Core::PositionKey, AttemptId> current;
  std::set<AttemptId> cancelled;
  std::set<Core::PositionKey> committed;
  std::map<AttemptId, std::vector<std::byte>> told;  // under eM_: the words for its source, of attempts that are gone and not committed yet
};

struct Engine::StreamRt {
  JobId job = 0;
  std::uint32_t index = 0, local = 0;
  std::shared_ptr<Sink> sink;
  std::uint32_t given = 0;  // its thread's own: the frames the sink was given
  // Under eM_: the ring's surfaces that attempts of this stream gave to the consumer and that are not committed yet. What
  // comes back unused is released only if it is here: the ring may outlive the job and serve another by then.
  std::map<std::uint32_t, std::shared_ptr<const FoldedRows>> gave;  // ... and what its writer said of its rows: the attempt can go first
  // Under eM_: why a surface's frame was released without giving it. Its commit is refused with it.
  std::map<std::uint32_t, std::string> ungiven;
  std::mutex m;
  std::condition_variable cv;
  std::deque<Effect> q;
  bool stop = false;
  bool ended = false;  // under m: its job is let go of, so the thread returns once the queue is empty
  std::thread th;      // changed under eM_: joined once its job is let go of. The rest stays: the core's index names it
};

static std::uint64_t componentBytes(const gpu::ComponentDesc& c) {
  return c.kind == gpu::SlotKind::Texture ? gpu::textureBytes(c.texture) : c.bytes;
}
// What a product of these components charges the derived budget, as Core::productAccepted counts it.
static std::uint64_t productCharge(const std::vector<gpu::ComponentDesc>& components) {
  std::uint64_t total = 0;
  for (const gpu::ComponentDesc& c : components)
    total += (componentBytes(c) + 255) & ~std::uint64_t(255);
  return total;
}

// The resolver an attempt's instantiation asks (S3): the core decides publish or read by generation; the engine makes
// one gpu::Product per generation. A product the derived budget refused is never handed out (binding it is a counted
// error): answered Wait, the instantiation waits on its ticket and asks again (the product's retry presenting its
// lineage); answered Never, it fails by the layer's reason.
class Engine::Resolver final : public graph::Resolver {
  static bool sameLayout(const gpu::Product& p, const std::vector<std::uint32_t>& split,
                         const graph::ProductRequest& r) {
    if (p.components() != r.components.size() || split != r.split) return false;
    for (std::size_t i = 0; i < r.components.size(); ++i) {
      const gpu::ComponentDesc& a = p.component(i);
      const gpu::ComponentDesc& b = r.components[i];
      if (a.kind != b.kind || a.bytes != b.bytes) return false;
      if (a.kind == gpu::SlotKind::Texture && !(a.texture == b.texture)) return false;
    }
    return true;
  }

 public:
  Resolver(Engine& e, AttemptId att) : e_(e), att_(att) {}
  std::string refused;  // set when a product was refused; the instantiation then fails by it, or waits (below)
  ProductWalk walk;
  gpu::RoomTicket waitOn;
  std::set<Key> made;  // published by this instantiation: a second walk of it publishes the same generations
  bool chose = false;  // a product was kept by choice, not for want of room in the store
  bool denied = false;     // a product has a unit of its own though its form may lie in the frame's (Picks::hosts)
  bool published = false, untrusted = false;  // it publishes some; it reads one whose maker has no verdict yet
  std::shared_ptr<const HashedKeys> names;  // of the products that its position may share, so that the walk asks no lock for one
  Key key(const ir::Hash& h) const {
    if (names)
      if (const auto it = std::ranges::lower_bound(*names, h, {}, &HashedKeys::value_type::first); it != names->end() && it->first == h)
        return it->second;
    return e_.keyOf(h);
  }
  // Before the walk, under one taking of both locks: a frame reads a hundred products that others have made, and with a
  // pool's worth of walks each asking for them one by one the threads stood in line for the two locks.
  void readAhead(std::vector<Key> keys) {
    std::lock_guard l(e_.coreM_);
    std::lock_guard el(e_.eM_);
    // Of what is for later the last alone, as a walk has no use for those that it was made from: held, they could not make
    // room for the next (makeRoom).
    e_.leaveLast(keys);
    // One whose structures name what has gone is of use to nobody, and the walk that asks for it makes it again once
    // nobody holds it (ask).
    std::erase_if(keys, [&](Key k) {
      const auto c = e_.core_.claims().find(k);
      const auto p = c == e_.core_.claims().end() ? e_.products_.end() : e_.products_.find({k, c->second.gen});
      return p == e_.products_.end() || p->second.leaves || std::ranges::any_of(p->second.names, [](const auto& n) { return n.expired(); });
    });
    const std::vector<std::uint64_t> gens = e_.core_.readAhead(att_, walk, keys);
    for (std::size_t k = 0; k < keys.size(); ++k) {
      if (!gens[k]) continue;
      ahead_.emplace(keys[k], Ahead{gens[k], e_.products_.at({keys[k], gens[k]}), e_.core_.claims().at(keys[k]).state == ClaimState::Trusted || e_.core_.madeAhead(att_, keys[k])});
    }
  }
  // Ends the reading ahead: what no walk had a use for. Only what one did has been used, by which the store orders what
  // it gives up.
  std::vector<Key> leftOut() {
    std::vector<Key> out;
    if (ahead_.empty()) return out;
    const auto ahead = std::exchange(ahead_, {});
    std::lock_guard l(e_.eM_);
    for (const auto& [k, a] : ahead)
      if (!a.read) out.push_back(k);
      else if (const auto p = e_.products_.find({k, a.gen}); p != e_.products_.end()) p->second.used = ++e_.useClock_;
    return out;
  }
  void restart(Req epoch) {
    walk = {};
    walk.epoch = epoch;
    refused.clear();
    waitOn = {};
    chose = denied = published = untrusted = false;
  }
  graph::Resolution resolve(const graph::ProductRequest& r) override { return product(r, false); }
  graph::Resolution product(const graph::ProductRequest& r, bool renewing) {
    const Key k = key(r.key);
    if (const auto at = ahead_.find(k); at != ahead_.end() && !at->second.named(r)) {
      // Asked for with the rest below it is left for a new one, which nobody can do while it is read here.
      std::lock_guard l(e_.coreM_);
      e_.core_.leaveOut(att_, {k});
      ahead_.erase(at);
    } else if (at != ahead_.end() && !r.fresh && !renewing && !walk.waiting) {
      Ahead& a = at->second;
      a.read = true;
      if (a.stored.larger) {
        std::lock_guard l(e_.eM_);
        if (const auto p = e_.products_.find({k, a.gen}); p != e_.products_.end()) p->second.sizeNow(productCharge(r.components));
      }
      accept(k, {.answer = Resolved::Read, .gen = a.gen, .pin = true}, *a.stored.product);
      const graph::Resolution answer{graph::Answer::Read, a.stored.product, a.stored.split, true, a.trusted};
      untrusted |= !a.trusted;
      if (e_.productProbe_) e_.productProbe_->after(k, a.gen, answer, walk, waitOn);
      return answer;
    }
    // Room for it is made first: the finished attempts let go of what their instances pin, then the store of what nothing
    // does. A destroyed product's charge is back at once, so a round that still finds no room lost it to another thread's
    // ask, and evicts for what is short now. While another thread is destroying something, its end is waited for: it is
    // near, and the scheduler's answer to a full store would empty it.
    for (bool letGo = true, wait = false;; letGo = std::exchange(wait, false)) {
      Over over;
      std::uint64_t seen = 0;
      std::shared_ptr<gpu::Product> left;  // one held at another layout, left for a new generation
      {
        // The publisher and its readers see one atomic answer and handle.
        std::lock_guard l(e_.coreM_);
        std::lock_guard el(e_.eM_);
        const bool again = renewing || made.contains(k);
        if (!r.fresh && !walk.waiting && !e_.core_.attemptDead(att_)) {
          const auto c = e_.core_.claims().find(k);
          const bool standing = c != e_.core_.claims().end() && c->second.gen && c->second.state != ClaimState::Failed &&
                                c->second.state != ClaimState::Abandoned;
          const AttRt& a = *e_.atts_.at(att_);
          const gpu::Budget& store = e_.dev_.derivedBudget();
          const std::uint64_t limit = store.limit(), charge = productCharge(r.components);
          const bool fits = walk.held + charge <= limit;
          if (!standing && !again && !fits && !e_.choose(a, k, r).first) e_.leaveLarger(att_, walk.held + charge - limit, &walk.pins);
          if (!standing && !again && e_.keeps(a, k, r, fits)) {
            chose |= fits;
            e_.core_.keptOwn(att_, k);
            return {};
          }
          const std::uint64_t want = store.used() + charge;
          if (want > limit && !(standing && e_.products_.contains({k, c->second.gen}))) {
            if (letGo) over = e_.takeOver();
            if (!over.size()) {
              Room room = e_.makeRoom(want - limit, a.frame);
              over = std::move(room.out);
              wait = !over.size() && e_.dropping_;
              seen = e_.destroyed_;
              // Nothing to evict, and nothing in flight whose end could change that: a wait here might never end.
              const bool later = room.later && e_.inbox_->inFlight();
              if (!over.size() && !wait) e_.leaveLarger(att_, want - limit);
              if (!over.size() && !wait && !again && !later && e_.keeps(a, k, r, false)) {
                e_.core_.keptOwn(att_, k);
                return {};
              }
            }
          }
        }
        if (!over.size() && !wait)
          if (auto answer = ask(r, k, again, left)) return *std::move(answer);
      }
      // Destroyed outside both locks; the ask is then decided afresh. A reader that still holds the one left was woken and
      // lets it go; the wait for room, if any, ends by that return.
      if (over.size()) e_.destroy(std::move(over));
      // Only once this round has emptied the queue: otherwise what is left of it may be this thread's to destroy.
      if (wait && letGo) {
        std::unique_lock l(e_.eM_);
        e_.dropped_.wait(l, [&] { return e_.destroyed_ != seen; });
      }
    }
  }

 private:
  struct Ahead {
    std::uint64_t gen = 0;
    Stored stored{};
    bool trusted = false, read = false;
    bool named(const graph::ProductRequest& r) const {
      return std::ranges::equal(stored.names, r.names, [](const auto& a, const auto& b) { return a.lock() == b; });
    }
  };
  std::unordered_map<Key, Ahead> ahead_;
  void accept(Key k, const ProductStep& s, const gpu::Product& p) {
    std::vector<std::uint64_t> bytes;
    for (std::size_t i = 0; i < p.components(); ++i) bytes.push_back(componentBytes(p.component(i)));
    e_.core_.productAccepted(walk, k, s, bytes);
  }
  // Under both locks. None: a product held at another layout was left (`left`), and the ask is made again without it.
  std::optional<graph::Resolution> ask(const graph::ProductRequest& r, Key k, bool renewing,
                                       std::shared_ptr<gpu::Product>& left) {
    ProductOffer offer;
    offer.fresh = r.fresh;
    offer.renewing = renewing;
    const auto& claims = e_.core_.claims();
    if (const auto c = claims.find(k); c != claims.end()) {
      const auto it = e_.products_.find({k, c->second.gen});
      if (it != e_.products_.end()) {
        const bool named = std::ranges::equal(it->second.names, r.names, [](const auto& a, const auto& b) { return a.lock() == b; });
        const ClaimState at = c->second.state;
        it->second.sizeNow(productCharge(r.components));
        // It can still be read. So a retry does, which may have read it before, and a frame that is too large with its own.
        const AttRt& a = *e_.atts_.at(att_);
        const bool leaves = it->second.leaves && a.rounds.empty() && !e_.options_.publishAll && !e_.jobs_.at(a.job)->picks[{a.stream, a.pos}].all;
        if ((!named || leaves) && !renewing && at != ClaimState::Failed && at != ClaimState::Abandoned) {
          // What its structures name has been made again, so nobody can read it any more, or it leaves for a smaller one:
          // left for a new one, or where an attempt still holds it, made privately here.
          if (!e_.core_.evictProduct(k, c->second.gen)) {
            chose |= named;
            return graph::Resolution{};
          }
          left = std::move(e_.products_.extract(it).mapped().product);
          return std::nullopt;
        }
        offer.stored = c->second.gen;
        offer.sameLayout = named && sameLayout(*it->second.product, it->second.split, r);
      }
    }
    auto s = e_.core_.productAsk(att_, walk, k, offer);
    if (s.explain) refused = "product '" + r.label + "' of this generation was bound by a reader at another layout";
    if (s.reopened) {
      left = std::move(e_.products_.extract({k, s.reopened}).mapped().product);
      return std::nullopt;
    }
    if (s.acquire) {
      const auto lin = e_.productLineage_.find(k);
      if (e_.productProbe_) e_.productProbe_->before(k);
      auto p = e_.dev_.product(e_.dev_.derivedBudget(), r.components, r.label,
                               lin != e_.productLineage_.end() ? lin->second : gpu::Lineage{});
      if (p->state() == gpu::ProductState::Refused) {
        const auto why = p->refused();
        const auto ticket = why.ticket();
        s = e_.core_.productRefused(att_, walk, k, s, why.waits(), obstacle(ticket.obstacle()), ticket.bytes());
        if (s.takeTicket) waitOn = ticket;
        if (s.saveLineage) e_.productLineage_[k] = why.lineage();
        if (s.explain)
          refused = why.waits() ? "the derived budget has no room yet for product '" + r.label + "'"
                                : "the derived budget refused product '" + r.label + "': " + p->refusal();
      }
      if (!s.saveLineage) e_.productLineage_.erase(k);
      if (s.pin)
        e_.products_[{k, s.gen}] = {std::move(p), r.split, productCharge(r.components), 0, {r.names.begin(), r.names.end()}};
    }
    const auto reply = [&](graph::Resolution answer) {
      if (e_.productProbe_) e_.productProbe_->after(k, s.gen, answer, walk, waitOn);
      return answer;
    };
    if (!s.pin) return reply({});
    Stored& stored = e_.products_.at({k, s.gen});
    const auto& [p, split] = std::tie(stored.product, stored.split);
    stored.used = ++e_.useClock_;
    accept(k, s, *p);
    if (s.answer == Resolved::Publish) {
      made.insert(k);
      // Also where another position had begun it and no one asked whether to keep it: what lies under it goes by this.
      const AttRt& a = *e_.atts_.at(att_);
      e_.jobs_.at(a.job)->picks[{a.stream, a.pos}].keep[k].keep = false;
      const bool hosted = e_.mayHost(a, k);
      published = true;
      denied |= !hosted && e_.mayHost(a, k, true);
      return reply({graph::Answer::Publish, p, {}, !hosted});
    }
    const Claim& c = claims.at(k);
    // The last says only whether this frame's unit may write what the frame publishes (graph::Resolution::trusted).
    const bool trusted = c.gen == s.gen && (c.state == ClaimState::Trusted || e_.core_.madeAhead(att_, k));
    untrusted |= !trusted;
    return reply({graph::Answer::Read, p, split, true, trusted});
  }

  Engine& e_;
  AttemptId att_;
};

Engine::Over::Over() = default;
Engine::Over::~Over() = default;
Engine::Over::Over(Over&&) noexcept = default;
Engine::Over& Engine::Over::operator=(Over&&) noexcept = default;

// ---- Life ---------------------------------------------------------------------------------------------------------

namespace {
Config configFor(gpu::Device& d, const EngineOptions& o) {
  Config c = o.core;
  // The frame limit likewise: the core's cover, its pool fallback and its size check judge room against it, and a figure
  // above the device's would count room that is not there.
  if (!c.frameLimit || c.frameLimit > d.frameBudget().limit()) c.frameLimit = d.frameBudget().limit();
  // The resident limit is the device's, or a smaller share: never above it. The core's guard against a staged range
  // whose peak (the range and its staging) no limit can hold reads it, and the layer answers such a staging Wait, not
  // Never (the range's own allocation is the obstacle, and its owner can retire it), so a configured limit above the
  // device's would turn the guard off and leave the job waiting for ever.
  if (!c.residentLimit || c.residentLimit > d.residentBudget().limit()) c.residentLimit = d.residentBudget().limit();
  c.reportedBudget = d.facts().limits.memoryBudget;  // diagnostics, never used to decide room
  c.firstAlone = o.narrowStart;
  c.untold = o.narrowStart ? 4 : 0;  // a light frame's instance, which tells, takes less than the GPU has with these
  c.mastersAhead = o.mastersAhead;
  c.noLoanAdmission = true;  // Reservation::noLoan is honoured by this layer
  c.reclaimThread = d.options().reclaimThread;  // without one, the core asks for the reclaim step (gpu.h, "Release")
  if (!c.loadCeiling)
    if (const char* v = std::getenv("PALLADION_LOAD_CEILING"); v && *v) {
      const double x = std::strtod(v, nullptr);
      if (x > 0) c.loadCeiling = std::uint64_t(x * 100 + 0.5);
    }
  return c;
}
}  // namespace

// With an immediate transfer queue, Staged::commit() makes its own submission and flushUploads() may return only a mark,
// and the layer does not yet say which serial carried a copy; the core would keep its debt queued for a later carrier
// (S6). Until gpu.h exposes the copy's serial, the engine runs no job on such a device: every job fails by name at add(),
// before any effect runs (the core takes a position's ranges, and so commits its copies, before it instantiates).
namespace {
std::string immediateTransferRefusal(const gpu::Device& d) {
  if (d.options().transferQueue && d.facts().transferQueue)
    return "the device sends staged copies to its transfer queue at once, and the layer does not yet name the serial "
           "that carries a copy (S6's debt needs it)";
  return {};
}
}  // namespace

bool Engine::takePosted(Event& e) {
  std::lock_guard lock(inbox_->m);
  if (inbox_->q.empty()) return false;
  e = std::move(inbox_->q.front());
  inbox_->q.pop_front();
  return true;
}

void Engine::seedJob(EngineJob job, std::uint32_t pos, std::shared_ptr<const Described> d, HashedKeys wants) {
  auto rt = std::make_unique<JobRt>();
  rt->job = std::move(job);
  rt->described[{0, pos}] = std::move(d);
  JobRt::Picks& picks = rt->picks[{0, pos}];
  for (const auto& [hash, key] : wants) picks.wants.push_back(key);
  std::ranges::sort(wants);
  picks.names = std::make_shared<HashedKeys>(std::move(wants));
  jobs_[rt->job.spec.id] = std::move(rt);
}

std::uint32_t defaultPoolThreads(std::uint32_t cpus) { return cpus > 6 ? cpus - 3 : 3; }

std::uint32_t usableCpus() {
#if defined(__linux__)
  // hardware_concurrency counts the machine's, whatever the process is pinned to.
  if (cpu_set_t set; sched_getaffinity(0, sizeof set, &set) == 0) return std::uint32_t(CPU_COUNT(&set));
#endif
  return std::thread::hardware_concurrency();
}

std::uint32_t defaultWindow(std::uint32_t threads, std::size_t streams) {
#ifdef __APPLE__
  const std::uint32_t frames = 2 * threads;
#else
  const std::uint32_t frames = threads + 3;
#endif
  return std::max(4u, frames / std::uint32_t(std::max<std::size_t>(1, streams)));
}

// One builder of 2D coverage with a thread for each processor, for an edit's frame, whose tiles would otherwise be cut one
// after another while the pool's other threads have nothing to do. A second edit at the same moment does not wait for it: it
// draws with its thread's own, and so does a video. What a builder makes does not depend on its threads.
struct Engine::Wide {
  std::mutex m;
  std::unique_ptr<coverage2d::CpuExecutor> coverage;
  bool refused = false;  // the system had no threads for it

  std::unique_lock<std::mutex> lend(Class cls) {
    constexpr std::uint32_t kMost = 16;  // more of them wait for one another longer than they save
    std::unique_lock l(m, std::defer_lock);
    if (cls != Class::Edit || !l.try_lock()) return l;
    if (!coverage && !refused) try {
        coverage = std::make_unique<coverage2d::CpuExecutor>(int(std::min(usableCpus(), kMost)));
      } catch (const std::exception&) {
        refused = true;
      }
    if (!coverage) l.unlock();
    return l;
  }
};

Engine::Engine(gpu::Device& device, EngineOptions options) : Engine(device, std::move(options), nullptr) {}

Engine::Engine(gpu::Device& device, EngineOptions options, ProductProbe* probe)
    : productProbe_(probe),
      dev_(device),
      options_(std::move(options)),
      start_(std::chrono::steady_clock::now()),
      core_(configFor(device, options_)),
      inbox_(std::make_shared<Inbox>()),
      rng_(options_.shuffleSeed),
      residents_(std::make_shared<Residents>(device, core_.config().residentLimit, options_.stageResident)),
      capacities_(std::make_shared<Capacities>()),
      estimates_(core_.config().tq),
      wide_(std::make_unique<Wide>()) {
  inbox_->start = start_;
  if (probe) return;
  scheduler_ = std::thread([this] { schedulerLoop(); });
  // S5's edit reserve: master work is admitted on a child of the frame budget whose limit the core lowers and raises.
  if (core_.config().reserveForm != ReserveForm::None)
    masterBudget_ = dev_.frameBudget().child("loop.master", core_.config().frameLimit);
  poolSize_ = options_.poolThreads ? options_.poolThreads : defaultPoolThreads(usableCpus());
  for (std::uint32_t i = 0; i < poolSize_; ++i) pool_.emplace_back([this] { poolLoop(); });
  reaper_ = std::thread([this] { reapLoop(); });
  // The sampler: the load while a ceiling is set; a tick while a reserve lingers past its last edit job (its end is
  // judged on the events' time).
  const bool sampling = core_.config().loadCeiling && options_.loadSampleMs;
  const bool ticking = core_.config().reserveForm == ReserveForm::WhileLive && core_.config().reserveLingerNs;
  if (sampling || ticking) {
    const auto period = std::chrono::milliseconds(
        sampling ? options_.loadSampleMs
                 : std::max<std::uint64_t>(1, std::min<std::uint64_t>(1000, core_.config().reserveLingerNs / 4'000'000)));
    sampler_ = std::thread([this, sampling, ticking, period] {
      std::unique_lock l(sM_);
      while (!sStop_) {
        l.unlock();
        double avg[1] = {0};
        if (sampling && getloadavg(avg, 1) == 1) sampleLoad(avg[0]);
        if (ticking) {
          Event t;
          t.kind = Event::Kind::Tick;
          post(t);
        }
        l.lock();
        requireNonWorker("load sampler");
        sCv_.wait_for(l, period, [&] { return sStop_; });
      }
    });
  }
}

void Engine::sampleLoad(double oneMinute) {
  Event e;
  e.kind = Event::Kind::LoadSampled;
  e.value = oneMinute <= 0 ? 0 : std::uint64_t(oneMinute * 100 + 0.5);
  post(e);
}

Engine::~Engine() {
  requireNonWorker("engine teardown joins");
  {
    std::lock_guard l(sM_);
    sStop_ = true;
  }
  sCv_.notify_all();
  if (sampler_.joinable()) sampler_.join();
  {
    std::lock_guard l(inbox_->m);
    inbox_->closed = true;  // a callback that comes later is dropped
  }
  inbox_->cv.notify_all();
  if (scheduler_.joinable()) scheduler_.join();
  {
    std::lock_guard l(pM_);
    poolStop_ = true;
  }
  pCv_.notify_all();
  for (std::thread& t : pool_) t.join();
  // The job the reaper is letting go of is let go of whole; every other one goes with the engine.
  {
    std::lock_guard l(rM_);
    reapStop_ = true;
  }
  rCv_.notify_all();
  if (reaper_.joinable()) reaper_.join();
  std::vector<StreamRt*> ss;
  {
    std::lock_guard l(eM_);
    for (auto& s : streams_) ss.push_back(s.get());
  }
  for (StreamRt* s : ss) {
    {
      std::lock_guard l(s->m);
      s->stop = true;
    }
    s->cv.notify_all();
    if (s->th.joinable()) s->th.join();
  }
  // What the layer made for us goes before the device does (gpu.h, Device): recordings, frames, products, ranges. Moved
  // out first, so whatever their release calls back finds the engine's lock free.
  std::map<AttemptId, std::unique_ptr<AttRt>> atts;
  std::map<FrameId, std::shared_ptr<gpu::Frame>> frames;
  decltype(products_) products;
  std::deque<Over> over;
  {
    std::lock_guard l(eM_);
    over.swap(over_);  // the pool is joined
    atts.swap(atts_);
    frames.swap(frames_);
    products.swap(products_);
  }
  residents_->clear();
}

void Engine::add(EngineJob job) {
  if (const std::string why = job.spec.streams.empty() ? "the job has no stream" : immediateTransferRefusal(dev_);
      !why.empty()) {
    std::lock_guard l(eM_);
    refused_[job.spec.id] = why;  // never reaches the core: no effect of it runs
    return;
  }
  if (!job.spec.window) job.spec.window = defaultWindow(poolThreads(), job.spec.streams.size());
  if (options_.makeAhead && job.spec.cls == Class::Master && job.registry && job.registry->makes_ahead())
    for (std::uint32_t s = 0, frames = std::uint32_t(job.spec.streams.size()); s < frames; ++s)
      if (job.spec.streams[s].open || job.spec.streams[s].positions > 1) job.spec.streams.push_back({.makesFor = s});
  Event e;
  e.kind = Event::Kind::AddJob;
  {
    std::lock_guard l(eM_);
    auto rt = std::make_unique<JobRt>();
    rt->firstStream = std::uint32_t(streams_.size());
    for (std::uint32_t s = 0; s < job.spec.streams.size(); ++s) {
      auto st = std::make_unique<StreamRt>();
      st->job = job.spec.id;
      st->index = std::uint32_t(streams_.size());
      st->local = s;
      st->sink = s < job.sinks.size() ? job.sinks[s] : nullptr;
      job.spec.streams[s].ring = st->sink ? st->sink->ring() : 0;
      StreamRt* raw = st.get();
      if (st->sink)
        st->sink->onRelease([in = inbox_, idx = st->index](std::uint32_t i) {
          Event r;
          r.kind = Event::Kind::SurfaceReleased;
          r.stream = idx;
          r.value = i;
          in->post(r);
        });
      if (!job.spec.streams[s].makesFor) st->th = std::thread([this, raw] { streamLoop(raw); });  // the core asks nothing of one that makes
      streams_.push_back(std::move(st));
    }
    e.spec = job.spec;
    rt->job = std::move(job);
    accepted_.push_back(e.spec.id);
    if (e.spec.cls == Class::Edit) {
      std::lock_guard pl(pM_);
      ++edits_;
    }
    jobs_[e.spec.id] = std::move(rt);
    post(e);  // under the lock: the core numbers streams as it hears of jobs, and must number them as streams_ does
  }
}

void Engine::extend(JobId job, std::uint32_t stream, StreamMore more) {
  Event e;
  e.kind = Event::Kind::Extend;
  e.job = job;
  e.stream = stream;
  e.value = more.positions;
  e.flag = more.last;
  e.starts = std::move(more.starts);
  post(e);
}

void Engine::cancel(JobId job) {
  Event e;
  e.kind = Event::Kind::Cancel;
  e.job = job;
  post(e);
}

bool Engine::wait(JobId job, std::chrono::milliseconds bound) {
  requireNonWorker("Engine::wait");
  {
    std::lock_guard l(eM_);
    if (refused_.count(job)) return true;
  }
  std::unique_lock l(coreM_);
  return coreCv_.wait_for(l, bound, [&] { return core_.jobDone(job); });
}

bool Engine::settle(std::chrono::milliseconds bound) {
  requireNonWorker("Engine::settle");
  const auto until = std::chrono::steady_clock::now() + bound;
  // Two passes in a row: a step dispatched between one pass's reads is seen by the next.
  for (int quiet = 0;;) {
    bool done = true;
    {
      std::lock_guard l(eM_);
      done = accepted_.empty();  // each has ended, and is let go of
    }
    if (done) {
      std::lock_guard l(coreM_);
      done = core_.quiescent();
    }
    if (done) {
      std::lock_guard l(pM_);
      done = poolEmpty() && poolBusy_ == 0;
    }
    if (done) done = streamBusy_.load() == 0 && inbox_->callbacks.load() == 0 && inbox_->idle();
    quiet = done ? quiet + 1 : 0;
    if (quiet == 2) return true;
    if (quiet) continue;
    if (std::chrono::steady_clock::now() >= until) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
}

bool Engine::settle(JobId job, std::chrono::milliseconds bound) {
  requireNonWorker("Engine::settle");
  for (const auto until = std::chrono::steady_clock::now() + bound;;) {
    {
      std::lock_guard l(eM_);
      if (std::ranges::find(accepted_, job) == accepted_.end()) return true;
    }
    if (std::chrono::steady_clock::now() >= until) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
}

void Engine::fault(JobId job) {
  std::lock_guard l(eM_);
  faulted_.insert(job);
}

// What can't be made ahead is its frame's to make, and to say so of.
void Engine::faultOf(const Effect& e) {
  if (frameOf(e.stream, e.pos).frame) fault(e.job);
}

bool Engine::faulted(JobId job) const {
  std::lock_guard l(eM_);
  return faulted_.contains(job);
}

Failure Engine::failure(JobId job) {
  {
    std::lock_guard l(eM_);
    if (refused_.count(job)) return Failure::Instantiation;
  }
  std::lock_guard l(coreM_);
  return core_.failure(job);
}

std::string Engine::failureText(JobId job) {
  {
    std::lock_guard l(eM_);
    if (auto it = refused_.find(job); it != refused_.end()) return it->second;
  }
  std::lock_guard l(coreM_);
  return core_.failureText(job);
}

std::optional<Core::OthersWait> Engine::othersWait(JobId job) const {
  std::lock_guard l(coreM_);
  return core_.othersWait(job);
}

std::optional<std::uint32_t> Engine::failedAt(JobId job) {
  std::lock_guard l(coreM_);
  const auto at = core_.failedAt(job);
  return at && at->first == 0 ? std::optional(at->second) : std::nullopt;
}

void Engine::read(const std::function<void(const Core&)>& f) const {
  std::lock_guard l(coreM_);
  f(core_);
}

// Reclaimed.flag asks the core to try reclaim again rather than fall back or judge a Device wait.
// Count only non-speculative memory this call finished releasing on the scheduler thread. A rollback
// never published its bytes (counting it could keep a refuse/make/free cycle alive); pressure and
// deferredBytes only start a free. Earlier evictions and other threads' returns wake their own tickets.
bool Engine::reclaimFreed(const gpu::Reclaimed& r) {
  if (!r.allowed) {
    // The layer counts the incident. A scheduler on a frame path cannot give the core a valid answer.
    std::fputs("loop: scheduler reclaim refused on a frame-path thread\n", stderr);
    std::abort();
  }
  return r.freed() > 0;
}

// The growth seam: what a continuing unit asks its frame to grow by, judged on the graph (graph::growth, which counts
// the stream regions the frame lacks, too). The placement token's span opens here, at the dry run; today the core's
// order alone keeps it (one unit per frame, a retry round's placement after the previous round's), which the model
// checks ("placement"), so the engine counts a contention at the placement call rather than waiting.
std::uint64_t Engine::growthFor(const graph::Unit& unit, gpu::Frame& frame) { return graph::growth(unit, frame); }

// What a frame is charged by itself, its share of the queue's memory (gpu.h) included.
std::uint64_t Engine::chargeOf(const gpu::Reservation& r) const {
  const auto share = dev_.queueCharge(r);
  return dev_.frameCharge(r) + share[0] + share[1];
}
Engine::Asks Engine::asksOf(const graph::Instance& frame) const {
  Asks out;
  std::array<std::uint64_t, 2> most{};
  for (const graph::Unit& u : frame.units) {
    out.own += dev_.frameCharge(u.reservation);
    const auto share = dev_.queueCharge(u.reservation);
    for (int k = 0; k < 2; ++k) most[k] = std::max(most[k], share[k]);
  }
  out.shared = most[0] + most[1];
  return out;
}

bool Engine::fitsAFrame(const graph::Instance& frame, JobId job, std::uint32_t times) const {
  std::uint64_t room = 0;
  {
    std::lock_guard cl(coreM_);
    std::lock_guard l(eM_);
    const Config& c = core_.config();
    room = c.frameLimit;
    // A reserve held only while an edit is live gives the room back: a master's frame waits for it.
    if (c.reserveForm == ReserveForm::Standing && jobs_.at(job)->job.spec.cls == Class::Master)
      room -= std::min(room, c.reserveBytes);
  }
  const std::uint64_t most = dev_.facts().limits.maxSlotBytes;
  for (const graph::Unit& u : frame.units) {
    const gpu::Reservation& r = u.reservation;
    // Each part is one chunk: its size is the charge of a reservation of that part alone.
    for (const std::uint64_t part : {r.scratch, r.stream, r.readback, r.textures, r.queueScratch, r.queueTextures})
      if (most && dev_.frameCharge({.scratch = part, .surfaces = {}}) > most) return false;
  }
  const Asks asks = asksOf(frame);  // more of its kind use one memory of the queue's
  return asks.own * times + asks.shared <= room;
}

bool Engine::fitsNow(const graph::Instance& frame, JobId job) const {
  return asksOf(frame).whole() <= dev_.frameBudget().bound() && fitsAFrame(frame, job);
}

bool Engine::fitsLater(const graph::Instance& frame, JobId job, const Resolver& r) const {
  return r.untrusted && r.published && options_.hostProducts && !fitsNow(frame, job);
}

// The units of a frame run one after another, so they use one chunk of the queue's memory: each asks for the largest share, so
// that whichever is admitted first brings the chunk that the others join (Reservation::beside). `carried`: the frames of a
// retry's earlier round, by its units, whose shares stay as they were admitted.
graph::Instantiated Engine::sharingOne(graph::Instantiated made, const std::vector<std::shared_ptr<gpu::Frame>>& carried) {
  if (!made.instance) return made;
  std::array<std::uint64_t, 2> most{};
  for (const graph::Unit& u : made.instance->units) {
    std::array<std::uint64_t, 2> has{u.reservation.queueScratch, u.reservation.queueTextures};
    if (u.continues) {
      const gpu::Frame* f = *u.continues < carried.size() ? carried[*u.continues].get() : nullptr;
      for (int k = 0; k < 2; ++k) has[k] = f ? f->queued()[k].bytes : 0;
    }
    for (int k = 0; k < 2; ++k) most[k] = std::max(most[k], has[k]);
  }
  for (graph::Unit& u : made.instance->units) {
    if (u.continues) continue;
    if (u.reservation.queueScratch) u.reservation.queueScratch = most[0];
    if (u.reservation.queueTextures) u.reservation.queueTextures = most[1];
  }
  return made;
}

graph::Instantiated Engine::instantiate(const Effect& e, const graph::InstanceContext& ctx, Resolver& r) {
  r.restart(e.req);
  graph::Instantiated made = sharingOne(graph::instantiate(ctx));
  if (!made.instance || r.walk.error || !r.denied || fitsNow(*made.instance, e.job)) return made;
  made = {};  // its handles go before the next walk asks
  {
    std::lock_guard l(eM_);
    jobs_.at(e.job)->picks[{e.stream, e.pos}].hosts = true;
  }
  r.restart(e.req);
  return sharingOne(graph::instantiate(ctx));
}

// One runs, one is ready behind it, and while the next is made the GPU runs more. Until both times of a frame are known, one
// ready frame is taken to be enough.
Engine::AtOnce Engine::enoughFrames(std::uint64_t gpuNs, const JobRt& job) {
  const std::uint32_t most = job.job.spec.begun ? job.job.spec.begun : ~0u;
  // The core counts what makes products ahead with the frames (Core::enoughBefore), and a pack is a small part of a frame's
  // work: with as many of them as so many frames have.
  const auto with = [&](std::uint32_t frames) { return AtOnce{frames, std::uint32_t(std::ceil(frames * job.packs.each()))}; };
  if (!gpuNs || !job.workNs) return with(std::min(2u, most));
  gpuNs += std::uint64_t(job.packs.ns / std::max(job.packs.frames, 1.0));
  // What the pool's time for a frame leaves out: its admission, its turn at the scheduler, one that takes longer than most.
  constexpr std::uint64_t kSpareNs = 2'000'000;
  return with(std::uint32_t(std::min<std::uint64_t>(most, 1 + (kSpareNs + job.workNs + gpuNs - 1) / gpuNs)));
}

void Engine::worked(const Effect& e, std::uint64_t ns) {
  std::lock_guard l(eM_);
  const auto j = jobs_.find(e.job);
  const auto a = atts_.find(e.att);
  if (j == jobs_.end() || (a == atts_.end() && e.kind != Effect::Kind::Describe)) return;
  if (a != atts_.end() && !a->second->makes.empty()) {
    const std::pair of{std::get<1>(a->second->frame), std::get<2>(a->second->frame)};
    if (j->second->described.contains(of)) j->second->working[of].ahead += ns;  // or its frame is committed by now
    return;
  }
  JobRt::Work& w = j->second->working[a == atts_.end() ? std::pair{e.stream, e.pos} : std::pair{a->second->stream, a->second->pos}];
  if (a == atts_.end()) {
    w.described += ns;
  } else {
    if (std::exchange(w.att, e.att) != e.att) w.made = 0;
    w.made += ns;
  }
}

namespace {
// How many of the job's positions can be described at once.
std::uint64_t framesAtOnce(const JobSpec& spec) {
  std::uint64_t n = 0;
  for (const StreamSpec& s : spec.streams) n += s.open ? spec.window : std::min(s.positions, spec.window);
  return n;
}
}  // namespace

bool Engine::fitsItsFrames(const Asks& need, std::uint64_t gpuNs, JobId job, const Asks* ahead) const {
  std::lock_guard cl(coreM_);
  std::lock_guard l(eM_);
  const Config& c = core_.config();
  const JobRt& of = *jobs_.at(job);
  const JobSpec& spec = of.job.spec;
  std::uint64_t room = c.frameLimit;
  if (spec.cls == Class::Master) room -= c.reserveForm == ReserveForm::Standing ? std::min(room, c.reserveBytes) : 0;
  else if (c.reserveForm != ReserveForm::None && c.reserveBytes) room = std::min(room, c.reserveBytes);
  const AtOnce all = enoughFrames(gpuNs, of);
  const std::uint64_t n = std::min<std::uint64_t>(framesAtOnce(spec), all.frames);
  // What makes products ahead of them has what they leave: they are drawn as they would be without it.
  std::uint64_t shared = need.shared;  // what the queue's work uses in turn, once for all of them
  if (ahead) room = std::min(room, dev_.frameBudget().bound()), room -= std::min(room, std::min<std::uint64_t>(all.packs, n) * ahead->own), shared = std::max(shared, ahead->shared);
  return !n || (shared <= room && need.own <= (room - shared) / n);
}

graph::Instantiated Engine::makeWithViews(const Effect& e, const graph::InstanceContext& ctx, Resolver& resolver,
                                          const Described& desc, std::uint64_t estimate, Chosen& chosen) {
  chosen = {};
  if (!severalSteps(ctx)) return instantiate(e, ctx, resolver);
  ViewsChooser* chooser = nullptr;
  JobRt::Views at;  // the shape's, or the last member tried that needs less than the ones before it
  std::uint64_t least = 0;  // what this frame needs with that member
  std::uint64_t shape = 0;
  bool worked = false;  // whether the pool's time for a frame is known
  {
    std::lock_guard l(estM_);
    shape = planHash(desc.plan);
  }
  {
    std::lock_guard l(eM_);
    worked = jobs_.at(e.job)->workNs != 0;
    const AttRt& a = *atts_.at(e.att);
    chooser = a.chooser.get();
    const auto& views = jobs_.at(e.job)->views;
    if (const auto it = views.find(shape); it != views.end()) at = it->second;
  }
  const JobRt::Views was = at;
  const auto make = [&](std::uint32_t limit) {
    chooser->restart(limit);
    return instantiate(e, ctx, resolver);
  };
  if (e.lastAsk) {
    graph::Instantiated made = make(1);
    std::lock_guard l(eM_);
    JobRt& j = *jobs_.at(e.job);
    std::uint32_t& used = j.picks[{e.stream, e.pos}].views;
    if (const auto it = j.views.find(shape); it != j.views.end() && used > 1 && used == it->second.views)
      it->second.leave = true;
    used = 1;
    return made;
  }
  const bool leave = at.leave;
  const std::uint32_t before = at.views;
  const bool timedBefore = at.timed;
  bool timed = false;
  graph::Instantiated made = make(before ? before : ViewsChooser::kMost);
  const std::uint32_t most = chooser->picked;
  // A walk that failed, or was refused a product, says nothing of what a frame needs: its answer stands.
  // Nor does one that will fit once what it reads is trusted.
  while (made.instance && !resolver.walk.error && !fitsLater(*made.instance, e.job, resolver)) {
    Asks need = asksOf(*made.instance);
    std::uint64_t readback = 0, ns = 0;
    timed = worked;
    for (std::uint32_t u = 0; u < made.instance->units.size(); ++u) {
      const gpu::Reservation& r = made.instance->units[u].reservation;
      readback += r.readback;
      const Estimates::Key key = estimateKey(desc.plan, *made.instance, u);
      std::lock_guard l(estM_);
      timed &= estimate || estimates_.seen(key);
      ns += estimate ? estimate : estimates_.get(key);
    }
    if (readback) need.own += dev_.frameCharge({.readback = readback, .surfaces = {}});  // its finished frame's hold, until the sink has it
    const bool first = !at.views, same = chooser->picked == before;
    // A step down frees memory: a member that needs no less than the one being left is passed over. The one being left is
    // measured in this frame too, since frames of one shape differ in what they need.
    if (first || same || need.whole() < least || options_.core.mutation == Mutation::ViewsByNumber) {
      at.views = chooser->picked;
      least = need.whole();
      if (!(same && leave) && fitsAFrame(*made.instance, e.job) &&
          ((same && (timedBefore || !timed)) || fitsItsFrames(need, timed ? ns : 0, e.job))) break;
    }
    const std::uint32_t fewer = chooser->fewer();
    if (!fewer && chooser->picked == at.views) break;
    made = {};  // its handles go before the next walk asks
    made = make(fewer ? fewer : at.views);  // when none fits, the one that needs the least
    if (!fewer) break;
  }
  if (!made.instance || resolver.walk.error || fitsLater(*made.instance, e.job, resolver)) return made;
  at.timed = timed || timedBefore;
  at.leave = false;
  std::lock_guard l(eM_);
  JobRt& j = *jobs_.at(e.job);
  std::uint32_t& used = j.picks[{e.stream, e.pos}].views;
  JobRt::Views& kept = j.views[shape];
  if (chooser->picked < most)
    chosen.undo = [&j, &kept, was, where = std::pair{e.stream, e.pos}, usedBefore = used, now = at.views] {
      if (const auto it = j.picks.find(where); it != j.picks.end()) it->second.views = usedBefore;  // or it is committed by now
      if (kept.views == now && kept.era == was.era) kept = was;  // or another position has left these since
    };
  used = chooser->picked;
  // Another position of this shape may have left these views meanwhile, found that they are to be left, or timed them.
  if (at.era != kept.era) return made;
  if (at.views == kept.views) {
    kept.timed |= at.timed;
    kept.leave &= !leave;
  } else if (!kept.views || at.views < kept.views) {
    kept = at;
  }
  return made;
}

std::size_t Engine::learnedShapes() {
  std::lock_guard l(estM_);
  return estimates_.size();
}

Engine::RecordTimes Engine::recordTimes() const {
  std::lock_guard pl(placeM_);
  return recordTimes_;
}

std::shared_ptr<ResidentStore> Engine::residents() const { return residents_; }

void Engine::letGoResidents() {
  Event e;
  e.kind = Event::Kind::LetGoIdle;
  post(e);
}

Engine::Holding Engine::holding() {
  std::lock_guard l(eM_);
  Holding h;
  h.attempts = atts_.size();
  h.products = products_.size();
  h.passedLooked = passedLooked_;
  h.frames = frames_.size();
  for (const auto& [id, j] : jobs_) h.described += j->described.size();
  for (const auto& [id, a] : atts_)
    for (const auto& [ru, t] : a->tracks) {
      std::lock_guard tl(t->m);
      h.holds += t->holds.size();
    }
  for (const auto& [id, k] : kept_) h.holds += k->count;
  h.discarded = discardedHolds_.load();
  h.jobs = accepted_.size();
  for (const auto& s : streams_) h.streamThreads += s->th.joinable();
  return h;
}

namespace {
// The plan's product a bytes sink reads: the one in the form of its layout (Sink::bytesLayout) that an Output root names,
// or the ids of the ids root. A frame can ask for several at once (S16), one a layout. None, with why, when no root or more
// than one is that.
std::optional<std::uint32_t> bytesProduct(const graph::Plan& p, BytesLayout layout, std::string* why) {
  const bool ids = layout == BytesLayout::Ids;
  const std::string form = ids ? "" : layout == BytesLayout::Nv12 ? kNv12Form : kRgba8Form;
  std::vector<std::uint32_t> named;
  std::string forms;
  for (const graph::Root& r : p.roots) {
    if (r.kind != (ids ? graph::RootKind::Ids : graph::RootKind::Output)) continue;
    const auto product = ids ? p.nodes[r.node].ids : p.nodes[r.node].main;
    if (!product) continue;
    const std::string& f = p.products[*product].form;
    if (ids || f == form) named.push_back(*product);
    forms += (forms.empty() ? "" : ", ") + f;
  }
  if (named.size() == 1) return named.front();
  *why = ids ? "the sink reads which entity each pixel is of, and the plan has " + std::string(named.empty() ? "no ids" : "several nodes' ids")
             : "the sink reads its output's bytes in form '" + form + "', and the plan's outputs are " +
                   (forms.empty() ? "none" : "in " + forms);
  return std::nullopt;
}
}  // namespace

// The production rule: the slot, in the unit, of the Readback product the sink reads (bytesProduct; the output
// kinds write their bytes there, S16). A slot written nowhere in the unit (a retry that carries it) has no segment and takes no hold.
std::vector<Engine::OutputSlot> Engine::outputSlots(const Described* d, BytesLayout layout, const graph::Unit& u,
                                                    AttemptId att, std::uint32_t round) const {
  std::vector<std::uint32_t> slots;
  if (options_.outputSlots) {
    slots = options_.outputSlots(att, round, u);
  } else if (d && d->plan) {
    std::string why;
    const std::optional<std::uint32_t> read = bytesProduct(*d->plan, layout, &why);
    for (std::uint32_t s = 0; s < u.slots.size() && s < u.graph.slots.size(); ++s) {
      const graph::SlotSite& site = u.slots[s];
      const gpu::SlotDecl& decl = u.graph.slots[s];
      if (site.role == graph::SlotSite::Role::Product && !site.shadow && site.index == read &&
          decl.kind == gpu::SlotKind::Bytes && decl.memory == gpu::Memory::Readback)
        slots.push_back(options_.heldSlotOf ? options_.heldSlotOf(u, s) : s);
    }
  }
  std::vector<OutputSlot> out;
  std::vector<std::uint32_t> written;
  for (std::uint32_t s : slots)
    if (s < u.slots.size() && u.slots[s].last_segment >= 0) {
      out.push_back({std::uint32_t(u.slots[s].last_segment), s, u.slots[s].node});
      written.push_back(s);
    }
  if (options_.onOutputSlots && !written.empty()) options_.onOutputSlots(att, round, written);
  return out;
}

std::uint64_t Engine::chargeOf(const std::vector<Held>& holds) {
  std::set<std::uint64_t> chunks;
  std::uint64_t b = 0;
  for (const Held& h : holds)
    if (chunks.insert(h.hold->chunk()).second) b += h.hold->chunkCharge();
  return b;
}

void Engine::keepHolds(AttemptId att, AttRt& a, std::optional<FrameId> frame) {
  std::map<FrameId, std::shared_ptr<Kept>> made;
  for (auto& [ru, t] : a.tracks) {
    std::lock_guard l(t->m);
    if ((frame && t->frame != *frame) || t->holds.empty()) continue;
    auto& k = made[t->frame];
    if (!k) k = std::make_shared<Kept>();
    k->job = a.job;
    k->frame = t->frame;
    for (Held& h : t->holds) k->holds.push_back(std::move(h));
    t->holds.clear();
  }
  for (auto& [id, k] : made) {
    k->count = k->holds.size();
    k->charge = chargeOf(k->holds);
    kept_.emplace(att, std::move(k));
  }
}

// The words for the position's source, of the latest round that has some.
std::vector<std::byte> Engine::takeTold(AttRt& a) {
  std::vector<std::byte> out;
  for (auto& [ru, track] : a.tracks) {
    std::lock_guard l(track->m);
    if (!track->told.empty()) out = std::move(track->told);
  }
  return out;
}

namespace {
const char* stateName(gpu::SurfaceState s) {
  switch (s) {
    case gpu::SurfaceState::Free: return "free";
    case gpu::SurfaceState::Held: return "held by a frame and not written";
    case gpu::SurfaceState::Bound: return "bound and not finished";
    case gpu::SurfaceState::Finished: return "finished by a segment that did not end well";
    case gpu::SurfaceState::ConsumerHeld: return "the consumer's already";
  }
  return "in no known state";
}
}  // namespace

// The output's surface goes to its consumer as its frame is released, which would free it: past here a commit finds it
// the consumer's, and an attempt that never commits gets it back by ReturnSurface. Only the last instance that writes
// the surface may give it, and only when none of that unit's segments asked for the output again, since the layer calls a
// frame that overflowed good. A round that is retried writes it again, in a later instance or in the same frame.
void Engine::giveSurfaces(AttRt& a, FrameId frame) {
  if (a.surface < 0) return;
  StreamRt& st = *streams_[a.stream];
  const std::uint32_t index = std::uint32_t(a.surface);
  if (st.gave.contains(index)) return;
  for (const auto& s : a.ctx.surfaces) {
    UnitTrack* writer = nullptr;
    std::string why;
    for (std::uint32_t r = std::uint32_t(a.rounds.size()); r-- > 0 && !writer && why.empty();)
      for (std::uint32_t u = 0; u < a.rounds[r]->units.size() && !writer && why.empty(); ++u) {
        const auto& bound = a.rounds[r]->units[u].reservation.surfaces;
        if (std::find(bound.begin(), bound.end(), s) == bound.end()) continue;
        const auto named = [&] { return "unit " + std::to_string(u) + " of round " + std::to_string(r); };
        const auto t = a.tracks.find({r, u});
        if (t == a.tracks.end()) {
          why = named() + " writes it again and is not recorded yet";
          continue;
        }
        std::lock_guard l(t->second->m);
        if (t->second->frame != frame) return;  // that frame's release gives it
        if (t->second->again) why = "a segment of " + named() + " asked for the output again";
        else writer = t->second.get();
      }
    if (!writer && why.empty()) why = "no unit of its attempt writes it";
    // Refused by the layer unless this frame finished it and completed.
    if (writer && !s->give()) why = std::string("the layer refused to give it, ") + stateName(s->state());
    if (!why.empty()) {
      st.ungiven[index] = std::move(why);
      continue;
    }
    std::lock_guard l(writer->m);
    st.gave.emplace(index, writer->rows);
    st.ungiven.erase(index);
  }
}

Engine::KeptSet Engine::takeHolds(AttemptId att) {
  std::lock_guard l(eM_);
  if (auto a = atts_.find(att); a != atts_.end()) keepHolds(att, *a->second);
  KeptSet out;
  for (auto [it, end] = kept_.equal_range(att); it != end; ++it)
    if (!it->second->taken) {
      it->second->taken = true;
      out.push_back(it->second);
    }
  return out;
}

void Engine::dropHolds(AttemptId att, KeptSet kept) {
  bool ended = false;  // its job has: the reaper may have waited for these holds
  for (auto& k : kept) {
    while (!k->holds.empty()) {
      k->holds.pop_back();
      if (onHoldDropped_) onHoldDropped_(att, k->holds.size());
    }
    // Its frame's release may be announcing its charge now: whichever of the two comes second finds the other's mark.
    std::lock_guard l(eM_);
    ended |= jobs_.at(k->job)->ended;
    for (auto [it, end] = kept_.equal_range(att); it != end; ++it)
      if (it->second == k) {
        kept_.erase(it);
        break;
      }
    if (!k->announced) continue;
    Event r;
    r.kind = Event::Kind::HoldReleased;
    r.att = att;
    r.frame = k->frame;
    r.value = k->charge;
    post(r);
  }
  if (ended) reapDue();
}

Core::Turn Engine::frameOf(std::uint32_t stream, std::uint32_t pos) const {
  std::lock_guard l(coreM_);
  return core_.turnOf(stream, pos);
}

std::string Engine::placeOf(JobId job, std::uint32_t stream, std::uint32_t pos) const {
  std::string name;
  const Core::Turn of = frameOf(stream, pos);
  pos = of.pos;
  {
    std::lock_guard l(eM_);
    if (const auto j = jobs_.find(job); j != jobs_.end())
      if (const auto d = j->second->described.find({of.stream, pos}); d != j->second->described.end()) name = d->second->name;
  }
  return "position " + std::to_string(pos) + (name.empty() ? "" : " (" + name + ")");
}

void Engine::failThrown(AttemptId att, const std::string& text) {
  if (dead(att)) return;
  Effect at;
  {
    std::lock_guard l(eM_);
    const auto it = atts_.find(att);
    if (it == atts_.end()) return;
    at.job = it->second->job, at.stream = it->second->stream, at.pos = it->second->pos;
  }
  const std::string why = placeOf(at.job, at.stream, at.pos) + ": " + text;
  if (!frameOf(at.stream, at.pos).frame) {  // the core leaves what it was to make to who reads it, and the job goes on
    Event x;
    x.kind = Event::Kind::Fail;
    x.att = att;
    x.value = std::uint64_t(Failure::Instantiation);
    x.text = why;
    return post(x);
  }
  fault(at.job);
  failJob(at.job, Failure::Instantiation, why, &at);
}

void Engine::failJob(JobId job, Failure f, const std::string& text, const Effect* at) {
  JobRt* j = nullptr;
  {
    std::lock_guard l(eM_);
    if (auto it = jobs_.find(job); it != jobs_.end()) j = it->second.get();
  }
  if (j) {
    std::lock_guard jl(j->lock);  // no later commit check of the job passes (S7); the job's lock before the engine's
    j->stopped = true;
  }
  Event x;
  x.kind = Event::Kind::Fail;
  x.job = job;
  x.value = std::uint64_t(f);
  x.text = text;
  if (at) x.flag = true, x.stream = at->stream, x.pos = at->pos;
  post(x);
}

std::uint64_t Engine::now() const { return inbox_->now(); }

void Engine::post(Event e) { inbox_->post(std::move(e)); }
void Engine::slowThreads(std::chrono::microseconds post, std::chrono::microseconds letGo, std::chrono::microseconds room) {
  inbox_->roomTakesUs = room.count();
  inbox_->postTakesUs = post.count(), inbox_->letGoTakesUs = letGo.count();
}

// ---- Threads --------------------------------------------------------------------------------------------------------

// The frame's charge read again on the scheduler thread, after what can charge it without a growth (a record whose
// placement lands past its kind's part, a hold topping up a lent readback chunk) or with one: the core accounts from
// what the layer charged (Frame::reserved()), never from the admission's forecast.
// S6's estimate key (the dispatcher's ruling on point 2): the plan, the unit and the unit's raster extent, the largest
// width x height among its works; a unit with no raster (units-only work) takes the sum of its pass sites' counts
// along their axes instead. A shape not yet seen starts from tq (N3 gives no estimate totals yet); content variation
// within a shape is the learned statistic's (Estimates).
Estimates::Key Engine::estimateKey(const std::shared_ptr<const graph::Plan>& plan, const graph::Instance& inst,
                                   std::uint32_t unit) {
  const graph::Unit& u = inst.units[unit];
  std::uint64_t extent = 0;
  for (std::uint32_t w : u.works)
    if (w < inst.works.size()) extent = std::max<std::uint64_t>(extent, std::uint64_t(inst.works[w].width) * inst.works[w].height);
  if (!extent)
    for (const graph::PassSite& p : u.passes) extent += p.count;
  // Not its index: that is the frame's in one instance of the plan and a producer's in the next.
  std::uint64_t makes = 0;  // the frame's unit, publishing nothing
  if (!u.products.empty()) {
    std::vector<std::uint32_t> of = u.products;
    of.push_back(std::uint32_t(u.kind));
    const ir::Hash h = ir::blake3({reinterpret_cast<const std::uint8_t*>(of.data()), of.size() * sizeof of[0]});
    std::memcpy(&makes, &h, sizeof makes);
  }
  std::lock_guard l(estM_);
  return Estimates::Key{planHash(plan), makes, extent};
}

std::uint64_t Engine::planHash(const std::shared_ptr<const graph::Plan>& plan) {
  // Memoised by address while the plan the address names is alive (a freed plan's address may name another).
  if (!planHash_.count(plan.get()))  // a new plan: the entries of plans gone are dropped (each holds its allocation)
    for (auto it = planHash_.begin(); it != planHash_.end();) it = it->second.first.expired() ? planHash_.erase(it) : std::next(it);
  auto& [owner, hash] = planHash_[plan.get()];
  if (owner.lock() != plan) {
    const ir::Hash h = plan->hash();
    hash = 0;
    std::memcpy(&hash, &h, std::min(sizeof hash, sizeof h));
    owner = plan;
  }
  return hash;
}

// S6's estimates learn from each submission's final completion (the scheduler thread, in order of completion).
void Engine::learnTiming(const Event& e) {
  if (e.kind != Event::Kind::SerialFinal) return;
  std::lock_guard l(estM_);
  auto it = timing_.find(e.serial);
  if (it == timing_.end()) return;
  if (e.outcome == Outcome::Completed)
    estimates_.complete(it->second.units, it->second.submitNs, options_.tookNs ? it->second.submitNs + options_.tookNs : e.ns);
  timing_.erase(it);
}

void Engine::learnFits(const Event& e) {
  const bool overflowed = e.kind == Event::Kind::SegmentDone && e.retry;
  if (!options_.hostProducts ||
      !(overflowed || (e.kind == Event::Kind::RecordingDone && e.outcome == Outcome::Completed && !e.retry)))
    return;
  std::lock_guard l(eM_);
  const auto at = atts_.find(e.att);
  if (at == atts_.end() || e.round >= at->second->rounds.size()) return;
  const AttRt& a = *at->second;
  const graph::Instance& inst = *a.rounds[e.round];
  const graph::Unit& u = inst.units.at(e.unit);
  const auto learn = [&](std::uint32_t q) {
    Fits& f = fits_[a.described->plan->products[q].form];
    if (overflowed) f = {.inARow = 0, .overflowed = true};
    else ++f.inARow;
  };
  std::ranges::for_each(u.products, learn);
  // What a frame keeps is made in the same unit at the same guess: a master that stores nothing teaches it to an edit. Not
  // by its overflows. They come with every new size of a moving shot, and what comes next is made at that size.
  if (overflowed || u.kind != graph::Unit::Kind::Frame) return;
  for (std::uint32_t q = 0; q < inst.answers.size(); ++q)
    if (const graph::ProductAnswer& p = inst.answers[q]; p.asked && p.answer == graph::Answer::Keep && !p.elided) learn(q);
}

void Engine::learnSettled(const Event& e) {
  if (!dev_.options().shareMemory) return;
  const bool again = e.kind == Event::Kind::SegmentDone && e.retry;
  if (!again && !(e.kind == Event::Kind::RecordingDone && e.outcome == Outcome::Completed && !e.retry && e.round == 0)) return;
  std::shared_ptr<const Described> of;
  {
    std::lock_guard l(eM_);
    const auto at = atts_.find(e.att);
    if (at == atts_.end() || e.round >= at->second->rounds.size()) return;
    if (at->second->rounds[e.round]->units.at(e.unit).kind != graph::Unit::Kind::Frame) return;
    of = at->second->described;
  }
  Shape shape = shapeOf(*of);
  std::lock_guard l(eM_);
  if (settled_.size() >= kShapes && !settled_.count(shape)) settled_.clear();
  settled_[std::move(shape)] = !again;
}

Engine::Shape Engine::shapeOf(const Described& d) {
  Shape out{d.sizedAs, {}};
  for (const auto& p : d.plan->products) out.second.insert(p.form);
  return out;
}

// What it says of a size its verdict has taught already (Capacities::needed).
void Engine::learnLarger(const Event& e) {
  if (e.kind != Event::Kind::RecordingDone || e.outcome != Outcome::Completed) return;
  std::vector<graph::ProductAnswer> larger;
  {
    std::lock_guard l(eM_);
    const auto at = atts_.find(e.att);
    if (at == atts_.end() || e.round >= at->second->rounds.size()) return;
    const auto track = at->second->tracks.find({e.round, e.unit});
    if (track == at->second->tracks.end()) return;
    std::lock_guard tl(track->second->m);
    for (const graph::SegmentOutcome& s : track->second->out)
      for (const graph::Verdict::Smaller& x : s.verdict.smaller) larger.push_back(at->second->rounds[e.round]->answers[x.product]);
  }
  if (larger.empty()) return;
  std::lock_guard cl(coreM_);
  std::lock_guard l(eM_);
  for (const graph::ProductAnswer& x : larger) {
    const auto key = keys_.find(x.key);
    if (key == keys_.end()) continue;
    for (auto p = products_.lower_bound({key->second, 0}); p != products_.end() && p->first.first == key->second; ++p)
      if (p->second.product == x.product) p->second.larger = true;
  }
}

bool Engine::mayHost(const AttRt& a, Key key, bool permitted) const {
  if (!options_.hostProducts) return false;
  // A retry keeps what its unit hosted: it is all to be made again, the sizes are known now, and units of their own would
  // take room beside the frame it holds.
  if (!a.rounds.empty()) {
    const graph::Instance& before = *a.rounds.back();
    for (const graph::Unit& u : before.units)
      if (u.kind == graph::Unit::Kind::Frame &&
          std::ranges::any_of(u.products, [&](std::uint32_t q) { return keys_.at(before.answers[q].key) == key; }))
        return true;
  }
  const JobRt& j = *jobs_.at(a.job);
  const auto picks = j.picks.find({a.stream, a.pos});
  if (picks == j.picks.end() || !picks->second.hosts.value_or(!picks->second.apart)) return false;
  if (!a.makes.empty()) return true;  // all of it in one unit, with one pack of scratch
  const auto form = picks->second.forms.find(key);
  if (form == picks->second.forms.end()) return false;
  const auto of_many = [&](const std::string& id) {
    const graph::Form* made = j.job.registry ? j.job.registry->form(id) : nullptr;
    return made && made->together;
  };
  if (permitted || picks->second.hosts) return true;
  const bool together = of_many(form->second), edit = j.job.spec.cls == Class::Edit;
  if (!edit && !together) return false;
  const auto f = fits_.find(form->second);
  // Not seen yet. Its parts one by one would each take scratch to learn what one retry does. And in an edit's frame that
  // needs any such parts, a product that reads them would send them all to units of their own by having one.
  if (f == fits_.end()) return together || (edit && std::ranges::any_of(picks->second.forms, [&](const auto& p) { return of_many(p.second); }));
  return f->second.inARow >= (f->second.overflowed ? kFitsAfterOverflow : 1);
}

void Engine::readCharge(Event& e) {
  switch (e.kind) {
    case Event::Kind::Recorded:
    case Event::Kind::GrowAnswer:
    case Event::Kind::GrowDone:
    case Event::Kind::SegmentDone:
    case Event::Kind::RecordingDone: break;
    default: return;
  }
  std::shared_ptr<gpu::Frame> f;
  {
    std::lock_guard l(eM_);
    auto at = atts_.find(e.att);
    if (at == atts_.end()) return;
    auto fi = at->second->frames.find({e.round, e.unit});
    if (fi == at->second->frames.end()) return;
    auto it = frames_.find(fi->second);
    if (it == frames_.end()) return;
    f = it->second;
    e.frame = fi->second;
  }
  e.reserved = f->reserved();
}

void Engine::schedulerLoop() {
  Inbox& in = *inbox_;
  for (;;) {
    Event e;
    bool drained = false;
    {
      std::unique_lock l(in.m);
      requireNonWorker("scheduler inbox");
      const auto comes = [&] { return in.closed || !in.q.empty(); };
      if (!dueNs_) in.cv.wait(l, comes);
      else in.cv.wait_until(l, start_ + std::chrono::nanoseconds(dueNs_), comes);
      if (in.closed) return;
      if (in.q.empty()) {
        e.kind = Event::Kind::Tick;
        e.ns = std::max(in.now(), dueNs_);
      } else {
        e = std::move(in.q.front());
        in.q.pop_front();
      }
      drained = in.q.empty();
      ++in.stepping;
    }
    readCharge(e);
    learnTiming(e);
    if (e.fault) fault(e.job);
    learnFits(e);
    learnSettled(e);
    learnLarger(e);
    std::vector<Effect> out;
    bool jobOver = false, editDone = false, guard = false, held = false;
    {
      std::lock_guard l(coreM_);
      const bool was = core_.loadPaused();
      const std::size_t open = core_.openJobs();
      core_.step(e, out);
      jobOver = core_.openJobs() < open;
      dueNs_ = core_.dueNs();
      held = core_.loadPaused();
      guard = held != was;
      if (jobOver && e.kind == Event::Kind::Finished) {  // an edit is over by no other event: nothing is made ahead of one
        std::lock_guard el(eM_);
        const JobId job = streams_[e.stream]->job;
        editDone = jobs_.at(job)->job.spec.cls == Class::Edit;
      }
    }
    if (guard && options_.onLoadGuard) options_.onLoadGuard(held, double(e.value) / 100);
    if (editDone) editEnded();
    if (jobOver) coreCv_.notify_all();  // wait()'s
    for (Effect& f : out) dispatch(std::move(f));
    if (++steps_ % 64 == 0 || drained) reclaim();
    std::lock_guard l(in.m);
    --in.stepping;
  }
}

void Engine::dispatch(Effect e) {
  switch (e.lane) {
    case Lane::Scheduler: execSched(e); return;
    case Lane::Pool: {
      bool first = e.kind == Effect::Kind::Submit;
      if (!first) {
        std::lock_guard l(eM_);
        const auto att = atts_.find(e.att);
        const auto job = jobs_.find(e.job || att == atts_.end() ? e.job : att->second->job);
        first = job != jobs_.end() && job->second->job.spec.cls == Class::Edit;
        if (att != atts_.end()) e.stream = att->second->stream, e.pos = att->second->pos;  // not every effect names them
      }
      {
        std::lock_guard l(pM_);
        // Its attempt does the work itself from here, or waits for the thread that is at it.
        if (e.kind == Effect::Kind::Instantiate)
          std::erase_if(ahead_, [&](const Ahead& a) { return a.stream == e.stream && a.pos == e.pos; });
        std::deque<Effect>& q = pq_[first ? 0 : 1];
        const auto at = e.kind == Effect::Kind::Submit ? q.end() : std::ranges::find_if(q, [&](const Effect& o) {
          return o.kind != Effect::Kind::Submit && o.stream == e.stream && o.pos > e.pos;
        });
        q.insert(at, std::move(e));
      }
      pCv_.notify_one();
      return;
    }
    case Lane::Stream: {
      StreamRt* s = nullptr;
      {
        std::lock_guard l(eM_);
        if (e.stream < streams_.size()) s = streams_[e.stream].get();
      }
      if (!s) return;
      {
        std::lock_guard l(s->m);
        if (s->ended) return;  // only a DiscardHold can come this late, and nothing of the job is held (reapJob)
        s->q.push_back(std::move(e));
        ++streamBusy_;  // queued or running: counted until it has run
      }
      s->cv.notify_one();
      return;
    }
  }
}

bool Engine::keptForEdits() const { return poolSize_ > 1 && (edits_ || std::chrono::steady_clock::now() < keptUntil_); }
bool Engine::masterMayRun() const { return masters_ + keptForEdits() < poolSize_; }
bool Engine::mayLayOut() const { return !ahead_.empty() && pq_[1].empty() && masters_ + keptForEdits() + 1 < poolSize_; }

void Engine::dropAhead(JobId job) {
  std::lock_guard l(pM_);
  std::erase_if(ahead_, [&](const Ahead& a) { return a.job == job; });
}

void Engine::editEnded() {
  {
    std::lock_guard l(pM_);
    if (--edits_) return;
    keptUntil_ = std::chrono::steady_clock::now() + std::chrono::nanoseconds(core_.config().reserveLingerNs);
  }
  pCv_.notify_all();  // a thread kept until now waits for the linger's end
}

// This thread's time on a processor. What it waits for (a lock, memory being made) more frames would only lengthen.
static std::uint64_t threadNs() {
  timespec t{};
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
  return std::uint64_t(t.tv_sec) * 1'000'000'000 + std::uint64_t(t.tv_nsec);
}

void Engine::poolLoop() {
  for (;;) {
    Effect e;
    Over over;
    std::optional<Ahead> ahead;
    bool master = false;
    {
      std::unique_lock l(pM_);
      requireNonWorker("pool queue");
      while (!poolStop_ && pq_[0].empty() && over_.empty() && (pq_[1].empty() || !masterMayRun()) && !mayLayOut()) {
        if ((pq_[1].empty() && (ahead_.empty() || masters_ + 1 >= poolSize_)) || edits_) pCv_.wait(l);
        else pCv_.wait_until(l, keptUntil_);  // no event marks the linger's end
      }
      if (poolStop_) return;
      if (over_.size() > (pq_[0].empty() ? 0 : poolSize_)) {
        over = std::move(over_.front());
        over_.pop_front();
      } else if (pq_[0].empty() && pq_[1].empty()) {
        ahead = ahead_.front();
        ahead_.pop_front();
        master = true;
        ++masters_;
      } else {
        master = pq_[0].empty();
        masters_ += master;
        std::deque<Effect>& q = pq_[master];
        std::size_t i = 0;
        if (options_.shuffleSeed) {
          rng_ = rng_ * 6364136223846793005ull + 1442695040888963407ull;  // a schedule test's order, from its seed
          i = std::size_t((rng_ >> 33) % q.size());
        }
        e = std::move(q[i]);
        q.erase(q.begin() + std::ptrdiff_t(i));
      }
      ++poolBusy_;
    }
    if (over.size()) {
      PoolTaskScope scope;
      destroy(std::move(over));
    } else if (ahead) {
      PoolTaskScope scope;
      layOut(*ahead);
    } else {
      const std::uint64_t from = threadNs();
      execPool(e);
      if (e.kind != Effect::Kind::Submit) worked(e, threadNs() - from);
    }
    std::lock_guard l(pM_);
    --poolBusy_;
    masters_ -= master;
  }
}

void Engine::streamLoop(StreamRt* s) {
  for (;;) {
    Effect e;
    {
      std::unique_lock l(s->m);
      requireNonWorker("stream queue");
      s->cv.wait(l, [&] { return s->stop || s->ended || !s->q.empty(); });
      if (s->stop || s->q.empty()) return;
      e = std::move(s->q.front());
      s->q.pop_front();
    }
    execStream(*s, e);
    --streamBusy_;
  }
}

bool Engine::stopped(JobId job) {
  JobRt* j = nullptr;
  {
    std::lock_guard l(eM_);
    if (auto it = jobs_.find(job); it != jobs_.end()) j = it->second.get();
  }
  if (!j) return true;
  std::lock_guard l(j->lock);
  return j->stopped;
}

bool Engine::dead(AttemptId att) const {
  std::lock_guard l(coreM_);
  return core_.attemptDead(att);
}

Key Engine::keyOf(const ir::Hash& h) { return keysOf({&h, 1}).front(); }

std::vector<Key> Engine::keysOf(std::span<const ir::Hash> hashes) {
  std::vector<Key> out;
  out.reserve(hashes.size());
  std::lock_guard l(eM_);
  for (const ir::Hash& h : hashes) out.push_back(keys_.try_emplace(h, Key(keys_.size() + 1)).first->second);
  return out;
}

std::pair<bool, bool> Engine::choose(const AttRt& a, Key key, const graph::ProductRequest& r) {
  const Where& at = a.frame;
  JobRt& j = *jobs_.at(a.job);
  const JobRt::Picks& picks = j.picks[{a.stream, a.pos}];
  if (options_.publishAll || picks.all || r.offset_read || std::ranges::binary_search(a.makes, key)) return {false, false};
  if (const auto pick = picks.keep.find(key); pick != picks.keep.end()) return {pick->second.keep, pick->second.under};
  const StreamSpec& s = j.job.spec.streams[a.stream - j.firstStream];
  if (j.job.spec.cls != Class::Master && s.positions <= 1 && !s.open) return {false, false};
  const auto before = keptAt_.find(key);
  const bool again = before != keptAt_.end() && before->second->at != at;
  const auto [first, last] = wants_.equal_range(key);
  const auto own = std::find_if(first, last, [&](const auto& w) { return w.second.at == at; });
  const Key over = own != last ? own->second.over : 0;
  // Whoever wants it finds the one above it, which was asked for before it. Not where it was last kept under another
  // one, or under none: then what is above it changes, as when an edit moves the camera, and it is found again itself.
  const auto above = picks.keep.find(over);
  bool under = over && above != picks.keep.end() && above->second.stored() && (!again || before->second->over == over) &&
               std::all_of(first, last, [&](const auto& w) { return w.second.over == over; });
  // What is for later is found by what is made from it next, under which the one here above it does not lie.
  const bool later = own != last && own->second.chain;
  if (later) {
    const auto [from, to] = wants_.equal_range(over);
    under = under && std::any_of(from, to, [&](const auto& w) { return w.second.at == at && w.second.chain == own->second.chain; });
  }
  return {under || (!again && !later && std::all_of(first, last, [&](const auto& w) { return w.second.at == at; })), under};
}

bool Engine::keeps(const AttRt& a, Key key, const graph::ProductRequest& r, bool fits) {
  if (options_.publishAll) return false;
  const Where& at = a.frame;
  JobRt& j = *jobs_.at(a.job);
  JobRt::Picks& picks = j.picks[{a.stream, a.pos}];
  const auto pick = picks.keep.find(key);
  const auto before = keptAt_.find(key);
  if (before != keptAt_.end() && before->second->at != at && pick == picks.keep.end()) {
    const auto& [job, stream, pos] = before->second->at;
    ++(jobs_.at(job)->described.contains({stream, pos}) ? j.keptAsks.live : j.keptAsks.gone);
  }
  auto [keep, under] = choose(a, key, r);
  if (!fits) keep = true, under = pick != picks.keep.end() && pick->second.under;
  picks.keep[key] = {keep, under};
  if (keep) {
    const auto [first, last] = wants_.equal_range(key);
    const auto own = std::find_if(first, last, [&](const auto& w) { return w.second.at == at; });
    if (before != keptAt_.end()) keptBefore_.erase(before->second);
    keptAt_[key] = keptBefore_.insert(keptBefore_.end(), KeptBefore{key, at, own != last ? own->second.over : 0});
    trimKept();
  }
  return keep;
}

void Engine::mayAsk(JobRt& j, std::size_t products) {
  const std::size_t frames = framesAtOnce(j.job.spec);
  windowAsks_ += frames * products, windowAsks_ -= frames * j.asks;
  j.asks = products;
}

void Engine::trimKept() {
  while (keptBefore_.size() > std::max(kKeptBefore, 2 * windowAsks_)) {
    keptAt_.erase(keptBefore_.front().key);
    keptBefore_.pop_front();
  }
}

void Engine::dropWants(JobRt& j, const Where& at) {
  const auto it = j.picks.find({std::get<1>(at), std::get<2>(at)});
  if (it == j.picks.end()) return;
  for (const Key key : it->second.wants)
    for (auto [w, last] = wants_.equal_range(key); w != last; ++w)
      if (w->second.at == at) {
        wants_.erase(w);
        break;
      }
  j.picks.erase(it);
}

Engine::KeptAsks Engine::keptAsks(JobId job) const {
  std::lock_guard l(eM_);
  const auto it = jobs_.find(job);
  return it == jobs_.end() ? KeptAsks{} : it->second->keptAsks;
}

namespace {
// A key that a position's instance can ask the store for: one of its plan's shared products, with its form and the nearest
// of the others that every path from it to a root goes through (an index into the same list; none: ~0).
struct SharedKey {
  ir::Hash key;
  std::string form;
  std::uint32_t product = 0;  // of the plan
  std::uint32_t over = ~0u;
  std::uint32_t chain = ~0u, before = 0;  // of a form that is for later (Want's)
};
std::vector<SharedKey> sharedKeys(const Described& d, const graph::ResolvedPreset* preset, const ir::Hash& epoch, const graph::RegistrySnapshot* registry) {
  std::vector<SharedKey> out;
  if (!d.graph || !d.canonical || !d.plan || !preset) return out;
  const std::uint64_t limit = preset->tuning("slot_bytes_limit").value_or(0);
  const std::uint32_t nodes = std::uint32_t(d.plan->nodes.size());
  constexpr std::uint32_t kNone = ~0u, kUnread = ~1u;
  std::vector<std::uint32_t> shared(nodes, kNone), over(nodes, kUnread);  // by node: its product here; a node, or kNone
  for (const graph::PlanProduct& p : d.plan->products)
    if (p.storage == graph::Storage::Shared && p.node < d.canonical->graph_node.size()) {
      shared[p.node] = std::uint32_t(out.size());
      out.push_back({graph::product_key(d.graph->nodes()[d.canonical->graph_node[p.node]].hash, p.port, preset->key, epoch,
                                        graph::stored_layout(p.form, limit)), p.form, std::uint32_t(&p - d.plan->products.data())});
    }
  for (std::uint32_t n = 0; n < nodes; ++n) {
    const graph::Form* form = shared[n] != kNone && registry ? registry->form(out[shared[n]].form) : nullptr;
    if (!form || !form->for_later) continue;
    SharedKey& own = out[shared[n]];
    own.chain = shared[n];
    for (const auto& port : d.plan->nodes[n].wiring)
      for (const graph::ShapeInput& in : port)
        if (in.from == graph::InputShape::From::Node && shared[in.node] != kNone && out[shared[in.node]].form == own.form)
          own.chain = out[shared[in.node]].chain, own.before = out[shared[in.node]].before + 1;
  }
  if (out.size() < 2) return out;
  for (const graph::PlanProduct& p : d.plan->products)
    if (p.root) over[p.node] = kNone;
  // Every reader comes after what it reads. The first above both of two is found on the way up from each, which goes to
  // later nodes only.
  const auto meet = [&](std::uint32_t a, std::uint32_t b) {
    while (a != b && a != kNone && b != kNone) (a < b ? a : b) = over[std::min(a, b)];
    return a == b ? a : kNone;
  };
  for (std::uint32_t r = nodes; r-- > 0;) {
    const std::uint32_t through = shared[r] != kNone ? r : over[r];
    for (const auto& port : d.plan->nodes[r].wiring)
      for (const graph::ShapeInput& in : port)
        if (in.from == graph::InputShape::From::Node || (in.from == graph::InputShape::From::OtherFrame && in.present))
          over[in.node] = over[in.node] == kUnread ? through : meet(over[in.node], through);
  }
  for (std::uint32_t n = 0; n < nodes; ++n)
    if (shared[n] != kNone && over[n] < nodes) out[shared[n]].over = shared[over[n]];
  return out;
}

// What these products are made from, by the same list, one of these included: an earlier frame's maker may be making that one.
std::vector<std::uint32_t> read_by(const graph::Plan& plan, std::span<const SharedKey> shared, std::span<const std::uint32_t> made) {
  std::vector<std::uint32_t> open;
  for (const std::uint32_t k : made) open.push_back(plan.products[shared[k].product].node);
  std::vector<std::uint8_t> seen(plan.nodes.size(), 0), read(plan.nodes.size(), 0);
  while (!open.empty()) {
    const std::uint32_t n = open.back();
    open.pop_back();
    if (std::exchange(seen[n], 1)) continue;
    for (const auto& port : plan.nodes[n].wiring)
      for (const graph::ShapeInput& in : port)
        if (in.from == graph::InputShape::From::Node || (in.from == graph::InputShape::From::OtherFrame && in.present)) open.push_back(in.node), read[in.node] = 1;
  }
  std::vector<std::uint32_t> out;
  for (std::uint32_t k = 0; k < shared.size(); ++k)
    if (read[plan.products[shared[k].product].node]) out.push_back(k);
  return out;
}
}  // namespace

Engine::Standing Engine::standing(const Described& d, const graph::ResolvedPreset& preset, const graph::RegistrySnapshot& registry, const ir::Hash& epoch) const {
  const auto shared = sharedKeys(d, d.preset ? d.preset.get() : &preset, epoch, &registry);
  std::map<std::uint32_t, std::uint32_t> come;  // of each chain
  Standing out;
  std::lock_guard core(coreM_);
  std::lock_guard l(eM_);
  for (const SharedKey& k : shared) {
    if (k.chain == ~0u) continue;
    const auto [it, fresh] = come.try_emplace(k.chain, 0u);
    std::uint32_t& far = it->second;
    if (fresh) {
      const auto ever = ever_.find(shared[k.chain].key);
      const std::uint32_t asked = ever == ever_.end() ? 0 : ever->second;
      out.ever = come.size() == 1 ? asked : std::min(out.ever, asked);
    }
    const auto key = keys_.find(k.key);
    if (key == keys_.end()) continue;
    for (auto p = products_.lower_bound({key->second, 0}); p != products_.end() && p->first.first == key->second; ++p)
      if (core_.trusted(p->first.first, p->first.second)) far = std::max(far, k.before + 1);
  }
  out.now = come.empty() ? 0 : ~0u;
  for (const auto& [chain, far] : come) out.now = std::min(out.now, far);
  return out;
}

// Drop an instance after its final trust check (commit reads the job's description, not the instance)
// or when its attempt is gone, a passed product generation (a reader holds it through its instance),
// and the description of a committed position (its attempts hold their own).
// Its cost follows what ended and the attempts alive, not what is stored nor what the core remembers.
void Engine::reclaim() {
  bool ended = false;  // a job the reaper has not let go of
  Over over;
  {
    // Both locks, in the resolver's order: a product enters the store under them, so none here is newer than its claim.
    std::lock_guard cl(coreM_);
    std::lock_guard l(eM_);
    over = takeGone();
    // Only the generations that passed since the last step: a store may hold thousands that stand, and this runs at every
    // step. None enters the store once it passed (Resolver::ask adds what the core's answer names, under both locks), and
    // some of these have left it already, or never were in it.
    for (const auto& which : core_.takePassed()) {
      ++passedLooked_;
      const auto it = products_.find(which);
      if (it == products_.end()) continue;
      over.products.push_back(std::move(it->second.product));
      ++dropping_;
      products_.erase(it);
    }
    for (const JobId id : accepted_) {
      JobRt& j = *jobs_.at(id);
      if (!j.ended && core_.jobDone(id)) j.ended = true, mayAsk(j, 0), trimKept();
      ended |= j.ended;
      if (j.ended) continue;  // what it has left is the reaper's
      for (std::uint32_t local = 0; local < j.job.spec.streams.size(); ++local) {
        const std::uint32_t stream = j.firstStream + local, committed = core_.committed(id, local);
        if (j.job.spec.streams[local].makesFor) {  // done in any order
          // The core may not have been told of the job yet.
          const std::uint32_t passed = core_.positions(id, local) ? core_.head(stream).pos : 0;
          j.picks.erase(j.picks.lower_bound({stream, 0}), j.picks.lower_bound({stream, passed}));
          continue;
        }
        const auto first = j.described.lower_bound({stream, 0}), last = j.described.lower_bound({stream, committed});
        for (auto it = first; it != last; ++it) {
          dropWants(j, {id, stream, it->first.second});
          if (const auto w = j.working.extract(it->first)) {
            const std::uint64_t ns = w.mapped().described + w.mapped().made + w.mapped().ahead;
            j.workNs = j.workNs ? (3 * j.workNs + ns) / 4 : ns;
          }
          over.described.emplace_back(id, std::move(it->second));
          ++dropping_, ++j.dropping;
        }
        j.described.erase(first, last);
      }
    }
    if (over.size() && !pool_.empty()) {  // under eM_, so what is counted there is in the queue or on a thread
      std::lock_guard pl(pM_);
      over_.push_back(std::exchange(over, {}));
      pCv_.notify_one();
    }
  }
  if (over.size()) destroy(std::move(over));  // a test's engine without threads
  if (ended) reapDue();
}

Engine::Over Engine::takeGone() {
  Over over;
  for (auto it = atts_.begin(); it != atts_.end();) {
    const AttemptId id = it->first;
    if (core_.needsInstance(id)) {
      ++it;
      continue;
    }
    // Its frame's release may still be to come (another thread's eviction, between the core's step and its effects). What
    // that release would take from here is taken now: the output's holds, and the surface, which it would free ungiven.
    AttRt& a = *it->second;
    if (!core_.attemptDead(id) && core_.phase(id) >= Phase::Eligible)
      for (const auto& [ru, frame] : a.frames)
        if (frames_.contains(frame)) giveSurfaces(a, frame);
    keepHolds(id, a);
    if (!core_.attemptDead(id))
      if (auto told = takeTold(a); !told.empty()) jobs_.at(a.job)->told.insert_or_assign(id, std::move(told));
    ++dropping_, ++jobs_.at(a.job)->dropping;
    over.attempts.push_back(std::move(it->second));
    it = atts_.erase(it);
    admitLineage_.erase(admitLineage_.lower_bound({id, 0, 0}), admitLineage_.lower_bound({id + 1, 0, 0}));
  }
  return over;
}

Engine::Over Engine::takeOver() {
  Over over = takeGone();
  std::lock_guard l(pM_);
  for (Over& o : over_) {
    std::ranges::move(o.attempts, std::back_inserter(over.attempts));
    std::ranges::move(o.products, std::back_inserter(over.products));
    std::ranges::move(o.described, std::back_inserter(over.described));
  }
  over_.clear();
  return over;
}

void Engine::destroy(Over over) {
  const std::size_t n = over.size();
  std::vector<JobId> jobs;  // one entry a thing that was a job's
  for (const auto& a : over.attempts) jobs.push_back(a->job);
  for (const auto& [job, d] : over.described) jobs.push_back(job);
  over = {};
  bool ended = false;
  {
    std::lock_guard l(eM_);
    for (const JobId id : jobs) {
      JobRt& j = *jobs_.at(id);
      --j.dropping;
      ended |= j.ended && !j.dropping;
    }
    dropping_ -= n;
    ++destroyed_;
  }
  dropped_.notify_all();
  if (ended) reapDue();
}

void Engine::settleOver() {
  Over over;
  {
    std::lock_guard cl(coreM_);
    std::lock_guard l(eM_);
    over = takeOver();
  }
  if (over.size()) destroy(std::move(over));
  std::unique_lock l(eM_);
  dropped_.wait(l, [&] { return !dropping_; });
}

void Engine::reapDue() {
  {
    std::lock_guard l(rM_);
    reapDue_ = true;
  }
  rCv_.notify_one();
}

void Engine::reapLoop() {
  for (;;) {
    bool room = false;
    {
      std::unique_lock l(rM_);
      rCv_.wait(l, [&] { return reapStop_ || reapDue_ || roomDue_; });
      if (reapStop_) return;
      reapDue_ = false;
      room = std::exchange(roomDue_, false);
    }
    std::vector<JobId> ended;
    {
      std::lock_guard l(eM_);
      for (JobId id : accepted_)
        if (jobs_.at(id)->ended) ended.push_back(id);
    }
    for (JobId id : ended) reapJob(id);
    if (room) makeRoomAhead();
  }
}

// What a job can still wait for once its streams have finished: an attempt of it (whose context points into the job,
// InstanceContext::preset), an output's holds not yet dropped, and a description still running. Whatever takes the last
// of these away calls reapDue after it. An attempt the core killed before the engine made it finds no description and makes nothing.
void Engine::reapJob(JobId job) {
  EngineJob gone;
  decltype(JobRt::described) described;
  std::vector<StreamRt*> streams;
  JobRt* j = nullptr;
  {
    std::lock_guard l(eM_);
    j = jobs_.at(job).get();
  }
  {
    std::lock_guard jl(j->lock);  // the job's lock before the engine's
    std::lock_guard l(eM_);
    if (j->dropping || j->describing) return;
    for (const auto& [id, a] : atts_)
      if (a->job == job) return;
    for (const auto& [id, k] : kept_)
      if (k->job == job) return;
    for (std::uint32_t s = 0; s < j->job.spec.streams.size(); ++s) streams.push_back(streams_[j->firstStream + s].get());
    std::swap(gone, j->job);
    while (!j->picks.empty()) dropWants(*j, {job, j->picks.begin()->first.first, j->picks.begin()->first.second});
    described.swap(j->described);
    j->current.clear();
    j->cancelled.clear();
    j->committed.clear();
  }
  if (const Failure how = failure(job); how == Failure::Impossible || how == Failure::OthersHold || how == Failure::Instantiation) capacities_->forget(job);
  for (StreamRt* s : streams) {
    {
      std::lock_guard l(s->m);
      s->ended = true;
    }
    s->cv.notify_one();
    std::thread th;
    {
      std::lock_guard l(eM_);
      th.swap(s->th);
    }
    if (th.joinable()) th.join();  // what it had queued has run
    std::lock_guard l(eM_);
    s->sink.reset();  // `gone` has it still
  }
  described.clear();  // destroyed here, under no lock
  gone = {};
  std::lock_guard l(eM_);
  std::erase(accepted_, job);
}

void Engine::leaveLast(std::vector<Key>& keys) const {
  const auto later = [&](Key k) {
    const auto w = wants_.find(k);
    return w == wants_.end() || !w->second.chain ? nullptr : &w->second;
  };
  std::map<Key, std::uint32_t> come;  // how far each chain has
  for (const Key k : keys)
    if (const Want* w = later(k)) {
      const auto c = core_.claims().find(k);
      if (c == core_.claims().end() || c->second.state != ClaimState::Trusted || !products_.contains({k, c->second.gen})) continue;
      std::uint32_t& far = come[w->chain];
      far = std::max(far, w->before);
    }
  if (!come.empty()) std::erase_if(keys, [&](Key k) {
    const Want* w = later(k);
    const auto far = w ? come.find(w->chain) : come.end();
    return far != come.end() && w->before < far->second;
  });
}

Engine::Room Engine::makeRoom(std::uint64_t bytes, const Where& at, bool ahead) {
  std::vector<std::tuple<std::uint32_t, bool, std::uint64_t, std::pair<Key, std::uint64_t>>> order;  // how much wanted, not larger than it has to be, last used, which
  std::uint64_t now = 0, later = 0;
  // Of those that are for later, how far each chain has come.
  std::map<Key, std::uint32_t> come;
  for (const auto& [which, p] : products_)
    if (const auto w = wants_.find(which.first); w != wants_.end() && w->second.chain && core_.trusted(which.first, which.second)) {
      std::uint32_t& far = come[w->second.chain];
      far = std::max(far, w->second.before);
    }
  for (const auto& [which, p] : products_) {
    const auto [first, last] = wants_.equal_range(which.first);
    const bool passed = first != last && first->second.chain && first->second.before < come[first->second.chain];
    if (!passed && std::any_of(first, last, [&](const auto& w) { return w.second.at == at; })) continue;  // its own
    if (ahead && first != last && !passed) continue;
    later += p.charge;
    if (p.product.use_count() != 1) continue;
    now += p.charge;
    order.emplace_back(passed ? 0 : first == last ? 1 : 2, !p.larger, p.used, which);
  }
  Room room;
  room.later = later >= bytes;
  if (now < bytes && !ahead) return room;
  std::ranges::sort(order);
  for (const auto& [wanted, right, used, which] : order) {
    if (!bytes) break;
    if (!core_.evictProduct(which.first, which.second)) continue;
    Stored p = std::move(products_.extract(which).mapped());
    bytes -= std::min(bytes, p.charge);
    room.out.products.push_back(std::move(p.product));
    ++dropping_;
  }
  return room;
}

void Engine::leaveLarger(AttemptId asks, std::uint64_t bytes, const std::set<std::pair<Key, std::uint64_t>>* among) {
  const std::uint64_t last = core_.lastRound(asks), limit = core_.config().frameLimit;
  if (!last) return;
  std::vector<Stored*> larger;
  for (auto& [which, p] : products_)
    if (p.less && (!among || among->contains(which))) larger.push_back(&p);
  std::ranges::sort(larger, std::greater{}, &Stored::less);
  // Whoever makes it smaller may need it as large as it is now for a while, in its frame's memory, and one may make them all.
  std::uint64_t less = 0, aside = 0;
  std::erase_if(larger, [&](const Stored* p) {
    if (limit && last + aside + p->charge > limit) return true;
    aside += p->charge, less += p->less;
    return false;
  });
  if (less < bytes) return;
  for (Stored* p : larger) p->leaves = true;
}

void Engine::makeRoomAhead() {
  constexpr std::uint64_t kAtOnce = 64u << 20;  // an ask that finds no room waits for no more than this
  for (;;) {
    {
      std::lock_guard l(rM_);
      if (reapStop_) return;
    }
    Over over;
    {
      std::lock_guard coreLock(coreM_);
      std::lock_guard storeLock(eM_);
      const gpu::Budget& store = dev_.derivedBudget();
      const std::uint64_t keep = store.limit() - store.limit() / 4, used = store.used();
      if (used > keep) over = std::move(makeRoom(std::min(used - keep, kAtOnce), {}, true).out);
    }
    if (!over.size()) return;
    destroy(std::move(over));
  }
}

void Engine::requestEnded() {
  {
    std::lock_guard l(rM_);
    roomDue_ = true;
  }
  rCv_.notify_one();
}

void Engine::letGoIdle() {
  letGoResidents();
  evictProducts();
}

// What is for later and the last of its kind, which a described position is to go on from, goes only where nothing else does: then
// what was made of it is made again from the beginning. Whoever waits for the room is woken by either, and asks for more by itself.
void Engine::evictProducts() {
  {
    std::unique_lock l(inbox_->m);
    inbox_->letGo.wait(l, [&] { return !inbox_->lettingGo; });
  }
  reclaim();  // drop gone instances and passed generations before checking what is still pinned
  settleOver();
  Over over;
  {
    // Same critical section and order as Resolver::resolve: no new reader can acquire the generation
    // between the eviction decision and its removal. Destroy the products outside both locks.
    std::lock_guard coreLock(coreM_);
    std::lock_guard storeLock(eM_);
    std::vector<Key> last;
    for (const auto& [which, p] : products_)
      if (const auto w = wants_.find(which.first); w != wants_.end() && w->second.chain) last.push_back(which.first);
    leaveLast(last);
    for (const bool all : {false, true}) {
      for (auto it = products_.begin(); it != products_.end();) {
        const auto [key, gen] = it->first;
        if (it->second.product.use_count() == 1 && (all || std::ranges::find(last, key) == last.end()) && core_.evictProduct(key, gen)) {
          over.products.push_back(std::move(it->second.product));
          ++dropping_;
          it = products_.erase(it);
        } else {
          ++it;
        }
      }
      if (over.products.size()) break;
    }
  }
  if (over.size()) destroy(std::move(over));
  settleOver();  // the reaper may have taken some out since (makeRoomAhead): the caller counts on all of it being back
}

// ---- Scheduler-lane effects -----------------------------------------------------------------------------------------

void Engine::execSched(const Effect& e) {
  switch (e.kind) {
    case Effect::Kind::Guard:
    case Effect::Kind::Stop: {
      JobRt* j = nullptr;
      {
        std::lock_guard l(eM_);
        if (auto it = jobs_.find(e.job); it != jobs_.end()) j = it->second.get();
      }
      if (!j) return;
      {
        std::lock_guard l(j->lock);  // the job's lock: the commit check reads these under it (S7)
        if (e.kind == Effect::Kind::Stop) {
          j->stopped = true;
        } else if (e.flag) {
          j->cancelled.insert(e.att);
        } else {
          j->current[pk(e.job, e.stream - j->firstStream, e.pos)] = e.att;
        }
      }
      if (e.kind == Effect::Kind::Stop) dropAhead(e.job);
      return;
    }
    case Effect::Kind::SetLimit:
      if (masterBudget_) masterBudget_->setLimit(e.value);
      return;
    case Effect::Kind::Attribute: {
      std::uint64_t cur = attributed_.load();
      while (e.value > cur && !attributed_.compare_exchange_weak(cur, e.value)) {
      }
      return;
    }
    case Effect::Kind::Admit: {
      gpu::Reservation res;
      std::shared_ptr<const FixedCapacities> sizes;
      const auto unitKey = std::make_tuple(e.att, e.round, e.unit);
      {
        std::lock_guard l(eM_);
        auto it = atts_.find(e.att);
        if (it == atts_.end() || e.round >= it->second->rounds.size()) return;
        if (e.mayOutgrow) sizes = it->second->sizes;
        res = it->second->rounds[e.round]->units[e.unit].reservation;
        // What it holds already comes back only once the rest is there too, and its units use one chunk in turn.
        for (const auto& [at, id] : it->second->frames)
          if (auto f = frames_.find(id); f != frames_.end()) res.beside.push_back(f->second);
        // A re-ask after a Wait presents that refusal's lineage (a replay with noLoan has another shape: an arrival).
        if (auto lin = admitLineage_.find(unitKey); lin != admitLineage_.end()) res.retryOf = lin->second;
      }
      // Its sizes were read when the window reached it, which can be a whole window of frames ago.
      if (sizes && sizes->outgrown()) {
        Event o;
        o.kind = Event::Kind::Admitted;
        o.req = e.req;
        o.att = e.att;
        o.outgrown = true;
        post(o);
        return;
      }
      // A replay after an unwind its sibling's refusal caused takes no loan (Reservation::noLoan; the core's mark).
      res.noLoan = e.noLoan;
      gpu::Budget& budget = e.flag && masterBudget_ ? *masterBudget_ : dev_.frameBudget();
      gpu::Admission adm = dev_.admit(budget, res);
      {
        std::lock_guard l(eM_);
        if (!adm.frame && adm.refused.waits())
          admitLineage_[unitKey] = adm.refused.lineage();
        else
          admitLineage_.erase(unitKey);  // granted or refused for good: the request is done
      }
      Event a;
      a.kind = Event::Kind::Admitted;
      a.req = e.req;
      a.att = e.att;
      if (adm.frame) {
        std::lock_guard l(eM_);
        a.answer = Answer::Granted;
        a.frame = ++nextFrame_;
        const auto shares = adm.frame->queued();
        a.value = adm.frame->reserved() + shares[0].bytes + shares[1].bytes;  // the layer's, not the core's estimate of it
        for (int k = 0; k < 2; ++k) a.shares[k] = {shares[k].chunk, shares[k].bytes, shares[k].size, shares[k].stands};
        frames_[a.frame] = adm.frame;
        if (auto it = atts_.find(e.att); it != atts_.end()) {
          it->second->frames[{e.round, e.unit}] = a.frame;
          if (e.noLoan) it->second->noLoan.insert(a.frame);
        }
        post(a);
      } else if (adm.refused.waits() && obstacle(adm.refused.obstacle()) == Obstacle::Device) {
        // As a creation's: its ticket is rechecked before a judgement and detached once its attempt is dead.
        registerPlacement(e.req, adm.refused.ticket(), true);
        a.answer = Answer::Wait;
        a.obstacle = Obstacle::Device;
        a.value = adm.refused.bytes();
        post(a);
      } else if (adm.refused.waits()) {
        registerPlacement(e.req, adm.refused.ticket());  // checked again after a reclaim that freed nothing
        a.answer = Answer::Wait;
        a.obstacle = obstacle(adm.refused.obstacle());
        if (a.obstacle == Obstacle::Root) a.value = adm.refused.bytes();
        post(a);
      } else {
        // Never: the layer's text says why it is final. Anything else breaks the admission's contract (gpu.h).
        a.answer = Answer::Never;
        a.text = adm.what;
        if (!adm.refused.never()) fault(e.job), a.text = contractBreach("an admission", adm.refused, adm.what);
        post(a);
      }
      return;
    }
    case Effect::Kind::Grow: {
      std::shared_ptr<gpu::Frame> f;
      {
        std::lock_guard l(eM_);
        if (auto it = frames_.find(e.frame); it != frames_.end()) f = it->second;
        if (auto it = atts_.find(e.att); it != atts_.end()) it->second->frames[{e.round, e.unit}] = e.frame;
      }
      Event a;
      a.kind = Event::Kind::GrowAnswer;
      a.req = e.req;
      a.att = e.att;
      a.unit = e.unit;
      a.round = e.round;
      if (!f) {
        a.answer = Answer::Never;
        post(a);
        return;
      }
      // Its answer may come before grow returns (a circle refused on this thread): one more event either way. Counted
      // until it runs, or until grow answers without waiting (then it never runs).
      auto ran = std::make_shared<std::atomic<bool>>(false);
      ++inbox_->callbacks;
      const gpu::Grow g =
          f->grow(gpu::kWholeFrame, e.value, [in = inbox_, ran, req = e.req, att = e.att, unit = e.unit,
                                              round = e.round](bool granted, const std::string&) {
            Event d;
            d.kind = Event::Kind::GrowDone;
            d.req = req;
            d.att = att;
            d.unit = unit;
            d.round = round;
            d.flag = granted;
            in->post(d);
            if (!ran->exchange(true)) --in->callbacks;
          });
      if (g != gpu::Grow::Waiting && !ran->exchange(true)) --inbox_->callbacks;
      a.answer = g == gpu::Grow::Granted ? Answer::Granted : g == gpu::Grow::Waiting ? Answer::Wait : Answer::Never;
      post(a);
      return;
    }
    case Effect::Kind::Release: {
      std::shared_ptr<gpu::Frame> f;
      const bool ended = dead(e.att);  // before the engine's lock (the core's comes first)
      {
        std::lock_guard l(eM_);
        if (auto it = frames_.find(e.frame); it != frames_.end()) {
          f = std::move(it->second);
          frames_.erase(it);
        }
        if (auto a = atts_.find(e.att); a != atts_.end()) {
          for (auto& [ru, t] : a->second->tracks)
            if (std::lock_guard tl(t->m); t->frame == e.frame) t->frameReleased = true;
          if (f && !ended) giveSurfaces(*a->second, e.frame);
          keepHolds(e.att, *a->second, e.frame);
        }
      }
      if (f) f->release();
      Event r;
      r.kind = Event::Kind::Released;
      r.frame = e.frame;
      // The charge its output's holds leave past its finish: until here the frame's own, from here the core's to count
      // until HoldReleased, which a drop posts only once the charge has been announced (one lock for both).
      std::lock_guard l(eM_);
      for (auto [it, end] = kept_.equal_range(e.att); it != end; ++it)
        if (Kept& k = *it->second; k.frame == e.frame && !k.announced) {
          k.announced = true;
          r.value += k.charge;
        }
      post(r);
      return;
    }
    case Effect::Kind::Drop: {
      std::shared_ptr<gpu::Recording> rec;
      {
        std::lock_guard l(eM_);
        if (auto it = atts_.find(e.att); it != atts_.end())
          if (auto t = it->second->tracks.find({e.round, e.unit}); t != it->second->tracks.end()) {
            std::lock_guard tl(t->second->m);
            rec = t->second->rec;
          }
      }
      if (rec) rec->drop();
      return;
    }
    case Effect::Kind::ReadCount: {
      Event c;
      c.kind = Event::Kind::CountRead;
      {
        std::lock_guard l(coreM_);
        c.tag = core_.processed();  // read before the count: what it processed came before the read
      }
      c.value = dev_.errorCount();
      post(c);
      return;
    }
    case Effect::Kind::MarkTrust: {
      // onComplete(mark()): once every submission made so far has finished, the count is read there (S10 interim).
      const gpu::Serial m = dev_.mark();
      ++inbox_->callbacks;
      dev_.onComplete(m, [in = inbox_, d = &dev_, req = e.req](const gpu::Completion&) {
        Event t;
        t.kind = Event::Kind::TrustCount;
        t.req = req;
        t.value = d->errorCount();  // the device outlives the engine and every callback it registered
        in->post(t);
        --in->callbacks;
      });
      return;
    }
    case Effect::Kind::CommitCopy: {
      // Under the upload lock: the copy is queued, its bookkeeping and its CopyQueued posted before any submission or
      // flush can carry it (S6: its debt passes to the serial that carries it).
      std::lock_guard u(uploadM_);
      Event q;
      q.kind = Event::Kind::CopyQueued;
      q.req = e.req;
      q.value = dev_.errorCount();
      q.flag = residents_->commit(e.range);
      if (q.flag) queuedCopies_.push_back(e.req);  // the trace device has no transfer queue: the next submission carries it
      post(q);
      return;
    }
    case Effect::Kind::Flush: {
      std::lock_guard u(uploadM_);
      Event f;
      f.kind = Event::Kind::Flushed;
      f.req = e.req;
      if (queuedCopies_.empty()) {
        post(f);
        return;
      }
      // A flush is a non-mark submission too: it carries a pending-next incident, if one is pending and not yet carried,
      // and its copies fail with it. No job's work rides it, so there is nothing to stop; the core settles the copies by
      // its outcome.
      std::uint64_t gen = 0;
      bool carries = false;
      {
        std::lock_guard l(coreM_);
        gen = core_.pendingGeneration();
        carries = core_.pendingNext() > 0 && gen != carriedGen_;
      }
      const gpu::Serial s = dev_.flushUploads();
      if (options_.onSubmitted) options_.onSubmitted(s, {});
      if (s && carries) carriedGen_ = gen;
      f.serial = s;
      f.copies.swap(queuedCopies_);
      ++inbox_->callbacks;
      dev_.onComplete(s, [in = inbox_, s](const gpu::Completion& c) {
        Event x;
        x.kind = Event::Kind::SerialFinal;
        x.serial = s;
        x.outcome = outcomeOf(c.outcome);
        x.errors = c.incidents.size();
        in->postSerial(s, x);
        --in->callbacks;
      });
      inbox_->announce(s, f);
      return;
    }
    case Effect::Kind::RetireRange: residents_->retire(e.range); return;
    case Effect::Kind::ReturnSurface: {
      // The ring's state is the core's. A surface given at its frame's release and never committed comes back here,
      // before the core can hand it to another attempt; one never given is refused by the layer and goes with its frame.
      std::shared_ptr<Sink> sink;
      {
        std::lock_guard l(eM_);  // add() may be growing streams_
        if (e.stream < streams_.size()) {
          StreamRt& st = *streams_[e.stream];
          if (st.gave.erase(std::uint32_t(e.value))) sink = st.sink;
          st.ungiven.erase(std::uint32_t(e.value));
        }
      }
      if (sink)
        if (const std::shared_ptr<gpu::Surface> s = sink->surface(std::uint32_t(e.value))) s->released();
      return;
    }
    case Effect::Kind::Reclaim: {
      // Only the scheduler reclaims. Tickets post their own Room events independently of this answer.
      Event r;
      r.kind = Event::Kind::Reclaimed;
      r.req = e.req;
      // Nothing is in flight. What waits to be destroyed can hold the room somebody waits for, so the answer comes after.
      if (e.flag || e.productPressure) evictProducts();
      else settleOver();
      r.flag = reclaimFreed(dev_.reclaim());
      // The callback and detach serialize on the same inbox lock. If
      // Room won, it is already queued; otherwise acknowledge the detach
      // on Reclaimed and suppress every late callback for this request.
      if (!e.detach.empty()) {
        std::lock_guard lock(inbox_->m);
        for (Req req : e.detach)
          if (inbox_->placements.erase(req)) {
            productTickets_->detached.fetch_add(1);
            r.detached.push_back(req);
          }
      }
      const auto o = dev_.outstanding();
      r.returning = o.pendingFrees || o.makersInFlight;
      if (e.flag) {
        // #455: a single post-reclaim snapshot under the device lock. The remaining derived charge
        // is read after pressure has evicted the store entries no live instance still holds.
        r.room = DeviceRoom{o.pendingFrees, o.makersInFlight, o.idleBytes, o.stagingBytes, o.spareRanges,
                            dev_.derivedBudget().used(), dev_.residentBudget().used()};
        r.room->card = o.systemHeap, r.room->others = o.systemOthers, r.room->used = o.systemUsed;
        // A release can already be visible under the device lock while its callback has not yet
        // posted Room. Re-register the original ticket after a quiescent sample: whenRoom calls
        // back here before returning if its marks moved (gpu.h). One check per possible judgement,
        // never a poll: no check schedules another, and the first wake consumes this request.
        if (!r.flag && !r.room->outstanding()) registerPlacement(e.probe);
      } else if (!r.flag && e.probe) {
        registerPlacement(e.probe);  // the same check: the device's own thread may have made the room, and not yet called
      }
      post(r);
      return;
    }
    default: return;
  }
}

// ---- Pool-lane effects --------------------------------------------------------------------------------------------

namespace {
// What was thrown, for people; called in a handler. Nothing thrown may leave a pool task: it would end the process, with
// every job in it.
std::string thrown(const std::string& by) {
  try {
    throw;
  } catch (const std::exception& x) {
    return *x.what() ? x.what() : by + " threw an exception with no text";
  } catch (...) {
    return by + " threw something that is no std::exception";
  }
}

// The source's description of a position, never null: what it throws, and a null return, become a refusal.
std::shared_ptr<const Described> describe(JobSource& src, std::uint32_t stream, std::uint32_t pos) {
  Builders& own = builders();
  const regions::WorkerScope scope(&own.strips, &own.shapes, &own.coverage);  // S12: a source prepares a frame's data in its context
  std::string why;
  try {
    if (std::shared_ptr<const Described> d = src.describe(stream, pos)) return d;
    why = "the job's source returned no description";
  } catch (...) {
    why = thrown("the job's source");
  }
  auto d = std::make_shared<Described>();
  d->refusal = std::move(why);
  d->fault = true;
  return d;
}
}  // namespace

// The job keeps its source while a task is inside it, so the last reference never goes on this thread.
struct Engine::InSource {
  Engine& engine;
  JobRt* job = nullptr;
  std::shared_ptr<JobSource> src = nullptr;
  bool enter(JobId id) {  // under eM_
    const auto it = engine.jobs_.find(id);
    if (it == engine.jobs_.end() || !it->second->job.source) return false;
    job = it->second.get();
    src = job->job.source;
    ++job->describing;
    return true;
  }
  ~InSource() {
    if (!src) return;
    src.reset();
    bool ended = false;
    {
      std::lock_guard l(engine.eM_);
      --job->describing;
      ended = job->ended;
    }
    if (ended) engine.reapDue();
  }
};

void Engine::execPool(const Effect& e) {
  PoolTaskScope scope;
  switch (e.kind) {
    case Effect::Kind::Describe: {
      std::uint32_t local = 0;
      std::shared_ptr<const graph::ResolvedPreset> preset;
      std::shared_ptr<const graph::RegistrySnapshot> makes;  // the job makes products ahead of this stream's frames
      ir::Hash epoch;
      InSource in{*this};
      {
        std::lock_guard l(eM_);
        if (in.enter(e.job)) {
          preset = in.job->job.preset;
          epoch = in.job->job.renderEpoch;
          for (const StreamSpec& s : in.job->job.spec.streams)
            if (s.makesFor == e.stream - in.job->firstStream) makes = in.job->job.registry;
        }
        if (e.stream < streams_.size()) local = streams_[e.stream]->local;
      }
      Event d;
      d.kind = Event::Kind::Described;
      d.job = e.job;
      d.stream = e.stream;
      d.pos = e.pos;
      if (in.src) {
        std::shared_ptr<const Described> desc = describe(*in.src, local, e.pos);
        std::string refusal = desc->refusal;
        bool fault = desc->fault;
        if (refusal.empty() && desc->residents && !(d.set = residents_->rangeSet(desc->residents)))
          fault = true, refusal = "its resident set is not of this engine's store";
        d.text = desc->name, d.pictures = std::uint32_t(std::max<std::size_t>(desc->contexts.size(), 1));
        if (desc->plan) {
          std::lock_guard l(estM_);
          d.shape = planHash(desc->plan);
        }
        std::vector<Key> wants, over, chain;
        std::vector<std::uint32_t> before;
        std::vector<std::pair<Key, std::uint32_t>> ahead;
        std::map<ir::Hash, std::uint32_t> ever;
        std::map<Key, std::string> forms;
        auto names = std::make_shared<HashedKeys>();
        if (refusal.empty()) {
          auto shared = sharedKeys(*desc, desc->preset ? desc->preset.get() : preset.get(), epoch, in.job->job.registry.get());
          std::vector<ir::Hash> hashes;
          for (const SharedKey& k : shared) hashes.push_back(k.key);
          wants = keysOf(hashes);
          for (std::size_t k = 0; k < wants.size(); ++k) names->emplace_back(hashes[k], wants[k]);
          std::ranges::sort(*names);
          for (const SharedKey& k : shared) {
            over.push_back(k.over < wants.size() ? wants[k.over] : 0);
            chain.push_back(k.chain < wants.size() ? wants[k.chain] : 0), before.push_back(k.before);
            if (k.chain != ~0u) ever[hashes[k.chain]] = std::max(ever[hashes[k.chain]], k.before + 1);
          }
          if (makes) {
            std::lock_guard l(eM_);
            if (const auto b = in.job->beside.find(d.shape); b != in.job->beside.end() && b->second.crowded) makes = nullptr;
          }
          if (makes) {
            std::vector<std::uint32_t> made;
            for (std::uint32_t k = 0; k < shared.size(); ++k)
              if (const graph::Form* f = makes->form(shared[k].form); f && f->ahead) made.push_back(k), ahead.emplace_back(wants[k], shared[k].product);
            if (!made.empty()) {
              loop::Ahead& pack = d.ahead.emplace_back();
              for (const std::uint32_t k : made) pack.makes.push_back(wants[k]);
              for (const std::uint32_t k : read_by(*desc->plan, shared, made)) pack.reads.push_back(wants[k]);
            }
          }
          if (options_.hostProducts)
            for (std::size_t k = 0; k < shared.size(); ++k) forms.emplace(wants[k], std::move(shared[k].form));
        }
        {
          std::lock_guard l(eM_);
          for (const auto& [first, far] : ever) ever_[first] = std::max(ever_[first], far);
          if (!in.job->ended) {
            for (std::size_t k = 0; k < wants.size(); ++k) wants_.emplace(wants[k], Want{Where{e.job, e.stream, e.pos}, over[k], chain[k], before[k]});
            if (wants.size() > in.job->asks) mayAsk(*in.job, wants.size());
            JobRt::Picks& picks = in.job->picks[{e.stream, e.pos}];
            d.wants = wants;
            picks.ahead = std::move(ahead);
            picks.wants = std::move(wants), picks.forms = std::move(forms), picks.names = std::move(names);
          }
          in.job->described[{e.stream, e.pos}] = std::move(desc);  // one that comes after the job ended is the reaper's
        }
        if (!refusal.empty()) {
          if (fault) this->fault(e.job);
          // Failed here, and never told to the core as described: an attempt at it could wait for a surface or room.
          failJob(e.job, Failure::Instantiation, "position " + std::to_string(e.pos) + ": " + refusal, &e);
          return;
        }
        if (e.flag && poolSize_ > 1) {  // before the event, whose answer may be the attempt that takes it out again
          {
            std::lock_guard l(pM_);
            const auto at = std::ranges::find_if(ahead_, [&](const Ahead& a) { return a.stream == e.stream && a.pos > e.pos; });
            ahead_.insert(at, {e.job, e.stream, e.pos});
          }
          if (stopped(e.job)) dropAhead(e.job);  // its stop may have come before this one was there to be taken out
          pCv_.notify_one();
        }
      }
      post(d);
      return;
    }
    case Effect::Kind::Load: doLoad(e); return;
    case Effect::Kind::Instantiate: doInstantiate(e, false); return;
    case Effect::Kind::Retry: doInstantiate(e, true); return;
    case Effect::Kind::Prepare: {
      Event p;
      p.kind = Event::Kind::Prepared;
      p.req = e.req;
      p.att = e.att;
      if (dead(e.att)) {  // an economy: the core's leases, not this read, keep the frame alive
        p.refusal = Refusal::Skipped;
        post(p);
        return;
      }
      std::shared_ptr<const graph::Instance> inst;
      std::shared_ptr<gpu::Frame> frame;
      graph::InstanceContext ctx;
      std::shared_ptr<const Described> keep;  // the context ctx points into
      JobId job = 0;
      {
        std::lock_guard l(eM_);
        auto it = atts_.find(e.att);
        if (it != atts_.end() && e.round < it->second->rounds.size()) {
          job = it->second->job;
          inst = it->second->rounds[e.round];
          ctx = it->second->ctx;
          keep = it->second->described;
        }
        if (auto f = frames_.find(e.frame); f != frames_.end()) frame = f->second;
      }
      std::string err;
      bool ok = inst && frame;
      if (ok && options_.refusePrepare && options_.refusePrepare(job, e.att, inst->units[e.unit])) {
        ok = false;
        err = "refused by the test";
      } else if (ok) {
        // A stream region can be refused for room here, but only to the kept frame of a retry. A fresh frame was admitted
        // with one chunk for all its unit's regions, and nothing else is in it. A retry that must draw what another unit
        // made before (that product was rejected, and the store has no room for a new one) needs regions its kept frame
        // never had, and grow charges the budget for them without making the memory. The attempt then starts again cold,
        // and its fresh frame waits at admission until it has them all. So this costs a position one of its retries.
        Builders& own = builders();
        const regions::WorkerScope scope(&own.strips, &own.shapes, &own.coverage);  // S12: around prepare, which runs the unit's CPU work
        const auto begun = std::chrono::steady_clock::now();
        try {
          ok = PlacementCalls(e).prepare(*inst, e.unit, *frame, ctx, &err);  // N3 forwards the policy to stream
          const auto wrote = std::chrono::steady_clock::now() - begun;
          std::lock_guard pl(placeM_);
          recordTimes_.writeNs += std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(wrote).count());
        } catch (...) {
          ok = false;
          err = thrown("a node's CPU work");
          failThrown(e.att, err);  // first, so that the answer below finds its attempt dead and retries nothing
        }
      } else {
        err = "no instance or frame";
      }
      if (!ok) {
        p.refusal = Refusal::BeforeRecord;
        p.text = err;
      }
      ctx = {}, inst.reset(), keep.reset(), frame.reset();  // the last access, as an instantiation's answer is
      post(p);
      return;
    }
    case Effect::Kind::Record: doRecord(e); return;
    case Effect::Kind::Submit: doSubmit(e); return;
    default: return;
  }
}

void Engine::doLoad(const Effect& e) {
  Event a;
  a.kind = Event::Kind::Loaded;
  a.req = e.req;
  a.att = e.att;
  std::shared_ptr<const Described> of;
  const Core::Turn frame = frameOf(e.stream, e.pos);
  {
    std::lock_guard l(eM_);
    if (const auto job = jobs_.find(e.job); job != jobs_.end())
      if (const auto d = job->second->described.find({frame.stream, frame.pos}); d != job->second->described.end()) of = d->second;
  }
  if (!of) {  // its job is over
    post(a);
    return;
  }
  Residents::Load r = residents_->load(*of->residents, e.ranges, [&] { return dead(e.att); });
  if (productProbe_ && r.loaded) productProbe_->resident = residents_->range(e.ranges.front());
  a.value = r.loaded;
  a.flag = r.threw;
  if (r.threw) fault(e.job);
  a.text = std::move(r.text);
  a.demand = obstacle(r.refused.obstacle()) == Obstacle::Gate ? 0 : r.asked;  // another call is making memory: nothing goes
  if (r.refused.waits() || r.refused.never() || r.asked) {
    if (r.refused.waits() && obstacle(r.refused.obstacle()) == Obstacle::Device) {
      // As an admission's: its ticket is rechecked before a judgement and detached once its attempt is dead.
      registerPlacement(e.req, r.refused.ticket(), true);
      a.answer = Answer::Wait;
      a.obstacle = Obstacle::Device;
    } else if (r.refused.waits() && dev_.residentBudget().whenRoom(r.refused.ticket(), [in = inbox_, req = e.req] {
          Event x;
          x.kind = Event::Kind::Room;
          x.req = req;
          in->post(x);
        })) {
      a.answer = Answer::Wait;
    } else {
      // Never ends the job by name with the layer's reason (the device's final refusal, or a request larger than the
      // budget can ever hold); a state the range's contract excludes does too.
      a.answer = Answer::Never;
      if (!r.refused.never() && !r.final) fault(e.job), a.text = contractBreach("a resident range", r.refused, a.text);
    }
  }
  post(a);
}

void Engine::doInstantiate(const Effect& e, bool retry) {
  Event d;
  d.kind = Event::Kind::Instantiated;
  d.req = e.req;
  d.att = e.att;
  // Returning the lease is the last access to the instance, including
  // worker-local references: a later shared_ptr drop cannot wake a ticket
  // when the store still owns the generation.
  gpu::RoomTicket ticket;
  Unmade unmade;
  try {
    ticket = buildInstance(e, retry, d, unmade);
  } catch (...) {
    if (!dead(e.att)) faultOf(e);
    d.units.clear();
    d.text = placeOf(e.job, e.stream, e.pos) + ": " + thrown("a node");
    unmade = {};
  }
  if (ticket) registerPlacement(e.req, ticket, true);
  if (!unmade.pipelines.empty()) {
    // The answer waits for them, and no thread of the pool does. The attempt's lease keeps the set until then.
    ++inbox_->callbacks;
    unmade.of->first(unmade.pipelines, [in = inbox_, d, job = e.job, frame = frameOf(e.stream, e.pos).frame, at = placeOf(e.job, e.stream, e.pos)](const std::string& refused) mutable {
      if (!refused.empty()) d.units.clear(), d.job = job, d.fault = frame, d.text = at + ": " + refused;
      in->post(std::move(d));
      --in->callbacks;
    }, unmade.edit);
    return;
  }
  post(d);
  if (productProbe_) productProbe_->posted(d);
}

namespace {
// The surface form of the plan's one Output root whose product is in a surface form, or null when there are none or
// more than one (N3 binds InstanceContext::surfaces in the roots' order), with which in `why`.
const graph::Form* surfaceRoot(const Described& d, const graph::RegistrySnapshot& registry, std::string* why) {
  if (!d.plan) return nullptr;
  const graph::Form* found = nullptr;
  std::size_t n = 0;
  for (const graph::Root& r : d.plan->roots) {
    if (r.kind != graph::RootKind::Output) continue;
    const std::optional<std::uint32_t> q = d.plan->nodes[r.node].main;
    if (!q) continue;
    const graph::Form* f = registry.form(d.plan->products[*q].form);
    if (f && f->surface) {
      found = f;
      ++n;
    }
  }
  if (n == 1) return found;
  *why = "the sink takes a surface of its ring for each frame, and the plan has " + (n ? std::to_string(n) : "no") +
         " engine.out.surface or engine.out.surface10 root" + (n ? "s" : "") + " to write one";
  return nullptr;
}
}  // namespace

graph::InstanceContext Engine::contextOf(const EngineJob& j, const Described& d) const {
  graph::InstanceContext c;
  c.graph = d.graph.get();
  c.canonical = d.canonical.get();
  c.plan = d.plan.get();
  c.registry = j.registry;
  c.preset = d.preset ? d.preset.get() : j.preset.get();
  c.render_epoch = j.renderEpoch;
  for (std::size_t i = 0; i < std::max(d.contexts.size(), d.neighbours.size()); ++i) {
    const auto context = i < d.contexts.size() ? d.contexts[i] : nullptr;
    const void* data = context ? context->context() : nullptr;
    std::function<const void*(std::int32_t)> beside;  // the description outlives the context
    if (i < d.neighbours.size() && !d.neighbours[i].empty())
      beside = [&frames = d.neighbours[i]](std::int32_t offset) -> const void* {
        const auto it = frames.find(offset);
        return it == frames.end() ? nullptr : it->second->context();
      };
    if (!i) c.frame = data, c.frame_at = std::move(beside);
    else if (context) c.contexts.push_back({data, std::move(beside), context->settings.output_width, context->settings.output_height});
    else c.contexts.push_back({nullptr, std::move(beside)});
  }
  if (!d.others.empty())  // the description outlives the context
    c.node_frame = [&others = d.others](const ir::Hash& node) -> const void* {
      const auto it = others.find(node);
      return it == others.end() ? nullptr : it->second->context();
    };
  c.pipelines = j.pipelines;
  c.device = &dev_;
  c.submitted_whole = true;
  c.placed_by_lifetime = dev_.options().shareMemory;
  return c;
}

namespace {
struct KeepsAll final : graph::Resolver {
  graph::Resolution resolve(const graph::ProductRequest&) override { return {}; }
};
}  // namespace

// The nodes lay their input out as an instantiation asks whether they fit and how much they need, and find it in the frame's
// data from then on. So the position is instantiated once with every product kept, which comes to each of its nodes, and the
// instance, which has no surface and no frame, is dropped.
void Engine::layOut(const Ahead& a) {
  if (stopped(a.job)) return;
  KeepsAll resolver;
  InSource in{*this};
  std::shared_ptr<const Described> desc;
  graph::InstanceContext ctx;
  Sized sized;
  Class cls;
  {
    std::lock_guard l(eM_);
    if (!in.enter(a.job)) return;
    cls = in.job->job.spec.cls;
    const auto it = in.job->described.find({a.stream, a.pos});
    if (it == in.job->described.end() || !it->second || !it->second->graph || !it->second->canonical || !it->second->plan) return;
    desc = it->second;
    ctx = contextOf(in.job->job, *desc);
    sized.own = in.job->ownSizes;
  }
  ViewsChooser chooser(severalSteps(ctx));
  FixedCapacities sizes(*capacities_, desc->sizedAs, a.job, options_.capacityMargin, sized);
  ctx.resolver = &resolver;
  ctx.chooser = &chooser;
  ctx.capacities = &sizes;
  if (options_.onLayout) options_.onLayout(a.job, a.pos, true);
  {
    Builders& own = builders();
    const auto wide = wide_->lend(cls);
    const regions::WorkerScope scope(&own.strips, &own.shapes, wide ? wide_->coverage.get() : &own.coverage);
    try {
      (void)graph::instantiate(ctx);
    } catch (...) {  // the attempt's walk throws it too, and answers for it
    }
  }
  if (options_.onLayout) options_.onLayout(a.job, a.pos, false);
}

std::vector<gpu::Pipeline*> Engine::unmade(const EngineJob& job, std::uint32_t pos) const {
  if (!job.pipelines || job.pipelines->complete()) return {};
  const std::shared_ptr<const Described> desc = describe(*job.source, 0, pos);
  const Described& d = *desc;
  if (!d.refusal.empty() || !d.graph || !d.canonical || !d.plan) return {};
  graph::InstanceContext ctx = contextOf(job, d);
  KeepsAll resolver;
  ViewsChooser chooser(severalSteps(ctx));
  ctx.resolver = &resolver;
  ctx.chooser = &chooser;
  // Any of the ring's will do: nothing is written.
  if (!job.sinks.empty() && job.sinks.front())
    if (auto surface = job.sinks.front()->surface(0)) ctx.surfaces.push_back(std::move(surface));
  Builders& own = builders();
  const regions::WorkerScope scope(&own.strips, &own.shapes, &own.coverage);
  try {
    const graph::Instantiated made = graph::instantiate(ctx);
    return made.instance ? graph::unmade(*made.instance, dev_) : std::vector<gpu::Pipeline*>{};
  } catch (...) {  // the frame's own walk throws it too, and answers for it
    return {};
  }
}

gpu::RoomTicket Engine::buildInstance(const Effect& e, bool retry, Event& d, Unmade& unmade) {
  if (dead(e.att)) {
    return {};
  }
  // The attempt's effect lease (held until this answers) keeps its runtime: the reclaim drops only gone attempts.
  Resolver* resolver = nullptr;
  std::vector<std::shared_ptr<const graph::Instance>> retired;
  std::shared_ptr<const graph::Instance> prev;
  std::shared_ptr<const Described> desc;
  std::vector<graph::UnitOutcome> outcomes;
  std::vector<std::shared_ptr<gpu::Frame>> prevFrames;
  graph::InstanceContext ctx;
  std::uint64_t estimate = 0;
  bool missing = false;  // its description is gone
  bool makes = false;    // products ahead of a frame, and no picture
  std::uint32_t of = e.pos;  // ... its position
  // The ring surface the attempt took as a candidate, read before the engine's state (the core's lock comes first).
  std::int32_t surface = -1;
  Core::Turn turn;  // whose data it is made from
  std::string surfaceWhy;  // the plan has no one surface root, or the ring surface does not fit it
  std::string bytesWhy;    // ... or no output of the plan is what the bytes sink reads
  if (!retry) {
    std::lock_guard cl(coreM_);
    surface = core_.surfaceOf(e.att);
    turn = core_.turnOf(e.stream, e.pos);
  }
  {
    std::lock_guard l(eM_);
    auto it = atts_.find(e.att);
    if (!retry && it == atts_.end()) {
      JobRt& j = *jobs_.at(e.job);
      // The description may be gone (the reclaim drops a committed position's); only a dead attempt can be asking then,
      // which is answered below, outside this lock (the core's lock comes before the engine's).
      auto dit = j.described.find({turn.stream, turn.pos});
      const auto its = j.picks.find({turn.stream, turn.pos});
      if (dit == j.described.end() || !dit->second || (!turn.frame && its == j.picks.end())) {
        missing = true;
      } else {
        auto rt = std::make_unique<AttRt>();
        rt->job = e.job;
        rt->stream = e.stream;
        rt->pos = e.pos;
        rt->frame = {e.job, turn.stream, turn.pos};
        rt->surface = surface;
        rt->described = dit->second;
        rt->resolver = std::make_unique<Resolver>(*this, e.att);
        const Described& ds = *rt->described;
        graph::InstanceContext& c = rt->ctx;
        c = contextOf(j.job, ds);
        c.resolver = rt->resolver.get();
        if (!turn.frame) {
          JobRt::Picks& picks = j.picks[{e.stream, e.pos}];
          picks.names = its->second.names, picks.forms = its->second.forms;
          rt->makes = e.makes;
        }
        rt->chooser = std::make_unique<ViewsChooser>(severalSteps(c));
        c.chooser = rt->chooser.get();
        // An output root into a surface form (engine.out.surface, S16) writes the surface of the sink's ring the attempt
        // took. One stream has one ring, so a plan with more than one such root, or an attempt with no surface, is left
        // short, and N3 refuses the instance by name ("has no surface to bind"). A surface that does not fit the form
        // (its planes, formats, usage or extent) fails the attempt by name below, before N3 reads a plane of it.
        Sink* sink = e.stream < streams_.size() ? streams_[e.stream]->sink.get() : nullptr;
        // A job without a registry is left to instantiate's own refusal of it.
        // Nor is a description without a plan, which is refused below.
        if (sink && surface >= 0 && j.job.registry && ds.plan)
          if (std::shared_ptr<gpu::Surface> s = sink->surface(std::uint32_t(surface)))
            if (const graph::Form* form = surfaceRoot(ds, *j.job.registry, &surfaceWhy)) {
              const auto* st = c.preset ? c.preset->table.settings.get() : nullptr;
              surfaceWhy = surface_refusal(*form, *s, st ? st->output_width : 0, st ? st->output_height : 0);
              const auto [w, h] = sink->pictureSize();
              const Extent ours = even_extent(st ? st->output_width : 0, st ? st->output_height : 0);
              if (surfaceWhy.empty() && w && h && (w != ours.width || h != ours.height))
                surfaceWhy = "the sink reads pictures of " + std::to_string(w) + " x " + std::to_string(h) +
                             ", and the job renders " + std::to_string(ours.width) + " x " + std::to_string(ours.height);
              if (surfaceWhy.empty()) c.surfaces.push_back(std::move(s));
            }
        if (sink && sink->readsBytes() && ds.plan && !options_.outputSlots) bytesProduct(*ds.plan, sink->bytesLayout(), &bytesWhy);
        if (options_.onContext) options_.onContext(c);
        it = atts_.emplace(e.att, std::move(rt)).first;
      }
    }
    if (!missing && it != atts_.end()) {
      AttRt& a = *it->second;
      resolver = a.resolver.get();
      desc = a.described;
      ctx = a.ctx;
      if (!a.makes.empty() && !retry) {
        a.makes = e.makes;  // fewer than before, maybe
        const JobRt::Picks& picks = jobs_.at(a.job)->picks.at({std::get<1>(a.frame), std::get<2>(a.frame)});
        for (const auto& [key, product] : picks.ahead)
          if (std::ranges::binary_search(a.makes, key)) ctx.only.push_back(product);
      }
      makes = !a.makes.empty(), of = std::get<2>(a.frame);
      estimate = jobs_.at(a.job)->job.estimateNs;
      // Fresh resolution follows the prior lease's answer and has no
      // admitted frames. Its old reads must end BEFORE asking for a new
      // generation, not only if that ask succeeds. graph::retry needs them.
      if (!retry && options_.core.mutation != Mutation::KeepOldRead) retired.swap(a.rounds);
      if (retry && !a.rounds.empty()) {
        prev = a.rounds.back();
        const std::uint32_t r = std::uint32_t(a.rounds.size() - 1);
        for (std::uint32_t u = 0; u < prev->units.size(); ++u) {
          auto t = a.tracks.find({r, u});
          if (t == a.tracks.end()) {
            outcomes.emplace_back(prev->units[u].graph.segments.size(),
                                  graph::SegmentOutcome{false, gpu::Outcome::Completed, {}});
          } else {
            std::lock_guard tl(t->second->m);
            outcomes.push_back(t->second->out);
          }
          auto f = a.frames.find({r, u});
          auto fit = f != a.frames.end() ? frames_.find(f->second) : frames_.end();
          prevFrames.push_back(fit != frames_.end() ? fit->second : nullptr);
        }
      }
    }
  }
  retired.clear();  // release handles outside the runtime lock
  if (const std::string& why = surfaceWhy.empty() ? bytesWhy : surfaceWhy; !why.empty()) {
    if (!dead(e.att)) d.text = why;
    return {};
  }
  if (missing) {
    if (!turn.frame) return {};  // its frame is committed: nothing is left to make for it
    if (!dead(e.att)) faultOf(e), d.text = "the description of position " + std::to_string(e.pos) + " is gone";
    return {};
  }
  if (!desc) {
    faultOf(e);
    d.text = "a retry of an attempt the engine does not hold";
    return {};
  }
  // A description with no graph or plan fails by name, before anything reads them.
  if (!desc->graph || !desc->canonical || !desc->plan) {
    faultOf(e);
    d.text = "the description of position " + std::to_string(e.pos) + " has no graph, canonical form or plan";
    return {};
  }
  // A node of another frame is never made from this one's data.
  for (const graph::PlanNode& n : desc->plan->nodes)
    if (n.frame != 0 && (n.context >= desc->neighbours.size() || !desc->neighbours[n.context].contains(n.frame))) {
      faultOf(e);
      d.text = "the plan holds a node of frame offset " + std::to_string(n.frame) + ", and the position has no data of that frame";
      return {};
    }
  graph::Instantiated made;
  resolver->restart(e.req);
  resolver->made.clear();
  // Every walk below reads a capacity at one value, though another frame may teach it a new one in between.
  Sized sized;
  std::vector<Key> wants;
  Class cls;
  {
    std::lock_guard l(eM_);
    JobRt& j = *jobs_.at(e.job);
    cls = j.job.spec.cls;
    const JobRt::Picks& picks = j.picks[{e.stream, e.pos}];
    resolver->names = picks.names;
    if (!retry) wants = picks.wants;
    Sized& of = j.picks[{e.stream, e.pos}].sized;
    of.own |= j.ownSizes;
    if (e.lastAsk) of = {.own = true, .bare = true};  // a refusal of this one ends the job
    sized = of;
  }
  if (!retry && ctx.placed_by_lifetime) {
    const Shape shape = shapeOf(*desc);
    std::lock_guard l(eM_);
    const auto was = settled_.find(shape);
    ctx.keep_roots_only = was != settled_.end() && was->second;
  }  // a retry goes as its attempt does
  if (!wants.empty()) resolver->readAhead(std::move(wants));
  struct HandBack {  // whatever way this ends
    Resolver& of;
    Event& to;
    std::vector<Key> unread = {};  // answered Read, and no unit reads them (graph::ProductAnswer::left_out)
    ~HandBack() {
      to.leftOut = of.leftOut();
      to.leftOut.insert(to.leftOut.end(), unread.begin(), unread.end());
    }
  } handBack{*resolver, d};
  const auto sizes = std::make_shared<FixedCapacities>(*capacities_, desc->sizedAs, e.job, options_.capacityMargin, sized);
  FixedCapacities& fixed = *sizes;
  if (!retry && options_.startSmall && options_.startSmall(e.pos)) fixed.small();
  ctx.capacities = &fixed;
  {
    Builders& own = builders();
    const auto wide = wide_->lend(cls);
    // S12: around instantiate and retry, which run sizes
    const regions::WorkerScope scope(&own.strips, &own.shapes, wide ? wide_->coverage.get() : &own.coverage);
    if (retry && !prev) {
      faultOf(e);
      d.text = "a retry with no earlier instance";
      return {};
    }
    Chosen chosen;
    const auto make = [&] { made = retry ? sharingOne(graph::retry(*prev, outcomes, ctx), prevFrames) : makes ? instantiate(e, ctx, *resolver) : makeWithViews(e, ctx, *resolver, *desc, estimate, chosen); };
    make();
    // What it keeps for a retry leaves no room for another of its kind beside it, or costs it views a pass, which the frames
    // after it would go without too: it keeps its roots alone.
    if (!retry && ctx.placed_by_lifetime && !ctx.keep_roots_only && made.instance && !resolver->walk.error &&
        (chosen.undo || !fitsAFrame(*made.instance, e.job, 2))) {
      made = {};  // its handles go before the next walk asks
      ctx.keep_roots_only = true;
      if (chosen.undo) {
        std::lock_guard l(eM_);
        chosen.undo();
        chosen.undo = nullptr;
      }
      resolver->restart(e.req);
      make();
    }
    // Made again smaller where a learned size may be what kept it from being made or admitted, or an earlier job's what
    // cost it views a pass. Not when a product was refused: that answer stands.
    const auto later = [&] { return !retry && made.instance && fitsLater(*made.instance, e.job, *resolver); };
    while (!resolver->walk.error && !later()) {
      const bool fits = made.instance && fitsAFrame(*made.instance, e.job);
      if (fits ? !(chosen.undo && fixed.older()) : !fixed.may_shrink()) break;
      made = {};  // its handles go before the next walk asks
      fits ? fixed.use_own() : fixed.shrink();
      {
        std::lock_guard l(eM_);
        JobRt& j = *jobs_.at(e.job);
        j.picks[{e.stream, e.pos}].sized = fixed.at();
        j.ownSizes |= fixed.at().own;
        if (chosen.undo) chosen.undo();
      }
      resolver->restart(e.req);
      make();
    }
    d.over = !resolver->walk.error && later();
    if (!retry && !d.over) {
      // A frame that can never be admitted, because of what it keeps: made again with everything published. Not when a
      // product was refused: that answer stands, and the walk after it decides again.
      if (made.instance && resolver->chose && !resolver->walk.error && !fitsAFrame(*made.instance, e.job)) {
        made = {};  // its handles go before the second walk asks
        {
          std::lock_guard l(eM_);
          jobs_.at(e.job)->picks[{e.stream, e.pos}].all = true;
        }
        made = instantiate(e, ctx, *resolver);
        d.over = !resolver->walk.error && later();
      }
      if (made.instance && !d.over && !resolver->walk.error && !made.instance->units.empty() && !made.instance->units.back().products.empty() &&
          made.instance->units.back().kind == graph::Unit::Kind::Frame && !fitsAFrame(*made.instance, e.job)) {
        made = {};
        {
          std::lock_guard l(eM_);
          jobs_.at(e.job)->picks[{e.stream, e.pos}].apart = true;
          jobs_.at(e.job)->picks[{e.stream, e.pos}].hosts.reset();
        }
        resolver->restart(e.req);
        made = sharingOne(graph::instantiate(ctx));
      }
      // The last ask: whichever asks for the least, the frame made as its other asks were, with all in it that it may
      // write itself, seen before or not, or with units of their own for all, whose scratch lies beside its own.
      if (e.lastAsk && !d.over && options_.core.mutation != Mutation::LastAskHostsAsSeen) {
        constexpr std::uint64_t kNever = ~0ull;
        const auto asks = [&] {
          if (!made.instance || resolver->walk.error) return kNever;
          return asksOf(*made.instance).whole();
        };
        const auto again = [&](std::optional<bool> hosts) {
          made = {};  // its handles go before the next walk asks
          {
            std::lock_guard l(eM_);
            jobs_.at(e.job)->picks[{e.stream, e.pos}].hosts = hosts;
          }
          resolver->restart(e.req);
          make();
          return asks();
        };
        std::uint64_t least = asks();
        if (least != kNever && resolver->made.size()) {
          std::optional<bool> best, now;
          for (const bool hosts : {false, true})
            if (const std::uint64_t n = again(now = hosts); n < least) best = hosts, least = n;
          if (now != best) again(best);
        }
      }
    }
  }
  const auto result = core_.productResult(resolver->walk, dev_.derivedBudget().limit(), d);
  d.flag = result != Answer::Granted && fixed.may_shrink();
  if (result == Answer::Wait) return resolver->waitOn;
  if (result == Answer::Never) {
    d.text = resolver->refused;
    return {};
  }
  if (!made.instance) {
    // Without a type it is the caller's wiring (graph/plan.h, Refusal).
    if (!made.refusal || made.refusal->kind == graph::Refusal::Kind::Defect) faultOf(e);
    d.text = made.error.empty() ? "the instance could not be made" : made.error;
    return {};
  }
  // The cold route's interim (L6): what the retry asked for is learned into the loop's table.
  for (const auto& [id, demand] : made.instance->demands) fixed.learn(id, demand);
  auto inst = std::make_shared<const graph::Instance>(std::move(*made.instance));
  if (inst->pipelines && !inst->pipelines->complete()) unmade = {inst->pipelines, graph::unmade(*inst, dev_), cls == Class::Edit};
  if (options_.onInstance) options_.onInstance(e.job, of, retry, *inst);
  for (const graph::ProductAnswer& a : inst->answers)
    if (a.left_out) handBack.unread.push_back(resolver->key(a.key));
  std::uint64_t gpuNs = 0;
  bool timed = true;
  for (std::uint32_t u = 0; u < inst->units.size(); ++u) {
    const graph::Unit& unit = inst->units[u];
    UnitSpec s;
    s.segments = std::uint32_t(unit.graph.segments.size());
    if (const Estimates::Key key = estimateKey(desc->plan, *inst, u); estimate) {
      s.estimate = estimate;
    } else {
      std::lock_guard l(estM_);
      s.estimate = estimates_.get(key), timed &= estimates_.seen(key);
    }
    gpuNs += s.estimate;
    if (unit.continues) {
      s.continues = std::int32_t(*unit.continues);
      const auto& f = *unit.continues < prevFrames.size() ? prevFrames[*unit.continues] : nullptr;
      s.bytes = f ? growthFor(unit, *f) : chargeOf(unit.reservation);  // a growth is charged exactly
    } else {
      s.bytes = chargeOf(unit.reservation), s.share = dev_.queueCharge(unit.reservation);
    }
    s.producer = unit.kind == graph::Unit::Kind::Producer;
    s.unjudged = unit.judged.empty();
    s.after = unit.after;
    for (const std::uint32_t q : unit.products) s.publishes.push_back(resolver->key(inst->answers[q].key));
    d.units.push_back(std::move(s));
  }
  if (!retry) {
    std::lock_guard l(eM_);
    JobRt::Packs& packs = jobs_.at(e.job)->packs;
    if (!makes) {
      if (++packs.frames > 16) packs.frames /= 2, packs.packs /= 2, packs.ns /= 2;
    } else if (timed && gpuNs) {
      ++packs.packs, packs.ns += double(gpuNs);
    }
  }
  if (makes && timed && gpuNs && !retry) {
    std::uint64_t shape = 0;
    {
      std::lock_guard l(estM_);
      shape = planHash(desc->plan);
    }
    const Asks asks = asksOf(*inst);
    std::lock_guard l(eM_);
    JobRt::Beside& b = jobs_.at(e.job)->beside[shape];
    ++b.packs, b.last = asks;
  } else if (timed && gpuNs && !retry) {
    std::uint64_t shape = 0;
    {
      std::lock_guard l(estM_);
      shape = planHash(desc->plan);
    }
    const Asks asks = asksOf(*inst);
    std::optional<Asks> ahead;  // the first of a shape makes for all the frames beside its own, and says nothing of the others' size
    {
      std::lock_guard l(eM_);
      const JobRt& j = *jobs_.at(e.job);
      if (const auto b = j.beside.find(shape); j.workNs && b != j.beside.end() && b->second.packs >= 2 && !b->second.crowded) ahead = b->second.last;
    }
    const bool crowded = ahead && !fitsItsFrames(asks, gpuNs, e.job, &*ahead);
    std::lock_guard l(eM_);
    JobRt& j = *jobs_.at(e.job);
    if (crowded && !std::exchange(j.beside[shape].crowded, true)) {  // its frames hold more now: with how many views is judged anew
      JobRt::Views& v = j.views[shape];
      v = {.era = v.era + 1};
    }
    JobRt::Enough& of = j.enough[shape];
    const AtOnce all = enoughFrames(gpuNs, j);
    const std::uint32_t n = all.frames + all.packs;
    if (!j.workNs) {  // not known yet
    } else if (of.told && n > of.told) {
      constexpr std::uint32_t kInARow = 4;
      of.least = of.asked++ ? std::min(of.least, n) : n;
      if (of.asked == kInARow) of = {.told = of.least};
    } else {
      of = {.told = n};
    }
    d.enough = of.told;
  }
  {
    std::lock_guard l(eM_);
    if (auto it = atts_.find(e.att); it != atts_.end()) {
      AttRt& a = *it->second;
      if (retry) {
        a.rounds.push_back(inst);
      } else {
        a.rounds.assign(1, inst);  // a fresh instantiation (a re-resolution starts it again)
        a.ctx.keep_roots_only = ctx.keep_roots_only;
        a.sizes = sizes;
        a.tracks.clear();
        a.frames.clear();
      }
    }
  }
  return {};
}

// Pass-open refusal comes after binding: settleBad failed the producer's outputs, not its inputs. Rebuild
// from the same lowered instance, not a new lowering (choices, capacities and the frame's lineage key must
// not move). The instance's graph and prepared streams therefore stay identical. Only bindings change:
// all readers of the old generation in this round must point to the replacement, not the failed product.
bool Engine::remakeForRecord(const Effect& e, Event& r) {
  AttRt::Replacement* replacement = nullptr;
  std::shared_ptr<const graph::Instance> old;
  {
    std::lock_guard coreLock(coreM_);
    std::lock_guard storeLock(eM_);
    if (core_.attemptDead(e.att)) return false;
    AttRt& a = *atts_.at(e.att);
    if (!a.replacement) {
      old = a.rounds.at(e.round);
      auto fresh = std::make_shared<graph::Instance>(*old);
      // N3 has one publishing unit per product, and a slot is produced only in its own unit
      // (instance.cpp, units and slot_product). settleBad fails each of this recording's products as a whole,
      // including every component whose last write was in a later segment, never a sibling's product.
      auto x = std::make_unique<AttRt::Replacement>();
      x->instance = fresh;
      for (const std::uint32_t q : fresh->units.at(e.unit).products) {
        auto& answer = fresh->answers.at(q);
        if (answer.product->state() != gpu::ProductState::Failed) continue;
        const Key key = keys_.at(answer.key);
        const auto gen = core_.claims().at(key).gen;
        const auto it = products_.find({key, gen});
        if (it == products_.end() || it->second.product != answer.product ||
            !core_.renewFailedProducer(e.att, key)) return false;
        AttRt::Replacement::Failed& f = x->failed.emplace_back();
        f.answer = q;
        f.request.key = answer.key;
        f.request.label = answer.product->label();
        f.request.split = it->second.split;
        for (const auto& n : it->second.names)
          if (auto p = n.lock()) f.request.names.push_back(std::move(p));
        for (std::size_t i = 0; i < answer.product->components(); ++i)
          f.request.components.push_back(answer.product->component(i));
        for (std::uint32_t u = 0; u < fresh->units.size(); ++u) {
          auto& slots = fresh->units[u].bindings.slots;
          for (std::uint32_t s = 0; s < slots.size(); ++s)
            if (slots[s].product == answer.product) {
              slots[s].product.reset();
              f.sites.emplace_back(u, s);
            }
        }
        answer.product.reset();
        products_.erase(it);
      }
      if (!x->failed.empty()) a.replacement = std::move(x);
      // Nothing of this round has submitted. Previous units cannot yet run their segment hooks and the
      // refused unit's onDone returned its lease before this effect. No earlier round is rewritten.
      for (auto& [at, track] : a.tracks)
        if (at.first == e.round) track->inst = fresh;
      a.rounds[e.round] = std::move(fresh);
    }
    replacement = a.replacement.get();
  }
  old.reset();  // outside both locks, before any allocation
  if (!replacement) return true;

  // This Record effect's lease keeps its runtime alive. A step which kills it can only mark it until we return.
  Resolver resolver(*this, e.att);
  for (; !replacement->failed.empty(); replacement->failed.pop_back()) {
    const AttRt::Replacement::Failed& f = replacement->failed.back();
    const auto renewed = resolver.product(f.request, true);
    if (renewed.product) {
      std::lock_guard l(eM_);
      auto& instance = *replacement->instance;
      instance.answers[f.answer].product = renewed.product;
      for (const auto& [u, s] : f.sites) instance.units[u].bindings.slots[s].product = renewed.product;
      continue;
    }
    if (resolver.refused.empty()) return false;
    r.passOpen = true;
    r.answer = resolver.waitOn ? Answer::Wait : Answer::Never;
    r.refusal = resolver.waitOn ? Refusal::Bind : Refusal::BindNever;
    r.text = resolver.refused;
    r.flag = bool(resolver.waitOn);
    r.obstacle = obstacle(resolver.waitOn.obstacle());
    r.placementBytes = resolver.waitOn.bytes();
    if (resolver.waitOn) registerPlacement(e.req, resolver.waitOn);
    post(r);
    return false;
  }
  std::lock_guard l(eM_);
  atts_.at(e.att)->replacement.reset();
  return true;
}

// A product it reads had failed: the layer refuses such a recording at once and counts nothing (gpu.h, ProductState).
static bool readsFailed(const graph::Unit& u) {
  for (std::size_t s = 0; s < u.bindings.slots.size(); ++s)
    if (const auto& p = u.bindings.slots[s].product; p && !u.graph.slots[s].produced && p->state() == gpu::ProductState::Failed)
      return true;
  return false;
}

void Engine::doRecord(const Effect& e) {
  Event r;
  r.kind = Event::Kind::Recorded;
  r.req = e.req;
  r.att = e.att;
  r.unit = e.unit;
  r.round = e.round;
  if (dead(e.att) || (e.remake && !remakeForRecord(e, r))) {
    if (r.answer != Answer::Granted) return;  // the replacement's own refusal was already posted
    r.refusal = Refusal::Skipped;
    post(r);
    return;
  }
  LettingGo tail(inbox_);
  std::shared_ptr<const graph::Instance> inst;
  std::shared_ptr<gpu::Frame> frame;
  graph::InstanceContext ctx;
  std::shared_ptr<const Described> keep;
  auto t = std::make_shared<UnitTrack>();
  bool readsBytes = false;  // its stream's sink reads the output's bytes: the hook holds them
  BytesLayout layout = BytesLayout::Rgba8;  // ... in this layout
  {
    std::lock_guard l(eM_);
    auto it = atts_.find(e.att);
    if (it != atts_.end() && e.round < it->second->rounds.size()) {
      AttRt& a = *it->second;
      inst = a.rounds[e.round];
      ctx = a.ctx;
      keep = a.described;
      t->job = a.job;
      t->pos = a.pos;
      readsBytes = a.stream < streams_.size() && streams_[a.stream]->sink && streams_[a.stream]->sink->readsBytes();
      if (readsBytes) layout = streams_[a.stream]->sink->bytesLayout();
      if (keep && keep->plan && inst && e.unit < inst->units.size()) t->key = estimateKey(keep->plan, *inst, e.unit);
      a.tracks[{e.round, e.unit}] = t;
      a.frames[{e.round, e.unit}] = e.frame;
      t->frame = e.frame;
      t->noLoan = a.noLoan.count(e.frame) > 0;
    }
    if (auto f = frames_.find(e.frame); f != frames_.end()) frame = f->second;
  }
  if (!inst || !frame || e.unit >= inst->units.size()) {
    r.refusal = Refusal::Skipped;
    tail.begin();
    post(r);
    return;
  }
  const graph::Unit& u = inst->units[e.unit];
  t->att = e.att;
  t->unit = e.unit;
  t->round = e.round;
  t->inst = inst;
  if (readsBytes) {
    t->outputs = outputSlots(keep.get(), layout, u, e.att, e.round);
    // This round writes these outputs again: what an earlier one held of them goes first, before the placement that
    // may need its chunk. The frame is the attempt's still, so the charge is the frame's again (nothing to tell).
    std::vector<Held> superseded;
    std::lock_guard l(eM_);
    if (auto it = atts_.find(e.att); it != atts_.end() && !t->outputs.empty())
      for (auto& [ru, other] : it->second->tracks) {
        if (ru.first >= e.round) continue;
        std::lock_guard tl(other->m);
        for (auto h = other->holds.begin(); h != other->holds.end();) {
          const bool again = std::any_of(t->outputs.begin(), t->outputs.end(),
                                         [&](const OutputSlot& o) { return o.node == h->node; });
          if (!again) {
            ++h;
            continue;
          }
          superseded.push_back(std::move(*h));
          h = other->holds.erase(h);
        }
      }
  }
  t->out.assign(u.graph.segments.size(), graph::SegmentOutcome{false, gpu::Outcome::Completed, {}});
  for (std::uint32_t s = 0; s < t->out.size(); ++s) t->out[s].verdict = graph::room(u, s);  // here, not in the hook
  const std::uint64_t before = dev_.errorCount();
  // The placement call (every placement of the recording is made inside it, under the device's lock) under the frame's
  // placement token; the encoding below runs outside it.
  const auto t0 = std::chrono::steady_clock::now();
  {
    std::lock_guard pl(placeM_);
    if (!placing_.insert(frame.get()).second) ++placeContended_;
  }
  const PlacementCalls call(e);
  std::shared_ptr<gpu::Recording> rec = call.record(dev_, frame, u);
  {
    std::lock_guard pl(placeM_);
    placing_.erase(frame.get());
  }
  const auto t1 = std::chrono::steady_clock::now();
  {
    std::lock_guard l(t->m);
    t->rec = rec;
  }
  // The hooks (S2): onSegment judges and rejects, writes the outcome the retry reads and posts one event; onDone posts
  // one event. They reach the engine only through the inbox, and the track only while the engine holds it.
  gpu::Recording* raw = rec.get();
  std::weak_ptr<UnitTrack> wt = t;
  rec->onSegment([in = inbox_, wt, raw, sizes = capacities_, sizedAs = keep ? keep->sizedAs : std::string(),
                  refuse = options_.refuseHold, rejects = options_.onReject](gpu::SegmentEvent& ev) {
    auto tr = wt.lock();
    if (!tr) return;
    const gpu::Completion& c = ev.completion();
    graph::SegmentOutcome so{true, c.outcome, {}};
    {
      std::lock_guard l(tr->m);
      if (ev.segment() < tr->out.size()) so.verdict = std::move(tr->out[ev.segment()].verdict);  // its room
    }
    std::optional<Event> fail;
    std::string holdRefused;
    if (c.outcome == gpu::Outcome::Completed) {
      graph::judge(*tr->inst, tr->unit, ev.segment(), *raw, so.verdict);
      for (const auto& [capacity, need] : so.verdict.needs)
        sizes->needed(sizedAs, tr->job, tr->inst->capacities[capacity], need);
      if (auto rows = rowsOf(*tr->inst, tr->unit, ev.segment(), *raw)) {
        std::lock_guard l(tr->m);
        tr->rows = std::move(rows);
      }
      if (const auto told = toldIn(*tr->inst, tr->unit, ev.segment(), *raw); !told.empty()) {
        std::lock_guard l(tr->m);
        tr->told.assign(told.begin(), told.end());
      }
      if (so.verdict.reject) {
        if (rejects) rejects(tr->pos);
        ev.reject("overflowed");
      } else {
        // The output's readback holds (S2): constant work, no copy. A hold refused for good ends the job by name; any
        // other refusal is a room condition the core answers (S4). Under the track's lock, which the frame's release
        // takes first: past it nothing would account a hold. A round that is retried makes the output again.
        std::lock_guard l(tr->m);
        const bool again = so.verdict.retry || tr->again || tr->frameReleased;
        for (const OutputSlot& o : tr->outputs) {
          if (again || o.segment != ev.segment()) continue;
          const auto named = [&] {
            return "position " + std::to_string(tr->pos) + ": the readback hold of output slot " +
                   std::to_string(o.slot) + " was refused";
          };
          if (refuse && refuse(tr->pos, tr->round, tr->noLoan)) {
            holdRefused = named() + " (ReadsInHook)";
            break;
          }
          gpu::Recording::ReadbackAnswer a = raw->holdReadback(o.slot);
          if (a.hold) {
            tr->holds.push_back({std::move(a.hold), tr->round, tr->unit, o.node});
          } else if (a.refused.never()) {
            Event x;
            x.kind = Event::Kind::Fail;
            x.job = tr->job;
            x.att = tr->att;
            x.value = std::uint64_t(Failure::HoldRefused);
            x.text = named() + " for good (Never: not a Readback slot readable in its hook, a slot its frame keeps, or "
                               "its frame finished)";
            fail = std::move(x);
            break;
          } else {
            const auto action = a.refused.action();
            holdRefused = named() + (action == gpu::Refusal::Action::ReadsInHook     ? " (ReadsInHook)"
                                     : action == gpu::Refusal::Action::AHolderEnds ? " (AHolderEnds)"
                                                                                  : " (an own event)");
            break;
          }
        }
      }
    }
    if (fail) postAfterRecorded(*tr, *in, c.serial, std::move(*fail));  // before the segment's event: no commit first
    Event d;
    d.kind = Event::Kind::SegmentDone;
    d.att = tr->att;
    d.unit = tr->unit;
    d.round = tr->round;
    d.serial = c.serial;
    d.outcome = outcomeOf(c.outcome);
    d.retry = so.verdict.retry;
    d.reject = so.verdict.reject;
    d.holdRefused = !holdRefused.empty();
    d.text = std::move(holdRefused);
    for (const auto& [capacity, demand] : so.verdict.demands) d.demand = std::max(d.demand, demand);
    {
      std::lock_guard l(tr->m);
      tr->again |= so.verdict.retry || so.verdict.reject;
      if (ev.segment() < tr->out.size()) tr->out[ev.segment()] = std::move(so);
      if (!c.incidents.empty() && tr->errorsSent.insert(c.serial).second) d.errors = c.incidents.size();
    }
    postAfterRecorded(*tr, *in, c.serial, d);
  });
  rec->onDone([in = inbox_, wt](const gpu::Completion& c) {
    auto tr = wt.lock();
    if (!tr) return;
    Event d;
    d.kind = Event::Kind::RecordingDone;
    d.att = tr->att;
    d.unit = tr->unit;
    d.round = tr->round;
    d.outcome = outcomeOf(c.outcome);
    d.errors = c.incidents.size();
    {
      std::lock_guard l(tr->m);
      d.retry = tr->again;
    }
    postAfterRecorded(*tr, *in, c.serial, d);
  });
  std::string err;
  const bool bound = rec->state() != gpu::RecordingState::Refused;
  bool ok = bound;
  bool threw = false;
  if (ok) {
    try {
      ok = graph::record(*inst, e.unit, *rec, dev_, ctx, &err);
    } catch (...) {
      ok = false, threw = true;
      err = thrown("a node's recording");
      failThrown(e.att, err);  // first: its attempt is dead when Recorded comes
    }
    // Half made, and nobody else drops it: its onDone answers for it.
    if (!ok && rec->state() != gpu::RecordingState::Refused) rec->drop();
  } else {
    err = rec->refusal();
  }
  {
    const auto t2 = std::chrono::steady_clock::now();
    std::lock_guard pl(placeM_);
    ++recordTimes_.units;
    recordTimes_.placeNs += std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());
    recordTimes_.encodeNs += std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(t2 - t1).count());
    recordTimes_.contended = placeContended_;
  }
  gpu::RoomTicket placementWait;
  if (!ok) {
    // Refused: a counted error (its onDone delivers it), or a placement's refusal by the layer's answer (gpu.h,
    // Refusal: Wait, OwnEvent(AHolderEnds), OwnEvent(LoansEnd) or Never).
    const gpu::Refusal why = rec->refused();
    r.text = err.empty() ? rec->refusal() : err;
    r.passOpen = bound && rec->refusalKind() == gpu::RefusalKind::Physical;
    if (threw) {
      r.refusal = Refusal::BindNever;
    } else if (dev_.errorCount() != before) {
      r.refusal = Refusal::Counted;
    } else if (!why.waits() && readsFailed(u)) {
      r.refusal = Refusal::SourceLost;
    } else if (why.waits()) {
      r.obstacle = obstacle(why.obstacle());
      r.placementBytes = why.bytes();
      r.refusal = r.obstacle == Obstacle::Frame ? Refusal::BindBudget : Refusal::Bind;
      if (r.refusal == Refusal::BindBudget) {
        r.demand = rec->refusalShortfall();  // grow answers a frame-local shortage, not a Room callback
      } else if (call.policy == PlacementCalls::OnRefusal::Wait) {
        // Only the kept frame registers: a released placement's ticket is already due, not evidence of room.
        placementWait = why.ticket();
        r.flag = true;
      }
    } else if (why.state() == gpu::Refusal::State::OwnEvent && why.action() == gpu::Refusal::Action::AHolderEnds) {
      r.refusal = Refusal::HolderEnds;
    } else if (why.state() == gpu::Refusal::State::OwnEvent && why.action() == gpu::Refusal::Action::LoansEnd) {
      r.refusal = Refusal::LoansEnd;
    } else if (why.never()) {
      r.refusal = Refusal::BindNever;
    } else {
      // A refusal a placement's contract excludes (no state, or another own event): the job ends by name.
      r.refusal = Refusal::BindNever;
      fault(e.job);
      r.text = contractBreach("a placement", why, r.text);
    }
  } else {
    r.value = rec->id();
  }
  // The scheduler can evict a product as soon as it sees Recorded. Its return must reach this ticket.
  if (placementWait) registerPlacement(e.req, placementWait);
  // The handoff, under the track's lock: Recorded, then what the hooks made before it, then direct posting. A hook of a
  // submission the core grants after Recorded waits on the lock, so none of its events can overtake the handoff.
  tail.begin();  // the track has the instance too, and its lock is let go of last
  {
    std::lock_guard l(t->m);
    post(r);
    for (auto& [s, x] : t->held) inbox_->postSerial(s, std::move(x));
    t->held.clear();
    t->recordedPosted = true;
  }
  Inbox::holdUp(inbox_->letGoTakesUs);
}

// Retain the refusal's own marks before publishing Recorded or Instantiated. With no new ticket, check those same
// marks for a Device judgement. The layer can call back inline: never enter it under the inbox lock.
void Engine::registerPlacement(Req req, gpu::RoomTicket ticket, bool product) {
  {
    std::lock_guard l(inbox_->m);
    if (ticket) {
      if (product) productTickets_->registered.fetch_add(1);
      inbox_->placements.emplace(req, Inbox::Placement{ticket, false, false, product ? productTickets_ : nullptr});
    } else {
      auto it = inbox_->placements.find(req);
      if (it == inbox_->placements.end()) return;  // Room already queued
      ticket = it->second.ticket;
    }
  }
  // gpu.h: the Wait tickets' guarantee (refusal list), Budget::whenRoom
  // ("Room") and Device's closing ("calls no room waiter"). Product tickets have device
  // scope. The layer owns the callback until its event, which may never
  // come; close calls no waiter. Neither the first registration nor a
  // recheck may require a live inbox after interest has ended.
  std::weak_ptr<Inbox> weak = inbox_;
  auto hold = options_.core.mutation == Mutation::StrongProductCallback ? inbox_ : nullptr;
  if (!dev_.frameBudget().whenRoom(ticket, [weak, hold, req] {
        if (auto in = hold ? hold : weak.lock()) Inbox::holdUp(in->roomTakesUs), in->placementDue(req);
      }))
    inbox_->placementDue(req);  // frame gone: nothing can call the ticket
}

void Engine::doSubmit(const Effect& e) {
  Event s;
  s.kind = Event::Kind::Submitted;
  s.req = e.req;
  bool allDead = true;
  for (const Effect::Entry& en : e.entries) allDead &= dead(en.att);
  if (allDead) {
    s.refusal = Refusal::Skipped;
    post(s);
    return;
  }
  std::vector<gpu::SegmentRef> refs;
  std::vector<SubmittedSegment> info;
  std::vector<std::shared_ptr<UnitTrack>> tracks;
  {
    std::lock_guard l(eM_);
    for (const Effect::Entry& en : e.entries) {
      std::shared_ptr<UnitTrack> t;
      if (auto it = atts_.find(en.att); it != atts_.end())
        if (auto tt = it->second->tracks.find({en.round, en.unit}); tt != it->second->tracks.end()) t = tt->second;
      std::shared_ptr<gpu::Recording> rec;
      if (t) {
        std::lock_guard tl(t->m);
        rec = t->rec;
      }
      if (!rec || rec->state() == gpu::RecordingState::Refused || rec->state() == gpu::RecordingState::Dropped) {
        s.refusal = Refusal::Skipped;  // a stopped recording: nothing counted, nothing submitted
        break;
      }
      const graph::Unit& u = t->inst->units[en.unit];
      for (std::uint32_t g = 0; g < rec->segments(); ++g) {
        refs.push_back({rec, g});
        SubmittedSegment ss{en.att, t->job, std::get<2>(atts_.at(en.att)->frame), en.unit, en.round, g, u.kind == graph::Unit::Kind::Producer, t->inst->only.has_value(), rec, {}};
        for (const graph::JudgedSegment& j : u.judged)
          if (j.segment == g) ss.readbacks.insert(ss.readbacks.end(), j.readbacks.begin(), j.readbacks.end());
        info.push_back(std::move(ss));
      }
      tracks.push_back(t);
    }
  }
  if (s.refusal == Refusal::Skipped) {
    tracks.clear();  // before every post here: the last access to an instance
    post(s);
    return;
  }
  for (auto& t : tracks) {
    std::lock_guard l(t->m);
    for (graph::SegmentOutcome& o : t->out) o.submitted = true;
  }
  // Under the upload lock, from the copies it takes to the Submitted that names them: the copies queued now are the
  // ones this submission carries (S6), and no other submission or flush can take them in between.
  std::lock_guard u(uploadM_);
  // The submission that carries a pending-next incident (S7): its attempts are Affected from the moment it is made, so
  // its jobs are stopped under their locks atomically with the submit, before any older position of theirs can pass its
  // commit check; the core stops them again when Submitted reaches it. A refused submit carries nothing: the incident
  // stays pending and nothing is stopped. Under the upload lock, this is the next non-mark submission.
  // Carried exactly once: the core's pending count stays up until it hears of the carrier, so a later submission under
  // this lock tells a new pending incident from the one already carried by its generation.
  std::uint64_t gen = 0;
  bool carries = false;
  {
    std::lock_guard l(coreM_);
    gen = core_.pendingGeneration();
    carries = core_.pendingNext() > 0 && gen != carriedGen_;
  }
  std::vector<JobRt*> carriers;
  if (carries) {
    std::set<JobId> ids;
    for (const auto& t : tracks) ids.insert(t->job);
    std::lock_guard l(eM_);
    for (JobId id : ids)
      if (auto it = jobs_.find(id); it != jobs_.end()) carriers.push_back(it->second.get());  // by id: one lock order
  }
  std::vector<std::unique_lock<std::mutex>> jobLocks;
  for (JobRt* j : carriers) jobLocks.emplace_back(j->lock);
  const std::uint64_t before = dev_.errorCount();
  // Taken before the submission: its completion may be posted (stamped) before submit returns.
  const std::uint64_t submitNs = now();
  const gpu::Serial serial = dev_.submit(refs);
  if (serial && carries) {
    for (JobRt* j : carriers) j->stopped = true;
    carriedGen_ = gen;  // a refused submit consumes nothing
  }
  jobLocks.clear();
  if (!serial) {
    for (auto& t : tracks) {
      std::lock_guard l(t->m);
      for (graph::SegmentOutcome& o : t->out) o.submitted = false;
    }
    s.refusal = dev_.errorCount() != before ? Refusal::Counted : Refusal::Skipped;  // it carried nothing: copies stay
    s.text = refs.empty() ? "" : refs.front().recording->refusal();
    tracks.clear();
    post(s);
    return;
  }
  ++inbox_->callbacks;
  dev_.onComplete(serial, [in = inbox_, serial](const gpu::Completion& c) {
    Event f;
    f.kind = Event::Kind::SerialFinal;
    f.serial = serial;
    f.outcome = outcomeOf(c.outcome);
    f.errors = c.incidents.size();
    in->postSerial(serial, f);
    --in->callbacks;
  });
  {
    std::lock_guard l(estM_);
    Timing& tm = timing_[serial];
    tm.submitNs = submitNs;
    for (const auto& t : tracks) tm.units.push_back(t->key);
  }
  tracks.clear();
  s.serial = serial;
  s.value = before;
  s.copies.swap(queuedCopies_);
  if (options_.onSubmitted) options_.onSubmitted(serial, info);  // before anybody can have seen the last frame done
  inbox_->announce(serial, s);
}

// ---- Stream-lane effects ------------------------------------------------------------------------------------------

void Engine::execStream(StreamRt& s, const Effect& e) {
  switch (e.kind) {
    case Effect::Kind::Commit: doCommit(s, e); return;
    case Effect::Kind::DiscardHold: {  // dropped here, outside every engine lock
      KeptSet kept = takeHolds(e.att);
      for (const auto& k : kept) discardedHolds_ += k->count;
      dropHolds(e.att, std::move(kept));
      return;
    }
    case Effect::Kind::Drain: {
      Event d;
      d.kind = Event::Kind::DrainAnswer;
      d.req = e.req;
      try {
        d.flag = s.sink && s.sink->drain();
      } catch (...) {
        failJob(s.job, Failure::Sink, thrown("the sink"));
      }
      post(d);
      return;
    }
    case Effect::Kind::Finish: {
      if (s.sink) {
        std::uint32_t put = 0;
        std::string why;
        try {
          put = s.sink->finish();
          why = s.sink->failure();
        } catch (...) {
          why = thrown("the sink");
        }
        if (!why.empty())
          failJob(s.job, Failure::Sink, why);
        else if (put != s.given && !stopped(s.job))
          failJob(s.job, Failure::Sink,
                  "the sink put out " + std::to_string(put) + " of the " + std::to_string(s.given) + " frames it was given");
      }
      Event f;
      f.kind = Event::Kind::Finished;
      f.stream = e.stream;
      post(f);
      return;
    }
    default: return;
  }
}

// The commit (S7): one check under the job's lock (current and not cancelled; not stopped; the gate open), then the
// sink's I/O outside it. An incident counted before the check prevents the commit; one counted after is ordered after.
void Engine::doCommit(StreamRt& s, const Effect& e) {
  JobRt* j = nullptr;
  std::uint64_t frameKey = 0;
  std::shared_ptr<const FoldedRows> rows;
  std::shared_ptr<JobSource> source;  // asked before the core hears of the commit, after which the job can go
  {
    std::lock_guard l(eM_);
    if (auto it = jobs_.find(e.job); it != jobs_.end()) {
      j = it->second.get();
      source = j->job.source;
      if (auto d = j->described.find({s.index, e.pos}); d != j->described.end() && d->second)
        frameKey = d->second->frameKey;
    }
  }
  Event c;
  c.kind = Event::Kind::Committed;
  c.req = e.req;
  c.att = e.att;
  c.pos = e.pos;
  if (!j) {
    c.commit = CommitResult::Stale;
    post(c);
    return;
  }
  {
    std::lock_guard l(j->lock);
    const Core::PositionKey p = pk(e.job, s.local, e.pos);
    auto cur = j->current.find(p);
    if (j->committed.count(p) || cur == j->current.end() || cur->second != e.att || j->cancelled.count(e.att)) {
      c.commit = CommitResult::Stale;
    } else if (j->stopped) {
      c.commit = CommitResult::Stopped;
    } else {
      {
        std::lock_guard cl(coreM_);
        c.tag = core_.processed();  // before the count's read, as ReadCount's
      }
      c.value = dev_.errorCount();
      if (c.value != attributed_.load()) {
        c.commit = CommitResult::Gate;
      } else {
        c.commit = CommitResult::Done;
        j->committed.insert(p);
      }
    }
  }
  // What the attempt kept for its output is the commit's from here: taken before the core hears of it, after which the
  // attempt can go.
  KeptSet kept;
  std::vector<std::byte> told;
  std::optional<std::string> notGiven;  // the surface is not the consumer's, and why
  if (c.commit == CommitResult::Done) {
    {
      std::lock_guard l(eM_);
      if (const auto a = atts_.find(e.att); a != atts_.end()) told = takeTold(*a->second);
      else if (auto left = j->told.extract(e.att)) told = std::move(left.mapped());
    }
    kept = takeHolds(e.att);
    if (e.value != kNoSurface && s.sink && s.sink->surface(std::uint32_t(e.value))) {
      // The consumer's now. Before the sink's commit, after which the surface may be back and given by another attempt.
      std::lock_guard l(eM_);
      if (auto given = s.gave.extract(std::uint32_t(e.value))) {
        rows = std::move(given.mapped());
      } else {
        const auto why = s.ungiven.find(std::uint32_t(e.value));
        notGiven = why == s.ungiven.end() ? "no frame of its attempt was released with it" : why->second;
      }
    }
  }
  const std::uint32_t frames = source ? std::max(s.sink && s.sink->ring() ? 1u : 0u, source->frames(s.local, e.pos)) : 1;
  std::string untold;
  if (c.commit == CommitResult::Done && source) try {
      source->told(s.local, e.pos, told);
    } catch (...) {
      untold = thrown("the source");
    }
  source.reset();
  if (onCommitChecked_) onCommitChecked_(e.pos, e.att, c.commit);
  c.ns = now();
  // What the consumer would read is another frame's or none: the job ends by name, and the sink never hears of it.
  if (notGiven)
    failJob(e.job, Failure::Sink, "position " + std::to_string(e.pos) + ": its surface was not given to the sink: " + *notGiven, &e);
  if (!untold.empty()) failJob(e.job, Failure::Instantiation, "position " + std::to_string(e.pos) + ": " + untold);
  post(c);
  if (c.commit != CommitResult::Done) return;
  if (notGiven) {
    dropHolds(e.att, std::move(kept));
    return;
  }
  std::string threw;
  if (s.sink) {
    // The output: of the latest round (and unit) that wrote it. The holds go when the sink's commit returns.
    const Held* output = nullptr;
    for (const auto& k : kept)
      for (const Held& h : k->holds)
        if (!output || std::pair(h.round, h.unit) >= std::pair(output->round, output->unit)) output = &h;
    Output o;
    o.attempt = e.att;
    o.surface = e.value == kNoSurface ? -1 : std::int32_t(e.value);
    o.frameKey = frameKey;
    if (rows) {
      if (!rows->rows.empty()) o.rows = {rows, &rows->rows};
      o.small = {rows, &rows->small};
    }
    if (output) {
      struct Held final : OutputHold {
        const gpu::ReadbackHold* h;
        std::span<const std::byte> bytes() const override { return h->bytes(); }
      };
      auto held = std::make_shared<Held>();
      held->h = output->hold.get();
      o.bytes = std::move(held);
    }
    try {
      if (!frames) {
        // Nobody is shown it: it was made for what it leaves in the store.
      } else if (s.sink->ring() || s.sink->takesCounts()) {
        o.position = s.given;
        o.count = frames;
        s.given += frames;
        s.sink->commit(o);
      } else {
        // The run's frames one by one. The attempt's check stands for all of them; a stop or a failed write ends them.
        for (std::uint32_t k = 0; k < frames && (!k || (s.sink->failure().empty() && !stopped(e.job))); ++k) {
          o.position = s.given++;
          s.sink->commit(o);
        }
      }
    } catch (...) {
      threw = thrown("the sink");
    }
    o.bytes.reset();
  }
  dropHolds(e.att, std::move(kept));
  if (s.sink) {
    // A failed I/O: the position is committed and never delivered; the job fails by name and nothing later of it is
    // committed (S7's sinks).
    if (std::string why = threw.empty() ? s.sink->failure() : threw; !why.empty()) {
      failJob(e.job, Failure::Sink, why);
      return;
    }
  }
  Event d;
  d.kind = Event::Kind::Delivered;
  d.req = e.req;
  d.att = e.att;
  post(d);
}

}  // namespace palladion::render::loop
