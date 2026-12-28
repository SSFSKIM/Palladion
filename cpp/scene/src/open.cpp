// Opening a package (the plan's D8): the bytes owned and verified, the evaluator created with
// default options (D11), the analysis of what varies (D5), the resident evaluation at the first
// instant, the paint order, which records are resident and which a worker keeps (D17), and the
// first generation of the resident slots, empty: every resident realization is made at its first
// use (D7). The cache of opened scenes is scene_cache.h's.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <utility>

#include "palladion/eval/view_scene.h"
#include "palladion/ir/container.h"
#include "palladion/scene/clouds.h"
#include "palladion/scene/frame_program.h"
#include "frame_layers.h"
#include "palladion/scene/rest.h"
#include "around.h"
#include "cloud_rows.h"
#include "program.h"
#include "shaders.h"
#include "still.h"
#include "writer.h"

namespace palladion::scene {

namespace {

using Clock = std::chrono::steady_clock;
double ms_since(Clock::time_point t0) {
  return std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
}

std::size_t scene_bytes(const eval::EvaluatedScene& s) {
  return s.nodes.capacity() * sizeof(eval::EvaluatedNode) + s.reads.capacity() * sizeof(double) +
         s.has_read.capacity() + s.in_frame.size() * (sizeof(eval::Mat4) + 32);
}

/// What there is of the Cloud at node i before a frame asks (Impl::clouds).
void open_cloud(OpenedScene::Impl& o, std::uint32_t i) {
  const eval::SceneEvaluator::Impl& e = *o.e;
  const eval::NodePrep& p = e.nodes[i];
  OpenedScene::Impl::CloudUse use;
  use.from = first_places(*e.rows, *p.density.cloud);
  if (p.density.boxed) use.always = CloudBox{p.density.low, p.density.high};
  const auto [time, reads] = e.taken_by(i, o.resident);
  const auto& along = o.resident.nodes[i].along;
  Puffs now = puffs_at(*e.rows, *p.density.cloud, {time, reads, along ? std::span<const double>(*along) : std::span<const double>{}}, use.from);
  if (!p.density.cloud->time && !along) {
    const auto same = std::ranges::find_if(o.clouds, [&](const auto& x) { return x.second.cloud && *x.second.puffs == now; });
    if (same != o.clouds.end()) use.puffs = same->second.puffs, use.cloud = same->second.cloud;
    else use.puffs = std::make_shared<const Puffs>(std::move(now)), use.cloud = std::make_shared<const Cloud>(cloud_of(*use.puffs));
  }
  o.clouds.emplace(i, std::move(use));
}

/// Where each surface was as a mark that sticks to it was laid, and what moved both since (Impl::laid): by the scene at those moments alone,
/// of which nothing is kept but the places asked for.
void lay_marks(OpenedScene::Impl& o) {
  const eval::SceneEvaluator::Impl& e = *o.e;
  using Asked = std::pair<std::uint32_t, std::uint32_t>;  // a node, and what holds it
  std::map<std::int64_t, std::map<Asked, eval::Mat4>> asked;
  const auto each = [&](const auto& at) {
    for (const std::uint32_t i : o.parts3.nodes)
      for (const std::uint32_t k : e.nodes[i].marks) {
        const auto& mark = e.marks[k];
        if (!mark.sticks) continue;
        const std::uint32_t both = detail::holds_both(e, mark.node, i);
        // A mark that isn't in what is copied lies on the copies where the Copies' own space has them.
        const std::int32_t copies = e.nodes[mark.node].copied == e.nodes[i].copied ? -1 : e.nodes[i].copied;
        const auto stated = [](const std::array<double, 12>& w) { return eval::Mat4{w[0], w[1], w[2], 0, w[3], w[4], w[5], 0, w[6], w[7], w[8], 0, w[9], w[10], w[11], 1}; };
        const auto said = std::ranges::lower_bound(mark.laid, i, {}, [](const auto& l) { return l.first; });
        eval::Mat4 way = copies < 0 && said != mark.laid.end() && said->first == i ? stated(said->second) : at(mark.laid_at, copies >= 0 ? std::uint32_t(copies) : i, both);
        std::vector<OpenedScene::Impl::Lain> lain{{std::numeric_limits<std::int64_t>::min(), false, way}};
        for (const auto& t : mark.taken) {
          if (!std::ranges::binary_search(t.on, i)) continue;
          if (t.way) {
            way = eval::multiply(stated(*t.way), way);
          } else {
            const std::uint32_t over = detail::holds_both(e, t.by, i);
            const eval::Mat4 still = eval::inverse(at(t.since, t.by, over));
            if (t.by == mark.node) lain.push_back({t.since, true, eval::multiply(still, way)});
            way = eval::multiply(eval::multiply(at(std::max(t.until - 1, t.since), t.by, over), still), way);  // before what else is done at its end
          }
          lain.push_back({t.until, false, way});
        }
        std::ranges::stable_sort(lain, {}, &OpenedScene::Impl::Lain::since);
        o.laid.insert_or_assign(std::pair{k, i}, std::move(lain));
      }
  };
  each([&](std::int64_t t, std::uint32_t node, std::uint32_t above) {
    asked[t].try_emplace({node, above});
    return eval::Mat4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  });
  for (auto& [t, places] : asked) {
    const eval::EvaluatedScene then = e.evaluate(t);
    for (auto& [of, way] : places) way = detail::among(e, [&](std::uint32_t j) -> const eval::Mat4& { return then.nodes[j].local; }, of.first, of.second);
  }
  each([&](std::int64_t t, std::uint32_t node, std::uint32_t above) { return asked.at(t).at({node, above}); });
}

/// The paint order's skeleton, its segments and the tables its movers are placed by (Impl::paint_list), laid out as
/// eval::paint_in_order walks the resident scene, its `moves` nodes cut out. Beside a node no frame paints (a Source, or
/// what stands beside a node of one) nothing is laid: a mover's list there is Impl::kNoTable.
class Skeleton {
 public:
  Skeleton(OpenedScene::Impl& o, const std::vector<char>& moves) : o_(o), nodes_(o.e->nodes), moves_(moves) {}

  void lay() {
    // Those that stand beside another, at every instant or, movers, at some: a side a mover can come to has a table.
    away_.assign(nodes_.size(), 0);
    for (const eval::Ordered& x : o_.e->ordered) {
      if (moves_[x.node]) {
        for (const eval::Ordered::Entry& e : x.by) sides_[{e.node, e.behind}].table.emplace();
      } else if (const auto* e = x.at(o_.resident.nodes[x.node][schema::PropertyId::Order][0])) {
        sides_[{e->node, e->behind}].nodes.push_back(x.node);
        away_[x.node] = 1;
      }
    }
    o_.segments.push_back({0, 0, 0, 0});
    list(o_.e->roots, -1);
    o_.segments.back().end = at();
    // Each mover's segment: its unit, the movers of it set aside (which this loop reaches in turn).
    o_.mover_at.assign(nodes_.size(), -1);
    std::size_t m = 0;
    const auto units = [&] {
      for (; m < o_.movers.size(); ++m) {
        o_.mover_at[o_.movers[m].node] = std::int32_t(m);
        o_.movers[m].segment = segment_ = std::uint32_t(o_.segments.size());
        o_.segments.push_back({at(), 0, 0, 0});
        unit(o_.movers[m].node);
        o_.segments.back().end = at();
      }
    };
    units();
    // One that lies in what is not laid, and may stand beside something that is.
    for (const eval::Ordered& x : o_.e->ordered)
      if (moves_[x.node] && o_.mover_at[x.node] < 0) set_aside(x.node), units();
    for (const OpenedScene::Impl::Mover& mover : o_.movers)
      if (const eval::Ordered* by = nodes_[mover.node].ordered)
        for (std::size_t k = 0; k < by->by.size(); ++k)
          if (const Side& side = sides_.at({by->by[k].node, by->by[k].behind}); side.laid)
            o_.mover_tables[mover.places + 1 + k] = *side.table;
  }

