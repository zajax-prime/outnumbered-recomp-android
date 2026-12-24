# Feasibility: gamepad on PC, dual-screen on the AYN Thor

Investigation only. No gamepad or Android code has been written.
Evidence labels: **Tested** (run in this session), **Read** (from the source),
**Unverified** (not proven; says what would prove it).

## Verdict

Both goals look practical. Nearly all input passes through two small queues in one
file, and the whole program already compiles for Android arm64 with no source changes.
The parts nobody has proven yet are a packaged app on a real device and the Thor's
bottom screen.

## Licence

- The code is MIT (`LICENSE`, © 2026 FlapjackRetro): use, modify, publish and sell
  are allowed if the copyright and permission notice stay in every copy.
- `NOTICE` credits to keep: operation-neptune-recomp (MIT), pcrecomp (MIT, © 2026
  sp00nz), ymfm (BSD 3-Clause, © 2021 Aaron Giles) and SDL2 (zlib). BSD also requires
  ymfm's notice with binaries, so an app needs a licences screen.
- **Neither the game nor its lifted C is licensed.** A built `sso` or APK contains
  code derived from the game, so builds are for personal use and must not be shared.
  This also rules out uploading builds from public CI.

## What works now

| Check | Result | Status |
|---|---|---|
| Game version | `SSO.EXE`, `TEMPLATE.GRA`, `MOCKET.DAT` match the README's SHA-256 values | Tested |
| Lift and build | 575/575 functions, 0 lift errors; GCC 13.3, SDL2 2.30.0, Ubuntu 24.04 | Tested |
| Unit test | `ctest`: 3/3 pass (x87, key queues, keyboard events) | Tested |
| Title screen | Drawn in a real SDL window under Xvfb; shows V 1.02 | Tested |
| Keyboard, X11 to game | Story, sign-in, menus, halls, zapper, Game room, decoder, drill | Tested |
| Typed answers | Drill: `12` typed for `0+12`, marked correct | Tested |
| Name entry | Typed a new member name (7-character box) and started a game | Tested |
| Dispatch misses | None in the full games, drill, decoder, menus or 3,200 puzzles. The full games reach 496 of 575 functions; the rest are unchecked | Partly tested |
| arm64 code | Cross-built with GCC for aarch64 Linux (headless), run under qemu; six sampled frames, title to menus, byte-identical to x86 | Tested |
| Android compile | NDK r27c, API 33, arm64: SDL 2.30.11 and the full SDL version of `sso` compile and link unmodified. This is a plain executable, not an app | Tested |
| Android C library | Headless static build ran 36 s under qemu, title to walking in the halls. All 20 distinct frames sampled also occur in x86 runs | Tested |
| Sound | Non-silent output on SDL's dummy driver; nobody has listened to it | Partly tested |
| Math challenges | All 3,200 possible problems open, draw and accept the right answer (see below) | Tested |
| Full games | Won from start to finish at all 8 ranks, headless, by a scripted player (see below) | Tested |

One known gap: the lifter reports 1 unresolved call target (`far_13F1_0004`).
Upstream explains it as data decoded as code.

### Math challenges (2026-12-24)

There are 10 puzzle types, each with 2 variants and 4 kinds of sum (add, subtract, multiply,
divide). The game reseeds its random numbers with 1-10 before each one, and makes one more random
choice of 4. That makes 3,200 problems, and `test/puzzles.py` opens and
answers every one of them through the game's own code.

- **Bug found and fixed:** Equipment List hung the game half-way through drawing its table. The
  lifter read a jump table inside the puzzle's drawing module as instructions and lost the code
  after it. Only that module has such a table. Fixed in `lift_modules` (`tools/lift_full.py`).
- **Right answer:** 3,200/3,200 marked correct. In 640 of them a wrong answer came first, and in
  another 640 the on-screen calculator worked the answer out (an add and subtract; `*` and `/`
  were not tried).
