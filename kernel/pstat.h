#ifndef _PSTAT_H_
#define _PSTAT_H_

struct pstat {
  int pid;
  int level;
  int ticks_at_level;
  int total_ticks; // ticks spent RUNNING (CPU time)
  int arrival;
  int first_run;
  int finish;
  int ctx_switches;
  int runnable_ticks; // ticks spent RUNNABLE, waiting for the CPU
  int sleep_ticks;    // ticks spent SLEEPING (blocked), not counted as waiting
  int max_wait;       // longest streak of consecutive RUNNABLE ticks
  int tickets;        // lottery tickets held (lottery build)
};

#endif
