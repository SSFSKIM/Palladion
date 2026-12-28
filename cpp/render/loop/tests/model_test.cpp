// The model's worlds (M1): the scheduler core driven exhaustively, judged by the invariants after every step, with the
// plan's named cases and its mutants. Each case states its world, the witness that shows its interleaving was reached,
// and the end states it reached (each job's failure, "none" for a job whose every position committed); each mutant
// names the check that turns red.
//
// What the model cannot see (stated with every run): two threads inside one core step (the core has one thread by
// construction; the posting of events is what the thread-sanitizer runs cover); the layer's internals beyond its
// stated contract; a driver that orders wrongly; a real encoder beyond the modelled acknowledgment; fragmentation
// beyond the modelled arena rule; histories longer than its depth.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <map>
#include <set>
#include <string>

#include "model.h"

namespace palladion::render::loop::model {
namespace {

constexpr Key kK = 7;  // a product key

JobPlan job(JobId id, std::uint32_t positions, std::uint64_t bytes = 1, std::uint32_t ring = 0,
            std::uint32_t window = 2) {
  JobPlan j;
  j.spec.id = id;
  j.spec.cls = Class::Master;
  j.spec.window = window;
  j.spec.streams.push_back(StreamSpec{positions, ring});
  for (std::uint32_t p = 0; p < positions; ++p) {
    PositionPlan pp;
    pp.frame.bytes = bytes;
    j.positions.push_back(pp);
  }
  return j;
}

JobPlan editJob(JobId id, std::uint32_t positions, std::uint64_t bytes = 1, bool late = false) {
  JobPlan j = job(id, positions, bytes);
  j.spec.cls = Class::Edit;
  j.late = late;
  return j;
}

// Release's second family of shards: the coverage run beside the whole search, so that a manifest regenerated from it
// which a world's budget can't reach fails there and not first under the sanitizers. Without the whole search the first
// family is that run already.
class BesideTheWhole : public testing::Environment {
  void SetUp() override {
    if (std::getenv("PLD_LOOP_MODEL_BESIDE_WHOLE") && !wholeRun()) GTEST_SKIP() << "the other shards run these worlds to their budgets";
  }
};
[[maybe_unused]] testing::Environment* const kBeside = testing::AddGlobalTestEnvironment(new BesideTheWhole);

// The state bound: PLD_LOOP_MODEL_STATES raises it for the long runs (the report names the bound of every run).
std::uint64_t stateBound() {
  const char* v = std::getenv("PLD_LOOP_MODEL_STATES");
  return v ? std::strtoull(v, nullptr, 10) : 4'000'000;
}

// Worlds that close only above the default bound (they are named below). The long job (ci/jobs.d/n4-loop.toml,
// n4-loop-model-long) runs them to closure; at the default bound they are explored as far as the bound, must break
// nothing and must show their witness, and are reported BOUNDED.
// PLD_LOOP_MODEL_LONG=1 runs the long worlds at whatever bound is set (a survey of their closure below the long job's).
bool longRun() { return stateBound() >= 100'000'000 || std::getenv("PLD_LOOP_MODEL_LONG") != nullptr; }
std::string walk(std::vector<std::uint32_t> firstPositions, Core& core, World& world);

// Such a world explores a million states in the unit runs (their time bound), its full space in the long job.
// A run bounded by design explores this far in the long job: its witnesses come within the unit bound already.
constexpr std::uint64_t kBoundedLong = 20'000'000;
WorldConfig& longWorld(WorldConfig& w) {
  if (!longRun()) w.maxStates = 1'000'000;
  return w;
}
void expectClosed(const Result& r, bool closesOnlyLong) {
  if (coverageRun()) return;  // a budget: coverage is asserted in place of closure (checkKinds, the witnesses, the ends)
  if (!closesOnlyLong || longRun()) EXPECT_TRUE(r.complete) << "the world did not close under its bound";
}
void expectComplete(const Result& r) { expectClosed(r, false); }

// The kinds manifest (tests/model_kinds.txt: a world's name, a tab, the transition kinds that the whole search takes
// of it, a tab, the classes of end it reaches, '|'-separated). The whole search checks each world's kinds and ends
// equal its line (a change that moves them regenerates the manifest: PLD_LOOP_MODEL_KINDS_WRITE=<file> appends every
// world's line there instead); the coverage run checks it took every kind and reached every end. Mutants and
// runs at another bound (PLD_LOOP_MODEL_STATES, the long job) are not checked; the coverage run always is.
struct Coverage {
  std::set<std::uint32_t> kinds;
  std::set<std::string> ends;
};
std::map<std::string, Coverage>& kindsManifest() {
  static std::map<std::string, Coverage> m = [] {
    std::map<std::string, Coverage> out;
    std::FILE* f = std::fopen(PLD_LOOP_MODEL_KINDS, "r");
    if (!f) return out;
    char line[8192];
    while (std::fgets(line, sizeof line, f)) {
      std::string l(line);
      while (!l.empty() && (l.back() == '\n' || l.back() == '\r')) l.pop_back();
      if (l.empty()) continue;
      // A malformed line (no kinds, no ends, a token that is not a number) is no line: its world then fails as missing.
      const std::size_t tab = l.find('\t'), tab2 = l.find('\t', tab == std::string::npos ? tab : tab + 1);
      if (tab == std::string::npos || tab2 == std::string::npos) continue;
      Coverage c;
      bool good = true;
      std::size_t at = tab + 1;
      while (at < tab2) {
        const std::size_t comma = std::min(l.find(',', at), tab2);
        const std::string tok = l.substr(at, comma - at);
        if (tok.empty() || tok.find_first_not_of("0123456789") != std::string::npos) good = false;
        else c.kinds.insert(std::uint32_t(std::stoul(tok)));
        at = comma + 1;
        if (comma < tab2 && at == tab2) break;  // the trailing comma
      }
      for (std::size_t e = tab2 + 1; e <= l.size();) {
        const std::size_t bar = std::min(l.find('|', e), l.size());
        if (bar > e) c.ends.insert(l.substr(e, bar - e));
        e = bar + 1;
      }
      if (good && !c.kinds.empty() && !c.ends.empty()) out[l.substr(0, tab)] = std::move(c);
    }
    std::fclose(f);
    return out;
  }();
  return m;
}
void checkKinds(const WorldConfig& w, const Result& r) {
  if (w.core.mutation != Mutation::None || !r.ok) return;
  if (!coverageRun()) {
    if (longRun() || std::getenv("PLD_LOOP_MODEL_STATES")) return;
    if (const char* out = std::getenv("PLD_LOOP_MODEL_KINDS_WRITE")) {
      std::FILE* f = std::fopen(out, "a");
      ASSERT_NE(f, nullptr) << out;
      std::string l = w.name + "\t";
      for (std::uint32_t k : r.kinds) l += std::to_string(k) + ",";
      l += "\t";
      bool first = true;
      for (const std::string& e : r.witness.ends) l += (first ? "" : "|") + e, first = false;
      l += "\n";
      std::fputs(l.c_str(), f);
      std::fclose(f);
      return;
    }
  }
  const auto it = kindsManifest().find(w.name);
  ASSERT_NE(it, kindsManifest().end()) << w.name << " has no well-formed line in the kinds manifest ("
                                        << PLD_LOOP_MODEL_KINDS
                                        << "): regenerate it with PLD_LOOP_MODEL_KINDS_WRITE from a release build";
  if (coverageRun()) {
    std::string missed;
    for (std::uint32_t k : it->second.kinds)
      if (!r.kinds.count(k)) missed += " " + std::to_string(k);
    for (const std::string& e : it->second.ends)
      if (!r.witness.ends.count(e)) missed += " end{" + e + "}";
    EXPECT_TRUE(missed.empty()) << w.name << ": the coverage run's budget missed transition kinds or ends that the "
                                << "whole search takes:" << missed << " (raise its coverageStates or coverageWalks)";
  } else {
    EXPECT_EQ(r.kinds, it->second.kinds) << w.name << ": its transition kinds moved: regenerate the "
                                         << "manifest with PLD_LOOP_MODEL_KINDS_WRITE";
    EXPECT_EQ(r.witness.ends, it->second.ends) << w.name << ": its ends moved: regenerate the manifest "
                                               << "with PLD_LOOP_MODEL_KINDS_WRITE";
  }
}


WorldConfig world(std::string name, std::uint64_t frameLimit) {
  WorldConfig w;
  w.maxStates = stateBound();
  w.name = std::move(name);
  w.core.frameLimit = frameLimit;
  w.core.residentLimit = 8;
  w.core.tq = 4;
  return w;
}

// The coverage run's raised budgets (the coordinator's ruling: a world that cannot meet its coverage assertion inside
// the default budget gets its budget raised, never the assertion dropped). The kinds these worlds miss below it come late
// in a run and need somebody to be late for long (room, reclaim, a dropped schedule or recording, a discarded hold): the
// depth-first budget reaches them only past its early branchings, up to a million transitions and more in, and even
// walks rarely. Walks that keep one actor waiting (WorldConfig::starvedWalks) reach them in 1,000 or 3,000; a share takes
// 1,000 of them in every world, the runs without mutants only where a world asks here. Two worlds
// keep a depth-first budget, because even 6,000 of those walks miss the recording dropped after its attempt's end.
// cover-same-stream and first-maker/starts have no line: their late kinds need three million and 0.7 million from the start,
// so their coverage runs also start from walks to them (coverLate, startOvertaken).
// Keyed by the world's name up to its first " (".
void coverageBudget(WorldConfig& w) {
  struct Budget {
    std::uint64_t states = 0;
    std::uint32_t starved = 0;
  };
  static const std::map<std::string, Budget> budgets = {
      {"ahead-of-verdict/one", {300'000, 0}},
      {"ahead-of-verdict/own/frame", {300'000, 0}},
      {"ahead-of-verdict/own/product", {0, 1000}},
      {"trust-behind-source/lost", {0, 1000}},
      {"bind-block-ends-with-the-edit", {0, 1'000}},
      {"carried-arena-order/4", {0, 3'000}},
      {"cross-instance-reader/before-bind", {0, 1'000}},
      {"cross-instance-reader/after-bind", {300'000, 0}},
      {"cross-instance-reader/after-submit", {0, 1'000}},
      {"device/covered-neighbour", {0, 1'000}},
      {"edit-parks-behind-master", {0, 3'000}},
      {"edit-reserve/none/2", {0, 1'000}},
      {"edit-reserve/standing/2", {0, 1'000}},
      {"empty-after-refusal", {0, 1'000}},
      {"early-behind-judged", {0, 1'000}},
      {"first-maker/lost/cancel", {200'000, 0}},
      {"first-maker/lost/revoke", {200'000, 0}},
      {"first-maker/two-jobs", {0, 1'000}},
      {"growth-beside-kept-placement", {0, 1'000}},
      {"hosting/too-large", {0, 1'000}},
      {"joint/hold-ends/displaced", {0, 1'000}},
      {"joint/three-jobs", {0, 1'000}},
      {"joint/ticket-in-turn", {0, 1'000}},
      {"lead/edit-in-placement-turn", {0, 1'000}},
      {"lent-master-over-backlog", {200'000, 1'000}},
      {"non-winner-own-reclaim", {0, 1'000}},
      {"one-chunk/lent", {300'000, 0}},
      {"others/admission/return/edit", {90'000, 0}},
      {"pack-quarantine-retry", {400'000, 0}},
      {"parked-holder/pooled", {0, 1'000}},
      {"pool-lends-larger-chunk", {0, 1'000}},
      {"pool-lends-larger-chunk/reclaim-thread", {0, 1'000}},
      {"producer-parks-under-waiting-winner", {0, 1'000}},
      {"queued-x-stage-y/early-room-retired", {0, 3'000}},
      {"resident/anothers", {0, 1'000}},
      {"resident/undescribed/room", {100'000, 0}},
      {"retry-takes-a-kept-product/final", {100'000, 0}},
      {"retry-takes-a-kept-product/interim", {400'000, 1'000}},
      {"revoked-under-a-lease", {0, 1'000}},
      {"shared-claim-two-classes/takeover", {0, 1'000}},
      {"start/tight", {0, 1'000}},
      {"two-rejections-in-a-pack", {0, 1'000}},
      {"winner-on-producer-waiting-on-claim", {0, 3'000}},
      {"winner-on-two-neighbours", {0, 3'000}},
      {"winner-reads-submitted-sibling/4", {0, 1'000}},
      {"winner-reads-submitted-sibling/three-jobs/keep-clean/from-window", {0, 1'000}},
  };
  const auto it = budgets.find(w.name.substr(0, w.name.find(" (")));
  if (it == budgets.end()) return;
  if (!w.coverageStates) w.coverageStates = it->second.states;
  if (!w.starvedWalks) w.starvedWalks = it->second.starved;
}

// Runs a world (from the end of a walk, when given one) and reports it: its states, depth, whether the space closed,
// its end states. Every world goes through here: the coverage budget is looked up and the manifest checked. `late`: walks
// to where the world's late kinds lie, from which the coverage run explores too, each to the world's budget, in place of
// one budget deep enough to reach them from the start; the manifest is checked against all of them together. The release
// run does not take them: it explores from `prefix` alone.
Result run(const WorldConfig& world, const std::vector<Action>& prefix = {},
           const std::vector<std::vector<Action>>& late = {}) {
  WorldConfig w = world;
  coverageBudget(w);
  Result r = explore(w, prefix);
  for (std::size_t i = 0; r.ok && coverageRun() && i < late.size(); ++i) {
    const Result more = explore(w, late[i]);
    r.ok = more.ok;
    r.violation = more.violation;
    r.kinds.insert(more.kinds.begin(), more.kinds.end());
    r.witness.merge(more.witness);
    r.states += more.states;
    r.unique += more.unique;
    r.finals += more.finals;
    r.maxDepth = std::max(r.maxDepth, more.maxDepth);
  }
  checkKinds(w, r);
  std::printf("[model] %-34s states %8llu transitions %9llu finals %6llu depth %4llu %s", w.name.c_str(),
              static_cast<unsigned long long>(r.unique), static_cast<unsigned long long>(r.states),
              static_cast<unsigned long long>(r.finals), static_cast<unsigned long long>(r.maxDepth),
              r.complete ? "closed" : "BOUNDED");
  if (!prefix.empty()) std::printf(" (after a walk of %zu)", prefix.size());
  std::printf("  ends:");
  for (const std::string& e : r.witness.ends) std::printf(" {%s}", e.c_str());
  if (r.walks) std::printf("  (coverage: walks seeded 1..%u)", r.walks);
  if (r.witness.displacedUnwinds) std::printf("  (displaced growers unwound)");
  if (r.witness.ownSteps)
    std::printf("  (the reclaim thread freed idle chunks %llu, by the time alone %llu)", (unsigned long long)r.witness.ownSteps,
                (unsigned long long)r.witness.idlePoints);
  if (r.witness.lostReadmitsRevoked) std::printf("  (lost readmits revoked %llu)", (unsigned long long)r.witness.lostReadmitsRevoked);
  if (r.witness.coverStalePasses)
    std::printf("  (stale passes %llu: recorded %llu, revoked %llu, wait %llu, other %llu)",
                (unsigned long long)r.witness.coverStalePasses, (unsigned long long)r.witness.staleRecorded,
                (unsigned long long)r.witness.staleRevoked, (unsigned long long)r.witness.staleWaited,
                (unsigned long long)r.witness.staleOther);
  if (r.witness.coverExclusionPasses)
    std::printf("  (exclusion passes %llu)", (unsigned long long)r.witness.coverExclusionPasses);
  if (r.witness.coverLostAsksTogether > 1)
    std::printf("  (lost asks in flight together %llu)", (unsigned long long)r.witness.coverLostAsksTogether);
  if (rankCheckRun())
    std::printf("  (rank check: merges %llu, renamed %llu, (a) none beside tokens %llu, (b) issued past retired %llu)",
                (unsigned long long)r.rankMerges, (unsigned long long)r.rankRenamed,
                (unsigned long long)r.rankSentinel, (unsigned long long)r.rankRetired);
  // A reported witness, not asserted: a lost waiter's re-ask deferred after a Wait, and of those, after the winner's
  // forecast changed while it waited (the long stage reports it; the unit bound does not reach it: see cover-same-stream).
  if (r.witness.coverReasks)
    std::printf("  (cover re-asks %llu, after a forecast change %llu)", (unsigned long long)r.witness.coverReasks,
                (unsigned long long)r.witness.coverReasksNeed);
  std::printf("\n");
  if (!r.ok) std::printf("%s\n", r.violation.c_str());
  return r;
}

// A mutant of a case's world: it must turn the named check red.
void expectRed(WorldConfig w, Mutation m, const std::string& check, const std::vector<Action>& prefix = {}) {
#ifdef PLD_LOOP_MODEL_SKIP_MUTANTS  // the sanitize build's (CMakeLists.txt)
  GTEST_SKIP() << "mutants are not this run's: they check the checker, not memory";
#endif
  if (!mutantsRun()) GTEST_SKIP() << "mutants are not this run's: they check the checker, not memory";
  w.core.mutation = m;
  w.name += std::string("/") + name(m);
  const Result r = explore(w, prefix);
  const std::string first = r.violation.substr(0, r.violation.find('\n'));
  std::printf("[mutant] %-48s -> %s\n", w.name.c_str(), r.ok ? "GREEN (not caught)" : first.c_str());
  EXPECT_FALSE(r.ok) << "mutant " << name(m) << " was not caught";
  EXPECT_EQ(first.rfind(check, 0), 0u) << "mutant " << name(m) << " broke " << first << ", not " << check;
}

// The mutant ends as the core does (Core::lastStep), but its winner begins again more than once on the way.
void expectOnceMore(WorldConfig w, Mutation m) {
  w.attemptBound = 2;
  w.name += "/two-attempts";
  const Result r = explore(w, {});
  EXPECT_TRUE(r.ok) << r.violation;
  expectRed(w, m, "progress");
}

// ---- Basic worlds ------------------------------------------------------------------------------------------------

// job-ids-past-24-bits: two jobs whose ids differ only in their top byte. A position's key is the whole (job, stream,
// position): a key that shifted the job id left by 40 bits dropped that byte, and the two jobs' position records were one
// (the record check names it).
TEST(Model, JobIdsPastTwentyFourBits) {
  WorldConfig w = world("job-ids-past-24-bits", 2);
  w.jobs.push_back(job(3, 1));
  w.jobs.push_back(job(3 + (JobId(1) << 24), 1));
  const Result r = run(w);
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
}

TEST(Model, OnePositionCommits) {
  WorldConfig w = world("one-position", 2);
  w.jobs.push_back(job(1, 1));
  const Result r = run(w);
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.commits, 0u);
}

TEST(Model, TwoPositionsCommitInOrderUnderEveryInterleaving) {
  WorldConfig w = world("two-positions", 2);
  w.jobs.push_back(job(1, 2));
  const Result r = run(w);
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
}

WorldConfig threePositionsBudget1() {
  WorldConfig w = world("three-positions-budget-1", 1);
  w.jobs.push_back(job(1, 3));
  return w;
}
TEST(Model, ThreePositionsInAWindowOfTwoUnderOneFrameOfBudget) {
  const Result r = run(threePositionsBudget1());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
}
// A finished frame kept for in-order delivery holds the root's room while the head waits for it with nothing in flight:
// S4 revokes it (Phase::Eligible is revocable), which answers #455's caller contract (a frame holding memory and waiting
// on no ticket is ended by its owner without any waiting frame progressing). Held instead, the winner waits on bytes a
// revocable holder keeps: the cover check names it before the stall becomes a progress failure.
TEST(Mutant, EligibleHeld) {
  WorldConfig w = threePositionsBudget1();
  w.core.leaveRoomAhead = false;  // a later frame finishes first
  expectRed(w, Mutation::EligibleHeld, "cover");
}

// The checker's cycle rule, on its own: a world with no job whose one action flips a bit, so its only run goes round two
// states for ever. Red as progress ("a run returns to a state it passed"), whatever mutants the suite holds.
TEST(Checker, ACycleIsAProgressFailure) {
  WorldConfig w = world("spin", 1);
  w.spin = true;
  const Result r = explore(w);
  std::printf("[model] %-34s -> %s\n", w.name.c_str(), r.ok ? "GREEN" : r.violation.substr(0, r.violation.find('\n')).c_str());
  EXPECT_FALSE(r.ok);
  EXPECT_EQ(r.violation.rfind("progress: a run returns to a state it passed", 0), 0u) << r.violation;
}

TEST(Model, TwoJobsShareOneDevice) {
  WorldConfig w = world("two-jobs", 2);
  w.jobs.push_back(job(1, 1));
  w.jobs.push_back(job(2, 1));
  const Result r = run(w);
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
}

// first-alone (Config::firstAlone, the engine's setting): a stream's first position is made alone, and the next one begins at
// its clean verdict. An overflow of the first, whose retry goes alone too, and an edit that arrives at any point, before that
// verdict too, find the same end. The next is described meanwhile, however late that comes, and the first walks after it (told).
WorldConfig firstAlone(const std::string& what) {
  WorldConfig w = world("first-alone/" + what, what == "told" ? 3 : 2);
  w.core.firstAlone = true;
  w.jobs.push_back(job(1, 2, 1, 0, 2));
  if (what == "edit") {
    w.jobs.push_back(editJob(2, 1, 1, true));
  } else if (what == "told") {
    for (PositionPlan& p : w.jobs[0].positions) p.reads = {kK}, p.describedLate = true;
    w.products[kK] = UnitPlan{};
  } else {
    w.jobs[0].positions[0].frame.overflow = true;
    w.jobs[0].positions[0].frame.demand = 2;
  }
  return w;
}
TEST(Model, AStreamsFirstPositionStartsAlone) {
  for (const std::string what : {"overflow", "edit", "told"}) {
    const Result r = run(firstAlone(what));
    ASSERT_TRUE(r.ok) << r.violation;
    expectComplete(r);
    if (what != "told") EXPECT_GT(what == "edit" ? r.witness.lateJobs : r.witness.retries, 0u);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{what == "edit" ? "none;none;" : "none;"});
  }
}
TEST(Mutant, WindowOpensAtOnce) { expectRed(firstAlone("overflow"), Mutation::WindowOpensAtOnce, "window:"); }
TEST(Mutant, WindowOpensAtSubmit) { expectRed(firstAlone("overflow"), Mutation::WindowOpensAtSubmit, "window:"); }
TEST(Mutant, FirstWalksUntold) { expectRed(firstAlone("told"), Mutation::FirstWalksUntold, "order:"); }
TEST(Mutant, WindowOpensAtRetry) { expectRed(firstAlone("overflow"), Mutation::WindowOpensAtRetry, "window:"); }

// enough (Event::enough): how many frames keep the GPU busy falls while more of them are under way, or rises again. A frame
// begins only where fewer than that before it are unfinished; what is under way stays, and so does the winner's turn beside
// an edit. A cut's frames are of another shape, which nothing has told of yet. The streams of a class share the count, of one job
// (streams) or of two (jobs).
WorldConfig enough(const std::string& what) {
  const bool edit = what == "edit";
  WorldConfig w = world("enough/" + what, edit ? 2 : 3);
  w.core.firstAlone = !edit;  // the engine's: the first frame tells before others begin
  w.core.untold = 1;
  JobPlan j = job(1, edit ? 2 : 3, 1, 0, what == "falls" ? 2 : 3);
  for (std::uint32_t p = 0; p < j.positions.size(); ++p) {
    j.positions[p].enough = what == "cut" || edit || (p == 0) == (what == "falls") ? 3 : 1;
    j.positions[p].shape = what == "cut" && p > 0;
  }
  if (what == "streams" || what == "jobs") {
    j = job(1, 2, 1, 0, 2);
    if (what == "streams") j.spec.streams.push_back(StreamSpec{1, 0});
    else w.jobs.push_back(job(2, 1, 1, 0, 2));
    w.core.untold = w.begunAtMost = 2;
    w.core.firstAlone = false;
  }
  w.jobs.push_back(j);
  if (edit) w.jobs.push_back(editJob(2, 1, 1, true));
  return w;
}
TEST(Model, NoMoreFramesBeginThanKeepTheGpuBusy) {
  for (const std::string what : {"falls", "rises", "cut", "edit", "streams", "jobs"}) {
    SCOPED_TRACE(what);
    const Result r = run(enough(what));
    ASSERT_TRUE(r.ok) << r.violation;
    expectComplete(r);
    EXPECT_GT(r.witness.heldByEnough, 0u);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{what == "edit" || what == "jobs" ? "none;none;" : "none;"});
  }
}
TEST(Mutant, EnoughForEachStream) { expectRed(enough("streams"), Mutation::EnoughForEachStream, "window:"); }
TEST(Mutant, EnoughForEachJob) { expectRed(enough("jobs"), Mutation::EnoughForEachStream, "window:"); }
TEST(Mutant, BeginsPastEnough) { expectRed(enough("rises"), Mutation::BeginsPastEnough, "window:"); }

// one-chunk: the frames of a queue use one chunk in turn (gpu.h, "The queue's memory"), which a budget is charged once.
//  - joined: three fit beside each other where each would have to go alone if it were charged for each.
//  - larger, and on the masters' own budget beside an edit, edit: the first frame needs a larger one than those behind it hold.
//    What they keep of the old goes only with the last of them.
//  - product: a frame's product has a unit and a share of its own. tight, and on the masters' own budget child: these fit only
//    since they use one chunk.
//  - older: an edit's second frame needs the room of a master that its gate holds. The master's chunk is an old one, which the
//    edit's first frame had replaced: nothing joins it, though it is as large as what the second asks for.
//  - lent: a frame's product joins the larger chunk of a frame behind it and is left alone there. What the chunk is beyond its
//    share keeps the frame's own unit out, so it begins again without loans.
WorldConfig oneChunk(const std::string& what) {
  const auto unit = [](std::uint64_t own, std::uint64_t share) {
    UnitPlan u;
    u.bytes = own + share, u.share = share;
    return u;
  };
  const std::map<std::string, std::uint64_t> limits = {{"joined", 6}, {"larger", 9}, {"product", 9}, {"edit", 12},
                                                       {"tight", 6},  {"child", 10}, {"older", 12},  {"lent", 12}};
  const auto alone = [&](std::uint64_t reserve) {
    WorldConfig w = world("one-chunk/" + what, limits.at(what));
    if (reserve) w.core.reserveForm = ReserveForm::Standing, w.core.reserveBytes = reserve;
    return w;
  };
  const auto frames = [&](std::vector<UnitPlan> plans) {
    JobPlan j = job(1, std::uint32_t(plans.size()), 1, 0, 3);
    for (std::uint32_t p = 0; p < plans.size(); ++p) j.positions[p].frame = plans[p];
    return j;
  };
  const auto edit = [&](std::vector<UnitPlan> plans) {
    JobPlan e = editJob(2, std::uint32_t(plans.size()), 1, true);
    for (std::uint32_t p = 0; p < plans.size(); ++p) e.positions[p].frame = plans[p];
    return e;
  };
  WorldConfig w = alone(what == "edit" || what == "child" ? 4 : 0);
  if (what == "joined") w.jobs = {frames({unit(1, 3), unit(1, 3), unit(1, 3)})};
  if (what == "larger") w.jobs = {frames({unit(1, 6), unit(1, 2), unit(1, 2)})};
  if (what == "edit") w.jobs = {frames({unit(1, 6), unit(1, 2)}), edit({unit(1, 3)})};
  if (what == "older") w.jobs = {frames({unit(1, 4)}), edit({unit(1, 6), unit(4, 4)})};
  const bool tight = what == "tight" || what == "child", lent = what == "lent";
  if (what == "product" || tight || lent) {
    w.jobs = {frames(lent ? std::vector{unit(7, 4), unit(1, 6)} : tight ? std::vector{unit(1, 4)} : std::vector{unit(1, 5), unit(1, 2)})};
    w.jobs[0].positions[0].reads = {kK};
    w.products[kK] = unit(1, what == "product" ? 5 : 4);
    w.sharesLend = lent;
  }
  return w;
}
TEST(Model, FramesUseOneChunkInTurn) {
  for (const std::string what : {"joined", "larger", "product", "edit", "tight", "child", "older", "lent"}) {
    SCOPED_TRACE(what);
    WorldConfig w = oneChunk(what);
    const bool longOne = what == "larger" || what == "edit" || what == "older" || what == "lent";
    const Result r = run(longOne ? longWorld(w) : w);
    ASSERT_TRUE(r.ok) << r.violation;
    expectClosed(r, longOne);
    if (what != "older") EXPECT_GE(r.witness.sharesTogether, what == "joined" ? 3u : 2u);
    if (what == "larger" || what == "older") EXPECT_GT(r.witness.revocations, 0u);
    if (what == "lent") {
      EXPECT_GT(r.witness.sharesLent, 0u);
      EXPECT_GT(r.witness.noLoanAdmits, 0u);
      EXPECT_GT(r.witness.sharesApart, 0u);
      EXPECT_GT(r.witness.sharesOwn, 0u);
    }
    EXPECT_EQ(r.witness.ends, std::set<std::string>{what == "edit" || what == "older" ? "none;none;" : "none;"});
  }
}
TEST(Mutant, SharesCountedEach) { expectRed(oneChunk("joined"), Mutation::SharesCountedEach, "charge:"); }
TEST(Mutant, SharesUncounted) { expectRed(oneChunk("larger"), Mutation::SharesUncounted, "cover"); }
TEST(Mutant, OldChunksStand) { expectRed(oneChunk("older"), Mutation::OldChunksStand, "cover:"); }

// frame-waits (Config::mastersAhead, the engine's setting): frames of 3 against a T_q of 4, so that T_q alone sends one
// at a time. One waits behind the one that runs, and never two (three); a copy goes ahead likewise, one of 5 alone (copy);
// and beside an edit (edit), or before the quiet after it is over (quiet), T_q alone decides. Each explored from the
// state it is about: the first frame that waits; the edit that comes then, or once that frame is granted and not yet
// submitted (granted); an edit just over, the first frame committed.
WorldConfig frameWaits(const std::string& what) {
  const bool edit = what == "edit" || what == "granted", quiet = what == "quiet";
  const std::uint32_t window = what == "three" ? 3 : 2;
  WorldConfig w = world("frame-waits/" + what, window + edit);
  w.core.firstAlone = true;  // the engine's
  w.core.mastersAhead = 1;
  w.core.editQuietNs = 100'000;  // steps; only the action ends it
  JobPlan m = job(1, edit ? 4 : window + 1, 1, 0, window);
  for (PositionPlan& p : m.positions) p.frame.estimate = 3;
  if (what == "copy") m.positions[2].ranges = {RangeNeed{11, 1, true, 5}};
  w.jobs.push_back(std::move(m));
  if (edit || quiet) w.jobs.push_back(editJob(2, edit, 1, edit));
  return w;
}
std::vector<Action> toFrameWaits(const std::string& what) {
  const auto grantedBehindOne = [](const World& x) {
    return std::ranges::any_of(x.subs, [](const auto& s) { return s.master && !s.final; }) &&
           std::ranges::any_of(x.pool, [](const Effect& e) { return e.kind == Effect::Kind::Submit; });
  };
  const Pick pick = [&](const World& x, const Core&, const std::vector<Action>& acts) {
    const auto of = [&](Action::Kind k) { return std::size_t(std::ranges::find(acts, k, &Action::kind) - acts.begin()); };
    if (x.witness().waitsPastBound || (what == "granted" && grantedBehindOne(x)))
      return of(of(Action::Kind::AddJob) < acts.size() ? Action::Kind::AddJob : Action::Kind::CoreStep);
    std::size_t i = 0;
    while (i < acts.size() && (acts[i].kind == Action::Kind::AddJob || acts[i].kind == Action::Kind::EndQuiet)) ++i;
    return i;
  };
  const auto prefix = steer(frameWaits(what), pick, [&](const World& x, const Core& core) {
    if (what == "quiet") return core.committed(1, 0) > 0 && core.jobDone(2);
    if (what == "granted") return !x.editsLive.empty() && grantedBehindOne(x);
    return (what == "edit" ? x.witness().editsBehindTwo : x.witness().waitsPastBound) > 0;
  });
  EXPECT_TRUE(prefix) << what;
  return prefix.value_or(std::vector<Action>{});
}
TEST(Credit, OneFrameWaitsBehindTheRunningOne) {
  for (const std::string what : {"three", "copy", "edit", "granted", "quiet"}) {
    SCOPED_TRACE(what);
    const Result r = run(frameWaits(what), toFrameWaits(what));
    ASSERT_TRUE(r.ok) << r.violation;
    expectComplete(r);
    EXPECT_GT(r.witness.waitsPastBound, 0u);
    if (what == "copy") EXPECT_GT(r.witness.copiesPastBound, 0u);
    if (what == "edit") EXPECT_GT(r.witness.editsBehindTwo, 0u);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{what == "three" || what == "copy" ? "none;" : "none;none;"});
  }
}
TEST(Mutant, SecondWaits) { expectRed(frameWaits("three"), Mutation::SecondWaits, "credit:", toFrameWaits("three")); }
TEST(Mutant, WaitsBesideEdit) {
  for (const char* what : {"edit", "granted"})
    expectRed(frameWaits(what), Mutation::WaitsBesideEdit, "credit:", toFrameWaits(what));
}
TEST(Mutant, WaitsInQuiet) { expectRed(frameWaits("quiet"), Mutation::WaitsInQuiet, "credit:", toFrameWaits("quiet")); }

// ---- The named cases (M1) ----------------------------------------------------------------------------------------

// count-before-delivery (first read, 1): an older position ready, a later submission's error counted before its
// completion is delivered. The gate freezes the older commit; attribution fails closed and stops the job.
WorldConfig countBeforeDelivery() {
  WorldConfig w = world("count-before-delivery", 2);
  w.jobs.push_back(job(1, 2));
  w.submissionFaults = 1;
  return w;
}
TEST(NamedCase, CountBeforeDelivery) {
  const Result r = run(countBeforeDelivery());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.countBeforeDelivery, 0u);
  EXPECT_GT(r.witness.gateRefusals, 0u);  // a commit checked against a count it had not attributed
  EXPECT_GT(r.witness.failClosed, 0u);
}

// late-error-seeds-reader (first read, 2; advisor, 3): an error counted after a producer's hooks, a reader admitted
// after it. Trust is the count interval to the final completion, so the reader never binds the failed generation.
WorldConfig lateErrorSeedsReader() {
  WorldConfig w = world("late-error-seeds-reader", 4);
  JobPlan j = job(1, 2);
  j.positions[0].reads = {kK};  // position 0 publishes K (or reads it)
  j.positions[1].reads = {kK};  // position 1 reads K from another instance
  w.jobs.push_back(j);
  w.products[kK] = UnitPlan{1, 1, 1};
  w.lateFaults = 1;
  return w;
}
TEST(NamedCase, LateErrorSeedsReader) {
  const Result r = run(lateErrorSeedsReader());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.trustWithheld + r.witness.failClosed, 0u);
  EXPECT_GT(r.witness.readerWaits, 0u);
}
// Under final settlement (N2's M3d, behind the setting): an error counted before the producer's outcome settles into
// it (its submission and product Failed, readers re-resolve; the producer's job stops by the incident) ...
TEST(NamedCase, LateErrorSeedsReaderFinalBeforeOutcome) {
  WorldConfig w = lateErrorSeedsReader();
  w.name += "/final-before-outcome";
  w.core.settlement = Settlement::Final;
  const Result r = run(w);
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_TRUE(r.witness.ends.count("incident;"));
  EXPECT_GT(r.witness.readerWaits, 0u);
}
// ... and one counted inside its onDone, after the outcome, leaves its product trusted: it lands on what was still
// outstanding, or with nothing outstanding the next non-mark submission carries it and its attempts are Affected.
TEST(NamedCase, LateErrorSeedsReaderFinalInsideDone) {
  WorldConfig w = lateErrorSeedsReader();
  w.name += "/final-inside-done";
  w.core.settlement = Settlement::Final;
  w.lateFaults = 0;
  w.doneFaults = 1;
  const Result r = run(w);
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.donePendingNext, 0u);
  EXPECT_GT(r.witness.trustedPastDone, 0u);
  EXPECT_TRUE(r.witness.ends.count("incident;"));  // the next submission, its own job's, carried it
  EXPECT_TRUE(r.witness.ends.count("none;"));      // nothing came after it
}
// The same with another job whose submission is still outstanding when the producer's onDone counts the error: the
// incident lands there, and the producer's job keeps its trusted product.
TEST(NamedCase, LateErrorSeedsReaderFinalInsideDoneOutstanding) {
  WorldConfig w = world("late-error-seeds-reader/final-inside-done/outstanding", 4);
  w.core.settlement = Settlement::Final;
  JobPlan j = job(1, 1);
  j.positions[0].reads = {kK};
  w.jobs.push_back(j);
  w.jobs.push_back(job(2, 1));
  w.products[kK] = UnitPlan{1, 1, 1};
  w.doneFaults = 1;
  const Result r = run(w);
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.doneOutstanding, 0u);
  EXPECT_GT(r.witness.trustedPastDone, 0u);
  EXPECT_TRUE(r.witness.ends.count("none;incident;"));  // the producer's job kept, the outstanding one's stopped
}

// recording-error-idle (core read, 1): position k eligible, nothing outstanding, the worker recording k+1 raises an
// error. And unscoped-idle: an error with nothing live and nothing outstanding, then the next non-mark submission.
WorldConfig recordingErrorIdle() {
  WorldConfig w = world("recording-error-idle", 2);
  w.jobs.push_back(job(1, 2));
  w.recordingErrors = 1;
  return w;
}
TEST(NamedCase, RecordingErrorIdle) {
  const Result r = run(recordingErrorIdle());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.failClosed, 0u);
}
WorldConfig unscopedIdle() {
  WorldConfig w = world("unscoped-idle", 2);
  w.jobs.push_back(job(1, 3));
  w.idleErrors = 1;
  return w;
}
TEST(NamedCase, UnscopedIdle) {
  const Result r = run(unscopedIdle());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.idleSettled, 0u);
}

// cancel-then-stale (first read, 5): cancel A, start B, then A's queued commit and late verdict arrive.
WorldConfig cancelThenStale() {
  WorldConfig w = world("cancel-then-stale", 2);
  w.jobs.push_back(job(1, 2));
  w.cancels = 1;
  return w;
}
TEST(NamedCase, CancelThenStale) {
  const Result r = run(cancelThenStale());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.freshAfterCancel, 0u);     // the new attempt instantiated cold, never on the retired frame
  EXPECT_GT(r.witness.staleRefusals, 0u);         // A's queued commit refused at the check
  EXPECT_GT(r.witness.cancelledButCommitted, 0u);  // or A's check ran while the cancel's guard write was queued, and won
  EXPECT_GT(r.witness.cancelsLostToCommit, 0u);    // ... and the record counts the cancel that lost (A keeps no cause)
  EXPECT_GT(r.witness.lateVerdicts, 0u);           // A's verdicts after B began, for accounting only
}
// A cancel that comes while its attempt's commit is in flight leaves the attempt to its commit's answer.
TEST(Mutant, CancelKillsCommitting) {
  expectRed(cancelThenStale(), Mutation::CancelKillsCommitting, "delivered");
}

// stop-lands-on-commit: the job is cancelled at any point, a commit in flight included: its check may run before the
// stop's guard write reaches it (and win: the stop leaves that attempt and its position to the commit's answer), or
// after (refused as stopped: the attempt and its position then end as the stop ends them).
WorldConfig stopLandsOnCommit() {
  WorldConfig w = world("stop-lands-on-commit", 2);
  w.jobs.push_back(job(1, 2));
  w.jobCancels = 1;
  return w;
}
TEST(NamedCase, StopLandsOnCommit) {
  const Result r = run(stopLandsOnCommit());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.stoppedPastReader, 0u);
  EXPECT_GT(r.witness.stoppedButCommitted, 0u);  // a check ran while the stop's write was queued, and won
  EXPECT_GT(r.witness.stopRefusals, 0u);         // a check ran after it, and was refused
  EXPECT_TRUE(r.witness.ends.count("cancelled;"));
  EXPECT_TRUE(r.witness.ends.count("none;"));
}
TEST(Mutant, StopKillsCommitting) {
  expectRed(stopLandsOnCommit(), Mutation::StopKillsCommitting, "delivered");
}
TEST(Mutant, StopLeavesRefusedOpen) {
  expectRed(stopLandsOnCommit(), Mutation::StopLeavesRefusedOpen, "stopped");
}
TEST(Mutant, StopRefusalUnstamped) {
  expectRed(stopLandsOnCommit(), Mutation::StopRefusalUnstamped, "stopped");
}
TEST(Mutant, LostDeliveredOnStop) {
  expectRed(stopLandsOnCommit(), Mutation::LostDeliveredOnStop, "delivered");
}

// cancel-then-gate: an attempt's cancel pending while its commit is in flight, a later submission's error counted
// before the check: the check answers Gate, and that answer's count read fails the job closed. The cancel came first, so
// the attempt is recorded Cancelled, not Stopped (the cancel check). And the other order: the incident stops the job
// while the commit is in flight, then the cancel comes; the stop came first, so the attempt is recorded Stopped (the
// stopped check, in the step that takes its refusal).
WorldConfig cancelThenGate() {
  WorldConfig w = world("cancel-then-gate", 2);
  w.jobs.push_back(job(1, 2));
  w.cancels = 1;
  w.submissionFaults = 1;
  return w;
}
TEST(NamedCase, CancelThenGate) {
  const Result r = run(cancelThenGate());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.cancelGateStops, 0u);  // a pending cancel met a Gate answer whose read stopped its job
  EXPECT_GT(r.witness.stopThenCancel, 0u);   // a cancel came after its job's stop, its commit in flight
  EXPECT_GT(r.witness.failClosed, 0u);
}

// park-in-prepare and park-after-grant (core read, 2): A revoked while parked in each; B never gets what A can touch;
// no record() on a released frame.
WorldConfig parks() {
  WorldConfig w = world("park-in-prepare/after-grant", 2);
  w.jobs.push_back(job(1, 2));
  w.revokes = 1;
  return w;
}
TEST(NamedCase, ParkInPrepareAndAfterGrant) {
  const Result r = run(parks());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.freshAfterRevoke, 0u);
  EXPECT_GT(r.witness.revokedWhilePreparing, 0u);
  EXPECT_GT(r.witness.revokedAfterGrant, 0u);
}
TEST(Mutant, RetryAfterEligible) { expectRed(parks(), Mutation::RetryAfterEligible, "retired instance:"); }
TEST(NamedCase, ParksWhenEffectsDoNotReadTheMark) {
  WorldConfig w = parks();
  w.name += "/no-mark-read";
  w.effectsReadMark = false;  // safety must not rest on effects reading the mark
  const Result r = run(w);
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
}

// grow-fits-binds-not (first read, 6): a growth granted in aggregate, its bind refused: cold.
WorldConfig growFitsBindsNot() {
  WorldConfig w = world("grow-fits-binds-not", 4);
  JobPlan j = job(1, 1);
  j.positions[0].frame = UnitPlan{2, 1, 1, true, 3};
  j.positions[0].bindRefusedAfterGrowth = true;
  w.jobs.push_back(j);
  return w;
}
TEST(NamedCase, GrowFitsBindsNot) {
  const Result r = run(growFitsBindsNot());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.bindRefusals, 0u);
  EXPECT_GT(r.witness.colds, 0u);
}

// winner-self-wait (core read, 3): a budget of 12, the producer unit holding 6 and needing 5 more with its old carry
// live, the reader unit holding 4 and needing none; cold, 8 and 4 fit.
WorldConfig winnerSelfWait() {
  WorldConfig w = world("winner-self-wait", 12);
  JobPlan j = job(1, 1, 4);
  j.positions[0].reads = {kK};
  w.jobs.push_back(j);
  UnitPlan producer{6, 1, 1, true, 8};
  producer.carryGrowth = 5;
  w.products[kK] = producer;
  return w;
}
TEST(NamedCase, WinnerSelfWait) {
  const Result r = run(winnerSelfWait());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.colds, 0u);
  EXPECT_TRUE(r.witness.ends.count("none;"));
}

// range-plus-staging (core read, 3): a two-unit range and two units of staging beside it: loaded under a limit of four,
// and under three its job fails by name before anything is asked for.
WorldConfig rangePlusStaging(bool fits) {
  WorldConfig w = world(fits ? "range-plus-staging" : "range-plus-staging/over", 2);
  w.core.residentLimit = fits ? 4 : 3;
  JobPlan j = job(1, 1);
  j.positions[0].ranges = {RangeNeed{1, 2, true, 1}};
  w.jobs.push_back(j);
  w.impossibleAllowed = !fits;
  return w;
}
TEST(NamedCase, RangePlusStaging) {
  for (const bool fits : {true, false}) {
    const Result r = run(rangePlusStaging(fits));
    ASSERT_TRUE(r.ok) << r.violation;
    expectComplete(r);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{fits ? "none;" : "impossible;"});
  }
}

// two-half-heads (first read, 7; advisor, 1): two equal-class heads each holding half of what both need.
WorldConfig twoHalfHeads() {
  WorldConfig w = world("two-half-heads", 2);
  for (JobId id : {1u, 2u}) {
    JobPlan j = job(id, 1);
    j.positions[0].reads = {Key(10 + id)};
    w.jobs.push_back(j);
    w.products[Key(10 + id)] = UnitPlan{1, 1, 1};
  }
  return w;
}
TEST(NamedCase, TwoHalfHeads) {
  const Result r = run(twoHalfHeads());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.revocations, 0u);
}

// queued-x-stage-y (first read, 7): a staged copy queued while another candidate waits for staging.
WorldConfig queuedXStageY() {
  WorldConfig w = world("queued-x-stage-y", 2);
  w.core.residentLimit = 6;
  JobPlan j = job(1, 2);
  j.positions[0].ranges = {RangeNeed{1, 2, true, 1}};
  j.positions[1].ranges = {RangeNeed{2, 2, true, 1}};
  w.jobs.push_back(j);
  return w;
}
TEST(NamedCase, QueuedXStageY) {
  const Result r = run(queuedXStageY());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.debtCarriedByOther + r.witness.flushes, 0u);
}

// full-handed-ring (first read, 8): every surface given, a consumer that withholds releases until drained, and one
// that never releases.
WorldConfig fullHandedRing(Consumer c) {
  WorldConfig w = world(c == Consumer::Never ? "full-handed-ring/never" : "full-handed-ring/withhold", 2);
  JobPlan j = job(1, 3, 1, 1);
  j.consumer = c;
  w.jobs.push_back(j);
  w.drainFailAllowed = c == Consumer::Never;
  return w;
}
TEST(NamedCase, FullHandedRing) {
  const Result r = run(fullHandedRing(Consumer::Withhold));
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.drains, 0u);
  EXPECT_TRUE(r.witness.ends.count("none;"));
  const Result n = run(fullHandedRing(Consumer::Never));
  ASSERT_TRUE(n.ok) << n.violation;
  expectComplete(n);
  EXPECT_GT(n.witness.drainFailures, 0u);
  EXPECT_TRUE(n.witness.ends.count("drain-failed;"));
}

// mixed-pack-innocent-head (core read, 4): a pack carrying clean position k and an independent producer of k+1 that
// overflows and is rejected.
WorldConfig mixedPackInnocentHead() {
  WorldConfig w = world("mixed-pack-innocent-head", 4);
  w.core.packMax = 3;
  w.core.tq = 100;
  JobPlan j = job(1, 2);
  j.positions[1].reads = {kK};
  w.jobs.push_back(j);
  w.products[kK] = UnitPlan{1, 1, 1, true, 2};
  return w;
}
TEST(NamedCase, MixedPackInnocentHead) {
  const Result r = run(mixedPackInnocentHead());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.packs, 0u);
  EXPECT_GT(r.witness.packRejections, 0u);
  EXPECT_GT(r.witness.colds, 0u);  // the innocent head goes cold, without the pack
  // keep_clean_pack_segments on: the clean head's segments are kept; only the rejected recording's position retries.
  WorldConfig k = mixedPackInnocentHead();
  k.name += "/keep-clean";
  k.core.keepCleanPackSegments = true;
  const Result c = run(k);
  ASSERT_TRUE(c.ok) << c.violation;
  expectComplete(c);
  EXPECT_GT(c.witness.packRejections, 0u);
}

// debt-ride (core read, 5): the one oversized grant on an empty ledger leaves a copy queued with no serial; a commit()
// with nothing to commit; a carrier the layer refuses; a commit the transfer queue takes at once; a revocation between
// a grant and the copy's enqueue.
enum class Debt { Oversized, Cancelled, Transfer };
WorldConfig debtRide(Debt d) {
  static const char* names[] = {"debt-ride/oversized", "debt-ride/cancelled", "debt-ride/transfer-queue"};
  WorldConfig w = world(names[int(d)], 2);
  w.core.tq = 2;
  w.core.residentLimit = 8;
  w.core.transferQueue = d == Debt::Transfer;
  JobPlan j = job(1, d == Debt::Cancelled ? 1 : 2);
  j.positions[0].ranges = {RangeNeed{1, 2, true, 5}};  // an oversized copy: granted only on an empty ledger
  for (PositionPlan& pp : j.positions) pp.frame.estimate = 2;
  w.jobs.push_back(j);
  if (d == Debt::Oversized) w.uncommittableCopies = 1;  // and a commit() that finds nothing to commit
  if (d == Debt::Cancelled) w.cancels = 1;              // between a grant and the copy's enqueue, or after
  return w;
}
TEST(NamedCase, DebtRide) {
  const Result r = run(debtRide(Debt::Oversized));
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.uncommittedCopies, 0u);
  EXPECT_GT(r.witness.flushes, 0u);  // its backlog has no serial to complete: a flush, with no grant, carries it
  const Result c = run(debtRide(Debt::Cancelled));
  ASSERT_TRUE(c.ok) << c.violation;
  expectComplete(c);
  EXPECT_GT(c.witness.refusedCarriers + c.witness.revokedAfterGrant, 0u);
  const Result t = run(debtRide(Debt::Transfer));
  ASSERT_TRUE(t.ok) << t.violation;
  expectComplete(t);
  EXPECT_GT(t.witness.transferCopies, 0u);
}

// packed-timeout (first read, 12; advisor, 6): one timeout over a packed submission, a mixed set, a cancelled
// attempt's later callbacks. Before N2's incident record every counted error is terminal: no timeout is retried.
WorldConfig packedTimeout(bool cancel) {
  WorldConfig w = world(cancel ? "packed-timeout/cancelled-callbacks" : "packed-timeout", 4);
  w.core.packMax = 2;
  w.core.tq = 100;
  w.jobs.push_back(job(1, 2));
  w.submissionFaults = cancel ? 0 : 1;
  w.lateFaults = cancel ? 1 : 0;  // a timeout counted over the pack after its hooks
  w.cancels = cancel ? 1 : 0;
  return w;
}
TEST(NamedCase, PackedTimeout) {
  const Result r = run(packedTimeout(false));
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.packs, 0u);
  EXPECT_TRUE(r.witness.ends.count("incident;"));
  WorldConfig pc = packedTimeout(true);
  const Result c = run(longWorld(pc));
  ASSERT_TRUE(c.ok) << c.violation;
  expectClosed(c, true);
  EXPECT_GT(c.witness.lateVerdicts, 0u);
}
// A dead attempt's late GPU completion stamped on its position's record: only the interleavings where it comes after
// the position's commit show a fault. The digest keeps which timestamps are present, not their values, so their order is
// judged in the step that writes the stamp.
TEST(Mutant, GpuDoneOfDead) {
  expectRed(packedTimeout(true), Mutation::GpuDoneOfDead,
            "record: position 0 of job 1: its GPU completion, commit and sink completion are out of order");
}

// empty-after-refusal (2D read, 3): a refusal before recording leaves the product Empty; its readers wait, then
// re-resolve.
WorldConfig emptyAfterRefusal() {
  WorldConfig w = world("empty-after-refusal", 4);
  JobPlan j = job(1, 2);
  j.positions[0].reads = {kK};
  j.positions[1].reads = {kK};
  j.positions[0].refuseBeforeRecordOnce = true;
  w.jobs.push_back(j);
  w.products[kK] = UnitPlan{1, 1, 1};
  return w;
}
TEST(NamedCase, EmptyAfterRefusal) {
  const Result r = run(emptyAfterRefusal());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.prepareRefusals, 0u);
  EXPECT_GT(r.witness.abandoned, 0u);
}

// callback-before-return (advisor, 1): a growth refused inside grow, a room waiter called inside whenRoom. The first
// position's frame of two overflows and its carried retry grows two while the second position's frame of one holds the
// rest of a budget of four: the growth fits the budget (everFits) and would wait. The layer refuses a growth inside grow
// only by the circle rule, which this loop's worlds do not reach since only the winner waits to grow, so the world
// injects that synchronous refusal (syncGrowRefusals) as the contract allows it.
WorldConfig callbackBeforeReturn() {
  WorldConfig w = world("callback-before-return", 4);
  JobPlan j = job(1, 2);
  j.positions[0].frame = UnitPlan{2, 1, 1, true, 4};
  j.positions[0].frame.carryGrowth = 2;
  w.jobs.push_back(j);
  w.earlyRooms = 1;
  w.syncGrowRefusals = 1;
  return w;
}
TEST(NamedCase, CallbackBeforeReturn) {
  const Result r = run(callbackBeforeReturn());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.growBeforeReturn, 0u);
  EXPECT_GT(r.witness.earlyRooms, 0u);
}

// cross-instance-reader (advisor, 2): within one job, a reader of another position's product, its producer rejected
// before bind, after bind and after submit, and replaced while the reader waits.
WorldConfig crossInstanceReader(int variant) {
  static const char* names[] = {"cross-instance-reader/before-bind", "cross-instance-reader/after-bind",
                                "cross-instance-reader/after-submit"};
  WorldConfig w = world(names[variant], 4);
  JobPlan j = job(1, 2);
  j.positions[0].reads = {kK};
  j.positions[1].reads = {kK};
  if (variant == 0) j.positions[0].refuseBeforeRecordOnce = true;
  w.jobs.push_back(j);
  w.products[kK] = UnitPlan{1, 1, 1, variant == 2, 2};
  if (variant == 1) w.cancels = 1;  // the producer discarded after it bound the product
  return w;
}
TEST(NamedCase, CrossInstanceReader) {
  for (int v = 0; v < 3; ++v) {
    WorldConfig w = crossInstanceReader(v);
    const Result r = run(v > 0 ? longWorld(w) : w);
    ASSERT_TRUE(r.ok) << r.violation;
    expectClosed(r, v > 0);
    EXPECT_GT(r.witness.readerWaits, 0u);
  }
}

// hold-then-retry-same-frame (the plan author, from N2's M3d checkpoint): an attempt holds the readback chunk of an
// output root written in an earlier segment; a later judged segment overflows; the carried retry on the same frame
// needs a readback. Either its growth was sized to include the held chunk and it records, or its readback is refused
// at record, uncounted, and the frame grows by the shortfall before the same placement is retried.
WorldConfig holdThenRetrySameFrame(bool growthCoversHold) {
  WorldConfig w = world(growthCoversHold ? "hold-then-retry-same-frame/growth-covers-hold"
                                         : "hold-then-retry-same-frame/refused-at-record",
                        6);
  JobPlan j = job(1, 1);
  j.positions[0].frame = UnitPlan{2, 2, 1, true, 3};  // two segments; the second overflows, needing 3
  j.positions[0].frame.holdChunk = 1;                  // held from the first segment on
  if (growthCoversHold) j.positions[0].frame.carryGrowth = 2;  // 3 - 2, plus the held chunk
  w.jobs.push_back(j);
  return w;
}
TEST(NamedCase, HoldThenRetrySameFrame) {
  const Result g = run(holdThenRetrySameFrame(true));
  ASSERT_TRUE(g.ok) << g.violation;
  expectComplete(g);
  EXPECT_GT(g.witness.heldRecorded, 0u);
  EXPECT_EQ(g.witness.heldRefusals, 0u);
  EXPECT_EQ(g.witness.ends, std::set<std::string>{"none;"});
  const Result r = run(holdThenRetrySameFrame(false));
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.heldRefusals, 0u);
  EXPECT_GT(r.witness.heldRecorded, 0u);
  EXPECT_EQ(r.witness.colds, 0u);
  EXPECT_EQ(r.witness.regrows, 1u);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
}

// producer-clean-frame-retry (the review): a clean producer of a shared product, its own frame unit overflowing
// privately, another position reading the product. The retry reads its clean producer; the producer's trust is asked
// before the retry, so neither the retry nor the reader waits on it forever.
WorldConfig producerCleanFrameRetry() {
  WorldConfig w = world("producer-clean-frame-retry", 6);
  JobPlan j = job(1, 2);
  j.positions[0].reads = {kK};
  j.positions[1].reads = {kK};
  j.positions[0].frame = UnitPlan{1, 1, 1, true, 2};  // the frame unit overflows; the producer does not
  w.jobs.push_back(j);
  w.products[kK] = UnitPlan{1, 1, 1};
  return w;
}
TEST(NamedCase, ProducerCleanFrameRetry) {
  const Result r = run(producerCleanFrameRetry());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.retries, 0u);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
}

// winner-on-admitted-producer (the review): a budget of two; positions 1 and 2 each admit a one-unit producer before
// the head resolves; the head reads 1's product; each producer's frame needs one more unit. The head waits on a claim
// already admitted, so it cannot take it over: the non-winners, which may not wait while holding, must give way.
WorldConfig winnerOnAdmittedProducer() {
  WorldConfig w = world("winner-on-admitted-producer", 2);
  w.saysWants = false;  // a later frame claims first, as one does whose earlier frames were lost
  JobPlan j = job(1, 3, 1, 0, 3);
  j.positions[0].reads = {kK};
  j.positions[1].reads = {kK};
  j.positions[2].reads = {kK + 1};
  w.jobs.push_back(j);
  w.products[kK] = UnitPlan{1, 1, 1};
  w.products[kK + 1] = UnitPlan{1, 1, 1};
  w.core.leaveRoomAhead = false;  // positions 1 and 2 hold memory first
  return w;
}
// winner-on-admitted-producer (the plan defect found in M1's review, ruled 2026-12-14: S3's claim row): the head reads
// position 1's product, whose producer is admitted; positions 1 and 2 each hold their producer's frame and park for
// room for their frame unit. The producer is not runnable, so the winner takes the claim over and the run completes.
// The walk is the review's: it reached a wait with no exit before the rule.
TEST(NamedCase, WinnerOnAdmittedProducer) {
  WorldConfig w = winnerOnAdmittedProducer();
  Core core(w.core);
  World world(w);
  std::string trace;
  std::uint32_t pools = 0;
  for (int step = 0; step < 400; ++step) {
    const std::vector<Action> acts = world.actions(core);
    if (acts.empty()) break;
    const Action* pick = &acts.front();
    if (pools < 2)
      for (const Action& a : acts)
        if (a.kind == Action::Kind::Pool && a.index == 1) {
          pick = &a;
          ++pools;
          break;
        }
    trace += std::string(name(pick->kind)) + " " + std::to_string(pick->index) + "; ";
    world.apply(core, *pick);
    ASSERT_EQ(world.check(core), "") << trace;
    if (world.final(core)) break;
  }
  ASSERT_TRUE(world.final(core)) << trace;
  EXPECT_EQ(world.checkFinal(core), "") << trace;
  EXPECT_GT(counters(core).parkTakeovers, 0u);
  const Result r = run(longWorld(w));
  ASSERT_TRUE(r.ok) << r.violation;
  expectClosed(r, true);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
}
TEST(Mutant, WinnerWaitsOnParked) {
  WorldConfig w = winnerOnAdmittedProducer();
  w.maxStates = 50'000'000;  // the mutant's deadlock lies deep in this world's space
  expectRed(w, Mutation::WinnerWaitsOnParked, "progress");
}

// winner-on-running-producer (S3's claim row): the producer holds all it needs and is not parked: the winner waits,
// revoking nothing, and the producer's submission wakes it.
WorldConfig winnerOnRunningProducer() {
  WorldConfig w = world("winner-on-running-producer", 6);
  w.saysWants = false;  // a later frame claims first, as one does whose earlier frames were lost
  JobPlan j = job(1, 2, 1, 0, 2);
  j.positions[0].reads = {kK};
  j.positions[1].reads = {kK};
  w.jobs.push_back(j);
  w.products[kK] = UnitPlan{1, 1, 1};
  return w;
}
TEST(NamedCase, WinnerOnRunningProducer) {
  {
    // The walk: position 1 instantiates first and holds its whole round before the head resolves; the head waits on it
    // before its submit, revokes nothing, and the run completes.
    WorldConfig w = winnerOnRunningProducer();
    Core core(w.core);
    World world(w);
    EXPECT_EQ(walk({1}, core, world), "");
    EXPECT_GT(counters(core).runnableWaits, 0u);
    EXPECT_EQ(counters(core).takeovers, 0u);
    EXPECT_EQ(counters(core).revocations, 0u);
  }
  const Result r = run(winnerOnRunningProducer());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.runnableWaits, 0u);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
}

// A directed walk: at each step the first enabled action, except that the instantiations of the positions listed are
// taken first, in that order (a pool effect's index is its place among the pool's effects). Returns the final check.
std::string walk(std::vector<std::uint32_t> firstPositions, Core& core, World& world) {
  std::string trace;
  for (int step = 0; step < 400; ++step) {
    const std::vector<Action> acts = world.actions(core);
    if (acts.empty()) break;
    const Action* pick = &acts.front();
    if (!firstPositions.empty())
      for (const Action& a : acts)
        if (a.kind == Action::Kind::Pool && world.pool[a.index].kind == Effect::Kind::Instantiate &&
            world.pool[a.index].pos == firstPositions.front()) {
          pick = &a;
          firstPositions.erase(firstPositions.begin());
          break;
        }
    trace += std::string(name(pick->kind)) + " " + std::to_string(pick->index) + "; ";
    world.apply(core, *pick);
    if (std::string v = world.check(core); !v.empty()) return v + "\n" + trace;
    if (world.final(core)) return world.checkFinal(core) + (world.checkFinal(core).empty() ? "" : "\n" + trace);
  }
  return "the walk did not finish\n" + trace;
}

// producer-parks-under-waiting-winner (S3's claim row): the winner first waits on a runnable producer, which then leaves
// the runnable state before it submits the product's last write (its unit overflows: a retry, waiting on growth); the
// core takes the claim over at that event. Exhaustively, at every interleaving of that event and the winner's check.
WorldConfig producerParksUnderWaitingWinner() {
  WorldConfig w = world("producer-parks-under-waiting-winner", 4);
  w.saysWants = false;  // a later frame claims first, as one does whose earlier frames were lost
  JobPlan j = job(1, 2);
  j.positions[0].reads = {kK};
  j.positions[1].reads = {kK};
  w.jobs.push_back(j);
  w.products[kK] = UnitPlan{1, 1, 1, true, 2};
  return w;
}
TEST(NamedCase, ProducerParksUnderWaitingWinner) {
  WorldConfig w = producerParksUnderWaitingWinner();
  Core core(w.core);
  World world(w);
  EXPECT_EQ(walk({1}, core, world), "");
  EXPECT_GT(counters(core).runnableWaits, 0u);
  // Its overflow verdict fails the generation at once (a publisher's rejection): the winner re-resolves and claims the
  // next one, so this departure from runnable ends the wait without a takeover of a live claim.
  EXPECT_GT(counters(core).retries + counters(core).takeovers, 0u);
  const Result r = run(longWorld(w));
  ASSERT_TRUE(r.ok) << r.violation;
  expectClosed(r, true);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
}

// winner-on-producer-waiting-on-claim (S3's claim row): the producer of what the winner reads waits on a claim of its
// own; the winner takes the claim over, and the chain ends through the winner (which reads the other claim under the
// same rule).
WorldConfig winnerOnProducerWaitingOnClaim() {
  WorldConfig w = world("winner-on-producer-waiting-on-claim", 4);
  w.saysWants = false;  // a later frame claims first, as one does whose earlier frames were lost
  JobPlan j = job(1, 3, 1, 0, 3);
  j.positions[0].reads = {kK, kK + 1};
  j.positions[1].reads = {kK, kK + 1};
  j.positions[2].reads = {kK + 1};
  w.jobs.push_back(j);
  w.products[kK] = UnitPlan{1, 1, 1};
  w.products[kK + 1] = UnitPlan{1, 1, 1};
  return w;
}
TEST(NamedCase, WinnerOnProducerWaitingOnClaim) {
  WorldConfig w = winnerOnProducerWaitingOnClaim();
  Core core(w.core);
  World world(w);
  EXPECT_EQ(walk({2, 1}, core, world), "");  // position 2 claims K+1, then 1 claims K and waits on K+1
  EXPECT_GT(counters(core).chainTakeovers, 0u);
  const Result r = run(longWorld(w));
  ASSERT_TRUE(r.ok) << r.violation;
  expectClosed(r, true);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
}

// ring-cancel-revoke (the review): a ring of one surface per position in flight, an attempt cancelled and one
// revoked, with a submit in flight or its output eligible: a surface goes back only once nothing of the dead attempt
// can still write it, and always goes back.
// Closing worlds (each closes and reaches its witnesses):
// - /cancel (2 positions, ring 1, one cancel): a cancelled attempt's surface, cancelled-but-committed included.
// - /revoke (2 positions, ring 1, one revoke): a revoked attempt's surface.
// - /both (1 position, ring 2, one of each): two dead attempts' surfaces in one ring in one run, the second dying while
//   the first still holds its surface (a double or lost return shows here).
// Bounded runs (witnesses, no closure: injections at any point multiply the interleavings past any bound tried):
// - /cancel-3p and /revoke-3p (3 positions, ring 2) and /both-2p (2 positions, ring 2): each death beside other live
//   positions in the ring.
// - /wide (3 positions, ring 2, one of each): both deaths beside a third live position, which only it reaches.
struct RingWorld {
  const char* name;
  std::uint32_t positions, ring, cancels, revokes;
};
constexpr RingWorld kRingCancel{"ring-cancel-revoke/cancel", 2, 1, 1, 0};
constexpr RingWorld kRingRevoke{"ring-cancel-revoke/revoke", 2, 1, 0, 1};
constexpr RingWorld kRingBoth{"ring-cancel-revoke/both", 1, 2, 1, 1};
constexpr RingWorld kRingCancel3{"ring-cancel-revoke/cancel-3p (bounded by design)", 3, 2, 1, 0};
constexpr RingWorld kRingRevoke3{"ring-cancel-revoke/revoke-3p (bounded by design)", 3, 2, 0, 1};
constexpr RingWorld kRingBoth2{"ring-cancel-revoke/both-2p (bounded by design)", 2, 2, 1, 1};
constexpr RingWorld kRingWide{"ring-cancel-revoke/wide (bounded by design)", 3, 2, 1, 1};
WorldConfig ringCancelRevoke(const RingWorld& rw) {
  WorldConfig w = world(rw.name, 2);
  w.jobs.push_back(job(1, rw.positions, 1, rw.ring));
  w.cancels = rw.cancels;
  w.revokes = rw.revokes;
  return w;
}
void reportRing(const Result& r) {
  std::printf("  revocations %llu cancelled-holding-surface %llu cancelled-but-committed %llu ring-race %llu\n",
              static_cast<unsigned long long>(r.witness.revocations),
              static_cast<unsigned long long>(r.witness.cancelledHoldingSurface),
              static_cast<unsigned long long>(r.witness.cancelledButCommitted),
              static_cast<unsigned long long>(r.witness.ringRace));
}
void expectRingWitnesses(const RingWorld& rw, const Result& r) {
  if (rw.revokes) EXPECT_GT(r.witness.revocations, 0u);
  if (rw.cancels) EXPECT_GT(r.witness.cancelledHoldingSurface, 0u);
  if (rw.cancels && rw.revokes) EXPECT_GT(r.witness.ringRace, 0u);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
}
TEST(NamedCase, RingCancelRevoke) {
  for (const RingWorld& rw : {kRingCancel, kRingRevoke, kRingBoth}) {
    const Result r = run(ringCancelRevoke(rw));
    reportRing(r);
    ASSERT_TRUE(r.ok) << r.violation;
    expectClosed(r, false);
    expectRingWitnesses(rw, r);
  }
}
TEST(NamedCase, RingCancelRevokeBounded) {
  for (const RingWorld& rw : {kRingCancel3, kRingRevoke3, kRingBoth2, kRingWide}) {
    WorldConfig w = ringCancelRevoke(rw);
    w.maxStates = std::min<std::uint64_t>(w.maxStates, longRun() ? kBoundedLong : 1'000'000);
    const Result r = run(w);  // bounded by design: no closure asserted
    reportRing(r);
    ASSERT_TRUE(r.ok) << r.violation;
    expectRingWitnesses(rw, r);
  }
}

// pack-quarantine-retry (the review): one attempt produces two products in one pack; one overflows and rejects the
// pack; another position reads the clean one. The clean product is quarantined with the pack (keep_clean_pack_segments
// off): never trusted from it, produced again by the retry.
WorldConfig packQuarantineRetry() {
  WorldConfig w = world("pack-quarantine-retry", 4);  // tight: the re-produced product is admitted whole
  w.core.packMax = 2;
  w.core.tq = 100;
  JobPlan j = job(1, 2);
  j.positions[0].reads = {kK, kK + 1};
  j.positions[1].reads = {kK};
  w.jobs.push_back(j);
  w.products[kK] = UnitPlan{1, 1, 1};
  w.products[kK + 1] = UnitPlan{1, 1, 1, true, 2};
  return w;
}
TEST(NamedCase, PackQuarantineRetry) {
  WorldConfig w = packQuarantineRetry();
  const Result r = run(longWorld(w));
  ASSERT_TRUE(r.ok) << r.violation;
  expectClosed(r, true);
  EXPECT_GT(r.witness.sharedRejections, 0u);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
}

// A product whose write nothing judges is read as soon as it is submitted (Claim::early). early-chain: each position makes
// a product out of the last one's, so all of them may be in flight at once; every one is trusted in order, and before any
// frame that read it commits.
WorldConfig earlyChain(std::uint32_t positions) {
  WorldConfig w = world("early-chain/" + std::to_string(positions), 4 * positions);  // room for all
  JobPlan j = job(1, positions, 1, 0, positions);
  for (std::uint32_t p = 0; p < positions; ++p) {
    j.positions[p].reads = {kK + p};
    w.products[kK + p] = UnitPlan{.judged = false};
    if (p) w.productInputs[kK + p] = {kK + p - 1};
  }
  w.jobs.push_back(j);
  w.unitReads = true;
  return w;
}
// ... and its maker is lost behind the reader: by a fault counted against its submission, whose job ends (`fault`), or by
// a cancel of its attempt. The reader, recorded by then or not, is drawn again cold, and commits.
WorldConfig earlyLost(bool fault) {
  WorldConfig w = world(fault ? "early-lost/fault" : "early-lost/cancel", 4);
  for (JobId id = 1; id <= (fault ? 2u : 1u); ++id) {
    JobPlan j = job(id, fault ? 1 : 2);
    for (PositionPlan& p : j.positions) p.reads = {kK};
    w.jobs.push_back(j);
  }
  w.products[kK] = UnitPlan{.judged = false};
  (fault ? w.submissionFaults : w.cancels) = 1;
  return w;
}
// early-behind-judged: the product's own write is not judged, and it is made of another of its frame's that is: that one
// overflows, so its rejection ends both. A reader of the first waits as for any judged product.
WorldConfig earlyBehindJudged() {
  WorldConfig w = world("early-behind-judged", 6);
  JobPlan j = job(1, 2);
  j.positions[0].reads = {kK};
  j.positions[1].reads = {kK};
  w.jobs.push_back(j);
  w.products[kK] = UnitPlan{.judged = false};
  w.products[kK + 1] = UnitPlan{1, 1, 1, true, 2};
  w.productInputs[kK] = {kK + 1};
  w.unitReads = true;
  return w;
}
// Steered to where position 0 has submitted kK, and position 1 has asked for nothing yet.
std::optional<std::vector<Action>> madeByHead(const WorldConfig& w) {
  return steer(w, [](const World& x, const Core& c, const std::vector<Action>& acts) {
    for (std::size_t i = 0; i < acts.size(); ++i) {
      const Effect* e = acts[i].kind == Action::Kind::Pool ? &x.pool[acts[i].index] : nullptr;
      if (acts[i].kind != Action::Kind::Deliver && acts[i].kind != Action::Kind::CancelAttempt &&
          !(e && e->kind == Effect::Kind::Instantiate && e->att != c.current(1, 0, 0))) return i;
    }
    return acts.size();
  }, [](const World&, const Core& c) {
    const auto k = c.claims().find(kK);
    return k != c.claims().end() && k->second.state == ClaimState::Submitted;
  });
}
TEST(NamedCase, EarlyReaders) {
  for (const std::uint32_t positions : {2u, 3u}) {
    const Result r = run(earlyChain(positions));
    ASSERT_TRUE(r.ok) << r.violation;
    expectComplete(r);
    EXPECT_GT(r.witness.earlyReads, 0u);
    if (positions > 2) EXPECT_GT(r.witness.earlyOfEarly, 0u);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  }
  {
    const Result r = run(earlyLost(true));
    ASSERT_TRUE(r.ok) << r.violation;
    expectComplete(r);
    EXPECT_GT(r.witness.dependencyStopped, 0u);
    EXPECT_GT(r.witness.sourceLostAtRecord, 0u);
    EXPECT_TRUE(r.witness.ends.count("incident;none;"));  // the maker's job stopped, the reader's not
  }
  for (const WorldConfig& w : {earlyLost(false), earlyBehindJudged()}) {
    const auto prefix = madeByHead(w);
    ASSERT_TRUE(prefix) << w.name;
    const Result r = run(w, *prefix);
    ASSERT_TRUE(r.ok) << r.violation;
    expectComplete(r);
    if (w.cancels) EXPECT_GT(r.witness.colds, 0u);
    else EXPECT_GT(r.witness.packRejections, 0u);
    EXPECT_GT(w.cancels ? r.witness.earlyReads : r.witness.readerWaits, 0u);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  }
}

// Of the frames of a shot the first that wants a product makes it, whichever walk comes first (Core::firstWanting).
// first-maker/window: each frame reads the last one's products and one more, and their walks run in any order. No frame
// waits for a later one, nothing is taken over, and each is instantiated once. `late`: their descriptions end in any order
// too, and a frame that wants what nobody has made waits for those under way before it.
WorldConfig firstMaker(std::uint32_t positions, bool late) {
  WorldConfig w = world("first-maker/window" + std::to_string(positions) + (late ? "/described-late" : ""), 6);
  JobPlan j = job(1, positions, 1, 0, positions);
  for (std::uint32_t p = 0; p < positions; ++p) {
    for (std::uint32_t k = p ? p - 1 : 0; k <= p; ++k) j.positions[p].reads.push_back(kK + k);
    j.positions[p].describedLate = late;
    w.products[kK + p] = UnitPlan{};
  }
  w.jobs.push_back(j);
  w.makersInOrder = true;
  w.walksAtMost = 1;
  return w;
}
// first-maker/another-form: the first frame's description names a product that its walk then never asks for. Who was told
// to read it starts over, once, and one of them makes it. first-maker/kept: one that it makes in its own unit, if nobody
// asked before it did. It is given nothing that its walk has passed, so nobody starts over.
WorldConfig firstMakerPasses(bool kept) {
  WorldConfig w = world(kept ? "first-maker/kept" : "first-maker/another-form", 6);
  JobPlan j = job(1, 3);
  for (PositionPlan& p : j.positions) p.reads = {kK};
  if (kept) j.positions[0].kept = {kK};
  else j.positions[0].reads = {}, j.positions[0].alsoWants = {kK};
  w.jobs.push_back(j);
  w.products[kK] = UnitPlan{};
  w.makersInOrder = true;
  w.walksAtMost = kept ? 1 : 2;
  return w;
}
// first-maker/lost: ... or it is lost with it: its attempt cancelled, or revoked, at any point. The next attempt of it
// makes the product, or a reader that asked in between.
WorldConfig firstMakerLost(bool cancel) {
  WorldConfig w = world(cancel ? "first-maker/lost/cancel" : "first-maker/lost/revoke", 4);
  JobPlan j = job(1, 2);
  for (PositionPlan& p : j.positions) p.reads = {kK};
  w.jobs.push_back(j);
  w.products[kK] = UnitPlan{};
  (cancel ? w.cancels : w.revokes) = 1;
  return w;
}
// first-maker/two-jobs: a preview and a master want the same product. The order holds within each; between them the
// store's holds, whoever claims first, and only the winner takes a claim over. Either job may be cancelled at any point,
// with the claim that its first frame was given.
WorldConfig firstMakerTwoJobs() {
  WorldConfig w = world("first-maker/two-jobs", 6);
  for (JobId id = 1; id <= 2; ++id) {
    JobPlan j = job(id, 3 - id);
    j.spec.cls = id == 2 ? Class::Edit : Class::Master;
    for (PositionPlan& p : j.positions) p.reads = {kK};
    w.jobs.push_back(j);
  }
  w.products[kK] = UnitPlan{};
  w.jobCancels = 1;
  return w;
}
// first-maker/starts: a later shot's first frame goes ahead of the frames before it. It waits for none of their
// descriptions, and is told to read nothing that they are still to make.
WorldConfig firstMakerStarts() {
  WorldConfig w = world("first-maker/starts", 6);
  JobPlan j = job(1, 3, 1, 0, 3);
  j.spec.streams[0].starts = {0, 2};
  for (PositionPlan& p : j.positions) p.reads = {kK};
  j.positions[0].describedLate = j.positions[1].describedLate = true;
  w.jobs.push_back(j);
  w.products[kK] = UnitPlan{};
  return w;
}
// The walk to its late kind, which a random walk reaches once in 10,000: the later shot's first frame has recorded the
// product, and before the core hears of it, the head asks for it and takes the claim over. The recording is dropped.
std::optional<std::vector<Action>> startOvertaken() {
  const Pick pick = [](const World& world, const Core& core, const std::vector<Action>& acts) -> std::size_t {
    const auto unheard = [&](Event::Kind k) { return std::ranges::any_of(world.events, [&](const Event& e) { return e.kind == k; }); };
    std::size_t last = acts.size();  // the scheduler when no other thread has work, then the core
    for (std::size_t i = 0; i < acts.size(); ++i) {
      if (acts[i].kind == Action::Kind::CoreStep || acts[i].kind == Action::Kind::Sched) {
        if (last == acts.size() || acts[i].kind == Action::Kind::Sched) last = i;
        continue;
      }
      if (acts[i].kind == Action::Kind::Pool) {
        const Effect& e = world.pool[acts[i].index];
        // The head is described once the product is claimed, the frame after it once the product is prepared. The head's
        // walk begins when the recording is made, and the core hears of the second description before it hears of that.
        if (e.kind == Effect::Kind::Describe && (e.pos ? !unheard(Event::Kind::Prepared) : !core.claims().count(kK))) continue;
        if (e.kind == Effect::Kind::Instantiate && e.pos == 0 && !unheard(Event::Kind::Recorded)) continue;
      }
      return i;
    }
    return last;
  };
  return steer(firstMakerStarts(), pick, [](const World& world, const Core&) { return world.witness().droppedUnits > 0; });
}
TEST(NamedCase, FirstMaker) {
  for (const WorldConfig& w : {firstMaker(2, false), firstMaker(3, false), firstMaker(2, true), firstMaker(3, true)}) {
    SCOPED_TRACE(w.name);
    const Result r = run(w);
    ASSERT_TRUE(r.ok) << r.violation;
    expectComplete(r);
    EXPECT_EQ(r.witness.takeovers + r.witness.abandoned + r.witness.colds, 0u);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  }
  for (WorldConfig w : {firstMakerPasses(false), firstMakerPasses(true), firstMakerLost(true), firstMakerLost(false),
                               firstMakerTwoJobs(), firstMakerStarts()}) {
    SCOPED_TRACE(w.name);
    const bool longOne = w.jobCancels;
    std::vector<std::vector<Action>> late;  // the coverage run's alone
    if (coverageRun() && w.name == "first-maker/starts") {
      const auto walk = startOvertaken();
      ASSERT_TRUE(walk) << "the walk did not reach the dropped recording";
      late.push_back(*walk);
    }
    const Result r = run(longOne ? longWorld(w) : w, {}, late);
    ASSERT_TRUE(r.ok) << r.violation;
    expectClosed(r, longOne);
    if (w.name != "first-maker/starts" && w.name != "first-maker/kept") EXPECT_GT(r.witness.abandoned, 0u);
    if (!w.jobCancels) EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  }
}

// What many frames read is made ahead of them (StreamSpec::makesFor): each frame reads a product of its own and of the frames
// beside it, all made ahead. Every description names all it reads, and each product is made once, for the first frame that
// needs it: the first frame's attempt makes two, the next ones' one each, and the last has nothing left to make.
WorldConfig ahead(const std::string& what, std::uint32_t positions, std::uint64_t limit = 6, Class cls = Class::Master) {
  WorldConfig w = world("ahead/" + what, limit);
  JobPlan j = job(1, positions, 1, 0, positions);
  j.spec.cls = cls;
  j.spec.streams.push_back(StreamSpec{.makesFor = 0});
  for (std::uint32_t p = 0; p < positions; ++p) {
    for (std::uint32_t k = p ? p - 1 : 0; k < std::min(p + 2, positions); ++k) j.positions[p].reads.push_back(kK + k);
    j.positions[p].ahead = {{.makes = j.positions[p].reads, .reads = {}}};
    w.products[kK + p] = UnitPlan{};
  }
  w.jobs.push_back(j);
  return w;
}
// ... all reading one, so that one attempt makes it.
WorldConfig aheadOfAll(const std::string& what, std::uint32_t positions, std::uint64_t limit = 6) {
  WorldConfig w = ahead(what, positions, limit);
  for (PositionPlan& p : w.jobs[0].positions) p.reads = {kK}, p.ahead = {{.makes = {kK}, .reads = {}}};
  return w;
}
// ahead/records: nothing goes wrong, their descriptions ending in any order (late) or not. No frame makes one of the products,
// nothing is taken over or walked twice.
WorldConfig aheadRecords(bool late) {
  WorldConfig w = ahead(std::string("records") + (late ? "/described-late" : ""), 2, 12);
  for (PositionPlan& p : w.jobs[0].positions) p.describedLate = late;
  w.onlyAhead = w.makersInOrder = true;
  w.walksAtMost = 1;
  return w;
}
TEST(Ahead, OneIsMadeForTheFirstFrameThatNeedsIt) {
  for (const WorldConfig& w : {aheadRecords(false), aheadRecords(true)}) {
    const Result r = run(w);
    ASSERT_TRUE(r.ok) << r.violation;
    expectComplete(r);
    EXPECT_EQ(r.witness.takeovers + r.witness.abandoned + r.witness.colds, 0u) << w.name;
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"}) << w.name;
  }
}
// ahead/chain: each frame reads a sum, and each sum is made of the one before it, so what makes one waits for what makes the
// last, holding nothing. In room for one frame (one) and for two (two). A light frame behind (light) reads none of them, and is
// made while they are. With an edit that wants the second sum (edit) one frame has both made ahead.
WorldConfig aheadChain(const std::string& what, std::uint64_t limit) {
  WorldConfig w = ahead("chain/" + what, 2, limit);
  JobPlan& j = w.jobs[0];
  for (std::uint32_t p = 0; p < 2; ++p) {
    j.positions[p].reads = {kK + p};
    j.positions[p].ahead = {{.makes = {kK + p}, .reads = {}}};
    if (p) j.positions[p].ahead[0].reads = w.productInputs[kK + p] = {kK + p - 1};
  }
  if (what == "light") j.positions[1].reads = {}, j.positions[1].ahead = {};
  if (what == "edit") {
    j.positions[0].reads = {kK, kK + 1};
    j.positions[0].ahead.push_back(j.positions[1].ahead[0]);
    j.positions.pop_back(), j.spec.streams[0].positions = 1;
    JobPlan e = editJob(2, 1, 1, true);
    e.positions[0].reads = {kK + 1};
    w.jobs.push_back(e);
  }
  return w;
}
TEST(Ahead, AChain) {
  for (const auto& [what, limit] : std::vector<std::pair<std::string, std::uint64_t>>{{"one", 1}, {"two", 2}, {"light", 3}, {"edit", 3}}) {
    const Result r = run(aheadChain(what, limit));
    ASSERT_TRUE(r.ok) << r.violation;
    expectComplete(r);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{what == "edit" ? "none;none;" : "none;"}) << what;
    if (what == "light") EXPECT_GT(r.witness.passedAhead, 0u);
  }
}
// What can't be made ahead ends no job, and its frame makes it as if nothing had been. Its reservation could never be held
// (too-large: the frame's own unit makes it in place), the store has no room for it (no-room: the frame keeps it to itself),
// it overflows past the retry bound (overflows: the frame does too, which ends the job by name), or its walk does without
// one of two (left-out), and what makes the other may overflow after that.
WorldConfig aheadFails(const std::string& what) {
  WorldConfig w = aheadOfAll(what, 2, 3);
  JobPlan& j = w.jobs[0];
  if (what == "too-large") {
    w.products[kK].bytes = 4;
    for (PositionPlan& p : j.positions) p.hosting = {UnitPlan{.bytes = 2}, {}};
  } else if (what == "no-room") {
    w.derivedLimit = 1, w.productBytes = 2;
    for (PositionPlan& p : j.positions) p.kept = {kK};
  } else if (what == "overflows") {
    w.products[kK] = UnitPlan{.bytes = 1, .overflow = true, .demand = 2};
    w.core.retryLimit = 0;
    w.retriesRunOut = true;
  } else {
    w.products[kK + 1] = UnitPlan{.bytes = 1, .overflow = true, .demand = 2};
    for (PositionPlan& p : j.positions) p.reads = {kK, kK + 1}, p.ahead[0].makes = {kK, kK + 1}, p.notAhead = {kK};
  }
  return w;
}
TEST(Ahead, WhatCannotBeMadeAheadEndsNoJob) {
  for (const std::string what : {"too-large", "no-room", "overflows", "left-out"}) {
    const Result r = run(aheadFails(what));
    ASSERT_TRUE(r.ok) << r.violation;
    expectComplete(r);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{what == "overflows" ? "retry-limit;" : "none;"}) << what;
    if (what != "left-out") EXPECT_GT(r.witness.leftAhead, 0u) << what;
  }
}
// It is lost with its attempt at any point (revoke, cancel), and is made again or left to its frame; overflows while the frames
// wait for it (retried); an edit takes one of its two products over (edit); its frame is lost, and it is of no use any more; the frame
// behind the first, which reads nothing, holds what the first one's product needs, and gives it up (tight); the store lets a product go before its frame has read it (let-go), or
// has room for the next one only once the last is read (waits).
WorldConfig aheadLost(const std::string& what) {
  WorldConfig w = aheadOfAll(what, what == "edit" ? 1 : 2, 3);
  if (what == "revoke") w.revokes = 1;
  if (what == "cancel") w.cancels = 1;
  if (what == "retried") w.products[kK] = UnitPlan{.bytes = 1, .overflow = true, .demand = 2, .carryGrowth = 1};
  if (what == "tight") w.core.frameLimit = w.products[kK].bytes = 2, w.jobs[0].positions[1].reads = {}, w.jobs[0].positions[1].ahead = {};
  if (what == "waits") {
    w.pooled = true, w.derivedLimit = w.productBytes = 1;
    w.jobs[0].positions[1].reads = w.jobs[0].positions[1].ahead[0].makes = {kK + 1};
    w.products[kK + 1] = UnitPlan{};
  }
  if (what == "let-go") w.pooled = true, w.derivedLimit = w.productBytes = 1;
  if (what == "edit") {
    w.jobs[0].positions[0].reads = w.jobs[0].positions[0].ahead[0].makes = {kK, kK + 1};
    w.products[kK + 1] = UnitPlan{};
    JobPlan e = editJob(2, 1, 1, true);
    e.positions[0].reads = {kK};
    w.jobs.push_back(e);
  }
  return w;
}
TEST(Ahead, WhatWasMadeAheadIsLost) {
  for (const std::string what : {"revoke", "cancel", "retried", "tight", "edit", "let-go", "waits"}) {
    const Result r = run(aheadLost(what));
    ASSERT_TRUE(r.ok) << r.violation;
    expectComplete(r);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{what == "edit" ? "none;none;" : "none;"}) << what;
  }
}
// ahead/two-jobs: two of one class want the same two products, and each may have claimed what the other goes on to read. Their
// walks stop between two asks.
WorldConfig aheadTwoJobs() {
  WorldConfig w = aheadOfAll("two-jobs", 1, 4);
  w.jobs[0].positions[0].reads = {kK, kK + 1};
  w.jobs[0].positions[0].ahead[0].makes = {kK, kK + 1};
  w.products[kK + 1] = UnitPlan{};
  JobPlan k = w.jobs[0];
  k.spec.id = 2;
  k.positions[0].reads = {kK + 1, kK};
  k.positions[0].ahead[0].makes = {kK + 1, kK};
  w.jobs.push_back(k);
  return w;
}
// ahead/taken: an edit takes one of the two products over while two frames wait for it, and is cancelled at any point. The
// frames wait for whoever makes it, and go on, without walking again and again.
WorldConfig aheadTaken() {
  WorldConfig w = aheadOfAll("taken", 2, 4);
  for (PositionPlan& p : w.jobs[0].positions) p.reads = p.ahead[0].makes = {kK, kK + 1};
  w.products[kK + 1] = UnitPlan{};
  JobPlan e = editJob(2, 1, 1, true);
  e.positions[0].reads = {kK};
  w.jobs.push_back(e);
  w.jobCancels = 1, w.cancelOnly = 2;
  w.walksAtMost = 4;
  return longWorld(w);
}
// ahead/stopped: the job is cancelled at any point. ahead/open: its stream grows, and ends, at any. ahead/starts: a later
// shot's first frame goes ahead of the frames before it; what is made for the frames behind it waits for its verdict as they
// do. ahead/starts/own: that frame needs something made for it too, which goes ahead with it. ahead/enough: what is made ahead
// counts in what keeps the GPU busy. ahead/streams: one frame begins at a time, and a second stream gets its first ones while
// the first is at its last, whose maker has begun and has no room for its resident set beside the winner's.
WorldConfig aheadBounds(const std::string& what) {
  WorldConfig w = aheadOfAll(what, what == "stopped" || what == "starts/own" ? 2 : 3, 6);
  if (what == "enough") w = ahead(what, 3, 8);
  JobPlan& j = w.jobs[0];
  if (what == "stopped") w.jobCancels = 1;
  if (what == "open") j.spec.streams[0].open = true, j.spec.streams[0].positions = 1, j.positions.pop_back();
  if (what == "starts") {
    j.spec.streams[0].starts = {0, 1};
    j.positions[1].reads = {}, j.positions[1].ahead = {};
    j.positions[2].reads = {kK + 1}, j.positions[2].ahead[0].makes = {kK + 1};
  }
  if (what == "starts/own") {
    j.spec.streams[0].starts = {0, 1};
    j.positions[1].reads = j.positions[1].ahead[0].makes = {kK + 1};
    w.products[kK + 1] = UnitPlan{};
  }
  if (what == "enough") {
    w.core.untold = w.begunAtMost = 2;
    for (std::uint32_t p = 0; p < 2; ++p) j.positions[p].reads = {kK + p}, j.positions[p].ahead[0].makes = {kK + p};
    j.positions[2].reads = {}, j.positions[2].ahead = {};
  }
  return w;
}
WorldConfig aheadStreams() {
  WorldConfig w = ahead("streams", 2, 4);
  JobPlan& j = w.jobs[0];
  w.core.untold = 1, w.core.residentLimit = 2;
  j.positions[0].reads = {}, j.positions[0].ahead = {};
  j.positions[1].reads = j.positions[1].ahead[0].makes = {kK};
  j.positions[0].ranges = {RangeNeed{1, 2}}, j.positions[1].ranges = {RangeNeed{2, 2}};
  j.spec.streams.push_back(StreamSpec{.positions = 0, .open = true});
  j.spec.streams.push_back(StreamSpec{.makesFor = 2});
  j.positions.push_back(j.positions[1]);
  j.positions[2].reads = j.positions[2].ahead[0].makes = {kK + 1}, j.positions[2].ranges = {RangeNeed{3, 2}};
  j.own[2] = {2};
  return longWorld(w);
}
TEST(Ahead, TheWinnersIsNotHeldBackByWhatWaitsForIt) {
  const Result r = run(aheadStreams());
  ASSERT_TRUE(r.ok) << r.violation;
  expectClosed(r, true);
}
TEST(Ahead, Bounds) {
  for (const WorldConfig& w : {aheadTwoJobs(), aheadBounds("stopped"), aheadBounds("open"), aheadBounds("starts"), aheadBounds("starts/own"), aheadBounds("enough")}) {
    const Result r = run(w);
    ASSERT_TRUE(r.ok) << r.violation;
    expectComplete(r);
    if (w.name != "ahead/stopped") EXPECT_EQ(r.witness.ends, std::set<std::string>{w.jobs.size() > 1 ? "none;none;" : "none;"}) << w.name;
  }
}
TEST(Ahead, AnEditThatTakesOneOverMayBeCancelled) {
  const Result r = run(aheadTaken());
  ASSERT_TRUE(r.ok) << r.violation;
  expectClosed(r, true);
}
// ahead/early: what is made ahead is read before the verdict on it, and that falls: it overflowed (one; alone: with a single
// frame to read it), or what it was made of did (chain), or its attempt is cancelled at any point (cancel). Whoever read it is drawn again, whoever waits for it isn't
// left waiting, and no frame that didn't read it is touched.
WorldConfig aheadEarly(const std::string& what) {
  WorldConfig w = what == "chain" ? aheadChain("two", 6) : aheadOfAll("", what == "alone" ? 1 : 2, 6);
  w.name = "ahead/early/" + what;
  if (what == "cancel") w.cancels = 1;
  else w.products[kK] = UnitPlan{1, 1, 1, true, 2};
  w.core.standsAfter = 0;
  w.core.retryLimit = 1;
  return what == "alone" ? w : longWorld(w);
}
TEST(Ahead, IsReadEarlyAndItsVerdictFalls) {
  for (const std::string what : {"alone", "one", "chain", "cancel"}) {
    const Result r = run(aheadEarly(what));
    ASSERT_TRUE(r.ok) << r.violation;
    expectClosed(r, what != "alone");
    EXPECT_GT(r.witness.earlyReads, 0u) << what;
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"}) << what;
  }
}
TEST(Mutant, WalksBeforeMade) { expectRed(aheadRecords(false), Mutation::WalksBeforeMade, "ahead"); }
TEST(Mutant, MakesForItsMaker) { expectRed(aheadChain("one", 1), Mutation::MakesForItsMaker, "progress"); }
TEST(Mutant, AheadEndsJob) { expectRed(aheadFails("too-large"), Mutation::AheadEndsJob, "progress"); }
TEST(Mutant, AheadNeverLeads) { expectRed(aheadLost("tight"), Mutation::AheadNeverLeads, "progress"); }
TEST(Mutant, AheadOpensAtOnce) { expectRed(aheadBounds("starts"), Mutation::AheadOpensAtOnce, "start"); }
TEST(Mutant, AheadWinnerCounts) { expectRed(aheadStreams(), Mutation::AheadWinnerCounts, "progress"); }
TEST(Mutant, AheadUncounted) { expectRed(aheadBounds("enough"), Mutation::AheadUncounted, "window"); }
// ahead-of-verdict: a product is read ahead of the verdict on its write, since the shot's writes have been holding
// (Core::expectedToStand), and here the guess is wrong at any point: the write overflowed, its submission is rejected,
// and what read it is Invalidated, and drawn again cold. It ends no job, is not counted a retry (one more would end the
// job here), and commits only what it read of a product that stands. /one: a reader. /chain: what the reader made of it
// is read on in its turn, and the first overflows, or the second. /chain/3: no
// product does, but the second frame's own unit, whose retry keeps the product it had made, though the first's isn't
// trusted by then. /each: every frame's overflows, and after the first a reader waits for the verdict again.
WorldConfig aheadOfVerdict() {
  WorldConfig w = world("ahead-of-verdict/one", 6);
  JobPlan j = job(1, 2);
  for (PositionPlan& p : j.positions) p.reads = {kK};
  w.jobs.push_back(j);
  w.products[kK] = UnitPlan{1, 1, 1, true, 2};
  w.core.standsAfter = 0;
  w.core.retryLimit = 1;
  w.walksAtMost = 4;
  return w;
}
WorldConfig aheadOfVerdictChain(std::uint32_t overflows) {
  WorldConfig w = earlyChain(3);
  w.name = "ahead-of-verdict/chain/" + std::to_string(overflows) + " (bounded by design)";
  w.maxStates = std::min<std::uint64_t>(w.maxStates, longRun() ? kBoundedLong : 1'000'000);
  for (Key k = kK; k < kK + 3; ++k) w.products[k].judged = true;
  UnitPlan& u = overflows < 3 ? w.products[kK + overflows] : w.jobs[0].positions[1].frame;
  u.overflow = true, u.demand = 2;
  w.core.standsAfter = 0;
  w.core.retryLimit = 1;
  return w;
}
WorldConfig aheadOfVerdictEach() {
  WorldConfig w = world("ahead-of-verdict/each (bounded by design)", 12);
  w.maxStates = std::min<std::uint64_t>(w.maxStates, longRun() ? kBoundedLong : 1'000'000);
  JobPlan j = job(1, 4, 1, 0, 3);
  for (std::uint32_t p = 0; p < 4; ++p) {
    for (std::uint32_t k = p ? p - 1 : 0; k <= p; ++k) j.positions[p].reads.push_back(kK + k);
    w.products[kK + p] = UnitPlan{1, 1, 1, true, 2};
  }
  w.jobs.push_back(j);
  w.core.standsAfter = 0;
  w.core.standsAfterOverflow = 2;
  w.core.retryLimit = 1;
  return w;
}
// /own: the reader's first segment overflows by itself, and its second reads the product, whose write overflowed too. Its
// own rejection and the loss come in one verdict, in a unit that makes another product (`makes`) or the frame's.
WorldConfig aheadOfVerdictOwn(bool makes) {
  WorldConfig w = aheadOfVerdict();
  w.name = makes ? "ahead-of-verdict/own/product" : "ahead-of-verdict/own/frame";
  w.maxStates = longRun() ? w.maxStates : std::min<std::uint64_t>(w.maxStates, 1'000'000);
  UnitPlan own{.bytes = 1, .segments = 2, .overflow = true, .demand = 2, .overflowAt = 0, .readsFrom = 1};
  if (makes) {
    w.jobs[0].positions[1].reads = {kK + 1};
    w.products[kK + 1] = own, w.productInputs[kK + 1] = {kK}, w.unitReads = true;
  } else {
    w.jobs[0].positions[1].frame = own;
  }
  w.walksAtMost = 0;
  return w;
}
// /all: what the worlds around it have, in one: a chain of products read ahead, one kept by its frame and made by the next,
// an overflow in the middle, an edit that comes for a product of that frame at any time, and a cancel. Nobody steers it. It
// is here for what nobody has thought of (the due check).
WorldConfig aheadOfVerdictAll() {
  WorldConfig w = world("ahead-of-verdict/all (bounded by design)", 16);
  w.maxStates = std::min<std::uint64_t>(w.maxStates, longRun() ? kBoundedLong : 1'000'000);
  JobPlan j = job(1, 4, 1, 0, 4);
  j.positions[0].reads = {kK};
  j.positions[1].reads = {kK + 2, kK + 1, kK};  // from the last of a chain, as a walk meets them: made is the first one first
  j.positions[1].kept = {kK + 2};
  j.positions[1].frame.overflow = true, j.positions[1].frame.demand = 2;
  j.positions[2].reads = {kK + 2, kK + 1};
  j.positions[3].reads = {kK, kK + 3};
  for (Key k = kK; k < kK + 4; ++k) w.products[k] = UnitPlan{.judged = k == kK + 3};
  w.productInputs[kK + 1] = {kK}, w.productInputs[kK + 2] = {kK + 1};
  w.jobs = {j, editJob(2, 1, 1, true)};
  w.jobs[1].positions[0].reads = {kK + 1};
  w.unitReads = true;
  w.cancels = 1;
  w.core.tq = 100;
  return w;
}
// trust-behind-source: a frame reads one product ahead of its trust, makes another of its own, which holds, and overflows by
// itself. Its retry may not be submitted before the edit that waits for that second product. So the product is trusted as
// soon as the first is, and not with the retry; or the frame is lost with the first one (`lost`) and somebody makes it again.
WorldConfig trustBehindSource(bool lost) {
  WorldConfig w = world(lost ? "trust-behind-source/lost" : "trust-behind-source/clean", 12);
  w.maxStates = longRun() ? w.maxStates : std::min<std::uint64_t>(w.maxStates, 1'000'000);
  JobPlan j = job(1, lost ? 3 : 2, 1, 0, lost ? 3 : 2);  // behind the third the first one's trust is still to come
  j.positions[0].reads = {kK};
  j.positions[1].reads = {kK, kK + 1};
  j.positions[1].frame.overflow = true, j.positions[1].frame.demand = 2;
  w.products[kK] = UnitPlan{.judged = false};
  w.products[kK + 1] = UnitPlan{};
  w.jobs = {j, editJob(2, 1, 1, true)};
  w.jobs[1].positions[0].reads = {kK + 1};
  if (lost) w.jobs[0].positions[2].reads = {kK, kK + 2}, w.products[kK + 2] = UnitPlan{}, w.core.tq = 100, w.cancels = 1;
  return w;
}
// The walk to the frame's retry with the edit there, while what the frame read isn't trusted: nothing runs on the GPU before
// all that can be is submitted.
std::vector<Action> toTrustBehindSource(bool lost) {
  const Pick pick = [](const World& x, const Core&, const std::vector<Action>& acts) {
    std::size_t best = acts.size();
    int least = 3;
    for (std::size_t i = 0; i < acts.size(); ++i) {
      const Action::Kind k = acts[i].kind;
      if (k == Action::Kind::CancelJob || k == Action::Kind::CancelAttempt || k == Action::Kind::EvictProduct) continue;
      const bool arrives = k == Action::Kind::AddJob;
      if (arrives && !x.witness().retries) continue;
      const int rank = arrives ? 0 : k == Action::Kind::Deliver || k == Action::Kind::Finalize ? 2 : 1;
      if (rank < least) least = rank, best = i;
    }
    return best;
  };
  const auto prefix = steer(trustBehindSource(lost), pick, [&](const World& x, const Core& c) {
    if (!x.witness().retries || !x.witness().earlyReads || !x.witness().lateJobs) return false;
    // `lost`: on to where only the GPU has something left to do, so the retry is recorded and held back.
    const std::vector<Action> acts = lost ? x.actions(c) : std::vector<Action>{};
    return std::ranges::all_of(acts, [](const Action& a) {
      return a.kind == Action::Kind::Deliver || a.kind == Action::Kind::Finalize || a.kind == Action::Kind::CancelAttempt || a.kind == Action::Kind::EvictProduct;
    });
  });
  EXPECT_TRUE(prefix);
  std::vector<Action> walk = prefix.value_or(std::vector<Action>{});
  if (lost) walk.push_back({Action::Kind::CancelAttempt, 1});  // the first frame's, and with it what the retry read
  return walk;
}
TEST(NamedCase, TrustBehindItsSource) {
  for (const bool lost : {false, true}) {
    const Result r = run(trustBehindSource(lost), toTrustBehindSource(lost));
    ASSERT_TRUE(r.ok) << r.violation;
    EXPECT_GT(r.witness.earlyReads, 0u);
    EXPECT_GT(r.witness.retries, 0u);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
  }
}
// trust-behind-later-round: a frame made one product of what isn't trusted yet and kept another to itself. The frame behind
// it made that one, of the first's. The first's retry reads it, and what its first round made is trusted without it.
WorldConfig trustBehindLaterRound() {
  WorldConfig w = world("trust-behind-later-round", 12);
  w.maxStates = longRun() ? w.maxStates : std::min<std::uint64_t>(w.maxStates, 1'000'000);
  JobPlan j = job(1, 3, 1, 0, 3);
  j.positions[0].reads = {kK};
  j.positions[1].reads = {kK + 2, kK + 1, kK};
  j.positions[1].kept = {kK + 2};
  j.positions[1].frame.overflow = true, j.positions[1].frame.demand = 2;
  j.positions[2].reads = {kK + 2, kK + 1};
  for (Key k = kK; k < kK + 3; ++k) w.products[k] = UnitPlan{.judged = false};
  w.productInputs[kK + 1] = {kK}, w.productInputs[kK + 2] = {kK + 1};
  w.jobs = {j};
  w.unitReads = true;
  return w;
}
// The walk to that retry's reading, with the third frame's submission still on the GPU.
std::vector<Action> toLaterRound() {
  const Pick pick = [](const World&, const Core&, const std::vector<Action>& acts) {
    std::size_t best = acts.size();
    int least = 3;
    for (std::size_t i = 0; i < acts.size(); ++i) {
      const Action::Kind k = acts[i].kind;
      if (k == Action::Kind::EvictProduct) continue;
      const int rank = k == Action::Kind::Deliver || k == Action::Kind::Finalize ? 2 : 1;
      if (rank < least) least = rank, best = i;
    }
    return best;
  };
  const auto prefix = steer(trustBehindLaterRound(), pick, [](const World& x, const Core&) { return x.witness().retries > 0; });
  EXPECT_TRUE(prefix);
  return prefix.value_or(std::vector<Action>{});
}
TEST(NamedCase, TrustBehindALaterRound) {
  const Result r = run(trustBehindLaterRound(), toLaterRound());
  ASSERT_TRUE(r.ok) << r.violation;
  EXPECT_GT(r.witness.earlyOfEarly, 0u);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
}
TEST(Mutant, TrustByLaterReads) {
  expectRed(trustBehindLaterRound(), Mutation::TrustByLaterReads, "due: ", toLaterRound());
  expectRed(aheadOfVerdictAll(), Mutation::TrustByLaterReads, "due: ");
}
TEST(Mutant, LossUnheard) { expectRed(trustBehindSource(true), Mutation::LossUnheard, "due: ", toTrustBehindSource(true)); }
TEST(Mutant, TrustForgotten) {
  expectRed(trustBehindSource(false), Mutation::TrustForgotten, "due: ", toTrustBehindSource(false));
  expectRed(aheadOfVerdictAll(), Mutation::TrustForgotten, "due: ");
}
TEST(NamedCase, AheadOfVerdict) {
  for (const WorldConfig& w : {aheadOfVerdict(), aheadOfVerdictChain(0), aheadOfVerdictChain(1), aheadOfVerdictChain(3), aheadOfVerdictEach(),
                               aheadOfVerdictOwn(false), aheadOfVerdictOwn(true), aheadOfVerdictAll()}) {
    SCOPED_TRACE(w.name);
    const Result r = run(w);
    ASSERT_TRUE(r.ok) << r.violation;
    if (w.name == "ahead-of-verdict/one") expectComplete(r);
    EXPECT_GT(r.witness.earlyReads, 0u);
    if (!w.jobs[0].positions[1].frame.overflow) EXPECT_GT(std::min(r.witness.dependencyStopped, r.witness.colds), 0u);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{w.jobs.size() == 1 ? "none;" : "none;none;"});
  }
}

// producer-rejected-alone: a frame's product overflows and is rejected. The retry answers it, and is not judged by the
// submission its own rejection ended: the frame is drawn twice, never a third time.
WorldConfig producerRejectedAlone() {
  WorldConfig w = world("producer-rejected-alone", 4);
  JobPlan j = job(1, 1);
  j.positions[0].reads = {kK};
  w.jobs.push_back(j);
  w.products[kK] = UnitPlan{1, 1, 1, true, 2};
  return w;
}
TEST(NamedCase, ProducerRejectedAlone) {
  const Result r = run(producerRejectedAlone());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.packRejections, 0u);
  EXPECT_EQ(r.witness.colds, 0u);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
}

// overflow-beside-rejection: a frame that overflows in private, in a pack with another frame's producer that is
// rejected. What its retry would read of that pack is quarantined, so it goes cold, whatever it could have kept. Alone
// from then on, it overflows again, and that retry is delivered.
WorldConfig overflowBesideRejection() {
  WorldConfig w = world("overflow-beside-rejection", 6);  // room for all of it: nothing waits
  w.core.packMax = 3;
  w.core.tq = 100;
  JobPlan j = job(1, 2);
  j.positions[0].frame = UnitPlan{1, 1, 1, true, 2};
  j.positions[1].reads = {kK};
  w.jobs.push_back(j);
  w.products[kK] = UnitPlan{1, 1, 1, true, 2};
  return w;
}
// two-rejections-in-a-pack: the same with both rejected. Each lay beside the other's.
WorldConfig twoRejectionsInAPack() {
  WorldConfig w = world("two-rejections-in-a-pack (bounded by design)", 6);
  w.maxStates = std::min<std::uint64_t>(w.maxStates, longRun() ? kBoundedLong : 1'000'000);
  w.core.packMax = 4;
  w.core.tq = 100;
  JobPlan j = job(1, 2);
  j.positions[0].reads = {kK};
  j.positions[1].reads = {kK + 1};
  w.jobs.push_back(j);
  w.products[kK] = UnitPlan{1, 1, 1, true, 2};
  w.products[kK + 1] = UnitPlan{1, 1, 1, true, 2};
  return w;
}
// rejection-under-a-copy: the frame's submission also carries the copy of its mesh. The rejection is about the product
// alone, so the mesh stays and the retry stands.
WorldConfig rejectionUnderACopy(Settlement s) {
  WorldConfig w = producerRejectedAlone();
  w.name = std::string("rejection-under-a-copy") + (s == Settlement::Final ? "/final" : "/interim");
  w.core.settlement = s;
  w.jobs[0].positions[0].ranges = {RangeNeed{1, 1, true, 1}};
  return w;
}
TEST(NamedCase, RejectionUnderACopy) {
  for (const Settlement s : {Settlement::Final, Settlement::Interim}) {
    const Result r = run(rejectionUnderACopy(s));
    ASSERT_TRUE(r.ok) << r.violation;
    expectComplete(r);
    EXPECT_GT(r.witness.packRejections, 0u);
    EXPECT_EQ(r.witness.colds, 0u);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  }
}
// retry-takes-a-kept-product: a frame publishes a product and keeps another to itself. A later frame claims that one, and
// when the first overflows, its retry, being the winner's, takes it over. What the first round published stands all the
// while: the retry reads it, and doesn't make it again.
WorldConfig retryTakesAKeptProduct(Settlement s) {
  WorldConfig w = world(std::string("retry-takes-a-kept-product") + (s == Settlement::Final ? "/final" : "/interim"), 6);
  w.core.settlement = s;
  JobPlan j = job(1, 2);
  j.positions[0].frame = UnitPlan{1, 1, 1, true, 2};
  j.positions[0].reads = {kK, kK + 1};
  j.positions[0].kept = {kK};
  j.positions[1].reads = {kK};
  w.jobs.push_back(j);
  w.products[kK] = UnitPlan{1, 1, 1};
  w.products[kK + 1] = UnitPlan{1, 1, 1};
  return w;
}
TEST(NamedCase, RetryTakesAKeptProduct) {
  for (const Settlement s : {Settlement::Final, Settlement::Interim}) {
    const Result r = run(retryTakesAKeptProduct(s));
    ASSERT_TRUE(r.ok) << r.violation;
    expectComplete(r);
    EXPECT_GT(r.witness.takenByRetry, 0u);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  }
}
TEST(NamedCase, RetryBesideAnothersRejection) {
  for (const WorldConfig& w : {overflowBesideRejection(), twoRejectionsInAPack()}) {
    SCOPED_TRACE(w.name);
    const Result r = run(w);
    ASSERT_TRUE(r.ok) << r.violation;
    if (w.name.find("bounded") == std::string::npos) expectComplete(r);
    EXPECT_GT(r.witness.sharedRejections, 0u);
    EXPECT_GT(r.witness.colds, 0u);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  }
}

// staged-then-mapped (the review): a staged range and two mapped ones, with room for all three and one staging copy.
WorldConfig stagedThenMapped() {
  WorldConfig w = world("staged-then-mapped", 2);
  w.core.residentLimit = 4;
  JobPlan j = job(1, 1);
  j.positions[0].ranges = {RangeNeed{1, 1, true, 1}, RangeNeed{2, 1, false, 1},
                           RangeNeed{3, 1, false, 1}};
  w.jobs.push_back(j);
  return w;
}
TEST(NamedCase, StagedThenMapped) {
  const Result r = run(stagedThenMapped());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
}

// ring-cancel-record-in-flight (the review): one surface, one position, a cancellation while the attempt's record is
// in flight, effects not reading the mark: the surface goes back only after the record returns.
WorldConfig ringCancelRecordInFlight() {
  WorldConfig w = world("ring-cancel-record-in-flight", 2);
  w.jobs.push_back(job(1, 1, 1, 1));
  w.cancels = 1;
  w.effectsReadMark = false;
  return w;
}
TEST(NamedCase, RingCancelRecordInFlight) {
  const Result r = run(ringCancelRecordInFlight());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
}

// shared-range-maker (the third review): position 0 needs staged ranges X then Y, position 1 needs Y, and there is room
// for both and Y's staging. X's queued copy keeps its staging until something carries it, and Y's staging waits for that:
// a resident wait that would strand queued debt flushes it. With a cancellation too.
WorldConfig sharedRangeMaker(bool cancel) {
  WorldConfig w = world(cancel ? "shared-range-maker/cancel" : "shared-range-maker", 4);
  w.core.residentLimit = 5;
  JobPlan j = job(1, 2);
  j.positions[0].ranges = {RangeNeed{1, 1, true, 1}, RangeNeed{2, 2, true, 1}};
  j.positions[1].ranges = {RangeNeed{2, 2, true, 1}};
  w.jobs.push_back(j);
  w.cancels = cancel ? 1 : 0;
  return w;
}
// S4's (iii) in its smallest closed world: Y's staging waits for room X's queued copy holds, and the step's flush is
// what returns it; left to a later submission, nothing submits (the progress failure follows two steps on).
TEST(Mutant, ResidentWaitStrandsDebt) {
  expectRed(sharedRangeMaker(false), Mutation::ResidentWaitStrandsDebt, "resident (iii)");
}
TEST(NamedCase, SharedRangeMaker) {
  for (bool cancel : {false, true}) {
    WorldConfig w = sharedRangeMaker(cancel);
    const Result r = run(longWorld(w));
    ASSERT_TRUE(r.ok) << r.violation;
    expectClosed(r, cancel);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  }
}

// winner-on-two-neighbours (the fourth review): the head needs A and B; position 1 produces A, position 2 produces B;
// their admissions alternate with the head's restarts. A winner that took a claim over keeps every claim it holds
// across its restarts, so the run ends.
WorldConfig winnerOnTwoNeighbours() {
  WorldConfig w = world("winner-on-two-neighbours", 3);
  JobPlan j = job(1, 3, 1, 0, 3);
  j.positions[0].reads = {kK, kK + 1};
  j.positions[1].reads = {kK};
  j.positions[2].reads = {kK + 1};
  w.jobs.push_back(j);
  w.products[kK] = UnitPlan{1, 1, 1};
  w.products[kK + 1] = UnitPlan{1, 1, 1};
  w.core.leaveRoomAhead = false;  // the neighbours are admitted first
  return w;
}
TEST(NamedCase, WinnerOnTwoNeighbours) {
  WorldConfig w = winnerOnTwoNeighbours();
  const Result r = run(longWorld(w));
  ASSERT_TRUE(r.ok) << r.violation;
  expectClosed(r, true);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
}

// winner-reads-submitted-sibling (the fifth review): position 1 produces K (clean) and K+1 (its first try overflows);
// the head reads both, under interim settlement. The guard (winnerClaims) keeps a producer whose product the winner
// reads is submitted from revocation for its other product until the submitted one settles. In M1's core that window
// is not reached: K's trust count fires once every earlier serial is final, which at the producer's verdict leaves
// nothing outstanding, and a retry's new claim the winner resolves while it is Claimed is taken over at the resolve.
// So /3 closes and asserts the window unreached (a change that reaches it turns this red); /4 is a bounded run.
// M2's two-job world (another job's earlier serial holds the count) decides the guard.
WorldConfig winnerReadsSubmittedSibling(std::uint64_t frames) {
  WorldConfig w = world("winner-reads-submitted-sibling/" + std::to_string(frames), frames);
  JobPlan j = job(1, 2);
  j.positions[0].reads = {kK, kK + 1};
  j.positions[1].reads = {kK, kK + 1};
  w.jobs.push_back(j);
  w.products[kK] = UnitPlan{1, 1, 1};
  w.products[kK + 1] = UnitPlan{1, 1, 1, true, 2};
  return w;
}
TEST(NamedCase, WinnerReadsSubmittedSibling) {
  {
    WorldConfig w = winnerReadsSubmittedSibling(3);
    Core core(w.core);
    World world(w);
    EXPECT_EQ(walk({1}, core, world), "");
    EXPECT_EQ(counters(core).siblingWaits, 0u);
  }
  WorldConfig w = winnerReadsSubmittedSibling(3);
  const Result r = run(longWorld(w));
  ASSERT_TRUE(r.ok) << r.violation;
  expectClosed(r, true);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  EXPECT_EQ(r.witness.siblingWaits, 0u) << "the window is reached: give the guard its witness";
}
TEST(NamedCase, WinnerReadsSubmittedSiblingWideBounded) {
  WorldConfig w = winnerReadsSubmittedSibling(4);
  w.name += " (bounded by design)";
  w.maxStates = std::min<std::uint64_t>(w.maxStates, longRun() ? kBoundedLong : 1'000'000);
  const Result r = run(w);  // bounded: no closure asserted
  ASSERT_TRUE(r.ok) << r.violation;
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
}

// dependency-stop-failed-not-invalidated (N2's #408 review, behaviour B): the frame reads K, produced in its own
// instance with a first try that overflows; the frame's recording has two segments. A segment stopped by K's failure
// while the recording still has one unsubmitted ends Failed with no incident instead of Invalidated. The loop treats
// it as Invalidated (a dependency's stop, the same retry), so both branches end the same.
WorldConfig dependencyStopFailedNotInvalidated(bool fails) {
  WorldConfig w = world(fails ? "dependency-stop-failed-not-invalidated" : "dependency-stop-failed-not-invalidated/control", 4);
  JobPlan j = job(1, 1);
  j.positions[0].reads = {kK};
  j.positions[0].frame.segments = 2;
  w.jobs.push_back(j);
  w.products[kK] = UnitPlan{1, 1, 1, true, 2};
  w.dependencyStopFails = fails;
  return w;
}
TEST(NamedCase, DependencyStopFailedNotInvalidated) {
  for (bool fails : {false, true}) {
    WorldConfig w = dependencyStopFailedNotInvalidated(fails);
    const Result r = run(w);
    ASSERT_TRUE(r.ok) << r.violation;
    expectClosed(r, false);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
    if (fails) EXPECT_GT(r.witness.dependencyStopFailed, 0u);
    std::printf("  dependency stops ended Failed %llu\n", static_cast<unsigned long long>(r.witness.dependencyStopFailed));
  }
}

// fits-only-cold: a head that fits the device only without its carry.
WorldConfig fitsOnlyCold() {
  WorldConfig w = world("fits-only-cold", 3);
  JobPlan j = job(1, 1);
  j.positions[0].frame = UnitPlan{2, 1, 1, true, 3};
  j.positions[0].frame.carryGrowth = 2;
  w.jobs.push_back(j);
  return w;
}
TEST(NamedCase, FitsOnlyCold) {
  const Result r = run(fitsOnlyCold());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.colds, 0u);
  EXPECT_TRUE(r.witness.ends.count("none;"));
}

// ---- M2: several jobs on one device -------------------------------------------------------------------------------

// Prints a world's rework figures (the edit dependency's forms are chosen on them).
void reportRework(const char* what, const Result& r) {
  std::printf("  %s: edit takeovers %llu, recordings dropped %llu (estimate %llu), lent submissions %llu (estimate %llu)\n",
              what, static_cast<unsigned long long>(r.witness.editTakeovers),
              static_cast<unsigned long long>(r.witness.droppedUnits),
              static_cast<unsigned long long>(r.witness.droppedEstimate),
              static_cast<unsigned long long>(r.witness.inheritedSubmits),
              static_cast<unsigned long long>(r.witness.inheritedEstimate));
}

// two-classes: an edit job and a master job on one device under a budget of one frame. Edit before master at admission
// and at submission (B17: the class check after every step), every head committing in its turn.
WorldConfig twoClasses(bool editLate) {
  WorldConfig w = world(editLate ? "two-classes/edit-arrives" : "two-classes", 1);
  w.core.leaveRoomAhead = editLate;  // jobs that start together: the classes' own rules order their asks
  w.jobs.push_back(job(1, 2));
  w.jobs.push_back(editJob(2, 1, 1, editLate));
  return w;
}
TEST(Classes, EditBeforeMasterUnderOneFrame) {
  for (bool late : {false, true}) {
    WorldConfig w = twoClasses(late);
    const Result r = run(late ? longWorld(w) : w);
    ASSERT_TRUE(r.ok) << r.violation;
    expectClosed(r, late);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
    if (late) EXPECT_GT(r.witness.lateJobs, 0u);
    // Both master positions lost to the edit, their asks in flight at once: each counts the other's as held only until
    // its answer, which is an event at which every deferral is judged again, so neither holds the other (S4's cover).
    // The second asks beside the first only where it leaves it no room.
    if (late && !coverageRun()) {
      w.core.leaveRoomAhead = false;
      const Result beside = explore(longWorld(w));
      ASSERT_TRUE(beside.ok) << beside.violation;
      EXPECT_GE(beside.witness.coverLostAsksTogether, 2u);
    }
    // A stale pass answered Wait: 0 by construction under the rule (its read counts the asks in flight, so the pass the
    // frames-held-only read would make defers instead); not evidence on its own. The pre-fix read reaches one here.
    if (!late) EXPECT_EQ(r.witness.staleWaited, 0u);
  }
}
// The pre-fix read (frames held only) in two-classes: the edit's attempt releases and master position 1's admission is
// asked; in that window lost position 0's retry passes cover on the byte that ask will take, asks, and is answered Wait
// (a wasted ask, its Wait and a room waiter: under the stacked commit's head of line, a Wait that holds back the first
// asks behind it).
TEST(Mutant, CoverReadsHeldOnly) {
  if (!mutantsRun()) GTEST_SKIP() << "mutants are not this run's";
  WorldConfig m = twoClasses(false);
  m.core.mutation = Mutation::CoverReadsHeldOnly;
  m.name += "/cover-reads-held-only";
  const Result r = explore(m);
  ASSERT_TRUE(r.ok) << r.violation;
  std::printf("[mutant] %-48s -> witness: stale passes answered Wait %llu\n", m.name.c_str(),
              (unsigned long long)r.witness.staleWaited);
  EXPECT_GT(r.witness.staleWaited, 0u) << "the pre-fix read went unseen";
}
TEST(Mutant, MasterAdmitUnderEdit) { expectRed(twoClasses(false), Mutation::MasterAdmitUnderEdit, "class"); }
TEST(Mutant, MasterSubmitUnderEdit) {
  WorldConfig w = twoClasses(false);
  w.core.frameLimit = 2;  // room for both: only the credit gate orders the master's submission
  expectRed(w, Mutation::MasterSubmitUnderEdit, "class");
}

// two-streams: one job of two streams (shards), each in order, sharing the device (a window of one per stream).
TEST(Classes, TwoStreamsOfOneJob) {
  WorldConfig w = world("two-streams", 2);
  JobPlan j = job(1, 2, 1, 0, 1);
  j.spec.streams.push_back(StreamSpec{2, 0});
  w.jobs.push_back(j);
  const Result r = run(longWorld(w));
  ASSERT_TRUE(r.ok) << r.violation;
  expectClosed(r, true);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
}

// shared-claim-two-classes (the plan's M2 model: two classes, two streams and two jobs sharing a claim): a master job
// of two streams reading K, and an edit job reading K too, every instantiation order among the three (the edit's
// arrival at every point is two-classes/edit-arrives').
WorldConfig sharedClaimTwoClasses(EditDependency d) {
  WorldConfig w = world(std::string("shared-claim-two-classes/") + name(d), 3);
  w.core.editDependency = d;
  JobPlan m = job(1, 1);
  m.spec.streams.push_back(StreamSpec{1, 0});
  m.positions[0].reads = {kK};
  w.jobs.push_back(m);
  JobPlan e = editJob(2, 1, 1);
  e.positions[0].reads = {kK};
  w.jobs.push_back(e);
  w.products[kK] = UnitPlan{1, 1, 1};
  return w;
}
// Bounded by design: three attempts of two classes over one claim do not close in minutes (16.9M states explored to
// 30M transitions on the MacBook without closing). The narrow world that closes and reaches the same witnesses is
// edit-behind-master-prefix; this one asserts no violation, both forms' witnesses and clean ends.
TEST(Classes, SharedClaimTwoClasses) {
  for (EditDependency d : {EditDependency::Takeover, EditDependency::Inherit}) {
    WorldConfig w = sharedClaimTwoClasses(d);
    w.name += " (bounded by design)";
    w.maxStates = std::min<std::uint64_t>(w.maxStates, longRun() ? kBoundedLong : 1'000'000);
    const Result r = run(w);
    ASSERT_TRUE(r.ok) << r.violation;
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
    EXPECT_GT(r.witness.readerWaits, 0u);
    reportRework(name(d), r);
  }
}

// edit-behind-master-prefix (the core read, finding 6): a master's instance produces U (K2, unrelated to the edit) and
// then P (K) before its frame; an edit arriving at any point reads K. Under Takeover the edit takes K over while the
// master has not submitted it (the master's recorded units are the rework); under Inherit the master's whole round is
// admitted and submitted as edit work ahead of the edit (its estimate is the cost).
WorldConfig editBehindMasterPrefix(EditDependency d) {
  WorldConfig w = world(std::string("edit-behind-master-prefix/") + name(d), 6);
  w.core.editDependency = d;
  w.core.tq = 100;
  JobPlan m = job(1, 1);
  m.positions[0].reads = {kK + 1, kK};  // U (K+1) first, then P (K), then the frame
  m.positions[0].frame.estimate = 4;    // the master's frame: the heavy part of its round
  w.jobs.push_back(m);
  JobPlan e = editJob(2, 1, 1, true);
  e.positions[0].reads = {kK};
  w.jobs.push_back(e);
  w.products[kK] = UnitPlan{1, 1, 1};
  w.products[kK + 1] = UnitPlan{1, 1, 2};
  return w;
}
TEST(Classes, EditBehindMasterPrefix) {
  for (EditDependency d : {EditDependency::Takeover, EditDependency::Inherit}) {
    WorldConfig w = editBehindMasterPrefix(d);
    const Result r = run(longWorld(w));
    ASSERT_TRUE(r.ok) << r.violation;
    expectClosed(r, true);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
    if (d == EditDependency::Takeover) EXPECT_GT(r.witness.editTakeovers, 0u);
    if (d == EditDependency::Inherit) EXPECT_GT(r.witness.inheritedSubmits, 0u);
    reportRework(name(d), r);
  }
}
TEST(Mutant, NoEditDependency) {
  WorldConfig w = editBehindMasterPrefix(EditDependency::Takeover);
  expectRed(w, Mutation::NoEditDependency, "progress");
}

// edit-needs-parked-master (the core read, finding 6): a master whose first round was submitted and overflowed holds
// its frame in its retry round and waits for credit, which the edit's own gate withholds; the edit, arriving at any
// point, needs that memory. A retry round's holdings are revocable (the holdings table: an admitted frame and unsubmitted
// recordings), so the edit's winner revokes it; with M1's rule (none after a first submit) the edit waits for ever.
WorldConfig editNeedsParkedMaster() {
  WorldConfig w = world("edit-needs-parked-master", 4);
  JobPlan m = job(1, 1);
  m.positions[0].frame = UnitPlan{2, 1, 1, true, 3};
  m.positions[0].frame.carryGrowth = 1;
  w.jobs.push_back(m);
  w.jobs.push_back(editJob(2, 1, 2, true));
  return w;
}
TEST(Classes, EditNeedsParkedMaster) {
  const Result r = run(editNeedsParkedMaster());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
  EXPECT_GT(r.witness.retries, 0u);
  EXPECT_GT(r.witness.revocations, 0u);
}
TEST(Mutant, RetryRoundsHeld) { expectRed(editNeedsParkedMaster(), Mutation::RetryRoundsHeld, "cover"); }

// master-credit-wait-under-edit (the coordinator's word, 2026-12-14): a master producer P waits for credit behind
// another master's submitted backlog while the master winner reads its product (P is runnable: S3's credit-only wait);
// an edit then arrives, at every later point, admitted for its first unit and needing for its second memory the masters
// hold. The state the case names (a master winner waiting while an edit attempt is unsubmitted) cannot be reached: the
// winner is the edit's head from the moment the edit arrives (S4), so the master's wait is a non-winner's from then and
// the edit's own wait is covered by the master's draining submission or by revoking the producer (unsubmitted, so
// revocable). The edit reads only its own product: the edit's dependency on a master's claim is edit-behind-master-prefix.
WorldConfig masterCreditWaitUnderEdit(EditDependency d) {
  WorldConfig w = world(std::string("master-credit-wait-under-edit/") + name(d), 4);
  w.saysWants = false;  // a later frame claims first, as one does whose earlier frames were lost
  w.core.editDependency = d;
  w.core.tq = 4;
  JobPlan m = job(1, 2);
  m.positions[0].reads = {kK};
  m.positions[1].reads = {kK};
  for (PositionPlan& pp : m.positions) pp.frame.estimate = 2;
  w.jobs.push_back(m);
  JobPlan b = job(2, 1);  // a younger master whose submission fills the backlog
  b.positions[0].frame.estimate = 3;
  w.jobs.push_back(b);
  JobPlan e = editJob(3, 1, 1, true);
  e.positions[0].reads = {kK + 5};  // produced in its own instance: two units, admitted one after the other
  w.jobs.push_back(e);
  w.products[kK] = UnitPlan{1, 1, 2};
  w.products[kK + 5] = UnitPlan{1, 1, 1};
  return w;
}
// The walk to the case's state: position 1 claims K first (position 0's instantiation waits until K is admitted, so the
// winner reads it rather than taking it over at its resolve); the younger master is granted before the producer asks
// for credit, and nothing completes; the edit has not arrived. It ends with the producer recorded and refused credit
// while the winner waits on it.
std::optional<std::vector<Action>> toMasterCreditWait(const WorldConfig& w) {
  const Pick pick = [](const World& world, const Core& core, const std::vector<Action>& acts) -> std::size_t {
    const AttemptId p = core.current(1, 0, 1), b = core.current(2, 0, 0);
    for (std::size_t i = 0; i < acts.size(); ++i) {
      const Action& a = acts[i];
      switch (a.kind) {
        case Action::Kind::CoreStep:
        case Action::Kind::Sched:
        case Action::Kind::Stream: return i;
        case Action::Kind::Pool: {
          const Effect& e = world.pool[a.index];
          if (e.kind == Effect::Kind::Instantiate && e.job == 1 && e.pos == 0) {
            const auto it = core.claims().find(kK);
            if (it == core.claims().end() || it->second.state < ClaimState::Admitted) continue;
          }
          if (e.kind == Effect::Kind::Record && e.att == p && (!b || core.phase(b) < Phase::Submitted)) continue;
          return i;
        }
        case Action::Kind::PoolEnd: return i;
        default: continue;  // nothing completes, nothing is injected, the edit has not arrived
      }
    }
    return acts.size();
  };
  const Goal goal = [](const World&, const Core& core) {
    const AttemptId p = core.current(1, 0, 1);
    return p && core.phase(p) == Phase::Recorded && counters(core).creditWaits > 0 &&
           counters(core).runnableWaits > 0;
  };
  return steer(w, pick, goal);
}
TEST(NamedCase, MasterCreditWaitUnderEdit) {
  for (EditDependency d : {EditDependency::Takeover}) {
    WorldConfig w = masterCreditWaitUnderEdit(d);
    const std::optional<std::vector<Action>> prefix = toMasterCreditWait(w);
    ASSERT_TRUE(prefix) << "the walk did not reach a producer in credit wait under a waiting winner";
    w.name += "/from-credit-wait";
    longWorld(w);
    const Result r = run(w, *prefix);
    ASSERT_TRUE(r.ok) << r.violation;
    expectClosed(r, true);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;none;"});
    EXPECT_GT(r.witness.runnableWaits, 0u);  // the master winner waited on its producer in credit wait
    EXPECT_GT(r.witness.lateJobs, 0u);       // and the edit arrived from there, at every later point
    reportRework(name(d), r);
  }
}

// winner-reads-submitted-sibling/two-jobs (the entry item "the sibling window"): M1's world with a younger job whose
// submission, made after the producer's, holds the producer's clean product's trust count past the producer's verdict,
// so the producer is in its retry round (not runnable while its growth is asked) with its other product still
// submitted. The fifth review's guard (winnerClaims) waits there for the submitted product to settle.
WorldConfig siblingTwoJobs(std::uint64_t frames) {
  WorldConfig w = winnerReadsSubmittedSibling(frames);
  w.name = "winner-reads-submitted-sibling/two-jobs/" + std::to_string(frames);
  w.jobs.push_back(job(2, 1));
  return w;
}

// The window the guard is for, reached. It needs keep_clean_pack_segments on (off, the producer's overflow rejects its
// serial and quarantines the sibling, whose generation fails at the verdict, so no sibling stays submitted into the
// retry round) and three jobs: an older one (its head the first winner, so the head reading both products resolves the
// retry's new claim while it is not the winner, and reads it), the producer's, and a younger one whose serial, covered
// by the sibling's trust mark, is still outstanding when the older job's commit makes the reader the winner. The walk:
// the producer (position 1) claims both and submits first, the older job second, the younger third; serials 1 and 2
// complete; the older job's commit runs, then the producer's retry (claiming K+1 again), then the reader's instantiation
// (reading K submitted and K+1 claimed); then the core processes the commit: the reader is the winner, K+1's producer is
// instantiating (not runnable) and K is submitted.
WorldConfig siblingThreeJobsKeepClean() {
  WorldConfig w = world("winner-reads-submitted-sibling/three-jobs/keep-clean", 7);
  w.saysWants = false;  // a later frame claims first, as one does whose earlier frames were lost
  w.core.keepCleanPackSegments = true;
  w.core.tq = 100;  // credit orders nothing here: the walk orders the submissions
  w.core.leaveRoomAhead = false;  // so does it the frames' asks
  w.jobs.push_back(job(3, 1));  // older
  JobPlan j = job(1, 2);
  j.positions[0].reads = {kK, kK + 1};
  j.positions[1].reads = {kK, kK + 1};
  w.jobs.push_back(j);
  w.jobs.push_back(job(2, 1));  // younger
  w.products[kK] = UnitPlan{1, 1, 1};
  w.products[kK + 1] = UnitPlan{1, 1, 1, true, 2};
  return w;
}
std::optional<std::vector<Action>> toSiblingWindow(const WorldConfig& w) {
  const Pick pick = [](const World& world, const Core& core, const std::vector<Action>& acts) -> std::size_t {
    const AttemptId old = core.current(3, 0, 0), wr = core.current(1, 0, 0), p = core.current(1, 0, 1),
                    young = core.current(2, 0, 0);
    const auto submittedBy = [&](AttemptId a) {
      for (const World::Sub& s : world.subs)
        if (a && s.atts.count(a)) return true;
      return false;
    };
    bool retryOut = false;
    for (const Effect& e : world.pool) retryOut |= e.kind == Effect::Kind::Retry && e.att == p;
    const bool oldCommitted = !world.guards.at(3).committed.empty();
    const bool readerInstantiated = wr && world.insts.count(wr);
    const auto k1 = core.claims().find(kK + 1);
    const bool reclaimed = k1 != core.claims().end() && k1->second.gen >= 2;
    for (std::size_t i = 0; i < acts.size(); ++i) {
      const Action& a = acts[i];
      switch (a.kind) {
        case Action::Kind::CoreStep:
          if (oldCommitted && !readerInstantiated) continue;  // the commit is processed after the reader resolved
          return i;
        case Action::Kind::Sched:
        case Action::Kind::PoolEnd: return i;
        case Action::Kind::Pool: {
          const Effect& e = world.pool[a.index];
          if (e.kind == Effect::Kind::Instantiate && e.att == wr && !reclaimed) continue;
          if (e.kind == Effect::Kind::Retry && e.att == p && !oldCommitted) continue;
          if (e.kind == Effect::Kind::Submit) {
            const AttemptId by = e.entries.empty() ? 0 : e.entries.front().att;
            if (by == old && !submittedBy(p)) continue;
            if (by == young && !submittedBy(old)) continue;
          }
          return i;
        }
        case Action::Kind::Stream: {
          const Effect& e = world.streamQ[a.index].front();
          if (e.kind == Effect::Kind::Commit && e.job == 3 && !retryOut) continue;
          return i;
        }
        case Action::Kind::Deliver:
        case Action::Kind::Finalize: {
          const World::Sub* next = nullptr;
          for (const World::Sub& s : world.subs)
            if (!s.final) {
              next = &s;
              break;
            }
          if (next && young && next->atts.count(young)) continue;  // the younger serial stays outstanding
          return i;
        }
        default: continue;
      }
    }
    return acts.size();
  };
  const Goal goal = [](const World&, const Core& core) { return counters(core).siblingWaits > 0; };
  return steer(w, pick, goal);
}
TEST(NamedCase, WinnerReadsSubmittedSiblingKeepClean) {
  WorldConfig w = siblingThreeJobsKeepClean();
  const std::optional<std::vector<Action>> prefix = toSiblingWindow(w);
  ASSERT_TRUE(prefix) << "the walk did not reach the sibling window";
  {
    // The narrow form: from the window, the first enabled action at each step, to the end.
    Core core(w.core);
    World world(w);
    for (const Action& a : *prefix) world.apply(core, a);
    EXPECT_GT(counters(core).siblingWaits, 0u);
    for (int step = 0; step < 600 && !world.final(core); ++step) {
      const std::vector<Action> acts = world.actions(core);
      if (acts.empty()) break;
      world.apply(core, acts.front());
      ASSERT_EQ(world.check(core), "");
    }
    ASSERT_TRUE(world.final(core));
    EXPECT_EQ(world.checkFinal(core), "");
  }
  // From the window, every interleaving to a bound (bounded by design: three jobs do not close in minutes).
  w.name += "/from-window (bounded by design)";
  w.maxStates = std::min<std::uint64_t>(w.maxStates, longRun() ? kBoundedLong : 1'000'000);
  const Result r = run(w, *prefix);
  ASSERT_TRUE(r.ok) << r.violation;
  EXPECT_GT(r.witness.siblingWaits, 0u);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;none;"});
}

// With keep_clean_pack_segments off (the setting until N2's M3d) the window is unreachable: the producer's overflow
// rejects its serial and quarantines the sibling, whose generation fails at the verdict. The entry item's two-job world
// (a younger job holding the trust count) asserts its absence; it does not close in minutes (18.8M states explored to
// 30M transitions on the MacBook without closing), so it is a bounded run that turns red if the window is reached.
TEST(NamedCase, WinnerReadsSubmittedSiblingTwoJobs) {
  WorldConfig w = siblingTwoJobs(5);
  w.name += " (bounded by design)";
  w.maxStates = std::min<std::uint64_t>(w.maxStates, longRun() ? kBoundedLong : 1'000'000);
  const Result r = run(w);
  ASSERT_TRUE(r.ok) << r.violation;
  EXPECT_EQ(r.witness.siblingWaits, 0u) << "the window is reached with keep_clean_pack_segments off";
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
}

// pool-wait-idle-other-size (the entry item "a Wait at the frame pool's bound is reclaimed and readmitted"): the layer
// holds idle chunks of other sizes at the bound and answers "wait" until a reclaim. Without a reclaim thread, the core
// calls Device::reclaim() when an admission waits and nothing is in flight; with one, the layer frees them itself.
WorldConfig poolWaitIdleOtherSize(bool reclaimThread) {
  WorldConfig w = world(reclaimThread ? "pool-wait-idle-other-size/reclaim-thread" : "pool-wait-idle-other-size", 3);
  w.pooled = true;
  w.core.reclaimThread = reclaimThread;
  JobPlan j = job(1, 3, 1, 0, 2);  // a window of two: an admission can wait while another frame is in flight
  j.positions[0].frame.bytes = 2;
  j.positions[1].frame.bytes = 1;
  j.positions[2].frame.bytes = 3;
  w.jobs.push_back(j);
  return w;
}
TEST(NamedCase, PoolWaitIdleOtherSize) {
  for (bool thread : {false, true}) {
    const Result r = run(poolWaitIdleOtherSize(thread));
    ASSERT_TRUE(r.ok) << r.violation;
    expectComplete(r);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
    EXPECT_GT(r.witness.idleWaits, 0u);
    if (!thread) EXPECT_GT(r.witness.reclaims, 0u);
    // With a reclaim thread the core asks for a reclaim only as the pool fallback's evidence, which never fires here.
    if (thread) EXPECT_EQ(r.witness.poolFallbacks, 0u);
  }
}
// pool-room-said-late: the winner holds its product's frame and waits for its own, whose room an idle chunk of another size
// takes. The layer's own thread frees that chunk and is slow to call. A reclaim of the core's in between frees nothing, and is
// no proof that nothing comes: the ticket is registered again before its answer.
WorldConfig roomSaidLate() {
  WorldConfig w = world("pool-room-said-late", 5);
  w.pooled = true;
  w.core.reclaimThread = true;
  w.initialIdle = {{0, 2}};
  JobPlan j = job(1, 1, 3);
  j.positions[0].reads = {kK};
  w.products[kK] = UnitPlan{};
  w.jobs.push_back(j);
  return w;
}
TEST(NamedCase, PoolRoomSaidLate) {
  const Result r = run(roomSaidLate());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  EXPECT_GT(r.witness.lateRooms, 0u);
}
TEST(Mutant, SkipRoomRecheck) { expectRed(roomSaidLate(), Mutation::SkipTicketRecheck, "room:"); }
TEST(Mutant, NoReclaim) { expectRed(poolWaitIdleOtherSize(false), Mutation::NoReclaim, "return: stranded frame ticket"); }

// ---- M2: what the edit gate holds (the first stopping point's review) ---------------------------------------------
// The edit gate (S5) keeps a master's holdings from returning by its own progress: an admitted master frame is never
// submitted while an edit waits, a staged master copy is never committed. So every wait of the winner is covered by
// the gate's holdings too, whenever they become revocable, not only at the moment the wait was answered.

// edit-parks-behind-master: a master holds two of a budget of three; a late edit of two positions (one and two bytes)
// parks its second as a non-winner. The first commits and returns one byte, which wakes nothing; the second, now the
// winner, needs the master's frame, which the gate holds unsubmitted.
WorldConfig editParksBehindMaster() {
  WorldConfig w = world("edit-parks-behind-master", 3);
  w.jobs.push_back(job(1, 1, 2));
  JobPlan e = editJob(2, 2, 1, true);
  e.positions[1].frame.bytes = 2;
  w.jobs.push_back(e);
  return w;
}
TEST(Classes, EditParksBehindMaster) {
  const Result r = run(editParksBehindMaster());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
  EXPECT_GT(r.witness.revocations, 0u);
}

// edit-needs-parked-master/tight: edit-needs-parked-master under a budget of three, so the edit can wait while the
// master's retry is instantiating (draining then, revocable once its carried round is) and the gate holds it after.
TEST(Classes, EditNeedsParkedMasterTight) {
  WorldConfig w = editNeedsParkedMaster();
  w.name += "/tight";
  w.core.frameLimit = 3;
  const Result r = run(w);
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
}

// edit-behind-staged-master: a master allocates a range of two and stages two; an edit arriving at any point makes
// another range of two and stages two under a resident limit of seven. The master's copy is a master act the gate
// holds, so its range and staging return only by revoking the master.
WorldConfig editBehindStagedMaster() {
  WorldConfig w = world("edit-behind-staged-master", 2);
  w.core.residentLimit = 7;
  JobPlan m = job(1, 1);
  m.positions[0].ranges = {RangeNeed{1, 2, true, 1}};
  w.jobs.push_back(m);
  JobPlan e = editJob(2, 1, 1, true);
  e.positions[0].ranges = {RangeNeed{2, 2, true, 1}};
  w.jobs.push_back(e);
  return w;
}
TEST(Classes, EditBehindStagedMaster) {
  const Result r = run(editBehindStagedMaster());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
  EXPECT_GT(r.witness.revocations, 0u);
}

// edit-behind-staged-textures: the same with a mapped range before the staged one, as a set of meshes and textures is on a
// device that maps its memory; what the master holds is five, which with the edit's four passes a limit of eight.
WorldConfig editBehindStagedTextures() {
  WorldConfig w = editBehindStagedMaster();
  w.name = "edit-behind-staged-textures";
  w.core.residentLimit = 8;
  w.jobs[0].positions[0].ranges = {RangeNeed{3, 1, false, 1}, RangeNeed{1, 2, true, 1}};
  return w;
}
TEST(Classes, EditBehindStagedTextures) {
  const Result r = run(editBehindStagedTextures());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
  EXPECT_GT(r.witness.revocations, 0u);
}

// staging-returned-at-completion (the second review): a master's first position publishes a staged range of two (its
// staging returned at its carrier's completion), its second holds a range of one and its staging, gated; an edit's
// range of four waits to stage four under a limit of eleven. Revoking the gated master covers it only in a view where
// the published copy's staging has returned. (A window of one: with two, the world does not close in 40M transitions.)
WorldConfig stagingReturnedAtCompletion() {
  WorldConfig w = world("staging-returned-at-completion", 2);
  w.core.residentLimit = 11;
  JobPlan m = job(1, 2, 1, 0, 1);  // a window of one: the first position's copy completes before the second starts
  m.positions[0].ranges = {RangeNeed{10, 2, true, 1}};
  m.positions[1].ranges = {RangeNeed{1, 1, true, 1}};
  w.jobs.push_back(m);
  JobPlan e = editJob(2, 1, 1, true);
  e.positions[0].ranges = {RangeNeed{2, 4, true, 1}};
  w.jobs.push_back(e);
  return w;
}
// Closes at the unit bound once tokens are hashed by rank (93,730 states); its mutant turns red within it.
TEST(Classes, StagingReturnedAtCompletion) {
  const Result r = run(stagingReturnedAtCompletion());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
}

// edit-on-shared-range (the second review): a master's two positions make ranges X and Y (two each, staged) under a
// resident limit of seven; an edit needing Y is there from the start, its instantiation in any order with the master's
// (a late arrival does not close in 40M transitions). X's copy is held by the gate; Y's staging waits.
// The edit's wait is on a range another attempt makes: it is covered as its own (X's maker revoked).
WorldConfig editOnSharedRange() {
  WorldConfig w = world("edit-on-shared-range", 3);
  w.core.residentLimit = 7;
  JobPlan m = job(1, 2);
  m.positions[0].ranges = {RangeNeed{1, 2, true, 1}};
  m.positions[1].ranges = {RangeNeed{2, 2, true, 1}};
  w.jobs.push_back(m);
  JobPlan e = editJob(2, 1, 1, false);
  e.positions[0].ranges = {RangeNeed{2, 2, true, 1}};
  w.jobs.push_back(e);
  return w;
}
// Bounded by design: its mutant turns red within the unit bound, which is what shows the case is reached.
TEST(Classes, EditOnSharedRange) {
  WorldConfig w = editOnSharedRange();
  w.name += " (bounded by design)";
  w.maxStates = std::min<std::uint64_t>(w.maxStates, longRun() ? kBoundedLong : 1'000'000);
  const Result r = run(w);
  ASSERT_TRUE(r.ok) << r.violation;
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
}

// displaced-grower (the second review): master A's retry grows by two from one while master B's frame of two drains
// and overflows into a retry that keeps it; a one-byte edit arrives at any point under a limit of four. Once the gate
// holds B's retry, A's growth, served before every admission, would hold the edit behind it: only the winner waits to
// grow (S4), so A goes cold. Bounded by design: 22.8M states at 40M transitions without closing; its mutant turns red
// within that bound (the long job runs it), not within the unit bound.
WorldConfig displacedGrower() {
  WorldConfig w = world("displaced-grower", 4);
  JobPlan a = job(1, 1);
  a.positions[0].frame = UnitPlan{1, 1, 1, true, 3};
  w.jobs.push_back(a);
  JobPlan b = job(2, 1);
  b.positions[0].frame = UnitPlan{2, 1, 1, true, 3};
  b.positions[0].frame.carryGrowth = 1;
  w.jobs.push_back(b);
  w.jobs.push_back(editJob(3, 1, 1, true));
  return w;
}
TEST(Classes, DisplacedGrower) {
  WorldConfig w = displacedGrower();
  w.name += " (bounded by design)";
  w.maxStates = std::min<std::uint64_t>(w.maxStates, longRun() ? kBoundedLong : 1'000'000);
  const Result r = run(w);
  ASSERT_TRUE(r.ok) << r.violation;
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;none;"});
}

// resident-wait-behind-published (the review's allocation-wait shape): a master's range of three with three of staging; an
// edit arriving at any point needs another range of three (mapped) under a resident limit of eight. Revoking the gated
// master lets the edit through, and the edit's range, once nobody holds it, goes for the master's next attempt.
WorldConfig residentWaitBehindPublished() {
  WorldConfig w = world("resident-wait-behind-published", 2);
  JobPlan m = job(1, 1);
  m.positions[0].ranges = {RangeNeed{1, 3, true, 1}};
  w.jobs.push_back(m);
  JobPlan e = editJob(2, 1, 1, true);
  e.positions[0].ranges = {RangeNeed{2, 3, false, 0}};
  w.jobs.push_back(e);
  return w;
}
TEST(Classes, ResidentWaitBehindPublished) {
  const Result r = run(residentWaitBehindPublished());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
}

// cancelled-room-waiter: under the pool's bound with no reclaim thread, a master's two-byte frame is in flight, an
// edit's three-byte admission waits and its job is cancelled by its client; the waiter the layer keeps is answered only
// by a reclaim (the idle two-byte chunk cannot serve it), which the core must still ask for although no live attempt
// waits: nothing is quiescent until it is.
WorldConfig cancelledRoomWaiter() {
  WorldConfig w = world("cancelled-room-waiter", 3);
  w.pooled = true;
  w.core.reclaimThread = false;
  w.jobCancels = 1;
  w.jobs.push_back(job(1, 1, 2));
  w.jobs.push_back(editJob(2, 1, 3, true));
  return w;
}
TEST(Classes, CancelledRoomWaiter) {
  const Result r = run(cancelledRoomWaiter());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_TRUE(r.witness.ends.count("none;cancelled;"));
  EXPECT_GT(r.witness.reclaims, 0u);
}

// mixed-class-pack: with packs of two, a recorded master round never joins the edit's submission while the edit is
// unsubmitted (the edit's completion would wait on the master's work).
WorldConfig mixedClassPack() {
  WorldConfig w = world("mixed-class-pack", 2);
  w.core.packMax = 2;
  w.jobs.push_back(job(1, 1));
  w.jobs.push_back(editJob(2, 1));
  return w;
}
TEST(Classes, MixedClassPack) {
  const Result r = run(mixedClassPack());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
}

// lent-master-over-backlog (Inherit): a master of cost four is in flight under T_q of four; a second master's round
// (its producer of K costs four) waits for credit; an edit arriving reads K. The master work lent the edit's class
// still waits for the backlog's bound (S6 has no backfill): priority, not credit, is what it inherits.
WorldConfig lentMasterOverBacklog() {
  WorldConfig w = world("lent-master-over-backlog", 3);
  w.core.editDependency = EditDependency::Inherit;
  JobPlan m = job(1, 2);
  m.positions[0].frame.estimate = 4;
  m.positions[1].reads = {kK};
  w.jobs.push_back(m);
  JobPlan e = editJob(2, 1, 1, true);
  e.positions[0].reads = {kK};
  w.jobs.push_back(e);
  w.products[kK] = UnitPlan{1, 1, 4};
  return w;
}
TEST(Classes, LentMasterOverBacklog) {
  WorldConfig w = lentMasterOverBacklog();
  const Result r = run(longWorld(w));
  ASSERT_TRUE(r.ok) << r.violation;
  expectClosed(r, true);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
}
TEST(Mutant, CoverAtAnswerOnly) {
  expectRed(editParksBehindMaster(), Mutation::CoverAtAnswerOnly, "cover");
}
TEST(Mutant, ReclaimForLiveOnly) { expectRed(cancelledRoomWaiter(), Mutation::ReclaimForLiveOnly, "no leak"); }
// An attempt revoked and then cancelled keeps its first cause. A record that kept the last shows only on the
// interleavings where both come: a stamp is judged in the step that makes it.
TEST(Mutant, LastCauseWins) { expectRed(cancelledRoomWaiter(), Mutation::LastCauseWins, "cause:"); }
TEST(Mutant, LentSkipsCredit) { expectRed(lentMasterOverBacklog(), Mutation::LentSkipsCredit, "credit"); }
TEST(Mutant, StagingKeptAfterCarrier) {
  expectRed(stagingReturnedAtCompletion(), Mutation::StagingKeptAfterCarrier, "charge");
}
// Caught by the lead's check, a safety red, within the unit bound: 392,286 states, a trace of 45 actions (its progress
// failure was not reached in 150M transitions). No smaller form closes: with the edit there from the start no growth is
// displaced, and the clean world does not close in 20M transitions.
TEST(Mutant, DisplacedGrowerWaits) {
  if (!mutantsRun()) GTEST_SKIP() << "mutants are not this run's";
  WorldConfig w = displacedGrower();
  w.core.mutation = Mutation::DisplacedGrowerWaits;
  w.name += "/displaced-grower-waits";
  const Result r = explore(w);
  const std::string first = r.violation.substr(0, r.violation.find('\n'));
  const std::size_t t = r.violation.find("trace (");
  const std::string trace = t == std::string::npos ? "" : r.violation.substr(t, r.violation.find(':', t) - t);
  std::printf("[mutant] %-48s -> %s (states %llu, %s)\n", w.name.c_str(), r.ok ? "GREEN (not caught)" : first.c_str(),
              (unsigned long long)r.unique, trace.c_str());
  EXPECT_FALSE(r.ok) << "mutant displaced-grower-waits was not caught";
  EXPECT_EQ(first.rfind("lead: a growth waited for while holding", 0), 0u) << "mutant displaced-grower-waits broke " << first;
}

// ---- M2, point 2: credit and classes measured ------------------------------------------------------------------

// load-guard (S5): master admission and submission pause while a sampled load is above the ceiling and resume below 0.9
// of it; an edit goes on under the pause. Load spikes come at any point; the load falls again in every run.
WorldConfig loadGuard() {
  WorldConfig w = world("load-guard", 2);
  w.core.loadCeiling = 3000;
  w.loadSpikes = 2;
  w.jobs.push_back(job(1, 2));
  w.jobs.push_back(editJob(2, 1, 1, true));
  return w;
}
// Bounded by design at the long stage, its deep safety search: two spikes after the arrival are searched to 79.7M
// states, depth 111, with no violation and no closure (palladion-eng3, 150M transitions). The unit run asserts its
// witnesses; the split below closes the region where both spikes come before the arrival.
TEST(Credit, LoadGuardPausesMasterWork) {
  WorldConfig w = loadGuard();
  if (longRun()) w.name += " (bounded by design)";
  const Result r = run(longWorld(w));
  ASSERT_TRUE(r.ok) << r.violation;
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
  EXPECT_GT(r.witness.loadPauses, 0u);
}
// load-guard's runs with both spikes before the edit arrives (spikesBeforeArrival = 2): before the arrival a spike may
// fire only while fewer than two have, and the arrival waits until both have. It closes at the long bound (7,687,767
// states, palladion-eng3), the closed proof that two spikes before the arrival are live. The runs with fewer before it
// are as large as the whole world (no split by this count closes them): the bounded search above covers them.
TEST(Credit, LoadGuardSpikesBeforeArrival) {
  WorldConfig w = loadGuard();
  w.name += "/spikes-before-arrival-2";
  w.spikesBeforeArrival = 2;
  const Result r = run(longWorld(w));
  ASSERT_TRUE(r.ok) << r.violation;
  expectClosed(r, true);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
  EXPECT_GT(r.witness.loadPauses, 0u);
}
TEST(Mutant, LoadGuardIgnored) {
  WorldConfig w = world("load-guard/one-master", 2);
  w.core.loadCeiling = 3000;
  w.loadSpikes = 1;
  w.jobs.push_back(job(1, 1));
  expectRed(w, Mutation::LoadGuardIgnored, "load");
}

// edit-reserve (S5): a master of two positions of two bytes under a budget of four, the master class's child budget
// lowered by one while an edit job is live (WhileLive, no linger) or always (Standing); an edit of one byte arrives at
// any point. Under every form both finish and the reserving forms move the limit; with no reserve the master can hold
// the whole budget when the edit comes (it is revoked for the edit), under a standing one never.
WorldConfig editReserve(ReserveForm form, std::uint64_t masterBytes = 2) {
  WorldConfig w = world(std::string("edit-reserve/") + name(form) + "/" + std::to_string(masterBytes), 4);
  w.core.reserveForm = form;
  w.core.reserveBytes = 1;
  w.jobs.push_back(job(1, 2, masterBytes));
  w.jobs.push_back(editJob(2, 1, 1, true));
  return w;
}
TEST(Credit, EditReserveForms) {
  for (ReserveForm f : {ReserveForm::None, ReserveForm::WhileLive, ReserveForm::Standing}) {
    WorldConfig w = editReserve(f);
    const Result r = run(longWorld(w));
    ASSERT_TRUE(r.ok) << r.violation;
    expectClosed(r, true);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
    if (f == ReserveForm::None) EXPECT_EQ(r.witness.limitChanges, 0u);
    else EXPECT_GT(r.witness.limitChanges, 0u);
    if (f == ReserveForm::WhileLive) EXPECT_GT(r.witness.reserveLowers, 0u);
    if (f == ReserveForm::None) EXPECT_GT(r.witness.revocations, 0u);
    // A standing reserve keeps the edit's room: no cover revokes a master for an edit (a master winner may still revoke
    // its own speculative position, which the child's lowered limit can make it need).
    if (f == ReserveForm::Standing) EXPECT_EQ(r.witness.revokedForEdit, 0u);
  }
}
// A master frame of the whole budget: under a passing reserve it waits for the raise (asked for only once the limit
// holds it); under a standing one it can never be admitted and fails by name.
TEST(Credit, EditReserveMasterAboveLimit) {
  WorldConfig w = editReserve(ReserveForm::WhileLive, 4);
  const Result r = run(longWorld(w));
  ASSERT_TRUE(r.ok) << r.violation;
  expectClosed(r, true);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
  WorldConfig s = editReserve(ReserveForm::Standing, 4);
  s.impossibleAllowed = true;
  const Result rs = run(s);
  ASSERT_TRUE(rs.ok) << rs.violation;
  expectComplete(rs);
  EXPECT_EQ(rs.witness.ends, std::set<std::string>{"impossible;none;"});
}
TEST(Mutant, ReserveNotPrechecked) {
  expectRed(editReserve(ReserveForm::WhileLive, 4), Mutation::ReserveNotPrechecked, "progress");
}

// pool-lends-larger-chunk (point 2's pool fallback): at its pool's bound the layer lends a master's one-byte frame an
// idle chunk of four and charges the budget one; an edit of two, arriving at any point, waits on the pool although
// the core's view has three free. With nothing in flight and a reclaim that freed nothing, the gated master is revoked
// whatever that view says. Without a reclaim thread and with one.
WorldConfig poolLendsLargerChunk(bool reclaimThread) {
  WorldConfig w = world(reclaimThread ? "pool-lends-larger-chunk/reclaim-thread" : "pool-lends-larger-chunk", 4);
  w.pooled = true;
  w.core.reclaimThread = reclaimThread;
  JobPlan m = job(1, 2, 1, 0, 1);
  m.positions[0].frame.bytes = 4;
  w.jobs.push_back(m);
  w.jobs.push_back(editJob(2, 1, 2, true));
  return w;
}
TEST(Credit, PoolLendsLargerChunk) {
  for (bool thread : {false, true}) {
    const Result r = run(poolLendsLargerChunk(thread));
    ASSERT_TRUE(r.ok) << r.violation;
    expectComplete(r);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
    EXPECT_GT(r.witness.poolFallbacks, 0u);
  }
}
// resized: frames that find their sizes outgrown when their turn for memory comes, and are made again: alone, and where
// one publishes what another reads.
WorldConfig resizedInTurn(bool product) {
  WorldConfig w = world(product ? "resized/product" : "resized", 2);
  w.resizes = 2;
  JobPlan j = job(1, 3, 1, 0, 3);
  if (product) {
    j.positions[0].reads = j.positions[1].reads = {kK};
    j.positions.pop_back();
    j.spec.streams[0].positions = 2;
    w.products[kK] = UnitPlan{};
  }
  w.jobs.push_back(j);
  return w;
}
TEST(Credit, ResizedInTurn) {
  for (bool product : {false, true}) {
    const Result r = run(resizedInTurn(product));
    ASSERT_TRUE(r.ok) << r.violation;
    expectComplete(r);
    EXPECT_GT(r.witness.resizes, 0u);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  }
}
TEST(Mutant, ResizedEveryAsk) { expectRed(resizedInTurn(false), Mutation::ResizedEveryAsk, "turn"); }
// waits-ahead: a frame ahead waits for a product that one behind it makes, which is not held back for it.
WorldConfig waitsAhead() {
  WorldConfig w = world("waits-ahead", 2);
  JobPlan j = job(1, 3, 1, 0, 3);
  j.positions[1].reads = j.positions[2].reads = {kK};
  w.products[kK] = UnitPlan{};
  w.jobs.push_back(j);
  return w;
}
TEST(Credit, WaitsAhead) {
  const Result r = run(waitsAhead());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
}
TEST(Mutant, LaterFrameFirst) { expectRed(resizedInTurn(false), Mutation::LaterFrameFirst, "turn"); }
// revoked-under-a-lease: the holders of the whole budget are still being prepared when the frame ahead of them waits for
// room, more of it than was foreseen. One of them covers it, and gives its frame back only once its work on the CPU ends.
// The others stay.
WorldConfig revokedUnderALease() {
  WorldConfig w = world("revoked-under-a-lease", 3);
  JobPlan j = job(1, 3, 1, 0, 3);
  j.positions[0].frame.bytes = 2;
  w.jobs.push_back(j);
  return w;
}
TEST(Credit, RevokedUnderALease) {
  const Result r = run(revokedUnderALease());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.revocations, 0u);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  // S4's cover, condition 4: a lost position passes on the room its own ask in flight will take, which the winner's
  // forecast already counts once (the exclusion); counting it again as held would have deferred it.
  if (!coverageRun()) EXPECT_GT(r.witness.coverExclusionPasses, 0u);
}
// The same world counting the excluded ask twice: the pass the exclusion makes defers instead (0 by construction: the
// counter is the pass the rule makes and this read refuses; not evidence on its own, the clean run's count above is).
TEST(Mutant, CoverAsksCountedTwice) {
  if (!mutantsRun()) GTEST_SKIP() << "mutants are not this run's";
  WorldConfig m = revokedUnderALease();
  m.core.mutation = Mutation::CoverAsksCountedTwice;
  m.name += "/cover-asks-counted-twice";
  const Result r = explore(m);
  ASSERT_TRUE(r.ok) << r.violation;
  std::printf("[mutant] %-48s -> witness: exclusion passes %llu, cover deferrals %llu\n", m.name.c_str(),
              (unsigned long long)r.witness.coverExclusionPasses, (unsigned long long)r.witness.coverDeferrals);
  EXPECT_EQ(r.witness.coverExclusionPasses, 0u);
}
// The second frame may read K and has no use for it: read ahead, handed back, and no part of its fate, though its first
// maker overflows.
WorldConfig leftOut() {
  WorldConfig w = world("read-ahead/left-out", 8);
  w.products[kK] = UnitPlan{.bytes = 1, .overflow = true, .demand = 2};
  JobPlan j = job(1, 2, 1, 0, 2);
  j.positions[0].reads = j.positions[1].alsoWants = {kK};
  w.jobs = {j};
  return w;
}
TEST(ReadAhead, LeftOut) {
  const Result r = run(leftOut());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.leftOut, 0u);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
}
TEST(Mutant, LeftOutStays) { expectRed(leftOut(), Mutation::LeftOutStays, "reads"); }
TEST(Mutant, FallbackBesideDead) { expectRed(revokedUnderALease(), Mutation::FallbackBesideDead, "return"); }
TEST(Mutant, NoPoolFallback) { expectRed(poolLendsLargerChunk(false), Mutation::NoPoolFallback, "return: stranded frame ticket"); }

// bind-past-part-charges-chunk (the coordinator's ruling on point 2; N2's exactness condition): a frame is charged past
// its admission's forecast without a growth: a placement past its kind's part (or one fragmentation pushes into a new
// chunk while the live total still fits the part) takes a new chunk the budget is charged for when it has room, else
// the bind is refused; and holdReadback tops up a larger lent readback chunk. The core accounts from the re-read charge
// (Frame::reserved() after the record and at the completion), checked after every read it processes. The budget has
// room for every such chunk here: a bind past its part with no room is refused and goes cold with nothing learned (the
// open item that waits on N3's answer on growth per kind; repeated, it ends the job at the retry bound).
WorldConfig bindPastPart(bool fragmented) {
  WorldConfig w = world(fragmented ? "bind-past-part-charges-chunk/fragmented" : "bind-past-part-charges-chunk", 6);
  JobPlan m = job(1, 2);
  m.positions[0].frame.bindCharge = 1;          // a stream region past its part: one more chunk
  m.positions[1].frame.holdChunk = 1;           // a readback held from its first segment on
  m.positions[1].frame.segments = 2;
  m.positions[1].frame.holdRemainder = 1;       // ... served from a larger lent chunk: the rest topped up
  if (fragmented) m.positions[1].frame.bindCharge = 1;  // freed ranges fragment: a new chunk though the total fits
  w.jobs.push_back(m);
  w.jobs.push_back(editJob(2, 1, 1, true));
  return w;
}
TEST(Credit, BindPastPartChargesChunk) {
  for (bool fragmented : {false, true}) {
    WorldConfig w = bindPastPart(fragmented);
    const Result r = run(longWorld(w));
    ASSERT_TRUE(r.ok) << r.violation;
    expectClosed(r, true);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
    EXPECT_GT(r.witness.silentCharges, 0u);
  }
}
TEST(Mutant, ForecastCharges) { expectRed(bindPastPart(false), Mutation::ForecastCharges, "charge"); }

// bind-refused-waits-for-room (the coordinator's ruling on point 2): a record-time memory refusal is a room condition,
// not a fault. A one-byte frame of a second job meets a record-time charge of two (N2's case: after admission a texture
// needs a new arena while a scratch arena still has room, so graph::growth reads 0 and nothing grows) while
// a job of three positions of two bytes, one at a time, holds the rest of a budget of four: refused at record for as
// long as the first holds its frame, possibly several times as its frames come and go, then recorded once one returns
// and the next has not yet taken it, or after the first ends. Under a retry bound of one, the job must
// finish: the refusals count in its record, not toward the bound, and the cold attempt waits on the first job's returns
// rather than on its own. `readbackHold`: the second job's charge comes with a readback held from its first segment.
// In this engine every placement of a recording is made inside its one placement call, before any hold that recording
// takes, so the case of two readbacks sharing a chunk with the first held needs a frame recorded twice: a retry round
// continuing a frame whose earlier round's readback was held (live once the readback sinks call holdReadback, M1's
// hardware scope; the carried case is `heldShort` in the model's layer). Here the hold rides beside the record-time
// charge, so the frame's holdings and its refusal meet in one world.
WorldConfig bindRefusedWaits(bool readbackHold) {
  WorldConfig w = world(readbackHold ? "bind-refused-waits-for-room/readback-hold" : "bind-refused-waits-for-room", 4);
  w.core.retryLimit = 1;
  // The older job is the winner (S4's age order). The younger frame (one, with a record-time charge of two: three of
  // four) loses to it once: revoked after recording in room the winner's frame then needs, or refused at bind while the
  // winner holds its frame. From then S4's cover rule readmits it only into room that covers the winner's next need
  // (its next frame of two, once instantiated) as well as its own three, which four never holds while the winner has a
  // frame to take; so it waits for the winner to end and records then. One attempt lost, one that records: 2, the bound
  // exactly (no slack: a path past it is a finding). Before the rule (5c7511fa5) the pair repeated for each of the
  // winner's three frames, a revocation and a bind refusal each, 7 attempts (30,000 walks on palladion-eng1); the
  // mutant without the rule (readmit-without-cover) turns progress red here.
  w.attemptBound = 2;
  w.jobs.push_back(job(1, 3, 2, 0, 1));
  JobPlan e = job(2, 1, 1);
  e.positions[0].frame.bindCharge = 2;
  if (readbackHold) {
    e.positions[0].frame.segments = 2;
    e.positions[0].frame.holdChunk = 1;
  }
  w.jobs.push_back(e);
  return w;
}
TEST(Credit, BindRefusedWaitsForRoom) {
  for (bool hold : {false, true}) {
    WorldConfig w = bindRefusedWaits(hold);
    const Result r = run(longWorld(w));
    ASSERT_TRUE(r.ok) << r.violation;
    expectClosed(r, true);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
    EXPECT_GT(r.witness.bindRefusals, 0u);
    EXPECT_GT(r.witness.bindWaits, 0u);
    EXPECT_GT(r.witness.coverDeferrals, 0u) << "no run deferred a readmission under the cover rule";
  }
}
TEST(Mutant, ReadmitWithoutCover) {
  expectRed(bindRefusedWaits(false), Mutation::ReadmitWithoutCover, "progress");
}
TEST(Mutant, CoverWaitLatched) { expectRed(bindRefusedWaits(false), Mutation::CoverWaitLatched, "cover-wait"); }

// cover-same-stream (the medium read of the cover rule, its first finding): a position of the winner's own stream
// refused at bind while the head holds nothing. The head (position 0) and position 1 both read K; whichever claims it
// produces it, and the head, waiting on position 1's admitted claim, has no round of its own. Position 1's record-time
// charge of two meets job 2's frame in a budget of four and is refused: the room was not the winner's (its stream's
// frames at or before the head, or its asks), so the refusal is taken for no loss. The revert that counts the refused
// attempt's own frames as the winner's (lost-on-own-stream) takes it for one. Asserted on the losses a refused bind
// marks, not on deferrals: deeper runs (reached within the bound once tokens are hashed by rank) revoke job 2's frame by
// the pool fallback, a loss by revocation whose readmission the rule rightly defers. Bounded: the world does not close
// in minutes, so it runs to four million transitions. The revert runs from the walk to the refusal (coverLate).
// Not reached at the unit bound (reported by the long stage: cover re-asks): a lost waiter's ask answered Wait, then a
// rise of the winner's forecast before the wake, which needs a third job's grant the layer has made and the core not.
WorldConfig coverSameStream() {
  WorldConfig w = world("cover-same-stream (bounded by design)", 4);
  w.core.standsAfter = ~0u;  // the head waits for K's verdict, and holds nothing
  w.saysWants = false;  // a later frame claims first, as one does whose earlier frames were lost
  w.maxStates = std::min<std::uint64_t>(w.maxStates, longRun() ? kBoundedLong : 4'000'000);
  JobPlan j = job(1, 2, 1, 0, 2);
  j.positions[0].reads = {kK};
  j.positions[1].reads = {kK};
  j.positions[1].frame.bindCharge = 2;
  w.jobs.push_back(j);
  w.products[kK] = UnitPlan{1, 1, 1};
  w.jobs.push_back(job(2, 1, 1));
  return w;
}
// The walks to its late kinds. In both, position 1 claims K. Refused: job 2's frame is admitted beside position 1's, and
// is done on the device but not yet released when position 1's frame is about to record, which is then refused; its
// unwinding leaves only idle memory, so the core reclaims. Not refused: position 1 records first, and job 2's admission
// waits for the room its release makes.
std::optional<std::vector<Action>> coverLate(const WorldConfig& w, bool refused) {
  const Pick pick = [refused](const World& world, const Core& core, const std::vector<Action>& acts) -> std::size_t {
    const AttemptId p = core.current(1, 0, 1);
    for (std::size_t i = 0; i < acts.size(); ++i) {
      const Action& a = acts[i];
      switch (a.kind) {
        case Action::Kind::CoreStep:
        case Action::Kind::Sched:
        case Action::Kind::PoolEnd:
        case Action::Kind::Deliver:
        case Action::Kind::Finalize: return i;
        case Action::Kind::Pool: {
          const Effect& e = world.pool[a.index];
          if (e.kind == Effect::Kind::Instantiate && e.job == 1 && e.pos == 0) {
            const auto it = core.claims().find(kK);
            if (it == core.claims().end() || it->second.state < ClaimState::Admitted) continue;
          }
          if (refused && e.kind == Effect::Kind::Record && e.att == p && e.unit == 1) continue;
          if (!refused && e.kind == Effect::Kind::Instantiate && e.job == 2 && (!p || core.phase(p) < Phase::Recorded))
            continue;
          return i;
        }
        default: continue;
      }
    }
    return acts.size();
  };
  const Goal goal = [refused](const World& world, const Core& core) {
    const AttemptId b = core.current(2, 0, 0);
    if (!b) return false;
    if (refused) return core.phase(b) >= Phase::Final;
    return core.phase(b) == Phase::Admitting && world.events.empty() && world.sched.empty();
  };
  return steer(w, pick, goal);
}
TEST(Review4, CoverSameStream) {
  std::vector<std::vector<Action>> late;  // the coverage run's alone: the whole search needs no walk
  if (coverageRun())
    for (bool refused : {true, false}) {
      const auto walk = coverLate(coverSameStream(), refused);
      ASSERT_TRUE(walk) << "the walk to the " << (refused ? "refusal" : "wait") << " did not reach it";
      late.push_back(*walk);
    }
  const Result r = run(coverSameStream(), {}, late);
  ASSERT_TRUE(r.ok) << r.violation;
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
  EXPECT_GT(r.witness.bindRefusals, 0u);
  EXPECT_EQ(r.witness.lossesAtBind, 0u) << "a refusal the winner's room did not cause was taken for a loss";
  if (!mutantsRun()) return;
  WorldConfig m = coverSameStream();
  m.core.mutation = Mutation::LostOnOwnStream;
  m.name += "/lost-on-own-stream";
  m.maxStates = std::min<std::uint64_t>(m.maxStates, 100'000);  // the refusal is a step from the walk's end
  const auto refused = coverLate(coverSameStream(), true);
  ASSERT_TRUE(refused) << "the walk to the refusal did not reach it";
  const Result rm = explore(m, *refused);
  ASSERT_TRUE(rm.ok) << rm.violation;
  std::printf("[mutant] %-48s -> witness: losses at bind %llu\n", m.name.c_str(),
              (unsigned long long)rm.witness.lossesAtBind);
  EXPECT_GT(rm.witness.lossesAtBind, 0u) << "the revert of the read's first finding went unseen";
}

// cover-child-limited (the medium read of the cover rule, its third finding): a master frame refused at bind by the
// master class's child (a standing reserve: limit six, child four) while the root has room. Its learned need is its
// frame's charge, the child's room then and one (three), never above the child's limit (the cover-need check), so the
// room the winner's release returns readmits it while the winner lives. The revert that learns from the root's room
// (learn-root-room) learns five, above the child's four: the check turns red.
WorldConfig coverChildLimited() {
  WorldConfig w = world("cover-child-limited", 6);
  w.core.reserveForm = ReserveForm::Standing;
  w.core.reserveBytes = 2;
  w.jobs.push_back(job(1, 1, 2));
  JobPlan e = job(2, 1, 1);
  e.positions[0].frame.bindCharge = 2;
  w.jobs.push_back(e);
  w.digestTally = true;  // it asserts how deferrals end, a count reached on a path
  return w;
}
TEST(Review4, CoverChildLimited) {
  const Result r = run(coverChildLimited());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
  EXPECT_GT(r.witness.bindRefusals, 0u);
  EXPECT_GT(r.witness.coverDeferrals, 0u);
  EXPECT_GT(r.witness.coverEndsRoom, 0u) << "no deferral ended by the room while the winner lived";
  EXPECT_GT(r.witness.coverEndsNeed, 0u) << "no deferral ended by a change of the winner's forecast";
}
TEST(Mutant, LearnRootRoom) { expectRed(coverChildLimited(), Mutation::LearnRootRoom, "cover-need"); }

// A lone frame meets a two-byte charge. An idle byte can come back: reclaim and retry on the same frame.
// Without it, three plus two exceeds four: layer Never sends the warm frame cold, then ends the position.
WorldConfig bindRefusedAlone(bool freed) {
  WorldConfig w = world(freed ? "bind-refused-alone/reclaim-frees" : "bind-refused-alone/impossible", 4);
  if (freed) {
    w.pooled = true;
    JobPlan j = job(1, 2, 1, 0, 1);
    j.positions[1].frame.bytes = 2;
    j.positions[1].frame.bindCharge = 2;
    w.jobs.push_back(j);
  } else {
    JobPlan j = job(1, 1, 3);
    j.positions[0].frame.bindCharge = 2;
    w.jobs.push_back(j);
    w.impossibleAllowed = true;
  }
  return w;
}
TEST(Credit, BindRefusedAlone) {
  for (bool reclaimThread : {false, true}) {
    WorldConfig f = bindRefusedAlone(true);
    f.core.reclaimThread = reclaimThread;
    f.name += reclaimThread ? "/reclaim-thread" : "";
    const Result rf = run(f);
    ASSERT_TRUE(rf.ok) << rf.violation;
    expectComplete(rf);
    EXPECT_EQ(rf.witness.ends, std::set<std::string>{"none;"});
    EXPECT_GT(rf.witness.bindRefusals, 0u);
    EXPECT_GT(rf.witness.keptPlacements, 0u);
    EXPECT_EQ(rf.witness.colds, 0u);
    WorldConfig i = bindRefusedAlone(false);
    i.core.reclaimThread = reclaimThread;
    i.name += reclaimThread ? "/reclaim-thread" : "";
    const Result ri = run(i);
    ASSERT_TRUE(ri.ok) << ri.violation;
    expectComplete(ri);
    EXPECT_EQ(ri.witness.ends, std::set<std::string>{"impossible;"});
    EXPECT_EQ(ri.witness.recordTooLarge, 1u);
    // Three plus two cannot fit: Never, not a Wait. Digest the counts so a second cold replay or
    // a spurious bind wake on any path cannot hide behind a state reached with fewer.
    WorldConfig d = bindRefusedAlone(false);
    d.core.reclaimThread = reclaimThread;
    d.digestTally = true;
    d.name += std::string(reclaimThread ? "/reclaim-thread" : "") + "/counted";
    const Result rd = run(d);
    ASSERT_TRUE(rd.ok) << rd.violation;
    expectComplete(rd);
    EXPECT_EQ(rd.witness.ends, std::set<std::string>{"impossible;"});
    EXPECT_EQ(rd.witness.colds, 1u);
    EXPECT_EQ(rd.witness.bindRefusals, 2u);  // warm Never, cold Never
    EXPECT_EQ(rd.witness.bindWakes, 0u);
    EXPECT_EQ(rd.witness.recordTooLarge, 1u);
  }
}


// ---- Point 2's review (high): the waits' exits ---------------------------------------------------------------

// edit-reserve/round: a master round of a two-byte producer and a two-byte frame under a budget of four and a reserve
// of one. The round is judged whole against the master class's limit of three: under a standing reserve it can never
// be admitted and fails by name; under a passing one it holds nothing while an edit, arriving at any point, is live,
// and runs after.
WorldConfig reserveRound(ReserveForm form) {
  WorldConfig w = world(std::string("edit-reserve/round/") + name(form), 4);
  w.core.reserveForm = form;
  w.core.reserveBytes = 1;
  JobPlan m = job(1, 1, 2);
  m.positions[0].reads = {kK};
  w.jobs.push_back(m);
  w.products[kK] = UnitPlan{2, 1, 1};
  if (form == ReserveForm::Standing) w.impossibleAllowed = true;
  else w.jobs.push_back(editJob(2, 1, 1, true));
  return w;
}
// edit-reserve/carried-growth: under a standing reserve of one (master limit three) a master's frame of two overflows
// and its retry carries it beside its one-byte producer, asking one more: the carried round of four can never be held
// on the child, so it unwinds and its cold round fails by name rather than waiting on its own frames.
WorldConfig reserveCarriedGrowth() {
  WorldConfig w = world("edit-reserve/carried-growth", 4);
  w.core.reserveForm = ReserveForm::Standing;
  w.core.reserveBytes = 1;
  JobPlan m = job(1, 1, 2);
  m.positions[0].frame = UnitPlan{2, 1, 1, true, 3};
  m.positions[0].frame.carryGrowth = 1;
  m.positions[0].reads = {kK};
  w.jobs.push_back(m);
  w.products[kK] = UnitPlan{1, 1, 1};
  w.impossibleAllowed = true;
  return w;
}
TEST(Review2, ReserveJudgesTheWholeRound) {
  for (ReserveForm f : {ReserveForm::WhileLive, ReserveForm::Standing}) {
    const Result r = run(reserveRound(f));
    ASSERT_TRUE(r.ok) << r.violation;
    expectComplete(r);
    EXPECT_EQ(r.witness.ends, f == ReserveForm::Standing ? std::set<std::string>{"impossible;"}
                                                          : std::set<std::string>{"none;none;"});
  }
  const Result c = run(reserveCarriedGrowth());
  ASSERT_TRUE(c.ok) << c.violation;
  expectComplete(c);
  for (const std::string& e : c.witness.ends) EXPECT_TRUE(e == "impossible;" || e == "none;") << e;
}
// conservative/reserve: the conservative scheduler under a passing reserve of three on a budget of four; a master of
// two arrives first and a late edit at any point. A master blocked by the lowered limit yields to the edit's head.
TEST(Review2, ConservativeMasterYieldsToEdit) {
  WorldConfig w = world("conservative/reserve", 4);
  w.core.conservative = true;
  w.core.reserveForm = ReserveForm::WhileLive;
  w.core.reserveBytes = 3;
  w.jobs.push_back(job(1, 1, 2));
  w.jobs.push_back(editJob(2, 1, 1, true));
  const Result r = run(w);
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
  EXPECT_EQ(r.witness.maxLive, 1u);
}
// bind-refused-behind-gated-master: a master holds two of four, recorded, its submission held by the edit gate; a
// late edit of one meets a record-time charge of two. The edit keeps its frame until the master returns room, which
// only revoking the master gives: the winner's room condition reaches the pool fallback, with a reclaim thread and
// without.
TEST(Review2, BindRefusedBehindGatedMaster) {
  for (bool thread : {false, true}) {
    WorldConfig w = world(thread ? "bind-refused-behind-gated-master/reclaim-thread" : "bind-refused-behind-gated-master", 4);
    w.core.reclaimThread = thread;
    w.jobs.push_back(job(1, 1, 2));
    JobPlan e = editJob(2, 1, 1, true);
    e.positions[0].frame.bindCharge = 2;
    w.jobs.push_back(e);
    const Result r = run(longWorld(w));
    ASSERT_TRUE(r.ok) << r.violation;
    expectClosed(r, true);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
  }
}
// lent-chunk-own-partial-set: a pool of four lends a larger chunk; the first position leaves a four-byte chunk idle, the
// next position's one-byte producer borrows it and its one-byte frame waits at the pool's bound. Nothing else holds
// anything: the winner's own partial set is unwound and readmitted after a reclaim.
TEST(Review2, LentChunkOwnPartialSet) {
  for (bool thread : {false, true}) {
    WorldConfig w = world(thread ? "lent-chunk-own-partial-set/reclaim-thread" : "lent-chunk-own-partial-set", 4);
    w.pooled = true;
    w.core.reclaimThread = thread;
    JobPlan j = job(1, 2, 1, 0, 1);
    j.positions[0].frame.bytes = 4;
    j.positions[1].reads = {kK};
    w.jobs.push_back(j);
    w.products[kK] = UnitPlan{1, 1, 1};
    const Result r = run(w);
    ASSERT_TRUE(r.ok) << r.violation;
    expectComplete(r);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  }
}
// A cold Never is final regardless of idle chunks returned on release or an earlier producer's successful bind.
TEST(Review2, LoneBindBoundedWhateverTheReclaimFrees) {
  WorldConfig w = bindRefusedAlone(false);
  w.name += "/pooled";
  w.pooled = true;
  const Result r = run(w);
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"impossible;"});
  WorldConfig p = world("bind-refused-alone/producer", 4);
  JobPlan j = job(1, 1, 2);
  j.positions[0].frame.bindCharge = 3;
  j.positions[0].reads = {kK};
  p.jobs.push_back(j);
  p.products[kK] = UnitPlan{1, 1, 1};
  p.impossibleAllowed = true;
  const Result rp = run(p);
  ASSERT_TRUE(rp.ok) << rp.violation;
  expectComplete(rp);
  EXPECT_EQ(rp.witness.ends, std::set<std::string>{"impossible;"});
}

// two-refused-binds (the dispatcher's ruling on the second read, S4): two positions of one job each admit two of a
// budget of four and each meets a record-time charge of one. While the winner waits to record again, the other is
// parked, not admitted into its room; both finish.
WorldConfig twoRefusedBinds() {
  WorldConfig w = world("two-refused-binds", 4);
  JobPlan j = job(1, 2, 2);
  for (PositionPlan& pp : j.positions) pp.frame.bindCharge = 1;
  w.jobs.push_back(j);
  return w;
}
TEST(Review2, TwoRefusedBindsBothFinish) {
  const Result r = run(twoRefusedBinds());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  EXPECT_GT(r.witness.bindParks, 0u);
}
// conservative/bind-then-edit (the low read): under the conservative scheduler a master's frame of two meets a
// record-time charge of three in a budget of four (it ends by name as record-too-large), beside a second master of one
// and an edit arriving at any point. When the edit's head revokes the master's cold successor, the master's refused
// bind leaves its position pending with no attempt: the edit is not parked behind it (an edit never waits behind a
// master's), and the other two jobs finish.
TEST(Review2, ConservativeEditNotParkedBehindMastersBind) {
  WorldConfig w = world("conservative/bind-then-edit", 4);
  w.core.conservative = true;
  JobPlan m = job(1, 1, 2);
  m.positions[0].frame.bindCharge = 3;
  w.jobs.push_back(m);
  w.jobs.push_back(job(3, 1, 1));
  w.jobs.push_back(editJob(2, 1, 1, true));
  w.impossibleAllowed = true;
  const Result r = run(w);
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"impossible;none;none;"});
  EXPECT_EQ(r.witness.recordTooLarge, 1u);
}

// parked-holder (the low read of the second read's fixes): the winner's frame of two meets a record-time charge of two
// in a budget of four, beside a younger master of one whose first try overflows (its retry carries the frame and grows
// it by one). The younger attempt parked behind the winner's refused bind must give its frame back,
// even when the pool keeps its returned chunk idle until reclaimed.
WorldConfig parkedHolder(bool pooled) {
  WorldConfig w = world(pooled ? "parked-holder/pooled" : "parked-holder", 4);
  w.pooled = pooled;
  JobPlan a = job(1, 1, 2);
  a.positions[0].frame.bindCharge = 2;
  w.jobs.push_back(a);
  JobPlan b = job(2, 1, 1);
  b.positions[0].frame.overflow = true;
  b.positions[0].frame.demand = 2;
  w.jobs.push_back(b);
  return w;
}
TEST(Review3, ParkedHolderUnwound) {
  for (bool pooled : {false, true}) {
    const Result r = run(parkedHolder(pooled));
    ASSERT_TRUE(r.ok) << r.violation;
    expectComplete(r);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
    EXPECT_GT(r.witness.bindRefusals, 0u);
    EXPECT_GT(r.witness.bindParks, 0u);
    EXPECT_GT(r.witness.parkUnwinds, 0u);
  }
}
// master-behind-edits-bind (the low read of the third read's fixes): a master position of two units (a product of its
// own instance of one, then its frame of two) in a budget of three, beside an edit arriving at any point whose frame of
// one meets a record-time charge of two. Refused at its bind while the master holds its first unit, the edit keeps
// master admission out (S5 across the cold gap); the master's second unit, asked under that gate, parks behind the
// refused bind: parked there it holds nothing (it is unwound cold, its park checked before the class gate), so the
// edit's next record fits. Both finish.
WorldConfig masterBehindEditsBind() {
  WorldConfig w = world("master-behind-edits-bind", 3);
  JobPlan m = job(1, 1, 2);
  m.positions[0].reads = {kK};
  w.jobs.push_back(m);
  w.products[kK] = UnitPlan{1, 1, 1};
  JobPlan e = editJob(2, 1, 1, true);
  e.positions[0].frame.bindCharge = 2;
  w.jobs.push_back(e);
  return w;
}
TEST(Review3, MasterParkedBehindEditsBindHoldsNothing) {
  const Result r = run(masterBehindEditsBind());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
  EXPECT_GT(r.witness.bindParks, 0u);
  EXPECT_GT(r.witness.parkUnwinds, 0u) << "no run parked the master holding its first unit";
}
TEST(Mutant, ParkHoldingBehindEdit) { expectRed(masterBehindEditsBind(), Mutation::ParkHolding, "park"); }

// carried-arena-order (the low read of the second read's fixes): a carried retry's new arena is placed in the layer's
// order (gpu/src/core.cpp, takeChunk): an idle chunk of its size, else a new chunk while the pool's bound allows, and
// only at the bound a larger idle chunk, lent. A job's frame of `first` finishes (its chunk stays idle) beside a younger
// frame of one whose first try overflows (its retry grows it by one, in a new arena). Under a budget of sixteen the
// pool never reaches its bound: the arena is always a new chunk, the idle one never lent. Under a budget of four the
// idle chunk of three fills the pool: the arena borrows it.
WorldConfig carriedArenaOrder(std::uint64_t limit) {
  WorldConfig w = world("carried-arena-order/" + std::to_string(limit), limit);
  w.pooled = true;
  w.jobs.push_back(job(1, 1, limit > 4 ? 4 : 3));
  JobPlan b = job(2, 1, 1);
  b.positions[0].frame.overflow = true;
  b.positions[0].frame.demand = 2;
  w.jobs.push_back(b);
  return w;
}
TEST(Review3, CarriedArenaInTheLayersOrder) {
  const Result fresh = run(carriedArenaOrder(16));
  ASSERT_TRUE(fresh.ok) << fresh.violation;
  expectComplete(fresh);
  EXPECT_EQ(fresh.witness.ends, std::set<std::string>{"none;none;"});
  EXPECT_GT(fresh.witness.arenaFresh, 0u);
  EXPECT_EQ(fresh.witness.arenaLends, 0u) << "a larger idle chunk was lent below the pool's bound";
  const Result bound = run(carriedArenaOrder(4));
  ASSERT_TRUE(bound.ok) << bound.violation;
  expectComplete(bound);
  EXPECT_EQ(bound.witness.ends, std::set<std::string>{"none;none;"});
  EXPECT_GT(bound.witness.arenaLends, 0u) << "no run lent the idle chunk at the pool's bound";
}
TEST(Mutant, ParkHolding) {
  expectRed(parkedHolder(false), Mutation::ParkHolding, "park");
  expectRed(parkedHolder(true), Mutation::ParkHolding, "park");
}
// The cover stopped one revocation short: the check after each core step names it at that step.
TEST(Mutant, CoverOneShort) {
  expectRed(editParksBehindMaster(), Mutation::CoverOneShort, "cover");
}
// The head is busy. The next two positions may both be admitted; the second holds enough to refuse the
// first's placement. Every unwind makes one idle chunk: reclaiming it cannot give the replay more room.
WorldConfig ownReclaim() {
  WorldConfig w = world("non-winner-own-reclaim", 3);
  w.pooled = true;
  w.idlePoint = true;  // large chunks (each >16 MiB), no work in flight at the trim
  JobPlan j = job(1, 3, 1, 0, 3);
  j.positions[1].frame.bindCharge = 2;
  w.jobs.push_back(j);
  return w;
}
TEST(Review3, OwnReclaimDoesNotSpin) {
  WorldConfig w = ownReclaim();
  const Result r = run(longWorld(w));
  expectClosed(r, true);
  ASSERT_TRUE(r.ok) << r.violation;
  EXPECT_GT(r.witness.bindRefusals, 0u);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
}
TEST(Mutant, ReclaimWakesAlways) { expectRed(ownReclaim(), Mutation::ReclaimWakesAlways, "progress"); }

// ---- #455's physical frame pool: scratch (0), stream (1) ------------------------------------------------------

// replay-without-loans (an independent read of #455): four bytes idle at the start, one of scratch and three of stream.
// A position's producer asks one of each and, at the pool's bound, is lent the three of stream; its sibling (the frame
// unit) asks one of scratch and is refused. The pool fallback unwinds the producer, which restores the sibling's exact
// match, so the sibling's need retires nothing; a producer replayed with a loan borrows the three again and the pair
// cycles (to the interim cap, pool-loan-cycle). Replayed without a loan (Effect::noLoan), the producer is refused
// stream memory, and its own need retires the three of stream.
WorldConfig replayWithoutLoans(bool thread) {
  const std::string name = thread ? "replay-without-loans/reclaim-thread" : "replay-without-loans";
  WorldConfig w = world(name + " (pool form pending #455)", 4);
  w.pooled = true;
  w.initialIdle = {{0, 1}, {1, 3}};
  w.core.reclaimThread = thread;
  JobPlan j = job(1, 1, 1, 0, 1);
  j.positions[0].frame.parts = {{0, 1}};
  j.positions[0].reads = {kK};
  w.jobs.push_back(j);
  UnitPlan producer{2, 1, 1};
  producer.parts = {{0, 1}, {1, 1}};
  w.products[kK] = producer;
  return w;
}
TEST(PoolThird, ReplayWithoutLoans) {
  for (bool thread : {false, true}) {
    const Result r = run(replayWithoutLoans(thread));
    ASSERT_TRUE(r.ok) << r.violation;
    expectComplete(r);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
    EXPECT_GT(r.witness.loans, 0u) << "no run lent the three of stream";
    EXPECT_GT(r.witness.selfUnwinds, 0u) << "no run unwound the producer";
    EXPECT_GT(r.witness.noLoanAdmits, 0u) << "no replay asked without a loan";
    EXPECT_GT(r.witness.retirements, 0u) << "no need retired an idle chunk";
    EXPECT_EQ(r.witness.lastAsks, 0u) << "a loan's end is no judgement: the frame fits as it was made";
  }
}
// The replay borrows again, repeating the same refusal without an independent return.
TEST(Mutant, ReplayMayBorrow) {
  expectOnceMore(replayWithoutLoans(false), Mutation::ReplayMayBorrow);
}

// bind-refused-replay-without-loans (the medium read of the third form): five bytes idle, two of scratch of one and
// three of stream. The producer takes one of scratch and, at the bound, is lent the three of stream; the frame unit
// takes the other of scratch, and its placement past its part (one more of scratch) is refused at record. The unwind
// returns the producer's chunks, restoring the placement's exact match, so its need retires nothing; a producer
// replayed with a loan borrows the three again and the placement is refused again. Replayed without a loan,
// the producer's need retires the three of stream.
WorldConfig bindRefusedReplay() {
  WorldConfig w = world("bind-refused-replay-without-loans (pool form pending #455)", 5);
  w.pooled = true;
  w.initialIdle = {{0, 1}, {0, 1}, {1, 3}};
  JobPlan j = job(1, 1, 1, 0, 1);
  j.positions[0].frame.parts = {{0, 1}};
  j.positions[0].frame.bindCharge = 1;
  j.positions[0].reads = {kK};
  w.jobs.push_back(j);
  UnitPlan producer{2, 1, 1};
  producer.parts = {{0, 1}, {1, 1}};
  w.products[kK] = producer;
  return w;
}
TEST(PoolThird, BindRefusedReplayWithoutLoans) {
  const Result r = run(bindRefusedReplay());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  EXPECT_GT(r.witness.loans, 0u);
  EXPECT_GT(r.witness.bindRefusals, 0u) << "no run refused the placement";
  EXPECT_GT(r.witness.noLoanAdmits, 0u);
  EXPECT_GT(r.witness.retirements, 0u);
}
TEST(Mutant, BindRefusedReplayMayBorrow) {
  expectOnceMore(bindRefusedReplay(), Mutation::ReplayMayBorrow);
}

// The former loan cycle now records: the sibling's need retires the lent
// chunk, which cannot fit it exactly, once the unwind returns it.
WorldConfig poolLoanCycleThird() {
  WorldConfig w = world("pool-loan-cycle/third (pool form pending #455)", 4);
  w.pooled = true;
  JobPlan j = job(1, 2, 1, 0, 1);
  j.positions[0].frame.bytes = 4;
  j.positions[1].reads = {kK};
  w.jobs.push_back(j);
  w.products[kK] = UnitPlan{1, 1, 1};
  return w;
}
TEST(Digest, NoLoanMarkedOnlyWhereTheLayerReadsIt) {
  const auto replay = run(replayWithoutLoans(false));
  ASSERT_TRUE(replay.ok) << replay.violation;
  EXPECT_GT(replay.witness.noLoanAdmits, 0u);
  const auto cycle = run(poolLoanCycleThird());
  ASSERT_TRUE(cycle.ok) << cycle.violation;
  EXPECT_GT(cycle.witness.noLoanAdmits, 0u);
  EXPECT_EQ(cycle.witness.ends, std::set<std::string>{"none;"});
}
TEST(PoolThird, LoanCycleFinishes) {
  const Result r = run(poolLoanCycleThird());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  EXPECT_GT(r.witness.loans, 0u);
  EXPECT_GT(r.witness.retirements, 0u);
}

// pool-overtaking: two jobs under a budget of three, one byte of stream idle at the start: one of two positions (two of
// scratch each, a window of one), one of one position (two of stream). The pool serves its waiters in no order, so a
// younger admission (the first job's next position) may take room the older waiter's need retired. S4's winner rule,
// its cover rule and its reading that nothing is admitted into the winner's room bound the overtaking: every job
// finishes.
WorldConfig poolOvertaking() {
  WorldConfig w = world("pool-overtaking (pool form pending #455)", 3);
  w.pooled = true;
  w.initialIdle = {{1, 1}};
  JobPlan a = job(1, 2, 2, 0, 1);
  for (PositionPlan& p : a.positions) p.frame.parts = {{0, 2}};
  JobPlan b = job(2, 1, 2);
  b.positions[0].frame.parts = {{1, 2}};
  w.jobs = {a, b};
  return w;
}
TEST(PoolThird, OvertakingBounded) {
  const Result r = run(poolOvertaking());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
  EXPECT_GT(r.witness.overtakes, 0u) << "no admission overtook a live older waiter of another position";
  EXPECT_GT(r.witness.overtakenServed, 0u) << "no overtaken waiter was served later on its path";
  EXPECT_GT(r.witness.retirements, 0u);
  EXPECT_GT(r.witness.wakes, 0u);
}
// Overtaking unbounded by the winner rule: a non-winner's parked holdings kept from the winner's cover.
TEST(Mutant, OvertakingNonWinnerHolds) {
  expectRed(poolOvertaking(), Mutation::NonWinnerWaitsHolding, "cover");
}

TEST(Mutant, BindAloneNoReclaim) {
  WorldConfig w = bindRefusedAlone(true);
  w.core.reclaimThread = false;  // only the scheduler can complete this batch
  expectRed(w, Mutation::BindAloneNoReclaim, "return: stranded frame ticket");
}

// bind-block-ends-with-the-edit: bind-refused-behind-gated-master with the edit cancelled at any point. While the edit's
// position, refused at bind, keeps master admission out (S5 across the cold gap), the cancel ends the block with the
// job, and the master resumes and finishes.
WorldConfig bindBlockCancelled() {
  WorldConfig w = world("bind-block-ends-with-the-edit", 4);
  w.jobs.push_back(job(1, 1, 2));
  JobPlan e = editJob(2, 1, 1, true);
  e.positions[0].frame.bindCharge = 2;
  w.jobs.push_back(e);
  w.jobCancels = 1;
  w.cancelOnly = 2;
  return w;
}
TEST(Review2, BindBlockEndsWithTheEdit) {
  const Result r = run(bindBlockCancelled());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_TRUE(r.witness.ends.count("none;cancelled;")) << "no run cancelled the edit";
  for (const std::string& e : r.witness.ends) EXPECT_EQ(e.rfind("none;", 0), 0u) << e;
  EXPECT_GT(r.witness.bindBlocks, 0u);
}
TEST(Mutant, BindBlockOutlivesJob) {
  expectRed(bindBlockCancelled(), Mutation::BindBlockOutlivesJob, "progress");
}

// grant-then-return-refused (N2's named exception to a grant's guarantee, #439): a frame of two overflows and its
// retry carries it, growing one; its earlier round's recording ends between the growth's dry run and the record (a
// range comes back, first fit places differently), and the record is refused with the budget kind and a shortfall of
// one. The loop grows again at the shortfall (at most 3 times) and the job finishes. `persistent`: refused at every
// record after a grant, under a budget with room for more: three regrowths, then cold, and the fresh frame records.
WorldConfig grantThenReturn(bool persistent) {
  WorldConfig w = world(persistent ? "grant-then-return-refused/persistent" : "grant-then-return-refused", persistent ? 8 : 4);
  JobPlan j = job(1, 1, 2);
  j.positions[0].frame = UnitPlan{2, 1, 1, true, 3};
  j.positions[0].frame.carryGrowth = 1;
  j.positions[0].frame.returnShortfall = 1;
  j.positions[0].frame.returnRefusals = persistent ? 100 : 1;
  j.positions[0].frame.returnPersistent = persistent;
  w.jobs.push_back(j);
  return w;
}
TEST(Review2, GrantThenReturnRefused) {
  for (bool persistent : {false, true}) {
    const Result r = run(grantThenReturn(persistent));
    ASSERT_TRUE(r.ok) << r.violation;
    expectComplete(r);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
    EXPECT_GT(r.witness.budgetRefusals, 0u);
    EXPECT_GT(r.witness.regrows, 0u);
    if (persistent) EXPECT_EQ(r.witness.regrows, 3u);
  }
}
TEST(Mutant, RegrowNever) { expectRed(grantThenReturn(false), Mutation::RegrowNever, "regrow"); }
TEST(Mutant, RegrowUnbounded) { expectRed(grantThenReturn(true), Mutation::RegrowUnbounded, "regrow"); }

// The reserve's linger runs from the event at which the last edit job ended: an edit job live at 100 and finished at
// 300 keeps a linger of 100 until 400.
TEST(Review2, ReserveLingerFromTheLastEditsEnd) {
  Config c;
  c.frameLimit = 4;
  c.residentLimit = 4;
  c.reserveForm = ReserveForm::WhileLive;
  c.reserveBytes = 1;
  c.reserveLingerNs = 100;
  Core core(c);
  std::vector<Effect> out;
  std::uint32_t finishStream = ~0u;
  std::vector<std::uint64_t> limits;
  const auto step = [&](Event e) {
    core.step(e, out);
    for (const Effect& x : out) {
      if (x.kind == Effect::Kind::SetLimit) limits.push_back(x.value);
      if (x.kind == Effect::Kind::Finish) finishStream = x.stream;
    }
    out.clear();
  };
  Event add;
  add.kind = Event::Kind::AddJob;
  add.ns = 100;
  add.spec.id = 1;
  add.spec.cls = Class::Edit;
  add.spec.window = 1;
  add.spec.streams.push_back(StreamSpec{0, 0});
  step(add);
  ASSERT_EQ(limits, std::vector<std::uint64_t>{3});
  ASSERT_NE(finishStream, ~0u);
  Event fin;
  fin.kind = Event::Kind::Finished;
  fin.stream = finishStream;
  fin.ns = 300;
  step(fin);
  EXPECT_EQ(limits.size(), 1u) << "raised at the edit's end, before its linger";
  Event tick;
  tick.kind = Event::Kind::Tick;
  tick.ns = 399;
  step(tick);
  EXPECT_EQ(limits.size(), 1u) << "raised inside the linger";
  tick.ns = 400;
  step(tick);
  EXPECT_EQ(limits, (std::vector<std::uint64_t>{3, 4}));
}

// conservative (M2's baseline): one attempt at a time on the device, windows of one, no packs; every head commits in
// its turn, an edit arriving at any point included.
TEST(Credit, ConservativeSchedulerOneAttemptAtATime) {
  WorldConfig w = world("conservative", 2);
  w.core.conservative = true;
  w.core.packMax = 2;
  w.jobs.push_back(job(1, 3));
  w.jobs.push_back(editJob(2, 1, 1, true));
  const Result r = run(w);
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
  EXPECT_EQ(r.witness.maxLive, 1u);
  EXPECT_EQ(r.witness.packs, 0u);
}

// ---- The mutants (S1's list) -------------------------------------------------------------------------------------

TEST(Mutant, SkipGate) { expectRed(countBeforeDelivery(), Mutation::SkipGate, "gate"); }
TEST(Mutant, StopOutsideLock) { expectRed(countBeforeDelivery(), Mutation::StopOutsideLock, "stop"); }
TEST(Mutant, CancelledCommits) { expectRed(cancelThenStale(), Mutation::CancelledCommits, "stale"); }
TEST(Mutant, AfterOneClean) { expectRed(aheadOfVerdictEach(), Mutation::AfterOneClean, "trust"); }
TEST(Mutant, RejectedReadAgain) { expectRed(aheadOfVerdict(), Mutation::RejectedReadAgain, "product"); }
TEST(Mutant, LostTeachesAlone) { expectRed(aheadOfVerdict(), Mutation::LostTeachesAlone, "lost"); }
TEST(Mutant, LostCommits) { expectRed(aheadOfVerdict(), Mutation::LostCommits, "clean"); }
TEST(Mutant, TrustAheadOfSource) { expectRed(aheadOfVerdictChain(3), Mutation::TrustAheadOfSource, "trust"); }
TEST(Mutant, EarlyBehindJudged) { expectRed(earlyBehindJudged(), Mutation::EarlyBehindJudged, "trust"); }
TEST(Mutant, ReadBeforeTrust) { expectRed(crossInstanceReader(2), Mutation::ReadBeforeTrust, "trust"); }
TEST(Mutant, WhoeverAsksMakes) { expectRed(firstMaker(2, false), Mutation::WhoeverAsksMakes, "order"); }
TEST(Mutant, WalksBeforeDescribed) { expectRed(firstMaker(2, true), Mutation::WalksBeforeDescribed, "order"); }
TEST(Mutant, GivenForgotten) { expectRed(firstMakerPasses(false), Mutation::GivenForgotten, "claims: "); }
TEST(Mutant, GivenPastItsWalk) { expectRed(firstMakerPasses(true), Mutation::GivenPastItsWalk, "walks"); }
TEST(Mutant, KeepClaimOnRefusal) { expectRed(emptyAfterRefusal(), Mutation::KeepClaimOnRefusal, "progress"); }
TEST(Mutant, NonWinnerWaitsHolding) { expectRed(twoHalfHeads(), Mutation::NonWinnerWaitsHolding, "cover"); }
TEST(Mutant, NoColdRoute) { expectRed(fitsOnlyCold(), Mutation::NoColdRoute, "progress"); }
// The lost answer leaves the winner waiting on a growth the layer already answered. Since the winner's waits are judged
// again at every pump (coverWinner), the core does not wait for ever: the wait unwinds cold, and its position, whose
// retry meets the same injected refusal path again, cycles through attempts (since point 2's growth rule the world's
// retry growth fits the budget, so the cold route no longer ends it).
TEST(Mutant, GrowthBeforeReturnLost) {
  expectRed(callbackBeforeReturn(), Mutation::GrowthBeforeReturnLost, "progress");
}
TEST(Mutant, NoDrain) { expectRed(fullHandedRing(Consumer::Withhold), Mutation::NoDrain, "progress"); }
TEST(Mutant, TrustFromHook) { expectRed(lateErrorSeedsReader(), Mutation::TrustFromHook, "trust"); }
TEST(Mutant, SettleWhileLive) { expectRed(recordingErrorIdle(), Mutation::SettleWhileLive, "stop"); }
TEST(Mutant, ReleaseBeforeLease) {
  WorldConfig w = parks();
  w.effectsReadMark = false;
  expectRed(w, Mutation::ReleaseBeforeLease, "lease");
}
TEST(Mutant, WinnerWaitsOnSelf) { expectRed(winnerSelfWait(), Mutation::WinnerWaitsOnSelf, "return: stranded frame ticket"); }
TEST(Mutant, CommitAfterPackRejection) {
  expectRed(mixedPackInnocentHead(), Mutation::CommitAfterPackRejection, "clean");
}
TEST(Mutant, RetryHidesRejection) { expectRed(overflowBesideRejection(), Mutation::RetryHidesRejection, "clean"); }
TEST(Mutant, RetryHidesTheOtherRejection) { expectRed(twoRejectionsInAPack(), Mutation::RetryHidesRejection, "clean"); }
TEST(Mutant, AdoptsWhatStands) { expectRed(retryTakesAKeptProduct(Settlement::Final), Mutation::AdoptsWhatStands, "single flight"); }
TEST(Mutant, RetryLostToEarlierRound) { expectRed(producerRejectedAlone(), Mutation::RetryLostToEarlierRound, "lost"); }
TEST(Mutant, CopyLostToRejection) {
  expectRed(rejectionUnderACopy(Settlement::Final), Mutation::CopyLostToRejection, "lost");
}
TEST(Mutant, PackedAgain) { expectRed(twoRejectionsInAPack(), Mutation::PackedAgain, "progress"); }
TEST(Mutant, RefundDebt) { expectRed(debtRide(Debt::Oversized), Mutation::RefundDebt, "credit"); }
TEST(Mutant, DebtBlocksCarrier) { expectRed(debtRide(Debt::Oversized), Mutation::DebtBlocksCarrier, "progress"); }
TEST(Mutant, IgnoreRetry) { expectRed(fitsOnlyCold(), Mutation::IgnoreRetry, "clean"); }
TEST(Mutant, PrepareWhileRunning) { expectRed(fitsOnlyCold(), Mutation::PrepareWhileRunning, "frame data"); }
TEST(Mutant, PrepareBeforeProducer) {
  expectRed(lateErrorSeedsReader(), Mutation::PrepareBeforeProducer, "order");
}

// ---- Form B: Yield on entry, Wait on a kept winner's retry -------------------------------------------------
// Two positions can both lose the same room while the head is busy. Their releases must not let them
// ping-pong forever: each replay keeps its original turn until service or independent end.
WorldConfig replayOrder() {
  WorldConfig w = world("yield/replay-order", 3);
  w.checkReplayOrder = true;
  w.pooled = true;
  w.attemptBound = 10;  // the most a position takes, over the whole space: it closes (33,628,096 states) with no cycle
  JobPlan j = job(1, 3, 1, 0, 3);
  j.positions[0].frame.bytes = 2;
  j.positions[0].frame.parts = {{0, 2}};
  for (std::uint32_t p : {1u, 2u}) {
    j.positions[p].frame.parts = {{0, 1}};
    j.positions[p].frame.bindCharge = 2;
  }
  w.jobs.push_back(j);
  return w;
}
// An edit that arrives at any point and takes the replays' room: a replay it revokes was refused before the other
// position, and its position still goes first. Bounded by design (six million states without closing).
WorldConfig replayOrderPassed() {
  WorldConfig w = replayOrder();
  w.name = "yield/replay-passed (bounded by design)";
  w.jobs.push_back(editJob(2, 1, 2, true));
  w.maxStates = std::min<std::uint64_t>(w.maxStates, longRun() ? kBoundedLong : 300'000);
  return w;
}
WorldConfig waitingWinner() {
  WorldConfig w = world("kept-winner-and-refused-neighbour", 3);
  w.pooled = true;
  JobPlan j = job(1, 2);
  for (PositionPlan& pp : j.positions) pp.frame.bindCharge = 2;
  w.jobs.push_back(j);
  return w;
}
// An edit can take the winner's place between a placement refusal and the reclaim which would wake it.
WorldConfig displacedPlacement() {
  WorldConfig w = world("displaced-kept-placement", 4);
  w.pooled = true;
  w.initialIdle = {{1, 1}};
  JobPlan master = job(1, 1, 2);
  master.positions[0].frame.bindCharge = 2;
  w.jobs.push_back(master);
  w.jobs.push_back(editJob(2, 1, 1, true));
  return w;
}
TEST(Stall, DisplacedPlacement) {
  const Result r = run(displacedPlacement());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.displacedUnwinds, 0u);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
}
TEST(Stall, DisplacedPlacementWaits) {
  expectRed(displacedPlacement(), Mutation::DisplacedPlacementWaits, "lead: a kept placement");
}

TEST(Stall, NeighbourYieldsBesideKeptRetry) {
  const Result r = run(waitingWinner());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  EXPECT_EQ(r.witness.holderEndsAnswers, 0u);
  EXPECT_GT(r.witness.yieldedBesideWinner, 0u);
  EXPECT_GT(r.witness.placementRetries, 0u);
}
TEST(Stall, WinnerCloses) { expectRed(waitingWinner(), Mutation::TwoWaiting, "winner closes stall"); }
TEST(Stall, NonWinnerWait) { expectRed(waitingWinner(), Mutation::NonWinnerWait, "non-yielding placement"); }
// Both units overflow. The producer's new arena can wait at the physical bound while a neighbour
// holds the credit the frame's growth needs. No interleaving may leave both waits registered.
WorldConfig growthAndPlacement() {
  WorldConfig w = world("growth-beside-kept-placement", 4);
  w.pooled = true;
  w.initialIdle = {{1, 1}};
  JobPlan j = job(1, 1);
  j.positions[0].frame = UnitPlan{1, 1, 1, true, 2};
  j.positions[0].reads = {kK};
  w.products[kK] = UnitPlan{1, 1, 1, true, 2};
  w.jobs = {j, job(2, 1)};
  return w;
}
TEST(Stall, GrowthAndPlacement) {
  WorldConfig w = growthAndPlacement();
  const Result r = run(longWorld(w));
  ASSERT_TRUE(r.ok) << r.violation;
  expectClosed(r, true);
  EXPECT_GT(r.witness.retries, 0u);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
}
TEST(Stall, BothWait) { expectRed(growthAndPlacement(), Mutation::BothWait, "two waits"); }
TEST(Stall, ReAgeReplays) { expectRed(replayOrder(), Mutation::ReAgeReplays, "progress"); }
TEST(Stall, AgeEndsWithReplay) {
  expectRed(replayOrderPassed(), Mutation::AgeEndsWithReplay, "progress: a younger replay overtook");
}
TEST(Stall, ReplayPassedByAnEdit) {
  const Result r = run(replayOrderPassed());
  ASSERT_TRUE(r.ok) << r.violation.substr(0, 1400);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
  EXPECT_GT(r.witness.lateJobs, 0u);
  EXPECT_GT(r.witness.bindRefusals, 0u);
}
TEST(Stall, ReadmitTogether) { expectRed(replayOrder(), Mutation::ReadmitTogether, "progress"); }
TEST(Stall, TwoRefusedPlacements) {
  WorldConfig w = replayOrder();
  const Result r = run(longWorld(w));
  ASSERT_TRUE(r.ok) << r.violation;
  expectClosed(r, true);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  EXPECT_GT(r.witness.bindRefusals, 0u);
  EXPECT_EQ(r.witness.holderEndsAnswers, 0u);
  EXPECT_GT(r.witness.readmittedBesideWinner, 0u) << "no readmitted neighbour yielded beside the waiting winner";
}

// ---- Caller-side finality for Device tickets ------------------------------------------------------------------

// One-byte reservation, two-byte placement, two resident bytes. Only the extra chunk sees device pressure.
WorldConfig deviceWorld(bool free) {
  WorldConfig w = world(free ? "device/return-pending" : "device/pinned-residents", 8);
  w.pooled = true;
  w.deviceLimit = free ? 5 : 4;
  w.core.reportedBudget = 8;  // a recommendation, deliberately different from the actual driver cap
  w.initialPending = free ? 1 : 0;
  w.impossibleAllowed = !free;
  JobPlan j = job(1, 1);
  j.positions[0].frame.bindCharge = 2;
  j.positions[0].ranges = {RangeNeed{11, 2}};
  w.jobs = {j};
  return w;
}
// S3 records the whole instance before submitting anything. Each frame fits alone under
// three bytes, but the reader's three must coexist with its producer's one.
WorldConfig siblingPlacement(bool device, bool returns = false) {
  WorldConfig w = world(std::string("joint/") + (device ? "device" : "root") + (returns ? "/return" : "/impossible"),
                        device ? 8 : returns ? 4 : 3);
  w.pooled = true;
  w.deviceLimit = device ? (returns ? 4 : 3) : 0;
  if (returns) {
    if (device) w.initialPending = 1;
    else w.initialIdle = {{1, 1}};
  }
  JobPlan j = job(1, 1);
  j.positions[0].reads = {kK};
  j.positions[0].frame.bindCharge = 2;
  w.products[kK] = UnitPlan{};
  w.jobs = {j};
  w.impossibleAllowed = !returns;
  return w;
}
WorldConfig jointPinnedProduct() {
  WorldConfig w = siblingPlacement(true);
  w.name = "joint/pinned-product";
  w.deviceLimit = 4;  // both frames would fit exactly, but not alongside their live product
  w.productBytes = 1;
  return w;
}
TEST(DeviceRoom, JointPinnedProduct) {
  const Result r = run(jointPinnedProduct());
  ASSERT_TRUE(r.ok) << r.violation.substr(0, 1200);
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"impossible;"});
  EXPECT_EQ(r.witness.colds, 1u);
  EXPECT_EQ(r.witness.productEvictions, 0u);
}
// Three nominal one-byte admissions pass the whole-round preflight. If the first producer
// takes an extra byte at record before the last admission runs, that admission (not the
// producer's placement) is the waiting request. Otherwise the placement waits.
WorldConfig grownBeforeAdmit() {
  WorldConfig w = siblingPlacement(false);
  w.name = "joint/charged-before-admission";
  w.jobs[0].positions[0].reads = {kK, kK + 1};
  w.jobs[0].positions[0].frame.bindCharge = 0;
  w.products[kK].bindCharge = 1;
  w.products[kK + 1] = UnitPlan{};
  return w;
}
TEST(DeviceRoom, JointAdmission) {
  const Result r = run(grownBeforeAdmit());
  ASSERT_TRUE(r.ok) << r.violation.substr(0, 1100);
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"impossible;"});
  EXPECT_GT(r.witness.admitAfterCharge, 0u);
  EXPECT_EQ(r.witness.colds, 1u);
}
TEST(DeviceRoom, SkipJointAdmission) {
  expectOnceMore(grownBeforeAdmit(), Mutation::SkipJointAdmission);
}
// A master parked behind an edit's gate, its product made and no frame admitted, holds device memory the edit's
// placement needs. Revoked for it, it starts again only once the edit has recorded: sooner, it makes the product again
// in the room it was revoked for.
WorldConfig pinsRevoked() {
  WorldConfig w = jointPinnedProduct();
  w.name = "joint/pins-revoked";
  w.deviceLimit = 5;  // the master's round fits
  w.impossibleAllowed = false;
  JobPlan edit = editJob(2, 1, 1, true);
  edit.positions[0].frame.bindCharge = 4;  // the whole device
  w.jobs.push_back(edit);
  return w;
}
TEST(DeviceRoom, PinsRevoked) {
  const Result r = run(pinsRevoked());
  ASSERT_TRUE(r.ok) << r.violation.substr(0, 1400);
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
  EXPECT_GT(r.witness.heldRevoked, 0u);
  EXPECT_GT(r.witness.holdsServed, 0u);
}
// The walk to the first position held out, and to the winner's revocation in a world that has one. A late job comes
// when `arrive` says so; of the pool's work, the lowest `order` goes first (by default an instance's, then job 1's).
using Arrive = std::function<bool(const World&, const Core&)>;
using Order = std::function<int(const Effect&, const Core&)>;
int jobOneFirst(const Effect& e, const Core& c) {
  return e.kind == Effect::Kind::Instantiate || e.kind == Effect::Kind::Submit ? 0 : c.jobOf(e.att) == 1 ? 1 : 2;
}
std::optional<std::vector<Action>> toTheFirstHold(const WorldConfig& w, const Arrive& arrive = {},
                                                  const Order& order = jobOneFirst) {
  return steer(w, [&](const World& x, const Core& c, const std::vector<Action>& acts) {
    std::size_t work = acts.size();
    int best = 0;
    for (std::size_t i = 0; i < acts.size(); ++i) {
      const Action::Kind k = acts[i].kind;
      if (k == Action::Kind::AddJob && arrive && arrive(x, c)) return i;
      if (k == Action::Kind::Revoke && x.witness().heldRevoked && acts[i].index == c.winnerAttempt()) return i;
      if (k == Action::Kind::AddJob || k == Action::Kind::EvictProduct || k == Action::Kind::Revoke ||
          k == Action::Kind::CancelJob || k == Action::Kind::DeviceLost) continue;
      const int rank = k == Action::Kind::Pool ? order(x.pool[acts[i].index], c) :
                       k == Action::Kind::PoolEnd ? order(x.preparing[acts[i].index], c) : 0;
      if (work == acts.size() || rank < best) work = i, best = rank;
    }
    return work;
  }, [&](const World& x, const Core&) {
    return x.witness().heldRevoked + x.witness().heldAtBind > 0 && (!arrive || x.witness().lateJobs > 0) &&
           x.usedRevokes == w.revokes;
  });
}
TEST(DeviceRoom, LoserReturnsEarly) { expectRed(pinsRevoked(), Mutation::LoserReturnsEarly, "hold: "); }
// Three jobs of one class and no product: the first needs the whole device. The other two do not take turns in the room
// each other's end returns.
WorldConfig threeJobs() {
  WorldConfig w = world("joint/three-jobs", 16);
  w.pooled = true;
  w.deviceLimit = 5;
  w.jobs = {editJob(1, 1, 1, false), editJob(2, 1, 1, false), editJob(3, 1, 1, false)};
  w.jobs[0].positions[0].frame.bindCharge = 4;
  return w;
}
TEST(DeviceRoom, ThreeJobs) {
  WorldConfig w = threeJobs();
  const auto prefix = toTheFirstHold(w);
  ASSERT_TRUE(prefix);
  const Result r = run(longWorld(w), *prefix);
  ASSERT_TRUE(r.ok) << r.violation.substr(0, 1400);
  expectClosed(r, true);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;none;"});
  EXPECT_GT(r.witness.heldRevoked, 0u);
}
// Two edits, each needing the master's memory: it is revoked at most once for each.
WorldConfig editStream() {
  WorldConfig w = pinsRevoked();
  w.name = "joint/edit-stream";
  w.core.frameLimit = 16;  // the device alone is short
  w.countRevocations = true;
  w.jobs.push_back(w.jobs[1]);
  w.jobs[2].spec.id = 3;
  return w;
}
TEST(DeviceRoom, EditStream) {
  WorldConfig w = editStream();
  // The walk to the first turn, both edits arrived by then.
  const auto prefix = steer(w, [](const World& x, const Core&, const std::vector<Action>& acts) {
    std::size_t work = acts.size();
    for (std::size_t i = 0; i < acts.size(); ++i) {
      const bool arrival = acts[i].kind == Action::Kind::AddJob;
      if (arrival && !x.products.empty()) return i;
      if (work == acts.size() && !arrival && acts[i].kind != Action::Kind::EvictProduct) work = i;
    }
    return work;
  }, [](const World& x, const Core&) { return x.witness().deviceTurns > 0; });
  ASSERT_TRUE(prefix) << "the walk did not reach the first turn";
  const Result r = run(longWorld(w), *prefix);
  ASSERT_TRUE(r.ok) << r.violation.substr(0, 1400);
  expectClosed(r, true);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;none;"});
  EXPECT_EQ(r.witness.mostRevocations, 2u);
  EXPECT_EQ(r.witness.revokedAgain, 0u);
}
// The winner never depends on a position held out. Here the loser made the product the winner reads.
//  - trusted: the loser read the only trusted generation, which goes once the winner's own attempt has been revoked:
//    the winner's cold replay makes the next.
//  - producing: the winner waits to create a second product while it reads the one the loser was making: the loser's
//    claim is abandoned and the winner makes both. (A placement waits only with every read trusted, so a claim still in
//    the making is met by a creation's wait alone.)
WorldConfig heldMaker(bool trusted) {
  WorldConfig w = world(trusted ? "joint/held-trusted" : "joint/held-producing", 16);
  w.pooled = true;
  w.productBytes = 1;
  w.products[kK] = w.products[kK + 1] = UnitPlan{};
  JobPlan maker = job(1, trusted ? 2 : 1), edit = editJob(2, 1, 1, true);
  edit.positions[0].reads = {kK};
  if (trusted) {
    for (PositionPlan& p : maker.positions) p.reads = {kK};
    maker.positions[1].reads.push_back(kK + 1);
    maker.spec.window = 1;
    edit.positions[0].frame.bindCharge = 2;
    w.deviceLimit = 5;  // the edit's cold round: two frames of one, the placement's two, the product
    w.revokes = 1;
  } else {
    maker.positions[0].reads = {kK};
    maker.positions[0].frame.bytes = 3;
    edit.positions[0].reads.push_back(kK + 1);
    w.productSizes[kK + 1] = 2;
    w.deviceLimit = 6;  // three frames and the two products
  }
  w.jobs = {maker, edit};
  return w;
}
// The maker's last position has made every product it reads and records nothing yet.
bool makerHolds(const World& x, const Core& c) {
  const std::vector<PositionPlan>& p = x.cfg.jobs[0].positions;
  return c.committed(1, 0) + 1 == p.size() && x.products.size() == p.back().reads.size();
}
void expectHeldRed(const WorldConfig& world, const std::optional<std::vector<Action>>& prefix, Mutation m,
                   const std::string& check) {
  if (!mutantsRun()) return;
  ASSERT_TRUE(prefix);
  WorldConfig w = world;
  w.core.mutation = m;
  const Result r = explore(w, *prefix);
  std::printf("[mutant] %s/%s -> %s\n", w.name.c_str(), name(m), r.violation.substr(0, r.violation.find('\n')).c_str());
  EXPECT_TRUE(r.violation.starts_with(check)) << r.violation.substr(0, 1400);
}
TEST(DeviceRoom, HeldMaker) {
  for (const bool trusted : {true, false}) {
    const WorldConfig w = heldMaker(trusted);
    const auto prefix = toTheFirstHold(w, makerHolds);
    ASSERT_TRUE(prefix);
    const Result r = run(w, *prefix);
    ASSERT_TRUE(r.ok) << r.violation.substr(0, 1400);
    expectComplete(r);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
    EXPECT_GT(r.witness.heldRevoked, 0u);
    EXPECT_GT(r.witness.holdsServed, 0u);
    EXPECT_GT(r.witness.madeByWinner, 0u);
  }
}
TEST(DeviceRoom, HeldClaimKept) { expectRed(heldMaker(false), Mutation::HeldClaimKept, "progress: "); }
TEST(DeviceRoom, HoldNamesAttempt) {
  expectHeldRed(heldMaker(true), toTheFirstHold(heldMaker(true), makerHolds), Mutation::HoldNamesAttempt, "hold: ");
}
// A neighbour that has not lost waits to create a product when the winner's turn comes: its ticket, called in that
// turn, does not make the product in the room the winner's retry asks for.
WorldConfig ticketInTurn() {
  WorldConfig w = heldMaker(false);
  w.name = "joint/ticket-in-turn";
  w.deviceLimit = 5;
  w.productSizes[kK + 1] = 3;
  JobPlan maker = job(1, 1), neighbour = job(3, 1), edit = editJob(2, 1, 1, true);
  maker.positions[0].reads = {kK};
  neighbour.positions[0].reads = {kK + 1};
  edit.positions[0].frame.bindCharge = 4;  // the whole device
  w.jobs = {maker, neighbour, edit};
  return w;
}
std::optional<std::vector<Action>> neighbourWaits() {
  return toTheFirstHold(ticketInTurn(), [](const World& x, const Core&) { return !x.productWaiters.empty(); });
}
TEST(DeviceRoom, TicketInTurn) {
  const auto prefix = neighbourWaits();
  ASSERT_TRUE(prefix);
  const Result r = run(ticketInTurn(), *prefix);
  ASSERT_TRUE(r.ok) << r.violation.substr(0, 1400);
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;none;"});
}
TEST(DeviceRoom, ProductTicketPassesTurn) {
  expectHeldRed(ticketInTurn(), neighbourWaits(), Mutation::ProductTicketPassesTurn, "return: ");
}
// The edit done, the maker leads and waits to create its product; the neighbour's walk ends in that creation's turn.
TEST(DeviceRoom, AdmitInProductTurn) {
  expectHeldRed(ticketInTurn(), neighbourWaits(), Mutation::AdmitInProductTurn, "return: ");
}
// Every way of ceasing to be the winner lets its losers go in that step: a higher class arriving, a cancel, an end by
// name, a lost device.
enum class HoldEnd { Displaced, Cancelled, ByName, DeviceLost };
WorldConfig holdEnds(HoldEnd end) {
  const char* const names[] = {"displaced", "cancelled", "by-name", "device-lost"};
  WorldConfig w = world(std::string("joint/hold-ends/") + names[int(end)], 16);
  w.pooled = true;
  w.deviceLimit = 5;
  w.jobs = {job(1, end == HoldEnd::DeviceLost ? 2 : 1), job(2, 1)};
  w.jobs[0].positions[0].frame.bindCharge = 4;
  if (end == HoldEnd::ByName) {  // its product, two frames and the placement never fit together
    w.jobs[0].positions[0].reads = {kK};
    w.products[kK] = UnitPlan{};
    w.productBytes = 1;
  }
  if (end == HoldEnd::DeviceLost) w.jobs[1].positions[0].frame.bindCharge = 3;  // refused beside the submitted position
  if (end == HoldEnd::Displaced) {
    w.jobs.push_back(editJob(3, 1, 1, true));
    w.attemptBound = 40;  // as lead/edit-in-placement-turn
  }
  if (end == HoldEnd::Cancelled) w.jobCancels = w.cancelOnly = 1;
  w.impossibleAllowed = end == HoldEnd::ByName;
  w.deliveryWithheld = w.watchdog = end == HoldEnd::DeviceLost;
  return w;
}
auto toTheHold(HoldEnd end) {
  if (end == HoldEnd::DeviceLost)  // job 1's second position is submitted before its first is refused, and job 2 last
    return toTheFirstHold(holdEnds(end), {}, [](const Effect& e, const Core& c) {
      return e.kind == Effect::Kind::Instantiate || e.kind == Effect::Kind::Submit ? 0 :
             c.jobOf(e.att) == 1 ? 2 - int(c.attemptRecords().at(e.att).pos) : 3;
    });
  if (end != HoldEnd::Displaced) return toTheFirstHold(holdEnds(end));
  return toTheFirstHold(holdEnds(end), [](const World& x, const Core&) { return x.witness().heldRevoked > 0; });
}
TEST(DeviceRoom, HoldEnds) {
  for (const HoldEnd end : {HoldEnd::Displaced, HoldEnd::Cancelled, HoldEnd::ByName, HoldEnd::DeviceLost}) {
    WorldConfig world = holdEnds(end);
    const auto prefix = toTheHold(end);
    EXPECT_TRUE(prefix) << int(end);
    if (!prefix) continue;
    const bool displaced = end == HoldEnd::Displaced;
    const Result r = run(displaced ? longWorld(world) : world, *prefix);
    ASSERT_TRUE(r.ok) << r.violation.substr(0, 1400);
    expectClosed(r, displaced);
    const Witness& w = r.witness;
    if (end == HoldEnd::DeviceLost) EXPECT_GT(w.heldAtBind, 0u);
    EXPECT_GT(end == HoldEnd::Displaced ? w.holdsDisplaced : end == HoldEnd::Cancelled ? w.holdsCancelled :
              end == HoldEnd::ByName ? w.holdsEndedByName : w.holdsStopped, 0u);
  }
}
TEST(DeviceRoom, HoldOutlivesWinner) {
  for (const HoldEnd end : {HoldEnd::Displaced, HoldEnd::Cancelled, HoldEnd::ByName, HoldEnd::DeviceLost})
    expectHeldRed(holdEnds(end), toTheHold(end), Mutation::HoldOutlivesWinner, "lead: its lead's record");
}
// An admission the device refuses is judged as a placement it refuses (S4): what the loop can give back is given back,
// and the job ends by name only when the refusal repeats on a fresh ask with nothing left to come.
WorldConfig deviceAdmit(const char* name, std::uint64_t device) {
  WorldConfig w = world(std::string("admit/") + name, 16);  // the frame root never refuses here
  w.pooled = true;
  w.deviceLimit = device;
  w.productBytes = 1;
  return w;
}
// The second position's frame, whole, beside the first's product: pinned when the position reads it (no return can admit
// the frame), evicted when it does not.
WorldConfig admitBesideProduct(bool pinned) {
  WorldConfig w = deviceAdmit(pinned ? "pinned-product" : "evicted-product", 3);
  w.jobs = {job(1, 2, 1, 0, 1)};
  w.products[kK] = UnitPlan{};
  w.jobs[0].positions[0].reads = {kK};
  if (pinned) w.jobs[0].positions[1].reads = {kK};
  w.jobs[0].positions[1].frame.bytes = 3;
  w.impossibleAllowed = pinned;
  return w;
}
// Memory the loop knows nothing of (a store's outside it) holds what the frame needs, for good.
WorldConfig admitBesideForeign() {
  WorldConfig w = deviceAdmit("foreign-memory", 3);
  w.foreignBytes = 1;
  w.jobs = {job(1, 1, 3)};
  w.impossibleAllowed = true;
  return w;
}
// The producer's frame is in and the frame unit's is refused, beside the product both units are for.
WorldConfig admitSecondUnit() {
  WorldConfig w = deviceAdmit("second-unit", 2);
  w.products[kK] = UnitPlan{};
  w.jobs = {job(1, 1)};
  w.jobs[0].positions[0].reads = {kK};
  w.impossibleAllowed = true;
  return w;
}
// Another job's memory comes back: its frame drains; or the edit gate holds it admitted and not submitted; or it is
// parked with a product pinned. Each time the edit's admission is refused first and every job finishes.
WorldConfig admitBesideJob(const char* name, bool pins) {
  WorldConfig w = deviceAdmit(name, 3);
  w.jobs = {job(1, 1, pins ? 1 : 2), editJob(2, 1, 1, true)};
  w.jobs[1].positions[0].frame.bytes = pins ? 3 : 2;
  if (!pins) return w;
  w.products[kK] = UnitPlan{};
  w.jobs[0].positions[0].reads = {kK};
  return w;
}
// The master is cold before it is ever judged: the edit's admission revoked it for the product it pins, while its second
// product, which no room can hold beside the first, was refused. Its first refusal after that is not a fresh ask, so it
// asks once more before it ends by name.
WorldConfig admitColdAlready() {
  WorldConfig w = deviceAdmit("cold-already", 3);
  w.products[kK] = w.products[kK + 1] = UnitPlan{};
  w.productSizes[kK + 1] = 3;
  w.jobs = {job(1, 1), editJob(2, 1, 1, true)};
  w.jobs[0].positions[0].reads = {kK, kK + 1};
  w.jobs[1].positions[0].frame.bytes = 3;
  w.impossibleAllowed = true;
  return w;
}
// The device can never hold the frame as it was made first, and holds it made with the implementations that need the least:
// the engine makes it so when the core says that a refusal of it would end the job. `room` is what the least needs.
WorldConfig admitLeast(bool enough) {
  WorldConfig w = deviceAdmit(enough ? "least-fits" : "least-refused", 3);
  w.foreignBytes = 1;
  w.jobs = {job(1, 2)};
  for (PositionPlan& p : w.jobs[0].positions) {
    p.frame.bytes = 3;
    p.least = UnitPlan{};
    p.least->bytes = enough ? 2 : 3;
  }
  w.impossibleAllowed = !enough;
  return w;
}
// Two masters: the later one's admission is refused beside the winner's frame. It is never judged, and it runs later.
WorldConfig admitNonWinner() {
  WorldConfig w = deviceAdmit("non-winner", 3);
  w.jobs = {job(1, 1, 2), job(2, 1, 2)};
  return w;
}
TEST(DeviceAdmit, Worlds) {
  for (const auto& [w, ends] : std::vector<std::pair<WorldConfig, std::set<std::string>>>{
           {admitBesideProduct(true), {"impossible;"}},
           {admitBesideProduct(false), {"none;"}},
           {admitBesideForeign(), {"impossible;"}},
           {admitSecondUnit(), {"impossible;"}},
           {admitBesideJob("draining-frame", false), {"none;none;"}},
           {admitBesideJob("parked-pins", true), {"none;none;"}},
           {admitColdAlready(), {"impossible;none;"}},
           {admitNonWinner(), {"none;none;"}}}) {
    const Result r = run(w);
    EXPECT_TRUE(r.ok) << r.violation.substr(0, 1400);
    expectComplete(r);
    EXPECT_EQ(r.witness.ends, ends) << w.name;
    EXPECT_GT(r.witness.deviceAdmitWaits, 0u) << w.name;
    // The master's frame that the edit gate held unsubmitted came back: revoked, its recording dropped.
    if (w.name == "admit/draining-frame") EXPECT_GT(r.witness.droppedUnits, 0u);
  }
}
TEST(DeviceAdmit, AsRoom) {
  expectRed(admitBesideForeign(), Mutation::DeviceAdmitAsRoom, "return: stranded Device ticket");
  expectRed(admitBesideProduct(false), Mutation::DeviceAdmitAsRoom, "return: stranded Device ticket");
}
TEST(DeviceAdmit, JudgeBesideReturns) {
  expectRed(admitBesideJob("draining-frame", false), Mutation::JudgeBesideReturns, "return: false Device judgement");
}
TEST(DeviceAdmit, LayerSaysNever) {
  expectRed(admitBesideForeign(), Mutation::LayerSaysNever, "return: stranded Device ticket");
}
TEST(DeviceAdmit, LeastFits) {
  for (const bool enough : {true, false}) {
    const Result r = run(admitLeast(enough));
    EXPECT_TRUE(r.ok) << r.violation.substr(0, 1400);
    expectComplete(r);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{enough ? "none;" : "impossible;"});
    EXPECT_GT(r.witness.lastAsks, 0u);
  }
}
TEST(DeviceAdmit, LastAskUnsaid) {
  expectRed(admitLeast(true), Mutation::LastAskUnsaid, "progress");
  expectRed(admitLeast(false), Mutation::LastAskUnsaid, "device finality: the engine was not told");
}
TEST(DeviceAdmit, JudgeFirstAsk) {
  expectRed(admitColdAlready(), Mutation::JudgeFirstAsk, "device finality: the position did not have exactly one fresh ask");
}
WorldConfig stagedDevice(bool edit);
WorldConfig evictProduct();
// A range, or its staging copy, that the device and not the resident budget refuses. It is judged as an admission is: what
// others hold comes back first, the position asks once more on a cold round, and only then does its job end by name.
// Nothing can come back: two bytes that are not the loop's, or the range itself, beside its staging copy.
WorldConfig rangeAlone(bool staging) {
  WorldConfig w = world(staging ? "range/staging-impossible" : "range/impossible", 8);
  w.pooled = true;
  w.deviceLimit = 3;
  w.foreignBytes = staging ? 0 : 2;
  w.impossibleAllowed = true;
  JobPlan j = job(1, 1);
  j.positions[0].ranges = {RangeNeed{11, 2, staging, 1}};
  w.jobs = {j};
  return w;
}
// A free under way returns what it lacks.
WorldConfig rangePending(bool staging) {
  WorldConfig w = rangeAlone(staging);
  w.name = staging ? "range/staging-return" : "range/return";
  w.foreignBytes = 0;
  w.initialPending = staging ? 1 : 2;
  w.deviceLimit = staging ? 4 : 3;
  w.impossibleAllowed = false;
  return w;
}
// The position before it leaves its product in the store and its chunks idle.
WorldConfig rangeBesideProduct() {
  WorldConfig w = evictProduct();
  w.name = "range/evict-product";
  auto& p = w.jobs.front().positions[1];
  p.frame.bindCharge = 0;
  p.ranges = {RangeNeed{11, 3}};
  return w;
}
// The master's staged range holds what the edit's range needs, and the edit gate keeps its copy from its commit: only
// revoking its maker returns it.
WorldConfig rangeBesideRange() {
  WorldConfig w = stagedDevice(true);
  w.name = "range/revoke-unpublished";
  w.deviceLimit = 5;
  w.jobs[1].positions[0].frame.bindCharge = 0;
  w.jobs[1].positions[0].ranges = {RangeNeed{12, 2}};
  return w;
}
// The master's frame is admitted, and the edit's gate keeps it from its submission: only revoking it returns its bytes.
WorldConfig rangeBesideFrame() {
  WorldConfig w = world("range/revoke-frame", 8);
  w.pooled = true;
  w.deviceLimit = 4;
  JobPlan e = editJob(2, 1, 1, true);
  e.positions[0].ranges = {RangeNeed{12, 3}};
  w.jobs = {job(1, 1, 2), e};
  return w;
}
// The master asked for the range the edit needs too, and was refused. The edit is judged on its own ask, which is its own
// always: a refused load leaves nothing of itself.
WorldConfig rangeShared(bool returns, bool staging = false) {
  WorldConfig w = returns ? rangePending(staging) : rangeAlone(staging);
  w.name = staging ? "range/shared-staging" : returns ? "range/shared-return" : "range/shared-impossible";
  JobPlan e = editJob(2, 1, 1, true);
  e.positions[0].ranges = w.jobs[0].positions[0].ranges;
  w.jobs.push_back(e);
  return w;
}
// The edit's frame then fits beside nothing.
WorldConfig rangeTakenOver() {
  WorldConfig w = rangeShared(true, true);
  w.name = "range/taken-over";
  w.jobs[1].positions[0].frame.bytes = 3;
  w.impossibleAllowed = true;
  return w;
}
// Its job is cancelled at any point of the wait, which nothing calls: the request is detached.
WorldConfig rangeCancelled() {
  WorldConfig w = rangeShared(false);
  w.name = "range/cancelled";
  w.jobCancels = 1;
  w.cancelOnly = 1;
  return w;
}
TEST(DeviceRange, Worlds) {
  for (const auto& [w, ends] : std::vector<std::pair<WorldConfig, std::set<std::string>>>{
           {rangeAlone(false), {"impossible;"}},
           {rangeAlone(true), {"impossible;"}},
           {rangePending(false), {"none;"}},
           {rangePending(true), {"none;"}},
           {rangeBesideProduct(), {"none;"}},
           {rangeBesideRange(), {"none;none;"}},
           {rangeShared(false), {"impossible;impossible;"}},
           {rangeShared(true), {"none;none;"}},
           {rangeShared(true, true), {"none;none;"}},
           {rangeTakenOver(), {"none;impossible;"}},
           {rangeBesideFrame(), {"none;none;"}},
           {rangeCancelled(), {"cancelled;impossible;", "impossible;impossible;"}}}) {
    const Result r = run(w);
    EXPECT_TRUE(r.ok) << r.violation.substr(0, 1400);
    expectComplete(r);
    EXPECT_EQ(r.witness.ends, ends) << w.name;
    EXPECT_GT(r.witness.deviceLoadWaits, 0u) << w.name;
  }
}
TEST(DeviceRange, AsResident) {
  expectRed(rangeAlone(false), Mutation::LoadRefusedAsBudget, "return: stranded Device ticket");
  expectRed(rangeAlone(true), Mutation::LoadRefusedAsBudget, "return: stranded Device ticket");
}
TEST(DeviceRange, BesideFrames) { expectRed(rangeBesideFrame(), Mutation::LoadBesideFrames, "return: stranded Device ticket"); }
TEST(DeviceRange, TurnEndsAtRoom) { expectRed(rangeBesideRange(), Mutation::DeviceTurnEndsAtRoom, "return: non-winner admitted"); }
TEST(DeviceRoom, JointRoot) {
  const Result r = run(siblingPlacement(false));
  ASSERT_TRUE(r.ok) << r.violation.substr(0, 1200);
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"impossible;"});
  EXPECT_EQ(r.witness.colds, 1u);
  EXPECT_EQ(r.witness.recordTooLarge, 1u);
}
// The frame as it was made first is over the loop's own limit beside its sibling, and made with the least it is not.
WorldConfig jointLeast() {
  WorldConfig w = siblingPlacement(false);
  w.name = "joint/least-fits";
  w.jobs[0].positions[0].least = UnitPlan{};
  w.impossibleAllowed = false;
  return w;
}
TEST(DeviceRoom, JointLeastFits) {
  const Result r = run(jointLeast());
  ASSERT_TRUE(r.ok) << r.violation.substr(0, 1200);
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  EXPECT_GT(r.witness.lastAsks, 0u);
}
TEST(DeviceRoom, JointLastAskUnsaid) { expectRed(jointLeast(), Mutation::LastAskUnsaid, "progress"); }
TEST(DeviceRoom, JointStandingReserve) {
  WorldConfig w = siblingPlacement(false);
  w.name = "joint/standing-reserve";
  w.core.frameLimit = 8;
  w.core.reserveForm = ReserveForm::Standing;
  w.core.reserveBytes = 5;
  const Result r = run(w);
  ASSERT_TRUE(r.ok) << r.violation.substr(0, 1200);
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"impossible;"});
  EXPECT_EQ(r.witness.colds, 1u);
}
// An edit's linger lowers only the master child to three. Its clock is the last
// possible event. Raising back to four admits the exact fit: one plus three, not one plus one plus three.
WorldConfig jointLinger() {
  WorldConfig w = siblingPlacement(false, true);
  w.name = "joint/linger-exact";
  w.initialIdle.clear();
  w.core.reserveForm = ReserveForm::WhileLive;
  w.core.reserveBytes = 1;
  w.core.reserveLingerNs = 1000;
  w.jobs.push_back(editJob(2, 0, 1, false));
  return w;
}
TEST(DeviceRoom, JointLingerExact) {
  const Result r = run(jointLinger());
  ASSERT_TRUE(r.ok) << r.violation.substr(0, 1200);
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
  EXPECT_EQ(r.witness.limitChanges, 2u);
  EXPECT_GT(r.witness.keptPlacements, 0u);
  EXPECT_EQ(r.witness.colds, 0u);
}
TEST(DeviceRoom, JointDoubleCount) {
  expectRed(jointLinger(), Mutation::DoubleCountPlacement, "return: false frame finality");
}
TEST(DeviceRoom, JointPassingLimit) {
  expectRed(jointLinger(), Mutation::PassingLimitFinal, "return: false frame finality");
}
// A placed texture needs no new arena: the ticket reports the current reservation.
// Even with room to spare on the root, the Device refusal can stand.
TEST(DeviceRoom, JointPlacedTexture) {
  WorldConfig w = siblingPlacement(true);
  w.name = "joint/placed-texture";
  w.jobs[0].positions[0].frame.bindCharge = 0;
  w.refusePlacedTexture = true;
  const Result r = run(w);
  ASSERT_TRUE(r.ok) << r.violation.substr(0, 1200);
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"impossible;"});
  EXPECT_GT(r.witness.deviceStanding, 0u);
  EXPECT_EQ(r.witness.layerNever, 0u);
  EXPECT_EQ(r.witness.colds, 1u);
}
TEST(DeviceRoom, JointDevice) {
  const Result r = run(siblingPlacement(true));
  ASSERT_TRUE(r.ok) << r.violation.substr(0, 1200);
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"impossible;"});
  EXPECT_EQ(r.witness.colds, 1u);
  EXPECT_EQ(r.witness.recordTooLarge, 1u);
}
TEST(DeviceRoom, JointReturn) {
  for (bool device : {false, true}) {
    const Result r = run(siblingPlacement(device, true));
    ASSERT_TRUE(r.ok) << r.violation.substr(0, 1200);
    expectComplete(r);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
    EXPECT_GT(r.witness.keptPlacements, 0u);
    EXPECT_EQ(r.witness.colds, 0u);
  }
}
// Other programs hold some of the device, and what is left is too little for the first position. It fits a device that is
// theirs alone, so it is asked for again, holding nothing, and only at the end is its job given up, by that name. Nobody
// tells the loop when they give it back.
enum class Others { Admission, Placement, Product, Load, TooLarge };
WorldConfig othersHold(Others what, bool returns, bool edit = false) {
  static const char* const names[] = {"admission", "placement", "product", "load", "too-large"};
  WorldConfig w = world(std::string("others/") + names[int(what)] + (returns ? "/return" : "/stay") + (edit ? "/edit" : ""), 16);
  w.pooled = true;
  w.deviceLimit = 4;
  w.othersBytes = 2;
  w.othersReturn = returns;
  w.core.othersGapNs = 1'000'000;
  w.core.othersForNs = 2'000'000;
  w.attemptBound = 10;
  w.jobs = {job(1, what == Others::Admission && !edit ? 2 : 1, 2)};  // a second frame that would fit
  PositionPlan& p = w.jobs[0].positions[0];
  if (what == Others::Admission) p.frame.bytes = 3;
  if (what == Others::Placement) p.frame.bindCharge = 2;
  if (what == Others::Load) p.ranges = {RangeNeed{11, 2}};
  if (what == Others::Product) {
    w.productBytes = 1;
    w.products[kK] = UnitPlan{};
    w.productSizes[kK] = 3;
    p.reads = {kK};
    p.frame.bytes = 1;
    w.deviceLimit = 6, w.othersBytes = 4;
  }
  if (what == Others::TooLarge) p.frame.bytes = 5, w.impossibleAllowed = true;
  if (edit) w.jobs.push_back(editJob(2, 1, 1, true));
  return w;
}
TEST(DeviceRoom, WhatOtherProgramsHoldIsWaitedFor) {
  for (const Others what : {Others::Admission, Others::Placement, Others::Product, Others::Load})
    for (const bool returns : {false, true})
      for (const bool edit : {false, true}) {
        if (edit && what != Others::Admission) continue;
        const Result r = run(othersHold(what, returns, edit));
        ASSERT_TRUE(r.ok) << r.violation.substr(0, 1400);
        expectComplete(r);
        std::set<std::string> ends{edit ? "others-hold;none;" : "others-hold;"};
        if (returns) ends.insert(edit ? "none;none;" : "none;");
        EXPECT_EQ(r.witness.ends, ends) << int(what) << returns;
      }
}
TEST(DeviceRoom, WhatNoDeviceHoldsIsFinalWhoeverElseHoldsSome) {
  const Result r = run(othersHold(Others::TooLarge, true));
  ASSERT_TRUE(r.ok) << r.violation.substr(0, 1400);
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"impossible;"});
}
// With products made ahead of the frames: the frame waits, and what is made ahead of the one behind it doesn't go on (frame);
// or what makes the product has no room, and leaves it to the frame, which waits (maker).
WorldConfig othersHoldAhead(bool maker, bool returns) {
  WorldConfig w = othersHold(Others::Admission, returns);
  w.name = std::string("others/ahead/") + (maker ? "maker" : "frame") + (returns ? "/return" : "/stay");
  JobPlan& j = w.jobs[0];
  j.spec.cls = Class::Master;
  j.spec.streams.push_back(StreamSpec{.makesFor = 0});
  for (std::uint32_t p = 0; p < 2; ++p) {
    PositionPlan& at = j.positions[p];
    at.frame.bytes = maker || p ? 1 : 3;
    at.reads = {kK + p}, at.ahead = {{.makes = {kK + p}, .reads = {}}};
    w.products[kK + p] = UnitPlan{.bytes = maker && !p ? 3u : 1u};
  }
  return w;
}
TEST(DeviceRoom, WhatIsMadeAheadIsLeftToTheFrameThatWaitsForOthers) {
  for (const bool maker : {false, true})
    for (const bool returns : {false, true}) {
      WorldConfig w = othersHoldAhead(maker, returns);
      const Result r = run(returns ? longWorld(w) : w);
      ASSERT_TRUE(r.ok) << r.violation.substr(0, 1400);
      expectClosed(r, returns);
      std::set<std::string> ends{"others-hold;"};
      if (returns) ends.insert("none;");
      EXPECT_EQ(r.witness.ends, ends) << maker << returns;
    }
}
// Whoever has room is drawn while a job waits: a later one of its class, a master behind an edit, or one at a time.
WorldConfig besideASleeper(int what) {
  WorldConfig w = othersHold(what == 2 ? Others::Admission : Others::Placement, false);
  w.name = std::string("others/beside/") + (what == 0 ? "later" : what == 1 ? "edit" : what == 2 ? "conservative" : "edit-window");
  if (what == 1) w.jobs[0] = editJob(1, 1, 1, false), w.jobs[0].positions[0].frame.bindCharge = 2;
  if (what == 3) {  // whose second frame is refused too
    w.jobs[0] = editJob(1, 2, 2, false);
    for (PositionPlan& p : w.jobs[0].positions) p.frame.bindCharge = 2;
    w.core.othersForNs = w.core.othersGapNs;  // asked for twice: three times is four million transitions
  }
  if (what == 2) w.jobs[0].spec.streams[0].positions = 1, w.jobs[0].positions.resize(1);
  w.jobs.push_back(job(2, 1));
  if (what == 2) w.core.conservative = true;
  return w;
}
std::optional<std::vector<Action>> drawnBesideASleeper(const WorldConfig& w) {
  const Pick pick = [&](const World& x, const Core& c, const std::vector<Action>& acts) {
    // With a second frame in the window: it is refused first, while the head is still at work.
    const bool first = w.jobs[0].positions.size() > 1 && std::ranges::none_of(c.attemptRecords(), [](const auto& r) {
      return r.second.job == 1 && r.second.pos == 1 && r.second.cause == Cause::BindRefused;
    });
    for (std::size_t i = 0; i < acts.size(); ++i) {
      const Effect* e = acts[i].kind == Action::Kind::Pool ? &x.pool[acts[i].index] : nullptr;
      if (acts[i].kind != Action::Kind::AskAgain && !(first && e && e->att == c.current(1, 0, 0))) return i;
    }
    return acts.size();
  };
  return steer(w, pick, [](const World&, const Core& c) { return c.jobDone(2) && !c.jobDone(1); });
}
TEST(DeviceRoom, OthersMemoryIsWaitedForBehindWhoeverHasRoom) {
  for (int what = 0; what < 4; ++what) {
    const WorldConfig w = besideASleeper(what);
    EXPECT_TRUE(drawnBesideASleeper(w)) << w.name;
    const Result r = run(w);
    ASSERT_TRUE(r.ok) << r.violation.substr(0, 1400);
    expectComplete(r);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"others-hold;none;"}) << w.name;
  }
}
// Two jobs that others leave no room: neither keeps the other from asking, whichever asks while the other's answer is out.
TEST(DeviceRoom, TwoThatWaitForOthersDontStrandEachOther) {
  for (const bool conservative : {false, true})
    for (const bool returns : {false, true}) {
      WorldConfig w = othersHold(Others::Admission, returns);
      w.name = std::string("others/both") + (returns ? "/return" : "/stay") + (conservative ? "/conservative" : "");
      w.jobs[0] = job(1, 1), w.jobs.push_back(job(2, 1));
      for (JobPlan& j : w.jobs) j.positions[0].frame.bytes = 3;
      w.core.conservative = conservative;
      const Result r = run(w);
      ASSERT_TRUE(r.ok) << r.violation.substr(0, 1400);
      expectComplete(r);
      EXPECT_EQ(r.witness.ends.count("others-hold;others-hold;"), 1u) << w.name;
      EXPECT_EQ(r.witness.ends.count("none;none;"), returns ? 1u : 0u) << w.name;
    }
}
TEST(DeviceRoom, SleepsInFront) {
  for (int what = 0; what < 3; ++what) {
    WorldConfig w = besideASleeper(what);
    w.core.mutation = Mutation::SleepsInFront;
    EXPECT_FALSE(drawnBesideASleeper(w)) << w.name;
  }
}

TEST(DeviceRoom, OthersAreForGood) { expectRed(othersHold(Others::Admission, true), Mutation::OthersAreForGood, "progress: "); }
TEST(DeviceRoom, OthersForEver) { expectRed(othersHold(Others::Admission, false), Mutation::OthersForEver, "progress: "); }

TEST(DeviceRoom, PerFrameOnly) { expectOnceMore(siblingPlacement(false), Mutation::PerFrameOnly); }
TEST(DeviceRoom, ReturnOwnFrames) { expectRed(siblingPlacement(true), Mutation::ReturnOwnHoldings, "return: stranded Device ticket"); }

TEST(DeviceRoom, Permanent) {
  const Result r = run(deviceWorld(false));
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"impossible;"});
  EXPECT_EQ(r.witness.colds, 1u);
  EXPECT_GT(r.witness.deviceStanding, 0u);
  EXPECT_GT(r.witness.deviceWhileLone, 0u);
}
TEST(DeviceRoom, PendingFree) {
  const Result r = run(deviceWorld(true));
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  EXPECT_GT(r.witness.deviceWhileFreeing, 0u);
  EXPECT_GT(r.witness.placementRetries, 0u);
  EXPECT_EQ(r.witness.colds, 0u);
}
TEST(DeviceRoom, Draining) {
  WorldConfig w = deviceWorld(true);
  w.name = "device/other-frame-draining";
  w.initialPending = 0;
  w.jobs.push_back(job(2, 1));
  const Result r = run(w);
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
  EXPECT_GT(r.witness.deviceWhileDraining, 0u);
}

// A staged range in the master's hands holds two plus two; when committed, its two staging bytes return
// independently. Until it is committed the edit gate can strand it: only revoking its maker returns it.
WorldConfig stagedDevice(bool edit) {
  WorldConfig w = world(edit ? "device/revoke-unpublished" : "device/lone-non-winner", 8);
  w.pooled = true;
  w.deviceLimit = 6;
  JobPlan m = job(1, 1);
  m.positions[0].ranges = {RangeNeed{11, 2, true, 1}};
  JobPlan p = edit ? editJob(2, 1, 1, true) : job(2, 1);
  p.positions[0].frame.bindCharge = 2;
  w.jobs = {m, p};
  return w;
}
// X has not committed its staged range. When it is revoked, the winner still needs an asynchronous
// free: five extra bytes, one in its frame and two still being freed exceed seven. Check the retry
// answer itself: even a standing Wait must let candidates back under the ordinary cover rules.
TEST(DeviceRoom, DeviceTurnEndsAtRetryAnswer) {
  WorldConfig w = stagedDevice(true);
  w.name = "device/standing-wait-reopens";
  w.deviceLimit = 7;
  w.jobs[1].positions[0].frame.bindCharge = 5;
  w.jobs.push_back(job(3, 1));  // a candidate that has not lost: the revoked one is held until the edit has recorded
  w.jobs[2].late = true;
  w.checkDeviceTurn = true;
  const Pick pick = [](const World& x, const Core&, const std::vector<Action>& acts) {
    if (x.witness().deviceTurns ||
        (!x.witness().lateJobs && std::ranges::any_of(x.pool, [](const Effect& e) { return e.kind == Effect::Kind::Load; })))
      for (std::size_t i = 0; i < acts.size(); ++i)
        if (acts[i].kind == Action::Kind::AddJob) return i;
    for (std::size_t i = 0; i < acts.size(); ++i)
      if (acts[i].kind != Action::Kind::FreeDone && acts[i].kind != Action::Kind::AddJob) return i;
    return acts.size();
  };
  const auto prefix = steer(w, pick, [](const World& x, const Core&) { return x.witness().lateJobs == 2; });
  ASSERT_TRUE(prefix);
  const Result r = run(longWorld(w), *prefix);
  ASSERT_TRUE(r.ok) << r.violation;
  expectClosed(r, true);
  EXPECT_GT(r.witness.reopenedOnWait, 0u);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;none;"});
  if (mutantsRun()) {
    w.core.mutation = Mutation::DeviceTurnUntilService;
    const Result mutant = explore(w, *prefix);
    EXPECT_FALSE(mutant.ok);
    EXPECT_TRUE(mutant.violation.starts_with("device turn:")) << mutant.violation;
    std::printf("[mutant] device-turn-until-service -> %s\n", mutant.violation.substr(0, mutant.violation.find('\n')).c_str());
  }
}
// Boundary of M2 “An instance’s finality” (frame-loop plan, c2d7bdb2d): one Engine
// per Device carries both finality and liveness. An unbounded second owner could keep
// Outstanding nonzero forever; that waits (loud park), never an Impossible. Here one
// revocation suffices despite the churn, and foreign frees buy only one postponement.
WorldConfig foreignStream(bool frees) {
  WorldConfig w = stagedDevice(true);
  w.name = frees ? "device/chained-frees" : "device/chained-makers";
  w.freeStream = frees;
  w.makerStream = !frees;
  return w;
}
TEST(DeviceRoom, ForeignStream) {
  for (bool frees : {true, false}) {
    const Result r = run(foreignStream(frees));
    ASSERT_TRUE(r.ok) << r.violation;
    expectComplete(r);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
    EXPECT_GT(r.witness.deviceRevokedRange, 0u);
    if (frees) EXPECT_GE(r.witness.foreignReturns, 2u);
  }
  // With S4's hold off (holdOff).
  expectRed(foreignStream(true), Mutation::RevokeDespiteFree, "return: a position was revoked");
}
TEST(DeviceRoom, PostponeEveryFree) { expectRed(foreignStream(true), Mutation::PostponeEveryFree, "progress:"); }
TEST(DeviceRoom, PostponeOnMaker) { expectRed(foreignStream(false), Mutation::PostponeOnMaker, "progress:"); }
// A placement waits on the device, and the frame root has no room for what it asks and a neighbour's frame as well.
// Admitted, the neighbour keeps the placement's retry out at the root, is revoked for it, and comes back beside the
// next wait on the device: so again and again.
WorldConfig rootBesideDeviceWait() {
  WorldConfig w = deviceWorld(true);
  w.name = "device/root-beside-wait";
  w.core.frameLimit = 3;
  w.jobs.push_back(job(2, 1));
  return w;
}
TEST(DeviceRoom, RootBesideDeviceWait) {
  const Result r = run(rootBesideDeviceWait());
  ASSERT_TRUE(r.ok) << r.violation.substr(0, 1400);
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
}
TEST(DeviceRoom, CoverSkipsPlacement) {
  expectRed(rootBesideDeviceWait(), Mutation::CoverSkipsPlacement, "return: non-winner admitted into the winner's");
}
WorldConfig besideDerivedWait();
// The same under the master class's child, where the root has room for both.
WorldConfig childBesideDeviceWait() {
  WorldConfig w = rootBesideDeviceWait();
  w.name = "device/child-beside-wait";
  w.core.frameLimit = 6;
  w.core.reserveForm = ReserveForm::Standing;
  w.core.reserveBytes = 3;  // the child holds three
  return w;
}
TEST(DeviceRoom, ChildBesideDeviceWait) {
  const Result r = run(childBesideDeviceWait());
  ASSERT_TRUE(r.ok) << r.violation.substr(0, 1400);
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
}
// What the winner waits to be given (Core::WinnerWait), one term left out at a time.
TEST(DeviceRoom, WaitTerms) {
  expectRed(pinsRevoked(), Mutation::WaitSkipsDevice, "hold");
  expectRed(editStream(), Mutation::WaitSkipsDeviceRetry, "hold");
  expectRed(besideDerivedWait(), Mutation::WaitSkipsProducts, "progress: position 0 of job 3 took more than 6 attempts");
  expectRed(childBesideDeviceWait(), Mutation::WaitSkipsChild, "return: non-winner admitted into the winner's room");
}
// (two-refused-binds no longer shows it: what the winner's placement still asks counts there, so the cover rule keeps the
// loser out by itself.)
TEST(Mutant, WinnerRoomTaken) {
  expectRed(rootBesideDeviceWait(), Mutation::WinnerRoomTaken, "return: non-winner admitted into the winner's room");
}
TEST(DeviceRoom, CoveredNeighbourCanEnter) {
  WorldConfig w = deviceWorld(true);
  w.name = "device/covered-neighbour";
  w.jobs.push_back(job(2, 1));
  const Result r = run(w);
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
  EXPECT_GT(r.witness.admittedBesideDeviceWait, 0u);
}
// S4's hold is off here (holdOff): with it on the loser is not let back at all, and this rule's fault does not show.
TEST(DeviceRoom, ReturnOnEmission) {
  WorldConfig w = deviceWorld(true);
  w.name = "device/return-on-emission";
  w.initialPending = 0;
  w.jobs.push_back(job(2, 1));
  expectRed(w, Mutation::ReturnOnEmission, "progress: position 0");
}
// The hold is off here too, for the same reason.
TEST(DeviceRoom, DeviceTurnEndsAtRoom) {
  expectRed(stagedDevice(true), Mutation::DeviceTurnEndsAtRoom, "progress: position 0");
}
TEST(DeviceRoom, Revocable) {
  const Result r = run(stagedDevice(true));
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
  EXPECT_GT(r.witness.deviceRevokedRange, 0u);
}
TEST(DeviceRoom, NonWinner) {
  const Result r = run(stagedDevice(false));
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
  EXPECT_GT(r.witness.deviceNonWinner, 0u);
  EXPECT_GT(r.witness.deviceWhileLone, 0u);
}

// X publishes its range before Y arrives, and Y's frame does not fit beside it. X ending does not free the range: the
// loop evicts it for Y once nobody holds it.
TEST(DeviceRoom, PublishedByOtherJob) {
  WorldConfig w = deviceWorld(false);
  w.name = "device/published-by-other-job";
  w.jobs[0].positions[0].frame.bindCharge = 0;
  auto y = editJob(2, 1, 1, true);
  y.positions[0].frame.bindCharge = 2;
  w.jobs.push_back(y);
  const Pick pick = [](const World&, const Core&, const std::vector<Action>& acts) {
    for (std::size_t i = 0; i < acts.size(); ++i)
      if (acts[i].kind != Action::Kind::AddJob) return i;
    return acts.size();
  };
  const auto prefix = steer(w, pick, [](const World& x, const Core&) {
    return x.ranges.count(11) && x.ranges.at(11).published;
  });
  ASSERT_TRUE(prefix);
  const Result r = run(w, *prefix);
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
}

// The resolver runs under the lock per key, not for the entire graph. Both
// workers can acquire one product before either asks for its second.
WorldConfig splitProducts(bool alone) {
  WorldConfig w = world(alone ? "product/own-too-large" : "product/split-claims", 8);
  w.pooled = true;
  w.splitProducts = true;
  w.derivedLimit = alone ? 1 : 2;
  w.productBytes = 1;
  w.impossibleAllowed = alone;
  JobPlan j = job(1, alone ? 1 : 2);
  Key key = kK;
  for (auto& p : j.positions)
    for (int i = 0; i < 2; ++i) {
      w.products[key] = UnitPlan{};
      p.reads.push_back(key++);
    }
  w.jobs = {j};
  return w;
}

// The derived root fits exactly, but making the second product is
// refused on the Device. The first charge cannot come back independently.
WorldConfig productDevice(bool returns) {
  auto w = splitProducts(true);
  w.name = returns ? "product/device-return" : "product/device-impossible";
  w.derivedLimit = 2;
  w.deviceLimit = returns ? 5 : 1;  // two products and a frame for each unit, or one product
  w.initialPending = returns ? 4 : 0;
  w.impossibleAllowed = !returns;
  return w;
}

TEST(DeviceRoom, ProductCreation) {
  const auto r = run(productDevice(false));
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"impossible;"});
  EXPECT_EQ(r.witness.colds, 1u);
  EXPECT_GE(r.witness.productWaits, 2u);
}
// The device refuses the edit's product beside the master's admitted frame, which the edit's gate keeps from its submission:
// only revoking it returns its bytes.
WorldConfig creationBesideFrame() {
  WorldConfig w = world("product/revoke-frame", 8);
  w.pooled = true;
  w.deviceLimit = 5;
  w.productBytes = 3;
  JobPlan e = editJob(2, 1, 1, true);
  e.positions[0].reads = {kK};
  w.products[kK] = UnitPlan{};
  w.jobs = {job(1, 1, 3), e};
  return w;
}
TEST(DeviceRoom, CreationBesideFrame) {
  const auto r = run(creationBesideFrame());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
  EXPECT_GT(r.witness.productWaits, 0u);
}
// The owner's judgement is a failed job's text, which the digest leaves out: it is judged in the step that fails the job.
TEST(DeviceRoom, CreationUnreported) {
  expectRed(productDevice(false), Mutation::CreationUnreported, "device finality: missing device report");
}
TEST(DeviceRoom, ProductCreationReturn) {
  const auto r = run(productDevice(true));
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  EXPECT_EQ(r.witness.colds, 0u);
  EXPECT_GT(r.witness.productWaits, 0u);
}
TEST(DeviceRoom, ProductCreationResident) {
  auto w = productDevice(false);
  w.name = "product/device-resident";
  w.jobs.front().positions.front().reads.resize(1);
  w.jobs.front().positions.front().ranges = {RangeNeed{11, 1}};
  const auto r = run(w);
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"impossible;"});
  expectRed(w, Mutation::NoProductDetach, "no leak: a room waiter");
  expectRed(w, Mutation::DetachLiveProduct, "return: stranded wait");
  expectRed(w, Mutation::RawProductCallback, "lifetime: use-after-free");
}
TEST(DeviceRoom, ProductCreationArm) {
  expectRed(productDevice(false), Mutation::ProductDeviceAsRoot, "return: wrong product ticket arm");
}

TEST(DeviceRoom, SplitProducts) {
  WorldConfig w = splitProducts(false);
  // Run both workers to the end of their first instantiation before the
  // scheduler sees either answer, then explore all orders from there.
  const auto prefix = steer(w, [](const World& x, const Core&, const std::vector<Action>& acts) {
    for (std::size_t i = 0; i < acts.size(); ++i)
      if (acts[i].kind == Action::Kind::Pool && (x.pool.size() == 2 || !x.productWaiters.empty())) return i;
    return std::size_t(0);
  }, [](const World& x, const Core&) { return x.productWaiters.size() == 2 && x.products.size() == 2; });
  ASSERT_TRUE(prefix);
  const Result r = run(w, *prefix);
  ASSERT_TRUE(r.ok) << r.violation.substr(0, 1300);
  expectComplete(r);
  EXPECT_GT(r.witness.revocations, 0u);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  if (mutantsRun()) {
    for (Mutation m : {Mutation::KeepPartialClaims, Mutation::WaitSkipsProducts}) {
      w.core.mutation = m;
      const Result fault = explore(w, *prefix);
      const std::string first = fault.violation.substr(0, fault.violation.find('\n'));
      std::printf("[mutant] %s -> %s\n", name(m), first.c_str());
      EXPECT_TRUE(first.starts_with(m == Mutation::KeepPartialClaims ? "return: stranded product ticket" :
                                    "progress: position 1 of job 1 took more than 6 attempts")) << first;
    }
  }
}
TEST(DeviceRoom, OwnProductsTooLarge) {
  const Result r = run(splitProducts(true));
  ASSERT_TRUE(r.ok) << r.violation.substr(0, 1300);
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"impossible;"});
}

// Only one generation fits. In the overlapping case a reader can still pin K when L first waits.
WorldConfig derivedPressure(bool overlap) {
  WorldConfig w = world(overlap ? "product/reader-retires" : "product/store-only", 8);
  w.pooled = true;
  w.derivedLimit = w.productBytes = 1;
  JobPlan j = job(1, overlap ? 3 : 2, 1, 0, overlap ? 2 : 1);
  for (auto& p : j.positions) p.reads = {kK};
  j.positions.back().reads = {kK + 1};
  w.products[kK] = w.products[kK + 1] = UnitPlan{};
  w.jobs = {j};
  return w;
}

TEST(DeviceRoom, DerivedPressure) {
  for (bool overlap : {false, true}) {
    const Result r = run(derivedPressure(overlap));
    ASSERT_TRUE(r.ok) << r.violation;
    expectComplete(r);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
    EXPECT_GT(r.witness.productWaits, 0u);
    EXPECT_GT(r.witness.productEvictions, 0u);
    if (overlap) EXPECT_GT(r.witness.pinnedDuringPressure, 0u);
  }
}
// The winner's creation waits at the derived budget while a submitted reader pins what fills it. A neighbour's product
// that fits beside the reader alone would take the room the winner waits for. From the reader's submission on (a walk).
WorldConfig besideDerivedWait() {
  WorldConfig w = world("product/beside-derived-wait", 16);
  w.pooled = true;
  w.derivedLimit = 2;
  w.productBytes = 1;
  w.productSizes[kK + 1] = 2;
  w.jobs = {job(1, 1), editJob(2, 1, 1, true), editJob(3, 1, 1, true)};
  for (int i : {0, 1, 2}) {
    w.jobs[i].positions[0].reads = {kK + i};
    w.products[kK + i] = UnitPlan{};
  }
  return w;
}
TEST(DeviceRoom, BesideDerivedWait) {
  const WorldConfig w = besideDerivedWait();
  const auto prefix = steer(w, [](const World&, const Core&, const std::vector<Action>&) { return std::size_t(0); },
                            [](const World& x, const Core&) { return !x.subs.empty(); });
  ASSERT_TRUE(prefix);
  const Result r = run(w, *prefix);
  ASSERT_TRUE(r.ok) << r.violation.substr(0, 1400);
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;none;"});
}
// What the winner has by leading goes with the lead: an edit may arrive at any step, inside the winner's turn among
// them, for each kind of turn (a placement's, an admission's, a creation's at the device, a creation's at the derived
// budget). A master whose turn stayed with it would be judged against its own turn at its ticket's next call.
WorldConfig editInPlacementTurn() {
  WorldConfig w = deviceWorld(true);
  w.name = "lead/edit-in-placement-turn";
  // The displaced position is let back at each return, and refused again while the edit's returned chunk stands idle on
  // the device. How often is not this bound's to say (the hash leaves it out, so runs that meet are one): the space
  // closes without a cycle.
  w.attemptBound = 40;
  w.jobs.push_back(editJob(2, 1, 1, true));
  return w;
}
WorldConfig editInAdmission() {
  WorldConfig w = deviceAdmit("", 3);
  w.name = "lead/edit-in-admission";
  w.initialPending = 2;  // comes back during the turn, before it or after it
  w.jobs = {job(1, 1, 2), editJob(2, 1, 1, true)};
  return w;
}
WorldConfig editInDeviceCreation() {
  WorldConfig w = productDevice(true);
  w.name = "lead/edit-in-device-creation";
  w.jobs.push_back(editJob(2, 1, 1, true));
  return w;
}
WorldConfig editInCreation() {
  WorldConfig w = besideDerivedWait();
  w.name = "lead/edit-in-creation";
  JobPlan waits = job(2, 1);
  waits.positions[0].reads = {kK + 1};
  w.jobs[1] = waits;
  return w;
}
// The walk to the refused creation, no edit arrived yet: the turn begins at its ticket's call.
std::optional<std::vector<Action>> toTheRefusedCreation(const WorldConfig& w) {
  return steer(w, [](const World&, const Core&, const std::vector<Action>& acts) {
    return std::size_t(std::ranges::find_if(acts, [](const Action& a) { return a.kind != Action::Kind::AddJob && a.kind != Action::Kind::Learn; }) - acts.begin());
  }, [](const World& x, const Core&) { return !x.productWaiters.empty(); });
}
TEST(Lead, EditInATurn) {
  struct Case {
    WorldConfig world;
    std::uint64_t Witness::*passed;
    const char* ends;
    bool walk = false, closesOnlyLong = false;
  };
  for (const Case& c : {Case{editInPlacementTurn(), &Witness::leadPassedInPlacement, "none;none;", false, true},
                        Case{editInAdmission(), &Witness::leadPassedInAdmission, "none;none;"},
                        Case{editInDeviceCreation(), &Witness::leadPassedInDeviceCreation, "none;none;"},
                        Case{editInCreation(), &Witness::leadPassedInCreation, "none;none;none;", true}}) {
    const auto prefix = c.walk ? toTheRefusedCreation(c.world) : std::optional(std::vector<Action>{});
    ASSERT_TRUE(prefix) << c.world.name;
    WorldConfig world = c.world;
    const Result r = run(c.closesOnlyLong ? longWorld(world) : world, *prefix);
    ASSERT_TRUE(r.ok) << r.violation.substr(0, 1400);
    expectClosed(r, c.closesOnlyLong);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{c.ends});
    EXPECT_GT(r.witness.*c.passed, 0u) << c.world.name << ": no edit arrived inside the turn";
  }
}
TEST(Lead, TurnOutlivesWinner) {
  expectRed(editInPlacementTurn(), Mutation::DeviceTurnOutlivesWinner, "lead: the device's turn");
  expectRed(editInAdmission(), Mutation::DeviceTurnOutlivesWinner, "lead: the device's turn");
  expectRed(editInDeviceCreation(), Mutation::ProductTurnOutlivesWinner, "lead: the products' turn");
  expectRed(editInCreation(), Mutation::ProductTurnOutlivesWinner, "lead: the products' turn");
}
TEST(DeviceRoom, DerivedTicketNoTurn) {
  expectRed(besideDerivedWait(), Mutation::DerivedTicketNoTurn, "return: non-winner's product walk started");
}
TEST(DeviceRoom, WalkBesideDerivedWait) {
  expectRed(besideDerivedWait(), Mutation::WalkBesideDerivedWait, "return: non-winner's product walk started");
}
// The winner's walk is refused at the derived budget and then superseded: what it read goes with the later position that
// made it, revoked for the room. The walk it starts instead asks for the same room, and no neighbour's starts beside it.
// From the later position's walk having come first, the earlier one refused and the head submitted.
WorldConfig supersededWalk() {
  WorldConfig w = world("product/superseded-walk", 16);
  w.saysWants = false;  // a later frame claims first, as one does whose earlier frames were lost
  w.pooled = true;
  w.derivedLimit = 3;
  w.productBytes = 1;
  w.productSizes[kK] = 2;
  w.jobs = {job(1, 3, 1, 0, 3)};
  for (Key k : {kK, kK + 1, kK + 2}) w.products[k] = UnitPlan{};
  w.jobs[0].positions[0].reads = {kK};
  w.jobs[0].positions[1].reads = {kK + 1, kK + 2};
  w.jobs[0].positions[2].reads = {kK + 1};
  return w;
}
std::optional<std::vector<Action>> toTheSupersededWalk() {
  return steer(supersededWalk(), [](const World& x, const Core& c, const std::vector<Action>& acts) {
    for (std::size_t i = 0; i < acts.size(); ++i)  // the second position's walk waits for the third's
      if (acts[i].kind != Action::Kind::Pool || x.pool[acts[i].index].kind != Effect::Kind::Instantiate ||
          x.pool[acts[i].index].att != 2 || c.phase(3) > Phase::Instantiating) return i;
    return acts.size();
  }, [](const World& x, const Core& c) { return !x.productWaiters.empty() && c.phase(1) == Phase::Submitted; });
}
TEST(DeviceRoom, SupersededWalk) {
  const WorldConfig w = supersededWalk();
  const auto prefix = toTheSupersededWalk();
  ASSERT_TRUE(prefix);
  const Result r = run(w, *prefix);
  ASSERT_TRUE(r.ok) << r.violation.substr(0, 1400);
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  expectHeldRed(w, prefix, Mutation::SupersededLosesTurn, "return: non-winner's product walk started");
}

// A larger size is learned while a producer waits for the room of its next product: the first, made at the old size, is
// left for a new generation, and its room is back before the new one is asked for (the store holds the new sizes and
// nothing more). `reader`: another position reads the first product, holds it, and has to let it go.
WorldConfig resized(bool reader) {
  WorldConfig w = world(reader ? "layout/reader" : "layout/own", 16);
  w.pooled = true;
  w.derivedLimit = 3;
  w.productBytes = 1;
  w.productSizes[kK] = 2;          // an earlier frame's, which leaves room for one product of the next
  w.learnedSizes[kK + 1] = 2;
  w.jobs = {job(1, reader ? 3 : 2, 1, 0, reader ? 3 : 2)};
  for (Key k : {kK, kK + 1, kK + 2}) w.products[k] = UnitPlan{};
  w.jobs[0].positions[0].reads = {kK};
  w.jobs[0].positions[1].reads = {kK + 1, kK + 2};
  if (reader) w.jobs[0].positions[2].reads = {kK + 1};
  return w;
}
TEST(Layout, Resized) {
  for (const bool reader : {false, true}) {
    const WorldConfig w = resized(reader);
    // The reader's from the refused creation, the size not learned yet.
    const auto prefix = reader ? toTheRefusedCreation(w) : std::optional(std::vector<Action>{});
    ASSERT_TRUE(prefix);
    const Result r = run(w, *prefix);
    ASSERT_TRUE(r.ok) << r.violation.substr(0, 1400);
    expectComplete(r);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
    EXPECT_GT(r.witness.generationsResized, 0u);
  }
}
// The size of the walk's second product is learned while the walk stands between the two: it goes on at the sizes it
// began with.
TEST(Layout, LearnedInsideAWalk) {
  WorldConfig w = resized(false);
  w.name = "layout/inside-a-walk";
  w.splitProducts = true;
  w.learnedSizes = {{kK + 2, 2}};
  const Result r = run(w);
  ASSERT_TRUE(r.ok) << r.violation.substr(0, 1400);
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
}
// The generation left was the device's memory too, and its return calls whoever waits on the device.
TEST(Layout, LeftBesideADeviceWait) {
  WorldConfig w = deviceAdmit("left-product", 6);
  w.name = "layout/beside-device-wait";
  w.initialPending = 1;
  w.learnedSizes[kK + 1] = 2;
  w.jobs = {job(1, 2, 4)};
  w.jobs[0].positions[0].frame.bindCharge = 2;  // its placement waits; the second product's creation is refused too
  for (Key k : {kK + 1, kK + 2}) w.products[k] = UnitPlan{};
  w.jobs[0].positions[1].reads = {kK + 1, kK + 2};
  w.jobs[0].positions[1].frame.bytes = 1;
  const Result r = run(w);
  ASSERT_TRUE(r.ok) << r.violation.substr(0, 1400);
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  EXPECT_GT(r.witness.leftBesideDeviceWait, 0u);
}
// The store holds just what a frame's products need, and one is asked for with room to spare until its position's last
// ask: the refusal of that is no verdict on the frame. `beside`: it waits beside the frame's other product, which no
// return can change; else it is alone larger than the store, and refused for good. Another job reads it too, so the two
// sizes meet at one claim.
WorldConfig spared(bool beside) {
  WorldConfig w = world(beside ? "layout/spare-beside" : "layout/spare-alone", 16);
  w.pooled = true;
  w.productBytes = 1;
  w.derivedLimit = beside ? 2 : 1;
  w.jobs = {job(1, 1), job(2, 1)};
  const Key spared = beside ? kK + 1 : kK;
  if (beside) w.jobs[0].positions[0].reads = {kK}, w.products[kK] = UnitPlan{};
  w.products[spared] = UnitPlan{};
  for (JobPlan& j : w.jobs) j.positions[0].reads.push_back(spared);
  w.spareSizes[spared] = 2;
  return w;
}
TEST(Layout, SpareRefused) {
  for (const bool beside : {false, true}) {
    const Result r = run(spared(beside));
    ASSERT_TRUE(r.ok) << r.violation.substr(0, 1400);
    expectComplete(r);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
    EXPECT_GT(r.witness.lastAsks, 0u);
  }
}
TEST(Layout, SpareEndsJob) {
  expectRed(spared(false), Mutation::SpareEndsJob, "progress: a job failed by");
  expectRed(spared(true), Mutation::SpareEndsJob, "progress: a job failed as impossible");
}
// With both products read by both jobs (a world too large to close), the job behind can hold what the winner waits for;
// the winner takes it over, and its walk starts again.
TEST(Layout, WaitSkipsRestart) {
  WorldConfig w = spared(true);
  w.jobs[1].positions[0].reads = w.jobs[0].positions[0].reads;
  expectRed(w, Mutation::WaitSkipsRestart, "return: non-winner's product walk started");
}
TEST(Layout, EndsJob) {
  expectRed(resized(false), Mutation::LayoutEndsJob, "progress: a job failed");
  expectRed(resized(true), Mutation::LayoutEndsJob, "progress: a job failed");
}

// The later worker has resolved K but not its next key. The head takes
// K over, making the first generation obsolete, while the old lease is out.
TEST(DeviceRoom, ResolvingLease) {
  WorldConfig w = splitProducts(false);
  w.saysWants = false;  // a later frame claims first, as one does whose earlier frames were lost
  w.name = "product/resolving-lease";
  w.derivedLimit = 2;
  w.jobs[0].positions[1].reads = {kK, kK + 2};
  const auto prefix = steer(w, [](const World& x, const Core&, const std::vector<Action>& acts) {
    for (std::size_t i = 0; i < acts.size(); ++i)
      if (acts[i].kind == Action::Kind::Pool && x.pool.size() == 2) {
        const auto& e = x.pool[acts[i].index];
        if (e.pos == (x.resolving.empty() ? 1u : 0u)) return i;
      }
    return std::size_t(0);
  }, [](const World& x, const Core&) { return x.resolving.size() == 2 && x.products.size() == 2; });
  ASSERT_TRUE(prefix);
  const auto r = run(w, *prefix);
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  if (mutantsRun()) {
    for (Mutation m : {Mutation::DestroyResolving, Mutation::UnpinResolving, Mutation::BlockedResolver}) {
      w.core.mutation = m;
      const auto fault = explore(w, *prefix);
      const std::string first = fault.violation.substr(0, fault.violation.find('\n'));
      std::printf("[mutant] %s -> %s\n", name(m), first.c_str());
      EXPECT_TRUE(first.starts_with(m == Mutation::DestroyResolving ? "lease:" :
                                    m == Mutation::BlockedResolver ? "return: stranded" : "product: pressure evicted")) << first;
    }
  }
}

// A later eligible producer cannot relinquish its pinned output through its
// stream Commit when the preceding head needs that very memory to record.
TEST(DeviceRoom, CommitBehindWinner) {
  WorldConfig w = derivedPressure(false);
  w.name = "product/commit-behind-winner";
  w.jobs[0].spec.window = 2;
  const auto prefix = steer(w, [](const World& x, const Core& c, const std::vector<Action>& acts) {
    for (std::size_t i = 0; i < acts.size(); ++i) {
      const auto& a = acts[i];
      if (a.kind != Action::Kind::Pool || x.pool[a.index].att != c.winnerAttempt()) return i;
    }
    return acts.size();
  }, [](const World&, const Core& c) { return c.phase(c.current(1, 0, 1)) == Phase::Eligible; });
  ASSERT_TRUE(prefix);
  const auto r = run(w, *prefix);
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  if (mutantsRun()) {
    w.core.mutation = Mutation::PinUntilCommit;
    const auto fault = explore(w, *prefix);
    EXPECT_TRUE(fault.violation.starts_with("return: stranded product ticket")) << fault.violation;
  }
}
void checkProductFix(WorldConfig w, const std::vector<Action>& prefix, Mutation mutation, std::string_view check) {
  if (!mutantsRun()) return;
  w.core.mutation = mutation;
  const auto fault = explore(w, prefix);
  const std::string first = fault.violation.substr(0, fault.violation.find('\n'));
  std::printf("[mutant] %s -> %s\n", name(mutation), first.c_str());
  EXPECT_TRUE(first.starts_with(check)) << first;
}

// The master's FIRST claim is refused behind memory that is not the loop's.
// The edit takes the unmade generation after the master's Wait has been
// consumed. No first product can be dropped to wake the stale ticket.
TEST(DeviceRoom, TakenParkedProduct) {
  auto w = productDevice(false);
  w.name = "product/parked-product";
  w.jobs.front().positions.front().reads.resize(1);
  w.foreignBytes += 1;
  w.jobs.push_back(editJob(2, 1, 1, true));
  w.jobs.back().positions.front().reads = {kK};
  const auto prefix = steer(w, [](const World& x, const Core&, const std::vector<Action>& acts) {
    // Queue the edit before the master posts its refusal. Its worker
    // runs second, so the master is parked before the takeover.
    if (!x.pool.empty() && x.pool.front().kind == Effect::Kind::Instantiate)
      for (std::size_t i = 0; i < acts.size(); ++i)
        if (acts[i].kind == Action::Kind::AddJob) return i;
    return std::size_t(0);
  }, [](const World& x, const Core& c) {
    return counters(c).takeovers && !x.deviceProducts.empty();
  });
  ASSERT_TRUE(prefix);
  const auto r = run(w, *prefix);
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"impossible;impossible;"});
  checkProductFix(w, *prefix, Mutation::KeepParkedProduct, "return: stranded product ticket");
}

// Y and Z need not coexist: after the head takes X over, the later
// position reads X and the walk never descends to its input Z.
TEST(DeviceRoom, SupersededResolution) {
  WorldConfig w = derivedPressure(false);
  w.saysWants = false;  // a later frame claims first, as one does whose earlier frames were lost
  w.name = "product/superseded-resolution";
  // If X is spontaneously evicted before re-resolution, a genuinely
  // fresh X+Y+Z no longer fits. The superseded walk never decides either end.
  w.impossibleAllowed = true;
  w.derivedLimit = 2;
  w.jobs[0].spec.window = 2;
  w.jobs[0].positions[1].reads = {kK, kK + 1};
  w.productInputs[kK] = {kK + 2};
  w.products[kK + 2] = UnitPlan{};
  const auto prefix = steer(w, [](const World& x, const Core&, const std::vector<Action>& acts) {
    for (std::size_t i = 0; i < acts.size(); ++i) {
      if (acts[i].kind != Action::Kind::Pool) continue;
      const auto& e = x.pool[acts[i].index];
      if (e.pos == 1 || !x.productWaiters.empty()) return i;
    }
    return std::size_t(0);
  }, [](const World& x, const Core& c) {
    return x.events.size() == 2 && x.events.front().answer == Answer::Wait &&
           x.events.front().productHeld == 2 && counters(c).takeovers > 0;
  });
  ASSERT_TRUE(prefix);
  const auto r = run(w, *prefix);
  ASSERT_TRUE(r.ok) << r.violation.substr(0, 1400);
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, (std::set<std::string>{"none;", "impossible;"}));
  checkProductFix(w, *prefix, Mutation::SupersededVerdict, "return: false product finality: superseded");
}

// The edit arrives after the master's final record was issued but before
// it answered. No submit is allowed to carry the master past this wait.
TEST(DeviceRoom, GatedProduct) {
  WorldConfig w = world("product/gated-master", 8);
  w.pooled = true;
  w.derivedLimit = w.productBytes = 1;
  w.jobs = {job(1, 1), editJob(2, 1, 1, true)};
  for (int i : {0, 1}) {
    w.jobs[i].positions[0].reads = {kK + i};
    w.products[kK + i] = UnitPlan{};
  }
  const auto prefix = steer(w, [](const World& x, const Core&, const std::vector<Action>& acts) {
    if (!x.pool.empty() && x.pool.front().kind == Effect::Kind::Record && x.pool.front().unit == 1)
      for (std::size_t i = 0; i < acts.size(); ++i)
        if (acts[i].kind == Action::Kind::AddJob) return i;
    return std::size_t(0);
  }, [](const World&, const Core& c) {
    return c.phase(c.current(1, 0, 0)) == Phase::Recorded && c.current(2, 0, 0) != 0;
  });
  ASSERT_TRUE(prefix);
  const auto r = run(w, *prefix);
  ASSERT_TRUE(r.ok) << r.violation.substr(0, 1400);
  expectComplete(r);
  EXPECT_GT(r.witness.revocations, 0u);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;none;"});
  checkProductFix(w, *prefix, Mutation::RevokeResolversOnly, "return: stranded product");
}

// The first position leaves a 256-byte store entry. A and B then fit
// exactly after eviction. The resolver still visits C after B's Keep.
WorldConfig continuationAfterKeep() {
  WorldConfig w = derivedPressure(false);
  w.name = "product/continue-after-keep";
  w.derivedLimit = 1024;
  w.productBytes = 256;
  w.productSizes[kK + 2] = 768;
  w.jobs[0].positions[1].reads = {kK + 1, kK + 2, kK + 3};
  w.products[kK + 2] = w.products[kK + 3] = UnitPlan{};
  w.impossibleAllowed = true;
  return w;
}
TEST(DeviceRoom, ContinuationAfterKeep) {
  const auto r = run(continuationAfterKeep());
  ASSERT_TRUE(r.ok) << r.violation.substr(0, 1400);
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"impossible;"});
  EXPECT_GT(r.witness.productEvictions, 0u);
  checkProductFix(continuationAfterKeep(), {}, Mutation::AcquireAfterWait, "return: stranded product");
}

TEST(DeviceRoom, WorkerReturn) {
  auto w = derivedPressure(false);
  w.name = "product/worker-return";
  w.delayWorkerReturn = true;
  const auto r = run(w);
  ASSERT_TRUE(r.ok) << r.violation.substr(0, 1400);
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  checkProductFix(w, {}, Mutation::HandlesAfterPost, "return: stranded product");
}

TEST(DeviceRoom, KeepOldRead) {
  WorldConfig w = derivedPressure(true);
  w.saysWants = false;  // a later frame claims first, as one does whose earlier frames were lost
  expectRed(w, Mutation::KeepOldRead, "return: stranded product ticket");
}
TEST(DeviceRoom, OvertakeAdmission) {
  expectRed(replayOrder(), Mutation::OvertakeAdmission, "return: non-winner admitted into the winner's room");
}
TEST(DeviceRoom, EqualProductFinal) {
  expectRed(derivedPressure(false), Mutation::EqualProductFinal, "return: false product finality");
}
TEST(DeviceRoom, ReplayWarmAgain) {
  expectRed(siblingPlacement(false), Mutation::ReplayWarmAgain, "return: stranded frame ticket");
}
TEST(DeviceRoom, ClaimExactReplay) {
  expectRed(siblingPlacement(false), Mutation::ClaimExactReplay, "return: false frame finality");
}
TEST(DeviceRoom, PinUntilCommit) {
  expectRed(derivedPressure(true), Mutation::PinUntilCommit, "return: stranded product ticket");
}
TEST(DeviceRoom, PlacementEvictionOnly) {
  expectRed(derivedPressure(false), Mutation::PlacementEvictionOnly, "return: stranded product ticket");
}

// The first position produces and reads K. Its instance then dies; only the store pins the trusted
// generation. The next position needs the same two bytes for a new chunk.
WorldConfig evictProduct() {
  WorldConfig w = world("device/evict-product", 8);
  w.pooled = true;
  w.deviceLimit = 4;
  w.productBytes = 2;
  JobPlan j = job(1, 2, 1, 0, 1);
  j.positions[0].reads = {kK};
  j.positions[1].frame.bindCharge = 2;
  w.products[kK] = UnitPlan{};
  w.jobs = {j};
  return w;
}
TEST(DeviceRoom, EvictableProducts) {
  const Result r = run(evictProduct());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.productEvictions, 0u);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
}

// Cancel the warm head. Let the later position finish producing K while the cold
// head is ready to record. Its mark callback posts just ahead of Reclaimed.
WorldConfig staleProduct() {
  WorldConfig w = world("device/stale-product", 8);
  w.pooled = true;
  w.cancels = 1;
  w.delayTrust = true;
  w.deviceLimit = 5;
  w.productBytes = 2;
  JobPlan j = job(1, 2);
  j.positions[0].frame.bindCharge = 3;
  j.positions[1].reads = {kK};
  w.products[kK] = UnitPlan{};
  w.jobs = {j};
  return w;
}
TEST(DeviceRoom, StaleProduct) {
  WorldConfig w = staleProduct();
  const Pick pick = [](const World& x, const Core& c, const std::vector<Action>& acts) {
    for (std::size_t i = 0; i < acts.size(); ++i)
      if (acts[i].kind == Action::Kind::CancelAttempt && acts[i].index == c.winnerAttempt()) return i;
    for (std::size_t i = 0; i < acts.size(); ++i) {
      const Action& a = acts[i];
      if (a.kind == Action::Kind::Pool && x.pool[a.index].kind == Effect::Kind::Record &&
          x.pool[a.index].att == c.winnerAttempt() && x.markTrusts.empty()) continue;
      return i;
    }
    return acts.size();
  };
  const auto prefix = steer(w, pick, [](const World& x, const Core&) { return x.witness().lateTrust > 0; });
  ASSERT_TRUE(prefix);
  const Result r = run(w, *prefix);
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.productEvictions, 0u);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  if (mutantsRun()) {
    for (Mutation m : {Mutation::StaleProductSample, Mutation::SkipReturnsEpoch}) {
      w.core.mutation = m;
      const Result fault = explore(w, *prefix);
      const std::string first = fault.violation.substr(0, fault.violation.find('\n'));
      std::printf("[mutant] %s -> %s\n", name(m), first.c_str());
      EXPECT_TRUE(first.starts_with("return: false Device judgement")) << first;
    }
  }
}

// The head's placement waits on the device. The position behind it, let in between two of the head's asks, takes that room
// with its first unit and is unwound at its second, for holding memory behind a refused bind. It lost to the head as a
// revoked position does, and waits the head's round out. Started again at once it was back before every ask, for ever;
// its product's generation grew with each attempt, so no state repeated and the run went on to the depth bound.
WorldConfig parkedLoser() {
  WorldConfig w = staleProduct();
  w.name = "device/parked-loser";
  w.cancels = 0;
  w.delayTrust = false;
  return w;
}
TEST(DeviceRoom, ParkedLoserWaits) {
  const Result r = run(parkedLoser());
  ASSERT_TRUE(r.ok) << r.violation.substr(0, 1400);
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  EXPECT_GT(r.witness.heldParked, 0u);
}
TEST(DeviceRoom, ParkedReturnsEarly) { expectRed(parkedLoser(), Mutation::ParkedReturnsEarly, "hold: "); }

// ---- The resident store (NX9) --------------------------------------------------------------------------------------

using Sets = std::vector<std::vector<RangeNeed>>;
JobPlan needs(JobPlan j, const Sets& sets) {
  for (std::size_t p = 0; p < sets.size(); ++p) j.positions[p].ranges = sets[p];
  return j;
}
constexpr RangeNeed kA{1, 2}, kB{2, 2}, kC{3, 2};
WorldConfig resident(const std::string& name, std::uint64_t limit) {
  WorldConfig w = world("resident/" + name, 4);
  w.core.residentLimit = limit;
  return w;
}
// Two sets that do not fit together, turn about in one window. Each comes back as often as it is needed again, and none
// goes before a frame has read it.
WorldConfig setsAlternate() {
  WorldConfig w = resident("alternate", 3);
  w.jobs = {needs(job(1, 4), {{kA}, {kB}, {kA}, {kB}})};
  w.loadsAtMost = 4;
  w.noWaste = true;
  return w;
}
// ... in a window of three, where the last position's would fit beside the first's: the room it takes is not the second's.
WorldConfig setsAhead() {
  WorldConfig w = resident("ahead", 5);
  w.jobs = {needs(job(1, 3, 1, 0, 3), {{kA}, {RangeNeed{2, 4}}, {RangeNeed{3, 1}}})};
  return w;
}
// The second position is described at any point: what the later ones take is neither the room its set turns out to need
// nor a set it reads.
WorldConfig setsUndescribed(bool room) {
  WorldConfig w = resident(room ? "undescribed/room" : "undescribed/full", room ? 4 : 2);
  w.jobs = {needs(job(1, 3, 1, 0, 3), room ? Sets{{kA}, {kB}, {kC}} : Sets{{kA}, {kA}, {kB}})};
  w.jobs[0].positions[1].describedLate = true;
  w.loadsAtMost = room ? 3 : 2;
  w.noWaste = true;
  return w;
}
// Two sets with a range in common: only the other goes.
WorldConfig setsShare() {
  WorldConfig w = resident("shared", 4);
  w.jobs = {needs(job(1, 3), {{kA, kB}, {kB, kC}, {kA, kB}})};
  w.loadsAtMost = 4;
  return w;
}
// An edit comes at any point of a master whose sets take all the room: loading, recorded behind the gate, on the device.
WorldConfig editTakesRoom(bool staged) {
  WorldConfig w = resident(staged ? "edit/staged" : "edit", staged ? 4 : 3);
  JobPlan m = needs(job(1, 1), {{RangeNeed{1, 2, staged, 1}}});
  w.jobs = {m, needs(editJob(2, 1, 1, true), {{RangeNeed{2, 2, staged, 1}}})};
  return w;
}
// One job's loader fails on a range that another's waits for: only the first ends, and the other loads it itself.
WorldConfig loaderFails() {
  WorldConfig w = resident("loader-fails", 8);
  w.jobs = {needs(job(1, 1), {{kA, kB}}), needs(job(2, 1), {{kB}})};
  w.badWriter = 1;
  w.badRange = 2;
  return w;
}
// A cancel of an attempt, a cancel of the other job and a revocation, at any point of the loads.
WorldConfig endsInLoad(const std::string& how) {
  WorldConfig w = resident("ends/" + how, 3);
  w.core.loadBytes = 1;
  w.jobs = {needs(job(1, 2), {{RangeNeed{1, 1}, RangeNeed{2, 1}}, {kC}})};
  w.cancels = how == "cancel";
  w.revokes = how == "revoke";
  if (how == "job") {
    w.jobs.push_back(needs(job(2, 1), {{kC}}));
    w.jobCancels = 1;
    w.cancelOnly = 1;
  }
  return w;
}
// A staged copy whose submission fails, with two jobs that read it, and one that comes later and needs it again.
WorldConfig copyFails(Settlement s, bool late) {
  WorldConfig w = resident(std::string("copy-fails") + (s == Settlement::Final ? "/final" : "/interim") + (late ? "/again" : ""), 8);
  w.core.settlement = s;
  const RangeNeed copied{1, 2, true, 1};
  w.jobs = {needs(job(1, 1), {{copied}}), needs(job(2, 1), {{copied}})};
  w.jobs[1].late = late;
  if (s == Settlement::Final) w.submissionFaults = 1;
  else w.lateFaults = 1;
  return w;
}
// The device refuses with room in the budget, while a range stands that only a finished position needed: for a load, a
// frame and a product. It goes, and nothing ends by name.
WorldConfig refusedBesideIdle(const std::string& what) {
  WorldConfig w = world("resident/device/" + what, 8);
  w.pooled = true;
  w.deviceLimit = 5;
  w.jobs = {needs(job(1, 2, 1, 0, 1), {{RangeNeed{1, 3}}})};
  PositionPlan& p = w.jobs[0].positions[1];
  if (what == "load") p.ranges = {RangeNeed{2, 3}};
  if (what == "frame") p.frame.bytes = 4;
  if (what == "product") {
    p.reads = {kK};
    w.products[kK] = UnitPlan{};
    w.derivedLimit = 8;
    w.productBytes = 3;
  }
  return w;
}
// A loser's set of three in three tasks, of which the device has room for some: it lets go of them all and waits.
WorldConfig loserRefusedHalfway() {
  WorldConfig w = world("resident/device/halfway", 8);
  w.pooled = true;
  w.deviceLimit = 4;
  w.core.loadBytes = 1;
  w.jobs = {needs(job(1, 2), {{RangeNeed{1, 1}}, {RangeNeed{2, 1}, RangeNeed{3, 1}, RangeNeed{4, 1}}})};
  return w;
}
// A set over the limit ends its job, with nothing asked for, beside one that goes on.
WorldConfig setOverLimit() {
  WorldConfig w = resident("over-limit", 3);
  w.jobs = {needs(job(1, 1), {{kA, kB}}), needs(job(2, 1), {{kA}})};
  w.impossibleAllowed = true;
  w.loadsAtMost = 1;
  return w;
}
// A second job that needs what the first left, whenever it comes: it loads nothing.
WorldConfig secondJob() {
  WorldConfig w = resident("second-job", 4);
  w.jobs = {needs(job(1, 1), {{kA, kB}}), needs(job(2, 1), {{kA, kB}})};
  w.jobs[1].late = true;
  w.loadsAtMost = 2;
  return w;
}
// Resident memory that is another's, and comes back at any point: the budget refuses what the core counts as free.
WorldConfig anothersMemory() {
  WorldConfig w = resident("anothers", 4);
  w.jobs = {needs(job(1, 2), {{kA}, {kB}})};
  w.foreignResident = 2;
  return w;
}
// A client has every range in no use let go, at any point of one job, between it and the next, and of the next.
WorldConfig letsGo() {
  WorldConfig w = resident("lets-go", 8);
  w.jobs = {needs(job(1, 1), {{kA}}), needs(job(2, 1), {{kA}})};
  w.jobs[1].late = true;
  w.letGoes = 1;
  w.loadsAtMost = 2;
  return w;
}
TEST(Resident, Worlds) {
  for (const auto& [w, ends] : std::vector<std::pair<WorldConfig, std::set<std::string>>>{
           {setsAlternate(), {"none;"}},
           {setsAhead(), {"none;"}},
           {setsUndescribed(false), {"none;"}},
           {setsUndescribed(true), {"none;"}},
           {setsShare(), {"none;"}},
           {editTakesRoom(false), {"none;none;"}},
           {editTakesRoom(true), {"none;none;"}},
           {letsGo(), {"none;none;"}},
           {loaderFails(), {"instantiation;none;"}},
           {endsInLoad("cancel"), {"none;"}},
           {endsInLoad("revoke"), {"none;"}},
           {endsInLoad("job"), {"cancelled;none;", "none;none;"}},
           {refusedBesideIdle("load"), {"none;"}},
           {refusedBesideIdle("frame"), {"none;"}},
           {refusedBesideIdle("product"), {"none;"}},
           {loserRefusedHalfway(), {"none;"}},
           {setOverLimit(), {"impossible;none;"}},
           {secondJob(), {"none;none;"}},
           {anothersMemory(), {"none;"}}}) {
    const Result r = run(w);
    EXPECT_TRUE(r.ok) << r.violation.substr(0, 1400);
    expectComplete(r);
    EXPECT_EQ(r.witness.ends, ends) << w.name;
  }
}
TEST(Resident, Witnesses) {
  EXPECT_GT(run(setsAlternate()).witness.reloads, 0u);
  EXPECT_GT(run(loserRefusedHalfway()).witness.deviceLoadWaits, 0u);
  EXPECT_GT(run(anothersMemory()).witness.budgetLoadWaits, 0u);
  EXPECT_GT(run(loaderFails()).witness.badWrites, 0u);
}
TEST(Resident, CopyFails) {
  for (const Settlement s : {Settlement::Interim, Settlement::Final})
    for (const bool late : {false, true}) {
      const Result r = run(copyFails(s, late));
      EXPECT_TRUE(r.ok) << r.violation.substr(0, 1400);
      expectComplete(r);
      if (late) EXPECT_GT(r.witness.reloads, 0u);
    }
}
TEST(Resident, EvictPinnedRange) { expectRed(editTakesRoom(false), Mutation::EvictPinnedRange, "lease: a range retired"); }
TEST(Resident, RoomNotLookedAtAgain) { expectRed(setsAhead(), Mutation::RoomNotLookedAtAgain, "index: refusals of room"); }
TEST(Resident, EvictNearerSet) { expectRed(setsAhead(), Mutation::EvictNearerSet, "evict: a range went"); }
TEST(Resident, PinBesideShortWinner) { expectRed(editTakesRoom(false), Mutation::PinBesideShortWinner, "progress"); }
TEST(Resident, HalfSetLoaded) { expectRed(setsAhead(), Mutation::HalfSetLoaded, "room: the budget refused"); }
TEST(Resident, WinnerMissingUncounted) { expectRed(setsAhead(), Mutation::WinnerMissingUncounted, "evict: a load took"); }
TEST(Resident, UndescribedAheadUncounted) {
  for (const bool room : {false, true}) expectRed(setsUndescribed(room), Mutation::UndescribedAheadUncounted, "resident: ");
}
TEST(Resident, LoadBesideRefused) { expectRed(anothersMemory(), Mutation::LoadBesideRefused, "progress"); }
TEST(Resident, RefusedLoaderKeeps) { expectRed(loserRefusedHalfway(), Mutation::RefusedLoaderKeeps, "wait-hold (ii)"); }
TEST(Resident, UnpinAtDeath) { expectRed(endsInLoad("cancel"), Mutation::UnpinAtDeath, "lease: a range retired"); }
TEST(Resident, PinSetUntilCommit) { expectRed(setsAlternate(), Mutation::PinSetUntilCommit, "resident: attempt"); }
TEST(Resident, RangeTrustedEarly) { expectRed(copyFails(Settlement::Interim, false), Mutation::RangeTrustedEarly, "trust: "); }
TEST(Resident, FailedRangeStays) { expectRed(copyFails(Settlement::Final, true), Mutation::FailedRangeStays, "progress"); }
TEST(Resident, JudgeBeforeEvicting) {
  expectRed(refusedBesideIdle("load"), Mutation::JudgeBeforeEvicting, "return: ");
  expectRed(refusedBesideIdle("frame"), Mutation::JudgeBeforeEvicting, "return: ");
}

// How a set is shared out among Loads: a task ends at the bytes or the time its ranges' writes take, whichever comes
// first, and a range that is longer alone goes alone.
TEST(Resident, TasksEndAtBytesOrTime) {
  using Tasks = std::vector<std::vector<RangeId>>;
  const auto tasksOf = [](std::vector<RangeNeed> needs, std::uint64_t loadBytes, std::uint64_t loadNs) {
    Config c;
    c.frameLimit = c.residentLimit = 1000;
    c.loadBytes = loadBytes, c.loadNs = loadNs;
    Core core(c);
    Tasks tasks;
    std::deque<Event> events(1);
    events[0].kind = Event::Kind::AddJob;
    events[0].spec.id = 1;
    events[0].spec.window = 1;
    events[0].spec.streams.push_back(StreamSpec{1, 0});
    while (!events.empty()) {
      std::vector<Effect> out;
      core.step(events.front(), out);
      events.pop_front();
      for (const Effect& x : out) {
        if (x.kind == Effect::Kind::Load) tasks.push_back(x.ranges);
        if (x.kind != Effect::Kind::Describe) continue;
        Event& d = events.emplace_back();
        d.kind = Event::Kind::Described;
        d.stream = x.stream, d.pos = x.pos, d.job = x.job;
        d.set = std::make_shared<RangeSet>(RangeSet{1, needs, ""});
      }
    }
    return tasks;
  };
  const auto need = [](RangeId id, std::uint64_t bytes, std::uint64_t ns) { return RangeNeed{id, bytes, false, 0, ns}; };
  const std::vector<RangeNeed> mixed = {need(1, 4, 0), need(2, 4, 10), need(3, 4, 10), need(4, 1, 30),
                                        need(5, 1, 0), need(6, 9, 0),  need(7, 1, 0)};
  EXPECT_EQ(tasksOf(mixed, 8, 20), (Tasks{{1, 2}, {3}, {4}, {5}, {6}, {7}}));
  EXPECT_EQ(tasksOf(mixed, 0, 20), (Tasks{{1, 2, 3}, {4}, {5, 6, 7}}));
  EXPECT_EQ(tasksOf(mixed, 8, 0), (Tasks{{1, 2}, {3, 4, 5}, {6}, {7}}));
  EXPECT_EQ(tasksOf(mixed, 0, 0), (Tasks{{1, 2, 3, 4, 5, 6, 7}}));
}

// What the core holds of its past: a claim leaves with its last name, its key's next generation is a new one, and a
// step walks only the ranges being made.
TEST(Past, KeepFinishedClaims) { expectRed(evictProduct(), Mutation::KeepFinishedClaims, "claims: "); }
TEST(Past, GenerationStartsOver) {
  WorldConfig w = evictProduct();
  w.name = "device/evict-product-again";
  w.cancels = 1;
  expectRed(w, Mutation::GenerationStartsOver, "single flight:");
}
TEST(Past, TakenOverUnnamed) { expectRed(winnerOnProducerWaitingOnClaim(), Mutation::TakenOverUnnamed, "passed: "); }
TEST(Past, OrderKeepsDead) { expectRed(editInDeviceCreation(), Mutation::OrderKeepsDead, "index: the attempts in their order"); }
TEST(Past, SettledRangeStaysOpen) { expectRed(deviceWorld(true), Mutation::SettledRangeStaysOpen, "index: the ranges not settled"); }

// Both one-byte chunks are reused. Only dropping K makes the placement fit beside the permanent
// resident. With no layer reclaim to report, the drop's Room must beat the finality judgement.
WorldConfig evictionOnly() {
  WorldConfig w = evictProduct();
  w.name = "device/eviction-only";
  w.deviceLimit = 6;
  auto& p = w.jobs.front().positions[1];
  p.frame.bytes = 2;
  p.frame.parts = {{0, 1}, {0, 1}};
  p.ranges = {RangeNeed{11, 2}};
  w.requireKeptRetry = true;
  return w;
}

WorldConfig delayedRoom() {
  WorldConfig w = deviceWorld(true);
  w.name = "device/return-before-callback";
  w.delayFreeCallback = true;
  w.requireKeptRetry = true;
  return w;
}

TEST(DeviceRoom, EvictionOnly) {
  const Result r = run(evictionOnly());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.evictionOnly, 0u);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
}

TEST(DeviceRoom, ReturnBeforeCallback) {
  const Result r = run(delayedRoom());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_GT(r.witness.delayedCallbacks, 0u);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
}

TEST(DeviceRoom, RecordedBeforeRegister) {
  expectRed(evictionOnly(), Mutation::RecordedBeforeRegister, "device retry:");
}
TEST(DeviceRoom, SkipTicketRecheck) {
  expectRed(delayedRoom(), Mutation::SkipTicketRecheck, "device retry:");
}

// The same shape, but position 1 actually reads K. The generation is still pinned, on both attempts.
WorldConfig pinnedProduct() {
  WorldConfig w = evictProduct();
  w.name = "device/pinned-product";
  w.jobs.front().positions[1].reads = {kK};
  w.impossibleAllowed = true;
  return w;
}
TEST(DeviceRoom, LiveReaderPinsProduct) {
  const Result r = run(pinnedProduct());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.productEvictions, 0u);
  EXPECT_EQ(r.witness.colds, 1u);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"impossible;"});
}
TEST(DeviceRoom, WarmRolesOnly) {
  expectRed(pinnedProduct(), Mutation::WarmRolesOnly, "device finality: the position did not have exactly one fresh ask");
}
TEST(DeviceRoom, ReturnOwnPins) { expectRed(pinnedProduct(), Mutation::ReturnOwnHoldings, "return: stranded Device ticket"); }
TEST(DeviceRoom, EvictsLiveRead) { expectRed(pinnedProduct(), Mutation::EvictPinned, "product: pressure evicted"); }

WorldConfig passOpen(WorldConfig::PassOpen mode, bool residents = false) {
  const bool producer = mode == WorldConfig::PassOpen::Once;
  WorldConfig w = world(producer ? "pass-open/remade-reader" : residents ? "pass-open/residents" :
                        mode == WorldConfig::PassOpen::MakeOnRetry ? "pass-open/fresh-make" : "pass-open/isolated", 8);
  w.pooled = true;
  w.passOpen = mode;
  w.deviceLimit = 4;
  w.impossibleAllowed = !producer;
  JobPlan j = job(1, 1);
  if (residents) j.positions[0].ranges = {RangeNeed{11, 2}};
  if (producer) {
    // Each published product has its own recording (N3, instance.cpp:units). The second producer's
    // pass fails to open before its last writing segment. The first producer's bindings must survive.
    j.positions[0].reads = {kK, kK + 1};
    w.products[kK] = UnitPlan{};
    w.products[kK + 1] = UnitPlan{};
    w.products[kK + 1].segments = 2;
  }
  w.jobs = {j};
  return w;
}
TEST(DeviceRoom, PassOpenNever) {
  for (auto mode : {WorldConfig::PassOpen::Always, WorldConfig::PassOpen::MakeOnRetry}) {
    const Result r = run(passOpen(mode));
    ASSERT_TRUE(r.ok) << r.violation;
    expectComplete(r);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"impossible;"});
    EXPECT_EQ(r.witness.colds, 1u);
    EXPECT_EQ(r.witness.layerNever, 2u);  // one warm, one cold
    EXPECT_EQ(r.witness.holderEndsAnswers, 0u);
    const bool make = mode == WorldConfig::PassOpen::MakeOnRetry;
    EXPECT_EQ(r.witness.makeOnRetry, make ? 2u : 0u);
    EXPECT_EQ(r.witness.passOpenRemakes, make ? 4u : 2u);
  }
}
TEST(DeviceRoom, PassOpenResidents) {
  const Result r = run(passOpen(WorldConfig::PassOpen::Always, true));
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"impossible;"});
  EXPECT_EQ(r.witness.colds, 1u);
  EXPECT_GT(r.witness.deviceStanding, 0u);
  EXPECT_EQ(r.witness.layerNever, 0u);
}
TEST(DeviceRoom, PassOpenReplacesReaderBinding) {
  const Result r = run(passOpen(WorldConfig::PassOpen::Once));
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  EXPECT_EQ(r.witness.colds, 0u);
  EXPECT_EQ(r.witness.renewedProducts, 1u);
}
TEST(DeviceRoom, ColdOnPassOpen) {
  expectRed(passOpen(WorldConfig::PassOpen::Always), Mutation::ColdOnPassOpen, "progress: position 0");
}
TEST(DeviceRoom, WaitOnYield) {
  expectRed(passOpen(WorldConfig::PassOpen::Always, true), Mutation::WaitOnYield, "return: stranded Device ticket");
}
TEST(DeviceRoom, ReaderKeepsFailedBinding) {
  // gpu.h, ProductState::Failed ("a later recording may produce it again") allows a Failed output
  // to be rebound for production. The hazard is the reader
  // retaining that old Failed handle after the producer got its replacement (instance.h:154–56).
  expectRed(passOpen(WorldConfig::PassOpen::Once), Mutation::ReaderKeepsFailedBinding, "product: reader kept");
}

// ---- Products the frame's own unit writes (graph::Resolution::own_unit) ----------------------------------------------

// Two frames of one edit read the same two views. The first to ask hosts both, so its unit is their one producer.
WorldConfig hosting(const std::string& name, UnitPlan unit, std::set<Key> own = {}) {
  WorldConfig w = world("hosting/" + name, 6);
  JobPlan j = editJob(1, 2);
  for (PositionPlan& p : j.positions) {
    p.reads = {kK, kK + 1};
    p.hosting = {unit, own};
  }
  w.jobs = {j};
  w.products[kK] = w.products[kK + 1] = UnitPlan{};
  return w;
}
// A view that overflows rejects the frame's unit, and both are made again: by the frame again, on its frame.
WorldConfig hostedOverflow() { return hosting("overflow", {.bytes = 2, .overflow = true, .demand = 3}); }
// ... beside one with a unit of its own (as what that one is made from), whose trust the retry doesn't have yet: it hosts
// nothing, and needs a frame more than the attempt before it.
WorldConfig hostedBesideOwn() {
  WorldConfig w = hosting("beside-own", {.bytes = 2, .overflow = true, .demand = 3}, {kK});
  w.jobs[0].positions.resize(1);
  w.jobs[0].spec.streams[0].positions = 1;
  w.core.keepCleanPackSegments = true;
  w.productInputs[kK] = {kK + 2};
  w.products[kK + 2] = UnitPlan{};
  return w;
}
// One that would not fit a frame, hosting: each view has its own unit.
WorldConfig hostedTooLarge() { return hosting("too-large", {.bytes = 7}); }
// An encoder that has one surface: the unit that writes the views waits for it as the frame does.
WorldConfig hostedSurface() {
  WorldConfig w = hosting("surface", {.bytes = 2, .overflow = true, .demand = 3});
  w.jobs[0].spec.streams[0].ring = 1;
  return w;
}
// An edit reads a view that a master hosts: a master's frame not submitted yet goes back whole, and the edit makes it.
WorldConfig hostedTakenOver() {
  WorldConfig w = hosting("taken-over", {.bytes = 2});
  w.jobs[0].spec.cls = Class::Master;
  w.jobs[0].positions.resize(1);
  w.jobs[0].spec.streams[0].positions = 1;
  JobPlan e = editJob(2, 1);
  e.positions[0].reads = {kK + 1};
  w.jobs.push_back(e);
  return w;
}
// A pass of the frame's unit that fails to open: both its views are made anew, and the producer's beside it stands.
WorldConfig hostedPassOpen() {
  WorldConfig w = passOpen(WorldConfig::PassOpen::Once);
  w.name = "hosting/pass-open";
  w.jobs[0].positions[0].reads.push_back(kK + 2);
  w.jobs[0].positions[0].hosting = {UnitPlan{}, {kK}};
  w.products[kK + 1] = w.products[kK + 2] = UnitPlan{};
  return w;
}
// The second job's frame reads what the first's is still making, so its unit hosts nothing yet, and with a unit of its own
// for the view that it makes it is over the limit. It waits for the verdict, holding nothing, and is made again once.
WorldConfig hostedOnceTrusted() {
  WorldConfig w = world("hosting/once-trusted", 3);
  JobPlan first = editJob(1, 1), second = editJob(2, 1);
  first.positions[0].reads = {kK};
  second.positions[0].reads = {kK, kK + 1};
  second.positions[0].frame.bytes = 2;
  second.positions[0].hosting = PositionPlan::Hosting{UnitPlan{.bytes = 3}};
  w.jobs = {first, second};
  w.products[kK] = UnitPlan{};
  w.products[kK + 1] = UnitPlan{.bytes = 2};
  w.walksAtMost = 3;
  return w;
}
TEST(Mutant, JudgedBeforeTrust) { expectRed(hostedOnceTrusted(), Mutation::JudgedBeforeTrust, "progress"); }
TEST(Mutant, WalksAgainAtOnce) { expectRed(hostedOnceTrusted(), Mutation::WalksAgainAtOnce, "walks"); }
TEST(Hosting, Worlds) {
  using Count = std::uint64_t Witness::*;
  const std::vector<std::tuple<WorldConfig, std::string, std::vector<Count>>> cases = {
      {hostedOverflow(), "none;", {&Witness::hostings, &Witness::hostedAgain, &Witness::readerWaits}},
      {hostedBesideOwn(), "none;", {&Witness::hostings, &Witness::hostsNothingAgain}},
      {hostedTooLarge(), "none;", {}},
      {hostedSurface(), "none;", {&Witness::hostings, &Witness::hostedAgain}},
      {hostedTakenOver(), "none;none;", {&Witness::hostings, &Witness::editTakeovers}},
      {hostedPassOpen(), "none;", {&Witness::hostings, &Witness::renewedProducts}},
      {hostedOnceTrusted(), "none;none;", {&Witness::hostings, &Witness::readerWaits}}};
  for (const auto& [w, ends, seen] : cases) {
    const Result r = run(w);
    EXPECT_TRUE(r.ok) << r.violation.substr(0, 1400);
    expectComplete(r);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{ends}) << w.name;
    for (std::size_t i = 0; i < seen.size(); ++i) EXPECT_GT(r.witness.*seen[i], 0u) << w.name << ", witness " << i;
    if (seen.empty()) EXPECT_EQ(r.witness.hostings, 0u) << w.name;
  }
}
// hosting/chain: each frame's unit writes the product that the next one reads, whose own unit hosts behind it. The second's
// may overflow, and the third, which read ahead of its verdict, is lost with it.
WorldConfig hostedChain(bool overflow) {
  WorldConfig w = world(overflow ? "hosting/chain/overflow" : "hosting/chain", 12);
  JobPlan j = job(1, 3, 1, 0, 3);
  for (std::uint32_t p = 0; p < 3; ++p) {
    for (std::uint32_t k = p ? p - 1 : 0; k <= p; ++k) j.positions[p].reads.push_back(kK + k);
    j.positions[p].hosting = {UnitPlan{.bytes = 2, .overflow = overflow && p == 1, .demand = overflow && p == 1 ? 3u : 0u}, {}};
    w.products[kK + p] = UnitPlan{};
  }
  w.jobs = {j};
  w.core.standsAfter = 0;
  return w;
}
// ... and the later frame's is asked for first: the frame that waits for it hosts nothing.
WorldConfig hostedBehindLater() {
  WorldConfig w = hosting("behind-later", {.bytes = 2});
  w.jobs[0].spec.cls = Class::Master;
  w.jobs[0].positions[1].reads = {kK + 1};
  w.saysWants = false;
  return w;
}
TEST(Hosting, BehindEarlierFrames) {
  for (const WorldConfig& w : {hostedChain(false), hostedChain(true), hostedBehindLater()}) {
    const Result r = run(w);
    ASSERT_TRUE(r.ok) << r.violation.substr(0, 1400);
    expectComplete(r);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"}) << w.name;
    EXPECT_GT(r.witness.hostings, 0u) << w.name;
    if (w.saysWants) EXPECT_GT(r.witness.hostedAhead, 0u) << w.name;
  }
}
TEST(Mutant, HostsBehindLater) { expectRed(hostedBehindLater(), Mutation::HostsBehindLater, "hosting"); }
TEST(Hosting, OneKeyFollows) { expectRed(hostedOverflow(), Mutation::HostsOneKey, "product"); }

TEST(DeviceRoom, BareWait) { expectRed(deviceWorld(false), Mutation::BareDeviceWait, "return: stranded Device ticket"); }
TEST(DeviceRoom, CountsResidents) {
  expectRed(deviceWorld(false), Mutation::ResidentsCanReturn, "return: stranded Device ticket");
}
TEST(DeviceRoom, PendingIsPermanent) {
  expectRed(deviceWorld(true), Mutation::PendingIsPermanent, "return: false Device finality");
}
TEST(DeviceRoom, OldCount) {
  expectRed(deviceWorld(true), Mutation::CountFinal, "progress: a job failed as impossible");
}
TEST(DeviceRoom, UnwindsWinner) {
  expectRed(deviceWorld(true), Mutation::BindAloneLoops, "progress: position 0");
}
TEST(DeviceRoom, JudgesNonWinner) {
  expectRed(stagedDevice(false), Mutation::NonWinnerFinal, "progress: a job failed as impossible");
}
TEST(DeviceRoom, ImmediateReplay) {
  expectRed(stagedDevice(false), Mutation::ImmediateReplay, "progress: position 0");
}
TEST(DeviceRoom, ReleasedTicket) {
  expectRed(stagedDevice(false), Mutation::ReleasedTicket, "progress: position 0");
}
TEST(DeviceRoom, KeepsProducts) {
  expectRed(evictProduct(), Mutation::KeepProducts, "return: false Device judgement");
}

// The hang guard: a GPU that never completes. Without the layer's watchdog the run's wait has no exit, and the progress
// check reports it (a hang is caught, never passed); with it, the watchdog's device-lost verdict is the exit: the
// submission is delivered failed, and the job ends by name.
WorldConfig hungGpu(bool watchdog) {
  WorldConfig w = world(watchdog ? "hung-gpu/watchdog" : "hung-gpu", 4);
  w.deliveryWithheld = true;
  w.watchdog = watchdog;
  w.jobs.push_back(job(1, 1, 1));
  return w;
}
TEST(Hang, DeliveryNeverComes) {
  if (!mutantsRun()) GTEST_SKIP() << "the hang's verdict is not this run's";
  const Result hung = run(hungGpu(false));
  EXPECT_FALSE(hung.ok) << "a GPU that never completes passed";
  EXPECT_NE(hung.violation.find("a wait with no exit"), std::string::npos) << hung.violation.substr(0, 400);
  const Result lost = run(hungGpu(true));
  ASSERT_TRUE(lost.ok) << lost.violation;
  expectComplete(lost);
  EXPECT_GT(lost.witness.deviceLosts, 0u) << "no run took the watchdog's exit";
  EXPECT_EQ(lost.witness.ends.count("none;"), 0u) << "a hung submission's job completed";
  for (const std::string& e : lost.witness.ends) std::printf("[hang] watchdog end %s\n", e.c_str());
}

// ---- The readback holds the loop keeps (S4) ------------------------------------------------------------------------
// The loop keeps a position's output hold from its segment's hook until the position's I/O ends, and a commit waits on
// every position before it. The hold's chunk stays charged past its frame, so the core counts it as the attempt's.

// readback-hold-kept-until-commit: position 1 finishes first, returns its frame and keeps one byte of it for its
// commit; position 0's first try overflows, and its retry grows by two in a budget of three, which only that byte can
// make room for. S4 revokes position 1: its hold is discarded and its output produced again.
WorldConfig keptHold() {
  WorldConfig w = world("readback-hold-kept-until-commit", 3);
  JobPlan j = job(1, 2, 1, 0, 2);
  j.positions[0].frame.overflow = true;
  j.positions[0].frame.demand = 3;
  j.positions[1].frame.bytes = 2;
  j.positions[1].frame.outputs = {{0, 1}};
  w.jobs.push_back(j);
  return w;
}
TEST(Credit, ReadbackHoldKeptUntilCommitIsRevoked) {
  const Result r = run(keptHold());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  EXPECT_GT(r.witness.holdsDiscarded, 0u) << "no kept hold was revoked";
}
TEST(Mutant, ReadbackHoldKeptUntilCommit) { expectRed(keptHold(), Mutation::EligibleHeld, "cover"); }
TEST(Mutant, HoldUncounted) { expectRed(keptHold(), Mutation::HoldUncounted, "return: stranded frame ticket"); }

// ... two holds of one chunk are one charge.
WorldConfig keptHoldsShareAChunk() {
  WorldConfig w = keptHold();
  w.name = "readback-holds-share-a-chunk";
  w.jobs[0].positions[1].frame.outputs = {{0, 1}, {0, 1}};
  return w;
}
TEST(Credit, ReadbackHoldsShareAChunk) {
  const Result r = run(keptHoldsShareAChunk());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
}
TEST(Mutant, HoldSummedPerHold) { expectRed(keptHoldsShareAChunk(), Mutation::HoldSummedPerHold, "charge"); }

// ... kept while the attempt is Final, its own product not trusted yet (position 2's submission, made before its mark,
// is still in flight): its frame is back and its hold is a holding.
WorldConfig keptHoldAtFinal() {
  WorldConfig w = keptHold();
  w.name = "readback-hold-kept-at-final";
  w.core.frameLimit = 4;
  JobPlan& j = w.jobs[0];
  j.spec.window = 3;
  j.spec.streams[0].positions = 3;
  j.positions[0].frame.demand = 4;
  j.positions[1].frame.bytes = 1;
  j.positions[1].reads = {kK};
  j.positions.push_back(PositionPlan{});
  w.products[kK] = UnitPlan{};
  return w;
}
TEST(Credit, ReadbackHoldKeptAtFinal) {
  const WorldConfig w = keptHoldAtFinal();
  // Position 1 recorded and submitted first, position 2 last; then position 1 completes and returns its frame.
  const Pick pick = [](const World& x, const Core& c, const std::vector<Action>& acts) {
    std::size_t best = acts.size();
    std::uint32_t rank = ~0u;
    for (std::size_t i = 0; i < acts.size(); ++i) {
      std::uint32_t r = 0;
      if (acts[i].kind == Action::Kind::Pool) {
        const Effect& e = x.pool[acts[i].index];
        const AttemptId att = e.kind == Effect::Kind::Submit ? e.entries.front().att : e.att;
        const std::uint32_t pos = c.attemptRecords().at(att).pos;
        r = 1 + (pos == 1 ? 0 : pos == 0 ? 1 : 2);
      } else if (acts[i].kind == Action::Kind::Deliver) {
        r = 9;
      }
      if (r < rank) rank = r, best = i;
    }
    return best;
  };
  const auto prefix = steer(w, pick, [](const World&, const Core& c) {
    for (const auto& [id, a] : c.attemptRecords())
      if (a.pos == 1 && c.phase(id) == Phase::Final && c.holdCharged(id)) return true;
    return false;
  });
  ASSERT_TRUE(prefix) << "position 1 was never final with its hold counted";
  const Result r = run(w, *prefix);
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  EXPECT_GT(r.witness.revokedAtFinal, 0u) << "no hold was revoked while its attempt waited for trust";
  if (!mutantsRun()) return;
  WorldConfig m = w;
  m.core.mutation = Mutation::EligibleHeld;
  const Result kept = explore(m, *prefix);
  EXPECT_FALSE(kept.ok);
  EXPECT_TRUE(kept.violation.starts_with("cover:")) << kept.violation.substr(0, 200);
}

// ... and against a wait the core's figures do not cover, the device's: position 0's placement asks two bytes more, in
// a device of three, beside the byte position 1 keeps.
WorldConfig keptHoldOnTheDevice() {
  WorldConfig w = world("device/readback-hold-kept", 8);
  w.pooled = true;
  w.deviceLimit = 3;
  JobPlan j = job(1, 2, 1, 0, 2);
  j.positions[0].frame.bindCharge = 2;
  j.positions[1].frame.outputs = {{0, 1}};
  w.jobs.push_back(j);
  return w;
}
TEST(DeviceRoom, ReadbackHoldKept) {
  const Result r = run(keptHoldOnTheDevice());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  EXPECT_GT(r.witness.holdsDiscarded, 0u);
}
TEST(Mutant, HoldAsReturning) { expectRed(keptHoldOnTheDevice(), Mutation::HoldAsReturning, "return: stranded Device ticket"); }

// The winner's own hold is a sibling holding of its retry: position 0's output is held and its frame back, and what
// overflowed is a product beside it (an ids root's), whose retry on its frame of one byte needs two more in a limit of
// three. No other holder can return anything: the attempt is unwound, its hold with it, and made again cold.
enum class RetryNeeds { DevicePlacement, RootPlacement, Growth };
WorldConfig ownHoldBesideARetry(RetryNeeds what) {
  const char* const names[] = {"device/readback-hold-beside-its-own-retry", "readback-hold-beside-its-own-retry/placement",
                               "readback-hold-beside-its-own-retry/growth"};
  const bool device = what == RetryNeeds::DevicePlacement;
  WorldConfig w = world(names[int(what)], device ? 8 : 3);
  w.pooled = device;
  w.deviceLimit = device ? 3 : 0;
  JobPlan j = job(1, 2, 1, 0, 1);
  j.positions[0].frame.outputs = {{0, 1}};
  j.positions[0].reads = {kK};
  j.positions[0].beside = {kK};
  UnitPlan ids;
  ids.overflow = true;
  ids.demand = what == RetryNeeds::Growth ? 3 : 1;
  ids.carryCharge = what == RetryNeeds::Growth ? 0 : 2;
  w.products[kK] = ids;
  w.jobs.push_back(j);
  return w;
}
TEST(Credit, ReadbackHoldBesideItsOwnRetry) {
  for (RetryNeeds what : {RetryNeeds::DevicePlacement, RetryNeeds::RootPlacement, RetryNeeds::Growth}) {
    const Result r = run(ownHoldBesideARetry(what));
    ASSERT_TRUE(r.ok) << r.violation;
    expectComplete(r);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
    EXPECT_GT(r.witness.holdsDiscarded, 0u) << "the winner's own hold was never in its way";
  }
}
// The pool fallback, which ends such a wait at the frame budget, cannot do without the hold. (The Device judgement unwinds
// a warm attempt whatever it holds.)
TEST(Mutant, HoldNoSibling) {
  expectRed(ownHoldBesideARetry(RetryNeeds::RootPlacement), Mutation::HoldNoSibling, "return: stranded frame ticket");
}

// restart: the winner alone is refused, in every attempt: the second of its two frames, or its second round, which it needs
// every time (what that asks for no first round learns): a product, the memory of the frame it carries, or that frame's
// growth. It ends after a few attempts: by name, or drawn, where its last ask needs one frame only.
enum class Refused { Admission, HostedAtLast, Product, Placement, Growth };
WorldConfig refusedForEver(Refused what) {
  const char* const names[] = {"admission", "hosted-at-last", "product", "placement", "growth"};
  const bool later = what >= Refused::Product;
  WorldConfig w = world(std::string("restart/") + names[int(what)], what == Refused::Growth ? 3 : 8);
  JobPlan j = job(1, 2);
  j.positions[0].reads = {kK};
  UnitPlan& k = w.products[kK];
  if (later) {
    w.overflowsAnew = k.overflow = true;
    k.demand = what == Refused::Growth ? 4 : what == Refused::Product ? 2 : 1;
    k.carryCharge = what == Refused::Placement ? 3 : 0;
    w.pooled = what != Refused::Growth;
    w.deviceLimit = w.pooled ? 3 : 0;
    if (what == Refused::Product) w.productBytes = 1, w.retrySizes[kK] = 2;
  } else {
    w.waitsBesideOwn = true;
    if (what == Refused::HostedAtLast) j.positions[0].hosting = PositionPlan::Hosting{.unit = UnitPlan{}, .atLast = true};
  }
  w.impossibleAllowed = what != Refused::HostedAtLast;
  w.jobs.push_back(j);
  return w;
}
TEST(Credit, ARefusalForEverEnds) {
  for (const Refused what : {Refused::Admission, Refused::HostedAtLast, Refused::Product, Refused::Placement, Refused::Growth}) {
    const Result r = run(refusedForEver(what));
    EXPECT_TRUE(r.ok) << r.violation;
    if (!r.ok) continue;
    expectComplete(r);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{what == Refused::HostedAtLast ? "none;" : "impossible;"});
    EXPECT_EQ(r.witness.hostings > 0, what == Refused::HostedAtLast);
  }
}
TEST(Mutant, LaterRoundNeverFinal) { expectRed(refusedForEver(Refused::Placement), Mutation::LaterRoundNeverFinal, "return: stranded"); }
TEST(Mutant, AnyRoundForgets) { expectRed(refusedForEver(Refused::Growth), Mutation::AnyRoundForgets, "progress"); }
TEST(Mutant, LosersComeBack) { expectRed(refusedForEver(Refused::Admission), Mutation::LosersComeBack, "progress"); }
TEST(Mutant, UnwindsUncounted) { expectRed(refusedForEver(Refused::Admission), Mutation::UnwindsUncounted, "return: stranded"); }

// Holds out of two frames of one attempt, each charged where its frame was and returned for itself.
TEST(Credit, ReadbackHoldsOfTwoFrames) {
  WorldConfig w = keptHold();
  w.name = "readback-holds-of-two-frames";
  w.core.frameLimit = 4;
  w.jobs[0].positions[0].frame.demand = 4;
  w.jobs[0].positions[1].frame.bytes = 1;
  w.jobs[0].positions[1].reads = {kK};
  w.products[kK].outputs = {{0, 1}};
  const Result r = run(w);
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  EXPECT_GT(r.witness.holdsDiscarded, 0u);
}
// ... both dropped by the commit while the core has yet to hear that either frame went (trust needs no count here).
TEST(Credit, ReadbackHoldsOfTwoFramesOutrunTheirReleases) {
  WorldConfig w = world("readback-holds-of-two-frames/commit-first", 4);
  w.core.settlement = Settlement::Final;
  JobPlan j = job(1, 1, 1, 0, 1);
  j.positions[0].frame.outputs = {{0, 1}};
  j.positions[0].reads = {kK};
  w.products[kK] = UnitPlan{};
  w.products[kK].outputs = {{0, 1}};
  w.jobs.push_back(j);
  const Result r = run(w);
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
}

// A committed position's hold returns by itself, when its sink's I/O ends: position 1's reader and producer need four
// bytes of a device of four, and nothing is judged final while position 0's byte is with its sink.
WorldConfig holdInItsSink() {
  WorldConfig w = world("device/readback-hold-in-its-sink", 8);
  w.pooled = true;
  w.deviceLimit = 4;
  JobPlan j = job(1, 2, 1, 0, 2);
  j.positions[0].frame.outputs = {{0, 1}};
  j.positions[1].frame.bindCharge = 2;
  j.positions[1].reads = {kK};
  w.products[kK] = UnitPlan{};
  w.jobs.push_back(j);
  return w;
}
TEST(DeviceRoom, ReadbackHoldInItsSink) {
  const Result r = run(holdInItsSink());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
}
TEST(Mutant, HoldForgottenAtCommit) {
  expectRed(holdInItsSink(), Mutation::HoldForgottenAtCommit, "return: false Device judgement");
}

// ... and its drop is fresh evidence: position 1 waits for the whole pool, which holds that chunk, of another size, and
// with no reclaim thread only the core's reclaim after the drop gives it up.
WorldConfig holdDropMakesIdle() {
  WorldConfig w = world("readback-hold-drop-makes-idle", 3);
  w.pooled = true;
  w.core.reclaimThread = false;
  JobPlan j = job(1, 2, 2, 0, 2);
  j.positions[0].frame.parts = {{0, 1}, {2, 1}};
  j.positions[0].frame.outputs = {{1, 1}};
  j.positions[1].frame.bytes = 3;
  w.jobs.push_back(j);
  return w;
}
TEST(Credit, ReadbackHoldDropMakesIdle) {
  const Result r = run(holdDropMakesIdle());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  EXPECT_GT(r.witness.reclaims, 0u);
}
TEST(Mutant, HoldDropStale) { expectRed(holdDropMakesIdle(), Mutation::HoldDropStale, "return: stranded frame ticket"); }

// readback-hold-of-a-lent-chunk: the frame's one-byte readback part is lent an idle chunk of three, and the hold must
// charge the rest, which the master class's child has no room for: refused in the hook (gpu.h, ReadsInHook). The
// position goes cold once and takes no loan, so its chunk is charged whole at admission and the hold is granted.
WorldConfig lentHold() {
  WorldConfig w = world("readback-hold-of-a-lent-chunk", 4);
  w.pooled = true;
  w.core.reserveForm = ReserveForm::Standing;
  w.core.reserveBytes = 1;
  w.initialIdle = {{2, 3}};
  JobPlan j = job(1, 2, 2, 0, 2);
  j.positions[0].frame.parts = {{0, 1}, {2, 1}};
  j.positions[0].frame.outputs = {{1, 1}};
  w.jobs.push_back(j);
  return w;
}
TEST(Credit, ReadbackHoldOfALentChunk) {
  const Result r = run(lentHold());
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  EXPECT_GT(r.witness.holdRefusals, 0u);
  EXPECT_EQ(r.witness.unlentHoldRefusals, 0u);
}
TEST(Mutant, HoldMayBorrow) { expectRed(lentHold(), Mutation::HoldMayBorrow, "progress"); }
// ... its no-loan attempt revoked anywhere, before its hook too: the mark is the position's until it commits.
TEST(Credit, ReadbackHoldOfALentChunkRevoked) {
  WorldConfig w = lentHold();
  w.name = "readback-hold-of-a-lent-chunk/revoked";
  w.jobs[0].spec.streams[0].positions = 1;
  w.jobs[0].positions.resize(1);
  w.revokes = 1;
  const Result r = run(w);
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"none;"});
  EXPECT_GT(r.witness.holdRefusals, 0u);
  EXPECT_EQ(r.witness.unlentHoldRefusals, 0u);
}
// ... refused without a loan too: the job ends by name after the one turn.
TEST(Credit, ReadbackHoldRefusedWithoutALoan) {
  WorldConfig w = lentHold();
  w.name = "readback-hold-refused-without-a-loan";
  w.refuseHolds = true;
  w.attemptBound = 2;
  const Result r = run(w);
  ASSERT_TRUE(r.ok) << r.violation;
  expectComplete(r);
  EXPECT_EQ(r.witness.ends, std::set<std::string>{"hold-refused;"});
  EXPECT_GT(r.witness.unlentHoldRefusals, 0u);
}

// Holds kept, committed and discarded against a client's cancel of the job, or a revocation at any point: none leaks,
// and no commit is without its output.
TEST(Model, ReadbackHoldsLost) {
  for (bool cancel : {true, false}) {
    WorldConfig w = world(std::string("readback-holds-lost/") + (cancel ? "cancel" : "revoke"), 2);
    JobPlan j = job(1, 2, 1, 0, 2);
    for (PositionPlan& p : j.positions) p.frame.outputs = {{0, 1}};
    w.jobs.push_back(j);
    (cancel ? w.jobCancels : w.revokes) = 1;
    const Result r = run(w);
    ASSERT_TRUE(r.ok) << r.violation;
    expectComplete(r);
    EXPECT_EQ(r.witness.ends, cancel ? (std::set<std::string>{"cancelled;", "none;"}) : std::set<std::string>{"none;"});
    EXPECT_GT(r.witness.holdsDiscarded, 0u);
  }
}

// ---- A stream whose positions are still being planned (StreamSpec::open) ---------------------------------------------

// It begins with `first` of `most`, gets each other at any step and its end at any, before the last of them too.
JobPlan openJob(std::uint32_t first, std::uint32_t most, std::uint32_t ring = 0) {
  JobPlan j = job(1, most, 1, ring);
  j.spec.streams[0].positions = first;
  j.spec.streams[0].open = true;
  return j;
}
WorldConfig openStream(const std::string& name, std::uint32_t first, std::uint32_t most, std::uint64_t room) {
  WorldConfig w = world("open-stream/" + name, room);
  w.jobs = {openJob(first, most)};
  return w;
}
// Nothing of it is known yet when its job comes.
WorldConfig openFromNothing() { return openStream("from-nothing", 0, 2, 2); }
// One frame's room: each waits for the one before it, and the second is made again, larger.
WorldConfig openTight() {
  WorldConfig w = openStream("tight", 1, 3, 3);
  w.jobs[0].positions[1].frame.overflow = true;
  w.jobs[0].positions[1].frame.demand = 3;
  return w;
}
WorldConfig openCancelled() {
  WorldConfig w = openStream("cancelled", 0, 2, 2);
  w.jobCancels = 1;
  return w;
}
// An encoder's one surface, and a product that both its frames read.
WorldConfig openSurface() {
  WorldConfig w = openStream("surface", 1, 2, 4);
  w.jobs = {openJob(1, 2, 1)};
  for (PositionPlan& p : w.jobs[0].positions) p.reads = {kK};
  w.products[kK] = UnitPlan{};
  return w;
}
// Two encoders' streams: one runs dry beside the other.
WorldConfig openPair() {
  WorldConfig w = openStream("pair", 0, 1, 2);
  w.jobs[0].spec.streams.push_back(w.jobs[0].spec.streams[0]);
  return w;
}
// A job that comes while the stream is open, an author's edit or another master: nothing of a dry stream holds it up.
WorldConfig openBeside(Class cls) {
  WorldConfig w = openStream(cls == Class::Edit ? "beside-edit" : "beside-master", 0, 1, 2);
  w.jobs.push_back(editJob(2, 1, 1, true));
  w.jobs.back().spec.cls = cls;
  return w;
}
TEST(OpenStream, Worlds) {
  using Ends = std::set<std::string>;
  for (const auto& [w, ends] : std::vector<std::pair<WorldConfig, Ends>>{{openFromNothing(), {"none;"}},
                                                                        {openTight(), {"none;"}},
                                                                        {openCancelled(), {"none;", "cancelled;"}},
                                                                        {openSurface(), {"none;"}},
                                                                        {openPair(), {"none;"}},
                                                                        {openBeside(Class::Edit), {"none;none;"}},
                                                                        {openBeside(Class::Master), {"none;none;"}}}) {
    const Result r = run(w);
    EXPECT_TRUE(r.ok) << r.violation.substr(0, 1400);
    expectComplete(r);
    EXPECT_EQ(r.witness.ends, ends) << w.name;
    EXPECT_GT(r.witness.extendedDry, 0u) << w.name;
    EXPECT_GT(r.witness.closedDry, 0u) << w.name;
  }
}
TEST(OpenStream, DryIsNotDone) {
  expectRed(openFromNothing(), Mutation::DryStreamEnds, "progress: job 1 finished with a stream open");
}

// ---- A shot that begins inside a stream (StreamSpec::starts) ----------------------------------------------------------

// Three positions in one window, and the second begins a shot: the third is described and no more until it is clean.
WorldConfig startIn(const std::string& name, std::uint64_t room, std::uint32_t positions = 3, std::uint32_t window = 3) {
  WorldConfig w = world("start/" + name, room);
  w.jobs.push_back(job(1, positions, 1, 0, window));
  w.jobs[0].spec.streams[0].starts = {1};
  return w;
}
// What a start is for: it meets a size too small, and its retry is the one that shows the size.
WorldConfig startOverflows() {
  WorldConfig w = startIn("overflow", 4);
  w.jobs[0].positions[1].frame.overflow = true;
  w.jobs[0].positions[1].frame.demand = 2;
  return w;
}
// The retry finds no room beside the frame before it, so the start goes cold; and all wait for memory in turn.
WorldConfig startTight() {
  WorldConfig w = startIn("tight", 2);
  w.jobs[0].positions[1].frame.overflow = true;
  w.jobs[0].positions[1].frame.demand = 2;
  return w;
}
// It is thrown out at any point, by a revocation, a cancel of its attempt or a refusal before it records.
WorldConfig startLost(const std::string& how) {
  WorldConfig w = startIn(how, 1);
  if (how == "revoked") w.revokes = 1;
  else if (how == "cancelled") w.cancels = 1;
  else w.jobs[0].positions[1].refuseBeforeRecordOnce = true;
  return w;
}
// Its set and the next one's do not fit together, nor beside the first's.
WorldConfig startLoads() {
  WorldConfig w = startIn("loads", 3);
  w.core.residentLimit = 6;
  for (std::uint32_t p = 0; p < 3; ++p) w.jobs[0].positions[p].ranges = {{RangeId(10 + p), 4}};
  return w;
}
// The third begins another shot: it goes ahead beside the second, and the fourth waits for the third alone.
WorldConfig startTwice() {
  WorldConfig w = startIn("twice", 2, 4, 3);
  w.jobs[0].spec.streams[0].starts = {1, 2};
  return w;
}
// Told of with the positions of a stream that grows.
WorldConfig startGrows() {
  WorldConfig w = openStream("start", 1, 3, 3);
  w.jobs[0].spec.window = 3;
  w.jobs[0].laterStarts = {1};
  w.jobs[0].positions[1].frame.overflow = true;
  w.jobs[0].positions[1].frame.demand = 2;
  return w;
}
// Frames of 3 against a T_q of 4, so that one runs and the others wait: the third, which begins a shot, passes the second.
WorldConfig startPasses() {
  WorldConfig w = startIn("passes", 4);
  w.jobs[0].spec.streams[0].starts = {2};
  for (PositionPlan& p : w.jobs[0].positions) p.frame.estimate = 3;
  return w;
}
// An author's picture comes at any point, and takes the memory.
WorldConfig startUnderEdit() {
  WorldConfig w = startIn("edit", 1);
  w.jobs.push_back(editJob(2, 1, 1, true));
  return w;
}
// Light frames, each of 1, fill T_q and take each other's place, and the start counts as all of T_q: alone; with one
// submission more allowed ahead; and beside an edit, when that is not. From where the start and two older ones are recorded
// and T_q is full, the edit submitted and not over.
WorldConfig startHeavy(const std::string& what) {
  const bool ahead = what == "ahead", edit = what == "edit";
  const std::uint32_t full = ahead ? 3 : 2;
  WorldConfig w = startIn("heavy/" + what, 8, full + 3, full + 3);
  w.core.tq = full;
  w.core.mastersAhead = ahead || edit;
  w.jobs[0].spec.streams[0].starts = {full + 2};
  for (PositionPlan& p : w.jobs[0].positions) p.frame.estimate = 1;
  w.jobs[0].positions.back().frame.estimate = full;
  if (edit) {
    w.core.editQuietNs = 100'000;  // steps; only the action ends it
    w.jobs.push_back(editJob(2, 1, 1, true));
  }
  return w;
}
// Two streams share the backlog: another job's light frames, which come first, may not keep the start out either.
WorldConfig startHeavyOfTwo() {
  WorldConfig w = startIn("heavy/two-jobs", 8, 2, 2);
  w.core.tq = 2;
  w.jobs.insert(w.jobs.begin(), job(2, 3, 1, 0, 3));
  for (JobPlan& j : w.jobs)
    for (PositionPlan& p : j.positions) p.frame.estimate = 1;
  w.jobs[1].positions[1].frame.estimate = 2;
  return w;
}
std::vector<Action> toStartHeavy(const WorldConfig& w, std::uint32_t outstanding, std::uint32_t recorded) {
  const bool edit = w.jobs.back().late;
  const auto full = [&](const World& x, const Core& core) {
    std::uint32_t running = 0, ready = 0;
    for (const auto& s : x.subs) running += s.master && !s.final;
    for (const JobPlan& j : w.jobs)
      for (std::uint32_t p = 0; p < core.positions(j.spec.id, 0); ++p)
        ready += j.spec.cls == Class::Master && core.current(j.spec.id, 0, p) && core.phase(core.current(j.spec.id, 0, p)) == Phase::Recorded;
    return running == outstanding && ready == recorded;
  };
  const Pick pick = [&](const World& x, const Core& core, const std::vector<Action>& acts) {
    const bool come = full(x, core);
    std::size_t i = 0;
    while (i < acts.size() && (acts[i].kind == Action::Kind::Deliver || acts[i].kind == Action::Kind::Finalize || acts[i].kind == Action::Kind::EndQuiet ||
                               (acts[i].kind == Action::Kind::AddJob && !come)))
      ++i;
    return i;
  };
  const auto prefix = steer(w, pick, [&](const World& x, const Core& core) {
    return full(x, core) && (!edit || std::ranges::any_of(x.subs, [](const auto& s) { return !s.master; }));
  });
  EXPECT_TRUE(prefix) << w.name;
  return prefix.value_or(std::vector<Action>{});
}
std::vector<std::pair<WorldConfig, std::vector<Action>>> heavyStarts() {
  std::vector<std::pair<WorldConfig, std::vector<Action>>> out;
  for (const WorldConfig& w : {startHeavy("alone"), startHeavy("ahead"), startHeavy("edit"), startHeavyOfTwo()})
    out.emplace_back(w, toStartHeavy(w, std::uint32_t(w.core.tq), 3));  // light frames of 1 run, as many as T_q holds
  return out;
}
TEST(Start, LightFramesDoNotKeepItWaiting) {
  for (const auto& [w, prefix] : heavyStarts()) {
    SCOPED_TRACE(w.name);
    const Result r = run(w, prefix);
    EXPECT_TRUE(r.ok) << r.violation.substr(0, 1400);
    expectComplete(r);
    EXPECT_EQ(r.witness.ends, std::set<std::string>{w.jobs.size() > 1 ? "none;none;" : "none;"});
    EXPECT_GT(r.witness.startsRefused, 0u);
    EXPECT_GT(r.witness.startsAhead, 0u);
  }
}
TEST(Start, RefusedIsPassed) {
  for (const auto& [w, prefix] : heavyStarts()) expectRed(w, Mutation::StartRefusedIsPassed, "start: position", prefix);
}
TEST(Start, Worlds) {
  using Ends = std::set<std::string>;
  struct Case {
    WorldConfig w;
    bool lost = false, ahead = false;
    Ends ends = {"none;"};
  };
  for (const Case& c : {Case{startOverflows()}, Case{startTight(), true}, Case{startLost("revoked"), true}, Case{startLost("cancelled"), true},
                        Case{startLost("refused"), true}, Case{startLoads()}, Case{startTwice()}, Case{startGrows()},
                        Case{startPasses(), false, true}, Case{startUnderEdit(), true, false, {"none;none;"}}}) {
    SCOPED_TRACE(c.w.name);
    const Result r = run(c.w);
    EXPECT_TRUE(r.ok) << r.violation.substr(0, 1400);
    expectComplete(r);
    EXPECT_EQ(r.witness.ends, c.ends);
    if (!c.ahead) EXPECT_GT(r.witness.behindStarts, 0u);
    if (c.lost) EXPECT_GT(r.witness.startsLost, 0u);
    if (c.ahead) EXPECT_GT(r.witness.startsAhead, 0u);
  }
}
TEST(Start, Mutants) {
  expectRed(startOverflows(), Mutation::StartOpensAtOnce, "start: position 2 is made before");
  expectRed(startOverflows(), Mutation::StartOpensAtSubmit, "start: position 2 is made before");
  expectRed(startGrows(), Mutation::ExtendDropsStarts, "start: position 2 is made before");
  expectRed(startPasses(), Mutation::StartWaitsItsTurn, "start: position 1 is submitted before");
}

}  // namespace
}  // namespace palladion::render::loop::model
