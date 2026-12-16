import { useEffect, useMemo, useRef, useState } from 'react';
import DatasetInfo from './DatasetInfo.jsx';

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

// Splits text into words the same way the engine's tokenizer does (a-z, 0-9),
// so only whole words are marked: "ring" never lights up inside "string".
function HighlightedText({ text, terms }) {
  return text.split(/([a-z0-9]+)/i).map((part, index) => {
    const word = part.toLowerCase();
    if (terms.exact.has(word)) return <mark key={index}>{part}</mark>;
    if (terms.related.has(word)) return <mark key={index} className="related">{part}</mark>;
    return part;
  });
}

function ResultDetails({ result, terms, onBack, backButtonRef }) {
  const [article, setArticle] = useState(null);
  const [loadError, setLoadError] = useState('');

  // Search results carry only a snippet, so fetch the full text on open.
  // The abort stops a slow old response from replacing a newer article.
  useEffect(() => {
    const controller = new AbortController();
    async function loadArticle() {
      setArticle(null);
      setLoadError('');
      try {
        const response = await fetch(`${API}/doc?id=${result.doc_id}`, { signal: controller.signal });
        const body = await readJsonSafe(response);
        if (!response.ok || !body) throw new Error(body?.error || `HTTP ${response.status}`);
        setArticle(body);
      } catch (err) {
        if (err.name !== 'AbortError') setLoadError(err.message);
      }
    }
    loadArticle();
    return () => controller.abort();
  }, [result.doc_id]);

  const answers = article?.answers || [];

  return (
    <aside className="detail-panel" aria-label="Selected search result">
      <div className="detail-toolbar">
        <button ref={backButtonRef} className="back-button" type="button" onClick={onBack}>
          <span aria-hidden="true">←</span> Back to results
        </button>
        <span className="detail-id">DOC {String(result.doc_id).padStart(6, '0')}</span>
      </div>
      <div className="detail-content">
        <div className="detail-eyebrow">GAMING Q&amp;A · SEARCH RESULT</div>
        <h2><HighlightedText text={result.title} terms={terms} /></h2>
        <div className="detail-metadata" aria-label="Article metadata">
          <span><b>{result.score}</b> score</span>
          <span><b>{Number(result.views || 0).toLocaleString()}</b> views</span>
          <span>{formatDate(result.timestamp)}</span>
        </div>
        {result.tags?.length > 0 && <div className="tag-list detail-tags" aria-label="Tags">
          {result.tags.map((tag) => <span className="tag" key={tag}>{tag}</span>)}
        </div>}
        {terms.exact.size > 0 && <p className="highlight-key"><mark>your words</mark>{terms.related.size > 0 && <mark className="related">related words</mark>}</p>}
        {!article && !loadError && <p className="article-text muted-copy" role="status">Loading full article…</p>}
        {loadError && <section className="article-text">
          <h3>Preview only</h3>
          <p className="article-snippet"><HighlightedSnippet text={result.snippet || ''} /></p>
          <p className="detail-limitation" role="alert">The full article could not be loaded ({loadError}).</p>
        </section>}
        {article && <section className="article-text">
          <h3>{article.ingested ? 'Document' : 'Question'}</h3>
          <p className="article-snippet"><HighlightedText text={article.question} terms={terms} /></p>
        </section>}
        {answers.map((answer, index) => <section className="article-text" key={index}>
          <h3>{answers.length === 1 ? 'Answer' : `Answer ${index + 1} of ${answers.length}`}</h3>
          <p className="article-snippet"><HighlightedText text={answer} terms={terms} /></p>
        </section>)}
        {article && !article.ingested && answers.length === 0 && <p className="article-text muted-copy">This question has no answers in the archive.</p>}
      </div>
    </aside>
  );
}

