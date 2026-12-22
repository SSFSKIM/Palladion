// Where a ScenePackage buffer can be changed in place and still verify: every stored scalar,
// string and vector, found by walking the binary schema (cpp/ir's reflection), grouped by field so
// that a field held by three nodes is picked as often as one held by three thousand points.
#pragma once
#include <cstdint>
#include <span>
#include <vector>

#include "palladion/ir/schema.h"

namespace palladion::fuzz {

struct Site {
  enum class Kind : std::uint8_t { Scalar, String, Scalars, Structs, Tables };
  Kind kind;
  reflection::BaseType type;   // Scalar, Scalars: the scalar's type
  const reflection::Enum* of;  // the enum a scalar holds a member of, or null
  std::uint8_t* at;            // Scalar: the value. Otherwise the vector, at its length prefix
  std::uint32_t stride;        // the size of one element
};

struct FieldSites {
  const reflection::Object* object;
  const reflection::Field* field;
  std::vector<Site> sites;
};

/// `package` lies in a buffer that verifies; nothing is changed.
std::vector<FieldSites> sites_of(std::uint8_t* package);

}  // namespace palladion::fuzz
