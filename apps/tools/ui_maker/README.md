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
just ui shots    # redraws screenshots/
```

Open `build/mockup.html` to try the page. The "Mockup controls" box at the
bottom fakes pairing, a lost hub, a blocked desk and the desk's own buttons.

| File | What |
|---|---|
| `desk/page.html` | The page. Goes to the ESP32 as it is. |
| `desk/sim.html` | Simulated desk hub and the mockup controls. Never shipped. |
| `ui_maker.py` | Trims and gzips the page, adds the simulator for the mockup |
| `test_desk.py` | Interaction tests on a simulated clock |
| `shots.py` | Screenshots at fixed moments |
| `build/index.html.gz` | What the firmware should embed (git-ignored) |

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
- **One colour, one meaning.** Blue is only "where the desk is going". Dark is
  "where it is". Do not use blue for decoration.
- **Stop must win.** If a move is still on its way when Stop is pressed, Stop
  is sent again after it. `stop_overtakes_a_slow_move` covers this.

## Another page

Copy `desk/` to a new folder, write its `sim.html` (`<!--HEAD-->`,
`<!--CONTROLS-->` and `<!--SCRIPT-->` parts), and point `build()` at it.
