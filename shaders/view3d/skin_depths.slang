// How deep the places of cut faces lie in their bodies at rest (palladion.shader's IMatter, `at.depth`), for engine.materials: after
// find_materials.slang wrote the points, which lie inside but for those of pixels on a face's rim, and before the authors' code reads them. The skin is
// eval::BodyDepth::words' tree of triangles (cpp/eval/src/depth.cpp), in the space before the sizes that follow a value; those stretch
// it along its own axes, so boxes stay boxes and what is nearest is asked among the stretched ones.
import palladion.shader;
import palladion.graph.material_points;

struct SkinNode {
    float3 low;
    uint first;  // triangle; with no count the first of two nodes
    float3 high;
    uint count;
};
struct Deep {  // cpp/render/materials/src/materials.cpp's
    float4 rest[3];
    float3 size;
    uint pad;
    uint* skin;  // null: the look asks nothing
    uint2 pad2;
};
struct Slab { uint x; uint y; uint z; uint runs; };  // find_materials.slang's
struct Depths {
    uint* points;
    MaterialRun* runs;  // the slab's first
    Slab* slab;
    Deep* deeps;
    uint looks;  // past them come those of copies, which nothing cuts
    uint reads;  // of the material
};
[[vk::push_constant]] ConstantBuffer<Depths> g;

float squared(float3 v) { return dot(v, v); }

float offBox(SkinNode n, float3 p, float3 size) {
    return squared(max(max(n.low * size - p, p - n.high * size), 0.0));
}
// All about the place, so that single numbers tell what is near it as finely as they can.
float offEdge(float3 a, float3 b) {
    const float3 along = b - a;
    return squared(a + along * saturate(-dot(a, along) / max(dot(along, along), 1e-30)));
}
// The nearest of the triangles seen so far: how far it is, squared, and how far before its plane the place lies, above 0 inside.
struct Nearest {
    float off, side;
    // Where two meet in an edge that is nearest, both have the place on one side, or it lies in the plane of one.
    [mutating] void add(float off, float side) {
        if (off < this.off * 0.999999 || (off <= this.off * 1.000001 && abs(side) > abs(this.side))) this.side = side;
        this.off = min(this.off, off);
    }
};
float offTriangle(float3 a, float3 b, float3 c, float3 n) {
    const float nn = dot(n, n);
    if (nn > 0.0 && dot(cross(b - a, n), a) >= 0.0 && dot(cross(c - b, n), b) >= 0.0 && dot(cross(a - c, n), c) >= 0.0) {
        const float off = dot(a, n);
        return off * off / nn;
    }
    return min(offEdge(a, b), min(offEdge(b, c), offEdge(c, a)));
}

// How deep `place` lies, 0 outside.
float offSkin(uint* skin, float3 place, float3 size) {
    if (skin[0] == 0u) return 0.0;
    SkinNode* nodes = (SkinNode*)(skin + 4);
    float* corners = (float*)(skin + 4u + 8u * skin[0]);
    const float3 p = place * size;
    Nearest best = { 3.4e38, 0.0 };
    // Halves of halves, of 2^32 triangles at most, and one at each level waits.
    uint wait[32];
    float off[32];
    uint waiting = 0u, at = 0u;
    for (;;) {
        const SkinNode n = nodes[at];
        if (n.count != 0u) {
            for (uint k = 0u; k < n.count; ++k) {
                float* t = corners + 9u * (n.first + k);
                const float3 a = float3(t[0], t[1], t[2]) * size - p, b = float3(t[3], t[4], t[5]) * size - p, c = float3(t[6], t[7], t[8]) * size - p;
                const float3 n = cross(b - a, c - a);
                best.add(offTriangle(a, b, c, n), dot(a, n) / max(length(n), 1e-30));
            }
        } else {
            const float a = offBox(nodes[n.first], p, size), b = offBox(nodes[n.first + 1u], p, size);
            const float near = min(a, b), far = max(a, b);
            const uint other = b < a ? 1u : 0u;
            if (far < best.off) wait[waiting] = n.first + 1u - other, off[waiting] = far, ++waiting;
            if (near < best.off) {
                at = n.first + other;
                continue;
            }
        }
        while (waiting != 0u && off[waiting - 1u] >= best.off) --waiting;
        if (waiting == 0u) break;
        at = wait[--waiting];
    }
    return best.side > 0.0 ? sqrt(best.off) : 0.0;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csSkinDepths(uint3 group : SV_GroupID, uint i : SV_GroupIndex) {
    const uint run = group.y * 64u + group.x;
    if (run >= g.slab->runs) return;
    const MaterialRun r = g.runs[run];
    if (i >= r.count) return;
    uint* point = g.points + r.first + i * materialPointWords(g.reads);
    const uint look = point[1] & 0x7fffffffu;
    if (look >= g.looks) return;
    const Deep d = g.deeps[look];
    if (d.skin == nullptr) return;
    const float4 own = float4(asfloat(uint3(point[5], point[6], point[7])), 1.0);
    // A size below 0 is a mirror of the body, in which every depth is the same.
    writeDepth(point, g.reads, offSkin(d.skin, float3(dot(d.rest[0], own), dot(d.rest[1], own), dot(d.rest[2], own)), abs(d.size)));
}
