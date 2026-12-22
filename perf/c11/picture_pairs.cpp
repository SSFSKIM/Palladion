// Compare adjacent or original/edit float buffers in memory. Never substitute a thumbnail,
// encoded movie, quantized digest, or a composited 2D proxy for Tier 1.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/daemon/lint/overlay_pdl.h"
#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "palladion/ir/hash.h"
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

using Scene = palladion::eval::SceneEvaluator;

static bool has_tier1(const S::FrameSnapshot& frame) {
  const auto* t = frame.tier1();
  return t && ((t->draws() && t->draws()->size()) || (t->cards() && t->cards()->size()));
}

// Transparent CPU Tier 0 RGBA only: no backdrop, coverage side planes or entity IDs.
static void render(Scene& scene, const S::FrameSnapshot& frame, t0::StripBuilder& builder,
                   t0::StripBuffer& strips, t0::ThreadPool& pool, t0::Overlay& overlay) {
  t0::OverlayLists lists;
  t0::overlay_lists(frame, kWidth, kHeight, [&](const S::Hash256& hash) {
    ir::Hash h;
    for (int j = 0; j < 32; ++j) h.bytes[j] = hash.bytes()->Get(j);
    return scene.resource(h).value();
  }, t0::kFlattenTolerance, lists);
  if (lists.steps.size() != 1) throw std::runtime_error("expected one overlay step");
  builder.build(lists.steps.front(), {}, strips);
  t0::resolve(strips, pool, overlay);
  if (overlay.rgba.size() != kWidth*kHeight*4) throw std::runtime_error("wrong frame size");
}

static void compare_edits(Scene& before, Scene& after, ir::Diagnostics& diagnostics) {
  if (before.duration() != after.duration() || before.grid().num() != after.grid().num() ||
      before.grid().den() != after.grid().den()) throw std::invalid_argument("different timelines");
  t0::ThreadPool pool(2);
  t0::StripBuilder builder(pool);
  t0::StripBuffer strips;
  t0::Overlay left, right;
  for (std::int64_t i = 0; i < before.duration(); ++i) {
    auto a = before.snapshot(i, {1}, diagnostics);
    auto b = after.snapshot(i, {1}, diagnostics);
    if (!a || !b) throw std::runtime_error("snapshot failed at " + std::to_string(i));
    const auto& original = *flatbuffers::GetRoot<S::FrameSnapshot>(a->data());
    const auto& edit = *flatbuffers::GetRoot<S::FrameSnapshot>(b->data());
    if (has_tier1(original) || has_tier1(edit)) throw std::invalid_argument("expected 2D-only packages");
    const auto first = ir::frame_key(original).hex(), second = ir::frame_key(edit).hex();
    std::printf("[%lld,\"%s\",\"%s\",", static_cast<long long>(i), first.c_str(), second.c_str());
    if (first == second) {
      std::puts("null,null]");  // an excluded position, not a measured zero
      continue;
    }
    render(before, original, builder, strips, pool, left);
    render(after, edit, builder, strips, pool, right);
    int pixels = 0, cells = 0;
    for (int y = 0; y < kHeight; y += 4) {
      for (int x = 0; x < kWidth; x += 64) {
        int changed = 0;
        for (int row = y; row < y+4; ++row) {
          const int start = 4*(row*kWidth+x);
          const float *l = left.rgba.data()+start, *r = right.rgba.data()+start;
          if (!std::memcmp(l, r, 64*4*sizeof(float))) continue;
          for (int j = 0; j < 64*4; j += 4)
            changed += std::memcmp(l+j, r+j, 4*sizeof(float)) != 0;
        }
        pixels += changed;
        cells += changed != 0;
      }
    }
    std::printf("%d,%d]\n", pixels, cells);
  }
}

