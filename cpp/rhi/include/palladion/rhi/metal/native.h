// The native seam of the Metal 4 backend (C1 FD7): what a pass written against Metal 4 itself needs from the RHI.
// Objective-C++ only; a pass reaches it through CommandEncoder::beginNativePass and nothing else.
//
// A native pass records on its encoder's own MTL4CommandBuffer, between interface passes. It creates its own
// pipelines, argument tables and pass-local (memoryless) attachments with Metal, and reaches everything it shares with
// the rest of the renderer (textures, buffers, bind groups, shader modules) through RHI objects, whose Metal objects it
// gets here. Synchronisation comes from its declaration (NativePassDesc), as for an interface pass:
//  * every encoder it opens begins with beginEncoder(), which encodes the consumer barrier the declaration derived (a
//    Metal 4 queue barrier gates only the encoder it is encoded on);
//  * the backend's barriers after it wait for every stage it declared, MTLStageTile included (S3 F9: a tile kernel
//    writes from the tile stage, so the writer stages include it);
//  * inside the pass, ordering between its own encoders is its own business.
// What it creates and the GPU uses must be resident (makeResident) and released only after that use (releaseLater).
// Errors it detects count towards Device::errorCount (reportError).
// Autorelease pools: the native code's own pool covers its direct Metal calls, in its pass or outside it (creating its
// pipelines), and its calls of the accessors here, which return their object autoreleased to a caller compiled
// without ARC, as a Metal getter does. The backend's pools cover only the backend's own work.
#pragma once
#import <Metal/Metal.h>

#include "palladion/rhi/rhi.h"

namespace palladion::rhi::metal {

id<MTLDevice> device(Device&);
id<MTL4Compiler> compiler(Device&);
// The queue every submission goes to (Queue::Main and Queue::Copy alike). A wait encoded on it (waitForEvent) holds
// every later submission: the conformance battery gates a producer's frame on the CPU with it.
id<MTL4CommandQueue> queue(Device&);

id<MTLTexture> texture(Texture*);  // the texture, or the view
id<MTLBuffer> buffer(Buffer*);
// The GPU address of the group's argument-buffer struct: what the backend puts in argument-table buffer slot <group>.
MTLGPUAddress bindGroupAddress(BindGroup*);
// The library holding a module's entry point (one per module, or per entry point on the SPIRV-Cross route).
id<MTLLibrary> library(ShaderModule*, const char* entryPoint);
// The argument-table buffer slot of vertex buffer <slot> (a native pipeline's vertex descriptor uses it too).
NSUInteger vertexBufferSlot(uint32_t slot);

// The open native pass's command buffer (nil once it has ended).
id<MTL4CommandBuffer> commandBuffer(NativePass*);
// Encodes the pass's consumer barrier on an encoder it has just opened, before any command.
void beginEncoder(NativePass*, id<MTL4CommandEncoder>);

// Adds an allocation the pass created to the queue's residency set (committed at the next submit). Memoryless
// textures have no allocation and need none.
void makeResident(Device&, id<MTLAllocation>);
// Releases `object` and takes `allocation` out of the residency set once every submission made so far has completed
// (either may be nil).
void releaseLater(Device&, id<MTLAllocation> allocation, id object);
// Counts an error towards Device::errorCount.
void reportError(Device&, const char* message);

}  // namespace palladion::rhi::metal
