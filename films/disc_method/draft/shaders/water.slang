import palladion.shader;

// What the pot holds, cut into plates: deep in the middle, light gathered at the rim and on the side away from the lamp,
// as in a thick piece of coloured glass. It is opaque, so that what stands in front always reads as in front.
struct Water : ISurfaceMaterial {
    struct Params {
        [Color] float3 deep, body, edge;
        float3 toLamp;
        [Range(0, 4)] float glow;      // the light it gathers
        [Range(1, 4000)] float stretches;
        float first, whole;
        [Range(0, 1)] float stripe;    // how much paler every other plate is
        [Range(0, 1)] float dim;       // 1 as it is, 0 nearly dark
    };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        // uv.y runs along the profile of the whole stack: near face, rim, far face, seam; four stretches a plate.
        // A whole body (`whole` stretches of its wall between two faces) has none of the rims.
        const float s = at.uv.y * p.stretches, part = p.whole > 0.5 ? (s < 1.0 ? s : s > p.whole + 1.0 ? s - p.whole + 1.0 : 1.5)
                                                                    : s - 4.0 * floor((s + 1e-4) / 4.0);
        const float cap = (part < 1.0 || (part > 2.0 && part < 3.0)) ? 1.0 : 0.0;  // the fourth: a ring's inner wall
        const float r = saturate(part < 1.0 ? part : part > 2.0 ? 3.0 - part : 1.0);
        const float tall = saturate(part - 1.0);
        // The engine shades the corners of a folded profile round; these are sharp. A face has its triangle's direction,
        // a rim the one it has without the part along the axis.
        const float xx = dot(at.ownX, at.ownX), xy = dot(at.ownX, at.ownY), yy = dot(at.ownY, at.ownY);
        const float det = max(xx * yy - xy * xy, 1e-20);
        const float3 round = float3(-at.own.y, at.own.x, 0.0) / max(length(at.own.xy), 1e-6);
        const float ax = at.ownX.z, ay = at.ownY.z, tx = dot(at.ownX, round), ty = dot(at.ownY, round);
        const float3 axis = ((yy * ax - xy * ay) * at.positionX + (xx * ay - xy * ax) * at.positionY) / det;
        const float3 along = ((yy * tx - xy * ty) * at.positionX + (xx * ty - xy * tx) * at.positionY) / det;
        float3 out3 = cross(along, axis);
        const float long3 = length(out3);
        out3 = long3 > 1e-6 ? out3 / long3 : at.flatNormal;
        out3 = dot(out3, at.toEye) < 0.0 ? -out3 : out3;
        const float3 sharp = cap > 0.5 ? at.flatNormal : p.whole > 0.5 ? at.normal : out3;
        const float facing = saturate(dot(sharp, at.toEye));
        const float fresnel = pow(1.0 - facing, 3.0);
        const float away = saturate(dot(sharp, -normalize(p.toLamp)) * 0.7 + 0.35);
        const float rim = smoothstep(0.80, 1.0, r) * cap;
        const float side = (1.0 - cap);
        const float odd = fmod(floor((s + 1e-4) / 4.0) + p.first, 2.0) * p.stripe;
        float3 colour = lerp(lerp(p.body, lerp(p.body, float3(1.0), 0.5), odd), p.deep, cap * (0.55 - 0.45 * r) + side * 0.25);
        const float3 light = p.edge * p.glow * (0.03 * cap + 0.30 * rim * rim + side * (0.03 + 0.40 * away * away + 0.30 * pow(abs(2.0 * tall - 1.0), 6.0)) + 0.35 * fresnel);
        return metalRough(colour * (0.25 + 0.75 * p.dim), 0.0, lerp(0.26, 0.24, cap)).withNormal(sharp).emitting(light * p.dim);
    }
};
