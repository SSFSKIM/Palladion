#include "wrapper.h"

#include <algorithm>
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
    if (given(f)) {
      for (std::uint32_t e = 0; e < f.elements; ++e, at_ += f.size) fill_ += "    pldGiven[" + std::to_string(given_++) + "] = " + value(f, words(), at_) + ";\n";
      return;
    }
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
  std::uint32_t given_ = 0;  // of pldGiven, those that have their statement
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
                  "    " + k.type_name + ".Params p;\n" + k.asked + fill + "    MaterialPoint at;\n"
                  "    at.steps = pldPush.pldPoint[0] == 0x7fc0dead ? 2.0 : 1.0;\n";  // no constant, or code of the author's that goes by it was taken for dead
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
  return s + "    pldPush.output[t.xy] = " + k.type_name + "::eval(p, at, light)." + (k.before_packing ? "beforePacking()" : "packed(1.0)") + ";\n" + kAsksOpacity + "}\n";
}

constexpr const char* kSurfacePush =
    "struct PldPush { uint* points; MaterialRun* runs; MaterialLook* looks; MaterialView* view; uint4* rest; uint4* slab; uint* asked; uint size; uint asking; DescriptorHandle<RWTexture2D<uint4>> first; };\n"
    "[[vk::push_constant]] ConstantBuffer<PldPush> pldPush;\n";
/// The same of a surface whose points nobody writes: with what found_points.slang looks at.
constexpr const char* kFoundPush =
    "struct PldPush { uint* points; MaterialRun* runs; MaterialLook* looks; MaterialView* view; uint4* rest; uint4* slab; uint* shaded; uint* draws; uint4* surfaces; uint* moved; uint* asked; uint size; uint asking; "
    "DescriptorHandle<Texture2D<uint2>> k; DescriptorHandle<Texture2D<uint2>> s; DescriptorHandle<Texture2D<uint>> more; DescriptorHandle<RWTexture2D<uint4>> first; };\n"
    "[[vk::push_constant]] ConstantBuffer<PldPush> pldPush;\n";
/// The `reads` that the points of its passes are written with.
std::string reads_of(const Kernel& k) { return k.told & kReadsOwnWays ? "(" + k.type_name + "::reads | kReadsOwnWays)" : k.type_name + "::reads"; }
/// The statements that find a thread's point, which was written in `words` words, its look and its values.
std::string surface_point(const std::string& words) {
  return "    const uint pldRun = g.x + 64u * g.y;\n"
         "    if (pldRun >= pldPush.slab[0].w) return;\n"
         "    const MaterialRun run = pldPush.runs[pldRun];\n"
         "    if (i >= writtenIn(run)) return;\n"
         "    uint* pldFrom = pldPush.points + (run.first + i * (" + words + "));\n"
         "    const MaterialLook look = pldPush.looks[pldFrom[1] & 0x7fffffffu];\n"
         "    PldValues* pldValues = (PldValues*)((uint*)pldPush.looks + look.values);\n";
}
/// And that hand its record on.
constexpr const char* kStoresRecord =
    "    if ((pldTo & kOfRest) != 0u) pldPush.rest[pldTo & ~kOfRest] = record;\n"
    "    else pldPush.first[uint2(pldTo & 32767u, pldTo >> 15)] = record;\n";
