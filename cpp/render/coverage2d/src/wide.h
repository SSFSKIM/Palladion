#pragma once
#include "palladion/render/coverage2d/soft.h"

namespace palladion::render::coverage2d {
std::shared_ptr<WideCache> make_wide_cache();
struct WideRow { float x, y, z, w; };
static_assert(sizeof(WideRow) == 16);
struct WideField {
  ir::Hash name;
  std::shared_ptr<const std::vector<WideRow>> room;
  std::vector<uint64_t> most;  // of each sheet's rows in `room`, how many one probe visits at most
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
}  // namespace palladion::render::coverage2d
