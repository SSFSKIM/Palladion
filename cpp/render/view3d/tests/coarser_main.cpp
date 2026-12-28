// pld-coarser PACKAGE: the coarser lists of each mesh in it (shapes/coarser.h), which its small copies are drawn by. Run by hand.
//   A line a mesh: its triangles, then of each list how many it has and by how much it is off, in shares of half the mesh's size.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <vector>

#include "palladion/ir/container.h"
#include "palladion/ir/schema.h"
#include "palladion/render/view3d/mesh.h"

int main(int argc, char** argv) {
  using namespace palladion;
  if (argc != 2) return std::fputs("usage: pld-coarser PACKAGE\n", stderr), 2;
  std::ifstream file(argv[1], std::ios::binary);
  const std::vector<char> read((std::istreambuf_iterator<char>(file)), {});
  std::vector<std::uint64_t> held((read.size() + 7) / 8 + 8);
  std::ranges::copy(read, reinterpret_cast<char*>(held.data()));
  ir::Diagnostics said;
  const auto package = ir::parse_container({reinterpret_cast<const std::uint8_t*>(held.data()), read.size()}, ir::Verify::Structure, said);
  if (!package) return std::fputs("the package does not open\n", stderr), 1;
  std::map<ir::Hash, std::size_t> at;
  for (std::size_t i = 0; i < package->resources.size(); ++i) at.emplace(package->resources[i].hash, i);
  const auto bytes = [&](const ir::Hash& h) { return package->resource(at.at(h)); };
  for (const auto& [name, i] : at) try {
      const auto begin = std::chrono::steady_clock::now();
      const auto request = render::view3d::rung_request({name}, bytes);
      const auto mesh = render::view3d::packed_mesh(request.loader->measure(name));
      const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
      double half = 0;
      for (int k = 0; k < 3; ++k) half = std::max(half, (double(mesh.bounds.hi[k]) - mesh.bounds.lo[k]) / 2);
      std::printf("%s %8u", name.hex().substr(0, 8).c_str(), mesh.index_count / 3);
      for (const auto& r : mesh.rungs)
        if (r.count) std::printf("  %7u %.4f", r.count / 3, r.far / half);
      std::printf("  in %.1f ms\n", ms);
    } catch (const std::exception&) {  // no mesh
    }
}
