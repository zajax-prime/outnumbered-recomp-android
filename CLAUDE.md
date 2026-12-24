# OutNumbered! recomp: gamepad and Android fork

Fork of FlapjackRetro/outnumbered-recomp, a native C conversion of the 1990 DOS game.
Findings, input design and milestones: `docs/feasibility.md`. Changes: `docs/CHANGELOG.md`. Upstream notes: `NOTES.md`.

## Goal

- PC: play the whole game on a gamepad, with no mouse or typing.
- AYN Thor (Android 13, arm64): game on the top screen, touch number pad on the
  bottom screen (1240x1080).
- Keep an original mode that plays exactly like the DOS game.

## Rules

- **Never commit or push game files, generated C, or builds and screenshots containing
  game content.** This repo is public. APKs and `sso` binaries contain game code.
- Keep the game outside the repo folder.
- Check the staged files before every commit and push: `git diff --cached --name-only`.
- Work on a branch (see Branches and tags). No PRs or issues, and no contact with the upstream author.
- If something fails or can't be tested, say so plainly.
- Keep `LICENSE`, `NOTICE` and `third_party/ymfm/LICENSE` intact.

## Branches and tags

Same way of working as the owner's `zr_freezone` project.

- `main` holds finished milestones only. Never rewrite it.
- Each milestone in `docs/feasibility.md` gets one branch from `main`, e.g. `milestone-4-thor-probe`.
  Commit after each working step, with the checks passing. Push at the end of each session.
- **Ask the owner before every merge to `main` and before every tag.** Merge with `git merge --no-ff`,
  then delete the branch.
- Small fixes outside a milestone: `bugfix/<topic>` or `docs/<topic>`, merged the same way. A change that
  both `main` and a milestone need goes into `main` once, then `main` is merged into the milestone.
- Tags are annotated and named: `v0.<milestone>-<name>`, e.g. `v0.2-gamepad`, set when the owner approves
  the milestone. If it has anything to try, that is after they tried it on a real pad or the Thor.
  Source only: never attach builds.
- Update `docs/CHANGELOG.md` and the milestone table with each finished milestone.
- The original author's updates come in on an `upstream-sync` branch: `git remote add upstream
  https://github.com/FlapjackRetro/outnumbered-recomp.git`, fetch, merge `upstream/main`, test.
  Never push to `upstream`.
- If a session starts on a generated name such as `claude/<random>`, ask the owner to approve a proper
  name before pushing.

## Build and test (Ubuntu 24.04, all verified)

```
sudo apt-get install build-essential cmake ninja-build libsdl2-dev xvfb xdotool imagemagick
python3 tools/build.py --game /path/to/game     # fetches pcrecomp, lifts, builds build/sso
ctest --test-dir build                          # x87, key queues, keyboard and pad events
cmake -S . -B /tmp/hl -G Ninja -DSSO_SDL=OFF && ninja -C /tmp/hl    # headless; needs gen/
```

Puzzle test: opens and answers all 3,200 math problems, about 10 minutes; `--quick` does 320. Run it
after any change to the lifter or runtime. The output holds game screenshots, so keep it outside the repo.

```
cmake -S . -B /tmp/probe -G Ninja -DSSO_SDL=OFF -DSSO_PUZZLE_PROBE=ON && ninja -C /tmp/probe
python3 test/puzzles.py /tmp/probe/sso /path/to/game /tmp/puzzles
```

Full-game test: 19 runs (a win at every rank, losing, midnight, save and resume, play again, menus),
about 12 minutes in real time. Same build and same rule about the output. `--only NAME` runs some of them.

```
python3 test/fullgame.py /tmp/probe/sso /path/to/game /tmp/games
```

With `--pad` the same games are played entirely on a virtual gamepad, plus zapper, decoder and
new-member runs. That needs a probe build with SDL, i.e. without `-DSSO_SDL=OFF`; no window opens.

Android compile check (NDK r27c from `dl.google.com`; compiles only, makes no APK):

```
cmake -S . -B /tmp/and -G Ninja -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-33 \
  -DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake \
  -DSDL2_DIR=/path/to/sdl2-android-install/lib/cmake/SDL2 && ninja -C /tmp/and sso
```

Build SDL 2.30.11 from source with the same toolchain flags first, and install it.

Run on a **copy** of the game, from a folder **outside the repo**: the game writes saves
into its folder, and the runtime writes `work/` under the current directory.

```
cd /tmp/run && mkdir -p work
xvfb-run -s "-screen 0 1280x960x24" env SDL_AUDIODRIVER=dummy SSO_SECONDS=10 \
  SSO_FRAME=title.ppm /path/to/repo/build/sso /path/to/game-copy
```

`SSO_SECONDS` ends the run through a watchdog, so exit code 3 and a backtrace are normal.

## Input facts

- The two key queues are in `src/recomp/input.c`; SDL events become keys in `frontend_sdl.c`.
  Each queue allows one producer thread and one consumer thread.
- `test/input_expected.txt` records keyboard behaviour from before `input.c`. If `input_events`
  fails, fix the code; do not regenerate the file.
- Exploring reads raw scan codes (`fe_push_raw`); menus and typing read the BIOS queue
  (`fe_push_key`). New input must feed both.
- Raw presses shorter than about 100 ms can be missed while exploring.
- Pads: `gamepad_sdl.c` maps buttons, `input_key()` in `input.c` does the timing. The zapper key gets
  one 340 ms pulse per press; why is explained there. `picker.c` types digits and letters.
- Scripted input: `SSO_KEYSEQ="enter@4000"` (BIOS), `SSO_RAWSEQ="4D@30000,CD@31500"` (raw).
