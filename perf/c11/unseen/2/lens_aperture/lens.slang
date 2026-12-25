import palladion.shader;

// Precision lathe-turned anodized black aluminum for the lens barrel & rings.
// Ultra-fine circumferential turning grooves along at.own.x (optical axis), anti-aliased with resolved().
struct AnodizedMetal : ISurfaceMaterial {
    struct Params {
        [Color] float3 albedo;
        [Range(0.0, 1.0)] float metal;
        [Range(0.04, 0.95)] float rough;
        [Range(0.002, 0.2)] float pitch;
    };
    static const uint reads = 0;

    static Material eval(Params p, MaterialPoint at) {
        const float px = max(length(at.ownX), length(at.ownY));
        const float fine = resolved(p.pitch, px);
        const float groove = 0.5 + 0.5 * sin(6.2831853 * at.own.x / p.pitch);
        const float band = 0.5 + 0.5 * sin(6.2831853 * at.own.x / (p.pitch * 7.0));
        const float micro = lerp(0.5, groove * 0.7 + band * 0.3, fine);
        const float3 col = p.albedo * (0.94 + 0.12 * micro);
        const float r = clamp(p.rough + (0.5 - micro) * 0.08 * fine, 0.06, 0.95);
        return metalRough(col, p.metal, r);
    }
};

// Machined brushed optical brass for the internal cam ring, helicoid, and bayonet mount.
struct BrushedBrass : ISurfaceMaterial {
    struct Params {
        [Color] float3 albedo;
        [Range(0.04, 0.9)] float rough;
        [Range(0.004, 0.2)] float pitch;
    };
    static const uint reads = 0;

    static Material eval(Params p, MaterialPoint at) {
        const float px = max(length(at.ownX), length(at.ownY));
        const float rad = length(at.own.yz);
        const float fine = resolved(p.pitch, px);
        const float rings = 0.5 + 0.5 * sin(6.2831853 * rad / p.pitch);
        const float axial = 0.5 + 0.5 * sin(6.2831853 * at.own.x / (p.pitch * 1.6));
        const float sheen = lerp(0.5, 0.65 * rings + 0.35 * axial, fine);
        const float3 col = p.albedo * (0.92 + 0.16 * sheen);
        const float r = clamp(p.rough + (0.5 - sheen) * 0.09 * fine, 0.08, 0.85);
        return metalRough(col, 0.93, r);
    }
};

// Full-frame CMOS silicon sensor die with subtle iridescent micro-lens / photodiode grid.
struct SensorSilicon : ISurfaceMaterial {
    struct Params {
        [Color] float3 deep;
        [Color] float3 tintA;
        [Color] float3 tintB;
        [Range(0.005, 0.2)] float cell;
    };
    static const uint reads = 0;

    static Material eval(Params p, MaterialPoint at) {
        const float px = max(length(at.ownX), length(at.ownY));
        const float seen = resolved(p.cell, px);
        const float gx = abs(sin(3.14159265 * at.own.y / p.cell));
        const float gz = abs(sin(3.14159265 * at.own.z / p.cell));
        const float grid = lerp(0.82, smoothstep(0.08, 0.32, gx) * smoothstep(0.08, 0.32, gz), seen);
        const float diag = 0.5 + 0.5 * sin(2.6 * at.own.y + 3.4 * at.own.z);
        const float3 irid = lerp(p.tintA, p.tintB, diag);
        const float3 col = lerp(p.deep, irid, 0.48) * (0.82 + 0.30 * grid);
        const float r = clamp(0.12 + 0.08 * (1.0 - grid), 0.08, 0.42);
        return metalRough(col, 0.68, r);
    }
};
