// pld-overlay2d-check: engine.overlay2d's identity harness (D13a, D21's forced cut, the poison test and the negative
// controls). On a GPU it compares, per logical step, the node's Y5 records and the opening ids, byte for byte, with
// today's GpuResolve on the same physical device for the same frame; on the trace device (PALLADION_GPU_EXECUTOR=
// trace-apple / trace-vulkan) it runs the node's whole flow and compares nothing (no kernel runs there).
//
// Corpus: the multistep arm's fixtures (fixtures.h) and every frame of each package in PLD_OVERLAY2D_PACKAGES
// ("<package>@<W>x<H>[,...]", built by strips_corpus.py), under PLD_OVERLAY2D_STEPS shutter steps ("1" in M1; "1,8"
// with the multistep arm). Lines on stdout: per corpus entry, what it compared against what its descriptions say it
// should (frames, logical steps, pixels, opening-id planes) and what differed (colour words, b_s words, ids).
// Run through cpp/gpu/testkit/run_battery.sh (one process per executor, validated), as n4-motion's check is.
#include <gtest/gtest.h>

#include <cstdio>
#include <cstdlib>
#include <sstream>

#include "capture.h"
#include "frame_fixture.h"
#include "oracle.h"
#include "palladion/gpu/testkit.h"
#include "palladion/scene/frame_program.h"
#include "palladion/shaders/pld_overlay2d_control_shaders.h"

