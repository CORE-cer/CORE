# litespec's pipeline scripts (copied)

These are litespec's own scripts, copied unchanged from litespec 4.0.0 before its release (`scripts/` in
github.com/nicobuzeta/litespec at commit `bc01af71137a853cbbcf0deef42ddb4667e958e8` of `feature/modular-methodology`),
for `.github/workflows/litespec.yaml` to run:

- `work_closed.py`: the close gate (a spec's or fix's branch merges only once it is closed);
- `litespec_check.py`: the check of `.litespec/config.toml`, `.litespec/rules.md` and the spec headers;
- `settings.py`, `record_header.py`, `phase_records.py`, `integrations.py`: what those two import.

Don't edit them here: a change belongs in litespec.

**TODO:** they are copied only because litespec's repository is private, so this public repository's pipeline can't
clone it. Once litespec is public, delete this folder and have the workflow clone litespec at the settings' version
instead (`git clone -q --depth 1 --branch v<version> https://github.com/nicobuzeta/litespec litespec`), as litespec's
rules template describes. Until then, when `version` in `.litespec/config.toml` or the plugin's `ref` in
`.claude/settings.json` moves, copy the new version's scripts here.
