# Calibrations

Every correction the bench applies to an instrument or a board reading, with its date and where it is used. Check this
page before trusting a number from the scope or a board; add a line when a calibration is redone. Details and raw
numbers: docs/test-log.md (dates below).

## Reference
- **Multimeter** (owner's): the reference for every DC voltage / current calibration below.
- **DER EE DE-5000 LCR meter**: motor R and L without a board (2026-12-14).

## Rigol DS1104Z oscilloscope
File: `tools/rigol_cal.json`, one entry per V/div (probes x10, DC coupling), `read = gain * true + offset` per channel.
`bemf_coast.py` applies it (`--no-cal` to skip); any new tool reading the scope must apply it too (`apply_cal` in
bemf_coast.py). The scope reads LOW, so a back-EMF KV computed from raw captures reads HIGH: multiply it by the gain.

| V/div | Date | Gain CH1 / CH2 / CH3 | Offset CH1 / CH2 / CH3 | Reference |
|---|---|---|---|---|
| 2 | 2026-12-16 | 0.987 / 0.989 / 0.988 | 0 / 0 / -0.10 V | lab supply 8.05 V on the multimeter, offset -1.3 V |
| 5 | 2026-12-16 | 0.989 / 0.998 / 0.992 | -0.05 / -0.08 / 0 V | lab supply 26.1 V, offsets -15 / -10 V; zero tips on ground |

- Datasheet: DC gain +-3 % of full scale; resolution 8 bits (+-0.3 % on these gains). Other V/div: not calibrated.
- Redo after a Self-Cal, a probe change or a x1 / x10 switch (probe AND scope setting). Last Self-Cal 2026-12-15:
  every scope reading before it is void.
- How: tips on the lab supply + (multimeter reading), one ground clip on its minus, VAVG on each channel at the
  V/div and offset of the capture; then tips on their ground clips for the zero.

## Boards
- **F103 6427** (env `dt_f103_6427_cal`, 2026-12-13/14): Vbus true = 1.0706 x read + 0.76 V (gain 31.37, offset =
  Vce(sat) of the supply switch); current sense CS_SHUNT 0.0108 A / 0.0114 B (read ~35 % high before). Tool current
  arguments are real amps. Envs without `_cal` read the raw values.
  Rechecked 2026-12-16 with the #94 calibrateOffsets fix (meter in series, 0.25-1.25 A): meter = 0.966 x ia + 0.024
  A, 0.992 x ib + 0.034 A. Gains kept (within the meter's ~2 %); the ~+25-35 mA intercept on both phases is not
  resolved by this meter (Velleman DVM850BL, 10 A range, 10 mA steps).
- **Multimeter** is a Velleman DVM850BL (10 A input unfused).
- **ESC1** (env `esc1_vbus`, 2026-12-14): Vbus read once at start-up, 12.10 V for 12.04 V on the meter (+0.5 %).
  Current gain not checked against the meter (R reads 5 % below the motor alone: gain maybe ~5 % high).

## Reference motor (6427 wheel, 15 pole pairs)
| Quantity | Value | How | Date |
|---|---|---|---|
| R phase | 0.155 Ohm | DE-5000, 0.31 Ohm line-line | 2026-12-14 |
| L phase | 0.370 mH (Ld 0.358, Lq 0.430) | DE-5000 100 Hz | 2026-12-14 |
| KV | 16.9 rpm/V | charac_run openloop, F103 16.87 and ESC1 16.91 | 2026-12-14 |
| KV | 17.11 / 17.17 rpm/V | back-EMF free coast at 10 / 20 rad/s, scope corrected | 2026-12-16 |

The two KV methods still differ by ~1.5 % (Candas1/simplefoc-work#81).
