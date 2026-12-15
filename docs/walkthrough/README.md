# Code Understanding — Start Here

This folder explains the **entire project from zero to deployed**, assuming you
know nothing about search engines or the codebase. Read top to bottom once;
each section links to a deeper per-folder reference.

| Doc | Covers |
|---|---|
| `README.md` (this file) | What the project is, every technical term, the full journey dataset → VM |
| `engine.md` | Every file in `engine/` — the C++ heart |
| `etl.md` | Every file in `etl/` — the Python data prep |
| `web.md` | Every file in `web/` — the React frontend |
| `data-and-deployment.md` | `data/` + the GCP VM + Vercel deployment, step by step |

---

## 1. What is this project, in plain words?

We built **a Google-style search engine** as a university DSA project. It holds
**103,552 Q&A articles** scraped from Arqade (the Stack Exchange site for video
games). You type words, it finds the articles that contain them, ranks the best
ones first, and shows short highlighted excerpts — all served through a real
website.

The twist that makes it a *DSA* project: **we may not use any database** (no
SQLite, no Elasticsearch, nothing). Every index is a set of **custom binary
files we design and write ourselves in C++**. The spec also bans LLMs, so
"semantic search" (finding *PS3* results when you type *Xbox*) is done with
**GloVe word vectors** — a static 50-number-per-word table from 2014.

### The one-sentence architecture

```
Posts.xml ──Python ETL──► corpus.jsonl ──C++ indexer──► binary index files
                                                              │
                                          C++ HTTP server reads them on demand
                                                              │
                                          React website ◄─────┘
```

Everything is joined by three frozen interface documents called **Contract 1,
2, 3** (`docs/CONTRACTS.md`). Each contract is the exact shape of data passing
between two layers — like a form everyone must fill in identically.

---

## 2. Glossary — every term you'll meet

Read this once; come back when a word confuses you.

### Data & text terms

- **Corpus** — the whole collection of documents. Ours = `corpus.jsonl`, one
  JSON object per line, 103,552 lines. Think "the book collection".
- **Document / doc** — one Q&A thread (question + its answers merged into one
  blob of text). Each gets a number called `doc_id`: 0, 1, 2, … 103551.
- **JSONL** — "JSON Lines": one JSON object per line instead of one big JSON
  array. Streams well; you never hold the whole file in memory.
- **Token / tokenize** — splitting text into words. `"Dark Souls 3!"` →
  `["dark", "souls", "3"]`. We lowercase everything and keep positions, so we
  know *where* in the doc each word appeared.
- **ETL** — Extract, Transform, Load. Our Python scripts that turn the raw
  303 MB `Posts.xml` dump into clean `corpus.jsonl`.
- **HTML stripping** — Stack Exchange stores post bodies as HTML
  (`<p>blah <code>x</code></p>`). The ETL removes tags so we index plain words.

### Index terms (the heart of the project)

- **Lexicon** — the dictionary of every unique word in the corpus.
  `"minecraft" → word_id 48123`, `"ps3" → word_id 9901`, etc. ~190,142 words.
  On disk it's `lexicon.bin`; in RAM it's a hash map for instant lookup.
- **word_id** — a small integer ID we assign to each word, in the order we
  first see it. Numbers are cheaper to store/compare than strings.
- **Forward index** — answers *"what words are in doc #5123?"*.
  `forward.bin` stores, per doc, its list of (word_id, count, positions).
  Named "forward" because it goes doc → words.
- **Inverted index** — answers *"which docs contain the word 'ps3'?"* — the
  index a real search engine is built on. For each word it stores a **posting
  list**: every doc containing it, with how many times (tf) and where
  (positions). Named "inverted" because it goes word → docs (the reverse of
  the forward index).
- **Posting / posting list** — one entry `(doc_id, tf, positions)` inside a
  word's list. `tf` = term frequency = how many times the word appears in
  that doc. Positions let us do phrase-ish work and are also the tf count.
- **df (document frequency)** — how many *documents* contain a word. `the`
  appears in ~102K docs (df huge → nearly useless); `ps3` in ~2,280.
- **Barrels** — the inverted index is split into **64 files**
  (`barrels/barrel_000.bin` … `barrel_063.bin`). A word goes to barrel
  `word_id % 64`. Why: a query for `"ps3 minecraft"` only needs to open the
  1–2 barrel files those words live in — not all 228 MB. This is the spec's
  "divide and load only relevant barrels" requirement, and it's the whole
  performance trick.
