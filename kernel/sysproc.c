#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "proc.h"
#include "vm.h"
#include "pstat.h"
#include "schedstat.h"

extern struct proc proc[NPROC];

uint64
sys_exit(void)
{
  int n;
  argint(0, &n);
  kexit(n);
  return 0; // not reached
}

uint64
sys_getpid(void)
{
  return myproc()->pid;
}

uint64
sys_fork(void)
{
  return kfork();
}

uint64
sys_wait(void)
{
  uint64 p;
  argaddr(0, &p);
  return kwait(p, 0);
}

uint64
sys_waitpinfo(void)
{
  uint64 status, st;

  argaddr(0, &status);
  argaddr(1, &st);
  return kwait(status, st);
}

uint64
sys_sbrk(void)
{
  uint64 addr;
  int t;
  int n;

  argint(0, &n);
  argint(1, &t);
  addr = myproc()->sz;

  if (t == SBRK_EAGER || n < 0) {
    if (growproc(n) < 0) {
      return -1;
    }
  } else {
    // Lazily allocate memory for this process: increase its memory
    // size but don't allocate memory. If the processes uses the
    // memory, vmfault() will allocate it.
    if (addr + n < addr)
      return -1;
    if (addr + n > TRAPFRAME)
      return -1;
    myproc()->sz += n;
  }
  return addr;
}

uint64
sys_pause(void)
{
  int n;
  uint ticks0;

  argint(0, &n);
  if (n < 0)
    n = 0;
  acquire(&tickslock);
  ticks0 = ticks;
  while (ticks - ticks0 < n) {
    if (killed(myproc())) {
      release(&tickslock);
      return -1;
    }
    sleep_prepare(&ticks);
    release(&tickslock);
    sleep();
    acquire(&tickslock);
  }
  release(&tickslock);
  return 0;
}

uint64
sys_kill(void)
{
  int pid;

  argint(0, &pid);
  return kkill(pid);
}

// return how many clock tick interrupts have occurred
// since start.
uint64
sys_uptime(void)
{
  uint xticks;

  acquire(&tickslock);
  xticks = ticks;
  release(&tickslock);
  return xticks;
}

uint64
sys_getpinfo(void)
{
  int pid;
  uint64 addr;
  struct pstat st;
  struct proc *p;

  argint(0, &pid);
  argaddr(1, &addr);

  for (p = proc; p < &proc[NPROC]; p++) {
    acquire(&p->lock);
    if (p->state != UNUSED && p->pid == pid) {
      fill_pstat(p, &st);
      release(&p->lock);
      if (copyout(myproc()->pagetable, myproc()->sz, addr, (char *)&st,
                  sizeof(st)) < 0)
        return -1;
      return 0;
    }
    release(&p->lock);
  }
  return -1;
}

// schedctl(op, a, b): configure the scheduler (see schedstat.h).
uint64
sys_schedctl(void)
{
  int op, a, b;

  argint(0, &op);
  argint(1, &a);
  argint(2, &b);
  if (op == SC_SET_TICKETS)
    return lottery_set_tickets(a);
  return mlfq_ctl(op, a, b);
}

// getschedstat(&s): copy the scheduling-overhead counters to user space.
uint64
sys_getschedstat(void)
{
  uint64 addr;
  struct schedstat s;

  argaddr(0, &addr);
  schedstat_snapshot(&s);
  if (copyout(myproc()->pagetable, myproc()->sz, addr, (char *)&s, sizeof(s)) <
      0)
    return -1;
  return 0;
}