 private:
  using Gap = OpenedScene::Impl::Gap;
  struct Side {
    std::vector<std::uint32_t> nodes;    // that stand there at every instant
    std::optional<std::uint32_t> table;  // where a mover can come there: its table, once laid
    bool laid = false;
  };

  std::uint32_t at() const { return std::uint32_t(o_.paint_list.size()); }
  Gap gap() { return {at(), gaps_++}; }

  void set_aside(std::uint32_t i) {
    const eval::Ordered* by = nodes_[i].ordered;
    o_.movers.push_back({i, 0, std::uint32_t(o_.mover_tables.size())});
    o_.mover_tables.resize(o_.mover_tables.size() + 1 + (by ? by->by.size() : 0), OpenedScene::Impl::kNoTable);
  }

  /// A sibling list (node i's children, or the roots): its movers set aside, with its table when it has any.
  void list(std::span<const std::uint32_t> siblings, std::int32_t under) {
    std::vector<std::uint32_t> constant;
    const std::size_t first = o_.movers.size();
    for (std::uint32_t i : siblings) {
      if (nodes_[i].part == schema::Part::Source || nodes_[i].sourced) continue;  // no frame paints it, but where it is shown or copied
      if (moves_[i]) {
        set_aside(i);
      } else if (!away_[i]) {
        constant.push_back(i);
      }
    }
    const std::size_t last = o_.movers.size();
    std::optional<std::uint32_t> table;
    if (last > first) table.emplace();
    row(std::move(constant), under, table);
    for (std::size_t m = first; m < last; ++m) o_.mover_tables[o_.movers[m].places] = *table;
  }

  /// Nodes side by side, laid out by their keys; and their table, where one is asked for, made once theirs are.
  void row(std::vector<std::uint32_t> nodes, std::int32_t under, std::optional<std::uint32_t>& table) {
    const auto key = [&](std::uint32_t i) { return eval::Beside::key(o_.resident.nodes[i], nodes_[i].part); };
    std::stable_sort(nodes.begin(), nodes.end(), [&](std::uint32_t a, std::uint32_t b) { return key(a) < key(b); });
    std::vector<Gap> gaps;
    if (table) gaps.push_back(gap());
    for (std::uint32_t i : nodes) {
      unit(i);
      if (table) gaps.push_back(gap());
    }
    if (!table) return;
    table = std::uint32_t(o_.tables.size());
    const std::uint32_t begin = std::uint32_t(o_.siblings.size());
    for (std::size_t c = 0; c < nodes.size(); ++c)
      o_.siblings.push_back({key(nodes[c]).first, key(nodes[c]).second, nodes[c], gaps[c + 1]});
    o_.tables.push_back({segment_, begin, std::uint32_t(o_.siblings.size()), gaps[0], under});
  }

  /// A node, its subtree, and what stands beside it.
  void unit(std::uint32_t i) {
    side(i, true);
    const std::uint32_t own = at();
    o_.paint_list.push_back({i, 0});
    list(nodes_[i].children, std::int32_t(i));
    o_.paint_list[own].end = at();
    side(i, false);
  }

  void side(std::uint32_t i, bool behind) {
    if (sides_.empty()) return;
    if (const auto x = sides_.find({i, behind}); x != sides_.end())
      row(x->second.nodes, nodes_[i].parent, x->second.table), x->second.laid = true;
  }

