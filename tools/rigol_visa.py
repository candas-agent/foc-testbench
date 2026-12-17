"""Rigol DS1104Z over VXI-11 (LXI, TCPIP::<ip>::INSTR, pyvisa-py): same interface as bemf_capture.Scope
(write / query / query_block / close), safer for unattended runs (Candas1/simplefoc-work#90, 2026-12-17).

Why not the raw socket (port 5555): a command the scope cannot do (e.g. :ACQ:MDEP 12000 with 4 channels on, valid
depths are then 3k / 30k / 300k / 3M / 6M) makes its SCPI interpreter stop answering. On port 5555 that stays stuck
until a power cycle; over VXI-11 a new connection answers again at once (checked 17/12 with both).
Rules here: every setting is checked with :SYST:ERR? (set()), :ACQ:MDEP only to a value valid for the channels on,
and on a timeout the connection is closed and opened again (reconnect()) before the error is raised.
"""
import time

import pyvisa

MDEP_OK = {1: (12000, 120000, 1200000, 12000000, 24000000),
           2: (6000, 60000, 600000, 6000000, 12000000),
           4: (3000, 30000, 300000, 3000000, 6000000)}


class RigolVisa:
    def __init__(self, ip, timeout=5.0):
        self.ip = ip
        self.timeout_ms = int(timeout * 1000)
        self.rm = pyvisa.ResourceManager("@py")
        self._open()

    def _open(self):
        self.i = self.rm.open_resource("TCPIP::%s::INSTR" % self.ip, open_timeout=self.timeout_ms)
        self.i.timeout = self.timeout_ms
        self.i.read_termination = "\n"
        self.i.write_termination = "\n"

    def reconnect(self):
        try:
            self.i.close()
        except Exception:
            pass
        time.sleep(0.5)
        self._open()
        return self.i.query("*IDN?").strip()

    def _guard(self, fn, *args):
        try:
            return fn(*args)
        except pyvisa.errors.VisaIOError:
            idn = self.reconnect()
            raise TimeoutError("scope did not answer %r (reconnected: %s)" % (args[:1], idn))

    def write(self, cmd):
        self._guard(self.i.write, cmd)

    def query(self, cmd):
        return self._guard(self.i.query, cmd).strip()

    def query_block(self, cmd):
        return bytes(self._guard(lambda c: self.i.query_binary_values(c, datatype="B", container=bytes), cmd))

    def set(self, cmd):
        """Write a setting and check the scope took it."""
        if cmd.upper().startswith(":ACQ:MDEP") and "AUTO" not in cmd.upper():
            n = sum(self.query(":CHAN%d:DISP?" % c) == "1" for c in (1, 2, 3, 4))
            ok = MDEP_OK[1 if n == 1 else 2 if n == 2 else 4]
            if int(float(cmd.split()[1])) not in ok:
                raise ValueError("%s invalid with %d channel(s) on, valid: %s" % (cmd, n, ok))
        self.write(cmd)
        err = self.query(":SYST:ERR?")
        if not err.startswith("0,"):
            raise RuntimeError("%s -> %s" % (cmd, err))

    def close(self):
        self.i.close()
