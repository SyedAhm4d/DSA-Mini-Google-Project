# engine/ — C++ core (owners: Ahmad = indexer/query core · Rafay = API + ingest)

The heart of the project. Two executables share the same code:

- **`indexer`** (offline): reads `data/processed/corpus.jsonl` → writes the five
  binary artifacts in `data/index/` (lexicon, forward, 64 barrels, docs_meta, docs_text).
- **`server`** (online): loads lexicon + trie + docs_meta + glove_50d.bin into RAM
  (~200 MB), serves `/autocomplete` `/search` `/ingest` over HTTP, queries disk
  barrels via `seekg` offsets, manages the delta index under `shared_mutex`.

## Layout

```
engine/
├── src/          .cpp files (indexer_main, server_main, tokenizer, lexicon, …)
├── include/      .hpp headers — internal APIs between our own modules
└── third_party/  vendored header-only deps (see its README)
```

## Build (Windows)

Prereqs: CMake + one of { Visual Studio Build Tools (MSVC), MSYS2 MinGW-w64 }.

```bash
cd engine
cmake -B build                          # auto-detects MSVC or picks MinGW Makefiles
cmake --build build --config Release
./build/Release/engine                  # MSVC layout
# or ./build/engine                     # MinGW layout
```

## Rules (mirrors AGENTS.md)

- No databases, no external index libs — we write every byte ourselves.
- On-disk formats: **Contract 2** in `../docs/CONTRACTS.md`. `static_assert` every struct.
- Inverted index stays on disk; RAM budget ≤ 4 GB (design target ~200 MB).
- Deps are header-only, vendored in `third_party/` — nothing else to install.
