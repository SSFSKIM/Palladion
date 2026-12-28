#include "formulas.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <stdexcept>
#include <tuple>

#include "palladion/eval/expr_program.h"
#include "palladion/eval/fields.h"
#include "palladion/eval/resources.h"
#include "palladion/eval/time.h"
#include "palladion/reference/picture.h"

namespace palladion::reference::scene {
namespace {

using Op = schema::ExprOp;
constexpr std::uint32_t kNone = eval::kNone;

/// A field of one constant column.
std::shared_ptr<const eval::GridField> constant(schema::SampledFieldT still, std::vector<double> numbers) {
  struct Held {
    flatbuffers::DetachedBuffer data, field;
    std::optional<eval::GridField> grid;
  };
  schema::ColumnDataT data;
  data.doubles = std::move(numbers);
  auto& c = *still.columns.at(0);
  c.source = schema::ColumnSource::Constant, c.maker = kNone, c.least.clear(), c.greatest.clear();
  c.data = std::make_unique<schema::ResourceRef>(0);
  flatbuffers::FlatBufferBuilder of_data, of_field;
  of_data.Finish(schema::ColumnData::Pack(of_data, &data));
  of_field.Finish(schema::SampledField::Pack(of_field, &still));
  auto held = std::make_shared<Held>(Held{of_data.Release(), of_field.Release(), {}});
  const auto bytes = [&d = held->data](std::uint32_t) { return std::span<const std::uint8_t>(d.data(), d.size()); };
  held->grid.emplace(*flatbuffers::GetRoot<schema::SampledField>(held->field.data()), eval::PackageResources{.bytes = bytes, .count = 1});
  return {held, &*held->grid};
}

/// Writes operations at the end of a graph, the same one once.
struct Pen {
  eval::Graph& graph;
  std::map<std::tuple<Op, std::uint32_t, std::uint32_t, std::uint32_t, double, std::uint32_t, std::uint32_t, std::vector<std::uint32_t>>, std::uint32_t> known{};

  std::uint32_t put(eval::ExprNode n) {
    const auto [at, fresh] = known.try_emplace({n.op, n.a, n.b, n.c, n.value, n.index, n.resource, n.args}, std::uint32_t(graph.nodes.size()));
    if (fresh) graph.nodes.push_back(std::move(n));
    return at->second;
  }
  std::uint32_t number(double v) { return put({.op = Op::Const, .value = v + 0.0}); }
  std::uint32_t op(Op what, std::uint32_t a, std::uint32_t b = kNone) { return put({.op = what, .a = a, .b = b}); }
  std::uint32_t add(std::uint32_t a, std::uint32_t b) { return op(Op::Add, a, b); }
  std::uint32_t sub(std::uint32_t a, std::uint32_t b) { return op(Op::Sub, a, b); }
  std::uint32_t mul(std::uint32_t a, std::uint32_t b) { return op(Op::Mul, a, b); }
  /// Of a and b by a comparison.
  std::uint32_t choice(Op what, std::uint32_t x, std::uint32_t y, std::uint32_t a, std::uint32_t b) {
    const std::uint32_t is = op(what, x, y);
    graph.nodes[is].type = schema::ExprType::Bool;
    return put({.op = Op::Select, .a = is, .b = a, .c = b});
  }
  /// x where it lies between the two or on one of them, with its slope there too.
  std::uint32_t held(std::uint32_t x, double low, double high) { return choice(Op::Lt, x, number(low), number(low), choice(Op::Lt, number(high), x, number(high), x)); }
  /// How many of a table's or a grid's samples lie before a time in seconds, to the nearest flick as eval's own reading of them has it.
  std::uint32_t along(std::uint32_t seconds, const eval::RowTable& rows) {
    const double step = std::round(rows.seconds() * double(eval::kFlicksPerSecond)), last = rows.samples() - 1.;
    const std::uint32_t flicks = op(Op::Floor, add(mul(seconds, number(double(eval::kFlicksPerSecond))), number(.5)));
    return op(Op::Div, held(flicks, 0, last * step), number(step));
  }
};

/// Along one axis: `cells` steps after which the numbers start again, or past whose ends they stay as they are there.
struct Along {
  std::uint32_t cells = 1;
  bool again = true;
  schema::Spread past = schema::Spread::Repeat;
  std::uint32_t count = 1;
  std::uint32_t sample(std::uint32_t i) const { return i < count ? i : past == schema::Spread::Repeat ? i - count : 2 * (count - 1) - i; }
};
Along along(const eval::GridField::Axis& a) {
  if (a.count == 1) return {};  // the same everywhere
  switch (a.past) {
    case schema::Spread::Pad: return {a.count - 1, false, a.past, a.count};
    case schema::Spread::Reflect: return {2 * (a.count - 1), true, a.past, a.count};
    case schema::Spread::Repeat: return {a.count, true, a.past, a.count};
  }
  throw std::runtime_error("numbers on a grid that goes on in a way this renderer does not know");
}

/// The integral from sample 0 to a place is a sum of what stands at whole places, the numbers and their running sums: `share` of each.
struct Term {
  bool sum;          // of the running sums, else of the numbers
  std::uint32_t at;  // which
  std::uint32_t share;
};

/// The integral between two places as such a sum.
std::vector<Term> between(Pen& p, const Along& axis, std::uint32_t from, std::uint32_t to) {
  std::vector<Term> out;
  const std::uint32_t one = p.number(1), half = p.number(.5), cells = p.number(axis.cells);
  std::array<std::uint32_t, 2> turns{};
  for (const bool end : {false, true}) {
    const std::uint32_t x = end ? to : from;
    std::uint32_t y, past = kNone;  // within the cells, and what lies beyond them, where the numbers are the end's
    if (axis.again) turns[end] = p.op(Op::Floor, p.op(Op::Div, x, cells)), y = p.sub(x, p.mul(turns[end], cells));
    else y = p.op(Op::Min, p.op(Op::Max, x, p.number(0)), cells), past = p.sub(x, y);
    const std::uint32_t k = p.op(Op::Max, p.op(Op::Min, p.op(Op::Floor, y), p.number(axis.cells - 1.)), p.number(0)), f = p.sub(y, k);
    const std::uint32_t upper = p.mul(half, p.mul(f, f));
    std::uint32_t here = p.sub(f, upper), next = upper;
    if (past != kNone) here = p.add(here, p.mul(past, p.sub(one, f))), next = p.add(next, p.mul(past, f));
    const auto signed_ = [&](std::uint32_t v) { return end ? v : p.op(Op::Neg, v); };
    out.push_back({true, k, signed_(one)}), out.push_back({false, k, signed_(here)}), out.push_back({false, p.add(k, one), signed_(next)});
  }
  if (axis.again) out.push_back({true, cells, p.sub(turns[1], turns[0])});
  return out;
}

struct Tables {
  std::shared_ptr<eval::SampledTable> table;  // four to a place, row after row, one apart: it is read at whole numbers alone
  double middle = 0;  // taken off the numbers, so that their sums stay small
};

/// Of the numbers that `at` gives: they themselves, their running sums along x, along y, and along both, four to a place.
Tables tables(const Along& x, const Along& y, const std::function<double(std::uint32_t, std::uint32_t)>& at) {
  const std::size_t across = x.cells + 1, down = y.cells + 1;
  std::vector<double> v(across * down * 4);
  const auto n = [&](std::size_t i, std::size_t j, std::size_t which) -> double& { return v[(j * across + i) * 4 + which]; };
  Tables out;
  for (std::uint32_t j = 0; j < down; ++j)
    for (std::uint32_t i = 0; i < across; ++i) out.middle += (n(i, j, 0) = at(x.sample(i), y.sample(j))) / double(across * down);
  for (std::size_t j = 0; j < down; ++j)
    for (std::size_t i = 0; i < across; ++i) {
      n(i, j, 0) -= out.middle;
      if (i) n(i, j, 1) = n(i - 1, j, 1) + (n(i - 1, j, 0) + n(i, j, 0)) / 2;
      if (j) n(i, j, 2) = n(i, j - 1, 2) + (n(i, j - 1, 0) + n(i, j, 0)) / 2, n(i, j, 3) = n(i, j - 1, 3) + (n(i, j - 1, 1) + n(i, j, 1)) / 2;
    }
  out.table = std::make_shared<eval::SampledTable>(eval::SampledTable{.domain_min = 0, .domain_max = double(across * down - 1), .dims = 4, .values = std::move(v)});
  return out;
}

struct Means {
  eval::Graph& graph;
  std::uint32_t& next;
  Pen pen{graph};
  std::map<std::tuple<const eval::GridField*, std::uint32_t, std::uint32_t, bool>, std::pair<double, std::uint32_t>> entries{};  // the middle, and the table