namespace palladion::render::overlay2d::test {
namespace {

using namespace graph;
namespace tk = gpu::testkit;

/// The node's planes for one frame, through today's graph with the capture as its composite.
Planes run_node(gpu::Device& dev, std::shared_ptr<const RegistrySnapshot> reg,
                std::shared_ptr<const scene::FrameDescription> d, const Resources& resources, std::uint32_t steps,
                std::uint32_t width, std::uint32_t height, std::string& error) {
  Planes p;
  p.steps = steps;
  p.width = width;
  p.height = height;
  const std::uint64_t plane = std::uint64_t(width) * height;
  FrameSetup f(dev, std::move(reg), std::move(d), resources, true, Answer::Keep, steps, width, height);
  if (!f.error.empty()) {
    error = f.error;
    return p;
  }
  const Instantiated in = instantiate(f.ic);
  if (!in.instance) {
    error = in.error;
    return p;
  }
  if (in.instance->units.size() != 1) {
    error = "expected one unit";
    return p;
  }
  const Unit& u = in.instance->units[0];
  auto a = dev.admit(dev.frameBudget(), u.reservation);
  if (!a.frame) {
    error = "not admitted: " + a.what;
    return p;
  }
  if (!prepare(*in.instance, 0, *a.frame, f.ic, &error)) return p;
  auto rec = dev.record(a.frame, u.graph, u.bindings, u.labels);
  if (rec->state() != gpu::RecordingState::Recording) {
    error = "refused: " + rec->refusal();
    return p;
  }
  if (!record(*in.instance, 0, *rec, dev, f.ic, &error)) return p;
  p.y5.assign(plane * 4 * steps, 0);
  p.ids.assign(plane, 0);
  int captured = 0;
  rec->onSegment([&, raw = rec.get()](gpu::SegmentEvent&) {
    for (std::uint32_t i = 0; i < u.graph.slots.size(); ++i) {
      if (u.graph.slots[i].memory != gpu::Memory::Readback) continue;
      const auto bytes = raw->readback(i);
      if (bytes.size() == p.y5.size() * 4) {
        std::memcpy(p.y5.data(), bytes.data(), bytes.size());
        captured |= 1;
      } else if (bytes.size() == p.ids.size() * 4) {
        std::memcpy(p.ids.data(), bytes.data(), bytes.size());
        captured |= 2;
      }
    }
  });
  gpu::Serial last = 0;
  for (std::uint32_t s = 0; s < u.graph.segments.size(); ++s) {
    const gpu::SegmentRef seg{rec, s};
    last = dev.submit({&seg, 1});
    if (!last) error = "submit refused: " + rec->refusal();
  }
  const gpu::Completion done = dev.wait(last);
  a.frame->release();
  if (done.outcome != gpu::Outcome::Completed) error = "not completed: " + done.what;
  else if (captured != 3) error = "not captured";
  return p;
}

struct Differences {
  std::uint64_t frames = 0, steps = 0, pixels = 0, id_planes = 0;  // compared
  std::uint64_t colour = 0, bs = 0, ids = 0;                       // differing 32-bit words (ids: pixels)
  std::uint64_t ok() const { return colour + bs + ids; }
};

void compare(const Planes& node, const Planes& oracle, Differences& r) {
  const std::uint64_t plane = std::uint64_t(node.width) * node.height;
  ++r.frames;
  r.steps += node.steps;
  r.pixels += plane * node.steps;
  ++r.id_planes;
  for (std::uint64_t i = 0; i < plane * node.steps; ++i) {
    r.colour += (node.y5[4 * i] != oracle.y5[4 * i]) + (node.y5[4 * i + 1] != oracle.y5[4 * i + 1]);
    r.bs += (node.y5[4 * i + 2] != oracle.y5[4 * i + 2]) + (node.y5[4 * i + 3] != oracle.y5[4 * i + 3]);
  }
  for (std::uint64_t i = 0; i < plane; ++i) r.ids += node.ids[i] != oracle.ids[i];
}

struct Entry {
  std::string name;
  std::vector<std::shared_ptr<const scene::FrameDescription>> frames;
  std::uint32_t steps, width, height;
  Resources resources;
  std::shared_ptr<const void> keep;  // what the resources and descriptions pin
};

std::vector<std::uint32_t> steps_list() {
  const char* v = std::getenv("PLD_OVERLAY2D_STEPS");
  std::vector<std::uint32_t> out;
  std::stringstream ss(v && *v ? v : "1");
  for (std::string t; std::getline(ss, t, ',');) out.push_back(std::uint32_t(std::stoul(t)));
  return out;
}

/// The corpus: the fixtures, then every frame of each package at each step count.
std::vector<Entry> corpus(PathStore& store) {
  std::vector<Entry> out;
  for (Fixture& f : fixtures(store))
    out.push_back({"fixture " + f.name, {f.d}, f.steps, 160, 90, [&store](const ir::Hash& h) { return store(h); }, {}});
  const char* v = std::getenv("PLD_OVERLAY2D_PACKAGES");
  std::stringstream ss(v ? v : "");
  for (std::string item; std::getline(ss, item, ',');) {
    const std::size_t at = item.rfind('@'), x = item.rfind('x');
    const std::string path = item.substr(0, at);
    const std::uint32_t w = std::uint32_t(std::stoul(item.substr(at + 1, x - at - 1)));
    const std::uint32_t h = std::uint32_t(std::stoul(item.substr(x + 1)));
    ir::Diagnostics diags;
    auto scene = scene::OpenedScene::open_file(path, diags);
    if (!scene) {
      ADD_FAILURE() << "package does not open: " << path;
      continue;
    }
    for (std::uint32_t n : steps_list()) {
      Entry e{path + " steps " + std::to_string(n), {}, n, w, h,
              [scene](const ir::Hash& k) -> std::span<const std::uint8_t> {
                const auto r = scene->evaluator().resource(k);
                return r ? *r : std::span<const std::uint8_t>{};
              },
              scene};
      scene::Worker worker(scene);
      for (std::int64_t fr = 0; fr < scene->duration(); ++fr) {
        ir::Diagnostics fd;
        auto d = worker.describe(fr, n, fd);
        if (!d) ADD_FAILURE() << path << " frame " << fr << " refused by N1";
        else e.frames.push_back(std::move(d));
      }
      out.push_back(std::move(e));
    }
  }
  return out;
}

std::shared_ptr<const RegistrySnapshot> harness_registry(const Options& o = {}) {
  return registry(o, register_capture);
}

/// Runs the corpus on `dev` with `reg`, against the oracle when there is one; returns the totals and prints a line per
/// entry.
Differences run_corpus(gpu::Device& dev, std::shared_ptr<const RegistrySnapshot> reg, Oracle* oracle, const char* arm) {
  PathStore store;
  Differences total;
  for (const Entry& e : corpus(store)) {
    Differences r;
    std::uint64_t expected_frames = e.frames.size(), expected_steps = 0, frames_run = 0;
    for (const auto& d : e.frames) {
      std::string error;
      const Planes node = run_node(dev, reg, d, e.resources, e.steps, e.width, e.height, error);
      EXPECT_TRUE(error.empty()) << e.name << ": " << error;
      if (!error.empty()) continue;
      ++frames_run;  // recorded, submitted, completed and captured, compared or not
      expected_steps += e.steps;
      if (!oracle) continue;
      compare(node, oracle->run(*d, e.steps, e.width, e.height, e.resources, tier0::Mode::Hybrid64), r);
    }
    std::printf("{\"arm\": \"%s\", \"entry\": \"%s\", \"frames_run\": %llu, \"frames\": %llu, \"frames_expected\": %llu, \"steps\": %llu, "
                "\"steps_expected\": %llu, \"pixels\": %llu, \"pixels_expected\": %llu, \"id_planes\": %llu, "
                "\"colour_words_differing\": %llu, \"bs_words_differing\": %llu, \"ids_differing\": %llu}\n",
                arm, e.name.c_str(), (unsigned long long)frames_run, (unsigned long long)r.frames, (unsigned long long)expected_frames,
                (unsigned long long)r.steps, (unsigned long long)(oracle ? expected_steps : 0),
                (unsigned long long)r.pixels,
                (unsigned long long)(oracle ? expected_steps * std::uint64_t(e.width) * e.height : 0),
                (unsigned long long)r.id_planes, (unsigned long long)r.colour, (unsigned long long)r.bs,
                (unsigned long long)r.ids);
    std::fflush(stdout);
    if (oracle) {
      EXPECT_EQ(r.frames, expected_frames) << e.name << ": coverage";
      EXPECT_EQ(r.steps, expected_steps) << e.name << ": coverage";
    }
    total.frames += r.frames;
    total.steps += r.steps;
    total.pixels += r.pixels;
    total.id_planes += r.id_planes;
    total.colour += r.colour;
    total.bs += r.bs;
    total.ids += r.ids;
  }
  return total;
}

std::unique_ptr<Oracle> oracle_for(gpu::Device& d) {
  if (!tk::runsKernels(d)) return nullptr;
  std::string why;
  auto o = Oracle::open(tk::executor(), why);
  if (!o) ADD_FAILURE() << why;
  return o;
}

TEST(Overlay2dCheck, NodeLevelIdentityWithTodaysResolve) {
  PLD_GPU_OPEN(d, tk::options());
  if (tk::runsKernels(*d)) {
    ASSERT_TRUE(tk::options().validation && d->validationState().api);
  }
  auto oracle = oracle_for(*d);
  const Differences r = run_corpus(*d, harness_registry(), oracle.get(), "node");
  EXPECT_EQ(r.colour, 0u);
  EXPECT_EQ(r.bs, 0u);
  EXPECT_EQ(r.ids, 0u);
  if (oracle) EXPECT_GT(r.frames, 0u);
  EXPECT_TRUE(tk::noErrors(*d));
  if (oracle) EXPECT_EQ(oracle->errors(), 0u);
}

TEST(Overlay2dCheck, AForcedCutToTheFinestChunkGivesEqualBytes) {
  PLD_GPU_OPEN(d, tk::options());
  auto oracle = oracle_for(*d);
  Options o;
  o.cut = Cut::Finest;
  const Differences r = run_corpus(*d, harness_registry(o), oracle.get(), "finest-cut");
  EXPECT_EQ(r.ok(), 0u);
  EXPECT_TRUE(tk::noErrors(*d));
}

TEST(Overlay2dCheck, TwoPoisonPatternsGiveEqualProducts) {
  PLD_GPU_COMPARES_KERNEL_BYTES(*tk::open());
  PathStore store;
  const auto all = fixtures(store);
  const auto reg = harness_registry();
  for (const Fixture& f : all) {
    if (f.name != "absent-opening-and-middle" && f.name != "one-step") continue;
    bool equal = false;
    const tk::Case run = [&](gpu::Device& dev) {
      std::string error;
      const Planes p = run_node(dev, reg, f.d, [&](const ir::Hash& h) { return store(h); }, f.steps, 160, 90, error);
      EXPECT_TRUE(error.empty()) << error;
      tk::Captures c(2);
      c[0].resize(p.y5.size() * 4);
      std::memcpy(c[0].data(), p.y5.data(), c[0].size());
      c[1].resize(p.ids.size() * 4);
      std::memcpy(c[1].data(), p.ids.data(), c[1].size());
      return c;
    };
    EXPECT_TRUE(tk::poisonRuns(run, equal)) << f.name;
    EXPECT_TRUE(equal) << f.name << ": a byte of the product or the ids was not written";
  }
}

// Each control moves one observable by one bounded step and must fail its own comparison only.
TEST(Overlay2dCheck, EachNegativeControlFailsItsOwnComparisonOnly) {
  PLD_GPU_OPEN(d, tk::options());
  auto oracle = oracle_for(*d);
  if (!oracle) GTEST_SKIP() << tk::kRunsNoKernels;
  struct Control {
    const char* name;
    std::shared_ptr<const gpu::ShaderModule> plain, ids;
    int observable;  // 0 colour, 1 b_s, 2 ids
  };
  for (const Control& c : {Control{"colour", controls::overlay2d_colour_resolve(), controls::overlay2d_colour_resolve_ids(), 0},
                           Control{"bs", controls::overlay2d_bs_resolve(), controls::overlay2d_bs_resolve_ids(), 1},
                           Control{"ids", controls::overlay2d_ids_resolve(), controls::overlay2d_ids_resolve_ids(), 2}}) {
    Options o;
    o.plain = c.plain;
    o.ids = c.ids;
    const Differences r = run_corpus(*d, harness_registry(o), oracle.get(), c.name);
    EXPECT_EQ(r.colour > 0, c.observable == 0) << c.name;
    EXPECT_EQ(r.bs > 0, c.observable == 1) << c.name;
    EXPECT_EQ(r.ids > 0, c.observable == 2) << c.name;
  }
  EXPECT_TRUE(tk::noErrors(*d));
}

}  // namespace
}  // namespace palladion::render::overlay2d::test
