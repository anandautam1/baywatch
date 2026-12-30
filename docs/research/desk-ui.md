# Study: a web page for the desk hub

- **Date:** 2026-12-29
- **Tested on:** Chrome and WebKit (Safari's engine) on a Mac, with a
  **simulated** desk; served by the ESP32 to an iPhone and a Mac, where Sit,
  Stand, `+` and a new target in mid-move worked on a real desk.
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
| **Plain HTML, CSS, SVG and JavaScript** | **Chosen.** 12 KB gzipped with the drawing, no build chain on the ESP32 side, works offline |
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
- **`−` and `+` work like a car's cruise control.** A tap is 1 cm; quick taps
  are sent together after 0.4 s. A hold runs the target through the tens (80,
  90, 100) every 0.45 s, and letting go sends it, without **Go**. It is sent
  once because this desk stops when its target changes mid-move
  ({doc}`../desk`). **Stop** ends a hold, and lifting the finger after it does
  nothing.
  Arrow keys do the same.
- Dragging the desk only aims; **Go** sends it.
- When a move changes posture, the figure fades out, the desk moves alone,
  and the figure returns in the new pose as the desk arrives.
- **Stop** is always on screen and always enabled.
- **No text under the height.** A short message appears only for a problem.
- **One screen, no scrolling**, on phones upright and sideways, tablets and
  desktops. Settings open over the picture, never over the buttons.

### Material 3 Expressive, in plain CSS and 40 lines of JavaScript
Read on m3.material.io, 2026-12-30:

| Guideline | Here |
|---|---|
| Waits of 0.2-5 s: **loading indicator**, seven morphing shapes. Longer: progress indicator. Never turn one into the other. | The pressed button shows the morphing shape in place of its height. A move takes 5-10 s, but the picture and the height already show the exact progress. |
| Loading indicators may sit inside the button that started the action, in the label's colour | Same |
| Button group: the active button changes shape, width and colour | Sit and Stand; the one the desk is at stays dark |
| Watches: round, edge-hugging shapes, big numerals, shape morph | Two dials in the empty corners of the room |
| Wavy ring for a longer, expressive process | Left dial: this sit or stand against 45 minutes. A sit past 45 minutes gives the dial petals. |
| Springs for movement, no bounce for colour and opacity | The published web curves: 350 ms and 500 ms, 150 ms for colour |

The right dial is a 24-hour clock with midnight at the top, sitting and
standing drawn where they happened. All round shapes come from one formula (a
circle with *n* bumps), so they cost bytes, not image files. The shapes are
look-alikes, not Google's outlines. "Reduce motion" removes spin and bounce only.

### Smooth on a real board
The page was smooth in tests and jumpy on the real desk. Drawing was not the
cause (60 frames a second in Chrome and WebKit). Three other things were, two of
them found by recording `/status` while the desk moved:

1. **The desk overstates its speed.** It reports 62 mm/s and moves 37.7 mm/s
   (28 readings, going down). The page ran ahead and was pulled back at every
   reading. It now learns the factor from the heights and remembers it, since
   other Linak desks use another unit.
2. **Replies take 37 to 250 ms** (60 requests, median 70), and the page
   treated each reading as brand new. It now dates a reading halfway between
   request and reply, which fits the recording to 1.4 mm.
3. **"Reduce motion" was on, on the laptop used.** The page then froze the
   loading shape and turned the smoothing off, so the desk jumped at every
   reading. The tests had only checked smoothness with the setting off. Loading
   feedback and the desk's glide now always run.

| On-screen speed, simulated 38 mm/s desk with both effects, 1440×900 | Chrome | WebKit |
|---|---|---|
| Before | 21 to 55 mm/s | 19 to 54 mm/s |
| After, second move | 33 to 43 mm/s | 33 to 45 mm/s |

Also:

- The drawing keeps its own speed and is pulled softly towards the reading.
- The desk is its own layer: the browser slides a finished picture and no
  longer redraws the room.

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
| `▲ Going up to 110.0 cm, 7 s left` | Dropped after the first real use on a phone: the person just pressed the button and knows. The outline and the scale show where. |
| Pressed button fills up like a progress bar | Dropped: looked like a copy of a download bar, and M3 has a loading indicator for this |
| 24-hour strip and "Sitting 52 min" as text | Replaced by the two dials |
| 24-hour log and settings below Stop | Moved: they needed scrolling, and Safari's bar covered them |

## Tests
36 interaction tests run in both engines, on the trimmed page. They cover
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
- Stop in the middle of a move on the real desk, and a hold on `−`
- A real desk: speed, how far it coasts after Stop, small steps. The desk hub
  counts a target as reached within 5 mm, so steps are 1 cm.
- Heap while two phones are polling during a move
