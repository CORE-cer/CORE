"""Run multiple queries on the same stream."""

from pathlib import Path

import pycer

BASE_DIR = Path(__file__).parent
data_dir = BASE_DIR / "data"

server = pycer.PyOfflineServer()

declaration = (data_dir / "simple_stream.core").read_text()
server.declare_stream(declaration)

queries = [
    # Find Temperature events with value greater than 23.0.
    """
    SELECT * FROM SensorStream
    WHERE Temperature AS t1
    FILTER t1[value > 23.0]
    """,
    # Find Humidity events with value less than 50.0.
    """
    SELECT * FROM SensorStream
    WHERE Humidity AS h1
    FILTER h1[value < 50.0]
    """,
]

for i, query in enumerate(queries):
    server.add_query(query)
    print(f"Added query {i + 1}")

events = [
    pycer.PyEvent(0, [pycer.PyIntValue(1), pycer.PyDoubleValue(22.5), pycer.PyStringValue("LivingRoom")]),
    pycer.PyEvent(0, [pycer.PyIntValue(2), pycer.PyDoubleValue(24.0), pycer.PyStringValue("Kitchen")]),
    pycer.PyEvent(1, [pycer.PyIntValue(1), pycer.PyDoubleValue(45.0)]),
]

server.send_events(events)
output = server.get_output()
if output:
    print("All query outputs:")
    print(output)
else:
    print("No matches found.")
