#include "palladion/ir/field_block.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace palladion::ir {

namespace {
constexpr std::uint64_t kCells = kFieldBrick * kFieldBrick * kFieldBrick;
constexpr std::uint64_t kPieces = 8;
}  // namespace

std::optional<FieldHead> field_head(std::span<const std::uint8_t> bytes, std::uint64_t file, std::string& why) {
  const auto refuse = [&](std::string what) {
    why = std::move(what);
    return std::nullopt;
  };
  if (bytes.size() < sizeof(FieldHead)) return refuse("is shorter than its head");
  FieldHead h;
  std::memcpy(&h, bytes.data(), sizeof h);
  if (std::memcmp(h.magic, kFieldMagic, sizeof h.magic) != 0) return refuse("is no palladion.field/1");
  if (h.bytes != file) return refuse("says " + std::to_string(h.bytes) + " bytes and has " + std::to_string(file));
  if (h.channels == 0 || h.channels > kMostFieldChannels) return refuse("has " + std::to_string(h.channels) + " channels");
  if (!(h.cell > 0) || !std::isfinite(h.cell) || !(h.fastest >= 0) || !std::isfinite(h.fastest)) return refuse("has cells of no size, or a flow of no speed");
  std::uint64_t table = 1;
  for (const std::uint32_t n : h.across) {
    if (n > 65536) return refuse("has a box too large to be one");
    table *= n;
  }
  if (table > 1u << 30 || h.bricks > table) return refuse("has more bricks than its box, or a box too large to be one");
  const auto inside = [&](std::uint64_t at, std::uint64_t all, bool there) {
    if (!there) return at == 0;
    return at >= sizeof(FieldHead) && at % 256 == 0 && at <= file && all <= file - at;
  };
  const bool some = h.bricks > 0;
  if (!inside(h.table_at, 4 * table, some) || !inside(h.ranges_at, h.bricks * h.channels * sizeof(FieldRange), some) || !inside(h.cells_at, h.bricks * h.channels * kCells, some) ||
      !inside(h.flow_at, h.bricks * kPieces * sizeof(FieldFlow), some && h.fastest > 0) || file % 4 != 0)
    return refuse("has a stream that does not lie in it");
  if (some && bytes.size() == file) {
    std::uint32_t next = 0;
    for (std::uint64_t k = 0; k < table; ++k) {
      std::uint32_t at;
      std::memcpy(&at, bytes.data() + h.table_at + 4 * k, 4);
      if (at != kNoBrick && at != next++) return refuse("has a table that does not name its bricks one after another");
    }
    if (next != h.bricks) return refuse("has a table that does not name its bricks one after another");
  }
  return h;
}

FieldCell field_cell(const FieldHead& h, const std::uint8_t* bytes, std::array<std::int32_t, 3> cell) {
  FieldCell out;
  if (!h.bricks) return out;
  std::uint64_t place = 0, in = 0, piece = 0;
  for (int a = 2; a >= 0; --a) {
    const std::int64_t brick = (std::int64_t(cell[a]) >> 3) - h.first[a];
    if (brick < 0 || brick >= std::int64_t(h.across[a])) return out;
    const std::uint64_t c = std::uint64_t(cell[a] & 7);
    place = place * h.across[a] + std::uint64_t(brick), in = in * 8 + c, piece = piece * 2 + c / 4;
  }
  const auto read = [&]<class T>(T& to, std::uint64_t at) { std::memcpy(&to, bytes + at, sizeof to); };
  std::uint32_t at;
  read(at, h.table_at + 4 * place);
  if (at == kNoBrick) return out;
  for (std::uint32_t k = 0; k < h.channels; ++k) {
    FieldRange r;
    read(r, h.ranges_at + (std::uint64_t(at) * h.channels + k) * sizeof r);
    out.numbers[k] = (r.low + float(bytes[h.cells_at + (std::uint64_t(at) * h.channels + k) * kCells + in]) * r.step) * h.factor[k];
  }
  if (h.flow_at) {
    FieldFlow f;
    read(f, h.flow_at + (at * kPieces + piece) * sizeof f);
    for (int a = 0; a < 3; ++a) out.speed[a] = float(f.speed[a]) / 32767 * h.fastest;
  }
  return out;
}

