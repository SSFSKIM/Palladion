#include "palladion/eval/lines.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "row_checks.h"

namespace palladion::eval {

namespace S = palladion::schema;

std::array<std::uint32_t, kLineValues> line_columns(const S::Lines& l) {
  return {l.place(), l.shown(), l.start(), l.end(), l.line(), l.width(), l.color(), l.light(), l.along(), l.ground()};
}

namespace {

/// Whether a node states a colour or light, `id`, that is over 0, or may be at some time.
bool states(const S::Composition& comp, std::uint32_t node, S::PropertyId id) {
  if (const auto* tracks = comp.tracks())
    for (const S::Track* t : *tracks)
      if (t->node() == node && t->property() == id && t->clips() && t->clips()->size()) return true;
  if (const auto* properties = comp.nodes()->Get(node)->properties())
    for (const S::Property* p : *properties)
      if (p->id() == id) {
        const S::Constant* c = p->value_as_Constant();
        return !c || !c->values() || std::any_of(c->values()->begin(), c->values()->end(), [](double v) { return !(v <= 0); });
      }
  return false;
}

/// What strands may not have, of what lines may.
void check_strands(const S::Composition& comp, std::uint32_t i, const S::Lines& l, bool drawn, RowChecks& check) {
  const ir::DiagnosticCode& kInvalid = ir::code("LINES_INVALID");
  if (l.strand() == 1) check.refuse(kInvalid, i, "has strands of 1 row each, and a strand goes from a root to a tip: 2 rows at least");
  if (l.strand() > kMostRowsOfAStrand)
    check.refuse(kInvalid, i, "has strands of " + std::to_string(l.strand()) + " rows each, and one can have " + std::to_string(kMostRowsOfAStrand) + ": cut it in several, each from where the one before it ends");
  else if (const S::Table* t = l.table() < comp.nodes()->size() ? comp.nodes()->Get(l.table())->kind_as_Table() : nullptr; t && t->rows() % l.strand())
    check.refuse(kInvalid, i, "has strands of " + std::to_string(l.strand()) + " rows each, and " + check.named(l.table()) + " has " + std::to_string(t->rows()) +
                                  " rows, which are not a whole number of them");
  const auto not_theirs = [&](bool stated, const char* what) {
    if (stated) check.refuse(kInvalid, i, std::string("is of strands, and ") + what);
  };
  not_theirs(l.dots(), "has dots, which are joined to nothing: a strand's rows are joined from its root to its tip");
  not_theirs(l.closed(), "is closed: a strand's tip is not joined to its root");
  not_theirs(!l.covers(), "does not cover: a strand hides what is behind it by its opacity");
  not_theirs(l.width_in() != S::LineWidth::Space, "takes its width in units of the frame: a strand is as thick as it is in its own space (LineWidth.Space)");
  not_theirs(l.line() != kNone, "names a column for which row is of which line: every `strand` rows that follow one another are one strand");
  not_theirs(l.light() != kNone, "names a column of how much light each row sends: a strand has no light of its own, and is lit by the scene's");
  not_theirs(drawn, "is DisplayReferred, a drawing that no light is on: strands are lit by the scene's");
  not_theirs(l.glow() != S::LineGlow::None, "glows: a strand has no light of its own to glow by");
  not_theirs(!drawn && states(comp, i, S::PropertyId::Emission), "has an emission over 0: a strand has no light of its own, and is lit by the scene's");
  if (!(std::fabs(l.scale_tilt()) < std::numbers::pi / 2))
    check.refuse(kInvalid, i, "has a scale_tilt of " + std::to_string(l.scale_tilt()) + ", which is no angle of less than a quarter turn, in radians");
  if (l.shown() != kNone || l.start() != kNone || l.end() != kNone)
    check.refuse(ir::code("NOT_DRAWN_YET"), i, "is of strands, and names a column for which rows show or for a part of each line: that is not drawn yet. Leave out the rows that don't show");
  if (l.most_smear() > 0) check.refuse(ir::code("NOT_DRAWN_YET"), i, "is of strands, and has a most_smear, a limit to how far motion draws them out: that is not drawn yet. Leave it out");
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
    const bool drawn = domain[i] == S::RadiometricDomain::DisplayReferred, strands = l->strand() != 0;
    if (strands) check_strands(*comp, i, *l, drawn, check);
    else if (l->ground() != kNone) check.refuse(kInvalid, i, "names a column as its ground, what a strand grows from, and has no strands");
    if (!strands && l->casts_shadows()) check.refuse(ir::code("NOT_DRAWN_YET"), i, "is of lines that cast shadows, which are not drawn yet: leave casts_shadows out");
    if (!strands && !drawn && states(*comp, i, S::PropertyId::BaseColor))
      check.refuse(ir::code("NOT_DRAWN_YET"), i, "is of lines with a base_color over 0, which the scene's lamps would light: that is not drawn yet. "
                                                 "Their own light is their emission");
    if (!strands && l->closed() && l->dots()) check.refuse(kInvalid, i, "is closed and has dots, which are joined to nothing");
    if (!(l->most_smear() >= 0) || !std::isfinite(l->most_smear()))
      check.refuse(kInvalid, i, "has a most_smear of " + std::to_string(l->most_smear()) + ", which is no finite number of at least 0");
    const S::Table* t = check.table_of(kInvalid, i, l->table());
    if (!t) continue;
    std::uint64_t copies = 1;
    for (std::int32_t up = n.parent(); up >= 0 && up < std::int32_t(i); up = nodes->Get(std::uint32_t(up))->parent())
      if (const S::Copies* over = nodes->Get(std::uint32_t(up))->kind_as_Copies(); over && over->table() < count)
        if (const S::Table* of = nodes->Get(over->table())->kind_as_Table()) copies = of->rows();
    if (strands && copies > 1) check.refuse(ir::code("NOT_DRAWN_YET"), i, "is of strands under Copies, which is not drawn yet: give the strands of all of them in one table");
    const std::uint32_t most = strands ? kMostStrandRows : kMostLineRows;
    if (t->rows() * copies > most)
      check.refuse(kInvalid, i, "is drawn for the " + std::to_string(t->rows()) + " rows of " + check.named(l->table()) +
                                    (copies > 1 ? ", for each of " + std::to_string(copies) + " copies," : ",") + " and at most " +
                                    std::to_string(most) + " can be, of all lines that show in a frame together");
    if (l->place() == kNone) check.refuse(kInvalid, i, "names no column of " + check.named(l->table()) + " as its place, a Place 3 wide");
    using K = S::ColumnKind;
    const auto number = [](const char* what, std::uint32_t column) { return RowChecks::Wanted{what, column, {{K::Number, 1}}, "a Number 1 wide"}; };
    const RowChecks::Wanted wanted[] = {{"place", l->place(), {{K::Place, 3}}, "a Place 3 wide"},
                                        {"line", l->line(), {{K::Whole, 1}}, "a Whole 1 wide"},
                                        number("width", l->width()),
                                        strands ? RowChecks::Wanted{"color", l->color(), {{K::Color, 3}, {K::Light, 3}}, "a Color or a Light 3 wide, as a strand has no opacity by the row"}
                                                : RowChecks::Wanted{"color", l->color(), {{K::Color, 3}, {K::Color, 4}, {K::Light, 3}, {K::Light, 4}}, "a Color or a Light 3 or 4 wide"},
                                        number("light", l->light()),
                                        {"shown", l->shown(), {{K::Number, 1}, {K::Whole, 1}}, "a Number or a Whole 1 wide"},
                                        number("start", l->start()),
                                        number("end", l->end()),
                                        number("along", l->along()),
                                        {"ground", l->ground(), {{K::Place, 3}}, "a Place 3 wide"}};
    check.columns(kInvalid, i, l->table(), wanted);
    if (!strands && l->light() != kNone && drawn) {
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
    const double line = l.strand() ? double(r / l.strand()) : number(l.line(), r, 0);
    if (!points.empty() && line != of) done();
    if (points.empty()) of = line, from = std::clamp(number(l.start(), r, start), 0.0, 1.0), to = std::clamp(number(l.end(), r, end), 0.0, 1.0);
    points.push_back(p);
    if (l.along() != kNone) along.push_back(number(l.along(), r, 0));
  }
  done();
}

}  // namespace palladion::eval
