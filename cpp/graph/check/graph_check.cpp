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
#include <map>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>

#include "arms.h"
#include "evidence.h"
#include "palladion/gpu/testkit.h"
#include "palladion/shaders/pld_graph_probe_free_shaders.h"
#include "palladion/shaders/pld_graph_probe_shaders.h"
#include "palladion/shaders/pld_graph_shaders.h"

namespace palladion::graph::check {
namespace {

namespace testkit = palladion::gpu::testkit;

/// The validation every GraphCheck case runs under, read from the device itself (gpu.h's ValidationState) before
/// anything runs on it: what testkit::options() asks for on every executor in check mode (Vulkan's Khronos layer; on
/// Metal its debug layer and shader validation, both, or no device opens), so that a case cannot pass on a device that
/// validates nothing.
::testing::AssertionResult validated(const gpu::Device& d) {
  if (!testkit::options().validation)
    return ::testing::AssertionFailure() << "graph-check's cases run under validation, and this process asks for none "
                                            "(PALLADION_GPU_NO_VALIDATION or PALLADION_GPU_API_VALIDATION_ONLY is set)";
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
    PLD_GPU_OPEN(d, testkit::options());                   \
    ASSERT_TRUE(validated(*d));                            \
    testkit::writeManifest(*d);                            \
    {                                                      \
      const Exec ex = exec(*d);                            \
      if (ex.device) fn(ex);                               \
    }                                                      \
    EXPECT_TRUE(testkit::noErrors(*d));                    \
  }

// Private spike: same synthetic signal, same final RGBA32F readback in each arm.
TEST(StreamCost, Compare) {
  auto opts = testkit::options();
  opts.submissionTiming = true;
  PLD_GPU_OPEN(d, opts);
  ASSERT_TRUE(testkit::unvalidated(*d));
  std::printf("native %s %s\n", testkit::executor().c_str(),testkit::validationTag(*d).c_str());
  auto ex = exec(*d);
  Registry reg(*world());
  register_shutter(reg);
  ex.registry = reg.freeze();
  std::string err;
  ex.pipelines = Pipelines::warm(*ex.registry, *d, ex.pipelines.get(), &err);
  ASSERT_TRUE(ex.pipelines) << err;
  for (unsigned width : {1920u,3840u}) for (unsigned steps : {1u,8u}) {
    std::vector<std::string> arms = steps == 1 ? std::vector<std::string>{"stored","singleton"} :
      std::vector<std::string>{"stored","ordered","reuse","stream","local"};
    std::vector<unsigned char> ref;
    std::map<std::string,std::vector<double>> times;
    std::map<std::string,std::uint64_t> reservations;
    for (unsigned round=0;round<11;round++) {
      std::rotate(arms.begin(),arms.begin()+1,arms.end());
      for (auto& arm:arms) {
        check::Run r;
        r.name=arm;
        r.width=width;
        r.height=width*9/16;
        r.shutter_steps=steps;
        r.reuse_scratch=arm=="reuse"||arm=="stream";
        r.threads=false;
        const bool fused=arm=="singleton" || arm=="local";
        r.tuning={{"unfused", !fused},{"lists_per_frame",1},{"stream_steps",arm=="stream"||arm=="ordered"}};
        r.build=[&](const RegistrySnapshot& reg) {
          GraphBuilder b(reg);
          std::vector<Input> layers;
          for(unsigned i=0;i<steps;i++) layers.push_back(Input::of(b.add("g.layers",{Value::u32(i*5%steps)})));
          const auto p=b.add("g.shutter",{}, {layers});
          b.picture(p);
          b.root(RootKind::Output,b.add("g.encode",{},{{Input::of(p)}}));
          return b.build();
        };
        const auto o=execute(ex,r);
        ASSERT_TRUE(o.error.empty()) << o.error;
        ASSERT_EQ(o.chains.size(),fused?1u:0u);
        ASSERT_EQ(o.count(".resolve"),fused?0u:steps);
        ASSERT_EQ(o.own_textures,fused?0u:r.reuse_scratch?1u:steps);
        ASSERT_EQ(o.segments,1u);
        ASSERT_EQ(o.units,1u);
        ASSERT_EQ(o.captures.size(),1u);
        const auto& bytes=o.captures.front().bytes;
        ASSERT_EQ(bytes.size(),width*r.height*16ull);
        if(ref.empty())ref=bytes;
        ASSERT_TRUE(ref==bytes) << arm;
        ASSERT_GT(o.gpu_ns,0u);
        if(round)times[arm].push_back(o.gpu_ns*1e-6);
        reservations[arm]=o.reserved;
      }
    }
    for(auto& [arm,t]:times){
      std::sort(t.begin(),t.end());
      std::printf("shutter-cost %u %u %-9s reserved %llu gpu-ms %.4f [%.4f,%.4f] identical\n",
        width,steps,arm.c_str(),(unsigned long long)reservations[arm],(t[4]+t[5])/2,t.front(),t.back());
    }
  }
  EXPECT_TRUE(testkit::noErrors(*d));
}

PLD_ARM(Shutter, shutter_arm)
PLD_ARM(Fusion, fusion_arm)
PLD_ARM(Insertion, insertion_arm)
PLD_ARM(IdentityGroup, identity_arm)
PLD_ARM(Roots, roots_arm)
PLD_ARM(EntityRule, entity_arm)
PLD_ARM(Tuning, tuning_arm)

// Every pointwise kind alone against the CPU's model, word for word (arms.h): required, on the real kernels.
TEST(GraphCheck, PointwiseKindsEqualTheModel) {
  PLD_GPU_OPEN(d, testkit::options());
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
  PLD_GPU_OPEN(d, testkit::options());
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
  PLD_GPU_OPEN(d, testkit::options());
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
  PLD_GPU_OPEN(d, testkit::options());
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

// The acceptance runs' captures, then the 8-bit encode's words (Unorm8EncodeEqualsTheModel's inputs and helper): the
// oracle and poison passes cross-check every required case.
testkit::Case whole_job() {
  return [](gpu::Device& d) {
    EXPECT_TRUE(validated(d));
    const Exec ex = exec(d);
    if (!ex.device) return testkit::Captures{};
    testkit::Captures out = job_captures(ex);
    const std::vector<float> in = unorm8_boundary_inputs();
    std::string error;
    const std::vector<std::uint32_t> w = run_unorm8_probe(d, palladion::graph::shaders::unorm8_check(), in, {}, &error);
    EXPECT_EQ(error, "");
    EXPECT_EQ(unorm8_mismatches(in, w), "") << "the device's 8-bit encode is not the model's";
    std::vector<std::uint8_t> bytes(w.size() * 4);
    if (!w.empty()) std::memcpy(bytes.data(), w.data(), bytes.size());
    out.push_back(std::move(bytes));
    return out;
  };
}

// The whole job once under the layer's oracle mode against derived synchronisation: equal bytes.
TEST(GraphCheck, TheWholeJobUnderTheOracle) {
  if (!testkit::open()) {
    if (testkit::required()) FAIL() << "no device";
    GTEST_SKIP() << "no device";
  }
  EXPECT_TRUE(testkit::derivedEqualsOracle(whole_job()));
}

// The whole job twice under the poison mode, with two patterns: equal bytes, so nothing read what it did not write.
TEST(GraphCheck, TheWholeJobUnderThePoison) {
  if (!testkit::open()) {
    if (testkit::required()) FAIL() << "no device";
    GTEST_SKIP() << "no device";
  }
  bool equal = false;
  EXPECT_TRUE(testkit::poisonRuns(whole_job(), equal));
  EXPECT_TRUE(equal) << "the job's bytes depend on the poison pattern";
}

}  // namespace
}  // namespace palladion::graph::check
