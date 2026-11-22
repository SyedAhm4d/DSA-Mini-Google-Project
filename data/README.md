# data/ — datasets & generated indexes (everything here is gitignored)

Huge files live here locally on each teammate's machine and are NEVER committed.
Everyone downloads + generates their own copies.

## Layout

```
data/
├── raw/          downloads (gitignored)
│   ├── gaming.stackexchange.com/     ← Arqade dump (already in place ✅)
│   │   ├── Posts.xml                 303 MB — THE file the ETL reads (103,552 questions)
│   │   ├── license.txt               CC BY-SA — keep it next to the data
│   │   └── (Comments/Users/Votes/…   unused by our pipeline — safe to ignore or delete)
│   └── glove.6B.50d.txt      ~800 MB — Stanford GloVe vectors (STILL NEEDED)
├── processed/    ETL output (gitignored)
│   ├── corpus.jsonl          ~103K merged Q&A articles (Contract 1)
│   ├── glove_50d.bin         400K×50 f32 matrix, L2-normalized
│   └── glove_50d.vocab       word-per-line vocab table
└── index/        indexer output (gitignored)
    ├── lexicon.bin · forward.bin · docs_meta.bin · docs_text.bin
    └── barrels/barrel_000.bin … barrel_063.bin
```

## What to download

1. **Posts.xml** — ✅ already at `raw/gaming.stackexchange.com/Posts.xml`.
   (For teammates: archive.org `stackexchange` dump → `gaming.stackexchange.com.7z`
   → extract; only `Posts.xml` is required. License: CC BY-SA 4.0.)
2. **GloVe** — `nlp.stanford.edu/data/glove.6B.zip` → extract `glove.6B.50d.txt`
   (the 50-dimensional file only; we don't need the other sizes). License: PDDL 1.0.
   *Not needed until semantic-search work in December — not a Nov 29 blocker.*
3. **NUST data (bonus, optional)** — whatever the field visit provides; drop a
   converted JSONL/CSV in `raw/` and the ETL will merge it via `source: "nust"`.
   Don't commit it — may be redistribution-restricted.

## Then generate

```bash
python etl/src/build_corpus.py   # raw → processed/corpus.jsonl
python etl/src/pack_glove.py     # raw → processed/glove_50d.bin + .vocab
engine/build/indexer             # processed → index/   (once indexer exists)
```