/// A painted point has one of two headers: the whole point for a place, tile, fragment, moving shadow or fitted
/// light; otherwise the place and look. Both kernels use the same stride and resolve a compact place just once.
std::string painted_head(const std::string& reads) {
  return "    const bool pldWritten = (pldPush.asking & kWrittenPoint) != 0u;\n"
         "    const uint pldHead = pldWritten ? materialPointWords(" + reads + ") : kPaintedHead;\n";
}
std::string painted_at(const std::string& at, const std::string& reads, const std::string& surfaces) {
  return "        if (pldWritten) " + at + " = readMaterialPoint(pldFrom, " + reads + ", pldPush.view, look), pldTo = pldFrom[0];\n"
         "        else {\n"
         "            const FoundPoint here = foundPoint(pldPush.shaded, pldPush.view, pldPush.points, pldPush.draws, run, 0u, true, pldFrom[0], " + reads + ", " + surfaces + ";\n"
         "            " + at + " = completed(here.at, pldPush.view[0], look, here.by), pldTo = here.target;\n"
         "        }\n";
}
/// The first answers of a run's points, one each: `slab` is the slab's record, which is its own dispatch too, and `runs` begins with the slab's
/// first. A kernel beside shipped_surface's, since a compiler doesn't undo that one's loop where it goes round once, and keeps a point's state
/// across it: a sea took half as long again there, and a wall of carved stone three times as long. With `edges` it leaves what bends.slang
/// looks at, where the push says where: as shipped_surface does in its first round.
std::string first_surface(const Kernel& k, const std::string& values, const std::string& fill) {
  const bool painted = k.point == kPainted, edges = (k.reads & kAskedOnce) == 0;
  const std::string reads = painted ? reads_of(k) : k.type_name + "::reads", uses = std::to_string(k.told) + "u";
  const std::string surfaces = "pldPush.surfaces, pldPush.k, pldPush.s, pldPush.more, pldPush.moved)";
  return "struct PldValues { " + (values.empty() ? "uint pldNone; " : values) + "};\n" + kFoundPush +
         (edges ? "groupshared uint gPldFirst;\ngroupshared Atomic<uint> gPldOff;\n" : "") +
         "[shader(\"compute\")] [numthreads(64, 1, 1)]\n"
         "void " + kEntry + "(uint3 g : SV_GroupID, uint i : SV_GroupIndex) {\n" +
         (painted ? painted_head(reads) + surface_point("pldHead + arrivingWords(" + uses + ")") + "    uint pldTo;\n" :
          "    const uint pldRun = g.x + 64u * g.y;\n"
          "    if (pldRun >= pldPush.slab[0].w) return;\n"
          "    const MaterialRun run = runOf(pldPush.view, pldPush.runs, pldRun);\n"
          "    if (i >= pointsIn(pldPush.view, run)) return;\n"
          "    const FoundPoint pldFound = foundPoint(pldPush.shaded, pldPush.view, pldPush.points, pldPush.draws, run, i, false, 0u, " + reads + ", " + surfaces + ";\n"
          "    const MaterialLook look = pldPush.looks[pldFound.look];\n"
          "    PldValues* pldValues = (PldValues*)((uint*)pldPush.looks + look.values);\n"
          "    const uint pldTo = pldFound.target;\n"
          "    const float3 pldInside = pldFound.light;\n") +
         "    " + k.type_name + ".Params p;\n" + k.asked + fill +
         "    const float pldExposure = pldPush.view[0].exposure;\n" +
         (!painted ? "    const MaterialPoint at = completed(pldFound.at, pldPush.view[0], look, pldFound.by);\n    const Material answer = " + k.type_name + "::eval(p, at).shiningBy(pldInside);\n" :
          "    MaterialPoint at;\n" + painted_at("at", reads, surfaces) +
          "    const MaterialNormals normals = { at.normal, at.normalX, at.normalY };\n"
          "    uint* pldLight = pldFrom + pldHead;\n"
          "    Answer answer;\n"
          "    float pldLasts = 1.0;\n"
          "    [loop] for (uint turn = 0u; turn < 3u; ++turn) {\n"
          "        const Answer one = " + k.type_name + "::eval(p, at, readArriving(pldLight, " + uses + ", normals, pldExposure));\n"
          "        if (turn == 0u) answer = one;\n"
          "        else answer = mixedAnswers(answer, one, pldLasts);\n"
          "        const uint pldNext = pldLight[kNextWord];\n"
          "        if (pldNext == 0u) break;\n"
          "        pldLasts = asfloat(pldPush.points[pldNext]);\n"
          "        pldLight = pldPush.points + (pldNext + 1u);\n"
          "    }\n") +
         "    const uint4 record = answer.packed(pldExposure);\n" + kStoresRecord +
         (!edges ? "" :
          "    if (pldPush.asked == nullptr) return;\n"
          "    const uint pldSeen = seenWord(seenAnswer(answer, pldExposure)), pldAt = " + std::string(painted ? "run.first + i * (pldHead + arrivingWords(" + uses + "))" : "pldFound.look | kByLook") + ";\n"
          "    if ((pldTo & kOfRest) == 0u) pldPush.asked[askedPlace(kAskedSeen, pldPush.size, pldTo)] = pldSeen;\n"
          "    pldPush.asked[askedPlace(kAskedAt, pldPush.size, pldTo)] = pldAt + 1u;\n"
          "    if ((run.count & kFills) == 0u) return;\n"
          "    if (i == 0u) gPldFirst = pldSeen, gPldOff.store(0u);\n"
          "    GroupMemoryBarrierWithGroupSync();\n"
          "    gPldOff.max(uint(255.0 * answersApart(ofSeenWord(gPldFirst), ofSeenWord(pldSeen)) + 0.5));\n"
          "    GroupMemoryBarrierWithGroupSync();\n"
          "    if (i == 0u && gPldOff.load() <= kEvenOff) pldPush.asked[evenPlace(pldPush.size, pldTo)] = evenWord(gPldFirst);\n") +
         "}\n";
}
/// And on the points of one slab (find_materials.slang), a run of them to a group: `slab` is the slab's record, which is its own
/// dispatch too, and `runs` begins with the slab's first. The material at each point, or of a painted surface what the author's code answers
/// to the light there, and once more for each further record that the light has where a shadow goes past in the shutter; at a second place of
/// some of the pixels too, for bends.slang; and of the points that are asked again at up to 16 places, first four of each and then the others
/// of those that need them, which all threads share (material_points.slang). In one loop, so that a kernel has that code once. A point's own
/// answer is stored before anything else is asked, so that no thread keeps it meanwhile.
/// `material`: of a body's face (matter_face) the expression for it, by `at`, `look`, which look that is, `pldLook`, the light that a cut face's
/// body is said to send inside, `pldInside`, and the values.
std::string shipped_surface(const Kernel& k, const std::string& values, const std::string& fill, std::string material = {}) {
  const bool painted = k.point == kPainted, face = !material.empty();
  if (!face) material = k.type_name + "::eval(p, at).shiningBy(pldInside)";
  const std::string reads = face ? "0u" : painted ? reads_of(k) : k.type_name + "::reads", uses = std::to_string(k.told) + "u";
  const std::string answer = painted ? "Answer" : "Material";
  const auto of = [&](const char* a, const char* b) { return std::string(painted ? a : b); };
  const std::string surfaces = "pldPush.surfaces, pldPush.k, pldPush.s, pldPush.more, pldPush.moved)";
  return "struct PldValues { " + (values.empty() ? "uint pldNone; " : values) + "};\n" + kFoundPush +
         "static const bool kPldEdges = (" + reads + " & kAskedOnce) == 0u;\n"  // and else none of what follows for them is in the kernel
         "groupshared Atomic<uint> gPldMore;\n"                  // the points of the run that more places are asked of
         "groupshared Atomic<uint> gPldAll;\n"                  // those of them that have all 16
         "groupshared uint4 gPldAnswers[kAgainRun * 16u];\n"
         "groupshared uint gPldSeen[64];\n"                    // or their own answers as an eye takes them, for those who look at a second place
         "groupshared Atomic<uint> gPldOff;\n"                  // of a tile that a run fills, how far an answer of its is from its first
         "static const uint kPldThreads = kPldEdges ? 32u : 64u;\n"  // hardware runs 32 as one, so that none waits for others that have nothing to ask; first answers alone go round once
         "[shader(\"compute\")] [numthreads(kPldThreads, 1, 1)]\n"
         "void " + kEntry + "(uint3 g : SV_GroupID, uint i : SV_GroupIndex) {\n"
         "    const uint pldRun = g.x + 64u * g.y;\n"
         "    if (pldRun >= pldPush.slab[0].w) return;\n"
         "    const MaterialRun run = " + of("pldPush.runs[pldRun]", "runOf(pldPush.view, pldPush.runs, pldRun)") + ";\n"
         "    const bool pldAgain = kPldEdges && (run.count & (" + of("", "kWholeTile | kPacked | ") + "kAgain)) == kAgain;\n"
         "    const bool pldLeaves = kPldEdges && !pldAgain && pldPush.asked != nullptr, pldEven = pldLeaves && (run.count & kFills) != 0u;\n"
         "    uint pldCount = " + of("writtenIn(run)", "pointsIn(pldPush.view, run)") + ";\n"
         "    uint pldFirst = 0u;\n"
         "    bool pldTwos = false;\n"  // of each point two places are asked at first, not four
         "    uint* pldEntries = pldPush.points;\n"
         "    if (pldAgain) {\n"
         "        MaterialView* pldView = pldPush.view;\n"
         "        const uint pldOf = run.count & ~(kAgain | kTwo);\n"
         "        pldTwos = (run.count & kTwo) != 0u;\n"
         "        pldCount = pldView->inAgain((uint*)pldView + (pldView->againListed + pldOf + (pldTwos ? 2u * (pldView->againListed - pldView->listed) : 0u)), run.first);\n"
         "        pldFirst = pldView->againFirst(pldOf, run.first, pldTwos);\n"
         "        pldEntries = pldPush.points + (pldView->again + kAgainWords * pldFirst);\n"
         "        if (i == 0u) gPldMore.store(0u), gPldAll.store(0u);\n"
         "        GroupMemoryBarrierWithGroupSync();\n"
         "    } else if (!pldLeaves && i >= pldCount) return;\n"
         "    const float pldExposure = pldPush.view[0].exposure;\n"
         "    if (pldLeaves && i == 0u) gPldOff.store(0u);\n"
         "    uint pldAt = 0u, pldWord = 0u, pldOwn = 0u, pldTo = 0u, pldHas = ~0u, pldMyTo = 0u;\n" +
         (painted ? "    uint* pldFrom = pldPush.points;\n" + painted_head(reads) : "") +
         "    MaterialPoint pldHere;\n" + (painted ? "" : "    float3 pldInside = 0.0;\n") + (face ? "    MaterialLook look;\n    PldValues* pldValues;\n    uint pldLook = 0u;\n" : "") +
         "    " + k.type_name + ".Params p;\n"
         "    uint4 record;\n"
         "    uint pldMore = 0u, pldWhole = 0u, pldFours = 0u;\n"
         "    uint pldRounds = pldAgain ? pldTwos ? 2u : kOuterPlaces : kPldThreads < 64u && pldCount > kPldThreads ? 2u : 1u;\n"  // a point's first places are one thread's, which finds the point once
         "    const uint pldStart = pldRounds;\n"  // the first answers of all points come before, and the first four places
         "    const bool pldTwice = pldLeaves && (pldPush.asking & kLooksTwice) != 0u;\n"
         "    if (pldTwice) pldRounds += pldEven && (pldPush.asking & kLooksAll) == 0u ? 1u : pldStart;\n"
         "    [loop] for (uint pldRound = 0u;; ++pldRound) {\n"
         "    if (pldRound == pldStart && (pldAgain || pldTwice)) {\n"
         "        AllMemoryBarrierWithGroupSync();\n"
         "        if (pldAgain) pldMore = gPldMore.load(), pldWhole = gPldAll.load(), pldFours = kFewInner * countbits(pldMore), pldRounds += (pldFours + (kInnerPlaces - kFewInner) * countbits(pldWhole) + kPldThreads - 1u) / kPldThreads;\n"
         "    }\n"
         "    if (pldRound == pldRounds) break;\n"  // all at once: Mesa's software driver holds the threads of a group together by how often each came to the barrier's place
         "    const bool pldLater = pldRound >= pldStart, pldInner = pldAgain && pldLater, pldProbes = !pldAgain && pldLater;\n"
         "    const uint pldNth = i + kPldThreads * (pldLater ? pldRound - pldStart : pldRound);\n"
         "    const bool pldFour = pldNth < pldFours;\n"
         "    const uint pldLast = pldNth - pldFours;\n"
         "    if (pldInner && !pldFour && pldLast >= (kInnerPlaces - kFewInner) * countbits(pldWhole)) continue;\n"
         "    const uint pldPoint = pldInner ? bitAt(pldFour ? pldMore : pldWhole, pldFour ? pldNth / kFewInner : pldLast / (kInnerPlaces - kFewInner)) : pldAgain ? i : pldProbes && pldEven ? probed(pldNth, pldPush.asking) : pldNth;\n"
         "    uint pldPlace = 0u;\n"
         "    if (pldPoint >= pldCount) continue;\n"
         "    if (pldAgain) {\n"
         "        pldAt = pldEntries[kAgainWords * pldPoint], pldWord = pldEntries[kAgainWords * pldPoint + 1u], pldOwn = pldEntries[kAgainWords * pldPoint + 2u];\n"
         "        pldPlace = pldInner ? innerPlace(pldFour ? pldNth % kFewInner : kFewInner + pldLast % (kInnerPlaces - kFewInner)) : outerPlace(pldTwos ? ofTwo(pldWord, pldRound) : pldRound);\n"
         "        if (!againHas(pldWord, pldPlace)) continue;\n"
         "    }" + of(" else {\n        pldAt = run.first + pldPoint * (pldHead + arrivingWords(", "\n") + (painted ? uses + "));\n    }\n" : "") +
         "    if (pldHas != pldPoint) {\n"
         "        pldHas = pldPoint;\n" +
         of("        pldFrom = pldPush.points + pldAt;\n        const MaterialLook look = pldPush.looks[pldFrom[1] & 0x7fffffffu];\n",
            "        FoundPoint pldFound;\n") + (painted ? std::string() :
         "        pldFound = foundPoint(pldPush.shaded, pldPush.view, pldPush.points, pldPush.draws, run, pldPoint, pldAgain, pldAt, " + reads + ", " + surfaces + ";\n" +
         std::string(face ? "        " : "        const MaterialLook ") + "look = pldPush.looks[pldFound.look];\n") +
         (face ? "        " : "        PldValues* ") + "pldValues = (PldValues*)((uint*)pldPush.looks + look.values);\n" + k.asked + fill +
         (painted ? painted_at("pldHere", reads, surfaces)
                  : std::string("        pldHere = completed(pldFound.at, pldPush.view[0], look, pldFound.by), pldTo = pldFound.target, pldInside = pldFound.light;\n        if (!pldAgain) pldAt = pldFound.look | kByLook;\n") + (face ? "        pldLook = pldFound.look;\n" : "")) +
         "    }\n"
         "    if (pldProbes && !isProbed(pldTo, pldPush.asking)) continue;\n"
         "    const bool pldAside = pldAgain || pldProbes;\n"
         "    const float pldFiner = pldInner ? 0.25 : pldAgain ? 0.5 : 1.0;\n"
         "    MaterialPoint at = pldHere;\n"
         "    float2 pldWay = 0.0;\n"
         "    if (pldAside) pldWay = pldAgain ? againWay(pldWord, pldPlace) : probeWay(pldTo, pldPush.asking), at = pointAside(at, pldPush.view, pldWay, pldFiner);\n" +
         (!painted ? "    const Material answer = " + material + ";\n" :
         "    uint* pldLight = pldFrom + pldHead;\n"
         "    const MaterialNormals normals = { pldHere.normal, pldHere.normalX, pldHere.normalY };\n"
         "    float pldLasts = 1.0;\n"
         "    Answer answer;\n"
         "    [loop] for (uint turn = 0u; turn < 3u; ++turn) {\n"
         "        Arriving pldArrives = readArriving(pldLight, " + uses + ", normals, pldExposure);\n"
         "        if (pldAside) pldArrives = arrivingAside(pldArrives, pldWay, pldFiner);\n"
         "        const Answer one = " + k.type_name + "::eval(p, at, pldArrives);\n"
         "        if (turn == 0u) answer = one;\n"
         "        else answer = mixedAnswers(answer, one, pldLasts);\n"
         "        const uint pldNext = pldLight[kNextWord];\n"
         "        if (pldNext == 0u) break;\n"
         "        pldLasts = asfloat(pldPush.points[pldNext]);\n"
         "        pldLight = pldPush.points + (pldNext + 1u);\n"
         "    }\n") +
         "    if (pldAgain) {\n"
         "        gPldAnswers[16u * pldPoint + pldPlace] = answer.packed(pldExposure);\n"
         "        if (!pldInner && mayAskMore(pldWord) && (asksAll(pldWord) || answersPart(seenAnswer(answer, pldExposure), ofSeenWord(pldOwn)))) {\n"
         "            gPldMore.or(1u << pldPoint);\n"
         "            if (mayAskAll(pldWord) && (pldPush.asking & kFewPlaces) == 0u) gPldAll.or(1u << pldPoint);\n"
         "        }\n"
         "    } else if (!pldProbes) {\n"
         "        record = answer.packed(pldExposure);\n" + kStoresRecord +
         "        if (pldLeaves) {\n"
         "            const uint pldSeen = seenWord(seenAnswer(answer, pldExposure));\n"
         "            pldMyTo = pldTo;\n"
         "            pldPush.asked[askedPlace(kAskedAt, pldPush.size, pldTo)] = pldAt + 1u;\n"
         "            if ((pldTo & kOfRest) == 0u) pldPush.asked[askedPlace(kAskedSeen, pldPush.size, pldTo)] = pldSeen;\n"
         "            gPldSeen[pldPoint] = pldSeen;\n"
         "        }\n"
         "    } else {\n"
         "        const float4 pldOther = seenAnswer(answer, pldExposure);\n"
         "        const float pldApart = answersApart(ofSeenWord(gPldSeen[pldPoint]), pldOther);\n"
         "        if (pldApart > 8.0 / 255.0) {\n"
         "            pldPush.asked[askedPlace(kAskedAt, pldPush.size, pldTo)] = pldAt + 1u | kParts;\n"
         "            ((Atomic<uint>*)(pldPush.asked + partedPlace(pldPush.size, pldTo)))->or(1u);\n"  // points of one tile may lie in several runs
         "            pldPush.asked[askedPlace(kAskedSecond, pldPush.size, pldTo)] = seenWord(pldOther);\n"
         "        }\n"
         "        if (pldEven) gPldOff.max(uint(255.0 * answersApart(ofSeenWord(gPldSeen[0]), pldOther) + 0.5));\n"
         "    }\n"
         "    }\n"
         "    if (pldAgain) {\n"
         "        GroupMemoryBarrierWithGroupSync();\n"
         "        if (i >= pldCount) return;\n"
         "        pldWord = pldEntries[kAgainWords * i + 1u];\n"
         "        const float4 pldNear = ofSeenWord(pldEntries[kAgainWords * i + 2u]);\n"
         "        const uint pldFinal = " + of("pldPush.points[pldEntries[kAgainWords * i]]", "pldEntries[kAgainWords * i]") + ";\n"
         "        pldTo = " + of("pldWritten ? pldFinal : ", "") + "targetAt(pldFinal, pldPush.more);\n"
         "        const uint pldAsked = pldTwos ? twoPlaces(pldWord) : (pldMore >> i & 1u) == 0u ? 0x8421u : (pldWhole >> i & 1u) == 0u ? 0x9669u : 0xffffu;\n"  // all places, or the outer ones
         "        uint pldAll = 0u, pldOther = 0u;\n"
         "        bool pldLight = false;\n"  // a drawing's colours have no curve to go through
         "        float pldMost = 8.0 / 255.0;\n"
         "        float4 pldFar = pldNear;\n"
         "        [loop] for (uint n = 0u; n < 16u; ++n) {\n"
         "            if ((pldAsked >> n & 1u) == 0u || !againHas(pldWord, n)) continue;\n"
         "            const MaterialRecord r = unpackMaterial(gPldAnswers[16u * i + n], 0.0);\n"
         "            const float4 seen = seenAnswer(r);\n"
         "            const float off = answersApart(seen, pldNear);\n"
         "            pldAll |= 1u << n, pldLight = pldLight || !r.shown;\n"
         "            if (off > pldMost) pldMost = off, pldFar = seen;\n"
         "        }\n"
         "        [loop] for (uint n = 0u; n < 16u && pldLight; ++n) {\n"
         "            if ((pldAll >> n & 1u) == 0u) continue;\n"
         "            const float4 seen = seenAnswer(unpackMaterial(gPldAnswers[16u * i + n], 0.0));\n"
         "            if (answersApart(seen, pldFar) < answersApart(seen, pldNear)) pldOther |= 1u << n;\n"
         "        }\n"
         // Few places leave room for the point's own answer beside them, which lies in the middle, where none of them does. A still has the picture that all give.
         "        const uint pldWith = (pldPush.asking & kBounded) != 0u ? 1u : 0u, pldHad = countbits(pldAll) + pldWith;\n"
         "        uint4 pldFirstly = 0u;\n"
         "        if (pldWith != 0u) pldFirstly = (pldTo & kOfRest) != 0u ? pldPush.rest[pldTo & ~kOfRest] : pldPush.first[uint2(pldTo & 32767u, pldTo >> 15)];\n"
         "        const bool pldTwo = pldOther != 0u && (pldOther != pldAll || pldWith != 0u);\n"
         "        const uint pldPair = pldPush.view->pairs + 2u * (pldFirst + i);\n"
         "        [loop] for (uint turn = 0u; turn < (pldTwo ? 2u : 1u); ++turn) {\n"
         "            const uint pldOf = !pldTwo ? pldAll : turn != 0u ? pldOther : pldAll & ~pldOther;\n"
         "            RecordsMean pldMean = RecordsMean();\n"
         "            if (pldWith != 0u && turn == 0u) pldMean.add(unpackMaterial(pldFirstly, 0.0));\n"
         "            [loop] for (uint n = 0u; n < 16u; ++n)\n"
         "                if ((pldOf >> n & 1u) != 0u) pldMean.add(unpackMaterial(gPldAnswers[16u * i + n], 0.0));\n"
         "            record = pldMean.packed();\n"
         "            if (pldTwo) pldPush.rest[pldPair + turn] = record;\n"
         "        }\n"
         "        if (pldTwo) record = packedPair(pldPair, clamp((16u * countbits(pldOther) + pldHad / 2u) / pldHad, 1u, 15u));\n"
         "    " + kStoresRecord +
         "    } else if (pldEven) {\n"
         "            GroupMemoryBarrierWithGroupSync();\n"
         "            for (uint n = i; n < 64u; n += kPldThreads) gPldOff.max(uint(255.0 * answersApart(ofSeenWord(gPldSeen[0]), ofSeenWord(gPldSeen[n])) + 0.5));\n"
         "            GroupMemoryBarrierWithGroupSync();\n"
         "            if (i == 0u && gPldOff.load() <= kEvenOff) pldPush.asked[evenPlace(pldPush.size, pldMyTo)] = evenWord(gPldSeen[0]);\n"
         "    }\n}\n";
}

