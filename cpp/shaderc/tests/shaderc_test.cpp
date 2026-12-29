// The compiler of a package's shaders, as the build job asks it (C12 N6, the checker's parts 1, 2, 3 and 5).
#include <gtest/gtest.h>

#include <signal.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <regex>
#include <set>
#include <thread>
#include <tuple>

#include "edits.h"
#include "palladion/shaderc/asked.h"
#include "palladion/shaderc/client.h"
#include "palladion/shaderc/kernels.h"
#include "palladion/shaderc/passes.h"
#include "palladion/shaderc/spirv.h"

namespace {

using namespace palladion::shaderc;

const std::string kLook = R"(import palladion.shader;
import noise.cells;
struct Grade : IFrameEffect {
    struct Params {
        float amount;
        [Color] float3 ink;
        bool wet;
        [Range(0.5, 2.0)] float gamma;
        Tex2D paper;
        Sampler smp;
        float3x3 turn;
        int kinds[3];
    };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        const float v = saturate(1.0 - p.amount * dot(at.position, at.position) * 0.02);
        const float4 t = p.paper.SampleLevel(p.smp, at.position, 0.0);
        float3 c = pow(max(colour.rgb, 0.0) * v + 0.001, p.gamma) * cell(at.position);
        for (int k = 0; k < min(p.kinds[1], 16); ++k) c = mul(p.turn, c) + p.ink * random(seed, k, int3(at.pixel, 0));
        return float4(c * t.rgb, colour.a);
    }
};
)";
const std::string kCells = "module cells;\npublic float cell(float2 p) { const float2 f = frac(p); return 0.5 + 0.5 * f.x * f.y; }\n";

wire::RequestT compile(std::string text, std::string type, bool texel = false, bool metal = false) {
  wire::RequestT q;
  q.compile = std::make_unique<wire::CompileT>();
  const auto file = [&](std::string path, std::string t) {
    q.compile->files.push_back(std::make_unique<wire::FileT>());
    q.compile->files.back()->path = std::move(path);
    q.compile->files.back()->text = std::move(t);
  };
  file("look.slang", std::move(text));
  file("noise/cells.slang", kCells);
  q.compile->type_name = std::move(type);
  q.compile->texel = texel;
  q.compile->metal = metal;
  q.compile->frame_height = 8;
  return q;
}
std::string said(const std::vector<std::unique_ptr<wire::MessageT>>& all) {
  std::string s;
  for (const auto& m : all) s += m->file + ":" + std::to_string(m->line) + ": " + m->text + "\n";
  return s;
}
std::uint32_t bits(float v) { return std::bit_cast<std::uint32_t>(v); }

/// An effect of one line over `Params { fields }`.
std::string effect(const std::string& body, const std::string& fields = "float x;", const std::string& outside = "") {
  return "import palladion.shader;\n" + outside + "struct E : IFrameEffect {\n    struct Params { " + fields + " };\n    static float4 eval(Params p, FramePoint at, float4 c, uint seed) {\n" + body +
         "\n    }\n};\n";
}

wire::RequestT check(const wire::CompiledT& c, std::vector<std::uint32_t> words, std::uint32_t reach = 0) {
  wire::RequestT q;
  q.check = std::make_unique<wire::CheckT>();
  q.check->examined = c.examined;
  q.check->point = c.point;
  q.check->type_file = "look.slang";
  q.check->type_line = 3;
  auto given = std::make_unique<wire::CheckValuesT>();
  given->words = std::move(words);
  given->reach = reach;
  for (const auto& f : c.fields) {
    q.check->fields.push_back(std::make_unique<wire::FieldT>(*f));
    if (f->type == 4 || f->type == 5) given->textures.push_back(std::make_unique<wire::CheckTextureT>());
    if (f->type == 6) given->samplers.push_back(std::make_unique<wire::CheckSamplerT>());
  }
  q.check->width = 640;
  q.check->height = 360;
  q.check->seed = 7;
  q.check->scene.push_back(std::move(given));
  return q;
}

Client& client() { return Client::shared(); }

std::string compiled_says(std::string text, std::string type = "E", bool texel = false) {
  const auto r = client().ask(compile(std::move(text), std::move(type), texel));
  EXPECT_EQ(r->ended, wire::Ended::Well);
  return r->compiled ? said(r->compiled->messages) : "no answer";
}
std::string checked_says(const std::string& text, std::vector<std::uint32_t> words = {bits(1)}, std::uint32_t reach = 0) {
  const auto r = client().ask(compile(text, "E"));
  if (!r->compiled || r->compiled->codes.empty()) return "does not compile: " + (r->compiled ? said(r->compiled->messages) : "");
  const auto c = client().ask(check(*r->compiled, std::move(words), reach));
  EXPECT_EQ(c->ended, wire::Ended::Well);
  return c->checked ? said(c->checked->messages) : "no answer";
}

TEST(Shaderc, AnEffectCompilesForBothTargetsAndTellsItsFields) {
  const auto r = client().ask(compile(kLook, "Grade", false, true));
  ASSERT_TRUE(r->compiled);
  const wire::CompiledT& c = *r->compiled;
  ASSERT_EQ(said(c.messages), "");
  EXPECT_EQ(c.point, 1);
  EXPECT_EQ(c.kernel, "frame_effect");
  ASSERT_EQ(c.codes.size(), 2u);
  std::string fields;
  for (const auto& f : c.fields)
    fields += f->name + " " + std::to_string(f->type) + " " + std::to_string(f->size) + " " + std::to_string(f->elements) + (f->color ? " color" : "") + (f->ranged ? " ranged" : "") + "\n";
  EXPECT_EQ(fields, "amount 0 1 1\nink 0 3 1 color\nwet 3 1 1\ngamma 0 1 1 ranged\npaper 4 1 1\nsmp 6 1 1\nturn 0 3 3\nkinds 1 1 3\n");
  EXPECT_EQ(c.fields[3]->low, 0.5);
  EXPECT_EQ(c.fields[3]->high, 2.0);
  // 18 words and 2 handles are more than a pushed block has room for: the kernel that runs reads them by their address.
  std::vector<std::uint32_t> words(c.codes[0]->code.size() / 4);
  std::memcpy(words.data(), c.codes[0]->code.data(), words.size() * 4);
  Fault why;
  const auto far = parse(words, why, true);
  ASSERT_TRUE(far);
  EXPECT_TRUE(std::any_of(far->types.begin(), far->types.end(), [](const Type& t) { return t.kind == Type::Pointer && t.storage == 5349; }));  // PhysicalStorageBuffer
  const std::string metal(c.codes[1]->code.begin(), c.codes[1]->code.end());
  EXPECT_TRUE(metal.starts_with("#pragma METAL fp contract(off)\n"));
  EXPECT_NE(metal.find("csPackage"), metal.npos);
}

TEST(Shaderc, MetalIsAskedForNoTanhThatOverflows) {
  const auto metal = [](const std::string& body) {
    const auto r = client().ask(compile(effect(body), "E", false, true));
    EXPECT_TRUE(r->compiled && r->compiled->codes.size() == 2 && said(r->compiled->messages).empty());
    return r->compiled && r->compiled->codes.size() == 2 ? std::string(r->compiled->codes[1]->code.begin(), r->compiled->codes[1]->code.end()) : "";
  };
  const std::string held = metal("return tanh(c * p.x);"), none = metal("return c * p.x;");
  EXPECT_LT(held.find("#define tanh pld_tanh"), held.find("csPackage"));
  EXPECT_EQ(none.find("tanh"), none.npos);
}

TEST(Shaderc, WhatIsShippedIsValid) {
  // Of each kind, and of values that are pushed and values that are not.
  const std::string texel = "import palladion.shader;\nstruct T : IDataTexel { struct Params { bool3 b; float2x3 m[2]; }; typealias Texel = float4; static float4 eval(Params p, uint2 xy, uint2 extent, uint seed) { return float4(p.m[1][1], p.b.y ? 1.0 : 0.0); } };\n";
  const std::string filter = "import palladion.shader;\nstruct F : IFrameFilter { struct Params { float2 d; Tex2DUint n; }; static float4 eval(Params p, FramePoint at, FrameIn f, uint seed) { return f.load(int2(p.d)) * float(p.n.Load(int3(0)).x); } };\n";
  const std::pair<std::string, std::string> all[] = {{kLook, "Grade"}, {effect("return c * p.x;"), "E"}, {effect("return c;", ""), "E"}, {texel, "T"}, {filter, "F"}};
  for (const auto& [text, type] : all) {
    const auto r = client().ask(compile(text, type, type == "T"));
    ASSERT_EQ(said(r->compiled->messages), "") << type;
    const std::string path = ::testing::TempDir() + "pld_shipped_" + std::to_string(::getpid()) + ".spv";
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(r->compiled->codes[0]->code.data()), std::streamsize(r->compiled->codes[0]->code.size()));
    EXPECT_EQ(std::system((std::string(PLD_SPIRV_VAL) + " --target-env vulkan1.3 " + path).c_str()), 0) << type;
    std::remove(path.c_str());
  }
}

TEST(Shaderc, TexturesThatDifferBetweenThreadsAreMarked) {
  const auto r = client().ask(compile(effect("return p.t.Load(int3(at.pixel, 0)) + p.t.SampleLevel(p.s, at.uv, 0.0) * p.u.SampleGrad(p.s, at.uv, 0.1, 0.1);", "Tex2D t; Tex2D u; Sampler s;"), "E"));
  ASSERT_EQ(said(r->compiled->messages), "");
  std::vector<std::uint32_t> w(r->compiled->examined.size() / 4);
  std::memcpy(w.data(), r->compiled->examined.data(), w.size() * 4);
  Fault why;
  const auto m = parse(w, why);
  ASSERT_TRUE(m) << why.what;
  const auto marks = [&](bool differ) {
    const auto code = shipped(*m, differ);
    const std::string path = ::testing::TempDir() + "pld_differ_" + std::to_string(::getpid()) + ".spv";
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(code.data()), std::streamsize(code.size() * 4));
    EXPECT_EQ(std::system((std::string(PLD_SPIRV_VAL) + " --target-env vulkan1.3 " + path).c_str()), 0);
    std::remove(path.c_str());
    const auto again = parse(code, why);
    EXPECT_TRUE(again) << why.what;
    std::set<std::uint32_t> marked;
    for (const Instruction& i : again->instructions)
      if (i.op == 71 && again->operands(i)[1] == 5300) marked.insert(again->operands(i)[0]);
    // Each texel read is through one that is marked.
    std::size_t reads = 0;
    for (const Instruction& i : again->instructions)
      if (i.op == 95 || i.op == 88) {
        ++reads;
        EXPECT_EQ(marked.count(again->operands(i)[0]), differ ? 1u : 0u);
      }
    EXPECT_EQ(reads, 3u);
    return marked.size();
  };
  EXPECT_EQ(marks(false), 0u);
  EXPECT_GE(marks(true), 8u);
}

TEST(Shaderc, WhatIsShippedIsWhatWasReadWithoutItsLines) {
  const auto r = client().ask(compile(effect("return c * p.x + at.step;"), "E"));
  ASSERT_EQ(said(r->compiled->messages), "");
  const auto module = [](const std::vector<std::uint8_t>& b) {
    std::vector<std::uint32_t> w(b.size() / 4);
    std::memcpy(w.data(), b.data(), w.size() * 4);
    Fault why;
    auto m = parse(w, why);
    EXPECT_TRUE(m) << why.what;
    return *m;
  };
  const Module read = module(r->compiled->examined), ship = module(r->compiled->codes[0]->code);
  const auto operations = [](const Module& m, bool marks) {
    std::vector<std::uint16_t> v;
    for (const Instruction& i : m.instructions)
      if (i.op != 3 && i.op != 5 && i.op != 6 && i.op != 7 && i.op != 8 && i.op != 317 && (marks || i.op != 71)) v.push_back(i.op);
    return v;
  };
  EXPECT_EQ(operations(read, false), operations(ship, false));
  // No product joins a sum in one rounding.
  std::size_t marked = 0, rounded = 0;
  for (const Instruction& i : ship.instructions) {
    marked += i.op == 71 && ship.operands(i)[1] == 42;
    rounded += (i.op >= 129 && i.op <= 136 && i.op % 2 == 1) || i.op == 136 || i.op == 142;
  }
  EXPECT_GE(marked, rounded);
  EXPECT_GT(marked, 0u);
}

TEST(Shaderc, AFaultIsToldAtTheAuthorsLine) {
  // Part 1: what the front end finds.
  EXPECT_EQ(compiled_says(effect("return c * q.x;")), "look.slang:5: undefined identifier 'q'\n");
  EXPECT_EQ(compiled_says("import palladion.shader;\nstruct E : IFrameEffect {\n struct Params {};\n static float4 eval(Params p, float4 c) { return c; }\n};\n"),
            "look.slang:4: member 'eval' does not match interface requirement; IFrameEffect asks for `static float4 eval(Params p, FramePoint at, float4 colour, uint seed);`\n");
  EXPECT_EQ(compiled_says(effect("return c;"), "F"), "look.slang:0: has no type F; its types are E\n");
  EXPECT_EQ(compiled_says("import palladion.shader;\nstruct E { struct Params {}; };\n"), "look.slang:2: E is no IFrameEffect, IFrameFilter or IFramePasses, one of which an effect is\n");
  EXPECT_EQ(compiled_says(effect("float4 v; return v;")), "look.slang:5: use of uninitialized variable 'v'\n");
  EXPECT_NE(compiled_says("import palladion.shader;\nimport nowhere;\n" + effect("return c;")).find("look.slang:2: cannot open file 'nowhere"), std::string::npos);
  // What Params may hold.
  EXPECT_NE(compiled_says(effect("return c;", "double x;")).find("look.slang:3: Params' field \"x\" is a double; a field is float"), std::string::npos);
  EXPECT_NE(compiled_says(effect("return c;", "Tex2D x[3];")).find("textures and samplers are fields of their own"), std::string::npos);
  EXPECT_NE(compiled_says(effect("return c;", "[Range(2.0, 1.0)] float x;")).find("ends before it begins"), std::string::npos);
  EXPECT_NE(compiled_says(effect("return c;", "[Range(0.0, 1.0 / 3.0)] float x;")).find("something else than two plain numbers"), std::string::npos);
  EXPECT_EQ(compiled_says(effect("return c * p.x * __HALF__;", "[Range(-2, 1.5)] float x;", "#define __HALF__ 0.5\n")), "");
  // Many textures: up to nine beside values that are in memory.
  std::string nine = "float4x4 m; float4 a[4]; Sampler s; ", reads = "return c + p.m[0] + p.a[3]";
  for (int k = 0; k < 9; ++k) nine += "Tex2D t" + std::to_string(k) + "; ", reads += " + p.t" + std::to_string(k) + ".SampleLevel(p.s, at.position, 0.0)";
  EXPECT_EQ(compiled_says(effect(reads + ";", nine)), "");
  EXPECT_NE(compiled_says(effect(reads + ";", nine + "Tex2D more;")).find("reads 10 textures; one that has more than 80 bytes"), std::string::npos);
  // A file that marks what is public marks the shader too.
  EXPECT_NE(compiled_says("module look;\nimport palladion.shader;\nstruct E : IFrameEffect { struct Params { float x; }; static float4 eval(Params p, FramePoint at, float4 c, uint s) { return c; } };\n").find("public"), std::string::npos);
  EXPECT_NE(compiled_says(effect("return c;", "float x;", "import palladion.graph.package;\n")).find("the engine's own"), std::string::npos);
  EXPECT_NE(compiled_says(effect("return c;", "float x;", "// import palladion.graph.forms\nimport \"palladion/graph/rounding\";\n")).find("the engine's own"), std::string::npos);
}

TEST(Shaderc, AShaderReadsOnlyWhatItWasGiven) {
  // Part 2.
  const auto refused = [](const std::string& text, const std::string& what, std::uint32_t line = 0) {
    const std::string s = compiled_says(text);
    EXPECT_NE(s.find(what), s.npos) << s << text;
    if (line) EXPECT_TRUE(s.starts_with("look.slang:" + std::to_string(line) + ": ")) << s;
  };
  refused(effect("return c * extra[0];", "float x;", "StructuredBuffer<float> extra;\n"), "\"extra\"");
  refused(effect("return c + own.Load(int3(0));", "float x;", "Texture2D<float4> own;\n"), "\"own\"");
  refused(effect("shared = c; return shared;", "float x;", "groupshared float4 shared;\n"), "groupshared");
  refused(effect("return c + ddx(c);"), "takes a derivative", 5);
  refused(effect("return c * p.t.Sample(p.s, at.position);", "Tex2D t; Sampler s;"), "takes a derivative", 5);
  refused(effect("return c * WaveActiveSum(c.x);"), "Wave", 5);
  refused(effect("return c * float(double(p.x) * 1.5L);"), "64 bits", 5);
  refused(effect("const Tex2D t = Tex2D(uint2(3u, 0u)); return t.Load(int3(0));"), "makes a texture's or a sampler's handle", 5);
  refused(effect("return c * float(((uint2)p.t).x);", "Tex2D t;"), "handle", 5);
  refused(effect("float4 r = c; __target_switch { case spirv: r = 0.0; case metal: r = 1.0; } return r;"), "__target_switch", 5);
  refused(effect("return c;", "float x;", "float4 f() { return spirv_asm { OpUndef $$float4 result }; }\n"), "spirv_asm", 2);
  // And what it may: choosing between two textures it was given, a private variable, an array, a local table.
  EXPECT_EQ(compiled_says(effect("Tex2D t = p.x > 0.5 ? p.a : p.b; float w[3] = { 0.1, p.x, 0.3 }; at_ = w[uint(at.pixel.x) % 3u];\n return t.SampleLevel(p.s, at.position, 0.0) * at_;",
                                 "Tex2D a; float x; Tex2D b; Sampler s;", "static float at_;\n")),
            "");
}

