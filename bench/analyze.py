#!/usr/bin/env python3
"""Turn bench/results/*.csv into summary numbers and figures (bench/figures).

Needs only the Python standard library and matplotlib.
Usage: python3 bench/analyze.py [--no-plots]
"""
import csv, glob, math, os, sys
from collections import defaultdict

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RES = os.path.join(ROOT, "bench", "results")
FIG = os.path.join(ROOT, "bench", "figures")
INT_ROUNDS = 10       # wakeups per interactive job (sched_bench.c)
WINDOW = 100          # ticks (boost experiment)
INSTR_PER_UNIT = 12.5  # time unit = 100 ns; -icount shift=3 -> 8 ns per instr

jobs, scheds = [], []


def load():
    for fn in sorted(glob.glob(os.path.join(RES, "*.csv"))):
        for r in csv.reader(open(fn)):
            if r[1] == "J":
                s, _, exp, a, b, rep, kind = r[:7]
                v = list(map(int, r[7:]))
                jobs.append(dict(sched=s, exp=exp, a=int(a), b=int(b),
                                 rep=int(rep), kind=kind, arrival=v[0],
                                 first=v[1], finish=v[2], cpu=v[3], runnable=v[4],
                                 sleep=v[5], switches=v[6], maxwait=v[7],
                                 extra=v[8]))
            elif r[1] == "S":
                s, _, exp, a, b, rep = r[:6]
                v = list(map(int, r[6:]))
                scheds.append(dict(sched=s, exp=exp, a=int(a), b=int(b),
                                   rep=int(rep), ticks=v[0], decisions=v[1],
                                   dtime=v[2], tcalls=v[3], ttime=v[4],
                                   boosts=v[5], btime=v[6], stime=v[7],
                                   units=v[8]))


def mean(x):
    x = list(x)
    return sum(x) / len(x) if x else float("nan")


def std(x):
    x = list(x)
    if len(x) < 2:
        return 0.0
    m = mean(x)
    return math.sqrt(sum((i - m) ** 2 for i in x) / (len(x) - 1))


def per_rep(sched, exp, a, b, kind, fn):
    """Per-repetition mean of fn(job) over the jobs of one kind."""
    reps = defaultdict(list)
    for j in jobs:
        if (j["sched"], j["exp"], j["a"], j["b"], j["kind"]) == (sched, exp, a, b, kind):
            reps[j["rep"]].append(fn(j))
    return [mean(v) for _, v in sorted(reps.items())]


def ms(v):
    return mean(v), std(v)


turn = lambda j: j["finish"] - j["arrival"]
resp = lambda j: j["first"] - j["arrival"]
wait = lambda j: j["runnable"]
delay = lambda j: j["extra"] / INT_ROUNDS   # extra ticks per wakeup


def srows(sched, exp, a, b):
    return [s for s in scheds if (s["sched"], s["exp"], s["a"], s["b"]) == (sched, exp, a, b)]


def overhead(sched, exp, a, b):
    """Mean per-repetition overhead figures (instructions / percent)."""
    rows = srows(sched, exp, a, b)
    f = lambda g: mean(g(s) for s in rows)
    return dict(
        dec_cost=f(lambda s: s["dtime"] / max(s["decisions"], 1)) * INSTR_PER_UNIT,
        tick_cost=f(lambda s: s["ttime"] / max(s["tcalls"], 1)) * INSTR_PER_UNIT,
        boost_cost=f(lambda s: s["btime"] / max(s["boosts"], 1)) * INSTR_PER_UNIT,
        stats_cost=f(lambda s: s["stime"] / max(s["ticks"], 1)) * INSTR_PER_UNIT,
        dec_pct=f(lambda s: 100.0 * s["dtime"] / s["units"]),
        tick_pct=f(lambda s: 100.0 * s["ttime"] / s["units"]),
        boost_pct=f(lambda s: 100.0 * s["btime"] / s["units"]),
        stats_pct=f(lambda s: 100.0 * s["stime"] / s["units"]),
        decisions=f(lambda s: s["decisions"]), ticks=f(lambda s: s["ticks"]),
        n=len(rows))


