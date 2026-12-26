// How deep the places of cut faces lie in their bodies at rest (palladion.shader's IMatter, `at.depth`), for engine.materials: after
// find_materials.slang wrote the points, each of which is known to lie inside, and before the authors' code reads them. The skin is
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
    return squared(a - along * saturate(dot(a, along) / max(dot(along, along), 1e-30)));
}
float offTriangle(float3 a, float3 b, float3 c) {
    const float3 n = cross(b - a, c - a);
    const float nn = dot(n, n);
    if (nn > 0.0 && dot(cross(b - a, n), a) >= 0.0 && dot(cross(c - b, n), b) >= 0.0 && dot(cross(a - c, n), c) >= 0.0) {
        const float off = dot(a, n);
        return off * off / nn;
    }
    return min(offEdge(a, b), min(offEdge(b, c), offEdge(c, a)));
}

float offSkin(uint* skin, float3 place, float3 size) {
    if (skin[0] == 0u) return 0.0;
    SkinNode* nodes = (SkinNode*)(skin + 4);
    float* corners = (float*)(skin + 4u + 8u * skin[0]);
    const float3 p = place * size;
    const float3 way = abs(size);  // a negative one turns its boxes round
    const float3 turn = select(size < 0.0, -1.0, 1.0);
    float best = 3.4e38;
    // Halves of halves, of 2^32 triangles at most, and one at each level waits.
    uint wait[32];
    float off[32];
    uint waiting = 0u, at = 0u;
    for (;;) {
        const SkinNode n = nodes[at];
        if (n.count != 0u) {
            for (uint k = 0u; k < n.count; ++k) {
                float* t = corners + 9u * (n.first + k);
                best = min(best, offTriangle(float3(t[0], t[1], t[2]) * size - p, float3(t[3], t[4], t[5]) * size - p, float3(t[6], t[7], t[8]) * size - p));
            }
        } else {
            const float a = offBox(nodes[n.first], p * turn, way), b = offBox(nodes[n.first + 1u], p * turn, way);
            const float near = min(a, b), far = max(a, b);
            const uint other = b < a ? 1u : 0u;
            if (far < best) wait[waiting] = n.first + 1u - other, off[waiting] = far, ++waiting;
            if (near < best) {
                at = n.first + other;
                continue;
            }
        }
        while (waiting != 0u && off[waiting - 1u] >= best) --waiting;
        if (waiting == 0u) break;
        at = wait[--waiting];
    }
    return sqrt(best);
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
    writeDepth(point, g.reads, offSkin(d.skin, float3(dot(d.rest[0], own), dot(d.rest[1], own), dot(d.rest[2], own)), d.size));
}
