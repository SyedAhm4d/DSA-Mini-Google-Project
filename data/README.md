# data/ — datasets & generated indexes (everything here is gitignored)

Huge files live here locally on each teammate's machine and are NEVER committed.
Everyone downloads + generates their own copies.

## Layout

```
data/
├── raw/          downloads (gitignored)
│   ├── Posts.xml             296 MB — Stack Exchange "gaming" (Arqade) dump
│   └── glove.6B.50d.txt      ~800 MB — Stanford GloVe vectors
├── processed/    ETL output (gitignored)
│   ├── corpus.jsonl          ~103K merged Q&A articles (Contract 1)
│   ├── glove_50d.bin         400K×50 f32 matrix, L2-normalized
│   └── glove_50d.vocab       word-per-line vocab table
└── index/        indexer output (gitignored)
    ├── lexicon.bin · forward.bin · docs_meta.bin · docs_text.bin
    └── barrels/barrel_000.bin … barrel_063.bin
```

## What to download

1. **Posts.xml** — from the Stack Exchange data dump on archive.org
   (`archive.org/download/stackexchange` — grab the `gaming.stackexchange.com` file;
   the spec PDF lists a `stackexchange_20251231` mirror). Extract the `.7z`,
   keep only `Posts.xml`. License: CC BY-SA 4.0 (attribution noted in proposal).
2. **GloVe** — `nlp.stanford.edu/data/glove.6B.zip` → extract `glove.6B.50d.txt`
   (the 50-dimensional file only; we don't need the other sizes). License: PDDL 1.0.
3. **NUST data (bonus, optional)** — whatever the field visit provides; drop a
   converted JSONL/CSV in `raw/` and the ETL will merge it via `source: "nust"`.
   Don't commit it — may be redistribution-restricted.

## Then generate

```bash
python etl/src/build_corpus.py   # raw → processed/corpus.jsonl
python etl/src/pack_glove.py     # raw → processed/glove_50d.bin + .vocab
engine/build/indexer             # processed → index/   (once indexer exists)
```
