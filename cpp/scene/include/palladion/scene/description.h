// The frame description (C12 N1, contract NX1): one frame's draws in resolved paint order,
// each a record of a geometry reference and its values, with a hash on every record and
// every section (NX2, hashes.h). The renderer's input on the new path; the snapshot stays the
// oracle's form, and the two convert both ways (bridge.h).
//
// Field for field it is a FrameSnapshot (cpp/ir/schema/snapshot.fbs) with five differences:
// a draw's geometry is a reference by content hash (a PathData resource by its package hash,
// or a generated Path32 by its own); every section carries its hash (a 2D draw has none of its own:
// a list is hashed four records to a leaf, leaf4.h; a 3D draw's stands in its run, and the section
// hashes them as one list whatever the runs, hashes.h C); entity ids sit beside the records and
// enter no hash; a draw under the view group carries its placement in the group's coordinates with
// the group's transform once per overlay step, in the step's header (the composite's 4.3, D18:
// compose.h gives the snapshot's transform back); and a 3D draw holds its place in the world, with
// the camera's once in the section, in runs that frames share (Run3, D21). Every one-encoding rule
// of the snapshot's header holds of it (validate_description).
//
// Sections: the view; the 3D scene; one content section per in-world card; the layers in the world, each
// with its content; one overlay section per shutter step. A section's boundary is semantic, never a grouping the engine chose; that of a
// run of 3D draws is the engine's, chosen once for a package.
//
// Ownership (the pin of the plan's D7): a description is immutable and holds shared ownership
// of everything it references: its sections, and whatever its producer pins (`pins`: the opened
// scene, the resident records a worker's steps point into, and the frame's block, which holds the
// records written for the frame with their generated paths and paints and the steps' orders:
// frame_block.h). Holding the description is the pin; a consumer holds it until its frame
// completes, and reads a section, a record or a path only while it holds the description. A
// record's own pointers hold nothing where what they name lives in the frame's block, so a copy of
// a record, or of its `geometry.path`, `gradient` or `picture`, keeps nothing alive either; a copy
// of what they name (the Path32 owns its arrays) does. A 3D run is the same: a pointer to one that
// frames share holds it, and one to a frame's own (`serial` 0) holds nothing.
#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "palladion/eval/finish.h"
#include "palladion/eval/loose_curves.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/draw_groups.h"
#include "palladion/ir/hash.h"
#include "palladion/ir/light.h"
#include "palladion/ir/schema.h"
#include "palladion/ir/soft_reach.h"
#include "palladion/scene/frame_block.h"

namespace palladion::eval { struct RowWork; struct RowForms; }

namespace palladion::scene {

using ir::Hash;
using Vec2 = std::array<float, 2>;
using Vec3 = std::array<float, 3>;
using Vec4 = std::array<float, 4>;
/// [a b c d e f]: x' = a x + c y + e, y' = b x + d y + f (common.fbs Affine2f).
using Affine2 = std::array<float, 6>;
/// The same in binary64 (a placement, a header's transform).
using Affine2d = std::array<double, 6>;
/// Column-major 4x4 (common.fbs Mat4f).
using Mat4 = std::array<float, 16>;
/// A place in the world.
using Vec3d = std::array<double, 3>;

/// Path data in local float32 coordinates: a generated output (a plot, a trimmed resource),
/// named by `hash` (path32_hash of its verbs, points and widths). Its arrays are vectors, on the heap or in
/// the block of the frame it was made for.
struct Path32 {
  BlockArray<std::uint8_t> verbs;  // schema::PathVerb
  BlockArray<Vec2> points;
  Hash hash;
  BlockArray<float> widths{};  // a stroke's at each point, as a share of its width (resources.fbs PathData), or none
};

/// A Path32 with its hash.
std::shared_ptr<const Path32> make_path32(const std::vector<std::uint8_t>& verbs, const std::vector<Vec2>& points,
                                          const std::vector<float>& widths = {});
/// An inline path's in `block`, which holds all of it. Its hash is still to be made: the writer makes a step's together.
Path32* place_path32(FrameBlock& block, const schema::InlinePathT& path);
/// Whether `p` names something and holds nothing: what it names lives in a frame's block.
template <class T>
bool holds_nothing(const std::shared_ptr<T>& p) {
  const std::shared_ptr<T> none;
  return p && !p.owner_before(none) && !none.owner_before(p);
}

/// A 2D draw's geometry: a PathData resource of the package by its package hash, or a
/// generated Path32 by its hash (`path` then holds it; a resource holds no path). Or the whole of the
/// blurred picture that paints the draw, as far as it reaches: a fill with no edge of its own, which only the
/// renderer can bound, since how far a blur narrower than a pixel reaches is the frame's (its hash is zero).
struct GeometryRef {
  enum class Kind : std::uint8_t { Resource = 0, Generated = 1, Whole = 2 };
  Kind kind = Kind::Resource;
  Hash hash;
  std::shared_ptr<const Path32> path;

