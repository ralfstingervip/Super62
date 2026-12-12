#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""Copy the C62 README to .github/README.md, the page GitHub shows first.

scripts/c62/README.md stays the one to edit: this rewrites its relative
links so that they work from .github/, and adds a line on top saying what
the fork is. Run it after changing the C62 README:

    python3 scripts/c62/sync_readme.py

With --check it only tells whether .github/README.md is up to date.
"""

import argparse
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(
    __file__))))
SOURCE = os.path.join(ROOT, "scripts", "c62", "README.md")
TARGET = os.path.join(ROOT, ".github", "README.md")

NOTE = """<!--
 - Made by scripts/c62/sync_readme.py from scripts/c62/README.md: edit that
 - file, then run the script.
-->

> **Ultra 62** — multi-mode firmware for the Retevis C62, forked from
> [Super62](https://github.com/jkzh0u/Super62) / [OpenRTX](https://github.com/OpenRTX/OpenRTX).
> **[One-Click Web Flasher](https://ralfstingervip.github.io/Retevis-C62-Ultra62/)** ·
> **[GitHub Repo](https://github.com/ralfstingervip/Retevis-C62-Ultra62)** ·
> OpenRTX README: [README.md](../README.md) · Source: [scripts/c62/README.md](../scripts/c62/README.md)

"""

LINK = re.compile(r"(\]\()([^)\s]+)(\))")


def relink(match):
    """A relative link from scripts/c62/, made relative to .github/"""
    target = match.group(2)
    if re.match(r"^([a-z]+:|#|/)", target):
        return match.group(0)
    path, _, anchor = target.partition("#")
    moved = os.path.relpath(os.path.join(os.path.dirname(SOURCE), path),
                            os.path.dirname(TARGET))
    moved = moved.replace(os.sep, "/")
    if anchor:
        moved += "#" + anchor
    return match.group(1) + moved + match.group(3)


def build():
    with open(SOURCE, encoding="utf-8") as f:
        text = f.read()
    # After the licence comment at the top, the note
    end = text.find("-->")
    if end >= 0:
        end = text.index("\n", end) + 1
        head, body = text[:end], text[end:].lstrip("\n")
    else:
        head, body = "", text
    return head + "\n" + NOTE + LINK.sub(relink, body)


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true",
                    help="only check that .github/README.md is up to date")
    args = ap.parse_args()

    text = build()
    current = None
    if os.path.exists(TARGET):
        with open(TARGET, encoding="utf-8") as f:
            current = f.read()
    if args.check:
        if current != text:
            sys.exit(".github/README.md is out of date: run "
                     "scripts/c62/sync_readme.py")
        return
    if current != text:
        with open(TARGET, "w", encoding="utf-8") as f:
            f.write(text)
        print("Wrote .github/README.md")
    else:
        print(".github/README.md is up to date")


if __name__ == "__main__":
    main()
