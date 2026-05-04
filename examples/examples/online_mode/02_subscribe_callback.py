"""Subscribe to query results with a callback."""

import time

import pycer


def on_result(enumerator: pycer.PyEnumerator) -> None:
    """Called for each batch of complex events."""
    for ce in enumerator.complex_events:
        print(f"Match: start={ce.start}, end={ce.end}")
        for event in ce.events:
            print(f"  Event: {event.variable_name} attrs={event.get_attributes_as_list()}")


with pycer.PyOnlineServer(5000, 5001, 5002) as server:
    with pycer.PyClient("tcp://localhost", 5000) as client:
        declaration = """
        CREATE STREAM StockStream {
            EVENT Trade { symbol: string, price: double }
        }
        """
        stream_info = client.declare_stream(declaration)

        query = """
        SELECT * FROM StockStream
        WHERE Trade AS t1; Trade AS t2
        FILTER t1[symbol = 'AAPL'] AND t2[symbol = 'AAPL']
        WITHIN 5 minutes
        """
        port = client.add_query(query)
        client.subscribe_to_complex_event(on_result, port)

        print("Subscribed. Waiting for events...")
        try:
            while True:
                time.sleep(1)
        except KeyboardInterrupt:
            print("Shutting down...")
