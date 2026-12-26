#include "solids.h"

#include <cstring>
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

Shape::Shape(std::span<const double> points, std::span<const std::uint32_t> corners, bool clear)
    : points_(points), corners_(corners), clear_(clear) {
  measure();
}
Shape::Shape(std::vector<double> points, std::vector<std::uint32_t> corners)
    : own_points_(std::move(points)), own_corners_(std::move(corners)), points_(own_points_), corners_(own_corners_) {
  measure();
}

void Shape::measure() {
  for (std::size_t i = 0; i + 2 < points_.size(); i += 3)
    if (std::isfinite(points_[i] + points_[i + 1] + points_[i + 2])) box_.add({points_[i], points_[i + 1], points_[i + 2]});
}

const Shape::Tree& Shape::tree() const {
  std::call_once(once_, [&] {
    const std::uint32_t n = triangles();
    std::vector<Box3> boxes(n);
    std::vector<V3> middles(n);
    tree_.order.reserve(n);
    for (std::uint32_t i = 0; i < n; ++i) {
      for (const V3 p : triangle(i)) boxes[i].add(p);
      const V3 m = (boxes[i].lo + boxes[i].hi) * .5;
      if (!std::isfinite(m.x + m.y + m.z)) continue;
      middles[i] = m;
      tree_.order.push_back(i);
    }
    if (tree_.order.empty()) return;
    tree_.nodes.reserve(tree_.order.size());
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
      if (to - from <= 4 || !(of(e) > 0)) {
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
  });
  return tree_;
}

bool Shape::ahead(V3 o, V3 d) const {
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
    if (!(to * (1 + 1e-9) + 1e-12 >= std::fmax(from, 0.0))) continue;
    if (!b.count) {
      stack.push_back(b.second), stack.push_back(at + 1);
      continue;
    }
    for (std::uint32_t i = 0; i < b.count; ++i) {
      const auto p = triangle(t.order[b.first + i]);
      const V3 e1 = p[1] - p[0], e2 = p[2] - p[0], h = cross(d, e2);
      const double det = dot(e1, h);
      if (!(std::fabs(det) > 0)) continue;
      const V3 s = o - p[0], q = cross(s, e1);
      const double u = dot(s, h) / det, v = dot(d, q) / det;
      if (u >= 0 && v >= 0 && u + v <= 1 && dot(e2, q) / det > 0) return true;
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
  copies_.assign(nodes.size(), -1), child_.assign(nodes.size(), 0), formula_.resize(nodes.size());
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
    if (n.kind_type() == S::NodeKind::Camera && camera_ < 0) camera_ = std::int32_t(i);
    const auto* surface = n.kind_as_Surface();
    if (!surface || n.part() != S::Part::Content) continue;
    surfaces_.push_back(i);
    if (const auto* p = surface->source_as_ParametricSurface()) {
      const std::array<std::uint32_t, 3> out{p->x(), p->y(), p->z()};
      if (auto made = eval::Program::compile(graph, out, 2, error)) formula_[i] = std::make_shared<const eval::Program>(std::move(*made));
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
    std::vector<double> points(3 * std::size_t(nu) * nv);
    const double seconds = eval::FrameGrid::seconds(evaluator_->time_of(node, scene));
    for (std::uint32_t a = 0; a < nu; ++a)
      for (std::uint32_t b = 0; b < nv; ++b) {
        const std::array<double, 2> uv{s.u_min() + (s.u_max() - s.u_min()) * a / std::max(1u, nu - 1),
                                       s.v_min() + (s.v_max() - s.v_min()) * b / std::max(1u, nv - 1)};
        std::array<double, 3> out;
        formula_[node]->evaluate(eval::Point{seconds, uv, scene.reads}, std::span<double>(out));
        for (std::size_t k = 0; k < 3; ++k) points[3 * (std::size_t(a) * nv + b) + k] = out[k];
      }
    std::vector<std::uint32_t> corners;
    corners.reserve(6 * std::size_t(nu) * nv);
    for (std::uint32_t a = 0; a + 1 < nu; ++a)
      for (std::uint32_t b = 0; b + 1 < nv; ++b) {
        const std::uint32_t k = a * nv + b;
        for (const std::uint32_t t : {k, k + nv, k + nv + 1, k, k + nv + 1, k + 1}) corners.push_back(t);
      }
    auto made = std::make_shared<const Shape>(std::move(points), std::move(corners));
    const std::lock_guard lock(kept_->lock);
    if (kept_->formulas.size() >= 256) kept_->formulas.clear();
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

std::vector<Solid> Solids::at(const eval::EvaluatedScene& scene, const std::set<SolidKey>* only) const {
  std::vector<Solid> out;
  struct Row {
    Mat4 place;
    std::uint32_t row, which;
  };
  // Where a row of a Copies puts its copy, and which child that is; nothing where it has none.
  const auto placed = [&](const S::Copies& c, std::uint32_t r, const eval::RowTables::Instant& instant, const eval::RowTable::Moment& moment) -> std::optional<Row> {
    const std::uint32_t t = c.table();
    std::array<double, 4> v;
    const auto get = [&](std::uint32_t column) {
      return column != 0xFFFFFFFFu && tables_->value(t, column, r, instant, std::span<double>(v).first(tables_->width(t, column)));
    };
    if (!tables_->table(t)->there(r, moment) || (get(c.shown()) && v[0] == 0)) return std::nullopt;
    Row row{{}, r, 0};
    if (get(c.which())) {
      if (v[0] < -.5) return std::nullopt;
      row.which = std::uint32_t(std::lround(v[0]));
    }
    V3 place, size{1, 1, 1};
    std::array<double, 4> q{0, 0, 0, 1};
    if (get(c.place())) place = {v[0], v[1], v[2]};
    if (get(c.turn())) q = v;
    if (get(c.size())) size = tables_->width(t, c.size()) == 1 ? V3{v[0], v[0], v[0]} : V3{v[0], v[1], v[2]};
    const double l = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]), x = q[0] / l, y = q[1] / l, z = q[2] / l, w = q[3] / l;
    row.place = {(1 - 2 * (y * y + z * z)) * size.x, 2 * (x * y + z * w) * size.x, 2 * (x * z - y * w) * size.x, 0,
                 2 * (x * y - z * w) * size.y, (1 - 2 * (x * x + z * z)) * size.y, 2 * (y * z + x * w) * size.y, 0,
                 2 * (x * z + y * w) * size.z, 2 * (y * z - x * w) * size.z, (1 - 2 * (x * x + y * y)) * size.z, 0,
                 place.x, place.y, place.z, 1};
    return row;
  };
  std::map<std::uint32_t, std::vector<Row>> rows;  // by Copies: every row, for all of its children
  for (const std::uint32_t i : surfaces_) {
    const eval::EvaluatedNode& n = scene.nodes[i];
    if (!n.visible || !eval::opacity_shows(n.opacity)) continue;
    const auto named = only ? only->lower_bound({i, 0}) : std::set<SolidKey>::const_iterator();
    if (only && (named == only->end() || named->node != i)) continue;
    const auto shape = this->shape(i, scene);
    if (!shape || shape->box().empty()) continue;
    const S::Surface& surface = *composition_->nodes()->Get(i)->kind_as_Surface();
    Solid solid{{i}, shape, n.world, surface.double_sided(), n.opacity < .999 || shape->clear()};
    if (surface.maps())
      for (const S::SurfaceMap* m : *surface.maps()) solid.clear |= m->alpha() || m->kind() == S::SurfaceMapKind::Cut;
    if (copies_[i] < 0) {
      if (volume_of(solid.world) != 0) out.push_back(std::move(solid));
      continue;
    }
    const auto node = std::uint32_t(copies_[i]);
    const auto back = inverse_of(scene.nodes[node].world);
    if (!back || !tables_) continue;
    const S::Copies& c = *composition_->nodes()->Get(node)->kind_as_Copies();
    const eval::RowTables::Instant instant{evaluator_->time_of(node, scene), scene.reads};
    const Mat4 below = times(*back, n.world);
    const auto put = [&](const Row& r) {
      if (r.which != child_[i]) return;
      solid.key.row = r.row;
      solid.world = times(times(scene.nodes[node].world, r.place), below);
      if (volume_of(solid.world) != 0) out.push_back(solid);
    };
    if (only) {
      const auto moment = tables_->moment(c.table(), instant);
      for (auto at = named; at != only->end() && at->node == i; ++at)
        if (const auto r = placed(c, at->row, instant, moment)) put(*r);
      continue;
    }
    const auto [at, fresh] = rows.try_emplace(node);
    if (fresh) {
      const auto moment = tables_->moment(c.table(), instant);
      for (std::uint32_t r = 0; r < tables_->table(c.table())->rows(); ++r)
        if (const auto row = placed(c, r, instant, moment)) at->second.push_back(*row);
    }
    for (const Row& r : at->second) put(r);
  }
  return out;
}

// -- what the camera sees -----------------------------------------------------------------------------

Glance::Glance(const View& view) : view_(view), width_(std::max(1, int(std::lround(kHeight * view.aspect)))) {
  pixels_.resize(std::size_t(width_) * kHeight);
}

V3 Glance::camera(V3 p) const {
  const V3 q = p - view_.eye;
  return {dot(q, view_.right), dot(q, view_.up), -dot(q, view_.back)};
}

void Glance::draw(const Solid& solid, std::uint32_t index) {
  const Shape& s = *solid.shape;
  const std::size_t n = s.points().size() / 3;
  corners_.resize(n);
  Mat4 to{};  // straight into the camera's coordinates
  const std::array<V3, 3> rows{view_.right, view_.up, view_.back * -1};
  for (std::size_t c = 0; c < 4; ++c) {
    const V3 column = V3{solid.world[4 * c], solid.world[4 * c + 1], solid.world[4 * c + 2]} - (c == 3 ? view_.eye : V3{});
    for (std::size_t r = 0; r < 3; ++r) to[4 * c + r] = dot(rows[r], column);
  }
  for (std::size_t i = 0; i < n; ++i) corners_[i] = point_by(to, s.point(std::uint32_t(i)));
  const bool mirrored = volume_of(solid.world) < 0;
  for (std::uint32_t t = 0; t < s.triangles(); ++t)
    triangle({corners_[s.corner(t, 0)], corners_[s.corner(t, 1)], corners_[s.corner(t, 2)]}, solid.two_sided, mirrored, index, t);
}

void Glance::triangle(const std::array<V3, 3>& p, bool two_sided, bool mirrored, std::uint32_t solid, std::uint32_t index) {
  const double near = view_.near_clip;
  const int behind = int(!(p[0].z > near)) + int(!(p[1].z > near)) + int(!(p[2].z > near));
  if (behind == 3) return;
  if (behind) {  // cut at the near plane into one triangle or two
    std::array<V3, 4> cut;
    std::size_t n = 0;
    for (std::size_t k = 0; k < 3; ++k) {
      const V3 a = p[k], b = p[(k + 1) % 3];
      const bool in_a = a.z > near, in_b = b.z > near;
      if (in_a) cut[n++] = a;
      if (in_a != in_b) cut[n] = a + (b - a) * ((near - a.z) / (b.z - a.z)), cut[n++].z = near * (1 + 1e-9) + 1e-12;
    }
    for (std::size_t k = 2; k < n; ++k) triangle({cut[0], cut[k - 1], cut[k]}, two_sided, mirrored, solid, index);
    return;
  }
  std::array<double, 3> x, y, w;
  for (std::size_t k = 0; k < 3; ++k) {
    const double tall = 2 * (view_.perspective ? view_.half * p[k].z : view_.half);
    x[k] = width_ * .5 + (p[k].x / tall + view_.shift[0]) * kHeight;
    y[k] = kHeight * .5 - (p[k].y / tall + view_.shift[1]) * kHeight;
    w[k] = view_.perspective ? 1 / p[k].z : -p[k].z;
  }
  const double x0 = std::fmax(std::ceil(std::fmin(std::fmin(x[0], x[1]), x[2]) - .5), 0), y0 = std::fmax(std::ceil(std::fmin(std::fmin(y[0], y[1]), y[2]) - .5), 0);
  const double x1 = std::fmin(std::floor(std::fmax(std::fmax(x[0], x[1]), x[2]) - .5), width_ - 1), y1 = std::fmin(std::floor(std::fmax(std::fmax(y[0], y[1]), y[2]) - .5), kHeight - 1);
  if (!(x0 <= x1 && y0 <= y1)) return;
  const double area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);  // y runs down: a front face is negative
  if (!(area != 0) || (!two_sided && (area < 0) == mirrored)) return;
  const double k = 1 / area;
  const std::array<double, 3> dx{(y[1] - y[2]) * k, (y[2] - y[0]) * k, (y[0] - y[1]) * k}, dy{(x[2] - x[1]) * k, (x[0] - x[2]) * k, (x[1] - x[0]) * k};
  const double step = dx[0] * w[0] + dx[1] * w[1] + dx[2] * w[2];
  for (int row = int(y0); row <= int(y1); ++row) {
    std::array<double, 3> e;
    for (std::size_t i = 0; i < 3; ++i) {
      const std::size_t j = (i + 1) % 3;
      e[i] = (x0 + .5 - x[j]) * dx[i] + (row + .5 - y[j]) * dy[i];
    }
    double value = e[0] * w[0] + e[1] * w[1] + e[2] * w[2];
    Pixel* at = &pixels_[std::size_t(row) * std::size_t(width_) + std::size_t(x0)];
    for (int column = int(x0); column <= int(x1); ++column, ++at, value += step) {
      if (e[0] >= 0 && e[1] >= 0 && e[2] >= 0 && float(value) > at->near) *at = {float(value), solid, index};
      for (std::size_t i = 0; i < 3; ++i) e[i] += dx[i];
    }
  }
}

bool Glance::shows(V3 point, std::uint32_t a, std::uint32_t b) const {
  const V3 c = camera(point);
  if (!(c.z > view_.near_clip)) return false;
  const double tall = 2 * (view_.perspective ? view_.half * c.z : view_.half);
  const double x = width_ * .5 + (c.x / tall + view_.shift[0]) * kHeight, y = kHeight * .5 - (c.y / tall + view_.shift[1]) * kHeight;
  if (!(x >= 0 && y >= 0 && x < width_ && y < kHeight)) return false;
  const double near = view_.perspective ? 1 / c.z : -c.z, close = view_.perspective ? .02 * near : .02 * tall;
  for (int row = std::max(0, int(y) - 1); row <= std::min(kHeight - 1, int(y) + 1); ++row)
    for (int column = std::max(0, int(x) - 1); column <= std::min(width_ - 1, int(x) + 1); ++column)
      if (const Pixel& p = at(column, row); (p.solid == a || p.solid == b) && std::fabs(p.near - near) <= close) return true;
  return false;
}

std::map<std::pair<std::uint32_t, std::uint32_t>, int> Glance::crossings(std::span<const Solid> solids) const {
  std::map<std::pair<std::uint32_t, std::uint32_t>, int> out;
  // How near the plane of a pixel's triangle is at another pixel, as `near` is.
  const auto carried = [&](const Pixel& p, int column, int row) {
    const auto t = solids[p.solid].triangle(p.triangle);
    const V3 a = camera(t[0]), n = cross(camera(t[1]) - a, camera(t[2]) - a);
    const double u = ((column + .5 - width_ * .5) / kHeight - view_.shift[0]) * 2 * view_.half,
                 v = ((kHeight * .5 - row - .5) / kHeight - view_.shift[1]) * 2 * view_.half, c = dot(n, a);
    return view_.perspective ? (n.x * u + n.y * v + n.z) / c : -(c - n.x * u - n.y * v) / n.z;
  };
  for (int row = 0; row < kHeight; ++row)
    for (int column = 0; column < width_; ++column)
      for (const auto& [dx, dy] : {std::pair(1, 0), std::pair(0, 1)}) {
        if (column + dx >= width_ || row + dy >= kHeight) continue;
        const Pixel &p = at(column, row), &q = at(column + dx, row + dy);
        if (p.solid == q.solid || p.solid == 0xFFFFFFFFu || q.solid == 0xFFFFFFFFu) continue;
        if (view_.perspective && std::fabs(p.near - q.near) > .1f * std::max(p.near, q.near)) continue;
        if (carried(q, column, row) <= double(p.near) && carried(p, column + dx, row + dy) <= double(q.near))
          ++out[std::minmax(p.solid, q.solid)];
      }
  return out;
}

}  // namespace palladion::daemon::lint
