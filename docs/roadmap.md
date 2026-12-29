# Roadmap

- [x] Live view, snapshots, movement alarm, event log
- [x] Home Wi-Fi or own access point, mDNS
- [x] VGA by default, configurable resolution
- [x] Flip / mirror saved in NVS
- [x] Status LED blinks on the first frame of movement (seen by eye with the LED finder build)
- [x] CI, branch protection, docs site
- [x] LIFX lights: discovery, control from the page, movement routine ({doc}`lights`)
- [x] **Baywatch Desk** milestone 1: Linak desk hub on a second ESP32, BLE + web page ({doc}`desk`); boots and serves the page on hardware, desk moves not yet tried
- [x] **Baywatch Desk** milestone 2: Matter over Wi-Fi (Window Covering), see {doc}`desk`; builds, boots and advertises on hardware, commissioning not yet tried
- [x] **Baywatch Desk updates over Wi-Fi**: `just desk-ota`, password, rollback ({doc}`desk`); verified on hardware
- [x] **Baywatch Desk page**: drawn room, 24-hour log, one screen, 11 KB ({doc}`research/desk-ui`); moves the desk from a phone, Stop on the real desk not yet reported
- [ ] **Updates over Wi-Fi (OTA)** for the camera: two-slot partition table, password-protected
      `POST /update`, rollback; see {doc}`research/ota-over-wifi`
- [ ] **Door state**: magnetic reed switch, open/closed on the page
- [ ] **Door control**: relay across the opener's wall-button terminals
- [ ] **Apple Home**: HomeKit or Matter accessory, see
      {doc}`research/matter-homekit-garage` and
      {doc}`decisions/0013-garage-control-on-a-separate-board`

## Open questions

| Question | Blocks |
|---|---|
| HomeKit, Matter, or both? | door controller firmware |
| Opener is a Gliderol Glidermatic GTS: does shorting its wall-button terminals run the door (measure first)? | relay wiring |
| Which ESP32-C6 board (candidate: M5Stack NanoC6 + Unit Relay), reed switch | hardware |
| OTA: switch the partition table (one last USB flash, keeps NVS)? Password-protected push upload first? | OTA firmware |
| Which lights should the routine switch, and is "dark below 60" right for the garage at night? | routine defaults |
| Desk hub: pair with the desk button, check height against a tape measure, Stop mid-move, power loss mid-move, Wi-Fi/BLE drops, two phones, free heap after an hour (checklist in the PR) | trusting desk moves |
| Desk hub, Matter: pair with a phone or hub, every command, free heap with a fabric and the desk connected (about 34-39 KB free before pairing) | trusting Matter on a classic ESP32 vs an S3 |
| Desk hub: which ESP32 board stays near the desk, and are 680-1200 mm the right limits for this desk? | `DESK_MIN_MM` / `DESK_MAX_MM` |
| LED finder: how many flashes does the LED give when the bay is still (1 = GPIO 2 … 8 = GPIO 33)? | `BAYWATCH_LED_GPIO` default |
