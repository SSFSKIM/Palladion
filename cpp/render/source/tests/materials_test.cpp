// A surface's material by an author's shader (C12 N6, M7), drawn through the loop as a film is: one that gives what the
// surface had is the picture without it, and each part of the point it is given is what the interface says.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <numbers>
#include <optional>
#include <string>
#include <vector>

#include "block_build.h"
#include "palladion/daemon/jobs/build.h"
#include "palladion/eval/shader_says.h"
#include "palladion/gpu/testkit.h"
#include "palladion/ir/light_colour.h"
#include "palladion/scene/frame_program.h"
#include "drawn_frames.h"
#include "scene_build.h"
#include "shader_stage.h"
#include "table_build.h"

namespace palladion::render::source::test {
namespace {

using P = schema::PropertyId;
using At = schema::ShaderPoint;
using U = std::uint32_t;
using eval::test::constant;
using eval::test::Kind;
using Surface = schema::SurfaceT;

constexpr U kWide = 160, kHigh = 90;
constexpr double kCamera = 7;  // its height over the scene's middle

// Same is a material of constants. Told is that too, wherever every part of the point holds what it should of a surface that
// `turn`, `size` and `at` place; elsewhere it is bright. That is so in a picture: the light that things send on asks a shader
// without one (eval sent_light.h), so what wears this sends none.
const std::string kLook = R"(import palladion.shader;
struct Same : ISurfaceMaterial {
    struct Params { float3 base; float metal, rough; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) { return metalRough(p.base, p.metal, p.rough); }
};
// Finer than any pixel, and dear by what its loop may take.
struct Gravel : ISurfaceMaterial {
    struct Params { float none; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) {
        float2 q = at.own.xy;
        for (uint k = 0u; k < 512u && float(k) < p.none; ++k) q += 0.001 * sin(q.yx);
        return metalRough(frac(sin(dot(floor(q * 90.0), float2(12.9898, 78.233))) * 43758.5453) < 0.5 ? 0.1 : 0.7, 0.0, 0.8);
    }
};
struct Ruled : ISurfaceMaterial {
    struct Params { Formula1<float3> rule; float rough; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) { return metalRough(p.rule.at(at.own.x), 0.0, p.rough); }
};
struct Told : ISurfaceMaterial {
    struct Params { float rough; float3 base; float metal; float2 turn; float3 at; float size, eye; bool formula; };
    static const uint reads = kReadsUv | kAskedOnce;  // another place of a pixel may lie past the fold or the border
    static float3 placed(Params p, float3 q) { return float3(p.turn.x * q.x - p.turn.y * q.y, p.turn.y * q.x + p.turn.x * q.y, q.z) * p.size; }
    static bool near(float3 a, float3 b, float off) { return all(abs(a - b) <= off); }
    // Whether the normal leans back from where the height rises, as much as it rises from pixel to pixel.
    static bool leans(MaterialPoint at, SpreadNormal n, float2 rise) {
        const float3 slope = at.normal - n.direction / dot(n.direction, at.normal);
        return all(abs(float2(dot(slope, at.positionX), dot(slope, at.positionY)) * (at.front ? 1.0 : -1.0) - rise) < 1e-3);
    }
    static Material eval(Params p, MaterialPoint at) {
        // `own` is held to its triangle, and a pixel's place in the picture may lie past a small one's edge.
        bool good = near(at.position, placed(p, at.own) + p.at, 2e-4 + length(at.positionX) + length(at.positionY));
        good = good && near(at.positionX, placed(p, at.ownX), 2e-3) && near(at.positionY, placed(p, at.ownY), 2e-3);
        good = good && near(at.toEye, normalize(float3(0.0, 0.0, p.eye) - at.position), 1e-3);
        good = good && dot(at.flatNormal, at.toEye) >= 0.0 && abs(length(at.normal) - 1.0) < 1e-3 && dot(at.normal, at.flatNormal) > 0.8;
        // The change to the next pixel lies in the triangle's plane, and goes right and down in the picture.
        good = good && abs(dot(at.positionX, at.flatNormal)) < 1e-3 && abs(dot(at.positionY, at.flatNormal)) < 1e-3;
        good = good && at.positionX.x > 0.0 && at.positionY.y < 0.0;
        // Both kinds of surface have u and v as their own x and y, told by a scale.
        good = good && near(float3(at.uv * 4.0 - 2.0, 0.0), float3(at.own.xy, 0.0), 2e-3);
        // (Along the card's fold a pixel's surface leans as its two triangles do together.)
        good = good && near(float3(at.uvX * 4.0, 0.0), float3(at.ownX.xy, 0.0), 4e-3 + 0.1 * length(at.ownX));
        good = good && near(float3(at.uvY * 4.0, 0.0), float3(at.ownY.xy, 0.0), 4e-3 + 0.1 * length(at.ownY));
        const float2 rise = float2(dot(float3(0.3, -0.2, 0.0), at.ownX), dot(float3(0.3, -0.2, 0.0), at.ownY));
        good = good && leans(at, at.raised(Amount(0.0, rise)), rise);
        // The noise of the surface's own space, and the normal of what such a noise raises.
        const float3 often = float3(3.0, 1.5, 3.0), moved = float3(0.2, 0.0, 7.0), q = often * at.own + moved;
        const float wide = max(length(often * at.ownX), length(often * at.ownY)), e = 0.01;
        good = good && abs(at.noise(often, 4, moved, 9u) - noise(9u, q, wide, 4)) < 1e-4;
        float3 up = 0.0;
        for (int k = 0; k < 3; ++k) {
            const float3 way = e * float3(int3(k == 0, k == 1, k == 2));
            up[k] = 0.05 * often[k] * (noise(9u, q + way, wide, 4) - noise(9u, q - way, wide, 4)) / (2.0 * e);
        }
        const SpreadNormal n = at.uneven(often, 0.05, 4, moved, 9u);
        good = good && leans(at, n, float2(dot(up, at.ownX), dot(up, at.ownY)));
        good = good && n.spread >= 0.0 && at.uneven(200.0, 0.001, 3).spread > at.uneven(200.0, 0.0005, 3).spread;
        return good ? metalRough(p.base, p.metal, p.rough) : metalRough(float3(1.0, 0.0, 1.0), 0.0, 1.0).emitting(20.0);
    }
};
// Bright wherever something of a point is wrong that holds from wherever it is seen: with all the light it is asked about from other things too.
struct Anywhere : ISurfaceMaterial {
    typealias Params = Told.Params;
    static const uint reads = kReadsUv;
    static bool near(float3 a, float3 b, float off) { return all(abs(a - b) <= off); }
    static Material eval(Params p, MaterialPoint at) {
        bool good = near(at.position, Told::placed(p, at.own) + p.at, 1e-3) && at.steps == 1024.0;
        // Written in halves of the longest: and where a plane is seen from its edge that is many metres.
        good = good && near(at.positionX * at.steps, Told::placed(p, at.ownX) * at.steps, 2e-3 * (1.0 + at.pixel) + 1e-3 * length(at.positionX) * at.steps);
        good = good && near(at.positionY * at.steps, Told::placed(p, at.ownY) * at.steps, 2e-3 * (1.0 + at.pixel) + 1e-3 * length(at.positionY) * at.steps);
        good = good && dot(at.flatNormal, at.toEye) >= -1e-3 && abs(length(at.toEye) - 1.0) < 1e-3 && dot(at.normal, at.flatNormal) > 0.8;
        good = good && abs(dot(at.positionX, at.flatNormal)) <= 1e-3 * length(at.positionX) + 1e-7 && at.pixel > 0.0 && at.frame > 0.0;
        good = good && near(float3(at.uv * 4.0 - 2.0, 0.0), float3(at.own.xy, 0.0), 2e-3);
        good = good && near(float3(at.uvX * 4.0, 0.0) * at.steps, float3(at.ownX.xy, 0.0) * at.steps, 4e-3 + 0.01 * length(at.ownX) * at.steps);
        return good ? metalRough(p.base, p.metal, p.rough) : metalRough(float3(1.0, 0.0, 1.0), 0.0, 1.0).emitting(2000.0);
    }
};
// The skin of a block has one colour and where it is cut open another, `flesh` or the colour that the block's inside was given,
// wherever a point there lies as `turn`, `size` and `at` place it, on the cutter's plane.
struct Open : ISurfaceMaterial {
    struct Params { float3 skin, flesh; float rough; float2 turn; float3 at; float size; float3 on, out; bool given, moves; };
    static const uint reads = kReadsUv | kReadsUv2;
    static float3 placed(Params p, float3 q) { return float3(p.turn.x * q.x - p.turn.y * q.y, p.turn.y * q.x + p.turn.x * q.y, q.z) * p.size; }
    static bool near(float3 a, float3 b, float off) { return all(abs(a - b) <= off); }
    static Material eval(Params p, MaterialPoint at) {
        const float over = dot(at.position - p.on, p.out), pixel = length(at.positionX) + length(at.positionY);
        bool good = near(at.positionX, placed(p, at.ownX), 2e-3) && near(at.positionY, placed(p, at.ownY), 2e-3);
        good = good && (p.moves || near(at.position, placed(p, at.own) + p.at, 2e-4 + pixel));
        if (!at.cut) return good && !at.insideGiven && (p.moves || over < 1e-3 + pixel) ? metalRough(p.skin, 0.0, p.rough) : metalRough(float3(1.0, 0.0, 1.0), 0.0, 1.0).emitting(20.0);
        good = good && (p.moves || abs(over) < 2e-3) && near(at.normal, p.out, 1e-3) && near(at.flatNormal, p.out, 1e-3) && at.front;
        good = good && all(abs(at.own) <= float3(1.0, 0.7, 0.5) + 1e-3 + pixel / p.size);  // a place of its pixel may lie past its border
        good = good && all(at.uv == 0.0) && all(at.uvX == 0.0) && all(at.uv2 == 0.0) && at.tangent.w == 0.0 && at.insideGiven == p.given;
        return good ? metalRough(p.given ? at.base : p.flesh, 0.0, p.rough) : metalRough(float3(1.0, 0.0, 1.0), 0.0, 1.0).emitting(20.0);
    }
};
// `ink`, wherever all that it is told of the light holds: of a sun it names, of one that gives none, and of a third.
struct Painter : IPaintedSurface {
    struct Params { float3 ink; float3 sun, other; float lux, less; };
    static const uint reads = kAskedOnce;  // what it is told of the light is right at the point alone
    static const uint lamps = 2u;
    static bool near(float a, float b, float off) { return abs(a - b) <= off; }
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const ArrivingLamp sun = light.lamps[0], dark = light.lamps[1];
        const float white = p.lux / 3.14159265, falls = max(dot(at.normal, p.sun), 0.0), beside = max(dot(at.normal, p.other), 0.0);
        bool good = all(abs(sun.toLamp - p.sun) < 1e-3) && near(sun.facing.value, dot(at.normal, p.sun), 2e-3) && near(sun.facing.slope.x, dot(at.normalX, p.sun), 2e-3);
        good = good && near(sun.light.x, white, 0.01 * white) && near(sun.light.z, white, 0.01 * white) && sun.arrives.value == 1.0 && near(sun.lit.value, falls, 2e-3);
        good = good && dark.arrives.value == 0.0 && dark.light.x == 0.0;
        good = good && near(light.rest.y, p.less / 3.14159265 * beside, 0.01 * white) && near(light.together.value, falls + beside * p.less / p.lux, 5e-3);
        good = good && near(light.open.value, 1.0, 1e-3) && light.highlight.x >= 0.0 && light.highlight.x < 1e4;
        good = good && near(light.unshaded.y, p.less / 3.14159265, 0.01 * white);
        const float mirrors = dot(light.highlight, float3(0.2126, 0.7152, 0.0722)) / white;
        good = good && mirrors > 0.0 && near(light.shine.value, mirrors, 1e-3 + 0.01 * mirrors);
        // Its place's own ways stand before the light in what it is told.
        good = good && dot(at.ownX, at.ownX) > 0.0 && dot(at.ownY, at.ownY) > 0.0;
        return good ? shown(p.ink) : shown(float3(1.0, 0.0, 1.0));
    }
};
struct Veil : ISurfaceMaterial {
    struct Params { float3 base; float metal, rough, share; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) { return metalRough(p.base, p.metal, p.rough).withOpacity(p.share); }
};
struct Flat : IPaintedSurface {
    struct Params { float3 ink; float share; };
    static const uint reads = 0u;
    static const uint lamps = 0u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) { return shown(p.ink).withOpacity(p.share); }
};
// The same of what arrives at it, by a surface that lets no light through and by one that could.
struct Reached : IPaintedSurface {
    struct Params { float none; };
    static const uint reads = 0u;
    static const uint lamps = 0u;
    static float3 seen(Arriving light) { return float3(light.together.value, light.open.value, 0.2); }
    static Answer eval(Params p, MaterialPoint at, Arriving light) { return shown(seen(light)); }
};
struct ReachedThrough : IPaintedSurface {
    struct Params { float none; };
    static const uint reads = 0u;
    static const uint lamps = 0u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) { return shown(Reached.seen(light)).withOpacity(1.0); }
};
// Red without the lamp and green with it; blue where it is seen in part.
struct Halves : IPaintedSurface {
    struct Params { float least; };
    static const uint reads = 0u;
    static const uint lamps = 1u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const float some = step(light.lamps[0].arrives, p.least, 0.0), all = step(light.lamps[0].arrives, 1.0 - p.least, 0.0);
        return shown(float3(1.0 - some, all, some - all));
    }
};
// Green before a lamp that shines the other way.
struct Behind : IPaintedSurface {
    struct Params { float least; };
    static const uint reads = 0u;
    static const uint lamps = 1u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const ArrivingLamp panel = light.lamps[0];
        return panel.arrives.value == 0.0 && panel.facing.value > p.least && panel.light.x == 0.0 ? shown(float3(0.0, 1.0, 0.0)) : shown(float3(1.0, 0.0, 1.0));
    }
};
// Marks of a brush: each is told the light at its own middle. How much of it arrives, and two numbers that are the mark's own.
struct Marks : ILitAtPlace {
    struct Params { float size; float least; float salt; };
    static const uint reads = 0u;
    static const uint lamps = 1u;
    static LightPlace place(Params p, PlacePoint at) {
        LightPlace o;
        o.own = float3((floor(at.own.xy / p.size) + 0.5) * p.size, 0.0), o.normal = float3(0.0, 0.0, 1.0), o.clear = 0.3;
        return o;
    }
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const int3 cell = int3(int2(floor(at.own.xy / p.size)), int(p.salt));
        const ArrivingLamp sun = light.lamps[0];
        const bool still = all(sun.arrives.slope == 0.0) && all(sun.facing.slope == 0.0) && sun.facing.value > p.least;
        return shown(still ? float3(sun.arrives.value, 0.1 + 0.8 * random(1u, 0, cell), 0.1 + 0.8 * random(1u, 1, cell)) : float3(1.0, 0.0, 1.0));
    }
};
// On a spinning plane the normal in the copy's own space stays +Z.
struct Rolling : ILitAtPlace {
    struct Params { float tolerance; };
    static const uint reads = 0u;
    static const uint lamps = 1u;
    static LightPlace place(Params p, PlacePoint at) {
        LightPlace o;
        o.own = 0.0, o.clear = 0.0;
        o.normal = length(at.normal.xy) < p.tolerance ? at.normal : -at.normal;
        return o;
    }
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        return shown(light.lamps[0].facing.value > 0.5 ? float3(0.0, 1.0, 1.0) : float3(1.0, 0.0, 1.0));
    }
};
// Under a turning lamp the mark is shown red or green, never a mixture of the two.
struct Compass : ILitAtPlace {
    struct Params { float threshold; };
    static const uint reads = 0u;
    static const uint lamps = 1u;
    static LightPlace place(Params p, PlacePoint at) {
        LightPlace o;
        o.own = 0.0, o.normal = float3(0.0, 0.0, 1.0), o.clear = 0.0;
        return o;
    }
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        return shown(light.lamps[0].facing.value > p.threshold ? float3(1.0, 0.0, 1.0) : float3(0.0, 1.0, 1.0));
    }
};
// The same, whose numbers are in a row of a long table; which row, a texture of numbers says.
struct MarksOfTables : ILitAtPlace {
    struct Params { float4 rows[240]; Tex2D which; float salt; };
    static const uint reads = 0u;
    static const uint lamps = 1u;
    static float4 row(Params p, float3 own) { return p.rows[int(p.which.Load(int3(17, 2, 0)).x) + (int(floor(own.x * 8.0)) & 3)]; }
    static LightPlace place(Params p, PlacePoint at) {
        const float4 e = row(p, at.own);
        LightPlace o;
        o.own = float3((floor(at.own.xy / e.x) + 0.5) * e.x, 0.0), o.normal = float3(0.0, 0.0, 1.0), o.clear = e.z;
        return o;
    }
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const float4 e = row(p, at.own);
        Marks.Params of;
        of.size = e.x, of.least = e.y, of.salt = p.salt;
        return Marks::eval(of, at, light);
    }
};
// How much of the light from all round is not hidden; blue where none of it is told.
struct AllRound : IPaintedSurface {
    struct Params { float none; };
    static const uint reads = 0u;
    static const uint lamps = 0u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        return shown(light.around.y > 0.0 ? float3(light.open.value, 0.0, 0.0) : float3(0.0, 0.0, 1.0));
    }
};
struct Glows : IPaintedSurface {
    struct Params { float3 light; };
    static const uint reads = 0u;
    static const uint lamps = 0u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) { return asLight(p.light); }
};
struct Shines : ISurfaceMaterial {
    struct Params { float3 light; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) { return Material::lightOnly(p.light); }
};
struct Stripes : ISurfaceMaterial {
    struct Params { float3 base; Tex2D paper; Sampler s; float amount; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        return metalRough(p.base * lerp(1.0, at.sample(p.paper, p.s).x, p.amount), 0.0, 0.5).occluded(0.7);
    }
};
// A picture, brighter upwards, that lies upright over (u, v).
struct Ramp : IDataTexel {
    struct Params { float none; };
    typealias Texel = float;
    static float eval(Params p, uint2 xy, uint2 extent, uint seed) { return 1.0 - (float(xy.y) + 0.5) / float(extent.y); }
};
struct Upright : IPaintedSurface {
    struct Params { Tex2D ramp; Sampler s; };
    static const uint reads = kReadsUv;
    static const uint lamps = 0;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const float2 uv = at.uv;
        const bool inside = all(uv > 0.1) && all(uv < 0.9);
        return shown(!inside ? float3(0.0, 0.0, 1.0) : abs(at.sample(p.ramp, p.s).x - uv.y) < 0.05 ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0));
    }
};
// Tells whether the colour and the value of its mesh's vertices are the ones that `card_mesh` gives them.
struct Vertices : ISurfaceMaterial {
    struct Params { float3 base; };
    static const uint reads = kReadsColor | kReadsValue;
    static Material eval(Params p, MaterialPoint at) {
        const float2 uv = at.own.xy / 4.0 + 0.5;
        // A colour is of 8 bits, linear between the corners.
        const bool good = all(abs(at.color - float4(uv, 0.5, 1.0)) < 6e-3) && abs(at.value - (3.0 * at.own.x - at.own.y)) < 0.02;
        return good ? metalRough(p.base, 0.0, 0.6) : metalRough(float3(1.0, 0.0, 1.0), 0.0, 1.0).emitting(20.0);
    }
};
// Tells whether its pattern lies where its mesh says (AMaterialsPatternGoesAlongWithWhatFlows), and whether the ways across a pixel go along there: as a
// surface's, and as a painted one's, whose points are written down before it is asked.
bool carried(MaterialPoint at) {
    const float3 x = float3(1.2, 1.6, 0.0), y = float3(-1.6, 1.2, 0.5);
    const float3 own = float3(7.0, -3.0, 1.0) + x * at.uv.x + y * at.uv.y, ownX = x * at.uvX.x + y * at.uvX.y, ownY = x * at.uvY.x + y * at.uvY.y;
    return length(at.own - own) < 1e-3 && length(at.ownX - ownX) < 0.01 * length(ownX) && length(at.ownY - ownY) < 0.01 * length(ownY);
}
struct Carried : ISurfaceMaterial {
    struct Params { float3 base; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) { return carried(at) ? metalRough(p.base, 0.0, 0.6) : metalRough(float3(1.0, 0.0, 1.0), 0.0, 1.0).emitting(20.0); }
};
struct CarriedPaint : IPaintedSurface {
    struct Params { float3 base; };
    static const uint reads = kReadsUv;
    static const uint lamps = 0u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) { return shown(carried(at) ? p.base : float3(1.0, 0.0, 1.0)); }
};
struct AnyPaint : IPaintedSurface {
    struct Params { float3 base; };
    static const uint reads = 0u;
    static const uint lamps = 0u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) { return shown(p.base); }
};
// Tells whether the hills' points at rest are where their u and v say, and change to the next pixel as those do, to `near` of it.
struct AtRest : ISurfaceMaterial {
    struct Params { float3 base; float near; float high; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float off = 1e-4 + p.near * (length(at.ownX) + length(at.ownY)) * at.steps;  // of the whole pixel, wherever in it it is asked
        bool good = all(abs(at.uv * 4.0 - 2.0 - at.own.xy) < 2e-3 + off) && abs(at.own.z - 0.2 * sin(3.0 * at.own.x) * sin(2.0 * at.own.y)) < p.high + off;
        good = good && all(abs(at.uvX * 4.0 - at.ownX.xy) < off) && all(abs(at.uvY * 4.0 - at.ownY.xy) < off);
        return good ? metalRough(p.base, 0.0, 0.6) : metalRough(float3(1.0, 0.0, 1.0), 0.0, 1.0).emitting(20.0);
    }
};
// Rings, squares and thin lines with hard edges; and what each pixel shows of them, worked out here at 256 places of it.
struct Board : IPaintedSurface {
    struct Params { float rings, cells, line; };
    static const uint reads = 0u;
    static const uint lamps = 0u;
    static float3 seen(Params p, float2 at) {
        const float r = length(at);
        float3 c = frac(r * p.rings) < 0.5 ? float3(0.9, 0.7, 0.2) : float3(0.05, 0.1, 0.3);
        const float2 cell = floor(at * p.cells);
        if (frac((cell.x + cell.y) * 0.5) > 0.25) c = c.zxy;
        if (abs(frac(at.x * 2.0 + at.y * 0.35) - 0.5) < p.line) c = 1.0;
        return c;
    }
    static Answer eval(Params p, MaterialPoint at, Arriving light) { return shown(seen(p, at.own.xy)); }
};
// A control for repeated points: ask for a fitted quantity with a zero coefficient so the engine writes the
// whole point. Unlike a materialPlace the first word then names the destination even at a second surface.
struct BoardWritten : IPaintedSurface {
    struct Params { float rings, cells, line, zero; };
    static const uint reads = 0u, lamps = 0u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const Board.Params q = { p.rings, p.cells, p.line };
        return shown(Board.seen(q, at.own.xy) + p.zero * light.together.value);
    }
};
// The same drawn from what the corners of a mesh hold; by one who asks for one place a pixel; and as each pixel shows it.
// Finer than any pixel, everywhere; and as dear, by what the compiler can tell of it, as a march of so many steps.
struct Grain : IPaintedSurface {
    struct Params { float none; };
    static const uint reads = 0u;
    static const uint lamps = 0u;
    static float3 seen(float2 at, float none) {
        for (uint k = 0u; k < 262144u && float(k) < none; ++k) at += 0.001 * sin(at.yx);
        const float2 c = floor(at * 900.0);
        return frac(sin(dot(c, float2(12.9898, 78.233))) * 43758.5453) < 0.5 ? 0.25 : 0.75;
    }
    static Answer eval(Params p, MaterialPoint at, Arriving light) { return shown(seen(at.own.xy, p.none)); }
};
struct GrainOnce : IPaintedSurface {
    struct Params { float none; };
    static const uint reads = kAskedOnce;
    static const uint lamps = 0u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) { return shown(Grain.seen(at.own.xy, p.none)); }
};
struct Contours : IPaintedSurface {
    struct Params { float bands, line; };
    static const uint reads = kReadsColor | kReadsValue;
    static const uint lamps = 0u;
    static float3 seen(Params p, float value, float4 color) {
        const float3 c = frac(color.x * p.bands + color.y) < 0.5 ? float3(0.9, 0.7, 0.2) : float3(0.05, 0.1, 0.3);
        return abs(frac(value) - 0.5) < p.line ? 1.0 : c;
    }
    static Answer eval(Params p, MaterialPoint at, Arriving light) { return shown(seen(p, at.value, at.color)); }
};
struct ContoursOnce : IPaintedSurface {
    struct Params { float bands, line; };
    static const uint reads = kReadsColor | kReadsValue | kAskedOnce;
    static const uint lamps = 0u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const Contours.Params q = { p.bands, p.line };
        return shown(Contours.seen(q, at.value, at.color));
    }
};
struct ContoursExactly : IPaintedSurface {
    struct Params { float bands, line; };
    static const uint reads = kReadsColor | kReadsValue | kAskedOnce;
    static const uint lamps = 0u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const Contours.Params q = { p.bands, p.line };
        float3 sum = 0.0;
        for (uint k = 0u; k < 256u; ++k) {
            const float2 way = (float2(k & 15u, k >> 4) + 0.5) / 16.0 - 0.5;
            sum += Contours.seen(q, at.value + at.valueX * way.x + at.valueY * way.y, at.color + at.colorX * way.x + at.colorY * way.y);
        }
        return shown(sum / 256.0);
    }
};
struct BoardExactly : IPaintedSurface {
    struct Params { float rings, cells, line; };
    static const uint reads = 0u;
    static const uint lamps = 0u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const Board.Params q = { p.rings, p.cells, p.line };
        float3 sum = 0.0;
        for (uint k = 0u; k < 256u; ++k) {
            const float2 way = (float2(k & 15u, k >> 4) + 0.5) / 16.0 - 0.5;
            sum += Board.seen(q, at.own.xy + at.ownX.xy * way.x + at.ownY.xy * way.y);
        }
        return shown(sum / 256.0);
    }
};
// The same pattern as what lamps light, and as each pixel shows it.
struct ShinesBoard : ISurfaceMaterial {
    struct Params { float rings, cells, line; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) {
        const Board.Params q = { p.rings, p.cells, p.line };
        return metalRough(Board.seen(q, at.own.xy), 0.0, 0.5);
    }
};
struct ShinesBoardExactly : ISurfaceMaterial {
    struct Params { float rings, cells, line; };
    static const uint reads = kAskedOnce;
    static Material eval(Params p, MaterialPoint at) {
        const Board.Params q = { p.rings, p.cells, p.line };
        float3 sum = 0.0;
        for (uint k = 0u; k < 256u; ++k) {
            const float2 way = (float2(k & 15u, k >> 4) + 0.5) / 16.0 - 0.5;
            sum += Board.seen(q, at.own.xy + at.ownX.xy * way.x + at.ownY.xy * way.y);
        }
        return metalRough(sum / 256.0, 0.0, 0.5);
    }
};
// What the two are carved out of. MatterTold is `base` wherever all that it is told holds.
struct MatterSame : IMatter {
    struct Params { float3 base; };
    static Matter at(Params p, InsidePoint at, uint seed) { return Matter(p.base); }
};
struct MatterTold : IMatter {
    struct Params { float3 base; float wide, second; float3 low, high; };
    static Matter at(Params p, InsidePoint at, uint seed) {
        bool good = at.depth == 0.0 && abs(at.seconds - p.second) < 1e-5 && seed != 0u;
        good = good && all(at.place >= p.low - at.width) && all(at.place <= p.high + at.width) && at.width > 0.3 * p.wide && at.width < 3.0 * p.wide;
        Matter m;
        if (good) m.color = p.base;
        else m.color = float3(0.0, 1.0, 0.0);  // no light: the build asks too, by cells of the body, and finds what glows
        return m;
    }
};
// `base` where the place is one in metres of the body at rest: in its box, to a pixel that is asked beside its middle, and on the plane that cuts it.
struct MatterInside : IMatter {
    struct Params { float3 base, low, high, on, out; float wide; };
    static Matter at(Params p, InsidePoint at, uint seed) {
        bool good = all(at.place >= p.low - p.wide) && all(at.place <= p.high + p.wide) && abs(dot(at.place - p.on, p.out)) < 1e-3;
        good = good && (p.wide == 0.0 || (at.width > 0.2 * p.wide && at.width < 5.0 * p.wide));
        return Matter(good ? p.base : float3(1.0, 0.0, 1.0));
    }
};
// And where it is told how far that lies below the box's nearest side, or from the hollow in its middle.
struct MatterDeep : IMatter {
    struct Params { float3 base, middle, half; float hollow; };
    static Matter at(Params p, InsidePoint at, uint seed) {
        const float3 off = abs(at.place - p.middle), to = p.half - off;
        float deep = min(to.x, min(to.y, to.z));
        if (deep < 0.0) deep = length(max(-to, 0.0));  // a part of a pixel past the rim
        if (p.hollow > 0.0) {
            const float3 out = off - p.hollow * p.half;
            deep = min(deep, all(out < 0.0) ? -max(out.x, max(out.y, out.z)) : length(max(out, 0.0)));
        }
        return Matter(abs(at.depth - deep) < 1e-3 ? p.base : float3(1.0, 0.0, 1.0));
    }
};
// `rim` down to a depth of `edge`, and `base` below it, with nothing done about the step between them.
struct MatterRim : IMatter {
    struct Params { float3 base, rim; float edge; };
    static Matter at(Params p, InsidePoint at, uint seed) { return Matter(at.depth < p.edge ? p.rim : p.base); }
};
// Its colour is the surface's own, and so is its light.
struct MatterLeft : IMatter {
    struct Params { float none; };
    static Matter at(Params p, InsidePoint at, uint seed) { return Matter(); }
};
// As a normal map of one colour has it.
struct Leant : ISurfaceMaterial {
    struct Params { float3 by; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) { return metalRough(float3(0.5, 0.5, 0.5), 0.0, 0.6).withNormal(at.tangentNormal(p.by)); }
};
struct Paper : IDataTexel {
    struct Params { float cells; };
    typealias Texel = float;
    static float eval(Params p, uint2 xy, uint2 extent, uint seed) { return 0.2 + 0.8 * random(seed, 0, int3(int2(float2(xy) / p.cells), 0)); }
};
)";

