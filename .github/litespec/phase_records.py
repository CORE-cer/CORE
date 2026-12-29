"""Check the records left by a phase, from either the worktree or a Git snapshot."""

# ruff: noqa: INP001 (modules beside the scripts)
from __future__ import annotations

import re
from collections.abc import Callable, Mapping
from pathlib import Path

import record_header

FEATURE = ("spec", "plan", "build", "converge", "code-review", "close")
PHASES = (*FEATURE, "fix")
FILES = ("spec.md", "reviews.md", "plan.md", "tasks.md")
TASK = re.compile(r"^- \[([ xX])\] (T\d+)\b[ \t]+(.+)$", re.MULTILINE)
FIX_LINE = re.compile(r"^- (F\d+(?: \([^\n]+?\))?):", re.MULTILINE)
RESULT = re.compile(r"^(approved|skipped by the user)\b", re.IGNORECASE)
SETTLED = re.compile(r"^(passed|not needed|skipped by the user)\b")


def prose(text: str) -> str:
    """Ignore instructions and examples inside comments and fenced blocks."""
    return re.sub(r"(?ms)<!--.*?-->|^(```|~~~)[^\n]*\n.*?^\1[ \t]*$", "", text)


def sections(text: str, level: int = 2) -> dict[str, str]:
    parts = re.split(rf"(?m)^{'#' * level}[ \t]+(.+)$", text)
    result: dict[str, str] = {}
    for name, body in zip(parts[1::2], parts[2::2], strict=True):
        key = name.strip()
        result[key] = f"{result.get(key, '')}\n{body}".strip()
    return result


def outstanding(gaps: list[str], record: Mapping[str, str], report: Callable[[str], None] | None) -> list[str]:
    """One risk may be reported by several reviewers and by a check in the same record."""
    pending = dict.fromkeys(gaps)
    for line in record.get("User exceptions", "").splitlines():
        if not line.startswith("- User accepted: "):
            continue
        decision = line.removeprefix("- User accepted: ")
        # Match the full finding before reading the reason. Either may contain arrows.
        match = max((gap for gap in pending if decision.startswith(f"{gap} → ")), key=len, default="")
        reason = decision.removeprefix(f"{match} → ").strip()
        if match and reason and not reason.startswith(("[", "<")):
            del pending[match]
            if report:
                report(f"User accepted: {decision}")
        elif report:
            report(f"Recorded exception (unmatched): {decision}")
    return list(pending)


def last(text: str, label: str) -> str:
    return next(
        (
            line.removeprefix(f"- {label}:").strip()
            for line in reversed(text.splitlines())
            if line.startswith(f"- {label}:")
        ),
        "",
    )


def finding(message: str, outcome: str) -> str:
    """A change to a failed outcome needs a fresh decision."""
    return f"{message}: {outcome}" if outcome else message


def result_gaps(record: str, missing: str) -> list[str]:
    """Preserve an open verdict. Only the coordinator's recorded decisions can settle its risks."""
    latest = re.split(r"(?m)^- Round \d+:", record)[-1]
    result = last(latest, "Result")
    risks = re.findall(r"(?m)^- Open: (\S.*)$", latest)
    if risks and re.fullmatch(r"open(?: \d{4}-\d{2}-\d{2})?", result):
        return risks
    if risks or not RESULT.match(result):
        return [finding(missing, result), *risks]
    return []


def review_gaps(record: str, phase: str, prefix: str = "") -> list[str]:
    """An optional review needs an explicit decision. An earlier result cannot cover a new request."""
    decision = last(record, "Decision")
    if not re.match(r"(run|skip)\s+[^\s|]", decision):
        return [finding(f"{prefix}record '- Decision: run' or '- Decision: skip' with the triage and reason", decision)]
    if phase in ("code-review", "close") and decision.startswith("run"):
        missing = f"{prefix}missing code review Result after the latest decision ({decision})"
        return result_gaps(record.rsplit("- Decision:", 1)[-1], missing)
    return []


def check_results(text: str, phase: str, *, mixed: bool = False) -> tuple[list[str], dict[tuple[str, str], str]]:
    results: dict[tuple[str, str], str] = {}
    positions: dict[tuple[str, str], int] = {}
    gaps: list[str] = []
    for index, line in enumerate(text.splitlines()):
        match = re.fullmatch(r"- ([\w-]+) \(([^,\n]+), [\d-]+\): (.+)", line)
        if not match:
            # Standalone fixes mix check entries with other evidence under Result.
            if (not mixed and re.match(r"^\s*(?:[-*+]|\d+[.)])\s", line)) or re.match(r"^- .+ \(.+, [\d-]+\):", line):
                gaps.append(f"unrecognized check: {line}")
            continue
        name, scope, outcome = match.groups()
        results[name, scope] = outcome
        positions[name, scope] = index
    for (name, scope), outcome in results.items():
        if phase == "build" and not scope.startswith("US"):
            continue
        if phase in ("converge", "fix") and scope == "code-review":
            continue
        later = positions.get((name, "converge"), -1) > positions[name, scope]
        if outcome.startswith("left for converge") and (phase == "build" or (scope.startswith("US") and later)):
            continue
        if not SETTLED.match(outcome):
            gaps.append(f"{name} ({scope}) unresolved: {outcome}")
    return gaps, results


