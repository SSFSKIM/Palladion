// CPU mechanism probe. These are proofs and workload counts, not GPU work executed.
#include <algorithm>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include "palladion/scene/frame_program.h"
#include "relight.h"
#include "store.h"
#include "palladion/gpu/trace.h"

using namespace palladion;
namespace {
using namespace render;
using namespace render::view3d;
using U = std::uint32_t;
using A = std::uint64_t;

void profile(std::shared_ptr<const scene::OpenedScene> opened, U width, U height) {
  auto trace = gpu::trace::TraceDevice::create(gpu::DeviceClass::AppleTile);
  TestStore meshes(trace->device());
  U loads = 0;
  const ResourceFn resource = [&](const ir::Hash& h) {
    ++loads;
    return opened->evaluator().resource(h).value();
  };
  schema::PresetSettingsT s;
  s.output_width = width;
  s.output_height = height;
  s.shutter_steps = 1;
  s.samples_3d = 4;
  ir::Diagnostics diagnostics;
  scene::Worker worker(opened);
  U held = 0, light = 0, local = 0, fresh = 0, described = 0;
  A selected = 0, pixels = 0;
  std::shared_ptr<const FrameData> prior;
  for (int t = 0; t < opened->duration(); ++t) {
    if (t && opened->holds_between(t - 1, t, 1)) {
      ++held;
      continue;
    }
    auto frame = worker.describe(t, 1, diagnostics);
    if (!frame) throw std::runtime_error("description refused");
    ++described;
    if (prior && prior->source->digest == frame->digest) {
      ++held;
      continue;
    }
    auto now = std::make_shared<const FrameData>(frame, s, resource, meshes);
    const auto& draws = frame->scene3->draws;
    if (draws.size() != 216 || !frame->overlay.at(0)->draws.empty())
      throw std::runtime_error("expected the single-pose mesh lesson");
    if (!prior || prior->source->view->hash != frame->view->hash) {
      ++fresh;
    } else if (relight::visibility(*prior->source) == relight::visibility(*frame)) {
      ++light;
    } else {
      // This specific fixture has one pose, no secondary effects and no
      // light changes during motion. Refuse it if the premise changes.
      if (std::memcmp(&prior->view3d.steps.at(0), &now->view3d.steps.at(0), sizeof(StepUniforms)))
        throw std::logic_error("lighting also changed on a local edit");
      const auto before = footprint(prior), after = footprint(now);
      regions::Region dirty;
      for (size_t k = 0; k < draws.size(); ++k) {
        if (draws[k].leaf == prior->source->scene3->draws.at(k).leaf) continue;
        dirty.push_back(before(k, 0).value());
        dirty.push_back(after(k, 0).value());
      }
      if (dirty.size() != 2) throw std::logic_error("expected one moving unit");
      const auto rects = regions::lower(dirty, width, height, 0, height, 16, 16);
      if (rects.empty()) throw std::logic_error("mover fell outside the picture");
      for (const auto r : rects) pixels += A(r.x1 - r.x0) * (r.y1 - r.y0);
      // Count distinct draws, not repeated submissions if a backend
      // chooses one scissor per rectangle. Include all occluded layers.
      for (size_t k = 0; k < draws.size(); ++k) {
        const auto box = after(k, 0).value();
        selected += !box.empty() && std::ranges::any_of(rects, [&](regions::Rect r) {
          return r.x0 < box.x1 && box.x0 < r.x1 && r.y0 < box.y1 && box.y0 < r.y1;
        });
      }
      ++local;
    }
    prior = std::move(now);
  }
  // Independent exposure experiment, without cross-position hits.
  // The opening pose covers the entire raster, not just changed tiles.
  // The remaining poses all cover the swept union here, not just new edges.
  s.shutter_steps = 8;
  A views = 0, shutter_pixels = 0;
  for (int t = 0; t < opened->duration(); ++t) {
    auto desc = worker.describe(t, s.shutter_steps, diagnostics);
    if (!desc) throw std::runtime_error("shutter refused");
    auto current = std::make_shared<const FrameData>(desc, s, resource, meshes);
    auto n = scene::scene3_steps(*desc);
    views += n;
    shutter_pixels += A(width) * height;
    if (n == 1) continue;
    const auto change = regions::changes(*desc, s, footprint(current));
    const auto rects = regions::lower(change.backdrop, width, height, 0, height, 16, 16);
    for (const auto& r : rects)
      shutter_pixels += A(n - 1) * (r.x1 - r.x0) * (r.y1 - r.y0);
  }
  if (loads != 1) throw std::logic_error("mesh was not resident");
  std::cout << "width=" << width << " loads=" << loads << " described=" << described
            << " held=" << held << " light_only=" << light << " local=" << local << " fresh=" << fresh
            << " local_draws=" << selected << "/" << local * 216
            << " local_pixels=" << pixels << "/" << A(local) * width * height
            << " shutter_views=" << views << "/" << opened->duration() * 8
            << " shutter_pixels=" << shutter_pixels << "/" << A(opened->duration()) * 8 * width * height << "\n";
}
}  // namespace

int main(int argc, char** argv) {
  if (argc != 3) return 2;
  ir::Diagnostics d;
  auto scene = scene::OpenedScene::open_file(argv[1], d);
  auto ids = scene::OpenedScene::open_file(argv[2], d);
  if (!scene || !ids || scene->duration() != 180 || ids->duration() != 180) return 3;
  scene::Worker a(scene), b(ids);
  auto first = a.describe(0, 1, d), shifted = b.describe(0, 1, d);
  if (!first || !shifted || first->digest != shifted->digest) return 4;
  const auto& draws = first->scene3->draws;
  if (draws.size() != 216 || shifted->scene3->draws.size() != draws.size()) return 5;
  for (size_t j = 0; j < draws.size(); ++j) {
    if (draws[j].entity == shifted->scene3->draws[j].entity || !draws[j].entity ||
        !shifted->scene3->draws[j].entity || draws[j].mesh != draws[0].mesh)
      throw std::logic_error("expected one shared mesh and independent pick IDs");
  }
  std::cout << "draws=" << draws.size() << " first_id=" << draws[0].entity
            << " shifted_id=" << shifted->scene3->draws[0].entity << "\n";
  profile(scene, 320, 180);
  profile(scene, 3840, 2160);
}
