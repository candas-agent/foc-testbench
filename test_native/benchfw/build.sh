#!/bin/sh
# Build the bench firmware for the PC against the board model (see README.md).
#   ./build.sh <Arduino-FOC checkout> <Arduino-FOC-drivers checkout>  ->  ./simfw
# Use the library commits of the env (platformio.ini, gd32f130: candas-agent/Arduino-FOC test/gd32-deadtime,
# candas-agent/Arduino-FOC-drivers fix/mxlemming-checks).
set -e
LIB=${1:?path to the Arduino-FOC checkout}
DRV=${2:?path to the Arduino-FOC-drivers checkout}
cd "$(dirname "$0")"
ROOT=../..
S=$LIB/src
D=$DRV/src
T=$ROOT/lib/testbench/src
# flags of the gd32f130 env without the MCU-only ones (BENCH_PROFILE: DWT cycle counter, RTT buffer size)
DEFS="-DBOARD_GD32F130_SPLIT -DSIMPLEFOC_PWM_LOWSIDE_ACTIVE_HIGH=false -DBENCH_FAST_MATH -DBENCH_SMALL_ATOF"
INC="-I stub -I ../benchsim/stub -I ../benchsim -I $ROOT/include -I $T -I $S -I $D"
mkdir -p obj
OBJS=""
for f in "$S/BLDCMotor.cpp" "$S/common/base_classes/FOCMotor.cpp" "$S/common/base_classes/CurrentSense.cpp" \
  "$S/common/base_classes/Sensor.cpp" "$S/common/foc_utils.cpp" "$S/common/lowpass_filter.cpp" "$S/common/pid.cpp" \
  "$S/common/time_utils.cpp" "$S/communication/SimpleFOCDebug.cpp" "$S/communication/Commander.cpp" \
  "$S/drivers/BLDCDriver6PWM.cpp" "$S/current_sense/LowsideCurrentSense.cpp" "$S/sensors/HallSensor.cpp" \
  "$D/encoders/smoothing/SmoothingSensor.cpp" "$D/encoders/MXLEMMING_observer/MXLEMMINGObserverSensor.cpp" \
  "$T/bench.cpp" "$T/hall_glitch.cpp" "$T/hall_table.cpp" "$T/fastmath.cpp" "$T/small_atof.c" \
  "$ROOT/src/main.cpp" ../benchsim/plant.cpp simfw.cpp; do
  o=obj/$(echo "$f" | tr '/.' '__').o
  case "$f" in
    *.c) gcc -O2 -ffp-contract=off $DEFS $INC -c "$f" -o "$o" ;;
    *)   g++ -O2 -std=c++17 -ffp-contract=off -Wno-unused-result $DEFS $INC -c "$f" -o "$o" ;;
  esac
  OBJS="$OBJS $o"
done
g++ -o simfw $OBJS
echo "built $(pwd)/simfw"
