#include "palladion/eval/scales.h"

#include <algorithm>
#include <bit>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <utility>

#include "palladion/eval/properties.h"
#include "palladion/ir/diagnostics.h"

namespace palladion::eval {

namespace {
namespace S = palladion::schema;
using P = S::PropertyId;

constexpr double kNaN = Interval::kNaN;

/// What a node states of a property, where it is constants, else the property's base; nothing where it follows something.
std::optional<std::array<double, 4>> stated(const S::Node& n, P id) {
  const PropertyInfo& info = *property_info(id);
  std::array<double, 4> v = info.unset;
  if (n.properties())
    for (const S::Property* p : *n.properties()) {
      if (p->id() != id) continue;
      const S::Constant* c = p->value_as_Constant();
      if (!c || !c->values() || c->values()->size() != info.components) return std::nullopt;
      std::copy(c->values()->begin(), c->values()->end(), v.begin());
    }
  return v;
}
double unit(double v) { return std::clamp(v, 0.0, 1.0); }
std::array<double, 3> colour_of(const std::array<double, 4>& v) { return {unit(v[0]), unit(v[1]), unit(v[2])}; }

/// The GradientStops of a list, in order.
std::vector<std::uint32_t> stops_under(const S::Composition& comp, std::uint32_t list) {
  std::vector<std::uint32_t> out;
  for (std::uint32_t i = list + 1; i < comp.nodes()->size(); ++i)  // parents precede children
    if (comp.nodes()->Get(i)->parent() == std::int32_t(list)) out.push_back(i);
  return out;
}
}  // namespace

ColourScale::ColourScale(std::vector<Stop> stops, S::Interpolation interpolation, S::ScaleSpacing spacing, std::optional<std::array<double, 3>> none)
    : stops_(std::move(stops)), interpolation_(interpolation), spacing_(spacing), none_(none) {
  const auto in_space = [&](const Stop& s) {
    return StopColours::into(std::array<double, 4>{s.colour[0], s.colour[1], s.colour[2], 1}, interpolation_, false);
  };
  for (std::size_t i = 0; i < stops_.size(); ++i)
    between_.push_back({interpolation_, false, in_space(stops_[i]), in_space(stops_[std::min(i + 1, stops_.size() - 1)])});
  std::vector<std::uint8_t> bytes;
  const auto put = [&](const auto& v) {
    const auto* b = reinterpret_cast<const std::uint8_t*>(&v);
    bytes.insert(bytes.end(), b, b + sizeof v);
  };
  put(std::uint32_t(interpolation_)), put(std::uint32_t(spacing_)), put(std::uint32_t(none_.has_value()));
  if (none_) put(*none_);
  for (const Stop& s : stops_) put(s.place), put(s.colour);
  key_ = ir::blake3(bytes);
}

std::shared_ptr<const ColourScale> ColourScale::of(const S::Composition& comp, std::uint32_t node) {
  const S::Node& n = *comp.nodes()->Get(node);
  const S::ColorScale* c = n.kind_as_ColorScale();
  if (!c || c->stops() >= comp.nodes()->size()) return nullptr;
  std::vector<Stop> stops;
  for (const std::uint32_t s : stops_under(comp, c->stops())) {
    const S::Node& stop = *comp.nodes()->Get(s);
    const auto place = stated(stop, P::StopOffset), colour = stated(stop, P::FillColor);
    if (!place || !colour) return nullptr;
    stops.push_back({std::max(unit((*place)[0]), stops.empty() ? 0.0 : stops.back().place), colour_of(*colour)});
  }
  const auto none = stated(n, P::FillColor), shown = stated(n, P::Opacity);
  if (stops.empty() || !none || !shown) return nullptr;
  return std::make_shared<const ColourScale>(std::move(stops), c->interpolation(), c->spacing(),
                                             (*shown)[0] != 0 ? std::optional(colour_of(*none)) : std::nullopt);
}

bool ColourScale::spans(double low, double high) const {
  return std::fabs(low) <= kMost && std::fabs(high) <= kMost && (low == high || spacing_ != S::ScaleSpacing::Ratio || low * high > 0);
}

double ColourScale::place(double v, double low, double high) const {
  if (!(std::fabs(v) <= kMost) || !spans(low, high)) return kNaN;
  if (low == high) return 0.5;
  const double t = spacing_ == S::ScaleSpacing::Ratio ? std::log(v / low) / std::log(high / low) : (v - low) / (high - low);
  return std::isnan(t) ? kNaN : unit(t);
}

float ColourScale::edge(std::size_t stop, double low, double high) const {
  const double p = stops_[stop].place;
  return float(spacing_ == S::ScaleSpacing::Ratio ? low * std::pow(high / low, p) : low + p * (high - low));
}

std::array<double, 4> ColourScale::of_none() const {
  return none_ ? std::array<double, 4>{(*none_)[0], (*none_)[1], (*none_)[2], 1} : std::array<double, 4>{kNaN, kNaN, kNaN, 0};
}

std::array<double, 4> ColourScale::at(double t, std::array<double, 4>* slope) const {
  if (slope) *slope = {};
  if (std::isnan(t)) return of_none();
  const auto past = std::upper_bound(stops_.begin(), stops_.end(), t, [](double v, const Stop& s) { return v < s.place; });
  return part(past == stops_.begin() ? 0 : std::size_t(past - stops_.begin()) - 1, t, slope);
}

std::array<double, 4> ColourScale::colour(double v, double low, double high, std::array<double, 4>* slope) const {
  const double t = place(v, low, high);
  if (std::isnan(t) || low == high) return at(t, slope);
  if (slope) *slope = {};
  const float n = float(v);
  std::size_t from = 0;
  for (std::size_t many = stops_.size(); many > 1;) {
    const std::size_t half = many / 2;
    if ((n >= edge(from + half, low, high)) != (high < low)) from += half, many -= half;
    else many = half;
  }
  return part(from, t, slope);
}

/// The colour at a place that lies at `i` or after it, and before the next stop.
std::array<double, 4> ColourScale::part(std::size_t i, double t, std::array<double, 4>* slope) const {
  const double from = stops_[i].place, width = i + 1 < stops_.size() ? stops_[i + 1].place - from : 0;
  const double s = width > 0 ? std::clamp((t - from) / width, 0.0, 1.0) : 0;
  const StopColours& c = between_[i];
  if (slope && width > 0 && t >= from) {
    std::array<double, 3> v, d;
    for (std::size_t k = 0; k < 3; ++k) d[k] = (c.b[k] - c.a[k]) / width, v[k] = c.a[k] + (c.b[k] - c.a[k]) * s;
    if (interpolation_ == S::Interpolation::OkLab) {
      std::array<double, 3> cones = StopColours::times(StopColours::kConesFrom, v), moved = StopColours::times(StopColours::kConesFrom, d);
      for (std::size_t k = 0; k < 3; ++k) moved[k] *= 3 * cones[k] * cones[k];
      v = StopColours::from_oklab(v), d = StopColours::times(StopColours::kLightFrom, moved);
    }
    for (std::size_t k = 0; k < 3; ++k) {
      if (v[k] < 0 || v[k] > 1) d[k] = 0;  // held at the end of its range
      else if (interpolation_ != S::Interpolation::Encoded) d[k] *= v[k] <= .0031308 ? 12.92 : 1.055 / 2.4 * std::pow(v[k], 1 / 2.4 - 1);
      (*slope)[k] = d[k];
    }
  }
  std::array<double, 4> out = c.at(s);
  out[3] = 1;
  return out;
}

bool check_scales(const S::ScenePackage& pkg, ir::Diagnostics& d) {
  const S::Composition* comp = pkg.composition();
  const auto* nodes = comp ? comp->nodes() : nullptr;
  if (!nodes) return true;
  const std::uint32_t count = nodes->size();
  bool ok = true;
  const auto name = [&](std::uint32_t i) {
    const S::Node& n = *nodes->Get(i);
    return (n.type_name() ? n.type_name()->str() : std::string(S::EnumNameNodeKind(n.kind_type()))) +
           (n.key() ? "[" + n.key()->str() + "]" : "") + " (node " + std::to_string(i) + ")";
  };
  const auto refuse = [&](std::uint32_t i, const std::string& what) {
    ir::Diagnostic& x = d.add(ir::code("SCALE_INVALID"), what);
    x.node_id = nodes->Get(i)->id();
    if (const auto* p = nodes->Get(i)->provenance()) {
      if (p->file()) x.file = p->file()->str();
      x.line = p->line();
    }
    ok = false;
  };
  std::set<std::pair<std::uint32_t, P>> moved;
  if (comp->tracks())
    for (const S::Track* t : *comp->tracks())
      if (t->clips() && t->clips()->size()) moved.insert({t->node(), t->property()});
  const auto stands = [&](std::uint32_t i, P id) { return !moved.count({i, id}) && stated(*nodes->Get(i), id); };
  for (std::uint32_t i = 0; i < count; ++i) {
    const S::ColorScale* c = nodes->Get(i)->kind_as_ColorScale();
    if (!c) continue;
    if (c->interpolation() > S::Interpolation::MAX || c->spacing() > S::ScaleSpacing::MAX) refuse(i, name(i) + " names no way to mix or no spacing");
    if (!stands(i, P::FillColor) || !stands(i, P::Opacity)) {
      refuse(i, name(i) + "'s colour of what has no value stands still, as the colours of a ColorScale do; its range can be animated");
    } else {
      const double shown = (*stated(*nodes->Get(i), P::Opacity))[0];
      if (shown != 0 && shown != 1) refuse(i, name(i) + "'s colour of what has no value is there or not: an Opacity of 1 or of 0");
    }
    if (c->stops() >= count || nodes->Get(c->stops())->kind_type() != S::NodeKind::StopList) {
      if (c->stops() >= count) refuse(i, name(i) + " has no StopList");
      continue;  // check_paints says of what else it is
    }
    const std::vector<std::uint32_t> stops = stops_under(*comp, c->stops());
    if (stops.empty()) refuse(i, name(i) + " has no colours");
    for (const std::uint32_t s : stops) {
      if (stands(s, P::StopOffset) && stands(s, P::FillColor) && stands(s, P::Opacity)) {
        if ((*stated(*nodes->Get(s), P::Opacity))[0] == 1) continue;
        refuse(s, name(s) + " is a colour of the scale " + name(i) + " and is not opaque; a scale's colours are");
      } else {
        const bool own = nodes->Get(c->stops())->parent() == std::int32_t(i);
        refuse(s, "the colours of the scale " + name(i) + " stand still; its range can be animated" +
                      (own ? "" : std::string(". Its list of colours is one that something else paints with and moves: give the scale a list of its own")));
      }
      break;
    }
  }
  return ok;
}

// ------------------------------------------------------------------ in operations that read nothing

namespace {

/// Writes operations after those that are there, a constant once.
struct Pen {
  Graph& out;
  std::vector<std::uint32_t>* ahead;
  std::map<std::uint64_t, std::uint32_t> constants{};

