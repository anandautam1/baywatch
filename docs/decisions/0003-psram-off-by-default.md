# 0003: PSRAM off by default, PSRAM build as a CI variant

- **Status:** accepted
- **Date:** 2026-12-10

## Context
The first build enabled PSRAM with `CONFIG_SPIRAM_IGNORE_NOTFOUND`, so it
would boot on any board. On the development board (no PSRAM) that printed red
errors at every boot (`PSRAM ID read error`, `Bailing out`) and Wi-Fi warnings
about buffer types.

## Decision
`CONFIG_SPIRAM=n` in `sdkconfig.defaults`. PSRAM boards use the overlay
`ci/sdkconfig.psram` (`just build-psram`), and CI builds both variants.

## Alternatives considered
- Keep PSRAM on with "ignore not found": works, but every boot looks broken.

## Consequences
Clean boot logs on the common board; every pin map still works without
PSRAM, at up to VGA. PSRAM boards get larger frames and double buffering.

## Evidence
After the change, boot logs show no errors and the app is about 60 KB smaller.
