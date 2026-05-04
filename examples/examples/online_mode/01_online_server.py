"""Start an online server and connect a client."""

import pycer

# Start server on default ports
with pycer.PyOnlineServer(5000, 5001, 5002) as server:
    print(f"Router port: {server.router_port}")
    print(f"Stream listener port: {server.stream_listener_port}")

    # Connect client
    with pycer.PyClient("tcp://localhost", 5000) as client:
        declaration = """
        CREATE STREAM StockStream {
            EVENT Trade { symbol: string, price: double }
        }
        """
        stream_info = client.declare_stream(declaration)
        print(f"Declared stream: {stream_info.name}")

        # Add a query
        query = """
        SELECT * FROM StockStream
        WHERE Trade AS t1; Trade AS t2
        FILTER t1[symbol = 'AAPL'] AND t2[symbol = 'AAPL']
        WITHIN 5 minutes
        """
        port = client.add_query(query)
        print(f"Query listening on port: {port}")

        print("Server and client ready. Press Ctrl+C to exit.")
        import time
        try:
            while True:
                time.sleep(1)
        except KeyboardInterrupt:
            print("Shutting down...")
