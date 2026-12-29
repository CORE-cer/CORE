#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.11"
# dependencies = []
# ///
"""Check closure at the requested Git tip with full history.

Validate the phase records and final close commit of a feature or recorded fix.
Unrelated branches and fixes outside LiteSpec have no record to close. The base
defaults to the fetched project base when available. Pass --base explicitly
when running without settings.py.
"""

# ruff: noqa: S603, S607  (runs git from PATH, as a developer does, with arguments this script builds)

from __future__ import annotations

import argparse
import re
import subprocess
import sys
from pathlib import Path

import phase_records
import record_header

SPEC_BRANCH = re.compile(r"feature/(\d{3}|[A-Z][A-Z0-9]*-\d+)-")
"""A spec's branch, `feature/<KEY>-name`: its key a number of three digits (`feature/021-access`) or its card's
(`feature/ABC-123-access`), as the settings' `branches.spec_key` says (`/2-spec`)."""
FOLDER_KEY = re.compile(r"feature/([1-9]\d{3,}|[a-z][a-z0-9]*-\d+)-")
"""A key that is a spec's only when its folder is there: a number past 999 (`feature/1000-access`) or a card's key in
lower case (`feature/abc-123-access`). `feature/2025-q4-dashboard` and `feature/step-2-of-x` read the same, and are no
spec's."""
FIX_CLOSED = re.compile(r"closed \d{4}-\d{2}-\d{2}")
"""How a fix record's header's **Status** says its fix is closed (`/fix#close`)."""
CARD_KEY = re.compile(r"^[A-Za-z][A-Za-z0-9]*-\d+-")
"""A card's key at the start of a fix's slug (`ABC-123-tracker`), which a record's **Branch** must carry too."""
SPEC_BUILT = re.compile(r"Built\b")
"""How a spec's header's **Status** says it is closed (`/7-close#status`)."""
SHALLOW = (
    "(this clone is shallow: the gate needs the branch's whole history, a full clone:"
    " GitLab's GIT_DEPTH 0, GitHub's fetch-depth: 0)"
)
MERGED_BASE = "; if the base was merged into the branch, rebase it on the base instead (a merge counts as a change)"


def step(name: str) -> str:
    """Both hosts can close a branch."""
    return f"/litespec:{name} or $litespec:{name}"


def say(message: str) -> None:
    """A line for the job's log."""
    sys.stderr.write(message + "\n")


def git(*args: str) -> str:
    """A git command's output; a failure fails the gate with git's message (and the cause, in a shallow clone)."""
    done = subprocess.run(["git", *args], check=False, capture_output=True, text=True)
    if done.returncode:
        hint = f" {SHALLOW}" if shallow() else ""
        sys.exit(f"git {' '.join(args)} failed: {done.stderr.strip()}{hint}")
    return done.stdout.strip()


def ere(text: str) -> str:
    """Text matched literally in a git --grep -E pattern (POSIX extended), a slug like `c++-x` included."""
    return "".join(f"\\{char}" if char in ".[]()*+?{}|^$\\" else char for char in text)


def show(tip: str, path: str) -> str | None:
    """A file's text at the tip, or None when it isn't there."""
    done = subprocess.run(["git", "show", f"{tip}:{path}"], check=False, capture_output=True, text=True)
    return done.stdout if done.returncode == 0 else None


def files_at(tip: str, folder: str) -> list[str]:
    """The files under a folder at the tip."""
    return git("ls-tree", "-rz", "--name-only", tip, "--", folder).split("\0")[:-1]


def changed(tip: str, base: str | None, folder: str) -> set[str] | None:
    """The files under a folder the branch changed since it left the base; None without a base (every one counts)."""
    if base is None:
        return None
    return set(git("diff", "-z", "--name-only", f"{base}...{tip}", "--", folder).split("\0")[:-1])


def shallow() -> bool:
    done = subprocess.run(["git", "rev-parse", "--is-shallow-repository"], check=False, capture_output=True, text=True)
    return done.stdout.strip() == "true"


def spec_number(branch: str) -> str | None:
    """The key of the spec a branch carries (its card's, `ABC-123`), or None for any other branch.

    A fix's branch, the base and a close's own carry none.
    """
    found = SPEC_BRANCH.match(branch)
    return found.group(1) if found else None


