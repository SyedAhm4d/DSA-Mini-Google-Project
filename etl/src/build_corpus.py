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
    for event, row in ET.iterparse(POSTS_XML):
        if row.tag == "row" and row.get("PostTypeId") == "1":
            raw_body = row.get("Body")
            print("----- BEFORE -----")
            print(raw_body)
            print()
            print("----- AFTER -----")
            print(clean_text(raw_body))
            break


if __name__ == "__main__":
    main()