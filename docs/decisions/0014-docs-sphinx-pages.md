# 0014: Sphinx + MyST docs on GitHub Pages, written as we go

- **Status:** accepted
- **Date:** 2026-12-10

## Context
The project is built in conversations with an AI assistant. Decisions and
measurements made there would be lost unless written down where other
people and LLMs can read them.

## Decision
- Docs in `docs/` as Markdown (MyST) built by Sphinx 9.2 with the Furo theme,
  on **Python 3.15** (latest stable, 3.15.3 released 2026-10-09; 3.15.2 is
  the newest build available through uv at the time).
- Versions pinned in `docs/requirements.txt`.
- CI builds the docs with warnings as errors (part of `CI OK`); a separate
  workflow publishes `main` to GitHub Pages.
- `docs/llms.txt` (served at the site root) and `AGENTS.md` point LLMs to
  the right pages.
- A project skill (`.claude/skills/document-decisions`) makes AI assistants
  turn each piece of work into decision records, measurements and studies.

## Alternatives considered
- reStructuredText (as in t-2can-idf): fine for people, but Markdown is
  easier for LLMs to read and write.
- MkDocs: also good; Sphinx matches the sibling project.

## Consequences
Every PR that makes a decision should include its record; reviewers can ask
for it.