  /// Of a component, or of it times the alpha.
  std::uint32_t mean(const eval::FieldReading& of, std::uint32_t component, bool weighed, std::span<const std::uint32_t> place, std::uint32_t width) {
    const eval::GridField& field = *of.field;
    const std::uint32_t axes = field.axes();
    std::array<Along, 2> axis;
    for (std::uint32_t a = 0; a < axes; ++a) axis[a] = along(field.axis(a));
    const auto [entry, fresh] = entries.try_emplace({&field, of.column, component, weighed});
    if (fresh) {
      const auto numbers = field.rows().sample(of.column, 0);
      const std::size_t wide = field.width(of.column), row = field.axis(0).count;
      const Tables t = tables(axis[0], axis[1], [&](std::uint32_t i, std::uint32_t j) {
        const std::size_t first = (j * row + i) * wide;
        return double(numbers[first + component]) * (weighed ? double(numbers[first + 3]) : 1);
      });
      entry->second = {t.middle, next};
      graph.tables[next++] = t.table;
    }
    std::array<std::vector<Term>, 2> along;
    along[1] = {{false, pen.number(0), pen.number(1)}};
    std::uint32_t size = pen.number(1);
    for (std::uint32_t a = 0; a < axes; ++a) {
      const auto& own = field.axis(a);
      const std::uint32_t q = pen.op(Op::Div, pen.sub(place[a], pen.number(own.first)), pen.number(own.step));
      const std::uint32_t w = pen.op(Op::Max, pen.op(Op::Abs, pen.op(Op::Div, width, pen.number(own.step))), pen.number(1e-3));
      std::uint32_t from = pen.sub(q, pen.mul(w, pen.number(.5)));
      if (axis[a].again) {  // the same place in the first turn, so that no great sums are taken from one another
        const std::uint32_t cells = pen.number(axis[a].cells);
        from = pen.sub(from, pen.mul(pen.op(Op::Floor, pen.op(Op::Div, from, cells)), cells));
      }
      along[a] = between(pen, axis[a], from, pen.add(from, w)), size = pen.mul(size, w);
    }
    const auto total = [&](const std::vector<Term>& terms, auto&& what) {
      std::uint32_t sum = kNone;
      for (const Term& t : terms) {
        const std::uint32_t part = pen.mul(t.share, what(t));
        sum = sum == kNone ? part : pen.add(sum, part);
      }
      return sum;
    };
    const std::uint32_t across = pen.number(axis[0].cells + 1.);
    const std::uint32_t sum = total(along[1], [&](const Term& y) {
      const std::uint32_t row = pen.mul(y.at, across);
      return total(along[0], [&](const Term& x) {
        return pen.put({.op = Op::Sampled, .a = pen.add(row, x.at), .index = (x.sum ? 1u : 0u) + (y.sum ? 2u : 0u), .resource = entry->second.second});
      });
    });
    return pen.add(pen.op(Op::Div, sum, size), pen.number(entry->second.first));
  }

