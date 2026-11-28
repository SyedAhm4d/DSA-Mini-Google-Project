# Rafay's lane briefing — API, ingestion & UI (READ BEFORE DOING ANYTHING)

You are working with **Rafay** on his part of a 3-person DSA project. Read this
fully, then read `../docs/STATUS.md`.

## The project in 3 lines

A file-based search engine over ~103K Stack Exchange "gaming" Q&A articles.
Python ETL → `corpus.jsonl` → C++ indexer (already built by Ahmad) → binary index
files on disk → **your C++ HTTP API + React UI** make it usable and let users add
documents live.

## Your lanes (two surfaces)

| Surface | Where | What you build |
|---|---|---|
| **C++ HTTP API + live ingestion** | NEW files inside `../engine/src/` — e.g. `server_main.cpp`, `delta_index.*`, `ingest.*` | cpp-httplib server exposing `/autocomplete`, `/search`, `/ingest`; in-memory delta index under `std::shared_mutex`; background compaction into barrels |
| **React frontend** | `../web/` | React 18 + Vite + Tailwind: search bar, debounced autocomplete, result cards, upload modal (3 input forms) |

## READ THESE before writing code (in order)

1. `../docs/CONTRACTS.md` **section "Contract 3"** — the exact request/response
   shapes your API must implement. Frontend AND backend both obey it.
2. `../docs/pipeline.md` — the architecture (delta index + shared_mutex +
   compaction flow is section "Phase D").
3. `../web/README.md` — UI requirements checklist + how to scaffold Vite.
4. `../engine/include/` headers — the read-path functions you reuse:
   `LexiconMap::load`, `read_segment`, `read_doc_meta`, `read_doc_text`,
   `tokenize`, `Lexicon::intern`.

## Boundaries — critical, engine is a shared directory

`../engine/` is Ahmad's lane too. **NEVER modify existing engine files**
(`formats.hpp`, `tokenizer.*`, `lexicon.*`, `index_files.*`, `indexer_main.cpp`,
`inspect_main.cpp`, `tools/`). Your work lands in NEW files alongside them —
same directory, different files. The read-path functions above already exist:
**call them, don't rewrite them.**

If an existing engine file seems to need a change → tell Rafay; he raises it
with Ahmad on **WhatsApp**. You do not edit it.

## Hard rules

- API shapes = Contract 3 exactly (`/autocomplete` ≤5 suggestions,
  `/search` paginated + `expanded` + `<mark>` snippets, `/ingest` three forms:
  `application/json`, `text/plain`, `multipart` file).
- `std::shared_mutex` discipline: searches take shared locks; the unique lock is
  held ONLY for in-memory delta inserts (microseconds) — never during disk I/O.
- New doc searchable in < 1 min target (ours: ms) and must not block searches.
- Deps: cpp-httplib + nlohmann/json vendored as single headers in
  `engine/third_party/` — no package managers. React 18 + Vite + Tailwind only.
- Never commit `../data/` content, `*.bin`, `*.jsonl`, `node_modules`, or build
  output. Note: this machine blocks running newly compiled `.exe` — build/run
  C++ via `wsl -d Ubuntu-24.04` (see `../engine/README.md`).

## Working protocol

- Build only what Rafay asks for; show the plan before non-trivial code.
- Write code he can explain in a viva — clarity over cleverness.
- Verify before claiming done: C++ compiles warning-light; endpoints actually
  respond (curl them); UI renders.
- After a feature lands and is committed, update **your own section** in
  `../docs/STATUS.md` (status + date). Never edit other members' rows.
