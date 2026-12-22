// A machine's load ceiling (tools/env sets PALLADION_LOAD_CEILING on one whose GPU drives a display) makes an engine
// pause its masters while the machine is loaded. These programs open no GPU and wait for their jobs to end, so they drop
// it before the first engine is made. The guard's own test sets a ceiling in the options.
#pragma once
#include <stdlib.h>

namespace palladion::render::loop {
inline const int no_load_guard = ::unsetenv("PALLADION_LOAD_CEILING");
}