/// What the record holds exactly, so that nothing is lost on the way: 10 bits of a root, and 8.
double root10(int k) { return double(k) / 1023 * (double(k) / 1023); }
struct Look {
  std::vector<double> base;
  double metal, rough;
};
const Look kClay{{root10(800), root10(500), root10(300)}, 0, 153. / 255}, kBrass{{root10(900), root10(760), root10(420)}, 1, 51. / 255};

enum class By { Own, Same, Told, Anywhere, Matter, MatterTold, MatterLeft };
struct Ask {
  By by = By::Own;
  bool moves = false;
  U steps = 1, frames = 1;
  std::uint64_t dispatch_ns = 0;
  std::function<void(eval::test::Package&, U hills, U card)> more = {};
  bool corners = false;  // card_mesh's
  bool glows = false;      // the hills and the card send light of their own
  bool two_views = false;  // a frame of several steps is blurred from two views of it
  bool rays = true;        // where the device has them
  std::shared_ptr<const shapes::testing::Blobs> blobs = nullptr;  // of the points that are data over time
  materials::Often often = materials::Often::Every;
  U sums = 0;  // not 0: with all the light (Drawing)
};

/// `corners`: with a colour and a value of each of its vertices, by which an engine's own surface is coloured too.
std::vector<std::uint8_t> card_mesh(bool corners = false, bool flat = false) {
  schema::MeshDataT m;
  // Two triangles that meet at an edge and lean from each other, of one side each.
  m.positions = {-2, -2, 0, 2, -2, flat ? 0. : 0.4, 2, 2, 0, -2, 2, flat ? 0. : 0.4};
  m.indices = {0, 1, 2, 0, 2, 3};
  for (int k = 0; corners && k < 4; ++k) {
    const double x = m.positions[3 * k], y = m.positions[3 * k + 1];
    for (const double c : {x / 4 + .5, y / 4 + .5, .5, 1.}) m.colors.push_back(float(c));
    m.values.push_back(float(3 * x - y));
  }
  for (int k = 0; k < 4; ++k) m.uvs.push_back((m.positions[3 * k] + 2) / 4), m.uvs.push_back((m.positions[3 * k + 1] + 2) / 4);
  flatbuffers::FlatBufferBuilder b;
  b.ForceDefaults(true);
  return eval::test::finish(b, schema::MeshData::Pack(b, &m));
}

/// Hills given as a formula and a bent card given as a mesh, turned, stretched and placed, over a plain floor under one
/// lamp. The card's look is brass and the hills' clay, by their own numbers or by a shader's.
std::shared_ptr<const scene::OpenedScene> built(const Ask& ask) {
  eval::test::Rows s;
  const U span = s.frames(std::max(ask.frames, 2u));
  s.t().root = span;
  const U camera = s.camera();
  s.base(camera, P::Translation, constant({0, 0, kCamera}));
  const U lamp = s.light();
  s.base(lamp, P::Rotation, constant({std::sin(0.3), 0.1, 0, std::cos(0.3)}));
  const auto u = s.b.param(0), v = s.b.param(1);
  const U floor = s.surface(0, u * 14.0 - 7.0, v * 5.0 - 5.0, s.b.constant(-1.5), 2);
  s.base(floor, P::BaseColor, constant({0.4, 0.4, 0.45}));
  const auto x = u * 4.0 - 2.0, y = v * 2.0 - 2.0;
  const U hills = s.surface(0, x, y, eval::sin(x * 3.0) * eval::sin(y * 2.0) * 0.2, 40);
  const U card = s.mesh(0);
  s.resources.back() = card_mesh(ask.corners);
  const auto place = [&](U n, double angle, double size, std::vector<double> at, const Look& look, bool formula) {
    s.base(n, P::Rotation, constant({0, 0, std::sin(angle / 2), std::cos(angle / 2)}));
    s.base(n, P::Scale, constant({size, size, size}));
    if (ask.moves) s.tween(n, P::Translation, span, constant(at), constant({at[0] + 0.7, at[1] + 0.2, at[2]}));
    else s.base(n, P::Translation, constant(at));
    Surface& of = *s.pkg->composition->nodes[n]->kind.AsSurface();
    of.double_sided = true;
    if (ask.glows) of.lights_others = 0;  // what a shader's surface sends on is not known, so neither's is
    if (ask.by == By::Own || ask.by >= By::Matter) {  // what is carved out of a matter keeps its own metal and roughness
      s.base(n, P::BaseColor, constant(ask.by == By::Matter || ask.by == By::MatterTold ? std::vector<double>{1, 0, 1} : look.base));
      s.base(n, P::Metalness, constant({look.metal}));
      s.base(n, P::Roughness, constant({look.rough}));
      if (ask.glows) s.base(n, P::Emission, constant({0.02, 0.1, 0.3}));
      if (ask.by == By::Own) return;
      const U shader = of.shader = s.shader(At::Matter, ask.by == By::Matter ? "MatterSame" : ask.by == By::MatterTold ? "MatterTold" : "MatterLeft", kLook);
      if (ask.by == By::MatterLeft) return void(s.shader_value(shader, "none", {0}));
      s.shader_value(shader, "base", look.base);
      if (ask.by == By::Matter) return;
      const double pixel = 6.5 / kHigh / size;  // roughly, on the thing as it was made
      s.shader_value(shader, "wide", {pixel});
      s.shader_value(shader, "low", formula ? std::vector<double>{-2.01, -2.01, -.21} : std::vector<double>{-2.01, -2.01, -.01});
      s.shader_value(shader, "high", formula ? std::vector<double>{2.01, 2.01, .21} : std::vector<double>{2.01, 2.01, .41});
      const auto zero = s.b.constant(0);
      for (const char* clock : {"second", "at.seconds"}) {
        const U v = s.shader_value(shader, clock, {0});
        s.pkg->composition->nodes[v]->properties.clear();
        s.base(v, P::ShaderElement, eval::test::expr({s.b.time().id, zero.id, zero.id, zero.id}));
      }
      return;
    }
    const U shader = s.shader(At::SurfaceMaterial, ask.by == By::Same ? "Same" : ask.by == By::Told ? "Told" : "Anywhere", kLook);
    of.shader = shader;
    if (ask.by == By::Told) of.lights_others = 0;
    s.shader_value(shader, "base", look.base);
    s.shader_value(shader, "metal", {look.metal});
    s.shader_value(shader, "rough", {look.rough});
    if (ask.by == By::Same) return;
    s.shader_value(shader, "turn", {std::cos(angle), std::sin(angle)});
    s.shader_value(shader, "size", {size});
    s.shader_value(shader, "at", at);
    s.shader_value(shader, "eye", {kCamera});
    s.shader_value(shader, "formula", {double(formula)});
  };
  place(hills, 0.4, 0.8, {-1.8, 0.2, 0}, kClay, true);
  place(card, -0.3, 0.6, {1.9, -0.1, 0.3}, kBrass, false);
  if (ask.more) ask.more(s, hills, card);
  ir::Diagnostics d;
  std::shared_ptr<const scene::OpenedScene> out;
  daemon::jobs::BuildOptions options;
  if (ask.blobs) {  // the build looks for them in a store
    options.blob_root = std::filesystem::path(::testing::TempDir()) / "palladion_materials_blobs";
    for (const auto& [name, bytes] : ask.blobs->all) {
      const auto folder = options.blob_root / "sha256" / name.hex().substr(0, 2);
      std::filesystem::create_directories(folder);
      std::ofstream(folder / name.hex(), std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    }
  }
  if (auto package = daemon::jobs::build_package(s.wire(), d, options)) out = scene::OpenedScene::open(std::move(package->file), d);
  EXPECT_TRUE(out) << eval::test::messages(d);
  return out;
}

class Materials : public ::testing::Test {
 protected:
  static void SetUpTestSuite() {
    gpu::DeviceOptions options = gpu::testkit::options();
    options.rays = true;  // for the shadows, where it has them
    device = gpu::testkit::open(options).release();
  }
  static void TearDownTestSuite() { delete std::exchange(device, nullptr); }
  void SetUp() override {
    if (!device) GTEST_SKIP() << "no device";
    if (device->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "drawn on Vulkan alone so far";
  }

  /// The frames that `ask` says, 8 bits a channel, or why there are none.
  static void draw(const Ask& ask, Pictures& out, std::string* refused = nullptr) {
    draw(built(ask), ask, out, refused);
  }
  static void draw(const std::shared_ptr<const scene::OpenedScene>& scene, const Ask& ask, Pictures& out, std::string* refused = nullptr) {
    ASSERT_TRUE(scene);
    draw_frames(*device, scene, {.width = kWide, .height = kHigh, .steps = ask.steps, .frames = ask.frames, .dispatch_ns = ask.dispatch_ns,
                                 .rays = ask.rays, .two_views = ask.two_views, .blobs = ask.blobs, .often = ask.often, .sums = ask.sums}, out, refused);
  }

  static inline gpu::Device* device = nullptr;
};

TEST_F(Materials, OneOfConstantsIsTheSurfacesOwn) {
  Pictures own, same;
  ASSERT_NO_FATAL_FAILURE(draw({}, own));
  ASSERT_NO_FATAL_FAILURE(draw({.by = By::Same}, same));
  expect_alike(own, same);
  // There is something to see: the picture has the lamp's light and dark.
  EXPECT_GT(*std::ranges::max_element(own.at(0)) - *std::ranges::min_element(own.at(0)), 100);
}

TEST_F(Materials, APointHoldsWhatTheInterfaceSays) {
  Pictures own, told;
  ASSERT_NO_FATAL_FAILURE(draw({}, own));
  ASSERT_NO_FATAL_FAILURE(draw({.by = By::Told}, told));
  expect_alike(own, told);
}

using Values = std::vector<std::pair<std::string, std::vector<double>>>;
// How far a picture's codes are from another's in the mean, and the root of the mean square.
std::pair<double, double> off(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
  double sum = 0, squares = 0;
  for (std::size_t k = 0; k < std::min(a.size(), b.size()); ++k) sum += a[k] - b[k], squares += (a[k] - b[k]) * (a[k] - b[k]);
  return {sum / double(a.size()), std::sqrt(squares / double(a.size()))};
}
// With all the light a shader is asked where paths meet its surface too, and what it says there goes on as an engine's own surface does. The two pictures
// are made of the same samples: they differ by a record's rounding, which now and then ends another path.
TEST_F(Materials, AllTheLightAsksWhereARayLands) {
  if (!device->facts().rays.enabled) GTEST_SKIP() << "no rays";
  constexpr U kSums = 7;  // 512 samples a pixel
  const auto plain = [](const char* type, Values values, std::function<void(eval::test::Package&, U)> own, bool shadows = true) {
    return [=](eval::test::Package& s, U hills, U card) {
      for (const auto& n : s.pkg->composition->nodes)
        if (auto* light = n->kind.AsLight()) light->casts_shadows = shadows;
      for (const U n : {hills, card}) {
        if (own) own(s, n);
        if (!type) continue;
        const U shader = s.shader(At::SurfaceMaterial, type, kLook);
        for (const auto& [name, value] : values) s.shader_value(shader, name, value);
        s.pkg->composition->nodes[n]->kind.AsSurface()->shader = shader;
      }
    };
  };
  const auto set = [](eval::test::Package& s, U n, std::vector<std::pair<P, std::vector<double>>> of) {  // in place of what `built` gave them
    auto& all = s.pkg->composition->nodes[n]->properties;
    for (auto& [id, value] : of) std::erase_if(all, [&](const auto& p) { return p->id == id; }), s.base(n, id, constant(value));
  };
  const auto thin = [&](eval::test::Package& s, U n) { set(s, n, {{P::Opacity, {.5}}, {P::BaseColor, kClay.base}, {P::Metalness, {0}}, {P::Roughness, {kClay.rough}}}); };
  const auto lamp = [&](eval::test::Package& s, U n) { set(s, n, {{P::BaseColor, {0, 0, 0}}, {P::Specular, {0}}, {P::Emission, {2, 1, .5}}}); };
  const std::vector<std::tuple<const char*, Ask, Ask>> pairs{
      {"constants", {.sums = kSums}, {.by = By::Same, .sums = kSums}},
      {"the point", {.sums = kSums}, {.by = By::Anywhere, .sums = kSums}},
      {"in motion", {.moves = true, .steps = 4, .sums = kSums}, {.by = By::Same, .moves = true, .steps = 4, .sums = kSums}},
      {"a matter", {.sums = kSums}, {.by = By::Matter, .sums = kSums}},
      // What a shader lets light through throws no lamp's shadow (NodePrep::lets_through), and one with an opacity of its own throws that share.
      {"half there", {.more = plain(nullptr, {}, thin, false), .sums = kSums}, {.more = plain("Veil", {{"base", kClay.base}, {"metal", {0}}, {"rough", {kClay.rough}}, {"share", {.5}}}, {}, false), .sums = kSums}},
      {"light alone", {.more = plain(nullptr, {}, lamp), .sums = kSums}, {.more = plain("Shines", {{"light", {2, 1, .5}}}, {}), .sums = kSums}},
  };
  for (const auto& [name, own, by] : pairs) {
    Pictures a, b;
    ASSERT_NO_FATAL_FAILURE(draw(own, a)) << name;
    ASSERT_NO_FATAL_FAILURE(draw(by, b)) << name;
    ASSERT_EQ(a.size(), b.size());
    const auto [mean, root] = off(a.at(0), b.at(0));
    std::printf("[asked] %s: %.3f codes in the mean, %.3f rms\n", name, mean, root);
    EXPECT_LT(std::abs(mean), .1) << name;
    EXPECT_LT(root, 1.5) << name;
    EXPECT_GT(*std::ranges::max_element(a.at(0)) - *std::ranges::min_element(a.at(0)), 60) << name;
  }
}

TEST_F(Materials, WhatIsCarvedOutOfAMatterIsLitAsASurfaceOfItsColour) {
  Pictures own, same;
  ASSERT_NO_FATAL_FAILURE(draw({}, own));
  ASSERT_NO_FATAL_FAILURE(draw({.by = By::Matter}, same));
  expect_alike(own, same);
  ASSERT_NO_FATAL_FAILURE(draw({.moves = true, .steps = 4, .frames = 2}, own));
  ASSERT_NO_FATAL_FAILURE(draw({.by = By::Matter, .moves = true, .steps = 4, .frames = 2}, same));
  expect_alike(own, same);
}

// What the build asks a Matter on this processor (eval/shader_says.h) is what a frame draws of it there: a sheet carved out of one, and
// the same sheet in the colours that were asked, one for each pixel.
TEST_F(Materials, AMatterSaysToTheBuildWhatItIsDrawnAs) {
  const std::string marble = R"(import palladion.shader;
struct Marble : IMatter {
    struct Params { [Color] float3 light, vein; float each; };
    static Matter at(Params p, InsidePoint at, uint seed) {
        const float n = noise(seed, at.place * p.each, at.width * p.each, 5);
        return Matter(lerp(p.light, p.vein, saturate(0.5 + 1.6 * (n - 0.5) + 0.2 * sin(3.0 * at.place.x))));
    }
};
)";
  constexpr double kHeight = 5, kSide = 2 * std::numbers::sqrt2 - 2;  // half of what a metre before the eye covers of the picture's height
  constexpr double kPixel = 2 * kSide / 2 * (kCamera - kHeight) / kHigh;
  U shader = 0;
  std::vector<std::uint8_t> wire;
  const auto place = [](U x, U y) { return std::array{float((x + .5 - kWide / 2.) * kPixel), float((kHigh / 2. - y - .5) * kPixel), 0.f}; };
  // A corner at the middle of each pixel, over all else.
  const auto sheet = [&](std::vector<float> colors) {
    return [&, colors = std::move(colors)](eval::test::Package& s, U, U) {
      schema::MeshDataT m;
      for (U y = 0; y < kHigh; ++y)
        for (U x = 0; x < kWide; ++x) {
          for (const float v : place(x, y)) m.positions.push_back(v);
          if (const U k = y * kWide + x; x + 1 < kWide && y + 1 < kHigh) m.indices.insert(m.indices.end(), {k, k + kWide, k + kWide + 1, k, k + kWide + 1, k + 1});
        }
      m.colors = colors;
      const U on = s.mesh(0);
      flatbuffers::FlatBufferBuilder b;
      b.ForceDefaults(true);
      s.resources.back() = eval::test::finish(b, schema::MeshData::Pack(b, &m));
      s.base(on, P::Translation, constant({0, 0, kHeight})), s.base(on, P::BaseColor, constant({1, 1, 1})), s.base(on, P::Roughness, constant({1})), s.base(on, P::Metalness, constant({0}));
      if (!colors.empty()) return;
      shader = s.shader(At::Matter, "Marble", marble);
      s.shader_value(shader, "light", {0.9, 0.85, 0.7});
      s.shader_value(shader, "vein", {0.1, 0.25, 0.5});
      s.shader_value(shader, "each", {2.5});
      s.pkg->composition->nodes[on]->kind.AsSurface()->shader = shader;
      wire = s.wire();
    };
  };
  Pictures drawn, asked;
  ASSERT_NO_FATAL_FAILURE(draw({.more = sheet({})}, drawn));
  ir::Diagnostics d;
  auto build = ir::PackageBuild::from_wire(wire, d);
  ASSERT_TRUE(build && ir::validate_stage(*build, d)) << eval::test::messages(d);
  daemon::jobs::detail::ShaderStage stage(*build);
  ASSERT_TRUE(ir::solve_stage(*build, d) && ir::resolve_stage(*build, d) && ir::moving_stage(*build, d) && stage.write(*build, d) && ir::entity_stage(*build, d)) << eval::test::messages(d);
  const auto closed = build->finish(d);
  ASSERT_TRUE(closed) << eval::test::messages(d);
  const auto package = ir::parse_container(closed->file, ir::Verify::Full, d);
  const auto evaluator = package ? eval::SceneEvaluator::create(*package, d) : std::nullopt;
  ASSERT_TRUE(evaluator) << eval::test::messages(d);
  const auto now = evaluator->evaluate(0);
  const auto opens = stage.says();
  const auto all = opens->of(*evaluator);
  ASSERT_TRUE(all);
  const auto says = all->says(shader, [&](U v, U k) { return now.nodes[v][P::ShaderElement][k]; });
  ASSERT_TRUE(says && says->opens());
  std::vector<float> colors;
  for (U y = 0; y < kHigh; ++y)
    for (U x = 0; x < kWide; ++x) {
      const auto told = says->inside(place(x, y), float(kPixel), 0);
      ASSERT_TRUE(told.color);
      for (const auto c : ir::from_light(*told.color)) colors.push_back(float(c));
    }
  ASSERT_NO_FATAL_FAILURE(draw({.more = sheet(std::move(colors))}, asked));
  std::array<std::size_t, 4> off{};  // how many parts are apart by 0, 1, 2 and more steps of 255
  int most = 0;
  std::array<int, 2> range{255, 0};
  const std::size_t each = drawn.at(0).size() / (kWide * kHigh);
  for (U y = 1; y + 1 < kHigh; ++y)  // the sheet ends in the middle of the outermost pixels
    for (U x = 1; x + 1 < kWide; ++x)
      for (std::size_t k = 0; k < 3; ++k) {
        const std::size_t at = (y * kWide + x) * each + k;
        const int a = drawn[0][at], b = asked.at(0)[at], apart = std::abs(a - b);
        ++off[std::size_t(std::min(apart, 3))], most = std::max(most, apart), range = {std::min(range[0], a), std::max(range[1], a)};
      }
  const std::size_t parts = off[0] + off[1] + off[2] + off[3];
  std::printf("a Matter drawn and asked: of %zu parts, from %d to %d, %zu alike, %zu one step of 255 apart, %zu two, %zu more; the most %d\n", parts, range[0], range[1], off[0], off[1], off[2], off[3], most);
  EXPECT_GT(range[1] - range[0], 60);
  // Where a vein ends within a pixel the frame asks at more places of it and shows their mean; it was asked for the middle alone.
  EXPECT_LE(most, 16);
  EXPECT_LT(off[3], parts / 100);
}

TEST_F(Materials, AMatterIsToldItsPlaceItsWidthAndTheTime) {
  Pictures own, told;
  ASSERT_NO_FATAL_FAILURE(draw({.frames = 2}, own));
  ASSERT_NO_FATAL_FAILURE(draw({.by = By::MatterTold, .frames = 2}, told));
  expect_alike(own, told);
}

TEST_F(Materials, WhatAMatterLeavesUnsaidIsAsItsBodyStatesIt) {
  Pictures own, left;
  ASSERT_NO_FATAL_FAILURE(draw({.glows = true}, own));
  ASSERT_NO_FATAL_FAILURE(draw({.by = By::MatterLeft, .glows = true}, left));
  expect_alike(own, left);
}

TEST_F(Materials, AMovingFrameIsBlurredAsItsOwn) {
  Pictures own, same;
  ASSERT_NO_FATAL_FAILURE(draw({.moves = true, .steps = 4, .frames = 2}, own));
  ASSERT_NO_FATAL_FAILURE(draw({.by = By::Same, .moves = true, .steps = 4, .frames = 2}, same));
  expect_alike(own, same);
}

TEST_F(Materials, AStripePaintedFromItsMovingOriginBlursAsOneInItsOwnSpace) {
  // The same stripe in two channels of the very same samples. With the parameter held at opening, green stays sharp
  // eight pixels to the left of the blurred red stripe. Holding it at the middle would fix the centre but not the profile.
  const auto scene = built({.more = [](eval::test::Package& s, U, U) {
    const U carrier = s.group(), plate = s.mesh(carrier);
    s.resources.back() = eval::test::mesh_data({-6, -4, 0, 6, -4, 0, 0, 8, 0}, {0, 1, 2});
    // At five metres from the eye, 0.75 m in the first of the two frames is about 16 pixels.
    s.tween(carrier, P::Translation, s.t().root, constant({-0.375, 0, 2}), constant({1.125, 0, 2}));
    const U shader = s.shader(At::PaintedSurface, "Stripe", R"(import palladion.shader;
struct Stripe : IPaintedSurface {
    struct Params { float origin; };
    static const uint reads = 0u;
    static const uint lamps = 0u;
    static float stripe(float x) { return 1.0 - smoothstep(0.06, 0.12, abs(x)); }
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        float own = stripe(at.own.x);
        return shown(float3(own, stripe(at.position.x - p.origin), own));
    }
};)");
    s.pkg->composition->nodes[plate]->kind.AsSurface()->shader = shader;
    const U origin = s.shader_value(shader, "origin", {0});
    auto& reads = s.pkg->composition->reads;
    auto& x = reads.emplace_back(std::make_unique<schema::ReadT>());
    x->node = plate, x->channel = schema::ReadChannel::World, x->component = 12;
    const auto zero = s.b.constant(0).id;
    s.pkg->composition->nodes[origin]->properties.clear();
    s.base(origin, P::ShaderElement, eval::test::expr({s.b.read(U(reads.size() - 1)).id, zero, zero, zero}));
  }});
  for (const Ask& ask : {Ask{}, Ask{.steps = 8}, Ask{.steps = 8, .two_views = true}}) {
    SCOPED_TRACE(::testing::Message() << ask.steps << " steps, two views: " << ask.two_views);
    Pictures out;
    ASSERT_NO_FATAL_FAILURE(draw(scene, ask, out));
    ASSERT_EQ(out.size(), 1u);
    const auto& picture = out.front();
    const std::size_t each = picture.size() / (kWide * kHigh);
    ASSERT_GE(each, 3u);
    U width = 0;
    int most = 0;
    for (U x = kWide / 2 - 20; x < kWide / 2 + 20; ++x) {
      const auto* p = picture.data() + (kHigh / 2 * kWide + x) * each;
      width += p[0] > 50;
      most = std::max(most, std::abs(int(p[0]) - int(p[1])));
    }
    EXPECT_LE(most, 3) << "red (own) and green (from the origin) must agree across the whole streak";
    EXPECT_GE(width, ask.steps == 1 ? 2u : 11u);
    EXPECT_LE(width, ask.steps == 1 ? 6u : 23u);
  }
}

