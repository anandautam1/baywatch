# Getting started

## Tools

| Tool | Why |
|---|---|
| [Docker](https://docs.docker.com/get-docker/) | builds the firmware in `espressif/idf:v5.3.2`: no local toolchain |
| [just](https://just.systems) | task runner (`Justfile`) |
| [uv](https://docs.astral.sh/uv/) | runs `esptool` and the serial monitor; builds these docs |
| cmake + a C++ compiler | host unit tests |

## Build, flash, watch

```bash
just build                               # firmware
just test                                # host unit tests
just flash /dev/cu.usbserial-XXXXXXXX    # flash from the host
just monitor /dev/cu.usbserial-XXXXXXXX  # serial log (Ctrl-] to quit)
just go /dev/cu.usbserial-XXXXXXXX       # all three
just build-psram                         # variant for M5Camera boards with PSRAM
```

Flashing and the monitor run on the host because Docker Desktop on macOS has
no USB passthrough ({doc}`decisions/0001-esp-idf-in-docker`).

## Wi-Fi

Without configuration the camera starts the access point `BAYWATCH-XXXX`
(password `garagebay`) at <http://192.168.4.1/>.

To join a network, put credentials in `sdkconfig.local` (git-ignored), then
rebuild from a fresh config:

```bash
cp sdkconfig.local.example sdkconfig.local   # edit SSID and password
rm -f sdkconfig && just build
```

See {doc}`decisions/0008-secrets-in-sdkconfig-local`.

## Docs

```bash
just model       # check the SysML v2 model and redraw its diagrams (Java 21+, Graphviz)
just docs        # build this site with Python 3.15 into docs/_build/html
just docs-serve  # build and serve it on http://localhost:8000
```
