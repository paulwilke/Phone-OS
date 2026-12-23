#!/usr/bin/env python3
"""Generates the hyphenation tables in src/apps/reader/hyphenation/ from the patterns in assets/hyphenation/.

    scripts/make_hyphenation.py --all                  # write every table
    scripts/make_hyphenation.py --check                # fail if a generated file is not what --all would write
    scripts/make_hyphenation.py --words de Schifffahrt # the breaks the reference finds, as rows for the tests

Sources: TeX hyphenation patterns (Liang's method) under the MIT licence, taken unchanged from the `patterns/`
folder of typst/hypher except for the removed e-mail addresses (THIRD_PARTY.md). A pattern such as `1ž2v` says
that between two letters of a word the level found there may be raised to 1 before `ž` and to 2 between `ž`
and `v`; a dot stands for the start or the end of the word. After every pattern found in the word is applied,
an odd level between two letters allows a break there. `\\hyphenation{...}` lists whole words whose breaks are
given instead (the Slovak file has five).

The table format (docs/apps/hyphenation.md) is a trie of the patterns in depth-first order. Each node is one
record; the records of a node's children follow it, sorted by letter:

    head          bits 0-5: the letter, an index into the alphabet (0 is the dot of the word's ends)
                  bit 6: the last child of its parent; bit 7: a pattern ends here
    skip          unsigned LEB128, only when bit 6 is clear: the bytes after it up to the next sibling
    levels        unsigned LEB128, only when bit 7 is set: (index into the level table << 1) | has children;
                  a node where no pattern ends always has children
    children...

A lookup walks the siblings of a level and jumps over each one that does not match by its skip, so only the
skips cost space for the structure; the level vectors are shared (German has 433 different ones for 36709
patterns) and sorted by how often they are used, so that the common ones take one byte. The level table holds
for each vector its number of pairs and then one byte per pair: the place in the pattern (0 = before its first
letter) in the high nibble and the level in the low one. The exceptions are, word after word, the number of
letters, the letters as alphabet indices and a bit mask of the breaks (bit i: a break after letter i), ended by
a 0.

The generator checks its own tables: it walks them as the firmware does (`walk`) and compares the result with
the plain reference (`reference`) for every pattern's letters and for pairs of them.
Dependency-free on purpose: the build must not need anything installed.
"""
import argparse
import hashlib
import os
import re
import sys
import unicodedata

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SOURCE_DIR = os.path.join(ROOT, "assets", "hyphenation")
OUT_DIR = os.path.join(ROOT, "src", "apps", "reader", "hyphenation")

# (code, generated file, pattern file, the minimum letters before and after a break when the file states none)
LANGUAGES = [
    ("de", "PatternsDe", "hyph-de-1996.tex", None),
    # The file of Sojka's patterns states no minimum. 2 and 3 are the typesetting values of hyph-utf8's own
    # Czech file (hyph-cs.tex, "hyphenmins: typesetting: left: 2 right: 3"), the rule of Czech typography that
    # leaves no two letters alone on a new line.
    ("cs", "PatternsCs", "hyph-cs-sojka.tex", (2, 3)),
    ("sk", "PatternsSk", "hyph-sk.tex", None),
]
MIT = """\
// Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
// documentation files (the "Software"), to deal in the Software without restriction, including without
// limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the
// Software, and to permit persons to whom the Software is furnished to do so, subject to the following
// conditions:
// The above copyright notice and this permission notice shall be included in all copies or substantial portions
// of the Software.
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED
// TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
// THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF
// CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
// DEALINGS IN THE SOFTWARE."""
MAX_LETTERS = 64        # the head byte has six bits for the letter
DOT = "."


class PatternError(Exception):
    pass


