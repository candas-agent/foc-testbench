#!/bin/sh
# Build one unmodified SimpleFOC example sketch for the PC against the board and motor model.
#   ./build.sh <Arduino-FOC checkout> <path of the .ino inside it> [output name]
# Compiles every generic source of the library (not the MCU-specific ones), the generic weak hardware_api, the sketch
# as it is, this folder's hal.cpp and the model (../benchsim/plant.cpp).
set -e
LIB=$(cd "${1:?path to the Arduino-FOC checkout}" && pwd)
INO=${2:?path of the example .ino}
case "$INO" in /*) ;; *) INO=$LIB/$INO ;; esac
OUT=${3:-$(basename "$INO" .ino)}
cd "$(dirname "$0")"
S=$LIB/src
OBJ=obj/$OUT
mkdir -p "$OBJ"
INC="-I stub -I ../benchsim -I $S"
FLAGS="-O2 -std=c++17 -ffp-contract=off -Wno-unused-result -DARDUINO=10800"
OBJS=""
for f in $(cd "$S" && find . -name '*.cpp' -not -path '*hardware_specific*' | sort) \
         ./drivers/hardware_specific/generic_mcu.cpp ./current_sense/hardware_specific/generic_mcu.cpp; do
  o=$OBJ/lib_$(echo "$f" | tr '/.' '__').o
  g++ $FLAGS $INC -c "$S/$f" -o "$o"
  OBJS="$OBJS $o"
done
g++ $FLAGS $INC -c ../benchsim/plant.cpp -o $OBJ/plant.o
g++ $FLAGS $INC -c hal.cpp -o $OBJ/hal.o
g++ $FLAGS $INC -include Arduino.h -x c++ -c "$INO" -o $OBJ/sketch.o
g++ -o "$OUT" $OBJS $OBJ/plant.o $OBJ/hal.o $OBJ/sketch.o
echo "built $(pwd)/$OUT"
