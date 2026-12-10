# 0005: Two HTTP servers, frames sent without copying

- **Status:** accepted
- **Date:** 2026-12-10

## Context
ESP-IDF's HTTP server handles one request at a time per server. An MJPEG
stream is a request that never ends. The first version copied each frame
into a heap buffer before sending, so the camera lock was not held during
network sends.

## Decision
- Port 80 serves the page, `/status`, `/capture.jpg` and `/orientation`;
  port 81 serves only `/stream`.
- Handlers send straight from the camera frame buffer while holding the
  camera lock, then yield one tick so the motion task gets the camera.

## Alternatives considered
- One server: a single stream blocks the page and `/status`.
- Copying frames: each viewer then needs a buffer as large as a frame (11 KB
  measured at VGA, more for detailed scenes), competing with the frame buffer
  for the ~70 KB left without PSRAM. The copy was removed when larger frame
  sizes were introduced; it was not measured failing at VGA.

## Consequences
While a stream runs, the motion task checks fewer frames (it waits for the
lock). The page stays responsive.

## Evidence
`/status` answered in 38 ms during a stream; 12 parallel requests during a
stream succeeded (38/39, see {doc}`0007-socket-budget`).
