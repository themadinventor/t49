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
| PB11 | unknown, externally pulled up | - |
| PC0-PC15 | TFT data (some may be control lines) | Manual |
| PA11 / PA12 | USB D- / D+ | Measured |
| PB8 / PB9 | CAN RX / TX | Guess |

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

The K-line pins are probably among PA0-PA4, PA8-PA10 and PB0.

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
