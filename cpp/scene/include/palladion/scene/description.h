// The frame description (C12 N1, contract NX1): one frame's draws in resolved paint order,
// each a record of a geometry reference and its values, with a hash on every record and
// every section (NX2, hashes.h). The renderer's input on the new path; the snapshot stays the
// oracle's form, and the two convert both ways (bridge.h).
//
// Field for field it is a FrameSnapshot (cpp/ir/schema/snapshot.fbs) with three differences:
// a draw's geometry is a reference by content hash (a PathData resource by its package hash,
// or a generated Path32 by its own); every record and section carries its hash; entity ids sit
// beside the records and enter no hash. Every one-encoding rule of the snapshot's header holds
// of it (validate_description).
//
// Sections: the view; the 3D scene; one content section per in-world card; one overlay section
// per shutter step. A boundary is semantic, never a grouping the engine chose.
//
// Ownership (the pin of the plan's D7): a description is immutable and holds shared ownership
// of everything it references: its sections, the record blocks its overlay steps point into,
// every generated Path32, and whatever its producer pins (`pins`: the opened scene). Holding the
// description is the pin; a consumer holds it until its frame completes.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "palladion/ir/diagnostics.h"
#include "palladion/ir/hash.h"
#include "palladion/ir/schema.h"

namespace palladion::scene {

using ir::Hash;
using Vec2 = std::array<float, 2>;
using Vec3 = std::array<float, 3>;
using Vec4 = std::array<float, 4>;
/// [a b c d e f]: x' = a x + c y + e, y' = b x + d y + f (common.fbs Affine2f).
using Affine2 = std::array<float, 6>;
/// Column-major 4x4 (common.fbs Mat4f).
using Mat4 = std::array<float, 16>;

/// Path data in local float32 coordinates: a generated output (a plot, a trimmed resource),
/// named by `hash` (path32_hash of its verbs and points).
struct Path32 {
  std::vector<std::uint8_t> verbs;  // schema::PathVerb
  std::vector<Vec2> points;
  Hash hash;
};

/// A Path32 with its hash.
std::shared_ptr<const Path32> make_path32(std::vector<std::uint8_t> verbs, std::vector<Vec2> points);

/// A 2D draw's geometry: a PathData resource of the package by its package hash, or a
/// generated Path32 by its hash (`path` then holds it; a resource holds no path).
struct GeometryRef {
  enum class Kind : std::uint8_t { Resource = 0, Generated = 1 };
  Kind kind = Kind::Resource;
  Hash hash;
  std::shared_ptr<const Path32> path;

