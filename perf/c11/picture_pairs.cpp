// Compare adjacent float buffers in memory. Never substitute a thumbnail,
// encoded movie, quantized digest, or a composited 2D proxy for Tier 1.
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/daemon/lint/overlay_pdl.h"
#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "palladion/ir/keys.h"
#include "palladion/reference/exact.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/resolve.h"

namespace ir = palladion::ir;
namespace S = palladion::schema;
namespace lint = palladion::daemon::lint;
namespace ref = palladion::reference;
namespace t0 = palladion::render::tier0;

constexpr int kWidth = 1920, kHeight = 1080;

int main(int argc, char** argv) try {
  if (argc != 3 || (std::strcmp(argv[2], "exact") && std::strcmp(argv[2], "overlay")))
    throw std::invalid_argument("usage: pld-picture-pairs PACKAGE exact|overlay");
  const bool exact = std::strcmp(argv[2], "exact") == 0;
  std::string error;
  auto bytes = ir::read_file(argv[1], error);
  if (!bytes) throw std::runtime_error(error);
  ir::Diagnostics diagnostics;
  auto container = ir::parse_container(*bytes, ir::Verify::Full, diagnostics);
  if (!container) throw std::runtime_error("invalid package");
  auto scene = palladion::eval::SceneEvaluator::create(*container, diagnostics);
  if (!scene) throw std::runtime_error("invalid scene");

  t0::ThreadPool pool(exact ? 1 : 2);
  t0::StripBuilder builder(pool);
  t0::StripBuffer strips;
  t0::Overlay overlay;
  std::vector<float> previous;
  for (std::int64_t i = 0; i < scene->duration(); ++i) {
    auto snapshot = scene->snapshot(i, 1, diagnostics);
    if (!snapshot) throw std::runtime_error("snapshot failed at " + std::to_string(i));
    const auto& frame = *flatbuffers::GetRoot<S::FrameSnapshot>(snapshot->data());
    const auto emit = [&](const char* status) {
      std::printf("[%lld,\"%s\",\"%s\"]\n", static_cast<long long>(i), ir::frame_key(frame).hex().c_str(), status);
    };
    const auto* t = frame.tier1();
    if (t && ((t->draws() && t->draws()->size()) || (t->cards() && t->cards()->size()))) {
      previous.clear();
      emit("tier1");
      continue;
    }
    if (exact) {
      std::vector<std::uint8_t> pdl;
      try {
        pdl = lint::overlay_pdl(frame, [&](const ir::Hash& h) { return scene->resource(h); }, {kWidth, kHeight});
      } catch (const std::invalid_argument& e) {
        // PDL v1 has byte paints. Never round to get a comparable frame.
        if (std::string(e.what()).find("PDL v1 stores codes") == std::string::npos) throw;
        previous.clear();
        emit("color");
        continue;
      }
      auto list = ref::pdl::parse(pdl.data(), pdl.size());
      overlay.rgba = ref::render_exact(list, 0, 1, {.threads = 2}).px;
    } else {
      // Independent CPU Tier 0 control. Transparent RGBA only: no backdrop,
      // coverage side planes or entity IDs are compared in this mode.
      t0::OverlayLists lists;
      t0::overlay_lists(frame, kWidth, kHeight, [&](const S::Hash256& hash) {
        ir::Hash h;
        for (int j = 0; j < 32; ++j) h.bytes[j] = hash.bytes()->Get(j);
        return scene->resource(h).value();
      }, t0::kFlattenTolerance, lists);
      if (lists.steps.size() != 1) throw std::runtime_error("expected one overlay step");
      builder.build(lists.steps.front(), {}, strips);
      t0::resolve(strips, pool, overlay);
    }
    const auto& pixels = overlay.rgba;
    if (pixels.size() != kWidth*kHeight*4) throw std::runtime_error("wrong frame size");
    emit(previous.empty() ? "start" :
         std::memcmp(pixels.data(), previous.data(), pixels.size()*sizeof(float)) == 0 ? "equal" : "different");
    previous.swap(overlay.rgba);
  }
  return 0;
} catch (const std::exception& e) {
  std::fprintf(stderr, "pld-picture-pairs: %s\n", e.what());
  return 1;
}
