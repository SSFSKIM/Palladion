// Private Linux CPU source. Every record on stdout: 64 ASCII frame-key
// bytes, then one tight 1920x1080 RGBA8 picture. No donor, no frame cache.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "palladion/ir/keys.h"
#include "palladion/ir/snapshot.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/resolve.h"
#include "cpp/render/regions/tests/no_view_fold.h"
#ifdef PQ_TANGENT_BORROW
#include "tangent_borrow.h"
#endif

using namespace palladion;
namespace t = palladion::render::tier0;
namespace fold = no_view_fold;
constexpr int W = 1920, H = 1080;
static_assert(std::endian::native == std::endian::little);

void need(bool ok, const char* reason) {
  if (!ok) throw std::runtime_error(reason);
}

// regions/src/composite.cpp::upload: signed double decode, float, half.
float upload(double v) {
  need(std::isfinite(v), "nonfinite background");
  const double a = std::abs(v);
  const double linear = a <= .04045 ? a / 12.92 : std::pow((a + .055) / 1.055, 2.4);
  return float(_Float16(float(std::copysign(std::min(linear, 65504.0), v))));
}

template<class T> bool any(const T* list) { return list && list->size() != 0; }

#ifndef PQ_TANGENT_BORROW
void write_record(const std::string& key, const std::vector<uint32_t>& rgba) {
  need(key.size() == 64 && std::fwrite(key.data(), 1, key.size(), stdout) == key.size() &&
       std::fwrite(rgba.data(), sizeof(uint32_t), rgba.size(), stdout) == rgba.size(), "short stream");
}
#endif

