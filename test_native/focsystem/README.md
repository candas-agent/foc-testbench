# One object that starts every part of a SimpleFOC motor (trial, simulation only)

`src/focsystem/FocSystem.h` receives the motor, the driver, the sensor and the current sense, checks the settings, starts the parts in the
right order and refuses to go on, with a message, when something is wrong. The library is not changed. Candas1/simplefoc-work#147.

`python3 test_native/focsystem/run.py --lib <Arduino-FOC dev> [--sim <Arduino-FOC-sim>] [--boards]` plays each mistake with the plain
library and with the object, on the real motion and current of the simulated motor. `EXPECT` in run.py is the answer of the object to each
mistake; exit code 1 when one changes, or when a right program is not identical, to the bit, with and without the object.
`--boards` needs a compiler for 32-bit programs (`g++-multilib`). About 20 s, 90 s with `--boards`.

Size: envs `focsystem_f103` / `focsystem_off_f103`, `focsystem_g431` / `focsystem_off_g431` (to compile only).
Results: docs/test-log.md, 2026-12-31.
