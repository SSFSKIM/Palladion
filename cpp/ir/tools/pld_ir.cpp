// pld-ir: the K1 build stages from the command line (C1 FD3), so G2 closes
// without the daemon. Wire in, .pldn and canonical hash out.
//
//   pld-ir build <wire> -o <out.pldn>   build a package; prints {"ir_hash", "package_hash"}
//   pld-ir verify <file.pldn>           full verification of a built package
//   pld-ir hash <file>                  {"ir_hash"[, "package_hash"]} of a wire or package
//   pld-ir dump <file>                  the IR as JSON, floats as exact bits
//   pld-ir codes                        the diagnostics registry
//
// Diagnostics go to stderr as JSON lines; the exit status is 1 when any is an error.
#include <cstdio>
#include <string>
#include <string_view>

#include "palladion/ir/build.h"
#include "palladion/ir/container.h"
#include "palladion/ir/reflect.h"

namespace ir = palladion::ir;

namespace {

int usage() {
  std::fputs(
      "usage: pld-ir build <wire> -o <out.pldn> | verify <file.pldn> | hash <file> | dump <file> | codes\n",
      stderr);
  return 2;
}

int report(const ir::Diagnostics& diagnostics) {
  for (const ir::Diagnostic& d : diagnostics.items()) std::fprintf(stderr, "%s\n", d.to_json().c_str());
  return diagnostics.has_errors() ? 1 : 0;
}

std::optional<std::vector<std::uint8_t>> read(const char* path) {
  std::string error;
  auto bytes = ir::read_file(path, error);
  if (!bytes) std::fprintf(stderr, "pld-ir: %s\n", error.c_str());
  return bytes;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return usage();
  const std::string_view cmd = argv[1];
  ir::Diagnostics diagnostics;

  if (cmd == "codes" && argc == 2) {
    for (const ir::DiagnosticCode& c : ir::diagnostic_codes())
      std::printf("%.*s\t%.*s\n", int(c.code.size()), c.code.data(), int(c.source.size()), c.source.data());
    return 0;
  }
  if (cmd == "build" && argc == 5 && std::string_view(argv[3]) == "-o") {
    auto wire = read(argv[2]);
    if (!wire) return 1;
    auto built = ir::build_package(*wire, diagnostics);
    if (!built) return report(diagnostics) | 1;
    std::string error;
    if (!ir::write_file_atomic(argv[4], built->file, error)) {
      std::fprintf(stderr, "pld-ir: %s\n", error.c_str());
      return 1;
    }
    std::printf("{\"ir_hash\":\"%s\",\"package_hash\":\"%s\"}\n", built->ir_hash.hex().c_str(),
                built->package_hash.hex().c_str());
    return report(diagnostics);
  }
  if ((cmd == "verify" || cmd == "hash" || cmd == "dump") && argc == 3) {
    auto bytes = read(argv[2]);
    if (!bytes) return 1;
    auto c = ir::parse_container(*bytes, cmd == "verify" ? ir::Verify::Full : ir::Verify::Structure, diagnostics);
    if (!c) return report(diagnostics) | 1;
    if (cmd == "verify" && !c->built()) {
      std::fputs("pld-ir: not a built package (the wire form)\n", stderr);
      return 1;
    }
    const auto& pkg = *c->package();
    if (cmd == "dump") {
      std::printf("%s\n", ir::dump_json(ir::object_of<palladion::schema::ScenePackage>(),
                                        reinterpret_cast<const flatbuffers::Table&>(pkg))
                              .c_str());
    } else {
      const ir::Hash h = ir::canonical_hash(pkg);
      if (c->built())
        std::printf("{\"ir_hash\":\"%s\",\"package_hash\":\"%s\"}\n", h.hex().c_str(), c->package_hash.hex().c_str());
      else
        std::printf("{\"ir_hash\":\"%s\"}\n", h.hex().c_str());
    }
    return report(diagnostics);
  }
  return usage();
}