TEST(Shaderc, EveryLoopIsCountedToALimit) {
  const auto loop = [](const std::string& body, const std::string& fields = "int n; float x;") { return effect("float4 r = c; bool more = true; float t = 0.0;\n" + body + "\n return r;", fields); };
  // What a filter, a march and a sum are written as.
  const std::string fine[] = {
      "for (int k = 0; k < 8; ++k) r += c * k;",
      "const int n = min(int(p.x / at.step), 20);\n for (int k = -n; k <= n; ++k) r += c * k;",
      "for (int i = 0; i < 200 && more; ++i) { t += abs(sin(t * p.x)); more = t < 100.0; r *= 0.99; }",
      "for (int i = 0; i < 200; ++i) { if (t > 100.0) break; if (r.x < 0.5) { t += 1.0; continue; } t += length(r.xy); }",
      "for (int i = 0; more; ++i) { if (i >= min(p.n, 64)) break; r = r * 0.9 + c; more = r.x < 3.0; }",
      "int i = 0; while (i < 10) { r *= 0.9; i += 3; }",
      "int i = 10; do { r *= 0.9; } while (--i > 0);",
      "for (uint i = 10u; i > 0u; --i) r *= 0.9;",
      "for (int i = 0; i != 12; i += 3) r *= 0.9;",
      "for (float s = 0.0; s < 1.0; s += 0.05) r += c * s;",
      "for (; t < 10.0; t += max(r.x, 0.01)) r = r * 0.9 + c;",
      "for (int i = 0; i < 8; ++i) for (int j = i; j >= 0; --j) for (int k = 0; k <= i + j; ++k) r += c * k;",
      "for (int i = 0; i < 6; ++i) { if (r.x > 0.5) return r; r = r * 0.9 + c; }",
      "for (int y = 0; y < 3; ++y) { for (int i = 0; i < 9; ++i) { if (r.y * i > 4.0) { more = false; break; } r += c; } if (!more) break; }",
      "for (int i = 0; i < clamp(p.n, 1, 64); ++i) r *= 0.9;",
      "for (int i = 0; i < int(clamp(r.x, 0.0, 1.0) * 32.0); ++i) r.y *= 0.9;",
      "for (int i = 0; i < (p.n & 15); ++i) r *= 0.9;",
      "for (int i = 0; i < at.extent.y / 8; ++i) r = r * 0.9 + c;",
      "const int n = clamp(p.n, 0, 64);\n for (int i = 0; i < n - 1; ++i) r *= 0.9;\n for (int i = n - 1; i >= 0; --i) r *= 0.8;",
      "for (int i = 0; i < 4 || (i < 64 && more); ++i) { r = r * 0.9 + c; more = r.x > 0.5; }",
      "for (int i = 0; i < int(min(max(r.x, 0.0), 32.0)); ++i) r.y *= 0.9;",
      "for (int i = 0; i < 50; ++i) { t += max(r.x, 0.01); t += 0.01; if (t > 9.0) break; r = r * 0.9 + c; }",
      "for (; t < 10.0; t += max(r.x, 0.01)) { t += 0.01; r = r * 0.9 + c; }",
      "const int step[4] = { 1, 1, 2, 2 };\n for (int i = 0; i < 64; i += step[at.pixel.x & 3]) r *= 0.9;",
  };
  for (const std::string& s : fine) EXPECT_EQ(compiled_says(loop(s)), "") << s;
  EXPECT_EQ(compiled_says(loop("for (int i = 0; i < p.n; ++i) r *= 0.9;", "[Range(1, 64)] int n;")), "");
  EXPECT_EQ(compiled_says(loop("const int n = int(ceil(p.x * 3.0));\n for (int i = -n; i <= n; ++i) r *= 0.9;", "[Range(0.0, 9.5)] float x;")), "");
  // A limit handed to a function: the greatest of what its callers give.
  const std::string sum = "float sum(float x, int n) { float s = 0.0; for (int i = 0; i < n; ++i) s = s * x + 1.0; return s; }\n";
  EXPECT_EQ(compiled_says(effect("return c * sum(p.x, 3) * sum(c.x, 60);", "float x; int n;", sum)), "");
  EXPECT_TRUE(compiled_says(effect("return c * sum(p.x, 3) * sum(c.x, p.n);", "float x; int n;", sum)).starts_with("look.slang:2: goes round a loop more than"));
  // What may not end.
  const auto refused = [&](const std::string& body, const std::string& what, std::uint32_t line = 6) {
    const std::string s = compiled_says(loop(body));
    EXPECT_TRUE(s.starts_with("look.slang:" + std::to_string(line) + ": ")) << body << "\n" << s;
    EXPECT_NE(s.find(what), s.npos) << body << "\n" << s;
  };
  const std::string uncounted = "a loop that nothing counts", unlimited = "give what it counts to a greatest value";
  refused("for (int i = 0; i < 8; ++i) for (int j = 0; j < 8; ++j) if (r.x * j > 2.0) i = 0; else r = r * 0.9 + c;", uncounted);
  refused("for (int i = 0; i < 8; i += p.n) r = r * 0.9 + c;", uncounted);
  refused("int m = 4; for (int i = 0; i < m; ++i) { r = r * 0.9 + c; if (r.x > 0.5) ++m; }", unlimited);
  refused("uint i = uint(p.n); do { r = r * 0.9 + c; } while (i-- > 0u);", unlimited);
  refused("for (int i = 0; i < 8; ++i) { if (r.x > 0.5) { --i; r.x -= 0.1; } r = r * 0.9 + c; }", uncounted);
  refused("while (more) { r *= 0.9; more = r.x > 0.1; }", uncounted);
  refused("while (t < 100.0) t += r.x * p.x;\n r *= t;", uncounted);
  refused("for (int i = 0; i < 8;) { r = r * 0.9 + c; if (r.x > 0.5) ++i; }", uncounted);
  refused("for (int i = 0; i < 8 || more; ++i) { r = r * 0.9 + c; more = r.x > 0.5; }", uncounted);
  refused("for (int i = 0; i < 8; ++i) { r = r * 0.9 + c; if (r.x > 0.5) i = 0; }", uncounted);
  refused("for (float s = 1.0; s < 100.0; s *= 1.1) r *= 0.9;", uncounted);
  refused("r *= 0.9;\n for (int i = 0; i < p.n; ++i) r *= 0.9;", unlimited, 7);
  refused("for (int i = 0; i < int(r.x); ++i) r.y *= 0.9;", unlimited);
  refused("for (int i = 0; i <= 2147483647; ++i) r = r * 0.9 + c;", unlimited);
  refused("for (int i = p.n; i < 8; ++i) r = r * 0.9 + c;", unlimited);
  refused("for (uint i = 9u; i >= 0u; --i) r = r * 0.9 + c;", "a loop");
  refused("if (p.x > 3.0) { for (uint i = 9u; i >= 0u; --i) r = r * 0.9 + c; }", "a loop");
  refused("for (int i = 0; i != 10; i += 3) r = r * 0.9 + c;", unlimited);
  refused("for (float s = 0.0; s < 1000000.0; s += 0.001) r = r * 0.9 + c;", unlimited);
  // One of two counters may be past its limit and come round to it again before the other is.
  refused("int i = 0, j = 0; while (i != 10 || j < 100) { ++i; ++j; r = r * 0.9 + c; }", "a loop");
  refused("uint i = 9u, j = 0u; while (i > 0u || j < 100u) { --i; ++j; r = r * 0.9 + c; }", "a loop");
  // Numbers that were never set, that are none, or that a float can't hold.
  refused("const int step[4] = { 1, 1, 2, 2 }; for (int i = 0; i < 64; i += step[p.n]) r = r * 0.9 + c;", "a loop");
  refused("int s[4]; s[0] = 1; s[1] = 2; for (int i = 0; i < 64; i += s[at.pixel.x & 3]) r = r * 0.9 + c;", "a loop");
  refused("for (int k = 0; k < 8; ++k) t += frac(p.x); for (int i = 0; i < int(t); ++i) r = r * 0.9 + c;", unlimited);
  refused("const float v = clamp(p.x, 0.0, 1e20); for (int i = 0; i < int(v * v / (v * v + 1.0) * 9.0); ++i) r = r * 0.9 + c;", unlimited);
  refused("for (float s = 0.0; s < 10.0; s = (s + 1e9) - 1e9 + 1.0) r = r * 0.9 + c;", "a loop");
  // Counts that multiply.
  const std::string many = compiled_says(loop("for (int i = 0; i < 1000; ++i)\n  for (int j = 0; j < 1000; ++j)\n   r = r * 0.9 + c * i;"));
  EXPECT_TRUE(many.starts_with("look.slang:8: takes up to ")) << many;
  EXPECT_NE(many.find("What a frame takes is not known from that"), many.npos) << many;  // no time is promised or feared
  refused("for (int i = 0; i < 100000; ++i)\n  for (int j = 0; j < 100000; ++j)\n   r = r * 0.9 + c * i;", "and may take 1e+09", 8);
}

TEST(Shaderc, WhatAPixelTakesIsCounted) {
  const auto counted = [](const std::string& body) {
    const auto r = client().ask(compile("import palladion.shader;\nstruct E : IFrameFilter {\n struct Params { float x; };\n static float4 eval(Params p, FramePoint at, FrameIn f, uint seed) {\n" + body + "\n }\n};\n", "E"));
    EXPECT_EQ(said(r->compiled->messages), "") << body;
    return std::array<std::uint64_t, 2>{r->compiled->operations, r->compiled->texture_reads};
  };
  const auto none = counted("return float4(p.x);"), one = counted("return f.load(int2(0));");
  EXPECT_EQ(none[1], 0u);
  EXPECT_EQ(one[1], 1u);
  EXPECT_EQ(counted("float4 s = 0.0; for (int k = -7; k <= 7; ++k) s += f.load(int2(k, 0)); return s;")[1], 15u);
  EXPECT_EQ(counted("float4 s = 0.0; for (int y = 0; y < 5; ++y) for (int x = y; x < 9; ++x) s += f.load(int2(x, y)); return s;")[1], 45u);  // as if each began at the least
  EXPECT_EQ(counted("float4 s = 0.0; int k = 4; do { s += f.load(int2(k, 0)); } while (--k > 0); return s;")[1], 4u);
  const std::uint64_t sum = counted("float v = p.x; for (int k = 0; k < 100; ++k) v = v * v + p.x; return float4(v);")[0] - none[0];
  EXPECT_GE(sum, 200u);
  EXPECT_LE(sum, 800u);
  // Of an author's switch all cases count: one leaves the loop, and the round before went through another.
  const std::string dear = "for (int j = 0; j < 100; ++j) v = v * v + p.x;";
  const auto cases = counted("float v = p.x; for (int k = 0; k < 2; ++k) { bool stop = false; switch (k) { case 0: " + dear + " break; default: " + dear + " stop = true; break; } if (stop) break; } return float4(v);")[0] - none[0];
  EXPECT_GE(cases, 2 * sum);
}

TEST(Shaderc, AShaderIsRunBeforeAGpuSeesIt) {
  // Part 3.
  int which = 0;
  const auto found = [&](const std::string& s, const std::string& what, std::uint32_t line) {
    ++which;
    EXPECT_NE(s.find(what), s.npos) << which << ": " << s;
    EXPECT_TRUE(s.starts_with("look.slang:" + std::to_string(line) + ": ")) << which << ": " << s;
  };
  EXPECT_EQ(checked_says(effect("return c * p.x;")), "");
  EXPECT_EQ(checked_says(kLook.substr(0, kLook.find("struct Grade")) + "struct E" + kLook.substr(kLook.find("struct Grade") + 12),
                         {bits(1), bits(0.2f), bits(0.3f), bits(0.4f), 1, bits(1), bits(1), 0, 0, 0, bits(1), 0, 0, 0, bits(1), 2, 3, 4}),
            "");
  const std::string dark = checked_says(effect("const float3 d = c.rgb * p.x;\n return float4(pow(d, 0.5), c.a);"));
  found(dark, "returns what is no number (NaN), from pow of a negative number", 6);
  EXPECT_NE(dark.find("on the colour (-0.05, 0.8, 0.2, 1)"), dark.npos) << dark;
  found(checked_says(effect("return float4(c.rgb / p.x, c.a);"), {bits(0)}), "from a division", 5);
  // Only somewhere in its range.
  const std::string low = checked_says(effect("return float4(c.rgb * log(p.x), c.a);", "[Range(0.0, 1.0)] float x;"), {bits(0.5f)});
  found(low, "the logarithm of 0", 5);
  EXPECT_NE(low.find("with x = 0"), low.npos) << low;
  found(checked_says(effect("float4 r = c;\n for (int k = 0; k < 1000000; ++k) r = r * 0.5 + c * p.x;\n return r;")), "did not end within", 6);
  found(checked_says(effect("float w[4] = { 0.0, 1.0, 2.0, 3.0 };\n return c * w[at.pixel.x / 8];")), "of an array of 4", 6);
  found(checked_says(effect("return c * float(uint(at.position.x) & 1u);")), "into a uint, which cannot hold it", 5);
  found(checked_says(effect("return float4(c.rgb, c.a * 1.5);")), "returns an alpha of 1.5; it is 0 to 1", 3);
  found(checked_says(effect("return saturate(c * sqrt(-p.x));")), "is no number (NaN)", 5);
  found(checked_says(effect("const float v = sqrt(-p.x);\n return v > 0.5 ? c : c * 0.5;")), "compares or clamps what is no number", 6);
}

TEST(Shaderc, AValueNeverSetIsRefusedWhereAnythingHangsOnIt) {
  const std::string never = "reads a value that was never set", always = never + ", wherever it comes to this line\n", once = never + " (at pixel 320, 180 of 640 x 360, on the colour (0, 0, 0, 1))\n";
  // Two parts of a colour are used, and the compiler leaves the third unset: through a function of the shader's, and the bool3
  // that linear() and encoded() choose by.
  const std::string part = "float4 part(float4 c, float x) {\n float4 d = saturate(c);\n d.rgb += clamp(x, -0.05, 0.05);\n return float4(saturate(d.rgb), d.a);\n}\n";
  EXPECT_EQ(checked_says(effect("const float3 e = encoded(linear(part(c, p.x).rgb));\n return float4(e.r, e.g, 0.0, 1.0);", "float x;", part)), "");
  // The shader's own vector, whose blue is set for some pixels or none.
  const std::string half = "float3 part(float x, bool blue) {\n float3 v;\n v.x = x;\n v.y = x * 0.5;\n if (blue) v.z = 0.1;\n return v * 0.5;\n}\n";
  const auto says = [&](const std::string& body, const std::string& outside = "") { return checked_says(effect(body, "float x; Tex2D t; Sampler s;", outside)); };
  EXPECT_EQ(says("const float3 e = linear(part(p.x, false));\n return float4(e.rg, 0.0, 1.0);", half), "");
  EXPECT_EQ(says("const float3 e = linear(part(p.x, at.pixel.x < 300));\n return float4(e.rg, 0.0, 1.0);", half), "");
  // Blue is used: told in the function, where it is first computed with, and not where the result is returned.
  EXPECT_EQ(says("const float3 e = linear(part(p.x, false));\n return float4(e, 1.0);", half), "does not compile: look.slang:7: " + always);
  EXPECT_EQ(says("const float3 e = linear(part(p.x, at.pixel.x < 300));\n return float4(e, 1.0);", half), "look.slang:7: " + once);
  // What is returned, a branch, an element's number, a place in a texture.
  EXPECT_EQ(says("float3 v; v.x = p.x;\n v.y = c.x;\n return float4(v, 1.0);"), "does not compile: look.slang:7: " + always);
  EXPECT_EQ(says("float v; if (at.pixel.x < 300) v = p.x;\n return float4(v);"), "look.slang:6: " + once);
  EXPECT_EQ(says("float3 v; v.x = p.x;\n if (v.y > 0.5) return c * 0.5;\n return c;"), "does not compile: look.slang:6: " + always);
  EXPECT_EQ(says("float2 v; v.x = p.x;\n return p.t.SampleLevel(p.s, v, 0.0);"), "does not compile: look.slang:6: " + always);
  const std::string element = says("const float w[2] = { 0.1, p.x }; int k[2]; k[0] = 1; if (at.pixel.x < 300) k[1] = 0;\n return c * w[k[at.pixel.y % 2]];");
  EXPECT_TRUE(element.starts_with("look.slang:6: " + never + " (at pixel ")) << element;
  // All of a vector is in its length, and not in each part of a cross product.
  EXPECT_EQ(says("float3 v; v.x = p.x;\n v.y = c.x;\n return float4(saturate(cross(v, c.rgb).z), 0.0, 0.0, 1.0);"), "");
  EXPECT_EQ(says("float3 v; v.x = p.x;\n v.y = c.x;\n return float4(normalize(v).x, 0.0, 0.0, 1.0);"), "does not compile: look.slang:7: " + always);
  // A truth that settles it without the others; where none does, it hangs on them.
  EXPECT_EQ(says("float3 v; v.x = p.x;\n v.y = c.x;\n return any(v > p.x - 1.0) ? c : c * 0.5;"), "");
  const std::string every = says("float3 v; v.x = p.x;\n v.y = c.x;\n return all(v > p.x - 1.0) ? c : c * 0.5;");
  EXPECT_TRUE(every.starts_with("look.slang:7: " + never + " (at pixel 0, 0 of 640 x 360, on the colour (1, 1, 1, 1))")) << every;
  EXPECT_EQ(says("float3 v; const bool set = at.pixel.x < 300; if (set) v = c.rgb * p.x;\n return set && v.x > 0.5 ? c : c * 0.5;"), "");
}

TEST(Shaderc, AFormulaOfTheScriptsIsPartOfTheCode) {
  const auto asks = [](std::string text, std::vector<std::array<std::string, 5>> of) {  // field, takes, gives, given, body
    auto q = compile(std::move(text), "E", false, true);
    for (const auto& [field, takes, gives, given, body] : of) {
      auto f = std::make_unique<wire::FormulaT>();
      f->field = field, f->takes = std::uint32_t(std::stoi(takes)), f->gives = std::uint32_t(std::stoi(gives)), f->given = std::uint32_t(std::stoi(given)), f->body = body;
      q.compile->formulas.push_back(std::move(f));
    }
    return client().ask(q);
  };
  const std::string way = "    return float4(x.x * pldGiven[0], x.y, 0.0, 0.0);\n", asked = "return float4(c.rgb * p.way.at(at.position).x + p.x, c.a);";
  const auto r = asks(effect(asked, "Formula2<float2> way; float x;"), {{"way", "2", "2", "1", way}});
  ASSERT_TRUE(r->compiled);
  EXPECT_EQ(said(r->compiled->messages), "");
  ASSERT_EQ(r->compiled->fields.size(), 2u);  // the formula itself is no value; what it is given is one
  EXPECT_EQ(r->compiled->fields[1]->name, "way.given");
  EXPECT_EQ(r->compiled->codes.size(), 2u);
  // A pixel pays for what it would if the rule were written in Slang by hand.
  const auto by_hand = client().ask(compile(effect("return float4(c.rgb * sin(at.position.x * p.more) + p.x, c.a);", "float x, more;"), "E", false, true));
  const auto by_it = asks(effect("return float4(c.rgb * p.way.at(at.position.x) + p.x, c.a);", "Formula1<float> way; float x;"), {{"way", "1", "1", "1", "    return float4(sin(x.x * pldGiven[0]), 0.0, 0.0, 0.0);\n"}});
  EXPECT_LE(by_it->compiled->operations, by_hand->compiled->operations + 5);
  // Its own loops count as often as they go round, and of several formulas a question takes what the dearest does, not what all do.
  const std::string slow = "    float s = x.x;\n    for (uint k = 0u; k < 1000u; ++k) s = s * 0.5 + x.x;\n    return float4(s);\n";
  const auto dear = asks(effect("return float4(c.rgb * p.way.at(at.position.x) + p.x, c.a);", "Formula1<float> way; float x;"), {{"way", "1", "1", "0", slow}});
  const auto both = asks(effect("return float4(c.rgb * p.way.at(at.position.x) + (p.other.given ? 0.0 : p.x), c.a);", "Formula1<float> way, other; float x;"), {{"way", "1", "1", "0", slow}, {"other", "1", "1", "0", slow}});
  EXPECT_EQ(said(both->compiled->messages), "");
  EXPECT_GT(dear->compiled->operations, 2000u);
  EXPECT_LT(both->compiled->operations, dear->compiled->operations + 100);
  // The trial runs through it, and tells what comes of it at the author's line.
  const auto tried = client().ask(check(*r->compiled, {bits(1), bits(1)}));
  EXPECT_EQ(said(tried->checked->messages), "");
  const auto bad = asks(effect(asked, "Formula2<float2> way; float x;"), {{"way", "2", "2", "1", "    return float4(log(-1.0 - abs(x.x)) * pldGiven[0]);\n"}});
  const std::string fault = said(client().ask(check(*bad->compiled, {bits(1), bits(1)}))->checked->messages);
  EXPECT_NE(fault.find("look.slang:5"), fault.npos) << fault;

  struct Case {
    std::string fields, body;
    std::vector<std::array<std::string, 5>> of;
    const char* says;
  };
  const Case cases[] = {
      {"Formula3<float> way;", "return p.way.at(0.0);", {{"way", "2", "1", "0", "    return x;\n"}}, "takes 2 numbers and gives 1: a Formula2<float>"},
      {"float way;", "return p.way;", {{"way", "2", "1", "0", "    return x;\n"}}, "is given a function, and is none: a Formula2<float> is"},
      {"float x;", "return p.x;", {{"way", "2", "3", "0", "    return x;\n"}}, "Params has no field \"way\""},
      {"Formula1<float> way[2];", "return p.way[0].at(0.0);", {}, "not an array's"},
      {"[Color] Formula1<float> way;", "return p.way.at(0.0);", {{"way", "1", "1", "0", "    return x;\n"}}, "[Color] is for"},
      {"Formula1<float> way;", "return p.way.at(0.0);", {}, "gives no function for it"},
      {"Formula1<float> way;", "return p.way.given ? p.way.at(0.0) : 1.0;", {}, ""},
      // By the code and not by its text: a word in a comment is no question, and by another name it is one.
      {"Formula1<float> way;", "return p.way.at(0.0);  // p.way.given", {}, "\"way\" is a Formula1<float>; the script gives no function for it"},
      {"Formula1<float> way;", "const Formula1<float> f = p.way;\n if (!f.given) return c;\n return f.at(at.position.x) * c;", {}, ""},
      {"Formula1<float> way, more; float x;", "if (p.way.given) return c;\n return p.x > 0.0 ? p.more.at(p.x) : 1.0;", {}, "\"more\" is a Formula1<float>; the script gives no function for it"},
      {"[Color] Formula2<float3> way; Formula1<float> tone;", "return float4(p.way.given ? p.way.at(0.0) : c.rgb, c.a) * p.tone.at(1.0);", {{"tone", "1", "1", "0", "    return x;\n"}}, ""},
  };
  for (const Case& c : cases) {
    const auto got = asks(effect(c.body, c.fields), c.of);
    const std::string all = said(got->compiled->messages);
    if (*c.says) EXPECT_NE(all.find(c.says), all.npos) << c.fields << "\n" << all;
    else EXPECT_EQ(all, "") << c.fields;
  }
}

