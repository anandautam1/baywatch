"""Screenshots for docs and issues, taken at fixed moments of a simulated move."""
import pathlib

from PIL import Image
from playwright.sync_api import sync_playwright

from test_desk import Desk

GAP = 24


def row(images, path):
    h = max(i.height for i in images)
    sheet = Image.new("RGB", (sum(i.width for i in images) + GAP * (len(images) - 1), h), "white")
    x = 0
    for i in images:
        sheet.paste(i, (x, 0))
        x += i.width + GAP
    sheet.save(path, optimize=True)
    print(path.name, path.stat().st_size // 1024, "KB")


def main(mockup, out: pathlib.Path):
    out.mkdir(exist_ok=True)
    url = mockup.resolve().as_uri()
    tmp = mockup.parent
    with sync_playwright() as p:
        browser = p.chromium.launch(channel="chrome")

        def snap(d, name, height=500):
            f = tmp / f"{name}.png"
            d.page.screenshot(path=f, clip={"x": 0, "y": 0, "width": d.page.viewport_size["width"], "height": height})
            return Image.open(f).convert("RGB")

        d = Desk(browser, url, device_scale_factor=2)
        full = [snap(d, "sit", 844)]
        flow = []
        d.tap(*["up"] * 38); d.wait(0.2); flow.append(snap(d, "aim", 690))
        d.tap("go"); d.wait(4.5); flow.append(snap(d, "alone", 690))
        d.wait(4.3); flow.append(snap(d, "arriving", 690))
        d.wait(6); flow.append(snap(d, "standing", 690))
        row(flow, out / "stand.png")

        d = Desk(browser, url, device_scale_factor=2)
        steps = []
        d.tap("up", "up", "up"); d.wait(0.2); steps.append(snap(d, "step1", 690))
        d.tap("go"); d.wait(0.6); steps.append(snap(d, "step2", 690))
        d.tap("stop"); d.wait(1.5); steps.append(snap(d, "step3", 690))
        row(steps, out / "small-step-and-stop.png")

        for state in ("pairing", "disconnected"):
            d = Desk(browser, url, device_scale_factor=2)
            d.set(f"d.state = '{state}'"); d.wait(3); full.append(snap(d, state, 844))
        d = Desk(browser, url, device_scale_factor=2, color_scheme="dark"); full.append(snap(d, "dark", 844))
        row(full, out / "states.png")

        d = Desk(browser, url, device_scale_factor=2, color_scheme="dark")
        d.page.set_viewport_size({"width": 1100, "height": 720})
        d.tap("bstand"); d.wait(8.8); row([snap(d, "desktop", 720)], out / "desktop-dark.png")
        browser.close()
