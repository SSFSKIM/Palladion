// The pushed block's conventions (gpu.h, kPushBytes). A pass's parameters reach its kernels as one pushed block:
//
//     struct MyPush { Root* root; uint count; DescriptorHandle<Texture2D<float4>> image; ... };
//     [[vk::push_constant]] ConstantBuffer<MyPush> gPush;
//
//  - At most kPushBytes (128) on every class: Vulkan's guaranteed maxPushConstantsSize. The shader tool refuses more.
//  - Its first field is by convention the pass's root pointer (PassEncoder::address of the use that names its data);
//    a kPassNoAddress pass has all 128 bytes for values and handles, and holds no pointer.
//  - Pointers and handles are 8 bytes and 8-aligned; the tool refuses a struct whose offsets, strides or size differ
//    between SPIR-V and Metal, following every pointer. A struct's DescriptorHandle fields come after all its other
//    fields: Metal's reflection gives the fields after a handle no true offset, so the tool refuses them.
//  - A module may declare several pushed blocks; an entry point reads one (on Metal the layer binds the block's bytes
//    at every buffer index the entry takes, so the one it reads is bound whichever it is).
//  - No vertex buffers, bind groups or samplers' layouts: vertices are pulled through pointers, textures through
//    DescriptorHandle values (PassEncoder::handle, Pin::handle) or a TableIndex (table.slang).
module push;

public static const uint kPushBytes = 128;