class Patterns:
    """One pattern file, parsed: patterns {letters: levels}, exceptions {word: breaks}, the minimums."""

    def __init__(self, path, default_mins):
        raw = open(path, "rb").read()
        self.sha256 = hashlib.sha256(raw).hexdigest()
        text = raw.decode("utf-8")
        self.copyright, self.licence = header_fields(text)
        if self.licence != "MIT":
            raise PatternError(f"{os.path.basename(path)}: licence {self.licence!r}, not MIT")
        self.left, self.right = hyphenmins(text) or default_mins or (None, None)
        if self.left is None:
            raise PatternError(f"{os.path.basename(path)}: states no minimum and none is configured")
        code = re.sub(r"%[^\n]*", "", text)
        block = re.search(r"\\patterns\s*\{([^}]*)\}", code)
        if not block:
            raise PatternError(f"{os.path.basename(path)}: no \\patterns block")
        self.patterns = {}
        for token in block.group(1).split():
            letters, levels = split_pattern(token)
            if letters in self.patterns:
                raise PatternError(f"{os.path.basename(path)}: pattern {token!r} twice")
            self.patterns[letters] = levels
        self.exceptions = {}
        block = re.search(r"\\hyphenation\s*\{([^}]*)\}", code)
        for token in (block.group(1).split() if block else []):
            word = token.replace("-", "")
            breaks, seen = set(), 0
            for c in token:
                if c == "-":
                    breaks.add(seen - 1)
                else:
                    seen += 1
            self.exceptions[word] = breaks
        letters = set("".join(self.patterns) + "".join(self.exceptions)) - {DOT}
        for c in letters:
            if c != c.lower() or not c.isalpha():
                raise PatternError(f"{os.path.basename(path)}: {c!r} is not a lower-case letter")
        for p in self.patterns:
            if DOT in p.strip(DOT):
                raise PatternError(f"{os.path.basename(path)}: a dot inside the pattern {p!r}")
        self.alphabet = [DOT] + sorted(letters)
        if len(self.alphabet) > MAX_LETTERS:
            raise PatternError(f"{os.path.basename(path)}: {len(self.alphabet)} letters, at most {MAX_LETTERS}")
        self.index = {c: i for i, c in enumerate(self.alphabet)}


def header_fields(text):
    """The copyright notice and the licence's name, from the YAML-like header or a plain "MIT License" line."""
    head = [line[1:].strip() for line in text.split("\n") if line.startswith("%")][:40]
    copyright_lines, licence = [], None
    for i, line in enumerate(head):
        if line.lower().startswith("copyright"):
            notice = re.sub(r"^copyright:\s*", "", line)
            for more in head[i + 1:]:
                if not more or ":" in more:
                    break
                notice += " " + more
            copyright_lines.append(notice)
        if line in ("MIT License", "MIT"):
            licence = "MIT"
        if line == "licence:" and i + 1 < len(head) and head[i + 1].startswith("name:"):
            licence = head[i + 1].split(":", 1)[1].strip()
    return " ".join(copyright_lines), licence


def hyphenmins(text):
    match = re.search(r"typesetting:\s*\n%\s*left:\s*(\d+)\s*\n%\s*right:\s*(\d+)", text)
    return (int(match.group(1)), int(match.group(2))) if match else None


def split_pattern(token):
    """`1ž2v` -> ("žv", (1, 2, 0)): levels[k] stands before letter k."""
    letters, levels = "", [0]
    for c in token:
        if c.isdigit():
            levels[-1] = int(c)
        else:
            letters += c
            levels.append(0)
    if not letters:
        raise PatternError(f"pattern {token!r} has no letters")
    return letters, tuple(levels)


def lower(word):
    # str.lower() would turn U+0130 into two code points; the firmware maps one to one.
    return "".join(c.lower() if len(c.lower()) == 1 else c for c in word)


def reference(pat, word):
    """Liang's method as plainly as it can be written: every substring of the dotted word is looked up.
    Returns the set of i where a hyphen may stand after letter i."""
    word = lower(word)
    n = len(word)
    if any(c not in pat.index or c == DOT for c in word):
        return set()
    if word in pat.exceptions:
        found = set(pat.exceptions[word])
    else:
        dotted = DOT + word + DOT
        points = [0] * (len(dotted) + 1)
        for i in range(len(dotted)):
            for j in range(i + 1, len(dotted) + 1):
                levels = pat.patterns.get(dotted[i:j])
                if levels:
                    for k, v in enumerate(levels):
                        points[i + k] = max(points[i + k], v)
        # The place after letter i of the word is between dotted[i + 1] and dotted[i + 2].
        found = {i for i in range(n) if points[i + 2] % 2 == 1}
    return {i for i in found if i + 1 >= pat.left and n - (i + 1) >= pat.right}


def varint(value):
    out = bytearray()
    while True:
        byte = value & 0x7F
        value >>= 7
        if value:
            out.append(byte | 0x80)
        else:
            out.append(byte)
            return bytes(out)


