# Writing the docs

These docs are the project's memory. Every change that makes a technical
choice, measures something, or researches an option leaves a trace here, so
that a person or an LLM can pick the project up without the original chat.

## Where things go

| You did | Write |
|---|---|
| Chose between options (library, pin, protocol, default value) | a decision record in `docs/decisions/` |
| Measured something on hardware | the numbers in the relevant page (`hardware.md`, `web-api.md`, a study) with the date |
| Researched options without deciding | a study in `docs/research/` |
| Changed behaviour, an endpoint, or an option | update `web-api.md`, `configuration.md`, `architecture.md` |
| Finished or added a goal | `roadmap.md` |

## Decision records

File `docs/decisions/NNNN-short-title.md`, next free number, added to the
list in `docs/decisions/index.md`:

```markdown
# NNNN: Title

- **Status:** accepted | proposed | superseded by NNNN
- **Date:** YYYY-MM-DD

## Context
What problem, which constraints, what we knew.

## Decision
What we chose.

## Alternatives considered
What else, and why not.

## Consequences
What it costs, what it enables, what to watch.

## Evidence
Measurements, logs, links, PRs.
```

## Rules

- Facts, not hopes: say what was measured, on what, and when. Mark anything
  not verified on hardware.
- Link sources (datasheets, docs, PRs).
- Never include secrets (Wi-Fi credentials, tokens).
- `just docs` must pass: warnings are errors in CI.
- When the system changes (parts, ports, states, requirements), update `docs/model/baywatch.sysml`, run `just model` and commit the SVGs ({doc}`system-model`).
