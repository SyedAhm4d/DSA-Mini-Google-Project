# Contributing

How we work together. Short version: **small commits, clear messages, stay in your lane,
never commit data or build output.**

## Commits

The spec grades our git history (20+ meaningful commits, every member committing).

- **Commit small and often** — one logical change per commit. "add barrel writer" ✅,
  "finished engine" ❌.
- **Message format**: `area: what changed` in imperative mood —
  `engine: write sorted posting lists to barrel files`
  `etl: merge answers into parent question`
  `web: add autocomplete dropdown`
  `docs: bump corpus.jsonl schema to v0.2`
- Areas: `engine`, `etl`, `web`, `docs`, `repo`.
- **Commit as yourself** — your commits are your graded contribution. Don't let an
  agent commit under someone else's identity.

## Ownership lanes

Work inside your area (see README repo map). Need a change in someone else's lane?
Talk first, or ask them to make it. Shared files (`CONTRACTS.md`, `README.md`) are
edited only after team agreement.

## The contracts rule

`docs/CONTRACTS.md` defines how our three layers talk to each other
(corpus.jsonl schema, binary file layouts, API shapes). **If you change a format,
update CONTRACTS.md in the same commit** and tell the team. Breaking a contract
silently is the fastest way to waste everyone's week.

## What never goes in git

- `data/raw`, `data/processed`, `data/index` — datasets and generated indexes
  are huge and reproducible; everyone generates their own locally.
- Build output (`build/`, `*.exe`, `node_modules/`, `.venv/`).
- `.gitignore` already covers all of this — don't force-add around it.

## Working with AI agents

- Point them at `AGENTS.md` — it has the constraints they'll otherwise violate.
- Agents write code; **you own it**. Read it, understand it, be ready to explain
  it in the viva. If you can't explain a line, it doesn't get committed.
- Verify before committing: does it build? Does the smallest relevant test pass?

## When we add the GitHub remote

For now we're on local git. Once the remote exists: push daily, keep `main`
always-buildable, do bigger work on `feature/<thing>` branches merged with a
quick teammate review.
