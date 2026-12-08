// Private helpers shared by the reflection walks (hash, dump, resource refs).
#pragma once
#include <cstdint>
#include <cstring>

#include <flatbuffers/reflection.h>

namespace palladion::ir::detail {

inline bool is_scalar(reflection::BaseType t) {
  return t >= reflection::UType && t <= reflection::Double;
}

inline bool is_float(reflection::BaseType t) { return t == reflection::Float || t == reflection::Double; }

/// The bytes of an absent scalar field: its schema default, little-endian.
inline void default_bytes(const reflection::Field& f, std::uint8_t* out) {
  const auto t = f.type()->base_type();
  const std::size_t size = flatbuffers::GetTypeSize(t);
  if (t == reflection::Double) {
    const double v = f.default_real();
    std::memcpy(out, &v, 8);
  } else if (t == reflection::Float) {
    const float v = static_cast<float>(f.default_real());
    std::memcpy(out, &v, 4);
  } else {
    const std::int64_t v = f.default_integer();
    std::memcpy(out, &v, size);  // little-endian hosts only (static_assert in hash.cpp)
  }
}

/// Whether the canonical encoding skips a field: a deprecated or non_semantic one,
/// and a union's type field when its value field (id + 1) is non_semantic. Both
/// encoders (hash.cpp's reflective one and the plan of encode_plan.cpp) call this.
bool skipped_by_canonical_encoding(const reflection::Object& o, const reflection::Field& f);

/// The union field's hidden type field (id - 1).
inline const reflection::Field* union_type_field(const reflection::Object& o, const reflection::Field& value) {
  for (const reflection::Field* f : *o.fields())
    if (f->id() + 1 == value.id() && f->type()->base_type() == reflection::UType) return f;
  return nullptr;
}

/// The member object of a union value, or null for NONE / an unknown member.
inline const reflection::Object* union_member(const reflection::Schema& s, const reflection::Field& value,
                                              std::uint8_t type) {
  const reflection::Enum* e = s.enums()->Get(value.type()->index());
  const reflection::EnumVal* v = e->values()->LookupByKey(type);
  if (v == nullptr || type == 0) return nullptr;
  return s.objects()->Get(v->union_type()->index());
}

}  // namespace palladion::ir::detail
