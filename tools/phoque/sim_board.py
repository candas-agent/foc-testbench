"""The Phoque2 bench firmware running on the PC against the motor + power stage model, for `session.py --sim` (#124).

The firmware is the real one (src/main.cpp, lib/testbench with board_phoque2.cpp and its E commands), built for the PC
by test_native/benchfw/build.sh phoque2 (DRV8323 and SPI stubbed, SC60228 angle from the model). Its `serve` mode
runs the model in real time and takes the serial bytes over TCP (W <hex> in, O out). A flash restarts the program
of that env: the board reboots as after a DFU flash (offset calibration, voltages back to their defaults).

  env -> binary (test_native/benchfw, built with the env's flags in EXTRA_DEFS, see SIM_BUILDS)
Model values: board profile BOARD_PHOQUE2 of simfw.cpp (motor 2, power stage fitted on 23/12 at 12 V); the bus
voltage is `--sim-vbus` (lab supply, as set by hand on the bench).
"""
import os, socket, subprocess, time

HERE = os.path.dirname(os.path.abspath(__file__))
BENCHFW = os.path.normpath(os.path.join(HERE, "..", "..", "test_native", "benchfw"))
# env -> (binary, EXTRA_DEFS to build it: OBJTAG=<tag> EXTRA_DEFS="..." ./build.sh <Arduino-FOC> <drivers> phoque2)
SIM_BUILDS = {
    "phoque2_enc": ("simfw_phoque2", ""),
    "phoque2_enc_fast": ("simfw_phoque2_fast", "-DVELOCITY_LIMIT=30.0f -DOVERSPEED_RAD_S=40.0f"),
}


class SimSerial:
    """serial.Serial look-alike (write, read, reset_input_buffer, close) on a simfw `serve` process"""

    def __init__(self, env, vbus=12.0, port=None, extra=()):
        port = port or int(os.environ.get("SIM_PORT", 5571))
        if env not in SIM_BUILDS: raise RuntimeError(f"no PC build of {env} (sim_board.SIM_BUILDS)")
        exe = os.path.join(BENCHFW, SIM_BUILDS[env][0])
        if not os.path.isfile(exe): raise RuntimeError(f"missing {exe}: build it (sim_board.py SIM_BUILDS)")
        self.fw, self.port = env, f"sim:{env}"
        extra = ("tx_us=4", *extra, *os.environ.get("SIM_EXTRA", "").split())   # tx_us: USB print time (ED ~0.1 s on the board, 23/12)   # SIM_EXTRA="coss=2e-9 tsw=-1e-7": plant values
        self.proc = subprocess.Popen([exe, f"serve={port}", f"vbus={vbus}", "stamp=0", *extra],
                                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        end = time.time() + 10
        while True:
            try: self.sock = socket.create_connection(("127.0.0.1", port), timeout=5); break
            except OSError:
                if time.time() > end: self.proc.kill(); raise
                time.sleep(0.1)
        self.f = self.sock.makefile("rw", newline="\n")
        self.buf = b""
        # the firmware starts (setup: offsets, encoder, DRV8323 stub) before the port answers, as after a reset
        t0 = time.time()
        while time.time() - t0 < 15 and b"Ready" not in self.buf: self.buf += self._out(); time.sleep(0.05)

    def _req(self, line):
        self.f.write(line + "\n"); self.f.flush(); return self.f.readline().strip()

    def _out(self):
        return bytes.fromhex(self._req("O"))

    def write(self, b):
        self._req("W " + bytes(b).hex()); return len(b)

    def read(self, n=4096):
        self.buf += self._out()
        r, self.buf = self.buf[:n], self.buf[n:]
        if not r: time.sleep(0.02)   # as the serial timeout
        return r

    def reset_input_buffer(self):
        self._out(); self.buf = b""

    def sim_time(self):
        return float(self._req("T"))

    def close(self):
        try: self.sock.close()
        except OSError: pass
        self.proc.kill(); self.proc.wait()