def build(pat):
    """Returns (trie bytes, level bytes, level starts, exception bytes)."""
    vectors = {}
    for levels in pat.patterns.values():
        pairs = tuple((k, v) for k, v in enumerate(levels) if v)
        vectors[pairs] = vectors.get(pairs, 0) + 1
    order = sorted(vectors, key=lambda p: (-vectors[p], p))
    vector_index = {p: i for i, p in enumerate(order)}
    level_bytes, level_starts = bytearray(), []
    for pairs in order:
        level_starts.append(len(level_bytes))
        level_bytes.append(len(pairs))
        for k, v in pairs:
            if k > 15 or v > 15:
                raise PatternError(f"level pair {(k, v)} does not fit a byte")
            level_bytes.append(k << 4 | v)
    if len(level_bytes) > 0xFFFF:
        raise PatternError("the level table is larger than 64 KB")

    trie = {}
    for letters, levels in pat.patterns.items():
        node = trie
        for c in letters:
            node = node.setdefault(pat.index[c], {})
        node[None] = vector_index[tuple((k, v) for k, v in enumerate(levels) if v)]

    def children(node):
        keys = sorted(k for k in node if k is not None)
        out = bytearray()
        for n, key in enumerate(keys):
            child = node[key]
            below = children(child)
            body = bytearray()
            head = key
            last = n == len(keys) - 1
            if last:
                head |= 0x40
            if None in child:
                head |= 0x80
                body += varint(child[None] << 1 | (1 if below else 0))
            elif not below:
                raise PatternError("a node with neither a pattern nor children")
            body += below
            out.append(head)
            if not last:
                out += varint(len(body))
            out += body
        return bytes(out)

    exceptions = bytearray()
    for word in sorted(pat.exceptions):
        if not 0 < len(word) < 256:
            raise PatternError(f"exception {word!r} too long")
        exceptions.append(len(word))
        exceptions += bytes(pat.index[c] for c in word)
        mask = bytearray((len(word) + 7) // 8)
        for i in pat.exceptions[word]:
            mask[i // 8] |= 1 << (i % 8)
        exceptions += mask
    exceptions.append(0)
    return children(trie), bytes(level_bytes), level_starts, bytes(exceptions)


def read_varint(data, p):
    value, shift = 0, 0
    while True:
        byte = data[p]
        p += 1
        value |= (byte & 0x7F) << shift
        shift += 7
        if not byte & 0x80:
            return value, p


def walk(pat, tables, word):
    """The firmware's lookup (src/apps/reader/Hyphenator.cpp) in Python, on the generated bytes."""
    trie, level_bytes, level_starts, exceptions = tables
    word = lower(word)
    n = len(word)
    if any(c not in pat.index or c == DOT for c in word) or n < pat.left + pat.right:
        return set()
    codes = [0] + [pat.index[c] for c in word] + [0]
    p = 0
    while exceptions[p]:
        length = exceptions[p]
        letters = list(exceptions[p + 1:p + 1 + length])
        mask = exceptions[p + 1 + length:p + 1 + length + (length + 7) // 8]
        if letters == codes[1:-1]:
            found = {i for i in range(n) if mask[i // 8] >> (i % 8) & 1}
            return {i for i in found if i + 1 >= pat.left and n - (i + 1) >= pat.right}
        p += 1 + length + (length + 7) // 8
    points = [0] * (len(codes) + 1)
    for start in range(len(codes)):
        p = 0
        for j in range(start, len(codes)):
            while True:
                head = trie[p]
                p += 1
                skip = 0
                if not head & 0x40:
                    skip, p = read_varint(trie, p)
                if head & 0x3F == codes[j]:
                    break
                if head & 0x40 or head & 0x3F > codes[j]:
                    head = None
                    break
                p += skip
            if head is None:
                break
            more = True
            if head & 0x80:
                value, p = read_varint(trie, p)
                more = value & 1
                q = level_starts[value >> 1]
                for pair in level_bytes[q + 1:q + 1 + level_bytes[q]]:
                    at = start + (pair >> 4)
                    points[at] = max(points[at], pair & 0x0F)
            if not more:
                break
    return {i for i in range(n) if points[i + 2] % 2 == 1 and i + 1 >= pat.left and n - (i + 1) >= pat.right}


def self_check(pat, tables):
    words = [p.strip(DOT) for p in sorted(pat.patterns)] + sorted(pat.exceptions)
    words = [w for w in words if w]
    words += [a + b for a, b in zip(words, words[1:] + words[:1])]
    for word in words:
        if walk(pat, tables, word) != reference(pat, word):
            raise PatternError(f"the table and the reference disagree on {word!r}")


def hexlines(data, width=2):
    per_line = 16 if width == 2 else 12
    return "\n".join("    " + ", ".join(f"0x{b:0{width}X}" for b in data[i:i + per_line]) + ","
                     for i in range(0, len(data), per_line))


def ascii_notice(text):
    """The notice without letters beyond ASCII: generated C++ holds none (check_docs.py reads it as German)."""
    text = text.replace("\u00fc", "ue").replace("\u00f6", "oe").replace("\u00e4", "ae")
    return unicodedata.normalize("NFKD", text).encode("ascii", "ignore").decode()


def render(code, source, pat, tables):
    trie, level_bytes, level_starts, exceptions = tables
    rel = f"assets/hyphenation/{source}"
    total = len(trie) + len(level_bytes) + 2 * len(level_starts) + len(exceptions) + 4 * len(pat.alphabet)
    notice = ascii_notice(pat.copyright)
    if notice != pat.copyright:
        notice += " (the names without their accents; the pattern file has them as the authors wrote them)"
    notice = "\n".join("// " + line for line in wrap(f"Patterns: {notice}. MIT licence:", 110))
    return f"""\
#pragma once

// Generated by scripts/make_hyphenation.py from {rel}
// (sha256 {pat.sha256}); do not edit by hand.
// Include this file only from src/apps/reader/Hyphenator.cpp. Format: docs/apps/hyphenation.md.
// {len(pat.patterns)} patterns, {len(pat.exceptions)} exceptions, {len(pat.alphabet) - 1} letters; {total} bytes in all
// (trie {len(trie)}, levels {len(level_bytes) + 2 * len(level_starts)}, exceptions {len(exceptions)}, alphabet {4 * len(pat.alphabet)}).
{notice}
{MIT}

#include <cstdint>

namespace apps {{
namespace reader {{
namespace hyphenation {{
namespace {code} {{

// The minimum letters before and after a break.
constexpr uint8_t kLeftMin = {pat.left};
constexpr uint8_t kRightMin = {pat.right};

// The letters by their index; 0 is the dot of the word's ends, the rest are sorted by code point.
constexpr char32_t kAlphabet[] = {{
{hexlines([ord(c) for c in pat.alphabet], 4)}
}};

constexpr uint16_t kLevelStarts[] = {{
{hexlines(level_starts, 4)}
}};

constexpr uint8_t kLevels[] = {{
{hexlines(level_bytes)}
}};

constexpr uint8_t kExceptions[] = {{
{hexlines(exceptions)}
}};

constexpr uint8_t kTrie[] = {{
{hexlines(trie)}
}};

}}  // namespace {code}
}}  // namespace hyphenation
}}  // namespace reader
}}  // namespace apps
"""


def wrap(text, width):
    lines, line = [], ""
    for word in text.split():
        if line and len(line) + 1 + len(word) > width:
            lines.append(line)
            line = word
        else:
            line = f"{line} {word}" if line else word
    return lines + [line]


def load(code):
    for c, _name, source, mins in LANGUAGES:
        if c == code:
            return Patterns(os.path.join(SOURCE_DIR, source), mins)
    raise PatternError(f"unknown language {code!r}; known: " + ", ".join(c for c, *_ in LANGUAGES))


def generate():
    files = {}
    for code, name, source, mins in LANGUAGES:
        pat = Patterns(os.path.join(SOURCE_DIR, source), mins)
        tables = build(pat)
        self_check(pat, tables)
        files[os.path.join(OUT_DIR, f"{name}.h")] = render(code, source, pat, tables)
    return files


def escaped(text):
    return "".join(c if ord(c) < 128 else f"\\u{ord(c):04x}" for c in text)


def words(code, items):
    """Prints one row per word for test/test_hyphenation: the word and the word with a hyphen at every break."""
    pat = load(code)
    for word in items:
        breaks = reference(pat, word)
        shown = "".join(c + ("-" if i in breaks else "") for i, c in enumerate(word))
        print(f'    {{U"{escaped(word)}", U"{escaped(shown)}"}},' + ("" if breaks else "  // no break"))


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--all", action="store_true", help="write every generated table")
    group.add_argument("--check", action="store_true", help="fail if a generated table is out of date")
    group.add_argument("--words", nargs="+", metavar=("LANGUAGE", "WORD"),
                       help="print the reference's breaks of the words as rows for the tests")
    args = parser.parse_args()
    try:
        if args.words:
            words(args.words[0], args.words[1:])
            return 0
        files = generate()
    except (PatternError, OSError, UnicodeDecodeError) as e:
        print(f"make_hyphenation: {e}", file=sys.stderr)
        return 1
    stale = []
    for path, text in files.items():
        current = open(path, encoding="utf-8").read() if os.path.exists(path) else None
        if args.all:
            os.makedirs(os.path.dirname(path), exist_ok=True)
            if current != text:
                with open(path, "w", encoding="utf-8") as f:
                    f.write(text)
                print(f"wrote {os.path.relpath(path, ROOT)}")
        elif current != text:
            stale.append(os.path.relpath(path, ROOT))
    if stale:
        print("out of date (run scripts/make_hyphenation.py --all): " + ", ".join(stale), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
