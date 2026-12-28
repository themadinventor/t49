# Usage

The T49 shows up as two USB serial ports. On Linux, find them in
`/dev/serial/by-id/`:

| Port | Name ends in | Use |
| --- | --- | --- |
| First | `-if00` | K-line bridge |
| Second | `-if02` | Debug shell |

## K-line bridge

- Bytes are sent on the K-line at 10400 baud, at least 5 ms apart, whatever speed
  the port is set to. One odd setting
  [starts the bootloader](flashing.md#starting-the-bootloader).
- Only the ECU's bytes come back. The line's echo of our own bytes is removed.
- Starting a serial break (`TIOCSBRK`) makes a KWP2000 fast init pulse: exactly
  25 ms low and 25 ms high. Bytes sent meanwhile wait until it is over. When the
  break ends does not matter.

## Debug shell

Open the second port with any terminal program:

```sh
picocom /dev/serial/by-id/usb-t49_project_*-if02
```

| Command | Action |
| --- | --- |
| `help` | List the commands |
| `status` | Show the firmware version, supply and K-line counters |
| `clear` | Zero the counters and forget the trace |
| `trace` | Print the last 256 K-line events, with the milliseconds before each |
| `trace on` | The same, then print new events as they happen |
| `trace off` | Stop that; so does Ctrl-C |
| `reboot` | Restart the firmware |
| `boot` | Start the USB bootloader |

Watching the status or trace does not disturb the bridge.

## Display

The screen shows the firmware build, whether USB and 12 V are present, the mode,
and K-line counters since power-on.

- The build is a git hash; `-dirty` means it was built with uncommitted changes.
- "power only" means a USB cable is plugged in but no PC has set up the port.

| Counter | Meaning |
| --- | --- |
| Sent, Received | Bytes to and from the ECU |
| Inits | Fast init pulses |
| No echo | A byte we sent did not appear on the line. Suspect the 12 V supply or the T49's line driver |
| Bad echo | A byte we sent appeared damaged. Suspect a collision or a line fault |
