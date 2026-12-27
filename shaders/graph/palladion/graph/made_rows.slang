// What the kernel round an author's IDataRow is given and how it writes (cpp/render/package's rows.h, whose records these are):
// posed points, the eye, and a column for each number of a row.
module made_rows;
import palladion.shader;

public struct PointsInput {
    public uint64_t positions;  // a packed float3 of the place, the normal's 12 bytes on
    public uint64_t engineOf;   // or 0
    public uint count;
    public uint stride;
    public float toRow[12];
    public float normalToRow[9];
    public uint unused;
};
public struct RowsColumn {
    public uint64_t base;  // or 0: nobody wants it
    public uint stride;
    public float least[4];
    public float greatest[4];
    public uint absent;  // the bits of what a row that is not there holds
};

float3 packed3(uint64_t at) {
    float* f = (float*)at;
    return float3(f[0], f[1], f[2]);
}
public PosedPoint posedPoint(PointsInput* p, int i, bool own) {
    PosedPoint o = {};
    if (p->count == 0u) return o;
    uint at = uint(clamp(i, 0, int(p->count) - 1));
    if (p->engineOf != 0) at = ((uint*)p->engineOf)[at];
    const uint64_t from = p->positions + uint64_t(at) * uint64_t(p->stride);
    o.place = packed3(from);
    o.normal = packed3(from + 12);
    if (own) return o;
    const float4 q = float4(o.place, 1.0);
    const float3 n = o.normal;
    o.place = float3(dot(float4(p->toRow[0], p->toRow[1], p->toRow[2], p->toRow[3]), q), dot(float4(p->toRow[4], p->toRow[5], p->toRow[6], p->toRow[7]), q),
                     dot(float4(p->toRow[8], p->toRow[9], p->toRow[10], p->toRow[11]), q));
    const float3 m = float3(dot(float3(p->normalToRow[0], p->normalToRow[1], p->normalToRow[2]), n), dot(float3(p->normalToRow[3], p->normalToRow[4], p->normalToRow[5]), n),
                            dot(float3(p->normalToRow[6], p->normalToRow[7], p->normalToRow[8]), n));
    const float square = dot(m, m);
    o.normal = square > 0.0 ? m / sqrt(square) : float3(0.0);
    return o;
}

// One output of row `row`. What is no number is held to `least` as anything below it is.
public void writeOutput<let N : int>(RowsColumn* c, uint row, vector<float, N> v) {
    if (c->base == 0) return;
    float* to = (float*)(c->base + uint64_t(row) * uint64_t(c->stride));
    [ForceUnroll] for (int k = 0; k < N; ++k) {
        const float low = c->least[k], high = c->greatest[k];
        const float a = v[k] > low ? v[k] : low;
        to[k] = a < high ? a : high;
    }
}
// What a row that is not there holds, in those of a call before it puts any.
public void clearOutput(RowsColumn* c, uint first, uint run, uint width) {
    if (c->base == 0) return;
    [loop] for (uint r = 0u; r < run; ++r) {
        uint* to = (uint*)(c->base + uint64_t(first + r) * uint64_t(c->stride));
        for (uint k = 0u; k < width; ++k) to[k] = c->absent;
    }
}
