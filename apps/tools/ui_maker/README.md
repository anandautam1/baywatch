# UI maker

Build, test and photograph the small web pages an ESP32 serves, without an
ESP32. A page is **one hand-written HTML file**: no framework, no bundler, no
web fonts, nothing loaded from the internet. A simulator answers the same
paths and JSON as the firmware, so the page runs unchanged in a browser.

![Standing up](screenshots/stand.png)

## Use

Needs [uv](https://docs.astral.sh/uv/) and Google Chrome. The first test run
also needs Safari's engine: `uvx playwright@1.66.1 install webkit`.

```bash
just ui build    # writes build/, prints the size, fails over the limit
just ui test     # interaction tests in Chrome and WebKit (about a minute)
just ui test stop_halfway reverse_mid_move   # only these
just ui layout   # 26 screen sizes, dark mode, large text; `layout 750x300` for one
just ui random   # random presses on a bad network; `random 17` replays seed 17
just ui shots    # redraws screenshots/
```

Open `build/mockup.html` to try the page. The "Mockup controls" box at the
bottom fakes pairing, a lost hub, a blocked desk and the desk's own buttons.

| File | What |
|---|---|
| `../../desk/main/web/index.html` | The page itself, in the firmware |
| `../../desk/tools/pack_page.py` | Trims and gzips it; the firmware build runs the same script |
| `desk/sim.html` | Simulated desk hub and the mockup controls. Never shipped. |
| `ui_maker.py` | Packs the page and adds the simulator for the mockup |
| `test_desk.py` | Interaction tests on a simulated clock |
| `test_layout.py`, `test_random.py` | Screen sizes; random use |
| `shots.py` | Screenshots at fixed moments |
| `build/index.html.gz` | What the firmware embeds (git-ignored) |

The tests run the trimmed page, the same bytes the ESP32 would serve.

## Lessons (keep these when you change the page)

- **Test on a simulated clock and on a real one.** The simulated clock makes
  tests repeatable but hides slow drawing: CSS `filter` on the shaded faces
  looked fine in tests and stuttered in the browser. Use flat colours.
- **Smooth the height with a spring.** Readings come every 300 ms. The page
  predicts from the reported speed, at most 0.7 s ahead and never past the
  target, and a critically damped spring hides the corrections.
- **Do not animate a person sitting down.** Sliding joints stretch the limbs,
  and proper bones still looked odd. Two still poses and a fade work.
- **Change the pose only while the figure is invisible.**
- **Draw in depth order.** The target outline goes behind the figure, and
  behind the desktop when the target is lower.
- **Everything on one screen.** Test phones with Safari's bars showing, not
  only the full screen size, and sideways.
- **Show progress on the thing that was pressed**, not in extra text.
- **Test with uneven replies.** `sim.d.jitter = 1` delays them like the real
  board. Even timing hid a visible shake.
- **Do not trust the desk's speed.** `sim.d.over = 1.64` overstates it like the
  real desk. The page learns the factor.
- **Test with "Reduce motion" on.** It should remove spin and bounce, not
  loading feedback or smoothing.
- **Move layers, do not redraw.** The desk is its own SVG, moved with a CSS
  transform.
- **One colour, one meaning.** Blue is only "where the desk is going". Dark is
  "where it is". Do not use blue for decoration.
- **Stop must win.** Commands are numbered, and the hub refuses a move sent
  before the last Stop. `stop_overtakes_a_slow_move` covers this.

## Another page

Write the page where its firmware lives, make a folder with its `sim.html` (`<!--HEAD-->`,
`<!--CONTROLS-->` and `<!--SCRIPT-->` parts), and point `build()` at it.