function App() {
  const [query, setQuery] = useState('');
  const [suggestions, setSuggestions] = useState([]);
  const [showSuggestions, setShowSuggestions] = useState(false);
  const [page, setPage] = useState(1);
  const [data, setData] = useState(null);
  const [searchContext, setSearchContext] = useState(null);
  const [selectedResult, setSelectedResult] = useState(null);
  const [semantic, setSemantic] = useState(true);
  const [view, setView] = useState('search');
  const [popular, setPopular] = useState([]);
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
  const detailBackButton = useRef(null);
  const resultButton = useRef(null);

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

  useEffect(() => {
    if (selectedResult) detailBackButton.current?.focus();
  }, [selectedResult]);

  // Home page filler. If it fails, the plain "start searching" message stays.
  useEffect(() => {
    fetch(`${API}/popular`)
      .then((response) => (response.ok ? response.json() : null))
      .then((body) => setPopular(body?.results || []))
      .catch(() => {});
  }, []);

  // Words to highlight in an opened article: what the user typed, plus the
  // related words that semantic search added for this query.
  const highlightTerms = useMemo(() => {
    const exact = new Set(searchContext?.query.toLowerCase().match(/[a-z0-9]+/g) || []);
    const related = new Set((data?.expanded || []).map(([, word]) => word));
    return { exact, related };
  }, [searchContext, data]);

  async function runSearch(nextPage = 1, text = query, useSemantic = semantic) {
    const cleanQuery = text.trim();
    if (!cleanQuery) {
      setError('Enter a search phrase to get started.');
      searchInput.current?.focus();
      return;
    }
    setQuery(cleanQuery);
    setShowSuggestions(false);
    setSelectedResult(null);
    setBusy(true);
    setError('');
    try {
      const params = new URLSearchParams({ q: cleanQuery, page: String(nextPage), src: 'gaming', semantic: useSemantic ? '1' : '0' });
      const response = await fetch(`${API}/search?${params}`);
      const result = await readJsonSafe(response);
      if (!response.ok) throw new Error(result?.error || `Search engine returned HTTP ${response.status}.`);
      if (!result) throw new Error('Search engine returned an empty response.');
      const resultPage = result.page || nextPage;
      setData(result);
      setPage(resultPage);
      setSearchContext({ query: cleanQuery, page: resultPage, source: 'gaming' });
    } catch (err) {
      setError(`${err.message} Check that the search engine is running at localhost:18080.`);
      setData(null);
      setSearchContext(null);
    } finally {
      setBusy(false);
    }
  }

  // The new value is passed on directly: `semantic` itself only changes on the
  // next render, so runSearch would still see the old one.
  function toggleSemantic() {
    const next = !semantic;
    setSemantic(next);
    if (searchContext) runSearch(1, searchContext.query, next);
  }

  function closeDetails() {
    const trigger = resultButton.current;
    setSelectedResult(null);
    requestAnimationFrame(() => trigger?.focus());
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

  const showPopular = !data && !error && popular.length > 0;
  const results = data?.results || (showPopular ? popular : []);
  const hasDetail = Boolean(selectedResult);

  return (
    <main className="app-shell">
      <header className="site-header">
        <a className="brand" href="#top" onClick={() => setView('search')} aria-label="Arcade Archive home">
          <span className="brand-mark" aria-hidden="true">◆</span>
          <span className="brand-name">Arcade Archive</span>
        </a>
        <nav className="site-nav" aria-label="Main">
          {[['search', 'Search'], ['dataset', 'Dataset']].map(([id, label]) => <button key={id} type="button" aria-current={view === id ? 'page' : undefined} onClick={() => setView(id)}>{label}</button>)}
        </nav>
        <button className="ingest-button" type="button" onClick={() => { setUploadOpen(true); setUploadMessage(''); }}><UploadIcon /> Add a document</button>
      </header>

      {view === 'dataset' && <DatasetInfo />}
      {view === 'search' && <>
      <section id="top" className="hero">
        <p className="eyebrow">GAMING Q&amp;A ARCHIVE</p>
        <h1>Find what you need<br /><span>to keep playing.</span></h1>
        <p className="hero-copy">Search practical answers, player-tested fixes, and hard-won knowledge from the gaming community.</p>

        <form className="search-form" role="search" onSubmit={(event) => { event.preventDefault(); runSearch(); }}>
          <SearchIcon />
          <input ref={searchInput} value={query} onChange={(event) => setQuery(event.target.value)} onFocus={() => setShowSuggestions(true)} onBlur={() => setTimeout(() => setShowSuggestions(false), 120)} placeholder="Search games, questions, or fixes…" aria-label="Search Gaming Q&A" autoComplete="off" />
          {query && <button type="button" className="clear-button" onClick={() => { setQuery(''); setData(null); setSearchContext(null); setSelectedResult(null); searchInput.current?.focus(); }}>Clear</button>}
          <button className="search-submit" type="submit" disabled={busy}>{busy ? 'Searching…' : 'Search'} <span aria-hidden="true">↗</span></button>
          {showSuggestions && suggestions.length > 0 && <ul className="suggestions" aria-label="Search suggestions">{suggestions.map((suggestion) => <li key={suggestion}><button type="button" onMouseDown={(event) => event.preventDefault()} onClick={() => runSearch(1, suggestion)}><SearchIcon />{suggestion}<span aria-hidden="true">↗</span></button></li>)}</ul>}
        </form>
        <div className="semantic-row">
          <button type="button" role="switch" aria-checked={semantic} aria-describedby="semantic-hint" className="semantic-switch" disabled={busy} onClick={toggleSemantic}>
            <span className="switch-track" aria-hidden="true"><span className="switch-thumb" /></span>
            Semantic search
          </button>
          <span id="semantic-hint" className="semantic-hint">{semantic ? 'Also finds words with similar meanings' : 'Only results with every word you type'}</span>
        </div>
        <div className="search-foot"><span>TRY</span><button type="button" onClick={() => { setQuery('dark souls boss'); runSearch(1, 'dark souls boss'); }}>dark souls boss</button><span className="separator">·</span><button type="button" onClick={() => { setQuery('elden ring build'); runSearch(1, 'elden ring build'); }}>elden ring build</button><span className="separator">·</span><button type="button" onClick={() => { setQuery('controller settings'); runSearch(1, 'controller settings'); }}>controller settings</button></div>
      </section>

      <section className="results-section" aria-live="polite">
        <div className="results-topline">
          <div>
            <p className="section-label">{data ? 'SEARCH RESULTS' : showPopular ? 'POPULAR ARTICLES' : 'EXPLORE'}</p>
            {searchContext && <p className="context-line">Results for <strong>“{searchContext.query}”</strong></p>}
            {showPopular && <p className="context-line">The most viewed questions in the archive</p>}
          </div>
          {data && <div className="result-count">{Number(data.total || 0).toLocaleString()} results <span>·</span> {data.took_ms} ms</div>}
        </div>

        {error && <div className="notice error-notice" role="alert">{error}</div>}
        {data?.expanded?.length > 0 && <div className="expanded-note"><span className="spark" aria-hidden="true">✳</span><span>ALSO MATCHED</span>{[...new Set(data.expanded.flat())].map((term) => <span className="term-chip" key={term}>{term}</span>)}</div>}
        {busy && <div className="loading-state" role="status"><span className="spinner" />Searching the Gaming archive…</div>}
        {!busy && results.length > 0 && <div className={`result-workspace ${hasDetail ? 'has-detail' : ''}`}>
          <div className={`results-list ${hasDetail ? 'results-list-context' : ''}`} aria-label="Search results">
            {results.map((result) => <article className="result-card" key={result.doc_id}>
              <button
                ref={selectedResult?.doc_id === result.doc_id ? resultButton : null}
                className="result-select"
                type="button"
                aria-pressed={selectedResult?.doc_id === result.doc_id}
                aria-label={`Open result: ${result.title}`}
                onClick={(event) => { resultButton.current = event.currentTarget; setSelectedResult(result); }}
              >
                <span className="result-id">{String(result.doc_id).padStart(6, '0')}</span>
                <span className="result-copy">
                  <span className="result-title">{result.title}</span>
                  <span className="snippet"><HighlightedSnippet text={result.snippet || ''} /></span>
                  {result.tags?.length > 0 && <span className="tag-list">{result.tags.map((tag) => <span className="tag" key={tag}>{tag}</span>)}</span>}
                </span>
                <span className="result-meta"><span>{result.score} score</span><span>{Number(result.views || 0).toLocaleString()} views</span><span>{formatDate(result.timestamp)}</span></span>
                <span className="result-arrow" aria-hidden="true">↗</span>
              </button>
            </article>)}
          </div>
          {selectedResult && <ResultDetails key={selectedResult.doc_id} result={selectedResult} terms={highlightTerms} onBack={closeDetails} backButtonRef={detailBackButton} />}
        </div>}
        {!busy && data && results.length === 0 && <div className="empty-state"><span aria-hidden="true">⌕</span><h2>No matches found.</h2><p>Try a different phrase or search for a game, character, or fix.</p></div>}
        {!data && !busy && !error && !showPopular && <div className="empty-state initial-state"><span className="crosshair" aria-hidden="true">⌕</span><h2>Your next answer is out there.</h2><p>Search a game, a boss, a build, or a problem you can’t quite solve.</p></div>}
        {data && data.pages > 1 && <nav className="pagination" aria-label="Search result pages"><button type="button" disabled={page <= 1 || busy} onClick={() => runSearch(page - 1, searchContext?.query || query)}>← Previous</button><span>PAGE <b>{page}</b> OF {data.pages}</span><button type="button" disabled={page >= data.pages || busy} onClick={() => runSearch(page + 1, searchContext?.query || query)}>Next →</button></nav>}
      </section>
      </>}

      <footer className="site-footer"><a className="brand footer-brand" href="#top" onClick={() => setView('search')}><span className="brand-mark" aria-hidden="true">◆</span><span className="brand-name">Arcade Archive</span></a><span>GAMING Q&amp;A SEARCH</span><span>DSA SEARCH ENGINE <i>·</i> BUILT FOR PLAYERS</span></footer>

      {uploadOpen && <div className="modal-backdrop" role="presentation" onMouseDown={(event) => { if (event.target === event.currentTarget) setUploadOpen(false); }}><section className="upload-modal" role="dialog" aria-modal="true" aria-labelledby="upload-title">
        <div className="modal-header"><div><p className="eyebrow">CONTRIBUTE</p><h2 id="upload-title">Add to the archive.</h2></div><button className="modal-close" type="button" onClick={() => setUploadOpen(false)} aria-label="Close upload dialog">×</button></div>
        <p className="modal-copy">Share a guide, a solution, or a useful detail with the community.</p>
        <div className="upload-tabs" role="tablist" aria-label="Document input type">{[['manual', 'Write it'], ['json', 'JSON file'], ['text', '.TXT file']].map(([mode, label]) => <button type="button" role="tab" aria-selected={uploadMode === mode} key={mode} className={uploadMode === mode ? 'active' : ''} onClick={() => { setUploadMode(mode); setUploadMessage(''); }}>{label}</button>)}</div>
        <form onSubmit={submitUpload}>
          {uploadMode === 'manual' ? <><label className="field-label">TITLE<input required maxLength="300" value={title} onChange={(event) => setTitle(event.target.value)} placeholder="Give your document a clear title" /></label><label className="field-label">BODY<textarea required rows="5" value={body} onChange={(event) => setBody(event.target.value)} placeholder="What should other players know?" /></label><label className="field-label">TAGS <span className="optional">OPTIONAL · COMMA SEPARATED</span><input value={tags} onChange={(event) => setTags(event.target.value)} placeholder="elden-ring, build" /></label></> : <label className="file-drop"><UploadIcon /><span>{uploadMode === 'json' ? 'Choose a JSON document' : 'Choose a plain text document'}</span><small>{uploadMode === 'json' ? 'A single object following the corpus document schema' : 'The first line becomes the document title'}</small><input required type="file" name="file" accept={uploadMode === 'json' ? '.json,application/json' : '.txt,text/plain'} /></label>}
          {uploadMessage && <div className={`notice ${uploadMessage.startsWith('Added') ? 'success-notice' : 'error-notice'}`} role="status">{uploadMessage}</div>}
          <div className="modal-actions"><button type="button" className="cancel-button" onClick={() => setUploadOpen(false)}>Cancel</button><button type="submit" className="search-submit" disabled={uploadBusy}>{uploadBusy ? 'Adding…' : 'Add document'} <span aria-hidden="true">↗</span></button></div>
        </form>
      </section></div>}
    </main>
  );
}

export default App;