/// Where a surface's light is asked, on one point. All of what is said is looked at, or nobody would see what is no number.
std::string examined_place(const Kernel& k, const std::string& values, const std::string& fill) {
  std::string s = "struct PldPush { uint pldPoint[" + std::to_string(std::uint32_t(kPointWords)) + "]; " + values +
                  "DescriptorHandle<RWTexture2D<uint4>> output; Tex2D input; };\n"
                  "[[vk::push_constant]] ConstantBuffer<PldPush> pldPush;\n"
                  "[shader(\"compute\")] [numthreads(1, 1, 1)]\n"
                  "void " + kEntry + "(uint3 t : SV_DispatchThreadID) {\n"
                  "    " + k.type_name + ".Params p;\n" + k.asked + fill + "    PlacePoint at;\n";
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
         "    " + k.type_name + ".Params p;\n" + k.asked + fill +
         "    writeLightPlace(pldFrom + " + own + ", " + k.type_name + "::place(p, placePointOf(readMaterialPoint(pldFrom, " + reads_of(k) + ", pldPush.view, look), pldFrom + " + own + ")));\n"
         "}\n";
}

/// Something in space along one ray. An alpha below 0 is of light or of a share that cannot be.
std::string examined_ray(const Kernel& k, const std::string& values, const std::string& fill) {
  std::string s = "struct PldPush { uint pldPoint[" + std::to_string(std::uint32_t(kRayWords)) + "]; " + values +
                  "DescriptorHandle<RWTexture2D<float4>> output; Tex2D input; };\n"
                  "[[vk::push_constant]] ConstantBuffer<PldPush> pldPush;\n"
                  "[shader(\"compute\")] [numthreads(1, 1, 1)]\n"
                  "void " + kEntry + "(uint3 t : SV_DispatchThreadID) {\n"
                  "    " + k.type_name + ".Params p;\n" + k.asked + fill + "    const Ray ray = rayOf(";
  for (const auto& [at, size] : {std::pair{kRayFrom, 3}, {kRayTowards, 3}, {kRayNear, 1}, {kRayFar, 1}, {kRayWidth, 1}, {kRaySpread, 1}, {kRayOpening, 1}, {kRaySharp, 1}, {kRayFirst, 1}}) {
    wire::FieldT f;
    f.type = kFloat, f.size = std::uint8_t(size);
    s += value(f, "pldPush.pldPoint", at) + ", ";
  }
  return s + "1.0);\n    const bool pldAsks = pldPush.pldPoint[" + std::to_string(std::uint32_t(kRayAsks)) + "] != 0u;\n    bool pldOnce;\n"
             "    const Along a = alongOf<" + k.type_name + ">(p, ray, pldPush.pldPoint[" + std::to_string(std::uint32_t(kRaySeed)) + "], pldAsks, pldOnce);\n"
             "    if (pldAsks) {\n        pldPush.output[t.xy] = float4(pldOnce ? 1.0 : 0.0, 0.0, 0.0, 1.0);\n        return;\n    }\n"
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
         "    " + k.type_name + ".Params p;\n" + k.asked + fill +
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
                  "    " + k.type_name + ".Params p;\n" + k.asked + fill + "    PaintPoint at = PaintPoint(";
  wire::FieldT two;
  two.type = kFloat, two.size = 2;
  for (std::uint32_t part = 0; part < 6; ++part) s += (part ? ", " : "") + value(two, "pldPush.pldPoint", 2 * part);
  return s + ");\n    pldPush.output[t.xy] = " + k.type_name + "::eval(p, at, pldPush.pldPoint[" + std::to_string(std::uint32_t(kPaintSeed)) + "]);\n}\n";
}

