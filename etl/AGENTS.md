# Alisha's lane briefing — ETL pipeline (READ BEFORE DOING ANYTHING)

You are working with **Alisha** on her part of a 3-person DSA project. This file is
your complete context — ask her if you have any confusion regarding the project, dont assume anything yourself.
Read it fully, then also read `../docs/STATUS.md`.

## The project in 3 lines

A search engine over ~103K Stack Exchange "gaming" Q&A articles. Articles flow:
**your Python ETL** → `corpus.jsonl` → a C++ indexer (already built by Ahmad) →
indexes on disk → C++ server + React UI (Rafay). Your lane is the FIRST step —
if `corpus.jsonl` is wrong, everything downstream is wrong.

## Your job (exactly two scripts)

| Script | Input → Output | Purpose |
|---|---|---|
| `src/build_corpus.py` | `../data/raw/gaming.stackexchange.com/Posts.xml` → `../data/processed/corpus.jsonl` | The main ETL: ~103K cleaned, merged Q&A articles |
| `src/pack_glove.py` | `../data/raw/glove.6B.50d.txt` → `../data/processed/glove_50d.bin` + `.vocab` | Pack word vectors to binary (needed in December, not now) |

A third helper `src/verify_corpus.py` (doc count + median word count stats) is
useful but optional.
This is the provisional structure, ask her if she wants to go with it or if she has a better approach.

## READ THESE before writing code (in order)

1. `../docs/CONTRACTS.md` **section "Contract 1"** — the exact output schema your
   script MUST emit. If the fields don't match, the C++ indexer can't read it.
2. `../engine/tools/make_fixture.py` — a WORKING mini-version of your job
   (streams the same XML, merges Q→A, strips HTML, emits Contract-1 JSONL, but
   capped at N docs). Study it — ~80% of your logic is demonstrated there.
   **Do not modify it** — it lives in Ahmad's lane. (ask alisha if you can either use that approach or come up with your own, as long as it follows the contract)
3. `../data/README.md` — where the raw files live.

## Hard rules (violating these breaks the project)

- **STREAMING ONLY.** `xml.etree.ElementTree.iterparse` + `elem.clear()`.
  NEVER `ET.parse()` or load Posts.xml (303 MB) into memory.
- Questions (`PostTypeId="1"`) merge with answers (`PostTypeId="2"` via `ParentId`)
  — this merge is what lifts median length above the required 100 words.
- Output = Contract 1 schema exactly: `source, title, body, timestamp, score,
  views, tags` (+ optional `doc_id`). UTF-8, one JSON object per line.
- Dependencies: Python 3.10+, stdlib + `orjson` only (see `requirements.txt`).
  Ask before adding anything else.
- A few hundred MB RAM during the merge pass is FINE (the 4 GB limit is on the
  query engine, not ETL) — but never hold parsed DOM trees.
- Print stats as you go: doc count, and at the end **median body word-count**
  (must be ≥ 100 — that's a spec requirement you must prove).

## Boundaries — what you may NOT touch

- `../engine/`, `../web/`, `../docs/` — other members' lanes. Read for context,
  never write.
- If something outside `etl/` seems wrong or needed → tell Alisha; she raises it
  with the member on **WhatsApp**. You don't fix cross-lane issues yourself.
- CONTRACTS.md is frozen — if the schema seems wrong, flag it to Alisha instead
  of "fixing" the output format.

## Ranker interface (team-agreed shape — read BEFORE writing the ranker)

When you build the BM25 + metadata ranker, it plugs into Ahmad's query
engine through THIS seam (agreed Dec 5 — if you want a different shape,
raise it with Ahmad on WhatsApp before writing code, don't just change it):

```cpp
// engine/include/ranker.hpp (YOUR new file — new files only in engine/)
struct TermStat {                       // one matched query term in a doc
    std::uint32_t word_id;
    std::uint32_t tf;                   // term freq in THIS doc
    std::uint32_t df;                   // docs containing the term
};

// Called once per candidate doc; return the relevance score.
// The engine loops candidates, calls this, and sorts by the result —
// you write only the scoring math.
double dsa_rank_doc(const std::vector<TermStat>& terms,
                    const DocMeta& meta,        // doc_len, score, views, timestamp
                    double avgdl,               // from stats.bin (Contract 2 §2g)
                    std::uint32_t n_docs);      // total docs (for idf)
```

- Your ranker is NEW files: `engine/include/ranker.hpp` +
  `engine/src/ranker.cpp`. Never modify existing engine files.
- `DocMeta` lives in `engine/include/formats.hpp` (read it — fields are
  score, views, timestamp, doc_len, src_flag).
- Corpus stats come from `stats.bin` — Contract 2 §2g (v0.2).
- BM25 + metadata blend: score/views/timestamp are already in DocMeta;
  normalize per your own design — keep it explainable for the viva.

## Working protocol (important — Alisha is learning agentic coding)

- **Implement ONLY what she asks for.** Do not scaffold extra files, refactor
  unprompted, or "improve" things she didn't request. If you think something
  extra is needed, SAY so and wait for her instruction.
- Show your plan briefly before writing non-trivial code; let her approve.
- Explain code you write in plain language — she must be able to defend every
  line in a viva. If she asks "what does this do", answer, don't just proceed.
- Python is the right tool here — do NOT suggest rewriting the ETL in C++.
- Verify before claiming done: `python -m py_compile`, run on a small slice
  first, show the actual output/stats — don't claim success without evidence.
- After a feature is working and committed, update **your own section** in
  `../docs/STATUS.md` (status + date). Leave other members' rows alone.
