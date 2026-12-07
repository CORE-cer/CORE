#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.11"
# dependencies = []
# ///
"""CORE's cards: the repository's GitHub issues, on the board's Status column.

Run: uv run --script .claude/skills/github-cards/cards.py <command>

  show <key>                                   one card as JSON: key, title, status, type, state, url, body
  list [--status <status>]                     the open cards, one per line: key, status, type, title
  create --title <t> --body-file <f> [--type Bug|Feature|Task]
                                               makes the issue, puts it on the board in the first column, prints its key
  move <key> "<status>"                        moves the card to that column (it is put on the board first if it isn't)
  comment <key> --body-file <f>                adds a comment (an attachment is a comment with the file's link)
  statuses                                     the board's columns, in order

A card's key is `CORE-<issue number>` (`CORE-184` is issue #184): litespec's close gate reads a card's key as letters,
a dash and a number, and an issue has only the number. `#184` and `184` are read too.

It works through `gh`, signed in as the person who runs it; a board needs the token's `project` scope
(`gh auth refresh -s project`). The standard library only.
"""

from __future__ import annotations

import argparse
import json
import re
import subprocess
import sys
from pathlib import Path
from typing import Any

OWNER = "CORE-cer"
REPO = "CORE"
PROJECT = 3
"""The board: github.com/orgs/CORE-cer/projects/3."""
PREFIX = "CORE"
STATUS_FIELD = "Status"

KEY = re.compile(rf"^(?:{PREFIX}-|#)?(\d+)$", re.IGNORECASE)

ISSUE_FIELDS = f"""
  id number title state url body
  issueType {{ name }}
  projectItems(first: 20) {{
    nodes {{
      id
      project {{ number owner {{ ... on Organization {{ login }} ... on User {{ login }} }} }}
      isArchived
      fieldValueByName(name: "{STATUS_FIELD}") {{ ... on ProjectV2ItemFieldSingleSelectValue {{ name }} }}
    }}
  }}
"""


class CardError(Exception):
    """Something the person can act on: said in one line, with no traceback."""


def graphql(query: str, **variables: str | int) -> dict[str, Any]:
    command = ["gh", "api", "graphql", "-f", f"query={query}"]
    for name, value in variables.items():
        command += ["-F" if isinstance(value, int) else "-f", f"{name}={value}"]
    done = subprocess.run(command, capture_output=True, text=True, check=False)
    if done.returncode != 0:
        raise CardError(done.stderr.strip() or done.stdout.strip() or "gh api graphql failed")
    data: dict[str, Any] = json.loads(done.stdout)["data"]
    return data


def number_of(key: str) -> int:
    found = KEY.match(key.strip())
    if not found:
        raise CardError(f"{key!r} is no card's key: {PREFIX}-<issue number>")
    return int(found.group(1))


def key_of(number: int) -> str:
    return f"{PREFIX}-{number}"


def board() -> dict[str, Any]:
    """The board's id, and its Status field's id and options."""
    data = graphql(
        """query($owner: String!, $project: Int!, $field: String!) {
          organization(login: $owner) { projectV2(number: $project) {
            id
            field(name: $field) { ... on ProjectV2SingleSelectField { id options { id name } } }
          } }
        }""",
        owner=OWNER,
        project=PROJECT,
        field=STATUS_FIELD,
    )
    found: dict[str, Any] | None = data["organization"]["projectV2"]
    if not found or not found.get("field"):
        raise CardError(f"no board {OWNER}/projects/{PROJECT} with a {STATUS_FIELD} field")
    return found


def status_of(issue: dict[str, Any]) -> tuple[str | None, str | None]:
    """The card's item on the board and its status; both None off the board, the status None with no column."""
    for item in issue["projectItems"]["nodes"]:
        project = (item or {}).get("project")
        if not project or item.get("isArchived"):
            continue
        if project["number"] == PROJECT and project["owner"].get("login") == OWNER:
            return item["id"], (item.get("fieldValueByName") or {}).get("name")
    return None, None


def issue_of(key: str) -> dict[str, Any]:
    number = number_of(key)
    data = graphql(
        f"""query($owner: String!, $repo: String!, $number: Int!) {{
          repository(owner: $owner, name: $repo) {{ issue(number: $number) {{ {ISSUE_FIELDS} }} }}
        }}""",
        owner=OWNER,
        repo=REPO,
        number=number,
    )
    issue: dict[str, Any] | None = data["repository"]["issue"]
    if not issue:
        raise CardError(f"{key_of(number)}: {OWNER}/{REPO} has no issue #{number} (a pull request is no card)")
    return issue


def card_of(issue: dict[str, Any]) -> dict[str, Any]:
    _, status = status_of(issue)
    return {
        "key": key_of(issue["number"]),
        "title": issue["title"],
        "status": status,
        "type": (issue.get("issueType") or {}).get("name"),
        "state": issue["state"],
        "url": issue["url"],
        "body": issue["body"],
    }


