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
| `DESK_OTA` | y | y | y | Updates over Wi-Fi (`POST /update`, needs a password) |
| `DESK_LED` | n | n | n | Heartbeat LED, preset `led` |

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
   A new target replaces the old one. **A moving desk is never given a
   different target:** the hub stops it, waits until it has rested 600 ms, and
   starts again towards the newest target (about 1 s in all). Recorded on the
   test desk, 2026-12-30: when the target changed mid-move, the desk stopped by
   itself, ignored every target after that, and the move ended as `no_notify`.
   A start right after a stop waits for the same rest. Verified on the test
   desk the same day: sent to 120 cm, changed to 75.3 cm while rising at 89 cm,
   it stopped, started down about 1.3 s later and reached the target.

## Web API

Everything that moves or changes the desk is **POST with
`Content-Type: application/json`**. Other content types get 415, GET gets
405. There are no CORS headers.

| Method, path | Body | Purpose |
|---|---|---|
| GET `/` | | The page, gzipped (`curl --compressed`), with an `ETag` |
| GET `/status` | | JSON below |
| GET `/log` | | The last 24 hours, below |
| POST `/move` | `{"height_mm":1050}` or `{"preset":"stand"}` | Move (clamped). 409 if no desk is connected, during an update, or if sent before a Stop (below). |
| POST `/stop` | `{}` | Stop now, even with an empty or broken body |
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
`disconnected`, `connecting`, `pairing`, `setup`, `connected`. `speed` is the
desk's own number / 100 (negative = down). That is mm/s on some desks; the test
desk says 62 while its height changes by 37.7 mm/s (28 readings, down,
2026-12-30). Do not plan with it: the page learns the factor from the heights. `last_stop` is one of `none`, `reached`,
`stalled`, `wrong_way`, `no_notify`, `timeout`, `user`, `disconnected`,
`already_there`, `no_height`. `base_source` is `desk`, `nvs` (calibrated),
`kconfig` or `fallback`.

The page polls `/status` every 300 ms while the desk moves (or a scan runs)
and every 2 s otherwise.

**Command numbers (optional).** `/move` and `/stop` accept `"c"` (a random id
per page) and `"n"` (a counter). A move numbered before that page's last Stop
gets 409 `stopped`, so a Go that arrives late cannot start the desk
({doc}`decisions/0019-desk-page-gzipped-numbered-commands`).

`GET /log`: `{"low":true,"since_s":3120,"slots":"--sst…"}`. `slots` has 144
letters, one per 10 minutes, oldest first: `s` sitting height, `t` standing
height, `-` no data. `low` is `null` until a height was seen. It is kept in RAM
and starts empty after a restart. It knows the desk's height, not whether
anybody is there.

A client that goes silent in the middle of a request is dropped after 3 s,
because the one web server task also serves everybody else's Stop.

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

Milestone 2: `just desk-build matter` (or `just desk-build-matter`), then
`just desk-flash PORT matter`. The web page stays on: the same page and API
at `http://baywatch-desk.local/`, next to Matter.

### What the desk looks like in Matter

One **Window Covering** endpoint (endpoint 1), features *Lift* and
*Position Aware Lift*. Matter lift is 0 % = fully open and 100 % = fully
closed, so the **highest limit is 0 % and the lowest 100 %**: an app that
shows "% open" rises with the desk.

| Matter | Desk |
|---|---|
| UpOrOpen | move to `DESK_MAX_MM` |
| DownOrClose | move to `DESK_MIN_MM` |
| GoToLiftPercentage | move to that point between the limits |
| StopMotion | stop (priority over anything queued) |
| CurrentPositionLiftPercent100ths | height, updated at most every 500 ms while moving |
| OperationalStatus | opening (up) / closing (down) while moving, also when the desk's own buttons move it |
| TargetPositionLiftPercent100ths | set to the current position when a move ends |

All four commands go through `desk_move_mm` / `desk_stop`, the same mailbox
and move safety as the page. With no desk connected a move command answers
**Failure** and nothing is queued. Attribute writes, values restored from
flash and subscription restores never move the desk: the attribute callback
ignores everything. Identify does nothing to the desk.

`DESK_MATTER_CM_AS_LUX` (off by default) adds a Light Sensor endpoint whose
MeasuredValue is `10000 × log10(cm) + 1`, so a controller shows the height
in cm as lux (72 cm = 72 lux): handy for automations that only see sensors.

