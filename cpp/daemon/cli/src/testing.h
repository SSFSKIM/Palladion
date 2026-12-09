// The native client's test seam, for tests/client_probe.cpp only: not part of the product's
// surface (this header is under src/, outside the library's public include directory).
#pragma once

#include <functional>

#include "palladion/daemon/cli/client.h"

namespace palladion::daemon::cli::testing {

struct Seam {
  /// `barrier` is called by stop() once its budget is spent with the connection open, before it
  /// takes what is waiting, so what the peer has sent by then is the test's choice and not the
  /// scheduler's.
  static void on_stop_expired(Client& c, std::function<void()> barrier) { c.stop_expired_ = std::move(barrier); }
};

inline void on_stop_expired(Client& c, std::function<void()> barrier) { Seam::on_stop_expired(c, std::move(barrier)); }

}  // namespace palladion::daemon::cli::testing
