// What a picture is called that a package has as a file (resources.fbs ImageData.file). Evaluation names it so in a frame's
// description, and with that in its key; whoever reads the file knows it by the same name (cpp/media/pictures.h).
#pragma once

#include <cstdint>

#include "palladion/ir/hash.h"

namespace palladion::ir {

/// Raise it when other pixels are read from some file than before, by another library or by its settings
/// (rust/palladion_vector/src/svg/pixels.rs, whose tests hold the pixels of a file of each kind): then no frame that was kept
/// with the old ones is found.
inline constexpr std::uint32_t kPictureReader = 1;

/// `resource`: the hash of its ImageData, which names the file by its digest, and the part of it.
Hash picture_file_name(const Hash& resource, std::uint32_t reader = kPictureReader);

}  // namespace palladion::ir
