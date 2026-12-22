// The shipped cut rule (media/chunks.h) over keys and beats read from stdin, for chunk_edits.py. No device, no package.
// In: "rate_num rate_den frames boundaries", then that many hex frame keys, then the boundaries. Out: "first count" lines.
#include <iostream>
#include <stdexcept>
#include <string>

#include "palladion/media/chunks.h"

int main() try {
  using namespace palladion;
  media::Rate rate;
  std::size_t frames = 0, beats = 0;
  if (!(std::cin >> rate.num >> rate.den >> frames >> beats) || !rate.num || !rate.den || !frames)
    throw std::runtime_error("expected rate, frames and boundaries");
  std::vector<ir::Hash> keys;
  for (std::string hex; keys.size() < frames;) {
    if (!(std::cin >> hex)) throw std::runtime_error("missing a frame key");
    keys.push_back(ir::Hash::from_hex(hex).value());
  }
  std::vector<std::int64_t> at(beats);
  for (auto& b : at)
    if (!(std::cin >> b)) throw std::runtime_error("missing a boundary");
  for (const auto& c : media::chunkRanges(keys, at, media::CutRule::at(rate))) std::cout << c.first << ' ' << c.count << '\n';
  return 0;
} catch (const std::exception& e) {
  std::cerr << "chunk-ranges: " << e.what() << '\n';
  return 1;
}
