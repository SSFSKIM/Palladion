#include "palladion/eval/linear_path.h"

#include <algorithm>
#include <cmath>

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

std::string linear_data_problem(std::span<const std::uint8_t> bytes, std::size_t points, std::size_t outputs) {
  flatbuffers::Verifier verifier(bytes.data(), bytes.size());
  if (!verifier.VerifyBuffer<S::LinearData>(nullptr)) return "is not a LinearData buffer";
  const S::LinearData& d = *flatbuffers::GetRoot<S::LinearData>(bytes.data());
  if (d.wide() && d.narrow()) return "holds both wide and narrow entries";
  if (!d.wide() && !d.narrow()) return "holds no entries";
  if (d.rows() != points)
    return "has " + std::to_string(d.rows()) + " rows, and the path has " + std::to_string(points) + " points";
  if (outputs != 2 * std::size_t(d.columns()))
    return "has " + std::to_string(d.columns()) + " columns, and its values hold " + std::to_string(outputs) +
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
  const std::uint32_t terms = path.terms() ? path.terms()->size() : 0;
  if (points && !terms) return "its LinearPath has " + std::to_string(points) + " points and no term to give them";
  for (std::uint32_t k = 0; k < terms; ++k) {
    const S::LinearTerm& t = *path.terms()->Get(k);
    const std::string what = "its LinearPath's term " + std::to_string(k) + " ";
    const S::ResourceRef* data = bake ? bake->data() : t.data();
    if (data == nullptr || data->index() >= count) return what + "names no LinearData resource";
    if (auto why = linear_data_problem(resource(data->index()), points, outputs_of(t.values())); !why.empty())
      return what + why;
  }
  return {};
}

LinearPathPrep prepare_linear_path(const S::LinearPath& path, const S::OutlineBake* bake,
                                   const std::function<std::span<const std::uint8_t>(std::uint32_t)>& resource) {
  LinearPathPrep out;
  const bool made = bake || !path.captured();
  if (made) {
    const auto verbs = resource((bake ? bake->verbs() : path.verbs())->index());
    out.verbs = path_verbs(verbs);
    out.pieces = path_pieces(verbs);
  }
  if (path.terms())
    for (const S::LinearTerm* t : *path.terms()) {
      if (made) {
        const S::LinearData& d =
            *flatbuffers::GetRoot<S::LinearData>(resource((bake ? bake->data() : t->data())->index()).data());
        out.rows = d.rows();
        out.terms.push_back({d.wide() ? d.wide()->data() : nullptr, d.narrow() ? d.narrow()->data() : nullptr, d.columns()});
      }
      if (const auto* o = t->values() ? t->values()->outputs() : nullptr) out.values.insert(out.values.end(), o->begin(), o->end());
    }
  return out;
}

std::shared_ptr<const EvaluatedPath> realize_linear_path(const LinearPathPrep& prep, double seconds,
                                                         std::span<const double> reads, const LinearMatrix* made) {
  const LinearMatrix& matrix = made ? *made : prep;
  auto out = std::make_shared<EvaluatedPath>();
  out->verbs = matrix.verbs;
  out->pieces = matrix.pieces;
  out->points.resize(2 * std::size_t(matrix.rows));
  std::vector<double> values(prep.values.size());
  prep.program->evaluate(Point{seconds, {}, reads}, std::span<double>(values));
  linear_sum(matrix.terms, values, matrix.rows, out->points);
  return out;
}

}  // namespace palladion::eval
