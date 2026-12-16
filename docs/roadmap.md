# Roadmap

- [x] Live view, snapshots, movement alarm, event log
- [x] Home Wi-Fi or own access point, mDNS
- [x] VGA by default, configurable resolution
- [x] Flip / mirror saved in NVS
- [x] Status LED blinks on the first frame of movement (seen by eye with the LED finder build)
- [x] CI, branch protection, docs site
- [x] LIFX lights: discovery, control from the page, movement routine ({doc}`lights`)
- [ ] **Updates over Wi-Fi (OTA)**: two-slot partition table, password-protected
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
| LED finder: how many flashes does the LED give when the bay is still (1 = GPIO 2 … 8 = GPIO 33)? | `BAYWATCH_LED_GPIO` default |
