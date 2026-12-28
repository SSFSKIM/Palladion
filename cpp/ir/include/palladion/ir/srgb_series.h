// sRGB's curves as short series, for loops over whole pictures in as many lanes as a processor has: least greatest errors,
// in floats and in Horner's order.
#pragma once

namespace palladion::ir {

/// The light of an encoded v from 0.04045 on, of v (below it is v / 12.92). Off by 0.004 of a byte.
inline constexpr float kSrgbLinear[] = {0.000871613156f, 0.0345012471f, 0.49812451f, 0.771893024f, -0.541176796f, 0.323434711f, -0.087679714f};
/// A light v encoded, from 0.0031308 on (below it is 12.92 v), of v^(1/4). Off by 0.009 of a byte; at 1 it is a little over 1.
inline constexpr float kSrgbEncoded[] = {-0.0646115318f, 0.196135819f, 1.12268174f, -0.335501581f, 0.0813299716f};

}  // namespace palladion::ir
