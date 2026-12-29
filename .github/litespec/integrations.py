#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.11"
# dependencies = []
# ///
"""Read Markdown instructions for a phase. Discovery never runs integration code."""

from __future__ import annotations

import re
import sys
import tomllib
from collections.abc import Mapping
from dataclasses import dataclass
from pathlib import Path

import settings
from settings import SettingsError

BUILTINS = settings.ROOT / "integrations"
PROJECT = Path(".litespec/integrations")
PHASES = settings.STEPS - {"setup"}
NAME = re.compile(r"[a-z][a-z0-9]*(?:-[a-z0-9]+)*")


@dataclass(frozen=True)
class Integration:
    """A trusted Markdown file with TOML metadata and optional phase sections."""

    path: Path
    phases: tuple[str, ...]
    when: str
    common: str
    sections: dict[str, str]

    def instructions(self, phase: str) -> str:
        return "\n\n".join(part for part in (self.common, self.sections.get(phase)) if part)


def read_manifest(path: Path, *, project: bool) -> Integration:
    name = path.parent.name
    if not NAME.fullmatch(name):
        raise SettingsError(f"{path}: use a lowercase hyphenated name")
    if path.is_symlink() or path.parent.is_symlink() or not path.is_file():
        raise SettingsError(f"{path}: expected a regular file in a real directory")
    text = path.read_text(encoding="utf-8")
    metadata, separator, instructions = text.removeprefix("+++\n").partition("\n+++\n")
    if not text.startswith("+++\n") or not separator:
        raise SettingsError(f"{path}: expected TOML between +++ lines")
    try:
        header: dict[str, object] = tomllib.loads(metadata)
    except tomllib.TOMLDecodeError as error:
        raise SettingsError(f"{path}: {error}") from error
    if header.get("name") != name or header.keys() - {"name", "phases", "when"}:
        raise SettingsError(f'{path}: use name = "{name}", phases and optional when')
    phases = tuple(str(p) for p in settings.as_list(header.get("phases")) or [])
    if not phases or set(phases) - PHASES or len(set(phases)) != len(phases):
        raise SettingsError(f"{path}: choose distinct phases from {', '.join(sorted(PHASES))}")
    when = header.get("when", "")
    if not isinstance(when, str) or (project and "when" in header):
        raise SettingsError(f"{path}: only bundled integrations may declare a when string")
    body = re.split(r"(?m)^##[ \t]+(.+)$", instructions)
    headings = [h.strip() for h in body[1::2]]
    if headings and sorted(headings) != sorted(phases):
        raise SettingsError(f"{path}: use exactly one ## heading per declared phase or none")
    sections = dict(zip(headings, (s.strip() for s in body[2::2]), strict=True))
    if any(not text for text in sections.values()) or (not sections and not body[0].strip()):
        raise SettingsError(f"{path}: missing instructions")
    return Integration(path, phases, when, body[0].strip(), sections)


def discover(root: Path, enabled: set[str] | None = None) -> dict[str, Integration]:
    """Names are unique across both locations. Project guides cannot replace bundled ones."""
    guides: dict[str, Integration] = {}
    for folder in (BUILTINS, root / PROJECT):
        project = folder != BUILTINS
        if project and enabled is not None and not enabled:
            continue
        if folder.is_symlink() or folder.parent.is_symlink():
            raise SettingsError(f"{folder}: integration roots must be real directories")
        for path in sorted(folder.glob("*/INTEGRATION.md")):
            name = path.parent.name
            if project and enabled is not None and name not in enabled:
                continue
            if name in guides:
                raise SettingsError(f"{path}: duplicate integration {name}")
            guides[name] = read_manifest(path, project=project)
    return guides


def has_rules(root: Path, title: str) -> bool:
    rules = root / settings.RULES
    if not rules.is_file():
        return False
    section = ""
    for line in rules.read_text().splitlines():
        if line.startswith("## "):
            section = line[3:].strip()
        elif section == title and line.startswith("### ") and line[4:].strip():
            return True
    return False


def active(root: Path, values: Mapping[str, object], *, check_all: bool = False) -> list[Integration]:
    enabled = [str(s) for s in settings.as_list(settings.value_at(values, "integrations.enabled")) or []]
    guides = discover(root, None if check_all else set(enabled))
    optional = {name for name, guide in guides.items() if not guide.when}
    if invalid := set(enabled) - optional:
        raise SettingsError(f"integrations.enabled: unknown or automatically managed: {', '.join(sorted(invalid))}")
    if len(set(enabled)) != len(enabled):
        raise SettingsError("integrations.enabled: duplicate integration")
    result: list[Integration] = []
    for name, guide in guides.items():
        when = guide.when
        if when.startswith("rules:"):
            include = has_rules(root, when.removeprefix("rules:"))
        elif when and when != "always":
            include = bool(settings.value_at(values, when))
        else:
            include = when == "always" or name in enabled
        if include:
            result.append(guide)
    return result


def main(argv: list[str], cwd: Path) -> str:
    root = settings.root_of(cwd)
    if argv == ["--list"]:
        return "\n".join(
            f"{name} ({guide.when or 'opt-in'}): {', '.join(guide.phases)} — {guide.path}"
            for name, guide in discover(root).items()
        )
    if len(argv) != 1 or argv[0] not in PHASES:
        raise SettingsError(f"use --list or a phase: {', '.join(sorted(PHASES))}")
    phase = argv[0]
    values = settings.load(root, or_defaults=phase == "ask")
    return "\n\n".join(
        f"# {guide.path}\n\n{guide.instructions(phase)}" for guide in active(root, values) if phase in guide.phases
    )


if __name__ == "__main__":
    try:
        sys.stdout.write(main(sys.argv[1:], Path.cwd()) + "\n")
    except (SettingsError, OSError, UnicodeError) as error:
        sys.stderr.write(f"integrations.py: {error}\n")
        sys.exit(1)
