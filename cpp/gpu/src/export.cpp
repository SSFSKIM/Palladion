// Encoder surfaces another API reads (export.h).
#include "palladion/gpu/export.h"

#include "core.h"

#include <utility>

namespace palladion::gpu {

ExportFacts exportFacts(Device& d) { return detail::backendOf(d).exportFacts(); }

ExportableSurface exportableSurface(Device& d, std::vector<PlaneDesc> planes, std::string label, Lineage retryOf) {
    ExportableSurface out;
    if (!exportFacts(d).surfaces) out.what = "surface '" + label + "': this device exports no memory";
    else if (planes.empty()) out.what = "surface '" + label + "' has no planes";
    for (size_t i = 0; i < planes.size() && out.what.empty(); ++i)
        if (planes[i].kind != SlotKind::Bytes || !planes[i].bytes)
            out.what = "surface '" + label + "' plane " + std::to_string(i) + ": only linear memory is exported, and " +
                       (planes[i].kind == SlotKind::Bytes ? "it has no bytes" : "it is a texture");
    if (!out.what.empty()) {
        out.refused = detail::neverRefusal();
        return out;
    }
    detail::SurfaceAnswer a = detail::coreOf(d).makeSurface(std::move(planes), std::move(label), retryOf);
    out.surface = std::move(a.surface), out.refused = std::move(a.refused), out.what = std::move(a.what);
    return out;
}

ExportedPlane exportFd(Surface& surface, size_t plane) { return detail::exportPlane(surface, plane); }

}  // namespace palladion::gpu
