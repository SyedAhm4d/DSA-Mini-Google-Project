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
30 ms autocomplete, search and source filtering, paginated result cards, semantic
expansion terms, and manual / JSON / plain-text ingestion.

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
- `GET /search?q=...&page=...&src=...`: reads Contract 3 result fields, highlights
  only `<mark>` segments, and displays paging and expansion data.
- `POST /ingest`: JSON for the manual form, `text/plain` for `.txt`, and multipart
  form data for uploaded `.json` files.

The backend server is implemented in Rafay's `engine/src/server_main.cpp`
(`delta_index.*`, `ingest_parser.*`) and runs locally on `localhost:18080`. A
working hosted deployment also requires that API to be running at a public
origin and configured to allow requests from the Vercel site origin. Until then,
the page shell can deploy, but search and ingestion requests cannot reach the
engine.