### Commissioning

On-network only. The Matter build is given the same Wi-Fi as the lite
build: `just desk-build matter` writes `CONFIG_DEFAULT_WIFI_SSID` and
`_PASSWORD` from `sdkconfig.local` into `build-matter/wifi.matter.conf`
(git-ignored). The board joins the network at boot and advertises itself
as commissionable (`_matterc._udp`). Bluetooth commissioning (CHIPoBLE) is
off, so NimBLE stays the desk's alone.

The serial log prints the pairing codes at boot:

```text
SetupQRCode: [MT:...]
Manual pairing code: [34970112332]
```

These are the **development test** values (passcode 20202021,
discriminator 3840) with Espressif's test certificates: a controller shows
"uncertified device", and anyone on the network who knows the code can pair
while the window is open. Not for production. Add it in the Home app (or
Google Home, Home Assistant) with "More options" / the manual code.

**Factory reset**: hold BOOT for `DESK_RESET_HOLD_S` (8 s). It stops the
desk first, removes the Matter fabrics, erases NVS (desk choice, presets,
bonds) and restarts. It never moves the desk.

### Matter options

| `sdkconfig.matter` | Why |
|---|---|
| `ENABLE_CHIPOBLE=n` | On-network commissioning; BLE is the desk's |
| `USE_MINIMAL_MDNS=n` | Full mDNS component, shared with `baywatch-desk.local` |
| `ENABLE_CHIP_SHELL=n`, `ENABLE_OTA_REQUESTOR=n` | Smaller image and less RAM |
| `ESP_WIFI_SOFTAP_SUPPORT=y` | Kept (the light example turns it off) |
| `ESP_MATTER_MAX_DYNAMIC_ENDPOINT_COUNT=3` | Root, Window Covering, optional Light Sensor |
| `SUPPORT_*_CLUSTER=n` | The light example's list, except Window Covering |

### Size and RAM (measured)

| | lite | matter |
|---|---|---|
| App image (`idf.py size`) | 1,022,627 B | 1,519,807 B |
| Share of a 1,920 KB slot | 53 % | 77 % (447 KB free) |
| Static DRAM (`.data` + `.bss`) | 47,012 B | 91,336 B |
| IRAM | 122,491 B (93.5 %) | 122,943 B (93.8 %) |
| Free heap after boot | 111,424 B | 38,676 B (largest block 36,864 B) |
| Free heap 80 s after boot (`/status`) | | 45,048 B, lowest 33,660 B |

Build: esp-matter `669d4a9` (release/v1.5), ESP-IDF v5.5.5, Docker image
`espressif/esp-matter@sha256:754b91c1…`. Heap measured 2026-12-29 on the
ESP32-D0WDQ6 test board, with Wi-Fi joined and **no fabric and no desk
connected**.

**Decision: two app slots, not one large one.** The Matter image uses
77 % of a 1,920 KB slot, so updates over Wi-Fi stay possible for both
builds and the partition table is the same for both (switching between lite
and Matter needs no erase).

**RAM is the limit, not flash.** About 34-39 KB stays free with no fabric.
A commissioned fabric, CASE sessions and subscriptions from a controller
need more; whether a classic ESP32 stays stable with a fabric and a desk
connected is not measured yet. If it is not, use an **ESP32-S3** (512 KB
SRAM, same code: the project is kept portable) rather than cutting
features.

### Building the Matter variant

- The esp-matter image is about 24 GB unpacked. The Matter C++ build uses
  about 1 GB per compile job: `just desk-build matter` limits the container
  to 4 CPUs so an 8 GB Docker VM does not run out of memory.
- HOME (component and pip caches) is in `build-matter/.home` on the host,
  not in the Docker VM's disk.
- Matter has its own `dependencies.matter.lock`, so the lite lock stays
  unchanged.
- CI builds it in a separate job (`desk-matter`) that is **not** part of
  CI OK: the image is close to what a hosted runner has free.

## Updates over Wi-Fi

`CONFIG_DESK_OTA` (on in every preset). Set a password of 8+ characters in
`sdkconfig.local` (`CONFIG_DESK_OTA_PASSWORD`, git-ignored), flash once by
USB, then update from the laptop:

