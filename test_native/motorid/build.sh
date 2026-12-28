#!/bin/sh
# Builds ./bench: src/motorid (the board measures its own motor) on the motor model of the Arduino-FOC-sim submodule.
set -e
cd "$(dirname "$0")"
M=../../ext/arduino-foc-sim/sim/model
gcc -O2 -Wall -Wextra -fsanitize=signed-integer-overflow -c -o motor_id.o ../../src/motorid/motor_id.c
g++ -O2 -std=c++17 -Wall -fsanitize=signed-integer-overflow -I $M -o bench bench.cpp motor_id.o $M/plant.cpp
