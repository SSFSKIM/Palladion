// Linked into every GPU test binary (pld_test with LABELS gpu, and the RHI battery):
// on a machine whose tools/env sets a load limit (~/.config/palladion/machine.env),
// the binary refuses to start while the one-minute load is above
// PALLADION_LOAD_CEILING, and stops itself if the load rises above
// PALLADION_LOAD_STOP while it runs. A GPU watchdog under a loaded machine can
// restart the GPU, which on a shared desktop is the owner's whole screen; a test
// that refuses or stops is a failure to rerun. Neither variable set: no guard.
#include <stdlib.h>  // getloadavg

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>

namespace {

double limit(const char* name) {
  const char* text = std::getenv(name);
  if (text == nullptr || *text == '\0') return 0;
  char* end = nullptr;
  double value = std::strtod(text, &end);
  if (*end != '\0' || !(value > 0)) {
    std::fprintf(stderr, "GPU test not started: %s=%s is not a positive number (tools/env, machine.env)\n", name, text);
    std::_Exit(3);
  }
  return value;
}

double load() {
  double l[1] = {0};
  return getloadavg(l, 1) == 1 ? l[0] : 0;
}

struct Guard {
  Guard() {
    double ceiling = limit("PALLADION_LOAD_CEILING");
    double stop = limit("PALLADION_LOAD_STOP");
    if (ceiling > 0 && load() > ceiling) {
      std::fprintf(stderr, "GPU test not started: the one-minute load is %.1f, above PALLADION_LOAD_CEILING=%g "
                           "(this machine's machine.env); rerun when the machine is quieter\n", load(), ceiling);
      std::_Exit(3);
    }
    if (stop > 0) {
      std::thread([stop] {
        for (;;) {
          std::this_thread::sleep_for(std::chrono::seconds(3));
          if (double l = load(); l > stop) {
            std::fprintf(stderr, "GPU test stopped: the one-minute load rose to %.1f, above PALLADION_LOAD_STOP=%g "
                                 "(this machine's machine.env); rerun when the machine is quieter\n", l, stop);
            std::_Exit(3);
          }
        }
      }).detach();
    }
  }
} guard;

}  // namespace
