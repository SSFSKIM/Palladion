// D18's second figure (verify.h view_form_counts): each draw in view written both ways, counted.
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/eval/trail.h"
#include "palladion/ir/container.h"
#include "palladion/scene/compose.h"
#include "palladion/scene/verify.h"
#include "program.h"

namespace palladion::scene {
namespace {

namespace S = palladion::schema;
using eval::EvaluatedNode;
using eval::NodeGeometry;
using P = S::PropertyId;

float f32(double x) { return static_cast<float>(x); }

/// The distance in units in the last place between two finite float32 values (signed zeros equal).
std::uint64_t ulps(float a, float b) {
  auto key = [](float x) -> std::int64_t {
    const std::int32_t i = std::bit_cast<std::int32_t>(x);
    return i < 0 ? -std::int64_t(i & 0x7fffffff) : std::int64_t(i);
  };
  const std::int64_t d = key(a) - key(b);
  return std::uint64_t(d < 0 ? -d : d);
}

/// A 2D affine (affine2's order) as the Mat4 drawn_path and the anchor read.
eval::Mat4 mat4_of(const std::array<double, 6>& a) {
  eval::Mat4 w{};
  w[0] = a[0], w[1] = a[1], w[4] = a[2], w[5] = a[3], w[12] = a[4], w[13] = a[5], w[10] = w[15] = 1;
  return w;
}

}  // namespace

std::optional<ViewFormCounts> view_form_counts(std::span<const std::uint8_t> package, const eval::Shutter& shutter,
                                               std::int64_t first, std::int64_t last, ir::Diagnostics& diagnostics) {
  if (const std::string fault = shutter.fault(); !fault.empty()) {
    diagnostics.add(ir::code("SNAPSHOT_INVALID"), fault);
    return std::nullopt;
  }
  const std::vector<std::uint8_t> copy(package.begin(), package.end());
  auto container = ir::parse_container(copy, ir::Verify::Full, diagnostics);
  if (!container) return std::nullopt;
  auto ev = eval::SceneEvaluator::create(*container, diagnostics);
  if (!ev) return std::nullopt;
  const detail::EvalImpl& e = eval::impl_of(*ev);
  ViewFormCounts out;
  if (e.view_group == eval::kWorldFrame) return out;
  if (last < 0) last = std::max(ev->duration(), first + 1);
  const eval::RebaseForm form = e.rebase.form.load(std::memory_order_relaxed);
  for (std::int64_t f = first; f < last; ++f) {
    ++out.frames;
    for (const std::int64_t t : ev->step_times(f, shutter)) {
      ++out.instants;
      eval::EvaluatedScene whole = ev->evaluate(t);
      const eval::StepScene sc(whole);
      const EvaluatedNode& g = sc.node(e.view_group);
      const std::array<double, 6> header = eval::affine2(g.world);
      for (std::uint32_t i = 0; i < e.nodes.size(); ++i) {
        const eval::NodePrep& p = e.nodes[i];
        if (!p.draws_2d() || p.embedding != S::Embedding::Screen || !p.in_view || p.lattice) continue;
        const EvaluatedNode& n = sc.node(i);
        if (!n.visible || !eval::opacity_shows(n.opacity)) continue;
        const double alpha = n[P::StrokeOpacity][0];
        const bool fills = eval::fill_shows(n[P::FillOpacity][0]);
        const bool strokes = eval::stroke_shows(eval::stroke_width(n), alpha);
        if (!fills && !strokes) continue;
        // The draw's view map and its scene map (Writer::draws): the clip's weld reads the map, in
        // either form, since the stroker reads the scene map whichever world K5.d's decision tests.
        const eval::Mat4 rel = e.relative(sc, i, e.view_group, eval::Activation{});
        const curve::Affine map = eval::draw_scene_map(n.world, &rel);
        // Only a draw the writer writes (Writer::draws, geometry, rebased_draws): in the plain form,
        // a resolved path whose geometry (a clipped plot's cut by its world) narrows to something, a
        // resource, a trail with a held range; re-based, a part written (not culled or empty).
        bool written = false;
        switch (n.geometry.kind) {
          case NodeGeometry::Kind::Path: {
            if (!n.geometry.path || !n.geometry.path->drawable()) break;
            const std::shared_ptr<const eval::EvaluatedPath> drawn = eval::drawn_path(e, n, i, map);
            written = drawn && !eval::narrowed_path(*drawn).verbs.empty();
            break;
          }
          case NodeGeometry::Kind::PathResource:
            written = true;
            break;
          case NodeGeometry::Kind::Trail:
            written = eval::held_range(*p.trail, n.geometry).has_value();
            break;
          default:
            break;
        }
        const std::array<double, 6> world = eval::affine2(n.world);
        const std::array<double, 6> composed = composed_affine(header, eval::affine2(rel));
        // K5.d's decision each way, on what the writer gives it (Writer::rebased_draws).
        auto decide = [&](const std::array<double, 6>& a) {
          EvaluatedNode m = n;  // the node with this world: a clipped plot's cut reads it
          m.world = mat4_of(a);
          eval::RebaseInput in;
          in.to_scene = eval::affine2(rel);  // as Writer::rebased_draws fills it, every call
          std::shared_ptr<const eval::EvaluatedPath> held;
          std::vector<eval::CutSeam> seams;  // the cut's, held with it across decide_rebase
          switch (n.geometry.kind) {
            case NodeGeometry::Kind::Path:
              if (p.clipped(n)) {
                held = eval::drawn_path(e, m, i, map, &in.bounds, &seams);
                in.path = held.get();
                in.seams = seams;
              } else {
                in.path = n.geometry.path.get();
                in.bounds = n.local_bounds;
              }
              break;
            case NodeGeometry::Kind::PathResource:
              in.data = p.path_data_at(n);
              in.bounds = n.local_bounds;
              break;
            case NodeGeometry::Kind::Trail:
              if (const std::optional<eval::TrailRange> r = eval::held_range(*p.trail, n.geometry)) {
                if (r->whole()) {
                  in.data = r->data;
                } else {
                  held = eval::materialise_trail(*r);
                  in.path = held.get();
                }
              }
              in.bounds = n.local_bounds;
              break;
            default:
              break;
          }
          in.world = a;
          in.fill = fills;
          in.stroke = strokes;
          in.soft = n.paints && n.paints->edge ? n.paints->edge->widest() : 0;
          in.reach = strokes ? eval::stroke_reach(n, p.drawn(n)) : 0;
          in.frame_size = e.frame_size;
          in.form = form;
          return eval::decide_rebase(in);
        };
        using Form = eval::RebaseDecision::Form;
        using Part = eval::RebaseDecision::Part;
        const eval::RebaseDecision world_decision = decide(world);
        const Form by_world = world_decision.form, by_composed = decide(composed).form;
        if (by_world == Form::Rebased)
          written = world_decision.fill.part == Part::Written || world_decision.stroke.part == Part::Written;
        if (!written) continue;
        ++out.draws;
        out.past_switch_world += by_world != Form::Plain;
        out.past_switch_composed += by_composed != Form::Plain;
        out.other_form += by_world != by_composed;
        if (by_world == Form::Rebased) continue;  // its records are written own either way, from the world
        // The values of each record written plain: its transform's six entries, and a stroke's width
        // (production's root-down width against the header's scale times the width below the group).
        auto compare = [&](double x, double y) {
          const float a = f32(x), b = f32(y);
          if (!std::isfinite(a) || !std::isfinite(b)) {
            ++out.not_finite;
            return;
          }
          ++out.values;
          if (a == b) return;  // signed zeros equal: the same value written
          ++out.values_differ;
          // Across zero, or at it, a distance in ulps measures nothing (a translation's cancellation
          // leaves a few ulps of its terms); counted apart.
          if (a == 0 || b == 0 || std::signbit(a) != std::signbit(b)) {
            ++out.values_at_zero;
            return;
          }
          const std::uint64_t d = ulps(a, b);
          out.values_one_ulp += d == 1;
          out.largest_ulps = std::max(out.largest_ulps, d);
        };
        const int records = int(fills) + int(strokes);
        for (int r = 0; r < records; ++r)
          for (std::size_t k = 0; k < 6; ++k) compare(world[k], composed[k]);
        if (strokes) {
          double below = 1;
          std::vector<std::uint32_t> chain;
          for (std::int32_t m = std::int32_t(i); m >= 0 && std::uint32_t(m) != e.view_group; m = e.nodes[std::size_t(m)].parent)
            chain.push_back(std::uint32_t(m));
          for (auto it = chain.rbegin(); it != chain.rend(); ++it) below *= sc.node(*it)[P::StrokeScale][0];
          compare(eval::stroke_width(n), g.stroke_scale * (n[P::StrokeWidth][0] * below));
        }
      }
    }
  }
  return out;
}

}  // namespace palladion::scene