/// And the picture of it. A pixel is asked at four places, a group of eight by eight pixels at once, and where their answers part, or lie off
/// the line between those of the pixels beside it, at twelve more, which all threads of the group share among them: `at` is where, `finer` how
/// much of the pixel's side a place stands for. The answers go through shared memory, so that nothing but the author's code is alive while it
/// runs. A type that draws its own edges, and one too dear for sixteen looks (pushed with `first`), is asked in the middle alone.
std::string shipped_paint(const Kernel& k, const std::string& values, const std::string& pushed, const std::string& fill) {
  return "struct PldValues { " + (values.empty() ? "uint pldNone; " : values) + "};\n"
         "struct PldPush { float4 turn; float4 from; float4 boxTurn; uint width; uint rows; uint first; uint seed; PldValues* pldValues; " + pushed + "uint2* output; };\n"
         "[[vk::push_constant]] ConstantBuffer<PldPush> pldPush;\n"
         "static const bool kPldEdges = (" + k.type_name + "::reads & kAskedOnce) == 0u;\n"
         // Of the sixteen the four that a line a quarter of a pixel wide can't pass between, and then the others: quarters of the pixel and
         // where in it, 16ths from its corner, two bytes each.
         "static const uint kPldPlaces[16] = { 0x0206u, 0x060eu, 0x0a02u, 0x0e0au,\n"
         "                                     0x0301u, 0x0109u, 0x000du, 0x0702u, 0x0506u, 0x040au, 0x0b05u, 0x0909u, 0x080eu, 0x0f01u, 0x0d05u, 0x0c0du };\n"
         "groupshared uint2 gPldAsked[256];\n"
         "groupshared uint4 gPldSum[64];\n"
         "groupshared uint gPldParts[64];\n"
         "groupshared uint gPldList[64];\n"
         "groupshared Atomic<uint> gPldCount;\n"
         "uint4 pldWide(uint2 v) { return uint4(v.x & 0xffffu, v.x >> 16, v.y & 0xffffu, v.y >> 16); }\n"
         "uint pldMost(int4 v) { v = abs(v); return uint(max(max(v.x, v.y), max(v.z, v.w))); }\n"
         "[shader(\"compute\")] [numthreads(8, 8, 1)]\n"
         "void " + kEntry + "(uint3 t : SV_DispatchThreadID, uint3 pldIn : SV_GroupThreadID, uint pldThread : SV_GroupIndex) {\n"
         "    const uint pldRow = pldPush.first & 0x7fffffffu;\n"
         "    const bool pldEdges = kPldEdges && (pldPush.first >> 31) == 0u, pldShown = t.x < pldPush.width && t.y < pldPush.rows;\n"
         "    const float4 a = pldPush.turn, b = pldPush.boxTurn, from = pldPush.from;\n"
         "    " + k.type_name + ".Params p;\n" + k.asked + fill +
         "    uint pldRounds = 1u, pldMine = ~0u, pldTotal = 0u;\n"
         "    if (pldThread == 0u) gPldCount.store(0u);\n"
         "    uint4 pldSum = 0u;\n"
         "    for (uint pldRound = 0u; pldRound < pldRounds && pldRound < 4u; ++pldRound) {\n"
         "        for (uint pldK = 0u; pldK < (pldEdges ? 4u : 1u); ++pldK) {\n"
         "            uint pldOf = pldThread, pldPlace = pldK;\n"
         "            const uint pldAsk = 256u * (pldRound - 1u) + 4u * pldThread + pldK;\n"
         "            if (pldRound != 0u) {\n"
         "                if (pldAsk >= pldTotal) break;\n"
         "                pldOf = gPldList[pldAsk / 12u], pldPlace = 4u + pldAsk % 12u;\n"
         "            } else if (!pldShown) break;\n"
         "            const uint2 xy = uint2(t.x, pldRow + t.y) - pldIn.xy + uint2(pldOf & 7u, pldOf >> 3);\n"
         "            const float finer = !pldEdges ? 1.0 : pldRound == 0u ? 0.5 : 0.25;\n"
         "            const float2 at_ = float2(xy) + (pldEdges ? (float2(kPldPlaces[pldPlace] >> 8, kPldPlaces[pldPlace] & 255u) - 8.0) / 16.0 : float2(0.0));\n"
         "            PaintPoint at = PaintPoint(a.xy * at_.x + a.zw * at_.y + from.xy, a.xy * finer, a.zw * finer, b.xy * at_.x + b.zw * at_.y + from.zw, b.xy * finer, b.zw * finer);\n"
         "            at.steps = 1.0 / finer;\n"
         "            const uint4 v = uint4(saturate(" + k.type_name + "::eval(p, at, pldPush.seed)) * 65535.0 + 0.5);\n"
         "            gPldAsked[4u * pldThread + pldK] = uint2(v.x | v.y << 16, v.z | v.w << 16);\n"
         "        }\n"
         "        if (!pldEdges) break;\n"
         "        GroupMemoryBarrierWithGroupSync();\n"
         "        if (pldRound == 0u) {\n"
         "            uint4 least = 65535u, greatest = 0u;\n"
         "            if (pldShown) [ForceUnroll] for (uint n = 0u; n < 4u; ++n) {\n"
         "                const uint4 v = pldWide(gPldAsked[4u * pldThread + n]);\n"
         "                pldSum += v, least = min(least, v), greatest = max(greatest, v);\n"
         "            }\n"
         "            gPldSum[pldThread] = pldSum;\n"
         "            GroupMemoryBarrierWithGroupSync();\n"
         "            bool pldParts = pldShown && pldMost(int4(greatest) - int4(least)) > 8u * 257u;\n"
         "            [ForceUnroll] for (uint way = 0u; way < 2u; ++way) {\n"
         "                const uint one = way == 0u ? 1u : 8u, x = way == 0u ? pldIn.x : pldIn.y;\n"
         "                const bool last = way == 0u ? t.x + 1u >= pldPush.width : t.y + 1u >= pldPush.rows;\n"
         "                if (!pldShown || pldParts) continue;\n"
         "                const uint from_ = x == 0u ? pldThread + one : x == 7u || last ? pldThread - one : pldThread;\n"
         "                const bool there = x == 0u ? (way == 0u ? t.x + 2u < pldPush.width : t.y + 2u < pldPush.rows) : x > 1u || !last;\n"
         "                if (!there) continue;\n"
         "                const int4 bent = int4(gPldSum[from_ - one]) + int4(gPldSum[from_ + one]) - 2 * int4(gPldSum[from_]);\n"
         "                pldParts = pldMost(bent) > 2u * 4u * 4u * 257u;\n"
         "            }\n"
         "            if (pldParts) pldMine = gPldCount.add(1u), gPldList[pldMine] = pldThread;\n"
         "            GroupMemoryBarrierWithGroupSync();\n"
         "            pldTotal = 12u * gPldCount.load(), pldRounds = 1u + (pldTotal + 255u) / 256u;\n"
         "        } else if (pldMine != ~0u) {\n"
         "            const uint low = 256u * (pldRound - 1u);\n"
         "            for (uint n = 12u * pldMine; n < 12u * pldMine + 12u; ++n)\n"
         "                if (n >= low && n < low + 256u) pldSum += pldWide(gPldAsked[n - low]);\n"
         "        }\n"
         "        GroupMemoryBarrierWithGroupSync();\n"
         "    }\n"
         "    if (!pldShown) return;\n"
         "    uint2 pldAnswer = gPldAsked[4u * pldThread];\n"
         "    if (pldEdges) {\n"
         "        const uint many = pldMine != ~0u ? 16u : 4u;\n"
         "        const uint4 v = (pldSum + many / 2u) / many;\n"
         "        pldAnswer = uint2(v.x | v.y << 16, v.z | v.w << 16);\n"
         "    }\n"
         "    pldPush.output[(pldRow + t.y) * pldPush.width + t.x] = pldAnswer;\n"
         "}\n";
}