def demo_ready(demo: str, phase: str) -> bool:
    if "not run: needs a yes" in demo:
        return phase == "build" and demo.startswith(("passed ", "not run: needs a yes"))
    return demo.startswith("passed ")


def decision_gaps(evidence: Mapping[str, str]) -> list[str]:
    gaps: list[str] = []
    for heading in ("Questions", "Technical choices"):
        text = re.sub(r"\n[ \t]+(?=\S)", " ", evidence.get(heading, ""))
        for line in text.splitlines():
            if re.match(r"^- Q\d+\b", line) and not re.search(r"→ (answered|checked)\b", line):
                gaps.append(f"reviews.md: unanswered {line[2:]}")
            if "[ask]" in line and line.startswith("- ") and not re.search(r"→ (confirmed|overruled)\b", line):
                gaps.append(f"reviews.md: unconfirmed {line[2:]}")
    return gaps


def screen_results(build: str, tasks: Mapping[str, str]) -> dict[str, str]:
    """A story-only entry is unambiguous when the story has just one screen task."""
    screens: dict[str, str] = {}
    for title, body in tasks.items():
        keys = [key for _, key, action in TASK.findall(body) if "/screen-check" in action]
        if not keys:
            continue
        story = re.escape(title.split(".")[0])
        for key, outcome in re.findall(rf"(?m)^- Screen check {story}(?: (T\d+))? \([^)]+\): (.+)$", build):
            if key in keys or (not key and len(keys) == 1):
                screens[key or keys[0]] = outcome
    return screens


def story_gaps(groups: Mapping[str, str], evidence: Mapping[str, str], spec: str, phase: str) -> list[str]:
    gaps: list[str] = []
    for story in re.findall(r"(?m)^### (US\d+)\b", spec):
        keys = [
            key for title, body in groups.items() if title.split(".")[0] == story for _, key, _ in TASK.findall(body)
        ]
        if groups and not keys:
            gaps.append(f"tasks.md: missing tasks for {story}")
        if phase == "plan" or (keys and all(last(evidence.get("Parked", ""), key) for key in keys)):
            continue
        demos = re.findall(rf"(?m)^- {story} \([\d-]+\): (.+)$", evidence.get("Demos", ""))
        demo = demos[-1] if demos else ""
        if not demo_ready(demo, phase):
            gaps.append(finding(f"reviews.md: missing demo for {story} with passing project checks", demo))
    return gaps


def task_gaps(tasks: str, build: str, spec: str, phase: str) -> list[str]:
    evidence = sections(build, 3)
    groups = sections(tasks)
    gaps = story_gaps(groups, evidence, spec, phase)
    grouped = sum(len(TASK.findall(body)) for body in groups.values())
    boxes = re.findall(r"(?m)^[ \t]*(?:[-*+]|\d+[.)])\s+\[.?\]", tasks)
    if (tasks and not groups) or grouped != len(boxes):
        gaps.append("tasks.md: use '- [ ] T001 description' or '- [X] T001 description'")
    if phase == "plan":
        return gaps
    issues, results = check_results(evidence.get("Checks", ""), phase)
    gaps.extend(issues)
    if phase != "build":
        gaps.extend(decision_gaps(evidence))
    screens = screen_results(build, groups)
    for title, body in groups.items():
        for task in TASK.finditer(body):
            issue = task_gap(task, title.split(".")[0], evidence, results, phase, spec, screens)
            if issue:
                gaps.append(issue)
    return gaps


def task_gap(
    task: re.Match[str],
    story: str,
    evidence: Mapping[str, str],
    results: Mapping[tuple[str, str], str],
    phase: str,
    spec: str,
    screens: Mapping[str, str],
) -> str | None:
    mark, key, action = task.groups()
    if last(evidence.get("Parked", ""), key):
        settled = phase != "close" or re.search(rf"\b{key}\b", sections(spec).get("Out of scope", ""))
        return None if settled else f"spec.md: parked {key} missing from Out of scope"
    if check := re.match(r"check: ([\w-]+)", action):
        outcome = results.get((check[1], story), "")
        if not outcome:
            return f"reviews.md: missing {check[1]} result for {story}"
        if outcome.startswith("left for converge"):
            outcome = results.get((check[1], "converge"), "")
            if phase == "build" and not outcome and mark != " ":
                return f"tasks.md: deferred {key} must stay unchecked"
        if not SETTLED.match(outcome):
            # The check itself already blocks progress. One decision covers its unchecked task.
            return None
    elif "/screen-check" in action and not re.search(r"\bverdict ship$", screens.get(key, "")):
        deferred = phase == "build" and key not in screens and re.search(rf"\b{key}\b", evidence.get("Questions", ""))
        gap = finding(f"reviews.md: missing screen check for {key} ({story}) {action}", screens.get(key, ""))
        return None if deferred else gap
    return f"tasks.md: unfinished {key} ({story}) {action}" if mark == " " else None


