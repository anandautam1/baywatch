# Study: software updates over Wi-Fi (OTA)

- **Date:** 2026-12-10
- **Board:** M5Cam, ESP32-D0WDQ6 rev 1.0, 4 MB flash, no PSRAM
- **Outcome:** recommendation below; not implemented, not tried on hardware

## Question
Can Baywatch take new firmware over Wi-Fi instead of USB, given how little
RAM is left ({doc}`../resources`)?

## Background
ESP-IDF OTA writes the new image into a second app partition while the old
one keeps running, then switches a pointer in an `otadata` partition and
reboots ([ESP-IDF OTA](https://docs.espressif.com/projects/esp-idf/en/v5.3.2/esp32/api-reference/system/ota.html)).
That needs two app slots of at least the image size. Today the table is
`SINGLE_APP_LARGE`: one 1,500 KB slot, no `otadata`.

## Flash: not a squeeze

The app is 953,696 B (default) and 1,017,552 B (PSRAM build), CI run
[48487383560](https://github.com/anandautam1/baywatch/actions/runs/48487383560).

| Layout | Slot size | Default app uses | Verdict |
|---|---|---|---|
| ESP-IDF `TWO_OTA` (factory + 2 × 1 MB) | 1,024 KB | 91 % (PSRAM build 97 %) | too tight |
| Custom, below | 1,920 KB | 49 % (PSRAM build 52 %) | fits, room to grow |

Proposed `partitions.csv` (keeps `nvs` at the same offset and size, so the
saved flip/mirror settings survive the change):

```
# Name,   Type, SubType, Offset,   Size
nvs,      data, nvs,     0x9000,   0x6000
otadata,  data, ota,     0xF000,   0x2000
phy_init, data, phy,     0x11000,  0x1000
ota_0,    app,  ota_0,   0x20000,  0x1E0000
ota_1,    app,  ota_1,   0x200000, 0x1E0000
```

It ends at 0x3E0000, leaving 128 KB free (for example a core dump
partition). App slots must start on a 64 KB boundary, hence the gap before
0x20000. Changing the partition table needs **one last USB flash** of
bootloader, table and app; after that, updates go over Wi-Fi.

## RAM: depends on how the image arrives

| Way in | Extra RAM while updating | Extra flash | Socket | Fit |
|---|---|---|---|---|
| **Push**: `POST /update` on the existing port 80 server, written to flash in chunks with `esp_ota_write` | receive buffer (4 KB suggested) + OTA handle, a few hundred bytes | small (`app_update` component) | one of the 6 page sockets | ✅ fits in the ~72 KB largest block |
| **Pull over HTTPS**: `esp_https_ota` downloads from a URL (GitHub release, laptop) | mbedTLS session; ESP-IDF's default 16 KB in + 4 KB out record buffers plus handshake, tens of KB | TLS stack + certificate bundle, ~100 KB or more | 1 of the 2 spare | ⚠️ only with the camera stopped; not measured |
| Pull over plain HTTP | as push | small | 1 spare | ✅, but anyone on the path can swap the image |

The RAM figures for the TLS row are ESP-IDF defaults and general mbedTLS
behaviour, not measured on this board.

### Stop the camera first
Stopping the stream and motion task and calling `esp_camera_deinit()` before
the first write frees the 61 KB VGA frame buffer and the motion buffers
(about 80 KB in all, {doc}`../resources`). It also avoids a second risk:
writing flash stalls the flash cache, and interrupt handlers that are not in
IRAM wait, which could overrun the camera's DMA (`EV-EOF-OVF`, seen before
under RAM pressure). The device reboots at the end anyway.

## Safety

| Risk | Mitigation |
|---|---|
| A bad image bricks the camera on the wall | `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`: the new image boots as *pending verify*; it marks itself valid only after Wi-Fi and the web server are up, otherwise the bootloader rolls back on the next reset |
| Anyone on the network can upload firmware | an update password in git-ignored `sdkconfig.local` ({doc}`../decisions/0008-secrets-in-sdkconfig-local`), checked before the first write |
| Wrong board or wrong project image | `esp_ota_get_partition_description` / image header check: project name `baywatch`, chip `esp32` |
| Power loss mid-update | harmless: the old slot stays active until `esp_ota_set_boot_partition` |
| Signed images | `CONFIG_SECURE_SIGNED_APPS_NO_SECURE_BOOT` (ECDSA, works on chip rev 1.0 without enabling secure boot); optional, adds a key to manage |

The IRAM headroom (27 KB, 79 % used) is not touched by the OTA API itself;
the flash write routines are already in IRAM.

## Recommendation
1. Switch to the two-slot table above (last USB flash).
2. Add `POST /update` on port 80 with a password, the camera stopped during
   the write, and rollback enabled. Upload from a laptop with
   `curl --data-binary @build/baywatch.bin`; a file picker on the bay page
   can come later.
3. Leave HTTPS pull for later; measure TLS RAM with the camera stopped
   before relying on it.

## Not verified
Nothing here has been built or flashed. To confirm on hardware: free heap
during an upload, time to write ~950 KB, rollback after a deliberately bad
image, and that the camera restarts cleanly after a cancelled update.
