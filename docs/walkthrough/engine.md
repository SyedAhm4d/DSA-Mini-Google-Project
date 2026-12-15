# `engine/` — the C++ core, file by file

Everything that touches the index lives here. Two languages' worth of work in
one folder: **offline tools** (indexer, inspectors, test CLIs) and the
**online server**. All share three "common" modules — `tokenizer.cpp`,
`lexicon.cpp`, `index_files.cpp` — listed in `ENGINE_COMMON` in
`CMakeLists.txt`.

Build produces these executables (see `CMakeLists.txt`):

| Binary | Source | Purpose |
|---|---|---|
| `indexer` | `indexer_main.cpp` + common | corpus.jsonl → all binary index files |
| `inspect` | `inspect_main.cpp` + common | read the index back, verify it works |
| `query` | `query_main.cpp` + engine/ranker/glove/snippets | CLI search with barrel evidence |
| `autocomplete` | `autocomplete_main.cpp` + `trie.cpp` | interactive trie demo |
| `rank_test` | `rank_test_main.cpp` + `ranker.cpp` | 16 hand-checked BM25 assertions |
| `semantic` | `semantic_main.cpp` + `glove.cpp` | interactive GloVe expansion demo |
| `server` | `server_main.cpp` + delta/ingest/query/trie/ranker/glove/snippets | the deployed HTTP API |
| `engine` | `main.cpp` | stub — toolchain sanity check only |

---

## `include/` — headers (the contracts *inside* the engine)

### `formats.hpp` — every byte layout, in one file
The single source of truth for Contract 2. Defines:

- `kMagic*` constants — 4-char tags (`'DSAL'`, `'DSAF'`, `'DSAB'`, `'DSAM'`,
  `'DSAT'`, `'DSAG'`, `'DSAS'`) written at the start of every file so readers
  can tell what they're looking at and reject wrong/newer versions.
- `FileHeader` — the 12-byte header every file starts with:
  `{magic u32, version u32, payload_count u32}`.
- `DocMeta` — the fixed **32-byte** per-document record in `docs_meta.bin`
  (doc_id, text offset/len into docs_text.bin, score, views, timestamp,
  doc_len for BM25, src_flag). `static_assert(sizeof==32)` guarantees it.
- `PostingDisk`, `BarrelSegmentHeader`, `ForwardRecordHeader`,
  `LexiconEntry`, `StatsRec` — the on-disk shapes for barrels, forward.bin,
  lexicon.bin, stats.bin.
- `kNumBarrels = 64` and `barrel_of(word_id) = word_id % 64`.
- `write_pod` / `write_vec` — little-endian binary write helpers.

> Rule: changing anything here = Contract 2 change = team notification.

### `tokenizer.hpp` + `src/tokenizer.cpp` — text → words
`tokenize("Dark Souls 3!")` → `["dark","souls","3"]`. ASCII-only: keeps
`a–z`/`0–9`, lowercases, everything else is a separator. Words cap at 48
chars (`kMaxWordLen`) so base64 blobs/URLs can't explode the lexicon.
Positions in the returned vector = token positions used in postings.

### `lexicon.hpp` + `src/lexicon.cpp` — the dictionary
Two halves:

- `Lexicon` (build time): `intern(word)` returns the existing `word_id` or
  assigns the next sequential one; keeps `word ↔ id` maps. `write_file()`
  emits `lexicon.bin` once barrel offsets are known.
- `LexiconMap` (query time): loads `lexicon.bin` into
  `unordered_map<word, LexiconEntry>` — each entry carries `df`, `barrel`,
  `offset`, `seg_len`, i.e. *exactly where that word's postings live on
  disk*. This map is the router for every query.

### `index_files.hpp` + `src/index_files.cpp` — binary file plumbing
- `DocStoreWriter` — streams the three per-doc files as docs arrive:
  `forward.bin` (doc→terms+positions), `docs_meta.bin` (32-byte records),
  `docs_text.bin` (`"title\nbody"` blobs). Headers' `payload_count` is
  written as 0 and **backpatched** in `finalize()` once the count is known.
- `BarrelWriter` — opens 64 `barrels/barrel_NNN.bin` files (or a single
  `inverted.bin` when `--barrels 1`), appends one word's posting segment per
  call, returns its `(offset, length)` for the lexicon entry.
- Read path: `read_header` (validates magic/version), `read_segment`
  (**seekg to offset → decode one posting list**), `read_doc_meta`,
  `read_doc_text`.
- Shared structs: `TermRec`, `BuildPosting` (16-byte sortable build-time
  posting), `Posting` (decoded posting), `DocInput`.

