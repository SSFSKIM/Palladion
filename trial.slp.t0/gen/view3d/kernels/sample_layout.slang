// tier0::standard_pattern() in 1/128 px, as constants for Slang and C++:
// sample k is in row k. fine_pattern() (fine.h) throws if it is any other.
#pragma once
static const int kG2SampleX[64] = {
  11, 109, 61, 125, 85, 41, 31, 67, 48, 79, 99, 21, 9, 117, 91, 33,
  45, 63, 1, 101, 119, 73, 27, 87, 112, 55, 43, 23, 107, 71, 83, 13,
  47, 123, 103, 5, 29, 89, 69, 53, 16, 105, 75, 35, 57, 127, 93, 3,
  15, 77, 37, 115, 51, 95, 25, 111, 80, 59, 65, 7, 121, 19, 97, 39
};
static const int kG2SampleY[64] = {
  1, 3, 5, 7, 9, 11, 13, 15, 16, 19, 21, 23, 25, 27, 29, 31,
  33, 35, 37, 39, 41, 43, 45, 47, 48, 51, 53, 55, 57, 59, 61, 63,
  65, 67, 69, 71, 73, 75, 77, 79, 80, 83, 85, 87, 89, 91, 93, 95,
  97, 99, 101, 103, 105, 107, 109, 111, 112, 115, 117, 119, 121, 123, 125, 127
};
static const uint2 kPlaceQuarter0 = uint2(0x8e479965u, 0x0u);
static const uint2 kPlaceQuarter1 = uint2(0x71b8669au, 0x0u);
static const uint2 kPlaceQuarter2 = uint2(0x0u, 0xaa559999u);
static const uint2 kPlaceQuarter3 = uint2(0x0u, 0x55aa6666u);
static const uint2 kPlaceX[7] = {uint2(0xfefffeffu, 0xfefffeffu), uint2(0x7ed246c1u, 0xaab9ac07u), uint2(0xaa9b2a5eu, 0x88a760ddu), uint2(0x9463526fu, 0x12e37633u), uint2(0x4bd2695cu, 0x337871b2u), uint2(0x171ba52eu, 0xd29c3a87u), uint2(0x71b8669au, 0x55aa6666u)};  // whose position there has bit b
static const uint2 kPlaceY[7] = {uint2(0xfefffeffu, 0xfefffeffu), uint2(0xaaaaaaaau, 0xaaaaaaaau), uint2(0xccccccccu, 0xccccccccu), uint2(0xf0f0f0f0u, 0xf0f0f0f0u), uint2(0xff00ff00u, 0xff00ff00u), uint2(0xffff0000u, 0xffff0000u), uint2(0x0u, 0xffffffffu)};  // whose position there has bit b
static const uint kPlaceAt[64] = {0u, 6u, 5u, 2u, 7u, 4u, 1u, 3u, 12u, 11u, 15u, 8u, 9u, 14u, 10u, 13u, 18u, 22u, 16u, 17u, 21u, 23u, 19u, 20u, 31u, 27u, 26u, 25u, 29u, 30u, 28u, 24u, 35u, 36u, 32u, 39u, 38u, 37u, 34u, 33u, 47u, 40u, 43u, 44u, 42u, 46u, 41u, 45u, 48u, 54u, 50u, 52u, 49u, 53u, 55u, 51u, 59u, 61u, 63u, 57u, 58u, 56u, 62u, 60u};  // the place in each of a pixel's 64 squares, row after row
