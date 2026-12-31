# One object that starts every part of a SimpleFOC motor (trial, simulation only)

`src/focsystem/FocSystem.h` receives the motor, the driver, the sensor and the current sense, checks the settings, starts the parts in the
right order and refuses to go on, with a message, when something is wrong. The library is not changed. Candas1/simplefoc-work#147.

`src/focsystem/Esc1Board.h` is the same for one board, the B-G431B-ESC1: `FocSystem foc(motor, board, Serial)` takes its pins and its current gain
from it, and measures the supply voltage. Another board: a class with the four functions of `FocBoard`.

`python3 test_native/focsystem/run.py --lib <Arduino-FOC dev> [--sim <Arduino-FOC-sim>] [--boards]` plays each mistake with the plain
library and with the object, on the real motion and current of the simulated motor. `EXPECT` in run.py is the answer of the object to each
mistake; exit code 1 when one changes, or when a right program is not identical, to the bit, with and without the object.
`--boards` needs a compiler for 32-bit programs (`g++-multilib`). About 20 s; with `--boards` 3 to 4 minutes (`--setups` plays a part).
On the B-G431B-ESC1 (`--boards`) a corrected mistake must give the same run as the right program, to the bit.

Size: envs `focsystem_f103` / `focsystem_off_f103`, `focsystem_g431` / `focsystem_off_g431`, `focsystem_board_esc1` / `focsystem_esc1` / `focsystem_off_esc1` (to compile only).
Results: docs/test-log.md, 2026-12-31.
