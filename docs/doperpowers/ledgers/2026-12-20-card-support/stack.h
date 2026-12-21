#pragma once
// One affine pixel centred on the origin. Opaque black block over
// black background, red (draw 1) and green (draw 2) display ink.
// The block is draw 3. Larger z then larger draw ID wins, closed
// slab [0,1]. No lighting, colour transform, shader precision or MSAA
// position quantization in the continuous target.
namespace stack {
struct Plane {
    P slope{};
    double z=0;
    double at(P q)const{return z+dot(slope,q);}
};
struct Ink {
    Matrix map;           // screen displacement -> local displacement
    P centre, radius;     // screen centre, local half extents
    Plane depth;
    double opacity;
};
struct Scene {
    std::array<Ink,2> ink;
    Plane block;          // opaque if dot(normal,q)<=limit, 0<=block.at(q)<=1
    P normal;
    double limit;
};
struct Colour {double red=0,green=0;};
} // namespace stack
