// A package's frames with all of their light, through the frame loop: for the tests and for pld-traced-frames.
#pragma once
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "palladion/media/loop_sinks.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"
#include "palladion/render/source/sums.h"
#include "palladion/render/traced/traced.h"

namespace palladion::render::traced::test {

struct FramesAsk {
  std::uint32_t width = 480, height = 270, samples = 64, steps = 1;
  float angle = 180;  // of the shutter, where it has steps
  bool in_parts = true;  // each frame's sum part by part (source/sums.h), or as one work
  std::function<void(std::uint32_t at, std::span<const std::uint8_t> rgba)> deliver;
};
struct FramesMade {
  std::string failure;          // "" where all came out
  double seconds = 0;
  std::vector<ir::Hash> bytes;  // of each frame
};

inline FramesMade make_frames(gpu::Device& device, const std::shared_ptr<source::SceneWorkers>& workers, const std::vector<std::int64_t>& frames, const FramesAsk& ask) {
  using namespace std::chrono_literals;
  FramesMade out;
  source::Parts parts;
  parts.rays = parts.traced = true, parts.rows = workers->brought.rows;
  loop::EngineJob job = source::make_job(device, ir::blake3(std::span<const std::uint8_t>()), "preview", [&](schema::PresetT& preset) {
    auto& s = *preset.settings;
    s.output_width = ask.width, s.output_height = ask.height, s.shutter_steps = ask.steps;
    if (ask.steps > 1) s.shutter_angle = ask.angle;
  }, parts);
  loop::EngineOptions options;
  if (std::getenv("PLD_TRACED_ATTEMPTS"))
    options.onInstance = [](loop::JobId, std::uint32_t at, bool again, const graph::Instance& i) {
      std::string of;
      for (const graph::Unit& u : i.units) {
        of += " [";
        for (const std::uint32_t w : u.works) of += (of.back() == '[' ? "" : " ") + (i.works[w].nodes.empty() ? std::string("-") : i.works[w].nodes[0]->kind->id.substr(7));
        of += "]";
      }
      std::fprintf(stderr, "position %u%s:%s\n", at, again ? " again" : "", of.c_str());
      if (*std::getenv("PLD_TRACED_ATTEMPTS") == '2') std::fprintf(stderr, "%s\n", i.print().c_str());
    };
  loop::Engine engine(device, options);
  const source::OverlayStores kept = source::OverlayStores::make();
  const auto plans = std::make_shared<graph::PlanMemo>();
  const auto of = [&](std::uint32_t samples) -> std::shared_ptr<loop::JobSource> {
    graph::TodayRoots roots{{graph::OutputKind::Rgba8}};
    roots.samples = samples;
    return std::make_shared<source::PackageSource>(workers, frames, job.registry, job.preset, engine.residents(), roots, source::ViewBounds::Whole, source::Positions::Frames, std::span<const ir::Hash>{}, kept, plans);
  };
  const auto source = std::make_shared<source::SumsSource>(of, ask.in_parts ? parts_of(ask.width, ask.height, ask.samples) : std::vector{ask.samples}, std::uint32_t(frames.size()));
  out.bytes.resize(frames.size());
  media::LoopRawSinkOptions raw;
  raw.format = {ask.width, ask.height, {60, 1}};
  raw.deliver = [&](std::uint32_t at, std::span<const std::uint8_t> b) {
    if (at < out.bytes.size()) out.bytes[at] = ir::blake3(b);
    if (ask.deliver) ask.deliver(at, b);
    return true;
  };
  auto sink = media::createLoopRawSink(raw, &out.failure);
  if (!sink) return out;
  out.failure.clear();
  job.spec.id = 1;
  job.spec.streams.push_back({source->positions(), 0});
  job.source = source;
  job.sinks.push_back(std::move(sink));
  const auto start = std::chrono::steady_clock::now();
  engine.add(std::move(job));
  if (!engine.wait(1, 3600s) || !engine.settle(60s)) {
    std::fprintf(stderr, "the job did not end\n");
    std::_Exit(2);
  }
  out.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  if (engine.failure(1) != loop::Failure::None) out.failure = engine.failureText(1);
  return out;
}

}  // namespace palladion::render::traced::test
