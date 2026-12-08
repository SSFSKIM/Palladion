// Where a pass starts on the GPU, on the clock Device::readTimestamps reads (Metal only: pass_start_mtl.mm, through the
// native seam). Each record() adds a native render pass, with no attachments and one draw, that writes a GPU
// timestamp before its vertex stage begins; nothing orders that pass after earlier work but the RHI itself.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "palladion/rhi/rhi.h"

namespace battery {

using namespace palladion::rhi;

class PassStart {
public:
    explicit PassStart(Device&);  // ok() false off Metal, or with error() saying what failed
    ~PassStart();
    PassStart(const PassStart&) = delete;
    PassStart& operator=(const PassStart&) = delete;
    bool ok() const;
    const std::string& error() const { return error_; }
    // Records the pass; returns its index among the starts recorded since reset(), or ~0u.
    uint32_t record(CommandEncoder*);
    // Once the submissions holding them completed: the starts in ns, 0 for one not written.
    std::vector<uint64_t> read();
    void reset();  // only once no recorded pass is in flight

private:
    struct Impl;
    Impl* impl_;
    std::string error_;
};

}  // namespace battery
