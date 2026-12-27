// Air that goes along with a wind and turns by itself: the curl of a smooth random field, so that none of it is made or lost.
uint airHash(uint x) {
    x ^= x >> 16, x *= 0x7feb352du, x ^= x >> 15, x *= 0x846ca68bu;
    return x ^ x >> 16;
}
uint airAt(int3 c, uint k) { return airHash(uint(c.x) * 73856093u ^ uint(c.y) * 19349663u ^ uint(c.z) * 83492791u ^ k * 2654435761u); }
float3 airDir(int3 c, uint k) {
    const uint h = airAt(c, k);
    return float3(h & 1023, h >> 10 & 1023, h >> 20 & 1023) / 511.5 - 1;
}
float3 airCurl(float3 x, uint k) {
    const int3 c = int3(floor(x));
    const float3 f = x - floor(x), s = f * f * f * (f * (f * 6 - 15) + 10), d = 30 * f * f * (f * (f - 2) + 1);
    float3 gx = 0, gy = 0, gz = 0;
    for (int i = 0; i < 8; i++) {
        const int3 o = int3(i & 1, i >> 1 & 1, i >> 2 & 1);
        const float3 r = f - float3(o), w = float3(o.x != 0 ? s.x : 1 - s.x, o.y != 0 ? s.y : 1 - s.y, o.z != 0 ? s.z : 1 - s.z);
        const float3 e = float3(o.x != 0 ? d.x : -d.x, o.y != 0 ? d.y : -d.y, o.z != 0 ? d.z : -d.z);
        const float3 g0 = airDir(c + o, k * 3), g1 = airDir(c + o, k * 3 + 1), g2 = airDir(c + o, k * 3 + 2);
        const float W = w.x * w.y * w.z;
        const float3 dW = float3(e.x * w.y * w.z, w.x * e.y * w.z, w.x * w.y * e.z);
        gx += g0 * W + dW * dot(g0, r), gy += g1 * W + dW * dot(g1, r), gz += g2 * W + dW * dot(g2, r);
    }
    return float3(gz.y - gy.z, gx.z - gz.x, gy.x - gx.y);
}
/// A smooth random number, -1 to 1.
float airValue(float3 x, uint k) {
    const int3 c = int3(floor(x));
    float3 f = x - floor(x);
    f = f * f * (3 - 2 * f);
    float s = 0;
    for (int i = 0; i < 8; i++) {
        const int3 o = int3(i & 1, i >> 1 & 1, i >> 2 & 1);
        s += (airAt(c + o, k) / 2147483648. - 1) * (o.x != 0 ? f.x : 1 - f.x) * (o.y != 0 ? f.y : 1 - f.y) * (o.z != 0 ? f.z : 1 - f.z);
    }
    return s;
}