int main(int argc, char** argv) try {
  const bool edits = argc == 4 && !std::strcmp(argv[2], "edits");
  const bool digests = argc == 3 && !std::strcmp(argv[2], "overlay-digests");
  const bool luma = argc == 3 && !std::strcmp(argv[2], "luma");
  const bool rgb = argc == 3 && !std::strcmp(argv[2], "rgb24");
  const bool movie = luma || rgb;
  if (!edits && !digests && !movie && (argc != 3 || (std::strcmp(argv[2], "exact") && std::strcmp(argv[2], "overlay"))))
    throw std::invalid_argument("usage: pld-picture-pairs PACKAGE exact|overlay|overlay-digests|luma|rgb24|edits REVISION");
  const bool exact = std::strcmp(argv[2], "exact") == 0;
  std::string error;
  auto bytes = ir::read_file(argv[1], error);
  if (!bytes) throw std::runtime_error(error);
  ir::Diagnostics diagnostics;
  auto container = ir::parse_container(*bytes, ir::Verify::Full, diagnostics);
  if (!container) throw std::runtime_error("invalid package");
  auto scene = palladion::eval::SceneEvaluator::create(*container, diagnostics);
  if (!scene) throw std::runtime_error("invalid scene");

  if (edits) {
    auto other = ir::read_file(argv[3], error);
    if (!other) throw std::runtime_error(error);
    auto package = ir::parse_container(*other, ir::Verify::Full, diagnostics);
    if (!package) throw std::runtime_error("invalid revision");
    auto revision = Scene::create(*package, diagnostics);
    if (!revision) throw std::runtime_error("invalid revised scene");
    compare_edits(*scene, *revision, diagnostics);
    return 0;
  }

  t0::ThreadPool pool(exact ? 1 : 2);
  t0::StripBuilder builder(pool);
  t0::StripBuffer strips;
  t0::Overlay overlay;
  std::vector<float> previous;
  std::vector<std::uint8_t> plane(kWidth*kHeight*(rgb ? 3 : luma ? 1 : 0));
  for (std::int64_t i = 0; i < scene->duration(); ++i) {
    auto snapshot = scene->snapshot(i, {1}, diagnostics);
    if (!snapshot) throw std::runtime_error("snapshot failed at " + std::to_string(i));
    const auto& frame = *flatbuffers::GetRoot<S::FrameSnapshot>(snapshot->data());
    const auto emit = [&](const char* status) {
      std::printf("[%lld,\"%s\",\"%s\"]\n", static_cast<long long>(i), ir::frame_key(frame).hex().c_str(), status);
    };
    if (has_tier1(frame)) {
      if (digests || movie) throw std::invalid_argument("expected a 2D-only package");
      previous.clear();
      emit("tier1");
      continue;
    }
    if (exact) {
      std::vector<std::uint8_t> pdl;
      try {
        pdl = lint::overlay_pdl(frame, [&](const ir::Hash& h) { return scene->resource(h); }, {kWidth, kHeight});
      } catch (const std::invalid_argument& e) {
        // Both PDL versions require byte backgrounds. Never round to get a comparable frame.
        if (std::string(e.what()).find("PDL v1 stores codes") == std::string::npos) throw;
        previous.clear();
        emit("color");
        continue;
      }
      auto list = ref::pdl::parse(pdl.data(), pdl.size());
      overlay.rgba = ref::render_exact(list, 0, 1, {.threads = 2}).px;
    } else {
      render(*scene, frame, builder, strips, pool, overlay);
    }
    const auto& pixels = overlay.rgba;
    if (pixels.size() != kWidth*kHeight*4) throw std::runtime_error("wrong frame size");
    if (digests) {
      // Compare across edits of unequal length without retaining two movies.
      // Hash precisely the float bytes compared below, including signed zero.
      emit(ir::blake3({reinterpret_cast<const std::uint8_t*>(pixels.data()), pixels.size()*sizeof(float)})
               .hex().c_str());
      continue;
    }
    if (movie) {
      // RGB24 or nominal studio-range Y'601 from premultiplied display RGB over black.
      // Quantize after compositing, never the paints or the equality probe.
      const auto* bg = frame.view() ? frame.view()->background() : nullptr;
      if (!bg || bg->x() != 0 || bg->y() != 0 || bg->z() != 0)
        throw std::invalid_argument("movie output needs a black background");
      for (std::size_t j = 0; j < kWidth*kHeight; ++j) {
        const float* p = pixels.data() + 4*j;
        if (rgb) {
          for (int c = 0; c < 3; ++c)
            plane[3*j+c] = static_cast<std::uint8_t>(.5 + std::clamp(double(p[c]), 0., 1.)*255.);
          continue;
        }
        const double y = 65.481*p[0] + 128.553*p[1] + 24.966*p[2];
        plane[j] = static_cast<std::uint8_t>(16.5 + std::clamp(y, 0., 219.));
      }
      if (std::fwrite(plane.data(), 1, plane.size(), stdout) != plane.size())
        throw std::runtime_error("failed to stream movie");
      continue;
    }
    emit(previous.empty() ? "start" :
         std::memcmp(pixels.data(), previous.data(), pixels.size()*sizeof(float)) == 0 ? "equal" : "different");
    previous.swap(overlay.rgba);
  }
  if (movie && std::fflush(stdout)) throw std::runtime_error("failed to flush movie");
  return 0;
} catch (const std::exception& e) {
  std::fprintf(stderr, "pld-picture-pairs: %s\n", e.what());
  return 1;
}
