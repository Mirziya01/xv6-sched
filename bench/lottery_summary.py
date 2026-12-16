#!/usr/bin/env python3
"""Compare the lottery scheduler with RR and MLFQ (mix, short and scale experiments).

Reads bench/results/RR.csv, MLFQ.csv and bench/results/lottery/LOTTERY.csv.
Usage: python3 bench/lottery_summary.py
"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import analyze as A

A.load()                                    # RR and MLFQ
A.RES = os.path.join(A.RES, "lottery")
A.load()                                    # LOTTERY
S = ("RR", "MLFQ", "LOTTERY")
out = []
p = out.append
p("== mix: interactive wakeup delay (ticks per wakeup), CPU-bound turnaround")
for nh in (2, 4, 8):
    line = "nh=%d ni=1" % nh
    for s in S:
        d = A.ms(A.per_rep(s, "mix", nh, 1, "int", A.delay))
        t = A.ms(A.per_rep(s, "mix", nh, 1, "cpu", A.turn))
        line += " | %s delay %.2f+-%.2f cputurn %.1f+-%.1f" % (s, d[0], d[1], t[0], t[1])
    p(line)
p("== short: short-job turnaround, response, long-job turnaround")
for nl in (1, 2, 4):
    for ns in (2, 4, 8):
        line = "nl=%d ns=%d" % (nl, ns)
        for s in S:
            st = A.ms(A.per_rep(s, "short", nl, ns, "short", A.turn))
            sr = A.ms(A.per_rep(s, "short", nl, ns, "short", A.resp))
            lt = A.ms(A.per_rep(s, "short", nl, ns, "cpu", A.turn))
            line += " | %s short %.1f+-%.1f resp %.1f long %.1f+-%.1f" % (s, st[0], st[1], sr[0], lt[0], lt[1])
        p(line)
p("== scale: n equal 10-tick jobs: mean turnaround, spread between jobs, decision cost (instructions)")
for n in (1, 2, 4, 8, 16, 32):
    line = "n=%2d" % n
    for s in S:
        t = A.ms(A.per_rep(s, "scale", n, 0, "cpu", A.turn))
        rows = A.srows(s, "scale", n, 0)
        dec = A.mean(r["dtime"] / max(r["decisions"], 1) * A.INSTR_PER_UNIT for r in rows)
        line += " | %s turn %.1f+-%.1f decision %.0f instr" % (s, t[0], t[1], dec)
    p(line)
text = "\n".join(out)
open(os.path.join(os.path.dirname(A.RES), "lottery_summary.txt"), "w").write(text + "\n")
print(text)
