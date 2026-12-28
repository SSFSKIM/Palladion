// A moment of something that fills space (smoke, steam, dust, a fire's gas): numbers on a grid of which only the bricks that hold
// something are there. A file that the card reads as it lies, as a block of points is (shape_block.h).
//
// Space is cut into cells of `cell` metres and bricks of 8 x 8 x 8 of them, counted from one point that stays where it is for a
// whole simulation, so a cell is the same place at every moment and two moments are mixed cell by cell. A number belongs to the
// middle of its cell. Level k has cells 2^k times as long, counted from the same point: where what fills the space has become
// smooth, only a coarser level is there. A level that has bricks beneath a finer one's holds the finer one's means in them, and it
// reaches past the finer one, so that a brick finds in it what lies beside its own edge.
//
// What is there at a place: the finest level that has the place's brick counts, mixed of the eight cells round the place; one
// of them that lies in a brick which that level has not is what the next level has at its middle, found the same way; beyond the
// last level, nothing (field_at). A level can also have a brick that holds nothing, of which only its table says so: nothing is
// there, whatever the means of a coarser level's wide cells would make of the stuff beside it.
//
// Little-endian. A head of 512 bytes, then the streams, each from a multiple of 256 bytes on; the file ends with the last, filled
// to a multiple of 4. The bricks of all levels are numbered through, the finest first.
//
//   table    of each level, one after another, a word for each brick of its box `first` to `first + across`, x first, then y: its
//            number, 0xFFFFFFFE where it holds nothing, or 0xFFFFFFFF where there is none. A level's bricks are numbered in its
//            table's order; one that holds nothing has no number and nothing in the other streams, and how what is there goes, the
//            next level says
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
inline constexpr std::uint32_t kFieldBrick = 8, kMostFieldChannels = 4, kMostFieldLevels = 8, kNoBrick = 0xFFFFFFFF, kEmptyBrick = 0xFFFFFFFE;
inline constexpr std::uint64_t kMostFieldTable = std::uint64_t(1) << 26;  // words of all levels: 256 MB of them

struct FieldRange {
  float low, step;
};
struct FieldFlow {
  std::int16_t speed[3];
};
struct FieldLevel {
  std::int32_t first[3];    // the box's first brick
  std::uint32_t across[3];  // bricks
  std::uint32_t table;      // where its words begin in the table
  std::uint32_t bricks;     // that are there
};

struct FieldHead {
  char magic[24];
  std::uint32_t bricks;     // of all levels
  std::uint32_t levels;     // one at least where there are bricks
  std::uint32_t channels;
  float cell;               // metres, of level 0
  float fastest;            // what a flow of 32767 is, metres a second; 0: there is no flow
  std::uint32_t none0;
  float factor[kMostFieldChannels];
  float most[kMostFieldChannels];  // no number of the channel is above it
  std::uint64_t table_at, ranges_at, cells_at, flow_at;  // bytes from the file's start; 0: there is none
  std::uint64_t bytes;                                   // the file's
  FieldLevel level[kMostFieldLevels];
  std::uint32_t none[34];                                // zeros
};
static_assert(sizeof(FieldHead) == 512);

/// The head of a block whose streams all lie inside it where this says; else none, and why. Whether the table names bricks that are
/// there is looked at too, once for each, where `bytes` is the whole file.
std::optional<FieldHead> field_head(std::span<const std::uint8_t> bytes, std::uint64_t file, std::string& why);

/// A cell's numbers, times their factors, and the flow at its piece, for whoever has no card; none where the level has no brick.
struct FieldCell {
  std::array<float, kMostFieldChannels> numbers{};
  std::array<float, 3> speed{};
  bool empty = false;  // its brick holds nothing, and says of no flow
};
std::optional<FieldCell> field_cell(const FieldHead& head, const std::uint8_t* bytes, std::uint32_t level, std::array<std::int32_t, 3> cell);
/// The same at a place, in metres from the point that cells are counted from: what whoever draws it has to come to.
FieldCell field_at(const FieldHead& head, const std::uint8_t* bytes, std::array<double, 3> place);

/// A moment as a processor has it, and its file: bricks in any order, none twice in a level. One in which no channel is above 0 is
/// left out, but that it holds nothing is said where a coarser one is over it.
struct FieldBrick {
  std::array<std::int32_t, 3> at{};
  std::uint32_t level = 0;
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
std::vector<std::uint8_t> field_block(FieldMoment moment);  // throws as field_frame does

/// The head and the table of a block whose other streams somebody else fills in: bricks stand in the order that this puts them in.
/// Those of `empty`, none of which is among them, hold nothing; the table says so of those that a coarser one of the bricks is over.
/// Throws std::runtime_error, before it takes any room for them, where they lie so far apart that no table names them (kMostFieldTable).
struct FieldPlace {
  std::array<std::int32_t, 3> at{};
  std::uint32_t level = 0;
};
struct FieldFrame {
  FieldHead head;                     // but for `fastest` and `most`; `flow_at` as if it flowed
  std::vector<std::uint32_t> table;
  std::vector<std::uint32_t> order;   // of each number, which of the places it is
};
FieldFrame field_frame(std::span<const FieldPlace> bricks, float cell, std::uint32_t channels, bool flows, std::span<const FieldPlace> empty = {});

}  // namespace palladion::ir
