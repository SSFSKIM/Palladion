// Shaders as an author edits them, one of each kind that costs the compiler something of its own: what edit_times.cpp times and
// shaderc_test.cpp holds to a bound. `edited` gives each text another number in its code, so that no answer is one that was kept.
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "palladion/shaderc/client.h"

namespace palladion::shaderc::edits {

struct Sample {
  const char* name;
  const char* text;  // EDIT is a number
  bool wire::CompileT::* kind = nullptr;  // null: an effect's or a filter's
  std::uint32_t next = 0, first = 0;      // the words that an edit makes, and the first of its kind with the engine's part (made(), shaderc_test)
};

inline const std::vector<Sample>& samples() {
  static const std::vector<Sample> all = {
      {"a small effect", R"(import palladion.shader;
struct E : IFrameEffect {
    struct Params { float strength; [Color] float3 ink; float grain; };
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) {
        const float d = saturate(dot(at.position, at.position) * EDIT * p.strength);
        const float n = random(seed, 0, int3(int2(floor(at.position / 0.02)), 0)) - 0.5;
        return float4(lerp(c.rgb, p.ink, d * d) * (1.0 + n * p.grain), c.a);
    }
};
)", nullptr, 3650, 3650},
      {"a data texel", R"(import palladion.shader;
struct E : IDataTexel {
    typealias Texel = float4;
    struct Params { float x; };
    static float4 eval(Params p, uint2 texel, uint2 size, uint seed) {
        const float2 at = (float2(texel) + 0.5) / float2(size) * 8.0;
        const float hills = noise(seed, float3(at, 0.0), 8.0 / float(size.x), 5);
        return float4(hills * p.x * EDIT, frac(at), 1.0);
    }
};
)", &wire::CompileT::texel, 7500, 7500},
      {"a paint", R"(import palladion.shader;
struct E : IPaint {
    struct Params { float x; [Color] float3 ink; };
    static const uint reads = 0;
    static float4 eval(Params p, PaintPoint at, uint seed) {
        const float2 q = at.position * 4.0 * EDIT;
        const float line = lerp(0.5, step(0.5, frac(q.x)), resolved(0.25, at.step));
        const float3 c = p.ink * line * (0.9 + 0.1 * random(seed, 1u, int3(int2(floor(q)), 0)));
        return float4(encoded(c), 1.0) * p.x;
    }
};
)", &wire::CompileT::paint, 5500, 9800},
      {"a surface material", R"(import palladion.shader;
struct E : ISurfaceMaterial {
    struct Params { float x; [Color] float3 light, dark; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float veins = at.noise(6.0 * EDIT * p.x, 5);
        const float3 c = lerp(p.dark, p.light, smoothstep(0.3, 0.7, veins));
        return metalRough(c, 0.0, 0.35 + 0.3 * veins);
    }
};
)", &wire::CompileT::material, 16600, 63000},
      {"painted marks", R"(import palladion.shader;
struct E : ILitAtPlace {
    struct Params { float x; [Color] float3 ink, shade; };
    static const uint reads = 0, lamps = 1;
    static float3 middle(Params p, float3 at) { return (floor(at / p.x) + 0.5 * EDIT) * p.x; }
    static LightPlace place(Params p, PlacePoint at) { return { ontoSurface(at, middle(p, at.own), p.x), at.normal, 0.05 }; }
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const float3 to = at.own - middle(p, at.own);
        const Amount s = 0.2 + 0.8 * light.lamps[0].lit - 0.3 * (1.0 - light.open);
        const float in_mark = smoothstep(0.5, 0.4, length(to) / p.x);
        return shown(tones(s, 0.1, p.shade, p.ink, 0.8, 1.2, float4(0.1, 0.4, 0.6, 0.9), 0.5) * in_mark + light.rest * 0.1);
    }
};
)", &wire::CompileT::material, 18300, 42100},
      {"a matter", R"(import palladion.shader;
struct E : IMatter {
    struct Params { float x; [Color] float3 iron, rust; };
    static Matter at(Params p, InsidePoint at, uint seed) {
        const float edge = 0.02 * p.x * EDIT * (0.6 + 0.8 * noise(seed, 20.0 * at.place, 20.0 * at.width, 4));
        return Matter(lerp(p.rust, p.iron, smoothstep(0.8 * edge, 1.2 * edge, at.depth)));
    }
};
)", &wire::CompileT::matter, 12750, 59000},
      {"a formula along a ray", R"(import palladion.space;
struct E : IAlongRay {
    struct Params { float x; [Color] float3 ink; };
    static Along eval(Params p, Ray ray, uint seed) {
        const Ray in = ray.inBall(0.0, 0.8 * EDIT);
        if (in.empty) return Along();
        const float left = exp(-p.x * (in.far - in.near));
        return Along(p.ink * (1.0 - left), left);
    }
};
)", &wire::CompileT::space, 7600, 87200},
      {"a march of noise", R"(import palladion.space;
struct E : IAlongRay {
    struct Params { float x; [Color] float3 ink; };
    static Along eval(Params p, Ray ray, uint seed) {
        March m = march(ray.inBall(0.0, 1.0), 64);
        for (int i = 0; i < 64 && m.goes; ++i) {
            const float thick = p.x * max(noise(seed, 3.0 * EDIT * m.place, 3.0 * m.width, 4), 0.0);
            m.add(thick * p.ink, thick);
        }
        return m.along;
    }
};
)", &wire::CompileT::space, 23900, 23900},
      // cpp/render/source/tests/materials_test.cpp's, by which the 53rd landing saw the compiler take twice its time.
      {"mist three ways", R"(import palladion.space;
struct E : IAlongRay {
    struct Params { float3 ink; float thick, cut; bool walks, parts; };
    static Along eval(Params p, Ray ray, uint seed) {
        const Ray in = ray.inBox(float3(-9.0, -9.0, p.cut), 9.0 * EDIT);
        if (p.parts) {
            const float middle = 0.4 * in.near + 0.6 * in.far;
            March a = march(in.within(in.near, middle), 32), b;
            for (int i = 0; i < 32 && a.goes; ++i) a.add(2.0 * p.ink * p.thick, p.thick);
            b = march(in.within(middle, in.far), 32);
            for (int i = 0; i < 32 && b.goes; ++i) b.add(2.0 * p.ink * p.thick, p.thick);
            const Along all = a.along.over(b.along);
            return Along(0.5 * all.light, all.through);
        }
        if (p.walks) {
            March m = march(in, 64);
            for (int i = 0; i < 64 && m.goes; ++i) m.add(p.ink * p.thick, p.thick);
            return m.along;
        }
        if (in.empty) return Along();
        const float left = exp(-p.thick * (in.far - in.near));
        return Along(p.ink * (1.0 - left), left);
    }
};
)", &wire::CompileT::space, 23300, 23300},
  };
  return all;
}

