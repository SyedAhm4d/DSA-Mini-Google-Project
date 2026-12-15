# `etl/` — the Python data-prep lane (Alisha)

Runs **once, offline**, before any C++ runs. Two jobs: turn the raw
Stack Exchange XML dump into clean `corpus.jsonl`, and turn the raw GloVe
text file into the binary matrix the engine loads. If this lane's output is
wrong, everything downstream is wrong — it's the foundation.

Everything here follows **Contract 1** (`docs/CONTRACTS.md`): the exact
fields `corpus.jsonl` must have, and the exact binary layout of
`glove_50d.bin`/`.vocab`.

---

## `src/build_corpus.py` — Posts.xml → corpus.jsonl

**Input:** `data/raw/gaming.stackexchange.com/Posts.xml` (~303 MB)
**Output:** `data/processed/corpus.jsonl` — 103,552 lines, one JSON object
each.

### How it works, step by step

1. **Streaming parse.** `xml.etree.ElementTree.iterparse(POSTS_XML)` walks
   the XML *event by event*; after each `<row>` element is handled,
   `row.clear()` frees it. The 303 MB file is never held in memory — RAM
   stays ~15 MB. (Loading it whole would need ~2 GB and violate the rules.)

2. **Sort rows into two buckets.** Stack Exchange stores questions and
   answers as sibling `<row>` elements:
   - `PostTypeId="1"` → a **question**: keep Id, Title, Body, CreationDate,
     Score, ViewCount, Tags.
   - `PostTypeId="2"` → an **answer**: keep ParentId (= the question's Id)
     and its cleaned body.

3. **Merge Q + A.** For each question, all its answers are sorted by answer
   Id and appended to the question body with `\n\n` separators. This merge
   is *the* trick that lifts median document length past the spec's
   100-word minimum — a bare question is often ~40 words; question +
   answers averages ~184.

4. **Clean the text.** `clean_text()` does three things: strip HTML tags
   (`<p>`, `<code>` → spaces), `html.unescape` entities (`&amp;` → `&`),
   collapse whitespace. `parse_tags()` turns `"&lt;ps3&gt;&lt;skyrim&gt;"`
   into `["ps3","skyrim"]`. `to_epoch()` converts ISO dates to unix
   seconds.

5. **Emit Contract-1 JSON.** Each surviving question becomes one line:
   `{source:"gaming", title, body, timestamp, score, views, tags}`.
   Questions with empty merged bodies are skipped. `doc_id` is deliberately
   absent — the C++ indexer assigns sequential ids.

6. **Print proof.** Doc count, skipped count, and **median words per
   document** — the spec requires ≥100; ours reports ~184 → PASSED.

### Helper functions (all small and explainable)

| Function | Job |
|---|---|
| `clean_text(raw)` | HTML → plain text (4 steps, regex-based) |
| `parse_tags(raw)` | `"<ps3><skyrim>"` → `["ps3","skyrim"]` |
| `to_epoch(date_text)` | `"2010-07-23T06:10:19.657"` → unix seconds |
| `main()` | the two-bucket collect → merge → write pipeline |

---

## `src/pack_glove.py` — glove.6B.50d.txt → glove_50d.bin + .vocab

**Input:** `data/raw/glove.6B.50d.txt` (~171 MB, 400K lines of
`word v1 v2 … v50`)
**Output:** `data/index/glove_50d.bin` (76.3 MB) + `glove_50d.vocab`
(one word per line). This is **Contract 2 §2f**.

### How it works

1. Streams the text file line by line — never loads it whole.
2. Each line splits into word + 50 floats. `normalize()` divides the
   vector by its length so every row has **length 1** — this is what makes
   cosine similarity a plain dot product later in C++.
3. Writes rows as `float32` (`array("f")`, byteswapped on big-endian hosts)
   straight into the `.bin` file; writes the word to `.vocab` — **line i =
   matrix row i**, that's the whole addressing scheme.
4. **Backpatching:** the header's `payload_count` (word count) isn't known
   until the end, so it writes a placeholder header first, then `seek(8)`
   back and writes the real count — same trick the C++ indexer uses for
   its file headers.
5. Skips malformed lines and all-zero vectors (no direction = useless).

Result: 400,001 words × 50 dims. The C++ `Glove` class mmaps this into RAM
(~80 MB) at server boot.

---

## Supporting files

| File | What it is |
|---|---|
| `requirements.txt` | `orjson` + stdlib only — the project forbids heavy deps; `orjson` is optional-fast JSON (current `build_corpus.py` uses stdlib `json`, which is fine) |
| `AGENTS.md` | Alisha's lane briefing — the ranker seam contract (`dsa_rank_doc` signature), streaming-only rules, boundaries |
| `README.md` | Short lane overview + rules |

## What this lane does NOT do

- No indexing — it emits `corpus.jsonl`; Ahmad's C++ indexer consumes it.
- No serving — nothing here runs at query time.
- NUST bonus data would slot in here later (merge with `source:"nust"`) —
  still pending the field-visit dataset.

## Verify it yourself

```bash
python etl/src/build_corpus.py   # ~1-2 min, prints median-word proof
python etl/src/pack_glove.py     # ~1 min, prints word count + matrix MB
head -n 1 data/processed/corpus.jsonl | python -m json.tool   # inspect a record
wc -l data/processed/corpus.jsonl                            # 103552
```
