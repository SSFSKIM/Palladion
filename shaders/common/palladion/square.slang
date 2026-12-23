#pragma once
// A thread's pixel in a group of 16x16: 8x8 after 8x8, so that the 32 threads that an L4 runs together have 8x4 pixels,
// which read the same memory more than 16x2 do.
uint2 inSquare(uint lane) { return uint2(lane & 7u, lane >> 3 & 7u) + 8u * uint2(lane >> 6 & 1u, lane >> 7); }
