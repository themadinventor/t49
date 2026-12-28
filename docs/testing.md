# Testing and bring-up

`tools/t49.py` tests the hardware and helps to map its pins. It writes to neither
flash chip: except for `linetest`, everything runs from the MCU's RAM through a
J-Link.

> [!CAUTION]
> Unplug the T49 from the car first. `scan`, `watch` and `set` can switch the OBD
> line drivers.

## Setup

[Build](building.md) the images, then install the Python packages:

```sh
python3 -m venv .venv
.venv/bin/pip install -r tools/requirements.txt
```

Run a command with `.venv/bin/python tools/t49.py <command>`.

## Tests

| Command | Action |
| --- | --- |
| `info` | Check the clock and the SPI flash |
| `run` | Run the firmware from RAM and show its log |
| `usbtest` | Test the USB serial ports |
| `bridgetest` | Test the bridge on a simulated K-line |
| `linetest` | Test the installed firmware on the real K-line, over USB. Needs 12 V on J13; no car and no J-Link |

`linetest` switches to raw mode and back.

ELM327 mode and reader mode have their own tests, which need only a C compiler. They run the firmware's
code on the PC against a simulated ECU that checks the timing. With
`-v` the reader's screens are printed too:

```sh
tests/run.sh
```

These modes are not part of the images that run from RAM, which have no room for it.

## Hardware probing

| Command | Action |
| --- | --- |
| `dump out.bin` | Back up the SPI flash, about 3 minutes |
| `scan` | Classify the pins |
| `watch` | Print pins as they change |
| `set PB13 1` | Drive one pin for 2 s |

What has been found so far is in [Hardware](hardware.md).