TEST_F(Materials, PaintAloneCanChangeWithinTheShutter) {
  // The plate is red for the first half of the exposure and green for the second. Even behind a still
  // blue veil the changing paint counts, not just the nearest layer's motion.
  for (const bool glass : {false, true}) {
    SCOPED_TRACE(glass);
    const auto scene = built({.more = [=](eval::test::Package& s, U, U) {
      const auto plate = [&](double z, const std::string& type) {
        const U n = s.mesh(0);
        s.resources.back() = eval::test::mesh_data({-9, -6, z, 9, -6, z, 0, 12, z}, {0, 1, 2});
        const U shader = s.shader(At::PaintedSurface, type, R"(import palladion.shader;
struct Solid : IPaintedSurface {
    struct Params { float3 ink; };
    static const uint reads = 0u;
    static const uint lamps = 0u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) { return shown(p.ink); }
};
struct Glass : IPaintedSurface {
    struct Params { float3 ink; };
    static const uint reads = 0u;
    static const uint lamps = 0u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        // On the left, only the green shows: there is no fragment there in the first view.
        return shown(p.ink).withOpacity(at.own.x < -0.5 && p.ink.g == 0.0 ? 0.0 : 0.5);
    }
};)");
        s.pkg->composition->nodes[n]->kind.AsSurface()->shader = shader;
        return shader;
      };
      if (glass) {
        s.shader_value(plate(1, "Solid"), "ink", {0, 0, 0});
        s.shader_value(plate(3, "Glass"), "ink", {0, 0, 1});
      }
      const U ink = s.shader_value(plate(2, glass ? "Glass" : "Solid"), "ink", {0, 0, 0});
      const auto zero = s.b.constant(0.), one = s.b.constant(1.);
      const auto red = select(lt(s.b.time() * 60., s.b.constant(.5)), one, zero);
      s.pkg->composition->nodes[ink]->properties.clear();
      s.base(ink, P::ShaderElement, eval::test::expr({red.id, (one - red).id, zero.id, zero.id}));
    }});
    ASSERT_TRUE(scene);
    ir::Diagnostics diagnostics;
    const auto d = Describer(scene).describe(0, {.shutter = {8, 360}, .size = {kWide, kHigh}, .lit = true}, diagnostics);
    ASSERT_TRUE(d) << eval::test::messages(diagnostics);
    ASSERT_EQ(scene::scene3_steps(*d), 2u);
    for (const bool two_views : {true, false}) {  // at every step too, where nothing moves but the paint
      SCOPED_TRACE(two_views);
      Pictures out;
      ASSERT_NO_FATAL_FAILURE(draw(scene, {.steps = 8, .two_views = two_views}, out));
      ASSERT_EQ(out.size(), 1u);
      const auto each = out[0].size() / (kWide * kHigh);
      ASSERT_GE(each, 3u);
      const auto* c = out[0].data() + (kHigh / 2 * kWide + kWide / 2) * each;
      // Linear-light red and green: 0.5 each, or 0.125 after two half-transparent layers.
      EXPECT_NEAR(c[0], glass ? 99 : 188, 2);
      EXPECT_NEAR(c[1], glass ? 99 : 188, 2);
      EXPECT_NEAR(c[2], glass ? 188 : 0, 2);
      if (glass) {
        const auto* clear = c - 40 * each;
        EXPECT_NEAR(clear[0], 0, 2);
        EXPECT_NEAR(clear[1], 137, 2);
        EXPECT_NEAR(clear[2], 0, 2);
      }
    }
  }
}

TEST_F(Materials, EachStepOfAShutterHasItsShareOfChangingPaint) {
  // Nine columns on a plate that stands still: each of the first eight is white at one step alone, the ninth always.
  const auto scene = built({.more = [](eval::test::Package& s, U, U) {
    const U n = s.mesh(0);
    s.resources.back() = eval::test::mesh_data({-9, -6, 2, 9, -6, 2, 0, 12, 2}, {0, 1, 2});
    const U shader = s.shader(At::PaintedSurface, "Steps", R"(import palladion.shader;
struct Steps : IPaintedSurface {
    struct Params { float now; };
    static const uint reads = 0u;
    static const uint lamps = 0u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const int column = clamp(int(floor(at.position.x / 0.8 + 4.5)), 0, 8), step = int(floor(p.now + 0.01));
        return shown(float3(column == 8 || column == step ? 1.0 : 0.0));
    }
};)");
    s.pkg->composition->nodes[n]->kind.AsSurface()->shader = shader;
    const U now = s.shader_value(shader, "now", {0});
    s.pkg->composition->nodes[now]->properties.clear();
    const auto zero = s.b.constant(0.);
    s.base(now, P::ShaderElement, eval::test::expr({(s.b.time() * 480.).id, zero.id, zero.id, zero.id}));
  }});
  Pictures out;
  ASSERT_NO_FATAL_FAILURE(draw(scene, {.steps = 8}, out));
  ASSERT_EQ(out.size(), 1u);
  const auto each = out[0].size() / (kWide * kHigh);
  for (int k = 0; k < 9; ++k) {
    const int x = int(kWide) / 2 + int(std::lround((k - 4) * 0.8 * 19.4));
    EXPECT_NEAR(out[0][std::size_t(int(kHigh) / 2 * int(kWide) + x) * each], k == 8 ? 255 : 99, 2) << "step " << k;
  }
}

TEST_F(Materials, ChangingPaintSharesItsTimeWithWhatItCoversAndWhatCoversIt) {
  enum Case { Overlay, Enters, Between };
  for (const Case which : {Overlay, Enters, Between}) {
    SCOPED_TRACE(int(which));
    const auto scene = built({.more = [=](eval::test::Package& s, U, U) {
      const auto plate = [&](double z, double half) {
        const U n = s.mesh(0);
        s.resources.back() = eval::test::mesh_data({-half, -5, z, half, -5, z, half, 5, z, -half, 5, z}, {0, 1, 2, 0, 2, 3});
        return n;
      };
      const auto zero = s.b.constant(0.), one = s.b.constant(1.);
      const auto first = select(lt(s.b.time() * 60., s.b.constant(.5)), one, zero);
      const auto drive = [&](U v, eval::E x, eval::E y) {
        s.pkg->composition->nodes[v]->properties.clear();
        s.base(v, P::ShaderElement, eval::test::expr({x.id, y.id, zero.id, zero.id}));
      };
      const U front = plate(3, which == Enters ? 1.2 : 8);
      if (which == Overlay) {
        // Exactly the red half is behind an opaque black overlay.
        const U shader = s.shader(At::PaintedSurface, "Face", R"(import palladion.shader;
struct Face : IPaintedSurface {
    struct Params { float3 ink; };
    static const uint reads = 0u;
    static const uint lamps = 0u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) { return shown(p.ink); }
};)");
        s.pkg->composition->nodes[front]->kind.AsSurface()->shader = shader;
        drive(s.shader_value(shader, "ink", {0, 0, 0}), first, one - first);
        const U cover = s.path(0, eval::test::unit_square());
        s.base(cover, P::StrokeOpacity, constant({0}));
        s.base(cover, P::FillColor, constant({0, 0, 0}));
        s.base(cover, P::FillOpacity, eval::test::expr({first.id}));
        return;
      }
      const U back = plate(1, 8);
      s.pkg->composition->nodes[back]->domain = schema::RadiometricDomain::DisplayReferred;
      s.base(back, P::BaseColor, constant({0, 0, 0}));
      const U glass = s.shader(At::PaintedSurface, "Flat", kLook);
      s.pkg->composition->nodes[front]->kind.AsSurface()->shader = glass;
      s.shader_value(glass, "ink", {0, double(which == Enters), 0});
      const U share = s.shader_value(glass, "share", {0});
      if (which == Enters) {
        // The glass is clear and off screen in the first view, green at centre in the second.
        drive(share, one - first, zero);
        s.tween(front, P::Translation, s.t().root, constant({-9, 0, 0}), constant({15, 0, 0}));
        return;
      }
      // A green card and blue line are behind the black glass, which lets 3/4 then 1/4 through.
      drive(share, .75 - .5 * first, zero);
      const U on = s.group(0, schema::Embedding::PlanarInWorld), card = s.path(on, eval::test::unit_square());
      s.base(on, P::Translation, constant({-1.5, 0, 2}));
      s.base(card, P::FillColor, constant({0, 1, 0}));
      s.base(card, P::FillOpacity, constant({1}));
      s.base(card, P::StrokeOpacity, constant({0}));
      auto& rows = static_cast<eval::test::Rows&>(s);
      const U t = rows.table(2);
      rows.constants(t, "at", Kind::Place, 3, {.4f, 0, 2, 2.7f, 0, 2});
      const U line = rows.lines(t, 0);
      rows.of_lines(line).width_in = schema::LineWidth::Space;
      s.base(line, P::StrokeWidth, constant({0.45}));
      s.base(line, P::StrokeColor, constant({0, 0, 1}));
      s.pkg->composition->nodes[line]->domain = schema::RadiometricDomain::DisplayReferred;
    }});
    ASSERT_TRUE(scene);
    Pictures out;
    ASSERT_NO_FATAL_FAILURE(draw_frames(*device, scene, {.width = kWide, .height = kHigh, .steps = 8, .overlay = "coverage2d", .two_views = true}, out));
    ASSERT_EQ(out.size(), 1u);
    const auto each = out[0].size() / (kWide * kHigh);
    ASSERT_GE(each, 3u);
    const auto* row = out[0].data() + kHigh / 2 * kWide * each;
    if (which == Overlay) {
      EXPECT_NEAR(row[80 * each], 0, 2);
      EXPECT_NEAR(row[80 * each + 1], 188, 2);
    } else if (which == Enters) {
      EXPECT_GT(row[80 * each + 1], 70);
    } else {
      EXPECT_NEAR(row[48 * each + 1], 188, 3) << "card";
      EXPECT_NEAR(row[112 * each + 2], 188, 3) << "line";
    }
  }
}

