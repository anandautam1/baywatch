# 0001: Native ESP-IDF, built in Docker, flashed from the host

- **Status:** accepted
- **Date:** 2026-12-10

## Context
The project follows the layout of the sibling project
[t-2can-idf](https://github.com/anandautam1/t-2can-idf): ESP-IDF, `just`,
Docker, GoogleTest host tests, CI with a firmware build matrix. The developer
machine is a Mac; Docker Desktop on macOS cannot pass USB devices into
containers.

## Decision
- Native ESP-IDF (not Arduino), pinned image `espressif/idf:v5.3.2`, the same
  image locally and in CI.
- `just build` runs `idf.py` in Docker; `just flash` and `just monitor` run on
  the host through `uvx esptool` and `uvx esp-idf-monitor`.
- Component dependencies (`esp32-camera ^2.0.15`, `mdns ^1.4.0`) come from the
  ESP component registry; `dependencies.lock` is committed.

## Alternatives considered
- Arduino / PlatformIO: quicker start, but weaker control over memory and
  sdkconfig, which matter on a no-PSRAM board.
- Flashing from Docker: does not work on macOS Docker Desktop.
- Moving image tag (`release-v5.3`): builds could change under us; pinned instead.

## Consequences
Anyone with Docker, `just` and `uv` can build and flash without installing
ESP-IDF. Upgrading ESP-IDF is one line in the `Justfile` and `ci.yml`.

## Evidence
First build succeeded in Docker; flashing with `esptool` v5 verified the hash
of every partition.
