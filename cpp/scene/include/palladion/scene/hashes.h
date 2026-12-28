// The description's hashes (C12 N1, contract NX2; the plan's Contracts section states each
// one, and an existing domain string never changes meaning).
//
// BLAKE3-256. H(domain, parts...) hashes the domain string behind its length as 8
// little-endian bytes, then the parts in order: u8; u32 and u64 little-endian; f32 as its four
// bytes, nothing normalised; an enum or a bool as u8; a hash as its 32 bytes; opt(x) a presence
// byte and then x; vec(x) a u64 count and then the elements. Every list of leaves that grows
// with the scene is hashed in two levels by position (from M3, the composite's 4.4):
// L2(domain, leaves) is H(domain, u64 leaf count, vec(group hash)), the leaves cut into groups
// of kLeafGroup by their position in the list (the last group may be short, an empty list has no
// group), a group's hash H("palladion.scene.leaf-group.v1", vec(leaf)). It is a function of the
// list alone. The flat form of M1 and M2, L(domain, leaves) = H(domain, vec(leaf)), keeps its v1
// strings, which are never reused.
//
// From M3b (D18) a list of Draw2 records has no hash per record: its leaves are four records each
// (leaf4.h), Q(records), and the list's hash is L2 over them. A record's encoding is the parts of
// draw2.v2 below without the domain; draw2_hash is the hash of one draw, a function a consumer may
// call, stored nowhere.
//
// Each function takes an optional `preimage`: when given, it receives every byte hashed (the
// domain's length and text first), for the golden tests.
#pragma once
#include <algorithm>
#include <memory>
#include <optional>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include "palladion/scene/description.h"
#include "palladion/scene/encoder.h"

