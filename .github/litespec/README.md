# litespec's pipeline scripts (copied)

These are litespec's own scripts, copied unchanged from litespec v3.0.0 (`scripts/` in
github.com/nicobuzeta/litespec at tag `v3.0.0`), for `.github/workflows/litespec.yaml` to run:

- `work_closed.py`: the close gate (a spec's or fix's branch merges only once it is closed);
- `litespec_check.py`: the check of `.claude/litespec.toml`, `.claude/litespec.md` and the spec headers;
- `settings.py`, `record_header.py`: what those two import.

Don't edit them here: a change belongs in litespec.

**TODO:** they are copied only because litespec's repository is private, so this public repository's pipeline can't
clone it. Once litespec is public, delete this folder and have the workflow clone litespec at the settings' version
instead (`git clone -q --depth 1 --branch v<version> https://github.com/nicobuzeta/litespec litespec`), as litespec's
rules template describes. Until then, when `version` in `.claude/litespec.toml` moves, copy the new version's scripts here.
