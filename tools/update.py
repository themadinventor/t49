#!/usr/bin/env python3
"""Update the T49's firmware over USB. Needs no J-Link and no extra packages."""
import argparse, binascii, fcntl, os, pathlib, select, struct, sys, termios, time, tty

ROOT = pathlib.Path(__file__).resolve().parent.parent
APP, BOOT = "T49 OBD bridge", "T49 bootloader"  # USB product names
MAGIC, PAGE = b"T49!", 1024
INFO, START, DATA, END = 1, 2, 3, 4
ERRORS = {1: "bad argument", 2: "writing the flash failed", 3: "the firmware's checksum is wrong"}


def find(product):
    """The first serial port of the device; the firmware's second one is its shell."""
    for dev in pathlib.Path("/sys/class/tty").glob("ttyACM*"):
        try:
            if (dev / "device" / ".." / "product").read_text().strip() == product and \
                    int((dev / "device" / "bInterfaceNumber").read_text(), 16) == 0:
                return f"/dev/{dev.name}"
        except OSError:
            pass


def wait_for(product, seconds):
    """The device node, once it exists and udev has set its permissions."""
    end = time.time() + seconds
    while time.time() < end:
        if (port := find(product)) and os.access(port, os.R_OK | os.W_OK):
            return port
        time.sleep(0.1)
    if port := find(product):
        sys.exit(f"no permission to open {port}")


def enter_bootloader(port):
    """1200 baud, 7 data bits, odd parity, 2 stop bits is the firmware's cue."""
    fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    try:
        attr = termios.tcgetattr(fd)
        attr[2] = attr[2] & ~termios.CSIZE | termios.CS7 | termios.PARENB | termios.PARODD | termios.CSTOPB
        attr[4] = attr[5] = termios.B1200
        termios.tcsetattr(fd, termios.TCSANOW, attr)
    finally:
        os.close(fd)


class Bootloader:
    def __init__(self, port):
        self.fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        fcntl.ioctl(self.fd, termios.TIOCEXCL)
        # Linux may remember the 7O2 setting for this port name. Replace it, or
        # the next program to open the port would start the bootloader again.
        tty.setraw(self.fd)
        attr = termios.tcgetattr(self.fd)
        attr[2] &= ~termios.CSTOPB
        attr[4] = attr[5] = termios.B115200
        termios.tcsetattr(self.fd, termios.TCSAFLUSH, attr)

    def _write(self, data):
        end = time.time() + 2
        while data:
            if not select.select([], [self.fd], [], max(0, end - time.time()))[1]:
                return
            data = data[os.write(self.fd, data):]

    def call(self, cmd, arg=0, data=b""):
        req = MAGIC + struct.pack("<II", cmd, arg) + data
        req += struct.pack("<I", binascii.crc32(req))
        for _ in range(4):
            self._write(req)
            got, end = b"", time.time() + 2  # longer than the bootloader's own timeout
            while (left := end - time.time()) > 0:
                if select.select([self.fd], [], [], left)[0]:
                    got += os.read(self.fd, 4096)
                at = got.find(MAGIC)
                if at < 0 or len(got) < at + 16:
                    continue
                word, rarg, value = struct.unpack_from("<III", got, at + 4)
                got = got[at + 16:]
                if (word & 0xFF, rarg) != (cmd, arg):
                    continue  # answer to an earlier attempt
                if word >> 8:
                    sys.exit(f"FAILED: {ERRORS.get(word >> 8, word >> 8)}. The T49 is still in "
                             "the bootloader; run this again.")
                return value
        sys.exit("FAILED: the bootloader does not answer")


def check_file(path):
    data = path.read_bytes()
    if len(data) > 0x158:
        magic, size = struct.unpack_from("<4sI", data, 0x150)
        if magic == b"T49A" and size + 4 == len(data) and \
                struct.pack("<I", binascii.crc32(data[:-4])) == data[-4:]:
            return data
    sys.exit(f"{path} is not a T49 firmware file")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("file", nargs="?", type=pathlib.Path, default=ROOT / "build" / "t49.bin")
    a = ap.parse_args()
    data = check_file(a.file)

    if not find(BOOT):
        port = find(APP)
        if not port:
            sys.exit("no T49 found. Is it plugged in? If its firmware does not start, "
                     "hold Fn while plugging it in.")
        print("starting the bootloader")
        try:
            enter_bootloader(port)
        except OSError as e:
            sys.exit(f"{port}: {e.strerror}. Is another program using it?")
    port = wait_for(BOOT, 10)
    if not port:
        sys.exit("the bootloader did not start. Hold Fn while plugging the T49 in, then try again.")

    try:
        boot = Bootloader(port)
        info = boot.call(INFO)
        if info >> 24 != 1:
            sys.exit(f"the bootloader speaks protocol {info >> 24}, this tool only 1")
        if len(data) > info & 0xFFFFFF:
            sys.exit(f"{a.file} is too big: {len(data)} bytes, room for {info & 0xFFFFFF}")
        boot.call(START, len(data))
        for at in range(0, len(data), PAGE):
            boot.call(DATA, at, data[at:at + PAGE].ljust(PAGE, b"\xff"))
            print(f"\r{min(at + PAGE, len(data)) * 100 // len(data)}%", end="", flush=True)
        print()
        boot.call(END, len(data))
        os.close(boot.fd)
    except OSError as e:
        sys.exit(f"\nFAILED: lost the connection ({e.strerror}). Run this again.")
    if not wait_for(APP, 10):
        sys.exit("FAILED: written and verified, but the new firmware did not show up on USB")
    print("done, the new firmware is running")


if __name__ == "__main__":
    main()