  std::uint32_t put(ExprNode n) {
    out.nodes.push_back(std::move(n));
    return std::uint32_t(out.nodes.size() - 1);
  }
  std::uint32_t constant(double v) {
    const auto [at, first] = constants.try_emplace(std::bit_cast<std::uint64_t>(v), 0);
    if (first) at->second = put({.op = ExprOp::Const, .value = v});
    return at->second;
  }
  std::uint32_t op(ExprOp op, std::uint32_t a, std::uint32_t b = kNone, std::uint32_t c = kNone) {
    return put({.op = op, .type = op_row(op).result == Operand::Bool ? ExprType::Bool : ExprType::F64, .a = a, .b = b, .c = c});
  }
  std::uint32_t sum(std::span<const std::uint32_t> of, const double (&by)[3]) {
    std::uint32_t r = kNone;
    for (std::size_t k = 0; k < 3; ++k) {
      const std::uint32_t x = by[k] == 1 ? of[k] : op(ExprOp::Mul, of[k], constant(by[k]));
      r = r == kNone ? x : op(ExprOp::Add, r, x);
    }
    return r;
  }

  std::array<std::uint32_t, 4> colour(const ColourScale& scale, std::uint32_t v, std::uint32_t low, std::uint32_t high) {
    using Op = ExprOp;
    std::uint32_t q = scale.spacing() == S::ScaleSpacing::Ratio
                          ? op(Op::Div, op(Op::Log, op(Op::Div, v, low)), op(Op::Log, op(Op::Div, high, low)))
                          : op(Op::Div, op(Op::Sub, v, low), op(Op::Sub, high, low));
    const bool still = out.nodes[low].op == Op::Const && out.nodes[high].op == Op::Const;  // the range is numbers
    const double from = out.nodes[low].value, to = out.nodes[high].value;
    const std::uint32_t flat = op(Op::Eq, low, high);
    q = op(Op::Select, op(Op::And, flat, op(Op::Eq, v, v)), constant(0.5), q);
    const auto size = [&](std::uint32_t x) { return op(Op::Max, x, op(Op::Neg, x)); };
    std::uint32_t most = constant(!still || scale.spans(from, to) ? ColourScale::kMost : -1);  // the largest number that has a colour
    if (!still) {
      std::uint32_t spans = op(Op::Le, op(Op::Max, size(low), size(high)), most);
      if (scale.spacing() == S::ScaleSpacing::Ratio) spans = op(Op::And, spans, op(Op::Or, flat, op(Op::Lt, constant(0), op(Op::Mul, low, high))));
      most = op(Op::Select, spans, most, constant(-1));
      if (ahead) ahead->push_back(most);
    }
    const std::uint32_t known = op(Op::And, op(Op::Eq, q, q), op(Op::Le, size(v), most));
    const std::uint32_t t = op(Op::Min, op(Op::Max, q, constant(0)), constant(1));
    // The part of the scale it falls in: where that begins, the colour there and how it goes on.
    struct Part {
      std::size_t stop;
      std::array<double, 7> has;
    };
    std::vector<Part> parts;
    const auto& stops = scale.stops();
    bool edges = false;  // where two colours meet, the number itself says on which side it is; elsewhere its place does as well
    for (std::size_t i = 1; i < stops.size(); ++i) edges |= stops[i].place == stops[i - 1].place;
    for (std::size_t i = 0; i < stops.size(); ++i) {
      const auto in_space = [&](std::size_t k) {
        const auto& c = stops[k].colour;
        return StopColours::into(std::array<double, 4>{c[0], c[1], c[2], 1}, scale.interpolation(), false);
      };
      const auto a = in_space(i), b = in_space(std::min(i + 1, stops.size() - 1));
      const double width = i + 1 < stops.size() ? stops[i + 1].place - stops[i].place : 0;
      if (i == 0 && stops[0].place > 0) parts.push_back({0, {0, a[0], a[1], a[2], 0, 0, 0}});
      if (i > 0 && i + 1 < stops.size() && width == 0) continue;  // none of its own at a hard edge; the first has what lies before it
      Part p{i, {stops[i].place, a[0], a[1], a[2], 0, 0, 0}};
      for (std::size_t k = 0; k < 3 && width > 0; ++k) p.has[4 + k] = (b[k] - a[k]) / width;
      parts.push_back(p);
    }
    std::vector<std::uint32_t> after(parts.size(), kNone);
    if (!edges || parts.size() < 2) {
      for (std::size_t i = 1; i < parts.size(); ++i) after[i] = op(Op::Le, constant(stops[parts[i].stop].place), t);
    } else if (still) {
      for (std::size_t i = 1; i < parts.size(); ++i) {
        const std::uint32_t up = op(Op::Le, constant(scale.edge(parts[i].stop, from, to)), v);
        after[i] = from == to ? op(Op::Le, constant(stops[parts[i].stop].place), t) : to < from ? op(Op::Not, up) : up;
      }
    } else {
      const std::uint32_t width = op(Op::Sub, high, low), falls = op(Op::Lt, width, constant(0));
      const std::uint32_t by = scale.spacing() == S::ScaleSpacing::Ratio ? op(Op::Div, high, low) : kNone;
      const std::uint32_t way = op(Op::Select, falls, constant(-1), constant(1)), turned = op(Op::Lt, way, constant(0));
      if (ahead) ahead->push_back(way);
      for (std::size_t i = 1; i < parts.size(); ++i) {
        const double place = stops[parts[i].stop].place;
        const std::uint32_t at = by == kNone ? op(Op::Add, low, op(Op::Mul, constant(place), width)) : op(Op::Mul, low, op(Op::Pow, by, constant(place)));
        const std::uint32_t e = op(Op::Select, flat, constant((place <= .5 ? -2 : 2) * ColourScale::kMost), at);  // of no width, its middle
        if (ahead) ahead->push_back(e);
        const std::uint32_t up = op(Op::Le, e, v);
        after[i] = put({.op = Op::Select, .type = ExprType::Bool, .a = turned, .b = op(Op::Not, up), .c = up});
      }
    }
    const auto chosen = [&](auto&& self, std::size_t what, std::size_t first, std::size_t end) -> std::uint32_t {
      if (end - first == 1) return constant(parts[first].has[what]);
      const std::size_t mid = (first + end) / 2;
      const std::uint32_t below = self(self, what, first, mid), above = self(self, what, mid, end);
      return below == above ? below : op(Op::Select, after[mid], above, below);
    };
    const auto of = [&](std::size_t what) { return chosen(chosen, what, 0, parts.size()); };
    const std::uint32_t along = edges ? op(Op::Max, op(Op::Sub, t, of(0)), constant(0)) : op(Op::Sub, t, of(0));
    std::array<std::uint32_t, 3> c;
    for (std::size_t k = 0; k < 3; ++k) c[k] = op(Op::Add, of(1 + k), op(Op::Mul, along, of(4 + k)));
    if (scale.interpolation() == S::Interpolation::OkLab) {
      std::array<std::uint32_t, 3> cones;
      for (std::size_t k = 0; k < 3; ++k) {
        const std::uint32_t x = sum(c, StopColours::kConesFrom[k]);
        cones[k] = op(Op::Mul, op(Op::Mul, x, x), x);
      }
      for (std::size_t k = 0; k < 3; ++k) c[k] = sum(cones, StopColours::kLightFrom[k]);
    }
    std::array<std::uint32_t, 4> made;
    const auto& none = scale.none();
    const std::uint32_t nothing = none ? kNone : op(Op::Div, constant(0), constant(0));  // no number, even of one that is too large
    for (std::size_t k = 0; k < 3; ++k) {
      std::uint32_t x = op(Op::Min, op(Op::Max, c[k], constant(0)), constant(1));
      if (scale.interpolation() != S::Interpolation::Encoded)
        x = op(Op::Select, op(Op::Le, x, constant(.0031308)), op(Op::Mul, x, constant(12.92)),
               op(Op::Sub, op(Op::Mul, op(Op::Pow, x, constant(1 / 2.4)), constant(1.055)), constant(.055)));
      made[k] = op(Op::Select, known, x, none ? constant((*none)[k]) : nothing);
    }
    made[3] = none ? constant(1) : op(Op::Select, known, constant(1), constant(0));
    return made;
  }
};

}  // namespace

Graph without_scales(const Graph& graph, std::span<std::uint32_t> outputs, std::vector<std::uint32_t>* ahead) {
  if (std::none_of(graph.nodes.begin(), graph.nodes.end(), [](const ExprNode& n) { return n.op == ExprOp::ScaleColor; })) return graph;
  Graph out;
  out.tables = graph.tables, out.fields = graph.fields, out.contents = graph.contents;
  Pen pen{out, ahead};
  std::vector<std::uint32_t> at(graph.nodes.size());
  std::vector<char> alone(graph.nodes.size());  // whether the moment decides it, and no row or place
  std::map<std::tuple<const ColourScale*, std::uint32_t, std::uint32_t, std::uint32_t>, std::array<std::uint32_t, 4>> written;
  for (std::uint32_t i = 0; i < graph.nodes.size(); ++i) {
    ExprNode n = graph.nodes[i];
    const ExprNode::Operands of_it = n.operands();
    alone[i] = n.op == ExprOp::Const || n.op == ExprOp::Time || n.op == ExprOp::Read ||
               (n.args.empty() && of_it.size() && n.op != ExprOp::Column && n.op != ExprOp::Sampled && n.op != ExprOp::Field && n.op != ExprOp::ScaleColor &&
                std::all_of(of_it.begin(), of_it.end(), [&](std::uint32_t o) { return alone[o] != 0; }));
    for (std::uint32_t* o : {&n.a, &n.b, &n.c})
      if (*o != kNone) *o = at[*o];
    for (std::uint32_t& o : n.args) o = at[o];
    if (n.op != ExprOp::ScaleColor) {
      at[i] = pen.put(std::move(n));
      continue;
    }
    const ScaleReading& of = *graph.scales.at(n.index);  // the caller's programs of it are compiled
    const auto [found, first] = written.try_emplace({of.scale.get(), n.a, n.b, n.c});
    if (first) {
      pen.ahead = alone[graph.nodes[i].b] && alone[graph.nodes[i].c] ? ahead : nullptr;
      found->second = pen.colour(*of.scale, n.a, n.b, n.c);
    }
    at[i] = found->second[of.component];
  }
  for (std::uint32_t& o : outputs) o = at[o];
  return out;
}

}  // namespace palladion::eval
