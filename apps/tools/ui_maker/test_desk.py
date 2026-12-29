"""Interaction tests for the desk page, against the simulated desk.

Time is simulated, so a 12 s move takes well under a second and the result
does not depend on how busy the computer is. Every animation frame is
recorded, and each test checks the recording as well as the end state.
"""
import datetime as dt
import inspect
import multiprocessing as mp
import sys
import traceback

from playwright.sync_api import sync_playwright

RECORD = """() => { const $ = i => document.getElementById(i), z = e => -parseFloat(e.style.transform.split(',')[1]) * 10 / Math.min($('hl').clientWidth / 330, $('hl').clientHeight / 370);
  window.rec = []; (function f() { const g = $('gl'), vis = g.style.display !== 'none';
    rec.push({ t: performance.now(), off: $('app').classList.contains('off'), mm: z($('desk')), real: sim.d.h, person: +($('man').style.opacity || 1), pose: $('chair').getAttribute('transform'),
      outline: vis ? z(g) : null, dim: +(g.style.opacity || 1), note: $('note').textContent, go: $('go').textContent, load: document.querySelector('.load')?.id, shape: $('ind').firstChild.getAttribute('d'), target: sim.d.target });
    requestAnimationFrame(f) })() }"""


class Desk:
    def __init__(self, browser, url, **context):
        self.page = browser.new_context(viewport={"width": 390, "height": 844}, **context).new_page()
        self.errors = []
        self.page.on("pageerror", lambda e: self.errors.append(str(e)))
        self.page.clock.install()
        self.page.goto(url)
        self.page.clock.pause_at(dt.datetime.now() + dt.timedelta(seconds=5))
        self.wait(1)
        self.page.evaluate(RECORD)

    def wait(self, seconds):
        self.page.clock.run_for(int(seconds * 1000))

    def tap(self, *ids):
        for i in ids:
            self.page.evaluate("i => document.getElementById(i).click()", i)

    def key(self, *keys):
        for k in keys:
            self.page.keyboard.press(k)

    def set(self, js):
        self.page.evaluate("js => { const d = sim.d; eval(js) }", js)

    def mm(self):
        return self.page.evaluate("sim.d.h")

    def text(self, i):
        return self.page.evaluate("i => document.getElementById(i).textContent", i)

    def pose(self):
        return "stand" if "-33" in self.rec()[-1]["pose"] else "sit"

    def rec(self):
        return self.page.evaluate("rec")

    def calls(self, path):
        return self.page.evaluate("p => sim.calls.filter(c => c[0] === p && c[1] === 'POST').length", path)

    def smooth(self):
        """What must hold in every frame of every test."""
        r = self.rec()
        for a, b in zip(r, r[1:]):
            assert a["off"] or abs(b["mm"] - a["mm"]) < 1.6, f"desk jumped {b['mm'] - a['mm']:.1f} mm in one frame"
            assert abs(b["person"] - a["person"]) < 0.08, "person flashed"
            assert a["pose"] == b["pose"] or a["person"] < 0.05, "pose changed while visible"
        assert not self.errors, self.errors

    def outline_runs(self):
        runs, last = 0, None
        for f in self.rec():
            seen = f["outline"] is not None and f["dim"] > 0.05
            runs += seen and not last
            last = seen
        return runs


def speeds(r):
    return [(b["mm"] - a["mm"]) / (b["t"] - a["t"]) * 1000 for a, b in zip(r, r[1:]) if b["t"] > a["t"]]


def near(value, want, by=6):
    assert abs(value - want) <= by, f"{value:.1f} is not within {by} of {want}"


# ---- small steps

def step_up_then_go(d):
    d.tap("up", "up", "up")
    assert d.text("go") == "Go to 75.0 cm", d.text("go")
    near(d.mm(), 720, 0)  # nothing is sent between quick taps
    d.tap("go"); d.wait(4)
    near(d.mm(), 750); assert d.pose() == "sit"
    assert min(f["person"] for f in d.rec()) == 1, "person must not fade for a small step"


def step_down_then_go(d):
    d.tap("up", "up", "up", "go"); d.wait(4)
    d.tap("dn", "dn", "go"); d.wait(4)
    near(d.mm(), 730, 7)


def many_steps_across_sit_and_stand(d):
    for _ in range(19):  # 2 cm at a time from sitting to standing
        d.tap("up", "up", "go"); d.wait(2.5)
    d.wait(2)
    assert d.mm() > 1000, d.mm()
    assert d.pose() == "stand"
    assert len({f["pose"] for f in d.rec()}) == 2
    swaps = sum(a["pose"] != b["pose"] for a, b in zip(d.rec(), d.rec()[1:]))
    assert swaps == 1, f"pose changed {swaps} times"


