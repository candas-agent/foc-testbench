#!/bin/sh
# Build the native firmware for the browser (web/simfw_<board>.js, wasm embedded) with Emscripten.
#   source <emsdk>/emsdk_env.sh; ./build_web.sh <Arduino-FOC checkout> <Arduino-FOC-drivers checkout> [gd32f130|esc1|f103|sim-hall|sim-encoder|sim-sensorless] [dev]
# dev: plain SimpleFOC library (no dead-time compensation API: BENCH_NO_DEADTIME) -> web/simfw_<board>-dev.js
set -e
LIB=${1:?path to the Arduino-FOC checkout}
DRV=${2:?path to the Arduino-FOC-drivers checkout}
BOARD=${3:-gd32f130}
VARIANT=${4:-}
cd "$(dirname "$0")"
ROOT=../..
S=$LIB/src
D=$DRV/src
T=$ROOT/lib/testbench/src
case "$BOARD" in
  gd32f130) DEFS="-DBOARD_GD32F130_SPLIT -DSIMPLEFOC_PWM_LOWSIDE_ACTIVE_HIGH=false -DBENCH_FAST_MATH -DBENCH_SMALL_ATOF" ;;
  esc1)     DEFS="" ;;  # env esc1: board_esc1.h (default of include/config.h)
  # STM32F103 hoverboard mainboard (env *_f103 with the dead-time compensation): measured hall table (ST1), SV5, XA
  f103)     DEFS="-DBOARD_STM32F103_SPLIT -DSIMPLEFOC_PWM_LOWSIDE_ACTIVE_HIGH=false" ;;
  # simulated board (include/board_sim.h, power stage values set at run time), one build per sensor
  sim-hall)       DEFS="-DBOARD_SIM -DSIM_SENSOR_HALL" ;;
  sim-encoder)    DEFS="-DBOARD_SIM -DSIM_SENSOR_ENCODER" ;;
  sim-sensorless) DEFS="-DBOARD_SIM" ;;
  *) echo "board: gd32f130, esc1, f103, sim-hall, sim-encoder or sim-sensorless"; exit 2 ;;
esac
DEFS="$DEFS -DBENCH_FORCE_SERIAL -DBENCH_SIMULATOR"
NAME=$BOARD
case "$VARIANT" in
  '') ;;
  dev) DEFS="$DEFS -DBENCH_NO_DEADTIME"; NAME=$BOARD-dev ;;
  *) echo "variant: dev or nothing"; exit 2 ;;
esac  # all boards on Serial (RTT not simulated); simulator-only bench settings (MLU)
INC="-I stub -I ../benchsim/stub -I ../benchsim -I $ROOT/include -I $T -I $S -I $D"
mkdir -p web obj_web/$NAME
OBJS=""
for f in "$S/BLDCMotor.cpp" "$S/common/base_classes/FOCMotor.cpp" "$S/common/base_classes/CurrentSense.cpp" \
  "$S/common/base_classes/Sensor.cpp" "$S/common/foc_utils.cpp" "$S/common/lowpass_filter.cpp" "$S/common/pid.cpp" \
  "$S/common/time_utils.cpp" "$S/communication/SimpleFOCDebug.cpp" "$S/communication/Commander.cpp" \
  "$S/drivers/BLDCDriver6PWM.cpp" "$S/current_sense/LowsideCurrentSense.cpp" "$S/sensors/HallSensor.cpp" \
  "$S/sensors/Encoder.cpp" \
  "$D/encoders/smoothing/SmoothingSensor.cpp" "$D/encoders/MXLEMMING_observer/MXLEMMINGObserverSensor.cpp" \
  "$T/bench.cpp" "$T/hall_glitch.cpp" "$T/hall_table.cpp" "$T/fastmath.cpp" "$T/small_atof.c" \
  "$ROOT/src/main.cpp" ../benchsim/plant.cpp simfw.cpp; do
  o=obj_web/$NAME/$(echo "$f" | tr '/.' '__').o
  case "$f" in
    *.c) emcc -O2 -ffp-contract=off $DEFS $INC -c "$f" -o "$o" ;;
    *)   em++ -O2 -std=c++17 -ffp-contract=off -Wno-unused-result $DEFS $INC -c "$f" -o "$o" ;;
  esac
  OBJS="$OBJS $o"
done
em++ -O2 -o web/simfw_$NAME.js $OBJS -sMODULARIZE=1 -sEXPORT_NAME=createSim -sSINGLE_FILE=1 -sALLOW_MEMORY_GROWTH=1 \
  -sENVIRONMENT=web -sEXPORTED_RUNTIME_METHODS=ccall,cwrap,UTF8ToString,HEAPF32 \
  -sEXPORTED_FUNCTIONS=_sim_init,_sim_cmd,_sim_run,_sim_samples,_sim_stride,_sim_output,_sim_status,_sim_set,_sim_get,_sim_params,_sim_scope_req,_sim_scope,_malloc,_free
echo "built $(pwd)/web/simfw_$NAME.js"
