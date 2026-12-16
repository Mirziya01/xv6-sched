// sched_bench: repeated, scalable workloads for comparing schedulers.
//
//   sched_bench mix   <reps> <n_cpu_bound> <n_interactive>
//   sched_bench short <reps> <n_long> <n_short>
//   sched_bench boost <reps> <boost_interval>      (0 = boost off)
//   sched_bench levels <reps> <n_levels> <first_allotment>
//   sched_bench scale <reps> <n_cpu_bound>
//
// Every job is defined in ticks of CPU time as charged by the kernel, so the
// workloads do not depend on how fast the host runs QEMU. One CSV line is
// printed per finished job ("J,...") and one per repetition with the
// scheduling-overhead counters ("S,..."). The host-side scripts in bench/
// parse these lines. Run on one CPU.

#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/pstat.h"
#include "kernel/schedstat.h"
#include "user/user.h"

#define HOG_TICKS   20  // CPU time of a long CPU-bound job
#define SHORT_TICKS 2   // CPU time of a short job
#define INT_ROUNDS  10  // wakeups of an interactive job
#define WINDOW      100 // length of the starvation window, in ticks
#define MAXJOBS     48

// Spin until this process has been charged `cpu_ticks` ticks of CPU time.
static void
burn(int cpu_ticks)
{
  struct pstat st;
  volatile int x = 0;

  for (;;) {
    for (int j = 0; j < 100000; j++) {
      x++;
      x;
    }
    if (getpinfo(getpid(), &st) < 0)
      exit(1);
    if (st.total_ticks >= cpu_ticks)
      return;
  }
}

static int
spawn_burn(int cpu_ticks)
{
  int pid = fork();

  if (pid < 0) {
    printf("fork failed\n");
    exit(1);
  }
  if (pid == 0) {
    burn(cpu_ticks);
    exit(0);
  }
  return pid;
}

// An interactive job: a little work, then sleep one tick, `rounds` times. It
// exits with the total number of ticks, beyond the one it asked for, that its
// sleeps took, i.e. how long it waited for the CPU after each wakeup.
static int
spawn_interactive(int rounds)
{
  int pid = fork();

  if (pid < 0) {
    printf("fork failed\n");
    exit(1);
  }
  if (pid == 0) {
    volatile int x = 0;
    int excess = 0;

    for (int i = 0; i < rounds; i++) {
      for (int j = 0; j < 20000; j++) {
        x++;
        x;
      }
      int t0 = uptime();
      pause(1);
      excess += uptime() - t0 - 1;
    }
    exit(excess);
  }
  return pid;
}

enum { K_HOG, K_SHORT, K_INT };
static char *kind_name[] = {"cpu", "short", "int"};

static void
print_job(char *exp, int a, int b, int rep, int kind, struct pstat *st,
          int extra)
{
  printf("J,%s,%d,%d,%d,%s,%d,%d,%d,%d,%d,%d,%d,%d,%d\n", exp, a, b, rep,
         kind_name[kind], st->arrival, st->first_run, st->finish,
         st->total_ticks, st->runnable_ticks, st->sleep_ticks, st->ctx_switches,
         st->max_wait, extra);
}

static void
print_sched(char *exp, int a, int b, int rep, int elapsed)
{
  struct schedstat s;

  getschedstat(&s);
  printf("S,%s,%d,%d,%d,%d,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu\n", exp, a, b, rep,
         elapsed, s.decisions, s.decision_time, s.tick_calls, s.tick_time,
         s.boosts, s.boost_time, s.stats_time, s.time_now - s.time_start);
}

// Reap n children and print one row for each.
static void
reap_all(char *exp, int a, int b, int rep, int n, int *pids, int *kinds)
{
  struct pstat st;
  int status;

  for (int i = 0; i < n; i++) {
    int pid = waitpinfo(&status, &st);
    if (pid < 0)
      break;
    for (int k = 0; k < n; k++) {
      if (pids[k] == pid) {
        print_job(exp, a, b, rep, kinds[k], &st,
                  kinds[k] == K_INT ? status : 0);
        break;
      }
    }
  }
}

// Start of every repetition: vary the phase relative to the boost cycle and
// clear the overhead counters.
static int
rep_start(int rep)
{
  pause(1 + (rep * 3) % 7);
  schedctl(SC_STAT_RESET, 0, 0);
  return uptime();
}

static void
exp_mix(int reps, int nh, int ni)
{
  int pids[MAXJOBS], kinds[MAXJOBS];

  schedctl(SC_RESET_DEFAULTS, 0, 0);
  for (int rep = 0; rep < reps; rep++) {
    int start = rep_start(rep);
    int n = 0;
    for (int i = 0; i < nh; i++) {
      pids[n] = spawn_burn(HOG_TICKS);
      kinds[n++] = K_HOG;
    }
    for (int i = 0; i < ni; i++) {
      pids[n] = spawn_interactive(INT_ROUNDS);
      kinds[n++] = K_INT;
    }
    reap_all("mix", nh, ni, rep, n, pids, kinds);
    print_sched("mix", nh, ni, rep, uptime() - start);
  }
}

