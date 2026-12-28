#define VIEW_PAINTED
#define VIEW_TILES
// The places at which painted surfaces' shaders state their light (palladion.shader's ILitAtPlace), of all points that say the same
// one, once: a mark's pixels are told one light, and it is asked once. After the kernels round the authors' `place`, which leave
// what was said where what arrives will lie (material_points.slang, writeLightPlace), and before the rays (shadows/placed.slang),
// which go over the list made here. For each of its points find_materials.slang's ask then names a slot of the table, whose entry
// gather_painted.slang looks up; by then every slot has its number.
//
// Two places are one where they agree to 2^-18 of their largest coordinate, the normal to 14 bits a side and `clear` to a 1024th
// or so: pixels work out the middle of one mark each from their own place on it, and that never comes out the same to the last bit.
// The entry is made from the numbers so held, so whichever point makes it writes the same.
//
// VIEW_THROUGH: of a view's see-through fragments.
import palladion.shader;
import palladion.graph.material_points;
import palladion.gpu.push;
#include "palladion/msaa.slang"
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#include "shade.slang"
#include "lamps_of.slang"
#include "painted_asks.slang"
#ifdef VIEW_THROUGH
#include "through.slang"
#endif

struct Slab { uint x; uint y; uint z; uint runs; };  // find_materials.slang's
struct Slot { Atomic<uint> point; uint number; };     // 1 + where in `points` the point is that made it; the entry's number
struct Merge {
    Shaded* shaded;
    uint* tables;          // find_materials.slang's
    uint* points;
    MaterialRun* runs;     // the slab's first
    Slab* slab;            // its own dispatch
    MaterialLook* looks;
    PlacesHead* places;
    Atomic<uint>* counts;  // how many places there are, for who sizes this
    ThroughEntry* entries; // VIEW_THROUGH
    uint room;             // places
    uint slots;            // a power of two
    [MayBeNull] Earlier* earlier;  // `count` of them
    [MayBeNull] Place* middle;     // where a frame's marks are lit at the middle of its shutter
    [MayBeNull] Place* copies;     // and copies are among them
    uint count, stride, steps, pad;
};
[[vk::push_constant]] ConstantBuffer<Merge> g;

struct Said {
    uint look;    // whose surface it is, and which of its sides is seen
    float3 own;
    uint normal;
    float clear;
    bool lit;     // what was said is a place
    bool same(Said o) { return look == o.look && all(asuint(own) == asuint(o.own)) && normal == o.normal && asuint(clear) == asuint(o.clear); }
    uint hash() {
        uint h = look;
        const uint w[5] = { asuint(own.x), asuint(own.y), asuint(own.z), normal, asuint(clear) };
        [ForceUnroll] for (uint k = 0u; k < 5u; ++k) h = (h ^ w[k]) * 0x9e3779b1u, h ^= h >> 15;
        h *= 0x85ebca6bu;
        return h ^ h >> 13;
    }
}
uint askAt(uint* from) { return materialPointWords(codeReads(g.tables, g.looks[from[1] & 0x7fffffffu].code) & 255u); }
Said saidAt(uint* from, uint* to) {
    const LightPlace p = readLightPlace(to);
    Said o;
    o.look = from[1];
    // A copy's index is common to all views, unlike the offset behind this step's runs.
    const uint id = o.look & 0x7fffffffu;
    if (id >= g.tables[4]) o.look = (o.look & 0x80000000u) | kPlaceOfCopy | (id - g.tables[4]);
    const float3 a = abs(p.own);
    const uint most = asuint(max(a.x, max(a.y, a.z))) >> 23;
    const float step = most > 18u ? asfloat((most - 17u) << 23) : 0.0;
    o.own = step > 0.0 ? rint(p.own / step) * step + 0.0 : float3(0.0);  // no -0, which has other bits
    const float size = length(p.normal);
    o.normal = octahedral(p.normal / size, 14);
    o.clear = asfloat((asuint(max(p.clear, 0.0)) + 0x1000u) & ~0x1fffu);
    o.lit = most < 255u && size > 0.0 && isfinite(size) && isfinite(o.clear) && all(isfinite(p.own));
    return o;
}

