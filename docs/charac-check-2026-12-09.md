# charac_check.py results, 2026-12-09 (test_native/benchfw, no board)

# gd32f130 (simfw): R 0.485 Ohm, L 0.369 mH, KV 17.0, Kt 0.486 Nm/A, J 0.01, tc 0.05 Nm, B 0.002, dead-time voltage Vbus(td+tsw)fpwm 0.659 V

| routine | result | truth |
|---|---|---|
| XO, offsets a +0.05 b -0.03 | removed a +0.0549 b -0.0325 A | a +0.0500 b -0.0300 |
| XO, same, noise 0 | removed a +0.0440 b -0.0366 A | a +0.0500 b -0.0300 |
| DC1.5 | comp 0.565 V, Est. R 0.590 | 0.659 V (high current), R 0.485 |
| DC1.5, noise 0 | comp 0.587 V, Est. R 0.570 | 0.659 V (high current), R 0.485 |
| DC1.5, noise 0, coss 0 (ideal commutation) | comp 0.702 V, Est. R 0.490 | 0.659 V (high current), R 0.485 |
| DC1.5, offsets a +0.05 b -0.03 | comp 0.502 V, Est. R 0.670 | 0.659 V (high current), R 0.485 |
| XM0.8 | result 0, R 4.861, Ld 0.053, Lq 0.429 mH | R 0.485 (formula 2R/1.5: 0.647), L 0.369 mH |
| XM0.8, noise 0 | result 0, R 4.413, Ld inf, Lq 0.666 mH | R 0.485 (formula 2R/1.5: 0.647), L 0.369 mH |
| XM0.8,0.66 | result 0, R 4.861, Ld 0.053, Lq 0.429 mH | R 0.485 (formula 2R/1.5: 0.647), L 0.369 mH |
| XM0.8,0.66, noise 0 | result 0, R 4.413, Ld inf, Lq 0.666 mH | R 0.485 (formula 2R/1.5: 0.647), L 0.369 mH |
| XM1.5 | result 0, R 1.631, Ld 1.219, Lq 1.037 mH | R 0.485 (formula 2R/1.5: 0.647), L 0.369 mH |
| XM1.5, noise 0 | result 0, R 1.655, Ld 0.520, Lq 0.615 mH | R 0.485 (formula 2R/1.5: 0.647), L 0.369 mH |
| XM0.8, no dead time | result 0, R 0.664, Ld 0.411, Lq 0.313 mH | R 0.485 (formula 2R/1.5: 0.647), L 0.369 mH |
| XM0.8, no dead time, noise 0 | result 0, R 0.662, Ld 0.302, Lq 0.322 mH | R 0.485 (formula 2R/1.5: 0.647), L 0.369 mH |

| upstream state | angle error [deg el.] 3/6/9 rad/s | KV 1 point / slope | velocity error at 9 rad/s | tc [Nm] | B | J (true speed) |
|---|---|---|---|---|---|---|
| truth | 0 | 17.0 | 0 | 0.05 | 0.002 | 0.01 |
| all steps right (D from DC1.5, true zero) | +0.2 / +0.1 / +1.0 | 15.5 / 16.2 | -0.0 % | 0.050 | 0.0020 | 0.0117 (0.0105) |
| offsets not re-centred (a +0.05 b -0.03) | +0.2 / -0.4 / +0.8 | 15.5 / 16.0 | +0.0 % | 0.050 | 0.0018 | 0.0119 (0.0105) |
| no dead-time compensation (D0) | +68.3 / +0.0 / +1.0 | 13.8 / 12.3 | -0.0 % | 0.047 | 0.0027 | 0.0105 (0.0098) |
| sensor zero 20 deg el. off (halls shifted, no SA) | +20.6 / +19.7 / +20.5 | 16.5 / 17.4 | +0.0 % | 0.053 | 0.0024 | 0.0128 (0.0121) |
| sensor zero 20 deg el. off, then SA | +20.6 / +19.8 / +20.3 | 16.6 / 17.7 | +0.0 % | 0.052 | 0.0025 | 0.0117 (0.0109) |

# f103 (simfw_f103_combo): R 0.485 Ohm, L 0.369 mH, KV 17.0, Kt 0.486 Nm/A, J 0.004, tc 0.12 Nm, B 0.003, dead-time voltage Vbus(td+tsw)fpwm 0.555 V

| routine | result | truth |
|---|---|---|
| XO, offsets a +0.05 b -0.03 | removed a +0.0515 b -0.0257 A | a +0.0500 b -0.0300 |
| XO, same, noise 0 | removed a +0.0440 b -0.0366 A | a +0.0500 b -0.0300 |
| DC1.5 | comp 0.295 V, Est. R 0.690 | 0.555 V (high current), R 0.485 |
| DC1.5, noise 0 | comp 0.372 V, Est. R 0.580 | 0.555 V (high current), R 0.485 |
| DC1.5, noise 0, coss 0 (ideal commutation) | comp 0.498 V, Est. R 0.480 | 0.555 V (high current), R 0.485 |
| DC1.5, offsets a +0.05 b -0.03 | comp 0.350 V, Est. R 0.620 | 0.555 V (high current), R 0.485 |
| XM0.8 | result 0, R 1.734, Ld 0.661, Lq 0.729 mH | R 0.485 (formula 2R/1.5: 0.647), L 0.369 mH |
| XM0.8, noise 0 | result 0, R 2.037, Ld 0.574, Lq 0.505 mH | R 0.485 (formula 2R/1.5: 0.647), L 0.369 mH |
| XM0.8,0.56 | result 0, R 1.734, Ld 0.661, Lq 0.729 mH | R 0.485 (formula 2R/1.5: 0.647), L 0.369 mH |
| XM0.8,0.56, noise 0 | result 0, R 2.037, Ld 0.574, Lq 0.505 mH | R 0.485 (formula 2R/1.5: 0.647), L 0.369 mH |
| XM1.5 | result 0, R 1.052, Ld 0.425, Lq 0.600 mH | R 0.485 (formula 2R/1.5: 0.647), L 0.369 mH |
| XM1.5, noise 0 | result 0, R 1.128, Ld 0.462, Lq 0.464 mH | R 0.485 (formula 2R/1.5: 0.647), L 0.369 mH |
| XM0.8, no dead time | result 0, R 0.612, Ld 0.325, Lq 0.411 mH | R 0.485 (formula 2R/1.5: 0.647), L 0.369 mH |
| XM0.8, no dead time, noise 0 | result 0, R 0.646, Ld 0.323, Lq 0.311 mH | R 0.485 (formula 2R/1.5: 0.647), L 0.369 mH |

