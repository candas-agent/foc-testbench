"""Simulated Phoque2 board for `session.py --mock` (#124): answers the commands of the bench firmware (phoque2_enc) and
of the designer firmware (phoque2_designer*) with the values measured on 21/12, so a whole sequence can be rehearsed
(parsing, step order, the voltage safety net) before the bench. Not a motor model: it never tells whether the
motor would really do it. MOCK_LACK=foc or align: the first closed-loop / alignment try lacks voltage (safety net test)."""
import os, re, time
U0_24 = float(os.environ.get("MOCK_U0", 0.62))   # MOCK_U0=1.05: 24 V threshold above the first hold ramp (second ramp, vstep / qstep skipped)
import numpy as np

PP, PSI, R, IFR = 7, 3.10e-3, 0.095, 0.57


class MockSerial:
    def __init__(self, *a, **k):
        self.buf, self.fw, self.speeds, self.ec, self.db, self.kind = "", "phoque2_enc", [], None, 0.0, 0; self.db0 = 0.0
        self.foc, self.align, self.vec, self.duty, self.ej = 0.6, 0.6, 0.6, 0.0, None
        self.ol, self.ol_t, self.mlv, self.t_ol = float(os.environ.get("MOCK_ANGLE", 1.234)), None, 1.0, time.time()   # open-loop angle, target
        self.lack = os.environ.get("MOCK_LACK", ""); self.lacked = set()

    @property
    def vs(self): return self.vbus   # generic firmware (23/12): the supply value is the bus read at start-up
    @property
    def vbus(self): return float(os.environ.get("MOCK_VBUS", 12.0))   # MOCK_VBUS=24: the lab supply at 24 V

    def write(self, b):
        now = time.time(); gap, self.t_rx = now - getattr(self, "t_rx", now), now
        if gap > 2.0 and getattr(self, "on", False) and getattr(self, "xh", False):   # HEARTBEAT_TIMEOUT_MS
            self.on = False; self.buf += "MOTOR DISABLED: heartbeat lost\n"; return
        for c in b.decode().split("\n"):
            if c.startswith("XH"): self.xh = c == "XH1"
            if c: self.handle(c.strip())

    def handle(self, c):
        self.buf += (self.designer(c) if self.fw.startswith("phoque2_designer") else self.bench(c))

    # ---- designer firmware (src/phoque2cs) ----
    def designer(self, c):
        if c == "S":
            return ("vbus his 11.62 V, bench gain 12.22 V, nFAULT 1, duty 0.000\ntemp his 97 C, raw 806, NTC high side 30.5 C, "
                    "NTC low side 96.9 C\noffsets V 1.65120 1.64980 1.65310 (steps 2049.2 2047.5 2051.6)\n")
        if c.startswith("P"):
            self.duty = float(c[1:]) if len(c) > 1 else 0.0
            return f"P duty {self.duty:.3f} phase {self.duty * 12:.3f} V vbus 12.20\n" if self.duty else "P off\n"
        if c.startswith("N"):
            sd = (1.3, 1.2, 2.9) if "smp24" not in self.fw else (1.3, 1.2, 1.3)
            return f"N 2000 duty {self.duty:.3f}\n" + "".join(
                f"  {p} mean {m:+.1f} sd {s * 6.7:.1f} min -20.0 max 20.0 mA, sd {s:.2f} steps\n" for p, m, s in zip("UVW", (2, -3, 5), sd))
        if c.startswith("T"): return f"T {c[1:]}\n"
        if c.startswith("L"):
            if len(c) > 1: self.vec = float(c[1:])
            return f"L {self.vec:.3f}\n"
        if c[0] in "UVW":
            v = float(c[1:])
            if v > self.vec: return "vector refused: v out of 0..L\n"
            i = max(0.0, (v - 0.33) / 0.091); k = "UVW".index(c[0])
            cur = [-i / 2] * 3; cur[k] = i
            if c[0] == "V" and "smp24" not in self.fw: cur[2] += 0.1 * i   # W reads part of V (6.5 cycles)
            return f"VEC {c[0]} {v:.3f} 1000 {cur[0]:.4f} {cur[1]:.4f} {cur[2]:.4f} {abs(i):.3f} 14000 done\n"
        return ""

    def ol_step(self):
        """open-loop angle, slewed to the target at MLV while enabled. Negative (MOCK_ANGLE=-4.332, the bench on 23/12): the
        Cortex-M4 _sin() gives 0, no voltage between the phases, no current"""
        now = time.time(); dt, self.t_ol = now - self.t_ol, now
        if getattr(self, "on", False) and self.ol_t is not None:
            self.ol += max(-self.mlv * dt, min(self.mlv * dt, self.ol_t - self.ol))
        return self.ol >= 0

    # ---- bench firmware (phoque2_enc) ----
    def bench(self, c):
        pos = self.ol_step()
        if c == "MC4": self.ol_t = self.ol
        if c.startswith("MLV"): self.mlv = float(c[3:])
        if not pos and self.db and c == "EU": return "U 12.0244 12.0244 12.0244 24.049 -0.030 0.040 -0.010 1\n"
        if not pos and self.db and c.startswith("EI"): return "I -0.030 0.040 -0.010 0.200 100 1\n"
        if c == "E": return "encoder pos -581 (-51.06 deg) reads 1 errors 0 on 1\nDRV8323 nFAULT pin 1 fault 0 ocp 0\ntemp raw 800 (0.6 V): NTC high side 30.5 C, NTC low side 96 C\n"
        if c == "EM": return "EM refused: out of 0..PHOQUE_SESSION_MAX_V\n"   # as the board (23/12)
        if c.startswith("EM"):
            if len(c) > 2:
                f, al = (float(x) for x in c[2:].split(","))
                if max(f, al) > (1.5 if self.vs > 20 else 1.0): return "EM refused: out of 0..PHOQUE_SESSION_MAX_V\n"
                self.foc, self.align = f, al
            return f"EM foc {self.foc:.3f} align {self.align:.3f} max {1.5 if self.vs > 20 else 1.0:.2f}\n"
        if c == "ME1": self.t_en = time.time()
        if c.startswith("EI") and self.db and time.time() - getattr(self, "t_en", 0) > 30: return "MOTOR DISABLED: run timeout\n"   # RUN_TIMEOUT_S
        if c.startswith("EI"):
            dead = os.environ.get("MOCK_DEAD", "")   # "U": half bridge U puts nothing out; "all": threshold above the ceiling
            if self.db and dead:
                el = (getattr(self, "last_m", 0.0) * 7) % (2 * np.pi); u_axis = min(abs(el - np.pi / 2), abs(el - 3 * np.pi / 2)) < 0.3
                i = 0.0 if dead == "all" or u_axis else max(0.0, (self.db - 0.55) * 32)
                return f"I 0.010 {i:.3f} {-i:.3f} {i + 0.02:.3f} 100 1\n"
            if self.db >= float(os.environ.get("MOCK_CUT", 9)): self.db = 0.0; self.on = False; return "MOTOR DISABLED: overcurrent\n"
            if self.db: i = max(0.0, (self.db - (U0_24 if self.vs > 20 else 0.33)) * 32 * float(os.environ.get("MOCK_GAIN", 1))); return f"I {i:.3f} {-i / 2:.3f} {-i / 2:.3f} {i + 0.2:.3f} 100 1\n"
            return "I 0.0 0.1 -0.1 1.2 100 1\n"
        if c == "EZ": return "Stored alignment used\nzero el. angle: 3.7368\ndirection: -1\n"
        if c == "EA":
            if self.lack == "align" and "align" not in self.lacked: self.lacked.add("align"); return "Failed to notice movement\nALIGNMENT FAILED\n"
            return "zero el. angle: 3.7368\ndirection: -1\n"
        if c == "DC2": return f"Measured compensation [V]: {0.467 if self.vs > 20 else 0.2492}\nRatio to Vbus*dead_zone: 1.038\n"
        if c.startswith("EC"):
            arg = c[2:].split(","); self.ec = float(arg[0]) if arg[0] else None; self.ec_only = int(arg[1]) if len(arg) > 1 else None
            only = f"EC only {'UVW'[self.ec_only]} " if self.ec_only is not None else ""
            return f"{only}EC duty {self.ec} phase {self.ec * self.vs:.3f} V vbus {self.vbus:.2f}\n" if self.ec else "EC off\n"
        if c == "EO": return "O 1.65000 1.65120 1.64980\n"
        if c.startswith(("EV", "EW", "EN")): self.kind = 2 if c.startswith("EN") else 1; self.db_en = bool(self.db); self.en_log = int(getattr(self, "on", False)); return "EL full\n"
        if c.startswith(("EL", "EK")): self.kind = 0; self.speeds = []   # EK: Ud in the target column (left as the target here)
        if c.startswith("EJ"):
            amps, ms, vmax = (float(x) for x in c[2:].split(",")); self.ej = (amps, vmax); self.kind = 3
            return "EJ done: still\n"
        if c == "EU": return (f"U {6 + self.db:.4f} {6 - self.db / 2:.4f} {6 - self.db / 2:.4f} 12.1 {self.db * 5:.3f} "
                              f"{-self.db * 2.5:.3f} {-self.db * 2.5:.3f} 1\n")
        if c.startswith("DB"): self.db0, self.db = self.db, float(c[2:])
        if c == "ME0": self.db_log = (self.db0, self.db) if self.db else getattr(self, "db_log", None); self.db = 0.0
        if c == "MMG6": return f"Monitor | angle: {self.ol:.3f}\n"
        if c == "MMG1": return f"Monitor | Vq: {PSI * PP * (self.last_m or 0) + 0.02:.3f}\n"   # kvrun
        if c == "MMG2": return "Monitor | Vd: 0.004\n"
        if c == "MMG3": return "Monitor | Cq: 0.570\n"
        if c in ("ME1", "ME0"): self.on = c == "ME1"
        if c == "MVF": return "0.005\n"
        if re.match(r"M-?[\d.]+$", c): self.speeds.append(float(c[1:])); self.last_m = self.ol_t = float(c[1:])
        if c == "ED" and getattr(self, "on", False) and not self.db and self.last_m:   # ED blocks the loop: cut while turning (23/12 13:51)
            self.on = False; return self.dump() + "MOTOR DISABLED: overcurrent\n"
        if c == "ED":   # one dump in three cut short, as on the bench on 23/12; raw encoder positions (direction -1)
            self.n_ed = getattr(self, "n_ed", 0) + 1; t = self.dump()
            return t[:len(t) // 2] if self.n_ed % 3 == 1 else t
        return ""

    def dump(self):
        n = 800
        dbl = getattr(self, "db_log", None)
        if self.kind == 2 and dbl and self.db_en:   # EN then DB: current step on phase U, 450 us
            f = lambda u: max(0.0, (u - (U0_24 if self.vs > 20 else 0.33)) * 32); t = np.arange(n) * 50e-6
            i = f(dbl[1]) + (f(dbl[0]) - f(dbl[1])) * np.exp(-np.maximum(t - 1e-3, 0) / 450e-6)
            rows = [f"{int(x * 1e6)},0,{int(1e3 * y)},{int(-5e2 * y)},{int(-5e2 * y)},1" for x, y in zip(t, i)]
        elif self.kind == 2:   # EN: currents at rest
            rng = np.random.default_rng(1); t = np.arange(n) * 213e-6; x = rng.normal(0, 8, (n, 2))
            rows = [f"{int(a * 1e6)},0,{int(-v - w)},{int(v)},{int(w)},0" for a, (v, w) in zip(t, x)]
        elif self.kind == 1:
            t = np.arange(n) * 213e-6
            if self.ec:   # MOCK_DEAD=U: output U silent; alone, the three nodes float (~1 V, whatever the duty)
                silent = os.environ.get("MOCK_DEAD", "") == "U" and getattr(self, "ec_only", None) == 0
                adc = np.full((n, 3), ((1.0 if silent else self.ec * self.vs) + 33) / 21 / 3.3 * 4095)
            elif self.db:
                ucmd = np.array([6 + self.db, 6 - self.db / 2, 6 - self.db / 2]); i = np.array([self.db * 5, -self.db * 2.5, -self.db * 2.5])
                adc = np.tile((ucmd - 0.24 * np.sign(i) * (abs(i) > 0.3) + 33) / 21 / 3.3 * 4095, (n, 1))
            else:
                th = PP * 150 * t; amp = 3.1e-3 * PP * 150
                adc = np.c_[(amp * np.cos(th) + 1.57 + 33) / 21 / 3.3 * 4095, (amp * np.cos(th - 2.094) + 1.57 + 33) / 21 / 3.3 * 4095, np.full(n, 1950)]
                pos = 150 * t / (2 * np.pi) * 4096
                en = getattr(self, "en_log", 0)   # latched when the log ran; kvrun: EW while turning (motor on), EV: motor off
                return "EL_BEGIN\nh\n" + "\n".join(f"{int(a * 1e6)},{int(p)},{int(x)},{int(y)},{int(z)},{en}" for a, p, (x, y, z) in zip(t, pos, adc)) + "\nEL_END\n"
            rows = [f"{int(a * 1e6)},0,{int(x)},{int(y)},{int(z)},{1 if self.db else 0}" for a, (x, y, z) in zip(t, adc)]
        elif self.kind == 3:   # EJ: torque step then coast, J 1.5e-4, Tc 0.019 N.m
            amps, vmax = self.ej; kt, J, tc, dt = 1.5 * PP * PSI, 1.5e-4, 0.019, 250e-6; w, x, rows, en = 0.0, 0.0, [], 1
            for k in range(n):
                if abs(w) >= vmax: en = 0
                tq = (kt * amps if en else 0) - tc * np.sign(w if w else amps); w2 = w + tq / J * dt
                if not en and np.sign(w2) != np.sign(w): w2 = 0.0
                w = w2; x += w * dt
                rows.append(f"{int(k * dt * 1e6)},{int(-x / 2 / np.pi * 4096)},{int(amps * 1000 * en)},0,0,{en}")
                if not en and w == 0: break
        else:
            sp = [x for x in self.speeds if x != 0] or [0.0]; hold = 8.0 if len(sp) == 1 else 5.0
            dtl = 10e-3 if len(sp) == 1 else 25e-3; t = np.arange(n) * dtl
            idx = np.minimum((t // hold).astype(int), len(sp) - 1); w = np.array(sp)[idx]
            uq = PSI * PP * w + R * IFR * np.sign(w)
            if self.lack == "foc" and "foc" not in self.lacked and len(sp) == 1:
                self.lacked.add("foc"); w = w * 0.3; uq = np.full(n, self.foc) * np.sign(w)   # saturated, too slow
            pos = np.cumsum(w * dtl); iq = IFR * np.sign(w) + 0.1 * np.sin(14 * pos)   # cogging 14 / turn
            rows = [f"{int(a * 1e6)},{int(-p / 2 / np.pi * 4096)},{int(i * 1000)},{int(u * 1000)},0,1" for a, p, i, u in zip(t, pos, iq, uq)]
        return "EL_BEGIN\nh\n" + "\n".join(rows) + "\nEL_END\n"

    def read(self, n=4096):
        r, self.buf = self.buf[:n], self.buf[n:]; return r.encode()

    def reset_input_buffer(self): self.buf = ""
    def close(self): pass
