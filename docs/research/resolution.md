# Study: how far can the resolution go?

- **Date:** 2026-12-10
- **Board:** M5Cam, ESP32-D0WDQ6, no PSRAM, OV2640, JPEG quality 12
- **Outcome:** {doc}`../decisions/0006-resolution`

## Question
QVGA looked low quality. How high can the resolution go without PSRAM while
keeping Wi-Fi, two HTTP servers and motion detection working?

## Background
esp32-camera allocates `width × height / 5` bytes per JPEG frame buffer, in
internal DMA-capable RAM when there is no PSRAM (confirmed in
`cam_hal.c`: `recv_size = width * height / 5`, and the boot log line
`Allocating 15360 Byte frame buffer` at QVGA).

| Size | Frame buffer |
|---|---|
| QVGA 320×240 | 15 KB |
| VGA 640×480 | 61 KB |
| SVGA 800×600 | 96 KB |
| XGA 1024×768 | 157 KB |

## Method
Build each size, flash, then from a laptop on the same network: read
`/status`, take a snapshot, stream for 10 s and count frames, read the serial
log for errors.

## Results

| Size | Boot | Free RAM | Stream | Snapshot | Notes |
|---|---|---|---|---|---|
| QVGA | ✅ | ~118 KB | ~19 fps (94 frames / 5 s) | 4 KB | |
| VGA | ✅ | ~72-77 KB | ~6 fps (63 frames / 10 s) | 11 KB | 6.5 fps under load |
| SVGA | ✅ | 43 KB at boot, 24 KB later | stalls | 17 KB, 800×600 | `EV-EOF-OVF`, stream gets no frames |
| XGA+ | not tried | | | | buffer larger than free RAM |

## Detours
- The first SVGA run failed with `httpd accept error 23` and was blamed on
  memory. The same error then appeared at VGA: the real cause was the socket
  limit ({doc}`../decisions/0007-socket-budget`). SVGA was retested after the
  fix and still failed, for the RAM reason above.
- Pictures were soft at every size because the fixed-focus lens was out of
  focus; resolution did not fix that, turning the lens did.

## Conclusion
VGA is the largest size without PSRAM; QVGA remains available for a smoother
stream. Boards with PSRAM can go to UXGA.
