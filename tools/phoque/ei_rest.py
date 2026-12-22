"""Phoque2 (#124): rest currents. Sends only EI1000 (mean phase currents, read only), three times."""
import sys, time, serial
s = serial.Serial("COM7", 115200, timeout=0.2)
s.reset_input_buffer()
with open(sys.argv[1], "a", encoding="utf-8") as f:
    for _ in range(3):
        s.write(b"EI1000\n")
        end = time.time() + 2.5
        while time.time() < end:
            l = s.readline().decode(errors="replace").strip()
            if l:
                l = time.strftime("%H:%M:%S ") + l
                print(l); f.write(l + "\n")
            if " I " in l:
                break
s.close()