  static GeometryRef resource(const Hash& h) { return {Kind::Resource, h, nullptr}; }
  static GeometryRef generated(std::shared_ptr<const Path32> p) {
    const Hash h = p->hash;
    return {Kind::Generated, h, std::move(p)};
  }
};

struct Stroke {
  float width = 0;
  schema::LineJoin join = schema::LineJoin::Miter;
  schema::LineCap cap = schema::LineCap::Butt;
  float miter_limit = 4.0f;
};

/// Paint2D's members, in the schema's order (a record's paint kind is the union tag less one).
enum class PaintKind : std::uint8_t { Solid = 0 };

/// A 2D draw (Draw2D): a fill, or a stroke when `stroke` is present. `leaf` is its hash
/// (draw2_leaf); `entity` is beside it and enters no hash.
struct Draw2 {
  GeometryRef geometry;
  Affine2 transform{};
  std::optional<Affine2> scene_map;
  schema::FillRule fill_rule = schema::FillRule::NonZero;
  std::optional<Stroke> stroke;
  PaintKind paint = PaintKind::Solid;
  Vec4 color{};  // sRGB-encoded, straight alpha
  float opacity = 0;
  std::uint32_t entity = 0;
  Hash leaf;
};

/// An ExprIR surface evaluated on the GPU (KernelGeometry).
struct Kernel {
  Hash kernel;
  std::vector<std::uint32_t> outputs;
  std::uint32_t leaf_count = 0;
  std::vector<float> params;  // per shutter step, step-major
  std::uint32_t u_samples = 0, v_samples = 0;
  Vec4 domain{};  // u_min, u_max, v_min, v_max
};

struct Material {
  Vec4 base_color{};
  float metalness = 0, roughness = 0;
  Vec3 emission{};
};

/// A Tier-1 draw (Tier1Draw): a mesh by its hash, or a kernel surface.
struct Draw3 {
  enum class Kind : std::uint8_t { Mesh = 0, Kernel = 1 };
  Kind kind = Kind::Mesh;
  Hash mesh;      // Kind::Mesh
  Kernel kernel;  // Kind::Kernel
  std::vector<Mat4> model;  // per shutter step
  Material material;
  bool translucent = false;
  schema::RadiometricDomain domain = schema::RadiometricDomain::DisplayReferred;
  bool double_sided = false;
  std::uint32_t entity = 0;
  Hash leaf;
};

/// An in-world card's content section: its 2D draws in paint order and their hash.
struct CardContent {
  std::vector<Draw2> draws;
  Hash hash;
};

/// An in-world card (InWorldCard).
struct Card {
  std::vector<Mat4> plane;  // per shutter step
  schema::RadiometricDomain domain = schema::RadiometricDomain::DisplayReferred;
  std::shared_ptr<const CardContent> content;
  std::uint32_t entity = 0;
  Hash leaf;
};

struct CameraStep {
  Mat4 view_from_world{};
  schema::Projection projection = schema::Projection::Perspective;
  float vertical_fov = 0, ortho_height = 0, near = 0, far = 0;
};

/// The view section (ViewSection).
struct View {
  Vec3 background{};
  Vec2 frame_size{};
  float exposure_ev100 = 0;
  std::vector<CameraStep> steps;  // per shutter step
  Hash hash;
};

struct Light {
  Vec3 direction{}, color{};
  float illuminance = 0;
};

/// The 3D section (Tier1Section).
struct Scene3 {
  std::vector<Light> lights;
  Vec3 environment{};
  std::vector<Draw3> draws;
  std::vector<Card> cards;
  Hash hash;
};

/// One shutter step's overlay section: its draws in resolved paint order. The draws live in
/// record blocks the step holds (`blocks`), which may be shared with other steps and frames.
struct OverlayStep {
  std::vector<const Draw2*> draws;
  std::vector<std::shared_ptr<const void>> blocks;
  Hash hash;
};

struct FrameDescription {
  std::shared_ptr<const View> view;
  std::shared_ptr<const Scene3> scene3;
  /// One, or the preset's shutter steps when their hashes differ.
  std::vector<std::shared_ptr<const OverlayStep>> overlay;
  /// sections_digest over the above.
  Hash digest;
  /// What the producer pins beyond the sections (the opened scene).
  std::vector<std::shared_ptr<const void>> pins;
};

enum class SectionKind : std::uint8_t { View, Scene3, CardContent, Overlay };

struct Section {
  SectionKind kind;
  Hash hash;
};

/// Every section's kind and hash: the view, the 3D scene, each card's content in card order,
/// each overlay step in step order.
std::vector<Section> sections(const FrameDescription& d);

/// The number of distinct 3D shutter steps: the largest count among the per-step vectors of the
/// view and the 3D section, which the one encoding collapses to one entry when their steps are
/// equal: the view's camera `steps`, every Draw3's `model`, every kernel Draw3's `params` counted
/// in slices of `leaf_count`, and every Card's `plane`. So 1 when each holds one entry, else the
/// preset's count. (An overlay step's count is the description's `overlay.size()`.)
std::size_t scene3_steps(const FrameDescription& d);

/// The digest of the section list (NX2), as the description holds it. Injective on the list
/// of view, 3D and overlay-step hashes (the cards' content is inside the 3D section's hash).
inline const Hash& sections_digest(const FrameDescription& d) { return d.digest; }

/// Writes a description by hand: every hash is computed here from the values given, so a
/// description it finishes cannot carry a hash its records do not have. It stores what it is
/// given: it collapses no per-step vector (validate_description says whether the result is in
/// its one encoding).
class DescriptionBuilder {
 public:
  void view(View v);
  void light(const Light& l);
  void environment(const Vec3& e);
  void draw3(Draw3 d);
  /// A card and its content, in paint order.
  void card(std::vector<Mat4> plane, schema::RadiometricDomain domain, std::vector<Draw2> content,
            std::uint32_t entity = 0);
  /// The next shutter step's overlay, in resolved paint order.
  void overlay_step(std::vector<Draw2> draws);
  void pin(std::shared_ptr<const void> p);

  /// The description; the builder is left empty.
  std::shared_ptr<const FrameDescription> finish();

 private:
  std::shared_ptr<View> view_;
  std::shared_ptr<Scene3> scene3_ = std::make_shared<Scene3>();
  std::vector<std::shared_ptr<const OverlayStep>> overlay_;
  std::vector<std::shared_ptr<const void>> pins_;
};

/// Sets a record's hash from its values.
void seal(Draw2& d);
void seal(Draw3& d);

/// An overlay step over `draws` (pointers into `blocks`), with its hash.
std::shared_ptr<const OverlayStep> make_overlay_step(std::vector<const Draw2*> draws,
                                                     std::vector<std::shared_ptr<const void>> blocks);
/// The same with its hash already made (a worker's writer, which rehashes only the groups that
/// changed): `hash` is overlay_step_hash(draws).
std::shared_ptr<const OverlayStep> make_overlay_step(std::vector<const Draw2*> draws,
                                                     std::vector<std::shared_ptr<const void>> blocks, const Hash& hash);

/// Whether the description is in the snapshot's one encoding against the preset's
/// `shutter_steps`, as validate_snapshot states it (its per-step vectors, required fields,
/// enum and union values, the values a frame cannot show, finite transforms), and whether every
/// hash it carries is its records' (a generated geometry's hash is its Path32's; a resource
/// holds no path). One SNAPSHOT_INVALID error per offending field, the message starting with
/// the field's path as validate_snapshot names it; empty when valid.
ir::Diagnostics validate_description(const FrameDescription& d, std::uint32_t shutter_steps);

}  // namespace palladion::scene
