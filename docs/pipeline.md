# Search Engine Architecture & End-to-End Pipeline Breakdown

Each layer in the technology stack has a strict boundary of responsibility so that heavy text parsing stays in Python, memory-critical DSA operations run at native speed in C++, and user interaction remains responsive in React.

---

## 1. Layer-by-Layer Breakdown (What Handles What)

### Layer 1: Offline ETL Pipeline — Python 3 (`xml.etree`, `re`, `orjson`)
* **What it handles:** Raw data ingestion, HTML sanitization, Q&A thread merging, metadata normalization, and text-to-binary vector conversion. It runs **only once offline** before the C++ engine starts.
* **How it works:**
  1. `xml.etree.ElementTree.iterparse` streams through the `296 MB` `Posts.xml` file (and NUST Data Center files when added) element-by-element while clearing processed nodes, keeping RAM under **15 MB**.
  2. It links every answer (`PostTypeId="2"`) to its parent question (`PostTypeId="1"`), strips HTML tags via compiled `re` patterns, normalizes metadata (`Score`, `ViewCount`, `CreationDate`, `Tags`), and writes clean records to `corpus.jsonl` using `orjson`.
  3. A companion Python script converts the raw text `glove.6B.50d.txt` file into a compact, L2-normalized binary matrix (`glove_50d.bin`) so C++ can load it directly into memory in milliseconds.

### Layer 2: Static Embeddings — GloVe `glove.6B.50d` (Binary `.bin`)
* **What it handles:** Semantic similarity and synonym/concept expansion without violating the project ban on LLMs and transformer models.
* **How it works:**
  * Contains $400{,}000$ pre-trained words, each represented as a $50$-dimensional `float32` vector occupying **~80 MB of RAM**.
  * Because all vectors are pre-normalized to unit length ($\|\vec{v}\| = 1$), computing cosine similarity between a query word and the entire vocabulary reduces to a raw dot product ($\vec{v}_q \cdot \vec{v}_i$). C++ executes this loop with `-O3` SIMD vectorization in **~2–4 ms**, pulling the top 2 nearest conceptual neighbors ($\cos\theta \ge 0.65$) to expand the user's query.

### Layer 3: Core DSA & Indexer — C++17 / C++20 (`-O3`, STL, Binary `fstream`)
* **What it handles:** Every core data structure, disk storage file, ranking algorithm, and concurrency lock—built from scratch with **zero external databases**.
* **How it works (Split into Two Modes):**
  * **Offline Index Builder:** Reads `corpus.jsonl` in $10{,}000$-document batches, tokenizes/stems words, assigns sequential `word_id`s, and writes five flat binary files to disk:
    1. `lexicon.bin`: Maps vocabulary terms $\rightarrow$ `word_id`, document frequency (`df`), barrel ID, and byte offset.
    2. `forward.bin`: Maps `doc_id` $\rightarrow$ list of `word_id`s, term frequencies, and positions.
    3. `barrels/barrel_000.bin` – `barrel_063.bin`: 64 partitioned inverted index files storing sorted posting lists.
    4. `docs_meta.bin`: Fixed `32-byte` structs containing `score`, `views`, `timestamp`, `doc_len`, `source_flag`, and text offsets.
    5. `docs_text.bin`: Raw titles and bodies stored on disk for snippet extraction.
  * **Online Query & Ingestion Engine:**
    * Holds the **Compressed Radix Trie** (with top-5 completions cached per node for $< 1\text{ ms}$ autocomplete), the **Lexicon hash map**, the **GloVe matrix**, and the **`docs_meta` array** in RAM (~193.4 MB total).
    * Uses `seekg` to read **only the specific disk barrels** needed for a query, intersects multi-word posting lists using **Galloping (Exponential) Search**, ranks candidates via **BM25 + metadata weights** inside a **Min-Heap ($K=50$)**, and manages live document additions through an in-memory **Delta Index** protected by `std::shared_mutex`.

### Layer 4: Backend REST API — `cpp-httplib` + `nlohmann/json`
* **What it handles:** Network communication between the browser and the C++ engine.
* **How it works:**
  * `cpp-httplib` is embedded directly inside the C++ executable as a multi-threaded HTTP server—meaning there is **no separate Python/Node backend** and **zero inter-process communication (IPC) overhead**.
  * Exposes three JSON endpoints using `nlohmann/json`:
    * `GET /autocomplete?q=...` $\rightarrow$ queries the in-memory Radix Trie and returns 3–5 prefix suggestions.
    * `GET /search?q=...&page=...` $\rightarrow$ triggers GloVe expansion, barrel disk seeks, BM25 ranking, and returns paginated JSON results with highlighted snippets.
    * `POST /ingest` $\rightarrow$ accepts uploaded JSON files, `.txt` files, or manual form submissions, acquires a brief write lock to update the RAM Delta Index, and queues background disk compaction.

