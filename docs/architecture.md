# Architecture

## Boot sequence (`main/app_main.c`)

1. Banner, status LED self-test (3 blinks)
2. NVS init (erased and re-initialised if its layout changed)
3. `camera_start()`: detect the pin map, pick the frame size, load orientation
4. `wifi_start()`: join `sdkconfig.local` network or start `BAYWATCH-XXXX`; mDNS `baywatch.local`
5. `watch_start()`: motion task
6. `web_start()`: HTTP servers on ports 80 and 81

A camera failure is logged but does not stop boot: the page and `/status`
still work and report `"camera": false`.

## Tasks and data flow

```
                 ┌──────────── camera lock (mutex) ─────────────┐
OV2640 ──DMA──▶ frame buffer ──┬─▶ motion task (every ~300 ms)  │
                               │     decode 1/8 → gray → detector → LED, /status
                               ├─▶ :81 /stream  (MJPEG, sends straight from the buffer)
                               └─▶ :80 /capture.jpg
```

| Task | Priority | Role |
|---|---|---|
| `baywatch` (motion) | 4, core 1 | grabs a frame, runs the detector, records events |
| `led` | 6 | sleeps until notified; blinks at once on the first frame over the threshold ({doc}`decisions/0016-led-fast-trigger`) |
| httpd (port 80) | 5 | page, `/status`, `/capture.jpg`, `/orientation` |
| httpd (port 81) | 5 | `/stream` only, so a stream never blocks the page |

### Sharing one frame buffer

Without PSRAM there is a single frame buffer (`fb_count = 1`,
`CAMERA_GRAB_WHEN_EMPTY`). `camera_grab()` takes a mutex and
`camera_release()` gives it back, so the motion task and HTTP handlers never
hold the buffer at the same time. Handlers send straight from the buffer
instead of copying it ({doc}`decisions/0005-web-servers-and-zero-copy`); the
stream loop yields for one tick after each frame so the motion task gets a
turn.

## Memory budget (no PSRAM, VGA)

Full breakdown with sources: {doc}`resources`.

| Item | Size |
|---|---|
| JPEG frame buffer (width × height / 5) | 61 KB |
| Motion decode buffer (80 × 60 × RGB565) | 9.6 KB |
| Motion background + gray | 9.6 KB |
| Free after boot | ~77 KB (largest block 72 KB) |

## Sockets

`CONFIG_LWIP_MAX_SOCKETS=16`: 2 listen + 2 control (one per HTTP server) +
mDNS + up to 6 page clients + 3 stream clients. Both servers close their
oldest idle connection when full ({doc}`decisions/0007-socket-budget`).
