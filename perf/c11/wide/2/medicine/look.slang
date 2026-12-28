import palladion.shader;

static const float3 kSigma = float3(0.62, 2.0, 2.9);  // how fast flesh takes red, green and blue light, a unit of the way
static const float kPi = 3.14159265;

// The daylight that `anatomy.daylight` worked out from the shape: a table with a tile for each slice across (the columns) and
// each moment (the rows), so its shadows are as soft as an opening that wide makes them.
struct Daylight {
    float day, moment, moments;
    float4 xs, zs, ys;  // first place, last place, how many
    float3 middle;      // of the opening
    float2 open;        // its half width and half height

    float tile(Tex2D table, float x, float z, int slice, int moment) {
        const float X = clamp(x, 0.0, xs.z - 1.001), Z = clamp(z, 0.0, zs.z - 1.001);
        const int i = int(X), j = int(Z);
        const int2 corner = int2(slice * int(xs.z) + i, moment * int(zs.z) + j);
        const float a = table.Load(int3(corner, 0)).x, b = table.Load(int3(corner + int2(1, 0), 0)).x;
        const float c = table.Load(int3(corner + int2(0, 1), 0)).x, d = table.Load(int3(corner + int2(1, 1), 0)).x;
        return lerp(lerp(a, b, X - i), lerp(c, d, X - i), Z - j);
    }
    // What falls on a sheet at this place that faces the opening, in lux.
    float at(Tex2D table, float3 place) {
        const float x = (place.x - xs.x) / (xs.y - xs.x) * (xs.z - 1.0), z = (place.z - zs.x) / (zs.y - zs.x) * (zs.z - 1.0);
        const float y = clamp((place.y - ys.x) / (ys.y - ys.x), 0.0, 1.0) * (ys.z - 1.001), m = clamp(moment, 0.0, moments - 1.001);
        const int k = int(y), n = int(m);
        return day * lerp(lerp(tile(table, x, z, k, n), tile(table, x, z, k + 1, n), y - k),
                          lerp(tile(table, x, z, k, n + 1), tile(table, x, z, k + 1, n + 1), y - k), m - n);
    }
    // How a wet film mirrors the opening: `falls` is what `at` gives, `soft` how far the film spreads a ray.
    float mirrored(float3 place, float3 normal, float3 look, float falls, float soft) {
        const float3 ray = reflect(look, normal);
        const float ahead = max(middle.y - place.y, 0.3);
        const float3 hit = place + ray * (ahead / max(ray.y, 0.05));
        const float2 off = (hit.xz - middle.xz) / open;
        const float2 near = middle.xz + off / max(length(off), 1.0) * open;
        const float3 to = float3(near.x, middle.y, near.y) - place;
        const float far2 = max(dot(to, to), 0.1), miss2 = max(2.0 - 2.0 * dot(ray, to / sqrt(far2)), 0.0);
        const float seen = saturate(falls / max(day, 1e-3) * far2 * far2 / (ahead * ahead));  // the share of the opening that shows
        const float wide = kPi * open.x * open.y / far2, lobe = 6.2832 * soft * soft;
        const float edge = pow(1.0 - saturate(dot(normal, -look)), 5.0);
        return (0.026 + 0.974 * edge) * day / (kPi * open.x * open.y) * seen * wide / (wide + lobe) * exp(-miss2 / (2.0 * soft * soft));
    }
};

// Wet, living skin. Light goes into it as well as onto it: `at.value` is the daylight that has soaked through to here, and the
// needle's glow is worked out from where its tip is.
struct Flesh : ISurfaceMaterial {
    struct Params {
        Tex2D skin, relief, pores, furrows, table;
        Sampler around;
        [Color] float3 pale, blood, vessel;
        float3 eye, tip, way, scope;
        float power, trail, fill, soak, bounce, swollen;
        float day, moment, moments;
        float4 xs, zs, ys;
        float3 middle;
        float2 open;
    };
    static const uint reads = kReadsUv | kReadsValue;

