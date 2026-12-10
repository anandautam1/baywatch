# 0011: Flip / mirror at runtime, saved in NVS

- **Status:** accepted
- **Date:** 2026-12-10

## Context
The picture was upside down. How the camera ends up mounted differs per
garage, and "flipped" can mean vertical, horizontal or both.

## Decision
`/orientation?vflip=&hmirror=` and Flip / Mirror buttons on the page set the
OV2640's flip and mirror, save them in NVS (namespace `baywatch`) and apply
them at every boot. Changing orientation makes the motion detector re-learn
its background (keeping the event count), so a flip is not an alarm.

## Alternatives considered
- A menuconfig option: needs a rebuild per mounting position.

## Consequences
The default is no flip until set once. The development board is set to
flip + mirror (180°).

## Evidence
Snapshot rotated 180° after the call; setting survived a reboot
(`orientation: vflip 1, mirror 1`); 0 motion events after flipping.
