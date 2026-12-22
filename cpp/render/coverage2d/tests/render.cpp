#include "palladion/perf/pdl.h"
#include "palladion/render/coverage2d/oracle.h"
#include "palladion/render/coverage2d/transfer.h"

#include <blake3.h>
#include <bit>
#include <fstream>
#include <sstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace c = palladion::render::coverage2d;
namespace pdl = palladion::perf::pdl;

namespace {

// A comparison of raw PDL inputs, not of the scene adapter's rounded transforms.
// Keep X1 and X2 separate: a tile's record can change without changing one pixel.
struct Digest {
  blake3_hasher state;
  Digest() { blake3_hasher_init(&state); }
  void add(const void* data, size_t bytes) {
    if (bytes) blake3_hasher_update(&state, data, bytes);
  }
  std::string finish() const {
    uint8_t bytes[BLAKE3_OUT_LEN];
    blake3_hasher_finalize(&state, bytes, sizeof bytes);
    std::string hex;
    for (auto byte : bytes) {
      hex += "0123456789abcdef"[byte >> 4];
      hex += "0123456789abcdef"[byte & 15];
    }
    return hex;
  }
};

int verify(const char* manifest, const std::string& directory) {
  static_assert(std::endian::native == std::endian::little);
  std::ifstream file(manifest);
  if (!file) throw std::runtime_error("cannot open checkpoint");
  c::t0::ThreadPool pool(4);
  c::Model model(pool);
  pdl::File pdl_file;
  std::string line, last;
  int verified = 0;
  while (std::getline(file, line)) {
    if (line.empty() || line[0] == '#') continue;
    std::istringstream row(line);
    std::string name, y5, canonical;
    unsigned frame, scale;
    if (!(row >> name >> frame >> scale >> y5 >> canonical)) throw std::runtime_error("bad row: " + line);
    if (last != name) {
      pdl_file = pdl::read(directory + "/" + name);
      last = name;
    }
    c::Output out;
    model.render(pdl::frame(pdl_file, frame, float(scale)), out);
    Digest pixels, records;
    const uint32_t extent[] = {uint32_t(out.width), uint32_t(out.height)};
    pixels.add(extent, sizeof extent);
    pixels.add(out.pixels.data(), out.pixels.size() * sizeof(c::Y5));
    pixels.add(out.entity.data(), out.entity.size() * sizeof(uint32_t));
    for (size_t i = 0; i < out.index.size(); ++i) {
      const auto words = c::canonical(out.view().tile(i));
      const uint64_t count = words.size();
      records.add(&count, sizeof count);
      records.add(words.data(), count * sizeof(uint32_t));
    }
    if (pixels.finish() != y5) throw std::runtime_error("Y5 or entity mismatch: " + line);
    if (records.finish() != canonical) throw std::runtime_error("canonical record mismatch: " + line);
    ++verified;
  }
  if (!file.eof() || verified != 142) throw std::runtime_error("incomplete checkpoint");
  std::cout << verified << " raw PDL cases match Y5, entity and canonical records\n";
  return 0;
}

}  // namespace

// FD15: render FILE FRAME SCALE OUT. Deliberately follows all three
// boundaries: Y5 (including halves), linear picture, output code.
int main(int argc, char** argv) try {
  if (argc == 4 && std::string(argv[1]) == "verify") return verify(argv[2], argv[3]);
  if (argc != 6 || std::string(argv[1]) != "render")
    throw std::invalid_argument("expected render FILE FRAME SCALE OUT or verify MANIFEST PDL_DIRECTORY");
  auto file = pdl::read(argv[2]);
  auto list = pdl::frame(file, std::stoul(argv[3]), std::stof(argv[4]));
  auto bg = pdl::background(file);
  c::t0::ThreadPool pool(4);
  c::Output out;
  c::Model(pool).render(list, out);
  std::array<std::span<const c::Y5>, 1> steps{out.pixels};
  auto bytes = c::encode_rgba8(c::composite(list.width, list.height, steps, {bg[0], bg[1], bg[2]}));
  std::ofstream f(argv[5], std::ios::binary);
  f.exceptions(std::ios::failbit | std::ios::badbit);
  f.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
  f.close();
  return 0;
} catch (const std::exception& e) {
  std::cerr << "pld-n5-oracle: " << e.what() << '\n';
  return 2;
}
