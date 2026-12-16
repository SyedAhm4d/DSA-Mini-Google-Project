# CONTRACTS.md — interface source of truth

**Status: v0.6 — adds `GET /popular` (Contract 3). v0.5 adds `semantic` to `/search`; v0.3 adds `GET /doc` (Contract 3); v0.4 adds compaction (§2h) and the
`flags` byte in docs_meta (§2d), Dec 16. Existing indexes stay valid, no reindex needed.**

This file defines the three boundaries between our layers. If it's not written here,
it doesn't exist. Change a contract → update this file in the **same commit**, bump
the version, and tell the team.

---

## Contract 1 — `corpus.jsonl` (Python ETL → C++ indexer)

One JSON object per line (`\n`-delimited, UTF-8). Output of `etl/src/build_corpus.py`,
written to `data/processed/corpus.jsonl`.

| Field       | Type           | Notes                                                        |
|-------------|----------------|--------------------------------------------------------------|
| `doc_id`    | int or absent  | If absent, indexer assigns next sequential id starting at 0   |
| `source`    | string         | `"gaming"` (Stack Exchange Arqade) or `"nust"` (field visit) |
| `title`     | string         | Question title; for NUST docs the document title             |
| `body`      | string         | HTML-stripped plain text: question, then answers, joined by `\n\n` |
| `timestamp` | int            | Unix epoch seconds (UTC) — CreationDate                      |
| `score`     | int            | Net post score (may be negative)                              |
| `views`     | int ≥ 0        | ViewCount                                                    |
| `tags`      | array<string>  | Lowercased tag list, may be empty                             |

Guarantees the ETL must uphold: no duplicate `doc_id`s, `body` non-empty,
median body ≥ 100 words across the file. `\n\n` appears in `body` only between
posts, never inside one (`GET /doc` relies on this to separate the answers).

> Proposal note: `popularity` (min-max log-normalized per source, [0,1]) is computed
> by the **indexer** from `score`+`views`, and `category` maps to `tags` for NUST —
> so JSONL keeps raw fields and normalization lives downstream in C++.

---

## Contract 2 — Binary index files (indexer → query engine)

All integers **little-endian**, fixed-width. Every file begins with a 12-byte header:
`magic: u32` · `version: u32` · `payload_count: u32` (meaning per file below).
On-disk structs must be `static_assert`ed for size. All offsets are byte offsets
from file start.

### 2a. `data/index/lexicon.bin`
Vocabulary table. `payload_count` = number of entries. Per entry (variable length):

| Field      | Type    |                                             |
|------------|---------|---------------------------------------------|
| `word_len` | u8      | bytes in `word`                             |
| `word`     | utf8    | `word_len` bytes, no null terminator        |
| `word_id`  | u32     | assigned sequentially at index time         |
| `df`       | u32     | # documents containing the word             |
| `barrel`   | u8      | = `word_id % N` (N = barrel count, 1–64)    |
| `offset`   | u64     | byte offset of this word's segment in `barrels/barrel_{barrel:03}.bin` |
| `seg_len`  | u32     | byte length of that segment                 |

The in-RAM form is a hash map `word → (word_id, df, barrel, offset, seg_len)`.

### 2b. `data/index/forward.bin`
`doc_id → terms`. `payload_count` = # docs. Per doc:

```
doc_id: u32 · term_count: u32 · then term_count × {
    word_id: u32 · tf: u16 · pos_count: u16 · positions: u32[pos_count] }
```

### 2c. `data/index/barrels/barrel_000.bin … barrel_063.bin`
Partitioned inverted index. **Partition count is a build-time parameter**
(`indexer --barrels N`, N ∈ [1,64]); `N = 64` is the shipping configuration.
The degenerate case `N = 1` produces a single `inverted.bin` instead of the
`barrels/` directory — a monolithic inverted index IS a 1-barrel partition;
segment layout is identical in both modes. A word's segment (pointed at by
lexicon):

```
word_id: u32 · posting_count: u32 · then posting_count × {
    doc_id: u32 · tf: u16 · pos_count: u16 · positions: u32[pos_count] }
```

Postings are sorted ascending by `doc_id` (enables galloping intersection +
merge during compaction).

### 2d. `data/index/docs_meta.bin`
Flat array of **32-byte** structs, index `i` = `doc_id` `i` (byte offset = `12 + i*32`).
`payload_count` = # docs.

| Off | Field        | Type |                                        |
|-----|--------------|------|----------------------------------------|
| 0   | `doc_id`     | u32  | redundant but aids debugging           |
| 4   | `text_off`   | u32  | offset into docs_text.bin              |
| 8   | `text_len`   | u32  | byte length of title+body              |
| 12  | `score`      | i32  |                                        |
| 16  | `views`      | u32  |                                        |
| 20  | `timestamp`  | u32  | epoch seconds                          |
| 24  | `doc_len`    | u32  | token count (for BM25 length norm)     |
| 28  | `src_flag`   | u8   | 0 = gaming, 1 = nust                   |
| 29  | `flags`      | u8   | bit 0 = uploaded via `/ingest`, then compacted *(v0.4; was padding, always 0)* |
| 30  | `_pad`       | u8×2 | zero — reserved                        |