TEST(Shaderc, AFileIsToldByItsPath) {
  // Two files of one name, and one named as the engine's module is.
  wire::RequestT q = compile("import palladion.shader;\nimport a.shader;\nimport b.shader;\nstruct E : IFrameEffect {\n struct Params { float x; };\n static float4 eval(Params p, FramePoint at, float4 c, uint seed) { return first(c) * second(p.x); }\n};\n", "E");
  q.compile->files[0]->path = "shader.slang";
  for (const auto& [path, text] : {std::pair<std::string, std::string>{"a/shader.slang", "float4 first(float4 c) { return c; }\n"}, {"b/shader.slang", "\n\nfloat second(float x) { return sqrt(-x); }\n"}}) {
    q.compile->files.push_back(std::make_unique<wire::FileT>());
    q.compile->files.back()->path = path, q.compile->files.back()->text = text;
  }
  const auto r = client().ask(q);
  ASSERT_EQ(said(r->compiled->messages), "");
  const std::string s = said(client().ask(check(*r->compiled, {bits(1)}))->checked->messages);
  EXPECT_TRUE(s.starts_with("b/shader.slang:3: returns what is no number")) << s;
}

TEST(Shaderc, AFilterReadsNoFurtherThanItSays) {
  // Part 5.
  const std::string text =
      "import palladion.shader;\nstruct E : IFrameFilter {\n struct Params { float x; };\n static float4 eval(Params p, FramePoint at, FrameIn f, uint seed) {\n"
      "  float4 s = 0.0; const int n = min(int(p.x / at.step), 64);\n  for (int k = -n; k <= n; ++k) s += f.load(int2(k, 0));\n  return s / float(2 * n + 1);\n }\n};\n";
  EXPECT_EQ(checked_says(text, {bits(0.25f)}, 12), "");  // a quarter of a unit of 8 is 11.25 pixels of 360
  const std::string s = checked_says(text, {bits(0.25f)}, 6);
  EXPECT_NE(s.find("reads a pixel 11 away, and its reach there is 6"), s.npos) << s;
}

TEST(Shaderc, ATextureIsMadeInTheFormItsTexelHas) {
  const auto r = client().ask(compile("import palladion.shader;\nstruct T : IDataTexel {\n struct Params { uint n; };\n typealias Texel = uint2;\n static uint2 eval(Params p, uint2 xy, uint2 extent, uint seed) { return xy * p.n; }\n};\n", "T", true));
  ASSERT_EQ(said(r->compiled->messages), "");
  EXPECT_EQ(r->compiled->point, 0);
  EXPECT_EQ(r->compiled->format, 7);
  EXPECT_EQ(r->compiled->kernel, "data_texel");
  EXPECT_NE(compiled_says("import palladion.shader;\nstruct T : IDataTexel {\n struct Params { uint n; };\n typealias Texel = float3;\n static float3 eval(Params p, uint2 xy, uint2 extent, uint seed) { return 0.0; }\n};\n", "T", true).find("Texel is vector<float,3>"), std::string::npos);
}

TEST(Shaderc, TheRunIsTheArithmeticOfTheShader) {
  // Against the same sums here: matrices by row, whole numbers, bits, a texture of one's own making.
  const std::string text = effect(
      "const float3 v = mul(p.m, float3(1.0, 2.0, 3.0));\n const float3 w = mul(float3(1.0, 2.0, 3.0), p.m);\n const int k = (p.n / 3) * 5 - p.n % 3;\n"
      " return float4(v.x + 10.0 * v.y, w.x + 10.0 * w.y, float(k) + float(firstbithigh(uint(p.n))), 1.0);",
      "float3x3 m; int n;");
  const auto r = client().ask(compile(text, "E"));
  ASSERT_EQ(said(r->compiled->messages), "");
  std::vector<std::uint32_t> code(r->compiled->examined.size() / 4);
  std::memcpy(code.data(), r->compiled->examined.data(), code.size() * 4);
  Fault why;
  const auto m = parse(code, why);
  ASSERT_TRUE(m);
  const Given given{18, 18, {}, {}};
  Runner runner(*m, given);
  std::vector<std::uint32_t> push = {0, 0, 16, 16, 16, 16, 0, 0};
  for (int k = 1; k <= 9; ++k) push.push_back(bits(float(k)));
  push.push_back(std::uint32_t(-11));
  push.insert(push.end(), {0, 0, 0, 0});
  const std::vector<RunResource> frame = {{RunTexture{16, 16, 1, [](std::uint32_t, std::uint32_t, std::uint32_t) { return std::array<std::uint32_t, 4>{}; }}, {}}};
  const Outcome o = runner.run(push, {3, 4, 0}, frame, 10000);
  ASSERT_FALSE(o.fault) << o.fault->what;
  ASSERT_TRUE(o.stored);
  EXPECT_EQ(o.at, (std::array<std::uint32_t, 2>{3, 4}));
  const auto value = [&](int k) { return std::bit_cast<float>(o.bits[std::size_t(k)]); };
  EXPECT_EQ(value(0), 14.0f + 10 * 32);         // rows (1 2 3), (4 5 6) by (1 2 3)
  EXPECT_EQ(value(1), 30.0f + 10 * 36);         // columns (1 4 7), (2 5 8)
  EXPECT_EQ(value(2), float(-3 * 5 + 2 + 31));  // towards zero; the sign's bit
}

// ---- Several passes ----

const std::string kPasses = R"(import palladion.shader;
struct Glow : IFramePasses, IPassSize {
    struct Params { [Range(0.0, 2.0)] float radius; float amount; Sampler smooth; };
    static int levels(Params p, float step) { return clamp(int(ceil(log2(max(p.radius / step, 1.0)))), 1, 10); }
    static int passes(Params p, int2 extent, float step) { return 2 * levels(p, step) + 1; }
    static int2 size(Params p, Pass pass, int2 extent) { return max(extent >> min(pass.index + 1, pass.count - 1 - pass.index), 1); }
    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        const float2 h = 0.5 / float2(before.extent);
        const float4 s = 0.25 * (before.sample(p.smooth, at.uv + h) + before.sample(p.smooth, at.uv - h) + before.sample(p.smooth, at.uv + float2(h.x, -h.y)) + before.sample(p.smooth, at.uv - float2(h.x, -h.y)));
        return pass.last ? frame.load(at.pixel) + p.amount * float4(s.rgb, 0.0) : s;
    }
};
struct Grow : IDataPasses {
    struct Params { int steps; float feed; };
    typealias Texel = float2;
    static int passes(Params p, int2 extent) { return p.steps; }
    static float2 eval(Params p, uint2 xy, uint2 extent, Pass pass, Texels<float2> before, uint seed) {
        const int2 q = int2(xy);
        if (pass.first) return float2(1.0, random(seed, 0, int3(q / 8, 0)) > 0.9 ? 1.0 : 0.0);
        const float2 c = before.load(q);
        const float2 l = before.load(q + int2(1, 0)) + before.load(q - int2(1, 0)) + before.load(q + int2(0, 1)) + before.load(q - int2(0, 1)) - 4.0 * c;
        const float r = c.x * c.y * c.y;
        return c + float2(0.2 * l.x - r + p.feed * (1.0 - c.x), 0.1 * l.y + r - (p.feed + 0.06) * c.y);
    }
};
)";
/// A frame shader E of several passes with these bodies.
std::string in_passes(const std::string& passes, const std::string& eval, const std::string& fields = "float x;") {
  return "import palladion.shader;\nstruct E : IFramePasses {\n struct Params { " + fields + " };\n static int passes(Params p, int2 extent, float step) {\n" + passes +
         "\n }\n static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {\n" + eval + "\n }\n};\n";
}
std::unique_ptr<PassRule> rule(const wire::CompiledT& c, std::uint32_t numbers) {
  std::vector<std::uint32_t> code(c.passes.size() / 4);
  std::memcpy(code.data(), c.passes.data(), code.size() * 4);
  Fault why;
  return PassRule::open(code, numbers, {}, why);
}

TEST(ShadercPasses, TheAuthorsRuleSaysHowOftenAndHowLarge) {
  const auto r = client().ask(compile(kPasses, "Glow", false, true));
  ASSERT_EQ(said(r->compiled->messages), "");
  EXPECT_EQ(r->compiled->point, 2);
  EXPECT_EQ(r->compiled->kernel, "frame_passes");
  EXPECT_EQ(r->compiled->codes.size(), 2u);
  const auto glow = rule(*r->compiled, 2);
  ASSERT_TRUE(glow);
  Fault why;
  const std::uint32_t values[] = {bits(0.5f), bits(1.0f)};
  // Half a unit of 8 is 67.5 pixels of 1080 and 135 of 2160: seven halvings and eight.
  const auto full = glow->run(values, 1920, 1080, 8.0f / 1080, why), twice = glow->run(values, 3840, 2160, 8.0f / 2160, why);
  ASSERT_TRUE(full && twice) << why.what;
  EXPECT_TRUE(full->sized);
  EXPECT_EQ(twice->each.size(), 17u);
  ASSERT_EQ(full->each.size(), 15u);
  using E = std::array<std::uint32_t, 2>;
  EXPECT_EQ(full->each[0], (E{960, 540}));
  EXPECT_EQ(full->each[6], (E{15, 8}));
  EXPECT_EQ(full->each[7], (E{15, 8}));
  EXPECT_EQ(full->each[13], (E{960, 540}));
  EXPECT_EQ(full->each[14], (E{1920, 1080}));

  const auto g = client().ask(compile(kPasses, "Grow", true));
  ASSERT_EQ(said(g->compiled->messages), "");
  EXPECT_EQ(g->compiled->kernel, "data_passes.half");
  const auto grow = rule(*g->compiled, 2);
  ASSERT_TRUE(grow);
  for (const std::int32_t n : {1, 2000, 4096}) {
    const std::uint32_t steps[] = {std::uint32_t(n), bits(0.04f)};
    const auto all = grow->run(steps, 512, 256, 0, why);
    ASSERT_TRUE(all) << why.what;
    EXPECT_FALSE(all->sized);
    EXPECT_EQ(all->each, std::vector<E>(std::size_t(n), E{512, 256}));
  }
  for (const std::int32_t n : {-3, 0, 4097}) {
    const std::uint32_t steps[] = {std::uint32_t(n), bits(0.04f)};
    EXPECT_FALSE(grow->run(steps, 512, 256, 0, why));
    EXPECT_EQ(why.what, "asks for " + std::to_string(n) + " passes at 512 x 256; it has 1 to 4096");
  }
  // One that runs once has none.
  EXPECT_TRUE(client().ask(compile(effect("return c;"), "E"))->compiled->passes.empty());
}

TEST(ShadercPasses, APassesRuleMayNotHangOnAFormulaThatIsNotThere) {
  EXPECT_NE(compiled_says(in_passes("return clamp(int(p.way.at(1.0)), 1, 4);", "return before.load(at.pixel);", "Formula1<float> way;")).find("the script gives no function for it"), std::string::npos);
  EXPECT_EQ(compiled_says(in_passes("return p.way.given ? clamp(int(p.way.at(1.0)), 1, 4) : 2;", "return before.load(at.pixel);", "Formula1<float> way;")), "");
}

TEST(ShadercPasses, WhatIsWrongWithThemIsToldAtTheLine) {
  EXPECT_NE(compiled_says(in_passes("while (extent.x > 1) extent.x -= 0; return extent.x;", "return before.load(at.pixel);")).find("look.slang:5: "), std::string::npos);
  const std::string reads = compiled_says(in_passes("return int(p.t.Load(int3(0, 0, 0)).x);", "return before.load(at.pixel);", "Tex2D t;"));
  EXPECT_NE(reads.find("look.slang:5: "), reads.npos) << reads;
  EXPECT_NE(compiled_says("import palladion.shader;\nstruct E : IFrameEffect, IPassSize {\n struct Params { float x; };\n static int2 size(Params p, Pass pass, int2 extent) { return extent; }\n"
                          " static float4 eval(Params p, FramePoint at, float4 c, uint seed) { return c; }\n};\n").find("is an IPassSize, and runs once"), std::string::npos);
  EXPECT_NE(compiled_says(kPasses, "Grow").find("Grow is no IFrameEffect"), std::string::npos);
  EXPECT_NE(compiled_says(kPasses, "Glow", true).find("Glow is no IDataTexel and no IDataPasses"), std::string::npos);
}

TEST(ShadercPasses, EachPassIsRunOnWhatTheOneBeforeItWrote) {
  std::uint32_t runs = 0;
  std::vector<std::uint32_t> later;  // of another moment
  const auto tried = [&](const std::string& text, const char* type, bool texel, std::vector<std::uint32_t> words) {
    const auto r = client().ask(compile(text, type, texel));
    EXPECT_EQ(said(r->compiled->messages), "");
    auto q = check(*r->compiled, std::move(words));
    q.check->passes = r->compiled->passes;
    q.check->operations = r->compiled->operations;
    q.check->frame_height = 8;
    q.check->format = r->compiled->format;
    q.check->width = 64, q.check->height = 36;
    if (!later.empty()) {
      q.check->scene.push_back(std::make_unique<wire::CheckValuesT>(*q.check->scene[0]));
      q.check->scene[1]->words = later;
    }
    const auto c = client().ask(q);
    EXPECT_EQ(c->ended, wire::Ended::Well);
    runs = c->checked->runs;
    EXPECT_LT(c->checked->steps, 20'000'000u);
    return said(c->checked->messages);
  };
  EXPECT_EQ(tried(kPasses, "Glow", false, {bits(0.5f), bits(0.5f)}), "");
  EXPECT_GT(runs, 100u);
  EXPECT_EQ(tried(kPasses, "Grow", true, {2000, bits(0.04f)}), "");
  EXPECT_GT(runs, 50u);  // of its 2000 passes, as many as the steps last for
  // One that reads such a texture.
  const auto grow = client().ask(compile(kPasses, "Grow", true)), laid = client().ask(compile(effect("return p.t.SampleLevel(p.s, at.uv, 0.0);", "Tex2D t; Sampler s;"), "E"));
  auto q = check(*laid->compiled, {});
  auto maker = check(*grow->compiled, {4000, bits(0.04f)});
  maker.check->passes = grow->compiled->passes;
  maker.check->format = grow->compiled->format;
  q.check->scene[0]->textures[0]->maker = std::move(maker.check);
  q.check->scene[0]->textures[0]->maker->width = 448, q.check->scene[0]->textures[0]->maker->height = 252;
  const auto both = client().ask(q);
  EXPECT_EQ(both->ended, wire::Ended::Well);
  EXPECT_EQ(said(both->checked->messages), "");
  // The first pass has the frame before it, the third what the second made of it: 1 - 1 here, and so a division by 0.
  const std::string wrong = tried(in_passes("return 5;", "const float4 b = before.load(at.pixel + int2(pass.index, 0));\nif (pass.index == 0) return float4(1.0, 1.0, 1.0, 1.0);\n"
                                            "if (pass.index == 1) return b - 1.0;\nreturn float4(1.0 / b.x, 0.0, 0.0, 1.0);"), "E", false, {bits(1)});
  EXPECT_NE(wrong.find("look.slang:11: returns an infinite number, from a division by 0 in line 11 (in pass 2 of 5"), wrong.npos) << wrong;
  // Only the last pass gives a colour, whose alpha is 0 to 1.
  EXPECT_EQ(tried(in_passes("return 3;", "if (!pass.last) return float4(float2(at.pixel), -7.0, 9.0);\nreturn float4(before.load(at.pixel).xyz, 1.0);"), "E", false, {bits(1)}), "");
  const std::string dear = tried(in_passes("return 4096;", "float4 s = 0.0;\nfor (int k = 0; k < 14000; ++k) s += before.load(at.pixel + k) * p.x;\nreturn s / 1e9;"), "E", false, {bits(1)});
  EXPECT_NE(dear.find("in its 4096 passes, which no GPU draws in a time worth waiting for"), dear.npos) << dear;
  // One moment is dear and a later one too dear: the refusal is what is said.
  later = {bits(4096)};
  const std::string grows = tried(in_passes("return int(p.x);", "float4 s = 0.0;\nfor (int k = 0; k < 14000; ++k) s += before.load(at.pixel + k) * p.x;\nreturn s / 1e9;"), "E", false, {bits(1500)});
  EXPECT_NE(grows.find("in its 4096 passes, which no GPU draws in a time worth waiting for"), grows.npos) << grows;
  EXPECT_EQ(grows.find("in its 1500 passes"), grows.npos) << grows;
  later.clear();
  // A rule that gives no passes in the small frame it is tried on, and some in every film.
  EXPECT_EQ(tried(in_passes("return int(p.x / step);", "return pass.first ? frame.load(at.pixel) : before.load(at.pixel);"), "E", false, {bits(0.1f)}), "");
  EXPECT_GT(runs, 20u);
}

