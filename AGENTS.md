# Notes for AI assistants

Baywatch is a **garage bay** camera (not a lifeguard project): ESP-IDF
firmware for the M5Stack M5Cam. Read these first:

- `docs/overview.md`: what it is and the constraints (no PSRAM: RAM is tight)
- `docs/architecture.md`: tasks, camera lock, memory and socket budget
- `docs/decisions/`: why things are the way they are; check before changing them
- `docs/roadmap.md`: open questions waiting on the owner

## Commands

```bash
just build        # firmware in Docker (espressif/idf:v5.3.2)
just test         # host unit tests (GoogleTest)
just flash PORT   # flash from the host (Docker on macOS has no USB)
just monitor PORT # serial log
just model        # check docs/model/baywatch.sysml, redraw its SVGs (Java 21, Graphviz)
just docs         # Sphinx docs, Python 3.15, warnings are errors
```

## Rules

- `main` is protected: branch, PR, wait for **CI OK**, squash-merge.
- Wi-Fi credentials live only in git-ignored `sdkconfig.local`. Scan the
  staged diff for them before every commit.
- Host tests must also pass with GCC (CI runs Ubuntu 24.04), not just clang.
- Pure logic goes in a component without ESP-IDF dependencies, with host tests.
- **Document as you go**: every decision, hardware measurement or study goes
  into `docs/` in the same PR. Follow `docs/contributing-docs.md`; the
  project skill `.claude/skills/document-decisions` has the checklist.
- State what was verified on hardware and what was not.
