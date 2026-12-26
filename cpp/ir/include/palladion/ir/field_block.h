// A moment of something that fills space (smoke, steam, dust, a fire's gas): numbers on a grid of which only the bricks that hold
// something are there. A file that the card reads as it lies, as a block of points is (shape_block.h).
//
// Space is cut into cells of `cell` metres and bricks of 8 x 8 x 8 of them, counted from one point that stays where it is for a
// whole simulation, so a cell is the same place at every moment and two moments are mixed cell by cell. A number belongs to the
// middle of its cell.
//
// Little-endian. A head of 256 bytes, then the streams, each from a multiple of 256 bytes on; the file ends with the last, filled
// to a multiple of 4.
//
//   table    a word for each brick of the box `first` to `first + across`, x first, then y: its place among the bricks that are
//            there, or 0xFFFFFFFF where there is nothing. Those that are there stand in the table's order
//   ranges   of each brick and channel, one after another, two floats, low and step: a cell's number is low + n * step, and
//            low + 255 * step is not below any of them, so whoever walks through may go by it
//   cells    of each brick and channel 512 bytes n, x first, then y
//   flow     of each brick the speed of the stuff at the middles of its 2 x 2 x 2 pieces of 4 x 4 x 4 cells, x first, then y: three
//            times 16 bits signed, 32767 for `fastest` metres a second
//
// Channel 0 is how much there is, times `factor[0]` the light that it takes away: an optical depth a metre. Channel 1, where there
// is one, is heat, times `factor[1]` in kelvin above the air's. What light a gas sends stands nowhere in here.
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace palladion::ir {

inline constexpr char kFieldMagic[24] = "palladion.field/1";
inline constexpr std::uint32_t kFieldBrick = 8, kMostFieldChannels = 4, kNoBrick = 0xFFFFFFFF;

struct FieldRange {
  float low, step;
};
struct FieldFlow {
  std::int16_t speed[3];
};

struct FieldHead {
  char magic[24];
  std::int32_t first[3];    // the box's first brick
  std::uint32_t across[3];  // bricks
  std::uint32_t bricks;     // that are there
  std::uint32_t channels;
  float cell;               // metres
  float fastest;            // what a flow of 32767 is, metres a second; 0: there is no flow
  float factor[kMostFieldChannels];
  float most[kMostFieldChannels];  // no number of the channel is above it
  std::uint64_t table_at, ranges_at, cells_at, flow_at;  // bytes from the file's start; 0: there is none
  std::uint64_t bytes;                                   // the file's
  std::uint32_t none[30];                                // zeros
};
static_assert(sizeof(FieldHead) == 256);

/// The head of a block whose streams all lie inside it where this says; else none, and why. Whether the table names bricks that are
/// there is looked at too, once for each, where `bytes` is the whole file.
std::optional<FieldHead> field_head(std::span<const std::uint8_t> bytes, std::uint64_t file, std::string& why);

/// A cell's numbers, times their factors, and the flow at its piece, for whoever has no card. Zeros where there is nothing.
struct FieldCell {
  std::array<float, kMostFieldChannels> numbers{};
  std::array<float, 3> speed{};
};
FieldCell field_cell(const FieldHead& head, const std::uint8_t* bytes, std::array<std::int32_t, 3> cell);

/// A moment as a processor has it, and its file: bricks in any order, none twice. One in which no channel is above 0 is left out.
struct FieldBrick {
  std::array<std::int32_t, 3> at{};
  std::vector<float> cells;                     // of each channel 512, x first, then y; not below 0
  std::array<std::array<float, 3>, 8> flow{};   // metres a second
};
struct FieldMoment {
  float cell = 0;
  std::uint32_t channels = 1;
  std::array<float, kMostFieldChannels> factor{1, 1, 1, 1};
  bool flows = false;
  std::vector<FieldBrick> bricks;
};
std::vector<std::uint8_t> field_block(FieldMoment moment);

}  // namespace palladion::ir
