// The writing half of flatbuffers' Python Builder (25.12.19), in C++: the same calls in the same order leave the same
// bytes, vtable sharing and padding included, which is what lets the SDK write a scene's wire through either. (The C++
// FlatBufferBuilder lays tables out differently, so it cannot stand in.) No Python here: the binding is module.cpp.
#pragma once
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <stdexcept>
#include <unordered_map>
#include <vector>

namespace palladion::pywire {

static_assert(std::endian::native == std::endian::little, "a FlatBuffer is little-endian and is written here as it lies");

/// What the Python Builder raises as an exception class of its own; the binding raises that class.
struct BuilderError : std::runtime_error {
  enum class Kind { Nested, NotNested, Offset, StructNotInline, Size, NotFinished };
  BuilderError(Kind k, const char* what) : std::runtime_error(what), kind(k) {}
  Kind kind;
};

/// A size or offset that does not fit the field a vtable keeps it in (the Python Builder's TypeError).
struct FieldRange : std::runtime_error {
  explicit FieldRange(std::uint64_t v) : std::runtime_error("bad number " + std::to_string(v) + " for type uint16") {}
};

class Builder {
 public:
  using Offset = std::uint32_t;  // from the end of the buffer, as the Python Builder counts
  static constexpr std::size_t kMaxSize = std::size_t(1) << 31;

  explicit Builder(std::size_t initial = 1024);

  void force_defaults(bool on) noexcept { force_ = on; }
  bool forces_defaults() const noexcept { return force_; }
  Offset offset() const noexcept { return Offset(buf_.size() - head_); }

  void prep(std::size_t size, std::size_t additional);
  void pad(std::size_t n);
  /// A scalar, aligned; its bytes are its little-endian ones.
  template <class T>
  void prepend(T v) {
    prep(sizeof(T), 0);
    place(v);
  }
  void prepend_offset(Offset to);  // relative, as UOffsetT

  void start_object(std::size_t fields);
  /// The field `slot` of the open table is what was written last.
  void slot(std::size_t slot);
  void struct_slot(std::size_t slot, Offset at);
  Offset end_object();

  Offset start_vector(std::size_t element, std::size_t count, std::size_t alignment);
  Offset end_vector();
  Offset string(std::span<const std::uint8_t> utf8) { return bytes(utf8, 1); }
  Offset byte_vector(std::span<const std::uint8_t> data) { return bytes(data, 0); }
  /// `data` holds `data.size() / element` elements, little-endian; `element` is their alignment too.
  Offset scalar_vector(std::span<const std::uint8_t> data, std::size_t element);

  /// Where the finished buffer begins, counted from the start of the storage (the Python Builder's return value).
  std::size_t finish(Offset root, std::span<const std::uint8_t> identifier);
  std::span<const std::uint8_t> output() const;

 private:
  struct VtableHash {
    std::size_t operator()(const std::vector<std::uint16_t>& v) const noexcept;
  };
  template <class T>
  void place(T v) {
    head_ -= sizeof(T);
    std::memcpy(buf_.data() + head_, &v, sizeof(T));
  }
  void raw(std::span<const std::uint8_t> data);
  Offset bytes(std::span<const std::uint8_t> data, std::size_t terminator);
  void require_nested(bool want) const;

  std::vector<std::uint8_t> buf_;
  std::size_t head_;
  std::size_t minalign_ = 1;
  bool force_ = false, nested_ = false, finished_ = false;
  Offset object_end_ = 0;
  std::size_t vector_count_ = 0;
  std::vector<Offset> fields_;            // the open table's, 0 for one not written
  std::vector<std::uint16_t> vtable_;     // scratch
  std::unordered_map<std::vector<std::uint16_t>, Offset, VtableHash> vtables_;
};

}  // namespace palladion::pywire