/// What the type's function is called with, as its declaration has it, and what it gives.
struct Asked {
  const char *gives, *takes, *names, *interface, *function;
};
Asked asked_of(Point p, bool place) {
  if (place) return {"LightPlace", "PlacePoint at", "at", "ILitAtPlace", "place"};
  switch (p) {
    case kPainted: return {"Answer", "MaterialPoint at, Arriving light", "at, light", "IPaintedSurface", "eval"};
    case kPaint: return {"float4", "PaintPoint at, uint seed", "at, seed", "IPaint", "eval"};
    case kAlongRay: return {"Along", "Ray ray, uint seed", "ray, seed", "IAlongRay", "eval"};
    case kMatter: return {"Matter", "InsidePoint at, uint seed", "at, seed", "IMatter", "at"};
    default: return {"Material", "MaterialPoint at", "at", "ISurfaceMaterial", "eval"};
  }
}
constexpr const char* kStandIn = "PldAuthor";
constexpr const char* kNoWalk = "export public static const bool kWalksHere = false;\n";  // palladion.space, walkMet
/// The textures that are pushed beside the values' address, as what a function takes.
std::vector<std::string> pushed_handles(const std::vector<std::unique_ptr<wire::FieldT>>& fields, bool surface) {
  std::vector<std::string> all;
  std::uint32_t handle = 0;
  for (const auto& f : fields) {
    if (numbers(f->type)) continue;
    if (!grid_axes(f->type) && !surface && f->type != kSampler) all.push_back(std::string(handle_type(f->type)) + " pldHandle" + std::to_string(handle));
    handle += grid_axes(f->type) ? kGridTextures : 1;
  }
  return all;
}
std::string joined(const std::vector<std::string>& all, const char* before, bool names) {
  std::string s;
  for (const std::string& a : all) s += before + (names ? a.substr(a.find(' ') + 1) : a);
  return s;
}
/// The type that a shell is made round. What it answers lies in memory, so that nothing is known of it; and what the author's code may do beside
/// answering, it does: a gas tells of its march (palladion.space).
std::string stand_in(const Kernel& k, const std::vector<std::unique_ptr<wire::FieldT>>& fields, bool place) {
  const std::vector<std::string> handles = pushed_handles(fields, on_surface(k.point) || k.point == kMatter);
  const auto declared = [&](const Asked& a, const std::string& name, const std::string& at) {
    return "[noinline] " + std::string(a.gives) + " " + name + "(uint* values" + joined(handles, ", ", false) + ", " + a.takes + ") {\n" + (k.point == kAlongRay ? "    toldOf(ray, values);\n" : "") +
           "    return ((" + a.gives + "*)values)[uint(" + at + ")];\n}\n";
  };
  const Asked a = asked_of(k.point, false), l = asked_of(k.point, true);
  const auto calls = [&](const Asked& x, const std::string& name) {
    return "    static " + std::string(x.gives) + " " + x.function + "(Params p, " + x.takes + ") { return " + name + "(p.values" + joined(handles, ", p.", true) + ", " + x.names + "); }\n";
  };
  std::string s = declared(place ? l : a, kAsk, k.point == kAlongRay ? "ray.near" : place ? "at.value" : k.point == kPaint ? "at.along" : k.point == kMatter ? "at.width" : "at.frame") +
                  "[noinline] uint " + kOwnWords + "(uint* values) { return values[0]; }\n"
                  "struct " + kStandIn + " : " + (place ? l : a).interface + " {\n    struct Params { uint* values; " + joined(handles, "", false).insert(0, "") + "};\n";
  if (!handles.empty()) {  // each a member of its own
    const std::string together = joined(handles, "", false);
    std::string apart;
    for (const std::string& h : handles) apart += h + "; ";
    s.replace(s.rfind(together), together.size(), apart);
  }
  if (on_surface(k.point) || k.point == kPaint) s += "    static const uint reads = " + std::to_string(k.reads & 31u) + "u;\n";
  if (k.point == kPainted) s += "    static const uint lamps = 0u;\n";  // `told` says it
  s += place ? calls(l, kAsk) + "    static Answer eval(Params p, MaterialPoint at, Arriving light) { return ((Answer*)p.values)[0]; }\n" : calls(a, kAsk);
  return s + "}\n";
}

