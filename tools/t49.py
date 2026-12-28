#!/usr/bin/env python3
"""Bring-up tool for the T49 board. Talks to the MCU through a J-Link.

Everything runs from the MCU's RAM; nothing here writes to either flash chip.
Every command resets the MCU. Unplug the tool from the car before `scan`, `watch`
or `set`: they can switch the transistors that drive the OBD lines.
"""
import argparse, binascii, fcntl, hashlib, os, pathlib, re, select, struct, subprocess
import sys, termios, time, tty

import pylink

ROOT = pathlib.Path(__file__).resolve().parent.parent
RAM = 0x20000000
GPIO = {p: 0x40010800 + 0x400 * i for i, p in enumerate("ABCD")}
# Never touched: SWD (PA13/14) and the crystal (PD0/1).
RESERVED = {"PA13", "PA14", "PD0", "PD1"}
PINS = [f"P{p}{n}" for p in "ABC" for n in range(16)] + ["PD2"]
PINS = [p for p in PINS if p not in RESERVED]
IN_FLOAT, IN_PULL, OUT = 0x4, 0x8, 0x2
TIOCSBRK, TIOCCBRK = 0x5427, 0x5428  # Linux; missing from termios


class T49:
    def __init__(self, image, speed=2000):  # 4000 kHz gave read errors
        path = ROOT / "build" / image
        if not path.exists():
            sys.exit(f"{path} is missing: run `cmake --preset default && cmake --build build`")
        code = path.read_bytes()
        self.jl = jl = pylink.JLink()
        jl.open()
        jl.set_tif(pylink.enums.JLinkInterfaces.SWD)
        jl.connect("Cortex-M3", speed=speed)  # generic: J-Link gets no flash driver
        jl.reset(halt=True)
        jl.memory_write8(RAM, list(code))
        if bytes(jl.memory_read8(RAM, len(code))) != code:
            sys.exit("RAM readback does not match what was loaded")
        sp, pc = struct.unpack_from("<II", code)
        jl.memory_write32(0xE000ED08, [RAM])  # VTOR
        for reg, val in (("XPSR", 0x01000000), ("MSP", sp), ("R15 (PC)", pc & ~1)):
            self._set_reg(reg, val)
        jl.restart()

    def _set_reg(self, name, val):
        for i in self.jl.register_list():
            if self.jl.register_name(i) == name:
                self.jl.register_write(i, val)
                return
        sys.exit(f"J-Link has no register {name!r}")

    def close(self):
        self.jl.close()

    def r32(self, a):
        return self.jl.memory_read32(a, 1)[0]

    def w32(self, a, v):
        self.jl.memory_write32(a, [v & 0xFFFFFFFF])


