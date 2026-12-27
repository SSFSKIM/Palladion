// The record a top-level structure is built from (gpu.h, InstanceRecord), written by a kernel: each device reads its own
// layout, so a graph sizes the records by DeviceFacts::rays.instanceBytes and its kernel writes each through here.
//   Vulkan: VkAccelerationStructureInstanceKHR, 16 words. Metal: MTLIndirectAccelerationStructureInstanceDescriptor, 18.
module rays;

// Instance `i` of `records`. `rows`: its transform's three rows of four floats, as bits. `indexAndMask`: its index, and
// its mask in the upper 8 bits. `flags`: gpu.h's instanceFlags in the upper 8 bits; the rest is passed over.
// `structure`: what PassEncoder::references wrote. `word`: 24 bits that a kernel which meets the instance reads back
// (candidateWord), of which a Mac keeps the upper 8.
public void writeInstance(uint* records, uint i, uint* rows, uint indexAndMask, uint flags, uint64_t structure) {
    uint words[12];
    for (uint k = 0; k < 12; ++k) words[k] = rows[k];
    writeInstance(records, i, words, indexAndMask, flags, structure);
}
public void writeInstance(uint* records, uint i, uint rows[12], uint indexAndMask, uint flags, uint64_t structure, uint word = 0) {
    __target_switch {
    case spirv: {
        uint* to = records + 16 * i;
        for (uint k = 0; k < 12; ++k) to[k] = rows[k];
        to[12] = indexAndMask;
        to[13] = flags & 0xFF000000u | word;  // where a pipeline would have the offset of a hit's shader
        to[14] = uint(structure);
        to[15] = uint(structure >> 32);
        return;
    }
    case metal: {
        uint* to = records + 18 * i;
        for (uint k = 0; k < 12; ++k) to[k] = rows[4 * (k % 3) + k / 3];  // by columns
        to[12] = flags >> 24;  // the options' bits are Vulkan's flags'
        to[13] = indexAndMask >> 24;
        to[14] = 0;
        to[15] = indexAndMask & 0xFFFFFFu | (word & 0xFF0000u) << 8;
        to[16] = uint(structure);
        to[17] = uint(structure >> 32);
        return;
    }
    }
}

// What a hit's instance was written with. Ask for its index by these where a structure may hold words, never by InstanceID().
public extension<let F : RAY_FLAG> RayQuery<F> {
    [ForceInline] public uint candidateIndex() { __target_switch { case metal: return CandidateInstanceID() & 0xFFFFFFu; default: return CandidateInstanceID(); } }
    [ForceInline] public uint candidateWord() { __target_switch { case metal: return CandidateInstanceID() >> 24 << 16; default: return CandidateInstanceContributionToHitGroupIndex(); } }
    [ForceInline] public uint committedIndex() { __target_switch { case metal: return CommittedInstanceID() & 0xFFFFFFu; default: return CommittedInstanceID(); } }
}

// One that no ray meets, in place of a thing that is not there. `absent`: DeviceFacts::rays.absentInstances: the device leaves
// one without a structure out of the build. Another takes it as an instance of `structure` a millionth in size, `at` a place
// among the others'.
public void writeNoInstance(uint* records, uint i, float3 at, uint64_t structure, bool absent) {
    uint rows[12];
    for (uint k = 0; k < 12; ++k) rows[k] = asuint(k % 5 == 0 ? 1e-6 : k % 4 == 3 ? at[k / 4] : 0.0);
    __target_switch {
    case spirv:
        writeInstance(records, i, rows, absent ? 0u : 0xFF000000u, 0, absent ? 0 : structure);
        return;
    case metal:
        writeInstance(records, i, rows, 0, 0, structure);
        return;
    }
}
