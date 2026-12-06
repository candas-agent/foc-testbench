# Bench mount: 5065 motor + Phoque board

Printed mount to run a 5065 outrunner on a Phoque board with the on-board SC60228 magnetic encoder as the reference
angle, to compare **hall sensors, magnetic encoder and sensorless** on the same motor. Status: design only, not
printed yet (rendered with OpenSCAD 2021.01: all parts compile as single solids, the `assert`s pass).

Model: [`banc_5065_phoque.scad`](banc_5065_phoque.scad) (parametric OpenSCAD, comments in French). Pick the part with
`piece` = `tout` (assembly preview), `cadre`, `plaque_arriere`, `porte_aimant`, `cale`. The single parts come out in
their print orientation; **none needs support**.

**Status (2026-12-06)**: rear plate being printed, nothing assembled yet. Firmware, board choice (Phoque2), open
measurements and next steps: `docs/phoque2.md` on branch `claude/great-brahmagupta-p7zr9b`.

## Parts

- **cadre** (frame): front plate screwed on the motor face (4× M4 cylinder head, heads on the outer face), 4 arms
  around the can (3 mm radial clearance, the can turns), base with clamping slots. M3 brass insert at the end of each
  arm. Central hole Ø18 for the front hub (`front_hole_d`, to measure; an `assert` keeps ≥ 1.5 mm of bearing between
  it and the M4 heads).
- **plaque_arriere** (rear plate): screwed on the arms with 4× M3 cylinder head (heads on the board side, outside the
  board), 4 posts holding the Phoque board (sensor side towards the motor). Separate from the frame so that both
  print flat: in one piece the rear plate is a 76 × 83 mm roof on 4 arms. The screws position it (±0.2 mm, like the
  M4 holes).
- **porte_aimant** (magnet holder): Ø30 disc screwed **on the back of the can** with 4 M3 countersunk screws (it
  stays on the motor and turns with it), centred by a Ø14 recess on the central boss, magnet pocket open on the board
  side, 1.5 mm floor between the shaft tip and the magnet (the magnet does not touch the steel shaft). **Glue the
  magnet** in its pocket with epoxy (cyanoacrylate sticks badly to PETG, per the Phoque manual): it turns at up to ~8000 rpm (320 KV × 26 V). Print flat, Ø14
  recess on the bed.
- **cale**: 0.5 mm washers under the board to increase the air gap. The mount gives 1.5 mm magnet-to-IC; the
  Moddingear Phoque example says ~2 mm is optimal: one washer per post. Compare with the noise test (docs/phoque2.md).

### Screws
| Where | Screw | Length | Note |
|---|---|---|---|
| Frame on the motor face | 4× M4 cylinder head | original thread depth + 5 mm (plate) | never deeper into the motor than the originals (windings) |
| Magnet holder on the can | 4× M3 countersunk 90° (head Ø5.5-6, `m3_head_d` = 6) | 8 mm with head → 3.7 mm into the can | 4.3 mm under the head (`clamp_t` + cone, `echo`); check against the depth of the can holes, 12 mm is too long |
| Rear plate on the arms | 4× M3 cylinder head | 8 mm → 5 mm into the insert | 12 mm bottoms out (6 mm holes) |
| Board on the posts (no shield) | 4× M3 cylinder head + washer | 8 mm (PCB 1.6 + ring terminal) | no countersunk head: the cone clamps the terminal badly |
| Board + Power Shield | 4× M3 male-female brass standoffs 4 mm + 4× M3 cylinder head ~6 mm | male thread ≥ 5 mm | power through the standoffs |

### Power through the mounting holes
The Phoque takes its power through its mounting holes: H2 = +, H1/H4 = GND, H3 = brake MOSFET drain. The manual asks
that **no plastic be in compression in the power path** (it creeps when warm and the contact loosens): the posts are
made for **M3 brass heat-set inserts** (`post_hole_d = 4.0`, post Ø8.5). Set each insert **flush with the post top or
0.1-0.2 mm proud**: the board pad then bears on the brass, so the clamping loop (screw or standoff → PCB → insert) is
all metal and the plastic only holds the insert. H3 is live too: keep it isolated from the others.

