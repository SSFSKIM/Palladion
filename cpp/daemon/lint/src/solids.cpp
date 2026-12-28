#include "solids.h"

#include <atomic>
#include <limits>

namespace palladion::daemon::lint {

namespace S = palladion::schema;
using P = S::PropertyId;
using eval::Mat4;

Mat4 times(const Mat4& a, const Mat4& b) {
  Mat4 r{};
  for (std::size_t c = 0; c < 4; ++c)
    for (std::size_t i = 0; i < 4; ++i)
      for (std::size_t k = 0; k < 4; ++k) r[c * 4 + i] += a[k * 4 + i] * b[c * 4 + k];
  return r;
}

double volume_of(const Mat4& m) { return dot({m[0], m[1], m[2]}, cross({m[4], m[5], m[6]}, {m[8], m[9], m[10]})); }

std::optional<Mat4> inverse_of(const Mat4& m) {
  const V3 a{m[0], m[1], m[2]}, b{m[4], m[5], m[6]}, c{m[8], m[9], m[10]}, t{m[12], m[13], m[14]};
  const double d = volume_of(m);
  if (!(std::fabs(d) > 0) || !std::isfinite(d)) return std::nullopt;
  const V3 x = cross(b, c) * (1 / d), y = cross(c, a) * (1 / d), z = cross(a, b) * (1 / d);
  return Mat4{x.x, y.x, z.x, 0, x.y, y.y, z.y, 0, x.z, y.z, z.z, 0, -dot(x, t), -dot(y, t), -dot(z, t), 1};
}

// -- a shape ------------------------------------------------------------------------------------------

static std::uint64_t next_serial() {
  static std::atomic<std::uint64_t> made{0};
  return ++made;
}

Shape::Shape(std::span<const double> points, std::span<const std::uint32_t> corners, bool clear)
    : points_(points), corners_(corners), clear_(clear), serial_(next_serial()) {
  for (std::size_t i = 0; i + 2 < points_.size(); i += 3)
    if (std::isfinite(points_[i] + points_[i + 1] + points_[i + 2])) box_.add({points_[i], points_[i + 1], points_[i + 2]});
  const std::size_t n = points_.size() / 3;
  for (std::size_t i = 0; i < std::min<std::size_t>(n, 512); ++i) few_.push_back(point(std::uint32_t(i * n / std::min<std::size_t>(n, 512))));
}

Shape::Shape(std::uint32_t across, std::uint32_t along, Points points)
    : across_(across), along_(along), make_(std::move(points)), serial_(next_serial()) {
  constexpr std::uint32_t kFew = 24;
  const std::uint32_t nu = std::min(across, kFew), nv = std::min(along, kFew);
  std::vector<Place> places;
  for (std::uint32_t a = 0; a < nu; ++a)
    for (std::uint32_t b = 0; b < nv; ++b) places.push_back({nu < 2 ? 0 : a * (across - 1) / (nu - 1), nv < 2 ? 0 : b * (along - 1) / (nv - 1)});
  std::vector<double> at(3 * places.size());
  make_(places, at);
  for (std::size_t i = 0; i < places.size(); ++i) {
    few_.push_back({at[3 * i], at[3 * i + 1], at[3 * i + 2]});
    if (const V3 p = few_.back(); std::isfinite(p.x + p.y + p.z)) box_.add(p);
  }
  if (box_.empty() || (nu == across && nv == along)) return;
  const double more = .03 * box_.across();
  box_.lo = box_.lo - V3{more, more, more}, box_.hi = box_.hi + V3{more, more, more};
}

void Shape::whole() const {
  if (!make_) return;
  std::call_once(made_, [&] {
    own_points_.resize(3 * std::size_t(across_) * along_), own_corners_.reserve(6 * std::size_t(across_) * along_);
    std::vector<Place> places;
    places.reserve(std::size_t(across_) * along_);
    for (std::uint32_t a = 0; a < across_; ++a)
      for (std::uint32_t b = 0; b < along_; ++b) {
        places.push_back({a, b});
        const std::uint32_t k = a * along_ + b;
        if (a + 1 < across_ && b + 1 < along_) own_corners_.insert(own_corners_.end(), {k, k + along_, k + along_ + 1, k, k + along_ + 1, k + 1});
      }
    make_(places, own_points_);
    points_ = own_points_, corners_ = own_corners_;
  });
}

const Shape::Tree& Shape::tree() const {
  std::call_once(once_, [&] {
    whole();
    const std::uint32_t n = triangles();
    std::vector<Box3> boxes(n);
    std::vector<V3> middles(n);
    tree_.order.reserve(n);
    const auto bare = [](const std::array<V3, 3>& t) {  // no more than what rounding leaves
      const V3 x = t[1] - t[0], y = t[2] - t[0];
      const double most = std::max(length(x), length(y));
      return most <= 1e-14 * length(t[0]) || length(cross(x, y)) <= 1e-14 * most * most;
    };
    for (std::uint32_t i = 0; i < n; ++i) {
      const auto t = triangle(i);
      if (bare(t)) continue;
      for (const V3 p : t) boxes[i].add(p);
      const V3 m = (boxes[i].lo + boxes[i].hi) * .5;
      if (!std::isfinite(m.x + m.y + m.z)) continue;
      middles[i] = m;
      tree_.order.push_back(i);
    }
    if (tree_.order.empty()) return;
    const auto make = [&](const auto& self, std::uint32_t from, std::uint32_t to) -> std::uint32_t {
      const auto at = std::uint32_t(tree_.nodes.size());
      tree_.nodes.emplace_back();
      Box3 box, spread;
      for (std::uint32_t i = from; i < to; ++i) {
        const std::uint32_t t = tree_.order[i];
        box.add(boxes[t].lo), box.add(boxes[t].hi), spread.add(middles[t]);
      }
      tree_.nodes[at].box = box;
      const V3 e = spread.hi - spread.lo;
      const auto of = [axis = e.x > e.y ? (e.x > e.z ? 0 : 2) : (e.y > e.z ? 1 : 2)](V3 v) { return axis == 0 ? v.x : axis == 1 ? v.y : v.z; };
      if (to - from <= 4) {
        tree_.nodes[at].first = from, tree_.nodes[at].count = to - from;
        return at;
      }
      const std::uint32_t half = (from + to) / 2;
      std::nth_element(tree_.order.begin() + from, tree_.order.begin() + half, tree_.order.begin() + to,
                       [&](std::uint32_t i, std::uint32_t j) { return of(middles[i]) < of(middles[j]); });
      self(self, from, half);
      const std::uint32_t second = self(self, half, to);
      tree_.nodes[at].second = second;
      return at;
    };
    make(make, 0, std::uint32_t(tree_.order.size()));
    tree_.nodes.shrink_to_fit();
  });
  return tree_;
}

bool Shape::ahead(V3 o, V3 d, double least, double most, bool faces) const {
  const Tree& t = tree();
  if (t.nodes.empty()) return false;
  const V3 inv{1 / d.x, 1 / d.y, 1 / d.z};
  std::vector<std::uint32_t> stack{0};
  while (!stack.empty()) {
    const std::uint32_t at = stack.back();
    const Node& b = t.nodes[at];
    stack.pop_back();
    const double x0 = (b.box.lo.x - o.x) * inv.x, x1 = (b.box.hi.x - o.x) * inv.x, y0 = (b.box.lo.y - o.y) * inv.y,
                 y1 = (b.box.hi.y - o.y) * inv.y, z0 = (b.box.lo.z - o.z) * inv.z, z1 = (b.box.hi.z - o.z) * inv.z;
    const double from = std::fmax(std::fmax(std::fmin(x0, x1), std::fmin(y0, y1)), std::fmin(z0, z1));
    const double to = std::fmin(std::fmin(std::fmax(x0, x1), std::fmax(y0, y1)), std::fmax(z0, z1));
    if (!(to * (1 + 1e-9) + 1e-12 >= std::fmax(from, least)) || from > most) continue;
    if (!b.count) {
      stack.push_back(b.second), stack.push_back(at + 1);
      continue;
    }
    for (std::uint32_t i = 0; i < b.count; ++i) {
      const auto p = triangle(t.order[b.first + i]);
      const V3 e1 = p[1] - p[0], e2 = p[2] - p[0], h = cross(d, e2);
      const double det = dot(e1, h);
      if (!(std::fabs(det) > 0) || (faces && det > 0)) continue;
      const V3 s = o - p[0], q = cross(s, e1);
      const double u = dot(s, h) / det, v = dot(d, q) / det;
      if (const double far = dot(e2, q) / det; u >= 0 && v >= 0 && u + v <= 1 && far > least && far < most) return true;
    }
  }
  return false;
}

// -- the solids of a package --------------------------------------------------------------------------

std::optional<Solids> Solids::open(const ir::Container& package, const eval::SceneEvaluator& evaluator) {
  const S::Composition& c = *package.package()->composition();
  bool surface = false, camera = false;
  for (const S::Node* n : *c.nodes()) {
    surface |= n->kind_type() == S::NodeKind::Surface;
    camera |= n->kind_type() == S::NodeKind::Camera;
  }
  if (!surface || !camera) return std::nullopt;
  return Solids(package, evaluator);
}

Solids::Solids(const ir::Container& package, const eval::SceneEvaluator& evaluator)
    : evaluator_(&evaluator), composition_(package.package()->composition()), kept_(std::make_unique<Kept>()) {
  const auto& nodes = *composition_->nodes();
  if (const auto* size = composition_->frame_size(); size && size->y() > 0) aspect_ = size->x() / size->y();
  const eval::PackageResources resources{[&package](std::uint32_t i) { return package.resource(i); }, std::uint32_t(package.resources.size())};
  const eval::Graph graph = eval::package_graph(*package.package(), resources);
  std::string error;
  copies_.assign(nodes.size(), -1), cut_.assign(nodes.size(), 0), child_.assign(nodes.size(), 0), formula_.resize(nodes.size());
  std::vector<std::uint32_t> children(nodes.size());  // of a Copies: those that are content, so far
  bool copied = false;
  for (std::uint32_t i = 0; i < nodes.size(); ++i) {  // parents come first
    const S::Node& n = *nodes[i];
    if (n.parent() >= 0) {
      const auto up = std::uint32_t(n.parent());
      if (nodes[up]->kind_type() == S::NodeKind::Copies && n.part() == S::Part::Content) copies_[i] = std::int32_t(up), child_[i] = children[up]++;
      else copies_[i] = copies_[up], child_[i] = child_[up];
    }
    copied |= n.kind_type() == S::NodeKind::Copies;
    if (n.cut_by() && n.cut_by()->size()) cut_[i] = 1;
    if (n.parent() >= 0 && cut_[std::size_t(n.parent())]) cut_[i] = 1;
    if (const auto* light = n.kind_as_Light(); light && light->picture() && !light->unseen()) sky_ = std::int32_t(i);
    if (n.kind_type() == S::NodeKind::Camera && camera_ < 0) camera_ = std::int32_t(i);
    const auto* surface = n.kind_as_Surface();
    if (!surface || n.part() != S::Part::Content) continue;
    if (copies_[i] >= 0 && evaluator.places_on_card(std::uint32_t(copies_[i]))) continue;  // no known solids for this sweep
    surfaces_.push_back(i);
    if (const auto* p = surface->source_as_ParametricSurface()) {
      const std::array<std::uint32_t, 3> out{p->x(), p->y(), p->z()};
      if (auto made = eval::Program::compile(graph, out, 2, error)) formula_[i] = std::make_shared<const eval::RowFormula>(std::make_shared<const eval::Program>(std::move(*made)));
    }
  }
  if (copied) tables_ = eval::RowTables::open(*package.package(), graph, resources, error);
}

View Solids::view(const eval::EvaluatedScene& scene) const {
  const eval::EvaluatedNode& n = scene.nodes[std::size_t(camera_)];
  View v;
  v.aspect = aspect_;
  v.eye = {n.world[12], n.world[13], n.world[14]};
  v.right = unit({n.world[0], n.world[1], n.world[2]});
  v.up = unit({n.world[4], n.world[5], n.world[6]});
  v.back = unit({n.world[8], n.world[9], n.world[10]});
  v.perspective = composition_->nodes()->Get(std::uint32_t(camera_))->kind_as_Camera()->projection() == S::Projection::Perspective;
  v.half = v.perspective ? std::tan(n[P::VerticalFov][0] / 2) : n[P::OrthoHeight][0] / 2;
  v.near_clip = n[P::NearClip][0];
  v.far_clip = n[P::FarClip][0];
  if (sky_ >= 0 && scene.nodes[std::size_t(sky_)].visible)  // moved out for it, as cpp/scene's writer has it
    v.far_clip = std::max(v.far_clip, 2 * std::min(std::max(4 * v.far_clip, v.perspective ? 0 : 1000 * n[P::OrthoHeight][0]), 1e12));
  if (const auto* size = composition_->frame_size(); size && size->y() > 0)
    v.shift = {n[P::LensShift][0] / size->y(), n[P::LensShift][1] / size->y()};
  return v;
}

std::shared_ptr<const Shape> Solids::shape(std::uint32_t node, const eval::EvaluatedScene& scene) const {
  if (formula_[node]) {
    auto key = std::pair(node, evaluator_->surface_inputs(node, scene));
    {
      const std::lock_guard lock(kept_->lock);
      if (const auto at = kept_->formulas.find(key); at != kept_->formulas.end()) return at->second;
    }
    const auto& s = *composition_->nodes()->Get(node)->kind_as_Surface()->source_as_ParametricSurface();
    const std::uint32_t nu = s.u_samples(), nv = s.v_samples();
    const std::span<const double> its = evaluator_->reads_at(node, scene);
    auto made = std::make_shared<const Shape>(nu, nv, [&s, nu, nv, formula = formula_[node], reads = std::vector<double>(its.begin(), its.end()),
                                                       seconds = eval::FrameGrid::seconds(evaluator_->time_of(node, scene))](std::span<const Shape::Place> places, std::span<double> out) {
      std::vector<double> uv(2 * places.size());
      for (std::size_t i = 0; i < places.size(); ++i) {
        uv[i] = s.u_min() + (s.u_max() - s.u_min()) * places[i].a / std::max(1u, nu - 1);
        uv[places.size() + i] = s.v_min() + (s.v_max() - s.v_min()) * places[i].b / std::max(1u, nv - 1);
      }
      formula->run({uv.data(), nullptr, 2}, places.size(), seconds, reads, out);
    });
    const std::lock_guard lock(kept_->lock);
    // What one of them takes once its triangles are worked out, about; more than half a gigabyte is not kept.
    constexpr std::size_t kMost = std::size_t(512) << 20;
    const std::size_t bytes = 160 * std::size_t(nu) * nv + 8 * (its.size() + key.second.size()) + 16384;
    if (bytes > kMost) return made;
    if ((kept_->bytes += bytes) > kMost) kept_->formulas.clear(), kept_->bytes = bytes;
    return kept_->formulas.emplace(std::move(key), std::move(made)).first->second;
  }
  const eval::NodeGeometry& g = scene.nodes[node].geometry;
  if (g.kind != eval::NodeGeometry::Kind::Mesh) return nullptr;
  const std::lock_guard lock(kept_->lock);
  if (const auto at = kept_->meshes.find(g.resource); at != kept_->meshes.end()) return at->second;
  const auto bytes = evaluator_->resource(g.resource);
  if (!bytes) return nullptr;
  const auto& data = *flatbuffers::GetRoot<S::MeshData>(bytes->data());
  const std::size_t n = data.positions()->size() / 3;
  bool clear = false;
  if (const auto* c = data.colors(); c && n && c->size() == 4 * n) {
    double alpha = 0;
    for (std::size_t k = 0; k < n; ++k) alpha += c->Get(flatbuffers::uoffset_t(4 * k + 3));
    clear = alpha < .999 * double(n);
  }
  auto made = std::make_shared<const Shape>(std::span(data.positions()->data(), data.positions()->size()),
                                            std::span(data.indices()->data(), data.indices()->size()), clear);
  return kept_->meshes.emplace(g.resource, std::move(made)).first->second;
}

bool Solids::value(const Rows& at, std::uint32_t column, std::uint32_t row, std::array<double, 4>& out) const {
  if (column == 0xFFFFFFFFu) return false;
  const std::uint32_t t = at.copies->table();
  return tables_->value(t, column, row, at.instant, std::span<double>(out).first(tables_->width(t, column)));
}

/// Nothing where it has no copy.
std::optional<Solids::Rows::Row> Solids::row(const Rows& at, std::uint32_t r) const {
  const S::Copies& c = *at.copies;
  std::array<double, 4> v;
  if (!tables_->table(c.table())->there(r, at.moment) || (value(at, c.shown(), r, v) && v[0] == 0)) return std::nullopt;
  Rows::Row row;
  row.row = r;
  if (value(at, c.which(), r, v)) {
    if (v[0] < -.5) return std::nullopt;
    row.which = std::uint32_t(std::lround(v[0]));
  }
  if (value(at, c.place(), r, v)) row.place = {v[0], v[1], v[2]};
  if (value(at, c.size(), r, v)) row.size = tables_->width(c.table(), c.size()) == 1 ? V3{v[0], v[0], v[0]} : V3{v[0], v[1], v[2]};
  return row;
}

Mat4 Solids::placed(const Rows& at, const Rows::Row& row) const {
  std::array<double, 4> q;
  if (!value(at, at.copies->turn(), row.row, q)) q = {0, 0, 0, 1};
  const V3 size = row.size;
  const double l = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]), x = q[0] / l, y = q[1] / l, z = q[2] / l, w = q[3] / l;
  return {(1 - 2 * (y * y + z * z)) * size.x, 2 * (x * y + z * w) * size.x, 2 * (x * z - y * w) * size.x, 0,
          2 * (x * y - z * w) * size.y, (1 - 2 * (x * x + z * z)) * size.y, 2 * (y * z + x * w) * size.y, 0,
          2 * (x * z + y * w) * size.z, 2 * (y * z - x * w) * size.z, (1 - 2 * (x * x + y * y)) * size.z, 0,
          row.place.x, row.place.y, row.place.z, 1};
}

