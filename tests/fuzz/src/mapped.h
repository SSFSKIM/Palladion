// A container as its readers get it, from a mapped file: at a 64-byte boundary. Unlike a mapping it ends
// exactly at its last byte, so that AddressSanitizer sees a read past it. Free it with std::free.
#pragma once

#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace fuzz {

inline std::uint8_t* copy_as_mapped(const std::uint8_t* data, std::size_t size) {
  void* p = nullptr;
  if (posix_memalign(&p, 64, size ? size : 1) != 0) std::abort();
  if (size) std::memcpy(p, data, size);
  return static_cast<std::uint8_t*>(p);
}

}  // namespace fuzz