class Probe(T49):
    MBOX = RAM + 0x150  # right after the 84-entry vector table

    def __init__(self):
        super().__init__("probe.bin")
        deadline = time.time() + 2
        while not (ok := self.r32(self.MBOX + 28)):
            if time.time() > deadline:
                sys.exit("probe firmware did not start")
        if self.r32(self.MBOX) != 0x50393454:
            sys.exit("probe mailbox not found")
        self.crystal = ok == 1
        self.buf = self.r32(self.MBOX + 24)

    def call(self, cmd, a0, a1):
        self.w32(self.MBOX + 8, a0)
        self.w32(self.MBOX + 12, a1)
        self.w32(self.MBOX + 4, cmd)
        deadline = time.time() + 5
        while self.r32(self.MBOX + 4):
            if time.time() > deadline:
                sys.exit("probe firmware stopped responding")
        status, crc = self.jl.memory_read32(self.MBOX + 16, 2)
        if status:
            sys.exit(f"probe firmware returned error {status}")
        words = self.jl.memory_read32(self.buf, (a1 + 3) // 4)
        data = struct.pack(f"<{len(words)}I", *words)[:a1]
        if binascii.crc32(data) != crc:
            sys.exit("CRC mismatch between MCU and PC")
        return data

    def sf_reg(self, op, n):
        return self.call(1, op, n)

    def sf_id(self):
        self.sf_reg(0xAB, 4)
        return self.sf_reg(0x9F, 3)

    @staticmethod
    def sf_size(jedec):
        """Size in bytes, or None unless this is a Winbond W25Q-style ID."""
        return 1 << jedec[2] if jedec[0] == 0xEF and 20 <= jedec[2] <= 24 else None

    def mode(self, pin, mode):
        port, n = GPIO[pin[1]], int(pin[2:])
        reg, sh = port + (4 if n > 7 else 0), n % 8 * 4
        self.w32(reg, self.r32(reg) & ~(0xF << sh) | mode << sh)

    def out(self, pin, level):
        self.w32(GPIO[pin[1]] + 0x10, 1 << (int(pin[2:]) + (0 if level else 16)))

    def level(self, pin):
        return self.r32(GPIO[pin[1]] + 8) >> int(pin[2:]) & 1

    def free_jtag(self):
        """SWJ_CFG=010: keep SWD, release PA15/PB3/PB4 as plain GPIO."""
        self.w32(0x40010004, 2 << 24)


def pin_arg(s):
    s = s.upper()
    if not re.fullmatch(r"P[A-D]\d+", s) or s not in PINS:
        raise argparse.ArgumentTypeError(f"{s} is not a usable pin")
    return s


def cmd_info(a):
    p = Probe()
    c0, t0 = p.r32(p.MBOX + 32), time.time()
    time.sleep(1)
    c1, t1 = p.r32(p.MBOX + 32), time.time()
    print(f"crystal:    {'ok' if p.crystal else 'FAILED, running on HSI'}")
    print(f"core clock: {((c1 - c0) & 0xFFFFFFFF) / (t1 - t0) / 1e6:.2f} MHz (measured)")
    jedec = p.sf_id()
    print(f"SPI flash:  JEDEC {jedec.hex(' ')}", end="")
    size = p.sf_size(jedec)
    print(f", {size >> 20} MiB" if size else " (not a valid Winbond ID)")
    print("status:     " + " ".join(f"SR{i}={p.sf_reg(op, 1).hex()}" for i, op in ((1, 5), (2, 0x35), (3, 0x15))))
    p.close()


def cmd_dump(a):
    out = pathlib.Path(a.output)
    if out.exists():
        sys.exit(f"{out} already exists, not overwriting it")
    p = Probe()
    jedec = p.sf_id()
    size, step = p.sf_size(jedec), 8192
    if not size:
        sys.exit(f"no Winbond SPI flash found (JEDEC {jedec.hex(' ')})")
    passes = []
    for n in (1, 2):
        data, t0 = bytearray(), time.time()
        for addr in range(0, size, step):
            data += p.call(2, addr, step)
            if sys.stderr.isatty():
                print(f"\rpass {n}/2: {len(data) * 100 // size}%", end="", file=sys.stderr)
        print(f"\rpass {n}/2: {size} bytes in {time.time() - t0:.0f} s", file=sys.stderr)
        passes.append(bytes(data))
    p.close()
    if passes[0] != passes[1]:
        sys.exit("the two passes differ; nothing saved")
    with open(out, "xb") as f:
        f.write(passes[0])
    print(f"{out}: sha256 {hashlib.sha256(passes[0]).hexdigest()}")


def cmd_scan(a):
    """Read each pin floating, pulled up and pulled down (about 40 kohm)."""
    p = Probe()
    p.free_jtag()
    names = {(1, 1): "held HIGH", (0, 0): "held LOW", (1, 0): "follows pull (open or high-Z)",
             (0, 1): "changing?"}
    for pin in PINS:
        p.mode(pin, IN_FLOAT); time.sleep(0.002); fl = p.level(pin)
        p.out(pin, 1); p.mode(pin, IN_PULL); time.sleep(0.005); up = p.level(pin)
        p.out(pin, 0); time.sleep(0.005); dn = p.level(pin)
        p.mode(pin, IN_FLOAT)
        print(f"{pin:5} float={fl} up={up} down={dn}  {names[up, dn]}")
    p.close()


def cmd_watch(a):
    """Print pins as they change; press buttons to find them."""
    p = Probe()
    p.free_jtag()
    pins = a.pins or PINS
    for pin in pins:
        p.out(pin, 1)
        p.mode(pin, IN_PULL)
    time.sleep(0.05)
    read = lambda: {pt: p.r32(GPIO[pt] + 8) for pt in {x[1] for x in pins}}
    old, t0 = read(), time.time()
    print("watching with pull-ups on, Ctrl-C to stop", flush=True)
    try:
        while not a.seconds or time.time() - t0 < a.seconds:
            new = read()
            for pin in pins:
                bit = 1 << int(pin[2:])
                if (new[pin[1]] ^ old[pin[1]]) & bit:
                    print(f"{time.time() - t0:8.3f}  {pin} -> {int(bool(new[pin[1]] & bit))}", flush=True)
            old = new
            time.sleep(0.005)
    except KeyboardInterrupt:
        pass
    p.close()


def cmd_set(a):
    p = Probe()
    p.free_jtag()
    p.out(a.pin, a.level)
    p.mode(a.pin, OUT)
    time.sleep(a.seconds)
    print(f"{a.pin} driven {a.level}, reads back {p.level(a.pin)}")
    p.mode(a.pin, IN_FLOAT)
    p.close()


def cmd_run(a):
    """Run the main firmware from RAM and print its RTT log."""
    t = T49("t49_ram.bin")
    # The generic J-Link device has no RAM map, so locate the log block for it.
    deadline, at = time.time() + 2, -1
    while at < 0:
        if time.time() > deadline:
            sys.exit("no RTT log found: the firmware did not start")
        at = bytes(t.jl.memory_read8(RAM, 0x5000)).find(b"SEGGER RTT\0")
    t.jl.rtt_start(RAM + at)
    t0 = time.time()
    try:
        while not a.seconds or time.time() - t0 < a.seconds:
            try:
                sys.stdout.write(bytes(t.jl.rtt_read(0, 512)).decode("ascii", "replace"))
                sys.stdout.flush()
            except pylink.errors.JLinkRTTException:
                pass  # control block not found yet
            time.sleep(0.05)
    except KeyboardInterrupt:
        pass
    t.close()


USB_STATS = ("irq", "reset", "setup", "stall", "in", "out", "last_req")


def usb_tty():
    """The T49's serial port, found by its USB product string."""
    for dev in pathlib.Path("/sys/class/tty").glob("ttyACM*"):
        try:
            if (dev / "device" / ".." / "product").read_text().strip() == "T49 OBD bridge":
                return f"/dev/{dev.name}"
        except OSError:
            pass


def symbol(image, name):
    nm = subprocess.run(["arm-none-eabi-nm", ROOT / "build" / image],
                        capture_output=True, text=True, check=True).stdout
    return int(re.search(rf"^(\w+) \w {name}$", nm, re.M)[1], 16)


def open_port(wait):
    """Open the T49's serial port in raw mode once it appears."""
    print("waiting for the serial port", flush=True)
    time.sleep(0.5)  # let a port from an earlier run disappear
    deadline = time.time() + wait
    while not ((port := usb_tty()) and os.access(port, os.R_OK | os.W_OK)):
        if time.time() > deadline:
            raise RuntimeError(f"no permission to open {port}" if port else "no serial port")
        time.sleep(0.2)
    fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    tty.setraw(fd)
    termios.tcflush(fd, termios.TCIOFLUSH)
    return fd


def read_for(fd, seconds, size=1 << 30):
    got, end = bytearray(), time.time() + seconds
    while len(got) < size and (left := end - time.time()) > 0:
        if select.select([fd], [], [], left)[0]:
            got += os.read(fd, 4096)
    return bytes(got)


def usb_fail(t, image, msg):
    stats = t.jl.memory_read32(symbol(image, "usb_stats"), len(USB_STATS))
    print(" ".join(f"{k}={v:#x}" for k, v in zip(USB_STATS, stats)))
    if not stats[1]:
        print("no bus reset seen: is the T49's USB port connected to this PC?")
    sys.exit(f"FAILED: {msg}")


def cmd_usbtest(a):
    """Run the USB echo image from RAM and check the data."""
    t = T49("usbecho.bin")
    fail = lambda msg: usb_fail(t, "usbecho.elf", msg)
    try:
        fd = open_port(a.wait)
    except RuntimeError as e:
        fail(e)
    # Sizes around the 64-byte packet limit, then a bulk run.
    for size in (1, 7, 63, 64, 65, 128, 1000, 200_000):
        data, got, sent, t0 = os.urandom(size), bytearray(), 0, time.time()
        while len(got) < size:
            if time.time() - t0 > 10:
                fail(f"{size} bytes: sent {sent}, got {len(got)} back")
            r, w, _ = select.select([fd], [fd] if sent < size else [], [], 0.5)
            if w:
                sent += os.write(fd, data[sent:sent + 512])
            if r:
                got += os.read(fd, 4096)
        if got != data:
            fail(f"{size} bytes: echoed data differs")
    print(f"echo ok, {size / (time.time() - t0) / 1000:.0f} kB/s each way")
    os.close(fd)
    t.close()


def cmd_bridgetest(a):
    """Run the bridge on a simulated K-line: fast init, pacing, echo removal."""
    t = T49("t49_sim.bin")
    try:
        fd = open_port(a.wait)
    except RuntimeError as e:
        usb_fail(t, "t49_sim.elf", e)
    sim, stats = symbol("t49_sim.elf", "sim_stats"), symbol("t49_sim.elf", "kline_stats")
    invert = lambda d: bytes(b ^ 0xFF for b in d)
    start = bytes.fromhex("8141F18134")
    ok = True

    def check(what, good, detail=""):
        nonlocal ok
        ok &= bool(good)
        print(f"{'ok    ' if good else 'FAILED'} {what} {detail}".rstrip())

    def brk(on):
        fcntl.ioctl(fd, TIOCSBRK if on else TIOCCBRK)

    # As the Tech2 does it: 25 ms break, 25 ms pause, bytes about 6 ms apart.
    brk(True); time.sleep(0.025); brk(False); time.sleep(0.025)
    for b in start:
        os.write(fd, bytes([b]))
        time.sleep(0.006)
    got = read_for(fd, 0.3)
    low, high, _ = t.jl.memory_read32(sim, 3)
    check("reply without echo", got == invert(start), got.hex(" "))
    check("init low", abs(low - 25000) < 100, f"{low} us")
    check("init high", 24900 < high < 30000, f"{high} us to the first byte")

    # Sloppy host: stale byte first, data at once, break ended late.
    os.write(fd, start); brk(True); os.write(fd, start); time.sleep(0.1); brk(False)
    got = read_for(fd, 0.4)
    low, high, _ = t.jl.memory_read32(sim, 3)
    check("early bytes: init low", abs(low - 25000) < 100, f"{low} us")
    check("early bytes: init high", 24900 < high < 25200, f"{high} us to the first byte")
    print(f"       early bytes: reply {got.hex(' ')}")

    data = os.urandom(200)
    os.write(fd, data)
    got = read_for(fd, 3, len(data)) + read_for(fd, 0.1)
    gap = t.jl.memory_read32(sim, 3)[2]
    check("200 bytes at once", got == invert(data), f"got {len(got)}")
    check("gap between bytes", 4990 <= gap < 5200, f"{gap} us minimum")

    inits, tx, rx, none, bad = t.jl.memory_read32(stats, 5)
    check("counters", inits == 2 and not none and not bad,
          f"inits={inits} tx={tx} rx={rx} no_echo={none} bad_echo={bad}")
    os.close(fd)
    t.close()
    if not ok:
        sys.exit("bridge test FAILED")


def cmd_linetest(a):
    """Run the real firmware from RAM with 12 V on J13 and nothing else on K."""
    t = T49("t49_ram.bin")
    try:
        fd = open_port(a.wait)
    except RuntimeError as e:
        usb_fail(t, "t49_ram.elf", e)
    stats = symbol("t49_ram.elf", "kline_stats")
    k = lambda: t.r32(GPIO["A"] + 8) >> 10 & 1  # PA10 follows the line
    ok = True

    def check(what, good, detail=""):
        nonlocal ok
        ok &= bool(good)
        print(f"{'ok    ' if good else 'FAILED'} {what} {detail}".rstrip())

    check("K released at idle", all(k() for _ in range(50)))

    # Watch the pulse over SWD: good to about a millisecond.
    fcntl.ioctl(fd, TIOCSBRK)
    t0, prev, edges = time.perf_counter(), 1, []
    while (now := time.perf_counter()) - t0 < 0.1:
        if (level := k()) != prev:
            edges.append((now, level))
            prev = level
    fcntl.ioctl(fd, TIOCCBRK)
    low = (edges[1][0] - edges[0][0]) * 1000 if len(edges) == 2 else 0
    check("init pulse", 23 < low < 27, f"{low:.1f} ms low, {len(edges)} edges")

    # Every byte must come back from the line; the firmware removes the echo.
    data = bytes.fromhex("8141F18134") + bytes(range(256))
    os.write(fd, data)
    got = read_for(fd, len(data) * 0.0065 + 0.5)
    inits, tx, rx, none, bad = t.jl.memory_read32(stats, 5)
    check("bytes read back from K", tx == len(data) and not none and not bad,
          f"tx={tx} no_echo={none} bad_echo={bad}")
    check("nothing else received", not got and not rx, got[:16].hex(" "))
    check("one init", inits == 1, f"inits={inits}")
    os.close(fd)
    t.close()
    if not ok:
        sys.exit("line test FAILED")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(required=True)

    def add(name, fn, help):
        s = sub.add_parser(name, help=help)
        s.set_defaults(fn=fn)
        return s

    add("info", cmd_info, "check clock and SPI flash ID")
    add("dump", cmd_dump, "back up the SPI flash (reads it twice)").add_argument("output")
    add("scan", cmd_scan, "classify every pin using the internal pulls")
    s = add("watch", cmd_watch, "print pins as they change")
    s.add_argument("pins", nargs="*", type=pin_arg)
    s.add_argument("--seconds", type=float)
    s = add("set", cmd_set, "drive one pin for a moment, then release it")
    s.add_argument("pin", type=pin_arg)
    s.add_argument("level", type=int, choices=(0, 1))
    s.add_argument("--seconds", type=float, default=2)
    add("run", cmd_run, "run the firmware from RAM with its log").add_argument("--seconds", type=float)
    for name, fn, text in (("usbtest", cmd_usbtest, "test the USB serial port with an echo image"),
                           ("bridgetest", cmd_bridgetest, "test the bridge on a simulated K-line"),
                           ("linetest", cmd_linetest, "test the real K-line (12 V on J13, no car)")):
        s = add(name, fn, text)
        s.add_argument("--wait", type=float, default=20, help="seconds to wait for the cable")
    a = ap.parse_args()
    a.fn(a)


if __name__ == "__main__":
    main()