// ---- Tables ----

Module module_of(const std::vector<std::uint8_t>& b, bool far = false) {
  std::vector<std::uint32_t> w(b.size() / 4);
  std::memcpy(w.data(), b.data(), w.size() * 4);
  Fault why;
  auto m = parse(w, why, far);
  EXPECT_TRUE(m) << why.what;
  return m ? *m : Module{};
}
bool valid(const std::vector<std::uint8_t>& code) {
  const std::string path = ::testing::TempDir() + "pld_table_" + std::to_string(::getpid()) + ".spv";
  std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(code.data()), std::streamsize(code.size()));
  const bool ok = std::system((std::string(PLD_SPIRV_VAL) + " --target-env vulkan1.3 " + path).c_str()) == 0;
  std::remove(path.c_str());
  return ok;
}
/// Whether code keeps an array in memory of the pixel's own.
/// `least`: of as many entries; the engine's own walk through something in space has one of ten.
bool copies(const Module& m, std::uint32_t least = 1) {
  const auto is = [&](const Type& t) { return t.kind == Type::Array && t.count >= least; };
  return std::any_of(m.instructions.begin(), m.instructions.end(), [&](const Instruction& i) {
    if (i.op != 59 || (m.operands(i)[0] != 7 && m.operands(i)[0] != 6)) return false;  // OpVariable, Function or Private
    const Type& t = m.types[m.types[i.type].of];
    return is(t) || (t.kind == Type::Struct && std::any_of(t.members.begin(), t.members.end(), [&](std::uint32_t k) { return is(m.types[k]); }));
  });
}
const std::string kRows = "float3 s = c.rgb;\n for (int i = 0; i < clamp(p.count, 0, 240); ++i) {\n const float4 e = p.rows[i];\n const float d = length(at.position - e.xz);\n s += e.w * exp(-d * d);\n }\n return float4(s, c.a);";

TEST(ShadercTables, ALongTableTakesTheCompilerNoTimeAndAPixelTheRowItReads) {
  double seconds[3] = {};
  const int rows[] = {24, 240, 1000};
  for (int k = 0; k < 3; ++k) {
    std::string body = kRows;
    const std::string n = std::to_string(rows[k]);
    body.replace(body.find("240"), 3, n);
    const std::string text = effect(body, "float x; [Range(0, " + n + ")] int count; float4 rows[" + n + "]; Tex2D t; Sampler s;");
    const auto began = std::chrono::steady_clock::now();
    const auto r = client().ask(compile(text, "E", false, true));
    seconds[k] = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
    ASSERT_TRUE(r->compiled);
    ASSERT_EQ(said(r->compiled->messages), "");
    ASSERT_EQ(r->compiled->codes.size(), 2u);
    EXPECT_FALSE(copies(module_of(r->compiled->codes[0]->code, true)));
    EXPECT_TRUE(valid(r->compiled->codes[0]->code));
    const std::string metal(r->compiled->codes[1]->code.begin(), r->compiled->codes[1]->code.end());
    for (std::size_t at = 0; (at = metal.find("rray", at + 1)) != metal.npos;) {  // all there is of one is where the words lie
      const std::string line = metal.substr(metal.rfind('\n', at) + 1, metal.find('\n', at) - metal.rfind('\n', at) - 1);
      EXPECT_NE(line.find("pldWords"), line.npos) << line;
    }
    // A round of its loop is what a pixel takes: giving it the table is no work.
    EXPECT_LT(r->compiled->operations, std::uint64_t(60 * (rows[k] + 2))) << rows[k];
    std::vector<std::uint32_t> words = {bits(1), std::uint32_t(rows[k])};
    for (int i = 0; i < 4 * rows[k]; ++i) words.push_back(bits(float(i % 7) * 0.1f));
    const auto then = std::chrono::steady_clock::now();
    const auto c = client().ask(check(*r->compiled, words));
    ASSERT_TRUE(c->checked);
    EXPECT_EQ(said(c->checked->messages), "");
    std::printf("%d rows: compiled in %.3f s, tried in %.3f s\n", rows[k], seconds[k], std::chrono::duration<double>(std::chrono::steady_clock::now() - then).count());
  }
  EXPECT_LT(seconds[1], 5.0);
  EXPECT_LT(seconds[2], 10.0);
}

const std::string kAllKinds = effect(
    "const int k = int(p.x);\n const float3 v = mul(p.turns[k], p.threes[k]);\n return float4(v.x + p.ones[k + 10], v.y + float(p.whole[k + 20].y), float(p.bits[k]) + (p.flags[k + 3] ? 100.0 : 0.0) + (p.pairs[k].y ? 1000.0 : 0.0), p.few[k % 3] + p.end);",
    "float x; float3 threes[20]; [Range(-5, 9)] int2 whole[30]; float few[3]; Tex2D t; uint bits[12]; bool flags[9],\n pairless[2]; bool2 pairs[10]; float3x3 turns[11]; Sampler s; float ones[15]; float end;");

TEST(ShadercTables, EveryKindOfEntryIsReadWhereItLies) {
  const auto r = client().ask(compile(kAllKinds, "E", false, true));
  ASSERT_TRUE(r->compiled);
  ASSERT_EQ(said(r->compiled->messages), "");
  ASSERT_EQ(r->compiled->codes.size(), 2u);
  EXPECT_FALSE(copies(module_of(r->compiled->codes[0]->code, true)));
  EXPECT_TRUE(valid(r->compiled->codes[0]->code));
  // What the examined code makes of the engine's words, in the order of the fields.
  const Module m = module_of(r->compiled->examined);
  std::vector<std::uint32_t> words = {bits(4)};
  for (int i = 0; i < 60; ++i) words.push_back(bits(float(i)));                 // threes[4]: 12 13 14
  for (int i = 0; i < 60; ++i) words.push_back(std::uint32_t(i % 15 - 5));      // whole[24].y: 49 % 15 - 5 = -1
  for (int i = 0; i < 3; ++i) words.push_back(bits(0.25f * float(i)));          // few[1]: 0.25
  for (int i = 0; i < 12; ++i) words.push_back(std::uint32_t(i * 3));           // bits[4]: 12
  for (int i = 0; i < 11; ++i) words.push_back(i == 7);                         // flags[7]
  for (int i = 0; i < 20; ++i) words.push_back(i == 9);                         // pairs[4].y
  for (int i = 0; i < 99; ++i) words.push_back(bits(i / 9 == 4 ? float(i % 9 + 1) : -1.0f));  // turns[4]: 1 to 9 by rows
  for (int i = 0; i < 15; ++i) words.push_back(bits(i == 14 ? 0.5f : 0.0f));    // ones[14]
  words.push_back(bits(0.125f));
  words.resize(words.size() + words.size() % 2);
  const std::uint32_t handles = 8 + std::uint32_t(words.size());
  Given given{handles, handles + 8, {}, {}};
  Runner runner(m, given);
  std::vector<std::uint32_t> push = {0, 0, 16, 16, 16, 16, 0, 0};
  push.insert(push.end(), words.begin(), words.end());
  push.insert(push.end(), {0, 0, 1, 0, 0, 0, 0, 0});
  const std::vector<RunResource> frame = {{RunTexture{16, 16, 1, [](std::uint32_t, std::uint32_t, std::uint32_t) { return std::array<std::uint32_t, 4>{}; }}, {}}};
  const Outcome o = runner.run(push, {3, 4, 0}, frame, 100000);
  ASSERT_FALSE(o.fault) << o.fault->what;
  ASSERT_TRUE(o.stored);
  const auto value = [&](int k) { return std::bit_cast<float>(o.bits[std::size_t(k)]); };
  EXPECT_EQ(value(0), 12.0f + 2 * 13 + 3 * 14 + 0.5f);
  EXPECT_EQ(value(1), 4.0f * 12 + 5 * 13 + 6 * 14 - 1);
  EXPECT_EQ(value(2), 12.0f + 100 + 1000);
  EXPECT_EQ(value(3), 0.375f);
}

TEST(ShadercTables, AMatrixIsGivenByItsRowsWhateverItsNumbers) {
  // Every entry says which it is. One that said another would give a root of -1.
  for (const auto& [type, rows, columns] : {std::tuple{"int", 2, 3}, {"uint", 3, 2}, {"int", 4, 4}, {"float", 2, 3}}) {
    const std::string r = std::to_string(rows), c = std::to_string(columns), of = type + r + "x" + c;
    std::vector<std::uint32_t> words;
    for (int i = 0; i < 9 * rows * columns; ++i) words.push_back(type == std::string("float") ? bits(float(i)) : std::uint32_t(i));
    EXPECT_EQ(checked_says(effect("const int k = at.pixel.x % 9;\n bool good = true;\n for (int a = 0; a < " + r + "; ++a) for (int b = 0; b < " + c + "; ++b) good = good && int(p.m[k][a][b]) == (k * " + r + " + a) * " + c +
                                      " + b;\n return c * sqrt(good ? 1.0 : -1.0);",
                                  of + " m[9];"),
                           words),
              "") << of;
  }
}

TEST(ShadercTables, WhatIsWrongWithOneIsToldAsOfAnyArray) {
  const std::string fields = "float x; float4 rows[100]; [Range(0, 9)] int kinds[50];";
  std::vector<std::uint32_t> words(1 + 400 + 50, bits(0.5f));
  std::fill(words.end() - 50, words.end(), 7u);
  // Outside, and a number that is none from what lies in it: at the author's line.
  words[0] = bits(100);
  EXPECT_NE(checked_says(effect("const int k = int(p.x);\n return c + p.rows[k];", fields), words).find("look.slang:6: reads or writes element 100 of an array of 100"), std::string::npos);
  EXPECT_NE(checked_says(effect("const float3 e = p.rows[at.pixel.x % 100].xyz;\n return c + float4(log(e - 1.0), 0.0);", fields), words).find("look.slang:6: returns what is no number (NaN), from the logarithm of a negative number"), std::string::npos);
  EXPECT_EQ(checked_says(effect("return float4((c + p.rows[at.pixel.x % 100]).rgb * float(p.kinds[at.pixel.y % 50]), 1.0);", fields), words), "");
  // A limit out of a table that has a range is one, and of one that has none is not.
  EXPECT_EQ(compiled_says(effect("float4 r = c; for (int i = 0; i < p.kinds[at.pixel.x % 50]; ++i) r *= 0.9; return r;", fields)), "");
  EXPECT_NE(compiled_says(effect("float4 r = c; for (int i = 0; i < p.n[at.pixel.x % 50]; ++i) r *= 0.9; return r;", "int n[50];")).find("goes round a loop"), std::string::npos);
}

TEST(ShadercTables, WhateverIsDoneWithATableCompiles) {
  // Handed on whole, copied, written to in the shader's own copy, taken by a method of Params, or in a file of another form:
  // where it cannot be read in place it is copied, and an author sees nothing of that.
  const std::string fields = "float x; float4 rows[100]; int n;";
  const std::string sum = "float4 sum(float4 of[100], int n) { float4 s = 0.0; for (int i = 0; i < clamp(n, 0, 100); ++i) s += of[i]; return s; }\n";
  const std::string helper = "struct Q { float4 a[100]; };\n";
  const std::pair<std::string, bool> all[] = {
      {effect("return c + sum(p.rows, p.n);", fields, sum), true},
      {effect("float4 own[100] = p.rows; own[1] = c; return own[at.pixel.x % 100];", fields), true},
      {effect("p.rows[1] = c; return p.rows[at.pixel.x % 100];", fields), true},
      {effect("Q q; q.a = p.rows; return q.a[at.pixel.x % 100];", fields, helper), true},
      {effect("return c + p.rows[at.pixel.x % 100] * float(p.rows.getCount());", fields), false},
      {effect("return p.rows[uint(at.pixel.x) % 100u];", "float x; float4[100] rows;"), false},
      {effect("return p.row(at.pixel.x % 100) + c * p.y;", "float x, y;\n /* a; b */ float4 rows[100], more[N]; // c;\n float4 row(int i) { return rows[i] + more[i % N]; }", "static const int N = 50;\n"), false},
      {effect("return p.rows[at.pixel.x % 100];", "vector<float, 4> rows[(10 + 0) * 10];"), false},
      {"/* import palladion.shader; */ import \"palladion/shader.slang\"; public struct E : IFrameEffect {\n public struct Params { public float4 rows[100]; }\n public static float4 eval(Params p, FramePoint at, float4 c, uint seed) { return p.rows[at.pixel.x % 100]; }\n};\n", false},
  };
  for (const auto& [text, copied] : all) {
    const auto r = client().ask(compile(text, "E", false, true));
    ASSERT_TRUE(r->compiled) << text;
    EXPECT_EQ(said(r->compiled->messages), "") << text;
    ASSERT_EQ(r->compiled->codes.size(), 2u) << text;
    EXPECT_EQ(copies(module_of(r->compiled->codes[0]->code, true)), copied) << text;
    EXPECT_TRUE(valid(r->compiled->codes[0]->code)) << text;
  }
}

TEST(ShadercTables, WhatIsReadInPlaceIsWhatTheArrayWouldGive) {
  const std::string fields = "float x; float4 rows[100]; int n;", at = "p.rows[at.pixel.x % 100]";
  // Of two functions of one name the one that takes the array is still the one that does.
  const std::string picks = "float4 pick<T>(T v) { return 0.0; }\nfloat4 pick<let N : int>(float4 v[N]) { return v[N - 1]; }\n";
  // A method, whose body no `;` follows; and comments of any length wherever there may be one.
  const std::string method = "float x; float4 row(int i) { return rows[i]; } float4 rows[100]; float3 low() { return x; }\n [Range(0, 9)] int kinds[50]; int n;";
  const std::string long_one = "/* " + std::string(200000, 'a') + " */";
  std::string blanks = fields;
  for (const char* before : {"float4", "rows", "[100]", "; int n", "int n"}) blanks.insert(blanks.find(before), long_one);
  const std::pair<std::string, bool> all[] = {
      {effect("return c + pick(p.rows);", fields, picks), true},
      {effect("float rows = p.x; return rows * " + at + ";", fields), false},                    // another thing of that name
      {effect("return c + pick(p.rows) + p.more[at.pixel.x % 60];", fields + " float4 more[60];", picks), true},
      {effect("return c + p.row(at.pixel.x % 100) * float(p.kinds[at.pixel.y % 50]) + float4(p.low(), 0.0);", method), false},
      {effect("return c + " + at + " / float(p.rows . getCount());", fields), false},
      {effect("return c + " + at + " * own.x;", fields, "struct Table { float x; };\nstatic const Table own = { 1.0 };\n"), false},
      {effect("return c + " + at + ";", blanks, long_one), false},
  };
  for (const auto& [text, copied] : all) {
    const auto r = client().ask(compile(text, "E", false, true));
    ASSERT_TRUE(r->compiled) << text.substr(0, 2000);
    EXPECT_EQ(said(r->compiled->messages), "") << text.substr(0, 2000);
    ASSERT_EQ(r->compiled->codes.size(), 2u);
    const Module m = module_of(r->compiled->codes[0]->code, true);
    EXPECT_EQ(copies(m), copied) << text.substr(0, 2000);
    EXPECT_TRUE(valid(r->compiled->codes[0]->code));
  }
  // The first is told of the array's last entry.
  std::vector<std::uint32_t> words(402, bits(0.5f));
  std::fill(words.begin() + 1 + 4 * 99, words.begin() + 401, bits(-1.0f));
  EXPECT_NE(checked_says(effect("return c + sqrt(pick(p.rows));", fields, picks), words).find("NaN"), std::string::npos);
}

TEST(ShadercTables, TheRuleOfThePassesAndASurfaceHaveThemToo) {
  const std::string fields = "float x; int counts[300];";
  const auto r = client().ask(compile(in_passes("return clamp(p.counts[250], 1, 9);", "return before.load(at.pixel) * float(p.counts[at.pixel.x % 300]);", fields), "E", false, true));
  ASSERT_EQ(said(r->compiled->messages), "");
  EXPECT_FALSE(copies(module_of(r->compiled->codes[0]->code, true)));
  const auto passes = rule(*r->compiled, 301);
  ASSERT_TRUE(passes);
  std::vector<std::uint32_t> words(301);
  words[251] = 6;
  Fault why;
  const auto all = passes->run(words, 640, 360, 0.01f, why);
  ASSERT_TRUE(all) << why.what;
  EXPECT_EQ(all->each.size(), 6u);
}

// ---- A surface's material ----

std::string material(const std::string& body, const std::string& fields = "float x;", const std::string& reads = "0", const std::string& outside = "") {
  return "import palladion.shader;\n" + outside + "struct E : ISurfaceMaterial {\n    struct Params { " + fields + " };\n    static const uint reads = " + reads + ";\n    static Material eval(Params p, MaterialPoint at) {\n" +
         body + "\n    }\n};\n";
}
std::unique_ptr<wire::ReplyT> surface(const std::string& text, bool metal = false) {
  auto q = compile(text, "E", false, metal);
  q.compile->material = true;
  return client().ask(q);
}
std::string surface_says(const std::string& text, std::vector<std::uint32_t> words = {bits(1)}) {
  const auto r = surface(text);
  if (!r->compiled || r->compiled->codes.empty()) return "does not compile: " + (r->compiled ? said(r->compiled->messages) : "");
  auto q = check(*r->compiled, std::move(words));
  q.check->reads = r->compiled->reads, q.check->lamps = r->compiled->lamps;
  q.check->examined_place = r->compiled->examined_place;
  const auto c = client().ask(q);
  EXPECT_EQ(c->ended, wire::Ended::Well);
  EXPECT_GE(c->checked ? c->checked->runs : 0, 1u);
  return c->checked ? said(c->checked->messages) : "no answer";
}

