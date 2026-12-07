// The seam a backend-specific pass needs from the Metal 4 backend (root I6: a pass may be implemented per backend).
//
// A native pass is recorded between two rhi passes of one CommandEncoder, on the encoder's own MTL4CommandBuffer.
// It creates its own pipelines, argument tables and pass-local (memoryless) attachments with Metal, and reaches
// everything it shares with the rest of the renderer through rhi objects, whose Metal objects it gets here. What
// it writes into rhi textures and buffers is visible to every later rhi pass under the usual rule, provided that:
//  * it opens every encoder with the backend's consumer barrier (barrierStages() below as the "after" stages);
//  * the backend's own barriers name every stage a native pass can write from. Tile kernels write from
//    MTLStageTile, which is why the backend's writer mask includes it.
// Objective-C++ only; the renderer proper never includes this file.
#pragma once
#import <Metal/Metal.h>

#include "../rhi.h"

namespace rhi::mtl4 {

id<MTLDevice> device(Device*);
id<MTL4Compiler> compiler(Device*);
// Adds a natively created buffer or texture to the residency set the queue uses; it is committed before the next
// submit. Memoryless textures have no allocation and are not added.
void makeResident(Device*, id<MTLAllocation>);
// Counts a native error towards Device::errorCount().
void reportError(Device*, const char* message);

id<MTL4CommandBuffer> commandBuffer(CommandEncoder*);
// Stages of earlier work every pass waits for.
MTLStages barrierStages();

id<MTLTexture> texture(Texture*);
id<MTLBuffer> buffer(Buffer*);
// The GPU address of the group's argument-buffer struct: what the backend puts in argument-table slot <group>.
MTLGPUAddress bindGroupAddress(BindGroup*);
// Library and entry-point name of a module created from the Slang-emitted MSL.
id<MTLLibrary> library(ShaderModule*);
NSString* entryPoint(ShaderModule*);
// Argument-table buffer slot of vertex buffer <slot> (the vertex descriptor of a native pipeline must use it too).
NSUInteger vertexBufferSlot(uint32_t slot);

} // namespace rhi::mtl4
