# Study: a web page for the desk hub

- **Date:** 2026-12-29
- **Tested on:** Chrome and WebKit (Safari's engine) on a Mac, with a
  **simulated** desk, and served by the ESP32 (looking only). Not on a phone,
  and no move on a real desk.
- **Outcome:** built into the firmware, {doc}`../decisions/0019-desk-page-gzipped-numbered-commands`

## Question
Baywatch Desk is a separate ESP32 that moves a standing desk (in progress on
the `desk-ota` branch). What should its page look like, and what should it be
built with, so that it feels good on a phone and a laptop and stays small?

## Constraints
RAM is the limit, not flash. The Matter build of the desk hub has about 38 KB
of heap free after boot, and 447 KB free in its 1,920 KB app slot. The page
must also work on the hub's own access point, without internet.

## Recommendation
**One hand-written HTML file, gzipped into the firmware. No JavaScript
framework, and no UI drawn in C.** The ESP32 sends one file and small JSON
replies; the browser does all the drawing.

| Option | Verdict |
|---|---|
| **Plain HTML, CSS, SVG and JavaScript** | **Chosen.** 10 KB gzipped with the drawing, no build chain on the ESP32 side, works offline |
| Small framework (Preact, Alpine) | Adds a few KB and a toolchain. The hard parts here are motion and Stop, which a framework does not solve. |
| React, Tailwind, web fonts, CDN files | Too large, or need internet |
| HTML built in C for each request | Uses RAM and CPU on the ESP32 for every view, and cannot animate between readings |
| LVGL or another C UI | For a screen wired to the board. Does not reach a phone. |
| WebSocket instead of polling | Holds a socket per open tab. Predicting between readings gives smooth motion without it. Revisit if polling proves too slow. |

![The desk rising to standing height](../../apps/tools/ui_maker/screenshots/stand.png)

## Design
- A drawn room in isometric view, to scale, with a height scale on the wall.
- **Blue is the new height, dark is the current one.** Before this the two
  shared a colour and were easy to mix up.
- Aiming (drag, `−`, `+`) never moves the desk. **Go**, **Sit** and **Stand** do.
- When a move changes posture, the figure fades out, the desk moves alone,
  and the figure returns in the new pose as the desk arrives.
- **Stop** is always on screen and always enabled.
- **The pressed button is the progress bar.** It fills with the desk's real
  progress, not a timer. There is no countdown text.
- **One screen, no scrolling**, on phones upright and sideways, tablets and
  desktops. The 24-hour log sits in the empty corners under the room, and the
  settings open over the picture, never over the buttons.

### Motion and shape
Follows Material 3 Expressive in plain CSS, no library:

| Guideline | Here |
|---|---|
| Fast spring for small parts, default spring for panels | `cubic-bezier(.42,1.67,.21,.9)` 350 ms on buttons, `cubic-bezier(.38,1.21,.22,1)` 500 ms on the settings panel |
| Shape changes with state | Pressed: squarer. Moving: the active button and Stop become pills |
| Button groups: the active one takes room from its neighbour | Sit and Stand, from 360 px wide |
| Wavy progress | The moving edge of the fill |
| Colour and opacity never bounce | Plain 150 ms fade |

The curves are the CSS values published by third-party ports of the
guideline; the official pages were not checked. "Reduce motion" turns all of
it off.

## What was tried

![Four earlier versions](../../apps/tools/ui_maker/screenshots/history.png)

| Tried | Result |
|---|---|
| Flat front view | Clear, but plain |
| Isometric room without a person | Nicer, but did not say "sit" or "stand" |
| Person whose joints slide from sitting to standing | Limbs stretched, and the chair passed through the body |
| Fixed-length limbs, feet planted, leaning forward | Correct, but still looked odd |
| Fade between two still poses | **Kept** |
| CSS `filter` for shading | Dropped: about 18 ms of work per frame against 11 ms with flat colours (Chrome, processor slowed 4 times, average of 3 runs on a busy Mac) |
| Reading the height every 500 ms | Now 300 ms while moving, with softer smoothing: largest speed change per 48 ms fell from 24 to 6 mm/s |
| Big yellow arrow for the direction | Dropped: same yellow as the trousers and the screen, so it read as decoration. Text replaced it, then the text went too. |
| `▲ Going up to 110.0 cm, 7 s left` | Dropped after the first real use on a phone: the person just pressed the button and knows. The button now shows progress; the outline and the scale show where. |
| 24-hour log and settings below Stop | Moved: they needed scrolling, and Safari's bar covered them |

## Tests
26 interaction tests run in both engines, on the trimmed page. They cover
small steps up and down, crossing from sitting to standing in 2 cm steps,
Stop at every stage, reversing mid-move, a slow hub, lost replies, a blocked
desk and the desk's own buttons.

They found real bugs in the previous version of the page. The important one:
**a Stop pressed right after Go could reach the hub before the move did, and
the desk then moved anyway.** The hub now refuses such a move.

Two more suites, 2026-12-30:

- **Layout:** 26 screens from 280×653 to 2560×1440, light and dark, normal and
  30 % larger text, four states: 416 of 416 pass. It now also fails when the
  page scrolls (except large text on the smallest screens) or the open
  settings cover a button. The first version had 71 failures.
  The worst: on small phones held sideways, **Stop was off the
  screen**.
- **Random:** 48 runs of 60 random presses, half of them on a bad network with
  desk faults. After each of 436 Stops the desk stopped and stayed stopped.
  This found the drawn desk skipping 2 mm when the target changed to just
  behind it.

## Still to check
- The one-screen version on a real phone (the first version ran on an iPhone
  and moved the desk, 2026-12-30), and any Android phone
- A real desk: speed, how far it coasts after Stop, small steps. The desk hub
  counts a target as reached within 5 mm, so steps are 1 cm.
- Heap while two phones are polling during a move
