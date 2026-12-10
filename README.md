<div align="center">

# 🚧 BAYWATCH 🚧

### *Keeping an eye on your garage bay.* 🚗📹

[![CI](https://github.com/anandautam1/baywatch/actions/workflows/ci.yml/badge.svg)](https://github.com/anandautam1/baywatch/actions/workflows/ci.yml)
![ESP32](https://img.shields.io/badge/ESP32-M5Cam-ffcc00?logo=espressif&logoColor=black)
![ESP-IDF](https://img.shields.io/badge/ESP--IDF-v5.3-2b2f33)
![License](https://img.shields.io/badge/license-PolyForm%20Noncommercial-lightgrey)

`▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚`

</div>

> **No lifeguards, no beaches, no slow-motion running.** 🏃‍♂️🚫🏖️
> "Bay" as in **garage bay**: the spot where your car lives. Baywatch is a
> tiny ESP32 camera that watches it for you.

Stick an **M5Stack M5Cam** on the garage wall, power it over USB, and you get:

- 📺 **Live view** of the bay in any browser on your Wi-Fi
- 🚨 **Movement alarm**: *"MOVEMENT IN THE BAY"* flashes when something moves
  (the car rolls in, the door opens, the cat finds the bin)
- 📋 **Bay log** of recent movements, with how much of the view changed
- 💡 **Blinking LED** on the camera itself while something moves
- 📸 **Snapshots** with one click, and **flip/mirror** for however you mounted it
- 🔌 **No cloud, no app, no account.** It stays on your network.

```
          ┌──────────────── garage ────────────────┐
          │  📹 M5Cam                               │
          │    ╲                                    │      📱 💻
          │     ╲   👀                              │  ◀──── Wi-Fi ────▶ http://baywatch.local
          │      ╲                                  │
          │   ▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚   │
          │      🚗              🛠️     🧹          │
          └──────────────── bay door ──────────────┘
```

---

## 🧰 What you need

| | |
|---|---|
| 📷 **M5Stack M5Cam** | ESP32 + OV2640 camera, 4 MB flash (PSRAM optional) |
| 🔌 USB cable | power + flashing |
| 🐳 [Docker](https://docs.docker.com/get-docker/) | builds the firmware: no toolchain install |
| ⚙️ [just](https://just.systems) + [uv](https://docs.astral.sh/uv/) | task runner + `esptool` for flashing |

## 🚀 Quick start

```bash
just build                               # 🔨 firmware, in the ESP-IDF Docker image
just test                                # 🧪 host unit tests (cmake + a C++ compiler)
just flash /dev/cu.usbserial-XXXXXXXX    # ⚡ flash from your computer
just monitor /dev/cu.usbserial-XXXXXXXX  # 📜 serial log (Ctrl-] to quit)
just go /dev/cu.usbserial-XXXXXXXX       # 🏁 all of the above in one go
```

Find your port with `ls /dev/cu.usb*`. (Docker Desktop on macOS can't pass USB
into containers, so flashing and the monitor run on the host.)

You'll see this on the serial log when it's alive:

```
  //////////////////////////////////////////////
    B A Y W A T C H    [=]  garage bay camera
  //////////////////////////////////////////////
         keeping an eye on the bay door

I camera: sensor PID 0x26 on M5Cam (no PSRAM, SDA 25), VGA 640x480, JPEG quality 12
I baywatch: bay cam ready on "your-wifi": open http://192.168.x.x/
I bay: watching the bay: 80x60 thumbnails
W bay: MOVEMENT IN THE BAY! event #1, 11.9% of the view changed (light shift 4)
```

## 📶 Wi-Fi

**Out of the box** it makes its own network, **`BAYWATCH-XXXX`** (password
`garagebay`). Join it and open <http://192.168.4.1/>.

**To join your home Wi-Fi**, put the credentials in `sdkconfig.local`, which
git ignores, so your password never ends up in the repo:

```bash
cp sdkconfig.local.example sdkconfig.local   # then edit it
rm -f sdkconfig && just build                # sdkconfig.local is read on a fresh config
```

Then it's at <http://baywatch.local/> (or the IP from the serial log). If it
can't join, it falls back to its own `BAYWATCH-XXXX` network.

## 🌐 The web bits

| URL | What you get |
|---|---|
| `http://<ip>/` | 🖥️ The bay page: live view, alarm, bay log, flip/mirror |
| `http://<ip>/status` | 🧾 JSON: uptime, resolution, orientation, Wi-Fi, motion counters, recent events |
| `http://<ip>/capture.jpg` | 📸 One JPEG snapshot |
| `http://<ip>/orientation?vflip=1&hmirror=1` | 🔄 Flip / mirror (saved on the device) |
| `http://<ip>:81/stream` | 🎞️ MJPEG stream (own server, so it never blocks the page) |

## 👀 How it spots movement

```
camera ──JPEG──▶ decode at 1/8 scale ──▶ grayscale ──▶ compare with the "empty bay"
```

The motion detector (`components/motion`, plain C, unit-tested on your laptop)
is built to ignore the things that change in a garage without anything
actually happening:

- 🅿️ **Parked stuff fades in.** The background slowly adapts, so a car that
  has been parked for a minute becomes part of the "empty bay".
- 💡 **Lights don't count.** Switching on the garage light or the camera's
  auto exposure brightens *everything*. The detector subtracts that overall
  shift (the median change) first, so only *local* change counts.
- ⏱️ **Warm-up.** The first 6 s only learn the scene while the camera settles.
- ✌️ **Two frames to be sure.** Movement must show on 2 frames in a row.
- 🔄 **Flip-proof.** Flipping the image makes it re-learn instead of alarming.

Tune the thresholds in `just menuconfig` → **Baywatch** → *Motion detection*.

## 🔍 Resolution and focus

Set the resolution in `just menuconfig` → **Baywatch** → *Camera* (or in
`sdkconfig.local`, e.g. `CONFIG_BAYWATCH_FRAME_QVGA=y`). Measured on an M5Cam
without PSRAM:

| Resolution | Frame buffer | Stream | Free RAM |
|---|---|---|---|
| QVGA 320×240 | 15 KB | ~19 fps 🏎️ | ~118 KB |
| **VGA 640×480** (default) | 61 KB | ~6 fps | ~72 KB |
| SVGA 800×600 | 96 KB | stalls (frame buffer overflow) | ~24 KB |

Without PSRAM, anything above VGA runs at VGA. M5Camera boards **with** PSRAM
(`just build-psram`) go up to 1600×1200.

**Blurry?** 🤓 The OV2640 has a **fixed-focus lens**: no autofocus. Twist the
lens a little at a time while watching the live view. It may be held by a dab
of glue; break that gently first.

## 🧩 Board revisions

M5Cam revisions wire three camera pins differently (SCCB SDA 25/22, VSYNC
22/25, D0 17/32). At boot Baywatch tries each known pin map and keeps the first
that gives a valid picture, so it just works. See `components/m5cam_board`.

## 🗺️ Roadmap

- [x] Live view, snapshots, motion alarm, bay log
- [x] Home Wi-Fi or own access point, `baywatch.local`
- [x] Flip / mirror saved on the device
- [x] LED blinks on movement
- [ ] 🚪 **Door open/closed** sensing (magnetic reed switch)
- [ ] 🔘 **Open/close the garage door** from the page (M5Stack Unit Relay
      across the opener's button)
- [ ] 🏠 **Apple Home / Matter**: movement and door state as accessories

## 🗂️ Layout

```
main/                    app: camera bring-up, Wi-Fi, web server, motion task
  web/index.html         the bay page (baked into the firmware)
components/motion/       motion detector (no ESP-IDF dependency)
components/m5cam_board/  M5Cam pin maps (no ESP-IDF dependency)
tests/host/              GoogleTest unit tests for both
ci/sdkconfig.psram       config overlay for PSRAM boards
.github/workflows/ci.yml host tests + firmware build matrix
```

## 📚 Docs

The full story, every technical decision and the studies behind them live at
**<https://anandautam1.github.io/baywatch/>** (sources in [`docs/`](docs/),
built with Sphinx on Python 3.15: `just docs`). AI assistants: start with
[`AGENTS.md`](AGENTS.md).

## 🤝 Contributing

`main` is protected: every change goes through a pull request with green CI
(host tests + both firmware builds). See [CONTRIBUTING.md](CONTRIBUTING.md).

## 📜 License

[PolyForm Noncommercial 1.0.0](LICENSE.md): free for hobby, personal, research
and other noncommercial use. Want to use it commercially? Ask first.

<div align="center">

`▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚▚`

*Watching the bay so you don't have to.* 🚗💤

</div>
