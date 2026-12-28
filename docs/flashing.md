# Flashing and updating

Each [release](https://github.com/themadinventor/t49/releases) has a ready-made
firmware, `t49.bin`, and bootloader, `boot.bin`. You can also
[build them yourself](building.md).

## First installation

This needs a J-Link, connected to the [J16 debug header](hardware.md#j16-debug-header).

> [!WARNING]
> This erases the original firmware if it is still on the MCU. The `dump`
> command of `tools/t49.py` backs up only the external SPI flash, not the MCU's
> own flash.

```sh
cmake --build build --target flash
```

It builds and writes both the USB bootloader and the firmware. To write a release
instead, run this in the folder with its two files, with the path to your checkout:

```sh
JLinkExe -NoGui 1 -device MM32F103RBT -if SWD -speed 2000 -autoconnect 1 \
    -ExitOnError 1 -CommandFile path/to/t49/tools/flash.jlink
```

## Update over USB

No J-Link needed:

```sh
cmake --build build --target update    # build and update
tools/update.py t49.bin                # or a given file, such as a release
```

`tools/update.py` runs on Linux and needs only plain Python 3. It restarts the T49
into its bootloader, which shows an arrow and a progress bar:

| Colour | Meaning |
| --- | --- |
| White | Waiting |
| Blue | Writing |
| Green | Done |
| Red | Failed update, or no valid firmware |

## Recovery

- **If the firmware does not start**, hold Fn while plugging the T49 in, then
  update. Without a PC, unplug it to leave the bootloader again.
- **If an update is interrupted**, the T49 stays in the bootloader, since the
  firmware's CRC is checked at every start. Run the update again.

## Starting the bootloader

`tools/update.py` does this by itself. From other software, set either serial
port to 1200 baud, 7 data bits, odd parity, 2 stop bits, or use the
[debug shell](usage.md#debug-shell)'s `boot` command. No data on the bridge port
can do it. If no update follows within 30 s, the firmware starts again.

## Notes

- The bootloader takes the first 8K of flash and can't update itself; that needs
  a J-Link. So does going back to a build from before the bootloader.
- The last 1K of flash holds the [mode](usage.md#modes). Updates leave it alone.
- Loading `t49.elf` with a debugger leaves out the CRC, so use `t49.bin`.
- The update protocol is described in [`boot/main.c`](../boot/main.c).
