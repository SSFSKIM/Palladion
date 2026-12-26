#pragma once
struct Wear { uint first, count, words, own; };  // of a draw's look: its Fields; the words of its Params; whether its copies have colours of their own
struct Field { uint word, how; float low, high; };  // of a number of the row: which word of the Params, and what the field makes of it
static const uint kType = 3u, kHeld = 4u, kColour = 8u;  // of `how`: float, int, uint, bool; held to low and high; sRGB-encoded
float decoded(float c) {
    const float a = abs(c);
    return (c < 0.0 ? -1.0 : 1.0) * (a <= 0.04045 ? a / 12.92 : pow((a + 0.055) / 1.055, 2.4));
}
// As cpp/scene's shaders.cpp and cpp/eval's field_bits make a number of the scene one of a field's.
uint bitsOf(Field f, float v) {
    if ((f.how & kHeld) != 0u) v = clamp(v, f.low, f.high);
    switch (f.how & kType) {
    case 1u: return asuint(int(clamp(rint(v), -2147483648.0, 2147483520.0)));
    case 2u: return uint(clamp(rint(v), 0.0, 4294967040.0));
    case 3u: return v != 0.0 ? 1u : 0u;
    default: return v == 0.0 ? 0u : asuint((f.how & kColour) != 0u ? decoded(v) : v);
    }
}

