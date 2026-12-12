# perf.md — measured performance vs spec targets

Measured Dec 6 on the FULL index (`data/index` built from all 103,552
corpus.jsonl docs; 64 barrels; index on disk = 596 MB total).
Machine: Windows 11, MSVC-class MinGW g++ -O3 build, index on mapped drive.

**Updated Dec 12** — re-measured with BM25 ranking (`dsa_rank_doc`) and
optional GloVe expansion (`--glove`) wired into `Engine::query`.

Spec targets (project-description.pdf): autocomplete < 100 ms ·
1-word query < 500 ms · 5-word query < 1.5 s · RAM ≤ 4 GB.

## Query latency (engine.query — segment reads + intersect + rank, warm OS cache)

| Query | Terms loaded | Bytes read | Exec time | Spec | Margin |
|---|---|---|---|---|---|
| `ps3` (df 2,280) | 1 | 43 KB | **2.1 ms** | <500 ms | ~240× |
| `the` (df 102,134 — worst case) | 1 | 6.6 MB | **130.8 ms** | <500 ms | ~4× |
| `minecraft ps3 save world game` | 5 | 1.5 MB | **36.1 ms** | <1.5 s | ~42× |
| `how do i get skyrim` (dense terms) | 5 | 6.2 MB | **70.8 ms** | <1.5 s | ~21× |

Ranking adds ~60 ms only on the pathological 102K-candidate case
(`the`); typical queries stay single-digit-to-tens of ms. Read time
still scales with each term's df, not index size.

## With GloVe expansion (`--glove`, glove_50d.bin resident)

| Query | Segments | Bytes | Exec time | Candidates |
|---|---|---|---|---|
| `ps3` → +xbox, ps2 | 3 | 154 KB | **21.8 ms** | 6,849 |
| `minecraft ps3 save world game` → +xbox, ps2 | 7 | ~1.7 MB | **72.1 ms** | — |

Expansion costs one extra segment read per accepted neighbour (~70 ms
nearest-neighbour scan per query term, amortized inside exec time).
Candidates roughly triple on expandable terms — ranking absorbs it.

## Startup (one-time, server boot — NOT per query)

| Step | Cost |
|---|---|
| `Engine` open: lexicon + layout + stats + docs_meta preload | ~115–130 ms |
| `Glove` load (400K×50 f32 = 76 MB) — once, only with `--glove`/server | ~285–300 ms |

Server total boot ≈ 0.5 s — paid once, held resident.

## RAM footprint

| Structure | Size |
|---|---|
| LexiconMap (190,142 words → entries) | ~15–20 MB |
| docs_meta.bin preloaded (103,552 × 32 B) | ~3.3 MB |
| GloVe matrix + vocab (400,001 × 50 f32) | ~80 MB |
| Trie (autocomplete, server-side) | ~25 MB |
| Per-query loaded segments | ≤ ~7 MB (worst single term) |
| **Measured on live VM (e2-micro)** | **~289 MB RSS** |

The ≤4 GB budget binds at the *server* — measured 289 MB RSS on the
deployed GCP instance with lexicon + meta + trie + GloVe + delta all
resident. ≪ 4 GB ceiling with >10× headroom.

## Verification commands

```bash
indexer corpus.jsonl index_out          # build (19.6 s on 103K docs)
query index_out the                     # worst-case 1-word
query index_full minecraft ps3 save world game
query index_full --glove ps3            # + GloVe expansion, BM25 ranks
```

All numbers reproducible via `query <index_dir> [--glove] <words>` —
the `engine open` / `query exec` lines are the timings above.
Live server numbers: `took_ms` field in `/search` responses on the
deployed instance.
