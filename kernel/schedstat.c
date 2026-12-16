// Measurement support: per-process snapshots, per-tick state accounting and
// scheduling-overhead counters. Independent of the scheduling policy.

#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "defs.h"
#include "pstat.h"
#include "schedstat.h"

extern struct proc proc[NPROC];

static struct schedstat ss;

// Add dt time units to one overhead category.
void
schedstat_add(int what, uint64 dt)
{
  switch (what) {
  case SS_DECISION:
    __sync_fetch_and_add(&ss.decisions, 1);
    __sync_fetch_and_add(&ss.decision_time, dt);
    break;
  case SS_TICK:
    __sync_fetch_and_add(&ss.tick_calls, 1);
    __sync_fetch_and_add(&ss.tick_time, dt);
    break;
  case SS_BOOST:
    __sync_fetch_and_add(&ss.boosts, 1);
    __sync_fetch_and_add(&ss.boost_time, dt);
    break;
  case SS_STATS:
    __sync_fetch_and_add(&ss.stats_time, dt);
    break;
  }
}

void
schedstat_reset(void)
{
  memset(&ss, 0, sizeof(ss));
  ss.time_start = r_time();
}

void
schedstat_snapshot(struct schedstat *out)
{
  *out = ss;
  out->time_now = r_time();
}

// Snapshot p's metrics into *st. Caller must hold p->lock.
void
fill_pstat(struct proc *p, struct pstat *st)
{
  st->pid = p->pid;
  st->level = p->level;
  st->ticks_at_level = p->ticks_at_level;
  st->total_ticks = p->total_ticks;
  st->arrival = p->arrival;
  st->first_run = p->first_run;
  st->finish = p->finish;
  st->ctx_switches = p->ctx_switches;
  st->runnable_ticks = p->runnable_ticks;
  st->sleep_ticks = p->sleep_ticks;
  st->max_wait = p->max_wait;
  st->tickets = p->tickets;
}

// Classify every process by the state it was in during the tick that just
// ended. Called from clockintr() BEFORE wakeup(&ticks), so a process that is
// woken by this very tick is counted as asleep for the tick it slept through
// and not as waiting (RUNNABLE) for it. A process that is RUNNING is charged
// by sched_tick() instead.
void
procstats_tick(void)
{
  struct proc *p;

  for (p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);
    if (p->state == RUNNABLE) {
      p->runnable_ticks++;
      p->wait_run++;
      if (p->wait_run > p->max_wait)
        p->max_wait = p->wait_run;
    } else {
      if (p->state == SLEEPING)
        p->sleep_ticks++;
      p->wait_run = 0; // a run or a sleep ends a waiting streak
    }
    release(&p->lock);
  }
}
