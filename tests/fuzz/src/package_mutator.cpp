// The mutator of the package target. It changes a wire package in place, one to four edits at a
// time, so what it makes still verifies and reaches the stages behind the verifier: a value that
// went wrong in a script, not a corrupt file (that is the pldn target's).
#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <limits>
#include <random>
#include <string_view>

#include "package_sites.h"
#include "palladion/ir/container.h"

namespace palladion::fuzz {
namespace {

using Rng = std::minstd_rand;

std::uint32_t below(Rng& r, std::uint32_t n) { return n ? std::uint32_t(r() % n) : 0; }

double number(Rng& r, double v) {
  static constexpr double inf = std::numeric_limits<double>::infinity();
  static constexpr double kValues[] = {0.0,  -0.0, 1.0,  -1.0, 0.5,   2.0,     1e-3,     1e3,  1e-9,
                                       1e9,  1e-300, 1e300, inf, -inf, DBL_MAX, -DBL_MAX, DBL_MIN, 5e-324,
                                       std::numeric_limits<double>::quiet_NaN(), 0.1, 100.0, 1e6, 1e16, 3.0};
  switch (below(r, 8)) {
    case 0: return std::nextafter(v, inf);
    case 1: return std::nextafter(v, -inf);
    case 2: return -v;
    case 3: return v * 2;
    case 4: return v / 2;
    case 5: return v + (below(r, 2) ? 1 : -1);
    default: return kValues[below(r, std::size(kValues))];
  }
}

std::int64_t integer(Rng& r, std::int64_t v) {
  static constexpr std::int64_t kValues[] = {0,       1,         -1,         2,         3,          7,
                                             64,      255,       65535,      1 << 20,   INT32_MAX,  INT32_MIN,
                                             1ll << 32, INT64_MAX, INT64_MIN, 705600000, 11760000};  // Flicks: 1 s, 1/60 s
  switch (below(r, 7)) {
    case 0: return std::int64_t(std::uint64_t(v) + 1);
    case 1: return std::int64_t(std::uint64_t(v) - 1);
    case 2: return std::int64_t(std::uint64_t(v) * 2);
    case 3: return v / 2;
    case 4: return std::int64_t(0 - std::uint64_t(v));
    default: return kValues[below(r, std::size(kValues))];
  }
}

void scalar(Rng& r, reflection::BaseType type, const reflection::Enum* of, std::uint8_t* at) {
  if (type == reflection::Double) {
    double v;
    std::memcpy(&v, at, 8);
    v = number(r, v);
    std::memcpy(at, &v, 8);
  } else if (type == reflection::Float) {
    float v;
    std::memcpy(&v, at, 4);
    v = float(number(r, v));
    std::memcpy(at, &v, 4);
  } else {
    const std::size_t size = flatbuffers::GetTypeSize(type);
    std::int64_t v = 0;
    std::memcpy(&v, at, size);
    if (type == reflection::Int) v = std::int32_t(v);
    if (type == reflection::Bool) v = !v;
    else if (of && below(r, 16)) v = of->values()->Get(below(r, of->values()->size()))->value();
    else v = integer(r, v);
    std::memcpy(at, &v, size);
  }
}

// What a LaTeX or text source is made of; written over a source's bytes, so its length holds.
constexpr std::string_view kTokens[] = {
    "{", "}", "^", "_", "\\", "$", "&", "\\\\", "'", "%", "#1", "~", "\\frac{a}{b}", "\\sqrt[3]{x}", "\\left(", "\\right)",
    "\\begin{matrix}", "\\end{matrix}", "\\text{", "\\mathbf{", "\\overbrace{", "\\not", "\\limits", "\\newcommand{\\x}{\\x}",
    "\xE2\x88\x9E", "\xCC\x81", "\xE2\x80\x8F", "\n\n", "\t", "\\displaystyle", "\\color{red}", "\\hspace{1em}", "\\big|"};

void text(Rng& r, std::uint8_t* first, std::uint32_t n) {
  if (!n) return;
  const std::uint32_t at = below(r, n);
  if (below(r, 3) == 0) {
    first[at] = std::uint8_t(0x20 + below(r, 0x5F));
    return;
  }
  const std::string_view t = kTokens[below(r, std::size(kTokens))];
  std::memcpy(first + at, t.data(), std::min<std::size_t>(t.size(), n - at));
}

void edit(Rng& r, const Site& s) {
  if (s.kind == Site::Kind::Scalar) return scalar(r, s.type, s.of, s.at);
  const std::uint32_t n = flatbuffers::ReadScalar<flatbuffers::uoffset_t>(s.at);
  std::uint8_t* const first = s.at + sizeof(flatbuffers::uoffset_t);
  if (!n) return;
  if (s.kind == Site::Kind::String) return text(r, first, n);  // a string keeps its length: it ends in a zero byte
  const std::uint32_t i = below(r, n), j = below(r, n);
  std::uint8_t* const a = first + std::size_t(i) * s.stride;
  std::uint8_t* const b = first + std::size_t(j) * s.stride;
  const std::uint32_t what = below(r, 8);
  if (what == 0) {  // shorter; often by one, so that lists that go together stop agreeing
    flatbuffers::WriteScalar<flatbuffers::uoffset_t>(s.at, below(r, 2) ? n - 1 : below(r, n));
  } else if (s.kind == Site::Kind::Tables) {
    // An offset counts from its own slot, forward only.
    const std::uint8_t* const ta = a + flatbuffers::ReadScalar<flatbuffers::uoffset_t>(a);
    const std::uint8_t* const tb = b + flatbuffers::ReadScalar<flatbuffers::uoffset_t>(b);
    flatbuffers::WriteScalar<flatbuffers::uoffset_t>(a, flatbuffers::uoffset_t(tb - a));
    if (what > 2) flatbuffers::WriteScalar<flatbuffers::uoffset_t>(b, flatbuffers::uoffset_t(ta - b));
  } else if (s.kind == Site::Kind::Structs || what < 3) {
    std::array<std::uint8_t, 256> t;
    if (s.stride > t.size()) return;
    std::memcpy(t.data(), a, s.stride);
    std::memcpy(a, b, s.stride);
    if (what > 1) std::memcpy(b, t.data(), s.stride);
  } else {
    scalar(r, s.type, s.of, a);
  }
}

// A resource is a buffer of its own whose table the container does not say; most of its bytes
// are doubles.
void resource(Rng& r, std::uint8_t* first, std::size_t n) {
  if (n < 16) return;
  std::uint8_t* const at = first + 8 * below(r, std::uint32_t(n / 8));
  if (below(r, 8)) scalar(r, reflection::Double, nullptr, at);
  else scalar(r, reflection::UInt, nullptr, at);
}

}  // namespace
}  // namespace palladion::fuzz

