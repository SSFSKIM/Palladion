#include "palladion/daemon/core/jobs.h"

#include <atomic>

namespace palladion::daemon {
namespace {

std::vector<JobRegistrar>& registrars() {
  static std::vector<JobRegistrar> list;
  return list;
}

}  // namespace

void JobRegistry::add(std::string name, Replay replay, PayloadVerifier verify, JobFunction run, Calls calls,
                      Patient patient, Lane lane) {
  if (name.empty()) throw std::logic_error("a job needs a name");
  if (!verify || !run) throw std::logic_error("job " + name + " needs a verifier and a function");
  if (jobs_.contains(name)) throw std::logic_error("job " + name + " is registered twice");
  // A builder that has taken a turn never submits its build again (Y8): a job that calls its
  // client is never replayed.
  if (calls == Calls::Yes && replay == Replay::Yes) {
    throw std::logic_error("job " + name + " calls its client, so it cannot be Replay::Yes");
  }
  jobs_.emplace(std::move(name), Job{replay, std::move(verify), std::move(run), calls, patient, lane});
}

const JobRegistry::Job* JobRegistry::find(std::string_view name) const {
  const auto it = jobs_.find(name);
  return it == jobs_.end() ? nullptr : &it->second;
}

std::vector<std::string> JobRegistry::names() const {
  std::vector<std::string> out;
  for (const auto& [name, job] : jobs_) out.push_back(name);
  return out;
}

std::vector<std::string> JobRegistry::replayable_names() const {
  std::vector<std::string> out;
  for (const auto& [name, job] : jobs_) {
    if (job.replay == Replay::Yes) out.push_back(name);
  }
  return out;
}

bool any_payload(std::span<const std::uint8_t>) noexcept { return true; }

static std::atomic<int> at_once{0};
void end_at_once(bool so) noexcept { at_once += so ? 1 : -1; }
bool ends_at_once() noexcept { return at_once > 0; }

int add_registrar(JobRegistrar registrar) noexcept {
  registrars().push_back(registrar);
  return 0;
}

void run_registrars(JobRegistry& registry) {
  for (JobRegistrar r : registrars()) r(registry);
}

}  // namespace palladion::daemon
