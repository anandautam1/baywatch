# 0015: System model in SysML v2, rendered by the official pilot kernel

- **Status:** accepted
- **Date:** 2026-12-10

## Context
The docs explained the system in prose and tables. The owner asked for more
useful diagrams of the system and of a typical garage installation, using
SysML v2, rendered on the Sphinx site. Hand-drawn diagrams go stale when
the code changes, and nobody checks them.

## Decision
- One SysML v2 textual model, `docs/model/baywatch.sysml`, is the source of
  truth. It describes ports, hardware, the typical garage, firmware parts,
  the motion detector state machine and action flow, requirements, and the
  planned door control.
- Diagrams are drawn by the **SysML v2 Pilot Implementation** Jupyter kernel
  (the OMG reference implementation, release 2026-10, kernel 0.64.0,
  EPL-2.0). `docs/model/render.py` drives the kernel headless through
  `jupyter_client` and saves the output of `%viz` as SVG. The kernel zip is
  pinned by URL and SHA-256.
- The SVGs are committed (`docs/model/svg/`), so a local docs build needs no
  Java. CI's docs job and the Pages build re-render them first (Java 21 +
  Graphviz). A model error fails `CI OK`, and the published site always
  matches the model.
- Interconnection views with many ports use `--style=LR`. With the default
  top-down layout, port labels were stacked on top of each other.

## Alternatives considered
- **Mermaid or PlantUML by hand:** no SysML v2 semantics and no validation,
  so it is a drawing, not a model.
- **Run the kernel inside Sphinx (an extension):** every docs build would
  need Java, including local ones. Rendering is a separate step instead.
- **Check that the committed SVGs are current in CI:** not possible as a
  byte diff. Two renders of the same model differ, because each SVG gets new
  element IDs. Re-rendering before publishing solves the same problem.
- **A VS Code extension as renderer:** good for editing, but not scriptable
  in CI. See {doc}`../system-model` for the options.

## Consequences
- Changing the system means changing the model in the same PR. Then run
  `just model` and commit the SVGs.
- CI downloads the 126 MB kernel zip, cached by version. Bumping the pilot
  release means changing the URL and hash in `render.py`; the CI cache key follows that file.
- The pilot's automatic layout is limited: labels of ports that sit side by
  side still overlap a little.

## Evidence
- 2026-12-10, macOS, OpenJDK 21, Graphviz: the model loads with no errors,
  and all 7 views render. The first attempt failed because `view` and `frame`
  are reserved words in SysML v2. Those parts were renamed.
- Re-rendering the same model gave different bytes for all 7 SVGs.