| upstream state | angle error [deg el.] 3/6/9 rad/s | KV 1 point / slope | velocity error at 9 rad/s | tc [Nm] | B | J (true speed) |
|---|---|---|---|---|---|---|
| truth | 0 | 17.0 | 0 | 0.12 | 0.003 | 0.004 |
| all steps right (D from DC1.5, true zero) | +0.2 / +0.7 / +1.6 | 16.2 / 16.8 | -0.0 % | 0.124 | 0.0024 | 0.0054 (0.0043) |
| offsets not re-centred (a +0.05 b -0.03) | +0.1 / +0.8 / +1.2 | 16.2 / 16.8 | -0.0 % | 0.137 | -0.0134 | 0.0060 (0.0031) |
| no dead-time compensation (D0) | +0.8 / +0.4 / +1.1 | 14.5 / 16.7 | -0.0 % | 0.125 | 0.0022 | 0.0055 (0.0044) |
| sensor zero 20 deg el. off (halls shifted, no SA) | +21.6 / +22.6 / +23.6 | 17.6 / 18.5 | +0.0 % | 0.130 | 0.0111 | 0.0070 (0.0061) |
| sensor zero 20 deg el. off, then SA | +16.6 / +17.6 / +18.1 | 17.1 / 17.8 | +0.0 % | 0.127 | 0.0028 | 0.0070 (0.0042) |

## New routines (charac_new.py)

# gd32f130 (simfw): new routines vs the model

| dead time + R | R [Ohm] | Ud [V] | knee [A] | max phase current [A] |
|---|---|---|---|---|
| truth | 0.485 | 0.702 (plateau: library fit, noise 0, coss 0) | - | - |
| library DC1.5 (default noise) | 0.590 | 0.565 | DT default 0.2 | 1.5 |
| new: static vector fit (comm), default noise | 0.490 | 0.700 | 0.084 | 1.25 |
| new: static vector fit (comm), noise 0 | 0.487 | 0.706 | 0.087 | 1.22 |
| new: static vector fit (comm), offsets left a +0.05 b -0.03 | 0.467 | 0.731 | 0.110 | 1.28 |

| flux + zero (halls shifted +20 deg el.) | KV | angle error routine [deg] | true angle error [deg] |
|---|---|---|---|
| truth | 17.0 | - | - |
| start-up zero 2.0900 | 17.83 | +20.8 | +20.1 |
| MSE2.4532 (zero + error) | 17.47 | +42.1 | +40.9 |
| MSE1.7268 (zero - error) | 17.94 | -1.1 | -0.8 |

| inertia | J (firmware velocity) | J (true velocity) |
|---|---|---|
| truth | 0.01 | 0.01 |
| coast-down (charac_check) | 0.0109 | 0.0104 |
| new: torque steps up / down, integral fit with a current bias term (bias +8.2 mA) | 0.0108 | 0.0103 |

(friction used: tc 0.048 Nm, B 0.0023; compensation used D0.7 DT0.084)

# f103 (simfw_f103_combo): new routines vs the model

| dead time + R | R [Ohm] | Ud [V] | knee [A] | max phase current [A] |
|---|---|---|---|---|
| truth | 0.485 | 0.498 (plateau: library fit, noise 0, coss 0) | - | - |
| library DC1.5 (default noise) | 0.690 | 0.295 | DT default 0.2 | 1.5 |
| new: static vector fit (comm), default noise | 0.502 | 0.475 | 0.110 | 1.59 |
| new: static vector fit (comm), noise 0 | 0.533 | 0.434 | 0.087 | 1.61 |
| new: static vector fit (comm), offsets left a +0.05 b -0.03 | 0.473 | 0.516 | 0.138 | 1.59 |

| flux + zero (halls shifted +20 deg el.) | KV | angle error routine [deg] | true angle error [deg] |
|---|---|---|---|
| truth | 17.0 | - | - |
| start-up zero 0.0000 | 16.63 | +21.7 | +22.4 |
| MSE0.3788 (zero + error) | 16.78 | +36.9 | -18.7 |
| MSE-0.3788 (zero - error) | 16.73 | +0.5 | +0.5 |

| inertia | J (firmware velocity) | J (true velocity) |
|---|---|---|
| truth | 0.004 | 0.004 |
| coast-down (charac_check) | 0.0056 | 0.0047 |
| new: torque steps up / down, integral fit with a current bias term (bias -4.5 mA) | 0.0049 | 0.0048 |

(friction used: tc 0.131 Nm, B 0.0022; compensation used D0.475 DT0.11)
