// The bytes of the blobs that a package names, for whoever draws from them (package.fbs ShapeSample).
#pragma once
#include <cstdint>
#include <memory>
#include <span>

#include "palladion/ir/hash.h"

namespace palladion::ir {

class Blobs {
 public:
  virtual ~Blobs() = default;
  /// The bytes, there for as long as `of` is held.
  struct Held {
    std::span<const std::uint8_t> bytes;
    std::shared_ptr<const void> of;
  };
  /// The blob of this SHA-256, by any thread. `whole`: its bytes are what its name says, which is looked at once; else only that
  /// there is such a file, for who reads its head. Throws std::runtime_error, naming it, where it is missing or another.
  virtual Held open(const Hash& sha256, bool whole = true) const = 0;
};

}  // namespace palladion::ir
