// Where a gas's bricks stand in the picture of the clouds' forms (gas.slang), and how its table names them, in two halves, which hold whole
// numbers up to 2048.
#pragma once
static const uint GAS_SIDE = 8u, GAS_GROUP = 4u;  // cells of a block or a brick, and blocks of a group (gas.h)
static const uint GAS_ACROSS = 45u, GAS_GROUPS = 506u;  // bricks in a row of the picture, and groups' blocks, 8 texels each
static const uint2 GAS_TILE = uint2(90u, 10u);      // a brick's texels
uint2 gasBrick(uint which, uint row) { return uint2(which % GAS_ACROSS, row + which / GAS_ACROSS) * GAS_TILE; }
uint2 gasBlock(uint2 group, uint3 in) { return group * 8u + in.xy + GAS_GROUP * uint2(in.z & 1u, in.z >> 1u); }
float2 gasWord(uint which, uint level, uint row) { return float2(float(which % GAS_ACROSS + 64u * level), float(row + which / GAS_ACROSS)); }
