# Context & Specification File: NUST SEECS DSA Semester Project Proposal

> **Instructions for Claude:** Use this context file to generate a formal, academic **DSA Semester Project Proposal** for a Software Engineering student group at **NUST SEECS (School of Electrical Engineering and Computer Science), Islamabad**. Before generating the final proposal, check if the user has provided their **Group Members (Names + CMS IDs)**, **Chosen Dataset**, and **Preferred Tech Stack**; if any of those are missing, either ask for them briefly or use the proven reference architecture below while marking group fields as placeholders. Do **not** include a weekly execution schedule unless the user explicitly asks for one.

## 1. Official Course & Project Constraints (Non-Negotiable)

Every technical decision in the proposal must explicitly satisfy the following rubric requirements:

### 1.1 Dataset Selection Rules

* **Minimum Corpus Size:** At least **45,000** distinct articles / webpages / emails / items.

* **Text Density:** Median item length must be **at least 100 words** of text.

* **Metadata Signals:** At least **2 metadata fields** (e.g., dates, scores, view counts, categories, tags, citations) must be incorporated into the ranking formula.

* **Prohibited Datasets (Strictly Banned — including subsets, re-uploads, and derivatives):**

   1. Massive Scholarly Dataset: 5M Papers 36M Citations

   2. Medium Articles Dataset (Kaggle)

   3. Global News Dataset (Kaggle)

   4. The Movies Dataset (Kaggle)

   5. All the news (Kaggle)

   6. Spotify Music Dataset

   7. GitHub Repositories Dataset

   8. Popular Blog Post Dataset

   9. Enron Email

  10. Wikipedia Articles

  11. Nela-GT 2022 or older versions

  12. CORD-19 (including Kaggle re-uploads and TREC-COVID / BEIR)

  13. S2ORC and other Semantic Scholar datasets (S2AG, peS2o)

* **Bonus Dataset Opportunity (+2 Marks):** Incorporating the **NUST Data Center dataset** (from the SEECS industrial field visit) awards **+2 bonus marks**. If the team does not yet have the NUST dataset in hand, include a **Placeholder Integration Plan** explaining how it will be normalized and merged into the primary dataset upon receipt.

### 1.2 Core Data Structures & Indexing Rules

* **Zero Databases Allowed:** Databases (SQLite, PostgreSQL, MongoDB, Elasticsearch, etc.) **cannot** be used to store any indexing data. All index structures must be stored in **flat/binary files** on disk.

* **Required Core Structures:**

  1. **Lexicon:** Stores all unique vocabulary words in files, assigning each word a distinct integer ID (`word_id`).

  2. **Forward Index:** Stores the list of `word_id`s (and frequencies/positions) per document in files, serving as the intermediate structure to build the inverted index.

  3. **Inverted Index:** Stores the list of matching documents (postings) per `word_id` in files.

  4. **Barrels:** The inverted index must be partitioned into smaller disk chunks (**barrels**) so the entire inverted index is never loaded into RAM at once.

  5. **Word Autocomplete:** Real-time prefix suggestions (3–5 suggestions) using an efficient data structure (**Trie / Compressed Radix Trie** recommended) responding within **< 100 ms** per keystroke.

### 1.3 Search, Semantic Expansion & Ranking Rules

* **Single-Word & Multi-Word Search:** Must retrieve documents containing all/relevant query words even when non-adjacent.

* **Semantic Search (Strict Model Restriction):** Must understand synonyms and conceptually similar queries using **pre-trained static word embeddings** (**Word2Vec**, **GloVe**, or **FastText**) with **custom-implemented semantic matching logic** (e.g., cosine similarity / dot product). **Large Language Models (LLMs) and transformer-based embeddings (BERT, Sentence-Transformers, OpenAI, etc.) are strictly prohibited.**

* **Ranking:** Must rank results using term frequency, term position/field weight (e.g., title boost), and **at least two metadata fields** (PageRank is not required).

* **Dynamic Content Addition:** Users must be able to add new content in **three formats**:

  1. **JSON file** (matching dataset schema)

  2. **Plain text (`.txt`) file**

  3. **Manual entry via the User Interface**
     Newly added documents must be searchable within **< 1 minute** and must **not block concurrent search queries**.

### 1.4 Performance, Memory & Deployment Targets

* **Query Latency:**

  * Single-word queries: **< 500 ms**

  * 5-word queries: **< 1.5 seconds (1,500 ms)**

  * No significant slowdown as query length scales (2, 3, 4, 5 words) or on datasets > 45,000 items.

* **RAM Ceiling (Pre-trained word embeddings count toward this limit):**

  * $\le$ **2 GB RAM** for datasets under 100,000 documents.

  * $\le$ **4 GB RAM** for datasets over 100,000 documents.

* **UI & Deployment:** Modern web or desktop GUI (React, Vue, Angular, Flask/Django, FastAPI, Node/Express, etc.) with autocomplete dropdown, pagination, and content-addition UI, deployed online with a **publicly accessible URL** (Render, Railway, Fly.io, AWS, Azure, GCP, DigitalOcean, etc.).

## 2. Proven Reference Architecture (Customizable Template)

If the user has not finalized their own technical design, use or adapt this verified high-performance blueprint:

