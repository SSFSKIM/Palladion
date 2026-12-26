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
//  - The layer refuses a dispatch or draw that pushes a null pointer in a field that the entry's code reads, by the pass and
//    the field: a kernel that reads through it reaches memory at zero, which hangs a GPU, and no validation layer tells of
//    it. A field that a kernel tests, or reads under a flag alone, is marked: `[MayBeNull] uint4* overlay;`. On a struct or
//    an array of pointers the mark holds for all inside. A mark takes the check away, so where kernels share a block and only
//    some of them do without the field, those are named: `[MayBeNullIn("csStill csPlain")] uint* varied;`. Say beside a mark
//    what the kernel goes by, a flag's name if it isn't the pointer itself.
module push;

public static const uint kPushBytes = 128;

/// `[MayBeNull]` on a pointer field of a pushed block, or on a struct or array of them: no kernel reads through it where it
/// is null.
[__AttributeUsage(_AttributeTargets.Var)]
public struct MayBeNullAttribute {};

/// The same for these entry points alone, by their names with a space between. A name that the module has no entry of says
/// nothing: a source that is compiled several ways may leave some out.
[__AttributeUsage(_AttributeTargets.Var)]
public struct MayBeNullInAttribute { public string entries; };
