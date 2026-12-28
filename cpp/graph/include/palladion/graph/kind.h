// A node kind's logical half (C12 N3, contract NX6): what a node *is*. It fixes types and the key and is frozen with
// X4 and X5; how a node is run (implementations, forms, fused forms) is the executable half and never reaches a key.
//
// A kind is registered by an explicit call (registry.h; no static initialisers) by the child that owns it. Its id is
// stable and never reused for another meaning. Its rules are checked per node when a graph is built (graph.h), and a
// node that breaks one is refused naming the node, the port and the rule (T1 to T12, check.h).
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/graph/types.h"
#include "palladion/ir/hash.h"

namespace palladion::graph {

// ---- Parameters -------------------------------------------------------------------------------------------------

/// A parameter's type. Every value enters the node's hash as a fixed-width part: F32 as `count` floats of four bytes
/// each (nothing normalised), U32 and Enum as u32, I32 as its u32 bits, Bool as u8, Hash as its 32 bytes. A Hash
/// parameter names a package resource (a texture, a kernel's source) by its content hash; a table index or a handle is
/// never a parameter.
enum class ParamType : std::uint8_t { F32, U32, I32, Bool, Enum, Hash };

inline constexpr std::size_t kMaxFloats = 16;

struct ParamDecl {
  std::string name;
  ParamType type = ParamType::F32;
  std::uint8_t count = 1;             // F32: a fixed array of 1 to kMaxFloats floats
  std::vector<std::uint32_t> values;  // Enum: the listed values (T12)
  /// A shape parameter may change which passes exist (a count, a flag, a format) and reaches the plan; a value reaches
  /// kernels as data only. Both enter the hash.
  bool shape = false;
  /// A shape parameter that follows from the node's others and the preset (how often a package's kernel runs, which may
  /// depend on the output's size). It reaches the plan as any other does, and never the node's hash: a frame key names no
  /// size. Whoever adds the node works it out, so two nodes of one hash and one preset have the same.
  bool derived = false;
};

/// One parameter's value.
struct Value {
  ParamType type = ParamType::U32;
  std::array<float, kMaxFloats> f{};
  std::uint8_t count = 0;  // F32
  std::uint32_t u = 0;     // U32, Enum, Bool (0 or 1)
  std::int32_t i = 0;      // I32
  ir::Hash hash;           // Hash

