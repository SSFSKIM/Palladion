// Reuse equals rendering again (C12 N3's M3, part 2): a reader gives the same bytes whether a `shared` product it reads
// came from the store or was made in its own frame, and whether a fused form elided it. One comparison, for N3's test
// kinds in graph-check and for any child's own forms in its own job.
//
// Test-only: pld_graph_reuse_check links pld_graph alone, knows no kind, and is in no production library.
//
// What a caller gives: a Bench (its device, registry, warmed pipelines and preset) and a Case per fused form: a frame
// that holds a match of the form across a shared product, and another of the same plan whose shared products are other
// ones. compare_forms then runs, for each case, over a LocalResolver of its own:
//   the reference   every product kept, no fused form (tuning `unfused`)
//   kept            every product kept, so the form is taken; and the same with `no_reuse` over a store that holds them
//   again           the frame a second time, over the store the kept one left: a kept product is never a hit
//   served          each product the form elides alone, and all of them together, published from units of their own and
//                   again hosted by the frame's unit (Resolution::own_unit), stored in each of the three states:
//                     together    produced in the reader's own submission
//                     in flight   by an earlier submission whose delivery a Gate holds until the reader is submitted
//                     complete    by a submission waited for
//   the other       the other frame over the same store, which must read none of these products
//   emptied         the store forgotten and refilled by the other frame, then the frame: it produces its own again
//   members         where a link's kind has several runnable members, kept and published under each pick: the form is
//                   taken with the member it names and with no other
// Every one gives the reference's bytes. And one must not:
//   the control     the frame reading, in place of a product of its own, the other frame's: a stale product taken for a
//                   fresh one. Its picture must differ wherever the device runs kernels, or the comparison could not
//                   have seen one.
//
// What each run shows beside its bytes: which products it read, published and kept (Flight::answered) and in which unit
// it made what it published, that a read bound the very product stored and that no work of the reader makes it, and the
// state each product was in when its reader was recorded and submitted. A run that does not take the path it is named
// for is a failure, never a pass.
//
// The limit of the in-flight state: the Gate fixes what the layer and the resolver see (a product still Producing, its
// submission undelivered, when the reader is recorded and when it is submitted). It does not show that the two
// submissions overlapped on the GPU, which may have finished the producer before the reader arrived.
//
// Every fused form of the registry that runs on the device's class and elides a product of a shared kind needs a case
// (forms_across_shared); one without fails by name, so a form registered later cannot be left out.
//
// Not here: a retry. A frame whose judge reports an overflow fails by name: size its capacities first
// (Subject::capacities).
#pragma once
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "palladion/gpu/gpu.h"
#include "palladion/graph/graph.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/plan.h"
#include "palladion/graph/preset.h"
#include "palladion/graph/registry.h"

