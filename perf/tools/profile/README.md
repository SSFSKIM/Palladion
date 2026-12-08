# Profiler and stand-in scene, from C3 V1 (written by V1's executor, 2026-12-07)

Three files, as used for the K1.e profile on palladion-l4 (perf is blocked there by
perf_event_paranoid=4, so this samples in-process):

- `sampler.c`: an LD_PRELOAD sampler. Every SIGPROF (ITIMER_PROF at 200 us asked; the
  L4 delivers about one per 4 ms of CPU) it records the interrupted PC and a
  backtrace() stack of up to 32 frames. At exit it writes `$SAMPLER_OUT.pcs` (one stack
  per line, hex, leaf first) and `$SAMPLER_OUT.maps` (/proc/self/maps). Linux only (REG_RIP).
  Build: `cc -O2 -shared -fPIC -o sampler.so sampler.c`
- `report.py`: symbolizes for one binary through `addr2line -f -C -e <binary>` (binutils;
  the binary unstripped, which the release preset's pld-ir is) and prints inclusive time
  by category (substring rules in CATS, first match walking up from the leaf) and the
  top functions by self time (`<lib>` = a PC outside the binary, named by the first
  in-binary caller).
  Run: `python3 report.py <prefix> <binary> [top N]`
- `static_paths.py`: the stand-in for W-illus, 10^4 static closed 8-cubic paths in 100
  groups, one 10 s beat, nothing animated.
  Run: `PYTHONPATH=python python3 static_paths.py <out-dir> 10000` (writes static_paths.wire)

Invocation used (from a checkout root inside tools/env, release build of pld-ir):

    pld-ir build <out>/static_paths.wire -o <out>/static_paths.pldn
    flock ~/locks/measure env SAMPLER_OUT=<out>/s2 LD_PRELOAD=<dir>/sampler.so \
        build/release/cpp/ir/pld-ir keys <out>/static_paths.pldn --frames 0:400 [--steps 8] >/dev/null
    python3 report.py <out>/s2 build/release/cpp/ir/pld-ir 30

400 frames at 1 step gave 3,208 samples.