static void
exp_short(int reps, int nl, int ns)
{
  int pids[MAXJOBS], kinds[MAXJOBS];

  schedctl(SC_RESET_DEFAULTS, 0, 0);
  for (int rep = 0; rep < reps; rep++) {
    int start = rep_start(rep);
    int n = 0;
    for (int i = 0; i < nl; i++) {
      pids[n] = spawn_burn(HOG_TICKS);
      kinds[n++] = K_HOG;
    }
    pause(12); // long jobs have sunk to the lower queues
    for (int i = 0; i < ns; i++) {
      pids[n] = spawn_burn(SHORT_TICKS);
      kinds[n++] = K_SHORT;
    }
    reap_all("short", nl, ns, rep, n, pids, kinds);
    print_sched("short", nl, ns, rep, uptime() - start);
  }
}

// One long job against a stream of short jobs (two always alive).
static void
exp_boost(int reps, int interval)
{
  struct pstat st;
  int status;

  schedctl(SC_RESET_DEFAULTS, 0, 0);
  schedctl(SC_SET_BOOST, interval, 0);
  for (int rep = 0; rep < reps; rep++) {
    int start = rep_start(rep);
    int hog = spawn_burn(100000); // never finishes; killed at the end
    int live = 0;

    while (uptime() - start < WINDOW) {
      while (live < 2) {
        spawn_burn(SHORT_TICKS);
        live++;
      }
      if (waitpinfo(&status, &st) < 0)
        break;
      live--;
      print_job("boost", interval, 0, rep, K_SHORT, &st, 0);
    }
    getpinfo(hog, &st);
    print_job("boost", interval, 0, rep, K_HOG, &st, uptime() - start);
    print_sched("boost", interval, 0, rep, uptime() - start);
    kill(hog);
    while (waitpinfo(&status, &st) > 0)
      ; // reap the short jobs and the long job
  }
  schedctl(SC_RESET_DEFAULTS, 0, 0);
}

// Effect of the number of levels and of the allotment sizes. The allotment of
// level l is first << l. One level with allotment q is round robin with a
// q-tick time slice.
static void
exp_levels(int reps, int nlev, int first)
{
  int pids[MAXJOBS], kinds[MAXJOBS];

  schedctl(SC_RESET_DEFAULTS, 0, 0);
  schedctl(SC_SET_LEVELS, nlev, 0);
  for (int l = 0; l < nlev; l++)
    schedctl(SC_SET_QUANTUM, l, first << l);
  for (int rep = 0; rep < reps; rep++) {
    int start = rep_start(rep);
    int n = 0;
    for (int i = 0; i < 2; i++) {
      pids[n] = spawn_burn(HOG_TICKS);
      kinds[n++] = K_HOG;
    }
    for (int i = 0; i < 2; i++) {
      pids[n] = spawn_interactive(INT_ROUNDS);
      kinds[n++] = K_INT;
    }
    pause(10);
    for (int i = 0; i < 4; i++) {
      pids[n] = spawn_burn(SHORT_TICKS);
      kinds[n++] = K_SHORT;
    }
    reap_all("levels", nlev, first, rep, n, pids, kinds);
    print_sched("levels", nlev, first, rep, uptime() - start);
  }
  schedctl(SC_RESET_DEFAULTS, 0, 0);
}

// n equal CPU-bound jobs: turnaround and overhead as the load grows.
static void
exp_scale(int reps, int nh)
{
  int pids[MAXJOBS], kinds[MAXJOBS];

  schedctl(SC_RESET_DEFAULTS, 0, 0);
  for (int rep = 0; rep < reps; rep++) {
    int start = rep_start(rep);
    int n = 0;
    for (int i = 0; i < nh; i++) {
      pids[n] = spawn_burn(10);
      kinds[n++] = K_HOG;
    }
    reap_all("scale", nh, 0, rep, n, pids, kinds);
    print_sched("scale", nh, 0, rep, uptime() - start);
  }
}

int
main(int argc, char *argv[])
{
  if (argc < 4) {
    printf("usage: sched_bench mix|short|boost|levels|scale reps a [b]\n");
    exit(1);
  }
  int reps = atoi(argv[2]);
  int a = atoi(argv[3]);
  int b = argc > 4 ? atoi(argv[4]) : 0;

  if (a < 0 || a > 1000 || b < 0 || b > 1000 || reps < 1 || reps > 50) {
    printf("bad arguments\n");
    exit(1);
  }
  if (strcmp(argv[1], "mix") == 0 && a + b <= MAXJOBS)
    exp_mix(reps, a, b);
  else if (strcmp(argv[1], "short") == 0 && a + b <= MAXJOBS)
    exp_short(reps, a, b);
  else if (strcmp(argv[1], "boost") == 0)
    exp_boost(reps, a);
  else if (strcmp(argv[1], "levels") == 0 && a >= 1 && a <= 5 && b >= 1)
    exp_levels(reps, a, b);
  else if (strcmp(argv[1], "scale") == 0)
    exp_scale(reps, a);
  else {
    printf("bad experiment\n");
    exit(1);
  }
  printf("BENCH_DONE\n");
  exit(0);
}
