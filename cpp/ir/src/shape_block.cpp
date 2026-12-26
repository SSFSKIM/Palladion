#include "palladion/ir/shape_block.h"

#include <algorithm>

namespace palladion::ir {

std::optional<ShapeHead> shape_head(std::span<const std::uint8_t> bytes, std::uint64_t file, std::string& why) {
  const auto refuse = [&](std::string what) {
    why = std::move(what);
    return std::nullopt;
  };
  if (bytes.size() < sizeof(ShapeHead)) return refuse("is shorter than its head");
  ShapeHead h;
  std::memcpy(&h, bytes.data(), sizeof h);
  if (std::memcmp(h.magic, kShapeMagic, sizeof h.magic) != 0) return refuse("is no palladion.shape/1");
  if (h.bytes != file) return refuse("says " + std::to_string(h.bytes) + " bytes and has " + std::to_string(file));
  if (h.places < PlaceForm::Groups || h.places > PlaceForm::Floats || h.speeds > SpeedForm::Floats || h.normals > NormalForm::Octahedral ||
      h.value_form > ValueForm::Words || h.values > kMostShapeValues || (h.values != 0) != (h.value_form != ValueForm::None))
    return refuse("has a stream of no form there is");
  const std::uint64_t n = h.points, groups = (n + kShapeGroup - 1) / kShapeGroup;
  if (n == 0) return refuse("has no points");
  const bool grouped = h.places == PlaceForm::Groups || h.speeds == SpeedForm::Groups;
  const auto inside = [&](std::uint64_t at, std::uint64_t each_or_all, bool there) {
    if (!there) return at == 0;
    return at >= sizeof(ShapeHead) && at % 256 == 0 && at <= file && each_or_all <= file - at;
  };
  if (!inside(h.groups_at, groups * sizeof(ShapeGroup), grouped) || !inside(h.places_at, n * (h.places == PlaceForm::Groups ? 6 : 12), true) ||
      !inside(h.speeds_at, n * (h.speeds == SpeedForm::Groups ? 4 : 12), h.speeds != SpeedForm::None) ||
      !inside(h.normals_at, n * 4, h.normals != NormalForm::None) || !inside(h.values_at, n * h.values * std::uint32_t(h.value_form), h.values != 0) || file % 4 != 0)
    return refuse("has a stream that does not lie in it");
  return h;
}

ShapePoint shape_point(const ShapeHead& h, const std::uint8_t* bytes, std::uint32_t point) {
  const auto read = [&]<class T>(T& to, std::uint64_t at) { std::memcpy(&to, bytes + at, sizeof to); };
  ShapePoint out;
  ShapeGroup g{};
  if (h.groups_at) read(g, h.groups_at + point / kShapeGroup * sizeof g);
  if (h.places == PlaceForm::Groups) {
    std::array<std::uint16_t, 3> n;
    read(n, h.places_at + 6ull * point);
    for (int a = 0; a < 3; ++a) out.place[a] = g.low[a] + float(n[a]) * g.step;
  } else {
    read(out.place, h.places_at + 12ull * point);
  }
  if (h.speeds == SpeedForm::Groups) {
    std::uint32_t n;
    read(n, h.speeds_at + 4ull * point);
    out.speed = {g.middle[0] + (float(n & 2047) - 1024) * g.speed_step, g.middle[1] + (float(n >> 11 & 2047) - 1024) * g.speed_step,
                 g.middle[2] + 2 * (float(n >> 22) - 512) * g.speed_step};
  } else if (h.speeds == SpeedForm::Floats) {
    read(out.speed, h.speeds_at + 12ull * point);
  }
  for (std::uint32_t k = 0; k < h.values; ++k) {
    std::uint32_t n = 0;
    const std::uint32_t each = std::uint32_t(h.value_form);
    std::memcpy(&n, bytes + h.values_at + (std::uint64_t(point) * h.values + k) * each, each);
    out.values[k] = h.value_low[k] + float(n) / float(each == 1 ? 255 : 65535) * (h.value_high[k] - h.value_low[k]);
  }
  return out;
}

}  // namespace palladion::ir