  static GeometryRef resource(const Hash& h) { return {Kind::Resource, h, nullptr}; }
  static GeometryRef generated(std::shared_ptr<const Path32> p) {
    const Hash h = p->hash;
    return {Kind::Generated, h, std::move(p)};
  }
  static GeometryRef whole() { return {Kind::Whole, Hash{}, nullptr}; }
};

struct Stroke {
  float width = 0;
  schema::LineJoin join = schema::LineJoin::Miter;
  schema::LineCap cap = schema::LineCap::Butt;
  float miter_limit = 4.0f;
};

/// Paint2D's members, in the schema's order (a record's paint kind is the union tag less one), and those no snapshot has.
enum class PaintKind : std::uint8_t { Solid = 0, Linear = 1, Radial = 2, Picture = 3, Field = 4, Form = 5, Shader = 6 };

/// A gradient's colours by place, sRGB-encoded with straight alpha, places in [0, 1] and never falling; two stops at one
/// place are a hard edge. How the colours between two stops are found is part of it. Lists are shared by hash.
struct GradientStop {
  float place = 0;
  Vec4 color{};
  bool operator==(const GradientStop&) const = default;
};
struct StopList {
  std::vector<GradientStop> stops;  // one at least
  schema::Interpolation interpolation = schema::Interpolation::Encoded;
  bool premultiplied = false;  // interpolate premultiplied colours
  Hash hash;
};
/// A StopList with its hash.
std::shared_ptr<const StopList> make_stop_list(std::vector<GradientStop> stops, schema::Interpolation interpolation,
                                               bool premultiplied);

/// An image whose light breaks up the ways between colours, as strongly as `strength`, 0 to 1 (package.fbs LinearGradient,
/// Edge). `place` is a PictureUse's; a zero image without a strength is none.
struct Grain {
  Hash image;
  Affine2d place{1, 0, 0, 1, 0, 0};
  schema::Spread wrap_u = schema::Spread::Pad, wrap_v = schema::Spread::Pad;  // past its edges
  double strength = 0;
  Hash hash;  // over all of it (rest.h); zero for none
};
/// Where a gradient lies: its coordinate is 0 at `from` and 1 at `to`, whose circles have the radii of a radial one
/// (0 for a linear). `place` takes its own coordinates to the draw's geometry, whose transform follows.
struct Gradient {
  std::shared_ptr<const StopList> stops;
  schema::Spread spread = schema::Spread::Pad;
  Affine2d place{1, 0, 0, 1, 0, 0};
  std::array<double, 2> from{}, to{};
  double from_radius = 0, to_radius = 0;
  Grain grain;
};

struct PictureContent;
struct ShaderCall;

struct FrameDescription;

/// A content blurred by a Gaussian (pictures.h makes one). Its name holds no camera and no placement, so a push, a turn
/// or a move of what it paints is the same picture. `sigma`: the Gaussian's widths along the axes of the content's
/// space, 0 for none. `light`: the values whose mean a blur takes, Encoded or Linear. `alpha`: it is wanted for its
/// alpha alone; the colours that cannot be seen in it are then black and the light Encoded, so that contents that
/// differ in colour share one picture. `growth`: how `sigma` grows over the content's space; one that does not is in `sigma`.
struct SoftPicture {
  std::shared_ptr<const PictureContent> content;
  std::array<double, 2> sigma{};
  ir::Growth growth;
  schema::Interpolation light = schema::Interpolation::Encoded;
  bool alpha = false;
  Hash hash;
};

/// What a camera sees of a scene, as a picture: a frame of its own. `size`: of its frame, in its own units, which is the
/// picture's space, x to the right and y down from its first corner.
///
/// Who draws the frame sets the rest (render/source/views.h), for one size of the output and in no hash: which of the
/// frame's views it is, how many pixels of its picture a unit of its space takes, and which part of that is drawn, from where
/// and how large. Whoever paints with it knows where it stands on the pixels that it paints, the frame's or a layer's own.
struct ViewUse {
  std::shared_ptr<const FrameDescription> frame;
  Vec2 size{};
  std::uint32_t index = 0, width = 0, height = 0;  // width 0: nothing of it shows
  std::array<double, 2> scale{};
  std::array<double, 2> corner{};
};

/// A picture as a draw is painted with it: a blurred one, or an image of the package by its resource's hash, whose space
/// is its pixels, x to the right and y down from its first corner. `place` takes the picture's space to the draw's
/// geometry, whose transform follows. A blurred picture is clear past its reach; past an image's edges, across and along,
/// its outermost pixels go on, or it is there again or mirrored.
struct PictureUse {
  std::shared_ptr<const SoftPicture> soft;  // null: an image
  Hash image;                               // zero for a blurred one; of a view its name: its frame's digest
  std::shared_ptr<const ViewUse> view;      // null: one of the others
  Affine2d place{1, 0, 0, 1, 0, 0};
  bool tinted = false;     // the draw's colour, times the picture's alpha; else the picture's own colours
  bool inverse = false;    // of a tinted one: one less the alpha
  bool pixelated = false;  // of an image: its pixels are squares, not smoothed
  /// Of a blurred picture without a blur, not inverse: over 0 where its content holds for so long that its cells are worth
  /// making once for all the frames that show it (render/coverage2d/layer_view.h); then it is the size that it rests at, of
  /// one unit of its space in the frame's units. The same for as long as the content holds, so whoever sets it goes by the
  /// package and the frame alone. 0: drawn on every frame's own pixels.
  float kept = 0;
  schema::Spread wrap_u = schema::Spread::Pad, wrap_v = schema::Spread::Pad;  // of an image
};

/// A drawing at rest, as a net of triangles: its corners' places there, and three corners for each triangle, of which a
/// later one lies over an earlier (package.fbs RestMesh).
struct RestNet {
  std::vector<Vec2> places;
  std::vector<std::uint32_t> triangles;
  Hash hash;
};
struct Draw2;
/// A drawing on a plane seen at an angle, whose draws are laid out anew for each picture (coverage2d plane_draw.h): the
/// draw as it is there, and a frame at rest that all of its paint is laid out in, `width` by `height` pixels large, y down.
/// `frame` takes the drawing to that frame; `back` a place of the picture to it, (x, y, 1) times three rows, of which the
/// third is what the first two are divided by: nowhere counted as less than `least`. `fine`: the most of the frame's pixels
/// that the shorter side of one of the picture's spans. `covers`: the most of them that one in which the draw shows covers.
/// `shown`: what of the picture the draw shows in: x0, y0, x1, y1.
struct OnPlane {
  std::shared_ptr<const Draw2> of;
  Affine2d frame{1, 0, 0, 1, 0, 0};
  std::array<double, 9> back{};
  double least = 0, fine = 1, covers = 1;
  int width = 0, height = 0;
  std::array<double, 4> shown{};
};
/// A net with its corners' places now. `place` takes these to the draw's geometry, whose transform follows. `hash` is
/// over all of it (rest.h makes one).
struct Rest {
  std::shared_ptr<const RestNet> net;
  std::vector<Vec2> corners;
  Affine2d place{1, 0, 0, 1, 0, 0};
  Hash hash;
  std::shared_ptr<const OnPlane> plane;  // then it is this, and none of the above but the hash
};

/// A set of a field: how far each place is from a border, and how wide the edge is there, as channels of a picture of
/// numbers. A number's value is `low` + n (`high` - `low`), n from 0 to 1; a softness goes from 0 to `softness_high`.
struct FieldSet {
  static constexpr std::uint8_t kNone = 255;
  Hash picture;
  std::uint8_t distance = 0, softness = kNone;  // channels
  double weight = 0;
  double low = 0, high = 1, softness_high = 0;
};
/// A paint by the distance from a border that several pictures give together (package.fbs FieldPaint): the list's colour
/// at t = (sum of weight distance + offset) / ((sum of |weight| softness + softness) r), its place 0 being t = `from` and
/// 1 being t = `to`, r what keeps an edge between two sets as wide as asked. The pictures fill (0, 0) to (`width`,
/// `height`), their first row along y = `height`, and all its lengths are of that space; `place` takes it on as a
/// gradient's does. No set has the weight 0. `grain`: an image whose light moves the place where the list is read, by
/// `grain_strength`, without alpha, its own `grain_place` being a PictureUse's; zero for none. `hash` is over all of it (rest.h).
struct FieldUse {
  std::shared_ptr<const StopList> stops;
  double from = -.5, to = .5;
  Affine2d place{1, 0, 0, 1, 0, 0};
  double width = 1, height = 1;
  double offset = 0, softness = 0;
  std::vector<FieldSet> sets;
  bool keeps_width = true;  // else r is 1
  Hash grain;
  Affine2d grain_place{1, 0, 0, 1, 0, 0};
  schema::Spread grain_u = schema::Spread::Pad, grain_v = schema::Spread::Pad;  // past its edges
  double grain_strength = 0;
  Hash hash;
};

/// A part's form under light (package.fbs Form): bodies between marks, melted into one height over the plane, and heights at
/// rest. A piece is a capsule from `from` to `to`, x, y, z and r each, a ball where both are one; a swell that adds `from`'s
/// z within its r; or a picture of numbers whose channel is a height, `from`'s z + `low` + n (`high` - `low`), over
/// (0, 0) to (`width`, `height`) under `place`. No piece has a radius below 0. A Plane stands alone: `from`
/// is (n, r) of n . P + r = 0; `to` is (e, k, 0), the eye 1/k before e (k = 0: infinitely far).
struct FormPiece {
  enum class Shape : std::uint8_t { Capsule = 0, Swell = 1, Picture = 2, Plane = 3 };
  Shape shape = Shape::Capsule;
  std::array<double, 4> from{}, to{};
  double flat = 1;
  Hash picture;
  std::uint8_t channel = 0;
  Affine2d place{1, 0, 0, 1, 0, 0};
  double width = 1, height = 1, low = 0, high = 1;
};
struct Form {
  double melt = 0;  // the width of what two pieces melt over
  std::vector<FormPiece> pieces;
  Hash hash;
};
/// A light on a form (package.fbs FormLight). q = n . (lamp - P) / |lamp - P|, or n . lamp of a far one, n the form's normal
/// and P the place at the form's height; its colour is the list's at t = (at - q) / softness, place 0 being t = `from` and 1
/// t = `to`, times clamp(gain / (1 + (|lamp - P| / reach)^2) - cut, 0, 1), and times
/// clamp((1 - n.z - rim_from) / (rim_to - rim_from), 0, 1) unless both are 0. `reach` 0: the light does not fall off.
struct FormLight {
  std::shared_ptr<const StopList> stops;
  double from = -.5, to = .5;
  bool far = false, add = false;
  std::array<double, 3> lamp{};
  double at = 0, softness = 0, gain = 1, cut = 0, reach = 0;
  double rim_from = 0, rim_to = 0;
  double grain = 0;  // of the strokes' blue
  /// Over a `surface` alone: its colour at a place is `factor` (b + `sheen` s), b and s as FormUse::surface has them, and the
  /// list gives its alpha alone. It lies on what is there as far as that covers, and leaves its alpha.
  bool on_base = false;
  std::array<double, 3> factor{1, 1, 1};  // of linear light
  double sheen = 0;
  double shadowed = 0;  // how much of it shadows take: those naming no lamp and those with FormCaster::shadow
  std::uint32_t which = 0;  // where one of them names a lamp, the one that this comes from: the first light that does
};
/// What takes the lamps from a form (package.fbs FormCaster): the capsules of `form`, whose other pieces it hasn't. `place`
/// takes its space to that of the form it shades, where a height is the square root of that map's area times as much and `rise`
/// more. `alpha`: how much of it is there. Or in place of a form a `picture`, blurred and tinted, or with colours of its own
/// where one `lamp` shines through an `inverse` or a sheet. Its own place comes
/// before that: what it covers takes a lamp where the way there goes through the plane at the height `rise`, which where it `lies` is
/// counted from the place on the form that the way begins at; `far` where that isn't 0: the farthest that its shadow goes. As an `inverse`
/// it takes what the picture leaves, however far off. `lamp`: the FormLight::which that it takes alone, whole and however far off; -1:
/// every one. `over_all`: a place that is higher than one that does not lie is as if right under it.
struct FormCaster {
  std::shared_ptr<const Form> form;
  Affine2d place{1, 0, 0, 1, 0, 0};
  double rise = 0, alpha = 1;
  std::shared_ptr<const PictureUse> picture;
  bool lies = false;
  double far = 0;
  bool inverse = false;
  std::int32_t lamp = -1;
  bool over_all = false;
  /// A picture on a sheet, in the lit form's space: plane (n, r), three rows mapping (H, 1) to a homogeneous
  /// place in the drawing, then (much, crisp, gains, clear). `softer`: the same picture at increasing blur.
  std::shared_ptr<const std::array<double, 20>> stands{};
  std::vector<std::shared_ptr<const PictureUse>> softer{};
  bool shadow = false;  // takes its lamp with the shadows instead of whole
};
struct ShaderUse;
/// What a form's lights lie on, where they take their colours from it at each place: a gradient, an image, a field, a shader's paint or one
/// colour, as a Draw2 has them, with a draw's colour and alpha for it. `at_rest`: it lies on the draw's net.
struct FormSurface {
  PaintKind paint = PaintKind::Solid;
  Vec4 color{};
  std::shared_ptr<const Gradient> gradient;
  std::shared_ptr<const PictureUse> picture;
  std::shared_ptr<const FieldUse> field;
  std::shared_ptr<const ShaderUse> shader;
  bool at_rest = false;  // never a shader's
};
/// One picture of a room, in its drawing space. For a surface, the share returned by each draw;
/// the other two kinds have one strength. Plane and rows are FormCaster.stands.
/// Of a surface that is painted with a picture in which some draws have shares of their own, `within` has those, by the draw:
/// -1 for one that is no part of the sheet.
struct WideShares {
  std::vector<double> gives;
  std::vector<std::shared_ptr<const WideShares>> within;  // as many, or none
};
struct WideSheet {
  enum class Kind { Surface, Picture, Stopper } kind;
  std::array<double, 20> sheet{};
  std::shared_ptr<const PictureContent> picture;
  std::vector<double> gives;
  double strength = 1;
  std::vector<std::shared_ptr<const WideShares>> within = {};  // as many as `gives`, or none
};

struct WideRoom {
  double factor = 4, closed = 0;
  std::vector<WideSheet> sheets;
  std::vector<std::vector<std::array<double, 6>>> skies;
  Hash hash;
};

struct WideUse {
  std::shared_ptr<const WideRoom> room;
  Affine2d drawing;  // form coordinates to room drawing
  std::array<double, 4> standing;  // in the form, before drawing, z by sqrt |area|
  std::vector<std::uint32_t> omit;  // the giver or stopper holding this receiver, not its returned light
};

/// The paint that a form gives under its lights, laid over one another and over `base` (package.fbs FormPaint). `place`
/// takes the form's and the lamps' space on to the draw's geometry. `strokes`: an image whose red and green are the way to
/// the middle of the stroke that covers a place, along the geometry's axes, or those at rest where the draw has a net
/// (which is the strokes' and the pictures' alone); zero for none. `hash` is over all of it (rest.h).
struct FormUse {
  std::shared_ptr<const Form> form;
  Affine2d place{1, 0, 0, 1, 0, 0};
  Vec4 base{};  // straight
  /// In place of `base`: b is its colour at a place in linear light, s = min(1, 20 Y(b))^2 by b's luminance, and what lies
  /// under all lights `shade` (b + `shade_sheen` s), encoded and held to 1, with the surface's alpha.
  std::shared_ptr<const FormSurface> surface;
  std::array<double, 3> shade{1, 1, 1};
  double shade_sheen = 0;
  std::vector<FormLight> lights;
  Hash strokes;
  Affine2d strokes_place{1, 0, 0, 1, 0, 0};
  schema::Spread strokes_u = schema::Spread::Pad, strokes_v = schema::Spread::Pad;  // past their edges
  double stroke_reach = 0, stroke_share = 0, torn = 0;
  /// Their shadow by each lamp (package.fbs FormPaint), as lengths of the form's; reach 0: without an end.
  std::vector<FormCaster> casters;
  double shadow_reach = 0, shadow_softness = 0, shadow_lift = 0, shadow_spread = 0;
  std::shared_ptr<const WideUse> wide;
  double wide_gain = 1;
  // Drawing a room's material or emission picture: take the per-fragment difference before composition.
  enum class Return { None, Material, Emission } returning = Return::None;
  double gives = 1;
  Hash hash;
};

/// The paint of a shader of the package (ShaderPoint::Paint) as `call` gives it its values. `place` takes the space in which the
/// shader is told a point on to the draw's geometry, whose transform follows; `box` is the shape's there: the least x and y and
/// the greatest, a side over 0 each. Its pixels follow the two, the draw's own transform and the call alone. `hash` is over all of
/// it (rest.h).
struct ShaderUse {
  std::shared_ptr<const ShaderCall> call;
  Affine2d place{1, 0, 0, 1, 0, 0};
  std::array<double, 4> box{0, 0, 1, 1};
  Hash hash;
};

/// How soft a fill's edge is about a place of the draw's geometry.
struct EdgePlace {
  std::array<double, 2> at{};
  double softness = 0;  // a share of EdgeUse's
};
/// A fill's edge that is soft (package.fbs Edge): the outline seen through a kernel as wide as the softness, a length of the
/// draw's geometry from where the edge begins inside to where it ends outside, 0 for a hard one. With `places` it is
/// `softness` times their shares' mean at a point, each weighed by 1 / its distance squared. The draw's colour counts as much
/// as the share of the kernel that lies inside; with `stops` it is multiplied by their colour at the depth, place 0 being
/// `from` and 1 `to`, where -1/2 is the edge's beginning inside, 0 the outline and 1/2 its end. `hash` is over all of it
/// (rest.h).
struct EdgeUse {
  double softness = 0;
  std::vector<EdgePlace> places;
  std::shared_ptr<const StopList> stops;
  double from = -.5, to = .5;
  Grain grain;
  Hash hash;
};

/// How a 2D draw places its points (D18), chosen by structure and never by what varies:
/// `Direct`, its `transform` (a draw outside the view group, a card's); `InView`, its `placement`
/// in the view group's coordinates in binary64 (the affine of Impl::relative to the group), the
/// group's transform being its overlay step's header; `Own`, its `transform` and `scene_map` (a
/// re-based draw: a lattice's, one past K5.d's switch, one with a scene map through the bridge).
enum class Place : std::uint8_t { Direct = 0, InView = 1, Own = 2 };

/// A 2D draw (Draw2D): a fill, or a stroke when `stroke` is present. `entity` is beside it and
/// enters no hash. It has no hash of its own: its list is hashed four records to a leaf over their
/// encodings (leaf4.h), and draw2_hash makes one on demand.
///
/// By `place`: `transform` holds for Direct and Own, `scene_map` exactly for Own, `placement` and
/// (for a stroke) `width_in_view` for InView, which is the stroke's width without the view group's
/// factor (StrokeWidth times the StrokeScale of the node and its ancestors below the group,
/// root-down); the stroke's own `width` holds for Direct and Own. A field a place does not use
/// holds its default and enters no hash.
struct Draw2 {
  GeometryRef geometry;
  Place place = Place::Direct;
  Affine2 transform{};
  std::optional<Affine2> scene_map;
  Affine2d placement{};
  schema::FillRule fill_rule = schema::FillRule::NonZero;
  std::optional<Stroke> stroke;
  double width_in_view = 0;
  PaintKind paint = PaintKind::Solid;
  Vec4 color{};  // sRGB-encoded, straight alpha; under a gradient or a picture that is not tinted the alpha multiplies
                 // its colours', and the rest is zero
  float opacity = 0;
  std::shared_ptr<const Gradient> gradient;   // exactly where `paint` is one
  std::shared_ptr<const PictureUse> picture;  // the same
  std::shared_ptr<const FieldUse> field;      // the same
  std::shared_ptr<const FormUse> form;        // the same
  std::shared_ptr<const ShaderUse> shader;    // the same
  std::shared_ptr<const EdgeUse> edge;        // of a fill of any paint but a clip's, whose geometry is not Whole; null: a hard one
  /// Its paint lies on the drawing at rest: the paint's `place` goes there, and not to the draw's geometry. Never on a
  /// solid one without an edge, or on one whose geometry is Whole.
  std::shared_ptr<const Rest> rest;
  schema::BlendMode blend = schema::BlendMode::Normal;
  /// What multiplies the light of its colours, at least 0. Its paint applies it as one factor on the encoded,
  /// premultiplied colour, sRGB's curve taken at it: exact for white, somewhat deeper in the darks. In the encoding only
  /// where it is not 1.
  float brightness = 1;
  std::uint32_t entity = 0;
};
/// The shader of the package that gives it its colours, by itself or under a form's lights; null for none.
inline const ShaderUse* shader_of(const Draw2& d) { return d.shader ? d.shader.get() : d.form && d.form->surface ? d.form->surface->shader.get() : nullptr; }
/// Whether pictures are made for what paints it, which nobody needs where it shows nothing.
inline bool needs_pictures(const Draw2& d) { return d.picture || d.field || d.form || d.edge || (d.gradient && d.gradient->grain.strength != 0); }

/// The triangles of a formula surface by the picture (render/patches): patches of 16 x 16 cells, and the table by which their
/// points slide, in the words that shaders/exprnodes/patches.slang reads.
struct Patches {
  std::uint32_t count = 0;
  std::uint32_t edges = 0;  // sides of patches that lie at the end of a range that closes on itself
  std::vector<std::uint32_t> words;
  Hash hash;
};

/// One sample of a column of a SampledField (package.fbs), as a shader reads it: a texture of its grid (eval::GridTexture).
struct FieldSample {
  Hash hash;                  // of its values, their width and its grid's shape; what a frame's hash holds of it
  Hash resource;              // where the values lie, in no hash: a ColumnData of the package
  std::uint64_t first = 0;    // and there, its first number
  std::uint8_t bits = 32;     // to a number there: 16, 32 or 64
  std::uint8_t width = 1;     // numbers to a place, 1 to 4
  std::array<std::uint32_t, 3> count{1, 1, 1};  // places along each axis
  std::uint32_t across = 1;   // GridTexture's
};
struct ShaderCall;
/// A column of a SampledField that a shader makes (ColumnSource.Made): the texture of `maker`, each number held from its
/// `least` to its `greatest`, with its smaller copies beside (eval::GridCopies).
struct MadeField {
  std::shared_ptr<const ShaderCall> maker;  // a DataTexel's; its size is the grid's
  schema::ColumnKind kind = schema::ColumnKind::Number;
  std::array<float, 4> least{}, greatest{};  // 0 past the column's width
  Hash hash;
};
/// The textures that a field of a shader which is a Field1, Field2 or Field3 has, in their order: the sample at or before
/// the frame's moment, the one after it, then of the flow or the rate at each. One that nothing reads is the first again.
inline constexpr std::uint32_t kFieldTextures = 4;
/// How a field is read (its word after its axes, shader.slang Grid): what lies between the two samples, in the two lowest
/// bits, then what its numbers are, then for each axis two bits of what lies past its ends (Spread), then whether its
/// textures have smaller copies beside the numbers.
enum FieldForm : std::uint32_t { kFieldStill = 0, kFieldMixed = 1, kFieldCubic = 2, kFieldFollowed = 3, kFieldNearest = 4, kFieldLight = 8, kFieldEncoded = 16, kFieldPast = 5 /* the shift */, kFieldCopied = 1 << 11 };
/// The words of one with `axes` axes: each axis' count, each one's first place, each one's step, then the form, the share of
/// the way from the first sample to the second, the seconds between them, and FieldSample::across.
constexpr std::uint32_t field_words(std::uint32_t axes) { return 3 * axes + 4; }

/// A texture that a frame's shaders and formula surfaces read: an image of the package by its resource's hash, or what one of
/// the frame's shaders makes, or a view.
struct FrameTexture {
  Hash image;  // zero where one of the others is there
  std::shared_ptr<const ShaderCall> made;
  std::shared_ptr<const FieldSample> sample;  // kFieldTextures of them for a field that is numbers on a grid
  std::shared_ptr<const MadeField> field;     // likewise: one, as often
  std::shared_ptr<const ViewUse> view;        // `image` is then its name. How it is drawn, FrameDescription::maps says; in no hash,
  bool numbers = false;                       // as is whether the field takes it by the numbers that its colours are encoded to
  /// What the frame makes for it, and no resource holds.
  const ShaderCall* maker() const { return made ? made.get() : field ? field->maker.get() : nullptr; }
};

/// An ExprIR surface evaluated on the GPU (KernelGeometry).
struct Kernel {
  Hash kernel;
  std::vector<std::uint32_t> outputs;
  std::uint32_t leaf_count = 0;
  std::vector<float> params;  // per shutter step, step-major
  std::uint32_t u_samples = 0, v_samples = 0;
  Vec4 domain{};  // u_min, u_max, v_min, v_max
  /// It asked for triangles by the picture, with so many of the coarsest patches along u and v; else noughts. `patches` are they,
  /// once a camera and a picture's size have been said (render/patches), and the samples are theirs, 17 and 17 for each patch.
  /// Until then, and for who doesn't draw such, the samples are an even grid's.
  std::array<std::uint32_t, 2> bases{};
  bool wide_cells = false;  // and its smallest cells may be twice as wide as a best picture's
  std::shared_ptr<const Patches> patches;
  /// The ways that it is folded across, a bit each for u and v (eval::fold_axes): beside a fold its corners have a normal for
  /// each side (render/expr/abi.h). It follows from `kernel` and `outputs`, so no hash holds it, and no FrameSnapshot has it.
  std::uint32_t folds = 0;
  /// What it reads of fields at places that differ over it (eval::KernelInfo::fields): `texture_count` samples or made fields
  /// at each step, as many steps as `params`. No FrameSnapshot holds them.
  std::uint32_t texture_count = 0;
  std::vector<FrameTexture> textures;
  std::vector<std::uint32_t> rest;  // of a surface that is bent and has a shader: where its point is at rest, among the outputs' graph
  /// The shutter steps it has values for: 1 where it holds still.
  std::uint32_t steps() const {
    return texture_count ? std::uint32_t(textures.size() / texture_count) : leaf_count ? std::uint32_t(params.size() / leaf_count) : 1;
  }
};
/// 1 where the leaves are the same at every shutter step, or there are none; else the frame's shutter steps.
inline std::uint32_t leaf_steps(const Kernel& k) { return k.steps(); }

/// Of a shape of at least so many triangles what rays meet is made by itself, and what that is refitted from too; of smaller ones that of
/// many is made together (render/shapes/groups.h).
inline constexpr std::uint32_t kKeyAlone = 8192;

/// A mesh whose points are data over time (package.fbs SampledMesh) or come from a rig (SkinnedMesh), at each shutter step.
struct Shape {
  /// Between samples `from` and `to` of `samples`, `share` of the way; at a sample both are it and the share is 0. Of a skin likewise
  /// between two of `bent`, whose numbers are mixed.
  struct At {
    std::uint32_t from = 0, to = 0;
    float share = 0;
    bool operator==(const At&) const = default;
  };
  Hash mesh;                  // a ShapeMesh of the package's resources; where `slides`, a blob's SHA-256
  std::vector<Hash> samples;  // the blocks (ir/shape_block.h) it reads: their blobs' SHA-256, each once
  std::vector<At> at;         // per shutter step, or one
  At middle;                  // of two steps, in the middle between them, for who shows it there (with_middle)
  /// One of the record's samples, whether the frame reads it or not: what rays meet of it is refitted from a structure of that. The nearest to
  /// a time that goes on once a second (eval::key_time), so that it is the same whichever frame came before. Zero: from one of the frame's own.
  Hash rest;
  float step = 0;             // seconds from one sample to the next
  bool carried = false;       // schema::ShapeBetween::Carried
  /// The one sample has faces of its own, and its points go along their speeds: `share` is then how many seconds from its moment it is,
  /// before it below 0.
  bool slides = false;
  float uv_area = 0;          // SampledMesh.uv_area
  std::uint32_t value = 0xFFFFFFFFu;  // which of the numbers at each point the draw's shader reads, which says itself whether it does
  /// Where its points go from there (package.fbs Surface.bend): a kernel of the place, whose leaves have steps of their own. No
  /// outputs: they stay.
  Kernel bend;
  /// Of what is copied and bends by its copy's row: which form each row has, and at each step what is read of the rows for the forms of all
  /// that is copied with it, the k-th Column of this bend's kernel being `uses[k]` of what `told` keeps. None: all copies have one form.
  std::shared_ptr<const eval::RowForms> forms;
  std::shared_ptr<const eval::RowWork> told;
  std::vector<std::pair<std::uint32_t, std::uint32_t>> uses;  // the value, and which of its numbers
  /// Of a mesh that a rig bends: its skin, a SkinData of the package or derived (eval/skin.h), and what the skin's stages take, as
  /// eval::NodeGeometry::bent has it. Then there are no samples, and `bent_rest` says how it stands at
  /// such a time (eval::bent_near), in place of `rest`.
  Hash skin;
  std::vector<std::shared_ptr<const std::vector<float>>> bent;
  std::shared_ptr<const std::vector<float>> bent_rest;
  bool skinned() const { return !bent.empty(); }
  /// Of the mesh: how many there are of each.
  std::uint32_t points = 0, vertices = 0, triangles = 0;
  /// Of one with samples: the box round it at all steps, in its own space, which follows from the above, so no hash is over it.
  std::array<float, 3> low{}, high{};
};

/// How many forms it has, each its own `vertices`.
std::uint32_t forms_of(const Shape& s);
/// At how many steps what the rows say for them is told, 1 where nothing is.
std::uint32_t told_steps(const Shape& s);
inline bool bent(const Shape& s) { return !s.bend.outputs.empty(); }
/// At how many of the frame's steps its points are told: 1 where they are the same at them all.
std::uint32_t shape_steps(const Shape& s);

struct Material {
  Vec4 base_color{};
  float metalness = 0, roughness = 0;
  Vec3 emission{};
  float specular = 1;  // 0 or more; no FrameSnapshot holds another
  float throws = 1;    // so many times what is seen of its emission it lights other things (package.fbs, lights_others); nor another of this
  /// Of a small solid that shines, the share of its emission that the eye has from a soft ball in the air before it
  /// (Writer::small_lamps). `emission` is all of it, for whatever else meets the solid: a mirror, a ray, a renderer that draws nothing in the air.
  float in_air = 0;
};

/// A surface's colour by the number at each of its points (snapshot.fbs ValueColor): the list's colour at the number's
/// place between `low` and `high`, mixed with base_color by `share`, over 0 and at most 1. At 1 base_color's rgb is zero.
struct ValueColor {
  schema::SurfaceValue value = schema::SurfaceValue::Z;
  float low = 0, high = 0;
  std::shared_ptr<const StopList> stops;
  float share = 1;
  std::uint32_t output = 0xFFFFFFFFu;  // Formula: the number's place among the outputs of the draw's own kernel; Vertex of a Shape: which of its values, or from kRestPlace on the x, y or z of the place at rest; no FrameSnapshot holds it
  /// Of a ColorScale (package.fbs), whose colour is the list's own at every place and not a table's of it. `low` and `high`
  /// say nothing beside its edges. No FrameSnapshot holds one.
  struct Scale {
    bool ratio = false;        // between two stops a number lies by its ratio to them, and not by how far it is
    bool falls = false;        // the numbers fall from the list's first stop to its last
    Vec3 none{};               // where the number is none or its size over 1e30: linear light, base_color's own where the scale has no colour for it
    std::vector<float> edges;  // the number at each stop of the list (eval/scales.h ColourScale::edge), or none where no number has a colour
  };
  std::optional<Scale> scale;
};

inline constexpr std::uint32_t kRestPlace = 0xFFFFFFFCu;

/// An image on a surface (package.fbs SurfaceMap), and where on it a point of the surface is.
struct SurfaceMap {
  schema::SurfaceMapKind kind = schema::SurfaceMapKind::Color;
  Hash image;                           // of a view its frame's digest, as PictureUse::image
  Affine2 to_image{};  // u, v to the image's unit square, its first row along y = 0; at the shutter's opening, as a material
  schema::Spread wrap_u = schema::Spread::Pad, wrap_v = schema::Spread::Pad;
  bool pixelated = false, alpha = false;
  std::uint8_t uv_set = 0;
  float strength = 1;
  std::shared_ptr<const ViewUse> view;  // null: an image of the package. How it is drawn, FrameDescription::maps says
};

/// Whether what the image says is a number, and not a colour.
bool says_numbers(schema::SurfaceMapKind);
/// The picture of a view (ViewUse) as surfaces show it: a texture with its smaller copies, once for all that show the same.
struct ViewMap {
  Hash image;            // SurfaceMap::image
  bool numbers = false;  // as says_numbers has it: by the numbers from 0 to 1 that sRGB encodes the colours to
  std::uint32_t width = 0, height = 0;
  std::shared_ptr<const ViewUse> view;
};

/// Thin lines on a kernel surface (package.fbs SurfaceLines).
/// What lies over a surface, and how its gloss is drawn out (package.fbs Coat to SheenRoughness), as stated: held to its range
/// once the images are multiplied in. Of a surface that states any of it, at 0 as well, so that none comes or goes while it moves.
struct SurfaceLayers {
  float coat = 0, coat_roughness = 0;
  float anisotropy = 0, turn = 0;
  Vec3 sheen{};  // linear, as an author states a colour
  float sheen_roughness = 0;
  bool operator==(const SurfaceLayers&) const = default;
};
struct SurfaceLines {
  std::uint32_t u = 0, v = 0;  // how many of constant u and v
  Vec4 color{};                // sRGB-encoded, straight alpha
  float width = 0;             // frame units
  Vec2 part{0, 1};             // the surface's shares of the u range that the lines are counted over
};

/// The inside of a clear solid (package.fbs ClearBody): light goes through its faces, bent, and takes on its colour by the way that it
/// goes inside. The draw is then `translucent` and `glass`, whatever its opacity, which is base_color[3] and fades the whole
/// thing; base_color's rgb is what white light has become after `depth`, and `roughness` that of its faces. It has no metal, no
/// emission, no image and no shader.
struct Clear {
  float ior = 1.5f;   // from 1, air's (a bubble in another), to 4
  float depth = 0;    // in units of the scene, over 0; 0: the body's own mean thickness, four times its volume over its area
  bool thin = false;  // one sheet stands for a wall with two faces: it mirrors twice, bends nothing and holds no colour
  bool operator==(const Clear&) const = default;
};

/// Where an object stands in the world at one shutter step: its matrix without the translation (those
/// three are zero), and the translation in binary64. No camera is in it, so what stands still has the
/// same one in every frame.
struct Pose {
  Mat4 turn{};
  Vec3d at{};