  std::uint32_t of(const eval::FieldReading& reading, std::span<const std::uint32_t> place, std::uint32_t width) {
    const eval::GridField& field = *reading.field;
    const auto kind = field.kind(reading.column);
    if (field.axes() > 2 || place.size() != field.axes()) throw std::runtime_error("a mean over a width of numbers that are not on one or two axes");
    if (kind == schema::ColumnKind::Whole) throw Refused("a formula that asks the mean over a width of whole numbers that a shader makes");
    if (kind != schema::ColumnKind::Light || field.width(reading.column) != 4 || reading.component == 3) return mean(reading, reading.component, false, place, width);
    // Of nothing at all, up to what the sums round by, it is 0.
    const std::uint32_t alpha = mean(reading, 3, false, place, width), none = pen.op(Op::Le, alpha, pen.number(1e-9));
    graph.nodes[none].type = schema::ExprType::Bool;
    return pen.put({.op = Op::Select, .a = none, .b = pen.number(0), .c = pen.op(Op::Div, mean(reading, reading.component, true, place, width), pen.put({.op = Op::Select, .a = none, .b = pen.number(1), .c = alpha}))});
  }
};

/// Of each axis of a field, how many places of it a turn has: an axis that runs back at its ends is one that starts again after there and back.
std::array<std::size_t, 3> turns(const eval::GridField& field) {
  std::array<std::size_t, 3> count{1, 1, 1};
  for (std::uint32_t a = 0; a < field.axes(); ++a) {
    const auto& own = field.axis(a);
    count[a] = own.past == schema::Spread::Reflect && own.count > 1 ? 2 * (own.count - 1) : own.count;
  }
  return count;
}

/// A field on the places of `field`, those of `turns`, with `wide` numbers at each, four to a column: what `make` makes of a column's sample
/// k, the first axis' places the fastest. It is mixed over time as `column` is, along its rate too, but that no flow carries it.
std::shared_ptr<const eval::GridField> made_of(const eval::GridField& field, std::uint32_t column, std::uint32_t wide, const std::function<std::vector<double>(std::uint32_t of, std::uint32_t k)>& make) {
  const std::uint32_t axes = field.axes(), rate = field.rate(column);
  const eval::RowTable& rows = field.rows();
  const auto count = turns(field);
  const std::size_t samples = rows.sampled(column) ? rows.samples() : 1;
  if (count[0] * count[1] * count[2] * samples * wide > std::size_t(1) << 27) throw Refused("a surface lit by the slopes of samples on a grid of more than 134 million numbers");
  struct Held {
    std::vector<flatbuffers::DetachedBuffer> data;
    flatbuffers::DetachedBuffer field;
    std::optional<eval::GridField> grid;
  };
  auto held = std::make_shared<Held>();
  const auto keep = [&](std::vector<double> numbers) {
    schema::ColumnDataT data;
    data.doubles = std::move(numbers);
    flatbuffers::FlatBufferBuilder b;
    b.Finish(schema::ColumnData::Pack(b, &data));
    held->data.push_back(b.Release());
    return std::uint32_t(held->data.size() - 1);
  };
  schema::SampledFieldT f;
  for (std::uint32_t a = 0; a < axes; ++a) {
    auto& to = *f.axes.emplace_back(std::make_unique<schema::FieldAxisT>());
    to.count = std::uint32_t(count[a]), to.past = field.axis(a).past == schema::Spread::Pad ? schema::Spread::Pad : schema::Spread::Repeat, to.first = field.axis(a).first, to.step = field.axis(a).step;
  }
  const std::uint32_t columns = (wide + 3) / 4;
  const bool sampled = rows.sampled(column);
  const auto parts = [&](std::uint32_t of, std::uint32_t k, std::vector<schema::ResourceRef>& to) {
    const std::vector<double> all = make(of, k);
    for (std::uint32_t c = 0; c < columns; ++c) {
      std::vector<double> own;
      for (std::size_t p = 0; p < all.size(); p += wide)
        for (std::uint32_t j = 4 * c; j < std::min(4 * c + 4, wide); ++j) own.push_back(all[p + j]);
      to.push_back(schema::ResourceRef(keep(std::move(own))));
    }
  };
  for (std::uint32_t c = 0; c < columns * (sampled && rate != kNone ? 2 : 1); ++c) {
    auto& to = *f.columns.emplace_back(std::make_unique<schema::ColumnT>());
    to.name = "made" + std::to_string(c), to.kind = schema::ColumnKind::Number, to.width = std::uint8_t(std::min(wide - 4 * (c % columns), 4u));
    to.source = sampled ? schema::ColumnSource::Sampled : schema::ColumnSource::Constant;
    if (sampled && rate != kNone && c < columns) to.rate = columns + c;
  }
  if (sampled) {
    f.sample_step = std::llround(rows.seconds() * double(eval::kFlicksPerSecond));
    for (std::uint32_t k = 0; k < samples; ++k) {
      auto& s = *f.samples.emplace_back(std::make_unique<schema::TableSamplesT>());
      parts(column, k, s.values);
      if (rate != kNone) parts(rate, k, s.values);
    }
  } else {
    std::vector<schema::ResourceRef> data;
    parts(column, 0, data);
    for (std::uint32_t c = 0; c < columns; ++c) f.columns[c]->data = std::make_unique<schema::ResourceRef>(data[c]);
  }
  flatbuffers::FlatBufferBuilder b;
  b.Finish(schema::SampledField::Pack(b, &f));
  held->field = b.Release();
  const auto bytes = [&d = held->data](std::uint32_t i) { return std::span<const std::uint8_t>(d[i].data(), d[i].size()); };
  held->grid.emplace(*flatbuffers::GetRoot<schema::SampledField>(held->field.data()), eval::PackageResources{.bytes = bytes, .count = std::uint32_t(held->data.size())});
  return {held, &*held->grid};
}

/// A field of the slopes that `field`'s samples have along each axis, in the axes' units: of its column `of.column` those of component
/// `component`, `weighed`: times the alpha. Its column 0 is as wide as there are axes, and is mixed as the numbers are, but that no
/// flow carries it.
std::shared_ptr<const eval::GridField> slopes_of(const eval::GridField& field, std::uint32_t column, std::uint32_t component, bool weighed) {
  const std::uint32_t axes = field.axes();
  const auto count = turns(field);
  return made_of(field, column, axes, [&](std::uint32_t of, std::uint32_t k) {
    const auto numbers = field.rows().sample(of, k);
    const std::size_t wide = field.width(of);
    std::vector<double> out(count[0] * count[1] * count[2] * axes);
    const auto at = [&](const std::array<double, 3>& i) {
      std::size_t place = 0, size = 1;
      for (std::uint32_t a = 0; a < axes; ++a) place += size * field.axis(a).within(i[a]), size *= field.axis(a).count;
      return double(numbers[place * wide + component]) * (weighed ? double(numbers[place * wide + 3]) : 1);
    };
    std::array<std::size_t, 3> i{};
    for (i[2] = 0; i[2] < count[2]; ++i[2])
      for (i[1] = 0; i[1] < count[1]; ++i[1])
        for (i[0] = 0; i[0] < count[0]; ++i[0])
          for (std::uint32_t a = 0; a < axes; ++a) {
            const auto& own = field.axis(a);
            std::array<double, 3> low{double(i[0]), double(i[1]), double(i[2])}, high = low;
            low[a] -= 1, high[a] += 1;
            if (own.past == schema::Spread::Pad) low[a] = std::max(low[a], 0.), high[a] = std::min(high[a], own.count - 1.);
            const double apart = std::max(high[a] - low[a], 1.);
            out[(i[0] + count[0] * (i[1] + count[1] * i[2])) * axes + a] = (at(high) - at(low)) / (apart * own.step);
          }
    return out;
  });
}

/// The slope of a curve at a sample, for each step, by the two steps before it and the two after it, the nearer first; one past a held end is
/// not finite (the light page, "What a grid or a table is between its samples").
double curve_slope(std::array<double, 2> before, std::array<double, 2> after) {
  const bool left = std::isfinite(before[0]), right = std::isfinite(after[0]);
  if (!left && !right) return 0;
  const auto bound = [](const std::array<double, 2>& own, double other) { return (own[1] < 0 && other > 0 && std::isfinite(own[1])) || (own[1] > 0 && other < 0 && std::isfinite(own[1])) ? std::max(std::fabs(own[0]), std::fabs(own[1])) : std::fabs(own[0]); };
  if (!left) return after[0];  // the bound of its own side never holds it
  if (!right) return before[0];
  const double most = 3 * std::min(bound(before, after[0]), bound(after, before[0]));
  return std::clamp((before[0] + after[0]) / 2, -most, most);
}

}  // namespace

std::vector<double> curve_numbers(const std::vector<double>& values, std::span<const eval::GridField::Axis> axes) {
  const std::size_t places = values.size(), many = std::size_t(1) << axes.size();
  constexpr double none = std::numeric_limits<double>::quiet_NaN();
  const auto along = [&](const std::vector<double>& of, std::size_t axis) {
    std::vector<double> out(places);
    std::size_t next = 1;
    for (std::size_t a = 0; a < axis; ++a) next *= axes[a].count;
    const auto& own = axes[axis];
    for (std::size_t p = 0; p < places; ++p) {
      const std::int64_t i = std::int64_t(p / next % own.count);
      const auto at = [&](std::int64_t k) { return own.past == schema::Spread::Pad && (k < 0 || k >= std::int64_t(own.count)) ? none : of[p + own.within(double(k)) * next - std::size_t(i) * next]; };
      out[p] = curve_slope({at(i) - at(i - 1), at(i - 1) - at(i - 2)}, {at(i + 1) - at(i), at(i + 2) - at(i + 1)});
    }
    return out;
  };
  std::vector<double> out(places * many);
  std::vector<double> orders(many);
  const std::function<void(const std::vector<double>&, std::size_t)> add = [&](const std::vector<double>& of, std::size_t set) {
    ++orders[set];
    for (std::size_t p = 0; p < places; ++p) out[p * many + set] += of[p];
    for (std::size_t a = 0; a < axes.size(); ++a)
      if (!(set >> a & 1)) add(along(of, a), set | std::size_t(1) << a);
  };
  add(values, 0);
  for (std::size_t k = 0; k < out.size(); ++k) out[k] /= orders[k % many];
  return out;
}

namespace {
/// `curve_numbers` of a component of a field's column, as a field of its own.
std::shared_ptr<const eval::GridField> curve_field(const eval::GridField& field, std::uint32_t column, std::uint32_t component) {
  std::vector<eval::GridField::Axis> axes;
  for (std::uint32_t a = 0; a < field.axes(); ++a) axes.push_back(field.axis(a));
  const auto count = turns(field);
  const std::size_t many = std::size_t(1) << axes.size();
  return made_of(field, column, std::uint32_t(many), [&](std::uint32_t of, std::uint32_t k) {
    const auto numbers = field.rows().sample(of, k);
    const std::size_t wide = field.width(of);
    std::size_t places = 1;
    for (const auto& axis : axes) places *= axis.count;
    std::vector<double> values(places);
    for (std::size_t p = 0; p < values.size(); ++p) values[p] = double(numbers[p * wide + component]);
    const std::vector<double> own = curve_numbers(values, axes);
    std::vector<double> out(count[0] * count[1] * count[2] * many);
    for (std::size_t p = 0; p < out.size() / many; ++p) {
      std::size_t place = 0, size = 1, rest = p, back = 0;  // on the way back the slopes along an axis are turned round
      for (std::size_t a = 0; a < axes.size(); ++a) {
        const std::size_t i = rest % count[a];
        rest /= count[a], back |= std::size_t(i >= axes[a].count) << a;
        place += size * axes[a].within(double(i)), size *= axes[a].count;
      }
      for (std::size_t set = 0; set < many; ++set) out[p * many + set] = own[place * many + set] * (std::popcount(set & back) % 2 ? -1 : 1);
    }
    return out;
  });
}

/// Readings of samples as formulas over their numbers at whole places.
struct Curves {
  eval::Graph& graph;
  std::vector<char>& own;
  std::uint32_t next_field, next_table;
  Pen pen{graph};
  std::map<std::tuple<const eval::GridField*, std::uint32_t, std::uint32_t>, std::uint32_t> fields{};
  std::map<std::pair<const eval::SampledTable*, bool>, std::uint32_t> tables{};  // and whether with slopes
  std::map<std::tuple<const eval::GridField*, std::uint32_t, std::uint32_t>, std::shared_ptr<const eval::GridField>> patches{};
  std::set<std::pair<const eval::GridField*, std::uint32_t>> whole{};  // the columns that miss no number

