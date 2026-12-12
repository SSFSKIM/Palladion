// The description's hashes (C12 N1, contract NX2; the plan's Contracts section states each
// one, and an existing domain string never changes meaning).
//
// BLAKE3-256. H(domain, parts...) hashes the domain string behind its length as 8
// little-endian bytes, then the parts in order: u8; u32 and u64 little-endian; f32 as its four
// bytes, nothing normalised; an enum or a bool as u8; a hash as its 32 bytes; opt(x) a presence
// byte and then x; vec(x) a u64 count and then the elements. L(domain, leaves) is
// H(domain, vec(leaf)).
//
// Each function takes an optional `preimage`: when given, it receives every byte hashed (the
// domain's length and text first), for the golden tests.
#pragma once
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include "palladion/scene/description.h"

namespace palladion::scene {

using Bytes = std::vector<std::uint8_t>;

inline constexpr std::string_view kPath32Domain = "palladion.scene.path32.v1";
inline constexpr std::string_view kDraw2Domain = "palladion.scene.draw2.v1";
inline constexpr std::string_view kDraw3Domain = "palladion.scene.draw3.v1";
inline constexpr std::string_view kCardContentDomain = "palladion.scene.card-content.v1";
inline constexpr std::string_view kCardDomain = "palladion.scene.card.v1";
inline constexpr std::string_view kViewDomain = "palladion.scene.view.v1";
inline constexpr std::string_view kScene3Domain = "palladion.scene.scene3.v1";
inline constexpr std::string_view kOverlayStepDomain = "palladion.scene.overlay-step.v1";
inline constexpr std::string_view kSectionsDomain = "palladion.scene.sections.v1";

/// H("palladion.scene.path32.v1", vec(u8 verb), vec(f32 x, f32 y)).
Hash path32_hash(std::span<const std::uint8_t> verbs, std::span<const Vec2> points, Bytes* preimage = nullptr);

/// H("palladion.scene.draw2.v1", u8 kind, hash, f32x6 transform, opt(f32x6 scene_map),
///   u8 fill_rule, opt(f32 width, u8 join, u8 cap, f32 miter_limit), u8 paint kind,
///   f32x4 color, f32 opacity). The geometry's hash is taken as stored.
Hash draw2_leaf(const Draw2& d, Bytes* preimage = nullptr);

/// H("palladion.scene.draw3.v1", u8 kind, then the mesh's hash, or the kernel's hash,
///   vec(u32 output), u32 leaf_count, vec(f32 param), u32 u_samples, u32 v_samples,
///   f32x4 domain; then vec(f32x16 model), f32x4 base_color, f32 metalness, f32 roughness,
///   f32x3 emission, u8 translucent, u8 domain, u8 double_sided). A mesh contributes its
///   hash alone; the kernel's fields follow only a kernel's hash.
Hash draw3_leaf(const Draw3& d, Bytes* preimage = nullptr);

/// L("palladion.scene.card-content.v1", its Draw2 leaves in paint order), from the leaves as
/// stored.
Hash card_content_hash(std::span<const Draw2> draws, Bytes* preimage = nullptr);

/// H("palladion.scene.card.v1", vec(f32x16 plane), u8 domain, content), the content's hash as
/// stored.
Hash card_leaf(const Card& c, Bytes* preimage = nullptr);

/// H("palladion.scene.view.v1", f32x3 background, f32x2 frame_size, f32 exposure_ev100,
///   vec(f32x16 view_from_world, u8 projection, f32 vertical_fov, f32 ortho_height, f32 near,
///   f32 far)).
Hash view_hash(const View& v, Bytes* preimage = nullptr);

/// H("palladion.scene.scene3.v1", vec(f32x3 direction, f32x3 color, f32 illuminance),
///   f32x3 environment, vec(Draw3 leaf), vec(Card leaf)), from the leaves as stored.
Hash scene3_hash(const Scene3& s, Bytes* preimage = nullptr);

/// L("palladion.scene.overlay-step.v1", its Draw2 leaves in resolved paint order), from the
/// leaves as stored.
Hash overlay_step_hash(std::span<const Draw2* const> draws, Bytes* preimage = nullptr);

/// H("palladion.scene.sections.v1", view, 3D, vec(overlay step)).
Hash sections_digest(const Hash& view, const Hash& scene3, std::span<const Hash> overlay_steps,
                     Bytes* preimage = nullptr);

}  // namespace palladion::scene
