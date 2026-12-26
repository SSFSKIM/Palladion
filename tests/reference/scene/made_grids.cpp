#include "made_grids.h"

#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <stdexcept>
#include <tuple>

#include "palladion/eval/fields.h"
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
  std::map<std::tuple<Op, std::uint32_t, std::uint32_t, std::uint32_t, double, std::uint32_t, std::vector<std::uint32_t>>, std::uint32_t> known{};

  std::uint32_t put(eval::ExprNode n) {
    const auto [at, fresh] = known.try_emplace({n.op, n.a, n.b, n.c, n.value, n.index, n.args}, std::uint32_t(graph.nodes.size()));
    if (fresh) graph.nodes.push_back(std::move(n));
    return at->second;
  }
  std::uint32_t number(double v) { return put({.op = Op::Const, .value = v + 0.0}); }
  std::uint32_t op(Op what, std::uint32_t a, std::uint32_t b = kNone) { return put({.op = what, .a = a, .b = b}); }
  std::uint32_t add(std::uint32_t a, std::uint32_t b) { return op(Op::Add, a, b); }
  std::uint32_t sub(std::uint32_t a, std::uint32_t b) { return op(Op::Sub, a, b); }
  std::uint32_t mul(std::uint32_t a, std::uint32_t b) { return op(Op::Mul, a, b); }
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
  std::shared_ptr<const eval::GridField> grid;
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
  schema::SampledFieldT still;
  for (const std::size_t count : {across, down}) {
    auto& a = *still.axes.emplace_back(std::make_unique<schema::FieldAxisT>());
    a.count = std::uint32_t(count), a.first = 0, a.step = 1, a.past = schema::Spread::Pad;
  }
  auto& c = *still.columns.emplace_back(std::make_unique<schema::ColumnT>());
  c.name = "sums", c.kind = schema::ColumnKind::Whole, c.width = 4;  // whole: it is read at its places alone, and has no slope
  out.grid = constant(std::move(still), std::move(v));
  return out;
}

struct Means {
  eval::Graph& graph;
  std::uint32_t& next;
  Pen pen{graph};
  std::map<std::tuple<const eval::GridField*, std::uint32_t, std::uint32_t, bool>, std::pair<double, std::array<std::uint32_t, 4>>> entries{};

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
      entry->second.first = t.middle;
      for (std::uint32_t k = 0; k < 4; ++k) graph.fields[entry->second.second[k] = next++] = std::make_shared<const eval::FieldReading>(eval::FieldReading{t.grid, 0, k});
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
    std::uint32_t sum = kNone;
    for (const Term& x : along[0])
      for (const Term& y : along[1]) {
        const std::uint32_t v = pen.put({.op = Op::Field, .index = entry->second.second[(x.sum ? 1 : 0) + (y.sum ? 2 : 0)], .args = {x.at, y.at, pen.number(0)}});
        const std::uint32_t part = pen.mul(pen.mul(x.share, y.share), v);
        sum = sum == kNone ? part : pen.add(sum, part);
      }
    return pen.add(pen.op(Op::Div, sum, size), pen.number(entry->second.first));
  }

  std::uint32_t of(const eval::FieldReading& reading, std::span<const std::uint32_t> place, std::uint32_t width) {
    const eval::GridField& field = *reading.field;
    const auto kind = field.kind(reading.column);
    if (field.axes() > 2 || place.size() != field.axes()) throw std::runtime_error("a mean over a width of numbers that are not on one or two axes");
    if (kind == schema::ColumnKind::Whole) throw Refused("a formula that asks the mean over a width of whole numbers that a shader makes");
    if (kind != schema::ColumnKind::Light || field.width(reading.column) != 4 || reading.component == 3) return mean(reading, reading.component, false, place, width);
    const std::uint32_t alpha = mean(reading, 3, false, place, width), none = pen.op(Op::Eq, alpha, pen.number(0));
    graph.nodes[none].type = schema::ExprType::Bool;
    return pen.op(Op::Div, mean(reading, reading.component, true, place, width), pen.put({.op = Op::Select, .a = none, .b = pen.number(1), .c = alpha}));
  }
};

}  // namespace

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
  std::uint32_t next = reads->size();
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

}  // namespace palladion::reference::scene
