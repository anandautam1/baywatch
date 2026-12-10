# Web API

All endpoints are plain HTTP on the local network, without authentication.

| Method, path | Port | Response |
|---|---|---|
| `GET /` | 80 | The bay page (HTML embedded from `main/web/index.html`) |
| `GET /status` | 80 | JSON, see below |
| `GET /capture.jpg` | 80 | One JPEG frame (`Cache-Control: no-store`) |
| `GET /orientation?vflip=0\|1&hmirror=0\|1` | 80 | Sets flip/mirror, saves to NVS, returns `{"vflip":…,"hmirror":…}`; 400 if a parameter is missing |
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
    "active": false,
    "recent": [{"uptime_s": 39, "permille": 72}]
  }
}
```

`permille` is the changed share of the thumbnail in the latest frame;
`recent` lists up to 8 events, newest first.

## Measured performance (VGA, no PSRAM)

| Check | Result |
|---|---|
| Stream | ~6 fps (~19 fps at QVGA) |
| `/status` while a stream runs | 38 ms |
| 12 parallel `/status` + snapshots during a stream | 38 of 39 OK (1 closed by LRU purge) |
| `baywatch.local` over IPv4 | 0.2 s; tools that try IPv6 first can wait ~5 s |
