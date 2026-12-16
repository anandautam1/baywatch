# LIFX lights

Baywatch finds the LIFX lights on the home network and controls them
directly from the ESP32. It uses the **LIFX LAN protocol** (UDP port 56700),
so it needs no cloud, account or app. The page shows every light with an
on/off switch and a brightness slider. A routine can switch picked lights on
when the bay sees movement and off again after a quiet period. Why it is
built this way: {doc}`decisions/0017-lifx-lan-control`.

## How it works

```
 ESP32 (lights task, 1 UDP socket)                 LIFX bulbs
   GetService ──broadcast 255.255.255.255:56700──▶  every bulb
   ◀── StateService (MAC = target, UDP port) ─────  each bulb
   LightGet ──unicast──▶                             one bulb
   ◀── LightState (hue, sat, brightness, kelvin, power, label)
   SetPower / SetColor (fade) ──unicast──▶           one bulb
```

- **Discovery:** a burst of 3 `GetService` broadcasts (at 0, 0.5 and 1.5 s),
  at boot, every minute, and on *Rescan*. A single broadcast reached only
  5 of about 10 bulbs over Wi-Fi; the burst found 8 (see Evidence).
- **State:** every known light gets a `LightGet` every 5 s. A light that has
  not answered for 30 s is shown offline. It stays in the list, so a bulb
  switched off at the wall comes back by itself.
- **Control:** `LightSetPower` with a fade (`BAYWATCH_LIFX_FADE_MS`, 1 s),
  and `LightSetColor` for brightness, keeping the light's hue, saturation and
  kelvin.
- **Replies:** every packet carries a random 32-bit `source`. Replies with
  another source (answers to the LIFX app, for example) are ignored.
- Up to 16 lights (`LIFX_MAX_LIGHTS`).

Packet building and parsing live in `components/lifx` (no ESP-IDF, host
tests built from packets captured from a real bulb). The socket task is
`main/lights.c`.

## Routine: movement switches lights on

| Setting | Default | Meaning |
|---|---|---|
| enabled | off | the routine runs |
| picked lights | none | the "routine" tick box on each light |
| only when dark | on | only if the bay's mean luma is below 60 of 255 |
| off after | 5 min | quiet time before the routine switches its lights off |

- It reacts to **confirmed** motion (2 frames in a row), not to the
  single-frame LED trigger, so a glitch never switches a lamp.
- It switches on only picked lights that are online and **off**. It never
  takes over a light someone switched on, and it switches off only the
  lights it switched on itself.
- Using a light's switch or slider on the page hands that light back to you:
  the routine will not switch it off.
- After the routine switches lights on or off, the motion detector
  re-learns its background (6 s warm-up), so its own light change is not
  logged as movement.
- Settings and picked lights are saved in NVS and survive a reboot.

The bay's brightness is the mean luma of the motion thumbnail. It is shown
next to "only when dark" and in `/status` as `motion.luma`. The threshold
of 60 is a first guess and has not been calibrated against a dark garage
yet.

## Endpoints

See {doc}`web-api`: `/lights`, `/lights/set`, `/lights/scan`,
`/lights/routine`.

## Security

The LIFX LAN protocol has no authentication. Anything on the home network
can already control the bulbs, and Baywatch's endpoints add no new access
beyond that. Do not expose Baywatch to the internet.

## Evidence (2026-12-10, owner's home network)

- Laptop, read-only Python discovery: 9 devices answered the first time, 7
  the second time. Different bulbs were missing each time, so some bulbs
  answer intermittently.
- ESP32, single broadcast: 5 lights. With the 3-broadcast burst: 8 lights in
  10 s, all reporting their state. That includes one the laptop never saw.
- Control: `power=1` and `brightness=100` sent to a light already on at
  100 % returned `{"ok":true}`, and the light stayed on at 100 % (no visible
  change, on purpose). Switching a light off and on by hand from the page
  is for the owner to check.
- Free RAM after boot: 67.7 KB, down from ~75 KB (lights task stack 4 KB,
  queue, registry).
