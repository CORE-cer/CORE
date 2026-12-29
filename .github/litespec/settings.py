#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.11"
# dependencies = []
# ///
"""litespec's settings in the repository it runs in: read, the person's own laid over them, checked, printed.

Run: uv run --script <litespec>/scripts/settings.py [<key>]   (anywhere in the repository, a worktree included)
     uv run --script <litespec>/scripts/settings.py --or-defaults [<key>]  (where a repository has none, the
     defaults with the person's agents and reviewers: for the few things that work without litespec)
     uv run --script <litespec>/scripts/settings.py --migrate [<file>]  (litespec 2's tracker settings, the
     repository's or a file's, as litespec 3's tables)

It prints what litespec's steps read, as JSON: the repository's `.litespec/config.toml` (committed), the person's
`.litespec/local.toml` (gitignored: this worktree's, else the main checkout's, or the file `$LITESPEC_LOCAL`
names) laid over it, key by key, and every key either leaves out filled with its default. With a dotted key
(`tracker.on.closed`), that value alone. Exit 1, a line per problem, when either file breaks the schema below.

The prose that goes with the values, the rules people and agents read, is `.litespec/rules.md`: no value is repeated
there. The standard library only.
"""

# ruff: noqa: S603, S607  (runs git from PATH, as a developer does, with arguments this script builds)

from __future__ import annotations

import json
import os
import re
import subprocess
import sys
import tomllib
from collections.abc import Mapping
from dataclasses import dataclass
from pathlib import Path
from typing import Literal, TypeAlias, cast

SETTINGS = Path(".litespec") / "config.toml"
LOCAL = Path(".litespec") / "local.toml"
RULES = Path(".litespec") / "rules.md"
RULES_TITLE = "# litespec's rules"
ROOT = Path(__file__).resolve().parents[1]
STEPS = frozenset(p.stem for p in (ROOT / "methodology").glob("*.md")) - {"README", "review-loop"}
VERSION = re.compile(r"\d+\.\d+\.\d+")
SPEC_MOMENTS = ("plan_committed", "build_started", "review_opened", "closed", "release_opened", "released")
"""Spec card moments in order (integrations/tracker/handoff.md)."""
FIX_MOMENTS = ("fix_started", "fix_closed")
"""A fix's moments, in order; a fix's card is never compared with a spec's moments."""
MOMENTS = SPEC_MOMENTS + FIX_MOMENTS
GATED = ("build", "code_review", "close", "fix", "release")
"""The steps that may ask for the card to be in one of some statuses before they start (`tracker.requires`)."""
REMOVED = {
    "tracker.roles": "a status goes in [tracker.on] under the moment that moves a card there, and in"
    " [tracker.requires] under the step that waits for it",
    "tracker.release_takes_releasing": "where it was true, leave tracker.on.closed out, so /7-close moves no card",
    "tracker.fix_closes_to": "name the status in tracker.on.fix_closed",
    "tracker.fix_waits_for_ready": "name the statuses a fix waits for in tracker.requires.fix",
}
"""litespec 2's settings litespec 3 dropped, each with where what it held goes."""
DEFAULT_STEP = "default"
LOCAL_ONLY = "next_phase"
"""The table only a person's file holds: the command each step's window opens with."""
REPOSITORY_ONLY = ("version", "max_stories")
"""Keys only the repository's file holds: a person's can't run another litespec version, or another scope rule."""
REVIEWERS = ("spec-reviewer", "plan-reviewer", "build-reviewer", "code-reviewer")
"""The reviewers that Claude, other tools' agents or several of them can be (`reviewers`)."""
PROFILES = {"claude": "CLAUDE_CONFIG_DIR", "codex": "CODEX_HOME"}
"""The interactive providers and the profile directory each accepts."""
PERSONS = ("agents", "reviewers", "code_review")
"""What counts of a person's file in a repository without litespec: the rest is about a repository's flow."""
OLD_TITLE = "# litespec's settings"
"""The title of litespec 1's settings, a Markdown file the agent instructions named."""
INSTRUCTIONS = ("AGENTS.md", "CLAUDE.md")
OLD_LOCALS = {
    Path(".claude") / "tracker.local": "[tracker] skill",
    Path(".claude") / "next-phase.local": "[next_phase]",
}
"""litespec 1's files of a person's own, and where litespec 2 reads what they held."""


