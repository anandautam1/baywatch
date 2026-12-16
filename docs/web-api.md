# Web API

All endpoints are plain HTTP on the local network, without authentication.

| Method, path | Port | Response |
|---|---|---|
| `GET /` | 80 | The bay page (HTML embedded from `main/web/index.html`) |
| `GET /status` | 80 | JSON, see below |
| `GET /capture.jpg` | 80 | One JPEG frame (`Cache-Control: no-store`) |
| `GET /orientation?vflip=0\|1&hmirror=0\|1` | 80 | Sets flip/mirror, saves to NVS, returns `{"vflip":…,"hmirror":…}`; 400 if a parameter is missing |
| `GET /lights` | 80 | LIFX lights and routine as JSON, see below |
| `GET /lights/set?id=…&power=0\|1&brightness=0..100` | 80 | Switch or dim one light (either parameter or both); 400 on a bad id or value |
| `GET /lights/scan` | 80 | Start a discovery burst |
| `GET /lights/routine?enabled=0\|1&only_dark=0\|1&off_after_s=N&id=…&pick=0\|1` | 80 | Change routine settings and/or pick a light; any subset; saved in NVS |
| `GET /stream` | 81 | `multipart/x-mixed-replace` MJPEG, boundary `baywatchframe` |

## `/status`

```json
{
  "uptime_s": 76,
  "camera": true,
  "board": "M5Cam (no PSRAM, SDA 25)",
  "psram": false,
  "resolution": "VGA 640x480",
  "vflip": true,
  "hmirror": true,
  "wifi": {"mode": "sta", "ssid": "your-wifi", "ip": "192.168.x.x"},
  "free_heap": 70496,
  "motion": {
    "frames": 121,
    "events": 2,
    "permille": 0,
    "luma": 84,
    "active": false,
    "recent": [{"uptime_s": 39, "permille": 72}]
  }
}
```

`permille` is the changed share of the thumbnail in the latest frame;
`luma` is its mean brightness (0..255, the routine's light meter);
`recent` lists up to 8 events, newest first.

## `/lights`

```json
{
  "enabled": true,
  "scanned_s_ago": 17,
  "routine": {"enabled": false, "only_dark": true, "off_after_s": 300,
              "active": false, "dark": false, "luma": 84, "dark_below": 60},
  "lights": [
    {"id": "d073d5000001", "label": "Garage", "ip": "192.168.x.x", "online": true,
     "known": true, "on": true, "brightness": 100, "kelvin": 3000,
     "picked": false, "routine_on": false}
  ]
}
```

`id` is the bulb's MAC (12 hex digits). `known` is false until the bulb's
first `LightState` arrives. `routine_on` marks lights the routine switched on.
See {doc}`lights`.

## Measured performance (VGA, no PSRAM)

| Check | Result |
|---|---|
| Stream | ~6 fps (~19 fps at QVGA) |
| `/status` while a stream runs | 38 ms |
| 12 parallel `/status` + snapshots during a stream | 38 of 39 OK (1 closed by LRU purge) |
| `baywatch.local` over IPv4 | 0.2 s; tools that try IPv6 first can wait ~5 s |
