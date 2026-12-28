# T49 hardware

| Part | Role |
| --- | --- |
| MindMotion MM32F103RBT6, "n" version | MCU: Cortex-M3 r2p1, 128K flash, 20K RAM |
| 8 MHz crystal (Y5) | PLL x6 gives 48 MHz |
| Winbond W25Q64JV (U16) | 8 MiB SPI flash, JEDEC `EF 40 17` |
| SIT1040 (U1) | CAN transceiver |
| LM339 (U2) + discrete transistors | presumably K/L-line and J1850; no dedicated K-line chip |
| XL1509-5.0 (U18), FS1117-33 (U20) | 5 V buck, 3.3 V LDO |

The MCU is not register compatible with the STM32F103; see `include/mm32f103.h`.
Its boot ROM only supports UART1 (PA9/PA10), not USB.

Its USB block has four endpoints besides EP0, each with a single buffer. Two
serial ports need all four for data. Their notification endpoints share numbers
with the OUT endpoints, which works as long as nothing is sent on them.

Its flash is written like the STM32F103's: 1K pages, 16 bits at a time.

RAM survives a reset except for the latest write: the chip buffers it, and a
reset discards it. Reading the word back does not help, writing another one does
(measured). This matters when passing something through a reset.

## Pins

**Measured** = seen working from code. **Manual** = traced by hand.
**Guess** = inferred, not yet confirmed.

| Pin | Function | Confidence |
| --- | --- | --- |
| PA5 / PA6 / PA7 | SPI flash SCK / MISO / MOSI | Measured |
| PB12 | SPI flash CS. Floats low, so drive it high early | Measured |
| PA13 / PA14 | SWDIO / SWCLK | Measured |
| PB13 / PB14 / PB15 | Green / yellow / red LED, active low | Measured |
| PB10 | Buzzer, through a transistor | Manual |
| PB1 | ENTER/EXIT button | Measured |
| PB2 | SCROLL button (also the BOOT1 strap) | Measured |
| PD2 | Fn button | Measured |
| PB11 | USB cable detect: high with USB plugged in, low with only 12 V | Measured |
| PC0-PC15 | Display D0-D15, in order | Measured |
| PB5 / PB6 / PB7 | Display RD / WR / D/C (high = data) | Measured |
| PA11 / PA12 | USB D- / D+ | Measured |
| PB8 / PB9 | CAN RX / TX. PB8 follows a pulse on PB9 | Measured |
| PA0 | J1850 + transmit, 9 V unloaded (VPW). Low = on; off when high or floating | Measured |
| PA4 | J1850 + transmit, 3.75 V unloaded (PWM). Low = on; off when high or floating | Measured |
| PA3 | J1850 - transmit, controls Q5. High or floating pulls it to 0 V, low releases it to 5 V, so hold it low | Measured |
| PA1 | J1850 VPW receive, from LM339 pin 1. High when bus + is above a threshold | Manual |
| PA2 | J1850 PWM receive, from LM339 pin 2. High when bus + is above bus - | Manual |
| PB0 | high with 10 V or more on J13, low near 0 V. 12 V detect: shorting L to ground does not change it | Measured |
| PA15, PB3, PB4 | JTAG pins on J16. Not display RD, WR, D/C or reset; no other use found | Guess |
| PA10 | K-line receive (UART1 RX), from LM339 pin 13 | Manual |
| PA9 | K-line transmit (UART1 TX), through the LM339 to Q18. High releases K | Manual |
| PA8 | L-line drive, through Q12, Q14 and Q13? Open: L stays high whether PA8 is low, high or floating | Guess |

Buttons are active low with external pull-ups.

USB D+ appears to have a fixed 1.5k pull-up (R206, not traced), so the PC does
not notice when the MCU restarts. The firmware holds D+ and D- low for 200 ms at
startup to force a new enumeration.

### Idle levels (`t49.py scan`)

Conditions: J-Link attached, no car, MCU pins as inputs.

- Held high: PA0 PA4 PA8 PA9 PA12 PB1 PB2 PB8 PB11 PB13 PB14 PB15 PD2
- Held low: PA1 PA2 PA3 PA6 PA10 PA11 PB0 PB10 (PA6 only because the SPI
  flash was selected at the time)
- Follow the pull: everything else on ports A-C. PB9 floats high, the rest low.

### Analog readings (12 V on J13, no car)

| Pin | Voltage | Source resistance, estimated from the internal pulls |
| --- | --- | --- |
| PA0 | 1.52 V | about 4-5k |
| PA3 | 1.11 V | about 2-3k |
| PA4 | 1.51 V | about 4-5k |
| PA1, PA2 | 0.04 V | very low |

PA0, PA3 and PA4 are transistor controls, not sense inputs (see J1850 below);
these are the levels they float at. They do not depend on the 12 V supply. No
pin that measures the battery voltage has been found.