  Pose() = default;
  /// A matrix of binary32 as it is.
  Pose(const Mat4& m) : turn(m), at{m[12], m[13], m[14]} { turn[12] = turn[13] = turn[14] = 0; }
  bool operator==(const Pose&) const = default;
};
/// The matrix to the view-relative world, whose origin is `origin` (Scene3::origin): the snapshot's floats.
inline Mat4 seen_from(const Pose& p, const Vec3d& origin) {
  Mat4 m = p.turn;
  for (std::size_t k = 0; k < 3; ++k) m[12 + k] = float(p.at[k] - origin[k]);
  return m;
}

/// An affine map in binary64: the columns of its matrix, then its translation.
using CutterPlace = std::array<double, 12>;

/// A shape that takes part of the solids away (package.fbs Cutter): where it stands, per shutter step. Its turn is zero
/// where it takes nothing. `exact`: the same places as they were worked out, one that stands for all or one for each step,
/// or none; so that where a cutter
/// lies in a body that it moves with is the same in every frame, and as fine as a picture can ask from however near.
struct Cutter {
  schema::CutterShape shape = schema::CutterShape::HalfSpace;
  std::vector<Pose> place;
  std::vector<CutterPlace> exact{};
};
/// The rows of a table that a draw is drawn for (package.fbs Copies): a copy is the draw's shape taken through `below`, then
/// through its row's matrix, which engine.rows works out from `places` (eval/tables.h), then through the draw's model,
/// which is the Copies' own with what its places are counted from.
struct Copied {
  std::shared_ptr<const eval::RowWork> places;
  std::uint32_t child = 0;  // the rows that show it are those whose word is this
  std::vector<Mat4> below;  // from the draw's own space to that of the Copies' child; per shutter step, or one
  /// What of its material each copy has its own of, at the frame's instant: null for nothing; and for the colour, the
  /// metalness, the roughness and the emission which of `looks`' values it is, eval::kNone for the material's own.
  std::shared_ptr<const eval::RowWork> looks;
  std::array<std::uint32_t, 5> own{0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu};
  /// And of the values that its shader is called with (ShaderCall::values, which hold 0 there): the `word`-th is a copy's own,
  /// component `component` of `looks`' value `value`, before what the field makes of a number of the scene. `bare`, 0 or 1: a formula of
  /// the shader's goes by it (eval::kGivenField), so it may be infinite or no number, which else keeps a copy from being drawn.
  struct Param {
    std::uint32_t word = 0, value = 0, component = 0, bare = 0;
    bool operator==(const Param&) const = default;
  };
  std::vector<Param> params;  // by word
  std::uint32_t triangles = 0;  // of a mesh that keeps its points: how many it has. In no hash, which has the mesh's name
  bool thins = false;  // far copies may be fewer and larger (package.fbs Copies)
};

/// A Tier-1 draw (Tier1Draw): a mesh by its hash, a kernel surface, or a mesh whose points are data over time.
struct ShaderCall;

/// What lies painted on surfaces (package.fbs SurfaceMark), as it looks at a frame, its values as they are stated.
struct Mark {
  std::array<float, 3> color{}, emission{};
  float opacity = 1, metalness = 0, roughness = .5F, coat = 0, coat_roughness = 0;
  bool colors = true, metals = true, roughens = true, glows = true, coats = true, coat_roughens = true;  // which of them it changes: all, but of a sheer one what it states
  bool sheer = false, multiplies = false;
  bool shades = false;  // it multiplies the light that leaves the surface
  schema::MarkSides sides = schema::MarkSides::Front;
  std::array<float, 2> size{};       // 0: no edge
  float near = 0, far = 0, soft = 0;  // near and far may be infinite
  float full = 0, none = 0;          // cosines
  std::optional<SurfaceMap> image;   // of kind Color, over (0, 0) to (1, 1) of its size
};
/// One that lies on a draw. `into`: at each shutter step, or at all of them, from the draw's own space to the mark's, or where it is
/// `from_scene`, as of one that lies on what is copied and not in it, from the scene's.
struct DrawMark {
  std::shared_ptr<const Mark> mark;
  std::vector<CutterPlace> into;
  bool from_scene = false;
};

struct Draw3 {
  enum class Kind : std::uint8_t { Mesh = 0, Kernel = 1, Shape = 2 };
  Kind kind = Kind::Mesh;
  Hash mesh;      // Kind::Mesh
  Kernel kernel;  // Kind::Kernel
  std::shared_ptr<const Shape> shape;  // Kind::Shape; no FrameSnapshot holds one
  BlockArray<Pose> model;  // per shutter step
  Material material;
  std::optional<ValueColor> color_by;
  std::vector<SurfaceMap> maps;  // by kind; no FrameSnapshot holds one
  float cut = 0;                 // of a Cut's
  /// The shader that gives its look at every point (ShaderPoint::SurfaceMaterial, PaintedSurface or Matter): then `material` is its
  /// base colour alone, of a painted one the metal and the roughness of its highlight too, and of a Matter its own. No FrameSnapshot
  /// holds one.
  std::shared_ptr<const ShaderCall> shader;
  std::shared_ptr<const Copied> copied;  // null: drawn once. No FrameSnapshot holds one
  std::optional<SurfaceLines> lines;  // Kind::Kernel alone; no FrameSnapshot holds them
  std::shared_ptr<const SurfaceLayers> layers;  // null: none. No FrameSnapshot holds them
  bool vertex_colors = false;    // its mesh has a colour at each vertex, which multiplies base_color; no FrameSnapshot holds one
  bool translucent = false;
  schema::RadiometricDomain domain = schema::RadiometricDomain::DisplayReferred;
  /// Stated, or the camera is in it (package.fbs Surface.closed); also where something cuts it and it bounds no body: its
  /// inside shows then.
  bool double_sided = false;
  bool casts_shadows = false;  // it throws a shadow; never a display-referred draw
  bool glass = false;          // of a translucent one: it is never opaque in the whole scene, not only fading now
  /// Which of the scene's cutters take part of it away, ascending, four at most; no FrameSnapshot holds any. Where there
  /// are some: whether it bounds a body, whose cut faces are filled, and their linear colour, else the surface's own.
  std::vector<std::uint32_t> cut_by;
  /// Of several draws that bound one body together, the number that they share, over 0, and `body` is the first's alone.
  bool body = false;
  std::uint32_t joint = 0;
  std::optional<Vec3> cut_color;
  /// Of a body that says what it is made of inside, and is cut: the shader of point Matter that gives its cut faces their colour by
  /// place, `cut_color` where that says none, and the light that they send, linear, else what the skin does. No FrameSnapshot holds one.
  std::shared_ptr<const ShaderCall> cut_shader{};
  std::optional<Vec3> cut_light{};
  /// Of a draw that is cut and bounds a body: how its own space lies in that of the body at rest, in metres (Surface.at_rest, three rows
  /// of four), and what multiplies that along the body's axes (RestSize); absent where the two are one. No FrameSnapshot holds it.
  struct InBody {
    std::array<double, 12> place{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    Vec3 size{1, 1, 1};
    bool operator==(const InBody&) const = default;
  };
  std::optional<InBody> in_body{};
  std::vector<CutterPlace> exact{};  // `model` as Cutter::exact is; of a draw that is cut alone
  /// What lies painted on it, the lowest first; no FrameSnapshot holds any. `sheet`: it bounds no body and isn't closed, so its two
  /// sides are told apart. `shared_fade`: of `glass` that has some, how much of its opacity fades what lies on it too.
  std::vector<DrawMark> marks;
  std::optional<std::array<double, 6>> marks_room;  // the box round it, lowest corner first, where one holds at every step; it follows from the rest and is hashed nowhere
  bool sheet = false;
  float shared_fade = 1;
  /// Of a cut face that wears its body's `cut_shader`, or else its `shader`, which it does unless `cut_color` states a colour that
  /// the shader's code doesn't look at: the body's draw in the scene, in whose own space the shader is told its places. No FrameSnapshot holds one.
  std::optional<std::uint32_t> inside_of;
  /// And where that shader looks at how deep a place lies: the body's skin at rest, before `size`, as render/cuts makes it and
  /// brings it with the frame (eval::BodyDepth::words); zero for none. No FrameSnapshot holds one.
  Hash skin{};
  /// Its mesh is likely this frame's alone, a cut face's: no work is worth it that pays off over many frames. In no hash.
  bool fleeting = false;
  /// A generated cap: the cutter whose motion carries it, even where its mesh is flattened to hide it in favour
  /// of another section. Derived from the cutters and bodies of the scene, never from a package or snapshot.
  struct Cap { std::uint32_t cutter, body; };
  std::optional<Cap> cap_on{};
  std::optional<Clear> clear;  // no FrameSnapshot holds one
  std::uint32_t entity = 0;
};
/// The mesh on which the camera sees a sky's picture (Scene3::picture): a box of side 2 that is seen from inside, which no
/// package holds and every renderer has by this name. Its one draw is as large as the camera sees far and stands wherever
/// that does, turned as the sky is, so that it moves over the picture as any other thing. Its image is the sky's, read by
/// the direction from the box's middle, and its emission what the picture's values are multiplied by. DisplayReferred, as
/// no lamp shines on it and no ray meets it, and still radiance, as the look and the lens take it.
const Hash& sky_box();
inline bool shows_sky(const Draw3& d) { return d.kind == Draw3::Kind::Mesh && d.mesh == sky_box(); }
/// Whether light goes through a surface by what this image on it says.
inline bool lets_light(const Draw3& d, const SurfaceMap& m) {
  return m.kind == schema::SurfaceMapKind::Cut || (m.kind == schema::SurfaceMapKind::Color && m.alpha && d.translucent);
}
/// Whether what is painted there stops light that the pane lets by: paint, not what is sheer or multiplies.
inline bool stops_light(const Draw3& d, const DrawMark& m) { return d.glass && !m.mark->sheer && !m.mark->multiplies && m.mark->opacity > 0; }
/// Whether light that goes through it is bent; else a clear one is a film.
inline bool bends(const Draw3& d) { return d.clear && !d.clear->thin; }
/// The share that one face of a clear solid takes from light that comes from all sides: what it sends back, and half of what the body
/// keeps, which has two; of a thin sheet, what the whole of it takes. For those who ask no ray through it.
float clear_takes(const Draw3&);
/// Whether an image or a cutter cuts holes into it: whether a ray passes is then asked where it meets the surface.
inline bool has_holes(const Draw3& d) {
  return !d.cut_by.empty() || std::any_of(d.maps.begin(), d.maps.end(), [](const SurfaceMap& m) { return m.kind == schema::SurfaceMapKind::Cut; });
}

/// A stretch of a list's leaves, with the pieces of the list (hashes.h, C) that lie whole in it where they are made
/// once for many lists: of leaves [begin, end), which are none where no piece was made.
struct LeafStretch {
  BlockArray<Hash> leaves;
  std::uint32_t begin = 0, end = 0;
  std::vector<Hash> pieces;
  bool operator==(const LeafStretch&) const = default;
};

/// Draws that follow one another in a frame, one at least, with what a reader would otherwise walk them
/// for. It never changes once it is made. Where nothing of its draws changes over a stretch of time,
/// every frame there has the same run, whatever its camera does (the plan's D21), so what a reader makes
/// of one can be kept by its hash; but where the camera is in what shuts a space in (package.fbs Surface.closed), one with
/// that drawn from both sides, the same in every frame with the camera in the same things. Where something does, it is the frame's own. Which objects go
/// together follows from the package alone and never from the frame: one that starts or stops moving,
/// or shows or hides, changes its own run and no other. No frame's hash tells how its draws stand in
/// runs (hashes.h, C).
///
/// `hash` is over the draws and holds no entity id, as no draw's does: two runs of other objects that
/// look the same have one hash.
struct Run3 {
  BlockArray<Draw3> draws;
  LeafStretch leaves;  // the draws' hashes
  std::uint32_t opaque = 0;  // the others are translucent
  std::uint32_t steps = 1;   // the most shutter steps a draw of it has values for: 1 where it all holds still,
  std::uint32_t places = 1;  // and those that it has places and shapes for: 1 where nothing but its shaders' numbers changes
  std::vector<Hash> meshes;  // of its mesh draws, each once, ascending
  bool casts = false;        // whether a draw throws a shadow,
  bool lit = false;          // is radiance: scene-referred, or a sky's picture (shows_sky),
  bool display = false;      // is not,
  bool formula = false;      // is a kernel surface,
  bool sampled = false;      // is a Shape,
  bool coloured = false;     // has a colour by value,
  bool images = false;       // or images on it, something painted onto it, lines, or a colour by numbers or colours of its own,
  bool layers = false;       // a layer over it, or a gloss drawn out (SurfaceLayers),
  bool cut = false;          // or names a cutter,
  bool clear = false;        // is a clear solid
  bool shaded = false;       // or a shader's material, or a body whose cut faces have one
  bool copied = false;       // is drawn for the rows of a table
  double reach = 0;          // the largest coordinate of a place in it; infinity where one or a matrix is not finite
  /// Of a run that frames share, a number no other run of this process has; 0 of a frame's own. What a
  /// reader keeps of more than the look (the entity ids) goes by it: an address may come again for
  /// another run once this one is gone.
  std::uint64_t serial = 0;
  Hash hash;
};
/// A run of `draws` (one at least), what it says of them made. `leaves` are their hashes, or empty: made here. In
/// `block`, which owns it, where one is given. One with a serial, which many frames hold, has its pieces made.
std::shared_ptr<const Run3> make_run3(BlockArray<Draw3> draws, BlockArray<Hash> leaves = {}, FrameBlock* block = nullptr,
                                      std::uint64_t serial = 0);

using MaskKind = schema::MaskKind;

/// A run of a step's draws, or of a card's, [first, last), that shows as one: its picture is faded, blended, clipped and masked whole. A
/// clip is the first draw of its group, a fill whose paint shows nowhere. A mask is its last draws, from `mask_first` on
/// (0 without a mask), whose alpha or luminance the group's picture is multiplied by.
struct DrawGroup {
  std::uint32_t first = 0, last = 0, mask_first = 0;
  MaskKind mask = MaskKind::None;
  bool clipped = false;
  bool isolate = false;  // its draws blend among themselves alone, though nothing else sets it apart
  schema::BlendMode blend = schema::BlendMode::Normal;
  float opacity = 1;

