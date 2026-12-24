#!/usr/bin/env python3
"""Writes nucleo_shield.kicad_sch (KiCad 7 format) from the tables below, and checks it against them.

The tables are the source: change a pin here, run the script again, do not edit the schematic by hand until the
layout work starts. Needs the KiCad symbol libraries and kicad-cli:
    python make_schematic.py            write the schematic
    python make_schematic.py --check    export the netlist with kicad-cli and compare every net with the tables
"""
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile
import uuid

HERE = pathlib.Path(__file__).resolve().parent
OUT = HERE / "nucleo_shield.kicad_sch"
SYMBOLS = pathlib.Path("/usr/share/kicad/symbols")
PROJECT = "nucleo_shield"
NAMESPACE = uuid.UUID("5b0f6d0e-3f0b-4f0e-9a55-131131131131")

# ST morpho pins used, same position on MB1136 (UM1724 tables 27 and 29) and MB1367 (UM2505 table 16)
CN7 = {8: "GND", 14: "NRST", 16: "+3V3", 19: "GND", 20: "GND", 21: "PB7", 22: "GND", 28: "PA0", 30: "PA1", 32: "PA4"}
CN10 = {2: "PC8", 3: "PB8", 4: "PC6", 5: "PB9", 9: "GND", 17: "PB6", 19: "PC7", 20: "GND", 21: "PA9", 23: "PA8",
        26: "PB15", 27: "PB4", 28: "PB14", 29: "PB5", 30: "PB13", 31: "PB3", 32: "GND", 33: "PA10"}

# Ribbon to the H7, in conductor order: a ground next to each current, SPI clock and PWM pair
BUS = ["GND", "CUR_A", "GND", "CUR_B", "GND", "S1", "GND", "S2", "S3", "GND", "S4", "GND", "RST1",
       "RST2", "RST3", "GND", "PWM_AH", "PWM_AL", "GND", "PWM_BH", "PWM_BL", "GND", "PWM_CH", "PWM_CL", "GND", "GND"]

# (title, [(Nucleo pin, ribbon net, role)]): one 220 ohm resistor per line
SERIES = [
    ("PWM group 1: TIM1, 3PWM or 6PWM", [
        ("PA8", "PWM_AH", "TIM1_CH1"), ("PA9", "PWM_BH", "TIM1_CH2"), ("PA10", "PWM_CH", "TIM1_CH3"),
        ("PB13", "PWM_AL", "TIM1_CH1N"), ("PB14", "PWM_BL", "TIM1_CH2N"), ("PB15", "PWM_CL", "TIM1_CH3N")]),
    ("PWM group 2: TIM4, 3PWM", [
        ("PB6", "PWM_AH", "TIM4_CH1"), ("PB7", "PWM_BH", "TIM4_CH2"), ("PB8", "PB8_R", "TIM4_CH3 or I2C1_SCL")]),
    ("PWM group 3: TIM3, or TIM8 on G4 / F4, 3PWM", [
        ("PC6", "PWM_AH", "CH1"), ("PC7", "PWM_BH", "CH2"), ("PC8", "PWM_CH", "CH3")]),
    ("Sensor (one type at a time)", [
        ("PB3", "S1", "Hall A / enc A / SCK"), ("PB4", "S2", "Hall B / enc B / MISO"),
        ("PB5", "S3", "Hall C / index / MOSI"), ("PA4", "S4", "SPI CS"), ("PB9", "S3", "I2C1_SDA")]),
]
R_SERIES, C_FILTER, R_PULLUP = "220", "3.3n C0G", "4.7k"

R_FP = "Resistor_SMD:R_0805_2012Metric_Pad1.20x1.40mm_HandSolder"
C_FP = "Capacitor_SMD:C_0805_2012Metric_Pad1.18x1.45mm_HandSolder"
P = 2.54


def uid(name):
    return str(uuid.uuid5(NAMESPACE, name))


def block(text, start):
    """The parenthesised expression that starts at `start`."""
    depth, quoted, i = 0, False, start
    while True:
        c = text[i]
        if c == '"' and text[i - 1] != "\\":
            quoted = not quoted
        elif not quoted:
            depth += (c == "(") - (c == ")")
            if depth == 0:
                return text[start:i + 1]
        i += 1