def step_then_stop(d):
    for _ in range(5):
        d.tap("up", "up", "up", "go"); d.wait(0.6); d.tap("stop"); d.wait(1.5)
        at = d.mm(); d.wait(2); near(d.mm(), at, 0.01)


def step_while_moving_counts_from_target(d):
    d.tap("bstand"); d.wait(2); d.tap("up")
    assert d.text("go") == "Go to 111.0 cm", d.text("go")
    d.tap("go"); d.wait(14); near(d.mm(), 1110)


# ---- stop

def stop_halfway(d):
    d.tap("bstand"); d.wait(4); at = d.mm(); d.tap("stop"); d.wait(0.05)
    d.wait(2)
    near(d.mm(), at, 15); near(d.rec()[-1]["mm"], d.mm(), 1)
    assert d.rec()[-1]["person"] == 1 and d.rec()[-1]["outline"] is None


def stop_right_after_go(d):
    d.tap("bstand", "stop"); d.wait(5); near(d.mm(), 720, 2)


def stop_overtakes_a_slow_move(d):
    d.set("d.slow = 500"); d.tap("bstand"); d.wait(0.1); d.tap("stop"); d.wait(6)
    assert d.page.evaluate("sim.d.target") is None, "desk still moving after Stop"
    near(d.mm(), 720, 0); assert d.text("err") == "", d.text("err")


def stop_with_escape(d):
    d.key("t", "Enter"); d.wait(3); d.key("Escape"); d.wait(2)
    at = d.mm(); d.wait(2); near(d.mm(), at, 0.01); assert 760 < at < 1000


def stop_while_hub_is_offline(d):
    d.tap("bstand"); d.wait(2); d.set("d.down = 1"); d.tap("stop"); d.wait(1)
    assert "did not reach the hub" in d.text("err"), d.text("err")


def go_stop_go_stop(d):
    for _ in range(6):
        d.tap("bstand"); d.wait(0.7); d.tap("stop"); d.wait(0.4)
    d.wait(2); assert d.page.evaluate("sim.d.target") is None


# ---- full moves

def stand_then_sit(d):
    d.tap("bstand"); d.wait(14); near(d.mm(), 1100); assert d.pose() == "stand"
    assert d.outline_runs() == 1, f"outline came and went {d.outline_runs()} times"
    d.tap("bsit"); d.wait(14); near(d.mm(), 720); assert d.pose() == "sit"
    assert d.outline_runs() == 2, d.outline_runs()


def reverse_mid_move(d):
    for wait in (1, 3, 6, 8):
        d.tap("bstand"); d.wait(wait); d.tap("bsit"); d.wait(wait + 4)
        near(d.mm(), 720); assert d.pose() == "sit"; assert d.rec()[-1]["person"] == 1


def press_twice(d):
    d.tap("bstand", "bstand"); d.wait(14); near(d.mm(), 1100)
    d.tap("bstand"); d.wait(3); near(d.mm(), 1100); assert d.pose() == "stand"


def slow_hub(d):
    d.set("d.lag = 700; d.slow = 300"); d.tap("bstand"); d.wait(16)
    near(d.mm(), 1100); assert d.outline_runs() == 1, d.outline_runs()


def desk_buttons(d):
    d.set("d.own = 1050"); d.wait(13)
    near(d.mm(), 1050); assert d.pose() == "stand"; assert d.rec()[-1]["person"] == 1


# ---- cruise control: tap 1 cm, hold for tens

def target(d):
    return d.page.evaluate("sim.d.target")


def finger(d, i):
    b = d.page.locator("#" + i).bounding_box()
    d.page.mouse.move(b["x"] + b["width"] / 2, b["y"] + b["height"] / 2); d.page.mouse.down()


def tap_moves_the_desk_without_go(d):
    finger(d, "up"); d.wait(0.1); d.page.mouse.up(); d.tap("up", "up"); d.wait(0.3); assert target(d) is None
    d.wait(0.5); near(target(d), 750, 0); assert d.calls("/move") == 1, "taps must be sent together"
    d.wait(4); near(d.mm(), 750)


def hold_runs_through_the_tens(d):
    finger(d, "up"); d.wait(0.5); assert d.text("go") == "Go to 80.0 cm", d.text("go")
    d.wait(0.45); assert d.text("go") == "Go to 90.0 cm"; d.wait(0.45); assert d.text("go") == "Go to 100.0 cm"
    assert d.calls("/move") == 0, "a hold must send one target, not a stream"
    d.page.mouse.up(); d.wait(0.5); near(target(d), 1000, 0); assert d.calls("/move") == 1
    assert d.text("go") == "100.0 cm", d.text("go")
    d.wait(12); near(d.mm(), 1000); assert d.text("go") == "Drag to aim", d.text("go")
    finger(d, "dn"); d.wait(0.6); d.page.mouse.up(); d.wait(0.5); near(target(d), 900, 0)


