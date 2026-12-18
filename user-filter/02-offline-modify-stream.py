import pycer

server = pycer.PyOfflineServer()

declaration = """
CREATE STREAM ExampleStream {
    Event Ex { value: int }
}
"""

server.declare_stream(declaration)

modification = """
UPDATE STREAM ExampleStream Event Ex ADD { @fizz: int }
"""

server.declare_stream(modification)

query = """
SELECT * FROM ExampleStream
WHERE Ex AS foo
FILTER foo[@fizz = 2]
WITHIN 10 minutes
"""

server.add_query(query)

events = [
        pycer.PyEvent(0, [pycer.PyIntValue(1), pycer.PyIntValue(2)]),
        ]

server.send_events(events)
output = server.get_output()
print(output)
