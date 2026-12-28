# Resource budget

Everything the firmware uses on the M5Cam (ESP32-D0WDQ6 rev 1.0, 4 MB flash,
520 KB SRAM, no PSRAM), in one place. Each number says where it comes from:

- **measured**: from a boot log or tool on the board under test ({doc}`hardware`)
- **CI**: from `idf.py size` in CI run
  [48487383560](https://github.com/anandautam1/baywatch/actions/runs/48487383560)
  (commit `f038754`, ESP-IDF v5.3.2)
- **code**: read from the source or config, not measured

Update this page when a change adds a task, a buffer, a socket, a pin or a
partition.

## Summary

| Resource | Used | Total | Headroom | Tightest? |
|---|---|---|---|---|
| Heap at runtime (VGA) | — | — | ~77 KB free, largest block 72 KB (measured) | **yes** |
| IRAM | 103,815 B (79 %) | 131,072 B | 27 KB (CI) | yes, 92 % on the PSRAM build |
| Static DRAM | 57,800 B (32 %) | 180,736 B | rest becomes heap (CI) | |
| App partition | 953,696 B (62 %) | 1,536,000 B | 582 KB (CI) | |
| Flash chip | ~1.5 MB partitioned | 4 MB | ~2.4 MB not partitioned (code) | no |
| Sockets | up to 15 | 16 | 1 (code) | when browsers stay connected |
| Free GPIOs | LED on 14 | 4, 12, 13, 14 | 4, 12, 13 (code) | |

## Flash

### Partition table (`CONFIG_PARTITION_TABLE_SINGLE_APP_LARGE`)

| Partition | Offset | Size | Holds |
|---|---|---|---|
| bootloader | 0x1000 | < 28 KB | second-stage bootloader |
| partition table | 0x8000 | 4 KB | |
| `nvs` | 0x9000 | 24 KB | Wi-Fi calibration and state, Baywatch `vflip` / `hmirror` |
| `phy_init` | 0xF000 | 4 KB | RF calibration data |
| `factory` | 0x10000 | 1,500 KB (0x177000) | the app |
| *(unused)* | 0x187000 | ~2.4 MB | nothing |

Source: ESP-IDF `partitions_singleapp_large.csv`; the 0x177000 app size is
confirmed by the CI log. There is **one** app slot, so there is no
over-the-air update today: see {doc}`research/ota-over-wifi`.

### App image (CI)

| Build | `baywatch.bin` | Share of 1,500 KB slot | Flash code | Flash data (rodata) |
|---|---|---|---|---|
| default (no PSRAM) | 953,696 B (0xE8D60) | 62 % | 678,654 B | 145,832 B |
| psram (`ci/sdkconfig.psram`) | 1,017,552 B (0xF86D0) | 66 % | 707,765 B | 163,528 B |

The bay page (`main/web/index.html`) is embedded in flash data.

## Internal RAM

The ESP32's 520 KB SRAM is split into IRAM (code that must run while flash
is busy, plus interrupt handlers), static DRAM (globals) and the heap.

### Static (CI, default build)

| Region | Used | Size | Free |
|---|---|---|---|
| IRAM | 103,815 B (79.2 %) | 131,072 B | 27,257 B |
| DRAM (`.data` + `.bss`) | 57,800 B (32 %) | 180,736 B | 122,936 B, given to the heap |

The PSRAM build uses 120,739 B of IRAM (92 %): PSRAM support puts its cache
handling in IRAM. Anything that adds IRAM code (interrupt handlers marked
`IRAM_ATTR`, flash-safe code) competes for the last 27 KB.

### Heap at runtime

Boot log line `free RAM: … (largest block …)` after Wi-Fi, mDNS, both HTTP
servers and the motion task are up (measured, {doc}`research/resolution`):

| Frame size | Free | Largest block |
|---|---|---|
| QVGA 320×240 | ~118 KB | |
| VGA 640×480 (default) | ~77 KB | 72 KB |
| SVGA 800×600 | 43 KB at boot, 24 KB later | stream stalls |

### Who uses the heap