inline wire::RequestT edited(const Sample& s, int edit, bool metal) {
  std::string text = s.text;
  for (std::size_t at; (at = text.find("EDIT")) != text.npos;) text.replace(at, 4, std::to_string(1.0 + 0.0001 * (edit + 1)));
  wire::RequestT q;
  q.compile = std::make_unique<wire::CompileT>();
  q.compile->files.push_back(std::make_unique<wire::FileT>());
  q.compile->files[0]->path = "edit.slang", q.compile->files[0]->text = std::move(text);
  q.compile->type_name = "E", q.compile->metal = metal, q.compile->frame_height = 8, q.compile->seed = 77;
  if (s.kind) (*q.compile).*(s.kind) = true;
  return q;
}

/// How much SPIR-V came of all the stages of a compile, in words: what the time hangs on, and the same on every machine.
inline std::uint32_t made(const wire::CompiledT& c) {
  std::uint32_t all = 0;
  for (const auto& s : c.stages) all += s->words;
  return all;
}

/// The trial of what came of it, on one moment whose numbers are all the bits of `word`.
inline wire::RequestT tried(const wire::CompiledT& c, std::uint32_t word) {
  wire::RequestT q;
  q.check = std::make_unique<wire::CheckT>();
  wire::CheckT& k = *q.check;
  k.examined = c.examined, k.examined_place = c.examined_place, k.passes = c.passes;
  k.point = c.point, k.format = c.format, k.reads = c.reads, k.lamps = c.lamps, k.operations = c.operations;
  k.type_file = "edit.slang", k.type_name = "E", k.type_line = 2;
  k.width = 640, k.height = 360, k.seed = 7, k.frame_height = 8;
  auto given = std::make_unique<wire::CheckValuesT>();
  for (const auto& f : c.fields) {
    if (f->name.find('.') != f->name.npos) continue;  // the engine's own, which the build takes out too
    k.fields.push_back(std::make_unique<wire::FieldT>(*f));
    given->words.resize(given->words.size() + f->size * f->elements, f->type == 3 ? 1 : word);
  }
  if (c.point == 7) given->inside = {2, 0, 0, 0, 0, 0, 0}, given->places = {0.1f, 0.5f, 0, 0.5f, -1, 0, 0, 0, 0.6f, 0.2f, 0.9f, 0.1f};
  if (c.point == 6) k.box = {-1, -1, -1, 1, 1, 1};
  k.scene.push_back(std::move(given));
  return q;
}

}  // namespace palladion::shaderc::edits
