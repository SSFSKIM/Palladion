// Kept pictures of layers, as pld-n5-layers writes them for pld-n5-layers-gpu to read: one frame's. A picture is tiles of
// 16 x 16 cells, a word each: what it is (kEmpty ..), 8 if it is opaque, and 16 x the first of its cells. A full tile
// has kBorder more cells on each side; one that is straight between every h-th has the cells 0, h, .. 16 both ways.
#pragma once
#include <array>
#include <cstdint>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace palladion::render::coverage2d::layers_file {
enum : uint32_t { kEmpty, kOne, kEighth, kFourth, kSecond, kFull };
constexpr int kTile = 16, kBorder = 3;
struct LayerRow {
  float at[2];  // cells: a pixel's middle x r + at, from the first tile's corner
  float r;
  uint32_t across, down, tiles, unused[2];
};
static_assert(sizeof(LayerRow) == 32);
struct LayersFile {
  uint32_t width = 0, height = 0;
  std::vector<LayerRow> rows;  // back to front
  std::vector<uint32_t> words;
  std::vector<std::array<uint16_t, 4>> cells;
  std::vector<std::array<uint16_t, 4>> expected;  // the frame, by the CPU, from whole pictures

  void write(const std::string& name) const {
    std::ofstream o(name, std::ios::binary);
    const uint32_t head[] = {width, height, uint32_t(rows.size()), uint32_t(words.size()), uint32_t(cells.size())};
    o.write(reinterpret_cast<const char*>(head), sizeof head);
    const auto put = [&](const auto& v) { o.write(reinterpret_cast<const char*>(v.data()), std::streamsize(v.size() * sizeof v[0])); };
    put(rows), put(words), put(cells), put(expected);
    if (!o) throw std::runtime_error("cannot write " + name);
  }
  static LayersFile read(const std::string& name) {
    std::ifstream i(name, std::ios::binary);
    uint32_t head[5];
    i.read(reinterpret_cast<char*>(head), sizeof head);
    LayersFile f;
    if (i) {
      const auto get = [&](auto& v, size_t n) { v.resize(n), i.read(reinterpret_cast<char*>(v.data()), std::streamsize(n * sizeof v[0])); };
      f.width = head[0], f.height = head[1];
      get(f.rows, head[2]), get(f.words, head[3]), get(f.cells, head[4]), get(f.expected, size_t(head[0]) * head[1]);
    }
    if (!i) throw std::runtime_error("cannot read " + name);
    return f;
  }
};
}  // namespace palladion::render::coverage2d::layers_file
