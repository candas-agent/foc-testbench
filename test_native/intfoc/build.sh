#!/bin/sh
# Builds the PC tests of the integer FOC firmware (src/intfoc): ./unit (arithmetic against double), ./bench (the
# firmware and its floating point reference on the simulated F103 board and hub motor) and ./cost_host (check sums
# of the timing firmware src/intfoc_cost, to compare with the board). The motor model is the
# Arduino-FOC-sim submodule: git submodule update --init. IFOC_CHECK: every integer function verifies its range.
set -e
cd "$(dirname "$0")"
M=../../ext/arduino-foc-sim/sim/model
S=../../src/intfoc
FLAGS="-O2 -std=c++17 -Wall -Wextra -DIFOC_CHECK -ffp-contract=off"
g++ $FLAGS -o unit unit.cpp $S/intfoc.cpp
g++ $FLAGS -I $M -o bench bench.cpp $S/intfoc.cpp $M/plant.cpp
g++ $FLAGS -DIFOC_COST_HOST -o cost_host ../../src/intfoc_cost/cost_main.cpp $S/intfoc.cpp
echo "built $(pwd)/unit, $(pwd)/bench and $(pwd)/cost_host"
