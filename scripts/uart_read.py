import sys, time, serial
sys.stdout.reconfigure(encoding="utf-8", errors="replace")
port = sys.argv[1] if len(sys.argv) > 1 else "COM14"
secs = int(sys.argv[2]) if len(sys.argv) > 2 else 12
s = serial.Serial(port, 115200, timeout=0.2)
s.dtr = False
s.rts = True
time.sleep(0.1)
s.rts = False
time.sleep(0.05)
t_end = time.time() + secs
buf = b""
while time.time() < t_end:
    d = s.read(4096)
    if d:
        buf += d
        try: sys.stdout.write(d.decode("utf-8", errors="replace"))
        except Exception: pass
        sys.stdout.flush()
s.close()
print(f"\n--- captured {len(buf)} bytes ---")