- **Three wrong answers:** 80/80 (each type, variant and kind of sum) gave both hints, then the answer.
- **Against the original:** `SSO.EXE` in DOSBox 0.74-3 (EGA) on 160 of the same problems, covering
  every type, variant and kind of sum: same answers, and question screens identical pixel for pixel
  except the blinking cursor.

Not covered: sound, and the puzzles in the SDL window (the test build is headless).

### Full games (2026-12-24)

`test/fullgame.py` plays 19 runs from sign-in to the end. It presses keys only, but reads the
game's memory to know the answers and the hideout, so it proves the game can be finished, not how
hard it is.

- **Bug found and fixed:** after a game ended, "play again? Yes" left the game stuck. The game jumps
  back to the sign-in with C's `setjmp`/`longjmp`, and the converted code returned to the wrong
  place. File menu "Play Another Game" and "Start New Player" use the same jump. Fixed in
  `patch_setjmp` (`tools/lift_full.py`) and `recomp_longjmp` (`runtime16.c`).
- **Won:** one full game at each of the 8 ranks: all five rooms, all four code pieces, the right
  hideout, trophy, and the score saved to disk. Also a customized game at the hardest level.
- **Other endings:** wrong hideout, midnight, and a guess refused for too little evidence.
- **After a game:** play again after a win and after a loss, and quit.
- **Saving:** Exit and Save, restart, resume with the same clues, and win.
- **Drill for Skill:** a set of 20 with all four kinds of sum.
- **Against the original:** the winning ending in DOSBox runs in the same order. Still frames match
  pixel for pixel; moving ones were caught at different moments, so they are not compared. The clock
  showing "12:00 P.M." after a win is in the original too.

Not covered: sound by ear, a whole game in the SDL window (only Start New Player was checked there),
missed drill questions inside a game, the calculator's `*` and `/`, and CGA or Tandy graphics.

## How a key reaches the game

```
SDL event -> fe_run()  [main thread, src/recomp/frontend_sdl.c]
  |-- set1_of() -> fe_push_raw() -> raw queue --> recomp_tick() -> port 60h latch
  |                                           -> run_guest_isr(9) -> fn_0BA6F
  |                                           -> "key is held" flags in DGROUP
  '-- on_keydown() / SDL_TEXTINPUT
        -> fe_push_key() -> BIOS queue --> peek_key() -> bios_int16() -> fn_0BD20 / fn_0BD93
```

The right-hand side runs on the guest thread, in `src/recomp/runtime16.c`.
**The game needs both paths**, depending on the screen:

| Path | Used for | Evidence |
|---|---|---|
| Raw make/break codes | Walking, jumping, doors, zapper | `fn_070D7` polls held flags. BIOS-only Right and Space did nothing; raw codes worked |
| BIOS key queue | Menus, typed answers, names, Tab, F1-F3, Esc, Enter | INT 16h wrappers above |

Held flags: Space `433A`, Up `4334`, Left `4336`, Right `4338`, Home (flip left)
`433C`, PgUp (flip right) `433E`. Ctrl+S toggles sound.

**Short taps are lost.** The walking loop samples the flags about every 100 ms. Of three
20 ms zapper taps one registered; of three 200 ms taps all did. A pad button or touch
key therefore needs a minimum hold.

## Input design

Plug in **directly above the two queues**, on the SDL thread. Going higher (faking SDL
keyboard events) splits one key over KEYDOWN and TEXTINPUT; going lower (writing game
memory) would break original behaviour.

`src/recomp/input.c` holds the queues and turns buttons into keys; `gamepad_sdl.c` reads the pads.
Touch keys will use the same functions:

| Function | Job |
|---|---|
| `input_key(raw, bios, down, source, now)` | The one entry point. Sends the raw make/break **and** the BIOS key |
| `input_tick(now)` | Holds short taps for 120 ms on the raw path; repeats held arrows in menus (after 400 ms, then every 120 ms) |
| `input_release_all(sources, now)` | On pad unplug or focus loss (later: app pause), so nobody walks forever |

- **Keyboard:** the existing `SDL_KEYDOWN/UP/TEXTINPUT` branches of `fe_run()` stay as
  they are and get no minimum hold, so original mode is untouched.