### Layer 5: Frontend Web UI — React 18 + Vite + Tailwind CSS
* **What it handles:** User presentation, input debouncing, pagination controls, and document upload forms.
* **How it works:**
  * **Search & Autocomplete:** As the user types, a `30 ms` debounce timer fires `GET /autocomplete` to render a live dropdown below the search bar. Pressing Enter sends `GET /search`.
  * **Results & Metadata Display:** Renders ranked cards showing the title, highlighted text snippet, metadata badges (`Score`, `Views`, `Date`, `Tags`, and `NUST` vs. `Gaming` source tags), semantic expansion tags (e.g., *"Also matched: controller, gamepad"*), and page navigation.
  * **Ingestion Modal:** Provides a clean interface where users can upload a `.json` or `.txt` file or type a new article manually to hit `POST /ingest`.

---

## 2. End-to-End Pipeline Followed by the System

### Phase A: Offline Preparation (Run Once Before Launching Server)
1. **Python ETL:** `Posts.xml` (+ NUST dataset) $\xrightarrow{\text{Python 3}}$ `corpus.jsonl` ($103{,}552+$ clean articles, median $193$ words).
2. **Vector Packing:** `glove.6B.50d.txt` $\xrightarrow{\text{Python 3}}$ `glove_50d.bin` ($80\text{ MB}$ binary matrix).
3. **C++ Indexing:** `corpus.jsonl` $\xrightarrow{\text{C++ Indexer}}$ `lexicon.bin` + `forward.bin` + `64 barrel files` + `docs_meta.bin` + `docs_text.bin`.

### Phase B: Server Boot Sequence
1. The compiled C++ `cpp-httplib` server starts up.
2. It loads `lexicon.bin` into RAM, constructs the **Compressed Radix Trie**, loads `docs_meta.bin` into a contiguous `std::vector`, and maps `glove_50d.bin` into RAM (~193.4 MB total footprint).
3. The 64 barrel files and `docs_text.bin` remain closed on disk until queried.

### Phase C: Live User Search Flow
1. **Typing:** User types `"dark soul"` $\rightarrow$ React debounces (`30 ms`) $\rightarrow$ `GET /autocomplete?q=dark+soul` $\rightarrow$ C++ Radix Trie returns `["dark souls", "dark souls 3", "dark souls remastered"]` in **$< 1\text{ ms}$**.
2. **Searching:** User submits query $\rightarrow$ `GET /search?q=dark+souls+boss`:
   * **Step 1 (Lock & Expand):** `cpp-httplib` worker acquires a `std::shared_lock` (read lock) and queries `glove_50d.bin` for semantic neighbors (e.g., `boss` $\rightarrow$ `enemy`, `fight`).
   * **Step 2 (Barrel Seek):** Lexicon resolves each `word_id` to its `barrel_id` (`word_id % 64`) and byte offset; C++ seeks into only those specific barrel files on disk to read sorted posting lists (plus any matching postings in the RAM Delta Index).
   * **Step 3 (Merge & Rank):** Galloping search intersects/unions the posting lists, computes **BM25 + Title Boost + Score/Date metadata weights**, and pushes candidates into a **Min-Heap ($K=50$)**.
   * **Step 4 (Snippet & Respond):** C++ reads raw text from `docs_text.bin` for only the top 10 results on the requested page, serializes via `nlohmann/json`, and React renders the result cards in **~25–80 ms total**.

### Phase D: Live Dynamic Ingestion Flow
1. User uploads a `.json` or `.txt` file (or submits manual text) in the React modal $\rightarrow$ `POST /ingest`.
2. A background C++ worker tokenizes the new document, appends its records to `forward.bin`, `docs_meta.bin`, and `docs_text.bin`, and acquires a microsecond `std::unique_lock` to insert its postings into the in-memory **Delta Index** and **Radix Trie**.
3. The new document is immediately searchable in **$< 50\text{ ms}$** without pausing active user searches, while a background compactor periodically flushes accumulated delta postings into the permanent disk barrels.