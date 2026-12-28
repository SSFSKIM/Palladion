// A job of the programs here that draw a scene's 2D video: made once, so that what one times is what another compares.
#pragma once
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>

#include "loop_rate.h"
#include "palladion/media/video.h"
#include "palladion/render/loop/finish.h"
#include "palladion/render/loop/fused_outputs.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"
#include "palladion/render/view3d/glow.h"

namespace palladion::render::source::rate {

inline void require(bool ok, const std::string& message) {
  if (!ok) throw std::runtime_error(message);
}

inline std::uint32_t number(std::string_view s) {
  std::uint32_t n = 0;
  auto [p, error] = std::from_chars(s.begin(), s.end(), n);
  require(error == std::errc{} && p == s.end(), "invalid number: " + std::string(s));
  return n;
}

// More than one only by hand: a video here is what every built-in preset draws, one step.
inline std::uint32_t shutter_steps() {
  const char* steps = std::getenv("PLD_SHUTTER_STEPS");
  return steps ? number(steps) : 1;
}

// The scene's frame that a video begins with, where not its first: a stretch of a long film.
inline std::uint32_t first_frame() {
  const char* first = std::getenv("PLD_FIRST");
  return first ? number(first) : 0;
}

// PLD_PIPELINE_CACHE: a directory where the GPU layer keeps the pipelines that it has made, as a daemon does. A series of
// programs then makes each once; no clock runs while they are made.
inline std::string kept_pipelines() {
  const char* dir = std::getenv("PLD_PIPELINE_CACHE");
  return dir ? dir : "";
}

// As a film draws its 3D: where that moves, looked up in two views of it. Else each step is drawn.
inline bool views() {
  const char* two = std::getenv("PLD_TWO_VIEWS");
  return two && number(two);
}

inline loop::EngineJob prepare(gpu::Device& d, const media::VideoFormat& format, const ir::Hash& build, const std::string& overlay,
                               bool passes, bool finish, const source::SceneWorkers& workers) {
  source::Parts parts;
  parts.overlay = overlay;
  parts.rows = workers.brought.rows;
  if (views()) parts.two_views = parts.lit = parts.cards = true;
  if (finish) parts.outputs = [](graph::Registry& r) { loop::register_output_kinds(r), loop::register_fused_outputs(r), loop::register_finish(r), view3d::register_glow_light(r); };
  if (const char* layers = std::getenv("PLD_LAYERS")) parts.layers = number(layers) != 0;  // 0: everything drawn in every frame
  if (const char* soft = std::getenv("PLD_SOFT")) parts.soft = number(soft) != 0;  // 0: the processor draws every blurred picture
  return source::make_job(d, build, "preview", [&](schema::PresetT& preset) {
    auto& settings = *preset.settings;
    settings.output_width = format.width;
    settings.output_height = format.height;
    settings.shutter_steps = shutter_steps();
    require(settings.samples_3d == 4 && settings.view_transform.empty() && settings.output_transform == "sRGB",
            "expected 4x AgX to sRGB");
    if (const char* output = std::getenv("PLD_OUTPUT")) settings.output_transform = output;  // of a timed run to surfaces: "PQ"
    if (passes) time_nodes(preset);
  }, parts);
}

}  // namespace palladion::render::source::rate
