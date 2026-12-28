// The exact pictures that layers on planes are judged by, kept in planes_exact/ beside this file: drawing them takes a processor
// half an hour. Each says of which scene it is, by a hash of what the scene's package holds, and serves no other. With
//
//     PLD_PLANES_DRAW=1 pld_world2d_planes_gpu_test [--gtest_filter=...]
//
// the test draws those that are missing or of another scene, into the tree it was built from, and needs no GPU for it;
// PLD_PLANES_DRAW=all draws every one. Commit them with the scene.
#pragma once
#include <zstd.h>

#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>

#include "palladion/ir/hash.h"
#include "palladion/ir/reflect.h"
#include "planes_scenes.h"

namespace palladion::render::world2d::test {

/// To be raised when the exact renderers (Filmed::by_rays, Filmed::exact) come to mean another picture by the same scene.
constexpr int kExactMeaning = 1;

/// What the scene's package says, where the schema's version and fields that it doesn't use don't count, and of a number the
/// first twelve digits do: a machine's sine may differ in the last.
inline std::string said(const schema::ScenePackage& package) {
  const std::string all = ir::dump_json(ir::object_of<schema::ScenePackage>(), reinterpret_cast<const flatbuffers::Table&>(package));
  std::string out;
  for (std::size_t at = 0; at < all.size();) {
    const bool wide = all.compare(at, 5, "\"f64:") == 0;
    if ((wide && at + 22 <= all.size()) || (all.compare(at, 5, "\"f32:") == 0 && at + 14 <= all.size())) {
      const std::size_t digits = wide ? 16 : 8;
      const std::uint64_t bits = std::stoull(all.substr(at + 5, digits), nullptr, 16);
      char number[40];
      const double v = wide ? std::bit_cast<double>(bits) : double(std::bit_cast<float>(std::uint32_t(bits)));
      std::snprintf(number, sizeof number, wide ? "%.12g" : "%.7g", v == 0 ? 0 : v);
      out += number, at += 6 + digits;
    } else if (all.compare(at, 17, "\"schema_version\":") == 0) {
      at = all.find_first_of(",}", at + 17);
    } else {
      out += all[at++];
    }
  }
  return out;
}

class ExactPictures {
 public:
  /// The picture `name` of the scene `scene`, as `how` was asked to draw it. When drawing: draws it with `make` if there is none
  /// or `every`. Otherwise none, and `why`, where there is none of that scene.
  template <class Make>
  static std::optional<Picture> of(const std::string& name, const std::string& scene, const std::string& how, int width, int height, std::string& why, Make&& make) {
    const std::string all = std::to_string(kExactMeaning) + "\n" + how + "\n" + std::to_string(width) + "x" + std::to_string(height) + "\n" + scene;
    const ir::Hash key = ir::blake3({reinterpret_cast<const std::uint8_t*>(all.data()), all.size()});
    const std::string path = path_of(name);
    if (!every())
      if (auto p = read(path, key, width, height, why)) return p;
    if (!drawing()) {
      why = "\"" + name + "\" has " + why + " (" + path + "). If the scene is meant to be this one, draw it: PLD_PLANES_DRAW=1, then the same test, on any machine";
      return std::nullopt;
    }
    write(path, key, make(), width, height);
    std::printf("drawn: %s\n", path.c_str()), std::fflush(stdout);
    return read(path, key, width, height, why);
  }
  static bool drawing() { return std::getenv("PLD_PLANES_DRAW") != nullptr; }

 private:
  static constexpr char kMagic[9] = "PLDEXACT";
  static constexpr int kSteps = 8;  // of one code of 255
  using Values = std::vector<std::uint16_t>;

