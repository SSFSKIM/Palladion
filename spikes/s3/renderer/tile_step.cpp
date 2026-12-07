// Backends without a tile-memory pass: the Apple tile techniques do not exist there (renderer/tile_step.h).
#include "tile_step.h"

#include <cstdio>

#if !S3_METAL
namespace s3 {
std::unique_ptr<TileStep> createTileStep(rhi::Device*, const TileStepDesc&) {
    fprintf(stderr, "[tile step] the tile-memory techniques exist on the Metal 4 backend only\n");
    return nullptr;
}
} // namespace s3
#endif