- **Gamepad:** `fe_run()` passes `SDL_CONTROLLER*` events to `pad_event()`. Up to 4 pads, plugged in
  at any time. `--no-pad` turns them off.
- **Zapper:** measured in the game, 60-90 ms presses can get lost and 105 ms or more never did. A shot
  takes about 380 ms, and the game keeps firing while the key is down until the keyboard's
  auto-repeat stops it. A pad has no auto-repeat (a 3 s hold fired 8 shots), so X sends one 340 ms
  pulse per press: one press, one shot.
- **Tested** on a virtual pad (SDL's own), not yet on a real one: `fullgame.py --pad` with every press on
  the pad ended as expected in 22 of 24 runs. Ranks 4 and 7 ran out of game time; both then won twice
  in a rerun. The test player is clumsy and has little time to spare at high ranks, by keyboard too: one
  kind of hit costs 15 game minutes (`fn_0310C`). (Until 2026-12-24 the test let some presses skip the
  pad, so earlier `--pad` results prove less.) Ten 20 ms zapper taps gave
  ten shots at 430, 500 and 710 ms apart; faster tapping cannot, because of the shot's length.
- **Touch pad:** Android's UI thread must *not* call `fe_push_*`: each queue allows only
  one producer. JNI posts with `SDL_PushEvent()` (thread-safe) and `fe_run()` handles it.
- **Repeats:** keep today's rule that a repeat enters the BIOS queue only when it is
  empty; otherwise a held direction delays the zapper.

Pad layout:

| Pad | Key | Pad | Key |
|---|---|---|---|
| D-pad / stick | Arrows | Y | Tab (decoder) |
| A | Enter | L1 / R1 | Home / PgUp (flips) |
| X | Space (zapper) | Start / Select | F2 / F1 |
| B | Esc | R3 | F3 |

Up is both jump and door, as on DOS. The decoder has no Esc exit: choose TV Station.

**Numbers and names** come from an on-screen picker (`picker.c`), opened by pressing the left stick
(L3) and drawn by `fe_run()` over the strip under the game's picture. D-pad or stick chooses, A types,
X deletes, Y changes between digits, capitals and small letters, Start is Enter, B closes.

- That strip is also where the game says "That's right!" and gives hints, so Start hides the picker.
- In a drill it reopens for the next question. The lifter adds one hook for this, at `fn_1108A`
  (`ENTRY_HOOKS` in `tools/lift_full.py`); it only counts questions.
- It hides time, energy and score while open.

**Original mode** switches off pad, touch and overlays. Today that is `--no-pad`. Two current defaults already
differ from a real EGA PC: Tandy music paired with EGA graphics, and a fixed 1991 date.
Original mode should use `--speaker`; whether that is what "exactly like DOS" means is
for the project owner to decide.

## Android blockers, hardest first

| # | Blocker | Detail | Fix |
|---|---|---|---|
| 1 | **Second screen** (hard, unverified) | SDL2's Android project (2.30.11 checked) drives one activity and has no second-display code. Not confirmed that the Thor exposes its bottom panel through `DisplayManager` | Android `Presentation` with plain Java buttons, set non-focusable so touches don't pause SDL. Prove with a small probe app first |
| 2 | **No app project** (medium) | `CMakeLists.txt` builds an executable. Android needs `libmain.so`, a Gradle project, and SDL's `main` rename (`main.c` never includes `SDL.h`) | Separate `android/` folder; build SDL2 from source |
| 3 | **File access** (medium) | The runtime uses `fopen`/`opendir` on a real folder, but Android's file picker returns URIs. Saves are written beside the game data | First run: pick the folder, copy to app-private storage, pass that path to `sso_set_game_dir()`. Add save export |
| 4 | **Pause and resume** (medium) | The game runs on its own thread, so it keeps going when SDL's loop stops. Static state is not reset if the activity restarts in the same process | Park the guest in `recomp_tick()`; release keys; end the process on exit |
| 5 | **Thread ordering on ARM** (fixed) | The queues read an entry with no barrier after checking the write index, so ARM could hand over a stale key. ThreadSanitizer flagged the old queues and passes the new ones; not run on an ARM device | Done: acquire/release atomics in `input.c` |
| 6 | **C library** (easy) | `portable.h` needs `backtrace()`, which Android has only from API 33 (confirmed: API 26 fails). The Thor's Android 13 is API 33 | Stub it, as Windows does |
| 7 | **Debug output** (easy) | stderr is not visible on Android; miss files go to relative `work/`, which is not writable there | Send to logcat and app storage |
| 8 | **Audio** (easy, unverified) | SDL2 handles it; the mixer uses only standard C++ and a pull callback. There is already 50 ms of deliberate delay plus a 1024-frame buffer | Listen and measure on the device |

Not blockers:

- **32/64-bit:** guest memory is a byte array with fixed-width types. x86-64 and arm64
  gave identical frames.
- **Compiler:** NDK Clang 18 builds everything; the only inline assembly is an
  empty barrier. ARM's unsigned plain `char` caused no difference in the qemu run.
- **Stack:** the 512 MB guest stack is reserved, not used up front, and worked under
  qemu, including with Android's C library. Still to be checked on a device.
- **Speed:** the guest is capped at 25 M instructions/s, far below what the Thor can do.

### SDK and NDK here

**Yes, both can be downloaded here.** `dl.google.com` was blocked at first (403); the
owner then allowed it for this environment. NDK r27c downloaded and matched Google's
published checksum, and `sdkmanager` lists the Android 33 and 34 platforms.

Not done: the SDK platform and build tools were not installed, because that means
accepting Google's licence, which is the owner's call. So no APK has been built. There
is no Android device or emulator here, so nothing has run on real Android.

Two failures seen, both about `backtrace()`:

- At API 26 `runtime16.c` does not compile (blocker 6). API 33 is fine.
- The static test build needed a stub for `dladdr`, and crashed in the watchdog's
  debug backtrace after the timed run had ended. The stub or static linking may be the
  cause; that was not proven. Normal play does not use this code.

## Offer upstream or keep here

Nothing has been sent upstream; that is the owner's decision.

| Offer upstream | Keep here |
|---|---|
| Queue memory-ordering fix | Android project, JNI, file import |
| Input layer and basic gamepad mapping | Thor bottom-screen pad |
| Backtrace stub for older Android | On-screen digit/letter picker (offer later if wanted) |
| Configurable path for miss files | Fork docs |
| Broader ignore rules (`*.GRA`, `*.CGA`, `*.TGA` were not covered) | |

## Milestones

| # | Milestone | Pass if |
|---|---|---|
| 1 | **Input layer (done 2026-12-24).** Move the queues into `input.c`, fix ordering, add a test. No new features | For a scripted key list, both queues' contents match the old code exactly, and the title-to-hall run still works |
| 2 | **Gamepad on PC (done 2026-12-24, virtual pad only).** Moving, menus, zapper, decoder | With a virtual pad and no keyboard: sign in as an existing member, enter a room, zap, use the decoder. Ten 20 ms zapper taps give ten zaps |
| 3 | **Pad-only numbers and names (done 2026-12-24, virtual pad only).** On-screen picker | With no keyboard: create a member, answer a drill, solve one math challenge. Original mode shows no overlay and gives the same queue output as milestone 1 |
| 4 | **Thor screen probe.** Tiny app with no game content | On the Thor: both displays listed with sizes, a bottom button tap reaches the top screen, and the top screen does not pause |
| 5 | **Android, top screen.** arm64 app, file import, sound, built-in pad | On the Thor: import, reach the halls, hear sound, sleep and wake, save, relaunch and continue |
| 6 | **Bottom-screen pad and full game** | On the Thor: one complete game won with no external keyboard, no new dispatch misses, all challenge types opened |

Milestone 4 does not depend on 1-3 and tests the biggest risk, so it can run at any
time. It and 5-6 need the owner to install and try a build.