def summary():
    out = []
    p = out.append
    p("== mix: interactive wakeup delay (ticks/wakeup), CPU-bound turnaround, response")
    for ni in (1, 3):
        for nh in (2, 4, 8):
            line = "nh=%d ni=%d" % (nh, ni)
            for s in ("RR", "MLFQ"):
                d = ms(per_rep(s, "mix", nh, ni, "int", delay))
                t = ms(per_rep(s, "mix", nh, ni, "cpu", turn))
                r = ms(per_rep(s, "mix", nh, ni, "cpu", resp))
                w = ms(per_rep(s, "mix", nh, ni, "cpu", wait))
                line += " | %s delay %.2f±%.2f cputurn %.1f±%.1f cpuresp %.1f cpuwait %.1f" % (s, d[0], d[1], t[0], t[1], r[0], w[0])
            p(line)
    p("== short: short turnaround/response, long turnaround")
    for nl in (1, 2, 4):
        for ns in (2, 4, 8):
            line = "nl=%d ns=%d" % (nl, ns)
            for s in ("RR", "MLFQ"):
                st = ms(per_rep(s, "short", nl, ns, "short", turn))
                sr = ms(per_rep(s, "short", nl, ns, "short", resp))
                lt = ms(per_rep(s, "short", nl, ns, "cpu", turn))
                line += " | %s short %.1f±%.1f resp %.1f long %.1f±%.1f" % (s, st[0], st[1], sr[0], lt[0], lt[1])
            p(line)
    p("== boost: long-job CPU share, max wait, short turnaround, shorts/window")
    for s, ivs in (("RR", (0,)), ("MLFQ", (0, 5, 10, 20, 50, 100))):
        for i in ivs:
            share = ms(per_rep(s, "boost", i, 0, "cpu", lambda j: 100.0 * j["cpu"] / j["extra"]))
            mw = ms(per_rep(s, "boost", i, 0, "cpu", lambda j: j["maxwait"]))
            st = ms(per_rep(s, "boost", i, 0, "short", turn))
            cnt = mean(sum(1 for j in jobs if (j["sched"], j["exp"], j["a"], j["kind"], j["rep"]) == (s, "boost", i, "short", r)) for r in range(10))
            p("%s interval=%3d share %.1f±%.1f%% maxwait %.1f±%.1f shortturn %.2f±%.2f shorts/window %.1f" % (s, i, share[0], share[1], mw[0], mw[1], st[0], st[1], cnt))
    p("== levels (a=levels, b=first allotment): int delay, short turn, long turn")
    for s, cfgs in (("RR", [(3, 1)]), ("MLFQ", [(l, q) for l in (1, 2, 3, 4) for q in (1, 2, 4)])):
        for (l, q) in cfgs:
            d = ms(per_rep(s, "levels", l, q, "int", delay))
            st = ms(per_rep(s, "levels", l, q, "short", turn))
            lt = ms(per_rep(s, "levels", l, q, "cpu", turn))
            p("%s levels=%d q0=%d delay %.2f±%.2f short %.1f±%.1f long %.1f±%.1f" % (s, l, q, d[0], d[1], st[0], st[1], lt[0], lt[1]))
    p("== scale: n equal jobs: turnaround, spread of finish, switches/job, overhead")
    for n in (1, 2, 4, 8, 16, 32):
        line = "n=%2d" % n
        for s in ("RR", "MLFQ"):
            t = ms(per_rep(s, "scale", n, 0, "cpu", turn))
            sw = ms(per_rep(s, "scale", n, 0, "cpu", lambda j: j["switches"]))
            o = overhead(s, "scale", n, 0)
            line += " | %s turn %.1f±%.1f sw/job %.1f dec %.0f tick %.0f boost %.0f stats %.0f instr | pct dec %.3f tick %.3f boost %.3f stats %.3f" % (
                s, t[0], t[1], sw[0], o["dec_cost"], o["tick_cost"], o["boost_cost"], o["stats_cost"], o["dec_pct"], o["tick_pct"], o["boost_pct"], o["stats_pct"])
        p(line)
    return "\n".join(out)


