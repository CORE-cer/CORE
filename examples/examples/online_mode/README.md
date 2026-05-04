# Online Mode

Examples using `PyOnlineServer`, `PyClient`, and `PyStreamer` with ZMQ networking.

## Running

Run each script in a separate terminal (or background them):

```bash
# Terminal 1: start server and subscribe
uv run python examples/online_mode/02_subscribe_callback.py

# Terminal 2: send events
uv run python examples/online_mode/03_stream_events.py
```
