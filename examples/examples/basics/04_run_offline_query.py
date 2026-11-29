"""Run a complete offline query: declare stream, add query, send events, get results."""

import pycer

server = pycer.PyOfflineServer()

declaration = """
CREATE STREAM StockStream {
    EVENT Trade { symbol: string, price: double, volume: int }
}
"""

server.declare_stream(declaration)

# Multi-pattern query: detect two AAPL trades within a 5-minute window.
query = """
SELECT * FROM StockStream
WHERE Trade AS t1; Trade AS t2
FILTER t1[symbol = 'AAPL'] AND t2[symbol = 'AAPL']
WITHIN 5 minutes
"""

server.add_query(query)

events = [
    pycer.PyEvent(0, [pycer.PyStringValue("AAPL"), pycer.PyDoubleValue(150.0), pycer.PyIntValue(100)]),
    pycer.PyEvent(0, [pycer.PyStringValue("AAPL"), pycer.PyDoubleValue(151.0), pycer.PyIntValue(200)]),
    pycer.PyEvent(0, [pycer.PyStringValue("GOOG"), pycer.PyDoubleValue(2800.0), pycer.PyIntValue(50)]),
]

server.send_events(events)

output = server.get_output()
if output:
    print("Query output:")
    print(output)
else:
    print("No matches found.")
