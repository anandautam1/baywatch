# Contributing

`main` is protected. Every change goes through a pull request:

1. Branch from `main`: `git switch -c my-change`
2. Make the change. Run `just test` and `just build` locally. Record any
   decision, measurement or study in `docs/` (see `docs/contributing-docs.md`)
   and check it with `just docs`.
3. Push and open a PR: `gh pr create --fill`
4. CI runs the host unit tests and builds both firmware variants. The PR can
   be merged once the **CI OK** check is green.
5. Squash-merge, then delete the branch.

Firmware binaries for every CI run are attached to the run as artifacts
(`firmware-default`, `firmware-psram`).

## Rules

- Logic that can run without hardware goes in a component with no ESP-IDF
  dependency (like `components/motion`) and gets host tests in `tests/host`.
- Project code builds without compiler warnings; CI fails on them.
- Never commit Wi-Fi credentials. Put them in `sdkconfig.local` (git-ignored).
