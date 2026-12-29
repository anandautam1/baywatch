"""Layout checks: the page on small, large, wide and flat screens."""
import multiprocessing as mp

from playwright.sync_api import sync_playwright

# width, height, touch
SCREENS = [(280, 653, 1), (320, 568, 1), (360, 640, 1), (375, 667, 1), (390, 844, 1), (430, 932, 1), (568, 320, 1),
           (667, 375, 1), (844, 390, 1), (932, 430, 1), (600, 960, 1), (679, 900, 0), (680, 900, 0), (768, 1024, 1),
           (1024, 768, 1), (1180, 820, 1), (1280, 600, 0), (1440, 900, 0), (1920, 1080, 0), (2560, 1440, 0),
           (390, 664, 1), (430, 740, 1), (750, 300, 1), (734, 331, 1), (812, 375, 1), (1366, 650, 0)]  # phones with Safari's bars showing
CHECK = """fits => {
  const $ = i => document.getElementById(i), box = e => e.getBoundingClientRect(), bad = [], H = innerHeight, W = innerWidth;
  const root = document.documentElement;
  if (root.scrollHeight > H + 1 && fits) bad.push('page scrolls by ' + (root.scrollHeight - H));
  if (root.scrollWidth > root.clientWidth) bad.push('scrolls sideways by ' + (root.scrollWidth - root.clientWidth));
  const stop = box($('stop')), mid = document.elementFromPoint(stop.x + stop.width / 2, stop.y + stop.height / 2);
  if (stop.top < 0 || stop.bottom > H || stop.left < 0 || stop.right > W) bad.push('Stop is off the screen');
  else if (mid !== $('stop')) bad.push('Stop is covered by ' + (mid && (mid.id || mid.tagName)));
  for (const b of document.querySelectorAll('button')) {
    const r = box(b); if (!r.width || b.closest('#sim') || getComputedStyle(b).visibility === 'hidden') continue;
    if (!b.closest('#set') && (r.top < 0 || r.bottom > H) && fits) bad.push((b.id || b.textContent) + ' is off the screen');
    if (r.height < 44 || r.width < 44) bad.push((b.id || b.textContent) + ' is only ' + Math.round(r.width) + 'x' + Math.round(r.height));
    if (b.scrollWidth > b.clientWidth + 1) bad.push(b.id + ' text is cut off');
  }
  const text = [document.querySelector('h1'), $('state'), $('height'), $('note')].filter(e => e.textContent).map(e => {
    const r = document.createRange(); r.selectNodeContents(e); const a = r.getBoundingClientRect(), b = box(e);
    return [e.id || 'title', new DOMRect(a.x, a.y, e.id ? a.width : Math.min(a.width, b.width), a.height)] });
  for (let i = 0; i < text.length; i++) { const [n, a] = text[i];
    if (a.left < 0 || a.right > W) bad.push(n + ' text leaves the screen');
    for (const [m, b] of text.slice(i + 1)) if (a.left < b.right - 1 && b.left < a.right - 1 && a.top < b.bottom - 6 && b.top < a.bottom - 6) bad.push(n + ' overlaps ' + m) }
  const scene = box($('scene')), desk = box($('top')), man = box($('who')), num = text.at(-1)[1];
  if (desk.bottom > scene.bottom || desk.right > scene.right + 1 || desk.left < scene.left - 1) bad.push('desk leaves the picture');
  if (man.height < (fits > 1 ? 60 : 40)) bad.push('figure only ' + Math.round(man.height) + ' px tall');
  if (man.top < num.bottom - 4 && man.left < num.right) bad.push('figure under the text by ' + Math.round(num.bottom - man.top));
  const room = box($('room')), parts = [$('now'), $('day')].map(box);
  if (scene.right - scene.left < W * .3) bad.push('picture is too narrow');
  if (parts[0].width) for (const a of parts) {
    if (a.right > W || a.bottom > H && fits) bad.push('a dial leaves the screen');
    if (a.left < man.right && man.left < a.right && a.top < man.bottom - 2) bad.push('a dial overlaps the figure') }
  if (parts[0].width && parts[0].right > parts[1].left + 1) bad.push('the dials overlap');
  if (parts[0].width) for (const i of ['now', 'day']) { const r = document.createRange(); r.selectNodeContents($(i).querySelector('b')); if (r.getBoundingClientRect().width > box($(i)).width * .66) bad.push(i + ' text touches its ring') }
  if (parts[0].width && num.bottom > parts[0].top) bad.push('height text overlaps a dial');
  const st = $('state').getBoundingClientRect(); if (st.right > room.left && st.left < room.right && st.bottom > room.top + 40) bad.push('status is on top of the room');
  if (scene.height > H + 1) bad.push('picture taller than the screen by ' + Math.round(scene.height - H));
  return bad }"""


