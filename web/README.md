# web/ — React frontend (owner: Rafay)

Not scaffolded yet. When it's time (Phase 3, ~Dec 7), generate the app here:

```bash
npm create vite@latest . -- --template react
npm install
npm install -D tailwindcss @tailwindcss/vite   # Tailwind v4 vite plugin
```

## What it must do (from spec + proposal)

- Search bar with **30 ms debounced** autocomplete dropdown (`GET /autocomplete`)
- Paginated result cards: title, `<mark>`-highlighted snippet, badges for
  score / views / date / tags / source (gaming vs nust), semantic-expansion note
  ("also matched: enemy, fight")
- Upload modal supporting all 3 ingest forms: JSON file, `.txt` file, manual
  title+body form (`POST /ingest`)
- Source filter toggle (`src=` param on `/search`)

API shapes: **Contract 3** in `../docs/CONTRACTS.md`. The UI must not assume any
fields beyond that contract.

Dev server expects the C++ engine at `http://localhost:18080` — set up a Vite
proxy or CORS accordingly.
