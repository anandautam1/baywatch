#!/usr/bin/env python3
"""Turn a desk build's timing logs into one Chrome/Perfetto trace + a summary.

    python3 apps/desk/tools/build-trace.py apps/desk/build-matter [phases.txt]

Reads, from the build directory:
  - cmake-trace.json        CMake configure (--profiling-format=google-trace)
  - .ninja_log              ESP-IDF + esp_matter compile/link steps
  - esp-idf/chip/.ninja_log Matter SDK (gn) steps, nested inside chip_gn-build
and optionally a phases file (lines "name start_s end_s", wall clock) written
by `just desk-build-profile` for the outer steps (docker, configure, build,
upload). Writes build-trace.json: open it at https://ui.perfetto.dev.

Only the last run in each .ninja_log is used (ninja appends one line per
finished step; a new run starts where end times drop back).
"""
import collections
import json
import os
import sys


def last_run(path):
    rows = []
    try:
        with open(path) as f:
            for line in f:
                if line.startswith("#"):
                    continue
                a = line.rstrip("\n").split("\t")
                if len(a) >= 4:
                    rows.append((int(a[0]), int(a[1]), a[3]))
    except FileNotFoundError:
        return []
    # ninja appends a line when a step finishes, so end times rise within a
    # run; a drop in end time marks the start of a new run
    start = 0
    for i in range(1, len(rows)):
        if rows[i][1] < rows[i - 1][1] - 1000:
            start = i
    return rows[start:]


def lanes(rows):
    """Give each step a lane (tid) so overlapping steps sit on separate rows."""
    ends, out = [], []
    for s, e, p in sorted(rows):
        for i, end in enumerate(ends):
            if end <= s:
                ends[i] = e
                out.append((s, e, p, i))
                break
        else:
            ends.append(e)
            out.append((s, e, p, len(ends) - 1))
    return out


def category(p):
    if "/main/" in p or p.startswith("esp-idf/main"):
        return "main (our code)"
    if "linak" in p:
        return "linak (our code)"
    if p.endswith((".elf", ".bin", ".map")) or (p.endswith(".a") and "libCHIP" not in p):
        return "link / archive"
    if "connectedhomeip" in p or "chip" in p.split("/")[0:2]:
        return "Matter SDK"
    if "esp_matter" in p:
        return "esp_matter"
    for k, name in (("bt/", "NimBLE"), ("mbedtls", "mbedtls"), ("lwip", "lwIP"),
                    ("wifi", "Wi-Fi"), ("mdns", "mDNS"), ("bootloader", "bootloader")):
        if k in p:
            return name
    return "other ESP-IDF"


