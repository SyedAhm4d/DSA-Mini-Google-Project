// Facts about the indexed corpus. The numbers were counted from corpus.jsonl and
// the index built from it; update them if the dataset is rebuilt.
const STATS = [
  ['103,552', 'articles (one per question)'],
  ['167,525', 'answers merged into them'],
  ['184', 'median words per article'],
  ['190,142', 'different words in the index'],
  ['6,621', 'different tags'],
  ['2009 – 2026', 'years the questions cover'],
];

const FIELDS = [
  ['title', 'Text', 'The question title'],
  ['body', 'Text', 'The question followed by all of its answers, with HTML removed'],
  ['score', 'Number', 'Upvotes minus downvotes, from −67 to 494. Used in ranking'],
  ['views', 'Number', 'How often the question was viewed, up to 2.4 million. Used in ranking'],
  ['timestamp', 'Date', 'When the question was asked. Newer questions rank slightly higher'],
  ['tags', 'List', 'Games and topics. Part of the dataset, but not searchable here'],
  ['source', 'Text', 'Where the article came from. Always “gaming” in this dataset'],
];

const TOP_TAGS = [
  ['minecraft-java-edition', 13617],
  ['minecraft-commands', 5247],
  ['the-elder-scrolls-v-skyrim', 4413],
  ['steam', 2832],
  ['diablo-iii', 2654],
  ['minecraft-bedrock-edition', 2474],
];

export default function DatasetInfo() {
  return (
    <section className="dataset" aria-labelledby="dataset-title">
      <h1 id="dataset-title">About the dataset</h1>
      <p className="dataset-intro">Arcade Archive searches questions and answers from <a href="https://gaming.stackexchange.com" target="_blank" rel="noreferrer">Arqade</a>, the Stack Exchange community for video games. The data comes from the public Stack Exchange data dump.</p>

      <dl className="dataset-stats">
        {STATS.map(([value, label]) => <div key={label}><dt>{label}</dt><dd>{value}</dd></div>)}
      </dl>

      <h2>Features of each article</h2>
      <div className="dataset-table">
        <table>
          <thead><tr><th scope="col">Feature</th><th scope="col">Type</th><th scope="col">What it holds</th></tr></thead>
          <tbody>{FIELDS.map(([name, type, text]) => <tr key={name}><th scope="row">{name}</th><td>{type}</td><td>{text}</td></tr>)}</tbody>
        </table>
      </div>

      <h2>Most common tags</h2>
      <ul className="dataset-tags">
        {TOP_TAGS.map(([tag, count]) => <li key={tag}><span>{tag}</span><span>{count.toLocaleString()}</span></li>)}
      </ul>

      <h2>How it was prepared</h2>
      <p>Each question was joined with all of its answers, because many questions are too short to search well on their own. HTML tags were removed and special characters restored. Questions without answers were kept: there are 7,039 of them.</p>
      <p>Documents added through this site are searchable too, but are not counted in these numbers.</p>

      <h2>Licence</h2>
      <p>The content was written by the Stack Exchange community and is shared under <a href="https://creativecommons.org/licenses/by-sa/4.0/" target="_blank" rel="noreferrer">CC BY-SA</a>.</p>
    </section>
  );
}
