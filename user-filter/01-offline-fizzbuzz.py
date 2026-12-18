import pycer

server = pycer.PyOfflineServer()

declaration = """
CREATE STREAM ExampleStream {
    EVENT Ex { value: int }
}
"""

server.declare_stream(declaration)

def fizz(value):
    result = value % 3 == 0;
    return result

def buzz(value):
    result = value % 5 == 0;
    return result

mod = """
UPDATE STREAM ExampleStream Event Ex ADD { @fizz: boolean, @buzz: boolean }
"""
server.declare_stream(mod)

query = """
SELECT * FROM ExampleStream
WHERE Ex AS foo; Ex AS bar; Ex AS foobar
FILTER foo[@fizz = 1] AND bar[@buzz = 1] AND foobar[@fizz = 1 AND @buzz = 1 ]
WITHIN 10 minutes
"""

server.add_query(query)

events = [
        pycer.PyEvent(
            0,
            [
                pycer.PyIntValue(x),
                pycer.PyBoolValue(fizz(x)),
                pycer.PyBoolValue(buzz(x))
                ]
            )
        for x in range(16) ]
        

server.send_events(events)
output = server.get_output()
print(output)