def plan_gaps(files: Mapping[str, str], build: str, spec: str, phase: str) -> list[str]:
    plan = prose(files.get("plan.md", "")).strip()
    tasks = prose(files.get("tasks.md", "")).strip()
    gaps: list[str] = []
    if not plan:
        gaps.append("plan.md: missing or empty")
    elif not re.match(r"[^\s\[#]", sections(plan).get("Approach", "")):
        gaps.append("plan.md: missing Approach")
    if not tasks:
        gaps.append("tasks.md: missing or empty")
    return gaps + task_gaps(tasks, build, spec, phase)


def feature_gaps(files: Mapping[str, str], phase: str, report: Callable[[str], None] | None = None) -> list[str]:
    """Validate cumulative milestones without touching unrelated or historical specs."""
    spec = prose(files.get("spec.md", ""))
    reviews = prose(files.get("reviews.md", ""))
    record = sections(reviews)
    required = [f"{name}: missing or empty" for name in FILES[:2] if not files.get(name, "").strip()]
    if required:
        return required
    required.extend(f"spec.md: {issue}" for issue in record_header.problems(spec))
    if phase == "close" and not re.match(r"Built\b", record_header.fields(spec).get("Status", "")):
        required.append("spec.md: missing Built status")
    gaps: list[str] = []
    if not re.match(r"[^\s\[]", record_header.fields(spec).get("Input", "")):
        gaps.append("spec.md: missing grill Input")
    if not re.search(r"(?m)^### US\d+\.[ \t]+[^\s\[]", sections(spec).get("Stories", "")):
        gaps.append("spec.md: missing story (### US1. Title)")
    for step, title in (("spec", "spec review"), ("plan", "plan review"), ("converge", "converge")):
        if FEATURE.index(phase) >= FEATURE.index(step):
            gaps.extend(result_gaps(record.get(title, ""), f"reviews.md: missing {title} Result"))
    if phase != "spec":
        gaps.extend(plan_gaps(files, record.get("build", ""), spec, phase))
    if phase in ("converge", "code-review", "close"):
        gaps.extend(final_gaps(record, phase))
    return required + outstanding(gaps, record, report)


def batch_gaps(text: str, ids: list[str], label: str) -> list[str]:
    """Require project checks after the latest fix, even on an already closed feature."""
    gaps: list[str] = []
    for key in ids:
        outcome = last(text, key)
        if not re.match(r"(done|set aside)\b", outcome):
            gaps.append(finding(f"missing Result for {key}", outcome))
    checks = last(FIX_LINE.split(text)[-1], "Checks")
    if not re.match(r"passed\b", checks):
        gaps.append(finding(f"missing passing Checks in {label}", checks))
    return gaps


def final_gaps(record: Mapping[str, str], phase: str) -> list[str]:
    review = record.get("code review", "")
    gaps = review_gaps(review, phase, "reviews.md: ")
    checks = last(record.get("converge", ""), "Checks")
    if not re.match(r"passed\b", checks):
        gaps.append(finding("reviews.md: missing passing project Checks under converge", checks))
    build = record.get("build", "")
    ids = FIX_LINE.findall(build)
    if ids or last(build, "Checks"):
        gaps.extend(batch_gaps(build, ids, "build"))
    threads = last(review.rsplit("- Decision:", 1)[-1], "Threads")
    if phase == "close" and not re.match(r"(handled|none|no merge request)\b", threads):
        gaps.append(finding("reviews.md: missing Threads outcome", threads))
    return gaps


def fix_gaps(text: str, phase: str, report: Callable[[str], None] | None = None) -> list[str]:
    record = sections(prose(text))
    result = record.get("Result", "")
    required = record_header.problems(text)
    gaps = review_gaps(result, phase)
    ids = re.findall(r"(?m)^\d+\. (F\d+)\b", record.get("The batch", ""))
    if not ids:
        gaps.append("missing numbered fixes under The batch")
    gaps.extend(batch_gaps(result, ids, "Result"))
    gaps.extend(check_results(result, phase, mixed=True)[0])
    status = record_header.fields(text).get("Status", "")
    if not re.match(r"(done|partial|abandoned)\b", status):
        required.append("missing fix outcome in Status")
    if phase == "close" and not re.search(r"closed \d{4}-\d{2}-\d{2}", status):
        required.append("missing dated close in Status")
    return required + outstanding(gaps, record, report)


def worktree_gaps(path: Path, phase: str, report: Callable[[str], None] | None = None) -> list[str]:
    if not path.exists():
        return ["record does not exist"]
    if path.is_file():
        if phase not in ("fix", "code-review", "close"):
            return [f"{phase} needs a spec directory"]
        return fix_gaps(path.read_text(), phase, report)
    if phase == "fix":
        return ["fix needs a fix record"]
    needed = FILES[:2] if phase == "spec" else FILES
    files = {name: (path / name).read_text() for name in needed if (path / name).is_file()}
    return feature_gaps(files, phase, report)
