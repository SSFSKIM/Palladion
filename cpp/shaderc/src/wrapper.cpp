#include "wrapper.h"

#include <array>
#include <cstdio>
#include <map>
#include <utility>

#include "palladion/shaderc/kernels.h"

namespace palladion::shaderc {
namespace {

bool numbers(std::uint8_t type) { return type <= kBool; }

const char* handle_type(std::uint8_t type) { return type == kTexture ? "Tex2D" : type == kTextureUint ? "Tex2DUint" : "Sampler"; }

/// A row of a field's numbers, or one of them.
std::string row_type(const wire::FieldT& f) {
  static const char* const names[] = {"float", "int", "uint", "bool"};
  return std::string(names[f.type]) + (f.size > 1 ? std::to_string(f.size) : "");
}

std::string matrix_type(const wire::FieldT& f, std::uint32_t rows) {
  const std::string row = row_type(f);
  return f.size > 1 ? row.substr(0, row.size() - 1) + std::to_string(rows) + "x" + row.back() : row + std::to_string(rows) + "x1";
}

/// A row's words from `at` as an expression of its type.
std::string value(const wire::FieldT& f, const std::string& words, std::uint32_t at) {
  std::string s = row_type(f) + "(";
  for (std::uint32_t k = 0; k < f.size; ++k) {
    const std::string w = words + "[" + std::to_string(at + k) + "]";
    s += (k ? ", " : "") + (f.type == kFloat ? "asfloat(" + w + ")" : f.type == kInt ? "asint(" + w + ")" : f.type == kBool ? w + " != 0u" : w);
  }
  return s + ")";
}

constexpr const char* kSetters =  // an element of an array, of a matrix, and of an array of matrices
    "void pldSet<T, let N : int>(inout T[N] a, int k, T v) { a[k] = v; }\n"
    "void pldSet<T : __BuiltinType, let R : int, let C : int>(inout matrix<T, R, C> m, int k, vector<T, C> v) { m[k] = v; }\n"
    "void pldSet<T : __BuiltinType, let N : int, let R : int, let C : int>(inout matrix<T, R, C>[N] a, int k, vector<T, C> v) { a[k / R][k % R] = v; }\n";

/// The statements that give `f`, a number, its value from `words` at `at`, which goes on past it.
std::string filled(const wire::FieldT& f, const std::string& words, std::uint32_t& at) {
  std::string s;
  // m[element] is a matrix's row or an array's entry, and [a][row] an entry's row: one after another either way. Only the
  // type knows which, so the wrapper asks it.
  for (std::uint32_t e = 0; e < f.elements; ++e, at += f.size) {
    const std::string v = value(f, words, at);
    if (f.elements == 1) s += "    p." + f.name + " = " + v + ";\n";
    else s += "    pldSet(p." + f.name + ", " + std::to_string(e) + ", " + v + ");\n";
  }
  return s;
}

/// And that give `f`, numbers on a grid, its own: its words from `at` on, and its handles.
std::string filled_grid(const wire::FieldT& f, const std::string& words, std::uint32_t& at, const std::array<std::string, kGridTextures>& handles) {
  const std::uint32_t axes = grid_axes(f.type);
  const auto word = [&](std::uint32_t k) { return words + "[" + std::to_string(at + k) + "]"; };
  const auto three = [&](std::uint32_t part, const char* none) {
    std::string s;
    for (std::uint32_t a = 0; a < 3; ++a) s += a < axes ? word(part * axes + a) + ", " : std::string(none) + ", ";
    return s;
  };
  std::string s = "    p." + f.name + " = Field" + std::to_string(axes) + "<float" + (f.size > 1 ? std::to_string(f.size) : "") + ">(FieldGrid(uint4(" + three(0, "1u") + word(3 * axes) + "), uint4(" + three(1, "0u") + word(3 * axes + 1) + "), uint4(" + three(2, "0x3f800000u") + word(3 * axes + 2) +
                  "), " + word(3 * axes + 3);
  for (const std::string& h : handles) s += ", " + h;
  at += grid_words(f.type);
  return s + "));\n";
}

/// The numbers of a block, and the statements that fill Params from them. They lie one after another as the engine gives them
/// (block_of).
class Numbers {
 public:
  enum Lie {
    Pushed,
    Unlaid,  // in a block that no GPU sees: a type's layout there is its numbers alone, and a long array is a member of its own
    Far,     // through the address of a block that begins with them
  };
  Numbers(const std::vector<std::unique_ptr<wire::FieldT>>& fields, const std::vector<Table>& tables, std::uint32_t words, std::string from, Lie lie)
      : fields_(fields), tables_(tables), words_(words), from_(std::move(from)), lie_(lie) {}

