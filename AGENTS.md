# AGENTS.md — Rules for AI coding agents

Read this **before writing any code**. It defines hard constraints you will otherwise
violate. These rules apply to every agent (Devin, Windsurf, Antigravity, Cursor,
Copilot) and every human contributor.

## What this project is

A file-based search engine over ~103K merged Stack Exchange Gaming Q&A articles —
a university Data Structures & Algorithms project. Grading is per-person in a viva:
**whoever's name is on a component must be able to explain every line of it.**
Write clear, explainable code. Clarity beats cleverness, always.

Key docs: `docs/project-description.pdf` (spec) · `docs/pipeline.md` (architecture)
· **`docs/CONTRACTS.md` (file formats & API shapes — source of truth)**

## Hard constraints (graded — violating any of these loses marks)

1. **NO databases.** No SQLite, RocksDB, LevelDB, Redis, Mongo, duckdb, etc. for the
   lexicon / forward index / inverted index. Custom flat binary files only.
   (JSON parsing libs for the *corpus* are fine; the *indexes* must be our own files.)
2. **NO LLMs / transformer models** anywhere in the pipeline. Semantic search is
   implemented ONLY with static GloVe `glove.6B.50d` vectors loaded as a binary matrix.
3. **RAM ≤ 4 GB** total at query time (the GloVe matrix counts toward this).
   Target design footprint is ~200 MB — stay near it.
4. **Latency targets**: autocomplete < 100 ms · 1-word query < 500 ms ·
   5-word query < 1.5 s · new-doc indexing < 60 s and non-blocking.
5. The **inverted index must stay on disk** in barrel files. Only lexicon, trie,
   docs_meta, GloVe, and the delta index live in RAM. Never load a full barrel into
   memory "for simplicity" — the whole point is `seekg` to a known offset.
6. Ingestion must support all **3 input forms**: JSON file, `.txt` file, manual UI form.

## Architecture boundaries

```
etl/    Python 3  — streams Posts.xml → corpus.jsonl; packs GloVe → glove_50d.bin
engine/ C++20     — indexer (writes binary indexes) + query engine + HTTP API + delta ingest
web/    React 18 + Vite + Tailwind — talks to engine only via the REST contract
```

Layers communicate ONLY through the contracts in `docs/CONTRACTS.md`. Do not invent
new fields, change byte layouts, or add endpoints without updating CONTRACTS.md
in the same commit and flagging it to the team.

## Ownership lanes (default write boundaries)

| Path              | Owner  | Agent tasks may touch this only if the task is assigned to that owner |
|-------------------|--------|------------------------------------------------------------------------|
| `etl/`            | Alisha | Python ETL, glove packer                                               |
| `engine/` core    | Ahmad  | tokenizer, lexicon, forward/inverted index, barrels, intersection      |
| `engine/` api+ingest / `web/` | Rafay | HTTP endpoints, delta index, React UI                    |
| `docs/CONTRACTS.md` | all  | changes require team agreement                                         |

A task assigned to one lane must not rewrite files in another lane "to make it work" —
report the cross-lane need instead.

## Team routing (MANDATORY before starting work)

Identify which member you are working with, then **read their lane briefing and
docs/STATUS.md before touching anything**:

| Member      | Lane files                              | You MUST read first                          |
|-------------|-----------------------------------------|----------------------------------------------|
| **Alisha**  | `etl/` only                             | `etl/AGENTS.md` + `docs/STATUS.md`           |
| **Rafay**   | `engine/` api+ingest additions, `web/`  | `web/AGENTS.md` + `docs/STATUS.md`           |
| **Ahmad**   | `engine/` core (indexer/query/formats)  | `docs/STATUS.md`                             |

**Escalation rule**: if completing a task would require changing files in another
member's lane, or changing a contract — **STOP and ask the team member via
WhatsApp**. Never self-modify another lane's code or silently extend a contract.

**Progress board**: `docs/STATUS.md` is the shared record of what's done and
what's left. Read it at session start. When your lane lands a feature, update
**only your own section** (status + date + commit). Never edit another member's
section for them.

## Code style

**C++** (`engine/`)
- C++20, must compile warning-light on MSVC *and* MinGW/GCC (`-Wall -Wextra`).
- RAII everywhere; no raw `new`/`delete`; use `std::filesystem`, `std::fstream`,
  fixed-width ints (`uint32_t` etc.) for all on-disk structures.
- All binary file I/O is **little-endian, packed structs** — `static_assert(sizeof(...))`
  every on-disk struct. Byte layouts live ONLY in CONTRACTS.md.
- Locking: `std::shared_mutex` — shared for queries, unique only for delta inserts.
  Keep the unique-lock section microscopic (in-memory inserts only; never disk I/O).

**Python** (`etl/`)
- Python 3.10+, type hints, stdlib + `orjson` only (see `etl/requirements.txt`).
- **Streaming only**: `iterparse`, `elem.clear()`, line-by-line file reads.
  RAM during ETL must stay ≲ 15 MB. Never `ET.parse` the full Posts.xml.

**React** (`web/`, once scaffolded)
- React 18 + Vite + Tailwind. 30 ms debounce on autocomplete input.

**General**
- Small functions, early returns, no dead code, no commented-out experiments.
- Comment *why*, not *what* — especially byte layouts, lock scope, and math
  (BM25 constants, normalization choices).
- Don't add dependencies without asking. C++ deps are **header-only**, vendored in
  `engine/third_party/` (cpp-httplib, nlohmann/json). No package managers yet.

## Git rules for agents

- Commit format `area: imperative change` (`engine:`, `etl:`, `web:`, `docs:`).
- NEVER commit anything under `data/` (except READMEs), build output, `node_modules`,
  `.venv`, or any `*.bin`/`*.jsonl`. `.gitignore` covers this — do not circumvent it.
- Never commit secrets or API keys (there shouldn't be any — no external APIs allowed).
- Do not push or create remotes on your own.

## Verification before claiming done

- C++: it compiles on MSVC or MinGW with no new warnings; if a small test exists, run it.
- Python: `python -m py_compile` at minimum; ETL must run within its RAM budget.
- If you changed an interface: CONTRACTS.md updated in the same commit?
- State plainly what you could NOT verify.
