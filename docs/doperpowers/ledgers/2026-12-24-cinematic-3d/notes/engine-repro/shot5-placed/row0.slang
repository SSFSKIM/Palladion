import palladion.shader;
struct Card : ILitAtPlace {      // a card's light is asked at a place and with a normal that its row brings
    struct Params { float3 face; };
    static const uint reads = 0, lamps = 1;
    static LightPlace place(Params p, PlacePoint at) { return { float3(0.0), p.face, 0.02 }; }
    static Answer eval(Params p, MaterialPoint at, Arriving light) { return shown(light.lamps[0].lit.value); }
}
struct Bent : IPaintedSurface {   // the same in `eval` alone: a row's direction, made unit
    struct Params { float3 face; };
    static const uint reads = 0, lamps = 0;
    static Answer eval(Params p, MaterialPoint at, Arriving light) { return shown(0.5 + 0.5 * normalize(p.face)); }
}
