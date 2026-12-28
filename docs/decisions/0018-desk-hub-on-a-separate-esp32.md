# 0018: Baywatch Desk, a Linak desk hub on a separate classic ESP32

- **Status:** accepted. Milestone 1 (BLE, web page) runs on hardware; desk
  moves not yet tried on a desk (see {doc}`../desk`, "What was verified").
- **Date:** 2026-12-28

## Context
The owner wants a Linak standing desk (IKEA IDASEN and similar) usable from
every phone in the house: the live height in cm, move to a height, stop,
sit/stand presets, and the desk in Apple Home, Google Home and Home
Assistant. A Linak desk accepts **one** Bluetooth LE connection, so one
device has to hold it and share it.

Constraints known before starting:

- The camera (M5Cam) has about 68 KB of heap free with everything running
  ({doc}`../architecture`), and Matter alone needs about 195 KB
  ({doc}`../resources`). Bluetooth range from the garage to the desk is
  unknown.
- The protocol is unofficial. It was read from the source of two MIT-licensed
  projects, [krzmaz/LinakDeskEsp32Controller](https://github.com/krzmaz/LinakDeskEsp32Controller)
  and [rhyst/linak-controller](https://github.com/rhyst/linak-controller).
- A desk is motorised furniture that could be started from another room.

## Decision
1. **Separate firmware on a second ESP32, same repository** (`apps/desk/`,
   own ESP-IDF project). Nothing is added to the camera image: the shared
   `components/linak` is pure C that the camera never references, and the
   camera image was checked byte for byte (only the build date differs).
2. **Classic ESP32 target** (ESP32-D0WD class, 4 MB flash, no PSRAM), the
   cheapest and most common board. The code avoids target-specific APIs, so
   `idf.py set-target esp32s3` stays possible.
3. **ESP-IDF, not Arduino**: control over sdkconfig and memory; and the
   Matter path (esp-matter) is an ESP-IDF SDK.
4. **NimBLE, not Bluedroid**: central role only, one connection, about half
   of Bluedroid's RAM.
5. **One desk task owns the BLE connection.** HTTP and Matter only post a
   command to a mailbox (Stop has priority, a new target replaces the old
   one) or copy a snapshot. Same split as the LIFX lights
   ({doc}`0017-lifx-lan-control`).
6. **All move safety in `components/linak`, host tested**: clamped targets,
   stop on reached / stalled / wrong way / no notifications for 1 s / total
   timeout, abandon on disconnect, never resume, never move at boot or from
   a stored value. The desk's own collision detection stays in charge; this
   firmware does not claim any.
7. **Actions are JSON POSTs, with no CORS headers.** The camera's GET setters
   are not copied: a link or an image tag on any web page could otherwise
   move the desk. A cross-site JSON POST needs a CORS preflight, which the
   hub refuses (405).
8. **Feature switches and presets.** Kconfig switches for the web page,
   mDNS, OLED, Matter and the BOOT reset. `sdkconfig.defaults` is the
   "lite" preset (BLE + web page only); overlays in `apps/desk/presets/`
   and `sdkconfig.matter` add features: `just desk-build oled`,
   `just desk-build matter`. The web page is on in every preset.
9. **Wi-Fi as on the camera** ({doc}`0008-secrets-in-sdkconfig-local`):
   `apps/desk/sdkconfig.local`, or, if that does not exist, the camera's own
   `sdkconfig.local` (read, not copied). Fallback access point
   `BAYWATCH-DESK-XXXX`; mDNS `baywatch-desk.local` (not `baywatch.local`,
   which is the camera: two devices with one name make mDNS rename one).
10. **Matter (milestone 2) over Wi-Fi with on-network commissioning**:
    the device already knows the Wi-Fi, so CHIPoBLE is off and NimBLE
    stays the desk's alone. Window Covering (lift) endpoint, driven through
    the same mailbox and safety code. esp-matter `release/v1.5` on ESP-IDF
    v5.5.5, pinned by commit and Docker image digest. It fits: 1,519,807 B,
    77 % of a 1,920 KB slot, so **both builds keep two app slots** (updates
    over Wi-Fi later) and share one partition table. RAM is the tight part
    (about 34-39 KB free with no fabric); an ESP32-S3 is the way out if a
    commissioned board is not stable. Results: {doc}`../desk` ("Matter").

## Alternatives considered
- **Add the desk to the M5Cam image:** no RAM for Matter, unknown BLE range
  from the garage, and a desk bug could take the camera down.
- **ESP32-S3 or C6:** more RAM (C6 also has Thread), but the owner has
  classic boards; the S3 is the recommendation if Matter does not fit.
- **Bluedroid:** larger, and nothing here needs Classic Bluetooth.
- **Arduino:** Arduino's Matter library has no BLE commissioning on the
  classic ESP32; that limit does not apply to ESP-IDF, but ESP-IDF was
  chosen for the reasons above anyway.
- **GET endpoints like the camera's:** simpler `curl`, but unsafe for
  something that moves.
- **BLE commissioning for Matter:** needs NimBLE shared between Matter and
  the desk client and two connections; kept as the fallback.

## Consequences
- A second board to power near the desk (about 10 m BLE range indoors).
- Two ESP-IDF versions in one repository: the camera stays on v5.3.2, the
  desk uses v5.5.5. CI builds both.
- The desk page has no login. It must stay on the home network
  ({doc}`../desk`, "Security").

## Evidence
- Host tests `tests/host/test_linak.cpp`: packet and DPG decoding, unit
  conversion at both limits, clamping, every stop condition (GCC and clang,
  `-Werror`).
- Hardware, 2026-12-28 ({doc}`../desk`): the lite build booted on an
  ESP32-D0WDQ6, joined Wi-Fi, served the page and API (all the POST and
  CORS checks behaved as designed), and found a real Linak desk by name.
- Hardware, 2026-12-29: the Matter build booted on the same board, joined
  Wi-Fi, opened the commissioning window and kept the web page and the BLE
  scan working. Commissioning was not tried (see {doc}`../desk`).
- Camera image: 965,360 B before and after; only the 69 bytes of build date
  and checksum differ.
