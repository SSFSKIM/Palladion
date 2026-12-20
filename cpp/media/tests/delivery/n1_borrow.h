// Private single-run experiment, not a sink API. Compile n1_linked.c as C
// with -DN1_BORROW for this entry point (no main). Failures abort the job.
// No new candidate file except the unchecked movie. For the 15-frame arm
// run n1_linked --check unchecked.mkv fresh.rgba cli.mkv in new scratch.
//
// p = locked FFmpeg prefix, not its bin directory. Compile beside this header:
// cc -std=c11 -O2 -fPIC -DN1_BORROW -I"$p/include" -c n1_linked.c -o n1_borrow.o
// Add n1_borrow.o to the C++ producer's final link, followed by
// -L"$p/lib" -Wl,-rpath,"$p/lib" -lavformat -lavcodec -lavutil
// Build the checker separately: same link flags after n1_linked.c,
// without -DN1_BORROW or -c. Never compile this C source as C++.
#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct N1Writer N1Writer;

// New absolute path in private scratch. Neither opener verifies the file.
N1Writer *n1_open(const char *unchecked);

// Fixed [0,600) at 60/1. Requires independent closed-file validation;
// the CLI comparison and --check remain strictly 15 positions.
N1Writer *n1_open_window(const char *unchecked);

// Synchronous. Borrow exactly the little-endian Pair buffers until return,
// without retaining either. No reference to the dense RGBA oracle.
// n1_push(w, frame, pair.mask.data(), pair.mask.size(),
//         pair.pages.data(), pair.pages.size() * sizeof(pair.pages[0]));
void n1_push(N1Writer *w, unsigned position, const uint8_t *mask, size_t sites,
             const void *rgba, size_t bytes);

// Same support as the last full push. Set bits replace pages, including
// explicit black; omitted bits hold. Caller proves support and all holds;
// the receiver checks the subset. First frame or new support: n1_push.
void n1_patch(N1Writer *w, unsigned position, const uint8_t *mask, size_t sites,
              const void *rgba, size_t bytes);

// Same hold and support contract as n1_patch. One nonzero 32-bit mask per
// set directory bit (site order, low bits first). Within each group send
// one literal RGBA8 pixel per set lane, ascending bit 8*y+x. An empty
// directory still occupies 8100 bytes; both empty spans may then be null.
void n1_lanes(N1Writer *w, unsigned position, const uint8_t *mask, size_t sites,
              const uint32_t *lanes, size_t groups, const void *rgba, size_t bytes);

// Require exactly the chosen 15 or 600 in order, drain, close and destroy w.
void n1_close(N1Writer *w);

// On a failed assertion, discard without completing the unchecked file.
void n1_abandon(N1Writer *w);

#ifdef __cplusplus
}
#endif
