# Lottery scheduler (`SCHED=LOTTERY`)

A proportional-share scheduler in xv6-riscv. Every process holds tickets. At each
scheduling decision the kernel adds up the tickets of all RUNNABLE processes, draws
a random winning ticket number, and runs the process that holds it for one timer
tick. Over many draws a process with `t` of `T` tickets gets about `t/T` of the CPU.
(Waldspurger and Weihl, "Lottery Scheduling", OSDI 1994; `docs/waldspurger.pdf`.)

## Files

| File | What it does |
| --- | --- |
| `kernel/lottery.c` | `lottery_pick()` (sum tickets, draw, walk the table), `lottery_set_tickets()`, the random number generator |
| `kernel/proc.c` | `scheduler()` calls `lottery_pick()` in the lottery build; `kfork()` copies the parent's tickets; new processes start with `LOTTERY_DEFAULT_TICKETS` (10, in `kernel/param.h`) |
| `kernel/proc.h`, `kernel/pstat.h` | `tickets` field in `struct proc` and `struct pstat` |
| `kernel/sysproc.c`, `kernel/schedstat.h` | `schedctl(SC_SET_TICKETS, n, 0)` sets the calling process's tickets (1..1000) |
| `user/lottery_test.c` | CPU share against ticket share |
| `bench/lottery_summary.py` | compares lottery with RR and MLFQ |
| `bench/results/lottery/` | raw results (`LOTTERY.csv`, logs, `shares.txt`) |

## Design notes

* **Time slice** is one timer tick (about 100 ms): `sched_tick()` makes the running
  process yield on every tick, as in round robin, so there is one lottery per tick.
* **Blocked processes.** A sleeping process is not RUNNABLE, so its tickets are not in
  the draw. It does not save anything while blocked: when it wakes it has the same
  tickets as before. (No compensation tickets.) A process that blocks often therefore
  gets less than its ticket share of the CPU.
* **Random numbers.** splitmix64 over an atomic counter with a fixed seed, so runs are
  repeatable on the deterministic emulator (`-icount`). The draw is `rand % total`.
* **Cost.** Like MLFQ, the table (64 slots) is scanned with one lock at a time: once to
  add up tickets, once to find the winner. About 12,400 to 15,200 instructions per
  decision, against 214 to 614 for round robin.
* **Multiple CPUs.** If a process changes state between the two passes, the draw is
  repeated (up to 4 times). The experiments use one CPU.

## Build and run

    make clean && make qemu CPUS=1 SCHED=LOTTERY
    $ lottery_test                  # 3 children with 10, 20, 30 tickets, 60 ticks
    $ lottery_test 100 10           # 10 trials of 100 ticks
    $ lottery_test 100 10 10 90     # children with 10 and 90 tickets

`lottery_test [window ticks] [trials] [tickets of each child ...]`

## Results (QEMU `-icount shift=3,sleep=off`, one CPU)

CPU share against ticket share, 10 trials of 100 ticks (1,000 ticks per row):

| Tickets | Expected | Measured |
| --- | --- | --- |
| 10 : 20 : 30 | 16.7 / 33.3 / 50.0 % | 17.3 / 34.6 / 48.1 % |
| 10 : 90 | 10.0 / 90.0 % | 10.6 / 89.4 % |
| 50 : 100 | 33.3 / 66.7 % | 35.2 / 64.8 % |
| 10 : 10 : 10 : 10 | 25.0 % each | 25.1 / 27.8 / 23.3 / 23.8 % |
| 10 : 20 : 30 : 40 | 10 / 20 / 30 / 40 % | 10.4 / 20.1 / 29.7 / 39.8 % |

Comparison with round robin and MLFQ (`python3 bench/lottery_summary.py`, 10 runs per
configuration, output in `bench/results/lottery_summary.txt`): with equal tickets,
lottery behaves like a randomized round robin. Interactive wakeup delay with 8
CPU-bound jobs is 8.6 +- 2.5 ticks (RR 7.0, MLFQ 0.5), and short-job turnaround
(4 long jobs, 2 short jobs) is 16.0 +- 7.2 (RR 16.0, MLFQ 7.8). The variation between
runs is larger than for RR because the choice is random. Regression: `forktest` and
`usertests` pass (`bench/results/lottery/usertests_LOTTERY.log`).
