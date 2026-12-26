# esphome-skyrc-nc2500-wired

Put a small ESP32 **inside** a **SkyRC NC2500** NiMH charger and run it from Home Assistant.

![The ESP32-S3, wrapped in Kapton tape, wired to the main board](docs/images/wired-overview.jpg)

The ESP32 talks straight to the charger's processor, over the serial line that normally goes to its plug-in Bluetooth
board. It is powered by the charger, comes on with it, and has no pairing or Bluetooth link to lose. For each slot you get:
- voltage, current, capacity (mAh), temperature, run time, internal resistance, cycles, mode and state
- a button to start Charge, Refresh, Break-In, Discharge or Cycle with your own currents, and a button to stop

**Don't want to open the charger?** [esphome-skyrc-nc2500](https://github.com/scottbambrick/esphome-skyrc-nc2500) does the
same over Bluetooth, from an ESP32 beside it.

| | [Bluetooth](https://github.com/scottbambrick/esphome-skyrc-nc2500) | Wired (this project) |
|---|---|---|
| ESP32 | original ESP32 only | any that fits |
| Changes to the charger | none | open it, solder four wires, unplug its Bluetooth board |
| The charger's phone app | works, taking turns with the ESP32 | no longer works |
| Connection | about 20 s after switch-on | as soon as the ESP32 has started |
| The charger's system settings | no | yes, read-only |

**What you give up:** the phone app. The charger's Bluetooth board has to be unplugged, because it and the ESP32 would drive
the same wire. With it plugged in, none of 5 test requests was answered; unplugged, all 5 were. To go back, remove the ESP32's
wires and plug the board in again.

**Warning:** this opens a mains-adapter-powered battery charger and solders to its main board. Unplug it first. You do
this at your own risk.

## What you need
- An ESP32 board that fits, such as an ESP32-S3 Super Mini, **already flashed** with your configuration and on your Wi-Fi.
- A 330 ohm resistor (220-470 is fine), thin wire, and Kapton tape or other insulation.
- A small two-way plug for the 5 V wire (advised, see "Updating").
- An **H1.5** hex bit for the case screws.

## Opening the case
The four screws are underneath the soft feet. Pull the feet off, then undo the screws with the H1.5 bit.

| Feet on | Feet off: screw holes showing |
|---|---|
| ![Underside with the four rubber feet](docs/images/underside-feet-on.jpg) | ![Underside with the feet removed](docs/images/underside-feet-off.jpg) |

## Wiring
All four points are on the top side of the main board. Checked on a board marked `SK_100059_MAIN REV:1.7`; if yours
differs, check with a multimeter first.

| Charger | ESP32 (this build) | Wire in the photos | |
|---|---|---|---|
| J4, square hole (pin 1): TXD | GPIO1 (RX) | blue | the charger sends |
| J4, next hole (pin 2): RXD | GPIO2 (TX) | green | through the 330 ohm resistor |
| J4, hole at the far end (pin 6): G | GND | black | |
| RT5, the leg nearest the board edge | 5V | red | 5 V for the USB socket, after its fuse |

![The joints at J4 and RT5](docs/images/solder-points.jpg)

- **Go by the holes, not the printing.** The labels beside J4 don't line up: "RXD" is printed next to the square hole, which
  is TXD. From the square hole the order is TXD, RXD, TEST, RE (reset), VDD, G.
- Leave TEST, RE and VDD unconnected. Don't power the ESP32 from VDD (3.3 V): that regulator runs from 12 V and would get hot.
- The signals are 3.3 V, so no level shifter is needed.
- **Unplug the Bluetooth board** from the white 5-pin socket (J3).

![The wires at J4, with the Bluetooth board unplugged and a plug in the 5 V wire](docs/images/wires-and-5v-plug.jpg)

Wrap the ESP32 so it can't short anything. It fits on top of the unplugged Bluetooth board.

| Wrapped in Kapton tape | In place |
|---|---|
| ![The wrapped ESP32-S3 beside the Bluetooth board](docs/images/s3-in-kapton.jpg) | ![The ESP32-S3 on top of the Bluetooth board](docs/images/s3-in-place.jpg) |

## Configuration
See [`example.yaml`](example.yaml). The part that matters:

```yaml
uart:
  id: charger_line
  rx_pin: GPIO1
  tx_pin: { number: GPIO2, mode: { output: true, open_drain: true } }
  baud_rate: 38400

external_components:
  - source: github://scottbambrick/esphome-skyrc-nc2500-wired
    components: [skyrc_nc2500_wired]

skyrc_nc2500_wired:
  id: charger
  uart_id: charger_line
```

`open_drain` means the ESP32 only ever pulls the line low, and the charger's own pull-up takes it high.

It also reads the charger's own system settings (`settings:`): the voltage drop
that counts as full, the charge and discharge cut-off voltages, the temperature limit and the trickle current. They are
read-only. Set them in the phone app before you unplug the Bluetooth board.

## Updating
**Never connect USB to the ESP32 while its 5 V wire is on the charger.** There is no diode between them, so the computer
and the charger would feed each other. Update over Wi-Fi, or open the plug in the 5 V wire first.

## The other side of the board
For reference:

![Underside of the main board](docs/images/main-board-bottom.jpg)

## Status
Working in a real NC2500 since December 2026: readings, system settings, stop, and starting Charge. The other programs use the
same command with a different number; they have been run to completion with the Bluetooth version, but not yet over the wires.

Changing the system settings and the charger's firmware-update commands are deliberately not implemented.

[`docs/protocol.md`](docs/protocol.md) describes the messages and what each program does.
[`home-assistant/progress-estimates-package.yaml`](home-assistant/progress-estimates-package.yaml) is an optional Home
Assistant package that estimates charge % and time left. It assumes a node called `office-battery-charger`.

## Development
The code follows ESPHome's style. GitHub Actions checks it and compiles `example.yaml` on every push. To run the same checks
locally: `pip install pre-commit && pre-commit install`.

## Disclaimer
Unofficial, not affiliated with SkyRC. You are opening a charger and charging batteries: use at your own risk.
