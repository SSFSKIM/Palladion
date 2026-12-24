#include "palladion/media/hevc_messages.h"

#include "hevc_syntax.h"

namespace palladion::media {

bool withDisplayMessages(ir::OutputTransform t, std::span<const uint8_t> unit, std::vector<uint8_t>& out) {
    if (t != ir::OutputTransform::Pq) return false;
    size_t end = 0;  // behind the last parameter set: where the next unit's start code begins
    for (size_t at = hevc::nextUnit(unit, 0); at != std::string::npos;) {
        const uint8_t type = hevc::nalType(unit[at]);
        if (hevc::isSlice(type)) break;
        const size_t next = hevc::nextUnit(unit, at);
        if (type >= hevc::kVps && type <= hevc::kPps) {
            end = next == std::string::npos ? unit.size() : next - 3;
            while (end > at && !unit[end - 1]) --end;
        }
        at = next;
    }
    if (!end) return false;
    out.assign(unit.begin(), unit.begin() + ptrdiff_t(end));
    out.insert(out.end(), {0, 0, 0, 1});
    hevc::BitWriter w(out);
    w.u(16, hevc::kPrefixSei << 9 | 1);  // the unit's header: its type, the base layer, no temporal sublayer
    const auto message = [&](uint32_t type, std::span<const uint8_t> payload) {
        w.u(8, type), w.u(8, uint32_t(payload.size()));
        for (const uint8_t b : payload) w.u(8, b);
    };
    message(137, kMasteringDisplay);
    message(144, kLightLevel);
    w.trailing();
    out.insert(out.end(), unit.begin() + ptrdiff_t(end), unit.end());
    return true;
}

}  // namespace palladion::media