def checks():
    """Expected behaviours, checked against the measurements."""
    out = []

    def chk(name, ok, detail):
        out.append((name, "PASS" if ok else "FAIL", detail))

    d = lambda s_, a, b: ms(per_rep(s_, "mix", a, b, "int", delay))[0]
    chk("RR: wakeup delay of an interactive job = (CPU-bound jobs - 1) ticks",
        all(abs(d("RR", n, 3) - (n - 1)) < 0.05 for n in (2, 4, 8)),
        "RR delay %s" % [round(d("RR", n, 3), 2) for n in (2, 4, 8)])
    chk("MLFQ: interactive wakeup delay below 1 tick in every mix",
        all(d("MLFQ", n, i) < 1.0 for n in (2, 4, 8) for i in (1, 3)),
        "max %.2f ticks" % max(d("MLFQ", n, i) for n in (2, 4, 8) for i in (1, 3)))
    st = lambda s_, a, b: ms(per_rep(s_, "short", a, b, "short", turn))[0]
    lt = lambda s_, a, b: ms(per_rep(s_, "short", a, b, "cpu", turn))[0]
    cfg = [(nl, ns) for nl in (1, 2, 4) for ns in (2, 4, 8)]
    chk("MLFQ: short jobs behind long jobs finish sooner than under RR (9 configs)",
        all(st("MLFQ", *c) < st("RR", *c) for c in cfg),
        "gain %.0f%% to %.0f%%" % (min(100 * (1 - st("MLFQ", *c) / st("RR", *c)) for c in cfg), max(100 * (1 - st("MLFQ", *c) / st("RR", *c)) for c in cfg)))
    chk("MLFQ: long jobs are not delayed (within 1 tick of RR, 9 configs)",
        all(lt("MLFQ", *c) <= lt("RR", *c) + 1 for c in cfg),
        "worst difference %+.1f ticks" % max(lt("MLFQ", *c) - lt("RR", *c) for c in cfg))
    sh = lambda i: ms(per_rep("MLFQ", "boost", i, 0, "cpu", lambda j: 100.0 * j["cpu"] / j["extra"]))[0]
    mw = lambda i: ms(per_rep("MLFQ", "boost", i, 0, "cpu", lambda j: j["maxwait"]))[0]
    chk("MLFQ without boost: the long job starves (share < 5%, waits > 90 ticks)",
        sh(0) < 5 and mw(0) > 90, "share %.1f%%, longest wait %.0f ticks" % (sh(0), mw(0)))
    chk("MLFQ with boost interval I: longest wait is at most I ticks",
        all(mw(i) <= i for i in (5, 10, 20, 50, 100)),
        "waits %s" % [round(mw(i), 1) for i in (5, 10, 20, 50, 100)])
    shares = [sh(i) for i in (5, 10, 20, 50, 100, 0)]
    chk("MLFQ: long-job share grows as the boost interval shrinks",
        all(shares[k] > shares[k + 1] for k in range(5)),
        "shares %s %%" % [round(x, 1) for x in shares])
    tr = lambda s_, n: ms(per_rep(s_, "scale", n, 0, "cpu", turn))[0]
    chk("Equal CPU-bound jobs: MLFQ mean turnaround is not worse than RR (n = 1..32)",
        all(tr("MLFQ", n) <= 1.01 * tr("RR", n) for n in (1, 2, 4, 8, 16, 32)),
        "MLFQ vs RR: %s %%" % [round(100 * (tr("MLFQ", n) / tr("RR", n) - 1), 1) for n in (1, 2, 4, 8, 16, 32)])
    chk("One level with a 1-tick allotment behaves like round robin",
        abs(ms(per_rep("MLFQ", "levels", 1, 1, "int", delay))[0] - ms(per_rep("RR", "levels", 3, 1, "int", delay))[0]) < 0.05,
        "delay %.2f vs %.2f" % (ms(per_rep("MLFQ", "levels", 1, 1, "int", delay))[0], ms(per_rep("RR", "levels", 3, 1, "int", delay))[0]))
    bad = [j for j in jobs if j["finish"] >= 0 and abs((j["finish"] - j["arrival"]) - (j["cpu"] + j["runnable"] + j["sleep"])) > 3]
    n_all = sum(1 for j in jobs if j["finish"] >= 0)
    chk("Time accounting: turnaround = CPU + runnable + sleeping (within 3 ticks)",
        len(bad) <= 0.01 * n_all, "%d of %d jobs outside" % (len(bad), n_all))
    ints = [j for j in jobs if j["kind"] == "int"]
    dbl = [j for j in ints if j["runnable"] + j["sleep"] > (j["finish"] - j["arrival"]) + 1]
    chk("Waiting excludes sleeping: sleep is recorded and never also billed as waiting",
        min(j["sleep"] for j in ints) >= 9 and not dbl,
        "min sleep %d ticks; %d of %d interactive jobs double-count" % (min(j["sleep"] for j in ints), len(dbl), len(ints)))
    return out


