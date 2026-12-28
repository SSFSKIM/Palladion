// The shaders a package brings with it (package.fbs Shader; C12 N6): what a scene may state of one, and what of it the
// build has to have made.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

#include "palladion/eval/expr_graph.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

/// Each Shader and ShaderValue node by what it names and where it lies, Composition.effects, Surface.shader, and, for a shader with its
/// row in Baked.shaders, its values, textures, samplers and Points against its fields: every field given once, in as many numbers
/// as its type has. Which surfaces have points to read is check_tables' (tables.h). SHADER_INVALID; SHADER_FIELD for a field.
bool check_shaders(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

/// The place in Baked.shaders of what the build made of Shader node `node`'s source, or -1.
std::int64_t baked_shader(const schema::ScenePackage& package, std::uint32_t node);

/// A formula that a scene gives a field of a shader (package.fbs ShaderFormula), by itself: `graph` has what `outputs` reach. Of its Params
/// the first `takes` are what the shader asks it at, and the `given` after those values of the shader, `<field>.given`.
struct FieldFormula {
  std::string field;
  std::uint32_t takes = 0, given = 0;
  Graph graph;
  std::vector<std::uint32_t> outputs;
};
/// Those of Shader node `node`, in its order. The package has passed check_shaders, or this is what that asks of it. `whole`: the
/// composition's graph, read when the first formula is met and kept there for the next node.
std::vector<FieldFormula> formulas_of(const schema::Composition& composition, std::uint32_t node, std::optional<Graph>& whole);
/// H("palladion.eval.shader-formulas.v1", each formula): Shader.formula_key, zero for none. The number goes up with what
/// cpp/render/expr's emit_slang writes for a formula.
ir::Hash formula_key(const std::vector<FieldFormula>& formulas);
/// A Hash256 of the record, zero where it is absent.
ir::Hash key_of(const schema::Hash256* h);
/// What a formula's values are named by, after its field (BakedShader.fields).
inline constexpr const char* kGivenField = ".given";

/// The Shader nodes that `Composition.effects` and the surfaces lead to, themselves and through the textures they read, each
/// after those it reads. The package has passed check_shaders.
std::vector<std::uint32_t> shaders_in_use(const schema::Composition& composition);
/// Those that Shader node `node` leads to, itself among them, likewise.
std::vector<std::uint32_t> shaders_of(const schema::Composition& composition, std::uint32_t node);

/// The SampledField and the Footage nodes that those read, ascending, each once.
std::vector<std::uint32_t> fields_of(const schema::Composition& composition, std::uint32_t node);

/// Whether a surface wears a shader of this point (Surface.shader): a material, or what a thing was carved out of.
constexpr bool on_surface(schema::ShaderPoint p) { return p == schema::ShaderPoint::SurfaceMaterial || p == schema::ShaderPoint::PaintedSurface || p == schema::ShaderPoint::Matter; }
/// The ShaderValue nodes that give Shader node `node` its fields' numbers, ascending; none of a node that is no Shader.
std::vector<std::uint32_t> values_of(const schema::Composition& composition, std::uint32_t node);
/// The Light nodes that Shader node `node` names (Shader.lamps), in its order.
std::vector<std::uint32_t> lamps_of(const schema::Composition& composition, std::uint32_t node);

/// What an ISurfaceMaterial's or an IPaintedSurface's `reads` asks for (shaders/package/palladion/shader.slang, kReads*).
enum MaterialReads : std::uint32_t { kReadsUv = 1, kReadsUv2 = 2, kReadsColor = 4, kReadsValue = 8, kAskedOnce = 16 };
/// And in BakedShader.reads what of the light a painted surface's code looks at.
enum ArrivingUses : std::uint32_t { kUsesTogether = 1u << 16, kUsesOpen = 1u << 17, kUsesAround = 1u << 18, kUsesRest = 1u << 19, kUsesHighlight = 1u << 20, kUsesUnshaded = 1u << 21, kUsesShine = 1u << 22 };
/// Its answer before packing is affine in the shadow shares and openness, and uses no slopes. Absent (including older
/// packages): fit as for a shader which puts a step over the light.
inline constexpr std::uint32_t kAffineShares = 1u << 29;
/// And there, of either kind: its code can return an opacity below 1 (Material.withOpacity).
inline constexpr std::uint32_t kLetsThrough = 1u << 24;
/// And there, of anything that solids wear: its code draws by where a point lies (shaderc's draws_by_place), so that a line of it may be
/// thinner than a pixel. A view's points are asked at a second place of their pixels for that alone (render::materials::Often).
inline constexpr std::uint32_t kDrawsByPlace = 1u << 28;
/// And there, of a painted surface: it says where its light is asked (ILitAtPlace), as marks of a brush do.
inline constexpr std::uint32_t kStatesPlace = 1u << 23;
/// And there, of a Matter: its code looks at `at.depth`, so that whoever asks works it out; and it can say a way, so that light may get
/// into it. Without the second it is opaque everywhere, unless the body states a way.
inline constexpr std::uint32_t kReadsDepth = 1u << 5, kGivesWay = 1u << 27;
/// Of an AlongRay: its code looks neither at `ray.near` nor at `ray.far`, so each part of a ray answers as the whole does and nothing tells where
/// along it the light lies. Then another view's walk can't stand for one of its own (view3d's served_by_one).
inline constexpr std::uint32_t kWithoutPlace = 1u << 26;
/// Of either kind of a surface's and of a Matter: its code looks at the surface's own colour (MaterialPoint.base; of a Matter: it may leave
/// its colour unsaid somewhere, which is then BaseColor). Without it BaseColor is only what indirect light goes by.
inline constexpr std::uint32_t kUsesBase = 1u << 25;
/// The fields of a Matter's row that its Params doesn't declare (BakedShader.fields).
inline constexpr const char *kSecondsField = "at.seconds", *kInsideWayField = "inside.way", *kInsideLightField = "inside.light", *kInsideRestField = "inside.rest";
/// A surface's own space in that of its body at rest, in metres, three rows of four: what `inside.rest` gives, by which a kernel makes
/// `at.place` and `at.width` of a surface's own. The one place where a body's metres come in: the trial's box goes through it too. Every
/// surface's is this until it can state one (Surface.at_rest).
using RestPlace = std::array<double, 12>;
/// Of what a surface states of it and the size that it has at the moment asked about (S::PropertyId::RestSize).
inline RestPlace at_rest_of(RestPlace stated, double x, double y, double z) {
  for (std::size_t c = 0; c < 4; ++c) stated[c] *= x, stated[4 + c] *= y, stated[8 + c] *= z;
  return stated;
}
inline constexpr RestPlace kRestPlace{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
/// The kernel in BakedShader.codes that asks a painted surface where its light is asked (palladion.shader's ILitAtPlace); only one
/// that says has it. cpp/shaderc's wrapper.h.
inline constexpr const char* kPlaceKernel = "light_place.v1";

/// Whether a field holds numbers, which ShaderValue nodes give.
inline bool holds_numbers(schema::ShaderFieldType t) {
  return t == schema::ShaderFieldType::Float || t == schema::ShaderFieldType::Int || t == schema::ShaderFieldType::Uint ||
         t == schema::ShaderFieldType::Bool;
}

/// Whether `size` numbers of one ShaderValue are the whole of an array of single numbers (package.fbs ShaderValue).
inline bool is_whole_array(const schema::ShaderField& f, std::uint32_t size) { return f.size() == 1 && f.elements() > 1 && f.elements() == size; }

/// Whether the engine finds what a field reads, and the scene gives it no value: a DataRow's Eye.
inline bool is_engines(schema::ShaderFieldType t) { return t == schema::ShaderFieldType::Eye; }

/// The axes of the grid that a field reads (Field1 to Field3); 0 for any other.
inline std::uint32_t grid_axes(schema::ShaderFieldType t) {
  return t >= schema::ShaderFieldType::Field1 && t <= schema::ShaderFieldType::Field3 ? std::uint32_t(t) - std::uint32_t(schema::ShaderFieldType::Field1) + 1 : 0;
}

/// A number of the scene as the 32 bits a field of this type holds: a float's; the nearest integer, ties to even, as far
/// as the type reaches; 1 for a bool that is not 0. `given` is finite.
std::uint32_t field_bits(schema::ShaderFieldType type, double given);
/// Those of a number that a formula is given (kGivenField): of the 32-bit float whatever it is, an infinite one and -0 too, whose sign a
/// formula may turn on. What is no number is one word, whichever processor worked it out.
std::uint32_t bare_bits(double given);

/// Why these bytes are no ShaderSource, or nothing.
std::string shader_source_problem(std::span<const std::uint8_t> bytes);

}  // namespace palladion::eval
