// The Slang the engine writes round an author's type: the pushed block, what fills Params from plain words, and the entry.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "palladion/shaderc/kernels.h"
#include "palladion/shaderc/wire/shaderc_generated.h"

namespace palladion::shaderc {

/// The values of schema::ShaderFieldType, ShaderPoint and TexelFormat (cpp/ir/schema/package.fbs), which the build job
/// asserts are these.
enum FieldType : std::uint8_t { kFloat, kInt, kUint, kBool, kTexture, kTextureUint, kSampler, kField1, kField2, kField3, kPoints, kEye };
enum Point : std::uint8_t { kDataTexel, kFrameEffect, kFrameFilter, kMaterial, kPainted, kPaint, kAlongRay, kMatter, kDataRow };
constexpr bool on_surface(std::uint8_t point) { return point == kMaterial || point == kPainted; }
enum Format : std::uint8_t { kHalf, kHalf2, kHalf4, kFloat1, kFloat2, kFloat4, kUint1, kUint2, kUint4 };

/// What the engine pushes to a shader that runs once beside the shader's values: 8 words (the region's origin and extent, the
/// product's extent, the seed, the reach), and after the values and the shader's own handles, the handle of the output
/// and that of the frame, which only an effect and a filter read. A pushed block has 128 bytes. Where the values and
/// handles of a shader pass the 80 left, the values and then the samplers' handles are in memory, and their address is
/// pushed before the handles of its textures: a frame knows those of the textures it makes only as it is recorded.
///
/// One that runs in several passes has 10 words: the region's origin and extent, then three extents of 16 bits a side,
/// that of what this pass writes, the result's and that of what the pass before wrote, with the seed between, and the pass and
/// their count (RepeatWord). The third of its handles is what the pass before wrote. So 64 bytes are left.
///
/// A surface's shader runs in one of two kernels. The one that is shipped shades points of many surfaces at once, whose values
/// and handles, those of its textures too, are in memory (material_points.slang). The one that is examined shades one point,
/// whose numbers it is pushed (kPointParts, and of a painted surface kArrivingParts), and runs on no GPU.
///
/// Something in space too runs in one of two. The one that is shipped walks through it for the lines of sight of a tile
/// (space_rays.slang): it is pushed the addresses of what it is handed and of its records, the values', with the handles of the
/// samplers and the grids, the picture's handle and those of its textures. The one that is examined is asked for one ray, which
/// it is pushed (RayWord).
///
/// A shape's paint too runs in one of two kernels. The one that is shipped writes a picture, the one that is examined paints one
/// point, which it is pushed (PaintWord). A picture is 16 bits a number, four to a pixel, row after row in memory, and the 128
/// bytes pushed are: a float4 of how a place goes with x and with y, one of where the place and its share of the box are at
/// the first pixel, one of how that share goes with x and y; the picture's width, how many rows and from which, the seed;
/// the address of the values, with the handles of the samplers and the grids; those of its textures; the picture's address.
///
/// What gives rows too: the one that is shipped (palladion/graph/made_rows.slang) runs a call to a thread and is pushed the addresses of the
/// numbers, of its meshes' records, of the eye's and of the columns', then the first call, how many, of how many, the seed. The one that is
/// examined makes one call. It is pushed RowsWord, reads its points from textures as wide as a mesh has points (PointsRow), and writes each
/// output of a row it puts into a picture, at (the row's place in the call, the output): numbers into the first, whole ones as bits into the
/// second.
///
/// What a body is made of has no kernel of its own: it is a function that several of the engine's are compiled with (kAskers), whose
/// values and handles are in memory. The one that is examined asks it at one place, which it is pushed (InsideWord).
///
/// A field that is numbers on a grid is given in words, which follow those of the numbers (scene::field_words), and four
/// textures, whose handles stand with the samplers': the package holds them, so a frame knows them before it is recorded.
constexpr std::uint32_t kPushedWords = 32;
constexpr std::uint32_t kGridTextures = 4;
constexpr std::uint32_t grid_axes(std::uint8_t type) { return type >= kField1 && type <= kField3 ? type - kField1 + 1u : 0u; }
constexpr std::uint32_t grid_words(std::uint8_t type) { return 3 * grid_axes(type) + 4; }
enum RepeatWord : std::uint32_t { kOwnExtent = 4, kResultExtent, kRepeatSeed, kBeforeExtent, kPassIndex, kPassCount, kRepeatWords };
constexpr struct {
  const char* name;
  std::uint32_t size;
} kPointParts[] = {{"position", 3}, {"positionX", 3}, {"positionY", 3}, {"own", 3}, {"ownX", 3}, {"ownY", 3}, {"normal", 3}, {"normalX", 3}, {"normalY", 3}, {"flatNormal", 3}, {"toEye", 3},
                   {"front", 1}, {"uv", 2}, {"uvX", 2}, {"uvY", 2}, {"uv2", 2}, {"uv2X", 2}, {"uv2Y", 2}, {"color", 4}, {"colorX", 4}, {"colorY", 4}, {"value", 1}, {"valueX", 1}, {"valueY", 1}, {"tangent", 4}, {"base", 3}, {"frame", 1}, {"cut", 1}, {"insideGiven", 1}};
/// What arrives there, after a point's words: each lamp's in turn, then the rest. An Amount is its value and its slope.
constexpr std::uint32_t kMostLamps = 4;
constexpr struct {
  const char* name;
  std::uint32_t size;
  bool amount = false;
} kLampParts[] = {{"arrives", 3, true}, {"facing", 3, true}, {"light", 3}, {"toLamp", 3}}, kArrivingParts[] = {{"together", 3, true}, {"open", 3, true}, {"around", 3}, {"rest", 3}, {"highlight", 3}, {"unshaded", 3}, {"shine", 3, true}};
/// Of `reads` in what is baked: the bit of the first of kArrivingParts, set where the code looks at it (eval::ArrivingUses).
constexpr std::uint32_t kUsesFrom = 16;
/// And past room for more of those: set where the code can give an opacity.
constexpr std::uint32_t kStatesPlace = 1u << 23;  // where it states where its light is asked (material_points.slang)
constexpr std::uint32_t kLetsThrough = 1u << 24;
constexpr std::uint32_t kLampWords = 12, kArrivingWords = kMostLamps * kLampWords + 21;
/// Where parts begin among a point's words; then a word with a 1 where the kernel is to store what the shader reads, and one that is
/// always 1, which only code that can give an opacity looks at.
enum PointWord : std::uint32_t { kPointFront = 33, kPointUv = 34, kPointUv2 = 40, kPointColor = 46, kPointValue = 58, kPointTangent = 61, kPointBase = 65, kPointFrame = 68, kPointCut = 69, kPointInsideGiven = 70, kPointAsks = 71, kPointOne = 72, kPointWords = 73 };

enum RayWord : std::uint32_t { kRayFrom = 0, kRayTowards = 3, kRayNear = 6, kRayFar, kRayWidth, kRaySpread, kRayOpening, kRaySharp, kRayFirst, kRaySeed, kRayAsks, kRayWords };  // kRayAsks: 1 where the kernel is to say whether it is asked once
/// Of a shape's paint: the place, its share of the box, and what each changes by to the next pixel in x and y; then these.
enum PaintWord : std::uint32_t { kPaintSeed = 12, kPaintAsks = 13, kPaintWords = 14 };

/// What a Matter is told: a place, how wide what is asked for is, the time, the depth; then what holds for the whole body where the type
/// doesn't say it, its way, its light and its colour; and one word that is always 1, which only code that can say a way looks at.
enum InsideWord : std::uint32_t { kInPlace = 0, kInWidth = 3, kInSeconds, kInDepth, kInWay, kInLight = 9, kInColor = 12, kInOne = 15, kInsideWords };
/// Of `reads` in what is baked (palladion/eval/shaders.h): it looks at the depth, it can leave its colour unsaid (and of a surface's: it looks at the
/// surface's own), it can say a way, and it draws by where a point lies.
constexpr std::uint32_t kReadsDepth = 1u << 5, kUsesBase = 1u << 25, kGivesWay = 1u << 27, kDrawsByPlace = 1u << 28;
/// What of it the kernels that are shipped are given with the values of Params, as fields after them, each only where the type looks at it.
/// No field of Params has a dot. The colour comes with the look of the surface that asks.
constexpr struct {
  const char* name;
  std::uint32_t size, word;
} kInsideFields[] = {{"at.seconds", 1, kInSeconds}, {"inside.way", 3, kInWay}, {"inside.light", 3, kInLight}};
/// And of one that looks at its place or its width, how the surface that asks lies in the body at rest: three rows of a matrix (eval::RestPlace).
constexpr const char* kRestField = "inside.rest";
inline bool engines(const wire::FieldT& f) {
  bool of = f.name == kRestField;
  for (const auto& k : kInsideFields) of = of || f.name == k.name;
  return of;
}
/// And of a shader with formulas, before those: what each is given, by the name of its field with this after it.
constexpr const char* kGivenField = ".given";
inline bool given(const wire::FieldT& f) { return f.name.ends_with(kGivenField); }

/// Which call, of how many, the seed, a 1 where the kernel is to say its `run`; how many points each mesh has; the eye's rows and its place.
constexpr std::uint32_t kMostPoints = 16, kEyeRows = 5;
enum RowsWord : std::uint32_t { kRowsCall = 0, kRowsCalls, kRowsSeed, kRowsAsks, kRowsCounts, kRowsEye = kRowsCounts + kMostPoints, kRowsWords = kRowsEye + 4 * kEyeRows };
/// The rows of a mesh's texture: in the space of the rows, and in its own.
enum PointsRow : std::uint32_t { kPointsPlace = 0, kPointsNormal, kPointsOwnPlace, kPointsOwnNormal, kPointsRows };
/// Written by the examined kernel in place of an output's number, the second coordinate: at the mesh's place, the number of a point that it
/// doesn't have; and the `run`.
constexpr std::uint32_t kPastPoints = 0xffff, kSaysRun = 0xfffe;
constexpr const char* kThere = "there";

struct Block {
  bool repeats = false, surface = false, painted = false, paint = false, space = false, inside = false, rows = false;
  std::uint32_t words = 0;    // of numbers, with one unused where their count is odd
  std::uint32_t handles = 0, textures = 0;  // the textures among them that a frame may have made
  bool far = false;
  std::uint32_t wrapper_words() const { return painted ? kPointWords + kArrivingWords : surface ? kPointWords : paint ? kPaintWords : space ? kRayWords : inside ? kInsideWords : rows ? kRowsWords : repeats ? kRepeatWords : 8; }
  std::uint32_t wrapper_handles() const { return repeats ? 3 : 2; }
  std::uint32_t most_bytes() const { return 4 * (kPushedWords - wrapper_words() - 2 * wrapper_handles()); }
  std::uint32_t most_textures() const { return most_bytes() / 8 - 1; }  // beside an address
  std::uint32_t handles_from() const { return wrapper_words() + words; }  // in the block that pushes everything
  std::uint32_t handles_to() const { return handles_from() + 2 * handles; }
  std::uint32_t leaves() const { return handles_to() + 2 * wrapper_handles(); }
};
Block block_of(const std::vector<std::unique_ptr<wire::FieldT>>& fields, bool repeats, std::uint8_t point = kDataTexel);

/// Of a field that is an array, what its row in the messages does not tell: a matrix's rows and an array's entries are one
/// count there.
struct Table {
  std::uint32_t entries = 0, rows = 1;  // 0: no array; and the rows of each entry, a matrix's
  bool in_place = false;                // in the code that is shipped the field is a type of tables.slang, not an array
};
/// An array of no more entries is given entry by entry, and what the checker knows of each it knows by itself. Of a longer one
/// that is what the compiler's time went to: 240 rows took it 20 s, and it takes 0.1 s to give them at once.
constexpr std::uint32_t kFewEntries = 8;
/// That type for a field, or nothing where there is none.
std::string table_type(const wire::FieldT& field, const Table& table);

struct Kernel {
  Point point;
  Format format;  // a DataTexel's
  std::string module_path, type_name;
  double frame_height = 0;
  bool repeats = false, sized = false;  // it is an IFramePasses or an IDataPasses; and an IPassSize
  bool placed = false;                  // an ILitAtPlace
  std::uint32_t seed = 0, reads = 0;    // a Matter's: its random numbers' source, and kReadsDepth
  std::uint32_t told = 0;               // of a painted surface's kernel that is shipped: material_points.slang's `told`
  const std::vector<std::unique_ptr<wire::FieldT>>* outputs = nullptr;  // of what gives rows, the fields of its Row
  bool says_there = false;                                              // and whether it says which are there; `there` is written as it is
  bool asks_there = false;                                              // the kernel that this is found out by: all is written, `there` with it
  std::string formulas, asked;          // the code of its formulas, and the statements that give its Params theirs; or nothing (formula_code)
};
/// A field of Params that is a formula (palladion.shader's Formula1 to Formula4): which of the request's it is, or below 0 where none is given:
/// -1 for the first of those, and so on.
struct FormulaField {
  std::string name, type;  // as Params declares it
  int which = -1;
  bool color = false;
};
/// Kernel's `formulas` and `asked`. The first exports what palladion.shader asks (PldFormulas): each wrapper is a module of its own and is
/// linked with it by itself.
/// `marked`: one that isn't given answers with a constant that no compiler knows the value of, by a number from kMissing + 1 on. Where the
/// code still has it, something hangs on an answer that nobody gives.
constexpr std::uint32_t kMissing = 41000;
void formula_code(Kernel& kernel, const std::vector<FormulaField>& fields, const std::vector<std::unique_ptr<wire::FormulaT>>& formulas, bool marked = false);
/// Of a type that states where its light is asked, the kernel that asks it (wrapper's `place`).
constexpr const char* kPlaceKernel = "light_place.v1";
const char* kernel_name(Point point, Format format, bool repeats);
constexpr const char* kEntry = "csPackage";

/// `far`: read the values through their address; of a surface's shader, the kernel that is shipped.
/// `tables` has a row for each field.
std::string wrapper(const Kernel& kernel, const std::vector<std::unique_ptr<wire::FieldT>>& fields, const std::vector<Table>& tables, bool far);
/// Of an ILitAtPlace, the kernel that asks its `place`. The one that is examined is pushed a surface's point as `eval`'s is, whose
/// words for `own`, `normal`, `uv`, `uv2`, `color` and `value` are those of a PlacePoint, and stores PlaceSaid.
std::string place_wrapper(const Kernel& kernel, const std::vector<std::unique_ptr<wire::FieldT>>& fields, const std::vector<Table>& tables, bool far);
/// Of a Matter, the one that asks it at a place, which is examined. It stores MatterSaid.
std::string matter_wrapper(const Kernel& kernel, const std::vector<std::unique_ptr<wire::FieldT>>& fields, const std::vector<Table>& tables);
enum MatterSaid : std::uint32_t { kSaidWay = 0, kSaidLight = 3 };  // floats: the least of its way, and of its light
/// And of the kernels that are compiled with it those that ask it, each with a wrapper of its own, by its place here (Compile.asks):
/// whoever gets below a skin in a way of its own is another. `fields` are those of Params and those of kInsideFields that the type
/// looks at.
struct Asker {
  const char* (*kernel)();  // its name
  std::string (*wrapper)(const Kernel& kernel, const std::vector<std::unique_ptr<wire::FieldT>>& fields, const std::vector<Table>& tables);
};
/// A face: where a body is cut open, or a surface that was carved out of it. Lit as a surface's material, in the same layout.
std::string matter_face(const Kernel& kernel, const std::vector<std::unique_ptr<wire::FieldT>>& fields, const std::vector<Table>& tables);
constexpr Asker kAskers[] = {{matter_kernel, matter_face}};
enum PlaceSaid : std::uint32_t { kSaidLength, kSaidClear };  // floats: the square of its normal's length; `clear`
/// What passes.h runs: the count of passes, the size of one, and whether the type gives sizes.
std::string passes_wrapper(const Kernel& kernel, const std::vector<std::unique_ptr<wire::FieldT>>& fields, const std::vector<Table>& tables);

}  // namespace palladion::shaderc
