# 0008: Wi-Fi credentials only in git-ignored `sdkconfig.local`

- **Status:** accepted
- **Date:** 2026-12-10

## Context
The firmware needs Wi-Fi credentials at build time; the repository is public.

## Decision
Credentials go in `sdkconfig.local`, which is in `.gitignore`. The `Justfile`
adds it to `SDKCONFIG_DEFAULTS` only when it exists. `sdkconfig.local.example`
shows the format. Without credentials the camera starts its own access point,
so CI and fresh clones need no secrets. Before each commit, the staged diff
is scanned for the real SSID.

## Alternatives considered
- Provisioning over BLE or a captive portal: better for end users, more
  code and RAM; possible later.
- Secrets in CI: not needed, since CI only builds.

## Consequences
Each developer keeps their own `sdkconfig.local`; changing it needs
`rm -f sdkconfig` before building.

## Evidence
`git check-ignore -v sdkconfig.local` confirms it is ignored; no commit
contains the credentials.
