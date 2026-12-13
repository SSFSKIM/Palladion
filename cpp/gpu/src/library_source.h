// Testing (testkit::useMetallib; the metallib measurement, not for rendering): where a module's library comes from on
// a device whose backend makes libraries (Metal). Its text, unless a test handed in the bytes of a metallib for the
// module before its source was chosen. One per backend, so per device; any thread.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace palladion::gpu::detail {

class LibrarySources {
public:
    enum class Source : uint8_t {
        None,  // not chosen: no pipeline of the module asked for yet, or a backend with no libraries (Vulkan)
        Text,  // its Metal text, compiled
        Data,  // the bytes handed in, loaded
    };

    // The test hands in a metallib for `module`. Refused, false with `why` naming the module, when the bytes are empty
    // or the module's source was already chosen on this device (a later handing-in would change nothing). Bytes handed
    // in again before the choice replace the earlier ones.
    bool give(const std::string& module, std::vector<uint8_t> bytes, std::string& why) {
        if (bytes.empty()) {
            why = "metallib for module '" + module + "': no bytes";
            return false;
        }
        std::lock_guard<std::mutex> l(m_);
        if (auto it = chosen_.find(module); it != chosen_.end()) {
            why = "metallib for module '" + module + "' refused: the device already made its library from its " +
                  (it->second == Source::Data ? "metallib" : "text") +
                  " (bytes must be handed in before the module's first pipeline)";
            return false;
        }
        given_[module] = std::make_shared<const std::vector<uint8_t>>(std::move(bytes));
        return true;
    }

    // The backend, as it makes the module's library: the bytes to load, or null to compile its text. The source is
    // fixed from the first call on, so a maker that asks again (after a failed load or compile) gets the same answer:
    // a failed load never falls back to the text.
    std::shared_ptr<const std::vector<uint8_t>> choose(const std::string& module) {
        std::lock_guard<std::mutex> l(m_);
        auto it = given_.find(module);
        std::shared_ptr<const std::vector<uint8_t>> bytes = it == given_.end() ? nullptr : it->second;
        chosen_.try_emplace(module, bytes ? Source::Data : Source::Text);
        return bytes;
    }

    Source source(const std::string& module) const {
        std::lock_guard<std::mutex> l(m_);
        auto it = chosen_.find(module);
        return it == chosen_.end() ? Source::None : it->second;
    }

private:
    mutable std::mutex m_;
    std::map<std::string, std::shared_ptr<const std::vector<uint8_t>>> given_;
    std::map<std::string, Source> chosen_;
};

}  // namespace palladion::gpu::detail