/// `all`: with every row that stands somewhere, worked out again only when what decides them changes.
Solids::Rows Solids::rows(std::uint32_t copies, const eval::EvaluatedScene& scene, bool all) const {
  const S::Copies& c = *composition_->nodes()->Get(copies)->kind_as_Copies();
  Rows out;
  out.copies = &c, out.instant = {evaluator_->time_of(copies, scene), evaluator_->reads_at(copies, scene), {}};
  if (const auto& along = scene.nodes[copies].along) out.instant.along = *along;
  out.moment = tables_->moment(c.table(), out.instant);
  if (!all) return out;
  std::vector<ir::Hash> key{tables_->rows_key(c.table(), out.instant)};
  for (const std::uint32_t column : {c.shown(), c.which(), c.place(), c.size()})
    if (column != 0xFFFFFFFFu) key.push_back(tables_->key(c.table(), column, out.instant));
  {
    const std::lock_guard lock(kept_->lock);
    if (const auto at = kept_->rows.find(copies); at != kept_->rows.end() && at->second.first == key) {
      out.all = at->second.second;
      return out;
    }
  }
  auto made = std::make_shared<std::vector<Rows::Row>>();
  for (std::uint32_t r = 0; r < tables_->table(c.table())->rows(); ++r)
    if (const auto row = this->row(out, r)) made->push_back(*row);
  out.all = made;
  const std::lock_guard lock(kept_->lock);
  kept_->rows.insert_or_assign(copies, std::pair(std::move(key), out.all));
  return out;
}