### `query_engine.hpp` + `src/query_engine.cpp` — the query brain
`class Engine` is constructed once with an index dir; it loads the lexicon,
detects layout (barrels vs monolithic `inverted.bin`), reads `stats.bin`,
and **preloads all of `docs_meta.bin` into RAM** (~3 MB — turns per-doc
metadata lookups into array indexing).

- `Engine::query(hard_terms, soft_terms)` → `QueryReport`:
  1. If `set_glove()` was called, expand each hard term via `expand_term()`
     and union the extras in as soft terms; pairs recorded in
     `rep.expanded`.
  2. Resolve each unique term through the lexicon → `read_segment` at its
     recorded offset (only those bytes are read).
  3. `intersect_and()`: shortest posting list drives; others are probed with
     `gallop()` (exponential search) from forward-only cursors; early exit
     when a list exhausts. Collects per-term `TermStat{tf, df}` per match.
  4. Soft terms union in: boost `tf_sum` on existing matches or add
     `hard=false` candidates.
  5. If stats exist: `dsa_rank_doc()` scores every candidate; sort =
     hard-first → score desc → tf_sum → doc_id.
- `QueryReport` also carries the **evidence**: `bytes_read`, `files_touched`,
  per-term `LoadedTerm` timings, `missing` terms — this is what the `query`
  CLI prints to prove selective loading.
- `doc_meta()` / `doc_text()` — presentation helpers used by CLI and server.

### `ranker.hpp` + `src/ranker.cpp` — BM25 + metadata (Alisha)
Pure scoring math, no I/O — deliberately separated so it's unit-testable:

- `bm25_idf(df, N)` — rarity weight, `log(1 + (N−df+0.5)/(df+0.5))`.
- `bm25_tf(tf, doc_len, avgdl)` — term-frequency part with saturation
  (`k1=1.2`) and length normalization (`b=0.75`) — Lucene defaults.
- `metadata_boost(meta)` — votes (saturating, +15% max) + views (log,
  +10%) + recency (5-yr half-life, +5%) → multiplier in **[1.0, 1.3]**.
- `dsa_rank_doc(terms, meta, avgdl, N)` = Σ idf×tf over matched terms ×
  boost. This is the seam agreed in `etl/AGENTS.md`.

### `src/rank_test_main.cpp` — the ranker's proof
16 `check()` calls against **hand-calculated** expected values using the
real corpus constants (`N=103552`, `avgdl=280.76`). The killer test: a doc
with `'the'`×9 *and* perfect metadata still scores 0.036 — stuffing common
words can't win.

### `glove.hpp` + `src/glove.cpp` — word vectors & expansion (Alisha)
- `Glove` loads `glove_50d.bin` (12-byte header + dim + 400,001×50 f32
  matrix ≈ 80 MB RAM) + `glove_50d.vocab` (word→row map).
- `nearest(word, k, min_sim)` — brute-force dot product over all 400K rows
  (vectors are unit-length so dot = cosine), keeps a sorted top-k. ~70 ms.
- `expand_term(glove, lex, word, n_docs)` — the tuned policy: skip words in
  >10% of docs; take up to 10 nearest with sim ≥ 0.70; keep ≤ 2 that exist
  in our lexicon. (`0.65` let noise in — `pikachu → mistletoe`.)

### `src/semantic_main.cpp` — interactive expansion demo
Loads Glove + lexicon + stats, then REPL: type a word → prints its 5 nearest
neighbors with similarities + the final `expansion:` list. Verified:
`ps3 → xbox, ps2`; `controller → (none, below threshold)`; `the → skipped`.

### `trie.hpp` + `src/trie.cpp` — autocomplete (Alisha)
A **prefix tree**: each node = one character position; children = possible
next letters; every node caches `top` — its **5 most frequent words** passing
through it (sorted by freq, ties alphabetical, capped at `kTop=5`).
`suggest(prefix)` just walks the prefix's nodes and reads the cache —
O(prefix length), no scanning. ~190K words / ~606K nodes; lookup ~0.005 ms.

### `src/autocomplete_main.cpp` — trie demo CLI
Builds the trie from `lexicon.bin` (freq = df), then REPLs prefixes with
per-lookup timings.

### `snippets.hpp` + `src/snippets.cpp` — `<mark>` highlights
Pure text utilities for Contract-3 responses:
- `doc_title(text)` — part before the first `\n`.
- `make_snippet(text, terms, max_len=240)` — finds every word-bounded,
  case-insensitive occurrence of query terms in the body, picks the ~240-char
  window containing the most *distinct* terms, wraps matches in `<mark>`.
  React escapes everything else (XSS-safe by contract).

### `delta_index.hpp` + `src/delta_index.cpp` — live ingestion (Rafay)
The in-memory "new documents" layer:

- `IngestDoc`/`DeltaDoc`/`DeltaPosting` — the same shape as corpus/index
  records but held in RAM: `docs_` vector, `postings_` map
  `term → [(doc_id, tf)]`, `known_words_` set, and its own `Trie`.
