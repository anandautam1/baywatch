# /// script
# requires-python = ">=3.11"
# dependencies = ["playwright==1.66.1", "pillow"]
# ///
"""Build, test and photograph the small web pages the ESP32 serves.

    uv run ui_maker.py build          # mockup + what the ESP32 would serve
    uv run ui_maker.py test           # interaction tests, Chromium and WebKit
    uv run ui_maker.py shots          # screenshots for docs and issues

See README.md.
"""
import gzip
import pathlib
import re
import sys

HERE = pathlib.Path(__file__).parent
OUT = HERE / "build"
LIMIT = 9 * 1024  # gzipped bytes; raise it on purpose, not by accident


def trim(page: str) -> str:
    """Drop comments and indentation. Names stay readable; gzip does the rest."""
    page = re.sub(r"(?m)^\s*//.*$| // [^\n'\"]*$|^\s+", "", page)
    return re.sub(r"\n+(?=[.#}@:])", "", re.sub(r"\n{2,}", "\n", page))


def with_sim(page: str, sim: str) -> str:
    """Put the simulated desk in front of the page's own script."""
    head, controls, script = re.split(r"<!--(?:HEAD|CONTROLS|SCRIPT)-->\n", sim)[1:]
    for mark, new in (
        ("</title>\n", "</title>\n" + head),
        ("</section>\n</main>", controls + "</section>\n</main>"),
        ("<script>", script + "<script>"),
    ):
        assert page.count(mark) == 1, f"expected one {mark!r} in the page"
        page = page.replace(mark, new)
    return page.replace("</title>", " mockup</title>")


def build() -> None:
    OUT.mkdir(exist_ok=True)
    page = (HERE / "desk/page.html").read_text()
    sim = (HERE / "desk/sim.html").read_text()
    small = trim(page)
    packed = gzip.compress(small.encode(), 9, mtime=0)
    (OUT / "index.html").write_text(small)
    (OUT / "index.html.gz").write_bytes(packed)
    # The mockup runs the trimmed page, so the tests cover what the ESP32 serves.
    (OUT / "mockup.html").write_text(with_sim(small, sim))
    print(f"page {len(page.encode())} B, trimmed {len(small.encode())} B, gzipped {len(packed)} B (limit {LIMIT})")
    if len(packed) > LIMIT:
        sys.exit("page is over the size limit")


if __name__ == "__main__":
    command = sys.argv[1] if len(sys.argv) > 1 else "build"
    build()
    if command == "test":
        import test_desk
        sys.exit(test_desk.main(OUT / "mockup.html", sys.argv[2:]))
    if command == "shots":
        import shots
        shots.main(OUT / "mockup.html", HERE / "screenshots")