  /// Whether its draws meet nothing but one another before it is laid down. A clip alone does not do that.
  bool isolated() const {
    return ir::isolates(isolate, opacity, blend, mask);
  }
  bool operator==(const DrawGroup&) const = default;
};

/// What a card shows: its 2D draws in paint order, their groups, and their hash. It is a sheet of its own: what blends there blends
/// with what lies below it on the sheet.
struct CardContent {
  std::vector<Draw2> draws;
  std::vector<DrawGroup> groups;
  Hash hash;
};

/// What a card has that is a layer on a plane (package.fbs WorldLayer.plane), beside what an in-world card has. It is laid
/// down as light, as a SeenLayer is: its colour to linear, times `opacity` and `brightness`, by `blend`. planes.h says how it is
/// seen, and how the frame's layers cover one another.
struct CardLayer {
  float opacity = 1, brightness = 1;  // over 0 and at most 1; at least 0
  schema::BlendMode blend = schema::BlendMode::Normal;
  /// Nearer to the eye than this none of it is shown, and all of it from twice that on; evenly between, by the distance of
  /// each of its points. `opacity` doesn't hold that.
  float nearest = 0;
  /// Its place among the layers in the world, from 1: of all whose ground has one already, or that lie on none, the one
  /// painted first comes next. What something shown lies or stands on has one, shown or not.
  std::uint32_t rank = 0;
  /// Names its plane, which all in one plane at every step of the shutter share: the rank of the first ground there, its own
  /// or another's, shown or not. 0: it lies on none, but is the picture of the upright layer of its rank (SeenLayer::leans),
  /// which lays it down: all but `nearest` is then as if left out.
  std::uint32_t ground = 0;
  bool operator==(const CardLayer&) const = default;
};

/// An in-world card (InWorldCard), or a layer on a plane, whose content is taken at one instant, the middle of the shutter.
struct Card {
  /// Per shutter step, from the content's (x, y, 0, 1) to the scene. Of a layer the last row need not be 0, 0, 0, 1: a place
  /// where it gives nothing above 0 isn't shown. No such map takes the content to a line or a point; seen by the camera it
  /// may, where the plane stands edge-on to the eye.
  std::vector<Mat4> plane;
  schema::RadiometricDomain domain = schema::RadiometricDomain::DisplayReferred;
  std::shared_ptr<const CardContent> content;
  std::optional<CardLayer> layer;
  /// Its content stands still for so many frames about this one that a picture of it, made once, is worth keeping. Said
  /// where the frame is described with kept layers, or for a reader of cards as pictures (Worker::describe).
  bool still = false;
  std::uint32_t entity = 0;
  Hash leaf;
};

/// What a cloud is made of, in a space of its own: balls. Without billows each is (1 - r^2)^2 thick, and they add up to no
/// more than one where they lie in each other. With them the balls give the cloud's common surface alone. Round heads stand
/// on that, the largest a lump wide, on those others half as wide, and so on: down to twice a billow once for its form
/// (shaders/view3d/cloud_shape.slang), and from a billow on where it is seen (cloud.slang). A cloud needs every size between
/// its own and a droplet's.
struct Cloud {
  struct Ball {
    std::array<float, 3> at{};
    float radius = 0;
    float flat = 1;   // how high it is, of how wide
    float lumps = 1;  // how high the heads on it are, of as high as they may be
    float torn = 0;   // 0: round heads, 1: torn threads
    float thin = 1;   // how thick its mist is, of `Density::amount`
    float sheet = 0;  // 1: its heads are drawn out along the wind
    std::array<float, 3> moved{};  // how far it has come from where the noise has its heads, which come with it
    bool operator==(const Ball&) const = default;
  };
  std::vector<Ball> balls;
  float billow = 0;  // how wide the largest heads are that its form hasn't, in that space; 0: it has none, nor a surface
  float lump = 0;    // and the largest heads of its form, as many times twice as wide as wanted; 0: none, its form is the balls' own
  float soft = 0;    // over what depth it comes to its whole thickness, with billows; the least is a tenth of a billow
  float torn = 0;    // how much of what has stopped growing, low on its sides, is torn; with lumps
  float floor = -std::numeric_limits<float>::infinity();  // where all of it ends below, with billows; none unless stated
  std::array<float, 2> wind{1, 0};  // where it blows to, level, a unit long
  std::array<float, 3> seed{};      // which place of the noise, in its tiles
  /// Whether it is one moment of a cloud that grows or goes about: then `low` to `high` is where all of it ever is, balls and what
  /// they reach, so that the cells it is worked out in stay where they are.
  bool ages = false;
  std::array<float, 3> low{}, high{};
  /// Boxes that hold its balls with what they reach, where those are many: who asks in which part of a picture it shows goes by
  /// them. None: by the balls. They follow from the rest, and no hash has them.
  struct Box {
    std::array<float, 3> low, high;
    bool operator==(const Box&) const = default;
  };
  std::vector<Box> boxes;
  Hash hash;  // cloud_hash's
  /// How far heads stand out from the balls' common surface, and that from the balls where they run into each other, in lumps: a
  /// head, its half and its quarter come to .95 where all three are at their highest.
  static constexpr double kHeads = 1;
  /// A ball's radius where it is drawn: larger by this much of a lump, as heads take that away on the average.
  double wide(const Ball& b) const { return b.radius + .25 * lump * (1 - b.sheet); }
  /// How far from a ball's middle, level and up, there may be anything of the cloud for its sake.
  std::array<double, 2> reach(const Ball& b) const {
    const double rim = lump > 0 ? kHeads * lump : billow > 0 ? .1 * b.radius : 0;
    return {wide(b) + rim, wide(b) * b.flat + rim};
  }
};

/// Light or mist in the air, whose sum along any line of sight a formula gives (shaders/view3d/air.slang): a glow, a
/// haze, a ball of a cloud. No FrameSnapshot holds one. Each is a simple shape in a space of its own, which `pose` places:
/// Ball: (1 - r^2)^2 within the unit ball. Halo: 1 / (r^2 + a^2) there, less its value at the rim, a = shape[0]. Haze:
/// everywhere, even; or where shape[0], its height in metres, is over 0, as thick at the pose's place and below, and
/// above it thinning along the pose's third axis, to 1/e at that height.
/// Two go along the third axis from 0 to 1, times (1 - z^2)^2, and are light alone. Cone: round it, r = a at 0 and 1 at 1
/// between them, a = shape[0], (1 - (d/r)^2)^2 / r^2 at the distance d from the axis; a beam where a is 1. Shaft: from -1 to 1 along
/// the other two axes, with sides that rise smoothly within shape[0] of them.
/// A Cloud has no such formula: `cloud` says what it is, and a kernel walks through it (shaders/view3d/bodies.slang).
struct Density {
  enum class Kind : std::uint8_t { Ball = 0, Halo = 1, Haze = 2, Cone = 3, Shaft = 4, Cloud = 5, Shader = 6, Point = 7 };  // the schema's
  Kind kind = Kind::Ball;
  /// Mist covers what lies behind it, in its colour. Light only adds its own.
  bool covers = false;
  schema::RadiometricDomain domain = schema::RadiometricDomain::SceneReferred;
  Vec3 color{};      // linear: the radiance of something that emits it, or what is shown if display-referred
  /// Of light, how much of its colour a line of sight through the middle gets; of mist, its optical depth there. Of a
  /// Haze, optical depth a metre, and of a Cloud that where it is thickest.
  float amount = 0;
  std::array<float, 2> shape{};
  std::vector<Pose> pose;  // per shutter step
  std::shared_ptr<const Cloud> cloud;
  /// Of a Cloud: whether the frame's lamps, sky and fill light it, and `color` is what goes on at a throw of the light in it, 1 of a
  /// white one. shape[0] is how many pixels a line of sight stands for along a side, and shape[1] how much of its picture shows.
  bool lit = false;
  /// And which of the frame's lamps do, a bit for each (as DrawLamps.lights, which a density has none of).
  std::uint64_t lamps = ~std::uint64_t{0};
  /// Of a Shader: what draws it (ShaderPoint::AlongRay), and the box in its own space outside which it is nothing. shape[0] is
  /// how many pixels a line of sight stands for along a side, and `amount` how much of it there is, to 1.
  std::shared_ptr<const ShaderCall> shader;
  bool boxed = false;
  std::array<float, 3> low{}, high{};
  std::uint32_t entity = 0;
  bool one_way() const { return kind == Kind::Cone || kind == Kind::Shaft; }
};

/// Lines in space, and points of light (package.fbs Lines): their points are the rows of a table, which engine.rows works out,
/// and the GPU alone knows where they are (view3d/lines.h). No FrameSnapshot holds one.
struct Lines {
  /// What a row says, by its place in `values`. Those from Line on are read at the frame's instant, the others at each step.
  enum Of : std::uint8_t { Place, Shown, Start, End, Line, Width, Color, Light, Along, kOf };
  std::shared_ptr<const eval::RowWork> places;  // of Place, Shown, Start and End, those that the package names, kept in this order
  std::shared_ptr<const eval::RowWork> looks;   // of the others; null where it names none
  std::array<std::uint32_t, kOf> values{kNone, kNone, kNone, kNone, kNone, kNone, kNone, kNone, kNone};  // which of its work's
  Vec3d origin{};                               // what Place is counted from in 32 bits
  std::uint8_t color_width = 0;                 // of Color: 3 or 4, 0 without one
  bool color_encoded = false;                   // and whether it is a Color, sRGB-encoded, or a Light
  std::uint32_t rows = 0;
  bool dots = false, closed = false, covers = true;
  bool in_space = false;                        // `width` in units of its own space, else of the frame
  schema::LineCap cap = schema::LineCap::Round;
  schema::RadiometricDomain domain = schema::RadiometricDomain::DisplayReferred;
  Vec3 color{};         // linear: what is shown, or the light that it sends
  float opacity = 1;    // from 0 to 1, StrokeOpacity's too where it is shown as it is
  float width = 0;      // over 0; its StrokeScale is in it
  float most_smear = 0; // in its own widths; 0: no end
  float blur = 1;       // the share of the shutter that it is seen for
  /// Its glow, None where that gives nothing: whoever asks for a picture of the glows asks for lines that have one. The rest is 0 then.
  schema::LineGlow glow = schema::LineGlow::None;
  Vec3 glow_color{};      // where it is Stated: linear, as `color` is
  float glow_size = 0;    // over 0, and counted as `width` is
  float glow_strength = 0;  // over 0
  std::vector<Pose> pose;  // per shutter step, or one
  std::vector<Vec2> part;  // the share of every line that is there, from and to; per shutter step, or one
  std::shared_ptr<const Copied> copied;  // null: drawn once
  std::uint32_t entity = 0;
  static constexpr std::uint32_t kNone = 0xFFFFFFFFu;
};

struct CameraStep {
  Mat4 view_from_world{};
  schema::Projection projection = schema::Projection::Perspective;
  float vertical_fov = 0, ortho_height = 0, near = 0, far = 0;
  std::array<float, 2> shift{};  // by how much the lens moves the picture, to the right and up, in heights of the picture; of a
                                 // part of a picture also by what the part lies aside of the whole one's middle (View::middle)
  float aperture = 0;            // the lens's diameter in units of the scene, of a Perspective camera; 0: none, and no focus
  float focus = 0;               // how far ahead of the eye it focuses, along the axis; no nearer than `near`
  /// Whether it has a lens of its own: what has none keeps the hash from before there was one.
  bool lens() const { return shift[0] != 0 || shift[1] != 0 || aperture != 0; }
};

/// The view section (ViewSection).
struct View {
  Vec3 background{};
  Vec2 frame_size{};
  /// Where the middle of `frame_size` lies in the frame that things are laid out in, y up: not at its middle where a picture
  /// shows a part of it, a view's (render/source/views.h). What a camera sees moves with it.
  Vec2 middle{};
  float exposure_ev100 = 0;
  std::vector<CameraStep> steps;  // per shutter step
  /// Film in a frame without scene-referred 3D content. The composite alone reads it, so it is in the frame's digest and
  /// not in `hash`: another look draws no 3D view again.
  schema::Look look = schema::Look::Film;
  Hash hash;
};

using ir::LampValue;
using ir::FillValue;
using ir::PictureValue;
using ir::SkyValue;
using ir::Within;

/// A sun, a panel or a ball (snapshot.fbs Lamp): what it is stands once, what it gives a value at a time.
struct Lamp {
  schema::LightKind kind = schema::LightKind::Directional;
  float angular_size = float(ir::kSunAngularSize);  // a Directional's; else zero, as a field that is another kind's always is
  float width = 0, height = 0;  // a Rectangle's, or how wide and high a window far away looks, in radians
  bool two_sided = false, casts_shadows = true;
  /// A Directional lamp that is no disc.
  bool window() const { return kind == schema::LightKind::Directional && width > 0; }
  Within<LampValue> value;
  std::vector<std::uint32_t> stands_in{};  // a Ball's: the numbers of the draws that are not in its light's way, ascending
  std::uint32_t named = 0;  // 1 + its place among the scene's lamps where a painted surface names it (ShaderCall::lamps), else 0
};

/// A Directional lamp that holds still.
struct Light {
  Vec3 direction{}, color{};
  float illuminance = 0;
};

/// A sky that is a picture (package.fbs Light.picture): it lights, is mirrored and stands behind everything. No FrameSnapshot
/// holds one.
struct SkyPicture {
  Hash image;
  bool seen = true;  // by the camera; the view's background shows otherwise
  struct Cap {
    Vec3 direction{};  // unit, in the picture's own space
    float half_angle = 0, level = 0;
    bool operator==(const Cap&) const = default;
  };
  std::vector<Cap> caps;
  Within<PictureValue> value;
};

/// The 3D section (Tier1Section).
///
/// A draw's number is its place over all the runs in order, and the cards' follow the draws'. A draw that
/// is not shown is in no run, so the numbers after it move up: numbers are a frame's, and dense. What must
/// hold from frame to frame names a draw by its run and its place there, which nothing outside the run
/// can change.
struct Scene3 {
  std::vector<Lamp> lamps;
  Within<SkyValue> sky;  // dark where there is none, as the fill
  Within<FillValue> fill;
  ir::SentAround sent;  // what the scene's surfaces send on
  std::optional<SkyPicture> picture;  // where one is there at a step
  /// The view-relative world's origin in the world: next to the camera's place at the first shutter step, and the same from
  /// frame to frame while the camera is near it (eval/src/lens.h counted_from). The view, the
  /// lamps and the cards are in that world as they are; a draw is seen from here (seen_from). Zero in a
  /// frame without a draw.
  Vec3d origin{};
  struct Placed {
    std::shared_ptr<const Run3> run;
    std::uint32_t first = 0;  // its first draw's number
  };
  std::vector<Placed> runs;
  std::uint32_t draw_count = 0;
  std::vector<Card> cards;
  std::vector<Cutter> cutters;  // the scene's, in node order: all of them in every frame that has a draw
  // Derived from the geometry by cuts::Faced, never in the package. A pair of views cannot show these cuts.
  enum class CutSteps : std::uint8_t { None, Transient, Layered, Deforming, Unbounded };
  CutSteps cut_steps = CutSteps::None;
  /// Which lamps have to do with a thing, where not every one of them lights every thing and is in the way of none but by its
  /// shape (snapshot.fbs Tier1Section.draw_lamps): the rows, and for each draw and then each card 0, all the lamps, or 1 + its
  /// row. Both empty in any other frame.
  std::vector<ir::DrawLamps> draw_lamps;
  std::vector<std::uint16_t> lamps_of;
  std::vector<Density> densities;
  std::vector<Lines> lines;
  /// The frame's look, where the view develops light because of them (develops), else Film.
  schema::Look air_look = schema::Look::Film;
  float air_exposure = 1;  // and the finish's exposure there, by which that look sees the light
  /// Of three steps the second lies in the middle of the shutter, between the two moments that the frame is described at
  /// (moments.h, with_middle).
  bool middle = false;
  Hash hash;

