"""
Phoque2 side of common_tests.py (link: usb in the test file): no probe on this board, everything goes through its USB
serial port. The firmware (env phoque2_enc_fast, lib/testbench/src/board_phoque2.cpp) logs the encoder position, iq and
the target itself (EL, 800 samples), the log is read once the motor is off (ED blocks the loop); EI gives the phase
currents during the run. Virtual bench: the same firmware built for the PC, BENCH_SIM=127.0.0.1:<port>.
"""
import math
import os
import re
import time

import numpy as np

CPR = 4096          # SC60228 [counts per turn]
LOG_N = 800         # EL_N of the firmware
USB_SERIAL = "207732684845"   # USB serial number of the bench Phoque2 (tools/phoque/dfu_cycle.py)
CUTS = r"MOTOR DISABLED[^\n]*|[^\n]*refused[^\n]*|ALIGNMENT FAILED"


class SimPort:
    """serial.Serial look-alike on the server of the PC firmware"""

    def __init__(self, addr):
        from board_mem import SimLink
        self.link = SimLink(addr)

    def write(self, data): self.link.request("W " + data.hex())

    def read(self, _n):
        r = bytes.fromhex(self.link.request("O"))
        if not r: time.sleep(0.02)
        return r

    def reset_input_buffer(self): self.link.request("O")


def open_port(port):
    if os.environ.get("BENCH_SIM"): return SimPort(os.environ["BENCH_SIM"])
    import serial
    from serial.tools import list_ports
    if port in ("", "rtt", "auto"):
        found = [q.device for q in list_ports.comports() if q.serial_number == USB_SERIAL]
        if not found: raise RuntimeError("Phoque2 not found on USB")
        port = found[0]
    return serial.Serial(port, 115200, timeout=0.02)


class UsbBench:
    def __init__(self, spec, port, vbus):
        self.spec, self.port, self.direction = spec, open_port(port), None
        lo, hi = spec["vbus_range"]
        if not lo <= vbus <= hi: raise RuntimeError(f"supply {vbus} V: {lo} to {hi} V")
        self.vbus = vbus
        self.comp = spec["deadtime_per_vbus"] * vbus
        self.voltage = math.ceil(20 * (spec["voltage_run"] + self.comp)) / 20   # up to the next 0.05 V

    def cmd(self, *cs):
        for c in cs:
            self.port.write((c + "\n").encode()); time.sleep(0.05)

    def ask(self, c, until, timeout=2.0):
        self.port.reset_input_buffer(); self.cmd(c)
        return self.read_until(until, timeout)

    def read_until(self, until, timeout):
        t, end = "", time.perf_counter() + timeout
        while time.perf_counter() < end:
            t += self.port.read(4096).decode(errors="replace")
            bad = re.search(CUTS, t)
            if bad: raise RuntimeError(bad[0].strip())
            m = re.search(until, t)
            if m: return m
        raise RuntimeError(f"no answer to {until!r} in {timeout} s")

    def current(self, ms=300):
        """mean phase currents over ms [A x3], peak [A], motor enabled"""
        m = self.ask(f"EI{ms}", r"I (\S+) (\S+) (\S+) (\S+) \d+ ([01])\s", ms / 1000 + 1)
        return [float(m[k]) for k in (1, 2, 3)], float(m[4]), m[5] == "1"

    def stop(self): self.cmd("ME0", "ME0")

    def start(self):
        """checks (motor off), session voltage, stored encoder zero: nothing moves"""
        self.stop()
        if self.current(100)[2]: raise RuntimeError("the motor is enabled")
        self.ask("E", r"DRV8323[^\n]*fault 0", 3)
        m = self.ask("EC0.1", r"EC duty \S+ phase (\S+) V vbus (\S+)\s")
        self.cmd("EC")
        supply, bus = float(m[1]) / 0.1, float(m[2])
        if abs(supply / bus - 1) > 0.02 or abs(bus / self.vbus - 1) > 0.06:
            raise RuntimeError(f"supply {self.vbus} V expected, board reads {bus:.2f} V and computes with {supply:.2f} V")
        self.old = {c: float(self.ask(c, r":\s*(-?[\d.]+)")[1]) for c in ("MVP", "MVI", "MVF", "MLC")}
        # refused by the firmware above its ceiling for this supply
        self.ask(f"EM{self.voltage:.2f},{self.spec['default_voltage'][1]}", r"EM foc \S+ align \S+ max \S+\s")
        self.direction = int(self.ask("EZ", r"direction: (-?1)\s", 5)[1])

    def finish(self):
        self.stop(); self.cmd("M0", "XH0", "D0")
        if self.direction is not None:
            self.cmd(*(f"{c}{v:g}" for c, v in self.old.items()), "EM{},{}".format(*self.spec["default_voltage"]))

    def standstill(self):
        pos = lambda: int(self.ask("E", r"encoder pos (-?\d+)", 3)[1])
        end, last = time.perf_counter() + 10, pos()
        while time.perf_counter() < end:
            time.sleep(0.5); now = pos()
            if abs(now - last) <= 2: return
            last = now
        raise RuntimeError("the bell does not stop")

    def play(self, test, traces):
        if test["limit"] > self.spec["max_limit"]:
            raise RuntimeError(f"current limit {test['limit']} A above {self.spec['max_limit']} A")
        self.standstill()
        total = sum(ph["s"] for ph in test["phases"])
        period = int((total + 0.6) / LOG_N * 1e6)
        self.cmd(*self.spec["setup"], f"D{self.comp:.4f}", f"MLC{test['limit']}", "XH1")
        peaks, off = {}, {}
        self.cmd(f"EL{period}")
        t_log = time.perf_counter()
        try:
            self.cmd("ME1")
            for ph in test["phases"]:
                end = time.perf_counter() + ph["s"]
                self.cmd(*(["ME0"] if ph.get("motor_off") else ph["send"]))
                peaks[ph["name"]] = 0.0
                while end - time.perf_counter() > 0.15:
                    mean, peak, on = self.current(100)
                    if on == bool(ph.get("motor_off")): raise RuntimeError(f"{ph['name']}: motor {'on' if on else 'off'}")
                    if peak > self.spec["peak_stop"]: raise RuntimeError(f"{ph['name']}: current {peak:.2f} A")
                    peaks[ph["name"]] = max(peaks[ph["name"]], peak)
                    off[ph["name"]] = max(mean) - min(mean)
                time.sleep(max(0, end - time.perf_counter()))
        finally:
            self.stop()
        time.sleep(max(0, t_log + period * LOG_N * 1e-6 + 0.2 - time.perf_counter()))
        log = self.dump()
        parts = split(log, test["phases"])
        res, before = {}, 0.0
        for ph, d in zip(test["phases"], parts):
            target = None if ph.get("motor_off") else float(ph["target"])
            m = measure(d, target, before)
            if target is None: m["off_diff"] = off[ph["name"]]
            else: m["i_phase_peak"] = peaks[ph["name"]]
            res[ph["name"]] = m
            traces[ph["name"]] = {k: d[:, n] for n, k in enumerate(("t", "pos", "iq", "uq", "target", "en"))}
            before = target or 0.0
        return res

    def dump(self):
        """board log: t [s], pos [rad, motor direction], iq [A], uq [V], target [rad/s], enabled"""
        text = self.ask("ED", r"EL_BEGIN[^\n]*\n[^\n]*\n([\s\S]*?)EL_END", 5)[1]
        d = np.array([x.split(",") for x in text.split()], float)
        if len(d) != LOG_N: raise RuntimeError(f"board log: {len(d)} samples instead of {LOG_N}")
        d[:, 0] *= 1e-6; d[:, 1] *= self.direction * 2 * math.pi / CPR; d[:, 2:5] *= 1e-3
        return d


