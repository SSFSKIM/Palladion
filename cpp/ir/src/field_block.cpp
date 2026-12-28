#include "palladion/ir/field_block.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <tuple>

namespace palladion::ir {

namespace {
constexpr std::uint64_t kCells = kFieldBrick * kFieldBrick * kFieldBrick;
constexpr std::uint64_t kPieces = 8;
constexpr std::uint64_t kMostAcross = 65536;  // so that no product of three comes round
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
  if (h.levels > kMostFieldLevels || (h.levels == 0) != (h.bricks == 0)) return refuse("has " + std::to_string(h.levels) + " levels for " + std::to_string(h.bricks) + " bricks");
  std::uint64_t table = 0, bricks = 0;
  for (std::uint32_t k = 0; k < h.levels; ++k) {
    std::uint64_t box = 1;
    for (const std::uint32_t n : h.level[k].across) {
      if (n > kMostAcross) return refuse("has a box too large to be one");
      box *= n;
    }
    if (box > kMostFieldTable || h.level[k].bricks > box) return refuse("has more bricks than its box, or a box too large to be one");
    if (h.level[k].table != table) return refuse("has a level whose table does not follow the one before");
    table += box, bricks += h.level[k].bricks;
  }
  if (table > kMostFieldTable || bricks != h.bricks) return refuse("has not as many bricks as its levels");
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
    const char* const wrong = "has a table that does not name its bricks one after another";
    for (std::uint32_t l = 0; l < h.levels; ++l) {
      const FieldLevel& v = h.level[l];
      const std::uint64_t box = std::uint64_t(v.across[0]) * v.across[1] * v.across[2];
      const std::uint32_t end = next + v.bricks;
      for (std::uint64_t k = 0; k < box; ++k) {
        std::uint32_t at;
        std::memcpy(&at, bytes.data() + h.table_at + 4 * (v.table + k), 4);
        if (at < kEmptyBrick && (at != next++ || at >= end)) return refuse(wrong);
      }
      if (next != end) return refuse(wrong);
    }
  }
  return h;
}