With the **Phoque Power Shield** ([Moddingear/Phoque-PowerShield](https://github.com/Moddingear/Phoque-PowerShield):
50 × 50 mm, same 43 mm holes, XT60, 3× 470 µF Ø10 × 17 mm capacitors, 2.8 Ω PCB brake resistor): stack it on the
outer side of the Phoque with **4 mm M3 male-female brass standoffs**. The male thread goes through the Phoque into
the insert (≥ 3 mm of thread in the insert), the shield is screwed on top with 4× M3 cylinder head ~6 mm. Power comes
through the XT60 and the standoffs: no ring terminals. The capacitors stand on the outer side (17 mm, free space
behind the rear plate). Trim the through-hole leads of the shield short (4 mm gap to the Phoque top side). The PCB
resistor heats quickly (26 V / 2.8 Ω ≈ 9 A ≈ 240 W): short brakes only, driven by the comparator threshold.

### Printing
- cadre: front plate on the bed, arms up.
- plaque_arriere: motor face on the bed, posts up.
- porte_aimant: Ø14 recess on the bed.
- Brass inserts: 4 in the posts, 4 at the arm ends (Ø4 holes, 6 mm deep in the arms).

### STL files
[`stl/`](stl): `cadre.stl`, `plaque_arriere.stl`, `porte_aimant.stl`, `cale.stl` (4 washers), exported with the
default parameters of the `.scad`, already in print orientation. Suggested materials: porte_aimant in PETG (screwed on
the can, which heats up), plaque_arriere in PLA, cadre in PLA for low-current tests (its front plate takes the stator
heat: PETG for long tests under load). porte_aimant: 100 % infill or ≥ 5 perimeters. **Change a parameter → export
the STL again** (commands below) and commit both together.

## Measured dimensions (calipers, motor BDUAV 5065-320KV)

| What | Value |
|---|---|
| Front face to shaft tip (rear) | 62 mm (measurements vary 61-62) |
| Front face to rear face of the can | 59 mm |
| Can diameter | 50 mm |
| Front mounting holes | 4× M4 on a Ø30 circle (opposite holes) |
| Rear of the can | central boss Ø14 (with the shaft tip), 4× M3 on a Ø20 circle |
| Magnet | Ø6 × 3 mm, diametrically magnetised (one supplied per Phoque board) |

To check / still unknown: orientation of the hole patterns (`bolt_angle`, `rotor_bolt_ang`), front hub diameter
(`front_hole_d`), screw head dimensions, SC60228 air gap range (datasheet; 1.5 mm assumed), pole pairs (12N14P → 7
assumed). Only the SC60228 is on the sensor side of the Phoque: the rotating disc is 2.5 mm from the board.

## Next: 6354 variant (once the 5065 mount works)

Measured (calipers): can Ø63, front face to shaft tip 55 mm, front 4× M4 on a Ø30 circle (same as the 5065), rear
central boss Ø30 with the 4× **M4** on a Ø20 circle **on the boss** (inside it, unlike the 5065). From a photo of the rear: the
boss is flat, 1-1.5 mm high above the can face, the shaft tip is flush with it (so 55 mm = front face to boss face),
the cooling openings start right around the boss with the windings visible through them. The M4 holes of the boss are
deep (enough thread). Nothing protrudes from the front face (the shaft circlip stays below it): `front_hole_d` 18 is
fine. Missing: winding (12N14P?, firmware only).
Changes expected: `can_d` 63, `plate` ~88 (the can no longer passes between two arms: insert it from the rear before
the rear plate). Magnet holder: flat floor on the boss face (no shaft pocket), centring skirt over the Ø30 boss only
0.8 mm deep (less than the lowest boss height, so the disc bears on the boss and not on the can), disc ~Ø35 to cover
as little of the cooling openings as possible, M4 countersunk screws through the floor into the boss; fit test ring
first. `rear_open_d` ~41.

## Phoque boards (robonomicon.eu, Phoque1/2/3 user manuals)

| | Phoque1 | Phoque2 | Phoque3 |
|---|---|---|---|
| MCU / gate driver | STSPIN32G4 (STM32G431 + gate driver, set over internal I2C) | STM32G431CB + DRV8323RS (SPI, CS PC14, nFAULT PC15) | STM32C552 + DRV8323RS |
| Arduino / SimpleFOC | yes (board defs, Arduino-FOC-drivers) | yes (board defs, Arduino-FOC-drivers, `DRV832xDriver6PWM`) | **no** (MCU too recent) |
| Current sense | MCU opamps, 8/16/32 V/V, offset so asymmetric (−14.4 / +16.3 A at 32 V/V) | DRV8323 amps, 5/10/20/40 V/V, symmetric (±11.25 A at 40 V/V) | as Phoque2 |
| SC60228 (SPI) | PB3/PB4/PB5, CS PD2; **shares J6 with the external ABZ** | SPI3 PC10/PC11, CS PC6, own bus | shared SPI, CS PB2 |
| Hall / ABZ input | J5 spare pins (PC3, PA4, PA6) usable as GPIO | **J5 ABZ** PB3/PA6/PA4 (TIM3), pin 1 3.3 V or 5 V (jumper) | J5 ABZ |
| Supply | 5.5-36 V | 6-36 V | 6-36 V |

Common: 3 mΩ shunts, 2 mΩ MOSFETs (peak 120 A), back-EMF sensing, NTC, bus voltage, potentiometer, USB-C (serial +
DFU: hold BOOT, press RESET, board powered), SWD on J2, CAN-FD, brake MOSFET on H3 driven by a comparator. 43 mm
square M3 holes: H2 = +, H1/H4 = GND, H3 = brake MOSFET drain; on plastic use soldered/brass standoffs or inserts (the
manual warns plastic under the power screws melts and loosens). SC60228 at the exact centre of the back.

**First board for this bench: Phoque2.** Same MCU as the B-G431B-ESC1 (STM32G431CB, env `esc1`), its own SPI bus
for the SC60228 and a separate J5 ABZ/hall input (with 5 V option), so hall, encoder and sensorless can run together,
and symmetric current sense.

- Motor halls on J5: adapter cable (motor connector is not ZH). Open collector halls: STM32 internal pull-ups
  (`Pullup::USE_INTERN`) for short cables, 2.2-4.7 kΩ to 3.3 V otherwise.
- Very low phase resistance on the 5065 / 6354: start with a low `voltage_limit` (0.5-1 V) and the supply current
  limit, then current control.

## Rendering from the command line (for Claude Code)

```sh
openscad -o cadre.stl -D 'piece="cadre"' banc_5065_phoque.scad
openscad -o plaque_arriere.stl -D 'piece="plaque_arriere"' banc_5065_phoque.scad
openscad -o porte_aimant.stl -D 'piece="porte_aimant"' banc_5065_phoque.scad
openscad -o preview.png --imgsize=1200,900 --viewall --autocenter --camera=0,0,0,60,0,30,0 banc_5065_phoque.scad
```

Without a display, prefix the PNG command with `xvfb-run -a` and add `--render`. The `echo` in the console gives the
post length, the board position, the disc-to-board clearance, the M4 head bearing around the front central hole and the extra
length of the M3 screws; the `assert`s stop on a collision of the arms with the can, posts that are too short,
M4 heads overhanging the central hole or a disc too close to the sensor.
