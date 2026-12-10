"""Measure screen-saver FPS over serial: python tools/saverfps.py COM11 [styles]
Starts each style with the firmware's debug keys (1..9) and prints the
firmware's 'saver: ... fps' lines. Assumes the board was just reset (115200)."""
import sys, time
sys.path.insert(0, "tools")
import devscreen

port = sys.argv[1] if len(sys.argv) > 1 else "COM11"
styles = sys.argv[2] if len(sys.argv) > 2 else "1234"
s = devscreen.open_port(port)
s.timeout = 0.3
for k in styles:
    s.write(k.encode())
    t = time.time(); out = b""
    while time.time() - t < 4.6:
        out += s.read(4096)
    for line in out.decode(errors="replace").splitlines():
        if "fps" in line:
            print(line)
s.write(b"h")