namespace palladion::scene {

using Bytes = std::vector<std::uint8_t>;

inline constexpr std::string_view kPath32Domain = "palladion.scene.path32.v1";
inline constexpr std::string_view kDraw2Domain = "palladion.scene.draw2.v2";
inline constexpr std::string_view kStopListDomain = "palladion.scene.stop-list.v1";
inline constexpr std::string_view kPictureContentDomain = "palladion.scene.picture-content.v1";
inline constexpr std::string_view kSoftPictureDomain = "palladion.scene.soft-picture.v1";
inline constexpr std::string_view kDraw3Domain = "palladion.scene.draw3.v2";
inline constexpr std::string_view kRun3Domain = "palladion.scene.run3.v1";
inline constexpr std::string_view kCardContentDomain = "palladion.scene.card-content.v3";
inline constexpr std::string_view kCardGroupsDomain = "palladion.scene.card-groups.v1";
inline constexpr std::string_view kCardDomain = "palladion.scene.card.v1";
inline constexpr std::string_view kViewDomain = "palladion.scene.view.v1";
inline constexpr std::string_view kScene3Domain = "palladion.scene.scene3.v3";
inline constexpr std::string_view kLightStepDomain = "palladion.scene.light-step.v1";
inline constexpr std::string_view kDrawLampsDomain = "palladion.scene.draw-lamps.v1";
inline constexpr std::string_view kDensitiesDomain = "palladion.scene.densities.v1";
inline constexpr std::string_view kCloudDomain = "palladion.scene.cloud.v1";
inline constexpr std::string_view kCloudsDomain = "palladion.scene.clouds.v1";
inline constexpr std::string_view kCloudsLightDomain = "palladion.scene.clouds-light.v2";
inline constexpr std::string_view kDensityDomain = "palladion.scene.density.v1";
inline constexpr std::string_view kCloudShapesDomain = "palladion.scene.cloud-shapes.v1";
inline constexpr std::string_view kLinesDomain = "palladion.scene.lines.v1";
inline constexpr std::string_view kAirExposureDomain = "palladion.scene.air-exposure.v1";
inline constexpr std::string_view kDraw3ListDomain = "palladion.scene.draw3-list.v2";
inline constexpr std::string_view kCardListDomain = "palladion.scene.card-list.v1";
inline constexpr std::string_view kOverlayStepDomain = "palladion.scene.overlay-step.v3";
inline constexpr std::string_view kDraw2ListDomain = "palladion.scene.draw2-list.v1";
inline constexpr std::string_view kAroundDomain = "palladion.scene.around.v1";
inline constexpr std::string_view kLitAroundDomain = "palladion.scene.sections-around.v1";
inline constexpr std::string_view kWalkedDomain = "palladion.scene.walked.v1";
inline constexpr std::string_view kSectionsWalkedDomain = "palladion.scene.sections-walked.v1";
inline constexpr std::string_view kSeenLayerDomain = "palladion.scene.seen-layer.v1";
inline constexpr std::string_view kSectionsDomain = "palladion.scene.sections.v1";
inline constexpr std::string_view kShaderProgramDomain = "palladion.scene.shader-program.v1";
inline constexpr std::string_view kShaderSeedDomain = "palladion.scene.shader-seed.v2";
inline constexpr std::string_view kFieldSampleDomain = "palladion.scene.field-sample.v1";
inline constexpr std::string_view kMadeFieldDomain = "palladion.scene.made-field.v1";
inline constexpr std::string_view kShaderCallDomain = "palladion.scene.shader-call.v1";
inline constexpr std::string_view kFinishDomain = "palladion.scene.finish.v2";
inline constexpr std::string_view kLeafGroupDomain = "palladion.scene.leaf-group.v1";
inline constexpr std::string_view kLeafPieceDomain = "palladion.scene.leaf-piece.v1";

/// L2's group: this many leaves by position in the list (16 KiB of leaf hashes, one whole piece
/// for the encoder). The contract's one value; the `group` arguments below exist to measure
/// others and are never given in a description.
inline constexpr std::size_t kLeafGroup = 512;
static_assert(kLeafGroup * sizeof(Hash) == 16 * BLAKE3_CHUNK_LEN, "a group's leaves are BLAKE3's widest SIMD batch");

/// The number of groups of a list of `leaves`.
constexpr std::size_t leaf_groups(std::size_t leaves, std::size_t group = kLeafGroup) {
  return (leaves + group - 1) / group;
}

/// H("palladion.scene.leaf-group.v1", vec(leaf)) over the group's leaves: leaf(i) for i in
/// [first, first + count).
template <class LeafAt>
Hash leaf_group_hash(std::size_t first, std::size_t count, LeafAt&& leaf, Bytes* preimage = nullptr) {
  Encoder e(kLeafGroupDomain, preimage);
  e.u64(count);
  for (std::size_t i = first; i < first + count; ++i) e.hash(leaf(i));
  return e.done();
}

/// The same hash over leaves held together, as one part (the Encoder hands it to BLAKE3 whole).
inline Hash leaf_group_hash(std::span<const Hash> leaves, Bytes* preimage = nullptr) {
  Encoder e(kLeafGroupDomain, preimage);
  e.u64(leaves.size()).hashes(leaves);
  return e.done();
}

/// H(domain, u64 leaf count, vec(group hash)): L2's root over its groups' hashes.
Hash list_root(std::string_view domain, std::uint64_t leaves, std::span<const Hash> groups, Bytes* preimage = nullptr);

/// L2(domain, leaves) from scratch: leaf(i) for i < count. `group` is kLeafGroup but to measure.
template <class LeafAt>
Hash list2_hash(std::string_view domain, std::size_t count, LeafAt&& leaf, Bytes* preimage = nullptr,
                std::size_t group = kLeafGroup) {
  std::vector<Hash> groups(leaf_groups(count, group));
  for (std::size_t g = 0; g < groups.size(); ++g)
    groups[g] = leaf_group_hash(g * group, std::min(group, count - g * group), leaf);
  return list_root(domain, count, groups, preimage);
}

/// C(domain, leaves), for a list put together from stretches that are made apart (the 3D draws, in runs): the list is cut
/// after every leaf that ends_piece, one in 128 by chance, and what lies between two cuts is a piece. It is H(domain,
/// u64 leaf count, vec(piece hash)), and a piece's hash H("palladion.scene.leaf-piece.v1", its leaves one after another).
/// Where a list is cut follows from its leaves, so C is a function of the list whatever the stretches were, an edit moves
/// only the pieces that it touches, and a stretch can keep the pieces that lie whole in it.
inline bool ends_piece(const Hash& leaf) { return (leaf.bytes[0] & 127) == 0; }
class PieceList {
 public:
  void add(std::span<const Hash> leaves);
  void add(const LeafStretch& s);
  Hash done(std::string_view domain, Bytes* preimage = nullptr);

