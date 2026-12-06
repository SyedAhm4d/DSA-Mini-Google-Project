# perf.md — measured performance vs spec targets

Measured Dec 6 on the FULL index (`data/index` built from all 103,552
corpus.jsonl docs; 64 barrels; index on disk = 596 MB total).
Machine: Windows 11, MSVC-class MinGW g++ -O3 build, index on mapped drive.

Spec targets (project-description.pdf): autocomplete < 100 ms ·
1-word query < 500 ms · 5-word query < 1.5 s · RAM ≤ 4 GB.

## Query latency (engine.query — segment reads + intersect, warm OS cache)

| Query | Terms loaded | Bytes read | Exec time | Spec | Margin |
|---|---|---|---|---|---|
| `ps3` (df 2,280) | 1 | 43 KB | **1.6 ms** | <500 ms | ~300× |
| `the` (df 102,134 — worst case) | 1 | 6.6 MB | **71.9 ms** | <500 ms | ~7× |
| `minecraft ps3 save world game` | 5 | 1.5 MB | **23.0 ms** | <1.5 s | ~65× |
| `how do i get skyrim` (dense terms) | 5 | 6.2 MB | **75.1 ms** | <1.5 s | ~20× |

Every term loads exactly ONE segment via `seekg` to its lexicon-stored
offset — read time scales with that term's df, not index size.

## Startup (one-time, server boot — NOT per query)

| Step | Cost |
|---|---|
| `Engine` open: lexicon.bin load + layout detect | ~125–133 ms |

The CLI re-opens per invocation for measurement honesty; the real server
pays this once and holds it resident.

## RAM footprint (analytical — measured-RSS pending server runtime)

| Structure | Size |
|---|---|
| LexiconMap (190,142 words → entries) | ~15–20 MB |
| Per-query loaded segments | ≤ ~7 MB (worst single term) |
| Result candidates | < 1 MB |
| **Design budget** | **~25 MB query-side** (≪ 4 GB ceiling) |

The ≤4 GB budget binds at the *server* (lexicon + docs_meta + trie +
GloVe 76 MB + delta index resident) — projected ~200 MB total, to be
measured live at server run.

## Verification commands

```bash
indexer corpus.jsonl index_out          # build (19.6 s on 103K docs)
query index_out the                     # worst-case 1-word
query index_full minecraft ps3 save world game
```

All numbers reproducible via `query <index_dir> <words>` — the
`engine open` / `query exec` lines are the timings above.