def hold_during_a_move(d):  # the hub stops, rests and starts again: the page must stay calm
    d.tap("bstand"); d.wait(3); finger(d, "dn"); d.wait(0.6); d.page.mouse.up(); d.wait(0.5)
    near(target(d), 1000, 0); assert d.calls("/move") == 2; d.wait(14); near(d.mm(), 1000); assert d.text("err") == ""


def hold_stops_at_the_limit(d):
    finger(d, "up"); d.wait(6); assert d.text("go") == "Go to 120.0 cm", d.text("go")
    d.page.mouse.up(); d.wait(17); near(d.mm(), 1200); assert d.calls("/move") == 1


def stop_ends_a_hold(d):
    finger(d, "up"); d.wait(1.3); d.key("Escape"); d.wait(2)
    d.page.mouse.up(); d.wait(3); near(d.mm(), 720, 0.01); assert d.calls("/move") == 0
    d.tap("up"); d.tap("stop"); d.wait(3); near(d.mm(), 720, 0.01)  # a tap waiting to be sent dies too


def only_a_hold_sends_on_release(d):
    d.tap("bstand"); d.wait(2); d.key("Escape"); d.wait(2); at = d.mm(); n = d.calls("/move")
    d.key("t"); d.wait(3); assert d.text("go") == "Go to 110.0 cm"; near(d.mm(), at, 0.01); assert d.calls("/move") == n


def hold_on_a_slow_network(d):
    d.set("d.slow = 900"); finger(d, "up"); d.wait(1.4); d.page.mouse.up(); d.wait(15)
    near(d.mm(), 1000); assert d.calls("/move") == 1


def hold_arrow_key(d):
    d.page.keyboard.down("ArrowUp"); d.wait(0.6); d.page.keyboard.up("ArrowUp"); d.wait(9); near(d.mm(), 800)


# ---- aiming

def limits(d):
    d.tap(*["dn"] * 12); assert d.text("go") == "Go to 68.0 cm", d.text("go")
    d.tap(*["up"] * 70); assert d.text("go") == "Go to 120.0 cm", d.text("go")


def drag(d):
    b = d.page.locator("#hit").bounding_box(); x, y = b["x"] + 80, b["y"] + 90
    d.page.mouse.move(x, y); d.page.mouse.down(); d.page.mouse.move(x, y - 30, steps=6); d.page.mouse.up()
    d.wait(1); near(d.mm(), 720, 0); assert d.text("go").startswith("Go to "), d.text("go")
    want = float(d.text("go").split()[2]) * 10; assert want > 760
    d.tap("go"); d.wait(14); near(d.mm(), want)


# ---- trouble

def one_lost_reply_is_not_offline(d):
    d.tap("bstand"); d.wait(2); d.set("d.lose = 1"); d.wait(0.45)
    assert d.text("state") == "Connected", d.text("state")
    d.wait(12); near(d.mm(), 1100)


def offline_and_back(d):
    d.set("d.down = 1"); d.wait(4); assert d.text("state") == "Hub offline"
    assert "cm" not in d.text("height"), "stale height shown"
    d.set("d.down = 0"); d.wait(4); assert d.text("height") == "72.0 cm", d.text("height")


def blocked(d):
    d.tap("bstand"); d.wait(3); d.set("d.block = 1"); d.wait(3)
    assert "stopped early" in d.text("err"), d.text("err")
    d.tap("bstand"); d.wait(0.1); assert d.text("err") == ""


def desk_gone(d):
    d.set("d.state = 'disconnected'"); d.wait(3)
    assert d.text("height") == "Desk disconnected"
    assert d.page.evaluate("['bsit','bstand','go','up','dn'].every(i => document.getElementById(i).disabled)")
    assert not d.page.evaluate("document.getElementById('stop').disabled"), "Stop must always work"


