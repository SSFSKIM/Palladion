#include "cloud_rows.h"

namespace palladion::scene {
namespace {
enum By : std::size_t { kPlace, kRadius, kFlat, kHeads, kTorn, kThin, kStreaks, kCame, kLives, kRises, kSpreads, kDrawn };  // cloud_columns'
static_assert(kDrawn + 1 == eval::kCloudColumns);
}  // namespace

Puffs puffs_at(const eval::RowTables& tables, const CloudPrep& cloud, const eval::RowTables::Instant& at, std::span<const std::array<float, 3>> from) {
  Puffs out;
  out.heads = cloud.heads, out.edge = cloud.edge, out.ragged = cloud.ragged, out.base = cloud.base, out.wind = cloud.wind, out.seed = cloud.seed;
  std::vector<std::uint32_t> columns;
  std::array<std::size_t, eval::kCloudColumns> first{};
  std::size_t wide = 0;
  for (std::size_t k = 0; k < eval::kCloudColumns; ++k) {
    if (cloud.columns[k] == eval::kNone) continue;
    first[k] = wide, wide += tables.width(cloud.table, cloud.columns[k]), columns.push_back(cloud.columns[k]);
  }
  out.all.reserve(tables.table(cloud.table)->rows());
  tables.each(cloud.table, columns, at, [&](std::uint32_t row, std::span<const double> v) {
    Puffs::Puff p;
    const auto has = [&](std::size_t k) { return cloud.columns[k] != eval::kNone; };
    const auto three = [&](std::size_t k, std::array<float, 3>& to) {
      if (has(k)) for (std::size_t c = 0; c < 3; ++c) to[c] = float(v[first[k] + c]);
    };
    three(kPlace, p.ball.at), three(kCame, p.ball.moved), three(kRises, p.rises), three(kSpreads, p.spreads);
    for (const auto& [k, to] : {std::pair{kRadius, &p.ball.radius}, {kFlat, &p.ball.flat}, {kHeads, &p.ball.lumps}, {kTorn, &p.ball.torn}, {kThin, &p.ball.thin}, {kStreaks, &p.ball.sheet}, {kDrawn, &p.drawn}})
      if (has(k)) *to = float(v[first[k]]);
    if (has(kLives)) for (std::size_t c = 0; c < 4; ++c) p.life[c] = float(v[first[kLives] + c]);
    if (!from.empty()) for (std::size_t c = 0; c < 3; ++c) p.ball.moved[c] = p.ball.at[c] - from[row][c];
    out.all.push_back(p);
  });
  return out;
}

std::vector<std::array<float, 3>> first_places(const eval::RowTables& tables, const CloudPrep& cloud) {
  const eval::RowTable& t = *tables.table(cloud.table);
  const std::uint32_t place = cloud.columns[kPlace];
  if (cloud.columns[kCame] != eval::kNone || !tables.stored(cloud.table, place) || !t.sampled(place)) return {};
  std::vector<std::array<float, 3>> out(t.rows());
  std::vector<char> known(t.rows(), 0);
  std::size_t left = t.rows();
  for (std::uint32_t k = 0; k < t.samples() && left; ++k)
    for (std::uint32_t r = 0; r < t.rows(); ++r) {
      std::array<double, 3> v{};
      if (known[r] || !t.there(r, {k, 0})) continue;
      t.value(place, r, {k, 0}, v);
      out[r] = {float(v[0]), float(v[1]), float(v[2])}, known[r] = 1, --left;
    }
  return out;
}

}  // namespace palladion::scene
