#pragma once
#include <array>
#include <cmath>
#include <stdexcept>

// Single simple straight edge only. Emulate the CPU 2D record, NOT
// the 3D samples. Area is quantized before paint; b uses exact point
// membership. Never use this alpha to normalize a geometric integral.
namespace room::ink {
inline std::array<float,4> packedColour(std::array<float,4> premul,double area) {
    if (!(0<=area && area<=1)) throw std::invalid_argument("screen coverage");
    const float coverage=float(std::lround(area*255))*(1.f/255.f);
    for(auto& v:premul)v=float(_Float16(v*coverage));
    return premul;
}
} // namespace room::ink
