// Two surfaces in one plane: the glass that stands on a table, the pane that lies on a sheet. Which of them is in front follows
// from the order of their draws, and not from how either's depth came out at a sample. The raster knows a corner's place to
// one part in 256 of a pixel, so what it stores of either is that much of a pixel's slope beside the plane, and a few of the last places.
#pragma once

[ForceInline] float planeRoom(float depth, float2 slope) { return depth * 0x1p-21 + (abs(slope.x) + abs(slope.y)) * 0x1p-7; }
[ForceInline] bool onePlane(float a, float b, float2 slope) { return abs(a - b) <= planeRoom(b, slope); }
