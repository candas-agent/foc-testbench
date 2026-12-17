"""
Read the test bench variables from the board memory with pyOCD, through the ST-Link, without stopping the program
(only one tool can use the ST-Link at a time).

The symbol addresses come from the firmware ELF (.pio/build/esc1/firmware.elf). The struct layouts below mirror
lib/testbench/src/bench.h: update both together (DBG_MAGIC is checked).

Simulator: with BENCH_SIM=127.0.0.1:<port> the same classes talk to the native firmware of
test_native/benchfw (`./simfw serve=<port>`) instead of the board: no probe, no ELF (the tools still build the ELF
path but do not open it). Only BoardMemory / RttPort: tools that use pyOCD directly (registers) do not work.
"""
import os
import socket
import struct
import time

try:
    from elftools.elf.elffile import ELFFile  # installed with pyocd
except ImportError:  # simulator only
    ELFFile = None

SIM = os.environ.get("BENCH_SIM")


class SimLink:
    """Text protocol of test_native/benchfw/simfw.cpp (serve mode): one request line, one reply line."""

    def __init__(self, addr):
        host, port = addr.rsplit(":", 1)
        self.sock = socket.create_connection((host, int(port)), timeout=5)
        self.f = self.sock.makefile("rwb")

    def request(self, line):
        self.f.write((line + "\n").encode())
        self.f.flush()
        reply = self.f.readline().decode().strip()
        if reply == "error":
            raise RuntimeError(f"simulator: {line!r} refused")
        return reply

    def close(self):
        self.sock.close()


DBG_MAGIC = 0xF0CDB007
# seq_head / seq_tail (v7): the firmware writes seq_tail (last field) when its update starts and seq_head (second field)
# when it ends; the probe reads from the low address up: seq_head != seq_tail means the read overlapped an update
# (torn: currents and angle possibly from different loops)
DBG_FIELDS = ["magic", "seq_head", "ia", "ib", "ic", "comp_a", "comp_b", "comp_c", "iq", "id", "uq", "ud",
              "electrical_angle", "velocity", "loop_us", "obs_angle", "angle_err", "fault", "enabled", "vbus", "hall", "sensor_angle", "hall_count", "seq_tail"]
DBG_FORMAT = "<II15fIIfIfiI"
# previous layout (firmware flashed before v7), still read: no seq_head / seq_tail (never reported torn)
DBG_MAGIC_V6 = 0xF0CDB006
DBG_FIELDS_V6 = [f for f in DBG_FIELDS if not f.startswith("seq_")]
DBG_FORMAT_V6 = "<I15fIIfIfi"
# SV5 observer edge log (ObsEdge in lib/testbench/src/hall_table.h, obs_log in bench.cpp): optional, no magic
OBS_FIELDS = ["t_us", "edge_us", "T", "meas", "pred", "int_t", "d", "w", "u", "state"]
OBS_FORMAT = "<II7fi"
OBS_SIZE = struct.calcsize(OBS_FORMAT)
SAMPLE_FIELDS = ["t_us", "ia", "comp_a", "angle_err", "iq", "en"]
SAMPLE_FORMAT = "<I5f"


def elf_symbols(elf_path, names, optional=()):
    """Addresses and sizes of the given symbols (name -> (address, size)). Optional symbols may be missing."""
    found = {}
    with open(elf_path, "rb") as f:
        elf = ELFFile(f)
        symtab = elf.get_section_by_name(".symtab")
        if symtab is None:
            raise RuntimeError("no symbol table in the ELF")
        for sym in symtab.iter_symbols():
            if (sym.name in names or sym.name in optional) and sym["st_info"]["type"] == "STT_OBJECT":
                found[sym.name] = (sym["st_value"], sym["st_size"])
    missing = set(names) - set(found)
    if missing:
        raise RuntimeError(f"symbols not found in the ELF: {sorted(missing)}")
    return found