    static Material eval(Params p, MaterialPoint at) {
        const float2 uv = at.uv, ux = at.uvX, uy = at.uvY;
        const float3 skin = p.skin.SampleGrad(p.around, uv, ux, uy).rgb;
        const float3 slope = p.relief.SampleGrad(p.around, uv, ux, uy).rgb * 2.0 - 1.0;
        const float2 many = float2(25.0, 16.8);
        const float3 fine = p.pores.SampleGrad(p.around, uv.yx * many.yx * 0.37, ux.yx * many.yx * 0.37, uy.yx * many.yx * 0.37).rgb * 2.0 - 1.0;
        const float3 plain = at.normal;
        // The way the wet film faces: the picture's slopes along the skin's own two ways across the surface.
        const float turnsRound = ux.x * uy.y - ux.y * uy.x, side = turnsRound < 0.0 ? -1.0 : 1.0;
        const float3 across = side * (at.ownX * uy.y - at.ownY * ux.y), up = side * (at.ownY * ux.x - at.ownX * uy.x);
        const float2 tilt = (slope.xy * 0.21 + fine.xy * 0.05) * lerp(0.30, 1.0, saturate(1.8 * dot(plain, normalize(p.eye - at.position))));
        const float3 film = normalize(plain + tilt.x * across / max(length(across), 1e-12) + tilt.y * up / max(length(up), 1e-12));
        const float3 soft = normalize(plain + 0.45 * film);

        const float vessel = saturate(0.85 * skin.g + 0.35 * skin.b);
        float3 colour = lerp(p.pale, p.blood, smoothstep(0.15, 1.05, skin.r));
        colour = lerp(colour, p.vessel, 0.75 * vessel);
        const float furrow = p.furrows.SampleGrad(p.around, uv, ux, uy).r * p.swollen;
        colour *= lerp(float3(1.0), float3(0.42, 0.22, 0.22), furrow);
        const float3 look = normalize(at.position - p.eye);

        // Daylight on it: its shade is rounded off, as flesh does, and redder there.
        Daylight sun = { p.day, p.moment, p.moments, p.xs, p.zs, p.ys, p.middle, p.open };
        const float full = sun.at(p.table, at.position + 0.09 * plain), falls = full / (1.0 + full / 60.0);  // beside the opening the eye takes it in
        const float3 toSun = normalize(p.middle - at.position);
        const float facing = dot(soft, toSun);
        const float3 round = saturate((facing + float3(0.24, 0.10, 0.08)) / float3(1.24, 1.10, 1.08));
        float3 light = colour / kPi * falls * round * float3(0.93, 0.97, 1.0);

        // Daylight that soaked through: red goes farthest.
        const float has = saturate(at.value);
        const float soaked = p.day * exp((has - 1.0) * 13.8155);
        const float faint = saturate((1.0 - has) * 1.6);
        light += p.soak * soaked * float3(1.0, lerp(0.36, 0.09, faint), lerp(0.31, 0.06, faint)) * (1.0 - 0.55 * vessel) * lerp(1.15, 0.75, skin.r) * (1.0 - 0.6 * furrow);

        // The surgeon's own dim light comes from beside the lens.
        const float3 to = p.scope - at.position;
        const float reach = max(dot(to, to), 0.05);
        const float3 toScope = to / sqrt(reach);
        const float turned = 0.3 + 0.7 * saturate(dot(soft, toScope));
        const float fill = p.fill * turned * turned / (1.0 + reach / 14.0);
        light += colour * fill / kPi * float3(1.0, 0.86, 0.80);

        light += colour * colour * p.bounce / kPi;  // what the walls throw to and fro

        // The film of slime over it all.
        const float spread = lerp(0.070, 0.11, smoothstep(0.3, 0.8, skin.r));
        light += (0.17 * sun.mirrored(at.position, film, look, full, spread) + 0.09 * sun.mirrored(at.position, soft, look, full, 0.26)) * float3(0.90, 0.95, 1.0);
        const float3 ray = reflect(look, film), low = p.scope + float3(-0.9, 0.3, -2.3) - at.position;
        const float miss = max(2.0 - 2.0 * dot(ray, toScope), 0.0), missLow = max(2.0 - 2.0 * dot(ray, low / max(length(low), 0.05)), 0.0);
        const float gloss = 1.2 * exp(-miss / 0.016) + 0.16 * exp(-miss / 0.18) + 0.6 * exp(-missLow / 0.012) + 0.08 * exp(-missLow / 0.16);
        light += gloss * (1.0 - smoothstep(2.0, 2.45, at.position.x)) * p.fill / (1.0 + reach / 14.0) * float3(1.0, 0.92, 0.88);
        const float edge = pow(1.0 - saturate(dot(plain, -look)), 4.0);
        light += edge * (0.025 * soaked + 0.05 * fill) * float3(0.95, 0.9, 1.0);

        // The needle's tip shines in the flesh, and the way it came stays warm for a while.
        const float3 off = at.position - p.tip;
        const float far = length(off);
        const float along = clamp(dot(off, -p.way), 0.0, 2.2);
        const float aside = length(off + p.way * along);
        float3 glow = p.power * (exp(-kSigma * far) / (far * far + 0.10) + p.trail * exp(-1.1 * along) * exp(-kSigma * 1.25 * aside) / (aside * aside + 0.25));
        // Its shaft stands before that light, darker the nearer it lies under the skin.
        const float b = dot(look, p.way), c = dot(look, off), d = dot(p.way, off);
        const float bend = max(1.0 - b * b, 1e-4);
        const float on = max((d - b * c) / bend, 0.0), depth = max(b * on - c, 0.0);
        const float wide = length(off + look * depth - p.way * on), width = 0.05 + 0.10 * depth;
        const float shaft = exp(-wide * wide / (width * width)) * exp(-0.5 * depth) * smoothstep(0.10, 0.5, on);
        glow *= (1.0 - 0.8 * shaft) * (1.0 - 0.85 * vessel) * lerp(1.25, 0.6, smoothstep(0.3, 0.8, skin.r));
        light += glow * float3(1.0, 0.42, 0.13);

        return metalRough(float3(0.0), 0.0, 1.0).emitting(max(light, 0.0));
    }
};

