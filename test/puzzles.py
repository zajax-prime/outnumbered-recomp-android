#!/usr/bin/env python3
"""Open and answer every math puzzle in the headless probe build.

    cmake -S . -B /tmp/probe -G Ninja -DSSO_SDL=OFF -DSSO_PUZZLE_PROBE=ON && ninja -C /tmp/probe
    python3 test/puzzles.py /tmp/probe/sso /path/to/game /tmp/puzzles [--quick] [--procs N]

The game reseeds its random numbers with 1-10 before each puzzle and makes one more random
choice of 4 per type, so there are 10 types x 2 variants x 4 kinds of sum x 10 seeds x 4 picks
= 3200 problems. --quick runs seed 1 only (320).
Seeds 1-6 type the right answer, 7-8 a wrong answer first, 9-10 use the calculator.
--mode m instead misses each type, variant and kind of sum on purpose (three wrong answers).
The output folder gets screenshots with game content: keep it outside the repo.
Exit code 0 only if every puzzle ran and got the right verdict with nothing unconverted."""
import argparse, os, re, shutil, subprocess, sys, time

KEYS = ("enter@4000,enter@6000,enter@8000,enter@10000,enter@13000,up@17000,up@18000,"
        "enter@19000,enter@22000,enter@25000,enter@28000")      # title to a new game as the first saved player
NAMES = ["Map", "Bar graph", "Prize is Right", "Spinner", "Great Eight", "Volume settings",
         "Stock list", "Equipment List", "Line graph", "Video cassettes"]
PICKS = range(4)
BAD = re.compile(r"\[tmpl\]|\[stub\]|\[DIV0\]|UNIMPLEMENTED|[Nn]o function|dispatch miss")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("sso"); ap.add_argument("game"); ap.add_argument("out")
    ap.add_argument("--quick", action="store_true"); ap.add_argument("--procs", type=int, default=60)
    ap.add_argument("--mode", choices="rwcm", help="use only this way of answering")
    ap.add_argument("--no-shots", action="store_true")
    a = ap.parse_args()
    out = os.path.abspath(a.out)
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    if out.startswith(root + os.sep):
        sys.exit("choose an output folder outside the repo: it will hold game content")
    os.makedirs(out)                                            # never reuse or clear a folder
    jobs = [(t, v, l, s, p, "r" if s < 7 else "w" if s < 9 else "c")
            for s in range(1, 2 if a.quick else 11) for p in PICKS for l in range(4) for v in range(2) for t in range(10)]
    if a.mode == "m":                                           # three wrong answers: one per type, variant and kind of sum
        jobs = [j[:5] + ("m",) for j in jobs if j[3] == 1 and j[4] == 0]
    elif a.mode:
        jobs = [j for j in jobs if j[5] == a.mode]
    n = min(a.procs, len(jobs)); runs = []
    for i in range(n):
        mine = jobs[i::n]; d = os.path.join(out, f"run{i:02d}")
        shutil.copytree(a.game, d + "/game"); os.makedirs(d + "/work")
        env = dict(os.environ, SSO_KEYSEQ=KEYS, SSO_SECONDS=str(60 + 12 * len(mine)),
                   SSO_PROBE=";".join("%d,%d,%d,%d,%d,%s" % j for j in mine))
        if not a.no_shots:
            env["SSO_PROBE_OUT"] = out + "/"
        runs.append((mine, d, subprocess.Popen([os.path.abspath(a.sso), "game"], cwd=d, env=env,
                                               stdout=subprocess.DEVNULL, stderr=open(d + "/log", "w"))))
    ok, bad, notes = 0, [], []
    for mine, d, p in runs:
        p.wait()
        log = open(d + "/log", errors="replace").read()
        got = {}
        for m in re.finditer(r"PROBE t=(\d+) v=(\d+) o=(\d+) s=(\d+) p=(\d+) mode=(.) answer=(-?\d+) status=(\d+) retried=(\d) calc=(\d)", log):
            got[tuple(map(int, m.groups()[:5])) + (m[6],)] = (int(m[7]), int(m[8]), int(m[9]), int(m[10]))
        notes += [os.path.basename(d) + ": " + x for x in log.splitlines() if BAD.search(x)]
        for j in mine:
            r = got.get(j)
            want = (3, 2) if j[5] == "m" else (2, int(j[5] == "w"))      # status 3 = missed
            if r and r[1:3] == want and (j[5] != "c" or r[3] == 1):
                ok += 1
            else:
                bad.append((j, r))
    print(f"{ok}/{len(jobs)} puzzles opened, answered and marked as expected")
    for j, r in bad:
        print("FAIL type %d (%s) variant %d sum %d seed %d pick %d mode %s:" % (j[0], NAMES[j[0]], *j[1:]),
              "never finished" if r is None else f"answer={r[0]} status={r[1]} retried={r[2]} calculator={r[3]}")
    for x in sorted(set(notes)):
        print("NOTE", x)
    sys.exit(1 if bad or notes else 0)


if __name__ == "__main__":
    main()
