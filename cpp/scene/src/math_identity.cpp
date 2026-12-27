#include "palladion/scene/math_identity.h"

#include <dlfcn.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#if defined(__APPLE__)
#include <mach-o/loader.h>
#else
#include <link.h>
#endif

#include "palladion/scene/encoder.h"

namespace palladion::scene {

namespace {

constexpr std::string_view kExact[] = {"sqrt",      "fabs",  "floor", "floorf", "ceil", "ceilf", "nearbyint", "fmod",
                                       "fma",       "nextafter", "nextafterf", "frexp", "ldexp", "copysign",  "lround", "sqrtf", "round", "trunc"};
constexpr std::string_view kLibrary[] = {"sin",  "cos",  "__sincos_stret", "__sincosf_stret", "tan", "asin",  "acos",
                                         "atan", "atan2", "sinh",          "cosh", "tanh", "exp",
                                         "exp2", "expm1", "log", "log1p",  "log2", "pow",  "hypot",
                                         "cbrt", "sinf", "cosf", "__sincosf_stret", "expf", "powf"};

/// The bytes of the image whose base is `base` that loading does not write, as [start, size) ranges:
/// its code and its constants and tables (a library update that changes only a table moves the
/// identity), and nothing relocated or written at run time (which would move it per process).
std::vector<std::pair<const std::uint8_t*, std::size_t>> code_of(const void* base) {
  std::vector<std::pair<const std::uint8_t*, std::size_t>> out;
#if defined(__APPLE__)
  // The image's __TEXT segment, from its Mach-O header (in the shared cache too: mapped as it is):
  // its code and its read-only data (__const, __cstring), which Mach-O keeps there.
  const auto* header = static_cast<const mach_header_64*>(base);
  if (header->magic != MH_MAGIC_64) return out;
  const auto* at = reinterpret_cast<const std::uint8_t*>(header + 1);
  for (std::uint32_t c = 0; c < header->ncmds; ++c) {
    const auto* command = reinterpret_cast<const load_command*>(at);
    if (command->cmd == LC_SEGMENT_64) {
      const auto* segment = reinterpret_cast<const segment_command_64*>(at);
      if (std::strncmp(segment->segname, "__TEXT", sizeof segment->segname) == 0)
        out.emplace_back(static_cast<const std::uint8_t*>(base), std::size_t(segment->vmsize));
    }
    at += command->cmdsize;
  }
#else
  // The image's loadable segments that are not writable, from its program headers: code (R+X) and
  // read-only data (R: .rodata, the tables). A writable segment, RELRO's included, holds
  // addresses relocated at load and is left out.
  struct Find {
    const void* base;
    std::vector<std::pair<const std::uint8_t*, std::size_t>>* out;
  } find{base, &out};
  dl_iterate_phdr(
      [](dl_phdr_info* info, std::size_t, void* data) -> int {
        auto* f = static_cast<Find*>(data);
        for (int k = 0; k < info->dlpi_phnum; ++k) {
          const ElfW(Phdr)& ph = info->dlpi_phdr[k];
          if (ph.p_type != PT_LOAD) continue;
          const auto* start = reinterpret_cast<const std::uint8_t*>(info->dlpi_addr + ph.p_vaddr);
          if (start <= f->base && f->base < start + ph.p_memsz) {
            for (int j = 0; j < info->dlpi_phnum; ++j) {
              const ElfW(Phdr)& x = info->dlpi_phdr[j];
              if (x.p_type == PT_LOAD && !(x.p_flags & PF_W))
                f->out->emplace_back(reinterpret_cast<const std::uint8_t*>(info->dlpi_addr + x.p_vaddr),
                                     std::size_t(x.p_memsz));
            }
            return 1;
          }
        }
        return 0;
      },
      &find);
#endif
  return out;
}

/// Every image defining one of the library-defined functions, once each, in the list's order.
std::vector<const void*> images_of_library() {
  std::vector<const void*> images;
  for (std::string_view name : kLibrary) {
    const std::string c(name);
    void* f = dlsym(RTLD_DEFAULT, c.c_str());
    if (!f) continue;  // not on this platform (__sincos_stret off Apple)
    Dl_info info{};
    if (!dladdr(f, &info) || !info.dli_fbase) continue;
    bool seen = false;
    for (const void* b : images) seen = seen || b == info.dli_fbase;
    if (!seen) images.push_back(info.dli_fbase);
  }
  return images;
}

ir::Hash identity() {
  const std::vector<const void*> images = images_of_library();
  Encoder h("palladion.scene.math-library.v2");
  h.count(images);
  for (const void* base : images) {
    const auto code = code_of(base);
    h.count(code);
    for (const auto& [start, size] : code) h.u64(size).raw(start, size);
  }
  return h.done();
}

}  // namespace

const ir::Hash& math_library_identity() {
  static const ir::Hash id = identity();
  return id;
}

std::vector<std::span<const std::uint8_t>> math_library_ranges() {
  std::vector<std::span<const std::uint8_t>> out;
  for (const void* base : images_of_library())
    for (const auto& [start, size] : code_of(base)) out.emplace_back(start, size);
  return out;
}

std::span<const std::string_view> math_functions_exact() { return kExact; }
std::span<const std::string_view> math_functions_library() { return kLibrary; }

}  // namespace palladion::scene
