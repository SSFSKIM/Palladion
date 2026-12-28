// The light of glowing pieces summed up in the cells of a tree (cells/sums.slang), and the sums as places read them.
#include "cell.slang"
struct Sum {  // no vector over a border of 16 bytes, which Vulkan refuses
    float3 light;     // radiance times area
    float weight;     // the same as one number, by which every mean below counts
    float3 mid;
    float area;
    float3 normal;
    float pad0;
    float3 low;
    float pad1;
    float3 high;
    float pad2;
    float spread[6];  // xx yy zz xy xz yz
    float normals[6];
};
#include "../cells/cells.slang"
Sum* sumsOf() { return (Sum*)g.work->sums; }
Piece* pieces() { return (Piece*)g.work->things; }

Sum none() { Sum o = {}; return o; }
void squares(float3 a, float by, inout float to[6]) {
    to[0] += a.x * a.x * by, to[1] += a.y * a.y * by, to[2] += a.z * a.z * by, to[3] += a.x * a.y * by, to[4] += a.x * a.z * by, to[5] += a.y * a.z * by;
}
Sum itemOf(uint k, float times) {
    const Piece p = pieces()[k];
    Sum o = {};
    const float3 n = facing(p), a = corner(p, 0), b = corner(p, 1), c = corner(p, 2);
    const float twice = length(n);
    o.area = twice / 2 * times, o.light = light(p) * o.area, o.weight = grey(o.light);
    o.mid = (a + b + c) * (1.0 / 3.0), o.normal = n / max(twice, 1e-20);
    o.low = min(min(a, b), c), o.high = max(max(a, b), c);
    squares(a - o.mid, 1.0 / 12.0, o.spread), squares(b - o.mid, 1.0 / 12.0, o.spread), squares(c - o.mid, 1.0 / 12.0, o.spread);
    squares(o.normal, 1, o.normals);
    return o;
}
Sum join(Sum a, Sum b) {
    if (!(a.weight > 0)) return b;
    if (!(b.weight > 0)) return a;
    Sum o = {};
    o.weight = a.weight + b.weight, o.area = a.area + b.area, o.light = a.light + b.light;
    const float p = a.weight / o.weight, q = b.weight / o.weight;
    const float3 d = b.mid - a.mid;
    o.mid = a.mid + d * q, o.normal = a.normal * p + b.normal * q;
    o.low = min(a.low, b.low), o.high = max(a.high, b.high);
    for (uint k = 0; k < 6; ++k) o.spread[k] = a.spread[k] * p + b.spread[k] * q, o.normals[k] = a.normals[k] * p + b.normals[k] * q;
    squares(d, p * q, o.spread);
    return o;
}
static const uint kMostSummed = 4096;
#include "../cells/sums.slang"

struct Packed {
    Lit* lit;
    Walk* walk;
};
// Every cell as a place reads it: the pairs, the cells and the leaves, whichever there are.
[shader("compute")]
[numthreads(64, 1, 1)]
void csPack(uint3 id: SV_DispatchThreadID) {
    Work* w = g.work;
    const Head h = *w->head;
    uint n = id.x;  // one after another: pairs, cells, leaves
    if (n >= h.pairs + h.cells + h.leaves) return;
    uint number;
    Lit o = {};
    if (n < h.pairs) {
        number = n;
        const Pair p = w->pairs[n];
        o.from = p.left, o.many = p.right, o.map = p.first, o.to = p.last + 1;
        o.name = hashOf(w->cells[p.first].name + hashOf(w->cells[p.last].name));
    } else if (n < h.pairs + h.cells) {
        const uint c = n - h.pairs;
        number = w->room + c;
        o.from = 2 * w->room + w->cells[c].first, o.many = w->cells[c].count, o.map = c, o.to = c + 1, o.name = w->cells[c].name;
    } else {
        const uint l = n - h.pairs - h.cells, c = w->leaves[l].cell;
        number = 2 * w->room + l;
        o.from = w->leaves[l].first, o.many = w->leaves[l].count, o.map = c, o.to = c + 1;
        o.name = hashOf(w->cells[c].name + 1 + l - w->cells[c].first);
    }
    const Sum s = sumsOf()[number];
    const float square = max(s.spread[0] + s.spread[1] + s.spread[2], 1e-18), size = sqrt(square);
    float turns = 0;
    for (uint k = 0; k < 6; ++k) turns += s.normals[k] * s.normals[k] * (k < 3 ? 1 : 2);
    const float3 half_ = (s.high - s.low) / 2 / size, off = ((s.high + s.low) / 2 - s.mid) / size;
    o.mid[0] = s.mid.x, o.mid[1] = s.mid.y, o.mid[2] = s.mid.z, o.size = size;
    o.light[0] = s.light.x, o.light[1] = s.light.y, o.light[2] = s.light.z;
    for (uint k = 0; k < 3; ++k) o.spread[k] = halves(s.spread[2 * k] / square, s.spread[2 * k + 1] / square), o.normals[k] = halves(s.normals[2 * k], s.normals[2 * k + 1]);
    o.normal[0] = halves(s.normal.x, s.normal.y), o.normal[1] = halves(s.normal.z, .8 + .2 * turns);
    o.area = halves(min(s.area / square, 6e4), 0);
    o.box[0] = halves(half_.x, half_.y), o.box[1] = halves(half_.z, off.x), o.box[2] = halves(off.y, off.z);
    Packed* to = (Packed*)w->packed;
    to->lit[number] = o;
    Walk k;
    k.mid[0] = s.mid.x, k.mid[1] = s.mid.y, k.mid[2] = s.mid.z, k.size = size, k.weight = s.weight;
    k.box[0] = o.box[0], k.box[1] = o.box[1], k.box[2] = o.box[2], k.from = o.from, k.many = o.many;
    to->walk[number] = k;
}
