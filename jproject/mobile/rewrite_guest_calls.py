#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Rewrite J-Project runtime sources so guest<->host crossings go through JStarsGuest.

  reinterpret_cast<FnAlias>(x)        -> JStarsGuest::Cast<FnAlias>(x)
  reinterpret_cast<R(attr*)(A...)>(x) -> JStarsGuest::Cast<R(attr*)(A...)>(x)
  reinterpret_cast<uintptr_t>(&name)  -> JStarsGuest::Address(&name)

Cast/Address decide at compile time whether the target is a function, so rewriting a
name that is not a function pointer alias is harmless (it stays a reinterpret_cast).

Usage: rewrite_guest_calls.py <dir> [--check]
Idempotent; prints per-file counts.
"""
import re
import sys
from pathlib import Path

ALIAS = re.compile(
    r"\b(?:using\s+([A-Za-z_]\w*)\s*=|typedef)\s*[^;{}]*?\(\s*(?:__attribute__\(\(sysv_abi\)\)\s*|GUEST\s*)?\*\s*([A-Za-z_]\w*)?\s*\)\s*\(",
    re.S)
INLINE_FN_CAST = re.compile(
    r"reinterpret_cast<([^<>;]*\(\s*(?:__attribute__\(\(sysv_abi\)\)\s*)?\*\s*\)\s*\([^<>;]*\))>\(")
# template<class T> T Native(size_t rva){return reinterpret_cast<T>(base+rva);}
GENERIC_HELPER = re.compile(
    r"(template\s*<\s*(?:class|typename)\s+(\w+)\s*>\s*(?:inline\s+)?)\2(\s+\w+\s*\([^)]*\)\s*(?:const\s*)?\{\s*return\s+)reinterpret_cast<\2>\(")
ADDRESS_OF = re.compile(r"reinterpret_cast<(?:std::)?uintptr_t>\(\s*&\s*([A-Za-z_][\w:]*)\s*\)")
INCLUDE = '#include "jstars_guest.hpp"\n'


def aliases(text):
    names = set()
    for match in ALIAS.finditer(text):
        name = match.group(1) or match.group(2)
        if name:
            names.add(name)
    return names


def rewrite(text, names):
    counts = {"alias": 0, "inline": 0, "address": 0, "helper": 0}
    text, counts["helper"] = GENERIC_HELPER.subn(r"\1auto\3JStarsGuest::Cast<\2>(", text)
    if names:
        alias_cast = re.compile(r"reinterpret_cast<\s*(" + "|".join(sorted(map(re.escape, names), key=len, reverse=True)) + r")\s*>\(")
        text, counts["alias"] = alias_cast.subn(r"JStarsGuest::Cast<\1>(", text)
    text, counts["inline"] = INLINE_FN_CAST.subn(r"JStarsGuest::Cast<\1>(", text)
    text, counts["address"] = ADDRESS_OF.subn(r"JStarsGuest::Address(&\1)", text)
    return text, counts


def main():
    root = Path(sys.argv[1])
    check = "--check" in sys.argv
    files = sorted(list(root.glob("*.hpp")) + list(root.glob("*.cpp")))
    names = set()
    for path in files:
        names |= aliases(path.read_text(encoding="utf-8"))
    total = {"alias": 0, "inline": 0, "address": 0, "helper": 0}
    changed = 0
    for path in files:
        original = path.read_text(encoding="utf-8")
        text, counts = rewrite(original, names)
        if text != original and INCLUDE not in text:
            # After #pragma once (or at the top) so every rewritten file sees the bridge.
            if "#pragma once\n" in text:
                text = text.replace("#pragma once\n", "#pragma once\n" + INCLUDE, 1)
            else:
                text = INCLUDE + text
        if text != original:
            changed += 1
            for key in total:
                total[key] += counts[key]
            if not check:
                path.write_text(text, encoding="utf-8")
    print(f"aliases={len(names)} files_changed={changed} casts={total['alias']} "
          f"inline_casts={total['inline']} address_of={total['address']} helpers={total['helper']}")
    return 1 if (check and changed) else 0


if __name__ == "__main__":
    sys.exit(main())
