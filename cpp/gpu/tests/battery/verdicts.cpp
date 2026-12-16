#include "verdicts.h"

#include <cstdio>

namespace palladion::gpu::battery {

bool deviceDetects(const ArmCounts& a) {
    if (!a.trials) return false;
    return a.earlierList ? a.pair + a.seeds + a.constructed > 0 : a.seeds > 0;
}

const char* armWitness(const ArmCounts& a) { return a.earlierList ? kEarlierListWitness : kInListWitness; }

Carrier carrier(const ArmCounts& a, bool witnessStood) {
    return deviceDetects(a) ? Carrier::Device : witnessStood ? Carrier::Witness : Carrier::None;
}

std::string armLine(const ArmCounts& a, Carrier c, const std::string& executor, const std::string& adapter,
                    const std::string& driver) {
    char counts[160];
    if (!a.trials)
        std::snprintf(counts, sizeof counts, "pair -, seeds -, constructed -, fresh -");
    else if (a.earlierList)
        std::snprintf(counts, sizeof counts, "pair %u of %u, seeds %u of %u, constructed %u of %u, fresh %u of %u",
                      a.pair, a.runs, a.seeds, a.n, a.constructed, a.k, a.fresh, a.n);
    else
        std::snprintf(counts, sizeof counts, "pair %u of %u, seeds %u of %u, constructed -, fresh -", a.pair, a.runs,
                      a.seeds, a.n);
    return std::string("[gpu-battery] mutation-arm ") + (a.earlierList ? "earlier-list" : "in-list") +
           ": carried by " + (c == Carrier::Device ? "device" : "witness") + "; " + counts + "; " + executor + " (" +
           adapter + ", driver " + driver + ")";
}

// The plan's L40S row. A backend that reports the cache it opened with (Vulkan) is held to the file: present and
// non-empty after the first process, loaded and accepted by the second and third (the reloaded cache holding more than
// its header). Then hits with no misses, or, where
// the driver reports no application-cache hit in any process while the file was accepted, a reported skip that names
// the driver times beside it (a driver serving the file without setting the hit bit is told from one ignoring it by
// those times); that is the only skip there, taken after the acceptance check. A backend that reports none (Metal, the
// trace device) keeps the rule it had, its no-feedback skip included.
CacheVerdict cacheVerdict(const std::array<CacheProcess, 4>& p) {
    CacheVerdict v;
    if (p[3].hits != 0) v.failures.push_back("a process with the cache off found pipelines in it");
    const bool reported = p[0].initialReported && p[1].initialReported && p[2].initialReported;
    if (reported) {
        if (p[0].dirFiles == 0 || p[0].dirBytes == 0)
            v.failures.push_back("no cache file, or an empty one, after the first process (" +
                                 std::to_string(p[0].dirFiles) + " file(s), " + std::to_string(p[0].dirBytes) +
                                 " bytes)");
        for (int i : {1, 2}) {
            const std::string who = i == 1 ? "the second process" : "the third process";
            const CacheProcess& c = p[size_t(i)];
            if (c.initialBytes == 0)
                v.failures.push_back(who + " loaded no cache file");
            else if (!c.initialAccepted || c.initialHeldBytes <= kVulkanPipelineCacheHeaderBytes)
                // Refused: the driver failed the creation, or made the cache and kept none of the data (its header
                // alone), which the creation's success does not show.
                v.failures.push_back(who + "'s driver refused the cache file: held " +
                                     std::to_string(c.initialHeldBytes) + " bytes of " +
                                     std::to_string(c.initialBytes) + " loaded (it started empty)");
        }
        if (!v.failures.empty()) return v;
    }
    // Metal's alone: the earlier no-feedback skip. On Vulkan the one skip is the one below, which no feedback at all
    // also takes.
    if (!reported && p[0].hits + p[0].misses + p[1].hits + p[1].misses == 0) {
        v.skip = "the driver reports no pipeline creation feedback (VK_PIPELINE_CREATION_FEEDBACK_VALID_BIT)";
        return v;
    }
    if (reported && p[0].hits + p[1].hits + p[2].hits == 0) {
        char why[256];
        std::snprintf(why, sizeof why,
                      "the driver reports no application-cache hits; loaded %llu bytes; driver time p1 %.2f ms, "
                      "cache-off %.2f ms, p2 %.2f ms",
                      (unsigned long long)p[1].initialBytes, p[0].driverMs, p[3].driverMs, p[1].driverMs);
        v.skip = why;
        return v;
    }
    if (p[0].misses == 0) v.failures.push_back("the first process missed nothing");
    if (p[1].hits == 0) v.failures.push_back("the second process found nothing the first one cached");
    if (p[1].misses != 0) v.failures.push_back("the second process missed");
    if (p[2].hits != p[1].hits)
        v.failures.push_back("the third process found fewer than the second: a hit did not survive the rewrite");
    if (p[2].misses != 0) v.failures.push_back("the third process missed");
    return v;
}

}  // namespace palladion::gpu::battery