  std::uint32_t least(std::uint32_t a, std::uint32_t b) { return pen.op(Op::Min, a, b); }

  /// The curve at `q`, counted in steps from sample 0, by what `at` gives at whole places: the samples, and their slopes for each step. With
  /// `count` it is held at its two ends.
  std::uint32_t curve(std::uint32_t q, std::optional<double> count, const std::function<std::uint32_t(std::uint32_t, bool slope)>& at) {
    if (count == 1) return at(pen.number(0), false);
    if (count) q = pen.held(q, 0, *count - 1);
    std::uint32_t k = pen.op(Op::Floor, q);
    if (count) k = least(k, pen.number(*count - 2));
    const std::uint32_t one = pen.number(1), f = pen.sub(q, k), after = pen.add(k, one);
    const std::uint32_t a = at(k, false), b = at(after, false), m = at(k, true), n = at(after, true);
    // What the straight line lacks is f (1 - f) ((m - d) (1 - f) - (n - d) f).
    const std::uint32_t left = pen.sub(one, f), d = pen.sub(b, a);
    const std::uint32_t bends = pen.sub(pen.mul(pen.sub(m, d), left), pen.mul(pen.sub(n, d), f));
    return pen.add(pen.add(a, pen.mul(f, d)), pen.mul(pen.mul(f, left), bends));
  }

  /// The straight line at `q` between the two samples about it, as `curve`.
  std::uint32_t line(std::uint32_t q, std::optional<double> count, const std::function<std::uint32_t(std::uint32_t)>& at) {
    if (count == 1) return at(pen.number(0));
    if (count) q = pen.held(q, 0, *count - 1);
    std::uint32_t k = pen.op(Op::Floor, q);
    if (count) k = least(k, pen.number(*count - 2));
    const std::uint32_t a = at(k), b = at(pen.add(k, pen.number(1)));
    return pen.add(a, pen.mul(pen.sub(q, k), pen.sub(b, a)));
  }

  std::uint32_t entry(const eval::FieldReading& of, std::uint32_t column, std::uint32_t component) {
    const auto [at, fresh] = fields.try_emplace({of.field.get(), column, component}, next_field);
    if (fresh) graph.fields[next_field++] = std::make_shared<const eval::FieldReading>(eval::FieldReading{of.field, column, component});
    return at->second;
  }
  std::uint32_t plain(const eval::FieldReading& of, std::uint32_t column, std::uint32_t component, std::vector<std::uint32_t> place, std::uint32_t when) {
    place.push_back(when);
    return pen.put({.op = Op::Field, .index = entry(of, column, component), .args = std::move(place)});
  }
  /// Along the axes from the first to the last, by curves or by straight lines.
  std::uint32_t written(const eval::FieldReading& of, std::uint32_t column, std::uint32_t component, const std::vector<std::uint32_t>& place, std::uint32_t when, bool curves) {
    const eval::GridField& field = *of.field;
    if (whole.insert({&field, column}).second) {
      std::size_t many = field.width(column);
      for (std::uint32_t a = 0; a < field.axes(); ++a) many *= field.axis(a).count;
      for (std::uint32_t k = 0; k < (field.rows().sampled(column) ? field.rows().samples() : 1); ++k) {
        const auto numbers = field.rows().sample(column, k);
        for (std::size_t i = 0; i < many; ++i)
          if (!std::isfinite(double(numbers[i]))) throw Refused("a formula over numbers on a grid of which some are missing (not finite)");
      }
    }
    std::shared_ptr<const eval::GridField> read = of.field;
    if (curves) {
      const auto [at, fresh] = patches.try_emplace({&field, column, component});
      if (fresh) at->second = curve_field(field, column, component);
      read = at->second;
    }
    std::vector<std::uint32_t> at(field.axes());
    // Over the first `axes`, the others at whole places; of `slopes`, the slopes along those others.
    const std::function<std::uint32_t(std::uint32_t, std::uint32_t)> from = [&](std::uint32_t axes, std::uint32_t slopes) {
      if (!axes) {
        const std::uint32_t node = plain({read, 0, 0}, curves ? slopes / 4 : column, curves ? slopes % 4 : component, at, when);
        own.resize(graph.nodes.size()), own[node] = 1;
        return node;
      }
      const auto& axis = field.axis(axes - 1);
      const std::uint32_t first = pen.number(axis.first), step = pen.number(axis.step);
      const std::uint32_t q = pen.op(Op::Div, pen.sub(place[axes - 1], first), step);
      const auto there = [&](std::uint32_t k, bool slope) {
        at[axes - 1] = pen.add(first, pen.mul(k, step));
        return from(axes - 1, slopes | std::uint32_t(slope) << (axes - 1));
      };
      const std::optional<double> held = axis.past == schema::Spread::Pad ? std::optional<double>(axis.count) : std::nullopt;
      return curves ? curve(q, held, there) : line(q, held, [&](std::uint32_t k) { return there(k, false); });
    };
    return from(field.axes(), 0);
  }

  std::uint32_t of(const eval::FieldReading& reading, const eval::ExprNode& n, const std::function<std::optional<schema::SamplesBetween>(std::uint32_t)>& between) {
    const eval::GridField& field = *reading.field;
    const std::uint32_t axes = field.axes(), column = reading.column, component = reading.component;
    const std::vector<std::uint32_t> place(n.args.begin(), n.args.begin() + axes);
    const std::uint32_t seconds = n.args[axes];
    const auto at = [&](std::uint32_t which, std::uint32_t j, const std::vector<std::uint32_t>& where, std::uint32_t when) {
      const bool curves = between(which) == schema::SamplesBetween::Curve;
      return curves || field.kind(which) == schema::ColumnKind::Number ? written(reading, which, j, where, when, curves) : plain(reading, which, j, where, when);
    };
    const bool moves = field.moves(column) && field.rows().samples() > 1;
    const std::uint32_t rate = field.rate(column), flow = moves ? field.flow() : kNone;
    if (flow == kNone && (rate == kNone || between(rate) == between(column))) return at(column, component, place, seconds);
    // Each of the two moments beside the instant by itself.
    const double step = field.rows().seconds(), last = field.rows().samples() - 1.;
    const std::uint32_t along = pen.along(seconds, field.rows()), k = least(pen.op(Op::Floor, along), pen.number(last - 1));
    const std::uint32_t share = pen.sub(along, k), left = pen.sub(pen.number(1), share);
    std::array<std::uint32_t, 2> value{}, change{};
    for (const std::uint32_t end : {0u, 1u}) {
      const std::uint32_t when = pen.mul(pen.add(k, pen.number(end)), pen.number(step));
      std::vector<std::uint32_t> from = place;
      if (flow != kNone) {
        if (field.kind(column) != schema::ColumnKind::Number) throw Refused("a formula that reads colours which a flow carries that is a curve between its samples");
        const std::uint32_t way = pen.mul(end ? left : pen.op(Op::Neg, share), pen.number(step));
        for (std::uint32_t a = 0; a < axes; ++a) from[a] = pen.add(place[a], pen.mul(way, at(flow, a, place, when)));
      } else change[end] = at(rate, component, place, when);
      value[end] = at(column, component, from, when);
    }
    const std::uint32_t apart = pen.sub(value[1], value[0]);
    if (flow != kNone) return pen.add(value[0], pen.mul(share, apart));
    const std::uint32_t ease = pen.mul(pen.mul(share, share), pen.sub(pen.number(3), pen.mul(pen.number(2), share)));
    const std::uint32_t runs = pen.mul(pen.mul(pen.mul(share, left), pen.number(step)), pen.sub(pen.mul(left, change[0]), pen.mul(share, change[1])));
    return pen.add(pen.add(value[0], pen.mul(ease, apart)), runs);
  }