RELEASE = "4.0.0"
SETUP = "/litespec:setup or $litespec:setup"
"""The step that writes and migrates the settings, as a person types it."""

Kind: TypeAlias = Literal["str", "bool", "int", "strs", "ints", "map", "skills", "path_or_false"]


class SettingsError(Exception):
    """The settings can't be read: a file missing or not TOML. The caller stops and says what."""


@dataclass(frozen=True)
class Field:
    """One setting: its kind, its default (None: required) and, for a string, the values it may take."""

    kind: Kind
    default: object = None
    choices: tuple[str, ...] = ()
    nonempty: bool = False


Schema: TypeAlias = Mapping[str, "Field | Schema"]

SCHEMA: Schema = {
    "version": Field("str"),
    "integrations": {"enabled": Field("strs", [])},
    "example_spec": Field("str", ""),
    "max_stories": Field("int", 5),
    "branches": {
        "base": Field("str", nonempty=True),
        "production": Field("str", ""),
        "spec_key": Field("str", "number", ("number", "card")),
        "worktrees": Field("str", "../{repo}-worktrees/{name}"),
    },
    "commands": {
        "install": Field("str", ""),
        "dirs": Field("map", {}),
        "installed_when": Field("strs", []),
        "checks": Field("strs", nonempty=True),
        "test_side": Field("map", {}),
        "fmt_side": Field("map", {}),
        "test_files": Field("map", {}),
        "run": Field("str", ""),
        "run_url": Field("str", ""),
        "never_without_asking": Field("strs", []),
        "library_versions": Field("strs", []),
    },
    "documents": {
        "instructions": Field("str", "AGENTS.md", ("AGENTS.md", "CLAUDE.md")),
        "area_rules": Field("path_or_false", "docs/engineering/"),
        "principles": Field("path_or_false", "docs/principles.md"),
        "product": Field("path_or_false", "PRODUCT.md"),
        "glossary": Field("path_or_false", "docs/glossary.md"),
        "decisions": Field("path_or_false", "docs/decisions/"),
        "roadmap": Field("path_or_false", "docs/roadmap.md"),
        "pending_cleanups": Field("path_or_false", default=False),
    },
    "building": {
        "skills": Field("skills", {}),
    },
    "screens": {
        "enabled": Field("bool", default=False),
        "languages": Field("strs", []),
        "themes": Field("strs", []),
        "widths": Field("ints", []),
        "screenshots": Field("str", ".private/screens/"),
        "command": Field("str", ""),
        "command_dir": Field("str", ""),
    },
    "mocks": {
        "enabled": Field("bool", default=False),
        "harness": Field("str", ""),
        "copy_to": Field("str", ""),
        "serve": Field("str", ""),
        "serve_dir": Field("str", ""),
        "url": Field("str", ""),
        "typecheck": Field("str", ""),
        "typecheck_dir": Field("str", ""),
    },
    "code_review": {
        "reviewers_model": Field("str", ""),
    },
    "merge_requests": {
        "host": Field("str", "", ("", "gitlab", "github")),
        "title_keys": Field("str", "none", ("all", "release", "none")),
    },
    "tracker": {
        "skill": Field("str", ""),
        "card_line": Field("str", ""),
        "spec_card": Field("str", ""),
        "fix_cards": Field("strs", []),
        "moves_without_asking": Field("bool", default=False),
        "subtasks": Field("bool", default=False),
        "subtask_done": Field("str", ""),
        "on": {moment: Field("str", "") for moment in MOMENTS},
        "requires": {step: Field("strs", []) for step in GATED},
    },
    "agents": {
        name: {
            "model": Field("str", ""),
            "effort": Field("str", ""),
            "env": {home: Field("str", ""), **({"LITESPEC_WRITABLE": Field("str", "")} if name == "codex" else {})},
        }
        for name, home in PROFILES.items()
    },
    "roles": {"executor": {key: Field("str", "") for key in ("agent", "model", "effort")}},
    "reviewers": {reviewer: Field("strs", ["claude"], nonempty=True) for reviewer in REVIEWERS},
    "pipeline": {
        "close_gate": Field("str", ""),
        "check": Field("str", ""),
    },
}


