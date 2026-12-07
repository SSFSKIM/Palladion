// The Apple tile-memory step: exact transparency with fragment lists kept in tile memory, and optionally the opaque
// pass, the correlated 3D resolve and the per-sample Screen composite in the same render pass, whose multisampled
// attachments are then memoryless. This header is what the renderer sees: rhi objects in, rhi objects out. The one
// implementation is renderer/metal/tile_step_mtl4.mm (root I6: a pass implemented per backend, in the backend's own
// shading language where Slang cannot express it); on other backends createTileStep returns null.
//
// Tile layout, per sample (implicit imageblock: the pass's colour attachments read back by framebuffer fetch):
//   up to K fragments of 16 bytes (depth, key = draw id << 16 | sub-id, colour as four halves), the number of
//   fragments that arrived, and the head of the sample's overflow list. A fragment that arrives when the K slots
//   are taken goes to the overflow list in device memory, a chain of blocks of `blockFragments` fragments each
//   (4 + 16 * blockFragments bytes). The resolve gathers the slots and the list and sorts them by
//   (depth, draw id, sub-id), so the result does not depend on which fragments happened to stay in the tile.
#pragma once
#include "rhi/rhi.h"
#include "w3d_format.h"

#include <memory>
#include <string>

namespace app { class ShaderLib; }

namespace s3 {

enum class TileMode {
    Store,      // transparency only: writes the multisampled accumulation targets every technique writes (K <= 5, default 2)
    Resolve,    // opaque + transparency + 3D resolve in one pass; stores the resolved representation (K <= 7, default 1)
    Composite,  // the same + the Screen composite and the shutter accumulation in the pass (K <= 7, default 1)
};

struct TileStepDesc {
    TileMode mode = TileMode::Store;
    uint32_t width = 0, height = 0;
    uint32_t k = 0;                    // fragments per sample kept in the tile; 0 = the mode's default (2 or 1)
    uint32_t blockFragments = 1;       // fragments per overflow block, 1..8 (1 = a plain linked list)
    uint32_t stripes = 64;             // allocation stripes of the overflow pool, 1..256
    bool nearestInTile = false;        // eviction policy: false = the first K to arrive stay; true = the nearest K stay
    bool writeResolved = true;         // Composite: also write resolvedOW / resolvedS / edgeIndex and the unresolved store
    float background[3] = {0, 0, 0};
    const w3d::DisplayList* list = nullptr;
    app::ShaderLib* shaders = nullptr; // for vsMesh (Slang) and the Slang-emitted text of tile_shared.slang
    std::string sharedMslPath;         // <shader dir>/metal/fsTileShared.metal

    rhi::Buffer *vertices = nullptr, *indices = nullptr;
    // Overflow blocks. The pool is `stripes` equal stripes of nodeCapacity / stripes blocks; a 16x16 screen tile
    // allocates from one stripe, neighbouring tiles from different ones. nodeCounter is 64 bytes per stripe: word
    // 16 i = blocks requested from stripe i (more than the stripe holds = the pool was too small).
    rhi::Buffer *nodes = nullptr, *nodeCounter = nullptr;
    uint32_t nodeCapacity = 0;         // in blocks (the first block of a stripe is never used)
    // Store: inputs and outputs are the first-round multisampled targets.
    rhi::Texture *opaqueDepth = nullptr, *accScene = nullptr, *accDisplay = nullptr, *frontKey = nullptr;
    // Resolve / Composite: single-sample outputs (kTexStorage) and the unresolved-sample store.
    rhi::Texture *resolvedOW = nullptr, *resolvedS = nullptr, *edgeIndex = nullptr, *entity = nullptr;
    rhi::Buffer *edgeCounter = nullptr, *edgeSamples = nullptr;
    uint32_t edgeCapacity = 0;
    rhi::Buffer* stats = nullptr;      // [0] = max fragments on one sample (atomic max), 16 bytes
    // Composite: the overlay and the shutter accumulators.
    rhi::Texture *overlayColor = nullptr, *overlaySamples = nullptr;
    rhi::Buffer *accumOW = nullptr, *accumS = nullptr;
};

class TileStep {
public:
    virtual ~TileStep() = default;
    // Records the step's render pass for horizontal band `band` of `bandCount` (a power of two, at most 64) on the
    // encoder, between two rhi passes. `scene` is the step's scene bind group. The caller clears nodeCounter first.
    virtual void encode(rhi::CommandEncoder*, rhi::BindGroup* scene, uint32_t band, uint32_t bandCount) = 0;
    virtual uint32_t k() const = 0;
    virtual uint32_t tileWidth() const = 0;
    virtual uint32_t tileHeight() const = 0;
    virtual uint32_t bytesPerSample() const = 0;
};

// Null (with a message on stderr) when the device has no tile-memory pass or a pipeline is rejected.
std::unique_ptr<TileStep> createTileStep(rhi::Device*, const TileStepDesc&);

} // namespace s3
