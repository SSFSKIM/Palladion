#include "palladion/gpu/kept_pipeline.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <system_error>

#include "cache_file.h"

namespace palladion::gpu {
namespace {

void markUsed(const std::string& path) {
    std::error_code ec;
    const auto now = std::filesystem::file_time_type::clock::now();
    if (now - std::filesystem::last_write_time(path, ec) > std::chrono::hours(1) && !ec) std::filesystem::last_write_time(path, now, ec);
}

VkPipelineCache cacheOf(VkDevice dev, std::span<const char> data) {
    VkPipelineCacheCreateInfo pci{};
    pci.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
    pci.initialDataSize = data.size(), pci.pInitialData = data.empty() ? nullptr : data.data();
    VkPipelineCache cache = VK_NULL_HANDLE;
    return vkCreatePipelineCache(dev, &pci, nullptr, &cache) == VK_SUCCESS ? cache : VK_NULL_HANDLE;
}

// The data of a pipeline that a folder's dictionary came with, as the driver gave it: for the process whole, since the others
// are packed beside it (lessShared).
struct Seed {
    uint32_t dictionary = 0;
    std::vector<char> data;
};

// What the driver of this process packs with, and the folders' seeds as far as they were read.
struct Shared {
    std::mutex m;
    uint32_t dictionary = 0;  // 0: none yet
    std::map<std::string, std::shared_ptr<const Seed>> seeds;

    static Shared& of() {
        static Shared s;
        return s;
    }
    static std::string pathOf(const std::string& folder) { return folder + "/dictionary.seed"; }
    // The folder's seed, and the driver has it if it had none. Null: nobody has left one yet.
    std::shared_ptr<const Seed> seed(VkDevice dev, const std::string& folder) {
        const std::lock_guard l(m);
        std::shared_ptr<const Seed>& s = seeds[folder];
        if (!s) {
            if (std::error_code ec; !std::filesystem::exists(pathOf(folder), ec)) return nullptr;
            auto read = std::make_shared<Seed>();
            bool damaged = false;
            read->data = detail::readCacheFile(pathOf(folder), &damaged);
            read->dictionary = detail::dictionaryOf(read->data);
            if (!read->dictionary) {
                // One that is damaged, or whole and has no dictionary, makes way for another. One that couldn't be read just now stays:
                // all that the folder has is packed beside it.
                if (damaged || !read->data.empty()) std::remove(pathOf(folder).c_str());
                return nullptr;
            }
            s = std::move(read), markUsed(pathOf(folder));
            if (!dictionary)
                if (const VkPipelineCache c = cacheOf(dev, s->data)) dictionary = s->dictionary, vkDestroyPipelineCache(dev, c, nullptr);
        }
        return s;
    }
    // The driver has just packed `data`, by a dictionary: whether the folder's is that one, or this data has become its seed.
    bool shares(VkDevice dev, const std::string& folder, const std::vector<char>& data) {
        const uint32_t its = detail::dictionaryOf(data);
        {
            const std::lock_guard l(m);
            dictionary = its;
        }
        std::shared_ptr<const Seed> s = seed(dev, folder);
        if (!s) detail::writeCacheFile(pathOf(folder), data, true), s = seed(dev, folder);  // another process may have been first
        return s && s->dictionary == its;
    }
    bool has(uint32_t its) {
        const std::lock_guard l(m);
        return dictionary == its;
    }
};

}  // namespace

std::string keptFolder(const std::string& under, const VkPhysicalDeviceProperties& props) {
    char uuid[2 * VK_UUID_SIZE + 1];
    for (int i = 0; i < int(VK_UUID_SIZE); ++i) std::snprintf(uuid + 2 * i, 3, "%02x", props.pipelineCacheUUID[i]);
    // Not "vulkan-", which was the name while each process packed by a dictionary of its own.
    std::string dir = under + "/shared-" + std::to_string(props.vendorID) + "-" + std::to_string(props.deviceID) + "-" + uuid;
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return ec ? std::string() : dir;
}

KeptPipeline::KeptPipeline(VkDevice dev, const std::string& folder, std::span<const uint8_t> code, const std::string& what,
                           VkPipelineCache otherwise)
    : dev_(dev), cache_(otherwise), folder_(folder) {
    if (folder.empty()) return;
    path_ = folder + "/" + detail::cacheNameOf(code, what) + ".bin";
    Shared& shared = Shared::of();
    const std::shared_ptr<const Seed> seed = shared.seed(dev_, folder);
    found_ = detail::readCacheFile(path_);
    if (const uint32_t by = detail::sharedBy(found_))
        found_ = seed && seed->dictionary == by && shared.has(by) ? detail::withShared(found_, seed->data) : std::vector<char>();
    cache_ = cacheOf(dev_, found_);
    if (!cache_) cache_ = cacheOf(dev_, {});  // a stale or foreign file: start empty
    if (cache_ && !found_.empty()) vkGetPipelineCacheData(dev_, cache_, &held_, nullptr);
}

KeptPipeline::~KeptPipeline() {
    if (!path_.empty()) vkDestroyPipelineCache(dev_, cache_, nullptr);
}

// A driver may succeed on data it finds incompatible and start empty all the same: then it holds its header alone.
bool KeptPipeline::refused() const { return !found_.empty() && held_ <= sizeof(VkPipelineCacheHeaderVersionOne); }

void KeptPipeline::made() const {
    size_t size = 0;
    if (path_.empty() || !cache_ || vkGetPipelineCacheData(dev_, cache_, &size, nullptr) != VK_SUCCESS ||
        size <= sizeof(VkPipelineCacheHeaderVersionOne))
        return;
    std::vector<char> data(size);
    if (vkGetPipelineCacheData(dev_, cache_, &size, data.data()) != VK_SUCCESS) return;
    data.resize(size);
    if (data == found_) return markUsed(path_);
    if (detail::dictionaryOf(data)) {
        if (!Shared::of().shares(dev_, folder_, data)) return;  // the next process compiles it, and keeps it
        const std::shared_ptr<const Seed> seed = Shared::of().seed(dev_, folder_);
        data = detail::lessShared(data, seed->data, seed->dictionary);
        if (data.empty()) return;
    }
    detail::writeCacheFile(path_, data);
}

}  // namespace palladion::gpu
