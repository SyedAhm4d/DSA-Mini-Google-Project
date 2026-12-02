"""build_corpus.py - Alisha's ETL: Posts.xml -> corpus.jsonl (Contract 1)."""
import html
import json
import os
import re
import statistics
import xml.etree.ElementTree as ET
from datetime import datetime, timezone

POSTS_XML = "data/raw/gaming.stackexchange.com/Posts.xml"
OUTPUT = "data/processed/corpus.jsonl"

TAG_RE = re.compile(r"<[^>]+>")      # pattern for an HTML tag
SPACES_RE = re.compile(r"\s+")       # pattern for one or more spaces/new lines
TAG_NAME_RE = re.compile(r"[^<>|]+") # pattern for a tag name between < > or | |


def clean_text(raw):
    """Turn a post's HTML body into plain text."""
    if not raw:
        return ""
    text = TAG_RE.sub(" ", raw)       # 1. remove HTML tags like <p>, <code>
    text = html.unescape(text)        # 2. turn codes like &amp; into real characters
    text = SPACES_RE.sub(" ", text)   # 3. squash extra spaces and new lines
    return text.strip()               # 4. remove spaces at the start and end


def parse_tags(raw):
    """'<ps3><skyrim>' (or '|ps3|skyrim|') -> ['ps3', 'skyrim']"""
    if not raw:
        return []
    return [tag.lower() for tag in TAG_NAME_RE.findall(raw)]


def to_epoch(date_text):
    """'2010-07-23T06:10:19.657' -> seconds since 1 Jan 1970 (UTC)."""
    moment = datetime.fromisoformat(date_text).replace(tzinfo=timezone.utc)
    return int(moment.timestamp())


def main():
    questions = {}   # question Id -> that question's info
    answers = {}     # question Id -> list of (answer Id, cleaned answer text)

    # ---------- Step 1: read Posts.xml and sort rows into questions/answers ----------
    for event, row in ET.iterparse(POSTS_XML):
        if row.tag != "row":
            continue

        post_type = row.get("PostTypeId")

        if post_type == "1":                       # it's a question
            qid = int(row.get("Id"))
            questions[qid] = {
                "title": row.get("Title", ""),
                "body": clean_text(row.get("Body")),
                "date": row.get("CreationDate"),
                "score": row.get("Score", "0"),
                "views": row.get("ViewCount", "0"),
                "tags": row.get("Tags", ""),
            }

        elif post_type == "2":                     # it's an answer
            parent = row.get("ParentId")
            text = clean_text(row.get("Body"))
            if parent and text:
                aid = int(row.get("Id"))
                answers.setdefault(int(parent), []).append((aid, text))

        row.clear()

    print("Questions read:", len(questions))
    print("Questions with answers:", len(answers))

    # ---------- Step 2: merge and write one JSON line per question ----------
    os.makedirs("data/processed", exist_ok=True)

    written = 0
    skipped = 0
    word_counts = []   # length of every document, to compute the median
    with open(OUTPUT, "w", encoding="utf-8") as out:
        for qid, q in questions.items():
            answer_texts = [text for aid, text in sorted(answers.get(qid, []))]
            body = "\n\n".join([q["body"]] + answer_texts).strip()

            if not body:                # contract: body must not be empty
                skipped += 1
                continue

            record = {
                "source": "gaming",
                "title": q["title"].strip(),
                "body": body,
                "timestamp": to_epoch(q["date"]),
                "score": int(q["score"]),
                "views": int(q["views"]),
                "tags": parse_tags(q["tags"]),
            }
            out.write(json.dumps(record, ensure_ascii=False) + "\n")
            written += 1
            word_counts.append(len(body.split()))

    print("Documents written:", written)
    print("Skipped (empty body):", skipped)
    print("Saved to:", OUTPUT)
    median = statistics.median(word_counts)
    print("Median words per document:", median)
    print("Mean words per document:", round(statistics.mean(word_counts), 1))
    if median >= 100:
        print("Median requirement (>= 100): PASSED")
    else:
        print("Median requirement (>= 100): FAILED")


if __name__ == "__main__":
    main()