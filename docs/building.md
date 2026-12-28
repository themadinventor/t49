# Building

## Requirements

- `arm-none-eabi-gcc` with newlib
- CMake 3.21 or later, and Ninja
- Python 3

[Flashing](flashing.md) the first time and most of the [tests](testing.md) also
need a J-Link and SEGGER's J-Link software.

## Build

```sh
cmake --preset default
cmake --build build
```

The results are in `build/`:

| File | Contents |
| --- | --- |
| `t49.bin` | The firmware, with the CRC that the bootloader checks |
| `boot.bin` | The USB bootloader |
| `t49_ram`, `t49_sim`, `usbecho`, `probe` | Test images that run from RAM, used by `tools/t49.py` |

Next: [flash it](flashing.md).