  std::uint32_t of(const eval::SampledTable& t, const eval::ExprNode& n, schema::SamplesBetween between) {
    const double last = t.count() - 1.;
    // Its numbers at whole places; of a curve each component's slope after it.
    const bool curves = between == schema::SamplesBetween::Curve;
    const auto [entry, fresh] = tables.try_emplace({&t, curves}, next_table);
    if (fresh) {
      eval::SampledTable own{.domain_min = 0, .domain_max = last, .dims = t.dims, .values = t.values};
      if (curves) {
        const std::array axis{eval::GridField::Axis{std::uint32_t(t.count()), schema::Spread::Pad, 0, 1}};
        own.dims = 2 * t.dims, own.values.assign(2 * t.values.size(), 0);
        for (std::size_t c = 0; c < t.dims; ++c) {
          std::vector<double> values(t.count());
          for (std::size_t k = 0; k < values.size(); ++k) values[k] = t.values[k * t.dims + c];
          const auto numbers = curve_numbers(values, axis);
          for (std::size_t k = 0; k < values.size(); ++k) own.values[k * own.dims + 2 * c] = numbers[2 * k], own.values[k * own.dims + 2 * c + 1] = numbers[2 * k + 1];
        }
      }
      graph.tables[next_table++] = std::make_shared<eval::SampledTable>(std::move(own));
    }
    const auto at = [&](std::uint32_t k, bool slope) { return pen.put({.op = Op::Sampled, .a = k, .index = curves ? 2 * n.index + slope : n.index, .resource = entry->second}); };
    const auto sample = [&](std::uint32_t k) { return at(k, false); };
    const std::uint32_t q = pen.held(pen.mul(pen.op(Op::Div, pen.sub(n.a, pen.number(t.domain_min)), pen.number(t.domain_max - t.domain_min)), pen.number(last)), 0, last);
    if (between == schema::SamplesBetween::Nearest) return sample(least(pen.op(Op::Floor, pen.add(q, pen.number(.5))), pen.number(last)));
    return curves ? curve(q, last + 1, at) : line(q, last + 1, sample);
  }
};

}  // namespace

WrittenOut::WrittenOut(const eval::Graph& from, std::span<const std::uint32_t> wanted, const SaysBetween& says, const ReadAlike& alike) {
  using Between = schema::SamplesBetween;
  std::vector<char> reached(from.nodes.size());
  for (const std::uint32_t o : wanted) reached[o] = 1;
  for (std::size_t i = from.nodes.size(); i-- > 0;)
    if (reached[i])
      for (const std::uint32_t o : from.nodes[i].operands()) reached[o] = 1;
  const auto to_write = [&](const eval::ExprNode& n) {
    if (n.op == Op::Sampled) return says.of_table(n.resource).has_value();
    if (n.op != Op::Field) return false;
    const eval::FieldReading& reading = *from.fields.at(n.index);
    const auto of = [&](std::uint32_t column) { return column != kNone && says.of_field(n.index, column) == Between::Curve; };
    const bool is = of(reading.column) || (reading.field->moves(reading.column) && (of(reading.field->flow()) || of(reading.field->rate(reading.column))));
    const bool mean = n.args.size() > reading.field->axes() + 1;
    if (is && mean) throw Refused("a formula that asks the mean over a width of samples that are a curve");
    return is || (!mean && reading.field->kind(reading.column) == schema::ColumnKind::Number && says.of_field(n.index, reading.column) == Between::Straight);
  };
  bool any = false;
  for (std::uint32_t i = 0; i < from.nodes.size(); ++i) any |= reached[i] && to_write(from.nodes[i]);
  if (!any) return;
  graph.tables = from.tables, graph.scales = from.scales, graph.contents = from.contents, graph.fields = from.fields;
  Curves curves{graph, own, from.fields.empty() ? 0 : from.fields.rbegin()->first + 1, from.tables.empty() ? 0 : from.tables.rbegin()->first + 1};
  std::vector<std::uint32_t> to(from.nodes.size(), kNone);
  for (std::uint32_t i = 0; i < from.nodes.size(); ++i) {
    if (!reached[i]) continue;
    eval::ExprNode n = from.nodes[i];
    for (std::uint32_t* o : {&n.a, &n.b, &n.c})
      if (*o != kNone) *o = to[*o];
    for (std::uint32_t& o : n.args) o = to[o];
    const bool write = to_write(n), same = write && (n.op == Op::Sampled ? alike.tables.contains(n.resource) : alike.fields.contains(n.index));
    if (!write || same) {
      to[i] = std::uint32_t(graph.nodes.size());
      if (same) own.resize(graph.nodes.size() + 1), own[to[i]] = 1;
      graph.nodes.push_back(std::move(n));
    } else if (n.op == Op::Sampled) to[i] = curves.of(*from.tables.at(n.resource), n, *says.of_table(n.resource));
    else to[i] = curves.of(*from.fields.at(n.index), n, [&](std::uint32_t column) { return says.of_field(n.index, column); });
  }
  own.resize(graph.nodes.size());
  for (const std::uint32_t o : wanted) outputs.push_back(to[o]);
  std::string error;
  facts = eval::validate(graph, error);
  if (!error.empty()) throw std::runtime_error(error);
}

namespace {

/// Whether a reading in the graph's last node has another value than `says` gives it at one of the places, and whether another slope along
/// one of the first `ways` numbers of a place. Each place's numbers are the graph's first reads, and as many after them say which way to go.
struct Differs {
  double value = 0, slope = 0;  // the largest, as shares of the largest value and slope met
  bool values() const { return !(value <= 1e-7); }
  bool slopes() const { return !(slope <= 1e-6); }
};
Differs differs(const eval::Graph& one, const SaysBetween& says, const std::vector<std::vector<double>>& places, std::size_t ways) {
  const std::array outputs{std::uint32_t(one.nodes.size() - 1)};
  const WrittenOut written(one, outputs, says);
  if (written.outputs.empty()) return {};
  std::string error;
  const auto plain = eval::Program::compile(one, outputs, 2, error), ours = eval::Program::compile(written.graph, written.outputs, 2, error);
  if (!plain || !ours) throw std::runtime_error(error);
  double most = 0, off = 0, steepest = 0, apart = 0;
  const std::array params{0., 0.};
  for (const std::vector<double>& place : places)
    for (std::size_t way = 0; way < ways; ++way) {
      std::vector<double> reads = place;
      reads.resize(2 * place.size()), reads[place.size() + way] = 1;
      eval::Dual x, y;
      plain->evaluate({.params = params, .reads = reads}, std::span(&x, 1)), ours->evaluate({.params = params, .reads = reads}, std::span(&y, 1));
      if (!std::isfinite(x.v)) return {std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity()};
      most = std::max({most, std::fabs(x.v), std::fabs(y.v)}), off = std::max(off, std::fabs(x.v - y.v));
      steepest = std::max({steepest, std::fabs(x.d[0]), std::fabs(y.d[0])}), apart = std::max(apart, std::fabs(x.d[0] - y.d[0]));
    }
  return {most > 0 ? off / most : 0, steepest > 0 ? apart / steepest : apart};
}
/// A number of a place that goes with the first parameter where its way is asked: nodes at the end of `one`.
std::uint32_t along_a_way(eval::Graph& one, std::uint32_t number, std::uint32_t of) {
  const std::uint32_t at = std::uint32_t(one.nodes.size());
  one.nodes.push_back({.op = Op::Read, .index = number}), one.nodes.push_back({.op = Op::Read, .index = of + number}), one.nodes.push_back({.op = Op::Param, .index = 0});
  one.nodes.push_back({.op = Op::Mul, .a = at + 1, .b = at + 2}), one.nodes.push_back({.op = Op::Add, .a = at, .b = at + 3});
  return at + 4;
}
Differs field_differs(std::uint32_t entry, const std::shared_ptr<const eval::FieldReading>& reading, const SaysBetween& says, const std::vector<std::vector<double>>& places) {
  eval::Graph one;
  one.fields[entry] = reading;
  eval::ExprNode n{.op = Op::Field, .index = entry};
  const std::uint32_t axes = reading->field->axes();
  for (std::uint32_t a = 0; a <= axes; ++a) n.args.push_back(along_a_way(one, a, axes + 1));
  one.nodes.push_back(std::move(n));
  return differs(one, says, places, axes);
}
Differs table_differs(std::uint32_t resource, const std::shared_ptr<const eval::SampledTable>& table, std::uint32_t component, const SaysBetween& says, const std::vector<std::vector<double>>& places) {
  eval::Graph one;
  one.tables[resource] = table;
  const std::uint32_t at = along_a_way(one, 0, 1);
  one.nodes.push_back({.op = Op::Sampled, .a = at, .index = component, .resource = resource});
  return differs(one, says, places, 1);
}

/// Whether eval reads a small table and a small grid of its own making as the page has it, at places between all of their samples:
/// what a package's numbers show may be too little to tell.
bool knows(schema::SamplesBetween between) {
  const SaysBetween says{.of_field = [&](std::uint32_t, std::uint32_t) { return between; }, .of_table = [&](std::uint32_t) { return between; }};
  std::vector<std::vector<double>> places;
  for (int k = -3; k <= 23; ++k) places.push_back({k * .2 + .03});
  const std::vector<double> numbers{0, 5, 1, -2, 1, 7, 3, 7, 0, 1};
  flatbuffers::FlatBufferBuilder of_table;
  of_table.Finish(schema::CreateSampledFunctionDirect(of_table, 0, 4, 2, &numbers, between));
  auto table = eval::sampled_table({of_table.GetBufferPointer(), of_table.GetSize()});
  if (!table) return false;
  const auto held = std::make_shared<const eval::SampledTable>(std::move(*table));
  for (const std::uint32_t c : {0u, 1u})
    if (table_differs(0, held, c, says, places).values()) return false;
  if (between != schema::SamplesBetween::Curve) return true;
  schema::SampledFieldT f;
  for (const auto& [count, past] : {std::pair{4u, schema::Spread::Pad}, std::pair{3u, schema::Spread::Repeat}, std::pair{3u, schema::Spread::Reflect}}) {
    auto& a = *f.axes.emplace_back(std::make_unique<schema::FieldAxisT>());
    a.count = count, a.past = past, a.first = 0, a.step = 1;
  }
  auto& c = *f.columns.emplace_back(std::make_unique<schema::ColumnT>());
  c.name = "n", c.kind = schema::ColumnKind::Number, c.width = 1, c.between = between;
  std::vector<double> grid;
  for (int k = 0; k < 36; ++k) grid.push_back((k * 7) % 11 - 4);
  const auto field = constant(std::move(f), std::move(grid));
  places.clear();
  for (int k = 0; k < 120; ++k) places.push_back({k % 13 * .47 - 1.1, k % 11 * .53 - 1.3, k % 7 * .61 - .9, 0});
  return !field_differs(0, std::make_shared<const eval::FieldReading>(eval::FieldReading{field, 0, 0}), says, places).values();
}

}  // namespace

TakesOf takes_of(const eval::Graph& graph, std::span<const std::uint32_t> outputs) {
  TakesOf out;
  std::vector<char> reached(graph.nodes.size());
  for (const std::uint32_t o : outputs) reached[o] = 1;
  for (std::size_t i = graph.nodes.size(); i-- > 0;) {
    if (!reached[i]) continue;
    const eval::ExprNode& n = graph.nodes[i];
    if (n.op == Op::Read) out.reads.insert(n.index);
    out.time |= n.op == Op::Time;
    for (const std::uint32_t o : n.operands()) reached[o] = 1;
  }
  return out;
}

namespace {
/// Places at which a reading is compared, for samples along `axes`, the first the fastest, `number` of them: all about, past the ends too, and in
/// every cell, or of a large grid in the first and last cells along each axis and on both sides of samples of each kind that the
/// curve's rule tells apart: whose slope is held, that stand still beside a step, where the numbers turn back.
std::vector<std::vector<double>> places_to_compare(std::span<const eval::GridField::Axis> axes, const std::function<double(std::size_t)>& number, std::mt19937& random) {
  const auto any = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(random); };
  std::vector<std::vector<double>> out;
  const auto put = [&](const std::vector<double>& q) {
    auto& p = out.emplace_back();
    for (std::size_t a = 0; a < axes.size(); ++a) p.push_back(axes[a].first + axes[a].step * q[a]);
  };
  std::size_t places = 1;
  for (const auto& a : axes) places *= a.count;
  const auto sample = [&](std::size_t place) {
    std::vector<double> q;
    for (const auto& a : axes) q.push_back(double(place % a.count)), place /= a.count;
    return q;
  };
  const auto beside = [&](std::size_t place, std::size_t axis) {  // on both sides of a sample along an axis
    for (const double side : {-1., 1.}) {
      std::vector<double> q = sample(place);
      for (std::size_t a = 0; a < axes.size(); ++a) q[a] += a == axis ? side * any(.05, .95) : any(-.95, .95);
      put(q);
    }
  };
  for (int k = 0; k < 100; ++k) {
    std::vector<double> q;
    for (const auto& a : axes) q.push_back(any(-1.5, a.count + .5));
    put(q);
  }
  if (places <= 2000) {
    for (std::size_t p = 0; p < places; ++p) beside(p, p % axes.size());
    return out;
  }
  for (std::size_t axis = 0; axis < axes.size(); ++axis) {
    for (int k = 0; k < 40; ++k) {
      std::vector<double> q = sample(random() % places);
      q[axis] = (k % 2 ? axes[axis].count - 2. : 0.) + any(.05, .95);
      for (std::size_t a = 0; a < axes.size(); ++a)
        if (a != axis) q[a] += any(-.95, .95);
      put(q);
    }
    std::size_t next = 1;
    for (std::size_t a = 0; a < axis; ++a) next *= axes[a].count;
    std::array<std::vector<std::size_t>, 3> kinds;
    std::array<std::size_t, 3> met{};
    for (std::size_t p = 0; p < places; ++p) {
      const std::int64_t i = std::int64_t(p / next % axes[axis].count);
      const auto at = [&](std::int64_t k) { return number(p + axes[axis].within(double(k)) * next - std::size_t(i) * next); };
      const double before = at(i) - at(i - 1), after = at(i + 1) - at(i);
      const std::size_t kind = before * after < 0 ? 0 : (before == 0) != (after == 0) ? 1 : std::max(std::fabs(before), std::fabs(after)) > 5 * std::min(std::fabs(before), std::fabs(after)) ? 2 : 3;
      if (kind == 3) continue;
      if (kinds[kind].size() < 60) kinds[kind].push_back(p);  // any 60 of all there are
      else if (const std::size_t k = random() % (met[kind] + 1); k < 60) kinds[kind][k] = p;
      ++met[kind];
    }
    for (const auto& of : kinds)
      for (const std::size_t p : of) beside(p, axis);
  }
  return out;
}
}  // namespace