def pressed_button_shows_the_loading_shape(d):
    d.tap("bstand"); d.wait(0.05); assert d.rec()[-1]["load"] == "bstand", "no feedback on the press"
    d.wait(14); r = [f for f in d.rec() if f["load"]]
    assert {f["load"] for f in r} == {"bstand"}
    assert len({f["shape"] for f in r}) > 100, "the shape does not morph"
    assert d.rec()[-1]["load"] is None and d.page.get_attribute("#bstand", "aria-pressed") == "true"
    assert not any(f["note"] for f in d.rec()), "text under the height"
    d.tap("dn", "dn", "dn", "go"); d.wait(0.2); assert d.rec()[-1]["load"] == "go"; assert d.text("go") == "107.0 cm", d.text("go")
    d.wait(1); at = len(d.rec()); d.tap("bsit"); d.wait(1)
    assert {f["load"] for f in d.rec()[at + 1:]} == {"bsit"}, "the old move's button lit up again"
    d.tap("stop"); d.wait(0.1); assert d.rec()[-1]["load"] is None, "still loading after Stop"


def uneven_replies_do_not_shake_the_desk(d):  # random delays, speed still being learned; the jumpy version varied by 33 or more
    d.set("d.jitter = 1; d.over = 1.64")  # both as measured on the real desk
    d.tap("bstand"); d.wait(6)
    v = speeds(d.rec()[-180:])
    assert max(v) - min(v) < 18, f"speed on screen varies {min(v):.0f} to {max(v):.0f} mm/s"


def moves_start_the_right_way(d):
    d.set("d.over = 1.64"); d.tap("bstand"); d.wait(3); r = d.rec()
    assert min(f["mm"] for f in r) > 719.9, "the desk dips before it rises"
    assert abs(r[-1]["mm"] - r[-1]["real"]) < 12, f"the drawing is {r[-1]['real'] - r[-1]['mm']:.0f} mm behind"


def dials(d):
    assert d.page.get_attribute("#now", "aria-label") == "Sitting for 52 min. Time to stand"
    assert d.text("day").startswith("2h 40"), d.text("day")
    d.tap("bstand"); d.wait(15); assert "Standing for 0 min" == d.page.get_attribute("#now", "aria-label")


def settings_do_not_move_the_page(d):
    top = "document.getElementById('stop').getBoundingClientRect().top"
    before = d.page.evaluate(top); d.tap("more"); d.wait(1); near(d.page.evaluate(top), before, 0.5)
    assert d.page.evaluate("document.documentElement.scrollWidth") <= 390


def reduced_motion(d):  # no spin or bounce, but never a frozen shape or a jumping desk
    d.set("d.jitter = 1; d.over = 1.64"); d.tap("bstand"); d.wait(6); r = d.rec()[-180:]
    assert len({f["shape"] for f in r}) > 100, "the loading shape is frozen"
    v = speeds(r)
    assert max(v) - min(v) < 18, f"speed on screen varies {min(v):.0f} to {max(v):.0f} mm/s"
    assert d.page.evaluate("document.getElementById('ind').firstChild.getAttribute('transform')") == "rotate(0.0)"
    d.wait(9); near(d.mm(), 1100); assert d.pose() == "stand"


TESTS = [f for n, f in list(globals().items()) if inspect.isfunction(f) and getattr(f, "__module__", "") == __name__
         and f.__code__.co_varnames[:1] == ("d",) and f not in (finger, target)]
JUMPS_ALLOWED = {"offline_and_back"}


def run(job):
    engine, url, names = job
    out = []
    with sync_playwright() as p:
        browser = p.webkit.launch() if engine == "webkit" else p.chromium.launch(channel="chrome")
        for name in names:
            d = None
            try:
                d = Desk(browser, url, reduced_motion="reduce" if name == "reduced_motion" else "no-preference")
                globals()[name](d)
                if name in JUMPS_ALLOWED:
                    assert not d.errors, d.errors
                else:
                    d.smooth()
                out.append((engine, name, None))
            except Exception as e:  # report every failure, not just the first
                line = traceback.extract_tb(e.__traceback__)[-1]
                out.append((engine, name, f"{str(e).splitlines()[0] if str(e) else line.line} (line {line.lineno})"))
            finally:
                if d:
                    d.page.context.close()
        browser.close()
    return out


def main(mockup, only=()):
    names = [t.__name__ for t in TESTS if not only or t.__name__ in only]
    url = mockup.resolve().as_uri()
    jobs = [(e, url, names[i::4]) for e in ("chrome", "webkit") for i in range(4) if names[i::4]]
    with mp.Pool(min(4, len(jobs))) as pool:
        results = [r for chunk in pool.imap_unordered(run, jobs, chunksize=1) for r in chunk]
    failed = [r for r in results if r[2]]
    for engine, name, why in failed:
        print(f"FAIL {engine:7} {name}: {why}")
    print(f"{len(results) - len(failed)} of {len(results)} passed ({len(names)} tests, Chrome and WebKit)")
    return 1 if failed else 0