std::string head(const Kernel& k) { return "import palladion.shader;\nimport palladion.graph.rounding;\nimport palladion.graph.tables;\n" + (k.role == Role::Shell ? std::string() : "import \"" + k.module_path + "\";\n" + kSetters + k.formulas); }

/// What of a block holds the values and the handles, and the statements that fill Params from it.
struct Filling {
  std::string values, pushed, fill;
  std::map<std::string, std::string> engines;  // of kInsideFields, each one's value
};
/// Of a shell: where the values lie, for the stand-in; and the engine's own, which follow those of Params.
Filling handed_on(const std::vector<std::unique_ptr<wire::FieldT>>& fields, bool surface) {
  Filling out;
  const std::string from = surface ? "(uint*)pldValues" : "(uint*)pldPush.pldValues";
  out.fill = "    p.values = " + from + ";\n";
  for (const std::string& h : pushed_handles(fields, surface)) {
    const std::string name = h.substr(h.find(' ') + 1);
    out.pushed += h + "; ", out.fill += "    p." + name + " = pldPush." + name + ";\n";
  }
  std::uint32_t at = 0;
  for (const auto& f : fields)
    if (engines(*f)) {
      std::string s;
      for (std::uint32_t e = 0; e < f->elements; ++e) {
        std::string row = row_type(*f) + "(";
        for (std::uint32_t c = 0; c < f->size; ++c, ++at) row += (c ? ", " : "") + ("asfloat(((uint*)pldValues)[" + std::string(kOwnWords) + "((uint*)pldValues) + " + std::to_string(at) + "u])");
        s += (e ? ", " : "") + row + ")";
      }
      out.engines[f->name] = f->elements > 1 ? matrix_type(*f, f->elements) + "(" + s + ")" : s;
    }
  return out;
}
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

