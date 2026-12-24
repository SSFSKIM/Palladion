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
                     std::span<double> out) const {
  const Impl& x = *impl_;
  const std::uint32_t used = std::min(x.params, columns.columns);
  const std::size_t each = x.whole->output_count();
  if (!x.lanes) {
    std::vector<double> row(x.params, 0.0);
    for (std::size_t i = 0; i < rows; ++i) {
      for (std::uint32_t c = 0; c < used; ++c) row[c] = entry(columns, rows, c, i);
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
  for (std::size_t from = 0; from < rows; from += W) {
    const std::size_t n = std::min(W, rows - from);
    for (std::uint32_t c = 0; c < used; ++c)
      for (std::size_t l = 0; l < W; ++l) inputs[c * W + l] = entry(columns, rows, c, from + std::min(l, n - 1));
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
  const std::size_t outputs = path.map() && path.map()->outputs() ? path.map()->outputs()->size() : 0;
  if (outputs != 2 && outputs != 3)
    return "its MappedPath's map has " + std::to_string(outputs) + " outputs, not x, y and at most a width";
  ref = path.data();
  if (ref == nullptr || ref->index() >= count) return "its MappedPath names no LinearData resource";
  if (auto why = linear_columns_problem(resource(ref->index()), points, "the path has " + std::to_string(points) + " points");
      !why.empty())
    return "its MappedPath's data " + why;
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
  return out;
}

std::shared_ptr<const EvaluatedPath> realize_mapped_path(const MappedPathPrep& prep, double seconds,
                                                         std::span<const double> reads) {
  auto out = std::make_shared<EvaluatedPath>();
  out->verbs = prep.verbs;
  out->pieces = prep.pieces;
  const std::size_t rows = prep.rows;
  out->points.resize(2 * rows);
  if (prep.map.size() == 2) {
    prep.formula->run(prep.columns, rows, seconds, reads, out->points);
    return out;
  }
  std::vector<double> all(3 * rows);
  prep.formula->run(prep.columns, rows, seconds, reads, all);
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