namespace palladion::graph::check::reuse {

using Tuning = std::vector<std::pair<std::string, std::uint64_t>>;

/// What every frame of a comparison runs on.
struct Bench {
  gpu::Device* device = nullptr;
  std::shared_ptr<const RegistrySnapshot> registry;
  std::shared_ptr<const Pipelines> pipelines;
  /// The caller's preset resolved with `extra` tuning set over its own.
  std::function<std::optional<ResolvedPreset>(const Tuning& extra, std::string* error)> preset;
  bool kernels = false;  // the device runs kernels, so the bytes mean something
  /// The trace device's: completes every pending submission. Empty: a flight waits.
  std::function<void()> settle;
  /// The device's submit returns only once its submission is delivered (gpu.h, SyncMode::Oracle): nothing is ever in
  /// flight there, so no Gate is closed (it would hold the submit that closed it) and that state is read complete.
  bool submit_waits = false;
  bool reuse_scratch = true;         // InstanceContext's
  bool placed_by_lifetime = false;   // InstanceContext's
  std::uint32_t lifetime_fill = 0;   // InstanceContext's
  ir::Hash render_epoch;
};

/// One frame. What it points at outlives every flight of it.
struct Subject {
  std::string name;
  const Graph* graph = nullptr;
  const void* data = nullptr;                                // InstanceContext::frame
  std::function<const void*(std::int32_t offset)> data_at;  // InstanceContext::frame_at
  CapacityTable* capacities = nullptr;                       // InstanceContext::capacities
  std::vector<InstanceContext::Context> contexts = {};       // InstanceContext's
};

/// Holds the delivery of what is submitted with it: every segment's hook waits while it is closed, and the layer settles
/// a product only once its submission's hooks have returned. It cannot hang a run: it opens when it goes out of scope,
/// and by itself after kGateMost, which it then reports (`expired`). Close it only once every frame behind it has its
/// room (Flight::takeRoom), since nothing the held submissions would give back comes back meanwhile.
inline constexpr std::chrono::milliseconds kGateMost{30'000};
class Gate {
 public:
  Gate() = default;
  Gate(const Gate&) = delete;
  Gate& operator=(const Gate&) = delete;
  ~Gate() { open(); }
  void open();
  void pass();  // a hook's: returns once open
  bool expired() const;

 private:
  mutable std::mutex m_;
  std::condition_variable cv_;
  bool open_ = false, expired_ = false;
};

/// The wait for room of a request made while a Gate is closed (Flight::recordUnits's `within`).
inline constexpr std::chrono::milliseconds kBehindTheGate{2'000};

/// The members picked, by kind; a kind it does not name takes its first runnable one. A flight whose instance settles a
/// kind on another member than its pick, or lowers another, fails by name.
using Picks = std::map<std::string, std::string>;

/// What the resolver was asked for a product and answered, in the order asked.
struct Answered {
  std::uint32_t product = 0;  // the plan's (~0u: a key no product of the plan has)
  std::string kind, place;    // its node's
  std::int32_t frame = 0;     // its node's frame, from the host's
  ir::Hash key;
  Answer answer = Answer::Keep;
  bool elidable = false;                    // ProductRequest::elidable
  std::vector<std::uint32_t> asked_split;   // ProductRequest::split
  std::vector<std::uint32_t> stored_split;  // the split the product is bound at (the request's where it was published)
  bool elided = false;                      // ProductAnswer::elided
  bool hosted = false;                      // Instance::hosts
  std::weak_ptr<gpu::Product> held;         // Read and Publish: the product bound
};

/// A product one unit reads and another recording, or another unit, produces: none for one the unit hosts.
struct BoundRead {
  std::uint32_t unit = 0, product = 0;
  std::weak_ptr<gpu::Product> held;  // the one its slot is bound to, whatever the resolver was told
  gpu::ProductState at_record = gpu::ProductState::Empty;  // when the unit was recorded
  gpu::ProductState at_submit = gpu::ProductState::Empty;  // just after the frame was submitted
};

/// One frame through the layer, a stage at a time, so that a caller decides what is recorded and submitted while what is
/// in flight. Each stage returns whether it held; the first that does not leaves `error` and ends the flight. Every
/// segment of every unit goes in one submission. A flight that goes away first completes what it submitted.
class Flight {
 public:
  Flight(const Bench& bench, const Subject& subject, Resolver& resolver, Tuning tuning = {}, Picks picks = {});
  Flight(const Flight&) = delete;
  Flight& operator=(const Flight&) = delete;
  ~Flight();

  bool instantiate();  // plans the frame and asks the resolver
  bool takeRoom();     // a frame per unit (no loans), and prepares every unit whose reads are being produced already
  /// Prepares the rest and records every unit. `within` bounds the wait for room of each request: a caller with a Gate
  /// closed bounds it, since what it holds may be the room asked for.
  bool recordUnits(std::chrono::milliseconds within = std::chrono::milliseconds(10'000));
  /// Submits every unit's every segment in one submission. With `gate`, its hooks pass through it first.
  bool submit(Gate* gate = nullptr);
  bool land();  // waits (or settles the trace device), takes the picture and lets the frames go
  /// All five, in order.
  bool run();

  const std::string& error() const { return error_; }
  const std::vector<std::uint8_t>& picture() const { return picture_; }  // the output root's bytes, once landed
  const std::vector<Answered>& answered() const { return answered_; }
  const std::vector<BoundRead>& reads() const { return reads_; }
  const Plan* plan() const { return plan_.get(); }
  const ResolvedPreset* preset() const { return preset_ ? &*preset_ : nullptr; }
  const Canonical& canonical() const { return canonical_; }
  const Instance* instance() const { return made_.instance ? &*made_.instance : nullptr; }
  gpu::Serial serial() const { return serial_; }

  const Answered* of(std::uint32_t product) const;    // null: not asked
  std::size_t count(Answer answer) const;             // of the products it asked for
  bool takes(const std::string& fused_form) const;
  /// Whether a work of the instance makes the product, or elides it in a fused form.
  bool makes(std::uint32_t product) const;
  /// The kinds its units' works make, a unit after another ("g.source g.mad.h16 | g.fuse.F1 g.encode").
  std::string made() const;

 private:
  class Log;
  class Pick;
  struct Taken;
  bool fail(std::string what);
  void drop();

  const Bench& bench_;
  const Subject& subject_;
  Resolver& resolver_;
  Tuning tuning_;
  Picks picks_;
  std::string error_;
  std::optional<ResolvedPreset> preset_;
  Canonical canonical_;
  std::shared_ptr<const Plan> plan_;
  std::unique_ptr<Log> log_;
  std::unique_ptr<Pick> pick_;
  InstanceContext ctx_;
  Instantiated made_;
  std::vector<std::shared_ptr<gpu::Frame>> frames_;
  std::vector<std::shared_ptr<gpu::Recording>> recordings_;
  std::vector<char> prepared_;
  std::vector<std::vector<std::uint32_t>> roots_;  // per unit, the output root's slots in part order
  std::shared_ptr<Taken> taken_;
  gpu::Serial serial_ = 0;
  std::vector<Answered> answered_;
  std::vector<BoundRead> reads_;
  std::vector<std::uint8_t> picture_;
};

/// The key a subject's product is asked for by (ProductRequest::key), under a flight's plan and preset.
ir::Hash key_of(const Bench& bench, const Subject& subject, const Flight& flight, std::uint32_t product);

/// The control's resolver: for a key in `lies` it answers Read with the product and split given, whatever they hold;
/// for any other it is `store`.
class Substitute final : public Resolver {
 public:
  explicit Substitute(Resolver& store) : store_(&store) {}
  Resolution resolve(const ProductRequest& request) override;
  std::map<ir::Hash, Resolution> lies;

 private:
  Resolver* store_;
};

/// A fused form and what it is compared over.
struct Case {
  std::string form;  // FusedForm::id
  Subject frame;     // holds a match of the form that elides a shared product
  Subject other;     // the same plan, each of those products another one, and another picture
  std::vector<std::string> unfit = {};  // the members that are for other frames than this: they are not picked
};

struct Compared {
  std::vector<std::string> failures;                 // empty: every rule above held
  std::vector<std::vector<std::uint8_t>> pictures;   // every run's but the controls', in order: what an oracle or a
                                                     // poison pass compares
  std::uint32_t frames = 0;                          // run
  std::uint32_t read = 0, published = 0, kept = 0;   // answers over all of them
  std::vector<std::string> lines;                    // a line a case, for the log
};

/// The fused forms of `registry` that run on `cls` and elide a product of a shared kind.
std::vector<std::string> forms_across_shared(const RegistrySnapshot& registry, gpu::DeviceClass cls);

/// The comparison above over `cases`.
Compared compare_forms(const Bench& bench, std::span<const Case> cases);

}  // namespace palladion::graph::check::reuse
