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
| Barrels (divide + load) | Dec 6 | 📦 packaged — `submission_barrels.zip` (divide + selective-load `query` demo) |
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
| Query pipeline orchestrator | 🟡 | Engine API + intersect + soft-union done; rank call awaits Alisha's `dsa_rank_doc` |
| `server` boot (load lexicon/meta into RAM) | ⬜ | Rafay's `server_main` over `dsa::Engine` — my side ready; memory-budget proof lives there |
| avgdl + stats persistence for BM25 | ✅ Dec 6 | `stats.bin` per Contract 2 §2g v0.2; indexer writes, inspect+Engine read |
| Snippet extraction (`<mark>` highlights) | ✅ Dec 6 | `snippets.*` — word-bounded matching, best-window picking, Contract 3 |
| Perf validation vs spec targets | ✅ Dec 6 | `docs/perf.md` — 1-word 1.6–71.9 ms, 5-word 23–75 ms; RAM measured at server run |

## Alisha — ETL, trie & ranking (`etl/` + ranker/trie in `engine/`)

| Item | Status | Notes |
|---|---|---|
| ETL `build_corpus.py` (Posts.xml → corpus.jsonl, Contract 1) | ✅ Nov 29 | 103,552 docs (incl. 7,039 unanswered questions), median 184 words, mean 261.6. Branch `feature/etl` |
| `pack_glove.py` (GloVe → binary for semantic search) | ✅ Dec 11 | streams glove.6B.50d.txt → `data/index/glove_50d.bin` + `.vocab` (Contract 2 §2f): 400,001 words, L2-normalized, 76.3 MB, backpatched header. Branch `feature/semantic` |
| Trie autocomplete (top-5 suggestions, < 100 ms) | ✅ Dec 5 | `engine/include/trie.hpp`, `engine/src/trie.cpp`; test tool `autocomplete_main.cpp`. 190,142 words, 606,231 nodes, built in ~1.2 s; lookup ~0.016 ms. Branch `feature/trie` |
| Ranker: BM25 + metadata (score, views, recency) | ✅ Dec 11 | `engine/include/ranker.hpp`, `engine/src/ranker.cpp`: `dsa_rank_doc` per the agreed seam. BM25 (k1=1.2, b=0.75) × metadata boost ≤ +30% (votes 0.15, views 0.10, recency 0.05). `rank_test_main.cpp`: 16 hand-calculated checks pass. Wiring into the query engine: Ahmad. Branch `feature/ranker` |
| Semantic query expansion (GloVe) | ✅ Dec 11 | `engine/include/glove.hpp`, `engine/src/glove.cpp`: `expand_term()` = up to 2 neighbours with cosine ≥ 0.70 that exist in the lexicon; words in > 10% of docs not expanded. Loads in ~0.3–0.6 s, ~70 ms per expanded word. Test tool `semantic_main.cpp`. Wiring into /search: Ahmad/Rafay. Branch `feature/semantic` |
| Full article view (`GET /doc`) | ✅ Dec 16 | Cross-lane (engine API + web): clicking a result shows the whole question and every answer. 603 docs checked against corpus.jsonl. Contract v0.3 |
| Home page, highlights, dataset tab | ✅ Dec 16 | Cross-lane (engine + web): `/popular` fills the home page, opened articles highlight query and GloVe words, Dataset tab. Search skips word positions it never used (`read_postings`). Contract v0.6 |
| Semantic search on/off switch | ✅ Dec 16 | Cross-lane (engine API + web): `/search` takes `semantic=0` to skip GloVe expansion; switch under the search box, on by default. Contract v0.5 |
| Delta compaction (`compactor.*`) | ✅ Dec 16 | Cross-lane (engine): background merge of uploads into the barrels. Result is byte-identical to a full rebuild; 30/30 kill-during-compaction tests recovered; on 103K docs ~3 s in the background, ~0.2 s swap (laptop). Contract v0.4 |
| NUST field-visit data in ETL (bonus) | ❌ dropped Dec 15 | field-visit dataset not available; project uses the gaming corpus only |

## Rafay — API, ingestion & UI (`engine/` api additions + `web/`)

| Item | Status | Notes |
|---|---|---|
| React frontend (`web/`) | 🟡 Dec 15 | UI redesign committed `ca41e3b`; Gaming-only `/search`, accessible result selection, and preview detail panel are in place. Complete labeled Q&A remains blocked: Contract 1/2 must retain question/answer boundaries and Contract 3 must expose full structured text, with Alisha/Ahmad/team agreement before changes. |
| HTTP API (`server_main.cpp`, `httplib.h`) | ✅ Dec 7 | Built & verified `/autocomplete`, `/search`, `/ingest` against Contract 3 (`localhost:18080`); requires `stats.bin` ("reindex needed" on missing), overflow-safe pagination |
| Delta index & ingest parser (`delta_index.*`, `ingest_parser.*`) | ✅ Dec 7 | In-memory delta postings + `std::shared_mutex` + deduplicated Trie updates + JSON/text/multipart parsing + append-only `delta_docs.jsonl` persistence (replayed on restart); barrel compaction pending |
| Cloud backend deployment (Google Cloud) | ⬜ | Next goal: deploy C++ `server` + `data/index/` on Google Cloud (HTTPS), then set `VITE_API_BASE_URL` on Vercel and redeploy `web/` |


---

## Coordination notes

- **Resolved**: Alisha's `corpus.jsonl` merged (103,552 docs, median 184w);
  full index built + perf-validated (docs/perf.md).
- **Resolved**: `stats.bin` shipped (Contract v0.2) — Alisha's ranker unblocked;
  agreed signature `dsa_rank_doc()` documented in `etl/AGENTS.md`.
- **Waiting on Alisha**: `dsa_rank_doc` ranker, trie autocomplete, `pack_glove.py`.
- **Rafay (done for v1 API + UI)**: `server_main.cpp`, `delta_index.*`, `ingest_parser.*`, and `web/` are built and verified against Contract 3. Cross-lane follow-ups to coordinate on WhatsApp:
  1. Confirm `server` target in `engine/CMakeLists.txt` with Ahmad.
  2. Base-index `tags` are not stored in `docs_meta.bin` (`server_main.cpp` returns `tags: []` for base docs, full `tags` for ingested docs) — coordinate with Ahmad if base tags are needed.
  3. Wire Alisha's `dsa_rank_doc` + GloVe `expanded` terms once her lane lands them.
- **Rafay ↔ Ahmad**: engine/ is shared — Rafay adds NEW files only, never edits
  existing ones.
- **Cross-lane changes**: ask the member on WhatsApp — never self-modify.