  /// Whether a frame with it has a 3D picture.
  bool shows() const { return !runs.empty() || !cards.empty() || !densities.empty() || !lines.empty(); }
  bool clouds() const {
    return std::any_of(densities.begin(), densities.end(), [](const Density& a) { return a.kind == Density::Kind::Cloud; });
  }
  /// Whether a kernel walks through something in it.
  bool bodies() const {
    return std::any_of(densities.begin(), densities.end(), [](const Density& a) { return a.kind == Density::Kind::Cloud || a.kind == Density::Kind::Shader; });
  }
  /// Whether something without a surface, in the air or a line, sends light that has a look.
  bool lights_air() const {
    const auto light = [](const auto& a) { return a.domain == schema::RadiometricDomain::SceneReferred; };
    return std::any_of(densities.begin(), densities.end(), light) || std::any_of(lines.begin(), lines.end(), light);
  }
  /// Whether the view has to develop light by itself: theirs, over a bare background, or a lit thing's behind light that is
  /// shown as it is.
  bool develops() const {
    const auto needs = [](const auto& a) { return a.domain == schema::RadiometricDomain::SceneReferred || !a.covers; };
    return std::any_of(densities.begin(), densities.end(), needs) || std::any_of(lines.begin(), lines.end(), [&](const auto& l) { return needs(l) || l.glow != schema::LineGlow::None; });
  }
  void add(std::shared_ptr<const Run3> run) {
    const std::uint32_t first = draw_count;
    draw_count += std::uint32_t(run->draws.size());
    runs.push_back({std::move(run), first});
  }
  /// The lamps of a draw, or of card k as draw_count + k.
  ir::DrawLamps lamps_at(std::uint32_t number) const {
    const std::uint16_t row = lamps_of.empty() ? 0 : lamps_of[number];
    return row ? draw_lamps[row - 1u] : ir::DrawLamps{ir::all_lamps(lamps.size()), ir::all_lamps(lamps.size())};
  }
  /// The draw of a number below draw_count. A reader of all of them goes through the runs.
  const Draw3& draw(std::uint32_t number) const;
  /// f(number, draw) of every draw, in order.
  template <class F>
  void each_draw(F&& f) const {
    for (const Placed& p : runs)
      for (std::uint32_t k = 0; k < p.run->draws.size(); ++k) f(p.first + k, p.run->draws[k]);
  }
};

/// Where a lamp stands in the world, from the three numbers that say it in a frame's view (LampValue): to a 4096th of a metre,
/// so that it is the same from wherever the view is seen.
inline Vec3d lamp_place(const Scene3& s, const float* at) {
  Vec3d out{};
  for (std::size_t k = 0; k < 3; ++k) out[k] = std::nearbyint((double(at[k]) + s.origin[k]) * 4096) / 4096;
  return out;
}

/// What a draw in view inherits from the view group at one shutter step (D18): the group's world
/// transform as a 2D affine and its inherited stroke scale, both binary64.
struct OverlayHeader {
  Affine2d transform{};
  double stroke_scale = 1;
  bool operator==(const OverlayHeader&) const = default;
};

/// Draws that show as one picture, in a space of their own (y up) that no camera enters: each is Direct, its transform
/// taking its geometry there, and they lie on nothing. Their entities count for nothing. A draw may be painted by
/// another picture. `hash` is over the draws and the groups. `loose`: its curves that were not resolved, and those of the
/// pictures that paint its draws, at no time (0): what a frame that shows it says of them. In no hash.
struct PictureContent {
  std::vector<Draw2> draws;
  std::vector<DrawGroup> groups;
  Hash hash;
  std::vector<eval::IncompleteDraw> loose = {};
  bool direct = false;  // made without any WideLight, including every picture within it
  std::vector<std::uint32_t> by = {};  // of a direct one, the node that each draw is of; in no hash
};

/// One shutter step's overlay section: its header, present exactly when the composition has a
/// view group and the step holds a draw in view (a step the camera cannot change keys without
/// one), and its draws in resolved paint order. The draws, and the order that lists them,
/// live in blocks the step holds (`blocks`: a worker's records kept from earlier frames, shared with
/// them), or in what its description pins (a worker's resident records, and the frame's own block):
/// steps that differ only by the camera share one order. `list` is the draws' list hash and `hash` the
/// step's (over the header and `list`), so steps that differ only by the camera have equal lists.
///
/// `base`, the sRGB-encoded background, is there exactly when the frame has no 3D draw and no card and a draw of the step
/// blends otherwise than normally: the draws then lie on it, not on nothing, so that what blends has it below. A blend
/// inside an isolated group does not count, as it never meets what the group lies on; an isolated group's own does.
///
/// `groups`: in paint order, an outer one before those inside it. They nest, and none crosses the border of another's
/// mask. They are in the step's hash and not in the list's.
struct OverlayStep {
  std::optional<OverlayHeader> header;
  std::optional<Vec3> base;
  bool over_scene = false;  // it shows blurred pictures over 3D, whose alphas then differ inside a pixel
  bool above = false;       // its light may pass white (FrameDescription::overlay_above)
  std::vector<DrawGroup> groups;
  std::span<const Draw2* const> draws;
  std::vector<std::shared_ptr<const void>> blocks;
  Hash list;
  Hash hash;
};

struct FrameDescription;

/// A view of what stands still about a frame, made for the light from all round: a frame whose only content is the still
/// scene-referred surfaces as the scene's camera sees them at one instant, with no light, no colour and no exposure.
/// Frames near one another share it.
struct KeyView {
  std::shared_ptr<const FrameDescription> seen;
  Vec3 origin{};  // where the frame's own origin lies in it
  bool operator==(const KeyView&) const = default;
};

/// What a frame that a sky, an environment or a fill lights says of that light beside its colours: how much of it arrives
/// is found in the key views and carried over. Which they are follows from the whole scene (cpp/scene's around.h), never
/// from the frames asked for.
struct Around {
  /// One; or the one before the frame and the one after, where they differ.
  std::vector<KeyView> keys;
  float weight = 0;  // how far the frame stands from the first to the second
  std::vector<std::uint8_t> still;  // by draw of the 3D section: it is in the key views; what moves is not
  struct Box {
    std::uint32_t draw = 0;
    Vec3 lo{}, hi{};  // in the draw's own space, over the whole shutter
    float loose = 1;  // towards 0 as the frame nears the one at which it comes to rest or left it: it is in the key views
                      // on the other side, so what little it takes from things has to be all there on this one
    bool operator==(const Box&) const = default;
  };
  std::vector<Box> moving;  // the scene-referred draws that are not still and have triangles, ascending
  float reach = 0;  // metres: what stands further off takes nothing of a fill
  bool sky = true;  // there is a sky that casts shadows, of which things take however far off they stand; one that casts none arrives whole
  Hash hash;
};

/// A shader of the package as a frame calls it (package.fbs Shader): its code by name, and what its Params holds.
struct ShaderCall {
  schema::ShaderPoint point = schema::ShaderPoint::FrameEffect;
  /// What its pixels follow of its code (hashes.h shader_program_hash). Never the code itself.
  Hash program;
  /// Its random numbers' only source, whatever its values are (hashes.h shader_seed).
  std::uint32_t seed = 0;
  /// The fields that hold numbers, in the order of Params, one 32-bit word a number (eval::field_bits), held to the range
  /// the field states. A colour as the scene gives it, sRGB-encoded. After all of them the words of the fields that are
  /// numbers on a grid (field_words), in that order too.
  std::vector<std::uint32_t> values;
  /// A surface or volume whose numbers change as it is shaded: after the first instant, one row per further
  /// instant. A single call still owns the code, seed and textures. Equal at every instant: no further rows.
  std::vector<std::vector<std::uint32_t>> later;
  std::size_t moments() const { return 1 + later.size(); }
  const std::vector<std::uint32_t>& values_at(std::size_t moment) const {
    return !moment || later.empty() ? values : later.at(moment - 1);
  }
  /// The textures and the samplers, likewise.
  using Texture = FrameTexture;
  struct Sampler {
    bool smooth = true;
    schema::TextureWrap u = schema::TextureWrap::Clamp, v = schema::TextureWrap::Clamp;
  };
  std::vector<Texture> textures;
  /// Whether texture `t` is the one before it again, as those of a made field are: whoever draws has one of them.
  bool again(std::size_t t) const { return t && textures[t].field && textures[t].field == textures[t - 1].field; }
  std::vector<Sampler> samplers;
  /// A DataTexel's texture.
  schema::TexelFormat format = schema::TexelFormat::Half;
  std::uint32_t width = 0, height = 0;
  /// A FrameFilter's reach, not below 0.
  schema::ReachUnit reach_unit = schema::ReachUnit::Frame;
  float reach = 0;
  std::vector<std::uint32_t> lamps;  // of a PaintedSurface: Lamp::named of those it names, in its order; one may give no light now
  std::uint32_t shader = 0;  // its place in Baked.shaders, for whoever draws it; in no hash
  bool uses_base = false;    // of a surface's: whether its code looks at the surface's own colour; follows from `program`. In no hash
  bool reads_depth = false;  // of a Matter: whether its code looks at how deep a place lies; likewise
  bool without_place = false;  // of an AlongRay: whether its code looks at neither end of the ray (eval::kWithoutPlace); likewise
  bool finite = true;        // whether the scene gave it finite numbers alone; else no frame has it. In no hash
  Hash hash;
};

/// The calls that give a frame's surfaces their material (Draw3::shader), each once, in the order of the first draw that wears it.
std::vector<std::shared_ptr<const ShaderCall>> material_calls(const Scene3&);
/// What its formula surfaces and rows read of fields, at whichever step, each once, in the order of the first that reads it.
std::vector<FrameTexture> kernel_fields(const Scene3&);
/// And of what shaders draw in space.
std::vector<std::shared_ptr<const ShaderCall>> space_calls(const Scene3&);
struct FrameDescription;
/// The calls that paint a frame's 2D draws, those of its layers in the world too: each once, in the order of their first draw.
std::vector<std::shared_ptr<const ShaderCall>> paint_calls(const FrameDescription&);
/// Whether a draw's shader is told how much light arrives (IPaintedSurface).
inline bool answers_light(const Draw3& d) { return d.shader && d.shader->point == schema::ShaderPoint::PaintedSurface; }
/// The square of a roughness up to which rays tell what a surface mirrors, of a metal and of what isn't (render/sky/mirror.h).
inline constexpr float kWideMirror = .3f, kWideMirrorPlain = .25f;
/// Whether something of a scene in light is polished enough for that, and there is something for it to mirror. `shaders`: one that wears a
/// shader may be; what that says of its surface is known on the GPU alone. `metals`: metals alone count.
bool may_mirror(const Scene3&, bool shaders = true, bool metals = false);
/// A picture that stands in the world, seen by the scene's camera (package.fbs WorldLayer; eval/world_layers.h).
///
/// `content` is what lies below the layer's node, in the node's own space: draws that are each Direct, in paint order,
/// with their groups, and neither header nor base. The picture's own opacity, brightness and blend are not in it, nor
/// anything of the camera's or of what is above the node, so it is the same object for as long as the drawing holds
/// still. The groups the node itself makes of its content (its clip, its mask) are in it.
///
/// `seen` takes the node's space to the frame: the camera's map times the node's own place, and what multiplies the
/// width of a stroke. One, or three where the shutter smears the picture: at its opening, its middle, and just before
/// its closing, with a parabola through them. Everything else of a frame that has a layer in the world is taken at one
/// instant, the middle of an open shutter: `z` (of the anchor, ahead of the eye), `blur` (the diameter of the lens's
/// disc, in units of the frame), the order of the layers, every content, and the overlay, which is then one step.
///
/// The picture is laid down as light: its colour to linear, times `opacity` and `brightness`, on what is behind it by
/// `blend`, which is Normal, Plus or Multiply.
///
/// A layer on a plane fixed in the world is no picture of this kind but a card of the 3D section (CardLayer), seen by the
/// frame's camera, which then stands where the layers' eye does.
struct SeenLayer {
  std::shared_ptr<const OverlayStep> content;
  std::vector<OverlayHeader> seen;
  float z = 0, blur = 0;
  float opacity = 1, brightness = 1;  // over 0 and at most 1; at least 0
  schema::BlendMode blend = schema::BlendMode::Normal;
  /// In a frame with a layer on a plane alone: its place among all of them, from 1 (CardLayer::rank); and
  /// the plane it stands on (CardLayer::ground), 0 for none.
  /// There also how far off it is as the shutter opens and as it closes, with `z` in the middle on a parabola, as its maps go;
  /// of one that is sharp both are `z`.
  std::uint32_t rank = 0, ground = 0;
  std::array<float, 2> ends{};
  /// Its drawing lies in perspective, as one does that was taken off a plane as it was seen there: it is the card of its rank,
  /// which faces the camera at `z`. Here are no content and no maps then; and `opacity` doesn't hold how it fades before the
  /// lens, which is by CardLayer::nearest.
  bool leans = false;
  std::uint32_t entity = 0;  // the layer's node; in no hash
  Hash hash;
};
/// A layer with its hash.
SeenLayer make_seen_layer(SeenLayer l);
/// A card's content with its hash.
std::shared_ptr<const CardContent> make_card_content(std::vector<Draw2> draws, std::vector<DrawGroup> groups = {});
/// What is done to the whole picture at the frame's start (package.fbs FrameFinish), in a frame where it changes something.
/// `fixed`: the drawings that lie over it, taken out of the overlay, as they are at the shutter's step in its middle or just
/// after that; null for none. It has no base and is not over_scene. `earlier`: of a frame described at two steps, where what is
/// fixed moves, the same at the first, by which the middle is found (moments.h); in no hash.
struct Finish : eval::FinishNumbers {
  std::shared_ptr<const OverlayStep> fixed, earlier;
  Hash hash;
};

struct FrameDescription {
  std::shared_ptr<const View> view;
  std::shared_ptr<const Scene3> scene3;
  /// The layers in the world, from back to front; the overlay is drawn over them.
  std::vector<SeenLayer> world;
  /// One, or the preset's shutter steps when their hashes differ.
  std::vector<std::shared_ptr<const OverlayStep>> overlay;
  /// Null where nothing scene-referred is lit from all round, or by a sky or an environment alone that casts no shadows.
  std::shared_ptr<const Around> around;
  /// What is done to the whole frame then, in order, at its first instant. One that changes nothing is not here.
  std::vector<std::shared_ptr<const ShaderCall>> effects;
  std::shared_ptr<const Finish> finish;
  /// One for all frames of a scene: the picture may be brighter than white before its finish (snapshot.fbs).
  bool above_white = false;
  /// The overlay itself may pass white (snapshot.fbs FinishSection.overlay_above), and each of its steps says so
  /// (OverlayStep::above): never without `above_white`.
  bool overlay_above = false;
  /// sections_digest over the above.
  Hash digest;
  /// Known of the overlay: no draw of it reads a kept picture (PictureUse::kept). In no hash; false: look at the draws.
  bool keeps_none = false;
  /// What the producer pins beyond the sections (the opened scene).
  std::vector<std::shared_ptr<const void>> pins;
  /// The curves it draws unresolved, a node once, at the step where it is farthest off
  /// (eval/loose_curves.h). Beside the sections, and in no hash.
  std::vector<eval::IncompleteDraw> loose;
  /// Of the views that its surfaces show, each once: set by who draws the frame, for one size of the output (render/source/views.h).
  /// Beside the sections, and in no hash.
  std::vector<ViewMap> maps;
  /// How many pixels high its picture is, likewise set by who draws it, where copies that are small there may be drawn with fewer
  /// triangles (has_coarser). 0: every copy has all of its mesh's. Beside the sections, and in no hash.
  std::uint32_t picture_height = 0;
};
/// Whether copies of a draw may be coarser than its mesh, by lists over the mesh's own points (render/shapes/coarser.h): of a solid mesh that
/// keeps its points, and has enough triangles for it to be worth while.
inline constexpr std::uint32_t kCoarserFrom = 64;
bool coarsens(const Draw3& d);
/// Whether a frame has one, and a picture whose size says how coarse.
bool has_coarser(const FrameDescription& d);
/// Which of them a surface's image is. Throws std::invalid_argument where nobody has set it.
std::uint32_t map_of(const FrameDescription&, const SurfaceMap&);
/// And a shader's texture (ShaderCall::Texture), by its name and whether it is taken as numbers.
std::uint32_t map_of(const FrameDescription&, const Hash& image, bool numbers);
/// Calls `take` with every texture that a shader of the frame reads, and those that others make for it, some more than once.
void each_texture(const FrameDescription&, const std::function<void(const ShaderCall::Texture&)>& take);
/// Whether a surface of it shows a view, as an image or by what its shader or its shape reads.
bool shows_views(const Scene3&);

enum class SectionKind : std::uint8_t { View, Scene3, CardContent, World, Overlay };

struct Section {
  SectionKind kind;
  Hash hash;
};

/// Whether the section has light: a lamp, a sky or a fill.
bool lit(const Scene3& s);

/// Every section's kind and hash: the view, the 3D scene, each card's content in card order,
/// each layer in the world from back to front, each overlay step in step order.
std::vector<Section> sections(const FrameDescription& d);
/// Whether the copies of a draw go about over the shutter otherwise than with the draw's own model, so that no one matrix says where its
/// surface went; not of one that is no copy.
bool rows_move(const Draw3& d);
/// Whether what a draw shows may be another at another step of the shutter though nothing of it moves: its shaders' numbers change,
/// or what lies painted on it moves over it.
bool paint_changes(const Draw3& d);
/// Whether a surface has another shape at some step of the shutter: by its formula's leaves, by a field that a shader makes, or
/// as a mesh whose points are given over time.
bool shape_changes(const Draw3& d);
/// The number of distinct 3D shutter steps: the largest count among the shader moments and per-step vectors of the
/// view and the 3D section, which the one encoding collapses to one entry when their steps are
/// equal: the view's camera `steps`, every run's `steps` (each Draw3's `model`, and a kernel's `params`
/// counted in slices of `leaf_count`), the places of the cutters that a draw names, every Card's `plane`, every Density's
/// `pose`, every Lines' `pose`, `part` and rows (those that it is copied for, too), and the steps of every lamp, the sky and the
/// fill. So 1 when each holds one entry, else the preset's count. (An overlay step's count is the description's `overlay.size()`.)
std::size_t scene3_steps(const FrameDescription& d);
/// The same without the light: 1 where the camera, the draws, the cards, the air and the lines all hold still.
std::size_t moving_steps(const FrameDescription& d);
/// The same of places and shapes alone: 1 where the camera and all things stand still, whatever their shaders' numbers do. What a view
/// shows of which surface is then the same at every step.
std::size_t placing_steps(const FrameDescription& d);
/// And of the light alone. None where its lamps, sky and fill do not agree on the count, or a step names a value that is
/// not there: neither a hash nor a picture can be made of it.
std::optional<std::size_t> light_steps(const Scene3& s);
/// Whether the light changes in amount and colour alone: each lamp keeps its direction and place wherever it gives light.
/// What a point that holds still sends is then linear in it, so that its mean over the shutter is what the mean light
/// makes of it.
bool only_dims(const Scene3& s);

/// The digest of the section list (NX2), as the description holds it. Injective on the list
/// of view, 3D, layer and overlay-step hashes (the cards' content is inside the 3D section's hash).
inline const Hash& sections_digest(const FrameDescription& d) { return d.digest; }

/// Writes a description by hand: every hash is computed here from the values given, so a
/// description it finishes cannot carry a hash its records do not have. It stores what it is
/// given: it collapses no per-step vector (validate_description says whether the result is in
/// its one encoding).
class DescriptionBuilder {
 public:
  void view(View v);
  void lamp(Lamp l);
  void light(const Light& l);
  void sky(Within<SkyValue> s);
  void sky(SkyPicture p);
  /// A sky that holds still and is `e` on all sides.
  void environment(const Vec3& e);
  void fill(Within<FillValue> f);
  void sent(ir::SentAround s);
  /// Scene3's draw_lamps and lamps_of.
  void draw_lamps(std::vector<ir::DrawLamps> rows, std::vector<std::uint16_t> of);
  /// The next draw, in one run with those before it since the last run3().
  void draw3(Draw3 d);
  void run3(std::shared_ptr<const Run3> run);
  void cutters(std::vector<Cutter> c);
  /// Scene3::origin: zero until told, so that a draw given by a matrix is seen as given.
  void origin(const Vec3d& at);
  /// A card and its content, in paint order.
  void card(std::vector<Mat4> plane, schema::RadiometricDomain domain, std::vector<Draw2> content,
            std::uint32_t entity = 0, bool still = false);
  void density(Density d);
  void lines(Lines l);
  /// The same with what else a card has given in `card`.
  void card(Card card, std::vector<Draw2> content, std::vector<DrawGroup> groups = {});
  /// The next layer in the world, from the back, with a content made before (one may stand in many frames).
  void world_layer(SeenLayer l);
  /// The same with its content given: draws that are Direct, in paint order, and their groups.
  void world_layer(SeenLayer l, std::vector<Draw2> content, std::vector<DrawGroup> groups = {});
  /// The next shutter step's overlay, in resolved paint order, with its header.
  /// `over_scene`: whatever 3D the frame has (OverlayStep::over_scene).
  void overlay_step(std::vector<Draw2> draws, std::optional<OverlayHeader> header = std::nullopt,
                    std::optional<Vec3> base = std::nullopt, std::vector<DrawGroup> groups = {}, bool over_scene = false);
  /// The frame's next effect. A call is sealed here, and what it reads before it (seal).
  void effect(ShaderCall c);
  /// The frame's finish. Its hash is made here.
  void finished(Finish f);
  void above_white(bool may, bool overlay = false) { above_white_ = may, overlay_above_ = overlay; }
  void pin(std::shared_ptr<const void> p);