void formula_code(Kernel& k, const std::vector<FormulaField>& fields, const std::vector<std::unique_ptr<wire::FormulaT>>& formulas, bool marked) {
  k.formulas.clear(), k.asked.clear();
  for (const FormulaField& f : fields) k.asked += "    p." + f.name + " = " + f.type + "(FormulaCall(" + std::to_string(f.which) + "));\n";
  if (formulas.empty() && !marked) return;
  std::uint32_t given = 0;
  std::string each, cases;
  for (const FormulaField& f : fields)
    if (marked && f.which < 0) {
      const std::string name = "pldMissing" + std::to_string(-f.which);
      each += "[vk::constant_id(" + std::to_string(kMissing - f.which) + ")] const float " + name + " = 0.0;\n";
      cases += "        case " + std::to_string(f.which) + ": return " + name + ";\n";
    }
  for (std::size_t i = 0; i < formulas.size(); ++i) {
    given += formulas[i]->given;
    const auto field = std::ranges::find(fields, int(i), &FormulaField::which);
    const bool color = field != fields.end() && field->color && k.point != kPaint;  // whose colours stay encoded
    each += "float4 pldFormula" + std::to_string(i) + "(float4 x) {\n" + formulas[i]->body + "}\n";
    cases += "        case " + std::to_string(i) + ": " + (color ? "{ const float4 v = pldFormula" + std::to_string(i) + "(x); return float4(linear(v.xyz), v.w); }\n" : "return pldFormula" + std::to_string(i) + "(x);\n");
  }
  // Under a name of its own: what it takes is the author's to pay, which the wrapper's loops over arrays are not (loops.cpp).
  k.formulas = "#line 1 \"pld_formulas.slang\"\nstatic float pldGiven[" + std::to_string(std::max(given, 1u)) + "];\n" + each +
               "export public struct PldFormulas : IPldFormulas {\n  public static float4 at(int which, float4 x) {\n    switch (which) {\n" + cases + "    }\n    return 0.0;\n  }\n};\n#line default\n";
}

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
  if (p == kPainted) return painted_kernel();
  if (p == kPaint) return "paint.v2";
  if (p == kAlongRay) return "along_ray.v1";
  if (p == kMatter) return kAskers[0].kernel();
  if (repeats) return p != kDataTexel ? "frame_passes" : f <= kHalf4 ? "data_passes.half" : "data_passes";
  return p == kFrameEffect ? "frame_effect" : p == kFrameFilter ? "frame_filter" : f <= kHalf4 ? "data_texel.half" : "data_texel";
}

namespace {
// Which of the two a surface's kernel is. A material that is asked once keeps shipped_surface's, whose kPldEdges is false then: the open sea was dearer by
// first_surface's (an L4, 1080p: 5.6 -> 6.2 and 5.15 -> 6.45 ms, at 8 steps of the shutter 11.4 -> 13.7). Painted ones weren't timed.
bool first_alone(const Kernel& k) { return k.first || (k.point == kPainted && (k.reads & kAskedOnce) != 0); }
}  // namespace
std::string wrapper(const Kernel& k, const std::vector<std::unique_ptr<wire::FieldT>>& fields, const std::vector<Table>& tables, bool far) {
  static const char* const texels[] = {"float", "float2", "float4", "float", "float2", "float4", "uint", "uint2", "uint4"};
  const bool surface = on_surface(k.point);
  const Block b = block_of(fields, k.repeats, k.point);
  if (k.role == Role::Shell) {
    Kernel of = k;
    of.type_name = kStandIn;
    const auto [values, pushed, fill, _] = handed_on(fields, surface);
    const std::string all = head(k) + (surface ? "import palladion.graph.material_points;\nimport palladion.graph.found_points;\n" : b.space ? "import palladion.graph.space_rays;\n" : "") + stand_in(k, fields, false);
    return all + (surface ? (first_alone(k) ? first_surface(of, values, fill) : shipped_surface(of, values, fill)) : b.paint ? shipped_paint(of, values, pushed, fill) : shipped_ray(of, values, pushed, fill));
  }
  const auto [values, pushed, fill, _] = filling(b, fields, tables, far, surface);
  if (surface) return head(k) + "import palladion.graph.material_points;\n" + (far ? "import palladion.graph.found_points;\n" : "") + (!far ? examined_surface(k, values, fill) : first_alone(k) ? first_surface(k, values, fill) : shipped_surface(k, values, fill));
  if (b.paint) return head(k) + (far ? shipped_paint(k, values, pushed, fill) : examined_paint(k, values, fill));
  if (b.space) return head(k) + "import palladion.graph.space_rays;\n" + (far ? shipped_ray(k, values, pushed, fill) : kNoWalk + examined_ray(k, values, fill));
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
       "    " + k.type_name + ".Params p;\n" + k.asked + fill;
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
  if (k.role == Role::Shell) {
    Kernel of = k;
    of.type_name = kStandIn;
    return head(k) + "import palladion.graph.material_points;\n" + stand_in(k, fields, true) + shipped_place(of, "", handed_on(fields, true).fill);
  }
  const auto [values, pushed, fill, _] = filling(block_of(fields, false, k.point), fields, tables, far, true);
  return head(k) + "import palladion.graph.material_points;\n" + (far ? shipped_place(k, values, fill) : examined_place(k, values, fill));
}