def folder_key(branch: str, tip: str = "HEAD") -> str | None:
    """The key of a spec whose branch only reads like one (`FOLDER_KEY`), as its folder spells it; else None."""
    found = FOLDER_KEY.match(branch)
    if not found:
        return None
    folder = re.compile(rf"specs/({re.escape(found.group(1))})-[^/]+/spec\.md", re.IGNORECASE)
    keys = [match.group(1) for path in files_at(tip, "specs") if (match := folder.fullmatch(path))]
    return keys[0] if keys else None


def last_close(what: str, tip: str = "HEAD", base: str | None = None) -> tuple[str | None, int]:
    """The last `docs: close <what>` (or `… again`) commit at the tip, if any, and how many commits came after it.

    With a base, only the branch's own commits since it left the base count, so an older branch's close of the same
    name, merged before, never does.
    """
    commits = f"{base}..{tip}" if base else tip
    subject = f"^docs: close {ere(what)}( again)?(:|$)"
    matches = git("log", "--format=%H %s", "-E", "--grep", subject, commits)
    close = next(
        (sha for sha, title in (line.split(" ", 1) for line in matches.splitlines()) if re.match(subject, title)), None
    )
    return close, int(git("rev-list", "--count", f"{close}..{tip}")) if close else 0


def no_close(message: str) -> str:
    """A missing close's message, with the likely cause when the clone holds only part of the history."""
    if shallow():
        return f"{message} {SHALLOW}"
    return message


def spec_gap(number: str, spec: str | None, close: str | None, after: int) -> str | None:
    """What keeps a spec's branch from merging, or None.

    `/7-close` must have run (the spec says Built, in a commit `docs: close spec <KEY>`) and be the branch's last
    commit, as its skill leaves it.
    """
    if spec is None:
        return f"no specs/{number}-*/spec.md on this branch"
    if close is None:
        return no_close(f"no `docs: close spec {number}` commit: run {step('7-close')} before the merge")
    if not SPEC_BUILT.match(record_header.fields(spec).get("Status", "")):
        return f"spec {number} is not Built: run {step('7-close')} before the merge"
    if after:
        s = "" if after == 1 else "s"
        again = f"run {step('7-close')} again before the merge"
        return f"{after} commit{s} came after the last close of spec {number}: {again}{MERGED_BASE}"
    return None


def spec_gap_here(number: str, tip: str = "HEAD", base: str | None = None, branch: str | None = None) -> str | None:
    """`spec_gap` of the repository in the working folder, read at the tip."""
    folder = re.compile(rf"specs/{re.escape(number)}-[^/]+/spec\.md")
    specs = sorted(path for path in files_at(tip, "specs") if folder.fullmatch(path))
    if len(specs) > 1:
        return f"ambiguous spec {number}: {', '.join(specs)}"
    spec = show(tip, specs[0]) if specs else None
    gap = spec_gap(number, spec, *last_close(f"spec {number}", tip, base))
    if gap:
        return gap
    directory = specs[0].removesuffix("/spec.md")
    expected = "feature/" + directory.removeprefix("specs/")
    # A lowercase tracker key can refer to an uppercase card folder. The slug and header must be exact.
    source = branch or expected
    suffix = expected.removeprefix(f"feature/{number}-")
    if source not in (expected, f"feature/{number.lower()}-{suffix}") or record_header.branch(spec or "") != source:
        return f"{specs[0]}: folder, **Branch** and source branch must agree ({source})"
    files = {"spec.md": spec or ""}
    for name in phase_records.FILES[1:]:
        files[name] = show(tip, f"{directory}/{name}") or ""
    issues = phase_records.feature_gaps(files, "close", say)
    return "\n".join(f"{directory}: {issue}" for issue in issues) or None


def fix_gap(slug: str, record: str, text: str | None, close: str | None, after: int) -> str | None:
    """What keeps a fix's branch from merging, or None, held as a spec's is.

    Its record, when it has one, must say closed (`, closed YYYY-MM-DD` in the header's **Status**, where a close
    writes it; a Status in the body is never read), in a commit `docs: close fix <slug>` that is the branch's last,
    as `/fix` or `/6-code-review` leaves it. `record` is the record's path, for the message; `text` its content. A fix
    with no record (one made on its own, outside `/1-grill`) has nothing to close.
    """
    if text is None:
        return None
    if close is None:
        return no_close(f"no `docs: close fix {slug}` commit: close {record} before the merge")
    if not FIX_CLOSED.search(record_header.fields(text).get("Status", "")):
        return f"{record} does not say closed with a date: close it before the merge"
    if after:
        s = "" if after == 1 else "s"
        return (
            f"{after} commit{s} came after the last close of fix {slug}: close it again before the merge{MERGED_BASE}"
        )
    return None