TEST_F(Materials, APictureIsTheSameDrawnInParts) {
  Pictures whole, parts;
  ASSERT_NO_FATAL_FAILURE(draw({.by = By::Same}, whole));
  ASSERT_NO_FATAL_FAILURE(draw({.by = By::Same, .dispatch_ns = 300'000}, parts));
  EXPECT_EQ(whole, parts);
}

TEST_F(Materials, SurfacesOfOneShaderHaveTheirOwnValuesAndTextures) {
  // The hills and the card wear one type with other values and another picture each: each is drawn as in a scene where the
  // other is as plain.
  const auto wear = [](bool first, bool second) {
    return [=](eval::test::Package& s, U hills, U card) {
      const auto dress = [&](U n, bool on, std::vector<double> base, double cells) {
        const U shader = s.shader(At::SurfaceMaterial, "Stripes", kLook), paper = s.shader(At::DataTexel, "Paper", kLook);
        s.shader_value(paper, "cells", {cells});
        s.shader_value(shader, "base", base);
        s.shader_value(shader, "amount", {double(on)});
        s.shader_texture(shader, "paper", {}, paper);
        s.pkg->composition->nodes[n]->kind.AsSurface()->shader = shader;
      };
      dress(hills, first, {0.6, 0.2, 0.1}, 4);
      dress(card, second, {0.1, 0.3, 0.7}, 9);
    };
  };
  Pictures both, first, second, plain;
  ASSERT_NO_FATAL_FAILURE(draw({.more = wear(true, true)}, both));
  ASSERT_NO_FATAL_FAILURE(draw({.more = wear(true, false)}, first));
  ASSERT_NO_FATAL_FAILURE(draw({.more = wear(false, true)}, second));
  ASSERT_NO_FATAL_FAILURE(draw({.more = wear(false, false)}, plain));
  std::size_t left = 0, right = 0, off = 0;
  for (std::size_t k = 0; k < both.at(0).size(); ++k) {
    const bool l = first[0][k] != plain[0][k], r = second[0][k] != plain[0][k];
    left += l, right += r;
    if (l && !r) off += both[0][k] != first[0][k];
    if (r && !l) off += both[0][k] != second[0][k];
    if (!l && !r) off += both[0][k] != plain[0][k];
  }
  EXPECT_GT(left, 1000u);
  EXPECT_GT(right, 1000u);
  EXPECT_LT(off, 40u);  // where the two lie in one pixel
}

// Of the hills and the card, whose rotations are of their own.
const auto kPaint = [](const std::string& type, const auto& values, std::vector<U> (*lamps)(eval::test::Package&), double exposure = 0) {
  return [=](eval::test::Package& s, U hills, U card) {
    for (U n = 0; n < s.pkg->composition->nodes.size(); ++n)
      if (auto* light = s.pkg->composition->nodes[n]->kind.AsLight()) light->casts_shadows = false;
      else if (s.pkg->composition->nodes[n]->kind.AsCamera()) s.base(n, P::ExposureEv100, constant({exposure}));
    const std::vector<U> named = lamps(s);
    for (const U n : {hills, card}) {
      const U shader = s.shader(type.starts_with("Shines") ? At::SurfaceMaterial : At::PaintedSurface, type, kLook);
      s.shader_of(shader).lamps = named;
      for (const auto& [name, value] : values) s.shader_value(shader, name, value);
      s.pkg->composition->nodes[n]->kind.AsSurface()->shader = shader;
    }
  };
};

TEST_F(Materials, APaintedSurfaceShowsItsColourWhateverTheExposure) {
  // A sun turned by 0.5 about x and one by 0.7 about y; both shine along their own -z.
  static constexpr double kLux = 6, kLess = 2, kA = 0.5, kB = 0.7;
  const auto lamps = [](eval::test::Package& s) -> std::vector<U> {
    for (U n = 0; n < s.pkg->composition->nodes.size(); ++n)
      if (s.pkg->composition->nodes[n]->kind.AsLight()) s.base(n, P::Illuminance, constant({0}));
    std::vector<U> all;
    for (const auto& [lux, turn] : {std::pair{kLux, std::vector<double>{std::sin(kA / 2), 0, 0, std::cos(kA / 2)}}, {0.0, {0, 0, 0, 1}}, {kLess, {0, std::sin(kB / 2), 0, std::cos(kB / 2)}}}) {
      all.push_back(s.light());
      s.pkg->composition->nodes[all.back()]->kind.AsLight()->casts_shadows = false;
      s.base(all.back(), P::Illuminance, constant({lux})), s.base(all.back(), P::LightColor, constant({1, 1, 1})), s.base(all.back(), P::Rotation, constant(turn));
    }
    all.pop_back();
    return all;
  };
  const Values values = {{"ink", {0.2159, 0.7157, 0.0331}}, {"sun", {0, -std::sin(kA), std::cos(kA)}}, {"other", {std::sin(kB), 0, std::cos(kB)}}, {"lux", {kLux}}, {"less", {kLess}}};
  struct Drawn {
    double exposure;
    bool blurred, rays;
  };
  for (const auto& [exposure, blurred, rays] : {Drawn{0, false, true}, {2, false, true}, {2, true, true}, {0, false, false}}) {  // nothing casts, so a device without rays draws it too
    Pictures out;
    ASSERT_NO_FATAL_FAILURE(draw({.moves = blurred, .steps = blurred ? 8u : 1u, .more = kPaint("Painter", values, +lamps, exposure), .two_views = blurred, .rays = rays}, out));
    std::size_t ink = 0, wrong = 0;
    for (std::size_t k = 0; k + 2 < out.at(0).size(); k += out[0].size() / (kWide * kHigh)) {
      const std::uint8_t* c = out[0].data() + k;
      ink += std::abs(c[0] - 128) <= 1 && std::abs(c[1] - 219) <= 1 && std::abs(c[2] - 51) <= 1;
      wrong += c[0] > 180 && c[1] < 120 && c[2] > 180;
    }
    EXPECT_GT(ink, blurred ? 1000u : 1500u) << exposure << (blurred ? ", while it moves" : "");
    EXPECT_EQ(wrong, 0u) << exposure << (blurred ? ", while it moves" : "");
  }
}

TEST_F(Materials, RepeatedPaintAtACardEdgeReachesItsOwnSurface) {
  const auto none = [](eval::test::Package&) -> std::vector<U> { return {}; };
  Values values = {{"rings", {5.3}}, {"cells", {6.7}}, {"line", {0.08}}};
  Pictures compact, written;
  ASSERT_NO_FATAL_FAILURE(draw({.more = kPaint("Board", values, +none)}, compact));
  values.emplace_back("zero", std::vector<double>{0});
  ASSERT_NO_FATAL_FAILURE(draw({.more = kPaint("BoardWritten", values, +none)}, written));
  EXPECT_EQ(compact, written);  // include the multisurface pixels which the comparison to a dense reference excludes
}

TEST_F(Materials, AHardEdgeInAMaterialIsDrawnWithoutSteps) {
  const auto none = [](eval::test::Package&) -> std::vector<U> { return {}; };
  // Compared well inside the two surfaces: at their borders the exact one looks past them.
  Pictures flat;
  ASSERT_NO_FATAL_FAILURE(draw({.more = kPaint("Flat", Values{{"ink", {0, 1, 0}}, {"share", {1}}}, +none)}, flat));
  const std::size_t each = flat.at(0).size() / (kWide * kHigh);
  const auto inside = [&](std::size_t pixel) {
    const std::size_t x = pixel % kWide, y = pixel / kWide;
    if (!x || !y || x + 1 == kWide || y + 1 == kHigh) return false;
    for (std::size_t k = 0; k < 9; ++k) {
      const std::uint8_t* c = flat[0].data() + ((y + k / 3 - 1) * kWide + x + k % 3 - 1) * each;
      if (c[0] || c[1] != 255 || c[2]) return false;
    }
    return true;
  };
  const auto apart = [&](const std::string& name, const Pictures& drawn, const Pictures& exact) {
    double sum = 0, most = 0;
    std::size_t many = 0, off = 0;
    for (std::size_t k = 0; k < drawn.at(0).size(); ++k) {
      if (!inside(k / each)) continue;
      const double d = double(drawn[0][k]) - exact.at(0).at(k);
      sum += d * d, many += d != 0, off += std::abs(d) > 24, most = std::max(most, std::abs(d));
    }
    const double found = std::sqrt(sum / double(std::max<std::size_t>(many, 1)));
    std::printf("[edges] %s: %.2f rms of 255 over %zu channels that differ, %zu by more than 24, the most %.0f\n", name.c_str(), found, many, off, most);
    return found;
  };
  for (const auto& [name, values, rms] : {std::tuple{"wide", Values{{"rings", {1.7}}, {"cells", {1.3}}, {"line", {0}}}, 5.5}, {"fine", Values{{"rings", {6}}, {"cells", {4}}, {"line", {0}}}, 6.5},
                                          {"with thin lines", Values{{"rings", {1.7}}, {"cells", {1.3}}, {"line", {0.011}}}, 6.5}}) {
    Pictures drawn, exact;
    ASSERT_NO_FATAL_FAILURE(draw({.more = kPaint("Board", values, +none)}, drawn));
    ASSERT_NO_FATAL_FAILURE(draw({.more = kPaint("BoardExactly", values, +none)}, exact));
    EXPECT_LE(apart(name, drawn, exact), rms) << name;
    // A film asks for less: the edges between two areas stay as they are, and a thin line may have a gap here and there. A quick one more.
    for (const auto& [often, more] : {std::pair{materials::Often::Film, 0.5}, {materials::Often::Quick, 6.5}}) {
      ASSERT_NO_FATAL_FAILURE(draw({.more = kPaint("Board", values, +none), .often = often}, drawn));
      EXPECT_LE(apart(name + std::string(often == materials::Often::Film ? ", in a film" : ", quick"), drawn, exact), rms + more) << name;
      // Which pixels are looked at twice hangs on where they are, and not on how the frame's points came to lie.
      Pictures parts;
      ASSERT_NO_FATAL_FAILURE(draw({.dispatch_ns = 300'000, .more = kPaint("Board", values, +none), .often = often}, parts));
      EXPECT_EQ(parts, drawn) << name;
    }
    ASSERT_NO_FATAL_FAILURE(draw({.more = kPaint("ShinesBoard", values, +none)}, drawn));
    ASSERT_NO_FATAL_FAILURE(draw({.more = kPaint("ShinesBoardExactly", values, +none)}, exact));
    EXPECT_LE(apart(std::string(name) + ", lit", drawn, exact), rms) << name;
  }
  // By what a mesh's corners hold, which a formula's surface has none of.
  const auto contours = [&](const std::string& type) {
    return Ask{.more = [=](eval::test::Package& s, U hills, U card) {
      kPaint("Flat", Values{{"ink", {0, 1, 0}}, {"share", {1}}}, +none)(s, hills, card);
      const U shader = s.shader(At::PaintedSurface, type, kLook);
      s.shader_value(shader, "bands", {5}), s.shader_value(shader, "line", {0.03});
      s.pkg->composition->nodes[card]->kind.AsSurface()->shader = shader;
    }, .corners = true};
  };
  Pictures drawn, exact, once;
  ASSERT_NO_FATAL_FAILURE(draw(contours("Contours"), drawn));
  ASSERT_NO_FATAL_FAILURE(draw(contours("ContoursExactly"), exact));
  ASSERT_NO_FATAL_FAILURE(draw(contours("ContoursOnce"), once));
  EXPECT_LE(apart("contours", drawn, exact), 6.5);
  EXPECT_GE(apart("contours, asked once", once, exact), 20);
}

// Where all of a material bends, a film gives it no more places than its first answers were, and still draws it no worse than those.
TEST_F(Materials, AGrainFinerThanThePixelsIsAskedForLessInAFilm) {
  const auto none = [](eval::test::Package&) -> std::vector<U> { return {}; };
  const auto grain = [&](const char* type, materials::Often often, std::uint64_t dispatch_ns = 0) {
    Pictures out;
    draw({.dispatch_ns = dispatch_ns, .more = kPaint(type, Values{{"none", {0}}}, +none), .often = often}, out);
    return out;
  };
  const Pictures once = grain("GrainOnce", materials::Often::Film), still = grain("Grain", materials::Often::Every), film = grain("Grain", materials::Often::Film);
  ASSERT_FALSE(HasFatalFailure());
  // How far beside each other's pixels lie, which is the grain that is left.
  const auto rough = [&](const Pictures& p) {
    const std::size_t each = p.at(0).size() / (kWide * kHigh);
    double sum = 0;
    for (std::size_t y = kHigh / 3; y < 2 * kHigh / 3; ++y)
      for (std::size_t x = kWide / 3; x < 2 * kWide / 3; ++x) {
        const std::size_t at = (y * kWide + x) * each;
        sum += std::pow(double(p[0][at]) - p[0][at + each], 2);
      }
    return std::sqrt(sum / (double(kWide / 3) * (kHigh / 3)));
  };
  std::printf("[grain] asked once %.1f, in a film %.1f, in a still %.1f\n", rough(once), rough(film), rough(still));
  EXPECT_LT(rough(film), 0.95 * rough(once));
  EXPECT_LT(rough(still), 0.8 * rough(film));
  // Drawn in parts, however small: a bound that one point's places pass takes nothing from the picture.
  EXPECT_EQ(grain("Grain", materials::Often::Film, 3'000'000), film);
  EXPECT_EQ(grain("Grain", materials::Often::Every, 3'000'000), still);
}

TEST_F(Materials, APictureLiesUpright) {
  Pictures out;
  const Ask upright{.more = [](eval::test::Package& s, U hills, U card) {
    for (const U n : {hills, card}) {
      const U shader = s.shader(At::PaintedSurface, "Upright", kLook), ramp = s.shader(At::DataTexel, "Ramp", kLook);
      s.shader_value(ramp, "none", {0});
      s.shader_texture(shader, "ramp", {}, ramp);
      s.pkg->composition->nodes[n]->kind.AsSurface()->shader = shader;
    }
  }};
  ASSERT_NO_FATAL_FAILURE(draw(upright, out));
  std::size_t right = 0, wrong = 0;
  for (std::size_t k = 0; k + 2 < out.at(0).size(); k += out[0].size() / (kWide * kHigh)) {
    const std::uint8_t* c = out[0].data() + k;
    right += c[1] > 250 && c[0] < 5 && c[2] < 5;
    wrong += c[0] > 250 && c[1] < 5 && c[2] < 5;
  }
  EXPECT_GT(right, 1000u);
  EXPECT_LT(wrong, 20u);
}

TEST_F(Materials, NothingArrivesOfAPanelSeenFromBehind) {
  const auto lamps = [](eval::test::Package& s) -> std::vector<U> {
    const U n = s.light(0, schema::LightKind::Rectangle);  // above everything, and it shines up
    auto& panel = *s.pkg->composition->nodes[n]->kind.AsLight();
    panel.width = panel.height = 1, panel.casts_shadows = false;
    s.base(n, P::Power, constant({100})), s.base(n, P::LightColor, constant({1, 1, 1})), s.base(n, P::Translation, constant({0, 0, 50})), s.base(n, P::Rotation, constant({1, 0, 0, 0}));
    return {n};
  };
  Pictures out;
  ASSERT_NO_FATAL_FAILURE(draw({.more = kPaint("Behind", Values{{"least", {0.0}}}, +lamps)}, out));
  std::size_t green = 0, wrong = 0;
  for (std::size_t k = 0; k + 2 < out.at(0).size(); k += out[0].size() / (kWide * kHigh)) {
    const std::uint8_t* c = out[0].data() + k;
    green += c[1] > 250 && c[0] < 5 && c[2] < 5;
    wrong += c[0] > 180 && c[1] < 120 && c[2] > 180;
  }
  EXPECT_GT(green, 1000u);
  EXPECT_EQ(wrong, 0u);
}

TEST_F(Materials, PaintIsToldOfTheLightFromAllRound) {
  if (!device->facts().rays.enabled) GTEST_SKIP() << "nothing hides a sky without rays";
  // Under a sky and a fill the painted hills are open, but at the foot of a card that stands on them, seen from above.
  for (const bool moves : {false, true}) {
    std::array<std::size_t, 2> hidden{}, open{};
    for (const bool over : {false, true}) {
      SCOPED_TRACE((moves ? "moving" : "still") + std::string(over ? ", with a card" : ""));
      Ask ask{.moves = moves, .steps = moves ? 4u : 1u, .frames = moves ? 2u : 1u};
      ask.more = [&](eval::test::Package& s, U hills, U) {
        const U sky = s.light(0, schema::LightKind::Sky), fill = s.light(0, schema::LightKind::Fill);
        s.base(sky, P::LightColor, constant({.4, .6, 1})), s.base(sky, P::HorizonColor, constant({.7, .8, 1})), s.base(sky, P::GroundColor, constant({.3, .3, .3}));
        s.base(sky, P::Illuminance, constant({1})), s.base(fill, P::Illuminance, constant({.3}));
        const U shader = s.shader(At::PaintedSurface, "AllRound", kLook);
        s.shader_value(shader, "none", {0});
        s.pkg->composition->nodes[hills]->kind.AsSurface()->shader = shader;
        if (!over) return;
        const U card = s.mesh(0);
        s.resources.back() = card_mesh();
        s.pkg->composition->nodes[card]->kind.AsSurface()->double_sided = true;
        s.base(card, P::Translation, constant({-1.7, -0.6, 0.6})), s.base(card, P::Scale, constant({0.3, 0.3, 0.3}));
        s.base(card, P::Rotation, constant({std::sin(0.785), 0, 0, std::cos(0.785)}));
      };
      Pictures out;
      ASSERT_NO_FATAL_FAILURE(draw(ask, out));
      for (std::size_t k = 0, each = out.at(0).size() / (kWide * kHigh); k + 2 < out[0].size(); k += each) {
        const std::uint8_t* c = out[0].data() + k;
        if (c[1] > 8 || c[2] > 8) continue;
        hidden[over] += c[0] > 60 && c[0] < 225, open[over] += c[0] > 240;
      }
    }
    EXPECT_GT(open[0], 1000u);
    EXPECT_GT(open[1], open[0] / 4);
    EXPECT_GT(hidden[1], hidden[0] + 40);
  }
}

TEST_F(Materials, AnAnswerOfLightIsLight) {
  const auto none = [](eval::test::Package&) -> std::vector<U> { return {}; };
  const Values light = {{"light", {0.8, 0.2, 0.05}}};
  Pictures glows, shines, brighter;
  ASSERT_NO_FATAL_FAILURE(draw({.more = kPaint("Glows", light, +none)}, glows));
  ASSERT_NO_FATAL_FAILURE(draw({.more = kPaint("Shines", light, +none)}, shines));
  ASSERT_NO_FATAL_FAILURE(draw({.more = kPaint("Glows", light, +none, -1.0)}, brighter));
  expect_alike(glows, shines);
  EXPECT_GT(apart(glows.at(0), brighter.at(0)).second, 1000u);
}

// A block of a skin and a flesh over the hills, cut open by a plane that leans: by its own two colours, by a shader that has
// them both, by one that gives the skin alone beside a stated inside, and by one that is told what was stated. And by an Inside: its
// one colour beside a wrong CutColor, a shader's by place, and one that leaves the colour to what is stated;
// and by one that is told how deep it lies, in the block and in a `hollow` one. Or by the one that the whole is Carved out of.
enum class Has { Colours, Shader, Skin, Told, Inside, Matter, Left, Deep, Carved };
struct Block {
  bool hollow = false, glows = false;
  bool missed = false;  // the plane passes above it
  bool tinted = false;  // by its corners, and nothing says what colour it has inside
  bool carried = false;  // it moves, and what cuts it moves along
  double rim = -1;  // of one that is told its depth: how deep another colour goes, with a hard edge
};
std::function<void(eval::test::Package&, U, U)> block(Has has, bool moves, const Block& ask = {}) {
  const auto [hollow, glows, missed, tinted, carried, rim] = ask;
  return [=](eval::test::Package& s, U, U) {
    constexpr double kAngle = 0.5, kSize = 0.9, kLean = 0.6, kRough = 1, kHollow = 0.6;
    const std::vector<double> skin{root10(500), root10(620), root10(400)}, flesh{root10(900), root10(420), root10(300)}, at{0.1, 0.3, 1.2}, on{0.1, 0.3, missed ? 9 : 1.25};
    schema::MeshDataT m;
    for (int side = 0; side < (hollow ? 12 : 6); ++side)
      for (int k = 0; k < 4; ++k) {
        double p[3];
        const double part = side < 6 ? 1 : kHollow, half[3] = {1 * part, 0.7 * part, 0.5 * part};
        const int a = side / 2 % 3, b = (a + 1) % 3, c = (a + 2) % 3;
        const double out = side % 2 ? 1 : -1;  // the hollow's look inwards
        p[a] = out * half[a], p[b] = (k == 1 || k == 2 ? 1 : -1) * (side < 6 ? out : -out) * half[b], p[c] = (k >= 2 ? 1 : -1) * half[c];
        for (const double x : p) m.positions.push_back(float(x));
        if (tinted) m.colors.insert(m.colors.end(), {0.2f + 0.2f * float(k), 0.5f, 0.9f});
        m.uvs.push_back(0.3f), m.uvs.push_back(0.7f), m.uvs2.push_back(0.2f), m.uvs2.push_back(0.4f);
        if (k == 3)
          for (const U i : {0u, 1u, 2u, 0u, 2u, 3u}) m.indices.push_back(U(4 * side) + i);
      }
    flatbuffers::FlatBufferBuilder b;
    b.ForceDefaults(true);
    const U n = s.mesh(0);
    s.resources.back() = eval::test::finish(b, schema::MeshData::Pack(b, &m));
    s.base(n, P::Rotation, constant({0, 0, std::sin(kAngle / 2), std::cos(kAngle / 2)}));
    s.base(n, P::Scale, constant({kSize, kSize, kSize}));
    const auto stand = [&](U node, const std::vector<double>& p, std::vector<double> by) {
      for (std::size_t c = 0; c < 3; ++c) by[c] += p[c];
      s.tween(node, P::Translation, s.t().root, constant(p), constant(by));
    };
    if (carried) stand(n, at, {0.8, 0, 0.3});
    else s.base(n, P::Translation, constant(at));
    schema::NodeKindUnion k;
    k.Set(schema::CutterT{});
    const U cutter = s.add(std::move(k), 0, "HalfSpace");
    s.base(cutter, P::Rotation, constant({std::sin(kLean / 2), 0, 0, std::cos(kLean / 2)}));
    if (carried) stand(cutter, on, {0.8, 0, 0.3});
    else if (moves) stand(cutter, on, {0, 0, -0.5});
    else s.base(cutter, P::Translation, constant(on));
    s.pkg->composition->nodes[n]->cut_by = {cutter};
    Surface& of = *s.pkg->composition->nodes[n]->kind.AsSurface();
    of.body = true;
    const bool wrong = has == Has::Inside || has == Has::Matter || has == Has::Deep;
    if (!tinted && has != Has::Shader) s.base(n, P::CutColor, constant(wrong ? std::vector<double>{0, 1, 0} : flesh));
    if (has >= Has::Inside || glows) {
      schema::NodeKindUnion i;
      i.Set(schema::InsideT{});
      const U inside = s.add(std::move(i), 0, "Inside");
      s.pkg->composition->nodes[n]->kind.AsSurface()->inside = inside;
      if (glows) s.shader_value(inside, "light", {30, 90, 10});
      if (has == Has::Inside) {
        s.shader_value(inside, "color", flesh);
      } else if (has == Has::Carved) {
        const U shader = s.shader(At::Matter, "MatterLeft", kLook);
        s.shader_value(shader, "none", {0});
        s.pkg->composition->nodes[n]->kind.AsSurface()->shader = shader;
      } else if (has > Has::Inside) {
        const U shader = s.shader(At::Matter, has == Has::Matter ? "MatterInside" : has == Has::Deep ? rim < 0 ? "MatterDeep" : "MatterRim" : "MatterLeft", kLook);
        s.pkg->composition->nodes[inside]->kind.AsInside()->shader = shader;
        if (has == Has::Left) {
          s.shader_value(shader, "none", {0});
        } else {
          Surface& body = *s.pkg->composition->nodes[n]->kind.AsSurface();
          body.at_rest = {2, 0, 0, 0, 3, 0, 0, 0, 0.25, 1, 0, 0};
          s.base(n, P::RestSize, constant({1, 1, 2}));  // so that x, y, z are 2x + 1, 3y, z / 2
          if (has == Has::Deep) {
            s.shader_value(shader, "base", flesh);
            if (rim >= 0) s.shader_value(shader, "rim", {root10(100), root10(900), root10(800)}), s.shader_value(shader, "edge", {rim});
            else s.shader_value(shader, "middle", {1, 0, 0}), s.shader_value(shader, "half", {2, 2.1, .25}), s.shader_value(shader, "hollow", {hollow ? kHollow : 0});
            s.base(n, P::BaseColor, constant(skin)), s.base(n, P::Metalness, constant({0})), s.base(n, P::Roughness, constant({kRough}));
            return;
          }
          const double across = std::sin(kLean), up = std::cos(kLean);
          s.shader_value(shader, "base", flesh), s.shader_value(shader, "low", {-1.01, -2.11, -.251}), s.shader_value(shader, "high", {3.01, 2.11, .251});
          s.shader_value(shader, "on", {1, 0, (on[2] - at[2]) / kSize / 2}), s.shader_value(shader, "wide", {carried ? 0 : 2 * 6.5 / kHigh / kSize});  // paths ask by other widths than a view's
          s.shader_value(shader, "out", moves ? std::vector<double>{0, 0, 0} : std::vector<double>{-std::sin(kAngle) * across / 2, -std::cos(kAngle) * across / 3, up * 2});
        }
      }
    }
    if (has == Has::Colours || has >= Has::Inside) {
      s.base(n, P::BaseColor, constant(skin)), s.base(n, P::Metalness, constant({0})), s.base(n, P::Roughness, constant({kRough}));
      return;
    }
    const U shader = s.shader(At::SurfaceMaterial, has == Has::Skin ? "Same" : "Open", kLook);
    of.shader = shader;
    s.shader_value(shader, "rough", {kRough});
    if (has == Has::Skin) {
      s.shader_value(shader, "base", skin), s.shader_value(shader, "metal", {0}), s.base(n, P::Roughness, constant({kRough})), s.base(n, P::Metalness, constant({0}));
      return;
    }
    s.shader_value(shader, "skin", skin), s.shader_value(shader, "flesh", flesh);
    s.shader_value(shader, "turn", {std::cos(kAngle), std::sin(kAngle)}), s.shader_value(shader, "size", {kSize}), s.shader_value(shader, "at", at);
    s.shader_value(shader, "on", on), s.shader_value(shader, "out", {0, -std::sin(kLean), std::cos(kLean)});
    s.shader_value(shader, "given", {double(has == Has::Told)}), s.shader_value(shader, "moves", {double(moves)});
  };
}

// A cap that gets a new mesh every step must not ask for the light at the cutter's origin, where
// its visibility matrix puts it while another mesh is showing. A shader sees the body, not the cutter.
TEST_F(Materials, ASlidingSectionKeepsItsLightAndItsBodysMaterial) {
  if (device->deviceClass() != gpu::DeviceClass::VulkanCore || !device->facts().rays.enabled) GTEST_SKIP();
  Pictures steps, colour, matter;
  ASSERT_NO_FATAL_FAILURE(draw({.steps = 8, .more = block(Has::Colours, true)}, steps));
  ASSERT_NO_FATAL_FAILURE(draw({.steps = 8, .more = block(Has::Colours, true), .two_views = true}, colour));
  ASSERT_NO_FATAL_FAILURE(draw({.steps = 8, .more = block(Has::Matter, true), .two_views = true}, matter));
  expect_alike(colour, matter);
  EXPECT_LT(off(steps.at(0), colour.at(0)).second, 3.);
}

TEST_F(Materials, ACutFaceWearsItsBodysAtThePlaceInside) {
  for (const bool moves : {false, true}) {
    SCOPED_TRACE(moves ? "moving" : "still");
    const Ask as{.steps = moves ? 4u : 1u, .frames = moves ? 2u : 1u};
    const auto drawn = [&](Has has, Pictures& out, const Block& how = {}) {
      Ask ask = as;
      ask.more = block(has, moves, how);
      draw(ask, out);
    };
    Pictures none, own;
    ASSERT_NO_FATAL_FAILURE(draw(as, none));
    ASSERT_NO_FATAL_FAILURE(drawn(Has::Colours, own));
    EXPECT_GT(apart(none.at(0), own.at(0)).second, 1000u);
    for (const Has has : {Has::Shader, Has::Skin, Has::Told, Has::Inside, Has::Matter, Has::Left, Has::Deep}) {
      SCOPED_TRACE(int(has));
      Pictures out;
      ASSERT_NO_FATAL_FAILURE(drawn(has, out));
      expect_alike(own, out);
    }
    Pictures plain, deep;
    ASSERT_NO_FATAL_FAILURE(drawn(Has::Colours, plain, {.hollow = true}));
    ASSERT_NO_FATAL_FAILURE(drawn(Has::Deep, deep, {.hollow = true}));
    {
      SCOPED_TRACE(testing::Message() << "hollow" << (moves ? ", moving" : ""));
      expect_alike(plain, deep);
    }
    // An edge by the depth has no steps: a pixel on it is asked at places of its own, each as deep as it lies.
    if (!moves) {
      Pictures hard, rim, core;
      ASSERT_NO_FATAL_FAILURE(drawn(Has::Deep, hard, {.rim = 0.1}));
      ASSERT_NO_FATAL_FAILURE(drawn(Has::Deep, rim, {.rim = 100}));
      ASSERT_NO_FATAL_FAILURE(drawn(Has::Deep, core, {.rim = 0}));
      const std::size_t each = hard.at(0).size() / (kWide * kHigh);
      std::size_t mixed = 0, outside = 0;
      for (std::size_t k = 0; k < hard[0].size(); k += each) {  // by its red, which the two have far apart
        const int is = hard[0][k], a = rim.at(0).at(k), b = core.at(0).at(k);
        mixed += std::min(std::abs(is - a), std::abs(is - b)) > 12 && std::abs(a - b) > 40, outside += is < std::min(a, b) - 12 || is > std::max(a, b) + 12;
      }
      std::printf("[edges] a rim inside: %zu pixels between its two colours\n", mixed);
      EXPECT_GT(mixed, 40u);
      EXPECT_EQ(outside, 0u);
    }
    // And what glows inside does beside a skin's shader that knows nothing of it, and beside a skin of the same stuff.
    Pictures inside, told, carved;
    ASSERT_NO_FATAL_FAILURE(drawn(Has::Inside, inside, {.glows = true}));
    ASSERT_NO_FATAL_FAILURE(drawn(Has::Told, told, {.glows = true}));
    ASSERT_NO_FATAL_FAILURE(drawn(Has::Carved, carved, {.glows = true}));
    EXPECT_GT(apart(own.at(0), inside.at(0)).second, 1000u);
    for (const auto& [name, one] : {std::pair{"glows, told", &told}, std::pair{"glows, carved", &carved}}) {
      SCOPED_TRACE(name);
      // They are sent the same light but for the ten bits that a shader's colour is handed on in, by which it may be told at other places.
      for (std::size_t k = 0; k < inside.size(); ++k) {
        const auto [most, many] = apart(inside.at(k), one->at(k));
        EXPECT_LT(most, 24) << "frame " << k;
        EXPECT_LT(many, inside.at(k).size() / 100) << "frame " << k;
      }
    }
    // A colour that nobody states is the mean of the skin's.
    Pictures tinted, left;
    ASSERT_NO_FATAL_FAILURE(drawn(Has::Colours, tinted, {.tinted = true}));
    ASSERT_NO_FATAL_FAILURE(drawn(Has::Left, left, {.tinted = true}));
    EXPECT_GT(apart(own.at(0), tinted.at(0)).second, 1000u);
    {
      SCOPED_TRACE("tinted");
      expect_alike(tinted, left);
    }
    // Where the Cutter takes nothing, no shader is worn, and the frame is lit as ever.
    Pictures whole, missed;
    ASSERT_NO_FATAL_FAILURE(drawn(Has::Colours, whole, {.missed = true}));
    ASSERT_NO_FATAL_FAILURE(drawn(Has::Left, missed, {.missed = true}));
    SCOPED_TRACE("missed");
    expect_alike(whole, missed);
  }
}

// With all the light each ray knows the block where its own moment has it, and a place in the cut is told as one of the body whichever that is.
TEST_F(Materials, AllTheLightAsksInTheCutOfWhatMoves) {
  if (!device->facts().rays.enabled) GTEST_SKIP() << "no rays";
  Pictures still, own, told;
  ASSERT_NO_FATAL_FAILURE(draw({.steps = 4, .more = block(Has::Inside, false), .sums = 7}, still));
  ASSERT_NO_FATAL_FAILURE(draw({.steps = 4, .more = block(Has::Inside, false, {.carried = true}), .sums = 7}, own));
  ASSERT_NO_FATAL_FAILURE(draw({.steps = 4, .more = block(Has::Matter, false, {.carried = true}), .sums = 7}, told));
  EXPECT_GT(apart(still.at(0), own.at(0)).second, 1000u);
  const auto [mean, root] = off(own.at(0), told.at(0));
  std::printf("[asked] the cut of what moves: %.3f codes in the mean, %.3f rms\n", mean, root);
  EXPECT_LT(std::abs(mean), .1);
  EXPECT_LT(root, 1.5);
}

// A wide panel in the place of the sun, and before it a card that throws a soft shadow on what lies under it.
U in_soft_shadow(eval::test::Package& s, std::vector<double> at) {
  for (U n = 0; n < s.pkg->composition->nodes.size(); ++n)
    if (s.pkg->composition->nodes[n]->kind.AsLight()) s.base(n, P::Illuminance, constant({0}));
  const U sun = s.light(0, schema::LightKind::Rectangle);
  auto& light = *s.pkg->composition->nodes[sun]->kind.AsLight();
  light.width = light.height = 1.6, light.casts_shadows = true;
  s.base(sun, P::Power, constant({900})), s.base(sun, P::LightColor, constant({1, 1, 1})), s.base(sun, P::Translation, constant({-1.4, 1, 5}));
  const U over = s.mesh(0);
  s.resources.back() = card_mesh();
  s.pkg->composition->nodes[over]->kind.AsSurface()->double_sided = true;
  s.base(over, P::Translation, constant(at)), s.base(over, P::Scale, constant({0.35, 0.35, 0.35}));
  return sun;
}
/// The two tables of a shader `OfTables`: four rows of the 240 hold `row`, and one texel of the other, 37 by 5, says where they are.
void tables(eval::test::Package& s, U shader, const std::vector<double>& row) {
  constexpr U kFirst = 206;
  for (U k = 0; k < 240; ++k) s.shader_value(shader, "rows", k >= kFirst && k < kFirst + 4 ? row : std::vector<double>{0.7, 0.9, 5, 3}, k);
  std::vector<float> which(37 * 5, 3);
  which[2 * 37 + 17] = float(kFirst);
  const U grid = s.grid({eval::test::axis(37, 0, 1), eval::test::axis(5, 0, 1)});
  s.grid_column(grid, "numbers", 1, eval::test::column_data(which));
  s.shader_grid(shader, "which", grid, 0);
}
void of_marks(eval::test::Package& s, U sun, std::initializer_list<U> nodes, double size, const std::string& type = "Marks") {
  for (const U n : nodes) {
    const U shader = s.shader(At::PaintedSurface, type, kLook);
    s.shader_of(shader).lamps = {sun};
    s.shader_value(shader, "salt", {double(n)});
    if (type == "MarksOfTables") tables(s, shader, {size, 0.2, 0.3, 0});
    else s.shader_value(shader, "size", {size}), s.shader_value(shader, "least", {0.2});
    s.pkg->composition->nodes[n]->kind.AsSurface()->shader = shader;
    s.pkg->composition->nodes[n]->kind.AsSurface()->casts_shadows = false;
  }
}

// ---- Copies for the rows of a table, each with its own numbers of its row ---------------------------------------------------

/// Twelve bent cards, turned, small and coloured as their rows say, over a floor; copies, or a node each with a shader of
/// its own. `told`: of the material that holds every part of its point against those numbers, or of one of constants.
struct Swarm : eval::test::Rows {
  static constexpr U kRows = 12;
  bool copies = true, told = false, moves = false, clear = false;  // clear: each as much as its row says
  bool rolling = false;
  bool marks = false;  // painted in brush marks, in the soft shadow of a card that stands still
  bool carved = false;  // out of a Matter, each with a metal, a polish and a light of its own
  bool lights = true;   // and these light others
  bool beside = false;  // the floor goes along, whatever the copies do
  bool halves = false;  // red without the lamp and green with it, under a card that goes past
  bool ruled = false;   // its colour is a formula's, which goes by numbers that are infinite, -0 or none for every other row
  U sun = 0, ruled_table = 0;
  static double share(U k) { return 0.3 + 0.05 * k; }
  static double angle(U k) { return 0.5 * k; }
  static double size(U k) { return 0.2 + 0.01 * k; }
  static std::vector<double> at(U k) { return {-3.3 + 1.32 * (k % 6), k < 6 ? 0.8 : -0.8, 0.05 * k}; }
  static std::vector<double> base_of(U k) { return {root10(200 + 60 * k), root10(500), root10(900 - 50 * k)}; }
  static double rough(U k) { return (100. + 10 * k) / 255; }
  static double metal(U k) { return k % 3 == 0 ? 1 : 0; }
  static std::vector<double> glow(U k) { return {k % 2 ? 0.2 : 0., 0.02 * k, 0.}; }

  std::uint32_t card(U parent) {
    const U n = mesh(parent);
    resources.back() = card_mesh(false, rolling);
    pkg->composition->nodes[n]->kind.AsSurface()->double_sided = true;
    if (told || !lights) pkg->composition->nodes[n]->kind.AsSurface()->lights_others = 0;
    return n;
  }
  /// The value of each field, by the row's columns or by the numbers of row `k`.
  U material(const std::function<schema::ValueUnion(int column, U width)>& of) {
    if (rolling) {
      const U shader = this->shader(At::PaintedSurface, "Rolling", kLook);
      shader_of(shader).lamps = {sun};
      shader_value(shader, "tolerance", {.00001});
      return shader;
    }
    if (halves) {
      const U shader = this->shader(At::PaintedSurface, "Halves", kLook);
      shader_of(shader).lamps = {sun}, shader_value(shader, "least", {0.25});
      return shader;
    }
    if (marks) {
      const U shader = this->shader(At::PaintedSurface, "Marks", kLook);
      shader_of(shader).lamps = {sun};
      shader_value(shader, "size", {1.0}), shader_value(shader, "least", {0.2}), shader_value(shader, "salt", {0});
      return shader;
    }
    if (ruled) return rule(of);
    const U shader = this->shader(carved ? At::Matter : At::SurfaceMaterial, carved ? "MatterSame" : told ? "Told" : "Same", kLook);
    const auto give = [&](const char* field, int column, U width) {
      const U v = shader_value(shader, field, std::vector<double>(width, 0));
      pkg->composition->nodes[v]->properties.clear();
      base(v, P::ShaderElement, of(column, width));
    };
    give("base", 0, 3);
    if (carved) return shader;
    give("rough", 1, 1);
    shader_value(shader, "metal", {0});
    if (!told) return shader;
    give("turn", 2, 2), give("size", 3, 1), give("at", 4, 3);
    shader_value(shader, "eye", {kCamera});
    shader_value(shader, "formula", {0});
    return shader;
  }
  U rule(const std::function<schema::ValueUnion(int column, U width)>& of) {
    const U shader = this->shader(At::SurfaceMaterial, "Ruled", kLook);
    const auto one = [&](const std::string& field, U element, schema::ValueUnion value) {
      const U v = shader_value(shader, field, {0}, element);
      pkg->composition->nodes[v]->properties.clear();
      base(v, P::ShaderElement, std::move(value));
    };
    // Of what it is given: the colour, then infinite or 1, -0 or -1, and no number or 1.
    eval::Builder f;
    const auto odd = lt(f.constant(2), f.param(4)), under = lt(f.op(eval::ExprOp::Atan2, f.param(5), f.constant(-1)), f.constant(0));
    const auto kept = select(odd, select(under, f.constant(1), f.constant(0)), f.param(6));
    std::vector<U> out;
    for (U c = 0; c < 3; ++c) out.push_back((f.param(1 + c) * kept).id);
    shader_formula(shader, "rule", 1, f.graph, out);
    one("rough", 0, of(1, 1));
    const auto zero = b.constant(0);
    const auto number = [&](U element, eval::E e) { one("rule.given", element, eval::test::expr({e.id, zero.id, zero.id, zero.id})); };
    for (U c = 0; c < 3; ++c) number(c, b.column(reads(ruled_table, 0, c)));
    const auto odd_row = b.column(reads(ruled_table, 7, 0));
    number(3, b.constant(1) / odd_row), number(4, -odd_row), number(5, odd_row / odd_row);
    return shader;
  }
  static std::vector<double> number(int column, U k) {
    switch (column) {
      case 0: return base_of(k);
      case 1: return {rough(k)};
      case 2: return {std::cos(angle(k)), std::sin(angle(k))};
      case 3: return {size(k)};
      default: return at(k);
    }
  }
  std::shared_ptr<const scene::OpenedScene> open(U of_frames) {
    const U span = frames(std::max(of_frames, 2u));
    t().root = span;
    base(camera(), P::Translation, constant({0, 0, kCamera}));
    base(light(), P::Rotation, constant({std::sin(0.3), 0.1, 0, std::cos(0.3)}));
    const auto u = b.param(0), v = b.param(1);
    const U floor = surface(0, u * 14.0 - 7.0, v * 9.0 - 5.0, b.constant(-1.5), 2);
    base(floor, P::BaseColor, constant({0.4, 0.4, 0.45}));
    if (beside) tween(floor, P::Translation, span, constant({0, 0, 0}), constant({0.2, 0, 0}));
    if (rolling) sun = light();
    if (marks) sun = in_soft_shadow(*this, {-0.6, -0.4, 1.4});
    if (halves) {
      sun = light(), pkg->composition->nodes[sun]->kind.AsLight()->casts_shadows = true;
      const U over = card(0);
      tween(over, P::Translation, span, constant({-2.4, -1.85, 2.4}), constant({0.4, -1.85, 2.4})), base(over, P::Scale, constant({0.5, 0.5, 0.5}));  // beside them in the picture
    }
    const auto drift = [&](U n) { if (moves) tween(n, P::Translation, span, constant({0, 0, 0}), constant({0.7, 0.2, 0})); };
    if (copies) {
      const U rows = table(kRows);
      constexpr std::array<std::uint8_t, 5> widths{3, 1, 2, 1, 3};
      for (int c = 0; c < 5; ++c) {
        std::vector<float> all;
        for (U k = 0; k < kRows; ++k)
          for (const double x : number(c, k)) all.push_back(float(x));
        constants(rows, "c" + std::to_string(c), c == 0 ? Kind::Light : Kind::Number, widths[std::size_t(c)], all);
      }
      std::vector<float> turns;
      for (U k = 0; k < kRows; ++k)
        for (const double x : {0., 0., std::sin(angle(k) / 2), std::cos(angle(k) / 2)}) turns.push_back(float(x));
      constants(rows, "turning", Kind::Turn, 4, turns);
      std::vector<double> places;
      for (U k = 0; k < kRows; ++k) std::ranges::copy(at(k), std::back_inserter(places));
      column(rows, "place", Kind::Place, 3, schema::ColumnSource::Constant).data = std::make_unique<schema::ResourceRef>(ref(eval::test::numbers({}, places)));
      schema::CopiesT c;
      c.table = rows, c.place = 6, c.turn = 5, c.size = 3;
      schema::NodeKindUnion kind;
      kind.Set(std::move(c));
      const U n = add(std::move(kind), 0, "Copies");
      drift(n);
      if (rolling) tween(n, P::Rotation, span, constant({0, 0, 0, 1}), constant({0, 0, 1, 0}));
      if (ruled) {
        std::vector<float> odd;
        for (U k = 0; k < kRows; ++k) odd.push_back(float(k % 2));
        constants(rows, "odd", Kind::Number, 1, odd), ruled_table = rows;
      }
      const U shader = material([&](int column, U width) {
        std::vector<U> out;
        for (U x = 0; x < width; ++x) out.push_back(b.column(reads(rows, U(column), x)).id);
        while (out.size() < 4) out.push_back(b.constant(0).id);
        return eval::test::expr(out);
      });
      const U of = card(n);
      pkg->composition->nodes[of]->kind.AsSurface()->shader = shader;
      if (clear) {
        std::vector<float> all;
        for (U k = 0; k < kRows; ++k) all.push_back(float(share(k)));
        constants(rows, "share", Kind::Number, 1, all);
        base(of, P::Opacity, eval::test::expr({b.column(reads(rows, 7, 0)).id}));
      }
      if (carved) {
        std::vector<float> metals, roughs, glows;
        for (U k = 0; k < kRows; ++k) {
          metals.push_back(float(metal(k))), roughs.push_back(float(rough(k)));
          for (const double x : glow(k)) glows.push_back(float(x));
        }
        constants(rows, "metal", Kind::Number, 1, metals), constants(rows, "polish", Kind::Number, 1, roughs), constants(rows, "glow", Kind::Light, 3, glows);
        base(of, P::Metalness, eval::test::expr({b.column(reads(rows, 7, 0)).id}));
        base(of, P::Roughness, eval::test::expr({b.column(reads(rows, 8, 0)).id}));
        base(of, P::Emission, eval::test::expr({b.column(reads(rows, 9, 0)).id, b.column(reads(rows, 9, 1)).id, b.column(reads(rows, 9, 2)).id}));
      }
    } else {
      const U all = group();
      drift(all);
      for (U k = 0; k < kRows; ++k) {
        const U shader = material([&](int column, U) {
          auto v = number(column, k);
          v.resize(4, 0);
          return constant(v);
        });
        const U n = card(all);
        pkg->composition->nodes[n]->kind.AsSurface()->shader = shader;
        base(n, P::Translation, constant(at(k))), base(n, P::Scale, constant({size(k), size(k), size(k)}));
        base(n, P::Rotation, constant({0, 0, std::sin(angle(k) / 2), std::cos(angle(k) / 2)}));
        if (carved) base(n, P::Metalness, constant({metal(k)})), base(n, P::Roughness, constant({rough(k)})), base(n, P::Emission, constant(glow(k)));
        if (clear) base(n, P::Opacity, constant({share(k)})), pkg->composition->nodes[n]->kind.AsSurface()->casts_shadows = false;
      }
    }
    ir::Diagnostics d;
    std::shared_ptr<const scene::OpenedScene> out;
    if (auto package = daemon::jobs::build_package(wire(), d)) out = scene::OpenedScene::open(std::move(package->file), d);
    EXPECT_TRUE(out) << eval::test::messages(d);
    return out;
  }
};
/// Places are rounded apart: a few pixels of an edge, never a side.
void expect_near(const Pictures& a, const Pictures& b) {
  ASSERT_EQ(a.size(), b.size());
  for (std::size_t k = 0; k < a.size(); ++k) {
    const auto [most, many] = apart(a[k], b[k]);
    EXPECT_LT(many, a[k].size() / 500) << "frame " << k << ": by up to " << most;
  }
}

TEST_F(Materials, ACopyWearsTheMaterialWithItsRowsNumbers) {
  for (const bool told : {false, true})
    for (const bool moves : {false, true}) {
      const Ask ask{.steps = moves ? 4u : 1u, .frames = moves ? 2u : 1u};
      Pictures copies, nodes;
      Swarm of_rows, of_nodes;
      of_rows.told = of_nodes.told = told, of_rows.moves = of_nodes.moves = moves, of_nodes.copies = false;
      if (told && moves) continue;  // its numbers say where each stands at rest
      ASSERT_NO_FATAL_FAILURE(draw(of_rows.open(ask.frames), ask, copies));
      ASSERT_NO_FATAL_FAILURE(draw(of_nodes.open(ask.frames), ask, nodes));
      expect_near(copies, nodes);
      EXPECT_GT(*std::ranges::max_element(copies.at(0)) - *std::ranges::min_element(copies.at(0)), 100);
      if (told) {  // no bright one
        Swarm plain;
        Pictures same;
        ASSERT_NO_FATAL_FAILURE(draw(plain.open(1), ask, same));
        expect_near(copies, same);
      }
    }
}

// Every one is there, and none is black: an infinite number, -0 and one that is none come to the formula as they are.
TEST_F(Materials, WhatAFormulaOfACopyGoesByIsItsRows) {
  Pictures ruled, plain;
  Swarm of_rule, same;
  of_rule.ruled = true;
  ASSERT_NO_FATAL_FAILURE(draw(of_rule.open(1), {}, ruled));
  ASSERT_NO_FATAL_FAILURE(draw(same.open(1), {}, plain));
  expect_near(ruled, plain);
}

TEST_F(Materials, ACopyOfWhatIsCarvedHasItsRowsPolishAndLight) {
  Pictures copies, nodes, plain;
  for (const bool lights : {false, true}) {
    SCOPED_TRACE(lights ? "lights others" : "is only seen");
    Swarm of_rows, of_nodes;
    of_rows.carved = of_nodes.carved = true, of_rows.lights = of_nodes.lights = lights, of_nodes.copies = false;
    ASSERT_NO_FATAL_FAILURE(draw(of_rows.open(1), {}, copies));
    ASSERT_NO_FATAL_FAILURE(draw(of_nodes.open(1), {}, nodes));
    if (!lights) {
      expect_near(copies, nodes);
      continue;
    }
    // What they send on is measured by rays that go to the copies by the brightest of them, and to things by each: a dark metal shows by
    // how little the two are apart.
    const auto [most, many] = apart(copies.at(0), nodes.at(0));
    EXPECT_LE(most, 8);
    EXPECT_LT(many, copies.at(0).size() / 100);
  }
  Swarm same;
  ASSERT_NO_FATAL_FAILURE(draw(same.open(1), {}, plain));  // neither metal nor light
  EXPECT_GT(apart(copies.at(0), plain.at(0)).second, copies.at(0).size() / 50);
}

TEST_F(Materials, TheMarksOfACopyGoWithIt) {
  if (!device->facts().rays.enabled) GTEST_SKIP() << "no shadows without rays";
  // Beside what moves the kernels that go by where things were are asked, of copies which have no such table.
  for (const auto& [moves, beside] : {std::pair{false, false}, {true, false}, {false, true}}) {
    SCOPED_TRACE(moves ? "moving" : beside ? "at rest beside what moves" : "at rest");
    const bool blurred = moves || beside;
    const Ask ask{.steps = blurred ? 4u : 1u, .frames = blurred ? 2u : 1u, .two_views = blurred};
    Pictures copies, nodes;
    Swarm of_rows, of_nodes;
    of_rows.beside = of_nodes.beside = beside;
    of_rows.marks = of_nodes.marks = true, of_rows.moves = of_nodes.moves = moves, of_nodes.copies = false;
    ASSERT_NO_FATAL_FAILURE(draw(of_rows.open(ask.frames), ask, copies));
    ASSERT_NO_FATAL_FAILURE(draw(of_nodes.open(ask.frames), ask, nodes));
    expect_near(copies, nodes);
  }
}

TEST_F(Materials, AShadowThatGoesPastACopyIsSmearedInItsOwnTones) {
  if (!device->facts().rays.enabled) GTEST_SKIP() << "no shadows without rays";
  const Ask ask{.steps = 4, .frames = 2, .two_views = true};
  Pictures copies, nodes;
  Swarm of_rows, of_nodes;
  of_rows.halves = of_nodes.halves = true, of_nodes.copies = false;
  ASSERT_NO_FATAL_FAILURE(draw(of_rows.open(ask.frames), ask, copies));
  ASSERT_NO_FATAL_FAILURE(draw(of_nodes.open(ask.frames), ask, nodes));
  expect_near(copies, nodes);
  for (const Pictures& of : {copies, nodes}) {
    std::size_t smeared = 0, between = 0;
    for (std::size_t k = 0, each = of.at(0).size() / (kWide * kHigh); k + 2 < of[0].size(); k += each) {
      const std::uint8_t* c = of[0].data() + k;
      smeared += c[0] > 80 && c[1] > 80 && c[2] < 60, between += c[2] > c[0] + 40 && c[2] > c[1] + 40;
    }
    std::printf("[materials] %zu pixels go from red to green, %zu show what lies between\n", smeared, between);
    EXPECT_GT(smeared, 100u);
    EXPECT_LT(between, 10u);
  }
}

TEST_F(Materials, ACopyLetsAsMuchLightThroughAsItsRowSays) {
  for (const bool moves : {false, true}) {
    const Ask ask{.steps = moves ? 4u : 1u, .frames = moves ? 2u : 1u, .two_views = moves};
    Pictures copies, nodes, solid;
    Swarm of_rows, of_nodes, opaque;
    of_rows.clear = of_nodes.clear = true, of_rows.moves = of_nodes.moves = opaque.moves = moves, of_nodes.copies = false;
    ASSERT_NO_FATAL_FAILURE(draw(of_rows.open(ask.frames), ask, copies));
    ASSERT_NO_FATAL_FAILURE(draw(of_nodes.open(ask.frames), ask, nodes));
    ASSERT_NO_FATAL_FAILURE(draw(opaque.open(ask.frames), ask, solid));
    expect_near(copies, nodes);
    EXPECT_GT(apart(copies.at(0), solid.at(0)).second, copies.at(0).size() / 50);
  }
}

TEST_F(Materials, AMaterialIsToldTheColourAndTheValueOfItsVertices) {
  const auto dress = [](const std::string& type) {
    return [=](eval::test::Package& s, U, U card) {
      const U shader = s.shader(At::SurfaceMaterial, type, kLook);
      s.shader_value(shader, "base", {0.2, 0.5, 0.3});
      if (type == "Same") s.shader_value(shader, "metal", {0}), s.shader_value(shader, "rough", {0.6});
      s.pkg->composition->nodes[card]->kind.AsSurface()->shader = shader;
    };
  };
  Pictures told, same;
  ASSERT_NO_FATAL_FAILURE(draw({.more = dress("Vertices"), .corners = true}, told));
  ASSERT_NO_FATAL_FAILURE(draw({.more = dress("Same"), .corners = true}, same));
  expect_alike(told, same);
}

TEST_F(Materials, ANormalMapLiesAlikeWithTheMeshsTangentsAndWithout) {
  // (u, v) turned, stretched and, the second time, mirrored.
  for (const double hand : {1., -1.}) {
    const auto dress = [&](bool told) {
      return [=](eval::test::Package& s, U, U card) {
        schema::MeshDataT m;
        m.positions = {-2, -2, 0, 2, -2, 0, 2, 2, 0, -2, 2, 0}, m.normals = {0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1};
        m.indices = {0, 1, 2, 0, 2, 3};
        for (int k = 0; k < 4; ++k) {
          const double x = m.positions[3 * k], y = m.positions[3 * k + 1];
          m.uvs.insert(m.uvs.end(), {(.6 * x + .8 * y) * .3, hand * (-.8 * x + .6 * y) * .2});
          if (told) m.tangents.insert(m.tangents.end(), {.6, .8, 0, hand});
        }
        flatbuffers::FlatBufferBuilder b;
        b.ForceDefaults(true);
        s.resources[s.pkg->composition->nodes[card]->kind.AsSurface()->source.AsMeshResource()->data->index()] = eval::test::finish(b, schema::MeshData::Pack(b, &m));
        const U shader = s.shader(At::SurfaceMaterial, "Leant", kLook);
        s.shader_value(shader, "by", {.35, .5, .79});
        s.pkg->composition->nodes[card]->kind.AsSurface()->shader = shader;
      };
    };
    Pictures told, own;
    ASSERT_NO_FATAL_FAILURE(draw({.more = dress(true)}, told));
    ASSERT_NO_FATAL_FAILURE(draw({.more = dress(false)}, own));
    expect_alike(told, own);
  }
}

// Between two samples that are bent the other way each and have values on both sides of what the shader looks for.
TEST_F(Materials, AMaterialIsToldTheColourTheValueAndThePatternsPlaceOfAMeshThatBends) {
  namespace st = shapes::testing;
  const auto blobs = std::make_shared<st::Blobs>();
  // The hills are a formula's: on the grid that they have, on one 5 times as fine, or cut by the picture.
  enum class Grid { Stated, Fine, Cut };
  const auto dress = [&](const std::string& type, bool bent, Grid grid = Grid::Stated, double at = .5) {
    return [=](eval::test::Package& s, U hills, U card) {
      constexpr U kCells = 8;
      // How far a triangle may be from the hills at rest. By the picture that is a quarter of a pixel, of which this small one has
      // few, and more where no triangle is smaller than four of them.
      const double kHigh = grid == Grid::Cut ? 0.03 : 0.01;
      auto& formula = *s.pkg->composition->nodes[hills]->kind.AsSurface()->source.AsParametricSurface();
      if (grid == Grid::Fine) formula.u_samples = formula.v_samples = 201;  // (with hundreds of triangles in a pixel an outline has dark dots)
      if (grid == Grid::Cut) formula.u_patches = formula.v_patches = 1;
      // Where a point is at rest, and what lies on it there, is what the material is told, wherever the bend takes it.
      for (const U n : {hills, card})
        if (const auto x = s.b.param(0), y = s.b.param(1), z = s.b.param(2); bent) {
          auto& to = s.pkg->composition->nodes[n]->kind.AsSurface()->bend = std::make_unique<schema::ExprRefT>();
          to->outputs = {(x + eval::sin(y * 2.0) * 0.2).id, (y * 0.9).id, (z + eval::sin(x * 2.0) * 0.3).id};
        }
      const U at_rest = s.shader(At::SurfaceMaterial, type == "Same" ? "Same" : "AtRest", kLook);
      s.shader_value(at_rest, "base", {0.5, 0.3, 0.3});
      if (type == "Same") s.shader_value(at_rest, "metal", {0}), s.shader_value(at_rest, "rough", {0.6});
      // What doesn't bend follows from the pixel's plane, which is the mean of several triangles' where it shows them; u and v
      // are of one of them.
      else s.shader_value(at_rest, "near", {bent ? 0.01 : 0.3}), s.shader_value(at_rest, "high", {kHigh});
      s.pkg->composition->nodes[hills]->kind.AsSurface()->shader = at_rest;
      st::Mesh mesh = st::grid(kCells, kCells);
      schema::SampledMeshT of;
      for (const double way : {-1., 1.}) {
        st::Sample k;
        k.each = 2, k.value_form = ir::ValueForm::Words;
        for (U i = 0; i < mesh.points; ++i) {
          const double x = 4. * (i % (kCells + 1)) / kCells - 2, y = 4. * (i / (kCells + 1)) / kCells - 2;
          k.places.push_back({x, y, .3 + way * .3 * std::sin(2 * x)});
          k.values.insert(k.values.end(), {3 * x - y + way, 100});  // and one that nothing reads
          if (way < 0)
            for (const double c : {x / 4 + .5, y / 4 + .5, .5, 1.}) mesh.colors.push_back(float(c));
          if (way < 0) {
            mesh.uvs.insert(mesh.uvs.end(), {float(x), float(y)});
            // Where a mesh says itself where its pattern lies, a material is told that and not where it is at rest.
            if (type.starts_with("Carried"))
              for (const double c : {7 + 1.2 * x - 1.6 * y, -3 + 1.6 * x + 1.2 * y, 1 + .5 * y}) mesh.owns.push_back(float(c));
          }
        }
        auto raw = st::block(k);
        const std::uint64_t bytes = raw.size();
        std::string why;
        const auto head = ir::shape_head(raw, bytes, why);
        ASSERT_TRUE(head) << why;
        const ir::Hash hash = blobs->add(std::move(raw));
        auto blob = std::make_unique<schema::BlobT>();
        blob->digest = std::make_unique<schema::BlobDigest>(schema::BlobHashAlgorithm::Sha256, flatbuffers::make_span(hash.bytes)), blob->size = bytes, blob->role = "shape";
        auto sample = std::make_unique<schema::ShapeSampleT>();
        sample->low = std::make_unique<schema::Vec3>(head->low[0], head->low[1], head->low[2]), sample->high = std::make_unique<schema::Vec3>(head->high[0], head->high[1], head->high[2]);
        s.pkg->blobs.push_back(std::move(blob)), of.samples.push_back(std::move(sample));
      }
      // The table is in the digests' order.
      const auto id = [](const schema::BlobT& b) { return std::vector<std::uint8_t>(b.digest->bytes()->begin(), b.digest->bytes()->end()); };
      const bool turned = id(*s.pkg->blobs[1]) < id(*s.pkg->blobs[0]);
      if (turned) std::swap(s.pkg->blobs[0], s.pkg->blobs[1]);
      of.samples[0]->points = turned, of.samples[1]->points = !turned;
      of.mesh = std::make_unique<schema::ResourceRef>(s.ref(mesh.bytes())), of.values = {"heat", "other"};
      of.sample_step = eval::kFlicksPerSecond, of.between = schema::ShapeBetween::Mixed;
      auto& surface = *s.pkg->composition->nodes[card]->kind.AsSurface();
      surface.source.Set(std::move(of));
      s.base(card, P::SampleTime, constant({at}));
      const U shader = s.shader(At::SurfaceMaterial, type, kLook);
      s.shader_value(shader, "base", {0.2, 0.5, 0.3});
      if (type == "Same") s.shader_value(shader, "metal", {0}), s.shader_value(shader, "rough", {0.6});
      surface.shader = shader;
    };
  };
  Pictures straight, told, same, fine;
  for (const bool bent : {false, true}) {
    ASSERT_NO_FATAL_FAILURE(draw({.more = dress("Vertices", bent), .blobs = blobs}, told));
    ASSERT_NO_FATAL_FAILURE(draw({.more = dress("Same", bent), .blobs = blobs}, same));
    expect_alike(told, same);
    if (bent) EXPECT_NE(same, straight);
    straight = std::move(same);
  }
  // Where a ray meets what is bent the shader is told the same.
  if (device->facts().rays.enabled) {
    ASSERT_NO_FATAL_FAILURE(draw({.more = dress("Vertices", true), .blobs = blobs, .sums = 7}, told));
    ASSERT_NO_FATAL_FAILURE(draw({.more = dress("Same", true), .blobs = blobs, .sums = 7}, same));
    const auto [mean, root] = off(told.at(0), same.at(0));
    std::printf("[asked] what is bent: %.3f codes in the mean, %.3f rms\n", mean, root);
    EXPECT_LT(std::abs(mean), .1);
    EXPECT_LT(root, 1.5);
  }
  // As told where the hills are cut by the picture, whose triangles are as near to where they are at rest as to where they go.
  ASSERT_NO_FATAL_FAILURE(draw({.more = dress("Vertices", true, Grid::Cut), .blobs = blobs}, told));
  ASSERT_NO_FATAL_FAILURE(draw({.more = dress("Same", true, Grid::Cut), .blobs = blobs}, same));
  expect_alike(told, same);
  ASSERT_NO_FATAL_FAILURE(draw({.more = dress("Same", true, Grid::Fine), .blobs = blobs}, fine));
  ASSERT_EQ(told.size(), fine.size());
  for (std::size_t k = 0; k < told.size(); ++k) {
    double sum = 0;
    std::size_t far = 0;
    for (std::size_t i = 0; i < told[k].size(); ++i) {
      const int by = std::abs(int(told[k][i]) - int(fine[k][i]));
      sum += by, far += by > 40;
    }
    std::fprintf(stderr, "[bent, by the picture] frame %zu: off by %.4f of 255 in the mean, %zu of %zu numbers by more than 40\n", k, sum / double(told[k].size()), far, told[k].size());
    EXPECT_LT(sum / double(told[k].size()), .15) << k;
    EXPECT_LT(far, told[k].size() / 2000) << k;
  }
  Pictures carried, painted, paint;
  ASSERT_NO_FATAL_FAILURE(draw({.more = dress("Same", true), .blobs = blobs}, same));
  ASSERT_NO_FATAL_FAILURE(draw({.more = dress("Carried", true), .blobs = blobs}, carried));
  expect_alike(carried, same);
  ASSERT_NO_FATAL_FAILURE(draw({.more = dress("CarriedPaint", true), .blobs = blobs}, painted));
  ASSERT_NO_FATAL_FAILURE(draw({.more = dress("AnyPaint", true), .blobs = blobs}, paint));
  expect_alike(painted, paint);
  // With all the light, too, where the first sample is no longer what is seen: rays' structure of it is refitted from that one.
  if (!device->facts().rays.enabled) return;
  Pictures followed;
  ASSERT_NO_FATAL_FAILURE(draw({.more = dress("Same", false, Grid::Stated, 1), .blobs = blobs, .sums = 1}, followed));
  EXPECT_GT(*std::ranges::max_element(followed.at(0)) - *std::ranges::min_element(followed.at(0)), 60);
}

// ---- What lets light through -------------------------------------------------------------------------------------------

/// The hills and the card in front of one another, both let light through: by the engine's own opacity over their own look or
/// over a shader's, or by what the shader answers.
enum class Clear { Own, Faded, Answered };
Ask clear(Clear how, const Ask& like = {}) {
  Ask ask = like;
  ask.by = how == Clear::Own ? By::Own : By::Same;
  ask.more = [how](eval::test::Package& s, U hills, U card) {
    const auto& nodes = s.pkg->composition->nodes;
    // Nearer, so that the card covers a part of the hills.
    std::erase_if(nodes[card]->properties, [](const auto& p) { return p->id == P::Scale; });
    s.base(card, P::Scale, constant({1.1, 1.1, 1.1}));
    for (const U n : {hills, card}) {
      if (how != Clear::Answered) {
        s.base(n, P::Opacity, constant({0.5}));
        continue;
      }
      auto& of = *nodes[nodes[n]->kind.AsSurface()->shader]->kind.AsShader();
      of.type_name = "Veil";
      s.shader_value(nodes[n]->kind.AsSurface()->shader, "share", {0.5});
    }
    for (const auto& n : nodes)
      if (auto* light = n->kind.AsLight()) light->casts_shadows = false;  // one of the three throws none
  };
  return ask;
}

TEST_F(Materials, WhatLetsLightThroughIsTheEnginesOwn) {
  for (const bool moves : {false, true})
    for (const bool two_views : {false, true}) {
      if (two_views && !moves) continue;
      const Ask like{.moves = moves, .steps = moves ? 4u : 1u, .frames = moves ? 2u : 1u, .two_views = two_views};
      SCOPED_TRACE((moves ? "moving" : "still") + std::string(two_views ? ", from two views" : ""));
      Pictures own, faded, answered, solid;
      ASSERT_NO_FATAL_FAILURE(draw(clear(Clear::Own, like), own));
      ASSERT_NO_FATAL_FAILURE(draw(clear(Clear::Faded, like), faded));
      ASSERT_NO_FATAL_FAILURE(draw(clear(Clear::Answered, like), answered));
      expect_alike(own, faded), expect_alike(own, answered);
      ASSERT_NO_FATAL_FAILURE(draw({.by = By::Same, .moves = moves, .steps = like.steps, .frames = like.frames, .two_views = two_views}, solid));
      EXPECT_GT(apart(own.at(0), solid.at(0)).second, 3000u);
    }
}

TEST_F(Materials, AFadedPaintedSurfaceIsMixedAsAColour) {
  // Over a floor of one shown colour: half of the paint's and half of its own.
  const auto none = [](eval::test::Package&) -> std::vector<U> { return {}; };
  for (const bool two_views : {false, true}) {
    Ask ask{.moves = two_views, .steps = two_views ? 4u : 1u, .frames = two_views ? 2u : 1u, .two_views = two_views};
    ask.more = [&](eval::test::Package& s, U hills, U card) {
      kPaint("Flat", Values{{"ink", {0.5, 0.1, 0.02}}, {"share", {0.5}}}, +none)(s, hills, card);
      const U floor = s.shader(At::PaintedSurface, "Flat", kLook);
      s.shader_value(floor, "ink", {0.02, 0.2, 0.6}), s.shader_value(floor, "share", {1});
      for (const auto& n : s.pkg->composition->nodes)
        if (auto* of = n->kind.AsSurface(); of && of->shader == 0xFFFFFFFFu) of->shader = floor;
    };
    Pictures out;
    ASSERT_NO_FATAL_FAILURE(draw(ask, out));
    // 0.26, 0.15 and 0.31 in linear light.
    std::size_t mixed = 0;
    for (std::size_t k = 0; k + 2 < out.at(0).size(); k += out[0].size() / (kWide * kHigh)) {
      const std::uint8_t* c = out[0].data() + k;
      mixed += std::abs(c[0] - 139) <= 2 && std::abs(c[1] - 108) <= 2 && std::abs(c[2] - 151) <= 2;
    }
    EXPECT_GT(mixed, 800u) << (two_views ? "from two views" : "sharp");
  }
}

TEST_F(Materials, AsMuchArrivesAtWhatLetsLightThrough) {
  if (!device->facts().rays.enabled) GTEST_SKIP() << "no shadows without rays";
  // A card nearer to the camera throws its shadow on the hills; neither of the two throws one.
  const auto under = [](const std::string& type) {
    return [=](eval::test::Package& s, U hills, U card) {
      for (const auto& n : s.pkg->composition->nodes)
        if (auto* light = n->kind.AsLight()) light->casts_shadows = true;
      for (const U n : {hills, card}) {
        const U shader = s.shader(At::PaintedSurface, type, kLook);
        s.shader_value(shader, "none", {0});
        s.pkg->composition->nodes[n]->kind.AsSurface()->shader = shader;
        s.pkg->composition->nodes[n]->kind.AsSurface()->casts_shadows = false;
      }
      const U over = s.mesh(0);
      s.resources.back() = card_mesh();
      s.pkg->composition->nodes[over]->kind.AsSurface()->double_sided = true;
      s.base(over, P::Translation, constant({-1.15, -1.6, 1.6})), s.base(over, P::Scale, constant({0.3, 0.3, 0.3}));
    };
  };
  for (const bool two_views : {false, true}) {
    SCOPED_TRACE(two_views ? "from two views" : "sharp");
    const Ask ask{.moves = two_views, .steps = two_views ? 4u : 1u, .frames = two_views ? 2u : 1u, .two_views = two_views};
    Pictures opaque, through;
    Ask of = ask;
    of.more = under("Reached");
    ASSERT_NO_FATAL_FAILURE(draw(of, opaque));
    of.more = under("ReachedThrough");
    ASSERT_NO_FATAL_FAILURE(draw(of, through));
    for (std::size_t k = 0; k < opaque.size(); ++k) {
      const auto [most, many] = apart(opaque[k], through[k]);
      // What moves lies over what is behind it by itself where it lets light through, so its edges are blurred another way.
      EXPECT_LT(many, opaque[k].size() / (two_views ? 25 : 50)) << "frame " << k << ": by up to " << most;
      std::size_t dark = 0;  // in the shadow: nothing of the lamp there
      for (std::size_t c = 0, each = through[k].size() / (kWide * kHigh); c + 2 < through[k].size(); c += each) dark += through[k][c] < 20 && through[k][c + 1] > 150;
      EXPECT_GT(dark, 100u);
    }
  }
}

TEST_F(Materials, AShadowThatGoesPastIsSmearedInItsOwnTones) {
  if (!device->facts().rays.enabled) GTEST_SKIP() << "no shadows without rays";
  // A card high over the floor goes a dozen pixels within the shutter, before a narrow sun. Of the time that a place is under it the
  // floor is red there and the rest of it green; a mean of the light would be a blue that was there at no moment.
  Ask ask{.moves = true, .steps = 4, .frames = 2, .two_views = true};
  ask.more = [](eval::test::Package& s, U, U) {
    U sun = 0;
    for (U n = 0; n < s.pkg->composition->nodes.size(); ++n)
      if (auto* light = s.pkg->composition->nodes[n]->kind.AsLight()) light->casts_shadows = true, sun = n;
    const U shader = s.shader(At::PaintedSurface, "Halves", kLook);
    s.shader_of(shader).lamps = {sun};
    s.shader_value(shader, "least", {0.25});
    for (const auto& n : s.pkg->composition->nodes)
      if (auto* of = n->kind.AsSurface(); of && of->shader == 0xFFFFFFFFu) of->shader = shader;
    const U over = s.mesh(0);
    s.resources.back() = card_mesh();
    s.pkg->composition->nodes[over]->kind.AsSurface()->double_sided = true;
    s.tween(over, P::Translation, s.t().root, constant({-0.8, -1.4, 1.2}), constant({0.8, -1.4, 1.2})), s.base(over, P::Scale, constant({0.3, 0.3, 0.3}));
  };
  Pictures out;
  ASSERT_NO_FATAL_FAILURE(draw(ask, out));
  std::size_t smeared = 0, between = 0;
  for (std::size_t k = 0, each = out.at(0).size() / (kWide * kHigh); k + 2 < out[0].size(); k += each) {
    const std::uint8_t* c = out[0].data() + k;
    smeared += c[0] > 80 && c[1] > 80, between += c[2] > c[0] + 40 && c[2] > c[1] + 40;
  }
  std::printf("[materials] %zu pixels go from red to green, %zu show what lies between\n", smeared, between);
  EXPECT_GT(smeared, 150u);
  EXPECT_LT(between, smeared / 50);
}

TEST_F(Materials, AShadowThatHardlyMovesIsDrawnAsOneThatStands) {
  if (!device->facts().rays.enabled) GTEST_SKIP() << "no shadows without rays";
  // The wide soft shadow of a card that goes a third of a pixel within the shutter. What few rays tell of so small a change differs from a
  // pixel to the next, and must not tear the edges between the colours.
  std::array<Pictures, 2> out;
  for (const bool moves : {false, true}) {
    Ask ask{.steps = moves ? 4u : 1u, .frames = 1, .two_views = moves};
    ask.more = [&](eval::test::Package& s, U, U) {
      const double way = moves ? 0.04 : 0;
      const U sun = in_soft_shadow(s, {-0.6, -0.8, 1.6}), over = U(s.pkg->composition->nodes.size()) - 1;
      s.tween(over, P::Translation, s.t().root, constant({-0.6 - way / 2, -0.8, 1.6}), constant({-0.6 + way / 2, -0.8, 1.6}));
      const U shader = s.shader(At::PaintedSurface, "Halves", kLook);
      s.shader_of(shader).lamps = {sun};
      s.shader_value(shader, "least", {0.35});
      for (U n = 0; n < over; ++n)
        if (auto* of = s.pkg->composition->nodes[n]->kind.AsSurface()) of->shader = shader;
    };
    ASSERT_NO_FATAL_FAILURE(draw(ask, out[moves]));
  }
  std::size_t edge = 0, other = 0;
  const std::size_t each = out[0].at(0).size() / (kWide * kHigh);
  for (U y = 1; y + 1 < kHigh; ++y)
    for (U x = 1; x + 1 < kWide; ++x) {
      const std::uint8_t* b = out[1].at(0).data() + (std::size_t(y) * kWide + x) * each;
      int least = 255;  // from what the one that stands has here or beside it
      for (U n = 0; n < 9; ++n) {
        const std::uint8_t* a = out[0][0].data() + (std::size_t(y + n / 3 - 1) * kWide + x + n % 3 - 1) * each;
        least = std::min(least, std::max({std::abs(int(a[0]) - int(b[0])), std::abs(int(a[1]) - int(b[1])), std::abs(int(a[2]) - int(b[2]))}));
        edge += n == 4 && a[2] > 40 && a[2] < 215;
      }
      other += least > 150;  // less is a softer edge, of the way it does go
    }
  std::printf("[materials] %zu pixels at the edges, %zu of another colour under a shadow that hardly moves\n", edge, other);
  EXPECT_GT(edge, 40u);
  EXPECT_LE(other, 8u);
}

TEST_F(Materials, AMarkHasOneLightFromEdgeToEdge) {
  if (!device->facts().rays.enabled) GTEST_SKIP() << "no shadows without rays";
  for (const bool two_views : {false, true}) {
    SCOPED_TRACE(two_views ? "from two views" : "sharp");
    Ask ask{.moves = two_views, .steps = two_views ? 4u : 1u, .frames = two_views ? 2u : 1u, .two_views = two_views};
    ask.more = [](eval::test::Package& s, U hills, U card) { of_marks(s, in_soft_shadow(s, {-1.15, -0.8, 1.6}), {hills, card}, 0.25); };
    Pictures out, again, parts;
    ASSERT_NO_FATAL_FAILURE(draw(ask, out));
    ASSERT_NO_FATAL_FAILURE(draw(ask, again));
    ask.dispatch_ns = 200'000;
    ASSERT_NO_FATAL_FAILURE(draw(ask, parts));
    EXPECT_EQ(out, again);
    EXPECT_EQ(out, parts);
    if (two_views) continue;  // whose marks are smeared
    std::map<std::array<std::uint8_t, 2>, std::map<std::uint8_t, U>> marks;
    std::size_t wrong = 0;
    for (std::size_t k = 0, each = out[0].size() / (kWide * kHigh); k + 2 < out[0].size(); k += each) {
      const std::uint8_t* c = out[0].data() + k;
      if (c[0] == 255 && c[1] == 0 && c[2] == 255) ++wrong;
      ++marks[{c[1], c[2]}][c[0]];
    }
    EXPECT_EQ(wrong, 0u);
    U whole = 0, half = 0, all_of = 0, other = 0;
    std::set<std::uint8_t> tones;
    for (const auto& [own, light] : marks) {
      U all = 0, most = 0, of = 0;
      for (const auto& [v, n] : light) all += n, of = n > most ? v : of, most = std::max(most, n);
      if (all < 40 || own == std::array<std::uint8_t, 2>{0, 0}) continue;
      for (const auto& [v, n] : light) all_of += n, other += std::abs(int(v) - int(of)) > 1 ? n : 0;  // the output's dither is a code
      ++whole, half += of > 40 && of < 250, tones.insert(std::uint8_t(of));
    }
    EXPECT_LT(other, all_of / 100) << "of " << all_of << " pixels, these have another light than most of their mark";
    EXPECT_GT(whole, 30u);
    EXPECT_GT(half, 4u);
    EXPECT_GT(tones.size(), 5u);
  }
}

TEST_F(Materials, ASpinningCopyKeepsTheNormalOfItsMark) {
  Swarm s;
  s.rolling = true;
  Pictures out;
  ASSERT_NO_FATAL_FAILURE(draw(s.open(2), Ask{.steps = 8, .frames = 2}, out));
  for (const auto& image : out) {
    U right = 0, wrong = 0;
    for (std::size_t i = 0, stride = image.size() / (kWide * kHigh); i + 2 < image.size(); i += stride) {
      right += image[i] < 8 && image[i + 1] > 245 && image[i + 2] > 245;
      wrong += image[i] > 245 && image[i + 1] < 8 && image[i + 2] > 245;
    }
    EXPECT_EQ(wrong, 0u);
    EXPECT_GT(right, 40u);
  }
}

TEST_F(Materials, MovingCopiesKeepTheLightOfTheirOwnMarksAcrossSteps) {
  if (!device->facts().rays.enabled) GTEST_SKIP() << "no shadows without rays";
  Swarm of_rows, of_nodes;
  of_rows.moves = of_nodes.moves = of_rows.marks = of_nodes.marks = true;
  of_nodes.copies = false;
  Ask ask{.steps = 8, .frames = 2};
  Pictures copies, nodes, again;
  const auto rows = of_rows.open(ask.frames);
  ASSERT_NO_FATAL_FAILURE(draw(rows, ask, copies));
  ASSERT_NO_FATAL_FAILURE(draw(of_nodes.open(ask.frames), ask, nodes));
  expect_near(copies, nodes);
  ask.dispatch_ns = 200'000;
  ASSERT_NO_FATAL_FAILURE(draw(rows, ask, again));
  EXPECT_EQ(again, copies);
}

TEST_F(Materials, AMovingCardUncoversPaintedMarksDuringTheShutter) {
  if (!device->facts().rays.enabled) GTEST_SKIP() << "no shadows without rays";
  Ask ask{.steps = 8, .frames = 2};
  ask.more = [](eval::test::Package& s, U hills, U card) {
    const U lamp = in_soft_shadow(s, {-1.5, -0.8, 1.6});
    const U over = U(s.pkg->composition->nodes.size()) - 1;
    s.tween(over, P::Translation, s.t().root, constant({-2.5, -0.8, 1.6}), constant({2.5, -0.8, 1.6}));
    of_marks(s, lamp, {hills, card}, 0.25);
    s.base(hills, P::Opacity, constant({0.85}));
  };
  Pictures first, again, split;
  ASSERT_NO_FATAL_FAILURE(draw(ask, first));
  ASSERT_NO_FATAL_FAILURE(draw(ask, again));
  ask.dispatch_ns = 200'000;
  ASSERT_NO_FATAL_FAILURE(draw(ask, split));
  EXPECT_EQ(first, again);
  EXPECT_EQ(first, split);
  EXPECT_GT(apart(first.at(0), first.at(1)).second, 1000u);
}

TEST_F(Materials, ATurningLampGivesAMarkOneLightAcrossTheShutter) {
  Ask ask{.moves = true, .steps = 8, .frames = 2};
  ask.more = [](eval::test::Package& s, U hills, U card) {
    const U sun = s.light(), shader = s.shader(At::PaintedSurface, "Compass", kLook);
    s.tween(sun, P::Rotation, s.t().root, constant({0, 0, 0, 1}), constant({0, std::sin(.7), 0, std::cos(.7)}));
    s.shader_of(shader).lamps = {sun};
    s.shader_value(shader, "threshold", {0.85});
    for (const U n : {hills, card}) s.pkg->composition->nodes[n]->kind.AsSurface()->shader = shader;
  };
  Pictures shown, split;
  ASSERT_NO_FATAL_FAILURE(draw(ask, shown));
  ask.dispatch_ns = 200'000;
  ASSERT_NO_FATAL_FAILURE(draw(ask, split));
  ASSERT_EQ(shown, split);
  for (const auto& image : shown) {
    U whole = 0, mixed = 0;
    for (std::size_t i = 0, stride = image.size() / (kWide * kHigh); i + 2 < image.size(); i += stride) {
      if (image[i + 2] < 254) continue;
      ++whole;
      mixed += image[i] > 24 && image[i + 1] > 24;
    }
    EXPECT_GT(whole, 1000u);
    EXPECT_LT(mixed, whole / 20);
  }
}

TEST_F(Materials, AMarkUnderAnotherSurfaceKeepsItsLight) {
  if (!device->facts().rays.enabled) GTEST_SKIP() << "no shadows without rays";
  // Marks that let light through, and over all of them a pane that hardly shows: it is what a pixel's nearest is.
  const auto seen = [](bool under) {
    return Ask{.more = [under](eval::test::Package& s, U hills, U card) {
      of_marks(s, in_soft_shadow(s, {-1.15, -0.8, 1.6}), {hills}, 0.25);
      s.base(hills, P::Opacity, constant({0.9}));
      std::erase_if(s.pkg->composition->nodes[card]->properties, [](const auto& p) { return p->id == P::Scale || p->id == P::Translation; });
      s.base(card, P::Scale, constant({4, 4, 4})), s.base(card, P::Translation, constant({under ? 0. : 90., 0, 2}));
      s.base(card, P::Opacity, constant({0.01}));
      s.pkg->composition->nodes[card]->kind.AsSurface()->casts_shadows = false;
      s.pkg->composition->nodes[card]->kind.AsSurface()->double_sided = true;
    }};
  };
  Pictures bare, under;
  ASSERT_NO_FATAL_FAILURE(draw(seen(false), bare));
  ASSERT_NO_FATAL_FAILURE(draw(seen(true), under));
  std::size_t dark = 0, other = 0, all = 0;
  for (std::size_t k = 0, each = bare.at(0).size() / (kWide * kHigh); k + 2 < bare[0].size(); k += each) {
    const int a = bare[0][k], b = under.at(0)[k];
    ++all, dark += a > 20 && a < 160, other += std::abs(a - b) > 8;
  }
  std::printf("[materials] of %zu pixels %zu in shadow, %zu have another light under a pane\n", all, dark, other);
  EXPECT_GT(dark, 200u);
  EXPECT_LT(other, dark / 20);
}

TEST_F(Materials, WhereLightIsAskedMayComeFromTables) {
  if (!device->facts().rays.enabled) GTEST_SKIP() << "no shadows without rays";
  Pictures numbers, rows;
  for (const bool of_tables : {false, true})
    ASSERT_NO_FATAL_FAILURE(draw({.more = [&](eval::test::Package& s, U hills, U card) { of_marks(s, in_soft_shadow(s, {-1.15, -0.8, 1.6}), {hills, card}, 0.25, of_tables ? "MarksOfTables" : "Marks"); }}, of_tables ? rows : numbers));
  expect_alike(numbers, rows);
}

TEST_F(Materials, ManyLayersOverAPixelAreEachFound) {
  // Forty panes over one another, half of them of the engine's own look: as many answers as fragments, each at its own depth.
  const auto stack = [](bool worn) {
    return Ask{.by = By::Same, .more = [worn](eval::test::Package& s, U, U card) {
      s.base(card, P::Opacity, constant({0.9}));
      for (int k = 0; k < 40; ++k) {
        const U n = s.mesh(0);
        s.resources.back() = card_mesh();
        Surface& of = *s.pkg->composition->nodes[n]->kind.AsSurface();
        of.double_sided = true;
        s.base(n, P::Translation, constant({0.05 * k - 1, 0, 0.5 + 0.02 * k}));
        const std::vector<double> base{root10(100 + 20 * k), root10(900 - 20 * k), root10(400)};
        if (!worn || k % 2) {
          s.base(n, P::BaseColor, constant(base)), s.base(n, P::Metalness, constant({0})), s.base(n, P::Roughness, constant({153. / 255}));
          s.base(n, P::Opacity, constant({0.1}));
          continue;
        }
        of.shader = s.shader(At::SurfaceMaterial, "Veil", kLook);
        s.shader_value(of.shader, "base", base), s.shader_value(of.shader, "metal", {0}), s.shader_value(of.shader, "rough", {153. / 255}), s.shader_value(of.shader, "share", {0.1});
      }
      for (const auto& n : s.pkg->composition->nodes)
        if (auto* light = n->kind.AsLight()) light->casts_shadows = false;
    }};
  };
  Pictures own, worn, parts;
  ASSERT_NO_FATAL_FAILURE(draw(stack(false), own));
  Ask ask = stack(true);
  ASSERT_NO_FATAL_FAILURE(draw(ask, worn));
  expect_alike(own, worn);
  ask.dispatch_ns = 300'000;
  ASSERT_NO_FATAL_FAILURE(draw(ask, parts));
  EXPECT_EQ(worn, parts);
}

// Squares of `side` by a grid of `step`, one of so many of them; without a step the whole wall.
std::vector<std::uint8_t> squares(double side, double step, int one_of, int which) {
  schema::MeshDataT m;
  const int across = step ? int(14 / step) : 1, down = step ? int(8 / step) : 1;
  for (int k = 0; k < across * down; ++k) {
    if (k % one_of != which) continue;
    const float x = float((k % across + 0.5) * (step ? step : 14) - 7), y = float((k / across + 0.5) * (step ? step : 8) - 4), a = float(side / 2), b = step ? a : 4;
    const U at = U(m.positions.size() / 3);
    m.positions.insert(m.positions.end(), {x - a, y - b, 0, x + a, y - b, 0, x + a, y + b, 0, x - a, y + b, 0});
    for (const U i : {0u, 1u, 2u, 0u, 2u, 3u}) m.indices.push_back(at + i);
  }
  flatbuffers::FlatBufferBuilder b;
  b.ForceDefaults(true);
  return eval::test::finish(b, schema::MeshData::Pack(b, &m));
}

TEST_F(Materials, OneMaterialMayLieAlongFarMoreEdgesThanTheOthers) {
  // A plane under so many small panes that no eight by eight pixels show it alone, and the panes of sixteen shaders: the plane's
  // shader lists more points than its share of the lists holds. With a painted pane too, whose view is found by a kernel of its own.
  for (const bool painted : {false, true}) {
    const auto dressed = [&](bool worn) {
      return Ask{.more = [&, worn](eval::test::Package& s, U, U) {
        for (const auto& n : s.pkg->composition->nodes)
          if (auto* light = n->kind.AsLight()) light->casts_shadows = false;
        for (int k = 0; k < 17; ++k) {
          const U n = s.mesh(0);
          s.resources.back() = k ? squares(0.17, 0.35, 16, k - 1) : squares(14, 0, 1, 0);
          Surface& of = *s.pkg->composition->nodes[n]->kind.AsSurface();
          of.double_sided = true;
          s.base(n, P::Translation, constant({0, 0, k ? 0.65 : 0.6}));
          if (painted && k == 5) {
            of.shader = s.shader(At::PaintedSurface, "Flat", kLook);
            s.shader_value(of.shader, "ink", {0.1, 0.5, 0.2}), s.shader_value(of.shader, "share", {1});
            continue;
          }
          const std::vector<double> base{root10(300 + 40 * k), root10(900 - 40 * k), root10(400)};
          if (!worn) {
            s.base(n, P::BaseColor, constant(base)), s.base(n, P::Metalness, constant({0})), s.base(n, P::Roughness, constant({153. / 255}));
            continue;
          }
          const std::string type = "Same" + std::to_string(k);
          of.shader = s.shader(At::SurfaceMaterial, type, kLook + "struct " + type + " : ISurfaceMaterial { typealias Params = Same.Params; static const uint reads = 0u; static Material eval(Params p, MaterialPoint at) { return Same.eval(p, at); } };\n");
          s.shader_value(of.shader, "base", base), s.shader_value(of.shader, "metal", {0}), s.shader_value(of.shader, "rough", {153. / 255});
        }
      }};
    };
    Pictures own, worn, parts;
    ASSERT_NO_FATAL_FAILURE(draw(dressed(false), own));
    Ask ask = dressed(true);
    ASSERT_NO_FATAL_FAILURE(draw(ask, worn));
    const auto [most, many] = apart(own.at(0), worn.at(0));  // up to a dozen panes in a pixel, each rounded: a few are two codes apart
    EXPECT_LE(most, 2);
    EXPECT_LE(many, 4u);
    ask.dispatch_ns = 300'000;
    ASSERT_NO_FATAL_FAILURE(draw(ask, parts));
    EXPECT_EQ(worn, parts);
  }
}

TEST_F(Materials, WhatAFilmGivesAGrainHangsOnThePictureAlone) {
  // The wall behind small panes, of a grain that has fewer places than it could use, lists more points than its share of the lists holds: in how
  // many runs they lie hangs on which group of pixels came first.
  Ask ask{.more = [](eval::test::Package& s, U, U) {
    for (const auto& n : s.pkg->composition->nodes)
      if (auto* light = n->kind.AsLight()) light->casts_shadows = false;
    for (int k = 0; k < 17; ++k) {
      const U n = s.mesh(0);
      s.resources.back() = k ? squares(0.17, 0.35, 16, k - 1) : squares(14, 0, 1, 0);
      Surface& of = *s.pkg->composition->nodes[n]->kind.AsSurface();
      of.double_sided = true;
      s.base(n, P::Translation, constant({0, 0, k ? 0.65 : 0.6}));
      const std::string type = k ? "Same" + std::to_string(k) : "Gravel";
      of.shader = s.shader(At::SurfaceMaterial, type, !k ? std::string(kLook) : kLook + "struct " + type + " : ISurfaceMaterial { typealias Params = Same.Params; static const uint reads = 0u; static Material eval(Params p, MaterialPoint at) { return Same.eval(p, at); } };\n");
      if (!k) s.shader_value(of.shader, "none", {0});
      else s.shader_value(of.shader, "base", {0.2, 0.4, 0.3}), s.shader_value(of.shader, "metal", {0}), s.shader_value(of.shader, "rough", {0.6});
    }
  }, .often = materials::Often::Film};
  Pictures first, second, parts;
  ASSERT_NO_FATAL_FAILURE(draw(ask, first));
  ASSERT_NO_FATAL_FAILURE(draw(ask, second));
  EXPECT_EQ(first, second);
  ask.dispatch_ns = 300'000;
  ASSERT_NO_FATAL_FAILURE(draw(ask, parts));
  EXPECT_EQ(first, parts);
}

// Things in space. Mist lets through what its thickness leaves, by a formula or by a march; `cut` is the height above which it is,
// in its own space. Line is `ink`, wherever the ray is what the interface says of a box that `turn`, `size` and `at` place.
const std::string kSpace = R"(import palladion.space;
struct Mist : IAlongRay {
    struct Params { float3 ink; float thick, cut; bool walks, parts; };
    static Along eval(Params p, Ray ray, uint seed) {
        const Ray in = ray.inBox(float3(-9.0, -9.0, p.cut), 9.0);
        if (p.parts) {  // in two marches one behind the other, of twice the light, and halved after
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
struct MistOfTables : IAlongRay {  // the march, whose numbers are in a row of a long table; which row, a texture of numbers says
    struct Params { float4 rows[240]; Tex2D which; float cut; };
    static Along eval(Params p, Ray ray, uint seed) {
        March m = march(ray.inBox(float3(-9.0, -9.0, p.cut), 9.0), 64);
        for (int i = 0; i < 64 && m.goes; ++i) {
            const float4 e = p.rows[int(p.which.Load(int3(17, 2, 0)).x) + (i & 3)];
            m.add(e.xyz * e.w, e.w);
        }
        return m.along;
    }
};
struct Glow : IAlongRay {  // the engine's Ball of light alone
    struct Params { float3 ink; };
    static Along eval(Params p, Ray ray, uint seed) {
        March m = march(ray.inBall(0.0, 1.0), 64);
        for (int i = 0; i < 64 && m.goes; ++i) {
            const float inside = saturate(1.0 - dot(m.place, m.place));
            m.add(p.ink * (15.0 / 16.0) * inside * inside, 0.0);
        }
        return m.along;
    }
};
struct Line : IAlongRay {
    struct Params { float3 ink; float2 turn; float3 at; float size, eye, side; };
    static Along eval(Params p, Ray ray, uint seed) {
        const float3 q = ray.from * p.size, eye = float3(p.turn.x * q.x - p.turn.y * q.y, p.turn.y * q.x + p.turn.x * q.y, q.z) + p.at;
        const float3 first = ray.at(ray.near), last = ray.at(ray.far);
        bool good = all(abs(eye - float3(0.0, 0.0, p.eye)) < 1e-3) && abs(length(ray.towards) - 1.0) < 1e-4;
        good = good && ray.near > 0.0 && ray.near < ray.far && all(abs(first) < 1.0005) && all(abs(last) < 1.0005);
        // A pixel is as wide there as one of the picture's middle, but for how the ray leans.
        good = good && ray.width == 0.0 && abs(ray.pixel(p.eye / p.size) * p.size / p.side - 1.0) < 0.1 && ray.lens(ray.near) == 0.0;
        return ray.empty ? Along() : Along(good ? p.ink : float3(1.0, 0.0, 1.0), 0.0);
    }
};
struct Lines {  // bright, a sixth of `every` wide, on the plane z = up
    static Along at(float3 ink, float every, Ray ray, float s) {
        const float x = ray.at(s).x / every, off = abs(x - round(x)) * 12.0;
        return Along(ink * exp(-off * off), 1.0);
    }
    static float far(Ray ray, float up) { return (up - ray.from.z) / min(ray.towards.z, -1e-6); }
};
struct Curtains : IAlongRay {
    struct Params { float3 ink; float every, up, tick; };
    static Along eval(Params p, Ray ray, uint seed) {
        const float s = Lines::far(ray, p.up);
        return s >= ray.near && s < ray.far ? Lines::at(p.ink, p.every, ray, s) : Along();
    }
};
struct CurtainsAnywhere : IAlongRay {  // which don't say how far away they are
    struct Params { float3 ink; float every, up, tick; };
    static Along eval(Params p, Ray ray, uint seed) { return Lines::at(p.ink, p.every, ray, Lines::far(ray, p.up)); }
};
)";
/// A gas of that type in the box -1 to 1, scaled and turned, beside what stands there.
struct Gas {
  std::string type = "Mist";
  std::vector<std::pair<std::string, std::vector<double>>> values;
  double size = 1, angle = 0;
  std::vector<double> at{0, 0, 0};
  bool shown = false;
  float detail = 1;
  std::function<void(eval::test::Package&, U shader)> more = {};
};
auto with(const Gas& g) {
  return [=](eval::test::Package& s, U, U) {
    const U n = s.density(schema::DensityKind::Shader, true), of = s.shader(At::AlongRay, g.type, kSpace);
    for (const auto& [name, value] : g.values) s.shader_value(of, name, value);
    if (g.more) g.more(s, of);
    schema::DensityT& d = *s.pkg->composition->nodes[n]->kind.AsDensity();
    d.shader = of, d.detail = g.detail, d.low = std::make_unique<schema::Vec3>(-1, -1, -1), d.high = std::make_unique<schema::Vec3>(1, 1, 1);
    s.base(n, P::Translation, constant(g.at)), s.base(n, P::Scale, constant({g.size, g.size, g.size}));
    s.base(n, P::Rotation, constant({0, 0, std::sin(g.angle / 2), std::cos(g.angle / 2)}));
    if (g.shown) s.pkg->composition->nodes[n]->domain = schema::RadiometricDomain::DisplayReferred;
  };
}
Gas mist(bool walks, std::vector<double> at, double cut = -9, bool parts = false) {
  return {.values = {{"ink", {0.8, 0.5, 0.2}}, {"thick", {1.1}}, {"cut", {cut}}, {"walks", {double(walks)}}, {"parts", {double(parts)}}}, .at = std::move(at)};
}

TEST_F(Materials, ARayIsWhatTheInterfaceSaysAndItsColourIsShownAsWritten) {
  constexpr double angle = 0.5, size = 0.7;
  const double side = 2 * std::tan(std::numbers::pi / 8) * kCamera / kHigh;  // Package::camera's
  Gas g{.type = "Line", .values = {{"ink", {0.0, 0.5, 0.0}}, {"turn", {std::cos(angle), std::sin(angle)}}, {"at", {0.3, -0.2, 0.4}}, {"size", {size}}, {"eye", {kCamera}}, {"side", {side}}}, .size = size, .angle = angle, .at = {0.3, -0.2, 0.4}, .shown = true};
  Pictures plain, out;
  ASSERT_NO_FATAL_FAILURE(draw({}, plain));
  ASSERT_NO_FATAL_FAILURE(draw({.more = with(g)}, out));
  std::size_t ink = 0, wrong = 0;
  for (std::size_t k = 0; k + 2 < out.at(0).size(); k += out[0].size() / (kWide * kHigh)) {
    const auto* c = &out[0][k];
    ink += c[0] == 0 && std::abs(int(c[1]) - 188) <= 1 && c[2] == 0;  // 0.5 of linear light
    wrong += c[0] > 200 && c[1] < 60 && c[2] > 200;
  }
  EXPECT_GT(ink, 500u);
  EXPECT_EQ(wrong, 0u);
}

TEST_F(Materials, AMarchIsTheFormulaRoundWhatStandsInIt) {
  for (const bool shown : {false, true}) {  // the hills lie half in it
    Gas formula = mist(false, {-1.2, 0.1, 0.3}), walk = mist(true, {-1.2, 0.1, 0.3});
    formula.shown = walk.shown = shown;
    Pictures plain, a, b;
    ASSERT_NO_FATAL_FAILURE(draw({}, plain));
    ASSERT_NO_FATAL_FAILURE(draw({.more = with(formula)}, a));
    ASSERT_NO_FATAL_FAILURE(draw({.more = with(walk)}, b));
    const auto [most, many] = apart(a.at(0), b.at(0));
    EXPECT_LE(most, 3) << many << " channels by more than one code";
    EXPECT_GT(apart(plain.at(0), a.at(0)).second, 3000u);
  }
}

TEST_F(Materials, WhatDrawsInSpaceMayReadTables) {
  Gas of = mist(true, {-1.2, 0.1, 0.3});
  Pictures plain, numbers, rows;
  ASSERT_NO_FATAL_FAILURE(draw({}, plain));
  ASSERT_NO_FATAL_FAILURE(draw({.more = with(of)}, numbers));
  of.type = "MistOfTables", of.values = {{"cut", {-9}}};
  of.more = [](eval::test::Package& s, U shader) { tables(s, shader, {0.8, 0.5, 0.2, 1.1}); };
  ASSERT_NO_FATAL_FAILURE(draw({.more = with(of)}, rows));
  expect_alike(numbers, rows);
  EXPECT_GT(apart(plain.at(0), rows.at(0)).second, 3000u);
}

TEST_F(Materials, WhatIsMadeOfMarchesIsPlacedAsTheyWent) {
  Pictures walk, parts;
  ASSERT_NO_FATAL_FAILURE(draw({.more = with(mist(true, {-1.2, 0.1, 0.3}))}, walk));
  ASSERT_NO_FATAL_FAILURE(draw({.more = with(mist(true, {-1.2, 0.1, 0.3}, -9, true))}, parts));
  const auto [most, many] = apart(walk.at(0), parts.at(0));
  EXPECT_LE(most, 3) << many << " channels by more than one code";
}

TEST_F(Materials, AGlowThatCoversNothingLiesInMistWhereItsLightIs) {
  const auto scene = [](bool own) {
    return [=](eval::test::Package& s, U hills, U card) {
      const U haze = s.density(schema::DensityKind::Haze, true);
      s.base(haze, P::Strength, constant({0.25})), s.base(haze, P::LightColor, constant({0.05, 0.1, 0.2}));
      const std::vector<double> at{-0.4, 0.2, 2}, ink{0.9, 0.5, 0.2};
      if (own) {
        with({.type = "Glow", .values = {{"ink", ink}}, .at = at})(s, hills, card);
      } else {
        const U ball = s.density(schema::DensityKind::Ball, false);
        s.base(ball, P::Translation, constant(at)), s.base(ball, P::LightColor, constant(ink)), s.base(ball, P::Strength, constant({1}));
      }
    };
  };
  Pictures engine, own;
  ASSERT_NO_FATAL_FAILURE(draw({.more = scene(false)}, engine));
  ASSERT_NO_FATAL_FAILURE(draw({.more = scene(true)}, own));
  const auto [most, many] = apart(engine.at(0), own.at(0));
  EXPECT_LE(most, 3) << many << " channels by more than one code";
}

TEST_F(Materials, WhatLiesInItIsSeenThroughWhatIsBeforeIt) {
  // The floor cuts one in half. The other ends there by itself. The camera looks straight down on both.
  for (const bool walks : {false, true}) {
    const auto alone = [&](Gas g) {
      return [=](eval::test::Package& s, U hills, U card) {
        with(g)(s, hills, card);
        for (const U n : {hills, card}) s.base(n, P::Visible, constant({0}));
      };
    };
    Pictures cut, whole;
    ASSERT_NO_FATAL_FAILURE(draw({.more = alone(mist(walks, {0, -1.4, -1.5}))}, whole));
    ASSERT_NO_FATAL_FAILURE(draw({.more = alone(mist(walks, {0, -1.4, -1.5}, 0.0))}, cut));
    std::size_t off = 0, there = 0;
    const std::size_t row = whole.at(0).size() / kHigh;
    for (std::size_t k = row * (kHigh / 2 + 4); k < whole[0].size(); ++k) off += std::abs(int(whole[0][k]) - int(cut.at(0)[k])) > 2, ++there;  // over the floor
    EXPECT_LT(off, there / 400) << "of " << there << (walks ? ", a march" : ", a formula");
  }
}

TEST_F(Materials, ALineInWhatAShaderDrawsIsSeenThroughWhatIsBeforeIt) {
  // It runs through the middle of a mist, wide enough to fill pixels: what of the mist lies under it changes nothing there.
  for (const bool light : {true, false})
    for (const bool walks : {false, true}) {
      const auto over = [&](std::optional<double> cut) {
        return [=](eval::test::Package& s, U hills, U card) {
          for (const U n : {hills, card}) s.base(n, P::Visible, constant({0}));
          if (cut) with(mist(walks, {0, -1.4, -1.5}, *cut))(s, hills, card);
          auto& rows = static_cast<eval::test::Rows&>(s);
          const U t = rows.table(2);
          rows.constants(t, "at", schema::ColumnKind::Place, 3, {-0.9f, -1.4f, -1.5f, 0.9f, -1.4f, -1.5f});
          const U line = rows.lines(t, 0);
          rows.of_lines(line).width_in = schema::LineWidth::Space;
          s.base(line, P::StrokeWidth, constant({0.5}));
          s.base(line, light ? P::Emission : P::StrokeColor, constant({0.1, 0.4, 0.9}));
          if (!light) s.pkg->composition->nodes[line]->domain = schema::RadiometricDomain::DisplayReferred;
        };
      };
      Pictures bare, cut, whole;
      ASSERT_NO_FATAL_FAILURE(draw({.more = over({})}, bare));
      ASSERT_NO_FATAL_FAILURE(draw({.more = over(-9.)}, whole));
      ASSERT_NO_FATAL_FAILURE(draw({.more = over(0.)}, cut));
      const std::size_t pixel = whole.at(0).size() / (kWide * kHigh);
      int most = 0, dimmed = 255;
      for (U y = 62; y < 65; ++y)  // the line's middle, 63 px down
        for (U x = 74; x < 87; ++x)
          for (U c = 0; c < 3; ++c) {
            const std::size_t k = (y * kWide + x) * pixel + c;
            most = std::max(most, std::abs(int(whole[0][k]) - int(cut.at(0)[k])));
            if (c == 2) dimmed = std::min(dimmed, int(bare.at(0)[k]) - int(whole[0][k]));
          }
      const std::string what = std::string(light ? "a light" : "a drawing") + (walks ? ", in a march" : ", in a formula");
      EXPECT_LE(most, 2) << what;
      EXPECT_GT(dimmed, 20) << what;
    }
}

/// The curtains of `type` in a box of `size` that the eye is in and that `goes` by sideways. `apart`: with a number that changes, so that each step is asked for itself.
std::function<void(eval::test::Package&, U, U)> curtains(const char* type, double size, bool goes, bool apart) {
  return [=](eval::test::Package& s, U hills, U card) {
    Gas g{.type = type, .values = {{"ink", {0.1, 0.6, 0.2}}, {"every", {2 / size}}, {"up", {2 / size}}}, .size = size};
    g.more = [&](eval::test::Package& s, U shader) {
      const U v = s.shader_value(shader, "tick", {0});
      if (!apart) return;
      const auto zero = s.b.constant(0);
      s.pkg->composition->nodes[v]->properties.clear();
      s.base(v, P::ShaderElement, eval::test::expr({s.b.time().id, zero.id, zero.id, zero.id}));
    };
    with(g)(s, hills, card);
    if (!goes) return;
    const U n = U(s.pkg->composition->nodes.size()) - 1;
    for (U k = n; k > 0; --k)
      if (s.pkg->composition->nodes[k]->kind.AsDensity()) {
        std::erase_if(s.pkg->composition->nodes[k]->properties, [](const auto& p) { return p->id == P::Translation; });
        s.tween(k, P::Translation, s.t().root, constant({0, 0, 0}), constant({3, 0, 0}));
        break;
      }
  };
}
/// Those that say how far away they are go as far as that says, by one walk for all the steps, however much nearer and farther their box reaches: 10 codes off where four
/// texels are not read for one, and 70 off where the box alone told the way. Those that don't are told alike for every part of the ray, and no walk stands for another's.
void blurred_as_it_goes(void (*draw)(const Ask&, Pictures&), const char* type, int allowed) {
  for (const double size : {kCamera + .6, 4. * kCamera}) {
    SCOPED_TRACE(size);
    Pictures still, one, each;
    ASSERT_NO_FATAL_FAILURE(draw({.steps = 8, .more = curtains(type, size, false, false)}, still));
    ASSERT_NO_FATAL_FAILURE(draw({.steps = 8, .more = curtains(type, size, true, false)}, one));
    ASSERT_NO_FATAL_FAILURE(draw({.steps = 8, .more = curtains(type, size, true, true)}, each));
    const auto [most, many] = apart(one.at(0), each.at(0));
    const double rms = off(one.at(0), each.at(0)).second;
    std::printf("[air] %s in a box of %.1f: %.2f codes from a walk for each step, %d at the most\n", type, size, rms, most);
    EXPECT_LE(most, allowed);
    EXPECT_GT(apart(still.at(0), one.at(0)).second, 1000u);
  }
}
TEST_F(Materials, WhatSaysNothingOfWhereItLiesIsBlurredAsItGoes) { blurred_as_it_goes([](const Ask& a, Pictures& out) { draw(a, out); }, "CurtainsAnywhere", 2); }  // the lamps' grain is another in another scene
TEST_F(Materials, LightInABoxRoundTheEyeIsBlurredByHowFarAwayItIs) { blurred_as_it_goes([](const Ask& a, Pictures& out) { draw(a, out); }, "Curtains", 24); }

TEST_F(Materials, AThingInSpaceIsTheSameDrawnInPartsAndNearlySoAtHalfTheSize) {
  Pictures whole, parts, half;
  Gas g = mist(true, {-1.2, 0.1, 0.3});
  ASSERT_NO_FATAL_FAILURE(draw({.more = with(g)}, whole));
  ASSERT_NO_FATAL_FAILURE(draw({.dispatch_ns = 300'000, .more = with(g)}, parts));
  EXPECT_EQ(whole, parts);
  g.detail = .5f;
  ASSERT_NO_FATAL_FAILURE(draw({.more = with(g)}, half));
  std::size_t off = 0;
  for (std::size_t k = 0; k < whole.at(0).size(); ++k) off += std::abs(int(whole[0][k]) - int(half.at(0)[k])) > 4;
  EXPECT_LT(off, whole[0].size() / 50);  // the box's edges
}

}  // namespace
}  // namespace palladion::render::source::test