```bash
just desk-ota baywatch-desk.local matter led   # same presets as desk-build
```

It builds, then sends `build-*/baywatch-desk.bin` as
`POST /update` (`application/octet-stream`, password in the
`X-OTA-Password` header, read from a temporary file in the build directory,
never on the command line). If macOS Local Network privacy blocks the
terminal, it retries from a Docker container.

- The image streams in 4 KB chunks into the app slot that is **not**
  running; `esp_ota_end` checks it (header, chip, SHA-256) before the boot
  slot is switched. A cut-off upload or bad image leaves the old firmware
  running.
- **Rollback**: the bootloader (`BOOTLOADER_APP_ROLLBACK_ENABLE`) boots the
  new image once. It confirms itself once Wi-Fi has been up for 5 s; if
  that does not happen within 90 s it marks itself invalid and the board
  goes back to the previous firmware.
- **Desk safety**: the desk is stopped first; an update is refused while it
  is moving (409), and `desk_move_mm` refuses moves while an upload runs
  (the web server is busy with it, so the page's STOP could not get
  through). Matter StopMotion still works.
- Wrong or missing password: 401 after a 1 s delay. No password set: 403.
- `/status` → `firmware`: version, build time, running slot (`ota_0` /
  `ota_1`), LED on or off.

Both builds share one partition table, so an update can switch between
lite and Matter. Rollback needs the bootloader built with it, so boards
flashed before this change need one USB flash.

**Verified 2026-12-29** on the test board: USB flash of `matter` (slot
`ota_0`), then `just desk-ota baywatch-desk.local matter led` from the
laptop: 1.5 MB uploaded straight from the terminal, rebooted into `ota_1`
with the LED on, still there after the 90 s rollback window (confirmed),
free heap 38,004 B, lowest 22,848 B during the update. Wrong password: 401,
firmware unchanged. A second update (LED period 1 s → 0.5 s) went into
`ota_0` and was still running 16 min later. `desk-build` now regenerates
the build's `sdkconfig` when a defaults or preset file is newer (ESP-IDF
otherwise keeps the old values). On 2026-12-29 two more updates in a row
(LED 500 → 400 → 500 ms), each built and sent with `just desk-ota`:
`ota_1` then `ota_0`, new build time each time, both still running after
the 90 s rollback window.

On 2026-12-30: half an image sent, then silence. The hub gave up and answered
others again after 17.5 s, same firmware, no restart, desk still. The next
update worked. Not tried yet: a forced rollback.

**Build time.** A changed setting rewrites `sdkconfig.h`, which nearly
every file includes, so a Matter build recompiled everything: about 12 min.
`desk-build` now runs the compilers through ccache (`apps/desk/tools/ccache`,
a wrapper named like the ESP32 compiler, so the Matter SDK's own gn build
uses it too; cache in `apps/desk/.ccache`). Measured: a real setting change
(LED period) rebuilt in 347 s with 99.7 % cache hits, and build + upload
took 259-288 s. What is left is ccache preprocessing every file through
Docker's file sharing. Settings meant to be tweaked often belong on the
page instead.

**Profiling a build.** `DESK_PROFILE=1 just desk-ota HOST matter` (or
`desk-build`) reconfigures with CMake's profiler (`tools/profile/cmake`
wraps `cmake` for the configure call), then `tools/build-trace.py` merges the
CMake trace, both ninja logs (ESP-IDF + esp_matter, and the Matter SDK's gn
build) and the outer phases into `build-*/build-trace.json` for
<https://ui.perfetto.dev>, and prints a summary. Measured 2026-12-29, Matter
without LED, fresh build directory, cache mostly cold for that directory:

| Phase | Wall |
|---|---|
| CMake configure (mostly `idf_build_process`: components, Kconfig) | 33 s |
| ninja, ESP-IDF + esp_matter: 1,457 steps, 4,410 s CPU at ×5.4 | 821 s |
| … of which the Matter SDK (gn) step: 1,062 steps, ×5.9 | 376 s |
| Upload over Wi-Fi | 31 s |

CPU by part: Matter SDK 37 %, rest of ESP-IDF 32 %, esp_matter 17 %, link
3 %, NimBLE 3 %. Slowest single file: the Matter SDK's
`cluster-objects.cpp` (104 s). Each preset has its own build directory, and
its path is part of every compile command, so presets do not share cache
entries: the first build of a preset is a full one, later setting changes
within it hit the cache.

