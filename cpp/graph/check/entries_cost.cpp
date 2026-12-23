// graph-entries-cost: the host time of the two calls kept entries would add to a frame (N3's plan, "Kept entries",
// "To measure first"). A measuring tool, in no job and no test: it passes or fails no time.
//   EntriesCostBatch   one batch call of a node, against a stand-in for the store's index (entries_index.h): no GPU
//   EntriesCostPages   a page made and dropped each frame, a steady loop on a device: the call, the drop, the free the
//                      reclaim step makes, what a frame that writes the page takes beyond one that writes the frame's
//                      own memory, and the same for memory the layer keeps for reuse
// Every figure is host time in microseconds, the median of a row's samples, then its 90th and 99th percentiles and its
// largest.
#include <gtest/gtest.h>
#ifdef __linux__
#include <sched.h>
#endif

#include <array>
#include <atomic>
#include <barrier>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <random>
#include <set>
#include <string>
#include <thread>

#include "entries_index.h"
#include "graph_open.h"
#include "take.h"

namespace palladion::graph::check {
namespace {

namespace testkit = palladion::gpu::testkit;
using Clock = std::chrono::steady_clock;

struct Row {
  std::vector<std::uint64_t> ns;
  void add(std::uint64_t v) { ns.push_back(v); }
  std::string text() {
    if (ns.empty()) return "none";
    std::sort(ns.begin(), ns.end());
    const auto at = [&](std::size_t percent) { return double(ns[std::min(ns.size() - 1, ns.size() * percent / 100)]) / 1e3; };
    char b[128];
    std::snprintf(b, sizeof b, "%.1f (p90 %.1f, p99 %.1f, max %.1f)", at(50), at(90), at(99), double(ns.back()) / 1e3);
    return b;
  }
};

/// The frame loop's pool when nobody names a count (render/loop/engine.cpp, defaultPoolThreads and usableCpus).
std::uint32_t loopThreads() {
  std::uint32_t cpus = std::thread::hardware_concurrency();
#ifdef __linux__
  if (cpu_set_t set; sched_getaffinity(0, sizeof set, &set) == 0) cpus = std::uint32_t(CPU_COUNT(&set));
#endif
  return cpus > 6 ? cpus - 3 : 3;
}

/// `n` threads that start each round together, by spinning: a thread that slept would be timed waking.
void together(std::uint32_t n, std::uint32_t rounds, const std::function<void(std::uint32_t)>& before,
              const std::function<void(std::uint32_t)>& timed, const std::function<void(std::uint32_t)>& after) {
  std::atomic<std::uint32_t> ready{0}, done{0};
  std::vector<std::thread> threads;
  for (std::uint32_t t = 0; t < n; ++t)
    threads.emplace_back([&, t] {
      for (std::uint32_t r = 0; r < rounds; ++r) {
        before(t);
        ready.fetch_add(1);
        while (ready.load() < n * (r + 1)) {}
        timed(t);
        done.fetch_add(1);
        while (done.load() < n * (r + 1)) {}
        after(t);
      }
    });
  for (std::thread& t : threads) t.join();
}

// ---- The batch call --------------------------------------------------------------------------------------------------

using entries::Ask;

ir::Hash key_of(std::uint64_t n) {
  ir::Hash h;
  std::uint64_t x = n + 1;
  for (std::size_t i = 0; i < 4; ++i) {  // splitmix64
    std::uint64_t z = (x += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull, z = (z ^ (z >> 27)) * 0x94d049bb133111ebull, z ^= z >> 31;
    std::memcpy(h.bytes.data() + i * 8, &z, 8);
  }
  return h;
}

struct Batch {
  std::uint32_t keys = 350, population = 100'000, pages = 16;
  double found = 1;
};

/// The index full of other content, in pages of 100 entries, and a frame's `keys` of which `found` lie in `pages`.
template <class Index>
struct World {
  Batch b;
  entries::Store<Index> store;
  std::vector<std::unique_ptr<entries::Page>> pages;
  std::vector<Ask> present;
  std::uint64_t next = 0;
  explicit World(const Batch& batch) : b(batch), store(b.population + 32 * b.keys) {
    const auto page = [&] {
      pages.push_back(std::make_unique<entries::Page>());
      pages.back()->product = std::make_shared<int>(0), pages.back()->trusted = true;
      return pages.back().get();
    };
    std::vector<entries::Page*> mine;
    for (std::uint32_t i = 0; i < b.pages; ++i) mine.push_back(page());
    const std::uint32_t have = std::uint32_t(b.found * b.keys + 0.5);
    // Spread among what else the index holds, as entries of one frame made at different times are.
    std::vector<std::uint32_t> offsets(b.pages, 0);
    std::mt19937 rng(7);
    entries::Page* other = nullptr;
    std::uint32_t in_other = 0;
    for (std::uint32_t i = 0, placed = 0; i < b.population; ++i) {
      const ir::Hash k = key_of(next++);
      if (placed < have && i * std::uint64_t(have) >= placed * std::uint64_t(b.population)) {
        const std::uint32_t p = placed < b.pages ? placed : rng() % b.pages;
        store.index.insert(k, {mine[p], offsets[p], 4096, 0});
        offsets[p] += 4096, ++placed;
        present.push_back({k, 4096});
      } else {
        if (!other || in_other == 100) other = page(), in_other = 0;
        store.index.insert(k, {other, in_other++ * 4096, 4096, 0});
      }
    }
  }
};

/// One caller: its frame's keys (the present ones, and missing ones of its own), its page and its scratch.
template <class Index>
struct Caller {
  World<Index>& w;
  std::vector<Ask> asks;
  std::vector<ir::Hash> missing;
  entries::Page mine;
  entries::Scratch scratch;
  entries::Answer answer;
  std::vector<char> cache;
  std::uint64_t attempt = 0;
  Row call, locked, forgot;
  std::string wrong;
  Caller(World<Index>& world, std::uint32_t id, std::size_t evict) : w(world), asks(w.present), cache(evict, 1) {
    for (std::uint64_t i = asks.size(); i < w.b.keys; ++i) {
      asks.push_back({key_of((std::uint64_t(id) + 1) << 40 | i), 4096});
      missing.push_back(asks.back().key);
    }
    std::shuffle(asks.begin(), asks.end(), std::mt19937(id));
    mine.product = std::make_shared<int>(0);
  }
  /// The frame's other work: the caches hold something else when the call comes.
  void evict() {
    for (std::size_t i = 0; i < cache.size(); i += 64) ++cache[i];
  }
  void run() {
    const auto t0 = Clock::now();
    w.store.batch(++attempt, asks, mine, scratch, answer);
    call.add(entries::ns_since(t0));
    locked.add(answer.locked_ns);
  }
  /// The answers checked, and the index put back as it was.
  void settle() {
    const std::uint32_t have = std::uint32_t(w.present.size());
    const bool gather = w.b.pages > entries::kNodePages;
    if (answer.table.size() != asks.size() || answer.found + answer.made + answer.local != asks.size() ||
        answer.held.size() > entries::kNodePages || (!gather && (answer.found != have || answer.local)) ||
        (gather && answer.held.size() != entries::kGatherKeeps))
      wrong = "found " + std::to_string(answer.found) + ", made " + std::to_string(answer.made) + ", local " +
              std::to_string(answer.local) + " in " + std::to_string(answer.held.size()) + " pages";
    if (gather) {
      std::lock_guard<std::mutex> l(w.store.m);
      for (const Ask& a : w.present) w.store.index.find(a.key)->remaker = 0;
    }
    if (!missing.empty()) {
      const auto t0 = Clock::now();
      w.store.forget(missing);
      forgot.add(entries::ns_since(t0));
    }
  }
};

template <class Index>
void batch_row(const Batch& b) {
  World<Index> w(b);
  constexpr std::size_t kEvict = std::size_t(64) << 20;
  const std::uint32_t threads = loopThreads();
  std::string line;
  {
    Caller<Index> c(w, 0, kEvict);
    for (int i = 0; i < 400; ++i) c.run(), c.settle();
    line += "again at once " + c.call.text();
    c.call = c.locked = c.forgot = {};
    for (int i = 0; i < 200; ++i) c.evict(), c.run(), c.settle();
    ASSERT_EQ(c.wrong, "");
    line += "; after other work " + c.call.text() + ", locked " + c.locked.text();
    if (!c.missing.empty()) line += "; its entries forgotten " + c.forgot.text();
  }
  std::vector<std::unique_ptr<Caller<Index>>> all;
  for (std::uint32_t t = 0; t < threads; ++t) all.push_back(std::make_unique<Caller<Index>>(w, t, kEvict / 2));
  together(threads, 60, [&](std::uint32_t t) { all[t]->evict(); }, [&](std::uint32_t t) { all[t]->run(); },
           [&](std::uint32_t t) { all[t]->settle(); });
  Row call, locked;
  for (auto& c : all) {
    ASSERT_EQ(c->wrong, "");
    call.ns.insert(call.ns.end(), c->call.ns.begin(), c->call.ns.end());
    locked.ns.insert(locked.ns.end(), c->locked.ns.begin(), c->locked.ns.end());
  }
  line += "; " + std::to_string(threads) + " threads at once " + call.text() + ", locked " + locked.text();
  std::printf("entries-cost batch, %s, %u keys, %.0f%% found in %u pages, %u entries kept: us %s\n", Index::kName,
              b.keys, b.found * 100, b.pages, b.population, line.c_str());
  std::fflush(stdout);
}

template <class Index>
void batch_rows() {
  for (const std::uint32_t keys : {350u, 1000u}) {
    for (const std::uint32_t population : {10'000u, 100'000u})
      for (const double found : {1.0, 0.5, 0.0}) batch_row<Index>({keys, population, 16, found});
    batch_row<Index>({keys, 100'000, 1, 1});
    batch_row<Index>({keys, 100'000, 40, 1});  // too many pages: one attempt gathers
  }
}
TEST(EntriesCostBatch, Map) { batch_rows<entries::MapIndex>(); }
TEST(EntriesCostBatch, Flat) { batch_rows<entries::FlatIndex>(); }

// ---- Making a page ---------------------------------------------------------------------------------------------------

enum class Made { Nothing, Page, Range };  // what a frame makes: nothing, a product, a resident range
struct Pages {
  Made made = Made::Page;
  std::uint64_t bytes = 0;  // the largest size; a varying row takes sizes above half of it
  bool varying = false, classes = false;
  std::uint32_t reads = 0;  // pages a frame binds to read (Made::Nothing)
  std::uint32_t alive = 0;  // pages of 64 KB the device holds beside the frames, made before the first
  std::uint32_t held = 16, window = 4;  // the last pages kept alive, and the frames in flight
};

/// Four sizes a doubling: 1, 1.25, 1.5 and 1.75 times a power of two, so a page wastes at most a fifth.
std::uint64_t size_class(std::uint64_t n) {
  std::uint64_t p = 1;
  while (p * 2 <= n) p *= 2;
  for (std::uint64_t q = 4; q < 8; ++q)
    if (p / 4 * q >= n) return p / 4 * q;
  return p * 2;
}

/// The frame's graph: a fill of `bytes` between two timestamps, into a product or the frame's own memory, then one pass
/// that reads `reads` pages.
gpu::PassGraph frame_graph(std::uint64_t bytes, bool product, const std::vector<std::uint64_t>& reads) {
  gpu::PassGraph g;
  const auto pass = [&](gpu::PassKind k, std::vector<gpu::UseDecl> uses) {
    g.passes.push_back({k, std::uint32_t(g.uses.size()), std::uint32_t(uses.size()), 0});
    g.uses.insert(g.uses.end(), uses.begin(), uses.end());
  };
  gpu::SlotDecl s;
  s.bytes = bytes;
  if (product) s.own = gpu::Ownership::SharedDerived, s.produced = true;
  else s.key = 1;
  g.slots.push_back(s);
  pass(gpu::PassKind::Timestamp, {});
  pass(gpu::PassKind::Fill, {{0, gpu::Access::Write, gpu::kStageCopy}});
  pass(gpu::PassKind::Timestamp, {});
  std::vector<gpu::UseDecl> uses;
  for (const std::uint64_t n : reads) {
    gpu::SlotDecl r;
    r.own = gpu::Ownership::SharedDerived, r.bytes = n;
    uses.push_back({std::uint32_t(g.slots.size()), gpu::Access::Read, gpu::kStageCompute});
    g.slots.push_back(r);
  }
  if (!uses.empty()) pass(gpu::PassKind::Compute, uses);
  g.lists = {{0, std::uint32_t(g.passes.size())}};
  g.segments = {{0, 1}};
  return g;
}

struct InFlight {
  std::shared_ptr<gpu::Frame> frame;
  std::shared_ptr<gpu::Recording> rec;
  gpu::Serial serial = 0;
};

/// `kFrames` frames, one every kPeriod, p.window in flight, each making what `p` says and keeping the last p.held of
/// them. `reclaims`: the device has no reclaim thread, and the loop runs the step itself after the drop, timed.
constexpr std::uint32_t kFrames = 240, kWarm = 40;
constexpr std::chrono::microseconds kPeriod{2000};

void pages_row(gpu::Device& d, const Pages& p, bool reclaims) {
  Row make, drop, step, record, encode, submit, gpu;
  std::deque<InFlight> flying;
  std::deque<std::shared_ptr<gpu::Product>> pages;
  std::deque<std::shared_ptr<gpu::ResidentRange>> ranges;
  std::mt19937_64 rng(11);
  std::string error;
  bool counted = false;
  std::set<std::uint64_t> sizes;
  const auto land = [&](bool keep) {
    InFlight f = std::move(flying.front());
    flying.pop_front();
    d.wait(f.serial);
    if (keep) {
      const Measured<std::uint64_t> t = readBracket("the fill", BracketKind::Work, *f.rec, 0, 2, gpu::kTimestampNotYet);
      if (t.value) gpu.add(*t.value);
      else if (d.facts().timestamps && error.empty()) error = t.error;
    }
    f.rec.reset();
    f.frame->release();
  };
  // One frame that writes `bytes` into `page`, or into its own memory, and binds `read` to read.
  const auto frame = [&](std::uint64_t bytes, const std::shared_ptr<gpu::Product>& page,
                         const std::vector<std::shared_ptr<gpu::Product>>& read, bool keep) {
    std::vector<std::uint64_t> n(read.size(), p.bytes);
    const gpu::PassGraph g = frame_graph(bytes, page != nullptr, n);
    gpu::Bindings b;
    b.slots.resize(g.slots.size());
    b.slots[0].product = page;
    for (std::size_t i = 0; i < read.size(); ++i) b.slots[i + 1].product = read[i];
    Admitted a = admitWaiting(d, d.frameBudget(), d.need(g), "the page frame");
    if (!a.frame) return void(error = a.error);
    const Readmit again{&d.frameBudget(), d.need(g), nullptr, {}};
    const auto t0 = Clock::now();
    Recorded r = recordWaiting(d, a.frame, g, b, {}, "the page frame", &again);
    const std::uint64_t recorded = entries::ns_since(t0);
    if (!r.rec) return void(error = r.error);
    if (keep && (a.waits || r.waits)) error = "a timed frame waited for room";
    const auto t1 = Clock::now();
    gpu::List* l = r.rec->list(0);
    l->timestamp(0), l->fill(1, 0, bytes, 0x5a5a5a5a), l->timestamp(2);
    if (!read.empty()) {
      gpu::PassEncoder* e = l->compute(3);
      if (e) e->end();
    }
    if (!l->end()) return void(error = "the list did not end: " + r.rec->refusal());
    const std::uint64_t encoded = entries::ns_since(t1);
    const gpu::SegmentRef ref{r.rec, 0};
    const auto t2 = Clock::now();
    const gpu::Serial serial = d.submit({&ref, 1});
    const std::uint64_t submitted = entries::ns_since(t2);
    if (!serial) return void(error = "not submitted: " + r.rec->refusal());
    if (keep) record.add(recorded), encode.add(encoded), submit.add(submitted);
    flying.push_back({std::move(a.frame), std::move(r.rec), serial});
  };
  const auto product = [&](std::uint64_t n) {
    return d.product(d.derivedBudget(), {{gpu::SlotKind::Bytes, n, {}, "page"}}, "page");
  };
  std::vector<std::shared_ptr<gpu::Product>> read;
  for (std::uint32_t i = 0; i < p.reads && error.empty(); ++i) {  // written once, then read by every frame
    read.push_back(product(p.bytes));
    if (!read.back()->refusal().empty()) error = read.back()->refusal();
    else frame(p.bytes, read.back(), {}, false);
    if (error.empty()) land(false);
  }
  std::vector<std::shared_ptr<gpu::Product>> alive;
  Row filling;
  for (std::uint32_t i = 0; i < p.alive && error.empty(); ++i) {
    const auto t0 = Clock::now();
    alive.push_back(product(65536));
    const std::uint64_t ns = entries::ns_since(t0);
    if (i + 1000 >= p.alive) filling.add(ns);
    if (!alive.back()->refusal().empty())
      error = "page " + std::to_string(i + 1) + " kept alive: " + alive.back()->refusal();
  }
  auto due = Clock::now();
  for (std::uint32_t i = 0; i < kFrames && error.empty(); ++i) {
    while (Clock::now() < due) {}
    due = std::max(due + kPeriod, Clock::now());
    const bool keep = i >= kWarm;
    if (keep && !counted) testkit::resetDriverCounts(), counted = true;
    if (flying.size() == p.window) land(i >= kWarm + p.window);
    std::uint64_t n = p.bytes;
    if (p.varying) n = (p.bytes / 2 + 1 + rng() % (p.bytes / 2) + 255) & ~std::uint64_t(255);
    if (p.classes) n = size_class(n);
    std::shared_ptr<gpu::Product> page;
    const auto t0 = Clock::now();
    if (p.made == Made::Page) page = product(n);
    if (p.made == Made::Range) ranges.push_back(d.allocate(d.residentBudget(), n, "range"));
    if (keep && p.made != Made::Nothing) make.add(entries::ns_since(t0)), sizes.insert(n);
    if (page && !page->refusal().empty()) error = page->refusal();
    if (p.made == Made::Range && !ranges.back()->refusal().empty()) error = ranges.back()->refusal();
    if (!error.empty()) break;
    frame(p.made == Made::Page ? n : p.reads ? 65536 : p.bytes, page, read, keep);
    if (page) pages.push_back(std::move(page));
    if (pages.size() > p.held || ranges.size() > p.held) {
      const auto t1 = Clock::now();
      if (pages.size() > p.held) pages.pop_front();
      else ranges.pop_front();
      if (keep) drop.add(entries::ns_since(t1));
      if (reclaims) {
        const auto t2 = Clock::now();
        const gpu::Reclaimed r = d.reclaim();
        if (keep && r.freed()) step.add(entries::ns_since(t2));
      }
    }
  }
  const testkit::DriverCounts c = testkit::driverCounts();
  while (!flying.empty()) land(false);
  ASSERT_EQ(error, "");
  std::uint64_t memory = 0;
  for (std::size_t r = 0; r < testkit::kRoles; ++r) memory += c.madeOf[std::size_t(testkit::DriverClass::Memory)][r];
  const char* what = p.reads                    ? "own memory, reading 16 pages"
                     : p.made == Made::Nothing  ? "own memory"
                     : p.made == Made::Page     ? "a page"
                                                : "own memory, and a resident range";
  std::printf("entries-cost pages, %s, %llu KB%s, %s: ", testkit::executor().c_str(),
              (unsigned long long)(p.bytes >> 10), !p.varying ? "" : p.classes ? " varying, in classes" : " varying",
              what);
  if (p.alive)
    std::printf("%u more pages alive, each an allocation, the last thousand made %s; ", p.alive, filling.text().c_str());
  if (p.made != Made::Nothing)
    std::printf("made %s, dropped %s, %llu device allocations for %zu made (%zu sizes); ", make.text().c_str(),
                drop.text().c_str(), (unsigned long long)memory, make.ns.size(), sizes.size());
  if (reclaims) std::printf("freed by the reclaim step %s; ", step.text().c_str());
  std::printf("frame: record %s, encode %s, submit %s; GPU fill %s\n", record.text().c_str(), encode.text().c_str(),
              submit.text().c_str(), gpu.text().c_str());
  std::fflush(stdout);
}

constexpr std::array<std::uint64_t, 6> kSizes = {64 << 10, 256 << 10, 1 << 20, 4 << 20, 16 << 20, 32 << 20};

gpu::DeviceOptions page_options(bool thread) {
  gpu::DeviceOptions o = graphCheckOptions();
  o.reclaimThread = thread;
  o.budgets.derived = o.budgets.resident = std::uint64_t(1) << 30;
  return o;
}

#define PLD_ENTRIES_DEVICE(d, thread)      \
  PLD_GRAPH_OPEN(d, page_options(thread)); \
  ASSERT_TRUE(testkit::unvalidated(*d))

// The device as the frame loop opens it: a reclaim thread of its own frees what is dropped, beside the frames.
TEST(EntriesCostPages, Steady) {
  PLD_ENTRIES_DEVICE(d, true);
  for (int pass = 0; pass < 2; ++pass)
    for (const std::uint64_t n : kSizes) {
      pages_row(*d, {Made::Nothing, n}, false);
      pages_row(*d, {Made::Page, n}, false);
      pages_row(*d, {Made::Page, n, true}, false);
      pages_row(*d, {Made::Page, n, true, true}, false);
    }
  EXPECT_TRUE(testkit::noErrors(*d));
}

// Resident byte ranges beside the pages of Steady: both are kept for the next of their size class (gpu.h, "Release").
// Sizes as they come, then rounded up to classes here. Each row has a device of its own, and says what it kept.
TEST(EntriesCostPages, KeptForReuse) {
  for (const std::uint64_t n : kSizes)
    for (const bool classes : {false, true}) {
      PLD_ENTRIES_DEVICE(d, true);
      pages_row(*d, {Made::Range, n, true, classes}, false);
      if (HasFatalFailure()) return;
      const gpu::Outstanding o = d->outstanding();
      std::printf("entries-cost pages, kept for reuse at that row's end: %llu ranges, %.0f MB\n",
                  (unsigned long long)o.spareRanges, double(o.spareBytes) / double(1 << 20));
      EXPECT_TRUE(testkit::noErrors(*d));
    }
}

// The free itself, which the reclaim thread makes otherwise: on the loop's thread, timed.
TEST(EntriesCostPages, Freed) {
  PLD_ENTRIES_DEVICE(d, false);
  for (const std::uint64_t n : kSizes) pages_row(*d, {Made::Page, n}, true);
  EXPECT_TRUE(testkit::noErrors(*d));
}

// Pages the size of a whole picture's products, fresh, with few alive: at most five, 1.3 GB.
TEST(EntriesCostPages, Large) {
  for (const bool thread : {true, false}) {
    gpu::DeviceOptions o = page_options(thread);
    o.budgets.derived = std::uint64_t(2) << 30;
    PLD_GRAPH_OPEN(d, o);
    ASSERT_TRUE(testkit::unvalidated(*d));
    for (const std::uint64_t n : {std::uint64_t(128) << 20, std::uint64_t(256) << 20})
      pages_row(*d, {Made::Page, n, false, false, 0, 0, 2, 2}, !thread);
    EXPECT_TRUE(testkit::noErrors(*d));
  }
}

// What the layer keeps while frames are in flight, when no size comes back: one range a frame, of a size of its own and
// dropped 16 frames later, until the device refuses one, 14 GB are kept or 1,500 frames have passed (36 GB asked for in
// all: a layer that bounds what it keeps ends there). Then what the refusal's sweep gives back, with the frames still in
// flight, and whether the same request is served. By hand, on a card held alone: never on a Mac, whose memory this is.
TEST(EntriesCostPages, KeptUntilRefused) {
  if (testkit::appleGpu()) GTEST_SKIP() << "takes the machine's own memory";
  PLD_ENTRIES_DEVICE(d, true);
  constexpr std::uint64_t kEnough = std::uint64_t(14) << 30;
  std::deque<std::shared_ptr<gpu::ResidentRange>> live;
  std::uint64_t live_bytes = 0;
  const gpu::PassGraph g = frame_graph(65536, false, {});
  std::deque<InFlight> flying;
  const auto frame = [&] {
    Admitted a = admitWaiting(*d, d->frameBudget(), d->need(g), "the kept frame");
    if (!a.frame) return a.error;
    const Readmit again{&d->frameBudget(), d->need(g), nullptr, {}};
    Recorded r = recordWaiting(*d, a.frame, g, {}, {}, "the kept frame", &again);
    if (!r.rec) return r.error;
    gpu::List* l = r.rec->list(0);
    l->timestamp(0), l->fill(1, 0, 65536, 1), l->timestamp(2), l->end();
    const gpu::SegmentRef ref{r.rec, 0};
    const gpu::Serial serial = d->submit({&ref, 1});
    if (!serial) return r.rec->refusal();
    flying.push_back({std::move(a.frame), std::move(r.rec), serial});
    if (flying.size() > 2) d->wait(flying.front().serial), flying.pop_front();
    return std::string();
  };
  const auto print = [&](const char* when, std::uint32_t frames) {
    const gpu::Outstanding o = d->outstanding();
    const testkit::Reclaim s = testkit::reclaim(*d);
    std::printf("entries-cost kept, %s, %s after %u frames: kept %.0f MiB in %llu ranges, live %.0f MiB in %zu, resident "
                "budget %.0f of %.0f MiB; reclaim steps %llu, frees under pressure %llu; frames in flight %u\n",
                testkit::executor().c_str(), when, frames, double(o.spareBytes) / double(1 << 20),
                (unsigned long long)o.spareRanges, double(live_bytes) / double(1 << 20), live.size(),
                double(d->residentBudget().used()) / double(1 << 20), double(d->residentBudget().limit()) / double(1 << 20),
                (unsigned long long)s.runs, (unsigned long long)s.pressureFrees, s.framesInFlight);
    std::fflush(stdout);
  };
  std::uint32_t i = 0;
  for (;; ++i) {
    ASSERT_EQ(frame(), "");
    const std::uint64_t n = (std::uint64_t(24) << 20) + std::uint64_t(i) * 256;
    auto range = d->allocate(d->residentBudget(), n, "range");
    if (!range->refusal().empty()) {
      const std::string why = range->refusal();
      print("REFUSED", i);
      std::printf("entries-cost kept: refused %.1f MiB: %s\n", double(n) / double(1 << 20), why.c_str());
      std::uint32_t tries = 0;
      for (; tries < 200 && !range->refusal().empty(); ++tries) {
        ASSERT_EQ(frame(), "");
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        const gpu::Lineage lineage = range->refused().lineage();
        range = d->allocate(d->residentBudget(), n, "range", lineage);
      }
      print(range->refusal().empty() ? "served on a retry" : "still refused", i);
      std::printf("entries-cost kept: asked again %u times, 5 ms apart\n", tries);
      break;
    }
    live.push_back(std::move(range)), live_bytes += n;
    if (live.size() > 16) live_bytes -= live.front()->bytes(), live.pop_front();
    if (i % 100 == 99) print("going on", i + 1);
    if (d->outstanding().spareBytes > kEnough || i == 1499) {
      print("stopped, never refused", i + 1);
      break;
    }
  }
  while (!flying.empty()) d->wait(flying.front().serial), flying.pop_front();
}

// What the driver's frees and makes cost a submit beside them: kWorkers threads, each a frame every 2 ms (2,000 a second
// in all) that makes a page, writes it, submits and lets go of the page of two frames before, so that a make, a free and
// a submit meet at any moment. The threads stop together every kRound frames.
enum class Frees {
  None,    // no pages: each frame writes 64 KB of its own memory
  Beside,  // the reclaim thread frees each page as it is let go
  Apart,   // no reclaim thread: the frees wait for the stop, when no thread is in a submit
  AtOnce,  // each thread keeps a round's pages and lets go of them together, a sweep beside the others' submits
};
constexpr std::uint32_t kWorkers = 4, kRound = 8, kRounds = 60, kWarmRounds = 6;

void submits_row(gpu::Device& d, std::uint64_t bytes, Frees frees) {
  struct Worker {
    std::deque<std::pair<InFlight, std::shared_ptr<gpu::Product>>> flying;
    std::vector<std::shared_ptr<gpu::Product>> kept;
    Row submit, make;
    std::string error;
  };
  std::vector<Worker> workers(kWorkers);
  Clock::time_point start = Clock::now();
  Row stop;
  std::atomic<bool> failed{false};
  std::barrier sync(kWorkers, [&]() noexcept {
    if (frees == Frees::Apart) {
      const auto t0 = Clock::now();
      d.reclaim();
      stop.add(entries::ns_since(t0));
    }
    start = Clock::now();
  });
  const std::uint64_t written = frees == Frees::None ? 65536 : bytes;
  const auto work = [&](std::uint32_t t) {
    Worker& w = workers[t];
    const gpu::PassGraph g = frame_graph(written, frees != Frees::None, {});
    const auto land = [&] {
      d.wait(w.flying.front().first.serial);
      if (frees == Frees::AtOnce) w.kept.push_back(std::move(w.flying.front().second));
      w.flying.pop_front();  // the recording and the frame, then the page's last hold
    };
    const auto frame = [&](bool keep) -> std::string {
      std::shared_ptr<gpu::Product> page;
      if (frees != Frees::None) {
        const auto t0 = Clock::now();
        page = d.product(d.derivedBudget(), {{gpu::SlotKind::Bytes, bytes, {}, "page"}}, "page");
        if (keep) w.make.add(entries::ns_since(t0));
        if (!page->refusal().empty()) return page->refusal();
      }
      gpu::Bindings b;
      b.slots.resize(g.slots.size());
      b.slots[0].product = page;
      Admitted a = admitWaiting(d, d.frameBudget(), d.need(g), "the submitting frame");
      if (!a.frame) return a.error;
      const Readmit again{&d.frameBudget(), d.need(g), nullptr, {}};
      Recorded rec = recordWaiting(d, a.frame, g, b, {}, "the submitting frame", &again);
      if (!rec.rec) return rec.error;
      gpu::List* l = rec.rec->list(0);
      l->timestamp(0), l->fill(1, 0, written, 1), l->timestamp(2);
      if (!l->end()) return "the list did not end: " + rec.rec->refusal();
      const gpu::SegmentRef ref{rec.rec, 0};
      const auto t1 = Clock::now();
      const gpu::Serial serial = d.submit({&ref, 1});
      if (keep) w.submit.add(entries::ns_since(t1));
      if (!serial) return "not submitted: " + rec.rec->refusal();
      w.flying.push_back({{std::move(a.frame), std::move(rec.rec), serial}, std::move(page)});
      if (w.flying.size() > 2) land();
      return {};
    };
    for (std::uint32_t round = 0; round < kRounds; ++round) {
      sync.arrive_and_wait();
      for (std::uint32_t i = 0; i < kRound && !failed; ++i) {
        const auto due = start + i * kPeriod + t * kPeriod / kWorkers;
        while (Clock::now() < due) {}
        if (frees == Frees::AtOnce && i == kRound / 2) w.kept.clear();
        w.error = frame(round >= kWarmRounds);
        if (!w.error.empty()) failed = true;
      }
    }
    while (!w.flying.empty()) land();
  };
  std::vector<std::thread> threads;
  for (std::uint32_t t = 0; t < kWorkers; ++t) threads.emplace_back(work, t);
  for (std::thread& t : threads) t.join();
  Row submit, make;
  for (Worker& w : workers) {
    ASSERT_EQ(w.error, "");
    submit.ns.insert(submit.ns.end(), w.submit.ns.begin(), w.submit.ns.end());
    make.ns.insert(make.ns.end(), w.make.ns.begin(), w.make.ns.end());
  }
  workers.clear();
  if (frees == Frees::Apart) d.reclaim();
  std::size_t slow = 0;
  for (const std::uint64_t ns : submit.ns) slow += ns > 100'000;
  const char* what = frees == Frees::None     ? "no pages"
                     : frees == Frees::Beside ? "frees beside"
                     : frees == Frees::Apart  ? "frees held apart"
                                              : "8 frees a thread at once";
  std::printf("entries-cost submits, %s, %llu KB, %u threads, %s: submit %s, %zu of %zu over 100 us",
              testkit::executor().c_str(), (unsigned long long)(written >> 10), kWorkers, what, submit.text().c_str(),
              slow, submit.ns.size());
  if (frees != Frees::None) std::printf("; made %s", make.text().c_str());
  if (frees == Frees::Apart) std::printf("; %u freed at each stop %s", kWorkers * kRound, stop.text().c_str());
  std::printf("\n");
  std::fflush(stdout);
}

TEST(EntriesCostPages, SubmitsBesideFrees) {
  const auto options = [](bool thread) {
    gpu::DeviceOptions o = page_options(thread);
    o.budgets.derived = std::uint64_t(2) << 30;  // a round of 32 MB pages held by each thread
    return o;
  };
  PLD_GRAPH_OPEN(beside, options(true));
  PLD_GRAPH_OPEN(apart, options(false));
  ASSERT_TRUE(testkit::unvalidated(*beside));
  for (int pass = 0; pass < 2; ++pass) {
    submits_row(*beside, 65536, Frees::None);
    for (const std::uint64_t n : {64ull << 10, 1ull << 20, 16ull << 20, 32ull << 20}) {
      submits_row(*beside, n, Frees::Beside);
      submits_row(*beside, n, Frees::AtOnce);
      submits_row(*apart, n, Frees::Apart);
      if (HasFatalFailure()) return;
    }
  }
  EXPECT_TRUE(testkit::noErrors(*beside));
  EXPECT_TRUE(testkit::noErrors(*apart));
}

// A sweep of 32 frees beside threads that submit small frames every 0.3 ms, with no make beside it: what it is worth
// that a submit goes before the next free. The pages go by a lowered limit, so that none of them is kept.
TEST(EntriesCostPages, SubmitsBesideASweep) {
  gpu::DeviceOptions o = page_options(true);
  const std::uint64_t limit = std::uint64_t(2) << 30;
  o.budgets.derived = limit;
  PLD_GRAPH_OPEN(d, o);
  ASSERT_TRUE(testkit::unvalidated(*d));
  const auto sweep_row = [&](std::uint32_t submitters, std::uint64_t bytes) {
    Row submit, sweep;
    std::mutex m;
    std::string error;
    for (int round = 0; round < 60; ++round) {
      std::vector<std::shared_ptr<gpu::Product>> pages;
      for (int i = 0; bytes && i < 32; ++i) {
        pages.push_back(d->product(d->derivedBudget(), {{gpu::SlotKind::Bytes, bytes, {}, "page"}}, "page"));
        ASSERT_EQ(pages.back()->refusal(), "");
      }
      std::atomic<bool> stop{false};
      std::barrier go(submitters + 1);
      const auto submits = [&] {
        const gpu::PassGraph g = frame_graph(65536, false, {});
        std::deque<InFlight> flying;
        std::vector<std::uint64_t> mine;
        std::string why;
        go.arrive_and_wait();
        const auto began = Clock::now();
        for (int i = 0; (!stop || i < 2) && why.empty(); ++i) {
          while (Clock::now() < began + i * std::chrono::microseconds(300)) {}
          gpu::Bindings b;
          b.slots.resize(g.slots.size());
          Admitted a = admitWaiting(*d, d->frameBudget(), d->need(g), "the submitting frame");
          if (!a.frame) { why = a.error; break; }
          Recorded rec = recordWaiting(*d, a.frame, g, b, {}, "the submitting frame", nullptr);
          if (!rec.rec) { why = rec.error; break; }
          gpu::List* l = rec.rec->list(0);
          l->timestamp(0), l->fill(1, 0, 65536, 1), l->timestamp(2);
          if (!l->end()) { why = "the list did not end: " + rec.rec->refusal(); break; }
          const gpu::SegmentRef ref{rec.rec, 0};
          const bool during = !stop;
          const auto t0 = Clock::now();
          const gpu::Serial serial = d->submit({&ref, 1});
          if (during) mine.push_back(entries::ns_since(t0));
          if (!serial) why = "not submitted: " + rec.rec->refusal();
          flying.push_back({std::move(a.frame), std::move(rec.rec), serial});
          if (flying.size() > 2) d->wait(flying.front().serial), flying.pop_front();
        }
        while (!flying.empty()) d->wait(flying.front().serial), flying.pop_front();
        std::lock_guard l(m);
        submit.ns.insert(submit.ns.end(), mine.begin(), mine.end());
        if (error.empty()) error = why;
      };
      std::vector<std::thread> threads;
      for (std::uint32_t t = 0; t < submitters; ++t) threads.emplace_back(submits);
      go.arrive_and_wait();
      const auto t0 = Clock::now();
      pages.clear();
      if (bytes) d->derivedBudget().setLimit(1);
      else std::this_thread::sleep_for(std::chrono::milliseconds(5));
      while (d->outstanding().pendingFrees) std::this_thread::sleep_for(std::chrono::microseconds(50));
      sweep.add(entries::ns_since(t0));
      stop = true;
      for (std::thread& t : threads) t.join();
      d->derivedBudget().setLimit(limit);
      ASSERT_EQ(error, "");
    }
    std::printf("entries-cost sweep, %s, %u submitting: submit %s of %zu", testkit::executor().c_str(), submitters,
                submit.text().c_str(), submit.ns.size());
    if (bytes) std::printf("; 32 frees of %llu KB in %s\n", (unsigned long long)(bytes >> 10), sweep.text().c_str());
    else std::printf("; no frees\n");
    std::fflush(stdout);
  };
  for (int pass = 0; pass < 2; ++pass)
    for (const std::uint32_t submitters : {1u, 3u})
      for (const std::uint64_t n : {0ull, 64ull << 10, 1ull << 20, 16ull << 20}) {
        sweep_row(submitters, n);
        if (HasFatalFailure()) return;
      }
  EXPECT_TRUE(testkit::noErrors(*d));
}

// A frame that finds everything: 16 pages bound to read, against none.
TEST(EntriesCostPages, SixteenRead) {
  PLD_ENTRIES_DEVICE(d, true);
  for (int pass = 0; pass < 2; ++pass) {
    pages_row(*d, {Made::Nothing, 65536}, false);
    pages_row(*d, {Made::Nothing, 1 << 20, false, false, 16}, false);
  }
  EXPECT_TRUE(testkit::noErrors(*d));
}

// How many pages may exist: each is a device allocation of its own, so a store of small pages holds many.
TEST(EntriesCostPages, ManyAlive) {
  gpu::DeviceOptions o = page_options(true);
  o.budgets.derived = std::uint64_t(2) << 30;
  PLD_GRAPH_OPEN(d, o);
  ASSERT_TRUE(testkit::unvalidated(*d));
  for (const std::uint32_t n : {0u, 1000u, 4000u, 8000u, 16000u}) {
    pages_row(*d, {Made::Page, 1 << 20, false, false, 0, n}, false);
    if (HasFatalFailure()) break;
    while (d->outstanding().pendingFrees) std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  EXPECT_TRUE(testkit::noErrors(*d));
}

// A cut: every pool thread makes a page at once.
TEST(EntriesCostPages, AtOnce) {
  PLD_ENTRIES_DEVICE(d, true);
  const std::uint32_t threads = loopThreads();
  for (const std::uint64_t n : {std::uint64_t(1) << 20, std::uint64_t(16) << 20}) {
    std::vector<Row> make(threads);
    std::vector<std::shared_ptr<gpu::Product>> page(threads);
    std::atomic<bool> refused{false};
    together(
        threads, 60, [](std::uint32_t) {},
        [&](std::uint32_t t) {
          const auto t0 = Clock::now();
          page[t] = d->product(d->derivedBudget(), {{gpu::SlotKind::Bytes, n, {}, "page"}}, "page");
          make[t].add(entries::ns_since(t0));
          if (!page[t]->refusal().empty()) refused = true;
        },
        [&](std::uint32_t t) {
          page[t].reset();
          while (d->outstanding().pendingFrees) std::this_thread::sleep_for(std::chrono::microseconds(200));
        });
    ASSERT_FALSE(refused);
    Row all;
    for (Row& r : make) all.ns.insert(all.ns.end(), r.ns.begin(), r.ns.end());
    std::printf("entries-cost pages, %s, %llu KB, %u threads at once: made %s\n", testkit::executor().c_str(),
                (unsigned long long)(n >> 10), threads, all.text().c_str());
    std::fflush(stdout);
  }
  EXPECT_TRUE(testkit::noErrors(*d));
}

}  // namespace
}  // namespace palladion::graph::check
