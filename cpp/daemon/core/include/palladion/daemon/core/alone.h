// A job's work in a process of its own, which is this program started again (owner C2): for work on a file that nobody
// vouches for, which may ask for more time or memory than there is. Such a process ends itself, and the daemon goes on.
#pragma once
#include <span>
#include <string>

#include "palladion/daemon/core/jobs.h"

namespace palladion::daemon {

// How a program is started for it: `program --job-alone NAME`, the request on stdin (write_ask).
inline constexpr const char* kAloneOption = "--job-alone";

// The file of the image this process runs, to start again; empty where it can't be named. On Linux /proc/self/exe is that
// image even if its path has since been replaced; on macOS the path is resolved once, and may by then name another build.
std::string own_image();

// The reply of such a process, which calls `work` (run_alone). Throws the JobError `work` threw there, or one that begins
// with `code` and says what ended the process. Where this image's file is gone (macOS), `work` is done here.
JobReply ask_alone(const JobRequest& q, const std::string& code, JobReply (*work)(const JobRequest&));

// That process: the exit status of a program started with kAloneOption.
int run_alone(const char* job, JobReply (*work)(const JobRequest&));

// A request as bytes, and a reply's: the sizes of the payload (4 bytes, little-endian), of the list of resources (4) and
// of each resource (8), then the payload and the resources.
Bytes ask_head(std::span<const std::uint8_t> payload, std::span<const Bytes> resources);
// The payload, then the resources; empty when the lengths don't add up to what is there.
std::vector<Bytes> read_ask(std::span<const std::uint8_t> in);

bool read_all(int fd, Bytes& out);                          // to the end; false on an error
bool write_all(int fd, std::span<const std::uint8_t> data);  // false on an error

}  // namespace palladion::daemon
