#!/usr/bin/env python3
"""
Record a time trace of one velocity run: THE MOTOR MOVES. Every dbg read is logged (time, hall state, hall_count,
iq, id, velocity estimate, ...) so tools/plot_trace.py can draw speed and current against time.
With a firmware that has the hall edge log, every edge is also saved with its exact board time (<out>_edges.csv):
plot_trace.py then computes the speed from those times instead of the PC polling (~370 reads/s).

Same settings as lowspeed_campaign.py: SmoothingSensor (ST0), foc_current, velocity PI P 0.4 I 1 Tf 0.01,
dead-time compensation D<v> (DM0, threshold 0.2 A). Run it once per firmware / compensation:

  python tools/trace_run.py --env dt_f103 --dt 0 --label dev --out data/2026-11-20/trace_dev.csv
"""
import argparse
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from board_mem import BoardMemory, RttPort, DBG_FIELDS, OBS_FIELDS  # noqa: E402


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--env", default="combo_f103")
    p.add_argument("--elf", help="firmware ELF (default .pio/build/<env>/firmware.elf)")
    p.add_argument("--imax", type=float, default=2.0, help="current limit MLC [A], at most 2")
    p.add_argument("--dt", default="0", help="dead-time compensation [V]")
    p.add_argument("--dt-th", default="0.2", help="compensation threshold DT [A] (< 0: physical shape with knee -DT, "
                   "library with test_native/benchfw/patches/dt-physical-shape.patch only)")
    p.add_argument("--speed", type=float, default=2.0)
    p.add_argument("--vel-min", type=float, default=-20.0, help="abort below this velocity [rad/s] (default -20)")
    p.add_argument("--vel-max", type=float, default=20.0, help="abort above this velocity [rad/s] (default 20)")
    p.add_argument("--duration", type=float, default=12.0)
    p.add_argument("--pi", default="0.4/1/0.01", help="velocity PI P/I/Tf")
    p.add_argument("--sensor", default="ST0", help="sensor commands separated by ; (e.g. \"ST1;SV5;SG0,0.5,0.3\")")
    p.add_argument("--after", default="", help="commands sent right after ME1, separated by ; (e.g. \"XJ0.5\": d axis "
                   "current target, which the firmware clears while disabled)")
    p.add_argument("--label", default="")
    p.add_argument("--out", required=True)
    a = p.parse_args()
    kp, ki, tf = a.pi.split("/")
    if not 0 < a.imax <= 2:
        p.error("--imax must be in (0, 2]")
    rows, edges, obs = [], [], []
    with BoardMemory(a.elf or os.path.join(".pio", "build", a.env, "firmware.elf")) as mem:
        port = RttPort(mem, timeout=0.1)

        def cmd(c, t=0.3):
            port.write((c + "\n").encode())
            end, out = time.time() + t, ""
            while time.time() < end:
                out += port.read(4096).decode(errors="replace")
                time.sleep(0.02)
            return out.strip().replace("\n", " | ")

        time.sleep(0.2)
        port.reset_input_buffer()
        # XV0: the observer voltage correction stays on in the firmware until told otherwise (docs/test-log.md 2026-12-28, night, 9)
        for c in ["ME0", "VO", "XF0", f"MLC{a.imax:g}", "XH1", "MT2", "MC1", "M0", "XV0", *a.sensor.split(";"), "DM0", f"D{a.dt}", f"DT{a.dt_th}",
                  f"MVP{kp}", f"MVI{ki}", f"MVF{tf}", f"M{a.speed}"]:
            cmd(c)
        has_edges = mem.hall_edge_capacity > 0
        has_obs = mem.obs_log_capacity > 0
        if has_edges:
            mem.read_hall_edges()          # start point: only the edges of this run
        if has_obs:
            mem.read_obs_edges()
        aborted = None
        try:
            cmd("ME1", 0.0)
            for c in [c for c in a.after.split(";") if c]:
                cmd(c, 0.05)
            t0 = time.time()
            k, last_ping, over_i = 0, t0, 0
            while time.time() - t0 < a.duration:
                k += 1
                if time.time() - last_ping > 0.5:   # heartbeat (XH1): the board disables the motor if we stop
                    port.write(b"P\n")
                    last_ping = time.time()
                if has_edges and k % 10 == 0:
                    now = time.time() - t0
                    edges += [(t_us, c, now) for t_us, c in mem.read_hall_edges()]
                if has_obs and k % 10 == 5:
                    obs += mem.read_obs_edges()
                d = mem.read_dbg()
                # phase currents only once enabled: with all MOSFETs off the R_ds_on sense reads nothing meaningful
                # (the virtual bench reads the amplifier rail, ~-10 A, before the first loop after ME1)
                d["t"] = time.time() - t0
                rows.append(d)                     # kept (also the aborting read): the file shows the lead-up
                # phase current check on two reads in a row: on the board the first read after ME1 can still hold
                # ia, ib ~ -8 A from before the first loop (iq, id ~0), seen 2 of 14 runs on 6427 (simplefoc-work#7)
                over_i = over_i + 1 if d["enabled"] and max(abs(d["ia"]), abs(d["ib"])) > 3.5 else 0
                if not a.vel_min <= d["velocity"] <= a.vel_max or d["fault"] or over_i >= 2:
                    raise RuntimeError(f"abort: {d}")
        except RuntimeError as e:
            aborted = e
        finally:
            if has_edges:
                now = time.time() - t0
                edges += [(t_us, c, now) for t_us, c in mem.read_hall_edges()]
            if has_obs:
                obs += mem.read_obs_edges()
            cmd("ME0", 0.4)
            for c in ["M0", "D0", "MVP0.4", "MVI1", "MVF0.01", "XH0", "ST0"]:
                cmd(c)
            print("X ->", cmd("X", 0.8))
    keys = ["t"] + [k for k in DBG_FIELDS if k != "magic" and not k.startswith("seq_")]
    os.makedirs(os.path.dirname(a.out) or ".", exist_ok=True)
    with open(a.out, "w") as f:
        f.write(f"# env {a.env} dt {a.dt} speed {a.speed} PI {a.pi} label {a.label} after {a.after}\n")
        f.write(",".join(keys) + "\n")
        for d in rows:
            f.write(",".join(str(d[k]) for k in keys) + "\n")
    if edges:
        ep = os.path.splitext(a.out)[0] + "_edges.csv"
        with open(ep, "w") as f:
            f.write("t_us,count,pc_t\n")   # pc_t: PC time [s since ME1] when the edge was read (for alignment)
            for e in edges:
                f.write(f"{e[0]},{e[1]},{e[2]:.4f}\n")
        print(f"{len(edges)} hall edges -> {ep}")
    if obs:
        op = os.path.splitext(a.out)[0] + "_obs.csv"
        with open(op, "w") as f:
            f.write(",".join(OBS_FIELDS) + "\n")   # SV5 edge updates (board_mem.read_obs_edges)
            for e in obs:
                f.write(",".join(str(e[k]) for k in OBS_FIELDS) + "\n")
        print(f"{len(obs)} observer edge updates -> {op}")
    print(f"{len(rows)} samples in {a.duration:.0f} s ({len(rows) / a.duration:.0f} /s) -> {a.out}")
    if aborted:
        print(aborted)
        sys.exit(1)


if __name__ == "__main__":
    main()
