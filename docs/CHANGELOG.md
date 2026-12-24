# Changelog

What this fork adds to [the original project](https://github.com/FlapjackRetro/outnumbered-recomp).
Newest first. A milestone gets its version tag when the owner approves it.

## Milestone 3, on-screen picker (2026-12-24, not tagged: waiting for a test on a real gamepad)

### Added
- Type numbers and names with a gamepad: press the left stick to open a small keypad under the picture.
- In a drill, the keypad comes back by itself for the next question.

### Fixed
- The full-game gamepad test let some presses skip the gamepad code. Now every press goes through it.

## Milestone 2, gamepad on PC (2026-12-24, not tagged: waiting for a test on a real gamepad)

### Added
- Play with a gamepad: walking, menus, zapper and decoder. Up to 4 pads, plugged in at any time.
- `--no-pad` ignores gamepads.

## v0.1-input, input layer (2026-12-24)

### Added
- Tests that open and answer all 3,200 math problems, and that play whole games at every rank.
- A study of what gamepad and Android support need: `docs/feasibility.md`.

### Changed
- Key handling moved into one place, ready for gamepads and touch. The keyboard works as before.

### Fixed
- The Equipment List puzzle froze the game.
- Going back to the sign-in after a game did not work.
- Keys could arrive out of order on ARM processors, such as the AYN Thor's.
