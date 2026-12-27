#include "palladion/eval/mapped_path.h"

#include <algorithm>
#include <cmath>

#include "formula_program.h"

namespace palladion::eval {

namespace S = palladion::schema;

namespace {

/// The leaves of a formula's `line` (Program::Split): its Params, then what the instant worked out.
struct RowLeaves : FormulaProgram::Resolver {
  std::uint32_t params;
  explicit RowLeaves(std::uint32_t n) : params(n) {}
  FormulaProgram::Leaf input(std::uint32_t i) { return {FormulaProgram::Leaf::Kind::Input, i, 0, nullptr, 0}; }
  FormulaProgram::Leaf time() override { return {FormulaProgram::Leaf::Kind::Constant, 0, 0, nullptr, 0}; }  // in none
  FormulaProgram::Leaf read(std::uint32_t index) override { return input(params + index); }
  FormulaProgram::Leaf param(std::uint32_t index) override { return input(index); }
};

double entry(const LinearColumns& c, std::size_t rows, std::uint32_t column, std::size_t row) {
  const std::size_t at = column * rows + row;
  return c.wide ? c.wide[at] : double(c.narrow[at]);
}

}  // namespace

struct RowFormula::Impl {
  std::shared_ptr<const Program> whole;
  Program::Split parts;
  std::uint32_t params;
  bool lanes = false;  // else too long to be written out: row by row
  FormulaProgram line;
  std::uint32_t largest_graph_index = 0;
};

RowFormula::RowFormula(std::shared_ptr<const Program> program) {
  auto x = std::make_unique<Impl>(Impl{program, program->split(), program->param_count(), false, {}, 0});
  RowLeaves leaves(x->params);
  FormulaProgram::Writer writer(program->graph_nodes());
  if (writer.add(x->parts.line, leaves)) {
    x->line = writer.make(x->params + x->parts.instant.output_count());
    x->lanes = true;
  }
  impl_ = std::move(x);
}

RowFormula::~RowFormula() = default;

void RowFormula::run(const LinearColumns& columns, std::size_t rows, double seconds, std::span<const double> reads,
                     std::span<double> out, const std::vector<std::uint32_t>* which) const {
  const std::size_t count = which ? which->size() : rows;
  const auto row_of = [&](std::size_t i) { return which ? std::size_t((*which)[i]) : i; };
  const Impl& x = *impl_;
  const std::uint32_t used = std::min(x.params, columns.columns);
  const std::size_t each = x.whole->output_count();
  if (!x.lanes) {
    std::vector<double> row(x.params, 0.0);
    for (std::size_t i = 0; i < count; ++i) {
      for (std::uint32_t c = 0; c < used; ++c) row[c] = entry(columns, rows, c, row_of(i));
      x.whole->evaluate(Point{seconds, row, reads}, out.subspan(i * each, each));
    }
    return;
  }
  constexpr std::size_t W = lanes::kLanes;
  const std::size_t held = x.parts.instant.output_count();
  std::vector<double> instant(held);
  x.parts.instant.evaluate(Point{seconds, {}, reads}, instant);
  std::vector<double> inputs((x.params + held) * W, 0.0);
  for (std::size_t j = 0; j < held; ++j) std::fill_n(inputs.begin() + std::ptrdiff_t((x.params + j) * W), W, instant[j]);
  alignas(64) double block[3 * W];
  Rows scratch;
  std::vector<double> wider(each > 3 ? each * W : 0);
  double* const to = each > 3 ? wider.data() : block;
  for (std::size_t from = 0; from < count; from += W) {
    const std::size_t n = std::min(W, count - from);
    std::size_t at[W];
    for (std::size_t l = 0; l < W; ++l) at[l] = row_of(from + std::min(l, n - 1));
    for (std::uint32_t c = 0; c < used; ++c)
      for (std::size_t l = 0; l < W; ++l) inputs[c * W + l] = entry(columns, rows, c, at[l]);
    x.line.run(true, inputs.data(), x.params + held, scratch, [&](std::size_t) { return FormulaProgram::Out{to, nullptr, nullptr}; });
    for (std::size_t l = 0; l < n; ++l)
      for (std::size_t k = 0; k < each; ++k) out[(from + l) * each + k] = to[k * W + l];
  }
}

std::string mapped_path_refusal(const S::MappedPath& path, std::uint32_t count,
                                const std::function<std::span<const std::uint8_t>(std::uint32_t)>& resource) {
  const S::ResourceRef* ref = path.verbs();
  if (ref == nullptr || ref->index() >= count) return "its verbs resource is missing or out of range";
  std::size_t points = 0;
  if (auto why = path_verbs_problem(resource(ref->index()), points); !why.empty()) return "its MappedPath " + why;
  if (!path_widths(resource(ref->index())).empty()) return "its MappedPath's verbs bring widths, which its map gives";
  const std::size_t outputs = path.map() && path.map()->outputs() ? path.map()->outputs()->size() : 0;
  if (outputs != 2 && outputs != 3)
    return "its MappedPath's map has " + std::to_string(outputs) + " outputs, not x, y and at most a width";
  if (const S::ExprRef* keep = path.keep()) {
    if (!keep->outputs() || keep->outputs()->size() != 1) return "its MappedPath's keep has not one output";
    const auto verbs = resource(path.verbs()->index());
    if (path_pieces(verbs)) return "its MappedPath keeps rows of curves that were cut into pieces";
    for (const std::uint8_t v : path_verbs(verbs))
      if (S::PathVerb(v) != S::PathVerb::MoveTo && S::PathVerb(v) != S::PathVerb::LineTo && S::PathVerb(v) != S::PathVerb::Close)
        return "its MappedPath keeps rows of a path that has more than lines";
  }
  ref = path.data();
  if (ref == nullptr || ref->index() >= count) return "its MappedPath names no LinearData resource";
  if (auto why = linear_columns_problem(resource(ref->index()), points, "the path has " + std::to_string(points) + " points");
      !why.empty())
    return "its MappedPath's data " + why;
  if (const std::uint32_t columns = flatbuffers::GetRoot<S::LinearData>(resource(ref->index()).data())->columns(); columns > 256)
    return "its MappedPath's data has " + std::to_string(columns) + " columns, more than 256";
  return {};
}

MappedPathPrep prepare_mapped_path(const S::MappedPath& path,
                                   const std::function<std::span<const std::uint8_t>(std::uint32_t)>& resource) {
  MappedPathPrep out;
  const auto verbs = resource(path.verbs()->index());
  out.verbs = path_verbs(verbs);
  out.pieces = path_pieces(verbs);
  const S::LinearData& d = *flatbuffers::GetRoot<S::LinearData>(resource(path.data()->index()).data());
  out.rows = d.rows();
  out.columns = {d.wide() ? d.wide()->data() : nullptr, d.narrow() ? d.narrow()->data() : nullptr, d.columns()};
  out.map.assign(path.map()->outputs()->begin(), path.map()->outputs()->end());
  if (path.keep()) out.keep.assign(path.keep()->outputs()->begin(), path.keep()->outputs()->end());
  return out;
}

namespace {

/// The rows that are there at an instant, and the verbs of what they draw.
std::vector<std::uint32_t> rows_there(const MappedPathPrep& prep, double seconds, std::span<const double> reads,
                                      std::vector<std::uint8_t>& verbs) {
  std::vector<double> keep(prep.rows);
  prep.keep_formula->run(prep.columns, prep.rows, seconds, reads, keep);
  std::vector<std::uint32_t> out;
  std::uint32_t row = 0;
  bool begun = false;
  for (const std::uint8_t v : prep.verbs) {
    if (S::PathVerb(v) == S::PathVerb::Close) {
      if (begun) verbs.push_back(v);
      continue;
    }
    if (S::PathVerb(v) == S::PathVerb::MoveTo) begun = false;
    if (keep[row] > 0) {
      out.push_back(row);
      verbs.push_back(std::uint8_t(begun ? S::PathVerb::LineTo : S::PathVerb::MoveTo));
      begun = true;
    }
    ++row;
  }
  return out;
}

}  // namespace

std::shared_ptr<const EvaluatedPath> realize_mapped_path(const MappedPathPrep& prep, double seconds,
                                                         std::span<const double> reads) {
  auto out = std::make_shared<EvaluatedPath>();
  std::vector<std::uint32_t> there;
  const std::vector<std::uint32_t>* which = nullptr;
  if (prep.keep_formula) {
    there = rows_there(prep, seconds, reads, out->verbs);
    which = &there;
  } else {
    out->verbs = prep.verbs;
    out->pieces = prep.pieces;
  }
  const std::size_t rows = which ? there.size() : prep.rows;
  out->points.resize(2 * rows);
  if (rows == 0) return out;
  if (prep.map.size() == 2) {
    prep.formula->run(prep.columns, prep.rows, seconds, reads, out->points, which);
    return out;
  }
  std::vector<double> all(3 * rows);
  prep.formula->run(prep.columns, prep.rows, seconds, reads, all, which);
  bool plain = true;
  for (std::size_t i = 0; i < rows; ++i) {
    out->points[2 * i] = all[3 * i];
    out->points[2 * i + 1] = all[3 * i + 1];
    plain = plain && all[3 * i + 2] >= 1;
  }
  if (!plain) {
    out->widths.resize(rows);
    for (std::size_t i = 0; i < rows; ++i) {
      const double w = all[3 * i + 2];
      out->widths[i] = w > 0 ? std::min(w, 1.0) : 0;
    }
  }
  return out;
}

}  // namespace palladion::eval
