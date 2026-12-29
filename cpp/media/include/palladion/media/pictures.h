// The pictures that a package names as files (resources.fbs ImageData.file), as a renderer asks for them.
#pragma once

#include "palladion/ir/blobs.h"
#include "palladion/ir/container.h"
#include "palladion/ir/resource_fn.h"

#include <memory>
#include <span>
#include <string>
#include <vector>

namespace palladion::media {

// A file that a package names for pictures, and what an error calls it: `"boat.png" (scene.py:12)`.
struct PictureFile {
    ir::Hash sha256;
    std::string said;
};
// Each once, in the order of the nodes that show them.
std::vector<PictureFile> pictureFiles(const ir::Container&);

// Those pictures of a scene's package, and of those that its views show, that are files, by their names (ir/picture_file.h), and what `others` has. All files are looked for at
// once: std::runtime_error, naming the picture and its line, where `blobs` has one not, or is null and there are some. Each is read by who
// asks for it first, on its own thread; who asks meanwhile waits. The last read stay for a while, since a renderer comes back for one, for
// what of it is clear and then for its copies, and since the parts of one sheet are mostly shown together: a file is read once for them. Where one is
// asked for and the one before it was, the next few are read ahead. `most`: the bytes that stay, enough for some frames' pictures at 4K and the next ones.
std::shared_ptr<const ir::PictureSource> openPictures(std::span<const ir::Container* const> packages, std::shared_ptr<const ir::Blobs> blobs, std::shared_ptr<const ir::PictureSource> others = nullptr,
                                                      size_t most = size_t(512) << 20);

// The store that a program finds without being told of one: $PALLADION_BLOB_ROOT, or $PALLADION_HOME/blobs with that directory's default.
// For tools: who draws films has the daemon's, which holds a file to its name.
std::shared_ptr<const ir::Blobs> usualBlobs();

}  // namespace palladion::media
