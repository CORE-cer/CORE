"""Run an offline query using a stream declaration and CSV data from files."""

import csv
from pathlib import Path

import pycer

BASE_DIR = Path(__file__).parent
data_dir = BASE_DIR / "data"

server = pycer.PyOfflineServer()

declaration = (data_dir / "simple_stream.core").read_text()
stream_info = server.declare_stream(declaration)

# Detect two Temperature events at the same location within 10 minutes.
query = """
SELECT * FROM SensorStream
WHERE Temperature AS t1; Temperature AS t2
FILTER t1[location = 'LivingRoom'] AND t2[location = 'LivingRoom']
WITHIN 10 minutes
"""

server.add_query(query)

events = []
with open(data_dir / "simple_data.csv", newline="") as f:
    reader = csv.reader(f)
    header = next(reader)
    if header[0] != "event_type":
        raise ValueError("CSV missing 'event_type' header column")

    for row in reader:
        event_type_name = row[0]

        # Look up event type id from stream info
        event_id = None
        for e in stream_info.events_info:
            if e.name == event_type_name:
                event_id = e.id
                break

        if event_id is None:
            raise ValueError(f"Unknown event type: {event_type_name}")

        values = []
        attrs = stream_info.events_info[event_id].attributes_info
        for i, attr in enumerate(attrs):
            raw = row[i + 1]
            vtype = attr.value_type
            if vtype == pycer.INT64:
                values.append(pycer.PyIntValue(int(raw)))
            elif vtype == pycer.DOUBLE:
                values.append(pycer.PyDoubleValue(float(raw)))
            elif vtype == pycer.STRING_VIEW:
                values.append(pycer.PyStringValue(raw))
            elif vtype == pycer.BOOL:
                values.append(pycer.PyBoolValue(raw.lower() == "true"))
            else:
                raise ValueError(f"Unsupported type: {vtype}")

        events.append(pycer.PyEvent(event_id, values))

server.send_events(events)
output = server.get_output()
if output:
    print("Query output:")
    print(output)
else:
    print("No matches found.")
