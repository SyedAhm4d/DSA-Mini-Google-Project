# DSA Search Engine

File-based search engine over ~103K merged Stack Exchange Gaming (Arqade) Q&A articles.
CS-250 Data Structures & Algorithms semester project — SEECS, NUST.

**No databases.** Lexicon, forward index, and a 64-barrel inverted index are custom
binary files written and read by our own C++ code.

## Pipeline

```
Posts.xml ──[Python ETL]──► corpus.jsonl ──[C++ indexer]──► lexicon.bin
glove.6B.50d.txt ──[Python]──► glove_50d.bin               + forward.bin
                                                           + barrels/ (64 files)
                                                           + docs_meta.bin
                                                           + docs_text.bin
                                                           │
            ┌───────────────[C++ engine + HTTP API]◄───────┘
            ▼
   React UI  ◄── /autocomplete · /search · /ingest
```

## Repo map

| Path         | Contents                                              | Primary owner |
|--------------|-------------------------------------------------------|---------------|
| `docs/`      | Spec, proposal, architecture, **CONTRACTS.md**        | everyone      |
| `etl/`       | Python streaming ETL (Posts.xml → corpus.jsonl)       | Alisha        |
| `engine/`    | C++20 indexer, barrels, query engine, HTTP API        | Ahmed · Rafay |
| `web/`       | React 18 + Vite + Tailwind frontend (to be scaffolded)| Rafay         |
| `data/`      | Datasets & generated index files — **gitignored**     | —             |

## Team

- **Syed Ahmed Mujtaba** — Core engine & indexer
- **Alisha Sifat** — ETL, trie & ranking
- **Abdul Rafay** — API, ingestion & UI

## Key docs

- `docs/project-description.pdf` — official spec, grading, deadlines
- `docs/proposal.pdf` — our approved proposal
- `docs/pipeline.md` — full architecture draft
- **`docs/CONTRACTS.md` — the three interface contracts. Source of truth.**
- `AGENTS.md` — rules for AI coding agents (and worth a read for humans)
- `CONTRIBUTING.md` — commit style & collaboration rules
- `data/README.md` — where to download Posts.xml + GloVe

## Quickstart (planned)

```bash
# 1. one-time data prep
python etl/src/build_corpus.py     # Posts.xml → data/processed/corpus.jsonl
python etl/src/pack_glove.py       # glove.6B.50d.txt → data/processed/glove_50d.bin

# 2. build & run C++ engine (indexes + serves)
cd engine && cmake -B build && cmake --build build --config Release

# 3. frontend (once scaffolded)
cd web && npm install && npm run dev
```

## Deadlines

| Date      | Deliverable                          |
|-----------|--------------------------------------|
| Nov 29    | Lexicon + forward + inverted index   |
| Dec 6     | Barrels                              |
| Dec 16    | Complete submission + deployment     |
| Dec 18    | Presentation & viva                  |
