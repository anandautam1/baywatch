---
name: document-decisions
description: Turn the work done in a Baywatch session into docs: decision records, hardware measurements, studies, roadmap and API/config updates in docs/, built with Sphinx. Use after any change that makes a technical choice, measures something on hardware, researches options, or changes behaviour, an endpoint or an option; and whenever the user asks to document, write up, or explain decisions.
---

# Document decisions as we go

The Baywatch docs (`docs/`, Sphinx + MyST Markdown, published to GitHub
Pages) are the project's memory. Other people and other LLMs read them
instead of our chat. After each piece of work, abstract what happened into
the docs **in the same branch / PR as the code**.

## 1. Collect what happened

From the conversation and the diff, list:

- **Decisions**: any choice between options (library, pin, protocol, default,
  architecture, process). Include the options rejected and why.
- **Measurements**: anything measured on hardware or CI (RAM, fps, timings,
  error messages, test results), with the board and the date.
- **Studies**: research done without a final decision (web sources, datasheets).
- **Behaviour changes**: endpoints, options, NVS keys, boot output, commands.
- **Open questions** waiting on the owner.
- **Corrections**: anything an earlier doc claimed that turned out wrong.

## 2. Write it down

| What | Where |
|---|---|
| Decision | new `docs/decisions/NNNN-short-title.md` (next number), plus a row in `docs/decisions/index.md` |
| Changed decision | set the old record's status to `superseded by NNNN`; never delete it |
| Measurement | the relevant page (`hardware.md`, `web-api.md`, `architecture.md`) or a study, with date and board |
| Study | `docs/research/<topic>.md`, added to the Studies toctree in `docs/index.md` |
| Endpoint / option / NVS key | `web-api.md`, `configuration.md` |
| Done or new goal, open question | `roadmap.md` |
| Parts, ports, states or requirements change | `docs/model/baywatch.sysml`, then `just model` and commit `docs/model/svg/` |
| New page | also list it in `docs/llms.txt` |

Decision record template: see `docs/contributing-docs.md` (Status, Date,
Context, Decision, Alternatives considered, Consequences, Evidence).

## 3. Rules

- Facts only: say what was measured, on what, and when. Mark anything not
  verified on hardware as such. Do not round a guess into a fact.
- Link sources (docs, datasheets, PRs, CI runs).
- Never write secrets (Wi-Fi credentials, tokens) into docs.
- Write for someone new to the project: define terms, no chat references
  like "as discussed above".
- Dates are absolute (YYYY-MM-DD).

## 4. Check

```bash
just docs   # Sphinx with Python 3.15; warnings are errors (same as CI)
```

Fix every warning. Then mention the new or changed doc pages in the PR
description.
