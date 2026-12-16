// Lottery scheduling policy (SCHED=LOTTERY).
//
// Every process holds some tickets (struct proc: tickets). At each scheduling
// decision the scheduler adds up the tickets of all RUNNABLE processes, draws
// a random winning ticket number below that total, and runs the process that
// holds the winning ticket. Over many draws a process with t of T tickets
// wins about t/T of the time, so its CPU share is proportional to its tickets
// (Waldspurger and Weihl, "Lottery Scheduling", OSDI 1994).
//
// The time slice is one timer tick, because sched_tick() in proc.c makes the
// running process yield on every tick, as in round robin. So there is one
// lottery per tick.
//
// A process that is sleeping (blocked) is not RUNNABLE, so its tickets are
// not in the draw while it sleeps. It does not save up anything while blocked:
// when it wakes up it holds the same number of tickets as before.
//
// Tickets are set with schedctl(SC_SET_TICKETS, n, 0) and are inherited by
// children created with fork().

#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "defs.h"

extern struct proc proc[NPROC];

#define LOTTERY_MAX_TICKETS 1000

// Pseudo-random numbers: splitmix64 over an atomic counter. No lock is needed.
// The seed is a fixed constant, so a run is repeatable on the deterministic
// emulator.
static uint64 lottery_state = 0x2545F4914F6CDD1DULL;

static uint64
lottery_rand(void)
{
  uint64 z = __sync_add_and_fetch(&lottery_state, 0x9E3779B97F4A7C15ULL);
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
  return z ^ (z >> 31);
}

// Choose the process to run next by lottery. Returns the winner with its lock
// held, or 0 if nothing is runnable. Like mlfq_pick(), the table is scanned one
// lock at a time, so a process can change state between the two passes (only
// possible with more than one CPU); then the draw is repeated.
struct proc *
lottery_pick(void)
{
  struct proc *p;

  for (int attempt = 0; attempt < 4; attempt++) {
    // Pass 1: count the tickets of all RUNNABLE processes.
    int total = 0;
    for (p = proc; p < &proc[NPROC]; p++) {
      acquire(&p->lock);
      if (p->state == RUNNABLE)
        total += p->tickets;
      release(&p->lock);
    }
    if (total == 0)
      return 0;

    // Draw the winning ticket, then walk the table to find who holds it.
    int winner = (int)(lottery_rand() % (uint64)total);
    int counter = 0;
    for (p = proc; p < &proc[NPROC]; p++) {
      acquire(&p->lock);
      if (p->state == RUNNABLE) {
        counter += p->tickets;
        if (counter > winner)
          return p; // keep the lock
      }
      release(&p->lock);
    }
  }
  return 0;
}

// Set the calling process's number of tickets (1..LOTTERY_MAX_TICKETS).
int
lottery_set_tickets(int n)
{
  struct proc *p = myproc();

  if (n < 1 || n > LOTTERY_MAX_TICKETS)
    return -1;
  acquire(&p->lock);
  p->tickets = n;
  release(&p->lock);
  return 0;
}
