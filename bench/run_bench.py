#!/usr/bin/env python3
"""Run the scheduler experiments under QEMU and collect CSV results.

For each scheduler (RR, MLFQ) this builds the kernel, boots it in QEMU on one
CPU and runs `sched_bench` for every configuration of every experiment, with
REPS repetitions each. QEMU runs in deterministic instruction-counting mode
(-icount), so results do not depend on host speed or load and runs are much
faster than real time. Output goes to bench/results/<sched>.csv; each line is
the line printed by sched_bench ("J,..." per job, "S,..." per repetition)
prefixed by the scheduler name.

Usage:
  python3 bench/run_bench.py                      # everything (about 10 min)
  python3 bench/run_bench.py --sched MLFQ --exp mix,short
  python3 bench/run_bench.py --reps 3             # quick check
"""
import argparse, os, select, shutil, subprocess, sys, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "bench", "results")
BUILD = os.path.join(ROOT, "bench", "build")
ICOUNT = "shift=3,sleep=off"  # 1 instruction = 8 ns of virtual time (125 MIPS)

# experiment -> configurations (arguments after the repetition count)
PLAN = {
    "mix":    [(nh, ni) for nh in (2, 4, 8) for ni in (1, 3)],
    "short":  [(nl, ns) for nl in (1, 2, 4) for ns in (2, 4, 8)],
    "scale":  [(n,) for n in (1, 2, 4, 8, 16, 32)],
    "boost":  [(i,) for i in (0, 5, 10, 20, 50, 100)],
    "levels": [(l, q) for l in (1, 2, 3, 4) for q in (1, 2, 4)],
}
# Round robin has no levels and no boost: one baseline run is enough.
RR_PLAN = {"boost": [(0,)], "levels": [(3, 1)]}


def build(sched):
    d = os.path.join(BUILD, sched)
    os.makedirs(d, exist_ok=True)
    subprocess.run(["make", "clean"], cwd=ROOT, check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    r = subprocess.run(["make", "kernel/kernel", "fs.img", "SCHED=" + sched,
                        "CPUS=1"], cwd=ROOT, stdout=subprocess.DEVNULL,
                       stderr=subprocess.PIPE, text=True)
    if r.returncode != 0:
        sys.exit("build failed:\n" + r.stderr[-2000:])
    for f in ("kernel/kernel", "fs.img"):
        shutil.copy(os.path.join(ROOT, f), os.path.join(d, os.path.basename(f)))
    return d


def qemu_cmd(d):
    return ["qemu-system-riscv64", "-machine", "virt", "-bios", "none",
            "-kernel", os.path.join(d, "kernel"), "-m", "128M", "-smp", "1",
            "-nographic", "-global", "virtio-mmio.force-legacy=false",
            "-drive", "file=%s,if=none,format=raw,id=x0,snapshot=on" %
            os.path.join(d, "fs.img"),
            "-device", "virtio-blk-device,drive=x0,bus=virtio-mmio-bus.0",
            "-icount", ICOUNT]


def run_commands(d, cmds, timeout):
    """Boot xv6, type each command at the prompt, return all console output."""
    p = subprocess.Popen(qemu_cmd(d), stdin=subprocess.PIPE,
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                         bufsize=0)
    out, buf, pending = b"", b"", list(cmds)
    t0 = time.time()
    try:
        while time.time() - t0 < timeout:
            r, _, _ = select.select([p.stdout], [], [], 0.5)
            if not r:
                continue
            data = os.read(p.stdout.fileno(), 65536)
            if not data:
                break
            out += data
            buf += data
            if buf.endswith(b"$ "):
                if not pending:
                    break
                p.stdin.write((pending.pop(0) + "\n").encode())
                p.stdin.flush()
                buf = b""
        else:
            sys.exit("timeout; last output:\n" + out.decode(errors="replace")[-500:])
    finally:
        p.kill()
    return out.decode(errors="replace")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--sched", default="RR,MLFQ")
    ap.add_argument("--exp", default=",".join(PLAN))
    ap.add_argument("--reps", type=int, default=10)
    ap.add_argument("--no-build", action="store_true")
    ap.add_argument("--timeout", type=int, default=3000)
    args = ap.parse_args()
    os.makedirs(OUT, exist_ok=True)

    for sched in args.sched.split(","):
        d = os.path.join(BUILD, sched) if args.no_build else build(sched)
        for exp in args.exp.split(","):
            plan = (RR_PLAN if sched == "RR" else PLAN).get(exp, PLAN[exp])
            cmds = ["sched_bench %s %d %s" % (exp, args.reps,
                                              " ".join(map(str, c)))
                    for c in plan]
            t0 = time.time()
            text = run_commands(d, cmds, args.timeout)
            with open(os.path.join(OUT, "raw_%s_%s.log" % (sched, exp)), "w") as f:
                f.write(text)
            rows = [l.strip() for l in text.splitlines()
                    if l.startswith(("J,", "S,"))]
            done = text.count("BENCH_DONE")
            if done != len(cmds):
                print("WARNING: %s %s finished %d of %d configurations" %
                      (sched, exp, done, len(cmds)))
            with open(os.path.join(OUT, sched + ".csv"), "a") as f:
                for l in rows:
                    f.write(sched + "," + l + "\n")
            print("%s %-6s %3d configs, %5d rows, %.0fs" %
                  (sched, exp, len(cmds), len(rows), time.time() - t0))


if __name__ == "__main__":
    main()
