// lottery_test: does the CPU share follow the ticket share?
//
//   lottery_test [window ticks] [trials] [tickets of each child ...]
//
// Starts one CPU-bound child per ticket count (default 10 20 30), lets them
// compete for `window` ticks, and compares each child's CPU time with its
// expected share, tickets / total tickets. Several trials are added up.
// Run it on a build made with SCHED=LOTTERY.
#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/pstat.h"
#include "kernel/schedstat.h"
#include "user/user.h"

#define MAXKIDS 8

static void
spin_until(int end)
{
  volatile int x = 0;
  while (uptime() < end) {
    x++;
    x; // to avoid compiler warnings of 'unused var'
  }
}

// print n/10 as a decimal with one digit
static void
print10(int n)
{
  printf("%d.%d", n / 10, n % 10);
}

int
main(int argc, char *argv[])
{
  int window = 60;
  int trials = 1;
  int tickets[MAXKIDS] = {10, 20, 30};
  int nkids = 3;

  if (argc > 1)
    window = atoi(argv[1]);
  if (argc > 2)
    trials = atoi(argv[2]);
  if (argc > 3) {
    nkids = argc - 3;
    if (nkids > MAXKIDS) {
      printf("lottery_test: at most %d children\n", MAXKIDS);
      exit(1);
    }
    for (int i = 0; i < nkids; i++)
      tickets[i] = atoi(argv[3 + i]);
  }
  if (window < 1 || trials < 1) {
    printf("usage: lottery_test [window] [trials] [tickets ...]\n");
    exit(1);
  }
  if (schedctl(SC_GET_SCHED, 0, 0) != 2)
    printf("warning: this kernel was not built with SCHED=LOTTERY\n");

  int sumtickets = 0;
  for (int i = 0; i < nkids; i++)
    sumtickets += tickets[i];

  int cpu[MAXKIDS] = {0};
  printf("lottery_test: %d children, window %d ticks, %d trial(s)\n", nkids,
         window, trials);

  for (int t = 0; t < trials; t++) {
    int pids[MAXKIDS];
    int end = uptime() + window;
    for (int i = 0; i < nkids; i++) {
      int pid = fork();
      if (pid < 0) {
        printf("fork failed\n");
        exit(1);
      }
      if (pid == 0) {
        if (schedctl(SC_SET_TICKETS, tickets[i], 0) < 0) {
          printf("settickets failed\n");
          exit(1);
        }
        spin_until(end);
        exit(0);
      }
      pids[i] = pid;
    }
    for (int i = 0; i < nkids; i++) {
      struct pstat st;
      int status;
      int pid = waitpinfo(&status, &st);
      if (pid < 0)
        break;
      for (int k = 0; k < nkids; k++)
        if (pids[k] == pid)
          cpu[k] += st.total_ticks;
    }
  }

  int total = 0;
  for (int i = 0; i < nkids; i++)
    total += cpu[i];

  printf("child\ttickets\texpected%%\tcpu ticks\tactual%%\n");
  int worst = 0;
  for (int i = 0; i < nkids; i++) {
    int exp10 = tickets[i] * 1000 / sumtickets;
    int act10 = total ? cpu[i] * 1000 / total : 0;
    int err = act10 > exp10 ? act10 - exp10 : exp10 - act10;
    if (err > worst)
      worst = err;
    printf("%d\t%d\t", i, tickets[i]);
    print10(exp10);
    printf("\t\t%d\t\t", cpu[i]);
    print10(act10);
    printf("\n");
  }
  printf("total cpu ticks=%d, largest error=", total);
  print10(worst);
  printf(" percentage points\n");
  exit(0);
}
