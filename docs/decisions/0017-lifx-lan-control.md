# 0017: The ESP32 controls LIFX lights over the LAN protocol

- **Status:** accepted; on/off by hand and the routine not yet checked by the owner
- **Date:** 2026-12-10

## Context
The owner has LIFX lights at home and asked for the camera to discover and
control them, with the ESP32 itself in charge, and for routines (movement in
the bay switches lights on).

## Decision
- Speak the **LIFX LAN protocol** directly from the ESP32: UDP port 56700,
  little-endian 36-byte header + payload. Messages used: `GetService` (2),
  `StateService` (3), `LightGet` (101), `LightSetColor` (102),
  `LightState` (107), `LightSetPower` (117).
- Split: `components/lifx` holds the pure code (packets, light registry,
  routine logic) with host tests; `main/lights.c` holds one task that owns
  one UDP socket. The motion task and HTTP handlers post commands to its
  queue and never touch the socket.
- The routine runs **on the ESP32**, so it works with no phone or server
  running. Rules: confirmed motion only; only picked lights that are off;
  it switches off only what it switched on; manual control takes a light
  back from the routine; re-learn the background after switching.
- Discovery is a burst of 3 broadcasts, repeated every minute.
- On by default (`BAYWATCH_LIFX`), station mode only.

## Alternatives considered
- **LIFX cloud HTTP API:** needs an internet connection, a token stored on
  the device, and adds latency; the LAN protocol needs none of that.
- **Home Assistant / Homebridge doing the routine:** another always-on
  machine; the owner asked for the ESP32 to be in charge.
- **Matter for the lights:** newer LIFX bulbs support Matter, but a Matter
  controller on an ESP32 without PSRAM is far heavier than a few UDP packets.

## Consequences
- One more socket (15 of 16 used) and ~7 KB RAM.
- Turning lights on changes the picture, so the detector re-learns for 6 s
  after the routine switches. Movement in those 6 s is not logged (the
  lights are on anyway).
- No authentication, like LIFX LAN itself ({doc}`../lights`).

## Evidence
See {doc}`../lights` (Evidence). Host tests: `tests/host/test_lifx.cpp`,
built from a `StateService` and a `LightState` captured from a real bulb
(MAC and label replaced).