def _git(cwd: Path, *args: str) -> Path | None:
    result = subprocess.run(["git", *args], cwd=cwd, capture_output=True, text=True, check=False)
    return Path(result.stdout.strip()) if result.returncode == 0 else None


def root_of(cwd: Path) -> Path:
    """The repository (or worktree) the settings are read in: git's top level, else the folder itself."""
    return _git(cwd, "rev-parse", "--show-toplevel") or cwd


def local_file(cwd: Path, environ: Mapping[str, str]) -> Path | None:
    """The person's file: `$LITESPEC_LOCAL`, this worktree's, or the main checkout's; None when there is none.

    A new worktree has no copy of a gitignored file, so the main checkout's serves every worktree of it.
    """
    if named := environ.get("LITESPEC_LOCAL"):
        path = Path(named).expanduser()
        if not path.is_file():
            raise SettingsError(f"LITESPEC_LOCAL names {path}, which doesn't exist")
        return path
    candidates = [root_of(cwd) / LOCAL]
    if common := _git(cwd, "rev-parse", "--path-format=absolute", "--git-common-dir"):
        candidates.append(common.parent / LOCAL)
    return next((path for path in candidates if path.is_file()), None)


def old_settings(root: Path) -> Path | None:
    """The settings of litespec 1: of the Markdown files the agent instructions name, the one with its title."""
    for instructions in INSTRUCTIONS:
        path = root / instructions
        named = re.findall(r"`([^`\s]+\.md)`", path.read_text()) if path.is_file() else []
        for candidate in (root / name for name in named):
            if candidate.is_file() and candidate.read_text().lstrip("\ufeff \n").startswith(OLD_TITLE):
                return candidate
    return None


def missing_settings(root: Path) -> str:
    """Why a repository has no settings to read, and what writes them."""
    if (root / ".claude/litespec.toml").is_file():
        return "Found pre-v4 settings. Preview scripts/migrate.py from your LiteSpec checkout before setup."
    old = old_settings(root)
    if old is not None:
        return (
            f"{old.relative_to(root).as_posix()} holds litespec 1's settings: run {SETUP}, which moves them to "
            f"{SETTINGS} and {RULES}. A branch made before that change merged finishes on litespec 1's settings: "
            f"rebase it once the change is merged, never run {SETUP} on it again"
        )
    return f"no {SETTINGS}: {SETUP} writes it"


def old_local_problems(cwd: Path, environ: Mapping[str, str]) -> list[str]:
    """A person's litespec 1 files litespec 2 no longer reads, each with where what it held goes now."""
    found = [
        f"{path}: litespec 2 doesn't read it; move what it holds to {key} in {LOCAL}, then delete it"
        for path, key in _old_locals(cwd).items()
    ]
    if environ.get("NEXT_PHASE_FILE"):
        found.append(f"NEXT_PHASE_FILE: litespec 2 doesn't read it; use LITESPEC_LOCAL, naming a file like {LOCAL}")
    return found


def _old_locals(cwd: Path) -> dict[Path, str]:
    roots = [root_of(cwd)]
    if common := _git(cwd, "rev-parse", "--path-format=absolute", "--git-common-dir"):
        roots.append(common.parent)
    return {
        root / old: key for root in dict.fromkeys(roots) for old, key in OLD_LOCALS.items() if (root / old).is_file()
    }


def read(path: Path) -> dict[str, object]:
    """A settings file's table; one that isn't TOML stops with where."""
    try:
        return tomllib.loads(path.read_text())
    except tomllib.TOMLDecodeError as error:
        raise SettingsError(f"{path}: not TOML: {error}") from error