int main(int argc, char** argv) {
  int frame = -1;
  ir::Diagnostics diag;
  try {
#ifdef PQ_TANGENT_BORROW
    const bool bank = argc == 8 && std::string_view(argv[6]) == "bank";
    need(bank || (argc == 7 && std::string_view(argv[6]) != "bank"),
         "expected package hash begin end output repair|control|bank [donor]");
#else
    need(argc == 5, "expected package hash begin end");
#endif
    const int lo = std::stoi(argv[3]), hi = std::stoi(argv[4]);
    need(lo >= 1800 && lo < hi && hi <= 2040, "range");
    std::string error;
    auto bytes = ir::read_file(argv[1], error);
    if (!bytes) throw std::runtime_error(error);
    auto pkg = ir::parse_container(*bytes, ir::Verify::Full, diag);
    need(pkg && pkg->built() && pkg->package_hash.hex() == argv[2], "wrong package");
    auto eval = palladion::eval::SceneEvaluator::create(*pkg, diag);
    need(eval && eval->duration() == 2400, "wrong scene");
    t::PathResource paths = [&](const schema::Hash256& h) {
      ir::Hash hash;
      std::memcpy(hash.bytes.data(), h.bytes()->data(), hash.bytes.size());
      return eval->resource(hash).value();
    };
    t::ThreadPool pool(1);
    t::StripBuilder builder(pool);
    t::StripBuffer strips;
#ifdef PQ_TANGENT_BORROW
    tangent_borrow::Writer writer;
    writer.open(argv[5], argv[6], hi-lo);
    if (bank) writer.seed(argv[7]);
    uint64_t inline_paths = 0, resources = 0, strokes = 0;
#else
    t::Overlay image;
    std::vector<uint32_t> rgba(W * H);
    uint64_t inline_paths = 0, resources = 0, strokes = 0, overflows = 0, covered = 0;
    fold::Traffic traffic;
#endif
    fold::RGB previous{};
    for (frame = lo; frame < hi; ++frame) {
      auto snapshot = eval->snapshot(frame, 1, diag);
      need(snapshot && !diag.has_errors() && !ir::validate_snapshot(*snapshot, 1).has_errors(), "snapshot");
      const auto& snap = *flatbuffers::GetRoot<schema::FrameSnapshot>(snapshot->data());
      const auto& scene = *snap.tier1();
      const auto& env = *scene.environment();
      need(!any(scene.draws()) && !any(scene.cards()) && !any(scene.lights()) &&
           env.x() == 0 && env.y() == 0 && env.z() == 0, "Tier 1 input, not overlay-only");
      const auto& view = *snap.view();
      const auto& size = *view.frame_size();
      need(size.y() > 0 && std::abs(size.x()/size.y() - float(W)/H) < .00001f, "aspect");
      const auto& b = *view.background();
      fold::RGB bg{upload(b.x()), upload(b.y()), upload(b.z())};
      if (frame == lo || bg != previous)
        std::cerr << "frame=" << frame << " background_srgb=" << b.x() << ',' << b.y() << ',' << b.z()
                  << " linear_half=" << bg[0] << ',' << bg[1] << ',' << bg[2] << '\n';
      previous = bg;
#ifdef PQ_TANGENT_BORROW
      std::string expected;
      need(bool(std::getline(std::cin, expected)) && expected == ir::frame_key(snap).hex(), "wrong key");
      if (bank && writer.replay(frame-lo, expected)) continue;
      if (!bank && writer.reusable(expected,bg)) {
        writer.submit(frame-lo, expected, nullptr, bg);
        continue;
      }
#endif
      t::OverlayLists lists;
      t::overlay_lists(snap, W, H, paths, t::kFlattenTolerance, lists);
      need(lists.steps.size() == 1 && !lists.steps[0].draws.empty(), "no one-step overlay");
      const auto* draws = snap.overlay()->steps()->Get(0)->draws();
      need(draws && draws->size() == lists.steps[0].draws.size(), "lost draw");
      for (const auto* d : *draws) {
        inline_paths += d->geometry_as_InlinePath() != nullptr;
        resources += d->geometry_as_PathGeometry() != nullptr;
        strokes += d->stroke() != nullptr;
      }
      builder.build(lists.steps.front(), {}, strips);
      need(strips.stats.gap_violations == 0, "strip gap");
#ifdef PQ_TANGENT_BORROW
      writer.submit(frame-lo, expected, &strips, bg);
#else
      t::resolve(strips, pool, image);
      overflows += image.overflows;
      // composite_common.slang COMPOSITE_ONE, no Tier 1. No run
      // comparison or point-alpha weighting for a single 2D exposure.
      fold::Traffic scratch;
      const uint32_t clear = fold::detail::picture(bg, 0, scratch, 0).rgba;
      for (unsigned p = 0; p < rgba.size(); ++p) {
        const auto* src = image.rgba.data() + 4*p;
        if (src[3] == 0) {
          rgba[p] = clear;
          continue;
        }
        ++covered;
        fold::Raw raw{};
        for (unsigned c = 0; c < 4; ++c)
          raw[c] = std::bit_cast<uint16_t>(_Float16(src[c]));
        fold::RGB light;
        for (unsigned c = 0; c < 3; ++c) light[c] = fold::detail::light(raw, c, bg[c], 1.f);
        rgba[p] = fold::detail::picture(light, 0, traffic, p).rgba;
      }
      write_record(ir::frame_key(snap).hex(), rgba);
#endif
    }
#ifdef PQ_TANGENT_BORROW
    need(std::cin.peek() == std::char_traits<char>::eof(), "extra input keys");
    writer.finish();
    std::cerr << "CPU borrowed [" << lo << ',' << hi << ") inline=" << inline_paths
              << " resource=" << resources << " strokes=" << strokes << '\n';
#else
    need(covered && !std::fflush(stdout), "empty raster or flush error");
    std::cerr << "CPU [" << lo << ',' << hi << ") inline=" << inline_paths << " resource=" << resources
              << " strokes=" << strokes << " covered=" << covered << " fragment_merges=" << overflows << '\n';
#endif
    return 0;
  } catch (const std::exception& ex) {
    std::cerr << "refused at " << frame << ": " << ex.what() << '\n';
    for (const auto& item : diag.items()) std::cerr << item.message << '\n';
    return 1;
  }
}
