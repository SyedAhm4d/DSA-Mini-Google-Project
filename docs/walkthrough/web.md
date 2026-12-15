# `web/` — the React frontend (Rafay)

The entire user interface is **one component file** (`src/App.jsx`, ~220
lines) plus Vite/Tailwind plumbing. It never touches the index — it only
calls the three Contract-3 API routes and renders JSON.

Stack: **React 18 + Vite + Tailwind CSS v4**. No router (single page), no
state library (React `useState`), no component library — everything is
inline SVG icons + utility classes.

---

## File-by-file

### `index.html` — the shell
Minimal HTML: `<div id="root">` + `<script type="module" src="/src/main.jsx">`.
Title "Arcade Archive — Search", dark theme color. React mounts into `#root`.

### `src/main.jsx` — the entry point
10 lines: `createRoot(...).render(<React.StrictMode><App/></React.StrictMode>)`
plus the `styles.css` import. StrictMode double-invokes effects in dev —
harmless here.

### `src/App.jsx` — the whole app
One `App` component holding all state:

| State | Purpose |
|---|---|
| `query`, `page`, `source` | current search inputs |
| `suggestions`, `showSuggestions` | autocomplete dropdown |
| `data`, `busy`, `error` | last `/search` response + UI flags |
| `uploadOpen`, `uploadMode`, `uploadMessage`, `uploadBusy`, `title`, `body`, `tags` | the "Add a document" modal |

**Key pieces:**

- `const API = (import.meta.env.VITE_API_BASE_URL || '').replace(/\/$/,'')`
  — the API base. **Must stay empty in production**: empty → fetches go to
  same-origin `/search` etc. → `vercel.json` rewrites proxy to the VM.
  (Setting it to `http://35.212.208.51:18080` breaks: HTTPS page → HTTP
  fetch = mixed-content block. This was the live bug we fixed.)

- **Autocomplete effect** (`useEffect` on `query`): 30 ms debounce →
  `GET /autocomplete?q=…` → top 5 suggestions. Uses `AbortController` so
  stale requests are cancelled while typing.

- **`runSearch(page, text, sourceFilter)`**: builds
  `/search?q=…&page=…&src=…`, parses JSON safely (`readJsonSafe` — a non-JSON
  error page doesn't crash the UI), stores `data`, surfaces `error`.

- **`submitUpload(event)`**: three modes —
  - `manual` → `POST /ingest` JSON `{title, body, tags[]}`
  - `text`   → reads the `.txt` file, sends `Content-Type: text/plain`
  - `json`   → wraps the file in `FormData` (multipart)
  On success shows "Added to the index as document N" (`doc_id` from the
  response).

- **`HighlightedSnippet`**: splits the server's snippet on `<mark>` tags
  and re-renders them as real `<mark>` elements — React escapes everything
  else, so the server's raw text can't inject HTML (XSS-safe by contract).

- **Render**: dark "Arcade Archive" theme — header + brand, hero search
  form with suggestion dropdown, example-query chips, results section with
  source filter pills (all/gaming/nust), `expanded` terms shown as "SEARCH
  ALSO CONSIDERED" chips, result cards (doc_id, title, snippet, tags,
  score/views/date/source badge), pagination, empty states, and the upload
  modal with 3 tabs.

### `src/styles.css` — 3 lines, but dense
`@import "tailwindcss"` + `:root` custom properties (colors, fonts) + a
large block of hand-written CSS for the custom components (grain texture,
cards, modal, suggestions). Tailwind utilities handle layout inline in
JSX; this file holds the bespoke styling.

### `package.json` — deps
`react`, `react-dom` (18.3.1), `vite`, `@vitejs/plugin-react`,
`@tailwindcss/vite`, `tailwindcss`. Scripts: `dev`, `build`, `preview`.

### `vite.config.js`
Two plugins (react, tailwind) + a **dev-only proxy**: `/search`,
`/autocomplete`, `/ingest` → `http://localhost:18080`. So `npm run dev`
works against a local server with zero config. **Not in production builds.**

### `vercel.json` — production routing
```json
{ "rewrites": [
  { "source": "/search",       "destination": "http://35.212.208.51:18080/search" },
  { "source": "/autocomplete", "destination": "http://35.212.208.51:18080/autocomplete" },
  { "source": "/ingest",       "destination": "http://35.212.208.51:18080/ingest" }
]}
```
This is the production replacement for the dev proxy: Vercel's servers
fetch the VM on the browser's behalf. Browser → Vercel (HTTPS) → VM (HTTP)
— legal, because the HTTP hop is server-to-server.

### `web/README.md`, `web/AGENTS.md`
Lane docs: requirements checklist, local-dev steps, Vercel deploy notes,
and Rafay's agent briefing.

---

## How a request flows

```
You type "minecraft" in the box
  → 30 ms debounce fires GET /autocomplete?q=minecraft  (dropdown fills)
You hit Search
  → GET /search?q=minecraft&page=1&src=all
  → Vercel rewrite → VM:18080 → C++ engine → JSON
  → React renders cards; <mark> tags become highlights
You click "Add a document" → fill form → POST /ingest → doc_id returned
```

## Verify it yourself

```bash
cd web
npm install
npm run dev        # needs the C++ server on :18080 (or any reachable API)
npm run build      # produces dist/ — what Vercel serves
```

Live: https://web-two-orcin-42.vercel.app — currently deployed and verified
end-to-end (search, autocomplete, ingest all return live data).
