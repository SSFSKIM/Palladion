#include "palladion/scene/rest.h"

#include <algorithm>
#include <stdexcept>

namespace palladion::scene {

Hash rest_net_hash(const RestNet& n, Bytes* preimage) {
  Encoder e(kRestNetDomain, preimage);
  e.count(n.places).raw(n.places.data(), n.places.size() * sizeof(Vec2));
  e.count(n.triangles).raw(n.triangles.data(), n.triangles.size() * 4);
  return e.done();
}

Hash rest_hash(const Rest& r, Bytes* preimage) {
  Encoder e(kRestDomain, preimage);
  e.hash(r.net ? r.net->hash : Hash{}).count(r.corners).raw(r.corners.data(), r.corners.size() * sizeof(Vec2)).raw(r.place.data(), sizeof r.place);
  return e.done();
}

Hash field_hash(const FieldUse& f, Bytes* preimage) {
  Encoder e(kFieldDomain, preimage);
  const auto real = [&](double v) { e.raw(&v, sizeof v); };
  e.hash(f.stops ? f.stops->hash : Hash{});
  real(f.from), real(f.to);
  e.raw(f.place.data(), sizeof f.place);
  real(f.width), real(f.height), real(f.offset), real(f.softness);
  e.count(f.sets);
  for (const FieldSet& s : f.sets) {
    e.hash(s.picture).u8(s.distance).u8(s.softness);
    real(s.weight), real(s.low), real(s.high), real(s.softness_high);
  }
  e.u8(f.keeps_width).hash(f.grain);
  if (!f.grain.is_zero()) e.raw(f.grain_place.data(), sizeof f.grain_place), real(f.grain_strength);
  return e.done();
}

std::shared_ptr<const RestNet> make_rest_net(std::vector<Vec2> places, std::vector<std::uint32_t> triangles) {
  if (triangles.size() % 3 != 0 || std::ranges::any_of(triangles, [&](std::uint32_t v) { return v >= places.size(); }))
    throw std::invalid_argument("a net at rest whose triangles name corners it does not have");
  auto n = std::make_shared<RestNet>(RestNet{std::move(places), std::move(triangles), {}});
  n->hash = rest_net_hash(*n);
  return n;
}

std::shared_ptr<const Rest> make_rest(std::shared_ptr<const RestNet> net, std::vector<Vec2> corners, const Affine2d& place) {
  if (!net || corners.size() != net->places.size()) throw std::invalid_argument("a net with another number of corners than it has at rest");
  auto r = std::make_shared<Rest>(Rest{std::move(net), std::move(corners), place, {}});
  r->hash = rest_hash(*r);
  return r;
}

std::shared_ptr<const FieldUse> make_field(FieldUse field) {
  std::erase_if(field.sets, [](const FieldSet& s) { return s.weight == 0; });
  if (field.grain_strength == 0) field.grain = {};
  field.hash = field_hash(field);
  return std::make_shared<const FieldUse>(std::move(field));
}

}  // namespace palladion::scene
