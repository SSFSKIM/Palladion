// The records that say which clusters to make (gpu.h, "Clusters"), written by a kernel, and what goes into their words.
module clusters;

public struct ClusterRecord {
    public uint id, flags, shape, geometry;
    public uint strides;     // of the indices, and of the vertices in the upper half
    public uint others;      // 0
    public uint64_t indices, vertices;
    public uint64_t rest[3];
};
public struct ClusterTemplateRecord {
    public ClusterRecord cluster;
    public uint64_t bounds;
};
public struct ClusterFillRecord {
    public uint id, geometry;
    public uint64_t from, vertices, vertexStride;
};
public struct ClusterListRecord {
    public uint count, stride;
    public uint64_t clusters;
};

// `triangles` of three uint32 indices each at `indices`, which name `points` different ones of those at `vertices`.
public ClusterRecord clusterOf(uint id, uint triangles, uint points, bool opaque, uint64_t indices, uint64_t vertices, uint stride) {
    ClusterRecord r;
    r.id = id, r.flags = 0;
    r.shape = triangles | points << 9 | 4u << 24 | 1u << 28;
    r.geometry = (opaque ? 4u : 2u) << 29;
    r.strides = 4 | stride << 16, r.others = 0;
    r.indices = indices, r.vertices = vertices;
    for (uint k = 0; k < 3; ++k) r.rest[k] = 0;
    return r;
}