def laid_over(under: Mapping[str, object], over: Mapping[str, object]) -> dict[str, object]:
    """`over`'s keys replacing `under`'s, table by table: a person changes one key, not a whole table."""
    merged = dict(under)
    for key, value in over.items():
        below, table = as_table(merged.get(key)), as_table(value)
        if below is not None and table is not None:
            merged[key] = laid_over(below, table)
        else:
            merged[key] = value
    return merged


def with_defaults(data: Mapping[str, object], schema: Schema = SCHEMA) -> dict[str, object]:
    """The settings with every key the schema has: the file's value, else its default."""
    filled = dict(data)
    for key, spec in schema.items():
        if isinstance(spec, Field):
            if key not in filled and spec.default is not None:
                filled[key] = spec.default
        else:
            filled[key] = with_defaults(_table(filled.get(key)), spec)
    return filled


def as_table(value: object) -> dict[str, object] | None:
    """A TOML table, typed (its keys are strings), or None when the value isn't one."""
    return cast("dict[str, object]", value) if isinstance(value, dict) else None


def _table(value: object) -> dict[str, object]:
    """A TOML table, or an empty one when the value isn't one."""
    return as_table(value) or {}


def kind_problem(value: object, field: Field) -> str | None:
    """Why a value isn't of its field's kind or among its choices, or None."""
    expected = {
        "str": "a string",
        "bool": "true or false",
        "int": "a whole number above zero",
        "strs": "a list of strings",
        "ints": "a list of whole numbers",
        "map": "a table of strings",
        "skills": "a table of a skill's name, or a list of them",
        "path_or_false": "a path, or false",
    }[field.kind]
    items, table = as_list(value), as_table(value)
    ok = {
        "str": isinstance(value, str),
        "bool": isinstance(value, bool),
        "int": isinstance(value, int) and not isinstance(value, bool) and value > 0,
        "strs": _strings(value),
        "ints": items is not None and all(isinstance(item, int) and not isinstance(item, bool) for item in items),
        "map": table is not None and all(isinstance(item, str) for item in table.values()),
        "skills": table is not None and all(isinstance(item, str) or _strings(item) for item in table.values()),
        "path_or_false": (isinstance(value, str) and value != "") or value is False,
    }[field.kind]
    if not ok:
        return f"is {expected}"
    if field.choices and value not in field.choices:
        return "is one of " + ", ".join(f'"{choice}"' for choice in field.choices)
    if field.nonempty and value in ("", []):
        return "can't be empty"
    return None


def _strings(value: object) -> bool:
    """Whether a value is a list of strings."""
    items = as_list(value)
    return items is not None and all(isinstance(item, str) for item in items)


def as_list(value: object) -> list[object] | None:
    """A TOML array, typed, or None when the value isn't one."""
    return cast("list[object]", value) if isinstance(value, list) else None


def schema_problems(data: Mapping[str, object], schema: Schema = SCHEMA, at: str = "") -> list[str]:
    """Each key the schema doesn't know, each value of the wrong kind, each required key missing."""
    found: list[str] = []
    for key, value in data.items():
        name = f"{at}{key}"
        spec = schema.get(key)
        if spec is None:
            found.append(unknown_key(name))
        elif isinstance(spec, Field):
            if problem := kind_problem(value, spec):
                found.append(f"{name} {problem}")
        elif (table := as_table(value)) is not None:
            found += schema_problems(table, spec, f"{name}.")
        else:
            found.append(f"{name} is a table ([{name}])")
    for key, spec in schema.items():
        if key not in data and not isinstance(spec, Field):
            found += schema_problems({}, spec, f"{at}{key}.")
        elif key not in data and isinstance(spec, Field) and spec.default is None:
            found.append(f"{at}{key} is required")
    return found


def unknown_key(name: str) -> str:
    """A key the schema doesn't have: one litespec 3 dropped says where what it held goes."""
    if name in REMOVED:
        return (
            f"{name}: litespec 3 dropped it: {REMOVED[name]} ({SETUP} proposes the tables, once, on the base branch; a"
            " branch made before that change merged rebases onto it, and never runs it again)"
        )
    if name == "agent_transport":
        return "agent_transport: remove this setting. External sessions use xsm in tmux."
    if name == "external_agents" or name.startswith("agents."):
        return f"{name}: use claude or codex with model, effort and the provider's profile directory (docs/agents.md)"
    return f"{name}: litespec has no such setting"


