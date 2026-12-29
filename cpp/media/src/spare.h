// Memory of the size of a picture, used again: a system gives such a piece anew each time, page by page and cleared, which
// costs as much as making the picture that goes into it. Internal to cpp/media.
#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

namespace palladion::media {

class Spare {
public:
    using Bytes = std::vector<uint8_t>;
    explicit Spare(size_t kept) : all_(std::make_shared<All>()) { all_->kept = kept; }
    // `n` bytes, whatever they held before. They come back when the last who has them lets go; that may be after this has gone.
    std::shared_ptr<Bytes> take(size_t n) {
        std::unique_ptr<Bytes> b;
        {
            std::lock_guard lock(all_->mutex);
            if (!all_->free.empty()) b = std::move(all_->free.back()), all_->free.pop_back();
        }
        if (!b) b = std::make_unique<Bytes>();
        b->resize(n);
        return {b.release(), [all = all_](Bytes* p) {
                    std::unique_ptr<Bytes> back(p);
                    std::lock_guard lock(all->mutex);
                    if (all->free.size() < all->kept) all->free.push_back(std::move(back));
                }};
    }

private:
    struct All {
        std::mutex mutex;
        size_t kept = 0;
        std::vector<std::unique_ptr<Bytes>> free;
    };
    std::shared_ptr<All> all_;
};

}  // namespace palladion::media