- `ingest(doc)` — tokenizes **outside** the lock, then `index_in_memory`
  takes a `unique_lock` only for the map/trie inserts (microseconds), assigns
  `doc_id = base_count + n`, appends a JSON line to `delta_docs.jsonl`
  **outside** `mu_` under a separate `disk_mu_`.
- `suggest()`/`query_and()`/`get_doc()` — `shared_lock` readers; `query_and`
  is a mini AND-intersection over delta postings (sorted vectors +
  `lower_bound`).
- `seed_trie(lexicon)` + `load_persisted()` — at boot, seed autocomplete
  with all 190K lexicon words (freq = df), then replay `delta_docs.jsonl`.

### `ingest_parser.hpp` + `src/ingest_parser.cpp` — the 3 upload forms (Rafay)
`parse_ingest_request(req)` dispatches on `Content-Type`:
- `application/json` → `{title, body, tags?, score?, views?, timestamp?,
  source}` → `IngestDoc` (`source:"nust"` → src_flag 1).
- `text/plain` → first non-empty line = title, rest = body.
- `multipart/form-data` → file field; `.json`/JSON content-type → JSON
  parse, otherwise text parse.

### `server_main.cpp` — the HTTP API (Rafay)
Boot: `Engine(index_dir)` (requires `stats.bin` — refuses pre-v0.2 indexes),
optional `Glove` if `glove_50d.bin` exists, `DeltaIndex` seeded + replayed.
Then cpp-httplib serves on `0.0.0.0:18080`:

- `OPTIONS *` + CORS headers on everything (`Access-Control-Allow-Origin: *`).
- `GET /autocomplete?q=` — handles multi-word prefixes (completes only the
  last word, preserves the head), ≤5 suggestions.
- `GET /search?q=&page=&src=` — tokenize → `engine.query` → merge
  `delta.query_and` → src filter via `doc_meta`/`get_doc` → sort
  (hard → rank → tf_sum → doc_id) → paginate 10/page → JSON with `rank`,
  `expanded`, `<mark>` snippets, `took_ms`.
- `POST /ingest` — parse → `delta.ingest` → `{doc_id, status, took_ms}`.
- Exception handler → clean `500 {"error": …}`; never crashes on bad input.

### `src/indexer_main.cpp` — the offline index builder (Ahmad)
`indexer <corpus.jsonl> <out_dir> [--barrels N]`:

- Validates sequential `doc_id`s; `source=="nust"` → `src_flag=1`.
- Per doc: tokenize title+body as one stream → per-word position lists →
  `DocStoreWriter::write_doc` (all 3 doc files) + flat `BuildPosting`s into
  shared position array.
- Pass 2 `std::sort` by `(word_id, doc_id)`; Pass 3 groups runs per word →
  `BarrelWriter::write_segment` into `word_id % N` barrel → fills
  `LexiconEntry{df, barrel, offset, seg_len}` → `lexicon.bin`.
- Writes `stats.bin` (doc_count, total_tokens, avgdl) last.
- Prints timings per pass; full 103K index ≈ 20 s.

### `src/inspect_main.cpp` — the verifier
`inspect <dir>` → doc/vocab/segment counts, per-barrel histogram, top-10
words by df, stats.bin contents, file sizes. `--word w` decodes and dumps a
posting list; `--doc id` dumps meta + text. This is the "prove the binary
files are real" tool for the viva.

### `src/query_main.cpp` — the barrels-demo CLI
`query <dir> words... [--soft words...] [--glove]`:
prints engine-open vs query-exec timings, every term's segment load
(file, offset, bytes, ms), missing terms, expansion pairs, files/bytes
summary, then top-10 docs with `rank=` + `<mark>` snippets.

### `src/main.cpp` — stub
12-line toolchain check; kept intentionally (harmless).

### `tools/make_fixture.py` — mini-corpus generator
Python script (Ahmad's lane) that extracts the first N answered questions
from `Posts.xml` into a small `corpus_fixture.jsonl` — used to test the
indexer before the full ETL existed.

### `third_party/` — vendored headers
`httplib.h` (cpp-httplib v0.15.3, the HTTP server) and `json.hpp`
(nlohmann/json, JSON parse/serialize). Header-only, no install. These are
*libraries* — the indexes remain 100% our own code per spec.

### `CMakeLists.txt`
C++20, `-Wall -Wextra -O3` (MSVC: `/W4 /O2 /utf-8`), `ENGINE_COMMON` shared
sources, one `add_executable` per tool, `server` links `ws2_32` on
MinGW-Windows (Winsock).

### `README.md`
Short build/run guide incl. the App-Control/WSL workaround note.
