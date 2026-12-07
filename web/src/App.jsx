import { useEffect, useRef, useState } from 'react';

const API = (import.meta.env.VITE_API_BASE_URL || '').replace(/\/$/, '');

function formatDate(epoch) {
  if (!epoch) return 'Date unavailable';
  return new Intl.DateTimeFormat(undefined, { year: 'numeric', month: 'short', day: 'numeric' })
    .format(new Date(epoch * 1000));
}

function SearchIcon() {
  return <svg viewBox="0 0 24 24" aria-hidden="true"><circle cx="10.8" cy="10.8" r="6.8"/><path d="m16 16 5 5"/></svg>;
}

function UploadIcon() {
  return <svg viewBox="0 0 24 24" aria-hidden="true"><path d="M12 16V4m0 0L7.5 8.5M12 4l4.5 4.5M4 15v4a1 1 0 0 0 1 1h14a1 1 0 0 0 1-1v-4"/></svg>;
}

async function readJsonSafe(response) {
  const text = await response.text();
  if (!text) return null;
  try {
    return JSON.parse(text);
  } catch {
    return null;
  }
}

function HighlightedSnippet({ text }) {
  const parts = text.split(/(<\/?mark>)/gi);
  let highlighted = false;
  return parts.map((part, index) => {
    if (part.toLowerCase() === '<mark>') {
      highlighted = true;
      return null;
    }
    if (part.toLowerCase() === '</mark>') {
      highlighted = false;
      return null;
    }
    return highlighted ? <mark key={index}>{part}</mark> : <span key={index}>{part}</span>;
  });
}

