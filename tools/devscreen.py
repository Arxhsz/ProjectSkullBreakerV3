"""Talk to the running firmware over serial: screenshots, key presses, splash capture.

  python tools/devscreen.py COM11 shot out.png          # what the panel shows
  python tools/devscreen.py COM11 keys nne out.png      # press keys, then screenshot
  python tools/devscreen.py COM11 anim out.gif          # splash loop + boot screen

Keys: n=next p=prev e=select b=back. Uses the firmware's serial debug
commands (see src/main.cpp). Opens the port without toggling DTR/RTS, so
the board is not reset and the BOOT button line is left alone.
"""

import sys
import time

import serial
from PIL import Image


def open_port(port):
    s = serial.Serial()
    s.port = port
    s.baudrate = 115200
    s.timeout = 5
    s.dtr = False
    s.rts = False
    s.open()
    s.write(b"B")  # firmware switches to 921600
    s.flush()
    time.sleep(0.2)
    s.baudrate = 921600
    time.sleep(0.1)
    s.reset_input_buffer()
    return s


def read_image(s):
    while True:
        line = s.readline()
        if not line:
            raise TimeoutError("no image header")
        line = line.strip()
        if line == b"DONE":
            return None
        if line.startswith(b"IMG "):
            break
    x, y, w, h = map(int, line.split()[1:])
    total, got = w * h, 0
    px = bytearray()
    while got < total:
        t = s.read(3)
        if len(t) < 3:
            raise TimeoutError(f"short image: {got}/{total}")
        n, c = t[0], t[1] | (t[2] << 8)
        r, g, b = ((c >> 11) & 31) * 255 // 31, ((c >> 5) & 63) * 255 // 63, (c & 31) * 255 // 31
        px += bytes((r, g, b)) * n
        got += n
    return Image.frombytes("RGB", (w, h), bytes(px))


def main():
    port, cmd = sys.argv[1], sys.argv[2]
    s = open_port(port)
    if cmd == "shot":
        s.write(b"s")
        read_image(s).save(sys.argv[3])
    elif cmd == "keys":
        for k in sys.argv[3]:
            s.write(k.encode())
            time.sleep(0.25)
        s.write(b"s")
        read_image(s).save(sys.argv[4])
    elif cmd == "anim":
        s.write(b"a")
        frames = []
        while True:
            im = read_image(s)
            if im is None:
                break
            frames.append(im)
        boot = frames.pop()
        canvas = []
        for f in frames:
            full = Image.new("RGB", boot.size, f.getpixel((0, 0)))
            full.paste(f, (0, 0))
            canvas.append(full)
        seq = canvas * 2 + canvas[: int(1060 / 40) + 1] + [boot]
        durations = [40] * (len(seq) - 1) + [2500]
        seq[0].save(sys.argv[3], save_all=True, append_images=seq[1:], duration=durations, loop=0)
        boot.save(sys.argv[3].rsplit(".", 1)[0] + "_boot.png")
        print(f"{len(frames)} frames per loop")
    s.close()


if __name__ == "__main__":
    main()
