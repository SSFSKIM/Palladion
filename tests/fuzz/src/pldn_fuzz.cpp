// Raw bytes as a .pldn: the container's checks, and what every reader does with one that passes.
#include <cstdlib>
#include <cstring>

#include "palladion/ir/container.h"
#include "palladion/ir/hash.h"
#include "palladion/ir/reflect.h"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
  using namespace palladion;
  auto* const file = static_cast<std::uint8_t*>(std::aligned_alloc(64, (size + 63) / 64 * 64 + 64));
  std::memcpy(file, data, size);
  ir::Diagnostics d;
  if (const auto c = ir::parse_container({file, size}, ir::Verify::Full, d)) {
    (void)ir::canonical_hash(*c->package());
    (void)ir::dump_json(ir::object_of<schema::ScenePackage>(), reinterpret_cast<const flatbuffers::Table&>(*c->package()));
  } else if (!d.has_errors()) {
    std::abort();
  }
  std::free(file);
  return 0;
}
