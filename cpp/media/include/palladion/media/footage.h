// A package's footage as pictures (C7 D20; package.fbs Footage): by the names that evaluation gives them (ir/footage.h),
// each decoded and converted when a renderer asks for it.
#pragma once

#include "palladion/ir/resource_fn.h"

#include <filesystem>
#include <memory>
#include <span>

namespace palladion::schema {
struct ScenePackage;
}

namespace palladion::media {

// Of a scene's package and of those that its views show. Null for packages without footage. Opens no file: one that cannot be
// read is said when its first picture is asked for. The packages may go; `blobs` is the store its files lie in (<blobs>/sha256/<2 hex>/<64 hex>).
//
// Frames asked for in about their order are read by one decoder a stretch, a few stretches of a clip side by side, and each
// is kept as it was decoded until some tens of later ones have come: what a renderer's threads ask for ahead of one another
// is there, and who keeps the finished picture is the renderer's.
std::shared_ptr<const ir::PictureSource> openFootage(std::span<const schema::ScenePackage* const>, const std::filesystem::path& blobs);

}  // namespace palladion::media
