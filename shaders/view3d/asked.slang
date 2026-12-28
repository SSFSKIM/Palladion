// Places that a kernel asks the authors' shaders about, where rays meet surfaces that wear them (cpp/render/materials/asked.h has the same, and
// what goes round it): it writes each into a slot of its own, and puts the slot's number on that shader's list; the authors' kernels go
// over the lists; and the kernel's next run finds each answer by its slot. Two turns of lists take each other's place: one is read while the other grows.
// The order in which a card fills a list is its own, and changes nothing that is found by a slot.
//
// The includer imports palladion.shader and palladion.graph.material_points, and for `ask` has met.slang.
#pragma once
static const uint kMostAskedCodes = 64u;
struct Asks {
    uint codes;          // the frame's shaders
    uint slots;
    uint answers;        // a record of four words for each slot, in words from here, as all of these
    uint draws;          // for each draw 1 + its look, or 0: it wears none
    uint told;           // for each look which of the shaders it is, and from bit 16 on what that reads
    uint heads;          // and its ImageHead
    uint own;            // the asker's own, which it keeps for each slot
    uint slabs;          // how many dispatches there are for the shaders, one after another
    MaterialView view[2];     // of each turn
    uint2 cut[kMostAskedCodes + 2u];  // of each shader: 1 << how many runs a dispatch of its has at most, and its first dispatch
    Atomic<uint> counts[2][kMostAskedCodes + 2u];  // of each turn: how many slots each shader's list has; and after the last one's all of them
};
// The look of a draw that wears a shader, or none.
static const uint kNoLook = 0xffffffffu;
uint askedLook(Asks* a, uint draw) { return ((uint*)a)[a->draws + draw] - 1u; }
// The slots of a turn, each shader's list as long as there are slots; after the last one's all of them.
uint* listOf(Asks* a, uint turn, uint k) { return (uint*)a + (a->view[turn].lists + a->slots * k); }
uint4 answerOf(Asks* a, uint slot) {
    uint* w = (uint*)a + (a->answers + 4u * slot);
    return uint4(w[0], w[1], w[2], w[3]);
}
void enlist(Asks* a, uint turn, uint look, uint slot) {
    const uint code = ((uint*)a)[a->told + look] & 0xffffu;
    listOf(a, turn, code)[a->counts[turn][code].add(1u)] = slot;
    listOf(a, turn, a->codes)[a->counts[turn][a->codes].add(1u)] = slot;
}

#ifdef MET_WORDS
#include "found_point.slang"
// From where a thing stands to where it stands at another moment.
struct Turned {
    Placed from, to;
    float3 x, y, z;     // the rows of the first one's inverse
    __init(Placed now, Placed then) {
        from = now, to = then;
        x = cross(now.y, now.z), y = cross(now.z, now.x), z = cross(now.x, now.y);
        const float volume = dot(x, now.x), by = volume != 0.0 ? 1.0 / volume : 0.0;
        x *= by, y *= by, z *= by;
    }
    float3 way(float3 v) { return to.way(float3(dot(x, v), dot(y, v), dot(z, v))); }
    float3 point(float3 p) { return way(p - from.at) + to.at; }
};
// The place where a ray meets a thing: as found_point.slang has it of a view's. `by`: how, but for the thing's own space.
void ask(Asks* a, uint turn, uint slot, uint look, Hit h, float3 from, SeenBy by) {
    uint* words = (uint*)a;
    const uint reads = words[a->told + look] >> 16;
    const Chunk chunk = chunkOfHit(h);
    const MetTriangle t = triangleOf(h, chunk);
    const float3 way = by.way;
    by = heldSeen(by);
    MaterialPoint at = {};
    at.position = from + way * h.far;
    at.own = t.c.point(t.w);
    at.front = dot(t.n, way) < 0.0;
    const float side = at.front ? 1.0 : -1.0;
    at.flatNormal = heldNormal(t.n * (side / sqrt(t.area)));
    const float3 n = t.place.normal(t.c.normal(t.w)) * side;
    const float size = max(length(n), 1e-30);
    at.normal = n / size;
    const float3 x = by.x * (by.wide / a->view[turn].steps), y = by.y * (by.wide / a->view[turn].steps);
    const float3 besideX = besideOn(by.way, at.flatNormal, x), besideY = besideOn(by.way, at.flatNormal, y);
    const float3 wx = t.shares(besideX), wy = t.shares(besideY);
    const float3 nx = t.place.normal(t.c.normal(wx)) * side / size, ny = t.place.normal(t.c.normal(wy)) * side / size;
    at.normalX = nx - at.normal * dot(at.normal, nx), at.normalY = ny - at.normal * dot(at.normal, ny);
    ImageHead* of = (ImageHead*)(words + a->heads) + look;
    if (of->bits == 0u) {
        readMesh(at, of, t.c, t.place, t.w, wx, wy, reads);
        if (of->place[0] != 0u) by.ownX = at.ownX, by.ownY = at.ownY;  // its corners have been moved, each by its own way
        else by.ownX = t.c.point(wx), by.ownY = t.c.point(wy);
    } else {  // a cut face, told in its body's own space: by rows that lead there from where the two stand at the step of SHADED
        const Turned back = Turned(t.place, placeOf(SHADED, chunk));
        const float3 here = at.position;
        at.position = back.point(here);
        readMesh(at, of, t.c, t.place, t.w, wx, wy, reads);
        at.position = here;
        const float3 x = back.way(besideX), y = back.way(besideY);
        [ForceUnroll] for (uint r = 0u; r < 3u; ++r) {
            const float3 row = words3((uint*)of + of->bits + 4u * r);
            by.ownX[r] = dot(row, x), by.ownY[r] = dot(row, y);
        }
    }
    uint* to = words + (a->view[turn].asked + a->view[turn].stride * slot);
    writeMaterialPoint(to, reads, kOfRest | slot, look, at);
    writeSeen(to + materialPointWords(reads), by);
    enlist(a, turn, look, slot);
}
#endif
