"""Build PyEvent objects with typed values."""

import pycer

# Event type IDs are assigned sequentially starting from 0 when a stream
# is declared (see 02_declare_stream.py). Here we use id 0 as an example.
event = pycer.PyEvent(
    0,
    [
        pycer.PyStringValue("AAPL"),
        pycer.PyDoubleValue(150.25),
        pycer.PyIntValue(1000),
    ],
)

print(f"Event type id: {event.get_event_type_id()}")
print(f"Attributes: {event.get_attributes_as_list()}")

# With primary time
event_with_time = pycer.PyEvent(
    0,
    [
        pycer.PyStringValue("GOOG"),
        pycer.PyDoubleValue(2800.00),
        pycer.PyIntValue(500),
    ],
    pycer.PyIntValue(1700000000),
)

print(f"Event with time: {event_with_time.get_attributes_as_list()}")
