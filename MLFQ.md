## MLFQ scheduler

Branch: `mlfq`

Requirements (Ubuntu): `build-essential`, `gcc-riscv64-linux-gnu`, `perl`,
and QEMU for RISC-V (`qemu-system-misc` on Ubuntu 24.04 and earlier,
`qemu-system-riscv` on newer releases).

Build and run on one CPU:

    make clean
    make qemu CPUS=1 SCHED=MLFQ BOOST=1    # BOOST=0 disables the priority boost

Run `make clean` whenever `SCHED` or `BOOST` changes. Quit QEMU with Ctrl-A, X.
The round robin baseline is `make clean && make qemu CPUS=1 SCHED=RR`.

Tests (at the xv6 prompt):

    mlfq_test 1    a CPU-bound process sinks through the queues
    mlfq_test 2    short jobs arriving behind a long job
    mlfq_test 3    an interactive job next to three CPU hogs
    mlfq_test 4    long job vs. a stream of short jobs (compare BOOST=0 and 1)
    sched_test N L N identical CPU-bound children, with per-process metrics

## Final evaluation (Milestone 4)

Source layout: `kernel/proc.c` only dispatches. The MLFQ policy is in
`kernel/mlfq.c` (`mlfq_pick`, `mlfq_tick`, `mlfq_boost`, `mlfq_ctl`), and the
measurement code is in `kernel/schedstat.c` (per-process snapshots, per-tick
state accounting, scheduling-overhead counters).

New system calls (declared in `user/user.h`):

    schedctl(op, a, b)        set the number of levels, the allotments and the
                              boost interval at run time; reset the counters
    getschedstat(&s)          scheduling-overhead counters (kernel/schedstat.h)

`struct pstat` also reports `runnable_ticks` (waiting for the CPU),
`sleep_ticks` (blocked; not counted as waiting) and `max_wait` (longest streak
of consecutive runnable ticks, a starvation measure).

Reproduce the experiments (needs Python 3 and, for the figures, matplotlib;
`pip install matplotlib`). About 12 minutes in total:

    python3 bench/run_bench.py        # builds RR and MLFQ, runs 10 repetitions
                                      # of every configuration under QEMU
    python3 bench/analyze.py          # summary, behaviour checks, figures

Raw data is written to `bench/results/`, figures to `bench/figures/`. QEMU runs
with `-icount shift=3,sleep=off`, a deterministic virtual 125 MIPS CPU, so the
results do not depend on the host. Run one scheduler or experiment with
`--sched MLFQ --exp mix,short`; `--reps 3` gives a quick check.
Experiments: `mix`, `short`, `boost`, `levels`, `scale` (see `sched_bench.c`).
