#include "palladion/eval/lines.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "row_checks.h"

namespace palladion::eval {

namespace S = palladion::schema;

std::array<std::uint32_t, kLineValues> line_columns(const S::Lines& l) {
  return {l.place(), l.shown(), l.start(), l.end(), l.line(), l.width(), l.color(), l.light(), l.along()};
}

namespace {

/// Whether a node states a BaseColor that is over 0, or may be at some time.
bool has_base_color(const S::Composition& comp, std::uint32_t node) {
  if (const auto* tracks = comp.tracks())
    for (const S::Track* t : *tracks)
      if (t->node() == node && t->property() == S::PropertyId::BaseColor && t->clips() && t->clips()->size()) return true;
  if (const auto* properties = comp.nodes()->Get(node)->properties())
    for (const S::Property* p : *properties)
      if (p->id() == S::PropertyId::BaseColor) {
        const S::Constant* c = p->value_as_Constant();
        return !c || !c->values() || std::any_of(c->values()->begin(), c->values()->end(), [](double v) { return !(v <= 0); });
      }
  return false;
}

}  // namespace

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
    if (l->casts_shadows()) check.refuse(ir::code("NOT_DRAWN_YET"), i, "is of lines that cast shadows, which are not drawn yet: leave casts_shadows out");
    if (domain[i] != S::RadiometricDomain::DisplayReferred && has_base_color(*comp, i))
      check.refuse(ir::code("NOT_DRAWN_YET"), i, "is of lines with a base_color over 0, which the scene's lamps would light: that is not drawn yet. "
                                                 "Their own light is their emission");
    if (l->closed() && l->dots()) check.refuse(kInvalid, i, "is closed and has dots, which are joined to nothing");
    if (!(l->most_smear() >= 0) || !std::isfinite(l->most_smear()))
      check.refuse(kInvalid, i, "has a most_smear of " + std::to_string(l->most_smear()) + ", which is no finite number of at least 0");
    const S::Table* t = check.table_of(kInvalid, i, l->table());
    if (!t) continue;
    std::uint64_t copies = 1;
    for (std::int32_t up = n.parent(); up >= 0 && up < std::int32_t(i); up = nodes->Get(std::uint32_t(up))->parent())
      if (const S::Copies* over = nodes->Get(std::uint32_t(up))->kind_as_Copies(); over && over->table() < count)
        if (const S::Table* of = nodes->Get(over->table())->kind_as_Table()) copies = of->rows();
    if (t->rows() * copies > kMostLineRows)
      check.refuse(kInvalid, i, "is drawn for the " + std::to_string(t->rows()) + " rows of " + check.named(l->table()) +
                                    (copies > 1 ? ", for each of " + std::to_string(copies) + " copies," : ",") + " and at most " +
                                    std::to_string(kMostLineRows) + " can be, of all lines that show in a frame together");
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

void line_points(const S::Lines& l, const RowTables& tables, const RowTables::Instant& at, double start, double end, std::vector<double>& out) {
  out.clear();
  const std::uint32_t rows = tables.table(l.table())->rows();
  using Point = std::array<double, 3>;
  std::vector<Point> points;  // of the line that is gone through, and the share of it each stands at where the table says it
  std::vector<double> along;
  double from = 0, to = 1, of = 0;
  const auto number = [&](std::uint32_t column, std::uint32_t row, double otherwise) {
    double v = otherwise;
    if (column != kNone) tables.value(l.table(), column, row, at, std::span<double>(&v, 1));
    return v;
  };
  const auto put = [&](const Point& p) { out.insert(out.end(), p.begin(), p.end()); };
  const auto done = [&] {
    const std::size_t n = points.size();
    if (n == 0) return;
    if (l.dots() || n == 1 || (from <= 0 && to >= 1)) {
      if (to > from || l.dots()) std::ranges::for_each(points, put);
    } else if (to > from) {
      const double pieces = double(l.closed() ? n : n - 1);
      const auto share = [&](std::size_t k) { return along.empty() ? double(k) / pieces : k < n ? along[k] : 1.0; };
      const auto end_at = [&](double s) {
        const std::size_t last = l.closed() && along.empty() ? n : n - 1;
        std::size_t k = 0;
        while (k + 1 < last && share(k + 1) <= s) ++k;
        const Point &a = points[k], &b = points[(k + 1) % n];
        const double span = share(k + 1) - share(k), f = span > 0 ? std::clamp((s - share(k)) / span, 0.0, 1.0) : 0;
        put({a[0] + (b[0] - a[0]) * f, a[1] + (b[1] - a[1]) * f, a[2] + (b[2] - a[2]) * f});
      };
      end_at(from);
      for (std::size_t k = 0; k < n; ++k)
        if (share(k) > from && share(k) < to) put(points[k]);
      end_at(to);
    }
    points.clear(), along.clear();
  };
  for (std::uint32_t r = 0; r < rows; ++r) {
    Point p{};
    if (!tables.value(l.table(), l.place(), r, at, p) || number(l.shown(), r, 1) == 0) {
      done();
      continue;
    }
    const double line = number(l.line(), r, 0);
    if (!points.empty() && line != of) done();
    if (points.empty()) of = line, from = std::clamp(number(l.start(), r, start), 0.0, 1.0), to = std::clamp(number(l.end(), r, end), 0.0, 1.0);
    points.push_back(p);
    if (l.along() != kNone) along.push_back(number(l.along(), r, 0));
  }
  done();
}

}  // namespace palladion::eval