// Slime drawn out in threads: clear, bright where the daylight comes through it from behind.
struct Slime : ISurfaceMaterial {
    struct Params {
        Tex2D table;
        float3 eye, scope, tip;
        float fill, power;
        float day, moment, moments;
        float4 xs, zs, ys;
        float3 middle;
        float2 open;
    };
    static const uint reads = kReadsValue;

    static Material eval(Params p, MaterialPoint at) {
        const float3 look = normalize(at.position - p.eye);
        Daylight sun = { p.day, p.moment, p.moments, p.xs, p.zs, p.ys, p.middle, p.open };
        const float falls = sun.at(p.table, at.position);
        const float3 toSun = normalize(p.middle - at.position);
        const float through = pow(saturate(dot(look, toSun)), 6.0), rim = pow(1.0 - saturate(dot(at.normal, -look)), 2.0);
        const float3 to = p.scope - at.position;
        const float reach = max(dot(to, to), 0.05), miss2 = max(2.0 - 2.0 * dot(reflect(look, at.normal), to / sqrt(reach)), 0.0);
        const float3 off = at.position - p.tip;
        const float glint = exp(-miss2 / 0.05);
        const float3 there = falls * (0.25 + 0.6 * through) * float3(0.92, 0.97, 1.0) + 0.30 * p.fill / (1.0 + reach / 14.0) * float3(1.0, 0.9, 0.86)
            + 1.5 * p.power * exp(-0.9 * length(off)) * float3(1.0, 0.70, 0.50);
        const float3 light = there * (0.8 + 2.0 * glint) + sun.mirrored(at.position, at.normal, look, falls, 0.12);
        const float foot = saturate(at.value);  // where it spreads on the skin it thins out to nothing
        return metalRough(float3(0.0), 0.0, 1.0).emitting(max(light, 0.0)).withOpacity(saturate(0.10 + 0.60 * rim + 0.6 * glint) * (1.0 - foot) * (1.0 - foot));
    }
};

// What is near the camera, at the sides of the picture, is out of focus, as an endoscope sees it; the middle is sharp.
struct Lens : IFrameFilter {
    struct Params {
        float2 middle, wide;   // where it is sharp, and how far that reaches
        float soft, dark;      // how far a point spreads at the picture's edge, in the frame's units, and how dark that gets
    };
    static float4 eval(Params p, FramePoint at, FrameIn frame, uint seed) {
        const float away = length((at.position - p.middle) / p.wide);
        const float blur = p.soft * smoothstep(0.75, 2.1, away) / at.step;
        const float4 here = frame.load(int2(0));
        const float dim = 1.0 - p.dark * smoothstep(0.6, 2.6, away);
        if (blur < 0.6) return float4(here.rgb * dim, here.a);
        const float turn = 6.2831853 * random(seed, 3, int3(int2(floor(at.position / at.step)), 0));
        float3 sum = 0.0;
        float all = 0.0;
        for (int k = 0; k < 48; ++k) {
            const float r = blur * sqrt((k + 0.5) / 48.0), a = 2.3999632 * k + 0.6 * turn;
            const float3 c = frame.load(int2(round(r * float2(cos(a), sin(a))))).rgb;
            const float w = 1.0 + 1.5 * saturate(max(c.r, max(c.g, c.b)));  // bright points stay discs
            sum += w * c;
            all += w;
        }
        return float4(sum / all * dim, here.a);
    }
};
