"""Make the desk page small enough to serve: drop comments and indentation, gzip.

    python3 pack_page.py web/index.html index.html.gz

Runs in every firmware build (main/CMakeLists.txt), so standard library only.
The page tests (apps/tools/ui_maker) use the same trim().
"""
import gzip
import pathlib
import re
import sys

LIMIT = 11 * 1024  # gzipped bytes; raise it on purpose, not by accident


def trim(page: str) -> str:
    """Names stay readable; gzip does the rest."""
    page = re.sub(r"(?m)^\s*//.*$| // [^\n'\"]*$|^\s+", "", page)
    return re.sub(r"\n+(?=[.#}@:])", "", re.sub(r"\n{2,}", "\n", page))


def pack(page: str) -> bytes:
    return gzip.compress(trim(page).encode(), 9, mtime=0)


if __name__ == "__main__":
    source = pathlib.Path(sys.argv[1]).read_text(encoding="utf-8")
    packed = pack(source)
    pathlib.Path(sys.argv[2]).write_bytes(packed)
    print(f"desk page: {len(source.encode())} bytes, {len(packed)} gzipped (limit {LIMIT})")
    if len(packed) > LIMIT:
        sys.exit("the page is over the size limit in tools/pack_page.py")