class BoardMemory:
    """Usage:
        with BoardMemory(".pio/build/esc1/firmware.elf") as mem:
            print(mem.read_dbg())
    """

    # SWD clock: BENCH_SWD_HZ (e.g. 1000000) when the motor currents disturb the link (simplefoc-work#47)
    def __init__(self, elf_path, probe_id=None, frequency=int(os.environ.get("BENCH_SWD_HZ", 4_000_000))):
        self.link = None
        if SIM:
            # simulator: symbols by name, fake addresses 1 MB apart (decoded back in _read)
            self.link = SimLink(SIM)
            f = self.link.request("S").split()
            self._sim_names = f[0::2]
            self.sym = {n: ((k + 1) << 20, int(sz)) for k, (n, sz) in enumerate(zip(f[0::2], f[1::2]))}
            self.sym["_SEGGER_RTT"] = (0, 0)  # RTT through the simulator link
        else:
            # _SEGGER_RTT: RTT control block, only in the firmware built with BENCH_USE_RTT (GD32 board)
            self.sym = elf_symbols(elf_path, ["dbg", "rec_buf", "rec_n", "rec_running"], optional=["_SEGGER_RTT", "dbg_snap", "dbg_snap_req", "hall_edges", "hall_edge_n", "obs_log", "obs_log_n", "vbus_rt",
                                                "cal_buf", "cal_n", "cal_seq", "cal_t_us", "cal_info", "cal_vref", "cal_vref_info"])
        expected = struct.calcsize(DBG_FORMAT)
        self.dbg_v6 = self.sym["dbg"][1] == struct.calcsize(DBG_FORMAT_V6)
        if self.dbg_v6: expected = struct.calcsize(DBG_FORMAT_V6)
        if self.sym["dbg"][1] != expected:
            raise RuntimeError(f"dbg size in the ELF is {self.sym['dbg'][1]} bytes, expected {expected}: "
                               "update DBG_FORMAT/DBG_FIELDS in board_mem.py")
        # recorder size from the ELF (RECORD_SAMPLES depends on the board)
        self.rec_capacity = self.sym["rec_buf"][1] // struct.calcsize(SAMPLE_FORMAT)
        # hall edge log (firmware with hall sensors): ring buffer size from the ELF
        self.hall_edge_capacity = self.sym["hall_edges"][1] // 8 if "hall_edges" in self.sym else 0
        self.hall_edge_next = None   # index of the next edge to read (None: start from the current one)
        self.obs_log_capacity = self.sym["obs_log"][1] // OBS_SIZE if "obs_log" in self.sym else 0
        self.obs_log_next = None
        self.probe_id = probe_id or os.environ.get("BENCH_PROBE")  # ST-Link serial, needed with several probes
        self.frequency = frequency
        self.session = None
        self.target = None

    def __enter__(self):
        if self.link:
            magic = self.read_dbg()["magic"]
            if magic != (DBG_MAGIC_V6 if self.dbg_v6 else DBG_MAGIC):
                raise RuntimeError(f"dbg.magic is {magic:#x}, expected {DBG_MAGIC:#x}: simulator and tools out of sync")
            return self
        from pyocd.core.helpers import ConnectHelper
        # attach: connect without halting or resetting the running program
        # cortex_m: generic target, enough to read/write memory (no CMSIS pack needed)
        self.session = ConnectHelper.session_with_chosen_probe(
            unique_id=self.probe_id, connect_mode="attach", target_override="cortex_m",
            frequency=self.frequency, options={"resume_on_disconnect": True})
        if self.session is None:
            raise RuntimeError("no debug probe found (ST-Link busy? close other debug tools)")
        self.session.open()
        self.target = self.session.board.target
        magic = self.read_dbg()["magic"]
        if magic != (DBG_MAGIC_V6 if self.dbg_v6 else DBG_MAGIC):
            raise RuntimeError(f"dbg.magic is {magic:#x}, expected {DBG_MAGIC:#x}: firmware and tools out of sync, "
                               "or the program is not running")
        return self

    def __exit__(self, *exc):
        if self.link:
            self.link.close()
        if self.session is not None:
            self.session.close()

    def _read(self, addr, size):
        if self.link:
            name = self._sim_names[(addr >> 20) - 1]
            return bytes.fromhex(self.link.request(f"M {name} {addr & 0xFFFFF} {size}"))
        return bytes(self.target.read_memory_block8(addr, size))

    def _write(self, addr, data):
        if self.link:
            name = self._sim_names[(addr >> 20) - 1]
            if self.link.request(f"P {name} {addr & 0xFFFFF} {bytes(data).hex()}") != "ok":
                raise RuntimeError(f"simulator write to {name} refused")
            return
        self.target.write_memory_block8(addr, list(data))

    @property
    def has_snapshot(self):
        return "dbg_snap" in self.sym and "dbg_snap_req" in self.sym

    def read_dbg_snapshot(self, timeout=0.1):
        """one consistent dbg copy (all fields from the same loop): request it (dbg_snap_req = 1), wait for the
        firmware to clear the request (it copies dbg at the end of its next loop), read dbg_snap. -> dict, d["torn"]
        False; None if the firmware did not answer within timeout (stopped, or no snapshot support)"""
        a_req, _ = self.sym["dbg_snap_req"]
        self._write(a_req, struct.pack("<I", 1))
        end = time.time() + timeout
        while struct.unpack("<I", self._read(a_req, 4))[0]:
            if time.time() > end: return None
        addr, size = self.sym["dbg_snap"]
        d = dict(zip(DBG_FIELDS, struct.unpack(DBG_FORMAT, self._read(addr, size))))
        d["torn"] = d["seq_head"] != d["seq_tail"]
        return d

    def read_dbg(self, consistent=False, tries=5):
        """dbg variables; consistent: read again (up to tries) while the read is torn (seq_head != seq_tail);
        d["torn"] says whether the returned read is torn (always False on a v6 firmware, which cannot tell)"""
        addr, size = self.sym["dbg"]
        for _ in range(tries if consistent else 1):
            if self.dbg_v6:
                d = dict(zip(DBG_FIELDS_V6, struct.unpack(DBG_FORMAT_V6, self._read(addr, size))))
                d["torn"] = False
                return d
            d = dict(zip(DBG_FIELDS, struct.unpack(DBG_FORMAT, self._read(addr, size))))
            d["torn"] = d["seq_head"] != d["seq_tail"]
            if not d["torn"]: break
        return d

    def read_u32(self, name):
        addr, _ = self.sym[name]
        return struct.unpack("<i", self._read(addr, 4))[0]

    def read_vbus_rt(self):
        """run time bus voltage of the firmware [V] (vbus_rt in bench.cpp, BENCH_VBUS_RUNTIME_PIN boards, read every
        20 ms with the board's calibration), None where the ELF has no such variable"""
        if "vbus_rt" not in self.sym: return None
        return struct.unpack("<f", self._read(self.sym["vbus_rt"][0], 4))[0]

    def read_hall_edges(self, from_start=False):
        """New hall edges since the last call, as a list of (t_us, count): t_us = board micros() in the interrupt
        (wraps after 71 min), count = hall sectors since boot (+1 / -1 per edge gives the direction).
        The first call only sets the starting point (returns []) unless from_start. Raises if the ring buffer
        overflowed between two calls (edges lost: read more often)."""
        if not self.hall_edge_capacity:
            raise RuntimeError("no hall_edges in the ELF (firmware without hall sensors or too old)")
        rows, self.hall_edge_next = self._read_ring("hall_edges", "hall_edge_n", self.hall_edge_capacity, 8,
                                                    self.hall_edge_next, from_start)
        return [struct.unpack_from("<Ii", r) for r in rows]

    def read_obs_edges(self, from_start=False):
        """New SV5 observer edge updates since the last call (ObsEdge, lib/testbench/src/hall_table.h), as dicts
        with OBS_FIELDS; same ring buffer scheme as read_hall_edges. Empty while SV5 is off."""
        if not self.obs_log_capacity:
            raise RuntimeError("no obs_log in the ELF (firmware without the hall table or too old)")
        rows, self.obs_log_next = self._read_ring("obs_log", "obs_log_n", self.obs_log_capacity, OBS_SIZE,
                                                  self.obs_log_next, from_start)
        return [dict(zip(OBS_FIELDS, struct.unpack(OBS_FORMAT, r))) for r in rows]

    def _read_ring(self, name, n_name, cap, size, start, from_start):
        """Entries written since index start (None: set the starting point, nothing returned unless from_start).
        Returns (list of raw entries, next index). Raises if the ring overflowed (entries lost: read more often)."""
        n = struct.unpack("<I", self._read(self.sym[n_name][0], 4))[0]
        if start is None:
            start = max(0, n - cap) if from_start else n
        if n - start > cap:
            raise RuntimeError(f"{name} buffer overflow: {n - start - cap} entries lost")
        if n == start:
            return [], n
        addr = self.sym[name][0]
        a, b = start % cap, n % cap
        if a < b:
            raw = self._read(addr + size * a, size * (b - a))
        else:  # wraps around the end of the buffer
            raw = self._read(addr + size * a, size * (cap - a)) + (self._read(addr, size * b) if b else b"")
        # the newest entry may be written while we read: the firmware publishes the count after the entry,
        # so entries below the n we read are complete
        return [raw[size * k:size * (k + 1)] for k in range(n - start)], n

    def has_calib(self):
        return "cal_buf" in self.sym

    def read_calib(self):
        """Raw readings of the last current sense offset calibration (firmware built with BENCH_CALIB_SAMPLES, #84):
        dict seq (complete calibrations since boot), n, source (0 start-up, 1 XZ), lsb [V], gain_a, gain_b,
        t_us (micros() at the first / last reading), a, b (ADC counts)."""
        if not self.has_calib():
            raise RuntimeError("no cal_buf in the ELF (build without BENCH_CALIB_SAMPLES)")
        n = self.read_u32("cal_n")
        seq = self.read_u32("cal_seq")
        lsb, ga, gb, src = struct.unpack("<4f", self._read(self.sym["cal_info"][0], 16))
        t = struct.unpack("<2I", self._read(self.sym["cal_t_us"][0], 8))
        raw = struct.unpack(f"<{2 * n}h", self._read(self.sym["cal_buf"][0], 4 * n)) if n else ()
        out = {"seq": seq, "n": n, "source": int(src), "lsb": lsb, "gain_a": ga, "gain_b": gb, "t_us": t,
               "a": list(raw[0::2]), "b": list(raw[1::2])}
        if "cal_vref" in self.sym:  # ESC1 build with BENCH_CALIB_VREF: VREFINT counts per reading
            out["vref"] = list(struct.unpack(f"<{n}h", self._read(self.sym["cal_vref"][0], 2 * n))) if n else []
            out["vref_cal"], out["vref_cal_mv"] = struct.unpack("<2H", self._read(self.sym["cal_vref_info"][0], 4))
        return out

    def recording_done(self):
        return self.read_u32("rec_running") == 0 and self.read_u32("rec_n") > 0

    def read_recording(self):
        """Samples of the last recording as a list of dicts."""
        n = self.read_u32("rec_n")
        addr, _ = self.sym["rec_buf"]
        size = struct.calcsize(SAMPLE_FORMAT)
        raw = self._read(addr, n * size)
        return [dict(zip(SAMPLE_FIELDS, struct.unpack_from(SAMPLE_FORMAT, raw, k * size))) for k in range(n)]


