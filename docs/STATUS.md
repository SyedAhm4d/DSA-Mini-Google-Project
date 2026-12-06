# STATUS.md — shared progress board

The single place to see what's done and what's left. **Every agent working in
this repo reads this first.** When your lane lands a feature, update YOUR OWN
section only (status + date + commit hash). Never edit another member's section —
outdated info here is worse than missing info. If your section is empty, append it with your decided roadmap and mark the progress.

Legend: ✅ done · 🟡 in progress · ⬜ not started · 📦 submitted

---

## Milestones

| Deliverable | Deadline | Status |
|---|---|---|
| Proposal | Nov 15 | 📦 submitted |
| Lexicon + forward + inverted index | Nov 29 | ✅ code ready — `assignment3.zip` packaged |
| Barrels (divide + load) | Dec 6 | ✅ code ready — `read_segment` does selective loading; thin `query` demo tool still useful to add |
| Complete submission | Dec 16 | ⬜ |
| Presentation & viva | Dec 18 | ⬜ |

---

## Ahmad — engine core (`engine/`)

| Item | Status | Notes |
|---|---|---|
| Binary formats (`formats.hpp`, Contract 2) | ✅ Nov 22 | packed structs + static_asserts |
| Tokenizer (ASCII + positions) | ✅ Nov 22 | stemming deferred |
| Lexicon + `lexicon.bin` writer/loader | ✅ Nov 22 | hash map interning, sequential word_ids |
| Forward / docs_meta / docs_text writers | ✅ Nov 22 | `DocStoreWriter`, backpatched headers |
| Inverted index + barrels writer | ✅ Nov 22 | sort-based inversion, `word_id % N` |
| `--barrels N` flag (1 = `inverted.bin`) | ✅ Nov 29 | both layouts verified, commit `1e975fc` |
| `inspect` read-back verifier | ✅ Nov 22 | stats / `--word` / `--doc` |
| Test fixture (300 real docs) | ✅ Nov 22 | `engine/tools/make_fixture.py` |
| `query` demo tool (lexicon → barrel seek → postings) | ✅ Dec 4 | `query_main.cpp` — selective segment loads + AND-intersect + bytes/files report |
| Galloping multi-word intersection | ✅ Dec 5 | exponential-probe `gallop()` in query_engine.cpp — verified 3-way AND on 103K corpus |
| `query_engine` module (reusable Engine API) | ✅ Dec 5 | extracted from query_main — CLI + future server share it; soft/expansion union merging built in |
| Query pipeline orchestrator | 🟡 | lookup → intersect ✅; rank handoff waits on scoring-interface agreement with Alisha |
| `server` boot (load lexicon/meta into RAM) | ⬜ | memory-budget proof lives here (target ~200 MB) |
| avgdl + stats persistence for BM25 | ✅ Dec 6 | `stats.bin` per Contract 2 §2g v0.2; indexer writes, inspect+Engine read |
| Snippet extraction (`<mark>` highlights) | ✅ Dec 6 | `snippets.*` — word-bounded matching, best-window picking, Contract 3 |
| Perf validation vs spec targets | ✅ Dec 6 | `docs/perf.md` — 1-word 1.6–71.9 ms, 5-word 23–75 ms; RAM measured at server run |

## Alisha — ETL, trie & ranking (`etl/` + ranker/trie in `engine/`)

| Item | Status | Notes |
|---|---|---|
| ETL `build_corpus.py` (Posts.xml → corpus.jsonl, Contract 1) | ✅ Nov 29 | 103,552 docs (incl. 7,039 unanswered questions), median 184 words, mean 261.6. Branch `feature/etl` |
| `pack_glove.py` (GloVe → binary for semantic search) | ⬜ | needed in December |
| Trie autocomplete (top-5 suggestions, < 100 ms) | ⬜ | target Dec 6 |
| Ranker: BM25 + metadata (score, views, recency) | ⬜ | waiting on `avgdl` from Ahmad |
| Semantic query expansion (GloVe) | ⬜ | target Dec 16 |
| NUST field-visit data in ETL (bonus) | ⬜ | if the data arrives |

## Rafay — API, ingestion & UI (`engine/` api additions + `web/`)

| Item | Status | Notes |
|---|---|---|


---

## Coordination notes

- **Blocked on Alisha**: real `corpus.jsonl` for full-corpus indexing (fixture
  covers dev/testing meanwhile).
- **Blocked on Ahmad**: `avgdl` persistence — Alisha's ranker needs it.
- **Rafay ↔ Ahmad**: engine/ is shared — Rafay adds NEW files only, never edits
  existing ones.
- **Cross-lane changes**: ask the member on WhatsApp — never self-modify.