def split(log, phases):
    """the log cut at the phase starts, seen in the log itself: change of target, motor off"""
    starts, k = [], 0
    for ph in phases:
        hit = log[k:, 5] == 0 if ph.get("motor_off") else (log[k:, 5] == 1) & (np.abs(log[k:, 4] - ph.get("target", 0)) < 0.01)
        if not hit.any(): raise RuntimeError(f"phase {ph['name']} not found in the board log")
        k += int(np.argmax(hit)); starts.append(k)
    ends = starts[1:] + [len(log)]
    out = []
    for ph, a, b in zip(phases, starts, ends):
        d = log[a:b].copy()
        if not ph.get("motor_off"): d = d[d[:, 5] == 1]
        d[:, 0] -= d[0, 0]
        if d[-1, 0] < 0.9 * ph["s"] - 0.1: raise RuntimeError(f"phase {ph['name']}: only {d[-1, 0]:.2f} s in the board log")
        out.append(d)
    return out


def measure(d, target, before, width=0.02):
    t, pos, iq = d[:, 0], d[:, 1], d[:, 2]
    half = t > t[-1] / 2
    m = dict(speed=float((pos[half][-1] - pos[half][0]) / (t[half][-1] - t[half][0])),
             travel_end=float(np.degrees(np.ptp(pos[half]))))
    if target is None:
        moving = np.nonzero(np.abs(pos - pos[-1]) > math.radians(1))[0]
        m["coast"] = float(t[min(moving[-1] + 1, len(t) - 1)]) if len(moving) else 0.0
        return m
    from common_tests import smooth
    k = max(1, round(width / np.median(np.diff(t))))
    v, tv = (pos[k:] - pos[:-k]) / (t[k:] - t[:-k]), t[k:]
    step = target - before
    away = np.nonzero(np.abs(v - target) > 0.15 * abs(step))[0]
    m.update(speed_sd=float(v[tv > t[-1] / 2].std()), overshoot=float(max(0, ((v - target) * np.sign(step)).max())),
             settle=float(tv[away[-1]]) if len(away) else 0.0, i_peak=float(np.abs(smooth(t, iq, width)).max()),
             iq=float(iq[half].mean()))
    return m
