import palladion.shader;
float grain(float2 p) { return frac(sin(dot(p, float2(127.1, 311.7))) * 43758.5453); }
float soft(float2 p) {
    const float2 i = floor(p), f = p - i, u = f * f * (3.0 - 2.0 * f);
    return lerp(lerp(grain(i), grain(i + float2(1, 0)), u.x), lerp(grain(i + float2(0, 1)), grain(i + 1.0), u.x), u.y);
}
struct Bricks : ISurfaceMaterial {
    struct Params { [Color] float3 brick, mortar; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float2 where = float2(at.position.x, at.position.z), q = where * float2(4.0, 8.0);
        const float row = floor(q.y), x = q.x + .5 * fmod(row, 2.0);
        const float2 inside = float2(frac(x), frac(q.y));
        const float joint = min(min(inside.x, 1.0 - inside.x) * 2.0, min(inside.y, 1.0 - inside.y));
        const float tone = .75 + .5 * grain(float2(floor(x), row)), fine = soft(where * 160.0);
        return metalRough(lerp(p.mortar, p.brick * tone, smoothstep(.03, .06, joint)) * (.7 + .6 * fine), 0.0, .85);
    }
};
