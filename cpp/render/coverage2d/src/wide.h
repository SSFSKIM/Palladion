#pragma once
#include "palladion/render/coverage2d/soft.h"

namespace palladion::render::coverage2d {
std::shared_ptr<WideCache> make_wide_cache();
struct WideRow { float x, y, z, w; };
// To so many cells of a sheet a probe looks past at 16 angles for the sky that they take, then at one: a cell asks for them that
// fills .012 of what is seen, and those of one sheet never overlap, so there are no more than 1 / .012, and some for rounding.
inline constexpr uint32_t kWideLooks = 90;
static_assert(sizeof(WideRow) == 16);
struct WideField {
  ir::Hash name;
  std::shared_ptr<const std::vector<WideRow>> room;
  std::vector<uint64_t> most;  // of each sheet's rows in `room`, how many one probe visits at most, which its gather is held to
  std::vector<WideRow> input;
  std::array<uint32_t,8> header;
  uint32_t sites() const { return header[7]; }
  size_t words() const { return 8 + sites()*header[6]; }
  const uint32_t* read() const;  // on the CPU only
 private:
  mutable std::once_flag once_;
  mutable std::vector<uint32_t> data_;
};
std::shared_ptr<const WideField> wide_field(const scene::FormUse& f, const scene::Affine2d& back, const std::array<double,4>& box,
                const CpuResources& resources, SoftStore& store);
// For tests. `solves`: so far, a room once for all that it lights; `working`: rooms being solved, which no limit reaches; the others
// are kept now, and `room_bytes` has the rows that a room's fields share with it.
struct WideKept {
  uint64_t solves;
  std::size_t working, rooms, room_bytes, fields, field_bytes;
};
WideKept wide_kept(SoftStore& store);
void wide_limits(SoftStore& store, std::size_t rooms, std::size_t fields);  // in bytes
}  // namespace palladion::render::coverage2d
