#!/bin/sh
# Build the bench firmware for the PC against the board model (see README.md).
#   ./build.sh <Arduino-FOC checkout> <Arduino-FOC-drivers checkout> [gd32f130|esc1|sim-hall|sim-encoder|sim-sensorless]  ->  ./simfw (gd32f130), ./simfw_esc1
# Use the library commits of the env (platformio.ini, gd32f130: candas-agent/Arduino-FOC test/gd32-deadtime; esc1:
# feat/deadtime-compensation, same generic code as test/gd32-deadtime, which only adds the GD32 driver;
# candas-agent/Arduino-FOC-drivers fix/mxlemming-checks).
set -e
# EXTRA_DEFS="-DBENCH_NO_DEADTIME": plain SimpleFOC on a simulated board
# ARCH="-m32 -msse2 -mfpmath=sse": 32-bit build, long and unsigned long are 32 bits as on the MCU (overflow and
# micros() wrap behave as on the board; needs g++-multilib). SSE keeps float arithmetic in float32 (no x87).
LIB=${1:?path to the Arduino-FOC checkout}
DRV=${2:?path to the Arduino-FOC-drivers checkout}
BOARD=${3:-gd32f130}
cd "$(dirname "$0")"
ROOT=../..
S=$LIB/src
D=$DRV/src
T=$ROOT/lib/testbench/src
M=$ROOT/ext/arduino-foc-sim/sim/model  # motor and power stage model: Arduino-FOC-sim submodule (git submodule update --init)
# flags of the gd32f130 env without the MCU-only ones (BENCH_PROFILE: DWT cycle counter, RTT buffer size)
case "$BOARD" in
  gd32f130) DEFS="-DBOARD_GD32F130_SPLIT -DSIMPLEFOC_PWM_LOWSIDE_ACTIVE_HIGH=false -DBENCH_FAST_MATH -DBENCH_SMALL_ATOF" ;;
  esc1)     DEFS="" ;;  # env esc1: board_esc1.h (default of include/config.h)
  # Gen 1 hoverboard mainboard (envs *_f103); f103: library with the dead-time compensation (dt_f103, combo_f103),
  # f103-dev: plain SimpleFOC (smooth_f103_dev, hallvel_f103: BENCH_NO_DEADTIME)
  f103)     DEFS="-DBOARD_STM32F103_SPLIT -DSIMPLEFOC_PWM_LOWSIDE_ACTIVE_HIGH=false" ;;
  f103-dev) DEFS="-DBOARD_STM32F103_SPLIT -DSIMPLEFOC_PWM_LOWSIDE_ACTIVE_HIGH=false -DBENCH_NO_DEADTIME" ;;
  # simulated board (include/board_sim.h, power stage values set at run time), one build per sensor
  sim-hall)       DEFS="-DBOARD_SIM -DSIM_SENSOR_HALL" ;;
  sim-encoder)    DEFS="-DBOARD_SIM -DSIM_SENSOR_ENCODER" ;;
  sim-sensorless) DEFS="-DBOARD_SIM" ;;
  # Phoque2 bench firmware (env phoque2_enc: SC60228 encoder as the motor sensor, board_phoque2.cpp with its E
  # commands; DRV8323 and SPI stubbed; closed loop forced to foc_current as on the board). Env build flags in EXTRA_DEFS (e.g. -DVELOCITY_LIMIT=30.0f -DOVERSPEED_RAD_S=40.0f)
  phoque2)        DEFS="-DBOARD_PHOQUE2 -DPHOQUE_NO_HALLS -DPHOQUE_ENC_MOTOR -DBENCH_SIM_AS_BOARD"; BOARD_SRC=$T/board_phoque2.cpp ;;
  # env phoque2_wheel: Phoque2 with the hoverboard wheel 6427 and its halls (tools/phoque/wheel_halls.py --sim)
  phoque2-wheel)  DEFS="-DBOARD_PHOQUE2 -DPHOQUE_MOTOR_6427 -DBENCH_SIM_AS_BOARD"; BOARD_SRC=$T/board_phoque2.cpp ;;
  *) echo "board: gd32f130, esc1, f103, f103-dev, sim-hall, sim-encoder, sim-sensorless, phoque2 or phoque2-wheel"; exit 2 ;;
esac
DEFS="$DEFS -DBENCH_FORCE_SERIAL -DBENCH_SIMULATOR $EXTRA_DEFS"  # all boards on Serial (RTT not simulated); simulator-only bench settings (MLU)
INC="-I stub -I ../benchsim/stub -I $M -I $ROOT/include -I $T -I $S -I $D"
OBJ=obj/$BOARD${OBJTAG:+-$OBJTAG}
mkdir -p $OBJ
OBJS=""
for f in "$S/BLDCMotor.cpp" "$S/common/base_classes/FOCMotor.cpp" "$S/common/base_classes/CurrentSense.cpp" \
  "$S/common/base_classes/Sensor.cpp" "$S/common/foc_utils.cpp" "$S/common/lowpass_filter.cpp" "$S/common/pid.cpp" \
  "$S/common/time_utils.cpp" "$S/communication/SimpleFOCDebug.cpp" "$S/communication/Commander.cpp" \
  "$S/drivers/BLDCDriver6PWM.cpp" "$S/current_sense/LowsideCurrentSense.cpp" "$S/sensors/HallSensor.cpp" \
  "$S/sensors/Encoder.cpp" \
  "$D/encoders/smoothing/SmoothingSensor.cpp" "$D/encoders/MXLEMMING_observer/MXLEMMINGObserverSensor.cpp" \
  "$T/bench.cpp" "$T/hall_glitch.cpp" "$T/hall_table.cpp" "$T/fastmath.cpp" "$T/small_atof.c" \
  $(ls $D/encoders/hall_fusion/*.cpp 2>/dev/null) "$ROOT/src/main.cpp" $M/plant.cpp simfw.cpp $BOARD_SRC; do
  o=$OBJ/$(echo "$f" | tr '/.' '__').o
  case "$f" in
    *.c) gcc $ARCH -O2 -ffp-contract=off $DEFS $INC -c "$f" -o "$o" ;;
    *)   g++ $ARCH -O2 -std=c++17 -ffp-contract=off -Wno-unused-result $DEFS $INC -c "$f" -o "$o" ;;
  esac
  OBJS="$OBJS $o"
done
EXE=simfw; [ "$BOARD" = gd32f130 ] || EXE=simfw_$BOARD
[ -n "$OBJTAG" ] && EXE=${EXE}_$OBJTAG  # OBJTAG=<name>: one binary per library version (e.g. OBJTAG=dev)
g++ $ARCH -o $EXE $OBJS
echo "built $(pwd)/$EXE"
