# etl/ — Python streaming ETL (owner: Alisha)

Runs **once, offline**, before the C++ engine ever starts. Turns raw datasets into
the clean artifacts the indexer consumes.

## Scripts (to build)

| Script                    | Input                          | Output                                |
|---------------------------|--------------------------------|---------------------------------------|
| `src/build_corpus.py`     | `data/raw/gaming.stackexchange.com/Posts.xml` | `data/processed/corpus.jsonl` |
| `src/pack_glove.py`       | `data/raw/glove.6B.50d.txt`    | `data/index/glove_50d.bin` + `.vocab` |
| `src/verify_corpus.py`    | `data/processed/corpus.jsonl`  | stats: doc count, median words (≥100) |

## Rules

- **Streaming only** — `xml.etree.ElementTree.iterparse` + `elem.clear()`.
  Posts.xml is 296 MB; RAM must stay ≲ 15 MB. Never load the file whole.
- Questions (`PostTypeId=1`) merged with their answers (`PostTypeId=2` via `ParentId`) —
  this merge is what lifts median length above the 100-word requirement.
- Output schema is **Contract 1** in `../docs/CONTRACTS.md`. Match it exactly.
- Setup: `pip install -r requirements.txt` (stdlib + orjson only).
