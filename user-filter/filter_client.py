import socket
import inspect
import json

HOST = 'localhost'
PORT = 3405


def send_filter(stream_name, event_name, filter_name, filter_type, filter_func):
    event = {
            'stream_name'       :   stream_name                     ,
            'event_name'        :   event_name                      ,
            'filter_name'       :   filter_name                     ,
            'filter_type'       :   filter_type                     ,
            'filter_definition' :   inspect.getsource(filter_func)  ,
            }
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        s.connect((HOST, PORT))
        b = json.dumps(event).encode()
        s.sendall(len(b).to_bytes(4))
        s.sendall(b)
    finally:
        s.close()


