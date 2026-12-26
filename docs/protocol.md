# What the NC2500 says on its serial line

Between the NC2500's processor (Samsung S3F828B) and its plug-in Bluetooth board is a plain serial line: **38400 baud, 8N1,
3.3 V**, idle high. The processor only speaks when asked, and needs no start-up exchange.

The same messages travel over Bluetooth, wrapped in several more layers that the Bluetooth board adds. Those are described in
[esphome-skyrc-nc2500](https://github.com/scottbambrick/esphome-skyrc-nc2500/blob/main/docs/protocol.md). The meaning of the
messages came from the charger's old Android app and was then checked on a real charger.

## 1. Messages
Every message is `0F | length | cmd | ... | checksum | FF FF`. The whole message is length + 4 bytes, and the checksum is
the sum of the bytes from cmd up to the checksum, modulo 256.

**Status query** `0F 03 55 00 55 FF FF`. The reply is 75 bytes: `0F`, length (71), cmd, one unknown byte, then
**four 17-byte slot records**, a checksum (sum of bytes 2..71), `FF FF`. A slot record, big-endian 16-bit fields:

| Offset | Field | Unit / values |
|--------|-------|---------------|
| 0 | mode | 0 Charge, 1 Refresh, 2 Break-In, 3 Discharge, 4 Cycle, 5 Done, 6 Wait, 7 Error |
| 1 | battery present | 0 empty; reads 2 with a battery (treat non-zero as present) |
| 2-3 | capacity | mAh |
| 4-5 | work time | **seconds, restarts at 0 in every phase of a program** |
| 6-7 | voltage | mV |
| 8-9 | current | mA |
| 10 | state | 0 not working, 1 charging, 2 rest, 3 discharging, 4 rest, 5 done, 6 done. Seen: 4 in the rest after a discharge, 5 at the end of Refresh, 6 at the end of Discharge |
| 11 | temperature | raw - 40 = °C |
| 12 | cycle count | |
| 13-14 | internal resistance | mOhm |
| 15-16 | reserved | |

**Version query** `0F 03 57 00 57 FF FF`. The reply is 24 bytes and starts with `F0`, not `0F`. The reply holds the device id as ASCII hex (`NC2500`), the firmware
version and the serial. Other identity strings seen: `AA/AAA CHARGER`, `SkyRC Technology Co.,Ltd`.

**Set slot** (start a mode on one slot):

`0F 0D 05 <slot 0-3> <mode> <v1 hi lo> <v2 hi lo> <v3 hi lo> <cycles> 00 00 <chk> FF FF`

with `chk` = sum of bytes 2..13. Mode numbers are as in the table above (0-4). Slot byte 4 means all slots.

| Value | Meaning | Used by |
|-------|---------|---------|
| v1 | charge current, mA | Charge, Refresh, Cycle |
| v2 | discharge current, mA | Refresh, Discharge, Cycle |
| v3 | rated capacity, mAh | Break-In |
| cycles | number of cycles | Cycle |

Limits: charge 200-2500 mA, discharge 100-1000 mA, capacity 500-3500 mAh (all in steps of 100), cycles 1-12.

**Stop.** The vendor app has no stop command, but a set-slot with mode 5 (Done) and all values zero ends a
slot's program: `0F 0D 05 <slot 0-3> 05 00 00 00 00 00 00 00 00 00 <chk> FF FF`. By the next status reply
the slot reports mode 5 and 0 mA, and its work time restarts; the capacity returns to 0 a few seconds later. The
state byte keeps its previous value. A normal set-slot starts the slot again.

**System settings**, read with `0F 03 0B 00 0B FF FF`. The reply is 13 bytes, for example
`0F 09 0B 04 05 03 84 37 94 1E 84 FF FF`:

| Byte | Example | Meaning | How sure |
|------|---------|---------|----------|
| 3 | `04` | probably "all slots", as in set-slot | guess |
| 4 | `05` | delta-V, mV: the voltage drop that counts as full (5 mV) | inferred: SkyRC's NC2200 uses 5 mV |
| 5-6 | `03 84` | discharge cut-off, mV (0.90 V) | matches a measured discharge |
| 7 | `37` | temperature limit, °C (55) | bottom of the 55-65 °C range in the NC2500 Pro manual |
| 8 | `94` | highest charge voltage, in 10 mV (1.48 V) | matches a published review |
| 9 | `1E` | trickle current, mA (30) | inferred: the Pro manual gives 30-99 mA or off |

Cmd `0A` sets them. That is decoded from the app but has never been tried, and the component doesn't do it. The app also has
firmware-update commands, which this project deliberately never uses.

The charger doesn't reply to a set-slot; the next status
shows the result.

## 2. Program sequencing
Observed phases (state byte in brackets):

- **Charge**: charging (1) until the charger's own 300-minute timer, or full.
- **Discharge**: discharging (3) at the set current until the cut-off voltage (0.90 V in the tested run), then
  done (6). The slot does not charge afterwards.
- **Refresh**: charge (1) 5 h, rest (2) 1 h, discharge (3), rest (4) 1 h, charge (1) 5 h, done (5).
- **Break-In** (rated capacity C): charging (1) at C/10 for 960 min, rest 60 min, discharging (3) at C/5 to the
  cut-off, rest 60 min, charging (1) at C/10 for 960 min, done. The charge current can be below the 200 mA set-slot
  minimum (50 mA at C = 500 mAh).
- **Cycle** (N cycles): charging (1), rest 60 min, discharging (3), rest 60 min, N times, then a final charging (1)
  and done. A charge ends on its own (on healthy cells at 103-109 % of the discharge before) or at the
  300-minute timer.

For Break-In and Cycle the rest and done codes weren't logged: the component names 2 and 4 both Resting, and 5 and
6 both Done.

The work time restarts at 0 at each phase change, and the mode byte stays the same for the whole program.
Progress estimates therefore have to track the phase themselves (see `../home-assistant/progress-estimates-package.yaml`).

## 3. What has been checked
- **Over the wire** (Dec 2026): status, version, system settings, stop, and starting Charge.
- **Over Bluetooth**, with the same messages: complete Refresh, Break-In, Discharge and Cycle programs.
- **Never tried**: changing the system settings.

The processor's own firmware can't be read out: the chip is read-protected.
