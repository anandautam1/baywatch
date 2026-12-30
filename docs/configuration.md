# Configuration

This page covers the camera. The desk hub (`apps/desk`) has its own options:
{doc}`desk`.

Options live in `main/Kconfig.projbuild` (`just menuconfig` → **Baywatch**).
Defaults for the build are in `sdkconfig.defaults`; per-machine overrides,
including Wi-Fi credentials, go in the git-ignored `sdkconfig.local`. Both are
only read when `sdkconfig` is created, so run `rm -f sdkconfig` after
changing them.

## Baywatch options

| Option | Default | Meaning |
|---|---|---|
| `BAYWATCH_STA_SSID` / `_PASSWORD` | empty | Network to join; empty means access point only |
| `BAYWATCH_AP_PASSWORD` | `garagebay` | Access point password (8+ chars, empty for open) |
| `BAYWATCH_HOSTNAME` | `baywatch` | mDNS name |
| `BAYWATCH_FRAME_*` | `VGA` | Resolution; above VGA needs PSRAM ({doc}`decisions/0006-resolution`) |
| `BAYWATCH_JPEG_QUALITY` | 12 | 4-63, lower is sharper and larger |
| `BAYWATCH_LED_GPIO` | 14 | Status LED pin, -1 for none |
| `BAYWATCH_LED_ACTIVE_LOW` | n | LED lit when the pin is low |
| `BAYWATCH_LED_HOLD_MS` | 2000 | Keep blinking after the last movement |
| `BAYWATCH_LIFX` | y | Discover and control LIFX lights ({doc}`lights`) |
| `BAYWATCH_LIFX_FADE_MS` | 1000 | Fade time for on/off |
| `BAYWATCH_LED_FINDER` | n | Diagnostic: all free GPIOs are the LED; when still they flash 1..8 times to identify the pin |
| `BAYWATCH_MOTION_PIXEL_THRESHOLD` | 25 | Per-pixel change that counts |
| `BAYWATCH_MOTION_AREA_PERMILLE` | 30 | Changed share that counts as motion (3 %) |
| `BAYWATCH_MOTION_LEARN_SHIFT` | 3 | Background adapts by 1/2^n per frame |
| `BAYWATCH_MOTION_INTERVAL_MS` | 100 | Pause between motion checks (one check every ~300 ms at VGA) |

## Notable ESP-IDF settings (`sdkconfig.defaults`)

| Setting | Why |
|---|---|
| `CONFIG_PARTITION_TABLE_SINGLE_APP_LARGE=y` | The app is ~0.95 MB; the default 1 MB app partition is too tight |
| `CONFIG_SPIRAM=n` | The original M5Cam has no PSRAM ({doc}`decisions/0003-psram-off-by-default`) |
| `CONFIG_LWIP_MAX_SOCKETS=16` | Default 10 ran out with one browser open ({doc}`decisions/0007-socket-budget`) |
| `CONFIG_OV2640_SUPPORT=y`, others `n` | Smaller image |

## Runtime settings (NVS)

| Key (namespace `baywatch`) | Set by |
|---|---|
| `vflip`, `hmirror` | `/orientation` or the Flip / Mirror buttons |
| `lx_en`, `lx_dark`, `lx_off` | lights routine: enabled, only when dark, off after (s) |
| `lx_pick` | MACs of the lights picked for the routine (blob, 6 bytes each) |
