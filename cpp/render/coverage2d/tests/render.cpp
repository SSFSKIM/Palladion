#include "palladion/perf/pdl.h"
#include "palladion/render/coverage2d/oracle.h"
#include "palladion/render/coverage2d/transfer.h"

#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace c = palladion::render::coverage2d;
namespace pdl = palladion::perf::pdl;

// FD15: render FILE FRAME SCALE OUT. Deliberately follows all three
// boundaries: Y5 (including halves), linear picture, output code.
int main(int argc, char** argv) try {
  if (argc != 6 || std::string(argv[1]) != "render")
    throw std::invalid_argument("expected render FILE FRAME SCALE OUT");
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
