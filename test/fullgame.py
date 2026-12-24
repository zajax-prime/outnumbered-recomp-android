#!/usr/bin/env python3
"""Play whole games from sign-in to the end, using key presses only.

    cmake -S . -B /tmp/probe -G Ninja -DSSO_SDL=OFF -DSSO_PUZZLE_PROBE=ON && ninja -C /tmp/probe
    python3 test/fullgame.py /tmp/probe/sso /path/to/game /tmp/games [--only NAME ...] [--procs N]

Wins a game at each of the 8 ranks, loses one, runs one out of time, saves and resumes one, and goes
through the menus that jump back to the sign-in. Takes about 12 minutes; games run in real time.
Each run gets its own copy of the game. In that copy the members in USERS.DAT are set to the wanted
rank with no saved game, so the game folder needs a USERS.DAT with at least two members.
The output folder gets screenshots with game content: keep it outside the repo.
--pad does everything on a virtual gamepad, typing with the on-screen picker. It needs the same build with SDL
(-DSSO_SDL=ON) and adds runs of its own; no window opens.
Exit code 0 only if every run ended as expected with nothing unconverted."""
import argparse, os, re, shutil, struct, subprocess, sys, threading

BAD = re.compile(r"\[tmpl\]|\[stub\]|\[DIV0\]|\[setjmp\]|UNIMPLEMENTED|[Nn]o function|dispatch miss|did not take the answer|PAD |no object|no door|\[watchdog\] time")
PAD = {}
RANKS = (0, 5000, 30000, 60000, 120000, 200000, 300000, 500000)
REC = 0x91                                                      # bytes per member; score at +9, saved-game flag at +29h
TITLE = "+4000 enter +700 enter +700 enter +700 enter +5000 "
MEMBER = TITLE + "up up enter +1000 "                           # the last member but one
START = MEMBER + "enter +2000 enter +2000 "                     # regular game, then the rank message
YES = "left enter +3000 "                                       # these boxes start on No
RESIGN = "enter +4000 up up enter +1000 enter +2000 enter +4000 "     # Yes to "play again?", then sign in and start
SAVE = "do:+500 f2 down down down down enter +1000 " + YES + "end"

# name, rank, script, checks on the log: text that must appear, and how many games were started
CASES = [(f"win-rank{r}", r, START + "play:win", ["guess=right", "code=4 clues=44444"], 1) for r in range(8)] + [
    ("win-one-code", 0, START + "play:rooms", ["guess=right", "clues=44444"], 1),
    ("win-again", 0, START + "play:codes|do:" + RESIGN + "end", ["guess=right", "SCRIPT END"], 2),
    ("lose-again", 0, START + "play:wrong|do:" + RESIGN + "end", ["guess=wrong", "SCRIPT END"], 2),
    ("lose-quit", 0, START + "play:wrong|do:right enter +1500 " + YES + "+3000 end", ["guess=wrong", "[exit] code 0"], 1),
    ("too-early", 0, START + "play:early", ["decided too early: refused", "guess=right"], 1),
    ("midnight", 0, START + "play:idle", ["guess=none", "clock=1200"], 1),
    ("custom-hardest", 0, MEMBER + "down enter +1500 down right right right enter +500 enter +2500 enter +2000 play:codes", ["guess=right"], 1),
    ("save", 0, START + "play:room|" + SAVE, ["one room done", "[exit] code 0"], 1),
    ("new-player", 0, START + "+3000 f2 down down down enter +1000 " + YES + "up up enter +1000 enter +2000 enter +2000 enter +2000 end", ["SCRIPT END"], 2),
    ("another-game", 0, START + "+3000 f2 down down enter +1000 " + YES + "enter +2000 enter +2000 enter +2000 end", ["SCRIPT END"], 2),
    ("drill", 0, MEMBER + "down down enter +1500 down right right right enter down enter down enter +500 up up up enter +2500 "
     "drill20 +9000 enter +4000 f2 enter +1000 " + YES + "enter +2000 enter +4000 end", ["SCRIPT END drills=20"], 1),
]
PAD_CASES = [                                                   # ten 20 ms taps: at any moment of a shot, and none lost or doubled
    (f"pad-zaps-{gap}", 3, START + "+1500 " + f"zap +{gap} " * 10 + "+1500 end", ["shots=10 "], 1) for gap in (430, 500, 710)] + [
    # the list is full: remove the first name, add one, then solve, drill and win as that member
    ("pad-new-member", 0, TITLE + "enter +1500 enter +1500 enter +1500 left enter +2500 enter +2000 =Annxy +500 bs bs =a +500 enter +2500 "
     "enter +2000 enter +2000 play:codes", ["guess=right", "puzzles=1"], 1),
    ("pad-decoder", 3, START + "+1500 tab +2500 end", ["decoder=1"], 1),
]


