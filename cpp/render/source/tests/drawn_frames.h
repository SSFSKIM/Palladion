// A built scene's frames, drawn through the loop as a film's are, 8 bits a channel.
#pragma once
#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "palladion/gpu/testkit.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/render/materials/materials.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"
#include "palladion/scene/frame_program.h"

namespace palladion::render::source::test {

using Pictures = std::vector<std::vector<std::uint8_t>>;

struct Drawing {
  std::uint32_t width, height, steps = 1, frames = 1;
  std::uint64_t dispatch_ns = 0;  // 0: the preset's
  std::string overlay = "tier0";  // Parts::overlay and layers
  bool layers = false;
  bool rays = true;        // where the device has them
  bool two_views = false;  // a frame of several steps is blurred from two views of it
  std::shared_ptr<const ir::Blobs> blobs = nullptr;  // of the points that are data over time
  materials::Often often = materials::Often::Every;
  std::uint32_t sums = 0;  // not 0: with all the light, as so many sums have it (render/traced/traced.h)
};

/// The scene's first frames, or into `refused` why there are none.
inline void draw_frames(gpu::Device& device, const std::shared_ptr<const scene::OpenedScene>& scene, const Drawing& ask, Pictures& out, std::string* refused = nullptr) {
  using namespace std::chrono_literals;
  using U = std::uint32_t;
  Brought brought = brought_by(scene);
  if (ask.blobs) brought.blobs = ask.blobs;
  const auto workers = std::make_shared<SceneWorkers>(scene, brought);
  if (const char* to = std::getenv("PLD_KEEP_MSL"); to && brought.shaders)
    for (const auto& sh : brought.shaders->shaders())
      for (const auto& m : {sh.module, sh.place})
        if (m && !m->msl.empty()) std::ofstream(std::string(to) + "/" + std::to_string(std::hash<std::string>{}(m->msl)) + "." + sh.name.substr(sh.name.find_last_of('/') + 1) + ".metal") << m->msl;  // TEMPORARY
  Parts parts;
  parts.rays = ask.rays && device.facts().rays.enabled, parts.two_views = ask.two_views, parts.traced = ask.sums != 0;
  parts.overlay = ask.overlay, parts.layers = ask.layers;
  auto registry = make_registry(device.deviceClass(), parts);
  if (workers->brought.shaders) registry = add_shaders(*registry, workers->brought.shaders);
  if (workers->brought.rows) registry = add_rows(*registry, workers->brought.rows);
  if (workers->brought.world) registry = add_world(*registry);
  if (workers->brought.finish) registry = add_finish(*registry);
  const auto preset = make_preset("preview", *registry, device, [&](schema::PresetT& p) {
    p.settings->output_width = ask.width, p.settings->output_height = ask.height, p.settings->shutter_steps = ask.steps, p.settings->shutter_angle = 360;
    for (auto& line : p.class_preferences)
      if (materials::asks(line->node)) line->implementations = {materials::group_of(ask.often)};
    if (!ask.dispatch_ns) return;
    std::erase_if(p.tuning->entries, [](const auto& e) { return e->name == "dispatch_ns"; });
    auto t = std::make_unique<schema::TuningEntryT>();
    t->name = "dispatch_ns", t->value = ask.dispatch_ns;
    p.tuning->entries.push_back(std::move(t));
  });
  const std::uint64_t errors = device.errorCount();
  loop::Engine engine(device, {});
  std::vector<std::int64_t> frames(ask.frames);
  for (U k = 0; k < ask.frames; ++k) frames[k] = k;
  loop::EngineJob job;
  job.registry = registry, job.preset = preset;
  job.pipelines = begin_pipelines(*registry, *preset, device);
  job.renderEpoch = render_epoch({}, *registry, device);
  graph::TodayRoots roots{{graph::OutputKind::Rgba8}, false, false, ask.two_views};
  roots.sums = ask.sums;
  const auto source = std::make_shared<PackageSource>(workers, frames, registry, preset, engine.residents(), roots);
  job.spec.id = 1;
  job.spec.streams.push_back({source->positions(), 0});
  job.source = source;
  media::LoopRawSinkOptions raw;
  raw.format = {ask.width, ask.height, {30, 1}};
  out.clear();
  raw.deliver = [&](U, std::span<const std::uint8_t> bytes) { return out.emplace_back(bytes.begin(), bytes.end()), true; };
  std::string why;
  job.sinks.push_back(media::createLoopRawSink(raw, &why));
  ASSERT_TRUE(job.sinks.back()) << why;
  engine.add(std::move(job));
  ASSERT_TRUE(engine.wait(1, 1200s) && engine.settle(1200s)) << "the job did not end";
  for (const gpu::Incident& i : device.errors(errors).incidents) ADD_FAILURE() << i.codeName << ": " << i.text;
  if (refused) *refused = engine.failureText(1);
  else ASSERT_EQ(engine.failure(1), loop::Failure::None) << engine.failureText(1);
  if (const char* to = std::getenv("PLD_KEEP"))  // the pictures, in the order they are drawn, to look at
    for (const auto& picture : out) {
      static int number = 0;
      const std::string test = ::testing::UnitTest::GetInstance()->current_test_info()->name();
      std::ofstream file(std::string(to) + "/" + test + "." + std::to_string(number++) + ".ppm", std::ios::binary);
      file << "P6 " << ask.width << " " << ask.height << " 255\n";
      for (std::size_t k = 0, each = picture.size() / (std::size_t(ask.width) * ask.height); k + 2 < picture.size(); k += each) file.write(reinterpret_cast<const char*>(picture.data()) + k, 3);
    }
}

/// The most two pictures are apart in a channel, and how many channels are apart by more than one code.
inline std::pair<int, std::size_t> apart(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
  int most = a.size() == b.size() ? 0 : 999;
  std::size_t many = 0;
  for (std::size_t k = 0; k < std::min(a.size(), b.size()); ++k) {
    const int off = std::abs(int(a[k]) - int(b[k]));
    most = std::max(most, off), many += off > 1;
  }
  return {most, many};
}
/// Two kernels of one formula, compiled each by itself, round their light apart: by one code, and one channel of 10,000 by two.
inline void expect_alike(const Pictures& a, const Pictures& b) {
  ASSERT_EQ(a.size(), b.size());
  for (std::size_t k = 0; k < a.size(); ++k) {
    const auto [most, many] = apart(a[k], b[k]);
    EXPECT_LE(most, many * 10'000 <= a[k].size() ? 2 : 1) << "frame " << k << ": " << many << " channels of " << a[k].size() << " by more than one code";
  }
}

}  // namespace palladion::render::source::test
