# web/ — React frontend (owner: Rafay)

React 18 + Vite + Tailwind v4 UI for the search engine. Requests follow Contract 3
in `../docs/CONTRACTS.md`; the browser does not read index files or talk to the
ETL pipeline.

## Local development

Prerequisites: Node.js and npm, plus the C++ API running at `localhost:18080`.

```bash
npm install
npm run dev
```

Vite proxies `/search`, `/autocomplete`, and `/ingest` to the local API. Open the
URL printed by Vite (normally `http://localhost:5173`). The UI currently includes
30 ms autocomplete, Gaming-only search, paginated result cards, a selected-result
preview panel, semantic expansion terms, and manual / JSON / plain-text ingestion.

## Static deployment

Build with `npm run build`; Vite writes the static site to `dist/`. Set
`VITE_API_BASE_URL` to the deployed C++ API's origin when building, for example
`https://search-api.example.edu`. The static host must be able to reach that API,
and the API must allow browser requests from the deployed site origin. The Vite
proxy applies only to local development; it is not included in production builds.

For Vercel, import this repository, set the project root to `web`, the build
command to `npm run build`, and the output directory to `dist`. Add
`VITE_API_BASE_URL` in the Vercel project environment settings for each deploy
environment. The public API origin is still required; do not put secrets in
`VITE_*` variables because they are included in browser code.

## API behavior

- `GET /autocomplete?q=...`: renders up to five suggestions after a 30 ms debounce.
- `GET /search?q=...&page=...&src=gaming`: the UI always requests the Gaming source,
  reads Contract 3 result fields, highlights only `<mark>` segments, and displays
  paging and expansion data.
- Selecting a result opens its detail panel while retaining the current result
  context. Contract 3 currently returns only a 240-character snippet, so the panel
  cannot show the full article. The indexed body may merge question and answer text
  without preserving their boundaries; the UI does not guess an answer split. Full
  article detail requires a team-approved Contract 3 API change.
- `POST /ingest`: JSON for the manual form, `text/plain` for `.txt`, and multipart
  form data for uploaded `.json` files.

The backend server is implemented in Rafay's `engine/src/server_main.cpp`
(`delta_index.*`, `ingest_parser.*`) and runs locally on `localhost:18080`.
The frontend shell is deployed on Vercel at https://web-two-orcin-42.vercel.app;
a working hosted deployment also requires the C++ API to be running on Google
Cloud (HTTPS) with `VITE_API_BASE_URL` set in Vercel and `web/` redeployed.