std::vector<std::uint8_t> field_block(FieldMoment m) {
  std::erase_if(m.bricks, [](const FieldBrick& b) { return std::ranges::none_of(b.cells, [](float x) { return x > 0; }); });
  std::ranges::sort(m.bricks, {}, [](const FieldBrick& b) { return std::array{b.at[2], b.at[1], b.at[0]}; });
  FieldHead h{};
  std::memcpy(h.magic, kFieldMagic, sizeof h.magic);
  h.cell = m.cell, h.channels = m.channels, h.bricks = std::uint32_t(m.bricks.size());
  std::ranges::copy(m.factor, h.factor);
  std::vector<std::uint8_t> out(sizeof h);
  if (h.bricks) {
    std::array<std::int32_t, 3> low = m.bricks[0].at, high = low;
    for (const FieldBrick& b : m.bricks)
      for (std::size_t a = 0; a < 3; ++a) low[a] = std::min(low[a], b.at[a]), high[a] = std::max(high[a], b.at[a]);
    for (std::size_t a = 0; a < 3; ++a) h.first[a] = low[a], h.across[a] = std::uint32_t(high[a] - low[a] + 1);
    std::vector<std::uint32_t> table(std::size_t(h.across[0]) * h.across[1] * h.across[2], kNoBrick);
    std::vector<FieldRange> ranges;
    std::vector<std::uint8_t> cells;
    std::vector<FieldFlow> flow;
    if (m.flows)
      for (const FieldBrick& b : m.bricks)
        for (const auto& v : b.flow)
          for (const float x : v) h.fastest = std::max(h.fastest, std::abs(x));
    for (std::size_t i = 0; i < m.bricks.size(); ++i) {
      const FieldBrick& b = m.bricks[i];
      table[std::size_t(b.at[0] - low[0]) + h.across[0] * (std::size_t(b.at[1] - low[1]) + h.across[1] * std::size_t(b.at[2] - low[2]))] = std::uint32_t(i);
      for (std::uint32_t k = 0; k < m.channels; ++k) {
        const std::span<const float> all(b.cells.data() + k * kCells, kCells);
        const float least = std::ranges::min(all), most = std::ranges::max(all);
        FieldRange r{least, (most - least) / 255};
        while (r.low + 255 * r.step < most) r.step = std::nextafter(r.step, std::numeric_limits<float>::infinity());
        ranges.push_back(r), h.most[k] = std::max(h.most[k], r.low + 255 * r.step);
        for (const float x : all) cells.push_back(r.step > 0 ? std::uint8_t(std::clamp(std::lround((x - r.low) / r.step), 0l, 255l)) : std::uint8_t(0));
      }
      if (h.fastest > 0)
        for (const auto& v : b.flow) {
          FieldFlow f{};
          for (std::size_t a = 0; a < 3; ++a) f.speed[a] = std::int16_t(std::lround(v[a] / h.fastest * 32767));
          flow.push_back(f);
        }
    }
    const auto stream = [&](const auto& all) {
      if (all.empty()) return std::uint64_t(0);
      out.resize((out.size() + 255) / 256 * 256);
      const std::uint64_t at = out.size();
      const auto* from = reinterpret_cast<const std::uint8_t*>(all.data());
      out.insert(out.end(), from, from + all.size() * sizeof all[0]);
      return at;
    };
    h.table_at = stream(table), h.ranges_at = stream(ranges), h.cells_at = stream(cells), h.flow_at = stream(flow);
    out.resize((out.size() + 3) / 4 * 4);
  }
  h.bytes = out.size();
  std::memcpy(out.data(), &h, sizeof h);
  return out;
}

}  // namespace palladion::ir
