# t49

[![Build](https://github.com/themadinventor/t49/actions/workflows/build.yml/badge.svg?branch=master)](https://github.com/themadinventor/t49/actions/workflows/build.yml)

**Open source firmware for the T49 handheld OBD tool, turning it into a USB
K-line bridge for your PC.**

<p align="center">
  <img src="docs/images/t49.jpg" width="640" alt="The T49 running this firmware in ELM327 mode, in front of the lit instrument cluster of a Saab">
</p>

The T49 is an OBD tool made by [Leagend](https://leagend.com/products/t49) in
China and sold under other brands. In Sweden and other countries,
[Biltema](https://www.biltema.se/bil---mc/verkstadsutrustning/testinstrument/felkodslasare/felkodslasare-fargskarm-2000039751)
sold it as article number 15-1310.

It has a Cortex-M3, a colour display and drivers for K-line, CAN and J1850.
This project replaces its original firmware. The first goal is KWP2000 over
K-line, with the diagnostic software running on the PC.

> [!WARNING]
> This software is offered as-is; use it at your own risk. Flashing the T49 with
> custom firmware voids its warranty, and incorrect use may brick your car. The
> author is not responsible for any damages.

## Features

- **K-line bridge**: a USB serial port to the car at 10400 baud, with the line's
  echo removed
- **KWP2000 fast init**, timed by the firmware and started by a serial break
- **[ELM327 mode](docs/elm327.md)**, for software that expects an ELM327. Selected
  with the buttons or the debug shell, and remembered
- **[Reader mode](docs/reader.md)**, which shows trouble codes and live values on the
  T49 itself, without a PC
- **Debug shell** on a second serial port, with counters and a K-line trace
- **Status screen** showing USB, 12 V and K-line activity
- **Updates over USB**, with a bootloader that survives interrupted updates

## Status

| Part | State |
| --- | --- |
| USB serial ports, display, buttons, LEDs | Working or mapped, see [hardware](docs/hardware.md) |
| K-line, KWP2000 fast init | Implemented |
| ELM327 mode | Working, tested on one car |
| 5-baud init | Implemented, tested only on a simulated ECU |
| Reader mode | Working, tested on one car |
| L-line | Not implemented |
| CAN, J1850 | Pins mapped, no firmware support |

## Quick start

You need a J-Link for the first installation only. **Flashing erases the
original firmware**; read [Flashing](docs/flashing.md) first.

```sh
cmake --preset default
cmake --build build
cmake --build build --target flash     # first time, with a J-Link
cmake --build build --target update    # after that, over USB
```

Ready-made builds are on the
[releases page](https://github.com/themadinventor/t49/releases).

Then connect the T49 to the PC and the car, and open the first of its two serial
ports in your diagnostic software. See [Usage](docs/usage.md).

## Inside

<p align="center">
  <img src="docs/images/board-back.jpg" height="270" alt="Back of the T49 circuit board, with the MCU, SPI flash and OBD cable connector">
  <img src="docs/images/board-front.jpg" height="270" alt="Front of the T49 circuit board, with the display and three LEDs">
</p>

An MM32F103 microcontroller with 128K flash, 8 MiB of SPI flash and a 240x320
display. The parts, pinout and circuits are described in
[Hardware](docs/hardware.md).

## Documentation

| | |
| --- | --- |
| [Usage](docs/usage.md) | The K-line port, the debug shell and the display |
| [ELM327 mode](docs/elm327.md) | Supported commands and differences from an ELM327 |
| [Reader mode](docs/reader.md) | Trouble codes and live values without a PC |
| [Building](docs/building.md) | Requirements and build outputs |
| [Flashing and updating](docs/flashing.md) | First installation, USB updates and recovery |
| [Testing and bring-up](docs/testing.md) | `tools/t49.py`: hardware tests and pin probing |
| [Hardware](docs/hardware.md) | Parts, pinout and circuit notes |

## License

MIT, see [LICENSE](LICENSE).