 private:
  void end_piece(std::span<const Hash> leaves);
  std::vector<Hash> open_;  // the leaves since the last cut
  std::vector<Hash> pieces_;
  std::uint64_t count_ = 0;
};
/// Makes the pieces that lie whole in the stretch.
void make_pieces(LeafStretch& s);

/// H("palladion.scene.path32.v1", vec(u8 verb), vec(f32 x, f32 y)).
Hash path32_hash(std::span<const std::uint8_t> verbs, std::span<const Vec2> points, Bytes* preimage = nullptr,
                 std::span<const float> widths = {});  // which are in it only where there are any

/// A Draw2's encoding (draw2.v2's parts, no domain): u8 kind, hash, u8 place, then for place 0
/// (direct) f32x6 transform, for 1 (in view) f64x6 placement, for 2 (own) f32x6 transform and
/// f32x6 scene_map; then u8 rule_byte (leaf4.h), opt(width, u8 join, u8 cap, f32 miter_limit), the width an
/// f32 for places 0 and 2 and for place 1 the width in view as an f64; u8 paint_byte (leaf4.h), f32x4
/// color, f32 opacity and, where the paint's byte says so, f32 brightness; under a gradient with a grain that one's hash after its numbers; under a picture then its hash, u8 picture_byte (leaf4.h), f64x6 place and, of a kept one, f32 kept;
/// under a field or a form its hash; of a soft edge its hash; where the paint lies at rest the hash of that. Written part by part by the Encoder: the definition the direct-store
/// encoder (leaf4.h encode_draw2) is held to.
Bytes draw2_encoding(const Draw2& d);
/// A list of stops: its interpolation, whether premultiplied, and each stop's place and colour.
Hash stop_list_hash(const StopList& l, Bytes* preimage = nullptr);
/// A content: its groups as a step has them, and its draws' list. A blurred picture: its content's hash, sigma, light and
/// whether it is its alpha alone.
Hash picture_content_hash(const PictureContent& c, Bytes* preimage = nullptr);
Hash soft_picture_hash(const SoftPicture& p, Bytes* preimage = nullptr);
/// The hash of one draw, H("palladion.scene.draw2.v2", its encoding): made when asked, stored
/// nowhere. The geometry's hash is taken as stored.
Hash draw2_hash(const Draw2& d, Bytes* preimage = nullptr);

/// H("palladion.scene.draw3.v2", u8 kind, then the mesh's hash, or the kernel's hash,
///   vec(u32 output), u32 leaf_count, vec(f32 param), u32 u_samples, u32 v_samples,
///   f32x4 domain, or of a shape its mesh's hash, vec(its samples' SHA-256), vec(u32 from, u32 to, f32 share), those of its
///   middle, f32 step, u8 carried, f32 uv_area (not `rest`, which no pixel tells, or a new first sample would make all frames new); then vec(f32x16 turn, f64x3 at), f32x4 base_color, f32 metalness, f32 roughness,
///   f32x3 emission, u8 translucent, u8 domain, u8 (1 double_sided, 2 casts_shadows, 4 a colour by value, 8 images on
///   it, 16 glass, 32 lines, 64 colours at its vertices, 128 copies); of a colour by value, u8 value, f32 low, f32 high, its stops'
///   hash, f32 share and, by a formula or a shape's value, the u32 output that it is; of images, their u64 count, f32 cut and, of each, u8
///   kind, the image's hash, u8 wrap_u, u8 wrap_v, u8 uv_set, u8 pixelated, u8 alpha, f32 strength, f32x6 to_image; of
///   lines, u32 u, u32 v, f32x4 color, f32 width, f32x2 part; of a shader, its hash (u8 domain has then 2 added); where it isn't 1,
///   f32 specular (u8 domain has then 4 added), and f32 throws (8); of layers, the f32x8 of SurfaceLayers (16); of copies, their places' hash (eval RowWork), u32 child,
///   vec(f32x16 below), u8 whether they have looks and, if so, those' hash and u32x4 own; then zeros until the domain and
///   all of this fill whole 64-byte blocks, which lets many be hashed
///   side by side). A mesh contributes its hash alone; the kernel's fields follow only a kernel's hash.
Hash draw3_hash(const Draw3& d, Bytes* preimage = nullptr);
/// The length of that preimage, and the preimage itself at `out`.
std::size_t draw3_length(const Draw3& d);
void put_draw3(const Draw3& d, std::uint8_t* out);

/// H("palladion.scene.run3.v1", vec(draw's hash)), as stored.
Hash run3_hash(std::span<const Hash> draws, Bytes* preimage = nullptr);

/// L2("palladion.scene.card-content.v3", Q(its records in paint order)); with groups,
/// H("palladion.scene.card-groups.v1", vec(the groups as an overlay step's), that).
Hash card_content_hash(std::span<const Draw2> draws, std::span<const DrawGroup> groups = {}, Bytes* preimage = nullptr);

/// H("palladion.scene.card.v1", vec(f32x16 plane), u8 domain, content), and u8 1 where it is `still`; the content's hash as
/// stored. Of a layer then u8 2, f32 opacity, f32 brightness, u8 blend, f32 nearest, u32 rank,
/// u32 ground.
Hash card_leaf(const Card& c, Bytes* preimage = nullptr);

/// H("palladion.scene.view.v1", f32x3 background, f32x2 frame_size, f32 exposure_ev100,
///   vec(f32x16 view_from_world, u8 projection, f32 vertical_fov, f32 ortho_height, f32 near,
///   f32 far)), and where one of its steps has a lens (CameraStep::lens), of each f32x2 shift, f32 aperture, f32 focus. The
/// look is not in it (sections_digest).
Hash view_hash(const View& v, Bytes* preimage = nullptr);

/// H("palladion.scene.scene3.v3", vec(f32x3 direction, f32x3 color, f32 illuminance),
///   f32x3 environment, f64x3 origin, C("palladion.scene.draw3-list.v2", the draws' hashes),
///   L2("palladion.scene.card-list.v1", Card leaves)), from the hashes as stored. The lights
///   and the environment are those of the first step; where there is more to its light than suns of the
///   usual kind and one even sky, all of them still, vec(light_step_hash) over the steps follows; where there are
///   densities, densities_hash; where there are lines, lines_hash; where Scene3::air_exposure isn't 1,
///   H("palladion.scene.air-exposure.v1", f32 of it); and where not every lamp has to do with every draw,
///   H("palladion.scene.draw-lamps.v1", vec(u64 lights, u64 casts), vec(u16 Scene3::lamps_of)).
Hash scene3_hash(const Scene3& s, Bytes* preimage = nullptr);

/// H("palladion.scene.densities.v1", u8 Scene3::air_look, vec(u8 kind, u8 covers, u8 domain, f32x3 color, f32 amount, f32x2 shape, vec(f32x16
///   turn, f64x3 at))): light and mist in the air, in the scene's order.
Hash cloud_hash(const Cloud&, Bytes* preimage = nullptr);
/// Of the frame's clouds: all that a walk through them reads but the camera.
Hash clouds_hash(const Scene3&);
/// Of the light in those that are lit, at a step of the shutter: from the same clouds under the same lamps, wherever the camera
/// is; and where suns alone light them, wherever they are.
Hash clouds_light_hash(const Scene3&, std::size_t step);
/// Of one of the frame's densities, as a view sees it.
Hash density_hash(const Scene3&, const Density&);
/// Of their shapes alone (Cloud::hash), in order.
Hash cloud_shapes_hash(const Scene3&);
Hash densities_hash(std::span<const Density> all, schema::Look look, Bytes* preimage = nullptr);

/// H("palladion.scene.lines.v1", u8 Scene3::air_look, vec(hash32 places, u8 whether it has looks, if so their hash32, u32x9 values,
///   f64x3 origin, u8 color_width, u8 color_encoded, u32 rows, u8 dots, u8 closed, u8 covers, u8 in_space, u8 cap, u8 domain, f32x3 color,
///   f32 opacity, f32 width, f32 most_smear, f32 blur, vec(f32x16 turn, f64x3 at), vec(f32x2 part), u8 whether it is copied, if so
///   hash32 its places, u32 child, vec(f32x16 below))): lines in space, in the scene's order.
Hash lines_hash(std::span<const Lines> all, schema::Look look, Bytes* preimage = nullptr);

/// H("palladion.scene.light-step.v1", vec(u8 kind, f32 angular_size, f32 width, f32 height, u8 two_sided, u8 casts_shadows, f32x3
///   direction, f32x16 place, f32x3 color, f32 strength, where they aren't both 1 the letters "parts", f32 specular and f32
///   diffuse, and of a Ball f32x3 at, f32 radius, f32 angle, f32 softness,
///   vec(u32 stands_in)), f32x9 sky, f32x3 fill, where what is mirrored of them is another light the letters "sky apart" and f32x9,
///   "fill apart" and f32x3, and where the surfaces send light on the places' count, f32 near and of each
///   f32x3 place, f32 reach and f32x15 what it has, and of a sky's picture where it has one its 7 letters "picture", its hash,
///   u8 seen, vec(f32x5 cap) and f32x12 its value): the light at one shutter step, by the values it has there and not by their
///   places among the frame's, so that two steps' are equal exactly when their light is.
Hash light_step_hash(const Scene3& s, std::size_t step, Bytes* preimage = nullptr);

/// An overlay step's list, L2("palladion.scene.draw2-list.v1", Q(its records in resolved paint
/// order)), from scratch (a worker's writer rehashes only the groups that changed, and its
/// self-check compares that with this).
Hash overlay_list_hash(std::span<const Draw2* const> draws, Bytes* preimage = nullptr);
/// H("palladion.scene.overlay-step.v3", opt(f64x6 group transform, f64 group stroke scale),
///   list): the step's hash over its header and its list's hash.
/// `base`, `groups`, `over_scene` and `above` (OverlayStep) add to the bytes only where they are present.
Hash overlay_step_hash(const std::optional<OverlayHeader>& header, const Hash& list, Bytes* preimage = nullptr,
                       const std::optional<Vec3>& base = std::nullopt, std::span<const DrawGroup> groups = {}, bool over_scene = false, bool above = false);

/// H("palladion.scene.seen-layer.v1", the content's hash as stored, vec(f64x6 transform, f64 stroke scale), f32 z,
///   f32 blur, f32 opacity, f32 brightness, u8 blend), and where it has a rank u32 rank, u32 ground, f32x2 ends.
/// Of one that is a card (SeenLayer::leans), a hash of zeros and an empty vector.
Hash seen_layer_hash(const SeenLayer& l, Bytes* preimage = nullptr);

/// H("palladion.scene.shader-program.v1", source, u64-counted type name, module, u64-counted compiler, and
/// `formulas` where it is not zero): what decides the
/// pixels of a shader's code. `source` is its ShaderSource resource's hash, `module` that of palladion.shader as it was
/// compiled with. `formulas` is Shader.formula_key. Not in it: the code, which differs by target, and what the engine wrote round it (Baked.shader_build).
Hash shader_program_hash(const Hash& source, std::string_view type_name, const Hash& module, std::string_view compiler,
                         const Hash& formulas = {}, Bytes* preimage = nullptr);
/// H("palladion.scene.field-sample.v1", values, u8 bits, u8 width, u32x3 counts, u32 across): a sample of a field as it lies in
/// a texture. `values` is the hash of its numbers.
Hash field_sample_hash(const FieldSample& sample, const Hash& values, Bytes* preimage = nullptr);
/// H("palladion.scene.made-field.v1", the maker's call, u8 kind, f32x4 least, f32x4 greatest).
Hash made_field_hash(const MadeField& field, Bytes* preimage = nullptr);
/// The first four bytes, little-endian, of H("palladion.scene.shader-seed.v2", u64-counted type name): neither a change to the module
/// nor an author's to the text moves the grain of a film.
std::uint32_t shader_seed(std::string_view type_name, Bytes* preimage = nullptr);
/// H("palladion.scene.shader-call.v1", u8 point, program, vec(u32 value), vec(u8 1 and the call or the made field, or u8 0 and the image or the field's sample),
///   vec(u8 smooth, u8 u, u8 v)); a DataTexel's then u8 format, u32 width, u32 height; a FrameFilter's u8 reach_unit, f32
///   reach. The seed follows from the program's own parts, and is not in it.
/// By what it is of: an image's, a field's sample's or that of what makes it.
inline Hash texture_hash(const FrameTexture& t) { return t.made ? t.made->hash : t.field ? t.field->hash : t.sample ? t.sample->hash : t.image; }
Hash shader_call_hash(const ShaderCall& c, Bytes* preimage = nullptr);

/// H("palladion.scene.finish.v2", f32 bloom, f32 bloom_from, f32 halation, f32 contrast, f32 contrast_around, f32 saturation,
///   f32x3 tint_darks, f32x3 tint_lights, f32 grain, f32 exposure, f32 glare, f32 vignette, u64 time, u8 0, or u8 1 and the step of what lies over it).
Hash finish_hash(const Finish& f, Bytes* preimage = nullptr);

/// H("palladion.scene.sections.v1", view, 3D, vec(overlay step)), and u8 look where it is not Film or anything follows;
/// then vec(shader call) where there is anything after it, vec(seen layer) where there are layers in the world, and where
/// there is a finish or the mark, u8 above_white and u8 0, or u8 1 and the finish. (By their lengths the two are told apart.)
Hash sections_digest(const Hash& view, const Hash& scene3, std::span<const Hash> overlay_steps,
                     Bytes* preimage = nullptr, schema::Look look = schema::Look::Film,
                     std::span<const std::shared_ptr<const ShaderCall>> effects = {}, std::span<const SeenLayer> world = {},
                     const Finish* finish = nullptr, bool above_white = false);

/// H("palladion.scene.around.v1", vec(key view's digest, f32x3 origin), f32 weight, vec(u8 still), f32 reach,
/// vec(u32 draw, f32x3 lo, f32x3 hi, f32 loose)).
Hash around_hash(const Around& a, Bytes* preimage = nullptr);
/// Of a frame with an Around: H("palladion.scene.sections-around.v1", sections_digest, around_hash).
Hash digest_with(const Hash& sections, const Around& a, Bytes* preimage = nullptr);
/// H("palladion.scene.walked.v1", vec(a moment's digest), vec(f32 how far on)).
Hash walked_hash(const Walked& w, Bytes* preimage = nullptr);
/// Of a frame with a Walked, after the light from all round: H("palladion.scene.sections-walked.v1", what the digest was, walked_hash).
Hash digest_with(const Hash& sections, const Walked& w, Bytes* preimage = nullptr);

}  // namespace palladion::scene
