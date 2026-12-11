#include "palladion/scene/hashes.h"

#include <bit>
#include <cstring>

#include <blake3.h>

namespace palladion::scene {

namespace {

static_assert(std::endian::native == std::endian::little, "the parts are written as the host stores them");
static_assert(sizeof(float) == 4 && sizeof(Vec2) == 8 && sizeof(Mat4) == 64);

/// H(domain, parts...): the parts go through a small buffer into BLAKE3, and into `tap` when
/// one is given.
class Encoder {
 public:
  Encoder(std::string_view domain, Bytes* tap) : tap_(tap) {
    if (tap_) tap_->clear();
    blake3_hasher_init(&h_);
    u64(domain.size());
    raw(domain.data(), domain.size());
  }
  Encoder& u8(std::uint8_t v) { return raw(&v, 1); }
  Encoder& u32(std::uint32_t v) { return raw(&v, 4); }
  Encoder& u64(std::uint64_t v) { return raw(&v, 8); }
  Encoder& f32(float v) { return raw(&v, 4); }
  template <std::size_t N>
  Encoder& f32s(const std::array<float, N>& v) {
    return raw(v.data(), 4 * N);
  }
  Encoder& hash(const Hash& v) { return raw(v.bytes.data(), v.bytes.size()); }
  Encoder& present(bool p) { return u8(p ? 1 : 0); }
  template <class T>
  Encoder& count(const T& v) {
    return u64(std::uint64_t(v.size()));
  }
  Encoder& raw(const void* p, std::size_t n) {
    if (n == 0) return *this;  // an empty vector's data may be null
    if (tap_) tap_->insert(tap_->end(), static_cast<const std::uint8_t*>(p), static_cast<const std::uint8_t*>(p) + n);
    if (n >= sizeof buffer_) {
      flush();
      blake3_hasher_update(&h_, p, n);
      return *this;
    }
    if (used_ + n > sizeof buffer_) flush();
    std::memcpy(buffer_ + used_, p, n);
    used_ += n;
    return *this;
  }
  Hash done() {
    flush();
    Hash out;
    blake3_hasher_finalize(&h_, out.bytes.data(), out.bytes.size());
    return out;
  }

 private:
  void flush() {
    blake3_hasher_update(&h_, buffer_, used_);
    used_ = 0;
  }
  blake3_hasher h_;
  std::uint8_t buffer_[512];
  std::size_t used_ = 0;
  Bytes* tap_;
};

}  // namespace

Hash path32_hash(std::span<const std::uint8_t> verbs, std::span<const Vec2> points, Bytes* preimage) {
  Encoder e(kPath32Domain, preimage);
  e.count(verbs).raw(verbs.data(), verbs.size());
  e.count(points).raw(points.data(), points.size() * sizeof(Vec2));
  return e.done();
}

Hash draw2_leaf(const Draw2& d, Bytes* preimage) {
  Encoder e(kDraw2Domain, preimage);
  e.u8(std::uint8_t(d.geometry.kind)).hash(d.geometry.hash).f32s(d.transform);
  e.present(d.scene_map.has_value());
  if (d.scene_map) e.f32s(*d.scene_map);
  e.u8(std::uint8_t(d.fill_rule));
  e.present(d.stroke.has_value());
  if (d.stroke) e.f32(d.stroke->width).u8(std::uint8_t(d.stroke->join)).u8(std::uint8_t(d.stroke->cap)).f32(d.stroke->miter_limit);
  e.u8(std::uint8_t(d.paint)).f32s(d.color).f32(d.opacity);
  return e.done();
}

Hash draw3_leaf(const Draw3& d, Bytes* preimage) {
  Encoder e(kDraw3Domain, preimage);
  e.u8(std::uint8_t(d.kind));
  if (d.kind == Draw3::Kind::Mesh) {
    e.hash(d.mesh);
  } else {
    const Kernel& k = d.kernel;
    e.hash(k.kernel);
    e.count(k.outputs);
    for (std::uint32_t o : k.outputs) e.u32(o);
    e.u32(k.leaf_count);
    e.count(k.params).raw(k.params.data(), 4 * k.params.size());
    e.u32(k.u_samples).u32(k.v_samples).f32s(k.domain);
  }
  e.count(d.model).raw(d.model.data(), sizeof(Mat4) * d.model.size());
  const Material& m = d.material;
  e.f32s(m.base_color).f32(m.metalness).f32(m.roughness).f32s(m.emission);
  e.u8(d.translucent ? 1 : 0).u8(std::uint8_t(d.domain)).u8(d.double_sided ? 1 : 0);
  return e.done();
}

Hash card_content_hash(std::span<const Draw2> draws, Bytes* preimage) {
  Encoder e(kCardContentDomain, preimage);
  e.count(draws);
  for (const Draw2& d : draws) e.hash(d.leaf);
  return e.done();
}

Hash card_leaf(const Card& c, Bytes* preimage) {
  Encoder e(kCardDomain, preimage);
  e.count(c.plane).raw(c.plane.data(), sizeof(Mat4) * c.plane.size());
  e.u8(std::uint8_t(c.domain)).hash(c.content ? c.content->hash : Hash{});
  return e.done();
}

Hash view_hash(const View& v, Bytes* preimage) {
  Encoder e(kViewDomain, preimage);
  e.f32s(v.background).f32s(v.frame_size).f32(v.exposure_ev100);
  e.count(v.steps);
  for (const CameraStep& s : v.steps)
    e.f32s(s.view_from_world).u8(std::uint8_t(s.projection)).f32(s.vertical_fov).f32(s.ortho_height).f32(s.near).f32(s.far);
  return e.done();
}

Hash scene3_hash(const Scene3& s, Bytes* preimage) {
  Encoder e(kScene3Domain, preimage);
  e.count(s.lights);
  for (const Light& l : s.lights) e.f32s(l.direction).f32s(l.color).f32(l.illuminance);
  e.f32s(s.environment);
  e.count(s.draws);
  for (const Draw3& d : s.draws) e.hash(d.leaf);
  e.count(s.cards);
  for (const Card& c : s.cards) e.hash(c.leaf);
  return e.done();
}

Hash overlay_step_hash(std::span<const Draw2* const> draws, Bytes* preimage) {
  Encoder e(kOverlayStepDomain, preimage);
  e.count(draws);
  for (const Draw2* d : draws) e.hash(d->leaf);
  return e.done();
}

Hash sections_digest(const Hash& view, const Hash& scene3, std::span<const Hash> overlay_steps, Bytes* preimage) {
  Encoder e(kSectionsDomain, preimage);
  e.hash(view).hash(scene3).count(overlay_steps);
  for (const Hash& h : overlay_steps) e.hash(h);
  return e.done();
}

}  // namespace palladion::scene
