// What the kernel round an author's IAlongRay is handed (cpp/shaderc/src/wrapper.cpp, along_ray.v1; cpp/render/materials/src/
// space.cpp fills it), and what it leaves: a product of the form bodies.v1 (palladion/body.slang). A group is a tile of 8 x 8
// lines of sight that may meet the thing; for the tiles around those one says that there is nothing.
module space_rays;
__exported import palladion.space;

public struct SpaceHead {
    public float3 eye; public uint perspective;
    public float3 across; public uint tilesAcross;  // from a line of sight's place in the picture, -1 to 1 and up
    public float3 up; public uint tiles;            // of the whole picture; the list of those that are walked follows
    public float3 ahead; public uint walked;        // of the list, the first; those after them are nothing
    public float2 scale, first;                     // a texel's middle to that place
    public float4 own[3];                           // rows: from the view's world to the thing's own space
    public float3 low; public float least;          // its box there; the distances' code (BodyRange)
    public float3 high; public float per;
    public uint2 size;                              // texels
    public float light, cover;                      // what its light is multiplied by; how much of it there is
    public float side;                              // of a texel, metres: at the distance 1, or everywhere
    public float opening, sharp;                    // the lens, in metres
    public uint seed;
    public uint turns;                              // 1: its colours are light in the scene, and not shown as written
};
static const uint kPerRow = 64u;  // groups in a row; space.cpp

// Where one thread of a tile is; false where it has nothing to walk.
public struct SpaceTexel { public uint2 at; public uint* record; public bool walks, stores; };
public SpaceTexel spaceTexel(SpaceHead* h, uint* places, uint first, uint3 group, uint3 thread) {
    SpaceTexel t;
    t.at = uint2(0u), t.record = places, t.walks = t.stores = false;
    const uint slot = first + group.y * kPerRow + group.x;
    const uint tile = ((uint*)(h + 1))[slot];
    if (tile == 0xffffffffu) return t;
    t.at = uint2(tile % h->tilesAcross, tile / h->tilesAcross) * 8u + thread.xy;
    t.stores = all(t.at < h->size);
    if (slot >= h->walked) return t;
    if (all(thread.xy == 0u)) places[tile] = slot;
    t.record = places + ((h->tiles + 7u) & ~7u) + (slot * 64u + thread.y * 8u + thread.x) * 8u;
    t.walks = t.stores;
    return t;
}
// Its line of sight, in the thing's own space.
public Ray spaceRay(SpaceHead* h, uint2 texel) {
    const float2 q = float2(texel) * h->scale + h->first;
    const float3 side = h->across * q.x + h->up * q.y;
    const bool deep = h->perspective != 0u;
    const float4 from = float4(deep ? h->eye : h->eye + side, 1.0);
    const float3 way = deep ? h->ahead + side : h->ahead;
    const float3 own = float3(dot(h->own[0], from), dot(h->own[1], from), dot(h->own[2], from));
    const float3 to = float3(dot(h->own[0].xyz, way), dot(h->own[1].xyz, way), dot(h->own[2].xyz, way));
    const float long = length(to), metres = length(way);
    if (!(long > 0.0)) return rayOf(own, float3(0.0, 0.0, 1.0), 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.5, 1.0);  // of no thickness
    const float scale = long / metres;  // its units in a metre along here
    // A march's steps begin at another place in each of a few texels, so that no plane of them shows (Jimenez, "Next Generation
    // Post Processing in Call of Duty", 2014).
    const float first = frac(52.9829189 * frac(dot(float2(texel) + 0.5, float2(0.06711056, 0.00583715))));
    const Ray r = rayOf(own, to / long, 0.0, 1.0 / 0.0, deep ? 0.0 : h->side * scale, deep ? h->side / metres : 0.0,
                        h->opening * scale, max(h->sharp, 1e-6) * long, first, 1.0 / long);
    return r.inBox(h->low, h->high);
}
