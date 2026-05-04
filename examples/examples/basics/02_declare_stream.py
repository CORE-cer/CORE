"""Declare a stream and inspect its schema."""

import pycer

server = pycer.PyOfflineServer()

declaration = """
CREATE STREAM StockStream {
    EVENT Trade { symbol: string, price: double, volume: int }
}
"""

stream_info = server.declare_stream(declaration)
print(f"Stream name: {stream_info.name}")
print(f"Stream id: {stream_info.id}")

for event_info in stream_info.events_info:
    print(f"  Event: {event_info.name} (id={event_info.id})")
    for attr in event_info.attributes_info:
        print(f"    Attribute: {attr.name} -> {attr.value_type}")
