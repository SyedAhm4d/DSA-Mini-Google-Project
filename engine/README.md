# engine/ — C++ core (owners: Ahmad = indexer/query core · Rafay = API + ingest)

The heart of the project. Three working executables share the same code:

- **`indexer`** (offline): reads `data/processed/corpus.jsonl` → writes the five
  binary artifacts in `data/index/` (lexicon, forward, N barrels, docs_meta, docs_text).
  `--barrels N` selects the partition count (default 64; `1` = monolithic `inverted.bin`).
- **`inspect`**: reads the binary files back for verification (stats, `--word`, `--doc`).
- **`query`** (the barrels demo): `query <index_dir> word...` → lexicon resolves each
  term's (barrel file, offset, length) → `seekg`-reads ONLY those segments →
  AND-intersects postings. Prints exactly which files were touched and bytes read
  vs. total index size — the "efficiently load relevant barrels" evidence.
- **`server`** (planned): will reuse the same read path under HTTP.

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

### Important: "Permission denied" on this machine

This PC enforces a **Windows Application Control policy** that blocks running
freshly-compiled unsigned `.exe`s. Workaround used so far — build and run inside
**WSL** (Ubuntu-24.04 is installed; Linux binaries aren't subject to the policy):

```bash
wsl -d Ubuntu-24.04
cd "/mnt/v/University/Fall 2026/Data Structures and Algorithm/Project/engine"
g++ -std=c++20 -Wall -Wextra -O3 -Iinclude -Ithird_party \
    -o indexer src/indexer_main.cpp src/tokenizer.cpp src/lexicon.cpp src/index_files.cpp
g++ -std=c++20 -Wall -Wextra -O3 -Iinclude -Ithird_party \
    -o inspect src/inspect_main.cpp src/tokenizer.cpp src/lexicon.cpp src/index_files.cpp
g++ -std=c++20 -Wall -Wextra -O3 -Iinclude -Ithird_party \
    -o query src/query_main.cpp src/tokenizer.cpp src/lexicon.cpp src/index_files.cpp
```

The API server (add `-pthread` on Linux, `-lws2_32` on Windows):

```bash
g++ -std=c++20 -Wall -Wextra -O3 -Iinclude -Ithird_party -pthread -o server \
    src/server_main.cpp src/compactor.cpp src/delta_index.cpp src/ingest_parser.cpp \
    src/query_engine.cpp src/snippets.cpp src/trie.cpp src/ranker.cpp src/glove.cpp \
    src/tokenizer.cpp src/lexicon.cpp src/index_files.cpp
./server ../data/index --port 18080 --compact-secs 30   # short interval for a demo
```

(If App Control is later relaxed — e.g., Visual Studio dev tools get whitelisted —
the Windows build path above applies unchanged.)

## Rules (mirrors AGENTS.md)

- No databases, no external index libs — we write every byte ourselves.
- On-disk formats: **Contract 2** in `../docs/CONTRACTS.md`. `static_assert` every struct.
- Inverted index stays on disk; RAM budget ≤ 4 GB (design target ~200 MB).
- Deps are header-only, vendored in `third_party/` — nothing else to install.