std::optional<FieldCell> field_cell(const FieldHead& h, const std::uint8_t* bytes, std::uint32_t level, std::array<std::int32_t, 3> cell) {
  if (level >= h.levels) return std::nullopt;
  const FieldLevel& v = h.level[level];
  FieldCell out;
  std::uint64_t place = 0, in = 0, piece = 0;
  for (std::size_t a = 3; a-- > 0;) {
    const std::int64_t brick = (std::int64_t(cell[a]) >> 3) - v.first[a];
    if (brick < 0 || brick >= std::int64_t(v.across[a])) return std::nullopt;
    const std::uint64_t c = std::uint64_t(cell[a] & 7);
    place = place * v.across[a] + std::uint64_t(brick), in = in * 8 + c, piece = piece * 2 + c / 4;
  }
  const auto read = [&]<class T>(T& to, std::uint64_t at) { std::memcpy(&to, bytes + at, sizeof to); };
  std::uint32_t at;
  read(at, h.table_at + 4 * (v.table + place));
  if (at == kNoBrick) return std::nullopt;
  if (at == kEmptyBrick) {
    out.empty = true;
    return out;
  }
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

namespace {
FieldCell at_level(const FieldHead& h, const std::uint8_t* bytes, std::uint32_t level, std::array<double, 3> place) {
  for (; level < h.levels; ++level) {
    const double cell = double(h.cell) * double(1u << level);
    std::array<std::int32_t, 3> own{}, first{};
    std::array<double, 3> share{};
    for (std::size_t a = 0; a < 3; ++a) {
      const double q = place[a] / cell;
      own[a] = std::int32_t(std::floor(q)), first[a] = std::int32_t(std::floor(q - .5)), share[a] = q - .5 - first[a];
    }
    if (!field_cell(h, bytes, level, own)) continue;
    FieldCell out;
    for (int i = 0; i < 8; ++i) {
      std::array<std::int32_t, 3> c{};
      std::array<double, 3> middle{};
      double w = 1;
      for (std::size_t a = 0; a < 3; ++a) {
        const int far = i >> a & 1;
        c[a] = first[a] + far, middle[a] = (c[a] + .5) * cell, w *= far ? share[a] : 1 - share[a];
      }
      const std::optional<FieldCell> there = field_cell(h, bytes, level, c);
      FieldCell v = there && !there->empty ? *there : at_level(h, bytes, level + 1, middle);
      if (there && there->empty) v.numbers = {};
      for (std::size_t k = 0; k < kMostFieldChannels; ++k) out.numbers[k] += float(w * v.numbers[k]);
      for (std::size_t k = 0; k < 3; ++k) out.speed[k] += float(w * v.speed[k]);
    }
    return out;
  }
  return {};
}
}  // namespace
FieldCell field_at(const FieldHead& h, const std::uint8_t* bytes, std::array<double, 3> place) { return at_level(h, bytes, 0, place); }

FieldFrame field_frame(std::span<const FieldPlace> bricks, float cell, std::uint32_t channels, bool flows, std::span<const FieldPlace> empty) {
  FieldFrame out;
  FieldHead& h = out.head;
  std::memset(&h, 0, sizeof h);
  std::memcpy(h.magic, kFieldMagic, sizeof h.magic);
  h.cell = cell, h.channels = channels, h.bricks = std::uint32_t(bricks.size()), h.bytes = sizeof h;
  std::ranges::fill(h.factor, 1.f);
  if (bricks.empty()) return out;
  const auto place = [](const FieldPlace& p) { return std::tuple(p.level, p.at[2], p.at[1], p.at[0]); };
  out.order.resize(bricks.size());
  for (std::uint32_t i = 0; i < bricks.size(); ++i) out.order[i] = i;
  std::ranges::sort(out.order, {}, [&](std::uint32_t i) { return place(bricks[i]); });
  h.levels = bricks[out.order.back()].level + 1;
  std::vector<FieldPlace> bare;
  for (const FieldPlace& p : empty)
    for (FieldPlace over = p; ++over.level < h.levels;) {
      for (std::int32_t& x : over.at) x >>= 1;
      if (!std::ranges::binary_search(out.order, place(over), {}, [&](std::uint32_t i) { return place(bricks[i]); })) continue;
      bare.push_back(p);
      break;
    }
  std::uint32_t number = 0;
  for (std::uint32_t l = 0; l < h.levels; ++l) {
    FieldLevel& v = h.level[l];
    v.table = std::uint32_t(out.table.size());
    std::array<std::int32_t, 3> low, high;
    low.fill(std::numeric_limits<std::int32_t>::max()), high.fill(std::numeric_limits<std::int32_t>::min());
    const auto holds = [&](const FieldPlace& p) {
      for (std::size_t a = 0; a < 3; ++a) low[a] = std::min(low[a], p.at[a]), high[a] = std::max(high[a], p.at[a]);
    };
    std::uint32_t end = number;
    for (; end < out.order.size() && bricks[out.order[end]].level == l; ++end) holds(bricks[out.order[end]]);
    for (const FieldPlace& p : bare)
      if (p.level == l) holds(p);
    if (low[0] > high[0]) continue;
    std::uint64_t box = 1;
    std::array<std::uint64_t, 3> across{};
    for (std::size_t a = 0; a < 3; ++a) across[a] = std::uint64_t(std::int64_t(high[a]) - low[a] + 1), box *= std::min(across[a], kMostAcross + 1);
    if (std::ranges::max(across) > kMostAcross || out.table.size() + box > kMostFieldTable) {
      const auto metres = [&](std::size_t a) {
        std::ostringstream s;
        s << std::setprecision(3) << double(across[a]) * kFieldBrick * double(cell) * double(1u << l);
        return s.str();
      };
      std::ostringstream s;
      s << std::setprecision(3) << "it is spread over " << metres(0) << " x " << metres(1) << " x " << metres(2) << " of the scene's units, in parts whose cells are " << double(cell) * double(1u << l)
        << " wide, more room than one can be kept in. Larger cells take less, and so do several, each for what lies together";
      throw std::runtime_error(s.str());
    }
    for (std::size_t a = 0; a < 3; ++a) v.first[a] = low[a], v.across[a] = std::uint32_t(across[a]);
    v.bricks = end - number;
    out.table.resize(v.table + std::size_t(v.across[0]) * v.across[1] * v.across[2], kNoBrick);
    const auto word = [&](const std::array<std::int32_t, 3>& at) -> std::uint32_t& { return out.table[v.table + std::size_t(at[0] - low[0]) + v.across[0] * (std::size_t(at[1] - low[1]) + v.across[1] * std::size_t(at[2] - low[2]))]; };
    for (const FieldPlace& p : bare)
      if (p.level == l) word(p.at) = kEmptyBrick;
    for (; number < end; ++number) word(bricks[out.order[number]].at) = number;
  }
  const auto stream = [&](std::uint64_t bytes) {
    const std::uint64_t at = (h.bytes + 255) / 256 * 256;
    h.bytes = at + bytes;
    return at;
  };
  h.table_at = stream(4 * out.table.size()), h.ranges_at = stream(sizeof(FieldRange) * h.bricks * channels), h.cells_at = stream(kCells * h.bricks * channels);
  if (flows) h.flow_at = stream(sizeof(FieldFlow) * kPieces * h.bricks);
  h.bytes = (h.bytes + 3) / 4 * 4;
  return out;
}

std::vector<std::uint8_t> field_block(FieldMoment m) {
  std::vector<FieldPlace> empty;
  std::erase_if(m.bricks, [&](const FieldBrick& b) {
    const bool none = std::ranges::none_of(b.cells, [](float x) { return x > 0; });
    if (none) empty.push_back({b.at, b.level});
    return none;
  });
  float fastest = 0;
  if (m.flows)
    for (const FieldBrick& b : m.bricks)
      for (const auto& v : b.flow)
        for (const float x : v) fastest = std::max(fastest, std::abs(x));
  std::vector<FieldPlace> places;
  for (const FieldBrick& b : m.bricks) places.push_back({b.at, b.level});
  FieldFrame f = field_frame(places, m.cell, m.channels, fastest > 0, empty);
  FieldHead& h = f.head;
  std::ranges::copy(m.factor, h.factor);
  h.fastest = fastest;
  std::vector<std::uint8_t> out(h.bytes, 0);
  const auto put = [&](std::uint64_t at, const auto& v) { std::memcpy(out.data() + at, &v, sizeof v); };
  if (!f.table.empty()) std::memcpy(out.data() + h.table_at, f.table.data(), 4 * f.table.size());
  for (std::uint64_t i = 0; i < f.order.size(); ++i) {
    const FieldBrick& b = m.bricks[f.order[i]];
    for (std::uint32_t k = 0; k < m.channels; ++k) {
      const std::span<const float> all(b.cells.data() + k * kCells, kCells);
      const float least = std::ranges::min(all), most = std::ranges::max(all);
      FieldRange r{least, (most - least) / 255};
      while (r.low + 255 * r.step < most) r.step = std::nextafter(r.step, std::numeric_limits<float>::infinity());
      put(h.ranges_at + (i * m.channels + k) * sizeof r, r), h.most[k] = std::max(h.most[k], r.low + 255 * r.step);
      for (std::uint64_t c = 0; c < kCells; ++c)
        out[h.cells_at + (i * m.channels + k) * kCells + c] = r.step > 0 ? std::uint8_t(std::clamp(std::lround((all[c] - r.low) / r.step), 0l, 255l)) : std::uint8_t(0);
    }
    if (h.fastest > 0)
      for (std::uint64_t p = 0; p < kPieces; ++p) {
        FieldFlow w{};
        for (std::size_t a = 0; a < 3; ++a) w.speed[a] = std::int16_t(std::lround(b.flow[p][a] / h.fastest * 32767));
        put(h.flow_at + (i * kPieces + p) * sizeof w, w);
      }
  }
  put(0, h);
  return out;
}

}  // namespace palladion::ir
