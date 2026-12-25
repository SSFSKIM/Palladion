#include "palladion/eval/lines.h"

#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "row_checks.h"

namespace palladion::eval {

namespace S = palladion::schema;

std::array<std::uint32_t, kLineValues> line_columns(const S::Lines& l) {
  return {l.place(), l.shown(), l.start(), l.end(), l.line(), l.width(), l.color(), l.light(), l.along()};
}

bool check_lines(const S::ScenePackage& pkg, const Graph& graph, ir::Diagnostics& d) {
  const S::Composition* comp = pkg.composition();
  const auto* nodes = comp ? comp->nodes() : nullptr;
  const std::uint32_t count = nodes ? nodes->size() : 0;
  if (!count) return true;
  const ir::DiagnosticCode& kInvalid = ir::code("LINES_INVALID");
  RowChecks check(*comp, graph, d);
  std::vector<S::RadiometricDomain> domain;  // through the parents
  for (std::uint32_t i = 0; i < count; ++i) {
    const S::Node& n = *nodes->Get(i);
    const bool inherits = n.domain() == S::RadiometricDomain::Inherit && n.parent() >= 0 && n.parent() < std::int32_t(i);
    domain.push_back(inherits ? domain[std::size_t(n.parent())] : n.domain());
    const S::Lines* l = n.kind_as_Lines();
    if (!l) continue;
    if (l->closed() && l->dots()) check.refuse(kInvalid, i, "is closed and has dots, which are joined to nothing");
    if (!(l->most_smear() >= 0) || !std::isfinite(l->most_smear()))
      check.refuse(kInvalid, i, "has a most_smear of " + std::to_string(l->most_smear()) + ", which is no finite number of at least 0");
    const S::Table* t = check.table_of(kInvalid, i, l->table());
    if (!t) continue;
    if (t->rows() > kMostLineRows)
      check.refuse(kInvalid, i, "is drawn for the " + std::to_string(t->rows()) + " rows of " + check.named(l->table()) + ", and at most " +
                                    std::to_string(kMostLineRows) + " can be: cut it into several");
    if (l->place() == kNone) check.refuse(kInvalid, i, "names no column of " + check.named(l->table()) + " as its place, a Place 3 wide");
    using K = S::ColumnKind;
    const auto number = [](const char* what, std::uint32_t column) { return RowChecks::Wanted{what, column, {K::Number, K::Number}, {1, 1}, "a Number 1 wide"}; };
    const RowChecks::Wanted wanted[] = {{"place", l->place(), {K::Place, K::Place}, {3, 3}, "a Place 3 wide"},
                                        {"line", l->line(), {K::Whole, K::Whole}, {1, 1}, "a Whole 1 wide"},
                                        number("width", l->width()),
                                        {"color", l->color(), {K::Color, K::Light}, {3, 4}, "a Color or a Light 3 or 4 wide"},
                                        number("light", l->light()),
                                        {"shown", l->shown(), {K::Number, K::Whole}, {1, 1}, "a Number or a Whole 1 wide"},
                                        number("start", l->start()),
                                        number("end", l->end()),
                                        number("along", l->along())};
    check.columns(kInvalid, i, l->table(), wanted);
    if (l->light() != kNone && domain[i] == S::RadiometricDomain::DisplayReferred) {
      const S::Column* x = t->columns() && l->light() < t->columns()->size() ? t->columns()->Get(l->light()) : nullptr;
      check.refuse(kInvalid, i, "takes its light from the column \"" + (x && x->name() ? x->name()->str() : "") +
                                    "\" and is DisplayReferred, a drawing that sends no light: its colours by the row are a color's");
    }
    std::vector<std::pair<std::uint32_t, std::uint32_t>> columns;
    for (const std::uint32_t c : line_columns(*l))
      if (c != kNone) columns.push_back({l->table(), c});
    if (check.sampled(std::move(columns), {}))
      check.refuse(ir::code("NOT_DRAWN_YET"), i, "is of lines that a formula with a sampled function places or colours; work its values out in the "
                                                 "script, as a column of constants or samples");
  }
  return check.ok();
}

}  // namespace palladion::eval