class RttPort:
    """SEGGER RTT channel 0 through the debug probe, with the subset of the pyserial API used by the tools
    (write, readline, read, reset_input_buffer, close). Shares the pyOCD session of a BoardMemory.

        with BoardMemory(elf) as mem:
            port = RttPort(mem)
            port.write(b"X\\n")
            print(port.readline())
    """

    def __init__(self, mem, channel=0, timeout=0.1):
        self.link = mem.link
        self.timeout = timeout
        self._buf = b""
        if self.link:  # simulator
            return
        from pyocd.debug.rtt import RTTControlBlock
        if "_SEGGER_RTT" not in mem.sym:
            raise RuntimeError("no _SEGGER_RTT in the ELF: this firmware does not use RTT (use the serial port)")
        # control block exactly at the symbol address (no RAM search, the generic cortex_m target has no memory map)
        self.cb = RTTControlBlock.from_target(mem.target, address=mem.sym["_SEGGER_RTT"][0])
        self.cb.start()
        self.up = self.cb.up_channels[channel]
        self.down = self.cb.down_channels[channel]
        self.timeout = timeout
        self._buf = b""

    def _poll(self):
        data = bytes.fromhex(self.link.request("O")) if self.link else self.up.read()
        if data:
            self._buf += data

    @property
    def in_waiting(self):
        self._poll()
        return len(self._buf)

    def write(self, data):
        if self.link:
            self.link.request("W " + bytes(data).hex())
            return len(data)
        # the down buffer is small: write in pieces until everything is accepted
        sent, t0 = 0, time.time()
        while sent < len(data):
            n = self.down.write(data[sent:])
            sent += n
            if n == 0:
                if time.time() - t0 > 1.0:
                    raise TimeoutError("RTT down buffer full (firmware not reading commands?)")
                time.sleep(0.002)
        return sent

    def readline(self):
        """One line including the newline, or b"" if none is complete within the timeout."""
        t0 = time.time()
        while True:
            self._poll()
            k = self._buf.find(b"\n")
            if k >= 0:
                line, self._buf = self._buf[:k + 1], self._buf[k + 1:]
                return line
            if time.time() - t0 > self.timeout:
                return b""
            time.sleep(0.002)

    def read(self, size=1):
        self._poll()
        data, self._buf = self._buf[:size], self._buf[size:]
        return data

    def reset_input_buffer(self):
        self._poll()
        self._buf = b""

    def close(self):
        pass
