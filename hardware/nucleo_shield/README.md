# Nucleo-64 shield for the H7 virtual motor

Connects a NUCLEO-F103RB, NUCLEO-G431RB or NUCLEO-F446RE to an STM32H7 board that behaves like a motor: it measures the
PWM, sends back two phase currents and imitates the position sensor. One identical shield per Nucleo, one ribbon cable
for all, one board running at a time while the H7 holds the others in reset. Plan: Candas1/simplefoc-work#131.

**Status (2026-12-24): schematic draft 1. No layout, nothing built or ordered.** Try the F103RB alone with loose wires
first. The H7 side is not designed: its exact board is unknown.

- [`nucleo_shield.pdf`](nucleo_shield.pdf): the schematic to read.
- `nucleo_shield.kicad_sch`: KiCad 7 or later. Generated: change the tables of `make_schematic.py`, run it, then
  `make_schematic.py --check` (compares the netlist exported by KiCad with the tables). KiCad's own electrical rules
  check has not been run: `kicad-cli` 7 does not have it, open the file in KiCad to run it.

## Pins

| Ribbon net | Nucleo pin | Function on F103RB / G431RB / F446RE |
|---|---|---|
| PWM_AH, BH, CH | PA8, PA9, PA10 | TIM1 CH1-3 |
| PWM_AL, BL, CL | PB13, PB14, PB15 | TIM1 CH1N-3N |
| PWM_AH, BH, CH | PB6, PB7, PB8 (JP2 1-2) | TIM4 CH1-3 |
| PWM_AH, BH, CH | PC6, PC7, PC8 | TIM3 CH1-3, or TIM8 CH1-3 on G431 / F446 |
| CUR_A, CUR_B | PA0, PA1 | on the same ADC: ADC1 or ADC2 (also ADC3 on F446) |
| S1 | PB3, and PB8 (JP2 2-3) | Hall A, encoder A, SPI1 SCK; I2C1 SCL |
| S2 | PB4 | Hall B, encoder B, SPI1 MISO |
| S3 | PB5, PB9 | Hall C, index, SPI1 MOSI; I2C1 SDA |
| S4 | PA4 | SPI chip select |
| RST1-3 | NRST (JP1) | one wire per board |

Low-side current sense per timer, from `_timerToInjectedTRGO()` (SimpleFOC dev ae7b3ad):

| Timer | F103RB | G431RB | F446RE |
|---|---|---|---|
| TIM1, TIM4 | yes | yes | yes |
| TIM3 | PWM only | yes | PWM only |
| TIM8 | no such timer | yes | PWM only |

## Why these choices

- **PB3-PB5 for the sensor, not PA5-PA7**: PA5 also feeds the green LED LD2 on the F103RB / F446RE boards, which would
  load the Hall and I2C wire. PB3-PB5 are SPI1 on the three chips as well. PB3 is also the ST-LINK trace pin (SWO, SB15):
  do not use SWO.
- **I2C data on S3, not S2**: on the G431, PB4 gets a 5.1 kOhm pull-down while PA10 is high, even in reset (USB-C "dead
  battery" function). It would disturb the I2C of another board on the same ribbon. On S2 the H7 output or the SPI MISO
  is strong enough against it.
- **PB8 on a jumper**: it is the only pin needed by both TIM4 and I2C. On the G431 it is also BOOT0: program nSWBOOT0 = 0
  and nBOOT0 = 1, otherwise a high level at the end of reset may start the ST bootloader instead of the firmware.
- **220 Ohm in series everywhere**: two outputs in conflict give 3.3 V / 220 Ohm = 15 mA at most, under the 25 mA limit of
  the F103 pins. With about 150 pF of cable it slows the edges by about 30 ns, the same for all PWM; keep SPI at 1-2 MHz.
- **220 Ohm + 3.3 nF on the currents**: the library samples for only 1.5 (F1), 2.5 (G4) or 3 (F4) ADC cycles, so the
  capacitor at the pin supplies the charge. Time constant 0.7 us, settled in about 4-5 us. With an 8 pF sampling
  capacitor (typical value, not checked in each datasheet), phase A leaks about 0.25 % into phase B.
- **Grounds only between boards**: the 3.3 V rails stay separate. A Nucleo without USB would be fed through its pins:
  power all of them before the H7 drives the bus.
- **Flashing**: remove the JP1 jumper, or have the H7 release the reset. The ST-LINK cannot program a chip held in reset.

## To check before a layout

- H7: DAC load limits (three filters in parallel = 10 nF, a buffer is expected), pull-downs on the PWM inputs, timers.
- Solder bridges on the real boards: G431RB SB2 / SB4 (PB8), SB34 (PB9 to A4), SB15 (PB3).
- The 25 mA limit in the G431 and F446 datasheets (read for the F103 only).

## Sources

UM1724 (tables 10, 27, 29), UM2505 (tables 12, 15, 16), STM32F103x8/xB datasheet (table 5, current limits), STM32F446RE
datasheet, STM32G431RB datasheet (PB3-PB9 not readable there: taken from the KiCad symbol). All pin functions were
compared with the KiCad 7 symbols `STM32F103RBTx`, `STM32G431RBTx`, `STM32F446RETx`. PB4 pull-down: RM0440, quoted on
the [ST forum](https://community.st.com/stm32-mcus-products-25/translating-incoming-data-from-pa10-usart1-rx-to-pb4-jtrst-with-erased-flash-or-under-reset-in-stm32g473-30573).
