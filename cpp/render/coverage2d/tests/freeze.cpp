// Port checkpoint: reproduce the recorded flat function before changing the output boundary.
#include "palladion/render/coverage2d/oracle.h"
#include "palladion/perf/pdl.h"

#include <blake3.h>
#include <array>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace c = palladion::render::coverage2d;
namespace pdl = palladion::perf::pdl;

std::string hash(const c::Output& out) {
  blake3_hasher h;
  blake3_hasher_init(&h);
  const char magic[] = "tier0n.frame/1";
  blake3_hasher_update(&h, magic, sizeof magic - 1);
  const uint32_t head[] = {uint32_t(out.width), uint32_t(out.height), 1};  // BsFormat::F32
  blake3_hasher_update(&h, head, sizeof head);
  blake3_hasher_update(&h, out.rgba8.data(), out.rgba8.size());
  blake3_hasher_update(&h, out.bs.data(), out.bs.size() * sizeof(float));
  std::array<uint8_t, 32> bytes{};
  blake3_hasher_finalize(&h, bytes.data(), bytes.size());
  std::string digest;
  for (auto v : bytes) {
    digest += "0123456789abcdef"[v >> 4];
    digest += "0123456789abcdef"[v & 15];
  }
  return digest;
}

int main(int argc, char** argv) {
  if (argc != 3) throw std::runtime_error("expected hash list and input directory");
  std::ifstream list(argv[1]);
  c::t0::ThreadPool pool(8);
  c::Model model(pool);
  model.keep(true);
  std::string line, last;
  pdl::File file;
  int matched = 0, controls = 0;
  long tiles = 0;
  while (std::getline(list, line)) {
    if (line.empty() || line[0] == '#') continue;
    std::istringstream row(line);
    std::string name, expected;
    char f, s;
    unsigned frame;
    int scale;
    if (!(row >> name >> f >> frame >> s >> scale >> expected) || f != 'f' || s != 's')
      throw std::runtime_error("invalid baseline");
    const bool off = expected == "rules-off";
    if (off) row >> expected;
    if (name != last) {
      last = name;
      file = pdl::read(std::string(argv[2]) + "/" + name);
    }
    auto dl = pdl::frame(file, frame, float(scale));
    auto bg = pdl::background(file);
    c::Output out, replay;
    model.denorm_rules(!off);
    model.render(dl, bg, out);
    if (::hash(out) != expected) throw std::runtime_error("hash mismatch: " + line);
    if (!c::Model::composite_kept(out, dl, bg, replay) || replay.rgba8 != out.rgba8 || replay.bs != out.bs)
      throw std::runtime_error("v1 replay mismatch: " + line);
    tiles += long(out.kc_off.size());
    ++(off ? controls : matched);
    std::cout << name << " f" << frame << " s" << scale << " ok" << std::endl;
  }
  std::cout << "grid10 " << matched << " normal " << controls << " controls " << tiles << " replayed tiles\n";
  return matched == 142 && controls == 50 ? 0 : 1;
}