std::string part_wrapper(const Kernel& k, const std::vector<std::unique_ptr<wire::FieldT>>& fields, const std::vector<Table>& tables, bool place) {
  const bool surface = on_surface(k.point) || k.point == kMatter;
  auto [values, pushed, fill, _] = filling(block_of(fields, false, k.point), fields, tables, true, surface);
  if (!surface) {  // the function's own arguments stand where the kernel's push does
    for (std::size_t at; (at = fill.find("pldPush.pldValues->")) != fill.npos;) fill.erase(at, 8);
    for (std::size_t at; (at = fill.find("pldPush.pldHandle")) != fill.npos;) fill.erase(at, 8);
    for (std::size_t at; (at = fill.find("(uint*)pldPush.")) != fill.npos;) fill.erase(at + 7, 8);
  }
  std::uint32_t own = 0;
  for (const auto& f : fields)
    if (numbers(f->type) && !engines(*f)) own += std::uint32_t(f->size) * f->elements;
  const std::vector<std::string> handles = pushed_handles(fields, surface);
  const Asked a = asked_of(k.point, place);
  // The entry is there so that the functions are; it is left behind (splice.h). What they are given comes out of a loop, or the compiler made
  // of them such as take an address.
  std::string entry, members;
  for (std::string rest = std::string(a.takes) + ", "; !rest.empty();) {
    const std::string one = rest.substr(0, rest.find(", ")), type = one.substr(0, one.find(' ')), name = one.substr(one.find(' ') + 1);
    members += type + "* " + name + "; ", entry += ", pldAny(pldPush." + name + ", pldPush.many)";
    rest.erase(0, rest.find(", ") + 2);
  }
  std::string own_handles;
  for (const std::string& h : handles) own_handles += h + "; ";
  if (k.point == kAlongRay) members += "Heard* heard; ";
  return head(k) + (k.point == kAlongRay ? "import palladion.space;\n" + std::string(kNoWalk) : "") + "struct PldValues { " + (values.empty() ? "uint pldNone; " : values) + "};\n"
         "[noinline] " + a.gives + " " + kAsk + "(uint* pldFrom" + joined(handles, ", ", false) + ", " + a.takes + ") {\n    PldValues* pldValues = (PldValues*)pldFrom;\n    " + k.type_name + ".Params p;\n" + k.asked + fill +
         "    return " + k.type_name + "::" + a.function + "(p, " + (k.point == kMatter ? "at, " + std::to_string(k.seed) + "u" : std::string(a.names)) + ");\n}\n"  // its shell is one for all seeds
         "[noinline] uint " + kOwnWords + "(uint* values) { return " + std::to_string(own) + "u; }\n"
         "struct PldPush { uint* values; " + own_handles + members + a.gives + "* to; uint* words; uint many; };\n[[vk::push_constant]] ConstantBuffer<PldPush> pldPush;\n"
         "T pldAny<T>(T* from, uint many) {\n    T one = from[0];\n    for (uint k = 1u; k < many; ++k) one = from[k];\n    return one;\n}\n"
         "[shader(\"compute\")] [numthreads(1, 1, 1)]\nvoid " + kEntry + "() {\n" + (k.point == kAlongRay ? "    hear(pldPush.heard);\n" : "") + "    pldPush.to[0] = " + kAsk + "(pldPush.values" + joined(handles, ", pldPush.", true) + entry + ");\n" + (k.point == kAlongRay ? "    heard(pldPush.heard);\n" : "") + "    pldPush.words[0] = " + kOwnWords + "(pldPush.values);\n}\n";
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
         "    " + k.type_name + ".Params p;\n" + k.asked + fill +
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
  const auto [values, pushed, fill, told] = k.role == Role::Shell ? handed_on(fields, true) : filling(block_of(fields, false, k.point), fields, tables, true, true);
  const std::string type = k.role == Role::Shell ? kStandIn : k.type_name;
  Kernel round = k;
  round.type_name = type;
  const auto of = [&](const char* name, const char* none) { const auto at = told.find(name); return at == told.end() ? std::string(none) : at->second; };
  const bool deep = (k.reads & kReadsDepth) != 0;
  return head(k) + "import palladion.graph.material_points;\nimport palladion.graph.found_points;\n" + (deep ? "import palladion.graph.skin_depth;\n" : "") + (k.role == Role::Shell ? stand_in(k, fields, false) : std::string()) +
         shipped_surface(round, values, fill, "faceOf(" + type + "::at(p, insideOf(at, " + of(kRestField, "float3x4(0.0)") + ", " + of("at.seconds", "0.0") + ", " +
                                              // Copies have looks of their own past the draws', and nothing cuts them.
                                              (deep ? "pldPush.view->deeps != 0u && pldLook < pldPush.view->copies ? ((SkinOf*)((uint*)pldPush.looks + pldPush.view->deeps) + pldLook)->depth(at.own) : 0.0" : "0.0") +
                                              "), " + (k.role == Role::Shell ? std::string("0") : std::to_string(k.seed)) + "u), look, " + of("inside.way", "0.0") + ", look.lit() ? pldInside : " + of("inside.light", "0.0") + ")");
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
       "    " + k.type_name + ".Params p;\n" + k.asked + fill +
       "    const int count = " + k.type_name + "::passes(p, pldPush.extent" + (k.point == kDataTexel ? "" : ", pldPush.step") + ");\n"
       "    int2 size = pldPush.extent;\n";
  if (k.sized) s += "    if (pldPush.index < count - 1) size = " + k.type_name + "::size(p, Pass(pldPush.index, count), size);\n";
  return s + "    pldPush.output[t.xy] = uint4(uint(count), uint2(size), " + (k.sized ? "1u" : "0u") + ");\n}\n";
}

}  // namespace palladion::shaderc
