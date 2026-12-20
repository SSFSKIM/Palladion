// Common ordered identity and palette conversion for the two private producers.
#pragma once
#include <array>
#include <bit>
#include <compare>
#include <cstdint>
#include <stdexcept>
#include <vector>

#include "palladion/render/tier0/strips.h"
#include "palladion/scene/description.h"

namespace palladion::pq::resource {
using namespace render::tier0;

struct Signature {
  struct Key {
    ir::Hash path;
    std::array<uint32_t, 6> transform;
    schema::FillRule rule;
    auto operator<=>(const Key&) const = default;
  };
  scene::Vec2 frame_size;
  std::vector<Key> order;
  bool operator==(const Signature&) const = default;
};

struct Binding {
  using Draw2 = scene::Draw2;
  using Key = Signature::Key;
  // Direct solid paint arithmetic from overlay.cpp, then strips.cpp::prepare.
  // Re-evaluate the opaque flag, both colour encodings and the current label.
  static Paint paint(const Draw2& d) {
    const float a=d.color[3]*d.opacity;
    Paint p;
    p.entity=d.entity;
    p.flags=a==1.f ? kPaintOpaque : 0;
    for (int j=0; j<4; ++j) {
      float c=j==3 ? a : d.color[j]*a;
      p.color[j]=c==0.f ? 0.f : c;
      p.fixed[j]=to_fixed(p.color[j]);
    }
    return p;
  }

  static bool active(const Draw2* d) {
    if (!d || d->place!=scene::Place::Direct || d->stroke || d->paint!=scene::PaintKind::Solid ||
        d->geometry.kind!=scene::GeometryRef::Kind::Resource || d->geometry.path)
      throw std::invalid_argument("expected Direct Resource fills");
    return d->color[3]*d->opacity!=0.f;
  }
  static Key key(const Draw2& d) {
    return {d.geometry.hash,std::bit_cast<std::array<uint32_t,6>>(d.transform),d.fill_rule};
  }
};
}  // namespace palladion::pq::resource
