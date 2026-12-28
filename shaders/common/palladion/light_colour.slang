// The primaries that light is worked out in, and the way into them and back: the one place in Slang, as
// cpp/ir/include/palladion/ir/light_colour.h is in C++. What a scene states, and what is shown as written, is linear sRGB; all
// light is linear Rec. 2020, which has the same white. A colour that is stated passes toLight once, whole (after all that is
// multiplied or mixed into it as a colour), where it enters light. Every value that holds light holds it turned.
//
// Written by what a colour's channels differ in, so that a grey is the same bits on both sides.
// Include as "palladion/light_colour.slang". A guard and not #pragma once: a kernel may meet it under two paths.
#ifndef PALLADION_LIGHT_COLOUR
#define PALLADION_LIGHT_COLOUR

[ForceInline]
float3 toLight(float3 c) {
    return c + float3(0.32928304, 0.069097289, 0.016391439) * (c.grr - c) + float3(0.043313066, 0.011362316, 0.088013308) * (c.bbg - c);
}
// Light as linear sRGB. A saturated light has a channel below 0 there.
[ForceInline]
float3 fromLight(float3 c) {
    return c - float3(0.58764114, 0.12455047, 0.018150763) * (c.grr - c) - float3(0.072849863, 0.0083494226, 0.1005789) * (c.bbg - c);
}
// How bright light is.
[ForceInline]
float lightLuminance(float3 light) { return dot(light, float3(0.2627, 0.6780, 0.0593)); }
#endif
