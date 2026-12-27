#include "palladion/ir/picture_file.h"

#include <string>

namespace palladion::ir {

Hash picture_file_name(const Hash& resource, std::uint32_t reader) {
  const std::string s = "palladion.picture-file.v1 " + std::to_string(reader) + " " + resource.hex();
  return blake3({reinterpret_cast<const std::uint8_t*>(s.data()), s.size()});
}

}  // namespace palladion::ir
