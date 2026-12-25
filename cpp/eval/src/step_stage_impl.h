// The helpers the step stage's two loops share (step_bake.cpp's traced loop and
// external_step.cpp's external one): names in diagnostics, and one instant's state scene.
// Internal to cpp/eval.
#pragma once
#include <cstdio>
#include <limits>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "palladion/eval/properties.h"
#include "palladion/eval/step_bake.h"
#include "palladion/ir/diagnostics.h"
#include "own_time.h"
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

  /// At frame `f` of domain `domain`'s own time (own_time.h; the scene's where the package has none), in the state that
  /// `activation` gives.
  void reset(const SceneEvaluator::Impl& e, std::int64_t f, std::uint32_t domain = 0, const Activation& activation = {}) {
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
    e.stand_at(*scene, e.grid.frame_start(f), activation, domain);
    frame = f;
  }
};

/// Refusal 7 for one node (step_bake.h): whether it reaches a bake made after this stage (a
/// Morph without its bake), its subtree too for a box read. A node is taken with what it reaches
/// (its ancestors and its values' reads: NodeReach), not its children; and with what says at which
/// time the nodes of `reader`'s domain find all that (own_time.h). Adds each diagnostic to `why`;
/// true when it reaches none.
inline bool reaches_no_later_bake(const SceneEvaluator& evaluator, std::uint32_t reader, std::uint32_t node, bool subtree,
                                  ir::Diagnostics& why) {
  const SceneEvaluator::Impl& e = impl_of(evaluator);
  if (e.unbaked.empty()) return true;
  const auto none_later = [&](std::uint32_t n, bool box) {
    const std::uint32_t one[1] = {n};
    return box ? evaluator.bakes_available(one, why) : e.missing_bakes(one, why);
  };
  if (!none_later(node, subtree)) return false;
  if (e.domains.empty()) return true;
  std::set<std::pair<std::uint32_t, bool>> asked{{node, subtree}};
  std::vector<std::pair<std::uint32_t, bool>> ask{{node, subtree}};
  while (!ask.empty()) {
    const auto [n, box] = ask.back();
    ask.pop_back();
    std::vector<std::uint32_t> all{n};
    for (std::size_t k = 0; box && k < all.size(); ++k) all.insert(all.end(), e.content[all[k]].begin(), e.content[all[k]].end());
    for (std::size_t k = all.size(); k-- > 0;)
      if (const auto reached = e.reach->reached(all[k], why)) all.insert(all.end(), reached->begin(), reached->end());
    for (const std::uint32_t m : all)
      for (std::uint32_t d = e.domain_of[m]; !TimeDomains::holds(e, d, e.domain_of[reader]); d = e.domains[d].parent)
        for (const auto* reads : {&e.domains[d].shown_reads, &e.domains[d].own_reads})
          for (const std::uint32_t r : *reads) {
            const auto& read = e.read_entries[r];
            const std::pair next{read.node, read.channel == S::ReadChannel::AnchorBox || read.channel == S::ReadChannel::PointsBox};
            if (!asked.insert(next).second) continue;
            if (!none_later(next.first, next.second)) return false;
            ask.push_back(next);
          }
  }
  return true;
}

/// The reads a step clip's start (sample 0) takes: its track's base value's, or its predecessor's
/// end's, back along the clips that start from the current value (make_start, make_end). A step
/// or spring predecessor ends at its bake, whose reads are refused as its own.
inline std::vector<const std::vector<std::uint32_t>*> start_reads(const ClipGraph::Track& gt,
                                                                   const ClipGraph::Clip& gc) {
  std::vector<const std::vector<std::uint32_t>*> lists;
  for (std::int32_t k = gc.pred, hops = 0; hops <= std::int32_t(gt.clips.size()); ++hops) {
    if (k < 0) {
      lists.push_back(&gt.base_live);
      break;
    }
    const ClipGraph::Clip& pc = gt.clips[std::size_t(k)];
    if (pc.kind == S::ClipContent::StepClip || pc.kind == S::ClipContent::Spring) break;
    lists.push_back(&pc.live);
    lists.push_back(&pc.captured);
    if (!pc.from_current) break;
    k = pc.pred;
  }
  return lists;
}

}  // namespace palladion::eval::step_stage
