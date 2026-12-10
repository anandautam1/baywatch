# Roadmap

- [x] Live view, snapshots, movement alarm, event log
- [x] Home Wi-Fi or own access point, mDNS
- [x] VGA by default, configurable resolution
- [x] Flip / mirror saved in NVS
- [x] Status LED blinks on movement (pin to be confirmed by eye)
- [x] CI, branch protection, docs site
- [ ] **Door state**: magnetic reed switch, open/closed on the page
- [ ] **Door control**: relay across the opener's wall-button terminals
- [ ] **Apple Home**: HomeKit or Matter accessory, see
      {doc}`research/matter-homekit-garage` and
      {doc}`decisions/0013-garage-control-on-a-separate-board`

## Open questions

| Question | Blocks |
|---|---|
| HomeKit, Matter, or both? | door controller firmware |
| Garage opener brand and model (does shorting the button work?) | relay wiring |
| Which ESP32-C6 board, relay and reed switch to buy | hardware |
| Does the GPIO 14 LED exist and light on this board? | LED polarity default |
