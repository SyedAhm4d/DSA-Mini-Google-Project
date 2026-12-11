"""pack_glove.py - Alisha: glove.6B.50d.txt -> glove_50d.bin + glove_50d.vocab.

Format (Contract 2, section 2f):
  12-byte header: magic "DSAG", version u32, payload_count u32 (= number of words)
  dim u32 (= 50)
  then one row of 50 float32 per word, each row scaled to length 1 (L2-normalized)
Vocab file: one word per line, line i = row i of the matrix.
"""
import math
import os
import struct
import sys
from array import array

GLOVE_TXT = "data/raw/glove.6B.50d.txt"
OUT_DIR = "data/index"
OUT_BIN = os.path.join(OUT_DIR, "glove_50d.bin")
OUT_VOCAB = os.path.join(OUT_DIR, "glove_50d.vocab")

DIM = 50
MAGIC = b"DSAG"   # same 4 bytes as kMagicGlove in engine/include/formats.hpp
VERSION = 1


def normalize(values):
    """Scale a vector to length 1, so cosine similarity becomes a plain dot product."""
    length = math.sqrt(sum(x * x for x in values))
    if length == 0:
        return None
    return [x / length for x in values]


def main():
    os.makedirs(OUT_DIR, exist_ok=True)

    words_written = 0
    skipped = 0

    with open(GLOVE_TXT, encoding="utf-8") as src, \
         open(OUT_BIN, "wb") as out, \
         open(OUT_VOCAB, "w", encoding="utf-8", newline="\n") as vocab:

        # Header with word count 0 for now; we fix it at the end (backpatching).
        out.write(MAGIC)
        out.write(struct.pack("<II", VERSION, 0))
        out.write(struct.pack("<I", DIM))

        for line in src:
            parts = line.rstrip("\n").split(" ")
            if len(parts) != DIM + 1:        # broken line: skip it
                skipped += 1
                continue

            word = parts[0]
            row = normalize([float(x) for x in parts[1:]])
            if row is None:                   # all-zero vector: no direction
                skipped += 1
                continue

            numbers = array("f", row)         # "f" = 4-byte float32
            if sys.byteorder != "little":     # the contract says little-endian
                numbers.byteswap()
            numbers.tofile(out)
            vocab.write(word + "\n")
            words_written += 1

        # Backpatch: jump to the payload_count field (byte 8) and write the real count.
        out.seek(8)
        out.write(struct.pack("<I", words_written))

    print("Words packed:", words_written)
    print("Skipped lines:", skipped)
    print("Saved to:", OUT_BIN, "and", OUT_VOCAB)
    print("Matrix size:", round(words_written * DIM * 4 / 1024 / 1024, 1), "MB")


if __name__ == "__main__":
    main()