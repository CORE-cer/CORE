#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.11"
# dependencies = []
# ///
"""Validate the project, or use --phase to check a single worktree record.

The default check covers configuration, integration guides, version, rules and
historical record headers. Only phase checks inspect in-progress record bodies.
"""

# ruff: noqa: S603, S607  (runs git from PATH, as a developer does, with arguments this script builds)

from __future__ import annotations

import argparse
import os
import re
import subprocess
import sys
from collections.abc import Mapping
from pathlib import Path

import phase_records
import record_header
import settings as litespec_settings
from settings import LOCAL, OLD_TITLE, RULES, RULES_TITLE, SETTINGS, SETUP, SettingsError

import integrations

__all__ = ["OLD_TITLE", "main", "settings_problems"]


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
    if not found:
        try:
            integrations.active(root, litespec_settings.resolved(committed), check_all=True)
            if local is not None:
                integrations.active(root, litespec_settings.resolved(committed, local))
        except (SettingsError, OSError, UnicodeError) as error:
            found.append(str(error))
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
            f"v{installed}. Update the LiteSpec checkout."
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
    found = problems(root, version if version is not None else litespec_settings.RELEASE)
    for line in found:
        sys.stderr.write(f"{line}\n")
    if not found:
        sys.stdout.write(f"litespec: {SETTINGS}, {LOCAL} when there is one, the version and the headers hold.\n")
    return 1 if found else 0


def current_record(root: Path) -> Path:
    branch = subprocess.run(
        ["git", "branch", "--show-current"], cwd=root, capture_output=True, text=True, check=True
    ).stdout.strip()
    if branch.startswith("feature/"):
        folder = root / "specs" / branch.removeprefix("feature/")
        if not folder.exists() and (card := re.fullmatch(r"([a-z][a-z0-9]*-\d+)(-.+)", folder.name)):
            upper = folder.with_name(card[1].upper() + card[2])
            if (upper / "spec.md").is_file() and record_header.branch((upper / "spec.md").read_text()) == branch:
                return upper
        return folder
    if branch.startswith("fix/"):
        for path in sorted((root / "specs/changes").glob("*.md"), reverse=True):
            if record_header.branch(path.read_text()) == branch:
                return path
    raise ValueError("give the spec directory or fix record for this phase")


def cli() -> int:
    parser = argparse.ArgumentParser(description="Check project configuration or one phase's records.")
    parser.add_argument("--phase", choices=phase_records.PHASES, help="validate through this phase")
    parser.add_argument("record", nargs="?", type=Path, help="spec folder or fix file, default from the current branch")
    args = parser.parse_args()
    root = litespec_settings.root_of(Path.cwd())
    if not args.phase:
        if args.record:
            parser.error("record requires --phase")
        return main(root)
    try:
        path = args.record or current_record(root)
        accepted: list[str] = []
        issues = phase_records.worktree_gaps(path, args.phase, accepted.append)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        sys.stderr.write(f"litespec: {error}\n")
        return 1
    for decision in accepted:
        sys.stdout.write(f"{path}: {decision}\n")
    for issue in issues:
        sys.stderr.write(f"{path}: {issue}\n")
    if not issues:
        outcome = "can proceed with user exceptions" if accepted else "records complete"
        sys.stdout.write(f"litespec: {args.phase} {outcome} in {path}\n")
    return int(bool(issues))


if __name__ == "__main__":
    sys.exit(cli())
