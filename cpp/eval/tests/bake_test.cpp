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
/// recorded from trunk f3fb6207 on palladion-cpu (Linux x86-64, glibc 2.35). The two stiff
/// fixtures start at rest at their target (an unset Opacity is 1), so their bytes agree.
const std::map<std::string, std::vector<std::string>>& trunk_bake_hashes() {
  static const std::map<std::string, std::vector<std::string>> hashes = {
      {"ACriticallyDampedSpringFollowsItsSolution",
       {"753858533f2e777da529ee458c59ebc6fccd5538a1451eaabf5552fdffd360d1"}},
      {"ASpringStartsFromTheCurrentValue/tween",
       {"5c459b7099b05d158a5f330f2931e8c9088256d5b213c4fcaf8f5176eba10694"}},
      {"ASpringStartsFromTheCurrentValue/unset",
       {"6c6047396477f0c51ef9cfb7e24642322c1af63ce81d600296241b004314c1ba"}},
      {"ASpringAfterASpringStartsWhereItEnds",
       {"33a789a57173c65645b67701e1ddb6b0ae45053c33c0c3de9383c5cae1f3ee62",
        "60ba029d2e1639dacf2be915c8d19afa56d2b98d8099b9ce72fddeaf6dbe11c4"}},
      {"many_springs",
       {"88da76054b45682e6f8d8a169c0416969d43d16012dc385f0e436511d9068bfd",
        "17c2e96b590fd341f84d702383367862f1c8c8a2c90898fbc1a5141c360d90d7",
        "67225fc1016025ed6b368699f121a5346bbcfc070a425f1fde942acc42e2681d",
        "366e529d32eb82a2f79e72efa925e7310b7de17d9772d8a6ab2dac420d385b10",
        "f6978bff300879c4aa61d74b5dced0ede435f0ed91337bdd983d331ce449d374",
        "8aeafc4a4d4c3bf7916bb4f9db1ac25f29528cce4e68cda7715e45427167a7a8",
        "6649c54c449f7fa358fc8985f2e8f2385e2b490ee768aa8e99b212987d7ff366",
        "0c613797b87c9b5970eb3a7f0aee4b18ad2f7bd7399a42071d705565c5953d32",
        "de1e8f5b31108438a20dbb27697942ebd26169b2877349266ccbcb4466e08378",
        "87c572a04fcfa9e6e724d3efdecdca779d28480fd7f286f80cfe24efcb51ab7b",
        "42e530ffae2d8bce8602fd6aacf5bdd86be81a38625940f69999797e7ee2c735",
        "2a8eb9d047a61d2928fac3febf48fc811c1ec1e14ba06fe1af6766cdbe154f0c",
        "c63efec624bfa15cb8dad6f641ba71b8d71bfbdcc496a9bbb78a87e098507a12",
        "17c2e96b590fd341f84d702383367862f1c8c8a2c90898fbc1a5141c360d90d7",
        "a54b5d66320169f655898803bf914fe24836e021f3b74aeb564250a30a2a4803",
        "366e529d32eb82a2f79e72efa925e7310b7de17d9772d8a6ab2dac420d385b10",
        "719b2ccb1d05c18e9494db5f75e46b25c2654c8978daec421e83fdc869f7fbdd",
        "8aeafc4a4d4c3bf7916bb4f9db1ac25f29528cce4e68cda7715e45427167a7a8",
        "f998c55ae3bb8242bc594ce4fa909e10330b2739bd7916ba557be1fc8605eedc",
        "0c613797b87c9b5970eb3a7f0aee4b18ad2f7bd7399a42071d705565c5953d32",
        "b19997ab76028efb1e23a134a08844f4e71d4944403097d3b01ab0db0afb376f",
        "87c572a04fcfa9e6e724d3efdecdca779d28480fd7f286f80cfe24efcb51ab7b",
        "81586c99bfa468fa694799137a45d9960fce2f38504833ac67c6e67d0b222e89",
        "2a8eb9d047a61d2928fac3febf48fc811c1ec1e14ba06fe1af6766cdbe154f0c",
        "e665e9cca8b5aa19d235af5bb1c9a0f81a7017868eeb9bc3422eb7e682b57a8b",
        "17c2e96b590fd341f84d702383367862f1c8c8a2c90898fbc1a5141c360d90d7",
        "dd3d69f016f170f69a1c412e10ed409a23b8631944db6663752e31860b1032dc",
        "366e529d32eb82a2f79e72efa925e7310b7de17d9772d8a6ab2dac420d385b10",
        "bc11dabbb94c8dad8b6f3e1c3228ad90f25f795d7da0d15d76228364e3fbd760",
        "8aeafc4a4d4c3bf7916bb4f9db1ac25f29528cce4e68cda7715e45427167a7a8",
        "81a6fa322cde77cbd40554ba201dfa20284931c4ce3f8b55d47a581525ed14bc",
        "0c613797b87c9b5970eb3a7f0aee4b18ad2f7bd7399a42071d705565c5953d32",
        "ec0d4a325da523e52ec325c5934b556361ec4423641b2556ad92ca1ff05c1a97",
        "87c572a04fcfa9e6e724d3efdecdca779d28480fd7f286f80cfe24efcb51ab7b",
        "8653ed202b5803b42265aca6ead5f251a087c3978b1e87747673ea2e0492d4f6",
        "2a8eb9d047a61d2928fac3febf48fc811c1ec1e14ba06fe1af6766cdbe154f0c",
        "c268527901cea9d1231fe23ea32739d85893665cc81691afecfb01c98b574ae8",
        "17c2e96b590fd341f84d702383367862f1c8c8a2c90898fbc1a5141c360d90d7",
        "1dd3b5bcac0d9b6f1b64270526e44e97c4002b6c2675ed0c2c8ee77ed8ff9d67",
        "366e529d32eb82a2f79e72efa925e7310b7de17d9772d8a6ab2dac420d385b10",
        "31babe5b9aeda8bf33734614f5b5c536ca1f3ffa3dc785138bee6fe8daa4b343",
        "8aeafc4a4d4c3bf7916bb4f9db1ac25f29528cce4e68cda7715e45427167a7a8",
        "7c91b960a3e56709a02b56a9b96714d2bc653061210b465afc688e06c5e87f9d",
        "0c613797b87c9b5970eb3a7f0aee4b18ad2f7bd7399a42071d705565c5953d32",
        "f085dbc7d5682a17b6c551a7ec80ed0214cdd402eec0bb1f00926c290b3ea842",
        "87c572a04fcfa9e6e724d3efdecdca779d28480fd7f286f80cfe24efcb51ab7b",
        "733ae32de0158048e94dfe20b4803744074098a7e7de0abac44b082e08514c28",
        "2a8eb9d047a61d2928fac3febf48fc811c1ec1e14ba06fe1af6766cdbe154f0c"}},
      {"AWholeFrameShiftKeepsAConstantTargetsBake/3",
       {"0e8324e13a5d6e65a11edf0976d6cc1460f9b948842bf15b9ec3a1a658f69760"}},
      {"AWholeFrameShiftKeepsAConstantTargetsBake/8",
       {"0e8324e13a5d6e65a11edf0976d6cc1460f9b948842bf15b9ec3a1a658f69760"}},
      {"TheLastPartialStepReadsNoTargetAfterTheClip",
       {"b0d99b702b0d2d53da9b8c408602ff0ea7b422c0d3a20efc16241473fdf60c5c"}},
      {"ATooStiffSpringIsRefused/100000000",
       {"002cbde4544d6ed83ea0ba2a2ff556bccbc31075010aa90d2b6cdc6b0e7fea84"}},
      {"ATooStiffSpringIsRefused/3700000000",
       {"002cbde4544d6ed83ea0ba2a2ff556bccbc31075010aa90d2b6cdc6b0e7fea84"}},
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