- **Segment** — one word's posting list inside a barrel. The lexicon records
  each word's exact byte offset + length inside its barrel, so we can
  `seekg` straight to it.
- **seekg / on-disk index** — C++ file-stream seek. Instead of loading the
  whole inverted index into RAM, we keep it on disk and jump to the exact
  byte offset of the segment we need. The spec *requires* this.
- **Galloping (exponential) search** — our AND-intersection algorithm.
  Posting lists are sorted by doc_id. To find which docs contain *all* query
  words, we walk the shortest list and probe the others with exponentially
  growing jumps (+1, +2, +4, +8…) instead of checking every entry. Much
  faster than naive merge when lists are long and sparse.
- **stats.bin** — one tiny file holding corpus-wide numbers the ranker needs:
  `doc_count`, `total_tokens`, `avgdl` (average document length ≈ 280.76).

### Ranking terms

- **BM25** — the industry-standard relevance formula (Lucene/Elasticsearch
  use it). Combines: *idf* (rare words matter more) × *tf with saturation*
  (the 10th mention counts less than the 2nd) × *length normalization* (a
  word in a 50-word doc beats the same count in a 2000-word doc).
- **idf** — inverse document frequency: `log(1 + (N − df + 0.5)/(df + 0.5))`.
  Rare word → high weight; `the` → ~0.
- **avgdl** — average doc length; the BM25 length-normalization constant.
- **Metadata boost** — our extra quality signal, capped at **+30%** so it can
  reorder close matches but never beat a clearly better one. Built from
  Stack Exchange's own signals: upvotes (`score`), `views`, and recency
  (newer posts slightly preferred, 5-year half-life).
- **rank** — the final score the API returns per result (BM25 × boost).

### Semantic-search terms

- **GloVe** — "Global Vectors": a 2014 Stanford project that turned words into
  **vectors** — lists of 50 numbers each — by counting which words appear near
  each other across billions of sentences. Words with similar meaning end up
  with similar vectors. Spec-compliant "semantic" layer (static, no LLM).
- **Embedding / vector** — a word's list of 50 floats. `ps3` ≈ `[0.21, -0.4,
  …]`. Similar meaning → vectors point the same direction.
- **Cosine similarity** — how alike two vectors are, from −1 to 1. Our rows
  are pre-normalized to length 1, so cosine = plain **dot product** — just
  multiply-and-add 50 numbers per word.
- **Query expansion** — our semantic feature: for each query word, find its
  nearest GloVe neighbors and *also* search for them as optional terms.
  `ps3` expands to `xbox`, `ps2` → cross-console results surface. Rules:
  similarity ≥ 0.70, at most 2 extra words, words in >10% of docs are never
  expanded ("the" has meaningless neighbors), and the neighbor must exist in
  our lexicon (a word no doc contains can't match anything).
- **glove_50d.bin / .vocab** — the packed form: a 400,001 × 50 float32 matrix
  (76.3 MB) + one word per line. Written by `etl/src/pack_glove.py`.

### Live-ingestion & concurrency terms

- **Delta index** — a small *in-memory* index holding only documents added
  after launch (via `/ingest`). Searches check it alongside the disk barrels
  and merge results. It's the "what's new since the index was built" layer.
- **shared_mutex** — a reader/writer lock. Many searches can hold a *shared*
  (read) lock simultaneously; an ingest takes a brief *unique* (write) lock
  only for the microseconds it takes to update in-memory maps — never during
  disk I/O. This is how uploads stay instant without blocking searches.
- **delta_docs.jsonl** — append-only log of ingested docs. On server restart
  it's replayed to rebuild the delta index, so uploads survive reboots.
- **Compaction** (spec mentions it; **not yet implemented**) — periodically
  merging delta postings back into the permanent barrels. Delta is small
  enough that we haven't needed it.

### API / web / deployment terms

- **REST API / endpoint** — the three HTTP routes the C++ server exposes:
  `GET /search`, `GET /autocomplete`, `POST /ingest`. JSON request/response.
- **Contract 3** — the exact JSON shapes for those routes. Both the C++
  server and the React app code against it.
- **CORS** — browser security rule: a page on `vercel.app` can't freely call
  `http://35.212.208.51:18080`. Our server sends permissive CORS headers, and
  the production path avoids the issue entirely via Vercel rewrites (below).
- **Vercel rewrite** — `web/vercel.json` tells Vercel: "when the browser asks
  for `/search`, fetch it from the VM yourself and hand back the response."
  The browser only ever talks to the Vercel domain; Vercel proxies
  server-side → no mixed-content block, no CORS problem.