### 2e. `data/index/docs_text.bin`
Raw UTF-8 `title\nbody` bytes appended in `doc_id` order; `payload_count` = # docs.
Located via `text_off`/`text_len` from docs_meta. Only read for top-10 snippets and `GET /doc`.

### 2f. `data/index/glove_50d.bin` (output of `etl/src/pack_glove.py`)
`payload_count` = vocab size V (400,000). Layout: `dim: u32` immediately after header
(=50), then `V × dim × f32` row-major, **each row L2-normalized to unit length**.
Vocab file `glove_50d.vocab`: one word per line, line `i` = matrix row `i`.

### 2g. `data/index/stats.bin` *(added v0.2)*
Corpus-wide statistics for ranking, written by the indexer at index time.
`payload_count` = 1 (single stats record).

| Field          | Type |                                                         |
|----------------|------|---------------------------------------------------------|
| `doc_count`    | u32  | = `payload_count` of docs_meta.bin                      |
| `total_tokens` | u64  | sum of `doc_len` over all docs                          |
| `avgdl`        | f64  | average doc length = `total_tokens / doc_count` — the BM25 length-normalization constant |

Required by the BM25 ranker. Absent in indexes built before v0.2 —
readers should treat a missing file as "reindex needed", not crash.

### 2h. Live uploads and compaction *(added v0.4)*

| File | Purpose |
|---|---|
| `delta_docs.jsonl` | Uploads not yet compacted, one JSON object per line. Each record has a `doc_id`; a record whose `doc_id` is below the index's `doc_count` is already compacted and is skipped at startup. |
| `ingested_docs.jsonl` | Every compacted upload (same record format). Keeps the tags, which docs_meta has no room for. |
| `compaction.journal` | Compaction in progress: old sizes of the append-only files. Found at startup → undo. |
| `compaction.commit` | The journal after its atomic rename = committed. Found at startup → finish. |
| `*.new` | Rewritten barrels, lexicon and stats waiting to replace the originals. |

Compaction appends uploads to docs_text / docs_meta / forward, rewrites the affected
barrels, and leaves the index files identical to a full rebuild (apart from `flags`).
It runs when 500 uploads are waiting or after 10 minutes
(`server --compact-docs N --compact-secs S`).

**A full reindex from `corpus.jsonl` does not contain the uploads.** Keep
`ingested_docs.jsonl` and upload its documents again afterwards.

---

## Contract 3 — REST API (C++ engine → React)

JSON everywhere (`nlohmann/json`). Base URL `http://localhost:18080` during dev.

### `GET /autocomplete?q=<prefix>`
→ `200 { "suggestions": ["dark souls", "dark souls 3"] }` — ≤ 5 strings, < 100 ms.

### `GET /search?q=<query>&page=<n>&src=all|gaming|nust&semantic=1|0`
→ `200`
```json
{
  "took_ms": 42, "total": 1370, "page": 1, "pages": 137,
  "expanded": [["boss", "enemy"], ["boss", "fight"]],
  "results": [{
    "doc_id": 512, "title": "…", "snippet": "…<mark>…</mark>…",
    "score": 34, "views": 1204, "timestamp": 1600000000,
    "tags": ["dark-souls"], "source": "gaming", "rank": 17.42
  }]
}
```
10 results per page. `snippet` uses `<mark>` for highlights (React escapes everything
else). `expanded` lists GloVe neighbor terms actually used (may be `[]`).

`semantic` *(added v0.5)*: optional, default `1`. `0` turns GloVe expansion off, so only
documents containing every query word match and `expanded` is `[]`. Any other value →
`400 {"error":"bad semantic flag"}`.

### `GET /popular` *(added v0.6)*
→ `200 { "results": [ … ] }` — the 6 most viewed corpus documents, same fields as
`/search` results without `rank`; `snippet` is the opening text, unmarked. Uploaded
documents are excluded because uploaders set their own `views`.

### `GET /doc?id=<doc_id>` *(added v0.3)*
Full, untruncated text of one document; the UI calls it when a result is opened.
→ `200 { "doc_id": 512, "title": "…", "question": "…", "answers": ["…", "…"], "ingested": false }`

`answers` is in post order and is `[]` for unanswered questions. Documents added via
`/ingest` have `"ingested": true`, their whole body in `question`, and `answers: []`.
Missing or non-numeric `id` → `400 {"error":"bad id"}`; unknown `id` →
`404 {"error":"document not found"}`.

### `POST /ingest` — three accepted forms
- `application/json` body: `{ "title": str, "body": str, "tags": [str]?, "score": int?, "views": int?, "source": "nust"|"gaming"? }`
- `text/plain` body: raw text (title = first line).
- `multipart/form-data` file: `.json` (dataset-schema object) or `.txt`.

→ `200 { "doc_id": 103553, "status": "indexed", "took_ms": 31 }`

### Errors
`400 {"error":"bad query"}`, `500 {"error":"…"}`. Never crash the server on bad input.

---

## Change control

- Any edit here = new version (`v0.1 → v0.2 …`), same commit, team notified.
- Binary `version` header field tracks Contract 2 changes so stale indexes are
  detectable instead of silently misread.
