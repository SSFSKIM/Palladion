// The record a top-level structure is built from (gpu.h, InstanceRecord), written by a kernel: the device reads its own
// layout, so a graph sizes the records by DeviceFacts::rays.instanceBytes and its kernel writes each through here.
//   Vulkan: VkAccelerationStructureInstanceKHR, 16 words. Metal: MTLIndirectAccelerationStructureInstanceDescriptor, 18.
module rays;

// Instance `i`, its transform's three rows of four floats already in place at its record's first words
// (instanceRecord). `flags`: gpu.h's instanceFlags, in the upper 8 bits. `structure`: what PassEncoder::references wrote.
public uint* instanceRecord(uint* records, uint i) {
    __target_switch {
    case spirv: return records + 16 * i;
    case metal: return records + 18 * i;
    }
}
public void finishInstance(uint* record, uint indexAndMask, uint flags, uint64_t structure) {
    __target_switch {
    case spirv:
        record[12] = indexAndMask;
        record[13] = flags & 0xFF000000u;
        record[14] = uint(structure);
        record[15] = uint(structure >> 32);
        return;
    case metal:
        record[12] = flags >> 24;  // the options' bits are Vulkan's flags'
        record[13] = indexAndMask >> 24;
        record[14] = 0;
        record[15] = indexAndMask & 0xFFFFFFu;
        record[16] = uint(structure);
        record[17] = uint(structure >> 32);
        return;
    }
}