TEST(Shaderc, AMaterialCompilesForBothTargets) {
  // More textures than a pushed block has room for, a normal map, and a function of its own that takes the point.
  std::string fields = "float x; [Color] float3 ink; Sampler s;", sum;
  for (int k = 0; k < 20; ++k) fields += " Tex2D t" + std::to_string(k) + ";", sum += " + p.t" + std::to_string(k) + ".SampleGrad(p.s, at.uv, at.uvX, at.uvY)";
  const auto r = surface(material("        if (at.front && worn(at) > 0.5) return metalRough(p.ink, 1.0, 0.2);\n        return metalRough((at.sample(p.t0, p.s)" + sum +
                                      ").rgb / 21.0, 0.0, p.x).withNormal(at.tangentNormal(at.sample(p.t1, p.s).xyz * 2.0 - 1.0)).emitting(at.own);",
                                  fields, "kReadsUv | kReadsUv2", "float worn(MaterialPoint at) { for (int k = 0; k < 4; ++k) if (at.uv2.x * k > 2.0) return 0.0; return at.own.x; }\n"),
                         true);
  ASSERT_TRUE(r->compiled);
  const wire::CompiledT& c = *r->compiled;
  ASSERT_EQ(said(c.messages), "");
  EXPECT_EQ(c.point, 3);
  EXPECT_EQ(c.reads, 3u | 1u << 28);  // and it draws by its place
  EXPECT_EQ(c.kernel, surface_kernel());
  ASSERT_EQ(c.codes.size(), 4u);  // for both targets the kernel of all places, and after it the one for first answers
  EXPECT_EQ(c.codes[0]->kernel, "");
  EXPECT_EQ(c.codes[2]->kernel, std::string(surface_kernel()) + kFirst);
  EXPECT_LT(c.codes[2]->code.size(), c.codes[0]->code.size());
  EXPECT_GT(c.operations, 100u);
  EXPECT_GE(c.texture_reads, 21u);
  const std::string path = ::testing::TempDir() + "pld_material_" + std::to_string(::getpid()) + ".spv";
  std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(c.codes[0]->code.data()), std::streamsize(c.codes[0]->code.size()));
  EXPECT_EQ(std::system((std::string(PLD_SPIRV_VAL) + " --target-env vulkan1.3 " + path).c_str()), 0);
  std::remove(path.c_str());
  std::vector<std::uint32_t> words(c.codes[0]->code.size() / 4);
  std::memcpy(words.data(), c.codes[0]->code.data(), words.size() * 4);
  Fault why;
  const auto m = parse(words, why, true);
  ASSERT_TRUE(m) << why.what;
  EXPECT_EQ(m->group, (std::array<std::uint32_t, 3>{64, 1, 1}));
  // One dispatch shades surfaces of many textures.
  std::set<std::uint32_t> marked;
  for (const Instruction& i : m->instructions)
    if (i.op == 71 && m->operands(i)[1] == 5300) marked.insert(m->operands(i)[0]);
  std::size_t reads = 0;
  for (const Instruction& i : m->instructions)
    if (i.op == 88) {
      ++reads;
      EXPECT_EQ(marked.count(m->operands(i)[0]), 1u);
    }
  EXPECT_GE(reads, 21u);
  const std::string metal(c.codes[1]->code.begin(), c.codes[1]->code.end());
  EXPECT_NE(metal.find("csPackage"), metal.npos);
}

TEST(Shaderc, AMaterialThatLooksAtItsOwnWaysIsToldThem) {
  const auto of = [](const std::string& body) { return surface(material("return metalRough(" + body + ", 0.0, p.x);", "float x;", "0u", "float wide(MaterialPoint at) { return length(at.ownX); }\n"), true); };
  const auto looks = of("resolved(0.1, wide(at))"), names = of("p.x");
  ASSERT_EQ(said(looks->compiled->messages) + said(names->compiled->messages), "");
  EXPECT_EQ(looks->compiled->reads & ~(1u << 28), 64u);  // without kDrawsByPlace
  EXPECT_EQ(names->compiled->reads, 0u);  // the text has it, and the code does not run it
  EXPECT_EQ(names->compiled->codes.size(), 4u);  // for all places and for the first answers alone, each for both backends
  // What is shipped is then what a text without the name gives.
  const auto plain = surface(material("return metalRough(p.x, 0.0, p.x);", "float x;", "0u", "float wide(MaterialPoint at) { return length(at.positionX); }\n"), true);
  EXPECT_EQ(names->compiled->codes[0]->code, plain->compiled->codes[0]->code);
}

TEST(Shaderc, AMaterialIsHeldToWhatItSaysItReads) {
  const auto why = [](const std::string& text) { return said(surface(text)->compiled->messages); };
  EXPECT_EQ(why(material("return metalRough(at.uv.xyx, 0.0, p.x);")), "look.slang:2: reads the point's uv, and its `reads` is without kReadsUv: it would be 0\n");
  EXPECT_EQ(why(material("return metalRough(0.5, 0.0, p.x).withNormal(at.tangentNormal(float3(0.1, 0.0, 0.9)));")), "look.slang:2: reads the point's tangent, and its `reads` is without kReadsUv: it would be 0\n");
  EXPECT_EQ(why(material("return metalRough(at.uv2.xyx, 0.0, p.x);", "float x;", "kReadsUv")), "look.slang:2: reads the point's uv2, and its `reads` is without kReadsUv2: it would be 0\n");
  EXPECT_EQ(why(material("return metalRough(0.5, 0.0, p.x);", "float x;", "64u")), "look.slang:2: has a `reads` of 64; it is made of kReadsUv, kReadsUv2, kReadsColor, kReadsValue and kAskedOnce, or 0\n");
  EXPECT_EQ(why(effect("return c;")), "look.slang:2: E is no ISurfaceMaterial and no IPaintedSurface, one of which a surface wears\n");
  EXPECT_EQ(compiled_says(material("return metalRough(0.5, 0.0, p.x);")), "look.slang:2: E is no IFrameEffect, IFrameFilter or IFramePasses, one of which an effect is\n");
}

TEST(Shaderc, AWrongUseOfAnEnginesTypeIsToldAtItsLineAndWithWhatTheTypeHas) {
  const auto why = [](const std::string& body) { return said(surface(material("        " + body, "float x; Tex2D t; Sampler s;", "kReadsUv"))->compiled->messages); };
  const std::string end = " return metalRough(1.0, 0.0, 0.5);", normal = "at.tangentNormal(float3(0.0, 0.0, 1.0))";
  const std::string spread = "; a SpreadNormal has float3 direction, float spread\n", look = "; a Material has emitting(), withNormal(), occluded(), withOpacity(), lightOnly()\n";
  // What fits no function. The compiler has one code for that and for an import that failed, whose rows say nothing.
  EXPECT_EQ(why("const float3 n = normalize(" + normal + ");" + end), "look.slang:6: no overload for 'normalize' applicable to arguments of type (SpreadNormal)" + spread);
  EXPECT_EQ(why("const float3 n = 2.0 * " + normal + ";" + end), "look.slang:6: no overload for '*' applicable to arguments of type (float, SpreadNormal)" + spread);
  EXPECT_EQ(why("return metalRough(at.base, 0.0, 0.5) + float3(1.0);"), "look.slang:6: no overload for '+' applicable to arguments of type (Material, float3)" + look);
  EXPECT_EQ(why("return metalRough(at.base, 0.5);"), "look.slang:6: not enough arguments to call (got 2, expected 3); it is `Material metalRough(float3 base, float metal, float roughness)`\n");
  EXPECT_EQ(why("return metalRough(at.base, 0.0, 0.5).withNormal(at.normal, at.uv, 3.0);"),
            "look.slang:6: no overload for 'withNormal' applicable to arguments of type (float3, float2, float); it is `Material withNormal(SpreadNormal n)` or `Material withNormal(float3 direction, float spread = 0.0)`\n");
  EXPECT_EQ(why("const float3 a = clamp(at.base);" + end), "look.slang:6: not enough arguments to call (got 1, expected 3); it is `clamp<float, 3>(float3, float3, float3) -> float3`\n");
  EXPECT_EQ(why("const float3 a = lerp(at.base, float2(1.0), 0.5);" + end), "look.slang:6: no overload for 'lerp' applicable to arguments of type (float3, float2, float)\n");
  EXPECT_EQ(why("const float3x3 m = 1.0; const float3 a = m * at.normal;" + end), "look.slang:6: no overload for '*' applicable to arguments of type (float3x3, float3); a product with a matrix is mul(a, b)\n");
  // One type where another is wanted, and what a type has not or keeps.
  EXPECT_EQ(why("const float3 n = " + normal + ";" + end), "look.slang:6: expected an expression of type 'float3', got 'SpreadNormal'" + spread);
  EXPECT_EQ(why("return at.base;"), "look.slang:6: expected an expression of type 'Material', got 'float3'; a Material is made by metalRough(float3 base, float metal, float roughness)\n");
  EXPECT_EQ(why("return metalRough(at.sample(p.s, p.t).xyz, 0.0, 0.5);"), "look.slang:6: expected an expression of type 'Tex2D', got 'Sampler'\nlook.slang:6: expected an expression of type 'Sampler', got 'Tex2D'\n");
  EXPECT_EQ(why("return metalRough(at.base, 0.0, 0.5).withGlow(1.0);"), "look.slang:6: 'withGlow' is not a member of 'Material'" + look);
  const std::string has = why("return metalRough(at.colour, 0.0, 0.5);");
  EXPECT_TRUE(has.starts_with("look.slang:6: 'colour' is not a member of 'MaterialPoint'; a MaterialPoint has float3 position, positionX, positionY, ")) << has;
  EXPECT_NE(has.find("float4 color, colorX, colorY"), has.npos);
  EXPECT_EQ(has.find("tangent,"), has.npos) << "what is there for the engine";
  EXPECT_EQ(why("Material m = metalRough(at.base, 0.0, 0.5); m.roughness = 0.2; return m;"), "look.slang:6: 'roughness' is not accessible from the current context" + look);
  EXPECT_NE(why("return metalRough(p.t.Sample(p.s, at.uv).xyz, 0.0, 0.5);").find("look.slang:6: takes a derivative"), std::string::npos);
  // Of what the compiler gives no place, the nearest that is known.
  EXPECT_EQ(why("float a[3] = {1.0, 2.0, p.x}; return metalRough(a[5], 0.0, 0.5);"),
            "look.slang:2: array index '5' is out of bounds for array of size '3'; the compiler names no line of the shader's own for it, so this is the line of its type\n");
  // An imported file's own fault is told there.
  EXPECT_NE(compiled_says("import palladion.shader;\nimport noise.cells;\nstatic const float kOne = cell(1.0, 2.0);\n" + effect("return c;")).find("look.slang:3: too many arguments to call (got 2, expected 1); it is `float cell(float2 p)`"), std::string::npos);
}

TEST(Shaderc, WhetherAMaterialDrawsByItsPlaceIsFoundInItsCode) {
  const auto draws = [](const std::string& text) {
    const auto r = surface(text);
    EXPECT_EQ(said(r->compiled->messages), "") << text;
    return (r->compiled->reads >> 28 & 1u) != 0u;
  };
  // What fades by itself draws no line, however its place is moved and scaled.
  EXPECT_FALSE(draws(material("return metalRough(at.noise(p.x), 0.0, 0.5).withNormal(at.uneven(4.0 * p.x, 0.01));")));
  EXPECT_FALSE(draws(material("const float3 q = p.x * at.own + 3.0;\n        return metalRough(noise(7u, q, p.x * max(length(at.ownX), length(at.ownY)), 5), 0.0, 0.5);")));
  EXPECT_FALSE(draws(material("return metalRough(at.sample(p.t, p.s).rgb, 0.0, p.x);", "float x; Tex2D t; Sampler s;", "kReadsUv")));
  EXPECT_FALSE(draws(material("return metalRough(p.t.SampleGrad(p.s, 3.0 * at.uv, 3.0 * at.uvX, 3.0 * at.uvY).rgb, 0.0, p.x);", "float x; Tex2D t; Sampler s;", "kReadsUv")));
  EXPECT_FALSE(draws(material("return metalRough(step(0.5, dot(at.normal, at.toEye)), 0.0, p.x);")));
  EXPECT_TRUE(draws(material("return metalRough(frac(at.own.x) < p.x ? 1.0 : 0.0, 0.0, 0.5);")));
  EXPECT_TRUE(draws(material("return metalRough(step(p.x, at.value), 0.0, 0.5);", "float x;", "kReadsValue")));
  EXPECT_TRUE(draws(material("return metalRough(ringed(at.own.xy) * p.x, 0.0, 0.5);", "float x;", "0", "float ringed(float2 at) { return frac(length(at)) < 0.1 ? 1.0 : 0.0; }\n")));
  EXPECT_TRUE(draws(material("return metalRough(p.t.SampleLevel(p.s, at.uv, 0.0).rgb, 0.0, p.x);", "float x; Tex2D t; Sampler s;", "kReadsUv")));
}

TEST(Shaderc, AMaterialIsTriedOnPointsOfASurface) {
  EXPECT_EQ(surface_says(material("return metalRough(resolved(0.1, length(at.positionX)), 0.0, p.x).emitting(abs(at.position));")), "");
  EXPECT_EQ(surface_says(material("return metalRough(at.sample(p.t, p.s).rgb, 0.0, p.x).withNormal(at.tangentNormal(at.sample(p.t, p.s).xyz * 2.0 - 1.0, 2.0));", "float x; Tex2D t; Sampler s;", "kReadsUv")), "");
  // What is wrong on some points of some surfaces alone, at its line.
  const std::string root = surface_says(material("        const float r = sqrt(at.own.x);\n        return metalRough(r, 0.0, p.x);"));
  EXPECT_NE(root.find("NaN"), root.npos) << root;
  EXPECT_TRUE(root.starts_with("look.slang:6: ") || root.starts_with("look.slang:7: ")) << root;
  EXPECT_NE(root.find("of a surface's own space"), root.npos) << root;
  const std::string ranged = surface_says(material("return metalRough(0.5, 0.0, sqrt(1.9 - p.x));", "[Range(0.0, 2.0)] float x;"));
  EXPECT_NE(ranged.find("with x = 2"), ranged.npos) << ranged;
}

std::string painted(const std::string& body, const std::string& lamps = "1", const std::string& fields = "float x;", const std::string& reads = "0") {
  return "import palladion.shader;\nstruct E : IPaintedSurface {\n    struct Params { " + fields + " };\n    static const uint reads = " + reads + ";\n    static const uint lamps = " + lamps +
         ";\n    static Answer eval(Params p, MaterialPoint at, Arriving light) {\n" + body + "\n    }\n};\n";
}

TEST(Shaderc, APaintedSurfaceIsToldWhatArrives) {
  constexpr std::uint32_t kUv = 1, kTogether = 1u << 16, kOpen = 1u << 17, kRest = 1u << 19, kBase = 1u << 25;
  const auto r = surface(painted("        const Amount s = 0.2 + 0.8 * light.lamps[0].lit - 0.3 * (1.0 - light.open);\n"
                                 "        return shown(tones(s, 0.1, p.ink, at.base, 0.8, 1.2, float4(0.1, 0.4, 0.6, 0.9), p.x) + at.uv.x * light.rest);", "1", "float x; [Color] float3 ink;", "kReadsUv"), true);
  ASSERT_TRUE(r->compiled);
  const wire::CompiledT& c = *r->compiled;
  ASSERT_EQ(said(c.messages), "");
  EXPECT_EQ(c.point, 4);
  EXPECT_EQ(c.lamps, 1);
  EXPECT_EQ(c.reads, kUv | kOpen | kRest | kBase | 1u << 28);  // and what of the light it looks at, by itself, and whether at its surface's colour
  EXPECT_EQ(c.kernel, painted_kernel());
  EXPECT_EQ(c.codes.size(), 4u);
  EXPECT_EQ(surface(painted("return shown(1.0);", "0", "float x;", "kAskedOnce"))->compiled->codes.size(), 1u) << "asked once, it has the first alone";
  EXPECT_EQ(surface(painted("return asLight(light.together.value);", "0"))->compiled->reads, kTogether | (1u << 29));
  EXPECT_EQ(surface(painted("return shown(step(light.shine, 1.0, 0.1));", "0"))->compiled->reads, 1u << 22);
  const auto why = [](const std::string& text) { return said(surface(text)->compiled->messages); };
  EXPECT_EQ(why(painted("return shown(light.lamps[1].arrives.value);")), "look.slang:2: reads more of light.lamps than its `lamps`, which is 1: the others would be dark\n");
  EXPECT_EQ(why(painted("return shown(1.0);", "5")), "look.slang:2: has `lamps` of 5; a surface names 0 to 4, and the light of the others is in light.together and light.rest\n");
  EXPECT_EQ(why(painted("return shown(at.uv.xyx);")), "look.slang:2: reads the point's uv, and its `reads` is without kReadsUv: it would be 0\n");
}

