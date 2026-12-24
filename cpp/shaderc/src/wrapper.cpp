#include "wrapper.h"

#include <cstdio>

namespace palladion::shaderc {
namespace {

bool numbers(std::uint8_t type) { return type <= kBool; }

const char* handle_type(std::uint8_t type) { return type == kTexture ? "Tex2D" : type == kTextureUint ? "Tex2DUint" : "Sampler"; }

/// `n` words from `at` as an expression of the field's type.
std::string value(const wire::FieldT& f, const std::string& words, std::uint32_t at) {
  static const char* const names[] = {"float", "int", "uint", "bool"};
  const std::string type = std::string(names[f.type]) + (f.size > 1 ? std::to_string(f.size) : "");
  std::string s = type + "(";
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

std::string head(const Kernel& k) { return "import palladion.graph.package;\nimport \"" + k.module_path + "\";\n" + kSetters; }

}  // namespace

Block block_of(const std::vector<std::unique_ptr<wire::FieldT>>& fields, bool repeats) {
  Block b;
  b.repeats = repeats;
  for (const auto& f : fields) {
    if (numbers(f->type)) b.words += std::uint32_t(f->size) * f->elements;
    else ++b.handles, b.textures += f->type != kSampler;
  }
  b.words += b.words & 1;  // a handle lies on 8 bytes
  b.far = 4 * b.words + 8 * b.handles > b.most_bytes();
  return b;
}

const char* kernel_name(Point p, Format f, bool repeats) {
  if (repeats) return p != kDataTexel ? "frame_passes" : f <= kHalf4 ? "data_passes.half" : "data_passes";
  return p == kFrameEffect ? "frame_effect" : p == kFrameFilter ? "frame_filter" : f <= kHalf4 ? "data_texel.half" : "data_texel";
}

std::string wrapper(const Kernel& k, const std::vector<std::unique_ptr<wire::FieldT>>& fields, bool far) {
  static const char* const texels[] = {"float", "float2", "float4", "float", "float2", "float4", "uint", "uint2", "uint4"};
  const Block b = block_of(fields, k.repeats);
  std::string values, pushed, fill;
  if (b.words) values += "uint pldWords[" + std::to_string(b.words) + "]; ";
  const std::string from = far ? "pldPush.pldValues->" : "pldPush.";
  std::uint32_t at = 0, handle = 0;
  for (const auto& f : fields) {
    if (!numbers(f->type)) {
      const std::string h = "pldHandle" + std::to_string(handle++);
      const bool beside = far && f->type != kSampler;
      (beside ? pushed : values) += std::string(handle_type(f->type)) + " " + h + "; ";
      fill += "    p." + f->name + " = " + (beside ? "pldPush." : from) + h + ";\n";
      continue;
    }
    fill += filled(*f, from + "pldWords", at);
  }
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
  // The rounding by its own name: through package.slang's `rounded` a compile takes 8 ms longer of 65.
  const std::string passes = "Pass(pldPush.index, pldPush.count), " + (k.point == kDataTexel ? "Texels<" + texel + ">" : "Picture") + "(pldPush.before, pldExtent(pldPush.wrote))";
  if (k.point == kDataTexel) {
    s += "    " + texel + " v = " + k.type_name + "::eval(p, xy, " + (k.repeats ? "uint2(pldExtent(pldPush.own)), " + passes : "pldPush.size") + ", pldPush.seed);\n";
    // Passes hand theirs on in 32 bits, so that what adds up over many is not rounded in each.
    if (k.format <= kHalf4)
      s += std::string("    ") + (k.repeats ? "if (pldPush.index == pldPush.count - 1) " : "") + "v = " +
           (k.format == kHalf ? "roundHalf(v)" : k.format == kHalf2 ? "float2(roundHalf(v.x), roundHalf(v.y))" : "roundHalf4(v)") + ";\n";
    s += "    pldPush.output[xy] = v;\n";
  } else {
    char height[40];
    std::snprintf(height, sizeof height, "%.9g", k.frame_height);
    const std::string h = std::string(height).find_first_of(".e") == std::string::npos ? std::string(height) + ".0" : height;
    s += "    const FramePoint at = FramePoint(int2(xy), " + std::string(k.repeats ? "pldExtent(pldPush.own), pldExtent(pldPush.result), " : "int2(pldPush.size), ") + h +
         ");\n    pldPush.output[xy] = roundHalf4(" + k.type_name + "::eval(p, at, " +
         (k.repeats               ? passes + ", Picture(pldPush.input, pldExtent(pldPush.result))"
          : k.point == kFrameEffect ? "pldPush.input.Load(int3(int2(xy), 0))" : "FrameIn(pldPush.input, int2(xy), int2(pldPush.size), int(pldPush.reach))") +
         ", pldPush.seed));\n";
  }
  return s + "}\n";
}

std::string passes_wrapper(const Kernel& k, const std::vector<std::unique_ptr<wire::FieldT>>& fields) {
  const std::uint32_t words = block_of(fields, true).words;
  std::string s = head(k), fill, handles;
  std::uint32_t at = 0, handle = 0;
  for (const auto& f : fields) {
    if (numbers(f->type)) {
      fill += filled(*f, "pldPush.pldWords", at);
      continue;
    }
    // Pushed past what is given: the scan takes it for no handle, and so refuses to read a texture here.
    const std::string h = "pldHandle" + std::to_string(handle++);
    handles += std::string(handle_type(f->type)) + " " + h + "; ";
    fill += "    p." + f->name + " = pldPush." + h + ";\n";
  }
  s += "struct PldPush { int2 extent; float step; int index; " + (words ? "uint pldWords[" + std::to_string(words) + "]; " : std::string()) +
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
