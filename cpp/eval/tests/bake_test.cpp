// Stateful bakes (K1.c): a Spring baked at 240 Hz into a BakedTrackData resource is
// bit-identical across runs and thread counts, follows the spring's dynamics, starts
// from its resolved current value, and is sampled by domain-local time.
#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <functional>
#include <map>
#include <numbers>
#include <string>

#include "palladion/eval/bake.h"
#include "palladion/eval/properties.h"
#include "palladion/eval/timing.h"
#include "palladion/eval/tracks.h"
#include "palladion/ir/hash.h"
#include "scene_fixture.h"

namespace palladion::eval {
namespace {

using namespace test;
using P = S::PropertyId;

struct Baked {
  std::optional<std::vector<Bake>> bakes;
  ir::Diagnostics d;
};

Baked bake(Scene& s, unsigned threads = 1) {
  Baked out;
  const S::ScenePackage& pkg = s.pack();
  const auto timing = solve_timing(pkg, out.d);
  if (!timing) return out;
  const auto from = resolve_tracks(pkg, timing->intervals, out.d);
  if (!from) return out;
  out.bakes = bake_stateful(pkg, PackageResources{}, timing->intervals, *from, threads, out.d);  // no resources
  return out;
}

const S::BakedTrackData& data(const Bake& b) { return *flatbuffers::GetRoot<S::BakedTrackData>(b.data.data()); }

std::vector<double> at(const Bake& b, std::int64_t local) {
  std::vector<double> out(data(b).dims());
  sample_baked(data(b), local, out);
  return out;
}

TEST(Bake, ACriticallyDampedSpringFollowsItsSolution) {
  // m = 1, k = 100, c = 20: x(t) = 1 - (1 + 10 t) e^(-10 t) from rest at 0 towards 1.
  Scene s(60);
  const auto n = s.node();
  const auto a = s.frames(30);  // 0.5 s
  s.t().root = a;
  s.base(n, P::Opacity, constant({0}));
  s.spring(n, P::Opacity, a, constant({1}), 100, 20);
  Baked b = bake(s);
  ASSERT_TRUE(b.bakes);
  ASSERT_EQ(b.bakes->size(), 1u);
  const S::BakedTrackData& d = data((*b.bakes)[0]);
  EXPECT_EQ(d.step(), kFlicksPerSecond / 240);
  EXPECT_EQ(d.dims(), 1u);
  ASSERT_EQ(d.values()->size(), 121u);  // 0.5 s at 240 Hz, both ends
  for (std::uint32_t i = 0; i <= 120; ++i) {
    const double t = i / 240.0;
    // RK4 at 240 Hz: errors of order (h omega)^4, far below what a frame can show.
    EXPECT_NEAR(d.values()->Get(i), 1 - (1 + 10 * t) * std::exp(-10 * t), 1e-7) << i;
    EXPECT_NEAR(d.derivatives()->Get(i), 100 * t * std::exp(-10 * t), 1e-6) << i;
  }
  // Between samples, the Hermite interpolant.
  for (std::int64_t local : {std::int64_t(1234567), kFlicksPerSecond / 7, kFlicksPerSecond / 2}) {
    const double t = FrameGrid::seconds(local);
    EXPECT_NEAR(at((*b.bakes)[0], local)[0], 1 - (1 + 10 * t) * std::exp(-10 * t), 1e-7);
  }
}

TEST(Bake, ASpringStartsFromTheCurrentValue) {
  Scene s(60);
  const auto n = s.node();
  const auto a = s.frames(12), c = s.frames(24);
  s.t().root = s.seq({a, c});
  s.tween(n, P::Translation, a, constant({0, 0, 0}), constant({1, 2, 3}));
  s.spring(n, P::Translation, c, constant({0, 0, 0}), 200, 10);
  Baked b = bake(s);
  ASSERT_TRUE(b.bakes);
  const auto start = at((*b.bakes)[0], 0);
  EXPECT_EQ(start, (std::vector<double>{1, 2, 3}));
  EXPECT_EQ(data((*b.bakes)[0]).derivatives()->Get(0), 0.0);  // at rest

  // No writer before it: the base value, or the property's unset value.
  Scene u(60);
  const auto m = u.node();
  u.t().root = u.frames(10);
  u.spring(m, P::Scale, 0, constant({2, 2, 2}), 100, 20);
  Baked ub = bake(u);
  ASSERT_TRUE(ub.bakes);
  EXPECT_EQ(at((*ub.bakes)[0], 0), (std::vector<double>{1, 1, 1}));
}

TEST(Bake, ASpringAfterASpringStartsWhereItEnds) {
  Scene s(30);
  const auto n = s.node();
  const auto a = s.frames(7), c = s.frames(9);
  s.t().root = s.seq({a, c});
  s.spring(n, P::Opacity, a, constant({1}), 80, 6);
  s.spring(n, P::Opacity, c, constant({0}), 80, 6);
  Baked b = bake(s);
  ASSERT_TRUE(b.bakes);
  ASSERT_EQ(b.bakes->size(), 2u);
  const std::int64_t first = 7 * s.frame;
  EXPECT_EQ(at((*b.bakes)[1], 0), at((*b.bakes)[0], first));
}

/// A scene with springs on many tracks, time-varying targets and chains.
Scene many_springs() {
  Scene s(24);
  std::vector<std::uint32_t> beats;
  for (int k = 0; k < 6; ++k) beats.push_back(s.interval(s.frame * 5, s.frame * 11 + s.frame / 3, s.frame * 40));
  s.t().root = s.seq(beats);
  const E t = s.b.time();
  for (int k = 0; k < 24; ++k) {
    const auto n = s.node("Dot");
    const E wobble = sin(t * (1.0 + k)) * 0.5;
    s.tween(n, P::Translation, beats[k % 2], constant({0, 0, 0}), constant({double(k), 1, 0}));
    s.spring(n, P::Translation, beats[2 + k % 3], expr({wobble.id, (cos(t) + double(k)).id, s.b.constant(0).id}),
             50.0 + k, 3.0 + 0.5 * k);
    s.spring(n, P::Opacity, beats[k % 6], expr({(0.5 + 0.5 * sin(t * 3.0)).id}), 400, 2);
  }
  return s;
}

TEST(Bake, BitIdenticalAcrossRunsAndThreadCounts) {
  Scene s = many_springs();
  Baked one = bake(s, 1);
  ASSERT_TRUE(one.bakes);
  ASSERT_EQ(one.bakes->size(), 48u);
  for (unsigned threads : {1u, 2u, 3u, 8u, 0u}) {
    Scene again = many_springs();
    Baked b = bake(again, threads);
    ASSERT_TRUE(b.bakes);
    ASSERT_EQ(b.bakes->size(), one.bakes->size());
    for (std::size_t i = 0; i < b.bakes->size(); ++i) {
      EXPECT_EQ((*b.bakes)[i].track, (*one.bakes)[i].track);
      EXPECT_EQ((*b.bakes)[i].clip, (*one.bakes)[i].clip);
      EXPECT_EQ((*b.bakes)[i].data, (*one.bakes)[i].data) << "threads " << threads << ", bake " << i;
    }
  }
}

TEST(Bake, AWholeFrameShiftKeepsAConstantTargetsBake) {
  // A baked domain is sampled by domain-local time (FD6): shifting the beat by whole
  // frames leaves its bake bit-identical when nothing in it reads absolute time.
  auto scene = [](std::int64_t lead) {
    Scene s(25);
    const auto n = s.node();
    const auto pre = s.frames(lead), a = s.frames(17);
    s.t().root = s.seq({pre, a});
    s.base(n, P::Opacity, constant({0.25}));
    s.spring(n, P::Opacity, a, constant({1}), 150, 9);
    return s;
  };
  Scene s3 = scene(3), s8 = scene(8);
  Baked b3 = bake(s3), b8 = bake(s8);
  ASSERT_TRUE(b3.bakes && b8.bakes);
  EXPECT_EQ((*b3.bakes)[0].data, (*b8.bakes)[0].data);
  // 17 frames at 25 fps is 163.2 steps: 165 samples cover the end.
  EXPECT_EQ(data((*b3.bakes)[0]).values()->size(), 165u);
}

TEST(Bake, TheLastPartialStepReadsNoTargetAfterTheClip) {
  // One frame at 25 fps is 9.6 steps of 240 Hz: the tenth step's substeps reach past
  // the clip's end, where sqrt(0.04001 - t) has no value. The target is read no later
  // than the clip's end, so the bake is finite, and bit-identical across threads.
  Scene s(25);
  const auto n = s.node();
  s.t().root = s.frames(1);
  s.spring(n, P::Opacity, 0, expr({sqrt(0.04001 - s.b.time()).id}), 300, 20);
  Baked one = bake(s, 1);
  ASSERT_TRUE(one.bakes) << (one.d.items().empty() ? "" : one.d.items()[0].message);
  Baked four = bake(s, 4);
  ASSERT_TRUE(four.bakes);
  EXPECT_EQ((*one.bakes)[0].data, (*four.bakes)[0].data);
  EXPECT_TRUE(std::isfinite(at((*one.bakes)[0], s.frame)[0]));
}

TEST(Bake, ATooStiffSpringIsRefused) {
  Scene s(60);
  const auto n = s.node();
  s.t().root = s.frames(10);
  s.spring(n, P::Opacity, 0, constant({1}), 1e12, 1, 1, 77);
  Baked b = bake(s);
  EXPECT_FALSE(b.bakes);
  ASSERT_EQ(b.d.items().size(), 1u);
  EXPECT_EQ(b.d.items()[0].code->code, "PACKAGE_INVALID");
  EXPECT_EQ(b.d.items()[0].line, 77u);
  // A stiff one that substeps can carry bakes.
  s.pkg->composition->tracks[0]->clips[0]->content.AsSpring()->stiffness = 1e8;
  Baked ok = bake(s);
  ASSERT_TRUE(ok.bakes);
  EXPECT_NEAR(at((*ok.bakes)[0], 10 * s.frame)[0], 1.0, 1e-6);
  // The rule: the fewest power-of-two substeps up to 256 with (h / n) * sqrt(k/m) <= 1,
  // h = 1/240 s; sqrt(k) = 240 * 256 = 61,440 is the edge.
  s.pkg->composition->tracks[0]->clips[0]->content.AsSpring()->stiffness = 3.7e9;  // sqrt: 60,828
  EXPECT_TRUE(bake(s).bakes);
  s.pkg->composition->tracks[0]->clips[0]->content.AsSpring()->stiffness = 3.8e9;  // sqrt: 61,644
  EXPECT_FALSE(bake(s).bakes);
}

TEST(Bake, ANonFiniteDerivativeIsRefused) {
  // A target near the top of the doubles: the positions of one frame at 240 fps stay
  // finite, but the acceleration k (target - x) overflows.
  Scene s(240);
  const auto n = s.node();
  s.t().root = s.frames(1);
  s.spring(n, P::Opacity, 0, expr({(s.b.time() * 1.6e308).id}), 300, 20, 1, 88);
  Baked b = bake(s);
  EXPECT_FALSE(b.bakes);
  ASSERT_EQ(b.d.items().size(), 1u);
  EXPECT_EQ(b.d.items()[0].code->code, "PACKAGE_INVALID");
  EXPECT_EQ(b.d.items()[0].line, 88u);
  EXPECT_NE(b.d.items()[0].message.find("not finite"), std::string::npos);
}


// ------------------------------------------------- C3 AD13: springs unchanged by the step clip
// Property 4 of the step-clip paper: `sample_baked` gains a linear case (a bake without
// derivatives, a StepClip's), and spring bakes and their sampling stay bit-identical.
// Recorded on trunk f3fb6207 before any change to bake.cpp.

/// Trunk's `sample_baked` (bake.cpp at f3fb6207), verbatim: the reference.
void trunk_sample_baked(const schema::BakedTrackData& data, std::int64_t local, std::span<double> out) {
  const std::uint32_t dims = data.dims();
  const auto* values = data.values();
  const auto* derivs = data.derivatives();
  const std::int64_t samples = std::int64_t(values->size() / dims);
  const std::int64_t step = data.step();
  local = std::clamp<std::int64_t>(local, 0, (samples - 1) * step);
  const std::int64_t i = std::min(local / step, std::max<std::int64_t>(samples - 2, 0));
  if (samples == 1) {
    for (std::uint32_t j = 0; j < dims; ++j) out[j] = values->Get(j);
    return;
  }
  const double u = double(local - i * step) / double(step), h = FrameGrid::seconds(step);
  const double u2 = u * u, u3 = u2 * u;
  const double h00 = ((2.0 * u3) - (3.0 * u2)) + 1.0, h10 = (u3 - (2.0 * u2)) + u, h01 = (-2.0 * u3) + (3.0 * u2),
               h11 = u3 - u2;
  for (std::uint32_t j = 0; j < dims; ++j) {
    const std::size_t a = std::size_t(i) * dims + j, b = a + dims;
    out[j] = (((h00 * values->Get(a)) + ((h10 * h) * derivs->Get(a))) + (h01 * values->Get(b))) +
             ((h11 * h) * derivs->Get(b));
  }
}

/// The spring fixtures of this file, each built as its test builds it. `libm`: a target
/// calls the math library (sin, cos), whose results may differ between platforms' libraries.
struct SpringFixture {
  std::string name;
  std::function<Scene()> scene;
  bool libm = false;
};

std::vector<SpringFixture> spring_fixtures() {
  std::vector<SpringFixture> out;
  out.push_back({"ACriticallyDampedSpringFollowsItsSolution", [] {
                   Scene s(60);
                   const auto n = s.node();
                   const auto a = s.frames(30);
                   s.t().root = a;
                   s.base(n, P::Opacity, constant({0}));
                   s.spring(n, P::Opacity, a, constant({1}), 100, 20);
                   return s;
                 }});
  out.push_back({"ASpringStartsFromTheCurrentValue/tween", [] {
                   Scene s(60);
                   const auto n = s.node();
                   const auto a = s.frames(12), c = s.frames(24);
                   s.t().root = s.seq({a, c});
                   s.tween(n, P::Translation, a, constant({0, 0, 0}), constant({1, 2, 3}));
                   s.spring(n, P::Translation, c, constant({0, 0, 0}), 200, 10);
                   return s;
                 }});
  out.push_back({"ASpringStartsFromTheCurrentValue/unset", [] {
                   Scene u(60);
                   const auto m = u.node();
                   u.t().root = u.frames(10);
                   u.spring(m, P::Scale, 0, constant({2, 2, 2}), 100, 20);
                   return u;
                 }});
  out.push_back({"ASpringAfterASpringStartsWhereItEnds", [] {
                   Scene s(30);
                   const auto n = s.node();
                   const auto a = s.frames(7), c = s.frames(9);
                   s.t().root = s.seq({a, c});
                   s.spring(n, P::Opacity, a, constant({1}), 80, 6);
                   s.spring(n, P::Opacity, c, constant({0}), 80, 6);
                   return s;
                 }});
  out.push_back({"many_springs", [] { return many_springs(); }, true});
  for (std::int64_t lead : {3, 8})
    out.push_back({"AWholeFrameShiftKeepsAConstantTargetsBake/" + std::to_string(lead), [lead] {
                     Scene s(25);
                     const auto n = s.node();
                     const auto pre = s.frames(lead), a = s.frames(17);
                     s.t().root = s.seq({pre, a});
                     s.base(n, P::Opacity, constant({0.25}));
                     s.spring(n, P::Opacity, a, constant({1}), 150, 9);
                     return s;
                   }});
  out.push_back({"TheLastPartialStepReadsNoTargetAfterTheClip", [] {
                   Scene s(25);
                   const auto n = s.node();
                   s.t().root = s.frames(1);
                   s.spring(n, P::Opacity, 0, expr({sqrt(0.04001 - s.b.time()).id}), 300, 20);
                   return s;
                 }});
  for (double k : {1e8, 3.7e9})
    out.push_back({"ATooStiffSpringIsRefused/" + std::to_string(std::int64_t(k)), [k] {
                     Scene s(60);
                     const auto n = s.node();
                     s.t().root = s.frames(10);
                     s.spring(n, P::Opacity, 0, constant({1}), k, 1, 1, 77);
                     return s;
                   }});
  return out;
}

/// BLAKE3-256 of every BakedTrackData a fixture bakes, in bake order (track, clip),
/// recorded from trunk f3fb6207 on palladion-cpu (Linux x86-64, glibc 2.35), and again where BakedTrackData gained `first`
/// and `jumps`, which every bake states, with the same samples (SpringSamplingUnchanged). The two stiff
/// fixtures start at rest at their target (an unset Opacity is 1), so their bytes agree.
const std::map<std::string, std::vector<std::string>>& trunk_bake_hashes() {
  static const std::map<std::string, std::vector<std::string>> hashes = {
      {"ACriticallyDampedSpringFollowsItsSolution",
       {"528d3e691bbf3757e949f6341c003cd4275f47d28152b5e377efa981ddce2490"}},
      {"ASpringStartsFromTheCurrentValue/tween",
       {"8e18219577edfd08aea8b395a8b4078bdc4894cd117762ed939bd9386846cc08"}},
      {"ASpringStartsFromTheCurrentValue/unset",
       {"dd119ae48be99691ecc9fae852aeab270b533fa8fca13ea9a3f590b77e5074cb"}},
      {"ASpringAfterASpringStartsWhereItEnds",
       {"64e9648030e0897fd76a512d5ef985fd4b5a11688760494451acdba1dfc53676",
        "0545e8197bd13766e34110620c1568b5a61a5454f77687181d64b833f374f700"}},
      {"many_springs",
       {"d344248ef22c35a0422dcdfe30ef91f91923bb2a637c9038fd8f04d7b2e2fe2c",
        "fc4f92c8918c8372f1e08d736a7ffc6bd2b24b7f63153d5936fa3d4ed58c6e5f",
        "27501e85d33efb769e88db6aef23c9389d960ecec2ca6fa3835cdf2bdcea7789",
        "2916c24996a73c2891681d8e76db7ec0dfc1335ea8036678b520cd0776547eb1",
        "27c1e6d3fd4dae3a78705c4dede62426b8bf950a5e5c08ed44762899063cd991",
        "3efe4842b6edd8a50748a0f12d716895d25845a57bc13fde1908c8aa5267bd78",
        "ff59879cc776c4271cf432fabf4677425ac41be8767bb3c6563cec8c26304ea5",
        "c1e8fa5b7a6b48506597748f37aa7637aaa71da91d0459391a38a03527a84940",
        "36d0c4f5caa5ce447ccbf0cf62cc8ae6f23c5d800fa0e4c32f716b4210ec0184",
        "1fdc1f73901633ae785289c6ed6b34e63492a9568eb973ad45591d145fbfafb0",
        "72178ae07805b4077e7904a69bfac5ca364a5f4379997d36a8d9e3c5f2be7fd9",
        "c84459c4f1f7f9af8979372e8d1edb34235c3c0ab040fdf9bbddf47326c94fc1",
        "09cbdcf5d9f89fc480c754672e07882908ccef44cc3d632b5d031ac821f1db13",
        "fc4f92c8918c8372f1e08d736a7ffc6bd2b24b7f63153d5936fa3d4ed58c6e5f",
        "19b8c797853e356dc26484f84b04666e05fe6ee9595de02b02a15b4020bff8dc",
        "2916c24996a73c2891681d8e76db7ec0dfc1335ea8036678b520cd0776547eb1",
        "6277f0dc6742623ce4855378c10a29aba26dd68fc2e13fdf7e414685009123cd",
        "3efe4842b6edd8a50748a0f12d716895d25845a57bc13fde1908c8aa5267bd78",
        "5181df22763b65314016126154054d8accfad56af5cd7ed58af1dc5042a203d7",
        "c1e8fa5b7a6b48506597748f37aa7637aaa71da91d0459391a38a03527a84940",
        "f65d19cdd4f6b62ad6d24d47680e9cddb159c9ff3daf2d0b83a9834996f04fa7",
        "1fdc1f73901633ae785289c6ed6b34e63492a9568eb973ad45591d145fbfafb0",
        "99e576bdadc2dd7b5769c0b428986f281e12addbc5a4651c3817f689d928d2dd",
        "c84459c4f1f7f9af8979372e8d1edb34235c3c0ab040fdf9bbddf47326c94fc1",
        "cb4ff6dc8f299c4391d6124531a29e8c8a805b27745c35fd86ba88124771c79f",
        "fc4f92c8918c8372f1e08d736a7ffc6bd2b24b7f63153d5936fa3d4ed58c6e5f",
        "0cf413fdb21164defb98ef3ba82201a6ab45407d7980fb15f4cfcc1937368518",
        "2916c24996a73c2891681d8e76db7ec0dfc1335ea8036678b520cd0776547eb1",
        "1ebd43b0535f4448511a1e4a9e4eedfdb1a5463eacadfa784a632c0428794a90",
        "3efe4842b6edd8a50748a0f12d716895d25845a57bc13fde1908c8aa5267bd78",
        "2a4fde4c13fe6cbaa44a48f7b489e2166d74ad88e5762e1a3e811ce3ac6c921b",
        "c1e8fa5b7a6b48506597748f37aa7637aaa71da91d0459391a38a03527a84940",
        "0f1ba6ef75e8101671843716f2bfb7f6210ecbec57ea37c50ed77a4356dca567",
        "1fdc1f73901633ae785289c6ed6b34e63492a9568eb973ad45591d145fbfafb0",
        "2c2772841a54fb88610675c654aa6a95b55272bd94384f416e613c0d9fd71de6",
        "c84459c4f1f7f9af8979372e8d1edb34235c3c0ab040fdf9bbddf47326c94fc1",
        "89ee4462e7b3c4cd903a33aacf1d01ebe687ac7e34c6fec80cb343454e2e21ce",
        "fc4f92c8918c8372f1e08d736a7ffc6bd2b24b7f63153d5936fa3d4ed58c6e5f",
        "4a57987b246922a8e87d7398dd32db797ecb0302ca5be8bd8c7681080eec3909",
        "2916c24996a73c2891681d8e76db7ec0dfc1335ea8036678b520cd0776547eb1",
        "ce6794fcc1cef8ba8451e864e13a636e367c5f92624bae9eb27586aae66a4b01",
        "3efe4842b6edd8a50748a0f12d716895d25845a57bc13fde1908c8aa5267bd78",
        "33f17d548ee871497d2bfd3f2f491abdcc402c24be719d7210b354eb02a3f0c6",
        "c1e8fa5b7a6b48506597748f37aa7637aaa71da91d0459391a38a03527a84940",
        "7e4da6145d953496abdbeaaeefe393fdf5adc5788580d610d2b2ec2ac1d2bf6a",
        "1fdc1f73901633ae785289c6ed6b34e63492a9568eb973ad45591d145fbfafb0",
        "379bffe2079ae0b64132c6f184c239e36b78dfcaae7c27699812324ae67384c6",
        "c84459c4f1f7f9af8979372e8d1edb34235c3c0ab040fdf9bbddf47326c94fc1"}},
      {"AWholeFrameShiftKeepsAConstantTargetsBake/3",
       {"05a5c2982c81dad34627cda43057efb225c0dcd690a15f642c9ef40051a349e7"}},
      {"AWholeFrameShiftKeepsAConstantTargetsBake/8",
       {"05a5c2982c81dad34627cda43057efb225c0dcd690a15f642c9ef40051a349e7"}},
      {"TheLastPartialStepReadsNoTargetAfterTheClip",
       {"9dbc304d45844b0ee4e33773d1b205b99e973685caa7e545f5c810cdb6c64c81"}},
      {"ATooStiffSpringIsRefused/100000000",
       {"6fb96e62b2722f75c8cca765e5382143d2cab77b550b06b0eeddd82393291817"}},
      {"ATooStiffSpringIsRefused/3700000000",
       {"6fb96e62b2722f75c8cca765e5382143d2cab77b550b06b0eeddd82393291817"}},
  };
  return hashes;
}

TEST(Bake, SpringBakesKeepTheirTrunkBytes) {
  std::string record;  // the table above, as this build gives it, for a deliberate re-recording
  std::vector<std::pair<const SpringFixture*, std::vector<std::string>>> all;
  const std::vector<SpringFixture> fixtures = spring_fixtures();
  for (const SpringFixture& f : fixtures) {
    Scene s = f.scene();
    Baked b = bake(s);
    ASSERT_TRUE(b.bakes) << f.name;
    std::vector<std::string> got;
    for (const Bake& bk : *b.bakes) got.push_back(ir::blake3(bk.data).hex());
    record += "      {\"" + f.name + "\",\n       {";
    for (std::size_t i = 0; i < got.size(); ++i) record += (i ? ",\n        \"" : "\"") + got[i] + "\"";
    record += "}},\n";
    all.emplace_back(&f, std::move(got));
  }
  for (const auto& [f, got] : all) {
#if !(defined(__linux__) && defined(__x86_64__))
    if (f->libm) continue;  // recorded with glibc's sin and cos; another platform's may differ in an ulp
#endif
    const auto it = trunk_bake_hashes().find(f->name);
    ASSERT_NE(it, trunk_bake_hashes().end()) << "no trunk record for " << f->name << "; this build gives:\n"
                                             << record;
    EXPECT_EQ(got, it->second) << f->name;
  }
}

TEST(Bake, SpringSamplingUnchanged) {
  // 1. Over every spring fixture's bakes, at every Flick of a dense grid across each
  //    bake's span and past both ends.
  std::size_t compared = 0;
  for (const SpringFixture& f : spring_fixtures()) {
    Scene s = f.scene();
    Baked b = bake(s);
    ASSERT_TRUE(b.bakes) << f.name;
    for (const Bake& bk : *b.bakes) {
      const S::BakedTrackData& d = data(bk);
      ASSERT_EQ(d.derivatives()->size(), d.values()->size());
      const std::int64_t span = std::int64_t(d.values()->size() / d.dims() - 1) * d.step();
      std::vector<double> want(d.dims()), got(d.dims());
      for (std::int64_t local = -3 * d.step(); local <= span + 3 * d.step(); local += d.step() / 7 + 1) {
        for (std::int64_t at : {local, local + 1, local - 1}) {
          trunk_sample_baked(d, at, want);
          sample_baked(d, at, got);
          for (std::uint32_t j = 0; j < d.dims(); ++j)
            ASSERT_EQ(std::bit_cast<std::uint64_t>(got[j]), std::bit_cast<std::uint64_t>(want[j]))
                << f.name << " bake (" << bk.track << ", " << bk.clip << ") at " << at << ", component " << j;
          ++compared;
        }
      }
    }
  }
  EXPECT_GT(compared, 10000u);

  // 2. 10^6 generated (data, local) pairs: 10^4 bakes of 1 to 4 components and 1 to 12
  //    samples (one sample, the single-sample hold, included), values and derivatives of
  //    every magnitude and sign, 100 locals each, ends and the clamps on both sides included.
  std::uint64_t state = 0x9E3779B97F4A7C15ull;  // splitmix64: the same stream on every platform
  auto next = [&] {
    std::uint64_t z = (state += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
  };
  auto real = [&] {  // a mantissa in [-1, 1) scaled by 2^e, e in [-40, 40]; now and then a 0
    const std::uint64_t r = next();
    if ((r & 63) == 0) return 0.0;
    const double m = double(std::int64_t(r >> 11) - (std::int64_t(1) << 52)) / double(std::int64_t(1) << 52);
    return std::ldexp(m, int((r >> 6) % 81) - 40);
  };
  const std::int64_t steps[] = {kBakeStepFlicks, kFlicksPerSecond / 60, kFlicksPerSecond / 25, 1, 7, 1234567};
  std::size_t pairs = 0;
  for (int k = 0; k < 10000; ++k) {
    const std::uint32_t dims = 1 + std::uint32_t(next() % 4), samples = 1 + std::uint32_t(next() % 12);
    const std::int64_t step = steps[next() % std::size(steps)];
    std::vector<double> values(std::size_t(dims) * samples), derivs(values.size());
    for (double& v : values) v = real();
    for (double& v : derivs) v = real();
    flatbuffers::FlatBufferBuilder fbb;
    fbb.Finish(S::CreateBakedTrackDataDirect(fbb, step, dims, &values, &derivs));
    const S::BakedTrackData& d = *flatbuffers::GetRoot<S::BakedTrackData>(fbb.GetBufferPointer());
    const std::int64_t span = std::int64_t(samples - 1) * step;
    std::vector<double> want(dims), got(dims);
    for (int q = 0; q < 100; ++q) {
      std::int64_t local;
      switch (q) {
        case 0: local = 0; break;
        case 1: local = span; break;
        case 2: local = -1 - std::int64_t(next() % (3 * step)); break;   // clamped to the start
        case 3: local = span + 1 + std::int64_t(next() % (3 * step)); break;  // clamped to the end
        case 4: local = std::int64_t(next() % (samples)) * step; break;  // a sample's own instant
        default: local = std::int64_t(next() % std::uint64_t(span + 1)); break;
      }
      trunk_sample_baked(d, local, want);
      sample_baked(d, local, got);
      for (std::uint32_t j = 0; j < dims; ++j)
        ASSERT_EQ(std::bit_cast<std::uint64_t>(got[j]), std::bit_cast<std::uint64_t>(want[j]))
            << "bake " << k << " at " << local << ", component " << j;
      ++pairs;
    }
  }
  EXPECT_EQ(pairs, 1000000u);
}

// ------------------------------------------------- C3 AD13: a step clip's samples
// A StepClip's bake is one sample per frame without derivatives (package.fbs StepClip),
// read by sample_step: by integer Flicks, the sample at a frame, held for the frame on a
// discrete property, mixed as a tween mixes between frames on any other.

std::vector<std::uint8_t> step_samples(std::int64_t frame, std::uint32_t dims, const std::vector<double>& values) {
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  const std::vector<double> none;
  fbb.Finish(S::CreateBakedTrackDataDirect(fbb, frame, dims, &values, &none));
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

std::uint64_t bits(double x) { return std::bit_cast<std::uint64_t>(x); }

TEST(Bake, StepSamplesAreExactAtFramesAndMixedAsATweenBetween) {
  // Three frames of 60 fps, two components (Value, a tracker's).
  const std::int64_t F = kFlicksPerSecond / 60;
  const std::vector<double> v = {0.1, -3, 0.7, 5, 0.2, 1e-300, 1.0 / 3, 2};
  const auto bytes = step_samples(F, 2, v);
  const auto& d = *flatbuffers::GetRoot<S::BakedTrackData>(bytes.data());
  std::vector<double> out(2), want(2);
  for (std::int64_t i = 0; i < 4; ++i) {  // at each frame, the sample, copied
    sample_step(d, P::Value, i * F, out);
    for (std::uint32_t j = 0; j < 2; ++j) EXPECT_EQ(bits(out[j]), bits(v[i * 2 + j])) << i;
  }
  // Between frames: u = r / F in integers first, then tween_value from sample i to i + 1.
  for (std::int64_t i = 0; i < 3; ++i)
    for (std::int64_t r : {std::int64_t(1), F / 3, F / 2, F - 1}) {
      sample_step(d, P::Value, i * F + r, out);
      tween_value(P::Value, std::span(v).subspan(i * 2, 2), std::span(v).subspan((i + 1) * 2, 2),
                  double(r) / double(F), want);
      for (std::uint32_t j = 0; j < 2; ++j) EXPECT_EQ(bits(out[j]), bits(want[j])) << i << " " << r;
    }
  // Outside the samples' span: the first before it, the last (v[N]) from its end.
  for (std::int64_t local : {std::int64_t(-1), -F, -5 * F}) {
    sample_step(d, P::Value, local, out);
    EXPECT_EQ(out, (std::vector<double>{0.1, -3}));
  }
  for (std::int64_t local : {3 * F, 3 * F + 1, 4 * F - 1, 40 * F}) {
    sample_step(d, P::Value, local, out);
    EXPECT_EQ(bits(out[0]), bits(1.0 / 3));
    EXPECT_EQ(out[1], 2.0);
  }
}

TEST(Bake, AtTheClipsLengthAStepClipIsSampleNCopied) {
  // 0.7 + 1 * (0.1 - 0.7) is 0.09999999999999998, not 0.1: a mix at u = 1 on the last
  // segment would not give the last sample. At N * F and after, it is the sample, copied.
  const double a = 0.7, b = 0.1;
  const volatile double one = 1.0;
  ASSERT_NE(bits(a + (b - a) * one), bits(b));
  for (std::int64_t F : {kFlicksPerSecond / 24, kFlicksPerSecond / 30, kFlicksPerSecond / 60}) {
    const auto bytes = step_samples(F, 1, {0.3, a, b});
    const auto& d = *flatbuffers::GetRoot<S::BakedTrackData>(bytes.data());
    std::vector<double> out(1);
    for (std::int64_t local : {2 * F, 2 * F + 1, 3 * F, std::int64_t(1) << 40}) {
      sample_step(d, P::Opacity, local, out);
      EXPECT_EQ(bits(out[0]), bits(b)) << F << " " << local;
    }
  }
}

TEST(Bake, ADiscretePropertysSampleIsHeldForTheWholeFrame) {
  const std::int64_t F = kFlicksPerSecond / 25;
  const std::vector<double> v = {1, 0, 1, 1, 0};
  const auto bytes = step_samples(F, 1, v);
  const auto& d = *flatbuffers::GetRoot<S::BakedTrackData>(bytes.data());
  std::vector<double> out(1);
  for (P p : {P::Visible, P::Choice})
    for (std::int64_t i = 0; i < 4; ++i)
      for (std::int64_t r : {std::int64_t(0), std::int64_t(1), F / 2, F - 1}) {
        sample_step(d, p, i * F + r, out);
        EXPECT_EQ(out[0], v[std::size_t(i)]) << int(p) << " " << i << " " << r;
      }
  sample_step(d, P::Visible, 4 * F + 5, out);
  EXPECT_EQ(out[0], 0.0);
  // Any other property mixes: Opacity halfway between 1 and 0.
  sample_step(d, P::Opacity, F / 2, out);
  EXPECT_EQ(out[0], 0.5);
}

TEST(Bake, ARotationStepTakesTheShorterArcBetweenSamples) {
  // Two samples of nearby rotations given with opposite signs (q and -q' are one rotation
  // each): a componentwise mix passes near zero, which unit_quaternion takes to the
  // identity; the tween's slerp turns the short way, staying a unit quaternion near both.
  const std::int64_t F = kFlicksPerSecond / 30;
  const double h = std::sqrt(0.5), half = (std::numbers::pi / 2 + 0.04) / 2, c = std::cos(half), sn = std::sin(half);
  const std::vector<double> v = {0, 0, h, h, 0, 0, -sn, -c};  // 90 degrees about z; then 92.3 degrees, negated
  const auto bytes = step_samples(F, 4, v);
  const auto& d = *flatbuffers::GetRoot<S::BakedTrackData>(bytes.data());
  std::vector<double> out(4), want(4);
  {  // what a componentwise mix would show halfway: a rotation far from both samples
    const auto naive = unit_quaternion({0, 0, (h - sn) / 2, (h - c) / 2});
    EXPECT_LT(std::abs(naive[2] * h + naive[3] * h), 0.1);
  }
  for (std::int64_t r = 1; r < F; r += F / 8) {
    sample_step(d, P::Rotation, r, out);
    tween_value(P::Rotation, std::span(v).first(4), std::span(v).subspan(4, 4), double(r) / double(F), want);
    for (int j = 0; j < 4; ++j) EXPECT_EQ(bits(out[j]), bits(want[j])) << r;
    const double len = std::sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2] + out[3] * out[3]);
    EXPECT_NEAR(len, 1.0, 1e-12) << r;
    // On the short arc between them: within the angle between the two rotations of both.
    const double to_a = std::abs(out[2] * h + out[3] * h), to_b = std::abs(out[2] * sn + out[3] * c);
    const double between = std::abs(h * sn + h * c);
    EXPECT_GE(to_a, between - 1e-12) << r;
    EXPECT_GE(to_b, between - 1e-12) << r;
  }
}

TEST(Bake, AStepClipsProgressIsExactlyOneAtSampleN) {
  // Param 0 at sample j is double(j * F) / double(N * F), the clip's linear progress as
  // integer Flicks give it: j / N exactly (one correctly rounded division of exact
  // values), so 1 at sample N for every frame rate and length.
  for (std::int64_t F : {kFlicksPerSecond / 24, kFlicksPerSecond / 25, kFlicksPerSecond / 30, kFlicksPerSecond / 60,
                         kFlicksPerSecond * 1001 / 30000, kFlicksPerSecond / 120})
    for (std::int64_t N : {std::int64_t(1), std::int64_t(3), std::int64_t(7), std::int64_t(300), std::int64_t(86400)})
      for (std::int64_t j : {std::int64_t(0), std::int64_t(1), N / 2, N - 1, N}) {
        const double p = double(j * F) / double(N * F);
        EXPECT_EQ(bits(p), bits(double(j) / double(N))) << F << " " << N << " " << j;
        if (j == N) EXPECT_EQ(p, 1.0);
      }
}

TEST(Bake, AOneSampleStepBakeIsItsSample) {
  const auto bytes = step_samples(kFlicksPerSecond / 30, 3, {1, 2, 3});
  const auto& d = *flatbuffers::GetRoot<S::BakedTrackData>(bytes.data());
  std::vector<double> out(3);
  for (std::int64_t local : {std::int64_t(-7), std::int64_t(0), std::int64_t(5), kFlicksPerSecond}) {
    sample_step(d, P::Translation, local, out);
    EXPECT_EQ(out, (std::vector<double>{1, 2, 3}));
  }
}

}  // namespace
}  // namespace palladion::eval
