---
name: github-cards
description: Read, make, move and comment on CORE's cards, the repository's GitHub issues on the CORE board (github.com/orgs/CORE-cer/projects/3). The tracker's skill of litespec's steps (`tracker.skill`); use it too when the user asks what is on the board, for a card's status, or to file or move a card.
---

# CORE's cards

A card is an issue of `CORE-cer/CORE`; its status is its column on the board,
[github.com/orgs/CORE-cer/projects/3](https://github.com/orgs/CORE-cer/projects/3): Backlog, Ready, In Progress,
In Review, Done. An open issue that isn't on the board has no status yet.

**A card's key is `CORE-<issue number>`**: `CORE-184` is issue #184. litespec's close gate reads a card's key as
letters, a dash and a number, and an issue has only the number, so branches, spec folders and card lines carry
`CORE-184`, and GitHub's own text (a pull request's `Closes #184`) carries `#184`.

Every operation is one command of `cards.py`, beside this file, run from the repository's root:

```sh
uv run --script .claude/skills/github-cards/cards.py <command>
```

| To | Command | It prints |
|---|---|---|
| Read a card | `show CORE-184` | JSON: `key`, `title`, `status`, `type`, `state`, `url`, `body` |
| List the open cards | `list`, or `list --status "Ready"` | a line per card: key, status, type, title |
| Make a card | `create --title "<title>" --body-file <file> --type Feature` | its key, column and URL |
| Move a card | `move CORE-184 "In Progress"` | `CORE-184: Ready -> In Progress` |
| Comment on a card | `comment CORE-184 --body-file <file>` | the comment's URL |
| See the columns | `statuses` | the columns, in order |

- **A status** is a column's name; case doesn't matter. `show` gives `"status": null` for a card that isn't on the
  board: pass litespec's `card_move.py` an empty status for it. `move` puts such a card on the board first.
- **A type** is one of the organization's issue types: `Feature`, `Bug`, `Task`.
- **A new card** starts in the first column, Backlog.
- **An attachment** is a comment with the file's link at the commit the step names
  (`https://github.com/CORE-cer/CORE/blob/<commit sha>/<path>`), posted after the push: issues hold no files, and a
  commit's link keeps that version after later commits and the branch's deletion.
- **Subtasks** aren't used (`tracker.subtasks` is off).
- **Done is GitHub's move**: a merged pull request whose body says `Closes #<number>` closes the issue, and the board
  moves a closed issue to Done. Don't move a card to Done by hand: the board would close its issue before the merge.

`cards.py` works through `gh`, as the person who runs it. When it says the token lacks a scope, the person runs
`gh auth refresh -s project`; never work around it with another tool.
