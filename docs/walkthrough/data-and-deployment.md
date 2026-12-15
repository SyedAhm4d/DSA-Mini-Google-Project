# `data/` + deployment — where the bytes live and how it's running

Two topics: the `data/` folder convention (nothing in it is committed), and
the actual production deployment — GCP VM for the C++ server, Vercel for
the website.

---

## `data/` — the uncommitted workspace

**Everything under `data/` is gitignored.** Datasets are hundreds of MB and
indexes are ~600 MB — nobody commits them; every teammate generates their
own locally. Only `data/README.md` is in git.

```
data/
├── raw/              downloads — never committed
│   ├── gaming.stackexchange.com/
│   │   ├── Posts.xml            ~303 MB — the Arqade dump (103,552 questions)
│   │   └── license.txt          CC BY-SA — keep it with the data
│   └── glove.6B.50d.txt         ~171 MB — Stanford GloVe vectors
├── processed/        ETL output — never committed
│   ├── corpus.jsonl             103,552 docs (Contract 1)
│   ├── glove_50d.bin            400,001 × 50 float32 matrix (76.3 MB)
│   └── glove_50d.vocab          word-per-line vocabulary
└── index/            indexer + packer output — never committed
    ├── lexicon.bin              word → (word_id, df, barrel, offset, len)
    ├── forward.bin              doc_id → its terms+positions
    ├── docs_meta.bin             103,552 × 32-byte records
    ├── docs_text.bin             "title\nbody" blobs
    ├── stats.bin                 doc_count, total_tokens, avgdl
    ├── barrels/barrel_000..063   the 64-file inverted index (~228 MB)
    ├── glove_50d.bin / .vocab    copied/packed here for the server
    └── delta_docs.jsonl          created at runtime by /ingest (VM only)
```

Regenerate everything:

```bash
python etl/src/build_corpus.py    # raw Posts.xml → processed/corpus.jsonl
python etl/src/pack_glove.py      # raw glove txt → index/glove_50d.bin+.vocab
./indexer data/processed/corpus.jsonl data/index   # → all index files
```

---

## Production deployment — two free hosts, $0/month

### The backend: GCP Compute Engine VM

| Fact | Value |
|---|---|
| VM name | `dsa-search` |
| Machine | `e2-micro` (Always Free tier) |
| Zone / project | `us-west1-b` / `project-738f4511-9444-4c1d-9ff` ("My First Project") |
| External IP | `35.212.208.51` — **ephemeral**: stable while running, but changes if the VM is *stopped* then started. Don't stop it. |
| Firewall | `allow-18080` — tcp:18080 open to the world |
| Service | `dsa.service` (systemd) — runs `~/engine/server ~/index --port 18080`, auto-restart on crash/boot |
| Disk | ~30 GB standard PD; index ~600 MB |
| RAM | server RSS ≈ 35 MB idle, ~289 MB with GloVe loaded |
| Swap | 2.1 GB swapfile added (e2-micro has only 1 GB RAM — headroom for indexing/boot) |
| Cost guard | $1/month budget alert → emails at $0.50 / $0.90 spend |

**How it got there** (all done on-box):

1. Audited the project was empty/billable-safe, created the VM + firewall.
2. `git archive` of the `weblocal` branch → `deploy.tgz` (engine source +
   `corpus.jsonl`) → `scp`'d up.
3. On the VM: `g++ -std=c++20 -O3` build → `./indexer corpus.jsonl index`
   (~3m35s on the small VM) → 596 MB index.
4. Uploaded `glove_50d.bin` + `.vocab` (77 MB) into `~/index/`.
5. Wrote `/etc/systemd/system/dsa.service`, enabled + started it.

SSH access: `gcloud compute ssh dsa-search --zone=us-west1-b` (config alias
`dsa-search.us-west1-b.project-738f4511-9444-4c1d-9ff`, key
`~/.ssh/google_compute_engine`).

### The frontend: Vercel

- Project deployed from `web/` → https://web-two-orcin-42.vercel.app
- `npm run build` → static `dist/` served by Vercel's CDN.
- `web/vercel.json` rewrites `/search`, `/autocomplete`, `/ingest` →
  `http://35.212.208.51:18080/…` — the proxy that makes the whole thing work.

### The critical env-var rule

`VITE_API_BASE_URL` must be **unset/empty** in Vercel. Why:

- Vite bakes env vars into the JS bundle **at build time**.
- Empty → app fetches `/search` same-origin → Vercel rewrite → VM ✅
- `http://35.212.208.51:18080` → HTTPS page fetching HTTP = **mixed content
  block** ❌
- `https://35.212.208.51:18080` → VM speaks plain HTTP, TLS handshake fails ❌
- The dead `trycloudflare.com` tunnel URL that was baked earlier = same
  failure class ❌

After changing env vars: **Redeploy without reusing the build** — Vite only
bakes at build time.

### Request path, end to end

```
Browser (HTTPS)                    Vercel                    GCP VM (HTTP :18080)
─────────────                      ──────                    ────────────────────
GET /search?q=ps3  ──same-origin──► rewrite rule ──proxy───►  server binary
                                    (server-side fetch)        ├─ Engine: lexicon→barrel seek→gallop→BM25
GET /autocomplete?q=mine ─────────► rewrite ────────────────►  ├─ DeltaIndex merge
POST /ingest (3 forms) ───────────► rewrite ────────────────►  ├─ snippets.cpp <mark>
                                                                └─ JSON response back up the chain
```

The browser never sees the VM's IP or HTTP — only the Vercel domain.

### Health checks you can run

```bash
# Through Vercel (what users hit)
curl "https://web-two-orcin-42.vercel.app/search?q=ps3"
curl "https://web-two-orcin-42.vercel.app/autocomplete?q=minec"

# Direct to the VM (note: literal 'ps3' in a URL gets reset by some
# campus/AV filters — URL-encode it: p%73%33)
curl "http://35.212.208.51:18080/search?q=p%73%33"
curl "http://35.212.208.51:18080/autocomplete?q=minec"

# On the VM itself
ssh dsa-search.us-west1-b.project-738f4511-9444-4c1d-9ff
systemctl status dsa          # active?
journalctl -u dsa -n 50       # logs
tail -f ~/index/delta_docs.jsonl   # uploaded docs persist here
free -h && df -h              # RAM/disk headroom
```

### Known limitations / honest gaps

- **Ephemeral IP** — if the VM is stopped/started, `35.212.208.51` changes
  and `vercel.json` must be updated + redeployed. Cost of a static IP is
  ~$3/mo (not free-tier); we chose ephemeral + "don't stop the VM".
- **Delta compaction unimplemented** — ingested docs live in RAM +
  `delta_docs.jsonl` forever; fine at demo scale (spec's "merge every 500
  docs/30 s" is a Rafay-lane TODO).
- **Delta docs aren't BM25-ranked or GloVe-expanded** — literal-term match,
  `rank` = tf_sum.
- **Base-doc `tags` return empty** in `/search` (tags aren't in
  `docs_meta.bin` — Contract 2 has no field for them); ingested docs do
  return tags.
- Two test ingest docs (103552, 103553) may still be in the VM's
  `delta_docs.jsonl` — delete the file + `systemctl restart dsa` for a
  clean slate.
