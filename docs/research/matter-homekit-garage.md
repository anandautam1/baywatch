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

## Recommendation
A separate ESP32-C6 "Baywatch Door" board with relay and reed switch,
exposed through HomeKit first (best iPhone experience), Matter later or in
addition. The camera stays a camera and feeds motion to the door board.

## Open questions
HomeKit, Matter or both; opener make and model; which ESP32-C6 board.
