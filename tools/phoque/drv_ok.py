"""Phoque2, motor disabled: E status; exit 1 if the DRV8323 saw an undervoltage since the start (12 V cut: restart the board)."""
import sys, time, serial
s = serial.Serial("COM7", 115200, timeout=0.2); s.reset_input_buffer(); s.write(b"E\n"); time.sleep(1); t = s.read(8192).decode(errors="replace"); s.close()
print(t); sys.exit(0 if "uvlo 0" in t and "fault 0" in t and "errors 0" in t else 1)
