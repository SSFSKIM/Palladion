// graph-check (C12 N3, M3 part 1): the arms on a GPU, one process per executor through cpp/gpu/testkit/run_battery.sh
// (ci/jobs.d/n3.toml), each device under its backend's validation and failing on a non-zero error count. Not a ctest:
// it needs a GPU, and the MacBook runs no GPU program. Its device is unmutated, under derived synchronisation (and once
// under the oracle and twice under the poison mode, as cross-checks, over the arms' own acceptance runs), and every
// GraphCheck case first asserts from the device that it validates.
//
// GraphCost.* (PALLADION_GRAPH_COST=1, without validation) times what the owner's rule asks figures for: indicative and
// untimed by the gate's rules (no tools/measure), each line naming the validation the device reports.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <string>

#include "arms.h"
#include "evidence.h"
#include "memory_arms.h"
#include "reuse_arms.h"
#include "salt.h"
#ifdef __APPLE__
#include "library_from_data.h"
#include "text_to_library.h"
#endif
#include "graph_open.h"
#include "palladion/gpu/testkit.h"
#include "palladion/shaders/pld_graph_probe_free_shaders.h"
#include "palladion/shaders/pld_graph_probe_shaders.h"
#include "palladion/shaders/pld_graph_shaders.h"

namespace palladion::graph::check {
namespace {

namespace testkit = palladion::gpu::testkit;

/// The validation every GraphCheck case runs under, read from the device itself (gpu.h's ValidationState) before
/// anything runs on it: what testkit's options ask for on every executor in check mode (Vulkan's Khronos layer; on
/// Metal its debug layer and shader validation, both, or no device opens), so that a case cannot pass on a device that
/// validates nothing.
::testing::AssertionResult validated(const gpu::Device& d) {
  if (!graphCheckOptions().validation)
    return ::testing::AssertionFailure() << "graph-check's cases run under validation, and this process asks for none "
                                            "(PALLADION_GPU_NO_VALIDATION is set, or on Metal PALLADION_GPU_API_VALIDATION_ONLY)";
  const gpu::ValidationState v = d.validationState();
  if (!v.api) return ::testing::AssertionFailure() << "the " << testkit::executor() << " device reports no API validation ("
                                                   << v.detail << ")";
  if (testkit::executor() == "metal" && !v.shader)
    return ::testing::AssertionFailure() << "the Metal device reports no shader validation (" << v.detail << ")";
  return ::testing::AssertionSuccess();
}

Exec exec(gpu::Device& d) {
  std::string e;
  std::optional<Exec> x = make_exec(d, true, {}, &e);
  EXPECT_TRUE(x) << e;
  if (!x) return {};
  return *x;
}

#define PLD_ARM(name, fn)                                  \
  TEST(GraphCheck, name) {                                 \
    PLD_GRAPH_OPEN(d, graphCheckOptions());                \
    ASSERT_TRUE(validated(*d));                            \
    testkit::writeManifest(*d);                            \
    {                                                      \
      const Exec ex = exec(*d);                            \
      if (ex.device) fn(ex);                               \
    }                                                      \
    EXPECT_TRUE(testkit::noErrors(*d));                    \
  }

PLD_ARM(Shutter, shutter_arm)
PLD_ARM(Fusion, fusion_arm)
PLD_ARM(Insertion, insertion_arm)
PLD_ARM(IdentityGroup, identity_arm)
PLD_ARM(FitCheck, fit_arm)
PLD_ARM(Roots, roots_arm)
PLD_ARM(EntityRule, entity_arm)
PLD_ARM(Tuning, tuning_arm)

// L8 at the author's sizes: 1440p and 4K (arms.h, runs).
// With them the cut-Write rule on real kernels at the picture's size: a whole Write dispatch_ns cuts into chunks, its
// scratch shared under reuse, equal bytes with reuse off under two per-lifetime fills (cut_write_arm).
void runs_at_sizes(const Exec& ex) {
  runs_arm(ex, {{2560, 1440}, {3840, 2160}});
  cut_write_arm(ex);
}
PLD_ARM(Runs, runs_at_sizes)

PLD_ARM(ChunksAsLongAsTheirWorkAllows, uneven_arm)

PLD_ARM(DefinedByAnother, defined_arm)

PLD_ARM(TableAPassWritesAsItIsRecorded, table_arm)

PLD_ARM(ProductsMadeAheadOfTheirFrame, only_arm)

PLD_ARM(AFrameWithoutAnOwnSlot, absent_arm)

PLD_ARM(WhatIsFoundThroughAnAddress, holds_arm)

// And where the device fills what lies in a slot outside its declared uses, by each of two patterns.
TEST(GraphCheck, WhatIsFoundThroughAnAddressAsTheLivesAreFilled) {
  for (const std::uint32_t pattern : {0xDEADBEEFu, 0x3E800001u}) {
    gpu::DeviceOptions o = graphCheckOptions();
    o.fillLives = pattern;
    PLD_GRAPH_OPEN(d, o);
    if (graphCheckOptions().backend != gpu::Backend::Vulkan) GTEST_SKIP() << "Vulkan alone fills the lives";
    const Exec ex = exec(*d);
    if (ex.device) holds_arm(ex, true);
    EXPECT_TRUE(testkit::noErrors(*d));
  }
}

// The recycling row's GPU cells (recycle_cells.h) on real kernels: recycled against staged at zero tolerance, the
// overflows at the first and the last step retried, recycling applied in every attempt (recycle_arm).
void recycle_cells(const Exec& ex) { recycle_arm(ex); }
PLD_ARM(Recycle, recycle_cells)

// The same cells with every view published and hosted by the frame's unit, against the views kept (hosted_arm).
void hosted_cells(const Exec& ex) { hosted_arm(ex); }
PLD_ARM(HostedProducts, hosted_cells)

// What is needed of a view, on the same cells: a view that leaves the rest unwritten changes no byte under a fold that
// states what it reads, and under one that states less the per-lifetime fill shows every pixel it lied about
// (needed_arm).
void needed_cells(const Exec& ex) { needed_arm(ex); }
PLD_ARM(NeededAndALyingReader, needed_cells)

// Part 2 (reuse_arms.h): a reader's bytes with a shared product read in each of the layer's three states, published, kept
// and fused, and kept and unfused, for every fused form across one; and frames that read other frames' products.
void reuse_cases(const Exec& ex) { reuse_arm(ex); }
PLD_ARM(ReuseEqualsRenderingAgain, reuse_cases)
void other_frames(const Exec& ex) { other_frames_arm(ex); }
PLD_ARM(OtherFrames, other_frames)

// The bound on one dispatch (case f): each dispatch's GPU interval against its estimate, at 1440p and 4K. Every case
// here runs under validation, so this one records each ratio and judges none (dispatch_timing.h); the judged form is
// graph-cost's GraphCost.TimestampsAgainstEstimates, unvalidated.
void timestamps_at_sizes(const Exec& ex) { timestamps_arm(ex, {{2560, 1440}, {3840, 2160}}); }
PLD_ARM(TimestampsAgainstEstimates, timestamps_at_sizes)

// Every pointwise kind alone against the CPU's model, word for word (arms.h): required, on the real kernels.
TEST(GraphCheck, PointwiseKindsEqualTheModel) {
  PLD_GRAPH_OPEN(d, graphCheckOptions());
  ASSERT_TRUE(validated(*d));
  {
    const Exec ex = exec(*d);
    ASSERT_TRUE(ex.device);
    ASSERT_TRUE(ex.kernels) << "the model comparison needs the real kernels";
    const std::map<std::string, bool> model = pointwise_against_model(ex, testkit::executor());
    EXPECT_EQ(model.size(), 9u);
    for (const auto& [run_name, eq] : model) EXPECT_TRUE(eq) << testkit::executor() << ", " << run_name;
  }
  EXPECT_TRUE(testkit::noErrors(*d));
}

// Recorded, failing nothing but a run that does not run: whether the target's own pack and unpack give the unfused
// chain's bytes, per form, printed and written to the artifacts (<executor>/hardware-rounding.txt).
TEST(GraphCheck, HardwareRoundingRecorded) {
  PLD_GRAPH_OPEN(d, graphCheckOptions());
  ASSERT_TRUE(validated(*d));
  {
    const Exec ex = exec(*d);
    if (ex.device) {
      const std::string report = hardware_rounding_record(ex);
      if (const std::string dir = testkit::artifacts(); !dir.empty())
        std::ofstream(dir + "/hardware-rounding.txt") << "executor " << testkit::executor() << "\n" << report;
    }
  }
  EXPECT_TRUE(testkit::noErrors(*d));
}

// The evidence records (evidence.h), recorded and failing nothing but a probe that does not run: the contraction and
// fma lines (whether the unmarked a*b+c was contracted, whether an explicit fma rounded once, whether the pinned a*b+c
// is the twice-rounded word) and the store lines (the direction of a compute kernel's image store and of a fragment
// store to binary16 and 8-bit textures, and whether the device keeps the binary16 cast pair). Printed and written to
// <executor>/pin-evidence.txt, beside N2's manifest (which this case does not touch).
TEST(GraphCheck, PinEvidenceRecorded) {
  PLD_GRAPH_OPEN(d, graphCheckOptions());
  ASSERT_TRUE(validated(*d));
  {
    std::string pinned_error, free_error, store_error, fragment_error;
    const std::vector<std::uint32_t> pinned = run_probe(*d, palladion::graph::probe::probe(), {}, &pinned_error);
    const std::vector<std::uint32_t> free = run_probe(*d, palladion::graph::probe_free::probe(), {}, &free_error);
    const std::vector<std::uint32_t> stores =
        run_store_probe(*d, palladion::graph::probe::store_probe(), {}, &store_error);
    const std::vector<std::uint32_t> fragment =
        run_fragment_probe(*d, palladion::graph::probe::store_probe(), {}, &fragment_error);
    EXPECT_EQ(pinned_error, "");
    EXPECT_EQ(free_error, "");
    EXPECT_EQ(store_error, "");
    EXPECT_EQ(fragment_error, "");
    const bool metal = d->deviceClass() == gpu::DeviceClass::AppleTile;
    const std::string cls = gpu::className(d->deviceClass());
    std::string record;
    if (!pinned.empty() && !free.empty()) record += pin_evidence(testkit::executor(), cls, metal, pinned, free);
    const std::span<const std::uint32_t> all(stores);
    record += store_evidence(testkit::executor(), cls, metal, all.size() == 32 ? all.first(16) : all.first(0),
                             all.size() == 32 ? all.subspan(16) : all.first(0), fragment);
    std::printf("%s(recorded, failing nothing)\n", record.c_str());
    if (const std::string dir = testkit::artifacts(); !dir.empty())
      std::ofstream(dir + "/pin-evidence.txt") << "executor " << testkit::executor() << "\n" << record;
  }
  EXPECT_TRUE(testkit::noErrors(*d));
}

// Required: the device's 8-bit code and value, through the forms' functions as the shipped kernels call them, equal the
// CPU model's (two binary32 roundings, the scale and the half's add) at the binary32 neighbours of every half-code
// point, where the code depends on each rounding: so "the device's multiply and add are IEEE binary32 there" is checked
// per executor, not assumed. The model differs from exact round-half-up at 128 binary32 values in [0, 1] (check_test's
// Unorm8EncodeAtEveryHalfCodePoint); the device must differ exactly as it does.
TEST(GraphCheck, Unorm8EncodeEqualsTheModel) {
  PLD_GRAPH_OPEN(d, graphCheckOptions());
  ASSERT_TRUE(validated(*d));
  {
    const std::vector<float> in = unorm8_boundary_inputs();
    std::string error;
    const std::vector<std::uint32_t> w = run_unorm8_probe(*d, palladion::graph::shaders::unorm8_check(), in, {}, &error);
    ASSERT_EQ(error, "");
    const std::string bad = unorm8_mismatches(in, w);
    EXPECT_EQ(bad, "") << "the device's 8-bit encode is not the model's";
    std::size_t off_exact = 0;
    for (float x : in) off_exact += unorm8_code(x) != unorm8_code_exact(x);
    if (bad.empty())
      std::printf("graph-check unorm8 encode, %s: the device's code and value equal the model's at all %zu binary32 "
                  "neighbours of the 255 half-code points (%zu of them off exact round-half-up, as the model is)\n",
                  testkit::executor().c_str(), in.size(), off_exact);
  }
  EXPECT_TRUE(testkit::noErrors(*d));
}

// The acceptance runs' captures and part 2's, then the 8-bit encode's words (Unorm8EncodeEqualsTheModel's inputs and
// helper): the oracle and poison passes cross-check every required case.
testkit::Case whole_job(bool reuse_scratch = true, std::uint32_t lifetime_fill = 0, bool placed = false) {
  return [reuse_scratch, lifetime_fill, placed](gpu::Device& d) {
    EXPECT_TRUE(validated(d));
    Exec ex = exec(d);
    if (!ex.device) return testkit::Captures{};
    ex.reuse_scratch = reuse_scratch;
    ex.lifetime_fill = lifetime_fill;
    ex.placed_by_lifetime = placed;
    const std::uint64_t shared = slotsThatShared();
    testkit::Captures out = job_captures(ex);
    // The oracle's submit waits for its own delivery, so nothing is in flight there (reuse.h, Bench::submit_waits).
    const bool submit_waits = testkit::fullBarriers(d) != 0;
    reuse_arm(ex, submit_waits, &out);
    other_frames_arm(ex, submit_waits, &out);
    const std::vector<float> in = unorm8_boundary_inputs();
    std::string error;
    const std::vector<std::uint32_t> w = run_unorm8_probe(d, palladion::graph::shaders::unorm8_check(), in, {}, &error);
    EXPECT_EQ(error, "");
    EXPECT_EQ(unorm8_mismatches(in, w), "") << "the device's 8-bit encode is not the model's";
    std::vector<std::uint8_t> bytes(w.size() * 4);
    if (!w.empty()) std::memcpy(bytes.data(), w.data(), bytes.size());
    out.push_back(std::move(bytes));
    // Where the device's slots may share memory, a job in which none does shows nothing of it.
    const bool may = d.options().shareMemory;
    if (may) EXPECT_GT(slotsThatShared(), shared) << "no slot of the job shared memory";
    std::printf("graph-check whole job, reuse %s: %llu slots shared memory (the device's slots %s)\n",
                placed ? "of recycled groups alone" : reuse_scratch ? "on" : "off",
                (unsigned long long)(slotsThatShared() - shared), may ? "may" : "lie apart");
    return out;
  };
}

// graph-cost's salted copy (salt.h) meets this job's validation before graph-cost runs it unvalidated: the class
// patched at load with a fixed salt (so the case is the same every run), every salted pipeline made and dispatched
// once through the runs the cost launches use (the acceptance runs and the coverage runs), and what they wrote equal,
// by digest, to what the unsalted class writes over the same runs. A validated process uses Apple's separate
// validation part of its shader cache, so nothing this case compiles warms what graph-cost's arms measure.
TEST(GraphCheck, SaltedCopyUnderValidation) {
  constexpr std::uint32_t kFixedSalt = 0xF0C0FFEEu;
  PLD_GRAPH_OPEN(d, graphCheckOptions());
  ASSERT_TRUE(validated(*d));
  {
    std::string e;
    const std::shared_ptr<const RegistrySnapshot> salted_snapshot = salted_world(kFixedSalt, &e);
    ASSERT_TRUE(salted_snapshot) << e;
    std::size_t salted = 0;
    const std::vector<PipelineDecl> decls = warm_declarations(*salted_snapshot, *d);
    for (const PipelineDecl& p : decls)
      std::visit([&](const auto& x) { salted += x.module->id.find("~saltf0c0ffee") != std::string::npos ? 1 : 0; }, p);
    EXPECT_EQ(salted, decls.size()) << "pipelines of the salted class on unsalted code";
    const Exec plain = exec(*d);
    ASSERT_TRUE(plain.device);
    Exec sx;
    sx.device = d.get();
    sx.kernels = true;
    sx.registry = salted_snapshot;
    sx.pipelines = Pipelines::warm(*salted_snapshot, *d, nullptr, &e);
    ASSERT_TRUE(sx.pipelines) << e;
    const Dispatched u = dispatch_every(plain), v = dispatch_every(sx);
    EXPECT_EQ(u.error, "");
    EXPECT_EQ(v.error, "");
    EXPECT_EQ(v.held, u.held);
    EXPECT_EQ(v.distinct, sx.pipelines->created());  // what two items declare alike is made once
    EXPECT_EQ(v.by_all, v.held);
    EXPECT_TRUE(v.undispatched.empty()) << v.undispatched.size() << " salted pipelines no run dispatched";
    EXPECT_EQ(v.digest, u.digest) << "the salted class wrote other bytes than the shipped one";
    // Each run's digest, in run order, with its kinds and whether a hardware-rounding kind (the target's own pack) ran,
    // so two executors' logs compare line by line; the salted run must equal the shipped one on this executor.
    // Whether each pointwise run equals the CPU's model, for its line: read, not asserted (PointwiseKindsEqualTheModel
    // asserts it, once).
    const std::map<std::string, bool> model = pointwise_against_model(plain, testkit::executor(), false);
    ASSERT_EQ(v.runs.size(), u.runs.size());
    for (std::size_t i = 0; i < u.runs.size(); ++i) {
      const Dispatched::RunDigest &a = u.runs[i], &b = v.runs[i];
      EXPECT_EQ(b.name, a.name);
      EXPECT_EQ(b.digest, a.digest) << a.name << ": the salted run wrote other bytes than the shipped one";
      std::string kinds;
      for (const std::string& k : a.kinds) kinds += (kinds.empty() ? "" : ",") + k;
      const auto m = model.find(a.name);
      const std::string vs_model =
          m == model.end() ? "" : m->second ? ", equal to the CPU model" : ", NOT equal to the CPU model";
      std::printf("graph-check run digest %zu/%zu %s (%s run): %016llx, salted %s%s; %s; kinds %s\n", i + 1,
                  u.runs.size(), a.name.c_str(), a.coverage ? "coverage" : "acceptance",
                  (unsigned long long)a.digest, b.digest == a.digest ? "equal" : "DIFFERS", vs_model.c_str(),
                  a.hardware ? "hardware rounding (the target's own pack)" : "no hardware-rounding kind",
                  kinds.c_str());
    }
    std::printf("graph-check salted copy under validation, salt 0x%08x: %zu of %zu pipelines salted, %zu dispatched; "
                "digest %016llx, the shipped class's %016llx\n",
                kFixedSalt, salted, decls.size(), v.by_all, (unsigned long long)v.digest, (unsigned long long)u.digest);
#ifdef __APPLE__
    // graph-cost's text-to-library step alone (text_to_library.h), on Metal: the same function on the same salt, under
    // this process's validation, makes every module's library with no error before graph-cost runs it unvalidated.
    if (testkit::executor() == "metal") {
      const auto mods = salted_modules(kFixedSalt, &e);
      ASSERT_EQ(mods.size(), 12u) << e;
      const TextToLibrary r = text_to_library(mods);
      EXPECT_EQ(r.error, "");
      EXPECT_EQ(r.libraries, mods.size());
      std::printf("graph-check text to library alone under validation, salt 0x%08x: %zu of %zu modules' libraries made\n",
                  kFixedSalt, r.libraries, mods.size());
      // graph-cost's offline route under the same validation: the libraries run_graph_check.sh compiled for this salt
      // before the battery, one set per setting it was given, each loaded from data (library_from_data.h) on a device
      // of its own with no error and every entry present. A setting the compiler refused prints its refusal and fails
      // nothing (the script fails the run when the default setting is refused); no directory handed in (the script's
      // tools check found no Metal compiler) prints that and runs nothing.
      if (const char* root = std::getenv("PALLADION_GRAPH_CHECK_METALLIB_DIR"); root && *root) {
        const auto read = [&](const std::string& path) {
          std::ifstream f(path);
          std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
          while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
          return text;
        };
        char want[16];
        std::snprintf(want, sizeof want, "%08x", kFixedSalt);
        ASSERT_EQ(read(std::string(root) + "/salt"), want) << "the offline libraries were compiled for another salt";
        std::ifstream list(std::string(root) + "/settings");
        std::size_t settings = 0;
        for (std::string setting; std::getline(list, setting);) {
          if (setting.empty()) continue;
          ++settings;
          const std::string dir = std::string(root) + "/" + setting;
          const std::string refused = read(dir + "/refused");
          if (!refused.empty()) {
            std::printf("graph-check library from data under validation, salt 0x%08x, setting %s: the compiler refused "
                        "the setting (%s); not loaded\n", kFixedSalt, setting.c_str(), refused.c_str());
            continue;
          }
          const auto bytes = read_metallibs(dir, mods, &e);
          ASSERT_EQ(bytes.size(), mods.size()) << "setting " << setting << ": " << e;
          const DataToLibrary l = data_to_library(mods, bytes);
          EXPECT_EQ(l.error, "") << "setting " << setting;
          EXPECT_EQ(l.libraries, mods.size()) << "setting " << setting;
          std::printf("graph-check library from data under validation, salt 0x%08x, setting %s: %zu of %zu modules' "
                      "metallibs loaded, every entry present\n", kFixedSalt, setting.c_str(), l.libraries, mods.size());
        }
        EXPECT_GT(settings, 0u) << "the offline-library directory names no setting";
      } else {
        std::printf("graph-check library from data under validation: no offline libraries handed in (the job's tools "
                    "check found no Metal compiler, and said so); not run\n");
      }
    }
#endif
  }
  EXPECT_TRUE(testkit::noErrors(*d));
}

// graph-cost's threaded arm met under validation (C12's writer's rule: the threaded warming runs unvalidated on no
// executor where it has not passed validated): the salted class created by the cost arm's own pool (salt.h's
// create_on_pool) on 4 and on 8 threads, each size on a fixed salt of its own that SaltedCopyUnderValidation does not
// use, so each pool compiles code this process has not made. Every thread completes, no pipeline is refused, the 36
// are distinct, the device is validated and counts no backend error; then, as the cost arm does, the same snapshot is
// warmed in process and dispatched through the job's and the coverage runs, to the shipped class's digest. A
// correctness meeting: its times mean nothing (validation instruments every pipeline; Apple's cache keeps a part of
// its own for validated processes, and a fixed salt is warm there from the second run on).
TEST(GraphCheck, SaltedClassOnAPoolUnderValidation) {
  PLD_GRAPH_OPEN(d, graphCheckOptions());
  ASSERT_TRUE(validated(*d));
  {
    const Exec plain = exec(*d);
    ASSERT_TRUE(plain.device);
    const Dispatched shipped = dispatch_every(plain);
    ASSERT_EQ(shipped.error, "");
    for (const auto& [threads, salt] : {std::pair<std::uint32_t, std::uint32_t>{4, 0xF0C0FFE4u}, {8, 0xF0C0FFE8u}}) {
      std::string e;
      const std::shared_ptr<const RegistrySnapshot> snapshot = salted_world(salt, &e);
      ASSERT_TRUE(snapshot) << e;
      const std::vector<PipelineDecl> decls = warm_declarations(*snapshot, *d);
      std::size_t salted = 0;
      for (const PipelineDecl& p : decls)
        std::visit([&](const auto& x) { salted += x.module->id.find("~salt") != std::string::npos ? 1 : 0; }, p);
      EXPECT_EQ(salted, decls.size()) << "pipelines of the salted class on unsalted code";
      const Pool pool = create_on_pool(*d, decls, threads);
      EXPECT_EQ(pool.refused, 0u) << threads << " threads: pipelines the device refused";
      EXPECT_EQ(pool.distinct, decls.size()) << threads << " threads: the pool was handed one pipeline object twice";
      EXPECT_TRUE(testkit::noErrors(*d)) << threads << " threads: backend errors after the pool";
      Exec sx;
      sx.device = d.get();
      sx.kernels = true;
      sx.registry = snapshot;
      sx.pipelines = Pipelines::warm(*snapshot, *d, nullptr, &e);
      ASSERT_TRUE(sx.pipelines) << e;
      const Dispatched v = dispatch_every(sx);
      EXPECT_EQ(v.error, "");
      EXPECT_TRUE(v.undispatched.empty()) << v.undispatched.size() << " pipelines no run dispatched";
      EXPECT_EQ(v.digest, shipped.digest) << threads << " threads: the salted class wrote other bytes than the shipped";
      const std::size_t modules = distinct_modules(decls);
      std::printf("graph-check salted class on a pool of %u threads under validation, salt 0x%08x: %zu of %zu "
                  "pipelines made, %zu refused, %zu distinct; module compiles: unknown%s; the same snapshot warmed "
                  "again in process and dispatched, digest %016llx, the shipped class's %016llx (a correctness "
                  "meeting: its time is not reported, since validation instruments every pipeline)\n",
                  threads, salt, decls.size() - pool.refused, decls.size(), pool.refused, pool.distinct,
                  testkit::executor() == "metal"
                      ? (", between " + std::to_string(modules) + " and " + std::to_string(decls.size()) +
                         ": the layer's memo checks under its lock and compiles outside it").c_str()
                      : "",
                  (unsigned long long)v.digest, (unsigned long long)shipped.digest);
    }
  }
  EXPECT_TRUE(testkit::noErrors(*d));
}

// graph-cost's memory arms met under validation (memory_arms.h; the standing rule: new GPU work passes validated on an
// executor before it runs there unvalidated): every graph GraphCostMemory.* times, at its own size, once each, on a
// validated device in the poison mode (every product filled with the pattern when it is bound, so a pass that read
// rows no pass wrote, a strip's missing halo, cannot read a stale copy of the right bytes). Each line's forms write the
// same bytes, edges included: cycled over two, over three and new products; banded with its halo and the whole frame;
// and each of the first-touch arm's distinct outputs is the same-buffer form's output. A device per line, as the cost
// arm opens them.
TEST(GraphCheck, MemoryArmsWriteTheSameBytes) {
  gpu::DeviceOptions o = graphCheckOptions();
  o.poison = true;
  for (const memory::Line& l : memory::lines()) {
    const memory::Plan& p0 = l.forms.front();
    const std::string line = l.arm + " " + std::to_string(p0.w) + "x" + std::to_string(p0.h) +
                             (l.arm == "first touch" ? "" : p0.width == memory::Width::H16 ? " binary16" : " binary32");
    PLD_GRAPH_OPEN(d, o);
    ASSERT_TRUE(validated(*d));
    {
      const memory::Kernels k = memory::kernels(*d);
      ASSERT_EQ(k.error, "");
      std::vector<memory::Ran> ran;
      for (const memory::Plan& p : l.forms) {
        ran.push_back(memory::run(*d, k, p));
        ASSERT_EQ(ran.back().error, "") << line;
        ASSERT_EQ(ran.back().outputs.size(), p.outputs.size()) << line << " " << p.form;
      }
      const std::vector<std::uint8_t>& want = ran.front().outputs.front();
      ASSERT_FALSE(want.empty()) << line;
      std::size_t compared = 0;
      for (std::size_t i = 0; i < ran.size(); ++i)
        for (std::size_t j = 0; j < ran[i].outputs.size(); ++j) {
          const std::vector<std::uint8_t>& got = ran[i].outputs[j];
          ASSERT_EQ(got.size(), want.size()) << line << " " << l.forms[i].form;
          const auto at = std::mismatch(got.begin(), got.end(), want.begin()).first;
          EXPECT_TRUE(at == got.end()) << line << ": " << l.forms[i].form << " output " << j << " differs from "
                                       << p0.form << "'s at byte " << (at - got.begin()) << " (row "
                                       << (at - got.begin()) / (want.size() / p0.h) << ")";
          ++compared;
        }
      std::string forms;
      for (std::size_t i = 0; i < l.forms.size(); ++i) {
        forms += (i ? ", " : "") + l.forms[i].form;
        if (l.forms[i].form == "banded")
          forms += " (" + std::to_string(l.forms[i].strips) + " strips, halo " + std::to_string(l.forms[i].halo) + ")";
      }
      std::printf("graph-check memory arms under validation and the poison mode, %s: %s; %zu outputs compared, the "
                  "same bytes as %s's (digest %016llx)\n",
                  line.c_str(), forms.c_str(), compared, p0.form.c_str(), (unsigned long long)ran.front().digest);
      std::fflush(stdout);
    }
    EXPECT_TRUE(testkit::noErrors(*d)) << line;
  }
}

// The whole job once under the layer's oracle mode against derived synchronisation: equal bytes.
TEST(GraphCheck, TheWholeJobUnderTheOracle) {
  { PLD_GRAPH_OPEN(probe, graphCheckOptions()); }  // a device opens, or the case skips (fails where one is required)
  EXPECT_TRUE(pinnedDerivedEqualsOracle(whole_job()));
}

// The whole job as the frame loop's instances are made where the device's slots share memory
// (InstanceContext::placed_by_lifetime): each temporary keeps a slot of its own, and the device places them. Equal bytes
// to the job whose slots the graph itself reuses, under both per-lifetime fills, and to the job's under the layer's
// oracle mode.
TEST(GraphCheck, TheWholeJobPlacedByLifetime) {
  {
    PLD_GRAPH_OPEN(d, graphCheckOptions());
    if (!d->options().shareMemory) GTEST_SKIP() << "the device's slots lie apart";
    const auto reused = whole_job()(*d);
    ASSERT_FALSE(reused.empty());
    for (const std::uint32_t fill : {0u, 1u, 2u})
      EXPECT_EQ(testkit::difference(reused, whole_job(true, fill, true)(*d)), "") << "placed by lifetime, fill " << fill;
    EXPECT_TRUE(testkit::noErrors(*d));
  }
  EXPECT_TRUE(pinnedDerivedEqualsOracle(whole_job(true, 0, true)));
}

// Poison at bind reaches only a byte slot's first lifetime, and no texture. Compare separate slots across both patterns,
// and require pooled captures to match the separate ones byte for byte under each pattern (comparison b). The pooled job
// runs under the per-lifetime fill (InstanceContext::lifetime_fill), which fills each lifetime of a reused slot and of a
// frame-local texture before its first Write, twice with different fills, and its bytes must not depend on the fill
// (comparison a): a pass that reads a word its own lifetime never wrote (a false lifetime-local declaration, or a
// Write-first pass that writes fewer words or texels than it declares) shows there, where the bind poison does not see
// it.
TEST(GraphCheck, TheWholeJobUnderThePoison) {
  { PLD_GRAPH_OPEN(probe, graphCheckOptions()); }  // a device opens, or the case skips (fails where one is required)
  bool equal = false;
  const auto compare = [](gpu::Device& d) {
    auto separate = whole_job(false)(d);
    const auto pooled = whole_job(true, 1)(d);
    const auto refilled = whole_job(true, 2)(d);
    EXPECT_EQ(testkit::difference(separate, pooled), "") << "scratch reuse changed the job's bytes";
    EXPECT_EQ(testkit::difference(pooled, refilled), "")
        << "the job's bytes depend on the per-lifetime fill: a pass read a word its lifetime never wrote";
    return separate;
  };
  EXPECT_TRUE(pinnedPoisonRuns(compare, equal));
  EXPECT_TRUE(equal) << "the job's bytes depend on the poison pattern";
}

// The per-lifetime fill's negative control (g.lifetime.false: a false lifetime-local declaration, reading a record its
// lifetime never wrote): its bytes under two fills, reuse on, must differ, or the fill could not catch what it is for.
// The positive (g.lifetime) runs in the whole job above, equal under both fills and to reuse off.
TEST(GraphCheck, TheLifetimeFillCatchesAFalseDeclaration) {
  PLD_GRAPH_OPEN(d, graphCheckOptions());
  ASSERT_TRUE(validated(*d));
  {
    const Exec base = exec(*d);
    ASSERT_TRUE(base.device);
    ASSERT_TRUE(base.kernels) << "the comparison needs the real kernels";
    std::string error;
    Exec ex = lifetime_exec(base, &error);
    ASSERT_TRUE(ex.pipelines) << error;
    const check::Run r = lifetime_run(true);
    std::vector<std::vector<std::uint8_t>> under[2];
    for (const std::uint32_t fill : {1u, 2u}) {
      ex.lifetime_fill = fill;
      const Outcome o = execute(ex, r);
      ASSERT_EQ(o.error, "") << r.name;
      for (const Capture& c : o.captures) under[fill - 1].push_back(c.bytes);
    }
    ASSERT_FALSE(under[0].empty()) << r.name;
    EXPECT_NE(testkit::difference(under[0], under[1]), "")
        << r.name << " (g.lifetime.false): its bytes are the same under two per-lifetime fills, so comparison (a) cannot "
                     "catch the record it reads and never wrote";
  }
  EXPECT_TRUE(testkit::noErrors(*d));
}

}  // namespace
}  // namespace palladion::graph::check
