// Helpers shared by cpp/ir's tests.
#pragma once
#include <cstdint>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "palladion/ir/container.h"
#include "palladion/ir/schema.h"

namespace palladion::ir::test {

namespace S = palladion::schema;

/// A double from its bit pattern (NaN payloads, -0.0, denormals).
double bits(std::uint64_t pattern);
std::uint64_t bits_of(double v);

/// A node with a parent, an optional key and a type name.
std::unique_ptr<S::NodeT> node(std::int32_t parent, std::string type_name, std::string key = {},
                               std::uint32_t line = 1);

/// A minimal valid package: schema version, 60 fps, an empty composition.
std::unique_ptr<S::ScenePackageT> minimal_package();

/// Packs a package with every default stored, as every builder does.
std::vector<std::uint8_t> pack(const S::ScenePackageT& pkg);

/// A wire container: the packed IR and its resources, hashes left zero.
std::vector<std::uint8_t> wire(const S::ScenePackageT& pkg, const std::vector<std::vector<std::uint8_t>>& resources);

}  // namespace palladion::ir::test
