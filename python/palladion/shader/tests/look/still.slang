import palladion.shader;

struct Still : IMatter {  // seconds are of no account here
    struct Params { float tone; };
    static Matter at(Params p, InsidePoint at, uint seed) { return Matter(p.tone); }
};