class Sheet:
    def __init__(self):
        self.items, self.lib, self.pins, self.expected, self.count = [], {}, {}, {}, 0

    def load(self, lib_id):
        if lib_id not in self.lib:
            lib, name = lib_id.split(":")
            text = (SYMBOLS / f"{lib}.kicad_sym").read_text()
            body = block(text, text.index(f'(symbol "{name}" '))
            pins = {}
            for m in re.finditer(r"\(pin \w+ \w+ \(at ([-\d.]+) ([-\d.]+)", body):
                pin = block(body, m.start())
                pins[re.search(r'\(number "([^"]+)"', pin)[1]] = (float(m[1]), float(m[2]))
            self.lib[lib_id] = body.replace(f'(symbol "{name}" ', f'(symbol "{lib_id}" ', 1)
            self.pins[lib_id] = pins
        return self.pins[lib_id]

    def symbol(self, lib_id, ref, value, x, y, angle=0, footprint="", ref_at=None, value_at=None, hide_ref=False,
               hide_value=False, bom=True):
        """Places a symbol, returns {pin number: (x, y)} on the sheet."""
        pins = self.load(lib_id)
        rx, ry = ref_at or (x, y - 2.2)
        vx, vy = value_at or (x, y + 2.4)
        hide = lambda h: " hide" if h else ""
        flag = "yes" if bom else "no"
        pin_uuids = " ".join(f'(pin "{n}" (uuid {uid(ref + "." + n)}))' for n in pins)
        self.items.append(f'''(symbol (lib_id "{lib_id}") (at {x:.2f} {y:.2f} {angle}) (unit 1)
    (in_bom {flag}) (on_board yes) (dnp no) (uuid {uid(ref)})
    (property "Reference" "{ref}" (at {rx:.2f} {ry:.2f} {angle}) (effects (font (size 1.27 1.27)){hide(hide_ref)}))
    (property "Value" "{value}" (at {vx:.2f} {vy:.2f} {angle}) (effects (font (size 1.27 1.27)){hide(hide_value)}))
    (property "Footprint" "{footprint}" (at {x:.2f} {y:.2f} 0) (effects (font (size 1.27 1.27)) hide))
    (property "Datasheet" "~" (at {x:.2f} {y:.2f} 0) (effects (font (size 1.27 1.27)) hide))
    {pin_uuids}
    (instances (project "{PROJECT}" (path "/{uid("sheet")}" (reference "{ref}") (unit 1)))))''')
        turn = {0: lambda a, b: (a, -b), 90: lambda a, b: (-b, -a), 180: lambda a, b: (-a, b)}[angle]
        return {n: (x + turn(*p)[0], y + turn(*p)[1]) for n, p in pins.items()}

    def wire(self, *points):
        for a, b in zip(points, points[1:]):
            self.count += 1
            self.items.append(f'(wire (pts (xy {a[0]:.2f} {a[1]:.2f}) (xy {b[0]:.2f} {b[1]:.2f})) '
                              f'(stroke (width 0) (type default)) (uuid {uid(f"wire{self.count}")}))')

    def label(self, name, x, y, left=False, bus=False):
        """Bus nets are global labels, Nucleo pins plain labels. `left`: the text runs to the left of the point."""
        self.count += 1
        angle, just = (180, "right") if left else (0, "left")
        kind = f'global_label "{name}" (shape passive)' if bus else f'label "{name}"'
        just += "" if bus else " bottom"
        self.items.append(f'({kind} (at {x:.2f} {y:.2f} {angle}) (fields_autoplaced) '
                          f'(effects (font (size 1.27 1.27)) (justify {just})) (uuid {uid(f"label{self.count}")}))')

    def text(self, words, x, y, size=1.5, bold=False):
        self.count += 1
        words = words.replace("\n", "\\n")
        self.items.append(f'(text "{words}" (at {x:.2f} {y:.2f} 0) (effects (font (size {size} {size})'
                          f'{" bold" if bold else ""}) (justify left bottom)) (uuid {uid(f"text{self.count}")}))')

    def frame(self, x1, y1, x2, y2):
        self.count += 1
        self.items.append(f'(rectangle (start {x1} {y1}) (end {x2} {y2}) (stroke (width 0.15) (type dash)) '
                          f'(fill (type none)) (uuid {uid(f"frame{self.count}")}))')

    def no_connect(self, x, y):
        self.count += 1
        self.items.append(f'(no_connect (at {x:.2f} {y:.2f}) (uuid {uid(f"nc{self.count}")}))')

    def power(self, net, x, y):
        self.count += 1
        ref = f"#PWR{self.count:03d}"
        dy = 3.8 if net == "GND" else -3.4
        self.symbol(f"power:{net}", ref, net, x, y, value_at=(x, y + dy), hide_ref=True)

    def net(self, net, ref, pin):
        self.expected.setdefault(net, set()).add((ref, str(pin)))