std::string read_otherwise(const eval::Graph& graph, const SaysBetween& says, ReadAlike* alike) {
  std::mt19937 random(1);
  const auto any = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(random); };
  std::set<schema::SamplesBetween> kinds;
  std::set<std::tuple<const eval::GridField*, std::uint32_t, std::uint32_t>> asked, same;
  ReadAlike found;
  const auto count = [&](const Differs& is) {
    (is.slopes() ? found.written : found.read) += 1;
    found.value = std::max(found.value, is.value);
    if (!is.slopes()) found.slope = std::max(found.slope, is.slope);
  };
  for (const auto& [entry, reading] : graph.fields) {
    const eval::GridField& field = *reading->field;
    if (field.made(reading->column) || !asked.insert({&field, reading->column, reading->component}).second) continue;
    for (const std::uint32_t c : {reading->column, field.flow(), field.rate(reading->column)})
      if (c != kNone && says.of_field(entry, c)) kinds.insert(*says.of_field(entry, c));
    std::vector<eval::GridField::Axis> axes;
    for (std::uint32_t a = 0; a < field.axes(); ++a) axes.push_back(field.axis(a));
    const eval::RowTable& rows = field.rows();
    const bool sampled = rows.sampled(reading->column);
    std::vector<std::vector<double>> places;
    for (const std::uint32_t moment : sampled ? std::set<std::uint32_t>{0, rows.samples() / 2, rows.samples() - 1} : std::set<std::uint32_t>{0}) {
      const auto numbers = rows.sample(reading->column, moment);
      for (auto& p : places_to_compare(axes, [&](std::size_t at) { return double(numbers[at * field.width(reading->column) + reading->component]); }, random)) {
        p.push_back(sampled ? rows.seconds() * (moment + any(-.7, .7)) : 0.);
        places.push_back(std::move(p));
      }
    }
    const Differs is = field_differs(entry, reading, says, places);
    if (is.values()) return "column " + std::to_string(reading->column) + " of numbers on a grid";
    if (field.kind(reading->column) != schema::ColumnKind::Number) continue;
    count(is);
    if (!is.slopes()) same.insert({&field, reading->column, reading->component});
  }
  for (const auto& [resource, table] : graph.tables) {
    if (const auto between = says.of_table(resource)) kinds.insert(*between);
    const std::array axis{eval::GridField::Axis{std::uint32_t(table->count()), schema::Spread::Pad, table->domain_min, (table->domain_max - table->domain_min) / double(table->count() - 1)}};
    bool slopes = false;
    for (std::uint32_t c = 0; c < table->dims; ++c) {
      const Differs is = table_differs(resource, table, c, says, places_to_compare(axis, [&](std::size_t at) { return table->values[at * table->dims + c]; }, random));
      if (is.values()) return "the table that is resource " + std::to_string(resource);
      count(is), slopes |= is.slopes();
    }
    if (!slopes) found.tables.insert(resource);
  }
  for (const auto& [entry, reading] : graph.fields)
    if (same.contains({&*reading->field, reading->column, reading->component})) found.fields.insert(entry);
  if (alike) *alike = std::move(found);
  for (const auto between : {schema::SamplesBetween::Curve, schema::SamplesBetween::Nearest})
    if (kinds.contains(between) && !knows(between)) return between == schema::SamplesBetween::Curve ? "samples that are a curve" : "samples that are steps";
  return {};
}

