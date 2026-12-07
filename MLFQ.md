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
