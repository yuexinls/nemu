# Copyright (c) 2026 Nukora
# This Source Code Form is subject to the terms of the
# Mozilla Public License, v. 2.0.
# If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

"""Finds padding inside the cores' structs (needs clang++).

A struct saved whole into a save state (Archive::io on a struct or an array
of them) must have no padding: padding holds whatever memory held before, so
two runs of the same game would give different states, and input recordings
(which compare state checksums) would report drift that is not there. Fill
each gap with an explicit zeroed field, e.g. `u8 pad[3] = {};`.

This lists every struct in nes/core, snes/core and testcore with a gap, and
whether it is saved whole. Whole classes (saved member by member) and structs
saved field by field may have gaps; the rest may not, and make this fail.

  python3 tools/check_state_padding.py   (from the source folder)
"""
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DIRS = ["nes/core", "snes/core", "testcore"]
PRIM = {"u8": 1, "s8": 1, "bool": 1, "_Bool": 1, "char": 1, "u16": 2, "s16": 2, "u32": 4, "s32": 4,
        "int": 4, "float": 4, "unsigned int": 4, "u64": 8, "s64": 8, "double": 8, "size_t": 8,
        "long": 8, "unsigned long": 8}


ENUM_BASE = {"u8": 1, "s8": 1, "u16": 2, "s16": 2, "u32": 4, "s32": 4, "u64": 8, "s64": 8,
             "uint8_t": 1, "int8_t": 1, "uint16_t": 2, "int16_t": 2, "uint32_t": 4, "int32_t": 4, "int": 4}


def enum_sizes():
    """Enum name -> size, from the headers (an enum's size is its underlying type's; int if none)."""
    sizes = {}
    for d in DIRS + ["common"]:
        for f in os.listdir(os.path.join(ROOT, d)):
            if f.endswith(".h"):
                text = open(os.path.join(ROOT, d, f), encoding="utf-8").read()
                for name, base in re.findall(r"enum (?:class |struct )?(\w+)\s*(?::\s*([\w:]+))?\s*\{", text):
                    sizes[name] = ENUM_BASE.get(base.split("::")[-1], 4) if base else 4
    return sizes


def headers():
    for d in DIRS:
        for f in sorted(os.listdir(os.path.join(ROOT, d))):
            if f.endswith(".h"):
                yield f"{d}/{f}"


def classes(path):
    text = open(os.path.join(ROOT, path), encoding="utf-8").read()
    m = re.search(r"namespace (emu(?:::\w+)?) \{", text)
    ns = m.group(1) if m else "emu"
    for c in re.findall(r"^(?:class|struct) ([A-Z]\w*)(?: final)? *[:{]", text, re.M):
        yield f"{ns}::{c}"


def layouts():
    src = ["#include <array>", "#include <deque>", "#include <functional>", "#include <map>",
           "#include <memory>", "#include <optional>", "#include <string>", "#include <vector>",
           "#define private public", "#define protected public"]
    names = []
    for h in headers():
        src.append(f'#include "{h}"')
        names += classes(h)
    src += [f"unsigned long z{i} = sizeof({n});" for i, n in enumerate(names)]
    with tempfile.NamedTemporaryFile("w", suffix=".cpp", delete=False) as f:
        f.write("\n".join(src) + "\n")
    try:
        out = subprocess.run(["clang++", "-std=c++20", "-I", ROOT, "-fsyntax-only", "-Xclang",
                              "-fdump-record-layouts", f.name], capture_output=True, text=True)
    finally:
        os.unlink(f.name)
    if out.returncode:
        sys.exit(out.stderr)
    return out.stdout


def parse(dump):
    recs = {}
    for block in dump.split("*** Dumping AST Record Layout")[1:]:
        lines = block.strip("\n").split("\n")
        head = re.match(r"\s*0 \| (?:struct|class|union) (.*)$", lines[0])
        size = re.search(r"sizeof=(\d+)", block)
        if not head or not size:
            continue
        fields = []
        for line in lines[1:]:
            m = re.match(r"\s*(\d+)(?::\d+-\d+)? \|( +)(.*)$", line)
            if m and len(m.group(2)) == 3:
                fields.append((int(m.group(1)), m.group(3)))
        recs[head.group(1).strip()] = (int(size.group(1)), fields)
    return recs


def type_size(recs, ty, enums):
    ty = ty.strip()
    m = re.match(r"(.*)\[(\d+)\]$", ty)
    if m:
        inner = type_size(recs, m.group(1), enums)
        return None if inner is None else inner * int(m.group(2))
    ty = re.sub(r"^(const |struct |class |enum |union |typename )", "", ty)
    if ty in PRIM:
        return PRIM[ty]
    if ty.split("::")[-1] in enums:
        return enums[ty.split("::")[-1]]
    for name, (size, _) in recs.items():
        if name == ty or name.endswith("::" + ty):
            return size
    return None


def saved_whole():
    """{class: member names it passes whole to ar.io(...)}, from each .cpp and its own .h."""
    saved = {}
    for d in DIRS:
        for f in os.listdir(os.path.join(ROOT, d)):
            header = f"{d}/{f[:-4]}.h"
            if not f.endswith(".cpp") or not os.path.exists(os.path.join(ROOT, header)):
                continue
            text = open(os.path.join(ROOT, d, f), encoding="utf-8").read()
            names = set(re.findall(r"ar\.io\((\w+)\)", text))
            for c in classes(header):
                saved.setdefault(c, set()).update(names)
    return saved


def main():
    recs = parse(layouts())
    whole = saved_whole()
    enums = enum_sizes()
    # The struct type of each member saved whole (a struct, an array of them, or a std::array).
    saved_types = set()
    for name, (_, fields) in recs.items():
        for _, desc in fields:
            ty, _, member = desc.rpartition(" ")
            if member in whole.get(name, ()):
                m = re.search(r"(?:std::array<)?(?:struct |class )?([\w:]+?)(?:, \d+>|\[\d+\])*$", ty)
                if m:  # the struct as named in its class: look it up from there outwards
                    scope = name.split("::")
                    while True:
                        full = "::".join(scope + [m.group(1)])
                        if full in recs:
                            saved_types.add(full)
                            break
                        if not scope:
                            break
                        scope.pop()
    bad = 0
    for name, (size, fields) in sorted(recs.items()):
        if not name.startswith("emu::") or "(unnamed" in name:
            continue
        gaps = []
        saved = name in saved_types
        for i, (off, desc) in enumerate(fields):
            if "(base)" in desc or "(primary base)" in desc or "vtable" in desc:
                continue
            ty, _, member = desc.rpartition(" ")
            s = type_size(recs, ty, enums)
            if s is None:
                if saved:  # (a struct saved whole must be checkable to the last field)
                    gaps.append(f"cannot size {member} ({ty})")
                continue
            end = fields[i + 1][0] if i + 1 < len(fields) else size
            if off + s < end:
                gaps.append(f"{end - off - s} after {member}")
        if not gaps:
            continue
        if saved:
            bad += 1
            print(f"SAVED WHOLE, HAS PADDING: {name}: {', '.join(gaps)}")
    print("no padding in structs saved whole" if not bad else f"{bad} struct(s) to fix")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
