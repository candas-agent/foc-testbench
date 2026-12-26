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
# with the paths of Arduino-FOC (dev) and Arduino-FOC-drivers: ./bench_sfoc, the same scenarios with SimpleFOC itself too
if [ -n "$1" ] && [ -n "$2" ]; then
  L=$1/src; D=$2/src
  g++ -O2 -std=c++17 -ffp-contract=off -w -DWITH_SIMPLEFOC -I ../benchsim/stub -I $M -I "$L" -I "$D" -o bench_sfoc \
    bench.cpp $S/intfoc.cpp $M/plant.cpp "$L/BLDCMotor.cpp" "$L/common/base_classes/FOCMotor.cpp" \
    "$L/common/base_classes/CurrentSense.cpp" "$L/common/base_classes/Sensor.cpp" "$L/common/foc_utils.cpp" \
    "$L/common/lowpass_filter.cpp" "$L/common/pid.cpp" "$L/common/time_utils.cpp" \
    "$L/communication/SimpleFOCDebug.cpp" "$L/sensors/HallSensor.cpp" "$D/encoders/smoothing/SmoothingSensor.cpp"
fi
g++ $FLAGS -DIFOC_COST_HOST -o cost_host ../../src/intfoc_cost/cost_main.cpp $S/intfoc.cpp
echo "built $(pwd)/unit, $(pwd)/bench and $(pwd)/cost_host"
