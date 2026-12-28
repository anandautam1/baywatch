# Software factory

How changes get from an idea to the device.

## Flow

```
branch ─▶ just test + just build (+ hardware check) ─▶ PR ─▶ CI ─▶ "CI OK" green ─▶ squash merge
```

1. Branch from `main`.
2. Change code **and** docs (decisions and studies go in `docs/`, see
   {doc}`contributing-docs`).
3. Open a PR with the template checklist (tests, build, hardware, secrets).
4. CI must pass; then squash-merge and the branch is deleted.

## CI (`.github/workflows/ci.yml`)

| Job | What |
|---|---|
| Host unit tests | GoogleTest on Ubuntu 24.04 with GCC (`-Wall -Wextra -Werror`) |
| Firmware build (default) | `espressif/idf:v5.3.2`, no PSRAM; fails on warnings in project code |
| Firmware build (psram) | same, with `ci/sdkconfig.psram` |
| Desk firmware (lite, oled) | `apps/desk` in `espressif/idf:v5.5.5`; fails on warnings in project code ({doc}`desk`) |
| Desk firmware (matter) | Pinned esp-matter image; same warning check; **not** part of CI OK (the image is ~24 GB unpacked) |
| Docs | SysML v2 model checked and diagrams redrawn (Java 21, Graphviz), then Sphinx with Python 3.15, warnings are errors |
| **CI OK** | passes only if all of the above pass: the one required check |

Firmware binaries are attached to each run as artifacts. The docs site is
published to GitHub Pages from `main` by `.github/workflows/docs.yml`.

## Branch protection on `main`

| Rule | Setting |
|---|---|
| Pull request required | yes, 0 approvals (solo project) |
| Required check | `CI OK`, branch must be up to date |
| Applies to admins | yes |
| Linear history, no force push, no deletion | yes |
| Conversations resolved before merge | yes |

Verified: a direct `git push origin main` is rejected with `GH006: Protected
branch update failed`. See {doc}`decisions/0009-branch-protection-and-ci-gate`.

## What CI has caught

- PR #3: `if (x) EXPECT_LT(...)` is fine on Apple clang but fails GCC's
  `-Wdangling-else` (gtest macros expand to if/else). Now the host tests are
  also run in an `ubuntu:24.04` container before pushing.