def rule_problems(settings: Mapping[str, object], *, person: bool = True) -> list[str]:
    """What the schema alone can't say: settings that need others, with every default filled in.

    What needs a tracker's cards is a person's to hold (`person`): their own file may name the tracker's skill, so the
    repository's file alone, as a pipeline checks it, never fails for it. A status needs nothing: without a tracker, no
    step reads one.
    """
    found: list[str] = []
    version = settings.get("version")
    if isinstance(version, str) and not VERSION.fullmatch(version):
        found.append(f'version is a version, MAJOR.MINOR.PATCH ("3.0.0"), not "{version}"')
    tracker = _table(settings.get("tracker"))
    if tracker.get("skill"):
        found += [
            f"tracker.{key} is required with a tracker (tracker.skill)"
            for key in ("card_line", "spec_card")
            if not tracker.get(key)
        ]
    elif person:
        if _table(settings.get("branches")).get("spec_key") == "card":
            found.append('branches.spec_key "card" needs a tracker (tracker.skill)')
        if _table(settings.get("merge_requests")).get("title_keys") in ("all", "release"):
            found.append("merge_requests.title_keys puts card keys in titles: it needs a tracker (tracker.skill)")
    return found + piece_problems(settings) + role_problems(settings) + reviewer_problems(settings)


def role_problems(settings: Mapping[str, object]) -> list[str]:
    """Only a named executor takes model and effort overrides."""
    found: list[str] = []
    for role, value in _table(settings.get("roles")).items():
        chosen = _table(value)
        if (name := chosen.get("agent")) and name not in PROFILES:
            found.append(f"roles.{role}.agent names {name}, expected claude or codex")
        if not name:
            found += [
                f"roles.{role}.{key} needs roles.{role}.agent: set a provider for this override"
                for key in ("model", "effort")
                if chosen.get(key)
            ]
    return found


def reviewer_problems(settings: Mapping[str, object]) -> list[str]:
    """The reviewers that name an agent the settings don't have, or one twice."""
    found: list[str] = []
    for reviewer, value in _table(settings.get("reviewers")).items():
        names = as_list(value) or []
        found += [
            f"reviewers.{reviewer} names {name}, expected claude or codex" for name in names if name not in PROFILES
        ]
        if len(set(names)) < len(names):
            found.append(f"reviewers.{reviewer} names one twice: each reviews once")
    return found


def piece_problems(settings: Mapping[str, object]) -> list[str]:
    """What a piece turned on needs to run: the screen check, the mocks."""
    found: list[str] = []
    needs = (
        ("screens", ("screenshots",)),
        ("mocks", ("harness", "copy_to", "serve", "url")),
    )
    for table, needed in needs:
        values = _table(settings.get(table))
        if values.get("enabled"):
            found += [f"{table}.{key} is required when {table}.enabled" for key in needed if not values.get(key)]
    screens = _table(settings.get("screens"))
    if screens.get("enabled") and screens.get("command"):
        found += [
            f"screens.{key} is required with screens.command: the matrix it shoots"
            for key in ("languages", "widths")
            if not screens.get(key)
        ]
    if screens.get("enabled") and not _table(settings.get("commands")).get("run"):
        found.append("commands.run is required when screens.enabled: the screen check runs the app")
    if _table(settings.get("mocks")).get("enabled") and not screens.get("enabled"):
        found.append("mocks.enabled needs screens.enabled: a mock's shots are taken and kept as the screen check's")
    return found