def users(path, rank):
    d = bytearray(open(path, "rb").read())
    n = sum(1 for o in range(0, len(d) - REC + 1, REC) if d[o])
    if n < 2:
        sys.exit("USERS.DAT needs at least two members for this test")
    for o in range(0, len(d) - REC + 1, REC):
        if d[o]:
            d[o + 9:o + 13] = struct.pack("<I", RANKS[rank] + (100 if rank else 0)); d[o + 0x29] = 0
    open(path, "wb").write(d)


def play(sso, d, script, shots, secs):
    env = dict(os.environ, **PAD, SSO_KEYSEQ=" ", SSO_SECONDS=str(secs), SSO_PLAY="do:" + script, SSO_PROBE_COV=d + "/reached")
    if shots:
        env["SSO_PROBE_OUT"] = d + "/shot_"
    subprocess.run([sso, "game"], cwd=d, env=env, stdout=subprocess.DEVNULL, stderr=open(d + "/log", "w"))
    return open(d + "/log", errors="replace").read()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("sso"); ap.add_argument("game"); ap.add_argument("out")
    ap.add_argument("--only", nargs="+", metavar="NAME"); ap.add_argument("--procs", type=int, default=20)
    ap.add_argument("--pad", action="store_true"); ap.add_argument("--no-shots", action="store_true")
    a = ap.parse_args()
    sso, out = os.path.abspath(a.sso), os.path.abspath(a.out)
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    if (out + os.sep).startswith(root + os.sep):
        sys.exit("choose an output folder outside the repo: it will hold game content")
    if a.pad:
        PAD.update(SSO_PLAY_PAD="1", SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy", SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS="1")
    cases = [c for c in CASES + PAD_CASES * a.pad if not a.only or c[0] in a.only]
    os.makedirs(out)                                            # never reuse or clear a folder
    results, slots = {}, threading.Semaphore(a.procs)

    def run(name, rank, script, want, games):
        d = os.path.join(out, name); shutil.copytree(a.game, d + "/game"); os.makedirs(d + "/work")
        uf = next(os.path.join(d, "game", f) for f in os.listdir(d + "/game") if f.upper() == "USERS.DAT")
        users(uf, rank)
        with slots:
            log = play(sso, d, script, not a.no_shots, 1500)
            if a.pad:
                want = want + ["pad attached", "gamepad 1:"]
            bad = [w for w in want if w not in log] + [x for x in log.splitlines() if BAD.search(x)]
            if log.count("exploring:") != games:
                bad.append(f"{log.count('exploring:')} games started, expected {games}")
            m = re.search(r"guess=(\w+).* lifetime=(\d+)", log)
            before = RANKS[rank] + (100 if rank else 0)
            if m:                                               # points are kept only after a win, and must reach the disk
                saved = [struct.unpack_from("<I", open(uf, "rb").read(), o + 9)[0] for o in range(0, os.path.getsize(uf) - REC + 1, REC)]
                if (int(m[2]) > before) != (m[1] == "right") or int(m[2]) not in saved:
                    bad.append(f"score: {before} before, {m[2]} after, on disk {saved}")
            if name == "save" and not bad:                      # start the program again and carry on
                left = re.search(r"one room done: (code \d/4, clues \d+), clock (\d+)", log)
                os.rename(d + "/log", d + "/log1"); os.rename(d + "/reached", d + "/reached1")
                log2 = play(sso, d, MEMBER + "enter +1500 enter +2000 enter +2000 play:codes", False, 1500)
                back = re.search(r"exploring: (code \d/4, clues \d+), clock (\d+)", log2)
                if not back or back[1] != left[1] or not 0 <= int(back[2]) - int(left[2]) <= 5:
                    bad.append(f"resumed as {back and back[0]}, saved as {left[0]}")
                if "guess=right" not in log2 or BAD.search(log2):
                    bad.append("the resumed game was not won")
        results[name] = bad
        print(("ok   " if not bad else "FAIL ") + name + "".join("\n       missing or wrong: " + b for b in bad), flush=True)

    ts = [threading.Thread(target=run, args=c) for c in cases]
    [t.start() for t in ts]; [t.join() for t in ts]
    good = sum(not b for b in results.values())
    print(f"{good}/{len(cases)} runs ended as expected")
    sys.exit(good != len(cases))


if __name__ == "__main__":
    main()
