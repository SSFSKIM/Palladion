// LD_PRELOAD sampling profiler: SIGPROF every 200 us of CPU time records the
// interrupted PC; at exit writes PCs and /proc/self/maps to $SAMPLER_OUT.
#define _GNU_SOURCE
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <ucontext.h>
#include <unistd.h>
#include <fcntl.h>
#include <execinfo.h>
#include <pthread.h>
#define MAXS 200000
#define DEPTH 32
static unsigned long pcs[MAXS][DEPTH + 1];
static volatile long n;
static void on_prof(int sig, siginfo_t* si, void* uc_) {
  (void)sig; (void)si;
  ucontext_t* uc = uc_;
  long i = n;
  if (i >= MAXS) return;
  void* bt[DEPTH + 2];
  int k = backtrace(bt, DEPTH + 2);
  pcs[i][0] = (unsigned long)uc->uc_mcontext.gregs[REG_RIP];
  int m = 1;
  for (int j = 2; j < k && m <= DEPTH; ++j) pcs[i][m++] = (unsigned long)bt[j] - 1;
  for (; m <= DEPTH; ++m) pcs[i][m] = 0;
  n = i + 1;
}
static void dump(void) {
  const char* out = getenv("SAMPLER_OUT");
  if (!out) return;
  struct itimerval z = {0};
  setitimer(ITIMER_PROF, &z, 0);
  char path[512];
  snprintf(path, sizeof path, "%s.pcs", out);
  FILE* f = fopen(path, "w");
  for (long i = 0; i < n; ++i) {
    for (int j = 0; j <= DEPTH && pcs[i][j]; ++j) fprintf(f, "%s%lx", j ? " " : "", pcs[i][j]);
    fprintf(f, "\n");
  }
  fclose(f);
  snprintf(path, sizeof path, "%s.maps", out);
  FILE* m = fopen("/proc/self/maps", "r"); FILE* o = fopen(path, "w");
  char buf[4096]; size_t k;
  while ((k = fread(buf, 1, sizeof buf, m)) > 0) fwrite(buf, 1, k, o);
  fclose(m); fclose(o);
}
// Behind the program's start: an interval timer outlives an exec, and its first signal would end the new program.
static void* later(void* x) {
  sleep(1);
  struct itimerval t = {{0, 200}, {0, 200}};
  setitimer(ITIMER_PROF, &t, 0);
  return x;
}
__attribute__((constructor)) static void start(void) {
  if (!getenv("SAMPLER_OUT")) return;
  { void* warm[4]; backtrace(warm, 4); }  // loads libgcc before the first signal
  struct sigaction sa; memset(&sa, 0, sizeof sa);
  sa.sa_sigaction = on_prof; sa.sa_flags = SA_SIGINFO | SA_RESTART;
  sigaction(SIGPROF, &sa, 0);
  atexit(dump);
  pthread_t t;
  if (!pthread_create(&t, 0, later, 0)) pthread_detach(t);
}