| User | Size | Source | Notes |
|---|---|---|---|
| Camera JPEG frame buffer | 61,440 B at VGA (15,360 B at QVGA) | code + boot log | `width × height / 5`, one buffer, DMA-capable RAM |
| Camera DMA descriptors and driver state | a few KB | not measured | esp32-camera |
| Motion thumbnail (80 × 60 RGB565) | 9,600 B | code (`watch.c`) | allocated on the first frame |
| Motion background + grey image | 9.6 KB | code (`motion.c`, `watch.c`) | static `s_gray` is in `.bss` |
| `baywatch` motion task stack | 6,144 B | code (`watch.c`) | |
| `led` task stack | 2,560 B | code (`led.c`) | |
| `lights` task stack | 4,096 B | code (`lights.c`) | LIFX discovery, polling, routine |
| httpd port 80 task stack | 4,096 B | code (`HTTPD_DEFAULT_CONFIG`) | |
| httpd port 81 task stack | 4,096 B | code | |
| Per open socket (lwIP PCB + buffers) | a few hundred B to ~2 KB | not measured | grows with traffic |
| Wi-Fi driver, lwIP, event loop, mDNS, timers, `main` | the rest | not measured separately | the largest user after the frame buffer |

The difference between QVGA and VGA free heap (~41 KB) matches the frame
buffer difference (46,080 B) to within the noise of the other allocations.

**The desk hub** is a separate firmware on its own board ({doc}`desk`, resource table there).
`components/linak` is in the camera's component list, but nothing in the
camera references it: on 2026-12-28 the camera image was 965,360 B with and
without it, identical except the 69 bytes of build date and checksum.

**What does not fit**: SVGA (96 KB frame buffer) and a second frame buffer
(no double buffering), TLS servers alongside the camera, and Matter
(about 195 KB RAM; {doc}`research/matter-homekit-garage`).

## CPU and tasks (code)

| Task | Priority | Core | Stack | Work |
|---|---|---|---|---|
| `baywatch` (motion) | 4 | 1 | 6,144 B | one frame every ~300 ms at VGA: JPEG decode at 1/8, grey, compare |
| `led` | 6 | any | 2,560 B | sleeps until notified |
| `lights` | 3 | any | 4,096 B | LIFX UDP: discovery, polling, commands, routine ({doc}`lights`) |
| httpd :80 | 5 | any | 4,096 B | page, `/status`, `/capture.jpg`, `/orientation` |
| httpd :81 | 5 | any | 4,096 B | `/stream`, yields one tick per frame |
| Wi-Fi, lwIP, event loop | ESP-IDF defaults | 0 mostly | ESP-IDF defaults | |

CPU at 240 MHz. Load per task has not been measured. The camera and the
frame buffer are shared through one mutex ({doc}`architecture`), so the
stream (~6 fps at VGA, measured) and motion checks take turns.

## Network sockets (code)

`CONFIG_LWIP_MAX_SOCKETS=16` ({doc}`decisions/0007-socket-budget`):

| User | Sockets |
|---|---|
| httpd :80 listen + control | 2 |
| httpd :81 listen + control | 2 |
| mDNS | 1 |
| Page clients (port 80, LRU purge) | up to 6 |
| Stream clients (port 81, LRU purge) | up to 3 |
| LIFX UDP (`lights` task) | 1 |
| **Spare** | **1** |

## GPIO (code, {doc}`hardware`)

| GPIO | Used by |
|---|---|
| 5, 15, 18, 19, 21, 22, 23, 25, 26, 27, 34, 35, 36, 39, and 17 (no-PSRAM maps) or 32 (PSRAM maps) | camera |
| 1, 3 | USB serial |
| 14 | status LED (`BAYWATCH_LED_GPIO`) |
| 13 | free, Grove port; candidate for a relay |
| 4 / 12 | free, Grove port (model B / model A); 12 is a strapping pin |
| 0, 2 | free with boot caveats |

## NVS (code)

| Namespace | Keys |
|---|---|
| `baywatch` | `vflip`, `hmirror`, `lx_en`, `lx_dark`, `lx_off`, `lx_pick` (LIFX routine) |
| ESP-IDF Wi-Fi (`nvs.net80211`) | Wi-Fi state, written by the driver |