  void field(std::size_t k) {
    const wire::FieldT& f = *fields_[k];
    const Table& t = tables_[k];
    const std::string type = table_type(f, t);
    if (lie_ == Unlaid && t.entries > kFewEntries && !type.empty()) {
      close();
      const std::string name = "pldTable" + std::to_string(k);
      // The engine's words lie by rows. So does a matrix of floats here; one of whole numbers does where it says so.
      members_ += (t.rows > 1 ? (f.type == kFloat ? "" : "row_major ") + matrix_type(f, t.rows) : row_type(f)) + " " + name + "[" + std::to_string(t.entries) + "]; ";
      fill_ += "    p." + f.name + " = " + from_ + name + ";\n";
      before_ += std::uint32_t(f.size) * f.elements;
    } else if (lie_ == Far && !type.empty() && (t.in_place || t.entries > kFewEntries)) {
      const std::string table = type + "((uint*)" + from_.substr(0, from_.size() - 2) + " + " + std::to_string(at_) + ")";
      if (t.in_place) fill_ += "    p." + f.name + " = " + table + ";\n";
      else fill_ += "    { const " + type + " t = " + table + "; for (int i = 0; i < " + std::to_string(t.entries) + "; ++i) p." + f.name + "[i] = t[i]; }\n";
      at_ += std::uint32_t(f.size) * f.elements;
    } else {
      fill_ += filled(f, words(), at_);
    }
  }
  /// One that Params doesn't declare: its value, for whoever writes the kernel.
  std::string engines(std::size_t k) {
    const wire::FieldT& f = *fields_[k];
    std::string s;
    for (std::uint32_t e = 0; e < f.elements; ++e, at_ += f.size) s += (e ? ", " : "") + value(f, words(), at_);
    return f.elements > 1 ? matrix_type(f, f.elements) + "(" + s + ")" : s;
  }
  /// After all that are plain numbers.
  void grid(const wire::FieldT& f, const std::array<std::string, kGridTextures>& handles) { fill_ += filled_grid(f, words(), at_, handles); }
  void statement(const std::string& s) { fill_ += s; }

  std::string members() {
    at_ = words_ - before_;  // with the one that is unused
    close();
    return members_;
  }
  const std::string& fill() const { return fill_; }

 private:
  std::string words() const { return from_ + "pldWords" + (run_ ? std::to_string(run_) : ""); }
  void close() {
    if (at_) members_ += "uint pldWords" + (run_ ? std::to_string(run_) : "") + "[" + std::to_string(at_) + "]; ";
    before_ += std::exchange(at_, 0), ++run_;
  }