### Fast tuning (`tune.conf`)

Values meant to be changed often live in `apps/desk/tune.conf`, not in
Kconfig. A Kconfig value is in `sdkconfig.h`, which nearly every file
(about 2,500 with the Matter SDK) includes, so changing one makes ninja
re-run every compile: about 6 min with ccache, 12-14 min without.
`tune.conf` becomes `build-*/tune/desk_tune.h` in a build step (not at
configure time), rewritten only when it changes, and only the file that
uses a value includes it.

| Change | Compiles | Build + Wi-Fi upload |
|---|---|---|
| Kconfig value, no cache | ~2,500 | 12-14 min |
| Kconfig value, ccache | ~2,500 (cache hits) | ~6 min |
| `tune.conf` value | 2 + link | 103-118 s (measured 2026-12-29) |

Of the fast case, about 30 s is the upload and most of the rest is linking
the Matter image. Bazel would not change this: it caches by input content,
and every file that includes a changed header is a new input.

Only one build may use a build directory at a time: `desk-build` takes a
lock (`build-*/.lock`). Two builds at once corrupt objects ("malformed
archive"); a build stopped midway can leave a broken object behind, then
delete that build directory. `/status` → `firmware.sha` (ELF SHA-256,
changes on every link) and `led_period_ms` tell builds apart; `built` only
changes when `esp_app_desc.c` is recompiled.

### Heartbeat LED

Preset `led` (`CONFIG_DESK_LED`): blinks once per `LED_PERIOD_MS`
(`tune.conf`) on every pin in `DESK_LED_GPIOS`. The owner's M5Cam LED pin is not
pinned down (decision 0012), so the preset blinks all its free pins (2, 4,
12, 13, 14, 16, 32, 33). Whether the LED is visibly blinking was not seen
yet.

## The page on the board

Measured 2026-12-30, `matter led` build on the test board with a desk
connected (76.5 cm, not moved), from a Mac on the same Wi-Fi:

| | |
|---|---|
| Page | 9,124 B gzipped, first load 153-289 ms; reload 304 with no body. One-screen version: 10,038 B, 188 ms. With dials and loading shapes: 11,657 B |
| App image | 1,536,624 B, 22 % of the slot free |
| Load: 5 clients for 25 s | 349 of 349 requests answered, median 111 ms, 95 % under 314 ms; one-screen version 372 of 372, 105 ms, 294 ms |
| Others wait behind a silent client | 5.7 s (14.9 s before the fix) |
| Free heap | about 37 KB idle |

**Lowest free heap** since start, after 5 clients polling and then 5 browser
pages, one restart per number:

| Build | Lowest free heap |
|---|---|
| Before the new page | 18.1, 15.3, 16.6 KB |
| New page, 32 Wi-Fi buffers | **1.8**, 12.4, 18.7 KB (and 4.3 KB in a mixed run) |
| New page, 12 Wi-Fi buffers | 14.9, 14.7, 10.4, 12.8 KB; one-screen version 12.7 KB |

The dips vary too much between runs to blame one change. The likely cause is
Wi-Fi packets piling up while the radio is shared with Bluetooth, so the
Matter build now limits them. Four runs without a deep dip are encouraging,
not proof: watch `min_free_heap` in `/status`.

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

On 2026-12-29 the Matter build ran on the same board:

- Boot, Wi-Fi join with the default station config, pairing codes printed,
  commissioning window open on the network (`_matterc._udp` seen).
- Web page in Matter mode: GET `/` 200, `/status` with `"matter":true`,
  `baywatch-desk.local` resolves and `_http._tcp` "Baywatch Desk" is
  advertised next to Matter's own mDNS host.
- BLE desk scan still works with Matter running (1 desk found).
- Free heap in [Size and RAM](#size-and-ram-measured).

**Not verified yet:** connecting, pairing, height, any move, Stop mid-move,
power loss mid-move, Wi-Fi and BLE drops, two phones at once, the OLED, and
**Matter commissioning** and every Matter command: `chip-tool` in the
esp-matter image is IPv6-only and Docker on macOS has no IPv6 route to the
LAN, so it could not reach the board. These are on the owner's checklist.
