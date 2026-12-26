import palladion.shader;

// What a picture of the thing from this very camera says of its surface, laid on the mesh from there: the test of a cause, by hand.
MaterialPoint seenFrom(MaterialPoint at, float3 eye, float3 right, float3 up, float3 ahead, float wide) {
    MaterialPoint q = at;
    const float3 d = at.position - eye;
    const float z = dot(d, ahead);
    const float2 s = float2(dot(d, right), dot(d, up)) / (z * wide);
    const float2 k = float2(1.0, 16.0 / 9.0);
    q.uv = 0.5 + s * k;
    q.uvX = (float2(dot(at.positionX, right), dot(at.positionX, up)) / (z * wide)) * k;
    q.uvY = (float2(dot(at.positionY, right), dot(at.positionY, up)) / (z * wide)) * k;
    return q;
}
float3 bent(float3 n, float3 right, float3 up, float3 ahead, float3 own, float much) {
    const float3 w = n.x * right - n.y * up + n.z * ahead;
    return normalize(lerp(own, w, much));
}

struct Seen : ISurfaceMaterial {
    struct Params {
        [Color] Tex2D colour; Tex2D normal; Sampler s;
        float3 eye, right, up, ahead; float wide, relief, rough;
    };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) {
        const MaterialPoint q = seenFrom(at, p.eye, p.right, p.up, p.ahead, p.wide);
        const float3 n = q.sample(p.normal, p.s).xyz * 2.0 - 1.0;
        return metalRough(q.sample(p.colour, p.s).xyz, 0.0, p.rough).withNormal(bent(n, p.right, p.up, p.ahead, at.normal, p.relief));
    }
};

// The same with light that goes in: by colour, the further it goes the further round a lamp's light reaches and the less a
// shadow's edge and a small pit show. A stand-in for C5's light inside things, for the eye to judge by.
struct SeenInside : IPaintedSurface {
    struct Params {
        [Color] Tex2D colour; Tex2D normal; Sampler s;
        float3 eye, right, up, ahead; float wide, relief, rough, shine; float3 far;
    };
    static const uint reads = 0u;
    static const uint lamps = 2;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const MaterialPoint q = seenFrom(at, p.eye, p.right, p.up, p.ahead, p.wide);
        const float3 n = bent(q.sample(p.normal, p.s).xyz * 2.0 - 1.0, p.right, p.up, p.ahead, at.normal, p.relief);
        const float3 c = q.sample(p.colour, p.s).xyz;
        float3 sum = light.around + light.rest;
        float3 glint = 0.0;
        [ForceUnroll] for (int k = 0; k < 2; ++k) {
            const ArrivingLamp l = light.lamps[k];
            const float open = l.arrives.value;
            const float wideCos = dot(at.normal, l.toLamp), fineCos = dot(n, l.toLamp);
            const float3 cosine = lerp(float3(fineCos), float3(wideCos), p.far);  // what goes far doesn't see the small relief
            const float3 round = saturate((cosine + p.far) / (1.0 + p.far));
            sum += l.light * round * lerp(float3(open), float3(1.0), 0.5 * p.far * saturate(0.5 + wideCos));
            const float3 h = normalize(l.toLamp + at.toEye);
            const float a = max(p.rough * p.rough, 0.02), nh = saturate(dot(n, h)), dd = nh * nh * (a * a - 1.0) + 1.0;
            const float d = a * a / (3.14159 * dd * dd), f = 0.04 + 0.96 * pow(1.0 - saturate(dot(h, at.toEye)), 5.0);
            glint += p.shine * l.light * open * saturate(fineCos) * d * f * 0.25 / max(saturate(dot(n, at.toEye)) * 0.6 + 0.4, 0.1) * 3.14159;
        }
        return asLight(c * sum + glint);
    }
};

// A hair of a coat: lit half by its own round and half by the skin it stands on, so that the coat has the body's light and shade; a
// little darker at its root, where others stand before it.
struct Hair : ISurfaceMaterial {
    struct Params { float3 colour, tip, skin; float rough, own; };  // colours linear
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) {
        const float t = saturate(at.own.z);
        const float3 c = lerp(p.colour * lerp(0.45, 1.0, smoothstep(0.0, 0.55, t)), p.tip, smoothstep(0.6, 1.0, t));
        return metalRough(c, 0.0, p.rough).withNormal(normalize(lerp(p.skin, at.normal, p.own)));
    }
};
struct Ball : ISurfaceMaterial {
    struct Params { [Color] float3 colour; float rough; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) { return metalRough(p.colour, 0.0, p.rough); }
};
