#include "palladion/eval/linear_path.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

#include "palladion/eval/path_ops.h"

namespace palladion::eval {

namespace S = palladion::schema;

namespace {

/// The points summed at once: small enough that a block of both coordinates stays in the first cache over every column.
constexpr std::size_t kBlock = 512;

struct Column {
  const double* wide;
  const float* narrow;
  double value;
};

template <bool First, class T>
void add_column(const T* m, double v, double* sum, std::size_t n) {
  for (std::size_t i = 0; i < n; ++i) {
    const double x = double(m[i]) * v;
    if constexpr (First)
      sum[i] = x;
    else
      sum[i] = sum[i] + x;
  }
}

void sum_block(std::span<const Column> columns, std::size_t from, double* sum, std::size_t n) {
  if (columns.empty()) {
    std::fill(sum, sum + n, 0.0);
    return;
  }
  const auto add = [&]<bool First>(const Column& c) {
    if (c.wide)
      add_column<First>(c.wide + from, c.value, sum, n);
    else
      add_column<First>(c.narrow + from, c.value, sum, n);
  };
  add.template operator()<true>(columns[0]);
  for (std::size_t k = 1; k < columns.size(); ++k) add.template operator()<false>(columns[k]);
}

/// The place of a LinearData's first entry that is not finite, or its size.
template <class V>
std::size_t not_finite(const V& entries) {
  const std::size_t n = entries.size();
  for (std::size_t i = 0; i < n; ++i)
    if (!std::isfinite(entries.Get(std::uint32_t(i)))) return i;
  return n;
}

using Resource = std::function<std::span<const std::uint8_t>(std::uint32_t)>;
using Terms = flatbuffers::Vector<flatbuffers::Offset<S::LinearTerm>>;

/// `has`: whose rows they are, and how many: "the path has 7 points".
std::string linear_data_problem(std::span<const std::uint8_t> bytes, std::size_t points, const std::string& has,
                                std::optional<std::size_t> outputs) {
  flatbuffers::Verifier verifier(bytes.data(), bytes.size());
  if (!verifier.VerifyBuffer<S::LinearData>(nullptr)) return "is not a LinearData buffer";
  const S::LinearData& d = *flatbuffers::GetRoot<S::LinearData>(bytes.data());
  if (d.wide() && d.narrow()) return "holds both wide and narrow entries";
  if (!d.wide() && !d.narrow()) return "holds no entries";
  if (d.rows() != points)
    return "has " + std::to_string(d.rows()) + " rows, and " + has;
  if (outputs && *outputs != 2 * std::size_t(d.columns()))
    return "has " + std::to_string(d.columns()) + " columns, and its values hold " + std::to_string(*outputs) +
           " outputs, not two per column";
  const std::size_t size = d.wide() ? d.wide()->size() : d.narrow()->size();
  if (size != std::size_t(d.rows()) * d.columns())
    return "holds " + std::to_string(size) + " entries, not " + std::to_string(d.rows()) + " times " +
           std::to_string(d.columns());
  if (const std::size_t bad = d.wide() ? not_finite(*d.wide()) : not_finite(*d.narrow()); bad != size)
    return "holds an entry that is not finite (row " + std::to_string(bad % d.rows()) + ", column " +
           std::to_string(bad / d.rows()) + ")";
  return {};
}

std::size_t outputs_of(const S::ExprRef* ref) { return ref && ref->outputs() ? ref->outputs()->size() : 0; }

/// `bake`: of a captured outline, whose one term's matrix is in it.
std::string terms_problem(const Terms* terms, const S::OutlineBake* bake, std::size_t points, const std::string& has, std::uint32_t count, const Resource& resource) {
  for (std::uint32_t k = 0; terms && k < terms->size(); ++k) {
    const S::LinearTerm& t = *terms->Get(k);
    const std::string what = "'s term " + std::to_string(k) + " ";
    const S::ResourceRef* data = bake ? bake->data() : t.data();
    if (data == nullptr || data->index() >= count) return what + "names no LinearData resource";
    if (auto why = linear_data_problem(resource(data->index()), points, has, outputs_of(t.values())); !why.empty())
      return what + why;
  }
  return {};
}

/// `made`: false of a captured outline without its bake, whose values alone are known.
void prepare_terms(const Terms* terms, const S::OutlineBake* bake, bool made, const Resource& resource, LinearPathPrep& out) {
  if (!terms) return;
  for (const S::LinearTerm* t : *terms) {
    if (made) {
      const S::LinearData& d = *flatbuffers::GetRoot<S::LinearData>(resource((bake ? bake->data() : t->data())->index()).data());
      out.rows = d.rows();
      out.terms.push_back({d.wide() ? d.wide()->data() : nullptr, d.narrow() ? d.narrow()->data() : nullptr, d.columns()});
    }
    if (const auto* o = t->values() ? t->values()->outputs() : nullptr) out.values.insert(out.values.end(), o->begin(), o->end());
  }
}

}  // namespace

void linear_sum(std::span<const LinearColumns> terms, std::span<const double> values, std::size_t rows,
                std::span<double> out) {
  std::vector<Column> columns[2];
  const double* v = values.data();
  for (const LinearColumns& t : terms)
    for (std::uint32_t k = 0; k < t.columns; ++k, v += 2)
      for (int c = 0; c < 2; ++c)
        if (v[c] != 0)  // a NaN counts
          columns[c].push_back({t.wide ? t.wide + k * rows : nullptr, t.wide ? nullptr : t.narrow + k * rows, v[c]});
  double sum[2][kBlock];
  for (std::size_t from = 0; from < rows; from += kBlock) {
    const std::size_t n = std::min(kBlock, rows - from);
    for (int c = 0; c < 2; ++c) sum_block(columns[c], from, sum[c], n);
    double* o = out.data() + 2 * from;
    for (std::size_t i = 0; i < n; ++i) {
      o[2 * i] = sum[0][i];
      o[2 * i + 1] = sum[1][i];
    }
  }
}

std::string linear_columns_problem(std::span<const std::uint8_t> bytes, std::size_t rows, const std::string& has) {
  return linear_data_problem(bytes, rows, has, std::nullopt);
}

std::string path_verbs_problem(std::span<const std::uint8_t> bytes, std::size_t& points) {
  points = 0;
  flatbuffers::Verifier verifier(bytes.data(), bytes.size());
  if (!verifier.VerifyBuffer<S::PathVerbs>(nullptr)) return "is not a PathVerbs buffer";
  const S::PathVerbs& v = *flatbuffers::GetRoot<S::PathVerbs>(bytes.data());
  if (v.verbs() && v.verbs()->size() && S::PathVerb(v.verbs()->Get(0)) != S::PathVerb::MoveTo)
    return "does not start with MoveTo";  // a segment has no point to start from (cpp/curve's paths)
  const auto* pieces = v.pieces();
  std::uint32_t cut = 0, left = 0;  // the next of the pieces, and what the current one still has to come
  const char* const sums = "has pieces that do not add up to its segments";
  if (v.verbs())
    for (std::uint8_t verb : *v.verbs()) {
      switch (S::PathVerb(verb)) {
        case S::PathVerb::MoveTo:
        case S::PathVerb::LineTo: points += 1; break;
        case S::PathVerb::QuadTo: points += 2; break;
        case S::PathVerb::CubicTo: points += 3; break;
        case S::PathVerb::Close: break;
        default: return "holds a verb no path has";
      }
      if (!pieces) continue;
      if (S::PathVerb(verb) == S::PathVerb::MoveTo || S::PathVerb(verb) == S::PathVerb::Close) {
        if (left) return "has pieces that run over the end of a subpath";
        continue;
      }
      if (left == 0) {
        if (cut == pieces->size() || pieces->Get(cut) == 0) return sums;
        left = pieces->Get(cut++);
      }
      --left;
    }
  if (pieces && (left || cut != pieces->size())) return sums;
  if (v.widths_to() && !v.widths()) return "has widths to go to and none to come from";
  for (const auto* widths : {v.widths(), v.widths_to()}) {
    if (!widths) continue;
    if (widths->size() != points) return "has widths that are not one for each of its points";
    for (const float w : *widths)
      if (!(w >= 0 && w <= std::numeric_limits<float>::max())) return "has a width that is no number of 0 or more";
  }
  return {};
}

std::vector<std::uint8_t> path_verbs(std::span<const std::uint8_t> bytes) {
  const auto* verbs = flatbuffers::GetRoot<S::PathVerbs>(bytes.data())->verbs();
  return verbs ? std::vector<std::uint8_t>(verbs->begin(), verbs->end()) : std::vector<std::uint8_t>{};
}

std::shared_ptr<const std::vector<std::uint32_t>> path_pieces(std::span<const std::uint8_t> bytes) {
  const auto* pieces = flatbuffers::GetRoot<S::PathVerbs>(bytes.data())->pieces();
  return pieces ? std::make_shared<const std::vector<std::uint32_t>>(pieces->begin(), pieces->end()) : nullptr;
}

std::vector<double> path_widths(std::span<const std::uint8_t> bytes) {
  const auto* widths = flatbuffers::GetRoot<S::PathVerbs>(bytes.data())->widths();
  return widths ? std::vector<double>(widths->begin(), widths->end()) : std::vector<double>{};
}

std::vector<double> path_widths_to(std::span<const std::uint8_t> bytes) {
  const auto* widths = flatbuffers::GetRoot<S::PathVerbs>(bytes.data())->widths_to();
  return widths ? std::vector<double>(widths->begin(), widths->end()) : std::vector<double>{};
}

double LinearMatrix::widest() const { return std::max(eval::widest(widths), eval::widest(widths_to)); }

std::string linear_path_refusal(const S::LinearPath& path, const S::OutlineBake* bake, std::uint32_t count,
                                const std::function<std::span<const std::uint8_t>(std::uint32_t)>& resource) {
  if (const auto* captured = path.captured()) {
    if (path.verbs() || !path.terms() || path.terms()->size() != 1 || path.terms()->Get(0)->data())
      return "its captured outline states verbs or a matrix, which the build makes, or not one term";
    const std::size_t columns = captured->turned() ? 8 : 4;
    if (const std::size_t outputs = outputs_of(path.terms()->Get(0)->values()); outputs != 2 * columns)
      return "its captured outline has " + std::to_string(outputs) + " values, not two for each of its " +
             std::to_string(columns) + " columns";
    if (!bake) return {};
  }
  const S::ResourceRef* ref = bake ? bake->verbs() : path.verbs();
  if (ref == nullptr || ref->index() >= count) return "its verbs resource is missing or out of range";
  std::size_t points = 0;
  if (auto why = path_verbs_problem(resource(ref->index()), points); !why.empty()) return "its LinearPath " + why;
  if (!bake && !path_widths_to(resource(ref->index())).empty()) return "its LinearPath has widths to go to, and is no captured outline";
  if (points && !(path.terms() && path.terms()->size())) return "its LinearPath has " + std::to_string(points) + " points and no term to give them";
  const std::string why = terms_problem(path.terms(), bake, points, "the path has " + std::to_string(points) + " points", count, resource);
  return why.empty() ? why : "its LinearPath" + why;
}

LinearPathPrep prepare_linear_path(const S::LinearPath& path, const S::OutlineBake* bake,
                                   const std::function<std::span<const std::uint8_t>(std::uint32_t)>& resource) {
  LinearPathPrep out;
  const bool made = bake || !path.captured();
  if (made) {
    const auto verbs = resource((bake ? bake->verbs() : path.verbs())->index());
    out.verbs = path_verbs(verbs);
    out.pieces = path_pieces(verbs);
    out.widths = path_widths(verbs);
    out.widths_to = path_widths_to(verbs);
  }
  prepare_terms(path.terms(), bake, made, resource, out);
  return out;
}

std::string rest_mesh_refusal(const S::RestMesh& mesh, std::uint32_t count, const Resource& resource) {
  const S::ResourceRef* ref = mesh.mesh();
  if (ref == nullptr || ref->index() >= count) return "its mesh is missing or out of range";
  const auto bytes = resource(ref->index());
  flatbuffers::Verifier verifier(bytes.data(), bytes.size());
  if (!verifier.VerifyBuffer<S::RestPlaces>(nullptr)) return "its mesh is not a RestPlaces buffer";
  const S::RestPlaces& net = *flatbuffers::GetRoot<S::RestPlaces>(bytes.data());
  const std::size_t numbers = net.places() ? net.places()->size() : 0, corners = numbers / 2, named = net.triangles() ? net.triangles()->size() : 0;
  if (numbers % 2 != 0) return "its mesh has " + std::to_string(numbers) + " numbers of places, not two a corner";
  if (named == 0 || named % 3 != 0) return "its mesh names " + std::to_string(named) + " corners of triangles; it is three each, and one at least";
  for (std::uint32_t k = 0; k < named; ++k)
    if (net.triangles()->Get(k) >= corners)
      return "its mesh's triangle " + std::to_string(k / 3) + " names corner " + std::to_string(net.triangles()->Get(k)) + "; it has " + std::to_string(corners);
  if (const std::size_t bad = not_finite(*net.places()); bad != numbers)
    return "its mesh's corner " + std::to_string(bad / 2) + " has a place that is not finite";
  if (!mesh.terms() || mesh.terms()->size() == 0) return "it has no term to give its corners";
  const std::string why = terms_problem(mesh.terms(), nullptr, corners, "its mesh has " + std::to_string(corners) + " corners", count, resource);
  return why.empty() ? why : "its" + why.substr(2);
}

LinearPathPrep prepare_rest_mesh(const S::RestMesh& mesh, const Resource& resource) {
  LinearPathPrep out;
  prepare_terms(mesh.terms(), nullptr, true, resource, out);
  return out;
}

std::shared_ptr<const EvaluatedPath> realize_linear_path(const LinearPathPrep& prep, double seconds,
                                                         std::span<const double> reads, const LinearMatrix* made) {
  const LinearMatrix& matrix = made ? *made : prep;
  auto out = std::make_shared<EvaluatedPath>();
  out->verbs = matrix.verbs;
  out->pieces = matrix.pieces;
  out->widths = matrix.widths;
  out->points.resize(2 * std::size_t(matrix.rows));
  std::vector<double> values(prep.values.size());
  prep.program->evaluate(Point{seconds, {}, reads}, std::span<double>(values));
  linear_sum(matrix.terms, values, matrix.rows, out->points);
  if (!matrix.widths_to.empty()) {
    const double at = std::clamp(values[4], 0.0, 1.0);  // of the third column, x of the target
    for (std::size_t k = 0; k < out->widths.size(); ++k)
      out->widths[k] = out->widths[k] + at * (matrix.widths_to[k] - out->widths[k]);
  }
  return out;
}

}  // namespace palladion::eval