extern "C" std::size_t LLVMFuzzerCustomMutator(std::uint8_t* data, std::size_t size, std::size_t /*max_size*/,
                                               unsigned int seed) {
  using namespace palladion;
  fuzz::Rng r(seed);
  ir::Diagnostics d;
  const std::optional<ir::Container> c = ir::parse_container({data, size}, ir::Verify::Structure, d);
  // Not a package any more. Bytes changed at random can turn it into one no writer makes (a list of
  // doubles off its 8-byte boundary, which FlatBuffers' verifier lets through); they are the pldn target's.
  if (!c) return size;
  const std::vector<fuzz::FieldSites> fields = fuzz::sites_of(data + (c->ir.data() - data));
  for (std::uint32_t k = 1 + fuzz::below(r, 4); k; --k) {
    if (!c->resources.empty() && fuzz::below(r, 8) == 0) {
      const ir::ResourceSlot& s = c->resources[fuzz::below(r, std::uint32_t(c->resources.size()))];
      fuzz::resource(r, data + s.offset, s.size);
    } else if (!fields.empty()) {
      const fuzz::FieldSites& f = fields[fuzz::below(r, std::uint32_t(fields.size()))];
      fuzz::edit(r, f.sites[fuzz::below(r, std::uint32_t(f.sites.size()))]);
    }
  }
  return size;
}
