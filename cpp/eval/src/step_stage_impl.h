// The helpers the step stage's two loops share (step_bake.cpp's traced loop and
// external_step.cpp's external one): names in diagnostics, and one instant's state scene.
// Internal to cpp/eval.
#pragma once
#include <cstdio>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "palladion/eval/properties.h"
#include "palladion/eval/step_bake.h"
#include "palladion/ir/diagnostics.h"
#include "scene_impl.h"

namespace palladion::eval::step_stage {

namespace S = palladion::schema;

inline std::string node_name(const S::Composition& comp, std::uint32_t i) {
  const S::Node& n = *comp.nodes()->Get(i);
  std::string s = n.type_name() ? n.type_name()->str() : "node";
  if (n.key()) s += "[" + n.key()->str() + "]";
  return s + " (node " + std::to_string(i) + ")";
}

inline std::string property_name(S::PropertyId p) {
  const PropertyInfo* info = property_info(p);
  return info ? std::string(info->name) : "?";
}

/// `Node[key].property (the node at file:line)`, as the track stage names a track (tracks.cpp).
inline std::string subject(const S::Composition& comp, std::uint32_t node, S::PropertyId property) {
  const S::Node& n = *comp.nodes()->Get(node);
  std::string s = n.type_name() ? n.type_name()->str() : "node";
  if (n.key()) s += "[" + n.key()->str() + "]";
  s += "." + property_name(property);
  if (const auto* p = n.provenance(); p && p->file())
    s += " (the node at " + p->file()->str() + ":" + std::to_string(p->line()) + ")";
  return s;
}

inline const S::Clip& clip_of(const S::Composition& comp, std::uint32_t track, std::uint32_t clip) {
  return *comp.tracks()->Get(track)->clips()->Get(clip);
}

/// `file:line` of a clip, or `clip C of track T` where it has none.
inline std::string written_at(const S::Composition& comp, std::uint32_t track, std::uint32_t clip) {
  if (const auto* p = clip_of(comp, track, clip).provenance(); p && p->file())
    return p->file()->str() + ":" + std::to_string(p->line());
  return "clip " + std::to_string(clip) + " of track " + std::to_string(track);
}

/// A diagnostic at a step clip: its node's id and the clip's file and line.
inline ir::Diagnostic& at_clip(ir::Diagnostics& d, const ir::DiagnosticCode& code, const S::Composition& comp,
                        const StepClipPlan& p, std::string message) {
  ir::Diagnostic& diag = d.add(code, std::move(message));
  diag.node_id = comp.nodes()->Get(p.node)->id();
  if (const auto* pr = clip_of(comp, p.track, p.clip).provenance()) {
    if (pr->file()) diag.file = pr->file()->str();
    diag.line = pr->line();
  }
  return diag;
}

inline std::string number(double v) {
  char buf[40];
  std::snprintf(buf, sizeof buf, "%.17g", v);
  return buf;
}

/// One instant's state that the loop's reads share (S3 of a frame, or S1 at a clip's end):
/// its steps run on demand, each once; reset for another instant by blanking what ran.
struct StateScene {
  std::unique_ptr<EvaluatedScene> scene;
  std::vector<char> done;
  std::vector<std::uint32_t> ran;
  std::int64_t frame = std::numeric_limits<std::int64_t>::min();

  void reset(const SceneEvaluator::Impl& e, std::int64_t f) {
    if (!scene) {
      scene = std::make_unique<EvaluatedScene>(e.blank_scene(e.grid.frame_start(f)));
      done.assign(e.order.size(), 0);
    } else {
      for (std::uint32_t s : ran) {
        scene->nodes[e.order[s].node] = e.blank;
        done[s] = 0;
      }
      std::fill(scene->reads.begin(), scene->reads.end(), 0.0);
      std::fill(scene->has_read.begin(), scene->has_read.end(), 0);
      scene->in_frame.clear();
    }
    ran.clear();
    scene->time = e.grid.frame_start(f);
    frame = f;
  }
};

}  // namespace palladion::eval::step_stage