function App() {
  const [query, setQuery] = useState('');
  const [suggestions, setSuggestions] = useState([]);
  const [showSuggestions, setShowSuggestions] = useState(false);
  const [source, setSource] = useState('all');
  const [page, setPage] = useState(1);
  const [data, setData] = useState(null);
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');
  const [uploadOpen, setUploadOpen] = useState(false);
  const [uploadMode, setUploadMode] = useState('manual');
  const [uploadMessage, setUploadMessage] = useState('');
  const [uploadBusy, setUploadBusy] = useState(false);
  const [title, setTitle] = useState('');
  const [body, setBody] = useState('');
  const [tags, setTags] = useState('');
  const searchInput = useRef(null);

  useEffect(() => {
    const cleanQuery = query.trim();
    if (!cleanQuery) {
      setSuggestions([]);
      return undefined;
    }
    const controller = new AbortController();
    const timer = setTimeout(async () => {
      try {
        const response = await fetch(`${API}/autocomplete?q=${encodeURIComponent(cleanQuery)}`, { signal: controller.signal });
        if (!response.ok) throw new Error('Autocomplete is unavailable.');
        const result = await response.json();
        setSuggestions(Array.isArray(result.suggestions) ? result.suggestions.slice(0, 5) : []);
      } catch (err) {
        if (err.name !== 'AbortError') setSuggestions([]);
      }
    }, 30);
    return () => {
      clearTimeout(timer);
      controller.abort();
    };
  }, [query]);

  async function runSearch(nextPage = 1, text = query, sourceFilter = source) {
    const cleanQuery = text.trim();
    if (!cleanQuery) {
      setError('Enter a search phrase to get started.');
      searchInput.current?.focus();
      return;
    }
    setQuery(cleanQuery);
    setShowSuggestions(false);
    setBusy(true);
    setError('');
    try {
      const params = new URLSearchParams({ q: cleanQuery, page: String(nextPage), src: sourceFilter });
      const response = await fetch(`${API}/search?${params}`);
      const result = await readJsonSafe(response);
      if (!response.ok) throw new Error(result?.error || `Search engine returned HTTP ${response.status}.`);
      if (!result) throw new Error('Search engine returned an empty response.');
      setData(result);
      setPage(result.page || nextPage);
    } catch (err) {
      setError(`${err.message} Check that the search engine is running at localhost:18080.`);
      setData(null);
    } finally {
      setBusy(false);
    }
  }

  async function submitUpload(event) {
    event.preventDefault();
    setUploadBusy(true);
    setUploadMessage('');
    try {
      const form = event.currentTarget;
      let response;
      if (uploadMode === 'manual') {
        response = await fetch(`${API}/ingest`, {
          method: 'POST',
          headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify({ title, body, tags: tags.split(',').map((tag) => tag.trim()).filter(Boolean) }),
        });
      } else {
        const file = form.elements.namedItem('file').files[0];
        if (!file) throw new Error('Choose a file to upload.');
        const isText = uploadMode === 'text';
        const payload = isText ? file : new FormData();
        if (!isText) payload.append('file', file);
        response = await fetch(`${API}/ingest`, {
          method: 'POST',
          headers: isText ? { 'Content-Type': 'text/plain' } : undefined,
          body: payload,
        });
      }
      const result = await readJsonSafe(response);
      if (!response.ok) throw new Error(result?.error || `The document could not be added (HTTP ${response.status}).`);
      if (!result) throw new Error('Search engine returned an empty response.');
      setUploadMessage(`Added to the index as document ${result.doc_id}.`);
      setTitle('');
      setBody('');
      setTags('');
    } catch (err) {
      setUploadMessage(err.message);
    } finally {
      setUploadBusy(false);
    }
  }

  return (
    <main className="min-h-screen bg-[#10120f] text-[#f4f2eb]">
      <div className="grain" aria-hidden="true" />
      <header className="site-header">
        <a className="brand" href="#top" aria-label="Arcade Archive home">
          <span className="brand-mark">A<span>.</span></span>
          <span className="brand-name">ARCADE<span>ARCHIVE</span></span>
        </a>
        <div className="header-meta"><span className="status-dot" /> COMMUNITY KNOWLEDGE INDEX <span className="header-divider">/</span> NUST · 2026</div>
        <button className="ingest-button" onClick={() => { setUploadOpen(true); setUploadMessage(''); }}><UploadIcon /> Add a document</button>
      </header>

      <section id="top" className="hero">
        <div className="eyebrow"><span>01</span><span className="eyebrow-line" /> THE GAMING KNOWLEDGE ARCHIVE</div>
        <h1>Find the answer<br />between <em>the lines.</em></h1>
        <p className="hero-copy">A searchable archive of player knowledge, hard-won fixes, and the little details that make a game click.</p>

        <form className="search-form" onSubmit={(event) => { event.preventDefault(); runSearch(); }}>
          <SearchIcon />
          <input ref={searchInput} value={query} onChange={(event) => setQuery(event.target.value)} onFocus={() => setShowSuggestions(true)} onBlur={() => setTimeout(() => setShowSuggestions(false), 120)} placeholder="Ask the archive anything…" aria-label="Search the archive" autoComplete="off" />
          {query && <button type="button" className="clear-button" onClick={() => { setQuery(''); setData(null); searchInput.current?.focus(); }}>Clear</button>}
          <button className="search-submit" type="submit" disabled={busy}>{busy ? 'Searching…' : 'Search'} <span>↗</span></button>
          {showSuggestions && suggestions.length > 0 && <ul className="suggestions" role="listbox">{suggestions.map((suggestion) => <li key={suggestion}><button type="button" onMouseDown={(event) => event.preventDefault()} onClick={() => runSearch(1, suggestion)}><SearchIcon />{suggestion}<span>↗</span></button></li>)}</ul>}
        </form>
        <div className="search-foot"><span>TRY A SEARCH</span><button onClick={() => { setQuery('dark souls boss'); runSearch(1, 'dark souls boss'); }}>dark souls boss</button><i>·</i><button onClick={() => { setQuery('elden ring build'); runSearch(1, 'elden ring build'); }}>elden ring build</button><i>·</i><button onClick={() => { setQuery('controller settings'); runSearch(1, 'controller settings'); }}>controller settings</button></div>
      </section>

      <section className="results-section" aria-live="polite">
        <div className="results-topline">
          <div className="section-label"><span className="section-index">02</span><span className="eyebrow-line" /> {data ? 'SEARCH RESULTS' : 'EXPLORE THE ARCHIVE'}</div>
          {data && <div className="result-count">{data.total.toLocaleString()} RESULTS <span>·</span> {data.took_ms} MS</div>}
        </div>
        <div className="filters-row">
          <p>{data ? <>Showing results for <strong>“{query}”</strong></> : 'Knowledge from across the gaming community, all in one place.'}</p>
          <div className="source-filter" role="group" aria-label="Filter results by source">{['all', 'gaming', 'nust'].map((item) => <button key={item} className={source === item ? 'active' : ''} onClick={() => { setSource(item); if (data) runSearch(1, query, item); }}>{item === 'all' ? 'All sources' : item === 'gaming' ? 'Gaming' : 'NUST'}</button>)}</div>
        </div>

        {error && <div className="notice error-notice"><span>!</span>{error}</div>}
        {data?.expanded?.length > 0 && <div className="expanded-note"><span className="spark">✳</span><span>SEARCH ALSO CONSIDERED</span>{[...new Set(data.expanded.flat())].map((term) => <span className="term-chip" key={term}>{term}</span>)}</div>}
        {busy && <div className="loading-state"><span className="spinner" />Searching the archive</div>}
        {!busy && data?.results?.length > 0 && <div className="results-list">{data.results.map((result) => <article className="result-card" key={result.doc_id}>
          <div className="result-number">{String(result.doc_id).padStart(6, '0')}</div>
          <div className="result-content">
            <h2>{result.title}</h2>
            <p className="snippet"><HighlightedSnippet text={result.snippet || ''} /></p>
            <div className="tag-list">{(result.tags || []).map((tag) => <span className="tag" key={tag}>{tag}</span>)}</div>
          </div>
          <div className="result-meta"><span className={`source-badge ${result.source === 'nust' ? 'nust' : ''}`}>{result.source === 'nust' ? 'NUST' : 'GAMING'}</span><span className="meta-item"><b>{result.score}</b> SCORE</span><span className="meta-item"><b>{result.views.toLocaleString()}</b> VIEWS</span><span className="meta-date">{formatDate(result.timestamp)}</span></div>
        </article>)}</div>}
        {!busy && data && data.results?.length === 0 && <div className="empty-state"><span>⌕</span><h2>No matches in this corner.</h2><p>Try different words or broaden the source filter.</p></div>}
        {!data && !busy && !error && <div className="empty-state initial-state"><span className="crosshair">✳</span><h2>The archive is ready when you are.</h2><p>Search a game, a boss, a build, or a problem you can’t quite solve.</p></div>}
        {data && data.pages > 1 && <nav className="pagination" aria-label="Search result pages"><button disabled={page <= 1 || busy} onClick={() => runSearch(page - 1)}>← Previous</button><span>PAGE <b>{page}</b> OF {data.pages}</span><button disabled={page >= data.pages || busy} onClick={() => runSearch(page + 1)}>Next →</button></nav>}
      </section>

      <footer className="site-footer"><a className="brand footer-brand" href="#top"><span className="brand-mark">A<span>.</span></span><span className="brand-name">ARCADE<span>ARCHIVE</span></span></a><span>BUILT FOR THE PEOPLE WHO PLAY.</span><span>DSA SEARCH ENGINE <i>·</i> NUST 2026</span></footer>

      {uploadOpen && <div className="modal-backdrop" role="presentation" onMouseDown={(event) => { if (event.target === event.currentTarget) setUploadOpen(false); }}><section className="upload-modal" role="dialog" aria-modal="true" aria-labelledby="upload-title">
        <div className="modal-header"><div><div className="eyebrow"><span>03</span><span className="eyebrow-line" /> CONTRIBUTE</div><h2 id="upload-title">Add to the archive.</h2></div><button className="modal-close" onClick={() => setUploadOpen(false)} aria-label="Close upload dialog">×</button></div>
        <p className="modal-copy">Share a guide, a solution, or a useful detail with the community.</p>
        <div className="upload-tabs" role="tablist" aria-label="Document input type">{[['manual', 'Write it'], ['json', 'JSON file'], ['text', '. TXT file']].map(([mode, label]) => <button role="tab" aria-selected={uploadMode === mode} key={mode} className={uploadMode === mode ? 'active' : ''} onClick={() => { setUploadMode(mode); setUploadMessage(''); }}>{label}</button>)}</div>
        <form onSubmit={submitUpload}>
          {uploadMode === 'manual' ? <><label className="field-label">TITLE<input required maxLength="300" value={title} onChange={(event) => setTitle(event.target.value)} placeholder="Give your document a clear title" /></label><label className="field-label">BODY<textarea required rows="5" value={body} onChange={(event) => setBody(event.target.value)} placeholder="What should other players know?" /></label><label className="field-label">TAGS <span className="optional">OPTIONAL · COMMA SEPARATED</span><input value={tags} onChange={(event) => setTags(event.target.value)} placeholder="elden-ring, build" /></label></> : <label className="file-drop"><UploadIcon /><span>{uploadMode === 'json' ? 'Choose a JSON document' : 'Choose a plain text document'}</span><small>{uploadMode === 'json' ? 'A single object following the corpus document schema' : 'The first line becomes the document title'}</small><input required type="file" name="file" accept={uploadMode === 'json' ? '.json,application/json' : '.txt,text/plain'} /></label>}
          {uploadMessage && <div className={`notice ${uploadMessage.startsWith('Added') ? 'success-notice' : 'error-notice'}`} role="status">{uploadMessage}</div>}
          <div className="modal-actions"><button type="button" className="cancel-button" onClick={() => setUploadOpen(false)}>Cancel</button><button type="submit" className="search-submit" disabled={uploadBusy}>{uploadBusy ? 'Adding…' : 'Add document'} <span>↗</span></button></div>
        </form>
      </section></div>}
    </main>
  );
}

export default App;