def connector(s, ref, lib, value, x, y, nets, footprint):
    half = max(nets_rows(lib), 1) * P / 2
    pins = s.symbol(f"Connector_Generic:{lib}", ref, value, x, y, footprint=footprint,
                    ref_at=(x + 1.27, y - half - 3.6), value_at=(x + 1.27, y - half - 1.4))
    for n, (px, py) in pins.items():
        net, left = nets.get(int(n)), int(n) % 2 == 1
        if net is None:
            s.no_connect(px, py)
            continue
        bus = net in ("GND", "+3V3") or net in BUS
        reach = 12.7 if bus and ref != "J3" else 5.08  # longer, so that a boxed label does not cover its neighbour
        end = px - reach if left else px + reach
        s.wire((px, py), (end, py))
        s.label(net, end, py, left=left, bus=bus)
        s.net(net, ref, n)


def nets_rows(lib):
    return int(re.search(r"02x(\d+)", lib)[1])


def build():
    s = Sheet()
    s.text("Nucleo-64 shield for the H7 virtual motor", 15, 17, 3, True)
    s.text("One shield per board: NUCLEO-F103RB, NUCLEO-G431RB or NUCLEO-F446RE. 3.3 V signals only, no motor, no power "
           "stage.", 15, 22, 1.6)

    s.frame(12, 27, 108, 168)
    s.text("Nucleo ST morpho connectors", 15, 32, 1.9, True)
    fp = "Connector_PinSocket_2.54mm:PinSocket_2x19_P2.54mm_Vertical"
    connector(s, "J1", "Conn_02x19_Odd_Even", "CN7", 58.42, 66.04, CN7, fp)
    connector(s, "J2", "Conn_02x19_Odd_Even", "CN10", 58.42, 134.62, CN10, fp)

    # series resistors, one column
    number, y = 1, 38.1
    s.frame(112, 27, 238, 236)
    s.text("Series resistors: limit the current if two outputs meet", 115, 32, 1.9, True)
    for title, rows in SERIES:
        s.text(title, 115, y + 1, 1.5, True)
        y += 7.62
        for pin, net, role in rows:
            ref = f"R{number}"
            number += 1
            p = s.symbol("Device:R", ref, R_SERIES, 154.94, y, 90, R_FP)
            s.wire((139.7, y), p["1"])
            s.label(pin, 139.7, y, left=True)
            s.wire(p["2"], (170.18, y))
            s.label(net, 170.18, y, bus=net in BUS)
            s.text(role, 190, y + 0.8, 1.27)
            s.net(pin, ref, 1)
            s.net(net, ref, 2)
            y += 7.62
        y += 5.08

    # ribbon
    s.frame(242, 27, 330, 82)
    s.text("Ribbon to the H7 (same cable on all shields)", 245, 32, 1.9, True)
    connector(s, "J3", "Conn_02x13_Odd_Even", "H7 bus", 284.48, 60.96, dict(enumerate(BUS, 1)),
              "Connector_IDC:IDC-Header_2x13_P2.54mm_Vertical")

    # currents
    s.frame(242, 86, 408, 128)
    s.text("Phase currents from the H7 DAC", 245, 91, 1.9, True)
    for i, (net, pin) in enumerate((("CUR_A", "PA0"), ("CUR_B", "PA1"))):
        x, y = 271.78 + i * 81.28, 101.6
        ref, cap = f"R{number}", f"C{i + 1}"
        number += 1
        s.label(net, x - 12.7, y, left=True, bus=True)
        p = s.symbol("Device:R", ref, R_SERIES, x, y, 90, R_FP)
        s.wire((x - 12.7, y), p["1"])
        cx = x + 12.7
        s.wire(p["2"], (cx, y), (cx + 7.62, y), (cx + 17.78, y))
        s.label(pin, cx + 17.78, y)
        c = s.symbol("Device:C", cap, C_FILTER, cx, y + 3.81, 0, C_FP, (cx - 4.5, y + 3.4), (cx - 7, y + 5.8))
        s.items.append(f'(junction (at {cx:.2f} {y:.2f}) (diameter 0) (color 0 0 0 0) (uuid {uid("j" + cap)}))')
        s.power("GND", *c["2"])
        tp = f"TP{i + 1}"
        t = s.symbol("Connector:TestPoint", tp, pin, cx + 7.62, y, 0, "TestPoint:TestPoint_Pad_D2.0mm",
                     (cx + 11.5, y - 4.6), (cx + 11.5, y - 2.4), bom=False)
        s.items.append(f'(junction (at {t["1"][0]:.2f} {t["1"][1]:.2f}) (diameter 0) (color 0 0 0 0) '
                       f'(uuid {uid("j" + tp)}))')
        for part in ((net, ref, 1), (pin, ref, 2), (pin, cap, 1), ("GND", cap, 2), (pin, tp, 1)):
            s.net(*part)
    s.text("Solder C1 and C2 next to J1: the sampling capacitor of the ADC is filled from them.\n"
           "Filter 0.7 us: the H7 must update the DAC at least 5 us before the current is read.", 245, 126, 1.27)

    # reset
    s.frame(242, 132, 322, 176)
    s.text("Reset: fit ONE jumper = board number", 245, 137, 1.9, True)
    x, y = 276.86, 149.86
    p = s.symbol("Connector_Generic:Conn_02x03_Odd_Even", "JP1", "BOARD 1 / 2 / 3", x, y, 0,
                 "Connector_PinHeader_2.54mm:PinHeader_2x03_P2.54mm_Vertical", (x + 1.27, y - 8.4), (x + 1.27, y - 6))
    for i in range(3):
        a, b = p[str(2 * i + 1)], p[str(2 * i + 2)]
        s.wire(a, (a[0] - 7.62, a[1]))
        s.label(f"RST{i + 1}", a[0] - 7.62, a[1], left=True, bus=True)
        s.wire(b, (b[0] + 5.08, b[1]))
        s.label("NRST_R", b[0] + 5.08, b[1])
        s.net(f"RST{i + 1}", "JP1", 2 * i + 1)
        s.net("NRST_R", "JP1", 2 * i + 2)
    ref = f"R{number}"
    number += 1
    p = s.symbol("Device:R", ref, R_SERIES, 281.94, 162.56, 90, R_FP)
    s.wire((269.24, 162.56), p["1"])
    s.label("NRST_R", 269.24, 162.56, left=True)
    s.wire(p["2"], (294.64, 162.56))
    s.label("NRST", 294.64, 162.56)
    s.net("NRST_R", ref, 1)
    s.net("NRST", ref, 2)
    s.text("The H7 pulls the reset low with an open-drain output.\nNo jumper = board not held by the H7 (to flash it).",
           245, 174, 1.27)

    # PB8 selection
    s.frame(326, 132, 408, 176)
    s.text("PB8: TIM4 or I2C, never both", 329, 137, 1.9, True)
    x, y = 368.3, 152.4
    p = s.symbol("Connector_Generic:Conn_01x03", "JP2", "PB8 USE", x, y, 0,
                 "Connector_PinHeader_2.54mm:PinHeader_1x03_P2.54mm_Vertical", (x + 7, y - 1), (x + 9, y + 1.5))
    for n, net in (("1", "PWM_CH"), ("2", "PB8_R"), ("3", "S1")):
        end = p[n][0] - (15.24 if net in BUS else 5.08)
        s.wire(p[n], (end, p[n][1]))
        s.label(net, end, p[n][1], left=True, bus=net in BUS)
        s.net(net, "JP2", n)
    s.text("1-2: PWM group 2.  2-3: I2C clock.  Open: all other tests.\n"
           "PB8 is also BOOT0 on the G431: set its option bytes\nnSWBOOT0 = 0 and nBOOT0 = 1 once, before using it.",
           329, 174, 1.27)

    # I2C pull-ups
    s.frame(242, 180, 322, 236)
    s.text("I2C pull-ups: jumpers on ONE shield only", 245, 185, 1.9, True)
    for i, net in enumerate(("S1", "S3")):
        x, y = 261.62 + i * 38.1, 203.2
        ref, jp = f"R{number}", f"JP{3 + i}"
        number += 1
        p = s.symbol("Device:R", ref, R_PULLUP, x, y, 0, R_FP, (x + 4, y - 1), (x + 4.5, y + 1.5))
        s.power("+3V3", *p["1"])
        j = s.symbol("Connector_Generic:Conn_01x02", jp, "PULL-UP", x + 5.08, y + 10.16, 0,
                     "Connector_PinHeader_2.54mm:PinHeader_1x02_P2.54mm_Vertical", (x + 10, y + 10), (x + 12, y + 12.5))
        s.wire(p["2"], (x, j["1"][1]), j["1"])
        s.wire(j["2"], (x, j["2"][1]), (x, y + 20.32))
        s.label(net, x, y + 20.32, bus=True)
        for part in (("+3V3", ref, 1), (f"PU{i + 1}", ref, 2), (f"PU{i + 1}", jp, 1), (net, jp, 2)):
            s.net(*part)

    # supplies
    s.frame(326, 180, 408, 236)
    s.text("Supplies", 329, 185, 1.9, True)
    for i, net in enumerate(("+3V3", "GND")):
        x, y = 340.36 + i * 25.4, 205.74
        s.symbol("power:PWR_FLAG", f"#FLG{i + 1:02d}", "PWR_FLAG", x, y, 0, value_at=(x, y - 4), hide_ref=True)
        s.wire((x, y), (x, y + 5.08))
        s.label(net, x, y + 5.08, bus=True)
    t = s.symbol("Connector:TestPoint", "TP3", "GND", 391.16, 205.74, 0, "TestPoint:TestPoint_Pad_D2.0mm",
                 (395.5, 201), (395.5, 203.2), bom=False)
    s.power("GND", *t["1"])
    s.net("GND", "TP3", 1)
    s.text("Each Nucleo is powered by its own USB cable. The 3.3 V rails\nare NOT joined by the ribbon, only the grounds "
           "are.\nPower all the Nucleos before the H7 drives the bus.", 329, 229, 1.27)

    s.text("Current reading synchronised with the PWM (SimpleFOC dev ae7b3ad, _timerToInjectedTRGO):\n"
           "TIM1 and TIM4: F1, F4, G4.   TIM3 and TIM8: G4 only, PWM outputs without low-side current sense on F1 and F4 "
           "(no TIM8 on the F103RB).", 15, 249, 1.5)
    s.text("The H7 side is not designed: board model unknown. It will need pull-downs on the PWM inputs (all outputs float "
           "during reset)\nand a buffer after each DAC (three filters in parallel).", 15, 259, 1.5)
    return s