  const std::vector<std::unique_ptr<wire::FieldT>>& fields_;
  const std::vector<Table>& tables_;
  const std::uint32_t words_;
  const std::string from_;
  const Lie lie_;
  std::string members_, fill_;
  std::uint32_t before_ = 0, at_ = 0, run_ = 0;  // the words before this run of them, those in it, and which it is
};

/// In a kernel that has run a surface's shader: only one whose code can give an opacity looks at that word.
const std::string kAsksOpacity = "    if (gaveOpacity() && pldPush.pldPoint[" + std::to_string(std::uint32_t(kPointOne)) + "] == 0u) pldPush.output[t.xy] = 0u;\n";
/// A surface's shader on one point.
std::string examined_surface(const Kernel& k, const std::string& values, const std::string& fill) {
  const bool painted = k.point == kPainted;
  std::string s = "struct PldPush { uint pldPoint[" + std::to_string(kPointWords + (painted ? kArrivingWords : 0)) + "]; " + values +
                  "DescriptorHandle<RWTexture2D<uint4>> output; Tex2D input; };\n"
                  "[[vk::push_constant]] ConstantBuffer<PldPush> pldPush;\n"
                  "[shader(\"compute\")] [numthreads(1, 1, 1)]\n"
                  "void " + kEntry + "(uint3 t : SV_DispatchThreadID) {\n"
                  "    if (pldPush.pldPoint[" + std::to_string(std::uint32_t(kPointAsks)) + "] != 0u) {\n"
                  "        pldPush.output[t.xy] = uint4(" + k.type_name + "::reads, " + (painted ? k.type_name + "::lamps" : "0u") + ", 0u, 0u);\n"
                  "        return;\n"
                  "    }\n"
                  "    " + k.type_name + ".Params p;\n" + fill + "    MaterialPoint at;\n    at.steps = 1.0;\n";
  std::uint32_t at = 0;
  for (const auto& part : kPointParts) {
    wire::FieldT f;
    f.type = at == kPointFront || at == kPointCut || at == kPointInsideGiven ? kBool : kFloat, f.size = std::uint8_t(part.size);
    s += std::string("    at.") + part.name + " = " + value(f, "pldPush.pldPoint", at) + ";\n";
    at += part.size;
  }
  if (!painted) return s + "    pldPush.output[t.xy] = " + k.type_name + "::eval(p, at).packed(1.0);\n" + kAsksOpacity + "}\n";
  s += "    Arriving light;\n";
  at = kPointWords;
  const auto part = [&](const std::string& to, const auto& x) {
    wire::FieldT f;
    f.type = kFloat, f.size = std::uint8_t(x.size);
    const std::string v = value(f, "pldPush.pldPoint", at);
    s += "    light." + to + x.name + " = " + (x.amount ? "Amount(" + v + ".x, " + v + ".yz)" : v) + ";\n";
    at += x.size;
  };
  for (std::uint32_t l = 0; l < kMostLamps; ++l)
    for (const auto& x : kLampParts) part("lamps[" + std::to_string(l) + "].", x);
  for (const auto& x : kArrivingParts) part("", x);
  return s + "    pldPush.output[t.xy] = " + k.type_name + "::eval(p, at, light).packed(1.0);\n" + kAsksOpacity + "}\n";
}

constexpr const char* kSurfacePush =
    "struct PldPush { uint* points; MaterialRun* runs; MaterialLook* looks; MaterialView* view; uint4* rest; uint4* slab; DescriptorHandle<RWTexture2D<uint4>> first; };\n"
    "[[vk::push_constant]] ConstantBuffer<PldPush> pldPush;\n";
/// The same of a surface whose points nobody writes: with what found_points.slang looks at.
constexpr const char* kFoundPush =
    "struct PldPush { uint* points; MaterialRun* runs; MaterialLook* looks; MaterialView* view; uint4* rest; uint4* slab; uint* shaded; uint* draws; uint4* surfaces; uint* moved; "
    "DescriptorHandle<Texture2D<uint2>> k; DescriptorHandle<Texture2D<uint2>> s; DescriptorHandle<Texture2D<uint>> more; DescriptorHandle<RWTexture2D<uint4>> first; };\n"
    "[[vk::push_constant]] ConstantBuffer<PldPush> pldPush;\n";
/// The `reads` that the points of its passes are written with.
std::string reads_of(const Kernel& k) { return k.type_name + "::reads" + (k.told & kReadsOwnWays ? " | kReadsOwnWays" : ""); }
/// The statements that find a thread's point, which was written in `words` words, its look and its values.
std::string surface_point(const std::string& words) {
  return "    const uint pldRun = g.x + 64u * g.y;\n"
         "    if (pldRun >= pldPush.slab[0].w) return;\n"
         "    const MaterialRun run = pldPush.runs[pldRun];\n"
         "    if (i >= run.count) return;\n"
         "    uint* pldFrom = pldPush.points + (run.first + i * (" + words + "));\n"
         "    const MaterialLook look = pldPush.looks[pldFrom[1] & 0x7fffffffu];\n"
         "    PldValues* pldValues = (PldValues*)((uint*)pldPush.looks + look.values);\n";
}
/// Likewise of a point that this kernel finds, with what of the mesh `reads` asks for: pldFound, and where its record goes.
std::string found_point(const std::string& reads) {
  return "    const uint pldRun = g.x + 64u * g.y;\n"
         "    if (pldRun >= pldPush.slab[0].w) return;\n"
         "    const MaterialRun run = pldPush.runs[pldRun];\n"
         "    if (i >= pointsIn(pldPush.view, run)) return;\n"
         "    const FoundPoint pldFound = foundPoint(pldPush.shaded, pldPush.view, pldPush.points, pldPush.draws, run, i, " + reads + ", pldPush.surfaces, pldPush.k, pldPush.s, pldPush.more, pldPush.moved);\n"
         "    const MaterialLook look = pldPush.looks[pldFound.look];\n"
         "    PldValues* pldValues = (PldValues*)((uint*)pldPush.looks + look.values);\n"
         "    const uint pldTo = pldFound.target;\n";
}
/// And that hand its record on.
constexpr const char* kStoresRecord =
    "    if ((pldTo & kOfRest) != 0u) pldPush.rest[pldTo & ~kOfRest] = record;\n"
    "    else pldPush.first[uint2(pldTo & 32767u, pldTo >> 15)] = record;\n";
/// What the author's code answers to the light at a point; and once more for each further record that the light has where a shadow goes past
/// in the shutter (material_points.slang). In a loop, so that a kernel has that code once.
std::string painted_answers(const Kernel& k) {
  return "    uint* pldLight = pldFrom + materialPointWords(" + reads_of(k) + ");\n"
         "    Answer answer;\n"
         "    float pldLasts = 1.0;\n"
         "    [loop] for (uint turn = 0u; turn < 3u; ++turn) {\n"
         "        const Answer one = " + k.type_name + "::eval(p, at, readArriving(pldLight, " + std::to_string(k.told) + "u, fromMaterialNormals(pldFrom), pldExposure));\n"
         "        if (turn == 0u) answer = one;\n"
         "        else answer = mixedAnswers(answer, one, pldLasts);\n"
         "        const uint pldNext = pldLight[kNextWord];\n"
         "        if (pldNext == 0u) break;\n"
         "        pldLasts = asfloat(pldPush.points[pldNext]);\n"
         "        pldLight = pldPush.points + (pldNext + 1u);\n"
         "    }\n"
         "    const uint4 record = answer.packed(pldExposure);\n";
}
/// And on the points of one slab (find_materials.slang), a run of them to a group: `slab` is the slab's record, which is its own
/// dispatch too, and `runs` begins with the slab's first.
std::string shipped_surface(const Kernel& k, const std::string& values, const std::string& fill) {
  const bool painted = k.point == kPainted;
  const std::string reads = painted ? reads_of(k) : k.type_name + "::reads";
  const std::string point = painted ? surface_point("materialPointWords(" + reads + ") + arrivingWords(" + std::to_string(k.told) + "u)") + "    const uint pldTo = pldFrom[0];\n"
                                    : found_point(reads);
  return "struct PldValues { " + (values.empty() ? "uint pldNone; " : values) + "};\n" + (painted ? kSurfacePush : kFoundPush) +
         "[shader(\"compute\")] [numthreads(64, 1, 1)]\n"
         "void " + kEntry + "(uint3 g : SV_GroupID, uint i : SV_GroupIndex) {\n" + point +
         "    " + k.type_name + ".Params p;\n" + fill +
         "    const float pldExposure = pldPush.view[0].exposure;\n"
         "    const MaterialPoint at = " + (painted ? "readMaterialPoint(pldFrom, " + reads + ", pldPush.view, look);\n" + painted_answers(k) :
                                                      "completed(pldFound.at, pldPush.view[0], look);\n    const uint4 record = " + k.type_name + "::eval(p, at).shiningBy(pldFound.light).packed(pldExposure);\n") +
         kStoresRecord + "}\n";
}

/// Where a surface's light is asked, on one point. All of what is said is looked at, or nobody would see what is no number.
std::string examined_place(const Kernel& k, const std::string& values, const std::string& fill) {
  std::string s = "struct PldPush { uint pldPoint[" + std::to_string(std::uint32_t(kPointWords)) + "]; " + values +
                  "DescriptorHandle<RWTexture2D<uint4>> output; Tex2D input; };\n"
                  "[[vk::push_constant]] ConstantBuffer<PldPush> pldPush;\n"
                  "[shader(\"compute\")] [numthreads(1, 1, 1)]\n"
                  "void " + kEntry + "(uint3 t : SV_DispatchThreadID) {\n"
                  "    " + k.type_name + ".Params p;\n" + fill + "    PlacePoint at;\n";
  std::uint32_t at = 0;
  for (const auto& part : kPointParts) {
    if (const std::string_view name = part.name; name == "own" || name == "normal" || name == "uv" || name == "uv2" || name == "color" || name == "value") {
      wire::FieldT f;
      f.type = kFloat, f.size = std::uint8_t(part.size);
      s += std::string("    at.") + part.name + " = " + value(f, "pldPush.pldPoint", at) + ";\n";
    }
    at += part.size;
  }
  return s + "    const LightPlace said = " + k.type_name + "::place(p, at);\n"
             "    const uint3 own = givenWords(said.own), normal = givenWords(said.normal);\n"
             "    pldPush.output[t.xy] = uint4(asuint(dot(said.normal, said.normal)), givenWords(said.clear).x, own.x ^ own.y ^ own.z ^ normal.x ^ normal.y ^ normal.z, 0u);\n}\n";
}
/// And on the points of one slab, as shipped_surface: what is said lies where what arrives there will.
std::string shipped_place(const Kernel& k, const std::string& values, const std::string& fill) {
  const std::string own = "materialPointWords(" + reads_of(k) + ")";
  return "struct PldValues { " + (values.empty() ? "uint pldNone; " : values) + "};\n" + kSurfacePush +
         "[shader(\"compute\")] [numthreads(64, 1, 1)]\n"
         "void " + kEntry + "(uint3 g : SV_GroupID, uint i : SV_GroupIndex) {\n" + surface_point(own + " + arrivingWords(" + std::to_string(k.told) + "u)") +
         "    " + k.type_name + ".Params p;\n" + fill +
         "    writeLightPlace(pldFrom + " + own + ", " + k.type_name + "::place(p, placePointOf(readMaterialPoint(pldFrom, " + reads_of(k) + ", pldPush.view, look), look)));\n"
         "}\n";
}

/// Something in space along one ray. An alpha below 0 is of light or of a share that cannot be.
std::string examined_ray(const Kernel& k, const std::string& values, const std::string& fill) {
  std::string s = "struct PldPush { uint pldPoint[" + std::to_string(std::uint32_t(kRayWords)) + "]; " + values +
                  "DescriptorHandle<RWTexture2D<float4>> output; Tex2D input; };\n"
                  "[[vk::push_constant]] ConstantBuffer<PldPush> pldPush;\n"
                  "[shader(\"compute\")] [numthreads(1, 1, 1)]\n"
                  "void " + kEntry + "(uint3 t : SV_DispatchThreadID) {\n"
                  "    " + k.type_name + ".Params p;\n" + fill + "    const Ray ray = rayOf(";
  for (const auto& [at, size] : {std::pair{kRayFrom, 3}, {kRayTowards, 3}, {kRayNear, 1}, {kRayFar, 1}, {kRayWidth, 1}, {kRaySpread, 1}, {kRayOpening, 1}, {kRaySharp, 1}, {kRayFirst, 1}}) {
    wire::FieldT f;
    f.type = kFloat, f.size = std::uint8_t(size);
    s += value(f, "pldPush.pldPoint", at) + ", ";
  }
  return s + "1.0);\n    if (pldPush.pldPoint[" + std::to_string(std::uint32_t(kRayAsks)) + "] != 0u) {\n"
             "        pldPush.output[t.xy] = float4(askedOnce<" + k.type_name + ">(p, ray, 0u) ? 1.0 : 0.0, 0.0, 0.0, 1.0);\n        return;\n    }\n"
             "    const Along a = " + k.type_name + "::eval(p, ray, pldPush.pldPoint[" + std::to_string(std::uint32_t(kRaySeed)) + "]);\n"
             "    const float3 t3 = a.through;\n"
             "    const float share = any(t3 < -0.001) || any(t3 > 1.001) ? -1.0 : any(a.light < 0.0) ? -2.0 : dot(t3, float3(0.2126, 0.7152, 0.0722));\n"
             "    pldPush.output[t.xy] = float4(a.light, share);\n}\n";
}
/// And along the lines of sight of a tile.
std::string shipped_ray(const Kernel& k, const std::string& values, const std::string& pushed, const std::string& fill) {
  return "struct PldValues { " + (values.empty() ? "uint pldNone; " : values) + "};\n"
         "struct PldPush { SpaceHead* head; uint* places; PldValues* pldValues; uint first; uint pad; " + pushed + "DescriptorHandle<WTexture2D<float4>> whole; };\n"
         "[[vk::push_constant]] ConstantBuffer<PldPush> pldPush;\n"
         "[shader(\"compute\")] [numthreads(8, 8, 1)]\n"
         "void " + kEntry + "(uint3 g : SV_GroupID, uint3 i : SV_GroupThreadID) {\n"
         "    SpaceHead* h = pldPush.head;\n"
         "    const SpaceTexel texel = spaceTexel(h, pldPush.places, pldPush.first, g, i);\n"
         "    if (!texel.stores) return;\n"
         "    float4 all = float4(0.0);\n"
         "    if (texel.walks) {\n"
         "    " + k.type_name + ".Params p;\n" + fill +
         "    drawAlong<" + k.type_name + ">(p, spaceRay(h, texel.at), h->seed, h->light, h->turns != 0u, h->cover, h->least, h->per, texel.record, all);\n"
         "    }\n"
         "    pldPush.whole.Store(texel.at, all);\n"
         "}\n";
}

/// A paint at one point.
std::string examined_paint(const Kernel& k, const std::string& values, const std::string& fill) {
  std::string s = "struct PldPush { uint pldPoint[" + std::to_string(std::uint32_t(kPaintWords)) + "]; " + values +
                  "DescriptorHandle<RWTexture2D<float4>> output; Tex2D input; };\n"
                  "[[vk::push_constant]] ConstantBuffer<PldPush> pldPush;\n"
                  "[shader(\"compute\")] [numthreads(1, 1, 1)]\n"
                  "void " + kEntry + "(uint3 t : SV_DispatchThreadID) {\n"
                  "    if (pldPush.pldPoint[" + std::to_string(std::uint32_t(kPaintAsks)) + "] != 0u) {\n"
                  "        pldPush.output[t.xy] = asfloat(uint4(" + k.type_name + "::reads, 0u, 0u, 0u));\n"
                  "        return;\n"
                  "    }\n"
                  "    " + k.type_name + ".Params p;\n" + fill + "    PaintPoint at = PaintPoint(";
  wire::FieldT two;
  two.type = kFloat, two.size = 2;
  for (std::uint32_t part = 0; part < 6; ++part) s += (part ? ", " : "") + value(two, "pldPush.pldPoint", 2 * part);
  return s + ");\n    pldPush.output[t.xy] = " + k.type_name + "::eval(p, at, pldPush.pldPoint[" + std::to_string(std::uint32_t(kPaintSeed)) + "]);\n}\n";
}

/// And the picture of it.
std::string shipped_paint(const Kernel& k, const std::string& values, const std::string& pushed, const std::string& fill) {
  return "struct PldValues { " + (values.empty() ? "uint pldNone; " : values) + "};\n"
         "struct PldPush { float4 turn; float4 from; float4 boxTurn; uint width; uint rows; uint first; uint seed; PldValues* pldValues; " + pushed + "uint2* output; };\n"
         "[[vk::push_constant]] ConstantBuffer<PldPush> pldPush;\n"
         "[shader(\"compute\")] [numthreads(8, 8, 1)]\n"
         "void " + kEntry + "(uint3 t : SV_DispatchThreadID) {\n"
         "    if (t.x >= pldPush.width || t.y >= pldPush.rows) return;\n"
         "    const uint2 xy = uint2(t.x, pldPush.first + t.y);\n"
         "    const float4 a = pldPush.turn, b = pldPush.boxTurn, from = pldPush.from;\n"
         "    " + k.type_name + ".Params p;\n" + fill +
         "    const PaintPoint at = PaintPoint(a.xy * float(xy.x) + a.zw * float(xy.y) + from.xy, a.xy, a.zw, b.xy * float(xy.x) + b.zw * float(xy.y) + from.zw, b.xy, b.zw);\n"
         "    const uint4 v = uint4(saturate(" + k.type_name + "::eval(p, at, pldPush.seed)) * 65535.0 + 0.5);\n"
         "    pldPush.output[xy.y * pldPush.width + xy.x] = uint2(v.x | v.y << 16, v.z | v.w << 16);\n"
         "}\n";
}

std::string head(const Kernel& k) { return "import palladion.shader;\nimport palladion.graph.rounding;\nimport palladion.graph.tables;\nimport \"" + k.module_path + "\";\n" + kSetters; }

/// What of a block holds the values and the handles, and the statements that fill Params from it.
struct Filling {
  std::string values, pushed, fill;
  std::map<std::string, std::string> engines;  // of kInsideFields, each one's value
};
Filling filling(const Block& b, const std::vector<std::unique_ptr<wire::FieldT>>& fields, const std::vector<Table>& tables, bool far, bool surface) {
  const std::string from = !far ? "pldPush." : surface ? "pldValues->" : "pldPush.pldValues->";
  Numbers given(fields, tables, b.words, from, far ? Numbers::Far : b.far ? Numbers::Unlaid : Numbers::Pushed);
  std::string handles, pushed;
  std::map<std::string, std::string> told;
  std::uint32_t handle = 0;
  std::vector<std::pair<const wire::FieldT*, std::array<std::string, kGridTextures>>> grids;
  for (std::size_t i = 0; i < fields.size(); ++i) {
    const wire::FieldT& f = *fields[i];
    if (engines(f)) {
      told[f.name] = given.engines(i);
    } else if (numbers(f.type)) {
      given.field(i);
    } else if (grid_axes(f.type)) {
      grids.push_back({&f, {}});
      for (std::string& x : grids.back().second) {
        const std::string name = "pldHandle" + std::to_string(handle++);
        handles += "Tex2D " + name + "; ";
        x = from + name;
      }
    } else {
      const std::string h = "pldHandle" + std::to_string(handle++);
      const bool beside = far && !surface && f.type != kSampler;
      (beside ? pushed : handles) += std::string(handle_type(f.type)) + " " + h + "; ";
      given.statement("    p." + f.name + " = " + (beside ? "pldPush." : from) + h + ";\n");
    }
  }
  for (const auto& [f, h] : grids) given.grid(*f, h);
  return {given.members() + handles, pushed, given.fill(), told};
}

}  // namespace

std::string table_type(const wire::FieldT& f, const Table& t) {
  const std::string n = std::to_string(t.entries), c = std::to_string(f.size);
  if (!t.entries || f.type > kBool || (f.type == kBool && t.rows > 1)) return {};
  if (t.rows > 1) return "PldTableOfMatrices<" + std::string(f.type == kFloat ? "float" : f.type == kInt ? "int" : "uint") + ", " + std::to_string(t.rows) + ", " + c + ", " + n + ">";
  if (f.type == kBool) return f.size > 1 ? "PldTableOfFlagRows<" + c + ", " + n + ">" : "PldTableOfFlags<" + n + ">";
  return "PldTable<" + row_type(f) + ", uint" + (f.size > 1 ? c : "") + ", " + n + ">";
}

Block block_of(const std::vector<std::unique_ptr<wire::FieldT>>& fields, bool repeats, std::uint8_t point) {
  Block b;
  b.repeats = repeats, b.surface = on_surface(point), b.painted = point == kPainted, b.paint = point == kPaint, b.space = point == kAlongRay, b.inside = point == kMatter;
  for (const auto& f : fields) {
    if (numbers(f->type)) b.words += std::uint32_t(f->size) * f->elements;
    else if (grid_axes(f->type)) b.words += grid_words(f->type), b.handles += kGridTextures;
    else ++b.handles, b.textures += f->type != kSampler;
  }
  b.words += b.words & 1;  // a handle lies on 8 bytes
  b.far = b.surface || b.paint || b.space || b.inside || 4 * b.words + 8 * b.handles > b.most_bytes();
  return b;
}

const char* kernel_name(Point p, Format f, bool repeats) {
  if (p == kMaterial) return surface_kernel();  // found_points.slang's and material_points.slang's layout
  if (p == kPainted) return "painted_surface.v3";
  if (p == kPaint) return "paint.v1";
  if (p == kAlongRay) return "along_ray.v1";
  if (p == kMatter) return kAskers[0].kernel();
  if (repeats) return p != kDataTexel ? "frame_passes" : f <= kHalf4 ? "data_passes.half" : "data_passes";
  return p == kFrameEffect ? "frame_effect" : p == kFrameFilter ? "frame_filter" : f <= kHalf4 ? "data_texel.half" : "data_texel";
}

std::string wrapper(const Kernel& k, const std::vector<std::unique_ptr<wire::FieldT>>& fields, const std::vector<Table>& tables, bool far) {
  static const char* const texels[] = {"float", "float2", "float4", "float", "float2", "float4", "uint", "uint2", "uint4"};
  const bool surface = on_surface(k.point);
  const Block b = block_of(fields, k.repeats, k.point);
  const auto [values, pushed, fill, _] = filling(b, fields, tables, far, surface);
  if (surface) return head(k) + "import palladion.graph.material_points;\n" + (far && k.point == kMaterial ? "import palladion.graph.found_points;\n" : "") + (far ? shipped_surface(k, values, fill) : examined_surface(k, values, fill));
  if (b.paint) return head(k) + (far ? shipped_paint(k, values, pushed, fill) : examined_paint(k, values, fill));
  if (b.space) return head(k) + "import palladion.graph.space_rays;\n" + (far ? shipped_ray(k, values, pushed, fill) : examined_ray(k, values, fill));
  const std::string texel = k.point == kDataTexel ? texels[k.format] : "float4";
  std::string s = head(k);
  if (k.repeats) s += "int2 pldExtent(uint v) { return int2(int(v & 0xffffu), int(v >> 16)); }\n";
  if (far) s += "struct PldValues { " + values + "};\n";
  s += std::string("struct PldPush { uint2 origin; uint2 extent; ") +
       (k.repeats ? "uint own; uint result; uint seed; uint wrote; int index; int count; " : "uint2 size; uint seed; uint reach; ") + (far ? "PldValues* pldValues; " + pushed : values) +
       "DescriptorHandle<RWTexture2D<" + texel + ">> output; Tex2D input; " + (k.repeats ? "DescriptorHandle<Texture2D<" + texel + ">> before; " : "") + "};\n"
       "[[vk::push_constant]] ConstantBuffer<PldPush> pldPush;\n"
       "[shader(\"compute\")] [numthreads(8, 8, 1)]\n"
       "void " + kEntry + "(uint3 t : SV_DispatchThreadID) {\n"
       "    if (any(t.xy >= pldPush.extent)) return;\n"
       "    const uint2 xy = pldPush.origin + t.xy;\n"
       "    " + k.type_name + ".Params p;\n" + fill;
  const std::string passes = "Pass(pldPush.index, pldPush.count), " + (k.point == kDataTexel ? "Texels<" + texel + ">" : "Picture") + "(pldPush.before, pldExtent(pldPush.wrote))";
  if (k.point == kDataTexel) {
    s += "    " + texel + " v = " + k.type_name + "::eval(p, xy, " + (k.repeats ? "uint2(pldExtent(pldPush.own)), " + passes : "pldPush.size") + ", pldPush.seed);\n";
    // Passes hand theirs on in 32 bits, so that what adds up over many is not rounded in each.
    if (k.format <= kHalf4)
      s += std::string("    ") + (k.repeats ? "if (pldPush.index == pldPush.count - 1) " : "") + "v = " +
           (k.format == kHalf ? "roundHalves(float4(v, 0.0, 0.0, 0.0)).x" : k.format == kHalf2 ? "roundHalves(float4(v, 0.0, 0.0)).xy" : "roundHalves(v)") + ";\n";
    s += "    pldPush.output[xy] = v;\n";
  } else {
    char height[40];
    std::snprintf(height, sizeof height, "%.9g", k.frame_height);
    const std::string h = std::string(height).find_first_of(".e") == std::string::npos ? std::string(height) + ".0" : height;
    s += "    const FramePoint at = FramePoint(int2(xy), " + std::string(k.repeats ? "pldExtent(pldPush.own), pldExtent(pldPush.result), " : "int2(pldPush.size), ") + h +
         ");\n    pldPush.output[xy] = roundHalves(" + k.type_name + "::eval(p, at, " +
         (k.repeats               ? passes + ", Picture(pldPush.input, pldExtent(pldPush.result))"
          : k.point == kFrameEffect ? "pldPush.input.Load(int3(int2(xy), 0))" : "FrameIn(pldPush.input, int2(xy), int2(pldPush.size), int(pldPush.reach))") +
         ", pldPush.seed));\n";
  }
  return s + "}\n";
}

std::string place_wrapper(const Kernel& k, const std::vector<std::unique_ptr<wire::FieldT>>& fields, const std::vector<Table>& tables, bool far) {
  const auto [values, pushed, fill, _] = filling(block_of(fields, false, k.point), fields, tables, far, true);
  return head(k) + "import palladion.graph.material_points;\n" + (far ? shipped_place(k, values, fill) : examined_place(k, values, fill));
}

std::string matter_wrapper(const Kernel& k, const std::vector<std::unique_ptr<wire::FieldT>>& fields, const std::vector<Table>& tables) {
  const auto [values, pushed, fill, _] = filling(block_of(fields, false, k.point), fields, tables, false, true);
  const auto told = [](std::uint32_t at, std::uint8_t size) {
    wire::FieldT f;
    f.type = kFloat, f.size = size;
    return value(f, "pldPush.pldPoint", at);
  };
  return head(k) + "struct PldPush { uint pldPoint[" + std::to_string(std::uint32_t(kInsideWords)) + "]; " + values +
         "DescriptorHandle<RWTexture2D<uint4>> output; Tex2D input; };\n"
         "[[vk::push_constant]] ConstantBuffer<PldPush> pldPush;\n"
         "[shader(\"compute\")] [numthreads(1, 1, 1)]\n"
         "void " + kEntry + "(uint3 t : SV_DispatchThreadID) {\n"
         "    " + k.type_name + ".Params p;\n" + fill +
         "    InsidePoint at;\n    at.place = " + told(kInPlace, 3) + ";\n    at.width = " + told(kInWidth, 1) + ";\n    at.seconds = " + told(kInSeconds, 1) + ";\n    at.depth = " + told(kInDepth, 1) + ";\n"
         "    const Matter said = " + k.type_name + "::at(p, at, " + std::to_string(k.seed) + "u);\n"
         "    if (pldPush.pldPoint[" + std::to_string(std::uint32_t(kInAsks)) + "] != 0u) {\n"
         "        pldPush.output[t.xy] = said.told();\n        return;\n    }\n"
         "    const uint3 color = givenWords(said.color), light = givenWords(said.light);\n"  // before they are held to what they can be
         "    const Matter m = said.over(" + told(kInColor, 3) + ", " + told(kInWay, 3) + ", " + told(kInLight, 3) + ");\n"
         "    const uint3 more = givenWords(m.light) ^ givenWords(m.color);\n"
         "    pldPush.output[t.xy] = uint4(asuint(min(m.way.x, min(m.way.y, m.way.z))), color.x ^ color.y ^ color.z ^ light.x ^ light.y ^ light.z, more.x ^ more.y ^ more.z, asuint(min(m.light.x, min(m.light.y, m.light.z))));\n"
         "    if (said.saysWay && pldPush.pldPoint[" + std::to_string(std::uint32_t(kInOne)) + "] == 0u) pldPush.output[t.xy] = 0u;\n}\n";
}

std::string matter_face(const Kernel& k, const std::vector<std::unique_ptr<wire::FieldT>>& fields, const std::vector<Table>& tables) {
  const auto [values, pushed, fill, told] = filling(block_of(fields, false, k.point), fields, tables, true, true);
  const auto of = [&](const char* name, const char* none) { const auto at = told.find(name); return at == told.end() ? std::string(none) : at->second; };
  const bool deep = (k.told & kReadsDepth) != 0;
  return head(k) + "import palladion.graph.material_points;\nimport palladion.graph.found_points;\n" + (deep ? "import palladion.graph.skin_depth;\n" : "") +
         "struct PldValues { " + (values.empty() ? "uint pldNone; " : values) + "};\n" + kFoundPush +
         "[shader(\"compute\")] [numthreads(64, 1, 1)]\n"
         "void " + kEntry + "(uint3 g : SV_GroupID, uint i : SV_GroupIndex) {\n" + found_point("0u") +
         "    " + k.type_name + ".Params p;\n" + fill +
         // Copies have looks of their own past the draws', and nothing cuts them.
         (deep ? "    MaterialView* pldView = pldPush.view;\n    const bool pldAsks = pldView->deeps != 0u && pldFound.look < pldView->copies;\n"
                 "    const float pldDepth = pldAsks ? ((SkinOf*)((uint*)pldView + pldView->deeps) + pldFound.look)->depth(pldFound.at.own) : 0.0;\n" : "") +
         "    const InsidePoint at = insidePoint(completed(pldFound.at, pldPush.view[0], look), " + of(kRestField, "float3x4(0.0)") + ", " + of("at.seconds", "0.0") + ", " + (deep ? "pldDepth" : "0.0") + ");\n"
         "    const Matter said = " + k.type_name + "::at(p, at, " + std::to_string(k.seed) + "u);\n"
         "    const uint4 record = faceOf(said, look, " + of("inside.way", "0.0") + ", look.lit() ? pldFound.light : " + of("inside.light", "0.0") + ").packed(pldPush.view[0].exposure);\n" + kStoresRecord + "}\n";
}

std::string passes_wrapper(const Kernel& k, const std::vector<std::unique_ptr<wire::FieldT>>& fields, const std::vector<Table>& tables) {
  Numbers given(fields, tables, block_of(fields, true).words, "pldPush.", Numbers::Unlaid);
  std::string s = head(k), handles;
  std::uint32_t handle = 0;
  std::vector<std::pair<const wire::FieldT*, std::array<std::string, kGridTextures>>> grids;
  for (std::size_t i = 0; i < fields.size(); ++i) {
    const wire::FieldT& f = *fields[i];
    if (numbers(f.type)) {
      given.field(i);
      continue;
    }
    // Pushed past what is given: the scan takes it for no handle, and so refuses to read a texture here.
    std::array<std::string, kGridTextures> h;
    for (std::uint32_t t = 0; t < (grid_axes(f.type) ? kGridTextures : 1); ++t) {
      h[t] = "pldHandle" + std::to_string(handle++);
      handles += std::string(grid_axes(f.type) ? "Tex2D" : handle_type(f.type)) + " " + h[t] + "; ";
      h[t] = "pldPush." + h[t];
    }
    if (grid_axes(f.type)) grids.push_back({&f, h});
    else given.statement("    p." + f.name + " = " + h[0] + ";\n");
  }
  for (const auto& [f, h] : grids) given.grid(*f, h);
  const std::string numbers_given = given.members(), &fill = given.fill();
  s += "struct PldPush { int2 extent; float step; int index; " + numbers_given +
       "DescriptorHandle<RWTexture2D<uint4>> output; " + handles + "};\n"
       "[[vk::push_constant]] ConstantBuffer<PldPush> pldPush;\n"
       "[shader(\"compute\")] [numthreads(1, 1, 1)]\n"
       "void " + kEntry + "(uint3 t : SV_DispatchThreadID) {\n"
       "    " + k.type_name + ".Params p;\n" + fill +
       "    const int count = " + k.type_name + "::passes(p, pldPush.extent" + (k.point == kDataTexel ? "" : ", pldPush.step") + ");\n"
       "    int2 size = pldPush.extent;\n";
  if (k.sized) s += "    if (pldPush.index < count - 1) size = " + k.type_name + "::size(p, Pass(pldPush.index, count), size);\n";
  return s + "    pldPush.output[t.xy] = uint4(uint(count), uint2(size), " + (k.sized ? "1u" : "0u") + ");\n}\n";
}

}  // namespace palladion::shaderc
