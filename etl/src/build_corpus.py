"""build_corpus.py - Alisha's ETL: Posts.xml -> corpus.jsonl (Contract 1)."""
import html
import re
import xml.etree.ElementTree as ET

POSTS_XML = "data/raw/gaming.stackexchange.com/Posts.xml"

TAG_RE = re.compile(r"<[^>]+>")   # pattern for an HTML tag
SPACES_RE = re.compile(r"\s+")    # pattern for one or more spaces/new lines


def clean_text(raw):
    """Turn a post's HTML body into plain text."""
    if not raw:
        return ""
    text = TAG_RE.sub(" ", raw)       # 1. remove HTML tags like <p>, <code>
    text = html.unescape(text)        # 2. turn codes like &amp; into real characters
    text = SPACES_RE.sub(" ", text)   # 3. squash extra spaces and new lines
    return text.strip()               # 4. remove spaces at the start and end


def main():
    questions = {}   # question Id -> that question's info
    answers = {}     # question Id -> list of (answer Id, cleaned answer text)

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

    print("Questions stored:", len(questions))
    print("Questions that got answers:", len(answers))

    # --- Test: show one question merged with its answers ---
    for qid in questions:
        if qid in answers:
            break

    q = questions[qid]
    answer_texts = [text for aid, text in sorted(answers[qid])]
    merged = " ".join([q["body"]] + answer_texts)

    print()
    print("Title:", q["title"])
    print("Question alone:", len(q["body"].split()), "words")
    print("Number of answers:", len(answer_texts))
    print("Question + answers:", len(merged.split()), "words")

if __name__ == "__main__":
    main()