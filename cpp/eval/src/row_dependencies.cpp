// The shader graph already checks texture cycles and the read graph checks
// expression cycles. A row maker adds an edge from a table to its inputs.
#include "palladion/eval/tables.h"

#include <algorithm>
#include <set>

#include "palladion/eval/reads.h"
#include "palladion/eval/shaders.h"
#include "row_checks.h"

namespace palladion::eval {
namespace {

namespace S = schema;
using U = std::uint32_t;
using P = S::PropertyId;

/// Follow values, not every property of the node. In particular the material
/// worn by a surface cannot change the pose that Points reads.
bool reads_own_table(const S::ScenePackage& pkg, const Graph& graph, const ValueRoots& roots, U maker, U table) {
  const auto& comp = *pkg.composition();
  const auto& nodes = *comp.nodes();
  std::vector<U> stack;
  std::vector<char> seen(graph.nodes.size()), clocks(nodes.size());
  const auto take = [&](std::span<const U> outputs) { stack.insert(stack.end(), outputs.begin(), outputs.end()); };
  const auto expression = [&](const S::ExprRef* e) {
    if (e && e->outputs()) take({e->outputs()->data(), e->outputs()->size()});
  };
  const auto times = [&](U i) {
    while (i < nodes.size() && !clocks[i]) {
      clocks[i] = 1;
      const auto& n = *nodes.Get(i);
      expression(n.own_time());
      expression(n.shown_frame());
      i = U(n.parent());
    }
  };
  const auto property = [&](U i, P p) {
    times(i);
    take(roots.property(i, p));
  };
  const auto read = [&](const ReadAt& r) {
    for (const auto& src : read_sources(comp, r)) {
      times(src.node);
      take(src.property ? roots.property(src.node, *src.property) : roots.geometry(src.node));
    }
  };
  std::set<U> shaders;
  const auto shader_inputs = [&](U node) {
    for (U s : shaders_of(comp, node)) {
      if (!shaders.insert(s).second) continue;
      times(s);
      for (U v : values_of(comp, s)) property(v, P::ShaderElement);
    }
    for (U f : fields_of(comp, node)) property(f, P::SampleTime);
  };
  shader_inputs(maker);
  const auto& shader = *nodes.Get(maker)->kind_as_Shader();
  if (shader.frame() != kNone) read({shader.frame(), S::ReadChannel::World});
  if (shader.points())
    for (const auto* point : *shader.points()) {
      const U i = point->surface();
      read({i, S::ReadChannel::World});
      property(i, P::SampleTime);
      take(roots.geometry(i));  // includes the rig's inputs
      if (const auto* skin = nodes.Get(i)->kind_as_Surface()->source_as_SkinnedMesh()) times(skin->rig());
    }
  // The camera is an input only when the compiled type declares Eye.
  if (const auto row = baked_shader(pkg, maker); row >= 0) {
    const auto* fields = pkg.baked()->shaders()->Get(U(row))->fields();
    if (fields && std::any_of(fields->begin(), fields->end(), [](const auto* f) { return f->type() == S::ShaderFieldType::Eye; })) {
      const auto eye = [&](Viewer view) {
        if (view.camera < nodes.size()) {
          read({view.camera, S::ReadChannel::World});
          property(view.camera, P::VerticalFov);
          property(view.camera, P::LensShift);
        }
        if (view.group < nodes.size()) read({view.group, S::ReadChannel::World});
      };
      eye(eye_of(comp));
      for (U i = 0; i < nodes.size(); ++i)
        if (const auto* f = nodes.Get(i)->kind_as_Footage(); f && f->view()) eye(asked_of(comp, i));
    }
  }
  while (!stack.empty()) {
    const U x = stack.back();
    stack.pop_back();
    if (x >= seen.size() || seen[x]) continue;
    seen[x] = 1;
    const auto& n = graph.nodes[x];
    for (U o : n.operands()) stack.push_back(o);
    if (n.op == ExprOp::Read) {
      const auto& r = *comp.reads()->Get(n.index);
      if (r.node() == table) return true;
      read(ReadAt::of(r));
    } else if (n.op == ExprOp::Column || n.op == ExprOp::Field) {
      const auto& r = *comp.column_reads()->Get(n.index);
      if (r.table() == table) return true;
      property(r.table(), P::SampleTime);
      const auto& source = *nodes.Get(r.table());
      if (const auto* f = source.kind_as_SampledField()) {
        const auto* c = f->columns()->Get(r.column());
        if (c->source() == S::ColumnSource::Made) shader_inputs(c->maker());
      } else if (r.component() != kRowItself && r.component() != kRowNumber) {
        expression(source.kind_as_Table()->columns()->Get(r.column())->formula());
      }
    }
  }
  return false;
}

}  // namespace

bool check_row_dependencies(const schema::ScenePackage& pkg, const Graph& graph, ir::Diagnostics& d) {
  const auto* comp = pkg.composition();
  if (!comp || !comp->nodes() || (!comp->reads() && !comp->column_reads())) return true;
  std::optional<ValueRoots> roots;
  RowChecks check(*comp, graph, d);
  for (U i = 0; i < comp->nodes()->size(); ++i) {
    const auto* t = comp->nodes()->Get(i)->kind_as_Table();
    if (!t || !t->columns()) continue;
    for (const auto* c : *t->columns()) {
      if (c->source() != schema::ColumnSource::Made) continue;
      if (!roots) roots.emplace(*comp);
      if (reads_own_table(pkg, graph, *roots, c->maker(), i))
        check.refuse(ir::code("EXPR_READ_CYCLE"), i, "has a dependency cycle: its maker " + check.named(c->maker()) + " reads this table");
      break;  // check_tables requires a single maker
    }
  }
  return check.ok();
}

}  // namespace palladion::eval
