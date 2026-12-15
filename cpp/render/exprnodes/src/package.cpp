#include "palladion/render/exprnodes/package.h"

#include <bit>
#include <set>

#include "palladion/eval/expr_graph.h"
#include "palladion/ir/schema.h"
#include "palladion/render/expr/tape.h"
#include "palladion/render/exprnodes/kind.h"

namespace palladion::render::exprnodes {

namespace {

/// Operations a sample: each scope's nodes times the trips of the loops around it.
std::uint64_t operations(const expr::Lowered& l) {
  std::vector<std::uint64_t> times(l.scopes.size(), 1);
  std::uint64_t n = 0;
  for (std::size_t s = 0; s < l.scopes.size(); ++s) {
    const expr::Scope& sc = l.scopes[s];
    if (sc.loop != eval::kNone && sc.parent != eval::kNone)
      times[s] = times[sc.parent] * std::max<std::uint64_t>(1, l.graph.nodes[sc.loop].index);
    n += sc.nodes.size() * times[s];
  }
  return std::max<std::uint64_t>(1, n);
}

}  // namespace

std::shared_ptr<const Package> Package::open(
    const std::function<std::span<const std::uint8_t>(const ir::Hash&)>& resources, std::vector<SurfaceKey> keys) {
  auto p = std::make_shared<Package>();
  std::map<ir::Hash, std::shared_ptr<const eval::Graph>> graphs;
  std::set<ir::Hash> structures;
  for (SurfaceKey& k : keys) {
    Surface s;
    s.outputs_hash = outputs_hash(k.outputs);
    if (p->index_.contains({k.kernel, s.outputs_hash})) continue;
    s.key = std::move(k);
    auto g = graphs.find(s.key.kernel);
    if (g == graphs.end()) {
      const std::span<const std::uint8_t> bytes = resources ? resources(s.key.kernel) : std::span<const std::uint8_t>();
      std::shared_ptr<const eval::Graph> graph;
      if (!bytes.empty()) {
        flatbuffers::Verifier v(bytes.data(), bytes.size());
        if (v.VerifyBuffer<schema::ExprGraph>(nullptr))
          graph = std::make_shared<const eval::Graph>(eval::from_schema(flatbuffers::GetRoot<schema::ExprGraph>(bytes.data())));
      }
      g = graphs.emplace(s.key.kernel, graph).first;
    }
    if (!g->second) {
      s.error = "engine.expr_surface: the kernel " + s.key.kernel.hex() + " is not an ExprGraph among the package's resources";
    } else if (s.key.outputs.size() != 3) {
      s.error = "engine.expr_surface: a surface names three outputs (x, y, z), not " + std::to_string(s.key.outputs.size());
    } else {
      std::string error;
      auto l = expr::lower(*g->second, s.key.outputs, 2, error);
      if (!l) {
        s.error = "engine.expr_surface: " + error;
      } else {
        s.leaf_count = l->leaf_count;
        s.structure = l->structure;
        s.operations = operations(*l);
        for (float c : l->constants) s.constants.push_back(std::bit_cast<std::uint32_t>(c));
        std::string terr;
        if (auto t = expr::compile_tape(*l, terr)) s.tape = std::move(t->words);
        else s.tape_error = "engine.expr_surface: " + terr;
        if (structures.insert(s.structure).second) p->structures_.push_back(s.structure);
        s.lowered = std::make_shared<const expr::Lowered>(std::move(*l));
      }
    }
    p->index_[{s.key.kernel, s.outputs_hash}] = p->surfaces_.size();
    p->surfaces_.push_back(std::move(s));
  }
  return p;
}

const Surface* Package::find(const ir::Hash& kernel, const ir::Hash& outputs) const {
  auto it = index_.find({kernel, outputs});
  return it == index_.end() ? nullptr : &surfaces_[it->second];
}

std::vector<SurfaceKey> surfaces_of(std::span<const std::shared_ptr<const scene::FrameDescription>> frames) {
  std::vector<SurfaceKey> out;
  std::set<SurfaceKey> seen;
  for (const auto& d : frames) {
    if (!d || !d->scene3) continue;
    for (const scene::Draw3& draw : d->scene3->draws) {
      if (draw.kind != scene::Draw3::Kind::Kernel) continue;
      const scene::Kernel& k = draw.kernel;
      if (std::uint64_t(k.u_samples) * k.v_samples == 0) continue;
      SurfaceKey key{k.kernel, k.outputs};
      if (seen.insert(key).second) out.push_back(std::move(key));
    }
  }
  return out;
}

}  // namespace palladion::render::exprnodes