def plots():
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    os.makedirs(FIG, exist_ok=True)
    plt.rcParams.update({"font.size": 7, "axes.titlesize": 7.5, "axes.labelsize": 7,
                         "legend.fontsize": 6, "xtick.labelsize": 6.5,
                         "ytick.labelsize": 6.5, "axes.grid": True,
                         "grid.alpha": 0.3, "lines.linewidth": 1.2,
                         "lines.markersize": 3.5})
    RRC, MLC = "#7a7a7a", "#1f6fb4"
    W = 7.0

    def line(ax, xs, data, color, ls, marker, label):
        m = [d[0] for d in data]
        e = [d[1] for d in data]
        ax.errorbar(xs, m, yerr=e, color=color, ls=ls, marker=marker,
                    capsize=1.5, label=label)

    def save(fig, name):
        fig.tight_layout(pad=0.4)
        fig.savefig(os.path.join(FIG, name + ".pdf"))
        fig.savefig(os.path.join(FIG, name + ".png"), dpi=200)
        plt.close(fig)

    # Fig 1: mix
    nhs = [2, 4, 8]
    fig, ax = plt.subplots(1, 2, figsize=(W, 1.85))
    for s_, c, ls, mk in (("RR", RRC, "--", "s"), ("MLFQ", MLC, "-", "o")):
        line(ax[0], nhs, [ms(per_rep(s_, "mix", n, 3, "int", delay)) for n in nhs], c, ls, mk, s_ + ": interactive wakeup delay")
    # first-run response of CPU-bound jobs is identical under both policies
    line(ax[0], nhs, [ms(per_rep("RR", "mix", n, 3, "cpu", resp)) for n in nhs], "black", ":", "^", "CPU-bound first-run response (RR = MLFQ)")
    ax[0].set_xlabel("CPU-bound jobs (3 interactive jobs)")
    ax[0].set_ylabel("response time (ticks)")
    ax[0].set_xticks(nhs)
    ax[0].legend(loc="upper left")
    ax[0].set_title("(a) Response time by job class")
    wd = 0.35
    for k, (s_, c) in enumerate((("RR", RRC), ("MLFQ", MLC))):
        d = [ms(per_rep(s_, "mix", n, 3, "cpu", turn)) for n in nhs]
        ax[1].bar([i + (k - 0.5) * wd for i in range(3)], [x[0] for x in d], wd,
                  yerr=[x[1] for x in d], color=c, label=s_, capsize=1.5)
    ax[1].set_xticks(range(3)); ax[1].set_xticklabels(nhs)
    ax[1].set_xlabel("CPU-bound jobs (3 interactive jobs)")
    ax[1].set_ylabel("CPU-bound turnaround (ticks)")
    ax[1].legend(loc="upper left")
    ax[1].set_title("(b) Cost to CPU-bound jobs")
    save(fig, "fig_mix")

    # Fig 2: short behind long
    nss = [2, 4, 8]
    cols = {1: "#2a9d8f", 2: "#e9a03b", 4: "#c0392b"}
    fig, ax = plt.subplots(1, 2, figsize=(W, 1.85))
    for nl in (1, 2, 4):
        for s_, ls, mk in (("RR", "--", "s"), ("MLFQ", "-", "o")):
            line(ax[0], nss, [ms(per_rep(s_, "short", nl, n, "short", turn)) for n in nss], cols[nl], ls, mk, "%s, %d long" % (s_, nl))
            line(ax[1], nss, [ms(per_rep(s_, "short", nl, n, "short", resp)) for n in nss], cols[nl], ls, mk, "%s, %d long" % (s_, nl))
    for a_, t, y in ((ax[0], "(a) Turnaround of short jobs", "turnaround (ticks)"),
                     (ax[1], "(b) Response time of short jobs", "response (ticks)")):
        a_.set_xlabel("short jobs arriving behind the long jobs"); a_.set_ylabel(y)
        a_.set_xticks(nss); a_.set_title(t)
    ax[0].legend(ncol=2, loc="lower right")
    save(fig, "fig_short")

    # Fig 3: boost
    ivs = [5, 10, 20, 50, 100, 0]  # 0 = boost off = infinite interval, plotted last
    xl = ["5", "10", "20", "50", "100", "off"]
    xi = list(range(len(ivs)))
    fig, ax = plt.subplots(1, 3, figsize=(W, 1.85))
    quants = (
        (lambda s_, i: ms(per_rep(s_, "boost", i, 0, "cpu", lambda j: 100.0 * j["cpu"] / j["extra"])), "long job CPU share (%)", "(a) Long job: CPU share"),
        (lambda s_, i: ms(per_rep(s_, "boost", i, 0, "cpu", lambda j: j["maxwait"])), "longest wait (ticks)", "(b) Long job: starvation"),
        (lambda s_, i: ms(per_rep(s_, "boost", i, 0, "short", turn)), "short-job turnaround (ticks)", "(c) Short jobs: turnaround"),
    )
    for a_, (q, yl, t) in zip(ax, quants):
        line(a_, xi, [q("MLFQ", i) for i in ivs], MLC, "-", "o", "MLFQ")
        r = q("RR", 0)[0]
        a_.axhline(r, color=RRC, ls="--", label="RR (%.1f)" % r)
        a_.set_xticks(xi); a_.set_xticklabels(xl)
        a_.set_xlabel("boost interval (ticks)"); a_.set_ylabel(yl); a_.set_title(t)
        a_.legend(loc="best")
    save(fig, "fig_boost")

    # Fig 4: levels / allotment
    lv = [1, 2, 3, 4]
    qc = {1: "#2a9d8f", 2: "#e9a03b", 4: "#c0392b"}
    fig, ax = plt.subplots(1, 3, figsize=(W, 1.85))
    qs = (
        ("int", delay, "wakeup delay (ticks)", "(a) Interactive jobs"),
        ("short", turn, "short-job turnaround (ticks)", "(b) Short jobs"),
        ("cpu", turn, "long-job turnaround (ticks)", "(c) Long CPU-bound jobs"),
    )
    for a_, (kind, fn, yl, t) in zip(ax, qs):
        for q0 in (1, 2, 4):
            line(a_, lv, [ms(per_rep("MLFQ", "levels", l, q0, kind, fn)) for l in lv], qc[q0], "-", "o", "first allotment %d" % q0)
        r = ms(per_rep("RR", "levels", 3, 1, kind, fn))[0]
        a_.axhline(r, color=RRC, ls="--", label="RR (%.1f)" % r)
        a_.set_xticks(lv); a_.set_xlabel("number of levels"); a_.set_ylabel(yl); a_.set_title(t)
    ax[0].legend(loc="upper right")
    save(fig, "fig_levels")

    # Fig 5: overhead
    ns = [1, 2, 4, 8, 16, 32]
    fig, ax = plt.subplots(1, 3, figsize=(W, 1.85))
    for s_, c, ls, mk in (("RR", RRC, "--", "s"), ("MLFQ", MLC, "-", "o")):
        o = [overhead(s_, "scale", n, 0) for n in ns]
        ax[0].plot(ns, [x["dec_cost"] for x in o], color=c, ls=ls, marker=mk, label=s_)
        ax[1].plot(ns, [x["tick_cost"] for x in o], color=c, ls=ls, marker=mk, label=s_)
        d = [ms(per_rep(s_, "scale", n, 0, "cpu", lambda j: j["switches"])) for n in ns]
        line(ax[2], ns, d, c, ls, mk, s_)
    ax[0].set_yscale("log"); ax[1].set_yscale("log")
    ax[0].set_ylabel("instructions per decision"); ax[0].set_title("(a) Cost of choosing a process")
    ax[1].set_ylabel("instructions per tick"); ax[1].set_title("(b) Per-tick policy cost")
    ax[2].set_ylabel("context switches per job"); ax[2].set_title("(c) Context switches")
    for a_ in ax:
        a_.set_xscale("log", base=2); a_.set_xticks(ns); a_.set_xticklabels(ns)
        a_.set_xlabel("equal CPU-bound jobs"); a_.legend(loc="best")
    save(fig, "fig_overhead")


if __name__ == "__main__":
    load()
    text = summary()
    open(os.path.join(RES, "summary.txt"), "w").write(text + "\n")
    print(text if "--quiet" not in sys.argv else "summary written")
    ck = checks()
    with open(os.path.join(RES, "checks.txt"), "w") as f:
        for n, r, dt in ck:
            f.write("%s | %s | %s\n" % (r, n, dt))
    for n, r, dt in ck:
        print("%s  %s  [%s]" % (r, n, dt))
    if "--no-plots" not in sys.argv:
        plots()
        print("figures written to", FIG)
