// palladiond's `bake` job: works out the simulations of a package (jobs.fbs, BakeRequest). What a run is and how it goes on
// from where one was left: cpp/sim. What it is made of: bakes.h.
//
// Several in one scene take turns of a second of the scene each, the one that is furthest behind first, so all are seen to move
// early. Others who wait for the device get it after a few seconds; the client asks again, and the solvers, which stay for a
// while (Left), go on where they stand. Where they have gone, others go on from the last state that was kept.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <limits>
#include <filesystem>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "bakes.h"
#include "loop_request.h"
#include "opened_packages.h"
#include "palladion/eval/time.h"
#include "palladion/sim/run.h"
#include "render_job.h"

namespace palladion::daemon::jobs {
namespace {

using namespace detail;

struct Work {
  BakeRun run;
  std::unique_ptr<sim::List> list;
  std::unique_ptr<sim::Runner> runner;
  std::uint32_t until = 0, reached = 0;  // the last moment asked for; how many there are
  bool failed = false;
};
// A package's runs, with the solvers that are at work on them, and what those ask for more.
struct At {
  OpenedPackages::Package package;
  std::filesystem::path root;
  std::shared_ptr<const ir::Blobs> blobs;
  std::vector<Work> all;
  bool begin(const eval::SceneEvaluator& evaluator, ir::Diagnostics& d) {
    const schema::ScenePackage& p = *package->container().package();
    std::vector<BakeRun> runs;
    bool ok = bake_runs(p, package->container(), evaluator, *blobs, d, runs);
    if (!ok) return false;
    for (BakeRun& run : runs) {
      Work w{std::move(run), nullptr, nullptr};
      w.list = list_of(root, w.run.names->names[0], *p.composition()->nodes()->Get(w.run.state.node), w.run.state.called, d);
      if (w.list) all.push_back(std::move(w));
      else ok = false;
    }
    return ok;
  }
};
// What the last job left when its time was over: whoever asks again finds its solvers as they stood. After half a minute in which
// nobody has, or where the device has no room for a frame, they go; the store has a state from a little before.
class Left {
 public:
  At take(const ir::Hash& package, const std::filesystem::path& root) {
    At was, out;
    {
      const std::lock_guard l(m_);
      was = std::exchange(at_, {});
    }
    if (!was.package) return out;  // of another package it goes at once: its solvers hold memory that the next ones need
    if (was.package->container().package_hash == package && was.root == root) out = std::move(was);
    return out;
  }
  void put(At at) {
    At was;
    const std::lock_guard l(m_);
    was = std::exchange(at_, std::move(at)), since_ = std::chrono::steady_clock::now();
    if (!std::exchange(watched_, true)) std::thread([this] { watch(); }).detach();
  }
  bool drop() { return take_if([](auto) { return true; }); }

