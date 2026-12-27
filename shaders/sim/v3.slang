// Three numbers as they lie in memory, for all kernels of the simulations.
#pragma once
struct V3 { float x, y, z; };  // twelve bytes on every backend, where a float3 has 12 or 16
float3 of(V3 v) { return float3(v.x, v.y, v.z); }
V3 to(float3 v) { V3 o; o.x = v.x, o.y = v.y, o.z = v.z; return o; }