def run(job):
    engine, url, screens = job
    out = []
    with sync_playwright() as p:
        browser = {"chrome": lambda: p.chromium.launch(channel="chrome"), "webkit": p.webkit.launch}[engine]()
        for w, h, touch in screens:
            for scheme, zoom in (("light", 1), ("dark", 1.3)):  # 1.3: larger text in the browser settings
                page = browser.new_context(viewport={"width": w, "height": h}, has_touch=bool(touch), color_scheme=scheme).new_page()
                errors = []
                page.on("pageerror", lambda e: errors.append(str(e)))
                page.clock.install()
                page.goto(url)
                page.add_style_tag(content="#mock{display:none}")  # not part of the real page
                fits = 2 if zoom == 1 else int(min(w, h) >= 375)  # large text on the smallest screens may scroll; Stop stays
                if zoom != 1:
                    page.add_style_tag(content=f"html{{font-size:{16 * zoom}px!important}}")
                for state in ("idle", "standing", "offline", "pairing"):
                    if state == "standing":
                        page.evaluate("sim.d.h = 1100")
                    elif state == "offline":
                        page.evaluate("sim.d.down = 1")
                    elif state == "pairing":
                        page.evaluate("sim.d.down = 0; sim.d.state = 'pairing'")
                    page.clock.run_for(4500)
                    if state == "standing":
                        page.evaluate("document.getElementById('bsit').click()"); page.clock.run_for(1200)
                    bad = page.evaluate(CHECK, fits)
                    if state == "idle":
                        page.evaluate("scrollTo(0, 1e6)"); bad += ["scrolled: " + b for b in page.evaluate(CHECK, fits) if "Stop" in b]
                        page.evaluate("scrollTo(0, 0)")
                    if state == "idle":  # settings must never cover Stop or the presets
                        page.evaluate("document.getElementById('more').click()"); page.clock.run_for(900)
                        bad += ["settings open: " + b for b in page.evaluate("""() => ['stop', 'bsit', 'bstand', 'up', 'more'].filter(i => {
                            const b = document.getElementById(i), r = b.getBoundingClientRect();
                            return !b.contains(document.elementFromPoint(r.x + r.width / 2, r.y + r.height / 2)) }).map(i => i + ' is covered')""") if fits or "stop" in b]
                        page.evaluate("document.getElementById('more').click()")
                    if state == "standing":
                        page.evaluate("document.getElementById('stop').click()")
                    out.append((engine, f"{w}x{h}", f"text x{zoom}", state, bad + errors))
                page.context.close()
        browser.close()
    return out


def main(mockup, only=()):
    screens = [s for s in SCREENS if not only or f"{s[0]}x{s[1]}" in only]
    url = mockup.resolve().as_uri()
    with mp.Pool(4) as pool:
        done = [r for part in pool.imap_unordered(run, [(e, url, screens[i::4]) for e in ("chrome", "webkit") for i in range(4) if screens[i::4]], chunksize=1) for r in part]
    seen = {}
    for engine, size, zoom, state, bad in done:
        for b in bad:
            seen.setdefault((size, b), []).append(f"{engine}/{zoom}/{state}")
    for (size, b), where in sorted(seen.items(), key=lambda x: int(x[0][0].split("x")[0])):
        print(f"FAIL {size:10} {b}  [{len(where)}: {where[0]}]")
    print(f"{sum(not r[4] for r in done)} of {len(done)} layouts passed ({len(screens)} screens)")
    return any(r[4] for r in done)