| Layer | Recommended Choice | Alternative Choice | Key Technical Justification | 
| ----- | ----- | ----- | ----- | 
| **Core DSA & Indexer** | **C++17 / C++20** (`-O3`, binary `fstream`) | **Python 3.11+** (`struct`, `array('I')`, `mmap`) | C++ keeps runtime RAM \~190 MB and avoids Python GIL stalls during background indexing. | 
| **Backend REST API** | **Crow** (or `cpp-httplib`) + `nlohmann/json` | **FastAPI** + `orjson` | Serves `/search`, `/autocomplete`, and `/ingest` directly from the engine process. | 
| **Frontend UI** | **React 18 + Vite + Tailwind CSS** | Vue 3 / Next.js / Vanilla JS | Debounced (30 ms) Trie autocomplete dropdown, pagination, snippet highlighting, and multi-format upload modal. | 
| **Offline ETL** | **Python 3** (`xml.etree`, `re`, `orjson`) | Python `pandas` / `polars` | Streams raw dumps into a unified normalized `corpus.jsonl` before binary indexing. | 
| **Static Embeddings** | **GloVe `glove.6B.50d`** (binary `float32`) | FastText 50d/100d or Word2Vec | 400k × 50 `float32` vectors occupy only **\~80 MB RAM**, leaving > 95% of the RAM budget free. | 
| **Deployment** | **Docker + Render / Fly.io / Railway** | Azure / AWS EC2 | Packages backend binary, static UI, and persistent volume for index barrels. | 

### Key Algorithmic Mechanisms to Include

1. **64-Bucket Barrel Partitioning:** Partition inverted index postings across 64 binary files (`barrel_000.bin` – `barrel_063.bin`) via `word_id % 64`. Queries seek (`seekg` / `pread`) only the specific byte offsets of queried words.

2. **Compressed Radix Trie with Cached Top-5:** Each Trie node pre-caches the top-5 highest-frequency completions in its subtree for $O(L)$ prefix lookup in **< 1 ms**.

3. **Galloping (Exponential) Search Intersection:** Intersect sorted `doc_id` posting lists on multi-word queries using exponential strides + binary search (`std::lower_bound`) to prevent slowdown on 2–5 word queries.

4. **Custom GloVe Cosine Expansion:** L2-normalize GloVe vectors offline; at query time, compute exact dot products ($\vec{v}_q \cdot \vec{v}_i$) and expand each query word with up to 2 semantic neighbors ($\cos\theta \ge 0.65$) at dampened weight ($0.35 \times \cos\theta$).

5. **Non-Blocking Delta Index (`std::shared_mutex`):** Search threads hold shared read locks across disk barrels + a lightweight in-memory Delta Inverted Index. New documents append to disk and enter the RAM Delta Index in **< 50 ms**, with background compaction merging delta postings into disk barrels every 500 documents or 30 seconds.

## 3. Dataset Tips for Other Groups

* **Stack Exchange Data Dumps** (e.g., *Gaming / Arqade*, *Ask Ubuntu*, *Server Fault*, *Super User*, *Physics*, *Mathematics*): Explicitly mentioned as an ideal source in the rubric and completely absent from the banned list.

  * *Pro Tip on Median Length:* Standalone Stack Exchange questions sometimes have a median below 100 words (e.g., 72 words on `gaming.stackexchange.com`). Merging each Question (`PostTypeId="1"`) with its Answers (`PostTypeId="2"` via `ParentId`) preserves all 103,552+ threads while boosting the median word count to **193.0 words** (mean **271.0 words**).

* **NUST Data Center Dataset Placeholder:** If integrating alongside a primary dataset, normalize popularity metrics (`Score`/`ViewCount`) to $[0, 1]$ per source during Python ETL so high-traffic Stack Exchange posts do not drown out NUST records, and add a 1-bit `source_flag` to the fixed-size `32-byte` metadata struct (`docs_meta.bin`) for UI source badges and filtering.

## 4. Document Styling & Tone Requirements (Anti-Generic-AI Formatting)

When generating the proposal (whether in Markdown, HTML/PDF, or DOCX), adhere strictly to the **NUST SEECS formal academic proposal aesthetic**:

1. **Typography & Palette:**

   * Use classic academic serif typography (`Times New Roman` / `Liberation Serif` / `Georgia`, `10pt–10.5pt` body, `1.4–1.45` line height) with justified paragraphs.

   * Use a clean **monochrome academic palette** (`#000000` / `#111111` text, `1px–1.5px solid #000000` horizontal rules and table borders, `#efefef` light gray table headers). **Avoid** bright SaaS gradients, rounded colored cards, emojis, or decorative badges.

2. **Institutional Masthead:**

   * Centered header block:

     * `NATIONAL UNIVERSITY OF SCIENCES AND TECHNOLOGY (NUST)`

     * `School of Electrical Engineering and Computer Science (SEECS), H-12 Islamabad`

     * Banner: `DATA STRUCTURES & ALGORITHMS — SEMESTER PROJECT PROPOSAL`

     * Clean metadata block (`Course`, `Project Title`, and optionally `Course Instructor` / `Lab Engineer` if supplied by the user).

3. **Structured Tables with Roman-Numeral Captions:**

   * Label every table centered above the grid in bold (`Table I: ...`, `Table II: ...`, etc.).

   * Recommended tables:

     * **Table I:** Project Team, CMS IDs, Primary Roles, and Key Responsibilities.

     * **Table II:** Empirical Dataset Verification (Total Items, Median Words, Metadata Fields, RAM Tier).

     * **Table III:** Languages, Frameworks, and Core Dependencies.

     * **Table IV:** End-to-End Indexing, Retrieval, Semantic Expansion, and Dynamic Ingestion Pipeline.

     * **Table V:** Runtime Memory Allocation Breakdown vs. Applicable RAM Ceiling (2 GB or 4 GB).

     * **Table VI:** Latency Targets and Architectural Guarantees.

4. **Sections to Exclude:**

   * Do **not** include a weekly timeline / Gantt chart / execution schedule unless the user specifically requests one.