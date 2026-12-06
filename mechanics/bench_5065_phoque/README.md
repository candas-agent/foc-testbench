# Bench mount: 5065 motor + Phoque board

Printed mount to run a 5065 outrunner on a Phoque board with the on-board SC60228 magnetic encoder as the reference
angle, to compare **hall sensors, magnetic encoder and sensorless** on the same motor. Status: design only, not
printed yet (first version written without an OpenSCAD render: check it before printing).

Model: [`banc_5065_phoque.scad`](banc_5065_phoque.scad) (parametric OpenSCAD, comments in French). Pick the part with
`piece` = `tout` (assembly preview), `support`, `porte_aimant`, `cale`.

## Parts

- **support**: front plate screwed on the motor face (4× M4), 4 arms around the can (3 mm radial clearance, the can
  turns), rear plate with 4 posts holding the Phoque board (sensor side towards the motor), base with clamping slots.
- **porte_aimant** (magnet holder): Ø30 disc screwed **on the back of the can** with its 4 M3 screws (it stays on the
  motor and turns with it), centred by a Ø14 recess on the central boss, magnet pocket on the board side, 1.5 mm
  floor between the shaft tip and the magnet. Use M3 screws ~3 mm longer than the original ones, never deeper into
  the can than the originals (windings). Print flat, Ø14 recess on the bed.
- **cale**: 0.5 mm washers under the board to increase the air gap.

## Measured dimensions (calipers, motor BDUAV 5065-320KV)

| What | Value |
|---|---|
| Front face to shaft tip (rear) | 62 mm (measurements vary 61-62) |
| Front face to rear face of the can | 59 mm |
| Can diameter | 50 mm |
| Front mounting holes | 4× M4 on a Ø30 circle (opposite holes) |
| Rear of the can | central boss Ø14 (with the shaft tip), 4× M3 on a Ø20 circle |
| Magnet | Ø6 × 3 mm, diametrically magnetised (one supplied per Phoque board) |

To check / still unknown: orientation of the hole patterns (`bolt_angle`, `rotor_bolt_ang`), SC60228 air gap range
(datasheet; 1.5 mm assumed), height of the components on the sensor side of the board (rear plate opening Ø36),
pole pairs (12N14P → 7 assumed).

## Phoque boards (robonomicon.eu, Phoque1/2/3 manuals)

- 43 mm square M3 holes, SC60228 at the exact centre of the back. Power through the mounting holes: H2 = +, H1/H4 =
  GND, H3 = brake MOSFET drain.
- Hall input: J5 (ABZ) on Phoque2/3, pin 1 supply 3.3 V or 5 V (solder jumper). Hall connector of the motor is not
  ZH: adapter cable needed. Open collector halls: STM32 internal pull-ups (`Pullup::USE_INTERN`) for short cables,
  2.2-4.7 kΩ to 3.3 V otherwise.
- Phoque3 (STM32C5): no Arduino / SimpleFOC support yet.
- Very low phase resistance on the 5065 / 6354: start with a low `voltage_limit` (0.5-1 V) and the supply current
  limit, then current control.

## Rendering from the command line (for Claude Code)

```sh
openscad -o support.stl -D 'piece="support"' banc_5065_phoque.scad
openscad -o porte_aimant.stl -D 'piece="porte_aimant"' banc_5065_phoque.scad
openscad -o preview.png --imgsize=1200,900 --viewall --autocenter --camera=0,0,0,60,0,30,0 banc_5065_phoque.scad
```

The `echo` in the console gives the post length and the board position; the `assert`s stop on a collision of the
arms with the can or posts that are too short.