  static Value f32(float v);
  static Value f32s(std::span<const float> v);
  template <std::size_t N>
  static Value f32s(const std::array<float, N>& v) {
    return f32s(std::span<const float>(v.data(), N));
  }
  static Value u32(std::uint32_t v);
  static Value i32(std::int32_t v);
  static Value boolean(bool v);
  static Value enumeration(std::uint32_t v);
  static Value of(const ir::Hash& h);
  bool operator==(const Value&) const = default;
};

/// A node's parameter values, in its kind's declared order.
using Params = std::vector<Value>;

// ---- Ports ------------------------------------------------------------------------------------------------------

/// A node's output ports: `Main`, and `Ids` (the entity buffer) on a kind that has one.
enum class Port : std::uint8_t { Main = 0, Ids = 1 };

/// Which elements of an input port a kind reads the ids of (the entity buffer, NX6): data of the kind, a closed set of
/// forms, none of which reads a parameter. `All`: every element. `First`: element 0 alone. A single port has one
/// element, whose ids both forms read, absent or present; of an empty list, both read none.
enum class IdsRead : std::uint8_t { All, First };

/// An input port: one product or an ordered list of them, of a declared type. Its domain, structure and coverage are
/// declared; its raster is declared or is the node's (T6).
struct PortDecl {
  std::string name;
  Domain domain = Domain::Data;
  Structure structure = Structure::PerPixel;
  Coverage coverage = Coverage::None;
  std::optional<Raster> raster;  // none: the node's raster
  bool list = false;
  /// A single port may be absent; a list port's elements may each be absent.
  bool optional = false;
  /// A Data port that reads a rendered image at another raster; T6 then wants a render-to-texture kind on the edge.
  bool resampled = false;
  /// Of a Data port whose kernel reads whole textures, at places that it chooses: it takes a table as well (Records), which a
  /// texture of an extent of its own is that comes with smaller copies of itself, as a shown view's (render/pictures/map.h).
  bool tables = false;
  /// Reads products of other frames, each element at a stated offset in frames (never zero, B19). A frame outside the
  /// scene's own frame range has no product: the element is then absent, whatever range a job asks for.
  bool other_frames = false;
  /// Reads whole pictures, of any context of the frame (graph.h). What it reads has shared storage whatever its own kind
  /// says (plan.h, Storage): the resolver is asked, and frames that read an equal one draw it once. No fused form reaches
  /// through the port, and no region is granted through it: a work takes its data from its last link's frame and
  /// context. It reads no ids (two contexts may number their entities differently), declares `All`, and is no port that
  /// reads other frames.
  bool other_contexts = false;
  /// The elements whose ids the kind reads, where its own ids are demanded. The walk that demands ids follows only
  /// these from a node (plan.h), and an implementation is bound the ids of these alone: a fragment naming another
  /// element's ids is refused when it is lowered, and on the Step axis an undeclared element's ids are bound to nothing.
  /// A port that reads other frames reads no ids (they are frame-local) and declares none but `All`.
  IdsRead ids_reads = IdsRead::All;
  /// What it reads follows from the node's parameters and only says who makes it: it never enters the node's hash. Two nodes
  /// of one hash are the same bytes, whether what they need of it comes through the port or from elsewhere.
  bool derived = false;
};

/// The input types a node's kind computes its output type from: per port, per element, the producer's type (none for
/// an absent element).
struct NodeKind;
struct TypeArgs {
  const NodeKind* kind = nullptr;
  std::span<const std::vector<std::optional<ProductType>>> inputs;
  std::span<const Value> params;
  /// The first present element of port `p`, or none.
  const ProductType* first(std::size_t p) const;
};

// ---- What a kind declares ---------------------------------------------------------------------------------------

/// The engine's conversion kinds, the only places a domain changes (T2), structure is reduced (T3) or coverage is
/// consumed (T4). The view transform and the sRGB encode and decode exist only inside the composite.
enum class Conversion : std::uint8_t {
  None,
  Ingest,           // a tagged source into the working encoding: Data to SceneLinear or DisplayLinear
  View3d,           // the 3D view, with its own resolve: samples to the backdrop triple
  Composite,        // the triple and the overlays to display-linear: the view transform, sRGB decode, averaging
  OutputEncode,     // display-linear to the sink's encoding
  RenderToTexture,  // a layer, a picture or a view into a texture another node reads resampled, or a table of it
  Finish,           // a picture, and an overlay that is laid on it, to display-linear (stage 6)
};

/// Stage 3's restricted form (4.12): so that light cannot move without its coverage, a stage 3 kind is a spreading
/// kind (weights only, applied alike to O, W and S), a radiance kind (a pointwise map on S/W), or their sum.
enum class SceneForm : std::uint8_t { None, Spreading, Radiance, Sum };

/// What a node with reach does to the entity buffer: `Keep` passes ids through, read where the geometry is (a blur, a
/// glow, a shadow); `Remap` supplies the inverse of its coordinate map and the engine fetches the nearest id (a warp, a
/// displacement, a placed view). A package kernel is Keep only.
enum class EntityRule : std::uint8_t { Keep, Remap };

/// `Frame`: nodes of equal hash in one frame are one node. `Shared`: its product may also be read by other frames
/// (4.6's shared-derived class). Either way the bytes are a function of the hash alone: of the frame's data that made
/// them, whichever frame's or context's it is, nothing may show that the hash does not cover.
enum class Reuse : std::uint8_t { Frame, Shared };

struct NodeKind {
  std::string id;  // "engine.view3d", "t.blur"; never reused for another meaning
  Stage stage = Stage::Frame;
  Conversion conversion = Conversion::None;
  SceneForm scene_form = SceneForm::None;
  std::vector<PortDecl> inputs;
  std::vector<ParamDecl> params;
  /// The `main` port's type, from the input types and the parameters.
  std::function<ProductType(const TypeArgs&)> output;
  /// Whether the kind has an `ids` port (the entity buffer, composited by the nodes that composite the picture).
  bool ids = false;
  /// When `holds` is true of the parameters the node is absent and its consumers read input port `input` (a single
  /// port, of the output's type). A kind with no identity declares none.
  struct Identity {
    std::function<bool(std::span<const Value>)> holds;
    std::size_t input = 0;
  };
  std::optional<Identity> identity;
  /// How far a node moves or spreads pixels, in pixels of its output raster, as an upper bound from the parameters;
  /// none or zero is pointwise.
  std::function<std::uint32_t(std::span<const Value>)> reach;
  /// Required of a node whose reach is not zero (T11).
  std::optional<EntityRule> entity;
  Reuse reuse = Reuse::Frame;
  /// Its kernels draw random numbers, seeded from the node's hash and a sample index; no node is given a frame index.
  bool stochastic = false;
  /// An output kind (stage 7, an output encode, reading the picture alone) whose product is the frame cache's stored
  /// layout, RGBA8 sRGB-encoded: a cache write roots a node of such a kind (`roots`, graph.h). Types alone cannot tell
  /// it from another output kind of the same type.
  bool frame_cache = false;

  /// The index of the port or parameter named `name`, or none.
  std::optional<std::size_t> port(std::string_view name) const;
  std::optional<std::size_t> param(std::string_view name) const;
};

/// An output type helper: port `p`'s declared domain, structure and coverage, at the raster of its first present
/// element (or, with none present, the port's declared raster or the frame's grid of view 0).
std::function<ProductType(const TypeArgs&)> as_port(std::size_t p);
/// An output type helper: a fixed type.
std::function<ProductType(const TypeArgs&)> fixed(ProductType t);

/// Whether a kind reads the ids of element `e` of input port `port` (PortDecl::ids_reads).
bool reads_ids(const PortDecl& port, std::uint32_t e);

/// Whether a kind's declaration is well formed (ids, ports, parameters, identity), with the reason when it is not.
bool well_formed(const NodeKind& k, std::string* error = nullptr);

}  // namespace palladion::graph
