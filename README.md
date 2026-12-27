# t49

Open source firmware for the T49 OBD tool. The goal is a USB bridge to a PC,
starting with K-line. So far it has a USB serial port that echoes, and an
RTT log.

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
    .venv/bin/python tools/t49.py usbtest          # run it and test the USB serial port
    .venv/bin/python tools/t49.py watch            # print pins as they change
    .venv/bin/python tools/t49.py scan             # classify pins
    .venv/bin/python tools/t49.py set PB13 1       # drive one pin for 2 s

## Flash

    cmake --build build --target flash

This erases the original firmware if it is still on the MCU.

Wiring notes are in [docs/hardware.md](docs/hardware.md).

## License

MIT, see [LICENSE](LICENSE).