TEST(Shaderc, OnlyAnAffineAnswerCanUseUnfittedShares) {
  const auto raw = [](const std::string& body) {
    const auto r = surface(painted(body, "3"));
    EXPECT_EQ(said(r->compiled->messages), "") << body;
    return (r->compiled->reads & (1u << 29)) != 0;
  };
  EXPECT_TRUE(raw(R"(
        float3 sum = light.around + light.rest;
        [ForceUnroll] for (int i = 0; i < 3; ++i) {
            const ArrivingLamp l = light.lamps[i];
            sum += l.light * l.arrives.value * saturate(dot(at.normal, l.toLamp)) * p.x;
        }
        return asLight(sum * p.x + light.open.value * at.base);)"));
  EXPECT_FALSE(raw("return shown(step(0.4, light.lamps[0].arrives.value));"));
  EXPECT_FALSE(raw("return shown(step(0.4, at.own.x) * light.lamps[0].arrives.value);"));
  EXPECT_FALSE(raw("return shown(floor(2.0 * frac(at.own.x)) * light.lamps[0].arrives.value);"));
  EXPECT_FALSE(raw("return shown(float(int(at.position.y) & 1) * light.lamps[0].arrives.value);"));
  const auto filtered = surface(painted(R"(
        MaterialPoint w = at;
        w.uv = 1.0 - abs(1.0 - 2.0 * frac(at.position.xy));
        w.uvX = at.positionX.xy;
        w.uvY = at.positionY.xy;
        return asLight(w.sample(p.t, p.s).rgb * light.lamps[0].arrives.value);)", "1", "Tex2D t; Sampler s;"));
  ASSERT_EQ(said(filtered->compiled->messages), "");
  EXPECT_NE(filtered->compiled->reads & (1u << 29), 0u);
  EXPECT_FALSE(raw("return shown(at.own.x > 0.4 ? light.open.value : 0.0);"));
  EXPECT_FALSE(raw("return shown(step(light.open, 0.4, 0.01));"));
  EXPECT_FALSE(raw("return shown(light.lamps[0].arrives.value * light.lamps[1].arrives.value);"));
  EXPECT_FALSE(raw("return shown(p.x / (1.0 + light.open.value));"));
  EXPECT_FALSE(raw("return shown(light.lamps[0].arrives.slope.x);"));
  EXPECT_FALSE(raw("return shown(light.lamps[0].arrives.value > 0.5 ? p.x : 0.0);"));
  EXPECT_FALSE(raw("return shown(saturate(light.together.value));"));
}

TEST(Shaderc, APlanetsNormalIsNoFault) {  // a surface has a point at its middle as good as never
  EXPECT_EQ(surface_says(painted("return shown(0.5 + 0.5 * normalize(at.position) * normalize(at.own));", "0")), "");
}

TEST(Shaderc, TheBuildFindsWhichMaterialsLetLightThrough) {
  constexpr std::uint32_t kLets = 1u << 24;
  const auto of = [](const std::string& text) {
    const auto r = surface(text);
    EXPECT_EQ(said(r->compiled->messages), "") << text;
    return r->compiled->reads & kLets;
  };
  EXPECT_EQ(of(painted("return shown(p.x);", "0")), 0u);
  EXPECT_EQ(of(painted("Answer a = shown(p.x); if (at.front) a = asLight(light.together.value); return a;", "0")), 0u);
  EXPECT_EQ(of(painted("Answer a = shown(0.0); for (uint k = 0u; k < 4u; ++k) if (at.own.x > float(k)) a = shown(p.x); return a;", "0")), 0u);
  EXPECT_EQ(of(painted("return shown(p.x).withOpacity(p.x);", "0")), kLets);
  EXPECT_EQ(of(painted("Answer a = shown(p.x); if (at.front) a = a.withOpacity(0.5); return a;", "0")), kLets);
}

TEST(Shaderc, APaintedSurfaceIsTriedInEveryLight) {
  EXPECT_EQ(surface_says(painted("return shown(light.lamps[0].lit.held(0.0, 1.0).power(p.x).value * at.base);")), "");
  // What only a dark place, or a place turned from the lamp, brings out.
  const std::string dark = surface_says(painted("return shown(light.rest / max(light.rest.x, max(light.rest.y, light.rest.z)));", "0"));
  EXPECT_NE(dark.find("division of 0 by 0"), dark.npos) << dark;
  const std::string behind = surface_says(painted("return shown(sqrt(light.lamps[0].facing.value));"));
  EXPECT_NE(behind.find("NaN"), behind.npos) << behind;
}

std::string strokes(const std::string& place, const std::string& reads = "0", const std::string& type = "ILitAtPlace") {
  return "import palladion.shader;\nstruct E : " + type + " {\n    struct Params { float x; };\n    static const uint reads = " + reads + ", lamps = 1;\n    static LightPlace place(Params p, PlacePoint at) {\n" + place +
         "\n    }\n    static Answer eval(Params p, MaterialPoint at, Arriving light) { return shown(light.lamps[0].lit.value); }\n};\n";
}

TEST(Shaderc, APaintedSurfaceMaySayWhereItsLightIsAsked) {
  const std::string middle = "        return { (floor(at.own / p.x) + 0.5) * p.x, at.normal, 0.05 };";
  const auto r = surface(strokes(middle), true);
  ASSERT_TRUE(r->compiled);
  const wire::CompiledT& c = *r->compiled;
  ASSERT_EQ(said(c.messages), "");
  EXPECT_EQ(c.point, 4);
  ASSERT_EQ(c.places.size(), 2u);
  EXPECT_FALSE(c.places[0]->metal);
  EXPECT_TRUE(c.places[1]->metal);
  EXPECT_FALSE(c.examined_place.empty());
  const std::string path = ::testing::TempDir() + "pld_place_" + std::to_string(::getpid()) + ".spv";
  std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(c.places[0]->code.data()), std::streamsize(c.places[0]->code.size()));
  EXPECT_EQ(std::system((std::string(PLD_SPIRV_VAL) + " --target-env vulkan1.3 " + path).c_str()), 0);
  std::remove(path.c_str());
  EXPECT_TRUE(surface(strokes(middle, "0", "IPaintedSurface"))->compiled->places.empty());  // one that only has such a function
  EXPECT_EQ(said(surface(strokes("        return { at.uv.xyx, at.normal, 0.0 };"))->compiled->messages), "look.slang:2: reads the point's uv in `place`, and its `reads` is without kReadsUv: it would be 0\n");
  EXPECT_NE(said(surface(strokes("        return { at.position, at.normal, 0.0 };"))->compiled->messages).find("look.slang:6: "), std::string::npos);
}

TEST(Shaderc, WhereLightIsAskedIsTriedToo) {
  const auto says = [](const std::string& place, const std::string& reads = "0") { return surface_says(strokes("        " + place, reads)); };
  EXPECT_EQ(says("return { (floor(at.own / p.x) + 0.5) * p.x, at.normal, 0.05 };"), "");
  EXPECT_EQ(says("return { at.own, normalize(at.normal + 0.2 * float3(at.uv, at.value)), 0.0 };", "kReadsUv | kReadsValue"), "");
  const std::string root = says("return { sqrt(at.own), at.normal, 0.0 };");
  EXPECT_TRUE(root.starts_with("look.slang:6: ")) << root;
  EXPECT_NE(root.find("NaN"), root.npos) << root;
  EXPECT_NE(says("return { at.own, at.normal - at.normal, 0.0 };").find("look.slang:3: says in `place` a normal without a length"), std::string::npos);
  EXPECT_NE(says("return { at.own, at.normal, -0.1 };").find("look.slang:3: says in `place` a `clear` of -0.1; it is a length, 0 or more"), std::string::npos);
}

// ---- Something in space ----

std::string in_space(const std::string& body, const std::string& fields = "float x;") {
  return "import palladion.space;\nstruct E : IAlongRay {\n    struct Params { " + fields + " };\n    static Along eval(Params p, Ray ray, uint seed) {\n" + body + "\n    }\n};\n";
}
std::unique_ptr<wire::ReplyT> space(const std::string& text, bool metal = false) {
  auto q = compile(text, "E", false, metal);
  q.compile->space = true;
  return client().ask(q);
}
std::string space_says(const std::string& text, std::vector<std::uint32_t> words = {bits(1)}, bool boxed = true) {
  const auto r = space(text);
  if (!r->compiled || r->compiled->codes.empty()) return "does not compile: " + (r->compiled ? said(r->compiled->messages) : "");
  auto q = check(*r->compiled, std::move(words));
  if (boxed) q.check->box = {-1, -1, -1, 1, 1, 1};
  const auto c = client().ask(q);
  EXPECT_EQ(c->ended, wire::Ended::Well);
  return c->checked ? said(c->checked->messages) : "no answer";
}
const char* const kSmoke = "        March m = march(ray, 64);\n        for (int i = 0; i < 64 && m.goes; ++i) {\n            const float thick = p.x * max(1.0 - length(m.place), 0.0);\n"
                           "            m.add(thick * float3(3.0, 2.0, 1.0), thick * float3(1.0, 2.0, 3.0));\n        }\n        return m.along;";
const char* const kBall = "        const Ray in = ray.inBall(0.0, 0.8);\n        return in.empty ? Along() : Along(p.x * (in.far - in.near), exp(-(in.far - in.near)));";

TEST(ShadercSpace, WhatDrawsInSpaceCompilesForBothTargets) {
  for (const char* body : {kSmoke, kBall}) {
    const auto r = space(in_space(body), true);
    ASSERT_TRUE(r->compiled);
    const wire::CompiledT& c = *r->compiled;
    ASSERT_EQ(said(c.messages), "");
    EXPECT_EQ(c.point, 6);
    EXPECT_EQ(c.kernel, "along_ray.v1");
    ASSERT_EQ(c.codes.size(), 2u);
    const std::string path = ::testing::TempDir() + "pld_space_" + std::to_string(::getpid()) + ".spv";
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(c.codes[0]->code.data()), std::streamsize(c.codes[0]->code.size()));
    EXPECT_EQ(std::system((std::string(PLD_SPIRV_VAL) + " --target-env vulkan1.3 " + path).c_str()), 0);
    std::remove(path.c_str());
  }
}

TEST(ShadercSpace, WhatOneAskingCannotSayIsPricedByHowOftenItIsAsked) {
  const auto price = [](const std::string& body) { return space(in_space(body))->compiled->operations; };
  const std::string walk = "        March %m = march(ray.within(%a, %b), 64);\n        for (int i = 0; i < 64 && %m.goes; ++i) %m.add(p.x, p.x);\n";
  const auto march = [&](std::string name, std::string from, std::string to) {
    std::string s = walk;
    for (const auto& [what, with] : {std::pair{std::string("%m"), name}, {std::string("%a"), from}, {std::string("%b"), to}})
      for (std::size_t at; (at = s.find(what)) != s.npos;) s.replace(at, 2, with);
    return s;
  };
  const auto one = price(march("a", "ray.near", "ray.far") + "        return m0(a.along);\n    }\n    static Along m0(Along a) {\n        return Along(0.5 * a.light, a.through);");
  const auto line = price(march("a", "ray.near", "4.0") + march("b", "4.0", "ray.far") + "        return a.along.over(b.along);");
  const auto through = price(march("a", "ray.near", "ray.far") + march("b", "4.0", "ray.far") + "        return a.along.over(b.along);");
  EXPECT_GT(one, 1000u);
  EXPECT_LT(line, 3 * one);
  EXPECT_GT(through, 30 * one);
}

TEST(ShadercSpace, WhatSaysNothingOfWhereItLiesIsToldToItsAuthor) {
  constexpr std::uint32_t kWithoutPlace = 1u << 26;
  const auto sky = space(in_space("        return Along(p.x * max(ray.towards.z, 0.0), 1.0);"));
  EXPECT_TRUE(said(sky->compiled->messages).starts_with("look.slang:2: looks at neither `ray.near` nor `ray.far`, so all of its light lies before every solid")) << said(sky->compiled->messages);
  ASSERT_EQ(sky->compiled->messages.size(), 1u);
  EXPECT_FALSE(sky->compiled->messages[0]->error);
  EXPECT_EQ(sky->compiled->codes.size(), 1u);
  EXPECT_EQ(sky->compiled->reads, kWithoutPlace);
  // It is asked three times and not twenty-one.
  const auto far = space(in_space("        return Along(ray.far > 1e29 ? p.x * max(ray.towards.z, 0.0) : 0.0, 1.0);"));
  EXPECT_EQ(said(far->compiled->messages), "");
  EXPECT_LT(4 * sky->compiled->operations, far->compiled->operations);
  for (const char* body : {kSmoke, kBall}) EXPECT_EQ(space(in_space(body))->compiled->reads, 0u);
}

TEST(ShadercSpace, ItIsTriedAlongRays) {
  EXPECT_EQ(space_says(in_space(kSmoke)), "");
  EXPECT_EQ(space_says(in_space(kBall)), "");
  EXPECT_EQ(space_says(in_space("        return Along(0.001 / (1.0 + dot(ray.at(ray.near), ray.at(ray.near))), 1.0);"), {bits(1)}, false), "");
  const std::string more = space_says(in_space("        return Along(0.0, 1.0 + p.x);")), dark = space_says(in_space("        return Along(-p.x, 1.0);")), wide = space_says(in_space("        return Along(p.x / ray.pixel(ray.near), 1.0);"));
  EXPECT_NE(more.find("lets a share through that is not between 0, a wall, and 1, nothing there (along a ray from ("), more.npos) << more;
  EXPECT_NE(dark.find("sends light below 0"), dark.npos) << dark;
  EXPECT_NE(wide.find("division"), wide.npos) << wide;
  EXPECT_NE(said(space(effect("return c;"))->compiled->messages).find("E is no IAlongRay, which something in space is: import palladion.space;"), std::string::npos);
}

// ---- What a body is made of ----

std::string made_of(const std::string& body, const std::string& fields = "float x;") {
  return "import palladion.shader;\nstruct E : IMatter {\n    struct Params { " + fields + " };\n    static Matter at(Params p, InsidePoint at, uint seed) {\n" + body + "\n    }\n};\n";
}
std::unique_ptr<wire::ReplyT> matter(const std::string& text, bool metal = false) {
  auto q = compile(text, "E", false, metal);
  q.compile->matter = true, q.compile->seed = 77;
  return client().ask(q);
}
std::string matter_says(const std::string& text, std::vector<std::uint32_t> words = {bits(1)}, std::vector<float> inside = {2, 0, 0, 0, 0, 0, 0}) {
  const auto r = matter(text);
  if (!r->compiled || r->compiled->codes.empty()) return "does not compile: " + (r->compiled ? said(r->compiled->messages) : "");
  auto q = check(*r->compiled, std::move(words));
  std::erase_if(q.check->fields, [](const auto& f) { return f->name.find('.') != f->name.npos; });  // the engine's own, as the build does
  q.check->scene[0]->inside = std::move(inside);
  const auto c = client().ask(q);
  EXPECT_EQ(c->ended, wire::Ended::Well);
  return c->checked ? said(c->checked->messages) : "no answer";
}
constexpr std::uint32_t kReadsDepth = 1u << 5, kUsesBase = 1u << 25, kGivesWay = 1u << 27, kDrawsByPlace = 1u << 28;

TEST(ShadercMatter, WhatItLooksAtIsFoundInItsCode) {
  struct Case {
    const char* body;
    std::uint32_t reads;
    std::vector<std::string> fields;  // past Params'
  };
  const Case cases[] = {
      // A colour alone: opaque unless the body states a way.
      {"        return Matter(p.x * noise(seed, at.place, at.width));", 0, {"inside.rest", "inside.way", "inside.light"}},
      {"        return Matter(saturate(at.depth / p.x));", kReadsDepth, {"inside.way", "inside.light"}},
      {"        Matter m;\n        m.light = p.x * at.seconds;\n        return m;", kUsesBase, {"at.seconds", "inside.way"}},
      {"        return Matter(p.x, 1.0 / max(at.place.x, 0.0));", kGivesWay | kDrawsByPlace, {"inside.rest", "inside.light"}},
      {"        return Matter(0.0, p.x, 0.0);", kGivesWay, {}},
      {"        Matter m;\n        if (at.place.x > 0.0) m.color = p.x;\n        else m.light = p.x;\n        return m;", kUsesBase | kDrawsByPlace, {"inside.rest", "inside.way", "inside.light"}},
      // It says a way at some places only, and the body's stands at the others.
      {"        Matter m = Matter(p.x);\n        if (at.depth > 0.1) m.way = 0.01;\n        return m;", kReadsDepth | kGivesWay, {"inside.way", "inside.light"}},
      // One of two whole ones, neither of which says a way or leaves its colour unsaid.
      {"        return at.place.z < p.x ? Matter(float3(0.8, 0.2, 0.1)) : Matter(float3(0.1, 0.3, 0.8));", kDrawsByPlace, {"inside.rest", "inside.way", "inside.light"}},
      {"        Matter m;\n        if (at.depth > p.x) m = Matter(0.5); else if (at.depth > 0.0) m = Matter(0.2, p.x);\n        return m;", kReadsDepth | kUsesBase | kGivesWay, {"inside.way", "inside.light"}},
  };
  for (const Case& c : cases) {
    const auto r = matter(made_of(c.body), true);
    ASSERT_TRUE(r->compiled);
    ASSERT_EQ(said(r->compiled->messages), "") << c.body;
    EXPECT_EQ(r->compiled->point, 7);
    EXPECT_EQ(r->compiled->reads, c.reads) << c.body;
    std::vector<std::string> more;
    for (std::size_t k = 1; k < r->compiled->fields.size(); ++k) more.push_back(r->compiled->fields[k]->name);
    EXPECT_EQ(more, c.fields) << c.body;
    ASSERT_EQ(r->compiled->codes.size(), 2u);
    for (const auto& code : r->compiled->codes) EXPECT_EQ(code->kernel, matter_kernel());
    const std::string path = ::testing::TempDir() + "pld_matter_" + std::to_string(::getpid()) + ".spv";
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(r->compiled->codes[0]->code.data()), std::streamsize(r->compiled->codes[0]->code.size()));
    EXPECT_EQ(std::system((std::string(PLD_SPIRV_VAL) + " --target-env vulkan1.3 " + path).c_str()), 0);
    std::remove(path.c_str());
    EXPECT_EQ(matter_says(made_of(c.body)), "") << c.body;
  }
}

TEST(ShadercMatter, WhatItSaysAtAPlaceIsToldWithoutAGpu) {
  const auto asked = [](const std::string& body, std::vector<std::uint32_t> words, const std::string& fields = "float x;", std::vector<RunResource> with = {}) {
    const auto r = matter(made_of(body, fields));
    EXPECT_TRUE(r->compiled && !r->compiled->examined.empty()) << (r->compiled ? said(r->compiled->messages) : "");
    return Asked::matter(r->compiled->examined, std::move(words), std::move(with));
  };
  // Its colour by the place, the time and the depth; and light only on one side.
  const auto one = asked("        Matter m = Matter(float3(at.place.x, p.x * at.seconds, at.depth));\n        if (at.place.y > 0.0) m.light = float3(at.width, 0.0, 300.0);\n        return m;", {bits(0.25f)});
  ASSERT_TRUE(one);
  const auto a = one->inside({{0.5f, -1, 0}, 0.1f, 2, 0.09f}), b = one->inside({{0.5f, 1, 0}, 40, 0, 3});
  ASSERT_TRUE(a && b);
  ASSERT_TRUE(a->color && !a->light && b->color && b->light);
  // As light, whose primaries are others than the colour's: what the two add up to is told by white.
  const auto white = asked("        return Matter(float3(0.25));", {bits(1)})->inside({});
  ASSERT_TRUE(white && white->color);
  for (const float c : *white->color) EXPECT_NEAR(c, 0.25f, 1e-3f);
  EXPECT_GT((*a->color)[0], 0.3f);
  EXPECT_LT((*a->color)[2], 0.2f);
  EXPECT_NEAR((*b->color)[2], 1, 0.15f);
  EXPECT_NEAR((*b->light)[2], 300, 40);
  EXPECT_GT((*b->light)[0], 20.f);
  // One that leaves both unsaid, and one that is no number there.
  const auto none = asked("        Matter m;\n        m.way = p.x;\n        return m;", {bits(1)})->inside({});
  ASSERT_TRUE(none);
  EXPECT_FALSE(none->color || none->light);
  EXPECT_FALSE(asked("        return Matter(p.x / at.place.x);", {bits(1)})->inside({}));
  // A table, by many at once.
  std::vector<RunResource> table(1);
  table[0].texture = RunTexture{8, 1, 1, [](std::uint32_t, std::uint32_t x, std::uint32_t) { return std::array{bits(float(x) / 8), 0u, 0u, bits(1)}; }};
  const auto by = asked("        return Matter(p.t.Load(int3(int(at.place.x), 0, 0)).xxx);", {}, "Tex2D t;", std::move(table));
  ASSERT_TRUE(by);
  std::vector<std::thread> all;
  std::atomic<int> wrong = 0;
  for (int t = 0; t < 8; ++t)
    all.emplace_back([&, t] {
      for (int k = 0; k < 200; ++k)
        if (const auto s = by->inside({{float(t) + 0.5f, 0, 0}}); !s || !s->color || std::fabs((*s->color)[1] - float(t) / 8) > 2e-3f) ++wrong;
    });
  for (auto& t : all) t.join();
  EXPECT_EQ(wrong, 0);
}

TEST(Shaderc, WhatASurfaceLooksLikeIsToldWithoutAGpu) {
  const auto asked = [](const std::string& body, std::vector<std::uint32_t> words) {
    const auto r = surface(material(body));
    EXPECT_TRUE(r->compiled && !r->compiled->examined.empty()) << (r->compiled ? said(r->compiled->messages) : "");
    return Asked::surface(r->compiled->examined, std::move(words), {});
  };
  const auto one = asked("return metalRough(at.own, p.x, 0.25).emitting(at.position.xxx).withOpacity(0.5);", {bits(1)});
  ASSERT_TRUE(one);
  EXPECT_FALSE(one->by_eye());
  const auto a = one->on({.position = {300, 0, 0}, .own = {0.5f, 0.5f, 0.5f}});
  ASSERT_TRUE(a);
  for (const float c : a->color) EXPECT_NEAR(c, 0.5f, 2e-3f);
  for (const float c : a->light) EXPECT_NEAR(c, 300, 1);
  EXPECT_EQ(a->metal, 1);
  EXPECT_NEAR(a->roughness, 0.25f, 3e-3f);
  EXPECT_NEAR(a->opacity, 0.5f, 1e-2f);
  const auto alone = asked("return Material::lightOnly(float3(1.0 - dot(at.toEye, at.normal)) * 80.0);", {bits(1)});
  ASSERT_TRUE(alone);
  EXPECT_TRUE(alone->by_eye());
  const auto rim = alone->on({.to_eye = {1, 0, 0}});
  ASSERT_TRUE(rim);
  EXPECT_NEAR(rim->light[1], 80, 0.1f);
  EXPECT_EQ(rim->color[0], 0);
}

