#!/usr/bin/env python3
"""make_fixture.py — extract a small REAL corpus from Posts.xml for indexer testing.

Produces a mini corpus.jsonl (Contract 1 schema) from the first N questions that
have at least one answer, merged with all their answers — same shape as the full
ETL will emit, just ~1000x smaller. Streams Posts.xml, RAM stays tiny.

Usage:
    python engine/tools/make_fixture.py \
        --in data/raw/gaming.stackexchange.com/Posts.xml \
        --out data/processed/corpus_fixture.jsonl \
        --n 300
"""
import argparse
import html
import json
import re
import sys
import xml.etree.ElementTree as ET
from datetime import datetime, timezone

TAG_RE = re.compile(r"<[^>]+>")
SE_TAG_RE = re.compile(r"<([^>]+)>")


def strip_html(s: str) -> str:
    if not s:
        return ""
    s = html.unescape(s)          # &lt;p&gt; -> <p>, &amp; -> &
    s = TAG_RE.sub(" ", s)        # drop real tags
    return " ".join(s.split())    # collapse whitespace


def parse_tags(s: str) -> list[str]:
    # SE stores Tags="&lt;ps3&gt;&lt;skyrim&gt;" -> unescaped "<ps3><skyrim>"
    if not s:
        return []
    return [m.group(1).lower() for m in SE_TAG_RE.finditer(html.unescape(s))]


def to_epoch(s: str) -> int:
    # "2010-07-23T06:10:19.657" -> unix seconds
    return int(datetime.fromisoformat(s).replace(tzinfo=timezone.utc).timestamp())


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--in", dest="src", required=True)
    ap.add_argument("--out", dest="dst", required=True)
    ap.add_argument("--n", type=int, default=300, help="question threads to keep")
    args = ap.parse_args()

    wanted: dict[int, dict] = {}   # qid -> question record (ordered = doc order)
    answers: dict[int, list] = {}  # qid -> [answer bodies]

    # Pass 1: pick the first N questions that have answers.
    for _ev, el in ET.iterparse(args.src, events=("end",)):
        if el.tag != "row":
            continue
        if el.get("PostTypeId") == "1" and int(el.get("AnswerCount", "0")) > 0:
            qid = int(el.get("Id"))
            wanted[qid] = el.attrib
            if len(wanted) >= args.n:
                break
        el.clear()

    if not wanted:
        print("no questions found", file=sys.stderr)
        return 1

    # Pass 2: collect answers for those questions (must scan further).
    for _ev, el in ET.iterparse(args.src, events=("end",)):
        if el.tag != "row":
            continue
        if el.get("PostTypeId") == "2":
            pid = el.get("ParentId")
            if pid and int(pid) in wanted:
                body = strip_html(el.get("Body", ""))
                if body:
                    answers.setdefault(int(pid), []).append((int(el.get("Id")), body))
        el.clear()

    n_written = 0
    with open(args.dst, "w", encoding="utf-8") as f:
        for qid, a in wanted.items():
            q_body = strip_html(a.get("Body", ""))
            ans = sorted(answers.get(qid, []))           # by answer Id
            body = "\n\n".join([q_body] + [b for _i, b in ans if b])
            if not body:
                continue
            rec = {
                # doc_id intentionally absent — indexer assigns sequentially
                "source": "gaming",
                "title": html.unescape(a.get("Title", "")).strip(),
                "body": body,
                "timestamp": to_epoch(a["CreationDate"]),
                "score": int(a.get("Score", "0")),
                "views": int(a.get("ViewCount", "0")),
                "tags": parse_tags(a.get("Tags", "")),
            }
            f.write(json.dumps(rec, ensure_ascii=False) + "\n")
            n_written += 1

    print(f"wrote {n_written} docs -> {args.dst}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
