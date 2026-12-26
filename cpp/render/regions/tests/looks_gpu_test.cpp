// Each view transform of the build's table on the GPU against its definition on the CPU (the closed-form runner's tone maps:
// OpenColorIO's processor, Khronos's text, the page of the look film), over colours from the dark to 2,000 times white.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <random>
#include <vector>

#include "ocio_views.h"
#include "palladion/gpu/testkit.h"
#include "palladion/ir/light_colour.h"
#include "palladion/reference/closedform.h"
#include "palladion/reference/closedform_kit.h"
#include "palladion/shaders/pld_looks_check_shaders.h"

namespace palladion::render::regions {
namespace {

namespace tk = gpu::testkit;
namespace cf = reference::closedform;
using U = std::uint32_t;
using Four = std::array<float, 4>;
struct LooksPush {
  std::uint64_t light, shown, tables;
  U count, view;
};
static_assert(sizeof(LooksPush) == looks::push::looks_check::g::size);

// Slot 0 the light, 1 the tables, 2 what is shown, 3 that read back.
void shown_by(gpu::Device& d, gpu::Pipeline* pipe, U view, const std::vector<Four>& light, std::vector<Four>& out) {
  const auto& table = frame::detail::kOcio;
  const std::uint64_t colours = light.size() * sizeof(Four), tables = table.table_floats * sizeof(float);
  gpu::PassGraph graph;
  graph.slots = {{.memory = gpu::Memory::Stream, .key = 1, .bytes = colours, .texture = {}}, {.memory = gpu::Memory::Stream, .key = 2, .bytes = tables, .texture = {}},
                 {.memory = gpu::Memory::Scratch, .key = 3, .bytes = colours, .texture = {}}, {.memory = gpu::Memory::Readback, .key = 4, .bytes = colours, .texture = {}}};
  graph.uses = {{0, gpu::Access::Read, gpu::kStageCompute}, {1, gpu::Access::Read, gpu::kStageCompute}, {2, gpu::Access::Write, gpu::kStageCompute},
                {2, gpu::Access::Read, gpu::kStageCopy}, {3, gpu::Access::Write, gpu::kStageCopy}};
  graph.passes = {{gpu::PassKind::Compute, 0, 3}, {gpu::PassKind::Copy, 3, 2}};
  graph.lists = {{0, 2}};
  graph.segments = {{0, 1}};
  auto frame = tk::admit(d, graph);
  ASSERT_TRUE(frame);
  std::memcpy(frame->stream(1, colours).bytes.data(), light.data(), colours);
  std::memcpy(frame->stream(2, tables).bytes.data(), table.table, tables);
  auto rec = d.record(frame, graph);
  ASSERT_EQ(rec->state(), gpu::RecordingState::Recording) << rec->refusal();
  auto* e = rec->list(0)->compute(0);
  ASSERT_TRUE(e) << rec->refusal();
  const LooksPush p{e->address(0), e->address(2), e->address(1), U(light.size()), view};
  e->dispatch(pipe, &p, sizeof p, (p.count + 63) / 64);
  e->end();
  ASSERT_TRUE(rec->list(0)->copy(1, 0, 0, colours) && rec->list(0)->end()) << rec->refusal();
  out.clear();
  rec->onSegment([&, raw = rec.get()](gpu::SegmentEvent&) {
    const auto data = raw->readback(3);
    if (data.size() < colours) return;
    out.resize(light.size());
    std::memcpy(out.data(), data.data(), colours);
  });
  const gpu::SegmentRef part{rec, 0};
  const auto serial = d.submit({&part, 1});
  ASSERT_NE(serial, 0u) << rec->refusal();
  EXPECT_EQ(d.wait(serial).outcome, gpu::Outcome::Completed);
  frame->release();
  ASSERT_EQ(out.size(), light.size());
}

// The 10-bit code, before it is rounded, of a channel of the light on PQ, over Rec. 2020's primaries and white at 203 nits.
double pq_code(double v) {
  const double y = std::pow(std::max(v * 203 / 10000, 0.), 2610. / 16384);
  return 64 + 876 * std::pow((3424. / 4096 + 2413. / 128 * y) / (1 + 2392. / 128 * y), 2523. / 32);
}
double worst_code(const cf::Rgb& a, const cf::Rgb& b, bool pq) {
  const auto code = [&](cf::Rgb c, int i) { return pq ? pq_code(ir::to_light(c)[std::size_t(i)]) : 255 * cf::srgb_encode(std::clamp(c[std::size_t(i)], 0., 1.)); };
  double most = 0;
  for (int i = 0; i < 3; ++i) most = std::max(most, std::abs(code(a, i) - code(b, i)));
  return most;
}

TEST(LooksGpu, EachViewIsWithinItsDefinition) {
  PLD_GPU_OPEN(d, tk::options());
  if (!tk::runsKernels(*d)) GTEST_SKIP() << tk::kRunsNoKernels;
  std::vector<Four> light;
  // Every hue from grey to pure, dark to far above white, and colours of Rec. 2020 that sRGB doesn't have.
  std::mt19937 random(5);
  std::uniform_real_distribution<double> u(0, 1);
  for (int i = 0; i < 40000; ++i) {
    const double bright = std::exp2(-10 + 21 * u(random)), purity = i % 3 == 0 ? 1 : i % 3 == 1 ? 3 : 10;
    cf::Rgb c{std::pow(u(random), purity), std::pow(u(random), purity), std::pow(u(random), purity)};
    const double most = std::max({c[0], c[1], c[2], 1e-9});
    for (double& v : c) v *= bright / most;
    if (i % 2 == 0) c = ir::to_light(c);
    light.push_back({float(c[0]), float(c[1]), float(c[2]), 1});
  }
  for (const cf::Rgb& c : {cf::Rgb{0, 0, 0}, {.18, .18, .18}, {1, 1, 1}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 0}, {0, 1, 1}, {1, 0, 1}, {-1, -1, -1}})
    light.push_back({float(c[0]), float(c[1]), float(c[2]), 1});
  auto pipe = d->computePipeline(gpu::ComputePipelineDesc{looks::looks_check(), "csLooks", "looks"});
  ASSERT_TRUE(pipe);
  const auto& table = frame::detail::kOcio;
  for (std::size_t k = 0; k < table.count; ++k) {
    const std::string name = table.views[k].name;
    SCOPED_TRACE(name);
    const bool pq = name.ends_with(" on PQ");
    const cf::ToneMap must = cf::tone_map(name, cf::kit::Scene::unit_exposure_ev100());
    std::vector<Four> got;
    ASSERT_NO_FATAL_FAILURE(shown_by(*d, pipe.get(), table.views[k].shader_id, light, got));
    double worst = 0, top = 0;
    std::size_t at = 0;
    for (std::size_t i = 0; i < light.size(); ++i) {
      const cf::Rgb g{got[i][0], got[i][1], got[i][2]};
      const double off = worst_code(g, must(ir::from_light(cf::Rgb{light[i][0], light[i][1], light[i][2]})), pq);
      if (!(off <= worst)) worst = off, at = i;
      top = std::max({top, g[0], g[1], g[2]});
    }
    std::printf("[looks] %-28s up to %.4f codes of %d bits off, at %g %g %g; the brightest channel %.3f\n", name.c_str(), worst, pq ? 10 : 8, light[at][0], light[at][1], light[at][2], top);
    EXPECT_LE(worst, pq ? .1 : .5);
    EXPECT_LE(top, pq ? 1000. / 203 + 1e-4 : 1.0001);
  }
  // For tests/reference/vivid_soft.py: how many colours, the light, then film, vivid and soft at each of three peaks.
  if (const char* path = std::getenv("PALLADION_LOOKS_OUT")) {
    std::ofstream file(path, std::ios::binary);
    const auto put = [&](const std::vector<Four>& v) { file.write(reinterpret_cast<const char*>(v.data()), std::streamsize(v.size() * sizeof(Four))); };
    const float count = float(light.size());
    file.write(reinterpret_cast<const char*>(&count), sizeof count);
    put(light);
    std::vector<U> ids;
    for (const char* name : {"film 2", "Khronos PBR Neutral", "AgX", "film 2 on PQ", "Khronos PBR Neutral on PQ", "AgX on PQ"})
      for (std::size_t k = 0; k < table.count; ++k)
        if (std::string(table.views[k].name) == name) ids.push_back(table.views[k].shader_id);
    ASSERT_EQ(ids.size(), 6u);
    for (U look = 0; look < 3; ++look) ids.push_back(1000 + look);  // what bloom starts from
    for (const U id : ids) {
      std::vector<Four> got;
      ASSERT_NO_FATAL_FAILURE(shown_by(*d, pipe.get(), id, light, got));
      put(got);
    }
  }
  EXPECT_TRUE(tk::noErrors(*d));
}

}  // namespace
}  // namespace palladion::render::regions