  OpenedScene::Impl& o_;
  const std::vector<eval::NodePrep>& nodes_;
  const std::vector<char>& moves_;
  std::vector<char> away_;  // by node: it stands beside another at every instant
  std::map<std::pair<std::uint32_t, bool>, Side> sides_;
  std::uint32_t segment_ = 0, gaps_ = 0;
};

/// Whether every edge of `mesh` has a triangle on either side: points in one place are one, as along the seam of an image.
bool closed(const schema::MeshData& mesh) {
  std::map<std::array<float, 3>, std::uint32_t> places;
  std::vector<std::uint32_t> of(mesh.positions()->size() / 3);
  for (std::uint32_t k = 0; k < of.size(); ++k) {
    const auto x = [&](std::uint32_t c) { return float(mesh.positions()->Get(3 * k + c) + 0.f); };  // -0 is 0
    of[k] = places.try_emplace({x(0), x(1), x(2)}, k).first->second;
  }
  std::vector<std::pair<std::uint32_t, std::uint32_t>> edges;
  for (std::uint32_t k = 0; k + 2 < mesh.indices()->size(); k += 3) {
    const std::uint32_t v[3] = {of[mesh.indices()->Get(k)], of[mesh.indices()->Get(k + 1)], of[mesh.indices()->Get(k + 2)]};
    if (v[0] == v[1] || v[1] == v[2] || v[2] == v[0]) continue;
    for (int c = 0; c < 3; ++c) edges.push_back(std::minmax({v[c], v[(c + 1) % 3]}));
  }
  std::ranges::sort(edges);
  for (std::size_t k = 0; k < edges.size();) {
    const std::size_t first = k;
    while (k < edges.size() && edges[k] == edges[first]) ++k;
    if ((k - first) % 2) return false;
  }
  return !edges.empty();
}

/// Of a mesh that is seen from all sides; null of a sheet that has a back.
std::shared_ptr<const Facing> facing(const schema::MeshData& mesh, bool double_sided) {
  // A line of sight goes in and out of a closed solid. A sheet is met once, and one that has a back without light is not a lamp all round.
  const bool solid = closed(mesh);
  if (!solid && !double_sided) return nullptr;
  auto to = std::make_shared<Facing>();
  using V = std::array<double, 3>;
  const auto at = [&](std::uint32_t k) { return V{mesh.positions()->Get(3 * k), mesh.positions()->Get(3 * k + 1), mesh.positions()->Get(3 * k + 2)}; };
  V low{INFINITY, INFINITY, INFINITY}, high{-INFINITY, -INFINITY, -INFINITY};
  // Those that look nearly one way, or against it, are one: a fortieth of the way round at most.
  constexpr int kCells = 24;
  std::map<std::array<int, 2>, V> cells;
  for (std::uint32_t k = 0; k + 2 < mesh.indices()->size(); k += 3) {
    const V a = at(mesh.indices()->Get(k)), b = at(mesh.indices()->Get(k + 1)), c = at(mesh.indices()->Get(k + 2));
    V u, v;
    for (std::size_t x = 0; x < 3; ++x) u[x] = b[x] - a[x], v[x] = c[x] - a[x], low[x] = std::min({low[x], a[x], b[x], c[x]}), high[x] = std::max({high[x], a[x], b[x], c[x]});
    const double half = solid ? .25 : .5;
    V n{half * (u[1] * v[2] - u[2] * v[1]), half * (u[2] * v[0] - u[0] * v[2]), half * (u[0] * v[1] - u[1] * v[0])};
    const double all = std::abs(n[0]) + std::abs(n[1]) + std::abs(n[2]);
    if (!(all > 0) || !std::isfinite(all)) continue;
    if (n[2] < 0 || (n[2] == 0 && (n[1] < 0 || (n[1] == 0 && n[0] < 0))))
      for (double& x : n) x = -x;
    V& cell = cells[{int(std::lround(kCells * n[0] / all)), int(std::lround(kCells * n[1] / all))}];
    for (std::size_t x = 0; x < 3; ++x) cell[x] += n[x];
  }
  if (cells.empty()) return nullptr;
  for (const auto& [_, n] : cells) to->faces.push_back({float(n[0]), float(n[1]), float(n[2])});
  // The foremost along each of 98 ways, some 20 degrees apart.
  std::set<std::uint32_t> rim;
  for (int way = 0; way < 125; ++way) {
    const V w{way % 5 - 2., way / 5 % 5 - 2., way / 25 - 2.};
    if (std::max({std::abs(w[0]), std::abs(w[1]), std::abs(w[2])}) < 2) continue;
    double most = -INFINITY;
    std::uint32_t found = 0;
    for (const std::uint32_t k : *mesh.indices()) {
      const V p = at(k);
      if (const double far = w[0] * p[0] + w[1] * p[1] + w[2] * p[2]; far > most) most = far, found = k;
    }
    rim.insert(found);
  }
  for (const std::uint32_t k : rim) {
    const V p = at(k);
    to->rim.push_back({float(p[0] - .5 * (low[0] + high[0])), float(p[1] - .5 * (low[1] + high[1])), float(p[2] - .5 * (low[2] + high[2]))});
  }
  return to;
}

/// OpenedScene::Impl::shining. `changes`: by node, whether its emission does.
std::vector<std::shared_ptr<const Facing>> shining(const OpenedScene::Impl& o, const std::vector<char>& changes) {
  const eval::SceneEvaluator::Impl& e = *o.e;
  std::vector<std::shared_ptr<const Facing>> to(e.nodes.size());
  const auto round = std::make_shared<const Facing>();
  std::map<std::pair<const void*, bool>, std::shared_ptr<const Facing>> known;  // by mesh
  for (const std::uint32_t i : o.parts3.nodes) {
    const eval::NodePrep& p = e.nodes[i];
    const auto& light = o.resident.nodes[i][schema::PropertyId::Emission];
    if (!changes[i] && !(std::max({light[0], light[1], light[2]}) > 1)) continue;
    if (p.domain == schema::RadiometricDomain::DisplayReferred || p.shader >= 0 || p.copied >= 0 || std::ranges::any_of(p.maps, [](const auto& m) { return m.kind == schema::SurfaceMapKind::Emission || m.kind == schema::SurfaceMapKind::Cut; })) continue;
    if (p.geometry.kind != eval::NodeGeometry::Kind::Mesh || p.bend) {
      to[i] = round;
      continue;
    }
    const auto bytes = o.evaluator->resource(p.geometry.resource);
    if (!bytes) continue;
    const auto [found, first] = known.try_emplace({bytes->data(), p.double_sided});
    if (first) found->second = facing(*flatbuffers::GetRoot<schema::MeshData>(bytes->data()), p.double_sided);
    to[i] = found->second;
  }
  return to;
}

}  // namespace

OpenedScene::OpenedScene() : impl_(std::make_unique<Impl>()) {}
OpenedScene::~OpenedScene() = default;

const eval::SceneEvaluator& OpenedScene::evaluator() const { return *impl_->evaluator; }
std::int64_t OpenedScene::duration() const { return impl_->evaluator->duration(); }
const ir::Hash& OpenedScene::package_hash() const { return impl_->package->container().package_hash; }
const ir::Container& OpenedScene::container() const { return impl_->package->container(); }
const OpenStages& OpenedScene::stages() const { return impl_->stages; }
const OpenCounts& OpenedScene::counts() const { return impl_->counts; }
// What the arrays counted here point to is about as much again.
std::size_t OpenedScene::held_bytes() const {
  std::size_t views = 0;
  for (const View& v : impl_->views) views += v.scene->held_bytes();  // of one that several show, more than once
  return 2 * (impl_->package->held_bytes() + impl_->counts.resident_scene_bytes) + views;
}

std::vector<ir::Hash> OpenedScene::meshes() const {
  std::vector<ir::Hash> out;
  std::set<ir::Hash> seen;
  for (const auto& n : impl_->e->nodes)
    if (n.geometry.kind == eval::NodeGeometry::Kind::Mesh && seen.insert(n.geometry.resource).second)
      out.push_back(n.geometry.resource);
  return out;
}

bool OpenedScene::may_finish() const { return impl_->e->finish >= 0 || impl_->e->above_white; }
bool OpenedScene::may_layer() const { return impl_->e->overlaid; }
bool OpenedScene::has_finish() const { return impl_->e->finish >= 0; }
std::span<const OpenedScene::Standpoint> OpenedScene::standpoints() const { return impl_->around->rests(*impl_).standpoints(); }
OpenedScene::Frames OpenedScene::rests(std::uint32_t node, std::int64_t frame, std::int64_t first, std::int64_t end) const {
  return impl_->around->rests(*impl_).rests(node, frame, first, end);
}
bool OpenedScene::draws_3d() const { return impl_->evaluator->draws_3d(); }
bool OpenedScene::shows_3d() const {
  return draws_3d() || std::ranges::any_of(impl_->views, [](const View& v) { return v.scene->shows_3d(); });
}
std::vector<const schema::ScenePackage*> OpenedScene::packages() const {
  std::vector<const schema::ScenePackage*> out{container().package()};
  for (const View& v : impl_->views)
    for (const schema::ScenePackage* p : v.scene->packages())
      if (std::ranges::find(out, p) == out.end()) out.push_back(p);
  return out;
}
bool OpenedScene::has_world() const { return impl_->e->in_world; }
bool OpenedScene::has_planes() const { return impl_->e->planes; }
bool OpenedScene::shows_world(std::int64_t frame) const {
  return impl_->e->in_world && impl_->e->grid.frame_in_range(frame) && eval::FrameLayers(*impl_->e, frame, {}).world();
}

std::vector<OpenedScene::Formula> OpenedScene::formulas() const {
  std::vector<Formula> out;
  std::set<Formula> seen;
  for (const auto& n : impl_->e->nodes) {
    if (n.shape && n.bend)
      if (Formula f{n.bend_kernel.hash, {n.bend_kernel.outputs.begin(), n.bend_kernel.outputs.end()}, 3}; seen.insert(f).second) out.push_back(std::move(f));
    if (n.geometry.kind != eval::NodeGeometry::Kind::Kernel) continue;
    Formula f{n.kernel.hash, {n.kernel.outputs.begin(), n.kernel.outputs.end()}};
    if (seen.insert(f).second) out.push_back(std::move(f));
    if (n.kernel.rest[0] != eval::kNone)
      if (Formula rest{n.kernel.hash, {n.kernel.rest.begin(), n.kernel.rest.end()}}; seen.insert(rest).second) out.push_back(std::move(rest));
    if (n.kernel.value == eval::kNone) continue;
    Formula number{n.kernel.hash, {n.kernel.value, n.kernel.value, n.kernel.value}};
    if (seen.insert(number).second) out.push_back(std::move(number));
  }
  return out;
}

std::vector<std::shared_ptr<const eval::RowAsk>> OpenedScene::row_asks() const {
  std::vector<std::shared_ptr<const eval::RowAsk>> out;
  for (const auto& n : impl_->e->nodes) {
    if (n.copies && n.copies->forms) out.push_back(n.copies->forms->values);
    if (const eval::NodePrep::RowsPrep* rows = n.by_rows())
      for (const auto& ask : {rows->places, rows->looks})
        if (ask) out.push_back(ask);
  }
  return out;
}

OpenedScene::FormulaCounts OpenedScene::formula_counts() const {
  FormulaCounts out;
  auto t = Clock::now();
  const eval::Formulas& f = *impl_->formulas();
  out.index_ms = ms_since(t);
  t = Clock::now();
  const eval::Formulas::Counts c = f.counts();
  out.make_ms = ms_since(t);
  out.programs = c.groups, out.formulas = c.formulas, out.refused = c.refused, out.nodes = c.nodes;
  out.ops = c.ops, out.runs = c.runs, out.bytes = c.bytes;
  return out;
}

const std::shared_ptr<const eval::Formulas>& OpenedScene::Impl::formulas() const {
  std::call_once(formulas_once, [&] {
    formulas_made = std::make_shared<const eval::Formulas>(*e, resident.nodes, varies->labels());
  });
  return formulas_made;
}

std::shared_ptr<const OpenedScene> OpenedScene::open_file(const std::filesystem::path& path,
                                                          ir::Diagnostics& diagnostics, const OpenOptions& options) {
  const auto t0 = Clock::now();
  std::string error;
  auto bytes = ir::read_file(path, error);
  if (!bytes) {
    diagnostics.add(ir::code("PACKAGE_INVALID"), path.string() + ": " + error);
    return nullptr;
  }
  const double read_ms = ms_since(t0);
  auto out = open(std::move(*bytes), diagnostics, options);
  if (out) const_cast<OpenStages&>(out->impl_->stages).read_ms = read_ms;  // before anyone shares it
  return out;
}

std::shared_ptr<const OpenedScene> OpenedScene::open(std::vector<std::uint8_t> bytes, ir::Diagnostics& diagnostics,
                                                     const OpenOptions& options) {
  const auto t = Clock::now();
  auto package = eval::OpenedPackage::open(std::move(bytes), diagnostics);
  if (!package) return nullptr;
  const double verify_ms = ms_since(t);
  auto out = open(std::move(package), diagnostics, options);
  if (out) const_cast<OpenStages&>(out->impl_->stages).verify_ms = verify_ms;  // before anyone shares it
  return out;
}

namespace detail {

void check_place(std::span<const std::int32_t> place, std::size_t owned) {
  std::vector<std::int64_t> by(owned, -1);  // the node at each place
  for (std::size_t i = 0; i < place.size(); ++i) {
    const std::int32_t k = place[i];
    if (k == -1) continue;
    if (k < 0 || std::size_t(k) >= owned) {
      std::fprintf(stderr, "palladion: N1 open: node %zu has place %d, outside the %zu owned nodes\n", i, k, owned);
      std::abort();
    }
    if (by[std::size_t(k)] >= 0) {
      std::fprintf(stderr, "palladion: N1 open: node %zu has place %d, which node %lld has (%zu owned nodes)\n", i, k,
                   static_cast<long long>(by[std::size_t(k)]), owned);
      std::abort();
    }
    by[std::size_t(k)] = std::int64_t(i);
  }
}

}  // namespace detail

struct OpenedScene::Beside {
  std::map<std::pair<const eval::OpenedPackage*, std::uint32_t>, std::shared_ptr<const OpenedScene>> made;  // by the package that it is a view of, and the Footage
  std::map<std::uint32_t, std::shared_ptr<const OpenedScene>> shots;  // another scene's, by the resource that it is
};

std::shared_ptr<const OpenedScene> OpenedScene::open(std::shared_ptr<const eval::OpenedPackage> package,
                                                     ir::Diagnostics& diagnostics, const OpenOptions& options) {
  Beside none;
  return open(std::move(package), diagnostics, options, none);
}

const std::vector<OpenedScene::View>& OpenedScene::views() const { return impl_->views; }

std::shared_ptr<const OpenedScene> OpenedScene::open(std::shared_ptr<const eval::OpenedPackage> package,
                                                     ir::Diagnostics& diagnostics, const OpenOptions& options, Beside& beside) {
  std::shared_ptr<OpenedScene> out(new OpenedScene());
  Impl& o = *out->impl_;
  o.package = std::move(package);

  auto t = Clock::now();
  o.evaluator = o.package->evaluator(diagnostics);
  if (!o.evaluator) return nullptr;
  o.stages.create_ms = ms_since(t);
  o.e = &eval::impl_of(*o.evaluator);
  const detail::EvalImpl& e = *o.e;
  if (!e.unbaked.empty()) {  // default options refuse a missing bake at creation; never reached
    diagnostics.add(ir::code("EVAL_UNSUPPORTED"), "a package with a bake missing is not opened by the frame program");
    return nullptr;
  }

  if (e.effects || e.materials) {
    auto plan = detail::shader_plan(e, diagnostics);
    if (!plan) return nullptr;
    o.shaders = std::make_shared<const detail::ShaderPlan>(std::move(*plan));
  }

  for (const std::uint32_t node : o.package->views()) {
    auto& seen = beside.made[{o.package->whole(), node}];
    if (!seen) {
      const schema::View& v = *eval::view_of(*o.package->container().package()->composition(), node);
      const std::shared_ptr<const OpenedScene> known = v.shot() ? beside.shots[v.shot()->index()] : nullptr;
      auto of = known ? nullptr : eval::OpenedPackage::view(o.package, node, diagnostics);
      Beside its;  // views of its own, where it is another package's
      auto made = of ? open(std::move(of), diagnostics, options, v.shot() ? its : beside) : known;
      if (!made) return nullptr;
      if (v.shot()) beside.shots[v.shot()->index()] = made;
      seen = std::move(made);
    }
    o.views.push_back({node, seen});
  }

  t = Clock::now();
  const detail::Carry carry = detail::carry_of(e, options);
  o.varies = std::make_unique<detail::Varies>(e, options.every_step_varies, &carry, options.unknown_read, o.views);
  o.stages.analysis_ms = ms_since(t);

  t = Clock::now();
  o.resident_time = o.evaluator->step_times(0, {})[0];
  o.resident = e.evaluate(o.resident_time);
  o.resident.in_frame.clear();
  o.stages.resident_ms = ms_since(t);

  t = Clock::now();
  const std::size_t count = e.nodes.size();
  for (std::uint32_t i = 0; i < count; ++i) {
    const eval::NodePrep& p = e.nodes[i];
    if (p.kind == schema::NodeKind::Surface) o.parts3.nodes.push_back(i);
    if (p.card == std::int32_t(i)) o.card_roots.push_back(i);
    if (p.kind == schema::NodeKind::Light) o.lights.push_back(i);
    if (p.kind == schema::NodeKind::Cutter) o.cutters.push_back(i);
    if (p.body_with != eval::kNone && !std::ranges::binary_search(o.joints, p.body_with)) o.joints.insert(std::ranges::upper_bound(o.joints, p.body_with), p.body_with);
    if (e.holds_density(i)) o.densities.push_back(i);
    if (p.space_lines) o.lines.push_back(i);
    if (p.density.cloud) open_cloud(o, i);
  }
  lay_marks(o);
  std::vector<char> ages(o.clouds.empty() ? 0 : count, 0);  // whose Age isn't 1 for good
  for (const auto& [i, cloud] : o.clouds) ages[i] = o.resident.nodes[i][schema::PropertyId::Age][0] != 1;
  for (std::uint32_t s = 0; !o.clouds.empty() && s < e.order.size(); ++s)
    if (const detail::EvalStep& step = e.order[s]; step.kind == detail::EvalStep::Kind::Property && step.property == schema::PropertyId::Age && o.varies->step_ever(s)) ages[step.node] = 1;
  for (auto& [i, cloud] : o.clouds)
    if (ages[i] && !cloud.always && cloud.cloud) cloud.always = cloud_box(*cloud.puffs);
  const std::span<const char> varying = o.varies->nodes_varying();
  std::vector<char> drawn_varying(varying.begin(), varying.end());  // what is copied, with the rows that it is copied for
  o.shining.assign(count, nullptr);
  if (e.finish >= 0) {
    std::vector<char> glows(count, 0), spreads(1, 0);  // whose emission changes, and whether what the finish spreads does
    for (std::uint32_t s = 0; s < e.order.size(); ++s) {
      const detail::EvalStep& step = e.order[s];
      if (step.kind != detail::EvalStep::Kind::Property) continue;
      using P = schema::PropertyId;
      if (step.property == P::Emission && !glows[step.node]) glows[step.node] = o.varies->step_ever(s);
      if (std::int32_t(step.node) == e.finish && (step.property == P::Bloom || step.property == P::Halation || step.property == P::Glare) && o.varies->step_ever(s)) spreads[0] = 1;
    }
    const auto& finish = o.resident.nodes[std::size_t(e.finish)];
    if (spreads[0] || finish[schema::PropertyId::Bloom][0] > 0 || finish[schema::PropertyId::Halation][0] > 0 || finish[schema::PropertyId::Glare][0] > 0) o.shining = shining(o, glows);
    for (std::size_t i = 0; i < count; ++i)
      if (o.shining[i]) drawn_varying[i] = 1;  // each frame's own: from far away a small one is drawn otherwise
  }
  for (const std::uint32_t i : o.parts3.nodes) {
    if (e.nodes[i].copied >= 0) drawn_varying[i] |= varying[std::size_t(e.nodes[i].copied)];
    for (const std::uint32_t m : e.nodes[i].marks) {
      for (std::int32_t up = std::int32_t(e.marks[m].node); up >= 0; up = e.nodes[std::size_t(up)].parent) drawn_varying[i] |= varying[std::size_t(up)];
    }
  }
  o.parts3.part(drawn_varying);
  for (const auto& p : o.parts3.parts) o.shining_parts.push_back(std::any_of(o.parts3.nodes.begin() + p.begin, o.parts3.nodes.begin() + p.end, [&](std::uint32_t i) { return o.shining[i] != nullptr; }));
  o.varies->index_presence(o.resident, &o.parts3);
  o.card_times = std::make_shared<const std::vector<detail::StillTimes>>(detail::card_times(o));
  o.stages.presence_ms = ms_since(t);

  t = Clock::now();
  // The paint order (D6): a node whose ZIndex, PaintRank or Order step can vary is a mover; every other
  // node's place is the resident scene's at every instant.
  std::int32_t view_transform = -1;  // the view group's transform step
  std::vector<char> moves(count, 0);
  for (std::uint32_t s = 0; s < e.order.size(); ++s) {
    const detail::EvalStep& step = e.order[s];
    using P = schema::PropertyId;
    const eval::NodePrep& p = e.nodes[step.node];  // a clip's place and a mask's are fixed, and no frame paints a Source
    // Follow the receiver, not the ShaderElement in isolation: its clock may be the receiver's own.
    if (step.kind == detail::EvalStep::Kind::Gradient && o.varies->step_ever(s) &&
        (p.kind == schema::NodeKind::Surface || p.kind == schema::NodeKind::Density) &&
        std::ranges::any_of(p.shader_values, [&](std::uint32_t v) { return e.nodes[v].at_hit && (p.shader_from != eval::kHere || o.varies->node_varies(v)); }))
      o.shading_steps.push_back(s);
    if (step.kind == detail::EvalStep::Kind::Property && o.varies->step_ever(s) &&
        p.part == schema::Part::Content && !p.sourced &&
        (step.property == P::ZIndex || step.property == P::PaintRank || (step.property == P::Order && p.ordered)))
      moves[step.node] = 1;
    if (step.kind == detail::EvalStep::Kind::Transform && step.node == e.view_group) view_transform = std::int32_t(s);
  }
  Skeleton(o, moves).lay();
  o.order_static = o.movers.empty();
  // A node's overlay records are resident when none of its steps can vary, and, for a lattice,
  // the view group it measures its zoom by cannot move either.
  const bool view_moves = view_transform >= 0 && o.varies->step_ever(std::uint32_t(view_transform));
  o.view_transform = view_transform;
  std::vector<std::int32_t> geometry_step(count, -1);
  for (std::uint32_t s = 0; s < e.order.size(); ++s)
    if (e.order[s].kind == detail::EvalStep::Kind::Geometry) geometry_step[e.order[s].node] = std::int32_t(s);
  o.record_resident.assign(count, 0);
  o.draw_slot.assign(count, -1);
  o.geometry_slot.assign(count, -1);
  o.constant_geometry.assign(count, 0);
  const bool contents = e.pictures || !e.layers.empty() || std::ranges::any_of(e.nodes, &eval::NodePrep::flat_copies);
  if (contents) o.picture_slot.assign(count, -1);
  for (std::uint32_t i = 0; contents && i < count; ++i)
    if (e.nodes[i].pictured || e.nodes[i].layered || e.nodes[i].flat_copies()) o.picture_slot[i] = std::int32_t(o.picture_slots++);
  for (const eval::NodePrep& p : e.nodes) {
    if (!p.net || o.nets.contains(p.net)) continue;
    const auto& xy = *p.net->places();
    std::vector<Vec2> places(xy.size() / 2);
    for (std::uint32_t k = 0; k < places.size(); ++k) places[k] = {xy.Get(2 * k), xy.Get(2 * k + 1)};
    o.nets.emplace(p.net, make_rest_net(std::move(places), {p.net->triangles()->begin(), p.net->triangles()->end()}));
  }
  o.scene_map_at.assign(count, -1);
  bool overlay_resident = o.order_static && e.layers.empty();
  for (std::uint32_t i = 0; i < count; ++i) {
    const eval::NodePrep& p = e.nodes[i];
    if (!p.paints_2d()) continue;
    const std::int32_t g = geometry_step[i];
    const bool geometry_varies = g >= 0 && o.varies->step_ever(std::uint32_t(g));
    // A geometry step whose sources N1 states an input list for goes through the worker's memo
    // (D7; worker.cpp geometry_key): a curve (not under a box read in a frame, whose stretch is
    // its locals'), a per-instant ExprPath or LinearPath, a node with alternates, or a trim or dash, with no warp.
    // Anything else is run as it is (D3).
    const bool warped = p.track[std::size_t(schema::PropertyId::Geometry)] >= 0;
    if (geometry_varies && !warped && !p.surface && e.masked.empty() && !(p.samples_curve() && p.in_framed_box) &&
        (p.per_instant() || !p.alternates.empty() || p.path_ops() || p.samples_curve()))
      o.geometry_slot[i] = std::int32_t(o.geometry_slots++);
    if (p.embedding != schema::Embedding::Screen || p.sourced) continue;
    o.record_resident[i] = !o.varies->node_varies(i) && !(p.lattice && view_moves);
    overlay_resident = overlay_resident && o.record_resident[i];
    if (o.record_resident[i]) {
      // Its scene map from the resident scene now, before it is shared (D6).
      if (p.in_view) {
        o.scene_map_at[i] = std::int32_t(o.scene_maps.size());
        o.scene_maps.push_back(e.relative(o.resident, i, e.view_group, eval::Activation{}));
      }
      continue;
    }
    o.draw_slot[i] = std::int32_t(o.draw_slots++);
    if (p.lattice) o.lattice_slots.push_back(std::uint32_t(o.draw_slot[i]));
    o.constant_geometry[i] = !p.lattice && !geometry_varies &&
                             o.resident.nodes[i].geometry.kind == eval::NodeGeometry::Kind::Path &&
                             o.resident.nodes[i].geometry.path != nullptr;
  }
  for (std::uint32_t i = 0; i < count; ++i) {
    if (e.nodes[i].kind != schema::NodeKind::Footage) continue;
    OpenedScene::Impl::FootageUse use{i, {}, {}, {}};
    for (std::uint32_t n = 0; e.nodes[i].footage->view && n < count; ++n)
      e.nodes[n].each_paint([&](const eval::PaintPrep& paint) {
        if (paint.footage == i) use.users.push_back(n);
      });
    for (const std::uint32_t s : o.varies->led_by(i)) {
      const std::uint32_t n = e.order[s].node;
      if (e.order[s].kind == detail::EvalStep::Kind::Content) use.pictures.push_back(std::uint32_t(o.picture_slot[n]));
      else if (o.draw_slot[n] >= 0) use.draws.push_back(std::uint32_t(o.draw_slot[n]));
    }
    o.footage.push_back(std::move(use));
  }
  // D19: a node under a moving view group that is no read node is not evaluated on a camera frame,
  // so its world, world bounds and stroke scale in a worker's or the resident scene are not exact
  // (readers.h). The group moves when its transform or paint step can vary.
  std::int32_t view_paint = -1;
  for (std::uint32_t s = 0; s < e.order.size(); ++s)
    if (e.order[s].kind == detail::EvalStep::Kind::Paint && e.order[s].node == e.view_group) view_paint = std::int32_t(s);
  const bool camera_moves = carry.group != eval::kWorldFrame &&
                            (view_moves || (view_paint >= 0 && o.varies->step_ever(std::uint32_t(view_paint))));
  if (carry.on() && camera_moves) {
    o.inexact.assign(count, 0);
    for (std::uint32_t i = 0; i < count; ++i) o.inexact[i] = carry.under[i] && !carry.read_node[i];
    o.any_inexact = std::find(o.inexact.begin(), o.inexact.end(), char(1)) != o.inexact.end();
  }
  // A resident node under the moving group writes the plain form in view, which K5.d's switch and the
  // header's range decide per step (Writer::exceptions): the overlay is walked, not one realization.
  if (!o.inexact.empty()) overlay_resident = false;
  // A group whose fade, or whose clip's or mask's visibility, varies is another one per step over draws that hold.
  for (std::uint32_t i : e.grouped) overlay_resident = overlay_resident && !o.varies->node_varies(i);
  o.overlay_resident = overlay_resident;
  // D18: what a draw in view reads of the view group is its header's, so the group's transform and
  // stroke scale, and what follows from them down the tree, rewrite none of its records.
  o.moves_only.assign(count, 0);
  o.above_view.assign(count, 0);
  if (e.view_group != eval::kWorldFrame) {
    for (std::int32_t m = std::int32_t(e.view_group); m >= 0; m = e.nodes[std::size_t(m)].parent)
      o.above_view[std::size_t(m)] = 1;
    for (std::uint32_t i = 0; i < count; ++i) {
      const eval::NodePrep& p = e.nodes[i];
      if (!p.paints_2d() || p.embedding != schema::Embedding::Screen || !p.in_view || p.lattice || p.clipped_curve)
        continue;
      bool still = true;  // no layout pose or travel from the node up to just below the group
      for (std::int32_t m = std::int32_t(i); still && m >= 0 && std::uint32_t(m) != e.view_group;
           m = e.nodes[std::size_t(m)].parent)
        still = e.nodes[std::size_t(m)].layout.empty() && e.nodes[std::size_t(m)].travels.empty();
      // Nor one beside another node, it or what holds it: what fades it there is not on its way up to the group.
      for (std::int32_t m = std::int32_t(i); still && m >= 0; m = e.nodes[std::size_t(m)].parent) still = !e.nodes[std::size_t(m)].ordered;
      o.moves_only[i] = still;
    }
    for (std::uint32_t i = 0; i < count; ++i) {
      const eval::NodePrep& p = e.nodes[i];
      if (!p.in_view) continue;
      std::uint32_t depth = 0;
      for (std::int32_t m = std::int32_t(i); m >= 0 && std::uint32_t(m) != e.view_group; m = e.nodes[std::size_t(m)].parent)
        ++depth;
      if (p.entity >= o.view_depth.size()) o.view_depth.resize(std::size_t(p.entity) + 1, 0);
      o.view_depth[p.entity] = std::max(o.view_depth[p.entity], depth);
    }
  }
  if (!overlay_resident) {
    // The paint walk (Impl::walk), segment by segment. A node whose paint step never varies keeps
    // the resident scene's visibility at every instant (nothing else writes it).
    std::vector<char> visibility_varies(count, 0);
    for (std::uint32_t s = 0; s < e.order.size(); ++s)
      if (e.order[s].kind == detail::EvalStep::Kind::Paint && o.varies->step_ever(s))
        visibility_varies[e.order[s].node] = 1;
    for (const eval::LayerPrep& l : e.layers) visibility_varies[l.node] = 1;  // where it may stand apart its item is checked
    o.run_starts.push_back(0);
    auto flush = [&](std::uint32_t at) {
      if (o.run_nodes.size() == o.run_starts.back()) return;
      o.walk.push_back({Impl::Walk::Kind::Run, std::uint32_t(o.run_starts.size() - 1), 0, at});
      o.run_starts.push_back(std::uint32_t(o.run_nodes.size()));
    };
    const auto& list = o.paint_list;
    for (Impl::Segment& sg : o.segments) {
      sg.walk_begin = std::uint32_t(o.walk.size());
      std::vector<std::pair<std::uint32_t, std::size_t>> open_checks;  // (paint list end, walk item)
      std::uint32_t run_at = 0;  // the first skeleton position of the run being gathered
      for (std::uint32_t x = sg.begin; x <= sg.end; ++x) {
        while (!open_checks.empty() && open_checks.back().first == x) {  // a checked subtree ends here
          flush(run_at);
          o.walk[open_checks.back().second].end = std::uint32_t(o.walk.size());
          open_checks.pop_back();
        }
        if (x == sg.end) break;
        const std::uint32_t i = list[x].node;
        const eval::NodePrep& p = e.nodes[i];
        const bool draws = p.paints_2d() && p.embedding == schema::Embedding::Screen;
        if (visibility_varies[i]) {
          flush(run_at);
          open_checks.emplace_back(list[x].end, o.walk.size());
          o.walk.push_back({Impl::Walk::Kind::Check, i, 0, x});
          if (!o.record_resident[i]) continue;  // a layer that holds still is a run's first node, below its item
        }
        if (!o.resident.nodes[i].visible) {  // hidden at every instant: its subtree never draws
          x = list[x].end - 1;
          continue;
        }
        if (!draws) continue;
        if (o.record_resident[i]) {
          if (o.run_nodes.size() == o.run_starts.back()) run_at = x;
          o.run_nodes.push_back(i);
          o.run_pos.push_back(x);
        } else {
          flush(run_at);
          o.walk.push_back({Impl::Walk::Kind::Node, i, 0, x});
        }
      }
      flush(run_at);
      sg.walk_end = std::uint32_t(o.walk.size());
    }
    for (std::size_t r = 0; !e.grouped.empty() && r + 1 < o.run_starts.size(); ++r) {
      o.run_group_starts.push_back(std::uint32_t(o.run_groups.size()));
      for (std::uint32_t at = o.run_starts[r]; at < o.run_starts[r + 1]; ++at)
        if (const std::int32_t g = e.group_of[o.run_nodes[at]]; at == o.run_starts[r] || o.run_groups.back().second != g)
          o.run_groups.emplace_back(at - o.run_starts[r], g);
    }
    o.run_group_starts.push_back(std::uint32_t(o.run_groups.size()));
    // D19: the walk's owned nodes that are not exact, in stretches of consecutive items, so a
    // worker decides K5.d's switch for their kept records by one bound per stretch.
    if (!o.inexact.empty()) {
      o.node_stretch.assign(count, Impl::kNoStretch);
      o.stretch_starts.push_back(0);
      auto close = [&] {
        if (o.stretch_nodes.size() > o.stretch_starts.back()) o.stretch_starts.push_back(std::uint32_t(o.stretch_nodes.size()));
      };
      for (const Impl::Walk& w : o.walk) {
        const eval::NodePrep& p = e.nodes[w.index];
        const bool member = w.kind != Impl::Walk::Kind::Run && o.inexact[w.index] && !o.record_resident[w.index] &&
                            p.paints_2d() && p.embedding == schema::Embedding::Screen;
        if (!member) {
          close();
          continue;
        }
        if (o.stretch_nodes.size() - o.stretch_starts.back() == detail::kStretch) close();
        o.node_stretch[w.index] = std::uint32_t(o.stretch_starts.size() - 1);
        o.stretch_nodes.push_back(w.index);
      }
      close();
    }
  }
  // The presence row's walk (Impl::walk_ranges, Impl::walk_movers): per epoch of the outermost Check items' presence
  // and the movers' (Varies::placed), every item but those of them absent over it, each with its subtree, and the movers
  // there.
  {
    using Walk = Impl::Walk;
    using Range = Impl::WalkRange;
    constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min(), kMax = std::numeric_limits<std::int64_t>::max();
    std::vector<std::uint32_t> outer;  // the outermost Check items, in walk order
    std::vector<Range> gaps;           // the stretches of items between them, always visited
    const bool on = o.varies->presence();
    if (on)
      for (const Impl::Segment& sg : o.segments)
        for (std::uint32_t w = sg.walk_begin; w < sg.walk_end;) {
          if (o.walk[w].kind == Walk::Kind::Check) {
            outer.push_back(w);
            w = o.walk[w].end;
            continue;
          }
          if (!gaps.empty() && gaps.back().end == w)
            ++gaps.back().end;
          else
            gaps.push_back({w, w + 1});
          ++w;
        }
    // Items 0 .. outer.size() - 1 are the outermost checks, then the movers.
    const std::uint32_t movers = std::uint32_t(o.movers.size()), shown_count = std::uint32_t(outer.size()) + movers;
    struct Event {
      std::int64_t frame;
      std::uint32_t item;
      bool on;
    };
    std::vector<Event> events;
    std::vector<char> shown(shown_count, on ? 0 : 1);
    if (on) {
      auto spans = [&](std::uint32_t item, const detail::Varies::Frames& f) {
        for (const auto& [a, b] : f) {
          if (a == kMin)
            shown[item] = 1;
          else
            events.push_back({a, item, true});
          if (b != kMax) events.push_back({b, item, false});
        }
      };
      for (std::uint32_t k = 0; k < outer.size(); ++k) spans(k, o.varies->present(o.walk[outer[k]].index));
      for (std::uint32_t m = 0; m < movers; ++m) spans(std::uint32_t(outer.size()) + m, o.varies->placed(o.movers[m].node));
    }
    std::sort(events.begin(), events.end(), [](const Event& x, const Event& y) { return x.frame < y.frame; });
    std::set<std::uint32_t> present;
    for (std::uint32_t k = 0; k < shown_count; ++k)
      if (shown[k]) present.insert(k);
    o.walk_epoch_at.assign(1, 0);
    o.walk_mover_at.assign(1, 0);
    auto add = [](std::vector<Range>& to, std::size_t begin, std::uint32_t a, std::uint32_t b) {
      if (to.size() > begin && to.back().end == a)
        to.back().end = b;
      else
        to.push_back({a, b});
    };
    auto same = [](const std::vector<Range>& v, std::size_t a, std::size_t b, std::size_t end) {
      return end - b == b - a && std::equal(v.begin() + std::ptrdiff_t(b), v.begin() + std::ptrdiff_t(end),
                                            v.begin() + std::ptrdiff_t(a),
                                            [](const Range& x, const Range& y) { return x.begin == y.begin && x.end == y.end; });
    };
    auto emit = [&](std::int64_t frame) {
      const std::size_t wb = o.walk_ranges.size(), mb = o.walk_movers.size();
      if (outer.empty()) {
        if (!o.walk.empty()) o.walk_ranges.push_back({0, std::uint32_t(o.walk.size())});
      } else {
        auto g = gaps.begin();
        for (auto it = present.begin(); it != present.end() && *it < outer.size(); ++it) {
          const std::uint32_t w = outer[*it];
          for (; g != gaps.end() && g->begin < w; ++g) add(o.walk_ranges, wb, g->begin, g->end);
          add(o.walk_ranges, wb, w, o.walk[w].end);
        }
        for (; g != gaps.end(); ++g) add(o.walk_ranges, wb, g->begin, g->end);
      }
      for (auto it = present.lower_bound(std::uint32_t(outer.size())); it != present.end(); ++it) {
        const std::uint32_t m = *it - std::uint32_t(outer.size());
        add(o.walk_movers, mb, m, m + 1);
      }
      if (frame != kMin) {
        const std::size_t e = o.walk_epoch_at.size() - 2;  // the epoch before
        if (same(o.walk_ranges, o.walk_epoch_at[e], wb, o.walk_ranges.size()) &&
            same(o.walk_movers, o.walk_mover_at[e], mb, o.walk_movers.size())) {
          o.walk_ranges.resize(wb);
          o.walk_movers.resize(mb);
          return;
        }
        o.walk_epoch_first.push_back(frame);
      }
      o.walk_epoch_at.push_back(std::uint32_t(o.walk_ranges.size()));
      o.walk_mover_at.push_back(std::uint32_t(o.walk_movers.size()));
    };
    o.walk_epoch_first.assign(1, kMin);
    emit(kMin);
    constexpr std::size_t kMostRanges = std::size_t(1) << 24;  // as Varies' stretches: one epoch beyond it
    for (std::size_t k = 0; k < events.size();) {
      const std::int64_t frame = events[k].frame;
      for (; k < events.size() && events[k].frame == frame; ++k)
        if (events[k].on)
          present.insert(events[k].item);
        else
          present.erase(events[k].item);
      emit(frame);
      if (o.walk_ranges.size() + o.walk_movers.size() > kMostRanges) {  // every item and mover, asked of present()
        o.walk_epoch_first = {kMin};  // fresh tables: the capped ones' memory freed
        o.walk_ranges = std::vector<Range>(o.walk.empty() ? 0 : 1, Range{0, std::uint32_t(o.walk.size())});
        o.walk_movers = std::vector<Range>(movers ? 1 : 0, Range{0, movers});
        o.walk_epoch_at = {0, std::uint32_t(o.walk_ranges.size())};
        o.walk_mover_at = {0, std::uint32_t(o.walk_movers.size())};
        break;
      }
    }
  }
  // D6: a worker scene owns the nodes a step that can vary writes, and reads every other node
  // from the resident scene.
  o.place.assign(count, -1);
  o.no_place.assign(count, -1);
  for (std::uint32_t s : o.varies->ever()) {
    const std::uint32_t i = e.order[s].node;
    if (o.place[i] < 0) o.place[i] = 0;
  }
  for (std::uint32_t i = 0; i < count; ++i)
    if (o.place[i] >= 0) {
      o.place[i] = std::int32_t(o.owned.size());
      o.owned.push_back(i);
    }
  detail::check_place(o.place, o.owned.size());
  if (!e.layers.empty()) {
    o.layer_place.assign(count, -1);
    std::vector<std::uint32_t> steps;
    o.varies->layer_steps(steps);
    for (std::uint32_t s : steps)
      if (std::int32_t& place = o.layer_place[e.order[s].node]; place < 0)
        place = std::int32_t(o.layer_owned.size()), o.layer_owned.push_back(e.order[s].node);
    detail::check_place(o.layer_place, o.layer_owned.size());
  }
  o.light_place.assign(count, -1);  // Worker::lights asks for them of a scene without any light too
  if (!o.lights.empty() || e.sent) {
    std::vector<char> shines(count, 0);
    for (std::size_t k = 0; e.sent && k < e.sent->lights.size(); ++k)
      if (e.sent->lights[k].of == eval::SentLight::Of::Shine) shines[e.sent->lights[k].node] = 1;
    using Kind = detail::EvalStep::Kind;
    const auto asked = [&](const detail::EvalStep& s) {
      if (e.nodes[s.node].kind == schema::NodeKind::Light) return s.kind == Kind::Property || s.kind == Kind::Transform || s.kind == Kind::Paint;
      return shines[s.node] && (s.kind == Kind::Paint || (s.kind == Kind::Property && s.property == schema::PropertyId::Emission));
    };
    std::vector<std::uint32_t> steps;
    if (!e.clip_graph)  // nothing waits for anything
      for (std::uint32_t k = 0; k < e.order.size(); ++k) {
        if (asked(e.order[k])) steps.push_back(k);
      }
    else {
      for (std::uint32_t s = 0; s < e.order_of.size(); ++s)
        if (e.order_of[s] >= 0 && asked(e.order[std::size_t(e.order_of[s])])) steps.push_back(s);
      steps = e.steps_of(std::move(steps));
    }
    o.light_steps = o.varies->part_of(std::move(steps));
    o.varies->part_steps(o.light_steps, steps);
    for (const std::uint32_t s : steps)
      if (std::int32_t& place = o.light_place[e.order[s].node]; place < 0)
        place = std::int32_t(o.light_owned.size()), o.light_owned.push_back(e.order[s].node);
    detail::check_place(o.light_place, o.light_owned.size());
  }
  o.resident.in_frame.clear();  // the scene maps' framed products: published empty (D6)
  o.resident_set = o.empty_generation();
  o.stages.records_ms = ms_since(t);

  o.around = std::make_shared<const detail::AroundCache>();
  o.counts.nodes = std::uint32_t(count);
  o.counts.steps = std::uint32_t(e.order.size());
  o.counts.varying_steps = std::uint32_t(o.varies->ever().size());
  for (std::uint32_t i = 0; i < count; ++i) o.counts.varying_nodes += o.varies->node_varies(i);
  for (std::uint32_t i = 0; i < count; ++i) o.counts.resident_nodes += o.record_resident[i];
  o.counts.paint_order_static = o.order_static;
  o.counts.overlay_resident = o.overlay_resident;
  o.counts.memo_nodes = o.geometry_slots;
  o.counts.objects3 = std::uint32_t(o.parts3.nodes.size());
  o.counts.parts3 = std::uint32_t(o.parts3.parts.size());
  o.counts.resident_scene_bytes = scene_bytes(o.resident);
  o.counts.carry = carry.off;
  o.counts.carry_why = carry.why;
  o.counts.camera_moves = camera_moves;
  o.counts.presence = o.varies->presence();
  o.counts.presence_off = o.varies->presence_off();
  o.counts.presence_epochs = o.varies->epochs();
  o.counts.presence_ranges = o.varies->ranges();
  o.counts.walk_epochs = std::uint32_t(o.walk_epoch_first.size());
  o.counts.walk_ranges = std::uint32_t(o.walk_ranges.size());
  for (std::uint32_t i = 0; i < count; ++i) {
    if (!e.nodes[i].in_view) continue;
    ++o.counts.under_group;
    o.counts.read_nodes += !carry.read_node.empty() && carry.read_node[i];
    o.counts.inexact_nodes += !o.inexact.empty() && o.inexact[i];
    o.counts.owned_under_group += o.place[i] >= 0;
  }
  for (std::uint32_t s = 0; s < e.order.size(); ++s) {
    const detail::EvalStep& step = e.order[s];
    if (step.kind == detail::EvalStep::Kind::Property && o.above_view[step.node] &&
        (step.property == schema::PropertyId::Opacity || step.property == schema::PropertyId::Visible ||
         step.property == schema::PropertyId::Brightness) &&
        o.varies->step_ever(s))
      o.counts.group_opacity_varies = true;
  }
  return out;
}

namespace detail {

ResidentView::ResidentView(const OpenedScene::Impl& o) {
  o.e->shell_of(o.resident, shell);
  view = std::make_unique<Scene>(shell, std::span<const eval::EvaluatedNode>(o.resident.nodes),
                                 std::span<const std::int32_t>(o.no_place));
}

}  // namespace detail

SlotCounts OpenedScene::slot_counts() const {
  std::uint64_t epoch = 0;
  const std::shared_ptr<detail::Resident> r = impl_->generation(epoch);
  SlotCounts c;
  c.made = impl_->slots_made.load(std::memory_order_relaxed);
  c.dropped = impl_->slots_dropped.load(std::memory_order_relaxed);
  c.draws = impl_->slots_draws.load(std::memory_order_relaxed);
  c.paths = impl_->slots_paths.load(std::memory_order_relaxed);
  c.emptied = impl_->resident_emptied.load(std::memory_order_relaxed);
  c.held_draws = r->draws.load(std::memory_order_relaxed);
  c.held_paths = r->paths.load(std::memory_order_relaxed);
  return c;
}

void OpenedScene::empty_slots() const {
  auto fresh = impl_->empty_generation();
  // Freed outside the lock, when no frame or description holds them: the old generation and the
  // workers' holds on it (a worker holds its own weakly, so one that never describes again keeps
  // nothing alive).
  std::shared_ptr<detail::Resident> old;
  std::vector<std::shared_ptr<const detail::ResidentHold>> holds;
  std::lock_guard lock(impl_->resident_mutex);
  old = std::move(impl_->resident_set);
  holds.swap(impl_->resident_holds);
  impl_->resident_set = std::move(fresh);
  impl_->resident_epoch.fetch_add(1, std::memory_order_release);
  impl_->resident_emptied.fetch_add(1, std::memory_order_relaxed);
}

std::shared_ptr<const detail::ResidentHold> OpenedScene::Impl::hold(std::shared_ptr<const OpenedScene> scene,
                                                                    std::uint64_t& epoch) const {
  auto h = std::make_shared<detail::ResidentHold>();
  h->scene = std::move(scene);
  std::lock_guard lock(resident_mutex);
  epoch = resident_epoch.load(std::memory_order_relaxed);
  h->generation = resident_set;
  h->held3.resize(parts3.parts.size());
  h->inside3.resize(parts3.parts.size());
  h->held_cards.resize(card_roots.size());
  resident_holds.push_back(h);
  return h;
}

void OpenedScene::Impl::release(const std::weak_ptr<const detail::ResidentHold>& held) const {
  std::shared_ptr<const detail::ResidentHold> out;  // dropped outside the lock
  std::lock_guard lock(resident_mutex);
  for (auto& h : resident_holds)
    if (!h.owner_before(held) && !held.owner_before(h)) {  // the same block: the weak pointer keeps its address
      std::swap(h, resident_holds.back());
      out = std::move(resident_holds.back());
      resident_holds.pop_back();
      break;
    }
}

RealizedSlots OpenedScene::realized() const {
  std::uint64_t epoch = 0;
  const std::shared_ptr<detail::Resident> r = impl_->generation(epoch);
  RealizedSlots out;
  out.pin = r;  // the pointers below are into this generation
  out.forms = r->forms_made.load(std::memory_order_relaxed);
  for (std::size_t i = 0; i < r->count; ++i) {
    if (const detail::NodeRecords* x = r->records[i].get())
      for (const Draw2& d : x->draws) {
        out.draws.push_back(&d);
        if (d.geometry.path) out.paths.push_back(d.geometry.path.get());
      }
    if (const detail::ConstantGeometry* g = r->geometry[i].get())
      if (g->ref && g->ref->path) out.paths.push_back(g->ref->path.get());
  }
  return out;
}

bool OpenedScene::holds_between(std::int64_t a, std::int64_t b, const eval::Shutter& shutter) const {
  const eval::SceneEvaluator& ev = *impl_->evaluator;
  if (!shutter.fault().empty() || !ev.grid().frame_in_range(a) || !ev.grid().frame_in_range(b)) return false;
  if (a > b) std::swap(a, b);
  // From the opening, where a frame of several steps has none but reads something: Varies::runs asks the same.
  const std::int64_t from = ev.grid().frame_start(a), to = eval::last_instant(*impl_->e, b, shutter);
  if (from == to) return true;  // one instant: nothing can change inside it
  if (a != b && impl_->e->grain) return false;  // each frame's is its own
  detail::Varies::Scratch scratch = impl_->varies->scratch();
  return impl_->varies->holds(a, b, detail::Span{from, to}, scratch) && impl_->varies->sent_alike(a, b, shutter);
}

// Two neighbours are one run when they need the same steps and none of those changes from the opening of the one to
// the last step of the other. Neighbours' spans overlap, so what holds over each of them holds over all of them together.
std::vector<OpenedScene::Run> OpenedScene::runs(std::int64_t first, std::int64_t end, const eval::Shutter& shutter) const {
  std::vector<Run> out;
  if (impl_->e->grain) {  // each frame's is its own
    for (std::int64_t f = first; f < end; ++f) out.push_back({f, 1});
    return out;
  }
  impl_->varies->runs(first, end, shutter, out);
  return out;
}

std::size_t OpenedScene::Impl::walk_epoch(std::int64_t frame) const {
  if (walk_epoch_first.size() < 2) return 0;
  return std::size_t(std::upper_bound(walk_epoch_first.begin(), walk_epoch_first.end(), frame) - walk_epoch_first.begin() - 1);
}

}  // namespace palladion::scene