std::uint32_t put_mean(eval::Graph& graph, std::uint32_t& next, const eval::FieldReading& reading, std::span<const std::uint32_t> place, std::uint32_t width) {
  return Means{graph, next}.of(reading, place, width);
}

GridsMade::GridsMade(const eval::Graph& from, std::span<const std::uint32_t> wanted, const schema::ScenePackage& package, const MadeNumbers& numbers) {
  std::vector<char> reached(from.nodes.size());
  for (const std::uint32_t o : wanted) reached[o] = 1;
  for (std::size_t i = from.nodes.size(); i-- > 0;)
    if (reached[i])
      for (const std::uint32_t o : from.nodes[i].operands()) reached[o] = 1;
  graph.tables = from.tables, graph.scales = from.scales, graph.contents = from.contents, graph.fields = from.fields;
  const auto& nodes = *package.composition()->nodes();
  const auto* reads = package.composition()->column_reads();
  std::uint32_t next = from.tables.empty() ? 0 : from.tables.rbegin()->first + 1;
  std::map<std::pair<std::uint32_t, std::uint32_t>, std::shared_ptr<const eval::GridField>> grids;
  Means means{graph, next};
  std::vector<std::uint32_t> to(from.nodes.size(), kNone);
  for (std::uint32_t i = 0; i < from.nodes.size(); ++i) {
    if (!reached[i]) continue;
    eval::ExprNode n = from.nodes[i];
    for (std::uint32_t* o : {&n.a, &n.b, &n.c})
      if (*o != kNone) *o = to[*o];
    for (std::uint32_t& o : n.args) o = to[o];
    if (n.op == Op::Field) {
      const eval::FieldReading& reading = *from.fields.at(n.index);
      if (reading.field->made(reading.column)) {
        const std::uint32_t node = reads->Get(n.index)->table();
        auto& grid = grids[{node, reading.column}];
        if (!grid) {
          const schema::SampledField& field = *nodes.Get(node)->kind_as_SampledField();
          const auto made = numbers(node, reading.column);
          read.push_back(made);
          schema::SampledFieldT still;
          for (const schema::FieldAxis* a : *field.axes()) still.axes.emplace_back(a->UnPack());
          still.columns.emplace_back(field.columns()->Get(reading.column)->UnPack());
          grid = constant(std::move(still), *made);
        }
        auto now = std::make_shared<const eval::FieldReading>(eval::FieldReading{grid, 0, reading.component});
        if (n.args.size() > grid->axes() + 1) {
          to[i] = means.of(*now, {n.args.data(), grid->axes()}, n.args.back());
          continue;
        }
        graph.fields[n.index] = std::move(now);
      }
    }
    to[i] = std::uint32_t(graph.nodes.size());
    graph.nodes.push_back(std::move(n));
  }
  for (const std::uint32_t o : wanted) outputs.push_back(to[o]);
  std::string error;
  facts = eval::validate(graph, error);
  if (!error.empty()) throw std::runtime_error(error);
}

