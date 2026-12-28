# Overview

## What Baywatch is

A camera on the garage wall that you can watch from any browser on your
network, and that tells you when something moves in the bay.

| Feature | Status |
|---|---|
| Live MJPEG view, snapshots | ✅ |
| Movement alarm on the page, in the serial log, and on the camera's LED | ✅ |
| Log of recent movements (`/status`) | ✅ |
| Home Wi-Fi or its own `BAYWATCH-XXXX` access point, `baywatch.local` | ✅ |
| Flip / mirror, saved on the device | ✅ |
| Door open/closed sensing, opening the door, Apple Home | 🗺️ planned, see {doc}`roadmap` |

## What it is not

- **Not a lifeguard or pool project.** The name is a pun on *garage bay*.
- **Not a cloud camera.** No account, no app, nothing leaves your network.
- **Not a security system.** Motion detection is a convenience alarm with no
  recording or notifications yet.

## Constraints that shape everything

The target board, an original M5Stack M5Cam, is small:

- ESP32-D0WDQ6 rev 1.0, **520 KB SRAM, no PSRAM**, 4 MB flash
- OV2640 camera with a **fixed-focus** lens
- Docker Desktop on macOS cannot pass USB into containers

Most decisions in {doc}`decisions/index` follow from the RAM limit. Measured
on the board: with Wi-Fi, both HTTP servers and mDNS running, about 135 KB
of internal RAM is left for the camera frame buffer and everything else
(118 KB free with a 15 KB QVGA buffer, 77 KB free with a 61 KB VGA buffer).

## Repository layout

```
main/                    app: camera bring-up, Wi-Fi, web server, motion task, LED
  web/index.html         the bay page (embedded in the firmware)
components/motion/       motion detector (plain C, no ESP-IDF dependency)
components/m5cam_board/  M5Cam pin maps (plain C, no ESP-IDF dependency)
components/lifx/         LIFX LAN protocol (plain C)
components/linak/        Linak desk protocol and move safety (plain C, desk hub only)
apps/desk/               Baywatch Desk: separate firmware for a second ESP32 (docs/desk.md)
tests/host/              GoogleTest unit tests for both components
ci/sdkconfig.psram       config overlay for PSRAM boards
docs/                    this site (Sphinx + MyST)
.github/workflows/       CI (tests, firmware, docs) and GitHub Pages
.claude/skills/          project skills for AI assistants
```
