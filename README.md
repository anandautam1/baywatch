# Baywatch 🛟

[![CI](https://github.com/anandautam1/baywatch/actions/workflows/ci.yml/badge.svg)](https://github.com/anandautam1/baywatch/actions/workflows/ci.yml)

An ESP32 lifeguard tower for the **M5Stack M5Cam**. It streams the camera
over Wi-Fi and keeps watch: when something moves in the "bay", it raises the
alarm (🚨 *SWIMMER SPOTTED*) on the web page and in the serial log.

Native ESP-IDF firmware, built in Docker, with host unit tests and CI.

| | |
|---|---|
| Board | M5Stack M5Cam: ESP32-D0WDQ6, 4 MB flash, OV2640 |
| Live view | MJPEG, 320×240 (640×480 on PSRAM boards), ~19 fps |
| Motion | 1/8-scale thumbnails, adaptive background, light compensation |
| Wi-Fi | your network, or its own `BAYWATCH-XXXX` access point |

## Quick start

Needs [Docker](https://docs.docker.com/get-docker/), [just](https://just.systems)
and [uv](https://docs.astral.sh/uv/) (flashing runs `esptool` through `uvx`).

```bash
just build                               # firmware, in the ESP-IDF Docker image
just test                                # host unit tests (needs cmake + a C++ compiler)
just flash /dev/cu.usbserial-XXXXXXXX    # flash from the host
just monitor /dev/cu.usbserial-XXXXXXXX  # serial log (Ctrl-] to quit)
just go /dev/cu.usbserial-XXXXXXXX       # all three in one go
```

Docker Desktop on macOS cannot pass USB devices into containers, so flashing
and the monitor run on the host. Find the port with `ls /dev/cu.usb*`.

## Wi-Fi

With no configuration the camera starts its own access point,
**`BAYWATCH-XXXX`** (password `lifeguard`); open <http://192.168.4.1/>.

To join your network instead, put the credentials in `sdkconfig.local`,
which git ignores:

```bash
cp sdkconfig.local.example sdkconfig.local   # then edit it
rm -f sdkconfig && just build                # sdkconfig.local is read on a fresh config
```

If it cannot join, the camera falls back to its own access point. On your
network it is also at <http://baywatch.local/> (mDNS). The serial log prints
its IP address at boot.

## Web

| URL | What |
|---|---|
| `http://<ip>/` | Lifeguard tower page: live view, alarm, rescue log |
| `http://<ip>/status` | JSON: uptime, Wi-Fi, motion counters, recent events |
| `http://<ip>/capture.jpg` | One JPEG snapshot |
| `http://<ip>:81/stream` | MJPEG stream (its own server, so it never blocks the page) |

## How the lifeguard watches

```
camera ──JPEG──▶ decode at 1/8 scale (40×30) ──▶ grayscale ──▶ motion_update()
```

`components/motion` (plain C, unit-tested on the host):

- **Background**: an exponential moving average per pixel, so a towel left
  on the beach fades into the background.
- **Light compensation**: the median frame-to-background difference is
  subtracted first, so auto exposure or a cloud is not a swimmer.
- **Warm-up**: the first 6 s only learn the background while the OV2640
  auto exposure settles.
- **Confirmation**: motion must show on 2 frames in a row.

Thresholds are in `idf.py menuconfig` → **Baywatch** → *Motion detection*
(`just menuconfig`).

## Board revisions

M5Cam revisions differ in three camera pins (SCCB SDA 25/22, VSYNC 22/25,
D0 17/32). At boot the firmware tries each known pin map and keeps the first
that delivers a valid JPEG; see `components/m5cam_board`. The default build
has PSRAM off (the original M5Cam has none). For M5Camera A/B boards with
PSRAM:

```bash
just build-psram   # output in build-psram/
```

## Layout

```
main/                    app: camera bring-up, Wi-Fi, web server, lifeguard task
  web/index.html         the tower page (embedded in the firmware)
components/motion/       motion detector (no ESP-IDF dependency)
components/m5cam_board/  M5Cam pin maps (no ESP-IDF dependency)
tests/host/              GoogleTest unit tests for both components
ci/sdkconfig.psram       config overlay for PSRAM boards
.github/workflows/ci.yml host tests + firmware build matrix
```

## Contributing

`main` is protected: changes go through a pull request with green CI. See
[CONTRIBUTING.md](CONTRIBUTING.md).

## License

[PolyForm Noncommercial 1.0.0](LICENSE.md): free for hobby, personal,
research and other noncommercial use. Commercial use needs separate permission.