def migrated_tracker(tracker: Mapping[str, object]) -> dict[str, object]:
    """The tracker settings of litespec 2 (its roles and three options) as litespec 3's tables.

    Each role's status goes under the moment whose step moved a card there, and under the step that waited for it. A
    step's own moments' statuses pass its entry check by themselves, so `requires` holds only what a person moves a
    card to. What had no status is left out, as is `on.closed` when `/release` took the card to *releasing*.
    """
    roles = _table(tracker.get("roles"))

    def status(role: object) -> str:
        found = roles.get(role) if isinstance(role, str) else None
        return found if isinstance(found, str) else ""

    def listed(*found: str) -> list[str]:
        return list(dict.fromkeys(item for item in found if item))

    on = {
        "plan_committed": status("refining"),
        "build_started": status("developing"),
        "review_opened": status("ready_for_review"),
        "closed": "" if tracker.get("release_takes_releasing") else status("releasing"),
        "release_opened": status("releasing"),
        "released": status("done"),
        "fix_started": status("developing"),
        "fix_closed": status(tracker.get("fix_closes_to", "done")),
    }
    requires = {
        "build": listed(status("ready_to_build")),
        "code_review": listed(status("reviewing"), status("releasing")),
        "close": listed(status("reviewing")),
        "fix": listed(status("ready_to_build")) if tracker.get("fix_waits_for_ready") else [],
        "release": listed(status("reviewing")),
    }
    return {
        "subtask_done": status("done") if tracker.get("subtasks") else "",
        "on": {moment: found for moment, found in on.items() if found},
        "requires": {step: found for step, found in requires.items() if found},
    }


def migration(committed: Mapping[str, object]) -> str:
    """What `--migrate` prints: the tables to write in place of litespec 2's tracker keys, as TOML, and what to drop."""
    tracker = _table(committed.get("tracker"))
    old = [
        key for key in ("roles", "release_takes_releasing", "fix_closes_to", "fix_waits_for_ready") if key in tracker
    ]
    if not old:
        return "# Nothing to migrate: [tracker] holds none of litespec 2's keys.\n"
    new = migrated_tracker(tracker)
    lines = [
        f"# litespec 3's tracker settings, made of litespec 2's. In [tracker], drop: {', '.join(old)}.",
        "# A moment left out is a move litespec never makes; a step left out of [tracker.requires] never waits.",
        "",
    ]
    if new["subtask_done"]:
        lines += ["[tracker]", f"subtask_done = {json.dumps(new['subtask_done'], ensure_ascii=False)}", ""]
    for table in ("on", "requires"):
        lines.append(f"[tracker.{table}]")
        lines += [f"{key} = {json.dumps(value, ensure_ascii=False)}" for key, value in _table(new[table]).items()]
        lines.append("")
    if tracker.get("fix_waits_for_ready"):
        lines.append(
            "# No equivalent: /fix no longer moves a card that isn't ready to the first status; it asks, as /4-build."
        )
    return "\n".join(lines).rstrip("\n") + "\n"


def step_problems(commands: Mapping[str, object]) -> list[str]:
    """next_phase's keys are litespec's steps, or `default`; its values, commands."""
    steps = STEPS
    found = [
        f'next_phase."{step}": litespec has no such step ({", ".join(sorted(steps))}, or {DEFAULT_STEP})'
        for step in commands
        if step != DEFAULT_STEP and step not in steps
    ]
    found += [
        f'next_phase."{step}" is a command (a string)' for step, value in commands.items() if not isinstance(value, str)
    ]
    return found


def problems(
    committed: Mapping[str, object], local: Mapping[str, object] | None = None, *, person: bool = True
) -> list[str]:
    """Everything wrong with the two files, each line naming its file.

    `person`: they are read for a person, whose settings these are even without a file of their own (a step), rather
    than as the repository's alone (a pipeline). Only then does what needs a tracker's cards count.
    """
    found = [f"{SETTINGS}: {line}" for line in schema_problems({k: v for k, v in committed.items() if k != LOCAL_ONLY})]
    codex = _table(_table(committed.get("agents")).get("codex"))
    if "LITESPEC_WRITABLE" in _table(codex.get("env")):
        found.append(f"{SETTINGS}: move agents.codex.env.LITESPEC_WRITABLE to {LOCAL} (gitignored)")
    if LOCAL_ONLY in committed:
        found.append(f"{SETTINGS}: [{LOCAL_ONLY}] is a person's, in {LOCAL} (gitignored)")
    if local is not None:
        own = {k: v for k, v in local.items() if k != LOCAL_ONLY}
        found += [f"{LOCAL}: {line}" for line in schema_problems(own) if not line.endswith(" is required")]
        found += [f"{LOCAL}: {line}" for line in step_problems(_table(local.get(LOCAL_ONLY)))]
        found += [f"{LOCAL}: {key} is the repository's, in {SETTINGS}" for key in REPOSITORY_ONLY if key in local]
    if not found:
        own_rules = rule_problems(resolved(committed), person=person and local is None)
        found += [f"{SETTINGS}: {line}" for line in own_rules]
        if local is not None:
            found += [
                f"{LOCAL}, laid over {SETTINGS}: {line}"
                for line in rule_problems(resolved(committed, local), person=person)
                if line not in own_rules
            ]
    return found


