#!/bin/sh
# Builds ./motors (199 random motors, usage in motors.c), ./bench: src/motorid (the board measures its own motor), ./inputs: with inputs missing or constants already known, ./faults: motor or board with a fault, ./legs: leg_id (it compares its three legs) and ./selfcal: both one after the other (for benchfw/compensate_all.py) on the motor model of the Arduino-FOC-sim submodule.
set -e
cd "$(dirname "$0")"
M=../../ext/arduino-foc-sim/sim/model
gcc -O2 -Wall -Wextra -fsanitize=signed-integer-overflow -c -o motor_id.o ../../src/motorid/motor_id.c
g++ -O2 -std=c++17 -Wall -fsanitize=signed-integer-overflow -I $M -o bench bench.cpp motor_id.o $M/plant.cpp
gcc -O2 -Wall -Wextra -fsanitize=signed-integer-overflow -c -o leg_id.o ../../src/motorid/leg_id.c
g++ -O2 -std=c++17 -Wall -fsanitize=signed-integer-overflow -I $M -o legs legs.cpp leg_id.o $M/plant.cpp
g++ -O2 -std=c++17 -Wall -fsanitize=signed-integer-overflow -I $M -o inputs inputs.cpp motor_id.o $M/plant.cpp
g++ -O2 -std=c++17 -Wall -fsanitize=signed-integer-overflow -o faults faults.cpp motor_id.o
gcc -O2 -Wall -Wextra -fsanitize=signed-integer-overflow -c -o leg_loss.o ../../src/motorid/leg_loss.c
g++ -O2 -std=c++17 -Wall -I $M -o selfcal selfcal.cpp leg_id.o leg_loss.o motor_id.o $M/plant.cpp -fsanitize=signed-integer-overflow
gcc -O2 -o motors motors.c motor_id.o -fsanitize=signed-integer-overflow -lm
g++ -O2 -std=c++17 -Wall -Wextra -ffp-contract=off -DMID_COST_HOST -DMID_COST_LOSS -o cost_host ../../src/motorid_cost/cost_main.cpp motor_id.o leg_loss.o -fsanitize=signed-integer-overflow
gcc -O2 -Wall -Wextra -fsanitize=signed-integer-overflow -c -o angle_id.o ../../src/motorid/angle_id.c
g++ -O2 -std=c++17 -Wall -fsanitize=signed-integer-overflow -o angles angles.cpp angle_id.o motor_id.o
gcc -O2 -Wall -Wextra -DANGLE_WAVES=8 -fsanitize=signed-integer-overflow -c -o angle_id8.o ../../src/motorid/angle_id.c
g++ -O2 -std=c++17 -Wall -DANGLE_WAVES=8 -fsanitize=signed-integer-overflow -o cogging angles.cpp angle_id8.o motor_id.o
gcc -O2 -Wall -Wextra -fsanitize=signed-integer-overflow -c -o pulse_id.o ../../src/motorid/pulse_id.c
g++ -O2 -std=c++17 -Wall -fsanitize=signed-integer-overflow -o pulses pulses.cpp pulse_id.o
g++ -O2 -std=c++17 -Wall -Wno-misleading-indentation -fsanitize=signed-integer-overflow -I $M -o openloop openloop.cpp motor_id.o $M/plant.cpp
