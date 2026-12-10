# 0009: Protected `main` with one required check, `CI OK`

- **Status:** accepted
- **Date:** 2026-12-10

## Context
The goal is a "software factory": every change goes through the same
automated checks before reaching `main`.

## Decision
- `main` requires a pull request (0 approvals: solo project), the `CI OK`
  check, an up-to-date branch, linear history and resolved conversations;
  enforced for admins; no force pushes or deletion.
- `CI OK` is a job that needs all other jobs, so adding a job never requires
  changing branch protection.
- Squash merges only; branches are deleted on merge. Dependabot keeps GitHub
  Actions up to date.

## Alternatives considered
- Requiring each job by name: every new job means editing the protection.
- Requiring an approval: impossible to satisfy alone.

## Consequences
Even the owner cannot push to `main` directly.

## Evidence
A direct push was rejected (`GH006: Protected branch update failed`). The
first CI run failed the gate on a GCC-only warning, fixed through PR #3.