- **Mixed content** — browsers block an HTTPS page from fetching plain-HTTP
  URLs. This is why the frontend can NOT point directly at
  `http://35.212.208.51:18080` — it must go through Vercel's proxy.
- **systemd / dsa.service** — Linux service manager on the VM; auto-starts
  the server on boot and restarts it if it crashes.
- **e2-micro / Always Free** — GCP's smallest VM tier; our config (e2-micro +
  30 GB standard PD + us regions) costs **$0/month** within Google's free
  allowance.

### Project-process terms

- **Lane / ownership** — the repo is split into lanes: `etl/` = Alisha,
  `engine/` core = Ahmad (you), `engine/` API + `web/` = Rafay. Rules say
  don't edit outside your lane; cross-lane needs go through WhatsApp.
- **Viva** — the final oral exam (Dec 18). Grading is per-person: *whoever's
  name is on a component must explain every line of it.* This is why the code
  is written plainly.
- **Contract** — `docs/CONTRACTS.md` v0.2: three frozen interface specs.
  Contract 1 = corpus.jsonl fields; Contract 2 = binary file byte layouts;
  Contract 3 = REST API JSON shapes.

---

## 3. The full journey — dataset to deployment

### Phase 0 — Getting the raw data

| Input | Where | Size |
|---|---|---|
| Arqade `Posts.xml` (Stack Exchange dump) | `data/raw/gaming.stackexchange.com/` | ~303 MB, 103,552 questions |
| `glove.6B.50d.txt` (Stanford GloVe) | `data/raw/` | ~171 MB text |

Both live under `data/` which is **gitignored** — every teammate downloads
their own copy; the repo only holds `data/README.md` explaining where to get
them. (NUST field-visit data for the +2 bonus would also land in `data/raw/`
if it arrives — still pending.)

### Phase 1 — ETL (Python, runs once, offline)

`etl/src/build_corpus.py` streams `Posts.xml` with
`xml.etree.ElementTree.iterparse` (never loads the 303 MB whole — RAM stays
~15 MB), merges each question with its answers, strips HTML, and writes
`data/processed/corpus.jsonl` — 103,552 lines, median 184 words/doc.

`etl/src/pack_glove.py` streams the 400K-line GloVe text file, L2-normalizes
each 50-number vector, and writes `glove_50d.bin` (76.3 MB matrix) +
`glove_50d.vocab` (word list) into the index folder.

→ Details: **`etl.md`**

### Phase 2 — Indexing (C++ `indexer`, runs once, ~20 s on 103K docs)

`engine/src/indexer_main.cpp` reads `corpus.jsonl` line by line in **three
passes**:

1. **Pass 1 — stream docs**: tokenize each doc, assign every new word a
   `word_id` via the lexicon, write `forward.bin` + `docs_meta.bin` +
   `docs_text.bin` on the fly, and collect flat `(word_id, doc_id,
   positions)` tuples in RAM.
2. **Pass 2 — sort**: sort those tuples by `(word_id, doc_id)` — this *is*
   the inversion: scattered per-doc word lists become per-word doc lists.
3. **Pass 3 — sweep**: walk the sorted tuples; each word's run of postings
   becomes one **segment** appended to its barrel (`word_id % 64`); record
   the segment's offset/length into `lexicon.bin`.

Outputs in `data/index/` (≈600 MB total incl. GloVe): `lexicon.bin`,
`forward.bin`, `docs_meta.bin`, `docs_text.bin`, `stats.bin`,
`barrels/barrel_000..063.bin`, `glove_50d.bin`, `glove_50d.vocab`.

→ Details: **`engine.md`**

### Phase 3 — Querying (the `Engine` class — used by CLI *and* server)

`engine/src/query_engine.cpp` is the reusable brain. One `query()` call:

1. **Expand** (optional): if a `Glove` was attached and `stats.bin` exists,
   each query word gets up to 2 semantic neighbors → they join the search as
   *soft* terms.
2. **Resolve**: every term → lexicon lookup → `(barrel file, byte offset,
   length)` → `seekg` reads **only that word's segment**. A 5-word query
   touches ~5 segments ≈ a few hundred KB of a 228 MB index.
3. **Intersect**: hard terms AND together via shortest-list-driven galloping;
   soft terms union in as extra candidates (`hard=false` flag).
4. **Rank**: every candidate scored by `dsa_rank_doc` = BM25 × metadata
   boost (RAM-resident `docs_meta` makes this cheap even for 100K
   candidates).