TEST(ShadercMatter, WhatItCannotBeIsToldAtTheLine) {
  EXPECT_NE(said(matter(effect("return c;"))->compiled->messages).find("E is no IMatter, which what a body is made of is"), std::string::npos);
  const std::string below = matter_says(made_of("        return Matter(0.5, at.place.x);"));
  EXPECT_NE(below.find("look.slang:3: says a `way` of -"), below.npos) << below;
  EXPECT_NE(below.find("it is how far light goes there before it meets something, 0 for what is opaque (at ("), below.npos) << below;
  const std::string none = matter_says(made_of("        return Matter(\n            sqrt(-p.x));"));
  EXPECT_NE(none.find("look.slang:5: returns what is no number (NaN), from the square root of a negative number"), none.npos) << none;
  const std::string dark = matter_says(made_of("        return Matter(0.5, 0.0, at.place.x);"));
  EXPECT_NE(dark.find("look.slang:3: says a `light` of -"), dark.npos) << dark;
  // A log's rings are asked at its middle by nobody: no pixel falls on it.
  EXPECT_EQ(matter_says(made_of("        return Matter(0.5 + 0.5 * normalize(at.place));")), "");
  // What the scene gives counts: only after a second or two is this one no number.
  const std::string late = made_of("        return Matter(sqrt(1.0 - at.seconds));");
  EXPECT_EQ(matter_says(late, {bits(1)}, {.5, 0, 0, 0, 0, 0, 0}), "");
  EXPECT_NE(matter_says(late).find("after 2 s"), std::string::npos) << matter_says(late);
  // A loop without an end, and more than one pixel's light is worth, as of every shader.
  EXPECT_NE(said(matter(made_of("        float s = p.x;\n        while (s > 0.0) s = s * 0.99;\n        return Matter(s);"))->compiled->messages).find("look.slang:6"), std::string::npos);
}

TEST(ShadercSpace, AMarchGoesAlongARayWithoutAnEnd) {  // of a thing without a size, before the sky
  const std::string fog = "        March m = march(ray, 64);\n        for (int i = 0; i < 64 && m.goes; ++i) {\n            const float n = noise(seed, m.place, m.width, 5);\n"
                          "            m.add(0.2 * n, p.x * exp(-max(m.place.z, 0.0)) * saturate(3.0 * (n - 0.3)));\n        }\n        return m.along;";
  EXPECT_EQ(space_says(in_space(fog), {bits(1)}, false), "");
}

TEST(Shaderc, EveryShaderMayAskAFormula) {
  const std::string rows = " float3 rows[200];", way = "Formula2<float> way; float x;";
  struct Case {
    const char* what;
    std::string text;
    std::function<void(wire::CompileT&)> of;
  };
  std::string strokes_by_it = strokes("        return { (floor(at.own / p.way.at(at.own.xy)) + 0.5) * p.x, at.normal, 0.05 };");
  strokes_by_it.replace(strokes_by_it.find("float x;"), 8, way);
  const auto surface_of = [](wire::CompileT& q) { q.material = true; };
  const Case cases[] = {
      {"with a table read in place", effect("return float4(p.rows[at.pixel.x % 200] * p.way.at(at.position), 1.0) * p.x;", way + rows), {}},
      {"in passes", in_passes("return clamp(int(p.way.at(float2(extent))), 1, 4);", "return p.way.at(at.position) * before.load(at.pixel) * p.x;", way), {}},
      {"a texture", "import palladion.shader;\nstruct E : IDataTexel {\n    struct Params { " + way + " };\n    typealias Texel = float2;\n    static float2 eval(Params p, uint2 xy, uint2 extent, uint seed) { return p.way.at(float2(xy)) * p.x; }\n};\n", [](wire::CompileT& q) { q.texel = true; }},
      {"a surface", material("return metalRough(0.5, 0.0, saturate(p.way.at(at.own.xy) * p.x));", way), surface_of},
      {"a surface with a table", material("return metalRough(p.rows[int(at.own.x) & 127], 0.0, saturate(p.way.at(at.own.xy) * p.x));", way + rows), surface_of},
      {"a painted surface", painted("return shown(p.way.at(at.own.xy) * light.lamps[0].lit.value * p.x);", "1", way), surface_of},
      {"marks that say their light's place", strokes_by_it, surface_of},
      {"in space", in_space("return Along(p.way.at(ray.at(ray.near).xy) * p.x, 0.5);", way), [](wire::CompileT& q) { q.space = true; }},
      {"a body", made_of("return Matter(p.way.at(at.place.xy) * p.x);", way), [](wire::CompileT& q) { q.matter = true; }},
  };
  for (const Case& c : cases) {
    auto q = compile(c.text, "E", false, true);
    if (c.of) c.of(*q.compile);
    q.compile->formulas.push_back(std::make_unique<wire::FormulaT>());
    auto& f = *q.compile->formulas.back();
    f.field = "way", f.takes = 2, f.gives = 1, f.given = 1, f.body = "    return float4(0.5 + 0.25 * sin(x.x * pldGiven[0]) * cos(x.y), 0.0, 0.0, 0.0);\n";
    const auto r = client().ask(q);
    ASSERT_TRUE(r->compiled) << c.what;
    EXPECT_EQ(said(r->compiled->messages), "") << c.what;
    ASSERT_GE(r->compiled->codes.size(), 2u) << c.what;
    EXPECT_TRUE(std::ranges::any_of(r->compiled->fields, [](const auto& x) { return x->name == "way.given"; })) << c.what;
    std::vector<const wire::CodeT*> all;
    for (const auto& code : r->compiled->codes) all.push_back(code.get());
    for (const auto& code : r->compiled->places) all.push_back(code.get());
    for (const auto* code : all) {
      if (code->metal) continue;
      const std::string path = ::testing::TempDir() + "pld_formula_" + std::to_string(::getpid()) + ".spv";
      std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(code->code.data()), std::streamsize(code->code.size()));
      EXPECT_EQ(std::system((std::string(PLD_SPIRV_VAL) + " --target-env vulkan1.3 " + path).c_str()), 0) << c.what;
      std::remove(path.c_str());
    }
  }
}

// ---- Tables of the two that are kernels of their own ----

/// What a table of 240 rows and a texture of numbers give the trial: rows of 0.5, and texels that count up from 0.
wire::RequestT with_tables(const wire::CompiledT& c, float x, float row = 0.5f) {
  std::vector<std::uint32_t> words(1 + 4 * 240, bits(row));
  words[0] = bits(x);
  auto q = check(c, std::move(words));
  auto t = std::make_unique<wire::CheckTableT>();
  t->width = 30, t->height = 1, t->parts = 1, t->single = true, t->bands = {0}, t->deep = 1;
  for (int k = 0; k < 30; ++k) t->numbers.push_back(float(k));
  q.check->tables.push_back(std::move(t));
  q.check->scene[0]->textures[0]->table = 1;
  return q;
}
void read_in_place(const wire::CodeT& vulkan, const wire::CodeT& metal) {
  EXPECT_FALSE(copies(module_of(vulkan.code, true), 240));
  EXPECT_TRUE(valid(vulkan.code));
  EXPECT_TRUE(metal.metal);
  EXPECT_EQ(std::string(metal.code.begin(), metal.code.end()).find("240>"), std::string::npos);  // array<float4, 240>
}
const std::string kTwoTables = "float x; float4 rows[240]; Tex2D table;";

TEST(ShadercTables, SomethingInSpaceHasThemToo) {
  const auto text = [](const std::string& row, const std::string& light = "e.xyz") {
    return in_space("        March m = march(ray, 64);\n        for (int i = 0; i < 64 && m.goes; ++i) {\n            const int k = clamp(int(abs(m.place.x) * 29.0), 0, 29);\n            const float4 e = p.rows[" +
                        row + "];\n            const float t = p.table.Load(int3(k, 0, 0)).x - float(k);\n            m.add(p.x * " + light + ", e.w + sqrt(t));\n        }\n        return m.along;",
                    kTwoTables);
  };
  // Beside one without a table, as the time is mostly the walk's.
  const auto took = [](const std::string& of) {
    const auto began = std::chrono::steady_clock::now();
    space(of);
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
  };
  const double without = took(in_space(kSmoke)), with = took(text("k * 8 + 0"));
  std::printf("in space: compiled in %.3f s, and with a table of 240 rows in %.3f s\n", without, with);
  EXPECT_LT(with, 3 * without + 5);
  const auto r = space(text("k * 8"), true);
  ASSERT_TRUE(r->compiled);
  ASSERT_EQ(said(r->compiled->messages), "");
  ASSERT_EQ(r->compiled->codes.size(), 2u);
  read_in_place(*r->compiled->codes[0], *r->compiled->codes[1]);
  const auto says = [](const std::string& of, float x, float row = 0.5f) {
    const auto c = space(of);
    if (c->compiled->codes.empty()) return said(c->compiled->messages);
    auto q = with_tables(*c->compiled, x, row);
    q.check->box = {-1, -1, -1, 1, 1, 1};
    const auto done = client().ask(q);
    EXPECT_GE(done->checked->runs, 1u);
    return said(done->checked->messages);
  };
  EXPECT_EQ(says(text("k * 8"), 1), "");  // with the table's own numbers; any others would have a root of what is below 0
  const std::string out = says(text("k * 8 + int(p.x)"), 240);
  EXPECT_NE(out.find("look.slang:8: reads or writes element "), out.npos) << out;
  EXPECT_NE(says(text("k * 8", "log(e.xyz)"), 1, -1).find("look.slang:"), std::string::npos);
}

TEST(ShadercTables, WhereLightIsAskedHasThemToo) {
  const auto text = [](const std::string& row, const std::string& clear = "e.w") {
    std::string s = strokes("        const int k = clamp(int(abs(at.normal.x) * 29.0), 0, 29);\n        const float4 e = p.rows[" + row + "];\n        return { (floor(at.own / e.x) + 0.5) * e.y, at.normal, " + clear +
                            " + sqrt(p.table.Load(int3(k, 0, 0)).x - float(k)) };");
    s.replace(s.find("float x;"), 8, kTwoTables);
    return s;
  };
  const auto r = surface(text("k * 8"), true);
  ASSERT_TRUE(r->compiled);
  ASSERT_EQ(said(r->compiled->messages), "");
  ASSERT_EQ(r->compiled->places.size(), 2u);
  read_in_place(*r->compiled->places[0], *r->compiled->places[1]);
  EXPECT_FALSE(copies(module_of(r->compiled->codes[0]->code, true), 240));
  const auto says = [](const std::string& of, float x, float row = 0.5f) {
    const auto c = surface(of);
    if (c->compiled->codes.empty()) return said(c->compiled->messages);
    auto q = with_tables(*c->compiled, x, row);
    q.check->reads = c->compiled->reads, q.check->lamps = c->compiled->lamps, q.check->examined_place = c->compiled->examined_place;
    const auto done = client().ask(q);
    EXPECT_GE(done->checked->runs, 2u);
    return said(done->checked->messages);
  };
  EXPECT_EQ(says(text("k * 8"), 1), "");
  EXPECT_NE(says(text("k * 8 + int(p.x)"), 240).find("look.slang:7: reads or writes element 2"), std::string::npos);
  EXPECT_NE(says(text("k * 8", "log(e.w)"), 1, -1).find("look.slang:8: "), std::string::npos);
}

TEST(ShadercTables, WhatABodyIsMadeOfHasThemToo) {
  // Beside what isn't in Params: the time after the table's words, and what the body states.
  const auto text = [](const std::string& row, const std::string& light = "e.xyz") {
    return made_of("        const int k = clamp(int(abs(at.place.x) * 29.0), 0, 29);\n        const float4 e = p.rows[" + row + "];\n        Matter m;\n        m.light = (0.5 + 0.5 * sin(at.seconds)) * " + light +
                       " + sqrt(p.table.Load(int3(k, 0, 0)).x - float(k));\n        return m;", kTwoTables);
  };
  const auto r = matter(text("k * 8"), true);
  ASSERT_TRUE(r->compiled);
  ASSERT_EQ(said(r->compiled->messages), "");
  ASSERT_EQ(r->compiled->codes.size(), 2u);
  read_in_place(*r->compiled->codes[0], *r->compiled->codes[1]);
  ASSERT_EQ(r->compiled->fields.size(), 6u);
  EXPECT_EQ(r->compiled->fields[3]->name, "inside.rest");
  EXPECT_EQ(r->compiled->fields[4]->name, "at.seconds");
  const auto says = [](const std::string& of, float x, float row = 0.5f) {
    const auto c = matter(of);
    if (c->compiled->codes.empty()) return said(c->compiled->messages);
    std::erase_if(c->compiled->fields, [](const auto& f) { return f->name.find('.') != f->name.npos; });
    auto q = with_tables(*c->compiled, x, row);
    q.check->scene[0]->places = {0.1f, 0.5f, 0, 0.5f, -1, 0, 0, 0, 0.6f, 0.2f, 0.9f, 0.1f};
    q.check->scene[0]->inside = {2, 0, 0, 0, 0, 0, 0};
    const auto done = client().ask(q);
    EXPECT_GE(done->checked->runs, 1u);
    return said(done->checked->messages);
  };
  EXPECT_EQ(says(text("k * 8"), 1), "");
  EXPECT_NE(says(text("k * 8 + int(p.x)"), 240).find("look.slang:6: reads or writes element 2"), std::string::npos) << says(text("k * 8 + int(p.x)"), 240);
  EXPECT_NE(says(text("k * 8", "log(e.xyz)"), 1, -1).find("look.slang:"), std::string::npos);
}

// ---- A shape's paint ----

std::string paint(const std::string& body, const std::string& fields = "float x;", const std::string& reads = "0") {
  return "import palladion.shader;\nstruct E : IPaint {\n    struct Params { " + fields + " };\n    static const uint reads = " + reads + ";\n    static float4 eval(Params p, PaintPoint at, uint seed) {\n" + body + "\n    }\n};\n";
}
std::unique_ptr<wire::ReplyT> on_shape(const std::string& text, bool metal = false) {
  auto q = compile(text, "E", false, metal);
  q.compile->paint = true;
  return client().ask(q);
}
std::string paint_says(const std::string& text, std::vector<std::uint32_t> words = {bits(1)}) {
  const auto r = on_shape(text);
  if (!r->compiled || r->compiled->codes.empty()) return "does not compile: " + (r->compiled ? said(r->compiled->messages) : "");
  const auto c = client().ask(check(*r->compiled, std::move(words)));
  EXPECT_EQ(c->ended, wire::Ended::Well);
  EXPECT_GE(c->checked ? c->checked->runs : 0, 1u);
  return c->checked ? said(c->checked->messages) : "no answer";
}

TEST(Shaderc, APaintCompilesForBothTargets) {
  const auto r = on_shape(paint("        const float2 q = at.position * 4.0;\n        const float line = lerp(0.5, step(0.5, frac(q.x)), resolved(0.25, at.step));\n"
                                "        const float3 c = linear(at.sample(p.map, p.s).rgb) * p.ink * line * (0.9 + 0.1 * random(seed, 1u, int3(int2(floor(q)), 0)));\n"
                                "        return float4(encoded(c), 1.0) * p.x + p.heat.at(at.box) * 0.01;",
                                "float x; [Color] float3 ink; [Color] Tex2D map; Sampler s; Field2<float> heat;"),
                          true);
  ASSERT_TRUE(r->compiled);
  const wire::CompiledT& c = *r->compiled;
  ASSERT_EQ(said(c.messages), "");
  EXPECT_EQ(c.point, 5);
  EXPECT_EQ(c.reads, 0u);
  EXPECT_EQ(c.kernel, "paint.v2");
  ASSERT_EQ(c.codes.size(), 2u);
  EXPECT_GT(c.operations, 30u);
  EXPECT_GE(c.texture_reads, 1u);
  const std::string path = ::testing::TempDir() + "pld_paint_" + std::to_string(::getpid()) + ".spv";
  std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(c.codes[0]->code.data()), std::streamsize(c.codes[0]->code.size()));
  EXPECT_EQ(std::system((std::string(PLD_SPIRV_VAL) + " --target-env vulkan1.3 " + path).c_str()), 0);
  std::remove(path.c_str());
  const std::string metal(c.codes[1]->code.begin(), c.codes[1]->code.end());
  EXPECT_NE(metal.find("csPackage"), metal.npos);
}

TEST(Shaderc, APaintsColoursByAFormulaStayEncoded) {
  const auto says = [](const std::string& half) {
    auto q = compile(paint("return abs(p.tint.at(at.box.x).x - " + half + ") < 0.001 ? 0.5 * p.x : 2.0;", "[Color] Formula1<float3> tint; float x;"), "E");
    q.compile->paint = true;
    auto f = std::make_unique<wire::FormulaT>();
    f->field = "tint", f->takes = 1, f->gives = 3, f->body = "    return float4(0.5, 0.5, 0.5, 0.0);\n";
    q.compile->formulas.push_back(std::move(f));
    const auto r = client().ask(q);
    if (!r->compiled || r->compiled->codes.empty()) return "does not compile: " + (r->compiled ? said(r->compiled->messages) : "");
    const auto tried = client().ask(check(*r->compiled, {bits(1)}));
    return tried->checked ? said(tried->checked->messages) : "no answer";
  };
  EXPECT_EQ(says("0.5"), "");
  EXPECT_NE(says("0.214"), "");  // what it is in light
}

TEST(Shaderc, WhatIsNoPaintIsRefused) {
  const auto why = [](const std::string& text) { return said(on_shape(text)->compiled->messages); };
  EXPECT_EQ(why(effect("return c;")), "look.slang:2: E is no IPaint, which a shape's paint is\n");
  EXPECT_EQ(compiled_says(paint("return p.x;")), "look.slang:2: E is no IFrameEffect, IFrameFilter or IFramePasses, one of which an effect is\n");
  EXPECT_EQ(why(paint("return at.across * p.x;", "float x;", "kReadsStroke")),
            "look.slang:2: has a `reads` of kReadsStroke, and a paint is not told yet where along a stroke it is; static const uint reads = 0;\n");
  EXPECT_EQ(why(paint("return p.x;", "float x;", "3")), "look.slang:2: has a `reads` of 3; a paint's is 0 or kAskedOnce\n");
  std::string fields = "float x;", sum = "p.x * 0.0";
  for (int k = 0; k < 7; ++k) fields += " Tex2D t" + std::to_string(k) + ";", sum += " + p.t" + std::to_string(k) + ".Load(int3(0)) * 0.1";
  const std::string many = why(paint("return " + sum + ";", fields));
  EXPECT_NE(many.find("reads 7 textures"), many.npos) << many;
}

