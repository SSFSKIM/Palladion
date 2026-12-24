#include "palladion/render/regions/submission.h"

#include <algorithm>
#include <stdexcept>

namespace palladion::render::regions {

MeshSchedule::MeshSchedule(const scene::FrameDescription& d, const schema::PresetSettingsT& s, const Lookup& lookup,
                           const Clip& clip, bool preserve)
    : extent_{0, 0, s.output_width, s.output_height}, sweep_(extent_), steps_(s.shutter_steps) {
  if (!steps_ || extent_.empty() || !d.view || !d.scene3) throw std::invalid_argument("invalid mesh frame");
  const std::size_t count = d.scene3->draw_count;
  std::vector<const MeshClusters*> meshes;
  std::vector<char> holds;  // the draws that stand still over the shutter
  meshes.reserve(count);
  holds.reserve(count);
  d.scene3->each_draw([&](U, const scene::Draw3& draw) {
    meshes.push_back(draw.kind == scene::Draw3::Kind::Mesh && lookup && clip ? lookup(draw.mesh) : nullptr);
    holds.push_back(draw.model.size() == 1);
  });

  if (preserve && steps_ > 1) {
    const auto coverage = changes(d, s, [&](std::size_t i, Region& out) {
      if (i >= meshes.size() || !meshes[i]) return false;  // no bounds for a card here
      for (U k = 0; k < steps_; ++k) {
        const auto r = project(meshes[i]->bounds(), clip(i, k), extent_.x1, extent_.y1);
        if (!r) return false;
        if (!r->empty()) out.push_back(*r);
      }
      return true;
    });
    // Single-scissor raster variant: include static surfaces in the gaps between
    // disconnected footprints. Only the composite can skip those gaps independently.
    sweep_ = {extent_.x1, extent_.y1, 0, 0};
    for (auto r : coverage.backdrop) {
      sweep_.x0 = std::min(sweep_.x0, r.x0);
      sweep_.y0 = std::min(sweep_.y0, r.y0);
      sweep_.x1 = std::max(sweep_.x1, r.x1);
      sweep_.y1 = std::max(sweep_.y1, r.y1);
    }
    if (sweep_.empty()) sweep_ = {};
  }

  draws_.reserve(count);
  runs_.reserve(count);
  for (std::size_t i = 0; i < count; ++i) {
    const bool fixed = d.view->steps.size() == 1 && holds[i];
    const U poses = !meshes[i] ? 1u : !fixed ? steps_ : (sweep_ == extent_ ? 1u : 2u);
    draws_.push_back({runs_.size(), poses});
    for (U k = 0; k < poses; ++k) {
      auto& run = runs_.emplace_back();
      if (!meshes[i]) continue;
      const Rect target = scissor(k);
      run.all = false;
      meshes[i]->select(clip(i, k), extent_.x1, extent_.y1, {&target, 1}, run.ranges);
    }
  }
}

Rect MeshSchedule::scissor(U step) const {
  if (step >= steps_) throw std::out_of_range("mesh step");
  return step ? sweep_ : extent_;
}

const Submission& MeshSchedule::draw(std::size_t i, U step) const {
  if (step >= steps_) throw std::out_of_range("mesh step");
  const auto& d = draws_.at(i);
  return runs_[d.offset + std::min(step, d.count - 1)];
}

}  // namespace palladion::render::regions
