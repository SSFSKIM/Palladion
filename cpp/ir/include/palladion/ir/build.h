// The build stages K1 owns (C1 FD3), as library calls the daemon's build job (K9)
// sequences; library `pld_ir_build`. The build turns a wire container into a
// package: verify the wire, hash, sort and deduplicate the resources, assign node
// ids, repack the IR with every default stored, validate expressions and binding
// times (cpp/eval's validate.h), and hash it. Later stages (the timing solve, track
// resolution, bakes) join here.
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "palladion/ir/container.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/hash.h"

namespace palladion::ir {

struct BuiltPackage {
  std::vector<std::uint8_t> file;  // the .pldn bytes
  Hash ir_hash;                    // canonical hash of the package's ScenePackage
  Hash package_hash;
};

std::optional<BuiltPackage> build_package(std::span<const std::uint8_t> wire, Diagnostics& diagnostics);

/// Structural checks every IR buffer passes before any stage reads it (the schema
/// version is parse_container's): the frame rate, parents before children, no empty
/// key, expressions in topological order, the blob table sorted. Resource references are range-checked as the build
/// rewrites them; each later stage checks the indices it reads.
bool check_structure(const schema::ScenePackage& package, Diagnostics& diagnostics);

}  // namespace palladion::ir
