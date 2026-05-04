"""Run a query that matches events of different types."""

from pathlib import Path

import pycer

BASE_DIR = Path(__file__).parent
data_dir = BASE_DIR / "data"

server = pycer.PyOfflineServer()

declaration = (data_dir / "simple_stream.core").read_text()
server.declare_stream(declaration)

# Detect a Temperature event followed by a Humidity event
# from the same sensor within 10 minutes.
query = """
SELECT * FROM SensorStream
WHERE Temperature AS t1; Humidity AS h1
FILTER t1[sensor_id = 1] AND h1[sensor_id = 1]
WITHIN 10 minutes
"""

server.add_query(query)

events = [
    pycer.PyEvent(0, [pycer.PyIntValue(1), pycer.PyDoubleValue(22.5), pycer.PyStringValue("LivingRoom")]),
    pycer.PyEvent(0, [pycer.PyIntValue(2), pycer.PyDoubleValue(24.0), pycer.PyStringValue("Kitchen")]),
    pycer.PyEvent(1, [pycer.PyIntValue(1), pycer.PyDoubleValue(45.0)]),
]

server.send_events(events)
output = server.get_output()
if output:
    print("Query output:")
    print(output)
else:
    print("No matches found.")
