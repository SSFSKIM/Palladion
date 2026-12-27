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
// Where each of the 64 lies in the time of a step in which a drawing's border moves (moving.h): the rank of its time among
// them, 0 to 63. Annealed so that all of them, and those of each half, quarter and eighth of the step by themselves, part
// evenly along a border of any slant that moves at up to 16 px a step: rms .015, .026, .043 and .073 of a pixel.
static const int kPointRank[64] = {
  0, 5, 34, 58, 24, 20, 39, 8, 55, 50, 40, 12, 49, 29, 17, 59,
  30, 45, 27, 47, 11, 62, 42, 1, 35, 23, 4, 18, 52, 36, 15, 56,
  53, 22, 61, 33, 13, 28, 9, 41, 7, 6, 48, 26, 60, 43, 19, 46,
  21, 32, 2, 54, 31, 3, 37, 38, 57, 16, 44, 63, 14, 10, 25, 51
};