uint triangleOf(uint* from, uint* to) {
    const PaintedAsk ask = readPaintedAsk(to);
#ifdef VIEW_TILES
    return 1u + ((from[1] & 0x7fffffffu) - g.tables[4]);
#elif defined(VIEW_THROUGH)
    return g.entries[from[0] & ~kOfRest].triangle;
#else
    return surfaceAt(litOf(g.shaded)->surfaces, ask.pixel, ask.surface).triangle;
#endif
}
// A place more, whose number is given back.
uint made(Said s, uint triangle, bool front, uint skip, bool reuse = true) {
    // Count every slot, including a hit in an earlier table. Sizing by new rays
    // alone would shrink the next frame's hash table until almost every probe missed.
    g.counts->add(1u);
    g.places->room.max(g.room), g.places->slots.max(g.slots);
    const Chunk chunk = chunkOf(SHADED, triangle);
    Placed placed = placeOf(chunk);
    if (uint64_t(g.middle) != 0u) {
        if (!isCopy(SHADED, triangle)) placed = placedAt(g.middle + chunk.draw, SHADED->step);
        else {
            // A row may show a different child in the middle. An absent child has a
            // zero matrix. Choose the nearest instant at which this child exists.
            for (uint i = 0u; i < g.steps; ++i) {
                const uint k = (i & 1u) == 0u ? (g.steps + i) / 2u : g.steps / 2u - (i + 1u) / 2u;
                const Placed p = placedAt(g.copies + (k * g.stride + chunk.place), SHADED->step);
                if (any(p.x != 0.0) || any(p.y != 0.0) || any(p.z != 0.0)) { placed = p; break; }
            }
        }
    }
    const float3 normal = placed.normal(fromOctahedral(s.normal, 14)) * (front ? 1.0 : -1.0);
    PlaceEntry e;
    e.at = placed.point(s.own), e.normal = octahedral(normal / max(length(normal), 1e-30), 16), e.clear = s.clear;
    e.whose = isCopy(SHADED, triangle) ? kPlaceOfCopy | chunk.place : 1u + drawOf(SHADED, triangle);
    e.pad0 = skip, e.pad1 = 0u;  // lamp shares the shader does not read
    // Compare the actual inputs to the rays. A hash collision can cost work but
    // cannot give a mark anyone else's light. Never read an earlier point pool.
    for (uint t = 0u; reuse && t < g.count; ++t) {
        PlacesHead* h = g.earlier[t].places;
        const uint slots = h->slots.load(), room = h->room.load();
        if (slots == 0u) continue;
        uint2* prev = slotsOf(h, room);
        const uint start = s.hash();
        for (uint probe = 0u; probe < 16u; ++probe) {
            const uint2 match = prev[(start + probe) & (slots - 1u)];
            if (match.x == 0u) break;
            if (match.y >= room) continue;  // a previous table's answer, or a retry
            const PlaceEntry old = entriesOf(h)[match.y];
            if (old.whose == e.whose && old.pad0 == skip && old.normal == e.normal && old.clear == e.clear && all(asuint(old.at) == asuint(e.at)))
                return kEarlier | (t << 24) | match.y;
        }
    }
    const uint n = g.places->count.add(1u);
    if (n >= g.room) return n;
    if ((n & 63u) == 0u) g.places->x.max(min(n >> 6, 1023u) + 1u), g.places->y.max((n >> 16) + 1u), g.places->z.max(1u);
    entriesOf(g.places)[n] = e;
    return n;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csMerge(uint3 group : SV_GroupID, uint i : SV_GroupIndex) {
    const uint n = group.x + 64u * group.y;
    if (n >= g.slab->runs) return;
    const MaterialRun run = g.runs[n];
    if (i >= writtenIn(run)) return;
    const uint told = codeReads(g.tables, g.looks[g.points[run.first + 1u] & 0x7fffffffu].code), own = materialPointWords(told & 255u);
    const uint at = run.first + i * (own + arrivingWords(told));
    uint* from = g.points + at;
    uint* to = from + own;
    const Said mine = saidAt(from, to);
    if (!mine.lit) return;  // its own point stands
    const bool front = (from[1] >> 31) != 0u;
    const uint skip = g.looks[from[1] & 0x7fffffffu].cut >> 8;
    Slot* slots = (Slot*)slotsOf(g.places, g.room);
    uint slot = mine.hash();
    for (uint k = 0u; k < 16u; ++k, ++slot) {
        slot &= g.slots - 1u;
        uint who = slots[slot].point.load();
        if (who == 0u) {
            who = slots[slot].point.compareExchange(0u, at + 1u);
            if (who == 0u) {
                slots[slot].number = made(mine, triangleOf(from, to), front, skip);
                to[1] = slot;
                return;
            }
        }
        uint* other = g.points + (who - 1u);
        if (mine.same(saidAt(other, other + askAt(other)))) {
            to[1] = slot;
            return;
        }
    }
    // Direct indices bypass the table, so the answer must be local.
    to[1] = kPlaceNumber | made(mine, triangleOf(from, to), front, skip, false);  // it costs its rays and changes nothing
}