def fix_gap_here(branch: str, tip: str = "HEAD", base: str | None = None) -> str | None:
    """`fix_gap` of the newest record whose header names this branch, read at the tip, if there is one.

    With a base, only the records the branch changed count, so a record of an older branch of the same name, or one
    out of shape on another branch, never does. A record that counts and whose header names no branch stops the gate:
    it can't be told whether it is this branch's.
    """
    slug = branch.removeprefix("fix/")
    mine = changed(tip, base, "specs/changes")
    short = CARD_KEY.sub("", slug)
    keyless: str | None = None
    records = sorted((path for path in files_at(tip, "specs/changes") if path.endswith(".md")), reverse=True)
    unmatched: list[str] = []
    for path in records:
        if mine is not None and path not in mine:
            continue
        text = show(tip, path) or ""
        named = record_header.branch(text)
        if named is None:
            return f"{path}: its header names no **Branch** (record_header.py): put it in shape"
        if named == branch:
            gap = fix_gap(slug, path, text, *last_close(f"fix {slug}", tip, base))
            if gap:
                return gap
            issues = phase_records.fix_gaps(text, "close", say)
            return "\n".join(f"{path}: {issue}" for issue in issues) or None
        if short != slug and named == f"fix/{short}" and keyless is None:
            keyless = path
        unmatched.append(path)
    if mine is not None and keyless is not None:
        return (
            f"{keyless}: its header's **Branch** lacks the card's key: it must be `{branch}`, this branch's exact name"
        )
    if mine is not None and unmatched:
        return f"No changed fix record names `{branch}`. Check **Branch** in {', '.join(unmatched)} or the --base."
    return None


def check(branch: str, tip: str = "HEAD", base: str | None = None) -> None:
    """A spec's branch must be closed before its merge, and a fix's when it has a record; any other branch passes."""
    number = spec_number(branch) or folder_key(branch, tip)
    if number is not None:
        gap = spec_gap_here(number, tip, base, branch)
        what = f"Spec {number} is closed: its close is the last commit of {branch}."
    elif branch.startswith("fix/"):
        gap = fix_gap_here(branch, tip, base)
        what = f"{branch} has no record, or its record says closed."
    else:
        say(f"{branch} is neither a spec's nor a fix's branch: nothing to close.")
        return
    if gap:
        sys.exit(gap)
    say(what)


def main(argv: list[str]) -> None:
    parser = argparse.ArgumentParser(prog="work_closed.py", description="litespec's close gate.")
    parser.add_argument("branch", help="the branch's name (a merge request's source branch, not the merge's)")
    parser.add_argument(
        "--tip",
        default="HEAD",
        help="the branch's last commit, when the pipeline checks out a merge of it instead",
    )
    parser.add_argument(
        "--base",
        help="the branch it goes into (origin/main): only its own commits and records count; by default origin/ and"
        " the settings' branches.base, when the repository has them and the checkout has fetched it",
    )
    args = parser.parse_args(argv)
    check(args.branch, args.tip, args.base or settings_base(Path.cwd()))


def settings_base(root: Path) -> str | None:
    """`origin/<branches.base>` from the repository's settings, when the checkout has it; None otherwise.

    Only the committed file: the pipeline has no person's. None, and the gate counts every commit as without a base,
    when `settings.py` can't be imported here (not beside this script, or a Python older than it needs), when the
    settings can't be read (litespec's check reports that, not the gate), or when `origin/<base>` isn't fetched (a
    branch pipeline fetches only its own branch): a base the gate can't resolve would fail it.
    """
    try:
        import settings as litespec_settings  # noqa: PLC0415  (lazy: the gate runs without it, on an older Python)
    except (ImportError, SyntaxError):
        return None
    try:
        branches = litespec_settings.as_table(litespec_settings.read(root / litespec_settings.SETTINGS).get("branches"))
    except (OSError, litespec_settings.SettingsError):
        return None
    base = branches.get("base") if branches else None
    if not isinstance(base, str) or not base:
        return None
    ref = f"origin/{base}"
    found = subprocess.run(
        ["git", "rev-parse", "--verify", "--quiet", f"{ref}^{{commit}}"], cwd=root, capture_output=True, check=False
    )
    return ref if found.returncode == 0 else None


if __name__ == "__main__":
    main(sys.argv[1:])