Smoothed::Smoothed(const eval::Graph& from, std::span<const eval::NodeFacts> known, std::span<const std::uint32_t> wanted, std::uint32_t reads, std::span<const char> own) {
  std::vector<char> reached(from.nodes.size());
  for (const std::uint32_t o : wanted) reached[o] = 1;
  for (std::size_t i = from.nodes.size(); i-- > 0;)
    if (reached[i])
      for (const std::uint32_t o : from.nodes[i].operands()) reached[o] = 1;
  // Of the operands that say where along the samples.
  const auto depends = [&](std::uint32_t i) { return known[i].params > 0 || known[i].free; };
  const auto smooth = [&](std::uint32_t i) {
    const eval::ExprNode& n = from.nodes[i];
    if (!reached[i] || (i < own.size() && own[i])) return false;
    if (n.op != Op::Field) return false;
    const eval::FieldReading& reading = *from.fields.at(n.index);
    if (reading.field->kind(reading.column) == schema::ColumnKind::Whole || n.args.size() > reading.field->axes() + 1) return false;
    return std::any_of(n.args.begin(), n.args.begin() + reading.field->axes(), depends);
  };
  bool any = false;
  for (std::uint32_t i = 0; i < from.nodes.size(); ++i) any |= smooth(i);
  if (!any) return;
  graph = from;
  std::uint32_t next = from.fields.empty() ? 0 : from.fields.rbegin()->first + 1;
  Pen pen{graph};
  std::map<std::uint32_t, std::uint32_t> known_held;
  // The value of a node of the graph as it was, without a slope: worked out beforehand and read. Within a loop there is no beforehand: it is
  // rounded to 2^-40, by an operation that has none.
  const auto still = [&](std::uint32_t x, bool in_loop) {
    if (in_loop) return pen.mul(pen.op(Op::Floor, pen.mul(x, pen.number(0x1p40))), pen.number(0x1p-40));
    const auto [at, fresh] = known_held.try_emplace(x, std::uint32_t(held.size()));
    if (fresh) held.push_back(x);
    return pen.put({.op = Op::Read, .index = reads + at->second});
  };
  const auto within = [&](std::uint32_t q, std::uint32_t x, double low, double high) {  // else 0
    std::uint32_t in = kNone;
    for (const auto& [a, b] : {std::pair{pen.number(low), q}, std::pair{q, pen.number(high)}}) {
      const std::uint32_t one = pen.op(Op::Le, a, b);
      graph.nodes[one].type = schema::ExprType::Bool;
      if (in != kNone) in = pen.op(Op::And, in, one), graph.nodes[in].type = schema::ExprType::Bool;
      else in = one;
    }
    return pen.put({.op = Op::Select, .a = in, .b = x, .c = pen.number(0)});
  };
  std::map<std::tuple<const eval::GridField*, std::uint32_t, std::uint32_t, bool>, std::uint32_t> fields;  // the first of its entries
  std::vector<std::uint32_t> to(from.nodes.size());
  for (std::uint32_t i = 0; i < from.nodes.size(); ++i) {
    to[i] = i;
    if (!reached[i]) continue;
    const eval::ExprNode& was = from.nodes[i];
    if (!smooth(i)) {
      const eval::ExprNode::Operands of = was.operands();
      if (std::all_of(of.begin(), of.end(), [&](std::uint32_t o) { return to[o] == o; })) continue;
      eval::ExprNode n = was;
      for (std::uint32_t* o : {&n.a, &n.b, &n.c})
        if (*o != kNone) *o = to[*o];
      for (std::uint32_t& o : n.args) o = to[o];
      to[i] = std::uint32_t(graph.nodes.size());
      graph.nodes.push_back(std::move(n));
      continue;
    }
    // The value at the places that were asked, and how far each has gone from there, which is nothing, times the slope there.
    const auto gone = [&](std::uint32_t v, std::uint32_t slope, std::uint32_t at, std::uint32_t stood) { return pen.add(v, pen.mul(slope, pen.sub(at, stood))); };
    const eval::FieldReading& reading = *from.fields.at(was.index);
    const eval::GridField& field = *reading.field;
    const std::uint32_t axes = field.axes(), moment = was.args[axes];
    const std::vector<std::uint32_t> at(was.args.begin(), was.args.begin() + axes);
    const bool in_loop = std::any_of(was.args.begin(), was.args.end(), [&](std::uint32_t o) { return known[o].free; });
    std::vector<std::uint32_t> stood;
    for (const std::uint32_t a : at) stood.push_back(still(a, in_loop));
    // A column's component there, which changes with the moment alone.
    const auto value = [&](std::uint32_t component) {
      std::uint32_t index = was.index;
      if (component != reading.component) {
        const auto [entry, fresh] = fields.try_emplace({&field, reading.column, component + 4, false}, next);
        if (fresh) graph.fields[next++] = std::make_shared<const eval::FieldReading>(eval::FieldReading{reading.field, reading.column, component});
        index = entry->second;
      }
      std::vector<std::uint32_t> args = stood;
      args.push_back(to[moment]);
      return pen.put({.op = Op::Field, .index = index, .args = std::move(args)});
    };
    // The slopes of a column's component at a place and a moment, along each axis.
    const auto slopes = [&](std::uint32_t column, std::uint32_t component, bool weighed, const std::vector<std::uint32_t>& where, std::uint32_t when) {
      const auto [entry, fresh] = fields.try_emplace({&field, column, component, weighed}, next);
      if (fresh) {
        const auto made = slopes_of(field, column, component, weighed);
        for (std::uint32_t a = 0; a < axes; ++a) graph.fields[next++] = std::make_shared<const eval::FieldReading>(eval::FieldReading{made, 0, a});
      }
      std::vector<std::uint32_t> args = where, out;
      args.push_back(when);
      for (std::uint32_t a = 0; a < axes; ++a) out.push_back(pen.put({.op = Op::Field, .index = entry->second + a, .args = args}));
      for (std::uint32_t b = 0; b < axes; ++b)  // past an end that is held nothing changes that way
        if (const auto& own = field.axis(b); own.past == schema::Spread::Pad) {
          const double last = own.first + (own.count - 1.) * own.step;
          out[b] = within(where[b], out[b], std::min(own.first, last), std::max(own.first, last));
        }
      return out;
    };
    const auto with_slopes = [&](std::uint32_t v, std::uint32_t component, bool weighed) {
      std::vector<std::uint32_t> slope;
      if (field.flow() == kNone || !field.rows().sampled(reading.column)) slope = slopes(reading.column, component, weighed, at, moment);
      else {  // each of the two samples at the place that it is carried from, which moves by the flow's own slopes too
        const double step = field.rows().seconds(), last = field.rows().samples() - 1.;
        const std::uint32_t along = pen.along(moment, field.rows());
        const std::uint32_t k = pen.op(Op::Floor, along), share = pen.sub(along, k);
        std::array<std::vector<std::uint32_t>, 2> of;
        for (const std::uint32_t end : {0u, 1u}) {
          const std::uint32_t sample = pen.op(Op::Min, pen.add(k, pen.number(end)), pen.number(last)), when = pen.mul(sample, pen.number(step));
          const std::uint32_t way = pen.mul(end ? pen.sub(pen.number(1), share) : pen.op(Op::Neg, share), pen.number(step));  // seconds from there to the sample
          std::vector<std::uint32_t> from_here;
          std::vector<std::vector<std::uint32_t>> flows;
          for (std::uint32_t b = 0; b < axes; ++b) {
            const auto [entry, fresh] = fields.try_emplace({&field, field.flow(), b + 4, false}, next);
            if (fresh) graph.fields[next++] = std::make_shared<const eval::FieldReading>(eval::FieldReading{reading.field, field.flow(), b});
            std::vector<std::uint32_t> args = at;
            args.push_back(when);
            from_here.push_back(pen.add(at[b], pen.mul(way, pen.put({.op = Op::Field, .index = entry->second, .args = args}))));
            flows.push_back(slopes(field.flow(), b, false, at, when));
          }
          const auto there = slopes(reading.column, component, weighed, from_here, when);
          for (std::uint32_t a = 0; a < axes; ++a) {
            std::uint32_t sum = there[a];
            for (std::uint32_t b = 0; b < axes; ++b) sum = pen.add(sum, pen.mul(there[b], pen.mul(way, flows[b][a])));
            of[end].push_back(sum);
          }
        }
        for (std::uint32_t a = 0; a < axes; ++a) slope.push_back(pen.add(of[0][a], pen.mul(share, pen.sub(of[1][a], of[0][a]))));
      }
      for (std::uint32_t a = 0; a < axes; ++a) v = gone(v, still(slope[a], in_loop), to[at[a]], stood[a]);
      return v;
    };
    if (field.kind(reading.column) != schema::ColumnKind::Light || field.width(reading.column) != 4 || reading.component == 3) {
      to[i] = with_slopes(value(reading.component), reading.component, false);
      continue;
    }
    // A colour that counts by its alpha is the quotient of two that are mixed.
    const std::uint32_t v = value(reading.component), alpha = value(3), none = pen.op(Op::Eq, alpha, pen.number(0));
    graph.nodes[none].type = schema::ExprType::Bool;
    to[i] = pen.put({.op = Op::Select, .a = none, .b = v,
                     .c = pen.op(Op::Div, with_slopes(pen.mul(v, alpha), reading.component, true), with_slopes(alpha, 3, false))});
  }
  for (const std::uint32_t o : wanted) outputs.push_back(to[o]);
  std::string error;
  facts = eval::validate(graph, error);
  if (!error.empty()) throw std::runtime_error(error);
}

}  // namespace palladion::reference::scene
