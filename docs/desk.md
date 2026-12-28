# Baywatch Desk (Linak desk hub)

A second, separate firmware in this repository (`apps/desk/`) for a classic
ESP32 that holds the **only** Bluetooth LE connection to a Linak standing
desk (IKEA IDASEN and other Linak DPG desks) and shares it with every phone
in the house:

- the real desk height, live, in cm, on a web page served by the ESP32
  (`http://baywatch-desk.local/`), and on an optional small OLED;
- move to a height, Stop, sit/stand presets;
- optionally, the desk in Apple Home / Google Home / Home Assistant through
  Matter over Wi-Fi (see [Matter](#matter)).

Why a separate board, NimBLE, POST-only actions:
{doc}`decisions/0018-desk-hub-on-a-separate-esp32`.

```{warning}
The desk protocol is **unofficial and reverse-engineered**. It was checked
against the source of
[krzmaz/LinakDeskEsp32Controller](https://github.com/krzmaz/LinakDeskEsp32Controller)
and [rhyst/linak-controller](https://github.com/rhyst/linak-controller)
(both MIT; thank you), not against Linak documentation. The desk's own
collision detection stays in charge. This firmware adds **no** collision
detection.
```

## Hardware

| Part | Notes |
|---|---|
| ESP32 board | Any classic ESP32 (ESP32-D0WD class), 4 MB flash, no PSRAM needed. Within Bluetooth range of the desk (aim for a few metres). |
| SSD1306 128×64 OLED (optional) | I2C, SDA 21 / SCL 22, address 0x3C (Kconfig `DESK_OLED_*`) |
| USB power | Always on. Pulling the power mid-move stops the desk: the desk stops by itself about a second after the target writes stop. |

The BOOT button (GPIO 0) is the factory reset: hold it for 8 s
(`DESK_RESET_HOLD_S`). It stops the desk, erases the desk choice, bonds,
presets and calibration (and Matter fabrics), and restarts. It never moves
the desk.

## Build, flash, presets

```bash
just desk-build                 # preset "lite": BLE + Wi-Fi + web page + mDNS
just desk-build oled            # plus the OLED
just desk-build-matter          # Matter variant (just desk-build matter)
just desk-flash /dev/cu.usbserial-XXXX [presets...]
just desk-monitor /dev/cu.usbserial-XXXX [presets...]
just desk-clean
```

Each combination builds into its own directory (`apps/desk/build`,
`build-oled`, `build-matter`, ...); pass the same presets to `desk-flash`.
The plain build uses `espressif/idf:v5.5.5`; Matter uses the esp-matter
image pinned by digest in the `Justfile`. The camera keeps v5.3.2.

**Make sure you flash the right board.** The camera and the desk hub are
both ESP32 boards on a USB serial port. Before flashing, `uvx esptool -p
PORT flash-id` shows the MAC; the desk image would replace the camera
firmware.

### Feature switches

All in `apps/desk/main/Kconfig.projbuild` (menu **Baywatch Desk**):

| Switch | lite | oled | matter | What |
|---|---|---|---|---|
| `DESK_WEB` | y | y | y | The page and JSON API on port 80. On in every preset. |
| `DESK_MDNS` | y | y | y | `baywatch-desk.local` |
| `DESK_OLED` | n | y | n | SSD1306 display |
| `DESK_MATTER` | n | n | y | Matter over Wi-Fi |
| `DESK_MATTER_CM_AS_LUX` | | | n | Extra Light Sensor endpoint with cm as fake lux |
| `DESK_BOOT_RESET` | y | y | y | Hold BOOT for a factory reset |

Presets combine: `just desk-build matter oled`.

### Options

| Option | Default | Meaning |
|---|---|---|
| `DESK_MIN_MM` / `DESK_MAX_MM` | 680 / 1200 | Every target is clamped to this range (mm above the floor). Conservative: inside an IDASEN's own ~620-1270 mm. **Set them for your desk.** |
| `DESK_SIT_MM` / `DESK_STAND_MM` | 720 / 1100 | Presets until one is saved from the page |
| `DESK_BASE_MM` | 0 | Height at the desk's lowest point; 0 = read it from the desk |
| `DESK_FALLBACK_BASE_MM` | 620 | Used when the desk does not report its base height |
| `DESK_MOVE_TIMEOUT_S` | 30 | Any move ends after this long |
| `DESK_RESEND_MS` | 300 | Target rewrite period (reference projects: 200 and 400 ms) |
| `DESK_HOSTNAME` | `baywatch-desk` | mDNS name (the camera is `baywatch`) |
| `DESK_AP_PASSWORD` | `standingdesk` | Fallback access point `BAYWATCH-DESK-XXXX` |
| `DESK_HTTP_CLIENTS` | 7 | Open HTTP connections at most (LRU purge) |

## Setup

1. **Wi-Fi.** The desk joins the network in `apps/desk/sdkconfig.local`
   (git-ignored; copy `sdkconfig.local.example`). If that file does not
   exist, `just desk-build` reads the camera's `sdkconfig.local` instead,
   without copying it. With neither, the hub starts its own access point
   `BAYWATCH-DESK-XXXX` (192.168.4.1). Changing credentials needs
   `just desk-clean`.
2. **Choose the desk.** Open `http://baywatch-desk.local/`. With no desk
   chosen, the hub scans for 6 s at boot; **Presets, desk and calibration →
   Scan for desks** scans again. Desks are found by the Linak control
   service in the advertisement, or by a name starting with `Desk` (an
   IDASEN advertises only its name, measured below). Pick yours (check the
   name on the desk's label if a neighbour's desk is in range).
3. **Pair.** The first connection needs the desk's **pairing button**: press
   it when the page says *pairing* (30 s window). The bond is stored in NVS
   and reused. If the desk forgets the bond, the hub deletes its side and
   asks for the button again.
4. **Calibrate** (optional). Measure the desk top with a tape measure, enter
   the value in cm and press **Calibrate**. The hub stores
   `base = measured − raw height` in NVS and reconnects to apply it.
   Calibrating 0 clears it.

## How a move works

1. `POST /move` clamps the target to the limits and posts it to the desk
   task's mailbox. If no desk is connected the request fails with 409:
   **nothing waits for a connection.**
2. The desk task writes *wake* (`FE 00`) and *stop* (`FF 00`) to the
   control characteristic, then the raw target to the reference input, and
   rewrites the target every 300 ms. The desk drives there itself.
3. Every height notification goes through the safety checks in
   `components/linak/linak_move.c` (host tested):

| Stop when | Default |
|---|---|
| The target is reached (or passed) | within 5 mm |
| Speed is 0 short of the target, after the start-up grace period (the desk stopped: e.g. its collision detection) | grace 1 s |
| It moves the wrong way (speed sign after the grace period, or 10 mm the wrong way at any time) | |
| No height notification arrives | 1 s |
| The move takes too long | 30 s |
| Stop is pressed (has priority over anything queued) | |

4. Stop writes `FF 00` to the control characteristic and `01 80` (0x8001)
   to the reference input.
5. If the BLE link drops, the move is abandoned and never resumed, not
   after reconnecting and not after a reboot. The desk stops by itself
   within about a second once the target writes stop.
6. Nothing ever starts a move at boot, on reconnect, or from a stored value.
   If someone uses the desk's own buttons, the hub only reports the height.
   A new target replaces the old one.

## Web API

Everything that moves or changes the desk is **POST with
`Content-Type: application/json`**. Other content types get 415, GET gets
405. There are no CORS headers.

| Method, path | Body | Purpose |
|---|---|---|
| GET `/` | | The page |
| GET `/status` | | JSON below |
| POST `/move` | `{"height_mm":1050}` or `{"preset":"stand"}` | Move (clamped). 409 if no desk is connected. |
| POST `/stop` | `{}` (ignored) | Stop now |
| POST `/presets` | `{"save":"sit"}` | Save the current height as sit or stand |
| POST `/calibrate` | `{"height_mm":742}`, `{"height_mm":0}` clears | Tape-measure calibration (desk connected and still) |
| GET `/scan` | | Desks found by the last scan |
| POST `/scan` | `{}` | Scan for 6 s |
| POST `/desk` | `{"addr":"aa:bb:cc:dd:ee:ff"}` from `/scan`, `{"addr":""}` forgets | Choose the desk |

`GET /status`:

```json
{"connected":true,"state":"connected","height_mm":1072,"speed":0.0,
 "moving":false,"target_mm":null,"last_stop":"reached",
 "limits":{"min_mm":680,"max_mm":1200},"presets":{"sit_mm":720,"stand_mm":1100},
 "base_mm":620,"base_source":"desk",
 "desk":{"chosen":true,"addr":"..","name":"Desk 1234"},"scanning":false,
 "error":"","matter":false,"wifi":{"mode":"sta","ssid":"..","ip":".."},
 "uptime_s":3804,"free_heap":115376,"min_free_heap":94812,"largest_block":106496}
```

`height_mm` is `null` whenever the desk is not connected: the page shows
**desk disconnected**, never a stale height. `state` is one of `no_desk`,
`disconnected`, `connecting`, `pairing`, `setup`, `connected`. `speed` is in
mm/s (negative = down). `last_stop` is one of `none`, `reached`,
`stalled`, `wrong_way`, `no_notify`, `timeout`, `user`, `disconnected`,
`already_there`, `no_height`. `base_source` is `desk`, `nvs` (calibrated),
`kconfig` or `fallback`.

The page polls `/status` every 500 ms while the desk moves (or a scan runs)
and every 2 s otherwise.

## Security

- **No login.** Anyone on the Wi-Fi can move the desk. Keep the hub on your
  home network; **never** forward it to the internet.
- Actions are JSON POSTs with no CORS headers, so a link, an image tag or a
  form on another web page cannot move the desk. Checked on hardware: GET
  /move → 405, `text/plain` and form POSTs → 415, CORS preflight → 405, no
  `Access-Control-*` header on any response.
- The Matter variant uses **development test certificates** (Espressif's
  test DAC and the default passcode). Fine for a home; not a certified
  product.
- **In Matter the desk looks like a blind.** Leave it out of "close all
  blinds" and similar scenes, and out of automations: "close" means
  *lowest*.

## Matter

Milestone 2, `just desk-build-matter`. Window Covering (lift) endpoint.
Matter lift is 0 % = fully open and 100 % = fully closed, so the highest
limit is 0 % and the lowest 100 %; an app that shows "% open" rises with
the desk. UpOrOpen, DownOrClose, GoToLiftPercentage and StopMotion go
through the same mailbox and safety code. Results, commissioning and the
size study: see the Matter section added with milestone 2.

## Resources (lite preset)

| Resource | Value | Source |
|---|---|---|
| App image | 1,022,736 B (`baywatch-desk.bin`), 53 % of a 1,920 KB slot | build, ESP-IDF v5.5.5 |
| App image, oled preset | 1,044,224 B | build |
| Free heap after boot | 111,424-111,528 B, largest block 106,496 B | measured 2026-12-28 |
| Free heap after 63 min, 20 parallel requests | 115,376 B now, 94,812 B lowest | measured 2026-12-28 |
| Tasks | `desk` (prio 6, 4 KB), NimBLE host, httpd (6 KB), `button` (2.5 KB), `display` (3 KB, OLED only) | code |
| Sockets (`LWIP_MAX_SOCKETS=16`) | httpd listen + control 2, clients up to 7, mDNS 2 (IPv4 + IPv6) = 11; 5 spare (Matter needs ~3) | code |
| BLE | 1 connection (central), up to 3 bonds | code |

### Flash (4 MB)

| Partition | Offset | Size |
|---|---|---|
| `nvs` | 0x9000 | 48 KB (settings, bonds; Matter needs the room) |
| `otadata` | 0x15000 | 8 KB |
| `phy_init` | 0x17000 | 4 KB |
| `ota_0` | 0x20000 | 1,920 KB |
| `ota_1` | 0x200000 | 1,920 KB |

Two app slots keep updates over Wi-Fi possible later. The choice against
one large slot was made from the measured Matter image size (Matter
section).

### NVS (namespace `desk`)

| Key | What |
|---|---|
| `addr`, `atype`, `name` | Chosen desk (address, public/random as advertised, name) |
| `sit`, `stand` | Presets, mm |
| `base` | Calibrated base height, 0.1 mm |
| NimBLE store (`nimble_bond`) | Bonds |

## What was verified on hardware

On 2026-12-28 the lite build ran on an ESP32-D0WDQ6 rev 1.0 (4 MB, no
PSRAM; the owner's M5Cam board, used as a test bench):

- Flashing with `esptool` (hashes verified), boot, Wi-Fi join, mDNS
  (`baywatch-desk.local` resolves).
- Page and API from another machine on the LAN: GET `/` 200 (8.2 KB),
  `/status`, `/scan`. The POST, content-type and CORS checks in
  [Security](#security). Stop answered 200. 20 parallel `/status` requests:
  20 × 200.
- BLE scan: one Linak desk, `Desk XXXX`, found **by name only** (it does not
  advertise the control service UUID), random address type, −87 dBm.

**Not verified yet:** connecting, pairing, height, any move, Stop mid-move,
power loss mid-move, Wi-Fi and BLE drops, two phones at once, the OLED, and
Matter. These are on the owner's checklist.
