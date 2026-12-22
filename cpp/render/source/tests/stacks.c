// LD_PRELOAD: where every thread of one program is, on the wall clock. perf is not
// available on the GPU hosts, and an on-CPU sampler (perf/tools/profile) cannot see a wait.
// A helper thread signals each thread every period. The handler records the time, the
// thread's own CPU clock and its stack, so one sample says both where a thread is and how
// much CPU it used since its last one. Samples are written as they come: no exit hook.
//   PLD_STACKS_OUT  prefix of <prefix>.<pid>.stacks and .maps; unset: does nothing
//   PLD_STACKS_EXE  names of the programs to sample, separated by commas; others are left alone
//   PLD_STACKS_US   period, microseconds (4000)
// Linux only. Untimed runs only.
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <execinfo.h>
#include <pthread.h>
#include <signal.h>
#include <stddef.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

enum { DEPTH = 40, RING = 1 << 15 };
struct Sample {
  uint64_t wall, cpu;
  uint32_t tid, depth;
  uint64_t pc[DEPTH];
};
static struct { struct Sample s; _Atomic uint32_t state; } ring[RING];  // state: 0 free, 1 taken, 2 full
static _Atomic uint64_t head, lost;
static char prefix[400];
static long period_us = 4000;

static uint64_t now(clockid_t c) {
  struct timespec t;
  clock_gettime(c, &t);
  return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}

static void on_sample(int sig) {
  (void)sig;
  const int saved = errno;
  const uint64_t i = atomic_fetch_add(&head, 1) % RING;
  uint32_t free_slot = 0;
  if (!atomic_compare_exchange_strong(&ring[i].state, &free_slot, 1)) {
    atomic_fetch_add(&lost, 1);
  } else {
    struct Sample* s = &ring[i].s;
    s->wall = now(CLOCK_MONOTONIC);
    s->cpu = now(CLOCK_THREAD_CPUTIME_ID);
    s->tid = (uint32_t)syscall(SYS_gettid);
    void* bt[DEPTH + 2];
    const int n = backtrace(bt, DEPTH + 2);
    s->depth = 0;
    for (int j = 2; j < n; ++j) s->pc[s->depth++] = (uint64_t)bt[j];  // past this handler and its trampoline
    atomic_store(&ring[i].state, 2);
  }
  errno = saved;
}

static void save_maps(void) {
  char path[480], part[500], buf[8192];
  snprintf(path, sizeof path, "%s.%d.maps", prefix, (int)getpid());
  snprintf(part, sizeof part, "%s.part", path);
  FILE* in = fopen("/proc/self/maps", "r");
  FILE* out = fopen(part, "w");
  if (in && out)
    for (size_t k; (k = fread(buf, 1, sizeof buf, in)) > 0;) fwrite(buf, 1, k, out);
  if (in) fclose(in);
  if (out && fclose(out) == 0) rename(part, path);
}

static void* run(void* unused) {
  (void)unused;
  char path[480];
  snprintf(path, sizeof path, "%s.%d.stacks", prefix, (int)getpid());
  FILE* out = fopen(path, "wb");
  if (!out) return NULL;
  save_maps();
  const pid_t pid = getpid(), self = (pid_t)syscall(SYS_gettid);
  uint64_t tail = 0;
  for (uint64_t tick = 0;; ++tick) {
    DIR* dir = opendir("/proc/self/task");
    for (struct dirent* e; dir && (e = readdir(dir));) {
      const pid_t tid = (pid_t)atoi(e->d_name);
      if (tid > 0 && tid != self) syscall(SYS_tgkill, pid, tid, SIGPROF);
    }
    if (dir) closedir(dir);
    struct timespec wait = {period_us / 1000000, period_us % 1000000 * 1000};
    nanosleep(&wait, NULL);
    for (; tail < atomic_load(&head) && atomic_load(&ring[tail % RING].state) == 2; ++tail) {
      const struct Sample* s = &ring[tail % RING].s;
      fwrite(s, offsetof(struct Sample, pc) + s->depth * sizeof s->pc[0], 1, out);
      atomic_store(&ring[tail % RING].state, 0);
    }
    fflush(out);  // the program may leave at any time
    if (tick % 64 == 0) {
      save_maps();
      if (atomic_load(&lost)) fprintf(stderr, "stacks: %llu samples lost\n", (unsigned long long)atomic_exchange(&lost, 0));
    }
  }
}

__attribute__((constructor)) static void start(void) {
  const char* out = getenv("PLD_STACKS_OUT");
  const char* exe = getenv("PLD_STACKS_EXE");
  const char* us = getenv("PLD_STACKS_US");
  char self[4096];
  const ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1);
  if (!out || !exe || n <= 0) return;
  self[n] = 0;
  const char* base = strrchr(self, '/');
  base = base ? base + 1 : self;
  const size_t length = strlen(base);
  int wanted = 0;
  for (const char* p = exe; p && !wanted; p = strchr(p, ',') ? strchr(p, ',') + 1 : NULL)
    wanted = strncmp(p, base, length) == 0 && (p[length] == 0 || p[length] == ',');
  if (!wanted) return;
  snprintf(prefix, sizeof prefix, "%s", out);
  if (us && atol(us) > 0) period_us = atol(us);
  void* warm[4];
  backtrace(warm, 4);  // loads the unwinder before the first signal
  struct sigaction sa;
  memset(&sa, 0, sizeof sa);
  sa.sa_handler = on_sample;
  sa.sa_flags = SA_RESTART;
  sigaction(SIGPROF, &sa, NULL);
  sigset_t all, old;
  sigfillset(&all);
  pthread_sigmask(SIG_SETMASK, &all, &old);  // the helper takes no signal of the program's
  pthread_t helper;
  if (pthread_create(&helper, NULL, run, NULL) == 0) pthread_detach(helper);
  pthread_sigmask(SIG_SETMASK, &old, NULL);
}
