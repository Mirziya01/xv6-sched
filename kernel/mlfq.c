// Multi-level feedback queue policy.
//
// proc.c only dispatches: it asks mlfq_pick() which process to run and
// sched_tick() asks mlfq_tick() whether the running process must yield.
// Queues are not separate lists. Every process carries its level in
// struct proc and the table is scanned, which is cheap for NPROC = 64 and
// avoids manipulating lists under the per-process locks.

#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "defs.h"
#include "mlfq.h"
#include "schedstat.h"

extern struct proc proc[NPROC];

// Tunable policy parameters (changed through mlfq_ctl).
static int mlfq_nlevels = MLFQ_NLEVELS;
static int mlfq_quantum[MLFQ_MAXLEVELS] = {1, 2, 4, 8, 16};
static int mlfq_boost_interval = MLFQ_BOOST ? MLFQ_BOOST_INTERVAL : 0;

// Tick on which the last boost happened; that tick is not charged to the
// running process (see mlfq_tick).
static int mlfq_last_boost = -1;

// Choose the process to run next: the RUNNABLE process with the smallest
// level, ties broken in favour of the one dispatched longest ago (smallest
// last_run). Returns the process with its lock held, or 0 if none is runnable.
// The scan takes one lock at a time. The winner is then locked and re-checked,
// because it may have changed state in between on another CPU.
struct proc *
mlfq_pick(void)
{
  struct proc *p, *best = 0;
  int best_level = 0, best_seq = 0;

  for (p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);
    if (p->state == RUNNABLE &&
        (best == 0 || p->level < best_level ||
         (p->level == best_level && p->last_run < best_seq))) {
      best = p;
      best_level = p->level;
      best_seq = p->last_run;
    }
    release(&p->lock);
  }

  if (best) {
    acquire(&best->lock);
    if (best->state == RUNNABLE)
      return best;
    release(&best->lock);
  }
  return 0;
}

// Return 1 if some RUNNABLE process is in a higher-priority queue than
// `level` (a smaller level number). The caller must hold no locks.
static int
higher_runnable(int level)
{
  struct proc *q;

  for (q = proc; q < &proc[NPROC]; q++) {
    acquire(&q->lock);
    if (q->state == RUNNABLE && q->level < level) {
      release(&q->lock);
      return 1;
    }
    release(&q->lock);
  }
  return 0;
}

// Charge one timer tick against p's allotment at its level, demote it if the
// allotment is used up, and decide whether p must give up the CPU.
// Returns 1 if p should yield.
int
mlfq_tick(struct proc *p)
{
  int yield_now = 1;
  int level;

  acquire(&p->lock);
  if (mlfq_last_boost != (int)ticks) {
    p->ticks_at_level++;
    if (p->ticks_at_level >= mlfq_quantum[p->level]) {
      if (p->level < mlfq_nlevels - 1)
        p->level++; // used its allotment: demote
      p->ticks_at_level = 0;
    } else {
      yield_now = 0; // allotment not used up yet
    }
  }
  // else: clockintr() just boosted everyone, p included. Do not charge this
  // tick against p's fresh level-0 allotment; yield so the scheduler picks
  // again among the boosted processes.
  level = p->level;
  release(&p->lock);

  // Rule 1: a lower-priority process must not keep the CPU while a
  // higher-priority one waits. Done after releasing p->lock so that no two
  // process locks are ever held at once.
  if (!yield_now && higher_runnable(level))
    yield_now = 1;
  return yield_now;
}

// Is a priority boost due on this tick? Called from clockintr().
int
mlfq_boost_due(void)
{
  return mlfq_boost_interval > 0 && ticks % mlfq_boost_interval == 0;
}

// Move every live process back to the top queue.
void
mlfq_boost(void)
{
  struct proc *p;
  uint64 t0 = r_time();

  mlfq_last_boost = ticks;
  for (p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);
    if (p->state != UNUSED) {
      p->level = 0;
      p->ticks_at_level = 0;
    }
    release(&p->lock);
  }
  schedstat_add(SS_BOOST, r_time() - t0);
}

// Run-time configuration, used by the schedctl() system call.
// Returns 0 on success, -1 on a bad argument.
int
mlfq_ctl(int op, int a, int b)
{
  struct proc *p;

  switch (op) {
  case SC_STAT_RESET:
    schedstat_reset();
    return 0;
  case SC_SET_BOOST: // a = interval in ticks, 0 = off
    if (a < 0)
      return -1;
    mlfq_boost_interval = a;
    return 0;
  case SC_SET_LEVELS: // a = number of levels
    if (a < 1 || a > MLFQ_MAXLEVELS)
      return -1;
    mlfq_nlevels = a;
    for (p = proc; p < &proc[NPROC]; p++) { // keep levels in range
      acquire(&p->lock);
      if (p->level >= a)
        p->level = a - 1;
      release(&p->lock);
    }
    return 0;
  case SC_SET_QUANTUM: // a = level, b = allotment in ticks
    if (a < 0 || a >= MLFQ_MAXLEVELS || b < 1)
      return -1;
    mlfq_quantum[a] = b;
    return 0;
  case SC_GET_SCHED: // 1 = MLFQ build, 0 = round robin build
#ifdef SCHED_MLFQ
    return 1;
#elif defined(SCHED_LOTTERY)
    return 2;
#else
    return 0;
#endif
  case SC_RESET_DEFAULTS:
    mlfq_nlevels = MLFQ_NLEVELS;
    mlfq_boost_interval = MLFQ_BOOST ? MLFQ_BOOST_INTERVAL : 0;
    mlfq_quantum[0] = 1;
    mlfq_quantum[1] = 2;
    mlfq_quantum[2] = 4;
    mlfq_quantum[3] = 8;
    mlfq_quantum[4] = 16;
    return 0;
  }
  return -1;
}
