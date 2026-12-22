#include "palladion/pywire/builder.h"

#include <algorithm>
#include <bit>

namespace palladion::pywire {

using Kind = BuilderError::Kind;

namespace {
// Before the storage is asked for.
std::size_t allowed(std::size_t initial) {
  if (initial > Builder::kMaxSize)
    throw BuilderError(Kind::Size, "flatbuffers: Cannot create Builder larger than 2 gigabytes.");
  return initial;
}
}  // namespace

Builder::Builder(std::size_t initial) : buf_(allowed(initial)), head_(initial) {}

void Builder::require_nested(bool want) const {
  if (nested_ == want) return;
  if (want) throw BuilderError(Kind::NotNested, "flatbuffers: a table or vector is not open");
  throw BuilderError(Kind::Nested, "flatbuffers: a table or vector is already open");
}

void Builder::prep(std::size_t size, std::size_t additional) {
  minalign_ = std::max(minalign_, size);
  const std::size_t align = (~(buf_.size() - head_ + additional) + 1) & (size - 1);
  const std::size_t needed = align + size + additional;
  if (head_ < needed) {
    // Doubled until it fits, as the Python Builder grows: finish()'s value counts from the storage's start.
    const std::size_t used = buf_.size() - head_;
    std::size_t capacity = buf_.size();
    while (capacity - used < needed) {
      if (capacity >= kMaxSize) throw BuilderError(Kind::Size, "flatbuffers: cannot grow buffer beyond 2 gigabytes");
      capacity = std::max<std::size_t>(1, std::min(capacity * 2, kMaxSize));
    }
    std::vector<std::uint8_t> grown(capacity);
    std::copy(buf_.begin() + std::ptrdiff_t(head_), buf_.end(), grown.end() - std::ptrdiff_t(used));
    buf_ = std::move(grown);
    head_ = capacity - used;
  }
  pad(align);
}

void Builder::pad(std::size_t n) {
  if (n > head_) throw BuilderError(Kind::Offset, "flatbuffers: padding past the space prepared for it");
  head_ -= n;
  std::fill_n(buf_.begin() + std::ptrdiff_t(head_), n, std::uint8_t(0));
}

void Builder::raw(std::span<const std::uint8_t> data) {
  if (data.size() > head_) throw BuilderError(Kind::Offset, "flatbuffers: more bytes than the space prepared for them");
  head_ -= data.size();
  std::copy(data.begin(), data.end(), buf_.begin() + std::ptrdiff_t(head_));
}

void Builder::prepend_offset(Offset to) {
  prep(4, 0);
  if (to > offset()) throw BuilderError(Kind::Offset, "flatbuffers: Offset arithmetic error.");
  place(std::uint32_t(offset() - to + 4));
}

void Builder::start_object(std::size_t fields) {
  require_nested(false);
  fields_.assign(fields, 0);
  object_end_ = offset();
  nested_ = true;
}

void Builder::slot(std::size_t slot) {
  require_nested(true);
  if (slot >= fields_.size()) throw BuilderError(Kind::NotNested, "flatbuffers: the open table has no such field");
  fields_[slot] = offset();
}

void Builder::struct_slot(std::size_t s, Offset at) {
  if (at != offset())
    throw BuilderError(Kind::StructNotInline, "flatbuffers: Tried to write a Struct at an Offset that is different "
                                              "from the current Offset of the Builder.");
  slot(s);
}

std::size_t Builder::VtableHash::operator()(const std::vector<std::uint16_t>& v) const noexcept {
  std::uint64_t h = 14695981039346656037ull;
  for (const std::uint16_t x : v) h = (h ^ x) * 1099511628211ull;
  return std::size_t(h ^ (h >> 32));
}

Builder::Offset Builder::end_object() {
  require_nested(true);
  nested_ = false;
  prepend(std::int32_t(0));  // the vtable's offset, known below
  const Offset object = offset();
  std::size_t n = fields_.size();
  while (n && fields_[n - 1] == 0) --n;  // trailing fields not written take no room
  const auto u16 = [](std::size_t v) {
    if (v > 0xFFFF) throw FieldRange(v);
    return std::uint16_t(v);
  };
  vtable_.clear();
  vtable_.push_back(u16((n + 2) * 2));
  vtable_.push_back(u16(object - object_end_));
  for (std::size_t i = 0; i < n; ++i) vtable_.push_back(fields_[i] ? u16(object - fields_[i]) : std::uint16_t(0));
  const auto [it, fresh] = vtables_.try_emplace(vtable_, 0);
  if (fresh) {
    for (std::size_t i = vtable_.size(); i-- > 0;) prepend(vtable_[i]);
    it->second = offset();
  }
  const std::int32_t to = std::int32_t(std::int64_t(it->second) - std::int64_t(object));
  std::memcpy(buf_.data() + (buf_.size() - object), &to, sizeof to);
  return object;
}

Builder::Offset Builder::start_vector(std::size_t element, std::size_t count, std::size_t alignment) {
  require_nested(false);
  if (count > kMaxSize || element * count > kMaxSize)
    throw BuilderError(Kind::Size, "flatbuffers: cannot grow buffer beyond 2 gigabytes");
  nested_ = true;
  vector_count_ = count;
  prep(4, element * count);
  prep(alignment, element * count);
  return offset();
}

Builder::Offset Builder::end_vector() {
  require_nested(true);
  if (head_ < 4) throw BuilderError(Kind::Offset, "flatbuffers: more elements were written than the vector was opened for");
  nested_ = false;
  place(std::uint32_t(vector_count_));
  return offset();
}

Builder::Offset Builder::bytes(std::span<const std::uint8_t> data, std::size_t terminator) {
  require_nested(false);
  if (data.size() >= kMaxSize) throw BuilderError(Kind::Size, "flatbuffers: cannot grow buffer beyond 2 gigabytes");
  nested_ = true;
  prep(4, data.size() + terminator);
  if (terminator) place(std::uint8_t(0));
  raw(data);
  vector_count_ = data.size();
  return end_vector();
}

Builder::Offset Builder::scalar_vector(std::span<const std::uint8_t> data, std::size_t element) {
  if (!std::has_single_bit(element) || data.size() % element)
    throw BuilderError(Kind::Offset, "flatbuffers: the bytes are not whole elements of a scalar's size");
  start_vector(element, data.size() / element, element);
  raw(data);
  return end_vector();
}

std::size_t Builder::finish(Offset root, std::span<const std::uint8_t> identifier) {
  if (!identifier.empty() && identifier.size() != 4)
    throw BuilderError(Kind::Offset, "flatbuffers: a file identifier is four bytes");
  prep(minalign_, identifier.empty() ? 4 : 8);
  if (!identifier.empty()) {
    prep(4, 4);
    raw(identifier);
  }
  prepend_offset(root);
  finished_ = true;
  return head_;
}

std::span<const std::uint8_t> Builder::output() const {
  if (!finished_) throw BuilderError(Kind::NotFinished, "flatbuffers: the buffer is not finished");
  return std::span(buf_).subspan(head_);
}

}  // namespace palladion::pywire
