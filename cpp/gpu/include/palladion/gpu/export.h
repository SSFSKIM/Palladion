// Encoder surfaces another API reads (C12 N2, NX5; the plan's "Encoder surfaces"): linear memory in a dedicated
// allocation of its own, exported as an opaque file descriptor. NVENC's consumer imports it into CUDA and registers it
// as a CUDADEVICEPTR (NVENC has no Vulkan input type). Vulkan only; Metal's surfaces are imported from the encoder's
// own pool.
//
// Who holds it when is Surface's (gpu.h), unchanged:
//   * the consumer touches a surface (maps, registers its frame, reads) only after give() on that surface answered
//     true, never on some other frame's completion, and only until released(). give() is refused until the segment that
//     wrote the surface has completed, so nothing is left to wait for on the GPU and no semaphore is exported: the
//     writes were made available to the outside by the graph's HandOff pass (the release to
//     VK_QUEUE_FAMILY_EXTERNAL) and the submission has ended;
//   * the renderer writes it again only after released(), each time whole and written first (rule 7 of
//     pass_graph.h), so its old contents never come back and no transfer back is recorded.
#pragma once

#include "palladion/gpu/gpu.h"

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace palladion::gpu {

// Whether `d` can export surfaces, and which physical device it is (Vulkan's deviceUUID, which CUDA's cuDeviceGetUuid
// answers for the same card).
struct ExportFacts {
    bool surfaces = false;
    std::array<uint8_t, 16> deviceUuid{};
};
ExportFacts exportFacts(Device& d);

// A surface of these planes, each SlotKind::Bytes, under the surface budget. Null exactly when refused: `refused` Wait
// (the budget or the device: whenRoom) or Never, with `what` saying why where no budget or device made it (a device
// that exports nothing, a plane that is a texture or has no bytes).
struct ExportableSurface {
    std::shared_ptr<Surface> surface;
    Refusal refused;
    std::string what;
};
ExportableSurface exportableSurface(Device& d, std::vector<PlaneDesc> planes, std::string label, Lineage retryOf = {});

// The memory of plane `plane` as a file descriptor, a fresh one at each call (vkGetMemoryFdKHR) and the caller's: an
// import that succeeds takes it, and one that fails leaves it to be closed. The plane begins at offset 0 of the
// allocation. fd -1, with `what`, when the surface is not exportable. The importer keeps the memory alive on its side;
// it lets go of it (NVENC unregistered, CUDA's external memory destroyed) before the last reference to the Surface
// goes.
struct ExportedPlane {
    int fd = -1;
    uint64_t allocationBytes = 0;  // the whole allocation, which an import names; at least the plane's bytes
    bool dedicated = true;
    std::string what;
};
ExportedPlane exportFd(Surface& surface, size_t plane);

}  // namespace palladion::gpu
