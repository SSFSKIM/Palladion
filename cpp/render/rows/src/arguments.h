// The part of a pass's table behind the package's column descriptors. All addresses live for this recording only.
#pragma once
#include <algorithm>
#include <cstring>
#include <limits>
#include <stdexcept>

#include "palladion/render/rows/drawing.h"
#include "palladion/scene/shaders.h"

namespace palladion::render::rows::detail {

using Bytes = std::uint64_t;

inline void check(const Drawing& d, Bytes limit) {
  if (!limit) limit = UINT64_MAX;
  const auto& l = d.layout;
  if (!d.made || !l.rows || !l.steps || !l.words || l.rows != d.made->rows || l.kept.size() != d.made->columns.size())
    throw std::invalid_argument("missing or inconsistent output layout");
  if (l.words > limit / 4)
    throw std::invalid_argument(std::to_string(l.words) + " words of rows exceed the device's single buffer of " + std::to_string(limit) + " bytes");
  const auto& m = *d.made;
  const auto fits = [&](Bytes n) { return n == 1 || n == l.steps; };
  if (!fits(m.steps.size()) || (m.eye ? !fits(d.eyes.size()) : !d.eyes.empty()) || m.points.size() != d.sources.size())
    throw std::invalid_argument("the calls, eyes or poses do not cover the requested steps");
  for (const auto& s : m.steps) {
    if (!s.call || s.maps.size() != d.sources.size() || s.call->point_counts.size() != d.sources.size() ||
        s.call->program != m.steps.front().call->program || s.call->values.size() != m.steps.front().call->values.size())
      throw std::invalid_argument("inconsistent maker or Points bindings between steps");
  }
  for (std::size_t k = 0; k < d.sources.size(); ++k) {
    const auto& src = d.sources[k];
    if (src.group >= d.groups.size() || !fits(src.layout.steps) || src.offset > limit ||
        src.layout.step_bytes() > (limit - src.offset) / src.layout.steps || m.points[k].reordered != !src.order.is_zero())
      throw std::invalid_argument("the posed group, steps or numbering do not match Points field " + std::to_string(k));
    for (const auto& s : m.steps)
      if (!s.call->point_counts[k] || s.call->point_counts[k] > src.layout.vertices || s.call->point_counts[k] != m.steps.front().call->point_counts[k])
        throw std::invalid_argument("wrong number of posed vertices for Points field " + std::to_string(k));
  }
  for (std::size_t i = 0; i < l.kept.size(); ++i) {
    const Bytes start = l.kept[i];
    if (start == UINT64_MAX) continue;
    const auto width = m.columns[i].width;
    if (!width || width > 4 || start >= l.words || Bytes(l.rows) * l.steps > (l.words - start) / width)
      throw std::invalid_argument("output " + std::to_string(i) + " does not fit the rows layout");
  }
}

inline void check_order(const Drawing& d, std::size_t k, Bytes bytes) {
  if (bytes < 4 * Bytes(d.made->steps.front().call->point_counts[k]))
    throw std::invalid_argument("missing inverse point numbering of mesh " + d.sources[k].order.hex());
}

inline Bytes argument_bytes(const Drawing& d) {
  return sizeof(package::PointsInput) * d.sources.size() + (d.eyes.empty() ? 0 : sizeof(package::EyeInput)) +
         4 * d.made->steps.front().call->values.size();
}

struct Arguments {
  std::vector<package::RowsColumn> columns;

  // The returned span borrows columns. The groups are in graph port order; points and maps in Params order.
  package::RowsRun pack(const Drawing& d, std::uint32_t step, const schema::BakedShader& shader, std::uint32_t code,
                        graph::TableRow table, Bytes out, std::span<const Bytes> groups, const Drawings& frame,
                        std::span<const Bytes> pins) {
    const auto& m = *d.made;
    const auto& at = m.steps[m.steps.size() == 1 ? 0 : step];
    const auto& call = *at.call;
    package::RowsRun run;
    run.code = code, run.seed = call.seed, run.rows = m.rows;

    // Both records occupy a multiple of 16 bytes. The variable-length block of numeric fields goes last.
    Bytes offset = 0;
    if (!d.sources.empty()) run.points = table.address;
    for (std::size_t k = 0; k < d.sources.size(); ++k) {
      const auto& src = d.sources[k];
      package::PointsInput point;
      point.positions = groups[src.group] + src.offset + src.layout.vertices_at(src.layout.steps == 1 ? 0 : step);
      point.count = call.point_counts[k];  // the inverse is per author point; UV seams can add posed vertices
      point.stride = shapes::PosedLayout::kVertex;
      if (!src.order.is_zero()) point.engine_of = pins[frame.orders.at(src.order)];
      std::ranges::copy(at.maps[k].to_row, point.to_row);
      std::ranges::copy(at.maps[k].normal_to_row, point.normal_to_row);
      std::memcpy(table.bytes.data() + offset, &point, sizeof point);
      offset += sizeof point;
    }
    if (!d.eyes.empty()) {
      const auto& view = d.eyes[d.eyes.size() == 1 ? 0 : step];
      package::EyeInput eye;
      std::ranges::copy(view.projection, eye.projection);
      std::ranges::copy(view.from, eye.from);
      run.eye = table.address + offset;
      std::memcpy(table.bytes.data() + offset, &eye, sizeof eye);
      offset += sizeof eye;
    }
    if (!call.values.empty()) {
      const auto words = scene::params_words(shader, call);
      run.params = table.address + offset;
      std::memcpy(table.bytes.data() + offset, words.data(), words.size() * 4);
    }

    columns.assign(m.columns.size(), {});
    for (std::size_t k = 0; k < columns.size(); ++k) {
      if (d.layout.kept[k] == UINT64_MAX) continue;
      auto& column = columns[k];
      const auto& bounds = m.columns[k];
      // An unwritten place must fail placed() even when the build trial saw a total writer.
      if (k == d.place) column.absent = std::numeric_limits<float>::quiet_NaN();
      column.stride = 4 * bounds.width;
      column.base = out + 4 * d.layout.kept[k] + Bytes(step) * m.rows * column.stride;
      std::ranges::copy(bounds.least, column.least);
      std::ranges::copy(bounds.greatest, column.greatest);
    }
    run.columns = columns;
    return run;
  }
};

}  // namespace palladion::render::rows::detail
