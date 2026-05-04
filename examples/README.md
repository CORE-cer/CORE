# pycer-examples

Usage examples for [pycer](https://pypi.org/project/pycer/) — Python bindings for the CORE Complex Event Recognition Engine.

## Quick Start

```bash
# Install dependencies
uv sync

# Run an example
uv run python examples/basics/01_hello_pycer.py
```

## Examples

- `examples/basics/` — Core API: streams, events, offline queries
- `examples/offline_queries/` — Offline mode with CSV data
- `examples/online_mode/` — Online server/client with callbacks

## Requirements

- Python >= 3.13
- `pycer` (installed automatically via `uv sync`)
