# 0013: Garage door control on a separate board

- **Status:** proposed (waiting on the owner's choices, see {doc}`../roadmap`)
- **Date:** 2026-12-10

## Context
The goal is to open and close the garage door from an iPhone (Apple Home),
and see whether it is open. Study: {doc}`../research/matter-homekit-garage`.

## Proposal
- Keep the M5Cam as the camera.
- Add **Baywatch Door**: an ESP32-C6 board with an M5Stack Unit Relay across
  the opener's wall-button terminals and a magnetic reed switch on the door.
  It reads the camera's `/status` over Wi-Fi to expose motion too.
- Expose it to Apple Home through **HomeKit** (native garage-door tile, Siri,
  authentication before opening from the lock screen), with **Matter** as an
  option for other ecosystems.
- Firmware in this repository, built and tested in the same CI.

## Alternatives considered
- Matter on the M5Cam: Espressif's smallest Matter example uses about 195 KB
  RAM and 1.5 MB flash; the camera at VGA leaves about 72 KB.
- Matter only: Apple Home shows Matter garage controllers as switches today
  (no garage tile, no open/closed state) as far as could be found.
- Home Assistant as the bridge: easiest way to get the camera into Apple
  Home too; needs a server running.

## Safety
The opener's own obstruction sensors stay in charge. The reed switch confirms
the door moved; repeated triggers are locked out; opening needs confirmation.

## Open questions
HomeKit, Matter or both; opener model (newer Chamberlain/LiftMaster openers
need an adapter instead of a button short); hardware purchase.
