# t49

Open source firmware for the T49 OBD tool. The goal is a USB bridge to a PC,
starting with K-line. The USB serial port and the bridge logic work against a
simulated line; the real K-line pins are not mapped yet.

## The serial port

- Bytes are sent on the K-line at 10400 baud whatever speed the port is set to
  (one odd setting starts the bootloader, see below),
  at least 5 ms apart.
- Only the ECU's bytes come back. The line's echo of our own bytes is removed.
- Starting a serial break (`TIOCSBRK`) makes a KWP2000 fast init pulse: exactly
  25 ms low and 25 ms high. Bytes sent meanwhile wait until it is over. When the
  break ends does not matter.

## The display

Shows the firmware build (git hash and build date; `-dirty` means it was built
with uncommitted changes), whether USB and 12 V are present, the mode, and the
number of bytes sent and received on the K-line since power-on. "power only"
means a USB cable is plugged in but no PC has set up the port.

## Build

Needs `arm-none-eabi-gcc`, CMake, Ninja, SEGGER J-Link and Python 3.

    cmake --preset default
    cmake --build build
    python3 -m venv .venv && .venv/bin/pip install -r tools/requirements.txt

## Bring-up tool

Runs from the MCU's RAM and writes to neither flash chip. **Unplug the tool
from the car first**: `scan`, `watch` and `set` can switch the OBD line drivers.

    .venv/bin/python tools/t49.py info             # clock and SPI flash check
    .venv/bin/python tools/t49.py dump out.bin     # back up the SPI flash, ~3 min
    .venv/bin/python tools/t49.py run              # run the firmware from RAM with its log
    .venv/bin/python tools/t49.py usbtest          # test the USB serial port
    .venv/bin/python tools/t49.py bridgetest       # test the bridge on a simulated line
    .venv/bin/python tools/t49.py linetest         # test the real K-line: 12 V, no car
    .venv/bin/python tools/t49.py watch            # print pins as they change
    .venv/bin/python tools/t49.py scan             # classify pins
    .venv/bin/python tools/t49.py set PB13 1       # drive one pin for 2 s

## Flash

The first time, with a J-Link. This writes the USB bootloader and the firmware,
and erases the original firmware if it is still on the MCU:

    cmake --build build --target flash

## Update over USB

No J-Link needed:

    cmake --build build --target update      # build and update
    tools/update.py firmware.bin             # or a given file; Linux, plain Python 3

The tool restarts the T49 into its bootloader, which shows an arrow and a
progress bar: white is waiting, blue is writing, green is done, red is a failed
update or no valid firmware.

- **If the firmware does not start**, hold Fn while plugging the T49 in. Without
  a PC, unplug it to leave the bootloader again.
- **If an update is interrupted**, the T49 stays in the bootloader, since the
  firmware's CRC is checked at every start. Run the update again.
- **To start the bootloader from other software**, set the serial port to
  1200 baud, 7 data bits, odd parity, 2 stop bits. No data on the port can do
  it. If no update follows within 30 s, the firmware starts again.

The bootloader takes the first 8K of flash and can't update itself; that needs a
J-Link. So does going back to a build from before the bootloader. The protocol
is described in `boot/main.c`. Loading `t49.elf` with a debugger leaves out the
CRC, so use the `.bin`.

Wiring notes are in [docs/hardware.md](docs/hardware.md).

## License

MIT, see [LICENSE](LICENSE).
