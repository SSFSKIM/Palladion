// What all kernels of the study share: one record of addresses and numbers, written by sim.py (Scene there; keep the two in step).
struct State { float3 u; float3 v; };                      // from the place X of the period's start; speed
struct Tile { uint own0, own, rim0, rim, tri0, tris, hin0, hins, off0, gat0, otri0, otris, oedge0, oedges, solid, pad; };   // solid: which closed body its faces help to close, 0 none
struct Fold { float4 c; };                                 // a hinge's four weights times the root of its stiffness
struct Face { float4 inv; float area; };                   // of the pattern: rows of its inverse; m2
struct Box { float3 lo0, hi0, lo1, hi1; float3 axis; float cone; float loose; };
struct Lump { float3 n; float3 c; float r; };                // a body's piece from afar: its area times its normals, its middle, how far it reaches
struct Contact { uint a, b, c, d; float3 rub; };           // bit 31 of a: edges; of b: the side, of c: that a side is known. rub: how far it was dragged along since it stuck, metres
struct Scene {
    uint* away;                                            // of a body's point, 1: its skin has folded into itself there, no obstacle (from G.base on)
    float3* X; State* S0; State* S1; int* F;               // F: contact's push and how many gave it, four whole numbers a point, so that no order shows
    float* w; float* m; float3* push;                      // 1 / mass; what a period keeps: gravity, air, a pull
    Tile* tiles; uint* rim; uint* tri; uint* hin; uint16_t* off; uint16_t* gat; uint* otri; uint16_t* oedge; uint* near;
    Face* face; Fold* fold; uint* faces;                   // faces: the cloth's and then the bodies', three points each
    uint* fgat; uint* foff;                                // of each point its faces
    Box* boxes; uint2* pairs; Contact* hits; uint* count;  // count: 0 pairs, 1 and 2 the most of pairs and hits, 3 a point went astray, 4.. the hits' dispatch, 8.. pairs' dispatch, 11 the table was too small
    float3* bodyP; float3* bodyV; float3* bodyP1; float3* bodyV1;    // the bodies at both ends of a step
    uint* many;                                            // how many pairs were about to push a point in the last small step
    uint* room;                                            // how far the nearest thing is from what the point belongs to, in millionths of the gap
    float2* loose;                                         // each cloth point: how far off its straight way it is looked for, and how far it went off so far in this period
    Lump* lumps;
    Contact* before; uint* table;                          // the pairs of the last period (the two lists take turns), and where each lies: a hash of its four points gives its number + 1
    float3* way;                                           // each cloth point's mean speed over the last period, which `find` takes it to go on with: the momentary one quivers
    uint tableN; uint points, cloth, tileN, clothTiles, faceN, edgeN, bodies, maxPairs, maxHits, base;
    float kWarp, kWeft, kShear, squeeze, damp, foldDamp;   // N/m; how much less it resists being pressed; seconds
    float dt; uint subs;                                   // steps a period
    float gap, slack, mu, hard, soak;                      // contact: metres kept, looked ahead, friction, stiffness and damping as shares
    float3 gravity; float airN, airT;                      // air: rho / 2 times the plate's numbers
    float3 wind; float gust, gustSize; float quantum; float calm;      // calm: the fastest a point may go, 0 no limit: for a start that is under strain
};
struct Push { Scene* g; uint flip; uint sub; float t; float4 a, b, c; uint4 i; };
[[vk::push_constant]] ConstantBuffer<Push> P;
#define G (*P.g)
// No kernel loops over a number from memory without a ceiling: a wrong one must give a wrong cloth and not a card that hangs.
Tile tileAt(uint i) { Tile t = G.tiles[i]; t.own = min(t.own, 64); t.rim = min(t.rim, 192); t.tris = min(t.tris, 1023); t.hins = min(t.hins, 1023); t.otris = min(t.otris, 256); t.oedges = min(t.oedges, 256); return t; }
Contact* list() { return P.i.w != 0 ? G.before : G.hits; }
Contact* last() { return P.i.w != 0 ? G.hits : G.before; }
State* now() { return P.flip != 0 ? G.S1 : G.S0; }
State* next() { return P.flip != 0 ? G.S0 : G.S1; }
float looseness(uint v) { return v < G.cloth ? G.loose[v].x : .5 * G.slack; }
float3 going(uint v) { return v < G.cloth ? G.way[v] : G.S0[v].v; }