def set_status(issue: dict[str, Any], status: str) -> str:
    """Moves the card, on the board or not yet, and returns the column's own name."""
    found = board()
    options = {option["name"].strip().casefold(): option for option in found["field"]["options"]}
    option = options.get(status.strip().casefold())
    if not option:
        columns = ", ".join(each["name"] for each in found["field"]["options"])
        raise CardError(f"the board has no column {status!r}: {columns}")
    item, _ = status_of(issue)
    if not item:
        added = graphql(
            """mutation($project: ID!, $content: ID!) {
              addProjectV2ItemById(input: {projectId: $project, contentId: $content}) { item { id } }
            }""",
            project=found["id"],
            content=issue["id"],
        )
        item = added["addProjectV2ItemById"]["item"]["id"]
    graphql(
        """mutation($project: ID!, $item: ID!, $field: ID!, $option: String!) {
          updateProjectV2ItemFieldValue(input: {
            projectId: $project, itemId: $item, fieldId: $field, value: {singleSelectOptionId: $option}
          }) { projectV2Item { id } }
        }""",
        project=found["id"],
        item=item,
        field=found["field"]["id"],
        option=option["id"],
    )
    name: str = option["name"]
    return name


def show(args: argparse.Namespace) -> None:
    print(json.dumps(card_of(issue_of(args.key)), indent=2))


def list_cards(args: argparse.Namespace) -> None:
    wanted = args.status.strip().casefold() if args.status else None
    cursor = ""
    while True:
        data = graphql(
            f"""query($owner: String!, $repo: String!, $cursor: String!) {{
              repository(owner: $owner, name: $repo) {{
                issues(states: OPEN, first: 50, after: $cursor, orderBy: {{field: CREATED_AT, direction: DESC}}) {{
                  pageInfo {{ hasNextPage endCursor }}
                  nodes {{ {ISSUE_FIELDS} }}
                }}
              }}
            }}""",
            owner=OWNER,
            repo=REPO,
            cursor=cursor,
        )
        issues = data["repository"]["issues"]
        for issue in issues["nodes"]:
            card = card_of(issue)
            status = card["status"] or "(not on the board)"
            if wanted and status.casefold() != wanted:
                continue
            print(f"{card['key']}\t{status}\t{card['type'] or '-'}\t{card['title']}")
        if not issues["pageInfo"]["hasNextPage"]:
            return
        cursor = issues["pageInfo"]["endCursor"]


def create(args: argparse.Namespace) -> None:
    body = Path(args.body_file).read_text(encoding="utf-8")
    data = graphql(
        """query($owner: String!, $repo: String!) {
          repository(owner: $owner, name: $repo) { id issueTypes(first: 20) { nodes { id name } } }
        }""",
        owner=OWNER,
        repo=REPO,
    )
    repository = data["repository"]
    variables: dict[str, str | int] = {"repo": repository["id"], "title": args.title, "body": body}
    declared, passed = "", ""
    if args.type:
        types = {each["name"].casefold(): each for each in (repository.get("issueTypes") or {}).get("nodes", [])}
        chosen = types.get(args.type.casefold())
        if not chosen:
            raise CardError(f"no issue type {args.type!r}: {', '.join(each['name'] for each in types.values())}")
        variables["type"] = chosen["id"]
        declared, passed = ", $type: ID!", ", issueTypeId: $type"
    made = graphql(
        f"""mutation($repo: ID!, $title: String!, $body: String!{declared}) {{
          createIssue(input: {{repositoryId: $repo, title: $title, body: $body{passed}}}) {{
            issue {{ {ISSUE_FIELDS} }}
          }}
        }}""",
        **variables,
    )
    issue = made["createIssue"]["issue"]
    key = key_of(issue["number"])
    try:
        first = board()["field"]["options"][0]["name"]
        set_status(issue, first)
    except CardError as error:
        # The issue exists: say its key, so a rerun moves it rather than making a second one.
        raise CardError(f"{key} was made ({issue['url']}) but not put on the board: {error}; "
                        f"run `move {key} Backlog` once it is fixed") from error
    print(f"{key}\t{first}\t{issue['url']}")


def move(args: argparse.Namespace) -> None:
    issue = issue_of(args.key)
    _, before = status_of(issue)
    after = set_status(issue, args.status)
    print(f"{key_of(issue['number'])}: {before or '(not on the board)'} -> {after}")


def comment(args: argparse.Namespace) -> None:
    issue = issue_of(args.key)
    body = Path(args.body_file).read_text(encoding="utf-8")
    made = graphql(
        """mutation($subject: ID!, $body: String!) {
          addComment(input: {subjectId: $subject, body: $body}) { commentEdge { node { url } } }
        }""",
        subject=issue["id"],
        body=body,
    )
    print(made["addComment"]["commentEdge"]["node"]["url"])


def statuses(_: argparse.Namespace) -> None:
    for option in board()["field"]["options"]:
        print(option["name"])


def main() -> int:
    parser = argparse.ArgumentParser(description="CORE's cards: GitHub issues on the board's Status column.")
    commands = parser.add_subparsers(dest="command", required=True)

    one = commands.add_parser("show", help="one card as JSON")
    one.add_argument("key")
    one.set_defaults(run=show)

    many = commands.add_parser("list", help="the open cards")
    many.add_argument("--status")
    many.set_defaults(run=list_cards)

    new = commands.add_parser("create", help="make a card")
    new.add_argument("--title", required=True)
    new.add_argument("--body-file", required=True)
    new.add_argument("--type")
    new.set_defaults(run=create)

    moved = commands.add_parser("move", help="move a card to a column")
    moved.add_argument("key")
    moved.add_argument("status")
    moved.set_defaults(run=move)

    said = commands.add_parser("comment", help="comment on a card")
    said.add_argument("key")
    said.add_argument("--body-file", required=True)
    said.set_defaults(run=comment)

    columns = commands.add_parser("statuses", help="the board's columns")
    columns.set_defaults(run=statuses)

    args = parser.parse_args()
    try:
        args.run(args)
    except CardError as error:
        print(f"cards: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
