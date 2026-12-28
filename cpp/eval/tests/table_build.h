// Packages with tables of rows, made by hand.
#pragma once
#include <string>
#include <vector>

#include "scene_build.h"

namespace palladion::eval::test {

using Kind = S::ColumnKind;
inline constexpr std::int64_t kStep = kFlicksPerSecond / 24;

inline std::vector<std::uint8_t> numbers(const std::vector<float>& singles, const std::vector<double>& doubles = {}) {
  flatbuffers::FlatBufferBuilder fb;
  fb.Finish(S::CreateColumnDataDirect(fb, &singles, &doubles));
  return {fb.GetBufferPointer(), fb.GetBufferPointer() + fb.GetSize()};
}
inline std::vector<std::uint8_t> list(const std::vector<std::uint32_t>& rows) {
  flatbuffers::FlatBufferBuilder fb;
  fb.Finish(S::CreateRowListDirect(fb, &rows));
  return {fb.GetBufferPointer(), fb.GetBufferPointer() + fb.GetSize()};
}

struct Rows : Package {
  Rows() { t().root = frames(60); }

  /// A field made on the card, through the hand-built "Maker" of add_shaders.
  std::uint32_t made_grid() {
    const auto f = grid({axis(4)}), maker = shader(S::ShaderPoint::DataTexel, "Maker", "m");
    shader_of(maker).width = 4, shader_of(maker).height = 1;
    auto& c = grid_column(f, "made", 1);
    c.source = S::ColumnSource::Made, c.maker = maker, c.least = {.25}, c.greatest = {.75};
    return f;
  }

  std::uint32_t table(std::uint32_t rows) {
    S::TableT t;
    t.rows = rows;
    t.sample_step = kStep;
    S::NodeKindUnion k;
    k.Set(std::move(t));
    return add(std::move(k), 0, "Table");
  }
  S::TableT& of(std::uint32_t node) { return *pkg->composition->nodes[node]->kind.AsTable(); }
  S::ColumnT& column(std::uint32_t node, std::string name, Kind kind, std::uint8_t width, S::ColumnSource source) {
    auto c = std::make_unique<S::ColumnT>();
    c->name = std::move(name), c->kind = kind, c->width = width, c->source = source;
    of(node).columns.push_back(std::move(c));
    return *of(node).columns.back();
  }
  S::ColumnT& constants(std::uint32_t node, std::string name, Kind kind, std::uint8_t width, const std::vector<float>& v) {
    S::ColumnT& c = column(node, std::move(name), kind, width, S::ColumnSource::Constant);
    c.data = std::make_unique<S::ResourceRef>(ref(numbers(v)));
    return c;
  }
  S::ColumnT& formula(std::uint32_t node, std::string name, const std::vector<E>& outputs, Kind kind = Kind::Number) {
    S::ColumnT& c = column(node, std::move(name), kind, std::uint8_t(outputs.size()), S::ColumnSource::Formula);
    c.formula = std::make_unique<S::ExprRefT>();
    for (E e : outputs) c.formula->outputs.push_back(e.id);
    return c;
  }
  /// Where the table stands along its samples, in seconds.
  void along(std::uint32_t node, E seconds) {
    auto& of = pkg->composition->nodes[node]->properties;
    std::erase_if(of, [](const auto& p) { return p->id == S::PropertyId::SampleTime; });
    base(node, S::PropertyId::SampleTime, expr({seconds.id}));
  }
  /// An entry of `count` samples, a column after another. The table stands at the scene's time, held at its last sample, as
  /// the SDK has it.
  void samples(std::uint32_t node, const std::vector<std::vector<double>>& values, std::uint32_t count = 1,
               const std::vector<std::uint32_t>* rows = nullptr) {
    auto s = std::make_unique<S::TableSamplesT>();
    s->count = count;
    for (const auto& v : values) s->values.push_back(ref(numbers({}, v)));
    if (rows) s->rows = std::make_unique<S::ResourceRef>(ref(list(*rows)));
    of(node).samples.push_back(std::move(s));
    double all = -1;
    for (const auto& x : of(node).samples) all += x->count;
    along(node, min(b.time(), b.constant(all * double(kStep) / double(kFlicksPerSecond))));
  }
  /// Lines in space whose points are the rows of `table`, at its column `place`.
  std::uint32_t lines(std::uint32_t table, std::uint32_t place, std::uint32_t parent = 0) {
    S::LinesT l;
    l.table = table, l.place = place;
    S::NodeKindUnion k;
    k.Set(std::move(l));
    return add(std::move(k), parent, "Lines");
  }
  S::LinesT& of_lines(std::uint32_t node) { return *pkg->composition->nodes[node]->kind.AsLines(); }
  std::uint32_t reads(std::uint32_t table, std::uint32_t column, std::uint32_t component = 0) {
    auto r = std::make_unique<S::ColumnReadT>();
    r->table = table, r->column = column, r->component = component;
    pkg->composition->column_reads.push_back(std::move(r));
    return std::uint32_t(pkg->composition->column_reads.size() - 1);
  }
};

}  // namespace palladion::eval::test
