// The layer's table (gpu.h, TableIndex; the plan's residue 11): the long-lived name of a resident texture is its
// TableIndex, on both backends, and a kernel turns one into the texture's DescriptorHandle here. On Vulkan the index is
// the descriptor index in the global table (set 0, binding 2), so the handle is made from it; on Metal the device keeps
// the textures' resource ids in a table in memory, and the handle is read from it. `table` is Device::tableAddress()
// (0 on Vulkan), passed in the pushed block.
module table;

public typealias TableIndex = uint;

public DescriptorHandle<T> tableHandle<T : IOpaqueDescriptor>(uint64_t table, TableIndex index) {
    __target_switch {
    case spirv: return DescriptorHandle<T>(uint2(index, 0));
    case metal: return ((DescriptorHandle<T>*)table)[index];
    }
}
