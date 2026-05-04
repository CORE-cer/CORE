# Online Mode

Examples using `PyOnlineServer`, `PyClient`, and `PyStreamer` with ZMQ networking.

## Scripts

- `01_online_server.py` — Start an online server and connect a single client (hello world for online mode)
- `02_subscribe_callback.py` — Start server, subscribe to query results with a callback, and wait for events
- `03_stream_events.py` — Send events to a running server via `PyStreamer`

## Running

### Single-process demo

```bash
uv run python examples/online_mode/01_online_server.py
```

### Multi-process demo (two terminals)

```bash
# Terminal 1: start server and subscribe
uv run python examples/online_mode/02_subscribe_callback.py

# Terminal 2: send events
uv run python examples/online_mode/03_stream_events.py
```

> **Note:** `03_stream_events.py` must run after `02_subscribe_callback.py` has started.
