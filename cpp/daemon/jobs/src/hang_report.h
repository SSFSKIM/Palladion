// Where a build stage says that a call it is in will not end (typeset_call.h's typeset): a job sets
// it up with its request's `hung`, and the stages below take no part.
#pragma once
#include <functional>
#include <string>

namespace palladion::daemon::jobs::detail {

/// Gives this thread's typeset calls somewhere to report to (JobRequest::hung), for its lifetime. A null
/// `report` is none: the calls are then unbounded, as they are outside the daemon.
class HangReport {
 public:
  explicit HangReport(const std::function<void(std::string)>* report);
  ~HangReport();
  HangReport(const HangReport&) = delete;
  HangReport& operator=(const HangReport&) = delete;

 private:
  const std::function<void(std::string)>* before_;
};

}  // namespace palladion::daemon::jobs::detail
