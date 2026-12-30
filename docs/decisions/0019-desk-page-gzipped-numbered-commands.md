# 0019: Desk page gzipped into the firmware, Stop beats an earlier Go

- **Status:** accepted, running on the test board. Moves from the page work
  on a real desk; Stop in the middle of a move there is not yet recorded.
- **Date:** 2026-12-30

## Context
The desk hub gets the new page from {doc}`../research/desk-ui`. RAM is the
limit in the Matter build (about 37 KB free). Two hazards had to be solved
with it:

- Each request uses its own connection, so a Stop pressed right after Go can
  reach the hub first. The desk would then move **after** the Stop.
- The web server is one task. A client that goes silent in the middle of a
  request (a phone leaving the Wi-Fi) makes everyone else wait, Stop included.

## Decision
1. **One HTML file, trimmed and gzipped at build time**
   (`apps/desk/tools/pack_page.py`), sent as is from flash. Limit 12 KB (raised
   from 9 KB on 2026-12-30 for the one-screen layout, loading shapes, dials and
   cruise control on `−`/`+`;
   0.6 % of a 1,920 KB app slot, and no extra RAM), checked
   by the build. An `ETag` made from the firmware's hash makes a reload cost
   no body (304).
2. **Numbered commands.** Each page sends a random id `c` and a counter `n`
   with `/move` and `/stop`. The hub refuses a move numbered before that
   page's last Stop (409 `stopped`). Commands without numbers work as before.
   `/stop` stops first and reads its body after. Logic in
   `components/linak/linak_guard.c`, host tested.
3. **Give up on silent clients** after 3 s, and on a silent update after 15 s.
4. **Moves stay refused for 3 s after a failed update**, so a Go that waited
   in line behind it does not run when nobody expects it.
5. **`GET /log`**: 24 hours of low, high or no data in 10-minute slots, in RAM
   only (`components/linak/linak_day.c`, host tested).
6. **At most 12 Wi-Fi buffers per direction in the Matter build** (default 32,
   about 50 KB, more than is free).

## Alternatives considered
- **The page sends Stop twice.** Used in the prototype. It works, but the desk
  can start moving for a moment, and every other client would need it too.
- **Timestamps instead of counters.** Phone clocks differ.
- **A second web server task for Stop.** Costs RAM the Matter build lacks.

## Consequences
- `curl http://HUB/` prints gzip; use `curl --compressed`.
- A script can opt in to the Stop guarantee by sending `c` and `n`.
- The log is empty after every restart, updates included.
- Measurements: {doc}`../desk`, "The page on the board".
