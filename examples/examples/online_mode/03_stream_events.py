"""Send events to an online server using PyStreamer."""

import time

import pycer

# Stream declaration must match what the server declared.
# This example assumes a server is already listening on port 5001.
try:
    with pycer.PyStreamer("tcp://localhost", 5001) as streamer:
        # Stream id 0 (first declared stream)
        stream_id = 0

        events = [
            pycer.PyEvent(0, [pycer.PyStringValue("AAPL"), pycer.PyDoubleValue(150.0)]),
            pycer.PyEvent(0, [pycer.PyStringValue("AAPL"), pycer.PyDoubleValue(151.0)]),
            pycer.PyEvent(0, [pycer.PyStringValue("GOOG"), pycer.PyDoubleValue(2800.0)]),
        ]

        for event in events:
            streamer.send_stream(stream_id, event)
            print(f"Sent event: {event.get_attributes_as_list()}")
            time.sleep(0.1)

        print("All events sent.")
except Exception as e:
    print(f"Could not connect to server: {e}")
    print("Make sure 02_subscribe_callback.py (or 01_online_server.py) is running first.")