5. **Report**: `QueryReport` carries docs + per-term disk-read evidence +
   `expanded` pairs for the API.

### Phase 4 — Live features

- **Autocomplete**: a **trie** (prefix tree) built from the lexicon; every
  node caches its top-5 words by frequency, so `suggest("mine")` walks 4
  nodes and returns instantly (~0.005 ms, spec: <100 ms).
- **Ingest**: `POST /ingest` accepts JSON / plain text / file upload →
  `ingest_parser` normalizes it → `DeltaIndex::ingest` tokenizes, updates
  in-memory postings + trie under a microsecond `unique_lock`, appends to
  `delta_docs.jsonl`. Searchable in ~0 ms; survives restarts via replay.

### Phase 5 — The server (`engine/src/server_main.cpp`)

A single C++ binary using vendored **cpp-httplib** — no Python/Node backend.
Loads `Engine` + `Glove` + `DeltaIndex` once at boot (~290 MB RAM), then
serves three JSON routes with CORS headers. `/search` merges disk-barrel
hits with delta hits, filters by `src`, sorts hard-first → rank desc,
paginates 10/page, and emits `<mark>` snippets via `snippets.cpp`.

### Phase 6 — The website (`web/`)

React 18 + Vite + Tailwind. One screen: search box with 30 ms-debounced
autocomplete dropdown, source filter (all/gaming/nust), result cards with
highlighted snippets + score/views/date badges, pagination, and an "Add a
document" modal with the 3 ingest forms. Talks **only** to the three API
routes — it never sees the index files.

### Phase 7 — Deployment (the fun part)

- **Backend**: GCP `e2-micro` VM (`dsa-search`, `us-west1-b`, project
  `project-738f4511-9444-4c1d-9ff`) — Always-Free tier, $0. Firewall opens
  tcp:18080; `systemd` unit `dsa.service` runs
  `~/engine/server ~/index --port 18080` and auto-restarts. Index was built
  on the VM itself (upload source + corpus → compile → index → upload GloVe).
  External IP `35.212.208.51` (ephemeral — don't stop the VM).
- **Frontend**: Vercel project `web-two-orcin-42.vercel.app`, root dir `web`.
  `vercel.json` rewrites `/search`, `/autocomplete`, `/ingest` → the VM.
  Critical: `VITE_API_BASE_URL` must be **unset** — the browser uses
  same-origin paths and Vercel proxies server-side (avoids mixed-content).
- **Safety**: $1/month budget alert armed on the GCP project.

→ Full step-by-step: **`data-and-deployment.md`**

---

## 4. How to verify anything yourself

```bash
# Index from corpus (~20 s), then verify
./indexer ../data/processed/corpus.jsonl ../data/index
./inspect ../data/index                      # stats + integrity
./inspect ../data/index --word minecraft     # dump a posting list
./inspect ../data/index --doc 5123           # dump a doc

# Queries — watch which barrels get touched
./query ../data/index minecraft ps3          # AND query, ranked
./query ../data/index --glove ps3            # + semantic expansion

# Unit-level proofs
./rank_test                               # 16 hand-checked BM25 asserts
./semantic ../data/index                  # type: ps3, pikachu, controller
./autocomplete ../data/index              # type: mine, dark

# Live API (deployed)
curl "http://35.212.208.51:18080/search?q=ps3"
curl "http://35.212.208.51:18080/autocomplete?q=minec"
curl -X POST "http://35.212.208.51:18080/ingest" -H "Content-Type: application/json" \
     -d '{"title":"t","body":"b","source":"nust"}'
# or through the site: https://web-two-orcin-42.vercel.app
```

> Windows quirk: App Control blocks freshly-compiled unsigned `.exe`s —
> build with `-static` into `%TEMP%`, use WSL, or run on the VM.
> And your network resets URLs containing the literal `ps3` — URL-encode
> (`p%73%33`) when curl-testing directly.

---

## 5. Reading order for code

1. `docs/CONTRACTS.md` — the three interfaces (15 min)
2. `etl.md` → `build_corpus.py` — how raw XML becomes clean JSONL
3. `engine.md` → `tokenizer.cpp` → `lexicon.cpp` → `indexer_main.cpp` —
   the indexing pipeline
4. `engine.md` → `query_engine.cpp` — a query end-to-end
5. `engine.md` → `ranker.cpp` + `glove.cpp` — ranking & semantics
6. `engine.md` → `server_main.cpp` + `delta_index.cpp` — the live API
7. `web.md` → `App.jsx` — the whole UI in one file
8. `data-and-deployment.md` — how it's actually running in production