def resolved(committed: Mapping[str, object], local: Mapping[str, object] | None = None) -> dict[str, object]:
    """What the steps read: the person's file over the repository's, every default filled in."""
    merged = laid_over(committed, local or {})
    return with_defaults(merged)


def without_litespec(cwd: Path, environ: Mapping[str, str]) -> dict[str, object]:
    """What stands for the settings where a repository has none: the defaults, and the person's agents and reviewers.

    What has no default (the base branch, the checks) isn't there.
    """
    root = root_of(cwd)
    instructions = next((name for name in INSTRUCTIONS if (root / name).is_file()), INSTRUCTIONS[0])
    local_path = local_file(cwd, environ)
    local = {key: value for key, value in read(local_path).items() if key in PERSONS} if local_path else {}
    found = [line for line in schema_problems(local) if not line.endswith(" is required")]
    if not found:
        settings = resolved({"documents": {"instructions": instructions}}, local)
        found = role_problems(settings) + reviewer_problems(settings)
        if not found:
            return settings
    raise SettingsError("\n".join(f"{local_path}: {line}" for line in found))


def load(cwd: Path, environ: Mapping[str, str] | None = None, *, or_defaults: bool = False) -> dict[str, object]:
    """The resolved settings of the repository `cwd` is in; missing or broken ones stop with what to do.

    `or_defaults`: for what also works in a repository without litespec, missing ones don't stop.
    """
    environ = os.environ if environ is None else environ
    root = root_of(cwd)
    path = root / SETTINGS
    if not path.is_file():
        if or_defaults and old_settings(root) is None:
            return without_litespec(cwd, environ)
        raise SettingsError(missing_settings(root))
    if old_locals := old_local_problems(cwd, environ):
        raise SettingsError("\n".join(old_locals))
    committed = read(path)
    local_path = local_file(cwd, environ)
    local = read(local_path) if local_path else None
    if found := problems(committed, local):
        raise SettingsError("\n".join(found))
    return resolved(committed, local)


def value_at(settings: Mapping[str, object], key: str) -> object:
    """A dotted key's value (`tracker.on.closed`); an unknown key stops."""
    value: object = settings
    for part in key.split("."):
        table = as_table(value)
        if table is None or part not in table:
            raise SettingsError(f"litespec has no setting {key}")
        value = table[part]
    return value


def main(argv: list[str], cwd: Path, environ: Mapping[str, str]) -> str:
    if argv[:1] == ["--migrate"]:
        path = Path(argv[1]) if len(argv) > 1 else root_of(cwd) / SETTINGS
        if not path.is_file():
            raise SettingsError(f"--migrate: no {path}" if len(argv) > 1 else missing_settings(root_of(cwd)))
        return migration(read(path)).rstrip("\n")
    or_defaults = argv[:1] == ["--or-defaults"]
    argv = argv[1:] if or_defaults else argv
    settings = load(cwd, environ, or_defaults=or_defaults)
    return json.dumps(value_at(settings, argv[0]) if argv else settings, indent=2, ensure_ascii=False)


if __name__ == "__main__":
    try:
        sys.stdout.write(main(sys.argv[1:], Path.cwd(), os.environ) + "\n")
    except SettingsError as error:
        sys.stderr.write(f"settings.py: {error}\n")
        sys.exit(1)
