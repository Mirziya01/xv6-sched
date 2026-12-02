// mlfq_test: behavior tests for the xv6 MLFQ scheduler.
//
//   mlfq_test 1   a CPU-bound process sinks through the queues
//   mlfq_test 2   short jobs arriving behind a long job
//   mlfq_test 3   an interactive (sleeping) job next to CPU hogs
//   mlfq_test 4   starvation of a long job, with and without the boost
//
// Jobs are defined in ticks of CPU time (as charged by the kernel) rather
// than in loop counts, so the tests do not depend on how fast the host
// happens to run QEMU. Run on one CPU: make qemu CPUS=1 SCHED=MLFQ

#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/pstat.h"
#include "user/user.h"

// Spin until this process has been charged `cpu_ticks` ticks of CPU time.
// If `trace` is set, print a line whenever the process changes queue level.
static void
burn(int cpu_ticks, int trace)
{
  struct pstat st;
  volatile int x = 0;
  int last = -1;

  for (;;) {
    for (int j = 0; j < 100000; j++) {
      x++;
      x;
    }
    if (getpinfo(getpid(), &st) < 0)
      exit(1);
    if (trace && st.level != last) {
      printf("  tick %d: level %d (cpu so far %d)\n", uptime(), st.level,
             st.total_ticks);
      last = st.level;
    }
    if (st.total_ticks >= cpu_ticks)
      return;
  }
}

// Fork a child that burns `cpu_ticks` ticks of CPU, then exits.
static int
spawn(int cpu_ticks)
{
  int pid = fork();

  if (pid < 0) {
    printf("fork failed\n");
    exit(1);
  }
  if (pid == 0) {
    burn(cpu_ticks, 0);
    exit(0);
  }
  return pid;
}

static void
print_header(void)
{
  printf("job\tpid\tcpu\tturn\tresp\twaiting\tlevel\n");
}

static void
print_row(char *name, struct pstat *st)
{
  int turn = st->finish - st->arrival;

  printf("%s\t%d\t%d\t%d\t%d\t%d\t%d\n", name, st->pid, st->total_ticks, turn,
         st->first_run - st->arrival, turn - st->total_ticks, st->level);
}

// Reap `n` children and print one row per child, in the order they finish.
static void
reap_and_print(int n, int *pids, char **names)
{
  struct pstat st;
  int status;

  print_header();
  for (int i = 0; i < n; i++) {
    int p = waitpinfo(&status, &st);
    if (p < 0)
      break;
    for (int k = 0; k < n; k++)
      if (pids[k] == p)
        print_row(names[k], &st);
  }
}

// Test 1: one CPU hog should move from level 0 to the bottom level.
static void
test_demotion(void)
{
  printf("test 1: a CPU-bound process should sink to the lowest queue\n");
  burn(12, 1);
}

// Test 2: a long job has sunk to the bottom queue when short jobs arrive.
// The short jobs should finish long before the long job does.
static void
test_short_long(void)
{
  int pids[5];
  char *names[5];
  int n = 0;

  printf("test 2: short jobs arriving behind a long job\n");
  pids[n] = spawn(40);
  names[n] = "long";
  n++;
  pause(8); // let the long job sink
  for (int i = 0; i < 4; i++) {
    pids[n] = spawn(2);
    names[n] = "short";
    n++;
  }
  reap_and_print(n, pids, names);
}

// Do a little work, then sleep one tick, over and over, like an
// interactive program. Report how long the sleeps really took.
static void
interactive(int rounds)
{
  volatile int x = 0;
  int total = 0, worst = 0;

  for (int i = 0; i < rounds; i++) {
    for (int j = 0; j < 20000; j++) {
      x++;
      x;
    }
    int t0 = uptime();
    pause(1);
    int lat = uptime() - t0;
    total += lat;
    if (lat > worst)
      worst = lat;
  }
  printf("interactive: %d sleeps of 1 tick took %d ticks in total (worst %d)\n",
         rounds, total, worst);
}

// Test 3: with several CPU hogs running, an interactive job should still be
// scheduled promptly after each wakeup.
static void
test_interactive(void)
{
  int pids[4];
  char *names[4];

  printf("test 3: an interactive job next to three CPU hogs\n");
  for (int i = 0; i < 3; i++) {
    pids[i] = spawn(30);
    names[i] = "hog";
  }
  pids[3] = fork();
  if (pids[3] < 0) {
    printf("fork failed\n");
    exit(1);
  }
  if (pids[3] == 0) {
    interactive(15);
    exit(0);
  }
  names[3] = "interactive";
  reap_and_print(4, pids, names);
}

// Test 4: a long job competes with a steady stream of short jobs. Without
// the priority boost it should get almost no CPU; with it, a share.
static void
test_starvation(void)
{
  struct pstat st;
  int status;
  int window = 100; // ticks
  int live = 0;

  printf("test 4: a long job against a stream of short jobs\n");
  int hog = spawn(100000); // effectively never finishes
  int start = uptime();
  while (uptime() - start < window) {
    while (live < 2) {
      spawn(2);
      live++;
    }
    if (waitpinfo(&status, &st) < 0)
      break;
    live--;
  }
  getpinfo(hog, &st);
  printf("long job: %d CPU ticks in %d ticks, final level %d\n",
         st.total_ticks, uptime() - start, st.level);
  kill(hog);
  while (waitpinfo(&status, &st) > 0)
    ; // reap the short jobs and the long job
}

int
main(int argc, char *argv[])
{
  int t = 0;

  if (argc > 1)
    t = atoi(argv[1]);
  switch (t) {
  case 1:
    test_demotion();
    break;
  case 2:
    test_short_long();
    break;
  case 3:
    test_interactive();
    break;
  case 4:
    test_starvation();
    break;
  default:
    printf("usage: mlfq_test <1-4>\n");
    exit(1);
  }
  exit(0);
}
