// A job's diagnostics as the lines an author reads.
#pragma once

#include <string>
#include <vector>

namespace palladion::daemon::cli {

/// `diagnostics`, a JSON object each, as `file:line: severity CODE: message (fix)`. Those that differ only in the number of
/// their node are one cause: it is said once, at the first one's line, with how many others there are and where. The Python
/// client says the same (python/palladion/runner, `lines_of`), and a report keeps every one.
std::vector<std::string> lines_of(const std::vector<std::string>& diagnostics);

}  // namespace palladion::daemon::cli
