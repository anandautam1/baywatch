# Study: garage door control on iPhone (Matter vs HomeKit)

- **Date:** 2026-12-10
- **Outcome:** {doc}`../decisions/0013-garage-control-on-a-separate-board` (proposed)

## Question
How can Baywatch work smoothly with an iPhone (Apple Home) and also open and
close the garage door, ideally over Matter?

## Findings

### Apple Home and Matter garage doors
- Matter 1.5 added a *closure* device type covering garage doors, gates and
  blinds ([Matter for garage doors](https://oakviewgaragedoors.ca/matter-protocol-for-garage-doors-whats-coming-and-when/)).
- Matter garage controllers certified before 1.5 appear in Apple Home as a
  **switch**, without a garage-door tile or open/closed state
  ([2026 buyer's guide](https://smartifiers.com/articles/smart-garage-door-controllers-2026-buyers-guide/)).
- No confirmation was found that Apple Home supports Matter closures yet.
  Home Assistant added them in 2026.12
  ([Matter Alpha](https://www.matteralpha.com/news/home-assistant-2026-12-expands-matter-support-to-garage-doors-and-gates)).
- HomeKit (Apple's own accessory protocol) has a native garage door opener
  service with open/closed/obstructed states and Siri support.

### Can the M5Cam run Matter too?
- Espressif's light example uses about **195 KB RAM and 1.48 MB flash**
  ([ESP-Matter optimizations](https://docs.espressif.com/projects/esp-matter/en/latest/esp32/optimizations.html)).
- Baywatch at VGA leaves about 72 KB free. Matter and the camera do not fit
  together on this board.

### Hardware for door control
- [M5Stack Unit Relay (U023)](https://docs.m5stack.com/en/products/sku/U023):
  one SPDT relay, 3 A at 30 V DC / 220 V AC, driven by one GPIO over Grove.
- The opener's wall-button terminals take a relay contact (normally open +
  common, pulsed ~0.5 s). **Newer openers with digital wall buttons** (for
  example Chamberlain/LiftMaster Security+ 2.0) do not respond to a short;
  they need the maker's dry-contact adapter or a wired remote.
- A magnetic reed switch gives the real door state.
- M5Camera Grove port: IO13 + IO12 (model A) or IO13 + IO4 (model B) per
  M5Stack docs ([M5Camera](https://docs.m5stack.com/en/unit/m5camera));
  IO12 is a boot strapping pin.

## Options

| | HomeKit | Matter |
|---|---|---|
| Garage tile with open/closed | ✅ | ❌ switch, for now |
| "Hey Siri, open the garage" | ✅ | as a switch |
| Authentication before opening from the lock screen | ✅ | ❌ |
| Door-opened alerts (reed switch) | ✅ | ✅ contact sensor |
| Motion from the camera | ✅ | ✅ occupancy sensor |
| Google / Alexa | ❌ | ✅ |
| Hobby use | free for noncommercial use | test certificates; Apple Home warns "uncertified" |

Live video in the Home app is out of reach on both: the M5Cam produces MJPEG,
and Apple's camera support needs H.264. A bridge (Home Assistant, Scrypted)
could convert it.

## Update 2026-12-10: "M5Cam + one Unit Relay, done?"

The owner's opener is a **Gliderol Glidermatic GTS**. A separate study of
that opener (Claude Doc *Glidermatic GTS → Matter over Wi-Fi (ESP32)*,
2026-12-07) proposes a board that pulses the GTS wall-button input for
500 ms and reads a reed switch, exposed as two Matter endpoints: an On/Off
Plug-in Unit as a momentary "Garage Button" and a Contact Sensor as
"Garage Door". It is an untested sketch: not compiled against esp-matter.

### What a Unit Relay on the M5Cam gives

| Goal | Unit Relay on the M5Cam Grove port (IO13) | Separate Matter board |
|---|---|---|
| Open/close from the Baywatch web page | ✅ firmware change only | ✅ |
| Matter / Apple Home tile | ❌ does not fit in RAM (see above) | ✅ |
| Real open/closed state | needs a reed switch on IO4 (model B) or IO12 (model A, strapping pin) | ✅ reed on its own pin |
| Camera keeps working | ✅ relay costs one GPIO and a few bytes | ✅ untouched |

So the relay alone adds **web-page control**, not Matter. A Matter device
needs its own chip.

### All-M5Stack Matter option
- [M5Stack NanoC6](https://docs.m5stack.com/en/core/NanoC6): ESP32-C6FH4,
  4 MB flash, Wi-Fi 6, BLE, Thread, one Grove port (GND, 5 V, G1, G2).
  Matches the ESP32-C6 in
  {doc}`../decisions/0013-garage-control-on-a-separate-board`.
- Unit Relay on one Grove signal pin, reed switch on the other (needs a
  Grove splitter or hand wiring; not tried).
- 4 MB flash is tight for two OTA slots of a Matter image (esp-matter's
  light example is about 1.48 MB); not measured for this firmware.
- The ESP32-S3 + PhotoMOS design in the GTS study is the alternative:
  silent, isolated, 8 MB flash, but a custom board.

### "Lock / unlock"
A garage opener input is a toggle: open, stop, close, from the same pulse.
Matter has no garage-door type that Apple Home renders yet, so vendors show
garage controllers as an on/off switch with a separate contact sensor
([Matter Alpha](https://www.matteralpha.com/news/ThirdReality-Smart-Garage-Door-Opener-is-available-for-preorder),
[Konnected](https://support.konnected.io/matter-gdo-white)). Presenting it
as a Matter **Door Lock** would get Apple's unlock confirmation, but the
lock state would lie whenever the opener's obstruction reversal or a wall
press moves the door; not recommended without the reed switch driving the
state.

### Not verified
Nothing here was tried on hardware. GTS wall-button terminals, voltage and
whether a dry-contact short runs the door are still to be measured.

## Recommendation
A separate ESP32-C6 "Baywatch Door" board with relay and reed switch,
exposed through HomeKit first (best iPhone experience), Matter later or in
addition. The camera stays a camera and feeds motion to the door board.

## Open questions
HomeKit, Matter or both; opener make and model; which ESP32-C6 board.