def main():
    d = sys.argv[1]
    phases = sys.argv[2] if len(sys.argv) > 2 else None
    events = []
    pid_names = {1: "outer phases", 2: "CMake configure", 3: "ninja: ESP-IDF + esp_matter",
                 4: "ninja: Matter SDK (gn)"}

    # outer phases (wall clock, seconds since the first phase started)
    t0_us = 0
    phase_rows = []
    if phases and os.path.exists(phases):
        with open(phases) as f:
            for line in f:
                name, s, e = line.split()
                phase_rows.append((name, float(s), float(e)))
        base = min(s for _, s, _ in phase_rows)
        for name, s, e in phase_rows:
            events.append({"name": name, "ph": "X", "pid": 1, "tid": 0,
                           "ts": (s - base) * 1e6, "dur": (e - s) * 1e6})
            if name == "build":
                t0_us = (s - base) * 1e6

    # CMake configure trace: Begin/End pairs per thread. The full trace has
    # ~1M events; keep spans of 20 ms or more in our trace, and sum time by
    # source location for the summary.
    cm = os.path.join(d, "cmake-trace.json")
    cmake_span = None
    by_loc = collections.Counter()
    if os.path.exists(cm):
        with open(cm) as f:
            tr = json.load(f)
        tr = tr["traceEvents"] if isinstance(tr, dict) else tr
        stacks = collections.defaultdict(list)
        spans = []
        for e in tr:
            if e.get("ph") == "B":
                stacks[e.get("tid", 0)].append(e)
            elif e.get("ph") == "E" and stacks[e.get("tid", 0)]:
                b = stacks[e.get("tid", 0)].pop()
                spans.append((b, e["ts"] - b["ts"], len(stacks[e.get("tid", 0)])))
            elif e.get("ph") == "X":
                spans.append((e, e.get("dur", 0), 0))
        if spans:
            base = min(b["ts"] for b, _, _ in spans)
            cmake_span = max(b["ts"] + dur for b, dur, _ in spans) - base
            cmake_span /= 1e6
            for b, dur, depth in spans:
                if dur >= 20000:
                    events.append({"name": b.get("name", "?"), "ph": "X", "pid": 2, "tid": depth,
                                   "ts": t0_us + b["ts"] - base, "dur": dur,
                                   "args": b.get("args", {})})
                a = b.get("args") or {}
                # what the time is spent on: top-level calls in the project
                # files and in ESP-IDF's build system (depth <= 2)
                if depth <= 2 and dur >= 100000:
                    loc = a.get("location", "")
                    loc = loc.replace("/opt/espressif/esp-idf/", "IDF/").replace("/opt/esp/idf/", "IDF/")
                    loc = loc.replace("/project/", "")
                    key = f"{b.get('name', '?')}({str(a.get('functionArgs', ''))[:40]}) @ {loc}"
                    by_loc[key] = max(by_loc[key], dur / 1e6)

    # ninja logs; place them after the build phase start (ninja's own clock)
    build_phase = next(((s, e) for n, s, e in phase_rows if n == "build"), None)
    idf = last_run(os.path.join(d, ".ninja_log"))
    chip = last_run(os.path.join(d, "esp-idf", "chip", ".ninja_log"))
    idf_end = max((e for _, e, _ in idf), default=0)
    idf_off = 0.0
    if build_phase and idf:
        # ninja's run ends near the end of the build phase
        idf_off = (build_phase[1] - min(s for _, s, _ in phase_rows)) * 1e6 - idf_end * 1e3
    gn_step = next(((s, e) for s, e, p in idf if p.endswith("chip_gn-build") or "chip_gn-build" in p), None)
    chip_off = idf_off + (gn_step[0] * 1e3 if gn_step else 0)
    for pid, rows, off in ((3, idf, idf_off), (4, chip, chip_off)):
        for s, e, p, lane in lanes(rows):
            events.append({"name": p.split("/")[-1], "cat": category(p), "ph": "X", "pid": pid,
                           "tid": lane, "ts": off + s * 1e3, "dur": (e - s) * 1e3,
                           "args": {"output": p}})
    for pid, name in pid_names.items():
        events.append({"name": "process_name", "ph": "M", "pid": pid, "args": {"name": name}})

    out = os.path.join(d, "build-trace.json")
    with open(out, "w") as f:
        json.dump({"traceEvents": events, "displayTimeUnit": "ms"}, f)

    # summary
    print(f"trace: {out}  (open at https://ui.perfetto.dev)\n")
    if phase_rows:
        print("Outer phases (wall):")
        for n, s, e in phase_rows:
            print(f"  {n:22s} {e - s:7.1f} s")
        print()
    if cmake_span is not None:
        print(f"CMake configure: {cmake_span:.1f} s  (longest calls, nested ones included in their parent)")
        for k, v in by_loc.most_common(10):
            print(f"  {v:6.1f} s  {k[:110]}")
        print()
    for name, rows in (("ninja ESP-IDF + esp_matter", idf), ("ninja Matter SDK (gn)", chip)):
        if not rows:
            continue
        span = (max(e for _, e, _ in rows) - min(s for s, _, _ in rows)) / 1000
        cpu = sum(e - s for s, e, _ in rows) / 1000
        print(f"{name}: {len(rows)} steps, wall {span:.1f} s, CPU {cpu:.0f} s (x{cpu / span if span else 0:.1f})")
        cat = collections.Counter()
        for s, e, p in rows:
            cat[category(p)] += (e - s) / 1000
        for k, v in cat.most_common(8):
            print(f"  {k:22s} {v:7.1f} s CPU  {100 * v / cpu if cpu else 0:4.0f} %")
        print("  slowest steps:")
        for s, e, p in sorted(rows, key=lambda r: r[0] - r[1])[:5]:
            print(f"    {(e - s) / 1000:6.1f} s  {p.split('/')[-1][:72]}")
        print()


if __name__ == "__main__":
    main()