Standing Solids::at(const eval::EvaluatedScene& scene, const View& view, double least) const { return at(scene, nullptr, &view, least); }
Standing Solids::at(const eval::EvaluatedScene& scene, const std::set<SolidKey>& only) const { return at(scene, &only, nullptr, 0); }

Standing Solids::at(const eval::EvaluatedScene& scene, const std::set<SolidKey>* only, const View* view, double least) const {
  Standing out;
  // The most by which a matrix makes anything longer, or more.
  const auto stretch = [](const Mat4& m) { return std::sqrt(m[0] * m[0] + m[1] * m[1] + m[2] * m[2] + m[4] * m[4] + m[5] * m[5] + m[6] * m[6] + m[8] * m[8] + m[9] * m[9] + m[10] * m[10]); };
  const auto put = [&](const Solid& s) {
    if (volume_of(s.world) != 0 && (!view || view->cover(s.shape->box().by(s.world)).across() >= least)) out.solids.push_back(s);
  };
  for (const std::uint32_t i : surfaces_) {
    const eval::EvaluatedNode& n = scene.nodes[i];
    if (!n.visible || !eval::opacity_shows(n.opacity)) continue;
    const auto named = only ? only->lower_bound({i, 0}) : std::set<SolidKey>::const_iterator();
    if (only && (named == only->end() || named->node != i)) continue;
    auto shape = this->shape(i, scene);
    if (!shape || shape->box().empty()) continue;
    const S::Surface& surface = *composition_->nodes()->Get(i)->kind_as_Surface();
    Solid solid{{i}, shape.get(), n.world, surface.double_sided(), cut_[i] || n.opacity < .999 || shape->clear()};
    if (surface.maps())
      for (const S::SurfaceMap* m : *surface.maps()) solid.clear |= m->alpha() || m->kind() == S::SurfaceMapKind::Cut;
    out.shapes.push_back(std::move(shape));
    if (copies_[i] < 0) {
      put(solid);
      continue;
    }
    const auto node = std::uint32_t(copies_[i]);
    const Mat4& whole = scene.nodes[node].world;
    const auto back = inverse_of(whole);
    if (!back || !tables_) continue;
    const Mat4 below = times(*back, n.world);
    if (only) {
      const Rows rows = this->rows(node, scene, false);
      for (auto at = named; at != only->end() && at->node == i; ++at)
        if (const auto r = row(rows, at->row); r && r->which == child_[i]) solid.key.row = r->row, solid.world = times(times(whole, placed(rows, *r)), below), put(solid);
      continue;
    }
    // Most copies of many are small: their balls tell sooner than their boxes.
    const V3 middle = point_by(below, (solid.shape->box().lo + solid.shape->box().hi) * .5);
    const double stretched = stretch(whole), radius = solid.shape->box().across() / 2 * stretch(below) * stretched;
    const double reach = length(middle);
    const Rows rows = this->rows(node, scene, true);
    for (const Rows::Row& r : *rows.all) {
      if (r.which != child_[i]) continue;
      const double size = std::max({std::fabs(r.size.x), std::fabs(r.size.y), std::fabs(r.size.z)}), ball = radius * size;
      const double depth = -dot(point_by(whole, r.place) - view->eye, view->back) - ball - reach * size * stretched;  // at least
      if (depth > view->near_clip && 2 * std::sqrt(2.) * ball < least * view->tall(depth)) continue;
      solid.key.row = r.row, solid.world = times(times(whole, placed(rows, r)), below);
      put(solid);
    }
  }
  return out;
}

View::Cover View::cover(const Box3& box) const {
  Cover c;
  int behind = 0;
  bool farthest = true;
  for (int k = 0; k < 8; ++k) {
    const Seen at = see(box.corner(k));
    c.nearest = std::min(c.nearest, at.depth);
    farthest &= at.depth > far_clip;
    if (!(at.depth > near_clip)) ++behind;
    else c.x0 = std::min(c.x0, at.x), c.x1 = std::max(c.x1, at.x), c.y0 = std::min(c.y0, at.y), c.y1 = std::max(c.y1, at.y);
  }
  if (behind == 8 || farthest) return {};
  if (behind) c.x0 = c.y0 = -1e300, c.x1 = c.y1 = 1e300;  // it may be anywhere
  c.x0 = std::max(c.x0, -aspect / 2), c.x1 = std::min(c.x1, aspect / 2), c.y0 = std::max(c.y0, -.5), c.y1 = std::min(c.y1, .5);
  return c;
}

}  // namespace palladion::daemon::lint
