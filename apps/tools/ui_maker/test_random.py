"""Random people: hundreds of presses, steps, drags and Stops on a bad network.

After every Stop that reached the hub, the desk must stop and stay stopped.
A failure prints its seed; `ui_maker.py random 17` plays seed 17 again.
"""
import multiprocessing as mp
import random

from playwright.sync_api import sync_playwright

import test_desk

SEEDS, STEPS = 24, 60


def play(d, seed):
    r = random.Random(seed)
    rough = seed % 2  # odd seeds: lost replies, slow moves, desk faults
    nodes = d.page.evaluate("document.querySelectorAll('*').length")
    stops = 0
    for _ in range(STEPS):
        what = r.choices(["step", "hold", "go", "preset", "key", "stop", "wait", "more", "rough"], [5, 4, 4, 3, 3, 4, 4, 1, 4 * rough])[0]
        if what == "step":
            d.tap(*[r.choice(["up", "dn"])] * r.randint(1, 6))
        elif what == "hold":
            test_desk.finger(d, r.choice(["up", "dn"])); d.wait(r.uniform(0.1, 3))
            if r.random() < 0.3:  # Stop while the finger is still down
                d.key("Escape"); d.wait(1.8); stops += 1
                assert d.page.evaluate("sim.d.target") is None, "a hold survived Stop"
            d.page.mouse.up()
        elif what == "go":
            d.tap("go")
        elif what == "preset":
            d.tap(r.choice(["bsit", "bstand"]))
        elif what == "key":
            d.key(*r.choices(["ArrowUp", "ArrowDown", "s", "t", "Enter"], k=3))
        elif what == "more":
            d.tap("more")
        elif what == "wait":
            d.wait(r.uniform(0.05, 5))
        elif what == "rough":
            d.set(r.choice(["d.lose = 1", "d.slow = 900", "d.slow = 0", "d.lag = 600", "d.lag = 120", "if (d.target !== null) d.block = 1"]))
        elif what == "stop":
            d.wait(r.uniform(0, 0.4)); d.tap("stop"); d.wait(1.8); stops += 1
            assert d.page.evaluate("sim.d.target") is None, "still moving after Stop"
            at = d.mm(); d.wait(1.2); assert d.mm() == at, "moved again after Stop"
        assert 680 - 1 <= d.mm() <= 1200 + 1, f"outside the limits: {d.mm()}"
        d.wait(r.uniform(0, 0.3))
    d.set("d.slow = 0; d.lag = 120; d.lose = 0; d.block = 0"); d.wait(1); d.tap("stop"); d.wait(4)
    d.smooth()
    end = d.rec()[-1]
    assert abs(end["mm"] - d.mm()) < 1.5 and end["person"] == 1 and end["outline"] is None, f"picture is wrong at rest: {end}"
    assert d.text("err") == "", d.text("err")
    grown = d.page.evaluate("document.querySelectorAll('*').length") - nodes
    assert abs(grown) < 40, f"page grew by {grown} elements"
    return stops


def run(job):
    engine, url, seeds = job
    out = []
    with sync_playwright() as p:
        browser = p.webkit.launch() if engine == "webkit" else p.chromium.launch(channel="chrome")
        for seed in seeds:
            d = None
            try:
                d = test_desk.Desk(browser, url)
                out.append((engine, seed, play(d, seed), None))
            except Exception as e:
                out.append((engine, seed, 0, str(e).splitlines()[0]))
            finally:
                if d:
                    d.page.context.close()
        browser.close()
    return out


def main(mockup, only=()):
    seeds = [int(s) for s in only] or list(range(SEEDS))
    url = mockup.resolve().as_uri()
    jobs = [(e, url, seeds[i::4]) for e in ("chrome", "webkit") for i in range(4) if seeds[i::4]]
    with mp.Pool(min(4, len(jobs))) as pool:
        done = [r for part in pool.imap_unordered(run, jobs) for r in part]
    for engine, seed, _, why in done:
        if why:
            print(f"FAIL {engine} seed {seed}: {why}")
    print(f"{sum(not r[3] for r in done)} of {len(done)} random runs passed, {STEPS} actions each, {sum(r[2] for r in done)} Stops checked")
    return any(r[3] for r in done)
