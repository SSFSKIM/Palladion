import palladion.space;
import palladion.shader;
// The shaders of first.py's `looks`, as docs/authoring.md writes them: one of each kind that a thing in the space may wear or be.

struct Marble : ISurfaceMaterial {
    struct Params {
        [Range(0.05, 5)] float grain;
        [Color] float3 stone, vein;
    };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float bend = sin(3.0 * at.own.y + 2.0 * at.own.z);
        const float line = 0.5 + 0.5 * sin(6.28 * (at.own.x + 0.3 * bend) / p.grain);
        const float seen = resolved(p.grain, max(length(at.ownX), length(at.ownY)));
        return metalRough(lerp(p.stone, p.vein, lerp(0.2, pow(line, 6.0), seen)), 0.0, 0.25);
    }
};

// Hard edges, half of it gold: what a pixel is asked for again.
struct Board : ISurfaceMaterial {
    struct Params { [Color] float3 paint; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const bool gold = (frac(at.own.x * 4.0) < 0.5) != (frac(at.own.y * 4.0) < 0.5);
        return gold ? metalRough(float3(0.9, 0.6, 0.2), 1.0, 0.3) : metalRough(p.paint, 0.0, 0.6);
    }
};

// A paint of three tones in marks, each with one light at its middle.
struct Marks : ILitAtPlace {
    struct Params { float size; [Color] float3 light, shade, deep; };
    static const uint reads = 0;
    static const uint lamps = 1;
    static LightPlace place(Params p, PlacePoint at) {
        const float3 middle = (floor(at.own / p.size) + 0.5) * p.size;
        return { normalize(middle), normalize(middle), 0.05 };
    }
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const float lit = light.lamps[0].lit.value;
        return shown(lit > 0.55 ? p.light : lit > 0.2 ? p.shade : p.deep);
    }
};

struct Rings : IMatter {
    struct Params { [Color] float3 early, late; [Range(0.001, 1)] float year; };
    static Matter at(Params p, InsidePoint at, uint seed) {
        const float far = length(at.place.xy) / p.year + noise(seed, 3.0 * at.place, 3.0 * at.width, 3);
        return Matter(lerp(p.early, p.late, smoothstep(0.3, 1.0, rising(far, at.width / p.year))));
    }
};

struct Nebula : IAlongRay {
    struct Params { [Color] float3 glow, edge; float density, drift; };
    static Along eval(Params p, Ray ray, uint seed) {
        March m = march(ray.inBall(0.0, 1.0), 48);
        for (int i = 0; i < 48 && m.goes; ++i) {
            const float3 at = 3.0 * m.place + float3(0.0, 0.0, p.drift);
            const float cloud = max(noise(seed, at, 3.0 * m.width, 5) - 0.25 - 0.7 * dot(m.place, m.place), 0.0);
            const float heart = exp(-12.0 * dot(m.place, m.place));
            m.add(p.density * cloud * (p.edge + 6.0 * heart * p.glow), p.density * cloud);
        }
        return m.along;
    }
};