  /// The description; the builder is left empty.
  std::shared_ptr<const FrameDescription> finish();

 private:
  std::shared_ptr<View> view_;
  void close_run();
  std::shared_ptr<Scene3> scene3_ = std::make_shared<Scene3>();
  BlockArray<Draw3> run3_;  // the run being written
  Vec3d origin_{};
  std::vector<SeenLayer> world_;
  std::vector<std::shared_ptr<const OverlayStep>> overlay_;
  std::vector<std::shared_ptr<const ShaderCall>> effects_;
  std::shared_ptr<const Finish> finish_;
  bool above_white_ = false, overlay_above_ = false;
  std::vector<std::shared_ptr<const void>> pins_;
};

/// Sets a call's hash from its values.
void seal(ShaderCall& c);
/// The digest from the sections' hashes.
void seal(FrameDescription& d);

/// An overlay step that owns `draws`, in resolved paint order, with `groups` over them: a layer's content, or a step
/// written by hand.
std::shared_ptr<const OverlayStep> own_overlay_step(std::vector<Draw2> draws, std::vector<DrawGroup> groups = {},
                                                    std::optional<OverlayHeader> header = std::nullopt);

/// An overlay step over `draws` (pointers into `blocks`) with `header`, and its hashes.
std::shared_ptr<const OverlayStep> make_overlay_step(std::vector<const Draw2*> draws,
                                                     std::vector<std::shared_ptr<const void>> blocks,
                                                     std::optional<OverlayHeader> header);
/// The same with its list hash already made (a worker's writer, which rehashes only the groups
/// that changed): `list` is overlay_list_hash(draws). `draws` is an order that `blocks` or the
/// description's pins hold.
std::shared_ptr<const OverlayStep> make_overlay_step(std::span<const Draw2* const> draws,
                                                     std::vector<std::shared_ptr<const void>> blocks,
                                                     std::optional<OverlayHeader> header, const Hash& list);

/// `step`'s draws and list under `header`, the order shared and not copied (a camera move over a
/// list that holds still).
std::shared_ptr<const OverlayStep> with_header(std::shared_ptr<const OverlayStep> step,
                                               std::optional<OverlayHeader> header);

/// Takes what lies over a finish out of `steps`, one of a frame's or its shutter's: `fixed` tells its draws by their entity
/// (eval/finish.h over_finish). Steps that are equal then are stored once. Gives those of step n / 2 of the n, or null for none;
/// in `earlier`, where it is given, those of the first of two that differ.
std::shared_ptr<const OverlayStep> take_over_finish(std::vector<std::shared_ptr<const OverlayStep>>& steps,
                                                    const std::function<bool(std::uint32_t)>& fixed,
                                                    std::shared_ptr<const OverlayStep>* earlier = nullptr);

/// Whether the frame's steps lie on a base (OverlayStep::base).
bool needs_base(const FrameDescription& d);

/// Whether a step that lies on light, as over a world, blends with it otherwise than by Normal or Plus.
bool blends_with_light(const OverlayStep& s);

/// `step` lying on `base` (OverlayStep::base), its order shared and not copied.
std::shared_ptr<const OverlayStep> with_base(std::shared_ptr<const OverlayStep> step, const Vec3& base);

/// The frame's steps that show a blurred picture where the frame has 3D, marked so (OverlayStep::over_scene).
void mark_over_scene(FrameDescription& d);
std::shared_ptr<const OverlayStep> with_over_scene(std::shared_ptr<const OverlayStep> step);
/// The frame's steps marked as `overlay_above` says (OverlayStep::above).
void mark_above(FrameDescription& d);
std::shared_ptr<const OverlayStep> with_above(std::shared_ptr<const OverlayStep> step);

/// `step` with `groups` over its draws, its order shared and not copied.
std::shared_ptr<const OverlayStep> with_groups(std::shared_ptr<const OverlayStep> step, std::vector<DrawGroup> groups);

/// Whether the description is in the snapshot's one encoding against the preset's
/// `shutter_steps`, as validate_snapshot states it (its per-step vectors, required fields,
/// enum and union values, the values a frame cannot show, finite transforms), and whether every
/// hash it carries is its records' (a generated geometry's hash is its Path32's; a resource
/// holds no path). One SNAPSHOT_INVALID error per offending field, the message starting with
/// the field's path as validate_snapshot names it; empty when valid.
ir::Diagnostics validate_description(const FrameDescription& d, std::uint32_t shutter_steps);

}  // namespace palladion::scene
