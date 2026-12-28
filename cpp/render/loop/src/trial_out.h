// A trial's switches, never set where a picture is wanted. PLD_TRIAL_OUT names the output pass of a 2D frame in words (RGBA8, NV12
// and the encoder's planes in one):
//   today     as without it
//   no_read   it finds each tile of the overlay, and takes a constant in the place of a stored pixel: what reading takes
//   flat_free a tile of one value costs the writing of a constant alone: the most that laying such tiles once could save
//   count     the cells hold how many tiles of each kind the overlay has, for PLD_TRIAL_CELLS
// PLD_TRIAL_CELLS names a file that gets a line for each picture of a surface: its cells' digest, and by `count` the numbers of
// empty tiles, tiles of one value, tiles of opaque pixels and tiles of others. In no order.
#pragma once
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <string_view>

namespace palladion::render::loop {

enum class TrialOut { Today, NoRead, FlatFree, Count };
inline TrialOut trial_out() {
  static const TrialOut how = [] {
    const char* v = std::getenv("PLD_TRIAL_OUT");
    const std::string s = v ? v : "";
    if (s.empty() || s == "today") return TrialOut::Today;
    if (s == "no_read") return TrialOut::NoRead;
    if (s == "flat_free") return TrialOut::FlatFree;
    if (s == "count") return TrialOut::Count;
    throw std::invalid_argument("PLD_TRIAL_OUT is today, no_read, flat_free or count, not " + s);
  }();
  return how;
}

}  // namespace palladion::render::loop
