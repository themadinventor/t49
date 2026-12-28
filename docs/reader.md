# Reader mode

Shows the car's trouble codes and live values on the T49's display. It needs no PC:
plug the T49 into the car, switch the ignition on and
[select the mode](usage.md#modes). The T49 remembers it.

It has been tested only on a [simulated ECU](testing.md#tests), not yet on a car.

| Button | Action |
| --- | --- |
| SCROLL | Next page |
| ENTER | Read the codes again and show them; or try to connect at once |

It connects by itself, and again after the ignition has been off.

## Cars

It uses the standard OBD-II requests over the K-line: ISO 14230-4 (KWP2000) with
fast or 5-baud init, and ISO 9141-2. It does not support CAN or J1850. The
manufacturer's own codes and values, and ECUs that do not take part in OBD-II, such
as ABS and airbag, are out of reach.

It only reads. Nothing is ever cleared or changed in the car.

## Trouble codes

The first page shows whether the engine warning light is on and how many codes the
ECU says it has, updated every second. Below are the codes, read once:

- **Stored**: confirmed faults. Up to 15 are shown.
- **Pending**: seen, but not yet confirmed. Up to 10 are shown.

| Text | Meaning |
| --- | --- |
| none | The ECU has no codes |
| incomplete | Some codes were damaged or lost on the way. Press ENTER |
| no valid answer | Nothing usable came back, after three attempts. Some ECUs do not answer when they have no pending codes |
| not supported | The ECU refused the request |

The T49 does not explain the codes; look them up.

## Live values

The other pages show the values that the car supports, out of these: engine speed,
speed, coolant, intake air, outside air and oil temperature, engine load, throttle,
intake, fuel and air pressure, air flow, ignition advance, fuel trims, the first two
oxygen sensors, ECU voltage, fuel level, running time, and distance since the warning
light came on and since the codes were cleared.

They are read one after the other, so a full page takes a little over a second to
update. `--` means that there was no valid reply.
