// Where a ray goes through a surface whose shader says an opacity, as the kernel round the author's code is handed it that asks the
// opacity and nothing else (palladion/opacity_asks.slang says how such a place is listed; cpp/render/opacity/opacity.h writes the records
// below and runs the kernels). The point is as found_points.slang has it of a view's, but for its precision: a triangle's shares have 16
// bits here. What the type's `reads` leaves out, and what its opacity doesn't look at, no kernel has. It is written into
// the kernel when a package is built (cpp/shaderc): what changes the records is another version, in the kernel's name.
module opacity_alone;
import palladion.shader;
import palladion.graph.material_points;
#include "scene_types.slang"
#include "triangles.slang"
#include "surfaces.slang"
#include "found_point.slang"
#include "palladion/opacity_asks.slang"

// At OpacityAsks.frame; `words` below are counted from the lists' head.
struct OpacityFrame {
    float3 scene;      // where the space that the instances stand in begins in the scene
    float picture;     // how high the picture is at a metre from the camera, or with an orthographic one anywhere: MaterialPoint.frame's
    float3 eye;        // of the view, in that space
    float perspective;
    float3 ahead;      // unit
    uint looks;        // words: an OpacityLook each
    uint places;       // words: for each instance that is no copy, where its three rows of four lie, or 0
    uint placed;       // how many those are; copies' instances come after them
    uint2 pad;
    uint step[8];      // the shutter's step that each moment shows
};
// A draw's shape at one step. Of what is made for the frame the address follows only as it is recorded: then `verticesOf` or `indicesOf` is one
// more than which of the sources has it, and the address is counted from that one's.
struct OpacityShape {
    uint64_t vertices, indices;
    uint verticesOf, indicesOf;
};
// The copies of a draw at one of their steps (rays.h, CopiesOf).
struct OpacityCopies {
    float4 space[3], below[3];  // rows
    uint source, matrices;  // which of the sources has the rows' matrices, and where, in words
    uint first, rows;       // its instances
};
struct OpacityLook {
    ImageHead head;           // the first of it: Metal takes no address of a field
    uint shapes, shapeCount;  // words: a shape for each step, or fewer: the last then stands for the rest
    uint values, valueSteps;  // words: what Params is filled from, for each step, likewise
    uint valueWords, valueRows;  // how many each has; and how many lie side by side for each step, one for each row of the copies' table, or 1
    uint copies, copyCount;   // words: an OpacityCopies each; or no copies
    float base[3];            // the surface's own colour, linear
    float opacity;            // and its own opacity, by which the shader's is multiplied
    uint own, ownBase, ownOpacity;  // one more than which of the sources has the copies' own, and where the first row's are, in words, or ~0
    uint cut;                 // of a cut face MaterialLook.cut's, else 0
    float4 inside[3];         // and three rows that lead from its corners' space to its body's own
};

public struct OpacityPlace {
    public MaterialPoint at;
    public uint values;    // words
    public float opacity;  // of the surface's own
};
public uint opacityCount(uint* asks, uint code) {
    OpacityAsks* a = (OpacityAsks*)asks;
    return min(a->count[code].load(), a->list[code].y);
}
uint* entryOf(uint* asks, uint code, uint n) { return asks + (((OpacityAsks*)asks)->list[code].x + kOpacityAskWords * n); }
// Whether the ray of an entry is let by so far. What blocks it blocks it whatever else is in its way: takeFrom.
public bool opacityMatters(uint* asks, Atomic<uint>* words, uint code, uint n) { return words[entryOf(asks, code, n)[0]].load() < kTakesAll; }
public void opacityTakes(uint* asks, Atomic<uint>* words, uint code, uint n, float share) { takeFrom(words + entryOf(asks, code, n)[0], taken(share)); }

Placed placedBy(float4 x, float4 y, float4 z) {
    Placed o;
    o.x = float3(x.x, y.x, z.x), o.y = float3(x.y, y.y, z.y), o.z = float3(x.z, y.z, z.z), o.at = float3(x.w, y.w, z.w);
    o.side = dot(cross(o.x, o.y), o.z) < 0.0 ? -1.0 : 1.0, o.mirrored = false;
    return o;
}
float4 rowAt(float* m, uint r) { return float4(m[4u * r], m[4u * r + 1u], m[4u * r + 2u], m[4u * r + 3u]); }
// A row of a matrix times another, whose rows are x, y and z.
float4 rowThrough(float4 a, float4 x, float4 y, float4 z) { return a.x * x + a.y * y + a.z * z + float4(0.0, 0.0, 0.0, a.w); }
uint64_t sourced(uint64_t* sources, uint64_t at, uint of) { return of == 0u ? at : sources[of - 1u] + at; }