TEST(Shaderc, APaintIsTriedInItsShapeAndRoundIt) {
  EXPECT_EQ(paint_says(paint("return float4(saturate(at.box), resolved(0.1, at.step), 1.0) * p.x;")), "");
  EXPECT_EQ(paint_says(paint("return saturate(1.0 - length(at.position)) * p.x;")), "");
  // What only a place outside the box, or a shape turned over, brings out, at its line.
  const std::string outside = paint_says(paint("        const float r = sqrt(at.box.x * (1.0 - at.box.x));\n        return saturate(r) * p.x;"));
  EXPECT_NE(outside.find("NaN"), outside.npos) << outside;
  EXPECT_NE(outside.find("of the shape's box"), outside.npos) << outside;
  const std::string turned = paint_says(paint("return saturate(sqrt(at.positionX.x)) * p.x;"));
  EXPECT_NE(turned.find("NaN"), turned.npos) << turned;
  const std::string alpha = paint_says(paint("return float4(0.5, 0.5, 0.5, 1.0 + p.x);"));
  EXPECT_NE(alpha.find("returns an alpha of 2; it is 0 to 1"), alpha.npos) << alpha;
  const std::string ranged = paint_says(paint("return sqrt(1.9 - p.x) / 2.0;", "[Range(0.0, 2.0)] float x;"));
  EXPECT_NE(ranged.find("with x = 2"), ranged.npos) << ranged;
}

TEST(Shaderc, WhatAShaderDoesToTheCompilerEndsThere) {
  const auto with = [](const char* fault) {
    ::setenv("PLD_SHADERC_FAULT", fault, 1);
    ::setenv("PALLADION_SHADER_LIMIT", "1", 1);
    Client own;
    const auto r = own.ask(compile(kLook, "Grade"));
    const auto again = own.ask(compile(kLook, "Grade"));  // by the process that is still there
    EXPECT_EQ(r->ended, again->ended);
    ::unsetenv("PLD_SHADERC_FAULT");
    ::unsetenv("PALLADION_SHADER_LIMIT");
    return r->ended;
  };
  EXPECT_EQ(with("crash"), wire::Ended::Crashed);
  EXPECT_EQ(with("hang"), wire::Ended::OutOfTime);
  // The compiler itself gone: the next request starts another.
  Client own;
  ASSERT_EQ(said(own.ask(compile(kLook, "Grade"))->compiled->messages), "");
  const int was = own.process();
  ASSERT_GT(was, 0);
  ASSERT_EQ(::kill(was, SIGKILL), 0);  // this test's own
  ASSERT_EQ(said(own.ask(compile(kLook, "Grade"))->compiled->messages), "");
  EXPECT_NE(own.process(), was);
  Client none("/nowhere/pld-shaderc");
  EXPECT_THROW(none.ask(compile(kLook, "Grade")), std::runtime_error);
}

/// A compiler whose kept parts of the engine's kernels lie in a folder of its own, which is empty.
class KeptApart {
 public:
  KeptApart() {
    if (const char* had = std::getenv("XDG_CACHE_HOME")) had_ = had;
    ::setenv("XDG_CACHE_HOME", folder_.c_str(), 1);
    (void)own.version();  // it is started with that
    had_.empty() ? ::unsetenv("XDG_CACHE_HOME") : ::setenv("XDG_CACHE_HOME", had_.c_str(), 1);
  }
  ~KeptApart() { std::filesystem::remove_all(folder_); }
  Client own;
  const std::string folder_ = [] {
    std::string f = (std::filesystem::temp_directory_path() / "pld-shells-XXXXXX").string();
    return std::string(::mkdtemp(f.data()));
  }();

 private:
  std::string had_;
};

TEST(ShadercEdits, AnEditMakesNoMoreCodeThanItDid) {
  // The compiler's time goes by how much code it makes, and that is the same on a busy machine. What an edit makes once the engine's part of
  // the kernel is kept, and what the first makes with that part, each with a quarter to spare: a change that doubles one says here what it costs
  // every author. `edit-times` shows where it went; whoever makes the engine's own part larger with good reason writes the new figure.
  KeptApart x;
  for (const edits::Sample& s : edits::samples()) {
    const auto first = x.own.ask(edits::edited(s, 0, false)), next = x.own.ask(edits::edited(s, 1, false));
    ASSERT_TRUE(first->compiled && next->compiled) << s.name;
    ASSERT_EQ(said(first->compiled->messages) + said(next->compiled->messages), "") << s.name;
    EXPECT_LE(edits::made(*first->compiled), s.first * 5 / 4) << s.name;
    EXPECT_LE(edits::made(*next->compiled), s.next * 5 / 4) << s.name;
    for (const auto& stage : next->compiled->stages) EXPECT_TRUE(stage->name.find("shell ") == stage->name.npos && stage->name.find("far ") == stage->name.npos) << s.name << " is not put together from what is kept: " << stage->name;
  }
}

TEST(ShadercEdits, WhatIsShippedDoesNotHangOnWhatWasKept) {
  KeptApart x, y;
  const auto codes = [](Client& c, const edits::Sample& s, int edit) {
    const auto r = c.ask(edits::edited(s, edit, false));
    std::vector<std::vector<std::uint8_t>> all;
    for (const auto& k : r->compiled->codes) all.push_back(k->code);
    for (const auto& k : r->compiled->places) all.push_back(k->code);
    return all;
  };
  for (const edits::Sample& s : edits::samples()) {
    (void)codes(x.own, s, 1);
    const auto kept = codes(x.own, s, 2), made = codes(y.own, s, 2);
    ASSERT_FALSE(kept.empty()) << s.name;
    EXPECT_EQ(kept, made) << s.name;
  }
  // A file that was cut off, as by a full disk, is made anew.
  for (const auto& f : std::filesystem::directory_iterator(x.folder_ + "/palladion/shells")) std::filesystem::resize_file(f.path(), std::filesystem::file_size(f.path()) / 2);
  const edits::Sample paint = edits::samples()[2];
  EXPECT_EQ(codes(x.own, paint, 3), codes(y.own, paint, 3));
}

/// The first kernel that is shipped of a type E, whether it was put together from two, and how many words of numbers it is given.
std::optional<Module> shipped_of(Client& c, const char* text, bool wire::CompileT::*kind, bool& together, std::uint32_t* words = nullptr) {
  const auto r = c.ask(edits::edited({"", text, kind, 0, 0}, 0, false));
  EXPECT_EQ(said(r->compiled->messages), "");
  if (r->compiled->codes.empty()) return std::nullopt;
  together = std::ranges::none_of(r->compiled->stages, [](const auto& x) { return x->name.starts_with("far") || x->name.starts_with("asker"); });
  if (words)
    for (const auto& f : r->compiled->fields)
      if (f->type <= 3) *words += f->size * f->elements;
  const std::vector<std::uint8_t>& code = r->compiled->codes[0]->code;
  const std::string path = ::testing::TempDir() + "pld_joined_" + std::to_string(::getpid()) + ".spv";
  std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(code.data()), std::streamsize(code.size()));
  EXPECT_EQ(std::system((std::string(PLD_SPIRV_VAL) + " --target-env vulkan1.3 --scalar-block-layout " + path).c_str()), 0);
  std::remove(path.c_str());
  std::vector<std::uint32_t> w(code.size() / 4);
  std::memcpy(w.data(), code.data(), w.size() * 4);
  Fault why;
  auto m = parse(w, why, true);
  EXPECT_TRUE(m) << why.what;
  return m;
}

TEST(ShadercEdits, WhatTheEngineTellsAMatterMovesItsTextures) {
  // The body's place lies between the author's numbers and the handles, which each lie on 8 bytes.
  bool together = false;
  std::uint32_t words = 0;
  const auto m = shipped_of(client(), R"(import palladion.shader;
struct E : IMatter {
    struct Params { float many[137]; Tex2D one, two; int2 to; };
    static Matter at(Params p, InsidePoint at, uint seed) {
        const float3 a = p.one.Load(int3(p.to, 0)).rgb, b = p.two.Load(int3(p.to, 0)).rgb;
        return Matter(lerp(a, b, frac(at.place.x)) * p.many[EDIT > 1.0 ? 136 : 0]);
    }
};
)", &wire::CompileT::matter, together, &words);
  ASSERT_TRUE(m);
  EXPECT_TRUE(together);
  std::map<std::uint32_t, std::set<std::uint32_t>> lie;
  for (const Instruction& i : m->instructions)
    if (const auto o = m->operands(i); i.op == 72 && o[2] == 35) lie[o[0]].insert(o[3]);  // OpMemberDecorate, Offset
  std::string far;  // where the last two of a struct that reaches so far lie
  for (const auto& [_, at] : lie)
    if (*at.rbegin() > 500) far += std::to_string(*std::next(at.rbegin())) + " " + std::to_string(*at.rbegin()) + "\n";
  EXPECT_GE(words, 139u + 12u);
  const std::uint32_t handles = 4 * (words + words % 2);
  EXPECT_EQ(far, std::to_string(handles) + " " + std::to_string(handles + 8) + "\n");
}

TEST(ShadercEdits, AShadersOwnVariableBeginsOnceForAThread) {
  // What the type leaves in one is there when it is asked again, in a kernel put together as in one compiled whole.
  bool together = false;
  const auto m = shipped_of(client(), R"(import palladion.shader;
static uint count = 4242u;
struct E : IPaint {
    struct Params { float x; };
    static const uint reads = 0;
    static float4 eval(Params p, PaintPoint at, uint seed) { count += 3u; return float4(float3(frac(float(count) * 0.1 * EDIT)), 1.0) * p.x; }
};
)", &wire::CompileT::paint, together);
  ASSERT_TRUE(m);
  EXPECT_TRUE(together);
  std::uint32_t function = 0, begins = 0;
  for (const Instruction& i : m->instructions) {
    if (i.op == 54) function = i.result;
    if (i.op != 62 || m->constants[m->operands(i)[1]] != std::vector<std::uint32_t>{4242}) continue;  // OpStore
    ++begins;
    EXPECT_EQ(function, m->entry);
  }
  EXPECT_EQ(begins, 1u);
}

TEST(ShadercEdits, AVariableCalledAsOneOfTheEnginesIsAnother) {
  // palladion.space keeps what a march has told in one of this name.
  bool together = true;
  const auto m = shipped_of(client(), R"(import palladion.space;
static uint gTold = 4242u;
struct E : IAlongRay {
    struct Params { float3 ink; };
    static Along eval(Params p, Ray ray, uint seed) {
        March m = march(ray.inBall(0.0, 1.0), 16);
        for (int i = 0; i < 16 && m.goes; ++i) {
            gTold += 1u;
            m.add(p.ink * float(gTold & 7u), EDIT);
        }
        return m.along;
    }
};
)", &wire::CompileT::space, together);
  ASSERT_TRUE(m);
  EXPECT_FALSE(together) << "and the kernel is compiled whole";
}

TEST(ShadercEdits, WhatIsWrongInALongFileIsToldAtOnce) {
  // The work begun on the short text is given up with all that it began, and the answer doesn't wait for its end.
  std::string others;
  for (int k = 0; k < 60; ++k) others += "float other" + std::to_string(k) + "(float a, float b) { return lerp(a, b, 0.5) * smoothstep(0.1, 0.9, a); }\n";
  const std::string slow = "float slow(float x) { [ForceUnroll] for (int k = 0; k < 400; ++k) x = x * x + frac(sin(x * float(k)) * 43758.5); return x; }\n";
  const auto took = [&](const std::string& text) {
    const auto from = std::chrono::steady_clock::now();
    const std::string says = compiled_says(text);
    return std::pair(std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count(), says);
  };
  const auto [well, none] = took(effect("return c * slow(p.x);", "float x;", others + slow));
  const auto [wrong, says] = took(effect("return c * slow(p.x);", "float x;", others + "float bad(float a) { return a * q; }\n" + slow));
  EXPECT_EQ(says, "look.slang:62: undefined identifier 'q'\n");
  EXPECT_LT(wrong, 0.5 * well) << well;
}

TEST(ShadercEdits, MetalsTextAskedForAloneIsTheSame) {
  const auto metal = [](const wire::CompiledT& c) {
    std::vector<std::tuple<std::string, bool, std::vector<std::uint8_t>>> all;
    for (const auto* of : {&c.codes, &c.places})
      for (const auto& k : *of)
        if (k->metal) all.emplace_back(k->kernel.empty() ? c.kernel : k->kernel, of == &c.places, k->code);
    return all;
  };
  // And of two that say that they are asked once, which have the kernel for first answers alone.
  std::vector<edits::Sample> all = edits::samples();
  std::vector<std::string> once;
  for (const edits::Sample& s : all)
    if (s.kind == &wire::CompileT::material) once.push_back(std::regex_replace(std::string(s.text), std::regex("reads = 0"), "reads = kAskedOnce"));
  ASSERT_EQ(once.size(), 2u);
  once.push_back(std::regex_replace(once[0], std::regex("reads = kAskedOnce"), "kReadsOnce = kAskedOnce;\n    static const uint reads = kReadsOnce"));  // by another name
  for (const std::string& text : once) all.push_back({"asked once", text.c_str(), &wire::CompileT::material, 0, 0});
  for (const edits::Sample& s : all) {
    auto both = edits::edited(s, 5, true), alone = edits::edited(s, 5, true);
    alone.compile->spirv = false;
    const auto a = client().ask(both), b = client().ask(alone);
    ASSERT_EQ(said(a->compiled->messages), "") << s.name;
    EXPECT_FALSE(metal(*a->compiled).empty()) << s.name;
    EXPECT_EQ(metal(*a->compiled), metal(*b->compiled)) << s.name;
    EXPECT_EQ(metal(*b->compiled).size(), b->compiled->codes.size() + b->compiled->places.size()) << s.name;
    std::multiset<std::string> of_spirv, of_metal;
    for (const auto& k : a->compiled->codes) (k->metal ? of_metal : of_spirv).insert(k->kernel);
    EXPECT_EQ(of_spirv, of_metal) << s.name;
    if (s.name == std::string("asked once")) EXPECT_EQ(of_spirv.size(), 1u);
  }
}

TEST(ShadercEdits, AFileOfManyShadersIsCheckedWhole) {
  // The kernels are made from what the type names, and what is wrong elsewhere is told as ever.
  std::string others;
  for (int k = 0; k < 60; ++k) others += "float other" + std::to_string(k) + "(float a, float b) { return lerp(a, b, 0.5) * smoothstep(0.1, 0.9, a); }\n";
  const std::string one = "float mine(float a) { return a * 0.5; }\n", long_one = effect("return c * mine(p.x);", "float x;", others + one), short_one = effect("return c * mine(p.x);", "float x;", std::string(60, '\n') + one);
  const auto a = client().ask(compile(long_one, "E")), b = client().ask(compile(short_one, "E"));
  ASSERT_EQ(said(a->compiled->messages), "");
  ASSERT_FALSE(a->compiled->codes.empty());
  EXPECT_EQ(a->compiled->codes[0]->code, b->compiled->codes[0]->code);
  EXPECT_EQ(a->compiled->line, b->compiled->line);
  const std::string wrong = effect("return c * mine(p.x);", "float x;", others + "float bad(float a) { return a * q; }\n" + one);
  EXPECT_EQ(compiled_says(wrong), "look.slang:62: undefined identifier 'q'\n");
  // What it names by another name than a call's is there: a struct through an alias, a function through an extension.
  EXPECT_EQ(compiled_says(effect("Two t; t.a = p.x; return c * t.sum();", "float x;", others + "struct One { float a; };\ntypealias Two = One;\nfloat twice(float a) { return a + a; }\nextension One { float sum() { return twice(a); } }\n")), "");
  // A fault that is met as the code is read, in a function it does name.
  const std::string deep = compiled_says(effect("return c * mine(p.x);", "float x;", others + "float mine(float a) { return a / 0.0 * float(int(a) / 0); }\n"));
  EXPECT_NE(deep.find("look.slang:62: "), deep.npos) << deep;
}

TEST(Shaderc, WhatOneClientWasAnsweredTheNextOneFinds) {
  namespace fs = std::filesystem;
  const fs::path dir = fs::path(::testing::TempDir()) / ("answers-" + std::to_string(::getpid()));
  fs::remove_all(dir), fs::create_directories(dir / "kept");
  struct Gone { fs::path at; ~Gone() { fs::remove_all(at); } } const gone{dir};
  const auto packed = [](wire::ReplyT r) {
    if (r.compiled) r.compiled->stages.clear(), r.compiled->processor = 0;  // how long it took
    flatbuffers::FlatBufferBuilder b;
    b.Finish(wire::Reply::Pack(b, &r));
    return std::string(reinterpret_cast<const char*>(b.GetBufferPointer()), b.GetSize());
  };
  const auto files = [&] {
    std::vector<fs::path> out;
    for (const auto& f : fs::directory_iterator(dir / "kept")) out.push_back(f.path());
    return out;
  };
  const wire::RequestT asks = compile(kLook, "Grade");
  std::string first, version;
  {
    Client one;
    one.keep_in((dir / "kept").string());
    first = packed(*one.ask(asks)), version = one.version();
    EXPECT_GT(one.process(), 0);
  }
  ASSERT_EQ(files().size(), 2u) << "the answer and the version";
  const auto next = [&](const wire::RequestT& q) {  // whether it asked its compiler, and the answer
    Client c;
    c.keep_in((dir / "kept").string());
    EXPECT_EQ(c.version(), version);
    std::string r = packed(*c.ask(q));
    return std::pair(c.process() > 0, std::move(r));
  };
  EXPECT_EQ(next(asks), std::pair(false, first));
  EXPECT_TRUE(next(compile(kLook + "// one more word\n", "Grade")).first);
  // One cut short is none, and is whole again after it.
  for (const fs::path& f : files()) fs::resize_file(f, fs::file_size(f) / 2);
  EXPECT_EQ(next(asks), std::pair(true, first));
  EXPECT_EQ(next(asks), std::pair(false, first));
  // What the machine had a part in is asked again.
  const std::size_t had = files().size();
  ::setenv("PLD_SHADERC_FAULT", "crash", 1);
  {
    Client c;
    c.keep_in((dir / "kept").string());
    EXPECT_EQ(c.ask(compile(kLook + "// and another\n", "Grade"))->ended, wire::Ended::Crashed);
  }
  ::unsetenv("PLD_SHADERC_FAULT");
  EXPECT_EQ(files().size(), had);
  // Another program's are not this one's.
  const fs::path other = dir / "another";
  std::ofstream(other) << "#!/bin/sh\nexit 1\n";
  fs::permissions(other, fs::perms::owner_all);
  Client none(other.string());
  none.keep_in((dir / "kept").string());
  EXPECT_THROW(none.ask(asks), std::runtime_error);
}

TEST(Shaderc, RequestsAreAnsweredSideBySide) {
  std::vector<std::thread> all;
  std::vector<std::string> says(12);
  for (std::size_t k = 0; k < says.size(); ++k)
    all.emplace_back([&, k] { says[k] = compiled_says(effect("return c * p.x * " + std::to_string(k) + ".0" + (k % 3 ? "" : " + q") + ";")); });
  for (auto& t : all) t.join();
  for (std::size_t k = 0; k < says.size(); ++k) EXPECT_EQ(says[k], k % 3 ? "" : "look.slang:5: undefined identifier 'q'\n") << k;
}

}  // namespace