 private:
  static constexpr std::chrono::seconds kStays{30};
  template <class F>
  bool take_if(F f) {
    At was;  // which goes when others may ask again
    const std::lock_guard l(m_);
    if (at_.package && f(since_)) was = std::exchange(at_, {});
    return was.package != nullptr;
  }
  void watch() {
    for (;;) {
      std::this_thread::sleep_for(kStays / 6);
      take_if([](auto since) { return std::chrono::steady_clock::now() - since > kStays; });
    }
  }
  std::mutex m_;
  At at_;
  std::chrono::steady_clock::time_point since_;
  bool watched_ = false;
};
Left& left() {  // never destroyed, as the device is not
  static Left& l = *new Left;
  return l;
}

JobReply bake_job(const JobRequest& q) {
  using Clock = std::chrono::steady_clock;
  const auto began = Clock::now();
  const W::BakeRequest& r = request<W::BakeRequest>(q);
  ir::Diagnostics d;
  At at;
  bool ok = false;
  sim::Progress sum;
  std::string device, busy;
  if (q.roots.blobs.empty()) throw JobError("bake was given no blob store to put its samples in");
  if (OpenedPackages::Package package = opened_packages().open(resolve(q, r.package(), "package"), d); package && same_package(r.package_hash(), package->container().package_hash, d)) {
    const eval::SceneEvaluator* evaluator = package->evaluator(d);
    if (evaluator && (at = left().take(package->container().package_hash, q.roots.blobs)).package) ok = true;
    else if (at = {std::move(package), q.roots.blobs, blobs_at(q.roots.blobs), {}}; evaluator) ok = at.begin(*evaluator, d);
    for (Work& w : at.all) {
      const schema::Composition& c = *at.package->container().package()->composition();
      w.reached = w.list->reach(*w.run.names);
      const std::int64_t past = std::max<std::int64_t>(own_until(*at.package->evaluator(d), c, w.run.as_of, r.until()) - w.run.state.begin, 0);
      const std::int64_t samples = past / w.run.state.step + (past % w.run.state.step != 0);  // the one after a time between two too
      w.until = std::uint32_t(std::min<std::int64_t>(w.run.plan->settle + std::min<std::int64_t>(samples, w.run.plan->steps), w.run.plan->moments()));
    }
  }
  std::vector<Work>& all = at.all;
  const auto behind = [](const Work& w) { return !w.failed && w.reached <= w.until; };
  if (std::ranges::any_of(all, behind)) {
    const Computing on;
    device = on.name;
    const auto since = [&] { return std::chrono::duration<double>(Clock::now() - began).count(); };
    const auto leave = [&] {
      if (r.seconds() > 0 && since() >= r.seconds()) return true;
      const Waiting who = q.waiting ? (*q.waiting)() : Waiting::Nobody;
      return since() > 5 && who != Waiting::Nobody;
    };
    const std::uint32_t errors = std::uint32_t(on.device.errorCount());
    while (!sum.worked_out || !leave()) {  // however short its time, a job gets somewhere
      // Whose last sample is the earliest in the scene's time.
      Work* next = nullptr;
      const auto stands = [](const Work& w) { return w.run.state.begin + (std::int64_t(w.reached) - w.run.plan->settle) * w.run.state.step; };
      for (Work& w : all)
        if (behind(w) && (!next || stands(w) < stands(*next))) next = &w;
      if (!next) break;
      const std::size_t others = std::size_t(std::ranges::count_if(all, behind)) - 1;
      const std::uint32_t turn = others ? next->reached + std::max(next->run.plan->a_second, 1u) : next->until;
      try {
        if (!next->runner) next->runner = std::make_unique<sim::Runner>(*next->run.plan, *next->run.names, sim::Store{q.roots.blobs}, on.name), next->runner->stays();
        const sim::Progress p = next->runner->run(*next->list, &on.device, leave, std::min(turn, next->until));
        sum.worked_out += p.worked_out, sum.repeated += p.repeated, sum.differed += p.differed;
        next->reached = p.reached;  // also by others who had been at work on it
        if (p.waited) {  // asked to leave before they were done
          busy = next->run.state.called;
          break;
        }
      } catch (const std::runtime_error& e) {
        next->failed = true, ok = false;
        next->reached = next->list->reach(*next->run.names);
        const double t = eval::FrameGrid::seconds(stands(*next));
        char when[32];
        std::snprintf(when, sizeof when, "%.2f", t);
        ir::Diagnostic& x = d.add(ir::code("BAKE_FAILED"), next->run.state.called + " could not be worked out from " + when + " s on: " + e.what());
        const schema::Node& n = *at.package->container().package()->composition()->nodes()->Get(next->run.state.node);
        x.node_id = n.id();
        if (const auto* p = n.provenance()) {
          if (p->file()) x.file = p->file()->str();
          x.line = p->line();
        }
      }
      if (on.device.errorCount() != errors) throw JobError("bake: the device reported an error; the daemon's log has its words");
    }
    std::string said;
    for (const Work& w : all) said += (said.empty() ? "" : ", ") + w.run.state.called + " " + std::to_string(w.reached) + "/" + std::to_string(w.run.plan->moments() + 1);
    if (!busy.empty()) said += "; another daemon is at work on " + busy;
    std::fprintf(stderr, "palladiond: bake: %s; %u steps in %.2f s\n", said.c_str(), sum.worked_out, since());
  }

  flatbuffers::FlatBufferBuilder fbb;
  std::vector<BakeState> states;
  for (Work& w : all) {
    w.run.state.before = w.run.plan->settle - std::min(w.reached, w.run.plan->settle);
    w.run.state.done = w.reached > w.run.plan->settle ? w.reached - w.run.plan->settle : 0;
    states.push_back(w.run.state);
  }
  const bool whole = ok && std::ranges::none_of(all, behind);
  if (ok && !whole && d.items().empty()) left().put(std::move(at));
  const auto oc = outcome(fbb, ok, d);
  const auto progress = progress_of(fbb, states);
  const auto on = fbb.CreateString(device), waits = fbb.CreateString(busy);
  W::BakeReplyBuilder b(fbb);
  b.add_outcome(oc);
  b.add_bakes(progress);
  b.add_whole(whole);
  b.add_worked_out(sum.worked_out), b.add_repeated(sum.repeated), b.add_differed(sum.differed);
  b.add_device(on), b.add_waits_for(waits);
  b.add_job_seconds(seconds_since(began));
  return reply_of(fbb, b.Finish());
}

}  // namespace

bool detail::let_go_of_bakes() { return left().drop(); }

void detail::register_bake_job(JobRegistry& registry) { registry.add_flatbuffer<W::BakeRequest>("bake", Replay::Yes, bake_job, Lane::Device); }

}  // namespace palladion::daemon::jobs
