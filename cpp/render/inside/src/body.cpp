#include <algorithm>
#include <cstring>
#include <stdexcept>

#include "palladion/render/inside/shares.h"

namespace palladion::render::inside {
namespace {
using U = std::uint32_t;
/// Goes into a body's hash: another way to find shares is another body.
constexpr U kVersion = 1;
}  // namespace

std::shared_ptr<const Body> Body::of(const Skin& skin, const Stuff& stuff, U most) {
  const Places p = places_on(skin, {double(stuff.way[0]), double(stuff.way[1]), double(stuff.way[2])}, most);
  if (!p.count()) return nullptr;
  auto out = std::make_shared<Body>();
  out->vertices = U(skin.points.size());
  Head h{};
  for (std::size_t c = 0; c < 3; ++c) h.way[c] = stuff.way[c], h.color[c] = stuff.color[c];
  h.way[3] = stuff.forward, h.color[3] = p.side;
  std::ranges::copy(p.level, h.level);
  h.places = p.count(), h.triangles = U(skin.corners.size() / 3), h.mask = U(p.cells.size() - 1), h.entries = kEntries;
  std::vector<std::byte>& to = out->bytes;
  to.resize(sizeof h);
  const auto put = [&]<class T>(const std::vector<T>& v) {
    const U at = U(to.size() / 4);
    const auto bytes = std::as_bytes(std::span(v));
    to.insert(to.end(), bytes.begin(), bytes.end());
    to.resize((to.size() + 15) / 16 * 16);
    return at;
  };
  h.nodes = put(p.nodes), h.spots = put(p.spots), h.first = put(p.first), h.members = put(p.members), h.cells = put(p.cells), h.inside = put(p.inside);
  h.points = put(std::vector(skin.points.begin(), skin.points.end())), h.corners = put(std::vector(skin.corners.begin(), skin.corners.end()));
  h.rows = U(to.size() / 4);
  std::memcpy(to.data(), &h, sizeof h);
  std::vector<std::uint8_t> all(sizeof kVersion + to.size());
  std::memcpy(all.data(), &kVersion, sizeof kVersion), std::memcpy(all.data() + sizeof kVersion, to.data(), to.size());
  out->hash = ir::blake3(all);
  return out;
}

const Body& FrameData::body(const ir::Hash& hash) const {
  for (const auto& b : bodies)
    if (b->hash == hash) return *b;
  throw std::invalid_argument("engine.inside_shares: the frame has no such body");
}

}  // namespace palladion::render::inside