def write(s):
    libs = "\n".join(s.lib.values())
    body = "\n  ".join(s.items)
    OUT.write_text(f'''(kicad_sch (version 20230121) (generator eeschema)
  (uuid {uid("sheet")})
  (paper "A3")
  (title_block (title "Nucleo-64 shield, H7 virtual motor") (date "2026-12-24") (rev "draft 1")
    (company "foc-testbench") (comment 1 "Not built, not ordered. Generated by make_schematic.py"))
  (lib_symbols
{libs}
  )
  {body}
  (sheet_instances (path "/" (page "1")))
)
''')


def check(s):
    """Every net of the exported netlist holds exactly the pins of the tables, and nothing else is connected."""
    with tempfile.TemporaryDirectory() as tmp:
        out = pathlib.Path(tmp) / "net.xml"
        subprocess.run(["kicad-cli", "sch", "export", "netlist", "--format", "kicadxml", "-o", str(out), str(OUT)],
                       check=True, stdout=subprocess.DEVNULL)
        text = out.read_text()
    found = {}
    for m in re.finditer(r'<net code="\d+" name="([^"]*)"[^>]*>(.*?)</net>', text, re.S):
        if m[1].startswith("unconnected-"):
            continue
        found[m[1].lstrip("/")] = set(re.findall(r'<node ref="([^"]+)" pin="([^"]+)"', m[2]))
    wanted = {frozenset(v): k for k, v in s.expected.items()}
    errors = [f"missing or different: {name} {sorted(nodes)}" for nodes, name in wanted.items()
              if nodes not in map(frozenset, found.values())]
    errors += [f"unexpected: {name} {sorted(nodes)}" for name, nodes in found.items() if frozenset(nodes) not in wanted]
    errors += [f"wrong name: {name} should be {wanted[frozenset(nodes)]}" for name, nodes in found.items()
               if frozenset(nodes) in wanted and not wanted[frozenset(nodes)].startswith("PU")
               and wanted[frozenset(nodes)] != name]
    errors += [f"single pin: {name}" for name, nodes in found.items() if len(nodes) < 2]
    print("\n".join(errors) or f"OK: {len(found)} nets, {sum(map(len, found.values()))} pins, all as in the tables")
    return not errors


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    sheet = build()
    if args.check:
        sys.exit(0 if check(sheet) else 1)
    write(sheet)
    print(OUT.name, "written")
