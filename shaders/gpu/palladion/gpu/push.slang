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

/// `[RelaxedMath]` on an entry point: on Metal it is compiled with relaxed math, with the functions that only such entries
/// reach. On Vulkan it changes nothing. Without the mark an entry is safe, as IEEE 754 has it, which is the default because
/// only its author knows what its numbers are for; and safe costs: on an M2 Pro the pass that lights a view takes 1.1 to 2.1
/// times as long, nearly all of it in divisions.
///
/// What relaxed math allows here: a division may be a product with an approximate reciprocal, a square root, a power or a sine
/// may be approximate, and the sign of a zero may be lost. What it doesn't: sums and products keep their order and each is
/// rounded by itself, as under NO_CONTRACT, and NaN and infinity keep their meaning.
///
/// Mark an entry whose numbers end as light or colour in a picture, once its pictures have been compared: no pixel changes by
/// more than one code of 255. Don't mark one
///  - whose numbers are compared with another kernel's, or with the raster's: positions and depths, a fused form and the chain
///    it replaces (the registry refuses such a form);
///  - whose results are counts, indices, addresses, hashes, or whether a sample is covered;
///  - that a C++ text or a test has to agree with bit for bit.
/// A part of a marked entry that has to be exact, one that corrects its own rounding, say, is written with `precise` in a
/// function of its own that isn't [ForceInline]: the shader tool leaves every function that has a `precise` in it safe, its own
/// or a [ForceInline] helper's, with what it calls. So is each function that an unmarked entry of the module reaches too.
[__AttributeUsage(_AttributeTargets.Function)]
public struct RelaxedMathAttribute {};

/// The same mark with exceptions, each the names of functions with a space between.
/// `precise_too`: relaxed although they have a `precise` in them. Some `precise` is there only so that two kernels give equal
/// bits on Vulkan (common/palladion/mirrored.slang), and it holds back the whole function it was inlined into.
/// `kept`: safe, with what they call, although they have none: what decides whether a sample is covered, inside a kernel that
/// shades. The tool refuses a name that fits no such function.
[__AttributeUsage(_AttributeTargets.Function)]
public struct RelaxedMathWhereAttribute { public string precise_too; public string kept; };