When the supply was turned down to 0 V, PB0 went low first, then K receive
(PA10); the voltages were not noted.

The CAN transceiver releases the bus about 1 ms after PB9 is held low (its
stuck-transmit protection), and it works without setting any standby pin.

## Display

ST7789V controller (ID `85 85 52`), 16-bit 8080 bus, 240x320, soldered at J15.
Found by sending it read commands and checking the answers; all 16 data lines
passed a pixel write and read-back. It answers without any chip select and none
of PA15, PB3 and PB4 resets it, so CS and reset are probably wired on the board;
use the software reset command. The backlight is on
without the firmware doing anything; no pin that controls it has been found.

Colours and orientation were confirmed by eye. The firmware uses MADCTL `60` for landscape:
`A0` was tried and showed the picture rotated by 180 degrees, not mirrored. So
held upright, row 0 is at the left-hand edge and column 0 at the bottom.
The panel needs inversion on (command `21`); without it green shows as magenta.

## K-line

- Q18 is connected to K (measured). Marking looks like `W1A`, an NPN, so
  probably the transmit driver. Its base is driven from PA9 (UART1 TX) through the
  LM339: PA9 goes to pin 8 (measured), the - input of the comparator with output
  pin 14. So PA9 high turns Q18 off and releases K, as a UART needs
  (confirmed with 12 V on J13). Always drive PA9: left floating with 12 V
  connected, it lets Q18 pull K low.
- K also goes through 10k to LM339 pin 11 (measured), the + input of the
  comparator with output pin 13. By the datasheet pinout, pin 13 then follows K
  without inverting. Pin 13 goes to PA10, UART1 RX (measured). Pin 10 sets
  the threshold.
- K and L each have a fixed 1.5k pull-up to +12 V, after diode D8 (measured).
- Q13 is connected to L (measured); presumably its transmit driver.
- L idles at 11.5 V with PA8 undriven, so L is released then (measured).
- Shorting L to ground changed neither PA8 nor PB0, so neither reads L.
- PA8 probably drives Q13 through Q12 and Q14. PA8 is held high by the
  board when the MCU pin is an input. The level that pulls L low has not been measured; the firmware leaves
  PA8 as an input.

## LM339 (U2)

Input and output pairs are from the datasheet pinout.

| Output | - input | + input | Use |
| --- | --- | --- | --- |
| 1 → PA1 | 6: threshold | 7: J1850 + through 470R | J1850 VPW receive |
| 2 → PA2 | 4: J1850 -, direct | 5: J1850 + through 1.5k | J1850 PWM receive (differential) |
| 13 → PA10 | 10: threshold | 11: K through 10k | K receive |
| 14 → Q18 base | 8: PA9 | 9: not traced, presumably a threshold | K transmit |

The J1850 uses are inferred from these resistances, measured with power off:

| LM339 pin | to J13 pin 7 (J1850 +) | to J13 pin 8 (J1850 -) |
| --- | --- | --- |
| 4 | 16k | 0R |
| 5 | 1.5k | 15k |
| 6 | 12k | 6.5k |
| 7 | 470R | 17k |

Q5 drives J1850 - and is controlled by PA3 (traced). J1850 + is driven
by PA0 or PA4, found by driving them and watching the receivers:

| PA3 (bus -) | PA0 / PA4 (bus +) | PA1 (VPW) | PA2 (PWM) |
| --- | --- | --- | --- |
| 0: released | both off | 0 | 0 |
| 0: released | PA4 on | 0 | 0 |
| 0: released | PA0 on | 1 | 1 |
| 1: low | both off | 0 | 0 |
| 1: low | PA4 on | 0 | 1 |
| 1: low | PA0 on | 1 | 1 |

Measured on J13 pin 7 with nothing else on the bus: 3.75 V with PA4 on, 9 V with
PA0 on (supply voltage not noted). So PA1's threshold is between those two. SAE
J1850 allows about 6.25-8 V for VPW, so check whether the 9 V follows the supply
and how far it drops under load before using VPW on a car.

## J13 OBD cable

Traced by hand from the OBD plug. OBD pin numbers are the standard ones.

| J13 | Wire | Signal | OBD pin |
| --- | --- | --- | --- |
| 1 | purple | CAN-H | 6 |
| 2 | blue | CAN-L | 14 |
| 3 | brown | Ground | 4 / 5 |
| 4 | green | +12 V battery | 16 |
| 5 | yellow | L-line | 15 |
| 6 | red | K-line | 7 |
| 7 | black | J1850 bus + | 2 |
| 8 | orange | J1850 bus - | 10 |

## J16 debug header

| Pin | Function |
| --- | --- |
| 1 | GND |
| 2, 3 | unknown |
| 4 | TRST / PB4 |
| 5 | SWO / PB3 |
| 6 | TDI / PA15 |
| 7 | SWCLK / PA14 |
| 8 | SWDIO / PA13 |
