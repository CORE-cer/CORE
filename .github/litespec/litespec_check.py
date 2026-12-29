#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.11"
# dependencies = []
# ///
"""litespec's check of a repository that uses it: what its pipeline runs, and what /setup runs after writing.

Run: uv run --script <litespec>/scripts/litespec_check.py   (from the repository's root; exit 1, a line per problem)

It holds, in the repository it runs in:
- the settings: `.claude/litespec.toml` exists and holds litespec's schema (settings.py: every key known, of its
  kind, the required ones there), and so does the person's `.claude/litespec.local.toml` when there is one;
- the rules: `.claude/litespec.md`, the prose that goes with the settings, exists with its title;
- the version: the settings name the litespec version they were brought up to, and this litespec is that one or a
  newer one of the same major version;
- the headers of its specs and fix records (record_header.py), which the close gate reads.

A repository still on litespec 1's settings (a Markdown file its agent instructions name) is told to run /setup, and
a person's litespec 1 files (`.claude/tracker.local`, `.claude/next-phase.local`) are named with where they go now.
Run from any folder of the repository: it reads from git's top level.
litespec's own tests, of this script and the others, are in litespec's repository. The standard library only.
"""

# ruff: noqa: S603, S607  (runs git from PATH, as a developer does, with arguments this script builds)

from __future__ import annotations

import json
import os
import re
import subprocess
import sys
from collections.abc import Mapping
from pathlib import Path

import record_header
import settings as litespec_settings
from settings import LOCAL, OLD_TITLE, RULES, RULES_TITLE, SETTINGS, SETUP, SettingsError

PLUGIN = Path(__file__).resolve().parents[1]
MANIFEST = PLUGIN / ".claude-plugin" / "plugin.json"
__all__ = ["OLD_TITLE", "main", "own_version", "settings_problems"]


def own_version(manifest: Path = MANIFEST) -> str | None:
    """This litespec's version, from its plugin manifest."""
    if not manifest.is_file():
        return None
    version = json.loads(manifest.read_text()).get("version")
    return version if isinstance(version, str) else None


def settings_problems(root: Path, version: str | None = None, environ: Mapping[str, str] | None = None) -> list[str]:
    """What the settings and the rules lack, and whether this litespec can run the version they name."""
    environ = os.environ if environ is None else environ
    path = root / SETTINGS
    if not path.is_file():
        return [litespec_settings.missing_settings(root)]
    try:
        committed = litespec_settings.read(path)
        local_path = litespec_settings.local_file(root, environ)
        local = litespec_settings.read(local_path) if local_path else None
    except SettingsError as error:
        return [str(error)]
    found = litespec_settings.old_local_problems(root, environ) + litespec_settings.problems(
        committed, local, person=local is not None
    )
    if not ignored(root, LOCAL):
        found.append(f"{LOCAL} isn't gitignored: it is a person's own; add it to .gitignore")
    rules = root / RULES
    if not rules.is_file():
        found.append(f"no {RULES}: the rules that go with the settings; {SETUP} writes it")
    elif not rules.read_text().lstrip("﻿ \n").startswith(RULES_TITLE):
        found.append(f'{RULES} doesn\'t start with "{RULES_TITLE}"')
    pinned = committed.get("version")
    if isinstance(pinned, str) and version is not None and (problem := version_problem(pinned, version)):
        found.append(problem)
    return found


def ignored(root: Path, path: Path) -> bool:
    """Whether git ignores a path in this repository; True outside a git repository, where nothing is committed."""
    inside = subprocess.run(
        ["git", "rev-parse", "--is-inside-work-tree"],
        cwd=root,
        capture_output=True,
        check=False,
    )
    if inside.returncode != 0:
        return True
    check = subprocess.run(
        ["git", "check-ignore", "-q", "--no-index", str(path)],
        cwd=root,
        capture_output=True,
        check=False,
    )
    return check.returncode == 0


def version_problem(settings_version: str, installed: str) -> str | None:
    """Why this litespec can't run settings brought up to another version: it is older, or of another major one."""
    if not all(re.fullmatch(r"\d+\.\d+\.\d+", v) for v in (settings_version, installed)):
        return None
    have, want = parts(installed), parts(settings_version)
    if have < want:
        return (
            f"this repository's settings are for litespec v{settings_version}, and this litespec is the older "
            f"v{installed}: update the plugin (`claude plugin update <plugin>@<marketplace>`, as `claude plugin list` "
            "names it)"
        )
    if have[0] != want[0]:
        return (
            f"this repository's settings are for litespec v{settings_version}, and this litespec is v{installed}, "
            f"a major version that asks more of them: run {SETUP}, which says what"
        )
    return None


def parts(version: str) -> tuple[int, int, int]:
    """A version's numbers, to compare."""
    major, minor, patch = (int(number) for number in version.split("."))
    return major, minor, patch


def problems(root: Path, version: str | None = None, environ: Mapping[str, str] | None = None) -> list[str]:
    """Everything the check finds in a repository, one line each: its settings', its version's, its headers'."""
    return settings_problems(root, version, environ) + record_header.record_problems(root)


def main(root: Path, version: str | None = None) -> int:
    found = problems(root, version if version is not None else own_version())
    for line in found:
        sys.stderr.write(f"{line}\n")
    if not found:
        sys.stdout.write(f"litespec: {SETTINGS}, {LOCAL} when there is one, the version and the headers hold.\n")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main(litespec_settings.root_of(Path.cwd())))
