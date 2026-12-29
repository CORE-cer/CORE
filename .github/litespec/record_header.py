"""The header of a spec (`specs/<KEY>-name/spec.md`) or a fix record (`specs/changes/<date>-<slug>.md`): its fields.

A header is the paragraph right after the title: from its first line, which starts a field, to the next blank line.
A line `**Field**: value` starts a field, one per line; only a spec's `Input` goes on over the lines after it, so a
line of prose under any other field (a body with no blank line before it) is never read as part of its value. The
fields are `Branch`, `Base`, the tracker's card line (`tracker.card_line` in `.claude/litespec.toml`), `Created`,
`Status` and a spec's `Input`; `Branch` (its branch in backticks), `Created` and `Status` are required. The order isn't
checked.
Everything after the header is the record's body, never read as a field.

The scripts that read a header (`work_closed.py`, a project's tracker script) read it here, so they read it the same
way; `litespec_check.py` holds every committed header to it.

The standard library only, imported by the close gate and the check, on the Python 3.11 they run with through uv.
"""

# ruff: noqa: INP001  (a module beside litespec's scripts, not a package; they import it from their folder)

from __future__ import annotations

import re
from pathlib import Path

FIELD = re.compile(r"\*\*([^*\n]+)\*\*:")
"""A field's name and its colon, `**Status**:`."""
REQUIRED = ("Branch", "Created", "Status")
"""What every header names."""
CONTINUES = "Input"
"""The one field whose value goes on over the next lines."""
TICKED = re.compile(r"`([^`]+)`")


def _lines(text: str) -> list[str]:
    """The header's lines: the first paragraph after the title, when it starts with a field; none otherwise."""
    lines = text.splitlines()
    start = 1 if lines and lines[0].startswith("# ") else 0
    while start < len(lines) and not lines[start].strip():
        start += 1
    if start == len(lines) or FIELD.match(lines[start]) is None:
        return []
    end = start
    while end < len(lines) and lines[end].strip():
        end += 1
    return lines[start:end]


def fields(text: str) -> dict[str, str]:
    """The header's fields, by name: each value stripped, `Input`'s lines joined by spaces; any other line not read."""
    found: dict[str, str] = {}
    name = ""
    for line in _lines(text):
        start = FIELD.match(line)
        if start is not None:
            name = start.group(1)
            found[name] = line[start.end() :].strip()
        elif name == CONTINUES:
            found[name] = f"{found[name]} {line.strip()}"
    return found


def branch(text: str) -> str | None:
    """The branch the header names: the `Branch` field's first name in backticks (a value may say more after it)."""
    value = fields(text).get("Branch")
    ticked = TICKED.search(value) if value is not None else None
    return ticked.group(1) if ticked else None


def problems(text: str) -> list[str]:
    """What keeps a header from being read, one line each; none when it is in shape."""
    lines = _lines(text)
    if not lines:
        return ["no header: the paragraph after the title must start with a `**Field**: value` line"]
    found: list[str] = []
    name = ""
    for line in lines:
        start = FIELD.match(line)
        if len(FIELD.findall(line)) > 1 or (start is None and FIELD.search(line) is not None):
            found.append(f"two fields on one line: {line.strip()[:80]}")
        elif start is None and name != CONTINUES:
            found.append(f"a line under **{name}** starts no field (only **{CONTINUES}** goes on): {line.strip()[:40]}")
        if start is not None:
            name = start.group(1)
    named = fields(text)
    found += [f"no **{name}** field" for name in REQUIRED if name not in named]
    if "Branch" in named and branch(text) is None:
        found.append("**Branch** names no branch in backticks")
    return found


def records(root: Path) -> list[Path]:
    """The specs and fix records under a repository's `specs/`, none when it has no such folder."""
    return sorted(root.glob("specs/*/spec.md")) + sorted(root.glob("specs/changes/*.md"))


def record_problems(root: Path) -> list[str]:
    """Every spec's and fix record's header problems in a repository, each with its path."""
    return [
        f"{path.relative_to(root).as_posix()}: {problem}"
        for path in records(root)
        for problem in problems(path.read_text())
    ]