  static bool every() { return drawing() && std::string(std::getenv("PLD_PLANES_DRAW")) == "all"; }
  static std::string path_of(const std::string& name) {
    std::string file;
    for (const char c : name)
      if (std::isalnum(static_cast<unsigned char>(c))) file += c;
      else if (!file.empty() && file.back() != '-') file += '-';
    const char* at = std::getenv("PLD_PLANES_KEPT");  // where they lie on a machine that has not built the test
    return std::string(at ? at : PLD_PLANES_EXACT) + "/" + file + ".exact";
  }
  /// The value that its neighbours to the left, above and between speak for (as in JPEG-LS).
  static int guess(const Values& v, int width, int x, int y, int c) {
    const auto at = [&](int i, int j) { return int(v[3 * (std::size_t(j) * std::size_t(width) + std::size_t(i)) + std::size_t(c)]); };
    const int l = x ? at(x - 1, y) : y ? at(x, y - 1) : 0, u = y ? at(x, y - 1) : l, b = x && y ? at(x - 1, y - 1) : u;
    return b >= std::max(l, u) ? std::min(l, u) : b <= std::min(l, u) ? std::max(l, u) : l + u - b;
  }
  static void write(const std::string& path, const ir::Hash& key, const Picture& p, int width, int height) {
    const std::size_t n = std::size_t(width) * std::size_t(height);
    Values v(3 * n);
    for (std::size_t i = 0; i < n; ++i)
      for (std::size_t c = 0; c < 3; ++c) v[3 * i + c] = std::uint16_t(std::lround(255 * kSteps * std::clamp(encoded(p.at[4 * i + c]), 0.f, 1.f)));
    std::vector<std::uint8_t> body(6 * n);  // what the guess is off by, the low bytes of each colour and then the high ones
    for (int y = 0; y < height; ++y)
      for (int x = 0; x < width; ++x)
        for (int c = 0; c < 3; ++c) {
          const std::size_t i = std::size_t(y) * std::size_t(width) + std::size_t(x);
          const int off = int(v[3 * i + std::size_t(c)]) - guess(v, width, x, y, c);
          const auto folded = std::uint16_t(off < 0 ? -2 * off - 1 : 2 * off);
          body[std::size_t(c) * n + i] = std::uint8_t(folded), body[std::size_t(3 + c) * n + i] = std::uint8_t(folded >> 8);
        }
    std::vector<char> packed(ZSTD_compressBound(body.size()));
    const std::size_t size = ZSTD_compress(packed.data(), packed.size(), body.data(), body.size(), ZSTD_maxCLevel());
    if (ZSTD_isError(size)) throw std::runtime_error("zstd refuses a picture");
    std::filesystem::create_directories(PLD_PLANES_EXACT);
    const std::string hex = key.hex();
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) throw std::runtime_error("can't write " + path);
    const bool whole = std::fwrite(kMagic, 1, 8, f) == 8 && std::fwrite(hex.data(), 1, hex.size(), f) == hex.size() && std::fwrite(packed.data(), 1, size, f) == size;
    if (std::fclose(f) != 0 || !whole) throw std::runtime_error("can't write all of " + path);
  }
  static std::optional<Picture> read(const std::string& path, const ir::Hash& key, int width, int height, std::string& why) {
    std::string file;
    if (std::FILE* f = std::fopen(path.c_str(), "rb")) {
      char part[1 << 16];
      for (std::size_t got; (got = std::fread(part, 1, sizeof part, f)) > 0;) file.append(part, got);
      std::fclose(f);
    } else {
      return why = "no exact picture", std::nullopt;
    }
    if (file.size() < 72 || file.compare(0, 8, kMagic, 8) != 0) return why = "a damaged exact picture", std::nullopt;
    if (file.compare(8, 64, key.hex()) != 0) return why = "an exact picture of another scene, or of another state of this one", std::nullopt;
    const std::size_t n = std::size_t(width) * std::size_t(height);
    std::vector<std::uint8_t> body(6 * n);
    if (ZSTD_decompress(body.data(), body.size(), file.data() + 72, file.size() - 72) != body.size()) return why = "a damaged exact picture", std::nullopt;
    Values v(3 * n);
    Picture p{width, height, std::vector<float>(4 * n, 1.f), {}};
    for (int y = 0; y < height; ++y)
      for (int x = 0; x < width; ++x)
        for (int c = 0; c < 3; ++c) {
          const std::size_t i = std::size_t(y) * std::size_t(width) + std::size_t(x), at = 3 * i + std::size_t(c);
          const int folded = body[std::size_t(c) * n + i] | body[std::size_t(3 + c) * n + i] << 8;
          v[at] = std::uint16_t(guess(v, width, x, y, c) + (folded & 1 ? -(folded + 1) / 2 : folded / 2));
          p.at[4 * i + std::size_t(c)] = decoded(float(v[at]) / (255 * kSteps));
        }
    return p;
  }
};

/// The exact picture that is kept of a film, by so many rays a pixel, or without any by dividing each pixel until it is right.
inline std::optional<Picture> exact_picture(const std::string& name, const Filmed& film, int width, int height, std::uint32_t rays, std::string& why) {
  const std::string how = "frame " + std::to_string(film.frame) + ", " + std::to_string(film.steps) + " steps, " + (rays ? std::to_string(rays) + " rays" : "divided");
  return ExactPictures::of(name, said(*film.scene.built->container->package()), how, width, height, why, [&] { return rays ? film.by_rays(width, height, rays) : film.exact(width, height); });
}

}  // namespace palladion::render::world2d::test
