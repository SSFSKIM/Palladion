// A file's bytes, read in place. Empty when it cannot be opened, or is.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <utility>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace palladion::media {

class Mapped {
public:
    Mapped() = default;
    explicit Mapped(const std::string& file) {
        const int fd = ::open(file.c_str(), O_RDONLY | O_CLOEXEC);
        struct stat st{};
        if (fd >= 0 && ::fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0) {
            void* p = ::mmap(nullptr, size_t(st.st_size), PROT_READ, MAP_PRIVATE, fd, 0);
            if (p != MAP_FAILED) bytes_ = {static_cast<const uint8_t*>(p), size_t(st.st_size)};
        }
        if (fd >= 0) ::close(fd);
    }
    ~Mapped() {
        if (!bytes_.empty()) ::munmap(const_cast<uint8_t*>(bytes_.data()), bytes_.size());
    }
    Mapped(Mapped&& o) noexcept : bytes_(std::exchange(o.bytes_, {})) {}
    Mapped& operator=(Mapped&& o) noexcept {
        std::swap(bytes_, o.bytes_);
        return *this;
    }
    std::span<const uint8_t> bytes() const { return bytes_; }

private:
    std::span<const uint8_t> bytes_;
};

}  // namespace palladion::media