// `sources`: the addresses of what is made for the frame.
public OpacityPlace opacityPlace(uint* asks, uint64_t* sources, uint code, uint n, uint reads) {
    OpacityAsk e = readOpacityAsk(entryOf(asks, code, n));
    OpacityFrame* frame = (OpacityFrame*)(asks + ((OpacityAsks*)asks)->frame);
    OpacityLook* look = (OpacityLook*)(asks + frame->looks) + e.look;
    const uint step = frame->step[e.moment];
    OpacityPlace o;
    o.opacity = look->opacity;
    float3 base = float3(look->base[0], look->base[1], look->base[2]);
    // Where the instance stands, and of which row it is.
    Placed place;
    uint row = 0u;
    if (look->copyCount == 0u) {
        float* m = (float*)(asks + (asks + frame->places)[e.instance]);
        place = placedBy(rowAt(m, 0u), rowAt(m, 1u), rowAt(m, 2u));
    } else {
        OpacityCopies* c = (OpacityCopies*)(asks + look->copies);
        for (uint k = 1u; k < look->copyCount && e.instance - c->first >= c->rows; ++k) c = c + 1;
        row = min(e.instance - c->first, c->rows - 1u);
        float* m = (float*)sources[c->source] + (c->matrices + 12u * row);
        const float4 bx = c->below[0], by = c->below[1], bz = c->below[2];
        const float4 x = rowThrough(rowAt(m, 0u), bx, by, bz), y = rowThrough(rowAt(m, 1u), bx, by, bz), z = rowThrough(rowAt(m, 2u), bx, by, bz);
        place = placedBy(rowThrough(c->space[0], x, y, z), rowThrough(c->space[1], x, y, z), rowThrough(c->space[2], x, y, z));
        if (look->own != 0u) {
            uint* own = (uint*)sources[look->own - 1u];
            if (look->ownBase != ~0u) base = words3(own + look->ownBase + 3u * row);
            if (look->ownOpacity != ~0u) o.opacity *= saturate(asfloat(own[look->ownOpacity + row]));
        }
    }
    o.values = look->values + look->valueWords * (look->valueRows * min(step, look->valueSteps - 1u) + min(row, look->valueRows - 1u));
    // Its triangle, as met.slang has it.
    const OpacityShape shape = ((OpacityShape*)(asks + look->shapes))[min(step, look->shapeCount - 1u)];
    uint* corners = (uint*)sourced(sources, shape.indices, shape.indicesOf) + 3u * e.triangle;
    Corners t = {};
    t.vertices = (uint*)sourced(sources, shape.vertices, shape.verticesOf), t.at = uint3(corners[0], corners[1], corners[2]);
    t.pa = words3(t.vertices + 6u * t.at.x), t.pb = words3(t.vertices + 6u * t.at.y), t.pc = words3(t.vertices + 6u * t.at.z);
    const float3 w = float3(1.0 - e.corner.x - e.corner.y, e.corner);
    const float3 b = place.way(t.pb - t.pa), c = place.way(t.pc - t.pa), across = cross(b, c) * place.side;
    const float area = max(dot(across, across), 1e-30);
    if (e.wide < 0.0) {  // from all round: as from the way whose slant is about the mean of all of them, by how much each brings
        e.way = across * (-0.6 / sqrt(area)) - b * (0.8 / max(length(b), 1e-30));
        e.wide *= -sqrt(sqrt(area));
    }
    MaterialPoint at = {};
    const float3 here = place.point(t.point(w));
    at.own = t.point(w);
    at.front = dot(across, e.way) < 0.0;
    const float side = at.front ? 1.0 : -1.0;
    at.flatNormal = across * (side / sqrt(area));
    const float3 smooth = place.normal(t.normal(w)) * side;
    const float size = max(length(smooth), 1e-30);
    at.normal = smooth / size;
    // What lies a ray's width beside it, along two ways across: that width is to a shader what a pixel is.
    const float turned = e.way.z >= 0.0 ? 1.0 : -1.0, p = -1.0 / (turned + e.way.z), q = e.way.x * e.way.y * p;
    const float3 aside = float3(1.0 + turned * e.way.x * e.way.x * p, turned * q, -turned * e.way.x) * e.wide, down = float3(q, turned + e.way.y * e.way.y * p, -e.way.y) * e.wide;
    const float along = dot(e.way, at.flatNormal), edge = abs(along) < 1e-4 ? (along < 0.0 ? -1e-4 : 1e-4) : along;
    at.positionX = aside - e.way * (dot(aside, at.flatNormal) / edge), at.positionY = down - e.way * (dot(down, at.flatNormal) / edge);
    // And how the corners' shares change along a way in the plane.
    const float3 square = across * (place.side / area);
    const float2 ox = float2(dot(cross(at.positionX, c), square), dot(cross(b, at.positionX), square)), oy = float2(dot(cross(at.positionY, c), square), dot(cross(b, at.positionY), square));
    const float3 wx = float3(-ox.x - ox.y, ox), wy = float3(-oy.x - oy.y, oy);
    at.ownX = t.point(wx), at.ownY = t.point(wy);
    const float3 nx = place.normal(t.normal(wx)) * side / size, ny = place.normal(t.normal(wy)) * side / size;
    at.normalX = nx - at.normal * dot(at.normal, nx), at.normalY = ny - at.normal * dot(at.normal, ny);
    at.position = here + frame->scene;
    at.toEye = -e.way;
    at.steps = 1.0;
    at.frame = frame->picture * (frame->perspective != 0.0 ? abs(dot(here - frame->eye, frame->ahead)) : 1.0);
    at.base = base;
    at.cut = (look->cut & 1u) != 0u, at.insideGiven = (look->cut & 2u) != 0u;
    if (at.cut) {  // it is told its body's own space, and has no images: found_point.slang
        const float4 x = look->inside[0], y = look->inside[1], z = look->inside[2];
        at.own = float3(dot(x, float4(at.own, 1.0)), dot(y, float4(at.own, 1.0)), dot(z, float4(at.own, 1.0)));
        at.ownX = float3(dot(x.xyz, at.ownX), dot(y.xyz, at.ownX), dot(z.xyz, at.ownX)), at.ownY = float3(dot(x.xyz, at.ownY), dot(y.xyz, at.ownY), dot(z.xyz, at.ownY));
        at.color = 1.0;
    } else {
        readMesh(at, (ImageHead*)look, t, place, w, wx, wy, reads);
    }
    o.at = at;
    return o;
}
