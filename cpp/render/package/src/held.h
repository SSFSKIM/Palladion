// The nodes package.field.<form>: the texture that a package's shader makes for a column of a field (scene::MadeField), held to
// what the column states and with its smaller copies beside. It is stored in the maker's own form, and read as that is.
#pragma once
#include <string>
#include <vector>

#include "palladion/graph/registry.h"

namespace palladion::render::package {

/// The kinds with their implementation, after the forms of texels: `forms` by schema::TexelFormat.
void register_held(graph::Registry& r, const std::vector<std::string>& forms);

}  // namespace palladion::render::package
