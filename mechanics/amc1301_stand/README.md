# Stand for the AMC1301 current module

Printed T stand that holds the 3-channel AMC1301 module (the bench current reference) upright, so its cables no longer
drag it around the desk. **Status (2026-12-22): printed in PLA, mounted, works.**

![preview](preview.png)

- One piece, 100 × 95 mm foot, 100 mm high. Motor terminals on the right, SMA outputs in front, near the foot.
- Module holes: 74.1 × 73.2 mm, Ø3.2 (seller drawing 74.0, calipers 74.2). Checked with `hole_test_frame.stl`
  (3 g; tab on the terminal side, the pattern is not square).
- Screws: 4× M3, 10 or 12 mm (post holes 11 mm deep).

| File in [`stl/`](stl) | Use |
|---|---|
| `stand_m3_direct.stl` | M3 screwed straight into the plastic (Ø2.7 holes), the one printed |
| `stand_m3_inserts.stl` | M3 brass inserts (Ø4.0 holes), not printed |
| `hole_test_frame.stl` | quick check of the hole pattern before the long print |

Print standing on its foot, no supports, 100 % infill for the weight (~165 g). A lighter print slides more easily: use
rubber feet, double-sided tape or the 3 countersunk holes of the foot (Ø4.5).

`model/` holds the parametric source (Partdown, the text format of Claude's 3D Builds; drop the `.txt` inside the
language). To change a size, edit the `param` lines of `stand.part.txt` and export the STL again.
